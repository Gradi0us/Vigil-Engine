#!/bin/sh
# Chạy mọi phép thử của engine. Gọi qua `make test`.
# Mỗi EXE chạy trên bản x64 (thông dịch) và bản ARM64 (dịch mã, qua qemu-aarch64 nếu máy này không phải ARM64).
cd "$(dirname "$0")/.." || exit 1
# PHAN="loi exe w32 linux 3d arm3d" chọn phần chạy; đặt từng phần thì chạy song song được, mỗi phần một thư mục riêng
OUT=${OUT:-build}; G=$OUT/guest; T=$OUT/test${PHAN:+/$(echo $PHAN | tr " " -)}; mkdir -p "$T"
coi() { case " ${PHAN:-loi exe w32 linux 3d arm3d} " in *" $1 "*) return 0 ;; esac; return 1; }
export VIGIL_ROOT="$(cd "$T" && pwd)/c"; rm -rf "$VIGIL_ROOT" # lượt trước bị ngắt giữa chừng thì để lại đồ cài dở
X="$OUT/vigil-run"
if [ "$(uname -m)" = aarch64 ]; then A="$X"; else A="qemu-aarch64 -cpu max -L /usr/aarch64-linux-gnu $OUT/vigil-run-arm64"; fi
export QEMU_LD_PREFIX=${QEMU_LD_PREFIX:-/usr/aarch64-linux-gnu} # tiến trình con do EXE mở không có -L
fail=0
ok() { echo "đạt  $1"; }
no() { echo "SAI  $1"; fail=1; }
self() { # EXE tự kiểm: mã thoát 0 là đạt
    n=$1; shift
    for k in x64 arm64; do
        [ $k = x64 ] && R=$X || R=$A
        if timeout 120 $R "$G/$n.exe" "$@" > "$T/$n.$k.txt" 2> "$T/$n.$k.err"; then ok "$n $k: $(tail -1 "$T/$n.$k.txt" | tr -d '\r')"; else no "$n $k"; grep -a SAI "$T/$n.$k.txt"; tail -3 "$T/$n.$k.err"; fi
    done
}
smc_test() {
    for k in x64 arm64; do
        [ "$k" = x64 ] && R=$X || R=$A
        if timeout 240 $R --stats "$G/$1.exe" > "$T/$1.$k.txt" 2> "$T/$1.$k.err"; then
            ok "$1 $k $(tail -1 "$T/$1.$k.txt" | tr -d '\r')"
        else
            no "$1 $k"
            tail -3 "$T/$1.$k.txt" "$T/$1.$k.err"
        fi
    done
    if grep -aq 'QEMU internal SIGSEGV' "$T/$1.arm64.err"; then # QEMU tự ngã, không phải engine: chạy tay trên máy ARM thật
        echo "BỎ QUA $1 arm64: QEMU không giữ được trang mã bị khoá ghi, phải thử trên máy thật"; return
    fi
    line=$(grep -a '^cpu.tusua ' "$T/$1.arm64.err" | tail -1)
    echo "$1 arm64 $line"
    echo "$line" | grep -Eq 'faults=[1-9][0-9]{0,2} hot_pages=[1-9][0-9]* byte_drops=[1-9][0-9]*' || no "$1 cpu.tusua"
}
same() { # so từng byte với bản dịch thẳng cho Linux
    n=$1; shift
    "$T/$n.native" "$@" > "$T/$n.want" 2> /dev/null
    for k in x64 arm64; do
        [ $k = x64 ] && R=$X || R=$A
        timeout 180 $R "$G/$n.exe" "$@" 2> "$T/$n.$k.err" | tr -d '\r' > "$T/$n.$k.txt"
        if cmp -s "$T/$n.want" "$T/$n.$k.txt"; then ok "$n $k: giống hệt bản Linux"; else no "$n $k: khác bản Linux"; diff "$T/$n.want" "$T/$n.$k.txt" | head -5; fi
    done
}

if coi loi; then
if grep -Ein '(^|[^[:alnum:]])(npu|np_|roi_|neuron|aneuralnetworks|ahardwarebuffer)|->np([^[:alnum:]]|$)' \
    d3d_fluid.inc shader/anh_cuoi.comp shader/flow.comp shader/giua.comp shader/van_toc.comp shader/ghep.frag tests/fluid_bench.c; then
    no fluid_gpu_only
elif [ "$?" = 1 ]; then ok fluid_gpu_only; else no fluid_gpu_only; fi
for test in npu_filters_host npu_present; do
    gcc -std=gnu11 -O2 -Wall -Wextra "tests/$test.c" -pthread -lm -o "$T/$test" &&
        timeout 15 "$T/$test" && ok "$test" || no "$test"
done
gcc -std=gnu11 -O2 -Wall -Wextra -I. -I../core -ffunction-sections -Wl,--gc-sections tests/nhom_thu.c toi_uu.c -pthread -lm -o "$T/nhom_thu" &&
    VIGIL_OPT="" "$T/nhom_thu" && ok nhom_thu || no nhom_thu
gcc -std=gnu11 -O2 -Wall -Wextra tests/vk_guest_memory.c -pthread -o "$T/vk_guest_memory" &&
    "$T/vk_guest_memory" && ok vk_guest_memory || no vk_guest_memory
gcc -std=gnu11 -O2 -Wall -Wextra -I. -I../core tests/vai_thu.c toi_uu.c ../core/nhip.c -pthread -lm -o "$T/vai_thu" &&
    "$T/vai_thu" && ok vai_thu || no vai_thu
gcc -std=gnu11 -O2 -Wall -Wextra tests/npu_thu.c -pthread -lm -o "$T/npu_thu" && timeout 15 "$T/npu_thu" && ok npu_thu || no npu_thu
gcc -std=gnu11 -O2 -Wall -Wextra tests/man_thu.c -o "$T/man_thu" && "$T/man_thu" && ok man_thu || no man_thu
if command -v i686-w64-mingw32-nm > /dev/null && command -v python3 > /dev/null; then PYTHONUTF8=1 python3 ../tools/so_byte32.py > "$T/byte32.txt" && ok "tham số 32 bit: $(tail -1 "$T/byte32.txt")" || no "tham số 32 bit: $(head -3 "$T/byte32.txt")"; fi
gcc -std=gnu11 -O2 -Wall -Wextra -I. -I../core tests/snd_clock.c bo_nho.c toi_uu.c dieu_phoi.c ../core/nhip.c -pthread -lm -o "$T/snd_clock" &&
    "$T/snd_clock" > "$T/snd_clock.txt" &&
    VIGIL_OPT=mem.dong=1 "$T/snd_clock" > "$T/snd_dynamic.txt" && ok snd_clock || no snd_clock
gcc -std=gnu11 -O2 -Wall -Wextra -o "$T/arm_caps" tests/arm_caps.c && "$T/arm_caps" && ok "tắt từng tính năng ARM" || no arm_caps
gcc -std=gnu11 -O2 -Wall -Wextra -I. -I../core tests/jit_index.c -o "$T/jit_index" &&
    "$T/jit_index" && ok "JIT cache index" || no jit_index
gcc -std=gnu11 -O2 -Wall -Wextra -o "$T/vai_thu" tests/vai_thu.c toi_uu.c ../core/nhip.c -lm -lpthread 2> "$T/vai_thu.dung" && "$T/vai_thu" > /dev/null 2>&1 && ok "vai_thu: chọn nhân theo sức" || no "vai_thu"
gcc -std=gnu11 -O2 -I. -I../core -o "$T/ram_thu" tests/ram_thu.c bo_nho.c dieu_phoi.c toi_uu.c ../core/nhip.c -lm -lpthread && "$T/ram_thu" cao > "$T/cao.txt" 2>&1 && ok "$(tail -1 "$T/cao.txt")" || no "mức cao"
gcc -std=gnu11 -O2 -Wall -Wextra -I. -I../core tests/ram_dong.c dieu_phoi.c toi_uu.c ../core/nhip.c -lm -lpthread -o "$T/ram_dong" &&
    VIGIL_STATS=1 VIGIL_OPT=mem.dong=1 VIGIL_RAM_MB=1024 "$T/ram_dong" > "$T/ram_dong.txt" &&
    grep -q 'heap_spare=4096/4096/8388608/8388608' "$T/ram_dong.txt" &&
    ok "mem.dong tăng, trần, co, khe rảnh, áp lực, giữ dữ liệu" || no "mem.dong"
VIGIL_STATS=1 "$T/ram_thu" ledger > "$T/ledger.txt" &&
    grep -q 'pending=49680/30474240 .*pending_MiB=0.0474/29.0625' "$T/ledger.txt" &&
    grep -q 'MemAvailable=.*RssAnon=.*RssFile=.*VmSwap=.*bc=0/800 .*heap=333/456' "$T/ledger.txt" && ok "R1 đỉnh RAM" || no "R1 sổ RAM"
