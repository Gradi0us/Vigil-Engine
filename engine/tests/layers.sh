#!/bin/sh
# Chạy từ engine sau make all arm64 guest vkguest.
set -eu
out=${OUT:-build}
g=$out/guest
mkdir -p "$out/test"
export VIGIL_ROOT="$(cd "$out/test" && pwd)/layers" VIGIL_STATS=1
${WCC:-x86_64-w64-mingw32-gcc} -O2 -Wall -Wextra tests/hot.c -o "$g/hot.exe"
${WCC:-x86_64-w64-mingw32-gcc} -O2 -Wall -Wextra tests/map.c -o "$g/map.exe"
for cc in gcc aarch64-linux-gnu-gcc; do
    "$cc" -std=gnu11 -O2 -Wall -Wextra tests/depth.c -o "$out/test/depth-$cc"
    "$cc" -std=gnu11 -O2 -Wall -Wextra tests/snd_clock.c -pthread -lm -o "$out/test/clock-$cc"
done
"$out/test/clock-gcc"
qemu-aarch64 -L /usr/aarch64-linux-gnu "$out/test/clock-aarch64-linux-gnu-gcc"
"$out/test/depth-gcc"
qemu-aarch64 -L /usr/aarch64-linux-gnu "$out/test/depth-aarch64-linux-gnu-gcc"
for arch in x64 arm64; do
    runner="$out/vigil-run"
    if [ "$arch" = arm64 ]; then runner="qemu-aarch64 -cpu max -L /usr/aarch64-linux-gnu $out/vigil-run-arm64"; fi
    bench() {
        switch=$1
        shift
        for flag in 0 1; do
            echo "$arch $switch=$flag $*"
            export VIGIL_OPT="$switch=$flag"
            log="$out/test/$arch.$switch.$flag"
            if ! (time -p timeout 180 $runner "$@") >"$log.out" 2>"$log.err"; then
                cat "$log.out" "$log.err"
                exit 1
            fi
            tail -1 "$log.out"
            awk -v key="$switch" '$1==key || /^(real|user|sys)/' "$log.err"
            if [ "$flag" = 1 ]; then
                case "$arch.$switch" in
                    *.gpu.luong)
                        awk -v key="$switch" '$1==key && $4+0>0 {ok=1} END {exit !ok}' "$log.err" ||
                            { echo "Không vào đường tối ưu $switch"; exit 1; } ;;
                    arm64.cpu.anhxa)
                        awk '$1=="cpu.anhxa" && $4+0>0 {ok=1} END {exit !ok}' "$log.err" ||
                            echo "Chỉ kiểm được đường chép dự phòng" ;;
                esac
            fi
        done
    }
    $runner "$g/hot.exe"
    VIGIL_OPT=cpu.anhxa=1 $runner "$g/map.exe"
    bench cpu.anhxa "$g/map.exe"
    VG_JIT_DUAL=1 VIGIL_OPT=cpu.anhxa=1 $runner "$g/map.exe"
    bench nhip.tieng "$g/snd.exe"
    if [ "$arch" = arm64 ]; then runner="qemu-aarch64 -cpu max $out/vigil-run-arm64"; fi
    for exe in d10 d11 hlsl dxgi d2d ep11 d10_32 d11_32 hlsl_32 dxgi_32 d2d_32; do
        case "$exe" in *_32) [ -s "$g/$exe.exe" ] || continue ;; esac
        VIGIL_OPT=tat timeout 180 $runner "$g/$exe.exe"
    done
    VIGIL_OPT=tat timeout 180 $runner "$g/d3d11cube.exe" 8
    VIGIL_OPT=tat timeout 180 $runner "$g/d3d11luong.exe" 5
    bench gpu.luong "$g/d11.exe" drawqueue
done
