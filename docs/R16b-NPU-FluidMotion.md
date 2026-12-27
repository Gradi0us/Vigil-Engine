# R16b · Vivo V2502A

## Kết luận

Giữ bộ lọc Vulkan khi chơi. Đường thử NPU FP16 chạy trực tiếp qua Neuron 10 trong trình kiểm tra, chưa gắn vào swapchain game. RCAS 720p vượt ngân sách 16,67 ms cho cả khung 60 Hz. Optics Siêu nhẹ từ 640×360 lên 1280×720 còn lại khoảng 2,18 ms ở p95 cho game, truyền ảnh thật, nội suy và trình hình. Chưa đo shader net.frag đối chứng nên không kết luận GPU nhanh hơn bao nhiêu.

## NPU

Chạy engine/tests/npu_filters_android.c với tham số libneuronusdk_adapter.10.mtk.so. Dữ liệu trong npu-r16b.txt. Mỗi cấu hình gồm hai ảnh RGB tổng hợp dùng để kiểm tra và 12 mẫu đo. Thời gian tính cả đóng gói Vulkan, đồng bộ bộ đệm AHardwareBuffer, thực thi và giải nén, chưa tính lấy ảnh game, đổi không gian màu, tạo viền và trình hình. NPU ms là thời gian gửi đến khi xong gồm phụ thuộc đầu vào. P95 của 12 mẫu là giá trị lớn nhất. Không có bộ đếm phần cứng độc lập xác nhận từng toán tử chạy trên lõi nào.

| Đầu vào, bật sync fd | Trung vị ms | P95 ms | Sai số lớn nhất |
|---|---:|---:|---:|
| RCAS 640×360 | 15,833 | 24,083 | 0,000870 |
| RCAS 1280×720 | 60,596 | 67,010 | 0,000870 |
| Optics Light 640×360 → 1280×720 | 10,920 | 14,485 | 0,000305 |
| Optics Light 1280×720 → 2560×1440 | 27,020 | 34,757 | 0,000305 |

NpuGraph nhận FP16 NHWC RGB với viền lặp một pixel, kích thước khai báo bỏ viền, chiều chẵn. RCAS 1:1 lấy 5 điểm, tính độ sáng, trọng số và giới hạn RGB, kiểm tra gain 0,85. Optics Light 2× dùng convolution 12 kênh và depth-to-space. Đo tách riêng hai phép. Chưa hỗ trợ NPU cho chế độ 4/5, alpha, HDR, các tỉ lệ còn lại hoặc ghép hai bộ lọc. Oracle CPU chỉ dùng khi đo. Trước khi đưa vào game cần đo so sánh cùng ảnh với Vulkan, chứng minh p95 có lợi khi tính cả chi phí chia lệnh, xác minh đồng bộ và có đường trả về GPU nếu trễ.

## FluidMotion

So sánh với 67dd96a trong cùng lượt A/B trên Mali-G1-Ultra. Mỗi cảnh 36 mẫu mỗi phiên bản qua ba lượt engine/tests/fluid_bench.c. Dữ liệu trong fluid-r16b.tsv. Xung GPU khác giữa các đợt nên chỉ so trong cùng đợt. Không quy đổi sang FPS game.

| Cảnh | R16 ms | R16b ms |
|---|---:|---:|
| Tĩnh | 0,707 | 0,637 |
| Dịch 4 px | 7,799 | 7,702 |
| Dịch 7 px | 9,063 | 8,783 |
| Loại cảnh | 9,897 | 9,551 |
| Mép 1599×717 | 8,616 | 8,547 |
| Từng dải | 7,846 | 7,370 |
| Dải có nhiễu | 9,254 | 9,206 |

Đã so từng byte ảnh, vector và thống kê cả 21 lượt cảnh, không phát hiện khác biệt. Chênh lệch nhỏ có thể do nhiễu đo. Shader bỏ đọc ảnh trước khi loại cảnh, kiểm tra vector bằng số nguyên và dừng theo cận dưới của chi phí tìm kiếm. Bài fluidmotion_case đạt. Riêng lúc quá tải, runtime bỏ sao chép hai ảnh đầu khi tạm ngưng ba lần sinh ảnh, giữ ảnh cuối làm tham chiếu. Phần bỏ sao chép nằm ngoài phép đo shader, chưa xác minh trong game.
