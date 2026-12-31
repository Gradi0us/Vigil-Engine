"""Compare sanitized vivo_r21 OTG sidecars from one executable, offline.

Usage: python tools/compare_otg_runs.py DIR normal hist audit fresh \
    --process-exit normal=2301 --host-exit normal=0

Use the exact Windows process_exit for --process-exit and the Python collector's
status for --host-exit. Neither the collector status nor an Android low byte is
a Windows result. Normal launches have no guest exit in old evidence JSON.
The caller must verify executable identity separately for those legacy runs.
"""
import argparse
from datetime import datetime
import json
from pathlib import Path
import re


MODES = {"off": "normal", "on": "history", "apis": "audit",
         "apis-fresh": "fresh", "cpu-cold": "cold", "cpu-strict": "strict"}
STAGES = ("top_level_created", "top_level_shown", "graphics_device_calls",
          "graphics_device_ok", "dns_ok", "send_positive", "recv_positive",
          "local_low_requested", "output_log_open")


ENTRY_STAGES = ("graphics_device_entered", "dxgi_factory_entered", "waitable_timer_set",
                "waitable_timer_cancel", "create_directory_ex")


SYSTEM_STAGES = (
    "scm_open", "service_open", "service_create", "service_start", "service_status",
    "nt_load_driver", "device_io_control", "nt_device_io_control", "setup_class_devices",
    "query_dos_device", "volume_query", "process_create", "library_load", "file_create_open",
    "wait_registration",
)


def uint(value):
    if type(value) is not int or value < 0 or value >= 2**64:
        raise ValueError("expected an unsigned counter")
    return value


def code(value):
    if isinstance(value, str) and re.fullmatch(r"0[xX][0-9a-fA-F]{1,8}|[0-9]{1,10}", value):
        value = int(value, 16 if value.lower().startswith("0x") else 10)
    if uint(value) > 0xffffffff:
        raise ValueError("exit outside DWORD range")
    return f"0x{value:08x}"


def read(path):
    obj = json.loads(path.read_text(encoding="utf-8-sig"))
    if not isinstance(obj, dict):
        raise ValueError("invalid sidecar object")
    return obj


def timeline(direct, mode):
    end = uint(direct["elapsed_ms"])
    out = dict(image_to_exit_ms=end)
    if "image_load" in direct:
        out["start_to_image_ms"] = uint(direct["image_load"]["start_to_image_ms"])
    if "last_observed_close_ms" in direct:
        close = uint(direct["last_observed_close_ms"])
        if close > end:
            raise ValueError("socket close after exit")
        out.update(last_observed_close_ms=close, close_to_exit_ms=end-close)
    if "wait_registration_ms" in direct:
        waits = [uint(v) for v in direct["wait_registration_ms"]]
        if waits != sorted(waits) or any(v > end for v in waits):
            raise ValueError("inconsistent wait chronology")
        out["wait_registration_ms"] = waits
    if "startup_jit" in direct:
        jit = direct["startup_jit"]
        if mode in ("strict", "cold") and (jit["cache"] is not False or
                                           jit["strict"] is not (mode == "strict")):
            raise ValueError("unexpected JIT policy")
        out["jit_main_us"] = uint(jit["main_total_us"])
    return out


def audit(path):
    data = read(path)
    if len(data["reports"]) != 1:
        raise ValueError("expected one audited process")
    report = data["reports"][0]
    exit_code = code(report["exit"])
    counts = data["exit_counts"]
    if counts != {exit_code: 1} or type(counts[exit_code]) is not int:
        raise ValueError("inconsistent audit exit count")
    stages = report["stages"]
    missing = [key for key in STAGES if key not in stages]
    if missing:
        raise ValueError("missing audit counters " + ", ".join(missing))
    keys = STAGES
    if any(key in stages for key in ENTRY_STAGES):
        if not all(key in stages for key in ENTRY_STAGES):
            raise ValueError("incomplete v4 audit counters")
        keys += ENTRY_STAGES
    if any(key in stages for key in SYSTEM_STAGES):
        if keys == STAGES or not all(key in stages for key in SYSTEM_STAGES):
            raise ValueError("incomplete v5 audit counters")
        keys += SYSTEM_STAGES
    return exit_code, {key: uint(stages[key]) for key in keys}


