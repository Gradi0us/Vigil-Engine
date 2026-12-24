#!/usr/bin/env python3
"""bandocho.py: luồng đang chờ dữ liệu từ vùng nhớ nào.

  python3 bandocho.py MAU.csv MAPS

MAU.csv  mỗi dòng một mẫu lấy theo số đếm chờ bộ nhớ (stall_backend_mem): pc,lệnh,x0,...,x30,sp (số hex).
         `lệnh` là 4 byte mã ARM64 tại pc, đọc từ /proc/PID/mem cùng lúc.
MAPS     bản chép /proc/PID/maps lúc đo.

Lệnh đọc nhớ chưa xong thì chưa rời khỏi hàng đợi, nên mẫu thường rơi đúng vào nó hoặc vào lệnh dùng kết quả của nó.
Mẫu rơi vào lệnh không đọc nhớ được đếm riêng, không đoán.
"""
import bisect, collections, csv, re, sys


def sx(v, bits): return v - (1 << bits) if v >> (bits - 1) & 1 else v


def access(w, pc, x):
    """Trả về (địa chỉ, True nếu là đọc) của lệnh ARM64 `w`, hoặc None nếu không phải lệnh đọc ghi nhớ. x: 32 thanh ghi, x[31] là sp."""
    rn, base = w >> 5 & 31, x[w >> 5 & 31]
    top, v, m64 = w >> 27 & 7, w >> 26 & 1, (1 << 64) - 1
    if top == 7 and not w >> 25 & 1:                                      # LDR, STR và họ hàng
        size, opc = w >> 30, w >> 22 & 3
        scale = (opc >> 1 << 2 | size) if v else size
        load = bool(opc & 1) if v else opc != 0
        if w >> 24 & 1: return (base + ((w >> 10 & 0xfff) << scale)) & m64, load
        mode = w >> 10 & 3
        if not w >> 21 & 1: return (base + (0 if mode == 1 else sx(w >> 12 & 0x1ff, 9))) & m64, load
        if mode == 2:
            r, opt = w >> 16 & 31, w >> 13 & 7
            off = 0 if r == 31 else x[r]
            off = {2: off & 0xffffffff, 3: off, 6: sx(off & 0xffffffff, 32), 7: off}.get(opt)
            return None if off is None else ((base + (off << (scale if w >> 12 & 1 else 0))) & m64, load)
        return (base, True) if mode == 0 and not v else None              # LDADD, SWP, LDAPR
    if top == 5 and not w >> 25 & 1:                                      # LDP, STP
        opc = w >> 30
        scale = 2 + opc if v else 2 + (opc >> 1)
        return (base + (0 if (w >> 23 & 3) == 1 else sx(w >> 15 & 0x7f, 7) << scale)) & m64, bool(w >> 22 & 1)
    if w >> 24 & 0x3f == 0x08: return base, bool(w >> 22 & 1)             # LDAR, STLR, LDXR, CAS
    if w >> 24 & 0x3f == 0x19 and not w >> 21 & 1 and not w >> 10 & 3: return (base + sx(w >> 12 & 0x1ff, 9)) & m64, (w >> 22 & 3) != 0
    if top == 3 and not w >> 24 & 3: return (pc + (sx(w >> 5 & 0x7ffff, 19) << 2)) & m64, True
    if w >> 31 == 0 and w >> 24 & 0x3e == 0x0c: return base, bool(w >> 22 & 1)  # LD1..LD4, ST1..ST4
    return None


def load_maps(path):
    rows = []
    for line in open(path, errors='replace'):
        m = re.match(r'([0-9a-f]+)-([0-9a-f]+) (\S+) \S+ \S+ \S+\s*(.*)', line)
        if m: rows.append((int(m[1], 16), int(m[2], 16), m[3], m[4].strip()))
    return sorted(rows)


def kind(name):
    n = name.lower()
    if 'dmabuf' in n or 'dma_heap' in n or 'mali' in n or 'kgsl' in n: return 'nhớ chung với GPU'
    if 'memfd' in n or 'shm' in n: return 'nhớ chung giữa tiến trình'
    if n.endswith(('.dll', '.exe', '.so')) or '.so.' in n: return 'tệp chương trình'
    if n.startswith('[stack') or 'stack' in n: return 'ngăn xếp'
    return 'heap của game' if not n or n.startswith('[anon') else 'khác'


def main(samples, maps):
    M = load_maps(maps); S = [r[0] for r in M]
    by, pages, reads, n, other = collections.Counter(), collections.Counter(), collections.Counter(), 0, 0
    for row in csv.reader(open(samples)):
        try: v = [int(c, 16) for c in row[:34]]
        except ValueError: continue
        if len(v) < 34: continue
        n += 1
        a = access(v[1], v[0], v[2:33] + [v[33]])
        if not a: other += 1; continue
        i = bisect.bisect_right(S, a[0]) - 1
        k = kind(M[i][3]) if i >= 0 and a[0] < M[i][1] else 'ngoài mọi vùng'
        by[k] += 1; reads[k] += a[1]; pages[a[0] >> 12] += 1
    if not n: sys.exit('không có mẫu nào đọc được')
    print('%d mẫu, %d rơi vào lệnh không đọc ghi nhớ (%.0f%%)' % (n, other, 100 * other / n))
    t = max(1, n - other)
    for k, c in by.most_common(): print('  %-28s %5.1f%%  (đọc %3.0f%%)' % (k, 100 * c / t, 100 * reads[k] / c))
    top = pages.most_common(256)
    print('  %d trang 4 KB khác nhau; 256 trang nóng nhất giữ %.0f%% số mẫu' % (len(pages), 100 * sum(c for _, c in top) / t))


if __name__ == '__main__':
    main(*sys.argv[1:3]) if len(sys.argv) == 3 else sys.exit(__doc__)
