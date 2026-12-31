// Bộ nạp PE32 (i386): EXE và DLL 32 bit, PEB32, TEB32, TLS.
#include "nt_wow.h"
#include "nt_winver.h"
#include "nt_ldr.h"
extern bool path_host_read(const char *, char *, size_t);
#include "nt_thieu.h"
#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include "pe_input.h"
#include "pe_loader_args.h"

Mod32 *wow_modules;
// These images are never part of the executable loader list. No imports,
// TLS slots or DLL entry points are processed for resource-only loads.
static Mod32 *resource_images;

Mod32 *wow_resource_handle(u32 handle) {
    if (handle & 3u) {
        for (Mod32 *m = resource_images; m; m = m->next)
            if ((m->base | m->resource_tag) == handle) return m;
        return NULL;
    }
    return wow_module_at(handle);
}
bool wow_res_view(u64 h, u64 *base, u64 *size);
bool wow_res_view(u64 h, u64 *base, u64 *size) {
    Mod32 *m = !h ? wow_modules : h >> 31 ? NULL : wow_resource_handle((u32)h);
    if (!m || (h & ~3ull && (h & ~3ull) != m->base)) return false;
    *base = m->base; *size = m->size;
    return true;
}
u32 wow_peb;
extern bool wow_trace;
static pthread_mutex_t load_mu;
static u32 missing;
static u32 r32(const void *p) { u32 v; memcpy(&v, p, 4); return v; }
static u16 r16(const void *p) { u16 v; memcpy(&v, p, 2); return v; }
static void w16(void *p, u16 v) { memcpy(p, &v, 2); }
static void w32(void *p, u32 v) { memcpy(p, &v, 4); }
static u8 *rva(const Mod32 *m, u32 at, u32 n) { return at < m->size && n <= m->size - at ? (u8 *)(u64)m->base + at : NULL; }
static const char *text(const Mod32 *m, u32 at) { const char *s = (const char *)rva(m, at, 1); u32 left = s ? m->size - at : 0; return s && memchr(s, 0, left < 4096 ? left : 4096) ? s : NULL; }
static const u8 *dir(const Mod32 *m, int k, u32 *size) { // thư mục dữ liệu thứ k của PE32
    *size = 0;
    const u8 *pe = rva(m,r32((u8 *)(u64)m->base + 0x3c),0xf8);
    if (!pe || (u32)k >= r32(pe + 0x74)) return NULL;
    u32 at = r32(pe + 0x78 + 8 * k);
    *size = r32(pe + 0x7c + 8 * k);
    return at && *size ? rva(m, at, *size) : NULL;
}
Mod32 *wow_module_at(u32 at) { for (Mod32 *m = wow_modules; m; m = m->next) if (at - m->base < m->size) return m; return NULL; }
int wow_views(ModView *out, int max);
bool wow_view_at(u64 at, ModView *out);
static void view32(const Mod32 *m, ModView *v) {
    *v = (ModView){ m->base, m->size, m->entry, r32((u8 *)(u64)m->base + r32((u8 *)(u64)m->base + 0x3c) + 8), m->seq, m->exe || m->pinned ? 0xffff : (u32)m->refs, false, m->exe, "", "" };
    memcpy(v->name, m->name, sizeof v->name); memcpy(v->path, m->path, sizeof v->path);
}
int wow_views(ModView *out, int max) { int n = 0; for (Mod32 *m = wow_modules; m && (!out || n < max); m = m->next, n++) if (out) view32(m, &out[n]); return n; }
bool wow_view_at(u64 at, ModView *out) { Mod32 *m = at >> 32 ? NULL : wow_module_at((u32)at); if (m) view32(m, out); return m != NULL; }
bool wow_file_mapped(dev_t dev, ino_t ino);
bool wow_file_mapped(dev_t dev, ino_t ino) {
    for (Mod32 *m = wow_modules; m; m = m->next) if (m->ino == ino && m->dev == dev) return true;
    for (Mod32 *m = resource_images; m; m = m->next) if (m->ino == ino && m->dev == dev) return true;
    return false;
}