VIGIL_LOW_BYTES=209715200 VIGIL_OPT=mem.ramthat=1 "$T/ram_thu" room && ok "R3 ngưỡng RAM" || no "R3 ngưỡng RAM"
gcc -std=gnu11 -O2 -Wall -Wextra -I. -I../core tests/ram_disk.c -o "$T/ram_disk" &&
    "$T/ram_disk" && ok "RAM hạn mức, tốc độ, ghi lại, ô nóng, đẩy sớm, hết chỗ và trang 0" || no "RAM hạn mức, tốc độ, ghi lại, ô nóng, đẩy sớm, hết chỗ và trang 0"
gio="$T/odia.gio"
: > "$gio"
"$T/ram_disk" "$gio" 32 && "$T/ram_disk" "$gio" 16 && "$T/ram_disk" "$gio" -1 &&
    ok "đổi mức bảo vệ giữa các lần chạy" || no "đổi mức bảo vệ"
VIGIL_PAGE_MB=8192 "$T/ram_thu" quota > "$T/quota.txt" &&
    grep -q 'mem.tran .*quota=32768.000/32768 MB EXHAUSTED new=12 rewrite=3' "$T/quota.txt" &&
    ok "sổ hạn mức và ghi lại" || no "sổ hạn mức và ghi lại"
for page in 2048 4096 8192 12288; do
    VIGIL_PAGE_MB=$page "$T/ram_thu" cache && ok "đệm $page" || no "đệm $page"
done
VIGIL_OPT=mem.onong=0 VIGIL_PAGE_MB=4096 "$T/ram_thu" cache && ok "tắt ô nóng" || no "tắt ô nóng"
VIGIL_RAM_MB=1024 VIGIL_PAGE_CACHE_MB=128 "$T/ram_thu" limit && ok "trần CPU GPU" || no "trần CPU GPU"
VIGIL_RAM_MB=0 VIGIL_PAGE_MB=0 VIGIL_PAGE_CACHE_MB=0 "$T/ram_thu" auto && ok "RAM tự động" || no "RAM tự động"
VIGIL_STATS=1 "$T/ram_thu" timing && ok "R4 hợp khoảng và thời gian luồng" || no "R4 thời gian"
if command -v clang > /dev/null && [ -d /usr/aarch64-linux-gnu ]; then # NDK của Android là clang: soát trước để khỏi vấp lúc dựng APK
    for f in *.c; do clang --target=aarch64-linux-gnu --sysroot=/usr/aarch64-linux-gnu -isystem /usr/aarch64-linux-gnu/include -idirafter /usr/include -I. -I../core -fsyntax-only -std=gnu11 -w "$f" 2>> "$T/clang.txt" || echo "$f"; done > "$T/clang.sai" 2>&1
    [ -s "$T/clang.sai" ] && no "clang: $(tr '\n' ' ' < "$T/clang.sai")" || ok "clang dịch được mọi tệp"
fi
echo "== lõi CPU"
mkdir -p "$T/frame-log"
gcc -std=gnu11 -O2 -Wall -Wextra -I. -I../core tests/frame_log.c -o "$T/frame-log/check" -lpthread -lm &&
    (cd "$T/frame-log" && rm -f khung-cham.csv && VIGIL_RESULTS=. ./check) &&
    ok "giữ nút qua Present và ghi khung chậm" || no "ghi khung chậm"
gcc -std=gnu11 -O2 -pthread -o "$T/cpu_diff" tests/cpu_diff.c interp.c x87.c decode.c toi_uu.c $(ls x86_32*.c 2> /dev/null) -lm && { "$T/cpu_diff" > "$T/cpu_diff.txt" 2>&1 && ok "$(tail -1 "$T/cpu_diff.txt")" || no cpu_diff; } &
P1=$!
${ARMCC:-aarch64-linux-gnu-gcc} -std=gnu11 -O2 -Wall -Wextra -o "$T/jit_diff" tests/jit_diff.c jit.c $(ls jit_*.c 2> /dev/null) interp.c x87.c decode.c toi_uu.c $(ls x86_32*.c 2> /dev/null) -lm -lpthread && { ${A%% "$OUT"*} "$T/jit_diff" > "$T/jit_diff.txt" 2>&1 && ok "$(tail -1 "$T/jit_diff.txt")" || no jit_diff; } &
P2=$!
wait $P1; wait $P2
echo "x87 host $(uname -m), thời gian QEMU chỉ để thử" > "$T/x87_trig.txt"
${A%% "$OUT"*} "$T/jit_diff" one 6 trig >> "$T/x87_trig.txt" 2>&1 && ok "x87 trig: $(tail -1 "$T/x87_trig.txt")" || no x87_trig
grep -q " 0 sai" "$T/cpu_diff.txt" || fail=1
grep -q " 0 sai" "$T/jit_diff.txt" || fail=1
for split in 0 1; do
    for spin in 0 1; do
        VIGIL_OPT="cpu.cache=0,cpu.quaynhe=$spin,cpu.khoanhe=1,cpu.ghikhung=2,cpu.tach=$split" timeout 60 ${A%% "$OUT"*} "$T/jit_diff" spin &&
            ok "quay nhẹ=$spin, poll và tranh khóa tach=$split" || no "quay nhẹ=$spin tach=$split"
    done
    VIGIL_OPT="cpu.cache=0,cpu.dichtruoc=1,cpu.ghikhung=2,cpu.tach=$split,cpu.dichphu=$split" timeout 60 ${A%% "$OUT"*} "$T/jit_diff" ahead &&
        ok "dịch trước, gỡ mã đồng thời tach=$split" || no "dịch trước tach=$split"
done
VG_NO_LSE=1 VIGIL_OPT="cpu.cache=0,cpu.quaynhe=1,cpu.ghikhung=2" timeout 60 ${A%% "$OUT"*} "$T/jit_diff" spin &&
    ok "quay nhẹ không LSE" || no "quay nhẹ không LSE"
for x15 in base noico rezero haidich all; do
    opts="cpu.cache=0,cpu.trabam=1,cpu.noico=0,cpu.rezero=0,cpu.haidich=0"
    case "$x15" in
        base) ;;
        all) opts="cpu.cache=0,cpu.trabam=0,cpu.tach=1,cpu.noico=1,cpu.rezero=1,cpu.haidich=1" ;;
        *) opts="$opts,cpu.$x15=1" ;;
    esac
    log="$T/x15-$x15.txt"
    if TMPDIR="$T" VIGIL_PERFMAP=1 VIGIL_OPT="$opts" ${A%% "$OUT"*} "$T/jit_diff" x15 > "$log" 2>&1; then
        perf=$(sed -n 's/^VIGIL_PERFMAP //p' "$log")
        grep -Fq ' fixture.exe+0x0' "$perf" && grep -Fq ' stub.plus_seven' "$perf" &&
            ok "R15 $x15" || no "perf R15 $x15"
    else
        cat "$log"; no "R15 $x15"
    fi
done
SECS=2 VIGIL_OPT="cpu.cache=0,cpu.noico=1,cpu.rezero=1,cpu.haidich=1" ${A%% "$OUT"*} "$T/jit_diff" > "$T/x15-diff.txt" 2>&1 &&
    ok "jit_diff R15" || no "jit_diff R15"
${ARMCC:-aarch64-linux-gnu-gcc} -std=gnu11 -O2 -Wall -Wextra -o "$T/jit_xem" tests/jit_xem.c jit.c jit_*.c interp.c x87.c decode.c toi_uu.c x86_32*.c -lm -lpthread || no jit_xem
for iat in 0 1; do
    opts="cpu.iat=$iat,cpu.trabam=1,cpu.cache=0"
    VIGIL_OPT="$opts" ${A%% "$OUT"*} "$T/jit_diff" iat && ok "CALL IAT $iat" || no "CALL IAT $iat"
    VIGIL_OPT="$opts" ${A%% "$OUT"*} "$T/jit_xem" --iat > "$T/iat-$iat.txt" && cat "$T/iat-$iat.txt" || no "đếm từ IAT $iat"
done
paste "$T/iat-0.txt" "$T/iat-1.txt" | awk 'NF != 6 || $1 != $4 || $3 - $6 != 3 {bad=1} END {exit (bad || NR != 2)}' &&
    ok "CALL IAT bớt 3 từ ARM" || no "số từ CALL IAT"
VG_NO_LSE=1 VG_NO_RCPC=1 VG_NO_AES=1 VG_NO_PMULL=1 VG_NO_SHA2=1 VG_NO_CRC32=1 VG_NO_ECV=1 \
    VG_NO_CTR_EL0=1 VG_JIT_DUAL=1 VG_TEST_16K=1 SECS=2 VIGIL_OPT="cpu.cache=0,cpu.l3=1" ${A%% "$OUT"*} "$T/jit_diff" > "$T/jit_base.txt" 2>&1 &&
    grep -q " 0 sai" "$T/jit_base.txt" && ok "JIT ARM cơ bản, ánh xạ kép" || no jit_base
