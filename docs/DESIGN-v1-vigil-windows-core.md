# Vigil Windows core v1

Đường gọi trong tiến trình từ cửa API vào C, dùng chung đối tượng với engine.
Đếm tĩnh trước khi sửa, theo nhánh thành công không tranh chấp, chưa có trace tần suất game.
Thứ tự ưu tiên theo phần việc có thể bỏ, không phải xếp hạng FPS.
K là số lần lấy khóa nội bộ, S là syscall, C là lần chép khối phía người dùng.
Không tính cửa API, lỗi trang, nội bộ malloc, đo thống kê, checkpoint bất thường hay lần thử lại.
Đồng hồ qua vDSO tính 0 S nếu máy hỗ trợ, nếu không thêm 1 S mỗi lần.

|API và điểm đọc|Chi phí cũ|Cách giảm|Rủi ro cần thử|
|---|---|---|---|
|WaitOnAddress, address_wait trong nt_thread.c|Khác ngay vẫn 1 K, 2 RMW đếm, 0 S, 1 C mẫu 1–8 byte. Bằng và hết giờ 0 thêm 1 K|**he.diachi** đọc nguyên tử trước khi đăng ký|Mất wake nếu bỏ đọc lại dưới khóa|
|WaitForMultipleObjects, wait_handles|N K slot_mu + 1 K big nếu sẵn sàng, N tham chiếu, 0 S, 0 C khối|**he.cho** gom tra N số thường trong 1 K|Quyền SYNCHRONIZE, pseudo handle, lỗi giữa dãy, trùng đối tượng|
|RegQueryValueEx, nt_core_reg.h|1 K reg_mu + 2 K slot_mu (quyền và tra handle thường), 1 fstat khi mở log, dò tuyến tính, 1 C khi trả nhị phân|**he.sodangky** nhớ giá trị vừa tra theo handle|Xóa, ghi từ tiến trình khác, HKCR chồng nhánh, thứ tự liệt kê|
|SetEvent, WaitForSingleObject|1 K slot + 1 K big, 0 S nếu không ngủ/đánh thức, 0 C. Chờ thật có thể futex|Giữ nhánh sẵn sàng, gom đánh thức như hiện có|Auto-reset, APC và timeout|
|Critical section trong nt_thread.c|0 K phụ, 0 S, 0 C, CAS lấy khi trống, có đếm đệ quy|Giữ đường JIT hiện tại|Owner, đệ quy và TSO|
|SRW, srw_try_read/write|0 K phụ, 1 CAS khi lấy được ngay, 0 S, 0 C|Giữ bit chờ trên cùng ô|Đói người ghi, mất wake|
|Condvar, cv_join/sleep/wake|0 K phụ trên đường nhanh, CAS vào/ra, 0 C, ngủ thường 1 futex, đánh thức rỗng 0 S|Giữ requeue khi biết khóa|Hai khóa khác nhau, timeout|
|HeapAlloc, nt_core_heap.h|Trúng ngăn luồng 0 K chung, 0 S, 0 C, có thể xóa n byte|Dùng mem.heap sẵn có|Free khác luồng, giữ RAM|
|TlsGetValue/FlsGetValue|0 K, 0 S, 0 C khối, ghi LastError, đọc ô|Giữ truy cập TEB trực tiếp|LastError, callback FLS|
|QPC/GetTickCount, nt_core.c|0 K, 1 đọc đồng hồ đơn điệu, 0 C khối, chưa tính spin_clock|Giữ đồng hồ thật|Lùi giờ hoặc mất độ phân giải|
|ReadFile OVERLAPPED, file_rw|Tệp đĩa đọc đủ 1 K handle, 1 pread, 0 C trước khi báo xong. EFAULT thêm đệm ≤64 KiB và 1 C|Giữ đọc vào đích|Offset, EOF, thứ tự báo event|
|IOCP, port_post/take|1 K port mỗi phía, thêm 1 K tra handle mỗi API trực tiếp, 1 malloc/free, 1 C Packet, 0 S nếu sẵn|Cân nhắc gộp lấy qua Ex|FIFO, timeout, lỗi cấp phát|
|VirtualAlloc/Protect, nt_core.c|1 K vm_mu, 0 C dữ liệu, reserve có ≥1 mmap khi thành công, Protect nhánh module 1 mprotect, có thể thêm xử lý JIT|Gom vùng cùng quyền nếu chứng minh được|Trang 4/16 KiB, tự sửa mã|
|PeekMessage, nt_user.c|Sau bơm sự kiện ≥1 K GUI mỗi lượt dò, 0 S nội tại khi có sẵn, chép Msg và tối đa 1 memmove khi drop|Cân nhắc chỉ số đầu|Lọc, callback vào lại, thứ tự|

Không giảm rào tại cửa API, không sửa JIT. Đo từng công tắc riêng với cùng EXE.
Theo CON-THIEU cần thử TSO trên ARM thật. THONG-KE-TOI-UU đã đo mem.heap,
không suy ra tốc độ ba thay đổi này từ số cũ. Đo lại khi máy ở tiền cảnh.

## Giới hạn và vòng đời

- Bảng handle tăng từ 256 tới 2²² ô như trần kế thừa. Khi giảm qua mốc lũy thừa hai
  và còn ≤¼, chỉ cắt nửa đuôi trống, không di chuyển số còn sống. Rỗng thì free.
- he.cho chép tối đa 64 số trước khi khóa. Gặp pseudo handle thì dùng đường cũ.
  Giữ tham chiếu dưới slot_mu, nhả khóa trước khi vào big, trả cả tiền tố nếu lỗi.
- he.diachi chỉ đọc sớm ô đúng hàng sau checkpoint. Dùng seq_cst và vẫn đọc lại sau
  đăng ký nếu bằng. Khác ngay tránh CAS lấy khóa, exchange nhả khóa và hai RMW
  trên bộ đếm. Nếu bằng thì tốn thêm một lần đọc. Chưa kết luận nhanh hơn.
- he.sodangky chỉ dùng cho RegQueryValueEx trên handle không chồng nhánh.
  Tối đa 4096 gợi ý, mỗi handle giữ tối đa một con trỏ Val và thế hệ.
  KeyObj và KeyAccess đều khởi tạo hint bằng NULL và dùng chung keyobj_free.
  So tên chính xác dưới reg_mu, sai tên hoặc khác thế hệ thì tra lại như cũ.
  Ghi đè cập nhật cùng Val, xóa tăng thế hệ trước khi free, đóng tham chiếu cuối trả gợi ý.
  Không lưu bản sao dữ liệu. Cây registry đang dùng là trạng thái, không phải cache.
- Đọc log theo lượt ≤64 KiB, đệm chỉ lớn lên để chứa một bản ghi, tối đa 64 MiB
  kể cả đầu và tên. Free khi đọc xong. Rust kiểm tổng độ dài qua FFI vô hướng
  nếu liên kết pc/svc, bản chỉ C dùng tổng 64 bit. Lỗi đọc hoặc vượt trần không cắt đuôi.
- RegNotifyChangeKeyValue dùng inotify cho ghi từ ngoài và eventfd để rời poll
  khi danh sách trống, cùng reg_mu khi đăng ký và dọn. Không có timer hỏi nhật ký.
