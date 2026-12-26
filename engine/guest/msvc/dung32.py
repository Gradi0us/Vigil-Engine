# Dựng PE32 bằng ABI i686 MSVC, dùng chung danh sách nhập với x64. Kết quả nt_msvcp32_anh.inc; chỉ chạy lại khi sửa guest/msvc:
#   DLLTOOL="llvm-dlltool -m i386" python3 guest/msvc/dung32.py nt_msvcp32_anh.inc    (cần clang, lld-link, llvm-readobj)
from pathlib import Path
import os, re, shlex, subprocess, sys, tempfile

here = Path(__file__).resolve().parent
out = Path(sys.argv[1]).resolve()
source = (here/'dung.sh').read_text(encoding='utf8')
def run(*args):
    subprocess.run(args, check=True, cwd=tmp)
def imports(dll, names):
    (tmp/(dll+'.def')).write_text('LIBRARY '+dll+'.dll\nEXPORTS\n'+'\n'.join(names)+'\n')
    run(*shlex.split(os.environ.get('DLLTOOL','i686-w64-mingw32-dlltool')), '-k', '-d', dll+'.def', '-l', dll+'.lib')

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
    # Chỉ chuyển tiếp chữ ký không phụ thuộc bố cục STL của từng đời.
    (tmp/'pad.c').write_text('int pad; int *keep = &pad;\n')
    run('clang','--target=i686-pc-windows-msvc','-c','pad.c','-o','pad.obj')
    def export_names(dll):
        exports = subprocess.check_output(['llvm-readobj','--coff-exports',dll],cwd=tmp,text=True)
        return re.findall(r'^\s*Name: (\S+)',exports,re.M)
    names = export_names('msvcp140.dll')
    old = re.compile(r'^\?(_Syserror_map|_Xlength_error|_Xout_of_range|_Xinvalid_argument|_Xoverflow_error|_Xruntime_error|_Xbad_alloc|_Xbad_function_call|_Xregex_error|_Random_device|uncaught_exception|_Debug_message)@std@@|^\?__ExceptionPtr|^\?\?[01]_Lockit@std@@|^\?_Lockit_[cd]tor@_Lockit@std@@')
    forward = [n+'=vgcpp140.'+n for n in names if old.match(n)]
    if not forward or 'vg_winerror_text' not in names:
        raise ValueError('Thiếu hàm chuyển tiếp MSVCP x86')
    forward.append('?_Winerror_map@std@@YAPBDH@Z=vgcpp140.vg_winerror_text')
    # Dùng tên PE nguyên dạng như khi dựng các DLL chuyển tiếp x64.
    expected = {pair.split('=',1)[0] for pair in forward}
    for name in ['msvcp120','msvcp110','msvcp100','msvcp90']:
        run('lld-link','/dll','/noentry','/nodefaultlib','/noimplib','/timestamp:0',
            '/include:_keep','/out:'+name+'.dll','pad.obj',*('/export:'+pair for pair in forward))
        actual = set(export_names(name+'.dll'))
        if actual != expected or '_Mtx_internal_imp_size_' in actual:
            raise ValueError(f'{name}: sai bảng xuất {actual ^ expected}')
        data = (tmp/(name+'.dll')).read_bytes()
        for pair in forward:
            target = pair.split('=',1)[1].encode('ascii')
            if b'\0'+target+b'\0' not in data:
                raise ValueError(f'{name}: sai đích chuyển tiếp {pair}')
        files.append(name+'.dll')
    run(sys.executable,'-X','utf8',here/'thanh_c.py','image.c',*files)
    text = (tmp/'image.c').read_text(encoding='utf8').replace('pe_nhung','pe_nhung32').replace('PE x64','PE x86',1).replace('dung.sh','dung32.py')
    for name in ['vgcpp140',*(Path(f).stem for f in files)]:
        text = text.replace('"'+name+'"','"'+name+'.dll"')
    for suffix in ['_1','_2','_atomic_wait','_codecvt_ids']:
        text = text.replace('if (!strcmp(bare, "msvcp140.dll")', 'if (!strcmp(bare, "msvcp140.dll") || !strcmp(bare, "msvcp140'+suffix+'.dll")')
    # So từng byte để bắt cả lỗi thay x64 trong các hằng 0x64... của ảnh.
    for f in files:
        array = text.split('pe_'+Path(f).stem+'[] = {',1)[1].split('};',1)[0]
        data = b''.join(int(x,0).to_bytes(8,'little') for x in array.split(',') if x.strip())
        original = (tmp/f).read_bytes()
        if data != original + bytes(-len(original) % 8):
            raise ValueError('Ảnh nhúng khác DLL gốc: '+f)
    (tmp/'output.inc').write_text(text,encoding='utf8')
    (tmp/'output.inc').replace(out)
