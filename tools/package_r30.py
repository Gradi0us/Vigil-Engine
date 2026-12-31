"""Package R30.1.2/3 measurements without launcher logs, paths or screenshots."""
from pathlib import Path
from zipfile import ZipFile, ZIP_DEFLATED
import argparse
import hashlib
import json
import re

from network_r27 import collect


def report(root, build, version):
    apk = root / f"Vigil-Engine-{version}-preview.apk"
    phone = json.loads((root/f"phone{build}.json").read_bytes())
    if phone["apk"] != hashlib.sha256(apk.read_bytes()).hexdigest():
        raise ValueError("APK mismatch")
    with ZipFile(apk) as z:
        for name, digest in phone["libraries"].items():
            if hashlib.sha256(z.read("lib/arm64-v8a/"+name)).hexdigest()!=digest:
                raise ValueError(name)
    out = dict(phone=phone, launcher=collect(root,build,apk),graphics={},drivers={})
    for key in ("diff", "diffarm"):
        tests = json.loads((root/f"{key}{build}.json").read_bytes())
        if tests.keys() != phone["tests"].keys():
            raise ValueError("Case mismatch")
        for case, item in tests.items():
            if item["sha256"] != hashlib.sha256((root/f"ref{case}.exe").read_bytes()).hexdigest():
                raise ValueError(case)
            mobile = phone["tests"][case]
            if mobile["status"]=="PASS" and mobile["rows"]!=item["windows"]["rows"]:
                raise ValueError("Incorrect phone verdict")
        out[key]=tests
    for kind in ("d11","d12","ref659","ref659-vs","ref659-vs16","ref671","ref671attr"):
        f=root/f"qa{build}{kind}.txt"
        if f.exists():
            text=f.read_text(encoding="utf16")
            out["graphics"][kind]=[s for s in text.splitlines()
                if re.match(r"^(QA[0-9]+ |đạt: |FAIL[0-9]+ )",s)]
    for f in root.glob(f"wdk{build}-*.json"):
        item=json.loads(f.read_bytes())
        if any(item["sha256"][key]!=val for key,val in phone["libraries"].items()):
            raise ValueError(f.name)
        out["drivers"][f.stem]=item["ok"] and item["rc"]==0
    return out


def main():
    parser=argparse.ArgumentParser()
    parser.add_argument("root",type=Path)
    parser.add_argument("--build", type=int, choices=(648,649), default=648)
    args=parser.parse_args()
    root=args.root
    repo=Path(__file__).resolve().parents[1]
    data={647:report(root,647,"R30.1.2"),648:report(root,648,"R30.1.3")}
    version = "R30.1.3"
    if args.build==649:
        version = "R30.1.4"
        data={649:report(root,649,version)}
    target=root/f"{version}-QA.zip"
    with ZipFile(target,"w",ZIP_DEFLATED) as z:
        z.writestr("summary.json",json.dumps(data,indent=2))
        lines=(root/("unit649.txt" if args.build==649 else "unit647.txt")).read_text(encoding="utf16").splitlines()
        z.writestr("host-tests.txt","\n".join(s for s in lines if s.startswith(
            ("R28 ","WDF slot","WDK x64","VS UAV","replay case","docker : replay case"))))
        if args.build==649:
            for path in ["docs/R30.1.4-649.md","engine/tests/nt_driver_attach28.c",
                         *(f"engine/guest/ref{i}.c" for i in range(689,692))]:
                z.write(repo/path,path)
        for path in ["docs/R30.1.3-648.md","tools/diff_android27.py","tools/diff_r27.py",
                     "tools/package_r30.py","tools/network_r27.py","tools/transport_r194.py",
                     "engine/tests/nt_driver_stack28.c","engine/tests/vs_replay.c",
                     *(f"engine/guest/ref{i}.c" for i in range(685,689))]:
            z.write(repo/path,path)
    with ZipFile(target) as z:
        if z.testzip():
            raise ValueError("Archive damaged")
    print(target)


if __name__ == "__main__":
    main()
