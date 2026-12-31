"""Run independent Windows-client startup checks or regrade a saved directory.

The runner never infers a login from a launcher, guest lifetime or a zero exit.
Only com.vigil.engine Debug exposes the private one-shot test entry point.
Keep the output directory private. The JSON summary contains only counters.
"""
import argparse
import contextlib
import hashlib
import json
import os
from pathlib import Path
import re
import shlex
import time

import sys
if __package__:
    sys.path.insert(0, str(Path(__file__).resolve().parent))
import vivo_r21 as vivo
import r32_startup

PROFILES = {
    'control': ('configured', 'off'),
    'reference': ('configured', 'cpu-reference'),
    'default_api': ('configured', 'apis'),
    'full': ('full', 'apis'),
}
EXIT = re.compile(r'^Vigil Windows process_exit (\d+) \((0x[0-9a-fA-F]{8})\), host status (\d+)\s*$', re.M)
CLIENT = 'GenshinImpact.exe'


def digest(path):
    with path.open('rb') as source:
        return hashlib.file_digest(source, 'sha256').hexdigest()


def read(path):
    return json.loads(path.read_bytes())


def direct(folder, tag, apk):
    mode, history = PROFILES[tag]
    meta = read(folder / (tag+'.evidence.json'))
    if (meta['apk_sha256'] != apk or meta['profile'] != mode or
            meta['history_requested'] != history or meta['source'] != 'OTG' or
            meta['external_selected'] is not False or meta['temp_requested'] != 'internal' or
            type(meta['qa_close_requested']) is not bool):
        raise ValueError(tag+' incorrect run provenance')
    trace = (folder / (tag+'.log')).read_text(encoding='utf8', errors='replace')
    exits = EXIT.findall(trace)
    if len(exits) != 1:
        raise ValueError(tag+' ambiguous or missing Windows exit')
    dec, code, host = exits[0]
    code = code.lower()
    if int(dec) != int(code,16) or int(host) != int(dec) % 256:
        raise ValueError(tag+' inconsistent exit')
    row = dict(profile=mode, history=history, exit=code,
               qa_requested_close=meta['qa_close_requested'], log_sha256=digest(folder/(tag+'.log')))
    details = meta.get('direct_exit')
    if details:
        if details['exit'].lower() != code:
            raise ValueError('history disagrees with exit')
        row.update(elapsed_ms=details['elapsed_ms'], last_call=details['last_call'])
    if tag == 'reference':
        env = (folder / (tag+'.env.txt')).read_text().splitlines()
        bits = {i for s in env if s.startswith('VIGIL_OPT=') for i in s[10:].split(';')}
        if (not {'VG_TSO_STRICT=1','VG_FULL_CACHE_SYNC=1'}.issubset(env) or
                not {'cpu.cache=0','cpu.gop=0','cpu.chep=0','cpu.rao=0','cpu.ve=0','cpu.cua=0'}.issubset(bits)
                or '[R315CPU] cache=0 strict=1' not in trace):
            raise ValueError('reference settings not applied')
    if tag == 'full' and not all(meta['effective_flags'][k] == 1 for k in ('he.driver','he.dichvu','ban.chung')):
        raise ValueError('driver configuration not applied')
    state = 'unverified'
    if history.startswith('apis'):
        reports = r32_startup.summarize(read(folder / (tag+'.apis.json')))['reports']
        if len(reports) != 1 or reports[0]['exit'] != code:
            raise ValueError(tag+' expected one direct report matching exit')
        stages = reports[0]['stages']
        row['stages'] = stages
        if stages['top_level_shown'] and stages['graphics_device_ok']:
            state = 'review_game_screens'
        elif not stages['top_level_created'] and not stages['graphics_device_entered'] and not stages['dxgi_factory_entered']:
            state = 'stopped_before_window_and_graphics'
    if meta['qa_close_requested']:
        state = 'review_game_screens' if state == 'review_game_screens' else 'inconclusive_qa_close'
    elif int(dec) != 0 and state != 'stopped_before_window_and_graphics':
        state = 'client_error_exit'
    row['status'] = state
    row['client_logs'] = read(folder/(tag+'.support.json'))
    return row


