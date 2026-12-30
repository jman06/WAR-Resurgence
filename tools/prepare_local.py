"""Prepare user-owned WAR media and build private execution code locally.

No game-derived source or executable is downloaded. Only the user-selected
supported CHD/ROM ZIP and local compiler are accepted. Output is a new private
directory outside the public package. No GUI or audio endpoint is opened here.
"""
import argparse
import ctypes
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import stat
import subprocess
import sys

sys.dont_write_bytecode = True
sys.path.insert(0,str(Path(__file__).resolve().parent))
import import_owned_media as media
import prepare_owned_media as owned
import prepare_native
import group_original_steps as grouped
import fuse_register_tail as fused

PUBLIC = Path(__file__).resolve().parents[1]
MAX_SOURCE = 64*1024**2
FLAGS = frozenset(('-std=c11','-O3','-DNDEBUG','-Wall','-Wextra','-Werror','-flto',
    '-fwrapv','-frounding-math','-ffp-contract=off','-DWAR_INLINE_FAST_STEP_CLOCK=1',
    '-DWAR_INLINE_STEP_DISPATCH=1','-DWAR_NATIVE_FAST_CLOCK_OWNER=1',
    '-DWAR_DCS_ONE_CYCLE_430=1','-DWAR_DCS_ENTRY_471=1'))
LINK_FLAGS = frozenset(('-O3','-DNDEBUG','-flto=2','-luser32','-lgdi32','-lwinmm',
    '-ld3d12','-ld3d11','-ldxgi','-ld3dcompiler','-ldxguid','-lcomctl32'))


