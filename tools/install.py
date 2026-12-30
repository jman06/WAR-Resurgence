"""Portable install layout. All paths are local and every new output is exclusive."""
import hashlib
import os
from pathlib import Path
import shutil
import stat
import struct
import subprocess
import sys
import tempfile
import zipfile
import zlib

import prepare_local as local
import import_owned_media as media

ROOT=local.PUBLIC

def target(value):
    if not str(value).strip() or not Path(value).is_absolute():
        raise ValueError('Choose a local install folder.')
    path=local.local(value,missing=True)
    if path.is_relative_to(ROOT) or ROOT.is_relative_to(path):
        raise ValueError('Choose an install folder outside the launcher folder.')
    if path.exists() and (not path.is_dir() or any(path.iterdir())):
        raise ValueError('Use a new or empty folder. Existing installations can be opened from the Missions tab.')
    return path

def copy_new(source,dest):
    dest.parent.mkdir(parents=True,exist_ok=True)
    with source.open('rb') as src,dest.open('xb') as dst:
        shutil.copyfileobj(src,dst,1024*1024)

DISK_SIZE=239327656

def copy_disk(source,dest):
    if source.suffix.lower()=='.chd':
        copy_new(source,dest)
        media.validate_chd(dest)
        return
    if source.suffix.lower()!='.zip':
        raise ValueError('Select the ZIP containing your CHD.')
    try:
        # Bound directory memory before ZipFile builds the index. Multi-volume
        # and ZIP64 containers are outside this installer's 4 GiB input limit.
        with source.open('rb') as f:
            f.seek(max(0,source.stat().st_size-65557))
            tail=f.read()
        position=tail.rfind(b'PK\x05\x06')
        if position<0 or len(tail)-position<22:
            raise ValueError('Cannot read the CHD ZIP. Check the archive and try again.')
        disks,first,count,total,size=struct.unpack_from('<HHHHI',tail,position+4)
        if (disks or first or count!=total or total>512 or size>1024**2 or
                (position>=20 and tail[position-20:position-16]==b'PK\x06\x07')):
            raise ValueError('Choose a standard single-part ZIP with up to 512 files.')
        with zipfile.ZipFile(source) as archive:
            if len(archive.infolist())>512:
                raise ValueError('Too many files in the CHD ZIP.')
            candidates=[]
            for entry in archive.infolist():
                name=entry.filename.replace('\\','/')
                if entry.is_dir() or not name.lower().endswith('.chd'):continue
                if (entry.orig_filename!=entry.filename or ':' in name or
                        any(part in ('','.','..') for part in name.split('/')) or
                        stat.S_IFMT(entry.external_attr>>16) not in (0,stat.S_IFREG) or entry.flag_bits&1):
                    raise ValueError('The CHD ZIP contains an unsafe or encrypted disk entry.')
                if entry.file_size==DISK_SIZE:
                    if entry.compress_type not in (zipfile.ZIP_STORED,zipfile.ZIP_DEFLATED):
                        raise ValueError('Use a ZIP with standard compression for the CHD.')
                    candidates.append(entry)
            if len(candidates)>8:
                raise ValueError('Too many matching disks in the CHD ZIP.')
            # The ZIP name is never used as a destination. Only one bounded
            # candidate is on disk at a time, even in a multi-revision archive.
            for entry in candidates:
                with archive.open(entry) as src,dest.open('xb') as dst:
                    shutil.copyfileobj(src,dst,1024*1024)
                try:
                    media.validate_chd(dest)
                except ValueError:
                    dest.unlink()
                    continue
                return
    except (zipfile.BadZipFile,NotImplementedError,EOFError,zlib.error) as exc:
        raise ValueError('Cannot read the CHD ZIP. Check the archive and try again.') from exc
    raise ValueError('No supported CHD found. Choose the ZIP containing the original WAR 1.5 disk, separate from the ROM ZIP.')

