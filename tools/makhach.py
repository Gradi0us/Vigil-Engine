#!/usr/bin/env python3
"""Dịch engine/guest/xep.c thành khối byte x86-64 để engine đưa vào phía Windows (engine/nt_crt_khach.h).

  python3 tools/makhach.py        cần x86_64-w64-mingw32-gcc; chỉ chạy lại khi sửa xep.c

Khối gồm mã, rồi thông tin gỡ khung (.xdata), rồi bảng hàm (.pdata), mọi địa chỉ tính từ đầu khối.
"""
import os, struct, subprocess, sys, tempfile

root = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "engine")
src, out = (sys.argv + [None, None])[1:3]
src = src or os.path.join(root, "guest", "xep.c"); out = out or os.path.join(root, "nt_crt_khach.h")
with tempfile.TemporaryDirectory() as t:
    obj = os.path.join(t, "x.o")
    subprocess.run(["x86_64-w64-mingw32-gcc", "-O2", "-fno-tree-vectorize", "-fno-ident", "-Wall", "-Wextra", "-c", src, "-o", obj], check=True)
    o = open(obj, "rb").read()
_, nsec, _, symoff, nsym, _, _ = struct.unpack_from("<HHIIIHH", o, 0)
strs = symoff + 18 * nsym
def name(raw): return raw.rstrip(b"\0").decode() if raw[:4] != b"\0" * 4 else o[strs + struct.unpack("<I", raw[4:])[0]:].split(b"\0", 1)[0].decode()
sec = {}
for k in range(nsec):
    raw, _, _, size, data, rel, _, nrel, _, _ = struct.unpack_from("<8sIIIIIIHHI", o, 20 + 40 * k)
    sec[name(raw)] = dict(n=k + 1, data=bytearray(o[data:data + size] if data else b""), rel=[struct.unpack_from("<IIH", o, rel + 10 * j) for j in range(nrel)])
blob, at = bytearray(), {}
for n in (".text", ".xdata", ".pdata"):
    blob += b"\xcc" * (-len(blob) % 16); at[sec[n]["n"]] = len(blob); sec[n]["at"] = len(blob); blob += sec[n]["data"]
extra = [n for n in sec if n not in (".text", ".xdata", ".pdata") and sec[n]["data"]]
if extra or sec[".text"]["rel"]: sys.exit(f"mã không khép kín: {extra} {sec['.text']['rel']}")
syms, k = {}, 0
while k < nsym:
    raw, val, s, _, _, aux = struct.unpack_from("<8sIhHBB", o, symoff + 18 * k)
    syms[k] = (name(raw), val, s); k += 1 + aux
for off, sy, ty in sec[".pdata"]["rel"]:
    if ty != 3: sys.exit(f"kiểu nối lạ {ty}")
    p = sec[".pdata"]["at"] + off
    struct.pack_into("<I", blob, p, struct.unpack_from("<I", blob, p)[0] + at[syms[sy][2]] + syms[sy][1])
fn = {n[6:]: v for n, v, s in syms.values() if n.startswith("khach_") and s == sec[".text"]["n"]}
blob += b"\0" * (-len(blob) % 8)
words = struct.unpack(f"<{len(blob) // 8}Q", blob)
with open(out, "w") as f:
    f.write("// Do tools/makhach.py sinh từ guest/xep.c. Đừng sửa tay.\n#pragma once\n#include \"vg.h\"\n")
    f.write("enum { " + ", ".join(f"KHACH_{n} = {v:#x}" for n, v in sorted(fn.items(), key=lambda x: x[1])) + f", KHACH_PDATA = {sec['.pdata']['at']:#x}, KHACH_COUNT = {len(sec['.pdata']['data']) // 12} }};\n")
    f.write(f"static const u64 khach_code[{len(words)}] __attribute__((aligned(4096))) = {{\n")
    for k in range(0, len(words), 7): f.write("    " + ", ".join(f"0x{w:x}" for w in words[k:k + 7]) + ",\n")
    f.write("};\n")
print(f"{out}: {len(blob)} byte, {len(fn)} hàm")
