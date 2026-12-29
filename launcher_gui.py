"""The main menu for the media-free Windows launcher. All work stays local."""
import argparse
import importlib
import json
import os
from pathlib import Path
from queue import Empty, Queue
import subprocess
import sys
from threading import Thread
import tkinter as tk
from tkinter import filedialog, messagebox, ttk

ROOT = Path(__file__).resolve().parent
sys.path.insert(0, str(ROOT/'tools'))
import prepare_local as local

BASE = Path(os.environ.get('LOCALAPPDATA', Path.home()))
SETTINGS = BASE/'WAR-Resurgence-launcher.json'
DEFAULT = BASE/'WAR-Resurgence-data'
RUNTIME = ROOT/'runtime'
BG, PANEL, FIELD, BORDER = '#10171d', '#19252e', '#101b23', '#364753'
INK, MUTED, ACCENT = '#f4f6f8', '#b4c4d0', '#ffd161'
STEPS = [('prepare','Checking the files and decoding the disk'),
         ('generate','Translating the game on this PC'),
         ('bootstrap','Building the first local runtime'),
         ('profile','Checking the original sound program'),
         ('specialized','Building the optimized sound runtime'),
         ('check','Verifying the finished installation')]
CONTROLS = [
    ('Starting out', [('1','Insert a credit'), ('2','Start'), ('Arrow keys','Choose a character'),
                     ('Left click','Confirm selection'), ('Esc','Open Options'), ('F2','Cabinet test menu')]),
    ('In the game', [('W / S','Move forward / back'), ('A / D','Strafe left / right'),
                     ('Mouse','Look around'), ('Left click','Fire'), ('Right click','Discard weapon'),
                     ('Space','Jump'), ('Ctrl','Change view')])]

def private_path(value, *, new):
    if not str(value).strip() or not Path(value).is_absolute():
        raise ValueError('Select a full local path for game data.')
    path=local.local(value,missing=new)
    if path.is_relative_to(ROOT) or ROOT.is_relative_to(path):
        raise ValueError('Choose a folder separate from the launcher and its source.')
    if new and path.exists():
        raise ValueError('That folder already exists. Use Play for an installation or enter a new folder name.')
    if not new and not path.is_dir():
        raise ValueError('Select an existing game folder.')
    return path

def remembered():
    try:
        cfg=local.read_json(local.file(SETTINGS,4096),4096)
        return private_path(cfg['data'],new=False)
    except (ValueError, KeyError, OSError, TypeError):
        return DEFAULT

def remember(path):
    path=private_path(path,new=False)
    dst=local.local(SETTINGS,missing=True)
    if dst.is_relative_to(ROOT):return
    if dst.exists(): local.file(dst,4096)
    temp=dst.with_suffix('.new')
    with temp.open('x',encoding='utf-8') as f:
        json.dump({'data':str(path)},f)
    os.replace(temp,dst)

def bundled_compiler():
    if not RUNTIME.exists():
        return None
    compiler=RUNTIME/'ucrt64/bin/gcc.exe'
    try:
        local.file(compiler)
        local.file(compiler.with_name('as.exe'))
        local.file(compiler.with_name('ld.exe'))
        local.file(RUNTIME/'ucrt64/include/windows.h')
    except (ValueError,OSError) as exc:
        raise ValueError('The bundled build tools are incomplete. Extract the entire Windows ZIP again.') from exc
    return compiler

def plan(data,chd,rom,gcc):
    path=private_path(data,new=True)
    for label,value,ext in [('disk',chd,'.chd'),('ROM archive',rom,'.zip')]:
        if Path(value).suffix.lower()!=ext or not Path(value).is_absolute():
            raise ValueError(f'Select your {label} ({ext}).')
    gcc=bundled_compiler() or gcc
    if Path(gcc).name.lower()!='gcc.exe' or not Path(gcc).is_absolute():
        raise ValueError('Select gcc.exe in the MinGW UCRT64 bin folder.')
    disk=local.file(chd,4*1024**3)
    archive=local.file(rom,8*1024**2)
    compiler=local.file(gcc)
    commands=[]
    for stage,title in STEPS:
        if stage=='check':
            args=[ROOT/'war_pc.py','check','--data',path]
        else:
            args=[ROOT/'tools/prepare_local.py',stage,'--data',path]
            if stage=='prepare':args.extend(['--chd',disk,'--rom-zip',archive])
            if stage in ('bootstrap','specialized'):args.extend(['--toolchain',compiler.parent])
        commands.append((title,args))
    return commands

