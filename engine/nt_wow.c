// Cầu gọi giữa mã 32 bit và engine 64 bit.
//
// Chương trình 32 bit gọi một cửa API (F4 <số>): ta đọc tham số 4 byte trên ngăn xếp, đổi sang khung gọi x64 rồi gọi đúng hàm C mà bản 64 bit dùng.
// Chữ ký ở nt_wow_tab.c: "<s|c><trả về><tham số...>", s là stdcall (hàm tự dọn ngăn xếp), c là cdecl.
//   i 4 byte, mở rộng bằng 0      p con trỏ hoặc handle, mở rộng có dấu     q 8 byte     d double     f float
//   P con trỏ tới một ô cỡ con trỏ (4 byte ở đây, 8 byte trong engine)      Sxx, Txx con trỏ tới struct số xx phải đổi bố cục (T: chỉ đọc)
//   K CRITICAL_SECTION   L SRWLOCK, CONDITION_VARIABLE, INIT_ONCE           Ak mảng handle, số phần tử ở tham số k   Wk mảng WSABUF
//   Uxx đối tượng COM thuộc giao diện xx     Ixx con trỏ tới ô nhận đối tượng     Nxxk, Oxxk mảng đối tượng đưa vào, nhận ra, số phần tử ở tham số k     Jk như I, giao diện ghi trong REFIID ở tham số k
//   Xxxk mảng struct xx     Zxxm D3D11_SUBRESOURCE_DATA của texture m chiều     Q mảng D3DXMACRO     E, H danh sách đích, hiệu ứng của XAudio2     Cxx callback có chữ ký wow_cbs[xx]     @x việc làm thêm (nt_wow_com.c)
//   kXn struct của Direct3D 12 do nt_wow_d3d12.c đổi
//   Gxx struct xx truyền theo giá trị, hai bên khác bố cục
//   m, M chuỗi khuôn của printf, scanf (hẹp, rộng)   v tham số thay đổi     V va_list    Bn struct n ô truyền theo giá trị    ! chưa đổi được
#define _GNU_SOURCE
#include "nt_wow.h"
#include "nt_thieu.h"
#include "frame_log.h"
#include <alloca.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/uio.h>
#include <unistd.h>

const char *wow_native_info(u32 k, void **fn);  // run.c
void frame_run(void *jb, Cpu *c);
extern char crt_iob[][48];                  // nt_crt_stdio.c
bool wow_trace;
__thread bool wow_moved; // SwitchToFiber đã đặt sẵn thanh ghi và chỗ chạy tiếp


// ======== con trỏ ========
enum { IOB = 64 };
static u32 iob32;                           // mảng FILE giả của msvcrt 32 bit: &_iob[1] là stdout
u32 wow_iob(void);
u32 wow_iob(void) { if (!iob32) iob32 = (u32)(u64)wow_calloc(IOB, 32); return iob32; }
typedef struct Lent { struct Lent *prev; u32 at, size; u64 real; const WowLayout *l; u8 *before; u32 n; } Lent; // bản chép ở vùng thấp của một struct nằm trong engine, sống trong lúc gọi về
static __thread Lent *lent;
void wow_unwound(u32 sp); // run.c
void wow_unwound(u32 sp) { while (lent && lent->at < sp) lent = lent->prev; } // ngoại lệ, longjmp vượt qua lần gọi ngược: bản cho mượn nằm trong khung C đã bị bỏ

