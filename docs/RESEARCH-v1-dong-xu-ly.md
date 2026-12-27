# Đồng xử lý trên ARM64

**Giữ nhip.canbang=1 làm mốc. Thử riêng nhip.nhom và nhip.thuvien.** Bảy worker đã dùng tổng cộng 47,3% CPU của tiến trình. Cơ hội là rút ngắn thời gian đợi người về cuối và tránh để luồng con tranh nhân với luồng trình khung. Chưa đo được lợi ích của hai thay đổi này. Cả hai mặc định 0, đứng ngoài `bat` và `cao`.

Không có cách tổng quát để chia tùy ý 76,9% mã khách tuần tự. Ví dụ khi luồng khác vừa đổi con trỏ dưới khóa, đọc đón trước Enter có thể dùng địa chỉ cũ hoặc phát sinh lỗi trang trước lúc đáng lẽ chạy. Hoàn tác thanh ghi không thu hồi được ghi đã lộ cho luồng khác, I/O hoặc tín hiệu đánh thức. Phải chứng minh độc lập dữ liệu, thứ tự quan sát và điểm ngoại lệ trước khi tách từng đoạn. Chưa có chứng cứ đó cho các điểm nóng.

## Ngân sách và quyết định

Nguồn là VIEC.md, SO-LIEU/chinh1.txt dòng 1–18, 48–56 và luong1.txt dòng 1. 27,4 FPS tương ứng 36,50 ms/khung, luồng chính bận 27,37–31,02 ms. Tỷ lệ mẫu CPU chỉ xấp xỉ tỷ lệ thời gian bận. Lần gỡ ghim trước tăng 25,3 lên 27,4 FPS, khung giật giảm từ 47/413 xuống 1/297. Một khung chậm 140,4 ms có cả giải nén và đọc đĩa tăng tải. Không đủ mẫu quy kết nguyên nhân hay ngoại suy mức tăng cũ.

| Ý tưởng | Ngân sách hoặc kịch bản giả định mỗi khung | Rủi ro và quyết định |
|---|---|---|
| Mở rộng phiên ADPF | Một worker tốn khoảng 7,1–8,1 ms nếu tỷ lệ CPU tương ứng thời gian. Đưa 1/3 việc từ 2,3 lên 2,8 GHz với cùng IPC tiết kiệm 0,42–0,48 ms nếu đó là người về cuối và toàn bộ phần này nằm trên đường găng | Làm thử `nhip.nhom=1`. Có thể bằng 0 hoặc chậm hơn vì xung, nhiệt, tranh nhân hay chọn sai luồng. Không nhân bảy |
| Bỏ ghim lúc thư viện sinh luồng | 0 nếu không có con bị ghim. Nếu giành lại 1% thời gian bận của luồng chính thì khoảng 0,27–0,31 ms | Làm thử `nhip.thuvien=1`. Có thể tăng di chuyển khi khởi tạo. Chi phí CPU của driver trên luồng chính không đo được mức tranh nhân của con |
| Tách hết C, driver và libc | 4,4 + 2,0 + 1,8 = 8,2%, trần lý tưởng 2,24–2,54 ms, khoảng 29,2–29,5 FPS nếu không còn nút thắt khác | Không tách hàng loạt. Nhiều việc phải trả kết quả ngay. 3,1% chưa rõ vẫn để riêng |
| Giảm chi phí khóa | 5,64 + 4,76 = 10,40%, khoảng 2,85–3,23 ms. Giảm được 1/4 mới tiết kiệm 0,71–0,81 ms | Chưa thêm biến thể. Ba đường tối ưu đã thử chưa có lợi rõ. Sai giao thức có thể mất đánh thức |
| Ghìm worker bằng mặt nạ hoặc nâng nice tạm thời | Không có lợi đo được với mức 3 so với 1 | Bỏ. Dễ dồn việc vào ba nhân, không chắc trả được ưu tiên ban đầu |

## Việc nào còn trên luồng gọi

Đường dẫn dưới đây tương đối với engine/. Đây là các điểm có thể chạy đồng bộ. Mẫu chưa tách chi phí từng hàm hoặc xác nhận mọi nhánh đều chạy.

