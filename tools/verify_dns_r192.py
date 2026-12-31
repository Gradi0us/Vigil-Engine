"""Compare MSVC stdout with the R19.2 network fixtures in a Vivo QA run."""
import argparse
from pathlib import Path
import json
import re


def rows(path, number):
    data = path.read_bytes()
    text = data.decode("utf-16" if data.startswith(b"\xff\xfe") else "utf-8", errors="replace")
    return [s.strip() for s in text.splitlines() if s.startswith(f"QA{number} ")]


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("reports", type=Path)
    parser.add_argument("--suffix")
    parser.add_argument("--iocp-tls", action="store_true", help="Compare R19.3 socket and certificate tests")
    args = parser.parse_args()
    results = {}
    cases = [(632, 2), (633, 5), (634, 2)] if args.iocp_tls else [(630, 3), (631, 8), (632, 2)]
    suffix = args.suffix or ("r631-full-on" if args.iocp_tls else "r630-full-on")
    for n, count in cases:
        pc = rows(args.reports / f"ref{n}.txt", n)
        path = args.reports / f"probe{n}{suffix}.log"
        phone = rows(path, n)
        exited = bool(re.search(rb"image=ref%d\.exe event=exit code=00000000" % n, path.read_bytes()))
        # A fast DNS cache can complete before cancellation. Report races separately.
        results[n] = dict(exact=len(pc) == count and phone == pc and exited,
                          exited=exited, windows=pc, vivo=phone)
    print(json.dumps(results, indent=2))
    return 0 if all(v["exact"] for v in results.values()) else 1


if __name__ == "__main__":
    raise SystemExit(main())
