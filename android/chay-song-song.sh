#!/bin/sh
# Chạy bộ thử trên điện thoại, chia N phần song song (mỗi phần thư mục và ổ C: riêng), rồi gộp kết quả.
#   ADB="adb -s ..." TO=/data/local/tmp/vigil sh android/chay-song-song.sh [N] [tên phép thử...]
# Phép sai khi chạy chung thì chạy lại một mình: đo giờ có thể lệch vì các phần giành nhân.
export MSYS_NO_PATHCONV=1
ADB=${ADB:-adb}; TO=${TO:-/data/local/tmp/vigil}; N=${1:-4}; [ $# -gt 0 ] && shift
[ $# -gt 0 ] || set -- $($ADB shell "cd $TO/exe && ls *.exe" | tr -d '\r' | sed 's/\.exe$//')
i=0; for n in "$@"; do k=$((i % N)); eval "L$k=\"\$L$k $n\""; i=$((i + 1)); done
$ADB shell "chmod 755 $TO/libvigilrun.so $TO/vigil-probe" # tệp đẩy từ Windows không có quyền chạy
k=0; while [ $k -lt $N ]; do
    eval "l=\$L$k"; [ -n "$l" ] && $ADB shell "mkdir -p $TO/p$k && cd $TO/p$k && for f in exe mau libvigilrun.so libvigilengine.so vigil-probe; do ln -sfn ../\$f \$f; done; cp ../chay-thu.sh .; OPT='$OPT' $ENVS sh ./chay-thu.sh $l" < /dev/null 2>&1 | grep -avE '^[0-9]+/[0-9]+ đạt|^vigil 20' &
    k=$((k + 1)); done
wait
