"""Run known guest fixtures using the exact installed APK libraries under ADB shell."""
import argparse
import hashlib
import json
import subprocess
from pathlib import Path
from tempfile import TemporaryDirectory
import uuid
import zipfile

from diff_r27 import run

CASES = (655,662,666,672,673,676,677,678,679,681,682,683,684,685,686,687)

def adb(*args):
    return subprocess.check_output(["adb",*args],timeout=40).decode().strip()

def sha(data):
    return hashlib.sha256(data).hexdigest()

def check(root, apk, reference):
    digest = sha(apk.read_bytes())
    installed = adb("shell","sha256sum $(pm path com.vigil.engine | cut -d: -f2)").split()[0]
    if installed != digest:
        raise ValueError("APK mismatch")
    refs = json.loads(reference.read_bytes())
    cases = CASES + tuple(i for i in (688,689,690,691,692) if str(i) in refs)
    out = dict(apk=digest, libraries={}, tests={})
    base = "/data/local/tmp/vigil-diff-" + uuid.uuid4().hex
    adb("shell","mkdir",base)
    try:
        with TemporaryDirectory() as tmp, zipfile.ZipFile(apk) as z:
            files = []
            for name in ("libvigilengine.so","libvigilrun.so"):
                data = z.read("lib/arm64-v8a/"+name)
                out["libraries"][name] = sha(data)
                f = Path(tmp)/name
                f.write_bytes(data)
                files.append(str(f))
            for case in cases:
                f = root/f"ref{case}.exe"
                ref = refs[str(case)]
                data = f.read_bytes()
                if sha(data)!=ref["sha256"] or ref["windows"]["status"]!="PASS":
                    raise ValueError(f"Invalid baseline {case}")
                guest = Path(tmp)/f.name
                guest.write_bytes(data)
                files.append(str(guest))
            adb("push",*files,base+"/")
            adb("shell","chmod","755",base+"/libvigilrun.so")
            for name, expected in out["libraries"].items():
                if adb("shell","sha256sum",base+"/"+name).split()[0]!=expected:
                    raise ValueError(name)
            for case in cases:
                path = base+f"/t{case}"
                cmd = (f"mkdir -m 700 {path}/c {path}/ipc && cd {path}/c && timeout 45 env "
                       f"VIGIL_RUN={path}/ipc VIGIL_SHARED_EVENTS=1 "
                       f"LD_LIBRARY_PATH={base} VIGIL_CHILD={base}/libvigilrun.so "
                       f"{base}/libvigilrun.so --root {path}/c {base}/ref{case}.exe")
                adb("shell","mkdir","-m","700",path)
                try:
                    result = run(["adb","shell","-T",cmd],case,tmp)
                finally:
                    adb("shell","rm","-r","--",path)
                if result.get("code")==124:
                    result["status"]="TIMEOUT"
                if result["status"]=="PASS" and result["rows"]!=refs[str(case)]["windows"]["rows"]:
                    result["status"]="FAIL"
                out["tests"][case]=result
    finally:
        if adb("shell","realpath",base)==base:
            adb("shell","rm","-r",base)
    return out

if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root",type=Path)
    parser.add_argument("apk",type=Path)
    parser.add_argument("reference",type=Path)
    args=parser.parse_args()
    result=check(args.root,args.apk,args.reference)
    print(json.dumps(result,indent=2))
    raise SystemExit(int(any(t["status"]!="PASS" for t in result["tests"].values())))
