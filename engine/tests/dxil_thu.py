#!/usr/bin/env python3
# Thử d3d_dxil.c: sinh shader DXIL bằng dxil_ghep.py, dịch, kiểm bằng spirv-val, chạy compute trên lavapipe rồi so từng số với kết quả tính ở đây.
# dxil_thu.py <chương trình dxil_thu> <thư mục tạm> [tên phép thử | cfg <số>]
import os, random, re, struct, subprocess, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import dxil_ghep
TOOL, TMP = sys.argv[1], sys.argv[2]; os.makedirs(TMP, exist_ok=True)
ENV = dict(os.environ, VK_DRIVER_FILES=os.environ.get('VK_DRIVER_FILES', '/usr/share/vulkan/icd.d/lvp_icd.json'))
TYPES = '''%dx.types.Handle = type { i8* }
%dx.types.ResBind = type { i32, i32, i32, i8 }
%dx.types.ResourceProperties = type { i32, i32 }
%dx.types.CBufRet.f32 = type { float, float, float, float }
%dx.types.CBufRet.i32 = type { i32, i32, i32, i32 }
%dx.types.ResRet.f32 = type { float, float, float, float, i32 }
%dx.types.ResRet.i32 = type { i32, i32, i32, i32, i32 }
%dx.types.Dimensions = type { i32, i32, i32, i32 }
%dx.types.twoi32 = type { i32, i32 }
%dx.types.i32c = type { i32, i1 }
%dx.types.splitdouble = type { i32, i32 }
%dx.types.fouri32 = type { i32, i32, i32, i32 }
%struct.any = type { i32 }
'''
def declares(body):
    out = {}
    for m in re.finditer(r'call ([^@]+?) @(dx\.op\.[\w.]+)\(((?:[^()]|\([^()]*\))*)\)', body):
        a = re.sub(r'\{[^}]*\}', 'X', m.group(3)); out[m.group(2)] = 'declare %s @%s(%s)' % (m.group(1), m.group(2), ', '.join(x.strip().rsplit(' ', 1)[0] for x in a.split(',')))
    return '\n'.join(out.values())
def module(kind, body, res=(), sigs=('null', 'null', 'null'), props='', minor=0, extra=''): # res: (loại, id, space, reg, số lượng, dim hay cỡ, kiểu hay stride [, cờ đếm])
    md = []; n = [20]
    def node(t): md.append('!%d = !{%s}' % (n[0], t)); n[0] += 1; return '!%d' % (n[0] - 1)
    lists = {'srv': [], 'uav': [], 'cbv': [], 'smp': []}
    for r in res:
        k, i, sp, reg, cnt, a, b = r[:7]; head = 'i32 %d, %%struct.any* undef, !"r%d", i32 %d, i32 %d, i32 %d' % (i, i, sp, reg, cnt)
        ext = lambda: node('i32 1, i32 %d' % b) if a == 12 else 'null' if a == 11 else node('i32 0, i32 %d' % b)
        lists[k].append(node(head + (', i32 %d, i32 0, %s' % (a, ext()) if k == 'srv' else ', i32 %d, i1 false, i1 %s, i1 false, %s' % (a, 'true' if len(r) > 7 else 'false', ext()) if k == 'uav' else ', i32 %d, null' % a if k == 'cbv' else ', i32 %d, null' % a)))
    rs = node(', '.join(node(', '.join(lists[k])) if lists[k] else 'null' for k in ('srv', 'uav', 'cbv', 'smp'))) if res else 'null'
    sig = []
    for s in sigs:
        if s == 'null': sig.append('null'); continue
        el = [node('i32 %d, !"%s", i8 %d, i8 %d, %s, i8 %d, i32 %d, i8 %d, i32 %d, i8 %d, null' % (k, nm, ct, sv, node(', '.join('i32 %d' % x for x in ix)), ip, len(ix), cols, row, col)) for k, (nm, ct, sv, ix, ip, cols, row, col) in enumerate(s)]; sig.append(node(', '.join(el)))
    sg = node(', '.join(sig)) if any(s != 'null' for s in sigs) else 'null'; props = re.sub(r'<<(.*?)>>', lambda m: node(m.group(1)), props); pr = node(props) if props else 'null'
    ver = node('i32 1, i32 %d' % minor); sm = node('!"%s", i32 6, i32 %d' % (kind, minor)); ent = node('void ()* @main, !"main", %s, %s, %s' % (sg, rs, pr))
    if kind == 'lib': # nhiều điểm vào: lấy từ LIB_ENT (hàm, tên, thuộc tính)
        md[-1] = '!%d = !{null}' % (n[0] - 1)
        ent = ', '.join([node('null, !"", null, %s, null' % rs)] + [node('void ()* @%s, !"%s", null, null, %s' % (f, nm, node(re.sub(r'<<(.*?)>>', lambda m: node(m.group(1)), p)))) for f, nm, p in LIB_ENT])
    named = '!dx.version = !{%s}\n!dx.shaderModel = !{%s}\n!dx.entryPoints = !{%s}\n' % (ver, sm, ent) + ('!dx.resources = !{%s}\n' % rs if res else '')
    return 'target datalayout = "e"\ntarget triple = "dxil-ms-dx"\n' + TYPES + extra + '\n' + body + '\n' + declares(body) + '\n' + named + '\n'.join(md) + '\n'
def H(i, cls, rid, idx, nu='false'): return '%%%s = call %%dx.types.Handle @dx.op.createHandle(i32 57, i8 %d, i32 %d, i32 %s, i1 %s)\n' % (i, cls, rid, idx, nu)
def ST(h, at, v, t='i32'): u = 'undef'; return 'call void @dx.op.bufferStore.%s(i32 69, %%dx.types.Handle %%%s, i32 %s, i32 undef, %s %s, %s undef, %s undef, %s undef, i8 1)\n' % ('f32' if t == 'float' else t, h, at, t, v, t, t, t)
TID = '%tid = call i32 @dx.op.threadId.i32(i32 93, i32 0)\n%off = shl i32 %tid, 2\n'
U0 = ('uav', 0, 0, 0, 1, 11, 0)
def cs(body, res=(U0,), n=(16, 1, 1), extra='', minor=0): return module('cs', 'define void @main() {\n' + body + '}\n', res, props='i32 0, i64 0, i32 4, <<i32 %d, i32 %d, i32 %d>>' % n, extra=extra, minor=minor)
def f2u(x): return struct.unpack('<I', struct.pack('<f', x))[0]
M32 = 0xffffffff
def s32(x): x &= M32; return x - (1 << 32) if x >> 31 else x
tests = {}
def case(name, text, want=None, disp=(1, 1, 1), uav=0): tests[name] = (text, want, disp, uav)

case('raw', cs(TID + H('u', 1, 0, 0) + '%v = mul i32 %tid, 3\n%w = add i32 %v, 7\n' + ST('u', '%off', '%w') + 'ret void\n'), [i * 3 + 7 for i in range(32)], (2, 1, 1))
def nhanh(i):
    if i % 3 == 0: a = i * 10 if i > 5 else i + 100
    else: a = i
    return a + 1
case('nhanh', cs(TID + H('u', 1, 0, 0) + '''%m = urem i32 %tid, 3
%c = icmp eq i32 %m, 0
br i1 %c, label %a, label %e
a:
%d = icmp ugt i32 %tid, 5
br i1 %d, label %b1, label %b2
b1:
%x1 = mul i32 %tid, 10
br label %j
b2:
%x2 = add i32 %tid, 100
br label %j
j:
%x = phi i32 [ %x1, %b1 ], [ %x2, %b2 ]
br label %e
e:
%y = phi i32 [ %tid, %0 ], [ %x, %j ]
%z = add i32 %y, 1
''' + ST('u', '%off', '%z') + 'ret void\n'), [nhanh(i) for i in range(16)])
def lap(i):
    s = 0; k = 0
    while k < i:
        if k % 4 == 1: k += 1; continue
        s += k * i
        if s > 200: break
        k += 1
    return s * 100 + k
