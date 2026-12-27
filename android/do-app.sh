#!/usr/bin/env bash
# Chạy từ máy có adb. CPU 100% tương ứng một nhân.
set -eu
export MSYS_NO_PATHCONV=1
pkg=${1:-com.vigil.pc}
[[ $pkg =~ ^[a-zA-Z0-9_.]+$ ]] || exit 2
adb get-state >/dev/null
measure() {
  adb shell sh -s "$pkg" "$1" <<'DEVICE'
pkg=$1
phase=$2
hz=$(getconf CLK_TCK 2>/dev/null)
ticks() {
  # Sau dấu ) là trường thứ 3 của /proc/pid/stat.
  sed 's/^.*) //' "/proc/$1/stat" 2>/dev/null | awk 'NF>=20 {print $12+$13, $18, $20}'
}
sample() {
  pid=$1 name=$2
  case "$name" in
    *:engine) activity=PlayActivity ;;
    *:desk) activity=DesktopActivity ;;
    *) activity=MainActivity ;;
  esac
  # gfxinfo chỉ đếm HWUI. Chọn lớp SurfaceView của game hoặc cửa sổ bàn.
  layer=$(dumpsys SurfaceFlinger --list | awk -v pkg="$pkg" -v a="$activity" '
    index($0,pkg) && index($0,a) && !/Background|ActivityRecord|InputSink|Snapshot|Splash Screen/ {
      if ((a=="PlayActivity") != (index($0,"SurfaceView")>0)) next
      if (!plain) plain=$0
      if (/BLAST/) best=$0
    } END {print best ? best : plain}')
  latency() { dumpsys SurfaceFlinger --latency "$layer" 2>/dev/null; }
  start=$(ticks "$pid")
  read begin rest < /proc/uptime
  if [ -n "$layer" ]; then
    # Vòng của SurfaceFlinger chỉ giữ khoảng 128 khung.
    frames=$(
      {
        latency
        echo START
        while :; do
          read now rest < /proc/uptime
          awk -v t="$now" -v b="$begin" 'BEGIN {exit !(t-b < 30)}' || break
          sleep 0.4
          latency
        done
      } | awk '
        /^START/ {started=1; next}
        NF==3 && $2 ~ /^[0-9]+$/ && $2>0 && $2<9e18 {
          if ($2+0 > last) {last=$2+0; if(started) n++}
        }
        END {print last ? n+0 : "NA"}')
  else
    sleep 30
    frames=NA
  fi
  read finish rest < /proc/uptime
  final=$(ticks "$pid")
  cpu=$(echo "$start $final" | awk -v hz="$hz" -v b="$begin" -v e="$finish" '
    NF==6 && $3==$6 && hz>0 && e>b {printf "%.2f",100*($4-$1)/(hz*(e-b)); ok=1}
    END {if(!ok) print "NA"}')
  threads=$(echo "$final" | awk '{if(NF) print $2}')
  if [ -z "$threads" ]; then
    threads=$(ps -T -p "$pid" -o PID | awk -v id="$pid" '$1==id {n++} END {print n ? n : "NA"}')
  fi
  pss=$(dumpsys meminfo "$pid" | awk '/TOTAL PSS:/ {print $3;exit} $1=="TOTAL" && $2~/^[0-9]+$/ {print $2;exit}')
  if [ -z "$pss" ]; then frames=NA; fi
  printf "%-10s %-28s %7s %10s %8s %9s %9s\n" "$phase" "$name" "$pid" "${pss:-NA}" "$threads" "$cpu" "$frames"
}
rows=$(ps -A -o PID,NAME | awk -v p="$pkg" '$2==p || index($2,p ":")==1')
if [ -z "$rows" ]; then echo "$phase: không thấy $pkg" >&2; exit 1; fi
while read pid name; do
  sample "$pid" "$name" </dev/null &
done <<ROWS
$rows
ROWS
wait
DEVICE
}
printf "%-10s %-28s %7s %10s %8s %9s %9s\n" STATE PROCESS PID PSS_KiB THREADS CPU_% FRAMES
for phase in desktop game return; do
  case $phase in
    desktop) message="Để desktop đứng yên" ;;
    game) message="Mở game toàn màn hình, đợi có hình" ;;
    return) message="Thoát game, đợi desktop hiện lại" ;;
  esac
  read -r -p "$message rồi nhấn Enter để đo 30 giây. "
  measure "$phase"
done
