# Kế hoạch viết hoàn chỉnh Vigil Engine 5.x

Bản tổng. Chi tiết từng việc nằm ở sáu chương trong `docs/ke-hoach/`, tất cả có mã, cỡ, thứ tự và điều kiện đạt. Danh sách đủ mọi việc: [MUC-LUC.md](ke-hoach/MUC-LUC.md). Danh sách từng hàm Windows còn thiếu: [do-phu/](do-phu/).

Đích: mở một EXE Windows x64 trên điện thoại Android ARM64 mà không cần Wine hay Box64, chạy đúng, và cuối cùng nhanh hơn bản Wine cộng Box64 mà Vigil PC đang dùng.

## 1. Đang ở đâu

Cập nhật 24/12/2026 sau vòng viết thứ sáu, khoảng 136.000 dòng C. Mới chạy trên ARM64 mô phỏng bằng qemu, **chưa chạy trên điện thoại, chưa chạy game thật**.

| Phần | Hiện có |
|---|---|
| Lõi CPU | Mọi lệnh x86-64 tới SSE4.2, AVX, AVX2, FMA, AES, SHA và mã 32 bit, dịch sang ARM64, đối chiếu với CPU thật; mã dịch lưu ra đĩa |
| Nhân Windows | Bộ nhớ, tệp, luồng, đồng bộ, ngoại lệ, tiến trình, nạp DLL, thư viện C, thư viện C++ của Visual C++ |
| Cửa sổ, vỏ, COM | user32, gdi32, GDI+, Direct2D, DirectWrite, điều khiển, hộp thoại, RichEdit, docfile |
| Tiếng, phim, mạng | WASAPI, XAudio2, DirectSound, H.264, AAC, MP3, MediaEngine, DirectShow; winsock, winhttp, TLS 1.2 và 1.3 |
| Đồ hoạ 3D | Direct3D 8 tới 12, DirectDraw, D3DX, OpenGL, DirectStorage **tự viết** trên Vulkan. DXVK và VKD3D-Proton không còn cần, chỉ dùng làm thước đo |
| RAM | Sổ RAM, dọn trong khe trống của khung, texture giữ một bản, tệp đi thẳng vào bộ nhớ GPU |
| Hàm Windows | Có tên 13.372 trên 19.288 hàm của 60 DLL, khoảng 2.300 trong đó chỉ trả một câu cố định |

Vì lớp Direct3D đã tự viết, mốc M2 và M4 dưới đây đọc là "qua lớp của engine" thay cho DXVK và VKD3D-Proton. Việc kế tiếp nằm ở [KE-HOACH-CLAUDE-CODE.md](KE-HOACH-CLAUDE-CODE.md).

## 2. Tám mốc

Mỗi mốc có một câu hỏi phải trả lời bằng phép thử, không phải bằng cảm giác. Chưa qua thì chưa sang mốc sau.

| Mốc | Xong khi | Việc |
|---|---|---:|
| **M0** | EXE dòng lệnh và 2D chạy đúng trên ARM64 mô phỏng | xong |
| **M1** | Mọi EXE thử đạt trên điện thoại thật, có cửa sổ, cảm ứng, tay cầm, tiếng | 67 |
| **M2** | DXVK vẽ được một mẫu Direct3D 11 qua engine | 15 |
| **M3** | Game Direct3D 9 tới 11 loại nhẹ và vừa chơi được từ đầu tới cuối | 117 |
| **M4** | Bộ mẫu Direct3D 12 chạy qua VKD3D-Proton | 9 |
| **M5** | Elden Ring vào được cảnh chơi, ngoại tuyến | 13 |
| **M6** | Ngang rồi vượt bản Wine cộng Box64, cùng máy cùng cảnh | 14 |
| **M7** | Bề rộng: 32 bit, .NET, bộ cài, trình khởi chạy, màn hình nền | 33 |

## 3. Sáu chương

