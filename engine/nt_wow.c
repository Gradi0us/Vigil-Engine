// Cầu gọi giữa mã 32 bit và engine 64 bit.
//
// Chương trình 32 bit gọi một cửa API (F4 <số>): ta đọc tham số 4 byte trên ngăn xếp, đổi sang khung gọi x64 rồi gọi đúng hàm C mà bản 64 bit dùng.
// Chữ ký ở nt_wow_tab.c: "<s|c><trả về><tham số...>", s là stdcall (hàm tự dọn ngăn xếp), c là cdecl.
//   i 4 byte, mở rộng bằng 0      p con trỏ hoặc handle, mở rộng có dấu     q 8 byte     d double     f float
//   P con trỏ tới một ô cỡ con trỏ (4 byte ở đây, 8 byte trong engine)      Sxx, Txx con trỏ tới struct số xx phải đổi bố cục (T: chỉ đọc)
//   K CRITICAL_SECTION   L SRWLOCK, CONDITION_VARIABLE, INIT_ONCE           Ak mảng handle, số phần tử ở tham số k   Wk mảng WSABUF
//   m, M chuỗi khuôn của printf, scanf (hẹp, rộng)   v tham số thay đổi     V va_list    Bn struct n ô truyền theo giá trị    ! chưa đổi được
#define _GNU_SOURCE
#include "nt_wow.h"
#include <alloca.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/uio.h>
#include <unistd.h>

const char *native_info(u32 k, void **fn);  // run.c
void frame_run(void *jb, Cpu *c);
extern char crt_iob[][48];                  // nt_crt_stdio.c
bool wow_trace;
u64 wow_engine_at(Cpu *c, u64 at, int n, const u64 *v); // nt_wow_api.c

// ======== con trỏ ========
enum { IOB = 64 };
static u32 iob32;                           // mảng FILE giả của msvcrt 32 bit: &_iob[1] là stdout
u32 wow_iob(void);
u32 wow_iob(void) { if (!iob32) iob32 = (u32)(u64)wow_calloc(IOB, 32); return iob32; }
typedef struct Lent { struct Lent *prev; u32 at, size; u64 real; } Lent; // bản chép ở vùng thấp của một struct nằm trong engine, sống trong lúc gọi về
static __thread Lent *lent;

u32 wow_ptr32(u64 v) {
    if (!(v >> 32) || (i64)v == (i32)v) return (u32)v;
    u64 d = v - (u64)crt_iob;
    if (d < IOB * 48 && d % 48 == 0) return wow_iob() + (u32)(d / 48) * 32;
    return wow_token(v);
}
// Đối tượng COM của engine có bảng hàm 64 bit. Mã 32 bit cầm một bản đại diện: {bảng hàm 32 bit, giao diện, đối tượng thật}. Cùng một đối tượng và giao diện thì luôn cùng một bản.
typedef struct { u32 vtbl, iface; u64 real; } Proxy;
enum { PROXIES = 1 << 16 };
static Proxy *proxies; static u32 proxy_n, proxy_hash[PROXIES * 2], *iface_vtbl;
static pthread_mutex_t proxy_mu = PTHREAD_MUTEX_INITIALIZER;
static u32 method_stub(const char *sig, const char *iface, int slot);
static u32 wrap(u64 real, u32 iface) {
    if (!real) return 0;
    if (proxies && real - (u64)proxies < PROXIES * sizeof(Proxy)) return (u32)real;
    pthread_mutex_lock(&proxy_mu);
    if (!proxies) { proxies = wow_mmap(PROXIES * sizeof(Proxy), PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0); iface_vtbl = calloc(wow_iface_count, 4); if (proxies == MAP_FAILED || !iface_vtbl) die("hết bộ nhớ thấp"); }
    u32 h = (u32)((real * 31 + iface) * 0x9e3779b97f4a7c15ull >> 47), k;
    while ((k = proxy_hash[h]) && (proxies[k].real != real || proxies[k].iface != iface)) h = (h + 1) & (PROXIES * 2 - 1);
    if (!k) {
        if (++proxy_n >= PROXIES) die("chương trình 32 bit cầm quá nhiều đối tượng COM");
        const WowIface *f = &wow_ifaces[iface];
        if (!iface_vtbl[iface]) {
            u32 *v = wow_calloc(f->count, 4); const char *sig = wow_methods + f->first;
            if (!v) die("hết bộ nhớ thấp");
            for (int j = 0; j < f->count; j++, sig += strlen(sig) + 1) v[j] = method_stub(sig, f->name, j);
            iface_vtbl[iface] = (u32)(u64)v;
        }
        k = proxy_n; proxies[k] = (Proxy){ iface_vtbl[iface], iface, real }; proxy_hash[h] = k;
    }
    pthread_mutex_unlock(&proxy_mu);
    return (u32)(u64)&proxies[k];
}
static int iface_of(const Guid *g) { for (u32 k = 0; g && k < wow_iface_count; k++) if (wow_ifaces[k].iid.a && guid_eq(&wow_ifaces[k].iid, g)) return (int)k; return -1; }
static int iface_unknown(void) { for (u32 k = 0; k < wow_iface_count; k++) if (!strcmp(wow_ifaces[k].name, "IUnknown")) return (int)k; return -1; }

