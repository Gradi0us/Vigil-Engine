"""Offline R38 measurement. Validate S17, Full Driver pairs or Android presentation traces."""
import argparse
import hashlib
import json
import math
from pathlib import Path
import re
from statistics import median

if __package__:
    from .s17_bench import parse_guest
    from .vigil_frame_report import presented, heat_snapshots
else:
    from s17_bench import parse_guest
    from vigil_frame_report import presented, heat_snapshots


def require(condition, message):
    if not condition:
        raise ValueError(message)


def read_json(path):
    return json.loads(path.read_text(encoding="utf-8-sig"))


def digest(raw):
    return hashlib.sha256(raw).hexdigest()


def check_sha(value):
    require(isinstance(value, str) and re.fullmatch("[a-f0-9]{64}", value), "invalid SHA-256")
    return value


def checked_log(path, expected):
    raw = path.read_bytes()
    require(digest(raw) == check_sha(expected), f"changed log {path.name}")
    return raw


def summary(samples):
    center = median(samples)
    return dict(n=len(samples), median=center, mad=median(abs(v-center) for v in samples))


def delta(before, after):
    a, b = summary(before), summary(after)
    x, y = a["median"], b["median"]
    return dict(before=a, after=b, delta_pct=round(100*(y/x-1), 3) if x else None)


def fixture(raw, name):
    """Whole initializer-thread counters at exit. WOW32 may omit event=image."""
    samples = parse_guest(raw, name, 64 if name.endswith("x64") else 32)
    cpu = re.findall(rb"^\[R315CPU\] cache=([01]) strict=([01]) tso=([01])\r?$", raw, re.M)
    jit = re.findall(rb"^\[R315JIT\] phase=exit build_us=(\d+) restore_us=(\d+) "
                     rb"clear_us=(\d+) link_us=(\d+)\r?$", raw, re.M)
    require(len(cpu) == len(jit) == 1 and raw.count(b"[R315CPU]") == 1 and
            raw.count(b"[R315JIT] phase=exit") == 1, f"{name}: ambiguous or absent JIT data")
    start = re.findall(rb"^\[R182\] ms=(\d+) pid=(\d+) .+ event=start code=00000000\r?$", raw, re.M)
    end = re.findall(rb"^\[R182\] ms=(\d+) pid=(\d+) .+ event=exit code=00000000\r?$", raw, re.M)
    require(len(start) == len(end) == 1 and start[0][1] == end[0][1]
            and raw.index(b"event=start ") < raw.index(b"[R315CPU]") < raw.index(b"event=exit ")
            < raw.index(b"[R315JIT] phase=exit"),
            f"{name}: mixed process")
    span_ms = int(end[0][0]) - int(start[0][0])
    stages = dict(zip(("build_us", "restore_us", "clear_us", "link_us"), map(int, jit[0])))
    total = sum(stages.values())
    require(span_ms >= 0 and 0 < total <= 1000*(span_ms+1), f"{name}: invalid JIT timing")
    flags = dict(zip(("cache", "strict", "tso"), map(int, cpu[0])))
    return flags, dict(guest_us=median(samples), jit_exit_us=total, **stages, process_ms=span_ms)


CASES = ("s17_cpu_x64", "s17_fs_x64", "s17_cpu_x86", "s17_fs_x86")


def s17(directory):
    doc = read_json(directory/"results.json")
    files = doc["files"]
    binaries = {name: check_sha(files[name]) for name in ("libvigilengine.so", "libvigilrun.so")}
    exes, measurements, logs, modes = {}, {}, [], {}
    for name in CASES:
        key = name+"-vivo"
        exes[name] = check_sha(files[name+".exe"])
        entry = doc["results"][key]
        require(type(entry["rc"]) is int and entry["rc"] == 0 and entry.get("issues", []) == [],
                f"{name}: failed runner")
        raw = checked_log(directory/(key+".log"), entry["log_sha"])
        logs.append(entry["log_sha"])
        modes[name], measurements[name] = fixture(raw, name)
    return dict(apk=check_sha(doc["apk"]), libraries=binaries, exes=exes, modes=modes,
                env=doc.get("env", ""), logs=logs, data=measurements)


