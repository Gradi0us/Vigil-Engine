"""Summarize Vigil history by process. Never export API arguments or raw guest output."""
import argparse
import json
from pathlib import Path
import re
FILTER = re.compile(r"^\[R189\] pid=(\d+) tid=(\d+) filter_exit=([0-9a-f]{8}) location=([\w.-]+\+0x[\da-f]+|ngoài mọi module)$")

MARK = re.compile(r"^\[R182\] ms=(\d+) pid=(\d+) ppid=(\d+) tid=\d+ role=(\S+) image=(.*?) event=(\w+) code=([0-9a-fA-F]{8})$")


POINT = r"([\w.]{1,98})/([A-Z])([\da-fA-F]{8})@(\d+)"
GROUP = re.compile(r"^\[R186\] pid=(\d+) slot=\d+ tid=(\d+) group=(\w+) candidates=(\d+) first="
                   + POINT + " last=" + POINT + "$")
LOSS = re.compile(r"^\[R186\] pid=(\d+) reserved=\d+ emitted=\d+ pending=(\d+) overflow=(\d+) lost_events=(\d+)$")
RING = re.compile(r"^\[R182\] pid=(\d+) tid=(\d+) first=\d+ ")
OUTCOME = re.compile(r"^\[R189\] pid=(\d+) tid=(\d+) api=([\w.]+) state=(value|candidate|pending) code=([0-9a-f]{8}) entered_us=(\d+)$")


def point(fields, origin):
    api, kind, code, us = fields
    return dict(api=api, kind=kind, code=code.lower(), ms=int(us)//1000-origin)


MISSING = re.compile(r"^\[R1811\] pid=(\d+) tid=(\d+) missing=(3|203) category=(\S+) "
                     r"ext=(other|log|ini|json|exe|dll|sys|dat|cfg|txt|xml|db|tmp|pak) disposition=(\d{1,10})$")
PATH_TYPES = set("device extended windows profile programdata programfiles system_drive other_drive relative_or_unc internal volume host unmapped unc".split())
ENV_TYPES = set(("APPDATA LOCALAPPDATA TEMP TMP USERPROFILE HOMEPATH ProgramData USERDOMAIN_ROAMINGPROFILE "
                 "SystemRoot windir PATH ComSpec OS PROCESSOR_ARCHITEW6432 NUMBER_OF_PROCESSORS PSModulePath "
                 "PUBLIC ProgramFiles ProgramFiles(x86) CommonProgramFiles SystemDrive SESSIONNAME USERNAME "
                 "USERDOMAIN ALLUSERSPROFILE HOMEDRIVE __COMPAT_LAYER LANG TZ HOME qt sdl openssl clr other").split())


EXCEPTION_SITE = re.compile(r"^\[R1815\] pid=(\d+) tid=(\d+) phase=(filter|dump) exception=([0-9a-f]{8}) "
                            r"location=([\w.-]+\+0x[0-9a-f]+|ngoài mọi module)$")


def summarize(path):
    data = path.read_bytes()
    text = data.decode("utf-16" if data.startswith((b"\xff\xfe", b"\xfe\xff")) else "utf-8-sig", errors="replace")
    runs = []
    active = {}
    for line in text.splitlines():
        site = EXCEPTION_SITE.match(line)
        if site and site[1] in active:
            active[site[1]].setdefault("exception_sites", []).append(dict(
                tid=int(site[2]), phase=site[3], code=site[4], location=site[5]))
            continue
        miss = MISSING.match(line)
        if miss and miss[1] in active:
            allowed = ENV_TYPES if miss[3] == "203" else PATH_TYPES
            if miss[4] in allowed:
                active[miss[1]].setdefault("missing_samples", []).append(dict(
                    tid=int(miss[2]), error=int(miss[3]), category=miss[4],
                    ext=miss[5], disposition=int(miss[6])))
            continue
        fault = FILTER.match(line)
        if fault and fault[1] in active:
            active[fault[1]]["filter_exit"] = dict(tid=int(fault[2]), code=fault[3], location=fault[4])
            continue
        outcome = OUTCOME.match(line)
        if outcome and outcome[1] in active:
            row = active[outcome[1]]
            row["outcomes"].append(dict(tid=int(outcome[2]), api=outcome[3], state=outcome[4],
                code=outcome[5], ms=int(outcome[6])//1000-row["first_ms"]))
            continue
        # Emit only structured metadata. Group candidates can be recovered errors.
        g = GROUP.match(line)
        if g and g[1] in active:
            row = active[g[1]]
            row["candidates"].append(dict(tid=int(g[2]), group=g[3], count=int(g[4]),
                first=point(g.groups()[4:8], row["first_ms"]),
                last=point(g.groups()[8:], row["first_ms"])))
            continue
        loss = LOSS.match(line)
        if loss and loss[1] in active:
            active[loss[1]]["candidate_loss"] = any(map(int, loss.groups()[1:]))
            continue
        ring = RING.match(line)
        if ring and ring[1] in active:
            if re.search(r" kernel32\.ExitProcess\?\d+@\d+\+\d+:-($| )", line):
                active[ring[1]]["exit_api_tid"] = int(ring[2])
            continue
        m = MARK.match(line)
        if not m:
            continue
        clock, pid, parent, role, image, event, code = m.groups()
        image = re.split(r"[/\\]", image)[-1]
        if event == "start" or pid not in active:
            active[pid] = dict(pid=int(pid), parent=int(parent), role=role, image=image,
                               complete_start=event == "start", events=[], first_ms=int(clock),
                               candidates=[], candidate_loss=None, exit_api_tid=None, outcomes=[])
            runs.append(active[pid])
        row = active[pid]
        if image != "-":
            row.update(image=image, role=role)
        row["events"].append(dict(ms=int(clock)-row["first_ms"], event=event, code=code))
    if not runs:
        raise ValueError("Missing process history, wait for session flush")
    for row in runs:
        row["candidates"].sort(key=lambda c: c["first"]["ms"])
        row["d3d11_observed"] = any(e["event"].startswith("d3d11_") for e in row["events"])
        row["present_ok_observed"] = any(e["event"] == "dxgi_present_ok" and e["code"] == "00000000"
                                         for e in row["events"])
        row["exit_code"] = next((e["code"].lower() for e in reversed(row["events"])
                                 if e["event"] == "exit"), None)
        # TerminateProcess may leave no regular exit marker. Keep the two
        # distinct and use the shared monotonic clock across guest processes.
        term = next((e for e in row["events"] if e["event"] == "terminate"), None)
        if term:
            row["termination"] = dict(code=term["code"].lower(), at_ms=row["first_ms"]+term["ms"])
        fault = next((e for e in row["events"] if e["event"] == "unhandled"), None)
        if fault:
            row["unhandled_at_ms"] = row["first_ms"] + fault["ms"]
    return dict(processes=runs, cef_gpu_exit34=text.count("GPU process exited unexpectedly: exit_code=34"),
                truncated="[skipped " in text)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("logs", nargs="+", type=Path)
    args = parser.parse_args()
    if len({p.name for p in args.logs}) != len(args.logs):
        parser.error("Provide distinct log filenames")
    print(json.dumps({p.name: summarize(p) for p in args.logs}, indent=2))
