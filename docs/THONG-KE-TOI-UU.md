# Thống kê các lớp tối ưu của Vigil Engine

Các dòng của bảng do `tools/thongke.py` đo ngày 24/12/2026; phần ghép và ghi chú bên dưới viết tay. Chạy lại lệnh đó sẽ ghi đè cả tệp.

- **Máy đo:** Intel(R) Xeon(R) Processor @ 2.30GHz, 4 nhân, tải lúc bắt đầu 50.7 và lúc xong 51.4. Bản ARM64 chạy qua qemu. GPU là bộ vẽ bằng CPU (lavapipe). **Không phải điện thoại.**
- **Cách đo:** mỗi bài chạy tắt rồi bật xen kẽ (A B B A), tối đa 4 cặp. Số trong ô là trung vị, trong ngoặc là khoảng giữa của các lần đo. Các lớp khác để đúng mặc định.
- **Chênh âm là tốt:** ít thời gian, ít CPU hay ít lệnh hơn. Trong ngoặc là cặp thấp nhất và cao nhất.
- **"Nhiễu, chưa kết luận"** nghĩa là các cặp không cùng chiều, đừng đọc con số đó thành lãi hay lỗ. Ô trống là chưa đo, không phải bằng 0.

| Lớp | Việc nó làm | Bài đo | Tắt | Bật | Chênh | Độ tin | Số lần dùng tới | Phải đo trên điện thoại |
|---|---|---|---|---|---|---|---|---|
| `mem.heap` | HeapAlloc có ngăn riêng cho từng luồng, không giành khóa (mặc định bật) | HeapAlloc ở 4 luồng, bản x64 | 3103 ns (3053 đến 3153) | 3072 ns (2848 đến 3296) | -1,0% (-17 đến +8) | nhiễu, chưa kết luận (3/4) | 4 | nên: khóa đắt hơn trên chip nhiều cụm nhân |
| `mem.heap` | HeapAlloc có ngăn riêng cho từng luồng, không giành khóa (mặc định bật) | HeapAlloc ở 4 luồng, bản ARM64 qua qemu |  |  |  | chưa đo lượt này |  | nên: khóa đắt hơn trên chip nhiều cụm nhân |
| `mem.thang` | GPU đọc thẳng vùng CPU vừa ghi, bỏ một lần chép khi máy dùng chung bộ nhớ (mặc định bật) | khối xoay Direct3D 11, bản x64 | 0,432 s CPU (0,426 đến 0,437) | 0,455 s CPU (0,444 đến 0,466) | +5,4% (-1 đến +13) | nhiễu, chưa kết luận (3/4) | 2 | có: ở đây GPU giả bằng CPU, không có bộ nhớ ngăn (tile) |
| `io.thumuc` | nhớ danh sách thư mục, khỏi dò hoa thường mỗi lần mở tệp (mặc định bật) | mở 2.000 lần tệp gõ sai hoa thường, bản x64 | 1416 µs (1302 đến 1530) | 314 µs (292 đến 335) | -77,9% (-86 đến -69) | chắc (4/4 cặp cùng chiều) | 2.482 | nên: bộ nhớ máy chậm hơn |
| `io.doctruoc` | đọc trước tệp khi thấy đọc tuần tự (mặc định tắt) | đọc tuần tự 32 MB, bản x64 | 1,72 ms (1,47 đến 1,97) | 1,26 ms (1,22 đến 1,30) | -26,8% (-38 đến +19) | nhiễu, chưa kết luận (3/4) | 12 | có: tệp vừa ghi nằm sẵn trong RAM, không thấy được độ trễ của bộ nhớ máy |
| `gpu.gop` | gộp các lượt vẽ cùng đích (mặc định bật) | khối xoay Direct3D 11, bản x64 | 0,376 s CPU (0,371 đến 0,381) | 0,404 s CPU (0,362 đến 0,446) | +7,3% (-6 đến +20) | nhiễu, chưa kết luận (2/4); bài này chưa dùng tới lớp | 0 | có: ở đây GPU giả bằng CPU, không có bộ nhớ ngăn (tile) |
| `gpu.nap` | không nạp và không lưu ảnh khi không ai cần nội dung cũ (mặc định bật) | khối xoay Direct3D 11, bản x64 | 0,404 s CPU (0,402 đến 0,407) | 0,403 s CPU (0,399 đến 0,406) | -0,5% (-4 đến +5) | nhiễu, chưa kết luận (3/4); bài này chưa dùng tới lớp | 0 | có: ở đây GPU giả bằng CPU, không có bộ nhớ ngăn (tile) |
| `gpu.rao` | rào chắn đúng tầng cần, gộp lại một chỗ (mặc định bật) | khối xoay Direct3D 12, bản x64 |  |  |  | chưa đo lượt này |  | có: ở đây GPU giả bằng CPU, không có bộ nhớ ngăn (tile) |
| `gpu.nen` | giữ ảnh ở dạng nén của GPU, chỉ mở khi thật sự cần (mặc định bật) | khối xoay Direct3D 11, bản x64 |  |  |  | chưa đo lượt này |  | có: ở đây GPU giả bằng CPU, không có bộ nhớ ngăn (tile) |
| `gpu.shader` | rút gọn shader sau khi dịch: bỏ lệnh thừa, tính sẵn hằng (mặc định bật) | khối xoay Direct3D 11, bản x64 |  |  |  | chưa đo lượt này |  | có: ở đây GPU giả bằng CPU, không có bộ nhớ ngăn (tile) |
| `gpu.trung` | bỏ trạng thái và descriptor đặt lại y như cũ (mặc định bật) | khối xoay Direct3D 9, bản x64 |  |  |  | chưa đo lượt này |  | có: ở đây GPU giả bằng CPU, không có bộ nhớ ngăn (tile) |
| `nhip.deu` | giãn đều lúc đưa khung lên màn hình (mặc định bật) | khối xoay Direct3D 11, hai khung liền nhau lệch, bản x64 |  |  |  | chưa đo lượt này |  | có: cần màn hình thật |
| `nhip.ngu` | luồng quay vòng chờ thì cho ngủ, nhường nhân cho luồng có việc (mặc định bật) | 8 luồng việc trên 4 nhân: CPU đốt mỗi khung, bản x64 | 10,88 ms (8,04 đến 13,73) | 8,39 ms (8,28 đến 8,50) | -23,0% (-50 đến +35) | nhiễu, chưa kết luận (2/4) | 12.011 | nên: điện và nhiệt chỉ đo được trên máy thật |
| `nhip.ngu` | luồng quay vòng chờ thì cho ngủ, nhường nhân cho luồng có việc (mặc định bật) | 8 luồng việc trên 4 nhân: độ dài khung, bản x64 | 22,36 ms (20,81 đến 23,92) | 16,82 ms (16,64 đến 17,01) | -24,8% (-35 đến +1) | nhiễu, chưa kết luận (2/4) | 8.701 | nên |
| `nhip.ngu` | luồng quay vòng chờ thì cho ngủ, nhường nhân cho luồng có việc (mặc định bật) | 8 luồng việc trên 4 nhân: việc xong rồi luồng chính biết sau, bản x64 | 112 µs (8,60 đến 216) | 32,40 µs (15,70 đến 49,10) | -71,2% (-93 đến +471) | nhiễu, chưa kết luận (1/2) | 11.007 | nên |
| `nhip.ngu` | luồng quay vòng chờ thì cho ngủ, nhường nhân cho luồng có việc (mặc định bật) | hỏi một tín hiệu liên tục: CPU đốt mỗi lượt chờ 3 ms, bản x64 |  |  |  | chưa đo lượt này |  | nên |
| `nhip.ngu` | luồng quay vòng chờ thì cho ngủ, nhường nhân cho luồng có việc (mặc định bật) | hỏi một tín hiệu liên tục: độ trễ thức dậy, bản x64 |  |  |  | chưa đo lượt này |  | nên |
| `nhip.ngu` | luồng quay vòng chờ thì cho ngủ, nhường nhân cho luồng có việc (mặc định bật) | quay vòng hỏi giờ 2 ms: CPU đốt, bản x64 |  |  |  | chưa đo lượt này |  | nên |
| `nhip.ngu` | luồng quay vòng chờ thì cho ngủ, nhường nhân cho luồng có việc (mặc định bật) | quay vòng hỏi giờ 2 ms: lố mốc, bản x64 |  |  |  | chưa đo lượt này |  | nên |
| `nhip.nop` | gộp các lần nộp lệnh nhỏ cho GPU (mặc định bật) | khối xoay Direct3D 11, số lần nộp mỗi khung, bản x64 |  |  |  | chưa đo lượt này |  | có: ở đây GPU giả bằng CPU, không có bộ nhớ ngăn (tile) |

