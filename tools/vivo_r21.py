"""Vivo QA for the debug APK. Stops only a test it started via the app's close menu."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import shlex
import subprocess as sp
import time
from compare_sophon import summarize
from transport_r194 import analyze
from client_launch_report import collect, direct_exit_summary, launch_events, recovered_exits, scheduler_waits
import client_log_status
import client_resources

PKG='com.vigil.engine'
def adb(*args, data=None):
    # Never retry input events, launches, pushes or guest writes after a disconnect.
    read_only = data is None and (args[:2]==('exec-out','screencap') or
        (args[:2]==('shell','-T') and args[2].startswith((
            'dumpsys window','sha256sum ','date +','test -r ',
            'run-as '+PKG+' cat ','run-as '+PKG+' head ','run-as '+PKG+' tail '))))
    for attempt in range(3):
        try:
            return sp.check_output(['adb',*args],input=data,timeout=45)
        except (sp.CalledProcessError,sp.TimeoutExpired):
            if not read_only or attempt==2:raise
            time.sleep(1+attempt)
def shell(cmd,data=None):
    return adb('shell','-T',cmd,data=data)
def private(cmd,data=None):
    return shell('run-as '+PKG+' '+cmd,data)
def foreground(activity):
    return (PKG+'/'+PKG+'.'+activity).encode() in shell('dumpsys window | grep mCurrentFocus')

def elden_path():
    game = 'eldenRing/ELDEN RING Shadow of the Erdtree v1.12.3 Viet Hoa/Game/eldenring.exe'
    internal = '/storage/emulated/0/' + game
    if shell('test -r ' + shlex.quote(internal) + ' && echo OK || true').strip() == b'OK':
        return internal
    return '/storage/FE4E-B880/' + game

def game_source(path):
    return 'OTG' if re.match(r'^/storage/[0-9a-f]{4}-[0-9a-f]{4}/', path, re.I) else 'internal'

def effective_flags(env):
    """Extract only known switches from run.env. An unknown value stays unknown."""
    options = ('he.driver', 'he.dichvu', 'ban.chung')
    switches = ('VIGIL_HID_REPORTS', 'VIGIL_SHARED_EVENTS', 'VIGIL_LAUNCH_RETURN')
    flags = dict.fromkeys(options)
    # ProfileEnv removes disabled environment flags instead of writing zero.
    flags.update(dict.fromkeys(switches, 0))
    for line in env.decode('utf-8', errors='replace').splitlines():
        name, sep, value = line.partition('=')
        if not sep:
            continue
        if name == 'VIGIL_OPT':
            for token in value.split(';'):
                key, _, bit = token.strip().partition('=')
                if key.strip() in options:
                    flags[key.strip()] = {'0': 0, '1': 1}.get(bit.strip())
        elif name in switches:
            flags[name] = {'0': 0, '1': 1}.get(value)
            if name == 'VIGIL_LAUNCH_RETURN' and value == 'desktop':
                flags[name] = 'desktop'
    return flags

def close_test():
    if not foreground('PlayActivity'):
        return
    shell('input keyevent KEYCODE_BACK')
    time.sleep(.8)
    for i in range(3):
        if foreground('MainActivity'):return
        if not foreground('PlayActivity'):raise RuntimeError('Unexpected activity')
        if not i:shell('input swipe 1300 1080 1300 380 300')
        time.sleep(.8)
        xml=shell('uiautomator dump /data/local/tmp/vg21.xml >/dev/null && cat /data/local/tmp/vg21.xml').decode()
        m=re.search(r'text="(?:Đóng chương trình|Close program)"[^>]+bounds="\[(\d+),(\d+)\]\[(\d+),(\d+)\]"',xml)
        if m and foreground('PlayActivity'):
            x,y,X,Y=map(int,m.groups())
            shell('input tap %d %d'%((x+X)//2,(y+Y)//2))
            time.sleep(5)
            return
    raise RuntimeError('Cannot confirm the test close menu')
def require_no_public_media():
    volumes = shell('sm list-volumes public').splitlines()
    if any(not re.fullmatch(rb'public:\d+,\d+ (?:unmounted|removed|bad_removal) \S+', row.strip())
           for row in volumes if row.strip()):
        raise RuntimeError('Cannot verify absence of mounted public media')


def run(out,kind,mode,tag,path,build,digest,hud=None,history=None,temp=None,extra_marks=(),check_artifacts=False,
        before_launch=None,early_shots=False):
    if not foreground('MainActivity'):raise RuntimeError('Library must be visible')
    if kind == 'internal-gs':
        # Private, pre-existing startup subset. Reject links and require internal temp.
        usb_test = '/cache/qa-usb-' in path
        if (temp != 'internal' or hud is None or mode not in (('configured','full') if usb_test else ('configured',)) or check_artifacts or
                not re.fullmatch(r'/data/user/0/com[.]vigil[.]engine/cache/(?:qa-start-[0-9a-f]{8,32}|qa-usb-[0-9a-f]{16})/game/GenshinImpact[.]exe', path)):
            raise ValueError('Expected private Genshin startup fixture with internal temp')
        if usb_test:
            base = shlex.quote(path.rsplit('/', 2)[0])
            check_usb = (f"cd {base} && test -s remote && test -s usb.vgi && test -s port && "
                         "test -f .r34 && test $(stat -c %s token) = 32 && echo READY")
            if private('sh -c ' + shlex.quote(check_usb)).strip() != b'READY':
                raise RuntimeError("USB test volume is not attached")
        folder = shlex.quote(path.rsplit("/", 1)[0])
        target = shlex.quote(path)
        check = (f'test -f {target} && test -r {target} && test "$(realpath {target})" = {target} && '
                 f'links=$(find {folder} -type l) && test -z "$links" && echo OK')
        if private('sh -c ' + shlex.quote(check)).strip()!=b'OK':
            raise RuntimeError('Private Genshin startup fixture unavailable')
        require_no_public_media()
    elif kind!='hyp' and shell('test -r '+shlex.quote(path)+' && echo OK').strip()!=b'OK':
        raise RuntimeError('Game unavailable')
    def save(suffix,data):
        (out/(tag+suffix)).write_bytes(data)
    if (out/(tag+'.log')).exists():raise FileExistsError(tag)
    previous=private('head -n 1 cache/last-guest.log').splitlines()[0]
    artifacts=client_log_status.snapshot(path, private, shell) if check_artifacts else None
    since=shell('date +%m%d/%H%M%S').decode().strip()
    shell('am force-stop '+PKG)
    trace='off' if kind in ('elden','openttd') else 'on'
    if history is not None: trace=history
    def prefix_set():
        return {line for line in private('ls -1 cache').splitlines()
                if re.fullmatch(rb'guest-test-\d+', line)}
    before_prefix = prefix_set() if trace=='apis-fresh' else None
    request=f'{mode}\n{path}\n{trace}'
    if hud is not None: request+=f'\n{hud}'
    if temp is not None:
        if hud is None:raise ValueError('HUD required for temp matrix')
        request+=f'\n{temp}'
    private('tee files/qa189.request',request.encode())
    if before_launch is not None:
        before_launch()
    shell('am start -n '+PKG+'/.MainActivity')
    start=time.monotonic()
    marks={'storage':[1,5,20],'game':[1,5,15,45,90],'hyp':[15,45,120],'elden':[15,45,90],'openttd':[12,25],'otg':[5,15,45,90],'internal-gs':[5,15,45,75]}[kind]
    marks=marks+list(extra_marks)
    if early_shots:
        marks=sorted(set([1,2]+marks))
    captures=[]
    for _ in range(60):
        if foreground('PlayActivity'):break
        if (private('cat files/chay-gan-nhat.txt 2>/dev/null || :').decode().strip()==path and
            private('head -n 1 cache/last-guest.log').splitlines()[:1] not in ([],[previous])):break
        time.sleep(.3)
    else:
        if foreground('MainActivity'):
            save('-preflight.png',adb('exec-out','screencap','-p'))
        raise RuntimeError('Launch was not acknowledged. Check runtime prompts in the library.')
    for sec in marks:
        time.sleep(max(0,start+sec-time.monotonic()))
        if not foreground('PlayActivity'):break
        # Bound each observed capture by host times. Neither the requested
        # deadline nor the end of the PNG transfer is the device frame time.
        requested=time.monotonic()
        png=adb('exec-out','screencap','-p')
        received=time.monotonic()
        save(('' if sec==1 else '-'+str(sec))+'.png',png)
        captures.append(dict(mark_s=sec,request_ms=round((requested-start)*1000),
                             received_ms=round((received-start)*1000)))
    if private('cat files/chay-gan-nhat.txt').decode().strip()!=path:raise RuntimeError('Unexpected launch target')
    closing=foreground('PlayActivity')
    if closing:close_test()
    data=private('cat cache/last-guest.log')
    if not data or data.splitlines()[0]==previous or b'awaiting guest output' in data:raise RuntimeError('Invalid session log')
    save('.log',data)
    env=private('cat files/run.env')
    if kind == 'internal-gs':
        if (re.search(rb'(?i)/storage/[0-9a-f]{4}-[0-9a-f]{4}/', env) or
                re.search(rb'(?im)^(?:VG_TEMP_DIR|TMPDIR|HOME|VIGIL_RUN)=/storage/', env) or
                not re.search(rb'(?m)^TMPDIR=/data/(?:user/0|data)/com[.]vigil[.]engine/', env)):
            raise RuntimeError('Expected internal temp without removable storage paths')
    if artifacts is not None:
        summary=client_log_status.delta(artifacts,client_log_status.snapshot(path,private,shell),env,path)
        save('.support.json',json.dumps(summary,indent=2).encode())
        print('Client log status',summary,flush=True)
    if trace in ('apis', 'apis-fresh'):
        report=collect(env,private)
        save('.apis.json',json.dumps(report,indent=2).encode())
        print('Guest exit counts',report['exit_counts'],flush=True)
    save('.env.txt',b'\n'.join(l for l in env.splitlines() if l.startswith((b'VG_',b'VIGIL_OPT=',b'VIGIL_HISTORY=',b'VIGIL_SHARED_EVENTS='))))
    meta=dict(qa_close_requested=closing,marks_s=marks,temp_requested=temp,external_selected=b'VG_TEMP_DIR=/storage/' in env,build=build,apk_sha256=digest,profile=mode,hud_requested=hud,history_requested=trace,source=('usb-private' if usb_test else 'internal-startup-subset') if kind == 'internal-gs' else game_source(path),since=since)
    if kind == 'internal-gs':
        require_no_public_media()
        meta['public_media_mounted_at_boundaries'] = False
    meta['effective_flags']=effective_flags(env)
    meta['captures_since_am_start_return']=captures
    meta['restored_after_child_exit']=recovered_exits(data)
    meta['launch_notices']=launch_events(data)
    waits = scheduler_waits(data)
    if waits:
        meta['scheduler_waits'] = waits
    if kind != 'hyp':
        direct = direct_exit_summary(data)
        if direct:
            meta['direct_exit'] = direct
    if before_prefix is not None:
        created = prefix_set() - before_prefix
        if len(created)!=1:
            raise RuntimeError('Fresh C drive could not be verified')
        prefix = 'cache/' + created.pop().decode('ascii')
        if private(f"sh -c 'test -d {prefix}/c && test -d {prefix}/tmp && echo OK || :'").strip()!=b'OK':
            raise RuntimeError('Test C drive or temp directory unavailable')
        meta['fresh_prefix_verified']=True
    save('.evidence.json',json.dumps(meta).encode())
    if kind=='hyp':
        log=private('tail -n 1000 files/c/Users/vigil/AppData/Roaming/Cognosphere/HYP/1_0/modules/sophon/sophon.log').decode(errors='replace')
        lines=[s for s in log.splitlines() if (m:=re.search(r':(\d{4}/\d{6})\.',s)) and m[1][:4]==since[:4] and m[1]>=since]
        save('.sophon.json',json.dumps(summarize(lines,True)).encode())
        save('.transport.json',json.dumps(analyze(data.decode(errors='replace'))).encode())
    print(tag,re.findall(rb'process_exit (\d+)',data)[:3],flush=True)
    if not foreground('MainActivity'):raise RuntimeError('Library not restored')
if __name__=='__main__':
    p=argparse.ArgumentParser()
    p.add_argument('out',type=Path)
    p.add_argument('apk',type=Path)
    p.add_argument('build',type=int)
    p.add_argument('suite',choices=['game','elden','hyp','openttd','storage','otg','internal-gs'])
    p.add_argument('--start',type=int,default=1)
    p.add_argument('--overlay-matrix',action='store_true')
    p.add_argument('--timed-storage',action='store_true')
    p.add_argument('--temp-matrix', action='store_true')
    p.add_argument('--observe-until',type=int,choices=range(91,301),metavar='91..300')
    p.add_argument('--exe', help='Absolute OTG executable or private Genshin startup fixture for internal-gs')
    p.add_argument('--tag', help='Unique ASCII label for one OTG or internal-gs test')
    p.add_argument('--early-shots', action='store_true',
                   help='Also request OTG screenshots at 1 and 2 seconds after am start returns.')
    p.add_argument('--otg-temp', choices=('internal', 'external'),
                   help='Override TEMP for one OTG launch with HUD off, build 638 or newer.')
    p.add_argument('--audit-apis',action='store_true',
                   help='Collect private per-process results for otg or internal-gs (build 675+)')
    p.add_argument('--fresh-prefix',action='store_true',
                   help='Run the audit with a new diagnostic C drive under app cache. The game files stay shared.')
    p.add_argument('--check-client-logs',action='store_true',
                   help='Compare presence and metadata of known Genshin support logs across one OTG launch.')
    p.add_argument('--normal-run',action='store_true',
                   help='Start once with API counters and guest tracing disabled.')
    p.add_argument('--sample-startup', action='store_true',
                   help='Sample Android CPU, memory and disk counters during a single OTG launch.')
    p.add_argument('--qa-cpu', choices=('cold', 'strict', 'reference'),
                   help='Private QA only. Disable the JIT disk cache for this launch. Strict also enforces memory ordering. Reference additionally disables JIT fast paths and requests full cache sync.')
    args=p.parse_args()
    if args.suite == 'internal-gs':
        if (args.build < 675 or not args.exe or args.otg_temp or args.qa_cpu or args.sample_startup
                or args.check_client_logs or args.early_shots or args.observe_until or args.temp_matrix
                or args.overlay_matrix or args.timed_storage or args.start != 1
                or (args.normal_run and args.audit_apis) or (args.fresh_prefix and not args.audit_apis)):
            p.error("internal-gs requires build 675+, a private --exe and one supported diagnostic mode")
        if not re.fullmatch(r'[A-Za-z0-9_-]{1,60}', args.tag or ''):
            p.error('Provide a safe, unique --tag')
        args.out.mkdir(parents=True,exist_ok=True)
        if any(args.out.glob(args.tag+'.*')) or any(args.out.glob(args.tag+'-*.png')):
            p.error('Choose an unused tag')
        digest = hashlib.sha256(args.apk.read_bytes()).hexdigest()
        if shell('sha256sum $(pm path '+PKG+'|cut -d: -f2)').decode().split()[0] != digest:
            raise RuntimeError('APK mismatch')
        if shell('pidof libvigilrun.so com.vigil.engine:engine com.vigil.engine:desk || :').strip():
            raise RuntimeError('A guest session is already running')
        history = ('apis-fresh' if args.fresh_prefix else 'apis' if args.audit_apis else
                   'off' if args.normal_run else 'on')
        run(args.out, 'internal-gs', 'configured', args.tag, args.exe, args.build, digest,
            hud=0, temp='internal', history=history)
        raise SystemExit()
    if (args.early_shots or args.otg_temp) and args.suite!='otg':
        p.error('--early-shots and --otg-temp require a single OTG test')
    if args.otg_temp and args.build<638:
        p.error('--otg-temp requires build 638 or newer')
    if args.qa_cpu and (args.suite!='otg' or args.build<675 or args.audit_apis or args.normal_run):
        p.error('--qa-cpu requires an OTG launch with history, build 675 or newer')
    if args.audit_apis and (args.suite!='otg' or args.build<675):
        p.error('--audit-apis requires otg and build 675 or newer')
    if args.fresh_prefix and not args.audit_apis:
        p.error('--fresh-prefix requires --audit-apis')
    if (args.normal_run or args.check_client_logs) and args.suite!='otg':
        p.error('--normal-run and --check-client-logs require otg')
    if args.normal_run and args.audit_apis:
        p.error('--normal-run and --audit-apis are mutually exclusive')
    if args.sample_startup and args.suite!='otg':
        p.error('--sample-startup requires a single OTG test')
    if args.check_client_logs and args.fresh_prefix:
        p.error('--check-client-logs requires the standard guest C drive')
    digest=hashlib.sha256(args.apk.read_bytes()).hexdigest()
    if shell('sha256sum $(pm path '+PKG+'|cut -d: -f2)').decode().split()[0]!=digest:raise RuntimeError('APK mismatch')
    paths=dict(game='/storage/FE4E-B880/genshin/games/Genshin Impact game/GenshinImpact.exe',
      hyp='/data/user/0/com.vigil.engine/files/c/HoYoPlay/launcher.exe',
      openttd='/storage/emulated/0/Download/VigilGames/openttd-15_3-windows-win64-64413ab0/openttd-15.3-windows-win64/openttd.exe')
    kind=args.suite
    if kind=='elden': paths[kind]=elden_path()
    if kind=='otg':
        if not args.exe or not re.fullmatch(r'/storage/[0-9a-fA-F]{4}-[0-9a-fA-F]{4}/[^\r\n]+[.]exe',args.exe,re.I) or '..' in Path(args.exe).parts:
            p.error('Expected a mounted OTG executable')
        if not re.fullmatch(r'[A-Za-z0-9_-]{1,60}',args.tag or ''):
            p.error('Provide a safe, unique --tag')
        args.out.mkdir(parents=True,exist_ok=True)
        if any(args.out.glob(args.tag+'.*')) or any(args.out.glob(args.tag+'-*.png')):
            p.error('Choose an unused tag')
        if args.sample_startup and shell('pidof libvigilrun.so com.vigil.engine:engine com.vigil.engine:desk || :').strip():
            p.error('A guest session is already running')
        # A cold OTG preflight can exceed the whole collection window. Start
        # after the previous session is stopped and the request is staged.
        sampler=None
        def sample_next():
            global sampler
            sampler=client_resources.start()
        try:
            run(args.out,kind,'configured',args.tag,args.exe,args.build,digest,
                hud=0 if args.otg_temp else None,temp=args.otg_temp,early_shots=args.early_shots,
                history=('cpu-'+args.qa_cpu if args.qa_cpu else 'apis-fresh' if args.fresh_prefix else
                         'apis' if args.audit_apis else 'off' if args.normal_run else None),
                check_artifacts=args.check_client_logs,
                before_launch=sample_next if args.sample_startup else None,
                extra_marks=([args.observe_until] if args.observe_until else []))
        finally:
            if sampler is not None:
                summary=client_resources.finish(sampler)
        if sampler is not None:
            (args.out/(args.tag+'.resources.json')).write_text(json.dumps(summary,indent=2),encoding='utf-8')
        raise SystemExit()
    modes={'storage':[],'game':['configured','full']*3,'hyp':['full']*3,'elden':['configured'],'openttd':['configured']}[kind]
    if args.build>=641 and kind in ('openttd','elden'):
        modes=['configured']*(2 if kind=='openttd' else 3)
    if kind=='storage':
        if args.build<638:p.error('Storage fixture requires R21.2')
        import uuid
        path='/storage/emulated/0/Download/VigilQA1812/vigil-temp-'+uuid.uuid4().hex+'.exe'
        adb('push',str(args.out/'ref651.exe'),path)
        try:
            for i,temp in enumerate(('internal','external'),1):
                if i>=args.start:run(args.out,kind,'configured',f'{"io" if args.timed_storage else "storage"}{args.build}-{i}-{temp}' ,path,args.build,digest,0,'on',temp)
        finally:
            shell('rm -f '+shlex.quote(path))
        raise SystemExit()
    if args.temp_matrix:
        if kind!='game' or args.build<638:p.error('Temp matrix requires game and build >=638')
        for i,temp in enumerate(('internal','external','external','internal'),1):
            if i>=args.start:run(args.out,kind,'configured',f'temp{args.build}-{i}-{temp}',paths[kind],args.build,digest,0,'on',temp)
        raise SystemExit()
    if args.overlay_matrix:
        if kind!='game' or args.build<637:p.error('Overlay matrix requires game and build >=637')
        for i,(hud,history) in enumerate([(0,'off'),(2,'off'),(2,'on'),(0,'on')],1):
            if i>=args.start:run(args.out,kind,'configured',f'hud{args.build}-{i}-{hud}-{history}',paths[kind],args.build,digest,hud,history)
        raise SystemExit()
    for i,mode in enumerate(modes,1):
        if i>=args.start:run(args.out,kind,mode,f'{kind}{args.build}-{i}-{mode}',paths[kind],args.build,digest)
