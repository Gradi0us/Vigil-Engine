# PLAN-v1-windows-lite-arm-astra

**Created**: 2026-12-26
**Last Updated**: 2026-12-26: thêm gói A11, đối chiếu từng dòng với Windows thật
**Research Target**: "Windows Lite ARM": một máy Windows gọn, chỉ để chơi game, chạy trên Vigil Engine trong điện thoại ARM64
**Mode**: Planning · **Level**: L3-Analyze · **Type**: PLAN · **Language**: vi
**Context**: `CON-THIEU.md`, `../engine/CONTRACT.md`, `PLAN-v1-vigil-desktop-one-windows-pc.md`, `do-phu/*.md`
**Status**: Sẵn sàng giao việc
**Researcher**: Claude (deep-research)

---

## Key Findings

| # | Finding | Chi tiết | Bằng chứng | Độ tin cậy |
|---|---|---|---|---|
| 1 | **Game đang có không thiếu hàm nhập nào** | 62 tệp EXE, DLL (The Witcher 3 bản DX11 và DX12, OpenTTD, SQLite, Lua, zstd) nhập 1.175 hàm Windows khác nhau, thiếu 0 | Đo bằng `tools/goi_game.py` ngày 26/12/2026 | CAO cho các tệp này; chưa đại diện mọi game |
| 2 | **51 hàm có tên nhưng chỉ trả một số cố định** | Gồm bộ nhớ tạm, cấu hình màn hình, IME, MIDI, WebSocket, nhật ký sự kiện. Một phần trả hằng là đúng | Cùng phép đo | CAO |
| 3 | **Làm đủ 100% Windows API là sai mục tiêu** | Nghiên cứu Loupe: có trường hợp chỉ 20% lời gọi hệ thống tìm thấy bằng phân tích tĩnh là phải làm thật | arXiv 2309.15996 (đo trên Linux, không phải Windows) | TRUNG BÌNH |
| 4 | **Kiến trúc hiện tại đã đúng hướng "ARM"** | Mã game được dịch, còn thư viện Windows là mã ARM64 gốc. Windows 11 ARM cũng cho mã hệ thống chạy tốc độ gốc khi app x64 gọi | Microsoft Learn, Arm64EC | CAO |
| 5 | **Windows ARM thật cũng không chạy driver x64** | Bộ giả lập của Microsoft chỉ nhận mã người dùng. Phần trong nhân phải là bản Arm64 | Microsoft Learn, x86 emulation | CAO |
| 6 | **Ba nhánh Codex đã viết xong nhưng chưa ai chạy** | 32 bit; COM, MSI, dịch vụ; Direct3D. Cộng một nhánh driver làm dở | `KET-QUA.md` của từng nhánh | CAO |

**Kết luận:** việc đáng làm nhất không phải viết thêm hàng nghìn hàm. Thứ tự đúng là: ghép và chạy thật phần đã viết, bắt engine tự ghi lại thứ game cần lúc chạy, rồi bổ sung theo danh sách đó.

> **Tin mới:** Wine 11.0 ra ngày 13/01/2026, hoàn tất WoW64 kiểu mới (chạy EXE 32 bit trên lõi 64 bit) và dùng NTSYNC của nhân Linux. Proton 11 Beta đã thử bản ARM kèm FEX. Vigil đã có hướng tương đương cho cả hai, không cần đổi kiến trúc.

---

## Table of Contents

