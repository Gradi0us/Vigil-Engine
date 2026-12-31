"""Summarize sanitized R21.2 evidence. Partial reruns never count missing sessions as passes."""
import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path
import re
from statistics import median
from zipfile import ZipFile, ZIP_DEFLATED

from compare_r20 import read, rows
from compare_r1882 import classify
from compare_game21 import verify_env
from delivery_r212 import delivery
from transport_r194 import analyze

DOCS = Path(__file__).resolve().parents[1] / 'docs'



def expected(build=638):
    for kind, modes in {
        'hyp': ['full']*3, 'game': ['configured','full']*3,
        'temp': ['internal','external','external','internal'],
        'io': ['internal','external'], 'storage': ['internal','external'],
        'openttd': ['configured'], 'elden': ['configured'],
    }.items():
        for i, mode in enumerate(modes, 1):
            yield kind, mode, f'{kind}{build}-{i}-{mode}'


def collect(root, build=638):
    def load(name):
        return json.loads(read(root/name))
    apk = root/f'Vigil-Engine-R21.{build-636}-preview.apk'
    digest = hashlib.sha256(apk.read_bytes()).hexdigest()
    result = dict(build=build, apk_sha256=digest, pending=[], sessions={})
    with ZipFile(apk) as z:
        lib = {name: hashlib.sha256(z.read('lib/arm64-v8a/'+name)).hexdigest()
               for name in ('libvigilengine.so','libvigilrun.so')}
    result['native'] = lib
    result['wdk'] = {}
    for minor in (15,33):
        for kind in ('smoke','stress'):
            key=f'wdk{build}-{minor}-{kind}'
            if not (root/(key+'.json')).is_file():
                result['pending'].append(key)
                continue
            w=load(key+'.json')
            if not all(w['sha256'][f]==lib[f] for f in lib):
                raise ValueError('Wrong WDK library '+key)
            result['wdk'][key] = {k:w[k] for k in ('rc','ok','minor','sha256')}
    result['afd']=load(f'afd{build}.json')
    result['reference19']={k:v['counts'] for k,v in load(f'ref{build}reg/comparison.json').items()}
    result['extended']=load(f'build{build}-compare.json')
    result['directx']={}
    for api in ('d11','d12'):
        match=re.search(r'(\d+) đạt, (\d+) sai',read(root/(( 'pre' if build==638 else 'qa')+f'{build}{api}.txt')))
        if not match: raise ValueError('No result '+api)
        result['directx'][api]=list(map(int,match.groups()))
    result['probes']={}
    for n in range(649,655):
        pc=rows(read(root/f'ref{n}.txt'),n)
        for mode in ('auto','full'):
            key=f'{n}-{mode}'
            text=read(root/(f'r212-{key}.txt' if build==638 else f'build{build}-system-{key}.log'))
            actual=rows(text,n)
            info=dict(reference_count=len(pc),match=bool(pc) and pc==actual)
            if n==649:
                info['memory_bytes']=dict(re.findall(r'(phys|available|commitLimit|commitAvailable)=(\d+)',text))
            if n==650:
                info['scm']={k:dict(error=int(e),state=int(v)) for k,e,v in
                             re.findall(r'SERVICE name=(\w+) error=(\d+) state=(\d+)',text)}
            if n==653:
                info['missing_dll']=re.findall(r'^LIB ([\w.]+) \w+ loaded=0 ',text,re.M)
                info['device_hresult']=dict(re.findall(r'^D1[12] req=(\w+) hr=([a-fA-F0-9]{8})',text,re.M))
            result['probes'][key]=info
    if build == 639:
        rc = dict(line.split() for line in read(root/'rc639.txt').splitlines() if line.strip())
        result['cpu_media_gpu'] = {}
        for n in (655,656,657):
            ref = rows(read(root/f'ref{n}.txt'),n)
            actual = rows(read(root/f'qa639ref{n}.txt'),n)
            ok = bool(ref) and ref == actual and rc.get(f'ref{n}') == '0'
            result['cpu_media_gpu'][n] = dict(count=len(ref),passed=ok)
            if not ok: result['pending'].append(f'QA{n}')
        masks = read(root/'mask639.txt').splitlines()
        if masks != [f'QA658 avx={a} disabled={m} mask={(15 if a else 12) & ~m} ok=1'
                     for a in range(2) for m in range(16)]:
            raise ValueError('Invalid CPUID matrix')
        result['cpuid_masks'] = len(masks)
    seen=set()
    for kind,mode,tag in expected(build):
        path=root/(tag+'.log')
        files=[tag+'.log', tag+'.evidence.json', tag+'.env.txt']
        if kind=='hyp':files.append(tag+'.sophon.json')
        if not all((root/f).is_file() and (root/f).stat().st_size for f in files):
            result['pending'].append(tag)
            continue
        try:
            meta=load(tag+'.evidence.json')
            if kind=='hyp': callbacks=load(tag+'.sophon.json')['callbacks']
        except json.JSONDecodeError:
            result['pending'].append(tag)
            continue
        if meta.get('build')!=build or meta.get('apk_sha256')!=digest:
            raise ValueError('Wrong APK '+tag)
        profile=mode if mode in ('configured','full') else 'configured'
        if meta.get('profile')!=profile:raise ValueError('Wrong profile '+tag)
        if kind in ('game','hyp','temp') and not verify_env(root/(tag+'.env.txt'),profile):
            raise ValueError('Unexpected flags '+tag)
        raw=read(path)
        ids=re.findall(r'^\[session (\d+-\d+)\]',raw,re.M)
        if 'awaiting guest output' in raw:
            result['pending'].append(tag)
            continue
        if len(ids)!=1 or ids[0] in seen:
            raise ValueError('Missing or reused session '+tag)
        seen.add(ids[0])
        entry=dict(external_selected=meta.get('external_selected'))
        if kind in ('temp','io','storage'):
            if meta.get('temp_requested')!=mode:raise ValueError('Wrong request '+tag)
            entry['matched_request']=entry['external_selected']==(mode=='external')
        if kind in ('game','temp'):
            row=classify(raw,meta)
            entry.update({k:row.get(k) for k in ('state','exit_code','elapsed_ms')})
        if kind in ('storage','io'):
            entry['drive']=re.findall(r'^TEMP drive=([A-Z]) available_MiB=(\d+)',raw,re.M)
            entry['ok']=rows(raw,651)==rows(read(root/'ref651.txt'),651) and bool(rows(raw,651)) and entry['matched_request'] and bool(entry['drive']) and entry['drive'][0][0]==('C' if mode=='internal' else 'Z')
            entry['timing_us']=dict(re.findall(r'(write_flush_us|sequential_us|shuffled_us)=(\d+)',raw))
            if kind=='io' and len(entry['timing_us'])!=3:
                entry['ok']=False
                result['pending'].append(tag+'-timing')
        if kind=='hyp':
            entry['delivery']=delivery(raw)
            transport=analyze(raw)
            entry['sockets']=len(transport['sockets'])
            entry['median_quiet_ms']=median([r['quiet_ms'] for r in transport['quiet_after_rx']] or [0])
            entry['callbacks']=callbacks
        if kind in ('hyp','openttd','elden'):
            t={'hyp':120,'openttd':25,'elden':90}[kind]
            entry['frame_exists']=(root/f'{tag}-{t}.png').is_file()
            if not entry['frame_exists']: result['pending'].append(tag+'-png')
        result['sessions'][tag]=entry
    return result


