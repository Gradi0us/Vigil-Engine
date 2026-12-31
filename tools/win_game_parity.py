"""Compare Win32 game API resolution in Windows and a Vigil APK.

Only queries function names and ordinals from a fixed set of Windows SDK import libraries.
Runs the same locally built x86/x64 probes on Windows and Android. Never calls
the resolved functions. A match measures loader coverage, not implementation.
"""
import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path
import platform
import re
import shutil
import struct
import subprocess
import tempfile
import uuid
import zipfile

ROOT = Path(__file__).resolve().parents[1]
GROUPS = {
    "Direct3D": "ddraw d3d9 d3d10 d3d10_1 d3d11 d3d12 d3dcompiler dxgi dxcore",
    "OpenGL": "opengl32 glu32",
    "2D": "d2d1 dwrite msimg32 gdiplus dwmapi",
    "Input": "xinput xinput9_1_0 dinput8 hid",
    "Audio": "winmm dsound avrt xaudio2 xaudio2_8 msacm32",
    "Media": "mfplat mf mfreadwrite mfplay dxva2",
    "Window": "user32 gdi32 comdlg32 uxtheme imm32",
    "Core": "kernel32 version ole32 oleaut32 shell32 shlwapi shcore",
    "Network": "ws2_32 winhttp wininet",
}
LIBS = ("libvigilengine.so", "libvigilrun.so")


def sha(data):
    return hashlib.sha256(data).hexdigest()


def sdk_imports(data, bits):
    """Return public code imports from COFF short-import members, excluding data."""
    if data[:8] != b"!<arch>\n":
        raise ValueError("expected a COFF archive")
    cursor = 8
    while cursor < len(data):
        head = data[cursor:cursor+60]
        if len(head) != 60 or head[-2:] != b"\x60\n":
            raise ValueError("truncated archive member")
        size = int(head[48:58])
        cursor += 60
        obj = data[cursor:cursor + size]
        if size < 0 or len(obj) != size:
            raise ValueError("invalid member size")
        cursor += size + (size & 1)
        if obj[:4] != b"\0\0\xff\xff" or len(obj) < 20:
            continue
        version, machine, _, length, ordinal, flags = struct.unpack_from("<HHIIHH", obj, 4)
        mode = (flags >> 2) & 7
        if version != 0 or flags & 3:
            continue
        if machine != {32: 0x14c, 64: 0x8664}[bits] or length != len(obj)-20:
            raise ValueError("wrong SDK architecture or short import size")
        parts = obj[20:].decode("ascii").split("\0")
        symbol, dll = parts[:2]
        if mode == 0:
            if not 1 <= ordinal <= 65535:
                raise ValueError("invalid ordinal")
            symbol = "#" + str(ordinal)
        if mode in (2, 3):
            symbol = re.sub(r"^[_@?]", "", symbol)
        if mode == 3:
            symbol = symbol.split("@")[0]
        if mode == 4:
            symbol = parts[2]
        if mode > 4:
            raise ValueError("unknown name mode")
        if re.fullmatch(r"[a-zA-Z0-9_.-]+\.dll", dll, re.I) and re.fullmatch(r"(?:[A-Za-z_]\w*|#[1-9]\d{0,4})", symbol, re.ASCII):
            yield dll.lower(), symbol


def sdk_entries(sdk, bits):
    found = {}
    skipped = []
    for group, names in GROUPS.items():
        for name in names.split():
            data = (sdk / (name + ".lib")).read_bytes()
            rows = set(sdk_imports(data, bits))
            if not rows:
                skipped.append(name)
            for item in rows:
                found.setdefault(item, group)
    if not found:
        raise ValueError("SDK import list is empty")
    return [(dll, name, found[dll, name]) for dll, name in sorted(found)], skipped


