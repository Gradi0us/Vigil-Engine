"""Analyse 20 or 36 s presentation, load and thermal traces from any Vigil game.

Read /proc/stat and per-thread schedstat independently of the FPS HUD. Android
thread scheduler times are cumulative nanoseconds. They are not percentages
of total device capacity. Never attribute the non-runnable remainder to GPU
without a separate GPU measurement.
"""
import argparse
import csv
import json
import math
import re
from pathlib import Path
from statistics import mean


def _block(s, a, b):
    return s.split(a + "\n", 1)[1].split(b, 1)[0] if a + "\n" in s and b in s else ""


def sample_data(s):
    tasks = {}
    for l in _block(s, "threads_begin", "threads_end").splitlines():
        line = re.fullmatch(r"(\d+) \((.*)\) (.+)", l)
        if not line:
            continue
        f = line[3].split()
        if len(f) < 37:
            continue
        tasks[int(line[1])] = dict(name=line[2], birth=int(f[19]), cpu=int(f[36]),
                                   ticks=int(f[11])+int(f[12]), sys=int(f[12]))
    for l in _block(s, "sched_start", "sched_end").splitlines():
        cols = l.split()
        if len(cols) != 4 or not all(x.isdigit() for x in cols):
            continue
        tid, run, wait, switches = map(int, cols)
        if tid in tasks:
            tasks[tid].update(run=run, wait=wait, switches=switches)
    cpus = {}
    for l in s.splitlines():
        f = l.split()
        if len(f) >= 9 and re.fullmatch(r"cpu\d+", f[0]):
            cpus[int(f[0][3:])] = list(map(int, f[1:9]))
    return tasks, cpus

def trace(path, hz=100):
    """Aggregate matched thread lifetimes. A reused TID is not one worker."""
    text = path.read_text(encoding="utf-8", errors="replace").replace("\r", "")
    stamps = list(re.finditer(r"^(\d{10,}) \d{10,}$", text, re.M))
    if len(stamps) < 2 or hz <= 0:
        raise ValueError("Need at least two device-monotonic samples and a positive tick rate")
    samples = []
    for i, m in enumerate(stamps):
        end = stamps[i+1].start() if i + 1 < len(stamps) else len(text)
        block = text[m.end():end]
        if "threads_end" not in block or ("sched_start" in block and "sched_end" not in block):
            continue
        tasks, cores = sample_data(block)
        if tasks and cores:
            samples.append((int(m[1]), tasks, cores))
    if len(samples) < 2:
        raise ValueError("No complete per-thread sample pair")
    wall = samples[-1][0] - samples[0][0]
    loads = {}
    for i in samples[0][2].keys() & samples[-1][2].keys():
        diff = [b-a for a, b in zip(samples[0][2][i], samples[-1][2][i])]
        if min(diff) >= 0 and sum(diff):
            loads[i] = round(100*(1-(diff[3]+diff[4])/sum(diff)), 2)
    agg = {}
    for (t0, before, _), (t1, after, _) in zip(samples, samples[1:]):
        if t1 <= t0:
            raise ValueError("Unordered timestamps")
        for tid in before.keys() & after.keys():
            x, y = before[tid], after[tid]
            if x["birth"] != y["birth"] or y["ticks"] < x["ticks"]:
                continue
            row = agg.setdefault((tid,y["birth"]), dict(tid=tid, name=y["name"],
                tick=0, sys=0, run=0, wait=0, sched=0, covered=0, cores=set()))
            row["tick"] += y["ticks"]-x["ticks"]
            row["sys"] += y["sys"]-x["sys"]
            row["covered"] += t1-t0
            row["cores"].add(y["cpu"])
            if ("run" in x and "run" in y and y["run"] >= x["run"]
                    and y["wait"] >= x["wait"] and y["run"]+y["wait"]):
                row["run"] += y["run"]-x["run"]
                row["wait"] += y["wait"]-x["wait"]
                row["sched"] += t1-t0
    threads = []
    for r in agg.values():
        a = dict(tid=r["tid"], name=r["name"], last_cpu_samples=sorted(r["cores"]),
                 coverage=round(r["covered"]/wall,3),
                 core_pct=round(1e11*r["tick"]/wall/hz,2),
                 system_pct=round(1e11*r["sys"]/wall/hz,2))
        if r["sched"] >= .95*wall:
            a["running_pct"] = round(100*r["run"]/r["sched"],2)
            a["runnable_wait_pct"] = round(100*r["wait"]/r["sched"],2)
            a["other_pct"] = round(100*(1-(r["run"]+r["wait"])/r["sched"]),2)
        threads.append(a)
    threads.sort(key=lambda x: -x["core_pct"])
    return dict(window_s=round(wall/1e9,3), samples=len(samples), device_cpu=loads,
                core_equivalent=round(sum(t["core_pct"] for t in threads)/100,2),
                threads=threads)


