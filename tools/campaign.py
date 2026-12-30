"""Mission shortcuts for the supported revision. Work on a per-run copy."""
import hashlib
import struct

# Hotkey -> display name, local map identifier, address of its name.
LEVELS={
    'D':('Drop Zone','e1m1',0xf68fc),
    'O':('Outer Bunkers','e1m2',0xf68f4),
    'A':('The Arena','e2m1',0xf68ec),
    'G':('The Barracks','e2m2',0xf68e4),
    'F':('Factory Gates','e3m1',0xf68dc),
    'M':('Munitions Line','e3m2',0xf68d4),
    'H':('Hive Ship','e4m1',0xf68cc),
    'B':('Final Assault','e4m3',0xf61c4),
}
ORIGINAL_SHA256='e27d484c5f9aeae4fcb8d65c2faf6d36db63744f0aa4bb0fcacb261510fc2204'
CPU_MODES=('auto','os','performance','four')

def scenario(key,original,session):
    if key=='N':return original
    if key not in LEVELS:raise ValueError('Unknown mission')
    _,stage,offset=LEVELS[key]
    data=bytearray(original.read_bytes())
    if hashlib.sha256(data).hexdigest()!=ORIGINAL_SHA256:
        raise ValueError('Mission shortcuts need the supported March 23 game revision')
    if data[offset:offset+5]!=stage.encode()+b'\0' or struct.unpack_from('<I',data,0x11ac2c)[0]!=0x800f68b8:
        raise ValueError('Unrecognized mission table')
    struct.pack_into('<I',data,0x11ac2c,0x80000000+offset)
    target=session/'scenario.bin'
    with target.open('xb') as stream:stream.write(data)
    return target
