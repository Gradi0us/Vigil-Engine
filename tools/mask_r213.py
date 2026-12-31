"""Check all combinations exposed by guest/ref658.c in an isolated Vivo lab."""
import argparse
from pathlib import Path
import re
import subprocess
import uuid


def run(out, root, build=639):
    if not re.fullmatch('/data/local/tmp/vigil-ref-[0-9a-f]{12}', root):
        raise ValueError('Expected isolated test root')
    subprocess.run(['adb', 'push', str(out/'ref658.exe'), root+'/'], check=True, timeout=30)
    work = root+'/mask-'+uuid.uuid4().hex[:12]
    cmd = f"""set -e
mkdir {work}
cd {work}
for a in 0 1; do
    for m in $(seq 0 15); do
        timeout 10 env VG_AVX=$a VG_CPU_DISABLE=$m LD_LIBRARY_PATH={root} VIGIL_CHILD={root}/libvigilrun.so {root}/libvigilrun.so --root {work} {root}/ref658.exe $a $m
    done
done"""
    data = subprocess.check_output(['adb', 'shell', '-T', cmd], timeout=350, stderr=subprocess.PIPE)
    actual = [s for s in data.decode(errors='replace').splitlines() if s.startswith('QA658 ')]
    expected = [f'QA658 avx={a} disabled={m} mask={(15 if a else 12) & ~m} ok=1'
                for a in range(2) for m in range(16)]
    if actual != expected:
        raise RuntimeError(actual)
    (out/f'mask{build}.txt').write_text(chr(10).join(actual)+chr(10), encoding='ascii')
    print('QA658 32/32')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('out', type=Path)
    parser.add_argument('root')
    parser.add_argument('--build',type=int,default=639)
    args = parser.parse_args()
    run(args.out, args.root, args.build)
