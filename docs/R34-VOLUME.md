# R34 · Ổ đĩa và chi phí Full Driver

> [Cập nhật R34 ngày 31/12/2026](R34-DIRECT-PLAY.md) · Trên Vivo B2, cả hai biến thể đạt 39/39 kiểm tra với mỗi EXE x86 và x64. Phần dự đoán bên dưới được ghi trước khi có kết quả.

## Kết quả đối chiếu

Mẫu [r34_volume.c](../engine/guest/r34_volume.c) tạo hai tệp bằng CREATE_NEW trong thư mục làm việc trống, ghi 8.193 byte vào một tệp, mở thêm handle độc lập, truy vấn thông tin rồi đóng và xóa hai tệp do mẫu tạo. Mẫu chỉ dùng Win32 trên tệp thường. Tài khoản thử không cần quyền quản trị. Phạm vi của phép so sánh là ổ cục bộ NTFS thông thường dung lượng dưới 8 TiB, không nén, không áp hạn ngạch, và ổ khách có cùng quy ước.

| Kiến trúc Windows | Kiểm tra, hai lượt mỗi bản | Sector logic | Vật lý, hiệu năng và hiệu dụng | Mask căn chỉnh | Mã lỗi khi thiếu 1 byte |
|---|---|---:|---:|---:|---:|
| x64 | 39/39 mỗi lượt | 512 | 4096 | 3 | 24 cả ba lớp |
| x86 | 39/39 mỗi lượt | 512 | 4096 | 3 | 24 cả ba lớp |

Các số trên lấy từ ổ D của máy đối chiếu. Phép kiểm tra đối chiếu quan hệ giữa các trường thay vì bắt máy khác trả đúng số của ổ D. Mẫu kiểm tra cả dung lượng, số byte theo GetDiskFreeSpaceW và GetDiskFreeSpaceExW, thông tin tệp, cùng định danh khi mở lại, khác định danh giữa hai tệp trên cùng ổ. Không ghi serial hay định danh vào log.

### Sai khác cần tái hiện trên Vivo

Trong phiên bản [nt_core.c](../engine/nt_core.c) lúc rà soát, GetFileInformationByHandleEx xử lý lớp 18 FileIdInfo. Cả bảng need lẫn switch đều thiếu lớp 16 FileStorageInfo và 17 FileAlignmentInfo. Nhánh mặc định trả E_PARAM. Trên Windows, hai truy vấn đủ bộ đệm đều thành công. Cả lớp 16, 17, 18 trả ERROR_BAD_LENGTH (24) nếu thiếu một byte. Ứng dụng có thể dựa vào thông tin này khi chọn kích thước hoặc căn chỉnh bộ đệm đọc tệp.

P0 cho bản sửa là bổ sung hai kích thước 28 và 4 byte vào bảng need, xử lý hai truy vấn bằng thông tin hình học ổ khách nhất quán với GetDiskFreeSpaceW, khởi tạo mọi trường và giữ nguyên giới hạn bộ đệm. Không sao chép số đo ổ D để báo cho mọi thiết bị. Tận dụng thông tin đã có của handle, tránh đọc lại tệp, kết nối USB hoặc gọi dịch vụ cho từng truy vấn. Duy trì FileIdInfo ổn định kể cả khi có cache dữ liệu đọc theo vùng. Lặp lại trên cả x64 và x86 bằng cùng tệp thử.

Mã nguồn chỉ cho phép dự đoán lỗi. Chưa có số đo Vivo trong tài liệu này. [R33](R33-GENSHIN-INTERNAL.md) chưa xác định nguyên nhân 0x8FD. Chưa có chứng cứ Genshin gọi hai truy vấn này hoặc phụ thuộc vào kết quả.

## Phân biệt ổ game với Full Driver

