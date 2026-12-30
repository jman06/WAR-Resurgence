"""Media-free launcher: verified local execution files and saves stay private."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import sys

sys.dont_write_bytecode = True
sys.path.insert(0,str(Path(__file__).resolve().parent/'tools'))
import prepare_local as local
import hardware_profile as profiles
import campaign
import lan
from contextlib import nullcontext
import prepare_owned_media as owned


def create_default_settings(path):
    # Product defaults, written with exact LF. No developer save is copied.
    text = ('version=6\naspect=0\nwidth=960\nvolume=75\nmuted=0\nfullscreen=1\n'
        'mouse_divisor=32\nmenu_mouse_divisor=4\nlook.invert_y=0\nlan_server=0\n'
        'lan_group=0\nabsolute_recenter=1\nlook.preset=0\nlook.seen_presets=1\n'
        'look.invert_y_explicit=0\nmouse.split_axes=1\nmouse.split_window_ms=55\n'
        'mouse.split_full_speed=800\nvideo.smooth_upscale=0\n')
    with path.open('xb') as stream:
        stream.write(text.encode('ascii'))


def checked_runtime(data):
    local.validate_public()
    data = local.local(data)
    if data.is_relative_to(local.PUBLIC) or local.PUBLIC.is_relative_to(data):
        raise ValueError('Keep game files and state outside the public package')
    inputs = owned.build_inputs(data)
    phase = 'specialized' if (data/'build-specialized/BUILD-RESULT.json').is_file() else 'bootstrap'
    result = local.read_json(data/('build-'+phase)/'BUILD-RESULT.json')
    native = local.file(data/('build-'+phase)/'war_startup.exe')
    if result.get('version')!=1 or result.get('phase')!=phase or \
            local.fingerprint(native)!=result.get('sha256'):
        raise ValueError('Local execution module fingerprint changed')
    payload = local.file(data/'original/payload.bin',16*1024**2)
    layout = local.read_json(data/'original/layout.json')
    if local.fingerprint(payload)!=layout.get('payload_sha256'):
        raise ValueError('Private original payload changed')
    return data,native,payload,inputs,phase


def cpu_mode(path):
    if path.is_file():
        value=local.file(path,64).read_text(encoding='ascii',errors='replace').strip()
        if value in campaign.CPU_MODES:return value
    return 'auto'


def main():
    if not sys.argv[1:] or sys.argv[1]=='gui':
        sys.path.insert(0,str(Path(__file__).resolve().parent))
        from launcher_gui import main as launch
        launch(sys.argv[2:])
        return
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('action',choices=('check','play'))
    parser.add_argument('--data',type=Path,required=True)
    parser.add_argument('--renderer',choices=('dx12','gpu','software'),default='dx12')
    parser.add_argument('--schedule',choices=campaign.CPU_MODES)
    parser.add_argument('--mission',choices=('N',*campaign.LEVELS),default='N')
    parser.add_argument('--lan-role',choices=('host','join'))
    parser.add_argument('--lan-ip')
    parser.add_argument('--lan-group',choices=list('ABCD'),default='A')
    args = parser.parse_args()
    try:
        data,native,payload,inputs,phase = checked_runtime(args.data)
        if args.action=='check':
            print('Validated user-local media and execution files. Mode:',phase)
            print('No game, window, audio endpoint or network was opened.')
            return
        link=None
        if args.lan_role:
            if args.mission!='N':raise ValueError('Use the full game for LAN testing')
            if local.read_json(native.parent/'BUILD-RESULT.json').get('lan_protocol')!=1:
                raise ValueError('LAN requires a new installation built with preview 823 or later')
            link=lan.Link(args.lan_role,args.lan_group,args.lan_ip or '',os.environ.pop('WAR_ROOM_CODE',''),
                          lambda note:print('LAN '+note,flush=True))
        # This path is invoked only when a user explicitly asks to play.
        # No NVRAM or profile from the developer's private build is shipped.
        state = data/'state'
        if state.exists():
            local.local(state)
            if not state.is_dir():raise ValueError('Private state must be a directory')
        else:
            state.mkdir()
        # A direct start has its own NVRAM. Mouse and video settings are shared.
        save=state/'war-nvram.bin'
        if link:
            save=state/('lan-'+args.lan_role+'.bin')
        if args.mission!='N':
            save=state/('mission-'+campaign.LEVELS[args.mission][1]+'.bin')
            if not save.exists() and (state/'war-nvram.bin').is_file():
                with save.open('xb') as f:f.write(local.file(state/'war-nvram.bin',65536).read_bytes())
        for name in (save.name,'host-settings.ini','host-settings.ini.display.ini'):
            path = state/name
            if path.exists():
                local.file(path,65536)
        if not (state/'host-settings.ini').exists():
            create_default_settings(state/'host-settings.ini')
        logs = data/'sessions'
        if logs.exists():
            local.local(logs)
            if not logs.is_dir():raise ValueError('Private sessions must be a directory')
        else:
            logs.mkdir()
        import uuid
        session = logs/('session-'+uuid.uuid4().hex)
        session.mkdir()
        env = {k:v for k,v in os.environ.items() if not k.startswith(('WAR_','DCS_','GCOV_'))}
        env.update(WAR_DEFER_COUNT='1',WAR_DX12_PACKED_TEXELS='0',WAR_GPU_PRESENTER='0')
        preference=state/'cpu-choice.txt'
        schedule=args.schedule or cpu_mode(preference)
        env['WAR_CPU_CHOICE']=schedule
        # CPU hints are allow-listed. Never read arbitrary command lines from a profile.
        selected={'os':'B','performance':'A','four':'C'}.get(schedule)
        if selected is None:
            host=profiles.machine(local.fingerprint(native),profiles.key(['contributor-760',args.renderer,local.fingerprint(payload)]))
            cache=state/'hardware-profile.json'
            if cache.exists():local.file(cache,65536)
            selected=profiles.read(cache,host)
        cfg=profiles.MODES[selected]
        scenario=campaign.scenario(args.mission,payload,session)
        command = [str(native),str(scenario),'--sound-rom',inputs['SoundRom'],
            '--disk-image',inputs['DiskImage'],'--renderer',args.renderer,'--renderer-threads',str(cfg['workers']),
            '--live-window','--bounded-session-trace','--calibration-sweep-complete',
            '--dsp-static-ops','--fifo-header-cache','--instruction-limit',str(2**64-65537),
            '--nvram-file',str(save),'--host-settings',str(state/'host-settings.ini')]
        if cfg['pin']: command.append('--prefer-performance-cores')
        if link:
            env.update(WAR_LAN_MAP=link.name,WAR_LAN_ROLE=link.role,WAR_LAN_GROUP=link.group)
        with (link or nullcontext()), (session/'trace.txt').open('xb') as output:
            result = subprocess.run(command,cwd=session,stdin=subprocess.DEVNULL,stdout=output,
                stderr=subprocess.STDOUT,env=env,
                creationflags=subprocess.CREATE_NO_WINDOW if os.name=='nt' else 0)
        choice=session/'cpu-choice.txt'
        if choice.is_file():
            value=local.file(choice,64).read_text(encoding='ascii',errors='replace')
            if value in campaign.CPU_MODES:
                temp=state/(session.name+'.tmp')
                with temp.open('x',encoding='ascii') as f:f.write(value)
                temp.replace(preference)
        (session/'result.json').write_text(json.dumps(dict(exit=result.returncode,mission=args.mission,schedule=schedule,
            private_runtime=phase,lan=link.stats if link else None,source='User-local validated CHD/ROM preparation'),indent=2)+'\n')
        manual_close = False
        if result.returncode == 3:
            trace = local.file(session/'trace.txt',16*1024**2).read_text(errors='replace')
            manual_close = any(line.startswith('STOP manual-window-closed ') for line in trace.splitlines())
        if result.returncode not in (0,1) and not manual_close:
            raise RuntimeError('Game stopped; the private session log was preserved')
    except (ValueError,OSError,RuntimeError,subprocess.SubprocessError) as error:
        if args.lan_role:parser.exit(2,f'LAN test stopped. {error}\n')
        parser.exit(2,f'WAR-PC is not ready to play: {error}.\n'
            'Prepare a new private directory with your own supported CHD and ROM ZIP first.\n')


if __name__=='__main__':
    main()
