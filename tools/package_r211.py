"""Package sanitized R21.1 measurements. Raw game logs and screenshots stay local."""
from pathlib import Path
from zipfile import ZipFile, ZIP_DEFLATED
from statistics import median
import argparse
import hashlib
import json
import re
from compare_r20 import read
from compare_game21 import compare
from async_r211 import detail


def collect(root):
    def load(name):
        return json.loads(read(root/name))
    sha=hashlib.sha256((root/'Vigil-Engine-R21.1-preview.apk').read_bytes()).hexdigest()
    result=dict(apk_sha256=sha)
    result["reference19"]={k:v["counts"] for k,v in load("ref637reg/comparison.json").items()}
    result["extended"]=load("r211-compare.json")
    result["afd_repeat"]=load("afd637-repeat.json")
    result["files"]=load("files637.json")
    result["profiles"]={}
    for mode in ("auto","native","virtual","compat"):
        lines=read(root/f"profile637-{mode}.txt").splitlines()
        entry=dict(identity=[s for s in lines if s.startswith("QA646 ")])
        for api in ("d11","d12"):
            name=f"pre637{api}" if mode=="auto" else f"{mode}{api}-637"
            entry[api]=re.findall(r"(\d+) đạt, (\d+) sai",read(root/(name+".txt")))
        result["profiles"][mode]=entry
    result["async"]={}
    result["direct"]={}
    for build in (636,637):
        afd=read(root/f"afd{build}.txt")
        result["async"][build]=dict(threads=re.findall(r"Threads:\s*(\d+)",afd),
            tests=re.findall(r"thietbi: (\d+/\d+)",afd),
            tcp=[l for l in read(root/f"net{build}.txt").splitlines() if l.startswith("QA647 ")])
        direct=compare(root,build)
        if build==637 and direct["apk_sha256"]!=sha:raise ValueError("wrong APK")
        result["direct"][build]={k:dict(codes=v["exit_codes"],ms=v["same_exit_ms"],
            median_ms=median(v["same_exit_ms"]) if v["same_exit_ms"] else None) for k,v in direct["profiles"].items()}
    result["overlay"]=[]
    for path in sorted(root.glob("hud637-*.log")):
        meta=load(path.with_suffix(".evidence.json").name)
        if meta["apk_sha256"]!=sha:raise ValueError("wrong HUD test APK")
        result["overlay"].append(dict(hud=meta["hud_requested"],history=meta["history_requested"],
            exit_codes=re.findall(r"process_exit (\d+)",read(path))))
    result["launcher"]=[detail(path) for path in sorted(root.glob("hyp637-*-full.log"))]
    if any(row["apk"]!=sha for row in result["launcher"]):raise ValueError("wrong launcher APK")
    return result


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory",type=Path)
    root=parser.parse_args().directory
    result=collect(root)
    if len(result["launcher"])!=3 or len(result["overlay"])!=4:raise ValueError("incomplete matrix")
    with ZipFile(root/"R21.1-QA.zip","w",ZIP_DEFLATED) as z:
        z.writestr("qa637.json",json.dumps(result,indent=2))
        for doc in Path("docs").glob("R21.1-*.md"):z.write(doc,doc.name)
        for f in ("vivo_r21","afd_r211","async_r211","compare_sophon","compare_game21","compare_r1882",
                  "compare_r20","transport_r194","summarize_network21","package_r211"):
            z.write("tools/"+f+".py")


if __name__=="__main__":main()
