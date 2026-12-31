"""One foreground sample of the Android runtime. Starts no app.

Run with ANDROID_SERIAL set. The clock helper is built with the Android NDK
from tools/vigil_clock.c. The default sample is idle. Pass --walk explicitly
only in a clear area with the game open and ready for movement.
"""
import argparse
import json
import math
import os
from pathlib import Path
import re
import shlex
import subprocess
import tempfile
import uuid

from vigil_frame_report import analyse, chip_level, heat_sample

PKG = "com.vigil.engine"
PLAY = "com.vigil.engine.PlayActivity"


def adb(*args):
    return subprocess.check_output(["adb", *args], timeout=65)


def shell(cmd):
    return adb("shell", "-T", cmd).decode(errors="replace").replace("\r", "")


def layer_name(output):
    fragment = f"SurfaceView[{PKG}/{PLAY}](BLAST)"
    options = [row.strip().split("{",1)[-1].split(" parentId",1)[0]
               for row in output.splitlines() if fragment in row]
    if len(options) != 1:
        raise RuntimeError(f"Expected one active Vigil surface, found {len(options)}")
    return options[0]


def current_pid():
    if f"{PKG}/{PLAY}" not in shell("dumpsys window|grep mCurrentFocus"):
        raise RuntimeError("Vigil play activity is not in the foreground")
    return int(shell("pidof " + PKG + ":engine").strip())


def poll_delay(ring):
    # SurfaceFlinger can retain only 63 frames, even on 120/144 Hz devices.
    # Keep room for the command itself and require overlap in the analyser.
    rows = ring.strip().splitlines()
    if len(rows) < 10 or not rows[0].isdigit():
        raise RuntimeError("No latency ring for selected layer")
    period = int(rows[0]) * 1e-9
    if not 0.001 <= period <= 0.1:
        raise RuntimeError("Invalid display refresh period")
    return min(1.0, max(.08, min(period, 1/120) * (len(rows)-1) * .6))


