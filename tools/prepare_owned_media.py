"""Prepare a new private WAR build from validated owner-supplied media.

Only fixed fingerprinted media and the existing fingerprinted decoder are
supported. No network, dynamic import, shell command or guest code runs here.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import stat
import struct
import subprocess
import sys
import zipfile
import import_owned_media as media

RAW_BYTES=3228696576
RAW_SHA256='7225a09ed350b0a7f4fd59ce2fdf20d88454fe0b1822e19e720e25d5fc599d78'
READER_SHA256='91033c8b6f3b807abb14228aafd661b8acb91abdd8db9d78fbd7ef16e371d1a3'
LEGACY_READER_SHA256='1d5780bc83d93a02c26353c7d5e1893b11e9102ae2b8f7903c8d4029e3245ee7'
ASSETS={
    'CODE/vmunix':(0x01000020,1170972),
    'logo/textures.rom':(0x010001A4,87376),
    'logo/texdef.rom':(0x010001A3,128),
    'logo/plateox2.3df':(0x010001A7,87504),
    'e1m1/worlds.rom':(0x01000128,613394),
    'diag/diag_lr.bnk':(0x01000024,7620),
    'audio/attract1.bnk':(0x0100032F,642970),
}

def fingerprint(path):
    with path.open('rb') as stream:return hashlib.file_digest(stream,'sha256').hexdigest()

def validate_raw(path):
    path=media.checked_file(path,RAW_BYTES)
    if path.stat().st_size!=RAW_BYTES or fingerprint(path)!=RAW_SHA256:
        raise ValueError('Unsupported or changed raw disk')
    if os.name=='nt' and not path.stat().st_file_attributes&stat.FILE_ATTRIBUTE_READONLY:
        raise ValueError('The verified raw disk must be read-only')
    return path

def sectors(stream,lba,count):
    if type(lba) is not int or type(count) is not int or lba<0 or not 0<count<=2048 or lba>RAW_BYTES//512-count:
        raise ValueError('AFSYS sector request outside bounds')
    stream.seek(lba*512);data=stream.read(count*512)
    if len(data)!=count*512:raise ValueError('Truncated AFSYS sector data')
    return data

def contents(stream,header,copy,size):
    if len(header)!=512 or copy not in (0,1,2) or not 0<size<=2*1024*1024:
        raise ValueError('AFSYS copy metadata outside bounds')
    data=bytearray();remaining=size
    for index in range(20):
        lba,count=struct.unpack_from('<II',header,24+(copy*20+index)*8)
        if not lba:break
        if not count or lba>=RAW_BYTES//512 or count>RAW_BYTES//512-lba:
            raise ValueError('AFSYS extent outside disk')
        needed=min(count,(remaining+511)//512)
        while needed:
            take=min(needed,2048);part=sectors(stream,lba,take)
            copied=min(remaining,len(part));data.extend(part[:copied]);remaining-=copied
            lba+=take;needed-=take
        if not remaining:break
    if remaining:raise ValueError('AFSYS copy is truncated')
    return bytes(data)

def read_assets(raw):
    assets={};records=[]
    with raw.open('rb') as stream:
        home=sectors(stream,1,1)
        if struct.unpack_from('<II',home)!=(0xFEEDF00D,0x10005) or struct.unpack_from('<H',home,16)[0]!=20 or struct.unpack_from('<I',home,60)[0]!=8:
            raise ValueError('Unsupported AFSYS home block')
        indices=[]
        for copy,lba in enumerate(struct.unpack_from('<III',home,68)):
            header=sectors(stream,lba,1);identity,size=struct.unpack_from('<II',header)
            if identity!=0xF00DFACE or not 0<size<=1024*1024 or size%12:
                raise ValueError('Invalid AFSYS index')
            indices.append(contents(stream,header,copy,size))
        if any(index!=indices[0] for index in indices):raise ValueError('Redundant AFSYS indices disagree')
        index=indices[0]
        for name,(fid,length) in ASSETS.items():
            position=(fid&0xFFFFFF)*12
            if position>len(index)-12:raise ValueError('AFSYS file index outside directory')
            copies=[]
            for copy,lba in enumerate(struct.unpack_from('<III',index,position)):
                header=sectors(stream,lba,1)
                if struct.unpack_from('<II',header)!=(0xC0EDBABE,length) or header[12]!=fid>>24:
                    raise ValueError('Unsupported AFSYS file header')
                copies.append(contents(stream,header,copy,length))
            if any(data!=copies[0] for data in copies):raise ValueError('Redundant AFSYS files disagree')
            assets[name]=copies[0]
            records.append({'name':name,'bytes':length,'sha256':hashlib.sha256(copies[0]).hexdigest(),'matching_copies':3})
    return assets,records

def prepare(chd,rom_zip,destination,reader,raw_image=None):
    reader=media.checked_file(reader,65536);decoder=reader.read_bytes()
    if hashlib.sha256(decoder).hexdigest()!=READER_SHA256:raise ValueError('Unrecognized CHD decoder')
    chd,_=media.validate_chd(chd);media.validate_zip(rom_zip)
    raw=validate_raw(raw_image) if raw_image else None
    if raw is None and shutil.disk_usage(media.checked_path(Path(destination).parent)).free<RAW_BYTES+2*1024**3:
        raise ValueError('Insufficient space for private decoded media and build')
    manifest=media.import_media(chd,rom_zip,destination);destination=media.checked_path(destination)
    marker=destination/'PREPARE-INCOMPLETE.txt';marker.write_text('Private preparation incomplete. Do not build yet.\n')
    decoder_path=destination/'trusted-chd-decoder.py'
    with decoder_path.open('xb') as output:output.write(decoder)
    if raw is None:
        raw=destination/'warfa15.img'
        with (destination/'disk-decoding.log').open('xb') as output:
            subprocess.run([sys.executable,'-I',str(decoder_path),str(chd),str(raw)],
                stdin=subprocess.DEVNULL,stdout=output,stderr=subprocess.STDOUT,check=True,timeout=1200,
                creationflags=subprocess.CREATE_NO_WINDOW if os.name=='nt' else 0)
        if raw.stat().st_size!=RAW_BYTES or fingerprint(raw)!=RAW_SHA256:
            raise ValueError('Decoded disk differs from supported media')
        raw.chmod(stat.S_IREAD)
        raw=validate_raw(raw)
    assets,records=read_assets(raw);asset_root=destination/'assets';asset_root.mkdir()
    for name,data in assets.items():
        target=asset_root/name;target.parent.mkdir(parents=True,exist_ok=True)
        with target.open('xb') as output:output.write(data)
        target.chmod(stat.S_IREAD)
    if fingerprint(raw)!=RAW_SHA256:raise ValueError('Raw disk changed during preparation')
    if fingerprint(decoder_path)!=READER_SHA256 or media.validate_chd(chd)[1]!=manifest['disk_sha256']:
        raise ValueError('Input/tool changed during preparation')
    shutil.copy2(destination/'private-media.json',destination/'private-media-input.json')
    manifest.update(version=2,raw_path=str(raw),raw_sha256=RAW_SHA256,decoder_path=str(decoder_path),
        decoder_sha256=READER_SHA256,assets=records,asset_root=str(asset_root),
        scope='Private validated owner media; all seven build inputs match every redundant disk copy. Generated guest code remains private.')
    pending=destination/'private-media.pending.json'
    with pending.open('x',encoding='utf-8') as output:json.dump(manifest,output,indent=2)
    pending.replace(destination/'private-media.json');marker.unlink()
    return manifest

def build_inputs(root):
    root=media.checked_path(root);path=media.checked_file(root/'private-media.json',65536)
    if (root/'PREPARE-INCOMPLETE.txt').exists() or (root/'IMPORT-INCOMPLETE.txt').exists():
        raise ValueError('Incomplete private media preparation')
    manifest=json.loads(path.read_text(encoding='utf-8'))
    if not isinstance(manifest,dict) or manifest.get('version')!=2:
        raise ValueError('Unsupported private media manifest')
    chd,_=media.validate_chd(manifest.get('disk_path',''));raw=validate_raw(manifest.get('raw_path',''))
    decoder=media.checked_file(root/'trusted-chd-decoder.py',65536)
    # Legacy decoder files are provenance only here, never executed. The exact
    # verified raw-image SHA256 remains mandatory for every prepared import.
    if fingerprint(decoder) not in (READER_SHA256,LEGACY_READER_SHA256):raise ValueError('Prepared decoder changed')
    for name in ('warsnd.106','warboot.v19'):
        path=media.checked_file(root/name,media.EXPECTED[name][0])
        if fingerprint(path)!=media.EXPECTED[name][2]:raise ValueError('Prepared ROM changed')
    assets=media.checked_path(root/'assets')
    records=manifest.get('assets')
    if not isinstance(records,list) or len(records)!=len(ASSETS):raise ValueError('Build asset manifest invalid')
    expected={r.get('name'):r for r in records if isinstance(r,dict)}
    if set(expected)!=set(ASSETS):raise ValueError('Build asset names invalid')
    original,verified=read_assets(raw)
    authentic={row['name']:row['sha256'] for row in verified}
    for name,(_,length) in ASSETS.items():
        path=media.checked_file(assets/name,length)
        if path.stat().st_size!=length or fingerprint(path)!=authentic[name] or expected[name].get('sha256')!=authentic[name]:
            raise ValueError('Prepared build asset changed')
    if fingerprint(raw)!=RAW_SHA256:raise ValueError('Raw disk changed during build validation')
    return {'SoundRom':str(root/'warsnd.106'),'SourceChd':str(chd),'DiskImage':str(raw),
        'ChdReader':str(decoder),'ReuseAssets':str(assets)}

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--chd',type=Path);parser.add_argument('--rom-zip',type=Path)
    parser.add_argument('--output',type=Path);parser.add_argument('--reader',type=Path)
    parser.add_argument('--raw-image',type=Path);parser.add_argument('--build-inputs',type=Path)
    args=parser.parse_args()
    try:
        if args.build_inputs:
            if any(value is not None for value in (args.chd,args.rom_zip,args.output,args.reader,args.raw_image)):
                raise ValueError('Choose preparation or build-input validation')
            print(json.dumps(build_inputs(args.build_inputs)));return
        if any(value is None for value in (args.chd,args.rom_zip,args.output,args.reader)):
            raise ValueError('CHD, ROM ZIP, output and trusted reader are required')
        result=prepare(args.chd,args.rom_zip,args.output,args.reader,args.raw_image)
        print(f'Prepared {len(result["assets"])} privately owned build assets; all redundant copies matched.')
    except (ValueError,OSError,zipfile.BadZipFile,struct.error,subprocess.SubprocessError) as error:
        parser.exit(1,f'Private media preparation rejected: {error}\n')

if __name__=='__main__':main()
