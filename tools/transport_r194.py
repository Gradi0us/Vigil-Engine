"""Aggregate the bounded R19.4 transport trace. No payload or endpoint names."""
import json
import re
import sys
from pathlib import Path

def analyze(text):
    sockets = {}
    phases = []
    for pid, ms, sock, stage, code, value in re.findall(
        r'\[R194\] pid=(\d+) ms=(\d+) socket=(\d+) stage=(\w+) code=(-?\d+) value=(-?\d+)', text):
        ms, code, value = int(ms), int(code), int(value)
        if sock == '0':
            phases.append(dict(pid=pid, stage=stage, code=code, duration_ms=value))
            continue
        k = pid + '/' + sock
        if stage == 'connect':
            sockets[k] = dict(start=ms, port=value, timeline=[])
        if k in sockets:
            s = sockets[k]
            s['timeline'].append([ms - s['start'], stage, code, value])
    stalled = []
    for k, s in sockets.items():
        timeline = s['timeline']
        reads = [ms for ms, op, _, size in timeline if op == 'recv' and size > 0]
        if not reads or timeline[-1][1] != 'close':
            continue
        # A capped trace cannot establish that there were no later writes.
        if sum(op in ('send', 'recv') for _, op, _, _ in timeline) >= 12:
            continue
        closed = timeline[-1][0]
        if (closed - reads[-1] >= 25000
                and not any(op == 'send' and ms >= reads[0] for ms, op, _, _ in timeline)):
            stalled.append(dict(socket=k, first_rx_ms=reads[0], closed_ms=closed,
                                quiet_ms=closed-reads[-1]))
    pending, completed = {}, []
    orphan = 0
    for match in re.finditer(
            r'\[R21CERT\] pid=(\d+) ms=(\d+) id=(\d+) (?:begin=(\w+)|elapsed_ms=(\d+) code=([0-9a-fA-F]+))', text):
        pid, ms, ident, op, elapsed, status = match.groups()
        key = pid, ident
        if op:
            pending[key] = (op, int(ms))
            continue
        if key not in pending:
            orphan += 1
            continue
        op, start = pending.pop(key)
        completed.append(dict(pid=pid, op=op, start_ms=start, duration_ms=int(elapsed), code=status))
    return dict(certificates=completed, cert_incomplete=len(pending)+orphan, phases=phases, quiet_after_rx=stalled, sockets=sockets)

if __name__ == '__main__':
    print(json.dumps(analyze(Path(sys.argv[1]).read_text(encoding='utf-8', errors='replace')), indent=2))