// ======== danh sách module trong PEB32 ========
// LDR_DATA_TABLE_ENTRY của i386, kèm LDR_DDAG_NODE ở 0xa8. Chương trình và phần mềm bảo vệ đi thẳng vào đây.
typedef struct Entry32 { struct Entry32 *next; u32 base; u8 *at; } Entry32;
static Entry32 *entries32;
static u8 *ldr32; static u32 heads32;          // PEB_LDR_DATA; 32 đầu danh sách băm theo tên
static bool running;                          // EXE đã bắt đầu chạy: từ đây mọi DLL là nạp động
static void link32(u32 head, u32 at) { u32 *h = (u32 *)(u64)head, *e = (u32 *)(u64)at, last = h[1]; e[0] = head; e[1] = last; h[1] = at; *(u32 *)(u64)last = at; }
static void unlink32(u8 *p) { u32 *e = (u32 *)(void *)p; if (e[0]) { *(u32 *)(u64)e[1] = e[0]; ((u32 *)(u64)e[0])[1] = e[1]; e[0] = e[1] = 0; } }
static void uni32(u8 *at, const char *text, size_t room) { // UNICODE_STRING 8 byte; room: số chữ tối thiểu của vùng đệm
    size_t n = a2w(text, -1, NULL, 0), cap = n + 1 > room ? n + 1 : room;
    u16 *w = wow_calloc(cap, 2);
    if (!w) die("hết bộ nhớ thấp");
    a2w(text, -1, w, n + 1);
    w16(at, (u16)(2 * n)); w16(at + 2, (u16)(2 * cap)); w32(at + 4, (u32)(u64)w);
}
static u8 *entry32(u32 base) { for (Entry32 *e = entries32; e; e = e->next) if (e->base == base) return e->at; return NULL; }
static void entry_init(u32 base) { // vào danh sách khởi tạo lúc DllMain được gọi
    u8 *e = entry32(base);
    if (!e || r32(e + 0x10)) return;
    link32((u32)(u64)ldr32 + 0x1c, (u32)(u64)e + 0x10);
    w32(e + 0x34, r32(e + 0x34) | 0x80000);
}
static void entry_add(u32 base, u32 size, u32 entry, const char *path, u32 stamp, bool tls) {
    if (!ldr32) {
        ldr32 = wow_calloc(1, 0x40); u32 *h = wow_calloc(64, 4);
        if (!ldr32 || !h) die("hết bộ nhớ thấp");
        w32(ldr32, 0x30); ldr32[4] = 1;
        for (int k = 0; k < 3; k++) { u32 at = (u32)(u64)ldr32 + 0xc + 8 * (u32)k; w32(ldr32 + 0xc + 8 * k, at); w32(ldr32 + 0x10 + 8 * k, at); }
        heads32 = (u32)(u64)h;
        for (u32 k = 0; k < 32; k++) h[2 * k] = h[2 * k + 1] = heads32 + 8 * k;
    }
    u8 *e = wow_calloc(1, 0xa8 + 0x30); Entry32 *q = malloc(sizeof *q);
    if (!e || !q) die("hết bộ nhớ thấp");
    u32 at = (u32)(u64)e;
    *q = (Entry32){ entries32, base, e }; entries32 = q;
    link32((u32)(u64)ldr32 + 0xc, at); link32((u32)(u64)ldr32 + 0x14, at + 8);
    w32(e + 0x18, base); w32(e + 0x1c, entry); w32(e + 0x20, size);
    uni32(e + 0x24, path, 0);
    const char *tail = strrchr(path, '\\'); tail = tail ? tail + 1 : path;
    u32 skip = 2 * (u32)a2w(path, tail - path, NULL, 0);
    w16(e + 0x2c, (u16)(r16(e + 0x24) - skip)); w16(e + 0x2e, (u16)(r16(e + 0x26) - skip)); w32(e + 0x30, r32(e + 0x28) + skip);
    w32(e + 0x34, 0x22cc); w16(e + 0x38, running ? 6 : 0xffff); w16(e + 0x3a, tls ? 0xffff : 0);
    u32 hash = 0; for (const u16 *w = (u16 *)(u64)r32(e + 0x30); *w; w++) hash = hash * 65599 + upper16(*w);
    link32(heads32 + 8 * (hash & 31), at + 0x3c);
    w32(e + 0x44, stamp); w32(e + 0x50, at + 0xa8); w32(e + 0x80, base); w32(e + 0x90, hash); w32(e + 0x94, running ? 4 : 0); w32(e + 0x9c, 1);
    u8 *node = e + 0xa8;
    w32(node, at + 0x54); w32(node + 4, at + 0x54); w32(e + 0x54, at + 0xa8); w32(e + 0x58, at + 0xa8);
    w32(node + 0xc, running ? 1 : ~0u); w32(node + 0x20, 9);
}
void wow_ldr_add(const Module *m);
void wow_ldr_add(const Module *m) { // DLL tích hợp, pe.c gọi
    const u8 *b = (const u8 *)m->base;
    entry_add((u32)m->base, (u32)m->size, (u32)m->entry, m->path, r32(b + r32(b + 0x3c) + 8), false);
    static u32 kernel32;
    if (!strcmp(m->name, "kernel32.dll")) { kernel32 = (u32)m->base; return; } // khởi tạo sau kernelbase, như Windows
    entry_init((u32)m->base);
    if (!strcmp(m->name, "kernelbase.dll") && kernel32) entry_init(kernel32);
}
void wow_ldr_del(u32 base);
void wow_ldr_del(u32 base) {
    for (Entry32 **q = &entries32; *q; q = &(*q)->next) if ((*q)->base == base) {
        Entry32 *x = *q; u8 *e = x->at; *q = x->next;
        unlink32(e); unlink32(e + 8); unlink32(e + 0x10); unlink32(e + 0x3c);
        wow_free((void *)(u64)r32(e + 0x28)); wow_free(e); free(x);
        return;
    }
}
void wow_dll_notice(u64 fn, u64 ctx, u32 reason, const Module *m);
void wow_dll_notice(u64 fn, u64 ctx, u32 reason, const Module *m) { // LDR_DLL_NOTIFICATION_DATA của i386
    u8 *e = entry32((u32)m->base); u32 *d = e ? wow_calloc(5, 4) : NULL;
    if (!d) return;
    d[1] = (u32)(u64)e + 0x24; d[2] = (u32)(u64)e + 0x2c; d[3] = (u32)m->base; d[4] = (u32)m->size;
    wow_call(&self->cpu, fn, 3, (u64[]){ reason, (u64)d, ctx });
    wow_free(d);
}
static void notice32(const Mod32 *m, u32 reason) { Module v = { .base = m->base, .size = m->size }; pe_notice(&v, reason); }

static void bare_name(const char *s, char *out, size_t cap) {
    const char *b = s;
    for (const char *p = s; *p; p++) if (*p == '\\' || *p == '/') b = p + 1;
    size_t n = 0; for (; b[n] && n + 5 < cap; n++) out[n] = (char)(b[n] >= 'A' && b[n] <= 'Z' ? b[n] + 32 : b[n]);
    out[n] = 0;
    if (n && out[n-1] == '.') {
        while (n && out[n-1] == '.') out[--n] = 0;
    } else if (!strchr(out, '.')) strcpy(out + n, ".dll");
}
Mod32 *wow_module_named(const char *name) {
    char b[64]; bare_name(name, b, sizeof b);
    if (strpbrk(name, "\\/:")) {
        char full[4096];
        if (!path_full(name, full, sizeof full)) return NULL;
        const char *tail = strrchr(full, '\\');
        if (!strchr(tail ? tail : full, '.')) {
            if (strlen(full) > sizeof full - sizeof ".dll") return NULL;
            strcat(full, ".dll");
        }
        for (Mod32 *m = wow_modules; m; m = m->next)
            if (!strcasecmp(m->path, full)) return m;
        return NULL;
    }
    for (Mod32 *m = wow_modules; m; m = m->next) if (!strcmp(m->name, b)) return m;
    // vgcpp140 là tên riêng của ảnh nhúng, tránh khởi tạo STL lần hai.
    if (!strcmp(b, "vgcpp140.dll")) {
        for (Mod32 *m = wow_modules; m; m = m->next)
            if (m->embedded && !strcmp(m->name, "msvcp140.dll")) return m;
    }
    return NULL;
}

// GetModuleHandleEx acquires its reference before FreeLibrary can unload it.
u32 wow_module_query(const char *name, u32 address, u32 flags) {
    pthread_mutex_lock(&load_mu);
    Mod32 *m = (flags & 4) ? wow_module_at(address) : name ? wow_module_named(name) : wow_modules;
    u32 result = m ? m->base : 0;
    if (m && !m->exe && !(flags & 2)) {
        if (flags & 1) m->pinned = true;
        else if (!m->pinned) ++m->refs;
    }
    pthread_mutex_unlock(&load_mu);
    return result;
}

