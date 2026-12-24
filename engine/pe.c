// Nạp EXE và DLL x64, nối hàm nhập, TLS tĩnh, DllMain, tài nguyên, và các hàm LoadLibrary, GetProcAddress...
#define _GNU_SOURCE
#include "nt_obj.h"
#include <ctype.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#ifndef MAP_FIXED_NOREPLACE
#define MAP_FIXED_NOREPLACE 0x100000
#endif
u64 native_stub(const char *dll, const char *name, ApiFn fn); // run.c
void gui_thread_exit(Thread *t);                              // nt_user.c
void pe_start(const char *host_exe, bool check_only);
extern u64 peb_address;

Module *modules, *main_module;
char *cmdline_utf8;
int g_argc;
char **g_argv;

typedef struct { // phần riêng của pe.c, đi kèm mỗi Module
    Module m;
    u8 *tls_init; u64 tls_bytes, tls_zero; int tls_index; u64 *tls_callbacks;
    bool started, quiet, exe;                 // quiet: DisableThreadLibraryCalls
    struct Image *next_init;                  // thứ tự khởi tạo
    char dll[32];                             // builtin: tên trong bảng API
    u8 *ldr;
} ImageBase;
typedef struct Image { ImageBase i; } Image;
static Image *init_first, **init_last = &init_first;
static pthread_mutex_t load_lock;
#define IMG(mod) ((Image *)(mod))
static u32 rd32(const void *p) { u32 v; memcpy(&v, p, 4); return v; }
static u16 rd16(const void *p) { u16 v; memcpy(&v, p, 2); return v; }
static u64 rd64(const void *p) { u64 v; memcpy(&v, p, 8); return v; }

// ======== bảng API ========

static const Api *const tables[] = { api_loader, api_core, api_thread, api_seh, api_crt, api_gui };
typedef struct { const Api *a; _Atomic u64 at; } Slot;
static Slot *slots;
static u32 slot_mask;
static u32 hash_name(const char *dll, const char *n) { u32 h = 2166136261u; for (; *dll; dll++) h = (h ^ (u8)*dll) * 16777619u; h = (h ^ '!') * 16777619u; for (; *n; n++) h = (h ^ (u8)*n) * 16777619u; return h ^ h >> 15; }
static void index_tables(void) {
    u32 n = 0;
    for (size_t k = 0; k < sizeof(tables) / sizeof(*tables); k++) for (const Api *a = tables[k]; a->name; a++) n++;
    u32 cap = 1024; while (cap < n * 2) cap *= 2;
    slots = calloc(cap, sizeof(*slots)); slot_mask = cap - 1;
    if (!slots) die("hết bộ nhớ");
    for (size_t k = 0; k < sizeof(tables) / sizeof(*tables); k++) for (const Api *a = tables[k]; a->name; a++) {
        u32 h = hash_name(a->dll, a->name);
        while (slots[h & slot_mask].a) { const Api *o = slots[h & slot_mask].a; if (!strcmp(o->name, a->name) && !strcmp(o->dll, a->dll)) goto dup; h++; }
        slots[h & slot_mask].a = a;
        dup:;
    }
}
static Slot *slot_find(const char *dll, const char *name) {
    for (u32 h = hash_name(dll, name); slots[h & slot_mask].a; h++) { const Api *a = slots[h & slot_mask].a; if (!strcmp(a->name, name) && !strcmp(a->dll, dll)) return &slots[h & slot_mask]; }
    return NULL;
}
static u64 slot_address(Slot *s) {
    if (!s) return 0;
    if (!s->a->fn) return (u64)s->a->data;
    u64 at = atomic_load(&s->at);
    if (at) return at;
    u64 made = native_stub(s->a->dll, s->a->name, s->a->fn), none = 0;
    return atomic_compare_exchange_strong(&s->at, &none, made) ? made : none; // địa chỉ một hàm luôn chỉ có một, chương trình hay so sánh
}
u64 api_address(const char *dll, const char *name) { return slot_address(slot_find(dll, name)); }

// Hàm Windows nằm rải ở nhiều DLL "chuyển tiếp": tìm đúng tên DLL trước, rồi các DLL họ hàng.
static u64 builtin_proc(const char *dll, const char *name) {
    u64 v = api_address(dll, name);
    if (v) return v;
    static const char *const near[] = { "kernel32", "ntdll", "advapi32", "user32", "gdi32", "ole32", "shlwapi", "shell32", "crt", "vcruntime140", "winmm", "version", "psapi", "bcrypt", "oleaut32", "secur32", "bcryptprimitives", "shcore", "comctl32" };
    if (!strncmp(name, "_o_", 3)) return builtin_proc(dll, name + 3); // api-ms-win-crt-private
    for (size_t k = 0; k < sizeof(near) / sizeof(*near); k++) if ((v = api_address(near[k], name))) return v;
    return 0;
}

// ======== tên module ========

static void base_name(const char *s, char *out, size_t cap) { // bỏ thư mục, viết thường, thêm .dll nếu thiếu đuôi
    for (const char *p = s; *p; p++) if (*p == '\\' || *p == '/') s = p + 1;
    size_t n = 0;
    for (; s[n] && n + 5 < cap; n++) out[n] = (char)tolower((u8)s[n]);
    out[n] = 0;
    if (n && out[n - 1] == '.') out[n - 1] = 0; // "ten." nghĩa là không có đuôi
    else if (!strchr(out, '.')) strcat(out, ".dll");
}
static bool starts(const char *s, const char *p) { return !strncmp(s, p, strlen(p)); }

