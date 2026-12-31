#!/bin/sh
# Dựng Wine Mono 11.3.0 từ mã nguồn để engine chạy chương trình .NET Framework 4.x (gồm Windows Forms).
# Bỏ WPF, FNA, MonoDX. Giấy phép của Wine Mono: GPL-2.0-or-later, LGPL-2.1-only, MPL-1.1 (xem tệp COPYING trong mã nguồn).
# Cần sẵn: git, python3, mono-devel (mcs), gettext, libgdiplus, autoconf, automake, libtool, mingw-w64 (x86_64 và i686).
# Cách dùng: sh tools/wine-mono/dung.sh <thư mục chưa có>
# Kết quả: <thư mục>/image — chép vào C:\windows\mono\mono-2.0 trong ổ C của Vigil.
set -eu
DICH=${1:?cách dùng: dung.sh <thư mục chưa có>}
HERE=$(cd "$(dirname "$0")" && pwd)

git clone --depth 1 --branch wine-mono-11.3.0 https://github.com/wine-mono/wine-mono "$DICH"
cd "$DICH"
git submodule update --init --depth 1 mono winforms
for m in aspnetwebstack Newtonsoft.Json cecil rx ikvm ikdasm binary-reference-assemblies nuget-buildtasks cecil-legacy linker corert api-snapshot roslyn-binaries; do
    git -C mono submodule update --init --depth 1 "external/$m"
done
# corefx: kho gốc ghi trong .gitmodules là gitlab.winehq.org; lấy đúng commit đó từ bản trên GitHub của mono
git init -q mono/external/corefx
git -C mono/external/corefx fetch -q --depth 1 https://github.com/mono/corefx 290d27ab8adb9f437ceeb82dbd0a36f01efad6ad
git -C mono/external/corefx checkout -q FETCH_HEAD

git apply "$HERE/wine-mono.patch"
git -C mono apply "$HERE/mono.patch"
printf '%s\n' ENABLE_DOTNET_CORE_WPF=0 ENABLE_DOTNET_CORE_WPFGFX=0 ENABLE_MONODX=0 ENABLE_DEBUG_SYMBOLS=0 > user-config.make

J=$(nproc)
make -j"$J" mono-image
make -j"$J" libmono-2.0-x86_64.dll libmono-2.0-x86.dll
make -j"$J" MonoPosixHelper-x86_64.dll MonoPosixHelper-x86.dll Accessibility.dll System.Windows.Forms.dll mscorlib.dll
# Bỏ phần chỉ dùng để biên dịch: còn khoảng 96 MB (25 MB khi nén xz)
rm -rf image/lib/mono/*-api image/lib/mono/msbuild image/lib/mono/xbuild image/lib/mono/xbuild-frameworks image/lib/mono/lldb
echo "Xong: $DICH/image"
