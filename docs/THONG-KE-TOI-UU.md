# Thống kê các lớp tối ưu của Vigil Engine

Đo ngày 24/12/2026 sau vòng viết thứ sáu, lúc máy rảnh. Máy: Xeon 2,3 GHz, 4 nhân. Bản ARM64 chạy qua qemu, GPU là bộ vẽ bằng CPU (lavapipe). **Không phải điện thoại: đọc bảng này để biết lớp nào làm việc, đừng đọc thành FPS.**

Cách đo: tắt rồi bật xen kẽ, 4 cặp, trung vị. "Chắc" là cả bốn cặp cùng chiều hoặc là số đếm. Chạy lại: `python3 tools/thongke.py --may x64 --vong 4 --lop <tên>`.

## 1. Lợi rõ ngay trên máy tính

| Lớp | Mặc định | Bài đo | Tắt | Bật | Chênh |
|---|---|---|---|---|---|
| `mem.tra` trả vùng RAM đã bỏ | bật | heap thả rồi để yên 9 giây | 223 MB | 59 MB | -74% |
| `mem.tra` | bật | 64 luồng ngủ 8 giây | 61,5 MB | 33,7 MB | -45% |
| `mem.motban` ảnh chỉ giữ một bản | bật | 200 khung, lúc yên | 320 MB | 71 MB | -78% |
| `mem.motban` | bật | 300 ảnh RGBA 1024 | 1.984 MB | 1.607 MB | -19% |
| `mem.motban` | bật | 300 ảnh BC7 1024 | 640 MB | 457 MB | -29% |
| `mem.motban` | bật | 2.000 buffer nhỏ | 64 MB | 20 MB | -69% |
| `mem.tepgpu` tệp đi thẳng vào GPU | bật | DirectStorage 64 MB, RAM thêm | 24,3 MB | 0,3 MB | -99% |
| `mem.tepgpu` | bật | DirectStorage 64 MB, tốc độ chép | 4.160 MB/s | 11.587 MB/s | gấp 2,8 |
| `mem.heap` heap không giành khoá | bật | cấp phát ở 4 luồng | 218 ns | 132 ns | -39% |
| `io.thumuc` nhớ danh sách thư mục | bật | mở tệp gõ sai hoa thường | 138 µs | 32 µs | -77% |
| `cpu.cache` lưu mã đã dịch | bật | mở lại chương trình, số lệnh ARM | 20,3 triệu | 17,2 triệu | -15% |
| `cpu.chep` nhận ra vòng chép | bật | vòng chép viết tay, lệnh mỗi byte | 5,50 | 0,17 | -97% |
| `nhip.ngu` luồng quay vòng thì ngủ | tắt | chờ một tín hiệu 3 ms, CPU đốt | 3,09 ms | 0,67 ms | -78% |

DirectStorage so với cách game thường làm (ReadFile, memcpy, upload): 1.324 tới 1.661 MB/s và tốn thêm 54 tới 65 MB RAM. Tệp nằm sẵn trong bộ đệm của máy nên đây là chi phí chép, không phải tốc độ đĩa.

## 2. Có lợi ở bài riêng, đo ở vòng trước, máy có tải

| Lớp | Mặc định | Bài đo | Tắt | Bật |
|---|---|---|---|---|
| `mem.motban` với texture MANAGED của Direct3D 9 | bật | 300 ảnh DXT5: RAM | 839 MB | khoảng 590 MB |
| | | 300 ảnh DXT5: nạp lâu hơn | 4,1 s | 5,0 s |
| `gpu.gop`, `gpu.nap` | bật | cảnh nhiều lượt vẽ: số lượt | 12 | 5 |
| | | ước tính MB đọc ghi bộ nhớ ngăn mỗi khung | 33 và 41 | 6 và 11 |
| `gpu.trung` | bật | Direct3D 12, 5.000 pipeline | 6,7 tới 8,9 s | 0,16 tới 0,18 s |
| `gpu.shader` | bật | số lệnh shader từ HLSL | | -66% |
| `gpu.cache` | bật | tạo một pixel shader từ lần thứ hai | 0,08 ms | 0,01 ms |

## 3. Chưa thấy lợi, hoặc có giá phải trả

