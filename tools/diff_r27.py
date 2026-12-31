"""Compare trusted, locally compiled Vigil fixtures on Windows and Linux."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory


def run(cmd, case, cwd):
    try:
        p = subprocess.run(cmd, capture_output=True, timeout=60, cwd=cwd)
    except subprocess.TimeoutExpired:
        return {"status":"TIMEOUT"}
    except OSError:
        return {"status":"BLOCKED"}
    lines = (p.stdout + p.stderr).decode(errors="replace").splitlines()
    rows = [s for s in lines if s.startswith((f"QA{case} ", f"FAIL{case} "))]
    status = "FAIL" if p.returncode or any(s.startswith("FAIL") for s in rows) else (
        "PASS" if rows else "INCONCLUSIVE")
    return dict(status=status, rows=rows, code=p.returncode)


def compare(root, case, arm, build=644):
    exe = root / f"ref{case}.exe"
    engine = root / f"build{build}" / ("vigil-run-arm64" if arm else "vigil-run")
    launch = ["/usr/bin/qemu-aarch64","-cpu","max","-L","/usr/aarch64-linux-gnu","/vigil"] if arm else ["/vigil"]
    if not exe.is_file() or not engine.is_file():
        return dict(status="BLOCKED")
    with TemporaryDirectory() as tmp:
        guest = Path(tmp) / exe.name
        guest.write_bytes(exe.read_bytes())
        digest = hashlib.sha256(guest.read_bytes()).hexdigest()
        win = run([guest], case, tmp)
        linux = run(["docker","run","--rm","--network","none",
                     "-v",f"{engine}:/vigil:ro","-v",f"{tmp}:/qa:ro",
                     "-w","/tmp","-e","VIGIL_SHARED_EVENTS=1","-e","VIGIL_CHILD="+" ".join(launch),
                     "vigil-engine5:u2404",*launch,"--root","/tmp",f"/qa/{exe.name}"],case,tmp)
        status = next((r["status"] for r in (win,linux) if r["status"]!="PASS"),
                      "PASS" if win["rows"]==linux["rows"] else "FAIL")
        return dict(status=status,sha256=digest,windows=win,vigil_linux=linux,arch="arm64" if arm else "x64")


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root",type=Path)
    parser.add_argument("--arm",action="store_true")
    parser.add_argument("--build",type=int,choices=(644,645,646,647,648,649),default=644)
    args=parser.parse_args()
    cases = (666,672,673,676,677,678)
    if args.build >= 645:
        cases += (655,662,679,681)
    if args.build >= 646:
        cases += (682,683,684)
    if args.build >= 647:
        cases += (685,686,687)
    if args.build >= 648:
        cases += (688,)
    if args.build >= 649:
        cases += (689,690,691)
    results={n:compare(args.root.resolve(),n,args.arm,args.build) for n in cases}
    print(json.dumps(results,indent=2))
    raise SystemExit(int(any(r["status"]!="PASS" for r in results.values())))
