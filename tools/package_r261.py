# Run after the Windows and device suites. Never archive raw launcher logs.
import argparse
import json
import re
from pathlib import Path
from zipfile import ZipFile, ZIP_DEFLATED
from package_r215 import collect

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('root',type=Path)
    root = parser.parse_args().root
    docs = Path(__file__).resolve().parents[1]/'docs'
    result = collect(root,643,'R26.1')
    result['benchmark'] = json.loads((root/'bench643.json').read_text())['summary']
    for tag, session in result['sessions'].items():
        if tag.startswith('openttd'):
            log = (root/(tag+'.log')).read_text(encoding='utf8',errors='replace')
            rows = re.findall(r'^khung: (\d+) khung, ([\d.]+) FPS [^\n]*?, ([\d.]+) FPS ',log,re.M)
            if rows:
                frames, avg, low = rows[-1]
                session['menu_counter'] = dict(frames=int(frames),avg=float(avg),low1=float(low))
    target = root/'R26.1-QA.zip'
    with ZipFile(target,'w',ZIP_DEFLATED) as z:
        z.writestr('summary.json',json.dumps(result,indent=2))
        for doc in docs.glob('R26.1-*.md'):
            z.write(doc,doc.name)
        for n in (659,664,665,666,667,668,669,670,671,672,673,674,675):
            for src in (docs.parent/'engine/guest').glob(f'ref{n}.c*'):
                z.write(src,'engine/guest/'+src.name)
        for name in ['ref659.cmd','ref671.cmd','package_r261.py','package_r215.py','compare_r20.py','compare_r1882.py','network_r215.py','transport_r194.py','compare_sophon.py','vivo_r21.py']:
            z.write(Path(__file__).with_name(name),'tools/'+name)
    with ZipFile(target) as z:
        if z.testzip():
            raise ValueError('Damaged archive')
    print(result['pending'],result['drivers'])

if __name__ == '__main__':
    main()