typedef struct { u64 vtbl; u32 at, iface; } Rev; // chiều ngược lại: đối tượng do chương trình 32 bit viết, engine cầm bản này. Hàm của nó nằm ở vùng số rev_fn, không có mã thật
enum { REVS = 1 << 14, SLOTS = 256 };
static Rev *revs; static u32 rev_n, rev_hash[REVS * 2]; static u64 rev_fn, *rev_vtbl;
// OVERLAPPED: engine còn ghi vào đó sau khi hàm đã trả về, nên mỗi OVERLAPPED 20 byte của chương trình có một bản 32 byte sống lâu. Kết quả chép xuống ở lần gọi API kế tiếp.
typedef struct { u64 status, bytes; u32 off, off_high; u64 event; u32 at, down[2]; bool waiting; } Over; // down: giá trị đã chép xuống lần cuối
enum { OVERS = 1 << 15 };
static Over *overs; static u32 over_n, over_hash[OVERS * 2]; static _Atomic int over_wait;
static pthread_mutex_t over_mu = PTHREAD_MUTEX_INITIALIZER;
static void over_down(Over *o) { // đang giữ over_mu
    u32 *p = (u32 *)(u64)o->at, st = (u32)__atomic_load_n(&o->status, __ATOMIC_ACQUIRE);
    p[0] = o->down[0] = st; p[1] = o->down[1] = (u32)o->bytes;
    bool w = st == 0x103;
    if (w != o->waiting) { o->waiting = w; atomic_fetch_add(&over_wait, w ? 1 : -1); }
}
static void over_sync(void) { pthread_mutex_lock(&over_mu); for (u32 k = 1; k <= over_n && atomic_load(&over_wait); k++) if (overs[k].waiting && (u32)__atomic_load_n(&overs[k].status, __ATOMIC_ACQUIRE) != 0x103) over_down(&overs[k]); pthread_mutex_unlock(&over_mu); }
static Over *over_of(u32 at, bool start) { // start: một lượt đọc ghi mới bắt đầu, lấy lại vị trí và event
    pthread_mutex_lock(&over_mu);
    if (!overs && (overs = wow_mmap((OVERS + 1) * sizeof(Over), PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0)) == MAP_FAILED) die("hết bộ nhớ thấp");
    u32 h = at * 2654435761u >> 16, k;
    while ((k = over_hash[h]) && overs[k].at != at) h = (h + 1) & (OVERS * 2 - 1);
    bool fresh = !k;
    if (!k) { if (++over_n > OVERS) die("quá nhiều OVERLAPPED"); k = over_n; overs[k].at = at; over_hash[h] = k; }
    Over *o = &overs[k]; const u32 *p = (const u32 *)(u64)at;
    if (fresh || (start && !o->waiting) || p[0] != o->down[0] || p[1] != o->down[1]) { // chương trình tự sửa Internal thì theo nó
        o->down[0] = p[0]; o->down[1] = p[1]; o->status = p[0]; o->bytes = p[1]; o->off = p[2]; o->off_high = p[3]; o->event = wow_ptr64(p[4] & ~1u) | (p[4] & 1); }
    pthread_mutex_unlock(&over_mu);
    return o;
}
// WAVEHDR: engine giữ con trỏ và đặt cờ DONE từ luồng tiếng, nên cũng có bản 48 byte sống lâu
typedef struct { u64 data; u32 len, rec; u64 user; u32 flags, loops; u64 next, extra; u32 at; bool queued; } Wave;
enum { WAVES = 4096 };
static Wave *waves; static u32 wave_n; static _Atomic int wave_wait;
static pthread_mutex_t wave_mu = PTHREAD_MUTEX_INITIALIZER;
static void wave_low(Wave *w) { u32 *p = (u32 *)(u64)w->at, fl = __atomic_load_n(&w->flags, __ATOMIC_ACQUIRE); p[2] = w->rec; p[4] = fl; bool q = fl & 16; if (q != w->queued) { w->queued = q; atomic_fetch_add(&wave_wait, q ? 1 : -1); } }
static void wave_down(Wave *w) { pthread_mutex_lock(&wave_mu); wave_low(w); pthread_mutex_unlock(&wave_mu); }
static void wave_sync(void) { pthread_mutex_lock(&wave_mu); for (u32 k = 1; k <= wave_n; k++) if (waves[k].queued) wave_low(&waves[k]); pthread_mutex_unlock(&wave_mu); }
static Wave *wave_of(u32 at) {
    pthread_mutex_lock(&wave_mu);
    if (!waves && (waves = wow_mmap((WAVES + 1) * sizeof(Wave), PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0)) == MAP_FAILED) die("hết bộ nhớ thấp");
    u32 k = 1, old = 0;
    while (k <= wave_n && waves[k].at != at) { if (!waves[k].queued) old = k; k++; }
    if (k > wave_n) { if (wave_n < WAVES) wave_n++; else if (old) k = old; else die("quá nhiều WAVEHDR đang phát"); waves[k] = (Wave){ .at = at }; }
    Wave *w = &waves[k]; const u32 *p = (const u32 *)(u64)at;
    if (!w->queued) { w->data = wow_ptr64(p[0]); w->len = p[1]; w->rec = p[2]; w->user = p[3]; w->flags = p[4]; w->loops = p[5]; }
    pthread_mutex_unlock(&wave_mu);
    return w;
}
u32 wow_ptr32(u64 v) {
    if (waves && v - (u64)waves < (WAVES + 1) * sizeof(Wave)) { Wave *w = (Wave *)v; wave_down(w); return w->at; }
    if (overs && v - (u64)overs < (OVERS + 1) * sizeof(Over)) return ((Over *)v)->at;
    if (revs && v - (u64)revs < REVS * sizeof(Rev)) return ((Rev *)v)->at;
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
// Hàm của kernel32, user32, CRT... không bao giờ nhận đối tượng COM: con trỏ đối tượng đi qua chúng (tham số của luồng, TlsSetValue, lParam, lpCreateParams)
// chỉ là một số sẽ trả lại cho chương trình, nên giữ nguyên bản đại diện
static __thread bool keep_proxy;
static bool plain_dll(const char *dll) {
    static const char *const t[] = { "kernel32", "kernelbase", "ntdll", "user32", "gdi32", "winmm", "comctl32", "comdlg32", "advapi32", "ws2_32", "crt", "msvc", "ucrt", "vcruntime", "api-ms-win-c" };
    for (size_t k = 0; k < sizeof t / sizeof *t; k++) if (!strncasecmp(dll, t[k], strlen(t[k]))) return true;
    return false;
}
u64 wow_param64(u32 v) { bool was = keep_proxy; keep_proxy = true; u64 r = wow_ptr64(v); keep_proxy = was; return r; }
// MinGW lồng bảng hàm cha trong bảng Direct2D. Các ô '?' đầu bảng
// biểu diễn lớp cha, không chiếm chỗ trong bảng con trỏ thực.
static const WowIface *iface_at(u32 k) { return k < wow_iface_count ? &wow_ifaces[k] : wow12_iface(k - wow_iface_count); }
static int method_count(u32 iface) {
    if (iface >= wow_iface_count) return wow12_iface(iface - wow_iface_count)->count;
    const WowIface *f = &wow_ifaces[iface];
    const char *s = wow_methods + f->first;
    int count = f->count;
    if (!strncmp(f->name,"ID2D1",5))
        while (count && s[0] == '?' && !s[1]) { s += 2; --count; }
    return count;
}
static const char *method_sig(u32 iface, int slot) {
    if (iface >= wow_iface_count) return wow12_sig(iface - wow_iface_count, slot);
    const WowIface *f = &wow_ifaces[iface];
    const char *s = wow_methods + f->first + 2*(f->count-method_count(iface));
    for (int i = 0; i < slot; ++i) s += strlen(s)+1;
    if (!strncmp(f->name,"ID3D10Texture",13) && slot == 11) return "sipi@t";
    if (slot == 36 && !strncmp(f->name,"IDirectDrawSurface",18)) { // GetDDInterface khai void **, thật ra trả IDirectDraw, 4 hay 7 tuỳ đời: bảng hàm của đối tượng cho biết
        static char unk[8]; static const char set[] = "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ"; u32 k = wow_iface_named("IUnknown");
        snprintf(unk,sizeof unk,"sipI%c%c",set[k / 62],set[k % 62]); return unk;
    }
    if (!strncmp(f->name,"ID2D1",5)) {
        // Hàm thành viên trả cấu trúc nhận con trỏ kết quả ngay sau this.
        if ((!strcmp(s,"sqp") && strcmp(f->name,"ID2D1Device")) ||
            (slot == 9 && !strcmp(f->name,"ID2D1SolidColorBrush"))) return "sppp";
        if (slot == 8 && (!strcmp(f->name,"ID2D1Factory") || !strcmp(f->name,"ID2D1Factory1")))
            return "sipiNjL3iIjT";
    }
    return s;
}
static int iface_unknown(void); static const char *sig_find(const char *name); static int digit(char ch);
// Giao diện a là phần đầu của b (ID3D11Resource và ID3D11Texture2D): mã gọi theo a dùng được bảng của b.
static bool iface_starts(u32 a, u32 b) {
    static _Atomic u64 seen[1024]; const u64 key = (u64)(a + 1) << 33 | (u64)b << 1; _Atomic u64 *s = &seen[(a * 31 + b) & 1023]; const u64 v = atomic_load_explicit(s, memory_order_relaxed);
    if ((v & ~1ull) == key) return v & 1;
    int n = method_count(a); bool ok = n <= method_count(b);
    for (int j = 0; j < n && ok; j++) ok = !strcmp(method_sig(a, j), method_sig(b, j));
    atomic_store_explicit(s, key | ok, memory_order_relaxed); return ok;
}
static u32 iface_table(u32 iface) { // giữ proxy_mu
    if (!iface_vtbl[iface]) {
        const WowIface *f = iface_at(iface); int count = method_count(iface);
        u32 *v = wow_calloc((size_t)count, 4);
        if (!v) die("hết bộ nhớ thấp");
        for (int j = 0; j < count; j++) v[j] = method_stub(method_sig(iface,j), f->name, j);
        iface_vtbl[iface] = (u32)(u64)v;
    }
    return iface_vtbl[iface];
}
// Một đối tượng của engine chỉ có một bảng hàm. Khi hàm trả nó ra dưới tên giao diện cha (GetTexture trả IDirect3DBaseTexture9, GetResource trả ID3D11Resource,
// QueryInterface IUnknown) thì mã 32 bit vẫn phải nhận đúng con trỏ cũ và gọi được mọi hàm của giao diện con: dùng giao diện ghi trên bảng hàm nếu nó nối dài giao diện được hỏi.
extern const char *com_vtable_name(u64 at);
static u32 own_iface(u64 real, u32 iface) { // gọi khi giữ proxy_mu
    static struct { u64 vt; u32 asked, own; } seen[1024];
    if (real < 0x10000 || real & 7 || real >> 47) return iface;
    u64 vt = *(u64 *)real; u32 h = (u32)((vt * 31 + iface) * 0x9e3779b97f4a7c15ull >> 54), own = iface;
    if (seen[h].vt == vt && seen[h].asked == iface) return seen[h].own;
    const char *name = com_vtable_name(vt);
    for (u32 k = 0; name && k < wow_iface_count; k++) if (!strcmp(wow_ifaces[k].name, name)) { own = k; break; }
    if (own != iface && !iface_starts(iface, own)) own = iface;
    seen[h].vt = vt; seen[h].asked = iface; seen[h].own = own;
    return own;
}
static u32 wrap_as(u64 real, u32 iface, bool live) { // live: real chắc chắn là đối tượng đang sống, đọc bảng hàm được
    if (!real) return 0;
    if (revs && real - (u64)revs < REVS * sizeof(Rev)) return ((Rev *)real)->at;
    if (proxies && real - (u64)proxies < PROXIES * sizeof(Proxy)) return (u32)real;
    if (live && iface == (u32)iface_unknown()) { int k = wow12_kind(real); if (k >= 0) iface = wow_iface_count + (u32)k; }
    pthread_mutex_lock(&proxy_mu);
    if (!proxies) { proxies = wow_mmap(PROXIES * sizeof(Proxy), PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0); iface_vtbl = calloc(wow_iface_count + WOW12_IFACES, 4); if (proxies == MAP_FAILED || !iface_vtbl) die("hết bộ nhớ thấp"); }
    if (live) iface = own_iface(real, iface);
    u32 h = (u32)(real * 0x9e3779b97f4a7c15ull >> 47), k;
    // Một đối tượng chỉ có một địa chỉ: chương trình so con trỏ lấy qua ID3D11Resource với con trỏ ID3D11Texture2D. Gặp giao diện dài hơn thì đổi bảng của bản cũ.
    for (; (k = proxy_hash[h]); h = (h + 1) & (PROXIES * 2 - 1)) if (proxies[k].real == real) {
        if (proxies[k].iface == iface || iface_starts(iface, proxies[k].iface)) break;
        if (iface_starts(proxies[k].iface, iface)) { proxies[k].iface = iface; proxies[k].vtbl = iface_table(iface); break; }
    }
    if (!k) {
        if (++proxy_n >= PROXIES) die("chương trình 32 bit cầm quá nhiều đối tượng COM");
        k = proxy_n; proxies[k] = (Proxy){ iface_table(iface), iface, real }; proxy_hash[h] = k;
    }
    pthread_mutex_unlock(&proxy_mu);
    return (u32)(u64)&proxies[k];
}
static u32 wrap(u64 real, u32 iface) { return wrap_as(real, iface, true); }
// Ô ra của một hàm: hàm hỏng hay không ghi gì thì trong ô vẫn là số chương trình để sẵn, đừng đọc như đối tượng
static u32 wrap_out(u64 val, u32 iface, u32 before, u64 r) { bool mine = proxies && before - (u64)proxies < PROXIES * sizeof(Proxy); return wrap_as(val, iface, (i32)r >= 0 && (mine || val != wow_ptr64(before))); }
u32 wow_iface_named(const char *name) { for (u32 k = 0; k < wow_iface_count; k++) if (!strcmp(wow_ifaces[k].name, name)) return k; return 0; }
u32 wow_wrap_named(u64 real, const char *iface); u32 wow_wrap_named(u64 real, const char *iface) { return wrap(real, wow_iface_named(iface)); } // đối tượng của engine nằm trong struct mà nơi khác tự dựng cho mã 32 bit
static int iface_of(const Guid *g) {
    static const Guid hwnd = { 0x2cd90698,0x12e2,0x11dc,{159,237,0,17,67,160,85,249} };
    if (g && guid_eq(g,&hwnd)) return (int)wow_iface_named("ID2D1HwndRenderTarget");
    static const Guid font3 = { 0x29748ed6,0x8c9c,0x4a6a,{190,11,217,18,232,83,137,68} };
    if (g && guid_eq(g,&font3)) return (int)wow_iface_named("IDWriteFont3"); // IDWriteFont2 mang cùng IID, bảng hàm ngắn hơn
    static const struct { Guid iid; const char *name; } older[] = { { { 0x0a233719, 0x3960, 0x4578, { 0x9d, 0x7c, 0x20, 0x3b, 0x8b, 0x1d, 0x9c, 0xc1 } }, "ID3D11ShaderReflection" }, { { 0x8d536ca1, 0x0cca, 0x4956, { 0xa8, 0x37, 0x78, 0x69, 0x63, 0x75, 0x55, 0x84 } }, "ID3D11ShaderReflection" } }; // số hiệu của các đời d3dcompiler trước
    for (size_t k = 0; g && k < sizeof older / sizeof *older; k++) if (guid_eq(&older[k].iid, g)) return (int)wow_iface_named(older[k].name);
    for (u32 k = 0; g && k < wow_iface_count; k++) if (wow_ifaces[k].iid.a && guid_eq(&wow_ifaces[k].iid, g)) return (int)k;
    return -1;
}
static int iface_unknown(void) { static _Atomic int at = -1; int k = atomic_load_explicit(&at, memory_order_relaxed); if (k < 0) atomic_store(&at, k = (int)wow_iface_named("IUnknown")); return k; }
u32 wow_wrap_iid(u64 real, u32 iid) { int k = iface_of((const Guid *)(u64)iid); return wrap(real, (u32)(k < 0 ? iface_unknown() : k)); }
const WowLayout *wow_variant_layout(void) { static const WowLayout *l; if (!l) { const char *s = sig_find("VarNot"); l = &wow_layouts[digit(s[3]) * 62 + digit(s[4])]; } return l; }
bool wow_real_known(u64 real) { // con trỏ này là đối tượng mà mã 32 bit đang cầm bản đại diện
    bool got = false;
    pthread_mutex_lock(&proxy_mu);
    for (u32 k = 1; k <= proxy_n && !got; k++) got = proxies[k].real == real;
    pthread_mutex_unlock(&proxy_mu);
    return got;
}

u64 wow_obj64(u32 v, u32 iface) {
    if (v < 0x10000 || (proxies && v - (u64)proxies < PROXIES * sizeof(Proxy))) return wow_ptr64(v);
    u64 r = wow_ptr64(v);
    if (r != (u64)(i64)(i32)v) return r;
    pthread_mutex_lock(&proxy_mu);
    if (!revs) {
        revs = wow_mmap(REVS * sizeof(Rev), PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0); rev_vtbl = calloc(wow_iface_count, 8);
        u8 *m = wow_mmap(wow_iface_count * SLOTS, PROT_READ, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
        if (revs == MAP_FAILED || m == MAP_FAILED || !rev_vtbl) die("hết bộ nhớ thấp");
        rev_fn = (u64)m;
    }
    u32 h = (u32)((v * 31ull + iface) * 0x9e3779b97f4a7c15ull >> 49), k;
    while ((k = rev_hash[h]) && (revs[k].at != v || revs[k].iface != iface)) h = (h + 1) & (REVS * 2 - 1);
    if (!k) {
        if (++rev_n >= REVS) die("chương trình 32 bit đưa quá nhiều đối tượng COM của riêng nó");
        if (!rev_vtbl[iface]) {
            int n = method_count(iface); u64 *t = calloc((size_t)n + 1, 8);
            if (!t) die("hết bộ nhớ");
            for (int j = 0; j < n && j < SLOTS; j++) t[j] = rev_fn + iface * SLOTS + (u32)j;
            rev_vtbl[iface] = (u64)t;
        }
        k = rev_n; revs[k] = (Rev){ rev_vtbl[iface], v, iface }; rev_hash[h] = k;
    }
    pthread_mutex_unlock(&proxy_mu);
    return (u64)&revs[k];
}
bool wow_is_rev(u64 v) { return revs && v - (u64)revs < REVS * sizeof(Rev); }
// Callback phải đổi tham số: nhớ chữ ký theo địa chỉ hàm
enum { CBS = 1 << 12 };
static struct { _Atomic u32 fn; u32 sig; } cbs[CBS];
void wow_cb_note(u32 fn, u32 sig) {
    if (fn < 0x10000) return;
    for (u32 h = fn * 2654435761u >> 20, k = 0; k < CBS; k++, h = (h + 1) & (CBS - 1)) {
        u32 v = atomic_load(&cbs[h].fn);
        if (v == fn) { cbs[h].sig = sig; return; }
        if (!v) { cbs[h].sig = sig; atomic_store(&cbs[h].fn, fn); return; }
    }
}
static int cb_sig(u32 fn) { for (u32 h = fn * 2654435761u >> 20, v; (v = atomic_load(&cbs[h].fn)); h = (h + 1) & (CBS - 1)) if (v == fn) return (int)cbs[h].sig; return -1; }
static const char *cb_find(u32 fn) { int k = cb_sig(fn); return k < 0 || k == WOW_CBT ? NULL : wow_cbs[k]; }

u64 wow_ptr64(u32 v) {
    u64 r;
    if (v < 0x10000) return v;
    if (proxies && v - (u64)proxies < PROXIES * sizeof(Proxy)) return keep_proxy ? v : ((Proxy *)(u64)(v & ~15u))->real;
    if (iob32 && v - iob32 < IOB * 32) return (u64)crt_iob[(v - iob32) / 32];
    for (Lent *l = lent; l; l = l->prev) if (l->at == v) return l->real;
    if (wow_untoken(v, &r)) return r;
    return (u64)(i64)(i32)v;
}

static void variant(u8 *a, u8 *b, bool to64) { // VARIANT, PROPVARIANT: 8 byte đầu là kiểu, rồi tới giá trị; con trỏ hay số tùy kiểu
    u16 vt; u64 v; u32 w; memcpy(&vt, to64 ? b : a, 2); memcpy(to64 ? a : b, to64 ? b : a, 8);
    bool ptr = vt >> 12 || (vt < 128 && strchr("\x8\x9\xd\x1a\x1b\x1c\x1e\x1f\x24\x42\x43\x44\x45\x47\x48\x49", vt) && vt);
    if (vt == 65 || vt == 70) { // BLOB { cỡ, con trỏ }
        if (to64) { memcpy(&w, b + 12, 4); v = wow_ptr64(w); memset(a + 8, 0, 8); memcpy(a + 8, b + 8, 4); memcpy(a + 16, &v, 8); } else { memcpy(b + 8, a + 8, 4); memcpy(&v, a + 16, 8); w = wow_ptr32(v); memcpy(b + 12, &w, 4); }
    } else if (ptr) { if (to64) { memcpy(&w, b + 8, 4); v = wow_ptr64(w); memcpy(a + 8, &v, 8); } else { memcpy(&v, a + 8, 8); w = wow_ptr32(v); memcpy(b + 8, &w, 4); } }
    else memcpy(to64 ? a + 8 : b + 8, to64 ? b + 8 : a + 8, 8);
}
void wow_conv(const WowLayout *l, void *p64, void *p32, bool to64) {
    u8 *a = p64, *b = p32;
    for (u32 k = l->first; k < (u32)l->first + l->count; k++) {
        const WowField *f = &wow_fields[k];
        if (!f->kind) { if (to64) memcpy(a + f->o64, b + f->o32, f->len); else memcpy(b + f->o32, a + f->o64, f->len); continue; }
        if (f->kind == 3) { variant(a + f->o64, b + f->o32, to64); continue; }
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
    if (!fresh && v && v != ~0u && !(v & 15) && p[4] == (CS_MAGIC ^ v)) return v;
    u64 *q = wow_calloc(1, 64);
    if (!q) die("hết bộ nhớ thấp");
    static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
    pthread_mutex_lock(&mu);
    v = p[0];
    if (!fresh && v && p[4] == (CS_MAGIC ^ v)) { pthread_mutex_unlock(&mu); wow_free(q); return v; }
    u64 init = api_address("kernel32", "InitializeCriticalSection"); void *fn = NULL; // ô thật phải ở trạng thái mở
    u32 k; if (init && wow_is_stub(init, &k)) wow_native_info(k, &fn);
    if (fn) { Cpu t = { .r = { [RCX] = (u64)q }, .gs = self->cpu.gs }; u64 home[8]; t.r[RSP] = (u64)home; ((ApiFn)fn)(&t); }
    p[1] = ~0u; p[2] = p[3] = p[5] = 0;
    p[4] = CS_MAGIC ^ (u32)(u64)q; // ô LockSemaphore: chương trình không đụng tới
    __atomic_store_n(p, (u32)(u64)q, __ATOMIC_RELEASE);
    pthread_mutex_unlock(&mu);
    return (u64)q;
}

u64 wow_cs_cell(u32 *p) { return cs_cell(p, false); }
// Chép các trường mà chương trình hay nhìn (LockCount, RecursionCount, OwningThread) ra bản 24 byte. Chỉ chủ khóa ghi, nên khi nhả thì ghi trước.
enum { CS_INIT = 1, CS_DELETE, CS_ENTER, CS_TRY, CS_LEAVE, CS_SPIN };
void wow_cs_show(u32 *p, bool leaving);
static i8 cs_kind(const char *n) {
    if (!strstr(n, "CriticalSection")) return 0;
    if (!strncmp(n, "Rtl", 3)) n += 3;
    return !strncmp(n, "Init", 4) ? CS_INIT : !strcmp(n, "DeleteCriticalSection") ? CS_DELETE : !strcmp(n, "EnterCriticalSection") ? CS_ENTER : !strcmp(n, "TryEnterCriticalSection") ? CS_TRY : !strcmp(n, "LeaveCriticalSection") ? CS_LEAVE : !strcmp(n, "SetCriticalSectionSpinCount") ? CS_SPIN : 0;
}
static void cs_show(u32 *p, const u32 *cell, bool leaving) { // cell: khối thật, cùng thứ tự với CRITICAL_SECTION của x64
    const u32 depth = leaving && cell[3] ? cell[3] - 1 : leaving ? 0 : cell[3];
    p[2] = depth; p[3] = depth ? self->id : 0; if (!depth) p[1] = ~0u; else if (p[1] == ~0u) p[1] = ~1u;
}
void wow_cs_show(u32 *p, bool leaving) { cs_show(p, (u32 *)(u64)p[0], leaving); }

// ======== printf, scanf ========
// scan: 1 là scanf, 2 là bản _s, mỗi %s %c %[ có thêm cỡ vùng đệm.
// Đi theo chuỗi khuôn để biết mỗi tham số chiếm 4 hay 8 byte. Trả về chuỗi khuôn mới khi phải sửa (%p của 32 bit in 8 chữ số).
static void *spread(const void *fmt, bool wide, int scan, u32 **src, u64 *out, int *n, int max) {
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
        if (scan) { out[(*n)++] = wow_ptr64(*q++); if (scan == 2 && *n < max && ch < 128 && strchr("sScC]", (int)ch)) out[(*n)++] = *q++; }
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
typedef struct { const char *name, *sig, *dll; ApiFn fn; const WowSpecial *special; u16 bytes; bool stdcall_, scan, plain; i8 copy, cs; char hook; i16 slot; u8 group, quick; bool sd; u16 vk; } Nat; // slot > 0: hàm thứ slot - 1 của một giao diện COM
static int scan_kind(const Nat *x, const u64 *v) { return !x->scan ? 0 : strstr(x->name, "scanf_s") || (!strncmp(x->name, "__stdio_common", 14) && v[0] & 1) || (!strncmp(x->name, "__conio_common", 14) && v[0] & 1) ? 2 : 1; }
// Hàm trả về con trỏ tới vùng tĩnh của engine: chép xuống vùng thấp. Số dương: chừng ấy byte. -1: chuỗi, -2: chuỗi rộng, -3: struct lconv
static const struct { const char *name; i8 copy; } copies[] = { { "localtime", 36 }, { "gmtime", 36 }, { "_localtime32", 36 }, { "_gmtime32", 36 }, { "_localtime64", 36 }, { "_gmtime64", 36 }, { "asctime", -1 }, { "D3D10GetVertexShaderProfile", -1 }, { "D3D10GetPixelShaderProfile", -1 }, { "D3D10GetGeometryShaderProfile", -1 }, { "D3DXGetVertexShaderProfile", -1 }, { "D3DXGetPixelShaderProfile", -1 }, { "ctime", -1 }, { "_ctime32", -1 }, { "_ctime64", -1 },
    { "strerror", -1 }, { "_strerror", -1 }, { "setlocale", -1 }, { "getenv", -1 }, { "inet_ntoa", -1 }, { "GetCommandLineA", -1 }, { "tmpnam", -1 }, { "_wcserror", -2 }, { "_wasctime", -2 }, { "_wctime", -2 }, { "_wgetenv", -2 }, { "GetCommandLineW", -2 }, { "_wsetlocale", -2 }, { "localeconv", -3 },
    { "wine_get_version", -1 }, { "_ecvt", -1 }, { "_fcvt", -1 }, { "_wctime32", -2 }, { "_wctime64", -2 }, { "_wtmpnam", -2 } };
__thread int *wow_errno;                    // errno của engine cho luồng này, đã được chương trình hỏi tới
extern u32 *wow_fmode; extern int crt_fmode;
enum { NATS = 1 << 15, STUB32 = 8 };
#define RETURN_STUB (NATS - 1)
static Nat nats[NATS];
static u32 nat_n, stubs32, stub_map[NATS * 2];
static pthread_mutex_t nat_mu = PTHREAD_MUTEX_INITIALIZER;

static const char *sig_find(const char *name) {
    char nt[128];
    const char *key = name;
    if (!strncmp(name, "D3D12", 5)) { const char *s = wow12_export(name); if (s) return s; }
    if (!strncmp(name, "Zw", 2) && strlen(name) < sizeof nt) {
        strcpy(nt, name);
        nt[0] = 'N'; nt[1] = 't';
        key = nt;
    }
    // HCRYPTPROV, HCRYPTKEY và HCRYPTHASH có kiểu ULONG_PTR nhưng giữ handle.
    static const struct { const char *name, *sig; } nt_overrides[] = {
        // r/R: OBJECT_ATTRIBUTES bắt buộc/tùy chọn. 0g: hai WORD và con trỏ.
        // h/o: PHANDLE bắt buộc/tùy chọn, l: PLONG tùy chọn, j: IO_STATUS_BLOCK khi mở/tạo tệp.
        {"D3DX10CreateEffectFromFileA","sipQUlxpiiUc6UcwpIcvIb3p"}, {"D3DX10CreateEffectFromFileW","sipQUlxpiiUc6UcwpIcvIb3p"}, {"D3DX10CreateEffectFromMemory","sipipQUlxpiiUc6UcwpIcvIb3p"},
        {"D3DSetBlobPart","sipiiipiIb3"}, {"D3DDisassembleRegion","sipiipiiPIb3"}, {"D3DGetTraceInstructionOffsets","sipiiiipp"},
        {"NtCreateSection","sihiRpiip"}, {"NtCreateSectionEx","sihiRpiippi"},
        {"NtMapViewOfSection","sippPiipPiii"}, {"NtMapViewOfSectionEx","sippPpPiipi"},
        {"NtDuplicateObject","sipppoiii"}, {"NtQueryDirectoryFile","sippppS3bpiiiT0gi"},
        {"NtCreateIoCompletion","sihiRi"}, {"NtRemoveIoCompletion","sipPPS3bp"},
        {"NtOpenFile","sihiRjii"}, {"NtCreateFile","sihiRjpiiiipi"},
        {"NtCreateNamedPipeFile","sihiRjiiiiiiiiip"}, {"NtCreateMailslotFile","sihiRjiiip"},
        {"NtQueryAttributesFile","sirp"}, {"NtQueryFullAttributesFile","sirp"}, {"NtDeleteFile","sir"},
        {"NtQuerySymbolicLinkObject","sipS0gp"}, {"NtNotifyChangeMultipleKeys","sipiRpC09pS3biipii"},
        {"NtCreateEvent","sihiRii"}, {"NtCreateSemaphore","sihiRii"}, {"NtCreateMutant","sihiRi"},
        {"NtCreateTimer","sihiRi"}, {"NtCreateJobObject","sihiR"}, {"NtCreateKeyedEvent","sihiRi"},
        {"NtCreateDebugObject","sihiRi"}, {"NtAllocateReserveObject","sihRi"},
        {"NtCreateDirectoryObject","sihiR"}, {"NtCreateSymbolicLinkObject","sihiRT0g"},
        {"NtOpenEvent","sihiR"}, {"NtOpenMutant","sihiR"}, {"NtOpenSemaphore","sihiR"},
        {"NtOpenSection","sihiR"}, {"NtOpenTimer","sihiR"}, {"NtOpenJobObject","sihiR"},
        {"NtCreateKey","sihiriT0gip"}, {"NtCreateKeyTransacted","sihiriT0gipp"},
        {"NtOpenKey","sihir"}, {"NtOpenKeyEx","sihiri"}, {"NtOpenKeyTransacted","sihirp"},
        {"NtOpenKeyTransactedEx","sihirip"}, {"RtlpNtOpenKey","sihiri"}, {"RtlpNtCreateKey","sihiriT0gp"},
        {"NtOpenProcess","sihiRT00"}, {"NtOpenThread","sihiRT00"}, {"NtCreateThreadEx","sihiRpppiiiip"},
        {"RtlCreateUserThread","sippiiiippoS00"},
        {"NtOpenProcessToken","sipih"}, {"NtOpenProcessTokenEx","sipiih"},
        {"NtOpenThreadToken","sipiih"}, {"NtOpenThreadTokenEx","sipiiih"},
        {"NtDuplicateToken","sipiRiih"}, {"NtFilterToken","sipippph"},
        {"NtWaitForMultipleObjects","siiA0iip"},
        {"NtSetEvent","sipl"}, {"NtPulseEvent","sipl"}, {"NtResetEvent","sipl"},
        {"NtReleaseMutant","sipl"}, {"NtReleaseSemaphore","sipil"},
        {"NtSuspendThread","sipl"}, {"NtResumeThread","sipl"}, {"NtAlertResumeThread","sipl"},
        {"RtlCreateTimerQueue","sih"}, {"RtlCreateTimer","siphppiii"},
        {"RtlIntegerToUnicodeString","siiiS0g"}, {"RtlUnicodeStringToInteger","siT0gip"},
        {"RtlAppendUnicodeToString","siS0gp"}, {"RtlUpcaseUnicodeString","siS0gT0gi"},
        {"RtlGUIDFromString","siT0gp"}, {"RtlDosPathNameToNtPathName_U_WithStatus","sipS0gPp"},
        {"RtlFindClearBitsAndSet","siT0gii"}, {"RtlIsNameInExpression","siT0gT0gip"},
        {"RtlEnumerateGenericTableWithoutSplaying","sppP"},
        {"RtlInitializeBitMapEx","sippq"}, {"RtlFindClearBitsAndSetEx","sqpqq"},
        {"RtlNumberOfSetBitsEx","sqp"},
        {"DWriteCreateFactory","siipJ1"}, {"VirtualAlloc2","spppiiipi"}, {"VirtualAlloc2FromApp","spppiiipi"}, {"MapViewOfFile3","sppppqiiipi"}, {"MapViewOfFile3FromApp","sppppqiiipi"}, {"MapViewOfFileNuma2","spppqpiiii"}, {"GetWriteWatch","siipippp"}, {"GetProcessHeaps","siip"}, {"PostQueuedCompletionStatus","sipipp"},
        {"RtlEnterCriticalSection","siK"}, {"RtlLeaveCriticalSection","siK"}, {"RtlTryEnterCriticalSection","siK"}, {"RtlDeleteCriticalSection","siK"}, {"RtlInitializeCriticalSection","siK"}, {"RtlInitializeCriticalSectionAndSpinCount","siKi"},
        {"RtlInitializeCriticalSectionEx","siKii"}, {"RtlSetCriticalSectionSpinCount","siKi"}, {"RtlIsCriticalSectionLocked","siK"}, {"RtlIsCriticalSectionLockedByThread","siK"},
        // A certificate context is an owned, retained object, not a temporary
        // CERT_CONTEXT struct. The EKU output has a variable sized pointer tail.
        {"CertAddCertificateContextToStore","sippiP"}, {"CertAddCertificateLinkToStore","sippiP"},
        {"CertDeleteCertificateFromStore","sip"}, {"CertDuplicateCertificateContext","spp"},
        {"CertEnumCertificateContextProperties","sipi"}, {"CertEnumCertificatesInStore","sppp"},
        {"CertFindCertificateInStore","sppiiipp"}, {"CertFreeCertificateContext","sip"},
        {"RtlRegisterWait","siPpppii"},
        {"CertGetCertificateChain","sippppS2dipP"}, {"CertGetCertificateContextProperty","sipipp"},
        {"CertGetEnhancedKeyUsage","sipipp"}, {"CertGetIntendedKeyUsage","siiT1Hpi"},
        {"CertGetIssuerCertificateFromStore","sppppp"},
        {"CertGetNameStringA","sipiippi"}, {"CertGetNameStringW","sipiippi"},
        {"CertSetCertificateContextProperty","sipiip"}, {"CertVerifySubjectCertificateContext","sippp"},
        {"CryptCreateHash","sipipiP"}, {"CryptDeriveKey","sipipiP"},
        {"CryptDestroyHash","sip"}, {"CryptDestroyKey","sip"}, {"CryptReleaseContext","sipi"},
        {"CryptEncrypt","sippiippi"}, {"CryptDecrypt","sippiipp"},
        {"CryptGenRandom","sipip"}, {"CryptGetHashParam","sipippi"},
        {"CryptHashData","sippii"}, {"CryptImportKey","sippipiP"},
        {"CryptImportPublicKeyInfo","sipiS1VP"}, {"CryptSetKeyParam","sipipi"},
        {"CryptVerifySignatureA","sippippi"}, {"CryptVerifySignatureW","sippippi"}
    };
    for (size_t i = 0; i < sizeof nt_overrides / sizeof *nt_overrides; ++i)
        if (!strcmp(key,nt_overrides[i].name)) return nt_overrides[i].sig;
    // Bổ sung ngoài bảng sinh. RegisterMediaTypes nhận cả mảng chuỗi x86.
    static const struct { const char *name, *sig; } overrides[] = {
        {"AcquireDDThreadLock","si"},
        {"AllocateAndGetIfTableFromStack","siPipi"},
        {"AllocateAndGetIpForwardTableFromStack","siPipi"},
        {"AllocateAndGetIpNetTableFromStack","siPipi"},
        {"AllocateAndGetTcpExTableFromStack","siPipii"},
        {"AllocateAndGetTcpTableFromStack","siPipi"},
        {"AllocateAndGetUdpTableFromStack","siPipi"},
        {"BuildIoRingCancelRequest","sipB2ii"},
        {"BuildIoRingReadFile","sipB2B3iqii"},
        {"BuildIoRingRegisterBuffers","sipipi"},
        {"BuildIoRingRegisterFileHandles","sipipi"},
        {"CLRCreateInstance","sippJ1"},
        {"CaptureStackBackTrace","siiipp"},
        {"CloseIoRing","sip"},
        {"ClrCreateManagedInstance","sippJ1"},
        {"CoInitializeCor","sii"},
        {"CoInitializeEE","sii"},
        {"CoRegisterActivationFilter","sip"},
        {"CoUninitializeCor","si"},
        {"CoUninitializeEE","sii"},
        {"CorBindToCurrentRuntime","sipppJ2"},
        {"CorBindToRuntime","sippppJ3"},
        {"CorBindToRuntimeByCfg","sipiippJ4"},
        {"CorBindToRuntimeEx","sippippJ4"},
        {"CreateConfigStream","sipP"},
        {"CreateDispatcherQueueController","siiiiP"},
        {"CreateFileMapping2","spppiiiqppi"},
        {"CreateInteractionContext","siP"},
        {"CreateIoRing","siiqiiP"},
        {"CreateTextServices","siU00pI00"},
        {"D2D1ComputeMaximumScaleFactor","sfp"},
        {"D2D1CreateDevice","siUawpIk9"},
        {"D2D1CreateDeviceContext","siUaqpIk8"},
        {"D2D1SinCos","sifpp"},
        {"D2D1Tan","sff"},
        {"D2D1Vec3Length","sffff"},
        {"D3DParseUnknownCommand","sipp"},
        {"DCICloseProvider","sip"},
        {"DCICreateOffscreen","sipiiiiiiiip"},
        {"DCICreateOverlay","sippp"},
        {"DCICreatePrimary","sipp"},
        {"DCIEnum","sippppp"},
        {"DCIOpenProvider","sp"},
        {"DCompositionBoostCompositorClock","sii"},
        {"DCompositionGetFrameId","siip"},
        {"DCompositionWaitForCompositorClock","siiA0i"},
        {"DStorageCreateCompressionCodec","siiipJ2"},
        {"DStorageGetFactory","sipJ0"},
        {"DStorageSetConfiguration","sip"},
        {"DStorageSetConfiguration1","sip"},
        {"DXCoreCreateAdapterFactory","sipp"},
        {"DXGIDisableVBlankVirtualization","si"},
        {"DXVAHD_CreateDevice","sipippp"},
        {"DebugSetLevel","sp"},
        {"DecodeRemotePointer","sippP"},
        {"DestroyInteractionContext","sip"},
        {"DestroyRunningObjectTable","si"},
        {"DiInstallDevice","sippppip"},
        {"DiInstallDriverA","sippip"},
        {"DiInstallDriverW","sippip"},
        {"DiRollbackDriver","sipppip"},
        {"DiShowUpdateDevice","sipppip"},
        {"DiUninstallDevice","sipppip"},
        {"Direct3D9EnableMaximizedWindowedModeShim","sii"},
        {"Direct3DCreate9On12","sI9cipi"},
        {"Direct3DCreate9On12Ex","siipiI9t"},
        {"DirectInputCreateA","sipiIaeU00"},
        {"DirectInputCreateEx","sipipJ2U00"},
        {"DirectInputCreateW","sipiIafU00"},
        {"EncodeRemotePointer","sippP"},
        {"EnumProcessModules","sippip"},
        {"EnumProcessModulesEx","sippipi"},
        {"FDICopy","cipppippp"},
        {"FDICreate","cppppppppip"},
        {"FDIDestroy","cip"},
        {"FDIIsCabinet","cippp"},
        {"FDITruncateCabinet","cippi"},
        {"FlsGetValue2","spi"},
        {"FreeAddrInfoA","sip"},
        {"GetAddrInfoA","sippT39P"},
        {"GetDCRegionData","sipip"},
        {"GetDDSurfaceLocal","sippp"},
        {"GetEnabledExtendedFeatures","sqq"},
        {"GetExpandedResourceExclusiveCpuCount","sip"},
        {"GetFileVersion","sippip"},
        {"GetIoRingInfo","sipp"},
        {"GetMachineTypeAttributes","siip"},
        {"GetModuleInformation","sipppi"},
        {"GetNameInfoA","sipipipii"},
        {"GetProcAddressForCaller","spppp"},
        {"GetProcessDefaultCpuSetMasks","sippip"},
        {"GetRealProcAddress","sipP"},
        {"GetRequestedRuntimeVersion","sippip"},
        {"GetRequestedRuntimeVersionForCLSID","sippipi"},
        {"GetSystemTimeAdjustmentPrecise","sippp"}, {"GetTempPath2A","siip"},
        {"GetTempPath2W","siip"},
        {"GetThreadSelectedCpuSetMasks","sippip"},
        {"GetVersionFromProcess","sippip"},
        {"ImmDisableLegacyIME","si"},
        {"IsApiSetImplemented","sip"},
        {"IsIoRingOpSupported","sipi"},
        {"IsValidUILanguage","sii"},
        {"K32EnumProcessModules","sippip"},
        {"K32EnumProcessModulesEx","sippipi"},
        {"K32GetModuleInformation","sipppi"},
        {"LoadStringRC","siipii"},
        {"LoadStringRCEx","siiipiip"},
        {"Ole32DllGetClassObject","sippJ1"},
        {"PathFileExistsAndAttributesW","sipp"},
        {"PopIoRingCompletion","sipp"},
        {"QueryIoRingCapabilities","sip"},
        {"QueryUserToken","siiP"},
        {"QueueUserAPC2","sipppi"},
        {"REExtendedRegisterClass","si"},
        {"RegisterMediaTypes","siipp"},
        {"RichEdit10ANSIWndProc","sppipp"},
        {"RichEditANSIWndProc","sppipp"},
        {"RtlCopyMemory","sippi"},
        {"SRRemoveRestorePoint","sii"},
        {"SRSetRestorePointA","sipp"},
        {"SRSetRestorePointW","sipp"},
        {"SetCPGlobal","sii"},
        // EXPLICIT_ACCESS is an input array sized by cCountOfExplicitEntries.
        {"SetEntriesInAclA","siiX4B0pP"},
        {"SetEntriesInAclW","siiX4B0pP"},
        {"SetIoRingCompletionEvent","sipp"},
        {"SetOaNoCache","si"},
        {"SetProcessDefaultCpuSetMasks","sippi"},
        {"SetThreadSelectedCpuSetMasks","sippi"},
        {"SfcClose","sip"},
        {"SfcConnectToServer","spp"},
        {"SfcGetNextProtectedFile","sipp"},
        {"SfcIsFileProtected","sipp"},
        {"SfcIsKeyProtected","sippi"},
        {"SfpVerifyFile","sippi"},
        {"ShutdownTextServices","siU00"},
        {"StackWalkEx","siippppppppi"},
        {"SubmitIoRing","sipiip"},
        {"SymAddrIncludeInlineTrace","sipq"},
        {"SymEnumSymbolsEx","sipqpppi"},
        {"SymFromInlineContext","sipqipp"},
        {"SymFromInlineContextW","sipqipp"},
        {"SymGetLineFromInlineContext","sipqiqpS3A"},
        {"SymGetLineFromInlineContextW","sipqiqpS3A"},
        {"SymQueryInlineTrace","sipqiqqpp"},
        {"SymSetScopeFromInlineContext","sipqi"},
        {"SysAddRefString","sip"},
        {"SysReleaseString","sip"},
        {"TlsGetValue2","spi"},
        {"UiaClientsAreListening","si"},
        {"UiaDisconnectAllProviders","si"},
        {"UiaDisconnectProvider","sip"},
        {"UiaGetReservedMixedAttributeValue","siI00"},
        {"UiaGetReservedNotSupportedValue","siI00"},
        {"UiaHasServerSideProvider","sip"},
        {"UiaHostProviderFromHwnd","sipP"},
        {"UiaLookupId","siip"},
        {"UiaNodeFromHandle","sipP"},
        {"UiaRaiseActiveTextPositionChangedEvent","sipp"},
        {"UiaRaiseAsyncContentLoadedEvent","sipid"},
        {"UiaRaiseAutomationEvent","sipi"},
        {"UiaRaiseAutomationPropertyChangedEvent","sipiB4B4"},
        {"UiaRaiseChangesEvent","sipip"},
        {"UiaRaiseNotificationEvent","sipiipp"},
        {"UiaRaiseStructureChangedEvent","sipipi"},
        {"UiaRaiseTextEditTextChangedEvent","sipip"},
        {"UiaReturnRawElementProvider","sppipp"},
        {"ValidateLocale","sii"},
        {"WMCheckURLExtension","sip"},
        {"WMCreateEditor","sip"},
        {"WMCreateProfileManager","sip"},
        {"WMCreateReader","sipip"},
        {"WMCreateSyncReader","sipip"},
        {"WMCreateWriter","sipp"},
        {"WMIsContentProtected","sipp"},
        {"WSARecvMsg","siiS38pYC08"},
        {"WTSEnableChildSessions","sii"},
        {"WTSEnumerateProcessesExA","sippiPp"},
        {"WTSEnumerateProcessesExW","sippiPp"},
        {"WTSGetChildSessionId","sip"},
        {"WTSIsChildSessionsEnabled","sip"},
        {"WTSOpenServerExA","spp"},
        {"WTSOpenServerExW","spp"},
        {"WTSSetRenderHint","sippiip"},
        {"WerUnregisterAppLocalDump","si"},
        {"_CorDllMain","sipip"},
        {"_CorExeMain","si"},
        {"_CorExeMain2","sipippp"},
        {"_CorImageUnloading","sip"},
        {"_CorValidateImage","siPp"},
        {"__worker","cip"},
        {"_vcomp_atomic_add_i1","cipi"},
        {"_vcomp_atomic_add_i2","cipi"},
        {"_vcomp_atomic_add_i4","cipi"},
        {"_vcomp_atomic_add_i8","cipq"},
        {"_vcomp_atomic_add_r4","cipf"},
        {"_vcomp_atomic_add_r8","cipd"},
        {"_vcomp_atomic_and_i1","cipi"},
        {"_vcomp_atomic_and_i2","cipi"},
        {"_vcomp_atomic_and_i4","cipi"},
        {"_vcomp_atomic_and_i8","cipq"},
        {"_vcomp_atomic_bool_and_i1","cipi"},
        {"_vcomp_atomic_bool_and_i2","cipi"},
        {"_vcomp_atomic_bool_and_i4","cipi"},
        {"_vcomp_atomic_bool_and_i8","cipq"},
        {"_vcomp_atomic_bool_and_r4","cipf"},
        {"_vcomp_atomic_bool_and_r8","cipd"},
        {"_vcomp_atomic_bool_or_i1","cipi"},
        {"_vcomp_atomic_bool_or_i2","cipi"},
        {"_vcomp_atomic_bool_or_i4","cipi"},
        {"_vcomp_atomic_bool_or_i8","cipq"},
        {"_vcomp_atomic_bool_or_r4","cipf"},
        {"_vcomp_atomic_bool_or_r8","cipd"},
        {"_vcomp_atomic_div_i1","cipi"},
        {"_vcomp_atomic_div_i2","cipi"},
        {"_vcomp_atomic_div_i4","cipi"},
        {"_vcomp_atomic_div_i8","cipq"},
        {"_vcomp_atomic_div_r4","cipf"},
        {"_vcomp_atomic_div_r8","cipd"},
        {"_vcomp_atomic_div_ui1","cipi"},
        {"_vcomp_atomic_div_ui2","cipi"},
        {"_vcomp_atomic_div_ui4","cipi"},
        {"_vcomp_atomic_div_ui8","cipq"},
        {"_vcomp_atomic_mul_i1","cipi"},
        {"_vcomp_atomic_mul_i2","cipi"},
        {"_vcomp_atomic_mul_i4","cipi"},
        {"_vcomp_atomic_mul_i8","cipq"},
        {"_vcomp_atomic_mul_r4","cipf"},
        {"_vcomp_atomic_mul_r8","cipd"},
        {"_vcomp_atomic_or_i1","cipi"},
        {"_vcomp_atomic_or_i2","cipi"},
        {"_vcomp_atomic_or_i4","cipi"},
        {"_vcomp_atomic_or_i8","cipq"},
        {"_vcomp_atomic_shl_i1","cipi"},
        {"_vcomp_atomic_shl_i2","cipi"},
        {"_vcomp_atomic_shl_i4","cipi"},
        {"_vcomp_atomic_shl_i8","cipq"},
        {"_vcomp_atomic_shr_i1","cipi"},
        {"_vcomp_atomic_shr_i2","cipi"},
        {"_vcomp_atomic_shr_i4","cipi"},
        {"_vcomp_atomic_shr_i8","cipq"},
        {"_vcomp_atomic_shr_ui1","cipi"},
        {"_vcomp_atomic_shr_ui2","cipi"},
        {"_vcomp_atomic_shr_ui4","cipi"},
        {"_vcomp_atomic_shr_ui8","cipq"},
        {"_vcomp_atomic_sub_i1","cipi"},
        {"_vcomp_atomic_sub_i2","cipi"},
        {"_vcomp_atomic_sub_i4","cipi"},
        {"_vcomp_atomic_sub_i8","cipq"},
        {"_vcomp_atomic_sub_r4","cipf"},
        {"_vcomp_atomic_sub_r8","cipd"},
        {"_vcomp_atomic_xor_i1","cipi"},
        {"_vcomp_atomic_xor_i2","cipi"},
        {"_vcomp_atomic_xor_i4","cipi"},
        {"_vcomp_atomic_xor_i8","cipq"},
        {"_vcomp_barrier","ci"},
        {"_vcomp_copyprivate_broadcast","cip"},
        {"_vcomp_copyprivate_receive","cp"},
        {"_vcomp_enter_critsect","cip"},
        {"_vcomp_flush","ci"},
        {"_vcomp_for_dynamic_init","ciiiiii"},
        {"_vcomp_for_dynamic_init_i8","ciiqqqq"},
        {"_vcomp_for_dynamic_next","cipp"},
        {"_vcomp_for_dynamic_next_i8","cipp"},
        {"_vcomp_for_static_end","ci"},
        {"_vcomp_for_static_init","ciiiiippppp"},
        {"_vcomp_for_static_init_i8","ciqqqqppppp"},
        {"_vcomp_for_static_simple_init","ciiiiipp"},
        {"_vcomp_for_static_simple_init_i8","ciqqqipp"},
        {"_vcomp_fork","ciiipv"},
        {"_vcomp_get_thread_num","ci"},
        {"_vcomp_leave_critsect","cip"},
        {"_vcomp_master_barrier","ci"},
        {"_vcomp_master_begin","ci"},
        {"_vcomp_master_end","ci"},
        {"_vcomp_ordered_begin","ci"},
        {"_vcomp_ordered_end","ci"},
        {"_vcomp_ordered_loop_end","ci"},
        {"_vcomp_reduction_i1","ciipi"},
        {"_vcomp_reduction_i2","ciipi"},
        {"_vcomp_reduction_i4","ciipi"},
        {"_vcomp_reduction_i8","ciipq"},
        {"_vcomp_reduction_r4","ciipf"},
        {"_vcomp_reduction_r8","ciipd"},
        {"_vcomp_reduction_u1","ciipi"},
        {"_vcomp_reduction_u2","ciipi"},
        {"_vcomp_reduction_u4","ciipi"},
        {"_vcomp_reduction_u8","ciipq"},
        {"_vcomp_sections_init","cii"},
        {"_vcomp_sections_next","ci"},
        {"_vcomp_set_num_threads","cii"},
        {"_vcomp_single_begin","ci"},
        {"_vcomp_single_end","ci"},
        {"omp_destroy_lock","ciP"},
        {"omp_destroy_nest_lock","ciP"},
        {"omp_get_dynamic","ci"},
        {"omp_get_max_threads","ci"},
        {"omp_get_nested","ci"},
        {"omp_get_num_procs","ci"},
        {"omp_get_num_threads","ci"},
        {"omp_get_thread_num","ci"},
        {"omp_get_wtick","cd"},
        {"omp_get_wtime","cd"},
        {"omp_in_parallel","ci"},
        {"omp_init_lock","ciP"},
        {"omp_init_nest_lock","ciP"},
        {"omp_set_dynamic","cii"},
        {"omp_set_lock","ciP"},
        {"omp_set_nest_lock","ciP"},
        {"omp_set_nested","cii"},
        {"omp_set_num_threads","cii"},
        {"omp_test_lock","ciP"},
        {"omp_test_nest_lock","ciP"},
        {"omp_unset_lock","ciP"},
        {"omp_unset_nest_lock","ciP"},
        {"uaw_lstrcmpW","sipp"},
        {"uaw_lstrcmpiW","sipp"},
        {"uaw_lstrlenW","sip"},
        {"uaw_wcschr","sppi"},
        {"uaw_wcscpy","sppp"},
        {"uaw_wcsicmp","sipp"},
        {"uaw_wcslen","sip"},
        {"uaw_wcsrchr","sppi"},
    };
    size_t left=0, right=sizeof overrides/sizeof *overrides;
    while (left<right) {
        size_t mid=(left+right)/2;
        int cmp=strcmp(name,overrides[mid].name);
        if (!cmp) return overrides[mid].sig;
        if (cmp<0) right=mid;
        else left=mid+1;
    }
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
    for (s = sig_args(s); *s && *s != '@'; s++) switch (*s) { case 'N': case 'O': case 'X': case 'Z': s += 3; n += 4; break; case 'U': case 'C': case 'k': s += 2; n += 4; break; case 'q': case 'd': n += 8; break; case 'B': n += 4 * (u32)digit(*++s); break; case 'G': n += (wow_layouts[digit(s[1]) * 62 + digit(s[2])].size32 + 3u) & ~3u; s += 2; break; case 'S': case 'T': case 'I': s += 2; n += 4; break; case 'A': case 'W': case 'J': s++; n += 4; break; default: n += 4; }
    return n;
}
// quick: 1 + số tham số của hàm chỉ nhận số, con trỏ thường và đối tượng COM, tức phần lớn lời gọi mỗi khung hình: đi thunk_quick. sd: có thể nhận SECURITY_DESCRIPTOR
static void nat_kind(Nat *x) {
    const char *name = x->name;
    x->sd = !strcmp(name, "InitializeSecurityDescriptor") || !strncmp(name, "SetSecurityDescriptor", 21) || !strncmp(name, "GetSecurityDescriptor", 21) || !strcmp(name, "IsValidSecurityDescriptor")
        || !strcmp(name, "MakeSelfRelativeSD") || !strcmp(name, "AccessCheck") || !strncmp(name, "ConvertSecurityDescriptorToString", 33);
    if (!x->sig || x->copy || x->sd) return;
    int n = 0;
    for (const char *s = sig_args(x->sig); *s && *s != '@'; s++, n++) { if (!strchr("ipqfdU", *s) || n == 12) return; if (*s == 'U') s += 2; }
    x->quick = (u8)(n + 1);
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
    if (at64 && wow_is_stub(at64, &k)) wow_native_info(k, &fn);
    for (; (k = stub_map[h]); h = (h + 1) & (NATS * 2 - 1)) if (!strcmp(nats[k].name, name) && nats[k].fn == (ApiFn)fn && (!opt_on(OPT_API_ERRORS) || !strcmp(nats[k].dll, dll))) goto done;
    k = ++nat_n;
    if (k >= RETURN_STUB) die("quá nhiều hàm API");
    Nat *x = &nats[k];
    x->dll = wow_strdup(dll);
    x->group = fl_group(dll);
    x->name = wow_strdup(name); x->fn = (ApiFn)fn;
    x->sig = !strcmp(dll,"user32.dll") && !strncmp(name,"vg_",3)
        ? sig_find("DefWindowProcW") : sig_find(name);
    x->scan = strstr(name, "scanf") != NULL; x->cs = cs_kind(name); x->plain = plain_dll(dll);
    for (size_t j = 0; j < sizeof copies / sizeof *copies; j++) if (!strcmp(copies[j].name, name)) x->copy = copies[j].copy;
    x->stdcall_ = x->sig ? x->sig[0] == 's' : strcmp(dll, "crt") != 0;
    x->bytes = x->sig ? (u16)sig_bytes(x->sig) : 0;
    for (const WowSpecial *s = wow_specials; s->name; s++) if (!strcmp(s->name, name)) { x->special = s; if (s->bytes >= 0) { x->stdcall_ = true; x->bytes = (u16)s->bytes; } else x->stdcall_ = false; break; }
    if (name[0] == 'v' && name[1] == 'k' && (x->vk = (u16)vk32_find(name))) { x->stdcall_ = true; x->bytes = (u16)vk32_bytes(x->vk); }
    nat_kind(x);
    u8 *p = (u8 *)(u64)(stubs32 + k * STUB32);
    memcpy(p + 1, &k, 4); p[0] = 0xf4;
    stub_map[h] = k;
done:
    pthread_mutex_unlock(&nat_mu);
    return stubs32 + k * STUB32;
}

// Cửa 32 bit nằm ngay trong ảnh của DLL tích hợp, để địa chỉ hàm thuộc về đúng module như trên Windows (móc hàm, lớp phủ và phần mềm
// bảo vệ kiểm điều đó, hoặc tự đọc bảng xuất). Số trong cửa có bit cao; lần gọi đầu mới đổi ra số của nats.
enum { DOOR_RANGES = 512, DOORS = 1 << 17 };
static struct { u64 lo, hi; const Module *m; u32 first; } door_range[DOOR_RANGES];
static _Atomic u32 door_ranges; static u32 door_n; static _Atomic u32 *door_k;
u32 wow_door_add(Module *m, u64 at, u32 n);
u32 wow_door_add(Module *m, u64 at, u32 n) { // pe.c, đang giữ khóa dựng ảnh
    u32 r = atomic_load(&door_ranges);
    if (!r) { pthread_mutex_lock(&nat_mu); if (!stubs32) stubs_make(); pthread_mutex_unlock(&nat_mu); }
    if (!door_k) { door_k = (mmap)(NULL, DOORS * 4, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0); if (door_k == MAP_FAILED) die("hết bộ nhớ"); }
    if (r == DOOR_RANGES || door_n + n > DOORS) die("quá nhiều hàm xuất của DLL tích hợp");
    door_range[r].lo = at; door_range[r].hi = at + 16ull * n; door_range[r].m = m; door_range[r].first = door_n;
    atomic_store(&door_ranges, r + 1);
    door_n += n;
    return 0x80000000u | door_range[r].first;
}
bool wow_door_at(u64 rip);
bool wow_door_at(u64 rip) { for (u32 r = 0, n = atomic_load(&door_ranges); r < n; r++) if (rip >= door_range[r].lo && rip < door_range[r].hi) return true; return false; }
u32 wow_door_of(u64 at64) { // cửa 64 bit trong ảnh -> cửa 32 bit cùng hàm, 0 nếu không phải
    for (u32 r = 0, n = atomic_load(&door_ranges); r < n; r++) {
        u64 bytes = door_range[r].hi - door_range[r].lo;
        if (door_range[r].lo - at64 - 1 < bytes && !((door_range[r].lo - at64) & 15)) return (u32)(at64 + bytes);
    }
    return 0;
}
static u32 door_nat(u32 k) { // số trong cửa -> số của nats
    k &= 0x7fffffff;
    if (k >= DOORS || !door_k) return NATS;
    u32 v = atomic_load_explicit(&door_k[k], memory_order_relaxed);
    if (v) return v;
    u32 r = 0, n = atomic_load(&door_ranges);
    while (r + 1 < n && door_range[r + 1].first <= k) r++;
    if (!n || k - door_range[r].first >= (door_range[r].hi - door_range[r].lo) / 16) return NATS;
    const Module *m = door_range[r].m; const u8 *b = (const u8 *)m->base; u32 i = k - door_range[r].first, e, names, at;
    memcpy(&e, b + 0x80 + 24 + 96, 4); memcpy(&names, b + e + 32, 4); memcpy(&at, b + names + 4ull * i, 4); // cửa thứ i là tên thứ i
    u64 at64 = door_range[r].lo - (door_range[r].hi - door_range[r].lo) + 16ull * i;
    v = (wow_stub_named(strstr(m->name, "crt") ? "crt" : m->name, (const char *)b + at, at64) - stubs32) / STUB32;
    atomic_store_explicit(&door_k[k], v, memory_order_relaxed);
    return v;
}

static u32 method_stub(const char *sig, const char *iface, int slot) {
    pthread_mutex_lock(&nat_mu);
    u32 k = ++nat_n; Nat *x = &nats[k];
    if (k >= RETURN_STUB) die("quá nhiều hàm API");
    char name[96]; snprintf(name, sizeof name, "%s, hàm thứ %d", iface, slot);
    x->dll = wow_strdup(iface);
    x->group = fl_group(iface);
    x->name = wow_strdup(name); x->sig = sig[0] == '?' ? "si!" : sig; x->stdcall_ = sig[0] != 'c'; x->bytes = (u16)sig_bytes(x->sig); x->slot = (i16)(slot + 1); const char *hk = strchr(x->sig, '@'); if (hk) x->hook = hk[1];
    nat_kind(x);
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
// Chương trình chuyển tiếp struct đang mượn cho engine (DefWindowProc, CallNextHookEx...): đưa phần nó đã sửa lên trước, lấy phần engine sửa về sau
static u32 peek(void *to, u64 from, u32 n);
static void lent_sync(Lent *l, bool up) {
    u8 *low = (u8 *)(u64)l->at, *real = (u8 *)l->real;
    if (l->l) wow_conv(l->l, real, low, up);
    else if (up) { for (u32 b = 0; b < l->n; b++) if (low[b] != l->before[b]) real[b] = l->before[b] = low[b]; }
    else { const u32 n = peek(low, l->real, l->n); memcpy(l->before, low, n); } // n lớn hơn struct thật: phần đuôi có thể đã bị gỡ
}
static inline u64 thunk_done(Cpu *c, const Nat *x, u64 r) { // đổi giá trị trả về
    char rt = x->sig ? x->sig[1] : 'p';
    if (rt == 'I') return wrap(r, (u32)(digit(x->sig[2]) * 62 + digit(x->sig[3])));
    if (rt == 'd') st_push(c, c->x[0].g[0]);
    else if (rt == 'f') st_push(c, c->x[0].f[0]);
    return rt == 'p' ? wow_ptr32(r) : r;
}
static u64 thunk(Cpu *c, Nat *x, ApiFn fn, u32 *a, u32 sp);
typedef u64 (*ApiThunk)(Cpu *, Nat *, ApiFn, u32 *, u32);
static u64 thunk_quick(Cpu *c, Nat *x, ApiFn fn, u32 *a, u32 sp) { // như thunk, chỉ cho chữ ký không có gì phải chép đi chép về
    const u32 args = x->quick - 1u, slots = args < 4 ? 4 : args; u32 *q = a;
    u64 f = ((sp - 8ull * slots) & ~15ull) - 8, *v = (u64 *)(f + 8);
    if (__builtin_expect(lent != NULL || (u64)a + 8 * args > self->stack_high || f < self->stack_low, 0)) return thunk(c, x, fn, a, sp);
    const char *s = sig_args(x->sig); u64 in[12];
    keep_proxy = x->plain;
    for (u32 n = 0; n < args; n++, s++) switch (*s) {
    case 'i': in[n] = *q++; break;
    case 'p': in[n] = wow_ptr64(*q++); break;
    case 'q': memcpy(&in[n], q, 8); q += 2; break;
    case 'U': in[n] = wow_obj64(*q++, (u32)(digit(s[1]) * 62 + digit(s[2]))); s += 2; break;
    default:
        if (*s == 'd') { memcpy(&in[n], q, 8); q += 2; } else in[n] = *q++;
        if (n < 4) { c->x[n].q[0] = in[n]; c->x[n].q[1] = 0; }
    }
    keep_proxy = false;
    for (u32 n = args; n < 4; n++) in[n] = 0;
    *(u64 *)f = a[-1];
    for (u32 n = 0; n < slots; n++) v[n] = in[n];
    c->r[RSP] = f; c->r[RCX] = in[0]; c->r[RDX] = in[1]; c->r[R8] = in[2]; c->r[R9] = in[3];
    if (wow_fmode) crt_fmode = (int)*wow_fmode;
    if (wow_errno) *wow_errno = *(i32 *)(c->fs + WOW_ERRNO);
    u64 r = fn(c);
    if (wow_errno) *(i32 *)(c->fs + WOW_ERRNO) = *wow_errno;
    return thunk_done(c, x, r);
}
static u64 thunk(Cpu *c, Nat *x, ApiFn fn, u32 *a, u32 sp) {
    u64 v[96]; memset(v, 0, 8 * sizeof *v); u32 *q = a, *top = (u32 *)self->stack_high;
    struct { u32 at; int iface; u64 val, was; } out[8]; int outs = 0;
    u64 handle = 0, io[2] = { 0 };
    u32 *handle32 = NULL, *io32 = NULL;
    struct { const WowLayout *l; u32 at; void *tmp; } st[8], same[8]; int sts = 0, sames = 0;
    struct { int slot; bool dbl; } fl[8]; int fls = 0;
    struct { u32 at, n; int iface; u64 *t; } arr[6]; int arrs = 0; void *drop[8]; int drops = 0; Over *over = NULL; u32 gone = 0; Lent *fwd = NULL; Wave *wave = NULL; u32 *cs_low = NULL;
    u32 *from[24]; int n = 0; void *fmt = NULL, *newfmt = NULL; bool wide = false; int fmt_slot = 0;
    const char *s = x->sig ? sig_args(x->sig) : "pppppppppp";
    if (!x->sig && x->stdcall_) die("chưa biết hàm %s nhận mấy tham số (mã 32 bit gọi từ %#x)", x->name, a[-1]);
    const WowLayout *cb = NULL, *last = NULL; bool context = false; // tham số đứng sau callback là ngữ cảnh của chương trình
    keep_proxy = x->plain;
    for (; *s && *s != '@'; s++) {
        cb = last; last = NULL;
        if (q >= top && *s != 'v') { if (x->sig) die("ngăn xếp 32 bit cạn khi gọi %s", x->name); break; }
        if (n < 24) from[n] = q;
        switch (*s) {
        case 'i': v[n++] = cb && *q == cb->size32 ? cb->size64 : *q; q++; break; // cỡ struct đứng ngay sau con trỏ tới struct đó
        case 'p': if (lent && !fwd) for (Lent *l = lent; l; l = l->prev) if (l->at == *q) { fwd = l; lent_sync(l, true); break; }
            v[n++] = context ? wow_param64(*q) : wow_ptr64(*q); q++; context = false; break;
        case 'q': memcpy(&v[n++], q, 8); q += 2; break;
        case 'd': memcpy(&v[n], q, 8); q += 2; if (n < 4) { fl[fls].slot = n; fl[fls++].dbl = true; } n++; break;
        case 'f': v[n] = *q++; if (n < 4) { fl[fls].slot = n; fl[fls++].dbl = false; } n++; break;
        case 'P': case 'I': case 'J': {
            u32 at = *q++; int f = -1;
            if (*s == 'I') { f = digit(s[1]) * 62 + digit(s[2]); s += 2; }
            else if (*s == 'J') { int gk = digit(s[1]); const Guid *g = (const Guid *)(u64)*(gk < n ? from[gk] : q + (gk - n - 1)); f = iface_of(g); if (f < 0) f = iface_unknown(); s++; }
            if (!at) { v[n++] = 0; break; }
            if (at < 0x10000 || outs == 8) { v[n++] = at; break; }
            out[outs].at = at; out[outs].iface = f; out[outs].val = out[outs].was = wow_ptr64(*(u32 *)(u64)at); v[n++] = (u64)&out[outs++].val;
            break;
        }
        case 'h': case 'o':
            if (*s == 'o' && !*q) { v[n++] = 0; q++; break; }
            if (*q < 0x10000) return 0xc0000005u;
            handle32 = (u32 *)(u64)*q++;
            v[n++] = (u64)&handle;
            break;
        case 'l':
            if (*q && *q < 0x10000) return 0xc0000005u;
            v[n++] = *q++; // LONG vẫn là 4 byte ở cả hai ABI.
            break;
        case 'j':
            if (!v[2] || *q < 0x10000) return 0xc0000005u;
            io32 = (u32 *)(u64)*q++;
            v[n++] = (u64)io;
            break;
        case 'r': case 'R': {
            u32 *src = (u32 *)(u64)*q++;
            if (!src && *s == 'R') { v[n++] = 0; break; }
            if ((u64)src < 0x10000) return 0xc0000005u;
            if (src[0] != 24) return 0xc000000du;
            u64 *oa = alloca(8 * sizeof *oa);
            oa[0] = 48;
            oa[1] = wow_ptr64(src[1]);
            oa[2] = 0;
            if (src[2]) {
                if (src[2] < 0x10000) return 0xc0000005u;
                oa[2] = (u64)(oa + 6);
                oa[6] = 0;
                wow_conv(&wow_layouts[16], oa + 6, (void *)(u64)src[2], true);
            }
            oa[3] = src[3];
            oa[4] = wow_ptr64(src[4]);
            oa[5] = wow_ptr64(src[5]);
            v[n++] = (u64)oa;
            break;
        }
        case 'S': case 'T': {
            const WowLayout *l = &wow_layouts[digit(s[1]) * 62 + digit(s[2])]; u32 at = *q++;
            bool back = *s == 'S';
            s += 2;
            u64 real = at < 0x10000 ? at : wow_ptr64(at);
            if (at < 0x10000 || real != (u64)(i64)(i32)at || sts == 8 || (l->size32 == 8 && l->size64 == 8)) { v[n++] = real; break; } // FILE_SEGMENT_ELEMENT: hai bên cùng bố cục, và là mảng
            u8 *t = NULL;
            for (int k = 0; k < sames && !t; k++) if (same[k].at == at && same[k].l == l) t = same[k].tmp; // vào và ra là cùng một struct (VariantChangeType(&v, &v))
            if (!t) {
                t = alloca(l->size64 + 64u); // dư ra: có struct mà phần đuôi dài thêm
                memset(t, 0, l->size64 + 64u);
                wow_conv(l, t, (void *)(u64)at, true);
                if (l->sized && l->size32 == 68 && l->size64 == 104 && *(u32 *)(u64)at == 72) { u32 n = 112; u64 list = wow_ptr64(((u32 *)(u64)at)[17]); memcpy(t, &n, 4); memcpy(t + 104, &list, 8); } // STARTUPINFOEX
                if (sames < 8) { same[sames].at = at; same[sames].l = l; same[sames++].tmp = t; }
            }
            if (back) { st[sts].l = l; st[sts].at = at; st[sts++].tmp = t; }
            last = l;
            v[n++] = (u64)t;
            break;
        }
        case 'D': { u32 at = *q++; if (at < 0x10000) { v[n++] = at; break; } wave = wave_of(at); v[n++] = (u64)wave; break; }
        case 'Y': { u32 at = *q++; if (at < 0x10000) { v[n++] = at; break; } over = over_of(at, !strstr(x->name, "OverlappedResult") && strncmp(x->name, "Cancel", 6)); v[n++] = (u64)over; break; }
        case 'k': { // struct của Direct3D 12
            enum { SMALL = 512 }; u32 at = *q++; void *room = at ? alloca(SMALL) : NULL, *t = wow12_arg(s + 1, at, a, room, SMALL); s += 2;
            if (t && t != room) { if (drops == 8) die("hết bộ nhớ"); drop[drops++] = t; }
            v[n++] = (u64)t;
            break;
        }
        case 'U': v[n++] = wow_obj64(*q++, (u32)(digit(s[1]) * 62 + digit(s[2]))); s += 2; break;
        case 'C': wow_cb_note(*q, (u32)(digit(s[1]) * 62 + digit(s[2]))); v[n++] = wow_ptr64(*q++); s += 2; context = true; break;
        case 'N': case 'O': {
            u32 at = *q++, f = (u32)(digit(s[1]) * 62 + digit(s[2])); int ck = digit(s[3]); u32 cnt = ck < n ? *from[ck] : q[ck - n - 1];
            bool in = *s == 'N'; s += 3;
            if (!at || cnt > 1024) { v[n++] = 0; break; }
            u64 *t = alloca(8ull * (cnt + 1)); memset(t, 0, 8ull * (cnt + 1));
            if (in) for (u32 k = 0; k < cnt; k++) t[k] = wow_obj64(((u32 *)(u64)at)[k], f);
            else if (arrs < 6) { arr[arrs].at = at; arr[arrs].n = cnt; arr[arrs].iface = (int)f; arr[arrs++].t = t; }
            v[n++] = (u64)t;
            break;
        }
        case 'X': case 'Z': {
            const WowLayout *l = &wow_layouts[digit(s[1]) * 62 + digit(s[2])]; u32 at = *q++, cnt = 0; int k = digit(s[3]);
            if (*s == 'X') cnt = k < n ? *from[k] : q[k - n - 1];
            else if (at) { const u32 *d = (const u32 *)(u64)*from[1]; u32 mips = k == 1 ? d[1] : k == 2 ? d[2] : d[3], big = d[0]; if (k > 1 && d[1] > big) big = d[1]; if (k == 3 && d[2] > big) big = d[2]; if (!mips) while (big) { mips++; big >>= 1; } cnt = mips * (k == 3 ? 1 : k == 2 ? d[3] : d[2]); }
            s += 3;
            if (!at) { v[n++] = 0; break; }
            if (cnt > 1u << 16) cnt = 0;
            u8 *t = calloc(cnt + 1u, l->size64);
            if (!t || drops == 8) die("hết bộ nhớ");
            for (u32 j = 0; j < cnt; j++) wow_conv(l, t + (size_t)j * l->size64, (void *)(u64)(at + j * l->size32), true);
            drop[drops++] = t; v[n++] = (u64)t;
            break;
        }
        case 'Q': {
            u32 *p = (u32 *)(u64)*q++; int k = 0;
            if (!p) { v[n++] = 0; break; }
            while (k < 1024 && p[2 * k]) k++;
            u64 *t = calloc((size_t)k + 1, 16);
            if (!t || drops == 8) die("hết bộ nhớ");
            for (int j = 0; j < k; j++) { t[2 * j] = p[2 * j]; t[2 * j + 1] = p[2 * j + 1]; }
            drop[drops++] = t; v[n++] = (u64)t;
            break;
        }
        case 'E': case 'H': { u32 at = *q++; void *t = at ? *s == 'E' ? wow_sends(at, wow_iface_named("IXAudio2Voice")) : wow_chain(at, wow_iface_named("IUnknown")) : NULL; if (t && drops < 8) drop[drops++] = t; v[n++] = (u64)t; break; }
        case 'K': {
            u32 at = *q++; if (x->cs == CS_DELETE) gone = at;
            v[n++] = at ? cs_cell((u32 *)(u64)at, x->cs == CS_INIT) : 0;
            if (at && x->cs >= CS_INIT) { cs_low = (u32 *)(u64)at; if (x->cs == CS_LEAVE) cs_show(cs_low, (u32 *)v[n - 1], true); }
            break;
        }
        case 'L': { u32 at = *q++; v[n++] = at ? lock_cell((u32 *)(u64)at) : 0; break; }
        case 'A': case 'W': {
            int ck = digit(s[1]); u32 at = *q++, cnt = ck < n ? *from[ck] : q[ck - n - 1], step = *s == 'A' ? 1 : 2;
            u64 *t = alloca(8 * (step * (u64)(cnt < 64 ? cnt : 64) + 1));
            for (u32 k = 0; at && k < cnt && k < 64; k++)
                if (step == 1) t[k] = wow_ptr64(((u32 *)(u64)at)[k]); else { t[2 * k] = ((u32 *)(u64)at)[2 * k]; t[2 * k + 1] = ((u32 *)(u64)at)[2 * k + 1]; }
            v[n++] = at ? (u64)t : 0; s++;
            break;
        }
        case 'B': v[n++] = (u64)q; q += digit(*++s); break;
        case 'G': { // struct truyền theo giá trị mà hai bên khác bố cục: bản x64 nhận con trỏ
            const WowLayout *l = &wow_layouts[digit(s[1]) * 62 + digit(s[2])]; s += 2;
            u8 *t = alloca(l->size64 + 16u); memset(t, 0, l->size64 + 16u); wow_conv(l, t, q, true);
            if (l->size64 <= 8) memcpy(&v[n++], t, 8); else v[n++] = (u64)t;
            q += (l->size32 + 3) / 4;
            break;
        }
        case 'm': case 'M': wide = *s == 'M'; fmt = (void *)(u64)*q++; fmt_slot = n; v[n++] = (u64)fmt; break;
        case 'v':
            if (fmt) newfmt = spread(fmt, wide, scan_kind(x, v), &q, v, &n, 90);
            else if (!strcmp(x->name,"_vcomp_fork")) {
                for (u32 k=0;k<v[1] && k<60 && q<top;k++) v[n++]=*q++;
            } else for (int k = 0; k < 8 && q < top; k++) v[n++] = *q++;
            break;
        case 'V': {
            u32 *list = (u32 *)(u64)*q++; int k = 0;
            u64 *t = alloca(90 * 8); memset(t, 0, 90 * 8);
            if (fmt) newfmt = spread(fmt, wide, scan_kind(x, v), &list, t, &k, 90);
            v[n++] = (u64)t;
            break;
        }
        default: die("hàm %s nhận một struct mà lớp 32 bit chưa đổi được", x->name);
        }
    }
    if (newfmt) v[fmt_slot] = (u64)newfmt;
    // SECURITY_DESCRIPTOR tự tương đối dùng cùng bố cục ở cả hai ABI.
    u64 sd[5] = {0};
    u32 *original = NULL;
    bool init_sd = x->sd && !strcmp(x->name,"InitializeSecurityDescriptor");
    if (x->sd && v[0]) {
        u32 *p = (u32 *)v[0];
        if (init_sd || !(p[0] & 0x80000000u)) {
            if (!init_sd) {
                sd[0] = p[0];
                for (int j = 1; j <= 4; ++j) sd[j] = wow_ptr64(p[j]);
            }
            if (init_sd || !strncmp(x->name,"Set",3)) original = p;
            v[0] = (u64)sd;
        }
    }
    keep_proxy = false;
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
    if (handle32 && (i32)r >= 0) *handle32 = wow_ptr32(handle);
    if (io32) { io32[0] = (u32)r; io32[1] = (u32)io[1]; }
    if (original && r) {
        original[0] = (u32)sd[0];
        for (int j = 1; j <= 4; ++j) original[j] = wow_ptr32(sd[j]);
    }
    if (v[0] == (u64)sd && !strcmp(x->name,"GetSecurityDescriptorLength")) r = 20;
    if (wow_errno) *(i32 *)(c->fs + WOW_ERRNO) = *wow_errno;
    if (cs_low && (x->cs == CS_ENTER || (x->cs == CS_TRY && (u32)r))) cs_show(cs_low, (u32 *)(u64)cs_low[0], false);
    else if (cs_low && (x->cs == CS_INIT || x->cs == CS_SPIN)) cs_low[5] = ((u32 *)(u64)cs_low[0])[8];
    if (gone) { u32 *p = (u32 *)(u64)gone, cell = p[0]; memset(p, 0, 24); wow_free((void *)(u64)cell); }
    if (over) { pthread_mutex_lock(&over_mu); over_down(over); pthread_mutex_unlock(&over_mu); }
    if (fwd) lent_sync(fwd, false);
    if (wave) wave_down(wave);
    for (int k = 0; k < drops; k++) free(drop[k]);
    if (x->copy && r >> 32) return copy_down(x, r);
    for (int k = 0; k < arrs; k++) for (u32 j = 0; j < arr[k].n; j++) ((u32 *)(u64)arr[k].at)[j] = wrap(arr[k].t[j], (u32)arr[k].iface);
    // Ô mà engine không ghi thì để nguyên như Windows, đừng coi rác trong đó là đối tượng
    for (int k = 0; k < outs; k++) if (out[k].val != out[k].was || (out[k].iface >= 0 && out[k].was != (u64)(i64)*(i32 *)(u64)out[k].at)) *(u32 *)(u64)out[k].at = out[k].iface >= 0 ? wrap_out(out[k].val, (u32)out[k].iface, *(u32 *)(u64)out[k].at, r) : wow_ptr32(out[k].val);
    for (int k = 0; k < sts; k++) wow_conv(st[k].l, st[k].tmp, (void *)(u64)st[k].at, false);
    if (newfmt) wow_free(newfmt);
    return thunk_done(c, x, r);
}

void wow_native(Cpu *c, u32 k) {
    if (k == RETURN_STUB) { c->stop = 1; return; }
    if (k >> 31) k = door_nat(k);
    if (k >= NATS || !nats[k].name) { c->trap = 0xC0000096; raise(SIGILL); die("HLT tại eip %#lx", (long)c->rip); }
    Nat *x = &nats[k];
    u32 sp = (u32)c->r[RSP], *a = (u32 *)(u64)sp + 1, back = a[-1];
    ApiFn fn = x->fn;
    if (x->slot) { // hàm của đối tượng COM: lấy ở bảng hàm của đối tượng thật
        u64 real = wow_ptr64(a[0]); u32 idx; void *f = NULL;
        if (real != a[0] && wow_is_stub(((u64 **)real)[0][x->slot - 1], &idx)) wow_native_info(idx, &f);
        fn = (ApiFn)f;
    }
    bool audit = opt_on(OPT_API_ERRORS);
    if (!fn && !x->special && audit) api_error(x->dll,x->name,127);
    if (!fn && !x->special) die("chưa có hàm %s, bị gọi từ %#x (chương trình 32 bit)", x->name, back);
    c->native++;
    if (!c->fs) wow_thread(c);
    if (get_err(c) != *(u32 *)(c->fs + 0x34)) set_err(c, *(u32 *)(c->fs + 0x34)); // mã 32 bit có thể tự ghi TEB.LastErrorValue
    atomic_store_explicit(&c->in_api, 1, memory_order_release);
    if (wow_trace) fprintf(stderr, "[%u] %s(%x, %x, %x, %x)\n", self->id, x->name, a[0], a[1], a[2], a[3]);
    u64 v = 0;
    u64 stamp = audit ? api_error_stamp : 0;
    u32 before = audit ? get_err(c) : 0;
    if (audit) api_enter(x->name);
    bool outer = fl_detail() && fl_begin(x->group);
    extern bool dxgi_private32(ApiFn, u32 *, u64 *), d3d11_private32(ApiFn, u32 *, u64 *);
    if (x->vk && fn) v = vk32_call(c, x->vk, a);
    else if (!(x->slot && (dxgi_private32(fn,a,&v) || d3d11_private32(fn,a,&v))) && (!x->special || !x->special->fn(c, a, &v))) {
        if (!fn && audit) api_error(x->dll,x->name,127);
        if (!fn) die("chưa có hàm %s, bị gọi từ %#x (chương trình 32 bit)", x->name, back);
        ApiThunk go = x->quick ? thunk_quick : thunk;
        if (!x->hook) v = go(c, x, fn, a, sp);
        else {
            wow_hook_before(c, x->hook, a);
            if (!wow_hook_instead(c, x->hook, x->name, x->slot - 1, a, &v)) v = go(c, x, fn, a, sp);
            v = wow_hook_after(c, x->hook, a, v);
        }
    }
    keep_proxy = false;
    fl_end(outer);
    if (audit) api_result(x->dll,x->name,v,stamp == api_error_stamp ? before : 0,get_err(c));
    if (wow_trace) fprintf(stderr, "[%u] %s = %lx\n", self->id, x->name, (long)v);
    if (atomic_load_explicit(&over_wait, memory_order_relaxed) > 0) over_sync();
    if (atomic_load_explicit(&wave_wait, memory_order_relaxed) > 0) wave_sync();
    if (__builtin_expect(wow_moved, 0)) wow_moved = false;
    else {
        c->r[RAX] = (u32)v; c->r[RDX] = v >> 32; c->r[RCX] = 0;
        c->r[RSP] = sp + 4 + (x->stdcall_ ? x->bytes : 0u);
        c->rip = back;
    }
    *(u32 *)(c->fs + 0x34) = get_err(c);
    atomic_store(&c->in_api, 0);
    if (atomic_load(&c->poll)) c->stop |= 2;
}

// Tên cửa API 32 bit ở địa chỉ này, NULL nếu đó là mã của chương trình
const char *wow_stub_name(u64 at) {
    if (at < wow_stub_low || at >= wow_stub_high || at < stubs32) return NULL;
    u64 k = (at - stubs32) / STUB32;
    return k < nat_n && nats[k].name ? nats[k].name : NULL;
}

// ======== engine gọi về mã 32 bit ========
// lParam của thông điệp cửa sổ có thể trỏ tới struct có con trỏ bên trong
int wow_message_layout(u32 msg, u64 w, u64 l) {
    switch (msg) {
    case 0x01: case 0x81: return WL_CREATESTRUCT;
    case 0x83: return w ? WL_NCCALC : -1;
    case 0x46: case 0x47: return WL_WINDOWPOS;
    case 0x2b: return WL_DRAWITEM;
    case 0x2c: return WL_MEASUREITEM;
    case 0x2d: return WL_DELETEITEM;
    case 0x39: return WL_COMPAREITEM;
    case 0x4e: { // WM_NOTIFY: phần sau NMHDR tùy mã thông báo
        i32 code = l ? *(i32 *)(l + 16) : 0;
        if (code == -12) return WL_NMCUSTOMDRAW;
        if (code == -150 || code == -151 || code == -177 || code == -178 || code == -105 || code == -106 || code == -175 || code == -176) return WL_NMLVDISP; // kể cả sửa nhãn
        if (code == -403 || code == -404 || code == -452 || code == -453 || code == -410 || code == -411 || code == -459 || code == -460) return WL_NMTVDISP;
        return code <= -100 && code > -200 ? WL_NMLISTVIEW : code <= -400 && code > -500 ? WL_NMTREEVIEW : WL_NMHDR;
    }
    case 0x1005: case 0x1006: case 0x1007: case 0x104b: case 0x104c: case 0x104d: case 0x102b: case 0x102d: case 0x102e: case 0x1073: case 0x1074: return WL_LVITEM;
    case 0x100d: case 0x1053: return WL_LVFIND;
    case 0x1019: case 0x101a: case 0x101b: case 0x105f: case 0x1060: case 0x1061: return WL_LVCOLUMN;
    case 0x1100: case 0x1132: return WL_TVINSERT;
    case 0x110c: case 0x110d: case 0x113e: case 0x113f: return WL_TVITEM;
    case 0x1305: case 0x1306: case 0x1307: case 0x133c: case 0x133d: case 0x133e: return WL_TCITEM;
    case 0x1201: case 0x1203: case 0x1204: case 0x120a: case 0x120b: case 0x120c: return WL_HDITEM;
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
// Móc WH_CBT: lParam là struct nào thì tuỳ mã. Dựng bản 32 bit trên ngăn xếp khách, gọi, rồi chép ngược phần chương trình được sửa.
static bool cbt_call(Cpu *c, u64 fn, const u64 *a, u64 *out) {
    u32 code = (u32)a[0];
    if (!(a[2] >> 32) || (code != 3 && code != 5)) return false; // địa chỉ thấp: một móc 32 bit chuyển tiếp qua CallNextHookEx
    u64 rsp = c->r[RSP];
    u32 at = ((u32)rsp - 128) & ~15u, *low = (u32 *)(u64)at;
    c->r[RSP] = at;
    if (code == 5) { // CBTACTIVATESTRUCT
        const u64 *s = (const u64 *)a[2];
        low[0] = (u32)s[0]; low[1] = wow_ptr32(s[1]);
        *out = wow_call(c, fn, 3, (u64[]){ code, a[1], at });
    } else {         // CBT_CREATEWND
        u64 *s = (u64 *)a[2];
        const WowLayout *l = &wow_layouts[wow_named[WL_CREATESTRUCT]];
        low[0] = at + 16; low[1] = wow_ptr32(s[1]);
        wow_conv(l, (void *)s[0], low + 4, false);
        *out = wow_call(c, fn, 3, (u64[]){ code, a[1], at });
        wow_conv(l, (void *)s[0], low + 4, true);
        s[1] = wow_ptr64(low[1]);
    }
    c->r[RSP] = rsp;
    return true;
}
u64 wow_call(Cpu *c, u64 fn, int n, const u64 *a) {
    u64 done;
    if (n == 3 && !(fn >> 32) && cb_sig((u32)fn) == WOW_CBT && cbt_call(c, fn, a, &done)) return done;
    CallFrame f; const char *sig = NULL; bool rev = false;
    u32 idx = 0;
    if (rev_fn && fn - rev_fn < wow_iface_count * (u64)SLOTS) { // hàm của một đối tượng do chương trình 32 bit viết
        rev = true; u32 k = (u32)(fn - rev_fn); const Rev *o = (const Rev *)a[0];
        sig = method_sig(k / SLOTS, (int)(k % SLOTS)); fn = ((u32 *)(u64)*(u32 *)(u64)o->at)[k % SLOTS];
        if (sig[0] == '?') die("chưa biết chữ ký hàm %u của %s", k % SLOTS, wow_ifaces[k / SLOTS].name);
    }
    else if ((fn < wow_stub_low || fn >= wow_stub_high) && (fn >> 31 || (wow_is_stub(fn, &idx) && !(idx >> 31)))) return wow_engine_at(c, fn, n, a); // engine tự gọi một hàm của chính nó
    else sig = cb_find((u32)fn);
    if (!c->fs) wow_thread(c);
    f.prev = self->frames; f.rsp = c->r[RSP];
    u64 r[16], rip = c->rip;
    u32 in_api = atomic_load_explicit(&c->in_api, memory_order_relaxed), sp = (u32)(c->r[RSP] - 32) & ~15u, ftop = c->ftop, ftag = c->ftag;
    memcpy(r, c->r, sizeof(r));
    enum { LEND = 1200 }; // DIDEVICEINSTANCEW là 1100 byte
    Lent ln[6], *was = lent; int lends = 0; u8 before[6][LEND]; const WowLayout *lay[6]; bool back[6]; u32 lenb[6];
    struct { u32 at; u64 *real; int iface; } cell[8]; int cells = 0;
    u32 v[32]; int nv = 0; const char *s = sig ? sig_args(sig) : NULL;
    if (n > 16) die("callback có quá nhiều tham số");
    for (int k = 0; s ? *s && *s != '@' : k < n; k++, s = s ? s + 1 : NULL) {
        u64 x = k < n ? a[k] : 0; char ch = s ? *s : 0; const WowLayout *l = NULL; bool both = true;
        if (nv > 29) die("callback có quá nhiều tham số");
        if (ch == 'q' || ch == 'd') { memcpy(&v[nv], &x, 8); nv += 2; continue; }
        if (ch == 'i' || ch == 'f') { v[nv++] = (u32)x; continue; }
        if (ch == 'U') { v[nv++] = wrap(x, (u32)(digit(s[1]) * 62 + digit(s[2]))); s += 2; continue; }
        if (ch == 'P' || ch == 'I' || ch == 'J') { // ô 8 byte của engine: đưa một ô 4 byte rồi chép ngược
            int fi = -1;
            if (ch == 'I') { fi = digit(s[1]) * 62 + digit(s[2]); s += 2; } else if (ch == 'J') { fi = iface_of((const Guid *)a[digit(s[1])]); if (fi < 0) fi = iface_unknown(); s++; }
            if (!x || cells == 8) { v[nv++] = 0; continue; }
            sp -= 16; *(u32 *)(u64)sp = fi >= 0 ? 0 : wow_ptr32(*(u64 *)x);
            cell[cells].at = sp; cell[cells].real = (u64 *)x; cell[cells++].iface = fi; v[nv++] = sp;
            continue;
        }
        if (ch == 'S' || ch == 'T') { l = &wow_layouts[digit(s[1]) * 62 + digit(s[2])]; both = ch == 'S'; s += 2; }
        else if (ch && ch != 'p' && ch != 'Y' && ch != 'D' && ch != 'm' && ch != 'M') die("callback có kiểu tham số '%c' chưa đổi được", ch);
        if (!x || lends == 6 || (!l && (!(x >> 32) || (i64)x == (i32)x || (x - (u64)crt_iob < IOB * 48) || (revs && x - (u64)revs < REVS * sizeof(Rev))))) { v[nv++] = wow_ptr32(x); continue; }
        // Con trỏ tới bộ nhớ của engine: cho mượn một bản chép trên ngăn xếp 32 bit
        if (!sig) { int m = n == 4 && k == 3 ? wow_message_layout((u32)a[1], a[2], (u32)a[1] == 0x4e ? x : 0) : -1; l = m >= 0 && wow_named[m] >= 0 ? &wow_layouts[wow_named[m]] : NULL; }
        u32 size = l ? l->size32 : LEND;
        u32 at = (sp - size) & ~15u;
        if (l) { wow_conv(l, (void *)x, (void *)(u64)at, false); lenb[lends] = 0; }
        else {
            lenb[lends] = peek(before[lends], x, size);
            if (!lenb[lends]) { v[nv++] = wow_ptr32(x); continue; } // không phải con trỏ: chỉ là một số 64 bit
            memcpy((void *)(u64)at, before[lends], lenb[lends]);
        }
        sp = at; lay[lends] = l; back[lends] = both;
        ln[lends] = (Lent){ lent, at, size, x, l, before[lends], lenb[lends] }; lent = &ln[lends++];
        v[nv++] = at;
    }
    sp = (sp - 4 * (u32)nv) & ~15u;
    for (int k = 0; k < nv; k++) ((u32 *)(u64)sp)[k] = v[k];
    sp -= 4;
    *(u32 *)(u64)sp = stubs32 + RETURN_STUB * STUB32;
    c->r[RSP] = sp; c->rip = fn; c->r[RBP] = (u32)c->r[RBP]; c->df = 0;
    self->frames = &f;
    frame_run(&f.jb, c);
    self->frames = f.prev;
    u64 out = (u32)c->r[RAX] | c->r[RDX] << 32;
    keep_proxy = !rev;
    for (int k = lends; k--;) {
        void *low = (void *)(u64)ln[k].at;
        if (lay[k]) { if (back[k]) wow_conv(lay[k], (void *)ln[k].real, low, true); }
        else if (memcmp(before[k], low, lenb[k])) for (u32 b = 0; b < lenb[k]; b++) if (((u8 *)low)[b] != before[k][b]) ((u8 *)ln[k].real)[b] = ((u8 *)low)[b];
    }
    keep_proxy = false; lent = was;
    for (int k = 0; k < cells; k++) { u32 w = *(u32 *)(u64)cell[k].at; *cell[k].real = cell[k].iface >= 0 ? wow_obj64(w, (u32)cell[k].iface) : wow_ptr64(w); }
    memcpy(c->r, r, sizeof(r));
    c->rip = rip; c->ftop = ftop; c->ftag = ftag;
    c->native++;
    atomic_store_explicit(&c->in_api, in_api, memory_order_release);
    if (sig) switch (sig[1]) { case 'q': return out; case 'i': return (u32)out; case 'p': return wow_ptr64((u32)out); case 'I': return wow_obj64((u32)out, (u32)(digit(sig[2]) * 62 + digit(sig[3]))); }
    return (u64)(i64)(i32)out; // LRESULT có dấu
}
u64 wow_call_words(Cpu *c, u32 fn, int n, const u32 *v, bool thisc, double *st0) {
    if (!c->fs) wow_thread(c);
    CallFrame f; f.prev = self->frames; f.rsp = c->r[RSP]; u64 r[16]; const u64 rip = c->rip; const u32 in_api = atomic_load_explicit(&c->in_api, memory_order_relaxed), ftop = c->ftop, ftag = c->ftag; memcpy(r, c->r, sizeof r);
    if (thisc && n) { c->r[RCX] = *v++; n--; }
    u32 sp = ((u32)(c->r[RSP] - 32) - 4 * (u32)n) & ~15u; for (int k = 0; k < n; k++) ((u32 *)(u64)sp)[k] = v[k];
    sp -= 4; *(u32 *)(u64)sp = stubs32 + RETURN_STUB * STUB32;
    c->r[RSP] = sp; c->rip = fn; c->r[RBP] = (u32)c->r[RBP]; c->df = 0; self->frames = &f; frame_run(&f.jb, c); self->frames = f.prev;
    const u64 out = (u32)c->r[RAX] | c->r[RDX] << 32; if (st0) *st0 = (double)c->st[c->ftop & 7];
    memcpy(c->r, r, sizeof r); c->rip = rip; c->ftop = ftop; c->ftag = ftag; c->native++; atomic_store_explicit(&c->in_api, in_api, memory_order_release);
    return out;
}