| Việc | Tệp và dòng | Điều kiện chuyển đi |
|---|---|---|
| Present | d3d_vk.c:1498,1577 | Nhận ảnh, giãn nhịp, giữ queue_mu và trả lỗi trình ảnh. Đẩy thêm một khung vào hàng đợi làm đổi độ trễ |
| Submit | nt_d3d12.c:461–468,589,630–645, d3d_vk.c:1130, nt_vk.c:402–404 | D3D12 đã có luồng nộp tùy chọn. Phải giữ quan hệ wait/signal, thứ tự từng queue và tuổi thọ command buffer. Vulkan trực tiếp còn phải trả mã lỗi |
| Tạo view và mô tả | nt_d3d12.c:997–998,1127,1221 | Cần handle, kết quả cấp và dữ liệu trước lần sử dụng đầu. Chỉ gom cập nhật trong lô thuộc quyền engine |
| Chép | nt_d3d12.c:560,1187, d3d_vk.c:612–613 | Chép descriptor phải thấy nguồn tại thời điểm gọi. Lô đã sở hữu dữ liệu có thể ghép ở luồng submit. Ghi cache từ bản sao riêng có thể chạy nền |
| Nhật ký | nt_core.c:82–86 | Có thể định dạng ngay rồi ghi FIFO theo số thứ tự nếu chấp nhận mất đuôi khi chết và xử lý đầy hàng. Không chuyển luồng khi phải giữ thứ tự với stderr khác |
| Cấp và giải phóng | d3d_vk.c:667–669,695, nt_d3d12.c:397,3600 | Cấp/map có lỗi đồng bộ. Chỉ thu hồi tài nguyên nội bộ sau fence cuối và hết tham chiếu. Đã có reaper. Trì hoãn trả bộ nhớ có thể gây thiếu RAM |
| Lưu cache | d3d_vk.c:548,629 | Đã có đường nền và đường lưu ngay. Chỉ chuyển khi dữ liệu ổn định và thiết bị còn sống |

## Đếm đường khóa

Không suy cấu hình từ nhãn kernel32. `cpu.khoa` mặc định 0, mức cao bật nó. jit.c:4451–4453 còn xét các biến thể, jit.c:1503 kiểm tra LSE và hàm đánh thức. Mẫu không kèm các cờ hiệu lực hay địa chỉ lệnh ARM. Cần đối chiếu bản dịch thực trước khi gán toàn bộ 10,40% cho CAS.

* Đường C qua thunk, jit.c:1459–1464,3880–3890,3933,4010–4030. Với địa chỉ trực tiếp, không thống kê, không dừng, trả về trúng, đếm từ gate_to mỗi lượt có 3 lệnh chuyển cửa, 18 lưu, 4 ghi RIP và đếm, 3 đặt in_api, 2 gọi, 1 ghi kết quả, 4 bỏ in_api và đọc poll, 1 nhánh, 17 khôi phục, 5 trả về. Tổng 58 mỗi lượt, 116 mỗi cặp ngoài thân C và CALL khách. Cửa thường dùng hai STLR và một LDAR mỗi lượt, không DMB riêng. gate_light đổi đoạn cuối sang STR, LDR, DMB ISHLD, NOP. Trong C còn đọc thử, CAS acquire và exchange release khi tắt nhakhoa (nt_thread.c:1396–1400,1501–1524,1602–1628). Mã máy của atomics tùy trình dịch.
* Đường LSE x64 khi bật cpu.khoa, cpu.ve, tắt đo và các biến thể, jit.c:1519–1536,1548–1569,1465–1469,666–671. Enter rảnh gồm 2 tải GS/TID, 3 chuẩn bị địa chỉ và hằng, CASAL, so sánh và rẽ, 3 đặt owner/depth, tổng 11. Leave cuối gồm 4 giảm depth và rẽ, 3 xóa owner và chuẩn bị, SWPAL, so sánh và rẽ, tổng 10. Mỗi gate_back thêm 6 gồm đặt RAX, pop và 4 lệnh trả. Tổng 33, hai RMW acquire-release, không DMB tường minh. Chưa tính tìm đích, CALL, NOP, poll hoặc nhánh trượt.
* khoanhe với RCpc thêm LDAPR và hai lệnh kiểm tra trước CAS, DMB ISH khi phát hiện bận. nhakhoa lạnh đọc hot, thử bit, dùng STLR và nhảy thay cụm SWPAL và kiểm tra. Không được bỏ xác nhận nóng trước khi có người ngủ (nt_thread.c:1383–1386). khoathang ở jit.c:1656–1701,2118 còn kiểm IAT, poll, byte cửa có thể vá, địa chỉ trả và poll lần nữa. Số lệnh nạp hằng tùy cửa.

**Đề xuất đo mục tiêu dưới 25 chu kỳ/cặp.** Chuyên biệt hóa điểm CALL trực tiếp tới cửa bất biến khi có cơ chế vô hiệu hóa khối lúc vá mã. Với IAT ghi được vẫn kiểm đích và byte cửa. Giữ TID trong thanh ghi khi chứng minh GS và ô TID không đổi, nếu không thì đọc lại. Dùng chung đoạn tiếp tục trong khối, tránh hai lần tra và trả qua ngăn dự đoán, vẫn phải thực hiện ghi ngăn xếp khách, giữ RIP lỗi và poll. Chỉ dùng STLR khi giao thức lạnh hiện có cho phép. Không ghép xóa cặp qua thân găng. 25 chu kỳ ở 3,2 GHz chỉ khoảng 7,8 ns. Hai thao tác nhớ phụ thuộc có thể vượt mức này dù ít lệnh.