def fingerprint(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def local(path, *, missing=False):
    text = os.fspath(path)
    if not text or len(text)>900 or text.startswith(('\\\\','//')) or '\0' in text or \
            any(p in ('.','..') for p in re.split(r'[\\/]', text)):
        raise ValueError('Use a bounded ordinary local path')
    path = Path(text).absolute()
    if any(':' in part for part in path.parts[1:]):
        raise ValueError('Alternate streams are unsupported')
    if os.name=='nt':
        api=ctypes.WinDLL('kernel32',use_last_error=True)
        api.GetDriveTypeW.argtypes=[ctypes.c_wchar_p]
        api.GetDriveTypeW.restype=ctypes.c_uint
        if api.GetDriveTypeW(path.anchor) not in (2,3):
            raise ValueError('Use a fixed or removable local drive')
    for item in (path, *path.parents):
        try:
            info = item.lstat()
        except FileNotFoundError:
            if missing and item == path:
                continue
            raise ValueError('Required local path is missing') from None
        if stat.S_ISLNK(info.st_mode) or getattr(info,'st_file_attributes',0)&0x400:
            raise ValueError('Links and reparse points are unsupported')
    return path


def file(path, maximum=MAX_SOURCE):
    path = local(path)
    info = path.stat()
    if not stat.S_ISREG(info.st_mode) or not 0<info.st_size<=maximum:
        raise ValueError('Use a bounded ordinary file')
    return path


def unique_object(pairs):
    value = {}
    for key, item in pairs:
        if key in value:
            raise ValueError('Duplicate metadata key')
        value[key] = item
    return value


def read_json(path, maximum=8*1024**2):
    return json.loads(file(path, maximum).read_text(encoding='utf-8'), object_pairs_hook=unique_object)


def member(root, name):
    if not isinstance(name,str) or not re.fullmatch(r'[A-Za-z0-9_./+-]{1,240}',name) or \
            name.startswith('/') or any(p in ('','.', '..') for p in name.split('/')):
        raise ValueError('Invalid relative package member')
    result = root/Path(*name.split('/'))
    if not result.absolute().is_relative_to(root.absolute()):
        raise ValueError('Package member escaped root')
    return result


def validate_public():
    manifest = read_json(PUBLIC/'PUBLIC-MANIFEST.json')
    entries = manifest.get('files')
    if manifest.get('version')!=1 or not isinstance(entries,dict) or not 1<=len(entries)<=4096:
        raise ValueError('Invalid public package manifest')
    for name, record in entries.items():
        path = file(member(PUBLIC,name))
        if not isinstance(record,dict) or path.stat().st_size!=record.get('bytes') or fingerprint(path)!=record.get('sha256'):
            raise ValueError('Public source/tool fingerprint changed')
    return manifest


def runner(command, out, name, *, seconds=600, env=None, accepted=(0,)):
    if not isinstance(command,list) or not 1<=len(command)<=256 or any(
            not isinstance(arg,str) or not arg or len(arg)>32768 or '\0' in arg for arg in command):
        raise ValueError('Bounded structured command required')
    log = out/(name+'.log')
    with log.open('xb') as stream:
        result = subprocess.run(command, cwd=out, stdin=subprocess.DEVNULL, stdout=stream,
            stderr=subprocess.STDOUT, timeout=seconds, env=env,
            creationflags=subprocess.CREATE_NO_WINDOW if os.name=='nt' else 0)
    if result.returncode not in accepted:
        raise RuntimeError(f'{name} failed with exit {result.returncode}; retain private log')
    return result.returncode


def prepare(chd, rom_zip, data, raw_image=None):
    validate_public()
    data = local(data, missing=True)
    if data.exists() or data.is_relative_to(PUBLIC) or PUBLIC.is_relative_to(data):
        raise ValueError('Choose a new private directory separate from the public package')
    chd=local(chd);rom_zip=local(rom_zip)
    if raw_image is not None:raw_image=local(raw_image)
    owned.prepare(chd, rom_zip, data, PUBLIC/'tools/chd_extract.py', raw_image)
    return data


def generate(data):
    validate_public()
    data = local(data)
    if data.is_relative_to(PUBLIC) or PUBLIC.is_relative_to(data):
        raise ValueError('Private generation must stay outside the public package')
    inputs = owned.build_inputs(data)
    original = data/'original'
    elf = file(Path(inputs['ReuseAssets'])/'CODE/vmunix', 2*1024**2)
    prepare_native.prepare(elf.read_bytes(), original)
    translator = file(PUBLIC/'translator/MidwayRecomp-WAR-v0.0.55.exe')
    runner([str(translator),'recompile.toml'], original, 'generation', seconds=600)
    log = file(original/'generation.log',8*1024**2).read_text(errors='replace')
    if any(word in log for word in ('Unhandled instruction','Unhandled branch','emitting stub',
                                   'stub return','stubbing','Error in recompiling')):
        raise ValueError('Incomplete local guest translation')
    paths = sorted((original/'generated').glob('funcs_*.c'))
    if not 1<=len(paths)<=256:
        raise ValueError('Missing or oversized local generated sources')
    payload = file(original/'payload.bin',16*1024**2).read_bytes()
    source = PUBLIC/'source/inputs/include-007'
    table = grouped.observation_bits(file(source/'step_observation_sites.h',1024**2).read_text())
    records = []
    fused_count = 0
    for path in paths:
        before = file(path).read_text()
        if 'RECOMP_FUNC void static_' in before:
            raise ValueError('Uninstrumented translated helper')
        after, groups = grouped.transform(before,payload,table)
        after, changed = fused.transform(after,payload,original)
        fused_count += changed
        path.write_text(after,encoding='utf-8',newline='\n')
        records.append(dict(file=path.name,sha256=fingerprint(path),groups=len(groups)))
    if fused_count != 1:
        raise ValueError('Exactly one validated private FIFO tail required')
    support = {name:fingerprint(original/name) for name in ('payload.bin','layout.h','dispatch.inc','generated/funcs.h','fifo_poll_tail741.h')}
    (original/'LOCAL-GENERATION.json').write_text(json.dumps(dict(version=1,files=records,support=support,
        private_game_derived=True, input_elf_sha256=fingerprint(elf)),indent=2)+'\n')
    print('Generated private guest code from the validated local disk:',len(paths),'units',flush=True)


def profile_helper(sites):
    pcs = sorted({pc for values in sites.values() for pc in values})
    if len(pcs)!=16 or any(type(pc) is not int or not 0<=pc<16384 for pc in pcs):
        raise ValueError('Invalid DSP observation-site metadata')
    declaration = ','.join(str(pc) for pc in pcs)
    return f'''/* Read-only private profile; no CPU/device state is changed. */
#include <stdio.h>
#include <stdlib.h>
static const unsigned local_dsp_sites674[16]={{{declaration}}};
static unsigned local_dsp_words674[16],local_dsp_conflicts674[16];
static uint64_t local_dsp_counts674[16];
static int local_dsp_profile_state674;
static const char *local_dsp_profile_path674;
static void local_dsp_write674(void) {{
    if(local_dsp_profile_state674!=1)return;
    FILE *f=fopen(local_dsp_profile_path674,"wbx");if(!f)return;
    fputs("{{\\\"version\\\":1,\\\"rows\\\":[",f);
    for(unsigned i=0;i<16;i++) {{
        if(i)fputc(',',f);
        fprintf(f,"{{\\\"pc\\\":%u,\\\"opcode\\\":%u,\\\"count\\\":%llu,\\\"conflict\\\":%u}}",
                local_dsp_sites674[i],local_dsp_words674[i],
                (unsigned long long)local_dsp_counts674[i],local_dsp_conflicts674[i]);
    }}
    fputs("]}}\\n",f);fclose(f);
}}
static void local_dsp_observe674(unsigned pc,unsigned op) {{
    if(!local_dsp_profile_state674) {{
        local_dsp_profile_path674=getenv("WAR_LOCAL_DSP_PROFILE");
        local_dsp_profile_state674=local_dsp_profile_path674 && *local_dsp_profile_path674?1:-1;
        if(local_dsp_profile_state674==1 && atexit(local_dsp_write674))local_dsp_profile_state674=-1;
    }}
    if(local_dsp_profile_state674!=1)return;
    for(unsigned i=0;i<16;i++)if(local_dsp_sites674[i]==pc) {{
        if(!local_dsp_counts674[i])local_dsp_words674[i]=op;
        else if(local_dsp_words674[i]!=op)local_dsp_conflicts674[i]=1;
        if(local_dsp_counts674[i]!=UINT64_MAX)++local_dsp_counts674[i];
        return;
    }}
}}
'''


def bootstrap_static(text, sites):
    # The generic body is the inherited complete instruction switch. The local
    # bootstrap executes it with the real fetched word instead of any literal
    # firmware word. The final build restores compile-time specialization.
    start = text.index('\n#ifdef WAR_ADSP_STATIC_TEST_COUNT\nstatic void adsp_static327_word_')
    end = text.index('\n#endif',start)+len('\n#endif')
    text = text[:start]+text[end:]
    text = re.sub(r'        if\(op!=UINT32_C\(0x\{\{DSP_WORD_\d+\}\}\)\)return 0;\n','',text)
    text = re.sub(r'UINT32_C\(0x\{\{DSP_WORD_\d+\}\}\)', 'op', text)
    text = text.replace('    switch(c->ppc) {','    local_dsp_observe674(c->ppc,op);\n    switch(c->ppc) {')
    if '{{DSP_' in text:
        raise ValueError('Unresolved bootstrap firmware token')
    return profile_helper(sites)+text


def materialize(data, phase):
    runtime = data/('runtime-'+phase)
    shutil.copytree(PUBLIC/'source',runtime)
    site_info = read_json(runtime/'dsp-sites.json')
    sites = site_info['sites']
    values = {}
    if phase=='specialized':
        marker = read_json(data/'ACTIVE-DSP-PROFILE.json',4096)
        if marker.get('version')!=1:
            raise ValueError('Missing validated local DSP profile')
        path = file(member(data,marker.get('file')),65536)
        if fingerprint(path)!=marker.get('sha256'):
            raise ValueError('Local DSP observation changed')
        profile = read_json(path,65536)
        rows = profile.get('rows')
        wanted = {pc for pcs in sites.values() for pc in pcs}
        if profile.get('version')!=1 or not isinstance(rows,list) or len(rows)!=len(wanted):
            raise ValueError('Missing bounded local DSP profile')
        actual = {}
        for row in rows:
            if not isinstance(row,dict) or set(row)!= {'pc','opcode','count','conflict'} or \
                    type(row['pc']) is not int or row['pc'] not in wanted or row['pc'] in actual or \
                    type(row['opcode']) is not int or not 0<=row['opcode']<=0xffffff or \
                    type(row['count']) is not int or not 0<row['count']<=2**63 or row['conflict']!=0:
                raise ValueError('Incomplete, changed or invalid local firmware profile')
            actual[row['pc']] = row['opcode']
        for key, pcs in sites.items():
            words = {actual[pc] for pc in pcs}
            if len(words)!=1:
                raise ValueError('Local firmware alias sites disagree')
            values[key] = f'{words.pop():08x}'
    for template in runtime.rglob('*.inc.in'):
        text = file(template).read_text()
        if phase=='bootstrap':
            if template.name=='adsp_static327.inc.in':
                text = bootstrap_static(text,sites)
            else:
                text = '/* Bootstrap uses the full original generic interpreter. */\n'
        else:
            for key, value in values.items():
                text = text.replace('{{'+key+'}}',value)
            if '{{DSP_' in text:
                raise ValueError('Unresolved local firmware specialization')
        template.with_suffix('').write_text(text,encoding='utf-8',newline='\n')
    return runtime


def source_snapshot(runtime, original):
    host = {path.relative_to(runtime).as_posix():fingerprint(file(path))
            for path in runtime.rglob('*') if path.is_file()}
    generated = {path.relative_to(original).as_posix():fingerprint(file(path))
                 for path in original.rglob('*') if path.is_file() and path.suffix in ('.c','.h','.inc')}
    if len(host)>4096 or len(generated)>512:
        raise ValueError('Private source snapshot exceeds bounds')
    return dict(host=host,generated=generated)


def reusable_objects(data, runtime, original, gcc, count):
    parent=data/'build-bootstrap'
    if not (parent/'REBUILD-INPUTS.json').is_file():return None
    seal=read_json(parent/'REBUILD-INPUTS.json')
    if seal.get('version')!=1 or seal.get('compiler_sha256')!=fingerprint(gcc):return None
    current=source_snapshot(runtime,original)
    before=seal.get('sources')
    if not isinstance(before,dict) or before.get('generated')!=current['generated']:return None
    old=before.get('host')
    if not isinstance(old,dict) or set(old)!=set(current['host']):return None
    for name,value in current['host'].items():
        if old[name]!=value and Path(name).name not in ('adsp_static327.inc','adsp_one430.inc'):
            return None
    records=seal.get('objects')
    if not isinstance(records,dict) or len(records)!=count:return None
    result=[]
    for index in range(count):
        path=file(parent/f'unit-{index:03d}.obj')
        if fingerprint(path)!=records.get(path.name):return None
        result.append(path)
    return result


def build(data, toolchain, phase):
    validate_public()
    data = local(data)
    if data.is_relative_to(PUBLIC) or PUBLIC.is_relative_to(data):
        raise ValueError('Private builds must stay separate from the public package')
    toolchain = local(toolchain)
    gcc = file(toolchain/'gcc.exe')
    runtime = materialize(data,phase)
    spec = read_json(runtime/'build-host.json')
    units = spec.get('units')
    if spec.get('version')!=1 or not isinstance(units,list) or len(units)!=19:
        raise ValueError('Invalid host compilation specification')
    original = local(data/'original')
    generated = sorted((original/'generated').glob('funcs_*.c'))
    if not 1<=len(generated)<=256:
        raise ValueError('Local generation must complete before building')
    provenance = read_json(original/'LOCAL-GENERATION.json')
    records = provenance.get('files')
    if provenance.get('version')!=1 or not isinstance(records,list) or len(records)!=len(generated):
        raise ValueError('Invalid local translation provenance')
    expected = {row.get('file'):row.get('sha256') for row in records if isinstance(row,dict)}
    if len(expected)!=len(generated) or set(expected)!={path.name for path in generated} or any(
            fingerprint(file(path))!=expected[path.name] for path in generated):
        raise ValueError('Private translated source changed after generation')
    support = provenance.get('support')
    if not isinstance(support,dict) or set(support)!= {'payload.bin','layout.h','dispatch.inc','generated/funcs.h','fifo_poll_tail741.h'} or any(
            fingerprint(file(member(original,name)))!=value for name,value in support.items()):
        raise ValueError('Private generated layout/dispatch changed')
    out = data/('build-'+phase)
    out.mkdir(exist_ok=False)
    env = {k:v for k,v in os.environ.items() if not k.startswith(('WAR_','DCS_','GCOV_'))}
    env['PATH'] = str(toolchain)+os.pathsep+env.get('PATH','')
    objects = []
    all_units = []
    for unit in units:
        if set(unit)!= {'source','flags','includes'}:
            raise ValueError('Unexpected compilation field')
        flags = unit['flags']
        includes = unit['includes']
        if not isinstance(flags,list) or len(flags)>64 or any(flag not in FLAGS for flag in flags) or \
                not isinstance(includes,list) or len(includes)>16:
            raise ValueError('Unreviewed compilation arguments')
        flags = [f.replace('=1','=0') if phase=='bootstrap' and f.startswith(('-DWAR_DCS_ONE_CYCLE_430=','-DWAR_DCS_ENTRY_471=')) else f for f in flags]
        inherited = []
        for name in includes:
            root = member(runtime,name)
            # Removed game-only include roots are now empty; the private
            # generated/layout roots above supply their locally produced files.
            if not root.exists():
                root.mkdir(parents=True,exist_ok=False)
            inherited.append(local(root))
        roots = [original/'generated', original, *inherited]
        all_units.append((file(member(runtime,unit['source'])),flags,roots))
    generated_flags = spec.get('generated_flags')
    if not isinstance(generated_flags,list) or any(flag not in FLAGS for flag in generated_flags):
        raise ValueError('Unreviewed generated-code flags')
    include_names = spec.get('generated_includes')
    if not isinstance(include_names,list) or not 1 <= len(include_names) <= 16:
        raise ValueError('Bounded generated include roots required')
    generated_roots = [local(member(runtime,name)) for name in include_names]
    for path in generated:
        all_units.append((file(path),generated_flags,[original/'generated',original,*generated_roots]))
    cached=reusable_objects(data,runtime,original,gcc,len(all_units)) if phase=='specialized' else None
    reused=0
    for index, (path,flags,roots) in enumerate(all_units):
        obj = out/f'unit-{index:03d}.obj'
        # Only the two DSP units can include changed specialization bodies or
        # change their phase macros. All other inputs must match the sealed
        # generic build byte for byte before any object is reused.
        if cached is not None and path.name not in ('dcs.c','adsp2100.c'):
            shutil.copyfile(cached[index],obj);reused+=1
        else:
            command = [str(gcc),*flags,*['-I'+str(root) for root in roots],'-c',str(path),'-o',str(obj)]
            runner(command,out,f'compile-{index:03d}',env=env)
        objects.append(obj)
        if index%8==0:
            print('Prepared private unit',index+1,'of',len(all_units),flush=True)
    links = spec.get('link_flags')
    if not isinstance(links,list) or any(flag not in LINK_FLAGS for flag in links):
        raise ValueError('Unreviewed link flags')
    native = out/'war_startup.exe'
    # Libraries follow object inputs so ordinary static dependencies resolve.
    runner([str(gcc),*map(str,objects),*links,'-o',str(native)],out,'link',seconds=900,env=env)
    result = dict(version=1,lan_protocol=1,phase=phase,native=str(native),sha256=fingerprint(native),reused_objects=reused,
        locally_generated_game_code=True,public_distributable=False,gameplay_verified=False)
    (out/'BUILD-RESULT.json').write_text(json.dumps(result,indent=2)+'\n')
    (out/'REBUILD-INPUTS.json').write_text(json.dumps(dict(version=1,
        compiler_sha256=fingerprint(gcc),sources=source_snapshot(runtime,original),
        objects={obj.name:fingerprint(obj) for obj in objects}),indent=2)+'\n')
    print('Private local runtime built:',native,flush=True)
    return native


def capture_profile(data, budget):
    data = local(data)
    if type(budget) is not int or not 1<=budget<=27000000001:
        raise ValueError('Bounded local DSP observation budget required')
    native = file(data/'build-bootstrap/war_startup.exe')
    proof = read_json(data/'build-bootstrap/BUILD-RESULT.json')
    if fingerprint(native)!=proof['sha256']:
        raise ValueError('Private bootstrap fingerprint changed')
    inputs = owned.build_inputs(data)
    out = data/f'profile-run-{budget}'
    out.mkdir(exist_ok=False)
    target = local(data/f'dsp-profile-{budget}.json',missing=True)
    if target.exists():
        raise ValueError('Preserve earlier private DSP profile')
    env = {k:v for k,v in os.environ.items() if not k.startswith(('WAR_','DCS_','GCOV_'))}
    env['WAR_LOCAL_DSP_PROFILE'] = str(target)
    args = [str(native),str(data/'original/payload.bin'),'--sound-rom',inputs['SoundRom'],
        '--disk-image',inputs['DiskImage'],'--renderer','software','--dsp-static-ops',
        '--calibration-sweep-complete','--instruction-limit',str(budget),'--bounded-session-trace',
        '--no-live-audio']
    runner(args,out,'original-headless-observation',seconds=600,env=env,accepted=(3,))
    file(target,65536)
    profile = read_json(target,65536)
    rows = profile.get('rows')
    if profile.get('version')!=1 or not isinstance(rows,list) or len(rows)!=16 or any(
            not isinstance(row,dict) or row.get('count',0)<=0 or row.get('conflict')!=0 for row in rows):
        raise ValueError('DSP observation incomplete or conflicting; preserved without specialization')
    marker = data/'ACTIVE-DSP-PROFILE.json'
    with marker.open('x',encoding='utf-8') as stream:
        json.dump(dict(version=1,file=target.name,sha256=fingerprint(target),budget=budget),stream,indent=2)
    print('Observed all16 private DSP sites through original bounded guest execution.',flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('step',choices=('prepare','generate','bootstrap','profile','specialized','all'))
    parser.add_argument('--data',type=Path,required=True)
    parser.add_argument('--chd',type=Path)
    parser.add_argument('--rom-zip',type=Path)
    parser.add_argument('--raw-image',type=Path)
    parser.add_argument('--toolchain',type=Path)
    parser.add_argument('--profile-budget',type=int,default=27000000001)
    args = parser.parse_args()
    try:
        if args.step in ('prepare','all'):
            if not args.chd or not args.rom_zip:
                raise ValueError('User-supplied supported CHD and ROM ZIP are required')
            prepare(args.chd,args.rom_zip,args.data,args.raw_image)
        if args.step in ('generate','all'):
            generate(args.data)
        if args.step in ('bootstrap','specialized','all'):
            if not args.toolchain:
                raise ValueError('Explicit existing local MinGW UCRT64 toolchain required')
            if args.step!='specialized':
                build(args.data,args.toolchain,'bootstrap')
        if args.step in ('profile','all'):
            capture_profile(args.data,args.profile_budget)
        if args.step in ('specialized','all'):
            build(args.data,args.toolchain,'specialized')
    except (ValueError,OSError,RuntimeError,subprocess.SubprocessError) as error:
        parser.exit(1,f'Private preparation stopped: {error}\n')


if __name__=='__main__':
    main()
