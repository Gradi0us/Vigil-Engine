"""Summarize offline Vigil startup evidence without disclosing raw log text."""
import argparse
from collections import Counter
import json
from pathlib import Path
import re

if __package__:
    from .client_launch_report import check_environment, direct_exit_summary
else:
    from client_launch_report import check_environment, direct_exit_summary


FIELDS = (
    "top_level_created", "top_level_shown", "dxgi_factory_entered",
    "graphics_device_entered", "graphics_device_calls", "graphics_device_ok",
    "output_log_open", "output_log_ok", "dns_ok", "send_positive", "recv_positive",
)
ENV_FIELDS = ("environment_missing", "environment_empty", "environment_value",
              "environment_resize", "environment_other")


def number(value):
    if type(value) is not int or not 0 <= value < 2**64:
        raise ValueError("invalid counter")
    return value


def code(value):
    if not isinstance(value, str) or not re.fullmatch(r"0x[0-9a-fA-F]{8}", value):
        raise ValueError("invalid Windows exit")
    return value.lower()


def summarize(data):
    """Preserve individual reports. Their order and exit codes convey no ownership."""
    reports = data["reports"]
    if not isinstance(reports, list) or not 1 <= len(reports) <= 512:
        raise ValueError("missing or excessive reports")
    rows = []
    for report in reports:
        stages = report.get("stages", {})
        if not isinstance(stages, dict):
            raise ValueError("invalid stages")
        check_environment(stages)
        measured = {key: number(stages[key]) for key in FIELDS if key in stages}
        if "environment_missing" in stages:
            for key in ENV_FIELDS + ("environment_query", "environment_found"):
                measured[key] = number(stages[key])
        rows.append({"exit": code(report["exit"]), "stages": measured})
    counts = Counter(row["exit"] for row in rows)
    if "exit_counts" in data:
        expected = {code(k): number(v) for k, v in data["exit_counts"].items()}
        if expected != dict(counts) or len(expected) != len(data["exit_counts"]):
            raise ValueError("inconsistent report counts")
    return {"exit_counts": dict(counts), "reports": rows}


def notices(data):
    """Keep child exits and UI restore requests separate, even with equal codes."""
    stream = data["events"]
    if not isinstance(stream["events"], list):
        raise ValueError("invalid launch events")
    result = {"child_exit": [], "restore_request": [], "dropped": number(stream["dropped"])}
    for event in stream["events"]:
        kind = event["event"]
        if kind not in ("child_exit", "restore_request"):
            raise ValueError("unknown event")
        result[kind].append({"exit": code(event["exit"]), "elapsed_ms": number(event["elapsed_ms"])})
    return result


def history(log):
    row = direct_exit_summary(log)
    if row is None:
        raise ValueError("missing or ambiguous history")
    return {k: row[k] for k in ("exit", "elapsed_ms", "last_call") if k in row}


def read_json(path):
    return json.loads(path.read_text(encoding="utf-8-sig"))


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--direct", type=Path, help="direct *.apis.json")
    parser.add_argument("--hoyoplay", type=Path, help="launcher session *.api.json")
    parser.add_argument("--events", type=Path, help="launcher *.events.json")
    parser.add_argument("--history", type=Path, action="append", help="single direct-run history log")
    args = parser.parse_args(argv)
    result = {}
    try:
        if args.direct:
            result["direct"] = summarize(read_json(args.direct))
        if args.hoyoplay:
            result["hoyoplay_session"] = summarize(read_json(args.hoyoplay))
        if args.events:
            result["launcher_notices"] = notices(read_json(args.events))
        if args.history:
            result["direct_history"] = [history(log.read_bytes()) for log in args.history]
    except (OSError, ValueError, TypeError, AttributeError, KeyError, RecursionError):
        parser.error("unreadable, incomplete or inconsistent startup evidence")
    if not result:
        parser.error("supply at least one input")
    print(json.dumps(result, indent=2))


if __name__ == "__main__":
    main()
