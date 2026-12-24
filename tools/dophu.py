#!/usr/bin/env python3
"""Đếm hàm Windows mà engine đã có và còn thiếu, theo từng DLL.

Danh sách của Windows lấy từ thư viện nhập của mingw-w64 đang cài trên máy (gói mingw-w64-x86-64-dev),
danh sách của engine lấy từ chính các bảng API trong mã nguồn, qua một chương trình C nhỏ.
"Hằng" là hàm mà thân chỉ trả về một con số: gọi được nhưng chưa làm gì.

  python3 tools/dophu.py            bảng tổng ra màn hình
  python3 tools/dophu.py --ghi DIR  thêm một tệp cho mỗi DLL, liệt kê từng hàm còn thiếu
"""
import argparse, concurrent.futures as cf, os, re, subprocess, sys, tempfile

LIB = "/usr/x86_64-w64-mingw32/lib"
NM, TOOL = "x86_64-w64-mingw32-nm", "x86_64-w64-mingw32-dlltool"
NHOM = [ # DLL mà EXE x64, nhất là game, hay nhập trực tiếp hoặc qua DXVK và VKD3D
    ("Lõi", "kernel32 ntdll advapi32 psapi version userenv powrprof wtsapi32 secur32 rpcrt4 cfgmgr32 setupapi dbghelp"),
    ("Thư viện C", "msvcrt ucrtbase"),
    ("Cửa sổ và 2D", "user32 gdi32 comctl32 comdlg32 uxtheme dwmapi imm32 msimg32 gdiplus usp10"),
    ("Vỏ và COM", "shell32 shlwapi ole32 oleaut32 propsys"),
    ("Mã hoá và mạng", "bcrypt crypt32 ncrypt ws2_32 winhttp wininet iphlpapi dnsapi mswsock"),
    ("Đồ hoạ 3D", "dxgi d3d9 d3d10 d3d10_1 d3d11 d3d12 d3dcompiler_47 opengl32 dxva2 dcomp ddraw d2d1 dwrite"),
    ("Tiếng, hình và tay cầm", "winmm dsound x3daudio1_7 avrt mmdevapi mfplat mfreadwrite mf msacm32 avifil32 quartz dinput8 xinput1_4 hid"),
]

def windows_list():
    def one(name):
        path = os.path.join(LIB, name)
        dll = subprocess.run([TOOL, "-I", path], capture_output=True, text=True).stdout.split("\n")[0].lower()
        if not dll or "lib" + dll.rsplit(".", 1)[0] + ".a" != name: return None
        out = subprocess.run([NM, path], capture_output=True, text=True).stdout
        names = {m[1] for m in re.finditer(r" [A-Z] __imp_(\S+)", out)}
        return dll.rsplit(".", 1)[0], {n for n in names if not n.startswith(("_head", "??", "?"))}
    with cf.ThreadPoolExecutor(8) as ex: got = ex.map(one, sorted(f for f in os.listdir(LIB) if f.endswith(".a")))
    return dict(g for g in got if g)

