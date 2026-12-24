# PLAN-v1: Việc làm qua đêm 24 → 25/12/2026, FPS và RAM của Elden Ring

**Created**: 2026-12-24 23:45 (UTC+7)
**Last Updated**: 2026-12-25 05:10 (UTC+7), xong đêm đo, ghi kết quả
**Status**: Xong, trừ bước 3 và mục tiêu 30 FPS

## Kết quả sáng 25/12

Chi tiết và lý do: [SOLUTION-v1](SOLUTION-v1-vigil-engine-ra-lai-thiet-ke.md).

| Bước | Kết quả |
|---|---|
| 1. Bộ thử | Xong, không có lỗi mới |
| 2. Đo trong map | Xong. Nghẽn ở luồng chính của game, không phải GPU. Nghi phạm "thiếu RAM" chỉ đúng một phần |
| 3. RAM dưới 8 GB | **Chưa đạt**, còn khoảng 9 GB. Đệm tải lên đã từ 1.201 xuống 184 MB |
| 4. Không bị tắt | Đạt khi bật "Tiết kiệm RAM ảnh" (`gpu.astc`). Không bật thì vẫn bị tắt |
| 5. Đo trong app | Đứng 18 đến 21, di chuyển 18,7 FPS |
| 6. Sửa điểm lớn nhất | Swapchain dựng lại mỗi khung, luồng con thiếu nhân, ngủ giữ nhịp |
| 7. Báo cáo, SOLUTION | Xong |
| Thêm | Vigil PC chọn được Vigil Engine theo từng game (nhánh `r12/engine5`). Việc này do bạn giao trong đêm, nên luật "không đụng app Vigil PC" bên dưới không còn áp dụng |

## Kết luận trước

1. Điện thoại **đã ở chế độ hiệu năng cao nhất** (Chế độ TĂNG CƯỜNG). FPS thấp không phải do chế độ nguồn.
2. Nghi phạm số một là **thiếu RAM**: FPS tụt đúng lúc máy bắt đầu đẩy bộ nhớ ra swap. Chưa chứng minh hết, vì chưa đo CPU và GPU riêng trong map.
3. Vì vậy thứ tự là: RAM trước, rồi mới tới dịch mã và đồ hoạ. Tối ưu CPU khi máy còn đang chờ swap sẽ cho số đo sai.

## Đang ở đâu

| Đo được | Giá trị | Nguồn |
|---|---|---|
| Màn hình chính | 60 FPS | bản ghi FPS trong app, 23:34 |
| Đang tải map, trong app | 16–18, rồi còn 4–8 FPS | như trên |
| Đứng trong map, chạy ngầm | khoảng 5 FPS | khung 2105 → 2242 trong 25,6 giây |
| Trong app | Android tắt game sau khoảng 107 giây | lý do LOW_MEMORY, 23:36:35 |
| Bộ nhớ trong map | 5,2 GB RAM + 4,6 GB swap | chạy ngầm |
| GPU driver tự giữ trong map | 602 → 110 MB | trước và sau khi dùng lại command buffer |

Bản chạy ngầm vào được map, bản trong app thì chưa. Android gần như không tắt tiến trình chạy từ adb, nên **chỉ kết quả trong app mới tính là đạt**.

## Bộ nhớ đang nằm ở đâu (trong map)

| Phần | MB | Hướng xử lý |
|---|---:|---|
| Vùng game tự xin | 6060 đã xin, khoảng 3400 đã dùng | của game, chỉ đẩy được phần nguội ra swap |
| Ảnh đồ hoạ | 1284 | đã dùng ASTC |
| Đệm tải lên | 1201 | xem có bản thừa không |
| Buffer đồ hoạ | 747 | xem có khối cấp dư không |
| GPU engine xin, tổng | 3267 | không đẩy ra swap được, nên quý nhất |

## Các bước

| # | Việc | Đạt khi |
|---|---|---|
| 1 | Chạy bộ thử PC và điện thoại cho phần đã sửa, thêm phép thử dùng lại command buffer, lưu commit trên máy | không có lỗi mới so với trước |
| 2 | Đo trong map: thời gian CPU theo luồng, thời gian GPU, thời gian chờ swap | biết phần nào chiếm nhiều nhất mỗi khung |
| 3 | Cắt đệm tải lên và buffer cấp dư | RAM + swap trong map dưới 8 GB |
| 4 | Giảm lỗi trang: giữ phần nóng trong RAM, đẩy phần nguội đi trước khi hệ thống ép | hết đứng hình, app vào map không bị tắt 3 lần liền |
| 5 | Chạy trong app, đứng yên và di chuyển, 60 giây mỗi kiểu | có FPS trung bình và 1% chậm nhất |
| 6 | Theo kết quả bước 2, sửa điểm lớn nhất của Forge (CPU) hoặc Prism (GPU), mỗi lần một thay đổi, đo trước và sau | giữ thay đổi chỉ khi số đo tốt hơn |
| 7 | Viết báo cáo sáng và tài liệu SOLUTION rà thiết kế | xong trước khi bạn dậy |

Mục tiêu cuối vẫn là tối thiểu 30 FPS. Chưa hứa đạt trong đêm nay: từ 5 lên 30 là gấp 6 lần.

## Luật khi làm một mình

- Không giảm chất lượng hình, không chỉnh riêng cho một game, không đụng phần chống gian lận.
- Không xoá dữ liệu trên điện thoại, không đụng app Vigil PC và save, không đẩy lên GitHub, không cài thêm gì ngoài app thử Vigil Engine.
- Không tắt màn hình, vì máy có mã khoá.
- Mỗi lần đo xong thì thoát game.
- Hướng nào hai lần liền không cải thiện thì bỏ, ghi lại, sang hướng khác.

## Chờ bạn quyết, trong đêm tôi chỉ thử chứ không đổi

1. `gpu.astc` có được bật mặc định trên máy không đọc được ảnh BC không? Tiết kiệm khoảng 1,6 GB ở màn hình chính, mất chút chất lượng ảnh.
2. Có ghép bản giữ thứ tự bộ nhớ rẻ hơn cho lời gọi hàm không?
