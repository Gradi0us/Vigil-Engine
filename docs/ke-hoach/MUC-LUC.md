# Mục lục mọi việc

268 việc, dựng bằng `tools/mucluc.py` từ sáu chương. Sửa ở chương rồi chạy lại, đừng sửa tay ở đây.

## M1: 67 việc

| Mã | Việc | Mức | Cỡ | Cần trước |
|---|---|---|---|---|
| [CPU-01](1-cpu-va-bo-nho.md) | Chạy lõi CPU trên máy ARM64 thật | bắt buộc | M | AND-01 |
| [CPU-02](1-cpu-va-bo-nho.md) | Phép thử thứ tự ghi nhớ trên phần cứng | bắt buộc | M | CPU-01 |
| [CPU-06](1-cpu-va-bo-nho.md) | Bộ giải mã chặt, mã sai thành ngoại lệ Windows | bắt buộc | M |  |
| [CPU-15](1-cpu-va-bo-nho.md) | Vùng mã: bỏ đúng chỗ, thu hồi, có trần | bắt buộc | L | MEM-02 |
| [CPU-29](1-cpu-va-bo-nho.md) | Bộ lấy mẫu và bản đồ mã cho công cụ đo | bắt buộc | M | CPU-01 |
| [CPU-30](1-cpu-va-bo-nho.md) | Chạy đối chiếu trong chương trình thật và dò khối sai | bắt buộc | M |  |
| [MEM-01](1-cpu-va-bo-nho.md) | Trang 16 KB và vùng địa chỉ thấp | bắt buộc | L | AND-01 |
| [MEM-02](1-cpu-va-bo-nho.md) | Bảng trang của khách | bắt buộc | M | MEM-01 |
| [MEM-03](1-cpu-va-bo-nho.md) | Con trỏ có thẻ và địa chỉ dưới 47 bit | bắt buộc | S | AND-01 |
| [NT-01](2-nhan-windows.md) | Tiến trình con và trao đổi giữa tiến trình | bắt buộc | L |  |
| [NT-06](2-nhan-windows.md) | Đồng hồ và hẹn giờ chính xác | bắt buộc | M | CPU-01 |
| [NT-07](2-nhan-windows.md) | Đóng tiến trình sạch và đúng thứ tự | bắt buộc | S |  |
| [NT-37](2-nhan-windows.md) | Hộp cát: EXE được đụng tới gì trên điện thoại | bắt buộc | M | NT-01, AND-05, AND-19 |
| [GUI-01](4-cua-so-tieng-nhap-mang.md) | Màn hình thật thay màn hình giả | bắt buộc | L | AND-01 |
| [GUI-02](4-cua-so-tieng-nhap-mang.md) | Bản ghi chuẩn lấy từ Windows thật | bắt buộc | M |  |
| [GUI-04](4-cua-so-tieng-nhap-mang.md) | Toàn màn hình, độ phân giải, xoay máy, DPI | bắt buộc | M | GUI-01 |
| [GUI-05](4-cua-so-tieng-nhap-mang.md) | Hộp thoại và MessageBox thật | bắt buộc | M | GUI-01, INP-01 |
| [GUI-11](4-cua-so-tieng-nhap-mang.md) | Bộ dựng chữ dùng FreeType | bắt buộc | L | GUI-01 |
| [INP-01](4-cua-so-tieng-nhap-mang.md) | Lớp nhập chung | bắt buộc | M | AND-01 |
| [INP-02](4-cua-so-tieng-nhap-mang.md) | Bộ phím chạm trên màn hình | bắt buộc | M | INP-01, AND-17 |
| [INP-03](4-cua-so-tieng-nhap-mang.md) | Chuột thật, chế độ tương đối, con trỏ | bắt buộc | M | INP-01, GUI-01 |
| [INP-04](4-cua-so-tieng-nhap-mang.md) | Bàn phím thật, bố cục, bàn phím máy tính trên màn hình | bắt buộc | M | INP-01 |
| [INP-05](4-cua-so-tieng-nhap-mang.md) | Tay cầm XInput, rung, cắm rút | bắt buộc | M | INP-01 |
| [INP-08](4-cua-so-tieng-nhap-mang.md) | Đo độ trễ từ chạm tới khung | bắt buộc | M | INP-01, GUI-01, SYN-01 |
| [SND-01](4-cua-so-tieng-nhap-mang.md) | Lớp tiếng chung xuống AAudio | bắt buộc | L | AND-01 |
| [AND-01](5-android-va-app.md) | Dịch engine bằng NDK và đóng gói | bắt buộc | M |  |
| [AND-02](5-android-va-app.md) | Sửa mọi chỗ dựa vào glibc | bắt buộc | M | AND-01 |
| [AND-03](5-android-va-app.md) | Những điều chỉ đúng trong qemu | bắt buộc | M | AND-01, CPU-01 |
| [AND-04](5-android-va-app.md) | Cổng nối và gói AAR cho Vigil PC | bắt buộc | M | AND-01 |
| [AND-05](5-android-va-app.md) | Tiến trình riêng cho engine | bắt buộc | L | AND-02, AND-04 |
| [AND-06](5-android-va-app.md) | Tiến trình sạch, không có ART | bắt buộc | M | AND-02, AND-04 |
| [AND-07](5-android-va-app.md) | Bộ nhớ chạy mã, W^X và SELinux | bắt buộc | M | AND-05 |
| [AND-08](5-android-va-app.md) | Bộ lọc lời gọi hệ thống và SIGSYS | bắt buộc | S | AND-02 |
| [AND-09](5-android-va-app.md) | Tín hiệu khi có và không có ART | bắt buộc | M | AND-02, AND-05 |
| [AND-10](5-android-va-app.md) | Khi tiến trình engine chết và mở lại | bắt buộc | M | AND-05 |
| [AND-11](5-android-va-app.md) | Chạy nền, service, tiến trình ma, giữ máy thức | bắt buộc | M | AND-05 |
| [AND-13](5-android-va-app.md) | Vòng đời Surface, đóng băng và chạy tiếp | bắt buộc | L | AND-05, GUI-01 |
| [AND-17](5-android-va-app.md) | Dùng lại nút ảo, tay cầm, chuột và bàn phím của Vigil PC | bắt buộc | L | AND-13, INP-01 |
| [AND-19](5-android-va-app.md) | Thư mục ổ C: và ánh xạ ổ đĩa | bắt buộc | M | AND-04 |
| [AND-24](5-android-va-app.md) | Chọn engine cho từng app | bắt buộc | M | AND-05 |
| [AND-25](5-android-va-app.md) | Màn hình "Kiểm tra EXE này" | bắt buộc | M | AND-06 |
| [AND-28](5-android-va-app.md) | Lần chạy đầu và dò khả năng máy | bắt buộc | M | AND-07, AND-08 |
| [AND-29](5-android-va-app.md) | Màn hình báo hỏng bằng tiếng Việt | bắt buộc | M | AND-09, AND-10 |
| [AND-30](5-android-va-app.md) | Nhật ký và quyền riêng tư | bắt buộc | S | AND-29 |
| [AND-35](5-android-va-app.md) | Công tắc ngắt và kế hoạch lùi | bắt buộc | S | AND-10, AND-24 |
| [AND-39](5-android-va-app.md) | Đường làm việc bằng ADB | bắt buộc | S | AND-01 |
| [AND-40](5-android-va-app.md) | Chạy bộ thử trong đúng tiến trình của app | bắt buộc | M | AND-05, AND-06, AND-39 |
| [AND-41](5-android-va-app.md) | Perfetto, simpleperf, lldb và đọc dấu vết lỗi | bắt buộc | M | AND-39 |
| [AND-44](5-android-va-app.md) | Sống chung với bản 4.6.x | bắt buộc | S |  |
| [SYN-01](6-dong-bo-hieu-nang-kiem-thu.md) | Gắn sổ khung vào mọi đường trình | bắt buộc | M |  |
| [SYN-02](6-dong-bo-hieu-nang-kiem-thu.md) | Một bảng công tắc, luật an toàn và mức phí | bắt buộc | S |  |
| [SYN-04](6-dong-bo-hieu-nang-kiem-thu.md) | Phân loại mọi lần chờ, ghi ai đánh thức ai | bắt buộc | M | SYN-01 |
| [TST-01](6-dong-bo-hieu-nang-kiem-thu.md) | Dàn máy thử và bảng kết quả tự động | bắt buộc | L |  |
| [TST-02](6-dong-bo-hieu-nang-kiem-thu.md) | Bản dựng có bộ dò lỗi | bắt buộc | M |  |
| [TST-03](6-dong-bo-hieu-nang-kiem-thu.md) | Fuzz bộ giải mã và bộ dịch | bắt buộc | M | CPU-06 |
| [TST-04](6-dong-bo-hieu-nang-kiem-thu.md) | Fuzz bộ nạp PE và mọi tệp lạ | bắt buộc | M |  |
| [TST-05](6-dong-bo-hieu-nang-kiem-thu.md) | Kết quả chuẩn từ Windows thật | bắt buộc | M | TST-01 |
| [TST-06](6-dong-bo-hieu-nang-kiem-thu.md) | Phép thử chỉ có nghĩa trên phần cứng thật | bắt buộc | M | CPU-02, AND-40 |
| [TST-10](6-dong-bo-hieu-nang-kiem-thu.md) | Thử đơn vị cho từng mảnh C | bắt buộc | M |  |
| [TST-14](6-dong-bo-hieu-nang-kiem-thu.md) | Bảng độ phủ và cổng chặn trước khi nhập mã | bắt buộc | M | TST-01, TST-15 |
| [TST-15](6-dong-bo-hieu-nang-kiem-thu.md) | Hàm rỗng phải lên tiếng | bắt buộc | S |  |
| [TST-16](6-dong-bo-hieu-nang-kiem-thu.md) | Nhật ký và bản ghi vết | bắt buộc | M | SYN-01 |
| [TST-18](6-dong-bo-hieu-nang-kiem-thu.md) | CI trên GitHub Actions | bắt buộc | S | TST-14 |
| [TST-19](6-dong-bo-hieu-nang-kiem-thu.md) | Chẻ các tệp lớn | bắt buộc | L |  |
| [TST-20](6-dong-bo-hieu-nang-kiem-thu.md) | Luật viết mã và cách nhiều người làm cùng lúc | bắt buộc | M | TST-19 |
| [TST-21](6-dong-bo-hieu-nang-kiem-thu.md) | Phiên bản, phát hành engine và tài liệu | bắt buộc | S | TST-18 |
| [TST-22](6-dong-bo-hieu-nang-kiem-thu.md) | Danh sách nợ kỹ thuật của bản đầu | bắt buộc | M | TST-15 |

