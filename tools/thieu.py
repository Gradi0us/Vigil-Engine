#!/usr/bin/env python3
"""Gộp sổ TSV của Vigil theo loại và tên, ưu tiên số chương trình."""
import argparse
from collections import Counter, defaultdict
from pathlib import Path


def rank(paths):
    totals = Counter()
    programs = defaultdict(set)
    for path in dict.fromkeys(paths):
        with path.open(encoding="utf-8") as stream:
            for number, line in enumerate(stream, 1):
                fields = line.rstrip("\n").split("\t")
                if len(fields) != 5 or not all(fields) or not fields[-1].isdecimal():
                    raise ValueError(f"{path}:{number} dòng sổ không hợp lệ")
                kind, name, _, program, count = fields
                if kind in ("import", "GetProcAddress", "constant"):
                    dll, sep, symbol = name.partition("!")
                    name = dll.casefold() + sep + symbol
                key = kind, name
                totals[key] += int(count)
                if program != "?":
                    programs[key].add(program.casefold())
    return sorted(((len(programs[k]), n, *k) for k, n in totals.items()),
                  key=lambda row: (-row[0], -row[1], row[2:]))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("logs", type=Path, nargs="+", metavar="SỔ")
    args = parser.parse_args()
    try:
        rows = rank(args.logs)
    except (OSError, ValueError) as error:
        parser.error(str(error))
    print("Chương trình\tSố lần\tLoại\tTên")
    for row in rows:
        print(*row, sep="\t")


if __name__ == "__main__":
    main()
