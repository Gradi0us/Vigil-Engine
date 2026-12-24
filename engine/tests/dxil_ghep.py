#!/usr/bin/env python3
# Bộ GHI DXIL tối thiểu cho phép thử: đọc chữ LLVM IR kiểu 3.7 (đúng dạng dxc in ra) rồi ghi bitcode 3.7 trong hộp DXBC.
# Viết độc lập với bộ đọc d3d_dxil.c, và so được với llvm-dis: dxil_ghep.py vao.ll ra.dxil [ra.bc]
import re, struct, sys

class Bits:
    def __init__(s): s.v = 0; s.n = 0; s.out = bytearray()
    def put(s, x, w):
        s.v |= (x & ((1 << w) - 1)) << s.n; s.n += w
        while s.n >= 8: s.out.append(s.v & 255); s.v >>= 8; s.n -= 8
    def vbr(s, x, w):
        t = 1 << (w - 1)
        while x >= t: s.put((x & (t - 1)) | t, w); x >>= w - 1
        s.put(x, w)
    def align(s):
        if s.n: s.put(0, 8 - s.n)
        while len(s.out) & 3: s.out.append(0)

LAYOUT = 'e-m:e-p:32:32-i1:32-i8:32-i16:32-i32:32-i64:64-f16:32-f32:32-f64:64-n8:16:32:64' # llvm-dis bản mới không nhận i8:32, nên khi so với nó thì đổi chỗ này
HONG = None # hàm sửa bản ghi (mã, toán hạng) để thử độ bền; None: ghi đúng
CHAR6 = 'abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._'
class Writer: # khối, bản ghi, abbrev
    def __init__(s): s.b = Bits(); s.stack = []; s.w = 2; s.ab = []; s.info = {}
    def enter(s, bid, w):
        s.b.put(1, s.w); s.b.vbr(bid, 8); s.b.vbr(w, 4); s.b.align(); s.stack.append((s.w, s.ab, len(s.b.out))); s.b.put(0, 32); s.w = w; s.ab = list(s.info.get(bid, []))
    def end(s):
        s.b.put(0, s.w); s.b.align(); w, ab, at = s.stack.pop(); s.b.out[at:at + 4] = struct.pack('<I', (len(s.b.out) - at - 4) // 4); s.w = w; s.ab = ab
    def abbrev(s, ops, bid=None): # ops: số là hằng, ('f', n), ('v', n), 'a' (mảng), 'c' (char6)
        s.b.put(2, s.w); s.b.vbr(len(ops), 5)
        for o in ops:
            if isinstance(o, int): s.b.put(1, 1); s.b.vbr(o, 8)
            else:
                s.b.put(0, 1); k = {'f': 1, 'v': 2, 'a': 3, 'c': 4}[o[0]]; s.b.put(k, 3)
                if k <= 2: s.b.vbr(o[1], 5)
        (s.ab if bid is None else s.info.setdefault(bid, [])).append(ops)
    def rec(s, code, ops=()):
        if HONG: code, ops = HONG(code, list(ops))
        ops = [x & ((1 << 64) - 1) for x in ops]
        for k, a in enumerate(s.ab):
            if s.fits(a, [code] + ops): s.b.put(4 + k, s.w); s.emit(a, [code] + ops); return
        s.b.put(3, s.w); s.b.vbr(code, 6); s.b.vbr(len(ops), 6)
        for x in ops: s.b.vbr(x, 6)
    @staticmethod
    def ok(o, x): return x == o if isinstance(o, int) else x < 1 << o[1] if o[0] == 'f' else True if o[0] == 'v' else x < 128 and chr(x) in CHAR6
    def fits(s, a, v):
        if ('a',) in a: n = len(a) - 2; return len(v) >= n and all(s.ok(o, x) for o, x in zip(a[:n], v)) and all(s.ok(a[-1], x) for x in v[n:])
        return len(a) == len(v) and all(s.ok(o, x) for o, x in zip(a, v))
    def one(s, o, x):
        if isinstance(o, int): return
        if o[0] == 'f': s.b.put(x, o[1])
        elif o[0] == 'v': s.b.vbr(x, o[1])
        else: s.b.put(CHAR6.index(chr(x)), 6)
    def emit(s, a, v):
        n = len(a) - 2 if ('a',) in a else len(a)
        for o, x in zip(a[:n], v): s.one(o, x)
        if n != len(a):
            s.b.vbr(len(v) - n, 6)
            for x in v[n:]: s.one(a[-1], x)

TOK = re.compile(r'\s*(?:;[^\n]*\n?)?(?:(!?"(?:[^"\\]|\\.)*")|([@%][\w.$-]+|[@%]"[^"]*")|(![\w.]*)|(-?0x[0-9A-Fa-f]+|-?\d+\.\d+(?:e[+-]?\d+)?|-?\d+)|([A-Za-z_][\w.]*)|(\.\.\.|[^\s\w]))')
def tokens(t):
    out = []; p = 0; t = re.sub(r';[^\n]*', '', t)
    while p < len(t):
        m = TOK.match(t, p)
        if not m: break
        out.append(m.group(0).strip()); p = m.end()
    return out

BIN = {'add': 0, 'fadd': 0, 'sub': 1, 'fsub': 1, 'mul': 2, 'fmul': 2, 'udiv': 3, 'sdiv': 4, 'fdiv': 4, 'urem': 5, 'srem': 6, 'frem': 6, 'shl': 7, 'lshr': 8, 'ashr': 9, 'and': 10, 'or': 11, 'xor': 12}
CAST = {'trunc': 0, 'zext': 1, 'sext': 2, 'fptoui': 3, 'fptosi': 4, 'uitofp': 5, 'sitofp': 6, 'fptrunc': 7, 'fpext': 8, 'bitcast': 11}
FCMP = 'false oeq ogt oge olt ole one ord uno ueq ugt uge ult ule une true'.split(); ICMP = 'eq ne ugt uge ult ule sgt sge slt sle'.split()
RMW = 'xchg add sub and nand or xor max min umax umin'.split()

class Module:
    def __init__(s, text):
        s.t = tokens(text); s.p = 0; s.types = []; s.tid = {}; s.named = {}; s.globals = []; s.funcs = []; s.md = {}; s.named_md = []; s.parse()
    def pk(s, k=0): return s.t[s.p + k] if s.p + k < len(s.t) else ''
    def nx(s): s.p += 1; return s.t[s.p - 1]
    def eat(s, x):
        if s.pk() == x: s.p += 1; return True
        return False
    def need(s, x):
        if s.nx() != x: raise SyntaxError('cần %r ở %r' % (x, ' '.join(s.t[max(0, s.p - 12):s.p + 6])))
    # kiểu: bộ (tên loại, ...)
    def type(s):
        k = s.nx()
        if k == 'void': t = ('void',)
        elif k in ('float', 'half', 'double', 'label', 'metadata'): t = (k,)
        elif re.fullmatch(r'i\d+', k): t = ('int', int(k[1:]))
        elif k == '[': n = int(s.nx()); s.need('x'); e = s.type(); s.need(']'); t = ('array', n, e)
        elif k == '{':
            e = []
            while not s.eat('}'): e.append(s.type()); s.eat(',')
            t = ('struct', tuple(e))
        elif k[0] == '%': t = ('named', k[1:].strip('"'))
        else: raise SyntaxError('kiểu lạ %r gần %r' % (k, ' '.join(s.t[max(0, s.p - 8):s.p + 6])))
        while True:
            if s.eat('*'): t = ('ptr', t, 0)
            elif s.pk() == 'addrspace': s.nx(); s.need('('); a = int(s.nx()); s.need(')'); s.need('*'); t = ('ptr', t, a)
            elif s.pk() == '(':
                s.nx(); e = []
                while not s.eat(')'): e.append(s.type()); s.eat(',')
                t = ('func', t, tuple(e))
            else: return t
    def ty(s, t): # số kiểu; con phải có trước cha
        if t in s.tid: return s.tid[t]
        if t[0] == 'array': s.ty(t[2])
        elif t[0] == 'ptr': s.ty(t[1])
        elif t[0] == 'struct': [s.ty(x) for x in t[1]]
        elif t[0] == 'func': s.ty(t[1]); [s.ty(x) for x in t[2]]
        elif t[0] == 'named': [s.ty(x) for x in s.named[t[1]][1]]
        s.tid[t] = len(s.types); s.types.append(t); return s.tid[t]
    def res(s, t): return s.named[t[1]] if t[0] == 'named' else t
    # giá trị: ('c', kiểu, dữ liệu) hằng, ('%', tên), ('@', tên)
    def value(s, t):
        k = s.pk()
        if k == 'getelementptr':
            s.nx(); s.eat('inbounds'); s.need('('); a = s.type(); s.eat(','); e = []
            while not s.eat(')'): u = s.type(); e.append((u, s.value(u))); s.eat(',')
            return ('c', t, ('gep', a, tuple(e)))
        s.nx()
        if k[0] == '%': return ('%', k[1:].strip('"'))
        if k[0] == '@': return ('@', k[1:].strip('"'))
        r = s.res(t)
        if k in ('undef', 'zeroinitializer', 'null'): return ('c', t, k if k == 'undef' else 'null')
        if k in ('true', 'false'): return ('c', t, int(k == 'true') or 'null')
        if k in '[{':
            e = []; end = {'[': ']', '{': '}'}[k]
            while not s.eat(end): u = s.type(); e.append(s.value(u)); s.eat(',')
            return ('c', t, ('agg', tuple(e)))
        if r[0] == 'int': v = int(k); return ('c', t, v or 'null')
        d = struct.unpack('<d', struct.pack('<Q', int(k, 16)))[0] if k.startswith('0x') else float(k)
        b = struct.unpack('<Q', struct.pack('<d', d))[0] if t[0] == 'double' else struct.unpack('<I', struct.pack('<f', d))[0] if t[0] == 'float' else struct.unpack('<H', struct.pack('<e', d))[0]
        return ('c', t, b or 'null')
    def parse(s):
        while s.p < len(s.t):
            k = s.nx()
            if k == 'target': s.nx(); s.need('='); s.nx()
            elif k == 'attributes':
                while s.nx() != '}': pass
            elif k[0] == '%': s.need('='); s.need('type'); s.named[k[1:].strip('"')] = s.type()
            elif k[0] == '@':
                s.need('='); sp = 0
                while s.pk() in ('internal', 'external', 'unnamed_addr', 'addrspace'):
                    if s.nx() == 'addrspace': s.need('('); sp = int(s.nx()); s.need(')')
                c = s.nx() == 'constant'; t = s.type(); v = s.value(t) if s.pk() not in (',', '') and s.pk()[0] not in '@!' and s.pk() not in ('define', 'declare') else None
                if s.eat(','): s.need('align'); s.nx()
                s.globals.append((k[1:].strip('"'), t, sp, c, v))
            elif k in ('declare', 'define'): s.function(k == 'define')
            elif k[0] == '!':
                s.need('=')
                if k[1:].isdigit(): s.md[int(k[1:])] = s.node()
                else: s.named_md.append((k[1:], s.node()))
            else: raise SyntaxError('lạ: %r' % k)
    def node(s):
        s.need('!'); s.need('{'); e = []
        while not s.eat('}'):
            k = s.pk()
            if k == 'null': s.nx(); e.append(None)
            elif k.startswith('!"'): s.nx(); e.append(('s', k[2:-1]))
            elif k[0] == '!': s.nx(); e.append(('n', int(k[1:])))
            else: t = s.type(); e.append(('v', t, s.value(t)))
            s.eat(',')
        return e
    def function(s, body):
        r = s.type(); n = s.nx()[1:].strip('"'); s.need('('); a = []; names = []
        while not s.eat(')'):
            a.append(s.type())
            if s.pk()[0] == '%': names.append(s.nx()[1:])
            s.eat(',')
        while s.pk() == '#': s.nx(); s.nx()
        f = {'name': n, 'type': ('func', r, tuple(a)), 'args': names, 'blocks': None}
        if body:
            s.need('{'); f['blocks'] = b = []; cur = None
            while not s.eat('}'):
                if s.pk(1) == ':' : cur = (s.nx(), []); s.nx(); b.append(cur); continue
                if cur is None: cur = ('0', []); b.append(cur)
                cur[1].append(s.inst())
        s.funcs.append(f)
    def tv(s): t = s.type(); return (t, s.value(t))
    def tail(s): # ", align 4", siêu dữ liệu, thuộc tính
        while True:
            if s.pk() == ',' and s.pk(1) == 'align': s.p += 3
            elif s.pk() == '#': s.p += 2
            else: return
    def inst(s):
        d = None
        if s.pk(1) == '=': d = s.nx()[1:].strip('"'); s.nx()
        k = s.nx(); k = s.nx() if k == 'tail' else k; I = {'d': d, 'k': k}
        if k in BIN:
            fl = 0
            while s.pk() in ('fast', 'nuw', 'nsw', 'exact'): fl |= {'fast': 31, 'nuw': 1, 'nsw': 2, 'exact': 1}[s.nx()]
            t = s.type(); a = s.value(t); s.need(','); I.update(t=t, a=a, b=s.value(t), f=fl)
        elif k in ('icmp', 'fcmp'):
            s.eat('fast'); p = s.nx(); t = s.type(); a = s.value(t); s.need(','); I.update(t=('int', 1), u=t, a=a, b=s.value(t), p=32 + ICMP.index(p) if k == 'icmp' else FCMP.index(p))
        elif k in CAST: u, a = s.tv(); s.need('to'); I.update(t=s.type(), u=u, a=a)
        elif k == 'select': u, c = s.tv(); s.need(','); t, a = s.tv(); s.need(','); I.update(t=t, c=c, a=a, b=s.tv()[1])
        elif k == 'phi':
            t = s.type(); e = []
            while s.eat('['): v = s.value(t); s.need(','); e.append((v, s.nx()[1:])); s.need(']'); s.eat(',')
            I.update(t=t, e=e)
        elif k == 'br':
            if s.eat('label'): I.update(to=[s.nx()[1:]])
            else: s.need('i1'); c = s.value(('int', 1)); s.need(','); s.need('label'); a = s.nx()[1:]; s.need(','); s.need('label'); I.update(c=c, to=[a, s.nx()[1:]])
        elif k == 'switch':
            u, c = s.tv(); s.need(','); s.need('label'); I.update(u=u, c=c, to=[s.nx()[1:]], cs=[]); s.need('[')
            while not s.eat(']'): I['cs'].append(s.tv()[1]); s.need(','); s.need('label'); I['to'].append(s.nx()[1:])
        elif k == 'ret': I.update(v=None if s.eat('void') else s.tv())
        elif k == 'unreachable': pass
        elif k == 'extractvalue':
            u, a = s.tv(); ix = []
            while s.eat(','): ix.append(int(s.nx()))
            t = u
            for x in ix: r = s.res(t); t = r[1][x] if r[0] == 'struct' else r[2]
            I.update(t=t, a=a, u=u, ix=ix)
        elif k == 'load': s.eat('volatile'); t = s.type(); s.need(','); u, a = s.tv(); I.update(t=t, a=a, u=u)
        elif k == 'store': u, a = s.tv(); s.need(','); w, b = s.tv(); I.update(u=u, a=a, w=w, b=b)
        elif k == 'alloca': I.update(u=s.type()); I['t'] = ('ptr', I['u'], 0)
        elif k == 'getelementptr':
            s.eat('inbounds'); a = s.type(); e = []
            while s.eat(','): e.append(s.tv())
            t = a
            for _, x in e[2:]: r = s.res(t); t = r[1][x[2] if x[2] != 'null' else 0] if r[0] == 'struct' else r[2]
            I.update(t=('ptr', t, e[0][0][2]), at=a, e=e)
        elif k == 'atomicrmw': o = RMW.index(s.nx()); u, a = s.tv(); s.need(','); t, b = s.tv(); s.nx(); I.update(t=t, u=u, a=a, b=b, o=o)
        elif k == 'cmpxchg': u, a = s.tv(); s.need(','); w, b = s.tv(); s.need(','); _, c = s.tv(); s.nx(); s.nx(); I.update(t=('struct', (w, ('int', 1))), u=u, a=a, w=w, b=b, c=c)
        elif k == 'call':
            t = s.type(); n = s.nx()[1:].strip('"'); s.need('('); e = []
            while not s.eat(')'): e.append(s.tv()); s.eat(',')
            I.update(t=t, fn=n, e=e)
        else: raise SyntaxError('lệnh lạ %r' % k)
        s.tail(); return I

    def bitcode(s):
        w = Writer(); w.b.out += b'BC\xC0\xDE'
        s.ty(('void',)); s.ty(('int', 32)); s.ty(('metadata',))
        for t in list(s.named): s.ty(('named', t))
        for g in s.globals: s.ty(('ptr', g[1], g[2]))
        for f in s.funcs: s.ty(('ptr', f['type'], 0))
        def walk_c(c):
            if c and c[0] == 'c':
                s.ty(c[1])
                if isinstance(c[2], tuple): [walk_c(x) for x in (c[2][1] if c[2][0] == 'agg' else [v for _, v in c[2][2]])]
        for f in s.funcs:
            for _, b in f['blocks'] or []:
                for i in b:
                    for q in 'tuw':
                        if i.get(q): s.ty(i[q])
                    for q in 'abc': walk_c(i.get(q)) if isinstance(i.get(q), tuple) else None
                    for x in i.get('e', []): walk_c(x[1] if i['k'] != 'phi' else x[0])
                    for x in i.get('cs', []): walk_c(x)
        for g in s.globals: walk_c(g[4])
        for n in list(s.md.values()): [(s.ty(e[1]), walk_c(e[2])) for e in n if e and e[0] == 'v']
        ntb = max(1, len(s.types).bit_length())
        w.enter(8, 3); w.rec(1, [1])
        w.enter(0, 2) # BLOCKINFO, giống cách LLVM khai
        w.rec(1, [11]); w.abbrev([1, ('f', ntb)], 11); w.abbrev([4, ('v', 8)], 11); w.abbrev([2], 11)
        w.rec(1, [12]); w.abbrev([20, ('v', 6), ('v', ntb if ntb > 1 else 2), ('v', 4), ('f', 1)], 12); w.abbrev([2, ('v', 6), ('v', 6), ('f', 4)], 12); w.abbrev([2, ('v', 6), ('v', 6), ('f', 4), ('f', 7)], 12); w.abbrev([3, ('v', 6), ('f', ntb), ('f', 4)], 12); w.abbrev([10], 12); w.abbrev([15], 12)
        w.rec(1, [14]); w.abbrev([1, ('v', 8), ('a',), ('c',)], 14); w.abbrev([1, ('v', 8), ('a',), ('f', 8)], 14)
        w.end()
        w.enter(17, 4); w.abbrev([8, ('f', ntb), 0]); w.abbrev([21, ('f', 1), ('a',), ('f', ntb)]); w.abbrev([19, ('a',), ('c',)]); w.abbrev([11, ('v', 8), ('f', ntb)]); w.rec(1, [len(s.types)])
        for t in s.types:
            T = s.tid
            if t[0] in ('void', 'float', 'double', 'label', 'half', 'metadata'): w.rec({'void': 2, 'float': 3, 'double': 4, 'label': 5, 'half': 10, 'metadata': 16}[t[0]], [0] if False else [])
            elif t[0] == 'int': w.rec(7, [t[1]])
            elif t[0] == 'ptr': w.rec(8, [T[t[1]], t[2]])
            elif t[0] == 'array': w.rec(11, [t[1], T[t[2]]])
            elif t[0] == 'func': w.rec(21, [0, T[t[1]]] + [T[x] for x in t[2]])
            elif t[0] == 'struct': w.rec(18, [0] + [T[x] for x in t[1]])
            else: w.rec(19, list(t[1].encode())); w.rec(20, [0] + [T[x] for x in s.named[t[1]][1]])
        w.end()
        w.rec(2, list(b'dxil-ms-dx')); w.rec(3, list(LAYOUT.encode()))
        ids = {}; names = []
        for g in s.globals: ids['@', g[0]] = len(names); names.append(g[0])
        for f in s.funcs: ids['@', f['name']] = len(names); names.append(f['name'])
        def key(c): return c[1], c[2]
        def collect(cs, table, start):
            order = []
            def add(c):
                if not c or c[0] != 'c' or key(c) in table: return
                if isinstance(c[2], tuple): [add(x) for x in (c[2][1] if c[2][0] == 'agg' else [v for _, v in c[2][2]])]
                table[key(c)] = -1; order.append(c)
            for c in cs: add(c)
            order.sort(key=lambda c: s.tid[c[1]])
            for k, c in enumerate(order): table[key(c)] = start + k
            return order
        def emit_consts(order, table):
            if not order: return
            w.enter(11, 4); cur = None
            def ref(v): return table[key(v)] if v[0] == 'c' else ids[v]
            for c in order:
                if c[1] != cur: cur = c[1]; w.rec(1, [s.tid[cur]])
                v = c[2]; r = s.res(c[1])
                if v == 'null': w.rec(2)
                elif v == 'undef': w.rec(3)
                elif isinstance(v, tuple) and v[0] == 'gep': w.rec(20, [s.tid[v[1]]] + [x for t, q in v[2] for x in (s.tid[t], ref(q))])
                elif isinstance(v, tuple) and r[0] == 'array' and r[2][0] in ('int', 'float') and all(x[2] != 'undef' for x in v[1]): w.rec(22, [0 if x[2] == 'null' else x[2] for x in v[1]])
                elif isinstance(v, tuple): w.rec(7, [ref(x) for x in v[1]])
                elif r[0] == 'int': v -= (1 << 64) if r[1] == 64 and v >> 63 else 0; w.rec(4, [v << 1 if v >= 0 else (-v << 1) | 1])
                else: w.rec(6, [v])
            w.end()
        table = {}; init = [g[4] for g in s.globals if g[4]] + [e[2] for _, n in sorted(s.md.items()) for e in n if e and e[0] == 'v']
        order = collect(init, table, len(names))
        for n, t, sp, c, v in s.globals: w.rec(7, [s.tid[t], int(c) | 2 | sp << 2, table[key(v)] + 1 if v else 0, 0 if sp == 3 else 3, 3, 0])
        for f in s.funcs: w.rec(8, [s.tid[f['type']], 0, int(f['blocks'] is None), 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0])
        emit_consts(order, table)
        # metadata: chữ và giá trị trước, nút sau
        w.enter(15, 3); mid = {}; n = 0
        for _, nd in sorted(s.md.items()):
            for e in nd:
                if e and e[0] != 'n':
                    q = e if e[0] == 's' else ('v', e[1], e[2])
                    if q in mid: continue
                    mid[q] = n; n += 1
                    if e[0] == 's': w.rec(1, list(e[1].encode()))
                    else: w.rec(2, [s.tid[e[1]], table[key(e[2])] if e[2][0] == 'c' else ids[e[2]]])
        nid = {k: n + j for j, k in enumerate(sorted(s.md))}
        for k, nd in sorted(s.md.items()): w.rec(3, [0 if e is None else 1 + (nid[e[1]] if e[0] == 'n' else mid[e if e[0] == 's' else ('v', e[1], e[2])]) for e in nd])
        for nm, nd in s.named_md: w.rec(4, list(nm.encode())); w.rec(10, [nid[e[1]] for e in nd])
        w.end()
        w.enter(14, 4)
        for k, nm in enumerate(names): w.rec(1, [k] + list(nm.encode()))
        w.end()
        nmod = len(names) + len(order)
        for f in s.funcs:
            if f['blocks']: s.body(w, f, ids, dict(table), nmod, collect, emit_consts, key)
        w.end(); return bytes(w.b.out)

    def body(s, w, f, ids, table, base, collect, emit_consts, key):
        w.enter(12, 4); w.rec(1, [len(f['blocks'])]); bb = {n: k for k, (n, _) in enumerate(f['blocks'])}; loc = {}
        for k, a in enumerate(f['args']): loc[a] = base + k
        base += len(f['type'][2]); cs = []
        for _, b in f['blocks']:
            for i in b:
                if i['k'] == 'alloca': cs.append(('c', ('int', 32), 1))
                cs += [i[q] for q in 'abc' if isinstance(i.get(q), tuple)] + [x[1] if i['k'] != 'phi' else x[0] for x in i.get('e', [])] + i.get('cs', []) + ([i['v'][1]] if i.get('v') else [])
        order = collect(cs, table, base); cur = base + len(order)
        for _, b in f['blocks']: # số của lệnh, tính trước để tham chiếu tới trước
            for i in b:
                if i.get('t') and i['t'] != ('void',): i['id'] = cur; cur += 1; loc[i['d']] = i['id']
        emit_consts(order, table); cur = base + len(order); T = s.tid
        def idx(v): return table[key(v)] if v[0] == 'c' else loc[v[1]] if v[0] == '%' else ids[v]
        def r(v): return (cur - idx(v)) & 0xffffffff
        def vt(v, t): return [r(v)] + ([T[t]] if idx(v) >= cur else [])
        def sv(v): d = cur - idx(v); return d << 1 if d >= 0 else (-d << 1) | 1
        for _, b in f['blocks']:
            for i in b:
                k = i['k']
                if k in BIN: w.rec(2, vt(i['a'], i['t']) + [r(i['b']), BIN[k]] + ([i['f']] if i['f'] else []))
                elif k in ('icmp', 'fcmp'): w.rec(28, vt(i['a'], i['u']) + [r(i['b']), i['p']])
                elif k in CAST: w.rec(3, vt(i['a'], i['u']) + [T[i['t']], CAST[k]])
                elif k == 'select': w.rec(29, vt(i['a'], i['t']) + [r(i['b'])] + vt(i['c'], ('int', 1)))
                elif k == 'phi': w.rec(16, [T[i['t']]] + [x for v, l in i['e'] for x in (sv(v), bb[l])])
                elif k == 'br': w.rec(11, [bb[x] for x in i['to']] + ([r(i['c'])] if 'c' in i else []))
                elif k == 'switch': w.rec(12, [T[i['u']], r(i['c']), bb[i['to'][0]]] + [x for v, l in zip(i['cs'], i['to'][1:]) for x in (idx(v), bb[l])])
                elif k == 'ret': w.rec(10, vt(i['v'][1], i['v'][0]) if i['v'] else [])
                elif k == 'unreachable': w.rec(15)
                elif k == 'extractvalue': w.rec(26, vt(i['a'], i['u']) + i['ix'])
                elif k == 'load': w.rec(20, vt(i['a'], i['u']) + [T[i['t']], 3, 0])
                elif k == 'store': w.rec(44, vt(i['b'], i['w']) + vt(i['a'], i['u']) + [3, 0])
                elif k == 'alloca': w.rec(19, [T[i['u']], T['int', 32], idx(('c', ('int', 32), 1)), 3 | 64])
                elif k == 'getelementptr': w.rec(43, [1, T[i['at']]] + [x for t, v in i['e'] for x in vt(v, t)])
                elif k == 'atomicrmw': w.rec(38, vt(i['a'], i['u']) + [r(i['b']), i['o'], 0, 2, 1])
                elif k == 'cmpxchg': w.rec(46, vt(i['a'], i['u']) + vt(i['b'], i['w']) + [r(i['c']), 0, 2, 1, 2, 0])
                elif k == 'call':
                    g = next(x for x in s.funcs if x['name'] == i['fn']); w.rec(34, [0, 1 << 15, T[g['type']]] + vt(('@', i['fn']), ('ptr', g['type'], 0)) + [r(v) for _, v in i['e']])
                if 'id' in i: cur += 1
        w.end()

KIND = {'ps': 0, 'vs': 1, 'gs': 2, 'hs': 3, 'ds': 4, 'cs': 5, 'lib': 6, 'ms': 13, 'as': 14}
def container(bc, kind, sm=0):
    bc += b'\0' * (-len(bc) & 3); h = struct.pack('<IIIIII', KIND[kind] << 16 | 6 << 4 | sm, (24 + len(bc)) // 4, 0x4C495844, 0x100 + sm, 16, len(bc)); c = b'DXIL' + struct.pack('<I', 24 + len(bc)) + h + bc
    return b'DXBC' + b'\0' * 16 + struct.pack('<IIII', 1, 36 + len(c), 1, 36) + c
def assemble(text):
    m = re.search(r'!"(vs|ps|gs|hs|ds|cs|ms|as|lib)", *i32 6, *i32 (\d+)', text)
    return container(Module(text).bitcode(), m.group(1), int(m.group(2)))
if __name__ == '__main__':
    d = assemble(open(sys.argv[1], encoding='utf-8').read()); open(sys.argv[2], 'wb').write(d)
    if len(sys.argv) > 3: open(sys.argv[3], 'wb').write(d[68:])