case('lap', cs(TID + H('u', 1, 0, 0) + '''br label %h
h:
%s = phi i32 [ 0, %0 ], [ %s3, %l ]
%k = phi i32 [ 0, %0 ], [ %k2, %l ]
%c = icmp ult i32 %k, %tid
br i1 %c, label %b, label %x
b:
%m = and i32 %k, 3
%q = icmp eq i32 %m, 1
br i1 %q, label %l, label %d
d:
%p = mul i32 %k, %tid
%s2 = add i32 %s, %p
%g = icmp ugt i32 %s2, 200
br i1 %g, label %x, label %l
l:
%s3 = phi i32 [ %s, %b ], [ %s2, %d ]
%k2 = add i32 %k, 1
br label %h
x:
%r = phi i32 [ %s, %h ], [ %s2, %d ]
%r1 = mul i32 %r, 100
%r2 = add i32 %r1, %k
''' + ST('u', '%off', '%r2') + 'ret void\n'), [lap(i) for i in range(16)])
case('cbuffer', cs(TID + H('u', 1, 0, 0) + H('b', 2, 0, 2) + '''%c = call %dx.types.CBufRet.f32 @dx.op.cbufferLoadLegacy.f32(i32 59, %dx.types.Handle %b, i32 %tid)
%x = extractvalue %dx.types.CBufRet.f32 %c, 0
%w = extractvalue %dx.types.CBufRet.f32 %c, 3
%m = fmul fast float %x, %w
%d = fadd float %m, 0x3FE0000000000000
%n = fsub float -0.0, %d
%a = call float @dx.op.unary.f32(i32 6, float %n)
''' + ST('u', '%off', '%a', 'float') + 'ret void\n', (U0, ('cbv', 0, 0, 2, 1, 256, 0))), [f2u((i * 4 * .5) * ((i * 4 + 3) * .5) + .5) for i in range(16)])
case('structured', cs(TID + H('u', 1, 0, 1) + H('t', 0, 0, 0) + '''%r = call %dx.types.ResRet.i32 @dx.op.bufferLoad.i32(i32 68, %dx.types.Handle %t, i32 %tid, i32 4)
%a = extractvalue %dx.types.ResRet.i32 %r, 0
%b = extractvalue %dx.types.ResRet.i32 %r, 1
%c = add i32 %a, %b
call void @dx.op.rawBufferStore.i32(i32 140, %dx.types.Handle %u, i32 %tid, i32 0, i32 %c, i32 %tid, i32 undef, i32 undef, i8 3, i32 4)
ret void
''', (('uav', 0, 0, 1, 1, 12, 8), ('srv', 0, 0, 0, 1, 12, 16))), [v for i in range(16) for v in ((4 * i + 1) * 3 + 1 + (4 * i + 2) * 3 + 1, i)], uav=1)
case('texture', cs(TID + H('u', 1, 0, 0) + H('t', 0, 0, 0) + H('s', 3, 0, 0) + '''%y = lshr i32 %tid, 3
%x = and i32 %tid, 7
%r = call %dx.types.ResRet.f32 @dx.op.textureLoad.f32(i32 66, %dx.types.Handle %t, i32 0, i32 %x, i32 %y, i32 undef, i32 undef, i32 undef, i32 undef)
%a = extractvalue %dx.types.ResRet.f32 %r, 0
%b = extractvalue %dx.types.ResRet.f32 %r, 2
%fx = uitofp i32 %x to float
%fy = uitofp i32 %y to float
%ux = fmul fast float %fx, 0.125
%uy = fmul fast float %fy, 0.125
%q = call %dx.types.ResRet.f32 @dx.op.sampleLevel.f32(i32 62, %dx.types.Handle %t, %dx.types.Handle %s, float %ux, float %uy, float undef, float undef, i32 1, i32 0, i32 undef, float 0.0)
%e = extractvalue %dx.types.ResRet.f32 %q, 1
%g = fadd fast float %a, %b
%h = fadd fast float %g, %e
%d = call %dx.types.Dimensions @dx.op.getDimensions(i32 72, %dx.types.Handle %t, i32 0)
%w = extractvalue %dx.types.Dimensions %d, 0
%fw = uitofp i32 %w to float
%v = fadd fast float %h, %fw
''' + ST('u', '%off', '%v', 'float') + 'ret void\n', (U0, ('srv', 0, 0, 0, 1, 2, 9), ('smp', 0, 0, 0, 1, 0, 0))),
  [f2u((i & 7) + 8 * (i >> 3) + (i & 7) + 8 * (i >> 3) + .5 + .25 + 8 + (lambda x, y: (max(x - .5, 0) if x < 8 else 7) + 8 * max(y - .5, 0))(min((i & 7) + 1, 7.5), i >> 3)) for i in range(16)])
# thư viện có hai điểm vào compute: chỉ điểm vào được gọi tên mới chạy (ENTRY)
LIB_ENT = [('mot', 'mot', 'i32 8, i32 5, i32 4, <<i32 16, i32 1, i32 1>>'), ('hai', 'hai', 'i32 8, i32 5, i32 4, <<i32 8, i32 1, i32 1>>'), ('tia', 'tia', 'i32 8, i32 7')]
LIBM = module('lib', ''.join('define void @%s() {\n%s%%v = mul i32 %%tid, %d\n%sret void\n}\n' % (n, TID + H('u', 1, 0, 0), k, ST('u', '%off', '%v')) for n, k in (('mot', 3), ('hai', 5), ('tia', 7))), (U0,), minor=6)
case('tv_mot', LIBM, [3 * i for i in range(16)]); case('tv_hai', LIBM, [5 * i if i < 8 else 0 for i in range(16)])
# độ lệch lấy mẫu tính lúc chạy (6.7): sampleLevel và sampleGrad tại giữa texel (1 + tid % 4, 1 + tid / 8)
case('lech_dong', cs(TID + H('u', 1, 0, 0) + H('t', 0, 0, 0) + H('s', 3, 0, 0) + '''%xi = and i32 %tid, 3
%yi = lshr i32 %tid, 3
%fx = uitofp i32 %xi to float
%fy = uitofp i32 %yi to float
%cx = fadd fast float %fx, 1.5
%cy = fadd fast float %fy, 1.5
%ux = fmul fast float %cx, 0.125
%uy = fmul fast float %cy, 0.125
%o2 = lshr i32 %tid, 2
%oa = and i32 %o2, 1
%ox = add i32 %oa, -1
%oy = and i32 %tid, 1
%q = call %dx.types.ResRet.f32 @dx.op.sampleLevel.f32(i32 62, %dx.types.Handle %t, %dx.types.Handle %s, float %ux, float %uy, float undef, float undef, i32 %ox, i32 %oy, i32 undef, float 0.0)
%a = extractvalue %dx.types.ResRet.f32 %q, 0
%p = call %dx.types.ResRet.f32 @dx.op.sampleGrad.f32(i32 63, %dx.types.Handle %t, %dx.types.Handle %s, float %ux, float %uy, float undef, float undef, i32 %oy, i32 %oa, i32 undef, float 0.125, float 0.0, float undef, float 0.0, float 0.125, float undef, float undef)
%b = extractvalue %dx.types.ResRet.f32 %p, 0
%bb = fmul fast float %b, 128.0
%v = fadd fast float %a, %bb
''' + ST('u', '%off', '%v', 'float') + 'ret void\n', (U0, ('srv', 0, 0, 0, 1, 2, 9), ('smp', 0, 0, 0, 1, 0, 0))),
  [f2u((lambda x, y, a, b: x + a - 1 + 8 * (y + b) + 128 * (x + b + 8 * (y + a)))(1 + (i & 3), 1 + (i >> 3), i >> 2 & 1, i & 1)) for i in range(16)])
