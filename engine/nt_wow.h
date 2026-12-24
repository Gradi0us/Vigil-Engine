// Tiến trình 32 bit (WOW64) chạy trên engine 64 bit: bảng chữ ký hàm, bộ nạp PE32, cầu gọi hai chiều.
#pragma once
#include "nt_ext.h"

typedef struct { u16 o32, o64, len; u8 kind; } WowField;             // kind 0: chép len byte. 1: số cỡ con trỏ, không dấu. 2: con trỏ, handle hay số có dấu
typedef struct { u16 size32, size64; u16 first, count; u8 sized; } WowLayout; // sized: ô đầu là cỡ của struct
typedef struct { Guid iid; u32 first; u16 count; const char *name; } WowIface; // giao diện COM: chữ ký từng hàm nằm liền nhau trong wow_methods
extern const char wow_methods[]; extern const WowIface wow_ifaces[]; extern const u32 wow_iface_count;
extern const char wow_sigs[];
extern const u32 wow_sig_at[], wow_sig_count, wow_layout_count;
extern const WowField wow_fields[];
extern const WowLayout wow_layouts[];
enum { WL_CREATESTRUCT, WL_NCCALC, WL_WINDOWPOS, WL_DRAWITEM, WL_MEASUREITEM, WL_DELETEITEM, WL_COMPAREITEM, WL_NMHDR, WL_COPYDATA, WL_HELPINFO, WL_LCONV, WL_MDICREATE, WL_MINMAX, WL_STYLE, WL_RECT,
       WL_NMLISTVIEW, WL_WNDCLASSEX };
extern const i16 wow_named[];

// nt_wow_mem.c
u32 wow_token(u64 v);                       // giá trị 64 bit mà mã 32 bit chỉ cầm chứ không đọc (FILE *, handle là con trỏ): đổi thành số 32 bit
bool wow_untoken(u32 t, u64 *v);
char *wow_low_str(const char *s);

// nt_wow.c
void wow_conv(const WowLayout *l, void *p64, void *p32, bool to64);
u32 wow_ptr32(u64 v);
u64 wow_ptr64(u32 v);
u32 wow_stub_named(const char *dll, const char *name, u64 at64);
void wow_thread(Cpu *c);
enum { WOW_ERRNO = 0x800 };                  // chỗ trong TEB32 giữ errno mà chương trình thấy
extern __thread int *wow_errno;
typedef struct { const char *name; int bytes; bool (*fn)(Cpu *c, u32 *a, u64 *out); } WowSpecial; // bytes < 0: cdecl. fn trả false: đi tiếp đường chung
extern const WowSpecial wow_specials[];     // nt_wow_api.c

// nt_wow_pe.c
typedef struct Mod32 {
    struct Mod32 *next;
    u32 base, size, entry, tls_dir, tls_index; int refs; bool exe, started;
    char name[64], path[1024];
} Mod32;
extern Mod32 *wow_modules;                  // EXE đứng đầu
u32 wow_proc(u32 module, const char *name, u32 ordinal);
u32 wow_library(const char *name, u32 *err);
Mod32 *wow_module_at(u32 at);
Mod32 *wow_module_named(const char *name);
extern u32 wow_peb;
u32 wow_data(const char *name);             // nt_wow_api.c: biến do msvcrt xuất ra, 0 nếu không biết

// nt_wow_seh.c
_Noreturn void wow_raise(Cpu *c, u32 code, u32 flags, u32 at, int n, const u32 *info);

// Cửa API của bản 64 bit: có thể có 5 byte NOP đứng trước F4 <số>. false: at không phải cửa API
static inline bool wow_is_stub(u64 at, u32 *k) {
    const u8 *p = (const u8 *)at;
    if (p[0] == 0x0f && p[1] == 0x1f && p[2] == 0x44) p += 5;
    if (p[0] != 0xf4) return false;
    memcpy(k, p + 1, 4);
    return true;
}
