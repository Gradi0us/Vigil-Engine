"""Run trusted R31 DXBC probes from an APK. Never scores logs from previous runs.

Example: python tools/r31_qa.py --serial SERIAL --apk build.apk --exe-dir ../docs/R1818
         --out ../docs/R1818/results --windows --rounds 3
--manifest accepts a JSON object like CASES. Optional sha256 pins a binary.
Cold/warm refer to new/reused guest directories, not OS or GPU driver caches.
Each Android invocation has its own short-lived IPC directory outside the guest.
Only the selected probes are graded. This is not a feature level certificate.
ref722 through ref725 require --windows and an exclusive 11_1 request.
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess
import tempfile
import time
import uuid
import zipfile

STAGES = "VS HS DS GS PS CS".split()
CASES = {
    "ref700": dict(tag="QA700", checks=54, passes=6, stages=STAGES),
    "ref701": dict(tag="QA700", checks=54, passes=6, stages=STAGES),
    "ref702": dict(tag="QA700", checks=62, passes=7, stages=STAGES),
    "ref704": dict(tag="QA700", checks=54, passes=6, stages=STAGES),
    "ref705": dict(tag="QA700", checks=54, passes=6, stages=STAGES),
    "ref703": dict(tag="QA700", checks=62, passes=7, stages=STAGES),
    "ref706": dict(tag="QA700", checks=62, passes=7, stages=STAGES),
    "ref707": dict(tag="QA707", checks=32, draws=[65535,131073,65538,0]*2),
    "ref708": dict(tag="QA700", checks=62, passes=7, stages=STAGES),
    "ref709": dict(tag="QA700", checks=62, passes=7, stages=STAGES),
    "ref710": dict(tag="QA707", checks=32, draws=[65535,65536,65537,0]*2),
    "ref711": dict(tag="QA711", checks=978),
    "ref712": dict(tag="QA712", checks=118),
    "ref713": dict(tag="QA713", checks=87),
    "ref715": dict(tag="QA715", checks=12),
    "ref716": dict(tag="QA716", checks=1872),
    "ref717": dict(tag="QA717", checks=144),
    "ref718": dict(tag="QA718", checks=72, passes=12),
    "ref719": dict(tag="QA719", checks=384),
    "ref720": dict(tag="QA720", checks={"b000":767, "b100":863}),
    "ref721": dict(tag="QA721", checks=150),
    "ref722": dict(tag="QA722", checks=180, level="b100", containers=6),
    "ref723": dict(tag="QA723", checks=25, level="b100", containers=2),
    "ref724": dict(tag="QA724", checks=1346, level="b100", containers=3, passes=4),
    "ref725": dict(tag="QA725", checks=1062, level="b100", containers=2, passes=2),
    "ref714": dict(tag="QA714", checks=128, evidence={"rounds":"64","pixels":"991616"}),
    "ref693": dict(tag="QA693", checks=75, stages=STAGES, level="b100"),
}
LIBS = ("libvigilengine.so", "libvigilrun.so")
EXCLUSIVE = {"QA722", "QA723", "QA724", "QA725"}


def sha(data):
    return hashlib.sha256(data).hexdigest()


def dxbc(data):
    result = []
    for m in re.finditer(b"DXBC", data):
        blob = data[m.start():m.start()+32]
        size = int.from_bytes(blob[24:28], "little")
        if blob[20:24] == b"\x01\0\0\0" and 32 < size <= len(data)-m.start():
            result.append(sha(data[m.start():m.start()+size]))
    return result


def fields(line):
    return dict(re.findall(r"(\w+)=(\w+)", line))


def verify(output, expected):
    hashes = {}
    for line in output.splitlines():
        match = re.fullmatch(r"([0-9a-f]{64})\s+(\S+)", line.strip())
        if match:
            if match[2] in hashes:
                raise ValueError("duplicate hash")
            hashes[match[2]] = match[1]
    if hashes != expected:
        raise ValueError("runtime or executable hash mismatch")


def raster720(lines, level, errors):
    # Match ref720.cpp coverage(). Sample locations on the diagonal can differ.
    samples = (0, 4, 1, 8, 16) if level == "b100" else (0, 4, 1, 8)
    cases = [(n, k) for n in samples for k in range(6)]
    observed = []
    if len(lines) != len(cases):
        errors.append("incomplete raster matrix")
    for line, (n, k) in zip(lines, cases):
        match = re.fullmatch(rf"QA720 n={n} case={k} diagonal=([0-9a-f]{{1,4}}(?:,[0-9a-f]{{1,4}}){{3}})", line)
        if not match:
            errors.append("raster sequence or readback")
            continue
        words = [int(word, 16) for word in match[1].split(",")]
        full = (1 << max(n, 1)) - 1
        if k == 5:
            if any(w > full or (n > 1 and w in (0, full)) for w in words):
                errors.append("invalid raster edge")
        else:
            mask = (0, 0xaaaa, 0x5555, full, full)[k]
            expected = [0, full, full, 0] if k == 4 else [1 if n <= 1 else mask & full] * 4
            if words != expected:
                errors.append("raster mask or scissor mismatch")
        observed.append(dict(n=n, case=k, diagonal=words))
    return observed


def formats721(log, errors):
    formats = (19,20,21,22,26,27,28,29,39,40,41,42,43,44,45,46,47,53,55,56,67,70,71,72,85,86,88,91,93,115)
    typed = {26:0x80, 28:0x80, 41:0xc8, 42:0xff, 43:0xff, 56:0x80}
    observed = []
    for line in log.splitlines():
        if not line.strip().startswith("FMT721 "):
            continue
        match = re.fullmatch(r"FMT721 fmt=(\d{1,3}) support=([0-9a-f]{1,8}) support2=([0-9a-f]{1,8}) hr=([0-9a-f]{8})", line.strip())
        if not match:
            errors.append("malformed format evidence")
            continue
        fmt, mask, ops, hr = int(match[1]), int(match[2],16), int(match[3],16), match[4]
        if not mask & 0x20 or not (hr == "00000000" or (hr == "80004005" and not ops)):
            errors.append("invalid texture support")
        if fmt in typed:
            if not mask & 0x2000000 or ops & typed[fmt] != typed[fmt]:
                errors.append("missing typed UAV operations")
        elif fmt not in (85,86,115) and (mask & 0x2000000 or ops & 0xff):
            errors.append("unexpected typed UAV operations")
        # Optional support bits and E_FAIL for unsupported formats vary by GPU.
        observed.append(dict(fmt=fmt))
    if tuple(p["fmt"] for p in observed) != formats:
        errors.append("incomplete format matrix")
    return observed


def exclusive_readback(tag, lines, log, android, errors):
    """Match guest/ref722..725.cpp. No lower-level controls in production."""
    if re.search(r"--(?:probe|fl110|diagnostic[-\w]*)\b|VIGIL_R31_RASTER16\s*=\s*1"
                 r"|\b(?:probe|control|diagnostic)=[1-9]|^\s*FAIL", log, re.I | re.M):
        errors.append("diagnostic mode or failed probe")
    if android:
        if log.count("[R31CAP]") != 1:
            errors.append("exclusive device capability count")
        # A Windows exit code such as 0x100 can truncate to zero in the shell.
        if tag == "QA725" or "[R182]" in log:
            exits = [s for s in log.splitlines() if "[R182]" in s and " event=exit " in s]
            if (len(exits) != 1 or not re.search(
                    rf"\brole=app image=ref{tag[2:]}\.exe event=exit code=00000000\s*$", exits[0])):
                errors.append("missing or failed guest exit")
    expected = CASES["ref"+tag[2:]]["checks"]
    summary = f"{tag} level=b100 checks={expected} failures=0 blocked=0"
    if tag == "QA722":
        # All 180 words are checked in-process. Only the verdict is emitted.
        if lines != [summary+" probe=0"]:
            errors.append("invalid exclusive tessellation probe")
            return []
        return [fields(lines[0])]
    if tag == "QA723":
        if (len(lines) != 3 or lines[0] != "QA723 request=b100 control=0 hr=00000000 selected=b100"
                or lines[2] != summary):
            errors.append("invalid exclusive vertex probe")
            return []
        # Vertex execution order is unspecified. Validate vertex identity first,
        # then compare the set of old atomic counter values across platforms.
        match = re.fullmatch(r"QA723 counter=20 data=723000(1[123]),723001(1[123]),723002(1[123])",lines[1])
        if not match or len(set(match.groups())) != 3:
            errors.append("invalid vertex atomic tickets")
            return []
        return [dict(counter=20, tickets=sorted(int(v,16) for v in match.groups()))]
    if tag == "QA725":
        # Two device checks, then 128 binding, 386 UAV and 16 pixel checks
        # per indexed draw. The second pass reverses all 128 descriptors.
        draws = [f"QA725 pass={i} srv=128 reversed={i} failed=0" for i in range(2)]
        if lines != ["QA725 requested=b100 probe=0", *draws, summary+" probe=0"]:
            errors.append("invalid 128 VS SRV sequence or nonexclusive request")
            return []
        return [fields(s) for s in lines[1:-1]]
    draws = [f"QA724 pass={i} slots={64-i%2} reversed={i//2} raster="
             + ("depth" if i%2 == 0 else "color") + " failed=0" for i in range(4)]
    if lines != ["QA724 requested=b100", *draws, summary]:
        errors.append("invalid 64/63 UAV depth and color sequence")
        return []
    return [fields(s) for s in lines[1:-1]]


def replay_mask(c):
    """Keep raw Vulkan capabilities separate from validated compute replay."""
    native = int(c["native"])
    missing = int(c["missing"])
    required = int(c["required"])
    partial = int(c["partial"])
    emulated = int(c.get("emulated", "0"))
    tested = int(c.get("selftest", "0"))
    if (required != 511 or missing & ~required or partial & ~missing
            or emulated not in (0, 2) or emulated & missing
            or native != required ^ (missing | emulated)
            or (emulated and (tested != 1 or missing or native != 509))
            or (not emulated and tested == 1)):
        raise ValueError("inconsistent Vulkan or replay evidence")
    return emulated


def grade(spec, log, rc, android=True, baseline=None):
    errors = []
    if rc != 0:
        errors.append("timeout" if rc in (124, 137) else f"exit {rc}")
    if re.search(r"^FAIL|VK_ERROR_|DEVICE_LOST|device lost|segmentation fault|fatal signal", log, re.I | re.M):
        errors.append("runtime error")
    if re.search(r"\[R31_REPLAY\]|vigil: (?:replay missing input|unsupported VS fetch|VS fetch metadata allocation failed|cannot reduce dynamic tessellation|unsupported GS atomic)", log):
        errors.append("rejected graphics work")
    if "[R31_RASTER16]" in log and spec["tag"] != "QA712":
        errors.append("unexpected raster diagnostic")
    lines = [line.strip() for line in log.splitlines() if line.strip().startswith(spec["tag"]+" ")]
    summary = [fields(line) for line in lines if " checks=" in line]
    row = summary[0] if summary else {}
    if len(summary) != 1:
        errors.append("missing or duplicate summary")
    tag = spec["tag"]
    if tag in ("QA700","QA693","QA716","QA717","QA718","QA719","QA721") and ("blocked" not in row or "level" not in row):
        errors.append("incomplete summary")
    checks = spec["checks"]
    if tag == "QA720":
        if row.get("diagnostic") != "0":
            errors.append("raster diagnostic or missing mode")
        checks = CASES["ref720"]["checks"].get(row.get("level"))
    if row.get("checks") != str(checks) or row.get("failures") != "0":
        errors.append("checks or failures")
    if row.get("blocked", "0") != "0" or row.get("skipped", "0") != "0":
        errors.append("blocked or skipped")
    if tag in ("QA716","QA717","QA718","QA719","QA720","QA721") and row.get("level") not in ("b000", "b100"):
        errors.append("invalid test feature level")
    if spec["tag"] == "QA693" and spec.get("level")=="b100":
        only = [fields(s) for s in lines if " only=" in s]
        forced = [fields(s) for s in lines if " forced=" in s]
        if len(only)!=1 or only[0].get("only")!="00000000" or only[0].get("selected")!="b100":
            errors.append("exclusive FL11_1 request")
        if [f.get("forced") for f in forced] != ["0","1","4","8","16"] or any(
                f.get("hr") != "00000000" for f in forced):
            errors.append("forced sample support")
    if spec.get("level") and row.get("level") != spec["level"]:
        errors.append("feature level")
    stages = [fields(s) for s in lines if " stage=" in s]
    if sorted(s.get("stage","") for s in stages) != sorted(spec.get("stages", [])) or any(
            s.get("hr") != "00000000" for s in stages):
        errors.append("stage missing, duplicate or failed")
    passes = [fields(s) for s in lines if " pass=" in s]
    if [p.get("pass") for p in passes] != [str(i) for i in range(spec.get("passes", 0))]:
        errors.append("pass sequence")
    if passes and tag != "QA718" and tag not in EXCLUSIVE:
        keys = "vs hs ds gs mask color count tickets".split()
        if any(not re.fullmatch("[0-9a-fA-F]+" if k=="color" else "[0-9]+", p.get(k,""))
               for k in keys for p in passes):
            errors.append("malformed readback")
        elif not any(int(p["color"],16) and int(p["mask"]) for p in passes):
            errors.append("empty raster")
    if "draws" in spec:
        passes = [fields(s) for s in lines if " draw=" in s]
        expected = [dict(draw=str(i), n=str(n), bad0="0", bad1="0", guard="0",
                         mask="15" if n else "0") for i,n in enumerate(spec["draws"])]
        if passes != expected:
            errors.append("large draw readback mismatch")
    if spec["tag"]=="QA711":
        passes = [fields(s) for s in lines if " slotpass=" in s or " mip=" in s]
        if passes != [dict(slotpass=str(i), slots="64", failed="0") for i in (5,6)] + [
                dict(mip="0", value="237"),dict(mip="1",value="220")]:
            errors.append("UAV slot or mip content mismatch")
    if spec["tag"]=="QA712":
        # fields() splits at commas. Preserve all four coverage words.
        passes = [dict(samples=str(n), clip=str(c), coverage=values)
                  for line in lines for n,c,values in re.findall(
                      r" samples=(\d+) clip=(\d+) coverage=([0-9a-f,]+)$",line)]
        expected = []
        for n in (0,1,4,8,16):
            m = format((1 << max(n,1))-1, "x")
            for clip in (0,1):
                expected.append(dict(samples=str(n), clip=str(clip),
                    coverage=",".join(["0",m,m,"0"] if clip else [m]*4)))
        if passes != expected or row.get("skipped")!="0":
            errors.append("raster sample coverage mismatch")
        if [fields(s).get("fmt") for s in lines if " fmt=" in s] != [
                str(i) for i in (28,29,30,31,32,41,42,43,85,86,115)]:
            errors.append("missing format probe")
    if spec["tag"]=="QA713":
        probes = [fields(s) for s in lines if " probe=" in s]
        # The exclusive 11_1 call must agree with this device, not the other GPU.
        level = row.get("level")
        last = ("00000000","b100") if level=="b100" else ("887a0004","0")
        expected = [("00000000","b000")]*3 + [("80070057","0")]*2 + [
            ("887a0004","0"),("80070057","0"),last]
        if level not in ("b000","b100") or probes != [
                dict(probe=str(i),hr=h,got=g) for i,(h,g) in enumerate(expected)]:
            errors.append("inconsistent device negotiation")
        passes = probes[:7]
    if spec["tag"]=="QA715":
        passes = [dict(fmt=f, texels=t) for s in lines for f,t in re.findall(
            r" fmt=(\d+) texels=([0-9a-f,]+)$",s)]
        if [p["fmt"] for p in passes]!=["41","43","42"] or any(
                not re.fullmatch(r"[0-9a-f]{8}(,[0-9a-f]{8}){3}",p["texels"]) for p in passes):
            errors.append("typed readback missing")
    details = [s for s in lines if " checks=" not in s]
    if tag == "QA717":
        if details != [f"QA717 draw={i} counters=1,1,1 pixel=1afed0b9" for i in range(4)]:
            errors.append("draw counters or pixel mismatch")
        passes = [dict(draw=s) for s in details]
    if tag == "QA718":
        # The empty patches leave the unsigned DS counter at its initial -2.
        expected = [
            (15,34,0), (15,10,0xc00003ff), (23,4294967294,0), (23,4294967294,0),
            (23,10,0), (23,2,0xc0000003), (71,94,0), (71,30,0xffffffff),
            (527,85,0), (527,27,0xc7ffffff), (55,214,0), (55,70,0xffffffff)]
        if details != [f"QA718 pass={i} hs={hs} ds={ds} tickets={tickets:08x} pixels=" +
                       ("0000" if i in (2,3) else "ffff")
                       for i,(hs,ds,tickets) in enumerate(expected)]:
            errors.append("hull/domain readback mismatch")
    if tag == "QA719":
        shaders = "add3 ids4 prim5 xor2 xor3 ticket2 line2 adj3".split()
        if details != [f"QA719 gs={name} hr=00000000" for name in shaders]:
            errors.append("geometry shader mismatch")
        passes = [fields(s) for s in details]
    if tag == "QA720":
        passes = raster720(details, row.get("level"), errors)
    if tag == "QA721":
        passes = formats721(log, errors)
    if tag in EXCLUSIVE:
        passes = exclusive_readback(tag, lines, log, android, errors)
        if android and not baseline:
            errors.append("missing valid Windows FL11_1 reference")
    if spec.get("evidence"):
        observed = {key:row.get(key) for key in spec["evidence"]}
        if observed != spec["evidence"]:
            errors.append("incomplete probe evidence")
        passes.append(observed)
    # Compare deterministic samples at the common level only. Each side must
    # still pass the entire matrix for its own level, including the edge cases.
    def comparable(rows):
        if tag != "QA720":
            return rows
        return [p for p in rows if p.get("case") != 5 and p.get("n") != 16]

    if baseline is not None and comparable(passes) != comparable(baseline):
        errors.append("Windows readback mismatch")
    caps = [fields(s) for s in log.splitlines() if "[R31CAP]" in s]
    route = "windows"
    if android:
        route = "unknown"
        try:
            c = caps[-1]
            for key in ("vendor","driver","device","api","threads","partial"):
                int(c[key])
            missing = int(c["missing"])
            replay = replay_mask(c)
            selected = int(c["selected"])
            if (selected != int(row["level"],16) or
                    (selected >= 0xb100 and missing)):
                errors.append("capability mismatch")
            if ("top" in c and selected > int(c["top"])):
                errors.append("capability mismatch")
            route = ("android-replay-verified" if replay else
                     "android-replay-capable" if missing & 2 else "android-native-capable")
        except (IndexError, ValueError, KeyError):
            errors.append("missing capability evidence")
    digest = lambda data: sha(json.dumps(data,sort_keys=True).encode()) if data else None
    # These probes perform the pixel checks in the guest and do not emit raw
    # color/mask words. Do not present a hash of null placeholders as evidence.
    raster = [] if tag in EXCLUSIVE else [(p.get("color"),p.get("mask")) for p in passes]
    return dict(ok=not errors, errors=errors, exit=rc, summary=row, capabilities=caps, route=route,
                stages=stages, readback=passes, buffer_sha256=digest(passes),
                raster_words_sha256=digest(raster))


def execute(command, cwd, timeout):
    try:
        p = subprocess.run(command, cwd=cwd, timeout=timeout, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        return p.returncode, p.stdout.decode("utf8", "replace")
    except subprocess.TimeoutExpired as exc:
        return 124, (exc.stdout or b"").decode("utf8","replace")


def run(args, report, out):
    report["diagnostic_raster16"] = args.diagnostic_raster16
    cases = json.loads(args.manifest.read_text(encoding="utf-8-sig")) if args.manifest else CASES
    selected = args.cases or list(cases)
    if not selected or len(set(selected)) != len(selected) or args.rounds < 1 or args.timeout < 1:
        raise ValueError("invalid selection or repetitions")
    if not args.windows and any(cases[name]["tag"] in EXCLUSIVE for name in selected):
        raise ValueError("ref722..725 require --windows for a matching FL11_1 reference")
    assets = {}
    apk = args.apk.read_bytes()
    report.update(session=out.name, apk=args.apk.name, apk_sha256=sha(apk), rounds=args.rounds, windows=args.windows)
    with zipfile.ZipFile(args.apk) as z:
        for lib in LIBS:
            assets[lib] = z.read("lib/arm64-v8a/"+lib)
    report["libraries"] = {lib: sha(assets[lib]) for lib in LIBS}
    for name in selected:
        if not re.fullmatch("[a-zA-Z0-9_-]+", name):
            raise ValueError("invalid executable name")
        spec = cases[name]
        data = (args.exe_dir/(name+".exe")).read_bytes()
        if sha(data) != spec.get("sha256",sha(data)):
            raise ValueError("EXE manifest mismatch: "+name)
        blobs = dxbc(data)
        if len(blobs) < len(spec.get("stages", [])) or len(blobs) != spec.get("containers", len(blobs)):
            raise ValueError("missing DXBC containers: "+name)
        assets[name+".exe"] = data
        report["cases"][name] = dict(spec=spec, sha256=sha(data), dxbc=blobs)
    adb = ["adb","-s",args.serial]
    remote = "/data/local/tmp/vigil-r31-"+uuid.uuid4().hex

    def control(*cmd):
        return subprocess.check_output(adb+list(cmd),timeout=90,stderr=subprocess.STDOUT).decode("utf8","replace")

    control("shell","mkdir", remote)
    try:
        with tempfile.TemporaryDirectory() as tmp:
            for name,data in assets.items():
                (Path(tmp)/name).write_bytes(data)
            control("push",*[str(Path(tmp)/n) for n in assets],remote+"/")
            control("shell","chmod","755",remote+"/libvigilrun.so")
            for n in range(args.rounds):
                for name in selected:
                    exe = name+".exe"
                    root = remote+"/"+name+"-"+str(n)
                    control("shell","mkdir",root)
                    host = out/(name+"-"+str(n))
                    host.mkdir()
                    for phase in ("cold","warm"):
                        oracle = None
                        for target in (["windows","android"] if args.windows else ["android"]):
                            android = target=="android"
                            if android:
                                files = (*LIBS,exe)
                                verify(control("shell",f"cd {remote} && sha256sum "+" ".join(files)),
                                       {f:sha(assets[f]) for f in files})
                                diag = "VIGIL_R31_RASTER16=1 " if args.diagnostic_raster16 and exe=="ref712.exe" else ""
                                # Keep the guest root warm but never reuse IPC tables between
                                # launches. The child runner inherits this same absolute path.
                                ipc = f"{remote}/ipc-{len(report['runs'])}"
                                command = adb+["shell",f"cd {root} && timeout {args.timeout} env VIGIL_HISTORY=1 {diag}"
                                    f"VIGIL_RUN={ipc} VIGIL_SHARED_EVENTS=1 LD_LIBRARY_PATH={remote} VIGIL_CHILD={remote}/libvigilrun.so "
                                    f"{remote}/libvigilrun.so --root {root} {remote}/{exe}"]
                                control("shell", "mkdir", "-m", "700", ipc)
                            else:
                                command = [str(Path(tmp)/exe)]
                            try:
                                begin = time.monotonic()
                                rc, log = execute(command, host, args.timeout+10)
                                elapsed = round((time.monotonic()-begin)*1000)
                            finally:
                                if android:
                                    control("shell", "rm", "-rf", ipc)
                            key = f"{name}-{n}-{phase}-{target}"
                            (out/(key+".log")).write_text(log, encoding="utf8")
                            result = grade(cases[name], log, rc, android, oracle)
                            if "[R31_RASTER16]" in log and not (android and args.diagnostic_raster16 and name=="ref712"):
                                result["errors"].append("unexpected diagnostic mode")
                                result["ok"] = False
                            result.update(case=name, phase=phase, round=n, target=target, duration_ms=elapsed)
                            report["runs"][key] = result
                            if not android and (result["ok"] or cases[name]["tag"] not in EXCLUSIVE):
                                oracle = result["readback"]
                            print(key, "OK" if result["ok"] else result["errors"], flush=True)
    finally:
        control("shell","rm","-rf",remote)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("apk","exe-dir","out"):
        parser.add_argument("--"+option,type=Path,required=True)
    parser.add_argument("--serial",required=True)
    parser.add_argument("--manifest",type=Path)
    parser.add_argument("--cases",nargs="+")
    parser.add_argument("--diagnostic-raster16",action="store_true",
                        help="Enable the isolated ref712 sample probe only, never the FL gate")
    parser.add_argument("--windows",action="store_true")
    parser.add_argument("--rounds",type=int,default=3)
    parser.add_argument("--timeout",type=int,default=90)
    args = parser.parse_args()
    out = args.out.resolve()/uuid.uuid4().hex
    out.mkdir(parents=True)
    print(out,flush=True)
    report = dict(cases={},runs={},selected_probes_passed=False)
    try:
        run(args,report,out)
        report["selected_probes_passed"] = bool(report["runs"]) and all(r["ok"] for r in report["runs"].values())
    except (ValueError, OSError, KeyError, subprocess.SubprocessError, zipfile.BadZipFile) as exc:
        report["error"] = str(exc)
        print(exc)
    finally:
        (out/"report.json").write_text(json.dumps(report,indent=2),encoding="utf8")
    return 0 if report["selected_probes_passed"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
