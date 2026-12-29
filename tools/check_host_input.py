"""Compile/run synthetic input regressions; no gameplay, cursor mutation or audio."""
import argparse
import json
from pathlib import Path
import os
import prepare_local as local


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--toolchain',type=Path,required=True)
    parser.add_argument('--output',type=Path,required=True)
    args=parser.parse_args()
    local.validate_public()
    out=local.local(args.output,missing=True)
    if out.exists() or out.is_relative_to(local.PUBLIC) or local.PUBLIC.is_relative_to(out):
        raise ValueError('Choose a new private test folder outside the source package')
    gcc=local.file(local.local(args.toolchain)/'gcc.exe')
    out.mkdir()
    tests=local.PUBLIC/'tests'
    source=local.PUBLIC/'source/inputs/include-010'
    common=local.PUBLIC/'source/inputs/include-007'
    env={k:v for k,v in os.environ.items() if not k.startswith(('WAR_','DCS_','GCOV_'))}
    env['PATH']=str(gcc.parent)+os.pathsep+env.get('PATH','')
    records=[]
    for name, probe, link_input, cases in (
        ('pitch','pitch759_probe.c',True,((),)),
        ('echo','mouse_echo754_probe.c',False,(('all',),)),
        ('fire','mouse_fire754_probe.c',False,(('all',),)),
        ('menu','menu753_probe.c',True,(('basic',),('bounds',),('keyboard',))),
    ):
        native=out/(name+'.exe')
        command=[str(gcc),'-std=c11','-O3','-Wall','-Wextra','-Werror','-fwrapv',
            '-frounding-math','-ffp-contract=off','-I'+str(source),'-I'+str(common),
            str(local.file(tests/probe))]
        if link_input:command.append(str(local.file(source/'win32_input.c')))
        command.extend(('-o',str(native),'-luser32'))
        local.runner(command,out,name+'-compile',seconds=120,env=env)
        for index, case in enumerate(cases):
            label=name+'-'+str(index)
            local.runner([str(native),*case],out,label,seconds=120,env=env)
            observation=(out/(label+'.log')).read_text()
            if not observation.startswith('PASS'):raise ValueError('Missing focused input proof')
            records.append(dict(case=label,observation=observation))
            print(observation.strip(),flush=True)
    (out/'RESULTS.json').write_text(json.dumps(dict(passed=True,records=records,
        scope='Synthetic input state/pulses/echo/firing/pitch/menu checks. Human input feel and remote capture remain separate.'),indent=2)+'\n')


if __name__=='__main__':main()