def compare(root, tags, process=None, host=None):
    """Keep unobserved results null. Compare fresh C only to a standard audit."""
    process, host = process or {}, host or {}
    if not tags or len(set(tags)) != len(tags) or (set(process) | set(host)) - set(tags):
        raise ValueError("expected unique tags and matching exit labels")
    identity = None
    rows = []
    for tag in tags:
        if not re.fullmatch(r"[A-Za-z0-9_-]{1,60}", tag):
            raise ValueError("invalid run tag")
        meta = read(root / (tag + ".evidence.json"))
        if (meta["source"] != "OTG" or meta["qa_close_requested"] is not False or
                meta["restored_after_child_exit"] or
                meta["launch_notices"] != {"events": [], "dropped": 0}):
            raise ValueError(f"{tag}: expected a direct, unforced OTG run")
        digest = meta["apk_sha256"].lower()
        if not re.fullmatch(r"[a-f0-9]{64}", digest) or not uint(meta["build"]):
            raise ValueError("invalid build identity")
        current = (meta["build"], digest, meta["profile"], meta["external_selected"],
                   meta["hud_requested"], meta["temp_requested"], meta.get("exe_sha256"))
        if identity is not None and current != identity:
            raise ValueError("different build, APK digest, executable or launch configuration")
        identity = current
        since = meta["since"]
        # Device timestamps have no year or timezone. Preserve input order.
        if not re.fullmatch(r"[0-9]{4}/[0-9]{6}", since):
            raise ValueError("invalid device timestamp")
        datetime.strptime("2000" + since, "%Y%m%d/%H%M%S")
        mode = MODES[meta["history_requested"]]
        if meta.get("fresh_prefix_verified", False) is not (mode == "fresh"):
            raise ValueError(f"{tag}: inconsistent fresh C evidence")
        guest, counters, clock = None, None, None
        if mode in ("audit", "fresh"):
            guest, counters = audit(root / (tag + ".apis.json"))
        if "direct_exit" in meta:
            direct = meta["direct_exit"]
            if guest and guest != code(direct["exit"]):
                raise ValueError(f"{tag}: conflicting audit and history exits")
            guest = code(direct["exit"])
            clock = timeline(direct, mode)
        if tag in process:
            supplied = code(process[tag])
            if guest and supplied != guest:
                raise ValueError(f"{tag}: inconsistent Windows process_exit")
            guest = supplied
        rows.append(dict(tag=tag, mode=mode, since=since, guest_exit=guest,
                         collector_exit=uint(host[tag]) if tag in host else None,
                         timing=clock, stages=counters))

    pairs = []
    for base in (r for r in rows if r["mode"] == "audit"):
        for fresh in (r for r in rows if r["mode"] == "fresh"):
            if base["stages"].keys() != fresh["stages"].keys():
                raise ValueError("incompatible audit counters")
            pairs.append(dict(standard=base["tag"], fresh=fresh["tag"],
                              same_guest_exit=base["guest_exit"] == fresh["guest_exit"],
                              fresh_minus_standard={k: fresh["stages"][k]-base["stages"][k]
                                                    for k in base["stages"]}))
    codes = {r["guest_exit"] for r in rows}
    agreement = None if None in codes or len(rows) < 2 else len(codes) == 1
    return dict(build=identity[0], apk_sha256=identity[1], exe_sha256=identity[-1],
                all_guest_exits_equal=agreement, runs=rows, fresh_comparisons=pairs)


def overrides(entries):
    result = {}
    for entry in entries:
        tag, _, value = entry.partition("=")
        if tag in result:
            raise ValueError("duplicate exit label")
        result[tag] = int(code(value), 16)
    return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    parser.add_argument("tags", nargs="+")
    parser.add_argument("--process-exit", action="append", default=[], metavar="TAG=DWORD")
    parser.add_argument("--host-exit", action="append", default=[], metavar="TAG=STATUS")
    args = parser.parse_args()
    try:
        print(json.dumps(compare(args.directory, args.tags, overrides(args.process_exit),
                                 overrides(args.host_exit)), indent=2))
    except (OSError, KeyError, TypeError, ValueError, AttributeError) as error:
        parser.error(str(error))