| Lớp | Mặc định | Kết quả | Nên làm gì |
|---|---|---|---|
| `mem.khe` dọn RAM trong khe trống | bật | Máy có tải, khung nặng: khung quá 16,7 ms từ 62 còn 9 trên 270. Máy rảnh: không khác (1 so với 2 trên 432), thời gian dựng hình 6,98 còn 5,81 ms | Đo trên Vivo |
| `mem.thang` GPU đọc thẳng vùng CPU ghi | bật | Khối xoay Direct3D 11 tốn thêm 6,5% CPU | Đo trên Vivo, không lợi thì tắt |
| `gpu.shader` | bật | Khối xoay Direct3D 11 tốn thêm 3,4% CPU vì phải rút gọn shader lúc mở | Có lợi khi shader nặng và khi `gpu.cache` đã có |
| `mem.motban` | bật | DXT5 nạp chậm hơn khoảng 1 giây trên 300 ảnh, khoá đọc lại chờ GPU 6 ms | Chấp nhận đổi lấy RAM |
| `nhip.ngu` | tắt | Bớt CPU nhưng thức dậy trễ hơn: 4 thành 18 µs, việc nhiều luồng 2 thành 42 µs | Chỉ bật nếu Vivo nóng vì quay vòng |
| `mem.nguoi` đẩy phần nguội ra swap | tắt | Chưa chứng minh được lợi | Vivo thiếu RAM mới là nơi quyết |
| `mem.tranglon` | tắt | Đọc rải nhanh hơn 32% nhưng RAM có thể từ 4 lên 256 MB | Giữ tắt |
| `mem.tep` | tắt | Đọc tệp 256 MB: 260 còn 4 MB cần swap; cần lease của nhân, app Android có thể cấm | Thử trên Vivo |
| `io.doctruoc` `gpu.rao` `gpu.nen` `gpu.dungnen` `nhip.deu` `nhip.dem` `nhip.nop` | bật, trừ `io.doctruoc` và `nhip.dem` | Trong nhiễu ở các bài nhỏ này | Đo với game thật |
| `gpu.astc` | tắt | Giữ cỡ ảnh nhưng mất chút chất lượng | Chủ dự án quyết |
| `cpu.nong` `gpu.luong` `cpu.x87` `cpu.anhxa` | tắt | Chưa có mã trong kho | |

## 4. Bật hết so với tắt hết

| Bài | Tắt hết | Bật | Chênh |
|---|---|---|---|
| Cấp phát ở 4 luồng | 199 ns | 137 ns | -31% |
| Mở tệp gõ sai hoa thường | 96 µs | 29 µs | -70% |
| 8 luồng việc trên 4 nhân, CPU đốt mỗi khung | 23,9 ms | 11,8 ms | -51% (gồm cả `nhip.ngu`) |

## 5. So với bộ máy của Vigil PC mới nhất trên git

Vigil PC lấy ở nhánh `r11/measure` (`d4e91d2`) và `forge/split` (`6865dce`). Chỉ phần dịch CPU so thẳng được trên máy tính: cùng một mã nguồn, cả hai chạy qua qemu, cả hai giữ thứ tự ghi nhớ, lần nhanh nhất trong bốn.

| Bài | Engine 5.0, chế độ lỏng (chỉ để đo) | Engine 5.0, chế độ chặt (mặc định) | Vigil PC |
|---|---|---|---|
| nhân ma trận | 2,218 s | 2,463 s | 3,088 s |
| sắp xếp | 0,179 s | 0,224 s | 1,164 s |
| trộn số thực và số nguyên | 0,044 s | 0,049 s | 0,076 s |
| mô phỏng thiên thể | 0,838 s | 0,919 s | 0,803 s |
| gọi hàm đệ quy | 0,175 s | 0,356 s | 0,144 s |
| sàng số nguyên tố | 0,057 s | 0,058 s | 0,038 s |
| mã kiểm CRC | 0,032 s | 0,037 s | 0,023 s |
| **Tổng, lượt nhanh nhất** | **3,90 s** | **4,34 s** | **5,55 s** |

- Ở chế độ mặc định, engine mới tốn ít hơn 22% thời gian về tổng, thắng ba bài, thua bốn bài. Phần lớn chênh lệch tới từ nhân ma trận và sắp xếp; bỏ bài sắp xếp ra thì còn hơn chừng 6%.
- Chế độ lỏng ít hơn 30% nhưng để lọt hai kiểu đảo thứ tự, nên không dùng khi chơi. Xem `CON-THIEU.md`.
- qemu không biết giá thật của lệnh trên chip, nên con số này chỉ là gợi ý. FPS, RAM khi chơi và độ ổn định **chưa so được**: engine mới chưa chạy trên điện thoại, còn Vigil PC đang chạy Elden Ring 22 tới 26 FPS trên máy thật.
