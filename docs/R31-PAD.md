# R31 · Đối chiếu DirectInput 8 khi game tìm thiết bị

[Chương trình thử](../engine/guest/parity_pad.c) gọi `IDirectInput8W` bằng cùng tệp PE trên Windows và Vigil. Mẫu chỉ tra cứu thiết bị và thử mở một GUID không đăng ký. Mẫu không gọi `Acquire`, đọc phím, di chuyển con trỏ hay gửi lệnh rung. Không cần kết nối tay cầm. Mẫu yêu cầu chuột và bàn phím hệ thống như trên PC đối chứng.

## Kết quả Windows

Windows NT 10.0.22621, MSVC, ngày 30/12/2026. Cả x86 và x64 đều trả mã thoát 0 và in `parity_pad checks=184 failures=0`. Đây là số điều kiện đã kiểm tra, gồm cả số lần callback và kích thước cấu trúc, không phải số thiết bị.

| Lời gọi | Kết quả quan sát |
|---|---|
| `EnumDevices` với lớp 5 đến 16, loại 0x1D, 0x412 hoặc 0xFFFFFFFF | `DIERR_INVALIDPARAM` (0x80070057), không gọi callback |
| Thử từng bit cờ riêng lẻ trên lớp bàn phím | Chấp nhận các bit trong 0x00070101, từ chối các bit còn lại |
| Lọc bàn phím bằng `DIEDFL_FORCEFEEDBACK` | `DI_OK`, không gọi callback |
| `GetDeviceStatus` với chuột và bàn phím hệ thống | `DI_OK` |
| `GetDeviceStatus` với bốn GUID kiểu Em và Em2 | `DI_NOTATTACHED` (1) |
| `GetDeviceStatus` và `CreateDevice` với GUID lạ | `DIERR_DEVICENOTREG` (0x80040154), `CreateDevice` xóa con trỏ đầu ra |

Trong [nt_dinput.c](../engine/nt_dinput.c), DirectInput 8 kiểm tra lớp, loại và cờ trước khi gọi callback. Tra cứu trạng thái dùng cùng bảng GUID với thao tác mở thiết bị. Trong lần đo riêng khi PC không có tay cầm, `GUID_Joystick` trả 0x80040154. Vigil dùng kết quả đó khi không có tay cầm ở vị trí 0. Bài thử 184 điều kiện không kiểm tra trạng thái này vì nó phụ thuộc phần cứng. GUID riêng của tay cầm ảo đã rút vẫn trả `DI_NOTATTACHED`. Luật kiểm tra mới chỉ áp dụng cho bản 8.

## Dựng lại và kiểm tra

Trong Developer Command Prompt của từng kiến trúc, chạy từ thư mục chứa mã nguồn. Đặt `OUT` là thư mục lưu kết quả đã tạo trước.

```bat
cl /nologo /W4 /WX /O1 /GS- /Zl /utf-8 /Fo"%OUT%\parity_pad_%VSCMD_ARG_TGT_ARCH%.obj" /Fe"%OUT%\parity_pad_%VSCMD_ARG_TGT_ARCH%.exe" engine\guest\parity_pad.c /link /nodefaultlib /entry:mainCRTStartup /subsystem:console kernel32.lib dinput8.lib dxguid.lib
"%OUT%\parity_pad_%VSCMD_ARG_TGT_ARCH%.exe"
```

Tệp thử chỉ dùng API Windows và thư viện GUID của SDK. Khi chạy lại trên Vigil, kiểm tra cả dòng tổng kết và mã thoát của tệp PE. Mã 1 báo sai kết quả, mã 2 báo lỗi ghi đầu ra. Với thiết bị tùy chọn, callback yêu cầu dừng ngay lần đầu và có thể không được gọi. Phép thử này không đánh giá độ trễ, ánh xạ nút, trục, rung hay việc chuyển tiếp tay cầm thật.

Đã biên dịch riêng `nt_dinput.c` cho ARM64 Android API 28 bằng NDK 27.1 với `-Wall -Wextra -Werror`. Số liệu Windows ở trên không xác nhận kết quả trên Vivo.
