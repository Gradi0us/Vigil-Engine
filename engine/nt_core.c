// Phần lõi của Windows API: handle, bộ nhớ, tệp, đường dẫn, console, giờ, biến môi trường, NLS, registry, và các DLL nhỏ đi kèm.
#define _GNU_SOURCE
#include "nt_nls.h"
#include "nt_ext.h"
#include "nt_ldr.h"
#include "vg_cpu_profile.h"
#include "nt_thieu.h"
#define set_err(c, e) api_set_error((c), (e))
#include <dirent.h>
#include <ctype.h>
#include <errno.h>
#include <strings.h>
#include <pthread.h>
#include <arpa/inet.h>
#include <poll.h>
#include <sys/eventfd.h>
#include <sys/inotify.h>
#include <math.h>
#include <sys/file.h>
#include <fcntl.h>
#include <limits.h>
#include <stddef.h>
#include "toi_uu.h"
#include "frame_log.h"
#include "jit_cache.h"
#include "smc.h"
#include "bo_nho.h"
#include <malloc.h>
#include <sched.h>
#include <signal.h>
#include <stdarg.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/syscall.h>
#include <sys/sysinfo.h>
#include <sys/uio.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

#pragma GCC diagnostic ignored "-Wformat-truncation" // snprintf ở đây cố ý cắt cho vừa

#ifndef MAP_FIXED_NOREPLACE
#define MAP_FIXED_NOREPLACE 0x100000
#endif
#ifndef F_OFD_SETLK
#define F_OFD_SETLK 37
#define F_OFD_SETLKW 38
#endif

// F(Tên): hàm API. AW(Tên): sinh cả TênA lẫn TênW, trong thân có biến w (true là bản W). Bảng ở cuối tệp liệt kê lại các tên này.
#define UNUSED __attribute__((unused))
#define F(n) static u64 f_##n(Cpu *c UNUSED)
#define AW(n) static u64 x_##n(Cpu *c, bool w); F(n##A) { return x_##n(c, false); } F(n##W) { return x_##n(c, true); } \
    static u64 x_##n(Cpu *c UNUSED, bool w UNUSED)
#define PMAX 4096
#define LOCK(m) pthread_mutex_lock(&(m))
#define UNLOCK(m) pthread_mutex_unlock(&(m))
#define MUTEX(m) static pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER
#define BAD_HANDLE (~0ull)
#define BAD32 0xffffffffull

enum {
    E_FUNCTION = 1, E_NOFILE = 2, E_NOPATH = 3, E_TOOMANY = 4, E_ACCESS = 5, E_HANDLE = 6, E_MEMORY = 8, E_BADDATA = 13, E_NOTSAMEDEV = 17, E_NOMOREFILES = 18,
    E_BADLENGTH = 24, E_SHARING = 32, E_LOCKED = 33, E_EOF = 38, E_NOTSUPPORTED = 50, E_FILEEXISTS = 80, E_PARAM = 87, E_BROKENPIPE = 109, E_DISKFULL = 112,
    E_NOTIMPL = 120, E_SMALLBUF = 122, E_NAME = 123, E_NEGSEEK = 131, E_NOTEMPTY = 145, E_NOTLOCKED = 158, E_BUSY = 170, E_EXISTS = 183, E_TOOLONG = 206,
    E_NOENV = 203, E_MOREDATA = 234, E_TIMEOUT = 258, E_NOMOREITEMS = 259, E_NOTADIR = 267, E_PENDING = 997, E_IOINCOMPLETE = 996, E_NOACCESS = 998, E_BADADDR = 487,
    E_BADFLAGS = 1004, E_EMPTYFILE = 1006, E_NOUNICODE = 1113, E_IODEVICE = 1117, E_ALIGN = 1132, E_OLDWIN = 1150, E_NOTFOUND = 1168, E_NOPRIV = 1314,
    E_NOSYSRES = 1450, E_NORESDATA = 1812, E_NORESTYPE = 1813
};

extern bool wow_on __attribute__((weak)); // decode.c: tiến trình đang chạy EXE 32 bit
#define WOW_ON __builtin_expect(&wow_on && wow_on, 0)
static inline u64 fail(Cpu *c, u32 e) { set_err(c, e); return 0; }
static inline u64 failv(Cpu *c, u32 e, u64 v) { set_err(c, e); return v; }

typedef struct { u32 lo, hi; } FT; // FILETIME: chỉ cần thẳng hàng 4 byte
static inline u64 ft_get(const FT *f) { return (u64)f->hi << 32 | f->lo; }
static inline FT ft_make(u64 v) { return (FT){ (u32)v, (u32)(v >> 32) }; }
static inline void ft_put(FT *f, u64 v) { if (f) *f = ft_make(v); }

void log_api(const char *fmt, ...) {
    if (!trace_api) return;
    va_list a; char b[1024];
    va_start(a, fmt); vsnprintf(b, sizeof b, fmt, a); va_end(a);
    fprintf(stderr, "[api %u] %s [hostpid=%d]\n", self ? self->id : 0, b, getpid());
}

// ======== chữ ========

static i16 up_delta[65536], lo_delta[65536]; // chênh lệch tới chữ hoa, chữ thường
u16 upper16(u16 u) { return (u16)(u + up_delta[u]); }
u16 lower16(u16 u) { return (u16)(u + lo_delta[u]); }
static inline u16 up16(u16 u) { return (u16)(u + up_delta[u]); }
static inline u16 lo16(u16 u) { return (u16)(u + lo_delta[u]); }

static void case_range(int a, int b, int step, int d) {
    for (int u = a; u <= b; u += step) { lo_delta[u] = (i16)d; up_delta[u + d] = (i16)-d; }
}
__attribute__((constructor)) static void case_init(void) {
    static const struct { u16 a, b; u8 step; i16 d; } r[] = {
        { 'A', 'Z', 1, 32 }, { 0xC0, 0xD6, 1, 32 }, { 0xD8, 0xDE, 1, 32 }, { 0x100, 0x12E, 2, 1 }, { 0x132, 0x136, 2, 1 }, { 0x139, 0x147, 2, 1 }, { 0x14A, 0x176, 2, 1 },
        { 0x178, 0x178, 1, -121 }, { 0x179, 0x17D, 2, 1 }, { 0x1A0, 0x1A4, 2, 1 }, { 0x1AF, 0x1AF, 1, 1 }, { 0x1CD, 0x1DB, 2, 1 }, { 0x1DE, 0x1EE, 2, 1 }, { 0x1F8, 0x21E, 2, 1 },
        { 0x222, 0x232, 2, 1 }, { 0x386, 0x386, 1, 38 }, { 0x388, 0x38A, 1, 37 }, { 0x38C, 0x38C, 1, 64 }, { 0x38E, 0x38F, 1, 63 }, { 0x391, 0x3A1, 1, 32 }, { 0x3A3, 0x3AB, 1, 32 },
        { 0x3D8, 0x3EE, 2, 1 }, { 0x400, 0x40F, 1, 80 }, { 0x410, 0x42F, 1, 32 }, { 0x460, 0x480, 2, 1 }, { 0x48A, 0x4BE, 2, 1 }, { 0x4C1, 0x4CD, 2, 1 }, { 0x4D0, 0x52E, 2, 1 },
        { 0x531, 0x556, 1, 48 }, { 0x1E00, 0x1E94, 2, 1 }, { 0x1EA0, 0x1EFE, 2, 1 }, { 0x1F08, 0x1F0F, 1, -8 }, { 0x1F18, 0x1F1D, 1, -8 }, { 0x1F28, 0x1F2F, 1, -8 },
        { 0x1F38, 0x1F3F, 1, -8 }, { 0x1F48, 0x1F4D, 1, -8 }, { 0x1F68, 0x1F6F, 1, -8 }, { 0x2160, 0x216F, 1, 16 }, { 0x24B6, 0x24CF, 1, 26 }, { 0x2C00, 0x2C2E, 1, 48 }, { 0xFF21, 0xFF3A, 1, 32 },
    };
    for (size_t i = 0; i < sizeof r / sizeof *r; i++) case_range(r[i].a, r[i].b, r[i].step, r[i].d);
    case_range(0x1C4, 0x1CA, 3, 2);
    case_range(0x1F1, 0x1F1, 1, 2);
    for (int i = 0x1C5; i <= 0x1CB; i += 3) up_delta[i] = -1, lo_delta[i] = 1;
    up_delta[0x1F2] = -1; lo_delta[0x1F2] = 1;
#if defined(__BIONIC__) && defined(M_BIONIC_SET_HEAP_TAGGING_LEVEL)
    mallopt(M_BIONIC_SET_HEAP_TAGGING_LEVEL, M_HEAP_TAGGING_LEVEL_NONE); // con trỏ có thẻ ở byte cao làm mã x86 tưởng là địa chỉ sai
#endif
}

size_t wlen(const u16 *s) { size_t n = 0; if (s) while (s[n]) n++; return n; }
static size_t wnlen(const u16 *s, size_t cap) { size_t n = 0; while (n < cap && s[n]) n++; return n; }

static int utf8_put(char *o, u32 u) {
    if (u < 0x80) { o[0] = (char)u; return 1; }
    if (u < 0x800) { o[0] = (char)(0xC0 | u >> 6); o[1] = (char)(0x80 | (u & 63)); return 2; }
    if (u < 0x10000) { o[0] = (char)(0xE0 | u >> 12); o[1] = (char)(0x80 | (u >> 6 & 63)); o[2] = (char)(0x80 | (u & 63)); return 3; }
    o[0] = (char)(0xF0 | u >> 18); o[1] = (char)(0x80 | (u >> 12 & 63)); o[2] = (char)(0x80 | (u >> 6 & 63)); o[3] = (char)(0x80 | (u & 63)); return 4;
}
// Đọc một ký tự từ tối đa n byte, trả về số byte đã dùng. Chuỗi hỏng cho U+FFFD.
static int utf8_get(const u8 *s, size_t n, u32 *u, bool *bad) {
    u8 a = s[0];
    if (a < 0x80) { *u = a; return 1; }
    int len = a >= 0xC2 && a < 0xE0 ? 2 : a >= 0xE0 && a < 0xF0 ? 3 : a >= 0xF0 && a < 0xF5 ? 4 : 0, i = 1;
    if (len) {
        u32 v = a & (0xFF >> (len + 1));
        for (; i < len && (size_t)i < n; i++) {
            u8 b = s[i], low = 0x80, high = 0xBF;
            if (i == 1) { if (a == 0xE0) low = 0xA0; if (a == 0xED) high = 0x9F; if (a == 0xF0) low = 0x90; if (a == 0xF4) high = 0x8F; }
            if (b < low || b > high) {
                // Byte tiếp nối sai miền vẫn thuộc tiền tố lỗi.
                if ((b & 0xc0) == 0x80) i++;
                *u = 0xfffd; if (bad) *bad = true;
                return i;
            }
            v = v << 6 | (b & 63);
        }
        if (i == len) { *u = v; return len; }
    }
    *u = 0xFFFD; if (bad) *bad = true;
    return i;
}
// Hai hàm đổi gốc: trả về độ dài cần, ghi tối đa cap, *put là số đã ghi. Không thêm số 0.
static size_t enc8(const u16 *s, size_t n, char *out, size_t cap, size_t *put, bool *bad) {
    size_t need = 0, done = 0; bool full = !out;
    for (size_t i = 0; i < n; i++) {
        u32 u = s[i]; char t[4];
        if (u - 0xD800 < 0x400 && i + 1 < n && s[i + 1] - 0xDC00u < 0x400) u = 0x10000 + ((u - 0xD800) << 10) + (s[++i] - 0xDC00u);
        else if (u - 0xD800 < 0x800) { u = 0xFFFD; if (bad) *bad = true; }
        size_t k = (size_t)utf8_put(t, u);
        if (!full && done + k <= cap) { memcpy(out + done, t, k); done += k; } else full = true;
        need += k;
    }
    if (put) *put = done;
    return need;
}
static size_t dec8(const char *s, size_t n, u16 *out, size_t cap, size_t *put, bool *bad) {
    size_t need = 0, done = 0; bool full = !out;
    for (size_t i = 0; i < n;) {
        u32 u; i += (size_t)utf8_get((const u8 *)s + i, n - i, &u, bad);
        size_t k = u >= 0x10000 ? 2 : 1;
        if (!full && done + k <= cap) {
            if (k == 1) out[done] = (u16)u;
            else { out[done] = (u16)(0xD800 + ((u - 0x10000) >> 10)); out[done + 1] = (u16)(0xDC00 + (u & 0x3FF)); }
            done += k;
        } else full = true;
        need += k;
    }
    if (put) *put = done;
    return need;
}
size_t w2a(const u16 *s, i64 n, char *out, size_t cap) {
    size_t put = 0, need = s ? enc8(s, n < 0 ? wlen(s) : (size_t)n, cap ? out : NULL, cap ? cap - 1 : 0, &put, NULL) : 0;
    if (cap) out[put] = 0;
    return need;
}
size_t a2w(const char *s, i64 n, u16 *out, size_t cap) {
    size_t put = 0, need = s ? dec8(s, n < 0 ? strlen(s) : (size_t)n, cap ? out : NULL, cap ? cap - 1 : 0, &put, NULL) : 0;
    if (cap) out[put] = 0;
    return need;
}
static u16 *a2w_dup(const char *s) { size_t n = a2w(s, -1, NULL, 0); u16 *w = malloc((n + 1) * 2); a2w(s, -1, w, n + 1); return w; }
static char *w2a_dup(const u16 *s, i64 n) { size_t k = w2a(s, n, NULL, 0); char *a = malloc(k + 1); w2a(s, n, a, k + 1); return a; }

// So hai chuỗi UTF-8 không phân biệt hoa thường, tối đa n byte đầu
static int cmpin(const char *a, const char *b, size_t n) {
    const u8 *p = (const u8 *)a, *q = (const u8 *)b, *pe = p + strnlen(a, n), *qe = q + strnlen(b, n);
    while (p < pe && q < qe) {
        u32 u, v;
        p += utf8_get(p, (size_t)(pe - p), &u, NULL); q += utf8_get(q, (size_t)(qe - q), &v, NULL);
        if (u < 0x10000) u = lo16((u16)u);
        if (v < 0x10000) v = lo16((u16)v);
        if (u != v) return u < v ? -1 : 1;
    }
    return (p < pe) - (q < qe);
}
static inline int cmpi(const char *a, const char *b) { return cmpin(a, b, SIZE_MAX); }

// Tham số chữ thứ i về UTF-8. Bản A dùng thẳng, bản W đổi vào buf. NULL giữ là NULL.
static const char *str_in(Cpu *c, int i, bool w, char *buf, size_t cap) {
    if (!w || !arg(c, i)) return P(char, i);
    w2a(P(u16, i), -1, buf, cap);
    return buf;
}
#define STR(v, i) char v##_buf[PMAX]; const char *v = str_in(c, i, w, v##_buf, sizeof v##_buf)

// Trả chữ ra vùng đệm theo lối của các hàm đường dẫn: vừa thì trả độ dài, thiếu thì trả cỡ cần kể cả số 0.
static u32 str_out(void *out, u32 cap, const char *s, bool w) {
    size_t n = w ? a2w(s, -1, NULL, 0) : strlen(s);
    if (!out || cap <= n) return (u32)n + 1;
    if (w) a2w(s, -1, out, cap); else memcpy(out, s, n + 1);
    return (u32)n;
}

// ======== lỗi ========

u32 errno_to_win(int e) {
    switch (e) {
    case 0: return 0;
    case EROFS: return 19; // ERROR_WRITE_PROTECT
    case ENODEV: case ENXIO: case ESTALE: case ENOTCONN: return 1167;
    case ENOMEDIUM: return 21;
    case EPERM: case EACCES: case EISDIR: case ETXTBSY: return E_ACCESS;
    case ENOENT: return E_NOFILE;
    case ENOTDIR: case ELOOP: return E_NOPATH;
    case EMFILE: case ENFILE: return E_TOOMANY;
    case EBADF: return E_HANDLE;
    case ENOMEM: return E_MEMORY;
    case EXDEV: return E_NOTSAMEDEV;
    case EEXIST: return E_EXISTS;
    case EINVAL: return E_PARAM;
    case EPIPE: return 232; // ERROR_NO_DATA: đầu kia đang đóng
    case ENOSPC: case EDQUOT: case EFBIG: return E_DISKFULL;
    case ENOTEMPTY: return E_NOTEMPTY;
    case ENAMETOOLONG: return E_TOOLONG;
    case EAGAIN: return E_LOCKED;
    case EBUSY: return E_BUSY;
    case EFAULT: return E_NOACCESS;
    case ENOSYS: case EOPNOTSUPP: return E_NOTSUPPORTED;
    case ESPIPE: return E_FUNCTION;
    case ETIMEDOUT: return E_TIMEOUT;
    case EIO: return E_IODEVICE;
    default: return 31; // ERROR_GEN_FAILURE
    }
}
void set_errno_err(Cpu *c) { set_err(c, errno_to_win(errno)); }

// ======== bảng handle ========

typedef struct { Obj *o; u32 flags:31, child_process:1; union { u32 next, access; }; } Slot; // next: ô trống kế tiếp, đếm từ 1
enum { SLOT_LIMIT = 1u << 22 };
_Static_assert(sizeof(Slot) <= 16, "guest slot footprint");
static Slot *slots; static u32 slot_cap, slot_free, slot_live;
// Chỉ xét co khi số đang dùng qua một mốc lũy thừa hai. Giữ nguyên chỉ số còn sống.
static void slot_trim(void) {
    if (!slot_live) {
        free(slots); slots = NULL; slot_cap = slot_free = 0;
        return;
    }
    if (slot_cap <= 256 || slot_live > slot_cap / 4 || (slot_live & (slot_live - 1))) return;
    u32 n = slot_cap;
    while (n > 256 && slot_live <= n / 4) {
        u32 i = n;
        while (i > n / 2 && !slots[i - 1].o) i--;
        if (i > n / 2) break;
        n /= 2;
    }
    if (n == slot_cap) return;
    Slot *s = realloc(slots, n * sizeof *s);
    if (!s) return;
    slots = s; slot_cap = n; slot_free = 0;
    for (u32 i = slot_cap; i; i--) if (!slots[i - 1].o) {
        slots[i - 1].next = slot_free; slot_free = i;
    }
}
MUTEX(slot_mu);
Obj *(*pseudo_thread_obj)(void);
static void process_obj_keep(Obj *o) { atomic_store(&o->refcount, 1 << 30); }
Obj process_obj = { 1 << 30, OBJ_PROCESS, process_obj_keep };

void obj_put(Obj *o) { if (o && atomic_fetch_sub(&o->refcount, 1) == 1) o->destroy(o); }

u64 handle_new_access(Obj *o, u32 access) {
    if (access & 0x12000000) access = ~0u; // GENERIC_ALL hoặc MAXIMUM_ALLOWED
    if (access & 0x40000000) access |= 2;
    if (access & 0x20000000) access |= 0x100000;
    LOCK(slot_mu);
    if (!slot_free) {
        if (slot_cap >= SLOT_LIMIT) { UNLOCK(slot_mu); return 0; }
        u32 n = slot_cap ? slot_cap * 2 : 256;
        Slot *s = realloc(slots, n * sizeof *s);
        if (!s) { UNLOCK(slot_mu); return 0; }
        for (u32 i = slot_cap; i < n; i++) s[i] = (Slot){ .next = i + 1 < n ? i + 2 : 0 };
        slot_free = slot_cap + 1; slots = s; slot_cap = n;
    }
    u32 i = slot_free - 1;
    slot_free = slots[i].next;
    slots[i] = (Slot){ .o = o, .access = access };
    slot_live++;
    if (trace_api && slot_live >= 4096 && !(slot_live & (slot_live - 1))) {
        u32 counts[32] = {0};
        for (u32 k=0; k<slot_cap; k++)
            if (slots[k].o) counts[(u32)slots[k].o->type & 31]++;
        u32 top=0;
        for (u32 k=1;k<32;k++) if(counts[k]>counts[top]) top=k;
        u32 live = slot_live;
        UNLOCK(slot_mu);
        log_api("guest handles pid=%d live=%u dominant=%u count=%u",getpid(),live,top,counts[top]);
        return (u64)(i + 1) * 4;
    }
    UNLOCK(slot_mu);
    return (u64)(i + 1) * 4;
}
u64 handle_new(Obj *o) { return handle_new_access(o, ~0u); }
static Slot *slot_at(u64 h) { u64 i = h >> 2; return i && i <= slot_cap && slots[i - 1].o ? &slots[i - 1] : NULL; } // đang giữ slot_mu
Obj *handle_get(u64 h, int type) {
    Obj *o = NULL;
    if (h == ~0ull || (u32)h == ~0u) o = &process_obj;
    else if (h == ~0ull - 1) o = pseudo_thread_obj ? pseudo_thread_obj() : NULL;
    if (o) { if (type == OBJ_ANY || o->type == type) return obj_ref(o); }
    else {
        LOCK(slot_mu);
        Slot *s = slot_at(h);
        if (s && (type == OBJ_ANY || s->o->type == type)) o = obj_ref(s->o);
        UNLOCK(slot_mu);
        if (o) return o;
    }
    if (self) set_err(&self->cpu, E_HANDLE);
    return NULL;
}
static void port_destroy(Obj *o);
static void port_abandon(Obj *o);
static void named_destroy(Obj *o);
static void mapping_unname(Obj *o);
bool handle_close(u64 h) {
    if (h == ~0ull || h == ~0ull - 1) return true;
    LOCK(slot_mu);
    Slot *s = slot_at(h); Obj *o = s ? s->o : NULL;
    bool abandon = false;
    if (o && !(s->flags & 2)) {
        *s = (Slot){ .next = slot_free }; slot_free = (u32)(h >> 2);
        slot_live--; slot_trim();
        // Waiters and attached files retain references but are not open handles.
        // Tên của vùng ánh xạ cũng mất theo handle cuối, dù còn khung nhìn.
        if (o->destroy == port_destroy || (o->type == OBJ_MAPPING && o->destroy == named_destroy)) {
            abandon = true;
            for (u32 i=0; i<slot_cap; ++i)
                if (slots[i].o == o) { abandon=false; break; }
        }
    }
    else o = NULL; // HANDLE_FLAG_PROTECT_FROM_CLOSE
    UNLOCK(slot_mu);
    if (!o) { if (self) set_err(&self->cpu, E_HANDLE); return false; }
    if (abandon) { if (o->type == OBJ_MAPPING) mapping_unname(o); else port_abandon(o); }
    obj_put(o);
    return true;
}

// Tên đối tượng: không giữ lượt nào, nên khi refcount đã về 0 thì coi như không còn.
typedef struct Named { struct Named *next; Obj *o; void (*destroy)(Obj *); char name[]; } Named;
static Named *named;
MUTEX(named_mu);
static const char *bare_name(const char *n) { return !cmpin(n, "Local\\", 6) ? n + 6 : n; } // Global\ là một không gian tên khác: Local\X không thấy Global\X
static void named_destroy(Obj *o) {
    void (*d)(Obj *) = NULL;
    LOCK(named_mu);
    for (Named **p = &named; *p; p = &(*p)->next)
        if ((*p)->o == o) { Named *n = *p; d = n->destroy; *p = n->next; free(n); break; }
    UNLOCK(named_mu);
    if (d) d(o);
}
static void named_forget(Obj *o) { // gỡ tên khi đối tượng còn sống
    LOCK(named_mu);
    for (Named **p = &named; *p; p = &(*p)->next)
        if ((*p)->o == o) { Named *n = *p; o->destroy = n->destroy; *p = n->next; free(n); break; }
    UNLOCK(named_mu);
}
static Obj *named_find(const char *name) {
    name = bare_name(name);
    for (Named *n = named; n; n = n->next)
        if (!strcmp(n->name, name)) { // tên đối tượng của nhân có phân biệt hoa thường
            int r = atomic_load(&n->o->refcount);
            while (r > 0) if (atomic_compare_exchange_weak(&n->o->refcount, &r, r + 1)) return n->o;
        }
    return NULL;
}
Obj *named_get(const char *name) { LOCK(named_mu); Obj *o = named_find(name); UNLOCK(named_mu); return o; }
bool named_set(const char *name, Obj *o) {
    LOCK(named_mu);
    Obj *old = named_find(name);
    if (!old) {
        name = bare_name(name);
        Named *n = malloc(sizeof *n + strlen(name) + 1);
        strcpy(n->name, name); n->o = o; n->destroy = o->destroy; n->next = named; named = n;
        o->destroy = named_destroy;
    }
    UNLOCK(named_mu);
    obj_put(old);
    return !old;
}

void handle_flag(u64 h, u32 set) { LOCK(slot_mu); Slot *s = slot_at(h); if (s) s->flags |= set; UNLOCK(slot_mu); }
int handle_inheritable(u64 *out, int max) { int n = 0; LOCK(slot_mu); for (u32 i = 0; i < slot_cap && n < max; i++) if (slots[i].o && slots[i].flags & 1) out[n++] = (u64)(i + 1) * 4; UNLOCK(slot_mu); return n; }
u32 mapping_rights(u64 h, Obj *o) {
    LOCK(slot_mu);
    Slot *s = slot_at(h);
    u32 rights = s && s->o == o ? s->access : 0;
    UNLOCK(slot_mu);
    return rights;
}
bool handle_put(u64 h, Obj *o, u32 flags, u32 access) { // đặt vào đúng số đã biết: handle thừa kế từ tiến trình mẹ
    u32 want = (u32)(h >> 2); bool ok = false;
    if (!want || h >> 32 || want > SLOT_LIMIT) return false;
    LOCK(slot_mu);
    if (want > slot_cap) {
        u32 n = slot_cap ? slot_cap : 256; while (n < want) n *= 2;
        Slot *s = realloc(slots, n * sizeof *s);
        if (!s) { UNLOCK(slot_mu); return false; }
        for (u32 i = slot_cap; i < n; i++) s[i] = (Slot){ .next = i + 1 < n ? i + 2 : slot_free };
        slot_free = slot_cap + 1; slots = s; slot_cap = n;
    }
    for (u32 *p = &slot_free; *p; p = &slots[*p - 1].next) if (*p == want) { *p = slots[want - 1].next; slots[want - 1] = (Slot){ .o = o, .flags = flags, .access = access }; ok = true; break; }
    if (ok) slot_live++;
    UNLOCK(slot_mu);
    return ok;
}
bool named_is(Obj *o, void (*destroy)(Obj *)) { bool r = false; LOCK(named_mu); for (Named *n = named; n; n = n->next) r |= n->o == o && n->destroy == destroy; UNLOCK(named_mu); return r; } // đối tượng có tên thì destroy đã bị thay

// Kiểm quyền cùng lúc lấy tham chiếu, tránh đổi đối tượng khi số handle được dùng lại.
Obj *sync_handle(Cpu *c, u64 h, int type, u32 need) {
    if (h == ~0ull - 1 || (u32)h == ~0u) return handle_get(h, type);
    LOCK(slot_mu);
    Slot *s = slot_at(h);
    bool valid = s && (type == OBJ_ANY || type == s->o->type);
    Obj *o = valid && (s->access & need) == need ? obj_ref(s->o) : NULL;
    UNLOCK(slot_mu);
    if (!o) set_err(c, valid ? E_ACCESS : E_HANDLE);
    return o;
}
int sync_group(Cpu *c, const u64 *h, Obj **out, int n) {
    // Không đọc bộ nhớ khách dưới slot_mu. Giữ từng tham chiếu đến nhánh release của wait_handles.
    u64 ids[64];
    if (n < 1 || n > 64) { set_err(c, E_PARAM); return 0; }
    memcpy(ids, h, (size_t)n * sizeof *ids);
    for (int i = 0; i < n; i++) if (ids[i] == ~0ull - 1 || (u32)ids[i] == ~0u) {
        int j = 0;
        while (j < n && (out[j] = sync_handle(c, ids[j], OBJ_ANY, 0x100000))) j++;
        return j;
    }
    int got = 0;
    u32 error = 0;
    LOCK(slot_mu);
    for (; got < n; got++) {
        Slot *s = slot_at(ids[got]);
        if (!s || !(s->access & 0x100000)) { error = s ? E_ACCESS : E_HANDLE; break; }
        out[got] = obj_ref(s->o);
    }
    UNLOCK(slot_mu);
    if (error) set_err(c, error);
    if (cs_samples) opt_count(OPT_NT_WAIT, 0);
    return got;
}
F(CloseHandle) { return handle_close(arg(c, 0)); }
extern void sync_duplicate(Obj *, u64);
void handle_mark_child(u64 h);
Obj *handle_child_target(u64 h);
void handle_mark_child(u64 h) {
    LOCK(slot_mu);
    Slot *s = slot_at(h);
    if (s) s->child_process = true;
    UNLOCK(slot_mu);
}
Obj *handle_child_target(u64 h) {
    LOCK(slot_mu);
    Slot *s = slot_at(h);
    Obj *o = s && s->child_process && (s->access & 0x40) ? obj_ref(s->o) : NULL;
    UNLOCK(slot_mu);
    return o;
}
bool handle_held(const Obj *a, const Obj *b);
bool handle_held(const Obj *a, const Obj *b) { // còn handle nào của chương trình trỏ tới một trong hai không
    bool r = false;
    LOCK(slot_mu); for (u32 i = 0; i < slot_cap && !r; i++) r = slots[i].o && (slots[i].o == a || slots[i].o == b); UNLOCK(slot_mu);
    return r;
}
// Đổi mọi handle đang trỏ tới old sang now. extra: số lượt giữ của người gọi. Thôi nếu còn ai khác giữ old (đang chờ nó)
bool handle_swap(Obj *old, Obj *now, int extra, void (*fill)(Obj *, Obj *));
bool handle_swap(Obj *old, Obj *now, int extra, void (*fill)(Obj *, Obj *)) {
    int n = 0;
    LOCK(slot_mu);
    for (u32 i = 0; i < slot_cap; i++) n += slots[i].o == old;
    bool ok = n && atomic_load(&old->refcount) == n + extra;
    if (ok) {
        fill(old, now);
        for (u32 i = 0; i < slot_cap; i++) if (slots[i].o == old) { sync_duplicate(now, (u64)(i + 1) * 4); slots[i].o = obj_ref(now); }
    }
    UNLOCK(slot_mu);
    while (ok && n--) obj_put(old);
    return ok;
}
extern bool event_share(Cpu *, u64) __attribute__((weak)); // nt_proc.c: event riêng thành event chung để tiến trình khác dùng được
Obj *guest_section_ref(u64 h, u32 *access, bool move);
Obj *guest_section_ref(u64 h, u32 *access, bool move) {
    Obj *o = NULL;
    LOCK(slot_mu);
    Slot *s = slot_at(h);
    if (s && (s->o->type == OBJ_MAPPING || s->o->type == OBJ_SHARED) && (!move || !(s->flags & 2))) {
        *access = s->access;
        o = s->o;
        if (move) {
            *s = (Slot){ .next = slot_free };
            slot_free = (u32)(h >> 2);
            slot_live--;
            slot_trim();
        } else obj_ref(o);
    }
    UNLOCK(slot_mu);
    return o;
}
static bool local_dup_process(u64 process) {
    if ((u32)process == ~0u) return true;
    return (mapping_rights(process, &process_obj) & 0x40u) != 0; // PROCESS_DUP_HANDLE
}
F(DuplicateHandle) {
    bool child_process = false;
    u64 *out = P(u64, 3); u32 opt = U32(6);
    u64 src = arg(c, 1);
    u32 access = U32(4);
    bool local_target = local_dup_process(arg(c, 2));
    // Never interpret a child's handle number in the local slot table.
    if (!local_dup_process(arg(c, 0))) {
        extern u64 proc_receive_section(u64, u64, bool, bool);
        extern u32 proc_close_remote(u64, u64);
        if (opt & 1 && (!out || !arg(c, 2))) { u32 e = proc_close_remote(arg(c, 0), src); return e ? fail(c, e) : 1; }
        if (!out || !local_target || !(opt & 2)) return fail(c, E_ACCESS);
        u64 h = proc_receive_section(arg(c, 0), src, U32(5) != 0, (opt & 1) != 0);
        if (!h) return fail(c, E_HANDLE);
        *out = h;
        return 1;
    }
    if (!local_target && arg(c, 2) && event_share) event_share(c, src);
    Obj *o;
    if (src == ~0ull - 1 || (u32)src == ~0u) {
        o = handle_get(src, OBJ_ANY);
        if (opt & 2) access = ~0u;
    } else {
        LOCK(slot_mu);
        Slot *s = slot_at(src);
        o = s ? obj_ref(s->o) : NULL;
        child_process = s && s->child_process && (s->access & 0x40);
        if (s && (opt & 2)) access = s->access;
        UNLOCK(slot_mu);
    }
    if (!o) return fail(c, E_HANDLE);
    if (o->type == OBJ_FILE && !(opt & 2)) { extern void file_limit(Obj *); // bản sao có thể ít quyền hơn
        access = (access & 0x1fffff) | (access & 0x80000000u ? 0x120089 : 0) | (access & 0x40000000u ? 0x120116 : 0) | (access & 0x20000000u ? 0x1200a0 : 0) | (access & 0x10000000u ? 0x1f01ff : 0); file_limit(o); }
    if (o->type == OBJ_MAPPING && !(opt & 2) && (access & ~mapping_rights(src, o))) {
        obj_put(o);
        return fail(c, E_ACCESS);
    }
    if (o->type == OBJ_THREAD && !(opt & 2)) { extern u32 thread_rights(u32); access = thread_rights(access); }
    if (!arg(c, 2)) { obj_put(o); return opt & 1 ? handle_close(arg(c, 1)) : fail(c, E_HANDLE); } // không có đích, chỉ xin đóng nguồn: Go làm vậy trước khi đọc ống của tiến trình con
    // Only a local source reaches this point. A section can be sent with
    // reduced rights (validated above), including from a real process handle.
    if (!local_target && out && (o->type==OBJ_MAPPING ||
        ((opt&2) && (o->type==OBJ_FILE || o->type==OBJ_SHARED || o->type==OBJ_EVENT)))) {
        extern u64 proc_send_ipc(u64,Obj *,bool,u32,bool);
        u64 remote=proc_send_ipc(arg(c,2),o,U32(5)!=0,access,(opt&1)!=0);
        if(remote) {
            obj_put(o);
            if(opt&1) handle_close(src);
            *out=remote;
            return 1;
        }
    }
    if (!local_target) {
        log_api("IPC rejected type=%u opt=%u rights=%x", (unsigned)o->type, opt, access);
        obj_put(o);
        return fail(c, E_ACCESS);
    }
    u64 h = handle_new_access(o, access);
    if (!h) { obj_put(o); return fail(c, E_MEMORY); }
    if (child_process) handle_mark_child(h);
    sync_duplicate(o, h);
    if (U32(5)) handle_flag(h, 1);
    if (opt & 1) handle_close(arg(c, 1));
    if (out) *out = h; else handle_close(h);
    return 1;
}
F(GetHandleInformation) {
    LOCK(slot_mu); Slot *s = slot_at(arg(c, 0)); u32 v = s ? s->flags : 0; UNLOCK(slot_mu);
    if (!s) return fail(c, E_HANDLE);
    *P(u32, 1) = v; return 1;
}
F(SetHandleInformation) {
    if (U32(1) & U32(2) & 1 && event_share) event_share(c, arg(c, 0)); // con sẽ thừa kế: cần đối tượng chung
    LOCK(slot_mu); Slot *s = slot_at(arg(c, 0)); if (s) s->flags = (s->flags & ~(U32(1) & 3u)) | (U32(2) & U32(1) & 3u); UNLOCK(slot_mu);
    return s ? 1 : fail(c, E_HANDLE);
}
F(CompareObjectHandles) {
    Obj *a = handle_get(arg(c, 0), OBJ_ANY), *b = handle_get(arg(c, 1), OBJ_ANY); bool r = a && a == b;
    obj_put(a); obj_put(b); return r;
}

// ======== bộ nhớ ảo ========

enum { MEM_COMMIT = 0x1000, MEM_RESERVE = 0x2000, MEM_DECOMMIT = 0x4000, MEM_RELEASE = 0x8000, MEM_FREE = 0x10000, MEM_PRIVATE = 0x20000, MEM_MAPPED = 0x40000, MEM_IMAGE = 0x1000000 };
enum { PAGE_NOACCESS = 1, PAGE_READONLY = 2, PAGE_READWRITE = 4, PAGE_WRITECOPY = 8, PAGE_EXEC = 0xF0, PAGE_GUARD = 0x100, PG_HOST = 0x8000 };
#define PG 4096ull
#define GRAN 65536ull

// pg[i]: quyền PAGE_* của từng trang 4 KB, 0 là mới giữ chỗ. PG_HOST: cấp qua vg_alloc, quyền thật tính từ PE nếu đó là module.
typedef struct { u64 base, size; u32 alloc, type; u16 *pg; u8 *locked; Obj *map; bool filed, uncertain, holder, swapped, watched, was_reset; u32 track; i64 off; } Region; // filed: có trang nối thẳng từ tệp (mem.tep)
// holder: chỗ giữ sẵn (placeholder). swapped: vùng đã thế vào một chỗ giữ sẵn, trả lại được. watched: MEM_WRITE_WATCH. track: 1 + ô theo dõi ghi. off: byte đầu của khung nhìn trong tệp
static Region **regions; static int region_n, region_cap; static u64 region_bytes; // xếp theo base
MUTEX(vm_mu);
static u64 vm_generation = 1;
void vm_jit_forget(void) { vm_generation++; }
bool vm_jit_try_pin(void) { return !pthread_mutex_trylock(&vm_mu); }
void vm_jit_pin(bool enter) {
    if (enter) LOCK(vm_mu);
    else UNLOCK(vm_mu);
}
static u64 host_page(void) { static _Atomic u64 p; if (!p) p = (u64)sysconf(_SC_PAGESIZE); return p; }

static int region_pos(u64 at) { // chỉ số vùng cuối cùng có base <= at, -1 nếu không có
    int a = 0, b = region_n;
    while (a < b) { int m = (a + b) / 2; if (regions[m]->base <= at) a = m + 1; else b = m; }
    return a - 1;
}
static Region *region_at(u64 at) { int i = region_pos(at); return i >= 0 && at - regions[i]->base < regions[i]->size ? regions[i] : NULL; }
static Region *region_add(u64 base, u64 size, u32 alloc, u32 type, u16 fill) {
    vm_generation++;
    Region *r = calloc(1, sizeof *r); u64 n = size / PG;
    if (!r || !(r->pg = calloc(n, 2))) { free(r); return NULL; }
    r->base = base; r->size = size; r->alloc = alloc; r->type = type;
    if (fill) for (u64 i = 0; i < n; i++) r->pg[i] = fill;
    if (region_n == region_cap) {
        int cap = region_cap ? region_cap * 2 : 256;
        Region **next = realloc(regions, (size_t)cap * sizeof *next);
        if (!next) { free(r->pg); free(r); return NULL; }
        regions = next; region_cap = cap;
    }
    int i = region_pos(base) + 1;
    memmove(regions + i + 1, regions + i, (size_t)(region_n++ - i) * sizeof *regions);
    regions[i] = r; region_bytes += size;
    return r;
}

enum { WATCH_BUCKETS = 4096, WATCH_LIMIT = 4 };
typedef struct SmcWatch {
    struct SmcWatch *next;
    u64 base;
    _Atomic u64 version;
    _Atomic int busy;
    unsigned hits;
    bool armed, opened;
} SmcWatch;
static _Atomic(SmcWatch *) smc_watches[WATCH_BUCKETS];
static _Atomic u64 watch_size, watch_faults, watch_hot;

static unsigned watch_bucket(u64 a) { return (unsigned)((a >> 12 ^ a >> 24) & (WATCH_BUCKETS - 1)); }
static SmcWatch *watch_find(u64 base) {
    for (SmcWatch *p = atomic_load(&smc_watches[watch_bucket(base)]); p; p = p->next)
        if (p->base == base) return p;
    return NULL;
}
// Chỉ bao quanh mprotect và sổ riêng. Không đọc/ghi bộ nhớ khách khi giữ busy.
static void watch_enter(SmcWatch *p) { while (atomic_exchange(&p->busy, 1)) { } }
bool vm_smc_fault(u64 at) {
    u64 size = atomic_load(&watch_size);
    if (!size) return false;
    SmcWatch *p = watch_find(at & ~(size - 1));
    if (!p) return false;
    watch_enter(p);
    if (p->armed) {
        atomic_fetch_add(&p->version, 1);
        if (!mprotect((void *)p->base, size, PROT_READ | PROT_WRITE)) {
            p->armed = false;
            p->opened = true;
            atomic_fetch_add(&watch_faults, 1);
            if (++p->hits == WATCH_LIMIT) atomic_fetch_add(&watch_hot, 1);
        }
    }
    // Tín hiệu có thể tới muộn. Chỉ cho thử lại một lần với cùng phiên bản.
    static __thread SmcWatch *last;
    static __thread u64 seen;
    u64 version = atomic_load(&p->version);
    bool retry = p->opened && (last != p || seen != version);
    last = p;
    seen = version;
    atomic_store(&p->busy, 0);
    return retry;
}
static bool watch_invalidate(u64 at, u64 end, bool reset) {
    u64 size = atomic_load(&watch_size);
    if (!size) return false;
    bool touched = false;
    at &= ~(size - 1);
    bool large = end > at && (end - at) / size >= WATCH_BUCKETS;
    for (u64 i = 0; large ? i < WATCH_BUCKETS : at + i * size < end; i++) {
        u64 a = at + i * size;
        for (SmcWatch *p = large ? atomic_load(&smc_watches[i]) : watch_find(a); p; p = large ? p->next : NULL) {
            if (p->base < at || p->base >= end) continue;
            watch_enter(p);
            atomic_fetch_add(&p->version, 1);
            touched = true;
            if (reset) {
                p->armed = p->opened = false;
                p->hits = 0;
            }
            atomic_store(&p->busy, 0);
        }
    }
    return touched;
}
void vm_smc_reset(u64 at, u64 end) { watch_invalidate(at, end, true); }
_Atomic u64 *vm_smc_watch(u64 at, u64 *version, bool *compare) {
    u64 size = host_page(), base = at & ~(size - 1);
    SmcWatch *p = watch_find(base);
    if (!p) {
        unsigned h = watch_bucket(base);
        p = calloc(1, sizeof *p);
        if (!p) return NULL;
        p->base = base;
        p->next = atomic_load(&smc_watches[h]);
        atomic_store(&watch_size, size);
        atomic_store(&smc_watches[h], p);
    }
    Region *r = region_at(at);
    watch_enter(p);
    if (!p->armed && p->hits < WATCH_LIMIT) {
        p->armed = !mprotect((void *)base, size, PROT_READ);
        p->opened = false;
    }
    *version = atomic_load(&p->version);
    // Ánh xạ khác của cùng tệp cũng có thể ghi mà không vấp ở địa chỉ này.
    *compare = !p->armed || (r && r->type == MEM_MAPPED);
    atomic_store(&p->busy, 0);
    return &p->version;
}
void vm_smc_report(u64 mismatches) {
    fprintf(stderr, "cpu.tusua faults=%llu hot_pages=%llu byte_drops=%llu\n",
            (unsigned long long)watch_faults, (unsigned long long)watch_hot, (unsigned long long)mismatches);
}

static void track_drop(Region *r);
static void region_del(Region *r) {
    track_drop(r); region_bytes -= r->size;
    vm_smc_reset(r->base, r->base + r->size);
    vm_generation++;
    int i = region_pos(r->base);
    memmove(regions + i, regions + i + 1, (size_t)(--region_n - i) * sizeof *regions);
    free(r->locked); free(r->pg); free(r);
}

// Mã x86 không chạy thẳng trên máy nên không bao giờ cần PROT_EXEC
static int prot_host(u32 p) {
    if (p & PAGE_GUARD) return PROT_NONE;
    if (p & PG_HOST) return PROT_READ | PROT_WRITE;
    if (p & (PAGE_READWRITE | PAGE_WRITECOPY | 0x40 | 0x80)) return PROT_READ | PROT_WRITE;
    return p & (PAGE_READONLY | 0x10 | 0x20) ? PROT_READ : PROT_NONE;
}
static bool prot_valid(u32 p) { // NOACCESS đứng một mình; GUARD, NOCACHE, WRITECOMBINE loại trừ nhau trừ cặp GUARD với một trong hai
    u32 b = p & 0xFF, mod = p & 0x700;
    return b && !(b & (b - 1)) && !(p & ~0x7FFu) && !(mod && b == PAGE_NOACCESS) && (mod & (mod - 1)) == 0;
}
static u32 prot_plain(u32 p) { return p & 0x40000000 && p & PAGE_EXEC ? p & ~0x40000000u : p; } // PAGE_TARGETS_INVALID: chỉ nói với CFG, không hiện lại
// ---- theo dõi ghi: MEM_WRITE_WATCH và trang sao chép khi ghi ----
// Trang cần canh bị khóa ghi; lần ghi đầu vấp SIGSEGV thì đánh dấu, mở ra rồi chạy lại. Trong bộ bắt tín hiệu không được lấy vm_mu nên bảng này tự lo:
// ô không bao giờ dời chỗ, chỉ sửa khi giữ busy, và không ai đụng bộ nhớ của chương trình lúc giữ busy.
enum { TRACKS = 4096, TR_DIRTY = 1, TR_ARMED = 2 };
static struct Track { _Atomic u64 base, size; u8 *st; _Atomic int busy; } tracks[TRACKS];
static _Atomic u32 track_n, track_turn;
static void track_enter(struct Track *t) { while (atomic_exchange_explicit(&t->busy, 1, memory_order_acquire)) { } }
static void track_leave(struct Track *t) { atomic_store_explicit(&t->busy, 0, memory_order_release); }
static bool track_add(Region *r) { // đang giữ vm_mu
    if (r->track) return true;
    u8 *st = calloc(r->size / PG, 1); if (!st) return false;
    u32 n = atomic_load(&track_n), i = 0; while (i < n && atomic_load(&tracks[i].size)) i++;
    if (i == TRACKS) { free(st); return false; }
    track_enter(&tracks[i]); tracks[i].st = st; atomic_store(&tracks[i].base, r->base); atomic_store(&tracks[i].size, r->size); track_leave(&tracks[i]);
    if (i == n) atomic_store(&track_n, n + 1);
    r->track = i + 1; return true;
}
static void track_drop(Region *r) {
    if (!r->track) return;
    struct Track *t = &tracks[r->track - 1];
    track_enter(t); u8 *st = t->st; atomic_store(&t->size, 0); t->st = NULL; track_leave(t);
    free(st); r->track = 0;
}
static bool track_open(u64 at, bool retry) { // mở trang chứa at. retry: có người vừa mở trước ta thì cũng cho chạy lại một lần
    static __thread u64 last; static __thread u32 seen;
    for (u32 i = 0, n = atomic_load(&track_n); i < n; i++) {
        struct Track *t = &tracks[i]; if (at - atomic_load(&t->base) >= atomic_load(&t->size)) continue;
        track_enter(t);
        u64 base = atomic_load(&t->base), size = atomic_load(&t->size), hp = host_page(), lo = at & ~(hp - 1); bool hit = false;
        if (at - base >= size) { track_leave(t); continue; }
        for (u64 p = lo; p < lo + hp; p += PG) if (p - base < size && t->st[(p - base) / PG] & TR_ARMED) { t->st[(p - base) / PG] = TR_DIRTY; hit = true; }
        if (hit) { hit = !mprotect((void *)lo, hp, PROT_READ | PROT_WRITE); atomic_fetch_add(&track_turn, 1); }
        else if (retry && t->st[(at - base) / PG] & TR_DIRTY) hit = last != at >> 12 || seen != atomic_load(&track_turn);
        if (retry) { last = at >> 12; seen = atomic_load(&track_turn); }
        track_leave(t);
        return hit;
    }
    return false;
}
bool vm_track_fault(u64 at) { return atomic_load_explicit(&track_n, memory_order_relaxed) && track_open(at, true); }
void vm_track_touch(const void *p, u64 n) { // sắp đưa vùng đệm cho nhân ghi: nhân không vấp SIGSEGV mà trả EFAULT, nên mở trước
    if (!atomic_load_explicit(&track_n, memory_order_relaxed) || !n) return;
    for (u64 a = (u64)p & ~(host_page() - 1), e = (u64)p + n; a < e; a += host_page()) track_open(a > (u64)p ? a : (u64)p, false);
}
static bool tracked(const Region *r, u32 prot) { return r->watched || (prot & (PAGE_WRITECOPY | 0x80)); }
static int track_prot(Region *r, struct Track *t, u64 i, u64 k, int p) { // một trang của máy: còn trang con chưa ghi thì khóa ghi, trừ khi có trang con phải mở
    bool open = false; u64 total = r->size / PG;
    for (u64 j = i; j < i + k && j < total; j++) { u32 q = r->pg[j]; open |= prot_host(q) & PROT_WRITE && (!tracked(r, q) || t->st[j] & TR_DIRTY); }
    for (u64 j = i; j < i + k && j < total; j++) { u32 q = r->pg[j]; if (prot_host(q) & PROT_WRITE && tracked(r, q)) t->st[j] = open ? TR_DIRTY : TR_ARMED; else t->st[j] &= (u8)~TR_ARMED; }
    return open ? p : p & ~PROT_WRITE;
}
// Đặt quyền thật cho các trang [first, first + n). Trang của máy có thể lớn hơn 4 KB: lấy hợp quyền của các trang con.
static bool region_apply(Region *r, u64 first, u64 n) {
    vm_generation++;
    u64 hp = host_page(), k = hp / PG, a = first / k * k, end = (first + n + k - 1) / k * k, total = r->size / PG, run = a; int cur = -1; bool ok = true;
    vm_smc_reset(r->base + a * PG, r->base + end * PG);
    struct Track *t = r->track ? &tracks[r->track - 1] : NULL; if (t) track_enter(t);
    for (u64 i = a; i <= end; i += k) {
        int p = -1;
        if (i < end) { p = 0; for (u64 j = i; j < i + k && j < total; j++) p |= prot_host(r->pg[j]); if (t && p & PROT_WRITE) p = track_prot(r, t, i, k, p); }
        if (p != cur) { if (cur >= 0 && mprotect((void *)(r->base + run * PG), (i - run) * PG, cur)) ok = false; run = i; cur = p; }
    }
    if (t) track_leave(t);
    if (!ok) r->uncertain = true;
    return ok;
}

// Giữ con trỏ dưới 47 bit như Windows: nhiều chương trình nhét dữ liệu vào các bit cao.
// Đặt đúng chỗ at mà không đè lên vùng đang có. Trang 16 KB dưới qemu từ chối vùng chung không tròn trang khi ép địa chỉ, nên thử lại bằng lời gợi ý.
static void *map_exact(u64 at, u64 size, int prot, int flags, int fd, i64 off) {
    size = (size + host_page() - 1) & ~(host_page() - 1);
    void *p = mmap((void *)at, size, prot, flags | MAP_FIXED_NOREPLACE, fd, off);
    if (p == MAP_FAILED && errno == EINVAL && host_page() > PG && !(flags & MAP_ANONYMOUS)) p = mmap((void *)at, size, prot, flags, fd, off);
    if (p == (void *)at) return p;
    if (p != MAP_FAILED) { munmap(p, size); errno = EEXIST; }
    return NULL;
}
static u64 next_at = 0x200000000ull; // đang giữ vm_mu
static void *map_low(u64 size, int prot, int flags, int fd, i64 off) {
    if (WOW_ON) { void *p = mmap(NULL, size, prot, flags, fd, off); return p == MAP_FAILED ? NULL : p; } // tiến trình 32 bit: vg.h đặt mọi vùng dưới 2 GB
    u64 step = (size + GRAN - 1) & ~(GRAN - 1);
    for (int i = 0; i < 256; i++) {
        if (next_at + step > 0x7000000000ull) { if (step > 0x6000000000ull) break; next_at = 0x200000000ull; } // Android thường chỉ có 39 bit
        u64 at = next_at; next_at += step;
        void *p = map_exact(at, size, prot, flags, fd, off);
        if (p) return p;
        if (errno != EEXIST && errno != EINVAL) return NULL;
        if (i > 8) next_at += (u64)i * 0x1000000;
    }
    u64 big = size + GRAN;
    u8 *p = mmap(NULL, big, prot, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (p == MAP_FAILED) return NULL;
    u8 *q = (u8 *)(((u64)p + GRAN - 1) & ~(GRAN - 1)), *e = q + ((size + host_page() - 1) & ~(host_page() - 1));
    if (q > p) munmap(p, (size_t)(q - p));
    if (p + big > e) munmap(e, (size_t)(p + big - e));
    if (!(flags & MAP_ANONYMOUS) && mmap(q, size, prot, flags | MAP_FIXED, fd, off) == MAP_FAILED) { munmap(q, size); return NULL; }
    return q;
}
static void *map_at(u64 at, u64 size, int prot, int flags, int fd, i64 off) {
    return at ? map_exact(at, size, prot, flags, fd, off) : map_low(size, prot, flags, fd, off);
}
static u64 round_up(u64 v, u64 a) { return (v + a - 1) & ~(a - 1); }

void *vg_alloc(u64 at, u64 size, int host_prot) {
    size = round_up(size ? size : 1, PG);
    LOCK(vm_mu);
    void *p = at && region_at(at) ? NULL : map_at(at, size, host_prot, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (p) {
        Region *r = region_add((u64)p, size, PAGE_READWRITE, MEM_PRIVATE, PG_HOST | PAGE_READWRITE);
        if (!r) { munmap(p, size); p = NULL; }
        else if (!(host_prot & PROT_READ)) r->uncertain = true;
    }
    UNLOCK(vm_mu);
    return p;
}
// Vẫn gỡ mã trước munmap. Nếu JIT vừa dò qua pipe trong lúc Region đã mất,
// chờ nó đọc xong rồi mới thu địa chỉ.
static void vm_unmap(void *p, u64 size) {
    bool pin = opt_on(OPT_CPU_SMC) || opt_on(OPT_CPU_PAGEVM) || opt_on(OPT_CPU_PAGEHASH);
    if (WOW_ON) { // wow_mmap cấp tròn 64 KB: trả cả phần đuôi, không thì mỗi lần VirtualFree làm mất một mẩu địa chỉ
        u64 e = (u64)p + size, end = round_up(e, GRAN); LOCK(vm_mu); int i = region_pos(end - 1); if (e < end && (i < 0 || regions[i]->base + regions[i]->size <= e)) size += end - e; UNLOCK(vm_mu);
    }
    if (pin) LOCK(vm_mu);
    munmap(p, round_up(size, host_page()));
    if (pin) UNLOCK(vm_mu);
}
void vg_unalloc(void *p, u64 size) {
    Obj *map = NULL;
    LOCK(vm_mu);
    Region *r = region_at((u64)p);
    if (r && r->base == (u64)p) { size = r->size; map = r->map; region_del(r); }
    UNLOCK(vm_mu);
    vm_unmap(p, size);
    obj_put(map);
}

static u32 page_prot(Region *r, u64 at) {
    u32 p = r->pg[(at - r->base) / PG];
    if (!(p & PG_HOST)) return p;
    Module *m = module_at(at);
    return m ? module_prot(m, at, NULL) : PAGE_READWRITE;
}

// Giữ vm_mu từ lúc tra tới khi đọc xong. Không giữ con trỏ Region qua lần mở khóa.
bool vm_smc_code(u64 at) {
    Region *r = region_at(at);
    // Mã trong tệp EXE/DLL không tính: nhiều game để cả .text ghi được, coi là động thì mất hết tối ưu.
    if (!r) return false;
    u32 prot = page_prot(r, at);
    return prot != UINT32_MAX && !(prot & PAGE_GUARD) && (prot & 0xc0);
}
// Trang mà chính chương trình đặt quyền và không cho chạy (DEP). Bộ nhớ của engine, heap và section của module không tính, để không bắt nhầm.
// Tiến trình 32 bit chỉ có DEP khi EXE khai NX_COMPAT, như chính sách mặc định của Windows.
bool vm_noexec(u64 at);
bool vm_noexec(u64 at) {
    static int on = -1;
    if (on < 0) {
        if (!main_module) return false;
        const u8 *h = (const u8 *)main_module->base; u32 pe; u16 flags; memcpy(&pe, h + 0x3c, 4); memcpy(&flags, h + pe + 24 + 70, 2);
        const char *off = getenv("VIGIL_NX"); on = !(off && *off == '0') && (!WOW_ON || flags & 0x100);
    }
    if (!on) return false;
    LOCK(vm_mu);
    Region *r = region_at(at);
    u32 p = r && !r->uncertain ? r->pg[(at - r->base) / PG] : 0;
    UNLOCK(vm_mu);
    return p && !(p & (PG_HOST | PAGE_EXEC | PAGE_GUARD | PAGE_NOACCESS));
}
int vm_jit_page(u64 at) {
    static struct { u64 page, gen; int access; } memo[256];
    u64 page = at >> 12;
    u32 i = (u32)page & 255;
    if (memo[i].gen == vm_generation && memo[i].page == page) return memo[i].access;
    Region *r = region_at(at);
    u32 prot = r ? page_prot(r, at) : pe_jit_prot(at);
    if (prot == UINT32_MAX) return -1;
    int access = (!r || !r->uncertain) && (prot_host(prot) & PROT_READ);
    memo[i].page = page;
    memo[i].gen = vm_generation;
    memo[i].access = access;
    return access;
}

bool vm_guard_hit_for(u64 at, bool wr);
// SIGSEGV ở trang canh: gỡ PAGE_GUARD rồi báo true để SEH ném STATUS_GUARD_PAGE_VIOLATION
bool vm_guard_hit(u64 at) { return vm_guard_hit_for(at, false); }
bool vm_guard_hit_for(u64 at, bool wr) { // trang canh chỉ đọc mà bị ghi: Windows báo lỗi truy cập trước, canh còn nguyên
    bool hit = false;
    LOCK(vm_mu);
    Region *r = region_at(at);
    if (r && (r->pg[(at - r->base) / PG] & PAGE_GUARD) && (!wr || prot_host(r->pg[(at - r->base) / PG] & 0xff) & PROT_WRITE)) { u64 i = (at - r->base) / PG; r->pg[i] &= (u16)~PAGE_GUARD; region_apply(r, i, 1); hit = true; }
    UNLOCK(vm_mu);
    return hit;
}

// Ghi lại đúng giá trị đang có, an toàn khi luồng khác cùng ghi: buộc máy tách bản riêng, hay hủy MADV_FREE. Không dùng fetch_or(0): gcc đổi nó thành một lệnh đọc.
static void page_own(u64 p) { _Atomic u64 *a = (_Atomic u64 *)p; u64 v = atomic_load_explicit(a, memory_order_relaxed); while (!atomic_compare_exchange_weak(a, &v, v)) { } }
// ---- vùng chương trình cho phép bỏ nội dung ----
// OfferVirtualMemory: ghi sổ, còn dư RAM thì để yên, tới lúc máy thiếu mới bỏ thật (không tốn swap). Reclaim nói đúng là còn hay mất.
typedef struct { u64 at, end; bool lost; } Offer;
static Offer *offers; static u32 offer_n, offer_cap; // giữ vm_mu
static void offer_forget(u64 a, u64 e) { // vùng bị trả hoặc cấp lại: hết hiệu lực
    for (u32 i = 0; i < offer_n;) {
        Offer *o = &offers[i];
        if (o->end <= a || o->at >= e) { i++; continue; }
        if (o->at < a && o->end > e && offer_n < offer_cap) { offers[offer_n++] = (Offer){ e, o->end, o->lost }; o->end = a; i++; }
        else if (o->at < a) { o->end = a; i++; } else if (o->end > e) { o->at = e; i++; } else *o = offers[--offer_n];
    }
}
// ---- trang nối thẳng từ tệp (mem.tep) ----
// ReadFile lớn vào vùng VirtualAlloc: thay vì chép, đặt ánh xạ riêng của tệp ngay tại vùng đệm. Nội dung y hệt, ghi vào thì tự tách bản; trang chưa ghi thì máy bỏ được mà không tốn swap.
// Windows đã chép rồi nên tệp có đổi về sau thì vùng đệm vẫn đứng yên. Ở đây máy bảo đảm điều đó: ta giữ F_RDLCK lease, chỉ xin được khi không ai (kể cả tiến trình khác)
// đang mở tệp để ghi; ai mở để ghi hay cắt tệp thì nhân máy bắt họ đứng chờ cho tới khi luồng canh tách xong bản riêng rồi mới buông lease. Không xin được lease thì chép như thường.
typedef struct { u64 at, end; int fd; } Span;
static Span *spans; static u32 span_n, span_cap; // giữ vm_mu
static struct { int fd; dev_t dev; ino_t ino; } leases[256]; static u32 lease_n; // giữ vm_mu
static _Atomic int lease_tid; enum { SPANS = 4096 };
static int lease_signal(void) { return SIGRTMIN + 9; }
static void lease_sweep(void) { // lease nào không còn trang nào dùng thì buông
    for (u32 i = 0; i < lease_n;) { bool used = false; for (u32 k = 0; k < span_n && !used; k++) used = spans[k].fd == leases[i].fd; if (used) { i++; continue; } fcntl(leases[i].fd, F_SETLEASE, F_UNLCK); close(leases[i].fd); leases[i] = leases[--lease_n]; }
}
static void disk_forget(u64 a, u64 e); // nt_core_odia.h
static void span_forget(u64 a, u64 e) {
    bool hit = false; disk_forget(a, e);
    for (u32 i = 0; i < span_n;) {
        Span *o = &spans[i]; if (o->end <= a || o->at >= e) { i++; continue; }
        hit = true;
        if (o->at < a && o->end > e && span_n < span_cap) { spans[span_n++] = (Span){ e, o->end, o->fd }; o->end = a; i++; }
        else if (o->at < a) { o->end = a; i++; } else if (o->end > e) { o->at = e; i++; } else *o = spans[--span_n];
    }
    if (hit) lease_sweep();
}
// Có người sắp ghi hoặc cắt tệp: thay ánh xạ bằng trang thường mang đúng nội dung. Chỉ tách bản (COW) thì chưa đủ: cắt tệp làm Linux bỏ cả những trang đã tách.
// Trong lúc chép, cả đoạn bị khóa ghi: luồng nào ghi vào thì vm_split_wait() giữ nó trong bộ bắt tín hiệu tới khi xong rồi cho làm lại. Đọc thì không vướng gì.
static _Atomic u64 split_lo, split_hi; static _Atomic u32 split_turn;
bool vm_split_wait(u64 at) { // nt_shared.c gọi trong SIGSEGV: chỉ được đụng biến nguyên tử
    static __thread u32 seen; u32 turn = atomic_load(&split_turn);
    if (turn != seen) { seen = turn; return true; } // vấp đúng lúc đang chép nhưng tới đây thì đã chép xong: cho làm lại một lần, lỗi thật thì sẽ vấp lại
    if (at >= atomic_load(&split_hi) || at < atomic_load(&split_lo)) return false;
    while (at < atomic_load(&split_hi) && at >= atomic_load(&split_lo)) sched_yield();
    return true;
}
static void lease_split(int fd) {
    enum { PIECE = 2 << 20 };
    LOCK(vm_mu);
    for (u32 i = 0; i < span_n; i++) {
        Region *r; u64 a = spans[i].at, e = spans[i].end; if (spans[i].fd != fd || !(r = region_at(a))) continue;
        atomic_store(&split_lo, a); atomic_store(&split_hi, e); atomic_fetch_add(&split_turn, 1);
        mprotect((void *)a, e - a, PROT_READ);
        for (u64 p = a, n; p < e; p += n) {
            n = e - p < PIECE ? e - p : PIECE; void *t = mmap(NULL, n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
            if (t == MAP_FAILED) die("hết bộ nhớ khi tách tệp đang ánh xạ");
            memcpy(t, (void *)p, n);
            if (mremap(t, n, n, MREMAP_MAYMOVE | MREMAP_FIXED, (void *)p) == MAP_FAILED) die("không đặt được bản riêng của tệp đang ánh xạ");
        }
        region_apply(r, (a - r->base) / PG, (e - a) / PG); spans[i].fd = -1;
        atomic_store(&split_hi, 0); atomic_store(&split_lo, 0);
    }
    for (u32 i = 0; i < span_n;) if (spans[i].fd < 0) spans[i] = spans[--span_n]; else i++;
    lease_sweep();
    UNLOCK(vm_mu);
}
static void *lease_main(void *unused) {
    (void)unused; sigset_t s; siginfo_t i; prctl(PR_SET_NAME, "vg-tep"); sigemptyset(&s); sigaddset(&s, lease_signal());
    atomic_store(&lease_tid, (int)syscall(SYS_gettid));
    for (;;) if (sigwaitinfo(&s, &i) > 0) lease_split(i.si_fd);
    return NULL;
}
static void lease_start(void) { // luồng canh có tín hiệu riêng, chặn sẵn trước khi sinh ra
    sigset_t s, old; pthread_t p; pthread_attr_t a; sigemptyset(&s); sigaddset(&s, lease_signal()); pthread_sigmask(SIG_BLOCK, &s, &old);
    pthread_attr_init(&a); pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED); pthread_attr_setstacksize(&a, 256 << 10); const bool made = !pthread_create(&p, &a, lease_main, NULL); pthread_attr_destroy(&a); pthread_sigmask(SIG_SETMASK, &old, NULL);
    for (int k = 0; made && k < 200 && !atomic_load(&lease_tid); k++) usleep(500);
}
static bool lease_ready(void) { static pthread_once_t once = PTHREAD_ONCE_INIT; pthread_once(&once, lease_start); return atomic_load(&lease_tid) != 0; }
static int lease_take(int file) { // đang giữ vm_mu. Trả fd đang giữ lease trên tệp này, -1 nếu máy không cho
    struct stat st; struct f_owner_ex who = { F_OWNER_TID, atomic_load(&lease_tid) };
    if (fstat(file, &st) || !S_ISREG(st.st_mode)) return -1;
    for (u32 i = 0; i < lease_n; i++) if (leases[i].dev == st.st_dev && leases[i].ino == st.st_ino) return fcntl(leases[i].fd, F_GETLEASE) == F_RDLCK ? leases[i].fd : -1;
    char path[64]; snprintf(path, sizeof path, "/proc/self/fd/%d", file); if (lease_n == 256) return -1;
    int fd = open(path, O_RDONLY | O_CLOEXEC | O_NONBLOCK); if (fd < 0) return -1;
    if (fcntl(fd, F_SETOWN_EX, &who) || fcntl(fd, F_SETSIG, lease_signal()) || fcntl(fd, F_SETLEASE, F_RDLCK)) { close(fd); return -1; }
    leases[lease_n].fd = fd; leases[lease_n].dev = st.st_dev; leases[lease_n++].ino = st.st_ino; return fd;
}
// Đặt được phần nào của [p, p + n) thì trả vị trí và cỡ phần ấy; phần đầu và đuôi lẻ trang người gọi tự đọc
static u64 span_read(int file, u64 p, u64 n, u64 off, u64 *skip) {
    u64 hp = host_page(), a = round_up(p, hp), e = (p + n) & ~(hp - 1), fo = off + (a - p); struct stat st;
    if (a >= e || fo & (hp - 1) || fstat(file, &st) || (u64)st.st_size <= fo) return 0;
    if (e - a > (u64)st.st_size - fo) e = a + (((u64)st.st_size - fo) & ~(hp - 1)); // trang cuối tệp bị lẻ: để phần chép lo
    if (e <= a || e - a < 256 << 10 || !lease_ready()) return 0;
    LOCK(vm_mu);
    Region *r = region_at(a); bool ok = r && r->type == MEM_PRIVATE && e <= r->base + r->size && span_n < SPANS; int fd;
    for (u64 i = ok ? (a - r->base) / PG : 0, z = ok ? (e - r->base) / PG : 0; i < z && ok; i++) ok = r->pg[i] == PAGE_READWRITE;
    if (ok && span_n + 2 > span_cap) { Span *t = realloc(spans, (span_cap + 256) * sizeof *t); if (t) { spans = t; span_cap += 256; } else ok = false; }
    if (ok) { span_forget(a, e); offer_forget(a, e); }
    ok = ok && (fd = lease_take(file)) >= 0;
    if (ok && mmap((void *)a, e - a, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_FIXED, fd, (off_t)fo) == MAP_FAILED) ok = false;
    if (ok) { r->filed = true; spans[span_n++] = (Span){ a, e, fd }; } else lease_sweep();
    UNLOCK(vm_mu);
    if (!ok) return 0;
    if (madvise((void *)a, e - a, 22)) madvise((void *)a, e - a, MADV_WILLNEED); // MADV_POPULATE_READ: đọc xong ngay như ReadFile, không tách bản
    opt_count(OPT_MEM_FILE, e - a); *skip = a - p;
    return e - a;
}

static void disk_reset(u64 a, u64 e);
static void drop_pages(Region *r, u64 a, u64 e) { // bỏ nội dung, trang vẫn cam kết, đọc lại ra 0
    u64 hp = host_page(); a = round_up(a, hp); e &= ~(hp - 1); if (a >= e) return;
    disk_reset(a, e);
    if (r->filed && mmap((void *)a, e - a, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_FIXED, -1, 0) != MAP_FAILED) { region_apply(r, (a - r->base) / PG, (e - a) / PG); span_forget(a, e); }
    else { watch_invalidate(a, e, false); madvise((void *)a, e - a, MADV_DONTNEED); }
}
#include "nt_core_odia.h"
static u64 offer_trim(int level UNUSED, void *who UNUSED) { // hàm dọn rẻ nhất: chương trình đã nói không cần. Từng MB một, thả vm_mu ở giữa cho VirtualAlloc của game chen vào
    enum { BIT = 1 << 20 }; u64 got = 0;
    for (bool more = true; more;) {
        more = false; ram_yield();
        LOCK(vm_mu);
        for (u32 i = 0; i < offer_n; i++) {
            Offer *o = &offers[i]; Region *r; if (o->lost) continue;
            if (!(r = region_at(o->at))) { o->lost = true; continue; }
            if (o->end - o->at > BIT && offer_n < offer_cap) { offers[offer_n++] = (Offer){ o->at + BIT, o->end, false }; o->end = o->at + BIT; } // hết chỗ thì bỏ cả mẩu một lần
            got += ram_used(o->at, o->end - o->at); drop_pages(r, o->at, o->end); o->lost = true;
            for (u32 j = 0; j < offer_n; j++) if (j != i && offers[j].lost && offers[j].end == o->at) { offers[j].end = o->end; *o = offers[--offer_n]; break; } // nối các mẩu đã bỏ lại
            more = true; break;
        }
        UNLOCK(vm_mu);
    }
    return got;
}
static u32 vm_discardable(u64 a, u64 n, Region **out) { // đang giữ vm_mu. Ba hàm Offer, Reclaim, Discard đòi địa chỉ và cỡ tròn trang, vùng đã cam kết và ghi được
    if (!n || (a | n) & (PG - 1)) return E_PARAM;
    Region *r = region_at(a); if (!r || a + n > r->base + r->size || a + n < a) return E_PARAM;
    for (u64 i = (a - r->base) / PG, e = i + n / PG; i < e; i++) if (!(prot_host(r->pg[i]) & PROT_WRITE) || !r->pg[i]) return E_PARAM;
    *out = r; return 0;
}
static u32 vm_offer(u64 a, u64 n, u32 prio) {
    static bool known; Region *r; u32 err;
    if (prio < 1 || prio > 4) return E_PARAM;
    LOCK(vm_mu);
    if (!(err = vm_discardable(a, n, &r)) && opt_on(OPT_MEM_BACK)) {
        offer_forget(a, a + n);
        if (offer_n + 2 > offer_cap) { Offer *o = realloc(offers, (offer_cap + 64) * sizeof *o); if (o) { offers = o; offer_cap += 64; } }
        if (offer_n < offer_cap) offers[offer_n++] = (Offer){ a, a + n, false };
    }
    bool first = !err && !known; if (first) known = true;
    UNLOCK(vm_mu);
    if (first) { ram_trimmer("vùng chương trình đã nhường", 0, offer_trim, NULL); ram_start(); }
    return err;
}
static u32 vm_reclaim(u64 a, u64 n) {
    Region *r; bool lost = false;
    LOCK(vm_mu);
    u32 err = vm_discardable(a, n, &r);
    if (!err) { u64 had = 0; for (u32 i = 0; i < offer_n; i++) if (offers[i].at < a + n && offers[i].end > a) { had += (offers[i].end < a + n ? offers[i].end : a + n) - (offers[i].at > a ? offers[i].at : a); lost |= offers[i].lost; } if (had < n && opt_on(OPT_MEM_BACK) && offer_n < offer_cap) err = E_PARAM; else offer_forget(a, a + n); }
    UNLOCK(vm_mu);
    return err ? err : lost ? E_BUSY : 0;
}
static u32 vm_discard(u64 a, u64 n) {
    Region *r;
    LOCK(vm_mu);
    u32 err = vm_discardable(a, n, &r);
    if (!err && opt_on(OPT_MEM_BACK)) { opt_count(OPT_MEM_BACK, n); drop_pages(r, a, a + n); }
    UNLOCK(vm_mu);
    return err;
}
// MEM_RESET: nội dung không cần nữa, nhưng ghi vào là lại có giá trị, không cần báo trước. MADV_FREE đúng nghĩa ấy: máy lấy trang lúc nào cần, ghi vào thì hủy.
// MEM_RESET_UNDO: chỉ được báo thành công khi chắc chắn còn nguyên. Ghi lại từng trang để hủy lệnh bỏ, rồi trang nào toàn 0 thì không dám nói là còn.
static u32 vm_reset(u64 at, u64 size, bool undo) {
    u64 a = at & ~(PG - 1), e = round_up(at + size, PG); Region *r; u32 err = 0;
    LOCK(vm_mu);
    if (!(r = region_at(a)) || e > r->base + r->size || r->type != MEM_PRIVATE || r->holder) err = E_BADADDR;
    else if (undo && !r->was_reset) err = E_BUSY;
    else r->was_reset = !undo;
    if (!err && opt_on(OPT_MEM_BACK)) {
        u64 hp = host_page(), x = round_up(a, hp), y = e & ~(hp - 1); static bool used;
        if (!undo) {
            if (x < y) { used = true; opt_count(OPT_MEM_BACK, y - x); if (r->filed || ram_pressure() || watch_invalidate(x, y, false) || madvise((void *)x, y - x, MADV_FREE)) drop_pages(r, x, y); }
        } else if (used) for (u64 p = x; p < y && !err; p += hp) {
            if (!r->pg[(p - r->base) / PG]) continue;
            if (!(prot_host(r->pg[(p - r->base) / PG]) & PROT_WRITE)) { err = E_PARAM; break; }
            page_own(p); u64 any = 0; for (u64 *q = (u64 *)p; q < (u64 *)(p + hp); q += 8) any |= q[0] | q[1] | q[2] | q[3] | q[4] | q[5] | q[6] | q[7];
            if (!any) err = E_BUSY;
        }
    }
    UNLOCK(vm_mu);
    return err;
}

extern u64 seh_guard_bytes(void); extern u32 seh_guard_set(u64 to, bool lock);
static bool own_stack(u64 a, u64 e) { return self && a >= self->stack_low && e > a && e <= self->stack_high; } // ngăn xếp luôn cam kết sẵn, không nằm trong bảng vùng
typedef struct { u64 low, high, alignment; } AllocWindow;
// vm_mu held. An aligned reserve is ordinary private memory once located.
// Never use MAP_FIXED to replace a mapping at a guest-requested address.
static void *map_window(const AllocWindow *w, u64 len) {
    const int flags = MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE;
    const u64 span = round_up(len, host_page());
    const u64 limit = WOW_ON ? 0x7fff0000ull : 0x7fffffff0000ull;
    const u64 stop = w->high ? w->high + 1 : limit;
    const u64 align = w->alignment ? w->alignment : GRAN;
    if (span > stop || align > stop - span) return NULL;
    if (!w->low && !w->high) {
        // map_low already supplies GRAN alignment. Reserve only virtual space,
        // then trim on host-page boundaries before registering the region.
        u64 reserve = round_up(span, WOW_ON ? GRAN : host_page()) + align - GRAN;
        if (reserve <= limit) {
            void *p = map_low(reserve, PROT_NONE, flags, -1, 0);
            if (p) {
                u64 base = (u64)p, at = round_up(base, align);
                if (at <= stop - span && at - base <= reserve - span) {
                    if (at > base) munmap(p, at - base);
                    if (base + reserve > at + span)
                        munmap((void *)(at + span), base + reserve - at - span);
                    return (void *)at;
                }
                munmap(p, reserve);
            }
        }
    }
    // Explicit inclusive bounds, or too little address space to over-reserve.
    // Skip entire known regions. Bound retries for foreign mappings.
    u64 at = w->low ? w->low : align;
    for (unsigned i = 0; i < 256 && at <= stop - span; ++i) {
        Region *r = region_at(at);
        if (r) { at = round_up(r->base + r->size, align); continue; }
        void *p = map_exact(at, span, PROT_NONE, flags, -1, 0);
        if (p) return p;
        if (errno != EEXIST && errno != EINVAL && errno != EPERM) break;
        at += align;
    }
    return NULL;
}
extern u64 proc_mem_limit(void) __attribute__((weak)); // nt_proc.c
extern void *wow_module_at(u32 at) __attribute__((weak)); // nt_wow_pe.c: EXE, DLL 32 bit không nằm trong danh sách module 64 bit
static bool image_at(u64 a) { return module_at(a) || (WOW_ON && a >> 32 == 0 && wow_module_at((u32)a)); }
static bool commit_fits(u64 n) { // quá giới hạn cam kết (RAM cộng tệp trang) thì Windows từ chối ngay. Dưới 64 GB không xét: RAM của máy có thể nhỏ hơn PC mà trò chơi nhắm tới
    extern void vm_commit_info(u64 *limit, u64 *held); u64 limit, held; if (n <= 64ull << 30) return true;
    vm_commit_info(&limit, &held); return n + held <= limit;
}
static void view_commit(Region *r, u64 a, u64 e); // khung nhìn SEC_RESERVE
static Region *holder_at(u64 at, u64 size) { Region *r = region_at(at); return r && r->holder && r->base == at && r->size == size ? r : NULL; } // đang giữ vm_mu
enum { MEM_HOLD = 0x40000, MEM_SWAP = 0x4000 }; // MEM_RESERVE_PLACEHOLDER, MEM_REPLACE_PLACEHOLDER: chỉ VirtualAlloc2 nhận
static u32 vm_alloc_ex(u64 *addr, u64 size, u32 type, u32 prot, const AllocWindow *window) {
    u64 at = *addr; const u64 limit = WOW_ON ? 0x80000000ull : 0x7FFFFFFF0000ull;
    if (prot & 0x3800) return E_NOTSUPPORTED; // trang của enclave
    prot = prot_plain(prot);
    if (!size || size >= limit || !prot_valid(prot)) return E_PARAM;
    if (type & 0x1080000) return type & ~0x1080000u || (type & 0x1080000) == 0x1080000 ? E_PARAM : vm_reset(at, size, type & 0x1000000);
    if (prot & (PAGE_WRITECOPY | 0x80)) return E_PARAM; // trang sao chép chỉ dành cho ánh xạ
    if (!(type & (MEM_COMMIT | MEM_RESERVE)) || type & (MEM_RELEASE | MEM_FREE)) return E_PARAM;
    if (type & 0x20000000) return E_NOPRIV; // trang lớn cần đặc quyền
    if (type & MEM_HOLD && (type != (MEM_HOLD | MEM_RESERVE) || prot != PAGE_NOACCESS)) return E_PARAM;
    if (type & MEM_SWAP && (!(type & MEM_RESERVE) || !at)) return at ? E_PARAM : E_BADADDR;
    if (at && (at < GRAN || at >= limit || size > limit - at)) return E_PARAM;
    if (type & MEM_COMMIT && !commit_fits(size)) return 1455;
    u32 err = 0;
    if (type & MEM_COMMIT) { // trần của job: Windows từ chối ngay lúc cấp
        u64 cap = proc_mem_limit ? proc_mem_limit() : 0; if (cap && ram_held(RAM_GAME) + ram_held(RAM_HEAP) + size > cap) return 1455; // ERROR_COMMITMENT_LIMIT
    }
    LOCK(vm_mu);
    if (type & MEM_SWAP) {
        Region *r = (at | size) & (PG - 1) ? NULL : holder_at(at, size);
        if (!r) err = E_BADADDR;
        else {
            r->holder = false; r->swapped = true; r->alloc = prot; r->watched = type & 0x200000 && track_add(r);
            if (type & MEM_COMMIT) { for (u64 i = 0; i < size / PG; i++) r->pg[i] = (u16)prot; region_apply(r, 0, size / PG); ram_add(RAM_GAME, (i64)size); }
        }
    } else if ((type & MEM_RESERVE) || !at) {
        u64 base = at & ~(GRAN - 1), len = round_up(at - base + size, PG);
        void *p = len < size || (at && !base) ? NULL : window ? map_window(window, len) :
            map_at(base, len, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
        Region *r = p ? region_add((u64)p, len, prot, MEM_PRIVATE, type & MEM_COMMIT ? (u16)prot : 0) : NULL;
        if (!r) { if (p) munmap(p, len); err = at || (window && (window->low || window->high)) ? E_BADADDR : E_MEMORY; }
        else {
            r->holder = type & MEM_HOLD; r->watched = type & 0x200000 && track_add(r);
            if (type & MEM_COMMIT) { region_apply(r, 0, len / PG); ram_add(RAM_GAME, (i64)len); }
            *addr = (u64)p;
        }
    } else {
        u64 a = at & ~(PG - 1), e = round_up(at + size, PG); Region *r = region_at(a);
        if (!r && own_stack(a, e)) *addr = a;
        else if (image_at(a)) err = E_ACCESS;
        else if (!r || r->holder || e > r->base + r->size) err = E_BADADDR;
        else if (r->map && r->type == MEM_MAPPED) { view_commit(r, a, e); *addr = a; }
        else {
            u64 fresh = 0; for (u64 i = (a - r->base) / PG, n = (e - r->base) / PG; i < n; i++) { fresh += !r->pg[i]; r->pg[i] = (u16)prot; }
            if (!region_apply(r, (a - r->base) / PG, (e - a) / PG)) err = E_MEMORY;
            if (fresh && r->type == MEM_PRIVATE) ram_add(RAM_GAME, (i64)(fresh * PG));
            *addr = a;
        }
    }
    UNLOCK(vm_mu);
    static _Atomic int disk; if (atomic_load_explicit(&disk, memory_order_relaxed) < 2) { // chương trình nhỏ thì khỏi có luồng này
        static bool forced; if (!atomic_load(&disk)) { const char *t = getenv("VIGIL_ODIA_THU"); forced = t && *t == '1'; atomic_store(&disk, 1); }
        int one = 1; if ((forced || ram_limit() || opt_on(OPT_MEM_PAGE) || opt_on(OPT_MEM_CACHE) || ram_held(RAM_GAME) > 256ull << 20) && atomic_compare_exchange_strong(&disk, &one, 2)) disk_start();
    }
    return err;
}
static u32 vm_alloc(u64 *addr, u64 size, u32 type, u32 prot) {
    if (type & (MEM_HOLD | MEM_SWAP)) return E_PARAM;
    return vm_alloc_ex(addr, size, type, prot, NULL);
}
// Trang con vừa bỏ [a, e) phải là 0 khi cấp lại. Trang của máy chỉ bỏ một phần thì không trả cho máy được: xóa bằng tay, quyền thật đặt lại ở region_apply.
static void vm_forget(Region *r, u64 a, u64 e) {
    u64 hp = host_page(), end = r->base + r->size;
    for (u64 h = a & ~(hp - 1), run; h < e; h = run) {
        bool used = false;
        for (u64 p = h; p < h + hp && p < end; p += PG) used |= p >= r->base && r->pg[(p - r->base) / PG] != 0;
        run = h + hp;
        if (!used) {
            while (run >= a && run + hp <= e) run += hp;
            if (!r->filed || mmap((void *)h, run - h, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_FIXED, -1, 0) == MAP_FAILED) madvise((void *)h, run - h, MADV_DONTNEED); // trang nối từ tệp mà chỉ bỏ thì đọc lại ra nội dung tệp, không ra 0
            continue;
        }
        u64 lo = h > a ? h : a, hi = run < e ? run : e;
        if (!mprotect((void *)h, hp, PROT_READ | PROT_WRITE)) memset((void *)lo, 0, hi - lo);
    }
}
// Chỉ nhả trang máy chủ khi không còn trang Windows nào cần giữ.
static u32 unpin_pages(Region *r, u64 a, u64 end) {
    u64 hp = host_page();
    for (u64 h = a & ~(hp - 1); h < end; h += hp) {
        bool keep = false, release = false;
        for (u64 p = h; p < h + hp && p < r->base + r->size; p += PG) {
            if (p < r->base || !r->locked[(p - r->base) / PG]) continue;
            if (p < a || p >= end) keep = true;
            else release = true;
        }
        if (release && !keep && munlock((void *)h, hp)) return E_NOACCESS;
        u64 from = h < a ? a : h, to = h + hp < end ? h + hp : end;
        memset(r->locked + (from - r->base) / PG, 0, (to - from) / PG);
    }
    return 0;
}
static bool stub_page(u64 a) { return WOW_ON && a >= wow_stub_low && a < wow_stub_high; }
// Chỗ giữ sẵn: tách một mẩu, gộp các mẩu liền nhau, hoặc đưa vùng đã thế vào về lại chỗ giữ sẵn.
static bool holder_split(u64 at) { // cắt vùng chứa at làm đôi tại at
    Region *r = region_at(at), *n; if (r->base == at) return true;
    if (!(n = region_add(at, r->base + r->size - at, PAGE_NOACCESS, MEM_PRIVATE, 0))) return false;
    region_bytes -= n->size; n->holder = true; r->size = at - r->base; return true;
}
static u32 holder_edit(u64 at, u64 size, bool join) {
    u32 err = 0; u64 end = at + size; bool exec = false;
    if (!size || (at | size) & (PG - 1) || end < at) return E_PARAM;
    LOCK(vm_mu);
    Region *r = region_at(at);
    if (!r) err = E_BADADDR;
    else if (join) {
        int i = region_pos(at), n = i; u64 to = r->base;
        while (n < region_n && regions[n]->holder && regions[n]->base == to && to < end) to += regions[n++]->size;
        if (r->base != at || to != end || n - i < 2) err = E_BADADDR;
        else {
            u16 *pg = calloc(size / PG, 2);
            if (!pg) err = E_MEMORY; else { while (n-- > i + 1) region_del(regions[i + 1]); free(r->pg); r->pg = pg; region_bytes += size - r->size; r->size = size; vm_generation++; }
        }
    } else if (r->holder) {
        if (end > r->base + r->size || (at | size) & (host_page() - 1)) err = E_PARAM; // trang của máy lớn hơn 4 KB thì mẩu lẻ không đặt quyền riêng được
        else if (!holder_split(at) || (r = region_at(at), end < r->base + r->size && !holder_split(end))) err = E_MEMORY;
    } else if (r->type != MEM_PRIVATE || !r->swapped) err = E_PARAM;
    else if (r->base != at || r->size != size) err = E_BADADDR;
    else {
        u64 gone = 0; for (u64 i = 0; i < size / PG; i++) { gone += r->pg[i] != 0; exec |= (r->pg[i] & PAGE_EXEC) != 0; }
        if (gone) ram_add(RAM_GAME, -(i64)(gone * PG));
        disk_reset(at, end); offer_forget(at, end); vm_smc_reset(at, end);
        if (mmap((void *)at, size, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_FIXED, -1, 0) == MAP_FAILED) die("không lấy lại được chỗ giữ sẵn");
        span_forget(at, end);
        if (region_del(r), !(r = region_add(at, size, PAGE_NOACCESS, MEM_PRIVATE, 0))) die("hết bộ nhớ");
        r->holder = true;
    }
    UNLOCK(vm_mu);
    if (exec) code_changed(at, size);
    return err;
}
static u32 vm_free(u64 *addr, u64 *size, u32 type) {
    u64 at = *addr; u32 err = 0;
    if (type == (MEM_RELEASE | 1) || type == (MEM_RELEASE | 2)) return holder_edit(at, *size, type & 1);
    if (type != MEM_DECOMMIT && type != MEM_RELEASE) return E_PARAM;
    if (type == MEM_RELEASE && *size) return E_PARAM;
    LOCK(vm_mu);
    Region *r = region_at(at);
    if (!r && type == MEM_DECOMMIT && *size && own_stack(at & ~(PG - 1), round_up(at + *size, PG))) { // Java trả lại trang canh trước khi luồng thoát
        if (at < self->stack_low + (64 << 10)) seh_guard_set(at + *size, false);
        UNLOCK(vm_mu); return 0;
    }
    if ((r && r->type != MEM_PRIVATE) || image_at(at) || (!r && stub_page(at))) { UNLOCK(vm_mu); return E_PARAM; }
    if (!r || r->type != MEM_PRIVATE || ((type == MEM_RELEASE || !*size) && at - r->base >= PG)) { UNLOCK(vm_mu); return E_BADADDR; }
    u64 a = *size ? at & ~(PG - 1) : r->base, e = *size ? round_up(at + *size, PG) : r->base + r->size, base = r->base; bool exec = false;
    if (e > r->base + r->size) { UNLOCK(vm_mu); return E_PARAM; }
    if (r->locked && type == MEM_DECOMMIT && unpin_pages(r, a, e)) {
        UNLOCK(vm_mu); return E_NOACCESS;
    }
    disk_reset(a, e);
    offer_forget(a, e);
    vm_smc_reset(a, e);
    u64 gone = 0; for (u64 i = (a - base) / PG; i < (e - base) / PG; i++) gone += r->pg[i] && !(r->pg[i] & PG_HOST);
    if (gone) ram_add(RAM_GAME, -(i64)(gone * PG));
    for (u64 i = (a - base) / PG; i < (e - base) / PG; i++) { exec |= (r->pg[i] & PAGE_EXEC) != 0; if (type == MEM_DECOMMIT) r->pg[i] = 0; }
    if (type == MEM_DECOMMIT) {
        vm_forget(r, a, e);
        if (r->track) { struct Track *t = &tracks[r->track - 1]; track_enter(t); memset(t->st + (a - base) / PG, 0, (e - a) / PG); track_leave(t); }
        region_apply(r, (a - base) / PG, (e - a) / PG);
        if (r->filed) span_forget(a, e);
    } else if (r->filed) { // bỏ trang trước rồi mới buông lease: buông trước thì người ghi tệp chạy ngay
        mmap((void *)a, round_up(e - a, host_page()), PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_FIXED, -1, 0); span_forget(a, e); region_del(r);
    } else region_del(r);
    UNLOCK(vm_mu);
    if (exec) code_changed(a, e - a);
    if (type == MEM_RELEASE) vm_unmap((void *)a, e - a);
    *addr = a; *size = e - a;
    return err;
}
// Cửa API của tiến trình 32 bit nằm ngoài mọi module. Phần mềm móc hàm vẫn VirtualProtect ở đó: nhớ quyền để hỏi lại thấy đúng, trang thật luôn ghi được.
static u16 *stub_pg;
static u32 stub_prot(u64 a, u32 set) { // set 0: chỉ hỏi
    u64 i = (a - wow_stub_low) / PG; u32 old = stub_pg && stub_pg[i] ? stub_pg[i] : 0x20;
    if (set && (stub_pg || (stub_pg = calloc((wow_stub_high - wow_stub_low) / PG + 1, 2)))) stub_pg[i] = (u16)set;
    return old;
}
static u32 shown_prot(const Region *r, u64 i, u32 p) { // trang sao chép đã ghi rồi thì là trang riêng: hiện là đọc ghi
    if (r->track && !(p & PG_HOST) && p & (PAGE_WRITECOPY | 0x80) && tracks[r->track - 1].st[i] & TR_DIRTY) return p & 0x80 ? (p & ~0x80u) | 0x40 : (p & ~8u) | PAGE_READWRITE;
    return p;
}
static bool view_allows(u32 base, u32 p) { // quyền của vùng (hay của khung nhìn) cho phép xin quyền p không
    static const u32 can[8] = { 0x01, 0x0B, 0x0F, 0x0B, 0x11, 0xBB, 0xFF, 0xBB }; // NOACCESS, R, RW, WC, X, XR, XRW, XWC
    return base && (can[__builtin_ctz(base) & 7] & p) == p;
}
static bool view_private(Region *r, u64 i0, u64 i1) { // khung nhìn chung đổi sang sao chép khi ghi: đặt lại các trang ấy thành ánh xạ riêng
    if (!r->map || !track_add(r)) return false;
    const Mapping *m = (const Mapping *)r->map; u64 hp = host_page() / PG;
    if (r->alloc & (PAGE_WRITECOPY | 0x80)) return true;
    i0 = i0 / hp * hp; i1 = (i1 + hp - 1) / hp * hp;
    return mmap((void *)(r->base + i0 * PG), (i1 - i0) * PG, PROT_READ, MAP_PRIVATE | MAP_FIXED, m->fd, (off_t)((i64)m->base + r->off + (i64)(i0 * PG))) != MAP_FAILED;
}
static void view_shared(Region *r, u64 i, u64 n, u32 prot) { // từ sao chép về ghi chung: trang nào chưa ai ghi thì nối lại vào tệp
    if (!r->track || r->type != MEM_MAPPED || r->alloc & (PAGE_WRITECOPY | 0x80) || prot & (PAGE_WRITECOPY | 0x80) || host_page() != PG) return;
    const Mapping *m = (const Mapping *)r->map; struct Track *t = &tracks[r->track - 1];
    for (u64 k = i; k < i + n; k++) if (r->pg[k] & (PAGE_WRITECOPY | 0x80) && !(t->st[k] & TR_DIRTY)) mmap((void *)(r->base + k * PG), PG, prot_host(prot), MAP_SHARED | MAP_FIXED, m->fd, (off_t)((i64)m->base + r->off + (i64)(k * PG)));
}
u32 vm_protect(u64 at, u64 size, u32 prot, u32 *old) {
    u32 err = 0; bool exec = false;
    prot = prot_plain(prot);
    if (!prot_valid(prot) || !size) return E_PARAM;
    u64 a = at & ~(PG - 1), e = round_up(at + size, PG);
    LOCK(vm_mu);
    vm_generation++;
    Region *r = region_at(a);
    if (!r && own_stack(a, e)) {
        const u64 end = self->stack_low + seh_guard_bytes(); const bool lock = (prot & PAGE_GUARD) || !(prot_host(prot) & PROT_WRITE);
        *old = PAGE_READWRITE | (a < end ? PAGE_GUARD : 0);
        if (a < self->stack_low + (64 << 10)) seh_guard_set(e, lock); // chỉ đáy ngăn xếp mới khoá thật
    } else if (r) {
        u64 i0 = (a - r->base) / PG, i1 = (e - r->base) / PG;
        if (e > r->base + r->size) err = E_BADADDR;
        for (u64 i = i0; !err && i < i1; i++) if (!r->pg[i]) { err = E_BADADDR; *old = PAGE_NOACCESS; }
        if (!err && (r->type == MEM_PRIVATE ? (prot & (PAGE_WRITECOPY | 0x80)) != 0 && !(r->pg[i0] & PG_HOST) : r->type == MEM_MAPPED && !view_allows(r->alloc & 0xff, prot & 0xff))) err = E_PARAM;
        if (!err && r->type == MEM_MAPPED && prot & (PAGE_WRITECOPY | 0x80) && !view_private(r, i0, i1)) err = E_MEMORY;
        if (!err) {
            *old = shown_prot(r, i0, page_prot(r, a));
            for (u64 i = i0; i < i1; i++) { exec |= (page_prot(r, r->base + i * PG) & PAGE_EXEC) != 0; }
            view_shared(r, i0, i1 - i0, prot);
            for (u64 i = i0; i < i1; i++) r->pg[i] = (u16)prot;
            if (!region_apply(r, i0, i1 - i0)) err = E_PARAM;
            if ((prot & 0xff) == PAGE_NOACCESS && e - a >= 65536 && opt_on(OPT_MEM_BACK)) ram_cool(a, e - a); // khóa lại nhưng còn nội dung: máy thiếu thì lấy phần này trước
        }
    } else if (stub_page(a) && e <= wow_stub_high) {
        *old = stub_prot(a, 0); for (u64 p = a; p < e; p += PG) stub_prot(p, prot);
    } else {
        Module *m = module_at(a); // module nạp bằng mmap riêng: không có trong bảng
        if (!m || e > m->base + round_up(m->size, PG)) err = E_BADADDR;
        else {
            *old = module_prot(m, a, NULL); exec = (*old & PAGE_EXEC) != 0;
            u64 hp = host_page(), ha = a & ~(hp - 1), he = round_up(e, hp);
            vm_smc_reset(ha, he);
            if (mprotect((void *)ha, he - ha, prot_host(prot) | (hp > PG ? PROT_READ | PROT_WRITE : 0))) err = errno_to_win(errno);
            else module_set_prot(m, a, e - a, prot);
        }
    }
    UNLOCK(vm_mu);
    if (!err && (exec || (prot & PAGE_EXEC))) code_changed(a, e - a);
    return err;
}

typedef struct { u64 base, alloc_base; u32 alloc_prot; u16 partition, pad; u64 size; u32 state, prot, type, pad2; } Mbi;
_Static_assert(sizeof(Mbi) == 48, "MEMORY_BASIC_INFORMATION");

static bool vm_query(u64 at, Mbi *m) {
    memset(m, 0, sizeof *m);
    if (at >> 48) return false;
    u64 a = at & ~(PG - 1); m->base = a;
    LOCK(vm_mu);
    int i = region_pos(a); Region *r = i >= 0 && a - regions[i]->base < regions[i]->size ? regions[i] : NULL;
    u64 next = i + 1 < region_n ? regions[i + 1]->base : 0x7FFFFFFF0000ull;
    Module *mod = module_at(a);
    if (self && a >= self->stack_low && a < self->stack_high) {
        u64 end = self->stack_low + seh_guard_bytes();
        m->alloc_base = self->stack_low;
        m->alloc_prot = PAGE_READWRITE;
        m->prot = PAGE_READWRITE | (a < end ? PAGE_GUARD : 0);
        m->size = (a < end ? end : self->stack_high) - a;
        m->state = MEM_COMMIT; m->type = MEM_PRIVATE;
    } else if (r) {
        u64 k = (a - r->base) / PG, n = r->size / PG, j = k + 1; u32 p = page_prot(r, a);
        while (j < n && (r->pg[j] == r->pg[k]) && (!mod || page_prot(r, r->base + j * PG) == p) && (!r->track || shown_prot(r, j, p) == shown_prot(r, k, p))) j++;
        p = shown_prot(r, k, p);
        m->alloc_base = mod ? mod->base : r->base; m->alloc_prot = mod ? 0x80 : r->alloc; m->size = (j - k) * PG;
        m->state = p ? MEM_COMMIT : MEM_RESERVE; m->prot = p; m->type = mod ? MEM_IMAGE : r->type;
    } else if (mod) {
        m->alloc_base = mod->base; m->alloc_prot = 0x80; m->state = MEM_COMMIT; m->type = MEM_IMAGE; m->size = PG;
        m->prot = module_prot(mod, a, &m->size);
    } else if (stub_page(a)) {
        m->alloc_base = wow_stub_low; m->alloc_prot = 0x80; m->prot = stub_prot(a, 0); m->size = PG; m->state = MEM_COMMIT; m->type = MEM_IMAGE;
    } else if (a == 0x7FFE0000) { // KUSER_SHARED_DATA
        m->alloc_base = a; m->alloc_prot = m->prot = PAGE_READONLY; m->size = PG; m->state = MEM_COMMIT; m->type = MEM_PRIVATE;
    } else {
        u8 v; u64 hp = host_page();
        if (mincore((void *)(a & ~(hp - 1)), hp, (void *)&v) == 0 || errno == EAGAIN) { // bộ nhớ của máy, ví dụ từ malloc
            m->alloc_base = a; m->alloc_prot = m->prot = PAGE_READWRITE; m->size = PG; m->state = MEM_COMMIT; m->type = MEM_PRIVATE;
        } else { m->state = MEM_FREE; m->prot = PAGE_NOACCESS; m->size = next > a ? next - a : PG; }
    }
    UNLOCK(vm_mu);
    return true;
}

F(VirtualAlloc) { u64 at = arg(c, 0); u32 e = vm_alloc(&at, arg(c, 1), U32(2), U32(3)); log_api("VirtualAlloc %llx %llx = %u", (long long)at, (long long)arg(c, 1), e); return e ? fail(c, e) : at; }
bool guest_range_ok(const void *p, size_t bytes, bool write);
static u32 allocation_window(const void *param, u32 count, u64 at, u64 bytes, AllocWindow *out) {
    if (!param) return E_PARAM;
    // MEM_EXTENDED_PARAMETER has two 64-bit words in both ABIs, while
    // MEM_ADDRESS_REQUIREMENTS contains three native-width values.
    u64 raw[2];
    if (count > 16 || !guest_range_ok(param, sizeof raw * count, false)) return E_NOACCESS;
    bool found = false; *out = (AllocWindow){ 0 };
    for (u32 i = 0; i < count; i++) { // 1 ràng buộc địa chỉ, 2 nút NUMA, 3 phân vùng, 5 thuộc tính, 6 kiến trúc: ngoài loại 1 không đổi gì ở đây
        u64 t[2]; memcpy(t, (const u8 *)param + i * 16, sizeof t); u32 kind = t[0] & 0xff;
        if (!kind || kind > 6 || t[0] >> 8 || (kind == 1 && found)) return E_PARAM;
        if (kind == 2 && (u32)t[1] != ~0u && t[1]) return E_PARAM;
        if (kind == 1) { found = true; memcpy(raw, t, sizeof raw); }
    }
    if (!found) return 0;
    const void *req = (const void *)(WOW_ON ? (u64)(u32)raw[1] : raw[1]);
    if (!req) return E_PARAM;
    if (WOW_ON) {
        u32 v[3];
        if (!guest_range_ok(req, sizeof v, false)) return E_NOACCESS;
        memcpy(v, req, sizeof v);
        *out = (AllocWindow){v[0], v[1], v[2]};
    } else {
        if (!guest_range_ok(req, sizeof *out, false)) return E_NOACCESS;
        memcpy(out, req, sizeof *out);
    }
    const u64 limit = WOW_ON ? 0x7fff0000ull : 0x7fffffff0000ull;
    const u64 align = out->alignment ? out->alignment : GRAN;
    if (at && (out->low || out->high || out->alignment)) return E_PARAM;
    if (align < GRAN || (align & (align - 1)) || (out->low & (align - 1)) ||
        out->high >= limit || (out->high && ((out->high + 1) & (GRAN - 1)))) return E_PARAM;
    const u64 stop = out->high ? out->high + 1 : limit;
    if (out->low >= stop || bytes > stop - out->low) return E_PARAM;
    return 0;
}
F(VirtualAlloc2) {
    if (arg(c, 0) && arg(c, 0) != ~0ull) {
        Obj *o = handle_get(arg(c, 0), OBJ_PROCESS);
        if (!o) return fail(c, E_HANDLE);
        bool local = o == &process_obj;
        obj_put(o);
        if (!local) return fail(c, E_NOTSUPPORTED);
    }
    u64 at = arg(c, 1), bytes = arg(c, 2);
    AllocWindow bounds, *window = NULL;
    if (U32(6)) {
        u32 err = allocation_window(P(void, 5), U32(6), at, bytes, &bounds);
        if (err) return fail(c, err);
        if (!at && (bounds.low || bounds.high || bounds.alignment > GRAN)) window = &bounds;
    }
    u32 e = vm_alloc_ex(&at, bytes, U32(3), U32(4), window);
    return e ? fail(c, e) : at;
}
extern bool wow_view_at(u64 at, ModView *out) __attribute__((weak));
static bool in_image(u64 at) { ModView v; return module_at(at) || (WOW_ON && wow_view_at && wow_view_at(at, &v)); }
F(VirtualAllocEx) { if (!arg(c, 0)) return fail(c, E_HANDLE); u64 at = arg(c, 1); u32 e = vm_alloc(&at, arg(c, 2), U32(3), U32(4)); return e ? fail(c, e) : at; }
F(VirtualFree) { u64 at = arg(c, 0), n = arg(c, 1); if (in_image(at)) return fail(c, E_PARAM); u32 e = vm_free(&at, &n, U32(2)); return e ? fail(c, e) : 1; }
F(VirtualFreeEx) { u64 at = arg(c, 1), n = arg(c, 2); if (in_image(at)) return fail(c, E_PARAM); u32 e = vm_free(&at, &n, U32(3)); return e ? fail(c, e) : 1; }
static u64 do_protect(Cpu *c, int i) {
    u32 old, *out = P(u32, i + 3);
    if (!out) return fail(c, E_NOACCESS);
    u32 want = U32(i + 2);
    if (((want & 0xff) == 0x80 || (want & 0xff) == 8) && in_image(arg(c, i))) want -= (want & 0xff) / 2; // WRITECOPY của ảnh: bản riêng nên là ghi thường
    old = ~0u; u32 e = vm_protect(arg(c, i), arg(c, i + 1), want, &old);
    if (e) { if (old != ~0u) *out = old; return fail(c, e); }
    *out = old; return 1;
}
F(VirtualProtect) { return do_protect(c, 0); }
F(VirtualProtectEx) { return do_protect(c, 1); }
static u64 do_query(Cpu *c, int i) {
    Mbi m;
    if (arg(c, i + 2) < sizeof m) return fail(c, E_BADLENGTH);
    if (!vm_query(arg(c, i), &m)) return fail(c, E_PARAM);
    *P(Mbi, i + 1) = m; return sizeof m;
}
F(VirtualQuery) { return do_query(c, 0); }
F(VirtualQueryEx) { return do_query(c, 1); }
// Một trang máy chủ có thể chứa nhiều trang Windows.
static u32 pin_pages(u64 at, u64 size, bool pin) {
    if (!size || at + size < at || at + size > ~0ull - (PG - 1)) return E_PARAM;
    u64 a = at & ~(PG - 1), end = round_up(at + size, PG);
    Region *r = region_at(a);
    if (!r || end > r->base + r->size) return E_NOACCESS;
    for (u64 p = a; p < end; p += PG) {
        u32 prot = page_prot(r, p);
        if (pin && prot & PAGE_GUARD) { u64 i = (p - r->base) / PG; r->pg[i] &= (u16)~PAGE_GUARD; region_apply(r, i, 1); return 0x80000001u; } // chạm vào trang canh cũng tính là vấp
        if (!prot || (prot & (PAGE_NOACCESS | PAGE_GUARD))) return E_NOACCESS;
        if (!pin && (!r->locked || !r->locked[(p - r->base) / PG])) return E_NOTLOCKED;
    }
    if (!pin) return unpin_pages(r, a, end);
    if (!r->locked && !(r->locked = calloc(r->size / PG, 1))) return E_MEMORY;
    if (mlock((void *)a, end - a)) return 1453;
    memset(r->locked + (a - r->base) / PG, 1, (end - a) / PG);
    return 0;
}
static u64 virtual_pin(Cpu *c, bool pin) {
    LOCK(vm_mu);
    u32 e = pin_pages(arg(c, 0), arg(c, 1), pin);
    UNLOCK(vm_mu);
    return e ? fail(c, e) : 1;
}
F(VirtualLock) { return virtual_pin(c, true); }
F(VirtualUnlock) { return virtual_pin(c, false); }
F(PrefetchVirtualMemory) { // WIN32_MEMORY_RANGE_ENTRY: địa chỉ, cỡ. Kéo về bằng luồng gọi, khỏi vấp từng trang về sau
    u64 n = arg(c, 1), *v = P(u64, 2), hp = host_page(); if (!n || !v || U32(3)) return fail(c, E_PARAM);
    for (u64 i = 0; i < n && opt_on(OPT_MEM_BACK); i++) { u64 a = v[2 * i] & ~(hp - 1), e = round_up(v[2 * i] + v[2 * i + 1], hp); if (e > a) madvise((void *)a, e - a, MADV_WILLNEED); }
    return 1;
}
F(FlushInstructionCache) { if (arg(c, 1)) code_changed(arg(c, 1), arg(c, 2)); return 1; }
F(GetLargePageMinimum) { return 0x200000; }
F(GetWriteWatch) { // (cờ, gốc, cỡ, *địa chỉ, *số, *cỡ trang). Tiến trình 32 bit: bảng địa chỉ và số đếm là 4 byte
    u64 at = arg(c, 1), size = arg(c, 2), have = 0, got = 0, a = at & ~(PG - 1), e = round_up(at + size, PG); void *out = P(void, 3), *count = P(void, 4); const u32 flags = U32(0);
    if (flags > 1 || !size || !count || !out) { set_err(c, E_PARAM); return BAD32; }
    if (WOW_ON) have = *(u32 *)count; else have = *(u64 *)count;
    u64 *list = have ? malloc((have < size / PG + 2 ? have : size / PG + 2) * 8) : NULL;
    LOCK(vm_mu);
    Region *r = region_at(a); bool ok = r && r->watched && e <= r->base + r->size && e > a && list;
    if (ok) {
        struct Track *t = &tracks[r->track - 1]; u64 i = (a - r->base) / PG, n = (e - r->base) / PG, first = 0, last = 0;
        for (; i < n && got < have; i++) if (__atomic_load_n(&t->st[i], __ATOMIC_ACQUIRE) & TR_DIRTY && r->pg[i]) { if (!got) first = i; last = i; list[got++] = r->base + i * PG; }
        if (flags && got) { track_enter(t); for (u64 k = 0; k < got; k++) t->st[(list[k] - r->base) / PG] = 0; track_leave(t); region_apply(r, first, last - first + 1); }
    }
    UNLOCK(vm_mu);
    if (ok) {
        for (u64 i = 0; i < got; i++) if (WOW_ON) ((u32 *)out)[i] = (u32)list[i]; else ((u64 *)out)[i] = list[i];
        if (WOW_ON) *(u32 *)count = (u32)got; else *(u64 *)count = got;
        if (P(u32, 5)) *P(u32, 5) = PG;
    }
    free(list);
    if (!ok) { set_err(c, E_PARAM); return BAD32; }
    return 0;
}
F(ResetWriteWatch) {
    u64 a = arg(c, 0) & ~(PG - 1), e = round_up(arg(c, 0) + arg(c, 1), PG);
    LOCK(vm_mu);
    Region *r = region_at(a); bool ok = r && r->watched && e <= r->base + r->size && e > a;
    if (ok) { struct Track *t = &tracks[r->track - 1]; u64 i = (a - r->base) / PG, n = (e - a) / PG; track_enter(t); memset(t->st + i, 0, n); track_leave(t); region_apply(r, i, n); }
    UNLOCK(vm_mu);
    if (!ok) { set_err(c, E_PARAM); return BAD32; }
    return 0;
}
static u64 other_memory(Cpu *c, u32 pid, bool wr) { // bộ nhớ của tiến trình Windows khác, địa chỉ hai bên như nhau
    struct iovec a = { P(void, 2), arg(c, 3) }, b = { P(void, 1), arg(c, 3) };
    ssize_t n = syscall(wr ? SYS_process_vm_writev : SYS_process_vm_readv, (pid_t)pid, &a, 1ul, &b, 1ul, 0ul);
    if (P(u64, 4)) *P(u64, 4) = n > 0 ? (u64)n : 0;
    return n == (ssize_t)arg(c, 3) ? 1 : fail(c, n >= 0 || errno == EFAULT ? 299 : E_ACCESS);
}
F(ReadProcessMemory) {
    WinProc other; if (arg(c, 0) != ~0ull && proc_info(arg(c, 0), &other)) return other_memory(c, other.pid, false);
    if (arg(c, 0) != ~0ull) { Obj *p = handle_get(arg(c, 0), OBJ_PROCESS); if (!p) return 0; obj_put(p); }
    Mbi m; u64 at = arg(c, 1), end = at + arg(c, 3);
    for (u64 a = at; a < end; a = m.base + m.size) if (!vm_query(a, &m) || m.state != MEM_COMMIT || !prot_host(m.prot)) { if (arg(c, 4)) *P(u64, 4) = 0; return fail(c, 299); }
    memcpy(P(void, 2), (void *)at, arg(c, 3));
    if (arg(c, 4)) *P(u64, 4) = arg(c, 3);
    return 1;
}
F(WriteProcessMemory) {
    WinProc other; if (arg(c, 0) != ~0ull && proc_info(arg(c, 0), &other)) return other_memory(c, other.pid, true);
    if (arg(c, 0) != ~0ull) { Obj *p = handle_get(arg(c, 0), OBJ_PROCESS); if (!p) return 0; obj_put(p); }
    Mbi m; u64 at = arg(c, 1), n = arg(c, 3), end = at + n; bool exec = false;
    for (u64 a = at; a < end; a = m.base + m.size) { if (!vm_query(a, &m) || m.state != MEM_COMMIT || m.prot & (PAGE_NOACCESS | PAGE_READONLY | PAGE_GUARD)) return fail(c, E_NOACCESS); exec |= (m.prot & PAGE_EXEC) != 0; }
    u32 old = 0, dummy; bool ro = n && (!vm_query(at, &m) || !(prot_host(m.prot) & PROT_WRITE));
    if (ro && vm_protect(at, n, exec ? 0x40 : PAGE_READWRITE, &old)) return fail(c, E_NOACCESS);
    memcpy((void *)at, P(void, 2), n);
    if (ro) vm_protect(at, n, old, &dummy);
    if (exec) code_changed(at, n);
    if (arg(c, 4)) *P(u64, 4) = n;
    return 1;
}
static u64 bad_ptr(u64 p, u64 n, bool write) {
    Mbi m;
    if (!n) return 0;
    for (u64 a = p, e = p + n; a < e; a = m.base + m.size) if (a < 0x10000 || !vm_query(a, &m) || m.state != MEM_COMMIT || !(prot_host(m.prot) & (write ? PROT_WRITE : PROT_READ))) return 1;
    return 0;
}
bool guest_range_ok(const void *p, size_t bytes, bool write) {
    return (u64)p <= UINT64_MAX - bytes && !bad_ptr((u64)p, bytes, write);
}
F(IsBadReadPtr) { return bad_ptr(arg(c, 0), arg(c, 1), false); }
F(IsBadWritePtr) { return bad_ptr(arg(c, 0), arg(c, 1), true); }
F(IsBadCodePtr) { return bad_ptr(arg(c, 0), 1, false); }
F(IsBadStringPtrA) { return bad_ptr(arg(c, 0), 1, false); }
F(IsBadStringPtrW) { return bad_ptr(arg(c, 0), 1, false); }

// ======== heap, Global*, Local* ========

static _Atomic bool terminate_on_corruption;
#include "nt_core_heap.h"
void *proc_alloc(u64 n, bool zero) { return heap_alloc(&proc_heap, n, zero); }
bool proc_free(void *p) { return heap_free(&proc_heap, p); }
void *proc_realloc(void *p, u64 n) { return heap_realloc(&proc_heap, p, n, false, false); }
bool proc_resize(void *p, u64 n); bool proc_resize(void *p, u64 n) { return heap_realloc(&proc_heap, p, n, false, true) != NULL; } // không dời chỗ
u64 proc_size(const void *p) { Blk *b = blk_of(p); return b ? b->size : ~0ull; }
static Heap *heap_at(Cpu *c, int i) { Heap *h = P(Heap, i); return h && h->magic == HEAP_MAGIC ? h : &proc_heap; }

F(GetProcessHeap) { return (u64)&proc_heap; }
extern u32 wow_ptr32(u64 v); // nt_wow.c
F(GetProcessHeaps) {
    u32 n = 0;
    LOCK(tidy_mu);
    for (Heap *h = &proc_heap; h; h = h == &proc_heap ? heap_list : h->next, n++) if (n < U32(0)) { if (WOW_ON) P(u32, 1)[n] = wow_ptr32((u64)h); else P(u64, 1)[n] = (u64)h; }
    UNLOCK(tidy_mu);
    return n;
}
F(HeapCreate) { // (cờ, cỡ đầu, cỡ tối đa)
    Heap *h = heap_new(U32(0)); if (!h) return fail(c, E_MEMORY);
    u64 first = arg(c, 1), max = arg(c, 2); if (max) h->max = round_up(max > first ? max : first, PG);
    return (u64)h;
}
F(HeapDestroy) { Heap *h = P(Heap, 0); if (!h || h->magic != HEAP_MAGIC || h == &proc_heap) return fail(c, E_HANDLE); heap_drop(h); return 1; }
// HeapLock: luồng khác vào heap thì đứng chờ. Bình thường chỉ tốn một lượt đọc owner.
static void heap_gate(Heap *h) { if (__builtin_expect(atomic_load_explicit(&h->owner, memory_order_relaxed) != 0, 0) && atomic_load(&h->owner) != self->id) { LOCK(h->user); UNLOCK(h->user); } }
enum { HEAP_HEAD = 4096, HEAP_THROW = 4 };
static bool heap_room(Heap *h, u64 n, u64 had) { // heap cỡ cố định: khối quá lớn (512 KB, x64 gần 1 MB) hay quá trần thì không cấp
    if (n > (WOW_ON ? 0x7FFF8ull : 0xFFFF0ull)) return false;
    n += sizeof(Blk); if (atomic_fetch_add(&h->used, n) + n - had <= h->max - (h->max > HEAP_HEAD ? HEAP_HEAD : 0)) { atomic_fetch_sub(&h->used, had); return true; }
    atomic_fetch_sub(&h->used, n); return false;
}
static __attribute__((noinline)) u64 heap_empty(Cpu *c, u32 flags) { // hết chỗ: HEAP_GENERATE_EXCEPTIONS thì ném STATUS_NO_MEMORY
    if (flags & HEAP_THROW) { extern u64 vg_raise(Cpu *c, u32 code); return vg_raise(c, 0xC0000017u); }
    return fail(c, E_MEMORY);
}
F(HeapAlloc) {
    Heap *h = heap_at(c, 0); const u32 fl = U32(1) | h->flags; heap_gate(h);
    if (__builtin_expect(h->max != 0, 0) && !heap_room(h, arg(c, 2), 0)) return heap_empty(c, fl);
    void *p = heap_alloc(h, arg(c, 2), fl & 8); return p ? (u64)p : heap_empty(c, fl);
}
F(HeapReAlloc) {
    if (!arg(c, 2)) return fail(c, 0);
    Blk *b = blk_of(P(void, 2)); if (!b) return fail(c, E_PARAM);
    Heap *h = heap_at(c, 0); const u32 fl = U32(1) | h->flags; const u64 had = b->size + sizeof(Blk); heap_gate(h);
    if (h->max && !heap_room(h, arg(c, 3), had)) return heap_empty(c, fl);
    void *p = heap_realloc(h, P(void, 2), arg(c, 3), fl & 8, fl & 0x10); if (p) return (u64)p;
    if (h->max) { atomic_fetch_add(&h->used, had); atomic_fetch_sub(&h->used, arg(c, 3) + sizeof(Blk)); }
    return heap_empty(c, fl & 0x10 ? 0 : fl);
}
F(HeapFree) {
    Heap *h = heap_at(c, 0); heap_gate(h); Blk *b = h->max ? blk_of(P(void, 2)) : NULL; const u64 n = b ? b->size + sizeof(Blk) : 0;
    if (!heap_free(h, P(void, 2))) return fail(c, E_PARAM);
    if (n) atomic_fetch_sub(&h->used, n);
    return 1;
}
F(HeapSize) { Blk *b = blk_of(P(void, 2)); if (!b) return failv(c, E_PARAM, ~0ull); return b->size; }
F(HeapValidate) { return !arg(c, 2) || blk_of(P(void, 2)); }
F(HeapCompact) { if (opt_on(OPT_MEM_BACK)) heap_compact(); return 0x100000; }
F(HeapLock) {
    Heap *h = heap_at(c, 0); if (atomic_load(&h->owner) == self->id) { h->depth++; return 1; }
    if (h->flags & 1) return fail(c, E_PARAM); // HEAP_NO_SERIALIZE
    LOCK(h->user); atomic_store(&h->owner, self->id); h->depth = 1; return 1;
}
F(HeapUnlock) {
    Heap *h = heap_at(c, 0); if (atomic_load(&h->owner) != self->id) return fail(c, E_NOTLOCKED);
    if (!--h->depth) { atomic_store(&h->owner, 0); UNLOCK(h->user); }
    return 1;
}
F(HeapWalk) { // PROCESS_HEAP_ENTRY: con trỏ, cỡ, phần đầu, chỉ số vùng, cờ (1: vùng, 4: đang dùng), rồi {đã cam kết, chưa cam kết, khối đầu, khối cuối} nếu là vùng
    Heap *h = heap_at(c, 0); u8 *e = P(u8, 1); u64 at = *(u64 *)e; Blk *b;
    if (!at) {
        memset(e, 0, 40); *(u64 *)e = (u64)h; *(u16 *)(e + 14) = 1; b = heap_next(h, NULL);
        *(u32 *)(e + 16) = SLAB; *(u64 *)(e + 24) = b ? (u64)(b + 1) : (u64)h; *(u64 *)(e + 32) = *(u64 *)(e + 24) + SLAB; return 1;
    }
    if (at == (u64)h) at = 0;
    if (at && !blk_of((void *)at)) return fail(c, E_PARAM);
    if (!(b = heap_next(h, (void *)at))) return fail(c, E_NOMOREITEMS);
    memset(e, 0, 40); *(u64 *)e = (u64)(b + 1); *(u32 *)(e + 8) = (u32)b->size; e[12] = sizeof(Blk); *(u16 *)(e + 14) = 4; return 1;
}
static bool known_heap(Heap *h) {
    if (h == &proc_heap) return true;
    LOCK(tidy_mu);
    Heap *p = heap_list;
    while (p && p != h) p = p->next;
    UNLOCK(tidy_mu);
    return p != NULL;
}
F(HeapSetInformation) {
    if (U32(1) == 1) {
        if (arg(c, 2) || arg(c, 3)) return fail(c, E_PARAM);
        terminate_on_corruption = true;
        return 1;
    }
    if (!known_heap(P(Heap, 0))) return fail(c, E_HANDLE);
    if (U32(1) == 3) { heap_compact(); return 1; }
    if (U32(1) || !arg(c, 2) || arg(c, 3) < 4) return fail(c, E_PARAM);
    // Heap đã chia lớp kích thước, không hỗ trợ đổi sang bộ cấp phát khác.
    if (P(Heap, 0)->flags & 1) return fail(c, E_PARAM);
    return *P(u32, 2) == 2 ? 1 : fail(c, 31);
}
F(HeapQueryInformation) { if (P(u32, 2) && arg(c, 3) >= 4) *P(u32, 2) = 2; if (arg(c, 4)) *P(u64, 4) = 4; return 1; }

// Khối MOVEABLE có handle riêng: một ô nhỏ trong heap, địa chỉ lệch 8 byte nên không lẫn với con trỏ của khối. Con trỏ về handle nằm ngay sau dữ liệu.
typedef struct { u64 at; u16 lock, flags; u32 tag; } Grip; // handle trỏ vào giữa ô, tại lock
enum { G_MOVE = 2, G_DISCARDABLE = 0x100, G_SHARE = 0x2000, G_GONE = 0x4000, GRIP_SEED = 0x50495247 };
static Grip *grip_of(u64 h) { if ((h & 15) != 8 || h < GRAN) return NULL; Grip *g = (Grip *)(h - 8); return blk_of(g) && g->tag == (GRIP_SEED ^ (u32)(h >> 4)) ? g : NULL; }
static u64 *grip_back(Blk *b) { return (u64 *)((u8 *)(b + 1) + round_up(b->size, 8)); }
static Blk *grip_blk(Grip *g) { return g->at ? (Blk *)g->at - 1 : NULL; }
static bool grip_data(Grip *g, u64 n, bool zero, bool stay) { // đặt cỡ dữ liệu, giữ nội dung cũ
    Blk *old = grip_blk(g); const u64 had = old ? old->size : 0; if (n > 1ull << 46) return false;
    void *p = old ? heap_realloc(&proc_heap, old + 1, n + 16, false, stay) : heap_alloc(&proc_heap, n + 16, zero); if (!p) return false;
    Blk *b = (Blk *)p - 1; b->size = n; b->flags = G_MOVE; g->at = (u64)p; g->flags &= (u16)~G_GONE; *grip_back(b) = (u64)g + 8;
    if (zero && old && n > had) memset((u8 *)p + had, 0, n - had);
    return true;
}
void *hglobal_ptr(u64 h); u64 hglobal_size(u64 h); // cho ole32, shell32: dữ liệu đứng sau handle hoặc con trỏ. NULL và ~0 nếu không phải
void *hglobal_ptr(u64 h) { Grip *g = grip_of(h); return g ? (void *)g->at : blk_of((void *)h) ? (void *)h : NULL; }
u64 hglobal_size(u64 h) { Grip *g = grip_of(h); Blk *b = g ? grip_blk(g) : blk_of((void *)h); return b ? b->size : g ? 0 : ~0ull; }
static u64 gl_alloc(Cpu *c, u32 flags, u64 n, bool local) {
    if (flags & ~(local ? 0xF72u : 0x7F72u)) return 0;
    if (!(flags & G_MOVE)) { void *p = heap_alloc(&proc_heap, n || local ? n : 1, flags & 0x40); return p ? (u64)p : fail(c, E_MEMORY); }
    Grip *g = heap_alloc(&proc_heap, sizeof *g, true); if (!g) return fail(c, E_MEMORY);
    const u64 h = (u64)g + 8; g->tag = GRIP_SEED ^ (u32)(h >> 4); g->flags = (u16)((flags & 0xF00 ? G_DISCARDABLE : 0) | (local ? 0 : flags & G_SHARE));
    if (!n) g->flags |= G_GONE;
    else if (!grip_data(g, n, flags & 0x40, false)) { g->tag = 0; heap_free(&proc_heap, g); return fail(c, E_MEMORY); }
    return h;
}
static u64 gl_realloc(Cpu *c, u64 h, u64 n, u32 flags) {
    Grip *g = grip_of(h); Blk *b = blk_of((void *)h);
    if (b && b->flags & G_MOVE && (g = grip_of(*grip_back(b)))) b = NULL;
    if (!g && !b) return fail(c, E_HANDLE);
    if (flags & 0x80) { if (g) g->flags = (u16)((g->flags & ~G_DISCARDABLE) | (flags & 0xF00 ? G_DISCARDABLE : 0)); return h; } // GMEM_MODIFY
    if (!g) { void *q = heap_realloc(&proc_heap, (void *)h, n, flags & 0x40, !(flags & G_MOVE)); return q ? (u64)q : fail(c, E_MEMORY); } // khối cố định chỉ được dời khi có GMEM_MOVEABLE
    if (!n && flags & G_MOVE) { // bỏ nội dung
        if (g->lock) return fail(c, E_PARAM);
        if (g->at) { heap_free(&proc_heap, (void *)g->at); g->at = 0; }
        g->flags |= G_GONE; return (u64)g + 8;
    }
    if (g->lock && !(flags & G_MOVE)) { if (!g->at || blk_room(grip_blk(g)) < n + 16) return fail(c, E_MEMORY); }
    return grip_data(g, n, flags & 0x40, false) ? (u64)g + 8 : fail(c, E_MEMORY);
}
static u64 gl_free(Cpu *c, u64 h) {
    if (!h) return 0;
    Grip *g = grip_of(h); Blk *b = blk_of((void *)h);
    if (b && b->flags & G_MOVE) g = grip_of(*grip_back(b));
    if (!g) return b && heap_free(&proc_heap, (void *)h) ? 0 : failv(c, E_HANDLE, h);
    if (g->at) heap_free(&proc_heap, (void *)g->at);
    g->tag = 0; heap_free(&proc_heap, g); return 0;
}
static u64 gl_lock(Cpu *c, u64 h) {
    Grip *g = grip_of(h); if (!h) return 0;
    if (!g) return blk_of((void *)h) ? h : fail(c, E_HANDLE);
    if (!g->at) return fail(c, 157); // ERROR_DISCARDED
    if (g->lock < 255) __atomic_fetch_add(&g->lock, 1, __ATOMIC_ACQ_REL);
    return g->at;
}
static u64 gl_unlock(Cpu *c, u64 h, bool local) {
    Grip *g = grip_of(h); Blk *b;
    if (!g && (b = blk_of((void *)h)) && b->flags & G_MOVE) g = grip_of(*grip_back(b));
    if (!g) return blk_of((void *)h) ? local ? fail(c, E_NOTLOCKED) : 1 : fail(c, E_HANDLE);
    if (!g->lock) return fail(c, E_NOTLOCKED);
    return __atomic_sub_fetch(&g->lock, 1, __ATOMIC_ACQ_REL) ? 1 : fail(c, 0);
}
static u64 gl_flags(Cpu *c, u64 h, bool local) { Grip *g = grip_of(h); return g ? g->lock | (g->flags & (G_GONE | G_SHARE)) | (g->flags & G_DISCARDABLE ? local ? 0xF00u : 0x100u : 0) : blk_of((void *)h) ? 0 : failv(c, E_HANDLE, 0x8000); }
F(GlobalAlloc) { return gl_alloc(c, U32(0), arg(c, 1), false); }
F(LocalAlloc) { return gl_alloc(c, U32(0), arg(c, 1), true); }
F(GlobalReAlloc) { return gl_realloc(c, arg(c, 0), arg(c, 1), U32(2)); }
F(GlobalFree) { return gl_free(c, arg(c, 0)); }
F(GlobalSize) { const u64 n = hglobal_size(arg(c, 0)); return n != ~0ull ? n : fail(c, E_HANDLE); }
F(GlobalLock) { return gl_lock(c, arg(c, 0)); }
F(GlobalUnlock) { return gl_unlock(c, arg(c, 0), false); }
F(LocalUnlock) { return gl_unlock(c, arg(c, 0), true); }
F(GlobalHandle) { Blk *b = blk_of(P(void, 0)); return b ? b->flags & G_MOVE ? *grip_back(b) : arg(c, 0) : grip_of(arg(c, 0)) ? arg(c, 0) : fail(c, E_HANDLE); }
F(GlobalFlags) { return gl_flags(c, arg(c, 0), false); }
F(LocalFlags) { return gl_flags(c, arg(c, 0), true); }
#define f_LocalReAlloc f_GlobalReAlloc
#define f_LocalFree f_GlobalFree
#define f_LocalSize f_GlobalSize
#define f_LocalLock f_GlobalLock
#define f_LocalHandle f_GlobalHandle

// ======== đường dẫn ========

char vg_root[1024];
static char cur_dir[PMAX]; // kiểu Windows, không có \ ở cuối trừ gốc ổ
MUTEX(cwd_mu);
static bool is_sep(char ch) { return ch == '\\' || ch == '/'; }

static void mkdirs(const char *host) {
    char b[PMAX]; snprintf(b, sizeof b, "%s", host);
    for (char *p = b + 1; *p; p++) if (*p == '/') { *p = 0; mkdir(b, 0777); *p = '/'; }
    mkdir(b, 0777);
}
// Bộ chạy .NET (Wine Mono) dùng chung cho mọi ổ C: VIGIL_MONO là thư mục đã giải nén trên máy. Ổ C chưa có C:\windows\mono\mono-2.0 thì nối tới đó
// thay vì chép 96 MB vào từng ổ. Thư mục thật do người dùng tự đặt thì giữ nguyên; liên kết của bản cũ thì trỏ lại.
static char mono_real[PATH_MAX]; // đích thật của liên kết, để path_win trả về đường dẫn trên ổ C
static bool mono_valid(const char *dir) {
    static const char *const need[] = { "bin/libmono-2.0-x86_64.dll", "bin/libmono-2.0-x86.dll", "lib/mono/4.5/mscorlib.dll", "etc/mono/4.5/machine.config" };
    char b[PMAX]; struct stat st;
    for (size_t i = 0; i < sizeof need / sizeof *need; i++) if (snprintf(b, sizeof b, "%s/%s", dir, need[i]) >= (int)sizeof b || stat(b, &st) || !S_ISREG(st.st_mode)) return false;
    return true;
}
// App giải nén vào "<VIGIL_MONO>.tmp" rồi mới đổi tên, nên còn thư mục đó mà chưa có đích nghĩa là đang giải nén dở
static bool mono_busy(void) {
    const char *e = getenv("VIGIL_MONO"); char b[PMAX]; struct stat st;
    return e && *e && stat(e, &st) && snprintf(b, sizeof b, "%s.tmp", e) < (int)sizeof b && !stat(b, &st);
}
static void mono_link(void) {
    const char *e = getenv("VIGIL_MONO");
    char at[PMAX], tmp[PMAX + 32], want[PATH_MAX], now[PATH_MAX]; struct stat st;
    snprintf(at, sizeof at, "%s/Windows/mono/mono-2.0", vg_root);
    const bool here = !lstat(at, &st);
    if (here && !S_ISLNK(st.st_mode)) return;
    if (e && *e) {
        if (mono_busy()) { } // app đang giải nén: mono_wait nối sau
        else if (!realpath(e, want) || !mono_valid(want)) fprintf(stderr, "vigil: VIGIL_MONO không phải bộ Wine Mono đủ tệp: %s\n", e);
        else if (!here || !realpath(at, now) || strcmp(now, want)) { // đổi tên đè lên để tiến trình khác luôn thấy một liên kết nguyên vẹn
            snprintf(tmp, sizeof tmp, "%s/Windows/mono", vg_root); mkdirs(tmp);
            snprintf(tmp, sizeof tmp, "%s.%d", at, (int)getpid()); unlink(tmp);
            if (symlink(want, tmp) || rename(tmp, at)) { fprintf(stderr, "vigil: không nối được Wine Mono vào ổ C: %s\n", strerror(errno)); unlink(tmp); }
        }
    }
    if (lstat(at, &st) || !S_ISLNK(st.st_mode) || !realpath(at, mono_real)) mono_real[0] = 0;
}
static void stubs_make(void); // nt_core_shell.h
static void root_setup(void) {
    static const char *const dirs[] = { "Windows/System32/drivers/etc", "Windows/System32/wbem", "Windows/SysWOW64", "Windows/Temp", "Windows/Fonts", "Program Files/Common Files", "Program Files (x86)/Common Files", "ProgramData",
        "Users/Public/Documents", "Users/vigil/AppData/Local/Temp", "Users/vigil/AppData/LocalLow", "Users/vigil/AppData/Roaming", "Users/vigil/Documents", "Users/vigil/Desktop",
        "Users/vigil/Downloads", "Users/vigil/Music", "Users/vigil/Pictures", "Users/vigil/Videos", "Users/vigil/Saved Games" };
    if (!vg_root[0]) {
        const char *r = getenv("VIGIL_ROOT"), *h = getenv("HOME");
        if (r && *r) snprintf(vg_root, sizeof vg_root, "%s", r); else snprintf(vg_root, sizeof vg_root, "%s/.vigil/c", h && *h ? h : "/tmp");
    }
    if (vg_root[0] != '/') { char b[1024], cwd[512]; if (getcwd(cwd, sizeof cwd) && snprintf(b, sizeof b, "%s/%.500s", cwd, vg_root) > 0) strcpy(vg_root, b); }
    for (size_t n = strlen(vg_root); n > 1 && vg_root[n - 1] == '/';) vg_root[--n] = 0;
    for (size_t i = 0; i < sizeof dirs / sizeof *dirs; i++) { char b[PMAX]; snprintf(b, sizeof b, "%s/%s", vg_root, dirs[i]); mkdirs(b); }
    // Tệp mặc định của các hàm profile, không ghi đè cấu hình có sẵn.
    char ini[PMAX];
    snprintf(ini, sizeof ini, "%s/Windows/win.ini", vg_root);
    int fd = open(ini, O_CREAT | O_EXCL | O_WRONLY | O_CLOEXEC, 0644);
    if (fd >= 0) close(fd);
    mono_link();
    stubs_make();
}
static const char *root_dir(void) { static pthread_once_t once = PTHREAD_ONCE_INIT; pthread_once(&once, root_setup); return vg_root; }
// Chỉ EXE .NET gọi, khi ổ C chưa có Mono: lần mở app đầu tiên game có thể chạy trước khi giải nén xong
void mono_wait(void) {
    root_dir();
    for (int i = 0; i < 1200 && mono_busy(); i++) nanosleep(&(struct timespec){ .tv_nsec = 100000000 }, NULL);
    mono_link();
}

// Optional guest drive alias for a directory already linked by the user.
// Resolve once per launch. Both cwd and executable must use the same prefix.
static char external_game[PATH_MAX];
static void resolve_external_game(void) {
    const char *enabled = getenv("VIGIL_EXTERNAL_ALIAS");
    if (!enabled || strcmp(enabled, "1")) return;
    char path[PATH_MAX], target[PATH_MAX];
    struct stat st;
    if (snprintf(path, sizeof path, "%s/ExternalGame", root_dir()) >= (int)sizeof path ||
        lstat(path, &st) || !S_ISLNK(st.st_mode) || !realpath(path, target) ||
        strncmp(target, "/storage/", 9) || stat(target, &st) || !S_ISDIR(st.st_mode)) return;
    strcpy(external_game, target);
    log_api("External guest directory mapped to C:/ExternalGame");
}
static bool under(const char *path, const char *dir, size_t *n) { *n = strlen(dir); return *n > 1 && !strncmp(path, dir, *n) && (path[*n] == '/' || !path[*n]); }
void path_win(const char *host, char *out, size_t cap) {
    static char real[PMAX];
    char b[PMAX * 2]; size_t n;
    if (host[0] != '/') { char cwd[PMAX]; if (!getcwd(cwd, sizeof cwd)) strcpy(cwd, "/"); while (host[0] == '.' && host[1] == '/') host += 2; snprintf(b, sizeof b, "%s/%s", strcmp(cwd, "/") ? cwd : "", strcmp(host, ".") ? host : ""); host = b; }
    const char *root = root_dir();
    if (!real[0]) { char t[PATH_MAX]; snprintf(real, sizeof real, "%s", realpath(root, t) ? t : root); }
    if (under(host, root, &n) || under(host, real, &n)) snprintf(out, cap, "C:%s", host[n] ? host + n : "/");
    else if (under(host, mono_real, &n)) snprintf(out, cap, "C:/Windows/mono/mono-2.0%s", host + n);
    else {
        static pthread_once_t once = PTHREAD_ONCE_INIT;
        pthread_once(&once, resolve_external_game);
        if (under(host, external_game, &n)) snprintf(out, cap, "C:/ExternalGame%s", host+n);
        else snprintf(out, cap, "Z:%s", host);
    }
    for (char *p = out; *p; p++) if (*p == '/') *p = '\\';
    n = strlen(out);
    while (n > 3 && out[n - 1] == '\\') out[--n] = 0;
}

void cwd_get(char *out, size_t cap) {
    LOCK(cwd_mu);
    if (!cur_dir[0]) { char h[PMAX]; path_win(getcwd(h, sizeof h) ? h : "/", cur_dir, sizeof cur_dir); }
    snprintf(out, cap, "%s", cur_dir);
    UNLOCK(cwd_mu);
}

enum { DEV_NONE, DEV_NUL, DEV_IN, DEV_OUT };
static bool device_is(const char *p, size_t n, const char *name) { return n == strlen(name) && !cmpin(p, name, n); }
static size_t device_len(const char *p) { size_t n = strlen(p); while (n && (p[n - 1] == ' ' || p[n - 1] == '.')) n--; if (n && p[n - 1] == ':') n--; while (n && p[n - 1] == ' ') n--; return n; }
static int path_device(const char *p) {
    if ((!strncmp(p, "\\\\.\\", 4) || !strncmp(p, "\\\\?\\", 4) || !strncmp(p, "//./", 4))) { p += 4; if (!cmpi(p, "GLOBALROOT\\Device\\Null")) return DEV_NUL; }
    for (const char *q = p; *q; q++) if (is_sep(*q)) p = q + 1;
    size_t n = device_len(p);
    if (device_is(p, n, "NUL")) return DEV_NUL;
    if (device_is(p, n, "CONIN$")) return DEV_IN;
    if (device_is(p, n, "CONOUT$") || device_is(p, n, "CON")) return DEV_OUT;
    return DEV_NONE;
}
// Cổng DOS cũ: Windows 11 chỉ còn giữ chỗ khi cả đường dẫn đúng là tên đó
static bool legacy_device(const char *p) {
    size_t n = device_len(p);
    if (device_is(p, n, "PRN") || device_is(p, n, "AUX")) return true;
    return n == 4 && (!cmpin(p, "COM", 3) || !cmpin(p, "LPT", 3)) && p[3] >= '1' && p[3] <= '9';
}

static bool path_parts(const char *p, char *out, size_t cap, size_t root, bool raw) {
    size_t n = strlen(out);
    if (n > root && out[n - 1] == '\\') out[--n] = 0;
    while (*p) {
        while (is_sep(*p)) p++;
        size_t k = 0; while (p[k] && !is_sep(p[k])) k++;
        const char *s = p; p += k;
        if (!k || (k == 1 && s[0] == '.')) continue;
        if (k == 2 && s[0] == '.' && s[1] == '.') { while (n > root && out[n - 1] != '\\') n--; if (n > root) n--; out[n] = 0; continue; }
        if (!raw && !*p) while (k && (s[k - 1] == '.' || s[k - 1] == ' ')) k--;
        else if (!raw && k > 1 && s[k - 1] == '.' && s[k - 2] != '.') k--;
        if (!k) {
            if (s[0] == ' ' && !*p) return false;
            continue;
        }
        if (n + k + 2 > cap) return false;
        if (out[n - 1] != '\\') out[n++] = '\\';
        memcpy(out + n, s, k); out[n += k] = 0;
    }
    return true;
}

static bool path_extended(const char *p) {
    return is_sep(p[0]) && (is_sep(p[1]) || p[1] == '?') && p[2] == '?' && is_sep(p[3]);
}

// The volume IDs must be identical for drive queries, handles and mapped views.
static const char *drive_device(int d) {
    return d == 'C' ? "\\Device\\HarddiskVolume1" : d == 'Z' ? "\\Device\\HarddiskVolume2" : NULL;
}
static const char *drive_volume(int d) {
    return d == 'C' ? "\\\\?\\Volume{56474c00-0000-0000-0000-000000000043}" :
           d == 'Z' ? "\\\\?\\Volume{56474c00-0000-0000-0000-00000000005a}" : NULL;
}

// Đường dẫn bất kỳ -> dạng đầy đủ "X:\a\b", đã gộp "." và "..", bỏ dấu chấm và dấu cách ở cuối tên
bool path_full(const char *p, char *out, size_t cap) {
    char cwd[PMAX]; bool raw = false;
    if (path_extended(p)) { p += 4; raw = true; }
    else if (!strncmp(p, "\\\\.\\", 4) || !strncmp(p, "//?/", 4)) p += 4;
    if (cap < 4 || !*p || (is_sep(p[0]) && is_sep(p[1]))) return false; // UNC: không có mạng
    if (raw && !strncasecmp(p, "Volume{", 7)) {
        for (const char *d = "CZ"; *d; d++) {
            const char *id = drive_volume(*d) + 4;
            size_t n = strlen(id);
            if (!strncasecmp(p, id, n) && is_sep(p[n])) {
                out[0] = *d; strcpy(out + 1, ":\\");
                return path_parts(p + n, out, cap, 3, true);
            }
        }
        return false;
    }
    // Absolute drive paths never depend on the process CWD. Avoid taking the
    // shared CWD lock and copying the directory on every parallel asset query.
    if (((p[0] | 32) >= 'a' && (p[0] | 32) <= 'z') && p[1] == ':') {
        char d = (char)(p[0] & ~32); p += 2;
        if (!is_sep(*p)) cwd_get(cwd, sizeof cwd);
        if (!is_sep(*p) && cwd[0] == d) snprintf(out, cap, "%s", cwd); else { out[0] = d; strcpy(out + 1, ":\\"); }
    } else {
        cwd_get(cwd, sizeof cwd);
        if (is_sep(p[0])) { out[0] = cwd[0]; strcpy(out + 1, ":\\"); }
        else snprintf(out, cap, "%s", cwd);
    }
    if (!path_parts(p, out, cap, 3, raw)) return false;
    size_t n = strlen(out);
    if (n > 9 && out[n - 6] == ':' && !cmpi(out + n - 5, "$DATA")) out[n - (out[n - 7] == ':' ? 7 : 6)] = 0; // "a::$DATA" là a, "a:b:$DATA" là a:b
    return true;
}

static u64 ts_ns(struct timespec t) { return (u64)t.tv_sec * 1000000000 + (u64)t.tv_nsec; }
#include "nt_core_dir.h"
static bool dir_lookup(const char *dir, const char *name, char *hit, size_t cap) {
    if (opt_on(OPT_IO_DIR)) return dir_find(dir, name, hit, cap) > 0;
    DIR *d = opendir(*dir ? dir : "/"); bool ok = false;
    if (!d) return false;
    for (struct dirent *e; !ok && (e = readdir(d));) if (!cmpi(e->d_name, name)) { snprintf(hit, cap, "%s", e->d_name); ok = true; }
    closedir(d);
    return ok;
}

// Thư mục đi qua được mà không liệt kê được (Android không cho app đọc /storage, /storage/emulated, /data): tìm tên thật trong những đường dẫn đã biết chữ,
// là chỗ của EXE và các điểm gắn ổ. Thiếu bước này thì chương trình trên thẻ nhớ hay ổ USB gõ đường dẫn bằng chữ thường là mất hết tệp.
static bool name_in(const char *path, const char *dir, size_t dn, const char *name, char *hit, size_t cap) {
    if (strncmp(path, dir, dn) || path[dn] != '/') return false;
    char part[NAME_MAX + 1], full[PMAX]; struct stat st; int k = (int)strcspn(path + dn + 1, "/");
    if (!k || k > NAME_MAX) return false;
    snprintf(part, sizeof part, "%.*s", k, path + dn + 1);
    if (cmpi(part, name) || (size_t)snprintf(full, sizeof full, "%s/%s", dir, part) >= sizeof full || lstat(full, &st)) return false;
    return (size_t)snprintf(hit, cap, "%s", part) < cap;
}
static bool dir_known(const char *dir, const char *name, char *hit, size_t cap) {
    DIR *d = opendir(*dir ? dir : "/"); if (d) { closedir(d); return false; } // đọc được thì câu trả lời "không có" đã chắc
    if (errno != EACCES && errno != EPERM) return false;
    char p[PMAX]; size_t dn = strlen(dir); bool ok = false;
    if (main_module && main_module->path[0] == 'Z') { snprintf(p, sizeof p, "%s", main_module->path + 2); for (char *s = p; *s; s++) if (*s == '\\') *s = '/'; ok = name_in(p, dir, dn, name, hit, cap); }
    FILE *f = ok ? NULL : fopen("/proc/self/mounts", "re");
    while (f && !ok && fgets(p, sizeof p, f)) {
        char *at = strchr(p, ' ') ? strchr(p, ' ') + 1 : p, *o = at; at[strcspn(at, " \n")] = 0;
        for (char *s = at; *s; s++) if (s[0] == '\\' && s[1] >= '0' && s[1] <= '3' && s[2] && s[3]) { *o++ = (char)((s[1] - '0') * 64 + (s[2] - '0') * 8 + (s[3] - '0')); s += 3; } else *o++ = *s; // dấu cách ghi là \040
        *o = 0; ok = name_in(at, dir, dn, name, hit, cap);
    }
    if (f) fclose(f);
    return ok;
}

static _Thread_local u64 wow_fs_disabled;

static bool path_component(const char *p, const char *name) {
    size_t n = strlen(name);
    return !cmpin(p, name, n) && (!p[n] || p[n] == '\\');
}

// Chỉ đổi đường dẫn đã chuẩn hóa. Trả true khi có thể tìm bản PE32 cũ.
static bool wow_redirect(char *f) {
    if (cmpin(f, "C:\\Windows\\", 11)) return false;
    char *p = f + 11;
    if (path_component(p, "Sysnative")) {
        memcpy(p, "System32", 8);
        memmove(p + 8, p + 9, strlen(p + 9) + 1);
        return false;
    }
    if (wow_fs_disabled) return false;
    if (!cmpi(p, "regedit.exe")) {
        strcpy(p, "SysWOW64\\regedit.exe");
        return true;
    }
    if (!path_component(p, "System32")) return false;
    if (p[8]) {
        static const char *const skip[] = { "catroot", "catroot2", "driverstore", "drivers\\etc", "logfiles", "spool" };
        for (size_t i = 0; i < sizeof skip / sizeof *skip; i++)
            if (path_component(p + 9, skip[i])) return false;
    }
    memcpy(p, "SysWOW64", 8);
    return p[8] != 0;
}

// Chỉ ghép chữ, chưa hỏi đĩa. f: dạng Windows đầy đủ (PMAX byte); trả về độ dài phần gốc trong out, -1 nếu hỏng
static int path_plain(const char *win, char *f, char *out, size_t cap, bool redirect, bool *legacy) {
    if (!path_full(win, f, PMAX)) { errno = ENOENT; return -1; }
    if (WOW_ON && redirect) {
        bool mapped = wow_redirect(f);
        if (legacy) *legacy = mapped;
    }
    const char *root = f[0] == 'C' ? root_dir() : f[0] == 'Z' ? "" : NULL;
    if (!root) { errno = ENOTDIR; return -1; }
    size_t base = strlen(root);
    if (base + strlen(f) + 1 > cap) { errno = ENAMETOOLONG; return -1; }
    memcpy(out, root, base); strcpy(out + base, f + 2);
    for (char *p = out + base; *p; p++) if (*p == '\\') *p = '/';
    if (!f[3] && base) out[base] = 0;
    return (int)base;
}
static void drop_last(char *p) { char *s = strrchr(p, '/'); if (s) *s = 0; }
static bool path_resolve(const char *win, char *out, size_t cap, bool redirect, bool *legacy) {
    char f[PMAX], typed[PMAX]; struct stat st;
    int dev = path_device(win), base;
    if (dev) { snprintf(out, cap, "%s", dev == DEV_NUL ? "/dev/null" : dev == DEV_IN ? "/proc/self/fd/0" : "/proc/self/fd/1"); return true; }
    if ((base = path_plain(win, f, out, cap, redirect, legacy)) < 0) return false;
    if (!f[3] || !lstat(out, &st)) return true;
    size_t n = (size_t)base; bool quick = opt_on(OPT_IO_DIR) && strlen(out) < sizeof typed;
    if (quick) { // thư mục chứa nó đã từng được dò: khỏi đi lại từng nấc
        char real[PMAX], hit[NAME_MAX + 1]; const char *name = strrchr(f, '\\') + 1;
        strcpy(typed, out); drop_last(typed);
        if (!lstat(typed, &st)) strcpy(real, typed); else if (!dir_map_get(typed, real, sizeof real)) *real = 0;
        int r = *real || !*typed ? dir_find(real, name, hit, sizeof hit) : -1;
        if (r >= 0) { if ((size_t)snprintf(out, cap, "%s/%s", real, r ? hit : name) < cap) return true; errno = ENAMETOOLONG; return false; }
    }
    // không khớp nguyên văn: dò từng tên
    for (char *s = f + 2; *s == '\\';) {
        char *name = s + 1, hit[NAME_MAX + 1]; size_t k = strcspn(name, "\\"); char end = name[k];
        name[k] = 0; out[n] = 0;
        char probe[PMAX];
        snprintf(probe, sizeof probe, "%.*s/%s", (int)n, out, name);
        if (lstat(probe, &st)) {
            if (!dir_lookup(out, name, hit, sizeof hit) && !dir_known(out, name, hit, sizeof hit)) { // từ đây trở đi chưa có trên đĩa: giữ nguyên chữ
                if (quick && !end) dir_map_put(typed, out);
                name[k] = end; snprintf(out + n, cap - n, "%s", s);
                for (char *p = out + n; *p; p++) if (*p == '\\') *p = '/';
                return true;
            }
            name = hit;
        }
        if (quick && !end) dir_map_put(typed, out);
        n += (size_t)snprintf(out + n, cap - n, "/%s", name);
        if (n >= cap) { errno = ENAMETOOLONG; return false; }
        s += k + 1; *s = end;
    }
    return true;
}

bool path_host(const char *win, char *out, size_t cap) {
    return path_resolve(win, out, cap, true, NULL);
}

// Không dùng đường dự phòng cho thao tác có thể sửa hoặc xóa tệp.
bool path_host_read(const char *win, char *out, size_t cap) {
    bool legacy = false;
    if (!path_resolve(win, out, cap, true, &legacy)) return false;
    struct stat st;
    if (legacy && lstat(out, &st) && errno == ENOENT) {
        char old[PMAX];
        if (path_resolve(win, old, sizeof old, false, NULL) && strlen(old) < cap &&
            !stat(old, &st) && S_ISREG(st.st_mode)) {
            u8 dos[64], pe[26];
            int fd = open(old, O_RDONLY | O_CLOEXEC | O_NONBLOCK);
            if (fd >= 0) {
                if (pread(fd, dos, 64, 0) == 64 && !memcmp(dos, "MZ", 2)) {
                    u32 off;
                    memcpy(&off, dos + 60, sizeof off);
                    if (off >= 64 && pread(fd, pe, 26, off) == 26 &&
                        !memcmp(pe, "PE\0\0\x4c\x01", 6) && pe[24] == 11 && pe[25] == 1)
                        strcpy(out, old);
                }
                close(fd);
            }
        }
    }
    return true;
}

// Lỗi sau một thao tác tệp: Windows tách "không có tệp" và "không có thư mục cha"
static u32 path_err(const char *host) {
    int e = errno;
    if (e == ENOENT) {
        char b[PMAX]; struct stat st; snprintf(b, sizeof b, "%s", host);
        char *s = strrchr(b, '/');
        if (s && s != b) { *s = 0; if (stat(b, &st) || !S_ISDIR(st.st_mode)) return E_NOPATH; }
    }
    return errno_to_win(e);
}
static bool host_mode(Cpu *c, const char *win, char *out, bool read_only) { // PMAX byte
    if (!win || !*win) { set_err(c, E_NOPATH); return false; }
    if (!(read_only && WOW_ON ? path_host_read : path_host)(win, out, PMAX)) { set_err(c, errno == ENAMETOOLONG ? E_TOOLONG : E_NOPATH); return false; }
    return true;
}
static bool host_of(Cpu *c, const char *win, char *out) { return host_mode(c, win, out, false); }
static bool bad_name(const char *p) {
    if (path_extended(p)) { // không gộp "." và "..", không nhận dấu / : với NTFS đó là tên sai
        p += 4; if (strchr(p, '/')) return true;
        for (const char *q = p; (q = strstr(q, "\\.")); q += 2) if (!q[2] || q[2] == '\\' || (q[2] == '.' && (!q[3] || q[3] == '\\'))) return true;
    }
    const char *leaf = p;
    for (const char *q = p; *q; q++) { if ((u8)*q < 32 || strchr("*?\"<>|", *q)) return true; if (is_sep(*q)) leaf = q + 1; }
    if (leaf == p && p[0] && p[1] == ':') { if (!strchr("CcZz", p[0])) return false; leaf += 2; }
    const char *a = strchr(leaf, ':'), *b = a ? strchr(a + 1, ':') : NULL; // tên:dòng:loại
    return b && cmpi(b + 1, "$DATA");
}

AW(GetFullPathName) {
    STR(p, 0); char f[PMAX]; u32 cap = U32(1);
    if (!p || !*p) return fail(c, E_NAME);
    const char *leaf = p;
    for (const char *q = p; *q; q++) if (is_sep(*q)) leaf = q + 1;
    size_t len = strlen(leaf);
    while (len && (leaf[len - 1] == ' ' || leaf[len - 1] == '.')) len--;
    if (len && leaf[len - 1] == ':') len--;
    bool device = (len == 3 && !cmpin(leaf, "nul", 3)) || (leaf == p && path_device(p));
    // Windows đo tên tuyệt đối trước khi rút gọn các thành phần.
    if (w && !device && ((p[1] == ':' && is_sep(p[2])) || (is_sep(p[0]) && is_sep(p[1])))) {
        size_t raw = wlen(P(u16, 0));
        if (cap <= raw) return raw + 1;
    }
    if (!device && legacy_device(p)) { device = true; leaf = p; len = device_len(p); }
    size_t unc = 0; const bool drive = p[0] && p[1] == ':';
    if (device) {
        snprintf(f, sizeof f, "\\\\.\\%.*s", (int)len, leaf);
    } else if (is_sep(p[0]) && is_sep(p[1])) {
        // Không lùi qua tên máy và thư mục chia sẻ, hoặc qua ổ sau tiền tố thiết bị.
        size_t n = 2;
        for (int i = 0; i < 2 && p[n] && p[2] != '.'; i++) { // "\\\\.\\": gốc chỉ là chính tiền tố
            while (is_sep(p[n])) n++;
            while (p[n] && !is_sep(p[n])) n++;
        }
        if (n >= sizeof f - 1) return fail(c, E_NAME);
        for (size_t i = 0; i < n; i++) f[i] = is_sep(p[i]) ? '\\' : p[i];
        f[n] = 0; if (p[2] == '.' && is_sep(p[3])) { n = 4; strcpy(f, "\\\\.\\"); }
        if (!path_parts(p + n, f, sizeof f - 1, p[2] == '.' ? n - 1 : n, false)) return fail(c, E_NAME);
        if (p[2] != '.' && p[2] != '?') unc = n;
    } else if (is_sep(p[0]) && p[1] == '?') { // "\\??\\" chỉ có nghĩa với ntdll: Win32 coi là đường dẫn từ gốc ổ hiện tại
        cwd_get(f, sizeof f); f[2] = '\\'; f[3] = 0; if (!path_parts(p, f, sizeof f - 1, 3, false)) return fail(c, E_NAME);
    } else if (drive && !isalpha((u8)p[0])) {
        snprintf(f, sizeof f, "%c:\\", p[0]); if (!path_parts(p + 2, f, sizeof f - 1, 3, false)) return fail(c, E_NAME);
    } else if (!path_full(p, f, sizeof f - 1)) return fail(c, E_NAME);
    if (drive && !device && f[1] == ':') f[0] = p[0]; // giữ chữ ổ như chương trình gõ
    const char *last = p; for (const char *q = p; *q; q++) if (is_sep(*q) || (q == p + 1 && *q == ':')) last = q + 1;
    const bool hollow = *last && strspn(last, ". ") == strlen(last) && strcmp(last, ".") && strcmp(last, ".."); // tên cuối chỉ toàn chấm và cách: mất tên, còn dấu ngăn cuối
    if (!device && (is_sep(p[strlen(p) - 1]) || hollow) && f[strlen(f) - 1] != '\\') strcat(f, "\\");
    u32 r = str_out(P(void, 2), cap, f, w);
    if (P(u64, 3) && r < cap) {
        char *s = strrchr(f, '\\'); u64 at = 0;
        if (!device && s && s[1] && !(unc && strlen(f) <= unc)) { *s = 0; size_t k = w ? a2w(f, -1, NULL, 0) : strlen(f); at = arg(c, 2) + (k + 1) * (w ? 2 : 1); }
        *P(u64, 3) = at;
    }
    return r;
}
static u64 real_name(Cpu *c, bool w) { // GetLongPathName và GetShortPathName: không có tên 8.3, chỉ sửa hoa thường cho đúng
    STR(p, 0); char h[PMAX], f[PMAX]; struct stat st;
    if (!host_of(c, p, h)) return 0;
    if (stat(h, &st)) return fail(c, path_err(h));
    path_win(h, f, sizeof f);
    if (!(is_sep(p[0]) || (p[0] && p[1] == ':'))) snprintf(f, sizeof f, "%s", p); // tương đối vào thì tương đối ra
    return str_out(P(void, 1), U32(2), f, w);
}
AW(GetLongPathName) { return real_name(c, w); }
AW(GetShortPathName) { return real_name(c, w); }
u32 cwd_set(const char *p) {
    char h[PMAX], f[PMAX]; struct stat st;
    if (!p || !*p || !path_host(p, h, sizeof h) || !path_full(p, f, sizeof f)) return E_NOPATH;
    if (stat(h, &st)) return path_err(h);
    if (!S_ISDIR(st.st_mode)) return E_NOTADIR;
    if (a2w(f, -1, NULL, 0) > 259) return E_TOOLONG; // thư mục hiện tại không quá MAX_PATH - 2 chữ, chừa chỗ cho '\\' cuối
    if (chdir(h)) return errno_to_win(errno);
    LOCK(cwd_mu); snprintf(cur_dir, sizeof cur_dir, "%s", f); UNLOCK(cwd_mu);
    extern void peb_cwd(void);
    peb_cwd();
    return 0;
}
AW(GetCurrentDirectory) { char d[PMAX]; cwd_get(d, sizeof d); return str_out(P(void, 1), U32(0), d, w); }
AW(SetCurrentDirectory) { STR(p, 0); u32 e = p && !*p ? E_NAME : cwd_set(p); return e ? fail(c, e) : 1; }

// ======== giờ ========

#define EPOCH_1601 11644473600ull
static u64 ts_ft(struct timespec t) { return ((u64)t.tv_sec + EPOCH_1601) * 10000000 + (u64)t.tv_nsec / 100; }
static struct timespec ft_ts(u64 v) { return (struct timespec){ .tv_sec = (time_t)(v / 10000000) - (time_t)EPOCH_1601, .tv_nsec = (long)(v % 10000000) * 100 }; }
static u64 now_ft(void) { struct timespec t; clock_gettime(CLOCK_REALTIME, &t); return ts_ft(t); }
static i64 mono_ns(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (i64)t.tv_sec * 1000000000 + t.tv_nsec; }
static u64 since_boot(int clock) { struct timespec t; clock_gettime(clock, &t); return (u64)t.tv_sec * 10000000 + (u64)t.tv_nsec / 100; }
#define mono_100ns() since_boot(CLOCK_MONOTONIC)
#define tick_100ns() since_boot(CLOCK_BOOTTIME) // cùng đồng hồ với trang KUSER_SHARED_DATA: tính cả lúc máy ngủ

// ======== tệp ========

enum { FT_DISK = 1, FT_CHAR = 2, FT_PIPE = 3 };
enum { A_READ = 1, A_WRITE = 2, A_APPEND = 4, A_EXEC = 0x20, A_DELETE = 0x10000 };
// nt_net.c có thể chưa được ghép vào: khi đó handle socket không tồn tại
extern __typeof__(socket_file_io) socket_file_io __attribute__((weak));
extern __typeof__(socket_bind_port) socket_bind_port __attribute__((weak));
static File files = { .next = &files, .prev = &files };
MUTEX(file_mu);

typedef struct Packet { struct Packet *next; u64 key, ov, status; u32 bytes; } Packet;
struct Port { Obj o; pthread_mutex_t mu; pthread_cond_t cv; Packet *head, **tail, *spare; unsigned cached; bool closed; Obj *alert; };
Obj *event_new(bool manual, bool set);
void completion_event_set(Obj *o);
// Transfer this generation to the poster before waking guest threads.
static void port_unlock_notify(Port *p) {
    Obj *alert = p->alert;
    p->alert = NULL;
    UNLOCK(p->mu);
    if (alert) { completion_event_set(alert); obj_put(alert); }
}
static void port_abandon(Obj *o) {
    Port *p = (Port *)o;
    LOCK(p->mu);
    p->closed=true;
    pthread_cond_broadcast(&p->cv);
    port_unlock_notify(p);
}

typedef struct {
    File f;
    union { u64 next; i64 pipe_pos; }; // Ống không dùng đọc trước.
    u64 done, win;
    u8 run, jumps;
    bool random, pend, gone, meta, hold; // meta: có FileMeta. hold: giờ sửa bị giữ (SetFileTime với -1). Còn lại: nt_core_fsmeta.h
    bool mapped, limited;        // limited: có handle ít quyền hơn chính tệp, phải xét quyền của handle
    struct timespec held;
    u64 reserve;                 // dung lượng chương trình xin cấp trước
} FileX;
#include "nt_core_fsmeta.h"

static void names_free(char **v, int n) { for (int i = 0; i < n; i++) free(v[i]); free(v); }
static void watch_file_gone(File *f); static int watch_cancel(File *f, u64 ov); static bool ex_finish(u64 ov, u32 err, u32 n); // nt_core_ext.h
static int lock_cancel(File *f, u64 ov);
static int host_remove(const char *host, const struct stat *st);
static void lock_wake(void);
static void file_destroy(Obj *o) {
    File *f = (File *)o;
    LOCK(file_mu); f->next->prev = f->prev; f->prev->next = f->next;
    if ((f->del || ((FileX *)f)->pend) && f->host) {
        struct stat st = { .st_dev = f->dev, .st_ino = f->ino }, now;
        if (open_any(&st)) { if (f->del) pend_all(&st, true); } // còn người mở: tên bị khóa tới khi họ đóng
        else if (!lstat(f->host, &now) && same_file(f, &now)) host_remove(f->host, &now);
    }
    pend_set(f, false); UNLOCK(file_mu);
    if (f->pipe) pipe_destroy(f->pipe);
    if (f->ops && f->ops->close) f->ops->close(f);
    if (f->dir) watch_file_gone(f);
    if (((FileX *)f)->mapped) share_drop(f->fd); // section còn giữ bản sao của fd, quyền chia sẻ thì hết cùng handle
    if (f->own && f->fd >= 0) close(f->fd);
    if (f->locks) { for (Range *r = f->locks, *n; r; r = n) { n = r->next; free(r); atomic_fetch_sub(&range_n, 1); } lock_wake(); }
    names_free(f->names, f->name_n);
    if (f->port) obj_put(&f->port->o);
    free(f->host); free(f);
}
static File *file_new_st(int fd, u32 access, bool own, const char *host, struct stat st) { // đang giữ file_mu
    File *f = calloc(1, sizeof(FileX));
    obj_init(&f->o, OBJ_FILE, file_destroy);
    f->fd = fd; f->access = access; f->share = 7; f->own = own; f->dev = st.st_dev; f->ino = st.st_ino; f->dir = S_ISDIR(st.st_mode);
    f->type = S_ISREG(st.st_mode) || S_ISDIR(st.st_mode) || S_ISBLK(st.st_mode) ? FT_DISK : S_ISCHR(st.st_mode) ? FT_CHAR : FT_PIPE;
    f->host = host ? strdup(host) : NULL;
    f->next = files.next; f->prev = &files; f->next->prev = f; files.next = f;
    return f;
}
static File *file_new(int fd, u32 access, bool own, const char *host) { struct stat st = { 0 }; fstat(fd, &st); return file_new_st(fd, access, own, host, st); }
u64 handle_from_fd(int fd, u32 access, bool own) {
    if (access & 0x80000000u) access |= A_READ;
    if (access & 0x50000000u) access |= A_WRITE;
    LOCK(file_mu); File *f = file_new(fd, access, own, NULL); UNLOCK(file_mu);
    u64 h = handle_new(&f->o);
    if (!h) obj_put(&f->o);
    return h;
}
Obj *file_obj(int fd, u32 access, u32 flags, Pipe *pipe, const char *host) {
    if (access & 0x80000000u) access |= A_READ;
    if (access & 0x50000000u) access |= A_WRITE;
    LOCK(file_mu); File *f = file_new(fd, access, true, host); f->flags = flags; f->pipe = pipe; if (pipe) f->type = FT_PIPE; UNLOCK(file_mu);
    return &f->o;
}
u64 file_wrap(int fd, u32 access, u32 flags, Pipe *pipe) { Obj *o = file_obj(fd, access, flags, pipe, NULL); u64 h = handle_new(o); if (!h) obj_put(o); return h; }
static File *file_get(Cpu *c, u64 h, u32 need) {
    File *f = (File *)handle_get(h, OBJ_FILE);
    if (f && need && !(f->access & need)) { obj_put(&f->o); set_err(c, E_ACCESS); return NULL; }
    return f;
}
int handle_fd(u64 h) { File *f = (File *)handle_get(h, OBJ_FILE); int fd = f ? f->fd : -1; if (f) obj_put(&f->o); return fd; }

// Đọc trước. Ba lần đọc nối tiếp nhau là đủ để đoán lần sau: xin máy nạp sẵn một cửa sổ lớn dần, tới 4 MB. Nhảy nhiều trong tệp lớn thì
// bảo máy đừng đọc thêm quanh chỗ nhảy. at < 0: chương trình đọc theo con trỏ tệp.
static void ahead_seek(File *f) { FileX *x = (FileX *)f; x->run = 0; if (x->jumps < 255) x->jumps++; }
static void ahead_read(File *f, i64 at, u64 n) {
    FileX *x = (FileX *)f; struct stat st;
    if (at >= 0) { if ((u64)at != x->next) ahead_seek(f); } else if (x->run == 2) { i64 p = lseek(f->fd, 0, SEEK_CUR); if (p < 0) return; x->next = (u64)p - n; }
    if (at >= 0) x->next = (u64)at + n; else x->next += n;
    if (x->run < 3 && ++x->run < 3) {
        if (x->jumps == 8 && !x->random && !fstat(f->fd, &st) && st.st_size > 64 << 20) { posix_fadvise(f->fd, 0, 0, POSIX_FADV_RANDOM); x->random = true; }
        return;
    }
    if (x->random) { posix_fadvise(f->fd, 0, 0, POSIX_FADV_NORMAL); x->random = false; }
    x->jumps = 0;
    if (x->done < x->next || x->done > x->next + (16 << 20)) { x->done = x->next; x->win = 256 << 10; }
    if (x->next + x->win / 2 < x->done) return;
    if (!posix_fadvise(f->fd, (off_t)x->done, (off_t)x->win, POSIX_FADV_WILLNEED)) opt_count(OPT_IO_AHEAD, x->win);
    x->done += x->win; if (x->win < 4 << 20) x->win *= 2;
}

bool pe_file_mapped(dev_t dev, ino_t ino); // pe.c: tệp đang được bộ nạp giữ (EXE, DLL, DLL mở kiểu dữ liệu)
static bool share_ok(const struct stat *st, u32 access, u32 share) { // đang giữ file_mu
    if (access & (A_WRITE | A_APPEND) && pe_file_mapped(st->st_dev, st->st_ino)) return false;
    for (File *g = files.next; g != &files; g = g->next) {
        if (!g->host || g->ino != st->st_ino || g->dev != st->st_dev) continue;
        const struct { u32 a, s; } k[] = { { A_READ | A_EXEC, 1 }, { A_WRITE | A_APPEND, 2 }, { A_DELETE, 4 } };
        bool data = access & (A_READ | A_EXEC | A_WRITE | A_APPEND | A_DELETE), gdata = g->access & (A_READ | A_EXEC | A_WRITE | A_APPEND | A_DELETE);
        for (int i = 0; i < 3; i++) if (((access & k[i].a) && gdata && !(g->share & k[i].s)) || ((g->access & k[i].a) && data && !(share & k[i].s))) return false;
    }
    return true;
}

extern u64 nhan2_device_open(const char *name, u32 access, u32 *err) __attribute__((weak)); // nt_them_nhan2.c: \\.\PhysicalDriveN, \\.\C:, \\.\CdRom0
int console_fd(bool in); // fd mới của console đang gắn, -1 nếu không có
static u64 console_handle(int fd, u32 access, bool in);
static u64 file_open_impl(Cpu *c, const char *name, u32 access, u32 share, u32 disp, u32 flags);
static void hyp_file_event(const char *path, const char *op, u32 disp, u32 error) {
    if (!path || !main_module || strcasecmp(main_module->name, "hyp.exe")) return;
    const char *flag = getenv("VIGIL_HISTORY");
    if (!flag || *flag != '1') return;
    const char *leaf = path;
    for (const char *p = path; *p; p++) if (*p == '/' || *p == '\\') leaf = p + 1;
    static const char *const names[] = {"gamedata.dat", "gamedata.dat.crc", "appstore.dat",
        "usersettings.dat", "GenshinImpact.exe", "config.ini", "Genshin Impact game"};
    static _Atomic u32 hits[sizeof names / sizeof *names];
    for (unsigned i = 0; i < sizeof names / sizeof *names; i++) if (!strcasecmp(leaf, names[i])) {
        if (atomic_fetch_add_explicit(&hits[i], 1, memory_order_relaxed) < 32)
            fprintf(stderr, "[R1824] op=%s file=%s disposition=%u error=%u\n", op, names[i], disp, error);
        return;
    }
}
static u64 file_open(Cpu *c, const char *name, u32 access, u32 share, u32 disp, u32 flags) {
    u64 h = file_open_impl(c, name, access, share, disp, flags);
    if (opt_on(OPT_API_ERRORS) && name) {
        // Count only the documented log basename. No paths or payloads leave here.
        const char *leaf = name;
        for (const char *p = name; *p; ++p) if (is_sep(*p)) leaf = p + 1;
        if (!strcasecmp(leaf, "output_log.txt")) {
            u32 error = h == BAD_HANDLE ? get_err(c) : 0;
            api_stage(QA_LOG_OPEN);
            api_stage(h != BAD_HANDLE ? QA_LOG_OPEN_OK :
                      error == 2 || error == 3 ? QA_LOG_MISSING :
                      error == 5 ? QA_LOG_ACCESS : error == 32 ? QA_LOG_SHARING : QA_LOG_OTHER);
        }
    }
    hyp_file_event(name, "open", disp, h == BAD_HANDLE ? get_err(c) : 0);
    return h;
}
static u64 file_open_impl(Cpu *c, const char *name, u32 access, u32 share, u32 disp, u32 flags) {
    char h[PMAX]; struct stat st; const char *pipe; bool ex = true;
    if (!name || !*name) return failv(c, E_NOPATH, BAD_HANDLE);
    if ((pipe = pipe_name(name))) return pipe_open(c, pipe, access, flags);
    const bool maximum = access & 0x02000000 && !(access & 0x50000000);
    if (access & 0x12000000) access |= 0x1F01FF; // GENERIC_ALL, MAXIMUM_ALLOWED
    if (access & 0x80000000) access |= 0x120089;
    if (access & 0x40000000) access |= 0x120116;
    if (access & 0x20000000) access |= 0x1200A0;
    int dev = path_device(name);
    if (dev) {
        int fd = dev == DEV_NUL ? open("/dev/null", O_RDWR | O_CLOEXEC) : console_fd(dev == DEV_IN);
        if (fd < 0) return failv(c, E_NOFILE, BAD_HANDLE);
        u64 r = dev == DEV_NUL ? handle_from_fd(fd, access, true) : console_handle(fd, access, dev == DEV_IN); set_err(c, 0); return r;
    }
    if (share & ~7u) return failv(c, E_PARAM, BAD_HANDLE);
    if (nhan2_device_open && (!strncmp(name, "\\\\.\\", 4) || !strncmp(name, "\\\\?\\", 4))) {
        u32 e = 0; u64 h2 = nhan2_device_open(name, access, &e); if (e) return failv(c, e, BAD_HANDLE);
        if (h2) { File *d = (File *)handle_get(h2, OBJ_FILE); if (d) { d->flags = flags; d->share = share; obj_put(&d->o); } set_err(c, 0); return h2; }
    }
    if (disp < 1 || disp > 5) return failv(c, E_PARAM, BAD_HANDLE);
    if (bad_name(name)) return failv(c, E_NAME, BAD_HANDLE);
    if (legacy_device(name) || (!strncmp(name, "\\\\.\\", 4) && !strchr(name + 4, ':'))) return failv(c, E_NOFILE, BAD_HANDLE);
    if (flags & 0x20000000 && (access & (A_APPEND | A_WRITE)) == A_APPEND) return failv(c, E_PARAM, BAD_HANDLE); // ghi nối đuôi không giữ được thẳng hàng
    if (flags & 0x04000000) access |= A_DELETE;
    const bool tail = is_sep(name[strlen(name) - 1]);
    bool rd = access & (A_READ | A_EXEC), wr = access & A_WRITE, ap = access & A_APPEND;
    u32 err = 0; File *f = NULL; int fd = -1;
    if (disp == 3 && opt_on(OPT_IO_DIR)) { // mở tệp đã có, gõ đúng tên: mở luôn rồi mới xem nó là gì, bớt hai lời gọi hệ thống
        char full[PMAX];
        if (path_plain(name, full, h, sizeof h, true, NULL) >= 0 && (fd = open(h, O_CLOEXEC | O_NOCTTY | O_NONBLOCK | (ap && !wr ? O_APPEND : 0) | (wr || ap ? O_RDWR : O_RDONLY))) >= 0) {
            if (!fstat(fd, &st) && S_ISREG(st.st_mode) && !tail && (!(wr || ap || flags & 0x04000000) || st.st_mode & 0222)) {
                LOCK(file_mu);
                if (pending_at(&st)) err = E_ACCESS;
                else if (!share_ok(&st, access, share) || !share_take(fd, access, share)) err = E_SHARING;
                else { f = file_new_st(fd, access, true, h, st); f->share = share; f->flags = flags; f->del = flags & 0x04000000; ((FileX *)f)->meta = st.st_mode & S_ISVTX; }
                UNLOCK(file_mu);
                if (err) { close(fd); return failv(c, err, BAD_HANDLE); }
                goto opened;
            }
            close(fd); fd = -1;
        }
    }
    if (!host_mode(c, name, h, disp == 3 && !wr && !ap && !(access & (A_DELETE | 0x110)) && !(flags & 0x04000000))) {
        if (get_err(c) == E_NOPATH) history_missing(name, E_NOPATH, disp, "resolve");
        return BAD_HANDLE;
    }
    const u32 keep_attr = (flags & FA_SET) | FA_ARCHIVE;
    LOCK(file_mu);
    ex = !stat(h, &st);
    if (ex && maximum && S_ISREG(st.st_mode) && !(st.st_mode & 0222)) { access &= ~(u32)(A_WRITE | A_APPEND); wr = ap = false; } // xin quyền tối đa: tệp chỉ đọc cho mọi thứ trừ ghi
    if (!ex) { u32 e = path_err(h); if (disp == 3 || disp == 5 || e != E_NOFILE) err = e; else if (tail) err = E_NOTADIR; else if (pending_parent(h)) err = E_ACCESS; }
    else if (pending_at(&st)) err = E_ACCESS;
    else if (disp == 1) err = S_ISDIR(st.st_mode) && !(flags & 0x02000000) ? E_ACCESS : E_FILEEXISTS;
    else if (S_ISDIR(st.st_mode)) { if (!(flags & 0x02000000) || disp == 2 || disp == 5) err = tail ? E_NOPATH : E_ACCESS; }
    else if (tail) err = E_NOTADIR;
    else if ((wr || ap || disp == 2 || flags & 0x04000000) && !(st.st_mode & 0222)) err = E_ACCESS;
    else if (disp == 2 && st.st_mode & S_ISVTX) { FileMeta m; meta_read(h, -1, &st, &m); if (m.attr & (FA_HIDDEN | FA_SYSTEM) & ~flags) err = E_ACCESS; } // phải nhắc lại HIDDEN, SYSTEM mới được ghi đè
    if (!err && disp == 5 && !wr) err = E_PARAM;
    if (!err && ex && !share_ok(&st, access | (disp == 2 ? A_WRITE : 0), share)) err = E_SHARING;
    if (!err && !ex && stream_sep(h) && !stream_base(h)) err = path_err(h);
    if (!err) {
        if (ex && S_ISDIR(st.st_mode)) fd = open(h, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        else {
            int o = O_CLOEXEC | O_NOCTTY | (disp == 1 ? O_CREAT | O_EXCL : disp == 2 || disp == 4 ? O_CREAT : 0) | (ap && !wr ? O_APPEND : 0);
            // mở cả đọc lẫn ghi khi được: khóa vùng kiểu chia sẻ cần quyền đọc
            bool want = wr || ap || disp == 2;
            fd = open(h, o | (want ? O_RDWR : O_RDONLY), 0666);
            if (fd < 0 && errno == EACCES && want && !rd) fd = open(h, o | O_WRONLY, 0666);
            if (fd < 0 && errno == EACCES && !want && !rd) fd = open(h, O_PATH | O_CLOEXEC);
        }
        if (fd < 0) err = path_err(h);
        else if (!share_take(fd, access | (disp == 2 ? A_WRITE : 0), share)) err = E_SHARING;
        else if (ex && (disp == 2 || disp == 5)) { // chỉ cắt khi đã chắc không ai cấm
            if (map_holds(st.st_dev, st.st_ino, 0)) err = 1224;
            else if (ftruncate(fd, 0)) err = errno_to_win(errno);
            else if (disp == 2 && (st.st_mode & S_ISVTX || keep_attr != FA_ARCHIVE)) attr_store(h, fd, &st, keep_attr);
        }
        if (err && fd >= 0) close(fd);
        if (!err) {
            if (!ex && keep_attr != FA_ARCHIVE && !fstat(fd, &st)) attr_store(h, fd, &st, keep_attr);
            f = file_new(fd, access, true, h);
            f->share = share; f->flags = flags; f->del = flags & 0x04000000; ((FileX *)f)->meta = ((!ex || disp == 2) && keep_attr != FA_ARCHIVE) || (ex && st.st_mode & S_ISVTX);
        }
    }
    UNLOCK(file_mu);
    log_api("CreateFile %s -> %s = %u", name, h, err);
    if (err == E_NOPATH)
        history_missing(name, err, disp, !ex ? "lookup" : S_ISDIR(st.st_mode) ? "directory" : "open");
    if (err) return failv(c, err, BAD_HANDLE);
opened:;
    if (f->type == FT_DISK && !f->dir && opt_on(OPT_IO_AHEAD)) { // chương trình tự nói trước cách đọc
        if (flags & 0x08000000) ((FileX *)f)->run = 2;
        else if (flags & 0x10000000) { posix_fadvise(f->fd, 0, 0, POSIX_FADV_RANDOM); ((FileX *)f)->random = true; }
    }
    // Keep the expanded file rights in the handle table for NtQueryObject
    // and DUPLICATE_SAME_ACCESS, including implicit CreateFile rights.
    u32 granted = (access & 0x001f01ffu) | 0x00100080u;
    u64 r = handle_new_access(&f->o, granted);
    if (!r) { obj_put(&f->o); return failv(c, E_TOOMANY, BAD_HANDLE); }
    set_err(c, disp != 3 && ex && (disp == 2 || disp == 4) ? E_EXISTS : 0);
    return r;
}
static u64 keep_inherit(u64 h, u64 sa) { if (h && h != BAD_HANDLE && sa && *(u32 *)(sa + 16)) handle_flag(h, 1); return h; } // SECURITY_ATTRIBUTES.bInheritHandle
AW(CreateFile) {
    STR(p, 0);
    u64 h = file_open(c, p, U32(1), U32(2), U32(4), U32(5));

    return keep_inherit(h, arg(c, 3));
}
F(CreateFile2) { bool w = true; STR(p, 0); u32 *e = P(u32, 4); if (e && e[0] < 32) return failv(c, E_PARAM, BAD_HANDLE); return keep_inherit(file_open(c, p, U32(1), U32(2), U32(3), e ? e[1] | e[2] : 0), e ? *(u64 *)(e + 4) : 0); }

// Báo xong cho OVERLAPPED: sự kiện của người gọi, rồi cổng hoàn tất
static u32 port_post(Port *p, u64 key, u64 ov, u32 bytes, u64 status) {
    LOCK(p->mu);
    if (p->closed) { UNLOCK(p->mu); return E_HANDLE; }
    Packet *k = p->spare;
    if (k) { p->spare = k->next; p->cached--; }
    else {
        UNLOCK(p->mu);
        k = malloc(sizeof *k);
        if (!k) return E_MEMORY;
        LOCK(p->mu);
        if (p->closed) { UNLOCK(p->mu); free(k); return E_HANDLE; }
    }
    *k = (Packet){ NULL, key, ov, status, bytes };
    *p->tail = k; p->tail = &k->next; pthread_cond_signal(&p->cv); port_unlock_notify(p); return 0;
}
static u32 to_status(u32 e); static u64 dev_rw(Cpu *c, File *f, void *buf, u32 n, u32 *got, Ov *ov, bool wr); static bool dev_nt_rw(Cpu *c, bool wr, u32 *st); // nt_core_dev.h
static void ov_done(Cpu *c UNUSED, File *f, Ov *ov, u32 err, u64 n) {
    if (!ov) return;
    u64 ev = ov->event;
    ov->bytes = n;
    atomic_store_explicit((_Atomic u64 *)&ov->internal, to_status(err), memory_order_release);
    if (ev & ~1ull) signal_handle(ev & ~1ull);
    if (f->port && !(ev & 1) && !(f->notify & 1) && !err) port_post(f->port, f->key, (u64)ov, (u32)n, 0);
}
void io_done(File *f, u64 at, u32 err, u32 n) { // như ov_done nhưng gọi được từ luồng của engine, và báo cả việc hỏng vào cổng
    Ov *ov = (Ov *)at; u32 st = to_status(err); u64 ev = ov->event;
    ov->bytes = n; atomic_store_explicit((_Atomic u64 *)&ov->internal, st, memory_order_release);
    if (ex_finish(at, err, n)) return;
    if (ev & ~1ull) signal_handle(ev & ~1ull);
    if (f->port && !(ev & 1)) port_post(f->port, f->key, at, n, st);
}

// Đọc ghi thẳng vào bộ nhớ của chương trình. Trang đang bị khóa ghi (bộ dịch canh mã tự sửa) làm kernel trả EFAULT: đi qua vùng đệm.
static ssize_t fd_io(int fd, void *p, size_t n, i64 off, bool write_) {
    for (;;) {
        ssize_t r = write_ ? (off < 0 ? write(fd, p, n) : pwrite(fd, p, n, off)) : off < 0 ? read(fd, p, n) : pread(fd, p, n, off);
        if (r >= 0 || (errno != EINTR && errno != EFAULT)) return r;
        if (errno == EINTR) continue;
        size_t k = n < 65536 ? n : 65536;
        if (write_ || !guest_range_ok(p, k, true)) { errno = EFAULT; return -1; }
        void *t = malloc(k);
        r = off < 0 ? read(fd, t, k) : pread(fd, t, k, off);
        int e = errno; if (r > 0) memcpy(p, t, (size_t)r);
        free(t); errno = e; return r;
    }
}
#ifdef VIGIL_QA_USB
int qa_usb_known(int fd);
ssize_t qa_usb_read(int fd, void *buf, size_t len, int64_t offset);
#endif
static void file_written(File *f) { // sau mỗi lần nội dung đổi
    FileX *x = (FileX *)f; struct stat st;
    if (x->hold) futimens(f->fd, (struct timespec[2]){ { 0, UTIME_OMIT }, x->held });
    if (!x->meta) return;
    x->meta = false;
    if (!fstat(f->fd, &st) && st.st_mode & S_ISVTX) { FileMeta m; if (meta_read(f->host, f->fd, &st, &m) && !(m.attr & FA_ARCHIVE)) { m.attr |= FA_ARCHIVE; meta_write(f->host, f->fd, &st, &m, !(st.st_mode & 0222)); } }
}
void file_limit(Obj *o); void file_limit(Obj *o) { ((FileX *)o)->limited = true; }
static u64 file_rw(Cpu *c, u64 h, void *buf, u32 n, u32 *got, Ov *ov, bool wr) {
    if (got) *got = 0;
    Obj *any = handle_get(h, OBJ_ANY);
    if (!any) return 0;
    if (any->type == OBJ_SOCKET && socket_file_io) { u64 r = socket_file_io(c, any, buf, n, got, (u64)ov, wr); obj_put(any); return r; }
    File *f = (File *)any;
    const u32 need = wr ? A_WRITE | A_APPEND : A_READ | A_EXEC;
    if (any->type != OBJ_FILE || !(f->access & need) || (((FileX *)f)->limited && !(mapping_rights(h, any) & need))) { u32 e = any->type != OBJ_FILE ? E_HANDLE : E_ACCESS; obj_put(any); return fail(c, e); }
    if (f->pipe) { u64 r = pipe_rw(c, f, buf, n, got, ov, wr); obj_put(&f->o); return r; }
    if (f->ops) { u64 r = dev_rw(c, f, buf, n, got, ov, wr); obj_put(&f->o); return r; }
    i64 off = -1; u64 done = 0; u32 err = 0; const bool async = f->flags & 0x40000000 && f->type == FT_DISK;
    if (f->type == FT_DISK) {
        if (ov) off = (i64)((u64)ov->off_hi << 32 | ov->off);
        if (f->dir) err = E_FUNCTION;
        else if (async && !ov) err = E_PARAM;
        else if (off < -1 || (off == -1 && ov && !wr)) err = E_PARAM;
        else if (f->flags & 0x20000000 && (n % 512 || ((u64)buf & 3) || (off > 0 && off % 512))) err = E_PARAM; // không qua bộ đệm: đúng cỡ sector, đúng thẳng hàng
        else if (off == -1 && ov) { struct stat st; off = fstat(f->fd, &st) ? 0 : st.st_size; }
        if (!err && atomic_load_explicit(&range_n, memory_order_relaxed) && range_blocks(f, off < 0 ? (u64)lseek(f->fd, 0, wr && f->access & A_APPEND && !(f->access & A_WRITE) ? SEEK_END : SEEK_CUR) : (u64)off, n, wr)) err = E_LOCKED;
        if (err) { obj_put(&f->o); return fail(c, err); }
    }
    if (wr && f->fd == 1) fflush(stdout);
#ifdef VIGIL_QA_USB
    if (f->type == FT_DISK && !f->dir && qa_usb_known(f->fd)) {
        if (wr) err = E_ACCESS;
        else if (n) {
            ssize_t nr = qa_usb_read(f->fd, buf, n, off);
            if (nr < 0) err = errno_to_win(errno);
            else done = (u64)nr;
        }
        goto completed_disk_io;
    }
#endif
    if (!wr && n >= 256 << 10 && f->type == FT_DISK && !f->dir && opt_on(OPT_MEM_FILE)) {
        u64 at = off < 0 ? (u64)lseek(f->fd, 0, SEEK_CUR) : (u64)off, skip = 0, got_ = span_read(f->fd, (u64)buf, n, at, &skip);
        if (got_) { // phần đầu lẻ trang
            bool ok = true; while (done < skip && ok) { ssize_t r = fd_io(f->fd, (u8 *)buf + done, skip - done, (i64)(at + done), false); if (r > 0) done += (u64)r; else ok = false; }
            if (ok) done = skip + got_;
            if (off < 0) lseek(f->fd, (off_t)(at + done), SEEK_SET);
        }
    }
    while (done < n) {
        ssize_t r = fd_io(f->fd, (u8 *)buf + done, n - done, off < 0 ? -1 : off + (i64)done, wr);
        if (r < 0) { err = errno == EFAULT && wr ? 1784 : errno_to_win(errno); break; }
        if (!r) break;
        done += (u64)r;
        if (!wr && f->type != FT_DISK) break; // ống và bàn phím: có bao nhiêu trả bấy nhiêu
    }
#ifdef VIGIL_QA_USB
completed_disk_io:
#endif
    if (wr && !err && done < n) err = E_DISKFULL;
    if (err && done && f->type != FT_DISK) err = 0;
    if (fl_on() && !wr && f->type == FT_DISK) fl_add(CPU_FRAMELOG_READ, done);
    if (!wr && done && f->type == FT_DISK && opt_on(OPT_IO_AHEAD)) ahead_read(f, off, done);
    if (off >= 0 && !(f->flags & 0x40000000)) lseek(f->fd, off + (i64)done, SEEK_SET);
    if (!wr && n && !done && !err) { if (f->type == FT_PIPE) err = E_BROKENPIPE; else if (ov && f->type == FT_DISK) err = E_EOF; }
    if (got) *got = (u32)done;
    if (wr && done && f->type == FT_DISK) file_written(f);
    if (async && err == E_EOF) { // NTFS nhận yêu cầu rồi mới báo hết tệp, qua event và cổng
        io_done(f, (u64)ov, err, 0); obj_put(&f->o); return fail(c, E_PENDING);
    }
    ov_done(c, f, ov, err, done);
    obj_put(&f->o);
    return err ? fail(c, err) : 1;
}
F(ReadFile) { return file_rw(c, arg(c, 0), P(void, 1), U32(2), P(u32, 3), P(Ov, 4), false); }
F(WriteFile) { return file_rw(c, arg(c, 0), P(void, 1), U32(2), P(u32, 3), P(Ov, 4), true); }
u32 wait_objs(int n, Obj **objs, bool all, i64 deadline, bool alertable); // nt_thread.c
i64 deadline_ms(u32 ms);
static u64 ov_result(Cpu *c, u32 *bytes, u32 ms, bool alertable) {
    Ov *ov = P(Ov, 1); u32 s, r; i64 end = deadline_ms(ms);
    while ((s = (u32)atomic_load_explicit((_Atomic u64 *)&ov->internal, memory_order_acquire)) == 0x103 && ms) {
        i64 now = mono_ns(), step = now + 1000000;
        if (end >= 0 && now >= end) return fail(c, E_TIMEOUT);
        if (end >= 0 && end < step) step = end;
        Obj *e = ov->event & ~1ull ? handle_get(ov->event & ~1ull, OBJ_EVENT) : NULL;
        r = wait_objs(e != NULL, &e, false, e ? end : step, alertable); // không có event thì hỏi lại mỗi mili giây
        if (e) { obj_put(e); if (r == 0 && (u32)atomic_load((_Atomic u64 *)&ov->internal) == 0x103) wait_objs(0, NULL, false, step, false); } // event bị bật trước khi việc xong
        if (r == 0xC0) return fail(c, 0xC0);
    }
    if (bytes) *bytes = (u32)ov->bytes;
    return s == 0x103 ? fail(c, E_IOINCOMPLETE) : s >> 31 ? fail(c, nt_to_win(s)) : 1;
}
F(GetOverlappedResult) { return ov_result(c, P(u32, 2), U32(3) ? ~0u : 0, false); }
F(GetOverlappedResultEx) { return ov_result(c, P(u32, 2), U32(3), U32(4)); }
bool socket_cancel(Obj *socket, u64 overlapped, u32 tid); void socket_notify_modes(Obj *socket, u8 modes); // nt_net.c
void thread_priority_class(u32 cls);                            // nt_thread.c
static Obj *socket_get(Cpu *c, u64 h) { const u32 was = get_err(c); Obj *o = handle_get(h, OBJ_SOCKET); if (!o) set_err(c, was); return o; } // không phải ổ cắm thì không để lại mã lỗi
F(CancelIo) { Obj *so = socket_get(c, arg(c, 0)); if (so) { socket_cancel(so, 0, self->id); obj_put(so); return 1; }
    File *f = file_get(c, arg(c, 0), 0); if (!f) return 0; if (f->pipe) pipe_cancel(f, 0); else if (f->ops) { if (f->ops->cancel) f->ops->cancel(f, 0); } else if (f->dir) watch_cancel(f, 0); else lock_cancel(f, 0); obj_put(&f->o); return 1; }
F(CancelIoEx) { Obj *so = socket_get(c, arg(c, 0)); if (so) { bool hit = socket_cancel(so, arg(c, 1), 0); obj_put(so); return hit ? 1 : fail(c, E_NOTFOUND); }
    File *f = file_get(c, arg(c, 0), 0); if (!f) return 0; int n = f->pipe ? pipe_cancel(f, arg(c, 1)) : f->ops ? f->ops->cancel ? f->ops->cancel(f, arg(c, 1)) : 0 : f->dir ? watch_cancel(f, arg(c, 1)) : lock_cancel(f, arg(c, 1)); obj_put(&f->o); return n ? 1 : fail(c, E_NOTFOUND); }
F(CancelSynchronousIo) { return fail(c, E_NOTFOUND); }

void port_complete(Obj *port, u64 key, u64 overlapped, u32 bytes, u32 status) { if (port) port_post((Port *)port, key, overlapped, bytes, status); }
static void port_destroy(Obj *o) { Port *p = (Port *)o; obj_put(p->alert); *p->tail = p->spare; for (Packet *k = p->head, *n; k; k = n) { n = k->next; free(k); } pthread_mutex_destroy(&p->mu); pthread_cond_destroy(&p->cv); free(p); }
F(CreateIoCompletionPort) {
    u64 fh = arg(c, 0), ph = arg(c, 1); Port *p;
    if (ph) { if (fh == BAD_HANDLE) return fail(c, E_PARAM); p = (Port *)handle_get(ph, OBJ_ANY); if (p && p->o.destroy != port_destroy) { obj_put((Obj *)p); return fail(c, E_PARAM); } if (!p) return fail(c, E_HANDLE); }
    else {
        p = calloc(1, sizeof *p); obj_init(&p->o, OBJ_OTHER, port_destroy); p->tail = &p->head;
        pthread_condattr_t a; pthread_condattr_init(&a); pthread_condattr_setclock(&a, CLOCK_MONOTONIC); pthread_mutex_init(&p->mu, NULL); pthread_cond_init(&p->cv, &a);
        obj_ref(&p->o); ph = handle_new(&p->o);
    }
    if (fh != BAD_HANDLE) {
        Obj *o = handle_get(fh, OBJ_ANY); bool ok = false;
        if (o && o->type == OBJ_SOCKET) { if (!(ok = socket_bind_port && socket_bind_port(o, &p->o, arg(c, 2)))) set_err(c, E_PARAM); }
        else if (o && o->type == OBJ_FILE) { File *f = (File *)o; if ((ok = !f->port && (f->flags & 0x40000000 || f->type != FT_DISK || f->ops))) { f->key = arg(c, 2); f->port = (Port *)obj_ref(&p->o); } else set_err(c, E_PARAM); }
        else if (o) set_err(c, E_HANDLE);
        obj_put(o);
        if (!ok) { obj_put(&p->o); if (!arg(c, 1)) handle_close(ph); return 0; }
    }
    obj_put(&p->o);
    return ph;
}
bool port_is(Obj *o); bool port_is(Obj *o) { return o->destroy == port_destroy; }
bool port_ready(Obj *o, i64 deadline); bool port_ready(Obj *o, i64 deadline) { // WaitForSingleObject trên cổng: có gói là xong, không lấy gói
    Port *p = (Port *)o; bool got; struct timespec t = { deadline / 1000000000, deadline % 1000000000 }; int r = 0;
    LOCK(p->mu); while (!(got = p->head || p->closed) && deadline && !r) r = deadline < 0 ? pthread_cond_wait(&p->cv, &p->mu) : pthread_cond_timedwait(&p->cv, &p->mu, &t);
    if (got) pthread_cond_signal(&p->cv); // lượt báo ta vừa nhận có thể dành cho người lấy gói
    UNLOCK(p->mu); return got;
}
static Port *port_get(Cpu *c, u64 h) { Port *p = (Port *)handle_get(h, OBJ_OTHER); if (p && p->o.destroy != port_destroy) { obj_put(&p->o); p = NULL; set_err(c, E_HANDLE); } return p; }
F(PostQueuedCompletionStatus) { Port *p = port_get(c, arg(c, 0)); if (!p) return 0; u32 err = port_post(p, arg(c, 2), arg(c, 3), U32(1), 0); obj_put(&p->o); return err ? fail(c, err) : 1; }
static int port_take(Port *p, Packet *out, int max, u32 ms) {
    struct timespec t;
    int n = 0, r = 0;
    LOCK(p->mu);
    if (!p->head && ms && ms != ~0u) {
        clock_gettime(CLOCK_MONOTONIC, &t);
        t.tv_sec += ms / 1000; t.tv_nsec += (long)(ms % 1000) * 1000000;
        if (t.tv_nsec >= 1000000000) { t.tv_sec++; t.tv_nsec -= 1000000000; }
    }
    while (!p->head && !r && !p->closed) r = ms == ~0u ? pthread_cond_wait(&p->cv, &p->mu) : ms ? pthread_cond_timedwait(&p->cv, &p->mu, &t) : ETIMEDOUT;
    if (p->closed) { UNLOCK(p->mu); return -1; }
    for (Packet *k; n < max && (k = p->head); n++) {
        out[n] = *k;
        if (!(p->head = k->next)) p->tail = &p->head;
        if (p->cached < 128) { k->next = p->spare; p->spare = k; p->cached++; }
        else free(k);
    }
    UNLOCK(p->mu);
    return n;
}
enum { PORT_APC = -2 };
static int port_alertable(Port *p, Packet *out, int max, i64 deadline) {
    for (;;) {
        LOCK(p->mu);
        if (p->closed) { UNLOCK(p->mu); return -1; }
        if (p->head) {
            UNLOCK(p->mu);
            int n = port_take(p, out, max, 0);
            if (n) return n;
            continue;
        }
        if (!p->alert) p->alert = event_new(true, false);
        Obj *event = obj_ref(p->alert);
        UNLOCK(p->mu);
        u32 status = wait_objs(1, &event, false, deadline, true);
        obj_put(event);
        if (status == 0xc0) return PORT_APC;
        if (status) return 0;
    }
}
F(GetQueuedCompletionStatus) {
    Port *p = port_get(c, arg(c, 0)); Packet k;
    if (!p) { *P(u64, 3) = 0; return 0; }
    int n = port_take(p, &k, 1, U32(4)); obj_put(&p->o);
    if (n <= 0) { *P(u64, 3) = 0; return fail(c, n < 0 ? 735 : E_TIMEOUT); }
    *P(u32, 1) = k.bytes; *P(u64, 2) = k.key; *P(u64, 3) = k.ov;
    return !(k.status >> 31 & 1) ? 1 : fail(c, nt_to_win((u32)k.status));
}
F(GetQueuedCompletionStatusEx) {
    Port *p = port_get(c, arg(c, 0)); Packet few[64], *k = few; u64 *e = P(u64, 1); u32 max = U32(2);
    if (!p) return 0;
    if (!max || !e || !P(u32, 3)) { obj_put(&p->o); return fail(c, E_PARAM); }
    int limit = max < 1024 ? (int)max : 1024; if (limit > 64 && !(k = malloc((size_t)limit * sizeof *k))) { k = few; limit = 64; }
    u32 ms = U32(4);
    int n = U32(5) ? port_alertable(p, k, limit, ms == ~0u ? -1 : ms ? mono_ns() + ms * 1000000ll : 0)
                   : port_take(p, k, limit, ms);
    obj_put(&p->o);
    *P(u32, 3) = n < 0 ? 0 : (u32)n;
    for (int i = 0; i < n; i++, e += 4) { e[0] = k[i].key; e[1] = k[i].ov; e[2] = k[i].status; e[3] = k[i].bytes; }
    if (k != few) free(k);
    return n > 0 ? 1 : fail(c, n == PORT_APC ? 0xc0 : n < 0 ? 735 : E_TIMEOUT); // ERROR_ABANDONED_WAIT_0
}
F(SetFileCompletionNotificationModes) { if (U32(1) & 0xfc) return fail(c, E_PARAM); Obj *so = socket_get(c, arg(c, 0)); if (so) { socket_notify_modes(so, (u8)U32(1)); obj_put(so); return 1; }
    File *f = file_get(c, arg(c, 0), 0); if (!f) return 0; f->notify = (u8)U32(1); obj_put(&f->o); return 1; }

static i64 file_seek(Cpu *c, u64 h, i64 d, u32 how) { // -1 khi hỏng
    File *f = file_get(c, h, 0); i64 r = -1;
    if (!f) return -1;
    if (how > 2) set_err(c, E_PARAM);
    else if (f->type == FT_PIPE) {
        FileX *x = (FileX *)f;
        LOCK(file_mu);
        i64 base = how == 1 ? x->pipe_pos : 0;
        if (d < -base || d > INT64_MAX - base) set_err(c, E_NEGSEEK);
        else r = x->pipe_pos = base + d;
        UNLOCK(file_mu);
        obj_put(&f->o);
        return r;
    }
    else if (f->flags & 0x20000000 && f->type == FT_DISK && ((how == 0 ? 0 : lseek(f->fd, 0, how == 1 ? SEEK_CUR : SEEK_END)) + d) % 512) set_err(c, E_PARAM); // không qua bộ đệm: con trỏ phải đứng ở đầu sector
    else if ((r = lseek(f->fd, d, how == 0 ? SEEK_SET : how == 1 ? SEEK_CUR : SEEK_END)) < 0) set_err(c, errno == EINVAL ? E_NEGSEEK : errno_to_win(errno));
    if (r >= 0 && !(how == 1 && !d) && opt_on(OPT_IO_AHEAD) && (u64)r != ((FileX *)f)->next) ahead_seek(f);
    obj_put(&f->o);
    return r;
}
F(SetFilePointer) {
    i32 *hi = P(i32, 2); i64 r = file_seek(c, arg(c, 0), hi ? (i64)((u64)(u32)*hi << 32 | U32(1)) : I32(1), U32(3));
    if (r < 0) return BAD32;
    if (hi) *hi = (i32)(r >> 32); else if (r > 0xffffffffll) return failv(c, E_PARAM, BAD32);
    if ((u32)r == ~0u) set_err(c, 0);
    return (u32)r;
}
F(SetFilePointerEx) { i64 r = file_seek(c, arg(c, 0), (i64)arg(c, 1), U32(3)); if (r < 0) return 0; if (P(i64, 2)) *P(i64, 2) = r; return 1; }
static bool file_stat(Cpu *c, u64 h, struct stat *st, File **keep) {
    File *f = file_get(c, h, 0); if (!f) return false;
    bool ok = !fstat(f->fd, st); if (!ok) set_errno_err(c);
    if (ok && keep) *keep = f; else obj_put(&f->o);
    return ok;
}
static bool null_device(const File *f) { struct stat st; return f->type == FT_CHAR && f->fd >= 0 && !fstat(f->fd, &st) && S_ISCHR(st.st_mode) && st.st_rdev == makedev(1, 3); }
F(GetFileSize) { struct stat st; File *f = file_get(c, arg(c, 0), 0); bool pipe = f && f->type == FT_PIPE; if (!f) return BAD32; obj_put(&f->o); if (pipe) { if (P(u32, 1)) *P(u32, 1) = 0; return 0; } if (!file_stat(c, arg(c, 0), &st, NULL)) return BAD32; if (P(u32, 1)) *P(u32, 1) = (u32)((u64)st.st_size >> 32); if ((u32)st.st_size == ~0u) set_err(c, 0); return (u32)st.st_size; }
F(GetFileSizeEx) { struct stat st; if (!file_stat(c, arg(c, 0), &st, NULL)) return 0; *P(i64, 1) = st.st_size; return 1; }
F(GetFileType) { File *f = file_get(c, arg(c, 0), 0); if (!f) return 0; u32 t = f->type; obj_put(&f->o); return t; }
F(FlushFileBuffers) {
    File *f = file_get(c, arg(c, 0), A_WRITE | A_APPEND); if (!f) return 0;
    if (null_device(f)) { obj_put(&f->o); return fail(c, E_FUNCTION); }
    if (f->ops) { u64 info = 0; u32 st = f->ops->io ? f->ops->io(f, DEV_FLUSH, 0, 0, NULL, 0, NULL, 0, &info, NULL) : 0xC0000010u; obj_put(&f->o); return st ? fail(c, nt_to_win(st)) : 1; }
    int r = f->pipe ? !pipe_flush(f) : f->type == FT_DISK ? fdatasync(f->fd) : 0; if (r) set_errno_err(c);
    obj_put(&f->o); return !r;
}
F(SetEndOfFile) {
    File *f = file_get(c, arg(c, 0), A_WRITE); if (!f) return 0;
    off_t pos = lseek(f->fd, 0, SEEK_CUR);
    if (pos >= 0 && map_holds(f->dev, f->ino, (u64)pos)) { obj_put(&f->o); return fail(c, 1224); }
    int r = pos < 0 ? -1 : ftruncate(f->fd, pos);
    if (r) set_errno_err(c); else file_written(f);
    obj_put(&f->o); return !r;
}
F(SetFileValidData) { return fail(c, E_NOPRIV); }

// Khóa vùng: khóa OFD của Linux gắn với từng lần mở tệp, đúng như Windows, và có tác dụng cả giữa hai tiến trình.
static u32 ofd_lock(File *f, int type, u64 off, u64 len, bool wait) {
    struct flock l = { .l_type = (short)type, .l_whence = SEEK_SET };
    if (!len || off >= (u64)SHARE_AT) return 0;
    l.l_start = (off_t)off; l.l_len = (off_t)(len > (u64)SHARE_AT - off ? (u64)SHARE_AT - off : len); // phần sau SHARE_AT là của quyền chia sẻ
    int r; do r = fcntl(f->fd, wait ? F_OFD_SETLKW : F_OFD_SETLK, &l); while (r && errno == EINTR);
    // Linux đòi fd ghi cho F_WRLCK. Giữ khóa đọc trên đĩa và xét độc quyền giữa các handle ở dưới.
    if (r && errno == EBADF && type == F_WRLCK && f->type == FT_DISK && !f->dir && (f->access & A_READ)) {
        l.l_type = F_RDLCK;
        do r = fcntl(f->fd, wait ? F_OFD_SETLKW : F_OFD_SETLK, &l); while (r && errno == EINTR);
    }
    if (r && (errno == EINVAL || errno == ENOLCK || errno == ENOSYS || errno == EOPNOTSUPP)) { // hệ tệp không có khóa (thẻ nhớ Android): tự xét giữa các handle trong tiến trình
        u32 err = 0; if (type == F_UNLCK) return 0;
        LOCK(file_mu);
        for (File *g = files.next; g != &files; g = g->next) if (g != f && g->ino == f->ino && g->dev == f->dev)
            for (Range *q = g->locks; q; q = q->next) if ((q->excl || type == F_WRLCK) && off < q->off + q->len && q->off < off + len) err = E_LOCKED;
        UNLOCK(file_mu);
        return err;
    }
    return r ? errno == EAGAIN || errno == EACCES ? E_LOCKED : errno_to_win(errno) : 0;
}
static u32 lock_try(File *f, u64 off, u64 len, bool excl) {
    u32 err = 0;
    LOCK(file_mu);
    for (File *g = files.next; g != &files && !err; g = g->next) if (g->dev == f->dev && g->ino == f->ino)
        for (Range *r = g->locks; r; r = r->next) if (((g != f && r->excl) || excl) && range_meet(r, off, len)) err = E_LOCKED;
    UNLOCK(file_mu);
    if (!err) err = ofd_lock(f, excl ? F_WRLCK : F_RDLCK, off, len, false);
    if (!err) { Range *r = malloc(sizeof *r); LOCK(file_mu); *r = (Range){ f->locks, off, len, excl }; f->locks = r; atomic_fetch_add(&range_n, 1); UNLOCK(file_mu); }
    return err;
}
// LockFileEx trên handle bất đồng bộ: khóa chưa lấy được thì trả ERROR_IO_PENDING, một luồng của engine thử lại tới khi được
typedef struct LockWait { struct LockWait *next; File *f; u64 off, len, ov; bool excl; } LockWait;
static LockWait *lock_waits; MUTEX(lock_mu); static pthread_cond_t lock_cv = PTHREAD_COND_INITIALIZER; static _Atomic int lock_wait_n;
static void lock_wake(void) { if (atomic_load_explicit(&lock_wait_n, memory_order_relaxed)) { LOCK(lock_mu); pthread_cond_signal(&lock_cv); UNLOCK(lock_mu); } }
static void *lock_main(void *a UNUSED) {
    LOCK(lock_mu);
    for (;;) {
        if (!lock_waits) pthread_cond_wait(&lock_cv, &lock_mu);
        LockWait *done = NULL; u32 err = 0;
        for (LockWait **p = &lock_waits; *p; p = &(*p)->next) {
            LockWait *w = *p; const bool closed = atomic_load(&w->f->o.refcount) == 1; // chương trình đã đóng handle
            err = closed ? 995 : lock_try(w->f, w->off, w->len, w->excl);
            if (err != E_LOCKED) { done = w; *p = w->next; atomic_fetch_sub(&lock_wait_n, 1); break; }
        }
        if (done) { UNLOCK(lock_mu); io_done(done->f, done->ov, err, 0); obj_put(&done->f->o); free(done); LOCK(lock_mu); continue; }
        if (!lock_waits) continue;
        struct timespec t; clock_gettime(CLOCK_REALTIME, &t); t.tv_nsec += 5000000; if (t.tv_nsec >= 1000000000) { t.tv_sec++; t.tv_nsec -= 1000000000; } // người giữ khóa có thể là tiến trình khác, không báo cho ta được
        pthread_cond_timedwait(&lock_cv, &lock_mu, &t);
    }
    return NULL;
}
static void lock_queue(File *f, u64 off, u64 len, bool excl, Ov *ov) { // nhận lượt giữ f
    static bool started; LockWait *w = malloc(sizeof *w); *w = (LockWait){ NULL, f, off, len, (u64)ov, excl };
    LOCK(lock_mu);
    if (!started) {
        pthread_t t; pthread_attr_t a; sigset_t all, old; started = true;
        pthread_attr_init(&a); pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED); sigfillset(&all); pthread_sigmask(SIG_SETMASK, &all, &old);
        role_create(&t, &a, lock_main, NULL); pthread_sigmask(SIG_SETMASK, &old, NULL); pthread_attr_destroy(&a);
    }
    LockWait **p = &lock_waits; while (*p) p = &(*p)->next;
    *p = w; atomic_fetch_add(&lock_wait_n, 1); pthread_cond_signal(&lock_cv); UNLOCK(lock_mu);
}
static int lock_cancel(File *f, u64 ov) {
    int n = 0; if (!atomic_load(&lock_wait_n)) return 0;
    for (;;) {
        LockWait *hit = NULL; LOCK(lock_mu);
        for (LockWait **p = &lock_waits; *p; p = &(*p)->next) if ((*p)->f == f && (!ov || (*p)->ov == ov)) { hit = *p; *p = hit->next; atomic_fetch_sub(&lock_wait_n, 1); break; }
        UNLOCK(lock_mu); if (!hit) return n;
        io_done(f, hit->ov, 995, 0); obj_put(&f->o); free(hit); n++;
    }
}
static u64 file_lock(Cpu *c, u64 h, u64 off, u64 len, u32 flags, Ov *ov) { // flags: 1 không chờ, 2 độc quyền
    File *f = file_get(c, h, 0); u32 err;
    if (!f) return 0;
    while ((err = lock_try(f, off, len, flags & 2)) == E_LOCKED && !(flags & 1)) {
        if (ov && f->flags & 0x40000000) {
            u64 ev = ov->event & ~1ull; if (ev) { u64 fn = api_address("kernel32", "ResetEvent"); if (fn) guest_call(c, fn, 1, &ev); }
            ov->bytes = 0; ov->internal = 0x103; lock_queue(f, off, len, flags & 2, ov); return fail(c, E_PENDING);
        }
        wait_objs(0, NULL, false, mono_ns() + 1000000, false);
    }
    obj_put(&f->o);
    return err ? fail(c, err) : 1;
}
static u64 file_unlock(Cpu *c, u64 h, u64 off, u64 len) {
    File *f = file_get(c, h, 0); Range *hit = NULL; bool other = false;
    if (!f) return 0;
    LOCK(file_mu);
    for (Range **p = &f->locks; *p; p = &(*p)->next) if ((*p)->off == off && (*p)->len == len) { hit = *p; *p = hit->next; break; }
    for (Range *r = f->locks; r; r = r->next) other |= off < r->off + r->len && r->off < off + len;
    UNLOCK(file_mu);
    if (hit && !other) ofd_lock(f, F_UNLCK, off, len, false);
    obj_put(&f->o);
    if (!hit) return fail(c, E_NOTLOCKED);
    free(hit); atomic_fetch_sub(&range_n, 1); lock_wake(); return 1;
}
#define U64LH(l, h) ((u64)U32(h) << 32 | U32(l))
F(LockFile) { return file_lock(c, arg(c, 0), U64LH(1, 2), U64LH(3, 4), 3, NULL); }
F(UnlockFile) { return file_unlock(c, arg(c, 0), U64LH(1, 2), U64LH(3, 4)); }
F(LockFileEx) { Ov *o = P(Ov, 5); u64 r = file_lock(c, arg(c, 0), (u64)o->off_hi << 32 | o->off, U64LH(3, 4), U32(1), o); if (!r && get_err(c) == E_PENDING) return 0; o->internal = r ? 0 : 0xC0000054; if (r && (o->event & ~1ull)) signal_handle(o->event & ~1ull); return r; }
F(UnlockFileEx) { Ov *o = P(Ov, 4); return file_unlock(c, arg(c, 0), (u64)o->off_hi << 32 | o->off, U64LH(2, 3)); }

static bool file_look(Cpu *c, u64 h, Look *o, File **keep) {
    File *f = file_get(c, h, 0); if (!f) return false;
    bool ok = look_file(f, o); if (!ok) set_errno_err(c);
    if (ok && keep) *keep = f; else obj_put(&f->o);
    return ok;
}
F(GetFileTime) {
    Look o; if (!file_look(c, arg(c, 0), &o, NULL)) return 0;
    ft_put(P(FT, 1), o.birth); ft_put(P(FT, 2), o.access); ft_put(P(FT, 3), o.write);
    return 1;
}
static u64 file_times(Cpu *c, File *f, u64 birth, u64 at, u64 mt) { // 0: giữ nguyên. -1: các lần ghi sau qua handle này cũng không đổi giờ đó
    struct timespec t[2] = { { 0, UTIME_OMIT }, { 0, UTIME_OMIT } }; FileX *x = (FileX *)f; struct stat st; FileMeta m, old;
    if ((birth >> 63 && birth != ~0ull) || (at >> 63 && at != ~0ull) || (mt >> 63 && mt != ~0ull)) return fail(c, E_PARAM);
    if (mt == ~0ull) { if (!fstat(f->fd, &st)) { x->held = st.st_mtim; x->hold = true; } }
    if (at && at != ~0ull) t[0] = ft_ts(at);
    if (mt && mt != ~0ull) t[1] = ft_ts(mt);
    if ((at || mt) && futimens(f->fd, t)) { set_errno_err(c); return 0; }
    if (fstat(f->fd, &st)) return 1;
    if (mt && mt != ~0ull && x->hold) x->held = st.st_mtim;
    meta_read(f->host, f->fd, &st, &m); old = m;
    if (birth && birth != ~0ull) m.birth = birth;
    if (mt && mt != ~0ull) { const bool same = ts_ft(st.st_mtim) == mt; m.write = same ? 0 : mt; m.host_write = same ? 0 : ts_ft(st.st_mtim); }
    if (memcmp(&m, &old, sizeof m) && f->type == FT_DISK) meta_write(f->host, f->fd, &st, &m, !S_ISDIR(st.st_mode) && !(st.st_mode & 0222));
    return 1;
}
F(SetFileTime) {
    File *f = file_get(c, arg(c, 0), 0x100 | A_WRITE); if (!f) return 0;
    u64 r = file_times(c, f, P(FT, 1) ? ft_get(P(FT, 1)) : 0, P(FT, 2) ? ft_get(P(FT, 2)) : 0, P(FT, 3) ? ft_get(P(FT, 3)) : 0);
    obj_put(&f->o); return r;
}
typedef struct { u32 attr; FT birth, access, write; u32 serial, size_hi, size_lo, links, id_hi, id_lo; } ByHandle;
_Static_assert(sizeof(ByHandle) == 52, "BY_HANDLE_FILE_INFORMATION");
enum { VOL_SERIAL = 0x56470050 };
// Use the backing filesystem identity across aliases, file IDs and NT queries.
static u32 volume_serial(u64 dev) { return (u32)dev ^ VOL_SERIAL; }
F(GetFileInformationByHandle) {
    Look o; File *f; if (!file_look(c, arg(c, 0), &o, &f)) return 0;
    const bool bad = f->type == FT_CHAR; obj_put(&f->o); if (bad) return fail(c, E_FUNCTION);
    const struct stat st = o.st; const u64 size = S_ISDIR(st.st_mode) ? 0 : (u64)st.st_size;
    *P(ByHandle, 1) = (ByHandle){ o.attr, ft_make(o.birth), ft_make(o.access), ft_make(o.write), volume_serial(st.st_dev),
        (u32)(size >> 32), (u32)size, S_ISDIR(st.st_mode) ? 1 : (u32)st.st_nlink, (u32)((u64)st.st_ino >> 32), (u32)st.st_ino };
    return 1;
}

static int upper_order(const char *x, const char *y) { // thứ tự của NTFS và registry: so từng đơn vị UTF-16 đã đổi ra chữ hoa
    for (;;) {
        u32 u = (u8)*x, v = (u8)*y;
        if ((u | v) < 128) { x += u != 0; y += v != 0; if (u - 'a' < 26) u -= 32; if (v - 'a' < 26) v -= 32; }
        else { x += utf8_get((const u8 *)x, strlen(x) + 1, &u, NULL); y += utf8_get((const u8 *)y, strlen(y) + 1, &v, NULL); if (u < 0x10000) u = up16((u16)u); else u -= 0x2000; if (v < 0x10000) v = up16((u16)v); else v -= 0x2000; }
        if (u != v) return u < v ? -1 : 1;
        if (!u) return 0;
    }
}
static int name_cmp(const void *a, const void *b) { // "." và ".." đứng đầu
    const char *x = *(char *const *)a, *y = *(char *const *)b; int i = dot_name(x), k = dot_name(y);
    return i || k ? !i ? 1 : !k ? -1 : i - k : upper_order(x, y);
}
// Mẫu kiểu Windows: * và ?, "a.*" khớp cả "a"
static bool wild(const u8 *p, const u8 *s) {
    for (;; ) {
        if (!*p) return !*s;
        if (*p == '*') { while (*p == '*') p++; if (!*p) return true; for (; ; s++) { if (wild(p, s)) return true; if (!*s) return false; } }
        if (!*s) return (*p == '.' && (!p[1] || (p[1] == '*' && !p[2]))) || (*p == '?' && wild(p + 1, s));
        u32 a, b; int i = utf8_get(p, strlen((const char *)p), &a, NULL), k = utf8_get(s, strlen((const char *)s), &b, NULL);
        if (*p != '?' && (a < 0x10000 ? lo16((u16)a) : a) != (b < 0x10000 ? lo16((u16)b) : b)) return false;
        p += i; s += k;
    }
}
static bool wild_match(const char *p, const char *s) { return !strcmp(p, "*.*") || wild((const u8 *)p, (const u8 *)s); }
bool name_like(const char *pattern, const char *name);
bool name_like(const char *pattern, const char *name) { return wild_match(pattern, name); } // cho cmd nhỏ: '[' chỉ là một chữ thường, khác fnmatch
static char **dir_match(const char *host, const u16 *pat, int pn, bool dots, int *n) { // pat: mẫu NT. NULL nếu không mở được
    DIR *d = opendir(host); char **v; int cap = 32; bool all = pn == 1 && pat[0] == '*';
    if (!d) return NULL;
    v = malloc((size_t)cap * sizeof *v); *n = 0;
    const bool dot = all || name_match(pat, pn, (const u16[]){ '.' }, 1) || name_match(pat, pn, NULL, 0);
    for (struct dirent *e; (e = readdir(d));) {
        const int k = dot_name(e->d_name); u16 t[NAME_MAX + 2];
        if (k ? !dots || !(dot || (k == 2 && name_match(pat, pn, (const u16[]){ '.', '.' }, 2))) : !all && !name_match(pat, pn, t, (int)a2w(e->d_name, -1, t, NAME_MAX + 1))) continue;
        if (!k && strchr(e->d_name, ':')) continue; // dòng dữ liệu phụ: không phải mục của thư mục
        if (*n == cap) v = realloc(v, (size_t)(cap *= 2) * sizeof *v);
        v[(*n)++] = strdup(e->d_name);
    }
    closedir(d);
    qsort(v, (size_t)*n, sizeof *v, name_cmp);
    return v;
}
static char **dir_list(const char *host, const char *pat, bool dots, int *n) { u16 p[1002]; int k = dos_pattern(pat, p); return k < 0 ? NULL : dir_match(host, p, k, dots, n); }
typedef struct { u32 attr; FT birth, access, write; u32 size_hi, size_lo; } AttrData; // WIN32_FILE_ATTRIBUTE_DATA
_Static_assert(sizeof(AttrData) == 36, "WIN32_FILE_ATTRIBUTE_DATA");
static AttrData attr_data(const Look *o) {
    const struct stat *st = &o->st;
    return (AttrData){ o->attr, ft_make(o->birth), ft_make(o->access), ft_make(o->write), S_ISDIR(st->st_mode) ? 0 : (u32)((u64)st->st_size >> 32), S_ISDIR(st->st_mode) ? 0 : (u32)st->st_size };
}
typedef struct { Obj o; char *dir, **names; int n, i; } Find;
static void find_destroy(Obj *o) { Find *f = (Find *)o; names_free(f->names, f->n); free(f->dir); free(f); }
static void find_write(void *out, bool w, const char *name, const Look *st) {
    memset(out, 0, w ? 592 : 320);
    *(AttrData *)out = attr_data(st);
    if (w) a2w(name, -1, (u16 *)((u8 *)out + 44), 260); else snprintf((char *)out + 44, 260, "%s", name);
}
static bool find_step(Find *f, void *out, bool w) { // WIN32_FIND_DATA: 592 byte bản W, 320 byte bản A
    Look st;
    while (f->i < f->n) {
        const char *name = f->names[f->i++];
        if (!look_in(f->dir, name, &st)) continue;
        find_write(out, w, name, &st);
        return true;
    }
    return false;
}
// FindExSearchLimitToDirectories chỉ là gợi ý: NTFS bỏ qua nó và vẫn trả cả tệp. Qt 6 dựa vào điều này.
static u64 find_first(Cpu *c, const char *p, void *out, bool w) {
    char h[PMAX], d[PMAX], *pat; struct stat st;
    if (!p || !p[strspn(p, " ")]) return failv(c, E_NOPATH, BAD_HANDLE);
    char whole[PMAX];
    { const char *leaf = p; for (const char *q = p; *q; q++) if (is_sep(*q)) leaf = q + 1;
      if (strchr(p, '|')) return failv(c, E_NAME, BAD_HANDLE);
      for (const char *q = p + (path_extended(p) ? 4 : 0); q < leaf; q++) if (strchr("*?\"<>", *q)) return failv(c, E_NAME, BAD_HANDLE);
      if (dot_name(leaf) && !path_extended(p)) { // "." và ".." là chính thư mục đó, mang tên thật
          if (!path_full(p, whole, sizeof whole)) return failv(c, E_NOPATH, BAD_HANDLE);
          if (!whole[3]) return failv(c, E_NOFILE, BAD_HANDLE);
          p = whole;
      } }
    if (path_device(p)) {
        const char *leaf = p;
        for (const char *q = p; *q; q++) if (is_sep(*q)) leaf = q + 1;
        memset(out, 0, w ? 592 : 320);
        *(u32 *)out = 0x20;
        str_out((u8 *)out + 44, 260, leaf, w);
        Find *f = calloc(1, sizeof *f); obj_init(&f->o, OBJ_FIND, find_destroy);
        return handle_new(&f->o);
    }
    if (!strncmp(p, "\\\\.\\", 4) && !strchr(p + 4, ':')) return failv(c, E_NAME, BAD_HANDLE);
    if ((size_t)snprintf(d, sizeof d, "%s", p) >= sizeof d) return failv(c, E_TOOLONG, BAD_HANDLE);
    char *s = NULL; for (char *q = d; *q; q++) if (is_sep(*q)) s = q;
    if (s) { pat = s + 1; } else if (d[0] && d[1] == ':') pat = d + 2; else pat = d;
    if (!*pat) {
        if (path_host(d, h, sizeof h) && !stat(h, &st) && !S_ISDIR(st.st_mode)) return failv(c, is_sep(d[0]) || d[1] == ':' ? E_NOTADIR : E_PARAM, BAD_HANDLE); // Windows 11: 267 với đường tuyệt đối, 87 với đường tương đối
        return failv(c, E_NOFILE, BAD_HANDLE);
    }
    char pattern[1024];
    if ((size_t)snprintf(pattern, sizeof pattern, "%s", pat) >= sizeof pattern)
        return failv(c, E_TOOLONG, BAD_HANDLE);
    *pat = 0; if (!*d) strcpy(d, ".");
    if (strncmp(p, "\\\\?\\", 4) && !strpbrk(pattern, "*?<>\"")) {
        size_t n = strlen(pattern);
        while (n && (pattern[n - 1] == ' ' || pattern[n - 1] == '.')) pattern[--n] = 0;
        if (!n) return failv(c, E_NOFILE, BAD_HANDLE);
    }
    if (WOW_ON && !strpbrk(pattern, "*?<>\"")) {
        if (!host_mode(c, p, h, true)) return BAD_HANDLE;
        drop_last(h);
        if (!*h) strcpy(h, "/");
    } else if (!host_of(c, d, h)) return BAD_HANDLE;
    bool exact = opt_on(OPT_IO_DIR) && !strpbrk(pattern, "*?<>\"") && pattern[strlen(pattern) - 1] != '.';
    // An exact match consumes the entire search. Use one fresh metadata
    // snapshot, never keep a directory listing or reuse it across calls.
    Look seen;
    bool found = exact && look_in(h, pattern, &seen);
    if (!found) {
        if (stat(h, &st)) return failv(c, errno == ENOTDIR ? 267 : E_NOPATH, BAD_HANDLE);
        if (!S_ISDIR(st.st_mode)) return failv(c, 267, BAD_HANDLE);
    }
    if (exact) {
        char hit[NAME_MAX + 1];
        if (!found && (dir_find(h, pattern, hit, sizeof hit) <= 0 || !look_in(h, hit, &seen)))
            return failv(c, E_NOFILE, BAD_HANDLE);
        const char *leaf = found ? pattern : hit;
#ifdef __ANDROID__
        // Shared storage can accept mismatched case in stat(). Use the
        // directory entry for display, retaining the fresh file metadata.
        size_t base;
        if (found && (under(h, "/storage", &base) || under(h, "/sdcard", &base) ||
                      strstr(h, "/ExternalGame")) &&
            dir_find(h, pattern, hit, sizeof hit) > 0 && strcmp(hit, pattern)) {
            struct stat alternate;
            if (stat_in(h, hit, &alternate) && alternate.st_dev == seen.st.st_dev && alternate.st_ino == seen.st.st_ino)
                leaf = hit;
        }
#endif
        Find *f = calloc(1, sizeof *f);
        if (!f) return failv(c, 8, BAD_HANDLE);
        obj_init(&f->o, OBJ_FIND, find_destroy);
        find_write(out, w, leaf, &seen);
        return handle_new(&f->o);
    }
    char full[PMAX]; bool root = path_full(d, full, sizeof full) && !full[3];
    int n; char **v = dir_list(h, pattern, !root, &n);
    if (!v) { set_errno_err(c); return BAD_HANDLE; }
    Find *f = calloc(1, sizeof *f); obj_init(&f->o, OBJ_FIND, find_destroy);
    f->dir = strdup(h); f->names = v; f->n = n;
    if (!find_step(f, out, w)) { obj_put(&f->o); return failv(c, E_NOFILE, BAD_HANDLE); }
    return handle_new(&f->o);
}
AW(FindFirstFile) { STR(p, 0); return find_first(c, p, P(void, 1), w); }
AW(FindFirstFileEx) { STR(p, 0); if (U32(1) > 1 || U32(3) > 2 || U32(5) & ~7u) return failv(c, E_PARAM, BAD_HANDLE); if (U32(3) == 2) return failv(c, E_NOTSUPPORTED, BAD_HANDLE); return find_first(c, p, P(void, 2), w); } // FindExSearchLimitToDirectories chỉ là gợi ý: NTFS vẫn kể cả tệp
AW(FindNextFile) { Find *f = (Find *)handle_get(arg(c, 0), OBJ_FIND); if (!f) return 0; bool ok = find_step(f, P(void, 1), w); obj_put(&f->o); return ok ? 1 : fail(c, E_NOMOREFILES); }
F(FindClose) { Obj *o = handle_get(arg(c, 0), OBJ_FIND); if (!o) return 0; obj_put(o); return handle_close(arg(c, 0)); }

static bool in_cwd(const struct stat *st) { struct stat d; return S_ISDIR(st->st_mode) && !stat(".", &d) && d.st_ino == st->st_ino && d.st_dev == st->st_dev; }
static bool is_null(const struct stat *st) { return S_ISCHR(st->st_mode); } // NUL và console: không bao giờ được đụng tới nút thiết bị của máy
static u32 do_delete(const char *h, bool dir) {
    struct stat st; FileMeta m; u32 e = 0;
    if (lstat(h, &st)) return path_err(h);
    if (is_null(&st)) return E_PARAM;
    if (dir != !!S_ISDIR(st.st_mode)) return dir ? E_NOTADIR : E_ACCESS;
    if (!S_ISLNK(st.st_mode) && ((!dir && !(st.st_mode & 0222)) || (dir && meta_read(h, -1, &st, &m) && m.attr & FA_RO))) return E_ACCESS;
    if (in_cwd(&st)) return E_SHARING;
    LOCK(file_mu);
    if (pending_at(&st)) e = E_ACCESS;
    else if (!share_ok(&st, A_DELETE, 7) || (!S_ISLNK(st.st_mode) && share_other(h, A_DELETE, 7))) e = E_SHARING;
    else if (!dir && pe_file_mapped(st.st_dev, st.st_ino)) e = E_ACCESS; // DLL, EXE đang chạy: đổi tên được, xóa thì không
    else if (host_remove(h, &st)) e = errno_to_win(errno);
    else gone_all(&st, h);
    UNLOCK(file_mu);
    return e;
}
typedef struct { Cpu *c; u64 fn, data; const i32 *cancel; u64 in, out; } CopyHook; // CopyFileEx: hàm báo tiến độ và cờ hủy. in, out: handle đưa cho hàm đó
// Trả 0 đi tiếp, 1 hủy, 2 dừng. why: 1 bắt đầu một dòng dữ liệu, 0 xong một khối
static u32 copy_note(CopyHook *k, u64 total, u64 done, u32 why) {
    if (!k) return 0;
    if (k->cancel && *(volatile const i32 *)k->cancel) return 1;
    if (!k->fn) return 0;
    u32 r = (u32)guest_call(k->c, k->fn, 9, (u64[]){ total, done, total, done, 1, why, k->in, k->out, k->data });
    if (r == 3) { k->fn = 0; r = 0; } // PROGRESS_QUIET
    return r;
}
static bool forced(const char *what);
static u32 do_copy_hook(const char *a, const char *b, bool keep, CopyHook *hook) {
    struct stat st, dt; FileMeta ma, mb = { 0 }; bool stopped = false;
    int in = open(a, O_RDONLY | O_CLOEXEC | O_NONBLOCK), out = -1;
    if (in < 0) return path_err(a);
    u32 err = 0;
    char tmp[PMAX];
    const char *target = b;
    if (fstat(in, &st)) { err = errno_to_win(errno); goto done; }
    if (!S_ISREG(st.st_mode)) { err = E_ACCESS; goto done; }
    bool ex = !lstat(b, &dt);
    if (!ex && errno != ENOENT) { err = path_err(b); goto done; }
    if (ex && is_null(&dt)) goto done; // chép vào NUL: đọc được là xong
    meta_read(a, in, &st, &ma);
    LOCK(file_mu);
    bool readable = !pending_at(&st) && share_ok(&st, A_READ, 7) && !share_probe(in, 1u << SB_DENY_R);
    UNLOCK(file_mu);
    if (!readable) { err = E_SHARING; goto done; }
    if (ex) {
        if (keep) { err = E_FILEEXISTS; goto done; }
        if (dt.st_ino == st.st_ino && dt.st_dev == st.st_dev) { err = E_SHARING; goto done; }
        if (!S_ISREG(dt.st_mode) || !(dt.st_mode & 0222)) { err = E_ACCESS; goto done; }
        meta_read(b, -1, &dt, &mb);
        if (mb.attr & (FA_HIDDEN | FA_SYSTEM)) { err = E_ACCESS; goto done; }
        if (access(b, W_OK)) { err = errno_to_win(errno); goto done; }
        LOCK(file_mu);
        bool ok = share_ok(&dt, A_WRITE | A_DELETE, 7), dying = pending_at(&dt);
        UNLOCK(file_mu);
        if (dying) { err = E_ACCESS; goto done; }
        if (!ok || share_other(b, A_WRITE | A_DELETE, 7)) { err = E_SHARING; goto done; }
        if (map_holds(dt.st_dev, dt.st_ino, 0)) { err = 1224; goto done; }
        if (!mb.birth) { Look o; if (look_path(b, &o)) mb.birth = o.birth; } // ghi đè giữ giờ tạo của tệp cũ
        // Chỉ thay bản cũ sau khi đã đẩy đủ dữ liệu xuống ổ.
        const char *slash = strrchr(b,'/');
        int n = snprintf(tmp, sizeof tmp, "%.*s.vigil-XXXXXX", slash ? (int)(slash-b+1) : 0, b);
        if (n < 0 || (size_t)n >= sizeof tmp) { err = E_TOOLONG; goto done; }
        target = tmp;
        out = mkostemp(tmp, O_CLOEXEC);
    } else out = open(b, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0666);
    if (out < 0) { err = path_err(b); goto done; }
    struct stat created;
    if (fstat(out, &created)) { err = errno_to_win(errno); close(out); goto done; }
    char *buf = malloc(1 << 18);
    if (!buf) err = E_MEMORY;
    off_t total = 0, told = 0; u32 say = 0;
    if (hook && hook->fn) { hook->in = handle_from_fd(in, 0x80000000u, false); hook->out = handle_from_fd(out, 0xC0000000u, false); }
    if (!err) say = copy_note(hook, (u64)st.st_size, 0, 1);
    while (!err && !say) {
        ssize_t n = read(in, buf, 1 << 18);
        if (n < 0 && errno == EINTR) continue;
        if (n < 0) { err = errno_to_win(errno); break; }
        if (!n) { if (total < st.st_size) err = E_IODEVICE; break; }
        for (ssize_t k = 0; k < n;) {
            ssize_t r = write(out, buf + k, (size_t)(n - k));
            if (r < 0 && errno == EINTR) continue;
            if (r <= 0) { err = r ? errno_to_win(errno) : E_DISKFULL; break; }
            k += r;
            total += r;
        }
        if (!err && hook && (total - told >= 1 << 20 || total >= st.st_size)) { told = total; say = copy_note(hook, (u64)st.st_size, (u64)total, 0); }
    }
    if (hook && hook->fn) { handle_close(hook->in); handle_close(hook->out); }
    if (!err && say) { err = 1235; stopped = say == 2 && !ex; } // hủy thì bỏ bản chép, dừng thì để phần đã chép lại
    free(buf);
    if (!err && forced("copy-unplug")) err = errno_to_win(ENODEV);
    if (!err && forced("copy-ro")) err = errno_to_win(EROFS);
    if (!err) {
        futimens(out, (struct timespec[2]){ st.st_atim, st.st_mtim });
        struct stat now; if (ex) fchmod(out, (dt.st_mode & 0777) | 0200);
        if (!fstat(out, &now)) {
            FileMeta mo = { META_MAGIC, (ma.attr & FA_SET) | FA_ARCHIVE, ex ? mb.birth : 0, ma.write && ma.host_write == ts_ft(st.st_mtim) ? ma.write : 0, ts_ft(now.st_mtim) };
            if (!mo.write) mo.host_write = 0;
            meta_write(target, out, &now, &mo, !(st.st_mode & 0222));
        }
        if (fsync(out)) err = errno_to_win(errno);
    }
    if (close(out) && !err) err = errno_to_win(errno);
    struct stat current;
    if (lstat(target, &current) || current.st_dev != created.st_dev || current.st_ino != created.st_ino) {
        if (!err) err = 1167;
        goto done;
    }
    if (!err && ex) {
        struct stat now;
        if (lstat(b,&now)) err = path_err(b);
        else if (now.st_dev != dt.st_dev || now.st_ino != dt.st_ino) err = E_SHARING;
        else if (rename(tmp,b)) err = path_err(b);
    }
    if (err && !stopped) unlink(target);
    if (!err && ma.attr & META_STREAMS) streams_follow(a, b, false);
done:
    close(in);
    return err;
}
static u32 do_copy(const char *a, const char *b, bool keep) { return do_copy_hook(a, b, keep, NULL); }
enum { MOVE_OVER_OPEN = 0x10000, MOVE_OWN = 0x20000 }; // thay được tệp đang có người mở (ReplaceFile). Nguồn là handle đã có quyền xóa
static u32 do_move(const char *a, const char *b, u32 flags) {
    struct stat st, dt; FileMeta m; bool over = false;
    if (lstat(a, &st)) return path_err(a);
    if (is_null(&st)) return E_PARAM;
    if (in_cwd(&st)) return E_SHARING;
    if (S_ISDIR(st.st_mode)) { // thư mục còn tệp mở bên trong, hoặc chứa thư mục hiện tại: không đổi tên được
        char d[PMAX], real[PMAX]; size_t n = strlen(a);
        LOCK(file_mu); bool busy = open_under(a); UNLOCK(file_mu);
        if (busy || (getcwd(d, sizeof d) && ((!strncmp(d, a, n) && d[n] == '/') || (realpath(a, real) && !strncmp(d, real, n = strlen(real)) && d[n] == '/')))) return E_ACCESS;
    }
    if (!lstat(b, &dt) && !(dt.st_ino == st.st_ino && dt.st_dev == st.st_dev)) {
        if (!(flags & 1)) return E_EXISTS;
        if (S_ISDIR(dt.st_mode) || !(dt.st_mode & 0222) || is_null(&dt)) return E_ACCESS;
        LOCK(file_mu); bool ok = !pending_at(&dt) && share_ok(&dt, A_DELETE, 7) && (flags & MOVE_OVER_OPEN || !open_any(&dt)); UNLOCK(file_mu);
        if (!ok || share_other(b, A_DELETE, 7) || map_holds(dt.st_dev, dt.st_ino, 0) || pe_file_mapped(dt.st_dev, dt.st_ino)) return E_ACCESS;
        over = true;
    }
    LOCK(file_mu); bool ok = share_ok(&st, A_DELETE, 7), dying = pending_at(&st); UNLOCK(file_mu);
    if (dying) return E_ACCESS;
    if (!ok || (!(flags & MOVE_OWN) && !S_ISLNK(st.st_mode) && share_other(a, A_DELETE, 7))) return E_SHARING;
    const bool streams = meta_read(a, -1, &st, &m) && m.attr & META_STREAMS;
    char aside[PMAX]; const bool swap = over && S_ISDIR(st.st_mode); // thư mục thay cho tệp: rename của Linux không nhận, nên dời tệp cũ ra trước rồi mới bỏ
    if (swap && ((size_t)snprintf(aside, sizeof aside, "%s.vigil-old", b) >= sizeof aside || !access(aside, F_OK) || rename(b, aside))) return E_ACCESS;
    int moved = rename(a, b);
    if (swap) { if (moved) { const int e = errno; rename(aside, b); errno = e; } else unlink(aside); }
    if (!moved) {
        if (over) { LOCK(file_mu); gone_all(&dt, b); UNLOCK(file_mu); }
        if (streams) streams_follow(a, b, true);
        LOCK(file_mu); for (File *g = files.next; g != &files; g = g->next) if (g->host && g->ino == st.st_ino && g->dev == st.st_dev) { free(g->host); g->host = strdup(b); } UNLOCK(file_mu);
        return 0;
    }
    if (errno != EXDEV || S_ISDIR(st.st_mode) || !(flags & 2)) return path_err(b);
    u32 e = do_copy(a, b, !(flags & 1));
    if (!e) {
        char dir[PMAX];
        snprintf(dir, sizeof dir, "%s", b);
        char *slash = strrchr(dir, '/');
        if (slash) slash[slash == dir] = 0;
        int fd = open(slash ? dir : ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        if (fd < 0) return errno_to_win(errno);
        if (fsync(fd)) e = errno_to_win(errno);
        close(fd);
        if (!e && lstat(a, &dt)) e = path_err(a);
        if (!e && (st.st_dev != dt.st_dev || st.st_ino != dt.st_ino)) e = E_SHARING;
        if (!e && unlink(a)) e = errno_to_win(errno);
    }
    return e;
}
// Cho cmd nhỏ và SHFileOperation: đường dẫn kiểu Windows, trả mã lỗi
static u32 tree_delete(const char *h) {
    struct stat top; if (lstat(h, &top) || !S_ISDIR(top.st_mode)) return do_delete(h, true); // liên kết: không được đi vào xóa ruột của đích
    DIR *d = opendir(h); u32 r = 0;
    for (struct dirent *e; d && (e = readdir(d));) {
        char b[PMAX]; struct stat st;
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        snprintf(b, sizeof b, "%s/%s", h, e->d_name);
        if (lstat(b, &st)) continue;
        u32 k = S_ISDIR(st.st_mode) ? tree_delete(b) : do_delete(b, false); if (k) r = k;
    }
    if (d) closedir(d);
    return r ? r : do_delete(h, true);
}
static u32 fs_two(const char *a, const char *b, char *ha, char *hb, bool rename_) { // b là thư mục thì giữ tên của a
    char t[PMAX * 2]; struct stat st;
    if (!path_host(a, ha, PMAX)) return E_NOPATH;
    const char *base = a; for (const char *q = a; *q; q++) if (is_sep(*q) || *q == ':') base = q + 1;
    if (rename_ && !strpbrk(b, "\\/:")) { snprintf(t, sizeof t, "%.*s%s", (int)(base - a), a, b); return path_host(t, hb, PMAX) ? 0 : E_NOPATH; }
    if (!path_host(b, hb, PMAX)) return E_NOPATH;
    if (!stat(hb, &st) && S_ISDIR(st.st_mode)) { snprintf(t, sizeof t, "%s\\%s", b, base); if (!path_host(t, hb, PMAX)) return E_NOPATH; }
    return 0;
}
u32 fs_mkdir(const char *p) { char h[PMAX]; if (!path_host(p, h, sizeof h)) return E_NOPATH; struct stat st; if (!stat(h, &st)) return E_EXISTS; mkdirs(h); return stat(h, &st) ? E_ACCESS : 0; }
u32 fs_delete(const char *p, bool dir, bool tree) { char h[PMAX]; if (!path_host(p, h, sizeof h) || strlen(h) <= strlen(vg_root) + 1) return E_NOPATH; return tree ? tree_delete(h) : do_delete(h, dir); }
static u32 dir_copy(const char *a, const char *b, int depth) { // hai đường dẫn của máy
    struct stat st; if (stat(a, &st)) return path_err(a);
    if (!S_ISDIR(st.st_mode)) return do_copy(a, b, false);
    size_t n = strlen(a); if (depth > 100 || (!strncmp(a, b, n) && (b[n] == '/' || !b[n]))) return E_PARAM; // chép vào chính nó
    mkdirs(b); int k = 0; char **v = dir_list(a, "*", false, &k); u32 e = 0; if (!v) return errno_to_win(errno);
    for (int i = 0; i < k && !e; i++) { char *x = NULL, *y = NULL; if (asprintf(&x, "%s/%s", a, v[i]) > 0 && asprintf(&y, "%s/%s", b, v[i]) > 0) e = dir_copy(x, y, depth + 1); free(x); free(y); }
    names_free(v, k); return e;
}
u32 fs_copy(const char *a, const char *b) { char x[PMAX], y[PMAX]; u32 e = fs_two(a, b, x, y, false); return e ? e : do_copy(x, y, false); }
static u32 fs_copy_tree(const char *a, const char *b) { char x[PMAX], y[PMAX]; u32 e = fs_two(a, b, x, y, false); return e ? e : dir_copy(x, y, 0); }
u32 fs_move(const char *a, const char *b, bool rename_) { char x[PMAX], y[PMAX]; u32 e = fs_two(a, b, x, y, rename_); return e ? e : do_move(x, y, 3); }
#define HOST(v, i) char v[PMAX]; STR(p_##v, i); if (!host_of(c, p_##v, v)) return 0
#define RET(e) do { u32 e_ = (e); return e_ ? fail(c, e_) : 1; } while (0)
AW(DeleteFile) { HOST(h, 0); struct stat st; if (bad_name(p_h)) return fail(c, E_NAME); if (is_sep(p_h[strlen(p_h) - 1]) && !stat(h, &st) && !S_ISDIR(st.st_mode)) return fail(c, E_NOTADIR); RET(do_delete(h, false)); }
AW(RemoveDirectory) { HOST(h, 0); if (bad_name(p_h)) return fail(c, E_NAME); RET(do_delete(h, true)); }
static u64 make_dir(Cpu *c, int i, bool w) {
    { STR(p, i); if (p && bad_name(p)) return fail(c, E_NAME);
      if (p && legacy_device(p)) return fail(c, E_NOTADIR);
      if (p && path_device(p) == DEV_NUL) return 1; // Windows 11 nói được mà không tạo gì
      if (p && *p && p[1] == ':' && is_sep(p[2]) && !p[3] && ((p[0] | 32) == 'c' || (p[0] | 32) == 'z')) return fail(c, E_ACCESS); }
    HOST(h, i);
    if (!mkdir(h, 0777)) return 1;
    return fail(c, errno == EEXIST ? E_EXISTS : errno == ENOENT || errno == ENOTDIR ? E_NOPATH : errno_to_win(errno));
}
AW(CreateDirectory) { return make_dir(c, 0, w); }
AW(CreateDirectoryEx) {
    // Windows opens the template first, even when the destination exists.
    STR(src, 0);
    if (src && bad_name(src)) return fail(c, E_NAME);
    char h[PMAX]; struct stat st;
    if (!host_mode(c, src, h, true)) return 0;
    if (stat(h, &st)) return fail(c, path_err(h));
    if (!S_ISDIR(st.st_mode)) return fail(c, E_NOTADIR);
    STR(dst, 1);
    if (dst && !cmpi(src, dst)) return fail(c, E_NAME);
    return make_dir(c, 1, w);
}
// Đích chỉ khác nguồn ở hoa thường: path_host trả về đúng tên cũ, nên phải lấy lại chữ mà chương trình gõ
static void typed_case(const char *win, char *host) {
    char f[PMAX]; if (path_device(win) || !path_full(win, f, sizeof f)) return;
    char *leaf = strrchr(f, '\\'), *old = strrchr(host, '/');
    if (leaf && old && leaf[1] && !cmpi(leaf + 1, old + 1) && strlen(leaf + 1) < PMAX - (size_t)(old + 1 - host)) strcpy(old + 1, leaf + 1);
}
static u64 move_win(Cpu *c, bool w, u32 flags) {
    HOST(a, 0);
    if (!arg(c, 1)) { if (!(flags & 4)) return fail(c, E_NOPATH); return 1; } // bit 4: xóa khi khởi động lại, bỏ qua
    if ((flags & 6) == 6) return fail(c, E_PARAM);
    HOST(b, 1); struct stat st, dt;
    if (bad_name(p_a) || bad_name(p_b)) return fail(c, E_NAME);
    if (!lstat(a, &st) && !lstat(b, &dt) && st.st_ino == dt.st_ino && st.st_dev == dt.st_dev && !strcasecmp(a, b)) typed_case(p_b, b);
    RET(do_move(a, b, flags & 3));
}
AW(MoveFile) { return move_win(c, w, 2); }
AW(MoveFileEx) { return move_win(c, w, U32(2)); }
AW(MoveFileWithProgress) { return move_win(c, w, U32(4)); }
#define READ_HOST(v, i) char v[PMAX]; { STR(p_##v, i); if (!host_mode(c, p_##v, v, true)) return 0; }
AW(CopyFile) { READ_HOST(a, 0); HOST(b, 1); if (bad_name(p_b)) return fail(c, E_NAME); RET(do_copy(a, b, U32(2))); }
AW(CopyFileEx) { READ_HOST(a, 0); HOST(b, 1); if (bad_name(p_b)) return fail(c, E_NAME); CopyHook k = { c, arg(c, 2), arg(c, 3), P(i32, 4), 0, 0 }; RET(do_copy_hook(a, b, U32(5) & 1, k.fn || k.cancel ? &k : NULL)); }
#undef READ_HOST
AW(ReplaceFile) { // tệp mới nhận tên, thuộc tính và giờ tạo của tệp cũ
    HOST(a, 0); HOST(b, 1); Look old; struct stat st;
    if (!look_path(a, &old)) return fail(c, path_err(a));
    if (stat(b, &st)) return fail(c, path_err(b));
    if (!S_ISREG(old.st.st_mode) || !S_ISREG(st.st_mode) || old.attr & FA_RO) return fail(c, E_ACCESS);
    LOCK(file_mu); bool dying = pending_at(&old.st) || pending_at(&st), ok = share_ok(&old.st, A_READ | A_DELETE, 7) && share_ok(&st, A_READ | A_WRITE | A_DELETE, 7); UNLOCK(file_mu);
    if (dying) return fail(c, E_ACCESS);
    if (!ok || share_other(a, A_READ | A_DELETE, 7) || share_other(b, A_READ | A_WRITE | A_DELETE, 7)) return fail(c, E_SHARING);
    if (arg(c, 2)) { HOST(k, 2); struct stat ks; if (!lstat(k, &ks) && S_ISREG(ks.st_mode) && ks.st_mode & 0222) attr_store(k, -1, &ks, FA_ARCHIVE); u32 e = do_copy(a, k, false); if (e) return fail(c, e); }
    u32 e = do_move(b, a, 1 | MOVE_OVER_OPEN); if (e) return fail(c, e);
    if (!lstat(a, &st)) { FileMeta m; meta_read(a, -1, &st, &m); m.attr = (m.attr & META_STREAMS) | (old.attr & FA_SET) | FA_ARCHIVE; m.birth = old.birth; meta_write(a, -1, &st, &m, false); }
    return 1;
}
// Android cấm app tạo liên kết cứng, thẻ nhớ FAT thì không có thứ đó: báo như ổ FAT của Windows để chương trình tự chép. Thư mục không có quyền ghi thì vẫn là "bị từ chối".
static bool link_barred(const char *to, const char *from) { char d[PMAX]; struct stat st; snprintf(d, sizeof d, "%s", to); char *s = strrchr(d, '/'); if (!s) return false; s[s == d] = 0; return !access(d, W_OK | X_OK) && !stat(from, &st) && S_ISREG(st.st_mode); }
AW(CreateHardLink) { HOST(a, 0); HOST(b, 1); struct stat ls; if (stat(a, &ls) && path_err(a) == E_NOPATH) return fail(c, E_NOPATH); if (!forced("link") && !link(b, a)) return 1; int e = forced("link") ? EACCES : errno; if ((e == EPERM || e == EACCES || e == EOPNOTSUPP) && link_barred(a, b)) return fail(c, E_FUNCTION); return fail(c, e == ENOENT ? path_err(b) : errno_to_win(e)); }
AW(CreateSymbolicLink) { return fail(c, E_NOPRIV); }
static bool stat_plain(const char *p, struct stat *st) { char f[PMAX], h[PMAX]; return p && *p && opt_on(OPT_IO_DIR) && !path_device(p) && path_plain(p, f, h, sizeof h, true, NULL) >= 0 && !stat(h, st); } // gõ đúng tên thì một lời gọi là đủ
static bool look_plain(const char *p, Look *o) { char f[PMAX], h[PMAX]; u64 b; if (!p || !*p || !opt_on(OPT_IO_DIR) || path_device(p) || path_plain(p, f, h, sizeof h, true, NULL) < 0 || stat_birth(AT_FDCWD, h, 0, &o->st, &b)) return false; look_fill(o, b, h, -1); return true; }
static u64 attr_impl(Cpu *c, const char *p) {
    char h[PMAX]; struct stat st;
    if (p && bad_name(p)) return failv(c, E_NAME, BAD32);
    if (!stat_plain(p, &st)) {
        if (!host_mode(c, p, h, true)) return BAD32;
        if (stat(h, &st) && lstat(h, &st)) return failv(c, path_err(h), BAD32);
    } else *h = 0;
    if (!S_ISDIR(st.st_mode) && is_sep(p[strlen(p) - 1])) return failv(c, E_NOTADIR, BAD32);
    if (is_null(&st)) return FA_ARCHIVE;
    if (pending_look(&st)) return failv(c, E_ACCESS, BAD32);
    FileMeta m; if (st.st_mode & S_ISVTX && !*h && !host_mode(c, p, h, true)) return BAD32;
    meta_read(h, -1, &st, &m);
    return attr_from(&st, &m);
}
AW(GetFileAttributes) {
    STR(p, 0);
    u64 result = attr_impl(c, p);
    hyp_file_event(p, "probe", 0, result == BAD32 ? get_err(c) : 0);
    return result;
}
static u64 attr_implEx(Cpu *c, const char *p) {
    char h[PMAX]; Look st;
    if (U32(1) || (p && path_device(p))) return fail(c, E_PARAM);
    if (p && bad_name(p)) return fail(c, E_NAME);
    if (!look_plain(p, &st)) {
        if (!host_mode(c, p, h, true)) return 0;
        if (!look_path(h, &st)) return fail(c, path_err(h));
    }
    if (!S_ISDIR(st.st.st_mode) && is_sep(p[strlen(p) - 1])) return fail(c, E_NOTADIR);
    if (pending_look(&st.st)) return fail(c, E_ACCESS);
    *P(AttrData, 2) = attr_data(&st); return 1;
}
AW(GetFileAttributesEx) {
    STR(p, 0);
    u64 result = attr_implEx(c, p);
    hyp_file_event(p, "probeEx", 0, result == 0 ? get_err(c) : 0);
    return result;
}
AW(SetFileAttributes) {
    HOST(h, 0); struct stat st; u32 a = U32(1);
    if (bad_name(p_h)) return fail(c, E_NAME);
    if (stat(h, &st)) return fail(c, path_err(h));
    if (is_null(&st)) return fail(c, E_PARAM);
    if (S_ISDIR(st.st_mode) && a & FA_TEMP) return fail(c, E_PARAM);
    if (pending_look(&st)) return fail(c, E_ACCESS);
    int e = attr_store(h, -1, &st, a); if (e) return fail(c, errno_to_win(e));
    if (st.st_mode & S_ISVTX) { LOCK(file_mu); for (File *g = files.next; g != &files; g = g->next) if (same_file(g, &st)) ((FileX *)g)->meta = true; UNLOCK(file_mu); }
    return 1;
}

// GetFileInformationByHandleEx
static u64 dir_info(Cpu *c, File *f, u32 cls, u8 *out, u32 cap) {
    const bool restart = cls == 11 || cls == 15 || cls == 20; const u32 name_at = cls == 14 || cls == 15 ? 68 : cls == 19 || cls == 20 ? 88 : 104; u32 used = 0; u8 *last = NULL; // FILE_FULL_DIR_INFO, FILE_ID_EXTD_DIR_INFO, FILE_ID_BOTH_DIR_INFO
    if (!f->dir) return fail(c, E_PARAM);
    if (restart || !f->names) { names_free(f->names, f->name_n); f->name_i = f->name_n = 0; f->names = dir_list(f->host, "*", true, &f->name_n); }
    for (; f->name_i < f->name_n; f->name_i++) {
        const char *s = f->names[f->name_i]; Look st; u32 n = (u32)a2w(s, -1, NULL, 0) * 2;
        if (!look_in(f->host, s, &st)) continue;
        if (used + name_at + n + 2 > cap) { if (!last) return fail(c, E_MOREDATA); break; }
        u8 *e = out + used; memset(e, 0, name_at);
        if (last) *(u32 *)last = (u32)(e - last);
        u64 *q = (u64 *)e; q[1] = st.birth; q[2] = st.access; q[3] = st.write; q[4] = ts_ft(st.st.st_ctim); q[5] = S_ISDIR(st.st.st_mode) ? 0 : (u64)st.st.st_size; q[6] = (u64)st.st.st_blocks * 512;
        *(u32 *)(e + 56) = st.attr; *(u32 *)(e + 60) = n;
        if (name_at == 104) *(u64 *)(e + 96) = st.st.st_ino; else if (name_at == 88) *(u64 *)(e + 72) = st.st.st_ino;
        a2w(s, -1, (u16 *)(e + name_at), n / 2 + 1);
        last = e; used = (used + name_at + n + 7) & ~7u;
    }
    return last ? 1 : fail(c, E_NOMOREFILES);
}
// The NT and Win32 queries return the same layouts. Guest buffers can be unaligned.
static void file_basic_info(u8 *out, const Look *o) {
    const u64 info[5] = { o->birth, o->access, o->write, ts_ft(o->st.st_ctim), o->attr };
    memcpy(out, info, sizeof info);
}
static void file_standard_info(u8 *out, const Look *o, const File *f) {
    const FileX *x = (const FileX *)f; const u64 room = (u64)o->st.st_blocks * 512, size[2] = { room > x->reserve ? room : x->reserve, f->dir ? 0 : (u64)o->st.st_size };
    const u32 links = f->dir ? 1 : (u32)o->st.st_nlink - (x->pend && o->st.st_nlink);
    memcpy(out, size, sizeof size);
    memcpy(out + 16, &links, sizeof links);
    out[20] = x->pend || x->gone;
    out[21] = f->dir;
    out[22] = out[23] = 0;
}
static u32 stream_info(const File *f, const Look *o, u8 *out, u32 cap) { // FILE_STREAM_INFORMATION
    if (f->dir || !f->host) return E_EOF;
    FileMeta m; int n = 0; char **v = meta_read(f->host, f->fd, &o->st, &m) && m.attr & META_STREAMS ? streams_list(f->host, &n) : NULL; u32 used = 0, err = 0; u8 *last = NULL;
    for (int i = -1; i < n && !err; i++) {
        char name[NAME_MAX + 16]; struct stat st = o->st; u16 t[NAME_MAX + 16];
        if (i < 0) strcpy(name, "::$DATA"); else { char p[PMAX]; snprintf(p, sizeof p, "%s:%s", f->host, v[i]); if (stat(p, &st)) continue; snprintf(name, sizeof name, ":%s:$DATA", v[i]); }
        const u32 k = (u32)a2w(name, -1, t, sizeof t / 2) * 2; if (used + 24 + k > cap) { err = E_MOREDATA; break; }
        u8 *e = out + used; const u64 q[2] = { (u64)st.st_size, (u64)st.st_blocks * 512 }; const u32 zero = 0;
        if (last) { const u32 step = (u32)(e - last); memcpy(last, &step, 4); }
        memcpy(e, &zero, 4); memcpy(e + 4, &k, 4); memcpy(e + 8, q, 16); memcpy(e + 24, t, k);
        last = e; used = (used + 24 + k + 7) & ~7u;
    }
    names_free(v, n); return err;
}
F(GetFileInformationByHandleEx) {
    u32 cls = U32(1), cap = U32(3); u8 *o = P(u8, 2); File *f; Look st; u64 r = 1;
    if (!file_look(c, arg(c, 0), &st, &f)) return 0;
    static const u8 need[24] = { [0] = 40, [1] = 24, [2] = 8, [7] = 32, [8] = 16, [9] = 8, [10] = 112, [11] = 112, [14] = 72, [15] = 72, [16] = 28, [17] = 4, [18] = 24, [19] = 96, [20] = 96, [23] = 4 };
    if (cls < 24 && need[cls] > cap) r = fail(c, E_BADLENGTH);
    else switch (cls) {
    case 0: file_basic_info(o, &st); break;
    case 1: file_standard_info(o, &st, f); break;
    case 2: {
        char p[PMAX]; path_win(f->host ? f->host : "/", p, sizeof p); u32 n = (u32)a2w(p + 2, -1, NULL, 0); // không kèm chữ ổ đĩa
        *(u32 *)o = n * 2;
        if (cap < 4 + n * 2) r = fail(c, E_MOREDATA); else { u16 *t = a2w_dup(p + 2); memcpy(o + 4, t, n * 2); free(t); }
        break;
    }
    case 7: { u32 e = stream_info(f, &st, o, cap); if (e) r = fail(c, e); break; }
    case 8: { const u64 size = f->dir ? 0 : (u64)st.st.st_size; memset(o, 0, 16); memcpy(o, &size, 8); break; }
    case 9: ((u32 *)o)[0] = st.attr; ((u32 *)o)[1] = 0; break;
    case 23: memset(o, 0, 4); break; // FILE_CASE_SENSITIVE_INFO: không phân biệt
    case 10: case 11: case 14: case 15: case 19: case 20: r = dir_info(c, f, cls, o, cap); break;
    case 16: { // FILE_STORAGE_INFO. Same virtual sectors as GetDiskFreeSpace.
        if (f->type != FT_DISK) { r = fail(c, E_PARAM); break; }
        const u32 geometry[7] = { 512, 4096, 4096, 4096, 3, 0, 0 };
        memcpy(o, geometry, sizeof geometry);
        break;
    }
    case 17: { // FILE_ALIGNMENT_INFO.AlignmentRequirement is a mask.
        if (f->type != FT_DISK) { r = fail(c, E_PARAM); break; }
        const u32 mask = 3;
        memcpy(o, &mask, sizeof mask);
        break;
    }
    case 18: memset(o, 0, 24); ((u64 *)o)[0] = volume_serial(st.st.st_dev); ((u64 *)o)[1] = st.st.st_ino; break;
    default: r = fail(c, E_PARAM);
    }
    obj_put(&f->o); return r;
}
F(SetFileInformationByHandle) {
    u32 cls = U32(1), n = U32(3); u8 *in = P(u8, 2); File *f = file_get(c, arg(c, 0), 0); u64 r = 1;
    if (!f) return 0;
    switch (cls) {
    case 0: {
        u64 q[4]; u32 a; struct stat st; if (n < 40) { r = fail(c, E_BADLENGTH); break; }
        memcpy(q, in, sizeof q); memcpy(&a, in + 32, 4);
        if (!(f->access & 0x100)) { r = fail(c, E_ACCESS); break; }
        if (a & FA_TEMP && f->dir) { r = fail(c, E_PARAM); break; }
        r = file_times(c, f, q[0], q[1], q[2]);
        if (r && a && f->type == FT_DISK && !fstat(f->fd, &st)) { attr_store(f->host, f->fd, &st, a); ((FileX *)f)->meta = st.st_mode & S_ISVTX; }
        break;
    }
    case 3: case 22: { // FILE_RENAME_INFO: cờ, RootDirectory, độ dài byte, tên
        const u32 at = WOW_ON ? 8 : 16; u32 len, e = E_NOPATH; u64 dir = 0; if (n < at + 6) { r = fail(c, E_BADLENGTH); break; }
        if (!(f->access & A_DELETE)) { r = fail(c, E_ACCESS); break; }
        memcpy(&len, in + at, 4); if (WOW_ON) dir = *(u32 *)(in + 4); else memcpy(&dir, in + 8, 8);
        if (len > n - at - 4) { r = fail(c, E_PARAM); break; }
        char *p = w2a_dup((u16 *)(in + at + 4), len / 2), h[PMAX], full[PMAX * 2] = ""; struct stat st, dt;
        if (!strncmp(p, "\\??\\", 4)) p[1] = '\\'; // tên kiểu NT
        File *base = dir ? (File *)handle_get(dir, OBJ_FILE) : NULL;
        if (base && base->host) { path_win(base->host, full, sizeof full - 1); strcat(full, "\\"); }
        if (base) obj_put(&base->o);
        snprintf(full + strlen(full), sizeof full - strlen(full), "%s", p);
        if (bad_name(full)) e = E_NAME;
        else if (f->host && path_host(full, h, sizeof h)) {
            u32 sh = f->share; f->share = 7;
            if (!lstat(f->host, &st) && !lstat(h, &dt) && st.st_ino == dt.st_ino && st.st_dev == dt.st_dev && !strcasecmp(f->host, h)) typed_case(full, h);
            char from[PMAX]; snprintf(from, sizeof from, "%s", f->host); e = do_move(from, h, (in[0] & 1) | MOVE_OWN); f->share = sh;
        }
        free(p); if (e) r = fail(c, e);
        break;
    }
    case 4: case 21: { // đánh dấu xóa: mất khi handle cuối đóng; kiểu POSIX (bit 1) mất ngay
        u32 fl = cls == 4 ? in[0] : *(u32 *)in; struct stat st; FileMeta m; int n = 0;
        if (!(f->access & A_DELETE)) { r = fail(c, E_ACCESS); break; }
        if ((fl & 1) && f->dir) { char **v = dir_list(f->host, "*", false, &n); if (v) names_free(v, n); if (n) { r = fail(c, E_NOTEMPTY); break; } }
        if ((fl & 1) && !fstat(f->fd, &st) && (!(st.st_mode & 0222) || (f->dir && meta_read(f->host, f->fd, &st, &m) && m.attr & FA_RO)) && !(fl & 0x10)) { r = fail(c, E_ACCESS); break; }
        if (!f->host || ((FileX *)f)->gone) break;
        st.st_dev = f->dev; st.st_ino = f->ino; LOCK(file_mu);
        if (cls == 21 && (fl & 3) == 3) { struct stat now; if (!lstat(f->host, &now) && same_file(f, &now) && host_remove(f->host, &now)) { set_errno_err(c); r = 0; } else gone_all(&st, f->host); }
        else pend_all(&st, fl & 1);
        UNLOCK(file_mu);
        break;
    }
    case 5: case 6: { // dung lượng cấp trước, cuối tệp
        i64 v; struct stat st; if (n < 8) { r = fail(c, E_BADLENGTH); break; }
        memcpy(&v, in, 8);
        if (!(f->access & A_WRITE)) r = fail(c, E_ACCESS);
        else if (v < 0) r = fail(c, E_PARAM);
        else if (fstat(f->fd, &st)) { set_errno_err(c); r = 0; }
        else if (cls == 5 && v >= st.st_size) { ((FileX *)f)->reserve = v > st.st_size ? (u64)v : 0; if (v > st.st_size) (void)!fallocate(f->fd, FALLOC_FL_KEEP_SIZE, 0, v); } // xin trước chỗ liền trên đĩa; hệ tệp không làm được thì thôi
        else if (map_holds(f->dev, f->ino, (u64)v)) r = fail(c, 1224);
        else if (ftruncate(f->fd, v)) { set_errno_err(c); r = 0; }
        else { if (cls == 5) ((FileX *)f)->reserve = 0; file_written(f); }
        break;
    }
    case 12: break;
    default: r = fail(c, E_PARAM);
    }
    obj_put(&f->o); return r;
}
static bool fd_dos_path(int fd, const char *host, char *out, size_t cap) {
    char link[64], h[PMAX];
    snprintf(link, sizeof link, "/proc/self/fd/%d", fd);
    ssize_t n = readlink(link, h, sizeof h - 1);
    if (n > 0 && (size_t)n < sizeof h - 1) h[n] = 0;
    else if (host) snprintf(h, sizeof h, "%s", host);
    else return false;
    if (h[0] != '/' || !strncmp(h, "/memfd:", 7)) return false;
    path_win(h, out, cap);
    return true;
}
static bool volume_path(const char *dos, u32 volume, char *out, size_t cap) {
    if (!dos[0] || dos[1] != ':') return false;
    int d = dos[0] & ~32;
    const char *prefix = volume == 1 ? drive_volume(d) : volume == 2 ? drive_device(d) : volume == 4 ? "" : "\\\\?\\";
    if (!prefix) return false;
    int n = snprintf(out, cap, "%s%s", prefix, volume ? dos + 2 : dos);
    return n > 0 && (size_t)n < cap;
}
AW(GetFinalPathNameByHandle) {
    u32 flags = U32(3), volume = flags & 7;
    if ((flags & ~15u) || (volume & (volume - 1))) return fail(c, E_PARAM);
    File *f = file_get(c, arg(c, 0), 0);
    if (!f) return 0;
    char dos[PMAX + 4], path[PMAX + 64];
    bool found = fd_dos_path(f->fd, f->host, dos, sizeof dos);
    obj_put(&f->o);
    if (!found || !volume_path(dos, volume, path, sizeof path)) return fail(c, E_NOFILE);
    return str_out(P(void, 1), U32(2), path, w);
}

// Ổ đĩa
static int drive_of(const char *p) { return p && p[0] && p[1] == ':' ? p[0] & ~32 : 0; }
AW(GetDriveType) { STR(p, 0); if (!p) return 3; if (path_extended(p)) p += 4; int d = drive_of(p); if (!d && is_sep(p[0]) && !p[1]) return 3; if (d != 'C' && d != 'Z') return 1; if (!p[2] || (is_sep(p[2]) && !p[3])) return 3; char h[PMAX]; struct stat st; return is_sep(p[strlen(p) - 1]) && path_host(p, h, sizeof h) && !stat(h, &st) && S_ISDIR(st.st_mode) ? 3 : 1; }
F(GetLogicalDrives) { return 1u << 2 | 1u << 25; }
AW(GetLogicalDriveStrings) {
    static const char s[] = "C:\\\0Z:\\\0"; u32 cap = U32(0);
    if (cap < sizeof s + 0u || !arg(c, 1)) return sizeof s;
    for (u32 i = 0; i < sizeof s; i++) { if (w) P(u16, 1)[i] = (u8)s[i]; else P(char, 1)[i] = s[i]; }
    return sizeof s - 1;
}
static bool disk_free(Cpu *c, const char *p, struct statvfs *s, u32 *serial) {
    char h[PMAX]; if (!p) p = "."; 
    if (!host_of(c, p, h)) return false;
    // Windows disk-space queries require an existing directory. statvfs
    // alone accepts regular files and would report the containing volume.
    struct stat st;
    if (stat(h, &st)) {
        set_err(c, errno == ENOENT || errno == ENOTDIR ? E_NOPATH : errno_to_win(errno));
        return false;
    }
    if (!S_ISDIR(st.st_mode)) { set_err(c, E_NOTADIR); return false; }
    if (statvfs(h, s)) { set_err(c, path_err(h)); return false; }
    if (serial) *serial = volume_serial(st.st_dev);
    return true;
}
AW(GetDiskFreeSpaceEx) {
    STR(p, 0); struct statvfs s; if (!disk_free(c, p, &s, NULL)) return 0;
    if (P(u64, 1)) *P(u64, 1) = (u64)s.f_bavail * s.f_frsize;
    if (P(u64, 2)) *P(u64, 2) = (u64)s.f_blocks * s.f_frsize;
    if (P(u64, 3)) *P(u64, 3) = (u64)s.f_bfree * s.f_frsize;
    return 1;
}
AW(GetDiskFreeSpace) {
    STR(p, 0); struct statvfs s; if (!disk_free(c, p, &s, NULL)) return 0;
    u64 per = 8 * 512, f = (u64)s.f_bavail * s.f_frsize / per, t = (u64)s.f_blocks * s.f_frsize / per;
    if (P(u32, 1)) *P(u32, 1) = 8;
    if (P(u32, 2)) *P(u32, 2) = 512;
    if (P(u32, 3)) *P(u32, 3) = f > 0x7fffffff ? 0x7fffffff : (u32)f;
    if (P(u32, 4)) *P(u32, 4) = t > 0x7fffffff ? 0x7fffffff : (u32)t;
    return 1;
}
static u64 volume_info(Cpu *c, bool w, int drive, u32 serial, const struct statvfs *volume) {
    if (P(void, 1)) str_out(P(void, 1), U32(2), drive == 'C' ? "Vigil" : "Host", w);
    if (P(u32, 3)) *P(u32, 3) = serial;
    if (P(u32, 4)) *P(u32, 4) = 255;
    if (P(u32, 5)) *P(u32, 5) = (0x3E706FF & ~0x80000u) | ((volume->f_flag & ST_RDONLY) ? 0x80000u : 0);
    if (P(void, 6)) str_out(P(void, 6), U32(7), "NTFS", w);
    if ((P(void, 1) && U32(2) <= strlen(drive == 'C' ? "Vigil" : "Host")) || (P(void, 6) && U32(7) < 5)) return fail(c, E_BADLENGTH);
    return 1;
}
AW(GetVolumeInformation) {
    STR(p, 0); char full[PMAX];
    if (!path_full(p ? p : ".", full, sizeof full)) return fail(c, E_NOPATH);
    if (!p) full[3] = 0;
    else if (full[3]) return fail(c, is_sep(p[strlen(p) - 1]) ? 144 : E_NAME); // chỉ nhận gốc của ổ
    struct statvfs volume;
    u32 serial;
    if (!disk_free(c, full, &volume, &serial)) return 0;
    return volume_info(c, w, full[0], serial, &volume);
}
F(GetVolumeInformationByHandleW) {
    File *f = (File *)handle_get(arg(c, 0), OBJ_FILE);
    if (!f) return 0;
    struct statvfs volume;
    if (fstatvfs(f->fd, &volume)) { set_errno_err(c); obj_put(&f->o); return 0; }
    char dos[PMAX + 4];
    u32 serial = volume_serial(f->dev);
    int drive = fd_dos_path(f->fd, NULL, dos, sizeof dos) ? dos[0] : 'C';
    obj_put(&f->o);
    return volume_info(c, true, drive, serial, &volume);
}
// A single DOS drive may span several filesystems. Walk up from the nearest
// existing directory, stopping at the mount boundary or the guest drive root.
// Keep the original DOS spelling, even for aliases such as C:\ExternalGame.
static bool volume_mount(char *dos) {
    char host[PMAX];
    if (!path_host(dos, host, sizeof host)) return false;
    size_t end = strlen(dos), best = 0;
    struct stat st;
    dev_t dev = 0;
    for (;;) {
        if (!stat(host, &st) && S_ISDIR(st.st_mode)) {
            if (best && dev != st.st_dev) break;
            dev = st.st_dev;
            best = end;
        } else if (best) break;
        if (end <= 3) break;
        char *slash = strrchr(host, '/');
        if (!slash) break;
        slash[slash == host] = 0;
        while (end > 3 && dos[end-1] != '\\') --end;
        if (end > 3) --end;
    }
    if (!best) return false;
    if (dos[best-1] != '\\') dos[best++] = '\\';
    dos[best] = 0;
    return true;
}
AW(GetVolumePathName) {
    STR(p, 0); char full[PMAX + 1];
    if (!p || !path_full(p, full, PMAX)) return fail(c, E_NAME);
    if (!volume_mount(full)) return fail(c, E_NOPATH);
    if (!P(void, 1) || str_out(P(void, 1), U32(2), full, w) > U32(2)) return fail(c, E_TOOLONG);
    return 1;
}
AW(SetVolumeLabel) { return fail(c, E_ACCESS); }
AW(QueryDosDevice) {
    STR(p, 0);
    static const char drives[] = "C:\0Z:\0";
    const char *s = p ? drive_device(drive_of(p)) : drives;
    if (!s || (p && p[2])) return fail(c, E_NOFILE);
    u32 n = p ? (u32)strlen(s) + 2 : (u32)sizeof drives;
    if (!arg(c, 1) || U32(2) < n) return fail(c, E_SMALLBUF);
    for (u32 i = 0; i < n; i++) {
        char ch = i + 1 == n ? 0 : s[i];
        if (w) P(u16, 1)[i] = (u8)ch;
        else P(char, 1)[i] = ch;
    }
    return n;
}

extern u64 nhan2_ioctl(u64 h, u32 code, const void *in, u32 nin, void *out, u32 nout, u32 *got) __attribute__((weak)); // nt_them_nhan2.c: 0 xong, 1 không biết mã, còn lại là mã lỗi

// ======== ánh xạ tệp ========

static void mapping_destroy(Obj *o) {
    Mapping *m = (Mapping *)o;
    map_key_drop(m);
    if (m->hold >= 0) { if (m->name) named_section_close(m->hold, m->name); close(m->hold); }
    if (m->fd != m->hold) close(m->fd);
    free(m->pages); free(m->name); free(m);
}
static void mapping_unname(Obj *o) { // handle cuối vừa đóng mà còn khung nhìn: mở lại theo tên phải không thấy
    Mapping *m = (Mapping *)o; named_forget(o);
    char *name = __atomic_exchange_n(&m->name, NULL, __ATOMIC_ACQ_REL); if (name && m->hold >= 0) named_section_close(m->hold, name);
    free(name);
}
static Mapping *mapping_make(int fd, u64 size, u32 prot, u64 base, int hold, const char *name) {
    Mapping *m = calloc(1, sizeof *m); obj_init(&m->o, OBJ_MAPPING, mapping_destroy);
    m->fd = fd; m->size = size; m->prot = prot; m->base = base; m->hold = hold; m->name = name ? strdup(name) : NULL;
    return m;
}
static Mapping *mapping_named(const char *name, bool create, const char *target, int target_fd, u64 size, u32 prot, bool *old) { // qua thư mục chạy, thấy được từ tiến trình khác
    char path[PMAX]; int hold = named_section(name, create, target, &size, &prot, old), fd = hold;
    if (hold < 0) return NULL;
    if (named_section_file(hold, path, sizeof path)) { fd = *old || target_fd < 0 ? open(path, prot == PAGE_READWRITE || prot == 0x40 ? O_RDWR | O_CLOEXEC : O_RDONLY | O_CLOEXEC) : fcntl(target_fd, F_DUPFD_CLOEXEC, 3); if (fd < 0) { close(hold); return NULL; } }
    return mapping_make(fd, size, prot, fd == hold ? 0x10000 : 0, hold, name);
}
Obj *mapping_obj(int fd, u64 size, u32 prot, const char *name, bool shifted) { // thừa kế từ tiến trình mẹ
    bool old; Mapping *m = name ? mapping_named(name, false, NULL, -1, 0, 0, &old) : NULL;
    if (m) { close(fd); named_set(name, &m->o); return &m->o; }
    return &mapping_make(fd, size, prot, shifted ? 0x10000 : 0, -1, NULL)->o;
}
// SEC_IMAGE: dựng sẵn bản đã rải theo section vào memfd, mỗi khung nhìn là một ánh xạ riêng. Không dời theo relocation, nội dung như ở địa chỉ gốc của ảnh.
static Mapping *mapping_image(int fd, u32 prot) {
    struct stat st; if (fstat(fd, &st) || st.st_size < 64) return NULL;
    const u8 *f = mmap(NULL, (size_t)st.st_size, PROT_READ, MAP_PRIVATE, fd, 0); if (f == MAP_FAILED) return NULL;
    const u64 n = (u64)st.st_size; u64 at = *(const u32 *)(f + 60), size = 0; u8 *pages = NULL; int out = -1; Mapping *m = NULL;
    if (f[0] != 'M' || f[1] != 'Z' || at + 0x108 > n || memcmp(f + at, "PE\0\0", 4)) goto done;
    const u32 count = *(const u16 *)(f + at + 6), opt = *(const u16 *)(f + at + 20), magic = *(const u16 *)(f + at + 24), heads = *(const u32 *)(f + at + 24 + 60); const u8 *sec = f + at + 24 + opt;
    size = round_up(*(const u32 *)(f + at + 24 + 56), PG);
    if ((magic != 0x20b && magic != 0x10b) || !size || (u64)(sec - f) + count * 40ull > n || heads > n || heads > size) goto done;
    out = (int)syscall(SYS_memfd_create, "vigil", 1u); pages = malloc(size / PG);
    if (out < 0 || !pages || ftruncate(out, (off_t)size) || pwrite(out, f, heads, 0) != (ssize_t)heads) goto done;
    memset(pages, PAGE_READONLY, size / PG);
    for (u32 i = 0; i < count; i++) {
        const u32 *h = (const u32 *)(sec + i * 40); u64 vs = h[2] ? h[2] : h[4], va = h[3], raw = h[4] < round_up(vs, 512) ? h[4] : round_up(vs, 512), off = h[5] & ~511u, end = round_up(va + vs, PG); const u32 k = h[9] >> 29; // X R W
        if (va & (PG - 1) || end > size || (raw && off + raw > n)) goto done;
        if (raw && pwrite(out, f + off, raw, (off_t)va) != (ssize_t)raw) goto done;
        static const u8 to[8] = { PAGE_NOACCESS, 0x10, PAGE_READONLY, 0x20, PAGE_WRITECOPY, 0x80, PAGE_WRITECOPY, 0x80 };
        memset(pages + va / PG, to[k], (end - va) / PG);
    }
    m = mapping_make(out, size, prot, 0, -1, NULL); m->pages = pages; m->image = true; out = -1; pages = NULL;
done:
    munmap((void *)f, n); free(pages); if (out >= 0) close(out);
    return m;
}
static bool image_file(int fd) { u8 dos[64], pe[4]; u32 at; if (pread(fd, dos, 64, 0) != 64 || memcmp(dos, "MZ", 2)) return false; memcpy(&at, dos + 60, 4); return pread(fd, pe, 4, at) == 4 && !memcmp(pe, "PE\0\0", 4); }
static u64 mapping_new(Cpu *c, u64 h, u32 prot, u64 size, const char *name) {
    int fd; u32 p = prot & 0xFF; const u32 sec = prot & ~0xffu; bool wr = p == PAGE_READWRITE || p == 0x40, old = false; char host[PMAX] = ""; Mapping *m; struct stat st = { 0 };
    enum { S_IMAGE = 0x1000000, S_RESERVE = 0x4000000, S_COMMIT = 0x8000000, S_NOCACHE = 0x10000000, S_COMBINE = 0x40000000 }; const u32 S_LARGE = 0x80000000u;
    if (!prot_valid(p) || p == PAGE_NOACCESS || p == 0x10) return fail(c, E_PARAM);
    if (sec & ~(S_IMAGE | 0x2000000 | S_RESERVE | S_COMMIT | S_NOCACHE | S_COMBINE | S_LARGE)) return fail(c, E_PARAM);
    if ((sec & S_RESERVE && sec & S_COMMIT) || (sec & (S_NOCACHE | S_COMBINE | S_LARGE) && !(sec & (S_RESERVE | S_COMMIT | S_IMAGE)))) return fail(c, E_PARAM);
    if (sec & S_IMAGE && sec & (S_RESERVE | S_COMMIT | S_LARGE)) return fail(c, E_PARAM);
    if (!h) h = BAD_HANDLE; // NULL cũng là tệp trang
    if (sec & S_LARGE) return fail(c, h == BAD_HANDLE ? E_NOPRIV : E_PARAM);
    if (sec & S_IMAGE && h == BAD_HANDLE) return fail(c, 193);
    if (name) { extern bool sync_name_taken(const char *); if (sync_name_taken(name)) return fail(c, E_HANDLE); } // tên đang thuộc về sự kiện, mutex hay semaphore
    if (name) { Obj *o = named_get(name); if (o) { if (o->type != OBJ_MAPPING) { obj_put(o); return fail(c, E_HANDLE); } u64 r = handle_new_access(o, 0xF001F); set_err(c, E_EXISTS); return r; } }
    if (h == BAD_HANDLE) {
        if (!size) return fail(c, E_PARAM);
        if (!(sec & S_RESERVE) && !commit_fits(size)) return fail(c, 1455);
        if (name && (m = mapping_named(name, true, NULL, -1, size, p, &old))) goto made;
        fd = (int)syscall(SYS_memfd_create, "vigil", 1u);
        if (fd < 0) return fail(c, errno_to_win(errno));
        if (ftruncate(fd, (off_t)round_up(size, PG))) { set_errno_err(c); close(fd); return 0; }
    } else {
        File *f = file_get(c, h, 0);
        if (!f) return 0;
        if ((p & 0xF0 && !(f->access & A_EXEC)) || (wr && !(f->access & A_WRITE)) || !(f->access & (A_READ | A_EXEC))) { obj_put(&f->o); return fail(c, E_ACCESS); }
        if (f->type != FT_DISK || f->dir) { obj_put(&f->o); return fail(c, 193); }
        ((FileX *)f)->mapped = true;
        fd = fcntl(f->fd, F_DUPFD_CLOEXEC, 3); if (f->host) snprintf(host, sizeof host, "%s", f->host); obj_put(&f->o);
        if (fd < 0 || fstat(fd, &st)) { set_errno_err(c); if (fd >= 0) close(fd); return 0; }
        if (sec & S_IMAGE) {
            if (!(m = mapping_image(fd, p))) { close(fd); return fail(c, 193); }
            map_key_add(m, &st);
            close(fd); if (name) m->name = strdup(name);
            goto made;
        }
        if (!size && !st.st_size) { close(fd); return fail(c, E_EMPTYFILE); }
        if (!size) size = (u64)st.st_size;
        else if (size > (u64)st.st_size) { if (!wr) { close(fd); return fail(c, E_MEMORY); } if (ftruncate(fd, (off_t)size)) { set_errno_err(c); close(fd); return 0; } }
    }
    if (name && *host && (m = mapping_named(name, true, host, fd, size, p, &old))) close(fd); else m = mapping_make(fd, size, p, 0, -1, name);
    if (*host) { struct stat st; if (!fstat(m->fd, &st)) map_key_add(m, &st); }
    if (h == BAD_HANDLE && sec & S_RESERVE && !name) m->pages = calloc(round_up(size, PG) / PG, 1); // vùng có tên thì tiến trình khác cũng thấy, mà sổ này chỉ riêng ta: coi như cam kết sẵn
made:
    if (name) named_set(name, &m->o);
    u64 r = handle_new_access(&m->o, 0xF001F); set_err(c, old ? E_EXISTS : 0); return r; // SECTION_ALL_ACCESS, không có SYNCHRONIZE
}
AW(CreateFileMapping) { STR(n, 5); return keep_inherit(mapping_new(c, arg(c, 0), U32(2), U64LH(4, 3), n && *n ? n : NULL), arg(c, 1)); }
F(CreateFileMapping2) { bool w = true; STR(n, 6); return mapping_new(c, arg(c, 0), U32(3), arg(c, 5), n && *n ? n : NULL); }
F(CreateFileMappingFromApp) { bool w = true; STR(n, 4); return mapping_new(c, arg(c, 0), U32(2), arg(c, 3), n && *n ? n : NULL); }
AW(OpenFileMapping) {
    STR(n, 2); bool old; if (!n) return fail(c, E_PARAM);
    Obj *o = named_get(n);
    if (!o && n && *n) { Mapping *m = mapping_named(n, false, NULL, -1, 0, 0, &old); if (m) { o = &m->o; named_set(n, o); } }
    if (!o) { extern bool sync_name_taken(const char *); return fail(c, !*n || sync_name_taken(n) ? E_HANDLE : E_NOFILE); }
    if (o->type != OBJ_MAPPING) { obj_put(o); return fail(c, E_HANDLE); }
    // Reopening a section grants only the rights requested by this handle.
    u32 access = U32(0);
    if (!access) { obj_put(o); return fail(c, E_ACCESS); }
    if (access == 1u) access = 4u; // FILE_MAP_COPY needs SECTION_MAP_READ
    if (access & 0x20u) access = (access & ~0x20u) | 8u; // FILE_MAP_EXECUTE
    if (access & 0x80000000u) access |= 0x20005u; // GENERIC_READ
    if (access & 0x40000000u) access |= 0x20002u; // GENERIC_WRITE
    if (access & 0x20000000u) access |= 0x20008u; // GENERIC_EXECUTE
    access &= ~0xe0000000u;
    u64 h = handle_new_access(o, access);
    if (!h) { obj_put(o); return fail(c, E_TOOMANY); }
    if (U32(1)) handle_flag(h, 1);
    return h;
}
// Đặt khung nhìn quyền prot. swap: thế vào chỗ giữ sẵn đúng cỡ tại at, lệch trong tệp chỉ cần tròn trang.
static u64 map_section(Cpu *c, u64 h, u32 prot, u64 off, u64 size, u64 at, bool swap) {
    Mapping *m = (Mapping *)handle_get(h, OBJ_MAPPING); u32 err = 0; void *p = NULL;
    if (!m) return 0;
    const bool wr = prot & (PAGE_READWRITE | 0x40), cow = prot & (PAGE_WRITECOPY | 0x80);
    const u32 required = (wr ? 2u : prot == PAGE_NOACCESS ? 0u : 4u) | (prot & PAGE_EXEC ? 8u : 0u);
    if (m->gpu_shared || (mapping_rights(h, &m->o) & required) != required) {
        obj_put(&m->o);
        return fail(c, E_ACCESS);
    }
    if (off & (swap ? PG - 1 : GRAN - 1) || at & (swap ? PG - 1 : GRAN - 1)) err = E_ALIGN;
    else if (off >= m->size || (size && size > round_up(m->size, PG) - off)) err = E_ACCESS;
    else if (!m->image && !view_allows(m->prot, prot)) err = E_ACCESS;
    else {
        if (!size) size = m->size - off;
        size = round_up(size, PG);
        const bool split = cow || m->image; const int flags = split ? MAP_PRIVATE : MAP_SHARED; const i64 from = (i64)(m->base + off);
        LOCK(vm_mu);
        Region *old = swap ? holder_at(at, size) : NULL;
        if (swap) {
            if (old && (p = mmap((void *)at, size, prot_host(prot), flags | MAP_FIXED, m->fd, from)) == MAP_FAILED) p = NULL;
            if (p) region_del(old);
        } else p = map_at(at, size, prot_host(prot), flags, m->fd, from);
        if (!p) err = at ? E_BADADDR : E_MEMORY;
        else {
            Region *r = region_add((u64)p, size, m->image ? 0x80 : prot, m->image ? MEM_IMAGE : MEM_MAPPED, m->pages ? 0 : (u16)prot);
            if (!r) { munmap(p, size); err = E_MEMORY; }
            else {
                // Transfer this reference. Views outlive file and section handles.
                r->map = &m->o; r->off = (i64)off; r->swapped = swap;
                if (m->pages) for (u64 i = 0; i < size / PG; i++) { const u8 v = m->pages[off / PG + i]; r->pg[i] = m->image ? v : v ? (u16)prot : 0; }
                if (split) track_add(r);
                if (split || m->pages) region_apply(r, 0, size / PG);
                ram_add(RAM_FILE, (i64)size);
            }
        }
        UNLOCK(vm_mu);
    }
    if (err) obj_put(&m->o);
    return err ? fail(c, err) : (u64)p;
}
static void view_commit(Region *r, u64 a, u64 e) { // cam kết một đoạn của vùng SEC_RESERVE: mọi khung nhìn cùng thấy. Đang giữ vm_mu
    Mapping *m = (Mapping *)r->map; if (!m->pages || m->image) return;
    const u64 lo = (u64)r->off + (a - r->base), hi = lo + (e - a); memset(m->pages + lo / PG, 1, (hi - lo) / PG);
    for (int i = 0; i < region_n; i++) {
        Region *v = regions[i]; if (v->map != r->map) continue;
        const u64 at = (u64)v->off, x = lo > at ? lo : at, y = hi < at + v->size ? hi : at + v->size; if (x >= y) continue;
        for (u64 k = (x - at) / PG; k < (y - at) / PG; k++) if (!v->pg[k]) v->pg[k] = (u16)v->alloc;
        region_apply(v, (x - at) / PG, (y - x) / PG);
    }
}
static u64 map_view(Cpu *c, u64 h, u32 access, u64 off, u64 size, u64 at) {
    u32 p = (access & 0x1F) == 1 ? PAGE_WRITECOPY : access & 2 ? PAGE_READWRITE : access & 4 ? PAGE_READONLY : PAGE_NOACCESS;
    if (access & 0x20 && p != PAGE_NOACCESS) p <<= 4;
    return map_section(c, h, p, off, size, at, false);
}
static bool own_process(u64 h) { if (!h || h == ~0ull) return true; Obj *o = handle_get(h, OBJ_PROCESS); bool own = o == &process_obj; obj_put(o); return own; }
// (vùng, tiến trình, địa chỉ, lệch, cỡ, loại, quyền, ràng buộc, số ràng buộc)
static u64 map_view3(Cpu *c, u64 h, u64 process, u64 at, u64 off, u64 size, u32 type, u32 prot, u64 extra, u32 count) {
    AllocWindow w; u32 err;
    if (!own_process(process)) return fail(c, E_HANDLE);
    if (type & ~0x20504000u || prot & ~0xffu || !prot_valid(prot) || (type & MEM_SWAP && (!at || type != MEM_SWAP))) return fail(c, E_PARAM);
    if (count) { if ((err = allocation_window((void *)extra, count, at, size ? size : PG, &w))) return fail(c, err); if (w.low || w.high || w.alignment) return fail(c, E_PARAM); }
    return map_section(c, h, prot, off, size, at, type & MEM_SWAP);
}
F(MapViewOfFile3) { return map_view3(c, arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3), arg(c, 4), U32(5), U32(6), arg(c, 7), U32(8)); }
#define f_MapViewOfFile3FromApp f_MapViewOfFile3
F(MapViewOfFileNuma2) { return map_view3(c, arg(c, 0), arg(c, 1), arg(c, 3), arg(c, 2), arg(c, 4), U32(5), U32(6), 0, 0); } // (vùng, tiến trình, lệch, địa chỉ, cỡ, loại, quyền, nút)
F(MapViewOfFile) { return map_view(c, arg(c, 0), U32(1), U64LH(3, 2), arg(c, 4), 0); }
F(MapViewOfFileEx) { return map_view(c, arg(c, 0), U32(1), U64LH(3, 2), arg(c, 4), arg(c, 5)); }
F(MapViewOfFileFromApp) { return map_view(c, arg(c, 0), U32(1), arg(c, 2), arg(c, 3), 0); }
#define f_VirtualAllocFromApp f_VirtualAlloc
static u64 unmap_view(Cpu *c, u64 at, u32 flags) { // flags 2: để lại chỗ giữ sẵn
    if (flags & ~3u) return fail(c, E_PARAM);
    LOCK(vm_mu);
    Region *r = region_at(at);
    if (r && r->map && flags & 2 && !r->swapped) { UNLOCK(vm_mu); return fail(c, E_PARAM); }
    if (!r || !r->map) { UNLOCK(vm_mu); return fail(c, E_BADADDR); }
    u64 base = r->base, size = r->size; bool exec = false;
    Obj *map = r->map;
    for (u64 i = 0; i < size / PG; i++) exec |= (r->pg[i] & PAGE_EXEC) != 0;
    region_del(r);
    if (flags & 2) {
        if (mmap((void *)base, size, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_FIXED, -1, 0) == MAP_FAILED || !(r = region_add(base, size, PAGE_NOACCESS, MEM_PRIVATE, 0))) die("không lấy lại được chỗ giữ sẵn");
        r->holder = true;
    }
    UNLOCK(vm_mu);
    if (exec) code_changed(base, size);
    ram_add(RAM_FILE, -(i64)size);
    if (!(flags & 2)) vm_unmap((void *)base, size);
    obj_put(map); // named section cleanup can take other locks, never under vm_mu
    return 1;
}
F(UnmapViewOfFile) { return unmap_view(c, arg(c, 0), 0); }
F(UnmapViewOfFileEx) { return unmap_view(c, arg(c, 0), U32(1)); }
F(UnmapViewOfFile2) { return own_process(arg(c, 0)) ? unmap_view(c, arg(c, 1), U32(2)) : fail(c, E_HANDLE); }
F(FlushViewOfFile) {
    u64 a = arg(c, 0), n = arg(c, 1), b = a & ~(host_page() - 1);
    { LOCK(vm_mu); Region *r = region_at(a); const u64 left = r && r->map ? r->base + r->size - a : 0; UNLOCK(vm_mu); if (!left || n > left) return fail(c, E_BADADDR); if (!n) n = left; }
    if (msync((void *)b, a + n - b, MS_ASYNC)) { set_errno_err(c); return 0; }
    return 1;
}

// ======== console ========

static u64 std_h[3]; static u32 std_id[3] = { 0xfffffff6, 0xfffffff5, 0xfffffff4 }; // -10, -11, -12
static u32 con_mode[2] = { 0x1F7, 3 }; static u16 con_attr = 7; static u32 con_cp[2] = { 65001, 65001 };
static struct termios tty_saved; static bool tty_changed;
static void std_init(void) { for (int i = 0; i < 3; i++) if (fcntl(i, F_GETFD) != -1) std_h[i] = handle_from_fd(i, 0xC0000000, false); }
u64 std_handle(int i) { static pthread_once_t once = PTHREAD_ONCE_INIT; pthread_once(&once, std_init); return std_h[i]; }
void std_handle_set(int i, u64 h) { std_handle(i); std_h[i] = h; }
F(GetStdHandle) { for (int i = 0; i < 3; i++) if (std_id[i] == U32(0)) return std_handle(i); return failv(c, E_HANDLE, BAD_HANDLE); }
F(SetStdHandle) { for (int i = 0; i < 3; i++) if (std_id[i] == U32(0)) { std_handle(i); std_h[i] = arg(c, 1); return 1; } return fail(c, E_HANDLE); }

static int con_fd(Cpu *c, u64 h, bool console_io) {
    File *f = file_get(c, h, 0);
    if (!f) return -1;
    int fd = f->fd;
    // Read/WriteConsole must not consume or inject bytes on redirected pipes.
    if (console_io && f->type == FT_PIPE) {
        fd = -1;
        set_err(c, E_FUNCTION);
    }
    obj_put(&f->o);
    return fd;
}
enum { CP_BAD, CP_U8, CP_U7, CP_1252, CP_LATIN1, CP_ASCII, CP_TAB };
static int cp_kind(u32 cp);
static bool console_present(void);
static int con_tty(Cpu *c, u64 h) { if (!console_present()) { set_err(c, E_HANDLE); return -1; } int fd = con_fd(c, h, false); if (fd >= 0 && !isatty(fd)) { set_err(c, E_HANDLE); return -1; } return fd; }
static u64 con_ins[8]; static _Atomic u32 con_in_n;   // các fd mở từ CONIN$, để phân biệt với CONOUT$ cùng một terminal
static bool is_input(int fd) { for (int i = 0; i < 8; i++) if (con_ins[i] == (u64)fd + 1) return true; return fd == 0 || (fcntl(fd, F_GETFL) & O_ACCMODE) == O_RDONLY; }
static u64 console_handle(int fd, u32 access, bool in) {
    for (int i = 0; i < 8; i++) if (con_ins[i] == (u64)fd + 1) con_ins[i] = 0; // số fd đã được dùng lại
    if (in) con_ins[atomic_fetch_add(&con_in_n, 1) & 7] = (u64)fd + 1;
    return handle_from_fd(fd, access, true);
}
// Console riêng khi không có terminal nào: một cặp pty 120x30. Mọi hàm console bên dưới dùng nó như terminal thật; chữ in ra bị bỏ đi.
static int con_slave = -1;
static void *con_drain(void *a) { char b[4096]; int fd = (int)(intptr_t)a; for (;;) { ssize_t n = read(fd, b, sizeof b); if (n <= 0 && errno != EINTR) break; } close(fd); return NULL; }
static bool console_open_pty(void) {
    if (con_slave >= 0) return true;
    int m = posix_openpt(O_RDWR | O_NOCTTY | O_CLOEXEC); char name[128]; struct winsize z = { .ws_col = 120, .ws_row = 30 }; pthread_t t;
    if (m < 0) return false;
    if (grantpt(m) || unlockpt(m) || ptsname_r(m, name, sizeof name) || (con_slave = open(name, O_RDWR | O_NOCTTY | O_CLOEXEC)) < 0) { close(m); return false; }
    ioctl(con_slave, TIOCSWINSZ, &z);
    if (pthread_create(&t, NULL, con_drain, (void *)(intptr_t)m)) { close(m); close(con_slave); con_slave = -1; return false; }
    pthread_detach(t); return true;
}
int console_fd(bool in) {
    if (!console_present()) return -1;
    if (con_slave >= 0) return fcntl(con_slave, F_DUPFD_CLOEXEC, 3);
    if (isatty(in ? 0 : 1)) return fcntl(in ? 0 : 1, F_DUPFD_CLOEXEC, 3);
    int fd = open("/dev/tty", O_RDWR | O_CLOEXEC); if (fd >= 0) return fd; // chuẩn đã chuyển hướng nhưng terminal vẫn còn
    return console_open_pty() ? fcntl(con_slave, F_DUPFD_CLOEXEC, 3) : fcntl(in ? 0 : 1, F_DUPFD_CLOEXEC, 3);
}
AW(WriteConsole) {
    if (!console_present()) return fail(c, E_HANDLE);
    int fd = con_fd(c, arg(c, 0), true); u32 n = U32(2);
    if (fd < 0) return 0;
    char *t = w ? w2a_dup(P(u16, 1), n) : P(char, 1); size_t k = w ? w2a(P(u16, 1), n, NULL, 0) : n; bool ok = true;
    for (size_t i = 0; i < k && ok;) { ssize_t r = write(fd, t + i, k - i); if (r < 0 && errno != EINTR) ok = false; else if (r > 0) i += (size_t)r; }
    if (w) free(t);
    if (!ok) { set_errno_err(c); return 0; }
    if (P(u32, 3)) *P(u32, 3) = n;
    return 1;
}
AW(ReadConsole) { // trả về một dòng, kết thúc bằng \r\n như Windows
    static __thread char line[8192]; static __thread size_t have, pos;
    int fd = con_fd(c, arg(c, 0), true); u32 cap = U32(2), n = 0;
    if (fd < 0) return 0;
    if (pos >= have) {
        ssize_t r; do r = read(fd, line, sizeof line - 1); while (r < 0 && errno == EINTR);
        if (r < 0) { set_errno_err(c); return 0; }
        have = (size_t)r; pos = 0;
        if (have && line[have - 1] == '\n') { line[have - 1] = '\r'; line[have++] = '\n'; }
    }
    if (w) { size_t put; while (pos < have && n < cap) { u32 u; int k = utf8_get((u8 *)line + pos, have - pos, &u, NULL); if (u >= 0x10000 && n + 2 > cap) break; dec8(line + pos, (size_t)k, P(u16, 1) + n, 2, &put, NULL); n += (u32)put; pos += (size_t)k; } }
    else while (pos < have && n < cap) P(char, 1)[n++] = line[pos++];
    *P(u32, 3) = n; return 1;
}
F(GetConsoleMode) { int fd = con_tty(c, arg(c, 0)); if (fd < 0) return 0; *P(u32, 1) = con_mode[!is_input(fd)]; return 1; }
F(SetConsoleMode) {
    int fd = con_tty(c, arg(c, 0)); if (fd < 0) return 0;
    if (!is_input(fd)) { con_mode[1] = U32(1); return 1; }
    con_mode[0] = U32(1);
    struct termios t; if (tcgetattr(fd, &t)) return 1;
    if (!tty_changed) { tty_saved = t; tty_changed = true; }
    t.c_lflag = (t.c_lflag & ~(tcflag_t)(ICANON | ECHO | ISIG)) | (U32(1) & 2 ? ICANON : 0) | (U32(1) & 4 ? ECHO : 0) | (U32(1) & 1 ? ISIG : 0);
    tcsetattr(fd, TCSANOW, &t); return 1;
}
typedef struct { i16 w, h, x, y; u16 attr; i16 left, top, right, bottom, max_w, max_h; } ConInfo;
_Static_assert(sizeof(ConInfo) == 22, "CONSOLE_SCREEN_BUFFER_INFO");
static bool con_info(Cpu *c, u64 h, ConInfo *o) {
    int fd = con_tty(c, h); struct winsize s = { 0 }; if (fd < 0) return false;
    if (ioctl(fd, TIOCGWINSZ, &s) || !s.ws_col || !s.ws_row) { s.ws_col = 120; s.ws_row = 30; }
    *o = (ConInfo){ (i16)s.ws_col, (i16)s.ws_row, 0, 0, con_attr, 0, 0, (i16)(s.ws_col - 1), (i16)(s.ws_row - 1), (i16)s.ws_col, (i16)s.ws_row };
    return true;
}
F(GetConsoleScreenBufferInfo) { ConInfo i; if (!con_info(c, arg(c, 0), &i)) return 0; *P(ConInfo, 1) = i; return 1; }
F(GetConsoleScreenBufferInfoEx) { ConInfo i; if (!con_info(c, arg(c, 0), &i)) return 0; memset(P(u8, 1) + 4, 0, 92); memcpy(P(u8, 1) + 4, &i, 22); return 1; }
F(GetLargestConsoleWindowSize) { ConInfo i; if (!con_info(c, arg(c, 0), &i)) return 0; return (u32)(u16)i.w | (u32)(u16)i.h << 16; }
F(GetConsoleCursorInfo) { if (con_tty(c, arg(c, 0)) < 0) return 0; P(u32, 1)[0] = 25; P(u32, 1)[1] = 1; return 1; }
F(SetConsoleCursorInfo) { int fd = con_tty(c, arg(c, 0)); if (fd < 0) return 0; return dprintf(fd, "\033[?25%c", P(u32, 1)[1] ? 'h' : 'l') > 0; }
F(SetConsoleTextAttribute) {
    static const u8 map[8] = { 0, 4, 2, 6, 1, 5, 3, 7 }; int fd = con_tty(c, arg(c, 0)); u32 a = U32(1); if (fd < 0) return 0;
    con_attr = (u16)a;
    if ((a & 0xFF) == 7) dprintf(fd, "\033[0m"); else dprintf(fd, "\033[%d;%dm", (a & 8 ? 90 : 30) + map[a & 7], (a & 0x80 ? 100 : 40) + map[a >> 4 & 7]);
    return 1;
}
F(SetConsoleCursorPosition) { int fd = con_tty(c, arg(c, 0)); u32 p = U32(1); if (fd < 0) return 0; dprintf(fd, "\033[%u;%uH", (p >> 16) + 1, (p & 0xffff) + 1); return 1; }
AW(FillConsoleOutputCharacter) { int fd = con_tty(c, arg(c, 0)); if (fd < 0) return 0; if (!U32(3)) dprintf(fd, "\033[2J"); if (P(u32, 4)) *P(u32, 4) = U32(2); return 1; }
F(FillConsoleOutputAttribute) { if (con_tty(c, arg(c, 0)) < 0) return 0; if (P(u32, 4)) *P(u32, 4) = U32(2); return 1; }
F(GetNumberOfConsoleInputEvents) { int fd = con_tty(c, arg(c, 0)), n = 0; if (fd < 0) return 0; ioctl(fd, FIONREAD, &n); *P(u32, 1) = (u32)n; return 1; }
static u64 con_input(Cpu *c, bool take, bool w) { // INPUT_RECORD 20 byte: chỉ có phím
    int fd = con_tty(c, arg(c, 0)), n = 0; if (fd < 0) return 0;
    u32 got = 0; u8 *o = P(u8, 1);
    if (take) ioctl(fd, FIONREAD, &n);
    while (take && got < U32(2) && (n > 0 || !got)) {
        u8 k; if (read(fd, &k, 1) != 1) break;
        n--; if (k == '\n') k = '\r';
        memset(o, 0, 20); *(u16 *)o = 1; *(u32 *)(o + 4) = 1; *(u16 *)(o + 8) = 1; *(u16 *)(o + 10) = up16(k); *(u16 *)(o + 14) = w ? k : k;
        o += 20; got++;
    }
    *P(u32, 3) = got; return 1;
}
AW(ReadConsoleInput) { return con_input(c, true, w); }
AW(PeekConsoleInput) { return con_input(c, false, w); }
F(FlushConsoleInputBuffer) { int fd = con_tty(c, arg(c, 0)); if (fd >= 0) tcflush(fd, TCIFLUSH); return fd >= 0; }
#define NEED_CONSOLE if (!console_present()) return fail(c, E_HANDLE)
F(GetConsoleCP) { NEED_CONSOLE; return con_cp[0]; }
F(GetConsoleOutputCP) { NEED_CONSOLE; return con_cp[1]; }
F(SetConsoleCP) { NEED_CONSOLE; if (cp_kind(U32(0)) == CP_BAD) return fail(c, E_PARAM); con_cp[0] = U32(0); return 1; }
F(SetConsoleOutputCP) { NEED_CONSOLE; if (cp_kind(U32(0)) == CP_BAD) return fail(c, E_PARAM); con_cp[1] = U32(0); return 1; }
static char con_title[512] = "Vigil";
AW(SetConsoleTitle) { NEED_CONSOLE; STR(p, 0); snprintf(con_title, sizeof con_title, "%s", p ? p : ""); if (isatty(1)) dprintf(1, "\033]0;%s\007", con_title); return 1; }
AW(GetConsoleTitle) { NEED_CONSOLE; u32 n = str_out(P(void, 0), U32(1), con_title, w); return n < U32(1) ? n : 0; }
static _Atomic int console_state; // 0 chưa xét PE, 1 đã gắn, -1 đã tách
static bool console_present(void) {
    int v = atomic_load(&console_state);
    return v ? v > 0 : pe_subsystem() == 3;
}
static u64 console_attach(Cpu *c) {
    int old = atomic_load(&console_state);
    do {
        if (old > 0 || (!old && pe_subsystem() == 3)) return fail(c, E_ACCESS);
    } while (!atomic_compare_exchange_weak(&console_state, &old, 1));
    bool tty = false; for (int i = 0; i < 3; i++) tty |= isatty(i);
    if (!tty) console_open_pty();
    // Handle chuẩn nào chưa có thì trỏ vào console mới, trừ khi mẹ đã định cả bộ (STARTF_USESTDHANDLES)
    for (int i = 0; i < 3 && !(start_info.v[7] & 0x100); i++) if (!std_handle(i) || std_handle(i) == BAD_HANDLE) { int fd = console_fd(!i); if (fd >= 0) std_h[i] = console_handle(fd, 0xC0000000, !i); }
    return 1;
}
void console_detached(void) { console_state = -1; } // DETACHED_PROCESS: nt_proc.c gọi lúc khởi động
F(AllocConsole) { return console_attach(c); }
F(FreeConsole) { console_state = -1; return 1; }
F(AttachConsole) {
    if (console_present()) return fail(c, E_ACCESS);
    if (U32(0) != ~0u && U32(0) != (u32)getppid()) return fail(c, E_PARAM);
    return console_attach(c);
}
F(GetConsoleWindow) { NEED_CONSOLE; return 0x1000C; } // terminal không có HWND: chương trình chỉ xem có console không, hoặc ẩn nó đi. Số này không trỏ tới cửa sổ nào
F(GetConsoleProcessList) {
    if (!console_present()) return fail(c, E_HANDLE);
    if (!U32(1) || !arg(c, 0)) return fail(c, E_PARAM);
    *P(u32, 0) = (u32)getpid(); return 1;
}
F(SetConsoleScreenBufferSize) { return con_tty(c, arg(c, 0)) >= 0; }
F(SetConsoleWindowInfo) { return con_tty(c, arg(c, 0)) >= 0; }
F(SetConsoleActiveScreenBuffer) { return con_tty(c, arg(c, 0)) >= 0; }
F(GetCurrentConsoleFontEx) { return fail(c, E_HANDLE); }
F(SetCurrentConsoleFontEx) { return 1; }
void seh_debug_print(Cpu *c, const void *text, bool wide); // nt_seh.c
AW(OutputDebugString) { seh_debug_print(c, P(void, 0), w); STR(p, 0); if (trace_api && p) fprintf(stderr, "[debug] %s%s", p, *p && p[strlen(p) - 1] == '\n' ? "" : "\n"); return 0; }

// ======== lịch và giờ ========

typedef struct { u16 year, month, dow, day, hour, min, sec, ms; } St; // SYSTEMTIME
static i64 days_from(i64 y, u32 m, u32 d) { y -= m <= 2; i64 era = (y >= 0 ? y : y - 399) / 400; u32 yoe = (u32)(y - era * 400), doy = (153 * (m + (m > 2 ? -3u : 9)) + 2) / 5 + d - 1; return era * 146097 + (i64)(yoe * 365 + yoe / 4 - yoe / 100 + doy) - 719468; }
static St ft_st(u64 v) {
    u64 ms = v / 10000, day = ms / 86400000, r = ms % 86400000; i64 z = (i64)day - 134774 + 719468, era = (z >= 0 ? z : z - 146096) / 146097;
    u32 doe = (u32)(z - era * 146097), yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365, doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153, m = mp < 10 ? mp + 3 : mp - 9;
    return (St){ (u16)(yoe + era * 400 + (m <= 2)), (u16)m, (u16)((day + 1) % 7), (u16)(doy - (153 * mp + 2) / 5 + 1), (u16)(r / 3600000), (u16)(r / 60000 % 60), (u16)(r / 1000 % 60), (u16)(r % 1000) };
}
static bool st_valid(const St *s) {
    static const u8 dm[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    if (s->year < 1601 || s->year > 30827 || s->month < 1 || s->month > 12 || s->day < 1 || s->hour > 23 || s->min > 59 || s->sec > 59 || s->ms > 999) return false;
    return s->day <= dm[s->month - 1] + (s->month == 2 && (s->year % 4 == 0 && (s->year % 100 || s->year % 400 == 0)));
}
static u64 st_ft(const St *s) { return (u64)((days_from(s->year, s->month, s->day) + 134774) * 86400 + s->hour * 3600 + s->min * 60 + s->sec) * 10000000 + s->ms * 10000ull; }
static i64 tz_off(void) { time_t t = time(NULL); struct tm m; localtime_r(&t, &m); return (i64)m.tm_gmtoff; } // giây, đông là dương

F(GetSystemTimeAsFileTime) { *P(FT, 0) = ft_make(now_ft()); return 0; }
F(GetSystemTimePreciseAsFileTime) { *P(FT, 0) = ft_make(now_ft()); return 0; }
F(GetSystemTime) { *P(St, 0) = ft_st(now_ft()); return 0; }
F(GetLocalTime) { *P(St, 0) = ft_st(now_ft() + (u64)(tz_off() * 10000000)); return 0; }
F(SetSystemTime) { return fail(c, E_NOPRIV); }
F(SetLocalTime) { return fail(c, E_NOPRIV); }
F(FileTimeToSystemTime) { u64 v = ft_get(P(FT, 0)); if (v >> 63) return fail(c, E_PARAM); *P(St, 1) = ft_st(v); return 1; }
F(SystemTimeToFileTime) { if (!st_valid(P(St, 0))) return fail(c, E_PARAM); *P(FT, 1) = ft_make(st_ft(P(St, 0))); return 1; }
F(FileTimeToLocalFileTime) { *P(FT, 1) = ft_make(ft_get(P(FT, 0)) + (u64)(tz_off() * 10000000)); return 1; }
F(LocalFileTimeToFileTime) { *P(FT, 1) = ft_make(ft_get(P(FT, 0)) - (u64)(tz_off() * 10000000)); return 1; }
#include "nt_time_rules.inc"
static u64 st_shift(Cpu *c, int dir, bool dynamic) {
    const St *in = P(St, 1);
    St *out = P(St, 2);
    if (!in || !out || !st_valid(in)) return fail(c, E_PARAM);
    if (arg(c, 0)) {
        GuestTzi zone;
        memcpy(&zone, P(const u8, 0), sizeof zone);
        if (dynamic) zone_dynamic(&zone, P(const u8, 0), in->year);
        if (!zone_convert(&zone, in, dir, out)) return fail(c, E_PARAM);
        return 1;
    }
    u64 v = st_ft(in), shifted;
    struct tm m;
    time_t t = (time_t)(v / 10000000) - (time_t)EPOCH_1601;
    if (!localtime_r(&t, &m)) return fail(c, E_PARAM);
    if (dir < 0) { t -= m.tm_gmtoff; if (!localtime_r(&t, &m)) return fail(c, E_PARAM); }
    // System tzdata can include historical offsets with second precision.
    shifted = v + (u64)(dir * (i64)m.tm_gmtoff * 10000000);
    if (shifted > INT64_MAX) return fail(c, E_PARAM);
    *out = ft_st(shifted);
    return 1;
}
F(SystemTimeToTzSpecificLocalTime) { return st_shift(c, 1, false); }
F(TzSpecificLocalTimeToSystemTime) { return st_shift(c, -1, false); }
F(CompareFileTime) { u64 a = ft_get(P(FT, 0)), b = ft_get(P(FT, 1)); return a < b ? BAD32 : a > b; }
F(FileTimeToDosDateTime) { St s = ft_st(ft_get(P(FT, 0)) + 19999999ull); if (s.year < 1980 || s.year > 2107) return fail(c, E_PARAM); *P(u16, 1) = (u16)((s.year - 1980) << 9 | s.month << 5 | s.day); *P(u16, 2) = (u16)(s.hour << 11 | s.min << 5 | s.sec / 2); return 1; }
F(DosDateTimeToFileTime) { u32 d = U32(0), t = U32(1); St s = { (u16)((d >> 9 & 127) + 1980), (u16)(d >> 5 & 15), 0, (u16)(d & 31), (u16)(t >> 11 & 31), (u16)(t >> 5 & 63), (u16)((t & 31) * 2), 0 }; if (!st_valid(&s)) return fail(c, E_PARAM); *P(FT, 2) = ft_make(st_ft(&s)); return 1; }
#include "nt_winver.h"
static u32 tz_info(u8 *o) {
    struct tm m;
    memset(o, 0, 172);
    i32 bias = windows_bias(&m);
    *(i32 *)o = bias; // giờ mùa hè đã gộp sẵn vào bias
    char n[32]; snprintf(n, sizeof n, "%s", m.tm_zone ? m.tm_zone : "UTC");
    a2w(n, -1, (u16 *)(o + 4), 32); a2w(n, -1, (u16 *)(o + 88), 32);
    return 0;
}
F(GetTimeZoneInformation) { return tz_info(P(u8, 0)); }
F(GetTimeZoneInformationForYear) {
    GuestTzi zone;
    if (!arg(c, 2)) return fail(c, E_PARAM);
    if (arg(c, 1)) {
        memcpy(&zone, P(const u8, 1), sizeof zone);
        if (!zone_dynamic(&zone, P(const u8, 1), (u16)U32(0))) return fail(c, E_NOFILE);
    } else {
        tz_info((u8 *)&zone);
        const char *key = getenv("VIGIL_TZ_KEY");
        if (key) zone_by_year(&zone, key, (u16)U32(0), false);
    }
    memcpy(P(u8, 2), &zone, sizeof zone);
    return 1;
}
static void zone_fill(u8 *o, const ZoneKey *k) { // DYNAMIC_TIME_ZONE_INFORMATION theo luật hiện hành
    GuestTzi z; char day[40]; memset(o, 0, 432); memset(&z, 0, sizeof z);
    zone_by_year(&z, k->key, 9999, false);
    snprintf(day, sizeof day, "%s", k->key); char *p = strstr(day, "Standard"); if (p) memcpy(p, "Daylight", 8);
    a2w(k->key, -1, z.standard_name, 32); a2w(day, -1, z.daylight_name, 32); memcpy(o, &z, sizeof z);
    a2w(k->key, -1, (u16 *)(void *)(o + 172), 128);
}
F(EnumDynamicTimeZoneInformation) { if (U32(0) >= sizeof zone_keys / sizeof *zone_keys) return E_NOMOREITEMS; if (!arg(c, 1)) return E_PARAM; zone_fill(P(u8, 1), &zone_keys[U32(0)]); return 0; }
F(GetDynamicTimeZoneInformation) {
    u8 *o = P(u8, 0);
    memset(o, 0, 432);
    u32 r = tz_info(o);
    const char *key = getenv("VIGIL_TZ_KEY");
    if (key && *key && strlen(key) < 128) a2w(key, -1, (u16 *)(o + 172), 128);
    else memcpy(o + 172, o + 4, 64);
    return r;
}
extern void spin_clock(void) __attribute__((weak)); // nt_thread.c: luồng quay vòng hỏi giờ thì cho nghỉ
#define ASKED_TIME if (spin_clock) spin_clock()
F(QueryPerformanceCounter) { ASKED_TIME; *P(u64, 0) = mono_100ns(); return 1; }
F(QueryPerformanceFrequency) { *P(u64, 0) = 10000000; return 1; }
F(QueryInterruptTime) { *P(u64, 0) = tick_100ns(); return 0; }
F(QueryUnbiasedInterruptTime) { *P(u64, 0) = mono_100ns(); return 1; }
F(GetTickCount) { ASKED_TIME; return (u32)(tick_100ns() / 10000); }
F(GetTickCount64) { ASKED_TIME; return tick_100ns() / 10000; }
F(GetSystemTimeAdjustmentPrecise) {
    if (!arg(c, 0) || !arg(c, 1) || !arg(c, 2)) return fail(c, E_PARAM);
    *P(u64, 0) = *P(u64, 1) = 156250;
    *P(u32, 2) = 1;
    return 1;
}
F(GetSystemTimeAdjustment) { if (P(u32, 0)) *P(u32, 0) = 156250; if (P(u32, 1)) *P(u32, 1) = 156250; if (P(u32, 2)) *P(u32, 2) = 1; return 1; }

static const char *const day_name[] = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };
static const char *const month_name[] = { "January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December" };
// Trả chữ theo lối NLS: độ dài kể cả số 0; cap 0 thì chỉ hỏi cỡ; thiếu chỗ thì lỗi 122
static u64 nls_out(Cpu *c, void *out, i32 cap, const char *s, bool w) {
    size_t n = (w ? a2w(s, -1, NULL, 0) : strlen(s)) + 1;
    if (!cap) return n;
    if (cap < 0 || !out) return fail(c, E_PARAM);
    if ((size_t)cap < n) return fail(c, E_SMALLBUF);
    if (w) a2w(s, -1, out, (size_t)cap); else memcpy(out, s, n);
    return n;
}

// ======== biến môi trường ========

static char **env; static int env_n, env_cap; // "TÊN=giá trị", xếp theo tên
MUTEX(env_mu);
static int env_find(const char *name, size_t n) { for (int i = 0; i < env_n; i++) { const char *e = env[i]; size_t k = strcspn(e + 1, "=") + 1; if (k == n && !cmpin(e, name, n)) return i; } return -1; }
static void env_put(const char *name, const char *v) { // đang giữ env_mu; v NULL là xóa
    int i = env_find(name, strlen(name));
    if (i >= 0) { free(env[i]); memmove(env + i, env + i + 1, (size_t)(--env_n - i) * sizeof *env); }
    if (!v) return;
    char *s = malloc(strlen(name) + strlen(v) + 2); sprintf(s, "%s=%s", name, v);
    if (env_n == env_cap) env = realloc(env, (size_t)(env_cap = env_cap ? env_cap * 2 : 64) * sizeof *env);
    // Sort by name only. '=' sorts after digits, but KEY must precede KEY0.
    size_t nk = strlen(name);
    for (i = 0; i < env_n; i++) {
        size_t ek = strcspn(env[i] + 1, "=") + 1; // preserve leading '=' in drive keys
        int order = cmpin(env[i], name, ek < nk ? ek : nk);
        if (order > 0 || (!order && ek >= nk)) break;
    }
    memmove(env + i + 1, env + i, (size_t)(env_n++ - i) * sizeof *env); env[i] = s;
}
static int cpu_count(void) { return vg_cpu_count; }
extern char **environ;
static void env_init(void) {
    static const char *const d[] = { "ALLUSERSPROFILE", "C:\\ProgramData", "APPDATA", "C:\\Users\\vigil\\AppData\\Roaming", "CommonProgramFiles", "C:\\Program Files\\Common Files", "COMPUTERNAME", "VIGIL",
        "CommonProgramFiles(x86)", "C:\\Program Files (x86)\\Common Files", "CommonProgramW6432", "C:\\Program Files\\Common Files", "ComSpec", "C:\\Windows\\system32\\cmd.exe", "HOMEDRIVE", "C:", "HOMEPATH", "\\Users\\vigil",
        "LOCALAPPDATA", "C:\\Users\\vigil\\AppData\\Local", "LOGONSERVER", "\\\\VIGIL", "OS", "Windows_NT", "Path", "C:\\Windows\\system32;C:\\Windows", "PATHEXT", ".COM;.EXE;.BAT;.CMD",
        "PROCESSOR_ARCHITECTURE", "AMD64", "PROCESSOR_LEVEL", "6", "ProgramData", "C:\\ProgramData",
        "ProgramFiles", "C:\\Program Files", "ProgramFiles(x86)", "C:\\Program Files (x86)", "ProgramW6432", "C:\\Program Files", "PUBLIC", "C:\\Users\\Public", "DriverData", "C:\\Windows\\System32\\Drivers\\DriverData", "SESSIONNAME", "Console", "SystemDrive", "C:",
        "SystemRoot", "C:\\Windows", "TEMP", "C:\\Users\\vigil\\AppData\\Local\\Temp", "TMP", "C:\\Users\\vigil\\AppData\\Local\\Temp", "USERDOMAIN", "VIGIL", "USERNAME", "vigil", "USERPROFILE", "C:\\Users\\vigil", "windir", "C:\\Windows" };
    char n[16]; root_dir();
    for (size_t i = 0; i < sizeof d / sizeof *d; i += 2) env_put(d[i], d[i + 1]);
    // Recheck removable storage after Android has prepared the guest environment.
    const char *tmp = getenv("VG_TEMP_DIR");
    if (tmp && !strncmp(tmp, "/storage/", 9) && strlen(tmp) < PMAX - 4) {
        struct stat st;
        if (!lstat(tmp, &st) && S_ISDIR(st.st_mode) && !access(tmp, W_OK | X_OK)) {
            char path[PMAX];
            path_win(tmp, path, sizeof path);
            env_put("TMP", path);
            env_put("TEMP", path);
        }
    }
    char identity[80];
    snprintf(identity, sizeof identity, "%s, %s", vg_cpu_identifier(), VG_CPU_VENDOR);
    env_put("PROCESSOR_IDENTIFIER", identity);
    snprintf(n, sizeof n, "%04x", (unsigned)vg_cpu_revision());
    env_put("PROCESSOR_REVISION", n);
    snprintf(n, sizeof n, "%d", cpu_count()); env_put("NUMBER_OF_PROCESSORS", n);
    // biến của máy có tiền tố VGENV_ được chuyển vào chương trình; DXVK_ và VKD3D_ thì chuyển nguyên
    const char *hid_opt = getenv("VIGIL_HID_REPORTS");
    if (hid_opt && !strcmp(hid_opt, "1")) env_put("SDL_JOYSTICK_RAWINPUT", "0");
    for (char **e = environ; e && *e; e++) {
        bool own = !strncmp(*e, "VGENV_", 6), dx = !strncmp(*e, "DXVK_", 5) || !strncmp(*e, "VKD3D_", 6);
        if (!own && !dx) continue;
        char *s = strdup(*e + (own ? 6 : 0)), *q = strchr(s, '=');
        if (q && q > s) { *q = 0; env_put(s, q + 1); }
        free(s);
    }
}
static bool env_given; // tiến trình con: môi trường do mẹ đưa, không dựng lại
static void env_first(void) { if (!env_given) env_init(); }
static void env_lock(void) { static pthread_once_t once = PTHREAD_ONCE_INIT; pthread_once(&once, env_first); LOCK(env_mu); }
void env_replace(char **v, int n) {
    env_given = true; env_lock();
    while (env_n) free(env[--env_n]);
    for (int i = 0; i < n; i++) { char *t = strdup(v[i]), *e = *t ? strchr(t + 1, '=') : NULL; if (e) { *e = 0; env_put(t, e + 1); } free(t); }
    UNLOCK(env_mu);
}
char **env_copy(int *n) { env_lock(); char **v = malloc(((size_t)env_n + 1) * sizeof *v); for (int i = 0; i < env_n; i++) v[i] = strdup(env[i]); *n = env_n; UNLOCK(env_mu); return v; } // người gọi giải phóng từng chuỗi rồi cả mảng
static char *env_lookup(const char *name, bool *present) {
    size_t len = strlen(name);
    env_lock();
    int i = env_find(name, len);
    if (present) *present = i >= 0;
    char *value = i >= 0 ? strdup(env[i] + len + 1) : NULL;
    UNLOCK(env_mu);
    return value;
}
char *env_dup(const char *name) { return env_lookup(name, NULL); }
bool env_set(const char *name, const char *v) { if (!*name || strchr(name + 1, '=')) return false; env_lock(); bool had = env_find(name, strlen(name)) >= 0; env_put(name, v); UNLOCK(env_mu); return v || had; }
// Environment names are not paths. A fixed PMAX conversion can merge distinct keys.
AW(GetEnvironmentVariable) {
    char *key = w && arg(c, 0) ? w2a_dup(P(u16, 0), -1) : NULL;
    const char *name = w ? key : P(char, 0);
    bool present = false;
    char *v = name ? env_lookup(name, &present) : NULL;
    if (!v) history_missing(name, E_NOENV, 0, "unset");
    // One count at the lookup, including calls from other Windows APIs.
    // A successful empty read can return 0 with an unchanged LastError of 203.
    if (!v && opt_on(OPT_API_ERRORS)) api_stage(name && !present ? QA_ENV_MISSING : QA_ENV_OTHER);
    free(key);
    if (!v) return fail(c, E_NOENV);
    // Only a short W read of a present key clears the first character.
    u32 cap = U32(2), r = str_out(P(void, 1), cap, v, w);
    if (w && cap && r > cap && arg(c, 1)) P(u16, 1)[0] = 0;
    if (opt_on(OPT_API_ERRORS))
        api_stage(!arg(c, 1) || r > cap ? QA_ENV_RESIZE : r ? QA_ENV_VALUE : QA_ENV_EMPTY);
    free(v);
    return r;
}
AW(SetEnvironmentVariable) {
    char *key = w && arg(c, 0) ? w2a_dup(P(u16, 0), -1) : NULL;
    const char *name = w ? key : P(char, 0);
    if (!name || !*name || strchr(name + 1, '=')) { free(key); return fail(c, E_PARAM); }
    char *v = w && arg(c, 1) ? w2a_dup(P(u16, 1), -1) : NULL;
    env_set(name, w ? v : P(char, 1));
    free(v);
    free(key);
    return 1;
}
static u64 env_block(bool w) {
    env_lock();
    size_t n = 1; for (int i = 0; i < env_n; i++) n += (w ? a2w(env[i], -1, NULL, 0) : strlen(env[i])) + 1;
    u8 *b = heap_alloc(&proc_heap, (n + 1) * (w ? 2 : 1), true); size_t k = 0;
    for (int i = 0; b && i < env_n; i++) { if (w) k += a2w(env[i], -1, (u16 *)b + k, n - k) + 1; else { strcpy((char *)b + k, env[i]); k += strlen(env[i]) + 1; } }
    UNLOCK(env_mu);
    return (u64)b;
}
F(GetEnvironmentStrings) { return env_block(false); }
F(GetEnvironmentStringsA) { return env_block(false); }
F(GetEnvironmentStringsW) { return env_block(true); }
AW(FreeEnvironmentStrings) { return heap_free(&proc_heap, P(void, 0)); }
static char *env_expand(const char *s) {
    size_t cap = strlen(s) + 1, n = 0; char *o = malloc(cap);
    while (*s) {
        const char *e = *s == '%' ? strchr(s + 1, '%') : NULL; char *v = NULL, one[2] = { *s, 0 }; const char *add = one;
        if (e && e > s + 1) { char *name = strndup(s + 1, (size_t)(e - s - 1)); v = env_dup(name); free(name); }
        if (v) { add = v; s = e + 1; } else s++;
        size_t k = strlen(add);
        if (n + k + 1 > cap) o = realloc(o, cap = (n + k + 1) * 2);
        memcpy(o + n, add, k); n += k; free(v);
    }
    o[n] = 0; return o;
}
// The wide API copies literal UTF-16 units individually. Each substitution
// writes a whole value with its NUL or clears just the current output unit.
// Continue counting even after a short write so callers can resize and retry.
static u32 env_expand_w(const u16 *s, u16 *out, size_t cap) {
    size_t need = 0, used = 0;
    if (!out) cap = 0;
    env_lock();
    while (s && *s) {
        if (*s == '%') {
            const u16 *end = s + 1;
            while (*end && *end != '%') end++;
            if (*end && end > s + 1) {
                char *key = w2a_dup(s + 1, end - s - 1);
                size_t len = strlen(key);
                int idx = env_find(key, len);
                free(key);
                if (idx >= 0) {
                    const char *value = env[idx] + len + 1;
                    size_t count = a2w(value, -1, NULL, 0);
                    if (count < cap - used) {
                        a2w(value, -1, out + used, count + 1);
                        used += count;
                    } else if (used < cap) out[used] = 0;
                    need += count;
                    s = end + 1;
                    continue;
                }
            }
        }
        if (need + 1 < cap) out[used++] = *s;
        need++;
        s++;
    }
    UNLOCK(env_mu);
    if (need < cap) out[used] = 0;
    return (u32)need + 1;
}
AW(ExpandEnvironmentStrings) {
    u32 cap = U32(2);
    if (w) return env_expand_w(P(u16, 0), P(u16, 1), cap);
    char *out = P(char, 1), *o = env_expand(P(char, 0));
    // A needs one extra byte on sizing or short reads.
    u32 r = str_out(out, cap ? cap - 1 : 0, o, false);
    if (out && cap && r >= cap) out[0] = 0;
    free(o);
    return r + 1;
}
static u64 temp_dir(Cpu *c, bool wide) {
    static const char *const keys[] = { "TMP", "TEMP", "USERPROFILE" };
    char t[PMAX], *value = NULL;
    for (unsigned i = 0; i < sizeof keys / sizeof keys[0]; ++i) {
        value = env_dup(keys[i]);
        if (value && *value) break;
        free(value);
        value = NULL;
    }
    // GetTempPath resolves a guest path, even if that directory does not exist.
    const char *src = value ? value : "C:\\Windows";
    bool ok = is_sep(src[0]) && is_sep(src[1])
        ? snprintf(t, sizeof t, "%s", src) < (int)sizeof t
        : path_full(src, t, sizeof t);
    free(value);
    if (!ok) return fail(c, 206);
    for (char *p = t; *p; ++p) if (*p == '/') *p = '\\';
    size_t n = strlen(t);
    if (n && t[n - 1] != '\\') {
        if (n + 1 >= sizeof t) return fail(c, 206);
        t[n++] = '\\'; t[n] = 0;
    }
    return str_out(P(void, 1), U32(0), t, wide);
}
AW(GetTempPath) { return temp_dir(c, w); }
AW(GetTempPath2) { return temp_dir(c, w); }
AW(GetTempFileName) {
    STR(d, 0); u32 u = U32(2) & 0xffff; char t[PMAX], h[PMAX]; struct stat st;
    // Reserve the separator, three WCHARs, four hex digits, ".tmp" and NUL
    // before touching the directory. A failed call must not leave an unnamed save.
    if (d && (w ? wlen(P(u16, 0)) : strlen(d)) > 260 - 13) return fail(c, 111); // ERROR_BUFFER_OVERFLOW
    if (!host_of(c, d, h)) return 0;
    if (stat(h, &st) || !S_ISDIR(st.st_mode)) return fail(c, E_NOTADIR);
    char prefix[3 * 3 + 1] = {0};
    if (arg(c, 1)) {
        if (w) {
            const u16 *p = P(u16, 1);
            size_t k = 0;
            while (k < 3 && p[k]) k++;
            w2a(p, k, prefix, sizeof prefix);
        } else snprintf(prefix, sizeof prefix, "%.3s", P(char, 1));
    }
    size_t n = strlen(d); const char *sep = n && d[n - 1] == '\\' ? "" : "\\"; bool make = !u;
    if (make) u = (u32)(mono_100ns() / 10000) & 0xffff;
    for (int i = 0; i < 65536; i++, u = (u + 1) & 0xffff) {
        if (!u) continue;
        snprintf(t, sizeof t, "%s%s%s%X.tmp", d, sep, prefix, u);
        if (make) {
            if (!host_of(c, t, h)) return 0;
            int fd = open(h, O_CREAT | O_EXCL | O_WRONLY | O_CLOEXEC, 0666);
            if (fd < 0) {
                if (errno == EEXIST) continue;
                return fail(c, path_err(h));
            }
            close(fd);
        }
        str_out(P(void, 3), 260, t, w);
        return u;
    }
    return fail(c, E_FILEEXISTS);
}
static u64 sys_dir(Cpu *c, const char *s, bool w) { return str_out(P(void, 0), U32(1), s, w); }
AW(GetWindowsDirectory) { return sys_dir(c, "C:\\Windows", w); }
AW(GetSystemWindowsDirectory) { return sys_dir(c, "C:\\Windows", w); }
AW(GetSystemDirectory) { return sys_dir(c, "C:\\Windows\\system32", w); }
AW(GetSystemWow64Directory) { return sys_dir(c, "C:\\Windows\\SysWOW64", w); }
static u64 name_out(Cpu *c, const char *s, bool w, int b, int n, bool count_nul) { // cỡ vào và ra qua con trỏ
    u32 cap = *P(u32, n), r = str_out(P(void, b), cap, s, w);
    if (r >= cap) { *P(u32, n) = r; return fail(c, count_nul ? E_SMALLBUF : E_MOREDATA); }
    *P(u32, n) = r + count_nul; return 1;
}
static u64 comp_name(Cpu *c, bool w, int kind, int b) {
    if (kind == 2 || kind == 6) { u32 cap = *P(u32, b + 1); if (!cap) { *P(u32, b + 1) = 1; return fail(c, E_MOREDATA); } if (w) *P(u16, b) = 0; else *P(char, b) = 0; *P(u32, b + 1) = 0; return 1; }
    return name_out(c, kind == 1 || kind == 3 ? "vigil" : "VIGIL", w, b, b + 1, false);
}
AW(GetComputerName) { u64 v = comp_name(c, w, 0, 0); if (!v) set_err(c, 111); return v; } // ERROR_BUFFER_OVERFLOW
AW(GetComputerNameEx) { if (U32(0) > 7) return fail(c, E_PARAM); return comp_name(c, w, I32(0), 1); }
AW(GetUserName) { return name_out(c, "vigil", w, 0, 1, true); }
AW(GetUserNameEx) { return name_out(c, "VIGIL\\vigil", w, 1, 2, false); }

// ======== tiến trình và hệ thống ========

static atomic_bool guest_cleanup_done;
#ifdef __ANDROID__
// Captured before Linux narrows a Windows process exit to eight bits.
_Atomic int64_t vigil_guest_exit = -1;
#endif
static _Noreturn void leave(u32 code) { // mã 32 bit nằm trong trang nhớ chung, Linux chỉ giữ 8 bit
#ifdef __ANDROID__
    atomic_store(&vigil_guest_exit, (int64_t)code);
#endif
    if (tty_changed) tcsetattr(0, TCSANOW, &tty_saved);
    api_report(code);
    proc_end(code);
    // Android wraps _exit and can keep presenting child windows indefinitely.
    // The guest teardown watchdog must not re-enter proc_end during that wait.
    atomic_store(&guest_cleanup_done, true);
    _exit(code & 255 ? (int)(code & 255) : code ? 1 : 0);
}
_Noreturn void process_kill_self(u32 code) { history_dump("terminate", code); fflush(NULL); leave(code); } // TerminateProcess: không báo cho DLL nào
static u32 exit_code;
static void *exit_watchdog(void *p) {
    (void)p;
    unsigned remaining = 5;
    while (remaining) remaining = sleep(remaining);
    if (atomic_load(&guest_cleanup_done)) return NULL;
    if (!start_info.captured_stderr)
        fprintf(stderr, "vigil: đóng tiến trình quá 5 giây, dừng hẳn\n");
    leave(exit_code);
}
// Đúng thứ tự của Windows: các luồng khác đứng lại, hàm dọn FLS, DllMain theo thứ tự ngược, rồi đẩy hết dữ liệu ra tệp
_Atomic int process_ending; // khác 0 khi đang đóng tiến trình; RtlDllShutdownInProgress hỏi
_Noreturn void process_exit(u32 code) {
    static _Atomic int once; static __thread bool mine;
    extern void crt_stdio_flush(void), gui_exit_report(void), main_report(void), fls_run_callbacks(void);
    if (atomic_exchange(&once, 1)) { if (mine) { fflush(NULL); leave(code); } for (;;) pause(); } // gọi lần hai từ trong DllMain thì xong ngay; luồng khác thì đợi
    history_dump("exit", code);
    mine = true; exit_code = code; atomic_store(&process_ending, 1);
    // The parent can be parsing an exact byte stream. Preserve the DWORD
    // via proc_end and the private QA report, never through a guest pipe.
    if (!start_info.captured_stderr) {
        if (code && !trace_api)
            fprintf(stderr, "Vigil Windows process_exit %u (0x%08x), host status %u\n",
                    code, code, (code & 255u) ? code & 255u : 1u);
        else log_api("process_exit %u (0x%x)", code, code);
    }
    if (self && main_module && code >> 30 != 3) { // đang chết vì ngoại lệ (mã 0xC...) thì không chạy thêm mã của chương trình
        pthread_t t; pthread_attr_t a; pthread_attr_init(&a); pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED); pthread_attr_setstacksize(&a, 256 << 10);
        pthread_create(&t, &a, exit_watchdog, NULL); pthread_attr_destroy(&a);
        threads_freeze();
        fls_run_callbacks();
        modules_attach(self, 0);
    }
    crt_stdio_flush(); gui_exit_report(); main_report();
    fflush(NULL);
    leave(exit_code);
}
static u64 start_ft;
__attribute__((constructor)) static void start_init(void) { start_ft = now_ft(); }
F(ExitProcess) { process_exit(U32(0)); }
F(GetCurrentProcess) { return ~0ull; }
F(GetCurrentProcessId) { return (u32)getpid(); }
typedef struct { u32 cb, pad; u64 reserved, desktop, title; u32 v[8]; u16 show, cb2; u32 pad2; u64 reserved2, in, out, err; } StartupInfo;
_Static_assert(sizeof(StartupInfo) == 104, "STARTUPINFO");
// proc_start_read has already decoded the launcher's STARTUPINFO. Keep
// GetStartupInfo in step with the process parameters built in peb_finish.
// The returned title must remain valid after the call (also across threads).
static const char *startup_title(void) {
    return start_info.title ? start_info.title : main_module ? main_module->path : "";
}
static u16 *startup_wide_title;
static void startup_title_init(void) { startup_wide_title = a2w_dup(startup_title()); }
static u64 startup_info(Cpu *c, bool w) {
    static pthread_once_t once = PTHREAD_ONCE_INIT;
    static u16 desktop_w[] = { 'W','i','n','s','t','a','0','\\','D','e','f','a','u','l','t',0 };
    StartupInfo *s = P(StartupInfo, 0);
    memset(s, 0, sizeof *s);
    s->cb = sizeof *s;
    memcpy(s->v, start_info.v, sizeof s->v);
    s->show = start_info.show;
    if (w) pthread_once(&once, startup_title_init);
    s->desktop = w ? (u64)desktop_w : (u64)"Winsta0\\Default";
    s->title = w ? (u64)startup_wide_title : (u64)startup_title();
    if (s->v[7] & 0x100) { // STARTF_USESTDHANDLES, resolved in the child.
        s->in = std_handle(0);
        s->out = std_handle(1);
        s->err = std_handle(2);
    }
    return 0;
}
F(GetStartupInfoA) { return startup_info(c, false); }
F(GetStartupInfoW) { return startup_info(c, true); }
F(GetCommandLineA) { return (u64)(cmdline_utf8 ? cmdline_utf8 : ""); }
extern u16 *cmdline_w; // pe.c: vùng đệm trong PEB
F(GetCommandLineW) { if (cmdline_w) return (u64)cmdline_w; static u16 *_Atomic w; if (!w) w = a2w_dup(cmdline_utf8 ? cmdline_utf8 : ""); return (u64)w; }
F(IsDebuggerPresent) { return 0; } // Không có trình gỡ lỗi Windows gắn vào guest.
F(CheckRemoteDebuggerPresent) { *P(u32, 1) = 0; return 1; }
static u32 count_handles(void) {
    u32 n = 0;
    for (u32 i = 0; i < slot_cap; i++) n += slots[i].o != NULL;
    return n;
}
F(GetProcessHandleCount) { LOCK(slot_mu); u32 n = count_handles(); UNLOCK(slot_mu); *P(u32, 1) = n; return 1; }
F(GetProcessVersion) { return 0x60000; }
static u32 err_mode;
F(SetErrorMode) { u32 o = err_mode; err_mode = U32(0); return o; }
F(GetErrorMode) { return err_mode; }
static _Thread_local u32 thread_error_mode;
F(SetThreadErrorMode) {
    // FAILCRITICALERRORS, NOGPFAULTERRORBOX, NOOPENFILEERRORBOX only.
    u32 mode = U32(0);
    if (mode & ~0x8003u) return fail(c, E_PARAM);
    if (P(u32, 1)) *P(u32, 1) = thread_error_mode;
    thread_error_mode = mode;
    return 1;
}
F(GetThreadErrorMode) { return thread_error_mode; }
F(GetLastError) { return get_err(c); }
F(SetLastError) { set_err(c, U32(0)); return 0; }
extern u32 proc_query_times(u64 h, bool *local, u64 *born, u64 *died) __attribute__((weak));
F(GetProcessTimes) {
    if ((u32)arg(c, 0) != ~0u) {
        bool local;
        u64 born, died;
        u32 err = proc_query_times ? proc_query_times(arg(c, 0), &local, &born, &died) : E_HANDLE;
        if (err) return fail(c, err);
        if (!local) {
            ft_put(P(FT, 1), born); ft_put(P(FT, 2), died);
            ft_put(P(FT, 3), 0); ft_put(P(FT, 4), 0);
            return 1;
        }
    }
    struct rusage r; getrusage(RUSAGE_SELF, &r);
    ft_put(P(FT, 1), start_ft); ft_put(P(FT, 2), 0);
    ft_put(P(FT, 3), (u64)r.ru_stime.tv_sec * 10000000 + (u64)r.ru_stime.tv_usec * 10); ft_put(P(FT, 4), (u64)r.ru_utime.tv_sec * 10000000 + (u64)r.ru_utime.tv_usec * 10);
    return 1;
}
static bool forced(const char *what) { const char *e = getenv("VIGIL_EP"); return e && strstr(e, what); } // chỉ để phép thử đi được vào nhánh mà máy phát triển không có: VIGIL_EP=stat,link
F(GetSystemTimes) {
    u64 idle = 0, k = 0, u = 0; unsigned long long a, n, s, i; FILE *f = forced("stat") ? NULL : fopen("/proc/stat", "r");
    if (f) { if (fscanf(f, "cpu %llu %llu %llu %llu", &a, &n, &s, &i) == 4) { u = (a + n) * 100000; k = (s + i) * 100000; idle = i * 100000; } fclose(f); }
    if (!u && !k) { // app Android không được đọc: tính như cả máy chỉ có tiến trình này, tổng vẫn đúng bằng giờ đã trôi nhân số nhân, và không bao giờ lùi
        struct timespec t; struct rusage r; clock_gettime(CLOCK_BOOTTIME, &t); getrusage(RUSAGE_SELF, &r);
        u64 all = ((u64)t.tv_sec * 10000000 + (u64)t.tv_nsec / 100) * (u64)cpu_count(); u = (u64)r.ru_utime.tv_sec * 10000000 + (u64)r.ru_utime.tv_usec * 10; k = (u64)r.ru_stime.tv_sec * 10000000 + (u64)r.ru_stime.tv_usec * 10;
        idle = all > u + k ? all - u - k : 0; k += idle;
    }
    ft_put(P(FT, 0), idle); ft_put(P(FT, 1), k); ft_put(P(FT, 2), u); return 1;
}
static u64 mem_counters(Cpu *c, int i) { // PROCESS_MEMORY_COUNTERS(_EX): WorkingSet là phần trong RAM, Pagefile và Private là phần riêng kể cả đang ở swap
    static _Atomic u64 peak; u64 *o = P(u64, i); u32 cb = U32(i + 1); struct rusage r; RamInfo m;
    if (cb < 72) return fail(c, E_SMALLBUF);
    ram_info(&m); getrusage(RUSAGE_SELF, &r);
    // Private là phần đã cam kết, kể cả trang chưa đụng tới: VirtualAlloc 32 MB thì số này tăng ngay 32 MB
    u64 own = ram_held(RAM_GAME) + ram_held(RAM_HEAP) + ram_held(RAM_STACK) + ram_held(RAM_IMAGE) + (4u << 20), p = atomic_load(&peak); while (own > p && !atomic_compare_exchange_weak(&peak, &p, own)) { }
    memset(o, 0, cb < 80 ? 72 : 80);
    ((u32 *)o)[0] = cb < 80 ? 72 : 80; ((u32 *)o)[1] = (u32)(m.minflt + m.majflt);
    o[1] = (u64)r.ru_maxrss * 1024 > m.rss ? (u64)r.ru_maxrss * 1024 : m.rss; o[2] = m.rss; o[7] = own; o[8] = own > p ? own : p; if (cb >= 80) o[9] = own;
    return 1;
}
F(GetProcessMemoryInfo) { return mem_counters(c, 1); }
static u64 cpu_mask(void) { int n = cpu_count(); return n >= 64 ? ~0ull : (1ull << n) - 1; }
F(GetProcessAffinityMask) { *P(u64, 1) = *P(u64, 2) = cpu_mask(); return 1; }
F(SetProcessAffinityMask) { return arg(c, 1) & cpu_mask() ? 1 : fail(c, E_PARAM); }
static u32 prio_class = 0x20;
extern u32 proc_priority(u64 h, u32 set, bool *mine) __attribute__((weak)); // nt_proc.c: mức nằm trong hồ sơ chung, mẹ đặt cho con được
void priority_begin(void) { bool me; u32 v = proc_priority ? proc_priority(~0ull, 0, &me) : 0x20; if (v != 0x20) thread_priority_class(prio_class = v); } // mức mẹ hoặc job đã định trước
F(GetPriorityClass) { bool me; if (!proc_priority) return prio_class; u32 v = proc_priority(arg(c, 0), 0, &me); return v && me && v == 0x20 ? prio_class : v; }
F(SetPriorityClass) {
    u32 p = U32(1); bool me = true; if (p == 0x100000 || p == 0x200000) return 1; // chế độ nền
    if (p != 0x20 && p != 0x40 && p != 0x80 && p != 0x100 && p != 0x4000 && p != 0x8000) return fail(c, E_PARAM);
    if (proc_priority && !proc_priority(arg(c, 0), p, &me)) return 0;
    if (me) { prio_class = p; thread_priority_class(p); }
    return 1;
}
F(SetProcessPriorityBoost) { return 1; }
F(GetProcessPriorityBoost) { *P(u32, 1) = 0; return 1; }
static void ws_empty(void) { // Windows đưa trang sang danh sách chờ: còn trong RAM, đụng lại là có ngay, nhưng bị lấy trước tiên. MADV_COLD làm đúng vậy
    if (!opt_on(OPT_MEM_BACK)) return;
    heap_compact();
    LOCK(vm_mu);
    for (int i = 0; i < region_n; i++) if (regions[i]->type == MEM_PRIVATE && regions[i]->size >= 65536) ram_cool(regions[i]->base, regions[i]->size);
    UNLOCK(vm_mu);
}
F(SetProcessWorkingSetSize) { if (arg(c, 1) == ~0ull && arg(c, 2) == ~0ull) ws_empty(); return 1; }
F(GetProcessWorkingSetSize) { *P(u64, 1) = 200 * 1024; *P(u64, 2) = 1380 * 1024; return 1; }
extern bool proc_exists(u32 pid) __attribute__((weak)); // nt_proc.c
F(ProcessIdToSessionId) { u32 pid = U32(0); if (pid && pid != 4 && pid != (u32)getpid() && proc_exists && !proc_exists(pid)) return fail(c, E_PARAM); *P(u32, 1) = pid && pid != 4; return 1; }
F(WTSGetActiveConsoleSessionId) { return 1; }
F(SetProcessShutdownParameters) { return 1; }
F(SetProcessInformation) { return 1; }
F(GetProcessMitigationPolicy) { memset(P(void, 2), 0, arg(c, 3)); return 1; }
F(SetProcessMitigationPolicy) { return 1; }
F(SetProcessDEPPolicy) { return 1; }
F(GetSystemDEPPolicy) { return 1; }
F(RegisterApplicationRestart) { return 0; }
F(SetThreadExecutionState) { static _Atomic u32 s = 0x80000000u; u32 n = U32(0); if (n & ~0x80000047u) return 0; return n & 0x80000000u ? atomic_exchange(&s, n) : s; }
F(GetSystemPowerStatus) { u8 *o = P(u8, 0); memset(o, 0, 12); o[0] = 1; o[1] = 128; o[2] = 255; ((u32 *)o)[1] = ((u32 *)o)[2] = ~0u; return 1; }

typedef struct { u16 arch, r; u32 page; u64 min, max, mask; u32 n, type, gran; u16 level, rev; } SysInfo;
_Static_assert(sizeof(SysInfo) == 48, "SYSTEM_INFO");
F(GetSystemInfo) { *P(SysInfo, 0) = (SysInfo){ 9, 0, 4096, 0x10000, 0x7FFFFFFEFFFF, cpu_mask(), (u32)cpu_count(), 8664, 65536, 6, vg_cpu_revision() }; return 0; }
#define f_GetNativeSystemInfo f_GetSystemInfo
static void sys_ram(RamInfo *m) { // hỏi dồn (có game gọi mỗi khung) thì trả số cũ dưới 100 ms
    static RamInfo last; static u64 at; MUTEX(mu); struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); u64 now = (u64)t.tv_sec * 1000 + (u64)t.tv_nsec / 1000000 + 1;
    LOCK(mu);
    if (!at || now - at > 100) {
        ram_info(&last);
        u64 phys = last.total, room = ram_room(&last);
        ram_guest(&last);
        if (last.total > phys) last.total = phys;
        if (last.total < PG) last.total = PG;
        if (last.avail > room) last.avail = room;
        if (last.avail > last.total) last.avail = last.total;
        // ZRAM is shared host pressure relief, not a second guest commit budget.
        if (opt_on(OPT_MEM_PAGE) && opt_page_mb > 0) {
            u64 used = atomic_load(&ram_pages.used), cap = ram_page_size();
            if (used > cap) used = cap;
            if (last.swap_free > cap - used) last.swap_free = cap - used;
            last.swap_total = used + last.swap_free;
        } else last.swap_total = last.swap_free = 0;
        last.total &= ~(PG - 1); last.avail &= ~(PG - 1);
        last.swap_total &= ~(PG - 1); last.swap_free &= ~(PG - 1);
        at = now;
    }
    *m = last;
    UNLOCK(mu);
}
static void mem_info(u64 *total, u64 *avail, u64 *swap, u64 *swap_total) { RamInfo m; sys_ram(&m); *total = m.total; *avail = m.avail; *swap = m.swap_free; *swap_total = m.swap_total; }
extern bool wow_large(void) __attribute__((weak)); // nt_wow_pe.c
enum { WOW_TOP = 0x7FFE0000 }; // engine đặt mọi vùng của tiến trình 32 bit dưới 2 GB, kể cả EXE nhận địa chỉ lớn
void vm_commit_info(u64 *limit, u64 *held) { u64 t, a, s, st; mem_info(&t, &a, &s, &st); *limit = t + st < 64ull << 30 ? 64ull << 30 : t + st; *held = ram_held(RAM_GAME); }
static u64 page_room(u64 free_) { // phần đã cam kết mà chưa chạm tới vẫn tính là đã hứa
    u64 held = ram_held(RAM_GAME), size, rss = 0; FILE *f = held ? fopen("/proc/self/statm", "re") : NULL;
    if (f) { if (fscanf(f, "%llu %llu", (unsigned long long *)&size, (unsigned long long *)&rss) != 2) rss = 0; fclose(f); }
    rss *= host_page(); held = held > rss ? held - rss : 0;
    return held < free_ ? (free_ - held) & ~(PG - 1) : PG;
}
static u64 virtual_room(u64 total) { LOCK(vm_mu); u64 used = region_bytes + 0x1000000; UNLOCK(vm_mu); return used < total ? total - used : PG; }
F(GlobalMemoryStatusEx) {
    u32 *o = P(u32, 0); u64 t, a, s, st, *q = (u64 *)o; if (!o || o[0] != 64) return fail(c, E_PARAM);
    mem_info(&t, &a, &s, &st); o[1] = (u32)(100 - a * 100 / t);
    q[1] = t; q[2] = a; q[3] = t + st; q[4] = page_room(a + s); q[5] = WOW_ON ? 0x7FFE0000 : 0x7FFFFFFE0000; q[6] = virtual_room(q[5]); q[7] = 0; return 1;
}
F(GlobalMemoryStatus) { u32 *o = P(u32, 0); u64 t, a, s, st, *q = (u64 *)o; mem_info(&t, &a, &s, &st); o[0] = 56; o[1] = (u32)(100 - a * 100 / t); q[1] = t; q[2] = a; q[3] = t + st; q[4] = page_room(a + s); q[5] = WOW_ON ? 0x7FFE0000 : 0x7FFFFFFE0000; q[6] = virtual_room(q[5]);
    if (WOW_ON) { u64 cap = wow_large && wow_large() ? 0xFFFFFFFFu : 0x7FFFFFFFu; for (int i = 1; i < 5; i++) if (q[i] > cap) q[i] = cap; } // máy có nhiều RAM hơn 32 bit đếm được: Windows trả mức trần
    return 0; }
F(GetPhysicallyInstalledSystemMemory) { u64 t, a, s, st; mem_info(&t, &a, &s, &st); *P(u64, 0) = round_up(t, 1ull << 30) >> 10; return 1; }
extern u32 thread_cpu(u32 n); // nt_thread.c
F(GetCurrentProcessorNumber) { int n = sched_getcpu(); return thread_cpu(n < 0 ? 0 : (u32)n % (u32)cpu_count()); }
F(GetCurrentProcessorNumberEx) { int n = sched_getcpu(); *P(u32, 0) = thread_cpu(n < 0 ? 0 : (u32)n % (u32)cpu_count()) << 16; return 0; }
static u64 processor_count(Cpu *c, bool active) {
    u16 group = (u16)U32(0);
    if (group && group != 0xffff) return fail(c, E_PARAM);
    if (active) set_err(c, E_SMALLBUF); // Lần hỏi cỡ thông tin nhóm để lại lỗi 122.
    return (u32)cpu_count();
}
F(GetActiveProcessorCount) { return processor_count(c, true); }
F(GetMaximumProcessorCount) { return processor_count(c, false); }
F(GetActiveProcessorGroupCount) { set_err(c, E_SMALLBUF); return 1; }
F(GetMaximumProcessorGroupCount) { return 1; }
F(GetNumaHighestNodeNumber) { *P(u32, 0) = 0; return 1; }
F(GetNumaNodeProcessorMask) { *P(u64, 1) = cpu_mask(); return 1; }
F(GetNumaProcessorNode) { *P(u8, 1) = 0; return 1; }
F(GetLogicalProcessorInformation) { // 32 byte mỗi dòng
    u32 n = (u32)cpu_count(), need = (n * 3 + 3) * 32; u64 *o = P(u64, 0);
    if (WOW_ON) { // 24 byte: mặt nạ và loại đều 4 byte
        u8 *q = P(u8, 0); need = (n * 3 + 3) * 24;
        if (!q || *P(u32, 1) < need) { *P(u32, 1) = need; return fail(c, E_SMALLBUF); }
        *P(u32, 1) = need; memset(q, 0, need);
        #define LINE(mask, rel) (*(u32 *)(void *)q = (u32)(mask), *(u32 *)(void *)(q + 4) = (rel))
        #define CACHE(level, ways, size, type) (q[8] = (level), q[9] = (ways), *(u16 *)(void *)(q + 10) = 64, *(u32 *)(void *)(q + 12) = (size), *(u32 *)(void *)(q + 16) = (type))
        for (u32 i = 0; i < n; i++) { LINE(1ull << i, 0); q += 24; LINE(1ull << i, 2); CACHE(1, 8, 32768, 2); q += 24; LINE(1ull << i, 2); CACHE(1, 8, 32768, 1); q += 24; }
        LINE(cpu_mask(), 2); CACHE(3, 16, 4u << 20, 0); q += 24; LINE(cpu_mask(), 1); q += 24; LINE(cpu_mask(), 3);
        #undef LINE
        #undef CACHE
        return 1;
    }
    if (!o || *P(u32, 1) < need) { *P(u32, 1) = need; return fail(c, E_SMALLBUF); }
    *P(u32, 1) = need; memset(o, 0, need);
    for (u32 i = 0; i < n; i++, o += 12) {
        o[0] = o[4] = o[8] = 1ull << i; ((u32 *)o)[2] = 0; ((u32 *)o)[10] = ((u32 *)o)[18] = 2;
        for (int k = 0; k < 2; k++) { u8 *e = (u8 *)(o + 4 + k * 4) + 16; e[0] = 1; e[1] = 8; *(u16 *)(e + 2) = 64; *(u32 *)(e + 4) = 32768; *(u32 *)(e + 8) = k ? 1 : 2; }
    }
    o[0] = cpu_mask(); ((u32 *)o)[2] = 2; { u8 *e = (u8 *)o + 16; e[0] = 3; e[1] = 16; *(u16 *)(e + 2) = 64; *(u32 *)(e + 4) = 4 << 20; }
    o[4] = cpu_mask(); ((u32 *)o)[10] = 1; o[8] = cpu_mask(); ((u32 *)o)[18] = 3;
    return 1;
}
F(GetLogicalProcessorInformationEx) {
    u32 kind = U32(0), n = (u32)cpu_count(); u8 b[64 * 48 + 48 * 2 + 56 + 80], *p = b;
    memset(b, 0, sizeof b);
    #define ENT(k, len) (*(u32 *)p = (k), *(u32 *)(p + 4) = (len))
    if (WOW_ON) { // GROUP_AFFINITY 12 byte
        if (kind == 0 || kind == 0xffff) for (u32 i = 0; i < n; i++, p += 44) { ENT(0, 44); *(u16 *)(p + 30) = 1; *(u32 *)(p + 32) = 1u << i; }
        if (kind == 1 || kind == 0xffff) { ENT(1, 44); *(u16 *)(p + 30) = 1; *(u32 *)(p + 32) = (u32)cpu_mask(); p += 44; }
        if (kind == 2 || kind == 0xffff) { ENT(2, 52); p[8] = 3; p[9] = 16; *(u16 *)(p + 10) = 64; *(u32 *)(p + 12) = 4 << 20; *(u16 *)(p + 38) = 1; *(u32 *)(p + 40) = (u32)cpu_mask(); p += 52; }
        if (kind == 3 || kind == 0xffff) { ENT(3, 44); *(u16 *)(p + 30) = 1; *(u32 *)(p + 32) = (u32)cpu_mask(); p += 44; }
        if (kind == 4 || kind == 0xffff) { ENT(4, 76); *(u16 *)(p + 8) = *(u16 *)(p + 10) = 1; p[32] = p[33] = (u8)n; *(u32 *)(p + 72) = (u32)cpu_mask(); p += 76; }
        kind = 0xfffe;
    }
    if (kind == 0 || kind == 0xffff) for (u32 i = 0; i < n; i++, p += 48) { ENT(0, 48); *(u16 *)(p + 30) = 1; *(u64 *)(p + 32) = 1ull << i; }
    if (kind == 1 || kind == 0xffff) { ENT(1, 48); *(u16 *)(p + 30) = 1; *(u64 *)(p + 32) = cpu_mask(); p += 48; }
    if (kind == 2 || kind == 0xffff) { ENT(2, 56); p[8] = 3; p[9] = 16; *(u16 *)(p + 10) = 64; *(u32 *)(p + 12) = 4 << 20; *(u16 *)(p + 38) = 1; *(u64 *)(p + 40) = cpu_mask(); p += 56; }
    if (kind == 3 || kind == 0xffff) { ENT(3, 48); *(u16 *)(p + 30) = 1; *(u64 *)(p + 32) = cpu_mask(); p += 48; }
    if (kind == 4 || kind == 0xffff) { ENT(4, 80); *(u16 *)(p + 8) = *(u16 *)(p + 10) = 1; p[32] = p[33] = (u8)n; *(u64 *)(p + 72) = cpu_mask(); p += 80; }
    #undef ENT
    u32 need = (u32)(p - b), cap = *P(u32, 2); *P(u32, 2) = need;
    if (!arg(c, 1) || cap < need) return fail(c, E_SMALLBUF);
    memcpy(P(void, 1), b, need); return 1;
}
F(IsProcessorFeaturePresent) { // FASTFAIL (23) báo không có để CRT kết thúc bằng đường bình thường
    static const u64 yes = 1ull << 2 | 1ull << 3 | 1ull << 6 | 1ull << 8 | 1ull << 9 | 1ull << 10 | 1ull << 12 | 1ull << 13 | 1ull << 14 | 1ull << 32 | 1ull << 36 | 1ull << 37 | 1ull << 38;
    if (cpu_avx && (U32(0) == 17 || U32(0) == 39 || U32(0) == 40)) return 1; // XSAVE, AVX, AVX2: khớp với CPUID
    return U32(0) < 64 && (yes >> U32(0) & 1);
}
extern u32 proc_guest_machine(u64 h, u16 *machine) __attribute__((weak));
static u64 query_wow_machine(Cpu *c, bool extended) {
    u16 machine = WOW_ON ? 0x14c : 0x8664;
    u64 h = arg(c, 0);
    // IsWow64Process2(NULL, ...) queries the native architecture only.
    if (extended && !h) machine = 0;
    else {
        u32 error = proc_guest_machine ? proc_guest_machine(h, &machine) : (h == BAD_HANDLE ? 0 : E_HANDLE);
        if (error) return fail(c, error);
    }
    if (!arg(c, 1)) return fail(c, 998);
    if (extended) {
        *P(u16, 1) = machine == 0x14c ? machine : 0;
        if (P(u16, 2)) *P(u16, 2) = 0x8664;
    } else *P(u32, 1) = machine == 0x14c;
    return 1;
}
F(IsWow64Process) { return query_wow_machine(c, false); }
F(IsWow64Process2) { return query_wow_machine(c, true); }
F(Wow64DisableWow64FsRedirection) {
    if (!WOW_ON) return fail(c, E_FUNCTION);
    if (!P(u64, 0)) return fail(c, E_PARAM);
    *P(u64, 0) = wow_fs_disabled;
    wow_fs_disabled = 1;
    return 1;
}
F(Wow64RevertWow64FsRedirection) {
    if (!WOW_ON) return fail(c, E_FUNCTION);
    wow_fs_disabled = arg(c, 0);
    return 1;
}
F(Wow64EnableWow64FsRedirection) {
    if (WOW_ON) wow_fs_disabled = !(u8)arg(c, 0);
    return 1;
}
#include "nt_maywin.h"
F(GetVersion) { WindowsVersion v = win32_version(); return v.build << 16 | v.minor << 8 | v.major; }
static void ver_fill(u32 *o, bool w, WindowsVersion v) { // OSVERSIONINFO(EX)
    bool ex = o[0] >= (w ? 284u : 156u);
    o[1] = v.major; o[2] = v.minor; o[3] = v.build; o[4] = 2;
    u8 *e = (u8 *)(o + 5) + (w ? 256 : 128); memset(o + 5, 0, w ? 256 : 128);
    if (ex) { memset(e, 0, 8); *(u16 *)(e + 4) = 0x100; e[6] = 1; }
}
AW(GetVersionEx) { u32 *o = P(u32, 0); if (o[0] < (w ? 276u : 148u)) return fail(c, E_SMALLBUF); ver_fill(o, w, win32_version()); return 1; }
F(RtlGetVersion) {
    u32 *o = P(u32, 0);
    if (!o) return 0xC000000Du;
    if (o[0] < 276) { // Windows không xét cỡ và chỉ ghi ký tự kết thúc vào chuỗi: .NET (Avalonia) đưa struct khai theo ANSI, ngắn hơn
        u32 t[71] = { 276 };
        ver_fill(t, true, native_version);
        memcpy(o + 1, t + 1, 16); *(u16 *)(o + 5) = 0;
        return 0;
    }
    ver_fill(o, true, native_version);
    return 0;
}
F(RtlGetNtVersionNumbers) { if (P(u32, 0)) *P(u32, 0) = 10; if (P(u32, 1)) *P(u32, 1) = 0; if (P(u32, 2)) *P(u32, 2) = 0xF0000000u | WIN_BUILD; return 0; }
F(VerSetConditionMask) { u64 m = arg(c, 0); for (int i = 0; i < 8; i++) if (U32(1) >> i & 1) { m |= (u64)(U32(2) & 7) << (i * 3); break; } return m | 1ull << 63; }
static bool ver_check(const u32 *v, u32 type, u64 mask, bool w, WindowsVersion os) {
    const u8 *e = (const u8 *)(v + 5) + (w ? 256 : 128);
    #define COND(i) ((u32)(mask >> ((i) * 3)) & 7)
    #define TEST_(i, have, want) do { u32 k_ = COND(i); i64 a_ = (have), b_ = (want); if (!(k_ == 1 ? a_ == b_ : k_ == 2 ? a_ > b_ : k_ == 3 ? a_ >= b_ : k_ == 4 ? a_ < b_ : k_ == 5 ? a_ <= b_ : k_ == 6 ? (a_ & b_) == b_ : (a_ & b_) != 0)) return false; } while (0)
    if (type & 0x80) TEST_(7, 1, e[6]);
    if (type & 4) TEST_(2, os.build, v[3]);
    if (type & 8) TEST_(3, 2, v[4]);
    if (type & 0x40) { if (COND(6) == 6 ? (0x100 & *(const u16 *)(e + 4)) != *(const u16 *)(e + 4) : !(0x100 & *(const u16 *)(e + 4))) return false; }
    // số chính, phụ, bản vá so theo thứ tự: phần trước đã khác thì khỏi so phần sau
    const u32 have[4] = { os.major, os.minor, 0, 0 }; const u32 want[4] = { v[1], v[2], *(const u16 *)e, *(const u16 *)(e + 2) }; static const u8 bit[4] = { 1, 0, 5, 4 };
    for (int i = 0; i < 4; i++) if (type >> bit[i] & 1) { if (have[i] != want[i] || i == 3 || !(type & (i == 0 ? 0x31u : i == 1 ? 0x30u : 0x10u))) { TEST_(bit[i], have[i], want[i]); if (have[i] != want[i]) break; } }
    return true;
}
AW(VerifyVersionInfo) { return ver_check(P(u32, 0), U32(1), arg(c, 2), w, win32_version()) ? 1 : fail(c, E_OLDWIN); }
F(RtlVerifyVersionInfo) { return ver_check(P(u32, 0), U32(1), arg(c, 2), true, native_version) ? 0 : 0xC0000059; }
F(GetProductInfo) { *P(u32, 4) = 0x30; return 1; }
F(GetCurrentPackageId) { return 15700; }
F(GetCurrentPackageFullName) { return 15700; }
F(GetCurrentPackageFamilyName) { return 15700; }
AW(GetFirmwareEnvironmentVariable) { return fail(c, E_FUNCTION); }
F(GetFirmwareType) { *P(u32, 0) = 2; return 1; }
// Bảng SMBIOS dựng từ số liệu đã khai trong registry: trò chơi đọc để biết máy và cỡ RAM
static u32 smbios(u8 *o, u32 cap) {
    u8 b[1024] = { 0, 3, 3, 0 }; u32 n = 8; u16 id = 0; u64 t, a, s, st; mem_info(&t, &a, &s, &st); const u32 mb = (u32)(round_up(t, 1ull << 30) >> 20);
    #define ROW(type, len) (at = n, b[n] = (type), b[n + 1] = (len), memcpy(b + n + 2, &id, 2), id++, n += (len))
    #define PUT(off, size, v) do { u64 v_ = (v); memcpy(b + at + (off), &v_, size); } while (0)
    #define TEXTS(...) do { static const char *const t_[] = { __VA_ARGS__ }; for (size_t i_ = 0; i_ < sizeof t_ / sizeof *t_; i_++) { memcpy(b + n, t_[i_], strlen(t_[i_]) + 1); n += (u32)strlen(t_[i_]) + 1; } n++; } while (0)
    u32 at;
    ROW(0, 26); PUT(4, 1, 1); PUT(5, 1, 2); PUT(8, 1, 3); PUT(9, 1, 0xFF); PUT(10, 8, 8); PUT(19, 1, 8); PUT(20, 1, 5); PUT(22, 2, 0xFFFF); TEXTS("Vigil", "5.0", "01/01/2024");
    ROW(1, 27); PUT(4, 1, 1); PUT(5, 1, 2); PUT(6, 1, 3); PUT(7, 1, 4); PUT(24, 1, 6); TEXTS("Vigil", "Vigil PC", "1.0", "0");
    ROW(2, 15); PUT(4, 1, 1); PUT(5, 1, 2); PUT(14, 1, 0); PUT(13, 1, 10); TEXTS("Vigil", "Vigil PC");
    ROW(3, 21); PUT(4, 1, 1); PUT(5, 1, 3); PUT(9, 4, 0x03030303); TEXTS("Vigil");
    ROW(4, 48); PUT(4, 1, 1); PUT(5, 1, 3); PUT(6, 1, 2); PUT(7, 1, 2); PUT(16, 1, 3); PUT(24, 1, 0x41); PUT(26, 2, 0xFFFF); PUT(28, 4, 0xFFFFFFFF); PUT(35, 1, cpu_count()); PUT(36, 1, cpu_count()); PUT(37, 1, cpu_count()); TEXTS("CPU 0", "GenuineIntel", "Vigil CPU");
    ROW(16, 23); u16 array = (u16)(id - 1); PUT(4, 1, 3); PUT(5, 1, 3); PUT(6, 1, 3); PUT(7, 4, mb < 0x200000 ? mb << 10 : 0x80000000u); PUT(11, 2, 0xFFFE); PUT(13, 2, 1); PUT(15, 8, (u64)mb << 20); n += 2;
    ROW(17, 40); PUT(4, 2, array); PUT(6, 2, 0xFFFE); PUT(8, 2, 64); PUT(10, 2, 64); PUT(12, 2, mb < 0x7FFF ? mb : 0x7FFF); PUT(14, 1, 9); PUT(16, 1, 1); PUT(18, 1, 26); PUT(28, 4, mb < 0x7FFF ? 0 : mb); TEXTS("DIMM 0");
    ROW(127, 4); n += 2; (void)at;
    #undef ROW
    #undef PUT
    #undef TEXTS
    u32 len = n - 8; memcpy(b + 4, &len, 4);
    if (o && cap >= n) memcpy(o, b, n);
    return n;
}
F(GetSystemFirmwareTable) { u32 k = U32(0); if (k == 0x52534D42) { u32 n = smbios(P(u8, 2), U32(3)); if (P(u8, 2) && U32(3) < n) set_err(c, E_SMALLBUF); return n; } return fail(c, k == 0x41435049 || k == 0x4649524D ? E_NOTFOUND : E_FUNCTION); }
F(EnumSystemFirmwareTables) { // RSMB có một bảng số 0; ACPI chỉ kê bảng FACP để biết là có
    u32 k = U32(0); if (k != 0x52534D42 && k != 0x41435049 && k != 0x4649524D) return fail(c, E_FUNCTION);
    if (k == 0x4649524D) return 0;
    if (P(u32, 1) && U32(2) >= 4) *P(u32, 1) = k == 0x52534D42 ? 0 : 0x50434146;
    return 4;
}
F(EncodePointer) { return arg(c, 0) ? arg(c, 0) ^ 0x5647000000005647ull : 0x5647ull << 48; }
F(DecodePointer) { u64 v = arg(c, 0); return v == 0x5647ull << 48 ? 0 : v ^ 0x5647000000005647ull; }
#define f_RtlEncodePointer f_EncodePointer
#define f_RtlDecodePointer f_DecodePointer
#define f_EncodeSystemPointer f_EncodePointer
#define f_DecodeSystemPointer f_DecodePointer
F(EncodeRemotePointer) { *P(u64, 2) = arg(c, 1); return 0; }
F(DecodeRemotePointer) { *P(u64, 2) = arg(c, 1); return 0; }
static _Atomic u32 search_mode;
F(SetSearchPathMode) {
    u32 mode = U32(0);
    if (mode != 1 && mode != 0x8001 && mode != 0x10000) return fail(c, E_PARAM);
    u32 old = atomic_load(&search_mode);
    do {
        if (old & 0x8000) return fail(c, E_ACCESS);
    } while (!atomic_compare_exchange_weak(&search_mode, &old, mode));
    return 1;
}
F(MulDiv) {
    i64 a = I32(0), b = I32(1), d = I32(2);
    if (!d) return BAD32;
    i64 p = a * b; if (d < 0) { d = -d; p = -p; }
    i64 r = p >= 0 ? (p + d / 2) / d : -((-p + d / 2) / d);
    return r > INT32_MAX || r < INT32_MIN ? BAD32 : (u32)r;
}
F(Beep) { return 1; }

// SearchPath: thư mục hiện tại, Windows, rồi PATH
AW(SearchPath) {
    STR(dirs, 0); STR(name, 1); STR(ext, 2); char list[PMAX * 4], n[PMAX], t[PMAX * 2], h[PMAX], f[PMAX]; struct stat st;
    if (!name || !*name) return fail(c, E_PARAM);
    bool dot = false; for (const char *q = name; *q; q++) dot = *q == '.' ? true : is_sep(*q) ? false : dot;
    snprintf(n, sizeof n, "%s%s", name, ext && !dot ? ext : "");
    if (is_sep(n[0]) || n[1] == ':') strcpy(list, "");
    else if (dirs) snprintf(list, sizeof list, "%s", dirs);
    else { char *p = env_dup("PATH"); Module *m = main_module; char own[1024] = ""; if (m) { snprintf(own, sizeof own, "%s", m->path); char *s = strrchr(own, '\\'); if (s) *s = 0; } snprintf(list, sizeof list, (atomic_load(&search_mode) & 1) ? "%s;C:\\Windows\\system32;C:\\Windows;.;%.8000s" : "%s;.;C:\\Windows\\system32;C:\\Windows;%.8000s", own, p ? p : ""); free(p); }
    for (char *s = list, *e;; s = e + 1) {
        e = s + strcspn(s, ";"); bool last = !*e; *e = 0;
        snprintf(t, sizeof t, "%s%s%s", s, *s && !is_sep(e[-1]) ? "\\" : "", n);
        // SearchPath accepts directories and preserves an explicit trailing separator.
        bool trailing = is_sep(t[strlen(t) - 1]);
        if (path_host_read(t, h, sizeof h) && !stat(h, &st) &&
            (!trailing || S_ISDIR(st.st_mode)) && path_full(t, f, sizeof f)) {
            size_t len = strlen(f);
            if (trailing && f[len - 1] != '\\') {
                if (len + 1 >= sizeof f) return fail(c, E_TOOLONG);
                f[len++] = '\\';
                f[len] = 0;
            }
            u32 r = str_out(P(void, 4), U32(3), f, w);
            if (P(u64, 5) && r < U32(3)) {
                char *b = strrchr(f, '\\');
                u64 offset = 0;
                if (b && b[1]) {
                    *b = 0;
                    offset = w ? (a2w(f, -1, NULL, 0) + 1) * 2 : strlen(f) + 1;
                }
                *P(u64, 5) = arg(c, 4) + offset;
            }
            return r;
        }
        if (last) return fail(c, E_NOFILE);
    }
}

// ======== FormatMessage ========

static const struct { u32 code; const char *text; } messages[] = {
    { 0, "The operation completed successfully." }, { 1, "Incorrect function." }, { 2, "The system cannot find the file specified." }, { 3, "The system cannot find the path specified." },
    { 4, "The system cannot open the file." }, { 5, "Access is denied." }, { 6, "The handle is invalid." }, { 8, "Not enough memory resources are available to process this command." }, { 11, "An attempt was made to load a program with an incorrect format." },
    { 13, "The data is invalid." }, { 14, "Not enough memory resources are available to complete this operation." }, { 15, "The system cannot find the drive specified." }, { 17, "The system cannot move the file to a different disk drive." }, { 18, "There are no more files." },
    { 19, "The media is write protected." }, { 21, "The device is not ready." }, { 24, "The program issued a command but the command length is incorrect." }, { 31, "A device attached to the system is not functioning." },
    { 32, "The process cannot access the file because it is being used by another process." }, { 33, "The process cannot access the file because another process has locked a portion of the file." }, { 38, "Reached the end of the file." },
    { 50, "The request is not supported." }, { 80, "The file exists." }, { 87, "The parameter is incorrect." }, { 109, "The pipe has been ended." }, { 110, "The system cannot open the device or file specified." }, { 111, "The file name is too long." }, { 112, "There is not enough space on the disk." },
    { 120, "This function is not supported on this system." }, { 121, "The semaphore timeout period has expired." }, { 122, "The data area passed to a system call is too small." }, { 123, "The filename, directory name, or volume label syntax is incorrect." }, { 126, "The specified module could not be found." }, { 127, "The specified procedure could not be found." },
    { 131, "An attempt was made to move the file pointer before the beginning of the file." }, { 145, "The directory is not empty." }, { 158, "The segment is already unlocked." }, { 161, "The specified path is invalid." }, { 170, "The requested resource is in use." }, { 183, "Cannot create a file when that file already exists." }, { 187, "The specified system semaphore name was not found." },
    { 193, "%1 is not a valid Win32 application." }, { 203, "The system could not find the environment option that was entered." }, { 206, "The filename or extension is too long." }, { 230, "The pipe state is invalid." }, { 231, "All pipe instances are busy." }, { 232, "The pipe is being closed." }, { 234, "More data is available." }, { 258, "The wait operation timed out." }, { 259, "No more data is available." },
    { 267, "The directory name is invalid." }, { 288, "Attempt to release mutex not owned by caller." }, { 299, "Only part of a ReadProcessMemory or WriteProcessMemory request was completed." }, { 317, "The system cannot find message text for message number 0x%1 in the message file for %2." }, { 487, "Attempt to access invalid address." }, { 534, "Arithmetic result exceeded 32 bits." },
    { 995, "The I/O operation has been aborted because of either a thread exit or an application request." }, { 996, "Overlapped I/O event is not in a signaled state." }, { 997, "Overlapped I/O operation is in progress." }, { 998, "Invalid access to memory location." }, { 1001, "Recursion too deep; the stack overflowed." },
    { 1006, "The volume for a file has been externally altered so that the opened file is no longer valid." }, { 1008, "An attempt was made to reference a token that does not exist." }, { 1060, "The specified service does not exist as an installed service." }, { 1113, "No mapping for the Unicode character exists in the target multi-byte code page." }, { 1114, "A dynamic link library (DLL) initialization routine failed." },
    { 1117, "The request could not be performed because of an I/O device error." }, { 1132, "The base address or the file offset specified does not have the proper alignment." }, { 1150, "The specified program requires a newer version of Windows." }, { 1155, "No application is associated with the specified file for this operation." }, { 1168, "Element not found." }, { 1223, "The operation was canceled by the user." },
    { 1314, "A required privilege is not held by the client." }, { 1359, "An internal error occurred." }, { 1400, "Invalid window handle." }, { 1407, "Cannot find window class." }, { 1410, "Class already exists." }, { 1411, "Class does not exist." }, { 1450, "Insufficient system resources exist to complete the requested service." }, { 1455, "The paging file is too small for this operation to complete." },
    { 1460, "This operation returned because the timeout period expired." }, { 1812, "The specified image file did not contain a resource section." }, { 1813, "The specified resource type cannot be found in the image file." }, { 1814, "The specified resource name cannot be found in the image file." }, { 1815, "The specified resource language ID cannot be found in the image file." }, { 14001, "The application has failed to start because its side-by-side configuration is incorrect. Please see the application event log or use the command-line sxstrace.exe tool for more detail." }, { 2000, "The pixel format is invalid." },
    { 10013, "An attempt was made to access a socket in a way forbidden by its access permissions." }, { 10022, "An invalid argument was supplied." }, { 10035, "A non-blocking socket operation could not be completed immediately." }, { 10048, "Only one usage of each socket address (protocol/network address/port) is normally permitted." },
    { 10054, "An existing connection was forcibly closed by the remote host." }, { 10060, "A connection attempt failed because the connected party did not properly respond after a period of time, or established connection failed because connected host has failed to respond." }, { 10061, "No connection could be made because the target machine actively refused it." }, { 11001, "No such host is known." },
    { 0x80004001, "Not implemented" }, { 0x80004002, "No such interface supported" }, { 0x80004003, "Invalid pointer" }, { 0x80004005, "Unspecified error" }, { 0x8000FFFF, "Catastrophic failure" }, { 0x80040154, "Class not registered" }, { 0x800401F0, "CoInitialize has not been called." },
    { 0x887A0001, "The application made a call that is invalid. Either the parameters of the call or the state of some object was incorrect. Enable the D3D debug layer in order to see details via debug messages." }, { 0x887A0002, "The object was not found. If calling IDXGIFactory::EnumAdaptes, there is no adapter with the specified ordinal." }, { 0x887A0004, "The specified device interface or feature level is not supported on this system." },
    { 0x887A0005, "The GPU device instance has been suspended. Use GetDeviceRemovedReason to determine the appropriate action." }, { 0x887A0006, "The GPU will not respond to more commands, most likely because of an invalid command passed by the calling application." }, { 0x887A0007, "The GPU will not respond to more commands, most likely because some other application submitted invalid commands. The calling application should re-create the device and continue." },
    { 0x887A0020, "The driver encountered a problem and was put into the device removed state." }, { 0x887A0022, "The requested functionality is not supported by the device or the driver." },
};
static const char *message_text(u32 code) {
    if ((code & 0xFFFF0000u) == 0x80070000u) code &= 0xFFFF; // HRESULT bọc mã Win32
    for (size_t i = 0; i < sizeof messages / sizeof *messages; i++) if (messages[i].code == code) return messages[i].text;
    return NULL;
}
typedef struct { char *s; size_t n, cap; } Text;
static void text_add(Text *t, const char *s, size_t n) { if (t->n + n + 1 > t->cap) t->s = realloc(t->s, t->cap = (t->n + n + 1) * 2); memcpy(t->s + t->n, s, n); t->n += n; t->s[t->n] = 0; }
static void insert_arg(Text *t, u64 v, const char *spec, size_t sn, bool w) { // spec: phần trong !...!, mặc định là "s"
    char f[40], b[512]; char k = sn ? spec[sn - 1] : 's'; size_t i = 0;
    while (i < sn && i < 16 && strchr("-+ #0123456789.", spec[i])) i++;
    bool wide = w, ll = false; for (size_t j = i; j < sn; j++) { if (spec[j] == 'h') wide = false; if (spec[j] == 'l' || spec[j] == 'w') wide = true; if (spec[j] == 'I' || (spec[j] == 'l' && j + 1 < sn && spec[j + 1] == 'l')) ll = true; }
    if (k == 'S') { wide = !w; k = 's'; }
    if (k == 's') {
        char *own = v && wide ? w2a_dup((u16 *)v, -1) : NULL; const char *s = own ? own : v ? (char *)v : "(null)";
        snprintf(f, sizeof f, "%%%.*ss", (int)i, spec); int n = snprintf(NULL, 0, f, s); char *o = malloc((size_t)n + 1); snprintf(o, (size_t)n + 1, f, s); text_add(t, o, (size_t)n); free(o); free(own);
    } else if (k == 'c' || k == 'C') { u16 u = (u16)v; char o[8]; size_t n = w2a(&u, 1, o, sizeof o); text_add(t, o, n); }
    else if (strchr("diuxXop", k)) {
        snprintf(f, sizeof f, "%%%.*sll%c", (int)i, spec, k == 'p' ? 'X' : k); bool sg = k == 'd' || k == 'i';
        int n = snprintf(b, sizeof b, f, ll || k == 'p' ? (long long)v : sg ? (long long)(i32)v : (long long)(u32)v); text_add(t, b, (size_t)n);
    }
}
static u64 message_arg(u64 args, int index, bool x86) {
    return x86 ? ((u32 *)args)[index] : ((u64 *)args)[index];
}
// Thông điệp trong RT_MESSAGETABLE của một module (FORMAT_MESSAGE_FROM_HMODULE): chuỗi UTF-8, malloc
static char *module_message(u64 h, u32 id, u32 lang, u32 *err) {
    static const struct { u32 code; const char *text; } status[] = { // phần hay gặp trong bảng của ntdll
        { 0, "STATUS_WAIT_0" }, { 0x80000003, "{EXCEPTION}\r\nBreakpoint\r\nA breakpoint has been reached." }, { 0xC0000005, "The instruction at 0x%p referenced memory at 0x%p. The memory could not be %s." }, { 0xC0000008, "An invalid HANDLE was specified." },
        { 0xC000000D, "An invalid parameter was passed to a service or function." }, { 0xC0000017, "{Not Enough Quota}\r\nNot enough virtual memory or paging file quota is available to complete the specified operation." }, { 0xC000001D, "{EXCEPTION}\r\nIllegal Instruction\r\nAn attempt was made to execute an illegal instruction." },
        { 0xC0000022, "{Access Denied}\r\nA process has requested access to an object, but has not been granted those access rights." }, { 0xC0000094, "{EXCEPTION}\r\nInteger division by zero." }, { 0xC0000096, "{EXCEPTION}\r\nPrivileged instruction." }, { 0xC00000FD, "A new guard page for the stack cannot be created." },
        { 0xC0000135, "The code execution cannot proceed because %hs was not found. Reinstalling the program may fix this problem. " }, { 0xC0000139, "The procedure entry point %hs could not be located in the dynamic link library %hs. " }, { 0xC0000142, "{DLL Initialization Failed}\r\nInitialization of the dynamic link library %hs failed. The process is terminating abnormally." }, { 0xC0000409, "The system detected an overrun of a stack-based buffer in this application. This overrun could potentially allow a malicious user to gain control of this application." } };
    u32 size = 0, blocks; const u8 *t = ldr_resource(h, 11, 1, lang, &size, err); ModView v;
    if (h && ldr_view_at(h, &v) && !strcmp(v.name, "ntdll.dll")) for (size_t i = 0; i < sizeof status / sizeof *status; i++) if (status[i].code == id) { char *s = NULL; return asprintf(&s, "%s\r\n", status[i].text) < 0 ? NULL : s; }
    if (!t) { if (*err == 1812 || *err == 1813) *err = 317; return NULL; }
    *err = 317;
    if (size < 4) return NULL;
    memcpy(&blocks, t, 4);
    for (u32 i = 0; i < blocks && 4 + 12ull * (i + 1) <= size; i++) {
        u32 b[3]; memcpy(b, t + 4 + 12 * i, 12);   // số đầu, số cuối, chỗ của mục đầu
        if (id < b[0] || id > b[1]) continue;
        u64 at = b[2];
        for (u32 k = b[0]; at + 4 <= size; k++) {
            u16 e[2]; memcpy(e, t + at, 4);        // độ dài cả mục, cờ: 1 là UTF-16
            if (e[0] < 4 || at + e[0] > size) return NULL;
            if (k < id) { at += e[0]; continue; }
            const u8 *s = t + at + 4; size_t n = e[0] - 4u;
            if (e[1] & 1) { u16 *w = malloc(n + 2); if (!w) return NULL; memcpy(w, s, n); w[n / 2] = 0; char *r = w2a_dup(w, -1); free(w); return r; }
            return strndup((const char *)s, n);
        }
    }
    return NULL;
}
// Lời gọi nội bộ của engine vẫn có ô 8 byte khi đang chạy EXE 32 bit.
u64 nt_format_message(Cpu *c, bool w, const u32 *a);
AW(FormatMessage) { return nt_format_message(c, w, NULL); }
u64 nt_format_message(Cpu *c, bool w, const u32 *a) {
    bool x86 = a != NULL;
    u32 fl = a ? a[0] : U32(0), cap = a ? a[5] : U32(5), width = fl & 0xFF;
    u64 source = a ? a[1] : arg(c, 1), out = a ? a[4] : arg(c, 4);
    char *own = NULL; const char *src; Text t = { 0 };
    if ((fl & 0x100) && !out) return fail(c, E_PARAM);
    if (fl & 0x400) { src = w ? (own = w2a_dup((u16 *)source, -1)) : (char *)source; }
    else {
        u32 id = a ? a[2] : U32(2), lang = a ? a[3] : U32(3), err = 317;
        if (fl & 0x800) own = module_message(source, id, lang & 0xffff, &err);
        src = own ? own : fl & 0x1000 ? message_text(id) : NULL;
        if (!src) return fail(c, err);
        if (!own) { own = malloc(strlen(src) + 3); sprintf(own, "%s\r\n", src); }
        src = own;
    }
    // Mảng truyền trực tiếp, còn va_list truyền qua con trỏ. Chỉ đọc ô được tham chiếu.
    u64 args = a ? a[6] : arg(c, 6);
    if (fl & 0x200) args = 0;
    if (args && !(fl & 0x2000)) args = x86 ? *(u32 *)args : *(u64 *)args;
    text_add(&t, "", 0); int extra = 0;
    for (const char *p = src; *p;) {
        if (*p == '\r' || *p == '\n') {
            p += p[0] == '\r' && p[1] == '\n' ? 2 : 1;
            if (width == 0xFF) { if (t.n && t.s[t.n - 1] != ' ') text_add(&t, " ", 1); } else text_add(&t, "\r\n", 2);
            continue;
        }
        if (*p != '%' || !p[1]) { text_add(&t, p++, 1); continue; }
        char k = p[1];
        if (k >= '1' && k <= '9' && !(fl & 0x200)) {
            int i = k - '0'; p += 2; if (*p >= '0' && *p <= '9') i = i * 10 + *p++ - '0';
            const char *spec = "s"; size_t sn = 1;
            if (*p == '!') { const char *e = strchr(p + 1, '!'); if (e) { spec = p + 1; sn = (size_t)(e - spec); p = e + 1; } }
            if (!args) { free(own); free(t.s); return fail(c, E_PARAM); }
            char sb[40]; size_t so = 0; // dấu * trong khuôn lấy thêm một tham số
            for (size_t j = 0; j < sn && so < 24; j++) if (spec[j] == '*') so += (size_t)snprintf(sb + so, sizeof sb - so, "%d", (int)message_arg(args, i - 1 + extra++, x86)); else sb[so++] = spec[j];
            insert_arg(&t, message_arg(args, i - 1 + extra, x86), sb, so, w);
            continue;
        }
        if (k >= '1' && k <= '9') { text_add(&t, p, 2); p += 2; continue; }
        p += 2;
        if (k == '0') break;
        if (k == 'n') text_add(&t, "\r\n", 2); else if (k == 'r') text_add(&t, "\r", 1); else if (k == 't') text_add(&t, "\t", 1); else text_add(&t, &k, 1);
    }
    free(own);
    size_t n = w ? a2w(t.s, -1, NULL, 0) : t.n;
    if (fl & 0x100) { out = (u64)heap_alloc(&proc_heap, ((n + 1 > cap ? n + 1 : cap)) * (w ? 2 : 1), true); if (x86) *(u32 *)(u64)a[4] = (u32)out; else *P(u64, 4) = out; }
    else if (n + 1 > cap) { free(t.s); return fail(c, E_SMALLBUF); }
    if (w) a2w(t.s, -1, (u16 *)out, n + 1); else memcpy((void *)out, t.s, n + 1);
    free(t.s);
    return n;
}

// ======== NLS ========

static const u16 cp1252_hi[32] = { 0x20AC, 0x81, 0x201A, 0x192, 0x201E, 0x2026, 0x2020, 0x2021, 0x2C6, 0x2030, 0x160, 0x2039, 0x152, 0x8D, 0x17D, 0x8F, 0x90, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x2DC, 0x2122, 0x161, 0x203A, 0x153, 0x9D, 0x17E, 0x178 };
static const char b64_utf7[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
static size_t enc7(const u16 *s, size_t len, char *o, size_t cap) {
    size_t n = 0; u32 bits = 0; int count = 0; bool shift = false;
#define PUT7(ch) do { if (n < cap) o[n] = (ch); n++; } while (0)
    for (size_t i = 0; i <= len; i++) {
        u16 u = i == len ? 0 : s[i];
        bool direct = !u || (u < 128 && (isalnum((int)u) || strchr("'(),-./:? \t\r\n", u)));
        if (direct || (u == '+' && !shift)) {
            if (shift) {
                if (count) PUT7(b64_utf7[(bits << (6 - count)) & 63]);
                PUT7('-'); count = 0; shift = false;
            }
            if (i < len) PUT7((char)u);
            if (u == '+') PUT7('-');
        } else {
            if (!shift) { PUT7('+'); shift = true; }
            bits = bits << 16 | u; count += 16;
            while (count >= 6) { count -= 6; PUT7(b64_utf7[(bits >> count) & 63]); }
        }
    }
#undef PUT7
    return n;
}
static size_t dec7(const char *s, size_t len, u16 *o, size_t cap) {
    size_t n = 0;
    for (size_t i = 0; i < len;) {
        u8 ch = (u8)s[i++];
        if (ch == '+' && i < len && s[i] != '-') {
            u32 bits = 0; int count = 0;
            while (i < len && s[i]) {
                const char *p = strchr(b64_utf7, s[i]);
                if (!p) break;
                bits = bits << 6 | (u32)(p - b64_utf7); count += 6; i++;
                if (count >= 16) { count -= 16; if (n < cap) o[n] = (u16)(bits >> count); n++; }
            }
            if (i < len && s[i] == '-') i++;
        } else {
            if (ch == '+' && i < len) i++;
            if (n < cap) o[n] = ch;
            n++;
        }
    }
    return n;
}
static int cp_kind(u32 cp) {
    switch (cp) {
    case 0: case 1: case 2: case 3: case 65001: return CP_U8;
    case 1252: return CP_1252;
    case 28591: return CP_LATIN1;
    case 65000: return CP_U7;
    case 20127: return CP_ASCII;
    default: return nls_page(cp) ? CP_TAB : CP_BAD;
    }
}
#include "nt_core_uni.h"
static u16 base_letter(u16 u);
static u16 *split_text(const u16 *s, size_t n, size_t *len); // MB_COMPOSITE
// Chữ không có trong bảng mã nhưng Windows vẫn đổi sang chữ gần nhất. -1: không có
static int best_fit(u32 cp, u16 u) {
    static const u16 oem[] = { 0x263A,0x263B,0x2665,0x2666,0x2663,0x2660,0x2022,0x25D8,0x25CB,0x25D9,0x2642,0x2640,0x266A,0x266B,0x263C,0x25BA,0x25C4,0x2195,0x203C,0xB6,0xA7,0x25AC,0x21A8,0x2191,0x2193,0x2192,0x2190,0x221F,0x2194,0x25B2,0x25BC };
    if ((cp >= 437 && cp < 870) || cp == 720) for (int i = 0; i < 31; i++) if (oem[i] == u) return i + 1; // hình của các mã điều khiển trên màn hình DOS
    if (u >= 0xFF01 && u <= 0xFF5E) return u - 0xFEE0;
    if ((cp == 932 || cp == 936 || cp == 949 || cp == 950) && (u == 0xD0 || u == 0xD8 || u == 0xF0 || u == 0xF8 || lo16(u) == 0x111 || lo16(u) == 0x127 || lo16(u) == 0x142 || lo16(u) == 0x167)) return -1; // chữ có gạch ngang không tách được dấu
    if (u >= 0xC0 && u < 0x180 && u != 0xD7 && u != 0xF7) { u16 b = base_letter(lo16(u)); return b < 0x80 ? u == lo16(u) ? b : up16(b) : -1; }
    return -1;
}
F(MultiByteToWideChar) {
    int k = cp_kind(U32(0)); const char *s = P(char, 2); i32 n = I32(3), cap = I32(5); u16 *o = P(u16, 4); bool bad = false; size_t put = 0, need;
    if (k == CP_BAD || !s || !n || cap < 0 || (cap && !o) || (void *)s == (void *)o) return fail(c, E_PARAM);
    if (U32(1) & ~0xFu || (k == CP_U8 && U32(0) == 65001 && (U32(1) & ~9u))) return fail(c, E_BADFLAGS);
    size_t len = n < 0 ? strlen(s) + 1 : (size_t)n;
    if (k == CP_U7 && U32(1)) return fail(c, E_BADFLAGS);
    if (k != CP_U7 && k != CP_U8 && (U32(1) & 3) == 3) return fail(c, E_BADFLAGS);
    if (k == CP_TAB && (U32(1) & 10)) { // cần biết có chữ hỏng, hoặc phải tách dấu: đổi ra vùng tạm trước
        u16 *t = malloc((len + 1) * 2), *q = t; need = nls_dec(U32(0), (const u8 *)s, len, t, len, &bad);
        if (bad && (U32(1) & 8)) { free(t); return fail(c, E_NOUNICODE); }
        if (U32(1) & 2) { q = split_text(t, need, &need); free(t); }
        bool fits = need <= (size_t)cap; if (cap && fits) memcpy(o, q, need * 2);
        free(q); return cap && !fits ? fail(c, E_SMALLBUF) : need;
    }
    if (k == CP_U7) need = dec7(s, len, o, (size_t)cap);
    else if (k == CP_U8) need = dec8(s, len, cap ? o : NULL, (size_t)cap, &put, &bad);
    else if (k == CP_TAB) need = nls_dec(U32(0), (const u8 *)s, len, o, (size_t)cap, &bad);
    else { need = len; for (size_t i = 0; i < len && i < (size_t)cap; i++) { u8 b = (u8)s[i]; o[i] = k == CP_1252 && b - 0x80u < 32 ? cp1252_hi[b - 0x80] : k == CP_ASCII ? b & 127 : b; } }
    if (bad && (U32(1) & 8)) return fail(c, E_NOUNICODE);
    if (cap && need > (size_t)cap) return fail(c, E_SMALLBUF);
    return need;
}
F(WideCharToMultiByte) {
    int k = cp_kind(U32(0)); u32 fl = U32(1); const u16 *s = P(u16, 2); i32 n = I32(3), cap = I32(5); char *o = P(char, 4); bool bad = false; size_t put = 0, need;
    if (k == CP_BAD || !s || !n || cap < 0 || (cap && !o) || (void *)s == (void *)o) return fail(c, E_PARAM);
    if (k == CP_U8 && U32(0) == 65001 && (fl & ~0x80u)) return fail(c, E_BADFLAGS);
    size_t len = n < 0 ? wlen(s) + 1 : (size_t)n;
    if (k == CP_U7 && fl) return fail(c, E_BADFLAGS);
    if (k == CP_U7 && (arg(c, 6) || arg(c, 7))) return fail(c, E_PARAM);
    if (k == CP_U7) need = enc7(s, len, o, (size_t)cap);
    else if (k == CP_U8) need = enc8(s, len, cap ? o : NULL, (size_t)cap, &put, &bad);
    else if (k == CP_TAB) {
        u8 def = P(u8, 6) ? *P(u8, 6) : '?';
        need = nls_enc(U32(0), s, len, (u8 *)o, (size_t)cap, def, &bad);
        if (bad && !(fl & 0x400)) {
            // Ưu tiên mã chính xác rồi mới thử chữ Latin bỏ dấu.
            bad = false; need = 0;
            for (size_t i = 0; i < len; i++) {
                u8 tmp[2]; bool missing = false;
                size_t units = s[i] >> 10 == 0x36 && i + 1 < len && s[i+1] >> 10 == 0x37 ? 2 : 1;
                size_t bytes = nls_enc(U32(0), s + i, units, tmp, 2, def, &missing);
                u16 u = s[i];
                int near = missing ? best_fit(U32(0), u) : -1;
                if (near >= 0) tmp[0] = (u8)near;
                else if (missing) bad = true;
                if (need + bytes <= (size_t)cap) memcpy(o + need, tmp, bytes);
                need += bytes; i += units - 1;
            }
        }
    }
    else {
        char def = P(char, 6) ? *P(char, 6) : '?'; need = len;
        for (size_t i = 0; i < len; i++) {
            u16 u = s[i]; int b = -1;
            if (u < 0x80 || (k != CP_ASCII && u >= 0xA0 && u < 0x100) || (k == CP_LATIN1 && u < 0x100)) b = u;
            else if (k == CP_1252) for (int j = 0; j < 32; j++) if (cp1252_hi[j] == u) b = 0x80 + j;
            if (b < 0 && !(fl & 0x400)) b = best_fit(U32(0), u);
            if (b < 0) bad = true;
            if (i < (size_t)cap) o[i] = b < 0 ? def : (char)b;
        }
    }
    if (bad && (fl & 0x80) && k == CP_U8) return fail(c, E_NOUNICODE);
    if (P(u32, 7)) *P(u32, 7) = bad;
    if (cap && need > (size_t)cap) return fail(c, E_SMALLBUF);
    return need;
}
// Cả bảng ANSI và OEM trong cp_kind đều dùng UTF-8.
F(GetACP) { return 65001; }
F(GetOEMCP) { return 65001; }
F(IsValidCodePage) { return U32(0) > 3 && cp_kind(U32(0)) != CP_BAD; }
static bool cp_info(u32 cp, u8 *o) { // CPINFO 20 byte
    int k = cp_kind(cp); if (k == CP_BAD) return false;
    memset(o, 0, 20); *(u32 *)o = k == CP_U7 ? 5 : k == CP_U8 ? 4 : nls_two(cp) ? 2 : 1; o[4] = '?';
    for (int i = 0; i < nls_ndb; i++) if (nls_db[i].cp == cp) memcpy(o + 6, nls_db[i].lead, 6);
    return true;
}
F(GetCPInfo) { return cp_info(U32(0), P(u8, 1)) ? 1 : fail(c, E_PARAM); }
AW(GetCPInfoEx) {
    u8 *o = P(u8, 2); u32 cp = U32(0); if (!cp_info(cp, o)) return fail(c, E_PARAM);
    if (cp < 4) cp = 65001;
    *(u16 *)(o + 18) = cp == 932 ? 0x30FB : cp == 65000 || cp == 65001 ? 0xFFFD : '?'; *(u32 *)(o + 20) = cp; char n[40]; snprintf(n, sizeof n, "%u", cp); str_out(o + 24, 260, n, w); return 1;
}
F(IsDBCSLeadByte) { return 0; }
F(IsDBCSLeadByteEx) { return nls_lead(U32(0), (u8)U32(1)); }

// GetStringType
static u16 ctype1(u16 u) {
    if (u < 0x80) {
        if (u < 0x20 || u == 0x7F) return 0x220 | (u >= 9 && u <= 13 ? 8 : 0) | (u == 9 ? 0x40 : 0);
        if (u == ' ') return 0x248;
        if (u >= '0' && u <= '9') return 0x284;
        if (u >= 'A' && u <= 'Z') return 0x301 | (u <= 'F' ? 0x80 : 0);
        if (u >= 'a' && u <= 'z') return 0x302 | (u <= 'f' ? 0x80 : 0);
        return 0x210;
    }
    if (u < 0xA0) return 0x220 | (u == 0x85 ? 8 : 0);
    if (u == 0xAD) return 0x230;
    if (u == 0xB2 || u == 0xB3 || u == 0xB9) return 0x214;
    if (u != 0xA0 && u != 0xAA && u != 0xB5 && u != 0xBA && u < 0xC0) return 0x210;
    if (u == 0xD7 || u == 0xF7) return 0x210;
    static const u16 of[] = { [UK_LU] = 0x301, [UK_LL] = 0x302, [UK_LT] = 0x303, [UK_LM] = 0x300, [UK_LO] = 0x300, [UK_MN] = 0x200, [UK_MC] = 0x200, [UK_ME] = 0x200, [UK_ND] = 0x204, [UK_NL] = 0x200, [UK_NO] = 0x200,
        [UK_ZS] = 0x248, [UK_ZL] = 0x228, [UK_CC] = 0x220, [UK_CF] = 0x220, [UK_CS] = 0x200, [UK_CO] = 0x200, [UK_P] = 0x210, [UK_SM] = 0x200, [UK_SC] = 0x200, [UK_SK] = 0x200, [UK_SO] = 0x200 };
    u16 v = of[uni_type(u)]; if (u == 0xAA || u == 0xBA) v = 0x302;
    u16 n = u >= 0xFF10 && u <= 0xFF46 ? u - 0xFEE0 : 0;         // chữ số hệ 16 cả cỡ cũng tính
    return v | ((n >= '0' && n <= '9') || (n >= 'A' && n <= 'F') || (n >= 'a' && n <= 'f') ? 0x80 : 0);
}
static u16 ctype3(u16 u) { // kana, chữ Hán, cỡ rộng hẹp, dấu, ký hiệu
    if (u < 0x20 || u == 0x7F) return u >= 9 && u <= 13 ? 8 : 0;
    if (u < 0x7F) return isalpha(u) ? 0x8040 : isdigit(u) ? 0x40 : u == '-' || u == '\'' ? 0x440 : u == '_' ? 0x448 : 0x48;
    u8 k = uni_type(u); u16 t = 0; u32 p[18];
    if (k >= UK_LU && k <= UK_LO) { t = 0x8000; if (u < 0x3000 && uni_split(u, false, p) > 1) t |= u < 0x180 ? 3 : 2; }
    else if (k == UK_MN || k == UK_ME) t = u >= 0x300 && u < 0x370 ? 3 : 1;
    else if (k == UK_ZS || k == UK_ZL || k >= UK_P || (k == UK_NO && u < 0x100)) t = 8;
    if (u >= 0x3041 && u < 0x3100) t = (u16)((u == 0x30FC || u == 0x3099 || u == 0x309A || u == 0x309B || u == 0x309C) ? t | 0x32 : t | (u < 0x30A0 ? 0x20 : u == 0x30FB ? 0x18 : 0x90));
    else if (u >= 0xFF61 && u <= 0xFF9F) t |= u >= 0xFF66 ? 0x50 : 0x40;
    else if ((u >= 0xFF01 && u <= 0xFF5E) || u == 0x3000) t |= 0x80;
    if ((u >= 0x3400 && u < 0xA000) || (u >= 0xF900 && u < 0xFB00)) t |= 0x100;
    return t;
}
static void string_type(u32 kind, const u16 *s, size_t n, u16 *o) {
    for (size_t i = 0; i < n; i++) o[i] = kind == 1 ? ctype1(s[i]) : kind == 2 ? UNI_RUN(uni_bidi, s[i]) : ctype3(s[i]);
}
F(GetStringTypeW) { i32 n = I32(2); u32 k = U32(0); if ((k != 1 && k != 2 && k != 4) || !P(u16, 1) || !P(u16, 3) || !n) return fail(c, E_PARAM); string_type(k, P(u16, 1), n < 0 ? wlen(P(u16, 1)) + 1 : (size_t)n, P(u16, 3)); return 1; }
F(GetStringTypeExW) { i32 n = I32(3); u32 k = U32(1); if ((k != 1 && k != 2 && k != 4) || !P(u16, 2) || !P(u16, 4) || !n) return fail(c, E_PARAM); string_type(k, P(u16, 2), n < 0 ? wlen(P(u16, 2)) + 1 : (size_t)n, P(u16, 4)); return 1; }
static u64 string_type_a(Cpu *c, u32 kind, const char *s, i32 n, u16 *o) {
    size_t len = n < 0 ? strlen(s) + 1 : (size_t)n; if (!s || !o) return fail(c, E_PARAM);
    for (size_t i = 0; i < len; i++) { u16 u = (u8)s[i]; string_type(kind, &u, 1, o + i); if (u >= 0x80) o[i] = 0; } // từng byte của UTF-8, không phải ký tự
    return 1;
}
F(GetStringTypeA) { return string_type_a(c, U32(1), P(char, 2), I32(3), P(u16, 4)); }
F(GetStringTypeExA) { return string_type_a(c, U32(1), P(char, 2), I32(3), P(u16, 4)); }

#include "nt_core_nls.h"

// Ngôn ngữ: máy đặt en-US, các ngôn ngữ khác tra trong nt_nls_tab.c
enum { LCID_US = 0x409 };
static const struct { u32 id; const char *s; } loc[] = {
    { 0x1, "0409" }, { 0x2, "English (United States)" }, { 0x3, "ENU" }, { 0x4, "English" }, { 0x5, "1" }, { 0x6, "United States" }, { 0x7, "USA" }, { 0x8, "United States" }, { 0x9, "0409" }, { 0xA, "1" }, { 0xB, "65001" }, { 0xC, "," }, { 0xD, "1" },
    { 0xE, "." }, { 0xF, "," }, { 0x10, "3;0" }, { 0x11, "2" }, { 0x12, "1" }, { 0x13, "0123456789" }, { 0x14, "$" }, { 0x15, "USD" }, { 0x16, "." }, { 0x17, "," }, { 0x18, "3;0" }, { 0x19, "2" }, { 0x1A, "2" }, { 0x1B, "0" }, { 0x1C, "0" }, { 0x1D, "/" }, { 0x1E, ":" },
    { 0x1F, "M/d/yyyy" }, { 0x20, "dddd, MMMM d, yyyy" }, { 0x21, "0" }, { 0x22, "0" }, { 0x23, "0" }, { 0x24, "1" }, { 0x25, "0" }, { 0x26, "0" }, { 0x27, "0" }, { 0x28, "AM" }, { 0x29, "PM" }, { 0x50, "" }, { 0x51, "-" }, { 0x52, "3" }, { 0x53, "0" }, { 0x54, "1" }, { 0x55, "0" }, { 0x56, "1" }, { 0x57, "0" }, { 0x59, "en" }, { 0x5A, "US" }, { 0x5B, "244" }, { 0x5C, "en-US" },
    { 0x74, "1" }, { 0x75, "1" }, { 0x76, "%" }, { 0x77, "\u2030" }, { 0x78, "MMMM d" }, { 0x7D, "0" }, { 0x80, "0" }, { 0x666, "1252" }, { 0x999, "437" }, { 0x1012, "037" }, { 0x1014, "1" },
    { 0x67, "eng" }, { 0x68, "USA" }, { 0x69, "NaN" }, { 0x6A, "Infinity" }, { 0x6B, "-Infinity" }, { 0x72, "English (United States)" }, { 0x73, "English (United States)" }, { 0x79, "h:mm tt" }, { 0x1001, "English" }, { 0x1002, "United States" }, { 0x1003, "h:mm:ss tt" }, { 0x1004, "65001" }, { 0x1005, "0" }, { 0x1006, "MMMM yyyy" }, { 0x1007, "US Dollar" }, { 0x1008, "US Dollar" },
    { 0x1009, "1" }, { 0x100A, "1" }, { 0x100B, "1" }, { 0x100C, "6" }, { 0x100D, "0" }, { 0x1010, "1" }, { 0x1011, "65001" }, { 0x6D, "en-US" }, { 0x6E, "" }, { 0x70, "0" }, { 0x71, "2" },
};
static const NlsLoc *us_loc(void) { static const NlsLoc *l; return l ? l : (l = nls_name("en-US")); }
static const NlsLoc invariant_loc;
static bool name_shape(const char *s) { // tên BCP 47 đúng dạng: tiếng 2 tới 8 chữ cái, các phần sau 1 tới 8 chữ hoặc số
    for (int part = 0;; part++) {
        size_t n = 0; for (; isalnum((u8)s[n]); n++) if (!part && !isalpha((u8)s[n])) return false;
        if (n > 8 || n < (part ? 1 : 2) || (part == 1 && n > 4)) return false; // sau tên tiếng là chữ viết hoặc vùng, không thể là biến thể
        if (!s[n]) return true;
        if (s[n] != '-') return false;
        s += n + 1;
    }
}
static bool sort_id(u32 l) { // phần cao: cách xếp thứ tự khác, chỉ vài ngôn ngữ có
    static const u32 t[] = { 0x10407, 0x1040E, 0x10437, 0x20804, 0x21004, 0x21404, 0x30404, 0x50804, 0x40411, 0x40404, 0x40C04 };
    if (l < 0x10000) return true;
    for (size_t i = 0; i < sizeof t / sizeof *t; i++) if (t[i] == l) return true;
    return false;
}
static const NlsLoc *loc_of(Cpu *c, int i, bool named) { // tham số thứ i là tên hay số. NULL: không có ngôn ngữ đó
    if (!named) { u32 l = U32(i); return l == 0x7F ? &invariant_loc : !l || l == 0x400 || l == 0x800 || l == 0xC00 || l == 0x1000 ? us_loc() : sort_id(l) ? nls_lcid(l) : NULL; }
    char b[90]; const u16 *name = P(u16, i); if (!name) return us_loc();
    static __thread struct { u16 name[14]; const NlsLoc *l; } last; // CRT hỏi cùng một tên cho từng lần so, từng lần đổi hoa thường
    size_t k = 0; while (k < COUNT(last.name) && name[k] && name[k] == last.name[k]) k++;
    if (last.l && k < COUNT(last.name) && !name[k] && !last.name[k]) return last.l;
    if (w2a(P(u16, i), -1, b, sizeof b) >= sizeof b) return NULL;
    if (!*b) return &invariant_loc;
    if (!strcasecmp(b, "!x-sys-default-locale")) return us_loc();
    for (char *sep = b; *sep; ++sep) if (*sep == '_') *sep = '-';
    const NlsLoc *l = nls_name(b);
    for (k = 0; k < COUNT(last.name) && name[k]; k++) { }
    if (l && k < COUNT(last.name)) { memcpy(last.name, name, (k + 1) * 2); last.l = l; }
    return l ? l : name_shape(b) ? &invariant_loc : NULL;        // tên lạ mà đúng dạng: Windows vẫn nhận, số liệu bất biến
}
// The generated LOCALE_ILANGUAGE of a neutral language is its specific LCID.
// The table omits en-US defaults so English has no explicit entry for this key.
static u32 specific_lcid(const NlsLoc *l) {
    if (!l->neutral) return l->lcid;
    char hex[12];
    return nls_text(l, 1, hex, sizeof hex) ? (u32)strtoul(hex, NULL, 16) : LCID_US;
}
static const NlsLoc *specific_locale(const NlsLoc *l) {
    return l && l->neutral ? nls_lcid(specific_lcid(l)) : l;
}
// GetLocaleInfoA rejects these fields even on size queries. The W and Ex
// entry points accept both the decimal string and LOCALE_RETURN_NUMBER.
static bool locale_wide_numeric(u32 id) {
    return id == 0x74 || id == 0x75 || id == 0x7d || id == 0x80 || id == 0x666 || id == 0x999;
}
static bool locale_numeric(u32 id) {
    // Windows accepts LOCALE_RETURN_NUMBER for these numeric table fields only.
    return id == 1 || id == 5 || (id >= 9 && id <= 0xb) || id == 0xd ||
           id == 0x11 || id == 0x12 || (id >= 0x19 && id <= 0x1c) ||
           (id >= 0x21 && id <= 0x27) || (id >= 0x52 && id <= 0x57) ||
           id == 0x5b || id == 0x70 || id == 0x71 || locale_wide_numeric(id) ||
           id == 0x1012 || id == 0x1014 || id == 0x1004 ||
           id == 0x1005 || (id >= 0x1009 && id <= 0x100d) || id == 0x1010 || id == 0x1011;
}
// Ngôn ngữ bất biến (tên rỗng, 007f): tên tiếng Anh, ngày kiểu ISO, không thuộc nước nào.
static const NlsLoc invariant_loc = { 0x7F, false, "", "1=007f\0012=Invariant Language (Invariant Country)\0013=IVL\0014=Invariant Language\0016=Invariant Country\0017=IVC\0018=Invariant Country\0019=007f\001b=437\00114=\302\244\00115=XDR\0011f=MM/dd/yyyy\00120=dddd, dd MMMM yyyy\00121=1\001"
    "23=1\00124=1\00125=1\00126=1\00127=1\00159=iv\0015a=IV\0015c=\0016d=\00167=ivl\00168=IVC\00172=Invariant Language (Invariant Country)\00173=Invariant Language (Invariant Country)\00174=0\00175=0\00178=MMMM dd\00179=HH:mm\0011001=Invariant Language\0011002=Invariant Country\0011003=HH:mm:ss\0011004=1252\0011006=yyyy MMMM\0011007=International Monetary Fund\0011008=International Monetary Fund\001100a=9\001d=0\001" };
static const char *loc_value(const NlsLoc *l, u32 id, char *b, size_t cap) { // luôn khác NULL với các mục mà ngày giờ và số cần
    if (id == 0x5c) return l->name;
    if (id == 0x71) return l->neutral ? "1" : "0";
    if (id == 0x6d && l->lcid == LCID_US) return "en";
    if (id == 0x6d && l->lcid == 9) return "";
    if (l->lcid == 9 && (id == 2 || id == 0x72 || id == 0x73)) return "English";
    // Windows 11: đồng Việt Nam không còn số lẻ.
    if (id == 0x19 && (l->lcid == 0x42a || l->lcid == 0x2a)) return "0";
    // Bảng mã đời cũ của ngôn ngữ này, không phải bảng mã đang dùng (GetACP): Java 8 hỏi chỗ này và không hiểu 65001.
    if ((l == us_loc() || l->lcid == 9) && (id == 0xB || id == 0x1004)) return id == 0xB ? "437" : "1252";
    if (nls_text(l, id, b, cap)) return b;
    if (id >= 0x2A && id <= 0x30) return day_name[(id - 0x2A + 1) % 7];
    if (id >= 0x31 && id <= 0x37) { snprintf(b, cap, "%.3s", day_name[(id - 0x31 + 1) % 7]); return b; }
    if (id >= 0x60 && id <= 0x66) { // tên ngày ngắn nhất: tiếng Anh hai chữ, tiếng khác dùng tên tắt
        if (nls_text(l, id - 0x60 + 0x31, b, cap)) return b;
        snprintf(b, cap, "%.2s", day_name[(id - 0x60 + 1) % 7]); return b;
    }
    if (id >= 0x38 && id <= 0x43) return month_name[id - 0x38];
    if (id >= 0x44 && id <= 0x4F) { snprintf(b, cap, "%.3s", month_name[id - 0x44]); return b; }
    if (id == 0x100E || id == 0x100F) return "";
    for (size_t i = 0; i < sizeof loc / sizeof *loc; i++) if (loc[i].id == id) return loc[i].s;
    return NULL;
}
static u64 locale_info(Cpu *c, const NlsLoc *l, u32 t, void *o, i32 cap, bool w) {
    u32 id = t & 0xffff;
    if (!l || cap < 0 || (cap && !o)) return fail(c, E_PARAM);
    if (!w && locale_wide_numeric(id)) return fail(c, E_BADFLAGS);
    if ((t & 0x20000000) && !locale_numeric(id)) return fail(c, E_BADFLAGS);
    if (id == 0x58) { // LOCALESIGNATURE is binary, even on the ANSI API.
        i32 need = w ? 16 : 32;
        if (!cap) return (u64)need;
        if (cap < need) return fail(c, E_SMALLBUF);
        memcpy(o, nls_font[(l == &invariant_loc ? us_loc() : l) - nls_locs], 32);
        return (u64)need;
    }
    char own[400]; const char *s = loc_value(l, id, own, sizeof own), *g;
    if (s && (t & 0x10000000) && id >= 0x38 && id <= 0x43 && (g = genitive(l, (int)id - 0x38))) s = g; // LOCALE_RETURN_GENITIVE_NAMES
    if (!s) { history_graphics("nls_unsupported", t); return fail(c, E_BADFLAGS); }
    if (t & 0x20000000) { // LOCALE_RETURN_NUMBER
        u32 v = (u32)strtoul(s, NULL, id == 1 || id == 9 ? 16 : 10); i32 need = w ? 2 : 4;
        if (!cap) return (u64)need;
        if (cap < need) return fail(c, E_SMALLBUF);
        memcpy(o, &v, 4); return (u64)need;
    }
    return nls_out(c, o, cap, s, w);
}
AW(GetLocaleInfo) {
    // LCID APIs resolve neutral names. The Ex variant preserves them.
    return locale_info(c, specific_locale(loc_of(c, 0, false)), U32(1), P(void, 2), I32(3), w);
}
F(GetLocaleInfoEx) {
    const NlsLoc *l = loc_of(c, 0, true);
    if (l == &invariant_loc && *P(u16, 0) && (U32(1) & 0xffff) == 0x5c) { char b[90]; w2a(P(u16, 0), -1, b, sizeof b); return nls_out(c, P(void, 2), I32(3), b, true); } // tên lạ nhưng đúng dạng
    return locale_info(c, l, U32(1), P(void, 2), I32(3), true);
}
AW(SetLocaleInfo) { return 1; }
F(GetUserDefaultLCID) { return LCID_US; }
F(GetUserDefaultLocaleName) { return nls_out(c, P(void, 0), I32(1), "en-US", true); }
F(LCIDToLocaleName) {
    if (U32(0) == 0x7F) return nls_out(c, P(void, 1), I32(2), "", true);
    const NlsLoc *l = loc_of(c, 0, false);
    if (!(U32(3) & 0x08000000)) l = specific_locale(l);
    return l ? nls_out(c, P(void, 1), I32(2), l->name, true) : fail(c, E_PARAM);
}
F(LocaleNameToLCID) {
    if (P(u16, 0) && !*P(u16, 0)) return 0x7F;
    const NlsLoc *l = loc_of(c, 0, true);
    if (!l) return fail(c, E_PARAM);
    if (l == &invariant_loc) return 0x1000;                      // LOCALE_CUSTOM_UNSPECIFIED
    return U32(1) & 0x08000000 ? l->lcid : specific_lcid(l);
}
F(ResolveLocaleName) {
    const u16 *name = P(u16, 0);
    const NlsLoc *l = !name || *name ? loc_of(c, 0, true) : NULL;
    if (l == &invariant_loc) l = NULL;
    if (!l && name && *name) {
        char tag[85];
        if (w2a(name, -1, tag, sizeof tag) >= sizeof tag) return fail(c, E_PARAM);
        char *cut = NULL;
        for (char *s = tag; *s; ++s) {
            if (*s == '-' || *s == '_') { *s = '-'; cut = s; }
            else if (!isalnum((unsigned char)*s)) return fail(c, E_PARAM);
        }
        while (!l && cut) {
            *cut = 0;
            l = nls_name(tag);
            cut = strrchr(tag, '-');
        }
    }
    l = specific_locale(l);
    return nls_out(c, P(void, 1), I32(2), l ? l->name : "", true);
}
F(IsValidLocale) { const NlsLoc *l = loc_of(c, 0, false); return l && !l->neutral; }
F(IsValidLocaleName) { return P(u16, 0) && *P(u16, 0) != '!' && loc_of(c, 0, true); }
F(ConvertDefaultLocale) {
    u32 id = U32(0);
    if (!id || id == 0x400 || id == 0x800 || id == 0xc00 || id == 0x1000 || id == 0x2000) return LCID_US;
    const NlsLoc *l = nls_lcid(id);
    if (!l || !l->neutral) return id;
    u32 specific = specific_lcid(l);
    return specific == 0x1000 ? 0xc00 : specific;
}
F(SetThreadLocale) { return 1; }
F(SetThreadUILanguage) { return LCID_US; }
F(GetUserGeoID) { return 244; }
static u64 call_string(Cpu *c, u64 fn, const char *s, bool w, int n, u64 a1, u64 a2) { u16 t[200]; char b[400]; a2w(s, -1, t, 200); snprintf(b, sizeof b, "%s", s); u64 v[3] = { w ? (u64)t : (u64)b, a1, a2 }; return guest_call(c, fn, n, v); }
AW(EnumSystemLocales) { char b[12]; for (int i = 0; i < nls_nlocs; i++) if (!nls_locs[i].neutral) { snprintf(b, sizeof b, "%08X", nls_locs[i].lcid); if (!(u32)call_string(c, arg(c, 0), b, w, 1, 0, 0)) break; } return 1; }
F(EnumSystemLocalesEx) { // LOCALE_ALL 0, LOCALE_WINDOWS 1, LOCALE_NEUTRALDATA 0x10, LOCALE_SPECIFICDATA 0x20
    u32 f = U32(1); u64 fn = arg(c, 0), lp = arg(c, 2);
    for (int i = 0; i < nls_nlocs; i++) { const NlsLoc *l = &nls_locs[i]; u32 k = l->neutral ? 0x11 : 0x21; if ((!f || f & k) && !(u32)call_string(c, fn, l->name, true, 3, k, lp)) break; }
    return 1;
}
AW(EnumSystemCodePages) { static const char *const p[] = { "20127", "28591", "65000", "65001" }; char b[12];
    for (int i = 0; i < 4; i++) if (!(u32)call_string(c, arg(c, 0), p[i], w, 1, 0, 0)) return 1;
    for (int i = 0; i < nls_nsb + nls_ndb; i++) { snprintf(b, sizeof b, "%u", i < nls_nsb ? nls_sb[i].cp : nls_db[i - nls_nsb].cp); if (!(u32)call_string(c, arg(c, 0), b, w, 1, 0, 0)) break; }
    return 1; }
static u64 ui_langs(Cpu *c, int i) { // cờ, số ngôn ngữ, vùng ra, cỡ
    static const char id[] = "0409\0", name[] = "en-US\0"; bool by_id = U32(i) & 4; const char *s = by_id ? id : name; u32 n = by_id ? sizeof id : sizeof name, *cb = P(u32, i + 3);
    *P(u32, i + 1) = 1;
    if (P(u16, i + 2) && *cb < n) { *cb = n; return fail(c, E_SMALLBUF); }
    if (P(u16, i + 2)) for (u32 k = 0; k < n; k++) P(u16, i + 2)[k] = (u8)s[k];
    *cb = n; return 1;
}
F(GetUserPreferredUILanguages) { return ui_langs(c, 0); }
F(SetThreadPreferredUILanguages) { if (P(u32, 2)) *P(u32, 2) = 1; return 1; }
// lstr*
F(lstrlenA) { return P(char, 0) ? strlen(P(char, 0)) : 0; }
F(lstrlenW) { return wlen(P(u16, 0)); }
F(lstrcpyA) { if (!arg(c, 0) || !arg(c, 1)) return 0; strcpy(P(char, 0), P(char, 1)); return arg(c, 0); }
F(lstrcpyW) { if (!arg(c, 0) || !arg(c, 1)) return 0; memmove(P(u16, 0), P(u16, 1), (wlen(P(u16, 1)) + 1) * 2); return arg(c, 0); }
F(lstrcatA) { if (!arg(c, 0) || !arg(c, 1)) return 0; strcat(P(char, 0), P(char, 1)); return arg(c, 0); }
F(lstrcatW) { if (!arg(c, 0) || !arg(c, 1)) return 0; memmove(P(u16, 0) + wlen(P(u16, 0)), P(u16, 1), (wlen(P(u16, 1)) + 1) * 2); return arg(c, 0); }
F(lstrcpynA) { i32 n = I32(2); if (!arg(c, 0) || !arg(c, 1) || n <= 0) return 0; size_t k = strnlen(P(char, 1), (size_t)n - 1); memmove(P(char, 0), P(char, 1), k); P(char, 0)[k] = 0; return arg(c, 0); }
F(lstrcpynW) { i32 n = I32(2); if (!arg(c, 0) || !arg(c, 1) || n <= 0) return 0; size_t k = wnlen(P(u16, 1), (size_t)n - 1); memmove(P(u16, 0), P(u16, 1), k * 2); P(u16, 0)[k] = 0; return arg(c, 0); }
static u64 lstr_cmp(Cpu *c, bool w, u32 fl) {
    if (!arg(c, 0) || !arg(c, 1)) return arg(c, 0) ? 1 : arg(c, 1) ? BAD32 : 0;
    i64 r = (i64)(w ? compare_w(c, NULL, fl, P(u16, 0), -1, P(u16, 1), -1) : compare_a(c, NULL, fl, P(char, 0), -1, P(char, 1), -1)) - 2; return (u32)r;
}
AW(lstrcmp) { return lstr_cmp(c, w, 0); }
AW(lstrcmpi) { return lstr_cmp(c, w, 1); }

// ======== tệp INI ========

static char *file_text(const char *host) { // đọc cả tệp, đổi UTF-16 có BOM sang UTF-8. NULL nếu không có
    FILE *f = fopen(host, "rb"); if (!f) return NULL;
    size_t n = 0, cap = 4096, k; char *b = malloc(cap + 2);
    while ((k = fread(b + n, 1, cap - n, f)) > 0) { n += k; if (n == cap) b = realloc(b, (cap *= 2) + 2); }
    fclose(f); b[n] = b[n + 1] = 0;
    if (n >= 2 && (u8)b[0] == 0xFF && (u8)b[1] == 0xFE) { char *t = w2a_dup((u16 *)b + 1, (i64)(n / 2 - 1)); free(b); return t; }
    if (n >= 3 && !memcmp(b, "\xEF\xBB\xBF", 3)) memmove(b, b + 3, n - 2);
    return b;
}
static char *trim(char *s) { while (*s == ' ' || *s == '\t') s++; size_t n = strlen(s); while (n && strchr(" \t\r\n", s[n - 1])) s[--n] = 0; return s; }
static bool ini_host(const char *p, char *h) { char t[PMAX]; if (p && !strpbrk(p, "\\/:")) { snprintf(t, sizeof t, "C:\\Windows\\%s", p); p = t; } return path_host(p && *p ? p : "C:\\Windows\\win.ini", h, PMAX); }
// key NULL: tên các khóa trong mục; section NULL: tên các mục. Danh sách nối bằng số 0
static char *ini_get(const char *path, const char *section, const char *key, bool pairs, size_t *len) {
    char h[PMAX], *b = ini_host(path, h) ? file_text(h) : NULL; Text t = { 0 }; bool in = false, hit = false;
    char want[2][1024]; if (section) { snprintf(want[0], 1024, "%s", section); section = trim(want[0]); } if (key) { snprintf(want[1], 1024, "%s", key); key = trim(want[1]); }
    text_add(&t, "", 0);
    for (char *p = b, *e; p && *p && !hit; p = e) {
        e = p + strcspn(p, "\n"); if (*e) *e++ = 0;
        p = trim(p);
        if (*p == '[') { char *q = strchr(p, ']'); if (q) *q = 0; p = trim(p + 1); if (!section) text_add(&t, p, strlen(p) + 1); else if (in) break; else in = !cmpi(p, section); continue; } // trùng tên mục: chỉ mục đầu có hiệu lực
        if (!in || !*p || *p == ';') continue;
        if (pairs) { text_add(&t, p, strlen(p) + 1); continue; }
        char *q = strchr(p, '='); if (q) *q = 0;
        char *name = trim(p);
        if (!key) { if (q) text_add(&t, name, strlen(name) + 1); }
        else if (q && !cmpi(name, key)) {
            char *v = trim(q + 1); size_t n = strlen(v);
            if (n >= 2 && (*v == '"' || *v == '\'') && v[n - 1] == *v) { v[n - 1] = 0; v++; n -= 2; }
            text_add(&t, v, n); hit = true;
        }
    }
    free(b); *len = t.n;
    if (key && !hit) { free(t.s); return NULL; }
    return t.s;
}
static u64 ini_out(void *o, u32 cap, const char *s, size_t n, bool list, bool w) { // cắt cho vừa; danh sách kết thúc bằng hai số 0
    u32 room = cap ? cap - (list ? 2 : 1) : 0; size_t put;
    if (!cap || !o || (list && cap < 2)) return 0;
    if (w) { dec8(s, n, o, room, &put, NULL); ((u16 *)o)[put] = 0; if (list) ((u16 *)o)[put + 1] = 0; }
    else { put = n < room ? n : room; memcpy(o, s, put); ((char *)o)[put] = 0; if (list) ((char *)o)[put + 1] = 0; }
    return put;
}
AW(GetPrivateProfileString) {
    STR(sec, 0); STR(key, 1); STR(def, 2); STR(path, 5); size_t n; char *v = ini_get(path, sec, sec ? key : NULL, false, &n); bool list = !sec || !key;
    if (!v) { char d[PMAX]; snprintf(d, sizeof d, "%s", def ? def : ""); size_t k = strlen(d); while (k && d[k - 1] == ' ') d[--k] = 0; set_err(c, E_NOFILE); return ini_out(P(void, 3), U32(4), d, k, false, w); }
    u64 r = ini_out(P(void, 3), U32(4), v, n, list, w); free(v); return r;
}
AW(GetPrivateProfileInt) { STR(sec, 0); STR(key, 1); STR(path, 3); size_t n; char *v = sec && key ? ini_get(path, sec, key, false, &n) : NULL; if (!v || !*v) { free(v); return U32(2); } u32 r = (u32)strtol(v, NULL, v[0] == '0' && (v[1] | 32) == 'x' ? 16 : 10); free(v); return r; }
AW(GetPrivateProfileSection) { STR(sec, 0); STR(path, 3); size_t n; char *v = ini_get(path, sec ? sec : "", NULL, true, &n); u64 r = ini_out(P(void, 1), U32(2), v, n, true, w); free(v); return r; }
AW(GetPrivateProfileSectionNames) { STR(path, 2); size_t n; char *v = ini_get(path, NULL, NULL, false, &n); u64 r = ini_out(P(void, 0), U32(1), v, n, true, w); free(v); return r; }
static u64 ini_set(Cpu *c, const char *path, const char *sec, const char *key, const char *val) {
    char h[PMAX], want[2][1024]; struct stat st; if (!sec) return 1;
    if (!ini_host(path, h)) return fail(c, E_NOPATH);
    if (!stat(h, &st) && !(st.st_mode & 0222)) return fail(c, E_ACCESS);
    snprintf(want[0], 1024, "%s", sec); sec = trim(want[0]); if (key) { snprintf(want[1], 1024, "%s", key); key = trim(want[1]); }
    u8 mark[3] = { 0 }; int fd = open(h, O_RDONLY | O_CLOEXEC); if (fd >= 0) { if (read(fd, mark, 3) < 0) mark[0] = 0; close(fd); }
    const bool wide = mark[0] == 0xFF && mark[1] == 0xFE, bom = mark[0] == 0xEF && mark[1] == 0xBB && mark[2] == 0xBF; // giữ kiểu chữ của tệp cũ
    char *b = file_text(h), *was = b ? strdup(b) : NULL; Text t = { 0 }; bool in = false, seen = false, done = false; size_t tail = 0; text_add(&t, "", 0); // tail: sau dòng có chữ cuối cùng của mục
    #define LINE(name, n) do { text_add(&t, name, n); text_add(&t, "=", 1); text_add(&t, val, strlen(val)); text_add(&t, "\r\n", 2); done = true; } while (0)
    #define INSERT() do { size_t n = t.n - tail; char *rest = malloc(n + 1); memcpy(rest, t.s + tail, n); t.n = tail; LINE(key, strlen(key)); text_add(&t, rest, n); free(rest); } while (0)
    for (char *p = b, *e; p && *p; p = e) {
        e = p + strcspn(p, "\n"); if (*e) *e++ = 0;
        size_t n = strlen(p); while (n && p[n - 1] == '\r') p[--n] = 0;
        char *line = strdup(p), *q = trim(line); bool drop = false, text = *q != 0;
        if (*q == '[') {
            if (in && !done && key && val) INSERT();
            char *z = strchr(q, ']'); if (z) *z = 0;
            in = !seen && !cmpi(trim(q + 1), sec); seen |= in; drop = in && !key;
        } else if (in) {
            char *z = strchr(q, '='); if (z) *z = 0;
            if (!key) drop = true;
            else if (z && *q != ';' && !cmpi(trim(q), key) && !done) { drop = true; if (val) { LINE(p, strcspn(p, "=")); tail = t.n; } else done = true; } // giữ nguyên cách viết tên khóa
        }
        if (!drop) { text_add(&t, p, n); text_add(&t, "\r\n", 2); if (in && text) tail = t.n; }
        free(line);
    }
    if (key && val && !done) { if (in) INSERT(); else { text_add(&t, "[", 1); text_add(&t, sec, strlen(sec)); text_add(&t, "]\r\n", 3); LINE(key, strlen(key)); } }
    #undef LINE
    #undef INSERT
    free(b);
    const bool same = was && strlen(was) == t.n && !memcmp(was, t.s, t.n); free(was);
    if (same || (!seen && !val && fd >= 0)) { free(t.s); return 1; } // không có gì đổi thì không đụng tới đĩa
    FILE *f = fopen(h, "wb"); if (!f) { u32 e = path_err(h); free(t.s); return fail(c, e); }
    bool ok = true;
    if (wide) { size_t n = a2w(t.s, (i64)t.n, NULL, 0); u16 *u = malloc(2 * n + 2); a2w(t.s, (i64)t.n, u, n + 1); ok = fwrite("\xFF\xFE", 1, 2, f) == 2 && fwrite(u, 2, n, f) == n; free(u); }
    else ok = (!bom || fwrite(mark, 1, 3, f) == 3) && fwrite(t.s, 1, t.n, f) == t.n;
    ok &= !fclose(f); free(t.s);
    return ok ? 1 : fail(c, E_DISKFULL);
}
AW(WritePrivateProfileString) { STR(sec, 0); STR(key, 1); STR(val, 2); STR(path, 3); return ini_set(c, path, sec, key, val); }
AW(GetProfileString) { STR(sec, 0); STR(key, 1); STR(def, 2); size_t n; char *v = sec && key ? ini_get(NULL, sec, key, false, &n) : NULL; u64 r = v ? ini_out(P(void, 3), U32(4), v, n, false, w) : ini_out(P(void, 3), U32(4), def ? def : "", def ? strlen(def) : 0, false, w); free(v); return r; }
AW(GetProfileInt) { return U32(2); }

// ======== registry ========

static void random_fill(void *p, size_t n);
static void guid_text(const u8 *g, char *o) { sprintf(o, "{%08X-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X}", *(const u32 *)g, *(const u16 *)(g + 4), *(const u16 *)(g + 6), g[8], g[9], g[10], g[11], g[12], g[13], g[14], g[15]); }
#include "nt_core_reg.h"

// Quyền gắn với đối tượng của lần mở, không gắn với nút Key dùng chung.
typedef struct { KeyObj key; u32 access; } KeyAccess;
// Giữ hàm riêng để key_call_checked nhận ra handle giới hạn quyền.
static void key_access_free(Obj *o) { keyobj_free(o); }
enum { KEY_QUERY = 1, KEY_SET = 2, KEY_ENUM = 8, KEY_WATCH = 0x10 };
typedef u64 (*RegCall)(Cpu *);
static u64 key_open_checked(Cpu *c, RegCall call, int sam, int output, int unit) {
    if (unit && arg(c, 1) && (unit == 2 ? *P(u16, 1) : *P(u8, 1)) == '\\') {
        if (P(u64, output)) *P(u64, output) = 0;
        return 161;
    }
    u32 old = get_err(c);
    u64 status = call(c);
    if (status == E_HANDLE) set_err(c, old);
    if (status || sam < 0) return status;
    u32 access = U32(sam);
    if (access & 0x12000000u) return 0; // GENERIC_ALL, MAXIMUM_ALLOWED
    if (access & 0xa0000000u) access |= KEY_QUERY | KEY_ENUM | KEY_WATCH;
    if (access & 0x40000000u) access |= KEY_SET;
    if (output == 4 && sam == 3 && !(access & ~0x300u)) { // mở mà không xin quyền nào. Khóa gốc trả về nguyên thì thôi
        u64 *out = P(u64, output); if ((u32)*out - 0x80000000u < 8) return 0;
        handle_close(*out); *out = 0; return E_ACCESS;
    }
    const u32 all = KEY_QUERY | KEY_SET | KEY_ENUM | KEY_WATCH;
    if ((access & all) == all) return 0;
    u64 *out = P(u64, output);
    KeyAccess *view = calloc(1, sizeof *view);
    if (!view) { handle_close(*out); *out = 0; return E_MEMORY; }
    obj_init(&view->key.o, OBJ_KEY, key_access_free);
    view->access = access;
    LOCK(slot_mu);
    Slot *s = slot_at(*out);
    KeyObj *base = s && s->o->destroy == keyobj_free ? (KeyObj *)s->o : NULL;
    if (base) {
        view->key.k = base->k;
        view->key.alt = base->alt;
        s->o = &view->key.o;
    }
    UNLOCK(slot_mu);
    if (base) obj_put(&base->o); else free(view);
    return status;
}
static u64 key_call_checked(Cpu *c, RegCall call, u32 right) {
    LOCK(slot_mu);
    Slot *s = slot_at(arg(c, 0));
    bool denied = s && s->o->destroy == key_access_free && !(((KeyAccess *)s->o)->access & right);
    UNLOCK(slot_mu);
    return denied ? E_ACCESS : call(c);
}
#define KEY_OPEN(n, sam, out, unit) F(checked_##n) { return key_open_checked(c, f_##n, sam, out, unit); }
#define KEY_OPEN2(n, sam, out) KEY_OPEN(n##A, sam, out, 1) KEY_OPEN(n##W, sam, out, 2)
KEY_OPEN2(RegOpenKeyEx, 3, 4)
KEY_OPEN2(RegCreateKeyEx, 5, 7)
KEY_OPEN2(RegOpenKeyTransacted, 3, 4)
KEY_OPEN2(RegCreateKeyTransacted, 5, 7)
KEY_OPEN2(RegOpenKey, -1, 2)
KEY_OPEN2(RegCreateKey, -1, 2)
KEY_OPEN(RegOpenCurrentUser, 0, 1, 0)
KEY_OPEN(RegOpenUserClassesRoot, 2, 3, 0)
F(checked_RegCloseKey) {
    u32 old = get_err(c);
    u64 status = f_RegCloseKey(c);
    if (status == E_HANDLE) set_err(c, old);
    return status;
}
#define KEY_CALL(n, right) F(checked_##n) { return key_call_checked(c, f_##n, right); }
#define KEY_CALL2(n, right) KEY_CALL(n##A, right) KEY_CALL(n##W, right)
KEY_CALL2(RegSetKeyValue, KEY_SET)
KEY_CALL2(RegDeleteKeyValue, KEY_SET)
KEY_CALL2(RegQueryMultipleValues, KEY_QUERY)
KEY_CALL2(RegSetValueEx, KEY_SET)
KEY_CALL2(RegDeleteValue, KEY_SET)
KEY_CALL2(RegQueryValueEx, KEY_QUERY)
KEY_CALL2(RegEnumValue, KEY_QUERY)
KEY_CALL2(RegEnumKey, KEY_ENUM)
KEY_CALL2(RegEnumKeyEx, KEY_ENUM)
KEY_CALL2(RegQueryInfoKey, KEY_QUERY)
KEY_CALL(RegNotifyChangeKeyValue, KEY_WATCH)

// ======== advapi32: ngẫu nhiên, quyền, dịch vụ, ghi vết ========

static void random_fill(void *p, size_t n) {
    static int fd = -1; if (fd < 0) fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
    for (u8 *b = p; n;) { ssize_t r = read(fd, b, n); if (r > 0) { b += r; n -= (size_t)r; } else if (r < 0 && errno != EINTR) die("không đọc được /dev/urandom"); }
}
F(SystemFunction036) { random_fill(P(void, 0), U32(1)); return 1; }
F(ProcessPrng) { random_fill(P(void, 0), arg(c, 1)); return 1; }

#include "nt_core_crypt.h"
#include "nt_core_sec.h"
#include "nt_core_authz.h"
// Handle tăng dần để không dùng lại đăng ký vừa đóng.
typedef struct EventReg {
    struct EventReg *next;
    u64 id;
    char *source;
    u8 guid[16];
    u8 *traits;
} EventReg;
MUTEX(event_mu);
static EventReg *event_regs;
static u64 next_event_reg = 0x10000;
static EventReg *event_find(u64 id, bool source) {
    for (EventReg *p = event_regs; p; p = p->next)
        if (p->id == id && !!p->source == source) return p;
    return NULL;
}
static u64 event_register(const char *name, const void *guid) {
    EventReg *p = calloc(1, sizeof *p);
    if (!p) return 0;
    if (name && !(p->source = strdup(name))) { free(p); return 0; }
    if (guid) memcpy(p->guid, guid, 16);
    LOCK(event_mu);
    u64 id = p->id = ++next_event_reg;
    p->next = event_regs; event_regs = p;
    UNLOCK(event_mu);
    return id;
}
static bool event_remove(u64 id, bool source) {
    LOCK(event_mu);
    EventReg **q = &event_regs;
    while (*q && ((*q)->id != id || !!(*q)->source != source)) q = &(*q)->next;
    EventReg *p = *q;
    bool found = p != NULL;
    if (p) { *q = p->next; free(p->traits); free(p->source); free(p); }
    UNLOCK(event_mu);
    return found;
}
AW(RegisterEventSource) {
    STR(server, 0); STR(name, 1);
    if (!name || !*name) return fail(c, E_PARAM);
    if (server && *server && strcmp(server, ".")) return fail(c, 1722);
    u64 id = event_register(name, NULL);
    return id ? id : fail(c, E_MEMORY);
}
F(DeregisterEventSource) { return event_remove(arg(c, 0), true) ? 1 : fail(c, E_HANDLE); }
AW(ReportEvent) {
    u16 count = (u16)U32(5); u32 bytes = U32(6);
    u64 *strings = P(u64, 7); u8 *data = P(u8, 8);
    if ((count && !strings) || (bytes && !data) || bytes > 61440) return fail(c, E_PARAM);
    LOCK(event_mu);
    EventReg *p = event_find(arg(c, 0), true);
    if (!p) { UNLOCK(event_mu); return fail(c, E_HANDLE); }
    // Nhật ký cục bộ của engine.
    flockfile(stderr);
    int ok = fprintf(stderr, "[event %s %u/%u/%u]", p->source, U32(1), U32(2), U32(3)) >= 0;
    for (u32 i = 0; i < count && ok; i++) {
        char *a = w && strings[i] ? w2a_dup((u16 *)strings[i], -1) : NULL;
        ok = fprintf(stderr, " %s", w ? (a ? a : "") : strings[i] ? (char *)strings[i] : "") >= 0;
        free(a);
    }
    for (u32 i = 0; i < bytes && ok; i++) ok = fprintf(stderr, "%02x", data[i]) >= 0;
    ok &= fputc('\n', stderr) != EOF;
    funlockfile(stderr);
    UNLOCK(event_mu);
    return ok ? 1 : fail(c, 29);
}
F(EventRegister) {
    if (!arg(c, 0) || !arg(c, 3)) return E_PARAM;
    *P(u64, 3) = event_register(NULL, P(void, 0));
    return *P(u64, 3) ? 0 : E_MEMORY;
}
F(EventUnregister) { return !arg(c, 0) || event_remove(arg(c, 0), false) ? 0 : E_HANDLE; }
static u64 event_write(Cpu *c, int index) {
    LOCK(event_mu);
    extern _Atomic bool svc_has_triggers;
    extern void svc_provider_event(Cpu *,const u8 [16]);
    EventReg *provider = event_find(arg(c, 0), false);
    bool found = provider != NULL;
    bool notify = found && atomic_load_explicit(&svc_has_triggers, memory_order_relaxed);
    u8 guid[16];
    if (notify) memcpy(guid, provider->guid, sizeof guid);
    UNLOCK(event_mu);
    if (!found) return E_HANDLE;
    if (!arg(c, 1) || U32(index) > 128 || (U32(index) && !arg(c, index+1))) return E_PARAM;
    if (notify) svc_provider_event(c, guid);
    return 0; // Không có phiên ETW nào bật nhà cung cấp này.
}
F(EventWrite) { return event_write(c, 2); }
F(EventWriteTransfer) { return event_write(c, 4); }
F(EventSetInformation) {
    u32 kind = U32(1), n = U32(3), e = 0;
    LOCK(event_mu);
    EventReg *p = event_find(arg(c, 0), false);
    if (!p) e = E_HANDLE;
    else if (kind != 2) e = kind > 4 ? E_PARAM : E_NOTSUPPORTED;
    else if (n < 3 || n > 65535 || !arg(c, 2) || *P(u16, 2) != n || !memchr(P(u8, 2)+2, 0, n-2)) e = E_PARAM;
    else {
        u8 *t = malloc(n);
        if (!t) e = E_MEMORY;
        else { memcpy(t, P(void, 2), n); free(p->traits); p->traits = t; }
    }
    UNLOCK(event_mu);
    return e;
}
F(EventEnabled) { return 0; }
F(EventProviderEnabled) { return 0; }
F(EventActivityIdControl) { return 0; }

// ======== shlwapi ========

static size_t name_at(const char *p) { size_t r = 0; for (size_t i = 0; p[i]; i++) if ((is_sep(p[i]) || p[i] == ':') && p[i + 1] && !is_sep(p[i + 1])) r = i + 1; return r; }
static size_t ext_at(const char *p) { size_t n = strlen(p), r = n; for (size_t i = n; i--;) { if (p[i] == '.') { r = i; break; } if (is_sep(p[i]) || p[i] == ' ') break; } return r; }
static u64 str_at(Cpu *c, int i, size_t n, const char *p, bool w) { char *t = strndup(p, n); u64 r = arg(c, i) + (w ? a2w(t, -1, NULL, 0) * 2 : n); free(t); return r; } // vị trí byte n của UTF-8 trong chuỗi gốc
static void put_back(Cpu *c, int i, const char *s, bool w) { str_out(P(void, i), 260, s, w); }
static void path_join(char *o, size_t cap, const char *dir, const char *file) { // shlwapi chỉ coi \\ là dấu ngăn, / giữ nguyên
    char t[PMAX * 2]; bool abs = file && (file[0] == '\\' || (file[0] && file[1] == ':'));
    if (!file || !*file) snprintf(t, sizeof t, "%s", dir ? dir : ""); else if (!dir || !*dir || (abs && file[1] == ':') || (abs && file[1] == '\\')) snprintf(t, sizeof t, "%s", file);
    else if (abs) snprintf(t, sizeof t, "%.2s%s", dir[1] == ':' ? dir : "", file); else snprintf(t, sizeof t, "%s%s%s", dir, is_sep(dir[strlen(dir) - 1]) ? "" : "\\", file);
    // gộp . và ..
    size_t n = 0, base = t[0] && t[1] == ':' ? is_sep(t[2]) ? 3 : 2 : t[0] == '\\' ? t[1] == '\\' ? 2 : 1 : 0;
    const char *p = t + base; char r[PMAX * 2]; memcpy(r, t, base); n = base;
    while (*p) {
        size_t k = strcspn(p, "\\"); bool sep = p[k] != 0;
        if (k == 1 && *p == '.') {}
        else if (k == 2 && p[0] == '.' && p[1] == '.') { if (n > base) { n--; while (n > base && r[n - 1] != '\\') n--; } }
        else { memcpy(r + n, p, k); n += k; if (sep) r[n++] = '\\'; }
        p += k + sep;
    }
    r[n] = 0; if (n == 2 && r[1] == ':') strcpy(r + 2, "\\");
    snprintf(o, cap, "%s", r);
}
AW(PathFileExists) { STR(p, 0); char h[PMAX]; struct stat st; if (!p || !host_mode(c, p, h, true)) return 0; if (stat(h, &st)) return fail(c, path_err(h)); return 1; }
AW(PathIsDirectory) { STR(p, 0); char h[PMAX]; struct stat st; return p && *p && path_host(p, h, sizeof h) && !stat(h, &st) && S_ISDIR(st.st_mode) ? 0x10 : 0; }
AW(PathFindFileName) { STR(p, 0); return p ? str_at(c, 0, name_at(p), p, w) : 0; }
AW(PathFindExtension) { STR(p, 0); return p ? str_at(c, 0, ext_at(p), p, w) : 0; }
AW(PathCombine) { STR(d, 1); STR(f, 2); char o[PMAX]; if (!d && !f) return 0; path_join(o, sizeof o, d, f); put_back(c, 0, o, w); return arg(c, 0); }
AW(PathAppend) { STR(d, 0); STR(f, 1); char o[PMAX]; while (f && is_sep(*f) && !is_sep(f[1])) f++; path_join(o, sizeof o, d, f); put_back(c, 0, o, w); return 1; }
AW(PathCanonicalize) { STR(p, 1); char o[PMAX]; path_join(o, sizeof o, NULL, p);
    if (*p != '\\' && !(*p && p[1] == ':') && *o && *o != '\\') { // đường dẫn tương đối lùi về tới gốc: Windows để lại dấu \ ở đầu ("a\..\b" thành "\b")
        int depth = 0; bool top = false;
        for (const char *s = p; *s;) { size_t k = strcspn(s, "\\"); if (k == 2 && s[0] == '.' && s[1] == '.') { if (depth && !--depth) top = true; } else if (!(k == 1 && *s == '.')) depth++; s += k + (s[k] != 0); }
        if (top && strlen(o) < sizeof o - 1) { memmove(o + 1, o, strlen(o) + 1); *o = '\\'; }
    }
    if (!*o) strcpy(o, "\\");
    put_back(c, 0, o, w); return 1; }
AW(PathRemoveFileSpec) {
    STR(p, 0); char t[PMAX]; if (!p) return 0; snprintf(t, sizeof t, "%s", p);
    char *s = strrchr(t, '\\');
    if (!s) { if (!*t) return 0; s = t[1] == ':' ? t + 2 : t; if (!*s) return 0; *s = 0; }
    else if (!s[1] && (s == t || (s == t + 2 && t[1] == ':'))) return 0;
    else if (s == t || (s == t + 2 && t[1] == ':')) s[1] = 0; else *s = 0;
    put_back(c, 0, t, w); return 1;
}
AW(PathRemoveExtension) { STR(p, 0); char t[PMAX]; if (!p) return 0; snprintf(t, sizeof t, "%s", p); t[ext_at(t)] = 0; put_back(c, 0, t, w); return 0; }
AW(PathRenameExtension) { STR(p, 0); STR(e, 1); char t[PMAX * 2]; snprintf(t, sizeof t, "%.*s%s", (int)ext_at(p), p, e); if (strlen(t) >= 260) return 0; put_back(c, 0, t, w); return 1; }
AW(PathAddExtension) { STR(p, 0); STR(e, 1); char t[PMAX * 2]; if (p[ext_at(p)]) return 0; snprintf(t, sizeof t, "%s%s", p, e ? e : ".exe"); put_back(c, 0, t, w); return 1; }
AW(PathAddBackslash) { STR(p, 0); char t[PMAX + 2]; if (!p) return 0; size_t n = strlen(p); snprintf(t, sizeof t, "%s%s", p, n && !is_sep(p[n - 1]) ? "\\" : ""); put_back(c, 0, t, w); return str_at(c, 0, strlen(t), t, w); }
AW(PathRemoveBackslash) { STR(p, 0); char t[PMAX]; if (!p) return 0; snprintf(t, sizeof t, "%s", p); size_t n = strlen(t); if (n && is_sep(t[n - 1]) && !(n == 3 && t[1] == ':') && n > 1) t[n - 1] = 0; put_back(c, 0, t, w); return str_at(c, 0, strlen(t) ? strlen(t) - (n != strlen(t) ? 0 : 1) : 0, t, w); }
AW(PathStripPath) { STR(p, 0); char t[PMAX]; if (!p) return 0; snprintf(t, sizeof t, "%s", p + name_at(p)); put_back(c, 0, t, w); return 0; }
AW(PathIsRelative) { STR(p, 0); return !p || !*p || !(is_sep(p[0]) || p[1] == ':'); }
AW(PathIsRoot) { STR(p, 0); return p && ((p[0] && p[1] == ':' && is_sep(p[2]) && !p[3]) || (is_sep(p[0]) && !p[1])); }
AW(PathIsUNC) { STR(p, 0); return p && is_sep(p[0]) && is_sep(p[1]) && p[2] != '?'; }
AW(PathMatchSpec) { STR(p, 0); STR(s, 1); if (!p || !s) return 0; char t[PMAX]; snprintf(t, sizeof t, "%s", s); for (char *q, *sv = t; (q = strsep(&sv, ";"));) { while (*q == ' ') q++; if (wild_match(q, p)) return 1; } return 0; }
AW(PathQuoteSpaces) { STR(p, 0); char t[PMAX + 3]; if (!p || !strchr(p, ' ')) return 0; snprintf(t, sizeof t, "\"%s\"", p); put_back(c, 0, t, w); return 1; }
AW(PathUnquoteSpaces) { STR(p, 0); size_t n = p ? strlen(p) : 0; char t[PMAX]; if (n < 2 || p[0] != '"' || p[n - 1] != '"') return 0; snprintf(t, sizeof t, "%.*s", (int)n - 2, p + 1); put_back(c, 0, t, w); return 1; }
static size_t path_root(const char *p) { // số ký tự của gốc theo PathIsRoot, 0 nếu không có
    if (p[0] && p[1] == ':') return p[2] == '\\' ? 3 : 0;
    if (p[0] != '\\') return 0;
    if (p[1] != '\\') return 1;
    size_t n = 2 + strcspn(p + 2, "\\"); return p[n] ? n + 1 + strcspn(p + n + 1, "\\") : n;
}
AW(PathStripToRoot) {
    STR(p, 0); char t[PMAX]; if (!p) return 0;
    const size_t n = path_root(p), k = n ? n : p[0] && p[1] == ':' ? 2 : 0; snprintf(t, sizeof t, "%.*s", (int)k, p); put_back(c, 0, t, w); return n != 0;
}
AW(PathGetDriveNumber) { STR(p, 0); int d = p ? drive_of(p) : 0; return d >= 'A' && d <= 'Z' ? (u32)(d - 'A') : BAD32; }
static const u16 *find_w(const u16 *a, const u16 *b, bool ci) { size_t m = wlen(b); for (size_t n = wlen(a); n >= m; n--, a++) if (!ordinal(a, m, b, m, ci)) return a; return NULL; }
F(StrStrW) { return arg(c, 0) && arg(c, 1) ? (u64)find_w(P(u16, 0), P(u16, 1), false) : 0; }
F(StrStrIW) { return arg(c, 0) && arg(c, 1) ? (u64)find_w(P(u16, 0), P(u16, 1), true) : 0; }
F(StrStrA) { return arg(c, 0) && arg(c, 1) ? (u64)strstr(P(char, 0), P(char, 1)) : 0; }
F(StrStrIA) { const char *a = P(char, 0), *b = P(char, 1); if (!a || !b) return 0; size_t m = strlen(b); for (; ; a++) { if (!cmpin(a, b, m)) return (u64)a; if (!*a) return 0; } }
F(StrChrW) { u16 k = (u16)U32(1); for (const u16 *s = P(u16, 0); s && *s; s++) if (*s == k) return (u64)s; return 0; }
F(StrChrA) { return arg(c, 0) ? (u64)strchr(P(char, 0), (char)U32(1)) : 0; }
F(StrRChrW) { const u16 *r = NULL, *e = P(u16, 1); for (const u16 *s = P(u16, 0); s && (e ? s < e : *s); s++) if (*s == (u16)U32(2)) r = s; return (u64)r; }
static u64 str_cmp(Cpu *c, bool w, bool ci, i64 n) { // so theo thứ tự mã
    if (!w) { int r = ci ? cmpin(P(char, 0), P(char, 1), n < 0 ? SIZE_MAX : (size_t)n) : strncmp(P(char, 0), P(char, 1), n < 0 ? SIZE_MAX : (size_t)n); return (u32)r; }
    size_t a = wlen(P(u16, 0)), b = wlen(P(u16, 1)); if (n >= 0) { if (a > (size_t)n) a = (size_t)n; if (b > (size_t)n) b = (size_t)n; }
    return (u32)ordinal(P(u16, 0), a, P(u16, 1), b, ci);
}
AW(StrCmpI) { return str_cmp(c, w, true, -1); }
F(StrCmpW) { return str_cmp(c, true, false, -1); }
AW(StrCmpN) { return str_cmp(c, w, false, I32(2)); }
AW(StrCmpNI) { return str_cmp(c, w, true, I32(2)); }
F(StrCmpLogicalW) { // số trong tên so theo giá trị
    const u16 *a = P(u16, 0), *b = P(u16, 1);
    while (*a && *b) {
        if (*a >= '0' && *a <= '9' && *b >= '0' && *b <= '9') { u64 x = 0, y = 0; while (*a >= '0' && *a <= '9') x = x * 10 + *a++ - '0'; while (*b >= '0' && *b <= '9') y = y * 10 + *b++ - '0'; if (x != y) return x < y ? BAD32 : 1; continue; }
        u16 x = lo16(*a++), y = lo16(*b++); if (x != y) return x < y ? BAD32 : 1;
    }
    return *a ? 1 : *b ? BAD32 : 0;
}
AW(StrToInt) { STR(s, 0); return s && *s != ' ' && *s != '\t' && *s != '\n' ? (u32)strtol(s, NULL, 10) : 0; }
AW(StrToIntEx) { STR(s, 0); char *e; long v = strtol(s, &e, U32(1) & 1 ? 16 : 10); if (e == s) return 0; *P(i32, 2) = (i32)v; return 1; }
AW(StrDup) { if (!arg(c, 0)) return 0; size_t n = w ? (wlen(P(u16, 0)) + 1) * 2 : strlen(P(char, 0)) + 1; void *p = heap_alloc(&proc_heap, n, false); memcpy(p, P(void, 0), n); return (u64)p; }

// ======== shell32 ========

static const struct { u8 csidl; u32 id; const char *path; } folders[] = { // id: 4 byte đầu của KNOWNFOLDERID
    { 0x00, 0xB4BFCC3A, "Users\\vigil\\Desktop" }, { 0x10, 0xB4BFCC3A, "Users\\vigil\\Desktop" }, { 0x05, 0xFDD39AD0, "Users\\vigil\\Documents" }, { 0x0C, 0xFDD39AD0, "Users\\vigil\\Documents" }, { 0x0D, 0x4BD8D571, "Users\\vigil\\Music" }, { 0x0E, 0x18989B1D, "Users\\vigil\\Videos" },
    { 0x27, 0x33E28130, "Users\\vigil\\Pictures" }, { 0x1A, 0x3EB685DB, "Users\\vigil\\AppData\\Roaming" }, { 0x1C, 0xF1B32785, "Users\\vigil\\AppData\\Local" }, { 0xFF, 0xA520A1A4, "Users\\vigil\\AppData\\LocalLow" }, { 0x23, 0x62AB5D82, "ProgramData" },
    { 0x24, 0xF38BF404, "Windows" }, { 0x25, 0x1AC14E77, "Windows\\System32" }, { 0x29, 0xD65231B0, "Windows\\SysWOW64" }, { 0x26, 0x905E63B6, "Program Files" }, { 0x26, 0x6D809377, "Program Files" }, { 0x2A, 0x7C5A40EF, "Program Files (x86)" },
    { 0x2B, 0xF7F1ED05, "Program Files\\Common Files" }, { 0x2B, 0x6365D5A7, "Program Files\\Common Files" }, { 0x2C, 0xDE974D24, "Program Files (x86)\\Common Files" }, { 0x28, 0x5E6C858F, "Users\\vigil" }, { 0x14, 0xFD228CB7, "Windows\\Fonts" }, { 0x2E, 0xED4824AF, "Users\\Public\\Documents" },
    { 0x07, 0xB97D20BB, "Users\\vigil\\AppData\\Roaming\\Microsoft\\Windows\\Start Menu\\Programs\\Startup" }, { 0x02, 0xA77F5D77, "Users\\vigil\\AppData\\Roaming\\Microsoft\\Windows\\Start Menu\\Programs" }, { 0x0B, 0x625B53C3, "Users\\vigil\\AppData\\Roaming\\Microsoft\\Windows\\Start Menu" },
    { 0x06, 0x1777F761, "Users\\vigil\\Favorites" }, { 0x20, 0x352481E8, "Users\\vigil\\AppData\\Local\\Microsoft\\Windows\\INetCache" }, { 0x21, 0x2B0F765D, "Users\\vigil\\AppData\\Local\\Microsoft\\Windows\\INetCookies" }, { 0x19, 0xC4AA340D, "Users\\Public\\Desktop" }, { 0x15, 0xA63293E8, "Users\\vigil\\AppData\\Roaming\\Microsoft\\Windows\\Templates" },
    { 0xFF, 0x374DE290, "Users\\vigil\\Downloads" }, { 0xFF, 0x4C5C32FF, "Users\\vigil\\Saved Games" }, { 0xFF, 0xDFDF76A2, "Users\\Public" }, { 0xFF, 0x0762D272, "Users" },
    { 0x08, 0xAE50C081, "Users\\vigil\\AppData\\Roaming\\Microsoft\\Windows\\Recent" }, { 0x09, 0x8983036C, "Users\\vigil\\AppData\\Roaming\\Microsoft\\Windows\\SendTo" }, { 0x16, 0xA4115719, "ProgramData\\Microsoft\\Windows\\Start Menu" }, { 0x17, 0x0139D44E, "ProgramData\\Microsoft\\Windows\\Start Menu\\Programs" },
    { 0x18, 0x82A5EA35, "ProgramData\\Microsoft\\Windows\\Start Menu\\Programs\\Startup" }, { 0x2D, 0xB94237E7, "ProgramData\\Microsoft\\Windows\\Templates" }, { 0x35, 0x3214FAB5, "Users\\Public\\Music" }, { 0x36, 0xB6EBFB86, "Users\\Public\\Pictures" }, { 0x37, 0x2400183A, "Users\\Public\\Videos" },
    { 0x22, 0xD9DC8A3B, "Users\\vigil\\AppData\\Local\\Microsoft\\Windows\\History" }, { 0x2F, 0xD0384E7D, "ProgramData\\Microsoft\\Windows\\Start Menu\\Programs\\Administrative Tools" }, { 0x30, 0x724EF170, "Users\\vigil\\AppData\\Roaming\\Microsoft\\Windows\\Start Menu\\Programs\\Administrative Tools" }, { 0x3B, 0x9E52AB10, "Users\\vigil\\AppData\\Local\\Microsoft\\Windows\\Burn\\Burn" },
    { 0xFF, 0x5CD7AEE2, "Users\\vigil\\AppData\\Local\\Programs" }, { 0xFF, 0xBCBD3057, "Users\\vigil\\AppData\\Local\\Programs\\Common" }, { 0xFF, 0x3D644C9B, "Users\\Public\\Downloads" }, { 0xFF, 0xB7BEDE81, "Users\\vigil\\Pictures\\Screenshots" }, { 0xFF, 0xBFB9D5E0, "Users\\vigil\\Links" }, { 0xFF, 0x56784854, "Users\\vigil\\Contacts" },
};
static bool folder_path(int i, char *o, size_t cap) { char h[PMAX]; const char *f = folders[i].path; snprintf(o, cap, "C:\\%s", f);
    if (WOW_ON && !strncmp(f, "Program Files", 13) && f[13] != ' ' && (folders[i].csidl == 0x26 || folders[i].csidl == 0x2B)) snprintf(o, cap, "C:\\Program Files (x86)%s", f + 13); // chương trình 32 bit có thư mục riêng
    if (!path_host(o, h, sizeof h)) return false;
    struct stat st;
    if (stat(h, &st)) { mkdirs(h); if (stat(h, &st)) return false; }
    return S_ISDIR(st.st_mode);
}
static int folder_csidl(u32 id) { for (size_t i = 0; i < sizeof folders / sizeof *folders; i++) if (folders[i].csidl != 0xff && folders[i].csidl == (id & 0xff)) return (int)i; return -1; }
AW(SHGetFolderPath) {
    const u32 id = U32(1) & 0xff; int i = folder_csidl(U32(1)); char t[PMAX]; if (i < 0) return id == 1 || id == 3 || id == 4 || id == 10 || id == 0x11 || id == 0x12 || id == 0x31 ? 0x80004005u : 0x80070057u; // Control Panel, My Computer...: có thật nhưng không phải thư mục trên đĩa
    if (!folder_path(i, t, sizeof t)) return 0x80070003u;
    put_back(c, 4, t, w); return 0;
}
AW(SHGetSpecialFolderPath) { int i = folder_csidl(U32(2)); char t[PMAX]; if (i < 0) return 0; if (!folder_path(i, t, sizeof t)) return 0; put_back(c, 1, t, w); return 1; }
F(SHGetKnownFolderPath) {
    u32 id = *P(u32, 0); char t[PMAX]; *P(u64, 3) = 0;
    bool audit_low = id == 0xA520A1A4 && opt_on(OPT_API_ERRORS);
    if (audit_low) api_stage(QA_LOW_REQUEST);
    if (WOW_ON && (id == 0x6D809377 || id == 0x6365D5A7)) return 0x80070002u; // FOLDERID_ProgramFilesX64, CommonX64: không có với tiến trình 32 bit
    for (size_t i = 0; i < sizeof folders / sizeof *folders; i++) if (folders[i].id == id) {
        if (!folder_path((int)i, t, sizeof t)) return 0x80070003u;
        size_t n = strlen(t) + 1;
        u16 *o = heap_alloc(&proc_heap, n * 2, false);
        if (!o) return 0x8007000eu;
        a2w(t, -1, o, n);
        *P(u64, 3) = (u64)o;
        if (audit_low) api_stage(QA_LOW_OK);
        return 0;
    }
    return 0x80070002;
}
static u64 dir_deep(Cpu *c, int i, bool w) { HOST(h, i); struct stat st; if (!stat(h, &st)) return S_ISDIR(st.st_mode) ? E_EXISTS : E_FILEEXISTS; mkdirs(h); return stat(h, &st) ? E_NOPATH : 0; }
AW(SHCreateDirectoryEx) { STR(p, 1); if (!p || !((p[0] && p[1] == ':') || (p[0] == '\\' && p[1] == '\\'))) return 161; return dir_deep(c, 1, w); } // chỉ nhận đường dẫn đầy đủ: ERROR_BAD_PATHNAME
F(SHCreateDirectory) { return dir_deep(c, 1, true); }
F(SHChangeNotify) { return 0; }
F(CommandLineToArgvW) {
    const u16 *s = P(u16, 0);
    if (!s || !P(u32, 1)) return fail(c, E_PARAM);
    // An empty command line is one complete module path, including any spaces.
    if (!*s) {
        const char *path = main_module ? main_module->path : "";
        size_t chars = a2w(path, -1, NULL, 0) + 1;
        u64 *v = heap_alloc(&proc_heap, 2 * sizeof *v + chars * sizeof(u16), true);
        if (!v) return fail(c, E_MEMORY);
        v[0] = (u64)(v + 2);
        a2w(path, -1, (u16 *)v[0], chars);
        *P(u32, 1) = 1;
        return (u64)v;
    }
    size_t len = wlen(s), max = len / 2 + 2, n = 0;
    u64 *v = heap_alloc(&proc_heap, (max + 1) * sizeof *v + (len + max + 1) * sizeof(u16), true);
    if (!v) return fail(c, E_MEMORY);
    u16 *o = (u16 *)(v + max + 1);
    v[n++] = (u64)o;
    // Shell32 ends a quoted executable at the first closing quote, even before a non-space.
    if (*s == '"') { s++; while (*s && *s != '"') *o++ = *s++; if (*s) s++; }
    else while (*s && *s != ' ' && *s != '\t') *o++ = *s++;
    *o++ = 0;
    for (;;) {
        while (*s == ' ' || *s == '\t') s++;
        if (!*s) break;
        v[n++] = (u64)o; bool q = false;
        while (*s && (q || (*s != ' ' && *s != '\t'))) {
            size_t b = 0; while (*s == '\\') { b++; s++; }
            if (*s == '"') {
                for (size_t i = 0; i < b / 2; i++) *o++ = '\\';
                unsigned count = q ? 1 : 0;
                if (b & 1) { *o++ = '"'; s++; }
                // In a run of quotes, three quote boundaries produce one literal quote.
                while (*s == '"') {
                    if (++count == 3) { *o++ = '"'; count = 0; }
                    s++;
                }
                q = count == 1;
            } else {
                while (b--) *o++ = '\\';
                if (*s && (q || (*s != ' ' && *s != '\t'))) *o++ = *s++;
            }
        }
        *o++ = 0;
    }
    *P(u32, 1) = (u32)n; return (u64)v;
}

// ======== version: đọc RT_VERSION từ tệp PE trên đĩa ========

#include "pe_data_resource.h"

// Tên trần được tìm như LoadLibrary: cạnh EXE, System32, Windows, thư mục hiện tại
static int version_open(const char *win) {
    char host[PMAX], t[PMAX * 2];
    struct stat st;
    if (!win || !*win) return -1;
    if (!strpbrk(win, "\\/:")) {
        char app[PMAX];
        snprintf(app, sizeof app, "%s", main_module ? main_module->path : "");
        char *slash = strrchr(app, '\\');
        if (slash) *slash = 0;
        const char *dirs[] = { app, "C:\\Windows\\System32", "C:\\Windows" };
        for (int i = 0; i < 3; i++) {
            snprintf(t, sizeof t, "%s\\%s%s", dirs[i], win, strchr(win, '.') ? "" : ".dll");
            if (path_host(t, host, sizeof host) && !stat(host, &st) && S_ISREG(st.st_mode)) return open(host, O_RDONLY | O_CLOEXEC | O_NONBLOCK);
        }
    }
    return path_host(win, host, sizeof host) ? open(host, O_RDONLY | O_CLOEXEC | O_NONBLOCK) : -1;
}
static u8 *version_read(const char *win, u32 *size, u32 *error) {
    int fd = version_open(win);
    if (fd < 0) { *error = win && *win ? E_NOFILE : 1812; return NULL; }
    // The VS_VERSIONINFO header stores its length in a WORD. Leave room for padding.
    PeDataRequest request = {.type=16, .maximum=1u<<20};
    u8 *bytes = NULL;
    u8 mz[64] = { 0 }; u32 sig = 0;
    bool is_pe = pread(fd, mz, 64, 0) == 64 && mz[0] == 'M' && mz[1] == 'Z' && pread(fd, &sig, 4, *(u32 *)(void *)(mz + 60)) == 4 && sig == 0x4550;
    *error = pe_read_data(fd, &request, &bytes, size);
    close(fd);
    if (*error || *size < 92) { // 92: phần đầu và VS_FIXEDFILEINFO, không có bảng chuỗi
        if (!*error) *error = 1812;
        else if (*error == 1812 && is_pe) *error = E_NORESTYPE; // PE không có phần tài nguyên
        free(bytes); return NULL; }
    return bytes;
}
static u64 ver_size(Cpu *c, const char *path, u32 *zero) {
    u32 n=0;
    u32 error=0;
    u8 *v=version_read(path, &n, &error);
    if (zero) *zero=0;
    if (!v) return fail(c,error);
    free(v);
    return n*2+4; // VerQueryValueA uses the second half for converted strings
}
static u64 ver_get(Cpu *c, const char *path, u32 cap, u8 *out) {
    if (!out || !cap) return fail(c,E_PARAM);
    u32 n=0;
    u32 error=0;
    u8 *v=version_read(path,&n,&error);
    if (!v) return fail(c,error);
    memcpy(out,v,n < cap ? n : cap);
    free(v);
    return n<=cap ? 1 : fail(c,E_SMALLBUF);
}
AW(GetFileVersionInfoSize) { STR(p, 0); return ver_size(c, p, P(u32, 1)); }
AW(GetFileVersionInfoSizeEx) { STR(p, 1); return ver_size(c, p, P(u32, 2)); }
AW(GetFileVersionInfo) { STR(p, 0); return ver_get(c, p, U32(2), P(u8, 3)); }
AW(GetFileVersionInfoEx) { STR(p, 1); return ver_get(c, p, U32(3), P(u8, 4)); }
AW(VerQueryValue) { // khối: độ dài, độ dài giá trị, loại, tên UTF-16, giá trị, các khối con; mọi thứ thẳng hàng 4
    STR(path, 1); u8 *b = P(u8, 0), *base = b; char name[128];
    for (const char *p = path ? path : "\\";;) {
        while (is_sep(*p)) p++;
        u16 vlen = *(u16 *)(b + 2), type = *(u16 *)(b + 4); u8 *end = b + *(u16 *)b, *top = base + *(u16 *)base; if (end > top) end = top; size_t k = end > b + 6 ? wnlen((u16 *)(b + 6), (size_t)(end - b - 6) / 2) : 0; u8 *val = base + round_up((u64)(b - base) + 6 + (k + 1) * 2, 4); if (val > end) return fail(c, 13);
        if (!*p) {
            if (w || type != 1) { *P(u64, 2) = (u64)val; if (P(u32, 3)) *P(u32, 3) = vlen; return 1; }
            // bản A: đổi sang UTF-8 ở nửa sau của vùng đệm, cùng chỗ mỗi lần
            u8 *t = base + *(u16 *)base + 4 + (val - base) / 2; size_t n = w2a((u16 *)val, -1, (char *)t, vlen + 1u);
            *P(u64, 2) = (u64)t; if (P(u32, 3)) *P(u32, 3) = vlen ? (u32)n + 1 : 0; return 1;
        }
        size_t n = strcspn(p, "\\/"); u8 *kid = base + round_up((u64)(val - base) + (type == 1 ? vlen * 2u : vlen), 4), *hit = NULL;
        for (; kid + 8 < end && *(u16 *)kid; kid = base + round_up((u64)(kid - base) + *(u16 *)kid, 4)) { w2a((u16 *)(kid + 6), (i64)wnlen((u16 *)(kid + 6), 64), name, sizeof name); if (strlen(name) == n && !cmpin(name, p, n)) { hit = kid; break; } }
        if (!hit) { if (P(u32, 3)) *P(u32, 3) = 0; return fail(c, E_NORESTYPE); }
        b = hit; p += n;
    }
}
static u64 win_call(Cpu *c, const char *dll, const char *name, int n, const u64 *v); // nt_core_ext.h
AW(VerLanguageName) {
    u16 t[128]; char *part[2] = { NULL, NULL }, both[300] = "Language Neutral";
    for (int i = 0; i < 2 && U32(0) & 0x3ff; i++) // LOCALE_SENGLISHLANGUAGENAME, LOCALE_SENGLISHCOUNTRYNAME
        if ((u32)win_call(c, "kernel32", "GetLocaleInfoW", 4, (u64[]){ U32(0) & 0xffff, 0x1001 + (u64)i, (u64)t, 128 })) part[i] = w2a_dup(t, -1);
    if (part[0]) snprintf(both, sizeof both, part[1] && *part[1] ? "%s (%s)" : "%s", part[0], part[1]);
    free(part[0]); free(part[1]);
    return str_out(P(void, 1), U32(2), both, w);
}

// ======== psapi ========

// 1: tiến trình này, 0: tiến trình khác, -1: handle sai
static int which_process(u64 h) {
    if ((u32)h == ~0u) return 1;
    Obj *o = h ? handle_get(h, OBJ_PROCESS) : NULL;
    if (!o) return -1;
    bool local = o == &process_obj; obj_put(o);
    return local;
}
static bool psapi_here(Cpu *c, u64 h) { // chỉ đọc được danh sách của chính mình
    int k = which_process(h);
    return k == 1 || (fail(c, k ? E_HANDLE : 299), false);
}
static u64 enum_modules(Cpu *c, u32 filter) {
    if (!psapi_here(c, arg(c, 0))) return 0;
    if (!P(u32, 3)) return fail(c, E_NOACCESS);
    ModView *v; const int n = filter == 1 && !WOW_ON ? (v = NULL, 0) : ldr_views(&v); // LIST_MODULES_32BIT: tiến trình x64 không có
    const u32 unit = WOW_ON ? 4 : 8, cap = U32(2) / unit;
    for (u32 i = 0; i < (u32)n && i < cap && arg(c, 1); i++) memcpy(P(u8, 1) + i * unit, &v[i].base, unit);
    free(v); *P(u32, 3) = (u32)n * unit; return 1;
}
F(EnumProcessModules) { return enum_modules(c, 0); }
F(EnumProcessModulesEx) { return U32(4) > 3 ? fail(c, E_PARAM) : enum_modules(c, U32(4)); }
F(EnumProcesses) { WinProc *v = malloc(256 * sizeof *v); int n = proc_list(v, 256); u32 k = 0; for (; k < (u32)n && k < U32(1) / 4; k++) P(u32, 0)[k] = v[k].pid; free(v); *P(u32, 2) = k * 4; return 1; }
static bool module_view(u64 at, ModView *v) { return ldr_view_at(at ? at : main_module ? main_module->base : 0, v) && (!at || v->base == at); }
static u64 module_text(Cpu *c, int i, bool full, bool w) {
    ModView *v = malloc(sizeof *v); u64 got = 0;
    if (!v || !psapi_here(c, arg(c, 0))) { free(v); return 0; }
    if (!module_view(arg(c, i), v)) fail(c, E_HANDLE);
    else {
        const char *s = v->path, *b = strrchr(s, '\\'); if (!full && b) s = b + 1;
        u32 cap = U32(i + 2), r = str_out(P(void, i + 1), cap, s, w); got = r < cap ? r : cap;
        if (r >= cap) set_err(c, E_SMALLBUF);
    }
    free(v); return got;
}
AW(GetModuleBaseName) { return module_text(c, 1, false, w); }
AW(GetModuleFileNameEx) { return module_text(c, 1, true, w); }
AW(GetMappedFileName) {
    if ((u32)arg(c, 0) != ~0u) {
        Obj *proc = handle_get(arg(c, 0), OBJ_PROCESS);
        if (!proc) return fail(c, E_HANDLE);
        bool local = proc == &process_obj;
        u32 rights = mapping_rights(arg(c, 0), proc);
        obj_put(proc);
        if (!local) return fail(c, E_NOTSUPPORTED);
        if (!(rights & 0x400u)) return fail(c, E_ACCESS);
    }
    u64 at = arg(c, 1);
    u32 cap = U32(3);
    if (!cap || !arg(c, 2)) return fail(c, E_SMALLBUF);
    char dos[PMAX + 4], nt[PMAX + 64];
    LOCK(vm_mu);
    Region *r = region_at(at);
    Mapping *m = r && r->map ? (Mapping *)obj_ref(r->map) : NULL;
    UNLOCK(vm_mu);
    if (m) {
        // File descriptors are resolved only on query, never during a map.
        bool found = !m->base && fd_dos_path(m->fd, NULL, dos, sizeof dos);
        obj_put(&m->o);
        if (!found) return fail(c, 1006); // ERROR_FILE_INVALID, pagefile section
    } else {
        // A loader can release a DLL on another thread. Copy the name under
        // the matching PE loader lock, after releasing the VM lock.
        ModView *v = malloc(sizeof *v);
        bool ok = v && ldr_view_at(at, v) && v->path[0];
        if (ok) snprintf(dos, sizeof dos, "%s", v->path);
        free(v);
        if (!ok) return fail(c, 59); // no section for this address
    }
    if (!volume_path(dos, 2, nt, sizeof nt)) return fail(c, E_NOFILE);
    size_t n;
    if (w) n = a2w(nt, -1, P(u16, 2), cap);
    else {
        n = strlen(nt);
        size_t put = n < cap ? n : cap - 1;
        memcpy(P(char, 2), nt, put); P(char, 2)[put] = 0;
    }
    if (n >= cap) { set_err(c, E_SMALLBUF); return cap; }
    return n;
}
F(GetModuleInformation) {
    const u32 need = WOW_ON ? 12 : 24;
    if (!psapi_here(c, arg(c, 0))) return 0;
    if (U32(3) < need) return fail(c, E_SMALLBUF);
    ModView *v = malloc(sizeof *v); bool ok = v && module_view(arg(c, 1), v);
    if (ok && WOW_ON) { u32 o[3] = { (u32)v->base, (u32)v->size, (u32)v->entry }; memcpy(P(void, 2), o, 12); }
    else if (ok) { u64 o[3] = { v->base, (u32)v->size, v->entry }; memcpy(P(void, 2), o, 24); }
    free(v); return ok ? 1 : fail(c, E_HANDLE);
}
AW(GetProcessImageFileName) { // dạng \Device\HarddiskVolumeN\...
    WinProc o; if (which_process(arg(c, 0)) < 0) return fail(c, E_HANDLE);
    char nt[PMAX + 64]; const char *dos = proc_info(arg(c, 0), &o) ? o.path : main_module ? main_module->path : "";
    if (!volume_path(dos, 2, nt, sizeof nt)) return fail(c, E_NOFILE);
    u32 cap = U32(2), r = str_out(P(void, 1), cap, nt, w); return r < cap ? r : fail(c, E_SMALLBUF);
}
AW(QueryFullProcessImageName) { WinProc o; const char *path = proc_info(arg(c, 0), &o) ? o.path : main_module ? main_module->path : ""; u32 *n = P(u32, 3), cap = *n, r = str_out(P(void, 2), cap, path, w); if (r >= cap) return fail(c, E_SMALLBUF); *n = r; return 1; }
F(EmptyWorkingSet) { ws_empty(); return 1; }
F(GetPerformanceInfo) { // tính bằng trang 4 KB
    u64 *o = P(u64, 0); if (U32(1) < 104) return fail(c, E_BADLENGTH);
    RamInfo m; struct sysinfo s; sys_ram(&m); sysinfo(&s); memset(o, 0, 104); *(u32 *)o = 104;
    u64 used = m.total - m.avail + m.swap_total - m.swap_free, cache = (u64)s.bufferram * s.mem_unit + (m.avail > (u64)s.freeram * s.mem_unit ? m.avail - (u64)s.freeram * s.mem_unit : 0);
    static _Atomic u64 peak;
    u64 prev = atomic_load(&peak);
    while (prev < used && !atomic_compare_exchange_weak(&peak, &prev, used)) {}
    o[1] = used / PG; o[2] = (m.total + m.swap_total) / PG; o[3] = atomic_load(&peak) / PG;
    o[4] = m.total / PG; o[5] = m.avail / PG; o[6] = (cache < m.total ? cache : m.total) / PG; o[10] = PG;
    u32 *t = (u32 *)(o + 11), ids[1024]; LOCK(slot_mu); for (u32 i = 0; i < slot_cap; i++) t[0] += slots[i].o != NULL; UNLOCK(slot_mu); t[1] = 1; int n = thread_ids(ids, 1024); t[2] = n > 0 ? (u32)n : 1;
    return 1;
}

// ======== ntdll ========

enum { ST_OK = 0, ST_INFOLEN = 0xC0000004, ST_BADCLASS = 0xC0000003, ST_PARAM = 0xC000000D, ST_HANDLE = 0xC0000008 };
static const struct { u32 st, err; } nt_err[] = {
    { 0, 0 }, { 0x103, E_PENDING }, { 0x102, 1460 }, { 0x80000005, E_MOREDATA }, { 0x80000006, E_NOMOREFILES }, { 0x8000001A, E_NOMOREITEMS }, { 0xC0000001, 31 }, { 0xC0000002, E_FUNCTION }, { 0xC0000003, E_PARAM }, { 0xC0000004, E_BADLENGTH }, { 0xC0000005, E_NOACCESS },
    { 0xC0000008, E_HANDLE }, { 0xC000000D, E_PARAM }, { 0xC000000E, E_NOFILE }, { 0xC000000F, E_NOFILE }, { 0xC0000010, E_FUNCTION }, { 0xC0000011, E_EOF }, { 0xC0000017, E_MEMORY }, { 0xC0000018, E_BADADDR }, { 0xC000001C, E_FUNCTION }, { 0xC0000022, E_ACCESS }, { 0xC0000023, E_SMALLBUF },
    { 0xC0000024, E_HANDLE }, { 0xC0000033, E_NAME }, { 0xC0000034, E_NOFILE }, { 0xC0000035, E_EXISTS }, { 0xC000003A, E_NOPATH }, { 0xC0000043, E_SHARING }, { 0xC0000045, E_PARAM }, { 0xC0000054, E_LOCKED }, { 0xC000007A, 127 }, { 0xC000007B, 193 }, { 0xC000007F, E_DISKFULL }, { 0xC000009A, E_NOSYSRES },
    { 0xC00000BA, E_ACCESS }, { 0xC00000BB, E_NOTSUPPORTED }, { 0xC0000101, E_NOTEMPTY }, { 0xC0000103, E_NOTADIR }, { 0xC0000120, 995 }, { 0xC0000135, 126 }, { 0xC0000139, 127 }, { 0xC000014B, E_BROKENPIPE }, { 0xC0000225, E_NOTFOUND }, { 0xC00000FD, 1001 }, { 0xC00000B5, 121 }, { 0xC000013B, 64 }, { 0xC000013C, 64 }, { 0xC000020C, 64 }, { 0xC000020D, 64 },
    { 0xC0000236, 1225 }, { 0xC000023C, 1231 }, { 0xC000023D, 1232 }, { 0xC0000240, 1235 }, { 0xC0000241, 1236 }, { 0xC00000B1, 231 }, { 0xC00000B0, 233 }, { 0xC00000AC, 231 }, { 0xC00000AD, 230 }, { 0xC00000AE, 231 }, { 0xC00000B2, 535 }, { 0xC00000B3, 536 }, { 0xC00000D9, 232 },
    { 0xC0000061, 1314 }, { 0xC0000275, 4390 }, { 0xC00002B8, 1179 }, { 0xC00002B6, 1617 }, { 0xC00000C0, 433 }, { 0xC000009D, 1167 }, { 0xC0000263, 127 }, { 0xC00000A2, 19 }, { 0xC00000A3, 21 }, { 0xC0000013, 21 }, { 0xC0000185, 1117 }, { 0xC0000184, 22 }, { 0xC000009C, 23 }, { 0xC0000056, E_ACCESS }, { 0xC0000121, E_ACCESS },
    { 0xC0000206, 1784 }, { 0xC00000E5, 1359 }, { 0xC000010A, E_ACCESS }, { 0xC0000037, E_HANDLE }, { 0xC000010E, 1056 }, { 0xC000036B, 1275 }, { 0xC0000142, 1114 }, { 0xC0000428, 577 }, { 0xC0000194, 1131 }, { 0xC000014F, 1005 }, { 0xC000003E, 23 }, { 0xC0000015, 27 }, { 0xC0000055, 170 }, { 0x80000011, 170 }, { 0xC0000365, 1275 },
    { 0xC0000409, 1282 }, { 0xC0000719, 1359 },
};
static u32 to_status(u32 e) { if (!e) return 0; if (e == E_MOREDATA) return 0x80000005u; for (size_t i = 0; i < sizeof nt_err / sizeof *nt_err; i++) if (nt_err[i].err == e && nt_err[i].st >> 30 == 3) return nt_err[i].st; return 0xC0000001; }
u32 nt_to_win(u32 s) { if (s >> 16 == 0xC007 || s >> 16 == 0x8007) return s & 0xffff; for (size_t i = 0; i < sizeof nt_err / sizeof *nt_err; i++) if (nt_err[i].st == s) return nt_err[i].err; return 317; }
F(RtlNtStatusToDosError) { return nt_to_win(U32(0)); }
#define f_RtlNtStatusToDosErrorNoTeb f_RtlNtStatusToDosError
F(RtlGetLastWin32Error) { return get_err(c); }
#define f_RtlSetLastWin32Error f_SetLastError
#define f_RtlRestoreLastWin32Error f_SetLastError
F(RtlSetLastWin32ErrorAndNtStatusFromNtStatus) { return fail(c, (u32)f_RtlNtStatusToDosError(c)); }
F(RtlGetCurrentPeb) { return *(u64 *)(c->gs + TEB_PEB); }
F(NtClose) { return handle_close(arg(c, 0)) ? 0 : ST_HANDLE; }
extern u32 nhan2_sysinfo(u32 cls, void *out, u32 cap, u32 *need) __attribute__((weak));
// SYSTEM_HANDLE_INFORMATION x64. Không để lộ con trỏ của máy chủ.
static u32 system_handles(void *out, u32 cap, u32 *need) {
    typedef struct { u16 pid, trace; u8 type, flags; u16 handle; u64 object; u32 access, pad; } Entry;
    LOCK(slot_mu);
    u32 count = count_handles(), size = 8 + count * sizeof(Entry);
    if (need) *need = size;
    if (cap < size) { UNLOCK(slot_mu); return ST_INFOLEN; }
    if (!out) { UNLOCK(slot_mu); return 0xC0000005; }
    u64 header = count;
    memcpy(out, &header, 8);
    u8 *p = (u8 *)out + 8;
    u16 pid = (u16)getpid();
    for (u32 i = 0; i < slot_cap; i++) if (slots[i].o) {
        Slot *s = &slots[i];
        Entry e = { pid, 0, (u8)s->o->type, (u8)((s->flags & 1) * 2 + ((s->flags >> 1) & 1)), (u16)((i + 1) * 4), 0, s->access, 0 };
        memcpy(p, &e, sizeof e);
        p += sizeof e;
    }
    UNLOCK(slot_mu);
    return 0;
}
F(NtQuerySystemInformation) {
    u32 cls = U32(0), cap = U32(2), n = 0; u8 b[64 * 48] = { 0 }; int cpus = cpu_count(); struct sysinfo si; sysinfo(&si);
    switch (cls) {
    case 0: { RamInfo m; sys_ram(&m); si.totalram = m.total; si.mem_unit = 1; } n = 64; *(u32 *)(b + 4) = 156250; *(u32 *)(b + 8) = 4096; *(u32 *)(b + 12) = (u32)(si.totalram * si.mem_unit / PG); *(u32 *)(b + 16) = 1; *(u32 *)(b + 20) = (u32)(si.totalram * si.mem_unit / PG); *(u32 *)(b + 24) = 65536; *(u64 *)(b + 32) = 0x10000; *(u64 *)(b + 40) = 0x7FFFFFFEFFFF; *(u64 *)(b + 48) = cpu_mask(); b[56] = (u8)cpus;
        if (WOW_ON) { *(u32 *)(b + 28) = 0x10000; *(u32 *)(b + 32) = WOW_TOP - 1 + 0x10000; *(u32 *)(b + 36) = (u32)cpu_mask(); *(u64 *)(void *)(b + 40) = (u8)cpus; n = 44; }
        break;
    case 1: n = 12; *(u16 *)b = 9; *(u16 *)(b + 2) = 6; *(u16 *)(b + 4) = vg_cpu_revision(); *(u16 *)(b + 6) = (u16)cpus; break;
    case 3: { // SystemTimeOfDayInformation: sysinfo.uptime loses sub-second precision.
        const u64 utc = now_ft(), uptime = tick_100ns();
        n = cap < 48 ? cap : 48;
        *(u64 *)b = utc - uptime;
        *(u64 *)(b + 8) = utc;
        *(i64 *)(b + 16) = -(i64)tz_off() * 10000000;
        break;
    }
    case 8: n = (u32)cpus * 48; break; // thời gian từng lõi: để 0
    case 16: return system_handles(P(void, 1), cap, P(u32, 3));
    case 35: n = 2; b[1] = 1; break; // không có trình gỡ lỗi kernel
    default: { u32 st = nhan2_sysinfo ? nhan2_sysinfo(cls, P(void, 1), cap, P(u32, 3)) : ST_BADCLASS; if (st == ST_BADCLASS) log_api("NtQuerySystemInformation %u: chưa có", cls); return st; } // nt_them_thietbi.c
    }
    if (P(u32, 3)) *P(u32, 3) = n;
    if (cap < n || (cls == 3 && cap > n)) return ST_INFOLEN;
    if (n && !arg(c, 1)) return 0xC0000005;
    if (n) memcpy(P(void, 1), b, n);
    return 0;
}
F(NtQueryInformationProcess) {
    u32 cls = U32(1), cap = U32(3), n = 8; u64 v[8] = { 0 };
    switch (cls) {
    case 0: { // ProcessBasicInformation or PROCESS_EXTENDED_BASIC_INFORMATION
        if (WOW_ON) {
            // Windows WOW64 marshals six 32-bit slots and leaves BasePriority
            // untouched. Do not truncate the native PEB or write past slot 5.
            if (cap != 24 && cap != 32) return ST_INFOLEN;
            if (!arg(c, 2)) return 0xC0000005;
            extern u32 wow_peb __attribute__((weak));
            u32 info[8] = {32, 0x103, &wow_peb ? wow_peb : 0, (u32)cpu_mask(),
                           0, (u32)getpid(), proc_parent(), 2 /* IsWow64Process */};
            const u32 offset = cap == 32 ? 0 : 1;
            u32 split = (4 - offset) * sizeof(u32);
            memcpy(P(void, 2), info + offset, split);
            memcpy(P(u8, 2) + split + 4, info + 5, cap - split - 4);
            if (arg(c, 4)) *P(u32, 4) = cap;
            return 0;
        }
        n = 48; v[0] = 0x103; v[1] = *(u64 *)(c->gs + TEB_PEB); v[2] = cpu_mask();
        switch (prio_class) {
        case 0x40: v[3] = 4; break;
        case 0x4000: v[3] = 6; break;
        case 0x8000: v[3] = 10; break;
        case 0x80: v[3] = 13; break;
        case 0x100: v[3] = 24; break;
        default: v[3] = 8; break;
        }
        v[4] = (u32)getpid(); v[5] = proc_parent();
        if (cap == 64) {
            memmove(v + 1, v, n);
            v[0] = n = 64;
        }
        break;
    }
    case 7: case 26: n = WOW_ON ? 4 : 8; if (cls == 26 && WOW_ON) v[0] = arg(c, 2) ? 1 : 0; break; // cổng gỡ lỗi, WOW64: không
    case 12: n = 4; v[0] = err_mode ^ 1u; break; // bit đầu của HardErrorMode ngược với SEM_FAILCRITICALERRORS
    case 20:
        n = cap == 8 ? 8 : 4;
        LOCK(slot_mu); v[0] = count_handles(); UNLOCK(slot_mu);
        break;
    case 24: n = 4; v[0] = 1; break; // cùng phiên với ProcessIdToSessionId
    case 18: n = 2; v[0] = 1 | (u64)(prio_class == 0x40 ? 1 : prio_class == 0x4000 ? 5 : prio_class == 0x8000 ? 6 : prio_class == 0x80 ? 3 : prio_class == 0x100 ? 4 : 2) << 8; break;
    case 27: case 43: case 60: { // đường dẫn EXE (dạng nhân và dạng Win32), dòng lệnh
        const char *path = cls == 60 ? cmdline_utf8 ? cmdline_utf8 : "" : main_module ? main_module->path : "";
        u16 text[8200];
        size_t len = a2w(path, -1, text, 8200); if (len > 8199) len = 8199;
        const u32 head = WOW_ON ? 8 : 16;
        n = head + (u32)(len + 1) * 2;
        if (P(u32, 4)) *P(u32, 4) = n;
        if (cap < n) return ST_INFOLEN;
        if (!arg(c, 2)) return 0xC0000005;
        u64 header[2] = { len * 2 | ((len + 1) * 2 << 16), arg(c, 2) + head };
        if (WOW_ON) header[0] |= header[1] << 32;
        memcpy(P(void, 2), header, head);
        memcpy(P(u8, 2) + head, text, n - head);
        return 0;
    }
    case 29: n = 4; break; // tiến trình không trọng yếu
    case 30: return cap == (WOW_ON ? 4u : 8u) ? 0xC0000353 : ST_INFOLEN;
    case 36: {
        static _Atomic u32 cookie;
        u32 old = 0;
        if (!atomic_load(&cookie)) {
            u32 value;
            random_fill(&value, sizeof value);
            atomic_compare_exchange_strong(&cookie, &old, value | 1u);
        }
        n = 4; v[0] = atomic_load(&cookie);
        break;
    }
    case 31: n = 4; v[0] = 1; break;
    default: return ST_BADCLASS;
    }
    if (cap != n) return ST_INFOLEN;
    if (P(u32, 4)) *P(u32, 4) = cls == 20 ? 4 : n;
    if (!arg(c, 2)) return 0xC0000005;
    memcpy(P(void, 2), v, n); return 0;
}
F(NtSetInformationProcess) { return 0; }
F(NtAllocateVirtualMemory) { return to_status(vm_alloc(P(u64, 1), *P(u64, 3), U32(4), U32(5))) ?: (*P(u64, 3) = round_up(*P(u64, 3), PG), 0); }
F(NtFreeVirtualMemory) { return to_status(vm_free(P(u64, 1), P(u64, 2), U32(3))); }
F(NtProtectVirtualMemory) { u64 *at = P(u64, 1), *n = P(u64, 2); u32 e = vm_protect(*at, *n, U32(3), P(u32, 4)); if (e) return to_status(e); u64 a = *at & ~(PG - 1); *n = round_up(*at + *n, PG) - a; *at = a; return 0; }
F(NtQueryVirtualMemory) { Mbi m; if (U32(2)) return ST_BADCLASS; if (arg(c, 4) < sizeof m) return ST_INFOLEN; if (!vm_query(arg(c, 1), &m)) return ST_PARAM; *P(Mbi, 3) = m; if (P(u64, 5)) *P(u64, 5) = sizeof m; return 0; }
F(NtFlushInstructionCache) { if (arg(c, 1)) code_changed(arg(c, 1), arg(c, 2)); return 0; }
F(NtQueryPerformanceCounter) { *P(u64, 0) = mono_100ns(); if (P(u64, 1)) *P(u64, 1) = 10000000; return 0; }
F(NtQuerySystemTime) { *P(u64, 0) = now_ft(); return 0; }
extern u32 winmm_period_ticks(void);
static _Atomic u32 nt_period_ticks = 156250;
static u32 current_timer_ticks(void) {
    u32 nt = nt_period_ticks, mm = winmm_period_ticks();
    return nt < mm ? nt : mm;
}
F(NtQueryTimerResolution) {
    if (!arg(c, 0) || !arg(c, 1) || !arg(c, 2)) return 0xc0000005u;
    *P(u32, 0) = 156250; *P(u32, 1) = 5000; *P(u32, 2) = current_timer_ticks();
    return 0;
}
F(NtSetTimerResolution) {
    if (!arg(c, 2)) return 0xc0000005u;
    u32 v = U32(0);
    nt_period_ticks = !U32(1) || v > 156250 ? 156250 : v < 5000 ? 5000 : v;
    *P(u32, 2) = current_timer_ticks();
    return 0;
}
F(RtlQueryPerformanceCounter) { *P(u64, 0) = mono_100ns(); return 1; }
F(RtlQueryPerformanceFrequency) { *P(u64, 0) = 10000000; return 1; }
F(NtTerminateProcess) { process_exit(U32(1)); }
F(RtlExitUserProcess) { process_exit(U32(0)); }
typedef struct { u16 len, max; u32 pad; u64 buf; } UStr;
F(RtlInitUnicodeString) { UStr *u = P(UStr, 0); size_t n = wlen(P(u16, 1)) * 2; if (n > 0xFFFC) n = 0xFFFC; *u = (UStr){ (u16)n, (u16)(arg(c, 1) ? n + 2 : 0), 0, arg(c, 1) }; return 0; }
F(RtlInitAnsiString) { UStr *u = P(UStr, 0); size_t n = arg(c, 1) ? strlen(P(char, 1)) : 0; if (n > 0xFFFE) n = 0xFFFE; *u = (UStr){ (u16)n, (u16)(arg(c, 1) ? n + 1 : 0), 0, arg(c, 1) }; return 0; }
F(RtlAnsiStringToUnicodeString) {
    UStr *u = P(UStr, 0), *a = P(UStr, 1); size_t n = a2w((char *)a->buf, a->len, NULL, 0);
    if (U32(2) & 0xff) { u->buf = (u64)heap_alloc(&proc_heap, n * 2 + 2, false); u->max = (u16)(n * 2 + 2); } else if (u->max < n * 2 + 2) return 0x80000005;
    a2w((char *)a->buf, a->len, (u16 *)u->buf, n + 1); u->len = (u16)(n * 2); return 0;
}
F(RtlUnicodeStringToAnsiString) {
    UStr *a = P(UStr, 0), *u = P(UStr, 1); size_t n = w2a((u16 *)u->buf, u->len / 2, NULL, 0);
    if (U32(2) & 0xff) { a->buf = (u64)heap_alloc(&proc_heap, n + 1, false); a->max = (u16)(n + 1); } else if (a->max < n + 1) return 0x80000005;
    w2a((u16 *)u->buf, u->len / 2, (char *)a->buf, n + 1); a->len = (u16)n; return 0;
}
F(RtlFreeUnicodeString) { UStr *u = P(UStr, 0); heap_free(&proc_heap, (void *)u->buf); memset(u, 0, sizeof *u); return 0; }
#define f_RtlFreeAnsiString f_RtlFreeUnicodeString
F(RtlCompareUnicodeString) { UStr *a = P(UStr, 0), *b = P(UStr, 1); return (u32)ordinal((u16 *)a->buf, a->len / 2, (u16 *)b->buf, b->len / 2, U32(2) & 0xff); }
F(RtlEqualUnicodeString) { UStr *a = P(UStr, 0), *b = P(UStr, 1); return !ordinal((u16 *)a->buf, a->len / 2, (u16 *)b->buf, b->len / 2, U32(2) & 0xff); }
F(RtlUpcaseUnicodeChar) { return up16((u16)U32(0)); }
F(RtlDowncaseUnicodeChar) { return lo16((u16)U32(0)); }
F(RtlAllocateHeap) { return (u64)heap_alloc(heap_at(c, 0), arg(c, 2), (U32(1) | heap_at(c, 0)->flags) & 8); }
F(RtlFreeHeap) { return heap_free(heap_at(c, 0), P(void, 2)); }
F(RtlReAllocateHeap) { return (u64)heap_realloc(heap_at(c, 0), P(void, 2), arg(c, 3), U32(1) & 8, U32(1) & 0x10); }
#define f_RtlSizeHeap f_HeapSize
#define f_RtlValidateHeap f_HeapValidate
F(RtlZeroMemory) { memset(P(void, 0), 0, arg(c, 1)); return 0; }
F(RtlFillMemory) { memset(P(void, 0), (int)(U32(2) & 0xff), arg(c, 1)); return 0; }
F(RtlMoveMemory) { memmove(P(void, 0), P(void, 1), arg(c, 2)); return arg(c, 0); }
#define f_RtlCopyMemory f_RtlMoveMemory
F(RtlCompareMemory) { const u8 *a = P(u8, 0), *b = P(u8, 1); u64 n = arg(c, 2), i = 0; while (i < n && a[i] == b[i]) i++; return i; }
F(RtlRandomEx) { u32 *s = P(u32, 0); *s = (u32)(((u64)*s * 0x7FFFFFED + 0x7FFFFFC3) % 0x7FFFFFFF); return *s; }
#define f_RtlRandom f_RtlRandomEx
#define f_RtlUniform f_RtlRandomEx
F(RtlTimeToSecondsSince1970) { u64 s = ft_get(P(FT, 0)) / 10000000; if (s < EPOCH_1601 || s - EPOCH_1601 > 0xffffffff) return 0; *P(u32, 1) = (u32)(s - EPOCH_1601); return 1; }
F(RtlSecondsSince1970ToTime) { *P(FT, 1) = ft_make((U32(0) + EPOCH_1601) * 10000000); return 0; }
F(RtlFlushSecureMemoryCache) { return 0; }

// ======== kernel32: phần thêm ========

#define f_GetSystemDefaultLCID f_GetUserDefaultLCID
#define f_GetThreadLocale f_GetUserDefaultLCID
#define f_GetUserDefaultLangID f_GetUserDefaultLCID
#define f_GetSystemDefaultLangID f_GetUserDefaultLCID
#define f_GetUserDefaultUILanguage f_GetUserDefaultLCID
#define f_GetSystemDefaultUILanguage f_GetUserDefaultLCID
#define f_GetThreadUILanguage f_GetUserDefaultLCID
#define f_GetSystemDefaultLocaleName f_GetUserDefaultLocaleName
#define f_GetSystemPreferredUILanguages f_GetUserPreferredUILanguages
#define f_GetThreadPreferredUILanguages f_GetUserPreferredUILanguages
#define f_GetProcessPreferredUILanguages f_GetUserPreferredUILanguages
#define f_SetProcessPreferredUILanguages f_SetThreadPreferredUILanguages
#define f_VirtualAllocExNuma f_VirtualAllocEx
#define f_MapViewOfFileExNuma f_MapViewOfFileEx
#define f_RestoreLastError f_SetLastError
#define f_SetProcessWorkingSetSizeEx f_SetProcessWorkingSetSize
F(IsValidUILanguage) { return (U32(0) & 0xffff) == LCID_US; }
static _Atomic bool file_oem;
F(AreFileApisANSI) { return !file_oem; }
F(SetFileApisToANSI) { file_oem = false; return 0; }
F(SetFileApisToOEM) { file_oem = true; return 0; }
F(SetHandleCount) { return U32(0); }
F(DiscardVirtualMemory) { return vm_discard(arg(c, 0), arg(c, 1)); }
F(OfferVirtualMemory) { return vm_offer(arg(c, 0), arg(c, 1), U32(2)); }
F(ReclaimVirtualMemory) { return vm_reclaim(arg(c, 0), arg(c, 1)); }
F(FlushProcessWriteBuffers) { atomic_thread_fence(memory_order_seq_cst); if (syscall(SYS_membarrier, 1, 0)) atomic_thread_fence(memory_order_seq_cst); return 0; } // MEMBARRIER_CMD_GLOBAL: mọi luồng đều thấy các ghi trước đó
AW(GetCompressedFileSize) { STR(p, 0); char h[PMAX]; struct stat st; if (!host_of(c, p, h)) return BAD32; if (stat(h, &st)) return failv(c, path_err(h), BAD32); FileMeta m; meta_read(h, -1, &st, &m); const u64 size = m.attr & FA_SPARSE ? (u64)st.st_blocks * 512 : (u64)st.st_size; if (P(u32, 1)) *P(u32, 1) = (u32)(size >> 32); set_err(c, 0); return (u32)size; }
F(ReOpenFile) { // mở lại cùng tệp với quyền khác
    File *f = file_get(c, arg(c, 0), 0); char p[PMAX]; if (!f) return BAD_HANDLE;
    if (f->host) path_win(f->host, p, sizeof p); else *p = 0;
    obj_put(&f->o); return file_open(c, p, U32(1), U32(2), 3, U32(3));
}
AW(GetVolumeNameForVolumeMountPoint) { STR(p, 0); const char *id = drive_volume(drive_of(p)); if (!id || !is_sep(p[strlen(p) - 1])) return fail(c, E_NAME); char t[64]; snprintf(t, sizeof t, "%s\\", id); if (U32(2) < strlen(t) + 1) return fail(c, E_TOOLONG); str_out(P(void, 1), U32(2), t, w); return 1; }
AW(GetBinaryType) { STR(p, 0); char h[PMAX]; if (!host_of(c, p, h)) return 0; int fd = open(h, O_RDONLY | O_CLOEXEC | O_NONBLOCK); if (fd < 0) return fail(c, path_err(h)); u8 dos[64], pe[26]; u32 at = 0;
    bool ok = image_file(fd) && pread(fd, dos, 64, 0) == 64 && (memcpy(&at, dos + 60, 4), pread(fd, pe, 26, at) == 26) && !(pe[23] & 0x20); close(fd); // bit 0x2000: DLL
    if (!ok) return fail(c, 193);
    *P(u32, 1) = pe[24] == 0x0b && pe[25] == 2 ? 6 : 0; return 1; }
F(GetProcessIoCounters) { memset(P(void, 1), 0, 48); return 1; }
F(QueryProcessCycleTime) { struct rusage r; getrusage(RUSAGE_SELF, &r); *P(u64, 1) = ((u64)(r.ru_utime.tv_sec + r.ru_stime.tv_sec) * 1000000 + (u64)(r.ru_utime.tv_usec + r.ru_stime.tv_usec)) * VG_CPU_MHZ; return 1; }
F(GetProcessGroupAffinity) { u16 *n = P(u16, 1); if (*n < 1) { *n = 1; return fail(c, E_SMALLBUF); } *n = 1; *P(u16, 2) = 0; return 1; }
F(GetProcessInformation) { return fail(c, E_PARAM); }
F(GetSystemCpuSetInformation) { // 32 byte mỗi nhân, mã bắt đầu từ 256. Trả lỗi ở đây thì game tưởng máy có một nhân và dồn mọi việc vào một luồng
    const u32 n = (u32)cpu_count(), need = n * 32; u8 *o = P(u8, 0);
    if (P(u32, 2)) *P(u32, 2) = need;
    if (!o || U32(1) < need) return fail(c, E_SMALLBUF);
    memset(o, 0, need);
    for (u32 i = 0; i < n; i++, o += 32) { *(u32 *)o = 32; *(u32 *)(o + 8) = 256 + i; o[14] = o[15] = (u8)i; } // khớp GetLogicalProcessorInformation: mỗi nhân một luồng, chung bộ đệm L3 và nút NUMA 0
    return 1;
}
F(GetProcessDefaultCpuSets) { if (P(u32, 3)) *P(u32, 3) = 0; return 1; }
F(SetProcessDefaultCpuSets) { return 1; }
static void bare_free(Obj *o) { free(o); }
static u64 bare_object(void) { Obj *o = calloc(1, sizeof *o); obj_init(o, OBJ_OTHER, bare_free); return handle_new(o); }
#include "nt_actctx.inc"
typedef struct { Obj o; _Atomic u32 n[4]; } PowerReq;     // đếm từng loại: màn hình, hệ thống, vắng người, chạy nền
F(PowerCreateRequest) { PowerReq *q = calloc(1, sizeof *q); obj_init(&q->o, OBJ_OTHER, bare_free); u64 h = handle_new(&q->o); if (!h) obj_put(&q->o); return h ? h : failv(c, E_MEMORY, BAD_HANDLE); }
static u64 power_request(Cpu *c, bool set) {
    PowerReq *q = (PowerReq *)handle_get(arg(c, 0), OBJ_OTHER); u32 k = U32(1), v; bool ok = q && q->o.destroy == bare_free && k < 4;
    if (!q) return 0;
    if (!ok) { obj_put(&q->o); return fail(c, E_PARAM); }
    if (set) atomic_fetch_add(&q->n[k], 1);
    else { v = atomic_load(&q->n[k]); while (v && !atomic_compare_exchange_weak(&q->n[k], &v, v - 1)) {} ok = v != 0; }
    obj_put(&q->o); return ok ? 1 : fail(c, E_NOTSUPPORTED);
}
F(PowerSetRequest) { return power_request(c, true); }
F(PowerClearRequest) { return power_request(c, false); }
F(UnregisterApplicationRestart) { return 0; }
F(RegisterApplicationRecoveryCallback) { return 0; }
F(WerSetFlags) { return 0; }
F(WerGetFlags) { *P(u32, 1) = 0; return 0; }
F(WerRegisterMemoryBlock) { return 0; }
F(WerRegisterFile) { return 0; }
F(WerRegisterRuntimeExceptionModule) { return 0; }
F(AppPolicyGetProcessTerminationMethod) { *P(u32, 1) = 0; return 0; }
F(AppPolicyGetThreadInitializationType) { *P(u32, 1) = 0; return 0; }
F(AppPolicyGetShowDeveloperDiagnostic) { *P(u32, 1) = 1; return 0; } // ShowUI
F(AppPolicyGetWindowingModel) { *P(u32, 1) = 2; return 0; }          // ClassicDesktop
static u64 no_masks(Cpu *c) { if (!P(u16, 3)) return fail(c, E_PARAM); *P(u16, 3) = 0; return 1; } // chưa đặt nhóm CPU nào
#define f_GetProcessDefaultCpuSetMasks no_masks
#define f_GetThreadSelectedCpuSetMasks no_masks
F(SetProcessDefaultCpuSetMasks) { return 1; }
#define f_SetThreadSelectedCpuSetMasks f_SetProcessDefaultCpuSetMasks
F(IsSystemResumeAutomatic) { return 0; }
F(GetDevicePowerState) {
    extern const DevOps nhan2_disk_ops __attribute__((weak));
    File *f = file_get(c, arg(c, 0), 0);
    if (!f) return fail(c, 6);
    // Only virtual disk and volume handles represent always-powered devices.
    bool disk = f->ops && f->ops == &nhan2_disk_ops && f->type == 1;
    obj_put(&f->o);
    if (!disk) return fail(c, 1);
    if (!P(u32, 1)) return fail(c, 87);
    *P(u32, 1) = 1;
    return 1;
}
AW(GetConsoleOriginalTitle) { u32 n = str_out(P(void, 0), U32(1), con_title, w); return n < U32(1) ? n : 0; }
F(GetConsoleDisplayMode) { *P(u32, 0) = 0; return 1; }
F(GetNumberOfConsoleMouseButtons) { *P(u32, 0) = 3; return 1; }
F(SetConsoleScreenBufferInfoEx) { return con_tty(c, arg(c, 0)) >= 0; }
F(CreateConsoleScreenBuffer) { return failv(c, E_NOTSUPPORTED, BAD_HANDLE); }
AW(ScrollConsoleScreenBuffer) { return con_tty(c, arg(c, 0)) >= 0; }
AW(WriteConsoleInput) { *P(u32, 3) = 0; return fail(c, E_NOTSUPPORTED); }
AW(ReadConsoleOutput) { return fail(c, E_NOTSUPPORTED); }
AW(ReadConsoleOutputCharacter) { *P(u32, 4) = 0; return fail(c, E_NOTSUPPORTED); }
F(WriteConsoleOutputAttribute) { if (con_tty(c, arg(c, 0)) < 0) return 0; if (P(u32, 4)) *P(u32, 4) = U32(2); return 1; }
AW(WriteConsoleOutputCharacter) {
    int fd = con_tty(c, arg(c, 0)); u32 n = U32(2), at = U32(3); if (fd < 0) return 0;
    char *s = w ? w2a_dup(P(u16, 1), n) : strndup(P(char, 1), n); dprintf(fd, "\0337\033[%u;%uH%s\0338", (at >> 16) + 1, (at & 0xffff) + 1, s); free(s);
    if (P(u32, 4)) *P(u32, 4) = n;
    return 1;
}
AW(WriteConsoleOutput) { // CHAR_INFO 4 byte: chữ rồi màu. Chỉ vẽ chữ
    int fd = con_tty(c, arg(c, 0)); const u16 *cell = P(u16, 1); i16 bw = (i16)U32(2), *r = P(i16, 4), sx = (i16)U32(3), sy = (i16)(U32(3) >> 16); if (fd < 0) return 0;
    for (int y = r[1]; y <= r[3]; y++) {
        char o[2048]; size_t n = 0;
        for (int x = r[0]; x <= r[2] && n < sizeof o - 8; x++) { u16 u = cell[2 * ((y - r[1] + sy) * bw + x - r[0] + sx)]; if (!w) u &= 0xff; if (u < 32) u = ' '; n += w2a(&u, 1, o + n, 5); }
        o[n] = 0; dprintf(fd, "\033[%d;%dH%s", y + 1, r[0] + 1, o);
    }
    return 1;
}
static u64 enum_formats(Cpu *c, bool date, bool named, bool w, int n, u64 a1, u64 a2) { // mẫu mặc định của ngôn ngữ đó
    const NlsLoc *l = loc_of(c, 1, named); u32 fl = U32(2); if (!arg(c, 0) || !l) return fail(c, E_PARAM);
    call_string(c, arg(c, 0), LOC(l, date ? fl & 2 ? 0x20 : fl & 8 ? 0x1006 : 0x1F : fl & 2 ? 0x79 : 0x1003), w, n, a1, a2); return 1;
}
AW(EnumDateFormats) { return enum_formats(c, true, false, w, 1, 0, 0); }
AW(EnumTimeFormats) { return enum_formats(c, false, false, w, 1, 0, 0); }
AW(EnumUILanguages) { call_string(c, arg(c, 0), U32(1) & 4 ? "0409" : "en-US", w, 2, arg(c, 2), 0); return 1; }
F(GetNLSVersion) { u32 *o = P(u32, 2); if (o[0] < 12) return fail(c, E_SMALLBUF); o[1] = 0x60305; o[2] = 0x60305; return 1; }
F(GetNLSVersionEx) { u32 *o = P(u32, 2); if (o[0] < 12) return fail(c, E_SMALLBUF); memset(o + 1, 0, o[0] - 4); o[1] = 0x60305; o[2] = 0x60305; return 1; }
F(IsNLSDefinedString) { return 1; }
F(GetUserDefaultGeoName) { return nls_out(c, P(void, 0), I32(1), "US", true); }
F(FindNLSString) { const NlsLoc *l = loc_of(c, 0, false); return l ? find_nls(c, sort_of(l), P(i32, 6)) : failv(c, E_PARAM, BAD32); }
F(FindNLSStringEx) { const NlsLoc *l = loc_of(c, 0, true); return l ? find_nls(c, sort_of(l), P(i32, 6)) : failv(c, E_PARAM, BAD32); }

// Atom: chuỗi có số, từ 0xC000
static struct { char *s; int refs; } atoms[1024];
MUTEX(atom_mu);
static u32 atom_do(Cpu *c, int i, bool w, bool add) {
    if (arg(c, i) < 0x10000) return U32(i) < 0xC000 ? U32(i) : 0;
    STR(s, i); u32 r = 0; int spare = -1; if (*s == '#') return (u32)atoi(s + 1);
    LOCK(atom_mu);
    for (int k = 0; k < 1024 && !r; k++) if (!atoms[k].refs) { if (spare < 0) spare = k; } else if (!cmpi(atoms[k].s, s)) { atoms[k].refs += add; r = 0xC000 + (u32)k; }
    if (!r && add && spare >= 0) { free(atoms[spare].s); atoms[spare].s = strdup(s); atoms[spare].refs = 1; r = 0xC000 + (u32)spare; }
    UNLOCK(atom_mu);
    return r ? r : (u32)fail(c, E_NOFILE);
}
AW(GlobalAddAtom) { return atom_do(c, 0, w, true); }
AW(GlobalFindAtom) { return atom_do(c, 0, w, false); }
AW(AddAtom) { return atom_do(c, 0, w, true); }
AW(FindAtom) { return atom_do(c, 0, w, false); }
F(GlobalDeleteAtom) { u32 k = (U32(0) & 0xffff) - 0xC000; if (k < 1024) { LOCK(atom_mu); if (atoms[k].refs) atoms[k].refs--; UNLOCK(atom_mu); } return 0; }
#define f_DeleteAtom f_GlobalDeleteAtom
AW(GlobalGetAtomName) { u32 a = U32(0) & 0xffff, k = a - 0xC000; char t[300]; if (a < 0xC000) snprintf(t, sizeof t, "#%u", a); else { LOCK(atom_mu); bool ok = k < 1024 && atoms[k].refs; if (ok) snprintf(t, sizeof t, "%s", atoms[k].s); UNLOCK(atom_mu); if (!ok) return fail(c, E_HANDLE); } u32 r = str_out(P(void, 1), U32(2), t, w); return r < U32(2) ? r : fail(c, E_SMALLBUF); }
AW(GetAtomName) { return x_GlobalGetAtomName(c, w); }

// Tệp kiểu Windows 16 bit
static u64 lopen(Cpu *c, const char *p, u32 mode) { u64 h = file_open(c, p, (mode & 3) == 0 ? 0x80000000u : (mode & 3) == 1 ? 0x40000000u : 0xC0000000u, (mode >> 4 & 7) == 1 ? 0 : (mode >> 4 & 7) == 2 ? 1 : (mode >> 4 & 7) == 3 ? 2 : 3, 3, 0); return (u32)h; }
F(_lopen) { return lopen(c, P(char, 0), U32(1)); }
F(_lcreat) { return (u32)file_open(c, P(char, 0), 0xC0000000u, 3, 2, U32(1) & 1); }
F(_lclose) { return handle_close(U32(0)) ? 0 : BAD32; }
F(_lread) { u32 n = 0; return file_rw(c, U32(0), P(void, 1), U32(2), &n, NULL, false) ? n : BAD32; }
F(_lwrite) { u32 n = 0; if (!U32(2)) { File *f = file_get(c, U32(0), A_WRITE); if (!f) return BAD32; int r = ftruncate(f->fd, lseek(f->fd, 0, SEEK_CUR)); obj_put(&f->o); return r ? BAD32 : 0; } return file_rw(c, U32(0), P(void, 1), U32(2), &n, NULL, true) ? n : BAD32; }
F(_llseek) { i64 r = file_seek(c, U32(0), I32(1), U32(2)); return r < 0 ? BAD32 : (u32)r; }
#define f__hread f__lread
#define f__hwrite f__lwrite
F(OpenFile) {
    const char *p = P(char, 0); u8 *o = P(u8, 1); u32 st = U32(2); char f[PMAX]; u64 h;
    memset(o, 0, 136); o[0] = 136; o[1] = 1; if (path_full(p, f, sizeof f)) snprintf((char *)o + 8, 128, "%s", f);
    if (st & 0x200) { char t[PMAX]; if (host_of(c, p, t) && !host_unlink(t)) return 1; return BAD32; } // OF_DELETE
    h = st & 0x1000 ? (u32)file_open(c, p, 0xC0000000u, 3, 2, 0) : lopen(c, p, st);
    if (h == BAD32) *(u16 *)(o + 2) = (u16)get_err(c); else if (st & 0x4000) handle_close(h); // OF_EXIST: chỉ hỏi có hay không
    return h;
}

// Ảnh chụp hệ thống: chỉ thấy tiến trình này, module của nó và luồng đang gọi
typedef struct { Obj o; u32 flags; int p, m, t, pn, tn, mn; WinProc *procs; u32 *threads; ModView *mods; } Snap; // chụp lúc tạo, như Windows
static void snap_free(Obj *o) { Snap *s = (Snap *)o; free(s->procs); free(s->threads); free(s->mods); free(s); }
F(CreateToolhelp32Snapshot) {
    u32 fl = U32(0), pid = U32(1);
    if (fl & 0x18 && pid && pid != (u32)getpid()) return failv(c, proc_exists && !proc_exists(pid) ? E_PARAM : 299, BAD_HANDLE); // module của tiến trình khác: không đọc được
    Snap *s = calloc(1, sizeof *s); obj_init(&s->o, OBJ_OTHER, snap_free); s->flags = fl;
    if (fl & 2) { s->procs = calloc(256, sizeof *s->procs); s->pn = s->procs ? proc_list(s->procs, 255) : 0; }
    if (fl & 4) { s->threads = calloc(1024, 4); s->tn = s->threads ? thread_ids(s->threads, 1024) : 0; }
    if (fl & 0x18) s->mn = ldr_views(&s->mods);
    return handle_new(&s->o);
}
static Snap *snap_get(Cpu *c) { Snap *s = (Snap *)handle_get(arg(c, 0), OBJ_OTHER); if (s && s->o.destroy != snap_free) { obj_put(&s->o); set_err(c, E_HANDLE); return NULL; } return s; }
static u64 snap_process(Cpu *c, bool first, bool w) { // dòng đầu là explorer.exe, mẹ của chương trình mở từ ngoài
    Snap *s = snap_get(c); u8 *o = P(u8, 1); if (!s) return 0;
    if (*(u32 *)o < (w ? 556u : 296u)) { obj_put(&s->o); return fail(c, 24); }
    if (first) s->p = 0;
    int i = s->flags & 2 ? s->p++ : 1 << 30; WinProc *q = i && i <= s->pn ? &s->procs[i - 1] : NULL;
    if (i > s->pn) { obj_put(&s->o); return fail(c, E_NOMOREFILES); }
    memset(o + 4, 0, w ? 564 : 300); *(u32 *)(o + 8) = q ? q->pid : 4; *(u32 *)(o + 28) = 1; *(u32 *)(o + 32) = !q ? 0 : q->parent ? q->parent : 4; *(i32 *)(o + 36) = 8;
    const char *n = q ? strrchr(q->path, '\\') : NULL;
    str_out(o + 44, 260, q ? n ? n + 1 : q->path : "explorer.exe", w); obj_put(&s->o); return 1;
}
F(Process32First) { return snap_process(c, true, false); }
F(Process32Next) { return snap_process(c, false, false); }
F(Process32FirstW) { return snap_process(c, true, true); }
F(Process32NextW) { return snap_process(c, false, true); }
static u64 snap_module(Cpu *c, bool first, bool w) {
    Snap *s = snap_get(c); u8 *o = P(u8, 1); if (!s) return 0;
    if (*(u32 *)o < (w ? 1080u : 568u)) { obj_put(&s->o); return fail(c, 24); } // ERROR_BAD_LENGTH
    if (first) s->m = 0;
    const ModView *m = s->m < s->mn ? &s->mods[s->m++] : NULL;
    if (!m) { obj_put(&s->o); return fail(c, E_NOMOREFILES); }
    memset(o + 4, 0, w ? 1076 : 564); *(u32 *)(o + 4) = 1; *(u32 *)(o + 8) = (u32)getpid(); *(u32 *)(o + 12) = *(u32 *)(o + 16) = m->refs; *(u64 *)(o + 24) = *(u64 *)(o + 40) = m->base; *(u32 *)(o + 32) = (u32)m->size;
    const char *base = strrchr(m->path, '\\');
    str_out(o + 48, 256, base ? base + 1 : m->path, w); str_out(o + 48 + (w ? 512 : 256), 260, m->path, w); obj_put(&s->o); return 1;
}
F(Module32First) { return snap_module(c, true, false); }
F(Module32Next) { return snap_module(c, false, false); }
F(Module32FirstW) { return snap_module(c, true, true); }
F(Module32NextW) { return snap_module(c, false, true); }
static u64 snap_thread(Cpu *c, bool first) {
    Snap *s = snap_get(c); u32 *o = P(u32, 1); if (!s) return 0;
    if (first) s->t = 0;
    int i = s->t++; u32 id = i < s->tn ? s->threads[i] : 0; obj_put(&s->o);
    if (!id) return fail(c, E_NOMOREFILES);
    o[1] = 0; o[2] = id; o[3] = (u32)getpid(); o[4] = 8; o[5] = o[6] = 0; return 1;
}
F(Thread32First) { return snap_thread(c, true); }
F(Thread32Next) { return snap_thread(c, false); }

// ======== shlwapi: phần thêm ========

AW(PathGetArgs) { STR(p, 0); if (!p) return 0; bool q = false; size_t i = 0; for (; p[i]; i++) { if (p[i] == '"') q = !q; else if (p[i] == ' ' && !q) { i++; break; } } return str_at(c, 0, i, p, w); }
AW(PathIsDirectoryEmpty) { STR(p, 0); char h[PMAX]; int n; if (!p || !path_host(p, h, sizeof h)) return 0; char **v = dir_list(h, "*", false, &n); if (!v) return 0; names_free(v, n); return !n; }
AW(PathIsFileSpec) { STR(p, 0); return p && !strpbrk(p, "\\:"); }
AW(PathRemoveBlanks) { STR(p, 0); char t[PMAX]; if (!p) return 0; snprintf(t, sizeof t, "%s", p); put_back(c, 0, trim(t), w); return 0; }
AW(PathRelativePathTo) {
    STR(a, 1); STR(b, 3); char f[PMAX], o[PMAX * 2] = ""; size_t cut = 0, i = 0; if (!a || !b) return 0;
    snprintf(f, sizeof f, "%s", a); if (!(U32(2) & 0x10)) { char *s = strrchr(f, '\\'); if (s) *s = 0; }
    for (;; i++) { bool ea = !f[i] || f[i] == '\\', eb = !b[i] || b[i] == '\\'; if (ea && eb) cut = i; if (!f[i] || !b[i] || (f[i] | 32) != (b[i] | 32)) break; }
    if (!cut) return 0;
    if (!b[cut] && !f[cut]) while (cut > 3 && b[--cut] != '\\') {} // hai đường trùng nhau: vẫn phải gọi được tên đích
    size_t n = 0; for (const char *s = f + cut; *s; s++) if (*s == '\\' && s[1]) n += (size_t)snprintf(o + n, sizeof o - n, n ? "\\.." : "..");
    const char *rest = b + cut; if (*rest == '\\') rest++;
    snprintf(o + n, sizeof o - n, "%s%s", n ? "\\" : ".\\", rest); put_back(c, 0, o, w); return 1;
}
static u64 byte_size(u64 v, void *o, u32 cap, bool w) { static const char *const u[] = { "KB", "MB", "GB", "TB", "PB", "EB" }; char t[40]; double d = (double)v; int i = -1; while (d >= (i < 0 ? 1024 : 1000) && i < 5) { d /= 1024; i++; } if (i >= 0) { double k = d < 10 ? 100 : d < 100 ? 10 : 1; d = floor(d * k) / k; /* cắt bớt chứ không làm tròn */ } if (i < 0) snprintf(t, sizeof t, "%llu bytes", (unsigned long long)v); else snprintf(t, sizeof t, d < 10 ? "%.2f %s" : d < 100 ? "%.1f %s" : "%.0f %s", d, u[i]); str_out(o, cap, t, w); return (u64)o; }
F(StrFormatByteSizeA) { return byte_size(U32(0), P(void, 1), U32(2), false); }
F(StrFormatByteSizeW) { return byte_size(arg(c, 0), P(void, 1), U32(2), true); }
F(StrFormatByteSize64A) { return byte_size(arg(c, 0), P(void, 1), U32(2), false); }
F(StrCpyW) { return f_lstrcpyW(c); }
F(StrCatW) { return f_lstrcatW(c); }
F(StrCpyNW) { return f_lstrcpynW(c); }
AW(StrTrim) { STR(s, 0); STR(set, 1); char t[PMAX]; if (!s || !set) return 0; size_t a = strspn(s, set), n = strlen(s); while (n > a && strchr(set, s[n - 1])) n--; if (n - a == strlen(s)) return 0; snprintf(t, sizeof t, "%.*s", (int)(n - a), s + a); str_out(P(void, 0), PMAX, t, w); return 1; }

// ======== shell32: phần thêm ========

AW(Shell_NotifyIcon) { return ban_notify_icon(U32(0), P(void,1), w); }
// Common filesystem picker. A restricted shell namespace and callback-driven
// dialogs need their own navigation policy and may not fall back to C:\.
static u64 pidl_new(const char *path);
u64 gui_pick_folder(void *ofn);
AW(SHBrowseForFolder) {
    typedef struct { u64 hwnd, root, display, title; u32 flags, pad; u64 cb, param; i32 image; } Browse;
    Browse *b=P(Browse,0);
    if (!b || b->root || b->cb || (b->flags & (0x1000|0x2000))) return 0;
    u64 ofn[19]={152,b->hwnd};
    u16 out[1024]={0}, title[512]={0};
    if (b->title && !w) a2w((const char *)b->title,-1,title,512);
    ofn[6]=(u64)out; ofn[7]=1024;
    ofn[11]=w ? b->title : (u64)title;
    if (!gui_pick_folder(ofn)) return 0;
    char path[PMAX];
    if (w2a(out,-1,path,sizeof path)<=0) return 0;
    const char *leaf=strrchr(path,'\\');
    if (b->display) str_out((void *)b->display,260,leaf && leaf[1] ? leaf+1 : path,w);
    b->image=0;
    return pidl_new(path);
}
F(SHOpenFolderAndSelectItems) { return 0x80004005; }
F(SHAppBarMessage) { return 0; }
F(SHGetStockIconInfo) { return 0x80004005; }

// ======== ntdll: phần thêm ========

static u64 nt_rw(Cpu *c, bool wr) {
    u64 *io = P(u64, 4), *at = P(u64, 7); u32 n = U32(6), got = 0, old = get_err(c), st = 0; Ov ov = { 0 };
    { u32 r; if (dev_nt_rw(c, wr, &r)) return r; }
    ov.event = 1; // ov chỉ sống trong hàm này: không báo nó vào cổng
    if (at && *at < ~0ull - 1) { ov.off = (u32)*at; ov.off_hi = (u32)(*at >> 32); } else at = NULL;
    if (!file_rw(c, arg(c, 0), P(void, 5), n, &got, at ? &ov : NULL, wr)) st = get_err(c) == E_PENDING && at ? ov.internal : to_status(get_err(c));
    else if (!wr && n && !got) st = 0xC0000011;
    set_err(c, old); io[0] = st; io[1] = got;
    if (arg(c, 1)) signal_handle(arg(c, 1));
    if (arg(c, 3)) { File *f = (File *)handle_get(arg(c, 0), OBJ_FILE); if (f && f->port && f->type == FT_DISK && (!st || st == 0xC0000011u)) port_post(f->port, f->key, arg(c, 3), got, st); if (f) obj_put(&f->o); set_err(c, old); }
    return st;
}
F(NtReadFile) { return nt_rw(c, false); }
F(NtWriteFile) { return nt_rw(c, true); }
// tên kiểu NT -> tên Win32: "\\??\\X", "\\DosDevices\\X" và "\\Device\\X" thành "\\\\.\\..." khi X không phải đường dẫn trên ổ đĩa
static void nt_name(char *p, size_t cap) {
    static const char *const dos[] = { "\\??\\", "\\DosDevices\\", "\\GLOBAL??\\", "\\??\\GLOBALROOT\\" }; char t[PMAX * 2];
    snprintf(t, sizeof t, "%s", p);
    if (!strncasecmp(t, dos[3], strlen(dos[3]))) memmove(t, t + strlen(dos[3]) - 1, strlen(t) - strlen(dos[3]) + 2);
    if (!strncasecmp(t, "\\Device\\", 8)) {
        if (!strncasecmp(t, "\\Device\\HarddiskVolume", 22) && (t[22] == '1' || t[22] == '2') && t[23] == '\\') snprintf(p, cap, "\\??\\%c:%s", t[22] == '1' ? 'C' : 'Z', t + 23); else snprintf(p, cap, "\\\\.\\GLOBALROOT%s", t);
        return;
    }
    for (int i = 0; i < 3; i++) if (!strncasecmp(t, dos[i], strlen(dos[i]))) { const char *n = t + strlen(dos[i]); snprintf(p, cap, "%s%s", n[0] && n[1] == ':' && n[2] ? "\\??\\" : strchr(n, '#') || !strncasecmp(n, "Volume{", 7) ? "\\\\?\\" : "\\\\.\\", n); return; }
}
static u64 nt_open(Cpu *c, u32 share, u32 disp, u32 opt, u32 attr) {
    static const u8 map[6] = { 2, 3, 1, 4, 5, 2 }; const u64 *oa = P(u64, 2); u64 *io = P(u64, 3); UStr *name = (UStr *)oa[2]; char p[PMAX * 2] = ""; u32 old = get_err(c), access = U32(1);
    if (disp > 5) return ST_PARAM;
    if (oa[1]) { File *f = file_get(c, oa[1], 0); if (!f) { set_err(c, old); return ST_HANDLE; } path_win(f->host ? f->host : "/", p, sizeof p - 1); obj_put(&f->o); if (name->len) strcat(p, "\\"); }
    size_t k = strlen(p); w2a((u16 *)name->buf, name->len / 2, p + k, sizeof p - k);
    if (!k) nt_name(p, sizeof p);
    if (opt & 1 && (disp == 2 || disp == 3)) { char h[PMAX]; if (path_host(p, h, sizeof h) && mkdir(h, 0777) && (disp == 2 || errno != EEXIST)) { u32 e = path_err(h); return to_status(e); } disp = 1; } // FILE_DIRECTORY_FILE
    u64 h = file_open(c, p, access, share, map[disp], (attr & 0xffff) | 0x02000000 | (opt & 0x1000 ? 0x04000000 : 0) | (opt & 0x30 ? 0 : 0x40000000)); u32 e = get_err(c);
    set_err(c, old);
    if (h == BAD_HANDLE) return to_status(e);
    if (opt & 0x41) { struct stat st; File *f = (File *)handle_get(h, OBJ_FILE); if (!f || f->ops) { obj_put((Obj *)f); goto ok; } fstat(f->fd, &st); obj_put(&f->o); bool dir = S_ISDIR(st.st_mode); if (dir != !!(opt & 1)) { handle_close(h); return dir ? 0xC00000BA : 0xC0000103; } }
ok: *P(u64, 0) = h; io[0] = 0; io[1] = e == E_EXISTS || disp == 1 ? 1 : 2; return 0;
}
static bool nt_pipe_open(Cpu *c, u64 *out, u32 access, u32 opt, u64 *r); // nt_core_more.h
F(NtCreateFile) { u64 r; return nt_pipe_open(c, P(u64, 0), U32(1), U32(8), &r) ? r : nt_open(c, U32(6), U32(7), U32(8), U32(5)); }
F(NtOpenFile) { u64 r; return nt_pipe_open(c, P(u64, 0), U32(1), U32(5), &r) ? r : nt_open(c, U32(4), 1, U32(5), 0); }
// Lớp thông tin của tệp: Go và vài bộ cài gọi thẳng ntdll
F(NtQueryInformationFile) {
    u64 *io = P(u64, 1); u8 *b = P(u8, 2); u32 n = U32(3), k = U32(4), old = get_err(c); Look st;
    File *f = (File *)handle_get(arg(c, 0), OBJ_FILE);
    set_err(c, old);
    if (!f) return ST_HANDLE;
    static const u8 need[36] = { [4] = 40, [5] = 24, [6] = 8, [7] = 4, [8] = 4, [14] = 8, [16] = 4, [17] = 4, [35] = 8 };
    u32 r = k >= sizeof need || !need[k] ? ST_BADCLASS : n < need[k] ? ST_INFOLEN : !look_file(f, &st) ? ST_HANDLE : 0;
    if (!r) {
        memset(b, 0, need[k]);
        switch (k) {
        case 4: file_basic_info(b, &st); break;
        case 5: file_standard_info(b, &st, f); break;
        case 6: { u64 id = st.st.st_ino; memcpy(b, &id, sizeof id); break; }
        case 8: { u32 v = f->access; memcpy(b, &v, 4); break; }
        case 14: { off_t at = lseek(f->fd, 0, SEEK_CUR); u64 pos = at < 0 ? 0 : (u64)at; memcpy(b, &pos, sizeof pos); break; }
        case 16: { u32 v = 0x20; memcpy(b, &v, 4); break; } // FILE_SYNCHRONOUS_IO_NONALERT
        case 35: { u32 v = st.attr; memcpy(b, &v, 4); break; }
        default: break;
        }
        io[1] = need[k];
    }
    io[0] = r; obj_put(&f->o);
    return r;
}
F(NtSetInformationFile) {
    static const u8 map[21] = { [4] = 1, [10] = 4, [13] = 5, [19] = 6, [20] = 7 }; // lớp của NT -> lớp của SetFileInformationByHandle, cộng 1
    u64 *io = P(u64, 1); u32 k = U32(4);
    if (k == 14) { File *f = (File *)handle_get(arg(c, 0), OBJ_FILE); if (!f) return ST_HANDLE; lseek(f->fd, *P(i64, 2), SEEK_SET); obj_put(&f->o); io[0] = io[1] = 0; return 0; }
    if (k == 41 || k == 16) { io[0] = io[1] = 0; return 0; } // FileIoCompletionNotificationInformation, FileModeInformation
    if (k >= sizeof map || !map[k]) return ST_BADCLASS;
    u64 fn = api_address("kernel32", "SetFileInformationByHandle"), a[4] = { arg(c, 0), map[k] - 1u, arg(c, 2), U32(3) }; u32 old = get_err(c);
    bool ok = fn && (u32)guest_call(c, fn, 4, a);
    u32 r = ok ? 0 : to_status(get_err(c));
    set_err(c, old); io[0] = r; io[1] = 0;
    return r;
}
#define f_RtlGetNativeSystemInformation f_NtQuerySystemInformation

// ======== bảng xuất ========

#define R(d, n) { d, #n, f_##n, NULL },
#include "nt_core_ext.h"
F(checked_GetCurrencyFormatEx) {
    bool w = true; STR(value, 2);
    return number_valid(value) ? f_GetCurrencyFormatEx(c) : fail(c, E_PARAM);
}
#include "nt_core_dev.h"
#include "nt_core_shell.h"
#include "nt_core_more.h"
#define K(n) R("kernel32", n)
#define K2(n) K(n##A) K(n##W)
#define KB(n) R("kernelbase", n)
// Chọn hàm kiểm tra tại bảng xuất, giữ nguyên phần triển khai trong các tệp include.
#define f_GetCurrencyFormatEx f_checked_GetCurrencyFormatEx
#define f_RegOpenKeyExA f_checked_RegOpenKeyExA
#define f_RegOpenKeyExW f_checked_RegOpenKeyExW
#define f_RegCreateKeyExA f_checked_RegCreateKeyExA
#define f_RegCreateKeyExW f_checked_RegCreateKeyExW
#define f_RegOpenKeyTransactedA f_checked_RegOpenKeyTransactedA
#define f_RegOpenKeyTransactedW f_checked_RegOpenKeyTransactedW
#define f_RegCreateKeyTransactedA f_checked_RegCreateKeyTransactedA
#define f_RegCreateKeyTransactedW f_checked_RegCreateKeyTransactedW
#define f_RegOpenKeyA f_checked_RegOpenKeyA
#define f_RegOpenKeyW f_checked_RegOpenKeyW
#define f_RegCreateKeyA f_checked_RegCreateKeyA
#define f_RegCreateKeyW f_checked_RegCreateKeyW
#define f_RegSetKeyValueA f_checked_RegSetKeyValueA
#define f_RegSetKeyValueW f_checked_RegSetKeyValueW
#define f_RegDeleteKeyValueA f_checked_RegDeleteKeyValueA
#define f_RegDeleteKeyValueW f_checked_RegDeleteKeyValueW
#define f_RegQueryMultipleValuesA f_checked_RegQueryMultipleValuesA
#define f_RegQueryMultipleValuesW f_checked_RegQueryMultipleValuesW
#define f_RegSetValueExA f_checked_RegSetValueExA
#define f_RegSetValueExW f_checked_RegSetValueExW
#define f_RegDeleteValueA f_checked_RegDeleteValueA
#define f_RegDeleteValueW f_checked_RegDeleteValueW
#define f_RegOpenCurrentUser f_checked_RegOpenCurrentUser
#define f_RegOpenUserClassesRoot f_checked_RegOpenUserClassesRoot
#define f_RegCloseKey f_checked_RegCloseKey
#define f_RegQueryValueExA f_checked_RegQueryValueExA
#define f_RegQueryValueExW f_checked_RegQueryValueExW
#define f_RegEnumValueA f_checked_RegEnumValueA
#define f_RegEnumValueW f_checked_RegEnumValueW
#define f_RegEnumKeyA f_checked_RegEnumKeyA
#define f_RegEnumKeyW f_checked_RegEnumKeyW
#define f_RegEnumKeyExA f_checked_RegEnumKeyExA
#define f_RegEnumKeyExW f_checked_RegEnumKeyExW
#define f_RegQueryInfoKeyA f_checked_RegQueryInfoKeyA
#define f_RegQueryInfoKeyW f_checked_RegQueryInfoKeyW
#define f_RegNotifyChangeKeyValue f_checked_RegNotifyChangeKeyValue
#define V(n) R("advapi32", n)
#define V2(n) V(n##A) V(n##W)
#define U(n) R("secur32", n)
#define U2(n) U(n##A) U(n##W)
#define I(n) R("psapi", n)
#define I2(n) I(n##A) I(n##W)
#define KP(n) { "kernel32", "K32" #n, f_##n, NULL },
#define KP2(n) KP(n##A) KP(n##W)
#define N(n) R("ntdll", n)
#define B(n) R("bcrypt", n)
#define BP(n) R("bcryptprimitives", n)
#define L(n) R("shlwapi", n)
#define L2(n) L(n##A) L(n##W)
#define S(n) R("shell32", n)
#define S2(n) S(n##A) S(n##W)
#define E(n) R("version", n)
#define E2(n) E(n##A) E(n##W)
#define ZW(n) { "ntdll", "Zw" #n, f_Nt##n, NULL },
const Api api_core[] = {
    K(CloseHandle) K(DuplicateHandle) K(GetHandleInformation) K(SetHandleInformation) K(CompareObjectHandles) K(VirtualAlloc) K(VirtualAllocEx) K(VirtualAlloc2) { "kernel32", "VirtualAlloc2FromApp", f_VirtualAlloc2, NULL }, K(VirtualFree) K(VirtualFreeEx) K(VirtualProtect)
    K(VirtualProtectEx) K(VirtualQuery) K(VirtualQueryEx) K(VirtualLock) K(VirtualUnlock) K(PrefetchVirtualMemory) K(FlushInstructionCache) K(GetLargePageMinimum) K(GetWriteWatch) K(ResetWriteWatch)
    K(ReadProcessMemory) K(WriteProcessMemory) K(IsBadReadPtr) K(IsBadWritePtr) K(IsBadCodePtr) K(IsBadStringPtrA) K(IsBadStringPtrW) K(GetProcessHeap) K(GetProcessHeaps) K(HeapCreate) K(HeapDestroy)
    K(HeapAlloc) K(HeapReAlloc) K(HeapFree) K(HeapSize) K(HeapValidate) K(HeapCompact) K(HeapLock) K(HeapUnlock) K(HeapWalk) K(HeapSetInformation) K(HeapQueryInformation) K(GlobalAlloc)
    K(GlobalReAlloc) K(GlobalFree) K(GlobalSize) K(GlobalLock) K(GlobalUnlock) K(GlobalHandle) K(GlobalFlags) K(LocalAlloc) K(LocalReAlloc) K(LocalFree) K(LocalSize) K(LocalLock) K(LocalUnlock)
    K(LocalHandle) K(LocalFlags) K2(GetFullPathName) K2(GetLongPathName) K2(GetShortPathName) K2(GetCurrentDirectory) K2(SetCurrentDirectory) K2(CreateFile) K(CreateFile2) K(ReadFile) K(WriteFile)
    K(GetOverlappedResult) K(GetOverlappedResultEx) K(CancelIo) K(CancelIoEx) K(CancelSynchronousIo) K(CreateIoCompletionPort) K(PostQueuedCompletionStatus) K(GetQueuedCompletionStatus)
    K(GetQueuedCompletionStatusEx) K(SetFileCompletionNotificationModes) K(SetFilePointer) K(SetFilePointerEx) K(GetFileSize) K(GetFileSizeEx) K(GetFileType) K(FlushFileBuffers) K(SetEndOfFile)
    K(SetFileValidData) K(LockFile) K(UnlockFile) K(LockFileEx) K(UnlockFileEx) K(GetFileTime) K(SetFileTime) K(GetFileInformationByHandle) K2(FindFirstFile) K2(FindFirstFileEx) K2(FindNextFile)
    K(FindClose) K2(DeleteFile) K2(RemoveDirectory) K2(CreateDirectory) K2(CreateDirectoryEx) K2(MoveFile) K2(MoveFileEx)
    K2(MoveFileWithProgress) K2(CopyFile) K2(CopyFileEx) K2(ReplaceFile) K2(CreateHardLink) K2(CreateSymbolicLink) K2(GetFileAttributes) K2(GetFileAttributesEx) K2(SetFileAttributes)
    K(GetFileInformationByHandleEx) K(SetFileInformationByHandle) K2(GetFinalPathNameByHandle) K2(GetDriveType) K(GetLogicalDrives) K2(GetLogicalDriveStrings) K2(GetDiskFreeSpaceEx)
    K2(GetDiskFreeSpace) K2(GetVolumeInformation) K(GetVolumeInformationByHandleW) K2(GetVolumePathName) K2(SetVolumeLabel) K2(QueryDosDevice)
    K(DeviceIoControl) K2(CreateFileMapping) K(CreateFileMapping2) K(CreateFileMappingFromApp) K2(OpenFileMapping) K(MapViewOfFile) K(MapViewOfFileEx)
    K(MapViewOfFileFromApp) K(UnmapViewOfFile) K(UnmapViewOfFileEx) K(UnmapViewOfFile2) K(MapViewOfFile3) K(MapViewOfFile3FromApp) K(MapViewOfFileNuma2) K(FlushViewOfFile) K(GetStdHandle) K(SetStdHandle) K2(WriteConsole) K2(ReadConsole) K(GetConsoleMode)
    K(SetConsoleMode) K(GetConsoleScreenBufferInfo) K(GetConsoleScreenBufferInfoEx) K(GetLargestConsoleWindowSize) K(GetConsoleCursorInfo) K(SetConsoleCursorInfo) K(SetConsoleTextAttribute)
    K(SetConsoleCursorPosition) K2(FillConsoleOutputCharacter) K(FillConsoleOutputAttribute) K(GetNumberOfConsoleInputEvents) K2(ReadConsoleInput) K2(PeekConsoleInput) K(FlushConsoleInputBuffer)
    K(GetConsoleCP) K(GetConsoleOutputCP) K(SetConsoleCP) K(SetConsoleOutputCP) K2(SetConsoleTitle) K2(GetConsoleTitle)   K(AllocConsole)
    K(FreeConsole) K(AttachConsole) K(GetConsoleWindow) K(GetConsoleProcessList) K(SetConsoleScreenBufferSize) K(SetConsoleWindowInfo) K(SetConsoleActiveScreenBuffer) K(GetCurrentConsoleFontEx)
    K(SetCurrentConsoleFontEx) K2(OutputDebugString) K(GetSystemTimeAsFileTime) K(GetSystemTimePreciseAsFileTime) K(GetSystemTime) K(GetLocalTime) K(SetSystemTime) K(SetLocalTime)
    K(FileTimeToSystemTime) K(SystemTimeToFileTime) K(FileTimeToLocalFileTime) K(LocalFileTimeToFileTime) K(SystemTimeToTzSpecificLocalTime) K(TzSpecificLocalTimeToSystemTime) K(CompareFileTime)
    K(FileTimeToDosDateTime) K(DosDateTimeToFileTime) K(GetTimeZoneInformation) K(GetTimeZoneInformationForYear) K(GetDynamicTimeZoneInformation) K(QueryPerformanceCounter)
    K(QueryPerformanceFrequency) K(QueryInterruptTime) K(QueryUnbiasedInterruptTime) K(GetTickCount) K(GetTickCount64) K(GetSystemTimeAdjustment) K(GetSystemTimeAdjustmentPrecise) K2(GetDateFormat) K2(GetTimeFormat) K(GetDateFormatEx)
    K(GetTimeFormatEx) K2(GetEnvironmentVariable) K2(SetEnvironmentVariable) K(GetEnvironmentStrings) K(GetEnvironmentStringsA) K(GetEnvironmentStringsW) K2(FreeEnvironmentStrings)
    K2(ExpandEnvironmentStrings) K2(GetTempPath) K2(GetTempPath2) K2(GetTempFileName) K2(GetWindowsDirectory) K2(GetSystemWindowsDirectory) K2(GetSystemDirectory) K2(GetSystemWow64Directory)
    K2(GetComputerName) K2(GetComputerNameEx) K(ExitProcess) K(GetCurrentProcess) K(GetCurrentProcessId)
    K(GetStartupInfoA) K(GetStartupInfoW) K(GetCommandLineA) K(GetCommandLineW) K(IsDebuggerPresent) K(CheckRemoteDebuggerPresent) K(GetProcessHandleCount) K(GetProcessVersion) K(SetErrorMode)
    K(GetErrorMode) K(SetThreadErrorMode) K(GetThreadErrorMode) K(GetLastError) K(SetLastError) K(GetProcessTimes) K(GetSystemTimes) K(GetProcessAffinityMask) K(SetProcessAffinityMask)
    K(GetPriorityClass) K(SetPriorityClass) K(SetProcessPriorityBoost) K(GetProcessPriorityBoost) K(SetProcessWorkingSetSize) K(GetProcessWorkingSetSize) K(ProcessIdToSessionId)
    K(WTSGetActiveConsoleSessionId) K(SetProcessShutdownParameters) K(SetProcessInformation) K(GetProcessMitigationPolicy) K(SetProcessMitigationPolicy) K(SetProcessDEPPolicy) K(GetSystemDEPPolicy)
    K(RegisterApplicationRestart) K(SetThreadExecutionState) K(GetSystemPowerStatus) K(GetSystemInfo) K(GetNativeSystemInfo) K(GlobalMemoryStatusEx) K(GlobalMemoryStatus)
    K(GetPhysicallyInstalledSystemMemory) K(GetCurrentProcessorNumber) K(GetCurrentProcessorNumberEx) K(GetActiveProcessorCount) K(GetMaximumProcessorCount) K(GetActiveProcessorGroupCount)
    K(GetMaximumProcessorGroupCount) K(GetNumaHighestNodeNumber) K(GetNumaNodeProcessorMask) K(GetNumaProcessorNode) K(GetLogicalProcessorInformation) K(GetLogicalProcessorInformationEx)
    K(IsProcessorFeaturePresent) K(IsWow64Process) K(IsWow64Process2) K(Wow64DisableWow64FsRedirection) K(Wow64RevertWow64FsRedirection) K(Wow64EnableWow64FsRedirection) K(GetVersion) K2(GetVersionEx) K(VerSetConditionMask)
    K2(VerifyVersionInfo) K(GetProductInfo) K(GetCurrentPackageId) K(GetCurrentPackageFullName) K(GetCurrentPackageFamilyName) K2(GetFirmwareEnvironmentVariable) K(GetFirmwareType)
    K(GetSystemFirmwareTable) K(EnumSystemFirmwareTables) K(EncodePointer) K(DecodePointer) K(EncodeSystemPointer) K(DecodeSystemPointer) K(EncodeRemotePointer) K(DecodeRemotePointer)
    K(SetSearchPathMode) K(MulDiv) K(Beep) K2(SearchPath) K2(FormatMessage) K(MultiByteToWideChar) K(WideCharToMultiByte) K(GetACP)
    K(GetOEMCP) K(IsValidCodePage) K(GetCPInfo) K2(GetCPInfoEx) K(IsDBCSLeadByte) K(IsDBCSLeadByteEx) K(GetStringTypeW) K(GetStringTypeExW) K(GetStringTypeA) K(GetStringTypeExA) K(CompareStringW)
    K(CompareStringEx) K(CompareStringA) K(CompareStringOrdinal) K(FindStringOrdinal) K(LCMapStringW) K(LCMapStringEx) K(LCMapStringA) K(FoldStringW) K(IsNormalizedString) K(NormalizeString)
    K2(GetLocaleInfo) K(GetLocaleInfoEx) K2(SetLocaleInfo) K(GetUserDefaultLCID) K(GetUserDefaultLocaleName) K(LCIDToLocaleName) K(LocaleNameToLCID) K(ResolveLocaleName) K(IsValidLocale)
    K(IsValidLocaleName) K(ConvertDefaultLocale) K(SetThreadLocale) K(SetThreadUILanguage) K(GetUserGeoID) K2(EnumSystemLocales) K(EnumSystemLocalesEx) K2(EnumSystemCodePages)
    K(GetUserPreferredUILanguages) K(SetThreadPreferredUILanguages) K2(GetNumberFormat) K2(GetCurrencyFormat) K(GetNumberFormatEx) K2(GetCalendarInfo) K(lstrlenA) K(lstrlenW) K(lstrcpyA) K(lstrcpyW)
    K(lstrcatA) K(lstrcatW) K(lstrcpynA) K(lstrcpynW) K2(lstrcmp) K2(lstrcmpi) K2(GetPrivateProfileString) K2(GetPrivateProfileInt) K2(GetPrivateProfileSection) K2(GetPrivateProfileSectionNames)
    K2(WritePrivateProfileString) K2(GetProfileString) K2(GetProfileInt) K2(QueryFullProcessImageName) K(RtlZeroMemory) K(RtlFillMemory) K(RtlMoveMemory) K(RtlCopyMemory) K(RtlCompareMemory)
    K(GetSystemDefaultLCID) K(GetThreadLocale) K(GetUserDefaultLangID) K(GetSystemDefaultLangID) K(GetUserDefaultUILanguage) K(GetSystemDefaultUILanguage) K(GetThreadUILanguage)
    K(GetSystemDefaultLocaleName) K(GetSystemPreferredUILanguages) K(GetThreadPreferredUILanguages) K(GetProcessPreferredUILanguages) K(SetProcessPreferredUILanguages) K(VirtualAllocExNuma)
    K(MapViewOfFileExNuma) K(RestoreLastError) K(SetProcessWorkingSetSizeEx) K(IsValidUILanguage) K(AreFileApisANSI) K(SetFileApisToANSI) K(SetFileApisToOEM) K(SetHandleCount) K(DiscardVirtualMemory)
    K(OfferVirtualMemory) K(ReclaimVirtualMemory) K(FlushProcessWriteBuffers)   K2(GetCompressedFileSize) K(ReOpenFile)
    K2(GetVolumeNameForVolumeMountPoint) K2(GetBinaryType) K(GetProcessIoCounters) K(QueryProcessCycleTime) K(GetProcessGroupAffinity) K(GetProcessInformation) K(GetSystemCpuSetInformation)
    K(GetProcessDefaultCpuSets) K(SetProcessDefaultCpuSets)
    K2(CreateActCtx) K(ActivateActCtx) K(DeactivateActCtx) K(ReleaseActCtx) K(AddRefActCtx) K(GetCurrentActCtx) K(QueryActCtxW) K2(FindActCtxSectionString) K(PowerCreateRequest)
    K(PowerSetRequest) K(PowerClearRequest) K(UnregisterApplicationRestart) K(RegisterApplicationRecoveryCallback) K(WerSetFlags) K(WerGetFlags) K(WerRegisterMemoryBlock) K(WerRegisterFile)
    K(WerRegisterRuntimeExceptionModule) K(AppPolicyGetProcessTerminationMethod) K(AppPolicyGetThreadInitializationType) K(AppPolicyGetShowDeveloperDiagnostic) K(AppPolicyGetWindowingModel)
    KB(GetProcessDefaultCpuSetMasks) KB(SetProcessDefaultCpuSetMasks) KB(GetThreadSelectedCpuSetMasks) KB(SetThreadSelectedCpuSetMasks) KB(VirtualAllocFromApp)
    K(IsSystemResumeAutomatic) K(GetDevicePowerState) K2(GetConsoleOriginalTitle)
    K(GetConsoleDisplayMode) K(GetNumberOfConsoleMouseButtons) K(SetConsoleScreenBufferInfoEx) K(CreateConsoleScreenBuffer) K2(ScrollConsoleScreenBuffer) K2(WriteConsoleInput) K2(ReadConsoleOutput)
    K2(ReadConsoleOutputCharacter) K(WriteConsoleOutputAttribute) K2(WriteConsoleOutputCharacter) K2(WriteConsoleOutput) K2(EnumDateFormats) K2(EnumTimeFormats) K2(EnumUILanguages) K(GetNLSVersion)
    K(GetNLSVersionEx) K(IsNLSDefinedString) K(GetUserDefaultGeoName) K(GetCalendarInfoEx) K(FindNLSString) K(FindNLSStringEx) K2(GlobalAddAtom) K2(GlobalFindAtom) K2(AddAtom) K2(FindAtom)
    K(GlobalDeleteAtom) K(DeleteAtom) K2(GlobalGetAtomName) K2(GetAtomName) K(_lopen) K(_lcreat) K(_lclose) K(_lread) K(_lwrite) K(_llseek) K(_hread) K(_hwrite) K(OpenFile) K(CreateToolhelp32Snapshot)
    K(Process32First) K(Process32Next) K(Process32FirstW) K(Process32NextW) K(Module32First) K(Module32Next) K(Module32FirstW) K(Module32NextW) K(Thread32First) K(Thread32Next)
    V2(GetUserName)
   
    V(EnumDynamicTimeZoneInformation)
    V(SystemFunction036)
   
    V(ConvertSidToStringSidW)
   
   
    V2(RegisterEventSource) V(DeregisterEventSource) V2(ReportEvent) V(EventRegister) V(EventUnregister) V(EventWrite) V(EventWriteTransfer) V(EventSetInformation)
    V(EventEnabled) V(EventProviderEnabled) V(EventActivityIdControl)
    U2(GetUserNameEx)
    K(GetProcessMemoryInfo) K2(GetMappedFileName) K2(GetProcessImageFileName)
    I(GetProcessMemoryInfo) I(EnumProcessModules) I(EnumProcessModulesEx) I(EnumProcesses) I2(GetModuleBaseName) I2(GetModuleFileNameEx) I2(GetMappedFileName) I(GetModuleInformation)
    I2(GetProcessImageFileName) I(EmptyWorkingSet) I(GetPerformanceInfo)
    KP(GetProcessMemoryInfo) KP(EnumProcessModules) KP(EnumProcessModulesEx) KP(EnumProcesses) KP2(GetModuleBaseName) KP2(GetModuleFileNameEx) KP2(GetMappedFileName) KP(GetModuleInformation)
    KP2(GetProcessImageFileName) KP(EmptyWorkingSet) KP(GetPerformanceInfo)
    N(RtlGetVersion) N(RtlGetNtVersionNumbers) N(RtlVerifyVersionInfo) N(RtlEncodePointer) N(RtlDecodePointer) N(RtlNtStatusToDosError) N(RtlNtStatusToDosErrorNoTeb) N(RtlGetLastWin32Error)
    N(RtlSetLastWin32Error) N(RtlRestoreLastWin32Error) N(RtlSetLastWin32ErrorAndNtStatusFromNtStatus) N(RtlGetCurrentPeb) N(NtClose) N(NtQuerySystemInformation) N(NtQueryInformationProcess)
    N(NtSetInformationProcess) N(NtAllocateVirtualMemory) N(NtFreeVirtualMemory) N(NtProtectVirtualMemory) N(NtQueryVirtualMemory) N(NtFlushInstructionCache) N(NtQueryPerformanceCounter)
    N(NtQuerySystemTime) N(NtQueryTimerResolution) N(NtSetTimerResolution) N(RtlQueryPerformanceCounter) N(RtlQueryPerformanceFrequency) N(NtTerminateProcess) N(RtlExitUserProcess)
    N(RtlInitUnicodeString) N(RtlInitAnsiString) N(RtlAnsiStringToUnicodeString) N(RtlUnicodeStringToAnsiString) N(RtlFreeUnicodeString) N(RtlFreeAnsiString) N(RtlCompareUnicodeString)
    N(RtlEqualUnicodeString) N(RtlUpcaseUnicodeChar) N(RtlDowncaseUnicodeChar) N(RtlAllocateHeap) N(RtlFreeHeap) N(RtlReAllocateHeap) N(RtlSizeHeap) N(RtlValidateHeap) N(RtlZeroMemory)
    N(RtlFillMemory) N(RtlMoveMemory) N(RtlCopyMemory) N(RtlCompareMemory) N(RtlRandomEx) N(RtlRandom) N(RtlUniform) N(RtlTimeToSecondsSince1970) N(RtlSecondsSince1970ToTime)
    N(RtlFlushSecureMemoryCache) N(NtReadFile) N(NtWriteFile) N(NtCreateFile) N(NtOpenFile) N(NtQueryInformationFile) N(NtSetInformationFile) N(RtlGetNativeSystemInformation)
   
    BP(ProcessPrng)
    L2(PathFileExists) L2(PathIsDirectory) L2(PathFindFileName) L2(PathFindExtension) L2(PathCombine) L2(PathAppend) L2(PathCanonicalize) L2(PathRemoveFileSpec) L2(PathRemoveExtension)
    L2(PathRenameExtension) L2(PathAddExtension) L2(PathAddBackslash) L2(PathRemoveBackslash) L2(PathStripPath) L2(PathIsRelative) L2(PathIsRoot) L2(PathIsUNC) L2(PathMatchSpec) L2(PathQuoteSpaces)
    L2(PathUnquoteSpaces) L2(PathStripToRoot) L2(PathGetDriveNumber) L(StrStrW) L(StrStrIW) L(StrStrA) L(StrStrIA) L(StrChrW) L(StrChrA) L(StrRChrW) L2(StrCmpI) L(StrCmpW) L2(StrCmpN) L2(StrCmpNI)
    L(StrCmpLogicalW) L2(StrToInt) L2(StrToIntEx) L2(StrDup) L2(PathGetArgs) L2(PathIsDirectoryEmpty) L2(PathIsFileSpec) L2(PathRemoveBlanks) L2(PathRelativePathTo) L(StrFormatByteSizeA)
    L(StrFormatByteSizeW) L(StrFormatByteSize64A) L(StrCpyW) L(StrCatW) L(StrCpyNW) L2(StrTrim)
    S(StrStrW) S(StrStrIW) S(StrStrA) S(StrStrIA) S(StrChrW) S(StrChrA) S(StrRChrW) S2(StrCmpN) S2(StrCmpNI) S2(SHGetFolderPath) S2(SHGetSpecialFolderPath) S(SHGetKnownFolderPath)
    S2(SHCreateDirectoryEx) S(SHCreateDirectory) S(SHChangeNotify)
    S(CommandLineToArgvW) S2(Shell_NotifyIcon) S2(SHBrowseForFolder)
    S(SHOpenFolderAndSelectItems) S(SHAppBarMessage) S(SHGetStockIconInfo)
   
    E2(GetFileVersionInfoSize) E2(GetFileVersionInfoSizeEx) E2(GetFileVersionInfo) E2(GetFileVersionInfoEx) E2(VerQueryValue) E2(VerLanguageName)
    ZW(Close) ZW(QuerySystemInformation) ZW(QueryInformationProcess) ZW(SetInformationProcess) ZW(AllocateVirtualMemory) ZW(FreeVirtualMemory) ZW(ProtectVirtualMemory) ZW(QueryVirtualMemory)
    ZW(FlushInstructionCache) ZW(QueryPerformanceCounter) ZW(QuerySystemTime) ZW(QueryTimerResolution) ZW(SetTimerResolution) ZW(TerminateProcess) ZW(ReadFile) ZW(WriteFile) ZW(CreateFile)
    ZW(OpenFile)
    REG_TABLE
    CRYPT_TABLE
    SEC_TABLE
    AUTHZ_TABLE
    EXT_TABLE
    SHELL_TABLE
    MORE_TABLE
    { NULL, NULL, NULL, NULL }
};
