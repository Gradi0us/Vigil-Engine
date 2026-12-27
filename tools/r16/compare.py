"""Windows / Android comparison. Only the read-only probe runs on Windows."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import secrets
import subprocess
import tempfile
import zipfile

HERE = Path(__file__).resolve().parent
GUEST = HERE.parents[1] / "engine/build/guest"


def digest(p):
    return hashlib.sha256(p.read_bytes()).hexdigest()


def fields(text):
    return dict(line.split("=", 1) for line in text.splitlines()
                if re.match(r"^[a-z0-9_]+=", line))


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--apk", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--serial")
    parser.add_argument("--wdk", type=Path, action="append", default=[])
    parser.add_argument("--repeat", type=int, choices=range(1, 11), default=3)
    parser.add_argument("--guests", action="store_true")
    args = parser.parse_args()
    args.out.mkdir(parents=True, exist_ok=False)
    adb = ["adb", "-s", args.serial] if args.serial else ["adb", "-d"]

    def call(*cmd):
        return subprocess.check_output([*adb, *cmd], timeout=120).decode("utf8", "replace").strip()

    root = "/data/local/tmp/vigil-r16-" + secrets.token_hex(10)
    results = {}
    meta = dict(apk=digest(args.apk), model=call("shell", "getprop ro.product.model"),
                page_size=call("shell", "getconf PAGE_SIZE"))
    call("shell", "mkdir", root)

    def send(path, directory):
        dest = directory + "/" + path.name
        call("push", str(path), dest)
        if call("shell", "sha256sum", dest).split()[0] != digest(path):
            raise RuntimeError("Transfer mismatch " + path.name)

    def run(name, files, enabled=False, extra=""):
        d = root + "/" + name
        call("shell", "mkdir", d)
        for f in files:
            send(f, d)
        command = (f"cd {d} && mkdir home tmp c && HOME={d}/home TMPDIR={d}/tmp "
                   f"LD_LIBRARY_PATH={root} VIGIL_SCREEN_BACKEND=headless "
                   f"VIGIL_OPT=he.driver={int(enabled)} timeout -k 3 75 "
                   f"{root}/libvigilrun.so --root {d}/c {d}/{files[0].name}{extra}")
        proc = subprocess.run([*adb, "shell", command], capture_output=True, timeout=100)
        result = dict(**meta, files={p.name: digest(p) for p in files}, code=proc.returncode,
                      stdout=proc.stdout.decode("utf8", "replace"),
                      stderr=proc.stderr.decode("utf8", "replace"))
        ok = proc.returncode == 0
        if name.startswith("probe"):
            win = subprocess.check_output([str(HERE / "probe.exe")], timeout=20).decode()
            a, b = fields(win), fields(result["stdout"])
            result["windows"] = win
            result["diff"] = {k: [a.get(k), b.get(k)] for k in sorted(a.keys() | b.keys())
                              if a.get(k) != b.get(k) and k != "driver_count"}
            ok &= (len(a) == len(b) == 91 and "PROBE_COMPLETE" in win and "PROBE_COMPLETE" in result["stdout"]
                   and not result["diff"] and "driver_count" in a and "driver_count" in b
                   and all(f"{kind}_{api}_{i}" in a for i in range(14)
                           for kind in ("volume", "disk") for api in ("nt", "size"))
                   and a.get("iocp_match") == "1" and "iocp_short8" in a)
        elif name.startswith("wdk"):
            checks = ("open_scm create_service start_service open_device read_marker short_buffer "
                      "async_open async_port async_pending cancel cancel_packet cancel_once stop unloaded delete")
            ok &= "WDK PASS" in result["stdout"] and all(
                f"{check} PASS error=0" in result["stdout"].splitlines() for check in checks.split())
        elif name == "thietbi":
            m = re.search(r"thietbi: (\d+)/(\d+)", result["stdout"])
            ok &= bool(m and int(m[1]) > 0 and m[1] == m[2])
        else:
            ok &= bool(re.search(r"[1-9]\d* phép thử, 0 sai", result["stdout"]))
        result["passed"] = ok
        results[name] = ok
        (args.out / (name + ".json")).write_text(json.dumps(result, indent=2), encoding="utf8")
        print(name, "PASS" if ok else "FAIL", result.get("diff", ""), flush=True)

    try:
        with tempfile.TemporaryDirectory() as tmp, zipfile.ZipFile(args.apk) as apk:
            for lib in ("libvigilrun.so", "libvigilengine.so"):
                path = Path(tmp) / lib
                path.write_bytes(apk.read("lib/arm64-v8a/" + lib))
                meta[lib] = digest(path)
                send(path, root)
        call("shell", "chmod", "700", root + "/libvigilrun.so")
        for i, directory in enumerate(args.wdk):
            run(f"wdk{i}", [directory / "vgwdk.exe", directory / "vgwdk.sys"], True, " --vigil-lab")
        for i in range(args.repeat):
            run(f"probe{i}", [HERE / "probe.exe"])
        if args.guests:
            run("thietbi", [GUEST / "thietbi.exe"])
            run("kmdf", [GUEST / f for f in ("kmdf.exe", "kmdf.sys", "kmdf9.sys")], True)
            run("driver", [GUEST / f for f in ("driver.exe", "mau.sys", "thieu.sys")], True)
            run("off", [GUEST / "driver.exe"], False, " tat")
            run("services", [GUEST / "dichvu.exe"])
    finally:
        call("shell", "rm", "-rf", root)
    return 0 if results and all(results.values()) else 1


if __name__ == "__main__":
    raise SystemExit(main())
