"""Read-only OTG check against installed PC game manifests. Resume via host JSON."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import shlex
import subprocess

MANIFESTS = ("pkg_version", "beyond_pkg_version", "Audio_English(US)_pkg_version")


def load_files(pc):
    files = {}
    for manifest in MANIFESTS:
        for line in (pc / manifest).read_text(encoding="utf-8-sig").splitlines():
            if not line.strip():
                continue
            item = json.loads(line)
            name = item["remoteName"].replace("\\", "/")
            size = int(item["fileSize"])
            digest = item["md5"].lower()
            if (any(p in ("", ".", "..") for p in name.split("/"))
                    or any(ord(c) < 32 for c in name) or name in files or size < 0
                    or not re.fullmatch("[a-f0-9]{32}", digest)):
                raise ValueError(f"Invalid or duplicate manifest entry {name!r}")
            files[name] = (size, digest)
    if not files:
        raise ValueError("Empty manifest")
    return files


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("reports", type=Path)
    parser.add_argument("--pc", type=Path, default=Path(r"C:\Program Files\HoYoPlay\games\Genshin Impact game"))
    parser.add_argument("--otg", default="/storage/FE4E-B880/genshin/games/Genshin Impact game")
    parser.add_argument("--serial")
    parser.add_argument("--min-battery", type=int, choices=range(1, 101), metavar="PCT")
    parser.add_argument("--limit", type=int, help="Maximum new files to hash this run")
    parser.add_argument("--dry-run", action="store_true", help="Only read PC manifests and previous results")
    parser.add_argument("--fresh", action="store_true", help="Ignore previous hashes")
    args = parser.parse_args()
    files = load_files(args.pc)
    large = {n: pair for n, pair in files.items() if pair[0] > 1024**2}
    previous = json.loads((args.reports / "otg626manifest.json").read_text(encoding="utf-8-sig"))
    print("manifest", len(files), "large", len(large), "bytes", sum(v[0] for v in large.values()),
          "historical small matches", previous["matched"], "current small", len(files)-len(large), flush=True)
    if args.dry_run:
        return 0
    if not large or (args.limit is not None and args.limit < 1):
        parser.error("No files selected")
    serial = args.serial or subprocess.check_output(["adb", "get-serialno"], text=True, timeout=15).strip()
    def shell(command):
        return subprocess.check_output(["adb", "-s", serial, "shell",
            "cd " + shlex.quote(args.otg) + " && " + command], timeout=600).decode("utf-8").splitlines()

    identity = [serial, args.otg, hashlib.sha256(json.dumps(files, sort_keys=True).encode()).hexdigest()]
    path = args.reports / "otg_large.json"
    old = json.loads(path.read_text()) if path.exists() and not args.fresh else {}
    cached = old.get("verified", {}) if old.get("identity") == identity else {}
    stats = {}
    for line in shell("find . -type f -exec stat -c '%s %Y %n' {} +"):
        size, mtime, name = line.split(" ", 2)
        stats[name.removeprefix("./")] = [int(size), int(mtime)]
    if not stats:
        raise RuntimeError("Empty OTG inventory")
    bad = {n: {"expected": size, "actual": stats.get(n, [None])[0]} for n, (size, _) in large.items()
           if stats.get(n, [None])[0] != size}
    good = {n: stats[n] for n in large if n not in bad and cached.get(n) == stats[n]}
    pending = [n for n in large if n not in bad and n not in good][:args.limit]

    def save():
        remaining = len(large) - len(good) - len(bad)
        report = dict(identity=identity, total=len(large), matched=len(good), remaining=remaining,
                      errors=bad, verified=good)
        tmp = path.with_suffix(".tmp")
        tmp.write_text(json.dumps(report))
        tmp.replace(path)
        print(f"large matches={len(good)} errors={len(bad)} pending={remaining}", flush=True)

    save()
    for i in range(0, len(pending), 8):
        if args.min_battery and i % 32 == 0:
            level = next((int(line.split(":")[1]) for line in shell("dumpsys battery")
                          if line.strip().startswith("level:")), None)
            if level is None or level <= args.min_battery:
                print(f"Paused at battery={level}, rerun to resume", flush=True)
                return 2
        batch = pending[i:i+8]
        quoted = " ".join(shlex.quote("./"+n) for n in batch)
        lines = shell('for n in ' + quoted + '; do md5sum < "$n" && stat -c "%s %Y" "$n" || exit 1; done')
        if len(lines) != 2 * len(batch):
            raise RuntimeError("Incomplete OTG batch, resume after reconnecting")
        for name, line, stamp in zip(batch, lines[::2], lines[1::2]):
            digest = line.split()[0].lower()
            if not re.fullmatch("[a-f0-9]{32}", digest) or list(map(int, stamp.split())) != stats[name]:
                raise RuntimeError(f"Unstable read for {name}")
            if digest == large[name][1]:
                good[name] = stats[name]
            else:
                bad[name] = {"expected_md5": large[name][1], "actual_md5": digest}
        save()
    return 1 if bad else 0 if len(good) == len(large) else 2


if __name__ == "__main__":
    raise SystemExit(main())