def parse(log, entries, bits):
    lines = iter(l for l in log.splitlines() if l.startswith("VGP1 "))
    def require(value):
        line = next(lines, "")
        if line != value:
            raise ValueError(f"expected {value}, got {line[:100]}")
    require(f"VGP1 BEGIN {bits} {len(entries)}")
    pos, states, modules = 0, [], {}
    while pos < len(entries):
        dll = entries[pos][0]
        m = re.fullmatch(r"VGP1 LIB (\S+) ([01]) (\d+) ([01])", next(lines, ""))
        if not m or m[1] != dll or dll in modules:
            raise ValueError("unexpected DLL or repeated record")
        if m[4] == "1":
            raise ValueError("unknown symbol was accepted in "+dll)
        modules[dll] = dict(loaded=m[2] == "1", error=int(m[3]))
        first = pos
        while pos < len(entries) and entries[pos][0] == dll:
            word = re.fullmatch(r"VGP1 MAP (\d+) ([01]{1,80})", next(lines, ""))
            if not word or int(word[1]) != pos:
                raise ValueError("truncated symbol map in "+dll)
            pos += len(word[2])
            if pos > len(entries) or entries[pos-1][0] != dll:
                raise ValueError("overlapping symbols")
            if not modules[dll]["loaded"] and "1" in word[2]:
                raise ValueError("unloaded DLL reported functions")
            states.extend(b == "1" for b in word[2])
        require(f"VGP1 DONE {first} {pos}")
    require(f"VGP1 END {pos}")
    if next(lines, None) is not None:
        raise ValueError("duplicate report")
    return states, modules


def compare(entries, windows, android):
    if len(windows) != len(entries) or len(android) != len(entries):
        raise ValueError("symbol count mismatch")
    counts, dlls, missing, extra = {}, {}, {}, {}
    for (dll, name, group), w, a in zip(entries, windows, android):
        for rows, key in ((counts, group), (dlls, dll)):
            row = rows.setdefault(key, Counter(sdk=0, windows=0, both=0, missing=0, only_vigil=0))
            row.update(sdk=1, windows=int(w), both=int(w and a), missing=int(w and not a), only_vigil=int(a and not w))
        if w and not a:
            missing.setdefault(dll, []).append(name)
        if a and not w:
            extra.setdefault(dll, []).append(name)
    return dict(groups=counts, dlls=dlls, missing=missing, only_vigil=extra,
                totals=sum(counts.values(), Counter()))


def build(vc, folder, bits, name, source):
    arch = "x64" if bits == 64 else "x86"
    # Only fixed arguments and trusted SDK/compiler paths are used.
    batch = folder / "build.cmd"
    batch.write_text(
        f'@echo off\r\ncall "{vc}" {arch} >nul || exit /b 1\r\n'
        f'cl /nologo /W4 /WX /O2 /MT /utf-8 /I. /Fe:{name}.exe "{source}"\r\n'
        'exit /b %errorlevel%\r\n', encoding="ascii", newline="")
    result = subprocess.run(["cmd.exe", "/d", "/c", "build.cmd"], cwd=folder, stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT, timeout=90)
    if result.returncode:
        raise RuntimeError(result.stdout.decode(errors="replace")[-1300:])
    return folder / (name + ".exe")


