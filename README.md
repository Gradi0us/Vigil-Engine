# Vigil Engine 5.0

Engine viết từ số không để chạy EXE Windows x64 trên máy ARM64, không dùng Wine hay Box64. Địa chỉ bộ nhớ của chương trình Windows là địa chỉ thật của máy, Windows API là hàm C chạy thẳng trên ARM64, chỉ mã x86-64 của chương trình là phải dịch.

![Demo 3D của một EXE Windows, chạy trên bản ARM64](docs/anh/khoi-arm64.png)

**Tình trạng:** chạy đúng các EXE thử viết bằng C, C++ (mingw và kiểu MSVC), Go và Lua trên ARM64 mô phỏng (qemu): cửa sổ, chữ, hộp thoại, tiếng, mạng, tiến trình con, Vulkan, Direct3D 9, 11 và 12. Direct3D hiện còn cần DXVK và VKD3D-Proton đặt cạnh EXE; lớp Direct3D của riêng engine đang được viết. Chưa chạy trên điện thoại, chưa gắn vào app Vigil PC.

## Dùng thử

Cần Ubuntu 24.04 với `gcc gcc-aarch64-linux-gnu qemu-user mingw-w64`.

```
cd engine
make all arm64 guest
./build/vigil-run build/guest/hello.exe a "b c"
qemu-aarch64 -L /usr/aarch64-linux-gnu build/vigil-run-arm64 --stats build/guest/cpu.exe
make test
```

`vigil-run --check game.exe` liệt kê những hàm Windows mà EXE cần nhưng engine chưa có, không chạy EXE.

## Có gì trong kho

| Thư mục | Nội dung |
|---|---|
| `engine/` | Engine. Bản đồ các tệp ở đầu `engine/vg.h`, luật viết ở `engine/CONTRACT.md` |
| `engine/guest/` | Các EXE thử, viết bằng C, C++ và Go |
| `engine/tests/` | So từng lệnh với CPU thật, so bản dịch với bộ thông dịch, chạy mọi EXE thử |
| `android/` | Phần nối vào Android: màn hình, cảm ứng, tay cầm, tiếng. Chưa dựng thử bằng NDK |
| `core/` | Sổ khung, nhạc trưởng và nhịp trình: phần đồng bộ CPU với GPU |
| `tools/`, `sim/` | Công cụ đo, đếm độ phủ hàm Windows, mô hình khung hình |
| `docs/KE-HOACH-5.x.md` | Kế hoạch tổng, tám mốc |
| `docs/ke-hoach/` | Sáu chương chi tiết và mục lục mọi việc |
| `docs/do-phu/` | Từng hàm Windows còn thiếu, theo DLL |
| `docs/PLAN-v5.0-duet-Engine-Dong-Bo.md` | Nghiên cứu về đồng bộ bộ nhớ, CPU, GPU |