def run_steps(commands, notify):
    if len(commands)>1:
        for name in ('numpy','cffi','soundfile'):
            try:importlib.import_module(name)
            except (ImportError,OSError) as exc:
                advice=('Extract the entire Windows ZIP again.' if RUNTIME.exists() else
                        'Install requirements-media.txt in the selected Python environment.')
                raise RuntimeError(f'Python could not load {name}. {advice}') from exc
    for progress,(title,args) in enumerate(commands,1):
        notify(progress,title)
        command=[sys.executable,'-I','-B','-u',*map(str,args)]
        with subprocess.Popen(command,cwd=ROOT,stdin=subprocess.DEVNULL,stdout=subprocess.PIPE,
                stderr=subprocess.STDOUT,encoding='utf-8',errors='replace',
                creationflags=getattr(subprocess,'CREATE_NO_WINDOW',0)) as child:
            last=''
            for line in child.stdout:
                if line.strip():last=line.strip()
                if line.startswith('Prepared private unit'):notify(progress,title+'   ·   '+last)
            if child.wait():
                raise RuntimeError(last[:500] or f'{title} failed. Your original files are unchanged.')

def label(parent,text,size=10,color=INK,bold=False,**kwargs):
    return tk.Label(parent,text=text,bg=parent.cget('bg'),fg=color,
                    font=('Segoe UI',size,'bold' if bold else 'normal'),anchor='w',justify='left',**kwargs)

def button(parent,text,command,primary=False):
    bg,fg=(ACCENT,BG) if primary else (BORDER,INK)
    return tk.Button(parent,text=text,command=command,bg=bg,fg=fg,
        font=('Segoe UI',10,'bold'),relief='flat',bd=0,highlightthickness=1,
        highlightbackground=parent.cget('bg'),highlightcolor=ACCENT,padx=16,pady=8,
        activebackground='#ffe6a1' if primary else '#495f6e',activeforeground=fg,cursor='hand2')

