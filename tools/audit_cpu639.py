"""Join cpu_diff coverage with static source references; no Android dependencies."""
import argparse
import csv
import json
import re
from collections import Counter
from pathlib import Path

ENGINE = Path(__file__).resolve().parents[1] / "engine"
COUNTERS = "observed compared64 compared32 skipped_prep64 skipped_undefined64 failed".split()


def references(path):
    """Return first literal reference, including the decoder's SIMD table macros."""
    source = path.read_text(encoding="utf-8")
    source = re.sub(r'/\*.*?\*/|//[^\n]*|"(?:\\.|[^"\\])*"',
                    lambda m: " " + "\n" * m[0].count("\n"), source, flags=re.S)
    found = {}
    for lineno, line in enumerate(source.splitlines(), 1):
        for op in re.findall(r"\bO_(\w+)", line):
            found.setdefault(op, lineno)
        if path.name == "decode.c":
            for macro, stem in re.findall(r"\b(P|PC|Q|H|T|FP4)\(0x[\da-fA-F]+,\s*(\w+)", line):
                for suffix in ("PS", "PD", "SS", "SD") if macro == "FP4" else ("",):
                    found.setdefault("V_" + stem + suffix, lineno)
    return found


def classify(row):
    if row["failed"]:
        return "mismatch"
    if row["compared64"]:
        return "compared64"
    if row["compared32"]:
        return "compared32_only"
    return "observed_other" if row["observed"] else "untested"


def inventory(path):
    header = (ENGINE / "vg.h").read_text(encoding="utf-8")
    ops = re.findall(r"\bX\((\w+)\)", header.split("#define OPS(X)", 1)[1].split("#define X(", 1)[0])
    with path.open(encoding="utf-8-sig", newline="") as file:
        reader = csv.DictReader(file)
        if reader.fieldnames != ["op", *COUNTERS]:
            raise ValueError("Invalid cpu_diff coverage header")
        rows = list(reader)
    if not ops or [row["op"] for row in rows] != ops:
        raise ValueError("Missing, reordered or stale opcode list")
    files = ("decode.c", "interp.c", "jit.c", "x86_32.c", "x87.c")
    refs = {name: references(ENGINE / name) for name in files}
    counts = Counter()
    groups = Counter()
    for row in rows:
        op = row["op"]
        if None in row or any(not (row[key] or "").isdecimal() for key in COUNTERS):
            raise ValueError(f"Invalid counters for {op}")
        for key in COUNTERS:
            row[key] = int(row[key])
            counts[key] += row[key]
        if row["compared64"] + row["compared32"] > row["observed"]:
            raise ValueError(f"More comparisons than observations for {op}")
        row["status"] = classify(row)
        groups[row["status"]] += 1
        row["first_source_reference"] = {name: table.get(op) for name, table in refs.items()}
    summary = dict(opcodes=len(rows), totals=dict(counts), groups=dict(groups),
                   untested=[r["op"] for r in rows if r["status"] == "untested"])
    return dict(summary=summary, opcodes=rows)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("coverage", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--min-compared", type=int, default=0)
    args = parser.parse_args()
    try:
        data = inventory(args.coverage)
    except (OSError, ValueError, csv.Error) as exc:
        parser.error(str(exc))
    args.output.write_text(json.dumps(data, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(data["summary"]))
    totals = data["summary"]["totals"]
    return int(totals["failed"] > 0 or totals["compared64"] < args.min_compared)


if __name__ == "__main__":
    raise SystemExit(main())