## M2: 15 việc

| Mã | Việc | Mức | Cỡ | Cần trước |
|---|---|---|---|---|
| [MEM-10](1-cpu-va-bo-nho.md) | Bộ nhớ dùng chung với GPU | bắt buộc | M | D3-01, MEM-02 |
| [NT-14](2-nhan-windows.md) | API set, DLL chuyển tiếp và ghi đè DLL theo chương trình | bắt buộc | M |  |
| [D3-01](3-do-hoa-3d.md) | vulkan-1.dll nối thẳng xuống driver | bắt buộc | L | CPU-01, AND-01 |
| [D3-02](3-do-hoa-3d.md) | Con trỏ hàm, handle, callback và chuỗi pNext | bắt buộc | M | D3-01 |
| [D3-03](3-do-hoa-3d.md) | Trạng thái máy khi bước vào driver | bắt buộc | S | D3-01 |
| [D3-04](3-do-hoa-3d.md) | vkMapMemory: địa chỉ và loại nhớ mà mã Windows nhìn thấy | bắt buộc | M | D3-01, MEM-01 |
| [D3-05](3-do-hoa-3d.md) | VK_KHR_win32_surface thành surface Android | bắt buộc | M | D3-01, GUI-01 |
| [D3-06](3-do-hoa-3d.md) | Hồ sơ khả năng: báo đúng cái có, ghi rõ cái bù | bắt buộc | M | D3-02 |
| [D3-07](3-do-hoa-3d.md) | Đóng gói DXVK và chạy mẫu D3D11 đầu tiên | bắt buộc | L | D3-03, D3-04, D3-05, D3-06 |
| [D3-08](3-do-hoa-3d.md) | Dàn so hình và lớp kiểm lỗi Vulkan | bắt buộc | L | D3-05 |
| [GUI-03](4-cua-so-tieng-nhap-mang.md) | Nhiều mặt vẽ cùng lúc: phần mềm và Vulkan | bắt buộc | L | GUI-01, D3-05 |
| [AND-37](5-android-va-app.md) | Giấy phép và ghi công | bắt buộc | S | AND-04 |
| [SYN-03](6-dong-bo-hieu-nang-kiem-thu.md) | Một đồng hồ cho CPU, GPU và màn hình | bắt buộc | M | SYN-01, D3-01 |
| [AND-38](5-android-va-app.md) | Ngân sách dung lượng | nên | S | AND-01 |
| [SYN-06](6-dong-bo-hieu-nang-kiem-thu.md) | Chế độ thử trần: GPU rỗng và CPU phát lại | nên | S | D3-01, SYN-01 |

