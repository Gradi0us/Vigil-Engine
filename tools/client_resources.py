"""Opt-in, bounded Android counters for short direct launches.

Run in the debug app UID. Never inspect a guest's memory, arguments or files.
Birth times identify successive process lifetimes locally, and are discarded.
Only interval lengths, CPU costs, run queue, faults, byte counts and RAM are
saved. Counters can be unavailable on vendor builds.
"""
import re
import shlex
import subprocess as sp

_SCRIPT = r"""
set -f
uid=$(id -u)
echo "hz $(getconf CLK_TCK)"
i=0
seen=0
idle=0
while [ "$i" -lt 85 ]; do
    now=$(date +%s%3N)
    got=0
    for p in $(pidof com.vigil.engine:engine libvigilrun.so); do
        case "$p" in *[!0-9]*|'') continue;; esac
        dir=/proc/$p
        read -r row < "$dir/stat" || continue
        set -- ${row##*) }
        [ "$#" -ge 20 ] || continue
        run=-1
        ready=-1
        read -r run ready unused < "$dir/schedstat" || { run=-1; ready=-1; }
        io=-1
        while read -r name value unused; do
            if [ "$name" = "read_bytes:" ]; then io=$value; break; fi
        done < "$dir/io"
        mem=-1
        while read -r name value unused; do
            if [ "$name" = "MemAvailable:" ]; then mem=$value; break; fi
        done < /proc/meminfo
        rss=-1
        swap=-1
        hwm=-1
        owner=
        while read -r name value unused; do
            case "$name" in VmRSS:) rss=$value ;; VmSwap:) swap=$value ;; VmHWM:) hwm=$value ;; Uid:) owner=$value ;; esac
        done < "$dir/status"
        [ "$uid" = "$owner" ] || continue
        birth=${20}
        echo "$now $p $birth ${12} ${13} ${10} ${18} $run $ready $io $mem $rss $swap $hwm"
        # schedstat on the process leader misses guest workers. Only read
        # scheduling counters in small processes, without spawning a command
        # per thread. Never emit command lines, CPU registers or task names.
        if [ "${18}" -le 128 ]; then
            set +f
            set -- "$dir"/task/[0-9]*
            set -f
            for t in "$@"; do
                tid=${t##*/}
                [ "$tid" != "$p" ] || continue
                read -r row < "$t/stat" || continue
                set -- ${row##*) }
                [ "$#" -ge 20 ] || continue
                read -r tr tq unused < "$t/schedstat" || continue
                echo "w $now $p $birth $tid ${20} $tr $tq"
            done
        fi
        got=1
    done
    if [ "$got" = 1 ]; then seen=1; idle=0
    elif [ "$seen" = 1 ]; then idle=$((idle+1)); [ "$idle" -lt 3 ] || break
    fi
    i=$((i+1))
    sleep .12
done
"""


def start():
    return sp.Popen(["adb", "shell", "-T", "run-as com.vigil.engine sh -c " + shlex.quote(_SCRIPT)],
                    stdout=sp.PIPE, stderr=sp.DEVNULL)


def finish(proc):
    try:
        out = proc.communicate(timeout=17)[0]
    except sp.TimeoutExpired:
        proc.kill()
        proc.communicate()
        return {"status": "collector_timeout"}
    return summarize(out) if proc.returncode == 0 else {"status": "collector_unavailable"}


def summarize(data):
    rows = data.splitlines()
    if not rows or not re.fullmatch(rb"hz [0-9]{1,5}", rows[0]):
        return {"status": "no_clock"}
    hz = int(rows[0][3:])
    if not hz:
        return {"status": "no_clock"}
    groups = {}
    workers = {}
    for line in rows[1:]:
        if re.fullmatch(rb"w [0-9]{1,16}(?: [0-9]{1,20}){6}", line):
            ms, pid, birth, tid, born, cpu, ready = map(int, line[2:].split())
            key = (pid, birth)
            if key in groups and groups[key][-1][0] == ms and tid != pid:
                workers.setdefault(key, {}).setdefault(ms, {})[(tid, born)] = (cpu, ready)
            continue
        if not re.fullmatch(rb"[0-9]{1,16}(?: [0-9]{1,20}){6}(?: (?:-1|[0-9]{1,20})){6,7}", line):
            continue
        ms, pid, birth, *counters = map(int, line.split())
        # Older captures lack VmHWM. A sampled RSS maximum is not a peak.
        if len(counters) == 10:
            counters.append(-1)
        groups.setdefault((pid, birth), []).append([ms, *counters])
    if not groups:
        return {"status": "no_samples"}
    result = {"status": "sampled", "processes": []}
    for process, series in groups.items():
        if len(series) < 2:
            continue
        if any(b[0] <= a[0] or b[0] - a[0] > 1000 for a, b in zip(series, series[1:])):
            continue
        def delta(index, start, stop):
            a, b = series[start][index], series[stop][index]
            return b - a if 0 <= a <= b else None

        def interval(start, stop):
            span = delta(0, start, stop)
            metrics = {"span_ms": span}
            for index, key, divisor in ((1, "user_ms", hz / 1000), (2, "kernel_ms", hz / 1000),
                                        (3, "major_faults", 1), (5, "leader_cpu_ms", 1000000),
                                        (6, "leader_runnable_ms", 1000000), (7, "disk_read_bytes", 1)):
                n = delta(index, start, stop)
                if n is not None:
                    metrics[key] = n if divisor == 1 else round(n / divisor, 2)
            # Only compare the same worker lifetime at the two endpoints.
            # Threads that enter or leave mid-window are not extrapolated.
            tasks = workers.get(process, {})
            left = tasks.get(series[start][0], {})
            right = tasks.get(series[stop][0], {})
            observed = []
            for key in left.keys() & right.keys():
                u, v = left[key]
                x, y = right[key]
                if x >= u and y >= v:
                    observed.append((x - u, y - v))
            if observed:
                cpu, ready = max(observed)
                metrics["workers"] = dict(
                    matched=len(observed),
                    busy_10pct=sum(x >= span * 100000 for x, _ in observed),
                    cpu_ms=round(sum(x for x, _ in observed) / 1e6, 2),
                    busiest_cpu_ms=round(cpu / 1e6, 2),
                    busiest_runnable_ms=round(ready / 1e6, 2),
                )
            return metrics

        row = {"samples": len(series), "sample_interval": interval(0, -1)}
        for index, key, summary in ((4, "max_threads", max), (8, "min_available_kib", min),
                                    (9, "max_rss_kib", max), (10, "max_swap_kib", max),
                                    (11, "peak_rss_kib", max)):
            values = [r[index] for r in series if r[index] >= 0]
            if values:
                row[key] = summary(values)
        # Last ~1s before the final sample. Not aligned with any API or exit event.
        tail = next(i for i, r in enumerate(series) if series[-1][0] - r[0] <= 1100)
        if tail > 0 and series[-1][0] - series[tail][0] >= 750:
            row["last_interval"] = interval(tail, -1)
        result["processes"].append(row)
    if not result["processes"]:
        return {"status": "insufficient_samples"}
    return result
