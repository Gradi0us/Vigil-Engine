#!/usr/bin/env python3
"""Hàm Windows mà game thật nhập, và engine còn thiếu hàm nào. Khác dophu.py: đếm theo nhu cầu của game, không theo cả Windows.

  python3 tools/goi_game.py EXE_HOẶC_DLL_HOẶC_THƯ_MỤC...     cần gcc và mingw-w64 như dophu.py
Chỉ đọc bảng nhập và bảng nhập trễ; hàm game tự tìm bằng GetProcAddress thì xem nhật ký lúc chạy.
"""
import collections, os, re, struct, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import dophu

def imports(path):
    d = open(path, "rb").read()
    if d[:2] != b"MZ": return None
    pe = struct.unpack_from("<I", d, 60)[0]
    if d[pe:pe + 4] != b"PE\0\0": return None
    count, opt_size = struct.unpack_from("<H", d, pe + 6)[0], struct.unpack_from("<H", d, pe + 20)[0]
    opt = pe + 24; wide = struct.unpack_from("<H", d, opt)[0] == 0x20B
    secs = [struct.unpack_from("<IIII", d, opt + opt_size + 40 * i + 8) for i in range(count)]
    def at(rva):
        for size, va, raw, off in secs:
            if va <= rva < va + raw: return rva - va + off
        return None
    def text(rva):
        o = at(rva); return None if o is None else d[o:d.index(b"\0", o)].decode("latin1")
    dirs, got = opt + (112 if wide else 96), []
    step, top, fmt = (8, 1 << 63, "<Q") if wide else (4, 1 << 31, "<I")
    for which, size, name_at, thunk_at, first_at in ((1, 20, 12, 0, 16), (13, 32, 4, 16, 12)):
        rva = struct.unpack_from("<I", d, dirs + 8 * which)[0]; o = at(rva) if rva else None
        while o is not None and o + size <= len(d):
            name, thunk, first = (struct.unpack_from("<I", d, o + k)[0] for k in (name_at, thunk_at, first_at))
            if not name: break
            dll, t = (text(name) or "?").lower().rsplit(".dll", 1)[0], at(thunk or first)
            while t is not None:
                v = struct.unpack_from(fmt, d, t)[0]
                if not v: break
                got.append((dll, "#%d" % (v & 0xFFFF) if v & top else text((v & 0x7FFFFFFF) + 2))); t += step
            o += size
    return wide, got

def main():
    files = []
    for a in sys.argv[1:]:
        files += [os.path.join(r, f) for r, _, fs in os.walk(a) for f in fs if f.lower().endswith((".exe", ".dll"))] if os.path.isdir(a) else [a]
    have, const = dophu.engine_list(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))[:2]
    every = set().union(*have.values())
    cpp = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "engine/guest/msvc") # msvcp140 và họ hàng là ảnh PE dựng sẵn, không nằm trong bảng Api
    every |= set(re.findall(r"\b_[A-Z]\w+", "".join(open(os.path.join(cpp, f)).read() for f in os.listdir(cpp) if f.endswith((".h", ".cpp", ".def")))))
    windows = dophu.windows_list(); own = {os.path.basename(f).lower().rsplit(".", 1)[0] for f in files}
    miss, weak, total = collections.defaultdict(set), collections.defaultdict(set), set()
    for f in files:
        r = imports(f)
        if not r or not r[0]: continue                       # 32 bit có bảng riêng (nt_wow_tab.c)
        for dll, n in r[1]:
            sys_dll = dll in windows or dll in have or dll.startswith(("api-ms-", "ext-ms-"))
            if not n or n[0] in "#?" or not sys_dll or (dll in own and dll not in have): continue
            total.add(n)
            if n not in every: miss[(dll, n)].add(os.path.basename(f))
            elif n in const: weak[(dll, n)].add(os.path.basename(f))
    print(f"{len(files)} tệp, {len(total)} hàm Windows khác nhau; thiếu {len({n for _, n in miss})}, mới trả hằng {len({n for _, n in weak})}")
    for title, t in (("THIẾU", miss), ("HẰNG", weak)):
        for (dll, n), who in sorted(t.items(), key=lambda x: (-len(x[1]), x[0])): print(f"{title} {dll}!{n}  {len(who)} tệp: {', '.join(sorted(who)[:4])}")
if __name__ == "__main__": main()