Giữ CAS từ -1 sang -2. Nếu trượt mà cùng owner thì chỉ tăng depth. Leave còn depth giữ owner và LockCount. Lần cuối xóa owner trước nhả, gặp -6 phải đi đường đánh thức. Khác chủ đi cs_take/cs_sleep kể cả xử lý luồng bị giết. Không lưu trạng thái khóa theo địa chỉ qua Delete/Initialize (nt_thread.c:1630–1654), không giả định khóa mới cùng địa chỉ còn lạnh hay có cùng chủ. Đo vòng lặp rỗng đối chứng, chu kỳ phần cứng trên ARM64 thật, mã phát ra, trung vị và p95, tắt đếm mẫu khi đo tốc độ. QEMU chỉ kiểm đúng đắn.

## Lập lịch và thừa hưởng

* android/hieu_nang.c:49–127,141–153 chọn theo chênh lệch tick mỗi giây, trên 10% một nhân. Sáu chỗ cũ thiếu hai nếu tám luồng đầu đều đủ tải. `nhip.nhom` lấy số CPU online, giới hạn 6–12 để hạn chế số TID gửi, xóa điểm cũ trước quét, sắp TID để tránh đổi phiên vì đảo hạng. Nếu không tạo được phiên lớn, thử lại sáu luồng nặng nhất và chờ 60 lượt trước khi mở rộng. Máy thiếu ADPF hoặc app tắt gợi ý không hưởng lợi. Đây là gợi ý chung theo hạn khung, chưa nhận diện phụ thuộc từng job. tick chỉ báo CPU của luồng trình khung. Không cộng CPU song song hay dùng cả khoảng Present chứa chờ GPU làm thời gian nhóm. Chưa có mốc mở/đóng nhóm tin cậy cho phiên riêng. Xem [API gợi ý hiệu năng Android](https://developer.android.com/ndk/reference/group/a-performance-hint).
* dieu_phoi.c:246–308,365–392,498–519. role_spawn biết mặt nạ cha trước và sau ghim. [pthread_create trên Linux](https://man7.org/linux/man-pages/man3/pthread_create.3.html) sao chép affinity, kể cả khi thư viện gọi trực tiếp. library_begin/end gỡ phần engine đã đặt trong tập cũ giao CPU online, chặn bộ điều phối ghim lại giữa chừng, không giữ mutex khi vào thư viện, chỉ lượt ngoài kết thúc mới tính lại vị trí. Không nới mặt nạ một nhân chỉ vì thấy nó hẹp. Nếu đọc/ghi thất bại thì tiếp tục mở thư viện. Dọn Member qua TLS khi thoát (dieu_phoi.c:222–243).
* Phạm vi gồm d3d_vk.c:238–241,458–465, nt_vk.c:269–271,310–312 và snd.c:509–516. Luồng do driver tạo muộn khi biên dịch pipeline, submit hoặc ngoài cửa này chưa được bảo vệ. Không quét sửa TID lạ vì không biết chủ nào đặt ghim. JIT dùng role_create ở jit.c:4482,4489. Còn pthread_create trực tiếp ở nt_driver.c:216, nt_core.c:816,2993, nt_ban.c:423 và các luồng điều phối. Chưa có số chứng minh các luồng này chặn khung.
* nt_thread.c:902–910,958–960,1185–1226 chỉ áp lại nice lúc sinh khi priority hoặc class khác 0. Con mặc định có thể giữ nice của cha. Power throttling đặt 15, luồng nền ở dieu_phoi.c:385–390 đặt 5 và có thể không trả lại được dù bỏ dấu lowered. snd.c:564 và nt_snd.c:583–592 yêu cầu ưu tiên âm, AvRevert đưa về 0 thay vì giá trị trước. [Quyền đổi nice](https://man7.org/linux/man-pages/man2/getpriority.2.html) tùy giới hạn và quyền tiến trình. Không hạ rồi nâng nice mỗi khung.
* nt_thread.c:772,875,958 đặt timer slack 1 ns, bo_nho.c:745 đặt 1000 ns. [Timer slack](https://man7.org/linux/man-pages/man2/PR_SET_TIMERSLACK.2const.html) có thể truyền sang con thư viện và tăng số lần thức. Không ép về một hằng tùy ý. [Thuộc tính lập lịch pthread](https://man7.org/linux/man-pages/man3/pthread_attr_setinheritsched.3.html) mặc định kế thừa, không thấy engine đặt RT cho nhóm. dieu_phoi.c:110 tắt sched_setattr trên Android. SetThreadAffinityMask, GroupAffinity và IdealProcessor ở nt_thread.c:1193–1221 chỉ lưu trạng thái khách.

## Đo tiếp

Chạy ma trận 00, 10, 01, 11 trên nền `nhip.canbang=1`, khởi động mới trước tạo thiết bị, cùng cảnh, cùng hạn khung và điều kiện nhiệt, đảo thứ tự nhiều lượt. Ghi số TID thực được gợi ý, mặt nạ cha/con khi sinh, nice, slack, thời gian worker về cuối, chờ của luồng chính, p50/p95/p99 khung, số khung trên 2 lần trung vị và nhiệt. Tách tải cảnh khỏi chơi ổn định. Giữ tắt nếu không thấy cải thiện lặp lại hoặc tăng giật. Bộ đếm thuvien đếm lần vào phạm vi, nhom đếm lần cập nhật thành công với trên sáu TID, không đo số khung tiết kiệm.
