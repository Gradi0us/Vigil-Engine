"""Build independent DXBC variants of ref693gs using MSVC x64."""
from pathlib import Path
import subprocess,sys
source=(Path(__file__).resolve().parents[1]/'engine/guest/ref693.cpp').read_text()
out=Path(sys.argv[1]).resolve()
for name,op,value,expected in [
    ('and','And','3u',1),('or','Or','3u',7),('xor','Xor','3u',6),
    ('umax','Max','9u',9),('umin','Min','3u',3),
    ('imax','Max','-2',5),('imin','Min','-2',4294967294)]:
    base='ref693'+name
    src=source.replace('outBuf.InterlockedAdd(12,3);',f'outBuf.Interlocked{op}(12,{value});')
    src=src.replace('expected[3]=3*(1+2*3+2*2+2*3+2*2);',f'expected[3]={expected}u;')
    src=src.replace('c->ClearUnorderedAccessViewUint(u.Get(),zero);',
        'UINT seed[8]={0,0,0,5,0,0,0,0}; c->UpdateSubresource(b.Get(),0,nullptr,seed,0,0);')
    src=src.replace('UINT zero[4]={};','').replace('shader693gs.h',base+'.h')
    assert f'expected[3]={expected}u;' in src and 'UINT seed' in src
    (out/(base+'.cpp')).write_text(src)
    for gen in (True,False):
        target=base+('gen' if gen else '')
        cmd=['cl','/nologo','/DTEST_GS693','/O2','/W4','/WX','/MT','/EHsc','/I.',
             base+'.cpp','/Fo'+target+'.obj','/Fe'+target+'.exe']
        cmd+=['/DGENERATE693','d3dcompiler.lib'] if gen else ['d3d11.lib']
        subprocess.run(cmd,cwd=out,check=True)
        with (out/(base+('.h' if gen else '.txt'))).open('wb') as f:
            subprocess.run([out/(target+'.exe')],stdout=f,check=True)
