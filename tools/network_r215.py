"""Summarize quiet sockets without assuming any packet is a TLS record."""
import argparse
from collections import Counter, defaultdict
import json
from pathlib import Path
import re
from statistics import median

from transport_r194 import analyze


def summary(log):
    raw = log.read_text(encoding="utf8", errors="replace")
    parsed = analyze(raw)
    events, caps = defaultdict(list), Counter()
    for channel, pid, us, sid, stage, value in re.findall(
            r"\[(R21[12]IO)\] pid=(\d+) us=(\d+) socket=(\d+) (?:req=\d+ )?stage=(\w+) code=(\d+)", raw):
        events[pid+"/"+sid].append((int(us), stage, int(value)))
        caps[channel,pid] += 1
    # Last successful consuming read, excluding MSG_PEEK and would-block.
    snapshots = {}
    for pid, sid, got, queued in re.findall(
            r"\[R261RX\] pid=(\d+) us=\d+ socket=(\d+) tid=\d+ want=\d+ got=(\d+) queued=(-?\d+) peek=0 ", raw):
        if int(got):
            snapshots[pid+"/"+sid] = int(queued)
    counts, sizes = Counter(), Counter()
    waits = []
    for quiet in parsed["quiet_after_rx"]:
        sock = quiet["socket"]
        if snapshots:
            queued = snapshots.get(sock, -1)
            counts["unobserved" if queued < 0 else "queued_after_read" if queued else "empty_after_read"] += 1
        trace = parsed["sockets"][sock]["timeline"]
        writes = sum(size for _, op, _, size in trace if op == "send")
        reads = sum(size for _, op, _, size in trace if op == "recv")
        sizes[f"{writes}/{reads}"] += 1
        waits.append(quiet["quiet_ms"])
        observed = sorted(events[sock])
        recv_at = [us for us, stage, n in observed if stage == "recv" and n]
        if not recv_at:
            counts["no_sync_recv_marker"] += 1
            continue
        last = recv_at[-1]
        if any(stage == "peek" for _,stage,_ in observed):
            counts["peek_seen"] += 1
        if any(us < last and stage == "recv_error" and n == 10035 for us,stage,n in observed):
            counts["wouldblock_before_last_recv"] += 1
        if any(us <= last and stage == "enum" and n & 1 for us,stage,n in observed):
            counts["enum_read_through_last_recv"] += 1
        if any(us > last and stage == "ready" and n & 1 for us,stage,n in observed):
            counts["read_ready_after_last_recv"] += 1
        if any(us > last and stage == "enum" and n & 1 for us,stage,n in observed):
            counts["read_enum_after_last_recv"] += 1
        if any(us > last and stage == "recv_error" for us,stage,n in observed):
            counts["recv_error_after_last_recv"] += 1
    return dict(quiet=len(waits), median_ms=median(waits) if waits else None,
                sent_and_received_bytes=dict(sizes.most_common(8)), counts=dict(counts),
                capped_channels=sum(n >= (384 if channel=="R211IO" else 768)
                                    for (channel,_),n in caps.items()))


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("root", type=Path)
    parser.add_argument("--build", type=int, default=641)
    args = parser.parse_args()
    logs = sorted(args.root.glob(f"hyp{args.build}-*-full.log"))
    if not logs:
        parser.error("No launcher logs found")
    print(json.dumps({log.stem:summary(log) for log in logs}, indent=2))
