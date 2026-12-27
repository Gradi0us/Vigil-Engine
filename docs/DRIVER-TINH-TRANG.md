# Driver thử trong Vigil

Mặc định tắt. Chỉ bật he.driver=1 trong môi trường thử riêng với mẫu tin cậy. Tiến trình riêng không phải ranh giới bảo mật. Không tải driver lên nhân máy chủ.

Từ engine, dùng make guest với x86_64-w64-mingw32-gcc, dlltool, tiêu đề ddk/ntddk.h và thư viện import ntoskrnl, hal của MinGW. Không cần WDK cho mẫu. Mẫu mau.c thử NT, lỗi nạp và lỗi tiến trình. kmdf.c thử bảng hàm sao chép và bảng con trỏ qua kmdf9.sys và kmdf.sys. Chạy thietbi.exe, driver.exe, kmdf.exe theo tests/run.sh, rồi driver.exe tat khi tắt.

R18.5 giữ ưu tiên trong KTHREAD giả lập, không điều khiển lịch hệ điều hành. Kiểm tra con trỏ, kích cỡ và biên khi đổi, đọc, ghi WDFMEMORY. Chưa kiểm chứng bằng chạy. Không hỗ trợ phần cứng thật, xác minh chữ ký hay driver chống gian lận.

Tham khảo Microsoft Learn [KeSetPriorityThread](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdm/nf-wdm-kesetprioritythread), [WdfMemoryAssignBuffer](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdfmemory/nf-wdfmemory-wdfmemoryassignbuffer), [CopyFromBuffer](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdfmemory/nf-wdfmemory-wdfmemorycopyfrombuffer), [CopyToBuffer](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdfmemory/nf-wdfmemory-wdfmemorycopytobuffer).
