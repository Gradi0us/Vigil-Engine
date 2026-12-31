"""Run trusted MSVC reference executables in isolated Vigil guest roots on Android."""
import argparse, json, re, subprocess as sp, uuid
from pathlib import Path

def read(path):
    b=path.read_bytes()
    return b.decode("utf-16" if b.startswith(b"\xff\xfe") else "utf-8-sig",errors="replace")
def rows(text,number):
    return [s.strip() for s in text.splitlines() if s.startswith(f'QA{number} ')]
def main():
    ap=argparse.ArgumentParser()
    ap.add_argument("reports",type=Path)
    ap.add_argument("runtime")
    ap.add_argument("--r21",action="store_true")
    ap.add_argument("--build",type=int)
    ap.add_argument('--system',action='store_true',help='Run QA649?654 in Auto and Full')
    args=ap.parse_args()
    label="r21" if args.r21 else "r20"
    if args.build is not None:label=f"build{args.build}"
    if args.system:label+='-system'
    root=args.runtime
    if not re.fullmatch(r'/data/local/tmp/vigil-ref-[0-9a-f]{12}',root):
        ap.error("Expected an isolated reference19 root")
    out=args.reports
    result={}
    for n in (range(649,655) if args.system else range(630,646 if args.r21 else 642)):
        exe=out/f'ref{n}.exe'
        pc=rows(read(out/f'ref{n}.txt'),n)
        if not pc:raise RuntimeError(f'Missing PC reference for {n}')
        sp.run(['adb','push',str(exe),root+'/'],check=True,stdout=sp.DEVNULL)
        for mode,env in [('auto',''),('full',"VIGIL_SHARED_EVENTS=1 VIGIL_HID_REPORTS=1 'VIGIL_OPT=he.driver=1;he.dichvu=1;ban.chung=1'")]:
            key=f'{n}-{mode}'
            d=root+'/test-'+uuid.uuid4().hex[:12]
            cmd=(f'mkdir -m 700 {d}/c {d}/ipc && cd {d}/c && timeout 60 env '
                 f'VIGIL_RUN={d}/ipc LD_LIBRARY_PATH={root} VIGIL_CHILD={root}/libvigilrun.so '
                 f'{env} {root}/libvigilrun.so --root {d}/c {root}/{exe.name}')
            # The shared reference19 runtime outlives this comparison. Only remove
            # a test directory we successfully created, even on a host timeout.
            sp.run(['adb','shell','mkdir','-m','700',d],check=True,timeout=40)
            try:
                proc=sp.run(['adb','shell','-T',cmd],capture_output=True,timeout=75)
            finally:
                sp.run(['adb','shell','rm','-r','--',d],check=True,timeout=40)
            log=out/f'{label}-{key}.log'
            log.write_bytes(proc.stdout+proc.stderr)
            actual=rows(read(log),n)
            result[key]=dict(exit=proc.returncode,count=len(pc),passed=proc.returncode==0 and pc==actual)
            print(key,result[key],flush=True)
    (out/f'{label}-compare.json').write_text(json.dumps(result,indent=2))
    return int(not all(v['passed'] for v in result.values()))
if __name__=='__main__':
    raise SystemExit(main())