static void dep_add(Mod32 *m, u32 base) {
    u32 *more = realloc(m->deps, ((size_t)m->dep_n + 1) * sizeof *more);
    if (!more) die("hết bộ nhớ");
    m->deps = more; m->deps[m->dep_n++] = base;
}
static u32 proc_in(Mod32 *m, const char *name, u32 ordinal, int depth) {
    u32 size; const u8 *e = dir(m, 0, &size);
    if (!e || size < 40 || depth > 8) return 0;
    u32 first = r32(e + 16), count = r32(e + 20), names = r32(e + 24), k = ~0u;
    if (count > m->size / 4 || names > m->size / 4) return 0;
    const u8 *fn = rva(m, r32(e + 28), 4 * count), *nm = rva(m, r32(e + 32), 4 * names), *od = rva(m, r32(e + 36), 2 * names);
    if (!fn) return 0;
    if (name) { for (u32 i = 0; nm && od && i < names; i++) { const char *s = text(m, r32(nm + 4 * i)); if (s && !strcmp(s, name)) { k = r16(od + 2 * i); break; } } }
    else k = ordinal - first;
    if (k >= count) return 0;
    u32 at = r32(fn + 4 * k), e_at = (u32)((u64)e - m->base);
    if (!at || at >= m->size) return 0;
    if (at - e_at < size) { // chuyển tiếp "DLL.Ham"
        const char *f = text(m, at), *dot = f ? strrchr(f, '.') : NULL; char dll[64]; u32 err;
        if (!dot || dot - f > 58) return 0;
        snprintf(dll, sizeof dll, "%.*s", (int)(dot - f), f);
        u32 h = wow_module_named(dll) ? wow_module_named(dll)->base : 0;
        if (!h) { // nạp vì chuyển tiếp: thành phụ thuộc của DLL này, gỡ cùng nó
            if (!(h = wow_library(dll, &err))) return 0;
            dep_add(m, h);
        }
        const char *symbol = dot[1] == '#' ? NULL : dot + 1;
        u32 number = symbol ? 0 : (u32)strtoul(dot + 2,NULL,10);
        for (Mod32 *o = wow_modules; o; o = o->next)
            if (o->base == h) return proc_in(o,symbol,number,depth+1);
        return wow_proc(h,symbol,number);
    }
    return m->base + at;
}
// DLL tích hợp: bản 64 bit của engine, mỗi hàm được bọc thêm một cửa 32 bit
extern const char *builtin_export_name(Module *, u32);
static u32 builtin_proc(Module *m, const char *name, u32 ordinal) {
    if (!name && m->builtin) {
        name = builtin_export_name(m, ordinal);
        if (!name) return 0;
    }
    if (name && (!strcmp(m->name, "msvcrt.dll") || !strncmp(m->name, "ucrt", 4) || !strncmp(m->name, "msvcr", 5) || !strncmp(m->name, "api-ms-win-crt", 14))) {
        u32 d = wow_data(name);
        if (d) return d;
    }
    // Unwind theo bảng chỉ có trên x64: ntdll 32 bit không xuất các hàm này, và chương trình dò chúng để biết mình đang ở đâu
    static const char *const only64[] = { "RtlLookupFunctionEntry", "RtlVirtualUnwind", "RtlAddFunctionTable", "RtlDeleteFunctionTable", "RtlInstallFunctionTableCallback", "RtlAddGrowableFunctionTable", "RtlGrowFunctionTable", "RtlDeleteGrowableFunctionTable", "RtlUnwindEx", "__C_specific_handler" };
    if (name && (name[0] == 'R' || name[0] == '_')) for (size_t k = 0; k < sizeof only64 / sizeof *only64; k++) if (!strcmp(only64[k], name)) return 0;
    u64 at = module_proc(m, name, ordinal);
    char num[24]; u32 idx; bool stub = at && wow_is_stub(at, &idx);
    if (!name) { snprintf(num, sizeof num, "#%u", ordinal); name = num; }
    const char *key = strstr(m->name, "crt") ? "crt" : m->name;
    // Hàm chỉ có ở lớp 32 bit thì DLL nào hỏi cũng trả. Tên mà kernel32 hay user32 xuất thì DLL không xuất nó trả NULL như Windows:
    // .NET dò GetProcAddress(ntdll, "FreeLibrary") trước khi hỏi kernel32
    bool elsewhere = !at && (api_address("kernel32", name) || api_address("user32", name));
    if (!stub && !elsewhere) for (const WowSpecial *s = wow_specials; s->name; s++) if (!strcmp(s->name, name)) return wow_stub_named(key, name, 0);
    if (at && !stub) return at >> 31 ? 0 : (u32)at; // biến do DLL xuất ra
    u32 door = at ? wow_door_of(at) : 0;
    return door ? door : at ? wow_stub_named(key, name, at) : 0;
}
u32 wow_proc(u32 h, const char *name, u32 ordinal) {
    for (Mod32 *m = wow_modules; m; m = m->next) if (m->base == h) return proc_in(m, name, ordinal, 0);
    Module *b = module_at(h);
    return b && b->base == h ? builtin_proc(b, name, ordinal) : 0;
}

