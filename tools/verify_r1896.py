"""Verify R18.96 local Windows versus Vivo fixtures, rejecting truncated logs."""
import argparse
import json
from pathlib import Path
import re
from compare_r1882 import read

def check(root, number, tag, expected):
    prefix = f"QA{number} "
    def rows(data):
        return [line.rstrip() for line in data.splitlines() if line.startswith(prefix)]
    reference = rows(read(root / f"pc{number}.txt"))
    if len(reference) != expected:
        raise ValueError(f"Unexpected baseline length for {number}")
    path = root / f"probe{number}{tag}-full-on.log"
    data = read(path)
    actual = rows(data)
    completed = bool(re.search(fr"image=ref{number}\.exe event=exit code=00000000",data,re.I))
    return {"log":path.name,"completed":completed,"expected":expected,"observed":len(actual),
            "matches":sum(a==b for a,b in zip(reference,actual)),
            "pass":completed and actual==reference}

def compare_all(root):
    results=[]
    for number, count in ((621,28),(622,28),(623,11)):
        for suffix in (("", "otg") if number==623 else ("",)):
            results.append({key:check(root,number,key+suffix,count) for key in ("base","final")})
    return results

if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root",type=Path)
    results=compare_all(parser.parse_args().root)
    print(json.dumps(results,indent=2))
    raise SystemExit(0 if all(r["final"]["pass"] for r in results) else 1)
