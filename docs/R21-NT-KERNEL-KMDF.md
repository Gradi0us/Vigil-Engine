# R21 — KMDF cho thiết bị phần mềm

## Phạm vi đã triển khai

Trong `engine/nt_driver_wdf.c`, 10 hàm thuộc nhóm WdfIoTarget (chỉ mục 167–174, 178 và 420) quản lý trạng thái đích nội bộ. Có thể mở một thiết bị WDM do chính phiên KMDF này tạo, dừng, chạy lại, purge, đóng tạm khi có yêu cầu tháo, mở lại và đóng hẳn. Đích thuộc thiết bị chủ. Tra cứu dùng khóa danh sách và số thế hệ để tránh nối nhầm thiết bị mới trùng địa chỉ sau khi xóa.

Đích theo tên, thiết bị bên ngoài, file object, callback tháo thiết bị và cha tùy ý bị từ chối. Chưa có chuyển tiếp dữ liệu qua đích, quản lý yêu cầu đang gửi, PnP bus hoặc chuyển mức nguồn D0/D3. Stop và purge ở đây chỉ áp dụng cho đích không có yêu cầu đang gửi. Không suy diễn từ kết quả này rằng driver kernel tùy ý chạy được.

## Kiểm chứng

- Đã kiểm tra cú pháp bằng Android NDK 27.1, ARM64 API 29, GNU C11 với -Wall -Wextra -Werror.
- Đã biên dịch cả hai mẫu x64 bằng WDK cho KMDF 1.15 và 1.33. Mẫu kiểm tra offset TargetDeviceObject ngay khi biên dịch.
- Mỗi DriverEntry của mẫu trong `tools/r16/wdk/driver.c` chạy 10 vòng tạo và hủy thiết bị thứ hai cùng một tên, kiểm tra ánh xạ chủ/đích và các trạng thái trên. Nếu bất kỳ bước nào thất bại, dịch vụ không khởi động thành công.
- Chỉ chạy trong phòng thử Vigil. Không cài driver lên Windows chủ. Chế độ stress cần 100 lần khởi động dịch vụ thành công mới đủ 1.000 vòng. Biên dịch thành công chưa xác nhận kết quả chạy trên Android.

## Thứ tự tiếp theo

1. Kiểm tra xóa đích giữa query-remove và reopen, kể cả khi địa chỉ bị tái sử dụng.
2. Bổ sung chuyển tiếp yêu cầu, hủy và chờ có giới hạn, kiểm tra callback chỉ hoàn thành đúng một lần.
3. Kiểm tra thứ tự chuẩn bị phần cứng, D0 entry/exit và giải phóng tài nguyên trên thiết bị phần mềm có PnP.