${ARMCC:-aarch64-linux-gnu-gcc} -std=gnu11 -O2 -Wall -Wextra -o "$T/jit_split" tests/jit_split.c jit_*.c interp.c x87.c decode.c toi_uu.c x86_32*.c -lm -lpthread && timeout 120 ${A%% "$OUT"*} "$T/jit_split" > "$T/jit_split.txt" 2>&1 && ok "$(tail -1 "$T/jit_split.txt")" || no jit_split
VIGIL_OPT="cpu.boghi=1;cpu.gopsse=1;cpu.trabam=1;cpu.iat=1" ${A%% "$OUT"*} "$T/jit_diff" > "$T/jit_hot.txt" 2>&1 && ok "jit_diff tối ưu thanh ghi và IAT" || no "jit_diff tối ưu thanh ghi và IAT"
TACH=1 VIGIL_OPT=cpu.goc=1 ${A%% "$OUT"*} "$T/jit_diff" > "$T/jit_tach.txt" 2>&1 && ok "tách vùng mã, dịch thẳng lệnh hệ thống: $(tail -1 "$T/jit_tach.txt")" || no "jit_diff tách vùng mã"
VIGIL_OPT=cpu.nha=0,cpu.vecto=1 ${A%% "$OUT"*} "$T/jit_diff" > "$T/jit_rao.txt" 2>&1 && ok "ghi bằng rào: $(tail -1 "$T/jit_rao.txt")" || no "jit_diff ghi bằng rào"
VG_TSO_STRICT=1 ${A%% "$OUT"*} "$T/jit_diff" > "$T/jit_chat.txt" 2>&1 && ok "rào mọi chỗ: $(tail -1 "$T/jit_chat.txt")" || no "jit_diff rào mọi chỗ"
${ARMCC:-aarch64-linux-gnu-gcc} -std=gnu11 -O2 -o "$T/tso_thu" tests/tso_thu.c jit.c $(ls jit_*.c 2> /dev/null) interp.c x87.c decode.c toi_uu.c $(ls x86_32*.c 2> /dev/null) -lm -lpthread && ${A%% "$OUT"*} "$T/tso_thu" > "$T/tso_thu.txt" 2>&1 && ok "$(tail -1 "$T/tso_thu.txt")" || no tso_thu
for mode in 0 1; do
    VIGIL_OPT="cpu.cache=0;cpu.gop=1;cpu.boghi=$mode;cpu.gopsse=$mode" ${A%% "$OUT"*} "$T/tso_thu" hot > "$T/hot-$mode.txt" || no "mẫu x86 $mode"
done
awk 'FNR==1 && NR==1 {n=$1} END {exit !(NR==2 && $1>0 && $1<n)}' "$T/hot-0.txt" "$T/hot-1.txt" && ok "mẫu ARM ngắn hơn" || no "mẫu ARM"
for mode in 0 1; do
    VG_TSO_MODE=dmb VIGIL_OPT="cpu.danhdau=$mode,cpu.cache=0,cpu.vecto=1,cpu.rao=1" ${A%% "$OUT"*} "$T/tso_thu" mark > "$T/mark-$mode.txt" || no "đếm ARM cpu.danhdau=$mode"
done
before=$(awk '/ ARM,/{print $1}' "$T/mark-0.txt")
after=$(awk '/ ARM,/{print $1}' "$T/mark-1.txt")
[ "$after" -lt "$before" ] && ok "cpu.danhdau: $before -> $after lệnh ARM" || no "cpu.danhdau số lệnh ARM"

fi
# Hai khách dùng chung ổ C riêng của từng máy chạy, không làm bẩn bài khác.
if coi exe || coi w32; then
    if command -v i686-w64-mingw32-gcc >/dev/null; then
        if i686-w64-mingw32-gcc -std=gnu11 -O2 -Wall -Wextra -DPROBE32 tests/r18.c -o "$T/r18-32.exe"; then
            for k in x64 arm64; do
                [ "$k" = x64 ] && R=$X || R=$A
                err32="$(cd "$T" && pwd)/r18-32.$k.tsv"
                rm -f "$err32"
                VIGIL_LOI="$err32" VIGIL_OPT=so.loi=1 timeout 30 $R "$T/r18-32.exe" &&
                    awk -F '\t' 'tolower($1)=="kernel32.dll!vigilabsentr18" && $2==127 && $3==2 {n++} END {exit n!=1}' "$err32" &&
                    ok "R18 sổ WOW64 $k" || no "R18 sổ WOW64 $k"
            done
        else no "dựng R18 WOW64"; fi
        if i686-w64-mingw32-gcc -std=gnu11 -O2 -Wall -Wextra guest/wow_fs.c -ladvapi32 -o "$T/wow_fs32.exe" &&
           ${WCC:-x86_64-w64-mingw32-gcc} -std=gnu11 -O2 -Wall -Wextra guest/wow_fs.c -ladvapi32 -o "$T/wow_fs64.exe" &&
           printf '%s\n' '__declspec(dllexport) int probe(void) { return 32; }' |
           i686-w64-mingw32-gcc -shared -nostdlib -Wl,--entry,0 -x c - -o "$T/old32.dll"; then
            for k in x64 arm64; do
                [ "$k" = x64 ] && R=$X || R=$A
                root=$(mktemp -d "$VIGIL_ROOT-wow-$k.XXXXXX") || { no "WOW64 $k mktemp"; continue; }
                if VIGIL_ROOT="$root" timeout 60 $R "$T/wow_fs64.exe" seed &&
                   cp "$T/old32.dll" "$root/Windows/System32/vg-old.dll" &&
                   cp "$T/wow_fs32.exe" "$root/Windows/SysWOW64/vg-child.exe" &&
                   cp "$T/wow_fs64.exe" "$root/Windows/System32/vg-x64.exe" &&
                   VIGIL_ROOT="$root" timeout 60 $R "$T/wow_fs32.exe" &&
                   VIGIL_ROOT="$root" timeout 60 $R "$T/wow_fs64.exe"; then
                    ok "WOW64 tệp và registry $k"
                else
                    no "WOW64 tệp và registry $k ($root)"
                fi
            done
        else
            no "biên dịch khách WOW64"
        fi
    elif coi w32; then
        no "WOW64 thiếu i686-w64-mingw32-gcc"
    else
        echo "Bỏ qua WOW64 vì thiếu i686-w64-mingw32-gcc"
    fi
fi
if coi exe; then
if ${WCC:-x86_64-w64-mingw32-gcc} -std=gnu11 -O2 -Wall -Wextra guest/danhdau.c -o "$T/danhdau.exe" &&
    python3 tests/danhdau.py "$T/danhdau.exe" > "$T/marks.txt"; then
    timeout 120 $X "$T/mark-ok.exe" > "$T/mark-x64.txt" 2>&1 && ok "danhdau x64" || no "danhdau x64"
    while read -r name; do
        log="$T/mark-$name.txt"
        if VIGIL_OPT=cpu.danhdau=1,cpu.cache=0,cpu.rao=1,cpu.vecto=1 timeout 120 $A --toi-uu "$T/mark-$name.exe" > "$log" 2>&1 &&
            awk -v valid="$name" '$1=="cpu.danhdau" {seen=1; good=(valid=="ok" ? $3>0 : $3==0)} END {exit !(seen && good)}' "$log"; then
            ok "danhdau $name"
        else no "danhdau $name"; fi
    done < "$T/marks.txt"
else no "danhdau tạo bảng PE"; fi
gcc -std=gnu11 -O2 -Wall -Wextra tests/msi_read.c nt_msi_goi.c -o "$T/msi_read" &&
    timeout 2 "$T/msi_read" && ok msi_read || no msi_read
echo "== EXE tự kiểm"
if x86_64-w64-mingw32-gcc -std=gnu11 -O2 -Wall -Wextra -static tests/r18.c -o "$T/r18.exe" -ladvapi32; then
    for k in x64 arm64; do
        [ "$k" = x64 ] && R=$X || R=$A
        sandbox=$(mktemp -d "$VIGIL_ROOT-r18-$k.XXXXXX") || { no "R18 mktemp"; continue; }
        VIGIL_ROOT="$sandbox" timeout 30 $R "$T/r18.exe" seed &&
        VIGIL_ROOT="$sandbox" VIGIL_EP=reg-unplug,copy-unplug timeout 30 $R "$T/r18.exe" unplug &&
        VIGIL_ROOT="$sandbox" VIGIL_EP=reg-ro,copy-ro timeout 30 $R "$T/r18.exe" ro &&
        VIGIL_ROOT="$sandbox" timeout 30 $R "$T/r18.exe" verify &&
        [ -z "$(find "$sandbox" -name '.vigil-*' -print -quit)" ] &&
        ok "R18 giữ dữ liệu $k" || no "R18 giữ dữ liệu $k ($sandbox)"
    done