def install_media(path,chd,rom):
    path=target(path)
    chd=media.checked_file(chd,4*1024**3)
    rom=media.checked_file(rom,8*1024**2)
    if chd.samefile(rom):
        raise ValueError('Choose separate CHD and ROM archives.')
    if shutil.disk_usage(path.parent).free < 7*1024**3:
        raise ValueError('Select a drive with at least 7 GB of free space.')
    with tempfile.TemporaryDirectory(dir=path.parent) as tmp:
        folder=Path(tmp)/'Media'
        folder.mkdir()
        copy_new(rom,folder/'roms.zip')
        media.validate_zip(folder/'roms.zip')
        copy_disk(chd,folder/'disk.chd')
        target(path).mkdir(exist_ok=True)
        folder.rename(path/'Media')

def copy_launcher(path):
    manifest=local.validate_public()
    dest=path/'Launcher'
    dest.mkdir()
    for name in (*manifest['files'],'PUBLIC-MANIFEST.json'):
        copy_new(local.member(ROOT,name),dest/name)
    runtime=ROOT/'runtime'
    if runtime.exists():
        # Ignore no extra executable or dependency. Only ship the locked set.
        index=local.read_json(ROOT/'tools/windows-runtime.json')
        records={}
        for base,dirs,files in os.walk(local.local(runtime)):
            for name in [*dirs,*files]:
                f=Path(base)/name
                info=f.lstat()
                if stat.S_ISLNK(info.st_mode) or getattr(info,'st_file_attributes',0)&0x400:
                    raise ValueError('Unexpected link in the bundled tools.')
            for name in files:
                if name.endswith(('.pyc','.pyo')):continue
                f=Path(base)/name
                records[f.relative_to(runtime).as_posix()]=f
        digest=hashlib.sha256()
        if len(records)!=index['count']:raise ValueError('Extract a fresh copy of the Windows ZIP before installing.')
        for rel,f in sorted(records.items()):
            out=dest/'runtime'/rel
            copy_new(f,out)
            digest.update((local.fingerprint(out)+'  '+rel+'\n').encode('utf-8'))
        if digest.hexdigest()!=index['sha256']:
            raise ValueError('The copied tool files differ from the portable release. Extract a fresh Windows ZIP.')
    return dest/'WAR-PC.exe'

# Paths arrive as data in environment variables, never as PowerShell code.
# The shell resolves the current user's Desktop, including redirected folders.
SHORTCUT=r"""
$ErrorActionPreference='Stop'
$shell=New-Object -ComObject WScript.Shell
$desktop=$env:LINK_DESTINATION
if(!$desktop){$desktop=[Environment]::GetFolderPath('DesktopDirectory')}
if(!$desktop -or !(Test-Path -LiteralPath $desktop -PathType Container)){throw 'Desktop unavailable'}
for($i=1;$i -le 99;$i++){
    $name=if($i -eq 1){'WAR Resurgence.lnk'}else{"WAR Resurgence ($i).lnk"}
    $file=Join-Path $desktop $name
    if(Test-Path -LiteralPath $file){
        $old=$shell.CreateShortcut($file)
        if($old.TargetPath -eq $env:LINK_APP -and $old.Arguments -eq $env:LINK_ARGS){exit 0}
        continue
    }
    $link=$shell.CreateShortcut($file)
    $link.TargetPath=$env:LINK_APP
    $link.WorkingDirectory=Split-Path -LiteralPath $env:LINK_APP
    $link.IconLocation=$env:LINK_APP+',0'
    $link.Arguments=[string]$env:LINK_ARGS
    $link.Description='WAR Resurgence - Mission Select'
    $link.Save()
    if(!(Test-Path -LiteralPath $file -PathType Leaf)){throw 'Link was not saved'}
    exit 0
}
throw 'No available shortcut name'
"""

def shortcut(exe,*,desktop=None):
    exe=local.file(exe)
    args='' if (exe.parent/'runtime').is_dir() else subprocess.list2cmdline(['--python',sys.executable,'gui'])
    env=dict(os.environ,LINK_APP=str(exe),LINK_ARGS=args,LINK_DESTINATION=str(desktop or ''))
    cmd=Path(os.environ['SystemRoot'])/'System32/WindowsPowerShell/v1.0/powershell.exe'
    subprocess.run([str(cmd),'-NoProfile','-NonInteractive','-Command',SHORTCUT],env=env,
                   check=True,timeout=25,stdin=subprocess.DEVNULL,stdout=subprocess.PIPE,
                   stderr=subprocess.PIPE,creationflags=subprocess.CREATE_NO_WINDOW)
