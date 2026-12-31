"""Count observed notification stages, never application data or addresses."""
from collections import Counter, defaultdict
from pathlib import Path
import sys, json, re
from transport_r194 import analyze

def delivery(text):
    sockets = defaultdict(list)
    counts = Counter()
    for pid, sid, stage, code in re.findall(
            r"\[R212IO\] pid=(\d+) us=\d+ socket=(\d+) stage=(\w+) code=(\d+)", text):
        counts[pid] += 1
        sockets[pid+"/"+sid].append((stage, int(code)))
    quiet = analyze(text)["quiet_after_rx"]
    stages, errors, last = Counter(), Counter(), Counter()
    for row in quiet:
        events = sockets[row["socket"]]
        found = set()
        for stage, value in events:
            found.add(stage)
            if stage in ("enum", "posted", "poster_dequeue") and value & 1:
                found.add(stage+"_read")
            if stage == "recv_error":
                errors[value] += 1
        stages.update(found)
        last[events[-1][0] if events else "missing"] += 1
    return dict(quiet=len(quiet), quiet_sockets_per_stage=dict(stages),
                quiet_recv_errors=dict(errors), quiet_last_observed=dict(last),
                capped_processes=sum(n>=768 for n in counts.values()))

if __name__=="__main__":
    print(json.dumps({f.stem:delivery(f.read_text(encoding="utf8",errors="replace"))
          for f in sorted(Path(sys.argv[1]).glob("hyp638-*-full.log"))},indent=2))
