"""Validate a set of internal Genshin launches offline. Only emit aggregates."""
import argparse
import hashlib
import json
from pathlib import Path
import re

if __package__:
    from .r32_startup import history, summarize, number
else:
    from r32_startup import history, summarize, number

COUNTERS = ("library_load", "library_load_ok", "file_create_open", "thread_query",
            "thread_query_ok", "wait_registration", "wait_registration_ok",
            "environment_query", "environment_found", "scm_open", "nt_load_driver")


def parse(path):
    return json.loads(path.read_text(encoding="utf8"))


def session(path):
    tag = path.name.removesuffix(".evidence.json")
    if not re.fullmatch(r"[a-zA-Z0-9_-]{1,60}", tag):
        raise ValueError("unexpected tag")
    ev = parse(path)
    mode = ev["history_requested"]
    if (ev["source"] != "internal-startup-subset" or ev["temp_requested"] != "internal"
            or ev["external_selected"] is not False or ev["qa_close_requested"] is not False
            or ev["profile"] != "configured" or mode not in ("on", "off", "apis", "apis-fresh")
            or not re.fullmatch(r"[a-f0-9]{64}", ev["apk_sha256"])):
        raise ValueError("unverified startup mode or source")
    files = [path]

    def related(suffix):
        f = path.with_name(tag+suffix)
        files.append(f)
        return f

    log = related(".log").read_bytes()
    exits = re.findall(rb"\bprocess_exit (\d+)\b", log)
    if len(exits) != 1 or int(exits[0]) > 0xffffffff:
        raise ValueError("expected one 32-bit guest exit")
    result = dict(tag=tag, mode=mode, apk_sha256=ev["apk_sha256"],
                  exit=f"0x{int(exits[0]):08x}", public_media=ev.get("public_media_mounted_at_boundaries"))
    control = path.with_name(tag+".control.json")
    if control.is_file():
        row = parse(related(".control.json"))
        if (row["internal_exe"] is not True or row["symlink_count"] != 0
                or row["removable_path_in_environment"] is not False
                or row["exit_observed"] != [exits[0].decode()] or type(row["volume_mounted"]) is not bool
                or (result["public_media"] is not None and row["volume_mounted"] != result["public_media"])):
            raise ValueError("inconsistent storage record")
        result["public_media"] = row["volume_mounted"]
    if mode.startswith("apis"):
        if mode == "apis-fresh" and ev.get("fresh_prefix_verified") is not True:
            raise ValueError("unverified C drive")
        report = parse(related(".apis.json"))
        api = summarize(report)["reports"]
        if len(api) != 1 or api[0]["exit"] != result["exit"]:
            raise ValueError("inconsistent guest API exit")
        result["stages"] = api[0]["stages"]
        raw = report["reports"][0].get("stages", {})
        result["stages"].update({k: number(raw[k]) for k in COUNTERS if k in raw})
    elif mode == "on":
        h = history(log)
        if h["exit"] != result["exit"]:
            raise ValueError("inconsistent history exit")
        result["history"] = h
    result["sha256"] = {file.name: hashlib.sha256(file.read_bytes()).hexdigest() for file in files}
    return result


def summarize_runs(folder):
    rows = [session(f) for f in sorted(folder.glob("*.evidence.json"))]
    if not rows:
        raise ValueError("missing startup evidence")
    return dict(sessions=rows, launches=len(rows),
                public_media_absent_at_boundaries=sum(r["public_media"] is False for r in rows))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    args = parser.parse_args()
    print(json.dumps(summarize_runs(args.folder), indent=2))
