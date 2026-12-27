#!/bin/sh
# Chạy mọi bài kiểm. Dừng ở bài đầu tiên hỏng.
set -e
cd "$(dirname "$0")/.."
out=$(mktemp -d)
for san in "" "-fsanitize=address,undefined"; do
    ${CC:-cc} -std=c11 -O2 -Wall -Wextra $san -pthread -Iengine tests/test_driver_scm.c -o "$out/test_driver_scm"
    "$out/test_driver_scm"
    ${CC:-cc} -std=c11 -O2 -Wall -Wextra $san -pthread -Iengine tests/test_driver_io.c -o "$out/test_driver_io"
    "$out/test_driver_io"
    ${CC:-cc} -std=c11 -D_GNU_SOURCE -O2 -Wall -Wextra $san -Iengine tests/test_odia.c -o "$out/test_odia"
    "$out/test_odia"
    ${CC:-cc} -std=c11 -D_GNU_SOURCE -O2 -g -Wall -Wextra -Wshadow $san -pthread -Icore tests/test_nhip.c core/nhip.c -lm -o "$out/test_nhip"
    "$out/test_nhip"
done
python3 tests/test_duonggang.py
if python3 -c 'import capstone' 2>/dev/null; then python3 tests/test_bandocho.py; else echo 'BỎ QUA test_bandocho.py: chưa có gói capstone'; fi
