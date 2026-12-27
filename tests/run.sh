#!/bin/sh
# Chạy mọi bài kiểm. Dừng ở bài đầu tiên hỏng.
set -e
cd "$(dirname "$0")/.."
out=$(mktemp -d)
${CC:-cc} -std=gnu11 -pthread -O2 -Wall -Wextra -ffunction-sections -fdata-sections -Wl,--gc-sections -Icore tests/test_driver_send.c -o "$out/test_driver_send"
"$out/test_driver_send"
${CC:-cc} -O2 -ffunction-sections -fdata-sections -Icore tests/test_d3d_frame.c -Wl,--gc-sections -o "$out/test_d3d_frame" -lm -pthread -ldl
"$out/test_d3d_frame"
for san in "" "-fsanitize=address,undefined"; do
    ${CC:-cc} -std=c11 -O2 -Wall -Wextra $san -Iengine -Icore engine/tests/ram_disk.c -o "$out/ram_disk"
    "$out/ram_disk"
    ${CC:-cc} -std=c11 -D_GNU_SOURCE -O2 -g -Wall -Wextra -Wshadow $san -pthread -Icore tests/test_nhip.c core/nhip.c -lm -o "$out/test_nhip"
    "$out/test_nhip"
done
python3 tests/test_duonggang.py
if python3 -c 'import capstone' 2>/dev/null; then python3 tests/test_bandocho.py; else echo 'BỎ QUA test_bandocho.py: chưa có gói capstone'; fi
