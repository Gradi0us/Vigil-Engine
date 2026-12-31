"""Exercise two disposable Vigil drives over ADB. No access to app data or host registry."""
import argparse
import json
from pathlib import Path
import re
import subprocess
import uuid
import zipfile
from win_game_parity import ROOT, LIBS, build, sha, valid_exit


def run(apk, vcvars, serial, out):
    out = out.resolve()
    out.mkdir(parents=True, exist_ok=False)
    with zipfile.ZipFile(apk) as archive:
        for name in LIBS:
            (out / name).write_bytes(archive.read("lib/arm64-v8a/" + name))
    probes = [build(vcvars.resolve(), out, bits, "drive%d" % bits, ROOT / "engine/guest/parity_drive.c")
              for bits in (32, 64)]
    files = probes + [out / name for name in LIBS]
    report = dict(apk=sha(apk.read_bytes()), files={p.name: sha(p.read_bytes()) for p in files}, runs=[])
    adb = ["adb", "-s", serial]

    def control(*args):
        return subprocess.check_output([*adb, *args], stderr=subprocess.STDOUT, timeout=90).decode().strip()

    area = "/data/local/tmp/vig-pc-" + uuid.uuid4().hex
    control("shell", "mkdir", "-m", "700", area)
    try:
        control("push", *map(str, files), area + "/")
        control("shell", f"cd {area} && chmod 700 libvigilrun.so && mkdir -p A/c B/c A/tmp B/tmp")
        actual = control("shell", f"cd {area} && sha256sum " + " ".join(report["files"]))
        if {n: h for h, n in map(str.split, actual.splitlines())} != report["files"]:
            raise ValueError("Uploaded files differ")
        cases = [("write", "A", 32), ("write", "B", 64), ("read", "A", 64),
                 ("read", "B", 32), ("read", "A", 32), ("read", "B", 64)]
        for mode, slot, bits in cases:
            home = area + "/" + slot
            image = f"drive{bits}.exe"
            cmd = (f"cd {area} && timeout 30 env LD_LIBRARY_PATH={area} VIGIL_CHILD={area}/libvigilrun.so "
                   f"VIGIL_HISTORY=1 HOME={home}/tmp TMPDIR={home}/tmp VIGIL_ROOT={home}/c "
                   f"VGENV_VIGIL_TEST_DRIVE=fresh-root {area}/libvigilrun.so --root {home}/c "
                   f"{area}/{image} {mode} {slot}")
            result = subprocess.run([*adb, "shell", cmd], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=50)
            log = result.stdout.decode(errors="replace")
            (out / f"{mode}{slot}{bits}.log").write_bytes(result.stdout)
            marker = 61000 + ord(slot)
            expected = f"DRIVE {mode} {slot} bits={bits} registry={marker} file={marker} OK"
            good = result.returncode == 0 and log.splitlines().count(expected) == 1 and valid_exit(log, image)
            print(mode, slot, bits, good, [line[:125] for line in log.splitlines() if line.startswith(("DRIVE", "vigil:"))])
            report["runs"].append(dict(mode=mode, slot=slot, bits=bits, success=good, rc=result.returncode, sha=sha(result.stdout)))
            (out / "results.json").write_text(json.dumps(report, indent=2), encoding="utf-8")
    finally:
        if re.fullmatch(r"/data/local/tmp/vig-pc-[0-9a-f]{32}", area):
            control("shell", "rm", "-rf", area)
    return all(row["success"] for row in report["runs"])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("apk", "vcvars", "out"):
        parser.add_argument("--" + name, required=True, type=Path)
    parser.add_argument("--serial", required=True)
    raise SystemExit(0 if run(**vars(parser.parse_args())) else 1)
