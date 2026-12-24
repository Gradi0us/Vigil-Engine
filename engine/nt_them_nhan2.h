// Phần chung của các tệp nt_them_nhan2*.c: gọi hàm Windows khác qua đúng cửa mà chương trình gọi, đổi chữ A/W, bảng hàm từng tệp.
#pragma once
#pragma GCC diagnostic ignored "-Wmisleading-indentation" // các hàm ngắn viết gọn trên một dòng
#pragma GCC diagnostic ignored "-Wformat-truncation" // cắt bớt chữ quá dài là cố ý
#define _GNU_SOURCE
#include "nt_ext.h"
#include <pthread.h>
#include <time.h>
#include <unistd.h>
#include <strings.h>
#include <sys/stat.h>

#define UNUSED __attribute__((unused))
#define F(n) static u64 f_##n(Cpu *c UNUSED)
#define AW(n) static u64 g_##n(Cpu *c, bool w); static u64 f_##n##A(Cpu *c) { return g_##n(c, false); } static u64 f_##n##W(Cpu *c) { return g_##n(c, true); } static u64 g_##n(Cpu *c UNUSED, bool w UNUSED)
#define E1(n, v) F(n) { return v; }                    // chỉ có một câu trả lời đúng trên máy này
#define E2(n, v) F(n##A) { return v; } F(n##W) { return v; }
#define FAILS(n, e) F(n) { return fail(c, e); }
#define FAILS2(n, e) F(n##A) { return fail(c, e); } F(n##W) { return fail(c, e); }
#define SAME(from, dll, to, n) F(from) { return pass(c, dll, #to, n); }
#define SAME2(from, dll, to, n) F(from##A) { return pass(c, dll, #to "A", n); } F(from##W) { return pass(c, dll, #to "W", n); }
#define NTS(from, dll, to, n) F(from) { set_err(c, 0); return nts(c, (u32)pass(c, dll, #to, n)); }
enum { S_PARAM = 0xC000000Du, S_NOTIMPL = 0xC0000002u, S_SMALL = 0xC0000023u, S_NOMEM = 0xC0000017u, S_NONAME = 0xC0000034u, S_HANDLE = 0xC0000008u, S_NOTSUP = 0xC00000BBu, S_OVERFLOW = 0x80000005u, S_DENIED = 0xC0000022u, S_PRIV = 0xC0000061u, S_LEN = 0xC0000004u, S_CLASS = 0xC0000003u, S_NOTFOUND = 0xC0000225u };
static UNUSED u64 call(Cpu *c, const char *dll, const char *name, int n, const u64 *a) { u64 f = api_address(dll, name); if (!f) { set_err(c, 127); return 0; } return guest_call(c, f, n, a); }
#define CALL(dll, name, ...) call(c, dll, name, (int)(sizeof((u64[]){ __VA_ARGS__ }) / 8), (u64[]){ __VA_ARGS__ })
#define K32(name, ...) CALL("kernel32", name, __VA_ARGS__)
#define ADV(name, ...) CALL("advapi32", name, __VA_ARGS__)
#define NTD(name, ...) CALL("ntdll", name, __VA_ARGS__)
static UNUSED u64 pass(Cpu *c, const char *dll, const char *name, int n) { u64 a[16]; for (int i = 0; i < n; i++) a[i] = arg(c, i); return call(c, dll, name, n, a); }
static UNUSED u64 fail(Cpu *c, u32 e) { set_err(c, e); return 0; }
static UNUSED u32 status_of(u32 e) {
    switch (e) { case 2: return S_NONAME; case 3: return 0xC000003Au; case 5: return S_DENIED; case 6: return S_HANDLE; case 8: return S_NOMEM; case 50: return S_NOTSUP; case 87: return S_PARAM; case 122: return S_SMALL; case 183: return 0xC0000035u; case 234: return S_OVERFLOW;
        case 259: return 0x8000001Au; case 1168: return S_NOTFOUND; case 1300: return 0x106; case 1314: return S_PRIV; case 1336: return 0xC0000077u; case 1337: return 0xC0000078u; case 1338: return 0xC0000079u; case 1344: return 0xC0000099u; }
    return 0xC0000001u;
}
static UNUSED u64 nts(Cpu *c, u64 ok) { return (u32)ok ? 0 : status_of(get_err(c)); }
typedef struct { u16 len, max; u32 pad; u64 buf; } UStr;
#define US(i) ((UStr *)arg(c, i))
#define UW(u) ((u16 *)(u)->buf)
// chữ tham số -> UTF-8 trong b; NULL giữ nguyên là NULL
static UNUSED char *str_in(u64 p, bool w, char *b, size_t cap) { if (!p) return NULL; if (w) w2a((u16 *)p, -1, b, cap); else snprintf(b, cap, "%s", (char *)p); return b; }
#define SARG(v, i, n) char v##_b[n]; char *v = str_in(arg(c, i), w, v##_b, sizeof v##_b)
// UTF-8 -> chữ ra; trả số ký tự cần kể cả số 0, chỉ ghi khi vừa
static UNUSED u32 str_put(u64 d, u32 cap, const char *s, bool w) { u32 n = (u32)(w ? a2w(s, -1, NULL, 0) : strlen(s)) + 1; if (d && n <= cap) { if (w) a2w(s, -1, (u16 *)d, cap); else memcpy((void *)d, s, n); } return n; }
static UNUSED u64 str_heap(const char *s, bool w) { u32 n = str_put(0, 0, s, w); u64 p = (u64)proc_alloc(w ? n * 2ull : n, true); if (p) str_put(p, n, s, w); return p; }
static UNUSED void ustr_text(const UStr *u, char *b, size_t cap) { if (cap) *b = 0; if (u && u->buf) w2a(UW(u), u->len / 2, b, cap); }
// OBJECT_ATTRIBUTES -> tên sau cùng (bỏ \BaseNamedObjects\...), để mở bằng hàm Win32
static UNUSED void oa_name(u64 oa, char *b, size_t cap) { *b = 0; if (!oa) return; UStr *u = *(UStr **)(oa + 16); char t[600]; ustr_text(u, t, sizeof t); char *s = strrchr(t, '\\'); snprintf(b, cap, "%s", s ? s + 1 : t); }
static inline u32 rd4(const void *p) { u32 v; memcpy(&v, p, 4); return v; }
static inline u16 rd2(const void *p) { u16 v; memcpy(&v, p, 2); return v; }
static inline u64 rd8(const void *p) { u64 v; memcpy(&v, p, 8); return v; }
static inline void wr4(void *p, u32 v) { memcpy(p, &v, 4); }
static inline void wr2(void *p, u16 v) { memcpy(p, &v, 2); }
static inline void wr8(void *p, u64 v) { memcpy(p, &v, 8); }
void nhan2_add(const Api *a); // nối bảng của một tệp vào api_nhan2 trước khi main chạy
u64 nhan2_ioctl(u64 h, u32 code, const void *in, u32 nin, void *out, u32 nout, u32 *got);
u64 nhan2_device_open(const char *name, u32 access, u32 *err);
#define JOIN(tab) __attribute__((constructor)) static void join_##tab(void) { nhan2_add(tab); }