## M3: 117 việc

| Mã | Việc | Mức | Cỡ | Cần trước |
|---|---|---|---|---|
| [CPU-03](1-cpu-va-bo-nho.md) | Giữ thứ tự bằng LDAPR và STLR, chọn theo máy | bắt buộc | M | CPU-02 |
| [CPU-05](1-cpu-va-bo-nho.md) | Lệnh nguyên tử lệch hàng, khoá vắt dòng, và 16 byte | bắt buộc | M | CPU-02 |
| [CPU-07](1-cpu-va-bo-nho.md) | Các lệnh 64 bit còn lại và cờ AF | bắt buộc | M | CPU-06 |
| [CPU-08](1-cpu-va-bo-nho.md) | Khung AVX: giải mã VEX và nửa trên 128 bit | bắt buộc | L | CPU-06 |
| [CPU-09](1-cpu-va-bo-nho.md) | AVX, AVX2, FMA, F16C đủ lệnh | bắt buộc | XL | CPU-08 |
| [CPU-10](1-cpu-va-bo-nho.md) | BMI, ADX, AES, PCLMUL, SHA, số ngẫu nhiên, và nhóm tuỳ chọn | bắt buộc | L | CPU-08 |
| [CPU-11](1-cpu-va-bo-nho.md) | CPUID, XGETBV, XSAVE và CONTEXT có AVX | bắt buộc | M | CPU-09, CPU-10 |
| [CPU-12](1-cpu-va-bo-nho.md) | x87 và MMX chạy trong JIT | bắt buộc | L | CPU-07 |
| [CPU-13](1-cpu-va-bo-nho.md) | Số thực đúng kiểu x86 | bắt buộc | M | CPU-01 |
| [CPU-14](1-cpu-va-bo-nho.md) | Bộ thử lệnh phủ hết bảng mã | bắt buộc | M | CPU-06 |
| [CPU-16](1-cpu-va-bo-nho.md) | Mã tự sửa, JIT của chương trình và bộ giải nén | bắt buộc | L | CPU-15, MEM-02 |
| [CPU-17](1-cpu-va-bo-nho.md) | Ngoại lệ chính xác, lệnh dở dang và quyền chạy | bắt buộc | M | CPU-06, MEM-02 |
| [CPU-18](1-cpu-va-bo-nho.md) | Dịch ở luồng nền, nhiều nấc, không khựng | bắt buộc | L | CPU-15, CPU-29 |
| [CPU-20](1-cpu-va-bo-nho.md) | Gọi, trả về và nhảy gián tiếp | bắt buộc | M | CPU-15 |
| [CPU-23](1-cpu-va-bo-nho.md) | Vòng chép, dò chuỗi và lệnh REP | bắt buộc | M | CPU-17 |
| [CPU-26](1-cpu-va-bo-nho.md) | PAUSE, vòng quay chờ và đồng hồ TSC | bắt buộc | M | CPU-01 |
| [CPU-27](1-cpu-va-bo-nho.md) | Giá của lời gọi API và gọi ngược | bắt buộc | L | CPU-20 |
| [MEM-04](1-cpu-va-bo-nho.md) | Giữ chỗ hàng chục tới hàng trăm GB | bắt buộc | M | MEM-02 |
| [MEM-05](1-cpu-va-bo-nho.md) | Trang canh và ngăn xếp lớn dần | bắt buộc | M | MEM-02, CPU-17 |
| [MEM-06](1-cpu-va-bo-nho.md) | Heap theo nghĩa Windows | bắt buộc | L | MEM-02, MEM-03 |
| [MEM-08](1-cpu-va-bo-nho.md) | Ánh xạ tệp đúng nghĩa và dùng chung giữa tiến trình | bắt buộc | M | MEM-02 |
| [NT-02](2-nhan-windows.md) | Đối tượng chung và ống có tên giữa các tiến trình | bắt buộc | L | NT-01 |
| [NT-04](2-nhan-windows.md) | Đường nhanh cho handle, chờ, pool luồng và cổng hoàn tất | bắt buộc | L | CPU-01 |
| [NT-05](2-nhan-windows.md) | Ưu tiên, nhân CPU và sơ đồ máy | bắt buộc | M | CPU-01 |
| [NT-08](2-nhan-windows.md) | Vào ra không chờ, không bộ đệm, và DirectStorage | bắt buộc | L | NT-04 |
| [NT-09](2-nhan-windows.md) | Tra tên không phân biệt hoa thường và báo thay đổi thư mục | bắt buộc | M |  |
| [NT-10](2-nhan-windows.md) | Ngữ nghĩa tệp như NTFS | bắt buộc | L | NT-01, NT-09 |
| [NT-12](2-nhan-windows.md) | Registry giữ được giữa các lần chạy | bắt buộc | L | NT-01 |
| [NT-13](2-nhan-windows.md) | Giá trị mặc định, môi trường và thư mục người dùng | bắt buộc | M | NT-12 |
| [NT-15](2-nhan-windows.md) | Vỏ PE đầy đủ cho DLL tích hợp | bắt buộc | M | NT-14 |
| [NT-16](2-nhan-windows.md) | Thứ tự tìm DLL, manifest, side-by-side và nạp trễ | bắt buộc | L | NT-14 |
| [NT-17](2-nhan-windows.md) | Phiên bản Windows theo từng chương trình | bắt buộc | S | NT-16 |
| [NT-18](2-nhan-windows.md) | EXE khó: đóng gói, TLS, mã sinh lúc chạy, .NET | bắt buộc | M | NT-15, CPU-16, MEM-07 |
| [NT-19](2-nhan-windows.md) | ntdll, PEB, TEB và danh sách module | bắt buộc | L | NT-08, NT-12, NT-15, MEM-07 |
| [NT-20](2-nhan-windows.md) | Bảng số gọi nhân cho syscall và int 2e | bắt buộc | S | NT-19, CPU-07 |
| [NT-21](2-nhan-windows.md) | Ngoại lệ trọn vẹn và nhanh | bắt buộc | L | CPU-17, MEM-05 |
| [NT-22](2-nhan-windows.md) | Bộ thử EXE dựng bằng MSVC thật | bắt buộc | L | NT-20, NT-21 |
| [NT-24](2-nhan-windows.md) | Phần còn thiếu của msvcrt và ucrtbase | bắt buộc | L | NT-01 |
| [NT-25](2-nhan-windows.md) | Gói Visual C++: tệp nào có sẵn, tệp nào người dùng đưa | bắt buộc | M | NT-16, NT-22, NT-24 |
| [NT-26](2-nhan-windows.md) | BCrypt, CryptAPI, DPAPI | bắt buộc | L |  |
| [NT-28](2-nhan-windows.md) | Nền COM | bắt buộc | L | NT-12 |
| [NT-29](2-nhan-windows.md) | oleaut32 và propsys | bắt buộc | L | NT-28 |
| [NT-32](2-nhan-windows.md) | Phần shell32 và shlwapi mà game cần | bắt buộc | M | NT-01, NT-28 |
| [NT-33](2-nhan-windows.md) | Token, SID, quyền và UAC | bắt buộc | M |  |
| [NT-36](2-nhan-windows.md) | Ngôn ngữ: bảng mã, so chuỗi, chuẩn hoá, thông điệp | bắt buộc | L |  |
| [NT-39](2-nhan-windows.md) | Hàm chưa có và hàm vỏ: báo rõ, không chết thầm | bắt buộc | M | TST-01 |
| [D3-10](3-do-hoa-3d.md) | Texture nén BC trên GPU không có BC | bắt buộc | L | D3-07, D3-08 |
| [D3-11](3-do-hoa-3d.md) | Vá SPIR-V: clip, cull, khung dây, cắt chiều sâu, định dạng scaled | bắt buộc | L | D3-06, D3-08 |
| [D3-12](3-do-hoa-3d.md) | Lỗi riêng của driver và driver thay thế | bắt buộc | L | D3-06 |
| [D3-13](3-do-hoa-3d.md) | DXGI: adapter, chế độ màn hình, toàn màn hình | bắt buộc | M | D3-07, GUI-01 |
| [D3-14](3-do-hoa-3d.md) | DXGI: vật chờ, độ sâu hàng đợi, thống kê khung | bắt buộc | M | D3-07, SYN-01 |
| [D3-15](3-do-hoa-3d.md) | Direct3D 9, 9Ex và 8 | bắt buộc | M | D3-07, D3-10, D3-11 |
| [D3-17](3-do-hoa-3d.md) | d3dcompiler, D3DX và dxcompiler | bắt buộc | M | D3-07 |
| [D3-18](3-do-hoa-3d.md) | Bộ trình riêng trên ASurfaceControl | bắt buộc | L | D3-05, D3-08 |
| [D3-19](3-do-hoa-3d.md) | Nhịp trình, tần số quét, hướng xoay, mốc trễ | bắt buộc | M | D3-18, SYN-01 |
| [D3-21](3-do-hoa-3d.md) | Cache shader và pipeline trên đĩa | bắt buộc | M | D3-07 |
| [D3-23](3-do-hoa-3d.md) | Ngân sách bộ nhớ GPU | bắt buộc | L | D3-07, MEM-01 |
| [GUI-06](4-cua-so-tieng-nhap-mang.md) | Menu, điều khiển của user32, cửa sổ MDI | bắt buộc | L | GUI-05, GUI-11 |
| [GUI-08](4-cua-so-tieng-nhap-mang.md) | Thứ tự thông điệp, móc, tiêu điểm theo luồng, dấu nháy | bắt buộc | L | GUI-02 |
| [GUI-10](4-cua-so-tieng-nhap-mang.md) | Cửa sổ của nhiều tiến trình trên một màn hình | bắt buộc | XL | NT-01, AND-06, GUI-03, GUI-08 |
| [GUI-12](4-cua-so-tieng-nhap-mang.md) | Tìm phông, thay phông, và mượn chữ từ phông khác | bắt buộc | L | GUI-11 |
| [GUI-14](4-cua-so-tieng-nhap-mang.md) | GDI hoàn chỉnh | bắt buộc | L | GUI-02, GUI-11 |
| [GUI-17](4-cua-so-tieng-nhap-mang.md) | Bộ gõ: bàn phím Android nối vào IMM32 và TSF | bắt buộc | L | INP-04, GUI-08 |
| [INP-06](4-cua-so-tieng-nhap-mang.md) | DirectInput 8 và đời trước | bắt buộc | L | INP-05, SND-03 |
| [NET-01](4-cua-so-tieng-nhap-mang.md) | ws2_32 trên socket của Linux | bắt buộc | L |  |
| [NET-02](4-cua-so-tieng-nhap-mang.md) | Socket bất đồng bộ | bắt buộc | L | NET-01 |
| [NET-03](4-cua-so-tieng-nhap-mang.md) | Tên miền, giao diện mạng, thông tin kết nối | bắt buộc | M | NET-01 |
| [NET-06](4-cua-so-tieng-nhap-mang.md) | Quyền mạng, chế độ ngoại tuyến, riêng tư | bắt buộc | M | NET-01 |
| [SND-02](4-cua-so-tieng-nhap-mang.md) | winmm đầy đủ: waveOut, mixer, mmio, MIDI, MCI | bắt buộc | L | SND-01, SND-06 |
| [SND-03](4-cua-so-tieng-nhap-mang.md) | WASAPI, và khung dựng đối tượng COM bằng C | bắt buộc | L | SND-01 |
| [SND-04](4-cua-so-tieng-nhap-mang.md) | XAudio2, X3DAudio, XAPO, XACT | bắt buộc | XL | SND-03, SND-06 |
| [SND-05](4-cua-so-tieng-nhap-mang.md) | DirectSound | bắt buộc | L | SND-03 |
| [SND-06](4-cua-so-tieng-nhap-mang.md) | Lớp giải mã chung cho tiếng và phim, ACM | bắt buộc | L | AND-01 |
| [SND-07](4-cua-so-tieng-nhap-mang.md) | Media Foundation | bắt buộc | XL | SND-06, SND-03 |
| [AND-12](5-android-va-app.md) | RAM, thiếu bộ nhớ và giới hạn của từng máy | bắt buộc | L | AND-07, AND-10, MEM-01 |
| [AND-14](5-android-va-app.md) | Xoay, chia đôi, máy gập, hình trong hình, màn hình ngoài | bắt buộc | M | AND-13 |
| [AND-15](5-android-va-app.md) | Tần số quét và nhịp trình | bắt buộc | M | AND-13, SYN-01 |
| [AND-20](5-android-va-app.md) | Chạy game lớn tại chỗ, không chép | bắt buộc | M | AND-19, AND-36 |
| [AND-22](5-android-va-app.md) | Tốc độ kho chung và chữ hoa thường | bắt buộc | M | AND-19 |
| [AND-23](5-android-va-app.md) | Rút thẻ nhớ hoặc ổ OTG giữa chừng | bắt buộc | S | AND-10, AND-20 |
| [AND-26](5-android-va-app.md) | Thiết lập từng app và ghi đè DLL | bắt buộc | M | AND-24 |
| [AND-27](5-android-va-app.md) | Nhập game và phần mềm | bắt buộc | M | AND-20, AND-25 |
| [AND-32](5-android-va-app.md) | Chuyển hồ sơ giữa Wine và engine mới | bắt buộc | L | AND-19, AND-33 |
| [AND-33](5-android-va-app.md) | Sao lưu và phục hồi | bắt buộc | M | AND-19 |
| [AND-36](5-android-va-app.md) | targetSdk và kênh phân phối | bắt buộc | M | AND-07 |
| [AND-42](5-android-va-app.md) | Ma trận máy | bắt buộc | M | AND-40, TST-01 |
| [AND-45](5-android-va-app.md) | Danh sách phát hành | bắt buộc | S | AND-35, AND-37, AND-40, AND-42 |
| [SYN-05](6-dong-bo-hieu-nang-kiem-thu.md) | Đường găng chạy ngay trong app | bắt buộc | M | SYN-03, SYN-04 |
| [SYN-08](6-dong-bo-hieu-nang-kiem-thu.md) | Quay chờ có bậc thang | bắt buộc | M | CPU-26, SYN-04 |
| [SYN-13](6-dong-bo-hieu-nang-kiem-thu.md) | Bản đồ vai trò của vùng nhớ GPU | bắt buộc | M | D3-04, MEM-10 |
| [SYN-14](6-dong-bo-hieu-nang-kiem-thu.md) | Thu hồi theo khung | bắt buộc | M | SYN-01 |
| [SYN-17](6-dong-bo-hieu-nang-kiem-thu.md) | Thuật toán giãn nhịp theo lưới quét | bắt buộc | S | SYN-01 |
| [TST-08](6-dong-bo-hieu-nang-kiem-thu.md) | Bộ thử công khai và kho chương trình thật | bắt buộc | L | TST-01 |
| [TST-09](6-dong-bo-hieu-nang-kiem-thu.md) | Đưa so hình và bộ thử đồ hoạ vào dàn máy | bắt buộc | M | TST-01, D3-08 |
| [TST-11](6-dong-bo-hieu-nang-kiem-thu.md) | Cách đo tốc độ cố định | bắt buộc | M | SYN-01, TST-01 |
| [TST-13](6-dong-bo-hieu-nang-kiem-thu.md) | Chạy lâu, bào mòn và thiếu tài nguyên | bắt buộc | M | TST-01 |
| [TST-17](6-dong-bo-hieu-nang-kiem-thu.md) | Gói báo lỗi | bắt buộc | M | TST-16, AND-41 |
| [MEM-07](1-cpu-va-bo-nho.md) | Section của ntdll, chỗ giữ sẵn và ánh xạ thế hệ mới | nên | L | MEM-02, MEM-08 |
| [NT-23](2-nhan-windows.md) | dbghelp: đi ngăn xếp và ghi tệp sự cố | nên | M | NT-21 |
| [NT-31](2-nhan-windows.md) | WMI và thông tin thiết bị | nên | L | NT-13, NT-29 |
| [NT-34](2-nhan-windows.md) | Phiên, nguồn điện, hiệu năng, nhật ký sự kiện | nên | M |  |
| [D3-09](3-do-hoa-3d.md) | Cửa nhanh cho các hàm vkCmd* | nên | M | D3-07 |
| [D3-16](3-do-hoa-3d.md) | Direct3D 10, 10.1 và thư viện Effects | nên | M | D3-07 |
| [D3-20](3-do-hoa-3d.md) | HUD, chụp màn hình và quay | nên | S | D3-18 |
| [D3-22](3-do-hoa-3d.md) | Video đưa vào texture | nên | M | D3-07, SND-01 |
| [GUI-15](4-cua-so-tieng-nhap-mang.md) | Lớp ảnh chung và WIC | nên | L | NT-28 |
| [SND-08](4-cua-so-tieng-nhap-mang.md) | DirectShow, AVI và Windows Media | nên | XL | SND-06, SND-05, GUI-05 |
| [AND-16](5-android-va-app.md) | ADPF, nhiệt, chế độ game và nhân CPU | nên | M | AND-05, SYN-01 |
| [AND-18](5-android-va-app.md) | Menu trong game, bảng thông số, bảng tạm | nên | M | AND-13, AND-17 |
| [AND-21](5-android-va-app.md) | Thư mục SAF bằng fd | nên | L | AND-19 |
| [AND-31](5-android-va-app.md) | Trợ năng và ngôn ngữ | nên | S | AND-24, AND-29 |
| [AND-43](5-android-va-app.md) | Kiểm thử giao diện tự động | nên | M | AND-24, AND-29 |
| [SYN-11](6-dong-bo-hieu-nang-kiem-thu.md) | Người giữ khoá mượn ưu tiên của người chờ | nên | M | SYN-04 |
| [SYN-12](6-dong-bo-hieu-nang-kiem-thu.md) | Đưa số thật cho ADPF | nên | S | SYN-03, AND-16 |
| [TST-07](6-dong-bo-hieu-nang-kiem-thu.md) | Fuzz tham số của Windows API | nên | L | TST-05 |
| [TST-23](6-dong-bo-hieu-nang-kiem-thu.md) | Phép thử bằng máy giả cho phần đồng bộ | nên | M | SYN-04, SYN-17 |
| [TST-24](6-dong-bo-hieu-nang-kiem-thu.md) | Kiểm khi nâng DXVK, VKD3D và driver | nên | S | TST-09 |

