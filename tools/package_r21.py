from pathlib import Path
from zipfile import ZipFile, ZIP_DEFLATED
import json, hashlib
from compare_r20 import read

root=Path('../docs/R1818')
def load(f):
    return json.loads(read(root/f))
def sha(data):
    return hashlib.sha256(data).hexdigest()
apk=root/'Vigil-Engine-R21.0-preview.apk'
summary=dict(apk_sha256=sha(apk.read_bytes()))
checks=load('ref636reg/comparison.json')
summary['reference19']= {k:v['counts'] for k,v in checks.items()}
summary['services']=read(root/'svc636stress.txt').count('48 phép thử, 0 sai')
summary['gpu']={k:[s for s in read(root/f'pre636{k}.txt').splitlines() if s.startswith(('đạt:', 'PASS '))] for k in ('d11','d12','gpu182','gpu183','gpu188')}
summary['wdk']={}
with ZipFile(apk) as a:
    for minor in (15,33):
        for test in ('smoke','stress'):
            name=f'wdk636-{minor}-{test}'
            data=load(name+'.json')
            for so in ('libvigilrun.so','libvigilengine.so'):
                if sha(a.read('lib/arm64-v8a/'+so))!=data['sha256'][so]: raise ValueError(so)
            summary['wdk'][name]=dict(ok=data['ok'],rc=data['rc'],hashes=data['sha256'])
summary['control']=[s for s in read(root/'cert636.txt').splitlines() if s.startswith(('QA643','[R21CERT]'))]
print(summary['services'],json.dumps(summary['gpu']))
(root/'qa636.json').write_text(json.dumps(summary,indent=2))
if __name__=='__main__':
    with ZipFile(root/'R21-QA.zip','w',ZIP_DEFLATED) as z:
        for p in Path('docs').glob('R21-*.md'):z.write(p,p.name)
        for f in ('qa636.json','dns636.json','r21-compare.json','game636-summary.json','network636.json'):
            z.write(root/f,f)
        for f in ('vivo_r21.py','compare_game21.py','summarize_network21.py','transport_r194.py','compare_r1882.py','compare_sophon.py','resolver21.py','Resolver21.java'):
            z.write(Path('tools')/f,'tools/'+f)

