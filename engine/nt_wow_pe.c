// Bộ nạp PE32 (i386): EXE và DLL 32 bit, PEB32, TEB32, TLS.
#include "nt_wow.h"
#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

Mod32 *wow_modules;
u32 wow_peb;
extern bool wow_trace;
static pthread_mutex_t load_mu;
static u32 missing;
static u32 r32(const void *p) { u32 v; memcpy(&v, p, 4); return v; }
static u16 r16(const void *p) { u16 v; memcpy(&v, p, 2); return v; }
static u8 *rva(const Mod32 *m, u32 at, u32 n) { return at < m->size && n <= m->size - at ? (u8 *)(u64)m->base + at : NULL; }
static const char *text(const Mod32 *m, u32 at) { const char *s = (const char *)rva(m, at, 1); u32 left = s ? m->size - at : 0; return s && memchr(s, 0, left < 4096 ? left : 4096) ? s : NULL; }
static const u8 *dir(const Mod32 *m, int k, u32 *size) { // thư mục dữ liệu thứ k của PE32
    const u8 *pe = (u8 *)(u64)m->base + r32((u8 *)(u64)m->base + 0x3c);
    if ((u32)k >= r32(pe + 0x74)) return NULL;
    u32 at = r32(pe + 0x78 + 8 * k);
    *size = r32(pe + 0x7c + 8 * k);
    return at && *size ? rva(m, at, 1) : NULL;
}
Mod32 *wow_module_at(u32 at) { for (Mod32 *m = wow_modules; m; m = m->next) if (at - m->base < m->size) return m; return NULL; }
static void bare_name(const char *s, char *out, size_t cap) {
    const char *b = s;
    for (const char *p = s; *p; p++) if (*p == '\\' || *p == '/') b = p + 1;
    size_t n = 0; for (; b[n] && n + 5 < cap; n++) out[n] = (char)(b[n] >= 'A' && b[n] <= 'Z' ? b[n] + 32 : b[n]);
    out[n] = 0;
    if (!strchr(out, '.')) strcpy(out + n, ".dll");
}
Mod32 *wow_module_named(const char *name) {
    char b[64]; bare_name(name, b, sizeof b);
    for (Mod32 *m = wow_modules; m; m = m->next) if (!strcmp(m->name, b)) return m;
    return NULL;
}

static u32 proc_in(Mod32 *m, const char *name, u32 ordinal, int depth) {
    u32 size; const u8 *e = dir(m, 0, &size);
    if (!e || depth > 8) return 0;
    u32 first = r32(e + 16), count = r32(e + 20), names = r32(e + 24), k = ~0u;
    const u8 *fn = rva(m, r32(e + 28), 4 * count), *nm = rva(m, r32(e + 32), 4 * names), *od = rva(m, r32(e + 36), 2 * names);
    if (!fn) return 0;
    if (name) { for (u32 i = 0; nm && od && i < names; i++) { const char *s = text(m, r32(nm + 4 * i)); if (s && !strcmp(s, name)) { k = r16(od + 2 * i); break; } } }
    else k = ordinal - first;
    if (k >= count) return 0;
    u32 at = r32(fn + 4 * k), e_at = (u32)((u64)e - m->base);
    if (!at) return 0;
    if (at - e_at < size) { // chuyển tiếp "DLL.Ham"
        const char *f = text(m, at), *dot = f ? strrchr(f, '.') : NULL; char dll[64]; u32 err;
        if (!dot || dot - f > 58) return 0;
        snprintf(dll, sizeof dll, "%.*s", (int)(dot - f), f);
        u32 h = wow_library(dll, &err);
        return h ? dot[1] == '#' ? wow_proc(h, NULL, (u32)atoi(dot + 2)) : wow_proc(h, dot + 1, 0) : 0;
    }
    return m->base + at;
}
// DLL tích hợp: bản 64 bit của engine, mỗi hàm được bọc thêm một cửa 32 bit
static u32 builtin_proc(Module *m, const char *name, u32 ordinal) {
    if (name && (!strcmp(m->name, "msvcrt.dll") || !strncmp(m->name, "ucrt", 4) || !strncmp(m->name, "msvcr", 5) || !strncmp(m->name, "api-ms-win-crt", 14))) {
        u32 d = wow_data(name);
        if (d) return d;
    }
    u64 at = module_proc(m, name, ordinal);
    char num[24]; u32 idx; bool stub = at && wow_is_stub(at, &idx);
    if (!name) { snprintf(num, sizeof num, "#%u", ordinal); name = num; }
    const char *key = strstr(m->name, "crt") ? "crt" : m->name;
    if (!stub) for (const WowSpecial *s = wow_specials; s->name; s++) if (!strcmp(s->name, name)) return wow_stub_named(key, name, 0);
    if (at && !stub) return at >> 31 ? 0 : (u32)at; // biến do DLL xuất ra
    return at ? wow_stub_named(key, name, at) : 0;
}
u32 wow_proc(u32 h, const char *name, u32 ordinal) {
    for (Mod32 *m = wow_modules; m; m = m->next) if (m->base == h) return proc_in(m, name, ordinal, 0);
    Module *b = module_at(h);
    return b && b->base == h ? builtin_proc(b, name, ordinal) : 0;
}