## M4: 9 việc

| Mã | Việc | Mức | Cỡ | Cần trước |
|---|---|---|---|---|
| [D3-24](3-do-hoa-3d.md) | VKD3D-Proton tạo thiết bị và chạy bộ mẫu | bắt buộc | L | D3-07, D3-10, D3-11, D3-25, D3-26 |
| [D3-25](3-do-hoa-3d.md) | Bù instance divisor và độ lệch texel buffer | bắt buộc | M | D3-06 |
| [D3-26](3-do-hoa-3d.md) | Descriptor: ba mô hình và đường ghi nhanh | bắt buộc | L | D3-06, D3-09 |
| [D3-29](3-do-hoa-3d.md) | Hàng đợi, nộp lệnh và fence | bắt buộc | M | D3-24 |
| [D3-30](3-do-hoa-3d.md) | Thư viện riêng của hãng: NVAPI, AGS, DLSS, XeSS, FSR, Reflex | bắt buộc | S | D3-24 |
| [D3-31](3-do-hoa-3d.md) | Bộ thử lớn: VKD3D-Proton, DXVK, Vulkan CTS | bắt buộc | M | D3-08, D3-24, TST-01 |
| [SYN-07](6-dong-bo-hieu-nang-kiem-thu.md) | Quyết định số khung xếp hàng | bắt buộc | S | SYN-05, D3-14, D3-24 |
| [D3-27](3-do-hoa-3d.md) | Các phần bù nhỏ còn lại | nên | L | D3-11 |
| [D3-28](3-do-hoa-3d.md) | D3DKMT và chia sẻ tài nguyên giữa tiến trình | nên | L | D3-24, NT-01 |

