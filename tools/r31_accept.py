"""Regrade raw J evidence and summarize K without distributing private logs."""
import argparse
from collections import Counter
import json
from pathlib import Path
import re
import zipfile
from compare_game21 import verify_env
from compare_r1882 import launch
from network_r27 import collect
from r31_qa import CASES, EXCLUSIVE, LIBS, grade, sha, dxbc, replay_mask


def fl111_errors(spec, log, result, android):
    """Extra production requirements, separate from a probe's own pass/fail."""
    errors = []
    tag = spec["tag"]
    row = result["summary"]
    if row.get("level") != "b100":
        errors.append("FL11_1 required")
    # Every current probe carries an explicit disposition, including those for
    # which grade() only checks the field when present.
    marker = {"QA712":"skipped", "QA715":"skipped", "QA720":"diagnostic"}.get(tag, "blocked")
    if row.get(marker) != "0":
        errors.append(marker+" nonzero or missing")
    if re.search(r"\[R31_RASTER16\]|VIGIL_R31_RASTER16\s*=\s*1|--diagnostic-raster16\b", log, re.I):
        errors.append("raster16 diagnostic")
    for line in log.splitlines():
        if not line.strip().startswith(tag+" "):
            continue
        if re.search(r"\b(?:blocked|skipped|diagnostic)=(?!0(?:\s|$))", line):
            errors.append("blocked, skipped or diagnostic")
        if " checks=" in line or " only=" in line:
            tokens = line.split()[1:]
            if (any(not re.fullmatch(r"\w+=\w+", token) for token in tokens)
                    or len({token.split("=")[0] for token in tokens}) != len(tokens)):
                errors.append("malformed or duplicate probe fields")
    if not android:
        return errors
    caps = result["capabilities"]
    if not caps:
        return errors + ["missing Android capabilities"]
    # QA693 creates an exclusive device, then a fallback-capable device. Both
    # must select 11_1. QA713 deliberately negotiates lower levels in between.
    selections = [c.get("selected") for c in caps]
    high = str(0xb100)
    if (selections[0] != high or selections[-1] != high or
            (tag != "QA713" and any(value != high for value in selections)) or
            (tag == "QA693" and len(caps) != 2)):
        errors.append("Android FL11_1 selection")
    for c in caps:
        try:
            replay_mask(c)
            if (int(c["top"]) < 0xb100 or c["required"] != "511"
                    or c["partial"] != "0" or c["missing"] != "0" or c["formats_missing"] != "0"
                    or int(c["samples"]) & 29 != 29 or int(c["threads"]) < 1024
                    or not re.fullmatch(r"[0-9a-f]{32}", c["uuid"])
                    or any(not c[k].isdecimal() for k in ("vendor","device","driver","api","selected"))):
                raise ValueError
        except (ValueError, KeyError):
            errors.append("incomplete Android FL11_1 capabilities")
            break
    return errors


def graphics(folder, root, apk):
    doc = json.loads((folder/"report.json").read_bytes())
    if (doc.get("apk_sha256") != sha(apk.read_bytes()) or doc.get("windows") is not True or
            doc.get("diagnostic_raster16") is not False or type(doc.get("rounds")) is not int or
            doc["rounds"] < 3 or "error" in doc or not isinstance(doc.get("runs"), dict) or
            not isinstance(doc.get("cases"),dict) or set(doc["cases"]) - set(CASES)):
        raise ValueError("Requires matching, complete production-mode Windows + Android evidence")
    with zipfile.ZipFile(apk) as z:
        for lib in LIBS:
            if sha(z.read("lib/arm64-v8a/"+lib)) != doc["libraries"][lib]:
                raise ValueError("APK runtime mismatch")
    result, expected = {}, set()
    for name,spec in CASES.items():
        exe = root/(name+".exe")
        ready = name in doc["cases"] and exe.is_file()
        if ready:
            data = exe.read_bytes()
            case = doc["cases"][name]
            if (sha(data)!=case["sha256"] or dxbc(data)!=case["dxbc"] or case["spec"]!=spec
                    or len(case["dxbc"]) != spec.get("containers",len(case["dxbc"]))
                    or len(case["dxbc"]) < len(spec.get("stages", []))):
                raise ValueError("Probe mismatch "+name)
        errors, levels = Counter(), Counter()
        count = probe_passed = 0
        missing = []
        for n in range(doc["rounds"]):
            for phase in ("cold","warm"):
                oracle = None
                for target in ("windows","android"):
                    key = f"{name}-{n}-{phase}-{target}"
                    expected.add(key)
                    path = folder/(key+".log")
                    if not ready or key not in doc["runs"] or not path.is_file():
                        missing.append(key)
                        errors["missing case, executable, run or log"] += 1
                        if target == "android":
                            levels["missing"] += 1
                        continue
                    row = doc["runs"][key]
                    if ((row["case"],row["phase"],row["round"],row["target"]) != (name,phase,n,target)
                            or type(row.get("exit")) is not int or type(row.get("ok")) is not bool):
                        raise ValueError("Session mismatch "+key)
                    log = path.read_text(encoding="utf8")
                    if "[R31_RASTER16]" in log:
                        raise ValueError("Diagnostic path in production run")
                    if target=="android" and spec["tag"] in EXCLUSIVE and oracle is None:
                        # The paired Windows log might be missing even when the
                        # original run had one. Never promote an unpaired run.
                        errors["missing valid Windows FL11_1 reference"] += 1
                        levels["unpaired"] += 1
                        continue
                    r = grade(spec,log,row["exit"],target=="android",oracle)
                    if r["ok"]!=row["ok"] or r["buffer_sha256"]!=row["buffer_sha256"]:
                        raise ValueError("Inconsistent result "+key)
                    strict = fl111_errors(spec,log,r,target=="android")
                    if target=="windows":
                        if r["ok"] and not strict:
                            oracle = r["readback"]
                    else:
                        levels[r["summary"].get("level","missing")]+=1
                        if oracle is None:
                            strict.append("missing valid Windows FL11_1 reference")
                    probe_passed+=int(r["ok"])
                    count+=int(r["ok"] and not strict)
                    errors.update(r["errors"])
                    errors.update(set(strict))
        result[name]=dict(passed=count,probe_passed=probe_passed,total=doc["rounds"]*4,
                          android_levels=levels,errors=errors,missing_runs=missing)
    if set(doc["runs"]) - expected:
        raise ValueError("Unexpected extra runs")
    return result


