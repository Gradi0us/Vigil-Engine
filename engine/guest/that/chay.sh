#!/bin/sh
# Chạy các chương trình thật (dich.sh đã dịch vào $OUT) trên engine và so từng byte với bản Linux.
# Gọi: OUT=thư-mục BAN="x64 arm64" X=vigil-run A="qemu-aarch64 ... vigil-run-arm64" sh guest/that/chay.sh [tên...]
H=$(cd "$(dirname "$0")" && pwd); OUT=${OUT:?thiếu OUT}; BAN=${BAN:-x64 arm64}; B="$OUT/chay"; T=${T:-300}
export VIGIL_ROOT="$OUT/c"
FONT=${FONT:-/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf}
bai() { # một bài: tên rồi lệnh; chạy trong thư mục riêng của từng bản; P là tiền tố chạy, E là đuôi tệp
    n=$1; f=$2
    for k in lin $BAN; do
        d="$B/$n.$k"; [ -d "$d" ] || mkdir -p "$d"
        find "$d" -mindepth 1 -delete
        ( cd "$d" && case $k in
            lin) P="$OUT/lin/"; E="";; x64) P="$X $OUT/win/"; E=".exe";; *) P="$A $OUT/win/"; E=".exe";; esac
          export P E; date +%s%N > "$B/$n.$k.t0"; timeout "$T" sh -c "$f" > out.txt 2> "$B/$n.$k.err"; echo "ma $?" >> out.txt )
        t=$(( ($(date +%s%N) - $(cat "$B/$n.$k.t0")) / 1000000 ))
        find "$d" -name out.txt -o -name '*.txt' | while read -r x; do tr -d '\r' < "$x" > "$x.k" && mv "$x.k" "$x"; done
        if [ $k = lin ]; then continue; fi
        if diff -r "$B/$n.lin" "$d" > "$B/$n.$k.diff" 2>&1; then echo "đạt  $n $k ($t ms)"; else echo "SAI  $n $k ($t ms)"; head -c 600 "$B/$n.$k.diff"; tail -3 "$B/$n.$k.err"; fi
    done
}
b_sqlite3() { bai sqlite3 "\${P}sqlite3\$E thu.db < $H/thu.sql"; }
b_lua() { bai lua "\${P}lua\$E $H/thu.lua a 'b c'"; }
b_zlib() { bai zlib "cp $OUT/win/lua.exe du && \${P}minigzip\$E < du | tail -c +11 > du.z; \${P}minigzip\$E < du | \${P}minigzip\$E -d | cmp - du && \${P}zexample\$E t.gz | grep -v flags; find . -name t.gz -delete"; } # byte thứ 10 của gzip là tên hệ điều hành
b_bzip2() { bai bzip2 "cp $OUT/win/sqlite3.exe du && \${P}bzip2\$E -k -9 du && \${P}bzip2\$E -t du.bz2 && \${P}bzip2\$E -dc du.bz2 | cmp - du"; }
b_zstd() { bai zstd "cp $OUT/win/sqlite3.exe du && \${P}zstd\$E -q -T4 -12 du -o a.zst && \${P}zstd\$E -q -3 du -o b.zst && \${P}zstd\$E -q -d a.zst -o ra && cmp ra du && \${P}zstd\$E -q -t b.zst && \${P}zstd\$E -q -19 --long=24 -T2 du -c > c.zst && \${P}zstd\$E -dcq c.zst | cmp - du"; }
b_lz4() { bai lz4 "cp $OUT/win/sqlite3.exe du && \${P}lz4\$E -q -9 du a.lz4 && \${P}lz4\$E -q -d a.lz4 ra && cmp ra du && \${P}lz4\$E -q -1 du -c > b.lz4 && \${P}lz4\$E -t b.lz4 -q"; }
b_qjs() { bai qjs "\${P}qjs\$E $H/thu.js"; }
b_tcc() { S=$OUT/../src/x; bai tcc "mkdir -p lib && cp -r $OUT/tcclib lib/tcc && t=\"\${P}tcc\$E -Blib/tcc\"; for f in lib/libtcc1.c lib/alloca86_64.S lib/alloca86_64-bt.S win32/lib/crt1.c win32/lib/wincrt1.c win32/lib/dllcrt1.c win32/lib/chkstk.S; do \$t -c $S/\$f -o \$(basename \$f).o; done
        \${P}tcc\$E -ar rcs lib/tcc/lib/libtcc1.a *.o; \$t -c $H/hello_tcc.c -o a.obj && \$t $H/hello_tcc.c -o b.exe && ls" # tcc tự dịch thư viện của nó rồi dựng một EXE
    for k in $BAN; do [ $k = x64 ] && R=$X || R=$A; timeout 60 $R "$B/tcc.$k/b.exe" x > "$OUT/tmp/b.$k" 2>&1; echo "     EXE do tcc dựng, mã $?: $(tr -d '\r' < "$OUT/tmp/b.$k" | head -1)"; done; }
b_png() { bai png "\${P}pngtest\$E $OUT/../src/x/libpng-1.6.43/pngtest.png ra.png"; bai vechu "\${P}vechu\$E $FONT ra.png"; }
b_mbtest() { bai mbtest "\${P}mbtest\$E < /dev/null | grep -v 'Press Enter'"; }
b_go() { bai gothat "\${P}gothat\$E"; }
[ $# -gt 0 ] || set -- lua zlib bzip2 zstd lz4 sqlite3 png mbtest tcc go
for t; do b_$t; done