def measure(base, clock, pid, walk, seconds=20):
    layer = layer_name(shell("dumpsys SurfaceFlinger --list"))
    lat = "dumpsys SurfaceFlinger --latency " + shlex.quote(layer)
    delay = poll_delay(shell(lat))
    probe = """CLOCK_HELPER
cat /proc/meminfo|grep -E 'MemAvailable|SwapFree|MemTotal|SwapTotal|Dirty:'
cat /proc/vmstat |grep -E 'pswp|pgmajfault|pgscan_direct'
P=RUNTIME_PID
if [ -d "/proc/$P" ];then cat /proc/$P/status | grep -E 'VmRSS|VmSwap|RssAnon|RssFile|RssShmem'; cat /proc/$P/stat | cut -d' ' -f10,12,14,15;fi
echo threads_begin;cat /proc/$P/task/*/stat 2>/dev/null;echo threads_end;cat /proc/stat|grep '^cpu';
echo sched_start
for task in /proc/$P/task/*; do if read runtime ready slices 2>/dev/null < "$task/schedstat"; then echo ${task##*/} "$runtime" "$ready" "$slices";fi;done
echo sched_end
for v in /sys/devices/system/cpu/cpufreq/policy*/scaling_cur_freq;do cat $v;done
""".replace("CLOCK_HELPER",clock).replace("RUNTIME_PID",str(pid))
    hz = int(shell("getconf CLK_TCK").strip())
    # Keep the section names: SKIN may have both a cached and a live value.
    thermometer = (clock + "; dumpsys thermalservice | grep -iE "
                   "'temperatures|mType=(0|1|3|13),|thermal status:'; dumpsys battery|grep temperature")
    heat = shell(thermometer)
    initial = heat_sample(heat)
    if walk and max(chip_level(initial) or 0, initial.get("os_level",0)) >= 4:
        raise RuntimeError("Critical thermal signal. Do not inject movement while the phone is hot.")
    if pid != current_pid():
        raise RuntimeError("Engine changed before capture")
    if walk:
        pairs = 12 if seconds == 36 else 8
        motion = f"input keyevent --duration {seconds*500//pairs}" + " KEYCODE_W KEYCODE_S"*pairs
    else:
        motion = f"sleep {seconds}"
    proc = "grep '^pgpgout ' /proc/vmstat"
    pss = f"dumpsys meminfo {pid} | grep 'TOTAL PSS:'"
    jobs = []
    with tempfile.TemporaryFile() as raw, tempfile.TemporaryFile() as mem, tempfile.TemporaryFile() as therm:
        try:
            for cmd, log in [(f"for i in $(seq 1 {math.ceil((seconds+2)/delay)});do {lat};sleep {delay:.3f};done",raw),
                             (f"for i in $(seq 1 {seconds//2+1});do {probe}sleep 2;done",mem),
                             (f"for i in $(seq 1 {seconds//5-1});do sleep 5; {thermometer};done",therm)]:
                jobs.append(subprocess.Popen(["adb","shell","-T",cmd], stdout=log))
            times = shell(f"{proc}; {clock} && {motion} && {clock}; {proc}")
            final_heat = shell(thermometer)
            ram = shell(pss)
            for job in jobs:
                if job.wait(timeout=25):
                    raise RuntimeError("ADB collector failed")
        finally:
            for job in jobs:
                if job.poll() is None:
                    job.terminate()
                    job.wait(timeout=8)
        if pid != current_pid():
            raise RuntimeError("Game lost focus or changed process during sample")
        raw.seek(0)
        mem.seek(0)
        base.with_suffix(".txt").write_bytes(times.encode()+raw.read())
        base.with_suffix(".mem").write_bytes(mem.read())
        therm.seek(0)
        base.with_suffix(".skin").write_bytes(heat.encode()+b"\n"+therm.read()+b"\n"+final_heat.encode())
    report = analyse(base,hz)
    if len(report["surface"]["per_second"]) != seconds:
        raise ValueError("Unexpected sample duration")
    writes = [int(k) for k in re.findall(r"^pgpgout\s+(\d+)$", times, re.M)]
    if len(writes)==2 and writes[1] >= writes[0]:
        report["device_pgpgout_kib"] = writes[1]-writes[0]
    if match := re.search(r"TOTAL PSS:\s+(\d+)",ram):
        report["engine_pss_kib"] = int(match[1])
    report.update(sample="walk" if walk else "static", clock_ticks=hz, package=PKG)
    base.with_suffix(".json").write_text(json.dumps(report,indent=2), encoding="utf-8")
    print({k:v for k,v in report.items() if k not in ("threads","device_cpu")})


def main():
    global PKG
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("prefix",type=Path)
    p.add_argument("--clock",type=Path,required=True)
    p.add_argument("--walk",action="store_true")
    p.add_argument("--pc",action="store_true",help="Measure the installed Vigil PC package")
    p.add_argument("--seconds",type=int,choices=(20,36),default=20)
    args=p.parse_args()
    if args.pc:
        PKG = "com.vigil.pc"
    if not os.environ.get("ANDROID_SERIAL"):
        p.error("Set ANDROID_SERIAL to the selected test device")
    if not args.clock.is_file() or not re.fullmatch(r"[\w-]+",args.prefix.name):
        p.error("Supply the compiled clock and a prefix with no extension")
    if any(args.prefix.with_suffix(s).exists() for s in (".txt",".mem",".json",".skin")):
        p.error("Choose a new prefix. Existing results are never overwritten.")
    args.prefix.parent.mkdir(exist_ok=True,parents=True)
    pid=current_pid()
    clock="/data/local/tmp/vigil-clock-"+uuid.uuid4().hex
    adb("push",str(args.clock),clock)
    try:
        shell("chmod 700 "+clock)
        measure(args.prefix,clock,pid,args.walk,args.seconds)
    finally:
        shell("rm -f "+clock)


if __name__ == "__main__":
    main()