def engine_list(root):
    src = os.path.join(root, "engine")
    with tempfile.TemporaryDirectory() as t:
        c = os.path.join(t, "l.c")
        with open(c, "w") as f:
            names = re.search(r"tables\[\][^{]*\{(.*?)\}", open(os.path.join(src, "pe.c")).read(), re.S)[1] # đúng danh sách bảng mà pe.c dùng
            names = [n for n in re.findall(r"\bapi_\w+", names)]
            f.write('#include "nt_ext.h"\n' + "".join(f"extern const Api {n}[] __attribute__((weak));\n" for n in names) + "void main_report(void); void main_report(void) {}\nint main(void) { const Api *t[] = { " + ", ".join(names) + " };"
                    ' for (unsigned k = 0; k < sizeof t / sizeof *t; k++) for (const Api *a = t[k]; a && a->name; a++) printf("%s %s\\n", a->dll, a->name); }\n')
        files = [os.path.join(src, f) for f in os.listdir(src) if f.endswith(".c") and f != "main.c"] + [os.path.join(root, "core/nhip.c")]
        exe = os.path.join(t, "l")
        subprocess.run(["gcc", "-std=gnu11", "-w", "-I" + src, "-I" + os.path.join(root, "core"), "-o", exe, c, *files, "-lm", "-lpthread", "-ldl"], check=True)
        rows = subprocess.run([exe], capture_output=True, text=True, check=True).stdout.split("\n")
    have = {}
    for r in rows:
        if r: d, n = r.split(" ", 1); have.setdefault(d, set()).add(n)
    # tên khác mà pe.c tự nối: _o_X của ucrtbase là X, Zw* là Nt*, CM_* của setupapi là cfgmgr32, BCrypt* của ncrypt là bcrypt
    have["crt"] |= {"_o_" + n for n in have["crt"]}; have["ntdll"] |= {"Zw" + n[2:] for n in have["ntdll"] if n.startswith("Nt")}
    have.setdefault("setupapi", set()).update(n for n in have.get("cfgmgr32", ()) if n.startswith("CM_")); have.setdefault("ncrypt", set()).update(n for n in have.get("bcrypt", ()) if n.startswith("BCrypt"))
    have["kernel32"] |= {n for n in have.get("version", ()) if n.startswith("VerLanguageName")}
    text = "".join(open(os.path.join(src, f)).read() for f in os.listdir(src) if f.startswith("nt_") and f.endswith(".c"))
    const = set()
    for m in re.finditer(r"\b(?:F|FN|API|AW)\((\w+)\)\s*\{(?:\s*\(void\)\s*c;)?\s*return\s+[-~0-9xa-fA-Fu]+;\s*\}", text):
        const |= {m[1], m[1] + "A", m[1] + "W", re.sub(r"^(user32|gdi32)_", "", m[1])}
    for m in re.finditer(r"\bZ2?\(([^()]*)\)", text):
        parts = [p.strip().strip('"') for p in m[1].split(",")]
        for p in parts: const |= {p, p + "A", p + "W"}
    return have, const

GOP = {"msvcrt": "crt", "ucrtbase": "crt"}
def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--ghi", metavar="DIR")
    a = ap.parse_args()
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    win, (have, const) = windows_list(), engine_list(root)
    everything = set().union(*have.values())
    lines = ["| DLL | Windows có | Engine có | Trong đó chỉ trả hằng số | Còn thiếu |", "|---|---:|---:|---:|---:|"]
    total = [0, 0, 0]
    for nhom, dlls in NHOM:
        lines.append(f"| **{nhom}** | | | | |")
        for d in dlls.split():
            w = win.get(d)
            if not w: continue
            mine = have.get(GOP.get(d, d), set())
            ok = {n for n in w if n in mine or (d in ("kernel32", "ntdll") and n in everything)}
            c = {n for n in ok if n in const}; miss = sorted(w - ok, key=str.lower)
            total[0] += len(w); total[1] += len(ok); total[2] += len(c)
            lines.append(f"| {d} | {len(w)} | {len(ok)} | {len(c)} | {len(miss)} |")
            if a.ghi:
                os.makedirs(a.ghi, exist_ok=True)
                with open(os.path.join(a.ghi, d + ".md"), "w") as f:
                    f.write(f"# {d}: {len(ok)} trên {len(w)} hàm đã có\n\n")
                    if c: f.write("## Có tên nhưng mới trả về hằng số\n\n" + "".join(f"- [ ] {n}\n" for n in sorted(c, key=str.lower)) + "\n")
                    f.write("## Chưa có\n\n" + "".join(f"- [ ] {n}\n" for n in miss))
    lines.append(f"| **Tổng** | {total[0]} | {total[1]} | {total[2]} | {total[0] - total[1]} |")
    print("\n".join(lines))
if __name__ == "__main__": main()
