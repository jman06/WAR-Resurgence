"""Package an audited Windows tool set separately from Git and any game data."""
import argparse
import base64
import csv
import hashlib
from pathlib import Path
import stat
import sys
import zipfile
sys.path.insert(0,str(Path(__file__).resolve().parent))
import prepare_local as local

ROOT=Path(__file__).resolve().parents[1]
LOCK=ROOT/'tools/windows-runtime.json'
FOLDER='WAR-Resurgence-821'
PACKAGES=('numpy-2.5.5','soundfile-0.14.0','cffi-2.1.1','pycparser-3.12','typing_extensions-4.16.0')

def walk(root,folder):
    for p in sorted(folder.iterdir(),key=lambda f:f.name.lower()):
        if p.name=='__pycache__' or p.suffix in ('.pyc','.pyo'):continue
        info=p.lstat()
        if stat.S_ISLNK(info.st_mode) or getattr(info,'st_file_attributes',0)&0x400:
            raise ValueError('Linked runtime input')
        if p.is_dir():yield from walk(root,p)
        elif stat.S_ISREG(info.st_mode):yield p.relative_to(root).as_posix(),p
        else:raise ValueError('Invalid runtime input')

def library_files(site):
    for package in PACKAGES:
        record=local.file(site/(package+'.dist-info')/'RECORD')
        with record.open(encoding='utf-8',newline='') as f:
            for name,digest,_ in csv.reader(f):
                if '/tests/' in name or name.startswith(('../../Scripts/','numpy/testing/')) or name.endswith(('.pyc','.pyo')):continue
                if name in (package+'.dist-info/INSTALLER',package+'.dist-info/REQUESTED',package+'.dist-info/RECORD'):continue
                if any(x in ('','.','..') or ':' in x or '\\' in x for x in name.split('/')):
                    raise ValueError('Unexpected wheel entry')
                p=local.local(site/name)
                actual=base64.urlsafe_b64encode(hashlib.sha256(p.read_bytes()).digest()).rstrip(b'=').decode()
                if digest!='sha256='+actual:raise ValueError('Wheel mismatch '+name)
                yield name,p

def tools(python,site,ucrt):
    for name in ('python.exe','python3.dll','python313.dll','vcruntime140.dll','vcruntime140_1.dll','LICENSE.txt'):
        yield 'python/'+name,local.file(python/name)
    for part in ('Lib','DLLs','tcl'):
        for name,p in walk(python,local.local(python/part)):
            if not name.endswith('/mypy.ini') and not name.startswith(('Lib/site-packages/','Lib/ensurepip/','Lib/idlelib/')):
                yield 'python/'+name,p
    for name,p in library_files(site):yield 'python/Lib/site-packages/'+name,p
    for part in ('bin','include','lib','share','x86_64-w64-mingw32'):
        for name,p in walk(ucrt,local.local(ucrt/part)):
            yield 'ucrt64/'+name,p

def inventory(python,site,ucrt):
    files={}
    seen=set()
    for name,path in tools(python,site,ucrt):
        if name.casefold() in seen or len(name)>190 or name.lower().endswith(('.chd','.106','.v19','.img','.rom','.bin','.log','.gcda','.dmp','.pdb','.ini','.zip')):
            raise ValueError('Unexpected runtime entry '+name)
        seen.add(name.casefold())
        files[name]=(path,local.fingerprint(path))
    digest=hashlib.sha256()
    for name,(_,sha) in sorted(files.items()):
        digest.update((sha+'  '+name+'\n').encode('utf-8'))
    return files,dict(count=len(files),sha256=digest.hexdigest(),gcc=files['ucrt64/bin/gcc.exe'][1],
                      python=files['python/python.exe'][1],packages=list(PACKAGES))

def package(python,site,ucrt,output):
    manifest=local.validate_public()
    files,signature=inventory(python,site,ucrt)
    if signature!=local.read_json(LOCK):
        raise ValueError('Tools differ from the reviewed Windows runtime. Review the new inventory before packaging.')
    if output.is_relative_to(ROOT) or output.exists() or output.suffix!='.zip':
        raise ValueError('Choose a fresh ZIP outside this checkout')
    public={name:(local.member(ROOT,name),rec['sha256']) for name,rec in manifest['files'].items()}
    public['PUBLIC-MANIFEST.json']=(ROOT/'PUBLIC-MANIFEST.json',local.fingerprint(ROOT/'PUBLIC-MANIFEST.json'))
    with zipfile.ZipFile(output,'x',compression=zipfile.ZIP_DEFLATED,compresslevel=6) as z:
        for prefix,entries in (('',public),('runtime/',files)):
            for name,(p,expected) in sorted(entries.items()):
                data=p.read_bytes()
                if hashlib.sha256(data).hexdigest()!=expected:raise ValueError('Input changed during packaging')
                entry=zipfile.ZipInfo(FOLDER+'/'+prefix+name,date_time=(2026,12,29,0,0,0))
                z.writestr(entry,data,compress_type=zipfile.ZIP_DEFLATED,compresslevel=6)
    print(output.name,output.stat().st_size,'bytes',local.fingerprint(output))

if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    for opt in ('python','site','ucrt','output'):
        parser.add_argument('--'+opt,required=True,type=Path)
    a=parser.parse_args()
    package(local.local(a.python),local.local(a.site),local.local(a.ucrt),local.local(a.output,missing=True))