def describe(data):
    build=data['build']
    items=data['sessions']
    def lines(prefix):
        return [r for k,r in items.items() if k.startswith(prefix+f'{build}-')]
    report=[f'# Vigil R21.{build-636}-preview · Build {build}','',f"APK SHA-256 `{data['apk_sha256']}`.",'']
    if data['pending']:
        report+=['**Báo cáo tạm. Còn thiếu bằng chứng**','',', '.join(data['pending']), '']
    else:report+=['Đã thu đủ các phiên dự kiến. Kết quả từng phép thử được tách riêng bên dưới.', '']
    base=sum(x.get('PASS',0) for x in data['reference19'].values())
    extended=sum(x['count'] for x in data['extended'].values() if x['passed'])
    wdk=sum(x['ok'] and x['rc']==0 for x in data['wdk'].values())
    afd=data['afd']['candidate']
    report += ['## Đối chứng trên Vivo','',
        f'- Kiểm tra nền đạt {base}/3242. Đối chiếu mở rộng khớp {extended}/170 dòng.',
        f'- WDK 1.15 và 1.33 đạt {wdk}/4 bài khởi động và stress trên thư viện khớp APK.',
        f"- AFD với 1.000 yêu cầu hủy đạt {afd['tests']}. Số luồng trước và sau {afd['before']} → {afd['after']}.",
        '- ' + ', '.join(f'{api.upper()} đạt {a}, sai {b}' for api,(a,b) in data['directx'].items())+'.',
        '- Đầu ra QA649–654 khác tham chiếu ở các mục ' + (', '.join(k for k,v in data['probes'].items() if not v['match']) or '∅') + '. Chỉ so dòng QA, xem thêm danh sách DLL và mức DirectX.',
        '', '## Chạy ứng dụng', '', '| Nhóm | Lượt đã ghi | Kết quả |','|---|---:|---|']
    for key,title,n in [('game','Genshin trực tiếp',6),('temp','Genshin đổi TEMP',4)]:
        runs=lines(key)
        codes=Counter(('0x%X'%int(x['exit_code'],16)) if x.get('exit_code') else x['state'] for x in runs)
        result=', '.join(f'{k} × {v}' for k,v in codes.items()) or 'Chưa có dữ liệu'
        if key=='temp' and runs:result+=f". Cấu hình đúng yêu cầu {sum(r['matched_request'] for r in runs)}/{len(runs)}"
        report.append(f'| {title} | {len(runs)}/{n} | {result} |')
    for k in ('storage','io'):
        runs=lines(k)
        report.append(f"| Tệp tạm {'cơ bản' if k=='storage' else 'có đo thời gian'} | {len(runs)}/2 | Đạt {sum(x['ok'] for x in runs)}/2 |")
    for k in ('hyp','openttd','elden'):
        runs=lines(k)
        report.append(f"| {dict(hyp='HoYoPlay',openttd='OpenTTD',elden='Elden Ring')[k]} | {len(runs)}/{3 if k=='hyp' else 1} | Có {sum(x['frame_exists'] for x in runs)} ảnh cuối phiên |")
    if lines('game') or lines('temp'):
        report+=['','### Chi tiết khởi chạy Genshin','','| Lượt | TEMP OTG | Kết quả | Thời gian đến thoát (ms) |','|---|---|---|---:|']
        for name,item in items.items():
            if not name.startswith(('game','temp')):continue
            code=item.get('exit_code')
            status=f'0x{int(code,16):X}' if code else item['state']
            report.append(f"| {name} | { {True:'Có', False:'Không'}.get(item['external_selected'],'?') } | {status} | {item.get('elapsed_ms') if item.get('elapsed_ms') is not None else '—'} |")
    if lines('io'):
        report+=['','### Tệp thử 256 KiB','','| Lượt | Ghi và flush (µs) | Đọc tuần tự (µs) | Đọc xáo trộn (µs) |','|---|---:|---:|---:|']
        for name,item in items.items():
            if not name.startswith('io'):continue
            times=item['timing_us']
            report.append('| '+name+' | '+' | '.join(times.get(field,'—') for field in ('write_flush_us','sequential_us','shuffled_us'))+' |')
        report+=['','Phép đo tệp nhỏ có thể chịu ảnh hưởng của bộ đệm, không đại diện cho tốc độ nạp game.']
    report+=['','Ảnh và log đầy đủ giữ tại máy thử. Sự tồn tại của ảnh không xác nhận đăng nhập, khả năng chơi hay FPS. Chưa kiểm tra gameplay liên tục 30 phút.','',
             '## HoYoPlay và thông báo đọc','']
    for i,row in enumerate(lines('hyp'),1):
        d=row['delivery']
        report.append(f"- Lượt {i} có {d['quiet']}/{row['sockets']} socket im sau nhận. Trung vị {row['median_quiet_ms']} ms. WSAEnumNetworkEvents ghi nhận FD_READ trên {d['quiet_sockets_per_stage'].get('enum_read',0)} socket thuộc nhóm này. Có {d['quiet_recv_errors'].get(10035,0)} lần đọc trả 10035. Số tiến trình chạm giới hạn log mới là {d['capped_processes']}.")
    report+=['','10035 có thể xuất hiện bình thường khi đọc không chặn. Kiểm tra bước sau lần nhận cuối và thời điểm yêu cầu tiếp theo, đối chiếu bằng phiên độc lập trên Windows. Chưa có bằng chứng liên hệ với mã thoát Genshin.',
             '', 'Xem [kiểm toán hệ thống](R21.2-SYSTEM-AUDIT.md), [dịch vụ](R21.2-SERVICES.md) và [runtime](R21.2-RUNTIME.md).']
    if build == 639:
        report += ['', '## CPU, DirectX, Media Foundation', '',
                   f"- CPUID {data['cpuid_masks']}/32.",
                   *[f"- QA{n} Windows / Vivo · {row['count']} · {row['passed']}" for n,row in data['cpu_media_gpu'].items()],
                   '', '[CPU](R21.3-CPU-INSTRUCTION-AUDIT.md) · [SIMD](R21.3-PERFORMANCE-REPORT.md) · [Media](R21.3-MEDIA.md) · [Game](R21.3-GAME-COMPATIBILITY.md)']
    return '\n'.join(report)+'\n'


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('root',type=Path)
    p.add_argument('--build',type=int,choices=(638,639),default=638)
    args=p.parse_args()
    version=f'R21.{args.build-636}'
    data=collect(args.root,args.build)
    report=DOCS/f'{version}-MASTER-REPORT.md'
    report.write_text(describe(data),encoding='utf8')
    target=args.root/f'{version}-QA.zip'
    tmp=target.with_suffix('.tmp')
    with ZipFile(tmp,'w',ZIP_DEFLATED) as out:
        out.writestr(f'qa{args.build}.json',json.dumps(data,indent=2))
        for doc in sorted(DOCS.glob('R21.2-*.md')):out.write(doc,doc.name)
        if args.build==639:
            for doc in DOCS.glob('R21.3-*'):out.write(doc,doc.name)
            for name in ('bench639.json','bench639repeat.json','mask639.txt','build639-system-compare.json'):
                out.write(args.root/name,name)
            out.write(Path(__file__).with_name('mask_r213.py'),'tools/mask_r213.py')
            out.write(DOCS.parent/'engine/guest/ref658.c','engine/guest/ref658.c')
            out.write(Path(__file__).with_name('bench_r213.py'),'tools/bench_r213.py')
        for script in ('package_r212','compare_r20','compare_r1882','compare_game21','transport_r194','delivery_r212'):
            out.write(Path(__file__).with_name(script+'.py'),'tools/'+script+'.py')
    with ZipFile(tmp) as z:
        if z.testzip(): raise ValueError('Archive verification failed')
    tmp.replace(target)
    print('Sessions',len(data['sessions']),'pending',data['pending'])


if __name__=='__main__':main()


