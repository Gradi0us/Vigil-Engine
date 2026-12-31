"""Package only aggregate, build-specific measurements from R21.5."""
import argparse
import hashlib
import json
import re
from pathlib import Path
from zipfile import ZipFile, ZIP_DEFLATED
from compare_r20 import read
from compare_r1882 import launch
from network_r215 import summary

def collect(root, build, version):
    apk=root/f'Vigil-Engine-{version}-preview.apk'
    digest=hashlib.sha256(apk.read_bytes()).hexdigest()
    with ZipFile(apk) as z:
        native={key:hashlib.sha256(z.read('lib/arm64-v8a/'+key)).hexdigest()
                for key in ('libvigilengine.so','libvigilrun.so')}
    result=dict(sha256=digest,native=native,sessions={},pending=[],tests={},drivers={})
    for kind,modes in [('game',['configured','full']*3),('hyp',['full']*3),
                       ('elden',['configured']*3),('openttd',['configured']*2)]:
        for i,mode in enumerate(modes,1):
            tag=f'{kind}{build}-{i}-{mode}'
            log=root/(tag+'.log')
            if not log.exists():
                result['pending'].append(tag)
                continue
            meta=json.loads(read(root/(tag+'.evidence.json')))
            if meta['apk_sha256']!=digest or meta['build']!=build or meta['profile']!=mode:
                raise ValueError(tag)
            if kind=='game':
                row=launch(log)
                item={k:row.get(k) for k in ('state','elapsed_ms','exit_code')}
            else:
                t={'hyp':120,'openttd':25,'elden':90}[kind]
                png=root/f'{tag}-{t}.png'
                item={'seconds':t,'image':png.is_file() and png.stat().st_size>0}
                if not item['image']:result['pending'].append(png.name)
                if kind=='hyp':
                    item.update(summary(log))
                    item['callbacks']=json.loads(read(root/(tag+'.sophon.json')))['callbacks']
            result['sessions'][tag]=item
    for key in ['d11','d12','ref659-vs','ref659-vs16']+[f'ref{i}' for i in (657,659,661,662,663,664,665,666,667,668,669) if build>=642 or i!=669]+(['ref670','ref670x86','ref671','ref672','ref673','ref674','ref675'] if build>=643 else []):
        data=read(root/f'qa{build}{key}.txt')
        rows=[r for r in data.splitlines() if re.match(r'^(QA\d+ |level=|.*\d+ \u0111\u1ea1t, \d+ sai)',r)]
        if not rows:raise ValueError(key)
        result['tests'][key]=rows
    for kind in ('','-system'):
        data=json.loads(read(root/f'build{build}{kind}-compare.json'))
        result['extended'+kind]={k:v['count'] if v['passed'] else None for k,v in data.items()}
    reg=json.loads(read(root/f'ref{build}reg/comparison.json'))
    result['reference19']={k:v['counts'] for k,v in reg.items()}
    result['afd']=json.loads(read(root/f'afd{build}.json'))['candidate']
    for minor in (15,33):
        for name in ('smoke','stress'):
            key=f'wdk{build}-{minor}-{name}'
            w=json.loads(read(root/(key+'.json')))
            sidecar=root/(key+'.device-sha')
            hashes=json.loads(read(sidecar)) if sidecar.exists() else w['sha256']
            if any(hashes[k]!=v for k,v in native.items()):
                raise ValueError('Mixed libraries '+key)
            result['drivers'][key]=w['ok'] and not w['rc']
            result.setdefault('wdk_device_hashes',{})[key]=hashes
    return result

if __name__=='__main__':
    parser=argparse.ArgumentParser()
    parser.add_argument('root',type=Path)
    root=parser.parse_args().root
    docs=Path(__file__).resolve().parents[1]/'docs'
    results={b:collect(root,b,v) for b,v in [(641,'R21.5'),(642,'R21.5.1')]}
    target=root/'R21.5-QA.zip'
    with ZipFile(target,'w',ZIP_DEFLATED) as z:
        z.writestr('summary.json',json.dumps(results,indent=2))
        for doc in docs.glob('R21.5-*.md'):z.write(doc,doc.name)
        for n in (659,664,665,666,667,668,669):
            for src in (docs.parent/'engine/guest').glob(f'ref{n}.c*'):z.write(src,'engine/guest/'+src.name)
        for name in ['ref659.cmd','package_r215.py','compare_r20.py','compare_r1882.py','network_r215.py','transport_r194.py','compare_sophon.py','vivo_r21.py']:
            z.write(Path(__file__).with_name(name),'tools/'+name)
        for name in ['pc641-sophon.json','bench642.json','mask642.txt','ref659-642-vs.txt','ref659-642-vs16.txt','ref669.txt']:
            z.write(root/name,name)
    with ZipFile(target) as z:
        if z.testzip():raise ValueError('Damaged archive')
    for b,r in results.items():
        print(b,len(r['sessions']),r['pending'],sum(v.get('PASS',0) for v in r['reference19'].values()),r['drivers'])
