#!/bin/sh
# Gom các EXE thử (make -C engine guest vkguest, và đáp án của make test) vào assets của app, kèm danh sách cho màn hình Tự kiểm.
#   sh android/gom_exe.sh [thư mục EXE] [thư mục đáp án]
# EXE mới mà danh sách dưới chưa biết thì coi là tự kiểm: mã thoát 0 là đạt.
set -e
cd "$(dirname "$0")/.."
G=${1:-engine/build/guest}; W=${2:-engine/build/test}; A=android/app/src/main/assets/tu-kiem
ls "$G"/*.exe > /dev/null 2>&1 || { echo "Chưa có EXE trong $G: chạy make -C engine guest vkguest trước"; exit 1; }
mkdir -p "$A"; find "$A" -type f \( -name '*.exe' -o -name '*.want' -o -name 'danh-sach.txt' \) -delete
# tên|cách chấm (ma: mã thoát 0; mau: so từng byte với đáp án)|số giây tối đa|tham số|việc nó thử
cat > "$A/.goc" <<'L'
hello|ma|60||mở và đóng một chương trình nhỏ nhất
cpu|mau|300||lệnh số nguyên, SSE, số thực
toan|mau|300||hàm toán của thư viện C
crt|mau|120||thư viện C
threads|ma|180||luồng, khoá, đồng hồ
seh|ma|120||bẫy lỗi kiểu Windows
files|ma|120||tệp, thư mục, ánh xạ tệp
sys|ma|120||bộ nhớ, đăng ký, thông tin máy
proc|ma|180||mở chương trình con
com|ma|120||COM và chuỗi
sec|ma|180||mã hoá, chứng chỉ
net|ma|180||mạng trong máy
gui|ma|120||cửa sổ và thông điệp
chu|ma|120||phông chữ
dialog|ma|120||hộp thoại
snd|ma|120||âm thanh
ram|ma|120||RAM: trả vùng đã bỏ, báo thiếu RAM
nhan2|ma|180||hàm nhân Windows thêm sau
cuaso2|ma|180||hàm cửa sổ và vỏ thêm sau
mang2|ma|240||mạng bảo mật, chứng chỉ, mã hoá
msvcp|ma|120||thư viện C++ của Visual C++
mf|ma|180||phim
msvc|ma|60||chương trình dựng kiểu Visual C++
khoi|ma|180|40|hình khối vẽ bằng CPU
vkinfo|ma|60||driver Vulkan của máy
hlsl|ma|180||dịch shader HLSL
dxgi|ma|120||lớp màn hình của Direct3D
d8|ma|240||Direct3D 8 và DirectDraw
d9|ma|240||Direct3D 9
d3dx|ma|240||D3DX 9
luoi|ma|120||lưới và khung xương D3DX
d2d|ma|180||Direct2D, DirectWrite, ảnh
gl|ma|180||OpenGL
d10|ma|240||Direct3D 10
d11|ma|240||Direct3D 11
d12|ma|300||Direct3D 12
dstorage|ma|180|16|DirectStorage: tệp đi thẳng vào GPU
vkcube|ma|120|60|khối quay bằng Vulkan
d3d9cube|ma|120|60|khối quay bằng Direct3D 9
d3d11cube|ma|120|60|khối quay bằng Direct3D 11
d3d11luong|ma|120|20|Direct3D 11 nhiều luồng
d3d12cube|ma|120|60|khối quay bằng Direct3D 12
L
echo "# tạo bởi android/gom_exe.sh" > "$A/danh-sach.txt"
n=0
while IFS='|' read -r name kind sec args what; do
    [ -f "$G/$name.exe" ] || continue
    if [ "$kind" = mau ]; then [ -f "$W/$name.want" ] || continue; tr -d '\r' < "$W/$name.want" > "$A/$name.want"; fi
    cp "$G/$name.exe" "$A/"; echo "$name|$kind|$sec|$args|$what" >> "$A/danh-sach.txt"; n=$((n + 1))
done < "$A/.goc"
for f in "$G"/*.exe; do # cpp cần DLL 26 MB, go nặng 3 MB: chỉ chạy qua adb.sh
    name=$(basename "$f" .exe)
    case $name in cpp | go | do | w32_use | w32_crt | com_32 | snd_32) continue ;; esac # do là công cụ đo, w32_use cần DLL đi kèm, bản 32 bit của com và snd còn vài mục sai
    grep -q "^$name|" "$A/.goc" && continue
    cp "$f" "$A/"; echo "$name|ma|240||$name" >> "$A/danh-sach.txt"; n=$((n + 1))
done
find "$A" -name .goc -delete
echo "$n EXE thử, $(du -sh "$A" | cut -f1) trong $A"