## Đọc bảng này

- Đây là lượt thử cuối giờ, lúc 15 người cùng dịch mã trên máy 4 nhân (tải 30 đến 50). Chỉ dòng ghi "chắc" mới dùng được. Phải chạy lại `tools/thongke.py --vong 8` khi máy rảnh rồi mới đổi mặc định của lớp nào.
- Bảng ghép từ hai lượt chạy: các dòng `nhip.ngu` đo lúc 09:23, các dòng khác lúc 09:20, trên hai bản dựng khác nhau của cùng cây mã. Các lớp `cpu.*` chưa đo được trong lượt này.

### Đo riêng `nhip.ngu`

Bản x64 (thông dịch), 09:00, tải 11, 3 cặp, cả 3 cùng chiều. Đo trước khi sửa lần cuối nt_thread.c:

| Lớp | Bài đo | Tắt | Bật |
|---|---|---|---|
| `nhip.ngu` | hỏi một tín hiệu liên tục: CPU đốt mỗi lượt chờ 3 ms | 2,63 ms | 0,62 ms |
| `nhip.ngu` | hỏi một tín hiệu liên tục: độ trễ thức dậy | 4,1 µs | 6,8 µs |

**Bản ARM64 qua qemu thì chưa thấy lợi** (09:23, chỉ 1 lượt tắt và 1 lượt bật, 20 mẫu): CPU mỗi lượt chờ 3,14 ms khi tắt, 3,41 ms khi bật; độ trễ thức dậy 9,1 µs thành 66,6 µs. Lớp gần như không ngủ được (184 giấc, tổng 1,1 ms). Nghi do ngưỡng 2 µs giữa hai vòng quá ngắn dưới qemu, chưa kiểm. Chưa đo được trên điện thoại thì nên để mặc định tắt.

### Nhạc trưởng (`tests/nhac_thu.c`, đồng hồ giả, 60 lượt)

Năm công tắc giả (lợi 6%, vô ích, hại 25%, lợi khi tắt 5%, hại 2%): chọn đúng cả năm 60/60 lượt, mở lại dùng ngay kết quả cũ 60/60 lượt.
