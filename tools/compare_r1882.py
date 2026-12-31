"""Compare R18.82 fixtures and summarize direct launches offline. No payloads."""
import argparse
import json
import re
from pathlib import Path

def read(path):
    raw = path.read_bytes()
    return raw.decode("utf-16" if raw.startswith((b"\xff\xfe", b"\xfe\xff")) else "utf-8-sig", errors="replace")

def compare(root, number, expected):
    def rows(path):
        return [s.strip() for s in read(path).splitlines() if s.startswith(f"QA{number} ")]
    reference = rows(root / f"pc{number}.txt")
    if len(reference) != expected:
        raise ValueError(f"Invalid Windows reference {number}")
    result = {}
    for tag in ("base", "final"):
        path = root / f"probe{number}{tag}-full.log"
        actual = rows(path)
        result[tag] = dict(matches=sum(a == b for a,b in zip(reference,actual)),
                           count=len(actual), exact=actual == reference and
                           bool(re.search(fr"image=ref{number}\.exe event=exit code=00000000",read(path),re.I)))
    return result

def classify(data, evidence=None):
    evidence = evidence or {}
    sessions = re.findall(r"^\[session (\d+)-(\d+)\]",data,re.M)
    def state(kind, **extra):
        return dict(state=kind, **extra)
    if len(sessions)>1:
        return state("mixed")
    if sessions and evidence.get("previous_session")=="-".join(sessions[0]):
        return state("stale")
    for reason in ("install_failed","adb_lost","otg_lost","android_killed"):
        if evidence.get(reason):
            return state(reason)
    events=re.findall(r"\[R182\] ms=(\d+) pid=(\d+) .*?image=genshinimpact\.exe event=(image|exit) code=([a-f0-9]+)",data,re.I)
    codes=re.findall(r"Vigil Windows process_exit \d+ \(0x([a-f0-9]+)\)",data,re.I)
    if len(codes)>1 or len(events)>2 or len({e[1] for e in events})>1:
        return state("mixed")
    if events and (events[0][2]!="image" or len(events)==2 and events[1][2]!="exit"):
        return state("incomplete")
    if not events and not sessions:
        return state("incomplete")
    pid=events[0][1] if events else sessions[0][0]
    if sessions and sessions[0][0]!=pid:
        return state("mixed")
    elapsed=None
    if len(events)==2:
        elapsed=int(events[1][0])-int(events[0][0])
        if elapsed<0 or codes and int(codes[0],16)!=int(events[1][3],16):
            return state("mixed")
        codes=[events[1][3]]
    calls=re.findall(fr"\[R1876\] pid={pid} api=(\w+) first_us=\d+ total_us=\d+ calls=(\d+)",data)
    if codes:
        status="exit"
    elif evidence.get("live") and evidence.get("login_verified"):
        status="login"
    elif evidence.get("timeout"):
        status="timeout"
    elif evidence.get("live"):
        status="running"
    else:
        status="incomplete"
    return state(status,pid=int(pid),exit_code=codes[0] if codes else None,elapsed_ms=elapsed,
                 calls={k:int(v) for k,v in calls})

def launch(path):
    side=path.with_suffix(".evidence.json")
    meta=json.loads(read(side)) if side.exists() else {}
    env=path.with_suffix(".env.txt")
    mode=re.search(r"^VIGIL_HISTORY=(\S+)",read(env),re.M) if env.exists() else None
    screen=path.with_suffix(".png")
    return dict(run_id=path.stem, history=mode[1] if mode else "off" if env.exists() else "unknown",
                build=meta.get("build"), apk_sha256=meta.get("apk_sha256"),
                source=meta.get("source","unknown"), profile=meta.get("profile","unknown"),
                screenshot=screen.name if screen.exists() else None,
                log=path.name, **classify(read(path),meta))

if __name__ == "__main__":
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("root",type=Path)
    p.add_argument("--pattern",default="genshin612-*.log")
    p.add_argument("--runs-only",action="store_true")
    args=p.parse_args()
    fixtures={} if args.runs_only else {n:compare(args.root,n,k) for n,k in [(607,17),(609,36),(610,22)]}
    runs=[launch(path) for path in sorted(args.root.glob(args.pattern))]
    if not runs:
        p.error("No launch logs")
    print(json.dumps(dict(fixtures=fixtures,launches=runs),indent=2))
    raise SystemExit(1 if not all(f["final"]["exact"] for f in fixtures.values()) else
                     2 if any(r["state"]!="login" for r in runs) else 0)
