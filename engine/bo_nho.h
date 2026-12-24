// Sổ RAM của Vigil: mọi phần giữ bộ nhớ lớn khai vào đây, để biết RAM đi đâu và dọn đúng chỗ khi máy sắp thiếu.
// Luật: dọn chỉ được bỏ thứ dựng lại được hoặc thứ Windows cho phép bỏ. Không bao giờ mất dữ liệu của chương trình, không giảm chất lượng hình.
#pragma once
#include "vg.h"
#include <stdio.h>

enum { RAM_GAME, RAM_HEAP, RAM_STACK, RAM_IMAGE, RAM_FILE, RAM_CODE, RAM_TEXTURE, RAM_BUFFER, RAM_UPLOAD, RAM_SHADER, RAM_MEDIA, RAM_OTHER, RAM_KINDS };
void ram_add(int kind, i64 bytes);                // cộng, trừ số byte đang giữ. Rẻ, gọi được từ nhiều luồng
u64 ram_held(int kind);
// Mức áp lực: 0 thoải mái, 1 bắt đầu ít, 2 sắp thiếu, 3 rất thiếu
int ram_pressure(void);
void ram_pressure_hint(int level);                // app Android gọi từ onTrimMemory. Có hiệu lực 30 giây
// Hàm dọn: trả số byte đã trả lại. Gọi trên luồng nền của bo_nho.c, từ rẻ tới đắt (cost nhỏ gọi trước), dừng khi đủ.
// fn NULL: gỡ hàm đã đăng ký với who này, và chờ lượt đang chạy xong; đừng giữ khóa mà hàm dọn cần khi gỡ.
typedef u64 (*RamTrim)(int level, void *who);
void ram_trimmer(const char *name, int cost, RamTrim fn, void *who);
void ram_report(FILE *f);                         // in cùng opt_report: từng loại giữ bao nhiêu, RAM thật, swap, lỗi trang lớn mỗi giây

typedef struct { u64 total, avail, swap_total, swap_free, rss, swap, anon, file, minflt, majflt; } RamInfo; // byte, trừ hai số lỗi trang
void ram_info(RamInfo *o);                        // đọc /proc ngay lúc gọi. Trong cgroup có giới hạn thì total và avail theo giới hạn đó
void ram_start(void);                             // bật luồng nền nếu chưa có. Tự bật khi các loại cộng lại quá 64 MB
void ram_watch(void (*fn)(int level));            // gọi trên luồng nền mỗi khi mức đổi
void ram_tidy(u64 (*fn)(int level));              // gọi chừng 2 giây một lần dù máy đang thoải mái, khi mem.tra bật: trả thứ chương trình đã bỏ
u64 ram_present(u64 at, u64 size);                // số byte đang nằm trong RAM thật của khoảng này
u64 ram_used(u64 at, u64 size);                   // như trên, kể cả phần đang ở swap
void ram_cool(u64 at, u64 size);                  // chương trình nói khoảng này chưa cần: để máy lấy lại trước. Dữ liệu còn nguyên
