# Dựng PE32 bằng ABI i686 MSVC, dùng chung danh sách nhập với x64.
from pathlib import Path
import re, subprocess, sys, tempfile

here = Path(__file__).resolve().parent
out = Path(sys.argv[1]).resolve()
source = (here/'dung.sh').read_text(encoding='utf8')
def run(*args):
    subprocess.run(args, check=True, cwd=tmp)
def imports(dll, names):
    (tmp/(dll+'.def')).write_text('LIBRARY '+dll+'.dll\nEXPORTS\n'+'\n'.join(names)+'\n')
    run('i686-w64-mingw32-dlltool', '-k', '-d', dll+'.def', '-l', dll+'.lib')

with tempfile.TemporaryDirectory(dir=out.parent) as d:
    tmp = Path(d).resolve()
    def symbols(key):
        return re.search('^'+key+'="([^"]*)"',source,re.M)[1].split()
    header = (here/'cpp140.h').read_text(encoding='utf8')
    def decorated(name):
        params = re.search(r'__stdcall\s+'+name+r'\(([^)]*)\)',header)[1]
        return name+'@'+str(0 if params=='void' else 4*len(params.split(',')))
    imports('kernel32',map(decorated,symbols('K32')))
    imports('ucrtbase',symbols('CRT'))
    imports('vcruntime140',[decorated(n) if n=='_CxxThrowException' else n for n in symbols('VC')])
    files = []
    run('clang','--target=i686-pc-windows-msvc','-O2','-Wall','-Wextra','-c',here/'arith32.cpp','-o','arith.obj')
    for name,src in [('msvcp140','cpp140'),('concrt140','conc140')]:
        run('clang','--target=i686-pc-windows-msvc','-std=c++17','-O2','-Wall','-Wextra','-fexceptions','-fcxx-exceptions','-fno-threadsafe-statics','-c',here/(src+'.cpp'),'-o',src+'.obj')
        run('lld-link','/dll','/entry:DllMain140@12','/nodefaultlib','/timestamp:0','/opt:ref','/opt:icf','/out:'+name+'.dll',src+'.obj','arith.obj','kernel32.lib','ucrtbase.lib','vcruntime140.lib',*(['msvcp140.lib'] if files else []))
        files.append(name+'.dll')
    run(sys.executable,'-X','utf8',here/'thanh_c.py','image.c',*files)
    text = (tmp/'image.c').read_text(encoding='utf8').replace('pe_nhung','pe_nhung32').replace('x64','x86').replace('dung.sh','dung32.py')
    for name in ['vgcpp140','msvcp140','concrt140']:
        text = text.replace('"'+name+'"','"'+name+'.dll"')
    for suffix in ['_1','_2','_atomic_wait','_codecvt_ids']:
        text = text.replace('if (!strcmp(bare, "msvcp140.dll")', 'if (!strcmp(bare, "msvcp140.dll") || !strcmp(bare, "msvcp140'+suffix+'.dll")')
    (tmp/'output.inc').write_text(text,encoding='utf8')
    (tmp/'output.inc').replace(out)