1. [Mục tiêu và ranh giới](#1-mục-tiêu-và-ranh-giới)
2. [Kiến trúc](#2-kiến-trúc)
3. [Windows Lite gồm gì, bỏ gì](#3-windows-lite-gồm-gì-bỏ-gì)
4. [Lật ngược giả định](#4-lật-ngược-giả-định)
5. [Luật cho Astra](#5-luật-cho-astra)
6. [Các gói việc](#6-các-gói-việc)
7. [Thứ tự và đợt](#7-thứ-tự-và-đợt)
8. [Vòng làm việc và đổi tài khoản](#8-vòng-làm-việc-và-đổi-tài-khoản)
9. [Rủi ro](#9-rủi-ro)
10. [Góc nhìn](#10-góc-nhìn)
11. [Tổng hợp](#11-tổng-hợp)

---

## 1. Mục tiêu và ranh giới

**Mục tiêu:** cài và mở được phần lớn game PC không có chống gian lận mức nhân, trong một màn hình Windows duy nhất, trên mọi điện thoại ARM64.

| Thước đo | Cách đo | Đích |
|---|---|---|
| Hàm game nhập còn thiếu | `tools/goi_game.py` | 0 với mọi game đưa vào |
| Hàm game tìm lúc chạy mà không có | Nhật ký của gói A5 | 0, trừ mục đã xét và ghi lý do |
| Bộ thử của engine | `tests/run.sh`, x64 và ARM64 | Không có lỗi mới |
| Phần mềm miễn phí thật | Gói A6 | Mỗi thể loại ít nhất một chương trình chơi được |
| FPS và RAM của game đang chạy | Claude đo trên điện thoại | Không kém trước |

**Không làm:** vượt, giả hoặc tắt chống gian lận; giả chữ ký; bẻ khoá; giảm chất lượng hình; sửa riêng cho một game hay một máy.

**Genshin Impact:** thư viện bảo vệ của nó tự đóng game sau khoảng 3 giây, và nó đi kèm driver nhân `HoYoKProtect.sys`. Kế hoạch này không làm Genshin chạy được. Đường hợp lệ là bản Android chính thức.

## 2. Kiến trúc

```
WINDOWS LITE ARM
┌───────────────────────────────────────────────────────────────┐
│ Game x64 / x86 (EXE + DLL)          translated by Vigil Forge │
├──────────────────────────── API call ─────────────────────────┤
│ Windows libraries = native ARM64 code inside the engine       │
│  Core      kernel32 ntdll advapi32 ucrtbase msvcp140*         │
│  Desktop   user32 gdi32 comctl32 comdlg32 shell32 imm32       │
│  Graphics  d3d8..12 dxgi d2d1 dwrite opengl32 vulkan          │
│  Media     xaudio2 mmdevapi dsound mfplat winmm               │
│  Input     xinput dinput8 hid rawinput                        │
│  Network   ws2_32 winhttp wininet crypt32 bcrypt              │
│  Install   msi services registry COM                          │
├───────────────────────────────────────────────────────────────┤
│ Driver host (separate process, off by default)                │
├───────────────────────────────────────────────────────────────┤
│ Android: Vulkan · AAudio · files · touch · gamepad            │
└───────────────────────────────────────────────────────────────┘
 * msvcp140 is prebuilt x64 code, so it is translated like the game
```

Một lời gọi đi: `game → bộ dịch → bảng Api → hàm ARM64 → Android`. Hàm không có thì rơi vào nhánh báo thiếu, và gói A5 ghi lại đúng chỗ đó.

## 3. Windows Lite gồm gì, bỏ gì

| Nhóm | Giữ | Bỏ, chỉ trả lỗi đúng kiểu Windows |
|---|---|---|
| Lõi | Tệp, bộ nhớ, luồng, đồng bộ, ngoại lệ, registry | Kiểm toán bảo mật, EFS, bộ đếm hiệu năng, cụm máy chủ |
| Màn hình | Cửa sổ, hộp thoại, chuột, phím, bộ nhớ tạm, IME cơ bản | Máy in, máy quét, trợ năng nâng cao |
| COM | Trong tiến trình, giữa tiến trình cơ bản, typelib | DCOM qua mạng |
| Mạng | TCP, UDP, HTTPS, WebSocket | Active Directory, quản trị mạng |
| Cài đặt | MSI, dịch vụ, lối tắt, gỡ cài | Windows Update, Store, driver phần cứng |
| .NET | Bản mới tự kèm bộ chạy | Bộ .NET Framework cũ, xét sau |

Đếm theo cả Windows thì còn rất nhiều tên thiếu: `ntdll` 1.392, `setupapi` 749, `gdi32` 620, `rpcrt4` 558. Đừng làm theo số này. Chỉ làm khi có chương trình thật gọi tới.

## 4. Lật ngược giả định

1. *"Càng nhiều hàm càng chạy nhiều game"* → Các game đã đo thiếu 0 hàm nhập mà vẫn từng treo và chậm. Lỗi thật nằm ở hành vi: The Witcher 3 treo khi tải vì lô lệnh GPU quá dài, sửa bằng cách chia nhỏ (`209da13`). → **Kiểm đúng hành vi trước khi thêm tên.**
2. *"Làm driver .sys thì game có chống gian lận sẽ chạy"* → Windows ARM thật cũng không nạp driver x64. → **Driver chỉ phục vụ phần mềm thường, đứng cuối hàng.**
3. *"Mã viết xong là xong"* → Ba nhánh có hàng nghìn dòng, cả ba tự ghi "chưa chạy". → **Chưa chạy trên hai bản x64 và ARM64 thì coi như chưa xong.**

## 5. Luật cho Astra

1. Chỉ ghi trong thư mục của gói. Không chạy lệnh git nào làm đổi kho (`commit`, `push`, `checkout`, `stash`, `reset`). Claude ghép.
2. Không sửa `engine/vg.h`, `engine/nt.h`.
3. C11 GNU, sạch cảnh báo với `-O2 -Wall -Wextra`, chỉ libc, libm, pthread. Tên bằng tiếng Anh, chú thích ngắn bằng tiếng Việt.
4. **Không chép mã** từ Wine, ReactOS, DXVK, VKD3D, Box64, FEX, Mesa. Chỉ viết từ tài liệu công khai của Microsoft, Khronos, Intel, Arm. Danh sách tên hàm thì được tham khảo.
5. Hàm chưa làm được phải trả đúng mã lỗi Windows và ghi nhật ký. Không giả vờ thành công.
6. Mỗi lỗi sửa kèm một phép thử: sai trên mã cũ, đúng trên mã mới, chạy ở `x64` và `arm64`.
7. Thay đổi về tốc độ hoặc RAM có công tắc riêng trong `engine/toi_uu.h`, chưa đo thì mặc định tắt.
8. Không nhận dạng tên game hay tên máy. Chỉ hỏi khả năng lúc chạy.
9. Cứ xong một bước thì cập nhật `KET-QUA.md`: đã làm gì, tệp nào, còn gì, giới hạn. Người sau đọc tệp này để làm tiếp.
10. Không chạy được thì ghi "chưa chạy". Không ghi "đạt" khi chưa có kết quả thật.

## 6. Các gói việc

### A1. 32 bit (`D:\Vivo\ve-w32`)
- **Làm:** ghép với `main`, sửa cho tới khi dịch và chạy được: `msvcp140` 32 bit, ngoại lệ C++ x86, `sys` `dxgi` `sec` `net` 32 bit, Direct2D và DirectWrite 32 bit.
- **Đạt khi:** `PHAN="w32 3d"` không có lỗi mới; `w32_cpp` và `w32_eh` đạt trên cả hai bản.

### A2. COM, MSI, dịch vụ (`D:\Vivo\ve-com`)
- **Làm:** ghép, chạy, sửa. Typelib, moniker, RPC nội bộ, PropertySheet, dịch vụ tự chạy theo phụ thuộc.
- **Đạt khi:** `PHAN=exe` không có lỗi mới; cài, sửa và gỡ được một gói `.msi` miễn phí thật, không để lại rác.

### A3. Direct3D (`D:\Vivo\ve-dx`)
- **Làm:** ghép, chạy, sửa. GDeflate cho DirectStorage, effect `.fxo`, `ProcessVertices` có đèn, `SetResourceMinLOD`, class linkage, ExecuteIndirect trong query.
- **Đạt khi:** `PHAN="3d arm3d"` không có lỗi mới. Phần cần GPU thật để Claude chạy trên điện thoại.

### A4. Thiết bị và driver (`D:\Vivo\ve-driver`)
- **Làm:** hoàn tất phần dở: tiến trình chạy driver riêng, `ntoskrnl` nhỏ, KMDF đơn giản. Mặc định tắt.
- **Cấm:** driver chống gian lận, giả chữ ký, giả phần cứng.
- **Đạt khi:** `thietbi`, `driver`, `kmdf` đạt; driver mẫu hỏng thì chương trình gọi nó vẫn sống; có `docs/DRIVER-TINH-TRANG.md`.

### A5. Sổ ghi thứ còn thiếu lúc chạy
- **Vì sao:** `goi_game.py` không thấy hàm game tự tìm bằng `GetProcAddress`, lớp COM, hay hàm có tên nhưng trả hằng.
- **Làm:** mỗi lần chạy, ghi một dòng cho mỗi thứ khác nhau: hàm không có, CLSID hoặc IID không có, IOCTL lạ, hàm trả hằng đã được gọi, kèm số lần và tên DLL gọi. Ghi ra `thieu.txt` cạnh nhật ký. Thêm `tools/thieu.py` gộp nhiều lần chạy thành bảng xếp hạng. Có công tắc, tắt thì không tốn gì trên đường nóng.
- **Đạt khi:** EXE thử gọi 5 thứ thiếu thì sổ ghi đúng 5 dòng; tốc độ `cpu` không đổi khi tắt.

### A6. Bộ phần mềm miễn phí thật
- **Làm:** danh sách `tools/kho-thu.json` gồm tên, trang gốc, mã băm, lệnh cài im lặng, dấu hiệu chạy đúng. Chỉ phần mềm miễn phí tải từ trang gốc. Phủ: SDL2, Unity, Godot, Unreal, Java, .NET, 32 bit cũ, OpenGL, MSI, NSIS, Inno. Kèm chương trình chạy từng cái, chụp khung hình, báo đạt hay hỏng.
- **Đạt khi:** chạy lại được bằng một lệnh; mỗi thể loại có một kết quả và lý do hỏng. Tệp tải về không bao giờ vào git.

### A7. Hàm đang trả hằng số
- **Làm:** xét từng hàm trong 51 hàm. Trả hằng đúng theo tài liệu thì ghi lý do ngay cạnh mã. Sai thì làm thật. Ưu tiên: bộ nhớ tạm, `QueryDisplayConfig`, `XInputGetState` của `xinput9_1_0`, WebSocket của WinHTTP, IME.
- **Đạt khi:** `goi_game.py` báo hằng chỉ còn mục có lý do.

### A8. Dấu hiệu của một máy Windows thật
- **Làm:** thứ bộ cài và game hay hỏi: phiên bản Windows thống nhất ở mọi hàm, khoá registry của Visual C++ Redistributable và DirectX **chỉ khi engine thật sự có thư viện đó**, thư mục đặc biệt, biến môi trường, `C:\Windows\System32` có tệp giữ chỗ, danh sách phông, ngôn ngữ, múi giờ.
- **Đạt khi:** phép thử `maywin` so các nguồn với nhau và không có mâu thuẫn; bộ cài Visual C++ miễn phí của Microsoft chạy hết.

### A9. .NET mới
- **Làm:** chạy bản console tự kèm bộ chạy, rồi WinForms. Bổ sung đúng hàm sổ A5 báo.
- **Dừng:** ba lượt mà console chưa chạy thì hoãn và ghi lý do.

### A10. Gọn và nhẹ
- **Làm:** đo RAM và thời gian mở của từng thư viện khi chưa dùng; thư viện nào khởi động sớm vô ích thì để tới lần gọi đầu. Mỗi thay đổi một công tắc.
- **Đạt khi:** có bảng trước và sau; `hello.exe` mở nhanh hơn hoặc bằng, RAM thấp hơn; không có lỗi mới.

### A11. Giống Windows thật, đo được từng dòng

**Mục tiêu**: thay câu hỏi "đã giống Windows chưa" bằng một con số chỉ được giảm. Đáp án lấy từ Windows 11 thật trên máy tính của chủ dự án, không lấy từ trí nhớ hay từ mã của dự án khác. Wine cũng dựa vào Windows thật để biết bài thử của mình đúng hay sai.

| Tầng | So cái gì | Đáp án | Tình trạng |
|---|---|---|---|
| T1 Hành vi | Giá trị trả về, mã lỗi, đầu ra của từng lệnh gọi, nhất là các ca lỗi | `engine/tests/that/windows.txt`, ghi bởi `tools/so_that.py ghi` | **Đang chạy**: lượt đầu 747 dòng lệch 136, nay 1.029 dòng |
| T2 Có mặt | Tên hàm mỗi DLL cung cấp | Bảng xuất của 57 DLL thật trong System32 (`tools/xuat_that.py`), chỉ đọc tên | **Đang có 13.568 / 19.257 hàm (70%)**. Không nhắm 100%: nhiều hàm chỉ Windows tự gọi. Thứ tự làm theo sổ A5 và `goi_game.py` |
| T3 Chữ ký | Số byte tham số của hàm 32 bit (sai một chữ là lệch ngăn xếp) | Tên `@N` trong thư viện nhập i686 của mingw-w64 (`tools/so_byte32.py`) | **25.696 khớp, 0 lệch**, đã nằm trong bộ kiểm. Cỡ và vị trí trường của struct: chưa làm |
| T4 Hình | Cùng cảnh D3D9/11/12, so từng điểm ảnh | WARP (bộ vẽ bằng CPU của Microsoft) trên Windows thật | Chưa làm |
| T5 Chương trình thật | Cùng phần mềm miễn phí, cùng thao tác, so đầu ra | Bộ A6 chạy ở hai nơi | Sau A6 |

**Cách làm mỗi vòng**: viết thêm dòng sự thật → ghi đáp án trên Windows → chạy engine → sửa → hạ trần `TRAN` trong `engine/tests/run.sh`. Trần không bao giờ được nâng để cho qua; dòng không nên theo thì ghi vào `biet.txt` kèm lý do.

**An toàn cho máy tính ghi đáp án**: `that.c` chỉ đọc. Không ghi tệp hay registry, không hiện cửa sổ, không in tên người dùng, đường dẫn riêng, giờ hay địa chỉ. Bài thử có ghi (`sys`, `files`, `msi`, `driver`) không chạy trên máy này.

**Điều học được ở lượt đầu**: bài thử tự chấm có thể sai mà không ai biết. `threads.c` đòi hẹn giờ độ phân giải cao gọi lại bằng APC, còn Windows thật trả lỗi 87. Vì vậy hành vi mới phải có dòng trong T1 trước khi viết mã.

**Giới hạn phải nói rõ**: "giống hoàn toàn" không đạt được bằng cách này. Mã nhân Windows, driver chống gian lận và phần cứng thật vẫn nằm ngoài. T1 chỉ chứng minh cho những lệnh đã được hỏi.

**Chia việc**: A11.1 (handle, đồng bộ, luồng, bộ nhớ, DLL, nt) ở `ve-that1`; A11.2 (tệp, registry, chữ, cửa sổ, vẽ, mạng) ở `ve-that2`; sau đó T3, rồi T4.

### Phần của Claude, không giao
Ghép và đẩy git, thử trên điện thoại, FPS và nhiệt, giao diện, bộ dịch CPU.

## 7. Thứ tự và đợt

Điểm = Tầm phủ (trên 10) × Tác động (1–5) × Tin cậy ÷ Công (1–10). Điểm do tác giả chấm để xếp thứ tự, không phải số đo.

| Gói | Phủ | Tác động | Tin cậy | Công | Điểm |
|---|---|---|---|---|---|
| A5 Sổ thiếu | 10 | 5 | 90% | 2 | 22,5 |
| A3 Direct3D | 9 | 4 | 70% | 3 | 8,4 |
| A8 Máy Windows thật | 7 | 3 | 80% | 2 | 8,4 |
| A6 Bộ phần mềm thật | 10 | 4 | 80% | 4 | 8,0 |
| A1 32 bit | 6 | 4 | 70% | 3 | 5,6 |
| A7 Hàm hằng | 6 | 2 | 90% | 2 | 5,4 |
| A2 COM, MSI | 5 | 3 | 70% | 3 | 3,5 |
| A10 Gọn nhẹ | 10 | 2 | 60% | 4 | 3,0 |
| A9 .NET | 4 | 4 | 50% | 5 | 1,6 |
| A4 Driver | 1 | 2 | 50% | 4 | 0,3 |

A1 tới A4 vẫn đi cùng đợt đầu vì mã đã viết, để lâu thì càng khó ghép.

```
Wave 1   A5 ─┐
         A3 ─┼─ merge ─► phone check
         A1 ─┘
Wave 2   A2 ─┐
         A4 ─┼─ merge ─► phone check
         A8 ─┘
Wave 3   A6 ─► list from A5 ─► A7 + A10
Wave 4   A9, and whatever the A5 list ranks highest
```

Tối đa ba Astra cùng lúc, để không quá tải máy tính và không cạn quota giữa chừng.

## 8. Vòng làm việc và đổi tài khoản

```
Claude writes VIEC.md ─► Astra codes ─► KET-QUA.md
      ▲                                     │
      │                          Claude runs tests in Docker
      │                                     │
      ├──── LOI.md (real errors) ◄── fail ──┤
      │                                    pass
      └──── next package ◄── merge, push ◄──┘
```

- Astra không chạy được Docker trong vùng cách ly của nó. Claude chạy thử rồi đưa lỗi thật vào `LOI.md`.
- Hai vòng `LOI.md` mà vẫn hỏng ở hai chỗ khác nhau: dừng, Claude xem lại cách làm.
- Codex báo hết quota: `vigil-rotate.cmd rotate` **một lần**. Kết quả `switched` thì mở lại đúng gói đó, Astra đọc `KET-QUA.md` và làm tiếp. Kết quả khác thì dừng và báo chủ dự án.

## 9. Rủi ro

| Rủi ro | Dấu hiệu | Cách xử lý |
|---|---|---|
| Hai gói sửa cùng tệp (`toi_uu.h`, `tests/run.sh`, `Makefile`) | Đụng khi ghép | Mỗi gói thêm dòng ở khối riêng, ghép từng gói một |
| Astra báo đạt khi chưa chạy | `KET-QUA.md` không có kết quả thật | Claude luôn tự chạy lại |
| Sửa cho game này hỏng game kia | Lỗi mới trong A6 | Chạy A6 trước mỗi lần đẩy lên `main` |
| Vô tình chép mã | Đoạn giống dự án khác | Đọc lại diff, nghi thì viết lại |
| Hết quota cả loạt tài khoản | `rotate` không trả `switched` | Dừng, báo chủ dự án |

## 10. Góc nhìn

| Ai | Lo gì | Kết luận |
|---|---|---|
| Người chơi | Game có mở được không, vì sao không | A5 và A6 trả lời bằng số liệu; app đã báo lý do game tự đóng |
| Kỹ thuật | Mã phình, khó ghép | Bổ sung theo nhu cầu thật, ghép sớm |
| Bảo mật | EXE lạ, driver lạ | Driver ở tiến trình riêng, mặc định tắt |
| Pháp lý | Bản quyền mã và phần mềm | Không chép mã, không kèm tệp của Microsoft, chỉ dùng phần mềm miễn phí để thử |

**Tổng hợp:** bốn bên cùng cần một thứ: biết chính xác chương trình thật thiếu gì. Vì vậy A5 đứng đầu.

## 11. Tổng hợp

```
        real programs (A6) ──run──► missing log (A5)
              ▲                          │ ranks
              │                          ▼
   verify again│          constants (A7) · Windows facts (A8)
              │           .NET (A9) · 32-bit (A1) · COM/MSI (A2)
              │           Direct3D (A3) · drivers (A4, last)
              │                          │
              └──── merge + phone ◄──────┘
                          │
                          ▼
              smaller, faster start (A10)
                          │
                          ▼
             WINDOWS LITE ARM: one desktop, many games
```

---

## Sources & References

### Source 1: Local
| File | Dùng để |
|---|---|
| `tools/goi_game.py` | Phép đo ở Finding 1 và 2 |
| `docs/do-phu/*.md` | Số hàm thiếu theo từng DLL |
| `docs/CON-THIEU.md` | Danh sách phần thiếu |
| `KET-QUA.md` ở `ve-w32`, `ve-com`, `ve-dx` | Tình trạng ba nhánh |

### Source 2: Live System
Danh sách tệp game đọc trên điện thoại thử qua ADB. `eldenring.exe` đã đo ở lượt đầu: không có hàm nhập nào bị báo thiếu.

### Source 3: External
| # | Nguồn | URL |
|---|---|---|
| 1 | Wine 11.0, thông báo phát hành | https://raw.githubusercontent.com/wine-mirror/wine/wine-11.0/ANNOUNCE.md |
| 2 | Microsoft Learn, Arm64EC | https://learn.microsoft.com/en-us/windows/arm/arm64ec |
| 3 | Microsoft Learn, x86 emulation on Arm | https://learn.microsoft.com/en-us/windows/arm/apps-on-arm-x86-emulation |
| 4 | Loupe (2023), arXiv 2309.15996 | https://arxiv.org/abs/2309.15996 |
| 5 | Tsai và cộng sự (2016), A Study of Modern Linux API Usage and Compatibility, EuroSys | https://oscarlab.github.io/api-compat-study |
| 6 | Microsoft Learn, Windows umbrella libraries | https://learn.microsoft.com/en-us/windows/win32/apiindex/windows-umbrella-libraries |
| 7 | Notebookcheck, Proton 11 ARM Beta | https://www.notebookcheck.net/Valve-s-new-Proton-11-ARM-beta-gets-Hollow-Knight-Silksong-running-past-100-FPS-on-the-Ayn-Odin-2-Portal.1278003.0.html |
| 8 | Wine wiki (bản sao), Conformance Tests: bài thử phải chạy trên Windows để biết đúng | https://forge.fsky.io/brunodev85/wine/wiki/Conformance-Tests |
| 9 | Microsoft, win32metadata | https://github.com/microsoft/win32metadata |

Lược bỏ so với khuôn L3: câu trích của người nổi tiếng và thang trưởng thành theo cỡ công ty, vì không giúp người làm việc.

## Document Lineage

| Version | Document | Focus | Status |
|---|---|---|---|
| v1 | PLAN-v1-windows-lite-arm-astra.md | Gói việc cho Astra | ✅ Current |

## Related Documents

| Document | Quan hệ |
|---|---|
| PLAN-v1-vigil-desktop-one-windows-pc.md | Kế hoạch giao diện và nền; mục phân công ở đó được thay bằng mục 6 và 7 ở đây |
| CON-THIEU.md | Nguồn việc |