case('typed', cs(TID + H('u', 1, 0, 0) + H('v', 1, 1, 1) + H('t', 0, 0, 0) + '''%r = call %dx.types.ResRet.i32 @dx.op.bufferLoad.i32(i32 68, %dx.types.Handle %t, i32 %tid, i32 undef)
%a = extractvalue %dx.types.ResRet.i32 %r, 0
call void @dx.op.bufferStore.i32(i32 69, %dx.types.Handle %v, i32 %tid, i32 undef, i32 %a, i32 %a, i32 %a, i32 %a, i8 15)
%o = call i32 @dx.op.atomicBinOp.i32(i32 78, %dx.types.Handle %v, i32 0, i32 40, i32 undef, i32 undef, i32 %a)
%k = call i32 @dx.op.atomicCompareExchange.i32(i32 79, %dx.types.Handle %u, i32 %off, i32 undef, i32 undef, i32 0, i32 %a)
''' + 'ret void\n', (U0, ('uav', 1, 0, 1, 1, 10, 5), ('srv', 0, 0, 0, 1, 10, 5))), [i * 3 + 1 if i < 16 else sum(j * 3 + 1 for j in range(16)) if i == 40 else 0 for i in range(41)], uav=1)
case('dem', cs(TID + H('u', 1, 0, 0) + H('v', 1, 1, 1) + '''%k = call i32 @dx.op.bufferUpdateCounter(i32 70, %dx.types.Handle %v, i8 1)
%k4 = shl i32 %k, 2
call void @dx.op.bufferStore.i32(i32 69, %dx.types.Handle %u, i32 %k4, i32 undef, i32 1, i32 undef, i32 undef, i32 undef, i8 1)
ret void
''', (U0, ('uav', 1, 0, 1, 1, 12, 4, 1))), [1] * 16 + [0])
case('groupshared', cs('''%i = call i32 @dx.op.flattenedThreadIdInGroup.i32(i32 96)
%p = getelementptr [16 x i32], [16 x i32] addrspace(3)* @g, i32 0, i32 %i
%v = mul i32 %i, %i
store i32 %v, i32 addrspace(3)* %p, align 4
%old = atomicrmw add i32 addrspace(3)* @sum, i32 %i seq_cst
%mx = atomicrmw umax i32 addrspace(3)* getelementptr ([4 x i32], [4 x i32] addrspace(3)* @k, i32 0, i32 2), i32 %v seq_cst
%cx = cmpxchg i32 addrspace(3)* @once, i32 0, i32 5 seq_cst seq_cst
%cs = extractvalue { i32, i1 } %cx, 1
%cz = zext i1 %cs to i32
%cn = atomicrmw add i32 addrspace(3)* @cnt, i32 %cz seq_cst
call void @dx.op.barrier(i32 80, i32 9)
%j = xor i32 %i, 5
%q = getelementptr [16 x i32], [16 x i32] addrspace(3)* @g, i32 0, i32 %j
%w = load i32, i32 addrspace(3)* %q, align 4
%s = load i32, i32 addrspace(3)* @sum, align 4
%m = load i32, i32 addrspace(3)* getelementptr ([4 x i32], [4 x i32] addrspace(3)* @k, i32 0, i32 2), align 4
%n = load i32, i32 addrspace(3)* @cnt, align 4
%r = add i32 %w, %s
%r2 = add i32 %r, %m
%r3 = add i32 %r2, %n
%off = shl i32 %i, 2
''' + H('u', 1, 0, 0) + ST('u', '%off', '%r3') + 'ret void\n', extra='@g = addrspace(3) global [16 x i32] undef, align 4\n@sum = addrspace(3) global i32 undef, align 4\n@k = addrspace(3) global [4 x i32] undef, align 4\n@once = addrspace(3) global i32 undef, align 4\n@cnt = addrspace(3) global i32 undef, align 4\n'), None)
case('switch', cs(TID + H('u', 1, 0, 0) + '''%m = and i32 %tid, 7
switch i32 %m, label %df [ i32 0, label %a
 i32 1, label %b
 i32 2, label %b
 i32 5, label %c ]
a:
br label %b
b:
%x = phi i32 [ 50, %a ], [ %tid, %0 ], [ %tid, %0 ]
%y = add i32 %x, 1000
br label %e
c:
%z = mul i32 %tid, 7
br label %e
df:
br label %e
e:
%r = phi i32 [ %y, %b ], [ %z, %c ], [ 9, %df ]
''' + ST('u', '%off', '%r') + 'ret void\n'), [(1050 if i & 7 == 0 else i + 1000 if i & 7 in (1, 2) else i * 7 if i & 7 == 5 else 9) for i in range(16)])
case('va_hoac', cs(TID + H('u', 1, 0, 0) + '''%a = icmp ugt i32 %tid, 3
br i1 %a, label %n, label %el
n:
%b = icmp ult i32 %tid, 9
br i1 %b, label %th, label %el
th:
%x = add i32 %tid, 500
br label %e
el:
%y = phi i32 [ 1, %0 ], [ 2, %n ]
br label %e
e:
%r = phi i32 [ %x, %th ], [ %y, %el ]
''' + ST('u', '%off', '%r') + 'ret void\n'), [i + 500 if 3 < i < 9 else 1 if i <= 3 else 2 for i in range(16)])
def long2(i):
    for a in range(8):
        for b in range(8):
            if a * b == i: return a * 100 + b + 10000
            if a + b == i + 3: return a * 100 + b
    return 77
