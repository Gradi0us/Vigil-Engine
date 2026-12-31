"""Run compiled x64 fixtures locally and on an isolated adb test runtime."""
import argparse
import collections
import json
from pathlib import Path
import subprocess
import sys
import uuid

SUITES = {"ref19core": 380, "ref19env": 240, "ref19io": 230,
          "ref185exit": 15, "ref185fs": 105, "ref185nt": 120, "ref186env": 11,
          "ref187proc": 30, "ref187env": 130, "ref187net": 80, "ref187gpu": 145, "ref187init": 20,
          "nls1810": 71, "fls1810": 8, "env1811": 17, "drives1812": 6, "fls1813": 3, "pipe1814": 3,
          "rights1815": 7}


def parse(data):
    rows = {}
    for line in data.decode("utf-8", "replace").splitlines():
        if not line.startswith("CASE "):
            continue
        _, key, value = line.split(maxsplit=2)
        if key in rows:
            raise ValueError("Duplicate case " + key)
        rows[key] = value.strip()
    return rows


def run(args, out, expected):
    try:
        child = subprocess.run(args, capture_output=True, timeout=90)
    except subprocess.TimeoutExpired:
        return "TIMEOUT", {}
    out.write_bytes(child.stdout + child.stderr)
    if child.returncode == 124:
        return "TIMEOUT", {}
    if child.returncode:
        return "CRASH" if child.returncode < 0 or child.returncode >= 128 else "BLOCKED", {}
    rows = parse(child.stdout)
    return ("OK" if len(rows) == expected else "BLOCKED"), rows


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("output", type=Path)
    ap.add_argument("--serial", required=True)
    ap.add_argument("--runtime", type=Path, required=True)
    ap.add_argument("--keep-device-root", action="store_true",
                    help="Retain the disposable runtime only for follow-up device probes")
    args = ap.parse_args()
    out = args.output.resolve()
    out.mkdir(parents=True, exist_ok=True)
    source = Path(__file__).resolve().parents[1] / "engine" / "guest"
    for suite in SUITES:
        subprocess.run(["cl", "/nologo", "/O2", "/MT", "/EHsc", str(source / (suite+(".cpp" if suite in ("ref187gpu","ref187init") else ".c"))),
                        "/Fo"+str(out/(suite+".obj")), "/Fe"+str(out/(suite+".exe"))], check=True, cwd=out)
    adb = ["adb", "-s", args.serial]
    root = "/data/local/tmp/vigil-ref-" + uuid.uuid4().hex[:12]
    subprocess.run(adb + ["shell", "mkdir", root], check=True)
    try:
        return run_suites(args, out, adb, root)
    finally:
        if args.keep_device_root:
            print("Device test directory", root)
        else:
            # Only this invocation's freshly generated and created UUID root.
            subprocess.run(adb + ["shell", "rm", "-r", "--", root], check=True)


def run_suites(args, out, adb, root):
    for name in ["libvigilengine.so", "libvigilrun.so"]:
        subprocess.run(adb + ["push", str(args.runtime / name), root + "/"], check=True)
    subprocess.run(adb + ["shell", "chmod", "755", root+"/libvigilrun.so"], check=True)
    results = {}
    failed = False
    for suite, expected in SUITES.items():
        exe = out / (suite + ".exe")
        status, baseline = run([str(exe)], out/(suite+"-windows.log"), expected)
        if status != "OK":
            raise RuntimeError(f"{suite}: Windows {status}, {len(baseline)} of {expected}")
        subprocess.run(adb + ["push", str(exe), root + "/"], check=True)
        for profile in ["standard", "full"]:
            label = suite + "-" + profile
            prefix = root + "/" + label
            extra = ("VIGIL_SHARED_EVENTS=1 VIGIL_HID_REPORTS=1 "
                     "'VIGIL_OPT=he.driver=1;he.dichvu=1;ban.chung=1'") if profile == "full" else ""
            cmd = (f"mkdir -m 700 {prefix}/c {prefix}/ipc && cd {prefix}/c && timeout 75 env "
                   f"VIGIL_RUN={prefix}/ipc LD_LIBRARY_PATH={root} "
                   f"VIGIL_CHILD={root}/libvigilrun.so {extra} {root}/libvigilrun.so "
                   f"--root {prefix}/c {root}/{exe.name}")
            subprocess.run(adb + ["shell", "mkdir", "-m", "700", prefix], check=True, timeout=40)
            try:
                state, actual = run(adb + ["shell", "-T", cmd], out/(label+".log"), expected)
            finally:
                # --keep-device-root retains reusable binaries, never per-probe IPC state.
                subprocess.run(adb + ["shell", "rm", "-r", "--", prefix], check=True, timeout=40)
            cases = {}
            for key, value in baseline.items():
                result = state if state != "OK" else (
                    "MISSING" if key not in actual else "PASS" if value == actual[key] else "MISMATCH")
                cases[key] = dict(windows=value, vigil=actual.get(key), result=result)
            counts = dict(collections.Counter(x["result"] for x in cases.values()))
            print(label, counts, flush=True)
            failed |= counts.get("PASS", 0) != expected
            results[label] = dict(counts=counts, cases=cases)
            (out/"comparison.json").write_text(json.dumps(results, indent=2), encoding="utf8")
    return int(failed)


if __name__ == "__main__":
    sys.exit(main())
