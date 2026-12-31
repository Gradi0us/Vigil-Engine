# R21 · Đối chứng khởi động game

## Genshin Impact mở trực tiếp từ OTG

Mốc tham chiếu là hai lượt chạy trong report635.json, sau khi Android đã gắn lại ổ ngoài. Đối chiếu tệp môi trường thực tế để phân biệt Auto và Full Driver. Ở Auto, ba cờ he.driver, he.dichvu, ban.chung đều bằng 0. Ở Full, cả ba bằng 1 và bật VIGIL_SHARED_EVENTS. Cả hai có VIGIL_HISTORY=1.

| Bản 635 | Từ image đến exit | Mã thoát | getaddrinfo | connect | send | recv | select | LoadLibraryExW |
|---|---:|---|---:|---:|---:|---:|---:|---:|
| Auto | 3.371 ms | 0x8FD | 2 | 4 | 17 | 72 | 92 | 17 |
| Full Driver | 2.967 ms | 0x8FD | 2 | 4 | 14 | 90 | 94 | 17 |

Mỗi cấu hình chỉ có một lượt. Chênh lệch 404 ms là thời gian đến khi thoát. Không có căn cứ kết luận Full Driver tải nhanh hơn. Hai lượt cùng mã cho thấy chuyển cấu hình vẫn chưa đủ để mở game. Số lần gọi hàm không chứng minh giao dịch ứng dụng thành công, không xác định DLL bị thiếu và không cho biết lý do ứng dụng trả mã này. Không suy ra lỗi DirectX từ việc thiếu mốc D3D trong các bộ đếm hiện có. HoYoPlay chạy riêng nên mốc chờ của launcher không giải thích trực tiếp hai lần thoát sau khoảng ba giây.

## Đo lại bản 636

Sau khi chạy đủ sáu lượt đan xen Auto và Full từ tools/vivo_r21.py, thực hiện tại thư mục dự án.

~~~powershell
python tools/compare_game21.py ../docs/R1818 | Set-Content ../docs/R1818/game636-summary.json -Encoding ascii
~~~

Mỗi mảng api_counts chứa số lần gọi ở bản 635 rồi ba lượt cùng cấu hình trên bản mới. Giá trị null cho biết thiếu số đo. Công cụ yêu cầu sáu phiên khác nhau, cùng SHA-256 APK, nguồn OTG, cờ môi trường và cấu hình khớp. Chỉ tính chênh lệch trung vị nếu cả ba lần đều đo được cùng mã thoát với bản trước. Một phiên không còn mã 0x8FD cần kiểm tra ảnh và tiến trình. Chỉ công nhận màn hình đăng nhập khi có bằng chứng hiển thị. Thời gian dừng sớm và số lần gọi API không phải chỉ số FPS.

## Đối chứng khác

Elden Ring trên cùng ổ đã đến màn hình Press any button ở giây 90 bản 635. Đây là đối chứng đọc được một game khác trên cùng ổ. Chưa xác minh toàn bộ dữ liệu Genshin. OpenTTD cung cấp đối chứng lưu trữ trong máy. Với HoYoPlay, đối chiếu riêng thời gian chờ socket, xác minh chứng chỉ và callback theo phiên trong R21-NETWORK-DIAGNOSIS.md. Chỉ so sánh hành vi API bằng chương trình độc lập có cùng đầu vào trên Windows và Vigil. Không thay đổi tệp game, chính sách TLS hay mã thoát.
## Kết quả bản 636 trên Vivo

| Cấu hình | Từ nạp ảnh thực thi tới thoát (ms) | Trung vị | Mã thoát |
|---|---|---:|---|
| Auto | 3854, 3822, 3826 | 3826 | 0x8FD cả ba |
| Full Driver | 3819, 3838, 3764 | 3819 | 0x8FD cả ba |

Sáu phiên khác nhau cùng APK. Không tới đăng nhập. Chênh lệch trung vị giữa hai cấu hình chỉ 7 ms. Không có cải thiện về khả năng vào game. Mốc 635 chỉ có một phiên mỗi chế độ. Lần khởi chạy đối chứng game trên Windows bị hủy tại yêu cầu nâng quyền, nên không có phiên PC mới để so với game. Các bài tham chiếu API trên Windows được chạy độc lập.
