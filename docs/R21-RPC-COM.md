# R21 – COM liên tiến trình và vòng đời RPC

## Phạm vi

- Proxy IStream trao đổi qua socket COM cục bộ có sẵn. Clone trả về một đối tượng mới, Stat chỉ hỗ trợ STATFLAG_NONAME, Revert và LockRegion/UnlockRegion chuyển mã trả về của đối tượng thật. Không truyền con trỏ tên qua tiến trình.
- Giới hạn thời gian chờ gửi và nhận socket 15 giây mỗi thao tác. Nếu gửi phản hồi thất bại sau khi xuất đối tượng, hủy tham chiếu vừa xuất. Không bao gồm thời gian thực thi trong callback.
- RpcServerListen và RpcMgmtWaitServerListen dùng biến điều kiện, bỏ vòng Sleep 20 ms. Mỗi lần dừng tăng generation để phiên khởi động lại ngay không giữ nhầm luồng cũ. RpcServerInqBindings chụp số endpoint dưới khóa, không vượt mảng nếu đăng ký đồng thời.
- Không triển khai DCOM qua mạng, endpoint mapper tổng quát, NDR/MIDL tùy ý, thu hồi proxy khi client chết sau khi nhận phản hồi hay IStream::CopyTo xuyên tiến trình.

## Kiểm tra

Chạy ref642.exe không đối số. Tiến trình cha tạo IStream, chia sẻ token TABLESTRONG qua mapping đặt tên. Con đọc trạng thái, kiểm tra con trỏ đọc Clone độc lập, thực hiện 10.000 Seek và tổng cộng 1.000 lần unmarshal/release, ghi 642 vào stream. Cha đọc lại để loại trừ trường hợp con chỉ sửa một bản sao. Watchdog 90 giây chỉ dừng tiến trình con của phép thử.

Windows x64 MSVC /O2 /MT đã trả QA642 PASS seek=10000 rebind=1000 clone=1 stat=1 writeback=1. Đây là kết quả tham chiếu. Kết quả trên Android cần kiểm tra riêng. Chưa có số đo latency, chờ timeout và lỗi mất client.

## ??i chi?u b?n 636

Tr?n Vivo, c? Auto v? Full ??u kh?p k?t qu? Windows cho ref642, g?m 10.000 Seek, 1.000 rebind, Clone, Stat v? ghi ng??c. Kh?ng suy r?ng sang proxy t?y ?.
