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
import campaign
import install
import lan
import secrets

BASE = Path(os.environ.get('LOCALAPPDATA', Path.home()))
SETTINGS = BASE/'WAR-Resurgence-launcher.json'
DEFAULT = BASE/'WAR Resurgence'
RUNTIME = ROOT/'runtime'
BG, PANEL, FIELD, BORDER = '#0e151d', '#17232e', '#101b24', '#304353'
INK, MUTED, ACCENT = '#f4f6f8', '#b8c9d6', '#ffcf58'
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
        raise ValueError('Choose the game data folder outside the launcher.')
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

def plan(data,chd,rom,gcc,*,installing=False):
    path=install.target(data)/'Game' if installing else private_path(data,new=True)
    for label,value,ext in [('CHD',chd,('.zip','.chd') if installing else ('.chd',)),('ROM archive',rom,('.zip',))]:
        if Path(value).suffix.lower() not in ext or not Path(value).is_absolute():
            raise ValueError(f'Select your {label} ({" or ".join(ext)}).')
    gcc=bundled_compiler() or gcc
    if Path(gcc).name.lower()!='gcc.exe' or not Path(gcc).is_absolute():
        raise ValueError('Select gcc.exe in the MinGW UCRT64 bin folder.')
    disk=local.file(chd,4*1024**3)
    archive=local.file(rom,8*1024**2)
    compiler=local.file(gcc)
    if installing:
        disk=path.parent/'Media/disk.chd'
        archive=path.parent/'Media/roms.zip'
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

def run_steps(commands, notify, *, code=None):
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
        env=os.environ.copy()
        env.pop('WAR_ROOM_CODE',None)
        if code:env['WAR_ROOM_CODE']=code
        with subprocess.Popen(command,cwd=ROOT,env=env,stdin=subprocess.DEVNULL,stdout=subprocess.PIPE,
                stderr=subprocess.STDOUT,encoding='utf-8',errors='replace',
                creationflags=getattr(subprocess,'CREATE_NO_WINDOW',0)) as child:
            last=''
            for line in child.stdout:
                if line.strip():last=line.strip()
                if line.startswith('LAN '):notify(progress,last)
                if line.startswith('Prepared private unit'):notify(progress,title+'   /   '+last)
            if child.wait():
                raise RuntimeError(last[:500] or f'{title} failed. Your original files are unchanged.')

def label(parent,text,size=10,color=INK,bold=False,**kwargs):
    return tk.Label(parent,text=text,bg=parent.cget('bg'),fg=color,
                    font=('Segoe UI',size,'bold' if bold else 'normal'),anchor='w',justify='left',**kwargs)

def button(parent,text,command,primary=False):
    bg,fg=(ACCENT,BG) if primary else (BORDER,INK)
    return tk.Button(parent,text=text,command=command,bg=bg,fg=fg,
        font=('Segoe UI',10,'bold'),cursor='hand2',relief='flat',bd=0,highlightthickness=1,
        highlightbackground=parent.cget('bg'),highlightcolor=ACCENT,padx=16,pady=8,
        activebackground='#ffe6a1' if primary else '#495f6e',activeforeground=fg)

