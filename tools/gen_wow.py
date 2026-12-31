#!/usr/bin/env python3
# Sinh engine/nt_wow_tab.c: chữ ký của các hàm Windows cho chương trình 32 bit, lấy từ tệp tiêu đề của mingw-w64 (cần clang)
# và từ các thư viện nhập i686 (tên _Func@N cho biết số byte tham số). Chạy lại khi cần thêm tệp tiêu đề:
#   tools/gen_wow.py > engine/nt_wow_tab.c
import glob, re, subprocess, sys, tempfile, os
INC = '/usr/share/mingw-w64/include'
EXTRA = ''
PRE = '''#define _WIN32_WINNT 0x0A00
#define WINVER 0x0A00
#define __USE_MINGW_ANSI_STDIO 0
#define DIRECTINPUT_VERSION 0x0800
#define DIRECTDRAW_VERSION 0x0700
#define DIRECT3D_VERSION 0x0700
#define DIRECTSOUND_VERSION 0x0900
#define GL_GLEXT_PROTOTYPES
#define WGL_WGLEXT_PROTOTYPES
#define GDIPVER 0x0110
'''
inc = lambda t: PRE + ''.join('#include <%s>\n' % h for h in t.split())
# Mỗi lượt đọc riêng vì các tệp tiêu đề tranh tên nhau: Direct3D 8 và 7 dùng lại tên struct của Direct3D 9 với nội dung khác nên phải đọc riêng
PASSES = [inc('''winsock2.h ws2tcpip.h windows.h winternl.h psapi.h tlhelp32.h shlobj.h shlwapi.h shellapi.h commctrl.h commdlg.h mmsystem.h ole2.h
wincrypt.h winhttp.h iphlpapi.h dbghelp.h xinput.h stdio.h stdlib.h string.h math.h time.h io.h process.h locale.h wchar.h conio.h direct.h sys/stat.h sys/timeb.h signal.h setjmp.h float.h
d3d9.h ddraw.h dsound.h dinput.h dxgi1_6.h d3d11_4.h d3d10_1.h d3d10effect.h d3dcompiler.h mmdeviceapi.h audioclient.h wincodec.h d3dx9.h d3dx9xof.h dxfile.h xaudio2.h xaudio2fx.h strmif.h mfapi.h mfidl.h mfreadwrite.h
endpointvolume.h audiopolicy.h dmusici.h d3d11shader.h propsys.h wbemcli.h
bcrypt.h ncrypt.h setupapi.h cfgmgr32.h wtsapi32.h userenv.h uxtheme.h dwmapi.h imm.h usp10.h powrprof.h avrt.h sddl.h aclapi.h wintrust.h softpub.h mscat.h imagehlp.h lm.h wlanapi.h windns.h vfw.h msacm.h evntprov.h evntrace.h ras.h hidsdi.h hidpi.h
urlmon.h shellscalingapi.h propvarutil.h wincred.h winspool.h winver.h winusb.h ntsecapi.h mswsock.h ws2spi.h wsnwlink.h icmpapi.h oleacc.h olectl.h oledlg.h richedit.h dwrite_3.h d2d1.h dcomp.h pdh.h werapi.h restartmanager.h msi.h msiquery.h fci.h compressapi.h
winnetwk.h winsafer.h authz.h errorrep.h lzexpand.h ddeml.h mscoree.h sspi.h security.h schannel.h dxva2api.h physicalmonitorenumerationapi.h highlevelmonitorconfigurationapi.h lowlevelmonitorconfigurationapi.h clfsw32.h ktmw32.h virtdisk.h qos2.h rtutils.h
bluetoothapis.h sensapi.h appmodel.h roapi.h winstring.h pathcch.h fenv.h complex.h mbstring.h search.h malloc.h ctype.h wctype.h errno.h fcntl.h share.h sys/utime.h sys/locking.h joystickapi.h timeapi.h mfplay.h mfobjects.h dshow.h dmo.h cryptuiapi.h
rpcdce.h rpcndr.h stdint.h inttypes.h''' + EXTRA), inc('windows.h d3d8.h'), inc('windows.h ddraw.h d3d.h'), inc('windows.h wininet.h'), inc('windows.h GL/gl.h GL/glext.h GL/glu.h GL/wglext.h'), inc('windows.h objidl.h gdiplus/gdiplus.h gdiplus/gdiplusflat.h gdiplus.h')]
def clang(t, *a):
    with tempfile.TemporaryDirectory() as d:
        p = os.path.join(d, 'a.c'); open(p, 'w').write(PASSES[PASS])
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
PASS = 0
from concurrent.futures import ThreadPoolExecutor
SIDES = []
for PASS in range(len(PASSES)): SIDES.append((Side('i686', 4), Side('x86_64', 8)))
A, B = SIDES[0]

