"""Validate owner-supplied WAR media and import ROMs into a new private folder.

Only the verified March 23 disk encoding is currently supported. This does not
download, execute, distribute or patch game content. Disk extraction and local
guest-code generation are later steps using reviewed, fingerprinted tools.
"""
import argparse
import hashlib
import json
from pathlib import Path
import stat
import struct
import zipfile

CHD_SHA256 = '45132ec7aed1dac9ca05221d033dadbd888d9958a1bfeb60b1ac0e88007f5809'
RAW_SHA1 = '03af8f84651269a7d6c36ef22f24aad552ef0338'
EXPECTED = {
    'warsnd.106': (32768, 'f6e8405cfa604528c0224401bc374a6df9caccef',
        '48cd4ef54890c9d03292b3f4230346dd622e6529d0e40157c655e4edf9e8e2ce'),
    'warboot.v19': (524288, 'd3b8cccdca83f0ecb49aa7993864cfdaa4e5c6f0',
        '031312ebd31f69bc24924368394052709d8a4c2d2889b43e90a960422be53dc6'),
    'war42ce.bin': (524288, '0d8b4ce1e4b1132689796c4374aa54447b9a3369',
        '8ee09207ed86a24db5bf3a144153c51772230a69d8f68a10fbe30704bf7bd634'),
}


def checked_path(path, *, exists=True):
    text = str(path)
    if not text or len(text)>1024 or text.startswith(('\\\\','//')) or '\x00' in text:
        raise ValueError('A bounded local path is required')
    path = Path(path).absolute()
    if any(part in ('.','..') or ':' in part for part in path.parts[1:]):
        raise ValueError('Path traversal and alternate streams are not supported')
    for part in (path, *path.parents):
        try:
            info = part.lstat()
        except FileNotFoundError:
            if exists or part != path:
                raise ValueError('Path does not exist') from None
            continue
        if stat.S_ISLNK(info.st_mode) or getattr(info, 'st_file_attributes', 0) & 0x400:
            raise ValueError('Links and reparse points are not supported')
    return path


def checked_file(path, maximum):
    path = checked_path(path)
    info = path.stat()
    if not stat.S_ISREG(info.st_mode) or not 0 < info.st_size <= maximum:
        raise ValueError('Input must be a bounded regular file')
    return path


def validate_chd(path):
    path = checked_file(path, 4 * 1024**3)
    with path.open('rb') as stream:
        header = stream.read(124)
        if len(header) != 124 or header[:8] != b'MComprHD' or struct.unpack_from('>II', header, 8) != (124, 5):
            raise ValueError('Expected a CHD v5 disk')
        stream.seek(0)
        fingerprint = hashlib.file_digest(stream, 'sha256').hexdigest()
    if fingerprint != CHD_SHA256:
        raise ValueError('Unsupported or modified disk; only the verified March 23 WAR 1.5 encoding is supported')
    return path, fingerprint


def validate_zip(path, expected=EXPECTED):
    path = checked_file(path, 8 * 1024**2)
    contents = {}
    with zipfile.ZipFile(path) as archive:
        entries = archive.infolist()
        if not 1 <= len(entries) <= 8:
            raise ValueError('ROM archive entry count exceeds bounds')
        total = 0
        for entry in entries:
            name = entry.filename
            mode = (entry.external_attr >> 16) & 0xffff
            if name not in expected or name in contents or entry.orig_filename != name or entry.is_dir() or \
                    entry.flag_bits & 1 or entry.compress_type not in (zipfile.ZIP_STORED, zipfile.ZIP_DEFLATED) or \
                    stat.S_ISLNK(mode) or (mode and stat.S_IFMT(mode) not in (0, stat.S_IFREG)):
                raise ValueError('Unknown, duplicate, linked, encrypted or unsafe ROM entry')
            size, digest, strong_digest = expected[name]
            if entry.file_size != size or not 0 < entry.compress_size <= 1024**2:
                raise ValueError('ROM size exceeds its exact expected bounds')
            total += size
            if total > 4 * 1024**2:
                raise ValueError('ROM archive exceeds total bounds')
            with archive.open(entry) as stream:
                content = stream.read(size + 1)
                if len(content) != size or stream.read(1):
                    raise ValueError('Truncated or oversized ROM')
            if hashlib.sha1(content).hexdigest() != digest or hashlib.sha256(content).hexdigest() != strong_digest:
                raise ValueError('ROM fingerprint does not match the supported revision')
            contents[name] = content
    if 'warsnd.106' not in contents or 'warboot.v19' not in contents:
        raise ValueError('The sound ROM and verified boot ROM are required')
    return contents


def import_media(chd, rom_zip, destination):
    chd, fingerprint = validate_chd(chd)
    contents = validate_zip(rom_zip)
    destination = checked_path(destination, exists=False)
    if destination.exists():
        raise FileExistsError('Choose a new private import folder')
    # Validate all untrusted data before creating output. Exclusive creation
    # keeps earlier media/checkpoints intact. Disk is referenced, never copied.
    destination.mkdir()
    marker = destination / 'IMPORT-INCOMPLETE.txt'
    with marker.open('x', encoding='ascii') as stream:
        stream.write('Private import in progress; do not use until manifest exists.\n')
    for name, content in contents.items():
        with (destination / name).open('xb') as stream:
            stream.write(content)
    manifest = dict(version=1, disk_path=str(chd), disk_sha256=fingerprint, raw_sha1=RAW_SHA1,
                    rom_sha256={name: hashlib.sha256(data).hexdigest() for name, data in contents.items()},
                    scope='Private owner-supplied inputs only; no disk extraction or generated guest code yet.')
    with (destination / 'private-media.json').open('x', encoding='utf-8') as stream:
        json.dump(manifest, stream, indent=2)
    marker.unlink()
    return manifest


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--chd', required=True, type=Path)
    parser.add_argument('--rom-zip', required=True, type=Path)
    parser.add_argument('--output', required=True, type=Path)
    args = parser.parse_args()
    try:
        result = import_media(args.chd, args.rom_zip, args.output)
    except (ValueError, OSError, zipfile.BadZipFile) as error:
        parser.exit(1, f'Media import rejected: {error}\n')
    print(f'Validated {len(result["rom_sha256"])} original ROMs and supported disk. Private manifest saved.')