def presented(path):
    """Dedupe SurfaceFlinger ring buffers and trim only input overhead."""
    text = path.read_text(encoding="utf-8").replace("\r","")
    limits = re.findall(r"^(\d{10,}) \d{10,}$", text, re.M)
    if len(limits) != 2:
        raise ValueError("Expected two monotonic time boundaries")
    a, b = map(int, limits)
    duration = next((s for s in (20,36) if -20_000_000 <= b-a-s*10**9 <= 600_000_000), None)
    if duration is None:
        raise ValueError("Sample duration outside 20 s or 36 s tolerance")
    a += (b - a - duration*10**9) // 2
    b = a + duration*10**9
    seen = set()
    high = 0
    for part in re.split(r"^\d+[ \t]*$", text, flags=re.M):
        current = {int(t) for t in re.findall(r"^[ \t]*\d+[ \t]+(\d+)[ \t]+\d+[ \t]*$", part, re.M)
                   if 0 < int(t) < 2**62}
        if not current:
            continue
        newest = max(current)
        if seen and high < b and newest >= a and current.isdisjoint(seen):
            raise ValueError("Non-overlapping SurfaceFlinger buffers. Poll more often and retake sample.")
        seen.update(current)
        high = max(newest, high)
    times = sorted(seen)
    if len(times)<2 or times[0] >= a or times[-1] < b:
        raise ValueError("SurfaceFlinger range does not bracket measurement")
    frames = [x for x in times if a <= x < b]
    gaps = sorted((y-x)/1e6 for x,y in zip(frames, frames[1:]))
    if not gaps:
        raise ValueError("Fewer than two frames")
    buckets = [0] * duration
    for frame in frames:
        buckets[(frame-a)//1_000_000_000] += 1
    # Nearest-rank percentiles are one-based, including exact multiples of 20 gaps.
    rank = math.ceil(.95 * len(gaps))
    return dict(start_ns=a, count=len(frames), fps=len(frames)/duration, per_second=buckets,
                p95_ms=round(gaps[rank-1],3), max_ms=round(gaps[-1],3))


def numeric(value, lower=-math.inf, upper=math.inf):
    try:
        n = float(value)
    except (TypeError, ValueError):
        return None
    return n if math.isfinite(n) and lower <= n <= upper else None


def heat_sample(block):
    """A SKIN reading is not the SoC temperature or the Android severity."""
    result = {}
    stamp = re.search(r"^(\d{10,}) \d{10,}$", block, re.M)
    if stamp:
        result["mono_ns"] = int(stamp[1])
    for key, pattern, scale, bounds in [
        ("battery_c", r"^\s*temperature:\s*(-?\d+)\s*$", .1, (-40,100)),
        ("os_level", r"^\s*Thermal Status:\s*([0-6])\s*$", 1, (0,6))
    ]:
        match = re.search(pattern, block, re.M | re.I)
        if match:
            v = numeric(int(match[1]) * scale, *bounds)
            if v is not None:
                result[key] = round(v, 1)
    section = re.split(r"Current temperatures from HAL:", block, flags=re.I)
    if len(section) > 1:
        for i, name in [(0,"CPU"), (1,"GPU"), (13,"SOC")]:
            raw = re.findall(r"Temperature\{mValue=([^,]+), mType=" + str(i) +
                             r", mName=" + name + r", mStatus=([^}]+)\}", section[-1])
            if len(raw) != 1:
                continue
            key = "hal_" + name.lower()
            if (c := numeric(raw[0][0], -40, 150)) is not None:
                result[key + "_c"] = round(c, 3)
            if re.fullmatch(r"[0-6]", raw[0][1]):
                result[key + "_level"] = int(raw[0][1])
    # Historical Vivo probes saved exactly two SKIN rows, cache then HAL.
    # A lone, unlabelled value has unknown age. Do not use it as live.
    sensors = re.findall(r"Temperature\{mValue=([^,]+), mType=3, mName=([^,]+),", section[-1])
    if len(section) == 1:
        if len(sensors) != 2 or any(name != "SKIN" for _, name in sensors):
            return result
        sensors = sensors[-1:]
    readings = [(name, c) for raw, name in sensors if (c := numeric(raw, -40, 110)) is not None]
    if readings:
        # A named aggregate SKIN takes precedence over vendor zones.
        preferred = [v for name,v in readings if name.upper() == "SKIN"]
        if preferred or len(readings) == 1:
            result["skin_c"] = round((preferred or [readings[0][1]])[0], 3)
    return result


def chip_level(sample):
    # Do not infer severity from °C. Thresholds differ between vendors.
    return max((sample[key] for key in ("hal_cpu_level","hal_gpu_level","hal_soc_level")
                if key in sample), default=None)


def heat_snapshots(path):
    if not path.is_file():
        return []
    src = path.read_text(encoding="utf-8", errors="replace").replace("\r","")
    return [sample for block in re.split(r"(?=^\d{10,} \d{10,}$)",src,flags=re.M)
            if (sample := heat_sample(block))]


def engine_metrics(rows, start_ns, epoch_ns=None, duration=20):
    """Use Android's monotonic timestamp when present; only approximate legacy logs."""
    selected = []
    for r in rows:
        stamp = r.get("mono_ns")
        if stamp is not None:
            if not stamp.isdigit():
                continue
            ns = int(stamp)
        elif epoch_ns is not None and (r.get("giay") or "").isdigit():
            ns = int(r["giay"]) * 1_000_000_000 + epoch_ns
        else:
            continue
        if start_ns <= ns < start_ns + duration*10**9:
            selected.append(r)
    metrics = {"samples":len(selected)}
    if not selected:
        return metrics
    metrics["timing"] = "mono_ns" if "mono_ns" in selected[0] else "legacy"
    for k in ("fps","present_cpu_ms","present_ngu_ms","gpu_ms","cpu_pct","rss_kib",
              "swap_kib","vk_used_bytes","luong_goi_y","fluid_x","online_cores","battery_c"):
        bounds = (-40,100) if k == "battery_c" else (0,math.inf)
        values = [v for r in selected if (v:=numeric(r.get(k), *bounds)) is not None]
        if values:
            metrics[k] = round(mean(values),3)
    levels = [int(r["muc_nhiet"]) for r in selected if re.fullmatch("[0-6]",r.get("muc_nhiet") or "")]
    if levels:
        metrics.update(os_level_peak=max(levels), os_level_min=min(levels))
    return metrics


def analyse(base, hz=100):
    cpu = trace(base.with_suffix(".mem"), hz)
    data = dict(label=base.name, **cpu)
    data["thermal"] = heat_snapshots(base.with_suffix(".skin"))
    lat = base.with_suffix(".txt")
    if lat.exists():
        data["surface"] = surface = presented(lat)
        label = base.name.rsplit("-", 1)[0]
        start = base.parent/(label + ".start")
        fps_log = list(base.parent.glob(label + "-fps-*.csv"))
        if len(fps_log)==1:
            epoch_ns = int(start.read_text().split()[0]) if start.is_file() else None
            with fps_log[0].open(encoding="utf-8-sig",newline="") as f:
                data["engine"] = engine_metrics(csv.DictReader(f), surface["start_ns"], epoch_ns,
                                                len(surface["per_second"]))
    return data


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("trace", type=Path, nargs="+", help="paths to *.mem")
    ap.add_argument("--hz", type=int, default=100, help="device getconf CLK_TCK")
    ns = ap.parse_args()
    print(json.dumps([analyse(f, ns.hz) for f in ns.trace], indent=2))