| Chương | Gồm gì | Việc |
|---|---|---:|
| [1. CPU và bộ nhớ](ke-hoach/1-cpu-va-bo-nho.md) | ARM64 thật, thứ tự ghi nhớ, AVX, x87, bộ dịch hai nấc, cache mã, mã tự sửa, 32 bit, trang 16 KB | 44 |
| [2. Nhân Windows](ke-hoach/2-nhan-windows.md) | Tiến trình, tệp, registry, nạp DLL, ngoại lệ, COM, mật mã, .NET, bộ cài | 45 |
| [3. Đồ hoạ 3D](ke-hoach/3-do-hoa-3d.md) | vulkan-1.dll, DXVK, VKD3D-Proton, DXGI, bù cho driver Mali và Adreno, shader | 45 |
| [4. Cửa sổ, tiếng, nhập, mạng](ke-hoach/4-cua-so-tieng-nhap-mang.md) | Màn hình thật, chữ tiếng Việt, hộp thoại, WASAPI, XAudio2, tay cầm, winsock | 45 |
| [5. Android và app](ke-hoach/5-android-va-app.md) | Đóng gói, tiến trình riêng, RAM, nhiệt, thư mục game, cài đặt theo từng game | 45 |
| [6. Đồng bộ và kiểm thử](ke-hoach/6-dong-bo-hieu-nang-kiem-thu.md) | Sổ khung, nhạc trưởng, nhịp trình, bộ đo, dàn máy thử, dọn mã | 44 |

## 4. Đường găng

Chuỗi dài nhất tới một game Direct3D 11 đầu tiên, theo thứ tự bắt buộc:

1. Dịch engine cho Android và chạy bộ thử trên điện thoại (AND-01, CPU-01, MEM-01).
2. Thứ tự ghi nhớ đúng trên chip thật (CPU-02). Đây là chỗ dễ có lỗi ẩn nhất, vì qemu trên PC không bao giờ lộ ra.
3. Màn hình thật (GUI-01).
4. vulkan-1.dll (D3-01), rồi DXVK.
5. Tiếng và tay cầm (SND-01, INP-01).

Song song với chuỗi đó, và không chờ gì: AVX, mạng, tiến trình con, phông chữ, hộp thoại, dọn mã.

## 5. Luật làm việc

- Bản Wine cộng Box64 vẫn là mặc định của Vigil PC cho tới khi M6 đạt. Engine mới là lựa chọn theo từng app, tắt sẵn.
- Engine ở kho riêng này cho tới khi M1 đạt, rồi mới gắn vào app dưới dạng một thư viện dựng sẵn.
- Mỗi thay đổi có công tắc riêng, mỗi phần có phép thử, `make test` phải đạt hết trước khi đẩy lên git.
- Không giảm chất lượng hình. Không cấu hình theo tên game hay tên máy. Không vượt hay giả mạo chống gian lận.
- Hàm chưa viết phải nói ra khi bị gọi, không âm thầm trả về "xong".

## 6. Rủi ro lớn nhất, nói thẳng

| Rủi ro | Vì sao | Cửa lùi |
|---|---|---|
| **Bề rộng của Windows** | Wine có hơn 30 năm và vẫn chưa đủ. Mỗi game đụng một góc khác | Đi theo game: chỉ viết hàm mà EXE thật cần, `vigil-run --check` liệt kê trước |
| **Driver Mali thiếu tính năng cho Direct3D 12** | Không có ô thưa, vertex shader không ghi được bộ nhớ | D3-32 và D3-33 bù bằng compute. Không bù được thì M4 và M5 dừng ở máy Adreno |
| **EXE dựng bằng Visual C++ chưa từng thử** | Gần hết game thương mại dùng nó, engine mới thử MinGW và Go | NT-22 đứng sớm trong M3, cần vài EXE mẫu |
| **Lỗi thứ tự ghi nhớ trên chip thật** | qemu trên PC che mất loại lỗi này | CPU-02 chạy trước mọi việc tối ưu |
| **RAM** | Game và engine dồn vào một tiến trình, Android đã từng giết app vì thiếu RAM | AND-12 |

Nếu tới hết M3 mà mỗi game mới vẫn cần hàng trăm hàm chưa có, nên dừng lại và dùng lõi CPU mới cùng engine đồng bộ bên trong bản Wine đang chạy. Lõi CPU, lớp Vulkan và sổ khung đều dùng lại được theo hướng đó, nên công không mất.

## 7. Chờ bạn quyết

1. **Thư viện ngoài:** cho phép dùng FreeType (chữ), mbedTLS (mạng bảo mật), FAudio (tiếng XAudio2) và gói FFmpeg tải riêng (phim cắt cảnh) hay tự viết hết. Tự viết được, nhưng chậm hơn nhiều và khó đúng bằng.
2. **Máy Windows thật:** cần chạy bộ EXE thử một lần trên PC Windows 10 hoặc 11 để lấy đáp án chuẩn. Đến nay các đáp án là theo hiểu biết của tôi về Windows.
3. **Vá VKD3D-Proton:** có giữ một bản vá nhỏ không, nếu lớp vulkan-1.dll không bù đủ cho Mali.
4. **Giấy phép của kho này** khi có người khác dùng.