## M5: 13 việc

| Mã | Việc | Mức | Cỡ | Cần trước |
|---|---|---|---|---|
| [CPU-19](1-cpu-va-bo-nho.md) | Kho mã dịch trên đĩa | bắt buộc | L | CPU-16, CPU-18 |
| [MEM-11](1-cpu-va-bo-nho.md) | Sống trong RAM của điện thoại | bắt buộc | L | MEM-06, MEM-10, CPU-15 |
| [NT-38](2-nhan-windows.md) | Chống gian lận và bảo vệ bản quyền: ranh giới rõ ràng | bắt buộc | S | NT-20, NT-39 |
| [D3-32](3-do-hoa-3d.md) | Vertex và geometry chạy bằng compute | bắt buộc | XL | D3-11, D3-25 |
| [D3-33](3-do-hoa-3d.md) | Tài nguyên chia ô bằng phần mềm | bắt buộc | XL | D3-24, D3-32 |
| [D3-34](3-do-hoa-3d.md) | Biên dịch nền, hâm nóng và đo giật | bắt buộc | M | D3-21 |
| [D3-35](3-do-hoa-3d.md) | Elden Ring trên đường mới, đối chiếu với Prism | bắt buộc | M | D3-23, D3-32, D3-33, D3-34 |
| [SYN-18](6-dong-bo-hieu-nang-kiem-thu.md) | Việc nền chạy vào khe rảnh | bắt buộc | M | CPU-18, SYN-04, D3-34 |
| [SYN-19](6-dong-bo-hieu-nang-kiem-thu.md) | Nhạc trưởng trong engine | bắt buộc | M | SYN-02, SYN-05 |
| [SYN-09](6-dong-bo-hieu-nang-kiem-thu.md) | Đo và rút ngắn một lượt đánh thức | nên | M | SYN-04, NT-04, D3-29 |
| [SYN-10](6-dong-bo-hieu-nang-kiem-thu.md) | Nhường nhân và xếp luồng theo pha | nên | M | SYN-04, SYN-08, NT-05 |
| [SYN-15](6-dong-bo-hieu-nang-kiem-thu.md) | Giá của driver và luồng nộp riêng | nên | M | D3-09, D3-29, SYN-05 |
| [SYN-16](6-dong-bo-hieu-nang-kiem-thu.md) | Nới rào chắn giữa hai lần nộp | nên | M | SYN-15, D3-08 |

