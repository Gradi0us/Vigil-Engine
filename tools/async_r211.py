"""Correlate socket timing and async events without capturing endpoints or payloads."""
from collections import Counter,defaultdict
from pathlib import Path
import re
import json
import sys
from transport_r194 import analyze
from summarize_network21 import summarize_session


def detail(path):
    raw=path.read_text(encoding="utf8",errors="replace")
    net=analyze(raw)
    quiet={r["socket"] for r in net["quiet_after_rx"]}
    events=defaultdict(list)
    count=Counter()
    for pid,us,sock,req,stage,code in re.findall(
        r"\[R211IO\] pid=(\d+) us=(\d+) socket=(\d+) req=(\d+) stage=(\w+) code=(\d+)",raw):
        count[pid]+=1
        events[pid+"/"+sock].append((int(us)//1000,req,stage,int(code)))
    after=Counter()
    reads=Counter()
    for key in quiet:
        s=net["sockets"][key]
        last=max(t for t,op,_,n in s["timeline"] if op=="recv" and n>0)
        times=[t-s["start"]-last for t,_,stage,code in events[key] if stage=="ready" and code==1]
        if not times:reads["missing"]+=1
        elif max(times)>0:reads["later"]+=1
        elif max(times)==0:reads["same_ms"]+=1
        else:reads["earlier"]+=1
        for t,req,stage,code in events[key]:
            if t>=s["start"]+last:after[stage]+=1
    return dict(**summarize_session(path),read_notice_vs_last_receive=dict(reads),async_capped=sum(n>=384 for n in count.values()),
                stages=dict(Counter(e[2] for seq in events.values() for e in seq)),
                quiet_with_async=len(quiet.intersection(events)),quiet_after_receive=dict(after))


if __name__=="__main__":
    reports=[detail(f) for f in sorted(Path(sys.argv[1]).glob("hyp637-*-full.log"))]
    print(json.dumps(reports,indent=2))
