"""A/B IOCP benchmark using isolated Android reference19 roots and ref639.exe."""
import argparse, subprocess as sp, re, statistics, json, uuid
from pathlib import Path

def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('out',type=Path)
    ap.add_argument('baseline')
    ap.add_argument('candidate')
    ap.add_argument('--build', type=int, default=635)
    args=ap.parse_args()
    roots=[args.baseline,args.candidate]
    for root in roots:
        if not re.fullmatch('/data/local/tmp/vigil-ref-[0-9a-f]{12}',root):
            ap.error('Pass isolated reference19 roots')
        sp.run(['adb','push',str(args.out/'ref639.exe'),root+'/'],check=True)
    rows=[]
    for index in (0,1,1,0,0,1,1,0):
        d=roots[index]
        p=d+'/bench-'+uuid.uuid4().hex[:10]
        command=f'mkdir {p} && cd {p} && timeout 30 env LD_LIBRARY_PATH={d} VIGIL_CHILD={d}/libvigilrun.so {d}/libvigilrun.so --root {p} {d}/ref639.exe'
        data=sp.check_output(['adb','shell','-T',command],timeout=45).decode()
        runs=list(map(int,re.findall(r'BENCH run=\d+ us=(\d+)',data)))
        if len(runs)!=4 or 'QA639 IOCP=400000' not in data:
            raise RuntimeError(data[-300:])
        sample=dict(index=index,us=runs,median=statistics.median(runs[1:]))
        rows.append(sample)
        print(sample,flush=True)
    medians=[statistics.median(r['median'] for r in rows if r['index']==i) for i in (0,1)]
    result=dict(roots=roots,rows=rows,medians_us=medians,reduction_pct=round(100*(1-medians[1]/medians[0]),2))
    (args.out/f'iocp{args.build}.json').write_text(json.dumps(result,indent=2))
    print(medians,result['reduction_pct'])
if __name__=='__main__':
    main()
