# Hợp đồng giữa các tệp

- `vg.h` và `nt.h` là giao diện chung. Không sửa hai tệp này; cần thêm gì thì khai trong tệp của mình và báo lại.
- Mỗi người chỉ ghi tệp được giao. Không đụng git.
- C11 GNU, `-O2 -Wall -Wextra` không cảnh báo, dịch được bằng cả `gcc` (x86-64) và `aarch64-linux-gnu-gcc`. Chỉ dùng libc, libm, pthread.
- Chú thích bằng tiếng Việt, ngắn, chỉ nơi cần nói lý do. Tên biến và hàm bằng tiếng Anh.
- Không chép mã từ Wine, ReactOS, Box64, FEX hay Mesa. Viết từ tài liệu công khai của Microsoft, Intel, Arm và từ hiểu biết của mình.
- `execute(c, i, next)`: chạy đúng một lệnh. Luôn đặt `c->rip` (mặc định là `next`). `O_NATIVE` gọi `native_call(c, i->imm)` của run.c.
- Cờ: `c->nzcv` chứa SF, ZF, CF, OF ở bit 31, 30, 29, 28. PF suy từ số bit 1 của `c->pf & 0xff`. AF không giữ.
- Lệnh có `lock`, và XCHG với bộ nhớ, phải nguyên tử thật.
- XMM: cất đúng thứ tự byte little endian.
