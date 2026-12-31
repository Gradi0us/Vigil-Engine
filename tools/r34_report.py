
"""Recheck saved Vivo R34 observations offline. No phone or game required."""
import re, hashlib, json
from pathlib import Path
if __package__:
    from . import r32_startup as startup
else:
    import r32_startup as startup

def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()

def require(condition, why):
    if not condition:
        raise ValueError(why)

def load_file(path):
    return json.loads(path.read_text(encoding='utf8'))

def summarize(folder):
    folder=Path(folder)
    build=folder/'B3'
    runs=build/'runs'
    h=digest(build/'engine.apk')
    info=load_file(folder/'vol-game.json')
    n=info['copied']-4+info['remote']
    require((n,info['remote'])==(8733,2700),'unexpected file inventory')
    fields=('copied','local_bytes','remote','remote_bytes','seconds')
    summary=dict(build='R34 B3',engine_sha256=h,host_index=n,storage={k:info[k] for k in fields})
    probe=load_file(folder/'iotestb32583.json')
    require(probe['log_sha']==digest(folder/'iotestb32583.log') and not probe['issues'] and probe['rc']==0 and
            'r34_io bits=64 errors=0' in probe['rows'] and (probe['requests'],probe['transferred'])==(10,8388732),'fixture failed')
    summary['fixture']={k:probe[k] for k in ('requests','transferred','log_sha','rows')}
    rows=[]
    rejected=[]
    for path in sorted(runs.glob('*.evidence.json')):
        tag=path.name.split('.')[0]
        log=runs/(tag+'.log')
        text=log.read_text(encoding='utf8',errors='replace')
        stamp=runs/(tag+'.usb.json')
        meta=load_file(path)
        require(meta['apk_sha256']==h and meta['build']==675 and
                meta['temp_requested']=='internal' and meta['external_selected'] is False and
                meta['public_media_mounted_at_boundaries'] is False,'different build, media or temp')
        if not stamp.exists():
            require('USB test volume unavailable' in text and 'process_exit ' not in text,'no transport summary for '+tag)
            rejected.append(dict(tag=tag,reason='volume_unavailable',log_sha256=digest(log)))
            continue
        transport=load_file(stamp)
        exits=[int(code) for code in re.findall(r'process_exit (\d+)',text)]
        require(len(exits)==1 and transport['exit']==exits and meta['qa_close_requested'] is False and
                transport['closed'] is False and transport['flags']==meta['effective_flags'],'inconsistent exit or settings')
        usb=meta['source']=='usb-private'
        require(transport['usb']==usb and (usb or meta['source']=='internal-startup-subset'),'different source')
        row=dict(tag=tag,source=meta['source'],history=meta['history_requested'],exit=exits[0],flags=meta['effective_flags'])
        files=[path,log,stamp]
        if usb:
            require(transport['confirmed'] is True and '[USB] ready entries=8733 remote=2700' in text and
                    '[USB] read failed' not in text and transport['requests']>=1 and transport['transferred']>=1 and
                    transport['game_requests']==transport['requests']-1 and transport['game_bytes']==transport['transferred']-1,
                    'missing or inconsistent mount evidence')
            row.update(mount_check_bytes=1,extra_requests=transport['game_requests'],extra_bytes=transport['game_bytes'])
        else:
            require('[USB]' not in text and transport['requests']==transport['transferred']==0,'unexpected host read')
        if row['history']=='apis':
            api=runs/(tag+'.apis.json')
            reports=startup.summarize(load_file(api))
            require(reports==transport['telemetry'] and reports['exit_counts']=={f"0x{exits[0]:08x}":1},'API report mismatch')
            row['stages']=reports['reports'][0]['stages']
            files.append(api)
        if 'direct_exit' in meta:
            entry=meta['direct_exit']
            require(int(entry['exit'],16)==exits[0],'trace exit mismatch')
            row.update(elapsed_ms=entry['elapsed_ms'],last_call=entry['last_call'])
        row['sha256']={p.name:digest(p) for p in files}
        rows.append(row)
    require(len(rows)>=3 and any(not r.get('mount_check_bytes') for r in rows) and
            sum('mount_check_bytes' in r for r in rows)>=2,'need control and two connected launches')
    summary.update(sessions=rows,excluded=rejected)
    return summary

if __name__=='__main__':
    import sys
    print(json.dumps(summarize(sys.argv[1]),indent=2))
