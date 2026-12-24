#!/usr/bin/env python3
"""So số hàm Windows engine đã có với Wine, trên cùng danh sách hàm của tools/dophu.py.

Wine tính theo các tệp .spec (danh sách hàm mỗi DLL xuất ra, dòng "stub" là chưa có), hàm nối sang DLL khác thì theo tới cùng.
Phần C của Wine có những hàm chỉ ghi "stub" rồi trả về: đếm riêng nếu thư mục có cả tệp .c. Chỉ đọc để đếm.

  python3 tools/so_wine.py THU_MUC_WINE [--c]
"""
import os, re, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import dophu

def spec(path):
    out = {}
    for l in open(path, encoding="utf-8", errors="replace"):
        l = l.split("#")[0].strip()
        m = re.match(r"(?:\d+|@)\s+(stdcall|cdecl|varargs|stub|extern|pascal|equate|variable|fastcall|thiscall)\s+(.*)", l)
        if not m: continue
        kind, rest = m[1], m[2].split()
        arch = None; stub = kind == "stub"
        while rest and rest[0].startswith("-"):
            if rest[0].startswith("-arch="): arch = rest[0][6:]
            rest.pop(0)
        if not rest: continue
        if arch and ("!" in arch and "x86_64" in arch or "!" not in arch and "x86_64" not in arch and "win64" not in arch): continue
        text = " ".join(rest); name = re.match(r"[^\s(]+", text)[0]
        tail = re.sub(r"^[^\s(]+\s*(\([^)]*\))?\s*", "", text).split()
        out[name] = "stub" if stub else tail[0] if tail else name
    return out

def main():
    root, dlls = sys.argv[1], {}
    for d in os.listdir(os.path.join(root, "dlls")):
        for f in os.listdir(os.path.join(root, "dlls", d)):
            if f.endswith(".spec"): dlls[f[:-5].lower().removesuffix(".dll")] = spec(os.path.join(root, "dlls", d, f))
    hollow = {}
    if "--c" in sys.argv: # thân hàm có FIXME(... stub
        for d in os.listdir(os.path.join(root, "dlls")):
            s = set(); p = os.path.join(root, "dlls", d)
            for f in os.listdir(p):
                if not f.endswith(".c"): continue
                cur = None
                for l in open(os.path.join(p, f), encoding="utf-8", errors="replace"):
                    m = re.match(r"^[A-Za-z_].*?\b(\w+)\s*\(", l)
                    if m and not l.rstrip().endswith(";") and not l.startswith(("static", "if", "for", "while", "#")): cur = m[1]
                    if cur and re.search(r"\bFIXME\(.*stub", l, re.I): s.add(cur)
            hollow[d.lower().removesuffix(".dll")] = s
    def real(dll, name, depth=0):
        t = dlls.get(dll, {}).get(name)
        if t is None or t == "stub" or depth > 6: return None
        if "." in t: a, b = t.rsplit(".", 1); return real(a.lower(), b, depth + 1) or ((a.lower(), b) if a.lower() not in dlls else None)
        return dll, t
    win, (have, const) = dophu.windows_list(), dophu.engine_list(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    print("| Nhóm | Hàm của Windows | Vigil Engine | Wine | Cả hai có | Chỉ Vigil có |\n|---|---|---|---|---|---|")
    T = [0] * 5; E = 0
    for group, names in dophu.NHOM:
        S = [0] * 5
        for d in names.split():
            w = win.get(d, set())
            if not w: continue
            k = dophu.GOP.get(d, d); ours = {n for n in w if n in have.get(k, ()) or n in have.get(d, ())}
            theirs = set()
            for n in w:
                r = real(d, n)
                if r:
                    theirs.add(n)
                    if hollow and r[1] in hollow.get(r[0], ()): E += 1
            for i, x in enumerate((w, ours, theirs, ours & theirs, ours - theirs)): S[i] += len(x)
        T = [a + b for a, b in zip(T, S)]
        print(f"| {group} | " + " | ".join(f"{x:,}".replace(",", ".") for x in S) + " |")
    print("| **Tổng** | " + " | ".join(f"{x:,}".replace(",", ".") for x in T) + " |")
    if hollow: print(f"\nTrong số hàm của Wine ở trên, khoảng {E} hàm có thân ghi 'stub'.")
    allw = sum(1 for d in dlls.values() for v in d.values() if v != "stub")
    print(f"\nWine: {len(dlls)} module có bảng xuất, {allw} hàm đã có tên; {sum(1 for d in dlls if d.endswith('.sys'))} module .sys, {sum(1 for d in dlls if d.endswith('.drv'))} module .drv.")
    for d in ("ntoskrnl.exe", "hal", "win32u", "winevulkan"): print(d, sum(1 for v in dlls.get(d, {}).values() if v != "stub"), "/", len(dlls.get(d, {})))
if __name__ == "__main__": main()