// Tên DLL hệ thống (viết thường, không đuôi) -> tên trong bảng API; NULL nếu engine không có DLL đó
static const char *builtin_name(const char *n) {
    static const char *const map[][2] = {
        { "kernelbase", "kernel32" }, { "msvcrt", "crt" }, { "ucrtbase", "crt" }, { "ucrtbased", "crt" }, { "msvcr120", "crt" }, { "msvcr110", "crt" }, { "msvcr100", "crt" }, { "msvcr90", "crt" }, { "msvcr80", "crt" },
        { "vcruntime140_1", "vcruntime140" }, { "combase", "ole32" }, { "cryptbase", "advapi32" }, { "cryptsp", "advapi32" }, { "sechost", "advapi32" }, { "rpcrt4", "ole32" }, { "gdi32full", "gdi32" }, { "win32u", "user32" },
        { "xinput1_3", "xinput1_4" }, { "xinput1_2", "xinput1_4" }, { "xinput1_1", "xinput1_4" }, { "sspicli", "secur32" }, { "userenv", "advapi32" }, { "cfgmgr32", "kernel32" }, { "normaliz", "kernel32" }, { "synchronization", "kernel32" }, { "powrprof", "kernel32" }, { "avrt", "kernel32" }, { "ntoskrnl", "ntdll" },
    };
    if (starts(n, "api-ms-win-crt-")) return "crt";
    if (starts(n, "api-ms-win-core-com-")) return "ole32";
    if (starts(n, "api-ms-win-core-registry-") || starts(n, "api-ms-win-security-") || starts(n, "api-ms-win-eventing-") || starts(n, "api-ms-win-service-")) return "advapi32";
    if (starts(n, "api-ms-win-core-shlwapi-") || starts(n, "api-ms-win-core-path-")) return "shlwapi";
    if (starts(n, "api-ms-win-core-version-")) return "version";
    if (starts(n, "api-ms-win-ntuser-") || starts(n, "ext-ms-win-ntuser-")) return "user32";
    if (starts(n, "api-ms-win-shcore-")) return "shcore";
    if (starts(n, "api-ms-win-mm-")) return "winmm";
    if (starts(n, "api-ms-win-") || starts(n, "ext-ms-")) return "kernel32";
    for (size_t k = 0; k < sizeof(map) / sizeof(*map); k++) if (!strcmp(map[k][0], n)) return map[k][1];
    for (size_t k = 0; k < sizeof(tables) / sizeof(*tables); k++) for (const Api *a = tables[k]; a->name; a++) if (!strcmp(a->dll, n)) return a->dll;
    return NULL;
}

Module *module_find(const char *name) {
    char n[64];
    base_name(name, n, sizeof(n));
    for (Module *m = atomic_load((Module *_Atomic *)&modules); m; m = m->next) if (!strcmp(m->name, n)) return m;
    return NULL;
}
Module *module_at(u64 a) { // không khóa: nt_core gọi trong lúc giữ khóa của nó
    for (Module *m = atomic_load((Module *_Atomic *)&modules); m; m = m->next) if (a - m->base < m->size) return m;
    return NULL;
}
static void link_module(Module *m) {
    Module **p = &modules;
    while (*p) p = &(*p)->next;
    atomic_store((Module *_Atomic *)p, m);
}

// ======== đọc PE ========

static u8 *opt_header(Module *m) { return (u8 *)m->base + rd32((u8 *)m->base + 0x3c) + 24; }
void *pe_dir(Module *m, int k, u32 *size) {
    if (!m || m->builtin) return NULL;
    u8 *o = opt_header(m);
    if ((u32)k >= rd32(o + 108)) return NULL;
    u32 rva = rd32(o + 112 + 8 * k), n = rd32(o + 116 + 8 * k);
    if (!rva || !n || (u64)rva + n > m->size) return NULL;
    if (size) *size = n;
    return (u8 *)m->base + rva;
}

u64 module_proc(Module *m, const char *name, u32 ordinal) {
    if (m->builtin) {
        if (name) return builtin_proc(IMG(m)->i.dll, name);
        static const struct { const char *dll; u32 n; const char *name; } by[] = {
            { "oleaut32", 2, "SysAllocString" }, { "oleaut32", 4, "SysAllocStringLen" }, { "oleaut32", 6, "SysFreeString" }, { "oleaut32", 7, "SysStringLen" }, { "oleaut32", 8, "VariantInit" }, { "oleaut32", 9, "VariantClear" }, { "oleaut32", 149, "SysStringByteLen" }, { "oleaut32", 150, "SysAllocStringByteLen" },
            { "comctl32", 17, "InitCommonControls" }, { "comctl32", 410, "SetWindowSubclass" }, { "comctl32", 411, "GetWindowSubclass" }, { "comctl32", 412, "RemoveWindowSubclass" }, { "comctl32", 413, "DefSubclassProc" }, { "xinput1_4", 2, "XInputGetState" }, { "xinput1_4", 3, "XInputSetState" }, { "xinput1_4", 100, "XInputGetState" },
        };
        for (size_t k = 0; k < sizeof(by) / sizeof(*by); k++) if (by[k].n == ordinal && !strcmp(by[k].dll, IMG(m)->i.dll)) return api_address(by[k].dll, by[k].name);
        return 0;
    }
    u32 size;
    u8 *b = (u8 *)m->base, *e = pe_dir(m, 0, &size);
    if (!e) return 0;
    u32 first = rd32(e + 16), nf = rd32(e + 20), nn = rd32(e + 24), k;
    u8 *fns = b + rd32(e + 28), *names = b + rd32(e + 32), *ords = b + rd32(e + 36);
    if (name) {
        u32 lo = 0, hi = nn; // tên trong bảng xuất xếp theo thứ tự byte
        while (lo < hi) { u32 mid = (lo + hi) / 2; if (strcmp((char *)b + rd32(names + 4 * mid), name) < 0) lo = mid + 1; else hi = mid; }
        if (lo == nn || strcmp((char *)b + rd32(names + 4 * lo), name)) return 0;
        k = rd16(ords + 2 * lo);
    } else k = ordinal - first;
    if (k >= nf) return 0;
    u32 rva = rd32(fns + 4 * k);
    if (!rva) return 0;
    if (b + rva < e || b + rva >= e + size) return m->base + rva;
    char fwd[300], *dot; // chuyển tiếp: "DLL.Ten" hoặc "DLL.#so"
    snprintf(fwd, sizeof(fwd), "%s", (char *)b + rva);
    dot = strrchr(fwd, '.');
    if (!dot) return 0;
    *dot = 0;
    Module *t = module_load(fwd, NULL);
    return !t ? 0 : dot[1] == '#' ? module_proc(t, NULL, (u32)atoi(dot + 2)) : module_proc(t, dot + 1, 0);
}

