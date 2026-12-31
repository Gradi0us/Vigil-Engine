# Vigil trên Vivo · Mốc R32 B6

30/12/2026 · Vivo V2502A · [Kế hoạch sản phẩm](R31.5.0-ANDROID-PC-PLAN.md) · [Kết quả, nguồn và SHA-256](R32-VIVO-evidence.json)

**Đề xuất cho người chơi là cài một ứng dụng Vigil PC và mở game từ thư viện.** Bản hiện tại đã nhúng lõi, chạy tệp Windows trên điện thoại và vẫn mở Desktop trước. Có thể chọn **Mở toàn màn hình** cho game. Nút chơi thẳng từ màn hình khởi động vẫn thuộc kế hoạch. Các sửa đổi ở vòng B6 tập trung vào lõi Windows và đồ họa.

## Game thật

| Tựa game | Quan sát trên máy | Giới hạn |
|---|---|---|
| OpenTTD 15.3 x64 | B6 đọc EXE từ bộ nhớ trong. Ảnh mốc 25 giây cho thấy menu game và câu hỏi tham gia khảo sát. Công cụ thử chủ động đóng phiên. | [GH20](R31.5.0-GH20.md) đã tạo ván, chơi, lưu, đóng, mở lại và nạp thành công. B6 mới kiểm tra đến menu trong lượt này. Cả hai dùng PlayActivity của gói Engine. |
| Genshin PC qua USB OTG | Hai lần chạy trực tiếp trên B6 đều tự thoát 2301 (0x8FD). Lượt ghi lịch sử kết thúc ở ExitProcess sau 3.429 ms. Lượt đếm API ghi 0 cửa sổ cấp cao nhất, 0 lần vào hàm tạo DXGI factory, 0 lần vào hàm tạo thiết bị đồ họa. | Chưa đến đăng nhập. Chưa xác định nguyên nhân. Không gán lỗi cho DirectX, đường truyền hoặc một dịch vụ cụ thể. Lượt qua HoYoPlay trong [báo cáo trước](R32-STARTUP.md) thuộc S15. |

