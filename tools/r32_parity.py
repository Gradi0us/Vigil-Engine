"""Run selected trusted Windows fixtures in separate working directories.

Only run EXEs built from reviewed test sources. Use --windows to collect
the native reference. No application install, shared guest drive or device
configuration changes. Each run uses a new output directory.
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import shlex
import subprocess
import tempfile
import time
import uuid
from zipfile import ZipFile

LIBS = ("libvigilengine.so", "libvigilrun.so")
EXIT = re.compile(r"^\[R182\] .+?\bimage=(.+?) event=exit code=([0-9a-fA-F]{8})\b", re.M)


def sha(data):
    return hashlib.sha256(data).hexdigest()


def split_case(case):
    # Accept internal single spaces, with flags kept separate and validated.
    stem, marker, rest = case.partition(" --")
    if not re.fullmatch(r"[A-Za-z][A-Za-z0-9_-]*(?: [A-Za-z0-9_][A-Za-z0-9_-]*)*", stem) or len(stem) > 63:
        raise ValueError("invalid fixture name")
    flags = (marker[1:] + rest).split(" ") if marker else []
    if not all(re.fullmatch(r"--[a-zA-Z0-9_-]+", f) for f in flags):
        raise ValueError("invalid fixture flags")
    return stem, flags


def names(cases):
    if not cases:
        raise ValueError("use EXE stems and optional --flags, e.g. 'ref724 --fl110'")
    stems = [case.replace(" ", "_").lower() for case in cases]
    if len(stems) != len(set(stems)):
        raise ValueError("duplicate case or log name")
    return list(dict.fromkeys(split_case(c)[0] + ".exe" for c in cases))


def summarize(raw, rc, exe, android):
    text = raw.decode("utf-8-sig", "replace")
    # A Unix process status only carries the low 8 bits of a Windows exit.
    # Some fixtures also run a child that exits with a test-specific status.
    exits = [(img, int(code, 16)) for img, code in EXIT.findall(text)]
    issues = []
    if rc != 0:
        issues.append("runner exit " + str(rc))
    if android and (not exits or (exits[-1][0].casefold(), exits[-1][1]) != (exe.casefold(), 0)):
        issues.append("missing or unsuccessful guest exit")
    if re.search(r"^(?:FAIL(?:ED)?\b|ERROR\b)|\b(?:failures|errors|failed)=[1-9]\d*", text, re.M):
        issues.append("guest assertion failed")
    rows = [line[:240] for line in text.splitlines() if line and not line.startswith("[")]
    return {"rc": rc, "log_sha": sha(raw), "exits": exits, "issues": issues, "rows": rows[-12:]}


def run(apk, folder, out, cases, serial, windows=False, timeout=40):
    exes = names(cases)
    if timeout < 1 or timeout > 600:
        raise ValueError("timeout must be 1 to 600 seconds")
    if not serial or serial.startswith("-"):
        raise ValueError("select a device with --serial")
    binaries = {exe: (folder / exe).read_bytes() for exe in exes}
    if "r32_pe.exe" in binaries:
        for helper in ("r32_helper.exe", "r32_plugin.dll"):
            binaries[helper] = (folder / helper).read_bytes()
    if "r40_load.exe" in binaries:
        for helper in ("r40_plain.dll", "r40_tls.dll"):
            binaries[helper] = (folder / helper).read_bytes()
    for suite in ("r33", "r36"):
        loaders = [f"{suite}_loader_{arch}.exe" for arch in ("x64", "x86")]
        selected = [exe for exe in loaders if exe in binaries]
        dll = suite + "_fixture.dll"
        if len(selected) > 1:
            raise ValueError(f"run each loader with its own matching {dll}")
        if selected:
            binaries[dll] = (folder / dll).read_bytes()
    for name, data in binaries.items():
        if data[:2] != b"MZ":
            raise ValueError("invalid executable " + name)
    report = {"apk": sha(apk.read_bytes()), "files": {}, "results": {}}
    with ZipFile(apk) as z:
        for name in LIBS:
            key = "lib/arm64-v8a/" + name
            if z.namelist().count(key) != 1:
                raise ValueError("bad APK member " + key)
            binaries[name] = z.read(key)
    report["files"] = {name: sha(data) for name, data in binaries.items()}
    out.mkdir(parents=True, exist_ok=False)
    remote = "/data/local/tmp/vigil-r32-" + uuid.uuid4().hex
    adb = ["adb", "-s", serial]

    def control(*args):
        return subprocess.check_output([*adb, *args], stderr=subprocess.STDOUT, timeout=120).decode("utf-8")

    with tempfile.TemporaryDirectory(dir=out) as scratch:
        for name, data in binaries.items():
            (Path(scratch) / name).write_bytes(data)
        control("shell", "mkdir", "-m", "700", remote)
        try:
            control("push", *[str(Path(scratch) / n) for n in binaries], remote + "/")
            control("shell", "chmod", "755", remote + "/libvigilrun.so")
            sums = control("shell", f"cd {remote} && sha256sum " + " ".join(shlex.quote(n) for n in binaries))
            got = {row.split(None, 1)[1]: row.split()[0] for row in sums.splitlines() if len(row.split(None, 1)) == 2}
            if got != report["files"]:
                raise ValueError("on-device SHA-256 mismatch")
            for i, case in enumerate(cases):
                stem, flags = split_case(case)
                exe = stem + ".exe"
                wd = Path(scratch) / str(i)
                wd.mkdir()
                for platform in (("windows", "vivo") if windows else ("vivo",)):
                    android = platform == "vivo"
                    key = case.replace(" ", "_") + "-" + platform
                    if android:
                        root, ipc = remote + f"/guest{i}", remote + f"/ipc{i}"
                        runner = remote + "/libvigilrun.so"
                        # Guest stdout can be written one byte at a time. Keep diagnostic
                        # stderr out of those lines and preserve the runner's exit code.
                        trace = remote + f"/trace{i}"
                        command = [*adb, "shell", "-T", f"mkdir -m 700 {root} {ipc} && cd {root} || exit 125; "
                                   f"timeout {timeout} env VIGIL_HISTORY=1 VIGIL_RUN={ipc} "
                                   f"VIGIL_SHARED_EVENTS=1 LD_LIBRARY_PATH={remote} VIGIL_CHILD={runner} "
                                   f"{runner} --root {root} {remote}/{shlex.quote(exe)} " + " ".join(flags)
                                   + f" 2>{trace}; rc=$?; cat {trace} || exit 125; exit $rc"]
                    else:
                        command = [str((Path(scratch) / exe).resolve()), *flags]
                    start = time.monotonic()
                    try:
                        p = subprocess.run(command, cwd=wd, timeout=timeout + 10,
                                           stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
                        rc, raw = p.returncode, p.stdout
                    except subprocess.TimeoutExpired as e:
                        rc, raw = 124, e.stdout or b""
                    ms = round((time.monotonic() - start) * 1000)
                    record = summarize(raw, rc, exe, android)
                    record["ms"] = ms
                    (out / (key + ".log")).write_bytes(raw)
                    report["results"][key] = record
                    (out / "results.json").write_text(json.dumps(report, indent=2), encoding="utf-8")
                    print(key, " ".join(record["issues"]) or "clean exit", *record["rows"][-1:], flush=True)
        finally:
            if re.fullmatch("/data/local/tmp/vigil-r32-[0-9a-f]{32}", remote):
                control("shell", "rm", "-rf", remote)
    return report


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--apk", type=Path, required=True)
    parser.add_argument("--serial", required=True)
    parser.add_argument("--exe-dir", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--windows", action="store_true")
    parser.add_argument("--timeout", type=int, default=40)
    parser.add_argument("cases", nargs="+")
    args = parser.parse_args()
    result = run(args.apk, args.exe_dir, args.out, args.cases, args.serial, args.windows, args.timeout)
    raise SystemExit(int(any(v["issues"] for v in result["results"].values())))