case('lap_long', cs(TID + H('u', 1, 0, 0) + '''br label %h1
h1:
%a = phi i32 [ 0, %0 ], [ %a2, %l1 ]
%c1 = icmp ult i32 %a, 8
br i1 %c1, label %h2, label %none
h2:
%b = phi i32 [ 0, %h1 ], [ %b2, %l2 ]
%c2 = icmp ult i32 %b, 8
br i1 %c2, label %bd, label %l1
bd:
%p = mul i32 %a, %b
%e = icmp eq i32 %p, %tid
br i1 %e, label %ret1, label %bd2
bd2:
%s = add i32 %a, %b
%t3 = add i32 %tid, 3
%f = icmp eq i32 %s, %t3
br i1 %f, label %found, label %l2
l2:
%b2 = add i32 %b, 1
br label %h2
l1:
%a2 = add i32 %a, 1
br label %h1
ret1:
%v1 = add i32 %b, 10000
br label %found
found:
%v = phi i32 [ %v1, %ret1 ], [ %b, %bd2 ]
%w = mul i32 %a, 100
%z = add i32 %w, %v
''' + ST('u', '%off', '%z') + '''ret void
none:
''' + ST('u', '%off', '77') + 'ret void\n'), [long2(i) for i in range(16)])
case('mang', cs(TID + H('u', 1, 0, 0) + '''%ar = alloca [8 x i32], align 4
%i = and i32 %tid, 7
%p = getelementptr inbounds [8 x i32], [8 x i32]* %ar, i32 0, i32 %i
store i32 %tid, i32* %p, align 4
%q = getelementptr inbounds [8 x i32], [8 x i32]* %ar, i32 0, i32 3
store i32 42, i32* %q, align 4
%v = load i32, i32* %p, align 4
%k = and i32 %tid, 3
%t = getelementptr inbounds [4 x float], [4 x float]* @tab, i32 0, i32 %k
%f = load float, float* %t, align 4
%n = fptoui float %f to i32
%r = add i32 %n, %v
''' + ST('u', '%off', '%r') + 'ret void\n', extra='@tab = internal unnamed_addr constant [4 x float] [float 10.0, float 20.0, float 30.0, float 40.0], align 4\n'), [(42 if i & 7 == 3 else i) + (i % 4 + 1) * 10 for i in range(16)])
def HB(i, lo, hi, sp, cls, idx, p0, p1, nu='false'): return '%%%s0 = call %%dx.types.Handle @dx.op.createHandleFromBinding(i32 217, %%dx.types.ResBind { i32 %d, i32 %d, i32 %d, i8 %d }, i32 %s, i1 %s)\n%%%s = call %%dx.types.Handle @dx.op.annotateHandle(i32 216, %%dx.types.Handle %%%s0, %%dx.types.ResourceProperties { i32 %d, i32 %d })\n' % (i, lo, hi, sp, cls, idx, nu, i, i, p0, p1)
case('sm66_mang', cs(TID + HB('u', 0, 0, 0, 1, '0', 4107, 0) + '%k = and i32 %tid, 3\n%ix = add i32 %k, 4\n' + HB('t', 4, 7, 1, 0, '%ix', 11, 0, 'true') + '''%r = call %dx.types.ResRet.i32 @dx.op.rawBufferLoad.i32(i32 139, %dx.types.Handle %t, i32 %off, i32 undef, i8 1, i32 4)
%a = extractvalue %dx.types.ResRet.i32 %r, 0
''' + ST('u', '%off', '%a') + 'ret void\n', (U0, ('srv', 0, 1, 4, 4, 11, 0)), minor=6), [i * 3 + 1 + (i & 3) * 1000 for i in range(16)])
def d64(i): x = i + (3 << 32) + 0x1_0000_0001 * i; return x & (1 << 64) - 1
case('so64', cs(TID + H('u', 1, 0, 0) + '''%a = zext i32 %tid to i64
%b = add i64 %a, 12884901888
%c = mul i64 %a, 4294967297
%d = add i64 %b, %c
%l = trunc i64 %d to i32
%hs = lshr i64 %d, 32
%hh = trunc i64 %hs to i32
%x = uitofp i32 %tid to double
%y = fmul double %x, 0x3FF8000000000000
%s = call %dx.types.splitdouble @dx.op.splitDouble.f64(i32 102, double %y)
%s0 = extractvalue %dx.types.splitdouble %s, 0
%s1 = extractvalue %dx.types.splitdouble %s, 1
%o4 = shl i32 %tid, 4
call void @dx.op.bufferStore.i32(i32 69, %dx.types.Handle %u, i32 %o4, i32 undef, i32 %l, i32 %hh, i32 %s0, i32 %s1, i8 15)
ret void
'''), [v for i in range(16) for v in (d64(i) & M32, d64(i) >> 32, *struct.unpack('<II', struct.pack('<d', i * 1.5)))])
case('goc', cs(TID + H('u', 1, 0, 0) + H('p', 2, 0, 0) + H('a', 2, 1, 0) + H('sa', 0, 0, 0) + H('hp', 0, 1, 0) + '''%c = call %dx.types.CBufRet.f32 @dx.op.cbufferLoadLegacy.f32(i32 59, %dx.types.Handle %p, i32 0)
%c1 = extractvalue %dx.types.CBufRet.f32 %c, 1
%d = call %dx.types.CBufRet.f32 @dx.op.cbufferLoadLegacy.f32(i32 59, %dx.types.Handle %a, i32 %tid)
%d2 = extractvalue %dx.types.CBufRet.f32 %d, 2
%r = call %dx.types.ResRet.i32 @dx.op.rawBufferLoad.i32(i32 139, %dx.types.Handle %sa, i32 %off, i32 undef, i8 1, i32 4)
%r0 = extractvalue %dx.types.ResRet.i32 %r, 0
%q = call %dx.types.ResRet.i32 @dx.op.rawBufferLoad.i32(i32 139, %dx.types.Handle %hp, i32 %off, i32 undef, i8 1, i32 4)
%q0 = extractvalue %dx.types.ResRet.i32 %q, 0
%f = fadd float %c1, %d2
%g = fptoui float %f to i32
%h = add i32 %g, %r0
%k = add i32 %h, %q0
''' + ST('u', '%off', '%k') + 'ret void\n', (U0, ('cbv', 0, 7, 0, 1, 16, 0), ('cbv', 1, 8, 0, 1, 256, 0), ('srv', 0, 8, 0, 1, 11, 0), ('srv', 1, 9, 0, 1, 11, 0))), [int(1.5 + (4 * i + 2) * .5) + i * 3 + 1 + i * 3 + 1 + 2000 for i in range(16)])
def bits(i):
    v = (i * 0x9E3779B9 + 12345) & M32; w = i + 3; o = (i * 3) & 31; ww = min(w & 31, 32 - o); ub = v >> o & ((1 << ww) - 1); sb = ub - (1 << ww) if ww and ub >> (ww - 1) & 1 else ub; mk = ((1 << ww) - 1) << o & M32
    fh = 32 - v.bit_length() if v else M32; sv = s32(v); x = ~v & M32 if sv < 0 else v; fs = 32 - x.bit_length() if x else M32; p = v * 0x12345678; sp = sv * 0x12345678
    ms = 7 + sum(abs((v >> 8 * k & 255) - (0x10203040 >> 8 * k & 255)) for k in range(4) if v >> 8 * k & 255)
    return (ub ^ (sb & M32) * 3 & M32, (0xABCDEF << o & mk | v & ~mk) & M32, fh + fs * 100 & M32, (p >> 32 ^ (sp >> 32 & M32)) & M32, (v + 0xF0000000 >> 32) + bin(v).count('1') * 10, ms, (v // i if i else M32) ^ (v % i if i else M32), int('{:032b}'.format(v)[::-1], 2))
case('bit', cs(TID + H('u', 1, 0, 0) + '''%v0 = mul i32 %tid, -1640531527
%v = add i32 %v0, 12345
%w = add i32 %tid, 3
%o = mul i32 %tid, 3
%ub = call i32 @dx.op.tertiary.i32(i32 52, i32 %w, i32 %o, i32 %v)
%sb = call i32 @dx.op.tertiary.i32(i32 51, i32 %w, i32 %o, i32 %v)
%s3 = mul i32 %sb, 3
%r0 = xor i32 %ub, %s3
%r1 = call i32 @dx.op.quaternary.i32(i32 53, i32 %w, i32 %o, i32 11259375, i32 %v)
%fh = call i32 @dx.op.unaryBits.i32(i32 33, i32 %v)
%fs = call i32 @dx.op.unaryBits.i32(i32 34, i32 %v)
%f1 = mul i32 %fs, 100
%r2 = add i32 %fh, %f1
%um = call %dx.types.twoi32 @dx.op.binaryWithTwoOuts.i32(i32 42, i32 %v, i32 305419896)
%im = call %dx.types.twoi32 @dx.op.binaryWithTwoOuts.i32(i32 41, i32 %v, i32 305419896)
%uh = extractvalue %dx.types.twoi32 %um, 0
%ih = extractvalue %dx.types.twoi32 %im, 0
%r3 = xor i32 %uh, %ih
%ac = call %dx.types.i32c @dx.op.binaryWithCarryOrBorrow.i32(i32 44, i32 %v, i32 -268435456)
%cc = extractvalue %dx.types.i32c %ac, 1
%cz = zext i1 %cc to i32
%cb = call i32 @dx.op.unaryBits.i32(i32 31, i32 %v)
%c1 = mul i32 %cb, 10
%r4 = add i32 %cz, %c1
%r5 = call i32 @dx.op.tertiary.i32(i32 50, i32 %v, i32 270544960, i32 7)
%dv = call %dx.types.twoi32 @dx.op.binaryWithTwoOuts.i32(i32 43, i32 %v, i32 %tid)
%qq = extractvalue %dx.types.twoi32 %dv, 0
%rr = urem i32 %v, %tid
%r6 = xor i32 %qq, %rr
%r7 = call i32 @dx.op.unary.i32(i32 30, i32 %v)
%b0 = shl i32 %tid, 5
%b1 = or i32 %b0, 16
call void @dx.op.bufferStore.i32(i32 69, %dx.types.Handle %u, i32 %b0, i32 undef, i32 %r0, i32 %r1, i32 %r2, i32 %r3, i8 15)
call void @dx.op.bufferStore.i32(i32 69, %dx.types.Handle %u, i32 %b1, i32 undef, i32 %r4, i32 %r5, i32 %r6, i32 %r7, i8 15)
ret void
'''), [x for i in range(16) for x in bits(i)])
case('ham', cs(TID + H('u', 1, 0, 0) + '%a = call i32 @tich(i32 %tid, i32 9)\n%b = call i32 @tich(i32 %a, i32 2)\n' + ST('u', '%off', '%b') + 'ret void\n').replace('\ndeclare', '''
define i32 @tich(i32 %x, i32 %y) {
%c = icmp ugt i32 %x, 7
br i1 %c, label %a, label %b
a:
%m = mul i32 %x, %y
ret i32 %m
b:
%n = add i32 %x, %y
ret i32 %n
}
declare''', 1), [(lambda t: t(t(i, 9), 2))(lambda x, y: x * y if x > 7 else x + y) for i in range(16)])
B64 = [0, 1, 1 << 63, (1 << 64) - 1, 1 << 32, 0x80000000, 0xf0f0000000000000, 0x123456789a, (1 << 64) - 2, 0x7fffffffffffffff, 0xffffffff00000000, 0xfffffffffffffff0, 6 << 40, 1 << 31, 0x8000000000000001, 0xdeadbeefcafebabe]
def b64(x):
    s = x ^ (1 << 64) - 1 if x >> 63 else x; r = int(format(x, '064b')[::-1], 2)
    return [bin(x).count('1'), (x & -x).bit_length() - 1 & 0xffffffff, 64 - x.bit_length() if x else 0xffffffff, 64 - s.bit_length() if s else 0xffffffff, r & 0xffffffff, r >> 32]
case('bit64', cs(TID + H('u', 1, 0, 0) + 'switch i32 %tid, label %d [\n' + ''.join('i32 %d, label %%c%d\n' % (k, k) for k in range(1, 16)) + ']\nd:\nbr label %m\n' + ''.join('c%d:\nbr label %%m\n' % k for k in range(1, 16)) + 'm:\n%x = phi i64 ' + ', '.join('[ %d, %%%s ]' % (v - (1 << 64) if v >> 63 else v, 'c%d' % k if k else 'd') for k, v in enumerate(B64)) + '''
%a = call i32 @dx.op.unaryBits.i64(i32 31, i64 %x)
%b = call i32 @dx.op.unaryBits.i64(i32 32, i64 %x)
%e = call i32 @dx.op.unaryBits.i64(i32 33, i64 %x)
%f = call i32 @dx.op.unaryBits.i64(i32 34, i64 %x)
%g = call i64 @dx.op.unary.i64(i32 30, i64 %x)
%gl = trunc i64 %g to i32
%gs = lshr i64 %g, 32
%gh = trunc i64 %gs to i32
%o0 = mul i32 %tid, 32
''' + ''.join('%%o%d = add i32 %%o0, %d\n' % (k, 4 * k) for k in range(1, 6)) + ''.join(ST('u', '%%o%d' % k, '%' + v) for k, v in enumerate(['a', 'b', 'e', 'f', 'gl', 'gh'])) + 'ret void\n'), [v for x in B64 for v in b64(x) + [0, 0]])
def daoham(quad): # đạo hàm và mức mip trong compute (SM 6.6): nhóm 4 x 4 đi theo ô 2 x 2, nhóm 16 x 1 đi theo hàng bốn luồng
    lx, ly = ('%tid', '%ty') if quad else ('%tid', '%l1')
    d = ''.join('%%d%d = call float @dx.op.unary.f32(i32 %d, float %%%s)\n' % (k, 83 + k, 'w' if k < 2 else 'v') for k in range(4)) # bản thô: hai hàng của ô được phép khác nhau, nên thử bằng hàm bậc nhất
    return cs('%tid = call i32 @dx.op.threadId.i32(i32 93, i32 0)\n%ty = call i32 @dx.op.threadId.i32(i32 93, i32 1)\n%l1 = lshr i32 %tid, 1\n%t4 = shl i32 %ty, 2\n%id = add i32 %t4, %tid\n' + H('u', 1, 0, 0) + H('t', 0, 0, 0) + H('s', 3, 0, 0) + '%xx = and i32 ' + lx + ''', 1
%yy = and i32 ''' + ly + ''', 1
%fx = uitofp i32 %xx to float
%fy = uitofp i32 %yy to float
%cu = fmul float %fx, 0.5
%cv = fmul float %fy, 0.5
%sq = mul i32 %id, %id
%v = uitofp i32 %sq to float
%w = uitofp i32 %id to float
''' + d + '''%lo = call float @dx.op.calculateLOD.f32(i32 81, %dx.types.Handle %t, %dx.types.Handle %s, float %cu, float %cv, float undef, i1 false)
%q = call %dx.types.ResRet.f32 @dx.op.sample.f32(i32 60, %dx.types.Handle %t, %dx.types.Handle %s, float %cu, float %cv, float undef, float undef, i32 0, i32 0, i32 undef, float undef)
%qx = extractvalue %dx.types.ResRet.f32 %q, 0
%o0 = shl i32 %id, 5
''' + ''.join('%%o%d = add i32 %%o0, %d\n' % (k, 4 * k) for k in range(1, 6)) + ''.join(ST('u', '%%o%d' % k, v, 'float') for k, v in enumerate(['%d0', '%d1', '%d2', '%d3', '%lo'])) + 'ret void\n', (U0, ('srv', 0, 0, 0, 1, 2, 9), ('smp', 0, 0, 0, 1, 0, 0)), n=(4, 4, 1) if quad else (16, 1, 1), minor=6)
def daoham_dung(quad):
    f = lambda v: struct.unpack('<I', struct.pack('<f', v))[0]; o = []
    for i in range(16):
        x, y = (i % 4, i // 4) if quad else (i, 0); at = (lambda a, b: ((y & ~1) + b) * 4 + (x & ~1) + a) if quad else (lambda a, b: (x & ~3) + 2 * b + a); a, b = (x & 1, y & 1) if quad else (x & 1, x >> 1 & 1); v = lambda a, b: at(a, b) ** 2
        o += [f(1), f(at(0, 1) - at(0, 0)), f(v(1, b) - v(0, b)), f(v(a, 1) - v(a, 0)), f(2), 0, 0, 0]
    return o
case('daoham_o', daoham(True), daoham_dung(True)); case('daoham_hang', daoham(False), daoham_dung(False))
case('khong_quy_ve', cs(TID + H('u', 1, 0, 0) + '''%c = icmp ugt i32 %tid, 7
br i1 %c, label %a, label %b
a:
%x = phi i32 [ 0, %0 ], [ %y1, %b ]
%x1 = add i32 %x, 3
%d = icmp ugt i32 %x1, 40
br i1 %d, label %e, label %b
b:
%y = phi i32 [ %tid, %0 ], [ %x1, %a ]
%y1 = mul i32 %y, 2
br label %a
e:
''' + ST('u', '%off', '%x1') + 'ret void\n'), None)
def kqv(i):
    x = 0; y = i; at = 'a' if i > 7 else 'b'
    while True:
        if at == 'a':
            x1 = x + 3
            if x1 > 40: return x1
            y = x1
        x = y * 2; at = 'a'
tests['khong_quy_ve'] = (tests['khong_quy_ve'][0], [kqv(i) for i in range(16)], (1, 1, 1), 0)
tests['groupshared'] = (tests['groupshared'][0], [(i ^ 5) ** 2 + 120 + 225 + 1 for i in range(16)], (1, 1, 1), 0)
case('wave', cs(TID + H('u', 1, 0, 0) + '''%s = call i32 @dx.op.waveActiveOp.i32(i32 119, i32 1, i8 0, i8 1)
%p = call i32 @dx.op.wavePrefixOp.i32(i32 121, i32 1, i8 0, i8 1)
%l = call i32 @dx.op.waveGetLaneIndex(i32 111)
%n = call i32 @dx.op.waveGetLaneCount(i32 112)
%c1 = icmp eq i32 %p, %l
%c2 = icmp eq i32 %s, %n
%b = and i1 %c1, %c2
%f = call i32 @dx.op.waveReadLaneFirst.i32(i32 118, i32 %l)
%c3 = icmp eq i32 %f, 0
%b2 = and i1 %b, %c3
%z = zext i1 %b2 to i32
''' + ST('u', '%off', '%z') + 'ret void\n'), [1] * 16)
case('toan', cs(TID + H('u', 1, 0, 0) + '''%x = uitofp i32 %tid to float
%h = fmul float %x, 0.5
%s = call float @dx.op.unary.f32(i32 24, float %x)
%f = call float @dx.op.unary.f32(i32 22, float %h)
%r = call float @dx.op.unary.f32(i32 26, float %h)
%m = call float @dx.op.tertiary.f32(i32 46, float %s, float %s, float %f)
%d = call float @dx.op.dot2.f32(i32 54, float %h, float %r, float 2.0, float 4.0)
%q = call float @dx.op.binary.f32(i32 36, float %d, float 20.0)
%a = fadd fast float %m, %q
%i = fptosi float %a to i32
%sat = call float @dx.op.unary.f32(i32 7, float %h)
%i2 = fptoui float %sat to i32
%c = fcmp fast oge float %h, 2.5
%e = select i1 %c, i32 1000, i32 %i2
%k = add nsw i32 %i, %e
%hf = call i32 @dx.op.legacyF32ToF16(i32 130, float %h)
%hb = call float @dx.op.legacyF16ToF32(i32 131, i32 %hf)
%nn = fsub float %hb, %h
%ni = fptosi float %nn to i32
%k2 = add i32 %k, %ni
''' + ST('u', '%off', '%k2') + 'ret void\n'), None)
def toan(i): h = i * .5; a = i + (h % 1) + min(h * 2 + round(h) * 4, 20); return int(a + 1e-6) + (1000 if h >= 2.5 else int(min(h, 1)))
tests['toan'] = (tests['toan'][0], [toan(i) for i in range(16)], (1, 1, 1), 0)

case('heap66', cs(TID + '''%i1 = and i32 %tid, 3
%h0 = call %dx.types.Handle @dx.op.createHandleFromHeap(i32 218, i32 %i1, i1 false, i1 true)
%h = call %dx.types.Handle @dx.op.annotateHandle(i32 216, %dx.types.Handle %h0, %dx.types.ResourceProperties { i32 11, i32 0 })
%r = call %dx.types.ResRet.i32 @dx.op.rawBufferLoad.i32(i32 139, %dx.types.Handle %h, i32 %off, i32 undef, i8 1, i32 4)
%a = extractvalue %dx.types.ResRet.i32 %r, 0
''' + H('u', 1, 0, 0) + ST('u', '%off', '%a') + 'ret void\n', minor=6), None)
case('so16', cs(TID + H('u', 1, 0, 0) + H('t', 0, 0, 0) + '''%o2 = shl i32 %tid, 1
%r = call %dx.types.ResRet.f16 @dx.op.rawBufferLoad.f16(i32 139, %dx.types.Handle %t, i32 %o2, i32 undef, i8 1, i32 2)
%a = extractvalue %dx.types.ResRet.f16 %r, 0
%n = call i16 @dx.op.bitcastF16toI16(i32 125, half %a)
%s = trunc i32 %tid to i16
%m = mul i16 %s, 30000
%x = add i16 %n, %m
%h = uitofp i32 %tid to half
%g = fmul half %h, 1.5
%gi = call i16 @dx.op.bitcastF16toI16(i32 125, half %g)
%o4 = add i32 %o2, 64
call void @dx.op.rawBufferStore.i16(i32 140, %dx.types.Handle %u, i32 %o2, i32 undef, i16 %x, i16 undef, i16 undef, i16 undef, i8 1, i32 2)
call void @dx.op.rawBufferStore.i16(i32 140, %dx.types.Handle %u, i32 %o4, i32 undef, i16 %gi, i16 undef, i16 undef, i16 undef, i8 1, i32 2)
''' + 'ret void\n', (U0, ('srv', 0, 0, 0, 1, 11, 0)), minor=2, extra='%dx.types.ResRet.f16 = type { half, half, half, half, i32 }').replace('i32 0, i64 0', 'i32 0, i64 8388608'), None)
def so16(): h = [struct.unpack('<HH', struct.pack('<I', k * 3 + 1))[j] for k in range(8) for j in (0, 1)]; a = [(h[i] + i * 30000) & 65535 for i in range(16)]; b = [struct.unpack('<H', struct.pack('<e', i * 1.5))[0] for i in range(16)]; f = lambda v: [v[2 * k] | v[2 * k + 1] << 16 for k in range(8)]; return f(a) + [0] * 8 + f(b)
tests['so16'] = (tests['so16'][0], so16(), (1, 1, 1), 0)
tests['heap66'] = (tests['heap66'][0], [i * 3 + 1 + (i & 3) * 1000 for i in range(16)], (1, 1, 1), 0)
# ---- tầng đồ hoạ: chỉ kiểm bằng spirv-val ----
def SO(id_, row, col, v, t='float'): return 'call void @dx.op.storeOutput.%s(i32 5, i32 %d, i32 %s, i8 %d, %s %s)\n' % ('f32' if t == 'float' else t, id_, row, col, t, v)
def LI(n, id_, row, col, vx='undef', t='float'): return '%%%s = call %s @dx.op.loadInput.%s(i32 4, i32 %d, i32 %s, i8 %d, i32 %s)\n' % (n, t, 'f32' if t == 'float' else t, id_, row, col, vx)
def fn(b): return 'define void @main() {\n' + b + 'ret void\n}\n'
POS = ('SV_Position', 9, 3, [0], 4, 4, 0, 0)
if TOOL == 'interpolation':
    for mode in range(1, 8):
        uv = ('TEXCOORD', 9, 0, [0], mode, 1, 1, 2)
        pos = ''.join(SO(0, 0, k, '1.0' if k == 3 else '0.0') for k in range(4))
        vs_ir = module('vs', fn(pos + SO(1, 0, 0, '0.5')), (), ('null', [POS, uv], 'null'))
        ps_ir = module('ps', fn(LI('u', 0, 0, 0) + SO(0, 0, 0, '%u')), (),
                       ([uv], [('SV_Target', 9, 16, [0], 0, 1, 0, 0)], 'null'))
        for stage, ir in enumerate((vs_ir, ps_ir)):
            with open(os.path.join(TMP, 'uv-%d-%d.dxil' % (mode, stage)), 'wb') as f:
                f.write(dxil_ghep.assemble(ir))
    sys.exit(0)

vs = fn(H('b', 2, 0, 0) + ''.join(LI('p%d' % k, 0, 0, k) for k in range(3)) + LI('vid', 2, 0, 0, t='i32') + LI('iid', 3, 0, 0, t='i32') + LI('uv', 1, 0, 1) + '''%s = add i32 %vid, %iid
%f = uitofp i32 %s to float
%c = call %dx.types.CBufRet.f32 @dx.op.cbufferLoadLegacy.f32(i32 59, %dx.types.Handle %b, i32 1)
%c0 = extractvalue %dx.types.CBufRet.f32 %c, 0
%x = fadd fast float %p0, %c0
''' + SO(0, 0, 0, '%x') + SO(0, 0, 1, '%p1') + SO(0, 0, 2, '%p2') + SO(0, 0, 3, '1.0') + SO(1, 0, 0, '%f') + SO(1, 1, 1, '%uv') + SO(2, 0, 0, '%c0') + SO(2, 1, 0, '%c0') + SO(3, 0, 0, '%s', 'i32'))
case('vs', module('vs', vs, (('cbv', 0, 0, 0, 1, 32, 0),), ([('POSITION', 9, 0, [0], 0, 3, 0, 0), ('TEXCOORD', 9, 0, [0], 0, 2, 1, 0), ('SV_VertexID', 5, 1, [0], 0, 1, 2, 0), ('SV_InstanceID', 5, 2, [0], 0, 1, 3, 0)], [POS, ('TEXCOORD', 9, 0, [0, 1], 2, 2, 1, 0), ('SV_ClipDistance', 9, 6, [0, 1], 2, 1, 3, 0), ('MAU', 5, 0, [0], 1, 1, 1, 2)], 'null'), 'i32 0, i64 0'))
ps = fn(H('t', 0, 0, 0) + H('t2', 0, 1, 1) + H('s', 3, 0, 0) + H('sc', 3, 1, 1) + LI('u', 1, 0, 0) + LI('v', 1, 0, 1) + LI('w', 0, 0, 3) + LI('ff', 2, 0, 0, t='i32') + LI('m', 3, 0, 0, t='i32') + '''%r = call %dx.types.ResRet.f32 @dx.op.sample.f32(i32 60, %dx.types.Handle %t, %dx.types.Handle %s, float %u, float %v, float undef, float undef, i32 0, i32 0, i32 undef, float undef)
%r0 = extractvalue %dx.types.ResRet.f32 %r, 0
%r3 = extractvalue %dx.types.ResRet.f32 %r, 3
%b = call %dx.types.ResRet.f32 @dx.op.sampleBias.f32(i32 61, %dx.types.Handle %t, %dx.types.Handle %s, float %u, float %v, float undef, float undef, i32 1, i32 -2, i32 undef, float 0.5, float undef)
%b0 = extractvalue %dx.types.ResRet.f32 %b, 0
%dx = call float @dx.op.unary.f32(i32 83, float %u)
%dy = call float @dx.op.unary.f32(i32 86, float %v)
%g = call %dx.types.ResRet.f32 @dx.op.sampleGrad.f32(i32 63, %dx.types.Handle %t, %dx.types.Handle %s, float %u, float %v, float undef, float undef, i32 undef, i32 undef, i32 undef, float %dx, float %dy, float undef, float %dx, float %dy, float undef, float undef)
%g1 = extractvalue %dx.types.ResRet.f32 %g, 1
%q = call %dx.types.ResRet.f32 @dx.op.sampleCmpLevelZero.f32(i32 65, %dx.types.Handle %t2, %dx.types.Handle %sc, float %u, float %v, float 1.0, float undef, i32 0, i32 0, i32 undef, float %w)
%q0 = extractvalue %dx.types.ResRet.f32 %q, 0
%h = call %dx.types.ResRet.f32 @dx.op.textureGather.f32(i32 73, %dx.types.Handle %t, %dx.types.Handle %s, float %u, float %v, float undef, float undef, i32 0, i32 0, i32 1)
%h2 = extractvalue %dx.types.ResRet.f32 %h, 2
%lod = call float @dx.op.calculateLOD.f32(i32 81, %dx.types.Handle %t, %dx.types.Handle %s, float %u, float %v, float undef, i1 true)
%k = fcmp fast olt float %r3, 0.5
call void @dx.op.discard(i32 82, i1 %k)
%smp = call i32 @dx.op.sampleIndex.i32(i32 90)
%cov = call i32 @dx.op.coverage.i32(i32 91)
%s1 = fadd fast float %r0, %b0
%s2 = fadd fast float %s1, %g1
%s3 = fadd fast float %s2, %q0
%s4 = fadd fast float %s3, %h2
%s5 = fadd fast float %s4, %lod
%ce = call float @dx.op.evalCentroid.f32(i32 89, i32 1, i32 0, i8 0)
%s6 = fadd fast float %s5, %ce
%fc = icmp ne i32 %ff, 0
%s7 = select i1 %fc, float %s6, float %w
''' + SO(0, 0, 0, '%s7') + SO(0, 0, 1, '%s7') + SO(0, 0, 2, '%s7') + SO(0, 0, 3, '1.0') + SO(1, 0, 0, '%cov', 'i32') + SO(2, 0, 0, '%w'))
case('ps', module('ps', ps, (('srv', 0, 0, 0, 1, 2, 9), ('srv', 1, 0, 1, 1, 7, 9), ('smp', 0, 0, 0, 1, 0, 0), ('smp', 1, 0, 1, 1, 1, 0)), ([POS, ('TEXCOORD', 9, 0, [0], 2, 2, 1, 0), ('SV_IsFrontFace', 5, 13, [0], 1, 1, 2, 0), ('MAU', 5, 0, [0], 1, 1, 1, 2)], [('SV_Target', 9, 16, [0], 0, 4, 0, 0), ('SV_Coverage', 5, 14, [0], 0, 1, -1, 0), ('SV_Depth', 9, 17, [0], 0, 1, -1, 0)], 'null'), 'i32 0, i64 0'))
plech = fn(H('t', 0, 0, 0) + H('s', 3, 0, 0) + LI('u', 1, 0, 0) + LI('v', 1, 0, 1) + LI('m', 2, 0, 0, 'undef', 'i32') + ''.join('%%r%d = call %%dx.types.ResRet.f32 @dx.op.%s.f32(i32 %d, %%dx.types.Handle %%t, %%dx.types.Handle %%s, float %%u, float %%v, float undef, float undef, i32 %%m, i32 %%m, i32 undef, %s)\n%%x%d = extractvalue %%dx.types.ResRet.f32 %%r%d, 0\n' % (k, n, o, a, k, k) for k, (n, o, a) in enumerate((('sample', 60, 'float undef'), ('sampleBias', 61, 'float 1.0, float undef')))) + '%y = fadd fast float %x0, %x1\n' + ''.join(SO(0, 0, k, '%y') for k in range(4)))
PL = module('ps', plech, (('srv', 0, 0, 0, 1, 2, 9), ('smp', 0, 0, 0, 1, 0, 0)), ([POS, ('TEXCOORD', 9, 0, [0], 2, 2, 1, 0), ('MAU', 5, 0, [0], 1, 1, 2, 0)], [('SV_Target', 9, 16, [0], 0, 4, 0, 0)], 'null'), 'i32 0, i64 0')
case('ps_lech_dong', PL); case('hinh_ps', PL) # hinh_: hàng 2 đầu vào là giá trị theo từng hình của mesh shader (ShOpts.spec[4] = 4)
gs = fn('br label %h\nh:\n%i = phi i32 [ 0, %0 ], [ %i2, %h ]\n' + ''.join(LI('p%d' % k, 0, 0, k, '%i') for k in range(4)) + LI('t', 1, 0, 0, '%i') + '%pid = call i32 @dx.op.primitiveID.i32(i32 108)\n' + ''.join(SO(0, 0, k, '%%p%d' % k) for k in range(4)) + SO(1, 0, 0, '%t') + SO(2, 0, 0, '%pid', 'i32') + 'call void @dx.op.emitStream(i32 97, i8 0)\n%i2 = add i32 %i, 1\n%c = icmp ult i32 %i2, 3\nbr i1 %c, label %h, label %e\ne:\ncall void @dx.op.cutStream(i32 98, i8 0)\n')
case('gs', module('gs', gs, (), ([POS, ('TEXCOORD', 9, 0, [0], 2, 1, 1, 0)], [POS, ('TEXCOORD', 9, 0, [0], 2, 1, 1, 0), ('SV_RenderTargetArrayIndex', 5, 4, [0], 1, 1, 2, 0)], 'null'), 'i32 0, i64 0, i32 1, <<i32 3, i32 3, i32 1, i32 5, i32 1>>'))
hs = fn('%i = call i32 @dx.op.outputControlPointID.i32(i32 107)\n' + ''.join(LI('p%d' % k, 0, 0, k, '%i') for k in range(4)) + ''.join(SO(0, 0, k, '%%p%d' % k) for k in range(4))) + '''define void @hang() {
%x = call float @dx.op.loadOutputControlPoint.f32(i32 103, i32 0, i32 0, i8 0, i32 1)
%y = call float @dx.op.binary.f32(i32 35, float %x, float 1.0)
br label %l
l:
%i = phi i32 [ 0, %0 ], [ %j, %l ]
call void @dx.op.storePatchConstant.f32(i32 106, i32 0, i32 %i, i8 0, float %y)
%j = add i32 %i, 1
%c = icmp eq i32 %j, 3
br i1 %c, label %e, label %l
e:
call void @dx.op.storePatchConstant.f32(i32 106, i32 1, i32 0, i8 0, float %y)
call void @dx.op.storePatchConstant.f32(i32 106, i32 2, i32 0, i8 1, float %y)
ret void
}
'''
PC = [('SV_TessFactor', 9, 25, [0, 1, 2], 0, 1, 0, 3), ('SV_InsideTessFactor', 9, 26, [0], 0, 1, 3, 0), ('MAU', 9, 0, [0], 0, 3, 4, 0)]
case('hs', module('hs', hs, (), ([POS], [POS], PC), 'i32 0, i64 0, i32 3, <<void ()* @hang, i32 3, i32 3, i32 2, i32 3, i32 3, float 64.0>>'))
ds = fn(''.join('%%d%d = call float @dx.op.domainLocation.f32(i32 105, i8 %d)\n' % (k, k) for k in range(3)) + ''.join(LI('p%d' % k, 0, 0, k, '1') for k in range(4)) + '''%m = call float @dx.op.loadPatchConstant.f32(i32 104, i32 2, i32 0, i8 1)
%t = call float @dx.op.loadPatchConstant.f32(i32 104, i32 0, i32 2, i8 0)
%x = call float @dx.op.dot3.f32(i32 55, float %d0, float %d1, float %d2, float %p0, float %m, float %t)
''' + SO(0, 0, 0, '%x') + SO(0, 0, 1, '%p1') + SO(0, 0, 2, '%p2') + SO(0, 0, 3, '%p3'))
case('ds', module('ds', ds, (), ([POS], [POS], PC), 'i32 0, i64 0, i32 2, <<i32 2, i32 3>>'))

# ---- luồng điều khiển ngẫu nhiên: mỗi khối tính một số từ phi và từ giá trị của khối trội, đếm bước để chắc chắn dừng ----
def random_cfg(seed, irreducible):
    R = random.Random(seed); n = R.randint(3, 14); succ = {}
    for b in range(n):
        k = R.random(); pick = lambda: R.randrange(max(1, b - 4), n) if irreducible or R.random() < .45 else R.randrange(min(b + 1, n - 1), n)
        succ[b] = [] if b == n - 1 or k < .07 and b else [pick()] if k < .3 else [pick() for _ in range(R.randint(3, 4))] if k < .42 else [pick(), pick()]
    seen = []; st = [0]
    while st:
        x = st.pop()
        if x not in seen: seen.append(x); st += succ[x]
    if not irreducible: # chỉ giữ cạnh lùi về khối trội
        pass
    pred = {b: sorted({p for p in seen if b in succ[p]}) for b in seen}; dom = {b: set(seen) for b in seen}; dom[0] = {0}; ch = True
    while ch:
        ch = False
        for b in seen[1:]:
            d = set.intersection(*[dom[p] for p in pred[b]]) | {b}
            if d != dom[b]: dom[b] = d; ch = True
    src = {b: R.choice(sorted(dom[b] - {b}) or [0]) for b in seen}; K = {b: R.randrange(1, 99) for b in seen}; phiv = {(b, p): R.choice([p, p, src[p] if p else p]) for b in seen for p in pred[b]}
    t = ''
    for b in sorted(seen):
        t += 'b%d:\n' % b if b else ''; nm = lambda x: '%%b%d' % x if x else '%0'
        if b: t += '%%p%d = phi i32 %s\n' % (b, ', '.join('[ %%v%d, %s ]' % (phiv[b, p], nm(p)) for p in pred[b]))
        else: t += TID + H('u', 1, 0, 0) + '%cnt = alloca i32, align 4\nstore i32 0, i32* %cnt, align 4\n%p0 = add i32 %tid, 5\n'
        a = '%%v%d' % src[b] if b else '%tid'
        t += '%%m%d = mul i32 %%p%d, %d\n%%x%d = xor i32 %%m%d, %s\n%%v%d = add i32 %%x%d, %d\n' % (b, b, 2 * K[b] + 1, b, b, a, b, b, K[b])
        t += '%%n%d = load i32, i32* %%cnt, align 4\n%%o%d = add i32 %%n%d, 1\nstore i32 %%o%d, i32* %%cnt, align 4\n' % (b, b, b, b)
        if not succ[b]: t += ST('u', '%off', '%%v%d' % b) + 'ret void\n'; continue
        t += '%%q%d = icmp ugt i32 %%o%d, 60\nbr i1 %%q%d, label %%thoat%d, label %%t%d\nthoat%d:\n' % (b, b, b, b, b, b) + ST('u', '%off', '%%o%d' % b) + 'ret void\nt%d:\n' % b
        s = succ[b]
        if len(s) == 1: t += 'br label %%b%d\n' % s[0]
        elif len(s) == 2: t += '%%c%d = icmp slt i32 %%v%d, %d\nbr i1 %%c%d, label %%b%d, label %%b%d\n' % (b, b, R.randrange(-10 ** 9, 10 ** 9), b, s[0], s[1])
        else: t += '%%c%d = and i32 %%v%d, 3\nswitch i32 %%c%d, label %%b%d [ %s ]\n' % (b, b, b, s[0], ' '.join('i32 %d, label %%b%d' % (k, x) for k, x in enumerate(s) if k))
    # phi: khối cha đích thực là t<p>
    t = re.sub(r'(%p\d+ = phi[^\n]*)', lambda m: re.sub(r', %(b?)(\d+) \]', r', %t\2 ]', m.group(1)), t); lim = re.findall(r'icmp slt i32 %v(\d+), (-?\d+)', t); lim = {int(a): int(b) for a, b in lim}
    for b in seen: # một dòng [ v, t ] cho mỗi cạnh thật (switch hay br có thể trùng đích)
        for p in pred[b]:
            c = succ[p].count(b)
            if c > 1: t = t.replace(m0 := '[ %%v%d, %%t%d ]' % (phiv[b, p], p), ', '.join([m0] * c), 1) if False else dup_edge(t, b, '[ %%v%d, %%t%d ]' % (phiv[b, p], p), c)
    def sim(i):
        v = {}; prev = None; b = 0; o = 0
        while True:
            ph = v[phiv[b, prev]] if b else i + 5; a = v[src[b]] if b else i; v[b] = ((ph * (2 * K[b] + 1) & M32 ^ a) + K[b]) & M32; o += 1
            if not succ[b]: return v[b]
            if o > 60: return o
            s = succ[b]; prev = b; b = s[0] if len(s) == 1 else s[0 if s32(v[b]) < lim[b] else 1] if len(s) == 2 else s[k] if 0 < (k := v[b] & 3) < len(s) else s[0]
    return cs(t), [sim(i) for i in range(16)]
def dup_edge(t, b, e, c):
    m = re.search(r'%%p%d = phi[^\n]*' % b, t); return t.replace(m.group(0), m.group(0).replace(e, ', '.join([e] * c)), 1)

def once(name, text, want, disp, uav, env=ENV, keep=True):
    if name.startswith('tv_'): env = dict(env, ENTRY=name[3:])
    if name.startswith('hinh_'): env = dict(env, HINH='4')
    if name.startswith('daoham_'): env = dict(env, DAOHAM='1')
    base = os.path.join(TMP, name); open(base + '.ll', 'w').write(text); d = dxil_ghep.assemble(text); open(base + '.dxil', 'wb').write(d); open(base + '.bc', 'wb').write(d[68:])
    if 'TOOL_ARM' in os.environ: subprocess.run(os.environ['TOOL_ARM'].split() + ['loat', base + '.dxil'], capture_output=True, env=env); env = dict(env, SPV=base + '.dxil.spv')
    r = subprocess.run(['timeout', '20', TOOL, base + '.dxil', base + '.spv'] + (['chay'] + [str(x) for x in disp] if want else []), capture_output=True, text=True, env=env)
    if r.returncode == 1: return r.stdout.strip()
    v = subprocess.run(['spirv-val', '--target-env', 'vulkan1.3', base + '.spv'], capture_output=True, text=True)
    if v.returncode: return 'spirv-val: ' + (v.stdout + v.stderr).strip()[:300]
    if r.returncode: return 'ma %d %s' % (r.returncode, (r.stdout + r.stderr)[-1500:])
    if want:
        m = re.search(r'^UAV %d:(.*)$' % uav, r.stdout, re.M); got = [int(x, 16) for x in m.group(1).split()][:len(want)]; want = [x & M32 for x in want]
        if got != want: k = next(k for k in range(len(want)) if got[k] != want[k]); return 'sai o %d: duoc %x, can %x' % (k, got[k], want[k])
    return ''
if __name__ == '__main__':
    bad = 0; n = 0; DISP = dict(ENV, VIGIL_DXIL_DISPATCH='1')
    if len(sys.argv) > 3 and sys.argv[3] == 'hong': # sửa 1 tới 3 toán hạng bất kỳ của bản ghi: bitcode vẫn đọc được nhưng nội dung sai
        R = random.Random(int(sys.argv[4])); fs = []; os.makedirs(TMP + '/hong', exist_ok=True)
        for k in range(int(sys.argv[5])):
            text = R.choice(list(tests.values()))[0]; cnt = [0]
            def dem(c, o): cnt[0] += 1; return c, o
            dxil_ghep.HONG = dem; dxil_ghep.assemble(text); at = {R.randrange(cnt[0]) for _ in range(R.randint(1, 3))}; cnt[0] = 0
            def pha(c, o):
                cnt[0] += 1
                if cnt[0] - 1 in at:
                    q = R.random()
                    if q < .1: c = R.randrange(1, 48)
                    elif q < .2 and o: o.pop(R.randrange(len(o)))
                    elif o: o[R.randrange(len(o))] = R.choice([0, 1, 2, 3, R.randrange(16), R.randrange(64), R.randrange(300), 1 << R.randrange(40), (1 << 32) - R.randrange(1, 9)])
                return c, o
            dxil_ghep.HONG = pha; d = dxil_ghep.assemble(text); fs.append('%s/hong/%d.dxil' % (TMP, k)); open(fs[-1], 'wb').write(d)
        dxil_ghep.HONG = None; r = subprocess.run(['timeout', '100', TOOL, 'loat'] + fs, capture_output=True, text=True, errors='replace'); print(r.stdout.strip().split('\n')[-1], 'ma', r.returncode); bad = r.returncode != 0; n = len(fs)
        if bad: print(r.stderr[-3000:])
    elif len(sys.argv) > 3 and sys.argv[3] == 'llvm': # bộ ghi có đúng không: llvm-dis đọc lại
        dxil_ghep.LAYOUT = 'e'
        for k, t in tests.items(): b = dxil_ghep.Module(t[0]).bitcode(); r = subprocess.run([os.environ.get('LLVM_DIS', 'llvm-dis-18'), '-', '-o', '-'], input=b, capture_output=True); n += 1; e = r.returncode; bad += bool(e); print('SAI' if e else 'dat', k, r.stderr.decode(errors='replace')[:300])
    elif len(sys.argv) > 3 and sys.argv[3] == 'cfg':
        for seed in range(int(sys.argv[4]), int(sys.argv[5])):
            text, want = random_cfg(seed, seed % 4 == 3)
            for e, q in ((ENV, ''), (DISP, 'd')):
                x = once('cfg%s' % q, text, want, (1, 1, 1), 0, e); n += 1
                if x: bad += 1; print('SAI cfg %d%s: %s' % (seed, q, x)); os.replace(TMP + '/cfg%s.ll' % q, TMP + '/hong%d%s.ll' % (seed, q))
    else:
        for k, (text, want, disp, uav) in tests.items():
            if len(sys.argv) > 3 and k != sys.argv[3]: continue
            for e, q in ((ENV, ''), (DISP, ' (vong switch)')):
                x = once(k, text, want, disp, uav, e); n += 1; bad += bool(x); print('%-5s %s%s %s' % ('SAI' if x else 'dat', k, q, x))
    print('%d phep, %d sai' % (n, bad)); sys.exit(bad > 0)
