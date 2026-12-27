# FluidMotion 2× trên Vivo V2502A

Mali-G1-Ultra MC12, Vulkan driver 226496512. So với shader của b9b5463.
Tải 9 pixel của khối nguồn một lần cho mỗi ô và chiều. Dùng lại màu đã đóng gói trong cả ba bước tìm kiếm. Giữ thứ tự cộng, bán kính, cách xử lý mép, ngưỡng loại cảnh và độ phân giải. Không thêm buffer toàn khung hình.

## Kết quả GPU

Trung vị GPU timestamp qua 12 lượt mỗi bản mỗi cảnh, xen kẽ ABBA sau một lượt khởi động mỗi bản. Tổng hai dispatch gồm tìm chuyển động và dựng ảnh. 1600×720 trừ bài kiểm tra mép. Đơn vị ms.

| Cảnh tổng hợp | Cũ | Mới | Giảm |
|---|---:|---:|---:|
| Tĩnh | 0.748 | 0.652 | 12.8% |
| Dịch 4 px | 12.764 | 4.789 | 62.5% |
| Dịch 7 px | 13.492 | 4.726 | 65.0% |
| Dịch 80 px, loại cảnh | 15.222 | 5.819 | 61.8% |
| 1599×717 | 13.643 | 4.802 | 64.8% |
| Chuyển động từng dải | 11.470 | 4.595 | 59.9% |
| Từng dải có nhiễu | 13.167 | 4.947 | 62.4% |

Cả 7 cảnh khớp từng byte ảnh, hai lưới chuyển động và bộ đếm so với lượt đầu bản cũ. Bài fluidmotion_case.c với FLUID_VK đạt. Chưa đo copy swapchain, hàng đợi present, FPS game, nhiệt dài hạn hay GPU khác. Số đo này không so trực tiếp với log GPU toàn lượt của ứng dụng.

## Chạy lại

Dùng glslc -O của Android NDK 27.1.12297006 biên dịch engine/shader/anh_cuoi.comp ở b9b5463 và bản mới thành old.spv và new.spv. Nếu bản cũ khác mã nhúng, lấy các từ 32 bit trong engine/d3d_fluid_spv.h của b9b5463 theo thứ tự little endian. Lượt ghi ở trên dùng trực tiếp mã nhúng cũ. Kiểm tra spirv-val trước khi chạy.

Biên dịch engine/tests/fluid_bench.c với clang --target=aarch64-linux-android29 -O2 -lvulkan trong NDK. Chạy trong cùng thư mục chứa hai tệp SPIR-V trên máy ARM64 hỗ trợ Vulkan compute timestamp. Các cột lần lượt là cảnh, phiên bản (0 cũ, 1 mới), ms tìm kiếm, ms tổng, số ô thay đổi và số ô lỗi hai chiều. Dữ liệu ở fluid-r16.tsv. Chỉ phép đo độc lập này đợi queue idle để đọc kết quả.
