# Vigil Engine, Winlator và Windows trên máy hiện tại

30/12/2026  ·  Vivo V2502A và PC Windows 11 Pro  ·  Thời gian là trung vị, càng thấp càng tốt.

**Genshin đã tạo thiết bị đồ họa trên PC. Vigil B6 thoát trước mốc này ở lượt theo dõi API.** Chưa xác định quan hệ giữa mã thoát 0x8FD và giới hạn FL11.1.

Trên Vivo có bản sửa đổi VigilPC 11.3-vigil-R11.0-dev (com.minhhoangg.vigilpc). Cột Winlator chỉ dùng tài liệu bản gốc. Chưa có kết quả đo của bản gốc trên máy này.

| Tiêu chí | Vigil Engine · Vivo | Winlator gốc | Windows 11 · PC | Cách đọc kết quả |
|---|---|---|---|---|
| Máy và phiên bản | Vivo V2502A · Android 17 · R32 B6 · Engine 675 | Bản gốc v11.3.0 · Đối chiếu tài liệu | Windows 11 Pro x64 · Build 22621 | Không tìm thấy gói com.winlator ở hồ sơ Android đã kiểm tra. |
| CPU và GPU | MT6993 · ARM64 · Mali-G1-Ultra MC12 | Cần thử trên cùng Vivo | Ryzen 5 5600H · 6C/12T · Radeon RX 6600M | PC và điện thoại khác phần cứng, driver và hệ điều hành. |
| RAM hệ thống | 11,08 GiB | Dùng chung RAM của Vivo nếu cài | 31,86 GiB | Dung lượng hệ điều hành nhận diện, chưa đo RAM của cùng cảnh game. |
| Cách chạy EXE | Nạp PE, JIT x86/x64 sang ARM64, lớp Win32 của Vigil | Wine và Box86/Box64 theo tài liệu dự án | Chạy x64 trực tiếp, x86 qua WOW64 | Vigil xử lý game trên điện thoại. ADB chỉ gửi thao tác và lấy dữ liệu thử. |
| Đồ họa | Direct3D qua bộ dịch shader và Vulkan của Vigil | Có DXVK và VKD3D theo tài liệu, tùy cấu hình | Direct3D và driver AMD · 32.0.21045.29003 | Cần kiểm tra từng cấp tính năng bằng yêu cầu tạo thiết bị cụ thể. |
| Bộ Win32 combined | 34/34 đạt | Chưa đo | 34/34 đạt | 17 nhóm × 2 kiến trúc. Bộ chấm xác nhận tổng cộng 68 lượt. |
| Bộ R32 cơ bản | 24/24 đạt | Chưa đo | 24/24 đạt | 24 chương trình thử. Không có tay cầm vật lý cho nhánh kiểm tra trên Vivo. |
| D3D11 chỉ yêu cầu FL11.1 | Tạo thiết bị thất bại · 0x887A0004 | Chưa đo | Tạo thiết bị b100 · 40/40 đạt | Cùng r32_gfx.exe. Trên Vivo, chạy riêng --fl110 đạt 40/40 tại b000. |
| Texture D3D11 | FL11.0 · 0 sai lệch | Chưa đo | FL11.1 · 0 sai lệch | Cùng r32_vk.exe, cho phép cả 11.1 và 11.0. |
| CPU x64 · 5 mẫu | 3,931 ms | Chưa đo | 2,063 ms | Vigil mất 1,91 lần thời gian của PC cho vòng lặp BEXTR này. |
| CPU x86 · 5 mẫu | 3,933 ms | Chưa đo | 2,027 ms | Vigil mất 1,94 lần thời gian của PC cho vòng lặp BEXTR này. |
| Tra cứu tệp x64 · 3 mẫu | 15,058 ms | Chưa đo | 292,379 ms | 4.096 lượt tìm cùng một tên tệp trong thư mục tạm. Không đo tốc độ đọc dữ liệu. |
| Tra cứu tệp x86 · 3 mẫu | 15,053 ms | Chưa đo | 214,232 ms | Cùng FindFirstFileA và FindClose. Hai máy khác bộ nhớ đệm và hệ thống tệp. |
| Media x86 và x64 | 5.757/5.757 mỗi kiến trúc | Chưa đo | 5.757/5.757 mỗi kiến trúc | Kiểm thử API. Chưa đánh giá độ trễ tiếng trong game. |
| OpenTTD 15.3 x64 | B6 hiện menu. GH20 chơi, lưu và nạp lại được. | Chưa đo | Chưa đo cùng lượt | B6 được đóng sau lượt kiểm tra menu. Mốc chơi và lưu thuộc bản trước. |
| Genshin Impact PC | OTG · 2/2 lần tự thoát 0x8FD. Chưa ghi nhận tạo thiết bị. | Chưa đo | Cửa sổ phản hồi. Unity tạo D3D11 ở FL11.1 trên RX 6600M. | Hai lượt trên Vivo dùng log khác nhau. Mã thoát chưa cho biết nguyên nhân. Chưa xác nhận gameplay trên PC. |
| FPS, 1% thấp, RAM và ghi đĩa khi chơi | Chưa đo cùng cảnh | Chưa đo | Chưa đo cùng cảnh | Cần cùng game, bản lưu, độ phân giải và thiết lập. Chưa thể xếp hạng tốc độ chơi. |

