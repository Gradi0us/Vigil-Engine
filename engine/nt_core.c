// Phần lõi của Windows API: handle, bộ nhớ, tệp, đường dẫn, console, giờ, biến môi trường, NLS, registry, và các DLL nhỏ đi kèm.
#define _GNU_SOURCE
#include "nt_obj.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <malloc.h>
#include <sched.h>
#include <signal.h>
#include <stdarg.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/syscall.h>
#include <sys/sysinfo.h>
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
    fprintf(stderr, "[api %u] %s\n", self ? self->id : 0, b);
}

// ======== chữ ========

static i16 up_delta[65536], lo_delta[65536]; // chênh lệch tới chữ hoa, chữ thường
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
            if (b < low || b > high) break;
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
    case EPERM: case EACCES: case EROFS: case EISDIR: case ETXTBSY: return E_ACCESS;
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

typedef struct { Obj *o; u32 flags, next; } Slot; // next: ô trống kế tiếp, đếm từ 1
static Slot *slots; static u32 slot_cap, slot_free;
MUTEX(slot_mu);
Obj *(*pseudo_thread_obj)(void);
static void process_obj_keep(Obj *o) { atomic_store(&o->refcount, 1 << 30); }
Obj process_obj = { 1 << 30, OBJ_PROCESS, process_obj_keep };

void obj_put(Obj *o) { if (o && atomic_fetch_sub(&o->refcount, 1) == 1) o->destroy(o); }

u64 handle_new(Obj *o) {
    LOCK(slot_mu);
    if (!slot_free) {
        u32 n = slot_cap ? slot_cap * 2 : 256;
        Slot *s = realloc(slots, n * sizeof *s);
        if (!s) { UNLOCK(slot_mu); return 0; }
        for (u32 i = slot_cap; i < n; i++) s[i] = (Slot){ NULL, 0, i + 1 < n ? i + 2 : 0 };
        slot_free = slot_cap + 1; slots = s; slot_cap = n;
    }
    u32 i = slot_free - 1;
    slot_free = slots[i].next;
    slots[i] = (Slot){ o, 0, 0 };
    UNLOCK(slot_mu);
    return (u64)(i + 1) * 4;
}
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
bool handle_close(u64 h) {
    if (h == ~0ull || h == ~0ull - 1) return true;
    LOCK(slot_mu);
    Slot *s = slot_at(h); Obj *o = s ? s->o : NULL;
    if (o && !(s->flags & 2)) { *s = (Slot){ NULL, 0, slot_free }; slot_free = (u32)(h >> 2); }
    else if (o) { UNLOCK(slot_mu); return true; } // HANDLE_FLAG_PROTECT_FROM_CLOSE
    UNLOCK(slot_mu);
    if (!o) { if (self) set_err(&self->cpu, E_HANDLE); return false; }
    obj_put(o);
    return true;
}

