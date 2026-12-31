# R38 · Chi phí khởi động của cache JIT

**Cập nhật trên ARM64** · [Cả hai mẫu kiểm tra JIT đã chạy trên Vivo](R38-VIGIL-PC.md). Chưa xác nhận cải thiện tốc độ game.

## Phạm vi

Log Vivo B3 của Genshin trong lượt b3history1 đo trên luồng khởi tạo từ lúc ghi lịch sử tới khi thoát. Dựng mã 354.086 µs, khôi phục 20.757 µs, đồng bộ cache lệnh 65.688 µs và liên kết 24.107 µs. Tổng 464.638 µs. Phiên này thoát 0x8FD. Các số đo chưa chỉ ra cache JIT gây lỗi thoát.

Trong [bốn lượt L trước đó](R31.5.0-CLIENT-OTG.md), thời gian JIT lần lượt 348,621 ms, 217,716 ms, 187,010 ms và 184,770 ms. Cả bốn lượt cùng mã thoát. Thiết lập, phiên bản và đường nạp dữ liệu khác B3. Không so trực tiếp hai bộ để tính mức cải thiện.

## Thay đổi

- [jit_cache.c](../engine/jit_cache.c) kiểm kê thư mục một lượt và giữ tối đa 64 tệp cũ nhất có dung lượng thực. Giữ hạn mức 1 GiB. Chỉ xét tệp thường có tên 16 ký tự hex thường do engine đặt. Bỏ qua liên kết tượng trưng, tệp đang ghi và tệp đổi inode hoặc thời gian sửa khi kiểm tra lại. Nếu còn vượt hạn mức, để lần khởi động sau dọn tiếp. Không thêm luồng nền.
- Khi bảng chỉ mục chạm mức đầy 50%, kiểm tra khóa đã có trước khi cấp bảng lớn hơn. Dịch lại cùng RIP và chế độ thứ tự bộ nhớ chỉ cập nhật offset. Khóa mới vẫn cần tăng bảng. Không đổi định dạng dữ liệu, mã ARM sinh ra hay bước xác minh mã nguồn.
- [jit_trim.c](../engine/tests/jit_trim.c) kiểm thử ổ riêng có 256 tệp, ngưỡng thu hồi, tệp đang mở ghi, tệp rỗng, tên ngoài định dạng, thư mục và liên kết. [jit_index.c](../engine/tests/jit_index.c) kiểm thử thay khóa ở ngưỡng, tăng bảng với khóa mới, đóng mở lại, thay đổi mã nguồn, từ chối đọc và nội dung cache sai.

## Đo A/B trên máy phát triển

NDK 27.1.12297006, Clang -O3, mục tiêu x86_64-linux-android29 liên kết tĩnh, chạy cục bộ trong WSL2 trên thư mục tạm Linux. Cùng bộ dữ liệu, 10 chu kỳ A–B–B–A tạo 20 mẫu mỗi phiên bản. A lấy từ tệp thực có trong vùng làm việc trước khi sửa. Trong riêng bản đo A, hạn mức được chuyển thành đối số để tránh tạo 1 GiB tệp thử. Mỗi lần chạy đếm số tệp còn lại và kiểm tra giá trị các bản ghi. Mốc thay khóa và mốc thêm khóa mới đều gọi msync và MADV_DONTNEED trước khi bấm giờ. Tổng thời gian chỉ tính hai thao tác ghi, không tính thời gian đồng bộ xen giữa. Kết quả là trung vị từng phép đo tính bằng µs, dấu âm nghĩa là nhanh hơn.

| Phép thử | Trước | Sau | Chênh lệch |
|---|---:|---:|---:|
| Quét 256 tệp, vừa đủ ngân sách | 908.5 | 1229.5 | +35.3% |
| Quét 256 tệp và thu hồi 64 tệp cũ | 41695 | 2273 | -94.5% |
| Thay khóa cũ ở mức đầy 50% | 4352 | 210.5 | -95.2% |
| Thêm khóa mới ngay sau đó | 37.5 | 3976 | +10502.7% |
| Tổng hai thao tác ghi | 4388.5 | 4180 | -4.8% |
| Mở lại chỉ mục | 4713 | 4226.5 | -10.3% |
| 32.767 lượt đọc trúng | 17472.5 | 16770 | -4.0% |
| 32.768 lượt đọc trượt | 558.5 | 608 | +8.9% |

Khi không cần thu hồi tệp, lượt quét ban đầu tăng 0.321 ms trên máy đo. Không nên quy mức lợi khi thu hồi 64 tệp cho lần mở thông thường.

Kích thước bảng sau lần thay khóa giảm từ 512 KiB xuống 256 KiB tại 32.768 khóa. Nếu thêm khóa mới, cả hai phiên bản đều lên 512 KiB. Vì vậy cần xem cả hai lần ghi để đánh giá trường hợp tăng bảng bị trì hoãn. Tổng hai lần là trung vị tổng từng lượt đo. Các số trên không suy ra FPS, thời gian mở game hay khả năng chạy trên Vivo. Chi phí dọn nhiều tệp chỉ phát sinh khi đã vượt ngân sách.

## Chạy lại

Trên Linux từ thư mục gốc kho, dùng thư mục đầu ra tạm. Giữ assert hoạt động.

~~~sh
out=$(mktemp -d)
for fixture in jit_trim jit_index
do
    cc -std=gnu11 -O3 -Iengine -Icore "engine/tests/$fixture.c" -o "$out/$fixture" || exit 1
    "$out/$fixture" || exit 1
done
~~~

Đã biên dịch cả hai bài bằng NDK cho ARM64 API 29. Cần chạy lại trên Android thật và ghép cặp mở mới, mở lại cùng APK, cùng EXE và cùng tùy chọn trên thư mục riêng trước khi công bố hiệu quả thiết bị. Dữ liệu cục bộ lưu cạnh kho tại ../docs/R38/jit/final-results.txt và ../docs/R38/jit/summary.json.