else no "dựng R18"; fi
# Đổi tên một hàm nhập để chương trình dừng khi gọi cửa thiếu.
python3 - "$G/thieu.exe" "$T/absent.exe" <<'PY' || no "tạo EXE thiếu hàm"
from pathlib import Path
import sys
image = Path(sys.argv[1]).read_bytes()
name = b"CoFreeUnusedLibraries\0"
assert name in image
Path(sys.argv[2]).write_bytes(image.replace(name, b"X" + name[1:]))
PY
for k in x64 arm64; do
    [ "$k" = x64 ] && R=$X || R=$A
    book="$(cd "$T" && pwd)/thieu.$k.tsv"
    rm -f "$book"
    VIGIL_THIEU="$book" VIGIL_OPT=so.thieu=0 timeout 30 $R "$G/thieu.exe" &&
        [ ! -e "$book" ] && ok "tắt sổ $k" || no "tắt sổ $k"
    VIGIL_THIEU="$book" VIGIL_OPT=so.thieu=1 timeout 30 $R "$G/thieu.exe" &&
        awk -F '\t' '
            NF != 5 || $3 != "thieu.exe" || $4 != "thieu.exe" {bad=1}
            $1 == "GetProcAddress" && $2 == "kernel32.dll!VigilAbsentA5" && $5+0 == 2 {a++}
            $1 == "CLSID" && $2 == "{A5000001-0002-0003-0405-060708090A0B}" && $5+0 == 1 {b++}
            $1 == "IID" && $2 == "{A5000002-0002-0003-0405-060708090A0B}" && $5+0 == 1 {c++}
            $1 == "constant" && $2 == "ole32.dll!CoFreeUnusedLibraries" && $5+0 == 1 {d++}
            $1 == "IOCTL" && $2 == "0x12345678" && $5+0 == 1 {e++}
            END {exit (bad || NR != 5 || !(a && b && c && d && e))}' "$book" &&
        ok "sổ đúng 5 dòng $k" || no "sổ đúng 5 dòng $k"
    errors="$book.errors"
    rm -f "$errors"
    VIGIL_LOI="$errors" VIGIL_OPT=so.loi=0 timeout 30 $R "$G/thieu.exe" &&
        [ ! -e "$errors" ] &&
        VIGIL_LOI="$errors" VIGIL_OPT=so.loi=1 timeout 30 $R "$G/thieu.exe" &&
        awk -F '\t' '
            NF != 3 || seen[$1,$2]++ {bad=1}
            $1 == "kernel32.dll!VigilAbsentA5" && $2 == 127 && $3 == 2 {a++}
            $1 == "kernel32.dll!GetProcAddress" && $2 == 127 && $3 == 2 {b++}
            $1 == "kernel32.dll!DeviceIoControl" && $2 == 1 && $3 == 1 {c++}
            $1 == "ole32.dll!CoCreateInstance" && $2 == 2147746132 {d++}
            END {exit (bad || !(a && b && c && d))}' "$errors" &&
        ok "R18 sổ lỗi $k" || no "R18 sổ lỗi $k"
    crash="$book.crash"
    rm -f "$crash"
    rm -f "$crash.errors"
    VIGIL_LOI="$crash.errors" VIGIL_THIEU="$crash" VIGIL_OPT='so.thieu=1;so.loi=1' timeout 30 $R "$T/absent.exe" 2>"$T/absent.$k.err"
    status=$?
    [ "$status" -ne 0 ] && [ "$status" -ne 124 ] &&
        awk -F '\t' 'tolower($1) == "ole32.dll!xofreeunusedlibraries" && $2 == 127 && $3 == 1 {n++} END {exit n != 1}' "$crash.errors" &&
        awk -F '\t' '$1 == "import" && tolower($2) == "ole32.dll!xofreeunusedlibraries" && $3 == "absent.exe" {a++}
                     $1 == "IID" {b++} END {exit !(a == 1 && b == 1)}' "$crash" &&
        ok "giữ sổ khi gọi hàm nhập thiếu $k" || no "giữ sổ khi gọi hàm nhập thiếu $k"
done
for k in x64 arm64; do # thư mục đi qua được mà không liệt kê được, như /storage với app Android; root thì đọc được hết nên phải hạ quyền
    [ $k = x64 ] && R=$X || R=$A; K=/tmp/kin.$$; rm -rf "$K"; mkdir -p "$K/FE4E-B880/Thu Muc" "$K/r"; cp "$G/kin.exe" "$K/FE4E-B880/Thu Muc/Kin.exe"; chmod -R a+rX "$K"; chmod 711 "$K"; chmod 777 "$K/r"
    P=; [ "$(id -u)" = 0 ] && P="setpriv --reuid 65534 --regid 65534 --clear-groups"
    HOME="$K/r" VIGIL_ROOT="$K/r" $P $R "$K/FE4E-B880/Thu Muc/Kin.exe" > "$T/kin.$k.txt" 2>&1 && ok "kin $k: chữ thường dưới thư mục không liệt kê được" || no "kin $k"; rm -rf "$K"
done
python3 tests/kho_thu.py && ok kho_thu || no kho_thu
python3 guest/il.py "$T/il.exe" || no "tạo ảnh IL"
for k in x64 arm64; do
    [ "$k" = x64 ] && R=$X || R=$A
    timeout 30 $R "$T/il.exe" > "$T/il.$k.log" 2>&1
    [ "$?" = 1 ] && grep -q '^vigil: .*\.NET Framework' "$T/il.$k.log" &&
        ok "điểm vào CLR $k" || no "điểm vào CLR $k"
done
self nen64
smc_test tusua
self maywin
TZ=UTC-7 self maywin81 81
self maywin10 10
for k in x64 arm64; do
    [ "$k" = x64 ] && R=$X || R=$A
    timeout 30 $R "$G/that.exe" r18 > "$T/r18.$k.raw" &&
        tr -d '\r' < "$T/r18.$k.raw" > "$T/r18.$k.txt" &&
        awk '/^r18\./ {n++} /^r18.query.denied = 5 / {a++} /^r18.enum.denied = 5 / {b++}
             /^r18.query.missing = 2 / {c++} /^r18.file.missing = 0 \| 2$/ {d++}
             /^r18.read.invalid = 0 \| 6$/ {e++} END {exit !(n==8 && a && b && c && d && e)}' "$T/r18.$k.txt" &&
        ok "R18 chỉ đọc $k" || no "R18 chỉ đọc $k"
    VIGIL_DLL='msvcp140=tat;d3d9=tat' timeout 120 $R "$G/maywin.exe" off &&
        ok "maywin off $k" || no "maywin off $k"
done
if command -v python3 > /dev/null; then # so từng dòng với bản ghi trên Windows thật; TRAN chỉ được hạ, không được nâng
    TRAN=0
    for k in x64 arm64; do
        [ $k = x64 ] && R=$X || R=$A
        for p in handles sync threads memory files modules registry text window gdi net native; do timeout 120 $R "$G/that.exe" $p 2>> "$T/that.$k.err" || echo "[$p thoát với mã $?]"; done | tr -d '\r' > "$T/that.$k.txt"
        PYTHONUTF8=1 python3 ../tools/so_that.py so tests/that/windows.txt "$T/that.$k.txt" tests/that/biet.txt $TRAN > "$T/that.$k.lech" && ok "that $k: $(tail -1 "$T/that.$k.lech")" || no "that $k: $(tail -1 "$T/that.$k.lech")"
    done
fi
# Lượt lạnh và ấm dùng chung thư mục riêng. Dùng lại mã sau khi sửa EXE phải trượt băm.
jit_round() {
    root=$(mktemp -d "$T/pages.XXXXXX") || return 1
    opts="cpu.cache=1;cpu.tratrang=1;cpu.bamtrang=1;cpu.phuchoi=1;cpu.dodich=1;cpu.tach=$1;cpu.danhdau=0"
    for pass in cold warm; do
        VIGIL_ROOT="$(cd "$root" && pwd)/c" VIGIL_DEM=1 VIGIL_STATS=1 VIGIL_OPT="$opts" \
            timeout 180 $A "$G/threads.exe" jit_pages > "$root/$pass.out" 2> "$root/$pass.err" || return 1
    done
    grep -q 'jit_pages' "$root/warm.out" &&
    grep -Eq 'JIT_MAIN .*build=0*([.][0-9]*)?[1-9]' "$root/cold.err" &&
    grep -Eq 'vm_page=[1-9]' "$root/warm.err" &&
    grep -Eq 'denied=[1-9]' "$root/warm.err" &&
    grep -Eq 'source_changed=[1-9]' "$root/warm.err" &&
    grep -Eq 'hash_before=[1-9]' "$root/warm.err" &&
    grep -Eq 'hash_after=[1-9]' "$root/warm.err" &&
    grep -Eq 'cluster=[1-9]' "$root/warm.err" || return 1
    if [ "$(getconf PAGESIZE)" = 4096 ]; then grep -Eq 'page_reuse=[1-9]' "$root/warm.err" || return 1; fi
    VIGIL_ROOT="$(cd "$root" && pwd)/c" VIGIL_OPT="cpu.cache=1;cpu.tratrang=1;cpu.tach=$1" VIGIL_DEM=1 VIGIL_STATS=1 \
        timeout 180 $A "$G/threads.exe" jit_pages > "$root/plain.out" 2> "$root/plain.err" &&
        grep -Eq 'page_reuse=0 cluster=0' "$root/plain.err" &&
        ! grep -q 'JIT_MAIN' "$root/plain.err" || return 1
    VIGIL_ROOT="$(cd "$root" && pwd)/c" VIGIL_OPT="$opts" VIGIL_DEM=0 VIGIL_STATS=1 \
        timeout 180 $A "$G/threads.exe" jit_pages > "$root/off.out" 2> "$root/off.err" && ! grep -q 'JIT_MAIN' "$root/off.err"
}
for split_mode in 0 1; do
    jit_round "$split_mode" && ok "quyền, băm, cụm và thời gian JIT tach=$split_mode" || no "JIT trang tach=$split_mode"
