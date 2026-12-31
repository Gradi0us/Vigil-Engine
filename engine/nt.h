// Khung chung cho phần Windows API. Địa chỉ của Windows và của máy là một, nên con trỏ dùng thẳng được.
#pragma once
#include "vg.h"
#include <stdio.h>
#include <stdlib.h>

// ---- khai báo một hàm API ----
// Mỗi tệp nt*.c xuất một bảng kết thúc bằng dòng toàn 0. dll viết thường, không đuôi: "kernel32", "user32", "crt"...
// pe.c tự quy tên khác về đây: kernelbase, api-ms-win-core-* -> kernel32; msvcrt, ucrtbase, api-ms-win-crt-* -> crt; ntdll giữ nguyên.
typedef u64 (*ApiFn)(Cpu *c);
typedef struct { const char *dll, *name; ApiFn fn; void *data; } Api; // data: biến xuất ra (ví dụ _acmdln) khi fn là NULL
extern const Api api_core[], api_thread[], api_seh[], api_crt[], api_gui[], api_loader[];

// Tham số thứ i (từ 0) theo quy ước gọi x64 của Windows. Lúc vào API, [rsp] là địa chỉ về.
static inline u64 *arg_home(Cpu *c) { return (u64 *)c->r[RSP] + 1; }
static inline u64 arg(Cpu *c, int i) {
    static const u8 g[4] = { RCX, RDX, R8, R9 };
    return i < 4 ? c->r[g[i]] : arg_home(c)[i];
}
static inline double argd(Cpu *c, int i) { return i < 4 ? c->x[i].g[0] : ((double *)arg_home(c))[i]; }
static inline float argf(Cpu *c, int i) { return i < 4 ? c->x[i].f[0] : *(float *)(arg_home(c) + i); }
static inline u64 retd(Cpu *c, double v) { c->x[0].g[0] = v; c->x[0].q[1] = 0; return 0; }
static inline u64 retf(Cpu *c, float v) { c->x[0].q[0] = c->x[0].q[1] = 0; c->x[0].f[0] = v; return 0; }
// Hàm nhiều tham số: cất 4 thanh ghi vào chỗ dành sẵn rồi trả về con trỏ tới ô thứ i. Mỗi ô 8 byte, số thực nằm nguyên trong ô.
static inline u64 *arg_list(Cpu *c, int i) { u64 *h = arg_home(c); h[0] = c->r[RCX]; h[1] = c->r[RDX]; h[2] = c->r[R8]; h[3] = c->r[R9]; return h + i; }
#define P(T, i) ((T *)arg(c, i))
#define U32(i) ((u32)arg(c, i))
#define I32(i) ((i32)arg(c, i))

// ---- luồng ----
typedef struct CallFrame { sigjmp_buf jb; struct CallFrame *prev; u64 rsp; } CallFrame;
typedef struct Thread {
    Cpu cpu;                       // phải đứng đầu
    u8 *teb;                       // cũng là cpu.gs
    u64 stack_low, stack_high;
    u32 id, exit_code;
    CallFrame *frames;             // các vòng chạy đang lồng nhau, vòng trong cùng đứng đầu
    void *obj;                     // đối tượng luồng của nt_thread.c
    void *gui;                     // hàng đợi thông điệp của nt_gui.c
    void *crt;                     // trạng thái riêng của nt_crt.c (errno, strtok...)
    void *seh;
} Thread;
extern __thread Thread *self;
Thread *thread_new(u64 stack_size);                 // cấp TEB, ngăn xếp, đặt cpu về trạng thái đầu
void thread_free(Thread *t);
void modules_attach(Thread *t, u32 reason);         // TLS tĩnh, TLS callback, DllMain. reason: 1 mở tiến trình, 2 mở luồng, 3 đóng luồng, 0 đóng tiến trình
_Noreturn void guest_resume(Cpu *c);                // c->r, c->rip đã là trạng thái muốn tới: bỏ các vòng C nằm dưới rsp đó rồi chạy tiếp (longjmp, unwind)
_Noreturn void process_exit(u32 code);              // nt_core.c

// TEB: lệch theo Windows x64
enum { TEB_STACKBASE = 0x08, TEB_STACKLIMIT = 0x10, TEB_SELF = 0x30, TEB_PID = 0x40, TEB_TID = 0x48, TEB_TLS = 0x58, TEB_PEB = 0x60, TEB_ERR = 0x68, TEB_TLSSLOTS = 0x1480 };
static inline void set_err(Cpu *c, u32 e) { *(u32 *)(c->gs + TEB_ERR) = e; }
static inline u32 get_err(Cpu *c) { return *(u32 *)(c->gs + TEB_ERR); }
void set_errno_err(Cpu *c);                         // đổi errno của máy thành mã lỗi Windows (nt_core.c)
u32 errno_to_win(int e);

// ---- module (pe.c) ----
typedef struct Module {
    struct Module *next;
    u64 base, size, entry;
    char name[64];                                  // tên tệp viết thường, có đuôi
    char path[1024];                                // đường dẫn kiểu Windows, UTF-8
    bool builtin;                                   // DLL viết bằng C trong engine
    int refs;
} Module;
extern Module *modules, *main_module;
void history_start(void);
void history_dump(const char *why, u32 code);
void history_graphics(const char *event, u32 code);
void history_missing(const char *name, u32 error, u32 disposition, const char *reason);
void history_exception_site(const char *phase, u32 tid, u32 code, u64 pc);
Module *module_find(const char *name);              // đã nạp chưa; nhận có hoặc không có đuôi .dll
Module *module_at(u64 addr);                        // module chứa địa chỉ
Module *module_load(const char *name, u32 *err);    // tìm bản tích hợp trước, rồi tệp cạnh EXE
u64 module_proc(Module *m, const char *name, u32 ordinal); // 0 nếu không có. name NULL: tìm theo số
void *pe_dir(Module *m, int index, u32 *size);      // thư mục dữ liệu của PE: 2 tài nguyên, 3 unwind (.pdata)
u64 api_address(const char *dll, const char *name); // địa chỉ mà mã Windows gọi được, 0 nếu engine chưa viết

// ---- chữ và đường dẫn ----
size_t w2a(const u16 *s, i64 n, char *out, size_t cap);  // UTF-16 -> UTF-8. n < 0: tới số 0. Trả về số byte cần, không kể số 0; luôn đóng bằng 0 nếu cap > 0
size_t a2w(const char *s, i64 n, u16 *out, size_t cap);  // chiều ngược lại, đếm theo u16
size_t wlen(const u16 *s);
bool path_host(const char *win, char *out, size_t cap);  // đường dẫn Windows (tương đối cũng được) -> đường dẫn máy, dò không phân biệt hoa thường (nt_core.c)
void path_win(const char *host, char *out, size_t cap);  // chiều ngược lại
extern char vg_root[1024];                               // thư mục máy đóng vai C:\. Ổ Z:\ là gốc "/"
extern char *cmdline_utf8;                               // dòng lệnh gốc của EXE
extern int g_argc; extern char **g_argv;                 // tham số của EXE, g_argv[0] là đường dẫn Windows

// ---- bộ nhớ (nt_core.c) ----
void *vg_alloc(u64 at, u64 size, int host_prot);         // mmap theo trang, at = 0 thì tự chọn; NULL nếu hỏng
void vg_unalloc(void *p, u64 size);

void log_api(const char *fmt, ...) __attribute__((format(printf, 1, 2))); // chỉ in khi trace_api
