"""Compare timed AFD cancellation on two isolated Vivo guest roots.

Build engine/guest/thietbi.c with VIGIL_AFD_STRESS defined. Pass the x64
executable as the first argument. Run only on a single connected test device.
"""
import argparse
import json
from pathlib import Path
import re
import subprocess as sp
import uuid


def sample(exe, root, count=64):
    if not re.fullmatch(r"/data/local/tmp/vigil-ref-[0-9a-f]{12}",root):
        raise ValueError("Expected isolated reference19 root")
    d=root+'/s'+uuid.uuid4().hex[:10]
    sp.run(['adb','shell','mkdir',d],check=True,timeout=10)
    sp.run(['adb','push',str(exe),d+'/thietbi.exe'],check=True,timeout=30,stdout=sp.DEVNULL)
    cmd=f'cd {d} && export LD_LIBRARY_PATH={root} VIGIL_CHILD={root}/libvigilrun.so && echo PID=$$ && exec {root}/libvigilrun.so --root {d} {d}/thietbi.exe'
    values={}
    pid=None
    with sp.Popen(['adb','shell','-T',cmd],stdout=sp.PIPE,stderr=sp.STDOUT) as proc:
        for line in proc.stdout:
            if line.startswith(b'PID='):pid=int(line[4:])
            if line.startswith(b'QA648 ') and pid:
                stage=line.split()[1].decode()
                value=sp.check_output(['adb','shell',f'grep Threads /proc/{pid}/status'],timeout=5)
                values[stage]=int(value.split()[1])
            if line.startswith(b'thietbi: '):values['tests']=line.split()[1].decode()
        if proc.wait() or values.get('tests')!=f'{138+2*count}/{138+2*count}' or not {'before','after'}<=values.keys():
            raise RuntimeError(values)
    return values


if __name__=='__main__':
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('exe',type=Path)
    ap.add_argument('baseline')
    ap.add_argument('candidate')
    ap.add_argument('--count',type=int,choices=(64,1000),default=64)
    args=ap.parse_args()
    a=sample(args.exe,args.baseline,args.count)
    b=sample(args.exe,args.candidate,args.count)
    print(json.dumps(dict(baseline=a,candidate=b)))
    raise SystemExit(int(b['after']>b['before']+1))
