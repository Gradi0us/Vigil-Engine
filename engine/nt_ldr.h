// Danh sách module như chương trình thấy: gộp DLL tích hợp, ảnh PE32+ và (tiến trình 32 bit) ảnh PE32.
#pragma once
#include "nt.h"
typedef struct { u64 base, size, entry; u32 stamp, seq, refs; bool builtin, exe; char name[64], path[1024]; } ModView;
int ldr_views(ModView **out);                               // theo thứ tự nạp, EXE đứng đầu; người gọi free
bool ldr_view_at(u64 at, ModView *out);
const u8 *ldr_dir(u64 base, u64 size, int k, u32 *bytes);   // thư mục dữ liệu, đọc từ header trong bộ nhớ (PE32 hoặc PE32+)
u64 ldr_proc(const ModView *m, const char *name);           // địa chỉ mà mã của chương trình gọi được
// Dữ liệu của một tài nguyên. h: HMODULE (0 là EXE); type, name: số hoặc con trỏ UTF-16. NULL thì err là mã lỗi Windows
const u8 *ldr_resource(u64 h, u64 type, u64 name, u32 lang, u32 *size, u32 *err);
u32 ldr_next_seq(void);
// Side-by-side: DLL tên trần mà ngữ cảnh kích hoạt dẫn sang chỗ khác. NULL: không có
const char *pe_sxs_path(const char *name, char *buf, size_t cap);
void pe_release(Module *m);                                 // bỏ một lượt giữ DLL tích hợp
void pe_notice(const Module *m, u32 reason);                // báo LdrRegisterDllNotification: 1 nạp, 2 gỡ
u32 pe_notice_add(u32 flags, u64 fn, u64 ctx, u64 *cookie);
u32 pe_notice_drop(u64 cookie);
u8 *api_set_map(void);
extern u16 *cmdline_w;
int pe_find_any32(const char *file, const char *app_path, const char *first, u32 flags, bool (*accept)(const char *), char *host, size_t cap);