static u32 attach_dll(Mod32 *m, u32 reason) { // TLS callback rồi DllMain
    Cpu *c = &self->cpu; u64 a[3] = { m->base, reason, 0 };
    if (m->tls_dir) {
        u32 cb = r32((u8 *)(u64)m->tls_dir + 12);
        for (u32 *p = (u32 *)(u64)cb; p && *p; p++) wow_call(c, *p, 3, a);
    }
    return m->exe || !m->entry ? 1 : (u32)wow_call(c, m->entry, 3, a);
}
// Khối TLS của một module cho luồng đang chạy
static void tls_give(Cpu *c, Mod32 *m) {
    if (!m->tls_dir) return;
    u32 *vec = (u32 *)(u64)*(u32 *)(c->fs + 0x2c); const u8 *d = (u8 *)(u64)m->tls_dir;
    if (m->tls_index >= 256 || vec[m->tls_index]) return;
    u32 from = r32(d), n = r32(d + 4) - from, zero = r32(d + 16);
    u8 *b = wow_calloc(1, (size_t)n + zero + 16);
    if (!b) die("hết bộ nhớ thấp");
    memcpy(b, (void *)(u64)from, n);
    vec[m->tls_index] = (u32)(u64)b;
}
static void teb_free(void *p) {
    u32 *t = p, *vec = (u32 *)(u64)t[0x2c / 4];
    for (int k = 0; k < 256; k++) wow_free((void *)(u64)vec[k]);
    wow_free(vec); wow_free(t);
}
static pthread_key_t teb_key;
void wow_thread(Cpu *c) { // TEB32 của luồng, lập ở lần đầu luồng chạm tới mã 32 bit
    u8 *t = wow_calloc(1, 0x1000 + 16); u32 *vec = wow_calloc(256, 4);
    if (!t || !vec) die("hết bộ nhớ thấp");
    u32 at = (u32)(u64)t;
    #define T(o) (*(u32 *)(t + (o)))
    T(0) = ~0u; T(4) = (u32)self->stack_high; T(8) = (u32)self->stack_low; T(0x18) = at;
    T(0x20) = (u32)getpid(); T(0x24) = self->id; T(0x2c) = (u32)(u64)vec; T(0x30) = wow_peb; T(0xc0) = 0;
    #undef T
    c->fs = at;
    c->r[RSP] &= ~15ull;
    pthread_setspecific(teb_key, t);
    for (Mod32 *m = wow_modules; m; m = m->next) tls_give(c, m);
}
extern void wow_attach(Thread *t, u32 reason);
void wow_attach(Thread *t, u32 reason) { // pe.c gọi thay cho modules_attach: 1 mở tiến trình, 2 mở luồng, 3 đóng luồng, 0 đóng tiến trình
    if (!t->cpu.fs) wow_thread(&t->cpu);
    Mod32 *list[128]; int n = 0;
    pthread_mutex_lock(&load_mu);
    for (Mod32 *m = wow_modules; m && n < 128; m = m->next) list[n++] = m;
    pthread_mutex_unlock(&load_mu);
    if (reason == 1) { // DLL trước, EXE sau cùng
        for (int k = 1; k < n; k++) if (!list[k]->started) { list[k]->started = true; if (!attach_dll(list[k], 1)) { fprintf(stderr, "vigil: %s không khởi động được\n", list[k]->name); process_exit(0xC0000142); } }
        if (n) { list[0]->started = true; attach_dll(list[0], 1); }
        return;
    }
    for (int k = 0; k < n; k++) { Mod32 *m = list[reason == 2 ? k : n - 1 - k]; if (m->started) attach_dll(m, reason); }
}