SIGNED = {'int', 'long', 'long long', 'short', 'signed char', 'char'}
def leaves(name): # [(o32, o64, len, loại)] ; loại 0 chép, 1 con trỏ hay số cỡ con trỏ không dấu, 2 có dấu
    if name in ('struct tagVARIANT', 'struct tagPROPVARIANT'): return [(0, 0, 16, 3)] # wow_conv tự xem kiểu của giá trị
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
layouts, lay_id, lay_same = [], {}, {}
PLAIN = {'struct _iobuf', 'struct _RTL_CRITICAL_SECTION'}
def layout(name): # -1: hai bên giống nhau; None: không đổi được
    if (PASS, name) in lay_id: return lay_id[PASS, name]
    l = leaves(name); sz = A.rec[name][1], B.rec[name][1]
    same = sz[0] == sz[1] and [x[0] for x in A.rec[name][0]] == [x[0] for x in B.rec.get(name, [[]])[0]] and not any('*' in x[2] for x in A.rec[name][0])
    if l is None: r = -1 if same else None
    elif sz[0] == sz[1] and not any(x[3] for x in l) and all(x[0] == x[1] for x in l): r = -1
    else:
        first = A.rec[name][0][0][2]
        flag = 1 if re.search(r'(DWORD|UINT|ULONG|int) \w*(size|cb|length)\w*$', first, re.I) else 0
        key = (sz, flag, tuple(l)); r = lay_same.get(key)
        if r is None: r = lay_same[key] = len(layouts); layouts.append((name, sz, flag, l))
    lay_id[PASS, name] = r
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
IFACE, iface_id, iface_pass = [], {}, {}
def iface_add(n):
    if n not in iface_id: iface_id[n] = len(IFACE); IFACE.append(n); iface_pass[n] = PASS
    return iface_id[n]
def iface(k): # k là kết quả của kind() cho kiểu được trỏ tới; trả về số của giao diện COM, None nếu không phải
    if k[0] != 'rec': return None
    f = A.rec[k[2]][0]
    m = re.match(r'(?:const )?(?:struct )?(\w+Vtbl) ?\* ?(?:const )?lpVtbl$', f[0][2]) if len(f) == 1 else None
    if not m or 'struct ' + m[1] not in A.rec: return None
    return iface_add(m[1])
