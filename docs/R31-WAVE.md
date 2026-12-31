# R31 · Đối chiếu waveOut trên Windows và Vigil

Dùng cùng tệp PE cho hai môi trường. Chương trình chỉ truy vấn, không mở luồng phát, không đổi âm lượng và không đợi đồng hồ. Hai tệp chỉ nhập hàm từ `KERNEL32.dll` và `WINMM.dll`.

## Mốc Windows 11

Máy đối chiếu chạy Windows 11 22H2, bản 22621.2428. Cả hai lần chạy đều trả về mã 0.

| Tệp | Dòng kết quả |
| --- | --- |
| `parity_wave_x86.exe` | `QA WAVE checks=1216 errors=0` |
| `parity_wave_x64.exe` | `QA WAVE checks=1216 errors=0` |

Lưu EXE, đầu ra `.txt` và bảng nhập `.imports` tại `D:\Vivo\docs\R1818\r31-675\win-parity\wave`. Nếu sai, chương trình in số dòng, mã thử, giá trị nhận được và giá trị mong đợi, rồi thoát với mã 1. Khi kiểm tra trên Vivo, đối chiếu cả dòng tổng kết và mã thoát. Hai dòng trong bảng chỉ ghi nhận kết quả trên Windows.

## Phạm vi

- 5 phép kiểm tra `waveOutOpen` với `WAVE_FORMAT_QUERY`. Mẫu PCM dùng stereo 44.100 Hz, 16 bit. Mã thiết bị sai trả về 2 và giữ nguyên ô chứa handle. Con trỏ định dạng NULL trả về 11, kể cả khi mã thiết bị cũng sai.
- 11 phép kiểm tra dùng handle giả định không hợp lệ `0x123456`. `waveOutGetPitch`, `waveOutSetPitch`, `waveOutGetPlaybackRate` và `waveOutGetID` trả về 5 khi có đủ tham số. Thiếu ô nhận pitch trả về 11. `waveOutGetVolume` và `waveOutMessage` chấp nhận cả mã thiết bị nên trả về 2. Kiểm tra cả việc giữ nguyên các ô đầu ra khi thất bại.
- 1.200 phép kiểm tra `waveOutGetErrorTextA/W` trên 40 mã (0–36, 64, 65537 và 0xffffffff). Độ dài bằng 0 trả về 0 kể cả với con trỏ NULL. Khi có chỗ ghi, NULL trả về 11. Các mã 0–20 và 32–35 có thông báo. Mã khác trả về 9 và chuỗi rỗng, trừ mã 21 với dung lượng đúng một ký tự trả về 0 và chuỗi rỗng trên máy đối chiếu. Kiểm tra vùng nhớ sau giới hạn và dấu NUL ở các dung lượng 1, 5 và 256.

Các thông báo trong Vigil dùng tiếng Anh. Bài thử kiểm tra việc có hay không có nội dung, không so khớp từng chữ của bản địa hóa. Bài thử không đánh giá phần cứng, hỗ trợ định dạng của thiết bị thật, phát âm thanh, callback hay độ trễ.

## Dựng lại

Sao chép `engine/guest/parity_wave.c` vào thư mục đầu ra. Mở Developer Command Prompt của MSVC cho x86 rồi cho x64 trong thư mục đó. Trong mỗi cửa sổ chạy lệnh tương ứng.

```bat
cl /nologo /utf-8 /W4 /WX /O1 /GS- /Foparity_wave_x86.obj /Feparity_wave_x86.exe parity_wave.c kernel32.lib winmm.lib /link /subsystem:console /incremental:no /entry:start /nodefaultlib
cl /nologo /utf-8 /W4 /WX /O1 /GS- /Foparity_wave_x64.obj /Feparity_wave_x64.exe parity_wave.c kernel32.lib winmm.lib /link /subsystem:console /incremental:no /entry:start /nodefaultlib
```

Đã dịch riêng `engine/nt_snd.c` bằng Clang của NDK 27.1.12297006 với `-std=gnu11 -O2 -Wall -Wextra -Werror` trên hai đích `aarch64-linux-android28` và `x86_64-linux-android28`. Bước này kiểm tra biên dịch. Cần chạy lại cùng các tệp PE trong bản Vigil có chứa thay đổi để xác nhận kết quả thực thi.