static u32 attach_dll(Mod32 *m, u32 reason, bool fixed) { // TLS callback rồi DllMain. fixed: nạp cùng EXE, hoặc tiến trình đang thoát
    Cpu *c = &self->cpu; u64 a[3] = { m->base, reason, fixed && reason < 2 };
    if (m->tls_dir) {
        u32 cb = r32((u8 *)(u64)m->tls_dir + 12);
        for (; cb; cb += 4) {
            const u8 *p = rva(m,cb-m->base,4);
            if (!p) return 0;
            u32 fn = r32(p);
            if (!fn) break;
            if (!wow_module_at(fn)) return 0;
            wow_call(c,fn,3,a);
        }
    }
    return m->exe || !m->entry || (m->quiet && reason >= 2) ? 1 : (u32)wow_call(c, m->entry, 3, a);
}
// TEB32 của mọi luồng: DLL nạp muộn phải có khối TLS ở cả những luồng đang sống
typedef struct Teb32 { struct Teb32 *next; u32 at; } Teb32;
static Teb32 *tebs; static pthread_mutex_t teb_mu = PTHREAD_MUTEX_INITIALIZER;
enum { TLS_SLOTS = 256 };
static void tls_drop(u32 v) { if (v) wow_free((void *)(u64)((u32 *)(u64)v)[-1]); } // ngay trước khối là con trỏ của vùng đã cấp
// Khối TLS của một module cho luồng có TEB này
static void tls_give(u32 teb, Mod32 *m) {
    if (!m->tls_dir || !teb) return;
    u32 *vec = (u32 *)(u64)*(u32 *)(u64)(teb + 0x2c); const u8 *d = (u8 *)(u64)m->tls_dir;
    if (m->tls_index >= TLS_SLOTS || vec[m->tls_index]) return;
    u32 from = r32(d), n = r32(d + 4) - from, zero = r32(d + 16), align = 1u << ((r32(d + 20) >> 20 & 15) ? (r32(d + 20) >> 20 & 15) - 1 : 4);
    if (align < 16) align = 16;
    u32 raw = (u32)(u64)wow_calloc(1, (size_t)n + zero + align + 16);
    if (!raw) die("hết bộ nhớ thấp");
    u32 b = (raw + 4 + align - 1) & ~(align - 1);
    ((u32 *)(u64)b)[-1] = raw;
    if (n) memcpy((void *)(u64)b, (void *)(u64)from, n);
    __atomic_store_n(&vec[m->tls_index], b, __ATOMIC_RELEASE);
}
static void tls_give_all(Mod32 *m) { pthread_mutex_lock(&teb_mu); for (Teb32 *t = tebs; t; t = t->next) tls_give(t->at, m); pthread_mutex_unlock(&teb_mu); }
static void tls_take_all(Mod32 *m) {
    if (!m->tls_dir || m->tls_index >= TLS_SLOTS) return;
    pthread_mutex_lock(&teb_mu);
    for (Teb32 *t = tebs; t; t = t->next) { u32 *vec = (u32 *)(u64)*(u32 *)(u64)(t->at + 0x2c); tls_drop(__atomic_exchange_n(&vec[m->tls_index], 0, __ATOMIC_ACQ_REL)); }
    pthread_mutex_unlock(&teb_mu);
}
// TlsAlloc của mã 32 bit: 64 ô đầu nằm ngay trong TEB32 để mã dịch thẳng fs:[e10h + 4i] cũng đúng
bool wow_tls_slot(u32 slot, bool all, u32 **at);
bool wow_tls_slot(u32 slot, bool all, u32 **at) { // all: xóa ô ở mọi luồng
    if (slot >= 64) return false;
    if (!all) { *at = (u32 *)(self->cpu.fs + 0xe10 + 4 * slot); return true; }
    pthread_mutex_lock(&teb_mu);
    for (Teb32 *t = tebs; t; t = t->next) *(u32 *)(u64)(t->at + 0xe10 + 4 * slot) = 0;
    pthread_mutex_unlock(&teb_mu);
    return true;
}
static void teb_free(void *p) {
    pthread_mutex_lock(&teb_mu);
    for (Teb32 **q = &tebs; *q; q = &(*q)->next) if ((*q)->at == (u32)(u64)p) { Teb32 *x = *q; *q = x->next; free(x); break; }
    pthread_mutex_unlock(&teb_mu);
    u32 *t = p, *vec = (u32 *)(u64)t[0x2c / 4];
    for (int k = 0; k < TLS_SLOTS; k++) tls_drop(vec[k]);
    wow_free(vec); wow_free(t);
}
static pthread_key_t teb_key;
// CreateThread may return before the new pthread runs. Only prepare the
// public TEB here. TLS and DLL callbacks belong to the owning thread.
bool wow_prepare_teb(Thread *owner) {
    u8 *t = wow_calloc(1, 0x1000 + 16); u32 *vec = wow_calloc(TLS_SLOTS, 4); Teb32 *link = malloc(sizeof *link);
    if (!t || !vec || !link) { wow_free(t); wow_free(vec); free(link); return false; }
    u32 at = (u32)(u64)t;
    #define T(o) (*(u32 *)(t + (o)))
    u64 limit; memcpy(&limit, (void *)(owner->teb + TEB_STACKLIMIT), 8);
    T(0) = ~0u; T(4) = (u32)owner->stack_high; T(8) = (u32)limit; T(0x18) = at; T(0xe0c) = (u32)owner->stack_low;
    T(0x20) = *(u32 *)(owner->teb + TEB_PID); T(0x24) = owner->id; T(0x2c) = (u32)(u64)vec; T(0x30) = wow_peb; T(0xc0) = 0;
    #undef T
    owner->cpu.fs = at;
    link->at = at;
    pthread_mutex_lock(&teb_mu); link->next = tebs; tebs = link; pthread_mutex_unlock(&teb_mu);
    return true;
}
// A child cancelled before DLL attach, or a failed pthread_create, has
// no key destructor. Release only TEBs not yet adopted by the child.
void wow_release_teb(Cpu *c) {
    if (c->fs && (self != c->thread || !pthread_getspecific(teb_key))) {
        teb_free((void *)c->fs);
        c->fs = 0;
    }
}
static void bind_teb(Cpu *c) {
    if (!c->fs) {
        if (!self->cpu.fs && !wow_prepare_teb(self)) die("hết bộ nhớ thấp");
        if (c != &self->cpu) c->fs = self->cpu.fs;
    }
    c->r[RSP] &= ~15ull;
    if (pthread_setspecific(teb_key, (void *)c->fs)) die("cannot bind TEB32");
}
// The loader mutex is recursive. Do not hold it across guest thread callbacks.
void wow_thread(Cpu *c) {
    bind_teb(c);
    pthread_mutex_lock(&load_mu);
    for (Mod32 *m = wow_modules; m; m = m->next) tls_give((u32)c->fs, m);
    pthread_mutex_unlock(&load_mu);
}
// DLL phụ thuộc trước, rồi tới nó. false: có DllMain từ chối
static bool start32(Mod32 *m, bool fixed) {
    if (m->started || m->unresolved) return true;
    m->started = true; // đặt trước: hai DLL có thể cần lẫn nhau
    for (int k = 0; k < m->dep_n; k++) { Mod32 *x = wow_module_at(m->deps[k]); if (x && !start32(x, fixed)) { m->started = false; return false; } }
    static u32 order; m->order = ++order;
    if (!m->exe) entry_init(m->base);
    if (attach_dll(m, 1, fixed)) return true;
    fprintf(stderr, "vigil: DllMain của %s trả về 0\n", m->name);
    attach_dll(m, 0, fixed);
    m->started = false;
    return false;
}
static bool start_rest(Mod32 *skip, bool fixed) { // DLL còn chờ: được nạp vì hàm chuyển tiếp
    for (Mod32 *m = wow_modules; m; m = m->next) if (m != skip && !m->exe && !start32(m, fixed)) return false;
    return true;
}
static void peb_ready(void);
static int by_order(const void *a, const void *b) { u32 x = (*(Mod32 *const *)a)->order, y = (*(Mod32 *const *)b)->order; return x < y ? -1 : x > y; }
extern void wow_attach(Thread *t, u32 reason);
void wow_attach(Thread *t, u32 reason) { // pe.c gọi thay cho modules_attach: 1 mở tiến trình, 2 mở luồng, 3 đóng luồng, 0 đóng tiến trình
    if (!pthread_getspecific(teb_key)) bind_teb(&t->cpu);
    Mod32 *list[256]; int n = 0;
    pthread_mutex_lock(&load_mu);
    // Populate TLS from the same module list that supplies attach callbacks.
    for (Mod32 *m = wow_modules; m; m = m->next) {
        if (m->unresolved) continue;
        if (reason == 1 || reason == 2) tls_give((u32)t->cpu.fs, m);
        if (n < 256 && m->started) list[n++] = m;
    }
    pthread_mutex_unlock(&load_mu);
    if (reason == 1) { // DLL trước, EXE sau cùng
        peb_ready();
        if (!start_rest(NULL, true)) process_exit(0xC0000142);
        running = true;
        start32(wow_modules, true);
        return;
    }
    qsort(list, (size_t)n, sizeof *list, by_order);
    for (int k = 0; k < n; k++) attach_dll(list[reason == 2 ? k : n - 1 - k], reason, true);
}

