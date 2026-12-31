"""R21.4 standalone report. Keep per-APK identity separate from lab test scores."""
import argparse
import hashlib
import json
import re
from pathlib import Path
from zipfile import ZipFile, ZIP_DEFLATED
from compare_r20 import read
from compare_r1882 import launch
from summarize_network21 import summarize_session

def collect(root, apk):
    digest=hashlib.sha256(apk.read_bytes()).hexdigest()
    report=dict(sha256=digest,sessions={})
    for log in sorted(root.glob('*640-*.log')):
        tag=log.stem
        if not re.fullmatch(r'(game|hyp|elden|openttd)640-\d+-(full|configured)',tag):
            continue
        meta=json.loads(read(log.with_suffix('.evidence.json')))
        if meta['apk_sha256']!=digest or meta['build']!=640:
            raise ValueError(tag)
        if tag.startswith('game'):
            row=launch(log)
            item={k:row.get(k) for k in ('state','elapsed_ms','exit_code')}
        else:
            seconds=120 if tag.startswith('hyp') else 25 if tag.startswith('openttd') else 90
            png=root/f'{tag}-{seconds}.png'
            item={'seconds':seconds,'image':png.is_file() and png.stat().st_size>0}
            if tag.startswith('hyp'):
                row=summarize_session(log)
                item.update({k:row[k] for k in ('quiet','sockets','quiet_median_ms','tls_errors')})
        report['sessions'][tag]=item
    return report

if __name__=='__main__':
    parser=argparse.ArgumentParser()
    parser.add_argument('root',type=Path)
    root=parser.parse_args().root
    docs=Path(__file__).resolve().parents[1]/'docs'
    results={}
    for label,folder in [('preview',root),('rc',root/'rc640')]:
        results[label]=collect(folder,root/f'Vigil-Engine-R21.4-{label}.apk')
    lab={}
    for name in ['qa640d11','qa640d12','qa640ref659','extended640ref659','qa640ref657','qa640ref661','qa640ref662','qa640ref663','ref659','ref659-direct']:
        data=read(root/(name+'.txt'))
        rows=[r for r in data.splitlines() if re.match(r'^(QA\d+ |level=|.*\d+ \u0111\u1ea1t, \d+ sai)',r)]
        if not rows:raise ValueError(name)
        lab[name]=rows
    results['lab']=lab
    for kind in ('','-system'):
        data=json.loads(read(root/f'build640{kind}-compare.json'))
        results['extended'+kind]={k:v['count'] if v['passed'] else None for k,v in data.items()}
    target=root/'R21.4-QA.zip'
    with ZipFile(target,'w',ZIP_DEFLATED) as z:
        z.writestr('qa640.json',json.dumps(results,indent=2))
        for doc in docs.glob('R21.4-*.md'):z.write(doc,doc.name)
        for n in (659,661,662,663):
            for src in (docs.parent/'engine/guest').glob(f'ref{n}.c*'):z.write(src,'engine/guest/'+src.name)
        for name in ['ref659.cmd','package_r214.py','compare_r20.py','compare_r1882.py','summarize_network21.py','transport_r194.py','compare_sophon.py','vivo_r21.py']:
            z.write(Path(__file__).with_name(name),'tools/'+name)
    with ZipFile(target) as z:
        if z.testzip():raise ValueError('Damaged archive')
    print(json.dumps({k:len(results[k]['sessions']) for k in ('preview','rc')}))
