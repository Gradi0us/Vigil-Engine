# R18.6 Preview 518 — 28/12/2026

Genshin PC 7.3.0 vẫn dừng trước Unity trên Vivo. Không đạt G2. APK com.vigil.engine đã cài, cấu hình gốc đã phục hồi. Không sửa tệp game. SHA256 c1e7b91a3b415f9773c84e6b5476ec06ecdf409d84bf2763ad2bdbbffc50c482.

## PC

tools/session186.py cần psutil. Dùng python tools/session186.py OUT --limit 7200 trước khi mở game, OUT phải mới. Ghi bộ đếm tiến trình và trạng thái dịch vụ, không ghi nội dung tài khoản. --existing-log chỉ lấy mốc từ log hiện tại. Mốc tính theo dòng timestamp gần nhất, không đồng bộ tuyệt đối với thời gian phát hiện PID.

Phiên cũ từ ghi log tới Application will quit dài 1404,927 s. Phiên trực tiếp PID 38640 ghi 112,469 s sau phát hiện, Unity và Direct3D cùng mốc 1,243 s tính từ đầu log, Set Game Version 18,703 s. Cửa sổ còn phản hồi khi kiểm tra cuối. Bộ ghi hết thời gian trước lúc game đóng. Không ghép hai phiên.

## Vivo

Build 517 thiếu asset QA. Build 518 khắc phục và kiểm thử thành công. tools/build186.py biên dịch ref185fs cho bản debug và xác minh nội dung APK. Ghi đường dẫn tuyệt đối EXE vào files/qa186.request của app debug rồi mở lạnh MainActivity. Xem files/qa186.json. UID 10016 đọc chữ ký MZ và byte cuối của game, 105/105 nội bộ và 105/105 trên OTG bằng thư mục thử riêng, đã dọn sạch. Không kết luận toàn bộ dữ liệu game đều truy cập được.

tools/reference19.py chạy 1095 ca khớp Windows ở mỗi chế độ Standard và Full, trong đó có 11 ca mới, chưa đủ 1500. Sửa chuẩn hóa thư mục tạm, dự phòng USERPROFILE, xử lý chdir thất bại. Lịch sử tùy chọn bổ sung thống kê theo luồng và nhóm, không ghi đối số. Auto PID 16282 sau 3347 ms và Full PID 16859 sau 3215 ms đều thoát 0x901. Mỗi phiên xuất 6/6 nhóm đã đặt chỗ, không báo mất sự kiện trong bộ đếm. Điều này không đảm bảo pipe Android lưu đủ mọi dòng.

## Tồn đọng

- GetEnvironmentVariableA 203, CryptQueryObject 2, CreateFileW 3, GetConsoleScreenBufferInfo 6, connect/recv 10035 là ứng viên. Chưa xác định thao tác nào bắt buộc hoặc đã phục hồi. Ưu tiên probe độc lập cho đường dẫn tương đối, tệp vắng mặt và socket nonblocking. Không suy ra thiếu driver.
- Chưa hoàn thiện DLL search order, ghi báo cáo độc lập per-PID trước khi đóng, phân loại lỗi đã phục hồi, 405 ca còn lại và ba cặp A/B. Chưa có phiên PC mới trọn vẹn. Chưa nghiệm thu menu 60 giây. Giữ preview, chưa phát hành.
