"""Hardware-sensitive profile selection. Only standard library code and aggregate timings."""
import ctypes, hashlib, json, math, os, platform, statistics, sys
from pathlib import Path

MODES = {
    "B": dict(workers=8, pin=False, resident=False),
    "A": dict(workers=8, pin=True, resident=False),
    "C": dict(workers=4, pin=False, resident=False),
    "D": dict(workers=8, pin=False, resident=True),
}
SCHEMA=1

def key(obj):
    return hashlib.sha256(json.dumps(obj,sort_keys=True,separators=(',',':'),allow_nan=False).encode()).hexdigest()

def machine(runtime, workload):
    """No usernames, serial numbers, environment contents, or network activity."""
    out=dict(schema=SCHEMA, os=platform.version(), arch=platform.machine(),
             logical=os.cpu_count(), cpu=platform.processor(), graphics=[],
             runtime=runtime, workload=workload, policy=key(MODES), ac=None, mask=None)
    if sys.platform=='win32':
        import winreg
        def query(path, value):
            with winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE,path) as reg:
                return winreg.QueryValueEx(reg,value)[0]
        try:
            out['cpu']=query(r'HARDWARE\DESCRIPTION\System\CentralProcessor\0','ProcessorNameString').strip()
        except OSError:
            pass
        base=r'SYSTEM\CurrentControlSet\Control\Class\{4d36e968-e325-11ce-bfc1-08002be10318}'
        try:
            with winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE,base) as reg:
                for idx in range(winreg.QueryInfoKey(reg)[0]):
                    sub=winreg.EnumKey(reg,idx)
                    if not sub.isdigit():continue
                    try:
                        out['graphics'].append([query(base+chr(92)+sub,k) for k in ('DriverDesc','DriverVersion')])
                    except OSError: pass
        except OSError: pass
        out['graphics'].sort()
        kernel=ctypes.WinDLL('kernel32')
        power=(ctypes.c_ubyte*12)()
        if kernel.GetSystemPowerStatus(ctypes.byref(power)) and power[0] in (0,1):out['ac']=int(power[0])
        proc=ctypes.c_size_t();system=ctypes.c_size_t()
        if kernel.GetProcessAffinityMask(ctypes.c_void_p(-1),ctypes.byref(proc),ctypes.byref(system)):
            out['mask']=hex(proc.value)
    return out

def eligible(spec):
    return bool(spec.get('cpu') and spec.get('logical') and spec.get('mask') and spec.get('graphics') and spec.get('ac') in (0,1))

def screen(controls, candidate):
    if len(controls)<2:return 'missing controls'
    for row in [*controls,candidate]:
        if row.get('exact') is not True or not row.get('valid'):return 'checkpoints or run invalid'
        for k in ('intro','play','p95'):
            v=row.get(k)
            if type(v) not in (float,int) or not math.isfinite(v) or v<=0:return 'invalid timing'
    if any(r['mode']!='B' for r in controls): return 'reference mismatch'
    best=lambda k:min(r[k] for r in controls)
    if any(max(r[k] for r in controls)>1.10*best(k) for k in ('play','intro')):return 'reference drift'
    if candidate['play']>.95*best('play'):return 'gameplay gain below 5%'
    if candidate['intro']>1.03*best('intro'):return 'intro regression'
    if candidate['p95']>1.05*best('p95'):return 'tail regression'
    return 'pass'

def select(rows):
    controls=[r for r in rows if r['mode']=='B']
    reasons={};qualified=[]
    for mode in ('A','C','D'):
        group=[r for r in rows if r['mode']==mode]
        issues=[screen(controls,r) for r in group]
        if not group: why='unmeasured'
        elif any(x!='pass' for x in issues): why=next(x for x in issues if x!='pass')
        elif len({r['id'] for r in group})<2:why='needs confirmation'
        elif mode=='D':why='requires live display check'
        else:
            why='qualified'
            qualified.append((statistics.median(r['play'] for r in group),mode))
        reasons[mode]=why
    return (min(qualified)[1] if qualified else 'B'), reasons

def save(path,host,rows):
    mode,reasons=select(rows)
    if not eligible(host): mode='B'
    data=dict(schema=SCHEMA,key=key(host),mode=mode,reasons=reasons)
    path=Path(path); tmp=path.with_suffix('.new')
    tmp.write_text(json.dumps(data,indent=2),encoding='utf-8');tmp.replace(path)
    return data

def read(path,host):
    if eligible(host):
        try:
            record=json.loads(Path(path).read_text(encoding='utf-8'))
            if (isinstance(record,dict) and record.get('schema')==SCHEMA and record.get('key')==key(host)
                and record.get('mode') in ('A','B','C')):
                return record['mode']
        except (OSError,ValueError,TypeError):pass
    return 'B'
