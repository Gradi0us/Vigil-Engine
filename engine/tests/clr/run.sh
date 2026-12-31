#!/bin/sh
# Bộ thử của bộ chạy .NET viết riêng: dịch từng tệp .cs bằng mcs (.il bằng ilasm), chạy bằng mono của máy làm chuẩn rồi chạy bằng vigil-run với VIGIL_CLR=native, so từng byte.
#   PLAT=x86: dịch thành chương trình 32 bit; đáp án khác bản 64 bit thì ghi ở <tên>.want32
#   sh tests/clr/run.sh [-v] [tên...]     VIGIL_ROOT: thư mục gốc có Windows/mono/mono-2.0
cd "$(dirname "$0")" || exit 1
run=${VIGIL_RUN:-$PWD/../../build/vigil-run}; root=${VIGIL_ROOT:?cần VIGIL_ROOT}; plat=${PLAT:-x64}; out=${OUT:-$PWD/../../build/clr}; [ $plat = x64 ] || out=$out-$plat; mkdir -p "$out"; out=$(cd "$out" && pwd)
v=0; [ "$1" = -v ] && { v=1; shift; }
[ $# -gt 0 ] || set -- $(ls *.cs *.il | sed 's/\.[ci][sl]$//')
ok=0; bad=0; list=
api=$root/Windows/mono/mono-2.0/lib/mono/4.8-api # dịch với bộ tham chiếu .NET 4.8, để tên assembly trong exe giống như dịch trên Windows
std="-noconfig -nostdlib -r:$api/mscorlib.dll -r:$api/System.dll -r:$api/System.Core.dll -r:$api/Facades/System.Runtime.dll"
for t; do
    exe=$out/$t.exe; ref=; opt=-debug-
    if [ -f "$t.il" ]; then [ "$exe" -nt "$t.il" ] || ilasm /exe /output:"$exe" "$t.il" > "$out/$t.asm" 2>&1 || { bad=$((bad + 1)); list="$list $t(ilasm)"; continue; }
    else
    grep -q '^// debug' "$t.cs" && opt=-debug
    for r in $(sed -n 's,^// ref:,,p' "$t.cs"); do ref="$ref -r:$api/$r"; done
    for r in $(sed -n 's,^// lib:,,p' "$t.cs"); do # thư viện chương trình mang theo: lib/<tên>.cs
        [ "$out/$r.dll" -nt "lib/$r.cs" ] || mcs $std -target:library -nologo -out:"$out/$r.dll" "lib/$r.cs" || true
        ref="$ref -r:$out/$r.dll"
    done
    in=; [ -f "$t.in" ] && in="VIGIL_SCREEN_BACKEND=headless VIGIL_INPUT=$PWD/$t.in" # có thao tác chuột, phím
    grep -q unsafe "$t.cs" && opt="$opt -unsafe"
    # "// manifest: tệp": gắn manifest vào exe (tài nguyên RT_MANIFEST số 1)
    for r in $(sed -n 's,^// manifest:,,p' "$t.cs"); do
        python3 -I -c 'import struct,sys; d=open(sys.argv[1],"rb").read(); h=lambda n,k,i: struct.pack("<IIHHHHIHHII",n,32,65535,k,65535,i,0,0,0,0,0); open(sys.argv[2],"wb").write(h(0,0,0)+h(len(d),24,1)+d+bytes(-len(d)%4))' "$r" "$out/$t.res" && opt="$opt -win32res:$out/$t.res"
    done
    if [ ! "$exe" -nt "$t.cs" ]; then mcs $std -platform:$plat -nologo -warn:0 $opt $ref -out:"$exe" "$t.cs" || { bad=$((bad + 1)); list="$list $t(mcs)"; continue; }; fi; fi
    # Mono của máy khác .NET Framework ở chỗ nào thì dùng đáp án ghi sẵn <tên>.want
    if [ $plat = x86 ] && [ -f "$t.want32" ]; then cp "$t.want32" "$out/$t.want"
    elif [ -f "$t.want" ]; then cp "$t.want" "$out/$t.want"
    elif [ ! "$out/$t.want" -nt "$exe" ]; then (cd "$out" && LC_ALL=C.UTF-8 LANG=en_US.UTF-8 timeout 60 mono "$t.exe" 2>/dev/null; echo "#thoát $?") | tr -d '\r' > "$out/$t.want"; fi
    (cd "$out" && env $in VIGIL_ROOT=$root VIGIL_CLR=native timeout 60 "$run" "$exe" 2>"$out/$t.err"; echo "#thoát $?") | tr -d '\r' > "$out/$t.got"
    if cmp -s "$out/$t.want" "$out/$t.got"; then ok=$((ok + 1)); else bad=$((bad + 1)); list="$list $t"; [ $v = 1 ] && { echo "== $t"; diff -a "$out/$t.want" "$out/$t.got" | head -${N:-12}; grep -a "vigil\|Unhandled\|^   at" "$out/$t.err" | head -${N:-12}; }; fi
done
echo "clr $plat: đạt $ok, hỏng $bad$([ -n "$list" ] && echo ":$list")"
[ $bad = 0 ]
