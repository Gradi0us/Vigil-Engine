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
void ram_pressure_hint(int level);                // app Android gọi từ onTrimMemory
// Hàm dọn: trả số byte đã trả lại. Gọi trên luồng nền của bo_nho.c, từ rẻ tới đắt (cost nhỏ gọi trước), dừng khi đủ
typedef u64 (*RamTrim)(int level, void *who);
void ram_trimmer(const char *name, int cost, RamTrim fn, void *who);
void ram_report(FILE *f);                         // in cùng opt_report: từng loại giữ bao nhiêu, RAM thật, swap, lỗi trang lớn mỗi giây
