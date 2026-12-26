"""Đối chiếu số byte tham số của hàm 32 bit: bảng engine/nt_wow_tab.c và overrides trong nt_wow.c với tên @N trong thư viện nhập i686 của mingw-w64.

Hàm stdcall tự dọn ngăn xếp, nên lệch một ô là chương trình 32 bit sập ở chỗ khác hẳn. Chạy trong container (cần i686-w64-mingw32-nm).
"""
import concurrent.futures as cf, os, re, subprocess, sys
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__))); LIB = "/usr/i686-w64-mingw32/lib"
EXTRA = dict(S=2, T=2, U=2, I=2, C=2, A=1, W=1, N=3, O=3, J=1, X=3, Z=3)

def size(sig):
    """Số byte tham số, None nếu không tính được (struct theo giá trị, tham số thay đổi)."""
    n = 0; i = 2 + EXTRA.get(sig[1], 0)
    while i < len(sig):
        ch = sig[i]; i += 1
        if ch == "@": break
        if ch in "Gv!": return None
        if ch == "B": n += 4 * int(sig[i], 36); i += 1; continue
        n += 8 if ch in "qd" else 4; i += EXTRA.get(ch, 0)
    return n

def names(lib):
    return set(re.findall(r" T _(\w+)@(\d+)", subprocess.run(["i686-w64-mingw32-nm", os.path.join(LIB, lib)], capture_output=True, text=True).stdout))

def main():
    text = open(os.path.join(ROOT, "engine/nt_wow_tab.c"), encoding="utf8").read(); a = text.index("wow_sigs[]"); have = {}
    for n, s in re.findall(r'"(\w+) ([^"\\]+)\\0"', text[a:]): have[n] = s
    wow = open(os.path.join(ROOT, "engine/nt_wow.c"), encoding="utf8").read()
    block = wow.split("} overrides[] = {", 1)[1].split("};", 1)[0]
    overrides = re.findall(r'\{\s*"(\w+)"\s*,\s*"(\w+)"\s*\}', block)
    if not overrides or [n for n, _ in overrides] != sorted({n for n, _ in overrides}):
        raise ValueError("Bảng overrides phải được sắp theo tên và không trùng")
    have.update(overrides)
    have.update(re.findall(r'\{\s*"(\w+)"\s*,\s*"(\w+)"\s*\}', wow.split("} nt_overrides[] = {", 1)[1].split("};", 1)[0])) # tra trước bảng trên
    with cf.ThreadPoolExecutor(6) as ex: real = set().union(*ex.map(names, sorted(f for f in os.listdir(LIB) if f.endswith(".a"))))
    want = {}
    for n, b in real: want.setdefault(n, set()).add(int(b))
    same = skip = 0; bad = []
    for n, b in sorted(want.items()):
        if n not in have: continue
        s = have[n]; z = size(s) if s[0] == "s" else -1
        if z is None: skip += 1
        elif z in b or (z < 0 and b == {0}): same += 1 # cdecl và @0: gọi như nhau
        else: bad.append(f"{n}: engine {'cdecl' if z < 0 else z}, Windows {'/'.join(map(str, sorted(b)))}  ({s})")
    print("\n".join(bad)); print(f"{same} khớp, {len(bad)} lệch, {skip} không tính được, {len(want) - same - len(bad) - skip} hàm engine chưa có chữ ký"); return bool(bad)
if __name__ == "__main__": sys.exit(main())