done
for part in locks pool2 cs_order; do
    VIGIL_DEM=1 VIGIL_STATS=1 VIGIL_OPT="nhip.botgoi=1" timeout 180 $A "$G/threads.exe" "$part" > "$T/wake.$part.out" 2> "$T/wake.$part.err" &&
        { [ "$part" != cs_order ] || grep -Eq 'wake_skip=[1-9]' "$T/wake.$part.err"; } &&
        ok "bớt đánh thức $part" || no "bớt đánh thức $part"
done
VIGIL_STATS=1 VIGIL_DEM=1 VIGIL_OPT="cpu.trabam=1;cpu.dichphu=1" timeout 120 $A "$G/threads.exe" cs_order > "$T/dichphu.out" 2> "$T/dichphu.err" &&
    grep -Eq 'worker=[1-9]' "$T/dichphu.err" && ok "dịch phụ" || no "dịch phụ"
for part in event_latency pool2; do
    VIGIL_OPT="nhip.vai=1;nhip.cuoi=1;nhip.ngu=1;nhip.ngungan=1" timeout 180 $A "$G/threads.exe" "$part" > "$T/nhom.$part.out" 2> "$T/nhom.$part.err" &&
        ok "nhóm việc $part" || no "nhóm việc $part"
done
for part in locks cs_heavy kill; do
    VIGIL_OPT="nhip.canbang=1;nhip.thuvien=1;nhip.nhom=1;cpu.khoa=1" timeout 100 $A "$G/threads.exe" "$part" > "$T/nhom.$part.out" 2>&1 &&
        grep -Fq "[$part]" "$T/nhom.$part.out" && ok "đồng xử lý $part" || no "đồng xử lý $part"
done
python3 tests/khoa_mo_hinh.py && ok "mô hình nguội khóa" || no "mô hình nguội khóa"
for unlock in 0 1; do
    for inline in 0 1; do
        opts="cpu.ve=1;cpu.khoa=1;cpu.nhakhoa=$unlock;cpu.khoathang=$inline"
        for part in locks cs_order cs_heavy kill; do
            log="$T/lock.$unlock.$inline.$part"
            VIGIL_DEM=0 VIGIL_OPT="$opts" timeout 59 $A "$G/threads.exe" "$part" > "$log.out" 2> "$log.err" &&
                grep -Fq "[$part]" "$log.out" && ! grep -q "^CS site " "$log.err" &&
                ok "$part $opts" || no "$part $opts"
        done
    done
done
for part in cs_heavy locks pool2 kill; do # bỏ lượt gọi dậy thừa: không được bỏ nhầm lượt nào có người chờ
    for light in 0 1; do
        VIGIL_OPT="nhip.botgoi=1;cpu.nhakhoa=$light;cpu.khoathang=$light" timeout 100 $A "$G/threads.exe" "$part" > "$T/botgoi.$light.$part.out" 2> "$T/botgoi.$light.$part.err" &&
            ok "bỏ gọi thừa $part nhakhoa=$light" || no "bỏ gọi thừa $part nhakhoa=$light"
    done
done
for part in cs_heavy cs_order; do
    VIGIL_OPT="cpu.nhakhoa=1;cpu.khoathang=0" timeout 59 $X --interp "$G/threads.exe" "$part" > "$T/c-lock.$part.out" 2> "$T/c-lock.$part.err" &&
        ok "khóa C $part" || no "khóa C $part"
done
VIGIL_STATS=1 VIGIL_DEM=1 VIGIL_OPT="cpu.cache=0;cpu.ve=1;cpu.nhakhoa=1;cpu.khoathang=1" timeout 59 $A "$G/threads.exe" cs_heavy > "$T/sites.out" 2> "$T/sites.err" &&
    { grep -q 'membarrier PRIVATE_EXPEDITED' "$T/sites.err" ||
      awk -F'[= ]' '/^locks heated=/ && $3 >= 4 && $5 >= 4 {good=1} END {exit !good}' "$T/sites.err"; } &&
    grep -Eq '^cpu[.]khoathang[[:space:]]+[^[:space:]]+[[:space:]]+[1-9]' "$T/sites.err" &&
    grep -q '^CS site .*samples=' "$T/sites.err" && grep -q '^CS thread .*samples=' "$T/sites.err" &&
    ok "mẫu Enter qua IAT" || no "mẫu Enter qua IAT"
for light in 0 1; do
    for part in cs_order locks; do
        VIGIL_OPT="cpu.khoa=1;cpu.khoanhe=$light" timeout 180 $A "$G/threads.exe" "$part" > "$T/cs.$light.$part.plain" 2>&1 &&
            ok "CS không đếm $part khoanhe=$light" || no "CS không đếm $part khoanhe=$light"
        VIGIL_STATS=1 VIGIL_DEM=1 VIGIL_OPT="cpu.khoa=1;cpu.khoanhe=$light" timeout 180 $A "$G/threads.exe" "$part" > "$T/cs.$light.$part.out" 2> "$T/cs.$light.$part.err" &&
            awk -F'[ =]' -v part="$part" '/CS Enter calls=/ && $4>=10002 && (part!="locks" || $8>0) {found=1} END {exit !found}' "$T/cs.$light.$part.err" &&
            ok "CS $part khoanhe=$light" || no "CS $part khoanhe=$light"
    done
done
timeout 40 python3 tests/dichvu_host.py "$X" "$G/dichvu_scm.exe" &&
    ok "SCM luồng, khóa OFD, nhật ký" || no "SCM luồng, khóa OFD, nhật ký"
for n in r18_runtime files sys threads seh gui proc sec dichvu dichvu_scm net chu gdip ram nhan2 thietbi cuaso2 mang2 xml avi ring misc6 misc7 nls tls0; do self $n; done
VIGIL_OPT="he.driver=1" self driver; VIGIL_OPT="he.driver=1" self kmdf; self driver tat # driver .sys chạy trong tiến trình riêng; tắt công tắc thì trả lỗi như trước
(case "$A" in qemu*) A=$X ;; esac; VIGIL_OPT="ban.chung=1" self ban; exit $fail) || fail=1 # hai tiến trình đọc nhớ của nhau: qemu không làm được, bản ARM64 thử trên điện thoại (android/chay-song-song.sh)
# mã đã dịch được lưu lại: lượt sau hầu như không phải dịch gì. Lỗi từng gặp: một hàm trả kết quả bằng cờ làm cả bộ lưu bị bỏ mỗi lần chạy
mapdir=$(mktemp -d "$T/perf.XXXXXX")
[ -n "$mapdir" ] && TMPDIR="$(cd "$mapdir" && pwd)" VIGIL_PERFMAP=1 timeout 90 $A "$G/cpu.exe" 1 > "$T/perf.txt" 2>&1 &&
    grep -Eq '^[0-9a-f]+ [0-9a-f]+ ([^[:space:]]+\+0x|guest_)[0-9a-f]+(_hot)?$' "$mapdir"/perf-*.map && ok "R4 perf map" || no "R4 perf map"
mkdir -p "$T/luu"; rm -rf "$T/luu"/*; for k in 1 2; do VIGIL_ROOT="$(cd "$T/luu" && pwd)/c" timeout 60 $A --stats "$G/cpu.exe" 1 2>&1 > /dev/null | grep -a 'lệnh x86 đã dịch' | sed 's/.*giây, \([0-9]*\) khối.*/\1/' > "$T/luu.$k"; done
k1=$(cat "$T/luu.1") k2=$(cat "$T/luu.2"); [ "${k1:-0}" -gt 100 ] && [ "${k2:-$k1}" -lt $((k1 / 4)) ] && ok "mã lưu lại: lượt đầu dịch $k1 khối, lượt sau $k2" || no "mã lưu lại: lượt đầu dịch $k1 khối, lượt sau $k2"
self msi
self com
self com typelib
self dialog sheet
for k in x64 arm64; do
    [ "$k" = x64 ] && R=$X || R=$A
    VIGIL_OPT=he.dichvu=0 timeout 60 $R "$G/dichvu.exe" auto-install &&
        VIGIL_OPT=he.dichvu=0 timeout 60 $R "$G/dichvu.exe" auto-off &&
        {
            log="$T/auto.$k.txt"
            begin=$(date +%s%3N)
            VIGIL_OPT=he.dichvu=1 timeout 60 $R "$G/dichvu.exe" auto-check > "$log" &
            worker=$!
            while ! grep -q auto-ready "$log" && [ $(($(date +%s%3N)-begin)) -lt 1000 ]; do sleep 0.01; done
            elapsed=$(($(date +%s%3N)-begin))
            wait "$worker" && grep -q auto-ready "$log" && [ "$elapsed" -le 1000 ]
        } && ok "AUTO_START $k ($elapsed ms)" || no "AUTO_START $k"
