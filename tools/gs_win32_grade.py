"""Offline grading of paired Windows/Vivo guest probes. Never runs an EXE.

python -B tools/gs_win32_grade.py ../docs/R1818/r31-675/driver675/S7gs --suite core
python -B tools/gs_win32_grade.py RUN --suite full --platform both --apk BUILD.apk
python -B tools/gs_win32_grade.py RUN --suite expanded --platform both --apk BUILD.apk
python -B tools/gs_win32_grade.py RUN --suite extended --platform both --apk BUILD.apk
python -B tools/gs_win32_grade.py RUN --suite startup --platform both --apk BUILD.apk
python -B tools/gs_win32_grade.py RUN --suite more --platform both --apk BUILD.apk
python -B tools/gs_win32_grade.py RUN --suite storage --platform both --apk BUILD.apk
python -B tools/gs_win32_grade.py RUN --suite combined --platform both --apk BUILD.apk

RUN/results.json uses files[exe], results[stem-platform].{rc,log_sha} and
RUN/stem-platform.log. EXEs default to RUN's parent. Vivo also checks the
recorded APK and its two packaged library digests, not mutable extracted copies.
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import struct
import zipfile

# Pin counts to the reviewed Windows runs. Do not infer them from the candidate.
CORE = {
    "gsloader": ("GSLOADER bits={bits} checks={n} failures=0", 72, 83),
    "client_gsenv": ("gsenv bits={bits} checks={n} failed=0", 70, 70),
    "gsdisplay": ("GSDISPLAY checks={n} failed=0", 32, 32),
    "gsreg": ("GSREG checks={n} failed=0", 118, 118),
    "gsquery": ("GSQUERY bits={bits} checks={n} failures=0", 240, 300),
}
EXTRA = {
    "gswait": ("PASS gswait bits={bits} cycles=24 checks={n} errors=0", 784, 784),
    "gstime": ("gstime checks={n} errors=0", 188, 188),
    "gsloop": ("gsloop bits={bits} checks={n} errors=0", 111, 111),
    "gsnls": ("gsnls arch={bits} checks={n} failed=0", 167, 167),
}
FULL = {**CORE, **EXTRA}
EXPANDED = {
    **FULL,
    "gsnumeric": ("gsnumeric arch={bits} checks={n} failed=0", 1008, 1008),
}
MORE = {
    "gspath": ("gspath arch={bits} checks={n} failed=0", 95, 95),
    "gsnetevents": ("gsnetevents bits={bits} checks={n} errors=0", 339, 339),
    "gsipc": ("PASS gsipc bits={bits} rounds=4 checks={n} errors=0", 68, 68),
}
EXTENDED = {**EXPANDED, **MORE}
STARTUP = {
    **EXTENDED,
    "gsenvvar": ("gsenvvar bits={bits} checks={n} errors=0", 248, 248),
    "gsthreadinfo": ("GSTHREADINFO bits={bits} checks={n} failures=0", 212, 212),
}
STORAGE = {
    "gsclocks": ("gsclocks checks={n} errors=0", 73, 73),
    "gsvolume": ("QA GSVOLUME checks={n} errors=0", 74, 74),
}
SUITES = {"core": CORE, "full": FULL, "expanded": EXPANDED, "more": MORE,
          "extended": EXTENDED, "startup": STARTUP, "storage": STORAGE,
          "combined": {**STARTUP, **STORAGE}}
IPC_EXIT = re.compile(
    r"\[R182\] (?:ms=[0-9]+ )?pid=([1-9][0-9]*) ppid=([1-9][0-9]*) "
    r"(?:tid=[0-9]+ )?role=app image=(worker ipc\.exe|gsipc(?:32|64)\.exe) "
    r"event=exit code=00000000")
CRASH = re.compile(
    r"event=unhandled\b|\bunhandled (?:exception|fault)\b|"
    r"^vigil:\s*(?:ngoại lệ|đóng tiến trình quá|.*\bc0000005\b)|"
    r"\b(?:SIGSEGV|SIGABRT|stack overflow|segmentation fault)\b", re.I | re.M)
SUMMARY = re.compile(r"^(?:(?:PASS |FAIL )?gs\w+|QA GSVOLUME)\s+.*\bchecks=", re.I)
LIBS = ("libvigilengine.so", "libvigilrun.so")


def sha(stream):
    digest = hashlib.sha256()
    for block in iter(lambda: stream.read(1024 * 1024), b""):
        digest.update(block)
    return digest.hexdigest()


def check_apk(path, manifest):
    with path.open("rb") as stream:
        if sha(stream) != manifest.get("apk"):
            return ["APK SHA-256 mismatch"]
        with zipfile.ZipFile(stream) as apk:
            errors = []
            for name in LIBS:
                entry = "lib/arm64-v8a/" + name
                if apk.namelist().count(entry) != 1:
                    errors.append(name + " missing or duplicated in APK")
                    continue
                with apk.open(entry) as lib:
                    if sha(lib) != manifest["files"].get(name):
                        errors.append(name + " SHA-256 mismatch")
            return errors


def check_exe(path, expected_sha, bits):
    errors = []
    with path.open("rb") as exe:
        if sha(exe) != expected_sha:
            errors.append("EXE SHA-256 mismatch")
        exe.seek(0)
        dos = exe.read(64)
        if len(dos) < 64 or dos[:2] != b"MZ":
            return errors + ["invalid DOS header"]
        exe.seek(struct.unpack_from("<I", dos, 60)[0])
        machine = 0x14c if bits == 32 else 0x8664
        if exe.read(6) != b"PE\0\0" + struct.pack("<H", machine):
            errors.append(f"expected {bits}-bit x86 PE")
    return errors


def valid_ipc_exits(exits, exe):
    # gsipc copies itself to "worker ipc.exe" and waits for it before exiting.
    if len(exits) != 2:
        return False
    worker, parent = (IPC_EXIT.fullmatch(line) for line in exits)
    if not worker or not parent:
        return False
    child_pid, child_ppid, child_image = worker.groups()
    pid, ppid, image = parent.groups()
    return (child_image == "worker ipc.exe" and image == exe
            and child_ppid == pid and len({child_pid, pid, ppid}) == 3)


def check_log(raw, record, expected, exe, platform):
    errors = []
    rc = record.get("rc")
    if type(rc) is not int or rc != 0:
        errors.append(f"rc={rc!r}")
    if hashlib.sha256(raw).hexdigest() != record.get("log_sha"):
        errors.append("log SHA-256 mismatch")
    text = raw.decode("utf-8-sig", errors="replace")
    lines = [line.strip() for line in text.splitlines()]
    summaries = [line for line in lines if SUMMARY.match(line)]
    if summaries != [expected]:
        errors.append(f"expected one '{expected}', got {summaries[:2]!r}")
    if exe in ("gsclocks32.exe", "gsclocks64.exe"):
        if [s for s in lines if s.startswith("gsclocks bits=")] != [f"gsclocks bits={exe[-6:-4]}"]:
            errors.append("missing or wrong clock architecture")
    if any(line.startswith(("FAIL ", "ERROR ")) for line in lines):
        errors.append("explicit failure marker")
    if CRASH.search(text):
        errors.append("crash or forced termination")
    if platform == "vivo":
        exits = [line for line in lines if line.startswith("[R182] ") and re.search(r"\bevent=exit\b", line)]
        if exe in ("gsipc32.exe", "gsipc64.exe"):
            if not valid_ipc_exits(exits, exe):
                errors.append("expected successful IPC worker then parent exits with linked PIDs")
        elif len(exits) != 1 or not re.search(
                rf"\bimage={re.escape(exe)} event=exit code=00000000(?:\s|$)", exits[0]):
            errors.append("missing, duplicate or failed guest exit")
    return errors


def grade(run, platform="vivo", suite="auto", bin_dir=None, apk=None):
    manifest = json.loads((run / "results.json").read_text(encoding="utf-8-sig"))
    if not isinstance(manifest, dict) or not all(
            isinstance(manifest.get(key), dict) for key in ("files", "results")):
        raise ValueError("invalid results.json, expected files and results objects")
    files, results = manifest["files"], manifest["results"]
    platforms = ("windows", "vivo") if platform == "both" else (platform,)
    if suite == "auto":
        keys = (*files, *results)
        if any(k.startswith(tuple(MORE)) for k in keys):
            suite = "extended" if any(k.startswith(tuple(EXPANDED)) for k in keys) else "more"
        elif any(k.startswith("gsnumeric") for k in keys):
            suite = "expanded"
        else:
            suite = "full" if any(k.startswith(tuple(EXTRA)) for k in keys) else "core"
    if suite not in SUITES:
        raise ValueError(f"unknown suite: {suite}")
    common = []
    if "vivo" in platforms:
        if apk is None:
            tag = re.match(r"S\d+", run.name, re.I)
            if not tag:
                raise ValueError("specify --apk for this run name")
            apk = run.parent / (tag[0] + ".apk")
        try:
            common = check_apk(apk, manifest)
        except (OSError, zipfile.BadZipFile, RuntimeError) as exc:
            common = [f"APK: {exc}"]
    grades = {}
    profiles = SUITES[suite]
    for base, (template, x86, x64) in profiles.items():
        for bits, count in ((32, x86), (64, x64)):
            stem = base if base == "client_gsenv" and bits == 64 else base + str(bits)
            name = stem + ".exe"
            expected = template.format(bits=bits, n=count)
            try:
                binary = check_exe((bin_dir or run.parent) / name, files.get(name), bits)
            except OSError as exc:
                binary = [str(exc)]
            for target in platforms:
                key = stem + "-" + target
                issues = binary + (common if target == "vivo" else [])
                record = results.get(key)
                if not isinstance(record, dict):
                    issues.append("missing result")
                else:
                    try:
                        raw = (run / (key + ".log")).read_bytes()
                        issues.extend(check_log(raw, record, expected, name, target))
                    except OSError as exc:
                        issues.append(str(exc))
                grades[key] = issues
    return grades


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("run", type=Path)
    parser.add_argument("--platform", choices=("windows", "vivo", "both"), default="vivo")
    parser.add_argument("--suite", choices=(*SUITES, "auto"), default="auto",
                        help="core=10, full=18, expanded=20, more=6, extended=26 (expanded + more). "
                             "Use --suite startup for 30 (extended + environment variables and thread info). "
                             "Use storage for the four clock and volume probes, combined for all 34. "
                             "Auto detects legacy suites only. Pin a suite to require coverage.")
    parser.add_argument("--bin-dir", type=Path)
    parser.add_argument("--apk", type=Path)
    args = parser.parse_args()
    try:
        grades = grade(**vars(args))
    except (ValueError, OSError) as exc:
        parser.error(str(exc))
    for key, errors in grades.items():
        print("FAIL" if errors else "PASS", key, ", ".join(errors))
    passed = sum(not errors for errors in grades.values())
    print(f"{passed}/{len(grades)} passed")
    return int(passed != len(grades))


if __name__ == "__main__":
    raise SystemExit(main())
