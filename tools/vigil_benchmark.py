"""Publish a local, offline performance chart from Vigil trace groups.

Example manifest:
{"title":"Vigil Engine","groups":[{"title":"Scene 1","note":"Fixed camera",
"runs":[{"trace":"session-a","label":"A","mode":"High"}]}]}

Each trace is a filename prefix with sibling .mem and .txt data from
vigil_frame_capture.py. Optional .skin, .start and SESSION-fps-*.csv provide
thermal and app data. Never embed guest logs, runtime paths or thread names.
"""
import argparse
import csv
import json
import re
from pathlib import Path
from statistics import mean

from vigil_frame_report import analyse, chip_level


def summarize(root, entry):
    name = entry["trace"]
    if not re.fullmatch(r"[A-Za-z0-9_-]+", name):
        raise ValueError("Trace identifiers must be local file prefixes")
    base = root / name
    meta = base.with_suffix(".json")
    hz = entry.get("hz")
    if hz is None:
        hz = json.loads(meta.read_text(encoding="utf-8-sig")).get("clock_ticks", 100) if meta.exists() else 100
    record = analyse(base, int(hz))
    surf = record["surface"]
    eng = record.get("engine", {})
    series = []
    for reading in record["thermal"]:
        sample = {k:v for k,v in reading.items() if k != "mono_ns"}
        if "mono_ns" in reading:
            sample["t"] = round((reading["mono_ns"] - surf["start_ns"])/1e9, 2)
            if not -5 <= sample["t"] <= len(surf["per_second"])+5:
                raise ValueError("Mismatched temperature trace for "+name)
        series.append(sample)
    initial, final = (series[0] if series else {}), (series[-1] if len(series)>1 else {})
    levels = [s["os_level"] for s in series if "os_level" in s]
    peak = eng.get("os_level_peak",max(levels, default=None))
    chip = max((value for s in series if (value := chip_level(s)) is not None), default=None)
    cpu = record["device_cpu"]
    count = int(eng.get("online_cores") or len(cpu))
    threads = record["threads"]
    # This is a workload band, not a guess at the role or name of a thread.
    workers = [t for t in threads[1:] if t["coverage"] >= .95 and 19 <= t["core_pct"] <= 60]
    waits = [w["runnable_wait_pct"] for w in workers if "runnable_wait_pct" in w]
    def mib(field, scale):
        return round(eng[field]/scale,1) if field in eng else None
    return dict(
        trace=name, label=entry.get("label", name), mode=entry.get("mode",""),
        fps=surf["fps"], frames=surf["count"], engine_fps=eng.get("fps"),
        p95_ms=surf["p95_ms"], max_ms=surf["max_ms"],
        skin_c=initial.get("skin_c"), end_skin_c=final.get("skin_c"),
        battery_c=initial.get("battery_c",eng.get("battery_c")), end_battery_c=final.get("battery_c"),
        os_peak=peak, os_min=eng.get("os_level_min", min(levels,default=None)), chip_peak=chip,
        hal_cpu_c=initial.get("hal_cpu_c"), hal_gpu_c=initial.get("hal_gpu_c"),
        hal_soc_c=initial.get("hal_soc_c"), cores=count, core_eq=record["core_equivalent"],
        app_pct=round(eng["cpu_pct"]/count,1) if count and "cpu_pct" in eng else None,
        heavy_pct=threads[0]["core_pct"] if threads else None, workers=len(workers),
        queue_pct=round(mean(waits),2) if waits and len(waits) == len(workers) else None,
        cpu_ms=eng.get("present_cpu_ms"), gpu_ms=eng.get("gpu_ms"),
        rss_mib=mib("rss_kib",1024), swap_mib=mib("swap_kib",1024),
        vk_mib=mib("vk_used_bytes",1048576), thread_window_s=record["window_s"],
        csv_clock=eng.get("timing"), csv_points=eng.get("samples",0), fluid_x=eng.get("fluid_x"),
        cpu_busy=cpu, seconds=surf["per_second"], thermal=series)


def collect(root, manifest):
    groups = []
    for group in manifest["groups"]:
        if not group["runs"]:
            raise ValueError("Group has no measurements")
        rows = [summarize(root, item) for item in group["runs"]]
        groups.append(dict(title=group["title"],note=group.get("note",""),runs=rows,
                           selected=next((i for i,r in enumerate(rows) if r["trace"] == group.get("selected")),0)))
    if not groups:
        raise ValueError("Manifest has no groups")
    return dict(title=manifest["title"],subtitle=manifest.get("subtitle",""),groups=groups)


def output(report, prefix):
    prefix.parent.mkdir(parents=True,exist_ok=True)
    template = Path(__file__).with_name("vigil_dashboard.html").read_text(encoding="utf-8")
    js = json.dumps(report, ensure_ascii=False, allow_nan=False, separators=(",",":")).replace("<",r"\u003c")
    if template.count("__VIGIL_DATA__") != 1:
        raise ValueError("Missing dashboard placeholder")
    prefix.with_suffix(".html").write_text(template.replace("__VIGIL_DATA__",js), encoding="utf-8")
    with prefix.with_suffix(".csv").open("w", newline="", encoding="utf-8-sig") as f:
        w = csv.writer(f)
        keys = [k for k in report["groups"][0]["runs"][0] if k not in ("seconds","cpu_busy","thermal")]
        width = max(len(r["seconds"]) for g in report["groups"] for r in g["runs"])
        w.writerow(["group"] + keys + ["fps_s"+str(i+1) for i in range(width)])
        for group in report["groups"]:
            for row in group["runs"]:
                fields = [group["title"]] + [row[k] for k in keys] + row["seconds"] + [None]*(width - len(row["seconds"]))
                w.writerow(["'"+v if isinstance(v,str) and v.lstrip().startswith(("=","-","+","@")) else v
                            for v in fields])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--manifest", type=Path, required=True)
    parser.add_argument("--root",type=Path,required=True)
    parser.add_argument("--out",type=Path,required=True,help="Output path without file extension")
    args = parser.parse_args()
    doc = collect(args.root,json.loads(args.manifest.read_text(encoding="utf-8-sig")))
    output(doc, args.out)
    print(sum(len(g["runs"]) for g in doc["groups"]), "validated traces")


if __name__ == "__main__":
    main()