def execute(adb, apk, files, folder, timeout=65):
    """Use fresh private test roots on the device. Never install or start the app."""
    def control(*args):
        return subprocess.check_output([*adb, *args], stderr=subprocess.STDOUT, timeout=90).decode("utf-8", "replace")
    remote = "/data/local/tmp/vigil-parity-" + uuid.uuid4().hex
    with zipfile.ZipFile(apk) as archive:
        for lib in LIBS:
            name = "lib/arm64-v8a/" + lib
            if archive.namelist().count(name) != 1:
                raise ValueError("unexpected library entry "+lib)
            (folder/lib).write_bytes(archive.read(name))
    paths = [folder/n for n in LIBS] + list(files)
    if any(not re.fullmatch(r"[a-zA-Z0-9_]+[.](?:so|exe)", f.name) for f in paths):
        raise ValueError("probe filename")
    hashes = {f.name:sha(f.read_bytes()) for f in paths}
    if len(hashes) != len(paths):
        raise ValueError("duplicate file")
    outputs = {}
    control("shell", "mkdir", "-m", "700", remote)
    try:
        control("push", *map(str, paths), remote+"/")
        control("shell", "chmod", "755", remote+"/libvigilrun.so")
        checks = control("shell", f"cd {remote} && sha256sum " + " ".join(hashes))
        rows = [line.split() for line in checks.splitlines()]
        if len(rows) != len(hashes) or {key:d for d,key in rows} != hashes:
            raise ValueError("APK or probe digest differs")
        for f in files:
            home = remote + "/" + f.stem
            ipc = home + "-run"
            control("shell", "mkdir", "-m", "700", home, ipc)
            command = (f"cd {home} && timeout {timeout} env LD_LIBRARY_PATH={remote} "
                       f"VIGIL_CHILD={remote}/libvigilrun.so VIGIL_RUN={ipc} VIGIL_SHARED_EVENTS=1 VIGIL_HISTORY=1 "
                       f"{remote}/libvigilrun.so --root {home} {remote}/{f.name}")
            for target, cmd in (("windows", [str(f.resolve())]), ("android", [*adb, "shell", command])):
                host = folder / ("host-" + f.stem)
                host.mkdir(exist_ok=True)
                proc = subprocess.run(cmd, cwd=host, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=timeout+10)
                (folder / f"{f.stem}-{target}.log").write_bytes(proc.stdout)
                outputs[f.stem, target] = (proc.returncode, proc.stdout.decode("utf-8", "replace"))
    finally:
        control("shell", "rm", "-rf", remote)
    return hashes, outputs


def valid_exit(log, image):
    exits = [s for s in log.splitlines() if s.startswith("[R182] ") and "event=exit " in s]
    return len(exits) == 1 and bool(re.search(
        rf"\bimage={re.escape(image)} event=exit code=00000000(?:\s|$)", exits[0]))


def run(args):
    out = args.out.resolve()
    out.mkdir(parents=True, exist_ok=False)
    vc = args.vcvars.resolve()
    adb = ["adb", "-s", args.serial]
    info = dict(windows=platform.version(), sdk=args.sdk.name, apk=sha(args.apk.read_bytes()), architectures={})
    files = []
    with tempfile.TemporaryDirectory() as tmp:
        for bits in (32,64):
            arch = "x64" if bits == 64 else "x86"
            entries, skipped = sdk_entries(args.sdk / "um" / arch, bits)
            build_dir = Path(tmp)/arch
            build_dir.mkdir()
            (build_dir/"game_imports.inc").write_text("".join(
                f'{{"{dll}","{sym}"}},\n' for dll,sym,_ in entries), encoding="ascii")
            f = build(vc, build_dir, bits, f"gameapi{bits}", ROOT/"engine/guest/parity_symbols.c")
            files.append(Path(shutil.copy2(f, out)))
            (out/f"entries{bits}.json").write_text(json.dumps(entries),encoding="ascii")
            info["architectures"][arch] = dict(skipped_libraries=skipped, entries_sha256=sha((out/f"entries{bits}.json").read_bytes()))
        info['files'], outputs = execute(adb, args.apk, files, out)
        for bits in (32,64):
            arch = "x64" if bits == 64 else "x86"
            entries = json.loads((out/f"entries{bits}.json").read_text())
            row = info["architectures"][arch]
            parsed = {}
            for target in ("windows","android"):
                rc, text = outputs[f"gameapi{bits}",target]
                if rc or (target == "android" and not valid_exit(text, f"gameapi{bits}.exe")):
                    raise ValueError(f"{target} {arch} abnormal exit {rc}, see log")
                parsed[target], row[target] = parse(text,entries,bits)
            row.update(compare(entries,parsed['windows'],parsed['android']))
            for kind in ("names", "ordinals"):
                idx = [i for i,t in enumerate(entries) if t[1].startswith("#") == (kind=="ordinals")]
                row[kind] = compare([entries[i] for i in idx], [parsed["windows"][i] for i in idx],
                                    [parsed["android"][i] for i in idx])["totals"]
            print(arch,dict(row['totals']),"skipped",row["skipped_libraries"])
        (out/"report.json").write_text(json.dumps(info, indent=2),encoding="utf-8")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for flag in ("apk","out","vcvars","sdk"):
        parser.add_argument("--"+flag, type=Path, required=True)
    parser.add_argument("--serial", required=True)
    run(parser.parse_args())