static Mod32 *image32(const char *host, u32 *err, PeInput *src, u8 resource_tag, bool no_resolve);
static Mod32 *map32(const char *host, u32 *err, const u8 *data, size_t bytes, u8 resource_tag, bool no_resolve) {
    int fd = -1;
    if (!data) {
        fd = open(host, O_RDONLY | O_CLOEXEC);
        if (fd < 0) { *err = 126; return NULL; }
        struct stat st;
        if (fstat(fd, &st) || st.st_size < 0x200 || st.st_size > 0x70000000) {
            close(fd); *err = 193; return NULL;
        }
        bytes = (size_t)st.st_size;
    }
    PeInput src;
    *err = pe_in_begin(&src, fd, data, bytes, true);
    Mod32 *m = NULL;
    if (!*err) {
        m = image32(host, err, &src, resource_tag, no_resolve);
        pe_in_end(&src, m != NULL);
    }
    struct stat seen;
    if (m && fd >= 0 && !fstat(fd, &seen)) { m->dev = seen.st_dev; m->ino = seen.st_ino; }
    if (fd >= 0) close(fd);
    return m;
}
static bool tls_users[TLS_SLOTS];
static Mod32 *image32(const char *host, u32 *err, PeInput *src, u8 resource_tag, bool no_resolve) {
    *err = 193;
    const u8 *nt = src->nt;
    u32 pe = src->offset, want = r32(nt + 0x34), size = r32(nt + 0x50), head = r32(nt + 0x54);
    u32 ns = r16(nt + 6), so = 24 + r16(nt + 20);
    if (!size || size > 0x60000000 || head > src->length || head > size ||
        (u64)pe + src->header > head || r32(nt + 0x28) >= size) return NULL;
    // Kiểm thư mục trước khi cấp vùng và nạp các DLL phụ thuộc.
    u32 dirs = r32(nt + 0x74);
    if (dirs > (r16(nt + 20) - 96u) / 8) return NULL;
    for (u32 k = 0; k < dirs && k < 16; ++k) {
        u32 at = r32(nt + 0x78 + 8*k), bytes = r32(nt + 0x7c + 8*k);
        if (k == 4 || (!at && !bytes)) continue;
        if (!at || at >= size || bytes > size-at || (k == 1 && bytes < 20) ||
            (k == 9 && bytes < 24)) return NULL;
    }
    for (u32 k = 0; k < ns; ++k) {
        const u8 *s = nt + so + 40*k;
        u32 va = r32(s+12), raw = r32(s+16), at = r32(s+20);
        if (va > size || r32(s+8) > size-va || raw > size-va ||
            (raw && (va < head || at > src->length || raw > src->length-at))) return NULL;
    }
    // Chỉ làm tròn khi cấp vùng. RVA phải nằm trong SizeOfImage của tệp.
    u32 reserve = (size + 0xffffu) & ~0xffffu;
    u8 *b = want >= 0x10000 && (u64)want + reserve < 0x7e000000 ? vg_alloc(want, reserve, PROT_READ | PROT_WRITE) : NULL;
    if (!b) b = vg_alloc(0, reserve, PROT_READ | PROT_WRITE);
    *err = 8;
    if (!b || (u64)b + reserve > 1ull << 31) { if (b) vg_unalloc(b,size); return NULL; }
    bool good = pe_in_headers(src, b, head);
    for (u32 k = 0; good && k < ns; k++) {
        const u8 *s = nt + so + 40 * k;
        u32 va = r32(s + 12), raw = r32(s + 16), at = r32(s + 20);
        if (raw) good = pe_in_copy(src, b + va, at, raw);
    }
    if (!good) { vg_unalloc(b, size); *err = 193; return NULL; }
    Mod32 *m = calloc(1, sizeof *m);
    if (!m) { vg_unalloc(b,size); return NULL; }
    m->base = (u32)(u64)b; m->size = size; m->refs = 1;
    if (resource_tag) {
        m->resource_tag = resource_tag;
        *err = 0;
        return m;
    }
    u32 e = r32(b + pe + 0x28); m->entry = e ? m->base + e : 0;
    memcpy(b + pe + 0x34, &m->base, 4);
    u32 delta = m->base - want, n; const u8 *r;
    // Không có bảng dời chỗ mà cũng không khai là đã bỏ đi: DLL không cần sửa địa chỉ nào
    if (delta && ((r = dir(m, 5, &n)) || (r16(nt + 22) & 1) || !(r16(nt + 22) & 0x2000))) {
        *err = 487;
        if (!r || (r16(nt + 22) & 1)) goto invalid;
        while (n) {
            if (n < 8) goto invalid;
            u32 block = r32(r+4), page = r32(r);
            if (block < 8 || block > n || (block & 1) || page >= size) goto invalid;
            for (u32 k = 8; k < block; k += 2) {
                u16 v = r16(r+k);
                if (!(v >> 12)) continue;
                u32 off = page + (v & 0xfff);
                u8 *at = rva(m,off,4);
                if ((v >> 12) != 3 || !at || off < head) goto invalid;
                u32 x = r32(at) + delta;
                memcpy(at,&x,4);
            }
            r += block;
            n -= block;
        }
    }
    *err = 193;
    const char *h = strrchr(host, '/'); bare_name(h ? h + 1 : host, m->name, sizeof m->name);
    path_win(host, m->path, sizeof m->path);
    // Keep exports and relocations, but never assign a TLS slot, bind the
    // imports or call the entry point for a non-resolving mapping.
    if (no_resolve || (wow_modules && !(r16(nt + 22) & 0x2000))) {
        m->unresolved = true;
        *err = 0;
        return m;
    }
    const u8 *t = dir(m, 9, &n);
    if (t) {
        u32 slot = wow_modules ? 1 : 0; // số 0 để cho EXE. Chỗ của DLL đã gỡ thì dùng lại
        while (slot < TLS_SLOTS && tls_users[slot]) slot++;
        if (n < 24 || slot >= TLS_SLOTS) goto invalid;
        u32 at = r32(t+8), start = r32(t), bytes = r32(t+4)-start;
        if ((at && (at-m->base < head || !rva(m,at-m->base,4))) || (bytes && !rva(m,start-m->base,bytes)) ||
            (u64)bytes + r32(t+16) > 0x60000000) goto invalid;
        m->tls_dir = (u32)(u64)t;
        m->tls_index = slot; tls_users[slot] = true;
        if (at) memcpy((void *)(u64)at,&m->tls_index,4);
    }
    *err = 0;
    return m;
invalid:
    vg_unalloc(b,size);
    free(m);
    return NULL;
}
static void protect(Mod32 *m) { // quyền từng section; mã 32 bit được thông dịch hoặc dịch lại nên máy không cần quyền chạy
    const u8 *b = (u8 *)(u64)m->base, *pe = b + r32(b + 0x3c), *s = pe + 24 + r16(pe + 20); u32 n = r16(pe + 6), old;
    if (r32(pe + 0x38) < 4096) return;
    vm_protect(m->base, 1, 2, &old);          // header chỉ đọc
    for (; n--; s += 40) {
        u32 va = r32(s + 12), len = r32(s + 8), f = r32(s + 36);
        if (!len) len = r32(s + 16);
        if (va >= m->size || !len) continue;
        if (len > m->size - va) len = m->size - va;
        u32 prot = f >> 31 ? f >> 29 & 1 ? 0x40 : 4 : f >> 29 & 1 ? 0x20 : 2;
        vm_protect(m->base + va, len, prot, &old);
    }
}
static u32 library_in(const char *name, u32 flags, const char *first, u32 *err);
static u32 bind(Mod32 *m, u32 flags, const char *first) { // mã lỗi Windows
    const u8 *base = (const u8 *)(u64)m->base;
    const u8 *pe = rva(m,r32(base+0x3c),0xf8);
    if (!pe) return 193;
    u32 head = r32(pe+0x54);
    u32 n, err; const u8 *d = dir(m, 1, &n);
    if (!d) return n ? 193 : 0;
    // Phải có mục kết thúc trong phạm vi đã khai báo.
    u32 left = n;
    const u8 *p = d;
    for (; left >= 20 && r32(p+12); p += 20, left -= 20)
        if (r32(p+16) < head || !text(m,r32(p+12))) return 193;
    if (left < 20 || r32(p) || r32(p+4) || r32(p+8) || r32(p+16)) return 193;
    for (; d && n >= 20 && r32(d + 12); d += 20, n -= 20) {
        const char *dll = text(m, r32(d + 12));
        if (!dll) return 193;
        u32 h = library_in(dll, flags & 0x1f00, first, &err);
        if (!h) {
            fprintf(stderr, "vigil: %s cần %s mà không có\n", m->name, dll); missing++;
            if (running) return err ? err : 126; // EXE thì cứ mở, chỉ dừng khi hàm thiếu bị gọi
        } else dep_add(m, h);
        u32 look = r32(d) ? r32(d) : r32(d + 16), put = r32(d + 16);
        for (;; look += 4, put += 4) {
            const u8 *l = rva(m, look, 4); u8 *o = rva(m, put, 4);
            if (!l || !o || put < head) return 193;
            u32 v = r32(l);
            if (!v) break;
            const char *name = v >> 31 ? NULL : text(m, v + 2);
            if (!(v >> 31) && !name) return 193;
            u32 at = h ? name ? wow_proc(h, name, 0) : wow_proc(h, NULL, v & 0xffff) : 0;
            // comctl32 bản 5 không có hàm này: lấy của bản 6, dễ dãi hơn Windows
            if (!at && name && !strncasecmp(dll, "comctl32", 8)) { u64 v = api_address("comctl32", name); if (v) at = wow_stub_named("comctl32", name, v); }
            if (!at) { // chỉ báo khi bị gọi, như bản 64 bit
                char num[80]; if (!name) snprintf(num, sizeof num, "%.60s.#%u", dll, v & 0xffff);
                if (wow_trace) fprintf(stderr, "vigil: thiếu %s.%s\n", dll, name ? name : num);
                if (opt_on(OPT_MISSING)) {
                    Module from = {0};
                    memcpy(from.name, m->name, sizeof from.name);
                    missing_symbol("import", dll, name, (u16)v, &from);
                }
                missing++; at = wow_stub_named(dll, name ? name : num, 0);
            }
            memcpy(o, &at, 4);
        }
    }
    return 0;
}
extern bool pe_stub_file(const char *);
static bool is_pe32(const char *host) {
    u8 h[0x40], p[6]; int fd = open(host, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    bool ok = pread(fd, h, 0x40, 0) == 0x40 && r16(h) == 0x5a4d && pread(fd, p, 6, r32(h + 0x3c)) == 6 && r32(p) == 0x4550 && r16(p + 4) == 0x14c;
    close(fd);
    return ok && !pe_stub_file(host);
}
u32 wow_library(const char *name, u32 *err) {
    return wow_library_flags(name, 0, err);
}

u32 wow_library_flags(const char *name, u32 flags, u32 *err) {
    if ((flags & (8 | 0x100)) && strpbrk(name, "\\/:")) {
        char first[4096];
        if (path_full(name, first, sizeof first)) {
            char *slash = strrchr(first, '\\');
            if (slash) {
                slash[slash == first + 2 && first[1] == ':' ? 1 : 0] = 0;
                return library_in(name, flags, first, err);
            }
        }
        if (flags & 0x100) { *err = 87; return 0; }
    }
    return library_in(name, flags, NULL, err);
}

static int binding;                           // đang nối bảng nhập: chưa được chạy mã của khách
static void drop32(Mod32 *m);
extern bool act_enter_module(u64 base, const char *path) __attribute__((weak)); // nt_actctx.inc
extern void act_leave_module(void) __attribute__((weak));
static u32 library_in(const char *name, u32 flags, const char *first, u32 *err) {
    const u8 tag = (flags & 0x20) ? 2 : (flags & 0x42) ? 1 : 0;
    char b[64], rel[1100], host[4096];
    *err = 0;
    pthread_mutex_lock(&load_mu);
    char side[1100]; const char *moved = tag ? NULL : pe_sxs_path(name, side, sizeof side);
    if (moved) name = moved;
    Mod32 *m = wow_module_named(name); u32 h = 0;
    if (m) { if (!m->exe && !m->pinned) m->refs++; h = m->base; goto out; }
    Module *loaded = module_find(name);
    if (loaded && loaded->builtin) { loaded->refs++; h = (u32)loaded->base; goto out; }
    // A bare name with DLL_LOAD_DIR may reuse an existing module only.
    // Do this under load_mu so another thread cannot release it in between.
    if ((flags & 0x100) && !first) { *err = 87; goto out; }
    if (!*name || strlen(name) > sizeof rel - sizeof ".dll") { *err = 206; goto out; }
    bare_name(name, b, sizeof b);
    strcpy(rel, name);
    char *tail = rel;
    for (char *p = rel; *p; ++p) if (*p == '\\' || *p == '/') tail = p + 1;
    if (!strchr(tail, '.')) strcat(rel, ".dll");
    else if (rel[strlen(rel) - 1] == '.') rel[strlen(rel) - 1] = 0;
    bool absolute = rel[0] == '\\' || rel[0] == '/' || rel[1] == ':';
    int where = absolute ? path_host_read(rel, host, sizeof host) && is_pe32(host) :
        pe_find_any32(rel, wow_modules->path, first, flags, is_pe32, host, sizeof host);
    bool found = where == 1;
    struct stat st;
    if (found && !tag && !stat(host, &st)) for (m = wow_modules; m; m = m->next) if (m->ino == st.st_ino && m->dev == st.st_dev) {
        if (!m->exe && !m->pinned) m->refs++;
        h = m->base; goto out;
    }
    bool system = (!strncasecmp(rel, "C:\\Windows\\System32\\", 20) ||
                   !strncasecmp(rel, "C:\\Windows\\SysWOW64\\", 20)) && tail == rel + 20;
    bool embedded = system || (tail == rel && !absolute && (where == 2 || pe_search_system(flags)));
    extern const u8 *pe_nhung32(const char *, u32 *);
    u32 size = 0;
    const u8 *data = !found && embedded ? pe_nhung32(!strcmp(b, "msvcp_win.dll") ? "msvcp140.dll" : b, &size) : NULL;
    if (!found && !data && (!strncmp(b,"msvcp140",8) || !strcmp(b,"concrt140.dll") || !strcmp(b,"vgcpp140.dll") ||
            !strcmp(b,"msvcp120.dll") || !strcmp(b,"msvcp110.dll") || !strcmp(b,"msvcp100.dll") || !strcmp(b,"msvcp90.dll"))) {
        log_api("Thiếu ảnh thư viện C++ x86");
        *err = tag ? 2 : 126;
        goto out;
    }
    if (found || data) {
        if (data) {
            m = map32(b, err, data, size, tag, flags & 1);
            if (m) snprintf(m->path, sizeof m->path, "C:\\Windows\\System32\\%s", b);
        } else m = map32(host, err, NULL, 0, tag, flags & 1);
        if (!m) goto out;
        if (tag) {
            m->next = resource_images;
            resource_images = m;
            h = m->base | tag;
            goto out;
        }
        m->embedded = data != NULL;
        Mod32 **q = &wow_modules; while (*q) q = &(*q)->next;
        *q = m; m->seq = ldr_next_seq();
        entry_add(m->base, m->size, m->entry, m->path, r32((u8 *)(u64)m->base + r32((u8 *)(u64)m->base + 0x3c) + 8), m->tls_dir != 0);
        binding++;
        if (!m->unresolved) {
            bool own = act_enter_module && act_enter_module(m->base, m->path);
            *err = bind(m, flags, first);
            if (own) act_leave_module();
        }
        binding--;
        if (*err) { drop32(m); goto out; }
        protect(m);
        h = m->base;
        tls_give_all(m);
        if (self && self->cpu.fs) notice32(m, 1);
        m->noticed = true;
        if (!binding && self && self->cpu.fs && running) {
            bool ok = start_rest(m, false) && start32(m, false);
            if (!ok) {
                wow_unload(&self->cpu, h);
                *err = 1114;
                h = 0;
            }
        }
        goto out;
    }
    // Never ask the PE32+ loader to search for a file after a PE32 miss.
    Module *k = system ? !strncmp(b, "api-", 4) || !strncmp(b, "ext-", 4) ? NULL : pe_builtin_fallback(b, 0x800) : where == 2 ? pe_builtin_fallback(name, 0) : pe_builtin_fallback(name, flags);
    if (!k) *err = tag ? 2 : 126;
    if (k && k->base >> 31) die("DLL tích hợp %s nằm ngoài vùng 32 bit", b);
    h = k ? (u32)k->base : 0;
out:
    pthread_mutex_unlock(&load_mu);
    return h;
}

// FreeLibrary: hết người cầm thì báo DllMain, gỡ khỏi danh sách rồi trả vùng nhớ. Các DLL mà nó nhập cũng bớt một người cầm
bool wow_unload(__attribute__((unused)) Cpu *c, u32 base) {
    pthread_mutex_lock(&load_mu);
    if (base & 3u) {
        Mod32 **link = &resource_images;
        while (*link && ((*link)->base | (*link)->resource_tag) != base)
            link = &(*link)->next;
        bool found = *link != NULL;
        if (found) {
            Mod32 *map = *link;
            *link = map->next;
            vg_unalloc((void *)(u64)map->base, map->size);
            free(map);
        }
        pthread_mutex_unlock(&load_mu);
        return found;
    }
    Mod32 *m = wow_modules; while (m && m->base != base) m = m->next;
    if (!m) { pthread_mutex_unlock(&load_mu); return false; }
    if (m->exe || m->pinned || --m->refs > 0) { pthread_mutex_unlock(&load_mu); return true; }
    if (m->started) attach_dll(m, 0, false);
    if (m->noticed) notice32(m, 2);
    drop32(m);
    pthread_mutex_unlock(&load_mu);
    return true;
}
bool wow_large(void); // EXE 32 bit có cờ LARGE_ADDRESS_AWARE
bool wow_large(void) { const u8 *b = wow_modules ? (const u8 *)(u64)wow_modules->base : NULL; return b && *(const u16 *)(const void *)(b + *(const u32 *)(const void *)(b + 0x3C) + 22) & 0x20; }
// Gỡ khỏi mọi danh sách, trả vùng nhớ, rồi bỏ lượt giữ các DLL nó nhập
static void drop32(Mod32 *m) {
    for (Mod32 **q = &wow_modules; *q; q = &(*q)->next) if (*q == m) { *q = m->next; break; }
    wow_ldr_del(m->base);
    tls_take_all(m);
    if (m->tls_dir && m->tls_index < TLS_SLOTS) tls_users[m->tls_index] = false;
    code_changed(m->base, m->size);
    vg_unalloc((void *)(u64)m->base, m->size);
    u32 *deps = m->deps; int n = m->dep_n;
    free(m);
    for (int k = 0; k < n; k++) {
        if (wow_module_at(deps[k])) wow_unload(&self->cpu, deps[k]);
        else { Module *b = module_at(deps[k]); if (b && b->builtin) pe_release(b); }
    }
    free(deps);
}

static u8 *params32;
void wow_peb_cwd(const char *dir);
void wow_peb_cwd(const char *dir) { // SetCurrentDirectory: sửa tại chỗ như Windows
    if (!params32) return;
    u8 *u = params32 + 0x24; size_t n = a2w(dir, -1, (u16 *)(u64)r32(u + 4), r16(u + 2) / 2u);
    if (2 * n < r16(u + 2)) w16(u, (u16)(2 * n));
}
static void peb_make(void) { // những ô mà chương trình 32 bit hay đọc thẳng
    u8 *p = wow_calloc(1, 0x1000), *pp = wow_calloc(1, 0x400), *map = api_set_map(); u32 *cs = wow_calloc(12, 4), *bits = wow_calloc(4, 4);
    if (!p || !pp || !cs || !bits) die("hết bộ nhớ thấp");
    wow_peb = (u32)(u64)p; params32 = pp;
    w32(p + 8, wow_modules->base); w32(p + 0xc, (u32)(u64)ldr32); w32(p + 0x10, (u32)(u64)pp);
    cs[1] = cs[7] = ~0u; w32(p + 0x1c, (u32)(u64)cs); w32(p + 0xa0, (u32)(u64)(cs + 6)); // FastPebLock, LoaderLock
    w32(p + 0x38, (u32)(u64)map);
    bits[0] = 64; bits[1] = wow_peb + 0x44; bits[2] = 1024; bits[3] = wow_peb + 0x154; w32(p + 0x40, (u32)(u64)bits); w32(p + 0x150, (u32)(u64)(bits + 2)); // TlsBitmap, TlsExpansionBitmap
    w32(p + 0x64, (u32)sysconf(_SC_NPROCESSORS_ONLN)); w32(p + 0xa4, 10); w16(p + 0xac, WIN_BUILD); w32(p + 0xb0, 2);
    w32(p + 0x78, 0x100000); w32(p + 0x7c, 0x2000); w32(p + 0x1d4, 1);
    const u8 *nt = (u8 *)(u64)wow_modules->base + r32((u8 *)(u64)wow_modules->base + 0x3c);
    w32(p + 0xb4, r16(nt + 0x5c)); w32(p + 0xb8, r16(nt + 0x48)); w32(p + 0xbc, r16(nt + 0x4a));
    w32(pp, 0x298); w32(pp + 4, 0x298); w32(pp + 8, 1);
    for (int k = 0; k < 3; k++) w32(pp + 0x18 + 4 * k, wow_ptr32(std_handle(k)));
    uni32(pp + 0x24, "", 4095); uni32(pp + 0x30, "", 0); uni32(pp + 0x38, wow_modules->path, 0); uni32(pp + 0x40, cmdline_utf8, 0);
    uni32(pp + 0x70, wow_modules->path, 0); uni32(pp + 0x78, "Winsta0\\Default", 0); uni32(pp + 0x80, "", 0);
    cmdline_w = (u16 *)(u64)r32(pp + 0x44);
    extern void peb_cwd(void);
    peb_cwd();
}
static void peb_ready(void) { // phần cần có luồng chính: heap, biến môi trường
    u8 *p = (u8 *)(u64)wow_peb; u32 *heaps = wow_calloc(16, 4); Cpu *c = &self->cpu;
    u64 heap = api_address("kernel32", "GetProcessHeap"), env = api_address("kernel32", "GetEnvironmentStringsW");
    if (!heaps) return;
    if (heap) heaps[0] = wow_ptr32(wow_engine_at(c, heap, 0, NULL));
    w32(p + 0x18, heaps[0]); w32(p + 0x88, 1); w32(p + 0x8c, 16); w32(p + 0x90, (u32)(u64)heaps);
    if (env) w32(params32 + 0x48, (u32)wow_engine_at(c, env, 0, NULL));
}

int wow_load(const char *host, Module *out, u32 *subsystem);
int wow_load(const char *host, Module *out, u32 *subsystem) { // pe.c gọi khi mở EXE. 0: không phải EXE 32 bit
    if (!is_pe32(host)) return 0;
    wow_on = true;
    if (getenv("VIGIL_W32_INTERP")) opt_interp = true; // quay lại thông dịch khi ngờ bộ dịch chạy sai mã 32 bit
    wow_trace = trace_api; trace_api = false; // dấu vết in ở nt_wow.c, với tham số 32 bit
    pthread_mutexattr_t a; pthread_mutexattr_init(&a); pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE);
    pthread_mutex_init(&load_mu, &a);
    pthread_key_create(&teb_key, teb_free);
    cmdline_utf8 = wow_low_str(cmdline_utf8);
    u32 err; Mod32 *m = map32(host, &err, NULL, 0, 0, false);
    if (!m) die("%s: không nạp được EXE 32 bit (mã lỗi %u)", host, err);
    m->exe = true; wow_modules = m; m->seq = ldr_next_seq();
    entry_add(m->base, m->size, m->entry, m->path, r32((u8 *)(u64)m->base + r32((u8 *)(u64)m->base + 0x3c) + 8), m->tls_dir != 0);
    // Giống pe_start x64, nạp cả phụ thuộc hệ thống trước khi nối bảng nhập.
    // GetModuleHandle phải thấy kernelbase dù EXE chỉ nhập kernel32.
    static const char *const bootstrap[] = { "ntdll.dll", "kernel32.dll", "kernelbase.dll" };
    for (size_t i = 0; i < sizeof bootstrap / sizeof bootstrap[0]; ++i) {
        Module *dll = module_load(bootstrap[i], &err);
        if (!dll) die("không nạp được %s (mã lỗi %u)", bootstrap[i], err);
        if (dll->base >> 31) die("DLL tích hợp %s nằm ngoài vùng 32 bit", bootstrap[i]);
    }
    out->base = m->base; out->size = 0; out->entry = m->entry; out->refs = 1; // size 0: module_at() của bản 64 bit không được nhận vùng này
    snprintf(out->name, sizeof out->name, "%s", m->name); snprintf(out->path, sizeof out->path, "%s", m->path);
    main_module = out; // manifest của EXE có hiệu lực ngay khi nối bảng nhập
    binding++;
    if (bind(m, 0, NULL)) die("%s: bảng nhập hỏng", m->name);
    binding--;
    for (Mod32 *x = m->next; x; x = x->next) x->pinned = true; // DLL nạp cùng EXE ở lại tới hết tiến trình
    for (Module *x = modules; x; x = x->next) x->refs = 1 << 29;
    protect(m);
    const u8 *pe = (u8 *)(u64)m->base + r32((u8 *)(u64)m->base + 0x3c);
    *subsystem = r16(pe + 0x5c);
    peb_make();
    return 1;
}
