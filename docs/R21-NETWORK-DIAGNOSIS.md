# R21 · Kiểm tra đường chứng chỉ của HoYoPlay

R20.0.1 từng nhận được dữ liệu mạng trước khoảng chờ 30 giây. Bài WinHTTP độc lập thành công chưa chứng minh Sophon dùng cùng thư viện, kết nối hay chính sách xác minh.

## Thay đổi

- Trong `nt_them_mang2_cert.c`, khi duyệt kho phẳng, lưu vị trí trước và kiểm tra lại đúng con trỏ dưới khóa. Duyệt n chứng chỉ ổn định mất O(n) thay vì O(n²). Khi vị trí thay đổi hoặc kho có kho con, vẫn tìm theo ngữ cảnh và DER như cũ. Chưa có số đo cho thấy bước này gây ra khoảng chờ.
- Với `VIGIL_HISTORY=1`, tìm `[R21CERT]` trong stderr. Ghép theo PID và id, tối đa 80 cặp mỗi tiến trình. Mốc ms dùng CLOCK_MONOTONIC như log socket R194. Không lưu tên máy chủ, chứng chỉ hay nội dung trao đổi.
- `chain` trả cờ lỗi tin cậy, `policy` trả mã chính sách, cả hai trả GetLastError nếu API thất bại. `schannel` trả SECURITY_STATUS của InitializeSecurityContext. 00090312 là yêu cầu tiếp tục bắt tay. Không thay đổi xác minh TLS.

## Đối chiếu

Chạy `engine/guest/ref643.c` đã biên dịch với winhttp.lib và crypt32.lib. Windows x64 duyệt ROOT 10 lần ổn định, mỗi lượt 60 chứng chỉ. TLS 1.2 và 1.3 cùng trả HTTP 200, kiểm tra tên đúng trả 0 và tên sai trả 800b010f. Số chứng chỉ có thể khác trên Android. Đối chiếu các dòng QA643 và mã thoát 0. NDK Clang đã kiểm tra cú pháp ARM64 với C11, -Wall và -Wextra.

Khi thử launcher, đối chiếu thời gian từng cặp với khoảng chờ socket theo PID. Nếu các cặp đều kết thúc nhanh, kiểm tra tiếp I/O và lịch đánh thức luồng. Nếu thiếu sự kiện, kiểm tra tiến trình con, giới hạn log và khả năng dùng thư viện TLS riêng. Không suy ra nguyên nhân của lỗi 0x8FD từ kết quả WinHTTP.
## DNS và kết nối trực tiếp trên Vivo

Chạy `python tools/resolver21.py` ở thư mục dự án khi chỉ có một thiết bị ADB. Chương trình Android độc lập hỏi DNS mặc định, Google và Cloudflare qua DNS-over-HTTPS ở hai nhánh sau. Mỗi lượt lấy địa chỉ đầu tiên và kết nối đến sg-downloader-api.hoyoverse.com với tên máy chủ gốc, xác minh TLS và GET /downloader/sophon/api/getParamsConfig. Không gửi tài khoản hay token. Chỉ ghi thời gian và HTTP status vào báo cáo.

| Phép thử | HTTP 200 | Phân giải (ms) | TLS (ms) |
|---|---:|---:|---:|
| DNS Android | 3/3 | 0–3 | 8–165 |
| Google DoH | 3/3 | 35–183 | 7–74 |
| Cloudflare DoH | 3/3 | 50–196 | 31–56 |

Android có thể dùng cache. DoH bao gồm chi phí kết nối HTTPS đến resolver. Không dùng các số này để xếp hạng dịch vụ. WinHTTP trong Vigil và Windows đều nhận HTTP 200 ở cùng đường dẫn với TLS 1.2 và 1.3. Tên sai bị từ chối với 800b010f. Bật ghi log trên ref643 xác nhận hai lần dựng chuỗi chứng chỉ mất 3 và 2 ms.

Chưa thấy bằng chứng DNS gây ra 30 giây chờ ở endpoint này. Kiểm tra đường đi riêng của launcher vẫn cần thiết. Không đổi DNS toàn máy, không bật VPN, không thay đổi trạng thái Wi-Fi. Kiểm tra này đo kết nối đến một API công khai, chưa kiểm tra nội dung phản hồi, đăng nhập, mọi CDN hoặc toàn bộ phiên Sophon.
## HoYoPlay cài trong máy và game trên OTG

| Lượt 120 s | Socket im sau nhận / quan sát | hyp.exe | hyphelper.exe | Trung vị im (ms) | WinHTTP TLS tối đa (ms) |
|---|---:|---:|---:|---:|---:|
| 1 | 58/70 | 23 | 35 | 29.994 | 16 |
| 2 | 57/69 | 23 | 34 | 29.993 | 14 |
| 3 | 60/70 | 25 | 35 | 29.993 | 19 |

Cả ba ảnh cuối đều hiện Waiting. Mỗi phiên có bốn callback -1 và một callback -2. Các lượt WinHTTP TLS ghi được đều thành công. Không có sự kiện R21CERT từ các phiên launcher, dù ref643 kích hoạt được phép đo này. Không gán các socket cho một máy chủ cụ thể vì log không lưu địa chỉ đích. Chưa xác định được thành phần tạo ra thời hạn 30 giây. Đây là khoảng từ lần nhận cuối đến khi đóng, không phải thời gian phân giải DNS.

Đo tiếp bằng ứng dụng mẫu dùng TLS riêng qua Winsock. Đối chiếu đường đọc không chặn, WSAEventSelect, AFD và IOCP với Windows khi máy chủ chia phản hồi nhiều lần. Ghi thời điểm đăng ký, báo sẵn sàng, lấy completion, hủy và đóng theo mã socket. Bắt đầu với hyphelper.exe vì có nhiều socket chờ nhất. Giữ xác minh chứng chỉ và thời hạn của ứng dụng.