def compare_s17(before, after):
    require(len(before) == len(after) > 0, "supply equal non-empty run groups")
    a, b = [[s17(path) for path in group] for group in (before, after)]
    hashes = [h for r in a+b for h in r["logs"]]
    require(len(set(hashes)) == len(hashes), "duplicate fixture log")
    for group in (a, b):
        for r in group:
            require(r["apk"] == group[0]["apk"] and r["libraries"] == group[0]["libraries"],
                    "mixed builds within a group")
            for key in ("exes", "modes", "env"):
                require(r[key] == a[0][key], f"incompatible {key}")
    data = {}
    for name in CASES:
        data[name] = {k: delta(*[[r["data"][name][k] for r in group] for group in (a, b)])
                      for k in a[0]["data"][name]}
    return dict(kind="S17", before_apk=a[0]["apk"], after_apk=b[0]["apk"],
                same_native_libraries=a[0]["libraries"] == b[0]["libraries"],
                exes=a[0]["exes"], modes=a[0]["modes"], metrics=data,
                note="Initializer-thread counters at exit. Guest work and JIT overlap. Descriptive only.")


DRIVER = {
    "off": ("he.driver=0;he.dichvu=0;ban.chung=0", ""),
    "full": ("he.driver=1;he.dichvu=1;ban.chung=1", "VIGIL_HID_REPORTS=1 VIGIL_SHARED_EVENTS=1"),
}