def launcher(folder):
    # Report a child event separately. Equality of exit codes is not proof of PID.
    events = vivo.launch_events((folder/'hyp.log').read_bytes())
    children = [e for e in events['events'] if e['event']=='child_exit']
    reports = r32_startup.summarize(read(folder/'api.json'))
    return dict(child_exits=children, dropped=events['dropped'],
                exit_counts=reports['exit_counts'], reports=reports['reports'],
                status='check_child_and_screens_independently')


def summarize(folder, apk, tags):
    if not re.fullmatch('[a-f0-9]{64}', apk) or not tags or len(tags) != len(set(tags)):
        raise ValueError('invalid hash or test list')
    rows = {tag:direct(folder,tag,apk) for tag in tags}
    return dict(apk_sha256=apk, trials=rows, login_verified=False,
                verdict='failed' if any(r['status'] in ('client_error_exit','stopped_before_window_and_graphics')
                                        for r in rows.values()) else 'manual_review_required')


def launch(out, apk, serial, path, expected, tags):
    if not re.fullmatch(r'/storage/[0-9a-fA-F]{4}-[0-9a-fA-F]{4}/(?:[^/\r\n]+/)*GenshinImpact[.]exe',path) or any(
            item in ('.','..') for item in path.split('/')):
        raise ValueError('select an OTG Windows client')
    os.environ['ANDROID_SERIAL'] = serial
    apk_id = digest(apk)
    packages = vivo.shell('pm path '+vivo.PKG).decode().splitlines()
    if len(packages)!=1 or not packages[0].startswith('package:/'):
        raise ValueError('debug package unavailable')
    installed = vivo.shell('sha256sum '+shlex.quote(packages[0][8:])).decode().split()[0]
    if installed!=apk_id or vivo.shell('sha256sum '+shlex.quote(path)).decode().split()[0]!=expected:
        raise ValueError('APK or EXE mismatch')
    out.mkdir(parents=True,exist_ok=False)
    done=[]
    for tag in tags:
        if (not vivo.foreground('MainActivity') or
                vivo.shell('pidof libvigilrun.so com.vigil.engine:engine || :').strip() or
                vivo.private('sh -c "test ! -f files/qa189.request || echo busy"').strip()):
            raise ValueError('library unavailable or guest still active')
        mode, history = PROFILES[tag]
        with (out/(tag+'.txt')).open('x',encoding='utf8') as f, contextlib.redirect_stdout(f):
            vivo.run(out,'otg',mode,tag,path,675,apk_id,hud=0,history=history,
                     check_artifacts=True,temp='internal',early_shots=True,extra_marks=(65,))
        done.append(tag)
        summary = summarize(out,apk_id,done)
        summary['exe_sha256']=expected
        (out/'summary.json').write_text(json.dumps(summary,indent=2),encoding='utf8')
        print(tag,summary['trials'][tag]['status'],flush=True)
        if summary['trials'][tag]['status'] not in ('client_error_exit','stopped_before_window_and_graphics'):
            break
        time.sleep(1)
    return summary


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('directory',type=Path)
    parser.add_argument('--apk',type=Path,required=True)
    parser.add_argument('--cases',nargs='+',choices=PROFILES,default=['control','reference','default_api','full'])
    parser.add_argument('--launcher-dir',type=Path)
    parser.add_argument('--run',action='store_true',help='start the debug app on an idle test phone. Default is offline.')
    parser.add_argument('--serial')
    parser.add_argument('--exe')
    parser.add_argument('--exe-sha256')
    a=parser.parse_args()
    if len(set(a.cases))!=len(a.cases):
        parser.error('duplicate cases')
    if a.run:
        if not a.serial or not a.exe or not re.fullmatch('[a-f0-9]{64}',a.exe_sha256 or ''):
            parser.error('--run requires --serial, --exe and --exe-sha256')
        s=launch(a.directory,a.apk,a.serial,a.exe,a.exe_sha256,a.cases)
    else:
        s=summarize(a.directory,digest(a.apk),a.cases)
    if a.launcher_dir:
        s['launcher']=launcher(a.launcher_dir)
    print(json.dumps(s,indent=2))
    return 1 if s['verdict']=='failed' else 2


if __name__=='__main__':
    raise SystemExit(main())
