#!/bin/sh
# Dịch các chương trình thật (mã nguồn của Ubuntu, lấy bằng apt-get source, đã bung vào $SRC) thành hai bản: Windows x64 và Linux.
# Kho này không chứa mã nguồn của chúng. Gọi: SRC=thư-mục-mã OUT=thư-mục-ra sh guest/that/dich.sh [tên...]
H=$(cd "$(dirname "$0")" && pwd)
SRC=${SRC:?thiếu SRC}; OUT=${OUT:?thiếu OUT}; mkdir -p "$OUT/win" "$OUT/lin" "$OUT/tmp"
W="x86_64-w64-mingw32-gcc -static -s"; WX="x86_64-w64-mingw32-g++-posix -static -s"
two() { # tên, thư viện Windows, thư viện Linux, rồi tham số dịch chung
    n=$1; lw=$2; ll=$3; shift 3
    $W -O2 -w -o "$OUT/win/$n.exe" "$@" $lw > "$OUT/tmp/$n.win.log" 2>&1 || echo "$n: không dịch được bản Windows"
    gcc -O2 -w -o "$OUT/lin/$n" "$@" $ll > "$OUT/tmp/$n.lin.log" 2>&1 || echo "$n: không dịch được bản Linux"
}
d_sqlite3() { D=$SRC/fossil-src-2.23/extsrc; two sqlite3 "" "-lm -lpthread -ldl" -DSQLITE_THREADSAFE=1 -DSQLITE_ENABLE_FTS5 -DSQLITE_ENABLE_RTREE -DSQLITE_ENABLE_MATH_FUNCTIONS -I"$D" "$D/shell.c" "$D/sqlite3.c"; }
d_lua() { D=$SRC/lua-5.4.6/src; two lua "" "-lm" $(ls "$D"/*.c | grep -v luac.c); }
d_zlib() { D=$SRC/zlib-1.3.dfsg; two minigzip "" "" -I"$D" "$D/test/minigzip.c" $(ls "$D"/*.c); two zexample "" "" -I"$D" "$D/test/example.c" $(ls "$D"/*.c); }
d_bzip2() { D=$SRC/bzip2-1.0.8; two bzip2 "" "" -D_FILE_OFFSET_BITS=64 $(for f in bzip2 blocksort huffman crctable randtable compress decompress bzlib; do echo "$D/$f.c"; done); }
d_zstd() { D=$SRC/zstd-1.5.5; two zstd "" "-lpthread" -DZSTD_MULTITHREAD -DZSTD_DISABLE_ASM -DZSTD_LEGACY_SUPPORT=0 -DXXH_NAMESPACE=ZSTD_ -I"$D/lib" -I"$D/lib/common" "$D"/lib/common/*.c "$D"/lib/compress/*.c "$D"/lib/decompress/*.c "$D"/lib/dictBuilder/*.c "$D"/programs/*.c; }
d_lz4() { D=$SRC/lz4-1.9.4; two lz4 "" "" -I"$D/lib" "$D"/lib/*.c "$D"/programs/*.c; }
d_qjs() { D=$SRC/quickjs-2021-03-27
    two qjs "" "-lm -lpthread -ldl -rdynamic" -D_GNU_SOURCE '-DCONFIG_VERSION="2021-03-27"' -DCONFIG_BIGNUM -I"$D" "$H/qjs_trong.c" "$D/qjs.c" "$D/quickjs.c" "$D/quickjs-libc.c" "$D/libregexp.c" "$D/libunicode.c" "$D/cutils.c" "$D/libbf.c"; }
d_tcc() { D=$OUT/tmp/tcc; mkdir -p "$D"; echo '#define TCC_VERSION "0.9.27"' > "$D/config.h" # hai bản đều sinh mã cho Windows x64, nên tệp ra phải y hệt
    two tcc "" "-ldl -lm" -DTCC_TARGET_PE -DTCC_TARGET_X86_64 -DONE_SOURCE=1 '-DCONFIG_TCCDIR="lib/tcc"' -I"$D" -I"$SRC" "$SRC/tcc.c"; }
d_png() { P=$SRC/libpng-1.6.43; Z=$SRC/zlib-1.3.dfsg; F=$SRC/freetype-2.13.2; mkdir -p "$OUT/tmp/png"; cp "$P/scripts/pnglibconf.h.prebuilt" "$OUT/tmp/png/pnglibconf.h"
    L="-I$OUT/tmp/png -I$P -I$Z -DPNG_INTEL_SSE_OPT=0 $(ls "$P"/png*.c | grep -v pngtest | tr '\n' ' ') $(ls "$Z"/*.c | tr '\n' ' ')"
    two pngtest "" "-lm" $L "$P/pngtest.c"
    two vechu "" "-lm" $L -I"$F/include" -DFT2_BUILD_LIBRARY "$H/vechu.c" $(for f in base/ftsystem base/ftinit base/ftdebug base/ftbase base/ftbbox base/ftglyph base/ftbitmap base/ftmm base/ftstroke base/ftsynth autofit/autofit sfnt/sfnt truetype/truetype cff/cff cid/type1cid type1/type1 type42/type42 winfonts/winfnt pcf/pcf bdf/bdf pfr/pfr psaux/psaux pshinter/pshinter psnames/psnames raster/raster smooth/smooth sdf/sdf svg/svg gzip/ftgzip lzw/ftlzw; do echo "$F/src/$f.c"; done); }
d_mbed() { D=$SRC/Mbed-TLS-mbedtls-19cd99c; [ -d "$D" ] || D=$(ls -d "$SRC"/mbedtls* | head -1)
    two mbtest "-lws2_32 -ladvapi32" "" -I"$D/include" "$D/programs/test/selftest.c" "$D"/library/*.c
    two mbserver "-lws2_32 -ladvapi32" "" -I"$D/include" "$D/programs/ssl/ssl_server.c" "$D"/library/*.c
    two mbclient "-lws2_32 -ladvapi32" "" -I"$D/include" "$D/programs/ssl/ssl_client1.c" "$D"/library/*.c; }
d_go() { (cd "$H/gothat" && GOOS=windows GOARCH=amd64 CGO_ENABLED=0 go build -ldflags="-s -w" -o "$OUT/win/gothat.exe" . && CGO_ENABLED=0 go build -o "$OUT/lin/gothat" .) || echo "gothat: không dịch được"; }
[ $# -gt 0 ] || set -- sqlite3 lua zlib bzip2 zstd lz4 qjs tcc png mbed go
for p; do d_$p; done