u64 wow_ptr64(u32 v) {
    u64 r;
    if (v < 0x10000) return v;
    if (proxies && v - (u64)proxies < PROXIES * sizeof(Proxy)) return ((Proxy *)(u64)(v & ~15u))->real;
    if (iob32 && v - iob32 < IOB * 32) return (u64)crt_iob[(v - iob32) / 32];
    for (Lent *l = lent; l; l = l->prev) if (l->at == v) return l->real;
    if (wow_untoken(v, &r)) return r;
    return (u64)(i64)(i32)v;
}

void wow_conv(const WowLayout *l, void *p64, void *p32, bool to64) {
    u8 *a = p64, *b = p32;
    for (u32 k = l->first; k < (u32)l->first + l->count; k++) {
        const WowField *f = &wow_fields[k];
        if (!f->kind) { if (to64) memcpy(a + f->o64, b + f->o32, f->len); else memcpy(b + f->o32, a + f->o64, f->len); continue; }
        u64 v; u32 w;
        if (to64) { memcpy(&w, b + f->o32, 4); v = f->kind == 1 ? w : wow_ptr64(w); memcpy(a + f->o64, &v, 8); }
        else { memcpy(&v, a + f->o64, 8); w = f->kind == 1 ? v >> 32 ? ~0u : (u32)v : wow_ptr32(v); memcpy(b + f->o32, &w, 4); }
    }
    if (l->sized) {
        u32 n; memcpy(&n, to64 ? a : b, 4);
        if (to64 ? n == l->size32 : n == l->size64) { n = to64 ? l->size64 : l->size32; memcpy(to64 ? a : b, &n, 4); }
    }
}

