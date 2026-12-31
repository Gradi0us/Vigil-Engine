# R31.4.7 preview · Kiểm thử game trên Vivo · Build 664

Ngày 29/12/2026. Mỗi lượt đối chiếu SHA-256 của APK trên máy với bản preview. Dùng cấu hình hiện có, OpenTTD ở bộ nhớ trong, các game khác trên OTG. Mốc thời gian là lúc lấy ảnh kể từ lệnh mở, có thể trễ hơn lúc game bắt đầu hiển thị.

| Game | Hình ảnh và thao tác | Kết thúc |
|---|---|---|
| OpenTTD 15.3 | 2 lần thấy menu và thành phố chuyển động ở các mẫu 12–25 giây. Giữ nguyên hộp thoại khảo sát. | Không ghi nhận ngoại lệ trong hai log. |
| The Witcher 3 DX11 | 15 giây còn đen, 45 giây thấy intro. Space và Enter chuyển qua phần giới thiệu đến hộp thoại chia sẻ dữ liệu. D3D11 tạo thiết bị thành công với FL11_0. | Vigil cắt tiến trình sau 3 giây chờ đóng. |
| The Witcher 3 DX12 | Lần đầu nhận phím, hiện menu thiết lập ở giây 90. | Gần lúc đóng có lỗi đọc bộ nhớ 0xc0000005 tại witcher3.exe+0x8302ac. CrashReporter gặp 0x80131700 sau đó. |
| Elden Ring | Mẫu 45 giây còn đen, 90 giây hiện Press Any Button. | Vigil cắt tiến trình sau 3 giây chờ đóng. |

Cả hai bản The Witcher 3 đưa ra thông báo game đã đặt lại thiết lập mặc định sau cập nhật. Chưa xác minh thiết lập chia sẻ dữ liệu cuối cùng. Không chủ động chọn đồng ý hay tải bản lưu.


## Đối chứng và ưu tiên

1. HuKhong từ OTG dừng tại cảnh báo .NET. Đã chọn Vẫn mở, Vigil có thể ghi nhớ xác nhận này cho EXE. Log xác nhận PlayHuKhong.exe thoát 0x80131700 vì thiếu .NET Framework. Chưa tới Java. Ưu tiên kiểm tra CLR bằng ứng dụng C# nhỏ rồi kiểm tra launcher gọi Java và các đường dẫn Gradle.
2. DX12 lần hai không gửi phím, phim vẫn chạy ở 125 giây, không thấy ngoại lệ trên khi đóng. Cần so sánh nhiều lần ở cùng menu, tách thao tác đóng khỏi thời gian chờ. Kiểm tra giải phóng tài nguyên khi đóng DX11 và Elden Ring trước khi thay đổi thời hạn 3 giây.
3. Chưa xác minh tải bản lưu hoặc FPS gameplay. Các giá trị RSS trong JSON là đỉnh tổng RssAnon và RssFile cùng mẫu, không đại diện toàn bộ bộ nhớ GPU hay mức dùng của cả cây tiến trình. FL11_1 và Genshin cần kiểm chứng riêng.

APK có SHA-256 bd4844237ac6339f967b61f58f3a621c7f34124736350c5afb267d8727f0f3ff
