"""Offline R21 direct-launch comparison. Only counts and timings leave the log folder."""
import argparse
from collections import Counter
import json
from pathlib import Path
import re
from statistics import median

from compare_r1882 import launch, read


def verify_env(path, mode):
    env = dict(line.split("=", 1) for line in read(path).splitlines() if "=" in line)
    opts = dict(item.split("=", 1) for item in env.get("VIGIL_OPT", "").split(";") if "=" in item)
    flag = "1" if mode == "full" else "0"
    return (all(opts.get(k) == flag for k in ("he.driver", "he.dichvu", "ban.chung"))
            and env.get("VIGIL_SHARED_EVENTS", "0") == flag and env.get("VIGIL_HISTORY") == "1")


def compare(root, build):
    baseline = json.loads(read(root / "report635.json"))["launches"]
    result = {}
    sessions = set()
    hashes = set()
    for j, mode in enumerate(("configured", "full"), 1):
        old, = [r for r in baseline if r["run_id"] == f"game635-{mode}-on"]
        first = root / old["log"]
        check = launch(first)
        if not verify_env(first.with_suffix(".env.txt"), mode) or any(
                check[k] != old[k] for k in ("pid", "state", "exit_code", "elapsed_ms", "calls")):
            raise ValueError(f"Inconsistent reference: {mode}")
        runs = []
        for i in range(j, 7, 2):
            path = root / f"game{build}-{i}-{mode}.log"
            run = launch(path)
            sid = re.findall(r"^\[session (\d+-\d+)\]", read(path), re.M)
            if len(sid) != 1 or sid[0] in sessions:
                raise ValueError(f"Missing or duplicate session: {path.name}")
            sessions.add(sid[0])
            if (run["build"] != build or run["source"] != "OTG" or run["profile"] != mode
                    or not re.fullmatch("[a-f0-9]{64}", run["apk_sha256"] or "")
                    or not verify_env(path.with_suffix(".env.txt"), mode)):
                raise ValueError(f"Inconsistent evidence: {path.name}")
            hashes.add(run["apk_sha256"])
            runs.append(run)
        same = [r["elapsed_ms"] for r in runs if r["state"] == "exit"
                and r["exit_code"] == old["exit_code"] and r["elapsed_ms"] is not None]
        result[mode] = {
            "reference_code": old["exit_code"], "reference_ms": old["elapsed_ms"],
            "states": dict(Counter(r["state"] for r in runs)),
            "exit_codes": dict(Counter(r["exit_code"] for r in runs if r.get("exit_code"))),
            "same_exit_ms": same,
            "same_exit_median_delta_ms": median(same) - old["elapsed_ms"] if len(same) == 3 else None,
            "api_counts": {k: [r.get("calls", {}).get(k) for r in [old, *runs]]
                           for k in sorted(set().union(*(r.get("calls", {}) for r in [old, *runs])))},
        }
    if len(hashes) != 1:
        raise ValueError("Mixed APK versions")
    return {"build": build, "apk_sha256": hashes.pop(), "profiles": result}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path)
    parser.add_argument("--build", type=int, default=636)
    args = parser.parse_args()
    print(json.dumps(compare(args.root, args.build), indent=2))