- [ProfileEnv.kt](../android/app/src/main/kotlin/com/vigil/engine/ProfileEnv.kt) ánh xạ bit 1 sang he.driver, 2 sang he.dichvu, 4 sang VIGIL_HID_REPORTS, 8 sang ban.chung, 16 sang VIGIL_SHARED_EVENTS. [RuntimeProfiles.kt](../android/app/src/main/kotlin/com/vigil/engine/RuntimeProfiles.kt) lưu riêng theo đường dẫn game và cho kế thừa từ cấu hình PC. Khi so sánh cần ghi mặt nạ thực tế và phiên bản lõi.
- [main.c](../engine/main.c) chỉ gọi svc_boot khi bật he.dichvu và proc_parent() bằng 4. [nt_dichvu.c](../engine/nt_dichvu.c) quét danh sách dịch vụ, trả sớm nếu thiếu dịch vụ Win32 có Start bằng 2 và Type khớp 0x30. Khi cần, khóa dùng chung và chọn một tiến trình để tạo worker. enter(now()+5000) là hạn chờ khóa, chưa chứng minh thời gian chờ thực tế.
- he.driver cho phép xử lý yêu cầu driver phần mềm. [nt_driver.c](../engine/nt_driver.c) thoát sớm khỏi driver_open khi tắt. Nếu kết nối đúng thiết bị, mã mở socket và tạo luồng đọc có stack đặt 256 KiB, không thể suy ra RSS thực từ con số này. Theo [hướng dẫn thử driver](DRIVER-TINH-TRANG.md), chỉ thử với mẫu tin cậy trong môi trường riêng.
- Mã GetFileInformationByHandleEx và GetDiskFreeSpaceW được khảo sát ở trên hoạt động độc lập với hai công tắc. Không cần bật cả hai để tải dữ liệu tệp. [B6](R32-VIVO.md) ghi nhận he.driver và he.dichvu đều tắt, nên chưa có so sánh hiệu năng Full Driver từ các lượt đó.

### Đo tiếp

Dùng chương trình tin cậy và prefix thử trống. Thử lần lượt bốn tổ hợp của hai cờ he.driver và he.dichvu (0, 1, 2, 3) trong khi giữ nguyên các bit khác. So sánh trên cùng lõi và dữ liệu, tách lượt lạnh và ấm. Đo thời gian khởi động, thời gian chờ khóa dịch vụ, số luồng, RSS/PSS và thời gian đọc theo vùng. Muốn kết luận về FPS cần cảnh dựng thực với thời gian khung hình p50/p95 và nhiệt độ tương đương. Mẫu dưới đây chỉ đo đúng sai API, runner R32 đặt VIGIL_SHARED_EVENTS=1 và không chọn chế độ Full Driver của giao diện.

## Tái lập

PowerShell tại gốc kho. Cần thư mục đầu ra chưa tồn tại. Có thể bỏ dòng build khi dùng lại EXE đã chạy trên Windows.

~~~powershell
$vol = 'D:\Vivo\docs\R34\vol'
.\tools\build_r34_volume.cmd $vol
$apk = 'D:\Vivo\docs\R33\A2\engine.apk'
$serial = (adb -d get-serialno).Trim()
foreach ($arch in 'x64','x86') {
    python tools/r32_parity.py --apk $apk --serial $serial --exe-dir "$vol\$arch" --out "$vol\A2-$arch" --windows "r34_volume_$arch"
}
~~~

Với bản sửa, thay đường dẫn APK và dùng tên thư mục kết quả mới. Trên mỗi kiến trúc yêu cầu QA R34_VOLUME checks=39 errors=0, mã thoát 0 và danh sách issues trống cho cả hai hệ. Tìm dòng FAIL class=16, FAIL class=17 và short class=... để phân biệt thiếu xử lý với sai mã lỗi. Mẫu có thể chạy ít hơn 39 phép nếu truy vấn chính thất bại và các kiểm tra phụ bị bỏ qua.

| EXE | SHA-256 bản Windows đã chạy |
|---|---|
| r34_volume_x64.exe | aeed4dbe0bbba3d0ef00ed4f84a26753431b25a7442081996cc51ec8a54515ff |
| r34_volume_x86.exe | be2518d4e7d877e68ef2834984fe0691a0e2d586db6d75f53b77c6e5d3c7fee0 |
