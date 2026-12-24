#!/usr/bin/env python3
# Sinh engine/nt_wow_tab.c: chữ ký của các hàm Windows cho chương trình 32 bit, lấy từ tệp tiêu đề của mingw-w64 (cần clang)
# và từ các thư viện nhập i686 (tên _Func@N cho biết số byte tham số). Chạy lại khi cần thêm tệp tiêu đề:
#   tools/gen_wow.py > engine/nt_wow_tab.c
import glob, re, subprocess, sys, tempfile, os
INC = '/usr/share/mingw-w64/include'
HEAD = '''#define _WIN32_WINNT 0x0A00
#define WINVER 0x0A00
#define __USE_MINGW_ANSI_STDIO 0
#define DIRECTINPUT_VERSION 0x0800
#define DIRECTDRAW_VERSION 0x0700
''' + ''.join('#include <%s>\n' % h for h in '''winsock2.h ws2tcpip.h windows.h winternl.h psapi.h tlhelp32.h shlobj.h shlwapi.h shellapi.h commctrl.h commdlg.h mmsystem.h ole2.h
wincrypt.h winhttp.h iphlpapi.h dbghelp.h xinput.h stdio.h stdlib.h string.h math.h time.h io.h process.h locale.h wchar.h conio.h direct.h sys/stat.h sys/timeb.h signal.h setjmp.h float.h
d3d9.h ddraw.h dsound.h dinput.h dxgi1_2.h d3d11.h d3dcompiler.h mmdeviceapi.h audioclient.h wincodec.h'''.split())
def clang(t, *a):
    with tempfile.TemporaryDirectory() as d:
        p = os.path.join(d, 'a.c'); open(p, 'w').write(HEAD)
        return subprocess.run(['clang', '--target=%s-w64-mingw32' % t, '-isystem', INC, '-w', '-fsyntax-only', '-fno-color-diagnostics', *a, p], capture_output=True, text=True).stdout.split('\n')

BASE = {'char':1,'signed char':1,'unsigned char':1,'_Bool':1,'short':2,'unsigned short':2,'int':4,'unsigned int':4,'long':4,'unsigned long':4,'long long':8,'unsigned long long':8,'float':4,'double':8,'void':0}
class Side:
    def __init__(s, t, ptr):
        s.ptr = ptr; s.td = {}; s.fn = {}; s.rec = {}
        for l in clang(t, '-Xclang', '-ast-dump'):
            m = re.search(r"TypedefDecl .*? (\w+) '([^']*)'(?::'([^']*)')?", l)
            if m: s.td[m[1]] = m[3] or m[2]; continue
            m = re.search(r"FunctionDecl .*? (\w+) '([^']*)'", l)
            if m and not l.startswith('| |'): s.fn[m[1]] = m[2]
        cur = None
        for l in clang(t, '-Xclang', '-fdump-record-layouts-complete'):
            m = re.match(r'\s*(\d+)(?::(\d+)-(\d+))? \|( +)(.*?)\s*$', l)
            if m:
                depth = (len(m[4]) - 1) // 2
                if depth == 0: cur = []; s.rec[re.sub(r' \(empty\)$', '', m[5])] = [cur, 0]; name = m[5]
                else: cur.append((int(m[1]), depth, m[5], m[2] and int(m[2]), m[3] and int(m[3])))
            else:
                m = re.match(r'\s*\| \[sizeof=(\d+)', l)
                if m and cur is not None: s.rec[name][1] = int(m[1])
    def strip(s, t):
        t = re.sub(r'\b(const|volatile|restrict|__restrict|__unaligned)\b', '', t)
        return re.sub(r'\s+', ' ', t).strip()
    def kind(s, t, n=0): # (loại, cỡ, kiểu bên trong)
        c = t; t = s.strip(t)
        if n > 40: return ('?', 4, t)
        m = re.match(r'(.*?)\s*\[(\d*)\]((?:\[\d+\])*)$', t)
        if m and '(' not in t:
            k = s.kind(m[1] + m[3], n + 1); return ('arr', k[1] * int(m[2] or 0), (m[1] + m[3], int(m[2] or 0)))
        if '(*)' in t or '(^)' in t or re.search(r'\(\w*\s*\*+\s*\)', t): return ('fp', s.ptr, t)
        if t.endswith('*'): return ('ptr', s.ptr, t[:-1].strip())
        if '(' in t and 'anonymous' not in t and 'unnamed' not in t: return ('fn', 0, t)
        if t in BASE: return ('fl' if t in ('float', 'double') else 'int', BASE[t], t)
        if t == 'long double': return ('ld', 12 if s.ptr == 4 else 16, t)
        if t.startswith('enum '): return ('int', 4, 'enum')
        if t in s.td and s.strip(s.td[t]) != t: return s.kind(s.td[t], n + 1)
        for p in ('', 'struct ', 'union '):
            if p + t in s.rec: return ('rec', s.rec[p + t][1], p + t)
        if t.startswith('struct ') or t.startswith('union '): return ('open', 0, t)
        return ('?', 4, t)
