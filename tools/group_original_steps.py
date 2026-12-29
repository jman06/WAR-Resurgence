"""Group only checked register bookkeeping; never rewrite guest instructions."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import stat
import struct

MAX_FILE=64*1024*1024
STEP=re.compile(r'war_step\(0x([A-Fa-f0-9]{8})u, ([01])\);')
COMMENT=re.compile(r'^\s*// 0x([A-Fa-f0-9]{8}):[^\r\n]*(?:\r?\n|$)')
SAFE_SPECIAL={0,2,3,4,6,7,16,17,18,19,0x21,0x23,0x24,0x25,0x26,0x27,0x2a,0x2b,0x2d,0x2f,0x38,0x3a,0x3b,0x3c,0x3e,0x3f}
SAFE_IMMEDIATE={9,10,11,12,13,14,15,25}
SAFE_IDENTIFIERS={'ctx','ADD32','SUB32','S32','U32','S64','U64','SIGNED','hi','lo'}

def digest(data):return hashlib.sha256(data).hexdigest()

def read_file(path,limit=MAX_FILE):
    info=path.lstat()
    if not stat.S_ISREG(info.st_mode) or getattr(info,'st_file_attributes',0)&stat.FILE_ATTRIBUTE_REPARSE_POINT or not 0<info.st_size<=limit:
        raise ValueError('Bounded ordinary local input required')
    return path.read_bytes()

def observation_bits(text):
    begin=text.find('war_step_observation_sites[32768] = {')
    end=text.find('};',begin)
    if begin<0 or end<0:raise ValueError('Unsupported observation table')
    table=text[begin:end].split('{',1)[1]
    table=re.sub(r'/\*.*?\*/|//[^\r\n]*','',table,flags=re.DOTALL)
    rows=[]
    for record in table.split(','):
        if not record.strip():continue
        match=re.fullmatch(r'\s*\[([0-9]+)\]\s*=\s*(0x[0-9a-fA-F]+)\s*',record)
        if not match:raise ValueError('Unsupported observation initializer')
        rows.append(match.groups())
    if not 1<=len(rows)<=32768:raise ValueError('Observation table exceeds bounds')
    result=bytearray(32768);seen=set()
    for key,value in rows:
        index=int(key);value=int(value,16)
        if not 0<=index<32768 or not 0<=value<=255 or index in seen:raise ValueError('Invalid observation record')
        seen.add(index);result[index]=value
    return bytes(result)

def observed(pc,table):
    if pc==0x80011050 or pc&3 or not 0x80000000<=pc<0x80100000:return True
    index=(pc-0x80000000)>>2
    return bool(table[index>>3]&(1<<(index&7)))

def safe_word(word):
    opcode=word>>26
    rs,rt,rd,shift=(word>>21)&31,(word>>16)&31,(word>>11)&31,(word>>6)&31
    if opcode in SAFE_IMMEDIATE:return opcode!=15 or rs==0
    if opcode!=0 or word&63 not in SAFE_SPECIAL:return False
    function=word&63
    if function in (0,2,3,0x38,0x3a,0x3b,0x3c,0x3e,0x3f):return rs==0
    if function in (16,18):return rs==rt==shift==0
    if function in (17,19):return rt==rd==shift==0
    return shift==0

def safe_body(body,pc):
    comment=COMMENT.match(body)
    if not comment or int(comment[1],16)!=pc:return False
    body=body[comment.end():]
    # Only assignments to owned guest registers and pure integer macros.
    # Control, calls, labels, declarations, memory and all extra hooks split runs.
    if any(c in body for c in '{}?:[]"\\') or '++' in body or '--' in body or not re.fullmatch(r'[A-Za-z0-9_\s;(),.+&^|~!=<>-]*',body):return False
    identifiers=re.findall(r'\b[A-Za-z_][A-Za-z0-9_]*\b',re.sub(r'0[xX][0-9A-Fa-f]+[uUlL]*|\b[0-9]+[uUlL]*\b','0',body))
    if any(name not in SAFE_IDENTIFIERS and not re.fullmatch(r'r(?:[0-9]|[12][0-9]|3[01])',name) for name in identifiers):return False
    for statement in body.split(';'):
        if statement.strip() and not re.match(r'^\s*ctx->(?:r(?:[0-9]|[12][0-9]|3[01])|hi|lo)\s*=(?!=)',statement):return False
    return True

def transform(text,payload,table):
    if not isinstance(text,str) or len(text)>MAX_FILE or 'war_steps_group_' in text:raise ValueError('Fresh bounded generated C required')
    matches=list(STEP.finditer(text))
    if len(matches)>1000000:raise ValueError('Instruction-hook bound exceeded')
    nodes=[]
    for i,match in enumerate(matches):
        pc=int(match[1],16);end=matches[i+1].start() if i+1<len(matches) else len(text)
        offset=pc-0x80000000
        line_start=text.rfind('\n',0,match.start())+1
        eligible=(match[2]=='0' and not text[line_start:match.start()].strip() and
            not observed(pc,table) and 0<=offset<=len(payload)-4)
        if eligible:
            word=struct.unpack_from('<I',payload,offset)[0]
            eligible=safe_word(word) and safe_body(text[match.end():end],pc)
        nodes.append((match,pc,eligible))
    groups=[];i=0
    while i<len(nodes):
        if not nodes[i][2]:i+=1;continue
        j=i+1
        while j<len(nodes) and j-i<8 and nodes[j][2] and nodes[j][1]==nodes[j-1][1]+4:j+=1
        if j-i>=2:groups.append((i,j))
        i=j
    edits=[];audit=[]
    for serial,(i,j) in enumerate(groups):
        first=nodes[i][1];name=f'war_steps_group_{first:08X}_{serial}'
        declaration=f';\n    const bool {name}=war_step_try_group(0x{first:08X}u, {j-i});\n    '
        for n in range(i,j):
            match=nodes[n][0];prefix=(declaration if n==i else '')+f'if (!{name}) '
            edits.append((match.start(),prefix))
        audit.append(dict(first=f'0x{first:08X}',count=j-i,
            original_words=[f'0x{struct.unpack_from("<I",payload,nodes[n][1]-0x80000000)[0]:08X}' for n in range(i,j)]))
    out=text
    for offset,prefix in reversed(edits):out=out[:offset]+prefix+out[offset:]
    restored=re.sub(r';\n    const bool war_steps_group_[A-F0-9]{8}_[0-9]+=war_step_try_group\(0x[A-F0-9]{8}u, [2-8]\);\n    ','',out)
    restored=re.sub(r'if \(!war_steps_group_[A-F0-9]{8}_[0-9]+\) ','',restored)
    if restored!=text:raise ValueError('Bookkeeping edits changed original generated text')
    return out,audit

def process(directory,source):
    source=source.resolve(strict=True)
    if source!=Path(__file__).resolve().parents[1]:raise ValueError('Use this tool only with its owning source tree')
    directory=directory.resolve(strict=True)
    try:directory.relative_to(source/'work')
    except ValueError:raise ValueError('Generation output must be within the owning workspace') from None
    layout=json.loads(read_file(directory/'layout.json',8*1024*1024).decode('utf-8'))
    # Synthetic fixture generation stays on its original per-instruction route.
    if layout.get('fixture') or any(f.get('name')=='fixture_return' for f in layout['functions']):return
    payload=read_file(directory/'payload.bin',16*1024*1024)
    table=observation_bits(read_file(source/'step_observation_sites.h',1024*1024).decode('utf-8'))
    generated=directory/'generated';paths=sorted(generated.glob('funcs_*.c'))
    if not 1<=len(paths)<=256:raise ValueError('Generated source count exceeds bounds')
    prepared=[];records=[];total=0
    for path in paths:
        original=read_file(path);total+=len(original)
        if total>128*1024*1024:raise ValueError('Total generated source exceeds bounds')
        out,audit=transform(original.decode('utf-8'),payload,table)
        encoded=out.encode('utf-8')
        if len(encoded)>MAX_FILE:raise ValueError('Grouped source exceeds bounds')
        prepared.append((path,encoded))
        records.append(dict(file=path.name,original_sha256=digest(original),grouped_sha256=digest(encoded),groups=audit))
    report=directory/'grouped-steps.json'
    if report.exists():raise ValueError('Preserve existing generation audit')
    for path,data in prepared:path.write_bytes(data)
    with report.open('x',encoding='utf-8') as stream:json.dump(dict(payload_sha256=digest(payload),files=records,
        scope='Only checked unobserved nontrapping register runs; every instruction body, branch, delay slot and existing hook retained. Exact original C is reconstructed by removing declared bookkeeping guards.'),stream,separators=(',',':'))
    print('Grouped checked integer runs:',sum(len(r['groups']) for r in records),'original instruction bodies unchanged')

if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('directory',type=Path);parser.add_argument('source',type=Path)
    args=parser.parse_args();process(args.directory,args.source)