done
[ -s tests/mau/p.mp4 ] && self mf tests/mau/p.mp4 || self mf
[ -s "$G/msvc.exe" ] && self msvc
[ -s "$G/msvcp.exe" ] && self msvcp
if x86_64-w64-mingw32-gcc -std=gnu11 -O2 -Wall -Wextra tests/ram_page.c -o "$T/ram_page.exe"; then
    # process_vm_readv của chính tiến trình cần chạy bản địa, qemu-user không mô phỏng đủ.
    for page in 128 2 -1; do
        size=$page; [ "$page" = -1 ] && size=0
        VIGIL_RAM_MB=64 VIGIL_PAGE_MB=$page VIGIL_PAGE_CACHE_MB=8 VIGIL_OPT=mem.odia=1,mem.tra=1 \
            timeout 180 "$X" "$T/ram_page.exe" "$size" && ok "RAM ảo $page" || no "RAM ảo $page"
    done
else no "dịch ram_page"; fi
VIGIL_EP=stat,link self ram # ép vào nhánh của Android
VIGIL_ODIA_THU=1 VIGIL_OPT="$VIGIL_OPT;mem.odia=1" self ram g 8 # vùng nhớ bị chuyển xuống ổ liên tục trong lúc chương trình vẫn dùng
for k in x64 arm64; do # hộp thoại: tự kiểm, hộp MessageBox thật, và bấm chuột theo kịch bản
    [ $k = x64 ] && R=$X || R=$A
    timeout 100 $R "$G/dialog.exe" > "$T/dialog.$k.txt" 2>&1 && VIGIL_MSGBOX=show timeout 60 $R "$G/dialog.exe" hop >> "$T/dialog.$k.txt" 2>&1 &&
    timeout 60 $R "$G/dialog.exe" viet > "$T/dialog.kich" 2> /dev/null && VIGIL_INPUT="$T/dialog.kich" timeout 60 $R "$G/dialog.exe" tay >> "$T/dialog.$k.txt" 2>&1 &&
        ok "dialog $k: $(tail -1 "$T/dialog.$k.txt" | tr -d '\r')" || { no "dialog $k"; grep -a SAI "$T/dialog.$k.txt"; }
    VIGIL_WAV="$T/snd.$k.wav" timeout 100 $R "$G/snd.exe" > "$T/snd.$k.txt" 2> "$T/snd.$k.err" && python3 -I tests/wavcheck.py "$T/snd.$k.wav" "$T/snd.$k.txt" > "$T/snd.$k.wavcheck" 2>&1 &&
        ok "snd $k: $(tail -1 "$T/snd.$k.txt" | tr -d '\r')" || { no "snd $k"; grep -a SAI "$T/snd.$k.txt" "$T/snd.$k.wavcheck"; }
    timeout 60 $R "$G/phu.exe" --kich-ban > "$T/phu.kich" 2> /dev/null && VIGIL_PHU=1 VIGIL_INPUT="$T/phu.kich" timeout 60 $R "$G/phu.exe" > "$T/phu.$k.txt" 2>&1 && ok "phu $k: chạm đúng chỗ trong cửa sổ được kéo kín màn hình" || { no "phu $k"; grep -a SAI "$T/phu.$k.txt" | head -5; }
    timeout 60 $R "$G/pad.exe" --kich-ban > "$T/pad.kich" 2> /dev/null && VIGIL_INPUT="$T/pad.kich" timeout 100 $R "$G/pad.exe" > "$T/pad.$k.txt" 2>&1 && ok "pad $k: $(tail -1 "$T/pad.$k.txt" | tr -d '\r')" || { no "pad $k"; grep -a SAI "$T/pad.$k.txt" | head -5; }
done
fi
if coi w32 && [ -s "$G/w32_crt.exe" ]; then
    smc_test tusua_32
    echo "== EXE 32 bit"
    gcc -O2 -o "$T/w32_crt.native" guest/w32_crt.c -lm 2> /dev/null; "$T/w32_crt.native" > "$T/w32_crt.want" 2> /dev/null
    for k in x64 arm64; do
        [ $k = x64 ] && R=$X || R=$A
        timeout 60 $R "$G/w32_crt.exe" 2> "$T/w32_crt.$k.err" | tr -d '\r' > "$T/w32_crt.$k.txt"; cmp -s "$T/w32_crt.want" "$T/w32_crt.$k.txt" && ok "w32_crt $k: giống hệt bản Linux" || no "w32_crt $k"
        for n in loader_32 ordinal_32 sys_32 sec_32 dichvu_32 dichvu_scm_32 net_32 w32_eh w32_cpp w32_thr w32_gui w32_use dialog_32 msi_32 files_32 threads_32 gdip_32 chu_32 mf_32; do timeout 120 $R "$G/$n.exe" > "$T/$n.$k.txt" 2> "$T/$n.$k.err" && ok "$n $k: $(tail -1 "$T/$n.$k.txt" | tr -d '\r')" || no "$n $k"; done
        VIGIL_OPT="he.driver=1" timeout 120 $R "$G/driver_32.exe" > "$T/driver_32.$k.txt" 2> "$T/driver_32.$k.err" && ok "driver_32 $k: $(tail -1 "$T/driver_32.$k.txt" | tr -d '\r')" || no "driver_32 $k"
    done
fi
if coi linux; then
echo "== EXE so với bản Linux"
gcc -O2 -msse2 -o "$T/cpu.native" guest/cpu.c -lm && same cpu
gcc -O2 -o "$T/toan.native" guest/toan.c -lm && same toan
gcc -O2 -o "$T/crt.native" guest/crt.c -lm && {
    "$T/crt.native" > "$T/crt.want" 2> /dev/null
    for k in x64 arm64; do [ $k = x64 ] && R=$X || R=$A; timeout 60 $R "$G/crt.exe" 2> /dev/null > "$T/crt.$k.txt"; cmp -s "$T/crt.want" "$T/crt.$k.txt" && ok "crt $k: giống hệt bản Linux" || no "crt $k"; done; }
if command -v x86_64-w64-mingw32-g++-posix > /dev/null; then
    x86_64-w64-mingw32-g++-posix -std=c++20 -O2 -s -o "$G/cpp.exe" guest/cpp.cpp && g++ -std=c++20 -O2 -o "$T/cpp.native" guest/cpp.cpp -lpthread
    for d in libstdc++-6.dll libgcc_s_seh-1.dll libwinpthread-1.dll; do cp "$(x86_64-w64-mingw32-g++-posix -print-file-name=$d)" "$G/"; done
    same cpp
fi
if command -v go > /dev/null; then
    (cd guest/go && GOOS=windows GOARCH=amd64 CGO_ENABLED=0 go build -ldflags="-s -w" -o "$(cd "$OLDPWD" && realpath -m "$G")/go.exe" . && go build -o "$(cd "$OLDPWD" && realpath -m "$T")/go.native" .) && same go
fi
echo "== hình"
VIGIL_SHOT="$T/khoi_%d.png:2,30" timeout 100 $A "$G/khoi.exe" 40 > "$T/khoi.txt" 2>&1 && [ -s "$T/khoi_30.png" ] && ok "khoi arm64: $(grep -a khung "$T/khoi.txt" | head -1 | tr -d '\r')" || no "khoi arm64"
fi
ICD=${VK_DRIVER_FILES:-/usr/share/vulkan/icd.d/lvp_icd.json}
if coi 3d; then
    bc_icd=$ICD
    if [ -z "${VK_DRIVER_FILES:-}" ] && [ ! -f "$bc_icd" ]; then
        bc_icd="/usr/share/vulkan/icd.d/lvp_icd.$(uname -m).json"
    fi
    if ! gcc -std=gnu11 -O2 -Wall -Wextra -g -I. -I../core -o "$T/bc_thu" tests/bc_thu.c d3d_gfx.c d3d_vk.c toi_uu.c bo_nho.c -lm -lpthread -ldl -no-pie > "$T/bc_thu.dung" 2>&1; then
        cat "$T/bc_thu.dung"
        no "dựng bc_thu"
    elif ! command -v glslangValidator >/dev/null 2>&1; then
        echo "Bỏ qua bc_thu vì thiếu glslangValidator"
    elif [ ! -f "$bc_icd" ] && [ -z "${VK_DRIVER_FILES:-}" ]; then
        echo "Bỏ qua bc_thu vì thiếu ICD Vulkan $bc_icd"
    else
        VK_DRIVER_FILES="$bc_icd" VIGIL_OPT=gpu.astc=0 timeout -k 10 900 "$T/bc_thu" > "$T/bc_thu.txt" 2>&1
        status=$?
        cat "$T/bc_thu.txt"
        case $status in
            0) ok bc_thu ;;
            77) echo "Bỏ qua bc_thu vì thiếu Vulkan 1.3" ;;
            124) no "bc_thu quá 900 giây" ;;
            *) no "bc_thu (mã $status)" ;;
        esac
    fi
