#!/system/bin/sh
# Chạy bộ thử trên điện thoại. adb.sh đẩy tệp này lên rồi gọi: sh /data/local/tmp/vigil/chay-thu.sh [tên phép thử...]
# Chỉ dùng sh và toybox có sẵn. Kết quả nằm trong ketqua/, dòng cuối của tom-tat.txt là số phép đạt.
cd "$(dirname "$0")" || exit 1
D=$PWD
export HOME="$D/home" TMPDIR="$D/tmp" VIGIL_SCREEN_BACKEND=headless
RUN=${RUN:-$D/libvigilrun.so}
rm -rf ./ketqua; mkdir -p ketqua home tmp c
S=ketqua/tom-tat.txt
{ echo "vigil $(date '+%Y-%m-%d %H:%M')"; getprop ro.product.model; getprop ro.build.version.release; getprop ro.soc.model; uname -r; } > $S 2> /dev/null
./vigil-probe > ketqua/do-may.txt 2>&1
ran=0; good=0
note() { ran=$((ran + 1)); [ "$1" = 0 ] && { good=$((good + 1)); w="đạt"; } || w="SAI"; echo "$w  $2" | tee -a $S; }
want() { [ -z "$ONLY" ] && return 0; for k in $ONLY; do [ "$k" = "$1" ] && return 0; done; return 1; }
ONLY="$*"
for e in exe/*.exe; do
    n=$(basename "$e" .exe)
    want "$n" || continue
    case $n in vk*|d3d*|xep|go|cpp|cpu|crt|khoi) [ -f "mau/$n.want" ] || [ $n = khoi ] || continue ;; esac
    t=$(date +%s)
    if [ $n = khoi ]; then # ba mươi khung đồ hoạ vẽ bằng CPU, kèm một ảnh
        VIGIL_SHOT="$D/ketqua/khoi_%d.png:30" timeout 180 "$RUN" --root "$D/c" $OPT "$e" 40 > ketqua/$n.txt 2> ketqua/$n.err; r=$?
        [ -s ketqua/khoi_30.png ] || r=1
        note $r "$n (mã $r): $(grep -a khung ketqua/$n.txt | head -1 | tr -d '\r')"
    elif [ -f "mau/$n.want" ]; then # so từng byte với đáp án làm sẵn trên máy tính
        timeout 300 "$RUN" --root "$D/c" $OPT "$e" 2> ketqua/$n.err | tr -d '\r' > ketqua/$n.txt
        cmp -s ketqua/$n.txt "mau/$n.want"; note $? "$n: so với bản Linux, $(($(date +%s) - t)) giây"
    elif [ $n = pad ]; then # tay cầm giả: chính nó in ra kịch bản bấm nút
        "$RUN" --root "$D/c" "$e" --kich-ban > ketqua/pad.kich 2> /dev/null
        VIGIL_INPUT="$D/ketqua/pad.kich" timeout 120 "$RUN" --root "$D/c" $OPT "$e" > ketqua/$n.txt 2> ketqua/$n.err; r=$?
        note $r "$n (mã $r, $(($(date +%s) - t)) giây): $(tail -n 1 ketqua/$n.txt | tr -d '\r')"
    else # EXE tự kiểm: mã thoát 0 là đạt
        timeout 300 "$RUN" --root "$D/c" $OPT "$e" > ketqua/$n.txt 2> ketqua/$n.err; r=$?
        note $r "$n (mã $r, $(($(date +%s) - t)) giây): $(tail -n 1 ketqua/$n.txt | tr -d '\r')"
        [ $r = 0 ] || { grep -a SAI ketqua/$n.txt | head -n 5; tail -n 3 ketqua/$n.err; }
    fi
done
echo "$good/$ran đạt" | tee -a $S
[ $good = $ran ]