class Launcher:
    def __init__(self,root,folder=None):
        self.root=root
        root.title('WAR Resurgence   |   Contributor preview')
        root.configure(bg=BG)
        root.protocol('WM_DELETE_WINDOW',self.close)
        self.data=tk.StringVar(value=str(folder or remembered()))
        # Keep the working installation selected until a new build passes its check.
        destination=Path(self.data.get())
        if destination.is_dir() and destination.name:
            destination=destination.with_name(destination.name+'-820')
        self.destination=tk.StringVar(value=str(destination))
        self.chd,self.rom,self.gcc=[tk.StringVar() for _ in range(3)]
        self.busy=False
        self.messages=Queue()
        self.actions=[]
        self.inputs=[]
        head=tk.Frame(root,bg=BG)
        head.pack(fill='x',padx=28,pady=(20,12))
        label(head,'WAR',21,ACCENT,True).pack(side='left')
        label(head,'  RESURGENCE',21,INK,True).pack(side='left')
        label(head,'UNOFFICIAL    /    821',9,MUTED,True).pack(side='right')
        nav=tk.Frame(root,bg=BG)
        nav.pack(fill='x',padx=28)
        self.pages={}
        self.tabs={}
        stack=tk.Frame(root,bg=PANEL)
        stack.pack(fill='both',expand=True,padx=28)
        stack.columnconfigure(0,weight=1)
        stack.rowconfigure(0,weight=1)
        for key,title in [('play','Play'),('import','Import Game Files'),('help','How to Play')]:
            tab=button(nav,title,lambda k=key:self.show(k))
            tab.pack(side='left',padx=(0,4))
            self.tabs[key]=tab
            page=tk.Frame(stack,bg=PANEL,padx=20,pady=15)
            page.grid(row=0,column=0,sticky='nsew')
            self.pages[key]=page
        self.setup_import()
        self.setup_play()
        self.setup_help()
        footer=tk.Frame(root,bg=BG)
        footer.pack(fill='x',padx=28,pady=(10,16))
        self.status=label(footer,'',10,MUTED,wraplength=700)
        self.status.pack(fill='x')
        self.progress=ttk.Progressbar(footer,maximum=len(STEPS),mode='determinate')
        self.progress.pack(fill='x',pady=(6,0))
        # Reserve room for the largest page. Unmap inactive pages so keyboard
        # traversal cannot land on a field or action behind the visible panel.
        root.update_idletasks()
        stack.columnconfigure(0,minsize=max(p.winfo_reqwidth() for p in self.pages.values()))
        stack.rowconfigure(0,minsize=max(p.winfo_reqheight() for p in self.pages.values()))
        ready=any((Path(self.data.get())/f'build-{phase}/BUILD-RESULT.json').is_file()
                  for phase in ('bootstrap','specialized'))
        self.show('play' if ready else 'import')
        self.status.config(text='Choose Play to verify this installation.' if ready else
                           'Choose your CHD and ROM ZIP to get started.' if RUNTIME.exists() else
                           'Select the two game files and your local compiler.')
        root.update_idletasks()
        root.minsize(root.winfo_reqwidth(),root.winfo_reqheight())
        root.after(125,self.poll)

    def show(self,key):
        self.current=key
        for k,tab in self.tabs.items():
            tab.configure(bg=PANEL if k==key else BG,fg=ACCENT if k==key else MUTED)
            if k!=key:self.pages[k].grid_remove()
        self.pages[key].grid()
        self.pages[key].tkraise()

    def field(self,page,title,var,kind):
        row=tk.Frame(page,bg=PANEL)
        row.pack(fill='x',pady=3)
        label(row,title,10,INK,True,width=16).pack(side='left')
        entry=tk.Entry(row,textvariable=var,width=49,bg=FIELD,fg=INK,insertbackground=INK,
            font=('Segoe UI',10),relief='flat',highlightthickness=1,highlightbackground=BORDER,highlightcolor=ACCENT)
        entry.pack(side='left',fill='x',expand=True,ipady=8,padx=(4,8))
        pick=button(row,'Browse…',lambda:self.browse(var,kind))
        pick.pack(side='right')
        self.actions.append(pick)
        self.inputs.append(entry)
        var.trace_add('write',lambda *_:entry.xview_moveto(1))

    def browse(self,var,kind):
        if kind in ('new','existing'):
            heading='Choose the parent for a new game folder' if kind=='new' else 'Select your prepared game folder'
            selected=filedialog.askdirectory(parent=self.root,title=heading,mustexist=True)
            if selected and kind=='new':selected=str(Path(selected)/'WAR-Resurgence-data')
        else:
            title,pattern={'chd':('Disk image','*.chd'),'rom':('ROM archive','*.zip'),
                           'gcc':('MinGW UCRT64 compiler','gcc.exe')}[kind]
            selected=filedialog.askopenfilename(parent=self.root,title=title,filetypes=[(title,pattern)])
        if selected:var.set(str(Path(selected)))

    def setup_import(self):
        p=self.pages['import']
        label(p,'Import CHD and ROM ZIP',16,INK,True).pack(fill='x')
        label(p,'Use your own March 23 WAR 1.5 disk and matching ROM ZIP. Keep the CHD in place after setup.',10,MUTED,
              wraplength=670).pack(fill='x',pady=(0,10))
        fields=[('Disk  ·  CHD',self.chd,'chd'),('ROMs  ·  ZIP',self.rom,'rom')]
        if RUNTIME.exists():
            hint='Build tools included. Choose a new folder outside this app with at least 6 GB free.'
        else:
            fields.append(('Compiler',self.gcc,'gcc'))
            hint='Source checkout. Choose gcc.exe in the MinGW UCRT64 bin folder or use the portable Windows release. Allow 6 GB for game data.'
        fields.append(('New folder',self.destination,'new'))
        for title,var,kind in fields:
            self.field(p,title,var,kind)
        label(p,hint,10,MUTED,wraplength=670).pack(fill='x',pady=(8,12))
        go=button(p,'Import and Build',lambda:self.begin('import'),True)
        go.pack(anchor='w')
        self.actions.append(go)

    def setup_play(self):
        p=self.pages['play']
        label(p,'Single player',16,INK,True).pack(fill='x')
        label(p,'Choose a prepared local game folder. Your saved settings and sessions stay on this PC.',
              10,MUTED,wraplength=650).pack(fill='x',pady=(4,16))
        self.field(p,'Game folder',self.data,'existing')
        label(p,'QUICK START',9,ACCENT,True).pack(fill='x',pady=(22,4))
        label(p,'Press 1 for a credit, then 2 to start. Choose a character with the arrows and confirm with a left click. Esc opens Options.',
              11,INK,wraplength=630).pack(fill='x')
        row=tk.Frame(p,bg=PANEL)
        row.pack(fill='x',pady=(20,4))
        for key,title in [('play','Play Game'),('check','Check Installation')]:
            b=button(row,title,lambda k=key:self.begin(k),key=='play')
            b.pack(side='left',padx=(0,8))
            self.actions.append(b)
        self.import_button=button(row,'Import CHD + ZIP',lambda:self.show('import'))
        self.import_button.pack(side='left')
        self.actions.append(self.import_button)
        label(p,'The full campaign still needs testing. Network play is unavailable.',10,MUTED,
              wraplength=650).pack(fill='x',pady=(10,0))

    def setup_help(self):
        p=self.pages['help']
        label(p,'How to Play',16,INK,True).pack(fill='x',pady=(0,8))
        columns=tk.Frame(p,bg=PANEL)
        columns.pack(fill='x')
        for col,(title,actions) in enumerate(CONTROLS):
            columns.columnconfigure(col,weight=1,uniform='half')
            group=tk.Frame(columns,bg=PANEL)
            group.grid(row=0,column=col,sticky='new')
            label(group,title.upper(),9,ACCENT,True).grid(row=0,column=0,columnspan=2,sticky='w',pady=(0,6))
            for i,(key,action) in enumerate(actions,1):
                label(group,key,10,INK,True,width=12).grid(row=i,column=0,sticky='w',pady=3)
                label(group,action,10,MUTED).grid(row=i,column=1,sticky='w')
        label(p,'Adjust aiming under Options → Mouse. Select How to Play from Options to see these controls during a game.',
              10,INK,wraplength=660).pack(fill='x',pady=(15,0))

    def begin(self,action):
        if self.busy:return
        try:
            folder=self.data.get()
            if action=='import':
                jobs=plan(self.destination.get(),self.chd.get(),self.rom.get(),self.gcc.get())
            else:
                private_path(folder,new=False)
                jobs=[('Running the game' if action=='play' else 'Checking the installation',
                       [ROOT/'war_pc.py',action,'--data',folder])]
        except (ValueError,OSError) as exc:
            self.status.config(text=str(exc),fg=ACCENT)
            return
        self.busy=True
        for w in self.inputs+self.actions:w.config(state='disabled')
        self.progress.configure(maximum=len(jobs),value=0)
        self.status.config(text='Getting ready…',fg=MUTED)
        def worker():
            try:
                run_steps(jobs,lambda n,title:self.messages.put(('stage',n,title)))
            except Exception as exc:
                self.messages.put(('error',0,str(exc)))
            else:
                self.messages.put(('done',len(jobs),action))
        Thread(target=worker,daemon=False).start()

    def poll(self):
        try:
            while True:
                kind,n,text=self.messages.get_nowait()
                if kind=='stage':
                    self.status.config(text=f'{n} / {int(self.progress["maximum"])}    {text}',fg=MUTED)
                    self.progress.configure(value=n-1)
                    continue
                self.busy=False
                for w in self.inputs+self.actions:w.config(state='normal')
                if kind=='error':
                    self.status.config(text=text[:170],fg=ACCENT)
                    if len(text)>170:messagebox.showerror('Setup or game stopped',text,parent=self.root)
                else:
                    self.progress.configure(value=n)
                    if text=='import':self.data.set(self.destination.get())
                    self.show('play')
                    note='Game closed. Your settings are saved locally.' if text=='play' else 'Ready to play. Your installation passed verification.'
                    try:remember(self.data.get())
                    except (OSError,ValueError):note+=' Select the folder again next time.'
                    self.status.config(text=note,fg=ACCENT)
        except Empty:pass
        self.root.after(125,self.poll)

    def close(self):
        if self.busy:
            messagebox.showinfo('WAR Resurgence','Wait for setup to finish or close the running game first.',parent=self.root)
        else:self.root.destroy()

def main(argv=None):
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--data',type=Path)
    args=parser.parse_args(argv)
    root=tk.Tk()
    Launcher(root,args.data)
    root.mainloop()

if __name__=='__main__':main()
