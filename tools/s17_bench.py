"""Validate S17 Vivo captures and report guest sample medians, one directory at a time."""
import argparse
import hashlib
import json
from pathlib import Path
import re
from statistics import median
import sys


# Expected output of engine/guest/s17_{cpu,fs,media}.c in execution order.
GOLDEN = ("68c22acf", "ea5d1c65", "9d2b4f88", "57d89196", "37c1af8d")
MEDIA_CHECKS = 5757
LEGACY_MEDIA_CHECKS = 2237


def parse_guest(raw, program, bits, media_checks=MEDIA_CHECKS):
    lines = [line.strip() for line in raw.decode("utf-8-sig").splitlines()]
    exits = [line for line in lines if "event=exit" in line.split()]
    if len(exits) != 1 or not exits[0].endswith(f" image={program}.exe event=exit code=00000000"):
        raise ValueError(f"expected one successful guest exit, got {exits}")

    rows = [line for line in lines if line.startswith(("S17_CPU", "FS17", "QA MEDIA", "ERR media"))]
    if program.startswith("s17_cpu_"):
        expected = [f"S17_CPU width={bits} controls=65536 errors=0"]
        expected.extend(f"S17_CPU sample={i} iterations=1048576 hash={value} us="
                        for i, value in enumerate(GOLDEN))
        expected.append("S17_CPU DONE errors=0")
    elif program.startswith("s17_fs_"):
        expected = ["FS17 exact n=4096 sum=28672 us="] * 3 + [f"FS17 bits={bits} OK"]
    else:
        expected = [f"QA MEDIA checks={media_checks} errors=0"]

    if len(rows) != len(expected):
        raise ValueError(f"expected {len(expected)} guest rows, got {len(rows)}")
    samples = []
    for row, prefix in zip(rows, expected):
        if prefix.endswith("us="):
            match = re.fullmatch(prefix + r"([1-9][0-9]*)", row)
            if match:
                samples.append(int(match[1]))
                continue
        elif row == prefix:
            continue
        raise ValueError(f"expected {prefix!r}, got {row!r}")
    return samples


def summarize(directory, timings_only=False, *, legacy_media=False):
    media_checks = LEGACY_MEDIA_CHECKS if legacy_media else MEDIA_CHECKS
    manifest = json.loads((directory / "results.json").read_bytes())
    if not isinstance(manifest, dict) or not isinstance(manifest.get("results"), dict):
        raise ValueError("results.json is missing the results object")
    prefixes = ("s17_cpu_", "s17_fs_")
    if not timings_only:
        prefixes += ("s17_media-",)
    summary = []
    for arch, bits in (("x64", 64), ("x86", 32)):
        for prefix in prefixes:
            program = prefix + arch
            key = program + "-vivo"
            entry = manifest["results"].get(key)
            if not isinstance(entry, dict):
                raise ValueError(f"missing results entry for {key}")
            rc = entry.get("rc")
            if type(rc) is not int or rc != 0:
                raise ValueError(f"{key} invalid exit rc={rc!r}")
            raw = (directory / (key + ".log")).read_bytes()
            if hashlib.sha256(raw).hexdigest() != entry.get("log_sha"):
                raise ValueError(f"{key} log_sha mismatch")
            try:
                samples = parse_guest(raw, program, bits, media_checks)
            except ValueError as error:
                raise ValueError(f"{key} {error}") from error
            stats = (f"samples={len(samples)} median_us={median(samples)}"
                     if samples else f"checks={media_checks} errors=0")
            summary.append(f"{key} {stats}")
    return summary


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directories", type=Path, nargs="+")
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--timings-only", action="store_true",
                      help="validate only CPU and FS for captures without media probes")
    mode.add_argument("--legacy-media", action="store_true",
                      help=f"require the older {LEGACY_MEDIA_CHECKS}-check media fixture")
    args = parser.parse_args(argv)
    scope = " (CPU and FS only)" if args.timings_only else ""
    if args.legacy_media:
        scope = " (legacy media)"
    failed = False
    for directory in args.directories:
        try:
            rows = summarize(directory, args.timings_only, legacy_media=args.legacy_media)
        except (OSError, ValueError) as error:
            print(f"FAIL {directory} {error}", file=sys.stderr)
            failed = True
        else:
            print(f"PASS {directory}{scope}", *rows, sep="\n  ")
    return int(failed)


if __name__ == "__main__":
    sys.exit(main())