A, B = Side('i686', 4), Side('x86_64', 8)

SIGNED = {'int', 'long', 'long long', 'short', 'signed char', 'char'}
def leaves(name): # [(o32, o64, len, loại)] ; loại 0 chép, 1 con trỏ hay số cỡ con trỏ không dấu, 2 có dấu
    a, b = A.rec.get(name), B.rec.get(name)
    if not a or not b or len(a[0]) != len(b[0]): return None
    out, used = [], set()
    def add(o32, o64, n, k):
        r = set(range(o32, o32 + (4 if k else n)))
        if r & used: return
        used.update(r); out.append((o32, o64, n, k))
    def one(ta, tb, o32, o64):
        ka, kb = A.kind(ta), B.kind(tb)
        if ka[0] != kb[0]: return False
        if ka[0] in ('ptr', 'fp'): add(o32, o64, 8, 2); return True
        if ka[0] == 'arr':
            (ea, n), (eb, _) = ka[2], kb[2]; sa, sb = A.kind(ea), B.kind(eb)
            if sa[0] not in ('ptr', 'fp', 'rec', 'arr') and sa[1] == sb[1]: add(o32, o64, ka[1], 0); return True
            return n <= 64 and all(one(ea, eb, o32 + i * sa[1], o64 + i * sb[1]) for i in range(n))
        if ka[0] == 'rec':
            sub = leaves(ka[2])
            if sub is None: return False
            for x in sub: add(o32 + x[0], o64 + x[1], x[2], x[3])
            return True
        if ka[0] in ('int', 'fl'):
            if ka[1] == kb[1]: add(o32, o64, ka[1], 0)
            else: add(o32, o64, 8, 2 if ka[2] in SIGNED else 1)
            return True
        return False
    for i, (x, y) in enumerate(zip(a[0], b[0])):
        if i + 1 < len(a[0]) and a[0][i + 1][1] > x[1]: continue
        if x[3] is not None:
            add(x[0], y[0], x[4] // 8 + 1, 0); continue
        if re.match(r'(struct|union) .*\((anonymous|unnamed)', x[2]) or '(empty)' in x[2]: continue
        tx, ty = x[2].rsplit(' ', 1)[0], y[2].rsplit(' ', 1)[0]
        if not one(tx, ty, x[0], y[0]): return None
    out.sort(); m = []
    for x in out: # gộp các đoạn chép liền nhau
        if m and x[3] == 0 and m[-1][3] == 0 and m[-1][0] + m[-1][2] == x[0] and m[-1][1] + m[-1][2] == x[1]: m[-1] = (m[-1][0], m[-1][1], m[-1][2] + x[2], 0)
        else: m.append(x)
    return m
layouts, lay_id = [], {}
PLAIN = {'struct _iobuf', 'struct _RTL_CRITICAL_SECTION'}
def layout(name): # -1: hai bên giống nhau; None: không đổi được
    if name in lay_id: return lay_id[name]
    l = leaves(name); sz = A.rec[name][1], B.rec[name][1]
    if l is None: r = None
    elif sz[0] == sz[1] and not any(x[3] for x in l) and all(x[0] == x[1] for x in l): r = -1
    else:
        first = A.rec[name][0][0][2]
        flag = 1 if re.search(r'(DWORD|UINT|ULONG|int) \w*(size|cb|length)\w*$', first, re.I) else 0
        r = len(layouts); layouts.append((name, sz, flag, l))
    lay_id[name] = r
    return r

def split(t):
    d, i = 0, len(re.sub(r'\s*__attribute__\(\(.*$', '', t))
    t = t[:i].rstrip()
    while i > 0:
        i -= 1
        if t[i] == ')': d += 1
        elif t[i] == '(':
            d -= 1
            if d == 0: break
    ret, args, out, d, s = t[:i].strip(), t[i + 1:-1], [], 0, ''
    for ch in args:
        if ch == ',' and d == 0: out.append(s.strip()); s = ''; continue
        d += ch == '('; d -= ch == ')'; s += ch
    if s.strip() and s.strip() != 'void': out.append(s.strip())
    return ret, out
IFACE, iface_id = [], {}
def iface(k, side=None): # k là kết quả của kind() cho kiểu được trỏ tới; trả về số của giao diện COM, None nếu không phải
    if k[0] != 'rec': return None
    f = A.rec[k[2]][0]
    m = re.match(r'(?:const )?(?:struct )?(\w+Vtbl) ?\* ?lpVtbl$', f[0][2]) if len(f) == 1 else None
    if not m or 'struct ' + m[1] not in A.rec: return None
    if m[1] not in iface_id: iface_id[m[1]] = len(IFACE); IFACE.append(m[1])
    return iface_id[m[1]]
DIG = '0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ'
def arg(ta, tb):
    if re.search(r'\b(va_list|__gnuc_va_list|__builtin_va_list)\b', ta): return 'V'
    ka, kb = A.kind(ta), B.kind(tb)
    if ka[0] == 'fl': return 'f' if ka[1] == 4 else 'd'
    if ka[0] == 'fp' : return 'p'
    if ka[0] == 'arr' and kb[0] == 'arr': ka = ('ptr', 4, ka[2][0]); kb = ('ptr', 8, kb[2][0])
    if ka[0] != kb[0]: return '!'
    if ka[0] == 'ptr':
        const = 'const' in ta or ta.startswith(('LPC', 'PC', 'LPCW'))
        ia, ib = A.kind(ka[2]), B.kind(kb[2])
        if ia[2] == 'struct _RTL_CRITICAL_SECTION': return 'K'
        if re.search(r'SRWLOCK|CONDITION_VARIABLE|RUN_ONCE|INIT_ONCE', ta): return 'L'
        if ia[0] == 'ptr':
            f = iface(A.kind(ia[2]))
            if f is not None: return 'I' + DIG[f // 62] + DIG[f % 62]
        if ia[0] in ('ptr', 'fp'): return 'P'
        if ia[0] == 'int' and ia[1] != ib[1]: return 'P'
        if ia[0] == 'rec' and ia[2] not in PLAIN and 'Vtbl' not in ia[2]:
            if any('Vtbl' in x[2] for x in A.rec[ia[2]][0][:1]): return 'p'
            l = layout(ia[2])
            if l is None: return '!'
            if l >= 0: return ('T' if const else 'S') + DIG[l // 62] + DIG[l % 62]
        return 'p'
    if ka[0] == 'int':
        if ka[1] == 8: return 'q'
        if ka[1] != kb[1]: return 'p' if ka[2] in SIGNED else 'i'
        return 'i' if ka[1] == 4 or ka[2] not in SIGNED else 'i'
    if ka[0] == 'rec':
        if ka[1] <= 4: return 'i'
        if ka[1] == 8 and kb[1] == 8: return 'q'
        return 'B' + DIG[ka[1] // 4] if ka[1] == kb[1] else '!'
    return 'i'
def ret(ta, tb):
    ka, kb = A.kind(ta), B.kind(tb)
    if ka[0] == 'fl': return 'f' if ka[1] == 4 else 'd'
    if ka[0] == 'ptr':
        f = iface(A.kind(ka[2]))
        if f is not None: return 'I' + DIG[f // 62] + DIG[f % 62]
    if ka[0] in ('ptr', 'fp'): return 'p'
    if ka[1] == 8: return 'q'
    return 'i' if ka[1] == kb[1] else 'p'
WIDTH = {'q': 8, 'd': 8}
def width(sig):
    n, i = 0, 0
    while i < len(sig):
        c = sig[i]
        if c == 'J': n += 4; i += 2; continue
        if c == 'B': n += 4 * DIG.index(sig[i + 1]); i += 2; continue
        n += WIDTH.get(c, 4); i += 3 if c in 'STI' else 1
    return n

def riid(q, aa): # void ** đứng sau một REFIID: đối tượng thuộc kiểu ghi trong REFIID đó. Jk: k là số thứ tự của REFIID
    at = None
    for k, x in enumerate(aa[:len(q)]):
        if re.search(r'\bREFIID\b|IID \*|const GUID \*', x): at = k
        elif q[k] == 'P' and at is not None and A.strip(A.kind(x)[2]) in ('void *', 'LPVOID', 'PVOID'): q[k] = 'J' + DIG[at]
    return q
sig, std = {}, {}
for lib in sorted(glob.glob('/usr/i686-w64-mingw32/lib/lib*.a')):
    b = os.path.basename(lib)
    if re.match(r'lib(mingw|gcc|stdc|supc|ssp|gomp|atomic|quad|win|pthread|uuid|dxguid|dinput|crt|msvcr|ucrt)', b): continue
    for l in subprocess.run(['i686-w64-mingw32-nm', lib], capture_output=True, text=True).stdout.split('\n'):
        m = re.search(r' T _(\w+)@(\d+)$', l)
        if m and int(m[2]) % 4 == 0 and int(m[2]) <= 100: std.setdefault(m[1], int(m[2]))
for n, t in A.fn.items():
    if n not in B.fn or n.startswith('__builtin'): continue
    ra, aa = split(t); rb, ab = split(B.fn[n])
    if len(aa) != len(ab): continue
    va = '...' in aa
    q = [arg(x, y) for x, y in zip(aa, ab) if x != '...']
    q = riid(q, aa)
    if re.search(r'printf|scanf', n) and (va or 'V' in q): # tham số khuôn: chuỗi const ngay trước phần tham số thay đổi
        last = q.index('V') if 'V' in q else len(q)
        for k in range(last - 1, -1, -1):
            if q[k] == 'p' and 'const' in aa[k] + (' const' if aa[k].startswith('LPC') else '') and A.kind(aa[k])[0] == 'ptr':
                q[k] = 'M' if A.kind(A.kind(aa[k])[2])[1] == 2 else 'm'; break
    s = ''.join(q)
    sc = 'stdcall' in t
    if n in std:
        if width(s) != std[n]: s = 'p' * (std[n] // 4)
        sc = True
    sig[n] = ('s' if sc else 'c') + ret(ra, rb) + s + ('v' if va else '')
for n, k in std.items():
    if n not in sig: sig[n] = 'sp' + 'p' * (k // 4)
# Kê tay: mảng handle có số phần tử ở tham số khác (A<k>), vùng đệm WSABUF (W<k>), và hàm mà tiêu đề khai khác bản thật
HAND = {
    'WaitForMultipleObjects': 'siiA0ii', 'WaitForMultipleObjectsEx': 'siiA0iii', 'MsgWaitForMultipleObjects': 'siiA0iii', 'MsgWaitForMultipleObjectsEx': 'siiA0iii',
    '__getmainargs': 'ciPPPiP'.replace('PPPiP', 'pPPip'), '__wgetmainargs': 'cipPPip', '_initterm': 'ciNN', '_initterm_e': 'ciNN',
    '_onexit': 'cpp', 'atexit': 'cip', '__dllonexit': 'cppPP', '_control87': 'ciii', '_controlfp': 'ciii',
    'WSASend': 'siiW2ipipp', 'WSARecv': 'siiW2ippPp', 'WSASendTo': 'siiW2ipipipp', 'WSARecvFrom': 'siiW2ippppPp',
}
sig.update(HAND)
NAMED = {'CREATESTRUCT': 'struct tagCREATESTRUCTA', 'NCCALC': 'struct tagNCCALCSIZE_PARAMS', 'WINDOWPOS': 'struct tagWINDOWPOS', 'DRAWITEM': 'struct tagDRAWITEMSTRUCT', 'MEASUREITEM': 'struct tagMEASUREITEMSTRUCT',
         'DELETEITEM': 'struct tagDELETEITEMSTRUCT', 'COMPAREITEM': 'struct tagCOMPAREITEMSTRUCT', 'NMHDR': 'struct tagNMHDR', 'COPYDATA': 'struct tagCOPYDATASTRUCT', 'HELPINFO': 'struct tagHELPINFO',
         'LCONV': 'struct lconv', 'MDICREATE': 'struct tagMDICREATESTRUCTA', 'MINMAX': 'struct tagMINMAXINFO', 'STYLE': 'struct tagSTYLESTRUCT', 'RECT': 'struct tagRECT', 'NMLISTVIEW': 'struct tagNMLISTVIEW', 'WNDCLASSEX': 'struct tagWNDCLASSEXA'}
NAMED = {k: layout(v) if v in A.rec else None for k, v in NAMED.items()}
methods, i = [], 0 # mỗi giao diện: chữ ký từng hàm. Duyệt tới khi không còn giao diện mới
while i < len(IFACE):
    fa, fb, row = A.rec['struct ' + IFACE[i]][0], B.rec.get('struct ' + IFACE[i], [[]])[0], []
    for x, y in zip(fa, fb):
        m = re.match(r'(.*?) \(\*\)\((.*)\)( __attribute__\(\(\w+\)\))? (\w+)$', x[2]); m2 = re.match(r'(.*?) \(\*\)\((.*)\)( __attribute__\(\(\w+\)\))? (\w+)$', y[2])
        if not m or not m2: row.append('?'); continue
        ra, aa = split('%s (%s)' % (m[1], m[2])); rb, ab = split('%s (%s)' % (m2[1], m2[2]))
        q = riid([arg(u, v) for u, v in zip(aa, ab)], aa)
        row.append('s' + ret(ra, rb) + ''.join(q))
    methods.append(row); i += 1
guids = {}
for f in glob.glob(INC + '/*.h'):
    for m in re.finditer(r'DEFINE_GUID\s*\(\s*IID_(\w+)\s*,\s*((?:0x[0-9a-fA-F]+\s*,?\s*){11})\)', open(f, errors='replace').read()):
        guids.setdefault(m[1], [int(v, 16) for v in re.findall(r'0x[0-9a-fA-F]+', m[2])])
names = sorted(sig)
w = sys.stdout.write
w('// Sinh bằng tools/gen_wow.py từ tệp tiêu đề mingw-w64. Đừng sửa tay.\n// %d hàm, %d kiểu struct đổi bố cục giữa 32 và 64 bit. Ý nghĩa từng chữ: xem đầu nt_wow.c.\n#include "nt_wow.h"\n' % (len(names), len(layouts)))
w('const i16 wow_named[] = { %s };\n' % ', '.join('[WL_%s] = %d' % (k, -1 if v is None else v) for k, v in NAMED.items()))
w('const u32 wow_sig_count = %d;\nconst char wow_sigs[] =\n' % len(names))
off, o = [], 0
for n in names:
    s = n + ' ' + sig[n]; off.append(o); o += len(s) + 1
    w('"%s\\0"\n' % s)
w(';\nconst u32 wow_sig_at[] = {\n')
for i in range(0, len(off), 16): w(','.join(map(str, off[i:i + 16])) + ',\n')
w('};\nconst WowField wow_fields[] = {\n')
pos, rows = 0, []
for n, sz, fl, l in layouts:
    rows.append((sz, fl, pos, len(l), n)); pos += len(l)
    w(''.join('{%d,%d,%d,%d},' % x for x in l) + '\n')
w('};\nconst WowLayout wow_layouts[] = {\n')
for sz, fl, p, k, n in rows: w('{%d,%d,%d,%d,%d}, // %s\n' % (sz[0], sz[1], p, k, fl, re.sub(r'\(.*', '', n)))
w('};\nconst char wow_methods[] =\n')
at, o = [], 0
for n, r in zip(IFACE, methods):
    at.append((o, len(r))); t = ''.join(x + '\\0' for x in r); o += sum(len(x) + 1 for x in r)
    w('"%s" // %s\n' % (t, n[:-4]))
w('"";\nconst WowIface wow_ifaces[] = {\n')
for n, (p, k) in zip(IFACE, at):
    g = guids.get(n[:-4], [0] * 11)
    w('{{0x%x,0x%x,0x%x,{%s}},%d,%d,"%s"},\n' % (g[0], g[1], g[2], ','.join(map(str, g[3:])), p, k, n[:-4]))
w('};\nconst u32 wow_iface_count = %d;\nconst u32 wow_layout_count = %d;\n' % (len(IFACE), len(rows)))
sys.stderr.write('%d hàm, %d struct, %d hàm có tham số chưa đổi được\n' % (len(names), len(layouts), sum('!' in s for s in sig.values())))
