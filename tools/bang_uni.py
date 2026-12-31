#!/usr/bin/env python3
"""Sinh engine/nt_uni.inc từ dữ liệu ký tự Unicode (mô đun unicodedata của Python): tách ghép chữ, lớp dấu, loại chữ, hướng chữ, rộng hẹp."""
import sys, unicodedata as U
out = ["// Tệp do tools/bang_uni.py sinh ra từ Unicode Character Database %s (Unicode License v3), đừng sửa tay" % U.unidata_version]
pool, canon, compat, wide = [], [], [], []
def put(seq):
    s = "".join(map(chr, seq)); p = "".join(map(chr, pool)); at = p.find(s)
    if at < 0: at = len(pool); pool.extend(seq)
    return at
for u in range(0x110000):
    d = U.decomposition(chr(u))
    if not d: continue
    part = d.split(); tag = part.pop(0) if part[0][0] == "<" else ""; seq = [int(x, 16) for x in part]
    if tag in ("<wide>", "<narrow>") and not 0xFF01 <= u <= 0xFF5E and u != 0x3000:
        wide.append((seq[0], u) if tag == "<wide>" else (u, seq[0]))
    if tag: compat.append((u, put(seq), len(seq), 0))
    else: canon.append((u, put(seq), len(seq), int(U.normalize("NFC", chr(u)) == chr(u) and len(seq) == 2)))
def table(name, rows): out.append("static const UniMap %s[] = {%s};" % (name, ",".join("{%#x,%d,%d,%d}" % r for r in rows)))
table("uni_canon", canon); table("uni_compat", compat)
out.append("static const u32 uni_pool[] = {%s};" % ",".join("%#x" % x for x in pool))
pairs = [(U.decomposition(chr(u)).split(), u) for u, _, n, ok in canon if ok]
pairs = sorted((int(a, 16), int(b, 16), u) for (a, b), u in pairs)
out.append("static const u32 uni_pair[][3] = {%s};" % ",".join("{%#x,%#x,%#x}" % p for p in pairs))
out.append("static const u16 uni_width[][2] = {%s};" % ",".join("{%#x,%#x}" % w for w in sorted(wide)))   # hẹp, rộng
def runs(name, f, top, typ="u8"):
    rows, last = [], None
    for u in range(top):
        v = f(chr(u))
        if v != last: rows.append((u, v)); last = v
    out.append("static const struct { u32 at; %s v; } %s[] = {%s};" % (typ, name, ",".join("{%#x,%d}" % r for r in rows)))
runs("uni_ccc", U.combining, 0x110000)
KIND = {"Lu": 1, "Ll": 2, "Lt": 3, "Lm": 4, "Lo": 5, "Mn": 6, "Mc": 7, "Me": 8, "Nd": 9, "Nl": 10, "No": 11, "Zs": 12, "Zl": 13, "Zp": 13, "Cc": 14, "Cf": 15, "Cs": 16, "Co": 17, "Cn": 0,
        "Pc": 20, "Pd": 20, "Ps": 20, "Pe": 20, "Pi": 20, "Pf": 20, "Po": 20, "Sm": 24, "Sc": 25, "Sk": 26, "So": 27}
runs("uni_kind", lambda c: KIND[U.category(c)], 0x10000)
BIDI = {"L": 1, "R": 2, "AL": 2, "EN": 3, "ES": 4, "ET": 5, "AN": 6, "CS": 7, "B": 8, "S": 9, "WS": 10, "ON": 11, "NSM": 11}
runs("uni_bidi", lambda c: BIDI.get(U.bidirectional(c), 0), 0x10000)
open(sys.argv[1], "w", encoding="utf8").write("\n".join(out) + "\n")
