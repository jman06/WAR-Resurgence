"""Build only the media-free Windows x64 entry point with a local compiler."""
import argparse
from pathlib import Path
import subprocess
import os
import sys

sys.dont_write_bytecode = True
sys.path.insert(0,str(Path(__file__).resolve().parent/'tools'))
import prepare_local as local

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--toolchain',type=Path,required=True)
    args=parser.parse_args()
    root=Path(__file__).resolve().parent
    compiler=local.file(args.toolchain/'gcc.exe')
    target=root/'WAR-PC.exe'
    if target.exists():raise ValueError('Preserve the existing launcher')
    command=[str(compiler),'-std=c11','-O3','-Wall','-Wextra','-Werror','-municode',
             '-mwindows','-s','-Wl,--no-insert-timestamp',str(root/'launcher.c'),'-o',str(target),
             '-lcomdlg32','-ladvapi32','-luser32']
    subprocess.run(command,cwd=root,check=True,timeout=120,
        creationflags=subprocess.CREATE_NO_WINDOW if os.name=='nt' else 0)
    print('Built media-free launcher:',target)

if __name__=='__main__':main()