def compare_driver(directory):
    """Each pair contains each mode once. Discard only the first warmup pair."""
    rows = read_json(directory/"driver.json")
    require(isinstance(rows, list) and len(rows) >= 8 and len(rows) % 4 == 0,
            "need full pairs and one warmup pair")
    runs = len(rows)//2
    data, hashes, flags = {}, set(), {}
    for row in rows:
        index, mode, name = row["i"], row["mode"], row["name"]
        require(type(index) is int and 0 <= index < runs and name in CASES[:2] and
                mode in DRIVER and (row["flags"], row["extra"]) == DRIVER[mode], "bad driver config")
        key = (index, name)
        sha = row["log_sha256"]
        require(key not in data and sha not in hashes, "duplicate row or log")
        hashes.add(sha)
        raw = checked_log(directory/f"{index:02d}-{mode}-{name}.log", sha)
        cpu, metrics = fixture(raw, name)
        require(flags.setdefault(name, cpu) == cpu, "mixed CPU modes")
        require(parse_guest(raw, name, 64) == row["cpu_or_fs_us"] and
                metrics["guest_us"] == row["median"], "conflicting sample data")
        temp = row["temperature"]
        require(type(temp) is int and -400 <= temp <= 1000, "invalid battery reading")
        data[key] = (mode, dict(**metrics, battery_c=temp/10))
    groups = {name: {"off": [], "full": []} for name in CASES[:2]}
    for i in range(runs):
        mode = data[i, CASES[0]][0]
        require(mode == data[i, CASES[1]][0], "inconsistent pair mode")
        if i % 2:
            require(mode != data[i-1, CASES[0]][0], "unbalanced pair")
        if i >= 2:
            for name in groups:
                groups[name][mode].append(data[i, name][1])
    result = {}
    for name, modes in groups.items():
        a, b = modes["off"], modes["full"]
        result[name] = {key: delta([r[key] for r in a], [r[key] for r in b])
                        for key in a[0] if key != "battery_c"}
        result[name]["battery_c"] = {mode: summary([r["battery_c"] for r in rows])
                                     for mode, rows in modes.items()}
    return dict(kind="Full Driver", before="off", after="full", warmup_pairs=1,
                pairs=runs//2-1, metrics=result, note="Within-capture only, no APK or EXE identity in driver.json.")


def frame_trace(base):
    """Recalculate both nearest-rank interval quantiles from the presentation ring."""
    path = base.with_suffix(".txt")
    surface = presented(path)  # Validates overlap, boundaries and capture duration.
    meta = read_json(base.with_suffix(".json"))
    stored = meta["surface"]
    require(all(surface[key] == stored[key] for key in ("count", "start_ns", "per_second", "p95_ms", "max_ms")),
            "mismatched trace metadata")
    require(meta["sample"] in ("walk", "static"), "unknown movement")
    seconds = len(surface["per_second"])
    start = surface["start_ns"]
    end = start+seconds*10**9
    raw = path.read_bytes()
    frames = sorted({int(x) for x in re.findall(rb"^[ \t]*\d+[ \t]+(\d+)[ \t]+\d+[ \t]*\r?$", raw, re.M)
                     if start <= int(x) < end})
    require(len(frames) == surface["count"], "inconsistent presentation count")
    gaps = sorted(y-x for x, y in zip(frames, frames[1:]))

    def percentile(p):
        return round(gaps[math.ceil(p*len(gaps)/100)-1]/1e6, 3)

    require(percentile(95) == surface["p95_ms"], "inconsistent p95")
    heat = heat_snapshots(base.with_suffix(".skin"))
    stamps = [s.get("mono_ns") for s in heat]
    require(all(t is not None and start-5e9 <= t <= end+5e9 for t in stamps)
            and all(a < b for a, b in zip(stamps, stamps[1:])), "misaligned thermal capture")
    sensors = {}
    for key in ("skin_c", "battery_c", "hal_cpu_c", "hal_gpu_c", "hal_soc_c", "os_level"):
        values = [s[key] for s in heat if key in s]
        if values:
            sensors[key] = dict(n=len(values), first=values[0], last=values[-1], peak=max(values))
    # The distribution uses only complete gaps. A freeze crossing the right
    # boundary could be absent from p95 and max_ms, so preserve the edges too.
    longest_hold = max(gaps[-1], frames[0]-start, end-frames[-1])
    return dict(trace_sha256=digest(raw), package=meta.get("package"), sample=meta["sample"],
                seconds=seconds, frames=len(frames), presented_fps=surface["fps"],
                p50_ms=percentile(50), p95_ms=percentile(95), max_ms=surface["max_ms"],
                longest_hold_in_window_ms=round(longest_hold/1e6, 3),
                zero_frame_seconds=surface["per_second"].count(0), thermal=sensors)


def compare_frames(before, after):
    a, b = frame_trace(before), frame_trace(after)
    require(a["trace_sha256"] != b["trace_sha256"], "duplicate trace")
    require(a["package"] in ("com.vigil.pc", "com.vigil.engine") and
            all(a[k] == b[k] for k in ("package", "sample", "seconds")), "incompatible frame traces")
    return dict(before=a, after=b,
                delta_pct={k: round((b[k]/a[k]-1)*100, 3) if a[k] else None
                           for k in ("presented_fps", "p50_ms", "p95_ms")},
                note="Single observation per build. Confirm same device, game, camera, settings and FluidMotion manually.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    bench = commands.add_parser("s17")
    for group in ("--before", "--after"):
        bench.add_argument(group, nargs="+", type=Path, required=True)
    commands.add_parser("driver").add_argument("directory", type=Path)
    frames = commands.add_parser("frames")
    frames.add_argument("prefix", type=Path)
    frames.add_argument("candidate", nargs="?", type=Path)
    args = parser.parse_args()
    try:
        if args.command == "s17":
            result = compare_s17(args.before, args.after)
        elif args.command == "driver":
            result = compare_driver(args.directory)
        else:
            result = (compare_frames(args.prefix, args.candidate) if args.candidate
                      else frame_trace(args.prefix))
        print(json.dumps(result, indent=2, allow_nan=False))
    except (KeyError, OSError, TypeError, ValueError) as exc:
        parser.error(str(exc))


if __name__ == "__main__":
    main()
