"""Đọc tên hàm mà các DLL của Windows thật cung cấp rồi so với bảng hàm của engine.

Cần gcc của Linux để đọc bảng hàm, nên chạy trong container, gắn System32 chỉ đọc và đặt SYS32 trỏ tới đó.

  python tools/xuat_that.py             bảng tổng
  python tools/xuat_that.py kernel32    liệt kê hàm còn thiếu của một DLL
"""
import os, re, struct, sys
import dophu
SYS = os.environ.get("SYS32", r"C:\Windows\System32"); REAL = {f.lower(): f for f in os.listdir(SYS)}

def exports(path):
    b = open(path, "rb").read(); pe = struct.unpack_from("<I", b, 60)[0]; n, opt = struct.unpack_from("<H", b, pe + 6)[0], struct.unpack_from("<H", b, pe + 20)[0]
    wide = struct.unpack_from("<H", b, pe + 24)[0] == 0x20B; rva = struct.unpack_from("<I", b, pe + 24 + (112 if wide else 96))[0]
    sec = [struct.unpack_from("<4I", b, pe + 24 + opt + 40 * i + 8) for i in range(n)]
    def at(r): return next((r - va + raw for size, va, rs, raw in sec if va <= r < va + max(size, rs)), None)
    if not rva: return set()
    e = at(rva); count, names = struct.unpack_from("<I", b, e + 24)[0], at(struct.unpack_from("<I", b, e + 32)[0]); got = set()
    for i in range(count):
        o = at(struct.unpack_from("<I", b, names + 4 * i)[0]); got.add(b[o:b.index(b"\0", o)].decode("latin1"))
    return got

def main():
    have = dophu.engine_list(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))[0]
    every = set().union(*have.values()); total = ok = 0; want = sys.argv[1:] or sorted({d for _, g in dophu.NHOM for d in g.split()})
    for d in want:
        p = os.path.join(SYS, REAL.get(d + ".dll", ""))
        if not os.path.isfile(p): print(f"{d:16} Windows này không có"); continue
        x = {n for n in exports(p) if not n.startswith("?")}; miss = sorted(x - every); total += len(x); ok += len(x) - len(miss)
        print(f"{d:16} {len(x) - len(miss):5} / {len(x):5}  {100 * (len(x) - len(miss)) // max(1, len(x)):3}%")
        if sys.argv[1:]: print("  " + "\n  ".join(miss))
    print(f"{'cộng':16} {ok:5} / {total:5}  {100 * ok // max(1, total):3}%")
if __name__ == "__main__": main()
