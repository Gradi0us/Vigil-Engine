# Vigil Engine R21.0-preview · Bản 636

Đã cài trên Vivo qua ADB Wi-Fi. SHA-256 APK `a7b642542a66cd8b35c6a680d2f91bb9f9e883f808cb752dfdbe8f71a2af9e3a`. Giữ trạng thái thử nghiệm. Bỏ bài chơi 30 phút theo yêu cầu. Chưa đo FPS đa GPU.

## Kết quả chính

- [HoYoPlay](R21-NETWORK-DIAGNOSIS.md) vẫn Waiting 3/3 sau 120 giây. DNS Android, Google và Cloudflare đều truy cập được API cấu hình. Thời gian im sau nhận xấp xỉ 30 giây trên 175 socket trong 209 socket quan sát. Chưa xác định nguyên nhân.
- [Genshin](R21-GAME-COMPATIBILITY.md) trực tiếp từ OTG thoát 0x8FD cả sáu lần. Chưa xác nhận có liên hệ với lỗi launcher.
- [RPC và COM](R21-RPC-COM.md) bổ sung IStream liên tiến trình, đồng bộ listener, kiểm tra 10.000 Seek và 1.000 lần tạo lại proxy. Chưa có broker MIDL tổng quát.
- [NT và KMDF](R21-NT-KERNEL-KMDF.md) bổ sung 10 API I/O Target cho thiết bị nội bộ. Hai mẫu WDK đạt 1.000 chu kỳ mỗi mẫu. Còn thiếu gửi dữ liệu, PnP và chuyển nguồn đầy đủ.
- [DirectX](R21-DIRECTX-AUDIT.md) phân loại 57 vị trí, thay 4 xử lý chung, còn 53. Tự kiểm D3D11 đạt 607/607 và D3D12 đạt 222/222.

## Hồi quy

Đạt 3.242 phép đối chiếu nền và 170 dòng kiểm tra bổ sung tính cả hai chế độ. IOCP 100.000 gói không trùng và không sót, thread pool 10.000 tác vụ, dịch vụ 100 lượt mỗi lượt 48 kiểm tra. Đã kiểm tra SHA-256 thư viện trong APK so với bản chạy WDK. Kết quả kiểm tra độc lập không đại diện cho tỷ lệ game tương thích.

Đo IOCP xen kẽ 635 và 636 trong khi launcher hoạt động cho trung vị 13.302 và 12.368,5 micro giây. Biến động lớn, có lượt tới 145.456 micro giây. Chưa kết luận tăng hiệu năng. Các lượt launcher có tải nền khác nhau.

## Thứ tự xử lý tiếp

1. So sánh thông báo Winsock không chặn và thời điểm đưa gói vào IOCP khi nhận từng phần. Đạt khi có phép thử tái hiện sai khác với Windows, bản sửa khớp đối chứng và HoYoPlay qua Waiting ba lượt.
2. Đối chiếu riêng các mốc Windows API của Genshin với một lần chạy PC thành công. Đạt khi vào được màn hình đăng nhập lặp lại. Giữ nguyên tệp và cơ chế bảo vệ game.
3. Kiểm tra hủy I/O khi tháo thiết bị, chuyển nguồn và vòng đời COM khi mất client. Kiểm tra mất thiết bị GPU trước khi mở rộng các API DirectX còn lại.

## Đối chứng hiển thị

OpenTTD từ bộ nhớ trong hiện menu ở giây 25. Elden Ring trên cùng ổ OTG với Genshin còn đen ở giây 45 và hiện Press any button ở giây 90. Chưa thử vào thế giới. Kết quả không xác nhận tính toàn vẹn của dữ liệu Genshin.