// Khoá: ô của chương trình nhỏ hơn ô của engine, nên ô nhỏ chỉ giữ địa chỉ của ô thật. Ô toàn 0 (khai tĩnh) được cấp ô thật ở lần dùng đầu.
static u64 lock_cell(u32 *p) {
    u32 v = __atomic_load_n(p, __ATOMIC_ACQUIRE);
    if (v) return v;
    u64 *q = wow_calloc(1, 16);
    if (!q) die("hết bộ nhớ thấp");
    if (__atomic_compare_exchange_n(p, &v, (u32)(u64)q, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return (u64)q;
    wow_free(q);
    return v;
}
#define CS_MAGIC 0x32335343u
static u64 cs_cell(u32 *p, bool fresh) { // p[0] là DebugInfo: khối thật có số nhận dạng đứng trước
    u32 v = __atomic_load_n(p, __ATOMIC_ACQUIRE);
    if (!fresh && v && v != ~0u && !(v & 15) && p[5] == (CS_MAGIC ^ v)) return v;
    u64 *q = wow_calloc(1, 64);
    if (!q) die("hết bộ nhớ thấp");
    static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
    pthread_mutex_lock(&mu);
    v = p[0];
    if (!fresh && v && p[5] == (CS_MAGIC ^ v)) { pthread_mutex_unlock(&mu); wow_free(q); return v; }
    u64 init = api_address("kernel32", "InitializeCriticalSection"); void *fn = NULL; // ô thật phải ở trạng thái mở
    u32 k; if (init && wow_is_stub(init, &k)) native_info(k, &fn);
    if (fn) { Cpu t = { .r = { [RCX] = (u64)q }, .gs = self->cpu.gs }; u64 home[8]; t.r[RSP] = (u64)home; ((ApiFn)fn)(&t); }
    p[1] = ~0u; p[2] = p[3] = p[4] = 0;
    p[5] = CS_MAGIC ^ (u32)(u64)q;
    __atomic_store_n(p, (u32)(u64)q, __ATOMIC_RELEASE);
    pthread_mutex_unlock(&mu);
    return (u64)q;
}

// ======== printf, scanf ========
// Đi theo chuỗi khuôn để biết mỗi tham số chiếm 4 hay 8 byte. Trả về chuỗi khuôn mới khi phải sửa (%p của 32 bit in 8 chữ số).
static void *spread(const void *fmt, bool wide, bool scan, u32 **src, u64 *out, int *n, int max) {
    #define CH(i) (wide ? ((const u16 *)fmt)[i] : ((const u8 *)fmt)[i])
    size_t len = 0, ptrs = 0, o = 0;
    u32 *q = *src;
    while (CH(len)) len++;
    for (size_t i = 0; i < len; i++) if (CH(i) == 'p') ptrs++;
    u16 *w = ptrs && !scan ? wow_malloc((len + 2 * ptrs + 1) * 2) : NULL;
    #define PUT(ch) do { if (w) { if (wide) w[o++] = (u16)(ch); else ((u8 *)w)[o++] = (u8)(ch); } } while (0)
    for (size_t i = 0; i < len; i++) {
        PUT(CH(i));
        if (CH(i) != '%') continue;
        if (CH(i + 1) == '%') { PUT('%'); i++; continue; }
        int size = 4; bool skip = false; size_t j = i + 1;
        for (; j < len; j++) {
            u32 ch = CH(j);
            if (ch == '*') { if (scan) skip = true; else if (*n < max) out[(*n)++] = (u64)(i64)(i32)*q++; }
            else if (scan && ch == '[') { j++; if (CH(j) == '^') j++; if (CH(j) == ']') j++; while (j < len && CH(j) != ']') j++; break; }
            else if (ch == 'I' && CH(j + 1) == '6' && CH(j + 2) == '4') { size = 8; j += 2; if (w) { PUT('I'); PUT('6'); } ch = '4'; }
            else if (ch == 'I' && CH(j + 1) == '3' && CH(j + 2) == '2') { j += 2; if (w) { PUT('I'); PUT('3'); } ch = '2'; }
            else if (ch == 'l' && CH(j + 1) == 'l') { size = 8; j++; PUT('l'); }
            else if (ch == 'j') size = 8;
            else if (ch == 'I' || (ch && strchr("-+ #0123456789.'hlLqtzwN", (int)ch) && ch < 128)) ;
            else break;
            PUT(CH(j));
        }
        if (j >= len) break;
        u32 ch = CH(j);
        if (ch == 'p' && w) { PUT('0'); PUT('8'); PUT('X'); } else PUT(ch);
        i = j;
        if (*n >= max || skip) continue;
        if (scan) out[(*n)++] = wow_ptr64(*q++);
        else if (ch < 128 && strchr("eEfFgGaA", (int)ch)) { memcpy(&out[(*n)++], q, 8); q += 2; }
        else if (ch < 128 && strchr("sSnZ", (int)ch)) out[(*n)++] = wow_ptr64(*q++);
        else if (size == 8) { memcpy(&out[(*n)++], q, 8); q += 2; }
        else out[(*n)++] = ch == 'd' || ch == 'i' ? (u64)(i64)(i32)*q++ : *q++;
    }
    if (w) { if (wide) w[o] = 0; else ((u8 *)w)[o] = 0; }
    *src = q;
    return w;
    #undef CH
    #undef PUT
}

// ======== cửa API ========
typedef struct { const char *name, *sig; ApiFn fn; const WowSpecial *special; u16 bytes; bool stdcall_, scan; i8 copy; i16 slot; } Nat; // slot > 0: hàm thứ slot - 1 của một giao diện COM
// Hàm trả về con trỏ tới vùng tĩnh của engine: chép xuống vùng thấp. Số dương: chừng ấy byte. -1: chuỗi, -2: chuỗi rộng, -3: struct lconv
static const struct { const char *name; i8 copy; } copies[] = { { "localtime", 36 }, { "gmtime", 36 }, { "_localtime32", 36 }, { "_gmtime32", 36 }, { "_localtime64", 36 }, { "_gmtime64", 36 }, { "asctime", -1 }, { "ctime", -1 }, { "_ctime32", -1 }, { "_ctime64", -1 },
    { "strerror", -1 }, { "_strerror", -1 }, { "setlocale", -1 }, { "getenv", -1 }, { "inet_ntoa", -1 }, { "GetCommandLineA", -1 }, { "tmpnam", -1 }, { "_wcserror", -2 }, { "_wasctime", -2 }, { "_wctime", -2 }, { "_wgetenv", -2 }, { "GetCommandLineW", -2 }, { "_wsetlocale", -2 }, { "localeconv", -3 },
    { "wine_get_version", -1 } };
__thread int *wow_errno;                    // errno của engine cho luồng này, đã được chương trình hỏi tới
extern u32 *wow_fmode; extern int crt_fmode;
enum { NATS = 1 << 15, STUB32 = 8 };
#define RETURN_STUB (NATS - 1)
static Nat nats[NATS];
static u32 nat_n, stubs32, stub_map[NATS * 2];
static pthread_mutex_t nat_mu = PTHREAD_MUTEX_INITIALIZER;

static const char *sig_find(const char *name) {
    u32 lo = 0, hi = wow_sig_count; size_t n = strlen(name);
    while (lo < hi) {
        u32 mid = (lo + hi) / 2; const char *s = wow_sigs + wow_sig_at[mid];
        size_t k = strcspn(s, " "); int d = memcmp(name, s, n < k ? n : k);
        if (!d) d = n < k ? -1 : n > k;
        if (!d) return s + k + 1;
        if (d < 0) hi = mid; else lo = mid + 1;
    }
    return NULL;
}
static int digit(char ch) { return ch <= '9' ? ch - '0' : ch >= 'a' ? ch - 'a' + 10 : ch - 'A' + 36; }
static const char *sig_args(const char *s) { return s[1] == 'I' ? s + 4 : s + 2; } // sau quy ước gọi và kiểu trả về
static u32 sig_bytes(const char *s) {
    u32 n = 0;
    for (s = sig_args(s); *s; s++) switch (*s) { case 'q': case 'd': n += 8; break; case 'B': n += 4 * (u32)digit(*++s); break; case 'S': case 'T': case 'I': s += 2; n += 4; break; case 'A': case 'W': case 'J': s++; n += 4; break; default: n += 4; }
    return n;
}
static void stubs_make(void) {
    u8 *m = wow_mmap(NATS * STUB32, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (m == MAP_FAILED) die("không cấp được vùng cửa API 32 bit");
    u32 k = RETURN_STUB; u8 *r = m + k * STUB32;
    r[0] = 0xf4; memcpy(r + 1, &k, 4);
    wow_stub_low = (u64)m; wow_stub_high = wow_stub_low + NATS * STUB32;
    stubs32 = (u32)(u64)m;
}
u32 wow_stub_named(const char *dll, const char *name, u64 at64) { // at64: cửa của bản 64 bit, 0 nếu engine chưa có hàm
    pthread_mutex_lock(&nat_mu);
    if (!stubs32) stubs_make();
    u32 h = 2166136261u; for (const char *s = name; *s; s++) h = (h ^ (u8)*s) * 16777619u;
    h &= NATS * 2 - 1;
    void *fn = NULL; u32 k;
    if (at64 && wow_is_stub(at64, &k)) native_info(k, &fn);
    for (; (k = stub_map[h]); h = (h + 1) & (NATS * 2 - 1)) if (!strcmp(nats[k].name, name) && nats[k].fn == (ApiFn)fn) goto done;
    k = ++nat_n;
    if (k >= RETURN_STUB) die("quá nhiều hàm API");
    Nat *x = &nats[k];
    x->name = wow_strdup(name); x->fn = (ApiFn)fn; x->sig = sig_find(name);
    x->scan = strstr(name, "scanf") != NULL;
    for (size_t j = 0; j < sizeof copies / sizeof *copies; j++) if (!strcmp(copies[j].name, name)) x->copy = copies[j].copy;
    x->stdcall_ = x->sig ? x->sig[0] == 's' : strcmp(dll, "crt") != 0;
    x->bytes = x->sig ? (u16)sig_bytes(x->sig) : 0;
    for (const WowSpecial *s = wow_specials; s->name; s++) if (!strcmp(s->name, name)) { x->special = s; if (s->bytes >= 0) { x->stdcall_ = true; x->bytes = (u16)s->bytes; } else x->stdcall_ = false; break; }
    u8 *p = (u8 *)(u64)(stubs32 + k * STUB32);
    memcpy(p + 1, &k, 4); p[0] = 0xf4;
    stub_map[h] = k;
done:
    pthread_mutex_unlock(&nat_mu);
    return stubs32 + k * STUB32;
}

static u32 method_stub(const char *sig, const char *iface, int slot) {
    pthread_mutex_lock(&nat_mu);
    u32 k = ++nat_n; Nat *x = &nats[k];
    if (k >= RETURN_STUB) die("quá nhiều hàm API");
    char name[96]; snprintf(name, sizeof name, "%s, hàm thứ %d", iface, slot);
    x->name = wow_strdup(name); x->sig = sig[0] == '?' ? "si!" : sig; x->stdcall_ = sig[0] != 'c'; x->bytes = (u16)sig_bytes(x->sig); x->slot = (i16)(slot + 1);
    u8 *p = (u8 *)(u64)(stubs32 + k * STUB32);
    memcpy(p + 1, &k, 4); p[0] = 0xf4;
    pthread_mutex_unlock(&nat_mu);
    return stubs32 + k * STUB32;
}

static void st_push(Cpu *c, long double v) { c->ftop = (c->ftop - 1) & 7; c->st[c->ftop] = v; c->ftag |= 1u << c->ftop; }

static u32 copy_down(Nat *x, u64 r) { // mỗi hàm giữ một bản, lần gọi sau đè lên, như Windows
    static __thread struct { const Nat *x; void *p; } keep[8]; int k = 0;
    size_t n = x->copy > 0 ? (size_t)x->copy : x->copy == -1 ? strlen((char *)r) + 1 : x->copy == -2 ? 2 * (wlen((u16 *)r) + 1) : 64;
    while (k < 7 && keep[k].x && keep[k].x != x) k++;
    void *p = wow_realloc(keep[k].p, n);
    if (!p) return 0;
    keep[k].x = x; keep[k].p = p;
    if (x->copy == -3) {
        const WowLayout *l = &wow_layouts[wow_named[WL_LCONV]]; u32 *o = p;
        wow_conv(l, (void *)r, p, false);
        for (int j = 0; j < 10; j++) o[j] = (u32)(u64)wow_low_str(((char **)r)[j]);
    } else memcpy(p, (void *)r, n);
    return (u32)(u64)p;
}
static u64 thunk(Cpu *c, Nat *x, ApiFn fn, u32 *a, u32 sp) {
    u64 v[96] = { 0 }; u32 *q = a, *top = (u32 *)self->stack_high;
    struct { u32 at; int iface; u64 val; } out[8]; int outs = 0;
    struct { const WowLayout *l; u32 at; void *tmp; } st[8]; int sts = 0;
    struct { int slot; bool dbl; } fl[8]; int fls = 0;
    u32 *from[24]; int n = 0; void *fmt = NULL, *newfmt = NULL; bool wide = false; int fmt_slot = 0;
    const char *s = x->sig ? sig_args(x->sig) : "pppppppppp";
    if (!x->sig && x->stdcall_) die("chưa biết hàm %s nhận mấy tham số (mã 32 bit gọi từ %#x)", x->name, a[-1]);
    for (; *s; s++) {
        if (q >= top && *s != 'v') { if (x->sig) die("ngăn xếp 32 bit cạn khi gọi %s", x->name); break; }
        if (n < 24) from[n] = q;
        switch (*s) {
        case 'i': v[n++] = *q++; break;
        case 'p': v[n++] = wow_ptr64(*q++); break;
        case 'q': memcpy(&v[n++], q, 8); q += 2; break;
        case 'd': memcpy(&v[n], q, 8); q += 2; if (n < 4) { fl[fls].slot = n; fl[fls++].dbl = true; } n++; break;
        case 'f': v[n] = *q++; if (n < 4) { fl[fls].slot = n; fl[fls++].dbl = false; } n++; break;
        case 'P': case 'I': case 'J': {
            u32 at = *q++; int f = -1;
            if (*s == 'I') { f = digit(s[1]) * 62 + digit(s[2]); s += 2; }
            else if (*s == 'J') { const Guid *g = (const Guid *)(u64)*from[digit(s[1])]; f = iface_of(g); if (f < 0) f = iface_unknown(); s++; }
            if (!at) { v[n++] = 0; break; }
            if (at < 0x10000 || outs == 8) { v[n++] = at; break; }
            out[outs].at = at; out[outs].iface = f; out[outs].val = wow_ptr64(*(u32 *)(u64)at); v[n++] = (u64)&out[outs++].val;
            break;
        }
        case 'S': case 'T': {
            const WowLayout *l = &wow_layouts[digit(s[1]) * 62 + digit(s[2])]; u32 at = *q++;
            bool back = *s == 'S';
            s += 2;
            u64 real = at < 0x10000 ? at : wow_ptr64(at);
            if (at < 0x10000 || real != (u64)(i64)(i32)at || sts == 8) { v[n++] = real; break; }
            u8 *t = alloca(l->size64 + 64u); // dư ra: có struct mà phần đuôi dài thêm
            memset(t, 0, l->size64 + 64u);
            wow_conv(l, t, (void *)(u64)at, true);
            if (back) { st[sts].l = l; st[sts].at = at; st[sts++].tmp = t; }
            v[n++] = (u64)t;
            break;
        }
        case 'K': { u32 at = *q++; v[n++] = at ? cs_cell((u32 *)(u64)at, !strncmp(x->name, "Init", 4) || !strncmp(x->name, "RtlInit", 7)) : 0; break; }
        case 'L': { u32 at = *q++; v[n++] = at ? lock_cell((u32 *)(u64)at) : 0; break; }
        case 'A': case 'W': {
            u32 at = *q++, cnt = *from[digit(s[1])], step = *s == 'A' ? 1 : 2;
            u64 *t = alloca(8 * (step * (u64)(cnt < 64 ? cnt : 64) + 1));
            for (u32 k = 0; at && k < cnt && k < 64; k++)
                if (step == 1) t[k] = wow_ptr64(((u32 *)(u64)at)[k]); else { t[2 * k] = ((u32 *)(u64)at)[2 * k]; t[2 * k + 1] = ((u32 *)(u64)at)[2 * k + 1]; }
            v[n++] = at ? (u64)t : 0; s++;
            break;
        }
        case 'B': v[n++] = (u64)q; q += digit(*++s); break;
        case 'm': case 'M': wide = *s == 'M'; fmt = (void *)(u64)*q++; fmt_slot = n; v[n++] = (u64)fmt; break;
        case 'v':
            if (fmt) newfmt = spread(fmt, wide, x->scan, &q, v, &n, 90);
            else for (int k = 0; k < 8 && q < top; k++) v[n++] = *q++;
            break;
        case 'V': {
            u32 *list = (u32 *)(u64)*q++; int k = 0;
            u64 *t = alloca(90 * 8); memset(t, 0, 90 * 8);
            if (fmt) newfmt = spread(fmt, wide, x->scan, &list, t, &k, 90);
            v[n++] = (u64)t;
            break;
        }
        default: die("hàm %s nhận một struct mà lớp 32 bit chưa đổi được", x->name);
        }
    }
    if (newfmt) v[fmt_slot] = (u64)newfmt;
    // Khung gọi x64 nằm trên ngăn xếp của chương trình, dưới esp
    int slots = n < 4 ? 4 : n;
    u64 f = ((sp - 8ull * (u32)slots) & ~15ull) - 8;
    if (f < self->stack_low) die("tràn ngăn xếp 32 bit khi gọi %s", x->name);
    *(u64 *)f = a[-1];
    memcpy((void *)(f + 8), v, 8ull * (u32)slots);
    c->r[RSP] = f; c->r[RCX] = v[0]; c->r[RDX] = v[1]; c->r[R8] = v[2]; c->r[R9] = v[3];
    for (int k = 0; k < fls; k++) { c->x[fl[k].slot].q[0] = fl[k].dbl ? v[fl[k].slot] : (u32)v[fl[k].slot]; c->x[fl[k].slot].q[1] = 0; }
    if (wow_fmode) crt_fmode = (int)*wow_fmode;
    if (wow_errno) *wow_errno = *(i32 *)(c->fs + WOW_ERRNO);
    u64 r = fn(c);
    if (wow_errno) *(i32 *)(c->fs + WOW_ERRNO) = *wow_errno;
    if (x->copy && r >> 32) return copy_down(x, r);
    for (int k = 0; k < outs; k++) *(u32 *)(u64)out[k].at = out[k].iface >= 0 ? wrap(out[k].val, (u32)out[k].iface) : wow_ptr32(out[k].val);
    for (int k = 0; k < sts; k++) wow_conv(st[k].l, st[k].tmp, (void *)(u64)st[k].at, false);
    if (newfmt) wow_free(newfmt);
    char rt = x->sig ? x->sig[1] : 'p';
    if (rt == 'I') return wrap(r, (u32)(digit(x->sig[2]) * 62 + digit(x->sig[3])));
    if (rt == 'd') st_push(c, c->x[0].g[0]);
    else if (rt == 'f') st_push(c, c->x[0].f[0]);
    return rt == 'p' ? wow_ptr32(r) : r;
}

void wow_native(Cpu *c, u32 k) {
    if (k == RETURN_STUB) { c->stop = 1; return; }
    if (k >= NATS || !nats[k].name) { c->trap = 0xC0000096; raise(SIGILL); die("HLT tại eip %#lx", (long)c->rip); }
    Nat *x = &nats[k];
    u32 sp = (u32)c->r[RSP], *a = (u32 *)(u64)sp + 1, back = a[-1];
    ApiFn fn = x->fn;
    if (x->slot) { // hàm của đối tượng COM: lấy ở bảng hàm của đối tượng thật
        u64 real = wow_ptr64(a[0]); u32 idx; void *f = NULL;
        if (real != a[0] && wow_is_stub(((u64 **)real)[0][x->slot - 1], &idx)) native_info(idx, &f);
        fn = (ApiFn)f;
    }
    if (!fn && !x->special) die("chưa có hàm %s, bị gọi từ %#x (chương trình 32 bit)", x->name, back);
    c->native++;
    if (!c->fs) wow_thread(c);
    atomic_store_explicit(&c->in_api, 1, memory_order_release);
    if (wow_trace) fprintf(stderr, "[%u] %s(%x, %x, %x, %x)\n", self->id, x->name, a[0], a[1], a[2], a[3]);
    u64 v = 0;
    if (!x->special || !x->special->fn(c, a, &v)) {
        if (!fn) die("chưa có hàm %s, bị gọi từ %#x (chương trình 32 bit)", x->name, back);
        v = thunk(c, x, fn, a, sp);
    }
    if (wow_trace) fprintf(stderr, "[%u] %s = %lx\n", self->id, x->name, (long)v);
    c->r[RAX] = (u32)v; c->r[RDX] = v >> 32; c->r[RCX] = 0;
    c->r[RSP] = sp + 4 + (x->stdcall_ ? x->bytes : 0u);
    c->rip = back;
    *(u32 *)(c->fs + 0x34) = get_err(c);
    atomic_store(&c->in_api, 0);
    if (atomic_load(&c->poll)) c->stop |= 2;
}

// ======== engine gọi về mã 32 bit ========
// lParam của thông điệp cửa sổ có thể trỏ tới struct có con trỏ bên trong
static int message_layout(u32 msg, u64 w) {
    switch (msg) {
    case 0x01: case 0x81: return WL_CREATESTRUCT;
    case 0x83: return w ? WL_NCCALC : -1;
    case 0x46: case 0x47: return WL_WINDOWPOS;
    case 0x2b: return WL_DRAWITEM;
    case 0x2c: return WL_MEASUREITEM;
    case 0x2d: return WL_DELETEITEM;
    case 0x39: return WL_COMPAREITEM;
    case 0x4e: return WL_NMHDR;
    case 0x4a: return WL_COPYDATA;
    case 0x53: return WL_HELPINFO;
    case 0x220: return WL_MDICREATE;
    }
    return -1;
}
static u32 peek(void *to, u64 from, u32 n) { // đọc tối đa n byte, dừng ở trang không đọc được
    struct iovec a = { to, n }, b = { (void *)from, n };
    ssize_t k = process_vm_readv(getpid(), &a, 1, &b, 1, 0);
    if (k < 0) { b.iov_len = a.iov_len = 4096 - (from & 4095) < n ? 4096 - (from & 4095) : n; k = process_vm_readv(getpid(), &a, 1, &b, 1, 0); }
    if (k >= 0) return (u32)k;
    static int fd[2] = { -1, -1 }; static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER; // không được dùng process_vm_readv (qemu, vài bản Android): cho nhân chép qua ống
    pthread_mutex_lock(&mu);
    if (fd[0] < 0 && pipe2(fd, O_CLOEXEC | O_NONBLOCK)) fd[0] = -1;
    k = fd[0] < 0 ? -1 : write(fd[1], (void *)from, n);
    if (k < 0 && fd[0] >= 0) k = write(fd[1], (void *)from, 4096 - (from & 4095) < n ? 4096 - (from & 4095) : n);
    if (k > 0) k = read(fd[0], to, (size_t)k);
    pthread_mutex_unlock(&mu);
    return k < 0 ? 0 : (u32)k;
}
u64 wow_call(Cpu *c, u64 fn, int n, const u64 *a) {
    CallFrame f;
    u32 idx;
    if ((fn < wow_stub_low || fn >= wow_stub_high) && (fn >> 31 || wow_is_stub(fn, &idx))) return wow_engine_at(c, fn, n, a); // engine tự gọi một hàm của chính nó
    if (!c->fs) wow_thread(c);
    f.prev = self->frames; f.rsp = c->r[RSP];
    u64 r[16], rip = c->rip;
    u32 in_api = atomic_load_explicit(&c->in_api, memory_order_relaxed), sp = (u32)(c->r[RSP] - 32) & ~15u, ftop = c->ftop, ftag = c->ftag;
    memcpy(r, c->r, sizeof(r));
    Lent ln[6], *was = lent; int lends = 0; u8 before[6][512]; const WowLayout *lay[6]; u32 lenb[6];
    u32 v[16];
    if (n > 16) die("callback có quá nhiều tham số");
    for (int k = 0; k < n; k++) {
        u64 x = a[k];
        if (!(x >> 32) || (i64)x == (i32)x || (x - (u64)crt_iob < IOB * 48) || lends == 6) { v[k] = wow_ptr32(x); continue; }
        // Con trỏ tới bộ nhớ của engine: cho mượn một bản chép trên ngăn xếp 32 bit
        int m = n == 4 && k == 3 ? message_layout((u32)a[1], a[2]) : -1;
        const WowLayout *l = m >= 0 && wow_named[m] >= 0 ? &wow_layouts[wow_named[m]] : NULL;
        u32 size = l ? l->size32 : 512;
        u32 at = (sp - size) & ~15u;
        if (l) { wow_conv(l, (void *)x, (void *)(u64)at, false); lenb[lends] = 0; }
        else {
            lenb[lends] = peek(before[lends], x, size);
            if (!lenb[lends]) { v[k] = wow_ptr32(x); continue; } // không phải con trỏ: chỉ là một số 64 bit
            memcpy((void *)(u64)at, before[lends], lenb[lends]);
        }
        sp = at; lay[lends] = l;
        ln[lends] = (Lent){ lent, at, size, x }; lent = &ln[lends++];
        v[k] = at;
    }
    sp = (sp - 4 * (u32)n) & ~15u;
    for (int k = 0; k < n; k++) ((u32 *)(u64)sp)[k] = v[k];
    sp -= 4;
    *(u32 *)(u64)sp = stubs32 + RETURN_STUB * STUB32;
    c->r[RSP] = sp; c->rip = fn; c->r[RBP] = (u32)c->r[RBP]; c->df = 0;
    self->frames = &f;
    frame_run(&f.jb, c);
    self->frames = f.prev;
    u64 out = (u32)c->r[RAX] | c->r[RDX] << 32;
    for (int k = lends; k--;) {
        void *low = (void *)(u64)ln[k].at;
        if (lay[k]) wow_conv(lay[k], (void *)ln[k].real, low, true);
        else if (memcmp(before[k], low, lenb[k])) for (u32 b = 0; b < lenb[k]; b++) if (((u8 *)low)[b] != before[k][b]) ((u8 *)ln[k].real)[b] = ((u8 *)low)[b];
    }
    lent = was;
    memcpy(c->r, r, sizeof(r));
    c->rip = rip; c->ftop = ftop; c->ftag = ftag;
    c->native++;
    atomic_store_explicit(&c->in_api, in_api, memory_order_release);
    return (u64)(i64)(i32)out; // LRESULT có dấu
}