class MissionTile(tk.Canvas):
    """A keyboard-focusable, resizable mission button with a shortcut badge."""
    def __init__(self,parent,key,caption,title,command,main=False):
        super().__init__(parent,width=285,height=58 if main else 54,bg=PANEL,
                         highlightthickness=0,takefocus=1,cursor='hand2')
        self.key,self.caption,self.title=key,caption,title
        self.command,self.main,self.hover=command,main,False
        self.bind('<Configure>',self.draw)
        self.bind('<Enter>',lambda e:self.roll(True))
        self.bind('<Leave>',lambda e:self.roll(False))
        self.bind('<FocusIn>',self.draw)
        self.bind('<FocusOut>',self.draw)
        self.bind('<ButtonRelease-1>',lambda e:self.invoke() if 0<=e.x<self.winfo_width() and 0<=e.y<self.winfo_height() else None)
        for sequence in ('<Return>','<space>'):
            self.bind(sequence,lambda e:self.invoke())

    def invoke(self):
        if str(self.cget('state'))!='disabled':self.command()

    def roll(self,active):
        self.hover=active
        self.draw()

    def draw(self,event=None):
        self.delete('all')
        w,h=self.winfo_width(),self.winfo_height()
        active=self.hover or self.focus_get()==self
        bg=('#ffe096' if active else ACCENT) if self.main else ('#304555' if active else '#20313f')
        fg=BG if self.main else INK
        stripe=BG if self.main else ('#7cdbcc' if self.key=='B' else ACCENT)
        self.create_rectangle(1,1,w-1,h-1,fill=bg,outline=(ACCENT if active else bg))
        self.create_rectangle(14,h//2-15,45,h//2+15,outline=stripe,fill=BG if self.main else FIELD)
        self.create_text(30,h//2,text=self.key,font=('Consolas',13,'bold'),fill=ACCENT if self.main else stripe)
        self.create_text(60,h//2,anchor='w',text=self.title,font=('Segoe UI',12,'bold'),fill=fg)
        self.create_text(w-15,h//2,anchor='e',text=self.caption,font=('Segoe UI',9,'bold'),
                         fill=BG if self.main else (stripe if self.key in ('H','B') else MUTED))

def ready(path):
    return any((Path(path)/('build-'+phase)/'BUILD-RESULT.json').is_file()
               for phase in ('bootstrap','specialized'))

def game_folder(path):
    path=Path(path)
    return path/'Game' if ready(path/'Game') else path

class Launcher:
    def __init__(self,root,folder=None):
        self.root=root
        root.title('WAR Resurgence   |   Mission Select   |   823')
        root.configure(bg=BG)
        root.protocol('WM_DELETE_WINDOW',self.close)
        nearby=ROOT.parent/'Game'
        current=folder or (nearby if ROOT.name=='Launcher' and ready(nearby) else remembered())
        self.data=tk.StringVar(value=str(game_folder(current)))
        suggestion=DEFAULT
        for index in range(2,101):
            if not suggestion.exists():break
            suggestion=BASE/f'WAR Resurgence ({index})'
        self.destination=tk.StringVar(value=str(suggestion))
        self.chd,self.rom,self.gcc=[tk.StringVar() for _ in range(3)]
        self.desktop=tk.BooleanVar(value=True)
        self.busy=False
        self.messages=Queue()
        self.actions=[]
        self.inputs=[]
        self.missions={}
        self.tabs={}
        self.pages={}
        self.pending=None
        head=tk.Frame(root,bg=BG)
        head.pack(fill='x',padx=24,pady=(14,11))
        logo=tk.Canvas(head,width=42,height=36,bg=BG,highlightthickness=0)
        logo.pack(side='left',padx=(0,9))
        for i in range(3):
            x=i*11
            logo.create_polygon(x,29,x+9,5,x+17,5,x+8,29,fill=ACCENT)
        label(head,'WAR',20,INK,True).pack(side='left')
        label(head,'  RESURGENCE',20,ACCENT,True).pack(side='left')
        label(head,'UNOFFICIAL     /     823',9,MUTED,True).pack(side='right')
        nav=tk.Frame(root,bg=BG)
        nav.pack(fill='x',padx=24)
        stack=tk.Frame(root,bg=PANEL)
        stack.pack(fill='both',expand=True,padx=24)
        stack.columnconfigure(0,weight=1)
        stack.rowconfigure(0,weight=1)
        for key,title in [('play','Mission Select'),('import','Install Game'),('lan','LAN Test'),('help','How to Play')]:
            tab=button(nav,title,lambda k=key:self.show(k))
            tab.pack(side='left',padx=(0,3))
            self.tabs[key]=tab
            page=tk.Frame(stack,bg=PANEL,padx=19,pady=14)
            page.grid(row=0,column=0,sticky='nsew')
            self.pages[key]=page
        self.import_button=self.tabs['import']
        self.setup_import()
        self.setup_play()
        self.setup_lan()
        self.setup_help()
        footer=tk.Frame(root,bg=BG)
        footer.pack(fill='x',padx=24,pady=(9,13))
        self.status=label(footer,'',10,MUTED,wraplength=700)
        self.status.pack(fill='x',pady=(0,6))
        theme=ttk.Style(root)
        if 'clam' in theme.theme_names():theme.theme_use('clam')
        theme.configure('WAR.Horizontal.TProgressbar',troughcolor=PANEL,background=ACCENT,
                        bordercolor=PANEL,lightcolor=ACCENT,darkcolor=ACCENT,thickness=4)
        self.progress=ttk.Progressbar(footer,maximum=8,mode='determinate',style='WAR.Horizontal.TProgressbar')
        self.progress.pack(fill='x',ipady=0)
        root.update_idletasks()
        stack.columnconfigure(0,minsize=max(690,max(p.winfo_reqwidth() for p in self.pages.values())))
        stack.rowconfigure(0,minsize=max(p.winfo_reqheight() for p in self.pages.values()))
        self.show('play' if ready(self.data.get()) else 'import')
        root.bind('<KeyPress>',self.hotkey,add='+')
        root.update_idletasks()
        root.minsize(root.winfo_reqwidth(),root.winfo_reqheight())
        root.after(100,self.poll)

    def hotkey(self,event):
        if self.busy or self.current!='play' or event.state & 0x2000c:return
        if isinstance(event.widget,(tk.Entry,tk.Text,ttk.Entry)):return
        key=event.char.upper()
        if key in self.missions:
            self.missions[key].invoke()
            return 'break'

    def show(self,key):
        if self.busy:return
        self.current=key
        if key=='lan':self.refresh_lan()
        for k,tab in self.tabs.items():
            tab.configure(bg=PANEL if k==key else BG,fg=ACCENT if k==key else MUTED)
            if k!=key:self.pages[k].grid_remove()
        self.pages[key].grid()
        self.pages[key].tkraise()
        self.root.focus_set()
        self.progress.configure(value=0)
        self.status.config(fg=MUTED,text={
            'play':'Choose a mission or press its letter key. Use Esc in the game for Options.' if ready(self.data.get()) else
                   'No game installed. Choose Install Game or open an existing installation.',
            'import':'Select your two game files and choose where to install.',
            'lan':'Two PCs on a trusted private network. Close the game to end the connection.',
            'help':'Use the Mission Select tab to start a game.'}[key])

    def field(self,page,title,var,kind):
        row=tk.Frame(page,bg=PANEL)
        row.pack(fill='x',pady=4)
        label(row,title,10,INK,True,width=14).pack(side='left')
        entry=tk.Entry(row,textvariable=var,width=43,bg=FIELD,fg=INK,insertbackground=INK,
            font=('Segoe UI',10),relief='flat',highlightthickness=1,highlightbackground=BORDER,highlightcolor=ACCENT)
        entry.pack(side='left',fill='x',expand=True,ipady=8,padx=(4,8))
        pick=button(row,'Browse...',lambda:self.browse(var,kind))
        pick.pack(side='right')
        self.actions.append(pick)
        self.inputs.append(entry)
        var.trace_add('write',lambda *_:entry.xview_moveto(1))

    def browse(self,var,kind):
        if kind in ('new','existing'):
            heading='Choose an empty folder or the parent for a new installation' if kind=='new' else 'Open a WAR installation or game data folder'
            selected=filedialog.askdirectory(parent=self.root,title=heading,mustexist=kind=='existing')
            if not selected:return
            path=Path(selected)
            try:
                if kind=='new' and path.is_dir() and any(path.iterdir()):path=path/'WAR Resurgence'
                if kind=='existing':
                    path=game_folder(path)
                    if not ready(path):raise ValueError('Choose a folder containing a completed installation.')
                    var.set(str(path))
                    self.begin('check')
                    return
            except (ValueError,OSError) as exc:
                self.status.config(text=str(exc),fg=ACCENT)
                return
            selected=str(path)
        else:
            title,pattern={'chd':('CHD archive','*.zip'),'rom':('ROM archive','*.zip'),
                           'gcc':('MinGW UCRT64 compiler','gcc.exe')}[kind]
            selected=filedialog.askopenfilename(parent=self.root,title=title,filetypes=[(title,pattern)]+([("Loose CHD","*.chd")] if kind=="chd" else []))
        if selected:var.set(str(Path(selected)))

    def setup_import(self):
        p=self.pages['import']
        label(p,'Install WAR Resurgence',16,INK,True).pack(fill='x')
        label(p,'Choose the ZIP containing your CHD and the separate ROM ZIP. Setup finds the supported disk inside the archive and builds the game on this PC.',
              10,MUTED,wraplength=645).pack(fill='x',pady=(2,9))
        fields=[('CHD',self.chd,'chd'),('ROM ZIP',self.rom,'rom')]
        if not RUNTIME.exists():fields.append(('Compiler',self.gcc,'gcc'))
        fields.append(('Install folder',self.destination,'new'))
        for title,var,kind in fields:self.field(p,title,var,kind)
        text='Allow at least 7 GB free. First-time setup may take several minutes.' if RUNTIME.exists() else 'Source checkout. Select gcc.exe from MinGW UCRT64, or use the Windows ZIP.'
        label(p,text,10,MUTED,wraplength=640).pack(fill='x',pady=(6,5))
        option=tk.Checkbutton(p,text='Create a desktop shortcut for Mission Select',variable=self.desktop,
            font=('Segoe UI',10),bg=PANEL,fg=INK,selectcolor=FIELD,activebackground=PANEL,
            activeforeground=ACCENT,highlightthickness=0,cursor='hand2')
        option.pack(anchor='w',pady=(5,12))
        row=tk.Frame(p,bg=PANEL)
        row.pack(fill='x')
        go=button(row,'Install Game',lambda:self.begin('import'),True)
        go.pack(side='left')
        existing=button(row,'Open existing installation',lambda:self.browse(self.data,'existing'))
        existing.pack(side='left',padx=9)
        self.actions.extend([option,go,existing])

    def setup_play(self):
        p=self.pages['play']
        def tile(parent,key,caption,name,**grid):
            t=MissionTile(parent,key,caption,name,lambda:self.begin('play',key),key=='N')
            t.grid(sticky='ew',**grid)
            self.missions[key]=t
            self.actions.append(t)
        p.columnconfigure(0,weight=1,uniform='column')
        p.columnconfigure(1,weight=1,uniform='column')
        tile(p,'N','NORMAL SAVES','Full campaign',row=0,column=0,columnspan=2)
        label(p,'PENTABOLT MISSIONS',9,MUTED,True).grid(row=1,column=0,sticky='w',pady=(10,3))
        label(p,'Separate mission saves',9,MUTED).grid(row=1,column=1,sticky='e',pady=(10,3))
        for i,(key,(title,_,_)) in enumerate(campaign.LEVELS.items()):
            caption='BOSS' if key=='H' else 'BONUS' if key=='B' else f'0{i+1}'
            tile(p,key,caption,title,row=2+i//2 if i<6 else 6,column=i%2,pady=3,
                 padx=(0,4) if i%2==0 else (4,0))
        label(p,'FINAL STAGES',9,MUTED,True).grid(row=5,column=0,columnspan=2,sticky='w',pady=(7,3))
        label(p,'Direct starts do not award Pentabolts or change your campaign save.',9,MUTED).grid(
            row=7,column=0,columnspan=2,sticky='w',pady=(8,0))

    def setup_lan(self):
        page=self.pages['lan']
        label(page,'Play together on LAN',16,INK,True).pack(fill='x')
        label(page,'Experimental  /  Two PCs with a fresh 823 installation. The host can start playing solo while the other player connects.',
              10,MUTED,wraplength=645).pack(fill='x',pady=(2,10))
        self.room=tk.StringVar()
        self.ip=tk.StringVar()
        self.group=tk.StringVar(value='A')
        self.role=tk.StringVar(value='host')
        self.local_ip=''
        row=tk.Frame(page,bg=PANEL)
        row.pack(fill='x')
        for value,title in [('host','Host a game'),('join','Join a host')]:
            b=tk.Radiobutton(row,text=title,value=value,variable=self.role,command=self.role_changed,
                bg=PANEL,fg=INK,selectcolor=FIELD,activebackground=PANEL,activeforeground=ACCENT,
                font=('Segoe UI',10,'bold'),padx=8)
            b.pack(side='left',pady=5)
            self.actions.append(b)
        for title,var,values in [('Host IPv4',self.ip,[]),('Group',self.group,list('ABCD')),('Room code',self.room,None)]:
            row=tk.Frame(page,bg=PANEL)
            row.pack(fill='x',pady=4)
            label(row,title,10,INK,True,width=14).pack(side='left')
            if values is None:
                entry=tk.Entry(row,textvariable=var,font=('Consolas',11),bg=FIELD,fg=INK,insertbackground=INK,relief='flat')
                copy=button(row,'Copy code',lambda:(self.root.clipboard_clear(),self.root.clipboard_append(self.room.get())))
                copy.pack(side='right',padx=(8,0))
                self.actions.append(copy)
            else:
                entry=ttk.Combobox(row,textvariable=var,values=values,font=('Segoe UI',10))
                if var is self.ip:self.ip_entry=entry
            entry.pack(side='left',fill='x',expand=True,ipady=5)
            self.inputs.append(entry)
        self.hint=label(page,'',10,MUTED,wraplength=645)
        self.hint.pack(fill='x',pady=(6,2))
        label(page,'Use F2 on both PCs. Choose the same cabinet color and set Server to Yes only on the host. Mid-level entry is unverified.',
              10,MUTED,wraplength=645).pack(fill='x',pady=(0,7))
        self.lan_button=button(page,'Play solo and host',lambda:self.begin('play',network=True),True)
        self.lan_button.pack(anchor='w')
        self.actions.append(self.lan_button)

    def refresh_lan(self):
        choices=lan.interfaces()
        self.local_ip=choices[0]
        self.ip_entry.configure(values=choices)
        path=Path(self.data.get())/'state/host-settings.ini'
        try:
            settings=dict(line.split('=',1) for line in local.file(path,65536).read_text(encoding='ascii').splitlines() if '=' in line)
        except (OSError,ValueError):settings={}
        group=settings.get('lan_group','0')
        self.group.set(dict(zip('0123','ABCD')).get(group,'A'))
        self.role.set('join' if settings.get('lan_server')=='0' else 'host')
        self.role_changed()

    def role_changed(self):
        hosting=self.role.get()=='host'
        self.ip.set(self.local_ip if hosting else '')
        self.room.set(secrets.token_hex(10) if hosting else '')
        self.lan_button.config(text='Play solo and host' if hosting else 'Join game')
        self.hint.config(text=('Share the host IP, group and code privately. Use 127.0.0.1 only for same-PC testing.' if hosting else
                              'Enter the IP, group and code shown on the host. Always use a trusted LAN.'))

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
        label(p,'Press Esc for Options. Change the renderer under Video. CPU scheduling takes effect the next time you launch the game.',
              10,INK,wraplength=640).pack(fill='x',pady=(15,0))


    def begin(self,action,mission='N',network=False):
        code=None
        if self.busy:return
        try:
            folder=self.data.get()
            if action=='import':
                destination=install.target(self.destination.get())
                disk,rom=Path(self.chd.get()),Path(self.rom.get())
                jobs=plan(destination,self.chd.get(),self.rom.get(),self.gcc.get(),installing=True)
                desktop=self.desktop.get()
                self.pending=destination/'Game'
            else:
                if action=='play' and not ready(folder):
                    self.show('import')
                    self.status.config(text='Install or open your game first. Then choose a mission.',fg=ACCENT)
                    return
                private_path(folder,new=False)
                args=[ROOT/'war_pc.py',action,'--data',folder]
                if action=='play':
                    if mission not in self.missions:raise ValueError('Unknown mission.')
                    args.extend(['--mission',mission])
                    if network:
                        role,group,ip=self.role.get(),self.group.get().strip().upper(),self.ip.get().strip()
                        code=self.room.get().strip().lower()
                        lan.check(role,group,ip,code)
                        args.extend(['--lan-role',role,'--lan-group',group,'--lan-ip',ip])
                jobs=[('Running the game' if action=='play' else 'Checking the installation',args)]
        except (ValueError,OSError) as exc:
            self.status.config(text=str(exc),fg=ACCENT)
            return
        self.busy=True
        for w in self.inputs+self.actions+list(self.tabs.values()):w.config(state='disabled')
        total=len(jobs)+(2 if action=='import' else 0)
        self.progress.configure(maximum=total,value=0)
        self.status.config(text='Getting ready...',fg=MUTED)
        def worker():
            warning=''
            try:
                if action=='import':
                    self.messages.put(('stage',1,'Checking and copying your game files'))
                    install.install_media(destination,disk,rom)
                run_steps(jobs,lambda n,title:self.messages.put(('stage',n+int(action=='import'),title)),code=code)
                if action=='import':
                    self.messages.put(('stage',total,'Installing Mission Select and the bundled tools'))
                    exe=install.copy_launcher(destination)
                    if desktop:
                        try:install.shortcut(exe)
                        except (OSError,ValueError,subprocess.SubprocessError):
                            warning='Installed successfully. Windows could not save the shortcut. Open '+str(exe)
            except Exception as exc:
                self.messages.put(('error',0,str(exc)))
            else:
                if warning:self.messages.put(('warning',total,warning))
                else:self.messages.put(('done',total,action))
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
                for w in self.inputs+self.actions+list(self.tabs.values()):w.config(state='normal')
                if kind=='error':
                    self.status.config(text=text[:145],fg=ACCENT)
                    if len(text)>145:messagebox.showerror('WAR Resurgence',text,parent=self.root)
                else:
                    if text=='import' or kind=='warning':self.data.set(str(self.pending))
                    self.show('play')
                    self.progress.configure(value=0)
                    note='Game closed. Your settings are saved locally.' if text=='play' else 'Ready. Press N for the campaign or choose a mission.'
                    if kind=='warning':note=text
                    try:remember(self.data.get())
                    except (OSError,ValueError):note+=' The launcher could not remember this folder.'
                    self.status.config(text=note,fg=ACCENT)
                self.pending=None
        except Empty:pass
        self.root.after(100,self.poll)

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