DIG = '0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ'
two = lambda k: DIG[k // 62] + DIG[k % 62]
CBS, cb_id = [], {}
MACRO = {'struct _D3DXMACRO', 'struct _D3D_SHADER_MACRO', 'struct _D3D10_SHADER_MACRO'}
def callback(ta, tb): # con trỏ hàm: chỉ kê khi có tham số phải đổi bố cục hay là đối tượng COM
    m = re.match(r'(.*?)\s*\(\*\)\((.*)\)( __attribute__\(\(\w+\)\))?$', A.kind(ta)[2]); m2 = re.match(r'(.*?)\s*\(\*\)\((.*)\)( __attribute__\(\(\w+\)\))?$', B.kind(tb)[2])
    if not m or not m2 or '...' in m[2] or '(*)' in m[2]: return 'p'
    (ra, aa), (rb, ab) = split('%s (%s)' % (m[1], m[2])), split('%s (%s)' % (m2[1], m2[2]))
    q = [arg(x, y) for x, y in zip(aa, ab)]
    if len(aa) != len(ab) or not any(x[0] in 'STUYDqdf' for x in q) or '!' in ''.join(q): return 'p'
    s = 's' + ret(ra, rb) + ''.join(q)
    if s not in cb_id: cb_id[s] = len(CBS); CBS.append(s)
    return 'C' + two(cb_id[s])
def is_const(t, n=0): # thứ được trỏ tới có const không, đi qua các typedef (LPCRECT có, PCOMBOBOXINFO không)
    if '*' in t: return 'const' in t[:t.rindex('*')]
    b = A.strip(t)
    return b in A.td and n < 20 and A.td[b] != t and is_const(A.td[b], n + 1)
def arg(ta, tb):
    if re.search(r'\b(va_list|__gnuc_va_list|__builtin_va_list)\b', ta): return 'V'
    ka, kb = A.kind(ta), B.kind(tb)
    if ka[0] == 'fl': return 'f' if ka[1] == 4 else 'd'
    if ka[0] == 'fp': return callback(ta, tb)
    if ka[0] == 'arr' and kb[0] == 'arr': ka = ('ptr', 4, ka[2][0]); kb = ('ptr', 8, kb[2][0])
    if ka[0] != kb[0]: return '!'
    if ka[0] == 'ptr':
        const = is_const(ta)
        ia, ib = A.kind(ka[2]), B.kind(kb[2])
        if ia[2] == 'struct _RTL_CRITICAL_SECTION': return 'K'
        if re.search(r'SRWLOCK|CONDITION_VARIABLE|RUN_ONCE|INIT_ONCE', ta): return 'L'
        if ia[0] == 'ptr':
            f = iface(A.kind(ia[2]))
            if f is not None: return ('N' if re.search(r'\*\s*const \*$', ta) else 'I') + two(f)
        if ia[0] in ('ptr', 'fp'): return 'P'
        if ia[0] == 'int' and ia[1] != ib[1]: return 'P'
        if ia[2] == 'struct XAUDIO2_VOICE_SENDS': return 'E'
        if ia[2] == 'struct XAUDIO2_EFFECT_CHAIN': return 'H'
        if ia[2] in MACRO: return 'Q'
        if ia[2] == 'struct _OVERLAPPED': return 'Y'
        if ia[2] == 'struct wavehdr_tag': return 'D'
        if ia[0] == 'rec' and ia[2] not in PLAIN and 'Vtbl' not in ia[2]:
            f = iface(ia)
            if f is not None: return 'U' + two(f)
            if any('Vtbl' in x[2] for x in A.rec[ia[2]][0][:1]): return 'p'
            l = layout(ia[2])
            if l is None: return '!'
            if l >= 0: return ('T' if const else 'S') + two(l)
        return 'p'
    if ka[0] == 'int':
        if ka[1] == 8: return 'q'
        if ka[1] != kb[1]: return 'p' if ka[2] in SIGNED else 'i'
        return 'i'
    if ka[0] == 'rec':
        if ka[1] <= 4: return 'i'
        if ka[1] == 8 and kb[1] == 8: return 'q'
        l = layout(ka[2])
        if l is not None and l >= 0: return 'G' + two(l) # struct truyền theo giá trị mà hai bên khác bố cục (VARIANT)
        return 'B' + DIG[ka[1] // 4] if ka[1] == kb[1] else '!'
    return 'i'
def ret(ta, tb):
    ka, kb = A.kind(ta), B.kind(tb)
    if ka[0] == 'fl': return 'f' if ka[1] == 4 else 'd'
    if ka[0] == 'ptr':
        f = iface(A.kind(ka[2]))
        if f is not None: return 'I' + two(f)
    if ka[0] in ('ptr', 'fp'): return 'p'
    if ka[1] == 8: return 'q'
    return 'i' if ka[1] == kb[1] else 'p'
WIDTH, MORE = {'q': 8, 'd': 8}, {'S': 2, 'T': 2, 'I': 2, 'U': 2, 'C': 2, 'N': 3, 'O': 3, 'X': 3, 'Z': 3, 'J': 1, 'A': 1, 'W': 1}
def width(sig):
    n, i = 0, 0
    while i < len(sig):
        c = sig[i]
        if c == '@': break
        if c == 'B': n += 4 * DIG.index(sig[i + 1]); i += 2; continue
        if c == 'G': n += (layouts[DIG.index(sig[i + 1]) * 62 + DIG.index(sig[i + 2])][1][0] + 3) & ~3; i += 3; continue
        n += WIDTH.get(c, 4); i += 1 + MORE.get(c, 0)
    return n

def near(q, k): # ô nào giữ số phần tử của mảng ở ô k: số nguyên đứng ngay trước, không thì đứng ngay sau
    for j in range(k - 1, 0, -1):
        if q[j] == 'i': return j
        if q[j][0] not in 'NO': break
    return k + 1 if k + 1 < len(q) and q[k + 1] == 'i' else None
def finish(q, aa, name=''):
    at = None
    for k, x in enumerate(aa[:len(q)]): # void ** đứng sau một REFIID: đối tượng thuộc kiểu ghi trong REFIID đó. Jk: k là số thứ tự của REFIID
        if re.search(r'\bREFIID\b|IID \*|const GUID \*', x): at = k
        elif q[k] == 'P' and at is not None and A.strip(A.kind(x)[2]) in ('void *', 'LPVOID', 'PVOID'): q[k] = 'J' + DIG[at]
    for k, x in enumerate(aa[:len(q)]): # mảng
        if q[k][0] == 'N': n = near(q, k); q[k] = q[k] + DIG[n] if n is not None else 'p'
        elif q[k][0] == 'I' and re.match(r'(\w\wGet(ConstantBuffers1?|ShaderResources|Samplers|UnorderedAccessViews|RenderTargets(AndUnorderedAccessViews)?|VertexBuffers)|SOGetTargets)$', name) and k > 1 and q[k - 1] == 'i': q[k] = 'O' + q[k][1:] + DIG[k - 1]
        elif q[k][0] == 'T' and re.search(r'INPUT_ELEMENT_DESC|SO_DECLARATION_ENTRY', x) and k + 1 < len(q): q[k] = 'X' + q[k][1:] + DIG[k + 1]
        elif q[k][0] == 'T' and 'DSBPOSITIONNOTIFY' in x and q[k - 1] == 'i': q[k] = 'X' + q[k][1:] + DIG[k - 1]
        elif q[k][0] == 'T' and 'SUBRESOURCE_DATA' in x and re.match(r'CreateTexture[123]D1?$', name): q[k] = 'Z' + q[k][1:] + name[13]
    return ''.join(q)
def hook(i, m): # hàm cần làm thêm việc trước hay sau: xem nt_wow_com.c
    if re.match(r'ID3D11DeviceContext\d?$', i) and m in ('Map', 'Unmap'): return '@M' if m == 'Map' else '@m'
    if re.match(r'ID3D10(Buffer|Texture[123]D)$', i) and m in ('Map', 'Unmap'): return ('@B' if 'Buffer' in i else '@T') if m == 'Map' else '@n'
    if m == 'GetEffectParameters': return '@V'
    if m == 'GetPrivateData': return '@P'
    if m == 'SetPrivateData' and i.startswith('IDirect3D'): return '@p'
    if re.match(r'IDXGISurface\d?$', i) and m in ('Map', 'Unmap'): return '@S' if m == 'Map' else '@n'
    if re.match(r'IDirectInputDevice\d?[AW]$', i) and m in ('SetDataFormat', 'GetDeviceData', 'SendDeviceData'): return {'S': '@F', 'G': '@G'}[m[0]] if m != 'SendDeviceData' else ''
    return ''
std = {}
for lib in sorted(glob.glob('/usr/i686-w64-mingw32/lib/lib*.a')):
    b = os.path.basename(lib)
    if re.match(r'lib(d3dx8|mingw|gcc|stdc|supc|ssp|gomp|atomic|quad|winpthread|pthread|uuid|dxguid|dinput|crt|msvcr|ucrt)', b): continue
    for l in subprocess.run(['i686-w64-mingw32-nm', lib], capture_output=True, text=True).stdout.split('\n'):
        m = re.search(r' T _(\w+)@(\d+)$', l)
        if m and int(m[2]) % 4 == 0 and int(m[2]) <= 100: std.setdefault(m[1], int(m[2]))
guids = {}
def hexes(t): return [int(v, 16) for v in re.findall(r'0x[0-9a-fA-F]+', t)]
for f in sorted(glob.glob(INC + '/*.h')):
    t = open(f, errors='replace').read()
    for m in re.finditer(r'(?:DEFINE_GUID|DEFINE_IID)\s*\(\s*IID_(\w+)\s*,\s*((?:0x[0-9a-fA-F]+[lL]?\s*,?\s*){11})\)', t): guids.setdefault(m[1], hexes(m[2]))
    for m in re.finditer(r'DECLARE_INTERFACE_IID_\(\s*(\w+)\s*,\s*\w+\s*,\s*"([0-9a-fA-F-]{36})"|MIDL_INTERFACE\("([0-9a-fA-F-]{36})"\)\s*(\w+)', t):
        g = (m[2] or m[3]).replace('-', ''); guids.setdefault(m[1] or m[4], [int(g[:8], 16), int(g[8:12], 16), int(g[12:16], 16)] + [int(g[i:i + 2], 16) for i in range(16, 32, 2)])
sig, methods = {}, {}
WANT = re.compile(r'I(D3D(10|11|X)|Direct3D|DirectDraw|DirectInput|DirectSound|DirectMusic|DirectX|DXGI|XAudio2|XAPO|MF|MM|Audio|WIC|Unknown|Class|Stream|Sequential|Malloc|Persist)\w*Vtbl$')
for PASS, (A, B) in enumerate(SIDES):
    for n in A.rec: # kiểu chỉ tới được qua QueryInterface
        m = re.match(r'struct (I\w+Vtbl)$', n)
        if m and (WANT.match(m[1]) or m[1][:-4] in guids) and n in B.rec and not re.search(r'12', m[1]): iface_add(m[1])
    for n, t in A.fn.items():
        if n not in B.fn or n.startswith('__builtin') or n in sig: continue
        ra, aa = split(t); rb, ab = split(B.fn[n])
        if len(aa) != len(ab): continue
        va = '...' in aa
        q = [arg(x, y) for x, y in zip(aa, ab) if x != '...']
        finish(q, aa)
        if re.search(r'printf|scanf', n) and (va or 'V' in q): # tham số khuôn: chuỗi const ngay trước phần tham số thay đổi
            last = q.index('V') if 'V' in q else len(q)
            for k in range(last - 1, -1, -1):
                if q[k] == 'p' and 'const' in aa[k] + (' const' if aa[k].startswith('LPC') else '') and A.kind(aa[k])[0] == 'ptr':
                    q[k] = 'M' if A.kind(A.kind(aa[k])[2])[1] == 2 else 'm'; break
        s = ''.join(q)
        sc = 'stdcall' in t
        if n in std:
            if width(s) != std[n] and std[n]: s = 'p' * (std[n] // 4) # @0 ở một hàm có tham số: thư viện chỉ chuyển tiếp, tin tệp tiêu đề
            sc = True
        sig[n] = ('s' if sc else 'c') + ret(ra, rb) + s + ('v' if va else '')
    i = 0
    while i < len(IFACE): # mỗi giao diện: chữ ký từng hàm. Duyệt tới khi không còn giao diện mới
        n = IFACE[i]; i += 1
        if n in methods or iface_pass[n] != PASS: continue
        fa, fb, row = A.rec['struct ' + n][0], B.rec.get('struct ' + n, [[]])[0], []
        methods[n] = row
        for x, y in zip(fa, fb):
            F = r'(.*?)\s*\(\*\)\((.*)\)( __attribute__\(\(\w+\)\))? (\w+)$'
            m, m2 = re.match(F, x[2]), re.match(F, y[2])
            if not m or not m2: row.append('?'); continue
            ra, aa = split('%s (%s)' % (m[1], m[2])); rb, ab = split('%s (%s)' % (m2[1], m2[2]))
            q = [arg(u, v) for u, v in zip(aa, ab)]
            if q: q[0] = 'p'
            conv = 's' if not m[3] or 'stdcall' in m[3] or 'thiscall' in m[3] else 'c'
            row.append(conv + ret(ra, rb) + finish(q, aa, m[4]) + hook(n[:-4], m[4]))
for n, k in std.items():
    if n not in sig: sig[n] = 'sp' + 'p' * (k // 4)
# Kê tay: mảng handle có số phần tử ở tham số khác (A<k>), vùng đệm WSABUF (W<k>), và hàm mà tiêu đề khai khác bản thật
HAND = {
    'DriverCallback': 'siiipiiii',
    'WaitForMultipleObjects': 'siiA0ii', 'WaitForMultipleObjectsEx': 'siiA0iii', 'MsgWaitForMultipleObjects': 'siiA0iii', 'MsgWaitForMultipleObjectsEx': 'siiA0iii',
    'CoWaitForMultipleHandles': 'siiiiA2p', 'CoWaitForMultipleObjects': 'siiiiA2p', 'WSAWaitForMultipleEvents': 'siiA0iii', 'ConnectEx': 'siipipipY', 'DisconnectEx': 'siiYii',
    '__getmainargs': 'ciPPPiP'.replace('PPPiP', 'pPPip'), '__wgetmainargs': 'cipPPip', '_initterm': 'cipp', '_initterm_e': 'cipp',
    '_onexit': 'cpp', 'atexit': 'cip', '__dllonexit': 'cppPP', '_control87': 'ciii', '_controlfp': 'ciii',
    'WSASend': 'siiW2ipiYp', 'WSARecv': 'siiW2ippYp', 'WSASendTo': 'siiW2ipipiYp', 'WSARecvFrom': 'siiW2ippppYp',
    'DirectDrawCreateEx': 'sipJ2pp', 'X3DAudioInitialize': 'ciifp', 'X3DAudioCalculate': 'cipppip',
}
for k, w in (('f', ''), ('fw', 'w')): # UCRT: cờ 8 byte đứng đầu, locale đứng trước va_list
    for e in ('', '_s', '_p'): HAND['__stdio_common_v%sprintf%s' % (k, e)] = 'ciqp%spV' % 'mM'[k == 'fw']
for k, m in (('s', 'm'), ('sw', 'M')):
    for e in ('', '_s', '_p'): HAND['__stdio_common_v%sprintf%s' % (k, e)] = 'ciqpp%spV' % m
    HAND['__stdio_common_v%sprintf_s' % {'s': 'sn', 'sw': 'snw'}[k]] = 'ciqppp%spV' % m
    HAND['__stdio_common_v%sscanf' % k] = 'ciqpp%spV' % m
    HAND['__stdio_common_v%sscanf' % {'s': 'f', 'sw': 'fw'}[k]] = 'ciqp%spV' % m
    for e in ('', '_s', '_p'): HAND['__conio_common_vc%sprintf%s' % (k[1:], e)] = 'ciq%spV' % m
    HAND['__conio_common_vc%sscanf' % k[1:]] = 'ciq%spV' % m
for n in ('_malloc_base', 'malloc'): HAND[n] = 'cpi'
for n in ('_calloc_base', '_recalloc_base'): HAND[n] = 'cpii' if 'ca' in n[:3] else 'cpii'
HAND.update({'_recalloc_base': 'cppii', '_recalloc': 'cppii', '_realloc_base': 'cppi', '_msize_base': 'cip', '_free_base': 'cip', '_aligned_msize': 'cipii', '_aligned_recalloc': 'cppiii', '_aligned_offset_recalloc': 'cppiiii',
    '_scalbf': 'cffi', '_hypotf': 'cfff', '_dclass': 'cid', '_fdclass': 'cif', '_dtest': 'cip', '_fdtest': 'cip', '_dsign': 'cid', '_fdsign': 'cif', '_dpcomp': 'cidd', '_fdpcomp': 'ciff', 'DbgPrint': 'cimv', 'DbgPrintEx': 'ciiimv',
    '_set_controlfp': 'cvii'.replace('v', 'i'), '_wtoll': 'cqp', '_strtoll_l': 'cqppip', '_strtoull_l': 'cqppip', '_wcstoll_l': 'cqppip', '_wcstoull_l': 'cqppip', '_atoll_l': 'cqpp', '_wtoll_l': 'cqpp',
    'ProcessPrng': 'sipi', 'XAudio2CreateWithVersionInfo': 'sIXAiii'})
al, ct = two(iface_id['ID3DXAllocateHierarchyVtbl']), two(iface_id['ID3DXAnimationControllerVtbl']) # D3DXFRAME do chương trình cấp: engine đọc theo bố cục 32 bit, đừng đổi
HAND.update({'D3DXFrameFind': 'sppp', 'D3DXFrameAppendChild': 'sipp', 'D3DXFrameNumNamedMatrices': 'sip', 'D3DXFrameDestroy': 'sipU' + al, 'D3DXFrameRegisterNamedMatrices': 'sipU' + ct})
HAND['XAudio2CreateWithVersionInfo'] = 'siI%siii' % two(iface_id['IXAudio2Vtbl'])
sig.update(HAND)
sig['D3D10PreprocessShader'] = sig['D3DPreprocess']
PASS = 0; A, B = SIDES[0]
def iid2(n): return two(iface_id[n + 'Vtbl'])
u = iid2('IUnknown')
for n in ('CreateAudioVolumeMeter', 'CreateAudioReverb'): sig[n] = 'siI' + u
for n in ('XAudio2CreateVolumeMeter', 'XAudio2CreateReverb'): sig[n] = 'siI' + u + 'i'
sig['CreateFX'] = 'cipI' + u + 'pi'
for n in ('Direct3DCreate8',): sig[n] = 'sI' + iid2('IDirect3D8') + 'i'
NAMED = {'CREATESTRUCT': 'struct tagCREATESTRUCTA', 'NCCALC': 'struct tagNCCALCSIZE_PARAMS', 'WINDOWPOS': 'struct tagWINDOWPOS', 'DRAWITEM': 'struct tagDRAWITEMSTRUCT', 'MEASUREITEM': 'struct tagMEASUREITEMSTRUCT',
         'DELETEITEM': 'struct tagDELETEITEMSTRUCT', 'COMPAREITEM': 'struct tagCOMPAREITEMSTRUCT', 'NMHDR': 'struct tagNMHDR', 'COPYDATA': 'struct tagCOPYDATASTRUCT', 'HELPINFO': 'struct tagHELPINFO',
         'LCONV': 'struct lconv', 'MDICREATE': 'struct tagMDICREATESTRUCTA', 'MINMAX': 'struct tagMINMAXINFO', 'STYLE': 'struct tagSTYLESTRUCT', 'RECT': 'struct tagRECT', 'NMLISTVIEW': 'struct tagNMLISTVIEW', 'WNDCLASSEX': 'struct tagWNDCLASSEXA',
         'LVITEM': 'struct tagLVITEMA', 'LVCOLUMN': 'struct tagLVCOLUMNA', 'LVFIND': 'struct tagLVFINDINFOA', 'TVINSERT': 'struct tagTVINSERTSTRUCTA', 'TVITEM': 'struct tagTVITEMA', 'TCITEM': 'struct tagTCITEMA', 'HDITEM': 'struct _HD_ITEMA',
         'NMLVDISP': 'struct tagLVDISPINFO', 'NMTREEVIEW': 'struct tagNMTREEVIEWA', 'NMTVDISP': 'struct tagTVDISPINFOA', 'NMCUSTOMDRAW': 'struct tagNMCUSTOMDRAWINFO', 'TBBUTTON': 'struct _TBBUTTON', 'OTMA': 'struct _OUTLINETEXTMETRICA', 'OTMW': 'struct _OUTLINETEXTMETRICW', 'TOOLINFO': 'struct tagTOOLINFOA'}
for k, v in NAMED.items():
    if v not in A.rec: sys.stderr.write('không thấy %s\n' % v)
NAMED = {k: layout(v) if v in A.rec else None for k, v in NAMED.items()}
def hook_cb(t): # SetWindowsHookEx: kiểu struct của lParam tùy loại móc
    l = layout('struct ' + t); s = 'siip' + ('p' if l is None or l < 0 else 'S' + two(l))
    if s not in cb_id: cb_id[s] = len(CBS); CBS.append(s)
    return cb_id[s]
HOOKS = {-1: 'tagMSG', 0: 'tagEVENTMSG', 3: 'tagMSG', 4: 'tagCWPSTRUCT', 6: 'tagMSG', 7: 'tagMOUSEHOOKSTRUCT', 12: 'tagCWPRETSTRUCT', 13: 'tagKBDLLHOOKSTRUCT', 14: 'tagMSLLHOOKSTRUCT'}
HOOKS = {k + 1: hook_cb(v) for k, v in HOOKS.items()}
def UU(n): return 'U' + iid2(n)
def II(n): return 'I' + iid2(n)
MF = { # hàm Media Foundation mà tiêu đề của mingw không khai. Kiểu có hai chữ số là giao diện COM: U là đưa vào, I là nhận ra
    'MFCreateMFByteStreamOnStream': [UU('IStream'), II('IMFByteStream')], 'MFCreateMFByteStreamOnStreamEx': [UU('IStream'), II('IMFByteStream')], 'MFCreateMFByteStreamWrapper': [UU('IMFByteStream'), II('IMFByteStream')],
    'MFCreateStreamOnMFByteStream': [UU('IMFByteStream'), II('IStream')], 'MFCreateCollection': [II('IMFCollection')], 'MFCreateMediaEventResult': ['p', 'p'],
    'MFCopyPropertyStore': None }
for n, v in MF.items():
    if v: sig[n] = 'si' + ''.join(v)
names = sorted(sig)
if len(layouts) > 62 * 62 or len(IFACE) > 62 * 62: sys.exit('quá nhiều struct hay giao diện cho hai chữ số')
w = sys.stdout.write
w('// Sinh bằng tools/gen_wow.py từ tệp tiêu đề mingw-w64. Đừng sửa tay.\n// %d hàm, %d kiểu struct đổi bố cục giữa 32 và 64 bit, %d giao diện COM. Ý nghĩa từng chữ: xem đầu nt_wow.c.\n#include "nt_wow.h"\n' % (len(names), len(layouts), len(IFACE)))
w('const i16 wow_named[] = { %s };\n' % ', '.join('[WL_%s] = %d' % (k, -1 if v is None else v) for k, v in NAMED.items()))
w('const i16 wow_hooks[16] = { %s };\n' % ', '.join('[%d] = %d' % (k, v + 1) for k, v in HOOKS.items()))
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
w('};\nconst char *const wow_cbs[] = {\n%s\n};\n' % ',\n'.join('"%s"' % s for s in CBS))
w('const char wow_methods[] =\n')
at, o = [], 0
for n in IFACE:
    r = methods[n]
    at.append((o, len(r))); t = ''.join(x + '\\0' for x in r); o += sum(len(x) + 1 for x in r)
    w('"%s" // %s\n' % (t, n[:-4]))
w('"";\nconst WowIface wow_ifaces[] = {\n')
for n, (p, k) in zip(IFACE, at):
    g = guids.get(n[:-4], [0] * 11)
    w('{{0x%x,0x%x,0x%x,{%s}},%d,%d,"%s"},\n' % (g[0], g[1], g[2], ','.join(map(str, g[3:])), p, k, n[:-4]))
w('};\nconst u32 wow_iface_count = %d;\nconst u32 wow_layout_count = %d;\n' % (len(IFACE), len(rows)))
bad = [n for n in names if '!' in sig[n]]
badm = ['%s.%d' % (n[:-4], k) for n in IFACE for k, x in enumerate(methods[n]) if '!' in x or x == '?']
sys.stderr.write('%d hàm, %d struct, %d giao diện, %d kiểu callback\nhàm chưa đổi được (%d): %s\nphương thức chưa đổi được (%d): %s\n' % (len(names), len(layouts), len(IFACE), len(CBS), len(bad), ' '.join(bad), len(badm), ' '.join(badm[:80])))
