# Bộ nhớ và CPU khi đổi cảnh

Sáu lượt trong VIEC cho thấy vg-odia đọc lại 20–38 nghìn trang/2 s ở đỉnh (ước lượng 78–148 MiB nếu trang 4 KiB). Đây chỉ là một phần lưu lượng swap. Chọn 1, 2, 5 để giảm đọc lại, giảm ghi và bớt tranh CPU. Chưa có số đo A/B. Khung 30 FPS chỉ có 33,3 ms trong khi CPU lúc yên đã mất 35–40 ms. Bốn PC JIT chưa đủ chứng minh chờ bận.

## 1. Đường đi

Trang ẩn danh đã swap phải giải nén nếu vắng khỏi swap cache. process_vm_readv chép sang bản riêng để vùng nguồn có thể bị trả đồng thời. pwrite có đệm chép thêm vào page cache. Đường trực tiếp hiện có thử O_DIRECT với ô 2 MiB (luồng chia nhỏ ghi 512 KiB), vẫn cần bản riêng để so sau khi khóa ghi. Căn chỉnh phụ thuộc hệ tệp. Không giữ khóa qua I/O để bỏ một lần chép. io_uring chỉ đổi cách nộp I/O, không giải quyết lỗi trang, không thử syscall lạ khi bộ lọc Android có thể kết thúc tiến trình.

MADV_COLD hạ ưu tiên, PAGEOUT yêu cầu thu hồi theo nơi lưu do nhân chọn. Dùng madvise trực tiếp trong cùng tiến trình. process_madvise gom iovec nhưng cần pidfd và quyền phù hợp. Cả hai không chuyển nội dung zram sang tệp riêng của ứng dụng. Writeback của zram cần máy cấu hình thiết bị nền. Vì vậy ưu tiên ô nguội còn trong RAM, rồi ô ít swap nhất, kiểm tra lại trước khi chép. Giữ lượt cứu khi RAM giảm nhanh.

[madvise](https://man7.org/linux/man-pages/man2/madvise.2.html) · [process_madvise](https://man7.org/linux/man-pages/man2/process_madvise.2.html) · [zram](https://docs.kernel.org/admin-guide/blockdev/zram.html) · [O_DIRECT](https://man7.org/linux/man-pages/man2/open.2.html) · [seccomp](https://man7.org/linux/man-pages/man2/seccomp.2.html)

## 2. Chọn nơi cất

Chỉ lấy mẫu ô ẩn danh cư trú đã qua bộ lọc tuổi lúc dọn trước. Ước lượng tỷ lệ bằng mã hóa chuỗi từ lặp ở bốn vị trí, tối đa 1 KiB/ô, 32 ô/s. Nếu còn swap và nén tốt, hoãn ghi để nhân tự quản lý. Sau 30 s hoặc khi cứu thì bỏ ưu tiên. Mẫu không đại diện cho mọi thuật toán zram. Trang vừa quay về làm đặt lại tuổi. Pagemap không cho biết luồng nào dùng trang.

Ước lượng nếu 2,5 GB/10 s đều cần nén, tốc độ 1 GB/s tốn 25% một nhân. Tỷ lệ 2:1 tiết kiệm 1,25 GB so với bản thô nếu bỏ được bản gốc, gần như không thêm gì so với zram cùng tỷ lệ. Giải nén 1,7 GB/s ở 2 GB/s tốn 85% một nhân. Không tự nén vùng GPU còn ánh xạ vì phải đồng bộ truy cập thiết bị và có thể phải giữ cả hai bản.

## 3. Đọc trước

majflt theo luồng chỉ có số đếm. Có thể đối chiếu với các bit present mới liền kề trên cùng ánh xạ tệp, thử một WILLNEED 128 KiB cho đoạn kế khi còn dư ngân sách, ngừng nếu áp lực tăng hoặc đoán trượt. Không suy ra chắc chắn địa chỉ lỗi luồng chính. Hoãn vì đã có dự đoán theo ô trong disk_cache và kéo theo nhóm từng tăng chi phí CPU theo ghi chú ahead_on.

[pagemap](https://docs.kernel.org/admin-guide/mm/pagemap.html) · [fadvise](https://man7.org/linux/man-pages/man2/posix_fadvise.2.html)

## 4. Trang lớn

Trang cơ sở do nhân chọn. Với 2 MiB có 512 trang 4 KiB hoặc 128 trang 16 KiB. THP có thể giảm lỗi và áp lực TLB nhưng tăng cấp phát thừa và chi phí gom trang. Đã có mem.tranglon trong đường JIT và dò THP trong bo_nho.c. Đo AnonHugePages và độ trễ trước khi mở rộng sang heap nóng. [THP](https://docs.kernel.org/admin-guide/mm/transhuge.html)

## 5. Luồng dọn

role_background có thể nới mặt nạ khi tải. Chọn nhóm cpu_capacity thấp nhất trong tập được phép trước khi đăng ký vai trò. Nếu thiếu dữ liệu hoặc các nhân ngang nhau thì giữ nguyên. Rủi ro là dọn chậm khi cứu. Đo cùng lượng RAM thu hồi và số lần bị giết. Xếp hạng và lấy mẫu ngoài vm_mu, giữ kiểm tra cuối dưới khóa để tránh đổi ánh xạ nhầm. [Affinity](https://man7.org/linux/man-pages/man2/sched_setaffinity.2.html)

## Vòng 3 — chạm lại và độ trễ

Trong nt_core_odia.h, disk_move chọn bucket theo tuổi ổn định **trước** khi ghi. disk_waste cộng phần chưa thấy đọc khi bỏ ô hoặc thấy tách bản, và disk_move còn tính bản ghi không gắn được. disk_cache thấy trang tệp thì xóa unread. Do đó 549 MiB không xác định số byte đọc lại sau 5–30 giây. Cần đếm riêng lần chạm đầu sau khi gắn. disk_fit chỉ nhận MEM_PRIVATE đọc ghi, loại MEM_MAPPED. Không có nhãn heap ở đây. Một vùng vừa commit và điền đầy trong lúc nạp có thể nhanh chóng đủ điều kiện vì disk_rank đếm trang, không biết lần ghi cuối. disk_area cũ gom theo biên 64 MiB, disk_repeat cũ chỉ theo ngăn. Dùng base của Region và địa chỉ ô, hết hạn lịch sử, giữ đường cứu. Dùng tuổi ổn định làm xấp xỉ, không phát hiện ghi đè tại chỗ nếu trạng thái trang không đổi.

[pagemap](https://docs.kernel.org/admin-guide/mm/pagemap.html) cho trạng thái trang, [stat](https://man7.org/linux/man-pages/man5/proc_pid_stat.5.html) cho số lỗi theo luồng. Không nguồn nào ghép được thời gian, địa chỉ và TID từng lỗi. Chọn đo pread một trang ở ô đã gắn, kiểm [mincore](https://www.man7.org/linux/man-pages/man2/mincore.2.html) trước, không đuổi trang để ép mẫu lạnh. Đây là ảnh chụp tức thời, đọc thử vẫn có thể trúng đệm. Chỉ thử [WILLNEED](https://man7.org/linux/man-pages/man2/posix_fadvise.2.html) khi có tín hiệu lỗi nặng luồng chính cùng kỳ với chạm mới. Đây là tương quan, nhân có thể đọc ít hơn yêu cầu. Dừng theo phản hồi từ ánh xạ của game.
