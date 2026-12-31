# R31 · Đối chiếu GLU trên Windows và Vigil

`engine/nt_gl.c` bổ sung năm hàm xuất của `glu32.dll`. `gluProject`, `gluUnProject` và `gluGetString` hoạt động khi chưa có ngữ cảnh WGL. `gluLookAt` và `gluPickMatrix` nhân bên phải ma trận hiện hành và dùng cơ chế display list của OpenGL trong Vigil.

## Mốc Windows

Windows 11 22H2, bản 22621.2428. Cả `parity_glu_x86.exe` và `parity_glu_x64.exe` trả về mã 0 và cùng in hai dòng sau.

```text
QA GLU math checks=21 errors=0
QA GLU checks=34 errors=0
```

EXE, kết quả `.txt`, bảng nhập `.imports` và tệp đối tượng ở `D:\Vivo\docs\R1818\r31-675\win-parity\glu`. Dùng chính hai tệp PE này với bản Vigil chứa thay đổi trên Vivo. So cả hai dòng và mã thoát. Dòng cuối tính cả 21 phép kiểm tra đầu. Nếu có lỗi, chương trình in `ERR glu`, tên phép thử và chỉ số phần tử đầu tiên sai khi so ma trận, rồi thoát với mã 1. Nếu chỉ có dòng đầu, cần kiểm tra bước tạo ngữ cảnh WGL và phần thực thi OpenGL.

## Phạm vi đối chiếu

- Chương trình nạp `glu32.dll` qua `LoadLibraryA` và tra từng hàm bằng `GetProcAddress`. Các DLL nhập tĩnh là `KERNEL32`, `USER32`, `GDI32` và `OPENGL32`.
- `GLU_VERSION` trên Windows là `1.2.2.0 Microsoft Corporation`. Vigil trả về `1.2.2.0 Vigil`. Phép thử so phần số và kiểm tra độ ổn định của địa chỉ. `GLU_EXTENSIONS` trả chuỗi rỗng. Tên không hợp lệ trả NULL.
- Phép chiếu dùng số thực 64 bit, thứ tự cột OpenGL và viewport `(-13, 7, 800, 480)`. Mẫu phối cảnh đưa `(2.5, 1, 1)` đến `(587, 337, 0.9375)`. Phép chiếu ngược dùng trực tiếp giá trị kỳ vọng, với sai số tối đa `1e-11` ở mẫu này. Các mẫu khác kiểm tra tọa độ ngoài khung, tịnh tiến lớn giữ phần lẻ và w âm. Khi w bằng 0 hoặc ma trận cần đảo bị suy biến, hàm trả 0 và giữ nguyên ba ô đầu ra.
- Phần WGL dùng một cửa sổ ẩn 64 × 64, không vẽ hay đổi bộ đệm. `glGetDoublev` đọc lại 16 phần tử với sai số tối đa `1e-5` trên mỗi phần tử. Các phép kiểm tra bao gồm camera với hướng lên không vuông góc, điểm nhìn trùng mắt, vùng chọn lệch tâm, kích thước không dương, tách riêng hai ngăn xếp và khôi phục sau `glPopMatrix`. Display list phải lưu giá trị viewport tại lúc biên dịch dù chương trình sửa mảng trước lúc gọi lại.

Bảng chữ ký x86 trong `nt_wow_tab.c` đã có các tham số double và con trỏ. `nt_wow_ex.c` đã có đường sao chép chuỗi về vùng địa chỉ 32 bit. Không cần sửa hai tệp này.

## Dựng lại

Từ thư mục gốc dự án, đặt `OUT` trỏ đến thư mục đầu ra có sẵn. Chạy từng lệnh trong Developer Command Prompt của MSVC tương ứng với kiến trúc.

```bat
set "OUT=D:\Vivo\docs\R1818\r31-675\win-parity\glu"
cl /nologo /W4 /WX /utf-8 /O1 /Oi /GS- engine\guest\parity_glu.c /Fo"%OUT%\parity_glu_x86.obj" /Fe"%OUT%\parity_glu_x86.exe" kernel32.lib user32.lib gdi32.lib opengl32.lib /link /NODEFAULTLIB /ENTRY:start /SUBSYSTEM:CONSOLE /INCREMENTAL:NO
cl /nologo /W4 /WX /utf-8 /O1 /Oi /GS- engine\guest\parity_glu.c /Fo"%OUT%\parity_glu_x64.obj" /Fe"%OUT%\parity_glu_x64.exe" kernel32.lib user32.lib gdi32.lib opengl32.lib /link /NODEFAULTLIB /ENTRY:start /SUBSYSTEM:CONSOLE /INCREMENTAL:NO
```

Đã dịch riêng `engine/nt_gl.c` bằng Clang của NDK 27.1.12297006 cho `aarch64-linux-android29` và `x86_64-linux-android29` với `-std=gnu11 -O2 -Wall -Wextra -Werror -ffp-contract=off -fno-strict-aliasing`. Đây là kiểm tra biên dịch. Kết quả thực thi phía trên chỉ ghi nhận Windows. Phép thử chưa đánh giá đầu ra điểm ảnh hoặc các chức năng GLU khác.
