#!/bin/sh
# Dịch engine bằng NDK, đẩy lên điện thoại, chạy bộ thử, lấy kết quả về. Chạy từ máy tính:
#   NDK=~/Android/Sdk/ndk/27.1.12297006 sh android/adb.sh            làm hết các bước
#   sh android/adb.sh build | push | test [tên...] | pull | clean     từng bước
# Có nhiều máy cắm cùng lúc thì đặt SERIAL. OPT="--tso --stats" là lựa chọn cho engine.
set -e
cd "$(dirname "$0")/.."
OUT=${OUT:-android/out}; G=${GUEST:-engine/build/guest}; W=${WANT:-engine/build/test}; TO=/data/local/tmp/vigil
adb_() { if [ -n "$SERIAL" ]; then command adb -s "$SERIAL" "$@"; else command adb "$@"; fi; }
one() { n=$(command adb devices | grep -c "device$" || true); [ -n "$SERIAL" ] || [ "$n" = 1 ] || { echo "Thấy $n máy. Cắm đúng một máy, hoặc đặt SERIAL (xem: adb devices)"; exit 1; }; }
build() {
    [ -f "$NDK/build/cmake/android.toolchain.cmake" ] || { echo "Đặt NDK=thư mục NDK 27.1, ví dụ ~/Android/Sdk/ndk/27.1.12297006"; exit 1; }
    cmake -S android -B "$OUT" -DCMAKE_TOOLCHAIN_FILE="$NDK/build/cmake/android.toolchain.cmake" -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-29 -DCMAKE_BUILD_TYPE=RelWithDebInfo
    cmake --build "$OUT" --parallel
}
push() {
    one; ls "$G"/*.exe > /dev/null || { echo "Chưa có EXE thử trong $G: chạy make -C engine test trước"; exit 1; }
    adb_ shell "mkdir -p $TO/exe $TO/mau"
    adb_ push "$OUT/libvigilrun.so" "$OUT/libvigilengine.so" "$OUT/vigil-probe" android/chay-thu.sh $TO/
    for f in "$G"/*.exe "$G"/*.dll; do [ -f "$f" ] && set -- "$@" "$f"; done; adb_ push "$@" $TO/exe/
    set --; for f in "$W"/*.want; do [ -f "$f" ] && set -- "$@" "$f"; done; [ $# = 0 ] || adb_ push "$@" $TO/mau/
    adb_ shell "chmod 755 $TO/libvigilrun.so $TO/vigil-probe"
}
run() { one; adb_ shell "OPT='$OPT' sh $TO/chay-thu.sh $*" || true; }
pull() { one; d="$OUT/ketqua-$(date +%Y%m%d-%H%M%S)"; adb_ pull $TO/ketqua "$d"; echo "Kết quả: $d/tom-tat.txt"; }
case ${1:-all} in
    all) build; push; run; pull ;;
    build) build ;; push) shift; push ;; pull) pull ;;
    test) shift; run "$@" ;;
    clean) one; adb_ shell "rm -rf $TO" ;;
    *) sed -n '2,6p' "$0"; exit 2 ;;
esac