fi
if { coi 3d || coi arm3d; } && [ -s "$G/d11.exe" ] && [ -f "$ICD" ]; then # lớp Direct3D của engine trên Vulkan của máy (lavapipe). Có "nhanh" thì bỏ bản ARM64, vì qemu rất chậm
    echo "== Direct3D và Vulkan"
    export VK_DRIVER_FILES=$ICD
    if [ "$(uname -m)" = aarch64 ]; then V=$X; else V="qemu-aarch64 -cpu max $OUT/vigil-run-arm64"; fi # không -L: driver ARM64 nằm ở thư mục của máy
    ve() { n=$1; shift; timeout 900 "$@" > "$T/$n.txt" 2> "$T/$n.err" && ok "$n: $(tail -1 "$T/$n.txt" | tr -d '\r')" || { no "$n"; grep -aE 'SAI|^edge |^HUD x=' "$T/$n.txt" | head -8; tail -3 "$T/$n.err"; }; }
    if coi 3d; then
    gcc -std=gnu11 -O2 -Wall -Wextra tests/fluidmotion_case.c chen_khung.c chen_khung_canh.c -lm -o "$T/fluid_case" && "$T/fluid_case" && ok fluid_case || no fluid_case
    if command -v glslangValidator >/dev/null 2>&1; then
        (
            set -e
            mkdir -p "$T/fluid_vk"
            for shader in van_toc flow giua anh_cuoi; do
                glslangValidator -V "shader/$shader.comp" -o "$T/fluid_vk/$shader.comp.spv" || exit 1
            done
            gcc -std=gnu11 -O2 -Wall -Wextra -DFLUID_VK tests/fluidmotion_case.c chen_khung.c chen_khung_canh.c -lvulkan -lm -o "$T/fluid_vk/check" || exit 1
            cd "$T/fluid_vk" && timeout 60 ./check
        ) && ok fluid_vk || no fluid_vk
    fi
    gcc -std=gnu11 -O2 -Wall -Wextra -DTEST_SCENE canh.c tests/optics_case.c -o "$T/scene_case" && "$T/scene_case" && ok scene_case || no scene_case
    gcc -std=gnu11 -O2 -Wall -Wextra -ffunction-sections -fdata-sections tests/d12_tile.c canh.c -Wl,--gc-sections -lpthread -o "$T/d12_tile" && timeout 30 "$T/d12_tile" && ok "d12_tile, FIFO đầy và ảnh nguội" || no d12_tile
    gcc -std=gnu11 -O2 -Wall -Wextra -ffunction-sections -fdata-sections tests/d11_scene.c canh.c -Wl,--gc-sections -o "$T/d11_scene" && "$T/d11_scene" && ok d11_scene || no d11_scene
    gcc -std=gnu11 -O2 -Wall -Wextra tests/nap.c -o "$T/nap" && "$T/nap" && ok nap || no nap
    for flag in 0 1; do
        VIGIL_VK_NOBC=1 VIGIL_D3D12_LAN=1 VIGIL_STATS=1 VIGIL_OPT="gpu.astc=3;gpu.napdeu=$flag" ve "d12.nap.$flag" "$X" "$G/d12.exe" nap
        grep -a '^GPU ' "$T/d12.nap.$flag.txt" > "$T/nap.$flag.rgba"
    done
    awk '/^nap\/s / {
        for (i=2; i<=NF; i++) {
            split($i,a,"=")
            if (a[1]=="copy_ds") total+=a[2]
            if (a[1]=="copy_dinh" && a[2]+0>peak) peak=a[2]+0
        }
    } END {exit !(total==17 && peak==17)}' "$T/d12.nap.1.err" && ok "nap COPY 17 không Present" || no "nap COPY 17 không Present"
    [ "$(wc -l < "$T/nap.0.rgba")" -eq 64 ] && cmp "$T/nap.0.rgba" "$T/nap.1.rgba" && ok "nap RGBA" || no "nap RGBA"
    gcc -std=gnu11 -O2 -Wall -Wextra tests/d3d_area.c -o "$T/d3d_area" && "$T/d3d_area" && ok d3d_area || no d3d_area
    gcc -std=gnu11 -O2 -Wall -Wextra tests/d3d_vrs.c -o "$T/d3d_vrs" && "$T/d3d_vrs" && ok d3d_vrs || no d3d_vrs
    VIGIL_TEST_MB=1 VIGIL_OPT="mem.conlai=1" ve dxgi.budget "$X" "$G/dxgi.exe" budget
    # In hex không mất bit, bỏ phần đệm hàng. Giữ nguyên mọi công tắc khác giữa các lần chạy.
    for api in d11 d12; do
        modes="tat vung xoa chung ram"
        rows=100
        if [ "$api" = d12 ]; then modes="$modes noi"; rows=332; fi
        for mode in $modes; do
            switches="gpu.vung=0;gpu.noi=0;gpu.xoa=0"
            case $mode in
                tat) ;;
                ram) switches="$switches;mem.rong=1;mem.doigpu=1;mem.bolenh=1" ;;
                chung) switches="gpu.vung=1;gpu.noi=1;gpu.xoa=1" ;;
                *) switches="$switches;gpu.$mode=1" ;;
            esac
            tag=$api.gpu.$mode
            cap=0
            if [ "$mode" = ram ]; then cap=1; fi
            VIGIL_TEST_MB=$cap VIGIL_AREA_GRID=8 VIGIL_VK_DEBUG=1 VIGIL_STATS=1 VIGIL_OPT="$switches" ve "$tag" "$X" "$G/$api.exe" gpu.bytes
            if [ "$mode" = ram ]; then
                awk '$1=="mem.rong" && $3+0>0 {ok=1} END {exit !ok}' "$T/$tag.err" || no "$tag chưa vào nhánh RAM thấp"
            fi
            grep -a '^GPU ' "$T/$tag.txt" > "$T/$tag.hex"
            [ "$(wc -l < "$T/$tag.hex")" -eq "$rows" ] || no "$tag thiếu dữ liệu"
            if [ "$mode" != tat ]; then
                cmp "$T/$api.gpu.tat.hex" "$T/$tag.hex" && ok "$tag giống từng byte" || no "$tag khác byte"
            fi
            # Validation 1.3.275 (cc_queue.cpp:289) bật rồi xoá ngay cờ tạm dừng khi gặp danh sách vừa nối tiếp vừa tạm dừng,
            # nên báo nhầm đúng danh sách cuối của chuỗi ba. Chỉ bỏ qua đúng dòng đó.
            if grep -aE 'Validation Error|VUID-' "$T/$tag.err" "$T/$tag.txt" | grep -avE '06192.*pCommandBufferInfos\[3\]'; then no "$tag validation"; fi
            if [ "$api" = d12 ] && { [ "$mode" = noi ] || [ "$mode" = chung ]; }; then
                awk '$1=="gpu.noi" && $3==2 {ok=1} END {exit !ok}' "$T/$tag.err" || no "$tag cần đúng hai lần nối"
            fi
            if [ "$mode" = vung ]; then
                if grep -aq 'gpu.vung: .*vkGetRenderingAreaGranularityKHR' "$T/$tag.err"; then
                    echo "Bỏ kiểm bộ đếm $tag vì driver thiếu maintenance5"
                else
                    awk '$1=="gpu.vung" && $3+0>0 {ok=1} END {exit !ok}' "$T/$tag.err" || no "$tag chưa thu vùng"
                fi
            fi
            if [ "$mode" = xoa ]; then
                awk '$1=="gpu.xoa" && $3+0>0 {ok=1} END {exit !ok}' "$T/$tag.err" || no "$tag chưa xoá nhanh"
            fi
        done
    done
    VIGIL_VK_NOBC=1 VIGIL_STATS=1 VIGIL_OPT='gpu.bctep=1;gpu.astc=0;mem.bclo=0' ve d12.bcfile "$X" "$G/d12.exe" bc.file
    grep -q 'RAM BC bytes file=0 written=129024 .*failures_n=0 peak=129024 ' "$T/d12.bcfile.err" &&
        grep -q 'RAM D12 image=' "$T/d12.bcfile.err" && grep -q 'RAM D12 buffer=' "$T/d12.bcfile.err" &&
        ok "D12 BC ra tệp đúng một lần và sổ chi tiết" || no "D12 BC ra tệp"
    VIGIL_VK_NOBC=1 VIGIL_OPT='gpu.bctep=0;gpu.astc=0' ve d12.bcbase "$X" "$G/d12.exe" bc.file
    VIGIL_VK_NOBC=1 VIGIL_STATS=1 VIGIL_OPT='mem.capdan=1' ve d12.pages "$X" "$G/d12.exe"
    VIGIL_VK_NOBC=1 VIGIL_STATS=1 VIGIL_OPT='mem.khuc=1;mem.anhnguoi=1' ve d12.chunks "$X" "$G/d12.exe"
    VIGIL_VK_NOBC=1 VIGIL_STATS=1 VIGIL_OPT=mem.dong=1 ve d12.dynamic "$X" "$G/d12.exe"
    VIGIL_STATS=1 VIGIL_OPT=mem.dong=1 ve d11.dynamic $X "$G/d11.exe"
    VIGIL_D12_CPU_STATS=1 ve d12.stats $X "$G/d12.exe"
    VIGIL_OPT='gpu.luong=1' ve d12.dispatch "$X" "$G/d12.exe" dispatch
    VIGIL_OPT='gpu.som=1' ve d12.early "$X" "$G/d12.exe" dispatch
    VIGIL_GPU_BATCH=4 VIGIL_OPT='gpu.luong=1;gpu.som=1;nhip.botgoi=1' ve d12.worker "$X" "$G/d12.exe"
    VIGIL_DEM=1 VIGIL_GPU_BATCH=4 VIGIL_OPT='gpu.luong=1;gpu.som=1;nhip.botgoi=1' ve d12.dem "$X" "$G/d3d12cube.exe" 120
    [ "$(grep -ac 'D12 frames=120 .*gpu_busy_ms=.*gpu_idle_ms=.*first_ms=.*limit=4 .*waits\[' "$T/d12.dem.err")" = 1 ] &&
        ok "D12 một báo cáo sau 120 khung" || no d12.dem.report
    VIGIL_REQUIRE_STATS=1 VIGIL_D11_SO_COMPUTE=1 ve d11.compute $X "$G/d11.exe"
    VIGIL_OPT="gpu.indirect=1;gpu.hoi=1" ve d12.indirect $X "$G/d12.exe"
    VIGIL_STATS=1 VIGIL_OPT='gpu.tile=1;gpu.nap=0;gpu.gop=0' ve d12.tile $X "$G/d12.exe"
