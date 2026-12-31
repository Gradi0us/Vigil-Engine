"""Matched isolated ARM64 tests, Android guest roots from reference19."""
from pathlib import Path
import argparse,json,re,statistics,subprocess as sp,uuid
from compare_r20 import read,rows

def bench(out,roots):
    for root in roots:
        if not re.fullmatch('/data/local/tmp/vigil-ref-[0-9a-f]{12}',root):raise ValueError(root)
        sp.run(['adb','push',str(out/'ref655.exe'),root+'/'],check=True,timeout=20)
    reference=rows(read(out/'ref655.txt'),655)
    if len(reference)!=6:raise ValueError(reference)
    data=[[],[]]
    for i in (0,1,1,0,0,1,1,0,0,1,1,0):
        root=roots[i]
        d=root+'/bench'+uuid.uuid4().hex[:12]
        cmd=f'mkdir {d} && cd {d} && timeout 90 env VIGIL_OPT=cpu.cache=0 LD_LIBRARY_PATH={root} VIGIL_CHILD={root}/libvigilrun.so {root}/libvigilrun.so --root {d} {root}/ref655.exe'
        proc=sp.run(['adb','shell','-T',cmd],capture_output=True,timeout=95)
        log=(proc.stdout+proc.stderr).decode(errors='replace')
        actual=rows(log,655)
        if proc.returncode or actual!=reference:raise RuntimeError((i,actual,log[-500:]))
        times={key:int(time) for key,time in re.findall(r'TIME655 (\w+) us=(\d+)',log)}
        if len(times)!=5 or not min(times.values()):raise ValueError(times)
        data[i].append(times)
        print(i,times,flush=True)
    summary={}
    for key in data[0][0]:
        a,b=[statistics.median(t[key] for t in runs[1:]) for runs in data]
        summary[key]=dict(old_us=a,new_us=b,delta_pct=round(100*(b/a-1),2))
    return dict(tests=reference,runs=data,exclude_first=True,summary=summary)

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('out',type=Path)
    p.add_argument('baseline')
    p.add_argument('candidate')
    p.add_argument('--label',default='bench639')
    a=p.parse_args()
    result=bench(a.out,[a.baseline,a.candidate])
    (a.out/(a.label+'.json')).write_text(json.dumps(result,indent=2))
    print(result['summary'])