static Mod32 *map32(const char *host, u32 *err) {
    int fd = open(host, O_RDONLY | O_CLOEXEC); struct stat st;
    *err = 126;
    if (fd < 0) return NULL;
    *err = 193;
    u8 *f = fstat(fd, &st) || st.st_size < 0x200 || st.st_size > 0x70000000 ? NULL : malloc((size_t)st.st_size);
    size_t len = 0;
    if (f) for (ssize_t k; len < (size_t)st.st_size && (k = read(fd, f + len, (size_t)st.st_size - len)) > 0; ) len += (size_t)k;
    close(fd);
    if (!f) return NULL;
    u32 pe = r32(f + 0x3c);
    if (r16(f) != 0x5a4d || pe > len - 0x100 || r32(f + pe) != 0x4550 || r16(f + pe + 4) != 0x14c || r16(f + pe + 24) != 0x10b) { free(f); return NULL; }
    u32 want = r32(f + pe + 0x34), size = (r32(f + pe + 0x50) + 0xffff) & ~0xffffu, head = r32(f + pe + 0x54), ns = r16(f + pe + 6), so = pe + 24 + r16(f + pe + 20);
    if (!size || size > 0x60000000 || head > len || head > size || so + 40ull * ns > len) { free(f); return NULL; }
    u8 *b = want >= 0x10000 && (u64)want + size < 0x7e000000 ? vg_alloc(want, size, PROT_READ | PROT_WRITE) : NULL;
    if (!b) b = vg_alloc(0, size, PROT_READ | PROT_WRITE);
    *err = 8;
    if (!b || (u64)b + size > 1ull << 31) { free(f); return NULL; }
    memcpy(b, f, head);
    for (u32 k = 0; k < ns; k++) {
        const u8 *s = f + so + 40 * k; u32 va = r32(s + 12), raw = r32(s + 16), at = r32(s + 20);
        if (va >= size || at >= len) continue;
        if (raw > len - at) raw = (u32)len - at;
        if (raw > size - va) raw = size - va;
        memcpy(b + va, f + at, raw);
    }
    free(f);
    Mod32 *m = calloc(1, sizeof *m);
    if (!m) return NULL;
    m->base = (u32)(u64)b; m->size = size; m->refs = 1;
    u32 e = r32(b + pe + 0x28); m->entry = e ? m->base + e : 0;
    memcpy(b + pe + 0x34, &m->base, 4);
    u32 delta = m->base - want, n; const u8 *r;
    if (delta) {
        *err = 487;
        if (!(r = dir(m, 5, &n))) { free(m); return NULL; }
        for (const u8 *end = r + n; r + 8 <= end && r32(r + 4) >= 8; r += r32(r + 4))
            for (u32 k = 8; k + 2 <= r32(r + 4) && r + k + 2 <= end; k += 2) {
                u16 v = r16(r + k); u8 *at = rva(m, r32(r) + (v & 0xfff), 4);
                if (v >> 12 == 3 && at) { u32 x = r32(at) + delta; memcpy(at, &x, 4); }
            }
    }
    const char *h = strrchr(host, '/'); bare_name(h ? h + 1 : host, m->name, sizeof m->name);
    path_win(host, m->path, sizeof m->path);
    const u8 *t = dir(m, 9, &n);
    static u32 next_index;
    if (t) { m->tls_dir = (u32)(u64)t; m->tls_index = next_index++; u32 at = r32(t + 8); if (at) memcpy((void *)(u64)at, &m->tls_index, 4); }
    *err = 0;
    return m;
}
static void protect(Mod32 *m) { // quyền từng section; mã 32 bit được thông dịch hoặc dịch lại nên máy không cần quyền chạy
    const u8 *b = (u8 *)(u64)m->base, *pe = b + r32(b + 0x3c), *s = pe + 24 + r16(pe + 20); u32 n = r16(pe + 6), old;
    if (r32(pe + 0x38) < 4096) return;
    for (; n--; s += 40) {
        u32 va = r32(s + 12), len = r32(s + 8), f = r32(s + 36);
        if (!len) len = r32(s + 16);
        if (va >= m->size || !len) continue;
        if (len > m->size - va) len = m->size - va;
        u32 prot = f >> 31 ? f >> 29 & 1 ? 0x40 : 4 : f >> 29 & 1 ? 0x20 : 2;
        vm_protect(m->base + va, len, prot, &old);
    }
}
static bool bind(Mod32 *m) {
    u32 n, err; const u8 *d = dir(m, 1, &n);
    for (; d && r32(d + 12); d += 20) {
        const char *dll = text(m, r32(d + 12));
        if (!dll) return false;
        u32 h = wow_library(dll, &err);
        if (!h) { fprintf(stderr, "vigil: %s cần %s mà không có\n", m->name, dll); missing++; }
        u32 look = r32(d) ? r32(d) : r32(d + 16), put = r32(d + 16);
        for (;; look += 4, put += 4) {
            const u8 *l = rva(m, look, 4); u8 *o = rva(m, put, 4);
            if (!l || !o) return false;
            u32 v = r32(l);
            if (!v) break;
            const char *name = v >> 31 ? NULL : text(m, v + 2);
            if (!(v >> 31) && !name) return false;
            u32 at = h ? name ? wow_proc(h, name, 0) : wow_proc(h, NULL, v & 0xffff) : 0;
            if (!at) { // chỉ báo khi bị gọi, như bản 64 bit
                char num[80]; if (!name) snprintf(num, sizeof num, "%.60s.#%u", dll, v & 0xffff);
                if (wow_trace) fprintf(stderr, "vigil: thiếu %s.%s\n", dll, name ? name : num);
                missing++; at = wow_stub_named(dll, name ? name : num, 0);
            }
            memcpy(o, &at, 4);
        }
    }
    return true;
}
extern bool pe_stub_file(const char *);
static bool is_pe32(const char *host) {
    u8 h[0x40], p[6]; int fd = open(host, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    bool ok = pread(fd, h, 0x40, 0) == 0x40 && r16(h) == 0x5a4d && pread(fd, p, 6, r32(h + 0x3c)) == 6 && r32(p) == 0x4550 && r16(p + 4) == 0x14c;
    close(fd);
    return ok && !pe_stub_file(host);
}
u32 wow_library(const char *name, u32 *err) { // HMODULE 32 bit
    char b[64], win[1200], host[4096];
    *err = 0;
    pthread_mutex_lock(&load_mu);
    Mod32 *m = wow_module_named(name); u32 h = 0;
    if (m && !m->exe) { m->refs++; h = m->base; goto out; }
    bool has_dir = strpbrk(name, "\\/") != NULL, found = false;
    bare_name(name, b, sizeof b);
    if (has_dir) found = path_host(name, host, sizeof host) && is_pe32(host);
    else if (wow_modules) {
        snprintf(win, sizeof win, "%s", wow_modules->path);
        char *s = strrchr(win, '\\');
        if (s) { snprintf(s + 1, sizeof win - (size_t)(s + 1 - win), "%s", b); found = path_host(win, host, sizeof host) && is_pe32(host); }
        if (!found) found = path_host(b, host, sizeof host) && is_pe32(host);
    }
    if (found) {
        m = map32(host, err);
        if (!m) goto out;
        Mod32 **q = &wow_modules; while (*q) q = &(*q)->next;
        *q = m;
        if (!bind(m)) { *err = 193; *q = NULL; goto out; }
        protect(m);
        h = m->base;
        if (self && self->cpu.fs && wow_modules->started) { tls_give(&self->cpu, m); m->started = true; if (!attach_dll(m, 1)) { *err = 1114; h = 0; } }
        goto out;
    }
    Module *k = module_load(b, err);
    if (k && k->base >> 31) die("DLL tích hợp %s nằm ngoài vùng 32 bit", b);
    h = k ? (u32)k->base : 0;
out:
    pthread_mutex_unlock(&load_mu);
    return h;
}

// FreeLibrary: hết người cầm thì báo DllMain, gỡ khỏi danh sách rồi trả vùng nhớ. Các DLL mà nó nhập cũng bớt một người cầm
bool wow_unload(Cpu *c, u32 base) {
    pthread_mutex_lock(&load_mu);
    Mod32 *m = wow_modules; while (m && m->base != base) m = m->next;
    if (!m) { pthread_mutex_unlock(&load_mu); return false; }
    if (m->exe || --m->refs > 0) { pthread_mutex_unlock(&load_mu); return true; }
    if (m->started) attach_dll(m, 0);
    for (Mod32 **q = &wow_modules; *q; q = &(*q)->next) if (*q == m) { *q = m->next; break; }
    u32 n; const u8 *d = dir(m, 1, &n);
    for (; d && r32(d + 12); d += 20) { const char *s = text(m, r32(d + 12)); Mod32 *o = s ? wow_module_named(s) : NULL; if (o && o != m) wow_unload(c, o->base); }
    if (m->tls_dir && c->fs) { u32 *vec = (u32 *)(u64)*(u32 *)(c->fs + 0x2c); if (m->tls_index < 256) { wow_free((void *)(u64)vec[m->tls_index]); vec[m->tls_index] = 0; } }
    code_changed(m->base, m->size);
    vg_unalloc((void *)(u64)m->base, m->size);
    free(m);
    pthread_mutex_unlock(&load_mu);
    return true;
}

static void peb_make(void) { // những ô mà chương trình 32 bit hay đọc thẳng
    u8 *p = wow_calloc(1, 0x1000), *l = wow_calloc(1, 0x40), *pp = wow_calloc(1, 0x400);
    if (!p || !l || !pp) die("hết bộ nhớ thấp");
    #define P32(q, o) (*(u32 *)((q) + (o)))
    wow_peb = (u32)(u64)p;
    P32(p, 8) = wow_modules->base; P32(p, 0xc) = (u32)(u64)l; P32(p, 0x10) = (u32)(u64)pp;
    P32(p, 0x64) = (u32)sysconf(_SC_NPROCESSORS_ONLN); P32(p, 0xa4) = 10; *(u16 *)(p + 0xac) = 19045; P32(p, 0xb0) = 2;
    P32(l, 0) = 0x30; l[4] = 1;
    for (int k = 0; k < 3; k++) { u32 at = (u32)(u64)l + 0xc + 8 * (u32)k; P32(l, 0xc + 8 * k) = P32(l, 0x10 + 8 * k) = at; }
    P32(pp, 0) = P32(pp, 4) = 0x298; P32(pp, 8) = 1;
    for (int k = 0; k < 3; k++) P32(pp, 0x18 + 4 * k) = wow_ptr32(std_handle(k));
    const char *s[2] = { wow_modules->path, cmdline_utf8 };
    for (int k = 0; k < 2; k++) {
        size_t n = a2w(s[k], -1, NULL, 0); u16 *w = wow_calloc(n + 1, 2);
        if (!w) die("hết bộ nhớ thấp");
        a2w(s[k], -1, w, n + 1);
        *(u16 *)(pp + 0x38 + 8 * k) = (u16)(wlen(w) * 2); *(u16 *)(pp + 0x3a + 8 * k) = (u16)(wlen(w) * 2 + 2); P32(pp, 0x3c + 8 * k) = (u32)(u64)w;
    }
    #undef P32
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
    u32 err; Mod32 *m = map32(host, &err);
    if (!m) die("%s: không nạp được EXE 32 bit (mã lỗi %u)", host, err);
    m->exe = true; wow_modules = m;
    if (!bind(m)) die("%s: bảng nhập hỏng", m->name);
    protect(m);
    const u8 *pe = (u8 *)(u64)m->base + r32((u8 *)(u64)m->base + 0x3c);
    *subsystem = r16(pe + 0x5c);
    out->base = m->base; out->size = 0; out->entry = m->entry; out->refs = 1; // size 0: module_at() của bản 64 bit không được nhận vùng này
    snprintf(out->name, sizeof out->name, "%s", m->name); snprintf(out->path, sizeof out->path, "%s", m->path);
    peb_make();
    return 1;
}
