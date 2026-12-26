#!/bin/sh
set -eu
# Máy không có lld-link thì dùng bản dựng sẵn, dựng lại bằng: DLLTOOL="llvm-dlltool -m i386" sh guest/msvc/eh32.sh guest/msvc/w32_eh.bin
if ! command -v lld-link > /dev/null; then cp guest/msvc/w32_eh.bin "$1"; exit; fi
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
printf '%s\n' 'LIBRARY kernel32.dll' EXPORTS 'ExitProcess@4' > "$tmp/k.def"
printf '%s\n' 'LIBRARY vcruntime140.dll' EXPORTS '_CxxThrowException@8' __CxxFrameHandler3 > "$tmp/v.def"
for n in k v; do ${DLLTOOL:-i686-w64-mingw32-dlltool} -k -d "$tmp/$n.def" -l "$tmp/$n.lib"; done
clang --target=i686-pc-windows-msvc -std=c++17 -O2 -Wall -Wextra -fexceptions -fcxx-exceptions -c guest/w32_eh.cpp -o "$tmp/e.obj"
lld-link /entry:start /subsystem:console /nodefaultlib /timestamp:0 /out:"$1" "$tmp/e.obj" "$tmp/k.lib" "$tmp/v.lib"
