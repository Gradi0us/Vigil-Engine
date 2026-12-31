"""Summarize the R31.0 Vivo / Windows differential. Run from repo root."""
import hashlib
import json
import re
import sys
import zipfile
from pathlib import Path
from r31_qa import replay_mask

qa = Path(sys.argv[1]) if len(sys.argv) > 1 else Path("../docs/R1818")
apk = qa / "Vigil-Engine-R31.0-preview.apk"

def read(name):
    b = (qa / (name + ".txt")).read_bytes()
    return b.decode("utf-16" if b.startswith(b"\xff\xfe") else "utf-8-sig")

rows = {}
for name in ("ref692", "ref693", "ref671multi", "base650ref692", "base650ref693",
             "qa650ref692", "qa650ref693", "qa650ref671", "qa650ref671multi",
             "qa650ref671attr", "qa650ref659", "qa650ref659-vs", "qa650ref659-vs16",
             "qa650d11", "qa650d12"):
    lines = [s for s in read(name).splitlines() if " checks=" in s or " đạt," in s]
    if len(lines) != 1:
        raise ValueError(name)
    rows[name] = lines[0]

log = read("qa650ref693")
records = []
for chunk in log.split("[R31CAP] ")[1:]:
    line = re.search(r"^.*?threads=\d+", chunk, re.S)
    if not line:
        raise ValueError("Incomplete capability record")
    records.append({k: v if k == "uuid" else int(v)
                    for k,v in re.findall(r"(\w+)=(\w+)", line.group())})
c = records[-1]
features = ["logicOp","vertexPipelineStoresAndAtomics","fragmentStoresAndAtomics",
            "forcedSamples","uav64","cbOffset","bgr16","r32Storage","dimensions"]
emulated = replay_mask(c)
if c["required"] != (1 << len(features))-1:
    raise ValueError("Unexpected capability mask")
states = {name: "PARTIAL" if c["partial"] & (1 << i) else
          "EMULATED" if emulated & (1 << i) else
          "NATIVE" if c["native"] & (1 << i) else "UNSUPPORTED"
          for i,name in enumerate(features)}
with zipfile.ZipFile(apk) as z:
    lib = hashlib.sha256(z.read("lib/arm64-v8a/libvigilengine.so")).hexdigest()
if lib != "7efef4a2092ef6e9501ff5ea0dd00e8ea3ecaa5c98375b099dff72afc6cd96b5":
    raise ValueError("Runtime differs from tested build 650")
report = dict(apk_sha256=hashlib.sha256(apk.read_bytes()).hexdigest(), engine_sha256=lib,
              hardware_checks=states, requests=records, results=rows,
              fl111_probe_passed=c["top"] >= 0xb100 and not c["missing"] and
              "level=b100 checks=75 failures=0 blocked=0" in rows["qa650ref693"])
(qa / "fl111-capabilities.json").write_text(json.dumps(report, indent=2, ensure_ascii=False), encoding="utf8")
print(states, report["fl111_probe_passed"])
