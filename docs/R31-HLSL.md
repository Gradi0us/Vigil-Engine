# R31 · Đối chiếu D3D10PreprocessShader

Cả `d3d10.dll` và `d3d10_1.dll` nay dùng bộ tiền xử lý HLSL của Vigil qua [SHADER10](../engine/nt_shader10.h) và [a_preprocess](../engine/nt_d3dc.c). Chữ ký trong `d3d10shader.h` của Windows SDK 10.0.26100.0 có bảy tham số. [Bộ sinh bảng WOW](../tools/gen_wow.py) dùng cùng chữ ký với `D3DPreprocess` để chuyển mảng macro, giao diện `ID3DInclude` và hai con trỏ nhận `ID3D10Blob` của mã x86. Chuỗi dài thêm sáu byte nên các vị trí phía sau trong `wow_sig_at` tăng sáu. Đã kiểm tra đủ 32.441 vị trí và chỉ một chữ ký thay đổi.

## Kết quả Windows ngày 30/12/2026

[Chương trình thử](../engine/guest/parity_hlsl.c) nạp từng DLL bằng `LoadLibraryA` và tìm hàm bằng `GetProcAddress`. Hai tệp PE chỉ nhập trực tiếp từ `KERNEL32.dll`. Trên máy đối chứng dùng `d3d10.dll` 10.0.22621.1, cả x86 và x64 đều thoát với mã 0 và in cùng kết quả.

```text
d3d10.dll no_handler mentions_file=0
d3d10_1.dll no_handler mentions_file=0
QA HLSL checks=70 errors=0
```

Mỗi DLL chạy năm trường hợp.

| Đầu vào | Kết quả Windows |
|---|---|
| Hai macro từ ứng dụng, nhánh `#if` và macro hàm trong tệp ảo | `S_OK`, mở và đóng đúng một lần, thân hàm trả về `float4(11,3,5,7)` |
| Giới hạn số byte trước một dòng `#error`, bỏ qua đầu ra thông báo | `S_OK`, chỉ xử lý phần nguồn trong giới hạn |
| Thiếu bộ xử lý `#include` | `E_FAIL`, thông báo ghi tên nguồn chính và cho biết thiếu bộ xử lý |
| `Open` trả về `E_FAIL` | `E_FAIL`, không gọi `Close`, thông báo có `X1507` và tên tệp thiếu |
| `#error deliberate_stop` | `E_FAIL`, thông báo chứa `deliberate_stop` |

Bài thử kiểm tra nội dung và giải phóng các blob. Khi thất bại, đầu ra mã nguồn phải rỗng và thông báo phải ghi tên nguồn chính. Khoảng trắng, các dòng `#line` và toàn văn thông báo có thể khác. Hai dòng `mentions_file` ghi riêng việc thông báo có nêu tên tệp thiếu khi không truyền bộ xử lý. Theo mã hiện tại, Vigil dùng `X1507` và nêu tên tệp cả trong trường hợp này, nên dự kiến in `1`. Cần đối chiếu cả hai dòng khi chạy trên Vivo. 70 điều kiện không bao gồm khác biệt này.

Kiểm tra cú pháp bằng Clang của Android NDK 27.1 cho `aarch64` và `x86_64` đã đạt. Kết quả chạy ở trên chỉ đo trên Windows. Bài thử không tạo thiết bị, biên dịch DXBC hay đo hiệu năng GPU.

## Dựng lại

Từ thư mục gốc, dùng Developer Command Prompt của MSVC cho x86 rồi x64. Đặt `OUT` trỏ tới thư mục đã tạo để lưu tệp.

```bat
cl /nologo /TC /O1 /W4 /WX /external:anglebrackets /external:W0 /GS- /Zl /utf-8 /Fo"%OUT%\parity_hlsl_%VSCMD_ARG_TGT_ARCH%.obj" /Fe"%OUT%\parity_hlsl_%VSCMD_ARG_TGT_ARCH%.exe" engine\guest\parity_hlsl.c /link /nodefaultlib /entry:start /subsystem:console kernel32.lib
"%OUT%\parity_hlsl_%VSCMD_ARG_TGT_ARCH%.exe"
```

Mã thoát 1 báo sai ít nhất một điều kiện. Mã 2 báo lỗi ghi kết quả. Khi chạy trên Vigil, dùng lại hai tệp PE đã đo trên Windows.