def traffic(trace):
    # Match by process-local socket key. No payloads, addresses or URLs.
    histogram=Counter()
    for item in trace["quiet_after_rx"]:
        timeline=trace["sockets"][item["socket"]]["timeline"]
        sent=sum(x[3] for x in timeline if x[1]=="send" and x[3]>0)
        received=sum(x[3] for x in timeline if x[1]=="recv" and x[3]>0)
        histogram[(sent,received)]+=1
    return dict(phases=Counter(f"{p['stage']}/{p['code']}" for p in trace["phases"]),
                sockets=len(trace["sockets"]),quiet_count=sum(histogram.values()),
                quiet_byte_pairs=[dict(sent=k[0],received=k[1],count=v)
                                  for k,v in histogram.most_common(4)])


def sessions(root,build,apk):
    digest=sha(apk.read_bytes())
    hyp=collect(root,build,apk)
    seen=set()
    games=[]
    for kind,profiles in [("hyp",["full"]*3),("game",["configured","full"]*3)]:
        for i,profile in enumerate(profiles,1):
            path=root/f"{kind}{build}-{i}-{profile}.log"
            if not path.exists():
                if kind=="game":
                    games.append(dict(profile=profile,state="missing"))
                continue
            meta=json.loads(path.with_suffix(".evidence.json").read_bytes())
            if (meta["profile"],meta["build"],meta["apk_sha256"])!=(profile,build,digest):
                raise ValueError("Wrong build or profile "+path.name)
            raw=path.read_text(encoding="utf8",errors="replace")
            sid=re.findall(r"^\[session (\d+-\d+)\]",raw,re.M)
            if len(sid)!=1 or sid[0] in seen:
                raise ValueError("Ambiguous session "+path.name)
            seen.add(sid[0])
            flags=verify_env(path.with_suffix(".env.txt"),profile)
            if kind=="hyp":
                t=json.loads(path.with_suffix(".transport.json").read_bytes())
                hyp[i-1].update(flags_verified=flags,**traffic(t))
            else:
                r=launch(path)
                games.append(dict(profile=profile,flags_verified=flags,source=meta["source"],
                    state=r["state"],exit_code=r.get("exit_code"),elapsed_ms=r.get("elapsed_ms"),
                    caps_records=raw.count("[R31CAP]"),
                    storage_errors=len(re.findall(r"\b(?:ENOSPC|EIO|ERROR_DISK_FULL)\b",raw))))
    return dict(launcher=hyp,game=games)


def driver_checks(root,build,apk):
    with zipfile.ZipFile(apk) as z:
        libs={name:sha(z.read("lib/arm64-v8a/"+name)) for name in LIBS}
    results={}
    for minor in (15,33):
        for kind in ("smoke","stress"):
            key=f"{minor}-{kind}"
            f=root/f"wdk{build}-{key}.json"
            if not f.is_file() or not f.with_suffix(".log").is_file():
                results[key]="missing"
                continue
            evidence=json.loads(f.read_bytes())
            data=f.with_suffix(".log").read_bytes()
            if any(evidence["sha256"].get(n)!=v for n,v in libs.items()):
                raise ValueError("WDK runtime mismatch "+key)
            okay=(evidence["minor"]==minor and evidence["rc"]==0 and evidence["ok"] and
                  b"WDK PASS" in data and (kind=="smoke" or
                    b"cycle=100 reads=10000 cancels=1000 failed=0" in data))
            results[key]="pass" if okay else "fail"
    return results


def main():
    p=argparse.ArgumentParser()
    p.add_argument("apk",type=Path)
    p.add_argument("build",type=int)
    p.add_argument("report_dir",type=Path)
    args=p.parse_args()
    root=args.apk.parent
    j=graphics(args.report_dir,root,args.apk)
    k=sessions(root,args.build,args.apk)
    blocked=[name for name,r in j.items() if r["passed"]!=r["total"]]
    if any(r["callback_gate"]!="PASS" or not r.get("flags_verified") for r in k["launcher"]):
        blocked.append("launcher")
    if any(r["state"]!="login" or not r.get("flags_verified") or r.get("source")!="OTG" for r in k["game"]):
        blocked.append("game")
    drivers=driver_checks(root,args.build,args.apk)
    if any(value!="pass" for value in drivers.values()):
        blocked.append("wdk")
    report=dict(drivers=drivers,build=args.build,apk_sha256=sha(args.apk.read_bytes()),graphics=j,
                fl11_1_gate="PASS" if j and all(r["passed"]==r["total"] for r in j.values()) else "BLOCKED",
                blocked=blocked,**k)
    (root/f"accept{args.build}.json").write_text(json.dumps(report,indent=2),encoding="utf8")
    print("Blocked:",blocked)
    return int(bool(blocked))


if __name__=="__main__":
    raise SystemExit(main())