static bool file_exists(const char *p) { struct stat s; return !stat(p, &s) && S_ISREG(s.st_mode); }
static bool find_file(const char *name, char *host, size_t cap) { // như Windows: cạnh EXE, thư mục hiện tại, System32
    char t[1400], f[1100];
    snprintf(f, sizeof(f), "%s", name);
    const char *slash = strrchr(name, '\\'), *tail = strrchr(slash ? slash : name, '/') ? strrchr(slash ? slash : name, '/') : slash ? slash : name - 1;
    if (!strchr(tail + 1, '.')) strcat(f, ".dll");
    if (tail != name - 1) return path_host(f, host, cap) && file_exists(host);
    if (main_module) {
        snprintf(t, sizeof(t), "%s", main_module->path);
        char *s = strrchr(t, '\\');
        if (s) { snprintf(s + 1, sizeof(t) - (size_t)(s + 1 - t), "%s", f); if (path_host(t, host, cap) && file_exists(host)) return true; }
    }
    if (path_host(f, host, cap) && file_exists(host)) return true;
    snprintf(t, sizeof(t), "C:\\Windows\\System32\\%s", f);
    return path_host(t, host, cap) && file_exists(host);
}

// Ánh xạ tệp vào bộ nhớ và dời địa chỉ. Chưa nối hàm nhập.
static Image *map_image(const char *host, u32 *err) {
    *err = 126;
    int fd = open(host, O_RDONLY | O_CLOEXEC);
    struct stat st;
    if (fd < 0 || fstat(fd, &st)) { if (fd >= 0) close(fd); return NULL; }
    size_t len = (size_t)st.st_size;
    u8 *f = len >= 0x200 ? mmap(NULL, len, PROT_READ, MAP_PRIVATE, fd, 0) : MAP_FAILED;
    close(fd);
    *err = 193; // không phải chương trình Win64 hợp lệ
    if (f == MAP_FAILED) return NULL;
    u32 pe = rd32(f + 0x3c);
    u8 *b = NULL;
    if (rd16(f) != 0x5a4d || pe > len - 0x108 || rd32(f + pe) != 0x4550) goto bad;
    if (rd16(f + pe + 4) != 0x8664 || rd16(f + pe + 24) != 0x20b) { *err = 216; goto bad; } // EXE 32 bit hoặc ARM
    u8 *o = f + pe + 24;
    u32 sections = rd16(f + pe + 6), size = rd32(o + 56), headers = rd32(o + 60), flags = rd16(f + pe + 22);
    u64 want = rd64(o + 24);
    u8 *s = o + rd16(f + pe + 20);
    if (!size || size > 0x7fffffff || headers > len || headers > size || (u64)(s - f) + 40ull * sections > len) goto bad;
    u64 all = ((u64)size + 0xffff) & ~0xffffull;
    b = mmap((void *)want, all, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_FIXED_NOREPLACE, -1, 0);
    if (b != MAP_FAILED && (u64)b != want) { munmap(b, all); b = MAP_FAILED; } // nhân cũ không biết cờ NOREPLACE
    if (b == MAP_FAILED) {
        u8 *big = mmap(NULL, all + 0x10000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
        if (big == MAP_FAILED) { b = NULL; *err = 8; goto bad; }
        b = (u8 *)(((u64)big + 0xffff) & ~0xffffull); // Windows luôn đặt module ở bội của 64 KB
        if (b > big) munmap(big, (size_t)(b - big));
        if (big + 0x10000 > b) munmap(b + all, (size_t)(big + 0x10000 - b));
    }
    memcpy(b, f, headers);
    for (u32 k = 0; k < sections; k++, s += 40) {
        u64 va = rd32(s + 12), raw = rd32(s + 16), at = rd32(s + 20), vs = rd32(s + 8);
        if (vs && raw > ((vs + 0xfff) & ~0xfffull)) raw = (vs + 0xfff) & ~0xfffull;
        if (at > len) continue;
        if (raw > len - at) raw = len - at;
        if (va >= size) goto bad;
        if (raw > size - va) raw = size - va;
        memcpy(b + va, f + at, raw);
    }
    u32 rel = rd32(o + 108) > 5 ? rd32(o + 112 + 40) : 0, reln = rel ? rd32(o + 116 + 40) : 0;
    if ((u64)b != want) {
        if (!rel || flags & 1) { *err = 487; goto bad; }
        u64 d = (u64)b - want;
        for (u64 p = rel, end = (u64)rel + reln; p + 8 <= end && end <= size;) {
            u32 page = rd32(b + p), n = rd32(b + p + 4);
            if (n < 8) break;
            for (u64 q = p + 8; q + 2 <= p + n; q += 2) {
                u16 v = rd16(b + q); u64 at = (u64)page + (v & 0xfff);
                if (at + 8 > size) continue;
                if (v >> 12 == 10) { u64 x = rd64(b + at) + d; memcpy(b + at, &x, 8); }
                else if (v >> 12 == 3) { u32 x = rd32(b + at) + (u32)d; memcpy(b + at, &x, 4); }
            }
            p += n;
        }
        memcpy(b + pe + 24 + 24, &b, 8); // ImageBase trong header theo chỗ nằm thật
    }
    munmap(f, len);
    Image *im = calloc(1, sizeof(*im));
    if (!im) die("hết bộ nhớ");
    im->i.m.base = (u64)b;
    im->i.m.size = size;
    u32 entry = rd32(b + pe + 24 + 16);
    im->i.m.entry = entry ? (u64)b + entry : 0;
    im->i.m.refs = 1;
    im->i.tls_index = -1;
    path_win(host, im->i.m.path, sizeof(im->i.m.path));
    base_name(im->i.m.path, im->i.m.name, sizeof(im->i.m.name));
    *err = 0;
    return im;
bad:
    if (b) munmap(b, ((u64)rd32(f + pe + 24 + 56) + 0xffff) & ~0xffffull);
    munmap(f, len);
    return NULL;
}

// ======== TLS tĩnh ========

enum { TLS_MAX = 256 };
static Image *tls_mods[TLS_MAX];
static int tls_count;
typedef struct Attached { Thread *t; u64 *vec; struct Attached *next; } Attached;
static Attached *attached;
static pthread_mutex_t attached_lock = PTHREAD_MUTEX_INITIALIZER;

static void tls_block(u64 *vec, Image *im) {
    void *p = NULL;
    if (posix_memalign(&p, 64, im->i.tls_bytes + im->i.tls_zero + 64)) die("hết bộ nhớ cho TLS");
    memcpy(p, im->i.tls_init, im->i.tls_bytes);
    memset((u8 *)p + im->i.tls_bytes, 0, im->i.tls_zero);
    atomic_store((_Atomic u64 *)&vec[im->i.tls_index], (u64)p);
}
static void tls_register(Image *im) {
    u32 n; u8 *d = pe_dir(&im->i.m, 9, &n);
    if (!d) return;
    if (tls_count == TLS_MAX) die("quá nhiều module dùng TLS");
    im->i.tls_init = (u8 *)rd64(d); im->i.tls_bytes = rd64(d + 8) - rd64(d); im->i.tls_zero = rd32(d + 32);
    im->i.tls_callbacks = (u64 *)rd64(d + 24);
    im->i.tls_index = tls_count;
    if (rd64(d + 16)) *(u32 *)rd64(d + 16) = (u32)tls_count;
    pthread_mutex_lock(&attached_lock);
    tls_mods[tls_count++] = im;
    for (Attached *a = attached; a; a = a->next) tls_block(a->vec, im); // luồng đang sống cũng phải có ngay
    pthread_mutex_unlock(&attached_lock);
}
static void tls_attach(Thread *t) {
    Attached *a = calloc(1, sizeof(*a));
    if (a) a->vec = calloc(TLS_MAX, 8);
    if (!a || !a->vec) die("hết bộ nhớ cho TLS");
    a->t = t;
    pthread_mutex_lock(&attached_lock);
    for (int k = 0; k < tls_count; k++) if (tls_mods[k]) tls_block(a->vec, tls_mods[k]);
    a->next = attached; attached = a;
    *(u64 *)(t->teb + TEB_TLS) = (u64)a->vec;
    pthread_mutex_unlock(&attached_lock);
}
static void tls_detach(Thread *t) {
    pthread_mutex_lock(&attached_lock);
    for (Attached **p = &attached; *p; p = &(*p)->next) if ((*p)->t == t) {
        Attached *a = *p; *p = a->next;
        for (int k = 0; k < tls_count; k++) free((void *)a->vec[k]);
        *(u64 *)(t->teb + TEB_TLS) = 0;
        free(a->vec); free(a);
        break;
    }
    pthread_mutex_unlock(&attached_lock);
}

static bool notify(Thread *t, Image *im, u32 reason) {
    u64 a[3] = { im->i.m.base, reason, 0 };
    for (u64 *p = im->i.tls_callbacks; p && *p; p++) guest_call(&t->cpu, *p, 3, a);
    if (im->i.exe || !im->i.m.entry || (im->i.quiet && reason >= 2)) return true;
    a[2] = reason < 2 && !init_first->i.exe ? 1 : 0;
    return (u32)guest_call(&t->cpu, im->i.m.entry, 3, a) != 0 || reason != 1;
}
void modules_attach(Thread *t, u32 reason) {
    if (reason == 1 || reason == 2) tls_attach(t);
    Image *list[1024]; int n = 0;
    pthread_mutex_lock(&load_lock);
    for (Image *i = init_first; i && n < 1024; i = i->i.next_init) if (reason == 1 ? !i->i.started : i->i.started) list[n++] = i;
    if (reason == 1) {
        for (int k = 0; k < n; k++) { list[k]->i.started = true; if (!notify(t, list[k], 1)) die("%s không khởi động được", list[k]->i.m.name); }
    } else if (reason == 2) { for (int k = 0; k < n; k++) notify(t, list[k], 2); }
    else for (int k = n; k--;) notify(t, list[k], reason);
    pthread_mutex_unlock(&load_lock);
    if (reason == 3) { gui_thread_exit(t); tls_detach(t); }
}

// ======== nạp và nối ========

static u32 missing_functions;
static bool check_mode;
static u64 import_one(Module *from, Module *dll, const char *dll_name, u64 entry) {
    const char *name = entry >> 63 ? NULL : (char *)from->base + (u32)entry + 2;
    u64 v = module_proc(dll, name, (u16)entry);
    if (v) return v;
    missing_functions++;
    char shown[32];
    if (!name) snprintf(shown, sizeof(shown), "#%u", (u16)entry);
    const char *keep = strdup(name ? name : shown);
    if (check_mode) printf("  thiếu %s.%s\n", dll_name, keep);
    log_api("%s cần %s.%s, engine chưa có", from->name, dll_name, keep);
    return native_stub(strdup(dll_name), keep, NULL); // chỉ dừng nếu chương trình thật sự gọi tới
}
static Module *load(const char *name, u32 *err, int depth);
static bool bind_imports(Image *im, u32 *err, int depth) {
    Module *m = &im->i.m;
    u8 *b = (u8 *)m->base, *d = pe_dir(m, 1, NULL);
    for (; d && rd32(d + 12); d += 20) {
        const char *dll = (char *)b + rd32(d + 12);
        Module *t = load(dll, err, depth + 1);
        if (!t) {
            fprintf(check_mode ? stdout : stderr, check_mode ? "  thiếu cả thư viện %s\n" : "vigil: không tìm thấy %s\n", dll);
            if (!check_mode) return false;
            missing_functions++;
            continue;
        }
        u8 *iat = b + rd32(d + 16), *look = rd32(d) ? b + rd32(d) : iat;
        for (u64 v; (v = rd64(look)); look += 8, iat += 8) { u64 a = import_one(m, t, dll, v); memcpy(iat, &a, 8); }
    }
    return true;
}
static void protect_sections(Module *m) {
    u8 *pe = (u8 *)m->base + rd32((u8 *)m->base + 0x3c), *s = pe + 24 + rd16(pe + 20);
    for (int n = rd16(pe + 6); n--; s += 40) {
        u32 f = rd32(s + 36), size = rd32(s + 8) > rd32(s + 16) ? rd32(s + 8) : rd32(s + 16), old;
        if (f >> 31 || !size) continue;
        vm_protect(m->base + rd32(s + 12), size, f >> 29 & 1 ? 0x20 : 0x02, &old);
    }
}
static void ldr_add(Image *im);

static Module *load_builtin(const char *file, const char *dll) {
    Image *im = calloc(1, sizeof(*im));
    // Có chương trình đọc header PE của kernel32: cho nó một vỏ PE hợp lệ mà không có section hay bảng xuất.
    u8 *b = mmap(NULL, 0x20000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (!im || b == MAP_FAILED) die("hết bộ nhớ");
    b = (u8 *)(((u64)b + 0xffff) & ~0xffffull);
    memcpy(b, "MZ", 2); b[0x3c] = 0x80;
    u8 *h = b + 0x80, *o = h + 24;
    memcpy(h, "PE\0\0\x64\x86", 6); h[20] = 0xf0; h[22] = 0x22; h[23] = 0x20;
    memcpy(o, "\x0b\x02", 2); memcpy(o + 24, &b, 8); o[33] = 0x10; o[37] = 0x02; o[57] = 0x10; o[61] = 0x02; o[68] = 2; o[108] = 16;
    im->i.m.base = (u64)b; im->i.m.size = 0x1000; im->i.m.builtin = true; im->i.m.refs = 1; im->i.tls_index = -1; im->i.started = true;
    snprintf(im->i.m.name, sizeof(im->i.m.name), "%s", file);
    snprintf(im->i.m.path, sizeof(im->i.m.path), "C:\\Windows\\System32\\%s", file);
    snprintf(im->i.dll, sizeof(im->i.dll), "%s", dll);
    link_module(&im->i.m);
    ldr_add(im);
    return &im->i.m;
}
static void unlink_image(Image *im) {
    for (Module **p = &modules; *p; p = &(*p)->next) if (*p == &im->i.m) { atomic_store((Module *_Atomic *)p, im->i.m.next); break; }
    for (Image **p = &init_first; *p; p = &(*p)->i.next_init) if (*p == im) { *p = im->i.next_init; break; }
    for (init_last = &init_first; *init_last; init_last = &(*init_last)->i.next_init) {}
}
static Module *load(const char *name, u32 *err, int depth) {
    char file[64], bare[64], host[1200];
    base_name(name, file, sizeof(file));
    Module *m = module_find(file);
    if (m) { m->refs++; return m; }
    if (depth > 64) { *err = 126; return NULL; }
    snprintf(bare, sizeof(bare), "%s", file);
    char *dot = strrchr(bare, '.');
    if (dot && !strcmp(dot, ".dll")) *dot = 0;
    const char *dll = builtin_name(bare);
    if (dll) return load_builtin(file, dll);
    *err = 126;
    if (!find_file(name, host, sizeof(host))) return NULL;
    Image *im = map_image(host, err);
    if (!im) return NULL;
    link_module(&im->i.m); // trước khi nối: hai DLL có thể cần lẫn nhau
    if (!bind_imports(im, err, depth)) { unlink_image(im); return NULL; }
    tls_register(im);
    if (!check_mode) protect_sections(&im->i.m);
    *init_last = im; init_last = &im->i.next_init; // DLL phụ thuộc đã vào danh sách trước
    ldr_add(im);
    return &im->i.m;
}
Module *module_load(const char *name, u32 *err) {
    u32 e = 0;
    pthread_mutex_lock(&load_lock);
    Module *m = load(name, &e, 0);
    for (Image *i = init_first; m && self && i; i = i->i.next_init) if (!i->i.started && !i->i.exe) {
        i->i.started = true;
        if (!notify(self, i, 1)) { e = 1114; if (&i->i.m == m) { unlink_image(i); m = NULL; break; } }
    }
    pthread_mutex_unlock(&load_lock);
    if (err) *err = e;
    return m;
}
static bool module_unload(Module *m) {
    pthread_mutex_lock(&load_lock);
    bool gone = !m->builtin && !IMG(m)->i.exe && --m->refs == 0;
    if (gone) {
        Image *im = IMG(m);
        notify(self, im, 0);
        unlink_image(im);
        if (im->i.tls_index >= 0) { pthread_mutex_lock(&attached_lock); tls_mods[im->i.tls_index] = NULL; pthread_mutex_unlock(&attached_lock); }
        if (im->i.ldr) for (int k = 0; k < 3; k++) { u64 *l = (u64 *)(im->i.ldr + 16 * k); *(u64 *)l[1] = l[0]; *(u64 *)(l[0] + 8) = l[1]; }
        code_changed(m->base, m->size);
        munmap((void *)m->base, (m->size + 0xffff) & ~0xffffull); // Module để lại: luồng khác có thể đang đi qua danh sách
    }
    pthread_mutex_unlock(&load_lock);
    return true;
}

// ======== PEB: có chương trình đi thẳng vào đây để tìm module và dòng lệnh ========

static u8 *peb, *ldr;
static void uni(u8 *at, const char *s) { // UNICODE_STRING
    size_t n = a2w(s, -1, NULL, 0);
    u16 *w = calloc(n + 1, 2);
    if (!w) die("hết bộ nhớ");
    a2w(s, -1, w, n + 1);
    u16 b = (u16)(n * 2), c = (u16)(b + 2);
    memcpy(at, &b, 2); memcpy(at + 2, &c, 2); memcpy(at + 8, &w, 8);
}
static void ldr_add(Image *im) {
    if (!ldr) return;
    u8 *e = calloc(1, 0x140);
    if (!e) return;
    im->i.ldr = e;
    for (int k = 0; k < 3; k++) { // ba danh sách vòng: thứ tự nạp, thứ tự bộ nhớ, thứ tự khởi tạo
        u64 head = (u64)ldr + 0x10 + 16 * (u64)k, at = (u64)e + 16 * (u64)k, last = *(u64 *)(head + 8);
        *(u64 *)at = head; *(u64 *)(at + 8) = last;
        *(u64 *)(head + 8) = at; *(u64 *)last = at;
    }
    *(u64 *)(e + 0x30) = im->i.m.base; *(u64 *)(e + 0x38) = im->i.m.entry; *(u32 *)(e + 0x40) = (u32)im->i.m.size;
    uni(e + 0x48, im->i.m.path); uni(e + 0x58, im->i.m.name);
    *(u32 *)(e + 0x68) = 0x84004; *(u16 *)(e + 0x6c) = 1; *(i16 *)(e + 0x6e) = (i16)im->i.tls_index;
}
static void peb_init(void) {
    peb = calloc(1, 0x1000); ldr = calloc(1, 0x100);
    if (!peb || !ldr) die("hết bộ nhớ");
    peb_address = (u64)peb;
    *(u32 *)ldr = 0x58; ldr[4] = 1;
    for (int k = 0; k < 3; k++) { u64 h = (u64)ldr + 0x10 + 16 * (u64)k; *(u64 *)h = *(u64 *)(h + 8) = h; }
    *(u64 *)(peb + 0x18) = (u64)ldr;
    *(u32 *)(peb + 0xb8) = (u32)sysconf(_SC_NPROCESSORS_ONLN);
    *(u32 *)(peb + 0x118) = 10; *(u16 *)(peb + 0x120) = 19045; *(u32 *)(peb + 0x124) = 2;
    *(u32 *)(peb + 0x2c0) = 1;
}
static void peb_finish(void) {
    u8 *p = calloc(1, 0x500), *o = opt_header(main_module);
    if (!p) die("hết bộ nhớ");
    *(u64 *)(peb + 0x10) = main_module->base;
    *(u64 *)(peb + 0x20) = (u64)p;
    *(u32 *)(peb + 0x128) = rd16(o + 68);
    u64 heap = api_address("kernel32", "GetProcessHeap");
    if (heap) *(u64 *)(peb + 0x30) = guest_call(&self->cpu, heap, 0, NULL);
    *(u32 *)p = *(u32 *)(p + 4) = 0x440; *(u32 *)(p + 8) = 1;
    for (int k = 0; k < 3; k++) *(u64 *)(p + 0x20 + 8 * k) = std_handle(k);
    char dir[1100]; snprintf(dir, sizeof(dir), "%s", main_module->path);
    char *s = strrchr(dir, '\\'); if (s) s[1] = 0;
    uni(p + 0x38, dir); uni(p + 0x50, dir); uni(p + 0x60, main_module->path); uni(p + 0x70, cmdline_utf8);
    u64 env = api_address("kernel32", "GetEnvironmentStringsW");
    if (env) *(u64 *)(p + 0x80) = guest_call(&self->cpu, env, 0, NULL);
}

// ======== LoadLibrary và họ hàng ========

#define F(n) static u64 f_##n(Cpu *c)
static u64 fail(Cpu *c, u32 e) { set_err(c, e); return 0; }
static char *str_arg(Cpu *c, int i, bool w) { // người gọi free
    if (!w) return strdup(P(char, i));
    size_t n = w2a(P(u16, i), -1, NULL, 0);
    char *s = malloc(n + 1);
    if (s) w2a(P(u16, i), -1, s, n + 1);
    return s;
}
static u64 get_module(Cpu *c, bool w) {
    if (!arg(c, 0)) return main_module->base;
    char *s = str_arg(c, 0, w); Module *m = module_find(s);
    free(s);
    return m ? m->base : fail(c, 126);
}
F(GetModuleHandleA) { return get_module(c, false); }
F(GetModuleHandleW) { return get_module(c, true); }
static u64 get_module_ex(Cpu *c, bool w) {
    u32 fl = U32(0); u64 *out = P(u64, 2); Module *m;
    if (!out) return fail(c, 87);
    *out = 0;
    if (!arg(c, 1)) m = main_module;
    else if (fl & 4) m = module_at(arg(c, 1));
    else { char *s = str_arg(c, 1, w); m = module_find(s); free(s); }
    if (!m) return fail(c, 126);
    if (fl & 1) m->refs = 1 << 29; else if (!(fl & 2)) m->refs++;
    *out = m->base;
    return 1;
}
F(GetModuleHandleExA) { return get_module_ex(c, false); }
F(GetModuleHandleExW) { return get_module_ex(c, true); }
static u64 module_file(Cpu *c, bool w) {
    Module *m = arg(c, 0) ? module_at(arg(c, 0)) : main_module; u32 cap = U32(2);
    if (!m) return fail(c, 126);
    if (!cap) return fail(c, 122);
    size_t n = w ? a2w(m->path, -1, P(u16, 1), cap) : (size_t)snprintf(P(char, 1), cap, "%s", m->path);
    if (n >= cap) { set_err(c, 122); return cap; }
    set_err(c, 0);
    return n;
}
F(GetModuleFileNameA) { return module_file(c, false); }
F(GetModuleFileNameW) { return module_file(c, true); }
static u64 load_library(Cpu *c, bool w, u32 flags) {
    if (!arg(c, 0)) return fail(c, 87);
    char *s = str_arg(c, 0, w); u32 e = 0;
    if (flags & 0x62) { // chỉ xem như dữ liệu: không chạy, không nối
        char host[1200]; Module *m = module_find(s);
        if (!m && find_file(s, host, sizeof(host))) {
            Image *im = map_image(host, &e);
            if (im) { im->i.started = im->i.quiet = true; im->i.m.entry = 0; pthread_mutex_lock(&load_lock); link_module(&im->i.m); pthread_mutex_unlock(&load_lock); m = &im->i.m; }
        } else if (!m) e = 2;
        free(s);
        return m ? m->base : fail(c, e);
    }
    Module *m = module_load(s, &e);
    log_api("LoadLibrary %s = %lx (%u)", s, m ? (long)m->base : 0, e);
    free(s);
    return m ? m->base : fail(c, e ? e : 126);
}
F(LoadLibraryA) { return load_library(c, false, 0); }
F(LoadLibraryW) { return load_library(c, true, 0); }
F(LoadLibraryExA) { return load_library(c, false, U32(2)); }
F(LoadLibraryExW) { return load_library(c, true, U32(2)); }
F(FreeLibrary) { Module *m = module_at(arg(c, 0)); return m ? module_unload(m) : fail(c, 6); }
F(DisableThreadLibraryCalls) { Module *m = module_at(arg(c, 0)); if (!m) return fail(c, 126); IMG(m)->i.quiet = true; return 1; }
F(GetProcAddress) {
    Module *m = arg(c, 0) ? module_at(arg(c, 0)) : main_module; u64 n = arg(c, 1);
    u64 v = !m ? 0 : n >> 16 ? module_proc(m, (char *)n, 0) : module_proc(m, NULL, (u32)n);
    if (!v && n >> 16) log_api("GetProcAddress %s.%s: không có", m ? m->name : "?", (char *)n);
    return v ? v : fail(c, m ? 127 : 126);
}
// __delayload trên Windows mới: nối một hàm nạp trễ
F(ResolveDelayLoadedAPI) {
    Module *m = module_at(arg(c, 0)); u8 *d = P(u8, 1); u64 *slot = P(u64, 4), b = arg(c, 0);
    if (!m) return 0;
    u64 k = (u64)slot - (b + rd32(d + 12)), entry = rd64((u8 *)b + rd32(d + 16) + k);
    const char *dll = (char *)b + rd32(d + 4); u32 e;
    Module *t = module_load(dll, &e);
    if (!t) die("không tìm thấy %s (nạp trễ)", dll);
    *(u64 *)(b + rd32(d + 8)) = t->base;
    return *slot = import_one(m, t, dll, entry);
}
F(LdrGetDllHandle) { u8 *s = P(u8, 2); char n[600]; w2a((u16 *)rd64(s + 8), rd16(s) / 2, n, sizeof(n)); Module *m = module_find(n); if (!m) return 0xc0000135; *P(u64, 3) = m->base; return 0; }
F(LdrLoadDll) { u8 *s = P(u8, 2); char n[600]; w2a((u16 *)rd64(s + 8), rd16(s) / 2, n, sizeof(n)); Module *m = module_load(n, NULL); if (!m) return 0xc0000135; *P(u64, 3) = m->base; return 0; }
F(LdrGetProcedureAddress) {
    Module *m = module_at(arg(c, 0)); u8 *s = P(u8, 1); char n[300] = "";
    if (s) snprintf(n, sizeof(n), "%.*s", rd16(s), (char *)rd64(s + 8));
    u64 v = m ? module_proc(m, s ? n : NULL, U32(2)) : 0;
    if (!v) return 0xc0000139;
    *P(u64, 3) = v;
    return 0;
}

// ---- tài nguyên: cây ba tầng loại, tên, ngôn ngữ ----
static u8 *res_root(Module *m, u32 *size) { return pe_dir(m, 2, size); }
static bool res_same(u8 *root, u32 id, u64 want, bool w) {
    if (!(want >> 16)) return id == want;
    char t[64]; int n = 0;
    for (;; n++) { u32 ch = w ? ((u16 *)want)[n] : ((u8 *)want)[n]; if (!ch || n == 63) break; t[n] = (char)toupper((int)(ch < 128 ? ch : '?')); }
    t[n] = 0;
    if (t[0] == '#') return id == (u32)atoi(t + 1);
    if (!(id >> 31)) return false;
    u8 *s = root + (id & 0x7fffffff);
    if (rd16(s) != n) return false;
    for (int k = 0; k < n; k++) { u32 ch = rd16(s + 2 + 2 * k); if (toupper((int)(ch < 128 ? ch : '?')) != t[k]) return false; }
    return true;
}
static u8 *res_step(u8 *root, u8 *dir, u64 want, bool w, bool any) {
    int n = rd16(dir + 12) + rd16(dir + 14);
    for (int k = 0; k < n; k++) { u8 *e = dir + 16 + 8 * k; if (any || res_same(root, rd32(e), want, w)) return root + (rd32(e + 4) & 0x7fffffff); }
    return NULL;
}
static u64 find_resource(Cpu *c, u64 type, u64 name, u32 lang, bool w) {
    Module *m = arg(c, 0) ? module_at(arg(c, 0) & ~3ull) : main_module; u32 size;
    u8 *root = m ? res_root(m, &size) : NULL;
    if (!root) return fail(c, 1812);
    u8 *t = res_step(root, root, type, w, false);
    if (!t) return fail(c, 1813);
    u8 *n = res_step(root, t, name, w, false);
    if (!n) return fail(c, 1814);
    u8 *l = lang ? res_step(root, n, lang, w, false) : NULL;
    if (!l) l = res_step(root, n, 0, w, true);
    return l ? (u64)l : fail(c, 1815);
}
F(FindResourceA) { return find_resource(c, arg(c, 2), arg(c, 1), 0, false); }
F(FindResourceW) { return find_resource(c, arg(c, 2), arg(c, 1), 0, true); }
F(FindResourceExA) { return find_resource(c, arg(c, 1), arg(c, 2), U32(3) & 0xffff, false); }
F(FindResourceExW) { return find_resource(c, arg(c, 1), arg(c, 2), U32(3) & 0xffff, true); }
F(LoadResource) { Module *m = arg(c, 0) ? module_at(arg(c, 0) & ~3ull) : main_module; return m && arg(c, 1) ? m->base + rd32(P(u8, 1)) : 0; }
F(LockResource) { return arg(c, 0); }
F(SizeofResource) { return arg(c, 1) ? rd32(P(u8, 1) + 4) : 0; }
F(FreeResource) { (void)c; return 0; }
static u64 res_id(u8 *root, u32 id, bool w) { // người nhận chỉ dùng trong lúc callback: để rò vài byte cho chữ có tên
    if (!(id >> 31)) return id;
    u8 *s = root + (id & 0x7fffffff); int n = rd16(s);
    if (w) { u16 *t = calloc((size_t)n + 1, 2); if (t) memcpy(t, s + 2, (size_t)n * 2); return (u64)t; }
    char *t = calloc((size_t)n + 1, 4); if (t) w2a((u16 *)(s + 2), n, t, (size_t)n * 4 + 1); return (u64)t;
}
static u64 enum_res(Cpu *c, int level, bool w) { // 0 loại, 1 tên, 2 ngôn ngữ
    Module *m = arg(c, 0) ? module_at(arg(c, 0) & ~3ull) : main_module; u32 size;
    u8 *root = m ? res_root(m, &size) : NULL, *d = root;
    u64 mod = arg(c, 0), a1 = arg(c, 1), a2 = arg(c, 2), fn = arg(c, level + 1), param = arg(c, level + 2);
    if (!root) return fail(c, 1812);
    if (level > 0) d = res_step(root, d, a1, w, false);
    if (d && level > 1) d = res_step(root, d, a2, w, false);
    if (!d) return fail(c, level > 1 ? 1814 : 1813);
    for (int k = 0, n = rd16(d + 12) + rd16(d + 14); k < n; k++) {
        u64 id = res_id(root, rd32(d + 16 + 8 * k), w), a[5] = { mod, id, param };
        if (level == 1) { a[1] = a1; a[2] = id; a[3] = param; }
        if (level == 2) { a[1] = a1; a[2] = a2; a[3] = id; a[4] = param; }
        if (!(u32)guest_call(c, fn, 3 + level, a)) return 0;
    }
    return 1;
}
F(EnumResourceTypesA) { return enum_res(c, 0, false); }
F(EnumResourceTypesW) { return enum_res(c, 0, true); }
F(EnumResourceNamesA) { return enum_res(c, 1, false); }
F(EnumResourceNamesW) { return enum_res(c, 1, true); }
F(EnumResourceLanguagesA) { return enum_res(c, 2, false); }
F(EnumResourceLanguagesW) { return enum_res(c, 2, true); }

#define K(n) { "kernel32", #n, f_##n, NULL },
#define N(n) { "ntdll", #n, f_##n, NULL },
const Api api_loader[] = {
    K(GetModuleHandleA) K(GetModuleHandleW) K(GetModuleHandleExA) K(GetModuleHandleExW) K(GetModuleFileNameA) K(GetModuleFileNameW)
    K(LoadLibraryA) K(LoadLibraryW) K(LoadLibraryExA) K(LoadLibraryExW) K(FreeLibrary) K(DisableThreadLibraryCalls) K(GetProcAddress) K(ResolveDelayLoadedAPI)
    K(FindResourceA) K(FindResourceW) K(FindResourceExA) K(FindResourceExW) K(LoadResource) K(LockResource) K(SizeofResource) K(FreeResource)
    K(EnumResourceTypesA) K(EnumResourceTypesW) K(EnumResourceNamesA) K(EnumResourceNamesW) K(EnumResourceLanguagesA) K(EnumResourceLanguagesW)
    N(LdrGetDllHandle) N(LdrLoadDll) N(LdrGetProcedureAddress)
    { NULL, NULL, NULL, NULL }
};

// ======== mở EXE ========

static const char *load_error(u32 e) {
    return e == 216 ? "đây không phải EXE x64 (có thể là bản 32 bit)" : e == 193 ? "tệp không phải EXE Windows hợp lệ" : e == 487 ? "vùng địa chỉ EXE cần đã bị chiếm" : e == 8 ? "không đủ bộ nhớ" : "không mở được tệp";
}
// Nạp EXE và mọi DLL nó cần. check_only: chỉ in những hàm engine còn thiếu.
void pe_start(const char *host_exe, bool check_only) {
    pthread_mutexattr_t a;
    pthread_mutexattr_init(&a); pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE);
    pthread_mutex_init(&load_lock, &a);
    check_mode = check_only;
    index_tables();
    peb_init();
    u32 e;
    Image *im = map_image(host_exe, &e);
    if (!im) die("%s: %s", host_exe, load_error(e));
    im->i.exe = true;
    main_module = &im->i.m;
    link_module(main_module);
    ldr_add(im); // EXE luôn đứng đầu danh sách của PEB
    load("ntdll.dll", &e, 0); load("kernel32.dll", &e, 0);
    if (!bind_imports(im, &e, 0)) die("không chạy được %s", main_module->name);
    tls_register(im);
    if (check_only) {
        printf("%s: %u hàm hoặc thư viện còn thiếu\n", main_module->name, missing_functions);
        exit(missing_functions != 0);
    }
    protect_sections(main_module);
    *init_last = im; init_last = &im->i.next_init;
    u8 *o = opt_header(main_module);
    self = thread_new(rd64(o + 72) < 1 << 20 ? 1 << 20 : rd64(o + 72));
    if (!self) die("không cấp được luồng chính");
    peb_finish();
}
