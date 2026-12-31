"""Build a sanitized summary from 120-second R21 launcher sessions."""
import argparse
import json
import re
from collections import Counter
from pathlib import Path
from statistics import median
from transport_r194 import analyze


def summarize_session(path):
    raw = path.read_text(encoding="utf8", errors="replace")
    trace = analyze(raw)
    images = dict(re.findall(r"pid=(\d+) ppid=\d+ tid=\d+ role=\w+ image=(hyp(?:helper)?\.exe) event=image", raw))
    counts = Counter(re.findall(r"\[R194\] pid=(\d+)", raw))
    meta = json.loads(path.with_suffix(".evidence.json").read_text())
    sophon = json.loads(path.with_suffix(".sophon.json").read_text())
    quiet = trace["quiet_after_rx"]
    tls = [x for x in trace["phases"] if x["stage"] == "winhttp_tls"]
    timing = [x["quiet_ms"] for x in quiet]
    def port(row):
        return trace["sockets"][row["socket"]]["port"]
    waited = Counter(x["socket"].split("/")[0] for x in quiet)
    by_image = Counter()
    for pid, n in waited.items():
        by_image[images.get(pid, "other")] += n
    return dict(quiet_by_image=dict(by_image), capped_processes=sum(n >= 384 for n in counts.values()),
                session=path.stem, apk=meta["apk_sha256"], sockets=len(trace["sockets"]),
                quiet=len(quiet), quiet443=sum(port(x) == 443 for x in quiet),
                quiet_median_ms=median(timing) if timing else None,
                quiet_by_process=sorted(waited.values(), reverse=True),
                tls_count=len(tls), tls_errors=sum(x["code"] != 0 for x in tls),
                tls_max_ms=max((x["duration_ms"] for x in tls), default=None),
                cert_complete=len(trace["certificates"]), cert_incomplete=trace["cert_incomplete"],
                sophon=sophon)


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("directory", type=Path)
    ap.add_argument("--build", type=int, default=636)
    args = ap.parse_args()
    result = [summarize_session(args.directory / f"hyp{args.build}-{i}-full.log") for i in range(1,4)]
    if len({r["apk"] for r in result}) != 1:
        ap.error("Mixed APK versions")
    print(json.dumps(result, indent=2))
