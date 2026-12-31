"""Vigil isolated Android lab only. Never execute the guest driver on host."""
from pathlib import Path
import subprocess as sp, os, uuid, json, concurrent.futures
out=Path('../docs/R1818')
lib=Path('android/app/build/intermediates/stripped_native_libs/engineDebug/stripEngineDebugDebugSymbols/out/lib/arm64-v8a')
def adb(*args):
    return sp.check_output(['adb',*map(str,args)],timeout=60)
def test(minor):
    kit=Path(os.environ['TEMP'])/'vigil-r16-wdk'/(kit_prefix+str(minor))
    files=[lib/'libvigilrun.so',lib/'libvigilengine.so',kit/'vgwdk.sys',kit/'vgwdk.exe']
    for stress in (False,True):
        d='/data/local/tmp/vg20-'+uuid.uuid4().hex[:12]
        label=label_prefix+str(minor)+('-stress' if stress else '-smoke')
        adb('shell','mkdir',d)
        try:
            adb('shell','mkdir','-m','700',d+'/c',d+'/ipc')
            adb('push',*files,d+'/')
            loaded=adb('shell','-T',f'cd {d} && sha256sum libvigilengine.so libvigilrun.so vgwdk.exe vgwdk.sys').decode()
            hashes={line.split()[1]:line.split()[0] for line in loaded.splitlines()}
            cmd=f'cd {d} && chmod 755 libvigilrun.so && timeout 600 env VIGIL_RUN={d}/ipc VIGIL_SCREEN_BACKEND=headless VIGIL_OPT=he.driver=1 VIGIL_CHILD={d}/libvigilrun.so LD_LIBRARY_PATH={d} {d}/libvigilrun.so --root {d}/c {d}/vgwdk.exe --vigil-lab'
            with (out/(label+'.log')).open('wb') as f:
                rc=sp.run(['adb','shell','-T',cmd+(' --stress' if stress else '')],stdout=f,stderr=sp.STDOUT,timeout=630).returncode
            data=(out/(label+'.log')).read_bytes()
            ok=rc==0 and b'WDK PASS' in data and (not stress or b'cycle=100 reads=10000 cancels=1000 failed=0' in data)
            (out/(label+'.json')).write_text(json.dumps(dict(root=d,minor=minor,rc=rc,ok=ok,sha256=hashes),indent=2))
            print(label,rc,ok,flush=True)
        finally:
            adb('shell','rm','-r','--',d)
        if not ok:return False
    return True
if __name__=='__main__':
    import argparse
    parser=argparse.ArgumentParser()
    parser.add_argument("--r21",action="store_true")
    parser.add_argument("--r315",action="store_true",help="test the peer transfer WDK fixtures in r315-{15,33}")
    parser.add_argument("--build",type=int)
    args=parser.parse_args()
    kit_prefix,label_prefix=("r21-","wdk636-") if args.r21 else ("r20-","wdk635-")
    if args.r315:kit_prefix,label_prefix="r315-","wdk675-"
    if args.build:label_prefix=f"wdk{args.build}-"
    with concurrent.futures.ThreadPoolExecutor(2) as pool:
        raise SystemExit(0 if all(list(pool.map(test,[15,33]))) else 1)