Lượt đếm API của Genshin ghi 2 lần DNS thành công, 10 lần gửi và 57 lần nhận có dữ liệu. Không suy ra nội dung hoặc tình trạng xác thực từ các bộ đếm này. [Mã thoát do hàm gọi ExitProcess cung cấp](https://learn.microsoft.com/en-us/windows/win32/api/processthreadsapi/nf-processthreadsapi-exitprocess). Hồ sơ dùng cấu hình hiện có, các cờ he.driver, he.dichvu và ban.chung đều bằng 0. Tiếp theo cần đối chiếu luồng launcher chính hãng trên cùng bản, tách tiến trình và thu chỉ dấu do nhà phát hành hỗ trợ. Giữ nguyên tệp và cơ chế bảo vệ của game.

## So sánh bằng cùng chương trình thử

Mỗi dòng của tệp dữ liệu chứa mã thoát từng chương trình. Mẫu được xây dựng bằng MSVC, chạy trên Windows và bằng thư viện ARM64 lấy trực tiếp từ APK. Đã kiểm tra mã băm của tệp và nhật ký. Số mẫu đạt chỉ phản ánh các trường hợp đã chọn để tìm sai khác.

| Phạm vi | GH20 trên Vivo | B6 trên Vivo | Windows đối chiếu |
|---|---|---|---|
| 24 chương trình R32 cơ bản | 3/24 đạt | Engine và lõi PC cùng đạt 24/24 | 24/24 đạt. Mẫu sao chép texture chọn b100 trên Windows, b000 trên Vivo. |
| r32_gfx với --fl110 | 4 lỗi trong 40 phép | 40/40 ở b000 với cả hai lõi | Lần ép 11.0 trả E_INVALIDARG khi tạo vertex shader. Không tính là đối chứng đạt. |
| r32_gfx chỉ chấp nhận 11.1 | Chưa chạy trong lượt so sánh này | Engine trả 0x887A0004 trước khi tạo thiết bị | 40/40 ở b100 |
| Win32 combined | [68/68 gồm Windows và Vivo](R31.5.0-GH20.md) | 34/34 | 34/34 |

Bộ 24 gồm 10 cặp x86 và x64 cùng 4 mẫu x64. Trong 21 lượt chuyển từ lỗi sang đạt có nhiều cặp cùng kiểm một nhóm API. Đây không phải số lượng game chơi được. CPU x86 và x64 cùng mẫu sao chép texture đã đạt trên GH20. Hai mẫu DirectInput kiểm tra chuột và bỏ qua nhánh tay cầm khi thiếu phần cứng.

- **Lõi Windows** · Cập nhật xử lý tiến trình con và luồng chính, tín hiệu, semaphore, cấu hình dịch vụ, Registry, tên tệp tạm Unicode, vòng đời cửa sổ, Shell Link và nạp PE. Bổ sung các trường hợp lỗi và kiểm tra x86/x64 ở nơi áp dụng.
- **CPU và điều khiển** · Cải tiến JIT cho TZCNT/LZCNT, đối chiếu cờ và toán hạng. Sửa DirectInput và âm thanh. Khi người dùng mở menu hoặc bảng Desktop, các phím và nút chuột đang giữ được nhả. Chưa thử nghe và chơi bằng tay cầm vật lý.
- **Đồ họa** · Sửa phân vùng bộ đệm khi vẽ trực tiếp và gián tiếp, kiểm tra vùng ClearView, ResizeBuffers và Present. Thêm đường sao chép tương thích cho Vulkan. Phép sao chép texture thành công chưa chứng minh mọi nhánh driver đã được dùng.
- **Bộ chấm** · Lượt đầu 67/68 vì dòng chẩn đoán WriteFile cắt đôi chữ PASS của gsipc64. Công cụ chạy mới ghi riêng stderr rồi nối sau stdout, bảo toàn mã thoát. Chạy mới toàn bộ và dùng nguyên bộ chấm, đạt 68/68. Giữ nhật ký cũ để đối chiếu.

## Giới hạn kỹ thuật và kiểm thử

- Cả hai lõi báo 607 phép D3D11 và 222 phép D3D12 đạt, 0 sai. D3D11 bỏ qua PIPELINE_STATISTICS vì bộ đếm trả toàn số 0. Trong 21 lượt đồ họa bổ sung và hồi quy trên Engine, 19 hoàn tất, vb31 nghiêm và ref693 bị chặn. ref693 dừng ở b000 sau 56 phép, ForcedSampleCount 16 trả 0x80070057. [Điều kiện công bố 11.1](R31-FL111-Completion-Plan.md) vẫn chưa đạt.
- Bộ S17 đạt cả 12 lượt CPU, tệp và media trên hai nền tảng. Mỗi kiến trúc có 5.757 kiểm tra media không lỗi. Chưa có số đo FPS, RAM, độ trễ và lượng ghi khi chơi cùng cảnh với Winlator.
- Gradle xây dựng được cả hai APK. Mỗi biến thể debug có 70 kiểm thử đạt và một phép GameDriveTest.rejectLinkedDrive bỏ qua. 145 kiểm thử Python đạt. Cả hai APK dùng chữ ký thử. Tên R32 B6 dùng cho đợt tích hợp cục bộ. Engine giữ phiên bản R31.5.0-preview 675, PC giữ 1.0.1 mã 511. Chỉ gói Engine được cập nhật và dùng để mở game trong vòng này. Lõi của gói PC được thử độc lập, chưa xác nhận trọn giao diện PC.

## Tái kiểm tại máy phát triển

Dữ liệu tại D:\Vivo\docs\R32. Hai gói nằm trong b6. Các lượt b6baseline, b6final, b6diag, b6pc dùng EXE từ win4. Xem b6graphics, b6pcdx, b6combined2, b6bench cho bộ cũ. Dữ liệu game nằm ở play6b và play6ttd. Giữ nhật ký thô cục bộ.

~~~powershell
$qa = 'D:\Vivo\docs\R32'
$ref = 'D:\Vivo\docs\R1818\r31-675\driver675'
python -B tools/gs_win32_grade.py "$qa\b6combined2" --platform both --suite combined --apk "$qa\b6\engine.apk" --bin-dir $ref
python -B tools/s17_bench.py "$qa\b6bench"
python -B tools/r32_startup.py --direct "$qa\play6b\gsapi.apis.json" --history "$qa\play6b\gstrace.log"
python -B -m unittest discover -s tools -p 'test*.py'
~~~

Để xây dựng lại các mẫu, dùng [build_r32.cmd](../tools/build_r32.cmd) với thư mục đầu ra mới. [r32_parity.py](../tools/r32_parity.py) nhận --apk, --serial, --exe-dir, --out và danh sách tên mẫu bỏ phần .exe. Chỉ thêm --windows với mẫu đã đọc mã. Chạy r32_gfx và 'r32_gfx --fl110' riêng, giữ cả kết quả bị chặn.
