from pathlib import Path
import argparse,csv,json,os,time,re,psutil
from datetime import datetime

def markers(log):
    keys=['Start Custom Log','Initialize engine version','GfxDevice:','Direct3D:',
          'Set Game Version','Call QuitApplication','On Application quit','Application will quit.']
    result={}
    stamp=None
    for line in log.read_text(encoding='utf8',errors='replace').splitlines():
        m=re.match(r'^\[(\d{4}-\d\d-\d\d \d\d:\d\d:\d\d\.\d+)\]',line)
        if m: stamp=datetime.fromisoformat(m[1])
        for k in keys:
            if stamp and k in line: result.setdefault(k,stamp)
    if not result: return {}
    start=min(result.values())
    return {k:round((t-start).total_seconds(),3) for k,t in result.items()}

def main():
    a=argparse.ArgumentParser()
    a.add_argument('output',type=Path)
    a.add_argument('--existing-log',action='store_true')
    a.add_argument('--limit',type=int,default=3600)
    args=a.parse_args()
    out=args.output
    out.mkdir(parents=True,exist_ok=False)
    log=Path.home()/'AppData/LocalLow/miHoYo/Genshin Impact/output_log.txt'
    initial=log.stat().st_mtime_ns if log.exists() else None
    status='archive'
    if not args.existing_log:
        start=time.monotonic()
        p=None
        with (out/'samples.csv').open('w',newline='') as f:
            w=csv.writer(f)
            w.writerow(['seconds','pid','ppid','cpu_seconds','rss','private','threads','handles','read_bytes','write_bytes','service'])
            while time.monotonic()-start<args.limit:
                if p is None:
                    p=next((x for x in psutil.process_iter(['name']) if x.info['name']=='GenshinImpact.exe'),None)
                    if not p:
                        time.sleep(.25)
                        continue
                    begin=time.monotonic()
                if not p.is_running():
                    status='ended'
                    break
                def read(fn):
                    try: return fn()
                    except (psutil.Error,OSError): return None
                t=time.monotonic()-begin
                mem=read(p.memory_info)
                cpu=read(p.cpu_times)
                io=read(p.io_counters)
                w.writerow([round(t,3),p.pid,read(p.ppid),cpu.user+cpu.system if cpu else None,
                    getattr(mem,'rss',None),getattr(mem,'private',None),read(p.num_threads),read(p.num_handles),
                    getattr(io,'read_bytes',None),getattr(io,'write_bytes',None),
                    read(lambda:psutil.win_service_get('HoYoProtect').status())])
                f.flush()
                time.sleep(.25 if t<30 else 1)
            else: status='partial' if p else 'not_seen'
    fresh=log.exists() and (args.existing_log or log.stat().st_mtime_ns!=initial)
    data={'status':status,'relative_log_seconds':markers(log) if fresh else {}}
    (out/'session.json').write_text(json.dumps(data,indent=2))
    print(data)
if __name__=='__main__': main()