// Tên đối tượng: không giữ lượt nào, nên khi refcount đã về 0 thì coi như không còn.
typedef struct Named { struct Named *next; Obj *o; void (*destroy)(Obj *); char name[]; } Named;
static Named *named;
MUTEX(named_mu);
static const char *bare_name(const char *n) { return !cmpin(n, "Local\\", 6) ? n + 6 : !cmpin(n, "Global\\", 7) ? n + 7 : n; }
static void named_destroy(Obj *o) {
    void (*d)(Obj *) = NULL;
    LOCK(named_mu);
    for (Named **p = &named; *p; p = &(*p)->next)
        if ((*p)->o == o) { Named *n = *p; d = n->destroy; *p = n->next; free(n); break; }
    UNLOCK(named_mu);
    if (d) d(o);
}
static Obj *named_find(const char *name) {
    name = bare_name(name);
    for (Named *n = named; n; n = n->next)
        if (!cmpi(n->name, name)) {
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

F(CloseHandle) { return handle_close(arg(c, 0)); }
F(DuplicateHandle) {
    u64 *out = P(u64, 3); u32 opt = U32(6);
    Obj *o = handle_get(arg(c, 1), OBJ_ANY);
    if (!o) return 0;
    u64 h = handle_new(o);
    if (!h) { obj_put(o); return fail(c, E_MEMORY); }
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
    LOCK(slot_mu); Slot *s = slot_at(arg(c, 0)); if (s) s->flags = (s->flags & ~U32(1)) | (U32(2) & U32(1)); UNLOCK(slot_mu);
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
typedef struct { u64 base, size; u32 alloc, type; u16 *pg; Obj *map; } Region;
static Region **regions; static int region_n, region_cap; // xếp theo base
MUTEX(vm_mu);
static u64 host_page(void) { static u64 p; if (!p) p = (u64)sysconf(_SC_PAGESIZE); return p; }

static int region_pos(u64 at) { // chỉ số vùng cuối cùng có base <= at, -1 nếu không có
    int a = 0, b = region_n;
    while (a < b) { int m = (a + b) / 2; if (regions[m]->base <= at) a = m + 1; else b = m; }
    return a - 1;
}
static Region *region_at(u64 at) { int i = region_pos(at); return i >= 0 && at - regions[i]->base < regions[i]->size ? regions[i] : NULL; }
static Region *region_add(u64 base, u64 size, u32 alloc, u32 type, u16 fill) {
    Region *r = calloc(1, sizeof *r); u64 n = size / PG;
    if (!r || !(r->pg = calloc(n, 2))) { free(r); return NULL; }
    r->base = base; r->size = size; r->alloc = alloc; r->type = type;
    if (fill) for (u64 i = 0; i < n; i++) r->pg[i] = fill;
    if (region_n == region_cap) regions = realloc(regions, (size_t)(region_cap = region_cap ? region_cap * 2 : 256) * sizeof *regions);
    int i = region_pos(base) + 1;
    memmove(regions + i + 1, regions + i, (size_t)(region_n++ - i) * sizeof *regions);
    regions[i] = r;
    return r;
}
static void region_del(Region *r) {
    int i = region_pos(r->base);
    memmove(regions + i, regions + i + 1, (size_t)(--region_n - i) * sizeof *regions);
    free(r->pg); free(r);
}

// Mã x86 không chạy thẳng trên máy nên không bao giờ cần PROT_EXEC
static int prot_host(u32 p) {
    if (p & PAGE_GUARD) return PROT_NONE;
    if (p & PG_HOST) return PROT_READ | PROT_WRITE;
    if (p & (PAGE_READWRITE | PAGE_WRITECOPY | 0x40 | 0x80)) return PROT_READ | PROT_WRITE;
    return p & (PAGE_READONLY | 0x10 | 0x20) ? PROT_READ : PROT_NONE;
}
static bool prot_valid(u32 p) { u32 b = p & 0xFF; return b && !(b & (b - 1)) && !(p & ~0x7FFu) && !((p & PAGE_GUARD) && b == PAGE_NOACCESS); }
// Đặt quyền thật cho các trang [first, first + n). Trang của máy có thể lớn hơn 4 KB: lấy hợp quyền của các trang con.
static bool region_apply(Region *r, u64 first, u64 n) {
    u64 hp = host_page(), k = hp / PG, a = first / k * k, end = (first + n + k - 1) / k * k, total = r->size / PG, run = a; int cur = -1; bool ok = true;
    for (u64 i = a; i <= end; i += k) {
        int p = -1;
        if (i < end) { p = 0; for (u64 j = i; j < i + k && j < total; j++) p |= prot_host(r->pg[j]); }
        if (p != cur) { if (cur >= 0 && mprotect((void *)(r->base + run * PG), (i - run) * PG, cur)) ok = false; run = i; cur = p; }
    }
    return ok;
}

// Giữ con trỏ dưới 47 bit như Windows: nhiều chương trình nhét dữ liệu vào các bit cao.
static u64 next_at = 0x200000000ull; // đang giữ vm_mu
static void *map_low(u64 size, int prot, int flags, int fd, i64 off) {
    u64 step = (size + GRAN - 1) & ~(GRAN - 1);
    for (int i = 0; i < 256; i++) {
        if (next_at + step > 0x7000000000ull) { if (step > 0x6000000000ull) break; next_at = 0x200000000ull; } // Android thường chỉ có 39 bit
        u64 at = next_at; next_at += step;
        void *p = mmap((void *)at, size, prot, flags | MAP_FIXED_NOREPLACE, fd, off);
        if (p == (void *)at) return p;
        if (p != MAP_FAILED) munmap(p, size);
        else if (errno != EEXIST && errno != EINVAL) return NULL;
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
    if (!at) return map_low(size, prot, flags, fd, off);
    void *p = mmap((void *)at, size, prot, flags | MAP_FIXED_NOREPLACE, fd, off);
    if (p == (void *)at) return p;
    if (p != MAP_FAILED) munmap(p, size);
    return NULL;
}
static u64 round_up(u64 v, u64 a) { return (v + a - 1) & ~(a - 1); }

void *vg_alloc(u64 at, u64 size, int host_prot) {
    size = round_up(size ? size : 1, PG);
    LOCK(vm_mu);
    void *p = at && region_at(at) ? NULL : map_at(at, size, host_prot, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (p && !region_add((u64)p, size, PAGE_READWRITE, MEM_PRIVATE, PG_HOST | PAGE_READWRITE)) { munmap(p, size); p = NULL; }
    UNLOCK(vm_mu);
    return p;
}
void vg_unalloc(void *p, u64 size) {
    LOCK(vm_mu);
    Region *r = region_at((u64)p);
    if (r && r->base == (u64)p) { size = r->size; region_del(r); }
    UNLOCK(vm_mu);
    munmap(p, round_up(size, host_page()));
}

// Quyền của một địa chỉ trong module, đọc từ bảng section
static u32 module_prot(Module *m, u64 at, u64 *left) {
    const u8 *b = (const u8 *)m->base; u64 rva = (at - m->base) & ~(PG - 1);
    const u8 *nt = b + *(const u32 *)(b + 0x3C), *s = nt + 24 + *(const u16 *)(nt + 20); int n = *(const u16 *)(nt + 6);
    if (left) *left = PG;
    for (int i = 0; i < n; i++, s += 40) {
        u32 size = *(const u32 *)(s + 8), va = *(const u32 *)(s + 12), raw = *(const u32 *)(s + 16), f = *(const u32 *)(s + 36);
        u64 end = round_up((u64)va + (size > raw ? size : raw), PG);
        if (rva < va || rva >= end) continue;
        if (left) *left = end - rva;
        return f >> 29 & 1 ? (f >> 31 ? 0x40 : 0x20) : f >> 31 ? PAGE_READWRITE : PAGE_READONLY;
    }
    return PAGE_READONLY;
}
static u32 page_prot(Region *r, u64 at) {
    u32 p = r->pg[(at - r->base) / PG];
    if (!(p & PG_HOST)) return p;
    Module *m = module_at(at);
    return m && !m->builtin ? module_prot(m, at, NULL) : PAGE_READWRITE;
}

// SIGSEGV ở trang canh: gỡ PAGE_GUARD rồi báo true để SEH ném STATUS_GUARD_PAGE_VIOLATION
bool vm_guard_hit(u64 at) {
    bool hit = false;
    LOCK(vm_mu);
    Region *r = region_at(at);
    if (r && (r->pg[(at - r->base) / PG] & PAGE_GUARD)) { u64 i = (at - r->base) / PG; r->pg[i] &= (u16)~PAGE_GUARD; region_apply(r, i, 1); hit = true; }
    UNLOCK(vm_mu);
    return hit;
}

static u32 vm_alloc(u64 *addr, u64 size, u32 type, u32 prot) { // trả về mã lỗi Windows
    u64 at = *addr;
    if (!size || !prot_valid(prot)) return E_PARAM;
    if (type & 0x1080000) return 0; // MEM_RESET, MEM_RESET_UNDO: chỉ là gợi ý
    if (type & 0x20000000) return E_NOPRIV; // trang lớn cần đặc quyền
    if (!(type & (MEM_COMMIT | MEM_RESERVE))) return E_PARAM;
    u32 err = 0;
    LOCK(vm_mu);
    if ((type & MEM_RESERVE) || !at) {
        u64 base = at & ~(GRAN - 1), len = round_up(at - base + size, PG);
        void *p = len < size || (at && !base) ? NULL : map_at(base, len, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
        Region *r = p ? region_add((u64)p, len, prot, MEM_PRIVATE, type & MEM_COMMIT ? (u16)prot : 0) : NULL;
        if (!r) { if (p) munmap(p, len); err = at ? E_BADADDR : E_MEMORY; }
        else { if (type & MEM_COMMIT) region_apply(r, 0, len / PG); *addr = (u64)p; }
    } else {
        u64 a = at & ~(PG - 1), e = round_up(at + size, PG); Region *r = region_at(a);
        if (!r || e > r->base + r->size) err = E_BADADDR;
        else {
            for (u64 i = (a - r->base) / PG, n = (e - r->base) / PG; i < n; i++) r->pg[i] = (u16)prot;
            if (!region_apply(r, (a - r->base) / PG, (e - a) / PG)) err = E_MEMORY;
            *addr = a;
        }
    }
    UNLOCK(vm_mu);
    return err;
}
static u32 vm_free(u64 *addr, u64 *size, u32 type) {
    u64 at = *addr; u32 err = 0;
    if (type != MEM_DECOMMIT && type != MEM_RELEASE) return E_PARAM;
    if (type == MEM_RELEASE && *size) return E_PARAM;
    LOCK(vm_mu);
    Region *r = region_at(at);
    if (!r || r->type != MEM_PRIVATE || ((type == MEM_RELEASE || !*size) && at - r->base >= PG)) { UNLOCK(vm_mu); return E_BADADDR; }
    u64 a = *size ? at & ~(PG - 1) : r->base, e = *size ? round_up(at + *size, PG) : r->base + r->size, base = r->base; bool exec = false;
    if (e > r->base + r->size) { UNLOCK(vm_mu); return E_BADADDR; }
    for (u64 i = (a - base) / PG; i < (e - base) / PG; i++) { exec |= (r->pg[i] & PAGE_EXEC) != 0; if (type == MEM_DECOMMIT) r->pg[i] = 0; }
    if (type == MEM_DECOMMIT) {
        // cấp lại phải thấy toàn 0
        u64 ha = round_up(a, host_page()), he = e & ~(host_page() - 1);
        if (he > ha) madvise((void *)ha, he - ha, MADV_DONTNEED);
        region_apply(r, (a - base) / PG, (e - a) / PG);
    } else region_del(r);
    UNLOCK(vm_mu);
    if (exec) code_changed(a, e - a);
    if (type == MEM_RELEASE) munmap((void *)a, round_up(e - a, host_page()));
    *addr = a; *size = e - a;
    return err;
}
u32 vm_protect(u64 at, u64 size, u32 prot, u32 *old) {
    u32 err = 0; bool exec = false;
    if (!prot_valid(prot) || !size) return E_PARAM;
    u64 a = at & ~(PG - 1), e = round_up(at + size, PG);
    LOCK(vm_mu);
    Region *r = region_at(a);
    if (r) {
        u64 i0 = (a - r->base) / PG, i1 = (e - r->base) / PG;
        if (e > r->base + r->size) err = E_BADADDR;
        for (u64 i = i0; !err && i < i1; i++) if (!r->pg[i]) err = E_BADADDR;
        if (!err) {
            *old = page_prot(r, a);
            for (u64 i = i0; i < i1; i++) { exec |= (page_prot(r, r->base + i * PG) & PAGE_EXEC) != 0; }
            for (u64 i = i0; i < i1; i++) r->pg[i] = (u16)prot;
            if (!region_apply(r, i0, i1 - i0)) err = E_PARAM;
        }
    } else {
        Module *m = module_at(a); // module nạp bằng mmap riêng: không có trong bảng
        if (!m || m->builtin) err = E_BADADDR;
        else {
            *old = module_prot(m, a, NULL); exec = true;
            u64 hp = host_page(), ha = a & ~(hp - 1), he = round_up(e, hp);
            if (mprotect((void *)ha, he - ha, prot_host(prot) | (hp > PG ? PROT_READ | PROT_WRITE : 0))) err = errno_to_win(errno);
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
    if (r) {
        u64 k = (a - r->base) / PG, n = r->size / PG, j = k + 1; u32 p = page_prot(r, a);
        while (j < n && (r->pg[j] == r->pg[k]) && (!mod || page_prot(r, r->base + j * PG) == p)) j++;
        m->alloc_base = mod ? mod->base : r->base; m->alloc_prot = mod ? 0x80 : r->alloc; m->size = (j - k) * PG;
        m->state = p ? MEM_COMMIT : MEM_RESERVE; m->prot = p; m->type = mod ? MEM_IMAGE : r->type;
    } else if (mod) {
        m->alloc_base = mod->base; m->alloc_prot = 0x80; m->state = MEM_COMMIT; m->type = MEM_IMAGE; m->size = PG;
        m->prot = mod->builtin ? 0x20 : module_prot(mod, a, &m->size);
    } else if (self && a >= self->stack_low && a < self->stack_high) {
        m->alloc_base = self->stack_low; m->alloc_prot = m->prot = PAGE_READWRITE; m->size = self->stack_high - a; m->state = MEM_COMMIT; m->type = MEM_PRIVATE;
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
F(VirtualAllocEx) { u64 at = arg(c, 1); u32 e = vm_alloc(&at, arg(c, 2), U32(3), U32(4)); return e ? fail(c, e) : at; }
F(VirtualFree) { u64 at = arg(c, 0), n = arg(c, 1); u32 e = vm_free(&at, &n, U32(2)); return e ? fail(c, e) : 1; }
F(VirtualFreeEx) { u64 at = arg(c, 1), n = arg(c, 2); u32 e = vm_free(&at, &n, U32(3)); return e ? fail(c, e) : 1; }
static u64 do_protect(Cpu *c, int i) {
    u32 old, *out = P(u32, i + 3);
    if (!out) return fail(c, E_NOACCESS);
    u32 e = vm_protect(arg(c, i), arg(c, i + 1), U32(i + 2), &old);
    if (e) return fail(c, e);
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
F(VirtualLock) { return 1; }
F(VirtualUnlock) { return 1; }
F(PrefetchVirtualMemory) { return 1; }
F(FlushInstructionCache) { if (arg(c, 1)) code_changed(arg(c, 1), arg(c, 2)); return 1; }
F(GetLargePageMinimum) { return 0x200000; }
F(GetWriteWatch) { set_err(c, E_PARAM); return BAD32; }
F(ResetWriteWatch) { set_err(c, E_PARAM); return BAD32; }
F(ReadProcessMemory) {
    if (arg(c, 0) != ~0ull) { Obj *p = handle_get(arg(c, 0), OBJ_PROCESS); if (!p) return 0; bool me = p == &process_obj; obj_put(p); if (!me) return fail(c, E_ACCESS); }
    Mbi m; u64 at = arg(c, 1), end = at + arg(c, 3);
    for (u64 a = at; a < end; a = m.base + m.size) if (!vm_query(a, &m) || m.state != MEM_COMMIT || !prot_host(m.prot)) return fail(c, 299);
    memcpy(P(void, 2), (void *)at, arg(c, 3));
    if (arg(c, 4)) *P(u64, 4) = arg(c, 3);
    return 1;
}
F(WriteProcessMemory) {
    if (arg(c, 0) != ~0ull) { Obj *p = handle_get(arg(c, 0), OBJ_PROCESS); if (!p) return 0; bool me = p == &process_obj; obj_put(p); if (!me) return fail(c, E_ACCESS); }
    Mbi m; u64 at = arg(c, 1), n = arg(c, 3), end = at + n; bool exec = false;
    for (u64 a = at; a < end; a = m.base + m.size) { if (!vm_query(a, &m) || m.state != MEM_COMMIT) return fail(c, E_NOACCESS); exec |= (m.prot & PAGE_EXEC) != 0; }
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
F(IsBadReadPtr) { return bad_ptr(arg(c, 0), arg(c, 1), false); }
F(IsBadWritePtr) { return bad_ptr(arg(c, 0), arg(c, 1), true); }
F(IsBadCodePtr) { return bad_ptr(arg(c, 0), 1, false); }
F(IsBadStringPtrA) { return bad_ptr(arg(c, 0), 1, false); }
F(IsBadStringPtrW) { return bad_ptr(arg(c, 0), 1, false); }

// ======== heap, Global*, Local* ========

// Đầu khối 32 byte, nên phần giao cho chương trình vẫn thẳng hàng 16 như malloc.
typedef struct Blk { struct Blk *prev, *next; u64 size; u32 tag; u16 lock, flags; } Blk;
typedef struct { u32 magic, flags; pthread_mutex_t mu; Blk head; } Heap;
enum { BLK_LIVE = 0x4B4C4256, BLK_DEAD = 0x44414544, HEAP_MAGIC = 0x50414548 };
_Static_assert(sizeof(Blk) == 32, "Blk");
static Heap proc_heap = { .magic = HEAP_MAGIC, .mu = PTHREAD_MUTEX_INITIALIZER };

static void blk_link(Heap *h, Blk *b) { // chỉ heap riêng mới nối khối, để HeapDestroy bỏ được hết
    if (h == &proc_heap) return;
    LOCK(h->mu); b->next = h->head.next; b->prev = &h->head; if (b->next) b->next->prev = b; h->head.next = b; UNLOCK(h->mu);
}
static void blk_unlink(Heap *h, Blk *b) {
    if (h == &proc_heap) return;
    LOCK(h->mu); b->prev->next = b->next; if (b->next) b->next->prev = b->prev; UNLOCK(h->mu);
}
static void *heap_alloc(Heap *h, u64 n, bool zero) {
    if (n > 1ull << 46) return NULL;
    Blk *b = zero ? calloc(1, n + sizeof *b) : malloc(n + sizeof *b);
    if (!b) return NULL;
    b->size = n; b->tag = BLK_LIVE; b->lock = b->flags = 0;
    blk_link(h, b);
    return b + 1;
}
static Blk *blk_of(const void *p) { if (!p || ((u64)p & 15)) return NULL; Blk *b = (Blk *)(u64)p - 1; return b->tag == BLK_LIVE ? b : NULL; }
static bool heap_free(Heap *h, void *p) {
    if (!p) return true;
    Blk *b = blk_of(p);
    if (!b) return false;
    blk_unlink(h, b); b->tag = BLK_DEAD; free(b);
    return true;
}
static void *heap_realloc(Heap *h, void *p, u64 n, bool zero, bool in_place) {
    Blk *b = blk_of(p);
    if (!b || n > 1ull << 46) return NULL;
    u64 old = b->size;
    if (in_place) { if (n > malloc_usable_size(b) - sizeof *b) return NULL; }
    else { blk_unlink(h, b); Blk *q = realloc(b, n + sizeof *b); if (!q) { blk_link(h, b); return NULL; } b = q; }
    b->size = n;
    if (!in_place) blk_link(h, b);
    if (zero && n > old) memset((u8 *)(b + 1) + old, 0, n - old);
    return b + 1;
}
static Heap *heap_at(Cpu *c, int i) { Heap *h = P(Heap, i); return h && h->magic == HEAP_MAGIC ? h : &proc_heap; }

F(GetProcessHeap) { return (u64)&proc_heap; }
F(GetProcessHeaps) { if (U32(0)) *P(u64, 1) = (u64)&proc_heap; return 1; }
F(HeapCreate) { Heap *h = calloc(1, sizeof *h); if (!h) return fail(c, E_MEMORY); h->magic = HEAP_MAGIC; h->flags = U32(0); pthread_mutex_init(&h->mu, NULL); return (u64)h; }
F(HeapDestroy) {
    Heap *h = P(Heap, 0);
    if (!h || h->magic != HEAP_MAGIC || h == &proc_heap) return fail(c, E_HANDLE);
    for (Blk *b = h->head.next, *n; b; b = n) { n = b->next; b->tag = BLK_DEAD; free(b); }
    h->magic = 0; free(h); return 1;
}
F(HeapAlloc) { Heap *h = heap_at(c, 0); void *p = heap_alloc(h, arg(c, 2), (U32(1) | h->flags) & 8); return p ? (u64)p : fail(c, E_MEMORY); }
F(HeapReAlloc) {
    if (!blk_of(P(void, 2))) return fail(c, E_PARAM);
    void *p = heap_realloc(heap_at(c, 0), P(void, 2), arg(c, 3), U32(1) & 8, U32(1) & 0x10); return p ? (u64)p : fail(c, E_MEMORY);
}
F(HeapFree) { return heap_free(heap_at(c, 0), P(void, 2)) ? 1 : fail(c, E_PARAM); }
F(HeapSize) { Blk *b = blk_of(P(void, 2)); if (!b) return failv(c, E_PARAM, ~0ull); return b->size; }
F(HeapValidate) { return !arg(c, 2) || blk_of(P(void, 2)); }
F(HeapCompact) { return 0x100000; }
F(HeapLock) { return 1; }
F(HeapUnlock) { return 1; }
F(HeapWalk) { return fail(c, E_NOMOREITEMS); }
F(HeapSetInformation) { return 1; }
F(HeapQueryInformation) { if (P(u32, 2) && arg(c, 3) >= 4) *P(u32, 2) = 2; if (arg(c, 4)) *P(u64, 4) = 4; return 1; }

// Khối MOVEABLE: handle chính là con trỏ, chỉ đếm số lần khóa.
static u64 gl_alloc(Cpu *c, u32 flags, u64 n) {
    void *p = heap_alloc(&proc_heap, n, flags & 0x40);
    if (!p) return fail(c, E_MEMORY);
    ((Blk *)p - 1)->flags = flags & 2;
    return (u64)p;
}
static u64 gl_realloc(Cpu *c, u64 p, u64 n, u32 flags) {
    Blk *b = blk_of((void *)p);
    if (!b) return fail(c, E_HANDLE);
    if (flags & 0x80) { b->flags = flags & 2; return p; } // GMEM_MODIFY
    void *q = heap_realloc(&proc_heap, (void *)p, n, flags & 0x40, false);
    return q ? (u64)q : fail(c, E_MEMORY);
}
F(GlobalAlloc) { return gl_alloc(c, U32(0), arg(c, 1)); }
F(GlobalReAlloc) { return gl_realloc(c, arg(c, 0), arg(c, 1), U32(2)); }
F(GlobalFree) { return heap_free(&proc_heap, P(void, 0)) ? 0 : failv(c, E_HANDLE, arg(c, 0)); }
F(GlobalSize) { Blk *b = blk_of(P(void, 0)); return b ? b->size : fail(c, E_HANDLE); }
F(GlobalLock) { Blk *b = blk_of(P(void, 0)); if (!b) return fail(c, E_HANDLE); if (b->flags) b->lock++; return arg(c, 0); }
F(GlobalUnlock) {
    Blk *b = blk_of(P(void, 0));
    if (!b) return fail(c, E_HANDLE);
    if (!b->flags) return 1;
    if (!b->lock) return fail(c, E_NOTLOCKED);
    return --b->lock ? 1 : fail(c, 0);
}
F(GlobalHandle) { return blk_of(P(void, 0)) ? arg(c, 0) : fail(c, E_HANDLE); }
F(GlobalFlags) { Blk *b = blk_of(P(void, 0)); return b ? b->lock : failv(c, E_HANDLE, 0x8000); }
#define f_LocalAlloc f_GlobalAlloc
#define f_LocalReAlloc f_GlobalReAlloc
#define f_LocalFree f_GlobalFree
#define f_LocalSize f_GlobalSize
#define f_LocalLock f_GlobalLock
#define f_LocalUnlock f_GlobalUnlock
#define f_LocalHandle f_GlobalHandle
#define f_LocalFlags f_GlobalFlags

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
static void root_setup(void) {
    static const char *const dirs[] = { "Windows/System32/drivers/etc", "Windows/SysWOW64", "Windows/Temp", "Windows/Fonts", "Program Files/Common Files", "Program Files (x86)/Common Files", "ProgramData",
        "Users/Public/Documents", "Users/vigil/AppData/Local/Temp", "Users/vigil/AppData/LocalLow", "Users/vigil/AppData/Roaming", "Users/vigil/Documents", "Users/vigil/Desktop",
        "Users/vigil/Downloads", "Users/vigil/Music", "Users/vigil/Pictures", "Users/vigil/Videos", "Users/vigil/Saved Games" };
    if (!vg_root[0]) {
        const char *r = getenv("VIGIL_ROOT"), *h = getenv("HOME");
        if (r && *r) snprintf(vg_root, sizeof vg_root, "%s", r); else snprintf(vg_root, sizeof vg_root, "%s/.vigil/c", h && *h ? h : "/tmp");
    }
    if (vg_root[0] != '/') { char b[1024], cwd[512]; if (getcwd(cwd, sizeof cwd) && snprintf(b, sizeof b, "%s/%.500s", cwd, vg_root) > 0) strcpy(vg_root, b); }
    for (size_t n = strlen(vg_root); n > 1 && vg_root[n - 1] == '/';) vg_root[--n] = 0;
    for (size_t i = 0; i < sizeof dirs / sizeof *dirs; i++) { char b[PMAX]; snprintf(b, sizeof b, "%s/%s", vg_root, dirs[i]); mkdirs(b); }
}
static const char *root_dir(void) { static pthread_once_t once = PTHREAD_ONCE_INIT; pthread_once(&once, root_setup); return vg_root; }

static bool under(const char *path, const char *dir, size_t *n) { *n = strlen(dir); return *n > 1 && !strncmp(path, dir, *n) && (path[*n] == '/' || !path[*n]); }
void path_win(const char *host, char *out, size_t cap) {
    static char real[PMAX];
    char b[PMAX * 2]; size_t n;
    if (host[0] != '/') { char cwd[PMAX]; if (!getcwd(cwd, sizeof cwd)) strcpy(cwd, "/"); while (host[0] == '.' && host[1] == '/') host += 2; snprintf(b, sizeof b, "%s/%s", strcmp(cwd, "/") ? cwd : "", strcmp(host, ".") ? host : ""); host = b; }
    const char *root = root_dir();
    if (!real[0]) { char t[PATH_MAX]; snprintf(real, sizeof real, "%s", realpath(root, t) ? t : root); }
    if (under(host, root, &n) || under(host, real, &n)) snprintf(out, cap, "C:%s", host[n] ? host + n : "/");
    else snprintf(out, cap, "Z:%s", host);
    for (char *p = out; *p; p++) if (*p == '/') *p = '\\';
    n = strlen(out);
    while (n > 3 && out[n - 1] == '\\') out[--n] = 0;
}

static void cwd_get(char *out, size_t cap) {
    LOCK(cwd_mu);
    if (!cur_dir[0]) { char h[PMAX]; path_win(getcwd(h, sizeof h) ? h : "/", cur_dir, sizeof cur_dir); }
    snprintf(out, cap, "%s", cur_dir);
    UNLOCK(cwd_mu);
}

enum { DEV_NONE, DEV_NUL, DEV_IN, DEV_OUT };
static int path_device(const char *p) {
    if ((!strncmp(p, "\\\\.\\", 4) || !strncmp(p, "\\\\?\\", 4) || !strncmp(p, "//./", 4))) p += 4;
    for (const char *q = p; *q; q++) if (is_sep(*q)) p = q + 1;
    if (!cmpi(p, "NUL") || !cmpi(p, "NUL:")) return DEV_NUL;
    if (!cmpi(p, "CONIN$")) return DEV_IN;
    if (!cmpi(p, "CONOUT$") || !cmpi(p, "CON")) return DEV_OUT;
    return DEV_NONE;
}

// Đường dẫn bất kỳ -> dạng đầy đủ "X:\a\b", đã gộp "." và "..", bỏ dấu chấm và dấu cách ở cuối tên
static bool path_full(const char *p, char *out, size_t cap) {
    char cwd[PMAX]; bool raw = false; size_t n;
    if (!strncmp(p, "\\\\?\\", 4) || !strncmp(p, "\\??\\", 4)) { p += 4; raw = true; }
    else if (!strncmp(p, "\\\\.\\", 4) || !strncmp(p, "//?/", 4)) p += 4;
    if (cap < 4 || !*p || (is_sep(p[0]) && is_sep(p[1]))) return false; // UNC: không có mạng
    cwd_get(cwd, sizeof cwd);
    if (((p[0] | 32) >= 'a' && (p[0] | 32) <= 'z') && p[1] == ':') {
        char d = (char)(p[0] & ~32); p += 2;
        if (!is_sep(*p) && cwd[0] == d) snprintf(out, cap, "%s", cwd); else { out[0] = d; strcpy(out + 1, ":\\"); }
    } else if (is_sep(p[0])) { out[0] = cwd[0]; strcpy(out + 1, ":\\"); }
    else snprintf(out, cap, "%s", cwd);
    n = strlen(out);
    if (n > 3 && out[n - 1] == '\\') out[--n] = 0;
    while (*p) {
        while (is_sep(*p)) p++;
        size_t k = 0; while (p[k] && !is_sep(p[k])) k++;
        const char *s = p; p += k;
        if (!k || (k == 1 && s[0] == '.')) continue;
        if (k == 2 && s[0] == '.' && s[1] == '.') { while (n > 3 && out[n - 1] != '\\') n--; if (n > 3) n--; out[n] = 0; continue; }
        if (!raw) while (k && (s[k - 1] == '.' || s[k - 1] == ' ')) k--;
        if (!k) continue;
        if (n + k + 2 > cap) return false;
        if (out[n - 1] != '\\') out[n++] = '\\';
        memcpy(out + n, s, k); out[n += k] = 0;
    }
    return true;
}

static bool dir_lookup(const char *dir, const char *name, char *hit, size_t cap) {
    DIR *d = opendir(*dir ? dir : "/"); bool ok = false;
    if (!d) return false;
    for (struct dirent *e; !ok && (e = readdir(d));) if (!cmpi(e->d_name, name)) { snprintf(hit, cap, "%s", e->d_name); ok = true; }
    closedir(d);
    return ok;
}

bool path_host(const char *win, char *out, size_t cap) {
    char f[PMAX];
    int dev = path_device(win);
    if (dev) { snprintf(out, cap, "%s", dev == DEV_NUL ? "/dev/null" : dev == DEV_IN ? "/proc/self/fd/0" : "/proc/self/fd/1"); return true; }
    if (!path_full(win, f, sizeof f)) { errno = ENOENT; return false; }
    const char *root = f[0] == 'C' ? root_dir() : f[0] == 'Z' ? "" : NULL;
    if (!root) { errno = ENOTDIR; return false; }
    if (strlen(root) + strlen(f) + 1 > cap) { errno = ENAMETOOLONG; return false; }
    size_t base = strlen(root), n = base;
    strcpy(out, root); strcpy(out + n, f + 2);
    for (char *p = out + n; *p; p++) if (*p == '\\') *p = '/';
    if (!f[3]) { if (*root) out[n] = 0; return true; }
    struct stat st;
    if (!lstat(out, &st)) return true;
    // không khớp nguyên văn: dò từng tên
    for (char *s = f + 2; *s == '\\';) {
        char *name = s + 1, hit[NAME_MAX + 1]; size_t k = strcspn(name, "\\"); char end = name[k];
        name[k] = 0; out[n] = 0;
        char probe[PMAX];
        snprintf(probe, sizeof probe, "%.*s/%s", (int)n, out, name);
        if (lstat(probe, &st)) {
            if (!dir_lookup(out, name, hit, sizeof hit)) { // từ đây trở đi chưa có trên đĩa: giữ nguyên chữ
                name[k] = end; snprintf(out + n, cap - n, "%s", s);
                for (char *p = out + n; *p; p++) if (*p == '\\') *p = '/';
                return true;
            }
            name = hit;
        }
        n += (size_t)snprintf(out + n, cap - n, "/%s", name);
        if (n >= cap) { errno = ENAMETOOLONG; return false; }
        s += k + 1; *s = end;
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
static bool host_of(Cpu *c, const char *win, char *out) { // PMAX byte
    if (!win || !*win) { set_err(c, E_NOPATH); return false; }
    if (!path_host(win, out, PMAX)) { set_err(c, errno == ENAMETOOLONG ? E_TOOLONG : E_NOPATH); return false; }
    return true;
}
static bool bad_name(const char *p) { if (!strncmp(p, "\\\\?\\", 4)) p += 4; return strpbrk(p, "*?\"<>|") != NULL; }

AW(GetFullPathName) {
    STR(p, 0); char f[PMAX]; u32 cap = U32(1);
    if (!p || !*p) return fail(c, E_NAME);
    if (path_device(p) == DEV_NUL) strcpy(f, "\\\\.\\NUL");
    else if (is_sep(p[0]) && is_sep(p[1])) { snprintf(f, sizeof f, "%s", p); for (char *q = f; *q; q++) if (*q == '/') *q = '\\'; } // UNC, \\?\: giữ nguyên
    else {
        if (!path_full(p, f, sizeof f - 1)) return fail(c, E_NAME);
        size_t n = strlen(p), k = strlen(f);
        if (is_sep(p[n - 1]) && f[k - 1] != '\\') strcpy(f + k, "\\");
    }
    u32 r = str_out(P(void, 2), cap, f, w);
    if (P(u64, 3) && r < cap) {
        char *s = strrchr(f, '\\'); u64 at = 0;
        if (s && s[1]) { *s = 0; size_t k = w ? a2w(f, -1, NULL, 0) : strlen(f); at = arg(c, 2) + (k + 1) * (w ? 2 : 1); }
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
AW(GetCurrentDirectory) { char d[PMAX]; cwd_get(d, sizeof d); return str_out(P(void, 1), U32(0), d, w); }
AW(SetCurrentDirectory) {
    STR(p, 0); char h[PMAX], f[PMAX]; struct stat st;
    if (!host_of(c, p, h)) return 0;
    if (stat(h, &st)) return fail(c, path_err(h));
    if (!S_ISDIR(st.st_mode)) return fail(c, E_NOTADIR);
    if (!path_full(p, f, sizeof f)) return fail(c, E_NOPATH);
    if (chdir(h)) { set_errno_err(c); return 0; }
    LOCK(cwd_mu); snprintf(cur_dir, sizeof cur_dir, "%s", f); UNLOCK(cwd_mu);
    return 1;
}

// ======== giờ ========

#define EPOCH_1601 11644473600ull
static u64 ts_ft(struct timespec t) { return ((u64)t.tv_sec + EPOCH_1601) * 10000000 + (u64)t.tv_nsec / 100; }
static struct timespec ft_ts(u64 v) { return (struct timespec){ .tv_sec = (time_t)(v / 10000000) - (time_t)EPOCH_1601, .tv_nsec = (long)(v % 10000000) * 100 }; }
static u64 now_ft(void) { struct timespec t; clock_gettime(CLOCK_REALTIME, &t); return ts_ft(t); }
static u64 mono_100ns(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (u64)t.tv_sec * 10000000 + (u64)t.tv_nsec / 100; }

// ======== tệp ========

enum { FT_DISK = 1, FT_CHAR = 2, FT_PIPE = 3 };
enum { A_READ = 1, A_WRITE = 2, A_APPEND = 4, A_EXEC = 0x20, A_DELETE = 0x10000 };
typedef struct Range { struct Range *next; u64 off, len; bool excl; } Range;
typedef struct Port Port;
typedef struct { u64 internal, bytes; u32 off, off_hi; u64 event; } Ov; // OVERLAPPED
typedef struct File {
    Obj o;
    struct File *next, *prev;       // danh sách tệp đang mở, để xét quyền chia sẻ
    int fd; u32 access, share, flags; u8 type, notify; bool own, dir, del;
    dev_t dev; ino_t ino; char *host;
    Range *locks; char **names; int name_n, name_i; // names: đang liệt kê thư mục qua handle
    Port *port; u64 key;
} File;
static File files = { .next = &files, .prev = &files };
MUTEX(file_mu);

typedef struct Packet { struct Packet *next; u64 key, ov, status; u32 bytes; } Packet;
struct Port { Obj o; pthread_mutex_t mu; pthread_cond_t cv; Packet *head, **tail; };

static void names_free(char **v, int n) { for (int i = 0; i < n; i++) free(v[i]); free(v); }
static void file_destroy(Obj *o) {
    File *f = (File *)o;
    LOCK(file_mu); f->next->prev = f->prev; f->prev->next = f->next; UNLOCK(file_mu);
    if (f->del && f->host) { if (f->dir) rmdir(f->host); else unlink(f->host); }
    if (f->own && f->fd >= 0) close(f->fd);
    for (Range *r = f->locks, *n; r; r = n) { n = r->next; free(r); }
    names_free(f->names, f->name_n);
    if (f->port) obj_put(&f->port->o);
    free(f->host); free(f);
}
static File *file_new(int fd, u32 access, bool own, const char *host) { // đang giữ file_mu
    File *f = calloc(1, sizeof *f); struct stat st = { 0 };
    obj_init(&f->o, OBJ_FILE, file_destroy);
    fstat(fd, &st);
    f->fd = fd; f->access = access; f->share = 7; f->own = own; f->dev = st.st_dev; f->ino = st.st_ino; f->dir = S_ISDIR(st.st_mode);
    f->type = S_ISREG(st.st_mode) || S_ISDIR(st.st_mode) || S_ISBLK(st.st_mode) ? FT_DISK : S_ISCHR(st.st_mode) ? FT_CHAR : FT_PIPE;
    f->host = host ? strdup(host) : NULL;
    f->next = files.next; f->prev = &files; f->next->prev = f; files.next = f;
    return f;
}
u64 handle_from_fd(int fd, u32 access, bool own) {
    if (access & 0x80000000u) access |= A_READ;
    if (access & 0x50000000u) access |= A_WRITE;
    LOCK(file_mu); File *f = file_new(fd, access, own, NULL); UNLOCK(file_mu);
    u64 h = handle_new(&f->o);
    if (!h) obj_put(&f->o);
    return h;
}
static File *file_get(Cpu *c, u64 h, u32 need) {
    File *f = (File *)handle_get(h, OBJ_FILE);
    if (f && need && !(f->access & need)) { obj_put(&f->o); set_err(c, E_ACCESS); return NULL; }
    return f;
}
int handle_fd(u64 h) { File *f = (File *)handle_get(h, OBJ_FILE); int fd = f ? f->fd : -1; if (f) obj_put(&f->o); return fd; }

static u32 attr_of(const struct stat *st) { return (S_ISDIR(st->st_mode) ? 0x10 : 0x20) | (st->st_mode & 0222 ? 0 : 1); }
static u64 birth_ft(const struct stat *st) { u64 a = ts_ft(st->st_mtim), b = ts_ft(st->st_ctim); return a < b ? a : b; } // Linux không luôn có giờ tạo
static bool share_ok(const struct stat *st, u32 access, u32 share) { // đang giữ file_mu
    for (File *g = files.next; g != &files; g = g->next) {
        if (!g->host || g->ino != st->st_ino || g->dev != st->st_dev) continue;
        const struct { u32 a, s; } k[] = { { A_READ | A_EXEC, 1 }, { A_WRITE | A_APPEND, 2 }, { A_DELETE, 4 } };
        bool data = access & (A_READ | A_EXEC | A_WRITE | A_APPEND | A_DELETE), gdata = g->access & (A_READ | A_EXEC | A_WRITE | A_APPEND | A_DELETE);
        for (int i = 0; i < 3; i++) if (((access & k[i].a) && gdata && !(g->share & k[i].s)) || ((g->access & k[i].a) && data && !(share & k[i].s))) return false;
    }
    return true;
}

static u64 file_open(Cpu *c, const char *name, u32 access, u32 share, u32 disp, u32 flags) {
    char h[PMAX]; struct stat st;
    if (!name || !*name) return failv(c, E_NOPATH, BAD_HANDLE);
    if (access & 0x12000000) access |= 0x1F01FF; // GENERIC_ALL, MAXIMUM_ALLOWED
    if (access & 0x80000000) access |= 0x120089;
    if (access & 0x40000000) access |= 0x120116;
    if (access & 0x20000000) access |= 0x1200A0;
    int dev = path_device(name);
    if (dev) {
        int fd = dev == DEV_NUL ? open("/dev/null", O_RDWR | O_CLOEXEC) : fcntl(dev == DEV_IN ? 0 : 1, F_DUPFD_CLOEXEC, 3);
        if (fd < 0) return failv(c, E_NOFILE, BAD_HANDLE);
        u64 r = handle_from_fd(fd, access, true); set_err(c, 0); return r;
    }
    if (disp < 1 || disp > 5) return failv(c, E_PARAM, BAD_HANDLE);
    if (bad_name(name)) return failv(c, E_NAME, BAD_HANDLE);
    if (!host_of(c, name, h)) return BAD_HANDLE;
    bool rd = access & (A_READ | A_EXEC), wr = access & A_WRITE, ap = access & A_APPEND;
    u32 err = 0; File *f = NULL; int fd = -1;
    LOCK(file_mu);
    bool ex = !stat(h, &st);
    if (!ex) { u32 e = path_err(h); if (disp == 3 || disp == 5 || e != E_NOFILE) err = e; else if (is_sep(name[strlen(name) - 1])) err = E_NAME; }
    else if (disp == 1) err = E_FILEEXISTS;
    else if (S_ISDIR(st.st_mode)) { if (!(flags & 0x02000000) || disp == 2 || disp == 5) err = E_ACCESS; }
    else if (is_sep(name[strlen(name) - 1])) err = E_NAME;
    else if ((wr || ap || disp == 2) && !(st.st_mode & 0222)) err = E_ACCESS;
    if (!err && disp == 5 && !wr) err = E_PARAM;
    if (!err && ex && !share_ok(&st, access | (disp == 2 ? A_WRITE : 0), share)) err = E_SHARING;
    if (!err) {
        if (ex && S_ISDIR(st.st_mode)) fd = open(h, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        else {
            int o = O_CLOEXEC | O_NOCTTY | (disp == 1 ? O_CREAT | O_EXCL : disp == 2 ? O_CREAT | O_TRUNC : disp == 4 ? O_CREAT : disp == 5 ? O_TRUNC : 0) | (ap && !wr ? O_APPEND : 0);
            // mở cả đọc lẫn ghi khi được: khóa vùng kiểu chia sẻ cần quyền đọc
            bool want = wr || ap || disp == 2;
            fd = open(h, o | (want ? O_RDWR : O_RDONLY), 0666);
            if (fd < 0 && errno == EACCES && want) fd = open(h, o | O_WRONLY, 0666);
            if (fd < 0 && errno == EACCES && !want && !rd) fd = open(h, O_PATH | O_CLOEXEC);
        }
        if (fd < 0) err = path_err(h);
        else {
            if (!ex && (flags & 1)) fchmod(fd, 0444);
            f = file_new(fd, access, true, h);
            f->share = share; f->flags = flags; f->del = flags & 0x04000000;
        }
    }
    UNLOCK(file_mu);
    log_api("CreateFile %s -> %s = %u", name, h, err);
    if (err) return failv(c, err, BAD_HANDLE);
    u64 r = handle_new(&f->o);
    if (!r) { obj_put(&f->o); return failv(c, E_TOOMANY, BAD_HANDLE); }
    set_err(c, ex && (disp == 2 || disp == 4) ? E_EXISTS : 0);
    return r;
}
AW(CreateFile) { STR(p, 0); return file_open(c, p, U32(1), U32(2), U32(4), U32(5)); }
F(CreateFile2) { bool w = true; STR(p, 0); u32 *e = P(u32, 4); return file_open(c, p, U32(1), U32(2), U32(3), e ? e[1] | e[2] : 0); }

// Báo xong cho OVERLAPPED: sự kiện của người gọi, rồi cổng hoàn tất
static void event_set(Cpu *c, u64 h) {
    static ApiFn fn; Cpu t;
    if (!fn) for (const Api *a = api_thread; a->name; a++) if (!strcmp(a->name, "SetEvent")) fn = a->fn;
    if (!fn) return;
    memset(&t, 0, sizeof t);
    t.gs = c->gs; t.r[RSP] = c->r[RSP]; t.thread = c->thread; t.r[RCX] = h;
    u32 e = get_err(c); fn(&t); set_err(c, e);
}
static void port_post(Port *p, u64 key, u64 ov, u32 bytes, u64 status) {
    Packet *k = malloc(sizeof *k); *k = (Packet){ NULL, key, ov, status, bytes };
    LOCK(p->mu); *p->tail = k; p->tail = &k->next; pthread_cond_signal(&p->cv); UNLOCK(p->mu);
}
static void ov_done(Cpu *c, File *f, Ov *ov, u32 err, u64 n) {
    if (!ov) return;
    ov->bytes = n;
    atomic_store_explicit((_Atomic u64 *)&ov->internal, err == 0 ? 0 : err == E_EOF ? 0xC0000011 : 0xC0000001, memory_order_release);
    if (ov->event & ~1ull) event_set(c, ov->event & ~1ull);
    if (f->port && !(ov->event & 1) && !(f->notify & 1) && !err) port_post(f->port, f->key, (u64)ov, (u32)n, 0);
}

// Đọc ghi thẳng vào bộ nhớ của chương trình. Trang đang bị khóa ghi (bộ dịch canh mã tự sửa) làm kernel trả EFAULT: đi qua vùng đệm.
static ssize_t fd_io(int fd, void *p, size_t n, i64 off, bool write_) {
    for (;;) {
        ssize_t r = write_ ? (off < 0 ? write(fd, p, n) : pwrite(fd, p, n, off)) : off < 0 ? read(fd, p, n) : pread(fd, p, n, off);
        if (r >= 0 || (errno != EINTR && errno != EFAULT)) return r;
        if (errno == EINTR) continue;
        if (!p || write_) { errno = EFAULT; return -1; }
        size_t k = n < 65536 ? n : 65536; void *t = malloc(k);
        r = off < 0 ? read(fd, t, k) : pread(fd, t, k, off);
        int e = errno; if (r > 0) memcpy(p, t, (size_t)r);
        free(t); errno = e; return r;
    }
}
static u64 file_rw(Cpu *c, u64 h, void *buf, u32 n, u32 *got, Ov *ov, bool wr) {
    if (got) *got = 0;
    File *f = file_get(c, h, wr ? A_WRITE | A_APPEND : A_READ | A_EXEC);
    if (!f) return 0;
    i64 off = -1; u64 done = 0; u32 err = 0;
    if (ov && f->type == FT_DISK) { off = (i64)((u64)ov->off_hi << 32 | ov->off); if (off < 0) off = wr && off == -1 ? lseek(f->fd, 0, SEEK_END) : 0; }
    if (wr && f->fd == 1) fflush(stdout);
    while (done < n) {
        ssize_t r = fd_io(f->fd, (u8 *)buf + done, n - done, off < 0 ? -1 : off + (i64)done, wr);
        if (r < 0) { err = errno_to_win(errno); break; }
        if (!r) break;
        done += (u64)r;
        if (!wr && f->type != FT_DISK) break; // ống và bàn phím: có bao nhiêu trả bấy nhiêu
    }
    if (err && done) err = 0;
    if (off >= 0 && !(f->flags & 0x40000000)) lseek(f->fd, off + (i64)done, SEEK_SET);
    if (!wr && n && !done && !err) { if (f->type == FT_PIPE) err = E_BROKENPIPE; else if (ov && f->type == FT_DISK) err = E_EOF; }
    if (got) *got = (u32)done;
    ov_done(c, f, ov, err, done);
    obj_put(&f->o);
    return err ? fail(c, err) : 1;
}
F(ReadFile) { return file_rw(c, arg(c, 0), P(void, 1), U32(2), P(u32, 3), P(Ov, 4), false); }
F(WriteFile) { return file_rw(c, arg(c, 0), P(void, 1), U32(2), P(u32, 3), P(Ov, 4), true); }
static u64 ov_result(Cpu *c, u32 *bytes) {
    Ov *ov = P(Ov, 1); u64 s = atomic_load_explicit((_Atomic u64 *)&ov->internal, memory_order_acquire);
    if (bytes) *bytes = (u32)ov->bytes;
    return !s ? 1 : fail(c, s == 0x103 ? E_IOINCOMPLETE : s == 0xC0000011 ? E_EOF : s == 0xC0000120 ? 995 : 31);
}
F(GetOverlappedResult) { return ov_result(c, P(u32, 2)); }
F(GetOverlappedResultEx) { return ov_result(c, P(u32, 2)); }
F(CancelIo) { return 1; }
F(CancelIoEx) { return fail(c, E_NOTFOUND); }
F(CancelSynchronousIo) { return fail(c, E_NOTFOUND); }

static void port_destroy(Obj *o) { Port *p = (Port *)o; for (Packet *k = p->head, *n; k; k = n) { n = k->next; free(k); } pthread_mutex_destroy(&p->mu); pthread_cond_destroy(&p->cv); free(p); }
F(CreateIoCompletionPort) {
    u64 fh = arg(c, 0), ph = arg(c, 1); Port *p;
    if (ph) { p = (Port *)handle_get(ph, OBJ_OTHER); if (!p || p->o.destroy != port_destroy) { obj_put((Obj *)p); return fail(c, E_HANDLE); } }
    else {
        p = calloc(1, sizeof *p); obj_init(&p->o, OBJ_OTHER, port_destroy); p->tail = &p->head;
        pthread_condattr_t a; pthread_condattr_init(&a); pthread_condattr_setclock(&a, CLOCK_MONOTONIC); pthread_mutex_init(&p->mu, NULL); pthread_cond_init(&p->cv, &a);
        obj_ref(&p->o); ph = handle_new(&p->o);
    }
    if (fh != BAD_HANDLE) {
        File *f = file_get(c, fh, 0);
        if (!f) { obj_put(&p->o); return 0; }
        if (!f->port) { f->port = (Port *)obj_ref(&p->o); f->key = arg(c, 2); }
        obj_put(&f->o);
    }
    obj_put(&p->o);
    return ph;
}
static Port *port_get(Cpu *c, u64 h) { Port *p = (Port *)handle_get(h, OBJ_OTHER); if (p && p->o.destroy != port_destroy) { obj_put(&p->o); p = NULL; set_err(c, E_HANDLE); } return p; }
F(PostQueuedCompletionStatus) { Port *p = port_get(c, arg(c, 0)); if (!p) return 0; port_post(p, arg(c, 2), arg(c, 3), U32(1), 0); obj_put(&p->o); return 1; }
static int port_take(Port *p, Packet *out, int max, u32 ms) {
    struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); t.tv_sec += ms / 1000; t.tv_nsec += (long)(ms % 1000) * 1000000; if (t.tv_nsec >= 1000000000) { t.tv_sec++; t.tv_nsec -= 1000000000; }
    int n = 0, r = 0;
    LOCK(p->mu);
    while (!p->head && !r) r = ms == ~0u ? pthread_cond_wait(&p->cv, &p->mu) : ms ? pthread_cond_timedwait(&p->cv, &p->mu, &t) : ETIMEDOUT;
    for (Packet *k; n < max && (k = p->head); n++) { out[n] = *k; if (!(p->head = k->next)) p->tail = &p->head; free(k); }
    UNLOCK(p->mu);
    return n;
}
F(GetQueuedCompletionStatus) {
    Port *p = port_get(c, arg(c, 0)); Packet k;
    if (!p) { *P(u64, 3) = 0; return 0; }
    int n = port_take(p, &k, 1, U32(4)); obj_put(&p->o);
    if (!n) { *P(u64, 3) = 0; return fail(c, E_TIMEOUT); }
    *P(u32, 1) = k.bytes; *P(u64, 2) = k.key; *P(u64, 3) = k.ov;
    return 1;
}
F(GetQueuedCompletionStatusEx) {
    Port *p = port_get(c, arg(c, 0)); Packet k[64]; u64 *e = P(u64, 1); u32 max = U32(2);
    if (!p) return 0;
    int n = port_take(p, k, max < 64 ? (int)max : 64, U32(4)); obj_put(&p->o);
    *P(u32, 3) = (u32)n;
    for (int i = 0; i < n; i++, e += 4) { e[0] = k[i].key; e[1] = k[i].ov; e[2] = k[i].status; e[3] = k[i].bytes; }
    return n ? 1 : fail(c, E_TIMEOUT);
}
F(SetFileCompletionNotificationModes) { File *f = file_get(c, arg(c, 0), 0); if (!f) return 0; f->notify = (u8)U32(1); obj_put(&f->o); return 1; }

static i64 file_seek(Cpu *c, u64 h, i64 d, u32 how) { // -1 khi hỏng
    File *f = file_get(c, h, 0); i64 r = -1;
    if (!f) return -1;
    if (how > 2) set_err(c, E_PARAM);
    else if ((r = lseek(f->fd, d, how == 0 ? SEEK_SET : how == 1 ? SEEK_CUR : SEEK_END)) < 0) set_err(c, errno == EINVAL ? E_NEGSEEK : errno_to_win(errno));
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
F(GetFileSize) { struct stat st; if (!file_stat(c, arg(c, 0), &st, NULL)) return BAD32; if (P(u32, 1)) *P(u32, 1) = (u32)((u64)st.st_size >> 32); if ((u32)st.st_size == ~0u) set_err(c, 0); return (u32)st.st_size; }
F(GetFileSizeEx) { struct stat st; if (!file_stat(c, arg(c, 0), &st, NULL)) return 0; *P(i64, 1) = st.st_size; return 1; }
F(GetFileType) { File *f = file_get(c, arg(c, 0), 0); if (!f) return 0; u32 t = f->type; obj_put(&f->o); set_err(c, 0); return t; }
F(FlushFileBuffers) {
    File *f = file_get(c, arg(c, 0), A_WRITE | A_APPEND); if (!f) return 0;
    int r = f->type == FT_DISK ? fdatasync(f->fd) : 0; if (r) set_errno_err(c);
    obj_put(&f->o); return !r;
}
F(SetEndOfFile) {
    File *f = file_get(c, arg(c, 0), A_WRITE); if (!f) return 0;
    int r = ftruncate(f->fd, lseek(f->fd, 0, SEEK_CUR)); if (r) set_errno_err(c);
    obj_put(&f->o); return !r;
}
F(SetFileValidData) { return fail(c, E_NOPRIV); }

// Khóa vùng: khóa OFD của Linux gắn với từng lần mở tệp, đúng như Windows, và có tác dụng cả giữa hai tiến trình.
static u32 ofd_lock(File *f, int type, u64 off, u64 len, bool wait) {
    struct flock l = { .l_type = (short)type, .l_whence = SEEK_SET };
    if (!len || off > INT64_MAX) return 0;
    l.l_start = (off_t)off; l.l_len = len > (u64)INT64_MAX - off ? 0 : (off_t)len;
    int r; do r = fcntl(f->fd, wait ? F_OFD_SETLKW : F_OFD_SETLK, &l); while (r && errno == EINTR);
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
static u64 file_lock(Cpu *c, u64 h, u64 off, u64 len, u32 flags) { // flags: 1 không chờ, 2 độc quyền
    File *f = file_get(c, h, 0); u32 err = 0;
    if (!f) return 0;
    LOCK(file_mu);
    for (Range *r = f->locks; r && !err; r = r->next) if ((flags & 2) && len && r->len && off < r->off + r->len && r->off < off + len) err = E_LOCKED;
    UNLOCK(file_mu);
    if (!err) err = ofd_lock(f, flags & 2 ? F_WRLCK : F_RDLCK, off, len, !(flags & 1));
    if (!err) { Range *r = malloc(sizeof *r); LOCK(file_mu); *r = (Range){ f->locks, off, len, flags & 2 }; f->locks = r; UNLOCK(file_mu); }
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
    free(hit); obj_put(&f->o);
    return hit ? 1 : fail(c, E_NOTLOCKED);
}
#define U64LH(l, h) ((u64)U32(h) << 32 | U32(l))
F(LockFile) { return file_lock(c, arg(c, 0), U64LH(1, 2), U64LH(3, 4), 3); }
F(UnlockFile) { return file_unlock(c, arg(c, 0), U64LH(1, 2), U64LH(3, 4)); }
F(LockFileEx) { Ov *o = P(Ov, 5); u64 r = file_lock(c, arg(c, 0), (u64)o->off_hi << 32 | o->off, U64LH(3, 4), U32(1)); o->internal = r ? 0 : 0xC0000054; if (r && (o->event & ~1ull)) event_set(c, o->event & ~1ull); return r; }
F(UnlockFileEx) { Ov *o = P(Ov, 4); return file_unlock(c, arg(c, 0), (u64)o->off_hi << 32 | o->off, U64LH(2, 3)); }

F(GetFileTime) {
    struct stat st; if (!file_stat(c, arg(c, 0), &st, NULL)) return 0;
    ft_put(P(FT, 1), birth_ft(&st)); ft_put(P(FT, 2), ts_ft(st.st_atim)); ft_put(P(FT, 3), ts_ft(st.st_mtim));
    return 1;
}
static u64 file_times(Cpu *c, File *f, u64 at, u64 mt) { // 0 hoặc -1: giữ nguyên
    struct timespec t[2] = { { 0, UTIME_OMIT }, { 0, UTIME_OMIT } };
    if (at && at != ~0ull) t[0] = ft_ts(at);
    if (mt && mt != ~0ull) t[1] = ft_ts(mt);
    if (futimens(f->fd, t)) { set_errno_err(c); return 0; }
    return 1;
}
F(SetFileTime) {
    File *f = file_get(c, arg(c, 0), 0x100 | A_WRITE); if (!f) return 0;
    u64 r = file_times(c, f, P(FT, 2) ? ft_get(P(FT, 2)) : 0, P(FT, 3) ? ft_get(P(FT, 3)) : 0);
    obj_put(&f->o); return r;
}
typedef struct { u32 attr; FT birth, access, write; u32 serial, size_hi, size_lo, links, id_hi, id_lo; } ByHandle;
_Static_assert(sizeof(ByHandle) == 52, "BY_HANDLE_FILE_INFORMATION");
enum { VOL_SERIAL = 0x56470050 };
F(GetFileInformationByHandle) {
    struct stat st; if (!file_stat(c, arg(c, 0), &st, NULL)) return 0;
    *P(ByHandle, 1) = (ByHandle){ attr_of(&st), ft_make(birth_ft(&st)), ft_make(ts_ft(st.st_atim)), ft_make(ts_ft(st.st_mtim)), (u32)st.st_dev ^ VOL_SERIAL,
        (u32)((u64)st.st_size >> 32), (u32)st.st_size, (u32)st.st_nlink, (u32)((u64)st.st_ino >> 32), (u32)st.st_ino };
    return 1;
}

static int name_cmp(const void *a, const void *b) { return cmpi(*(char *const *)a, *(char *const *)b); }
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
static char **dir_list(const char *host, const char *pat, bool dots, int *n) { // NULL nếu không mở được
    DIR *d = opendir(host); char **v; int cap = 32;
    if (!d) return NULL;
    v = malloc((size_t)cap * sizeof *v); *n = 0;
    for (struct dirent *e; (e = readdir(d));) {
        bool dot = !strcmp(e->d_name, ".") || !strcmp(e->d_name, "..");
        if ((dot && !dots) || !wild_match(pat, e->d_name)) continue;
        if (*n == cap) v = realloc(v, (size_t)(cap *= 2) * sizeof *v);
        v[(*n)++] = strdup(e->d_name);
    }
    closedir(d);
    qsort(v, (size_t)*n, sizeof *v, name_cmp);
    return v;
}
static bool stat_in(const char *dir, const char *name, struct stat *st) {
    char b[PMAX + NAME_MAX]; snprintf(b, sizeof b, "%s/%s", strcmp(dir, "/") ? dir : "", name);
    return !stat(b, st) || !lstat(b, st);
}

typedef struct { u32 attr; FT birth, access, write; u32 size_hi, size_lo; } AttrData; // WIN32_FILE_ATTRIBUTE_DATA
_Static_assert(sizeof(AttrData) == 36, "WIN32_FILE_ATTRIBUTE_DATA");
static AttrData attr_data(const struct stat *st) {
    return (AttrData){ attr_of(st), ft_make(birth_ft(st)), ft_make(ts_ft(st->st_atim)), ft_make(ts_ft(st->st_mtim)), S_ISDIR(st->st_mode) ? 0 : (u32)((u64)st->st_size >> 32), S_ISDIR(st->st_mode) ? 0 : (u32)st->st_size };
}
typedef struct { Obj o; char *dir, **names; int n, i; bool only_dirs; } Find;
static void find_destroy(Obj *o) { Find *f = (Find *)o; names_free(f->names, f->n); free(f->dir); free(f); }
static bool find_step(Find *f, void *out, bool w) { // WIN32_FIND_DATA: 592 byte bản W, 320 byte bản A
    struct stat st;
    while (f->i < f->n) {
        const char *name = f->names[f->i++];
        if (!stat_in(f->dir, name, &st)) continue;
        if (f->only_dirs && !S_ISDIR(st.st_mode)) continue;
        memset(out, 0, w ? 592 : 320);
        *(AttrData *)out = attr_data(&st);
        if (w) a2w(name, -1, (u16 *)((u8 *)out + 44), 260); else snprintf((char *)out + 44, 260, "%s", name);
        return true;
    }
    return false;
}
static u64 find_first(Cpu *c, const char *p, void *out, u32 op, bool w) {
    char h[PMAX], d[PMAX], *pat; struct stat st;
    if (!p || !*p) return failv(c, E_NOPATH, BAD_HANDLE);
    snprintf(d, sizeof d, "%s", p);
    char *s = NULL; for (char *q = d; *q; q++) if (is_sep(*q)) s = q;
    if (s) { pat = s + 1; } else if (d[0] && d[1] == ':') pat = d + 2; else pat = d;
    if (!*pat) return failv(c, E_NOFILE, BAD_HANDLE);
    char pattern[1024]; snprintf(pattern, sizeof pattern, "%s", pat);
    *pat = 0; if (!*d) strcpy(d, ".");
    if (!strcmp(pattern, ".") || !strcmp(pattern, "..")) { strcpy(pattern, "*"); }
    if (!host_of(c, d, h)) return BAD_HANDLE;
    if (stat(h, &st) || !S_ISDIR(st.st_mode)) return failv(c, E_NOPATH, BAD_HANDLE);
    char full[PMAX]; bool root = path_full(d, full, sizeof full) && !full[3];
    int n; char **v = dir_list(h, pattern, !root, &n);
    if (!v) { set_errno_err(c); return BAD_HANDLE; }
    Find *f = calloc(1, sizeof *f); obj_init(&f->o, OBJ_FIND, find_destroy);
    f->dir = strdup(h); f->names = v; f->n = n; f->only_dirs = op == 1;
    if (!find_step(f, out, w)) { obj_put(&f->o); return failv(c, E_NOFILE, BAD_HANDLE); }
    return handle_new(&f->o);
}
AW(FindFirstFile) { STR(p, 0); return find_first(c, p, P(void, 1), 0, w); }
AW(FindFirstFileEx) { STR(p, 0); return find_first(c, p, P(void, 2), U32(3), w); }
AW(FindNextFile) { Find *f = (Find *)handle_get(arg(c, 0), OBJ_FIND); if (!f) return 0; bool ok = find_step(f, P(void, 1), w); obj_put(&f->o); return ok ? 1 : fail(c, E_NOMOREFILES); }
F(FindClose) { Obj *o = handle_get(arg(c, 0), OBJ_FIND); if (!o) return 0; obj_put(o); return handle_close(arg(c, 0)); }
AW(FindFirstChangeNotification) { return failv(c, E_NOTSUPPORTED, BAD_HANDLE); }
F(ReadDirectoryChangesW) { return fail(c, E_NOTSUPPORTED); }
F(FindFirstStreamW) { return failv(c, E_EOF, BAD_HANDLE); }

static u32 do_delete(const char *h, bool dir) {
    struct stat st;
    if (lstat(h, &st)) return path_err(h);
    if (dir != !!S_ISDIR(st.st_mode)) return dir ? E_NOTADIR : E_ACCESS;
    if (!dir && !(st.st_mode & 0222) && !S_ISLNK(st.st_mode)) return E_ACCESS;
    LOCK(file_mu); bool ok = share_ok(&st, A_DELETE, 7); UNLOCK(file_mu);
    if (!ok) return E_SHARING;
    return (dir ? rmdir(h) : unlink(h)) ? errno_to_win(errno) : 0;
}
static u32 do_copy(const char *a, const char *b, bool keep) {
    struct stat st, dt; int in = open(a, O_RDONLY | O_CLOEXEC);
    if (in < 0) return path_err(a);
    fstat(in, &st);
    if (S_ISDIR(st.st_mode)) { close(in); return E_ACCESS; }
    bool ex = !stat(b, &dt);
    if (ex && (keep || S_ISDIR(dt.st_mode) || !(dt.st_mode & 0222) || (dt.st_ino == st.st_ino && dt.st_dev == st.st_dev))) { close(in); return keep ? E_FILEEXISTS : dt.st_ino == st.st_ino ? E_SHARING : E_ACCESS; }
    int out = open(b, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0666); u32 err = 0;
    if (out < 0) { err = path_err(b); close(in); return err; }
    char *buf = malloc(1 << 18);
    for (ssize_t n; !err && (n = read(in, buf, 1 << 18)) != 0;) {
        if (n < 0) { err = errno_to_win(errno); break; }
        for (ssize_t k = 0; k < n;) { ssize_t r = write(out, buf + k, (size_t)(n - k)); if (r < 0) { err = errno_to_win(errno); break; } k += r; }
    }
    free(buf);
    futimens(out, (struct timespec[2]){ st.st_atim, st.st_mtim });
    if (!(st.st_mode & 0222)) fchmod(out, 0444);
    close(in); close(out);
    if (err) unlink(b);
    return err;
}
static u32 do_move(const char *a, const char *b, u32 flags) {
    struct stat st, dt;
    if (lstat(a, &st)) return path_err(a);
    if (!lstat(b, &dt) && !(dt.st_ino == st.st_ino && dt.st_dev == st.st_dev)) {
        if (!(flags & 1)) return E_EXISTS;
        if (S_ISDIR(dt.st_mode) || S_ISDIR(st.st_mode) || !(dt.st_mode & 0222)) return E_ACCESS;
        LOCK(file_mu); bool ok = share_ok(&dt, A_DELETE, 7); UNLOCK(file_mu);
        if (!ok) return E_ACCESS;
    }
    LOCK(file_mu); bool ok = share_ok(&st, A_DELETE, 7); UNLOCK(file_mu);
    if (!ok) return E_SHARING;
    if (!rename(a, b)) {
        LOCK(file_mu); for (File *g = files.next; g != &files; g = g->next) if (g->host && g->ino == st.st_ino && g->dev == st.st_dev) { free(g->host); g->host = strdup(b); } UNLOCK(file_mu);
        return 0;
    }
    if (errno != EXDEV || S_ISDIR(st.st_mode) || !(flags & 2)) return path_err(b);
    u32 e = do_copy(a, b, false);
    if (!e && unlink(a)) e = errno_to_win(errno);
    return e;
}
#define HOST(v, i) char v[PMAX]; { STR(p_##v, i); if (!host_of(c, p_##v, v)) return 0; }
#define RET(e) do { u32 e_ = (e); return e_ ? fail(c, e_) : 1; } while (0)
AW(DeleteFile) { HOST(h, 0); RET(do_delete(h, false)); }
AW(RemoveDirectory) { HOST(h, 0); RET(do_delete(h, true)); }
static u64 make_dir(Cpu *c, int i, bool w) {
    { STR(p, i); if (p && bad_name(p)) return fail(c, E_NAME); }
    HOST(h, i);
    if (!mkdir(h, 0777)) return 1;
    return fail(c, errno == EEXIST ? E_EXISTS : errno == ENOENT || errno == ENOTDIR ? E_NOPATH : errno_to_win(errno));
}
AW(CreateDirectory) { return make_dir(c, 0, w); }
AW(CreateDirectoryEx) { return make_dir(c, 1, w); }
AW(MoveFile) { HOST(a, 0); HOST(b, 1); RET(do_move(a, b, 2)); }
AW(MoveFileEx) { if (!arg(c, 1)) return U32(2) & 4 ? 1 : fail(c, E_PARAM); HOST(a, 0); HOST(b, 1); RET(do_move(a, b, U32(2))); } // bit 4: xóa khi khởi động lại, bỏ qua
AW(MoveFileWithProgress) { HOST(a, 0); HOST(b, 1); RET(do_move(a, b, U32(4))); }
AW(CopyFile) { HOST(a, 0); HOST(b, 1); RET(do_copy(a, b, U32(2))); }
AW(CopyFileEx) { HOST(a, 0); HOST(b, 1); RET(do_copy(a, b, U32(5) & 1)); }
AW(ReplaceFile) {
    HOST(a, 0); HOST(b, 1); struct stat st;
    if (stat(a, &st) || stat(b, &st)) return fail(c, E_NOFILE);
    if (arg(c, 2)) { HOST(k, 2); u32 e = do_move(a, k, 1); if (e) return fail(c, e); }
    RET(do_move(b, a, 1));
}
AW(CreateHardLink) { HOST(a, 0); HOST(b, 1); if (!link(b, a)) return 1; return fail(c, errno == ENOENT ? path_err(b) : errno_to_win(errno)); }
AW(CreateSymbolicLink) { return fail(c, E_NOPRIV); }
AW(GetFileAttributes) {
    { STR(p, 0); if (p && bad_name(p)) return failv(c, E_NAME, BAD32); }
    STR(p, 0); char h[PMAX]; struct stat st;
    if (!host_of(c, p, h)) return BAD32;
    if (stat(h, &st) && lstat(h, &st)) return failv(c, path_err(h), BAD32);
    return attr_of(&st);
}
AW(GetFileAttributesEx) {
    HOST(h, 0); struct stat st;
    if (stat(h, &st) && lstat(h, &st)) return fail(c, path_err(h));
    *P(AttrData, 2) = attr_data(&st); return 1;
}
AW(SetFileAttributes) { // chỉ giữ được READONLY
    HOST(h, 0); struct stat st;
    if (stat(h, &st)) return fail(c, path_err(h));
    if (S_ISDIR(st.st_mode)) return 1;
    mode_t m = U32(1) & 1 ? st.st_mode & ~0222u : st.st_mode & 0222 ? st.st_mode : st.st_mode | 0200;
    if (m != st.st_mode && chmod(h, m & 07777)) { set_errno_err(c); return 0; }
    return 1;
}

// GetFileInformationByHandleEx
static u64 dir_info(Cpu *c, File *f, u32 cls, u8 *out, u32 cap) {
    bool restart = cls == 11 || cls == 15; u32 name_at = cls == 14 || cls == 15 ? 68 : 104, used = 0; u8 *last = NULL; // FILE_FULL_DIR_INFO, FILE_ID_BOTH_DIR_INFO
    if (!f->dir) return fail(c, E_PARAM);
    if (restart || !f->names) { names_free(f->names, f->name_n); f->name_i = f->name_n = 0; f->names = dir_list(f->host, "*", true, &f->name_n); }
    for (; f->name_i < f->name_n; f->name_i++) {
        const char *s = f->names[f->name_i]; struct stat st; u32 n = (u32)a2w(s, -1, NULL, 0) * 2;
        if (!stat_in(f->host, s, &st)) continue;
        if (used + name_at + n + 2 > cap) { if (!last) return fail(c, E_MOREDATA); break; }
        u8 *e = out + used; memset(e, 0, name_at);
        if (last) *(u32 *)last = (u32)(e - last);
        u64 *q = (u64 *)e; q[1] = birth_ft(&st); q[2] = ts_ft(st.st_atim); q[3] = ts_ft(st.st_mtim); q[4] = ts_ft(st.st_ctim); q[5] = S_ISDIR(st.st_mode) ? 0 : (u64)st.st_size; q[6] = (u64)st.st_blocks * 512;
        *(u32 *)(e + 56) = attr_of(&st); *(u32 *)(e + 60) = n;
        if (name_at == 104) *(u64 *)(e + 96) = st.st_ino;
        a2w(s, -1, (u16 *)(e + name_at), n / 2 + 1);
        last = e; used = (used + name_at + n + 7) & ~7u;
    }
    return last ? 1 : fail(c, E_NOMOREFILES);
}
F(GetFileInformationByHandleEx) {
    u32 cls = U32(1), cap = U32(3); u8 *o = P(u8, 2); File *f; struct stat st; u64 r = 1;
    if (!file_stat(c, arg(c, 0), &st, &f)) return 0;
    static const u8 need[24] = { [0] = 40, [1] = 24, [2] = 8, [7] = 8, [8] = 12, [9] = 8, [18] = 24 };
    if (cls < 24 && need[cls] > cap) r = fail(c, E_BADLENGTH);
    else switch (cls) {
    case 0: { u64 *q = (u64 *)o; q[0] = birth_ft(&st); q[1] = ts_ft(st.st_atim); q[2] = ts_ft(st.st_mtim); q[3] = ts_ft(st.st_ctim); q[4] = attr_of(&st); break; }
    case 1: { u64 *q = (u64 *)o; q[0] = (u64)st.st_blocks * 512; q[1] = f->dir ? 0 : (u64)st.st_size; q[2] = 0; *(u32 *)(o + 16) = (u32)st.st_nlink; o[20] = f->del; o[21] = f->dir; break; }
    case 2: {
        char p[PMAX]; path_win(f->host ? f->host : "/", p, sizeof p); u32 n = (u32)a2w(p + 2, -1, NULL, 0); // không kèm chữ ổ đĩa
        *(u32 *)o = n * 2;
        if (cap < 4 + n * 2) r = fail(c, E_MOREDATA); else { u16 *t = a2w_dup(p + 2); memcpy(o + 4, t, n * 2); free(t); }
        break;
    }
    case 7: *(u64 *)o = 0; break;
    case 8: memset(o, 0, 12); break;
    case 9: ((u32 *)o)[0] = attr_of(&st); ((u32 *)o)[1] = 0; break;
    case 10: case 11: case 14: case 15: r = dir_info(c, f, cls, o, cap); break;
    case 18: memset(o, 0, 24); ((u64 *)o)[0] = (u64)st.st_dev ^ VOL_SERIAL; ((u64 *)o)[1] = st.st_ino; break;
    default: r = fail(c, E_PARAM);
    }
    obj_put(&f->o); return r;
}
F(SetFileInformationByHandle) {
    u32 cls = U32(1); u8 *in = P(u8, 2); File *f = file_get(c, arg(c, 0), 0); u64 r = 1;
    if (!f) return 0;
    switch (cls) {
    case 0: {
        u64 *q = (u64 *)in; u32 a = *(u32 *)(in + 32); struct stat st;
        r = file_times(c, f, q[1], q[2]);
        if (r && a && !f->dir && !fstat(f->fd, &st)) fchmod(f->fd, (a & 1 ? st.st_mode & ~0222u : st.st_mode | 0200) & 07777);
        break;
    }
    case 3: case 22: { // FILE_RENAME_INFO: cờ, RootDirectory, độ dài byte, tên
        char *p = w2a_dup((u16 *)(in + 20), *(u32 *)(in + 16) / 2), h[PMAX]; u32 e = E_NOPATH;
        if (f->host && path_host(p, h, sizeof h)) { u32 sh = f->share; f->share = 7; e = do_move(f->host, h, in[0] & 1); f->share = sh; }
        free(p); if (e) r = fail(c, e);
        break;
    }
    case 4: case 21: { // đánh dấu xóa: mất khi handle cuối đóng; kiểu POSIX (bit 1) mất ngay
        u32 fl = cls == 4 ? in[0] : *(u32 *)in; struct stat st; int n = 0;
        if (!(f->access & A_DELETE)) { r = fail(c, E_ACCESS); break; }
        if ((fl & 1) && f->dir) { char **v = dir_list(f->host, "*", false, &n); if (v) names_free(v, n); if (n) { r = fail(c, E_NOTEMPTY); break; } }
        if ((fl & 1) && !fstat(f->fd, &st) && !(st.st_mode & 0222) && !(fl & 0x10)) { r = fail(c, E_ACCESS); break; }
        f->del = fl & 1;
        if (cls == 21 && (fl & 3) == 3 && f->host) { if (f->dir ? rmdir(f->host) : unlink(f->host)) { set_errno_err(c); r = 0; } f->del = false; }
        break;
    }
    case 5: break; // dung lượng cấp trước: không cần
    case 6: if (!(f->access & A_WRITE)) r = fail(c, E_ACCESS); else if (ftruncate(f->fd, *(i64 *)in)) { set_errno_err(c); r = 0; } break;
    case 12: break;
    default: r = fail(c, E_PARAM);
    }
    obj_put(&f->o); return r;
}
AW(GetFinalPathNameByHandle) {
    File *f = file_get(c, arg(c, 0), 0); char l[64], h[PMAX], p[PMAX + 8]; ssize_t n = -1;
    if (!f) return 0;
    snprintf(l, sizeof l, "/proc/self/fd/%d", f->fd); n = readlink(l, h, sizeof h - 1);
    if (n > 0) h[n] = 0; else snprintf(h, sizeof h, "%s", f->host ? f->host : "");
    obj_put(&f->o);
    if (h[0] != '/') return fail(c, E_NOFILE);
    strcpy(p, "\\\\?\\"); path_win(h, p + 4, sizeof p - 4);
    if (U32(3) & 4) memmove(p, p + 6, strlen(p + 6) + 1); // VOLUME_NAME_NONE
    return str_out(P(void, 1), U32(2), p, w);
}

// Ổ đĩa
static int drive_of(const char *p) { return p && p[0] && p[1] == ':' ? p[0] & ~32 : 0; }
AW(GetDriveType) { STR(p, 0); if (!p) return 3; int d = drive_of(p); if (!d && is_sep(p[0]) && !p[1]) return 3; return (d == 'C' || d == 'Z') && (!p[2] || (is_sep(p[2]) && !p[3])) ? 3 : 1; }
F(GetLogicalDrives) { return 1u << 2 | 1u << 25; }
AW(GetLogicalDriveStrings) {
    static const char s[] = "C:\\\0Z:\\"; u32 cap = U32(0); // kèm hai số 0 ở cuối
    if (cap < sizeof s + 0u || !arg(c, 1)) return sizeof s;
    for (u32 i = 0; i < sizeof s; i++) { if (w) P(u16, 1)[i] = (u8)s[i]; else P(char, 1)[i] = s[i]; }
    return 8;
}
static bool disk_free(Cpu *c, const char *p, struct statvfs *s) {
    char h[PMAX]; if (!p) p = "."; 
    if (!host_of(c, p, h)) return false;
    if (statvfs(h, s)) { set_err(c, path_err(h)); return false; }
    return true;
}
AW(GetDiskFreeSpaceEx) {
    STR(p, 0); struct statvfs s; if (!disk_free(c, p, &s)) return 0;
    if (P(u64, 1)) *P(u64, 1) = (u64)s.f_bavail * s.f_frsize;
    if (P(u64, 2)) *P(u64, 2) = (u64)s.f_blocks * s.f_frsize;
    if (P(u64, 3)) *P(u64, 3) = (u64)s.f_bfree * s.f_frsize;
    return 1;
}
AW(GetDiskFreeSpace) {
    STR(p, 0); struct statvfs s; if (!disk_free(c, p, &s)) return 0;
    u64 per = 8 * 512, f = (u64)s.f_bavail * s.f_frsize / per, t = (u64)s.f_blocks * s.f_frsize / per;
    if (P(u32, 1)) *P(u32, 1) = 8;
    if (P(u32, 2)) *P(u32, 2) = 512;
    if (P(u32, 3)) *P(u32, 3) = f > 0x7fffffff ? 0x7fffffff : (u32)f;
    if (P(u32, 4)) *P(u32, 4) = t > 0x7fffffff ? 0x7fffffff : (u32)t;
    return 1;
}
AW(GetVolumeInformation) {
    STR(p, 0); int d = p ? drive_of(p) : 'C';
    if (d != 'C' && d != 'Z') return fail(c, E_NOPATH);
    if (P(void, 1)) str_out(P(void, 1), U32(2), d == 'C' ? "Vigil" : "Host", w);
    if (P(u32, 3)) *P(u32, 3) = VOL_SERIAL + (d == 'Z');
    if (P(u32, 4)) *P(u32, 4) = 255;
    if (P(u32, 5)) *P(u32, 5) = 0x3E706FF & ~0x90000u;
    if (P(void, 6)) str_out(P(void, 6), U32(7), "NTFS", w);
    return 1;
}
F(GetVolumeInformationByHandleW) {
    File *f = (File *)handle_get(arg(c, 0), OBJ_FILE);
    if (!f) return 0;
    obj_put(&f->o);
    if (P(void, 1)) str_out(P(void, 1), U32(2), "Vigil", true);
    if (P(u32, 3)) *P(u32, 3) = VOL_SERIAL;
    if (P(u32, 4)) *P(u32, 4) = 255;
    if (P(u32, 5)) *P(u32, 5) = 0x3E706FF & ~0x90000u;
    if (P(void, 6)) str_out(P(void, 6), U32(7), "NTFS", true);
    return 1;
}
AW(GetVolumePathName) { STR(p, 0); char f[PMAX]; if (!p || !path_full(p, f, sizeof f)) return fail(c, E_NAME); f[3] = 0; if (U32(2) < 4) return fail(c, E_TOOLONG); str_out(P(void, 1), U32(2), f, w); return 1; }
AW(SetVolumeLabel) { return fail(c, E_ACCESS); }
AW(QueryDosDevice) { STR(p, 0); if (!p) return fail(c, E_SMALLBUF); int d = drive_of(p); if (d != 'C' && d != 'Z') return fail(c, E_NOFILE); u32 r = str_out(P(void, 1), U32(2), d == 'C' ? "\\Device\\HarddiskVolume1" : "\\Device\\HarddiskVolume2", w); if (r >= U32(2)) return fail(c, E_SMALLBUF); return r + 2; }

// Ống
F(CreatePipe) {
    int p[2]; if (pipe2(p, O_CLOEXEC)) { set_errno_err(c); return 0; }
    *P(u64, 0) = handle_from_fd(p[0], 0x80000000u, true); *P(u64, 1) = handle_from_fd(p[1], 0x40000000, true);
    return 1;
}
F(PeekNamedPipe) {
    File *f = file_get(c, arg(c, 0), 0); int n = 0; if (!f) return 0;
    int r = ioctl(f->fd, FIONREAD, &n); obj_put(&f->o);
    if (r) return fail(c, E_FUNCTION);
    if (P(u32, 3)) *P(u32, 3) = 0; // không xem trước được nội dung, chỉ biết số byte
    if (P(u32, 4)) *P(u32, 4) = (u32)n;
    if (P(u32, 5)) *P(u32, 5) = 0;
    return 1;
}
AW(CreateNamedPipe) { return failv(c, E_NOTSUPPORTED, BAD_HANDLE); }
AW(WaitNamedPipe) { return fail(c, E_NOFILE); }
F(SetNamedPipeHandleState) { return 1; }
F(DeviceIoControl) { if (P(u32, 6)) *P(u32, 6) = 0; return fail(c, E_FUNCTION); }

// ======== ánh xạ tệp ========

typedef struct { Obj o; int fd; u64 size; u32 prot; } Mapping;
static void mapping_destroy(Obj *o) { Mapping *m = (Mapping *)o; close(m->fd); free(m); }
static u64 mapping_new(Cpu *c, u64 h, u32 prot, u64 size, const char *name) {
    int fd; u32 p = prot & 0xFF; bool wr = p == PAGE_READWRITE || p == 0x40;
    if (!prot_valid(p) || p == PAGE_NOACCESS || p == 0x10) return fail(c, E_PARAM);
    if (name) { Obj *o = named_get(name); if (o) { if (o->type != OBJ_MAPPING) { obj_put(o); return fail(c, E_HANDLE); } u64 r = handle_new(o); set_err(c, E_EXISTS); return r; } }
    if (h == BAD_HANDLE) {
        if (!size) return fail(c, E_PARAM);
        fd = (int)syscall(SYS_memfd_create, "vigil", 1u);
        if (fd < 0) return fail(c, errno_to_win(errno));
        if (ftruncate(fd, (off_t)round_up(size, PG))) { set_errno_err(c); close(fd); return 0; }
    } else {
        struct stat st; File *f = file_get(c, h, 0);
        if (!f) return 0;
        if ((wr && !(f->access & A_WRITE)) || !(f->access & (A_READ | A_EXEC))) { obj_put(&f->o); return fail(c, E_ACCESS); }
        fd = fcntl(f->fd, F_DUPFD_CLOEXEC, 3); obj_put(&f->o);
        if (fd < 0 || fstat(fd, &st)) { set_errno_err(c); if (fd >= 0) close(fd); return 0; }
        if (!size && !st.st_size) { close(fd); return fail(c, E_EMPTYFILE); }
        if (!size) size = (u64)st.st_size;
        else if (size > (u64)st.st_size) { if (!wr) { close(fd); return fail(c, E_MEMORY); } if (ftruncate(fd, (off_t)size)) { set_errno_err(c); close(fd); return 0; } }
    }
    Mapping *m = calloc(1, sizeof *m); obj_init(&m->o, OBJ_MAPPING, mapping_destroy);
    m->fd = fd; m->size = size; m->prot = p;
    if (name) named_set(name, &m->o);
    u64 r = handle_new(&m->o); set_err(c, 0); return r;
}
AW(CreateFileMapping) { STR(n, 5); return mapping_new(c, arg(c, 0), U32(2), U64LH(4, 3), n && *n ? n : NULL); }
F(CreateFileMapping2) { bool w = true; STR(n, 6); return mapping_new(c, arg(c, 0), U32(3), arg(c, 5), n && *n ? n : NULL); }
F(CreateFileMappingFromApp) { bool w = true; STR(n, 4); return mapping_new(c, arg(c, 0), U32(2), arg(c, 3), n && *n ? n : NULL); }
AW(OpenFileMapping) { STR(n, 2); Obj *o = n ? named_get(n) : NULL; if (!o) return fail(c, E_NOFILE); if (o->type != OBJ_MAPPING) { obj_put(o); return fail(c, E_HANDLE); } return handle_new(o); }
static u64 map_view(Cpu *c, u64 h, u32 access, u64 off, u64 size, u64 at) {
    Mapping *m = (Mapping *)handle_get(h, OBJ_MAPPING); u32 err = 0; void *p = NULL;
    if (!m) return 0;
    bool wr = access & 2, cow = (access & 0x1F) == 1 || (wr && (m->prot == PAGE_WRITECOPY || m->prot == 0x80)); // FILE_MAP_COPY = 1
    if (off & (GRAN - 1) || at & (GRAN - 1)) err = E_ALIGN;
    else if (off >= m->size || (size && size > round_up(m->size, PG) - off)) err = E_ACCESS;
    else if (wr && !cow && m->prot != PAGE_READWRITE && m->prot != 0x40) err = E_ACCESS;
    else {
        if (!size) size = m->size - off;
        size = round_up(size, PG);
        u32 pp = cow ? PAGE_WRITECOPY : wr ? PAGE_READWRITE : PAGE_READONLY;
        if (access & 0x20 && m->prot >= 0x10) pp <<= 4;
        LOCK(vm_mu);
        p = map_at(at, size, prot_host(pp), cow ? MAP_PRIVATE : MAP_SHARED, m->fd, (i64)off);
        if (!p) err = at ? E_BADADDR : E_MEMORY; else region_add((u64)p, size, pp, MEM_MAPPED, (u16)pp);
        UNLOCK(vm_mu);
    }
    obj_put(&m->o);
    return err ? fail(c, err) : (u64)p;
}
F(MapViewOfFile) { return map_view(c, arg(c, 0), U32(1), U64LH(3, 2), arg(c, 4), 0); }
F(MapViewOfFileEx) { return map_view(c, arg(c, 0), U32(1), U64LH(3, 2), arg(c, 4), arg(c, 5)); }
F(MapViewOfFileFromApp) { return map_view(c, arg(c, 0), U32(1), arg(c, 2), arg(c, 3), 0); }
static u64 unmap_view(Cpu *c, u64 at) {
    LOCK(vm_mu);
    Region *r = region_at(at);
    if (!r || r->type != MEM_MAPPED) { UNLOCK(vm_mu); return fail(c, E_BADADDR); }
    u64 base = r->base, size = r->size; bool exec = r->pg[0] & PAGE_EXEC;
    region_del(r);
    UNLOCK(vm_mu);
    if (exec) code_changed(base, size);
    munmap((void *)base, round_up(size, host_page()));
    return 1;
}
F(UnmapViewOfFile) { return unmap_view(c, arg(c, 0)); }
F(UnmapViewOfFileEx) { return unmap_view(c, arg(c, 0)); }
F(UnmapViewOfFile2) { return unmap_view(c, arg(c, 1)); }
F(FlushViewOfFile) {
    u64 a = arg(c, 0), n = arg(c, 1), b = a & ~(host_page() - 1);
    if (!n) { LOCK(vm_mu); Region *r = region_at(a); if (r) n = r->base + r->size - a; UNLOCK(vm_mu); if (!n) return fail(c, E_BADADDR); }
    if (msync((void *)b, a + n - b, MS_ASYNC)) { set_errno_err(c); return 0; }
    return 1;
}

// ======== console ========

static u64 std_h[3]; static u32 std_id[3] = { 0xfffffff6, 0xfffffff5, 0xfffffff4 }; // -10, -11, -12
static u32 con_mode[2] = { 0x1F7, 3 }; static u16 con_attr = 7; static u32 con_cp[2] = { 65001, 65001 };
static struct termios tty_saved; static bool tty_changed;
static void std_init(void) { for (int i = 0; i < 3; i++) if (fcntl(i, F_GETFD) != -1) std_h[i] = handle_from_fd(i, 0xC0000000, false); }
u64 std_handle(int i) { static pthread_once_t once = PTHREAD_ONCE_INIT; pthread_once(&once, std_init); return std_h[i]; }
F(GetStdHandle) { for (int i = 0; i < 3; i++) if (std_id[i] == U32(0)) return std_handle(i); return failv(c, E_HANDLE, BAD_HANDLE); }
F(SetStdHandle) { for (int i = 0; i < 3; i++) if (std_id[i] == U32(0)) { std_handle(i); std_h[i] = arg(c, 1); return 1; } return fail(c, E_HANDLE); }

static int con_fd(Cpu *c, u64 h) { File *f = file_get(c, h, 0); if (!f) return -1; int fd = f->fd; obj_put(&f->o); return fd; }
static int con_tty(Cpu *c, u64 h) { int fd = con_fd(c, h); if (fd >= 0 && !isatty(fd)) { set_err(c, E_HANDLE); return -1; } return fd; }
static bool is_input(int fd) { return fd == 0 || (fcntl(fd, F_GETFL) & O_ACCMODE) == O_RDONLY; }
AW(WriteConsole) {
    int fd = con_fd(c, arg(c, 0)); u32 n = U32(2);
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
    int fd = con_fd(c, arg(c, 0)); u32 cap = U32(2), n = 0;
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
F(GetConsoleCP) { return con_cp[0]; }
F(GetConsoleOutputCP) { return con_cp[1]; }
F(SetConsoleCP) { con_cp[0] = U32(0); return 1; }
F(SetConsoleOutputCP) { con_cp[1] = U32(0); return 1; }
static char con_title[512] = "Vigil";
AW(SetConsoleTitle) { STR(p, 0); snprintf(con_title, sizeof con_title, "%s", p ? p : ""); if (isatty(1)) dprintf(1, "\033]0;%s\007", con_title); return 1; }
AW(GetConsoleTitle) { u32 n = str_out(P(void, 0), U32(1), con_title, w); return n < U32(1) ? n : 0; }
F(SetConsoleCtrlHandler) { if (!arg(c, 0)) signal(SIGINT, U32(1) ? SIG_IGN : SIG_DFL); return 1; } // hàm của chương trình được nhận nhưng chưa gọi
F(GenerateConsoleCtrlEvent) { return fail(c, E_NOTSUPPORTED); }
F(AllocConsole) { return 1; }
F(FreeConsole) { return 1; }
F(AttachConsole) { return isatty(1) ? 1 : fail(c, E_HANDLE); }
F(GetConsoleWindow) { return 0; }
F(GetConsoleProcessList) { if (U32(1)) *P(u32, 0) = (u32)getpid(); return 1; }
F(SetConsoleScreenBufferSize) { return con_tty(c, arg(c, 0)) >= 0; }
F(SetConsoleWindowInfo) { return con_tty(c, arg(c, 0)) >= 0; }
F(SetConsoleActiveScreenBuffer) { return con_tty(c, arg(c, 0)) >= 0; }
F(GetCurrentConsoleFontEx) { return fail(c, E_HANDLE); }
F(SetCurrentConsoleFontEx) { return 1; }
AW(OutputDebugString) { STR(p, 0); if (trace_api && p) fprintf(stderr, "[debug] %s%s", p, *p && p[strlen(p) - 1] == '\n' ? "" : "\n"); return 0; }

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
static u64 st_shift(Cpu *c, int dir) { // theo múi giờ có hiệu lực ở đúng thời điểm đó
    const St *in = P(St, 1); if (!st_valid(in)) return fail(c, E_PARAM);
    u64 v = st_ft(in); struct tm m; time_t t = (time_t)(v / 10000000) - (time_t)EPOCH_1601;
    localtime_r(&t, &m);
    if (dir < 0) { t -= m.tm_gmtoff; localtime_r(&t, &m); }
    if (arg(c, 0)) m.tm_gmtoff = -(P(i32, 0)[0] * 60);
    *P(St, 2) = ft_st(v + (u64)(dir * (i64)m.tm_gmtoff * 10000000)); return 1;
}
F(SystemTimeToTzSpecificLocalTime) { return st_shift(c, 1); }
F(TzSpecificLocalTimeToSystemTime) { return st_shift(c, -1); }
F(CompareFileTime) { u64 a = ft_get(P(FT, 0)), b = ft_get(P(FT, 1)); return a < b ? BAD32 : a > b; }
F(FileTimeToDosDateTime) { St s = ft_st(ft_get(P(FT, 0))); if (s.year < 1980 || s.year > 2107) return fail(c, E_PARAM); *P(u16, 1) = (u16)((s.year - 1980) << 9 | s.month << 5 | s.day); *P(u16, 2) = (u16)(s.hour << 11 | s.min << 5 | s.sec / 2); return 1; }
F(DosDateTimeToFileTime) { u32 d = U32(0), t = U32(1); St s = { (u16)((d >> 9 & 127) + 1980), (u16)(d >> 5 & 15), 0, (u16)(d & 31), (u16)(t >> 11 & 31), (u16)(t >> 5 & 63), (u16)((t & 31) * 2), 0 }; if (!st_valid(&s)) return fail(c, E_PARAM); *P(FT, 2) = ft_make(st_ft(&s)); return 1; }
static u32 tz_info(u8 *o) {
    time_t t = time(NULL); struct tm m; localtime_r(&t, &m);
    memset(o, 0, 172);
    i32 bias = -(i32)(m.tm_gmtoff / 60);
    *(i32 *)o = bias; // giờ mùa hè đã gộp sẵn vào bias
    char n[32]; snprintf(n, sizeof n, "%s", m.tm_zone ? m.tm_zone : "UTC");
    a2w(n, -1, (u16 *)(o + 4), 32); a2w(n, -1, (u16 *)(o + 88), 32);
    return 0;
}
F(GetTimeZoneInformation) { return tz_info(P(u8, 0)); }
F(GetTimeZoneInformationForYear) { tz_info(P(u8, 2)); return 1; }
F(GetDynamicTimeZoneInformation) { u8 *o = P(u8, 0); memset(o, 0, 432); u32 r = tz_info(o); memcpy(o + 172, o + 4, 64); return r; }
F(QueryPerformanceCounter) { *P(u64, 0) = mono_100ns(); return 1; }
F(QueryPerformanceFrequency) { *P(u64, 0) = 10000000; return 1; }
F(QueryInterruptTime) { *P(u64, 0) = mono_100ns(); return 0; }
F(QueryUnbiasedInterruptTime) { *P(u64, 0) = mono_100ns(); return 1; }
F(GetTickCount) { return (u32)(mono_100ns() / 10000); }
F(GetTickCount64) { return mono_100ns() / 10000; }
F(GetSystemTimeAdjustment) { if (P(u32, 0)) *P(u32, 0) = 156250; if (P(u32, 1)) *P(u32, 1) = 156250; if (P(u32, 2)) *P(u32, 2) = 1; return 1; }

static const char *const day_name[] = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };
static const char *const month_name[] = { "January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December" };
static void picture(const char *f, const St *s, char *o, size_t cap, bool date) { // mẫu ngày giờ của Windows, phần chữ trong '...'
    size_t n = 0;
    #define OUT(...) (n += (size_t)snprintf(o + n, n < cap ? cap - n : 0, __VA_ARGS__), n = n < cap ? n : cap - 1)
    while (*f) {
        char ch = *f; int k = 0;
        if (ch == '\'') { for (f++; *f; f++) { if (*f == '\'') { if (f[1] != '\'') { f++; break; } f++; } OUT("%c", *f); } continue; }
        while (f[k] == ch) k++;
        if (date && ch == 'd') { if (k < 3) OUT(k == 1 ? "%d" : "%02d", s->day); else OUT("%.*s", k == 3 ? 3 : 20, day_name[s->dow % 7]); }
        else if (date && ch == 'M') { if (k < 3) OUT(k == 1 ? "%d" : "%02d", s->month); else OUT("%.*s", k == 3 ? 3 : 20, month_name[(s->month + 11) % 12]); }
        else if (date && ch == 'y') { if (k == 1) OUT("%d", s->year % 100); else if (k == 2) OUT("%02d", s->year % 100); else OUT("%04d", s->year); }
        else if (date && ch == 'g') OUT("A.D.");
        else if (!date && ch == 'h') OUT(k == 1 ? "%d" : "%02d", (s->hour + 11) % 12 + 1);
        else if (!date && ch == 'H') OUT(k == 1 ? "%d" : "%02d", s->hour);
        else if (!date && ch == 'm') OUT(k == 1 ? "%d" : "%02d", s->min);
        else if (!date && ch == 's') OUT(k == 1 ? "%d" : "%02d", s->sec);
        else if (!date && ch == 't') OUT("%.*s", k == 1 ? 1 : 2, s->hour < 12 ? "AM" : "PM");
        else { OUT("%.*s", k, f); }
        f += k;
    }
    o[n] = 0;
    #undef OUT
}
// Trả chữ theo lối NLS: độ dài kể cả số 0; cap 0 thì chỉ hỏi cỡ; thiếu chỗ thì lỗi 122
static u64 nls_out(Cpu *c, void *out, i32 cap, const char *s, bool w) {
    size_t n = (w ? a2w(s, -1, NULL, 0) : strlen(s)) + 1;
    if (!cap) return n;
    if (cap < 0 || !out) return fail(c, E_PARAM);
    if ((size_t)cap < n) return fail(c, E_SMALLBUF);
    if (w) a2w(s, -1, out, (size_t)cap); else memcpy(out, s, n);
    return n;
}
static u64 date_time(Cpu *c, bool date, u32 flags, const St *s, int fi, int oi, bool w) { // fi, oi: số thứ tự tham số mẫu và vùng ra
    STR(f, fi); char o[512]; St now;
    if (!s) { now = ft_st(now_ft() + (u64)(tz_off() * 10000000)); s = &now; }
    else if (date ? !st_valid(&(St){ s->year, s->month, 0, s->day, 0, 0, 0, 0 }) : s->hour > 23 || s->min > 59 || s->sec > 59) return fail(c, E_PARAM);
    else { now = *s; if (date) now.dow = ft_st(st_ft(&(St){ s->year, s->month, 0, s->day, 0, 0, 0, 0 })).dow; s = &now; }
    if (!f) f = date ? flags & 2 ? "dddd, MMMM d, yyyy" : flags & 8 ? "MMMM yyyy" : "M/d/yyyy" : flags & 8 ? flags & 2 ? "HH:mm" : "HH:mm:ss" : flags & 1 ? "h tt" : flags & 2 ? "h:mm tt" : "h:mm:ss tt";
    picture(f, s, o, sizeof o, date);
    return nls_out(c, P(void, oi), I32(oi + 1), o, w);
}
AW(GetDateFormat) { return date_time(c, true, U32(1), P(St, 2), 3, 4, w); }
AW(GetTimeFormat) { return date_time(c, false, U32(1), P(St, 2), 3, 4, w); }
F(GetDateFormatEx) { return date_time(c, true, U32(1), P(St, 2), 3, 4, true); }
F(GetTimeFormatEx) { return date_time(c, false, U32(1), P(St, 2), 3, 4, true); }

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
    for (i = 0; i < env_n && cmpi(env[i], s) < 0; i++) {}
    memmove(env + i + 1, env + i, (size_t)(env_n++ - i) * sizeof *env); env[i] = s;
}
static int cpu_count(void) { static int n; if (!n) { cpu_set_t s; n = sched_getaffinity(0, sizeof s, &s) ? 1 : CPU_COUNT(&s); if (n > 64) n = 64; if (n < 1) n = 1; } return n; }
extern char **environ;
static void env_init(void) {
    static const char *const d[] = { "ALLUSERSPROFILE", "C:\\ProgramData", "APPDATA", "C:\\Users\\vigil\\AppData\\Roaming", "CommonProgramFiles", "C:\\Program Files\\Common Files", "COMPUTERNAME", "VIGIL",
        "CommonProgramFiles(x86)", "C:\\Program Files (x86)\\Common Files", "CommonProgramW6432", "C:\\Program Files\\Common Files", "ComSpec", "C:\\Windows\\system32\\cmd.exe", "HOMEDRIVE", "C:", "HOMEPATH", "\\Users\\vigil",
        "LOCALAPPDATA", "C:\\Users\\vigil\\AppData\\Local", "LOGONSERVER", "\\\\VIGIL", "OS", "Windows_NT", "Path", "C:\\Windows\\system32;C:\\Windows", "PATHEXT", ".COM;.EXE;.BAT;.CMD",
        "PROCESSOR_ARCHITECTURE", "AMD64", "PROCESSOR_IDENTIFIER", "Intel64 Family 6 Model 23 Stepping 10, GenuineIntel", "PROCESSOR_LEVEL", "6", "PROCESSOR_REVISION", "170a", "ProgramData", "C:\\ProgramData",
        "ProgramFiles", "C:\\Program Files", "ProgramFiles(x86)", "C:\\Program Files (x86)", "ProgramW6432", "C:\\Program Files", "PUBLIC", "C:\\Users\\Public", "SESSIONNAME", "Console", "SystemDrive", "C:",
        "SystemRoot", "C:\\Windows", "TEMP", "C:\\Users\\vigil\\AppData\\Local\\Temp", "TMP", "C:\\Users\\vigil\\AppData\\Local\\Temp", "USERDOMAIN", "VIGIL", "USERNAME", "vigil", "USERPROFILE", "C:\\Users\\vigil", "windir", "C:\\Windows" };
    char n[16]; root_dir();
    for (size_t i = 0; i < sizeof d / sizeof *d; i += 2) env_put(d[i], d[i + 1]);
    snprintf(n, sizeof n, "%d", cpu_count()); env_put("NUMBER_OF_PROCESSORS", n);
    // biến của máy có tiền tố VGENV_ được chuyển vào chương trình; DXVK_ và VKD3D_ thì chuyển nguyên
    for (char **e = environ; e && *e; e++) {
        bool own = !strncmp(*e, "VGENV_", 6), dx = !strncmp(*e, "DXVK_", 5) || !strncmp(*e, "VKD3D_", 6);
        if (!own && !dx) continue;
        char *s = strdup(*e + (own ? 6 : 0)), *q = strchr(s, '=');
        if (q && q > s) { *q = 0; env_put(s, q + 1); }
        free(s);
    }
}
static void env_lock(void) { static pthread_once_t once = PTHREAD_ONCE_INIT; pthread_once(&once, env_init); LOCK(env_mu); }
char *env_dup(const char *name) { env_lock(); int i = env_find(name, strlen(name)); char *r = i >= 0 ? strdup(env[i] + strlen(name) + 1) : NULL; UNLOCK(env_mu); return r; }
bool env_set(const char *name, const char *v) { if (!*name || strchr(name + 1, '=')) return false; env_lock(); bool had = env_find(name, strlen(name)) >= 0; env_put(name, v); UNLOCK(env_mu); return v || had; }
AW(GetEnvironmentVariable) {
    STR(n, 0); char *v = n ? env_dup(n) : NULL;
    if (!v) return fail(c, E_NOENV);
    set_err(c, 0); u32 r = str_out(P(void, 1), U32(2), v, w); free(v); return r;
}
AW(SetEnvironmentVariable) {
    STR(n, 0); if (!n || !*n || strchr(n + 1, '=')) return fail(c, E_PARAM);
    char *v = w ? arg(c, 1) ? w2a_dup(P(u16, 1), -1) : NULL : P(char, 1);
    bool ok = env_set(n, v); if (w) free(v);
    return ok ? 1 : fail(c, E_NOENV);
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
AW(ExpandEnvironmentStrings) { char *s = w ? w2a_dup(P(u16, 0), -1) : strdup(P(char, 0)), *o = env_expand(s); u32 cap = U32(2), r = str_out(P(void, 1), cap, o, w); free(s); free(o); return r < cap ? r + 1 : r; } // luôn kể số 0
static void temp_dir(char *o, size_t cap) { char *t = env_dup("TMP"); if (!t) t = env_dup("TEMP"); snprintf(o, cap, "%s", t ? t : "C:\\Windows\\Temp"); free(t); size_t n = strlen(o); if (n && !is_sep(o[n - 1]) && n + 1 < cap) strcpy(o + n, "\\"); }
AW(GetTempPath) { char t[PMAX]; temp_dir(t, sizeof t); return str_out(P(void, 1), U32(0), t, w); }
AW(GetTempPath2) { char t[PMAX]; temp_dir(t, sizeof t); return str_out(P(void, 1), U32(0), t, w); }
AW(GetTempFileName) {
    STR(d, 0); STR(p, 1); u32 u = U32(2) & 0xffff; char t[PMAX * 2], h[PMAX]; struct stat st;
    if (!host_of(c, d, h)) return 0;
    if (stat(h, &st) || !S_ISDIR(st.st_mode)) return fail(c, E_NOTADIR);
    size_t n = strlen(d); const char *sep = n && is_sep(d[n - 1]) ? "" : "\\"; bool make = !u;
    if (make) u = (u32)(mono_100ns() / 10000) & 0xffff;
    for (int i = 0; i < 65536; i++, u = (u + 1) & 0xffff) {
        if (!u) continue;
        snprintf(t, sizeof t, "%s%s%.3s%X.tmp", d, sep, p ? p : "", u);
        if (!make) break;
        if (!host_of(c, t, h)) return 0;
        int fd = open(h, O_CREAT | O_EXCL | O_WRONLY | O_CLOEXEC, 0666);
        if (fd >= 0) { close(fd); break; }
        if (errno != EEXIST) return fail(c, path_err(h));
    }
    str_out(P(void, 3), 260, t, w); return u;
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
AW(GetComputerName) { return comp_name(c, w, 0, 0); }
AW(GetComputerNameEx) { return comp_name(c, w, I32(0), 1); }
AW(GetUserName) { return name_out(c, "vigil", w, 0, 1, true); }
AW(GetUserNameEx) { return name_out(c, "VIGIL\\vigil", w, 1, 2, false); }

// ======== tiến trình và hệ thống ========

_Noreturn void process_exit(u32 code) {
    static _Atomic int once; bool first = !atomic_exchange(&once, 1);
    extern void crt_stdio_flush(void), gui_exit_report(void), main_report(void);
    // báo cho DLL biết tiến trình đóng, trừ khi đang chết vì ngoại lệ (mã 0xC...)
    if (first && self && code >> 30 != 3) modules_attach(self, 0);
    if (first) { crt_stdio_flush(); gui_exit_report(); main_report(); }
    fflush(NULL);
    if (tty_changed) tcsetattr(0, TCSANOW, &tty_saved);
    log_api("process_exit %u (0x%x)", code, code);
    _exit(code & 255 ? (int)(code & 255) : code ? 1 : 0); // Linux chỉ giữ 8 bit
}
static u64 start_ft;
__attribute__((constructor)) static void start_init(void) { start_ft = now_ft(); }
F(ExitProcess) { process_exit(U32(0)); }
F(TerminateProcess) {
    Obj *o = handle_get(arg(c, 0), OBJ_PROCESS); if (!o) return 0;
    if (o != &process_obj) { obj_put(o); return fail(c, E_ACCESS); }
    log_api("TerminateProcess %x", U32(1));
    fflush(NULL); if (tty_changed) tcsetattr(0, TCSANOW, &tty_saved);
    _exit(U32(1) & 255 ? (int)(U32(1) & 255) : U32(1) ? 1 : 0);
}
F(GetCurrentProcess) { return ~0ull; }
F(GetCurrentProcessId) { return (u32)getpid(); }
F(GetProcessId) { Obj *o = handle_get(arg(c, 0), OBJ_PROCESS); if (!o) return 0; obj_put(o); return (u32)getpid(); }
F(OpenProcess) { return U32(2) == (u32)getpid() ? handle_new(obj_ref(&process_obj)) : fail(c, E_PARAM); }
F(GetExitCodeProcess) { Obj *o = handle_get(arg(c, 0), OBJ_PROCESS); if (!o) return 0; obj_put(o); *P(u32, 1) = 259; return 1; } // STILL_ACTIVE
AW(CreateProcess) { STR(p, 0); STR(l, 1); fprintf(stderr, "[vigil] CreateProcess chưa có: %s %s\n", p ? p : "", l ? l : ""); return fail(c, E_NOTSUPPORTED); }
typedef struct { u32 cb, pad; u64 reserved, desktop, title; u32 v[8]; u16 show, cb2; u32 pad2; u64 reserved2, in, out, err; } StartupInfo;
_Static_assert(sizeof(StartupInfo) == 104, "STARTUPINFO");
static u64 startup_info(Cpu *c, bool w) {
    static u16 dw[16], tw[1024]; static const char da[] = "Winsta0\\Default"; const char *t = main_module ? main_module->path : "";
    StartupInfo *s = P(StartupInfo, 0); memset(s, 0, sizeof *s); s->cb = sizeof *s;
    if (w && !dw[0]) { a2w(t, -1, tw, 1024); a2w(da, -1, dw, 16); }
    s->desktop = w ? (u64)dw : (u64)da; s->title = w ? (u64)tw : (u64)t;
    return 0;
}
F(GetStartupInfoA) { return startup_info(c, false); }
F(GetStartupInfoW) { return startup_info(c, true); }
F(GetCommandLineA) { return (u64)(cmdline_utf8 ? cmdline_utf8 : ""); }
F(GetCommandLineW) { static u16 *_Atomic w; if (!w) w = a2w_dup(cmdline_utf8 ? cmdline_utf8 : ""); return (u64)w; }
F(IsDebuggerPresent) { return 0; }
F(CheckRemoteDebuggerPresent) { *P(u32, 1) = 0; return 1; }
F(GetProcessHandleCount) { *P(u32, 1) = slot_cap; return 1; }
F(GetProcessVersion) { return 0x60000; }
static u32 err_mode;
F(SetErrorMode) { u32 o = err_mode; err_mode = U32(0); return o; }
F(GetErrorMode) { return err_mode; }
F(SetThreadErrorMode) { if (P(u32, 1)) *P(u32, 1) = err_mode; return 1; }
F(GetThreadErrorMode) { return err_mode; }
F(GetLastError) { return get_err(c); }
F(SetLastError) { set_err(c, U32(0)); return 0; }
F(GetProcessTimes) {
    struct rusage r; getrusage(RUSAGE_SELF, &r);
    ft_put(P(FT, 1), start_ft); ft_put(P(FT, 2), 0);
    ft_put(P(FT, 3), (u64)r.ru_stime.tv_sec * 10000000 + (u64)r.ru_stime.tv_usec * 10); ft_put(P(FT, 4), (u64)r.ru_utime.tv_sec * 10000000 + (u64)r.ru_utime.tv_usec * 10);
    return 1;
}
F(GetSystemTimes) {
    u64 idle = 0, k = 0, u = 0; unsigned long long a, n, s, i; FILE *f = fopen("/proc/stat", "r");
    if (f) { if (fscanf(f, "cpu %llu %llu %llu %llu", &a, &n, &s, &i) == 4) { u = (a + n) * 100000; k = (s + i) * 100000; idle = i * 100000; } fclose(f); }
    ft_put(P(FT, 0), idle); ft_put(P(FT, 1), k); ft_put(P(FT, 2), u); return 1;
}
static u64 mem_counters(Cpu *c, int i) {
    u64 *o = P(u64, i), rss = 0; u32 cb = U32(i + 1); unsigned long long size = 0, res = 0; struct rusage r;
    if (cb < 72) return fail(c, E_SMALLBUF);
    FILE *f = fopen("/proc/self/statm", "r"); if (f) { if (fscanf(f, "%llu %llu", &size, &res) != 2) res = 0; fclose(f); }
    getrusage(RUSAGE_SELF, &r); rss = res * host_page();
    memset(o, 0, cb < 80 ? 72 : 80);
    ((u32 *)o)[0] = cb < 80 ? 72 : 80; ((u32 *)o)[1] = (u32)r.ru_minflt;
    o[1] = (u64)r.ru_maxrss * 1024; o[2] = rss; o[7] = rss; o[8] = o[1]; if (cb >= 80) o[9] = rss;
    return 1;
}
F(GetProcessMemoryInfo) { return mem_counters(c, 1); }
static u64 cpu_mask(void) { int n = cpu_count(); return n >= 64 ? ~0ull : (1ull << n) - 1; }
F(GetProcessAffinityMask) { *P(u64, 1) = *P(u64, 2) = cpu_mask(); return 1; }
F(SetProcessAffinityMask) { return arg(c, 1) & cpu_mask() ? 1 : fail(c, E_PARAM); }
static u32 prio_class = 0x20;
F(GetPriorityClass) { return prio_class; }
F(SetPriorityClass) { u32 p = U32(1); if (p == 0x100000 || p == 0x200000) return 1; prio_class = p; return 1; }
F(SetProcessPriorityBoost) { return 1; }
F(GetProcessPriorityBoost) { *P(u32, 1) = 0; return 1; }
F(SetProcessWorkingSetSize) { return 1; }
F(GetProcessWorkingSetSize) { *P(u64, 1) = 200 * 1024; *P(u64, 2) = 1380 * 1024; return 1; }
F(ProcessIdToSessionId) { *P(u32, 1) = 1; return 1; }
F(WTSGetActiveConsoleSessionId) { return 1; }
F(SetProcessShutdownParameters) { return 1; }
F(SetProcessInformation) { return 1; }
F(GetProcessMitigationPolicy) { memset(P(void, 2), 0, arg(c, 3)); return 1; }
F(SetProcessMitigationPolicy) { return 1; }
F(SetProcessDEPPolicy) { return 1; }
F(GetSystemDEPPolicy) { return 1; }
F(RegisterApplicationRestart) { return 0; }
F(SetThreadExecutionState) { static _Atomic u32 s = 0x80000000u; u32 n = U32(0); return n & 0x80000000u ? atomic_exchange(&s, n) : s; }
F(GetSystemPowerStatus) { u8 *o = P(u8, 0); memset(o, 0, 12); o[0] = 1; o[1] = 128; o[2] = 255; ((u32 *)o)[1] = ((u32 *)o)[2] = ~0u; return 1; }

typedef struct { u16 arch, r; u32 page; u64 min, max, mask; u32 n, type, gran; u16 level, rev; } SysInfo;
_Static_assert(sizeof(SysInfo) == 48, "SYSTEM_INFO");
F(GetSystemInfo) { *P(SysInfo, 0) = (SysInfo){ 9, 0, 4096, 0x10000, 0x7FFFFFFEFFFF, cpu_mask(), (u32)cpu_count(), 8664, 65536, 6, 0x170a }; return 0; }
#define f_GetNativeSystemInfo f_GetSystemInfo
static void mem_info(u64 *total, u64 *avail, u64 *swap) {
    char l[128]; unsigned long long v; FILE *f = fopen("/proc/meminfo", "r"); u64 sf = 0; *total = 4ull << 30; *avail = 2ull << 30; *swap = 0;
    while (f && fgets(l, sizeof l, f)) {
        if (sscanf(l, "MemTotal: %llu", &v) == 1) *total = v << 10;
        else if (sscanf(l, "MemAvailable: %llu", &v) == 1) *avail = v << 10;
        else if (sscanf(l, "SwapFree: %llu", &v) == 1) sf = v << 10;
    }
    if (f) fclose(f);
    *swap = sf;
}
F(GlobalMemoryStatusEx) {
    u32 *o = P(u32, 0); u64 t, a, s, *q = (u64 *)o; if (o[0] != 64) return fail(c, E_PARAM);
    mem_info(&t, &a, &s); o[1] = (u32)(100 - a * 100 / t);
    q[1] = t; q[2] = a; q[3] = t + s; q[4] = a + s; q[5] = 0x7FFFFFFE0000; q[6] = 0x7FFF00000000; q[7] = 0; return 1;
}
F(GlobalMemoryStatus) { u32 *o = P(u32, 0); u64 t, a, s, *q = (u64 *)o; mem_info(&t, &a, &s); o[0] = 56; o[1] = (u32)(100 - a * 100 / t); q[1] = t; q[2] = a; q[3] = t + s; q[4] = a + s; q[5] = 0x7FFFFFFE0000; q[6] = 0x7FFF00000000; return 0; }
F(GetPhysicallyInstalledSystemMemory) { u64 t, a, s; mem_info(&t, &a, &s); *P(u64, 0) = round_up(t, 1ull << 30) >> 10; return 1; }
F(GetCurrentProcessorNumber) { int n = sched_getcpu(); return n < 0 ? 0 : (u32)n % (u32)cpu_count(); }
F(GetCurrentProcessorNumberEx) { int n = sched_getcpu(); *P(u32, 0) = (n < 0 ? 0 : (u32)n % (u32)cpu_count()) << 16; return 0; }
F(GetActiveProcessorCount) { return (u32)cpu_count(); }
F(GetMaximumProcessorCount) { return (u32)cpu_count(); }
F(GetActiveProcessorGroupCount) { return 1; }
F(GetMaximumProcessorGroupCount) { return 1; }
F(GetNumaHighestNodeNumber) { *P(u32, 0) = 0; return 1; }
F(GetNumaNodeProcessorMask) { *P(u64, 1) = cpu_mask(); return 1; }
F(GetNumaProcessorNode) { *P(u8, 1) = 0; return 1; }
F(GetLogicalProcessorInformation) { // 32 byte mỗi dòng
    u32 n = (u32)cpu_count(), need = (n * 3 + 3) * 32; u64 *o = P(u64, 0);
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
    return U32(0) < 64 && (yes >> U32(0) & 1);
}
F(IsWow64Process) { *P(u32, 1) = 0; return 1; }
F(IsWow64Process2) { *P(u16, 1) = 0; if (P(u16, 2)) *P(u16, 2) = 0x8664; return 1; }
F(Wow64DisableWow64FsRedirection) { return fail(c, E_FUNCTION); }
F(Wow64RevertWow64FsRedirection) { return fail(c, E_FUNCTION); }
enum { WIN_BUILD = 19045 };
F(GetVersion) { return (u32)WIN_BUILD << 16 | 10; }
static void ver_fill(u32 *o, bool w) { // OSVERSIONINFO(EX)
    bool ex = o[0] >= (w ? 284u : 156u);
    o[1] = 10; o[2] = 0; o[3] = WIN_BUILD; o[4] = 2;
    u8 *e = (u8 *)(o + 5) + (w ? 256 : 128); memset(o + 5, 0, w ? 256 : 128);
    if (ex) { memset(e, 0, 8); *(u16 *)(e + 4) = 0x100; e[6] = 1; }
}
AW(GetVersionEx) { u32 *o = P(u32, 0); if (o[0] < (w ? 276u : 148u)) return fail(c, E_SMALLBUF); ver_fill(o, w); return 1; }
F(RtlGetVersion) { ver_fill(P(u32, 0), true); return 0; }
F(RtlGetNtVersionNumbers) { if (P(u32, 0)) *P(u32, 0) = 10; if (P(u32, 1)) *P(u32, 1) = 0; if (P(u32, 2)) *P(u32, 2) = 0xF0000000u | WIN_BUILD; return 0; }
F(VerSetConditionMask) { u64 m = arg(c, 0); for (int i = 0; i < 8; i++) if (U32(1) >> i & 1) { m |= (u64)(U32(2) & 7) << (i * 3); break; } return m | 1ull << 63; }
static bool ver_check(const u32 *v, u32 type, u64 mask, bool w) {
    const u8 *e = (const u8 *)(v + 5) + (w ? 256 : 128);
    #define COND(i) ((u32)(mask >> ((i) * 3)) & 7)
    #define TEST_(i, have, want) do { u32 k_ = COND(i); i64 a_ = (have), b_ = (want); if (!(k_ == 1 ? a_ == b_ : k_ == 2 ? a_ > b_ : k_ == 3 ? a_ >= b_ : k_ == 4 ? a_ < b_ : k_ == 5 ? a_ <= b_ : k_ == 6 ? (a_ & b_) == b_ : (a_ & b_) != 0)) return false; } while (0)
    if (type & 0x80) TEST_(7, 1, e[6]);
    if (type & 4) TEST_(2, WIN_BUILD, v[3]);
    if (type & 8) TEST_(3, 2, v[4]);
    if (type & 0x40) { if (COND(6) == 6 ? (0x100 & *(const u16 *)(e + 4)) != *(const u16 *)(e + 4) : !(0x100 & *(const u16 *)(e + 4))) return false; }
    // số chính, phụ, bản vá so theo thứ tự: phần trước đã khác thì khỏi so phần sau
    static const u32 have[4] = { 10, 0, 0, 0 }; const u32 want[4] = { v[1], v[2], *(const u16 *)e, *(const u16 *)(e + 2) }; static const u8 bit[4] = { 1, 0, 5, 4 };
    for (int i = 0; i < 4; i++) if (type >> bit[i] & 1) { if (have[i] != want[i] || i == 3 || !(type & (i == 0 ? 0x31u : i == 1 ? 0x30u : 0x10u))) { TEST_(bit[i], have[i], want[i]); if (have[i] != want[i]) break; } }
    return true;
}
AW(VerifyVersionInfo) { return ver_check(P(u32, 0), U32(1), arg(c, 2), w) ? 1 : fail(c, E_OLDWIN); }
F(RtlVerifyVersionInfo) { return ver_check(P(u32, 0), U32(1), arg(c, 2), true) ? 0 : 0xC0000059; }
F(GetProductInfo) { *P(u32, 4) = 0x30; return 1; }
F(GetCurrentPackageId) { return 15700; }
F(GetCurrentPackageFullName) { return 15700; }
F(GetCurrentPackageFamilyName) { return 15700; }
AW(GetFirmwareEnvironmentVariable) { return fail(c, E_FUNCTION); }
F(GetFirmwareType) { *P(u32, 0) = 2; return 1; }
F(GetSystemFirmwareTable) { return 0; }
F(EncodePointer) { return arg(c, 0) ? arg(c, 0) ^ 0x5647000000005647ull : 0x5647ull << 48; }
F(DecodePointer) { u64 v = arg(c, 0); return v == 0x5647ull << 48 ? 0 : v ^ 0x5647000000005647ull; }
#define f_RtlEncodePointer f_EncodePointer
#define f_RtlDecodePointer f_DecodePointer
#define f_EncodeSystemPointer f_EncodePointer
#define f_DecodeSystemPointer f_DecodePointer
F(EncodeRemotePointer) { *P(u64, 2) = arg(c, 1); return 0; }
F(DecodeRemotePointer) { *P(u64, 2) = arg(c, 1); return 0; }
AW(SetDllDirectory) { return 1; }
AW(GetDllDirectory) { if (U32(0)) { if (w) *P(u16, 1) = 0; else *P(char, 1) = 0; } return 0; }
F(SetDefaultDllDirectories) { return 1; }
F(AddDllDirectory) { return 1; }
F(RemoveDllDirectory) { return 1; }
F(SetSearchPathMode) { return 1; }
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
    else { char *p = env_dup("PATH"); Module *m = main_module; char own[1024] = ""; if (m) { snprintf(own, sizeof own, "%s", m->path); char *s = strrchr(own, '\\'); if (s) *s = 0; } snprintf(list, sizeof list, "%s;.;C:\\Windows\\system32;C:\\Windows;%.8000s", own, p ? p : ""); free(p); }
    for (char *s = list, *e;; s = e + 1) {
        e = s + strcspn(s, ";"); bool last = !*e; *e = 0;
        snprintf(t, sizeof t, "%s%s%s", s, *s && !is_sep(e[-1]) ? "\\" : "", n);
        if (path_host(t, h, sizeof h) && !stat(h, &st) && !S_ISDIR(st.st_mode) && path_full(t, f, sizeof f)) {
            u32 r = str_out(P(void, 4), U32(3), f, w);
            if (P(u64, 5) && r < U32(3)) { char *b = strrchr(f, '\\'); *b = 0; *P(u64, 5) = arg(c, 4) + (w ? (a2w(f, -1, NULL, 0) + 1) * 2 : strlen(f) + 1); }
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
    { 1460, "This operation returned because the timeout period expired." }, { 1812, "The specified image file did not contain a resource section." }, { 1813, "The specified resource type cannot be found in the image file." }, { 1814, "The specified resource name cannot be found in the image file." }, { 2000, "The pixel format is invalid." },
    { 10013, "An attempt was made to access a socket in a way forbidden by its access permissions." }, { 10022, "An invalid argument was supplied." }, { 10035, "A non-blocking socket operation could not be completed immediately." }, { 10048, "Only one usage of each socket address (protocol/network address/port) is normally permitted." },
    { 10054, "An existing connection was forcibly closed by the remote host." }, { 10060, "A connection attempt failed because the connected party did not properly respond after a period of time, or established connection failed because connected host has failed to respond." }, { 10061, "No connection could be made because the target machine actively refused it." }, { 11001, "No such host is known." },
    { 0x80004001, "Not implemented" }, { 0x80004002, "No such interface supported" }, { 0x80004003, "Invalid pointer" }, { 0x80004005, "Unspecified error" }, { 0x8000FFFF, "Catastrophic failure" }, { 0x80040154, "Class not registered" }, { 0x800401F0, "CoInitialize has not been called." },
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
AW(FormatMessage) {
    u32 fl = U32(0), cap = U32(5), width = fl & 0xFF; char *own = NULL; const char *src; Text t = { 0 };
    if ((fl & 0x100) && !arg(c, 4)) return fail(c, E_PARAM);
    if (fl & 0x400) { src = w ? (own = w2a_dup(P(u16, 1), -1)) : P(char, 1); }
    else {
        src = fl & 0x1000 ? message_text(U32(2)) : NULL; // bảng thông điệp trong module chưa đọc
        if (!src) return fail(c, 317);
        own = malloc(strlen(src) + 3); sprintf(own, "%s\r\n", src); src = own;
    }
    u64 *args = P(u64, 6); if (args && !(fl & 0x2000)) args = *(u64 **)args; // va_list của Windows là con trỏ tới mảng ô 8 byte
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
            for (size_t j = 0; j < sn && so < 24; j++) if (spec[j] == '*') so += (size_t)snprintf(sb + so, sizeof sb - so, "%d", (int)args[i - 1 + extra++]); else sb[so++] = spec[j];
            insert_arg(&t, args[i - 1 + extra], sb, so, w);
            continue;
        }
        if (k >= '1' && k <= '9') { text_add(&t, p, 2); p += 2; continue; }
        p += 2;
        if (k == '0') break;
        if (k == 'n') text_add(&t, "\r\n", 2); else if (k == 'r') text_add(&t, "\r", 1); else if (k == 't') text_add(&t, "\t", 1); else text_add(&t, &k, 1);
    }
    free(own);
    size_t n = w ? a2w(t.s, -1, NULL, 0) : t.n; u64 out = arg(c, 4);
    if (fl & 0x100) { out = (u64)heap_alloc(&proc_heap, ((n + 1 > cap ? n + 1 : cap)) * (w ? 2 : 1), true); *P(u64, 4) = out; }
    else if (n + 1 > cap) { free(t.s); return fail(c, E_SMALLBUF); }
    if (w) a2w(t.s, -1, (u16 *)out, n + 1); else memcpy((void *)out, t.s, n + 1);
    free(t.s);
    return n;
}

// ======== NLS ========

static const u16 cp1252_hi[32] = { 0x20AC, 0x81, 0x201A, 0x192, 0x201E, 0x2026, 0x2020, 0x2021, 0x2C6, 0x2030, 0x160, 0x2039, 0x152, 0x8D, 0x17D, 0x8F, 0x90, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x2DC, 0x2122, 0x161, 0x203A, 0x153, 0x9D, 0x17E, 0x178 };
enum { CP_BAD, CP_U8, CP_1252, CP_LATIN1, CP_ASCII };
static int cp_kind(u32 cp) {
    switch (cp) {
    case 0: case 1: case 2: case 3: case 65001: return CP_U8;
    case 1252: case 1250: case 1251: case 1253: case 1254: case 1257: case 1258: case 437: case 850: return CP_1252; // chỉ có bảng 1252, các bảng khác đúng phần ASCII
    case 28591: return CP_LATIN1;
    case 20127: return CP_ASCII;
    default: return CP_BAD;
    }
}
F(MultiByteToWideChar) {
    int k = cp_kind(U32(0)); const char *s = P(char, 2); i32 n = I32(3), cap = I32(5); u16 *o = P(u16, 4); bool bad = false; size_t put = 0, need;
    if (k == CP_BAD || !s || !n || cap < 0 || (cap && !o) || (void *)s == (void *)o) return fail(c, E_PARAM);
    if (U32(1) & ~0xFu || (k == CP_U8 && U32(0) == 65001 && (U32(1) & ~8u))) return fail(c, E_BADFLAGS);
    size_t len = n < 0 ? strlen(s) + 1 : (size_t)n;
    if (k == CP_U8) need = dec8(s, len, cap ? o : NULL, (size_t)cap, &put, &bad);
    else { need = len; for (size_t i = 0; i < len && i < (size_t)cap; i++) { u8 b = (u8)s[i]; o[i] = k == CP_1252 && b - 0x80u < 32 ? cp1252_hi[b - 0x80] : k == CP_ASCII ? b & 127 : b; } }
    if (bad && (U32(1) & 8)) return fail(c, E_NOUNICODE);
    if (cap && need > (size_t)cap) return fail(c, E_SMALLBUF);
    return need;
}
F(WideCharToMultiByte) {
    int k = cp_kind(U32(0)); u32 fl = U32(1); const u16 *s = P(u16, 2); i32 n = I32(3), cap = I32(5); char *o = P(char, 4); bool bad = false; size_t put = 0, need;
    if (k == CP_BAD || !s || !n || cap < 0 || (cap && !o) || (void *)s == (void *)o) return fail(c, E_PARAM);
    if (k == CP_U8 && U32(0) == 65001 && (fl & ~0x80u)) return fail(c, E_BADFLAGS);
    if (k == CP_U8 && U32(0) == 65001 && (arg(c, 6) || arg(c, 7))) return fail(c, E_PARAM);
    size_t len = n < 0 ? wlen(s) + 1 : (size_t)n;
    if (k == CP_U8) need = enc8(s, len, cap ? o : NULL, (size_t)cap, &put, &bad);
    else {
        char def = P(char, 6) ? *P(char, 6) : '?'; need = len;
        for (size_t i = 0; i < len; i++) {
            u16 u = s[i]; int b = -1;
            if (u < 0x80 || (k != CP_ASCII && u >= 0xA0 && u < 0x100) || (k == CP_LATIN1 && u < 0x100)) b = u;
            else if (k == CP_1252) for (int j = 0; j < 32; j++) if (cp1252_hi[j] == u) b = 0x80 + j;
            if (b < 0) bad = true;
            if (i < (size_t)cap) o[i] = b < 0 ? def : (char)b;
        }
    }
    if (bad && (fl & 0x80) && k == CP_U8) return fail(c, E_NOUNICODE);
    if (P(u32, 7)) *P(u32, 7) = bad;
    if (cap && need > (size_t)cap) return fail(c, E_SMALLBUF);
    return need;
}
F(GetACP) { return 65001; }
F(GetOEMCP) { return 65001; }
F(IsValidCodePage) { return U32(0) > 3 && cp_kind(U32(0)) != CP_BAD; }
static bool cp_info(u32 cp, u8 *o) { // CPINFO 20 byte
    int k = cp_kind(cp); if (k == CP_BAD) return false;
    memset(o, 0, 20); *(u32 *)o = k == CP_U8 ? 4 : 1; o[4] = '?'; return true;
}
F(GetCPInfo) { return cp_info(U32(0), P(u8, 1)) ? 1 : fail(c, E_PARAM); }
AW(GetCPInfoEx) {
    u8 *o = P(u8, 2); u32 cp = U32(0); if (!cp_info(cp, o)) return fail(c, E_PARAM);
    if (cp < 4) cp = 65001;
    *(u16 *)(o + 18) = '?'; *(u32 *)(o + 20) = cp; char n[40]; snprintf(n, sizeof n, "%u", cp); str_out(o + 24, 260, n, w); return 1;
}
F(IsDBCSLeadByte) { return 0; }
F(IsDBCSLeadByteEx) { return 0; }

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
    if (u == 0xA0 || u == 0x3000 || (u >= 0x2000 && u <= 0x200A) || u == 0x202F) return 0x248;
    if (u == 0x2028 || u == 0x2029) return 0x228;
    if (lo_delta[u]) return 0x301;
    if (up_delta[u] || u == 0xDF || u == 0x138 || u == 0x149 || u == 0xB5) return 0x302;
    if (u == 0xAA || u == 0xBA) return 0x302;
    if (u < 0xC0 || u == 0xD7 || u == 0xF7) return 0x210;
    if (u >= 0x300 && u < 0x370) return 0x200;
    if ((u >= 0x2010 && u < 0x2070) || (u >= 0x20A0 && u < 0x20D0) || (u >= 0x2190 && u < 0x2C00) || (u >= 0x3001 && u < 0x3005) || (u >= 0x3008 && u < 0x3012)) return 0x210;
    if (u >= 0xE000 && u < 0xF900) return 0x200;
    if (u >= 0xD800 && u < 0xE000) return 0x200;
    return 0x300; // phần còn lại coi là chữ
}
static void string_type(u32 kind, const u16 *s, size_t n, u16 *o) {
    for (size_t i = 0; i < n; i++) {
        u16 u = s[i], t = ctype1(u);
        if (kind == 2) t = t & 0x100 ? u >= 0x590 && u < 0x700 ? 2 : 1 : t & 4 ? 3 : t & 0x40 ? 10 : t & 8 ? 9 : t & 0x10 ? 11 : 0;
        else if (kind == 4) t = (u16)((t & 0x100 ? 0x8000 : 0) | (t & 0x10 ? 8 : 0) | (u >= 0x4E00 && u < 0xA000 ? 0x100 : 0) | (u >= 0x3040 && u < 0x30A0 ? 0x20 : u >= 0x30A0 && u < 0x3100 ? 0x10 : 0) | (u >= 0x300 && u < 0x370 ? 1 : 0));
        o[i] = t;
    }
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

// So chuỗi theo lối "từ điển": trọng số chính là chữ không dấu, rồi tới dấu, rồi tới hoa thường (thường đứng trước)
static u16 base_letter(u16 u) {
    static const char lat[] = "aaaaaaaceeeeiiiidnooooo*ouuuuypsaaaaaaaceeeeiiiidnooooo/ouuuuypy"; // C0..FF
    static const char ext[] = "aaaaaaccccccccddddeeeeeeeeeegggggggghhhhiiiiiiiiiiiijjkkkllllllllllnnnnnnnnnoooooooorrrrrrssssssssttttttuuuuuuuuuuuuwwyyyzzzzzzs"; // 100..17F
    _Static_assert(sizeof lat == 65 && sizeof ext == 129, "bảng chữ gốc");
    if (u < 0xC0) return u;
    if (u < 0x100) return (u8)lat[u - 0xC0];
    if (u < 0x180) return (u8)ext[u - 0x100];
    if (u == 0x1A0 || u == 0x1A1) return 'o';
    if (u == 0x1AF || u == 0x1B0) return 'u';
    if (u >= 0x1EA0 && u < 0x1EB8) return 'a';
    if (u >= 0x1EB8 && u < 0x1EC8) return 'e';
    if (u >= 0x1EC8 && u < 0x1ECC) return 'i';
    if (u >= 0x1ECC && u < 0x1EE4) return 'o';
    if (u >= 0x1EE4 && u < 0x1EF2) return 'u';
    if (u >= 0x1EF2 && u < 0x1EFA) return 'y';
    return u;
}
static u32 weight(u16 u) { u16 b = base_letter(lo16(u)), t = ctype1(b); return (t & 0x100 ? 0x30000u : t & 4 ? 0x20000u : t & 0x48 ? 0x100u : t & 0x10 ? 0x10000u : 0) + b; }
static int collate(const u16 *a, size_t n, const u16 *b, size_t m, u32 fl) { // 1 nhỏ hơn, 2 bằng, 3 lớn hơn
    size_t i = 0, k = 0; int accent = 0, kase = 0;
    bool nocase = fl & 0x11, nomark = fl & 0x22, nosym = fl & 4;
    for (;;) {
        while (i < n && ((a[i] >= 0x300 && a[i] < 0x370) || !a[i] || (nosym && (ctype1(a[i]) & 0x18)))) { if (!accent && a[i] >= 0x300) accent = 1; i++; }
        while (k < m && ((b[k] >= 0x300 && b[k] < 0x370) || !b[k] || (nosym && (ctype1(b[k]) & 0x18)))) { if (b[k] >= 0x300) accent = accent == 1 ? 0 : accent ? accent : -1; k++; }
        if (i >= n || k >= m) break;
        u32 x = weight(a[i]), y = weight(b[k]);
        if (x != y) return x < y ? 1 : 3;
        u16 la = lo16(a[i]), lb = lo16(b[k]);
        if (!accent && la != lb) accent = la < lb ? -1 : 1;
        if (!kase && a[i] != b[k] && la == lb) kase = a[i] == la ? -1 : 1;
        i++; k++;
    }
    if (i < n || k < m) return k < m ? 1 : 3;
    if (accent && !nomark) return accent < 0 ? 1 : 3;
    if (kase && !nocase) return kase < 0 ? 1 : 3;
    return 2;
}
static u64 compare_w(Cpu *c, u32 fl, const u16 *a, i32 n, const u16 *b, i32 m) { if (!a || !b) return fail(c, E_PARAM); return (u64)collate(a, n < 0 ? wlen(a) : (size_t)n, b, m < 0 ? wlen(b) : (size_t)m, fl); }
static u64 compare_a(Cpu *c, u32 fl, const char *a, i32 n, const char *b, i32 m) {
    if (!a || !b) return fail(c, E_PARAM);
    size_t p = a2w(a, n, NULL, 0) + 1, q = a2w(b, m, NULL, 0) + 1; u16 *t = malloc((p + q) * 2); a2w(a, n, t, p); a2w(b, m, t + p, q);
    int r = collate(t, p - 1, t + p, q - 1, fl); free(t); return (u64)r;
}
F(CompareStringW) { return compare_w(c, U32(1), P(u16, 2), I32(3), P(u16, 4), I32(5)); }
F(CompareStringEx) { return compare_w(c, U32(1), P(u16, 2), I32(3), P(u16, 4), I32(5)); }
F(CompareStringA) { return compare_a(c, U32(1), P(char, 2), I32(3), P(char, 4), I32(5)); }
static int ordinal(const u16 *a, size_t n, const u16 *b, size_t m, bool ci) {
    for (size_t i = 0; i < n && i < m; i++) { u16 x = ci ? up16(a[i]) : a[i], y = ci ? up16(b[i]) : b[i]; if (x != y) return x < y ? -1 : 1; }
    return (n > m) - (n < m);
}
F(CompareStringOrdinal) { const u16 *a = P(u16, 0), *b = P(u16, 2); if (!a || !b) return fail(c, E_PARAM); return (u64)(2 + ordinal(a, I32(1) < 0 ? wlen(a) : (size_t)I32(1), b, I32(3) < 0 ? wlen(b) : (size_t)I32(3), U32(4))); }
F(FindStringOrdinal) {
    u32 fl = U32(0); const u16 *a = P(u16, 1), *b = P(u16, 3); i64 n = I32(2) < 0 ? (i64)wlen(a) : I32(2), m = I32(4) < 0 ? (i64)wlen(b) : I32(4);
    set_err(c, 0);
    if (fl & 0xA00000) { for (i64 i = n - m; i >= 0; i--) if (!ordinal(a + i, (size_t)m, b, (size_t)m, U32(5))) return (u64)i; } // FIND_FROMEND
    else for (i64 i = 0; i + m <= n; i++) if (!ordinal(a + i, (size_t)m, b, (size_t)m, U32(5))) return (u64)i;
    return BAD32;
}

static u64 lcmap(Cpu *c, u32 fl, const u16 *s, i32 n, u16 *o, i32 cap) {
    if (!s || !n || cap < 0) return fail(c, E_PARAM);
    size_t len = n < 0 ? wlen(s) + 1 : (size_t)n;
    if (fl & 0x400) { // khóa sắp xếp: chính, 01, dấu, 01, hoa thường, 01 01 01 00. cap tính bằng byte
        size_t m = n < 0 ? len - 1 : len, need = m * 3 + 1 + m * 2 + 1 + m + 4, k = 0; u8 *q = (u8 *)o;
        if (!cap) return need;
        if ((size_t)cap < need) return fail(c, E_SMALLBUF);
        for (size_t i = 0; i < m; i++) { u32 v = weight(s[i]); q[k++] = (u8)(2 + (v >> 16)); q[k++] = (u8)(2 + (v >> 8 & 0xFF) % 250); q[k++] = (u8)((v & 0xFF) < 254 ? (v & 0xFF) + 2 : 255); }
        q[k++] = 1;
        for (size_t i = 0; i < m; i++) { u16 v = fl & 0x22 ? 0 : (u16)(lo16(s[i]) != base_letter(lo16(s[i])) ? lo16(s[i]) : 0); q[k++] = (u8)(2 + (v >> 8)); q[k++] = (u8)((v & 0xFF) < 254 ? (v & 0xFF) + 2 : 255); }
        q[k++] = 1;
        for (size_t i = 0; i < m; i++) q[k++] = fl & 0x11 ? 2 : s[i] == lo16(s[i]) ? 2 : 0x12;
        q[k++] = 1; q[k++] = 1; q[k++] = 1; q[k++] = 0;
        return k;
    }
    if (!cap) return len;
    if (!o) return fail(c, E_PARAM);
    if ((size_t)cap < len) return fail(c, E_SMALLBUF);
    bool word = true;
    for (size_t i = 0; i < len; i++) {
        u16 u = s[i];
        if ((fl & 0x300) == 0x300) { u16 v = word ? up16(u) : lo16(u); word = !(ctype1(u) & 0x100); u = v; }
        else if (fl & 0x200) u = up16(u);
        else if (fl & 0x100) u = lo16(u);
        if (fl & 0x800) u = (u16)(u >> 8 | u << 8);
        if ((fl & 0x100000) && u >= 0x3041 && u <= 0x3096) u += 0x60; // sang katakana
        if ((fl & 0x200000) && u >= 0x30A1 && u <= 0x30F6) u -= 0x60;
        if ((fl & 0x400000) && u >= 0xFF01 && u <= 0xFF5E) u -= 0xFEE0; // nửa bề rộng
        else if ((fl & 0x800000) && u >= 0x21 && u <= 0x7E) u += 0xFEE0;
        o[i] = u;
    }
    return len;
}
F(LCMapStringW) { return lcmap(c, U32(1), P(u16, 2), I32(3), P(u16, 4), I32(5)); }
F(LCMapStringEx) { return lcmap(c, U32(1), P(u16, 2), I32(3), P(u16, 4), I32(5)); }
F(LCMapStringA) {
    const char *s = P(char, 2); i32 n = I32(3), cap = I32(5); if (!s || !n) return fail(c, E_PARAM);
    size_t len = n < 0 ? strlen(s) + 1 : (size_t)n, k = dec8(s, len, NULL, 0, NULL, NULL); u16 *t = malloc((k + 1) * 4), *q = t + k + 1; u64 r;
    dec8(s, len, t, k, NULL, NULL);
    if (U32(1) & 0x400) r = lcmap(c, U32(1), t, (i32)k, P(u16, 4), cap);
    else { lcmap(c, U32(1), t, (i32)k, q, (i32)k); r = enc8(q, k, cap ? P(char, 4) : NULL, (size_t)cap, NULL, NULL); if (cap && r > (u64)cap) r = fail(c, E_SMALLBUF); }
    free(t); return r;
}
F(FoldStringW) { // chỉ gộp chữ số và bỏ dấu
    const u16 *s = P(u16, 1); i32 n = I32(2), cap = I32(4); if (!s || !n) return fail(c, E_PARAM);
    size_t len = n < 0 ? wlen(s) + 1 : (size_t)n; if (!cap) return len;
    if ((size_t)cap < len) return fail(c, E_SMALLBUF);
    for (size_t i = 0; i < len; i++) P(u16, 3)[i] = U32(0) & 0x40 && s[i] >= 0xC0 && base_letter(lo16(s[i])) < 0x80 ? (s[i] == lo16(s[i]) ? base_letter(s[i]) : up16(base_letter(lo16(s[i])))) : s[i];
    return len;
}
F(IsNormalizedString) { return 1; }
F(NormalizeString) { // chưa ghép và tách dấu: trả nguyên văn
    const u16 *s = P(u16, 1); i32 n = I32(2), cap = I32(4); size_t len = n < 0 ? wlen(s) + 1 : (size_t)n;
    if (!cap) return len;
    if ((size_t)cap < len) { set_err(c, E_SMALLBUF); return (u64)-(i64)len; }
    memcpy(P(u16, 3), s, len * 2); set_err(c, 0); return len;
}

// Ngôn ngữ: chỉ có en-US
enum { LCID_US = 0x409 };
static const struct { u32 id; const char *s; } loc[] = {
    { 0x1, "0409" }, { 0x2, "English (United States)" }, { 0x3, "ENU" }, { 0x4, "English (United States)" }, { 0x5, "1" }, { 0x6, "United States" }, { 0x7, "USA" }, { 0x8, "United States" }, { 0x9, "0409" }, { 0xA, "1" }, { 0xB, "65001" }, { 0xC, "," }, { 0xD, "1" },
    { 0xE, "." }, { 0xF, "," }, { 0x10, "3;0" }, { 0x11, "2" }, { 0x12, "1" }, { 0x13, "0123456789" }, { 0x14, "$" }, { 0x15, "USD" }, { 0x16, "." }, { 0x17, "," }, { 0x18, "3;0" }, { 0x19, "2" }, { 0x1A, "2" }, { 0x1B, "0" }, { 0x1C, "0" }, { 0x1D, "/" }, { 0x1E, ":" },
    { 0x1F, "M/d/yyyy" }, { 0x20, "dddd, MMMM d, yyyy" }, { 0x21, "0" }, { 0x22, "0" }, { 0x23, "0" }, { 0x24, "1" }, { 0x25, "0" }, { 0x26, "0" }, { 0x27, "0" }, { 0x28, "AM" }, { 0x29, "PM" }, { 0x50, "" }, { 0x51, "-" }, { 0x59, "en" }, { 0x5A, "US" }, { 0x5B, "244" }, { 0x5C, "en-US" },
    { 0x67, "eng" }, { 0x68, "USA" }, { 0x69, "NaN" }, { 0x6A, "Infinity" }, { 0x6B, "-Infinity" }, { 0x72, "English" }, { 0x73, "English" }, { 0x79, "h:mm tt" }, { 0x1001, "English" }, { 0x1002, "United States" }, { 0x1003, "h:mm:ss tt" }, { 0x1004, "65001" }, { 0x1005, "0" }, { 0x1006, "MMMM yyyy" }, { 0x1007, "US Dollar" }, { 0x1008, "US Dollar" },
    { 0x1009, "1" }, { 0x100A, "0" }, { 0x100B, "1" }, { 0x100C, "6" }, { 0x100D, "0" }, { 0x1010, "1" }, { 0x1011, "65001" }, { 0x6D, "en-US" }, { 0x6E, "" }, { 0x70, "0" }, { 0x71, "2" },
};
static u64 locale_info(Cpu *c, u32 t, void *o, i32 cap, bool w) {
    char b[32]; const char *s = NULL; u32 id = t & 0xffff;
    if (id >= 0x2A && id <= 0x30) s = day_name[(id - 0x2A + 1) % 7];
    else if (id >= 0x31 && id <= 0x37) { snprintf(b, sizeof b, "%.3s", day_name[(id - 0x31 + 1) % 7]); s = b; }
    else if (id >= 0x38 && id <= 0x43) s = month_name[id - 0x38];
    else if (id >= 0x44 && id <= 0x4F) { snprintf(b, sizeof b, "%.3s", month_name[id - 0x44]); s = b; }
    else if (id == 0x100E || id == 0x100F) s = "";
    else for (size_t i = 0; i < sizeof loc / sizeof *loc; i++) if (loc[i].id == id) s = loc[i].s;
    if (!s) return fail(c, E_BADFLAGS);
    if (t & 0x20000000) { // LOCALE_RETURN_NUMBER
        u32 v = (u32)strtoul(s, NULL, id == 1 || id == 9 ? 16 : 10); i32 need = w ? 2 : 4;
        if (!cap) return (u64)need;
        if (cap < need) return fail(c, E_SMALLBUF);
        memcpy(o, &v, 4); return (u64)need;
    }
    return nls_out(c, o, cap, s, w);
}
AW(GetLocaleInfo) { return locale_info(c, U32(1), P(void, 2), I32(3), w); }
F(GetLocaleInfoEx) { return locale_info(c, U32(1), P(void, 2), I32(3), true); }
AW(SetLocaleInfo) { return 1; }
F(GetUserDefaultLCID) { return LCID_US; }
F(GetUserDefaultLocaleName) { return nls_out(c, P(void, 0), I32(1), "en-US", true); }
F(LCIDToLocaleName) { u32 l = U32(0); if (l == 0x7F) return nls_out(c, P(void, 1), I32(2), "", true); return l == LCID_US || l == 0x400 || l == 0x800 || l == 9 || !l ? nls_out(c, P(void, 1), I32(2), l == 9 ? "en" : "en-US", true) : fail(c, E_PARAM); }
F(LocaleNameToLCID) { char b[90]; const u16 *s = P(u16, 0); if (!s) return LCID_US; w2a(s, -1, b, sizeof b); return !*b ? 0x7F : !cmpi(b, "en") ? 9 : !cmpi(b, "en-US") || b[0] == '!' ? LCID_US : fail(c, E_PARAM); }
F(ResolveLocaleName) { return nls_out(c, P(void, 1), I32(2), "en-US", true); }
F(IsValidLocale) { u32 l = U32(0); return l == LCID_US || l == 0x400 || l == 0x800 || l == 9 || l == 0x7F; }
F(IsValidLocaleName) { char b[90]; if (!P(u16, 0)) return 0; w2a(P(u16, 0), -1, b, sizeof b); return !cmpi(b, "en-US") || !cmpi(b, "en") || !*b; }
F(ConvertDefaultLocale) { u32 l = U32(0); return l == 0x400 || l == 0x800 || !l || l == 9 ? LCID_US : l; }
F(SetThreadLocale) { return 1; }
F(SetThreadUILanguage) { return LCID_US; }
F(GetUserGeoID) { return 244; }
static u64 call_string(Cpu *c, u64 fn, const char *s, bool w, int n, u64 a1, u64 a2) { u16 t[64]; char b[64]; a2w(s, -1, t, 64); snprintf(b, sizeof b, "%s", s); u64 v[3] = { w ? (u64)t : (u64)b, a1, a2 }; return guest_call(c, fn, n, v); }
AW(EnumSystemLocales) { call_string(c, arg(c, 0), "00000409", w, 1, 0, 0); return 1; }
F(EnumSystemLocalesEx) { call_string(c, arg(c, 0), "en-US", true, 3, 0x34, arg(c, 2)); return 1; } // LOCALE_WINDOWS | LOCALE_NEUTRAL...
AW(EnumSystemCodePages) { static const char *const p[] = { "437", "1252", "20127", "28591", "65001" }; for (int i = 0; i < 5; i++) if (!(u32)call_string(c, arg(c, 0), p[i], w, 1, 0, 0)) break; return 1; }
static u64 ui_langs(Cpu *c, int i) { // cờ, số ngôn ngữ, vùng ra, cỡ
    static const char id[] = "0409\0", name[] = "en-US\0"; bool by_id = U32(i) & 4; const char *s = by_id ? id : name; u32 n = by_id ? sizeof id : sizeof name, *cb = P(u32, i + 3);
    *P(u32, i + 1) = 1;
    if (P(u16, i + 2) && *cb < n) { *cb = n; return fail(c, E_SMALLBUF); }
    if (P(u16, i + 2)) for (u32 k = 0; k < n; k++) P(u16, i + 2)[k] = (u8)s[k];
    *cb = n; return 1;
}
F(GetUserPreferredUILanguages) { return ui_langs(c, 0); }
F(SetThreadPreferredUILanguages) { if (P(u32, 2)) *P(u32, 2) = 1; return 1; }
static u64 number_format(Cpu *c, const char *in, const u8 *f, void *o, i32 cap, bool w, const char *prefix) { // chỉ kiểu 1,234.56
    char d[64], r[256]; int digits = f ? *(const i32 *)f : 2; double v = strtod(in, NULL); size_t n = 0;
    snprintf(d, sizeof d, "%.*f", digits, v < 0 ? -v : v);
    size_t ip = strcspn(d, ".");
    n += (size_t)snprintf(r, sizeof r, "%s%s", v < 0 ? "-" : "", prefix);
    for (size_t i = 0; d[i]; i++) { if (i && i < ip && (ip - i) % 3 == 0) r[n++] = ','; r[n++] = d[i]; }
    r[n] = 0; return nls_out(c, o, cap, r, w);
}
AW(GetNumberFormat) { STR(s, 2); return number_format(c, s, P(u8, 3), P(void, 4), I32(5), w, ""); }
AW(GetCurrencyFormat) { STR(s, 2); return number_format(c, s, P(u8, 3), P(void, 4), I32(5), w, "$"); }
F(GetNumberFormatEx) { bool w = true; STR(s, 2); return number_format(c, s, P(u8, 3), P(void, 4), I32(5), true, ""); }
static u64 calendar_info(Cpu *c, int i, bool w) { return P(u32, i + 2) ? (*P(u32, i + 2) = 2049, w ? 2 : 4) : locale_info(c, 0x1F, P(void, i), I32(i + 1), w); }
AW(GetCalendarInfo) { return calendar_info(c, 3, w); }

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
    i64 r = (i64)(w ? compare_w(c, fl, P(u16, 0), -1, P(u16, 1), -1) : compare_a(c, fl, P(char, 0), -1, P(char, 1), -1)) - 2; return (u32)r;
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
    text_add(&t, "", 0);
    for (char *p = b, *e; p && *p && !hit; p = e) {
        e = p + strcspn(p, "\n"); if (*e) *e++ = 0;
        p = trim(p);
        if (*p == '[') { char *q = strchr(p, ']'); if (q) *q = 0; p = trim(p + 1); if (!section) text_add(&t, p, strlen(p) + 1); else in = !cmpi(p, section); continue; }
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
AW(GetPrivateProfileInt) { STR(sec, 0); STR(key, 1); STR(path, 3); size_t n; char *v = sec && key ? ini_get(path, sec, key, false, &n) : NULL; if (!v) return U32(2); u32 r = (u32)strtol(v, NULL, v[0] == '0' && (v[1] | 32) == 'x' ? 16 : 10); free(v); return r; }
AW(GetPrivateProfileSection) { STR(sec, 0); STR(path, 3); size_t n; char *v = ini_get(path, sec ? sec : "", NULL, true, &n); u64 r = ini_out(P(void, 1), U32(2), v, n, true, w); free(v); return r; }
AW(GetPrivateProfileSectionNames) { STR(path, 2); size_t n; char *v = ini_get(path, NULL, NULL, false, &n); u64 r = ini_out(P(void, 0), U32(1), v, n, true, w); free(v); return r; }
static u64 ini_set(Cpu *c, const char *path, const char *sec, const char *key, const char *val) {
    char h[PMAX]; if (!sec) return 1;
    if (!ini_host(path, h)) return fail(c, E_NOPATH);
    char *b = file_text(h); Text t = { 0 }; bool in = false, done = false; text_add(&t, "", 0);
    #define PUT() do { text_add(&t, key, strlen(key)); text_add(&t, "=", 1); text_add(&t, val, strlen(val)); text_add(&t, "\r\n", 2); done = true; } while (0)
    for (char *p = b, *e; p && *p; p = e) {
        e = p + strcspn(p, "\n"); if (*e) *e++ = 0;
        size_t n = strlen(p); while (n && p[n - 1] == '\r') p[--n] = 0;
        char *line = strdup(p), *q = trim(line); bool drop = false;
        if (*q == '[') {
            if (in && !done && key && val) { size_t back = t.n; while (back >= 4 && !memcmp(t.s + back - 4, "\r\n\r\n", 4)) back -= 2; t.n = back; PUT(); text_add(&t, "\r\n", 2); }
            char *z = strchr(q, ']'); if (z) *z = 0;
            in = !cmpi(trim(q + 1), sec); drop = in && !key;
        } else if (in) {
            char *z = strchr(q, '='); if (z) *z = 0;
            if (!key) drop = true;
            else if (z && !cmpi(trim(q), key)) { drop = true; if (val && !done) PUT(); }
        }
        if (!drop) { text_add(&t, p, n); text_add(&t, "\r\n", 2); }
        free(line);
    }
    if (key && val && !done) { if (!in) { text_add(&t, "[", 1); text_add(&t, sec, strlen(sec)); text_add(&t, "]\r\n", 3); } PUT(); }
    #undef PUT
    free(b);
    FILE *f = fopen(h, "wb"); if (!f) { u32 e = path_err(h); free(t.s); return fail(c, e); }
    bool ok = fwrite(t.s, 1, t.n, f) == t.n; ok &= !fclose(f); free(t.s);
    return ok ? 1 : fail(c, E_DISKFULL);
}
AW(WritePrivateProfileString) { STR(sec, 0); STR(key, 1); STR(val, 2); STR(path, 3); return ini_set(c, path, sec, key, val); }
AW(GetProfileString) { STR(sec, 0); STR(key, 1); STR(def, 2); size_t n; char *v = sec && key ? ini_get(NULL, sec, key, false, &n) : NULL; u64 r = v ? ini_out(P(void, 3), U32(4), v, n, false, w) : ini_out(P(void, 3), U32(4), def ? def : "", def ? strlen(def) : 0, false, w); free(v); return r; }
AW(GetProfileInt) { return U32(2); }

// ======== registry trong bộ nhớ ========

enum { REG_SZ = 1, REG_EXPAND_SZ = 2, REG_BINARY = 3, REG_DWORD = 4, REG_MULTI_SZ = 7, REG_QWORD = 11 };
typedef struct Val { struct Val *next; char *name; u32 type, size; u8 *data; } Val; // chữ cất bằng UTF-16, như Windows
typedef struct Key { struct Key *next, *child, *up; char *name; Val *vals; u64 time; bool dead; } Key;
typedef struct { Obj o; Key *k; } KeyObj;
static Key hive[8] = { { .name = "HKCR" }, { .name = "HKCU" }, { .name = "HKLM" }, { .name = "HKU" }, { .name = "HKPD" }, { .name = "HKCC" }, { .name = "HKDD" }, { .name = "HKCULS" } };
static Key *hkcr; // HKLM\Software\Classes
MUTEX(reg_mu);

static Key *key_child(Key *k, const char *name, size_t n) { for (Key *i = k->child; i; i = i->next) if (strlen(i->name) == n && !cmpin(i->name, name, n)) return i; return NULL; }
static Key *key_walk(Key *k, const char *path, bool make, bool *made) {
    if (made) *made = false;
    while (path && *path) {
        size_t n = strcspn(path, "\\");
        if (n) {
            Key *i = key_child(k, path, n);
            if (!i) {
                if (!make) return NULL;
                i = calloc(1, sizeof *i); i->name = strndup(path, n); i->up = k; i->time = now_ft();
                Key **t = &k->child; while (*t && cmpi((*t)->name, i->name) < 0) t = &(*t)->next;
                i->next = *t; *t = i; if (made) *made = true;
            }
            k = i;
        }
        path += n; if (*path) path++;
    }
    return k;
}
static Val *val_find(Key *k, const char *name) { for (Val *v = k->vals; v; v = v->next) if (!cmpi(v->name, name ? name : "")) return v; return NULL; }
static void val_set(Key *k, const char *name, u32 type, const void *data, u32 size) {
    Val *v = val_find(k, name);
    if (!v) { v = calloc(1, sizeof *v); v->name = strdup(name ? name : ""); Val **t = &k->vals; while (*t) t = &(*t)->next; *t = v; }
    u8 *d = malloc(size + 2); if (size) memcpy(d, data, size);
    free(v->data); v->data = d; v->size = size; v->type = type; k->time = now_ft();
}
static void reg_str(const char *path, const char *name, const char *s) { u16 *t = a2w_dup(s); val_set(key_walk(&hive[path[0] - '0'], path + 2, true, NULL), name, REG_SZ, t, (u32)(wlen(t) + 1) * 2); free(t); }
static void reg_dw(const char *path, const char *name, u32 v) { val_set(key_walk(&hive[path[0] - '0'], path + 2, true, NULL), name, REG_DWORD, &v, 4); }
static void reg_init(void) {
    #define NTV "2 SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion"
    #define WCV "2 SOFTWARE\\Microsoft\\Windows\\CurrentVersion"
    #define CPU0 "2 HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0"
    #define SHF "1 Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Shell Folders"
    #define USF "1 Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\User Shell Folders"
    static const char *const v[][3] = {
        { NTV, "ProductName", "Windows 10 Pro" }, { NTV, "CurrentVersion", "6.3" }, { NTV, "CurrentBuild", "19045" }, { NTV, "CurrentBuildNumber", "19045" }, { NTV, "DisplayVersion", "22H2" }, { NTV, "ReleaseId", "2009" },
        { NTV, "EditionID", "Professional" }, { NTV, "InstallationType", "Client" }, { NTV, "SystemRoot", "C:\\Windows" }, { NTV, "PathName", "C:\\Windows" }, { NTV, "BuildLab", "19041.vb_release.191206-1406" },
        { WCV, "ProgramFilesDir", "C:\\Program Files" }, { WCV, "ProgramFilesDir (x86)", "C:\\Program Files (x86)" }, { WCV, "CommonFilesDir", "C:\\Program Files\\Common Files" }, { WCV, "ProgramW6432Dir", "C:\\Program Files" },
        { CPU0, "ProcessorNameString", "Vigil x86-64 Processor" }, { CPU0, "VendorIdentifier", "GenuineIntel" }, { CPU0, "Identifier", "Intel64 Family 6 Model 23 Stepping 10" },
        { "2 SOFTWARE\\Microsoft\\Cryptography", "MachineGuid", "5647494c-0000-4000-8000-000000000050" }, { "2 SOFTWARE\\Microsoft\\DirectX", "Version", "4.09.00.0904" },
        { "2 SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Environment", "OS", "Windows_NT" }, { "2 SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Environment", "PROCESSOR_ARCHITECTURE", "AMD64" },
        { "2 SYSTEM\\CurrentControlSet\\Control\\Nls\\CodePage", "ACP", "65001" }, { "2 SYSTEM\\CurrentControlSet\\Control\\Nls\\CodePage", "OEMCP", "65001" }, { "2 SYSTEM\\CurrentControlSet\\Control\\Nls\\Language", "Default", "0409" },
        { "2 SYSTEM\\CurrentControlSet\\Control\\ComputerName\\ComputerName", "ComputerName", "VIGIL" }, { "2 SYSTEM\\CurrentControlSet\\Control\\ProductOptions", "ProductType", "WinNT" },
        { "1 Control Panel\\Desktop", "FontSmoothing", "2" }, { "1 Control Panel\\Mouse", "MouseSpeed", "1" }, { "1 Control Panel\\International", "LocaleName", "en-US" }, { "1 Environment", "TEMP", "C:\\Users\\vigil\\AppData\\Local\\Temp" },
        { SHF, "Personal", "C:\\Users\\vigil\\Documents" }, { SHF, "AppData", "C:\\Users\\vigil\\AppData\\Roaming" }, { SHF, "Local AppData", "C:\\Users\\vigil\\AppData\\Local" }, { SHF, "Desktop", "C:\\Users\\vigil\\Desktop" },
        { USF, "Personal", "C:\\Users\\vigil\\Documents" }, { USF, "AppData", "C:\\Users\\vigil\\AppData\\Roaming" }, { USF, "Local AppData", "C:\\Users\\vigil\\AppData\\Local" }, { USF, "Desktop", "C:\\Users\\vigil\\Desktop" },
    };
    for (size_t i = 0; i < sizeof v / sizeof *v; i++) reg_str(v[i][0], v[i][1], v[i][2]);
    reg_dw(NTV, "CurrentMajorVersionNumber", 10); reg_dw(NTV, "CurrentMinorVersionNumber", 0); reg_dw(NTV, "UBR", 5011); reg_dw(CPU0, "~MHz", 2800); reg_dw("2 SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Policies\\System", "EnableLUA", 1);
    key_walk(&hive[1], "Software\\Classes", true, NULL); key_walk(&hive[3], ".DEFAULT\\Software", true, NULL);
    hkcr = key_walk(&hive[2], "SOFTWARE\\Classes", true, NULL);
}
static void reg_lock(void) { static pthread_once_t once = PTHREAD_ONCE_INIT; pthread_once(&once, reg_init); LOCK(reg_mu); }
static Key *key_of(u64 h, Obj **hold) { // đang giữ reg_mu
    *hold = NULL;
    if ((u32)h - 0x80000000u < 8 && (h >> 32 == 0 || h >> 32 == 0xffffffff)) return (u32)h == 0x80000000u ? hkcr : &hive[h & 7];
    KeyObj *o = (KeyObj *)handle_get(h, OBJ_KEY);
    if (!o) return NULL;
    *hold = &o->o; return o->k;
}
static void keyobj_free(Obj *o) { free(o); }
#define REG_BEGIN(k, h) Obj *hold; reg_lock(); Key *k = key_of(h, &hold); u32 rc = k ? k->dead ? 1018 : 0 : E_HANDLE
#define REG_END() do { UNLOCK(reg_mu); obj_put(hold); return rc; } while (0)

static u64 reg_open(Cpu *c, u64 h, const char *path, bool make, u64 *out, u32 *disp) {
    bool made; REG_BEGIN(k, h); if (!out) rc = E_PARAM;
    if (!rc) {
        Key *t = key_walk(k, path, make, &made);
        if (!t) rc = E_NOFILE;
        else { KeyObj *o = calloc(1, sizeof *o); obj_init(&o->o, OBJ_KEY, keyobj_free); o->k = t; *out = handle_new(&o->o); if (disp) *disp = made ? 1 : 2; }
    }
    if (rc && out) *out = 0;
    (void)c; REG_END();
}
AW(RegOpenKeyEx) { STR(p, 1); return reg_open(c, arg(c, 0), p, false, P(u64, 4), NULL); }
AW(RegOpenKey) { STR(p, 1); return reg_open(c, arg(c, 0), p, false, P(u64, 2), NULL); }
AW(RegCreateKeyEx) { STR(p, 1); return reg_open(c, arg(c, 0), p, true, P(u64, 7), P(u32, 8)); }
AW(RegCreateKey) { STR(p, 1); return reg_open(c, arg(c, 0), p, true, P(u64, 2), NULL); }
F(RegOpenCurrentUser) { *P(u64, 1) = 0xFFFFFFFF80000001ull; return 0; }
F(RegCloseKey) { u64 h = arg(c, 0); if ((u32)h - 0x80000000u < 8) return 0; Obj *o = handle_get(h, OBJ_KEY); if (!o) return E_HANDLE; obj_put(o); handle_close(h); return 0; }
F(RegFlushKey) { return 0; }
F(RegNotifyChangeKeyValue) { return 0; }
F(RegDisablePredefinedCache) { return 0; }

static bool is_text(u32 t) { return t == REG_SZ || t == REG_EXPAND_SZ || t == REG_MULTI_SZ; }
static u32 val_out(const Val *v, u32 *type, void *out, u32 *cb, bool w) {
    u32 need = is_text(v->type) && !w ? (u32)enc8((u16 *)v->data, v->size / 2, NULL, 0, NULL, NULL) : v->size, cap = cb ? *cb : 0;
    if (type) *type = v->type;
    if (cb) *cb = need;
    if (!out) return 0;
    if (!cb) return E_PARAM;
    if (cap < need) return E_MOREDATA;
    if (need != v->size || (is_text(v->type) && !w)) enc8((u16 *)v->data, v->size / 2, out, cap, NULL, NULL); else memcpy(out, v->data, need);
    return 0;
}
AW(RegQueryValueEx) {
    STR(n, 1); REG_BEGIN(k, arg(c, 0));
    if (!rc) { Val *v = val_find(k, n); rc = v ? val_out(v, P(u32, 3), P(void, 4), P(u32, 5), w) : E_NOFILE; }
    REG_END();
}
AW(RegQueryValue) { STR(p, 1); REG_BEGIN(k, arg(c, 0)); if (!rc) { Key *t = key_walk(k, p, false, NULL); Val *v = t ? val_find(t, NULL) : NULL; rc = v ? val_out(v, NULL, P(void, 2), P(u32, 3), w) : E_NOFILE; } REG_END(); }
AW(RegGetValue) {
    STR(p, 1); STR(n, 2); u32 fl = U32(3); REG_BEGIN(k, arg(c, 0));
    if (!rc) {
        Key *t = key_walk(k, p, false, NULL); Val *v = t ? val_find(t, n) : NULL;
        if (!v) rc = E_NOFILE;
        else {
            u32 bit = v->type == 0 ? 1 : v->type == REG_SZ ? 2 : v->type == REG_EXPAND_SZ ? fl & 0x10000000 ? 4 : 6 : v->type == REG_BINARY ? 8 : v->type == REG_DWORD ? 0x10 : v->type == REG_MULTI_SZ ? 0x20 : v->type == REG_QWORD ? 0x40 : 0;
            Val tmp = *v; u16 *own = NULL;
            if ((fl & 0xFFFF) && !(fl & bit)) rc = 1630; // ERROR_UNSUPPORTED_TYPE
            else {
                if (v->type == REG_EXPAND_SZ && !(fl & 0x10000000)) { char *a = w2a_dup((u16 *)v->data, (i64)wnlen((u16 *)v->data, v->size / 2)), *e = env_expand(a); own = a2w_dup(e); tmp.data = (u8 *)own; tmp.size = (u32)(wlen(own) + 1) * 2; tmp.type = REG_SZ; free(a); free(e); }
                rc = val_out(&tmp, P(u32, 4), P(void, 5), P(u32, 6), w); free(own);
            }
        }
    }
    REG_END();
}
static u32 reg_store(Key *k, const char *name, u32 type, const void *data, u32 size, bool w) {
    if (!data && size) return E_NOACCESS;
    if (is_text(type) && !w) { size_t n = dec8(data, size, NULL, 0, NULL, NULL); u16 *t = malloc(n * 2 + 2); dec8(data, size, t, n, NULL, NULL); val_set(k, name, type, t, (u32)n * 2); free(t); }
    else val_set(k, name, type, data, size);
    return 0;
}
AW(RegSetValueEx) { STR(n, 1); REG_BEGIN(k, arg(c, 0)); if (!rc) rc = reg_store(k, n, U32(3), P(void, 4), U32(5), w); REG_END(); }
AW(RegSetKeyValue) { STR(p, 1); STR(n, 2); REG_BEGIN(k, arg(c, 0)); if (!rc) rc = reg_store(key_walk(k, p, true, NULL), n, U32(3), P(void, 4), U32(5), w); REG_END(); }
AW(RegSetValue) { STR(p, 1); REG_BEGIN(k, arg(c, 0)); if (!rc) rc = reg_store(key_walk(k, p, true, NULL), NULL, REG_SZ, P(void, 3), P(void, 3) ? w ? (u32)(wlen(P(u16, 3)) + 1) * 2 : (u32)strlen(P(char, 3)) + 1 : 0, w); REG_END(); }
static u32 val_del(Key *k, const char *n) { for (Val **t = &k->vals; *t; t = &(*t)->next) if (!cmpi((*t)->name, n ? n : "")) { Val *v = *t; *t = v->next; free(v->name); free(v->data); free(v); return 0; } return E_NOFILE; }
AW(RegDeleteValue) { STR(n, 1); REG_BEGIN(k, arg(c, 0)); if (!rc) rc = val_del(k, n); REG_END(); }
AW(RegDeleteKeyValue) { STR(p, 1); STR(n, 2); REG_BEGIN(k, arg(c, 0)); if (!rc) { Key *t = key_walk(k, p, false, NULL); rc = t ? val_del(t, n) : E_NOFILE; } REG_END(); }
static void key_kill(Key *k) { // Key còn có thể nằm trong handle đang mở: chỉ đánh dấu, không free
    while (k->child) key_kill(k->child);
    while (k->vals) val_del(k, k->vals->name);
    k->dead = true;
    if (k->up) for (Key **t = &k->up->child; *t; t = &(*t)->next) if (*t == k) { *t = k->next; break; }
}
static u64 reg_delete(Cpu *c, bool w, bool tree) {
    STR(p, 1); REG_BEGIN(k, arg(c, 0));
    if (!rc) {
        Key *t = key_walk(k, p, false, NULL); bool self_ = !p || !*p;
        if (!t) rc = E_NOFILE;
        else if (tree && self_) { while (t->child) key_kill(t->child); while (t->vals) val_del(t, t->vals->name); }
        else if (!t->up || (!tree && (t->child || self_))) rc = E_ACCESS;
        else key_kill(t);
    }
    REG_END();
}
AW(RegDeleteKey) { return reg_delete(c, w, false); }
AW(RegDeleteKeyEx) { return reg_delete(c, w, false); }
AW(RegDeleteTree) { return reg_delete(c, w, true); }
static u32 name_put(void *o, u32 *cch, const char *s, bool w) { u32 n = (u32)(w ? a2w(s, -1, NULL, 0) : strlen(s)); if (*cch <= n) return E_MOREDATA; str_out(o, *cch, s, w); *cch = n; return 0; }
AW(RegEnumKeyEx) {
    REG_BEGIN(k, arg(c, 0)); u32 i = U32(1);
    if (!rc) { Key *t = k->child; while (t && i--) t = t->next; rc = t ? name_put(P(void, 2), P(u32, 3), t->name, w) : E_NOMOREITEMS; if (!rc) ft_put(P(FT, 7), t->time); }
    REG_END();
}
AW(RegEnumKey) { REG_BEGIN(k, arg(c, 0)); u32 i = U32(1), n = U32(3); if (!rc) { Key *t = k->child; while (t && i--) t = t->next; rc = t ? name_put(P(void, 2), &n, t->name, w) : E_NOMOREITEMS; } REG_END(); }
AW(RegEnumValue) {
    REG_BEGIN(k, arg(c, 0)); u32 i = U32(1);
    if (!rc) { Val *v = k->vals; while (v && i--) v = v->next; rc = v ? name_put(P(void, 2), P(u32, 3), v->name, w) : E_NOMOREITEMS; if (!rc) rc = val_out(v, P(u32, 5), P(void, 6), P(u32, 7), w); }
    REG_END();
}
AW(RegQueryInfoKey) {
    REG_BEGIN(k, arg(c, 0));
    if (!rc) {
        u32 kn = 0, kl = 0, vn = 0, vl = 0, dl = 0, n;
        for (Key *t = k->child; t; t = t->next, kn++) if ((n = (u32)a2w(t->name, -1, NULL, 0)) > kl) kl = n;
        for (Val *v = k->vals; v; v = v->next, vn++) { if ((n = (u32)a2w(v->name, -1, NULL, 0)) > vl) vl = n; if (v->size > dl) dl = v->size; }
        if (P(void, 1) && P(u32, 2) && *P(u32, 2)) { if (w) *P(u16, 1) = 0; else *P(char, 1) = 0; *P(u32, 2) = 0; }
        const u32 out[] = { kn, kl, 0, vn, vl, w ? dl : dl * 2, 0 };
        for (int i = 0; i < 7; i++) if (P(u32, 4 + i)) *P(u32, 4 + i) = out[i];
        ft_put(P(FT, 11), k->time);
    }
    REG_END();
}
AW(RegLoadKey) { return E_NOPRIV; }
AW(RegConnectRegistry) { if (arg(c, 0)) return 53; *P(u64, 2) = arg(c, 1); return 0; }

// ======== advapi32: ngẫu nhiên, quyền, dịch vụ, ghi vết ========

static void random_fill(void *p, size_t n) {
    static int fd = -1; if (fd < 0) fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
    for (u8 *b = p; n;) { ssize_t r = read(fd, b, n); if (r > 0) { b += r; n -= (size_t)r; } else if (r < 0 && errno != EINTR) die("không đọc được /dev/urandom"); }
}
F(SystemFunction036) { random_fill(P(void, 0), U32(1)); return 1; }
AW(CryptAcquireContext) { *P(u64, 0) = 0x43525950; return 1; }
F(CryptReleaseContext) { return 1; }
F(CryptGenRandom) { random_fill(P(void, 2), U32(1)); return 1; }
F(BCryptGenRandom) { if (!P(void, 1)) return 0xC000000D; random_fill(P(void, 1), U32(2)); return 0; }
F(BCryptOpenAlgorithmProvider) { char b[32]; w2a(P(u16, 1), -1, b, sizeof b); if (cmpi(b, "RNG")) return 0xC0000225; *P(u64, 0) = 0x524E47; return 0; } // chỉ có số ngẫu nhiên
F(BCryptCloseAlgorithmProvider) { return 0; }
F(ProcessPrng) { random_fill(P(void, 0), arg(c, 1)); return 1; }

enum { TOKEN = 0x544F4B45 };
static void token_free(Obj *o) { free(o); }
static u64 token_open(u64 *out) { Obj *o = calloc(1, sizeof *o); obj_init(o, OBJ_OTHER, token_free); *out = handle_new(o); return 1; }
F(OpenProcessToken) { return token_open(P(u64, 2)); }
F(OpenThreadToken) { return fail(c, 1008); }
static const u8 user_sid[28] = { 1, 5, 0, 0, 0, 0, 0, 5, 21, 0, 0, 0, 0x50, 0x47, 0x49, 0x56, 1, 0, 0, 0, 2, 0, 0, 0, 0xE9, 3, 0, 0 };
F(GetTokenInformation) {
    u32 cls = U32(1), cap = U32(3), *ret = P(u32, 4); u8 b[64] = { 0 }; u32 n = 4; u64 at = arg(c, 2);
    if (cls == 1 || cls == 4 || cls == 5) { n = 16 + 28; *(u64 *)b = at + 16; memcpy(b + 16, user_sid, 28); if (cls != 1) *(u64 *)b = at + 16; } // người dùng, chủ, nhóm chính
    else if (cls == 25) { static const u8 il[12] = { 1, 1, 0, 0, 0, 0, 0, 16, 0, 0x20, 0, 0 }; n = 28; *(u64 *)b = at + 16; *(u32 *)(b + 8) = 0x20; memcpy(b + 16, il, 12); } // mức tin cậy trung bình
    else if (cls == 8) *(u32 *)b = 1;
    else if (cls == 12) *(u32 *)b = 1;
    else if (cls == 18) *(u32 *)b = 1;
    else if (cls == 20 || cls == 29 || cls == 24 || cls == 26) *(u32 *)b = 0; // không nâng quyền, không phải AppContainer
    else return fail(c, E_PARAM);
    if (ret) *ret = n;
    if (cap < n || !at) return fail(c, E_SMALLBUF);
    memcpy((void *)at, b, n); return 1;
}
AW(LookupPrivilegeValue) { *P(u64, 2) = 20; return 1; }
F(AdjustTokenPrivileges) { set_err(c, 1300); return 1; } // ERROR_NOT_ALL_ASSIGNED
F(CheckTokenMembership) { *P(u32, 2) = 0; return 1; }
F(PrivilegeCheck) { *P(u32, 2) = 0; return 1; }
F(GetLengthSid) { return 8u + 4u * P(u8, 0)[1]; }
F(IsValidSid) { return P(u8, 0) && P(u8, 0)[0] == 1 && P(u8, 0)[1] <= 15; }
F(EqualSid) { const u8 *a = P(u8, 0), *b = P(u8, 1); return a[1] == b[1] && !memcmp(a, b, 8u + 4u * a[1]); }
F(CopySid) { u32 n = 8u + 4u * P(u8, 2)[1]; if (U32(0) < n) return fail(c, E_SMALLBUF); memcpy(P(void, 1), P(void, 2), n); return 1; }
F(AllocateAndInitializeSid) {
    u32 n = U32(1) & 0xff; if (n > 8) return fail(c, 1337);
    u8 *s = heap_alloc(&proc_heap, 8 + 4 * n, true); s[0] = 1; s[1] = (u8)n; memcpy(s + 2, P(void, 0), 6);
    for (u32 i = 0; i < n; i++) ((u32 *)s)[2 + i] = U32(2 + (int)i);
    *P(u64, 10) = (u64)s; return 1;
}
F(FreeSid) { heap_free(&proc_heap, P(void, 0)); return 0; }
F(InitializeSid) { u8 *s = P(u8, 0); s[0] = 1; s[1] = (u8)U32(2); memcpy(s + 2, P(void, 1), 6); return 1; }
F(GetSidSubAuthority) { return arg(c, 0) + 8 + 4ull * (U32(1) & 0xff); }
F(GetSidSubAuthorityCount) { return arg(c, 0) + 1; }
F(GetSidLengthRequired) { return 8 + 4 * (U32(0) & 0xff); }
F(ConvertSidToStringSidW) {
    const u8 *s = P(u8, 0); char b[256]; size_t n = (size_t)snprintf(b, sizeof b, "S-%u-%u", s[0], s[7]);
    for (int i = 0; i < s[1] && i < 15; i++) n += (size_t)snprintf(b + n, sizeof b - n, "-%u", ((const u32 *)s)[2 + i]);
    u16 *o = heap_alloc(&proc_heap, (n + 1) * 2, true); a2w(b, -1, o, n + 1); *P(u64, 1) = (u64)o; return 1;
}
F(InitializeSecurityDescriptor) { memset(P(void, 0), 0, 40); P(u8, 0)[0] = 1; return 1; }
F(SetSecurityDescriptorDacl) { *(u16 *)(P(u8, 0) + 2) |= 4; *(u64 *)(P(u8, 0) + 32) = arg(c, 2); return 1; }
F(SetSecurityDescriptorOwner) { return 1; }
F(SetSecurityDescriptorGroup) { return 1; }
F(SetSecurityDescriptorSacl) { return 1; }
F(IsValidSecurityDescriptor) { return P(u8, 0) && P(u8, 0)[0] == 1; }
F(InitializeAcl) { u16 *a = P(u16, 0); if (U32(1) < 8) return fail(c, E_SMALLBUF); a[0] = 2; a[1] = (u16)U32(1); a[2] = a[3] = 0; return 1; }
F(AddAccessAllowedAce) { return 1; }
AW(ConvertStringSecurityDescriptorToSecurityDescriptor) { u8 *d = heap_alloc(&proc_heap, 40, true); d[0] = 1; *P(u64, 2) = (u64)d; if (P(u32, 3)) *P(u32, 3) = 40; return 1; }
AW(SetFileSecurity) { return 1; }
AW(SetEntriesInAcl) { u8 *a = heap_alloc(&proc_heap, 8, true); a[0] = 2; a[2] = 8; *P(u64, 3) = (u64)a; return 0; }
AW(SetNamedSecurityInfo) { return 0; }
F(SetSecurityInfo) { return 0; }
AW(OpenSCManager) { return fail(c, E_ACCESS); }
AW(OpenService) { return fail(c, 1060); }
F(CloseServiceHandle) { return 1; }
AW(RegisterEventSource) { return 0x45564E54; }
F(DeregisterEventSource) { return 1; }
AW(ReportEvent) { return 1; }
// ETW: nhận đăng ký rồi bỏ qua mọi sự kiện
F(EventRegister) { if (P(u64, 3)) *P(u64, 3) = 0x455457; return 0; }
F(EventUnregister) { return 0; }
F(EventWrite) { return 0; }
F(EventWriteTransfer) { return 0; }
F(EventSetInformation) { return 0; }
F(EventEnabled) { return 0; }
F(EventProviderEnabled) { return 0; }
F(EventActivityIdControl) { return 0; }

// ======== shlwapi ========

static size_t name_at(const char *p) { size_t r = 0; for (size_t i = 0; p[i]; i++) if ((is_sep(p[i]) || p[i] == ':') && p[i + 1] && !is_sep(p[i + 1])) r = i + 1; return r; }
static size_t ext_at(const char *p) { size_t n = strlen(p), r = n; for (size_t i = n; i--;) { if (p[i] == '.') { r = i; break; } if (is_sep(p[i]) || p[i] == ' ') break; } return r; }
static u64 str_at(Cpu *c, int i, size_t n, const char *p, bool w) { char *t = strndup(p, n); u64 r = arg(c, i) + (w ? a2w(t, -1, NULL, 0) * 2 : n); free(t); return r; } // vị trí byte n của UTF-8 trong chuỗi gốc
static void put_back(Cpu *c, int i, const char *s, bool w) { str_out(P(void, i), 260, s, w); }
static void path_join(char *o, size_t cap, const char *dir, const char *file) {
    char t[PMAX * 2]; bool abs = file && (is_sep(file[0]) || (file[0] && file[1] == ':'));
    if (!file || !*file) snprintf(t, sizeof t, "%s", dir ? dir : ""); else if (!dir || !*dir || (abs && file[1] == ':') || (abs && is_sep(file[1]))) snprintf(t, sizeof t, "%s", file);
    else if (abs) snprintf(t, sizeof t, "%.2s%s", dir[1] == ':' ? dir : "", file); else snprintf(t, sizeof t, "%s%s%s", dir, is_sep(dir[strlen(dir) - 1]) ? "" : "\\", file);
    // gộp . và ..
    size_t n = 0, base = t[0] && t[1] == ':' ? is_sep(t[2]) ? 3 : 2 : is_sep(t[0]) ? is_sep(t[1]) ? 2 : 1 : 0;
    const char *p = t + base; char r[PMAX * 2]; memcpy(r, t, base); n = base;
    while (*p) {
        size_t k = strcspn(p, "\\/"); bool sep = p[k] != 0;
        if (k == 1 && *p == '.') {}
        else if (k == 2 && p[0] == '.' && p[1] == '.') { if (n > base) { n--; while (n > base && r[n - 1] != '\\') n--; } }
        else { memcpy(r + n, p, k); n += k; if (sep) r[n++] = '\\'; }
        p += k + sep;
    }
    r[n] = 0;
    snprintf(o, cap, "%s", r);
}
AW(PathFileExists) { STR(p, 0); char h[PMAX]; struct stat st; if (!p || !host_of(c, p, h)) return 0; if (stat(h, &st)) return fail(c, path_err(h)); return 1; }
AW(PathIsDirectory) { STR(p, 0); char h[PMAX]; struct stat st; return p && *p && path_host(p, h, sizeof h) && !stat(h, &st) && S_ISDIR(st.st_mode) ? 0x10 : 0; }
AW(PathFindFileName) { STR(p, 0); return p ? str_at(c, 0, name_at(p), p, w) : 0; }
AW(PathFindExtension) { STR(p, 0); return p ? str_at(c, 0, ext_at(p), p, w) : 0; }
AW(PathCombine) { STR(d, 1); STR(f, 2); char o[PMAX]; if (!d && !f) return 0; path_join(o, sizeof o, d, f); put_back(c, 0, o, w); return arg(c, 0); }
AW(PathAppend) { STR(d, 0); STR(f, 1); char o[PMAX]; while (f && is_sep(*f) && !is_sep(f[1])) f++; path_join(o, sizeof o, d, f); put_back(c, 0, o, w); return 1; }
AW(PathCanonicalize) { STR(p, 1); char o[PMAX]; path_join(o, sizeof o, NULL, p); if (!*o) strcpy(o, "\\"); put_back(c, 0, o, w); return 1; }
AW(PathRemoveFileSpec) {
    STR(p, 0); char t[PMAX]; if (!p) return 0; snprintf(t, sizeof t, "%s", p);
    char *s = NULL; for (char *q = t; *q; q++) if (is_sep(*q)) s = q;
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
AW(PathStripToRoot) { STR(p, 0); if (!p || !p[0] || p[1] != ':') return 0; char t[4] = { p[0], ':', '\\', 0 }; put_back(c, 0, t, w); return 1; }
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
AW(StrToInt) { STR(s, 0); return s ? (u32)strtol(s, NULL, 10) : 0; }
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
};
static bool folder_path(int i, char *o, size_t cap) { char h[PMAX]; snprintf(o, cap, "C:\\%s", folders[i].path); if (path_host(o, h, sizeof h)) mkdirs(h); return true; }
static int folder_csidl(u32 id) { for (size_t i = 0; i < sizeof folders / sizeof *folders; i++) if (folders[i].csidl == (id & 0xff)) return (int)i; return -1; }
AW(SHGetFolderPath) { int i = folder_csidl(U32(1)); char t[PMAX]; if (i < 0) return 0x80070057; folder_path(i, t, sizeof t); put_back(c, 4, t, w); return 0; }
AW(SHGetSpecialFolderPath) { int i = folder_csidl(U32(2)); char t[PMAX]; if (i < 0) return 0; folder_path(i, t, sizeof t); put_back(c, 1, t, w); return 1; }
F(SHGetKnownFolderPath) {
    u32 id = *P(u32, 0); char t[PMAX]; *P(u64, 3) = 0;
    for (size_t i = 0; i < sizeof folders / sizeof *folders; i++) if (folders[i].id == id) { folder_path((int)i, t, sizeof t); size_t n = strlen(t) + 1; u16 *o = heap_alloc(&proc_heap, n * 2, false); a2w(t, -1, o, n); *P(u64, 3) = (u64)o; return 0; }
    return 0x80070002;
}
static u64 dir_deep(Cpu *c, int i, bool w) { HOST(h, i); struct stat st; if (!stat(h, &st)) return S_ISDIR(st.st_mode) ? E_EXISTS : E_FILEEXISTS; mkdirs(h); return stat(h, &st) ? E_NOPATH : 0; }
AW(SHCreateDirectoryEx) { return dir_deep(c, 1, w); }
F(SHCreateDirectory) { return dir_deep(c, 1, true); }
AW(ShellExecute) { STR(f, 2); log_api("ShellExecute %s: chưa có", f ? f : ""); return 31; } // SE_ERR_NOASSOC
AW(ShellExecuteEx) { *(u64 *)(P(u8, 0) + 56) = 31; return fail(c, 1155); }
AW(SHGetFileInfo) { if (P(void, 2)) memset(P(void, 2), 0, U32(3)); return 0; }
AW(SHFileOperation) { return E_NOTIMPL; }
F(SHGetMalloc) { *P(u64, 0) = 0; return 0x80004001; }
F(SHChangeNotify) { return 0; }
F(IsUserAnAdmin) { return 0; }
F(SetCurrentProcessExplicitAppUserModelID) { return 0; }
F(CommandLineToArgvW) { // luật của Microsoft: 2n dấu \ rồi " là n dấu \, 2n+1 thì " là chữ
    const u16 *s = P(u16, 0); size_t len = wlen(s), max = len / 2 + 2, n = 0;
    if (!len) { static u16 self_w[1024]; if (main_module) a2w(main_module->path, -1, self_w, 1024); s = self_w; len = wlen(s); max = len / 2 + 2; }
    u64 *v = heap_alloc(&proc_heap, (max + 1) * 8 + (len + max + 1) * 2, true); u16 *o = (u16 *)(v + max + 1);
    v[n++] = (u64)o; // tên chương trình: chỉ xét dấu nháy
    if (*s == '"') { s++; while (*s && *s != '"') *o++ = *s++; if (*s) s++; while (*s && *s != ' ' && *s != '\t') *o++ = *s++; } else while (*s && *s != ' ' && *s != '\t') *o++ = *s++;
    *o++ = 0;
    for (;;) {
        while (*s == ' ' || *s == '\t') s++;
        if (!*s) break;
        v[n++] = (u64)o; bool q = false;
        while (*s && (q || (*s != ' ' && *s != '\t'))) {
            size_t b = 0; while (*s == '\\') { b++; s++; }
            if (*s == '"') { for (size_t i = 0; i < b / 2; i++) *o++ = '\\'; if (b & 1) *o++ = '"'; else if (q && s[1] == '"') { *o++ = '"'; s++; } else q = !q; s++; }
            else { while (b--) *o++ = '\\'; if (*s && (q || (*s != ' ' && *s != '\t'))) *o++ = *s++; }
        }
        *o++ = 0;
    }
    *P(u32, 1) = (u32)n; return (u64)v;
}

// ======== ole32 ========

static __thread u32 com_init;
F(CoInitializeEx) { return com_init++ ? 1 : 0; }
F(CoInitialize) { return com_init++ ? 1 : 0; }
F(CoUninitialize) { if (com_init) com_init--; return 0; }
#define f_OleInitialize f_CoInitialize
#define f_OleUninitialize f_CoUninitialize
F(CoInitializeSecurity) { return 0; }
F(CoTaskMemAlloc) { return (u64)heap_alloc(&proc_heap, arg(c, 0), false); }
F(CoTaskMemFree) { heap_free(&proc_heap, P(void, 0)); return 0; }
F(CoTaskMemRealloc) { if (!arg(c, 0)) return (u64)heap_alloc(&proc_heap, arg(c, 1), false); if (!arg(c, 1)) { heap_free(&proc_heap, P(void, 0)); return 0; } return (u64)heap_realloc(&proc_heap, P(void, 0), arg(c, 1), false, false); }
F(CoCreateGuid) { u8 *g = P(u8, 0); random_fill(g, 16); g[7] = (u8)((g[7] & 15) | 0x40); g[8] = (u8)((g[8] & 63) | 0x80); return 0; }
F(CoCreateInstance) { if (P(u64, 4)) *P(u64, 4) = 0; log_api("CoCreateInstance %08x: chưa có lớp COM nào", *P(u32, 0)); return 0x80040154; }
F(CoCreateInstanceEx) { return 0x80040154; }
F(CoGetClassObject) { if (P(u64, 4)) *P(u64, 4) = 0; return 0x80040154; }
F(CoFreeUnusedLibraries) { return 0; }
F(CoGetApartmentType) { if (!com_init) return 0x800401F0; *P(u32, 0) = 1; *P(u32, 1) = 0; return 0; }
F(PropVariantClear) { u8 *v = P(u8, 0); u16 t = *(u16 *)v; if (t == 30 || t == 31 || t == 72) heap_free(&proc_heap, *(void **)(v + 8)); memset(v, 0, 24); return 0; }
static void guid_text(const u8 *g, char *o) { sprintf(o, "{%08X-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X}", *(const u32 *)g, *(const u16 *)(g + 4), *(const u16 *)(g + 6), g[8], g[9], g[10], g[11], g[12], g[13], g[14], g[15]); }
F(StringFromGUID2) { char t[40]; if (I32(2) < 39) return 0; guid_text(P(u8, 0), t); a2w(t, -1, P(u16, 1), 39); return 39; }
F(StringFromCLSID) { char t[40]; guid_text(P(u8, 0), t); u16 *o = heap_alloc(&proc_heap, 78, false); a2w(t, -1, o, 39); *P(u64, 1) = (u64)o; return 0; }
F(CLSIDFromString) {
    char s[64]; unsigned a, b, d, e[8]; u8 *g = P(u8, 1);
    memset(g, 0, 16); if (!P(u16, 0)) return 0;
    w2a(P(u16, 0), -1, s, sizeof s);
    if (strlen(s) != 38 || sscanf(s, "{%8x-%4x-%4x-%2x%2x-%2x%2x%2x%2x%2x%2x}", &a, &b, &d, e, e + 1, e + 2, e + 3, e + 4, e + 5, e + 6, e + 7) != 11) return 0x800401F3;
    *(u32 *)g = a; *(u16 *)(g + 4) = (u16)b; *(u16 *)(g + 6) = (u16)d; for (int i = 0; i < 8; i++) g[8 + i] = (u8)e[i];
    return 0;
}
#define f_IIDFromString f_CLSIDFromString
F(IsEqualGUID) { return !memcmp(P(void, 0), P(void, 1), 16); }

// ======== version: đọc RT_VERSION từ tệp PE trên đĩa ========

static u8 *version_read(const char *win, u32 *size) { // NULL nếu không có; người gọi free
    char h[PMAX]; struct stat st; int fd; u8 *r = NULL;
    if (!win || !path_host(win, h, sizeof h) || (fd = open(h, O_RDONLY | O_CLOEXEC)) < 0) return NULL;
    if (fstat(fd, &st) || st.st_size < 512) { close(fd); return NULL; }
    u64 n = (u64)st.st_size; const u8 *b = mmap(NULL, n, PROT_READ, MAP_PRIVATE, fd, 0); close(fd);
    if (b == MAP_FAILED) return NULL;
    #define IN(at, len) ((u64)(at) + (len) <= n)
    #define RD32(at) (*(const u32 *)(b + (at)))
    #define RD16(at) (*(const u16 *)(b + (at)))
    u32 pe = RD32(0x3C); if (b[0] != 'M' || !IN(pe, 264) || RD32(pe) != 0x4550) goto end;
    u32 opt = pe + 24, dir = opt + (RD16(opt) == 0x20B ? 112 : 96) + 16, rva = RD32(dir), sec = opt + RD16(pe + 20), ns = RD16(pe + 6), root = 0, delta = 0;
    for (u32 i = 0; i < ns && IN(sec + i * 40, 40); i++) { u32 s = sec + i * 40, va = RD32(s + 12), vs = RD32(s + 8) > RD32(s + 16) ? RD32(s + 8) : RD32(s + 16); if (rva >= va && rva < va + vs) { delta = va - RD32(s + 20); root = rva - delta; } }
    u32 at = root; if (!rva || !root) goto end;
    for (int level = 0; level < 3; level++) { // loại 16, rồi mục đầu, rồi ngôn ngữ đầu
        if (!IN(at, 16)) goto end;
        u32 cnt = RD16(at + 12) + RD16(at + 14), hit = 0;
        for (u32 i = 0; i < cnt && IN(at + 16 + i * 8, 8); i++) if (level || RD32(at + 16 + i * 8) == 16) { hit = RD32(at + 20 + i * 8); break; }
        if (!hit) goto end;
        at = root + (hit & 0x7fffffff);
    }
    if (IN(at, 8)) { u32 off = RD32(at) - delta, len = RD32(at + 4); if (IN(off, len) && len > 92) { r = malloc(len); memcpy(r, b + off, len); *size = len; } }
end:
    munmap((void *)b, n);
    return r;
}
static u64 ver_size(Cpu *c, const char *p, u32 *zero) { u32 n = 0; u8 *v = version_read(p, &n); if (zero) *zero = 0; free(v); return v ? n * 2 + 4 : fail(c, E_NORESTYPE); } // phần sau để VerQueryValueA đổi chữ
static u64 ver_get(Cpu *c, const char *p, u32 cap, u8 *o) { u32 n = 0; u8 *v = version_read(p, &n); if (!v) return fail(c, E_NORESTYPE); memcpy(o, v, n < cap ? n : cap); free(v); return n <= cap ? 1 : fail(c, E_SMALLBUF); }
AW(GetFileVersionInfoSize) { STR(p, 0); return ver_size(c, p, P(u32, 1)); }
AW(GetFileVersionInfoSizeEx) { STR(p, 1); return ver_size(c, p, P(u32, 2)); }
AW(GetFileVersionInfo) { STR(p, 0); return ver_get(c, p, U32(2), P(u8, 3)); }
AW(GetFileVersionInfoEx) { STR(p, 1); return ver_get(c, p, U32(3), P(u8, 4)); }
AW(VerQueryValue) { // khối: độ dài, độ dài giá trị, loại, tên UTF-16, giá trị, các khối con; mọi thứ thẳng hàng 4
    STR(path, 1); u8 *b = P(u8, 0), *base = b; char name[128];
    for (const char *p = path ? path : "\\";;) {
        while (is_sep(*p)) p++;
        u16 vlen = *(u16 *)(b + 2), type = *(u16 *)(b + 4); size_t k = wlen((u16 *)(b + 6)); u8 *val = base + round_up((u64)(b - base) + 6 + (k + 1) * 2, 4), *end = b + *(u16 *)b;
        if (!*p) {
            if (w || type != 1) { *P(u64, 2) = (u64)val; if (P(u32, 3)) *P(u32, 3) = vlen; return 1; }
            // bản A: đổi sang UTF-8 ở nửa sau của vùng đệm, cùng chỗ mỗi lần
            u8 *t = base + *(u16 *)base + 4 + (val - base) / 2; size_t n = w2a((u16 *)val, -1, (char *)t, vlen + 1u);
            *P(u64, 2) = (u64)t; if (P(u32, 3)) *P(u32, 3) = vlen ? (u32)n + 1 : 0; return 1;
        }
        size_t n = strcspn(p, "\\/"); u8 *kid = base + round_up((u64)(val - base) + (type == 1 ? vlen * 2u : vlen), 4), *hit = NULL;
        for (; kid + 6 < end && *(u16 *)kid; kid = base + round_up((u64)(kid - base) + *(u16 *)kid, 4)) { w2a((u16 *)(kid + 6), -1, name, sizeof name); if (strlen(name) == n && !cmpin(name, p, n)) { hit = kid; break; } }
        if (!hit) { if (P(u32, 3)) *P(u32, 3) = 0; return fail(c, E_NORESTYPE); }
        b = hit; p += n;
    }
}
AW(VerLanguageName) { return str_out(P(void, 1), U32(2), "English (United States)", w); }

// ======== psapi ========

static u64 enum_modules(Cpu *c) { u64 *o = P(u64, 1); u32 cap = U32(2) / 8, n = 0; for (Module *m = modules; m; m = m->next, n++) if (n < cap) o[n] = m->base; if (main_module && cap) for (u32 i = 1; i < n && i < cap; i++) if (o[i] == main_module->base) { o[i] = o[0]; o[0] = main_module->base; } *P(u32, 3) = n * 8; return 1; }
F(EnumProcessModules) { return enum_modules(c); }
F(EnumProcessModulesEx) { return enum_modules(c); }
F(EnumProcesses) { u32 n = U32(1) >= 4; if (n) *P(u32, 0) = (u32)getpid(); *P(u32, 2) = n * 4; return 1; }
static u64 module_text(Cpu *c, int i, bool full, bool w) { Module *m = arg(c, i) ? module_at(arg(c, i)) : main_module; if (!m) return fail(c, E_HANDLE); const char *s = m->path, *b = strrchr(s, '\\'); if (!full && b) s = b + 1; u32 cap = U32(i + 2), r = str_out(P(void, i + 1), cap, s, w); return r < cap ? r : cap; }
AW(GetModuleBaseName) { return module_text(c, 1, false, w); }
AW(GetModuleFileNameEx) { return module_text(c, 1, true, w); }
AW(GetMappedFileName) { return module_text(c, 1, true, w); }
F(GetModuleInformation) { Module *m = module_at(arg(c, 1)); if (!m) return fail(c, E_HANDLE); u64 *o = P(u64, 2); if (U32(3) < 24) return fail(c, E_SMALLBUF); o[0] = m->base; o[1] = (u32)m->size; o[2] = m->entry; return 1; }
AW(GetProcessImageFileName) { u32 cap = U32(2), r = str_out(P(void, 1), cap, main_module ? main_module->path : "", w); return r < cap ? r : 0; }
AW(QueryFullProcessImageName) { u32 *n = P(u32, 3), cap = *n, r = str_out(P(void, 2), cap, main_module ? main_module->path : "", w); if (r >= cap) return fail(c, E_SMALLBUF); *n = r; return 1; }
F(EmptyWorkingSet) { return 1; }
F(GetPerformanceInfo) { memset(P(void, 0), 0, U32(1)); return 1; }

// ======== ntdll ========

enum { ST_OK = 0, ST_INFOLEN = 0xC0000004, ST_BADCLASS = 0xC0000003, ST_PARAM = 0xC000000D, ST_HANDLE = 0xC0000008 };
static const struct { u32 st, err; } nt_err[] = {
    { 0, 0 }, { 0x103, E_PENDING }, { 0x102, E_TIMEOUT }, { 0x80000005, E_MOREDATA }, { 0x80000006, E_NOMOREFILES }, { 0x8000001A, E_NOMOREITEMS }, { 0xC0000001, 31 }, { 0xC0000002, E_FUNCTION }, { 0xC0000003, E_PARAM }, { 0xC0000004, E_BADLENGTH }, { 0xC0000005, E_NOACCESS },
    { 0xC0000008, E_HANDLE }, { 0xC000000D, E_PARAM }, { 0xC000000E, E_NOFILE }, { 0xC000000F, E_NOFILE }, { 0xC0000010, E_FUNCTION }, { 0xC0000011, E_EOF }, { 0xC0000017, E_MEMORY }, { 0xC0000018, E_BADADDR }, { 0xC000001C, E_FUNCTION }, { 0xC0000022, E_ACCESS }, { 0xC0000023, E_SMALLBUF },
    { 0xC0000024, E_HANDLE }, { 0xC0000033, E_NAME }, { 0xC0000034, E_NOFILE }, { 0xC0000035, E_EXISTS }, { 0xC000003A, E_NOPATH }, { 0xC0000043, E_SHARING }, { 0xC0000045, E_PARAM }, { 0xC0000054, E_LOCKED }, { 0xC000007A, 127 }, { 0xC000007B, 193 }, { 0xC000007F, E_DISKFULL }, { 0xC000009A, E_NOSYSRES },
    { 0xC00000BA, E_ACCESS }, { 0xC00000BB, E_NOTSUPPORTED }, { 0xC0000101, E_NOTEMPTY }, { 0xC0000103, E_NOTADIR }, { 0xC0000120, 995 }, { 0xC0000135, 126 }, { 0xC0000139, 127 }, { 0xC000014B, E_BROKENPIPE }, { 0xC0000225, E_NOTFOUND }, { 0xC00000FD, 1001 },
};
static u32 to_status(u32 e) { if (!e) return 0; for (size_t i = 0; i < sizeof nt_err / sizeof *nt_err; i++) if (nt_err[i].err == e && nt_err[i].st >> 30 == 3) return nt_err[i].st; return 0xC0000001; }
F(RtlNtStatusToDosError) { u32 s = U32(0); if (s >> 16 == 0xC007 || s >> 16 == 0x8007) return s & 0xffff; for (size_t i = 0; i < sizeof nt_err / sizeof *nt_err; i++) if (nt_err[i].st == s) return nt_err[i].err; return 317; }
#define f_RtlNtStatusToDosErrorNoTeb f_RtlNtStatusToDosError
F(RtlGetLastWin32Error) { return get_err(c); }
#define f_RtlSetLastWin32Error f_SetLastError
#define f_RtlRestoreLastWin32Error f_SetLastError
F(RtlSetLastWin32ErrorAndNtStatusFromNtStatus) { return fail(c, (u32)f_RtlNtStatusToDosError(c)); }
F(RtlGetCurrentPeb) { return *(u64 *)(c->gs + TEB_PEB); }
F(NtClose) { return handle_close(arg(c, 0)) ? 0 : ST_HANDLE; }
F(NtQuerySystemInformation) {
    u32 cls = U32(0), cap = U32(2), n = 0; u8 b[64 * 48] = { 0 }; int cpus = cpu_count(); struct sysinfo si; sysinfo(&si);
    switch (cls) {
    case 0: n = 64; *(u32 *)(b + 4) = 156250; *(u32 *)(b + 8) = 4096; *(u32 *)(b + 12) = (u32)(si.totalram * si.mem_unit / PG); *(u32 *)(b + 16) = 1; *(u32 *)(b + 20) = (u32)(si.totalram * si.mem_unit / PG); *(u32 *)(b + 24) = 65536; *(u64 *)(b + 32) = 0x10000; *(u64 *)(b + 40) = 0x7FFFFFFEFFFF; *(u64 *)(b + 48) = cpu_mask(); b[56] = (u8)cpus; break;
    case 1: n = 12; *(u16 *)b = 9; *(u16 *)(b + 2) = 6; *(u16 *)(b + 4) = 0x170a; *(u16 *)(b + 6) = (u16)cpus; break;
    case 3: n = 48; *(u64 *)b = now_ft() - (u64)si.uptime * 10000000; *(u64 *)(b + 8) = now_ft(); *(i64 *)(b + 16) = -tz_off() * 10000000; break;
    case 8: n = (u32)cpus * 48; break; // thời gian từng lõi: để 0
    case 35: n = 2; b[1] = 1; break; // không có trình gỡ lỗi kernel
    default: log_api("NtQuerySystemInformation %u: chưa có", cls); return ST_BADCLASS;
    }
    if (P(u32, 3)) *P(u32, 3) = n;
    if (cap < n) return ST_INFOLEN;
    memcpy(P(void, 1), b, n); return 0;
}
F(NtQueryInformationProcess) {
    u32 cls = U32(1), cap = U32(3), n = 8; u64 v[6] = { 0 };
    switch (cls) {
    case 0: n = 48; v[0] = 0x103; v[1] = *(u64 *)(c->gs + TEB_PEB); v[2] = cpu_mask(); v[3] = 8; v[4] = (u32)getpid(); v[5] = (u32)getppid(); break;
    case 7: case 26: break; // cổng gỡ lỗi, WOW64: không
    case 30: return 0xC0000353; // không có đối tượng gỡ lỗi
    case 31: n = 4; v[0] = 1; break;
    default: return ST_BADCLASS;
    }
    if (P(u32, 4)) *P(u32, 4) = n;
    if (cap < n) return ST_INFOLEN;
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
F(NtQueryTimerResolution) { *P(u32, 0) = 156250; *P(u32, 1) = 5000; *P(u32, 2) = 10000; return 0; }
F(NtSetTimerResolution) { *P(u32, 2) = 10000; return 0; }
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
F(AreFileApisANSI) { return 1; }
F(SetFileApisToANSI) { return 0; }
F(SetFileApisToOEM) { return 0; }
F(SetHandleCount) { return U32(0); }
F(DiscardVirtualMemory) { return 0; }
F(OfferVirtualMemory) { return 0; }
F(ReclaimVirtualMemory) { return 0; }
F(FlushProcessWriteBuffers) { atomic_thread_fence(memory_order_seq_cst); if (syscall(SYS_membarrier, 1, 0)) atomic_thread_fence(memory_order_seq_cst); return 0; } // MEMBARRIER_CMD_GLOBAL: mọi luồng đều thấy các ghi trước đó
F(GetEnabledXStateFeatures) { return 3; } // x87 và SSE
F(GetXStateFeaturesMask) { *P(u64, 1) = 3; return 1; }
AW(GetCompressedFileSize) { STR(p, 0); char h[PMAX]; struct stat st; if (!host_of(c, p, h)) return BAD32; if (stat(h, &st)) return failv(c, path_err(h), BAD32); if (P(u32, 1)) *P(u32, 1) = (u32)((u64)st.st_size >> 32); set_err(c, 0); return (u32)st.st_size; }
F(ReOpenFile) { // mở lại cùng tệp với quyền khác
    File *f = file_get(c, arg(c, 0), 0); char p[PMAX]; if (!f) return BAD_HANDLE;
    if (f->host) path_win(f->host, p, sizeof p); else *p = 0;
    obj_put(&f->o); return file_open(c, p, U32(1), U32(2), 3, U32(3));
}
F(ReadFileEx) { return fail(c, E_NOTSUPPORTED); }
F(WriteFileEx) { return fail(c, E_NOTSUPPORTED); }
AW(GetVolumeNameForVolumeMountPoint) { STR(p, 0); int d = drive_of(p); if (d != 'C' && d != 'Z') return fail(c, E_NAME); char t[64]; snprintf(t, sizeof t, "\\\\?\\Volume{56474c00-0000-0000-0000-0000000000%02x}\\", d); if (U32(2) < strlen(t) + 1) return fail(c, E_TOOLONG); str_out(P(void, 1), U32(2), t, w); return 1; }
AW(GetBinaryType) { STR(p, 0); char h[PMAX]; if (!host_of(c, p, h)) return 0; if (access(h, R_OK)) return fail(c, path_err(h)); *P(u32, 1) = 6; return 1; }
F(GetProcessIoCounters) { memset(P(void, 1), 0, 48); return 1; }
F(QueryProcessCycleTime) { struct rusage r; getrusage(RUSAGE_SELF, &r); *P(u64, 1) = ((u64)(r.ru_utime.tv_sec + r.ru_stime.tv_sec) * 1000000 + (u64)(r.ru_utime.tv_usec + r.ru_stime.tv_usec)) * 2800; return 1; }
F(GetProcessGroupAffinity) { u16 *n = P(u16, 1); if (*n < 1) { *n = 1; return fail(c, E_SMALLBUF); } *n = 1; *P(u16, 2) = 0; return 1; }
F(GetProcessInformation) { return fail(c, E_PARAM); }
F(GetSystemCpuSetInformation) { if (P(u32, 2)) *P(u32, 2) = 0; return fail(c, E_NOTSUPPORTED); }
F(GetProcessDefaultCpuSets) { if (P(u32, 3)) *P(u32, 3) = 0; return 1; }
F(SetProcessDefaultCpuSets) { return 1; }
F(IsProcessInJob) { *P(u32, 2) = 0; return 1; }
static void bare_free(Obj *o) { free(o); }
static u64 bare_object(void) { Obj *o = calloc(1, sizeof *o); obj_init(o, OBJ_OTHER, bare_free); return handle_new(o); }
AW(CreateJobObject) { return bare_object(); }
F(AssignProcessToJobObject) { return 1; }
F(SetInformationJobObject) { return 1; }
F(QueryInformationJobObject) { if (P(void, 2)) memset(P(void, 2), 0, U32(3)); return 1; }
F(TerminateJobObject) { return fail(c, E_ACCESS); }
AW(CreateActCtx) { return 0x41435458; }
F(ActivateActCtx) { if (P(u64, 1)) *P(u64, 1) = 1; return 1; }
F(DeactivateActCtx) { return 1; }
F(ReleaseActCtx) { return 0; }
F(AddRefActCtx) { return 0; }
F(GetCurrentActCtx) { *P(u64, 0) = 0; return 1; }
F(QueryActCtxW) { return fail(c, E_PARAM); }
AW(FindActCtxSectionString) { return fail(c, 14007); }
F(PowerCreateRequest) { return bare_object(); }
F(PowerSetRequest) { return 1; }
F(PowerClearRequest) { return 1; }
F(UnregisterApplicationRestart) { return 0; }
F(RegisterApplicationRecoveryCallback) { return 0; }
F(WerSetFlags) { return 0; }
F(WerGetFlags) { *P(u32, 1) = 0; return 0; }
F(WerRegisterMemoryBlock) { return 0; }
F(WerRegisterFile) { return 0; }
F(WerRegisterRuntimeExceptionModule) { return 0; }
F(AppPolicyGetProcessTerminationMethod) { *P(u32, 1) = 0; return 0; }
F(AppPolicyGetThreadInitializationType) { *P(u32, 1) = 0; return 0; }
F(AppPolicyGetShowDeveloperDiagnostic) { *P(u32, 1) = 0; return 0; }
F(AppPolicyGetWindowingModel) { *P(u32, 1) = 3; return 0; }
F(InitializeProcThreadAttributeList) { u64 *n = P(u64, 3), have = *n; *n = 24 + 24ull * U32(1); if (!arg(c, 0) || have < *n) return fail(c, E_SMALLBUF); memset(P(void, 0), 0, *n); return 1; }
F(UpdateProcThreadAttribute) { return 1; }
F(DeleteProcThreadAttributeList) { return 0; }
F(WinExec) { return 2; }
F(IsSystemResumeAutomatic) { return 0; }
F(GetDevicePowerState) { *P(u32, 1) = 1; return 1; }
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
AW(EnumDateFormats) { call_string(c, arg(c, 0), U32(2) & 2 ? "dddd, MMMM d, yyyy" : "M/d/yyyy", w, 1, 0, 0); return 1; }
AW(EnumTimeFormats) { call_string(c, arg(c, 0), "h:mm:ss tt", w, 1, 0, 0); return 1; }
AW(EnumUILanguages) { call_string(c, arg(c, 0), U32(1) & 4 ? "0409" : "en-US", w, 2, arg(c, 2), 0); return 1; }
F(GetNLSVersion) { u32 *o = P(u32, 2); if (o[0] < 12) return fail(c, E_SMALLBUF); o[1] = 0x60305; o[2] = 0x60305; return 1; }
F(GetNLSVersionEx) { u32 *o = P(u32, 2); if (o[0] < 12) return fail(c, E_SMALLBUF); memset(o + 1, 0, o[0] - 4); o[1] = 0x60305; o[2] = 0x60305; return 1; }
F(IsNLSDefinedString) { return 1; }
F(GetUserDefaultGeoName) { return nls_out(c, P(void, 0), I32(1), "US", true); }
F(GetCalendarInfoEx) { return P(u32, 6) ? (*P(u32, 6) = 2049, 2) : locale_info(c, 0x1F, P(void, 4), I32(5), true); }
static u64 find_nls(Cpu *c, i32 *found) {
    u32 fl = U32(1), cmp = fl & 0x0F0F003Fu; const u16 *a = P(u16, 2), *b = P(u16, 4); if (!a || !b) return failv(c, E_PARAM, BAD32);
    i64 n = I32(3) < 0 ? (i64)wlen(a) : I32(3), m = I32(5) < 0 ? (i64)wlen(b) : I32(5); bool back = fl & 0x800000, one = fl & 0x300000;
    set_err(c, 0);
    for (i64 k = 0; k + m <= n; k++) { i64 i = back || fl & 0x200000 ? n - m - k : k; if (collate(a + i, (size_t)m, b, (size_t)m, cmp) == 2) { if (found) *found = (i32)m; return (u64)i; } if (one) break; }
    return BAD32;
}
F(FindNLSString) { return find_nls(c, P(i32, 6)); }
F(FindNLSStringEx) { return find_nls(c, P(i32, 6)); }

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
    if (st & 0x200) { char t[PMAX]; if (host_of(c, p, t) && !unlink(t)) return 1; return BAD32; } // OF_DELETE
    h = st & 0x1000 ? (u32)file_open(c, p, 0xC0000000u, 3, 2, 0) : lopen(c, p, st);
    if (h == BAD32) *(u16 *)(o + 2) = (u16)get_err(c); else if (st & 0x4000) handle_close(h); // OF_EXIST: chỉ hỏi có hay không
    return h;
}

// Ảnh chụp hệ thống: chỉ thấy tiến trình này, module của nó và luồng đang gọi
typedef struct { Obj o; u32 flags; int p, m, t; } Snap;
F(CreateToolhelp32Snapshot) { Snap *s = calloc(1, sizeof *s); obj_init(&s->o, OBJ_OTHER, bare_free); s->flags = U32(0); return handle_new(&s->o); }
static Snap *snap_get(Cpu *c) { return (Snap *)handle_get(arg(c, 0), OBJ_OTHER); }
static u64 snap_process(Cpu *c, bool first, bool w) {
    Snap *s = snap_get(c); u8 *o = P(u8, 1); if (!s) return 0;
    if (first) s->p = 0;
    int i = s->flags & 2 ? s->p++ : 9; obj_put(&s->o); if (i > 1) return fail(c, E_NOMOREFILES);
    memset(o + 4, 0, w ? 564 : 300); *(u32 *)(o + 8) = i ? (u32)getpid() : (u32)getppid(); *(u32 *)(o + 28) = 1; *(u32 *)(o + 32) = i ? (u32)getppid() : 1; *(i32 *)(o + 36) = 8;
    str_out(o + 44, 260, i ? main_module ? main_module->name : "" : "explorer.exe", w); return 1;
}
F(Process32First) { return snap_process(c, true, false); }
F(Process32Next) { return snap_process(c, false, false); }
F(Process32FirstW) { return snap_process(c, true, true); }
F(Process32NextW) { return snap_process(c, false, true); }
static u64 snap_module(Cpu *c, bool first, bool w) {
    Snap *s = snap_get(c); u8 *o = P(u8, 1); if (!s) return 0;
    if (first) s->m = 0;
    int i = s->flags & 0x18 ? s->m++ : 1 << 30; obj_put(&s->o);
    Module *m = i ? modules : main_module; // EXE luôn đứng đầu
    if (i) { for (i--; m && (m == main_module || i > 0); m = m->next) if (m != main_module) i--; }
    if (!m) return fail(c, E_NOMOREFILES);
    memset(o + 4, 0, w ? 1076 : 564); *(u32 *)(o + 4) = 1; *(u32 *)(o + 8) = (u32)getpid(); *(u32 *)(o + 12) = *(u32 *)(o + 16) = 1; *(u64 *)(o + 24) = *(u64 *)(o + 40) = m->base; *(u32 *)(o + 32) = (u32)m->size;
    str_out(o + 48, 256, m->name, w); str_out(o + 48 + (w ? 512 : 256), 260, m->path, w); return 1;
}
F(Module32First) { return snap_module(c, true, false); }
F(Module32Next) { return snap_module(c, false, false); }
F(Module32FirstW) { return snap_module(c, true, true); }
F(Module32NextW) { return snap_module(c, false, true); }
static u64 snap_thread(Cpu *c, bool first) { Snap *s = snap_get(c); u32 *o = P(u32, 1); if (!s) return 0; if (first) s->t = 0; int i = s->flags & 4 ? s->t++ : 1; obj_put(&s->o); if (i || !self) return fail(c, E_NOMOREFILES); o[1] = 0; o[2] = self->id; o[3] = (u32)getpid(); o[4] = 8; o[5] = o[6] = 0; return 1; }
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
    size_t n = 0; for (const char *s = f + cut; *s; s++) if (*s == '\\' && s[1]) n += (size_t)snprintf(o + n, sizeof o - n, n ? "\\.." : "..");
    const char *rest = b + cut; if (*rest == '\\') rest++;
    snprintf(o + n, sizeof o - n, "%s%s", n ? "\\" : ".\\", rest); put_back(c, 0, o, w); return 1;
}
static u64 byte_size(u64 v, void *o, u32 cap, bool w) { static const char *const u[] = { "KB", "MB", "GB", "TB", "PB", "EB" }; char t[40]; double d = (double)v; int i = -1; while (d >= 1000 && i < 5) { d /= 1024; i++; } if (i < 0) snprintf(t, sizeof t, "%llu bytes", (unsigned long long)v); else snprintf(t, sizeof t, d < 10 ? "%.2f %s" : d < 100 ? "%.1f %s" : "%.0f %s", d, u[i]); str_out(o, cap, t, w); return (u64)o; }
F(StrFormatByteSizeA) { return byte_size(U32(0), P(void, 1), U32(2), false); }
F(StrFormatByteSizeW) { return byte_size(arg(c, 0), P(void, 1), U32(2), true); }
F(StrFormatByteSize64A) { return byte_size(arg(c, 0), P(void, 1), U32(2), false); }
F(StrCpyW) { return f_lstrcpyW(c); }
F(StrCatW) { return f_lstrcatW(c); }
F(StrCpyNW) { return f_lstrcpynW(c); }
AW(StrTrim) { STR(s, 0); STR(set, 1); char t[PMAX]; if (!s || !set) return 0; size_t a = strspn(s, set), n = strlen(s); while (n > a && strchr(set, s[n - 1])) n--; if (n - a == strlen(s)) return 0; snprintf(t, sizeof t, "%.*s", (int)(n - a), s + a); str_out(P(void, 0), PMAX, t, w); return 1; }
AW(SHGetValue) { STR(p, 1); STR(n, 2); REG_BEGIN(k, arg(c, 0)); if (!rc) { Key *t = key_walk(k, p, false, NULL); Val *v = t ? val_find(t, n) : NULL; rc = v ? val_out(v, P(u32, 3), P(void, 4), P(u32, 5), w) : E_NOFILE; } REG_END(); }
AW(SHSetValue) { STR(p, 1); STR(n, 2); REG_BEGIN(k, arg(c, 0)); if (!rc) rc = reg_store(key_walk(k, p, true, NULL), n, U32(3), P(void, 4), U32(5), w); REG_END(); }
AW(SHDeleteKey) { return reg_delete(c, w, true); }

// ======== shell32: phần thêm ========

AW(Shell_NotifyIcon) { return 1; }
AW(SHBrowseForFolder) { return 0; }
AW(SHGetPathFromIDList) { return 0; }
F(SHGetSpecialFolderLocation) { if (P(u64, 2)) *P(u64, 2) = 0; return 0x80004005; }
F(SHGetFolderLocation) { if (P(u64, 4)) *P(u64, 4) = 0; return 0x80004005; }
F(SHGetDesktopFolder) { *P(u64, 0) = 0; return 0x80004005; }
F(SHParseDisplayName) { if (P(u64, 2)) *P(u64, 2) = 0; return 0x80004005; }
F(SHOpenFolderAndSelectItems) { return 0x80004005; }
F(SHCreateItemFromParsingName) { if (P(u64, 3)) *P(u64, 3) = 0; return 0x80004005; }
F(SHGetPropertyStoreForWindow) { if (P(u64, 2)) *P(u64, 2) = 0; return 0x80004005; }
F(SHAppBarMessage) { return 0; }
F(SHGetStockIconInfo) { return 0x80004005; }
AW(ExtractIcon) { return 0; }
AW(ExtractIconEx) { return 0; }
AW(FindExecutable) { return 31; }

// ======== ole32: phần thêm ========

#define f_StringFromIID f_StringFromCLSID
F(CLSIDFromProgID) { memset(P(void, 1), 0, 16); return 0x800401F3; }
F(RegisterDragDrop) { return 0; }
F(RevokeDragDrop) { return 0; }
F(CoRegisterMessageFilter) { if (P(u64, 1)) *P(u64, 1) = 0; return 0; }
F(CoLockObjectExternal) { return 0; }
F(CoDisconnectObject) { return 0; }
F(CoSetProxyBlanket) { return 0; }
F(CoGetCurrentProcess) { return (u32)getpid(); }
F(CreateStreamOnHGlobal) { *P(u64, 2) = 0; return 0x80004001; }
F(OleFlushClipboard) { return 0; }

// ======== oleaut32 ========

static u64 bstr(const void *s, u32 bytes) { u8 *p = heap_alloc(&proc_heap, bytes + 20ull, false); if (!p) return 0; p += 16; ((u32 *)p)[-1] = bytes; if (s) memcpy(p, s, bytes); p[bytes] = p[bytes + 1] = 0; return (u64)p; } // độ dài nằm ngay trước chữ
static void bstr_free(u64 s) { if (s) heap_free(&proc_heap, (u8 *)s - 16); }
F(SysAllocString) { return arg(c, 0) ? bstr(P(void, 0), (u32)wlen(P(u16, 0)) * 2) : 0; }
F(SysAllocStringLen) { return bstr(P(void, 0), U32(1) * 2); }
F(SysAllocStringByteLen) { return bstr(P(void, 0), U32(1)); }
F(SysFreeString) { bstr_free(arg(c, 0)); return 0; }
F(SysStringLen) { return arg(c, 0) ? P(u32, 0)[-1] / 2 : 0; }
F(SysStringByteLen) { return arg(c, 0) ? P(u32, 0)[-1] : 0; }
F(SysReAllocString) { u64 n = arg(c, 1) ? bstr(P(void, 1), (u32)wlen(P(u16, 1)) * 2) : 0; bstr_free(*P(u64, 0)); *P(u64, 0) = n; return 1; }
F(VariantInit) { memset(P(void, 0), 0, 24); return 0; }
F(VariantClear) { u8 *v = P(u8, 0); if (*(u16 *)v == 8) bstr_free(*(u64 *)(v + 8)); memset(v, 0, 24); return 0; }

// ======== ntdll: phần thêm ========

static u64 nt_rw(Cpu *c, bool wr) {
    u64 *io = P(u64, 4), *at = P(u64, 7); u32 n = U32(6), got = 0, old = get_err(c), st = 0; Ov ov = { 0 };
    if (at && *at < ~0ull - 1) { ov.off = (u32)*at; ov.off_hi = (u32)(*at >> 32); } else at = NULL;
    if (!file_rw(c, arg(c, 0), P(void, 5), n, &got, at ? &ov : NULL, wr)) st = to_status(get_err(c));
    else if (!wr && n && !got) st = 0xC0000011;
    set_err(c, old); io[0] = st; io[1] = got;
    if (arg(c, 1)) event_set(c, arg(c, 1));
    return st;
}
F(NtReadFile) { return nt_rw(c, false); }
F(NtWriteFile) { return nt_rw(c, true); }
static u64 nt_open(Cpu *c, u32 share, u32 disp, u32 opt, u32 attr) {
    static const u8 map[6] = { 2, 3, 1, 4, 5, 2 }; const u64 *oa = P(u64, 2); u64 *io = P(u64, 3); UStr *name = (UStr *)oa[2]; char p[PMAX * 2] = ""; u32 old = get_err(c), access = U32(1);
    if (disp > 5) return ST_PARAM;
    if (oa[1]) { File *f = file_get(c, oa[1], 0); if (!f) { set_err(c, old); return ST_HANDLE; } path_win(f->host ? f->host : "/", p, sizeof p - 1); obj_put(&f->o); if (name->len) strcat(p, "\\"); }
    size_t k = strlen(p); w2a((u16 *)name->buf, name->len / 2, p + k, sizeof p - k);
    if (opt & 1 && (disp == 2 || disp == 3)) { char h[PMAX]; if (path_host(p, h, sizeof h) && mkdir(h, 0777) && (disp == 2 || errno != EEXIST)) { u32 e = path_err(h); return to_status(e); } disp = 1; } // FILE_DIRECTORY_FILE
    u64 h = file_open(c, p, access, share, map[disp], (attr & 0xffff) | 0x02000000 | (opt & 0x1000 ? 0x04000000 : 0)); u32 e = get_err(c);
    set_err(c, old);
    if (h == BAD_HANDLE) return to_status(e);
    if (opt & 0x41) { struct stat st; File *f = (File *)handle_get(h, OBJ_FILE); fstat(f->fd, &st); obj_put(&f->o); bool dir = S_ISDIR(st.st_mode); if (dir != !!(opt & 1)) { handle_close(h); return dir ? 0xC00000BA : 0xC0000103; } }
    *P(u64, 0) = h; io[0] = 0; io[1] = e == E_EXISTS || disp == 1 ? 1 : 2; return 0;
}
F(NtCreateFile) { return nt_open(c, U32(6), U32(7), U32(8), U32(5)); }
F(NtOpenFile) { return nt_open(c, U32(4), 1, U32(5), 0); }
// Lớp thông tin của tệp: Go và vài bộ cài gọi thẳng ntdll
F(NtQueryInformationFile) {
    u64 *io = P(u64, 1); u8 *b = P(u8, 2); u32 n = U32(3), k = U32(4), old = get_err(c); struct stat st;
    File *f = (File *)handle_get(arg(c, 0), OBJ_FILE);
    set_err(c, old);
    if (!f) return ST_HANDLE;
    static const u8 need[36] = { [4] = 40, [5] = 24, [6] = 8, [7] = 4, [8] = 4, [14] = 8, [16] = 4, [17] = 4, [35] = 8 };
    u32 r = k >= sizeof need || !need[k] ? ST_BADCLASS : n < need[k] ? ST_INFOLEN : fstat(f->fd, &st) ? ST_HANDLE : 0;
    if (!r) {
        memset(b, 0, need[k]); u64 q[5] = { 0 }; bool dir = S_ISDIR(st.st_mode);
        switch (k) {
        case 4: q[0] = q[1] = q[2] = q[3] = (u64)st.st_mtim.tv_sec * 10000000 + (u64)st.st_mtim.tv_nsec / 100 + 116444736000000000ull; q[4] = dir ? 0x10 : 0x80; memcpy(b, q, 40); break;
        case 5: q[0] = (u64)st.st_blocks * 512; q[1] = (u64)st.st_size; memcpy(b, q, 16); b[16] = (u8)st.st_nlink; b[21] = dir; break;
        case 6: q[0] = st.st_ino; memcpy(b, q, 8); break;
        case 8: { u32 v = f->access; memcpy(b, &v, 4); break; }
        case 14: { off_t at = lseek(f->fd, 0, SEEK_CUR); q[0] = at < 0 ? 0 : (u64)at; memcpy(b, q, 8); break; }
        case 16: { u32 v = 0x20; memcpy(b, &v, 4); break; } // FILE_SYNCHRONOUS_IO_NONALERT
        case 35: { u32 v = dir ? 0x10 : 0x80; memcpy(b, &v, 4); break; }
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
#define K(n) R("kernel32", n)
#define K2(n) K(n##A) K(n##W)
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
#define O(n) R("ole32", n)
#define E(n) R("version", n)
#define E2(n) E(n##A) E(n##W)
#define ZW(n) { "ntdll", "Zw" #n, f_Nt##n, NULL },
#define OA(n) R("oleaut32", n)
const Api api_core[] = {
    K(CloseHandle) K(DuplicateHandle) K(GetHandleInformation) K(SetHandleInformation) K(CompareObjectHandles) K(VirtualAlloc) K(VirtualAllocEx) K(VirtualFree) K(VirtualFreeEx) K(VirtualProtect)
    K(VirtualProtectEx) K(VirtualQuery) K(VirtualQueryEx) K(VirtualLock) K(VirtualUnlock) K(PrefetchVirtualMemory) K(FlushInstructionCache) K(GetLargePageMinimum) K(GetWriteWatch) K(ResetWriteWatch)
    K(ReadProcessMemory) K(WriteProcessMemory) K(IsBadReadPtr) K(IsBadWritePtr) K(IsBadCodePtr) K(IsBadStringPtrA) K(IsBadStringPtrW) K(GetProcessHeap) K(GetProcessHeaps) K(HeapCreate) K(HeapDestroy)
    K(HeapAlloc) K(HeapReAlloc) K(HeapFree) K(HeapSize) K(HeapValidate) K(HeapCompact) K(HeapLock) K(HeapUnlock) K(HeapWalk) K(HeapSetInformation) K(HeapQueryInformation) K(GlobalAlloc)
    K(GlobalReAlloc) K(GlobalFree) K(GlobalSize) K(GlobalLock) K(GlobalUnlock) K(GlobalHandle) K(GlobalFlags) K(LocalAlloc) K(LocalReAlloc) K(LocalFree) K(LocalSize) K(LocalLock) K(LocalUnlock)
    K(LocalHandle) K(LocalFlags) K2(GetFullPathName) K2(GetLongPathName) K2(GetShortPathName) K2(GetCurrentDirectory) K2(SetCurrentDirectory) K2(CreateFile) K(CreateFile2) K(ReadFile) K(WriteFile)
    K(GetOverlappedResult) K(GetOverlappedResultEx) K(CancelIo) K(CancelIoEx) K(CancelSynchronousIo) K(CreateIoCompletionPort) K(PostQueuedCompletionStatus) K(GetQueuedCompletionStatus)
    K(GetQueuedCompletionStatusEx) K(SetFileCompletionNotificationModes) K(SetFilePointer) K(SetFilePointerEx) K(GetFileSize) K(GetFileSizeEx) K(GetFileType) K(FlushFileBuffers) K(SetEndOfFile)
    K(SetFileValidData) K(LockFile) K(UnlockFile) K(LockFileEx) K(UnlockFileEx) K(GetFileTime) K(SetFileTime) K(GetFileInformationByHandle) K2(FindFirstFile) K2(FindFirstFileEx) K2(FindNextFile)
    K(FindClose) K2(FindFirstChangeNotification) K(ReadDirectoryChangesW) K(FindFirstStreamW) K2(DeleteFile) K2(RemoveDirectory) K2(CreateDirectory) K2(CreateDirectoryEx) K2(MoveFile) K2(MoveFileEx)
    K2(MoveFileWithProgress) K2(CopyFile) K2(CopyFileEx) K2(ReplaceFile) K2(CreateHardLink) K2(CreateSymbolicLink) K2(GetFileAttributes) K2(GetFileAttributesEx) K2(SetFileAttributes)
    K(GetFileInformationByHandleEx) K(SetFileInformationByHandle) K2(GetFinalPathNameByHandle) K2(GetDriveType) K(GetLogicalDrives) K2(GetLogicalDriveStrings) K2(GetDiskFreeSpaceEx)
    K2(GetDiskFreeSpace) K2(GetVolumeInformation) K(GetVolumeInformationByHandleW) K2(GetVolumePathName) K2(SetVolumeLabel) K2(QueryDosDevice) K(CreatePipe) K(PeekNamedPipe) K2(CreateNamedPipe) K2(WaitNamedPipe)
    K(SetNamedPipeHandleState) K(DeviceIoControl) K2(CreateFileMapping) K(CreateFileMapping2) K(CreateFileMappingFromApp) K2(OpenFileMapping) K(MapViewOfFile) K(MapViewOfFileEx)
    K(MapViewOfFileFromApp) K(UnmapViewOfFile) K(UnmapViewOfFileEx) K(UnmapViewOfFile2) K(FlushViewOfFile) K(GetStdHandle) K(SetStdHandle) K2(WriteConsole) K2(ReadConsole) K(GetConsoleMode)
    K(SetConsoleMode) K(GetConsoleScreenBufferInfo) K(GetConsoleScreenBufferInfoEx) K(GetLargestConsoleWindowSize) K(GetConsoleCursorInfo) K(SetConsoleCursorInfo) K(SetConsoleTextAttribute)
    K(SetConsoleCursorPosition) K2(FillConsoleOutputCharacter) K(FillConsoleOutputAttribute) K(GetNumberOfConsoleInputEvents) K2(ReadConsoleInput) K2(PeekConsoleInput) K(FlushConsoleInputBuffer)
    K(GetConsoleCP) K(GetConsoleOutputCP) K(SetConsoleCP) K(SetConsoleOutputCP) K2(SetConsoleTitle) K2(GetConsoleTitle) K(SetConsoleCtrlHandler) K(GenerateConsoleCtrlEvent) K(AllocConsole)
    K(FreeConsole) K(AttachConsole) K(GetConsoleWindow) K(GetConsoleProcessList) K(SetConsoleScreenBufferSize) K(SetConsoleWindowInfo) K(SetConsoleActiveScreenBuffer) K(GetCurrentConsoleFontEx)
    K(SetCurrentConsoleFontEx) K2(OutputDebugString) K(GetSystemTimeAsFileTime) K(GetSystemTimePreciseAsFileTime) K(GetSystemTime) K(GetLocalTime) K(SetSystemTime) K(SetLocalTime)
    K(FileTimeToSystemTime) K(SystemTimeToFileTime) K(FileTimeToLocalFileTime) K(LocalFileTimeToFileTime) K(SystemTimeToTzSpecificLocalTime) K(TzSpecificLocalTimeToSystemTime) K(CompareFileTime)
    K(FileTimeToDosDateTime) K(DosDateTimeToFileTime) K(GetTimeZoneInformation) K(GetTimeZoneInformationForYear) K(GetDynamicTimeZoneInformation) K(QueryPerformanceCounter)
    K(QueryPerformanceFrequency) K(QueryInterruptTime) K(QueryUnbiasedInterruptTime) K(GetTickCount) K(GetTickCount64) K(GetSystemTimeAdjustment) K2(GetDateFormat) K2(GetTimeFormat) K(GetDateFormatEx)
    K(GetTimeFormatEx) K2(GetEnvironmentVariable) K2(SetEnvironmentVariable) K(GetEnvironmentStrings) K(GetEnvironmentStringsA) K(GetEnvironmentStringsW) K2(FreeEnvironmentStrings)
    K2(ExpandEnvironmentStrings) K2(GetTempPath) K2(GetTempPath2) K2(GetTempFileName) K2(GetWindowsDirectory) K2(GetSystemWindowsDirectory) K2(GetSystemDirectory) K2(GetSystemWow64Directory)
    K2(GetComputerName) K2(GetComputerNameEx) K(ExitProcess) K(TerminateProcess) K(GetCurrentProcess) K(GetCurrentProcessId) K(GetProcessId) K(OpenProcess) K(GetExitCodeProcess) K2(CreateProcess)
    K(GetStartupInfoA) K(GetStartupInfoW) K(GetCommandLineA) K(GetCommandLineW) K(IsDebuggerPresent) K(CheckRemoteDebuggerPresent) K(GetProcessHandleCount) K(GetProcessVersion) K(SetErrorMode)
    K(GetErrorMode) K(SetThreadErrorMode) K(GetThreadErrorMode) K(GetLastError) K(SetLastError) K(GetProcessTimes) K(GetSystemTimes) K(GetProcessAffinityMask) K(SetProcessAffinityMask)
    K(GetPriorityClass) K(SetPriorityClass) K(SetProcessPriorityBoost) K(GetProcessPriorityBoost) K(SetProcessWorkingSetSize) K(GetProcessWorkingSetSize) K(ProcessIdToSessionId)
    K(WTSGetActiveConsoleSessionId) K(SetProcessShutdownParameters) K(SetProcessInformation) K(GetProcessMitigationPolicy) K(SetProcessMitigationPolicy) K(SetProcessDEPPolicy) K(GetSystemDEPPolicy)
    K(RegisterApplicationRestart) K(SetThreadExecutionState) K(GetSystemPowerStatus) K(GetSystemInfo) K(GetNativeSystemInfo) K(GlobalMemoryStatusEx) K(GlobalMemoryStatus)
    K(GetPhysicallyInstalledSystemMemory) K(GetCurrentProcessorNumber) K(GetCurrentProcessorNumberEx) K(GetActiveProcessorCount) K(GetMaximumProcessorCount) K(GetActiveProcessorGroupCount)
    K(GetMaximumProcessorGroupCount) K(GetNumaHighestNodeNumber) K(GetNumaNodeProcessorMask) K(GetNumaProcessorNode) K(GetLogicalProcessorInformation) K(GetLogicalProcessorInformationEx)
    K(IsProcessorFeaturePresent) K(IsWow64Process) K(IsWow64Process2) K(Wow64DisableWow64FsRedirection) K(Wow64RevertWow64FsRedirection) K(GetVersion) K2(GetVersionEx) K(VerSetConditionMask)
    K2(VerifyVersionInfo) K(GetProductInfo) K(GetCurrentPackageId) K(GetCurrentPackageFullName) K(GetCurrentPackageFamilyName) K2(GetFirmwareEnvironmentVariable) K(GetFirmwareType)
    K(GetSystemFirmwareTable) K(EncodePointer) K(DecodePointer) K(EncodeSystemPointer) K(DecodeSystemPointer) K(EncodeRemotePointer) K(DecodeRemotePointer) K2(SetDllDirectory) K2(GetDllDirectory)
    K(SetDefaultDllDirectories) K(AddDllDirectory) K(RemoveDllDirectory) K(SetSearchPathMode) K(MulDiv) K(Beep) K2(SearchPath) K2(FormatMessage) K(MultiByteToWideChar) K(WideCharToMultiByte) K(GetACP)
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
    K(OfferVirtualMemory) K(ReclaimVirtualMemory) K(FlushProcessWriteBuffers) K(GetEnabledXStateFeatures) K(GetXStateFeaturesMask) K2(GetCompressedFileSize) K(ReOpenFile) K(ReadFileEx) K(WriteFileEx)
    K2(GetVolumeNameForVolumeMountPoint) K2(GetBinaryType) K(GetProcessIoCounters) K(QueryProcessCycleTime) K(GetProcessGroupAffinity) K(GetProcessInformation) K(GetSystemCpuSetInformation)
    K(GetProcessDefaultCpuSets) K(SetProcessDefaultCpuSets) K(IsProcessInJob) K2(CreateJobObject) K(AssignProcessToJobObject) K(SetInformationJobObject) K(QueryInformationJobObject)
    K(TerminateJobObject) K2(CreateActCtx) K(ActivateActCtx) K(DeactivateActCtx) K(ReleaseActCtx) K(AddRefActCtx) K(GetCurrentActCtx) K(QueryActCtxW) K2(FindActCtxSectionString) K(PowerCreateRequest)
    K(PowerSetRequest) K(PowerClearRequest) K(UnregisterApplicationRestart) K(RegisterApplicationRecoveryCallback) K(WerSetFlags) K(WerGetFlags) K(WerRegisterMemoryBlock) K(WerRegisterFile)
    K(WerRegisterRuntimeExceptionModule) K(AppPolicyGetProcessTerminationMethod) K(AppPolicyGetThreadInitializationType) K(AppPolicyGetShowDeveloperDiagnostic) K(AppPolicyGetWindowingModel)
    K(InitializeProcThreadAttributeList) K(UpdateProcThreadAttribute) K(DeleteProcThreadAttributeList) K(WinExec) K(IsSystemResumeAutomatic) K(GetDevicePowerState) K2(GetConsoleOriginalTitle)
    K(GetConsoleDisplayMode) K(GetNumberOfConsoleMouseButtons) K(SetConsoleScreenBufferInfoEx) K(CreateConsoleScreenBuffer) K2(ScrollConsoleScreenBuffer) K2(WriteConsoleInput) K2(ReadConsoleOutput)
    K2(ReadConsoleOutputCharacter) K(WriteConsoleOutputAttribute) K2(WriteConsoleOutputCharacter) K2(WriteConsoleOutput) K2(EnumDateFormats) K2(EnumTimeFormats) K2(EnumUILanguages) K(GetNLSVersion)
    K(GetNLSVersionEx) K(IsNLSDefinedString) K(GetUserDefaultGeoName) K(GetCalendarInfoEx) K(FindNLSString) K(FindNLSStringEx) K2(GlobalAddAtom) K2(GlobalFindAtom) K2(AddAtom) K2(FindAtom)
    K(GlobalDeleteAtom) K(DeleteAtom) K2(GlobalGetAtomName) K2(GetAtomName) K(_lopen) K(_lcreat) K(_lclose) K(_lread) K(_lwrite) K(_llseek) K(_hread) K(_hwrite) K(OpenFile) K(CreateToolhelp32Snapshot)
    K(Process32First) K(Process32Next) K(Process32FirstW) K(Process32NextW) K(Module32First) K(Module32Next) K(Module32FirstW) K(Module32NextW) K(Thread32First) K(Thread32Next)
    V2(GetUserName) V2(RegOpenKeyEx) V2(RegOpenKey) V2(RegCreateKeyEx) V2(RegCreateKey) V(RegOpenCurrentUser) V(RegCloseKey) V(RegFlushKey) V(RegNotifyChangeKeyValue) V(RegDisablePredefinedCache)
    V2(RegQueryValueEx) V2(RegQueryValue) V2(RegGetValue) V2(RegSetValueEx) V2(RegSetKeyValue) V2(RegSetValue) V2(RegDeleteValue) V2(RegDeleteKeyValue) V2(RegDeleteKey) V2(RegDeleteKeyEx)
    V2(RegDeleteTree) V2(RegEnumKeyEx) V2(RegEnumKey) V2(RegEnumValue) V2(RegQueryInfoKey) V2(RegLoadKey) V2(RegConnectRegistry) V(SystemFunction036) V2(CryptAcquireContext) V(CryptReleaseContext)
    V(CryptGenRandom) V(OpenProcessToken) V(OpenThreadToken) V(GetTokenInformation) V2(LookupPrivilegeValue) V(AdjustTokenPrivileges) V(CheckTokenMembership) V(PrivilegeCheck) V(GetLengthSid)
    V(IsValidSid) V(EqualSid) V(CopySid) V(AllocateAndInitializeSid) V(FreeSid) V(InitializeSid) V(GetSidSubAuthority) V(GetSidSubAuthorityCount) V(GetSidLengthRequired) V(ConvertSidToStringSidW)
    V(InitializeSecurityDescriptor) V(SetSecurityDescriptorDacl) V(SetSecurityDescriptorOwner) V(SetSecurityDescriptorGroup) V(SetSecurityDescriptorSacl) V(IsValidSecurityDescriptor) V(InitializeAcl)
    V(AddAccessAllowedAce) V2(ConvertStringSecurityDescriptorToSecurityDescriptor) V2(SetFileSecurity) V2(SetEntriesInAcl) V2(SetNamedSecurityInfo) V(SetSecurityInfo) V2(OpenSCManager) V2(OpenService)
    V(CloseServiceHandle) V2(RegisterEventSource) V(DeregisterEventSource) V2(ReportEvent) V(EventRegister) V(EventUnregister) V(EventWrite) V(EventWriteTransfer) V(EventSetInformation)
    V(EventEnabled) V(EventProviderEnabled) V(EventActivityIdControl)
    U2(GetUserNameEx)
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
    B(BCryptGenRandom) B(BCryptOpenAlgorithmProvider) B(BCryptCloseAlgorithmProvider)
    BP(ProcessPrng)
    L2(PathFileExists) L2(PathIsDirectory) L2(PathFindFileName) L2(PathFindExtension) L2(PathCombine) L2(PathAppend) L2(PathCanonicalize) L2(PathRemoveFileSpec) L2(PathRemoveExtension)
    L2(PathRenameExtension) L2(PathAddExtension) L2(PathAddBackslash) L2(PathRemoveBackslash) L2(PathStripPath) L2(PathIsRelative) L2(PathIsRoot) L2(PathIsUNC) L2(PathMatchSpec) L2(PathQuoteSpaces)
    L2(PathUnquoteSpaces) L2(PathStripToRoot) L2(PathGetDriveNumber) L(StrStrW) L(StrStrIW) L(StrStrA) L(StrStrIA) L(StrChrW) L(StrChrA) L(StrRChrW) L2(StrCmpI) L(StrCmpW) L2(StrCmpN) L2(StrCmpNI)
    L(StrCmpLogicalW) L2(StrToInt) L2(StrToIntEx) L2(StrDup) L2(PathGetArgs) L2(PathIsDirectoryEmpty) L2(PathIsFileSpec) L2(PathRemoveBlanks) L2(PathRelativePathTo) L(StrFormatByteSizeA)
    L(StrFormatByteSizeW) L(StrFormatByteSize64A) L(StrCpyW) L(StrCatW) L(StrCpyNW) L2(StrTrim) L2(SHGetValue) L2(SHSetValue) L2(SHDeleteKey)
    S(StrStrW) S(StrStrIW) S(StrStrA) S(StrStrIA) S(StrChrW) S(StrChrA) S(StrRChrW) S2(StrCmpN) S2(StrCmpNI) S2(SHGetFolderPath) S2(SHGetSpecialFolderPath) S(SHGetKnownFolderPath)
    S2(SHCreateDirectoryEx) S(SHCreateDirectory) S2(ShellExecute) S2(ShellExecuteEx) S2(SHGetFileInfo) S2(SHFileOperation) S(SHGetMalloc) S(SHChangeNotify) S(IsUserAnAdmin)
    S(SetCurrentProcessExplicitAppUserModelID) S(CommandLineToArgvW) S2(Shell_NotifyIcon) S2(SHBrowseForFolder) S2(SHGetPathFromIDList) S(SHGetSpecialFolderLocation) S(SHGetFolderLocation)
    S(SHGetDesktopFolder) S(SHParseDisplayName) S(SHOpenFolderAndSelectItems) S(SHCreateItemFromParsingName) S(SHGetPropertyStoreForWindow) S(SHAppBarMessage) S(SHGetStockIconInfo) S2(ExtractIcon)
    S2(ExtractIconEx) S2(FindExecutable)
    O(CoInitializeEx) O(CoInitialize) O(CoUninitialize) O(OleInitialize) O(OleUninitialize) O(CoInitializeSecurity) O(CoTaskMemAlloc) O(CoTaskMemFree) O(CoTaskMemRealloc) O(CoCreateGuid)
    O(CoCreateInstance) O(CoCreateInstanceEx) O(CoGetClassObject) O(CoFreeUnusedLibraries) O(CoGetApartmentType) O(PropVariantClear) O(StringFromGUID2) O(StringFromCLSID) O(CLSIDFromString)
    O(IIDFromString) O(IsEqualGUID) O(StringFromIID) O(CLSIDFromProgID) O(RegisterDragDrop) O(RevokeDragDrop) O(CoRegisterMessageFilter) O(CoLockObjectExternal) O(CoDisconnectObject)
    O(CoSetProxyBlanket) O(CoGetCurrentProcess) O(CreateStreamOnHGlobal) O(OleFlushClipboard)
    E2(GetFileVersionInfoSize) E2(GetFileVersionInfoSizeEx) E2(GetFileVersionInfo) E2(GetFileVersionInfoEx) E2(VerQueryValue) E2(VerLanguageName)
    ZW(Close) ZW(QuerySystemInformation) ZW(QueryInformationProcess) ZW(SetInformationProcess) ZW(AllocateVirtualMemory) ZW(FreeVirtualMemory) ZW(ProtectVirtualMemory) ZW(QueryVirtualMemory)
    ZW(FlushInstructionCache) ZW(QueryPerformanceCounter) ZW(QuerySystemTime) ZW(QueryTimerResolution) ZW(SetTimerResolution) ZW(TerminateProcess) ZW(ReadFile) ZW(WriteFile) ZW(CreateFile)
    ZW(OpenFile)
    OA(SysAllocString) OA(SysAllocStringLen) OA(SysAllocStringByteLen) OA(SysFreeString) OA(SysStringLen) OA(SysStringByteLen) OA(SysReAllocString) OA(VariantInit) OA(VariantClear)
    { NULL, NULL, NULL, NULL }
};
