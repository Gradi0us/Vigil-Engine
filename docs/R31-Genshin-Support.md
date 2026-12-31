# R31 · Genshin Impact PC thoát 0x8FD trước khi có cửa sổ

Ngày đối chiếu 30/12/2026. Thiết bị Vivo V2502A, bản Engine 675 S4, APK SHA-256 `60121b65d240abfaaea394a53612339deed1bbffbd7d02c1355f36a882c3f43e`. Hồ sơ này chỉ dùng các lượt đã ghi, không chạy thêm game.

**Chưa xác định được ý nghĩa riêng của 2301 trong Genshin.** Trên S4, game yêu cầu thoát qua `ExitProcess(0x000008FD)`. Đường chạy có bộ đếm chưa đến các API dựng cửa sổ và thiết bị đồ họa được theo dõi. Chưa có cơ sở coi FL11.1, thiếu RAM, driver, mất callback hay TLS là nguyên nhân.

## Ba lượt độc lập

Dữ liệu gốc trong `D:/Vivo/docs/R1818/r31-675/`. Không trộn các mốc thời gian giữa các tiến trình.

| Lượt | Số liệu quan sát | Giới hạn |
|---|---|---|
| `r315S4hist.log` và `.evidence.json` | Game thoát sau 2.837 ms. Nạp ảnh bắt đầu ở 99 ms, chuyển 365.281.280 byte trong 85.432 µs. Đăng ký chờ ở 840 và 2.834 ms. Quan sát đóng socket lần cuối ở 1.377 ms. | Lần đăng ký cuối chỉ cách lúc thoát khoảng 3 ms. Khoảng này không phải thời hạn callback. Mốc đóng socket không phải kết quả đăng nhập. |
| `r315S4audit.apis.json` | 2 lượt DNS thành công, 10 lượt gửi và 52 lượt nhận có dữ liệu. 22 lần gọi nạp thư viện, 5 lần gọi mở hoặc tạo tệp, 2 đăng ký chờ. Bộ đếm cửa sổ, DXGI, tạo thiết bị đồ họa, LocalLow, mở output_log, mở SCM, nạp driver và DeviceIoControl đều bằng 0. | Đếm số lần đi qua hàm đã đo. Không đại diện cho mọi cơ chế I/O. Không suy ra từng DLL đã nạp thành công, HTTPS hợp lệ hay dịch vụ bị thiếu. |
| `r315S4normal.resources.json` | 17 mẫu trong 2.771 ms. RSS lớn nhất 606.752 KiB, swap lớn nhất 44.296 KiB, MemAvailable thấp nhất 4.330.200 KiB. | Chưa có dấu hiệu rõ về cạn RAM trong các mẫu. Điều này vẫn cho phép khả năng lỗi cấp phát riêng. Không đo FPS từ thời gian khởi động. |

Hồ sơ lịch sử có `he.driver=0`, `he.dichvu=0` và `VIGIL_SHARED_EVENTS=0`. Không coi đây là bài kiểm thử Full Driver. Trong `r315S4hist.support.json`, output_log và cả hai vị trí mihoyocrash đều vắng, driver_log không đổi, TEMP ở OTG. Không dùng log driver cũ làm bằng chứng của S4.

Trên [Windows đối chứng](R31.5.0-CLIENT-OTG.md), Unity ghi dòng 15, tạo thiết bị ở dòng 17, Direct3D 11.0 với FL11.1 ở dòng 19. Thiết bị PC đã chọn 11.1 nhưng chưa chứng minh game bắt buộc 11.1. [Bài dựng hình độc lập](R31.5.0-VIVO-PC.md) chỉ xác nhận chức năng của bài mẫu.

## Đọc đúng số liệu Win32

