// Tiến trình 32 bit (WOW64) chạy trên engine 64 bit: bảng chữ ký hàm, bộ nạp PE32, cầu gọi hai chiều.
#pragma once
#include "nt_ext.h"
#include <sys/stat.h>

typedef struct { u16 o32, o64, len; u8 kind; } WowField;             // kind 0: chép len byte. 1: số cỡ con trỏ, không dấu. 2: con trỏ, handle hay số có dấu. 3: VARIANT
typedef struct { u16 size32, size64; u16 first, count; u8 sized; } WowLayout; // sized: ô đầu là cỡ của struct
typedef struct { Guid iid; u32 first; u16 count; const char *name; } WowIface; // giao diện COM: chữ ký từng hàm nằm liền nhau trong wow_methods
extern const i16 wow_hooks[16];              // [loại móc + 1]: 1 + số trong wow_cbs, 0 nếu lParam không phải đổi
enum { WOW_CBT = 0x7fff };                   // số giả cho móc WH_CBT: kiểu của lParam tuỳ mã nên không có chữ ký cố định
void wow_cb_note(u32 fn, u32 sig);
extern const char *const wow_cbs[];         // chữ ký các kiểu callback có tham số phải đổi
extern const char wow_methods[]; extern const WowIface wow_ifaces[]; extern const u32 wow_iface_count;
extern const char wow_sigs[];
extern const u32 wow_sig_at[], wow_sig_count, wow_layout_count;
extern const WowField wow_fields[];
extern const WowLayout wow_layouts[];
enum { WL_CREATESTRUCT, WL_NCCALC, WL_WINDOWPOS, WL_DRAWITEM, WL_MEASUREITEM, WL_DELETEITEM, WL_COMPAREITEM, WL_NMHDR, WL_COPYDATA, WL_HELPINFO, WL_LCONV, WL_MDICREATE, WL_MINMAX, WL_STYLE, WL_RECT,
       WL_NMLISTVIEW, WL_WNDCLASSEX, WL_LVITEM, WL_LVCOLUMN, WL_LVFIND, WL_TVINSERT, WL_TVITEM, WL_TCITEM, WL_HDITEM, WL_NMLVDISP, WL_NMTREEVIEW, WL_NMTVDISP, WL_NMCUSTOMDRAW, WL_TBBUTTON, WL_TOOLINFO, WL_OTMA, WL_OTMW };
extern const i16 wow_named[];
int wow_message_layout(u32 msg, u64 w, u64 l);  // struct mà lParam của thông điệp trỏ tới (WL_*), -1 nếu không phải đổi. l là địa chỉ struct 64 bit, 0 khi chưa có

// nt_wow_mem.c
u32 wow_token(u64 v);                       // giá trị 64 bit mà mã 32 bit chỉ cầm chứ không đọc (FILE *, handle là con trỏ): đổi thành số 32 bit
bool wow_untoken(u32 t, u64 *v);
char *wow_low_str(const char *s);

// nt_wow.c
void wow_conv(const WowLayout *l, void *p64, void *p32, bool to64);
u32 wow_ptr32(u64 v);
u64 wow_call_words(Cpu *c, u32 fn, int n, const u32 *v, bool thisc, double *st0); // gọi hàm 32 bit với khung đã xếp sẵn; trả về edx:eax. st0 khác NULL: hàm trả số thực. thisc: v[0] nằm trong ecx
u64 wow_ptr64(u32 v);
u64 wow_obj64(u32 v, u32 iface);            // đối tượng COM mà mã 32 bit đưa vào: của engine thì trả đối tượng thật, của chương trình thì trả bản đại diện có bảng hàm 64 bit
u32 wow_iface_named(const char *name);
bool wow_is_rev(u64 v);                      // v là bản đại diện của một đối tượng do chương trình 32 bit viết
u64 wow_engine_at(Cpu *c, u64 at, int n, const u64 *v); // nt_wow_api.c
u32 wow_stub_named(const char *dll, const char *name, u64 at64);
u32 wow_door_of(u64 at64);
const char *wow_stub_name(u64 at);
bool wow_prepare_teb(Thread *owner);
void wow_release_teb(Cpu *c);
void wow_thread(Cpu *c);
enum { WOW_ERRNO = 0x800 };                  // chỗ trong TEB32 giữ errno mà chương trình thấy
extern __thread int *wow_errno;
typedef struct { const char *name; int bytes; bool (*fn)(Cpu *c, u32 *a, u64 *out); } WowSpecial; // bytes < 0: cdecl. fn trả false: đi tiếp đường chung
extern const WowSpecial wow_specials[];     // nt_wow_api.c

// nt_wow_vk.c: Vulkan 32 bit
int vk32_find(const char *name);             // số thứ tự + 1, 0 nếu không phải lệnh đổi được
int vk32_bytes(int k);
u64 vk32_call(Cpu *c, int k, u32 *a);

// nt_wow_com.c
void wow_hook_before(Cpu *c, char h, u32 *a);
u64 wow_hook_after(Cpu *c, char h, u32 *a, u64 r);
bool wow_hook_instead(Cpu *c, char h, const char *name, int slot, u32 *a, u64 *out);
void *wow_sends(u32 at, u32 iface);         // malloc
void *wow_chain(u32 at, u32 iface);

u32 wow_shadow_get(u64 res, u32 sub, u32 type, u64 high, size_t size); // bản ở vùng thấp của một vùng Map trên 4 GB
void wow_shadow_put(u64 res, u32 sub);
void wow_shadow_flush(u64 res, u32 at, u32 n);
u64 wow_cs_cell(u32 *p);                     // nt_wow.c: CRITICAL_SECTION của chương trình thành ô thật của engine

// nt_wow_pe.c
bool wow_unload(Cpu *c, u32 base);
typedef struct Mod32 {
    struct Mod32 *next;
    bool pinned, unresolved;
    u8 resource_tag;
    u32 base, size, entry, tls_dir, tls_index; int refs; bool exe, started, embedded, quiet, noticed;
    u32 seq, order; u32 *deps; int dep_n;     // thứ tự nạp, thứ tự DllMain; gốc các DLL nó giữ
    dev_t dev; ino_t ino;
    char name[64], path[1024];
} Mod32;
extern Mod32 *wow_modules;                  // EXE đứng đầu
u32 wow_proc(u32 module, const char *name, u32 ordinal);
u32 wow_library(const char *name, u32 *err);
Mod32 *wow_module_at(u32 at);
Mod32 *wow_module_named(const char *name);
u32 wow_library_flags(const char *name, u32 flags, u32 *err);
u32 wow_module_query(const char *name, u32 address, u32 flags);
Mod32 *wow_resource_handle(u32 handle);
extern u32 wow_peb;
u32 wow_data(const char *name);             // nt_wow_api.c: biến do msvcrt xuất ra, 0 nếu không biết

u32 wow_wrap_iid(u64 real, u32 iid);        // bản đại diện theo giao diện ghi trong IID
const WowLayout *wow_variant_layout(void);
u64 wow_param64(u32 v);                     // như wow_ptr64, nhưng giữ nguyên bản đại diện của đối tượng COM

// nt_wow_d3d12.c: giao diện của Direct3D 12 đứng sau wow_iface_count giao diện của bảng sinh
enum { WOW12_IFACES = 21 };
const WowIface *wow12_iface(u32 k);
const char *wow12_sig(u32 k, int slot);
int wow12_kind(u64 real);
const char *wow12_export(const char *name);
void *wow12_arg(const char *s, u32 at, const u32 *a, void *small, size_t room);
bool wow12_hook(Cpu *c, char h, int slot, u32 *a, u64 *out);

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