## M6: 14 việc

| Mã | Việc | Mức | Cỡ | Cần trước |
|---|---|---|---|---|
| [CPU-21](1-cpu-va-bo-nho.md) | Bộ dịch nấc 2: dạng trung gian và siêu khối | bắt buộc | XL | CPU-17, CPU-18 |
| [NT-45](2-nhan-windows.md) | Gọt hàm Windows nóng theo hồ sơ game thật | bắt buộc | M | CPU-27, CPU-29, NT-04, NT-08 |
| [TST-12](6-dong-bo-hieu-nang-kiem-thu.md) | Đối chứng với bản Wine và Box64 | bắt buộc | M | TST-11, AND-24 |
| [CPU-04](1-cpu-va-bo-nho.md) | Bỏ rào cho dữ liệu riêng của luồng | nên | M | CPU-03, CPU-21 |
| [CPU-22](1-cpu-va-bo-nho.md) | Bỏ cờ thừa, gộp hằng số và các mẫu ngắn | nên | M | CPU-21 |
| [CPU-24](1-cpu-va-bo-nho.md) | Bố trí mã: tách phần nóng, thu nhỏ phần phụ | nên | M | CPU-15, CPU-21 |
| [CPU-25](1-cpu-va-bo-nho.md) | Chọn lệnh NEON tốt hơn | nên | M | CPU-09, CPU-21 |
| [CPU-28](1-cpu-va-bo-nho.md) | Thay hàm nóng của chương trình bằng hàm viết sẵn | nên | L | CPU-14, CPU-27, CPU-30 |
| [MEM-12](1-cpu-va-bo-nho.md) | Trang lớn và trượt TLB | nên | M | MEM-06, CPU-24 |
| [D3-36](3-do-hoa-3d.md) | Đồ thị khung: gộp lượt vẽ và nới rào chắn | nên | L | D3-08, D3-29, SYN-01 |
| [D3-37](3-do-hoa-3d.md) | Giữ nén khung của GPU: AFBC, UBWC và tương tự | nên | M | D3-08 |
| [D3-38](3-do-hoa-3d.md) | DXVK và VKD3D-Proton bản ARM64 | nên | XL | D3-31, D3-35 |
| [AND-34](5-android-va-app.md) | Cập nhật engine riêng với app | nên | L | AND-04, AND-35 |
| [SYN-20](6-dong-bo-hieu-nang-kiem-thu.md) | Giữ mức ổn định khi máy nóng | nên | M | SYN-12, SYN-19 |