1. [ExitProcess](https://learn.microsoft.com/en-us/windows/win32/api/processthreadsapi/nf-processthreadsapi-exitprocess) dùng giá trị do bên gọi cung cấp. [GetExitCodeProcess](https://learn.microsoft.com/en-us/windows/win32/api/processthreadsapi/nf-processthreadsapi-getexitcodeprocess) trả trạng thái kết thúc. Vì vậy không tra 2301 như một giá trị GetLastError. Giữ DWORD gốc cùng PID con và mốc thời gian. Giá trị 253 chỉ là 8 bit thấp. Lệnh thoát tường minh có thể xuất phát từ xử lý một lỗi trước đó.
2. [RegisterWaitForSingleObject](https://learn.microsoft.com/en-us/windows/win32/api/winbase/nf-winbase-registerwaitforsingleobject) đăng ký chờ. Đối tượng được báo hiệu hoặc hết hạn mới là điều kiện đưa callback vào hàng đợi. Hai lần gọi đã trả về trong lịch sử. Chỉ số returned chưa cho biết giá trị BOOL. Sự kiện `wait_live` của 0x110 và 0x118 chưa xác nhận đối tượng được báo hiệu. Khi tiến trình thoát, các luồng khác có thể bị kết thúc trước khi trả về. Không gán các lần Sleep hoặc SleepConditionVariableSRW chưa trả về cho deadlock.
3. S4 audit ghi 2 connect, 12 recv và 6 send trả `0x2733`. [Winsock định nghĩa 10035](https://learn.microsoft.com/en-us/windows/win32/winsock/windows-sockets-error-codes-2) là thao tác chưa thể hoàn thành ngay trên socket không chặn. S4 hist có 9 lần hết hạn trong 25 lần [WSAWaitForMultipleEvents](https://learn.microsoft.com/en-us/windows/win32/api/winsock2/nf-winsock2-wsawaitformultipleevents), dài nhất 204.720 µs. Đây là thời hạn chờ sự kiện. Chưa có chứng cứ cùng lỗi chờ 30 giây của launcher. Đối chứng [WSAEnumNetworkEvents](https://learn.microsoft.com/en-us/windows/win32/api/winsock2/nf-winsock2-wsaenumnetworkevents) theo mã lỗi riêng của từng sự kiện.
4. Hai lần mở nhóm `ssl_config` thất bại với mã 3. Chưa biết tệp có bắt buộc hay có đường dự phòng. Không thay chứng chỉ, hạ kiểm tra TLS, tự tạo cấu hình hoặc đổi DNS chỉ dựa vào dấu vết này.

## Nguồn hỗ trợ của HoYoverse

Các liên kết dưới đây lấy từ [hồ sơ đã đối chiếu trước đó](R31.5.0-CLIENT-OTG.md). Khi kiểm tra lại, trang hỗ trợ trả HTTP 403 và dịch vụ tìm kiếm trả 404. Chưa xác minh được cập nhật mới của hãng trong lượt này.

- [Thu thập thông tin khi game đóng, giật hoặc treo](https://support.hoyoverse.com/hc/en-us/articles/50333960026137-What-should-I-do-if-my-Genshin-Impact-is-crashing-lagging-or-freezing). So thời điểm và kích thước output_log.txt, mihoyocrash và driverError.log trước và sau từng lần. Ghi riêng vắng, không đổi, thay đổi và không đọc được. Tránh gửi nhầm log PC hoặc log launcher.
- [Danh sách lỗi thường gặp](https://support.hoyoverse.com/hc/en-us/articles/52089434317593-How-do-I-fix-common-game-errors-and-error-codes). Tài liệu dự án chưa ghi nhận giải thích chính thức cho `0x8FD`. Nếu chuyển yêu cầu cho hãng, hỏi rõ đây là mã thoát tiến trình PC và xin xác nhận điều kiện hỗ trợ. Không coi một mã hiển thị trên launcher là cùng lỗi.
- [Cấu hình hệ thống](https://support.hoyoverse.com/hc/en-us/articles/52089402685593-What-are-the-system-requirements-to-play-Genshin-Impact). Cấu hình bản PC nêu Windows 64 bit. Việc hãng có ứng dụng Android riêng không xác nhận hỗ trợ thực thi bản PC dưới lớp tương thích Android.

## Thử nghiệm ưu tiên

| Ưu tiên | Cách kiểm tra | Tiêu chí quyết định |
|---|---|---|
| P0 | Với chương trình Win32 tự viết, dùng đối tượng đã báo hiệu, báo hiệu muộn, hết hạn, hủy trước tín hiệu, thoát ngay sau đăng ký. So Windows và Vivo cùng EXE. Ghi kết quả BOOL, số callback, loại kích hoạt và thứ tự kết thúc theo từng đối tượng. | Chỉ kết luận thiếu callback khi đối tượng đủ điều kiện, chưa hủy, tiến trình còn sống và chương trình đợi hoàn tất có giới hạn. Chưa thấy callback trong 3 ms không phải tiêu chí trượt. |
| P0 | Dùng hai đầu loopback tự viết cho connect không chặn, kết nối bị từ chối, nhận phân mảnh, đóng bình thường. So mã lỗi theo FD_CONNECT, FD_READ, FD_CLOSE, thời điểm xóa tín hiệu và kết quả recv cuối. | So kết quả cuối cùng và tính nhất quán của tín hiệu. Không ép Windows và Android có cùng số lượt chờ. Không ghi payload hoặc thông tin đăng nhập. |
| P0 | Sau khi sửa sai khác tái hiện được, dùng cùng cấu hình và dữ liệu OTG, kiểm SHA-256 APK. Chạy riêng thường, đếm API và lịch sử. Ghi lệnh thoát, cửa sổ, DXGI, tạo thiết bị, log mới và ảnh xác nhận. | Chỉ đánh dấu tiến triển khi vượt mốc trước một cách lặp lại. Chỉ xác nhận tới đăng nhập khi cửa sổ game thật hiển thị ổn định. Không dùng kết quả launcher thay thế. |
| P1 | Nếu lỗi vẫn giữ nguyên, lập gói hỗ trợ tối thiểu gồm phiên bản game, môi trường PC và Android, mốc giờ kèm múi giờ, cách mở, mã DWORD, trạng thái log mới và mốc chưa đạt. | Chỉ chia sẻ khi được phép, ẩn dữ liệu cá nhân. Nếu thiếu log, ghi rõ. Không gửi bản EXE, dump bộ nhớ hoặc tài khoản. |

Chỉ sửa hành vi API của Vigil sau khi có sai khác tái hiện độc lập. Đánh giá tương thích game riêng với việc bài thử API đạt.
