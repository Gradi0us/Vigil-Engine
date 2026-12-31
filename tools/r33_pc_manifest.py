"""Offline, read-only verification of the three HoYoPlay package lists.

These checksums detect local corruption only. They cannot authenticate files.
Do not follow links, write into the game or collect account data.
"""
import argparse
from collections import Counter
import hashlib
import json
import os
from pathlib import Path
import stat
import time

if __package__:
    from .verify_otg_manifest import entries
else:
    from verify_otg_manifest import entries

LISTS = ("pkg_version", "Audio_English(US)_pkg_version", "beyond_pkg_version")


def checked(root, name):
    loc = root
    for part in name.split("/"):
        if not part or ":" in part or part in (".", "..") or "\\" in part or part.endswith((".", " ")):
            raise ValueError("unsafe path")
        loc = loc / part
        s = loc.lstat()
        if stat.S_ISLNK(s.st_mode) or getattr(s, "st_file_attributes", 0) & stat.FILE_ATTRIBUTE_REPARSE_POINT:
            raise ValueError("linked file or directory")
    if not stat.S_ISREG(s.st_mode):
        raise ValueError("expected regular file")
    return loc


def inventory(root):
    seen = set()
    items = []
    manifests = {}
    for label in LISTS:
        data = checked(root, label).read_bytes()
        manifests[label] = hashlib.sha256(data).hexdigest()
        for name, (size, digest) in entries(data).items():
            key = name.casefold()
            if key in seen:
                raise ValueError("ambiguous duplicate")
            seen.add(key)
            items.append((label, name, size, digest))
    return items, manifests


def check_file(root, name, size, expected):
    try:
        file = checked(root, name)
        with file.open("rb") as source:
            start = os.fstat(source.fileno())
            if start.st_size != size:
                return "size_mismatch"
            checksum = hashlib.md5(usedforsecurity=False)
            for block in iter(lambda: source.read(4 << 20), b""):
                checksum.update(block)
            now = file.stat()
        if (now.st_mtime_ns, now.st_size, now.st_ino) != (start.st_mtime_ns, start.st_size, start.st_ino):
            return "changed"
        return "matched" if checksum.hexdigest() == expected else "digest_mismatch"
    except FileNotFoundError:
        return "missing"
    except (ValueError, OSError):
        return "unavailable"


def run(root, dest):
    root = root.resolve(strict=True)
    if dest.resolve().is_relative_to(root):
        raise ValueError("output must be outside game")
    items, manifests = inventory(root)
    dest.mkdir(exist_ok=False, parents=True)
    start = time.monotonic()
    stats = {k: Counter() for k in LISTS}
    totals = Counter()
    report = dict(manifests=manifests, expected_files=len(items),
                  expected_bytes=sum(row[2] for row in items), groups=stats, totals=totals,
                  matched_bytes=0, finished=False, ok=False)

    def flush():
        report["elapsed_s"] = round(time.monotonic() - start, 2)
        temp = dest / "progress.tmp"
        temp.write_text(json.dumps(report, indent=2), encoding="utf8")
        temp.replace(dest / "summary.json")

    flush()
    then = start
    for label, name, size, digest in items:
        result = check_file(root, name, size, digest)
        stats[label][result] += 1
        totals[result] += 1
        if result == "matched":
            report["matched_bytes"] += size
        if time.monotonic() - then > 5:
            flush()
            then = time.monotonic()
    report["same_manifests"] = inventory(root)[1] == manifests
    report["finished"] = True
    report["ok"] = report["same_manifests"] and totals["matched"] == len(items)
    flush()
    return report


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path)
    parser.add_argument("out", type=Path)
    args = parser.parse_args()
    print(json.dumps(run(args.root, args.out)))