## M7: 33 việc

| Mã | Việc | Mức | Cỡ | Cần trước |
|---|---|---|---|---|
| [CPU-31](1-cpu-va-bo-nho.md) | Giải mã và dịch mã 32 bit | bắt buộc | XL | CPU-07, CPU-12, CPU-14 |
| [CPU-32](1-cpu-va-bo-nho.md) | Không gian 32 bit: 4 GB thấp, đoạn FS, cổng sang 64 bit | bắt buộc | L | CPU-31, MEM-01 |
| [NT-40](2-nhan-windows.md) | Bộ cài NSIS và Inno Setup | bắt buộc | M | NT-33, NT-44, GUI-18 |
| [NT-42](2-nhan-windows.md) | .NET hiện đại (CoreCLR) như một chương trình khách | bắt buộc | L | NT-18, NT-19, NT-21, NT-26, NT-36, MEM-04, MEM-09 |
| [NT-44](2-nhan-windows.md) | Tầng 32 bit cho Windows API | bắt buộc | XL | NT-02, NT-10, NT-12, NT-19, NT-21, NT-36, CPU-32 |
| [D3-39](3-do-hoa-3d.md) | Vulkan cho chương trình 32 bit | bắt buộc | L | D3-04, D3-15 |
| [GUI-07](4-cua-so-tieng-nhap-mang.md) | comctl32, RichEdit và giao diện theo chủ đề | bắt buộc | XL | GUI-06, GUI-12, GUI-15 |
| [GUI-16](4-cua-so-tieng-nhap-mang.md) | Bộ vẽ 2D có khử răng cưa và GDI+ | bắt buộc | XL | GUI-14, GUI-15 |
| [GUI-18](4-cua-so-tieng-nhap-mang.md) | Hộp thoại tệp và shell32 | bắt buộc | XL | GUI-07, GUI-09, NT-32, AND-19 |
| [GUI-19](4-cua-so-tieng-nhap-mang.md) | Màn hình nền, thanh tác vụ, menu Start | bắt buộc | XL | GUI-10, GUI-18 |
| [GUI-20](4-cua-so-tieng-nhap-mang.md) | Trình quản lý tệp, cài phần mềm, trang cài đặt | bắt buộc | XL | GUI-19 |
| [NET-04](4-cua-so-tieng-nhap-mang.md) | TLS dùng chung và chứng chỉ của Android | bắt buộc | L | NET-01 |
| [NET-05](4-cua-so-tieng-nhap-mang.md) | winhttp, wininet, urlmon | bắt buộc | XL | NET-02, NET-04 |
| [MEM-09](1-cpu-va-bo-nho.md) | Theo dõi trang bị ghi | nên | S | MEM-02, CPU-16 |
| [NT-03](2-nhan-windows.md) | Nhóm việc (job), gỡ lỗi và soi tiến trình khác | nên | L | NT-02 |
| [NT-11](2-nhan-windows.md) | Console và dấu nhắc lệnh | nên | L | NT-01 |
| [NT-27](2-nhan-windows.md) | Chứng chỉ, chữ ký tệp và TLS kiểu Windows | nên | L | NT-26, NET-04 |
| [NT-30](2-nhan-windows.md) | Thư viện kiểu, RPC tối thiểu và nền WinRT | nên | L | NT-02, NT-29 |
| [NT-35](2-nhan-windows.md) | Dịch vụ Windows tối thiểu | nên | L | NT-02, NT-12 |
| [NT-41](2-nhan-windows.md) | MSI | nên | XL | NT-25, NT-35, NT-44 |
| [NT-43](2-nhan-windows.md) | .NET Framework và chương trình .NET cũ | nên | XL | NT-30, NT-42, NT-44 |
| [D3-40](3-do-hoa-3d.md) | DirectDraw và Direct3D 1 tới 7 | nên | L | D3-39 |
| [D3-41](3-do-hoa-3d.md) | OpenGL và WGL | nên | XL | D3-18 |
| [D3-42](3-do-hoa-3d.md) | Direct2D | nên | XL | D3-07, D3-43 |
| [D3-43](3-do-hoa-3d.md) | DirectWrite | nên | L | GUI-01 |
| [D3-44](3-do-hoa-3d.md) | DirectComposition và phần ghép cửa sổ tối thiểu | nên | M | D3-18, D3-28 |
| [GUI-09](4-cua-so-tieng-nhap-mang.md) | Bộ nhớ tạm, kéo thả, khay thông báo | nên | L | GUI-08, NT-28 |
| [GUI-13](4-cua-so-tieng-nhap-mang.md) | Xếp chữ phức tạp và Uniscribe | nên | L | GUI-12 |
| [GUI-21](4-cua-so-tieng-nhap-mang.md) | Trợ năng tối thiểu | nên | M | GUI-07, GUI-19 |
| [INP-07](4-cua-so-tieng-nhap-mang.md) | Các đường nhập đời mới: HID, GameInput, Windows.Gaming.Input, cảm ứng | nên | XL | INP-05, INP-06 |
| [NET-07](4-cua-so-tieng-nhap-mang.md) | Steam và các trình khởi chạy: làm được gì, không làm được gì | nên | L | NET-05, GUI-10, NT-01, NT-27, D3-43 |
| [SND-09](4-cua-so-tieng-nhap-mang.md) | Micro | nên | M | SND-03, SND-05 |
| [D3-45](3-do-hoa-3d.md) | HDR và không gian màu | sau | M | D3-13, D3-18 |
