#!/usr/bin/env python3
"""Sinh engine/nt_nls_tab.c: số liệu ngôn ngữ và bảng mã, hỏi thẳng Windows đang chạy (chỉ chạy được trên Windows)."""
import ctypes as C, re, sys
from ctypes import wintypes as W
k = C.WinDLL("kernel32", use_last_error=True)
names = []
CB = C.WINFUNCTYPE(W.BOOL, W.LPWSTR, W.DWORD, W.LPARAM)
@CB
def each(n, f, p):
    if n and "_" not in n: names.append((n, bool(f & 0x10)))                      # LOCALE_NEUTRALDATA
    return True
k.EnumSystemLocalesEx(each, 1, 0, None)
k.GetLocaleInfoEx.argtypes = [W.LPCWSTR, W.DWORD, W.LPWSTR, C.c_int]
ID = [0x1, 0x2, 0x3, 0x4, 0x5, 0x6, 0x7, 0x8, 0x9, 0xB, 0xC, 0xD, 0xE, 0xF, 0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19, 0x1A, 0x1B, 0x1C, 0x1D, 0x1E, 0x1F, 0x20, 0x21, 0x22, 0x23, 0x24, 0x25,
      0x26, 0x27, 0x28, 0x29, *range(0x2A, 0x50), *range(0x52, 0x58), 0x59, 0x5A, 0x5B, 0x5C, 0x67, 0x68, 0x72, 0x73, 0x79, 0x1001, 0x1002, 0x1003, 0x1004, 0x1005, 0x1006, 0x1007, 0x1008, 0x1009, 0x100A, 0x100C, 0x100D, 0x6D, 0x70, 0x71,
      0x74, 0x75, 0x7D, 0x80, 0x666, 0x999, 0x1012, 0x1014]
def ask(n, i):
    b = C.create_unicode_buffer(600)
    return b.value if k.GetLocaleInfoEx(n, i | 0x80000000, b, 600) else None      # không lấy phần người dùng tự chỉnh
def lit(s):
    out = '"'
    for c in s.encode("utf8"):
        out += '\\"' if c == 34 else "\\\\" if c == 92 else chr(c) if 32 <= c < 127 and c != 63 else "\\%03o" % c
    return out + '"'
us = {i: ask("en-US", i) for i in ID}
own_us = open(sys.argv[1].replace("nt_nls_tab.c", "nt_core.c"), encoding="utf8").read().split("} loc[] = {")[1].split("\n};")[0]
us.update({int(a, 16): b for a, b in re.findall(r'\{ (0x[0-9A-Fa-f]+), "([^"]*)" \}', own_us)})   # engine khai en-US với bảng mã UTF-8: so với bảng đó
rows = []
fonts = []
for n, neutral in sorted(set(names), key=lambda x: x[0].lower()):
    v = {i: ask(n, i) for i in ID}
    lcid = k.LocaleNameToLCID(n, 0x08000000)
    if not lcid or lcid == 0x1000: continue                                       # ngôn ngữ không có số riêng: ít chương trình biết tới
    own = "".join("%x=%s\x01" % (i, v[i]) for i in ID if v[i] is not None and v[i] != us[i] and n not in ("en", "en-US"))
    rows.append('    { 0x%x, %d, "%s", %s },' % (lcid, neutral, n, lit(own)))
    sig = C.create_unicode_buffer(16)
    if k.GetLocaleInfoEx(n, 0x80000058, sig, 16) != 16:
        raise RuntimeError("Missing font signature for " + n)
    fonts.append("    {" + ",".join("0x%08x" % x for x in (C.c_uint32 * 8).from_buffer(sig)) + "},")
def table(cp, lead=None):
    o = []
    for a in (range(0x80, 0x100) if lead is None else [lead]):
        for b in ([None] if lead is None else range(0x40, 0x100)):
            s = bytes([a] if b is None else [a, b]); w = C.create_unicode_buffer(4)
            r = k.MultiByteToWideChar(cp, 8, s, len(s), w, 4)
            o.append(ord(w[0]) if r == 1 else 0)
    return o
def dump(o): return "\n".join("    " + ",".join("%d" % x for x in o[i:i + 40]) + "," for i in range(0, len(o), 40))
SB = [1250, 1251, 1252, 1253, 1254, 1255, 1256, 1257, 1258, 874, 437, 720, 737, 775, 850, 852, 855, 857, 860, 861, 862, 863, 865, 866, 869, 20866, 21866, 28592, 28595, 28597, 28599, 28605]
DB = [932, 936, 949, 950]
out = ["// Tệp do tools/bang_nls.py sinh ra, đừng sửa tay", '#include "nt_nls.h"',
       "// own: những mục khác với en-US, dạng \"mã=giá trị\" ngăn nhau bằng byte 1", "const NlsLoc nls_locs[] = {", *rows, "};", "const int nls_nlocs = %d;" % len(rows)]
sb = [(cp, table(cp)) for cp in SB if k.IsValidCodePage(cp)]
out += ["// 128 mã trên của từng bảng một byte. 0: không có chữ", "const NlsSb nls_sb[] = {"] + ["    { %d, {\n%s } }," % (cp, dump(t)) for cp, t in sb] + ["};", "const int nls_nsb = %d;" % len(sb)]
info = (C.c_ubyte * 20)()
for cp in DB:
    assert k.GetCPInfo(cp, info)
    r = [(info[6 + 2 * i], info[7 + 2 * i]) for i in range(6) if info[6 + 2 * i]]
    lo, hi = r[0][0], r[-1][1]
    one = [x if x else 0 for x in table(cp)]
    for a, b in r:
        for x in range(a, b + 1): one[x - 0x80] = 0
    two = []
    for a in range(lo, hi + 1): two += table(cp, a)
    out += ["static const u16 one%d[128] = {\n%s };" % (cp, dump(one)), "static const u16 two%d[] = { // byte sau từ 0x40\n%s };" % (cp, dump(two))]
    globals()["r%d" % cp] = (lo, hi, r)
out += ["const NlsDb nls_db[] = {"]
for cp in DB:
    lo, hi, r = globals()["r%d" % cp]; f = [x for p in r for x in p] + [0] * 8
    out += ["    { %d, %d, %d, { %s }, one%d, two%d }," % (cp, lo, hi, ",".join(map(str, f[:6])), cp, cp)]
out += ["};", "const int nls_ndb = %d;" % len(DB), ""]
out += ["const u32 nls_font[][8] = {", *fonts, "};",
        '_Static_assert(sizeof nls_font / sizeof *nls_font == sizeof nls_locs / sizeof *nls_locs, "font table");', ""]
open(sys.argv[1], "w", encoding="utf8", newline="\n").write("\n".join(out))
print(len(rows), "ngôn ngữ,", len(sb), "+", len(DB), "bảng mã")
