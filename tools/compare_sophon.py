"""Compare launcher transport outcomes without exporting request URLs or response bodies."""
import argparse
from collections import Counter
import json
import os
from pathlib import Path
import re
import subprocess


def summarize(lines, timeline=False):
    callbacks = Counter()
    events = []
    start = None
    warnings = requests = 0
    for line in lines:
        if "cloud_configuration_service.cc" in line:
            requests += "AsyncRequest:" in line
            m = re.search(r"RequestCallback(-?\d+),", line)
            if m:
                callbacks[m[1]] += 1
            if timeline and (m or "AsyncRequest:" in line):
                t = re.search(r":\d{4}/(\d\d)(\d\d)(\d\d)\.(\d{3}):", line)
                if t:
                    h, minute, sec, ms = map(int, t.groups())
                    now = ((h * 60 + minute) * 60 + sec) * 1000 + ms
                    if start is None:
                        start = now
                    # Concurrent requests have no correlation ID in this log.
                    events.append([now - start, m[1] if m else "request"])
        warnings += "No net_fetcher for performing AIA chasing" in line
    result = dict(requests=requests, callbacks=dict(callbacks), aia_warnings=warnings)
    if timeline:
        result["events_ms_from_first"] = events
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--since", required=True, help="Vivo local time MMDD/HHMMSS")
    args = parser.parse_args()
    if not re.fullmatch(r"\d{4}/\d{6}", args.since):
        parser.error("Invalid time")
    path = "Cognosphere/HYP/1_0/modules/sophon/sophon.log"
    pc = (Path(os.environ["APPDATA"]) / path).read_text(errors="replace").splitlines()
    phone = subprocess.check_output(["adb", "shell", "run-as", "com.vigil.engine",
        "tail", "-n", "1000", "files/c/Users/vigil/AppData/Roaming/" + path],
        timeout=30).decode(errors="replace").splitlines()
    current = [s for s in phone if (m := re.search(r":(\d{4}/\d{6})\.", s))
               and m[1][:4] == args.since[:4] and m[1] >= args.since]
    result = {"pc_last_1000": summarize(pc[-1000:]), "vivo_since": args.since,
              "vivo": summarize(current, timeline=True)}
    print(json.dumps(result, indent=2))


if __name__ == "__main__":
    main()