## Đọc số liệu

[Excel kèm mẫu gốc](R32-SO-SANH.xlsx) lưu thời gian từng lượt và mã SHA-256 của EXE. Các mẫu CPU dùng 1.048.576 vòng lặp BEXTR. Phép thử tệp tìm cùng một tệp 7 byte bằng FindFirstFileA và đóng kết quả bằng FindClose. Thời gian đo nằm trong EXE, không gồm ADB. Hai máy khác phần cứng nên không thể tách chi phí dịch lệnh từ các tỷ lệ này.

Windows được kiểm tra bằng CIM và Get-Process. Nhật ký Unity hiện tại ghi Direct3D 11.0 [level 11.1] trên RX 6600M. Lúc kiểm tra, GenshinImpact có cửa sổ phản hồi. Các lượt S17 diễn ra riêng. Trên Android dùng thông tin thiết bị, danh sách gói, APK đã kiểm tra SHA-256 và báo cáo chạy trong ứng dụng.

Để điền cột Winlator, dùng bản gốc trên chính Vivo, cùng EXE và bản lưu, cùng thiết lập, tắt nội suy và thử xen kẽ ba lượt mở mới với ba lượt mở lại. Chỉ so tốc độ khi có cùng cảnh và thao tác. Ghi riêng thời điểm tạo thiết bị, khung đầu, thời gian khung hình p50/p95/p99, RAM, lượng ghi và tình trạng nhiệt.

## Nguồn

- [Winlator v11.3.0](https://github.com/brunodev85/winlator/blob/v11.3.0/README.md) · README chính thức về Wine, Box86/Box64, DXVK và VKD3D.
- [Gói Android gốc](https://github.com/brunodev85/winlator-app/blob/a030f552f452158a2db64fdb32b490fa19c0b48d/app/build.gradle) · Mã ứng dụng com.winlator. Đối chiếu danh sách gói trên Vivo.
- [Báo cáo Vivo](R32-VIVO.md) · Bản B6, điểm dừng của game, kết quả Win32 và đồ họa.
- [Bằng chứng B6](R32-VIVO-evidence.json) · Mã SHA-256, chương trình, kết quả và phạm vi.
- [Mẫu CPU](../engine/guest/s17_cpu.c) · 1.048.576 vòng BEXTR, cùng năm giá trị kiểm tra trên cả hai máy.
- [Mẫu tệp](../engine/guest/s17_fs.c) · 4.096 cặp FindFirstFileA và FindClose, cùng tệp 7 byte.
- [OpenTTD trên GH20](R31.5.0-GH20.md) · Bằng chứng tạo ván, lưu, đóng và mở lại.
- [So sánh kỹ thuật](R31-WINLATOR-MATRIX.md) · Đối chiếu tính năng Winlator, bản fork cũ và Vigil Engine.
- [Kế hoạch Android](R31.5.0-ANDROID-PC-PLAN.md) · Cấu trúc ứng dụng, đường mở game trực tiếp và tiêu chí thử.
- [Nhật ký S17](../../docs/R32/b6bench/results.json) · Kết quả gốc ngoài kho tại máy phát triển.
