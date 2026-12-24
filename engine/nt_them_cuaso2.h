// Đồ dùng chung của các tệp nt_them_cuaso2_*.c. Mỗi hàm khai bằng W(dll, tên) là một dòng của bảng api_cuaso2 trong nt_them_cuaso2.c.
#pragma once
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wmisleading-indentation"
#define GUI_INTERNAL
#include "nt_ext.h"
#include "screen.h"
#include "ob.h"
#include <math.h>
#include <pthread.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>
#include <sys/stat.h>
#define W(dll, name) u64 c2_##dll##_##name(Cpu *); u64 c2_##dll##_##name(__attribute__((unused)) Cpu *c)
static inline u64 c2_pass(Cpu *c, const char *dll, const char *name, int n) { u64 a[14]; for (int i = 0; i < n; i++) a[i] = arg(c, i); const u64 f = api_address(dll, name); if (!f) { set_err(c, 127); return 0; } return guest_call(c, f, n, a); }
static inline u64 win(const char *dll, const char *fn, int n, const u64 *a) { const u64 f = api_address(dll, fn); if (!f) { set_err(&self->cpu, 127); return 0; } return guest_call(&self->cpu, f, n, a); }
#define WIN(dll, fn, ...) win(dll, fn, (int)(sizeof((u64[]){ __VA_ARGS__ }) / 8), (u64[]){ __VA_ARGS__ })
#define U32W(fn, ...) WIN("user32", fn, __VA_ARGS__)
#define FWD(dll, name, to, fn, n) W(dll, name) { return c2_pass(c, to, #fn, n); }          // cùng tham số, hàm khác tên
#define VAL(dll, name, v) W(dll, name) { return v; }                                       // câu trả lời cố định theo tài liệu
#define ERR(dll, name, e, v) W(dll, name) { set_err(c, e); return v; }                     // lỗi đúng kiểu của Windows
enum { S_FALSE = 1 };
#define E_UNEXPECTED 0x8000FFFFu
#define E_ACCESSDENIED 0x80070005u
#define E_HANDLE 0x80070006u
#define E_NOTFOUND 0x80070490u
#define DISP_E_TYPEMISMATCH 0x80020005u
#define DISP_E_OVERFLOW 0x8002000Au
#define DISP_E_BADINDEX 0x8002000Bu
typedef struct { u16 vt, r[3]; union { u64 q; i64 i8; i32 i4; u32 u4; i16 i2; u16 u2; i8 i1; u8 u1; float r4; double r8; void *p; u64 rec[2]; }; } Var;
static inline u16 *task_w(const char *s) { const size_t n = a2w(s, -1, NULL, 0); u16 *o = proc_alloc((n + 1) * 2, false); if (o) a2w(s, -1, o, n + 1); return o; }
static inline u16 *task_dup(const u16 *s) { const size_t n = wlen(s) + 1; u16 *o = proc_alloc(n * 2, false); if (o) memcpy(o, s, n * 2); return o; }
static inline char *txt(const u16 *s) { if (!s) return NULL; const size_t n = w2a(s, -1, NULL, 0); char *o = malloc(n + 1); if (o) w2a(s, -1, o, n + 1); return o; }      // free
static inline char *txt_aw(const void *s, bool w) { return !s ? NULL : w ? txt(s) : strdup(s); }
static inline void out_aw(void *o, u32 cap, const char *s, bool w) { if (!o || !cap) return; if (w) a2w(s, -1, o, cap); else snprintf(o, cap, "%s", s); }
static inline u64 bstr8(const char *s) { u16 *w = task_w(s); const u64 r = WIN("oleaut32", "SysAllocString", (u64)w); proc_free(w); return r; }
static inline u64 bstr16(const u16 *s) { return WIN("oleaut32", "SysAllocString", (u64)s); }
