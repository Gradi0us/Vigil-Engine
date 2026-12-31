# R32 · Đọc lại các mốc khởi động Windows trên Vivo

**Chưa xác nhận Genshin vào màn hình đăng nhập.** Công cụ đọc lại dữ liệu [S15](R31.5.0-S15.md) của bản 675. Đây là mốc đối chiếu cho lần thử R32 tiếp theo. Công cụ chạy trên máy tính, không cần kết nối điện thoại.

[Đã chạy lại trên B6](R32-VIVO.md) sau khi đọc được OTG. Hai lượt trực tiếp vẫn thoát 0x8FD. Các số dưới đây thuộc S15.

## Kết quả khi đọc lại S15

| Chỉ dấu trong một báo cáo | EXE từ USB, mã 0x8FD | Phiên HoYoPlay HYPB, mã 0x8FD |
| --- | ---: | ---: |
| Tạo cửa sổ cấp cao nhất | 0 | 0 |
| Vào hàm tạo DXGI factory | 0 | 0 |
| Vào hàm tạo thiết bị đồ họa | 0 | 0 |
| Gọi mở output_log.txt | 0 | 0 |
| DNS thành công | 2 | 2 |
| Số lần gửi có dữ liệu | 10 | 10 |
| Số lần nhận có dữ liệu | 72 | 62 |

HYPB còn sáu báo cáo có mã thoát 0. Hai trong sáu báo cáo ghi nhận tạo thiết bị đồ họa thành công. Không cộng chúng vào dòng 0x8FD. Báo cáo API không ghi tên tiến trình, còn tệp sự kiện HYPB trống. Vì vậy chưa thể gán từng báo cáo cho launcher, game hay tiến trình phụ. Màn hình launcher ở giây 12 chỉ xác nhận launcher đã hiện lại.

Hai lượt ghi lịch sử trực tiếp khác kết thúc bằng ExitProcess với cùng mã 2301 (0x000008FD), sau 3.148 và 3.381 mili giây kể từ mốc nạp ảnh EXE. Bộ đếm mạng chỉ ghi nhận trao đổi dữ liệu. Chưa có bằng chứng xác định nguyên nhân thoát.

## Chạy từ thư mục gốc dự án trong PowerShell

~~~powershell
python -B -m unittest discover -s tools -p 'test_r32_startup.py'
$qa = '..\docs\R1818\r31-675'
$hyp = "$qa\driver675\r315S15HYPB"
$inputs = @(
  '--direct', "$qa\r315S15audit.apis.json",
  '--hoyoplay', "$hyp.api.json",
  '--events', "$hyp.events.json",
  '--history', "$qa\r315S15hist.log",
  '--history', "$qa\r315S15histB.log"
)
python -B tools/r32_startup.py @inputs
~~~

Chỉ cần truyền các tệp sẵn có. Khi so sánh bản mới, chọn tệp API và sự kiện của cùng một phiên launcher. Lệnh không tự kiểm tra hai tệp có cùng phiên hay không.

- Trong direct và hoyoplay_session, đọc từng phần tử reports riêng. exit_counts đếm số báo cáo theo mã thoát Windows đầy đủ. Thứ tự phần tử không xác định quan hệ cha con.
- Trong stages, số 0 chỉ áp dụng cho hàm được đo. Trường vắng mặt nghĩa là thiếu dữ liệu. graphics_device_entered đếm lượt vào hàm, graphics_device_calls đếm lượt hàm trả về và graphics_device_ok đếm lượt thành công.
- Trong launcher_notices, child_exit là sự kiện tiến trình con thoát. restore_request là yêu cầu khôi phục giao diện. Nếu dropped lớn hơn 0, một số sự kiện đã mất. Muốn xác nhận giao diện đã trở lại cần đối chiếu màn hình riêng.
- Mỗi tệp lịch sử trực tiếp tạo một phần tử direct_history. Công cụ từ chối lịch sử có nhiều cặp nạp và thoát. Lệnh trả 0 khi đọc thành công, kể cả khi chương trình Windows thoát với mã khác 0.

Chỉ chia sẻ JSON đã lọc sau khi kiểm tra. Giữ log gốc, ảnh, đường dẫn và dữ liệu tài khoản trên máy.
