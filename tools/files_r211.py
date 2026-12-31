"""Read-only checks of game package sizes, VC runtime files and OpenSSL path."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import shlex
import subprocess
from verify_otg_large import MANIFESTS, load_files


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--pc", type=Path, default=Path(r"C:\Program Files\HoYoPlay\games\Genshin Impact game"))
    parser.add_argument("--otg", default="/storage/FE4E-B880/genshin/games/Genshin Impact game")
    parser.add_argument("--serial")
    args = parser.parse_args()
    adb = ["adb"] + (["-s", args.serial] if args.serial else [])

    def shell(command):
        return subprocess.check_output(adb + ["shell", "-T", "cd " + shlex.quote(args.otg) + " && " + command],
                                       timeout=90).decode("utf-8")

    files = load_files(args.pc)
    raw = shell(r"find . -type f -printf '%s %p\0'")
    if not raw.endswith("\0"):
        raise ValueError("Incomplete OTG inventory")
    otg = {}
    for line in raw[:-1].split("\0"):
        size, name = line.split(" ", 1)
        name = name.removeprefix("./")
        if name in otg:
            raise ValueError("Duplicate OTG entry")
        otg[name] = int(size)
    pc = {p.relative_to(args.pc).as_posix():p.stat().st_size for p in args.pc.rglob("*") if p.is_file()}
    def mismatches(inventory):
        return sum(inventory.get(name) != item[0] for name,item in files.items())

    def vc(inventory):
        return {name for name in inventory if re.fullmatch(r"(?:msvcp|vcruntime|ucrtbase)[\w.-]*\.dll", Path(name).name, re.I)}

    def same(name):
        if name not in pc or pc[name] != otg.get(name):
            return False
        expected = hashlib.sha256((args.pc/name).read_bytes()).hexdigest()
        return shell("sha256sum " + shlex.quote("./"+name)).split()[0] == expected

    manifest = {name:same(name) for name in MANIFESTS}
    dll = sorted(vc(pc) | vc(otg))
    report = dict(manifests_sha256_equal=manifest, package_entries=len(files),
                  pc_size_mismatches=mismatches(pc), otg_size_mismatches=mismatches(otg),
                  vc_dll=[dict(name=Path(n).name, equal_sha256=same(n)) for n in dll],
                  pc_ssl_config_present=Path(r"C:\ssl\openssl.cnf").is_file())
    print(json.dumps(report, indent=2))
    return int(not all(manifest.values()) or mismatches(pc) or mismatches(otg) or
               any(not d["equal_sha256"] for d in report["vc_dll"]))


if __name__ == "__main__":
    raise SystemExit(main())
