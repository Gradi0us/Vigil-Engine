#!/bin/sh
# Dựng vgclr.dll (x86_64 và x86) rồi viết thành nt_clr_anh.c. Chỉ cần khi sửa vgclr.c; bản đã dựng nằm sẵn trong cây.
#   sh dung.sh <thư mục tạm> <tệp .c ra>
set -e
here=$(cd "$(dirname "$0")" && pwd); tmp=$1; out=$2
flags="-std=gnu11 -Os -s -shared -nostdlib -ffreestanding -fno-builtin -fno-asynchronous-unwind-tables -Wall -Wextra -Wl,--no-insert-timestamp -Wl,--disable-auto-image-base"
x86_64-w64-mingw32-gcc $flags -Wl,-e,DllMain -o "$tmp/vgclr64.dll" "$here/vgclr.c" -lshell32 -lkernel32
i686-w64-mingw32-gcc $flags -Wl,-e,_DllMain@12 -Wl,--kill-at -o "$tmp/vgclr32.dll" "$here/vgclr.c" -lshell32 -lkernel32
python3 - "$out" "$tmp/vgclr64.dll" "$tmp/vgclr32.dll" <<'P'
import sys
out, files = sys.argv[1], sys.argv[2:]
with open(out, 'w') as f:
    f.write('// Máy sinh từ guest/clr/vgclr.c bằng guest/clr/dung.sh, đừng sửa tay.\n#include "vg.h"\n')
    for name, path in zip(('vg_clr64', 'vg_clr32'), files):
        data = open(path, 'rb').read()
        f.write('const u8 %s[] = {\n' % name)
        for i in range(0, len(data), 24):
            f.write(''.join('%d,' % b for b in data[i:i + 24]) + '\n')
        f.write('};\nconst u32 %s_size = sizeof %s;\n' % (name, name))
P