gcc -std=gnu11 -O2 -DVET_TEST -I. -I../core -o "$T/vk_thu" tests/vk_thu.c d3d_vk.c d3d_bc.c d3d_clip.c bo_nho.c dieu_phoi.c toi_uu.c decode.c ../core/nhip.c -lpthread -ldl -lm > "$T/vk_thu.dung" 2>&1 &&
    "$T/vk_thu" > "$T/vk_thu.txt" 2>&1 && ok "vk_thu: $(tail -1 "$T/vk_thu.txt")" || { no vk_thu; grep -aE "HỎNG|error" "$T/vk_thu.txt" "$T/vk_thu.dung" | head -5; }
VIGIL_OPT=gpu.vet=1 VIGIL_VET_TEST=1 timeout 100 "$T/vk_thu" > "$T/vet.txt" 2>&1 &&
    [ "$(grep -c 'gpu.vet VK_ERROR_DEVICE_LOST' "$T/vet.txt")" = 1 ] &&
    grep -q 'test pass=2 draw=21 shader=000000000000abcd api=12' "$T/vet.txt" && ok gpu.vet || no gpu.vet
validation=${VK_INSTANCE_LAYERS:-}
if [ -z "$validation" ] && [ -f /usr/share/vulkan/explicit_layer.d/VkLayer_khronos_validation.json ]; then
    validation=VK_LAYER_KHRONOS_validation
fi
make OUT="$T" "$T/net_thu" > "$T/net_thu.dung" 2>&1 &&
    VK_INSTANCE_LAYERS="$validation" timeout 100 "$T/net_thu" > "$T/net_thu.txt" 2>&1 &&
    ! grep -Eq 'Validation Error|VUID-' "$T/net_thu.txt" && ok "net_thu: $(tail -1 "$T/net_thu.txt")" || { no net_thu; tail -5 "$T/net_thu.dung" "$T/net_thu.txt"; }
VIGIL_VK_WSI=driver timeout 100 "$T/vk_thu" > "$T/vk_wsi.txt" 2>&1 && ok "swapchain của driver: $(tail -1 "$T/vk_wsi.txt")" || { no "swapchain của driver"; grep -a HỎNG "$T/vk_wsi.txt" | head -5; }
VIGIL_OPT=nhip.man=1 VIGIL_VK_WSI=driver timeout 100 "$T/vk_thu" > "$T/man_wsi.txt" 2>&1 && ok nhip.man || no nhip.man
    # Các guest này cũng thử GDeflate, effect, trộn đỉnh, LOD, indirect và HLSL.
    for n in hlsl dxgi d8 d9 d10 d11 d12 d3dx d2d gl luoi; do ve "$n.x64" $X "$G/$n.exe"; done
    for api in d12 d11; do
        for flag in 0 1; do
            VIGIL_SCREEN=1600x720 VIGIL_OPT="hinh.optics=4;hinh.tile=67;hinh.tachcanh=$flag" ve "$api.tachcanh.$flag" "$X" "$G/$api.exe" tachcanh
            VIGIL_SCREEN=1600x720 VIGIL_OPT="hinh.optics=4;hinh.tile=67;hinh.tachcanh=$flag" ve "$api.tachcanh.uv.$flag" "$X" "$G/$api.exe" tachcanh.uv
        done
    done
    VIGIL_SCREEN=1600x720 VIGIL_OPT="hinh.optics=4;hinh.tile=67;hinh.tachcanh=0" ve d12.tachcanh.cs.0 "$X" "$G/d12.exe" tachcanh.cs
    VIGIL_SCREEN=1600x720 VIGIL_OPT="hinh.optics=4;hinh.tile=67;hinh.tachcanh=1" ve d12.tachcanh.cs "$X" "$G/d12.exe" tachcanh.cs
    if grep -aq 'tachcanh D11 physical=858x482 depth=858x482 ' "$T/d11.tachcanh.1.err" &&
       grep -aq 'tachcanh D12 physical=858x482 depth=858x482 .*compute=1 readback=1' "$T/d12.tachcanh.cs.err" &&
       grep -aq 'tachcanh D12 physical=858x482 depth=858x482 .*compute=0 readback=1' "$T/d12.tachcanh.1.err" &&
       ! grep -aq 'tachcanh D1[12] ' "$T"/d1[12].tachcanh*.0.err; then
        ok "tachcanh D11/D12 858x482"
    else
        no "tachcanh D11/D12 chưa hạ cỡ hoặc vẫn ghi khi tắt"
        tail -n 12 "$T/d11.tachcanh.1.err" "$T/d12.tachcanh.1.err" "$T/d12.tachcanh.cs.err"
    fi
    for api in d8 d9; do
        for mode in 0 1; do
            VIGIL_OPT="gpu.cache=0;gpu.chung=$mode" ve "$api.ff$mode" $X "$G/$api.exe" ff
        done
        python3 tests/ff_compare.py "$T/$api.ff0.txt" "$T/$api.ff1.txt" && ok "$api.ff" || no "$api.ff"
    done
    for n in d9 d10 d11 d12; do VIGIL_VK_NOBC=1 ve "$n.x64" $X "$G/$n.exe"; done # như GPU không đọc được ảnh BC
    ve dstorage.x64 $X "$G/dstorage.exe" 8
    for n in d9 d10 d11 d12 hlsl gl; do VIGIL_VK_NOCLIP=1 ve "$n.x64" $X "$G/$n.exe"; done # như Mali không có clip distance (d3d_clip.c)
    for n in d2d_32 dxgi_32 d9_32 d8_32 d3dx_32 hlsl_32 luoi_32 gl_32 d10_32 d11_32 d12_32 ep12_32; do [ -s "$G/$n.exe" ] && ve "$n.x64" $X "$G/$n.exe"; done
    for n in d10_32 d11_32; do [ -s "$G/$n.exe" ] && VIGIL_OPT=wow.buffer=1 ve "$n.partial.x64" $X "$G/$n.exe"; done
    for n in vkcube d3d9cube d3d11cube d3d12cube; do VIGIL_SHOT="$T/$n.%d.png:5" ve "$n.x64" $X "$G/$n.exe" 8; done
    ve vkcube-resize.x64 $X "$G/vkcube.exe" 8 --resize
    ve d3d11luong.x64 $X "$G/d3d11luong.exe" 5
    for n in ep11 ep12; do ve "$n.x64" $X "$G/$n.exe"; done
    fi
    if [ "$1" != nhanh ] && coi arm3d; then
        ve dstorage.arm64 $V "$G/dstorage.exe" 8
        for n in ep11 ep12; do ve "$n.arm64" $V "$G/$n.exe"; done
        for n in hlsl dxgi d8 d9 d10 d11 d12 d3dx d2d gl luoi; do ve "$n.arm64" $V "$G/$n.exe"; done
        for n in d2d_32 dxgi_32 d9_32 d8_32 d3dx_32 luoi_32 d10_32 d11_32 d12_32 ep12_32; do [ -s "$G/$n.exe" ] && ve "$n.arm64" $V "$G/$n.exe"; done
        for n in d10_32 d11_32; do [ -s "$G/$n.exe" ] && VIGIL_OPT=wow.buffer=1 ve "$n.partial.arm64" $V "$G/$n.exe"; done
        for n in d3d9cube d3d11cube d3d12cube; do VIGIL_SHOT="$T/$n.arm64.%d.png:5" ve "$n.arm64" $V "$G/$n.exe" 8; done
    fi
fi
[ $fail = 0 ] && echo "TẤT CẢ ĐẠT" || echo "CÓ PHÉP THỬ SAI"
exit $fail
