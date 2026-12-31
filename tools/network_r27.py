"""Post-read evidence only. No URLs, payloads or inferred request/socket IDs."""
import argparse
from collections import Counter, defaultdict
import hashlib
import json
from pathlib import Path
import re
from statistics import median
from transport_r194 import analyze


def pool_summary(raw):
    """Bounded first-item samples. Unfinished records can include process exit."""
    starts, ends = {}, {}
    for pid, ident, kind, start, delay in re.findall(
            r"\[R649TP\] pid=(\d+) tid=\d+ id=(\d+) kind=(\d+) start_us=(\d+) queue_us=(\d+)", raw):
        starts[pid,ident] = int(kind),int(start),int(delay)
    for pid, ident, end in re.findall(r"\[R649TP\] pid=(\d+) id=(\d+) end_us=(\d+)", raw):
        ends[pid,ident] = int(end)
    waits = [row[2] for row in starts.values()]
    spans = [ends[k]-start for k,(_,start,_) in starts.items() if k in ends and ends[k]>=start]
    return dict(samples=len(waits), paired=len(spans),
                capped_pids=sum(ident=="512" for _,ident in starts),
                median_queue_us=median(waits) if waits else None,
                max_queue_us=max(waits,default=None), max_span_us=max(spans,default=None),
                kinds=dict(Counter(kind for kind,_,_ in starts.values())))


def measure(log):
    raw = log.read_text(encoding="utf8", errors="replace")
    parsed = analyze(raw)
    last = {}
    for pid, us, sid, got, queued in re.findall(
        r"\[R261RX\] pid=(\d+) us=(\d+) socket=(\d+) tid=\d+ want=\d+ got=(\d+) queued=(-?\d+) peek=0 ", raw):
        if int(got):
            last[pid+"/"+sid] = (int(us), int(queued))
    # Compare actual event delivery with socket time. Do not pair across
    # processes, stale FD_READ notifications or intervening consuming reads.
    stages = defaultdict(list)
    for pid, us, sid, stage, value in re.findall(
        r"\[R21[12]IO\] pid=(\d+) us=(\d+) socket=(\d+) (?:req=\d+ )?stage=(ready|enum|recv|recv_error) code=(\d+)", raw):
        stages[pid+"/"+sid].append((int(us),stage,int(value)))
    delivered, consumed = [], []
    counts = Counter()
    delays = []
    for item in parsed["quiet_after_rx"]:
        key = item["socket"]
        if key not in last:
            counts["unobserved"] += 1
            continue
        us, queued = last[key]
        if abs(us//1000 - parsed["sockets"][key]["start"] + item["quiet_ms"] - item["closed_ms"]) > 5:
            counts["unaligned"] += 1
            continue
        counts["empty" if queued == 0 else "queued" if queued > 0 else "unknown"] += 1
        delays.append(item["quiet_ms"])
        ready = enumerated = None
        for at, stage, code in sorted(stages[key]):
            if at > us:
                break
            if stage == "ready" and code & 1:
                ready, enumerated = at, None
            elif stage == "enum" and code & 1 and ready is not None:
                enumerated = at
            elif stage in ("recv", "recv_error"):
                ready = enumerated = None
        if enumerated is not None:
            delivered.append(enumerated-ready)
            consumed.append(us-enumerated)
    events = json.loads(log.with_suffix(".sophon.json").read_bytes())["events_ms_from_first"]
    start = next((t for t, kind in events if kind=="request"), None)
    first = next(((t-start,code) for t,code in events
                  if start is not None and t>=start and code!="request"), None)
    status = "INCONCLUSIVE" if not first else (
        "PASS" if first[1]=="200" and first[0]<=5000 else "FAIL")
    return dict(callback_gate=status, first_callback=first, quiet_rx=dict(counts), pool=pool_summary(raw),
                median_quiet_ms=median(delays) if delays else None,
                read_event_pairs=len(delivered),
                median_ready_to_enum_us=median(delivered) if delivered else None,
                median_enum_to_read_us=median(consumed) if consumed else None,
                cert_calls=len(parsed["certificates"]), cert_incomplete=parsed["cert_incomplete"])


def collect(root, build, apk):
    sha = hashlib.sha256(apk.read_bytes()).hexdigest()
    result = []
    for i in range(1,4):
        log = root / f"hyp{build}-{i}-full.log"
        if not all(log.with_suffix(s).is_file() for s in (".log",".sophon.json",".evidence.json")):
            result.append(dict(callback_gate="BLOCKED"))
            continue
        evidence = json.loads(log.with_suffix(".evidence.json").read_bytes())
        if (evidence["apk_sha256"], evidence["build"], evidence["profile"]) != (sha,build,"full"):
            raise ValueError("Mismatched launcher evidence")
        result.append(measure(log))
    return result


if __name__=="__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root",type=Path)
    parser.add_argument("build",type=int)
    parser.add_argument("apk",type=Path)
    args=parser.parse_args()
    rows=collect(args.root,args.build,args.apk)
    print(json.dumps(rows,indent=2))
    raise SystemExit(int(any(row["callback_gate"]!="PASS" for row in rows)))
