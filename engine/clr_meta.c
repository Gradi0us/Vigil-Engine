// Đọc metadata của tệp .NET (ECMA-335 phần II) và tìm assembly.
#include "clr.h"
#include <dirent.h>
#include <fcntl.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

Image *clr_images, *corlib;

// ---- lược đồ các bảng: '2' '4' số cố định, HS HG HB heap, 0x40+t dòng của bảng t, 0x80+k chỉ số mã hoá ----
enum { CI_TDR = 0x80, CI_CONST, CI_CA, CI_FM, CI_DS, CI_MRP, CI_SEM, CI_MDR, CI_MF, CI_IMPL, CI_CAT, CI_RS, CI_TMD };
#define TB(t) (0x40 + (t))
enum { HS = 1, HG, HB };
static const u8 schema[45][10] = {
    [T_MODULE] = { '2', HS, HG, HG, HG }, [T_TYPEREF] = { CI_RS, HS, HS }, [T_TYPEDEF] = { '4', HS, HS, CI_TDR, TB(T_FIELD), TB(T_METHOD) }, [T_FIELDPTR] = { TB(T_FIELD) },
    [T_FIELD] = { '2', HS, HB }, [T_METHODPTR] = { TB(T_METHOD) }, [T_METHOD] = { '4', '2', '2', HS, HB, TB(T_PARAM) }, [T_PARAMPTR] = { TB(T_PARAM) }, [T_PARAM] = { '2', '2', HS },
    [T_IFACEIMPL] = { TB(T_TYPEDEF), CI_TDR }, [T_MEMBERREF] = { CI_MRP, HS, HB }, [T_CONSTANT] = { '2', CI_CONST, HB }, [T_CUSTOMATTR] = { CI_CA, CI_CAT, HB }, [T_FIELDMARSHAL] = { CI_FM, HB },
    [T_DECLSEC] = { '2', CI_DS, HB }, [T_CLASSLAYOUT] = { '2', '4', TB(T_TYPEDEF) }, [T_FIELDLAYOUT] = { '4', TB(T_FIELD) }, [T_SIGNATURE] = { HB }, [T_EVENTMAP] = { TB(T_TYPEDEF), TB(T_EVENT) },
    [T_EVENTPTR] = { TB(T_EVENT) }, [T_EVENT] = { '2', HS, CI_TDR }, [T_PROPMAP] = { TB(T_TYPEDEF), TB(T_PROPERTY) }, [T_PROPPTR] = { TB(T_PROPERTY) }, [T_PROPERTY] = { '2', HS, HB },
    [T_METHODSEM] = { '2', TB(T_METHOD), CI_SEM }, [T_METHODIMPL] = { TB(T_TYPEDEF), CI_MDR, CI_MDR }, [T_MODULEREF] = { HS }, [T_TYPESPEC] = { HB }, [T_IMPLMAP] = { '2', CI_MF, HS, TB(T_MODULEREF) },
    [T_FIELDRVA] = { '4', TB(T_FIELD) }, [T_ENCLOG] = { '4', '4' }, [T_ENCMAP] = { '4' }, [T_ASSEMBLY] = { '4', '2', '2', '2', '2', '4', HB, HS, HS }, [T_ASMPROC] = { '4' }, [T_ASMOS] = { '4', '4', '4' },
    [T_ASMREF] = { '2', '2', '2', '2', '4', HB, HS, HS, HB }, [T_ASMREFPROC] = { '4', TB(T_ASMREF) }, [T_ASMREFOS] = { '4', '4', '4', TB(T_ASMREF) }, [T_FILE] = { '4', HS, HB },
    [T_EXPTYPE] = { '4', '4', HS, HS, CI_IMPL }, [T_MANRES] = { '4', '4', HS, CI_IMPL }, [T_NESTED] = { TB(T_TYPEDEF), TB(T_TYPEDEF) }, [T_GENPARAM] = { '2', '2', CI_TMD, HS },
    [T_METHODSPEC] = { CI_MDR, HB }, [T_GENPARAMCON] = { TB(T_GENPARAM), CI_TDR },
};
static const struct { u8 bits, t[22]; } coded[] = { // 0xff: hết
    { 2, { T_TYPEDEF, T_TYPEREF, T_TYPESPEC, 0xff } }, { 2, { T_FIELD, T_PARAM, T_PROPERTY, 0xff } },
    { 5, { T_METHOD, T_FIELD, T_TYPEREF, T_TYPEDEF, T_PARAM, T_IFACEIMPL, T_MEMBERREF, T_MODULE, T_DECLSEC, T_PROPERTY, T_EVENT, T_SIGNATURE, T_MODULEREF, T_TYPESPEC, T_ASSEMBLY, T_ASMREF, T_FILE, T_EXPTYPE, T_MANRES, T_GENPARAM, 0xff } },
    { 1, { T_FIELD, T_PARAM, 0xff } }, { 2, { T_TYPEDEF, T_METHOD, T_ASSEMBLY, 0xff } }, { 3, { T_TYPEDEF, T_TYPEREF, T_MODULEREF, T_METHOD, T_TYPESPEC, 0xff } }, { 1, { T_EVENT, T_PROPERTY, 0xff } },
    { 1, { T_METHOD, T_MEMBERREF, 0xff } }, { 1, { T_FIELD, T_METHOD, 0xff } }, { 2, { T_FILE, T_ASMREF, T_EXPTYPE, 0xff } }, { 3, { T_METHOD, T_MEMBERREF, 0xff } },
    { 2, { T_MODULE, T_MODULEREF, T_ASMREF, T_TYPEREF, 0xff } }, { 1, { T_TYPEDEF, T_METHOD, 0xff } },
};
#define R16(p) (*(const __attribute__((aligned(1))) u16 *)(p))
#define R32(p) (*(const __attribute__((aligned(1))) u32 *)(p))
#define R64(p) (*(const __attribute__((aligned(1))) u64 *)(p))

u32 md(Image *im, int table, u32 row, int col) {
    const Table *t = &im->t[table];
    if (unlikely(row - 1 >= t->rows)) return 0;
    const u8 *p = t->data + (size_t)(row - 1) * t->size + t->off[col];
    return t->w[col] == 2 ? R16(p) : R32(p);
}
const u8 *md_columns(int t); const u8 *md_columns(int t) { return schema[t]; }
u32 sig_u(const u8 **pp) {
    const u8 *p = *pp;
    if (!(*p & 0x80)) { *pp = p + 1; return *p; }
    if (!(*p & 0x40)) { *pp = p + 2; return (u32)(p[0] & 0x3f) << 8 | p[1]; }
    *pp = p + 4; return (u32)(p[0] & 0x1f) << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3];
}
i32 sig_i(const u8 **pp) {
    const u8 b = **pp; const u32 v = sig_u(pp);
    if (!(v & 1)) return (i32)(v >> 1);
    return (i32)(v >> 1) - (!(b & 0x80) ? 0x40 : !(b & 0x40) ? 0x2000 : 0x10000000);
}
const u8 *md_blob(Image *im, u32 off, u32 *len) {
    static const u8 none[4];
    if (off >= im->blob_n) { if (len) *len = 0; return none; }
    const u8 *p = im->blob + off; const u32 n = sig_u(&p);
    if (len) *len = n;
    return p;
}
u32 md_find(Image *im, int table, int col, u32 key) { // xếp tăng dần theo col, theo chuẩn; tệp xếp sai thì dò thẳng
    const u32 n = im->t[table].rows; if (unlikely(im->dyn != NULL)) { for (u32 i = 1; i <= n; i++) if (md(im, table, i, col) == key) return i; return 0; }
    u32 lo = 1, hi = n + 1;
    while (lo < hi) { const u32 mid = lo + (hi - lo) / 2; if (md(im, table, mid, col) < key) lo = mid + 1; else hi = mid; }
    if (lo <= n && md(im, table, lo, col) == key) return lo;
    return 0;
}
u32 md_list_end(Image *im, int table, u32 row, int col, int child) { if (unlikely(im->dyn != NULL) && table == T_TYPEDEF) return dyn_list_end(im, row, col); return row < im->t[table].rows ? md(im, table, row + 1, col) : im->t[child].rows + 1; }
u32 tok_typedefref(u32 v) { static const u8 t[4] = { T_TYPEDEF, T_TYPEREF, T_TYPESPEC, 0 }; return v >> 2 ? (u32)t[v & 3] << 24 | v >> 2 : 0; }
const u8 *image_rva(Image *im, u32 rva) {
    if (unlikely(im->dyn != NULL)) return dyn_rva(im, rva);
    for (int i = 0; i < im->nsect; i++) {
        const u8 *s = im->sect + 40 * i; const u32 va = R32(s + 12), raw = R32(s + 16), at = R32(s + 20), vs = R32(s + 8);
        if (rva >= va && rva < va + (vs > raw ? vs : raw)) {
            if (rva - va >= raw) { static u8 *zero; if (!zero) zero = perm(1 << 16); return zero; } // phần không có trong tệp là số 0
            return (size_t)at + (rva - va) < im->file_size ? im->file + at + (rva - va) : NULL;
        }
    }
    return NULL;
}
static u32 name_hash(const char *ns, const char *n) { u32 h = 5381; for (; *ns; ns++) h = h * 33 ^ (u8)*ns; h = h * 33 ^ '.'; for (; *n; n++) h = h * 33 ^ (u8)*n; return h ^ h >> 15; }

void md_widths(Table *all, u8 heaps); void md_widths(Table *all, u8 heaps) { // cỡ cột theo số dòng của các bảng
    for (int i = 0; i <= T_GENPARAMCON; i++) {
        Table *t = &all[i]; u32 off = 0; int c = 0;
        for (; c < 9 && schema[i][c]; c++) {
            const u8 k = schema[i][c]; int w;
            if (k == '2') w = 2; else if (k == '4') w = 4; else if (k == HS) w = heaps & 1 ? 4 : 2; else if (k == HG) w = heaps & 2 ? 4 : 2; else if (k == HB) w = heaps & 4 ? 4 : 2;
            else if (k < 0x80) { u32 r = all[k - 0x40].rows; w = r < 0x10000 ? 2 : 4; }
            else { u32 max = 0; for (const u8 *q = coded[k - 0x80].t; *q != 0xff; q++) if (all[*q].rows > max) max = all[*q].rows; w = max < (0x10000u >> coded[k - 0x80].bits) ? 2 : 4; }
            t->off[c] = (u8)off; t->w[c] = (u8)w; off += (u32)w;
        }
        t->ncol = (u8)c; t->size = (u16)off;
    }
}
static Image *image_parse(Image *im, bool quiet) {
    const u8 *f = im->file; const size_t n = im->file_size;
#define BAD(msg) do { if (!quiet) fprintf(stderr, "vigil-clr: %s: %s\n", im->path, msg); return NULL; } while (0)
    if (n < 0x200 || f[0] != 'M' || f[1] != 'Z') BAD("không phải tệp PE");
    const u32 pe = R32(f + 0x3c);
    if ((size_t)pe + 0x100 > n || R32(f + pe) != 0x4550) BAD("không phải tệp PE");
    const u8 *opt = f + pe + 24; im->pe64 = R16(opt) == 0x20b;
    im->nsect = R16(f + pe + 6); im->sect = opt + R16(f + pe + 20);
    const u8 *dir = opt + (im->pe64 ? 112 : 96) + 14 * 8;
    const u8 *cli = R32(dir) ? image_rva(im, R32(dir)) : NULL;
    if (!cli) BAD("không phải assembly .NET");
    im->cli = cli; im->cli_flags = R32(cli + 16); im->entry = R32(cli + 20);
    im->res = R32(cli + 24) ? image_rva(im, R32(cli + 24)) : NULL; im->res_size = R32(cli + 28);
    const u8 *m = image_rva(im, R32(cli + 8));
    if (!m || R32(m) != 0x424a5342) BAD("metadata hỏng");
    im->runtime_ver = (const char *)m + 16;
    const u8 *s = m + 16 + R32(m + 12); const int streams = R16(s + 2); s += 4;
    const u8 *tables = NULL;
    for (int i = 0; i < streams; i++) {
        const u8 *at = m + R32(s); const u32 size = R32(s + 4); const char *nm = (const char *)s + 8;
        if (!strcmp(nm, "#~") || !strcmp(nm, "#-")) tables = at;
        else if (!strcmp(nm, "#Strings")) { im->strings = at; im->strings_n = size; }
        else if (!strcmp(nm, "#US")) { im->us = at; im->us_n = size; }
        else if (!strcmp(nm, "#Blob")) { im->blob = at; im->blob_n = size; }
        else if (!strcmp(nm, "#GUID")) { im->guid = at; im->guid_n = size; }
        s += 8 + ((strlen(nm) + 4) & ~3u);
    }
    if (!tables) BAD("không có bảng metadata");
    const u8 heaps = tables[6]; const u64 valid = R64(tables + 8);
    const u8 *p = tables + 24;
    for (int i = 0; i < 64; i++) if (valid >> i & 1) { if (i > T_GENPARAMCON) BAD("có bảng metadata lạ"); im->t[i].rows = R32(p); p += 4; }
    if (heaps & 0x40) p += 4;
    md_widths(im->t, heaps);
    for (int i = 0; i <= T_GENPARAMCON; i++) { Table *t = &im->t[i]; t->data = p; p += (size_t)t->size * t->rows; if (p > f + n) BAD("bảng metadata bị cụt"); }
    if (im->t[T_FIELDPTR].rows || im->t[T_METHODPTR].rows) BAD("metadata chưa nén (#-) có bảng con trỏ, chưa hỗ trợ");
    const u32 ntd = im->t[T_TYPEDEF].rows;
    im->typedefs = perm((ntd + 1) * sizeof(void *)); im->typerefs = perm((im->t[T_TYPEREF].rows + 1) * sizeof(void *)); im->asmrefs = perm((im->t[T_ASMREF].rows + 1) * sizeof(void *));
    im->nest_of = perm((ntd + 1) * 4);
    for (u32 i = 1; i <= im->t[T_NESTED].rows; i++) { const u32 in = md(im, T_NESTED, i, 0); if (in <= ntd) im->nest_of[in] = md(im, T_NESTED, i, 1); }
    u32 cap = 16; while (cap < ntd * 2) cap *= 2;
    im->name_mask = cap - 1; im->name_hash = perm(cap * 4); im->names = perm((ntd + 1) * sizeof *im->names);
    memset(im->name_hash, 0xff, cap * 4);
    for (u32 i = ntd; i; i--) if (!im->nest_of[i]) {
        const u32 h = name_hash(md_name(im, T_TYPEDEF, i, 2), md_name(im, T_TYPEDEF, i, 1)) & im->name_mask;
        im->names[i].row = i; im->names[i].next = im->name_hash[h]; im->name_hash[h] = (i32)i;
    }
    if (im->t[T_ASSEMBLY].rows) {
        im->name = md_name(im, T_ASSEMBLY, 1, 7); im->culture = md_name(im, T_ASSEMBLY, 1, 8); im->asm_flags = md(im, T_ASSEMBLY, 1, 5);
        for (int i = 0; i < 4; i++) im->ver[i] = (u16)md(im, T_ASSEMBLY, 1, 1 + i);
        im->pubkey = md_blob(im, md(im, T_ASSEMBLY, 1, 6), &im->pubkey_len);
        if (im->pubkey_len) { public_key_token(im->pubkey, im->pubkey_len, im->token); im->has_token = true; }
    } else im->name = md_name(im, T_MODULE, 1, 1), im->culture = "";
    im->corlib = !strcmp(im->name, "mscorlib");
    return im;
#undef BAD
}
u32 image_name_hash(const char *ns, const char *n); u32 image_name_hash(const char *ns, const char *n) { return name_hash(ns, n); }
void image_link(Image *im); void image_link(Image *im) { Image **p = &clr_images; while (*p) p = &(*p)->next; atomic_thread_fence(memory_order_release); *p = im; }
// Đang nạp để soi (ReflectionOnly): ảnh nạp ra là bản riêng, không lẫn với bản để chạy. mscorlib thì dùng chung vì mọi kiểu gốc phải là một.
__thread bool image_refonly;
static bool seen(const Image *i) { return i->corlib || (i->refonly == image_refonly && i->dom == dom_cur()); }
static bool in_mono(const char *real) { // nằm trong bộ thư viện của hệ thống (Wine Mono)
    static char root[4096]; static size_t n; if (!n) { char h[4096]; if (path_host("C:\\windows\\mono\\mono-2.0", h, sizeof h) && realpath(h, root)) n = strlen(root); else n = 1, root[0] = 1; }
    return !strncmp(real, root, n) && real[n] == '/';
}
Image *image_open(const char *path, bool quiet) {
    char real[4096];
    if (!realpath(path, real)) return NULL;
    for (Image *i = clr_images; i; i = i->next) if (!i->from_bytes && seen(i) && !strcmp(i->path, real)) return i;
    const int fd = open(real, O_RDONLY | O_CLOEXEC); struct stat st;
    if (fd < 0) return NULL;
    if (fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_size < 0x200) { close(fd); return NULL; }
    void *m = mmap(NULL, (size_t)st.st_size + 64, PROT_READ | PROT_WRITE, MAP_PRIVATE, fd, 0); close(fd); // ghi được: trường tĩnh có dữ liệu sẵn nằm ngay trong tệp
    if (m == MAP_FAILED) return NULL;
    Image *im = perm(sizeof *im);
    im->file = m; im->file_size = (size_t)st.st_size; snprintf(im->path, sizeof im->path, "%s", real); im->sys = in_mono(real);
    im->pad = im->sys || strstr(path, "mono-2.0") != NULL; // đường dẫn thật của bộ thư viện có thể không còn chữ mono-2.0
    if (!image_parse(im, quiet)) { munmap(m, (size_t)st.st_size + 64); return NULL; }
    im->dom = dom_cur(); im->refonly = image_refonly; if (!im->refonly) px_scan(im); image_link(im);
    if (clr_trace) fprintf(stderr, "vigil-clr: nạp %s\n", real);
    return im;
}
Image *image_from_bytes(const u8 *data, size_t n) {
    Image *im = perm(sizeof *im); u8 *d = malloc(n + 64); memcpy(d, data, n); memset(d + n, 0, 64);
    im->file = d; im->file_size = n; im->from_bytes = true;
    if (!image_parse(im, true)) { free(d); return NULL; }
    im->dom = dom_cur(); im->refonly = image_refonly; if (!im->refonly) px_scan(im); image_link(im);
    return im;
}
static bool try_file(Image **out, const char *fmt, ...) {
    char p[4096]; va_list v; va_start(v, fmt); vsnprintf(p, sizeof p, fmt, v); va_end(v);
    struct stat st;
    if (stat(p, &st) || !S_ISREG(st.st_mode)) return false;
    return (*out = image_open(p, true)) != NULL;
}
static bool dir_ci(const char *dir, const char *name, char *out, size_t cap) { // tìm mục không phân biệt hoa thường
    snprintf(out, cap, "%s/%s", dir, name); struct stat st;
    if (!stat(out, &st)) return true;
    DIR *d = opendir(dir); bool ok = false;
    if (!d) return false;
    for (struct dirent *e; (e = readdir(d));) if (!strcasecmp(e->d_name, name)) { snprintf(out, cap, "%s/%s", dir, e->d_name); ok = true; break; }
    closedir(d); return ok;
}
static char app_dir[1024], mono_dir[1024];
static void find_dirs(void) {
    if (mono_dir[0]) return;
    char h[1024];
    if (main_module) {
        char *s = strrchr(main_module->path, '\\'); char w[1024]; snprintf(w, sizeof w, "%.*s", s ? (int)(s - main_module->path) : 0, main_module->path);
        if (path_host(w, h, sizeof h)) snprintf(app_dir, sizeof app_dir, "%s", h);
    }
    if (path_host("C:\\windows\\mono\\mono-2.0\\lib\\mono", h, sizeof h)) { char r[4096]; snprintf(mono_dir, sizeof mono_dir, "%.1023s", realpath(h, r) ? r : h); } // Image.path cũng là đường dẫn thật
}
const char *image_app_dir(void); const char *image_app_dir(void) { find_dirs(); return app_dir; }
Image *image_peek(const char *path); Image *image_peek(const char *path) { // chỉ dò xem có dùng remoting không, không nạp
    const int fd = open(path, O_RDONLY | O_CLOEXEC); struct stat st; if (fd < 0) return NULL; if (fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_size < 0x200) { close(fd); return NULL; } void *m = mmap(NULL, (size_t)st.st_size + 64, PROT_READ, MAP_PRIVATE, fd, 0); close(fd); if (m == MAP_FAILED) return NULL;
    Image *im = calloc(1, sizeof *im); im->file = m; im->file_size = (size_t)st.st_size; if (image_parse(im, true) && im->name && *im->name) px_scan(im); munmap(m, (size_t)st.st_size + 64); free(im); return NULL;
}
// Bản Mono để kèm trong kho chung nhiều thư viện mà .NET Framework 4.8 không có. Chương trình mang theo bản nào thì phải dùng đúng bản đó, không lấy bản khác đời của Mono thế vào.
static bool not_framework(const char *n) {
    static const char *const pre[] = { "Mono.Cecil", "Microsoft.Build.Tasks.Core", "Microsoft.Build.Tasks.v12", "Microsoft.Build.Utilities.Core", "Microsoft.Build.Utilities.v12", "Microsoft.CodeAnalysis", "Microsoft.Win32.Registry", "Microsoft.Web.Infrastructure",
        "Microsoft.Diagnostics.Tracing.TraceEvent", "System.Collections.Immutable", "System.Data.SqlClient", "System.Diagnostics.TraceEvent", "System.IO.FileSystem.AccessControl", "System.Json", "System.Memory", "System.Net.Http.Formatting", "System.Reactive", "System.Reflection.Metadata",
        "System.Reflection.TypeExtensions", "System.Runtime.CompilerServices.Unsafe", "System.Security.AccessControl", "System.Security.Cryptography.ProtectedData", "System.Security.Principal.Windows", "System.ServiceProcess.ServiceController",
        "System.Text.Encoding.CodePages", "System.Threading.AccessControl", "System.Threading.Tasks.Dataflow", "System.Threading.Tasks.Extensions", "System.Web.Http", "System.Web.Mvc", "System.Web.Razor", "System.Web.WebPages" };
    for (size_t i = 0; i < sizeof pre / sizeof *pre; i++) { const size_t k = strlen(pre[i]); if (!strncasecmp(n, pre[i], k) && (!n[k] || n[k] == '.')) return true; }
    return false;
}
static bool in_mono_dir(const Image *im) { const size_t k = strlen(mono_dir); return !im->from_bytes && k && !strncmp(im->path, mono_dir, k) && im->path[k] == '/'; }
Image *image_by_name(const char *name, Image *asker) {
    char p[2048], file[600]; Image *im = NULL;
    find_dirs();
    const bool own = (!asker || !in_mono_dir(asker)) && not_framework(name); // thư viện của Mono thì vẫn gọi bản của Mono: hai bản cùng tên có thể cùng được nạp
    Image *other = NULL; // assembly động chỉ tìm thấy từ assembly động, như .NET
    for (Image *i = clr_images; i; i = i->next) if (seen(i) && (!i->dyn || (asker && asker->dyn)) && !strcasecmp(i->name, name)) { if (in_mono_dir(i) == !own || !not_framework(name)) return i; if (!other) other = i; }
    if (strlen(name) > 250 || strpbrk(name, "/\\")) return NULL;
    snprintf(p, sizeof p, "%.1000s/gac/%s", mono_dir, name); struct stat st;
    const bool gac = !own && (!stat(p, &st) || !strcasecmp(name, "mscorlib"));
    for (int pass = 0; pass < 2; pass++) {
        if ((pass == 0) == gac) {
            snprintf(file, sizeof file, "%s.dll", name);
            char d[1500]; snprintf(d, sizeof d, "%s/4.5", mono_dir);
            if (dir_ci(d, file, p, sizeof p) && try_file(&im, "%s", p)) return im;
            snprintf(d, sizeof d, "%s/4.5/Facades", mono_dir);
            if (dir_ci(d, file, p, sizeof p) && try_file(&im, "%s", p)) return im;
            snprintf(p, sizeof p, "%.1000s/gac/%s", mono_dir, name); DIR *g = opendir(p);
            if (g) { for (struct dirent *e; (e = readdir(g));) if (e->d_name[0] != '.' && try_file(&im, "%s/%s/%s", p, e->d_name, file)) { closedir(g); return im; } closedir(g); }
        } else {
            char dirs[12][1024]; int nd = 0;
            const Dom *dm = clr_self ? clr_self->dom : NULL; if (dm && dm->ndirs) for (int i = 0; i < dm->ndirs; i++) snprintf(dirs[nd++], 1024, "%s", dm->dirs[i]); else snprintf(dirs[nd++], 1024, "%s", app_dir);
            if (asker && !asker->from_bytes) { snprintf(dirs[nd], 1024, "%s", asker->path); char *s = strrchr(dirs[nd], '/'); if (s) { *s = 0; if (strncmp(dirs[nd], mono_dir, strlen(mono_dir)) && strcmp(dirs[nd], app_dir)) nd++; } }
            for (int i = 0; i < nd; i++) for (int e = 0; e < 2; e++) {
                snprintf(file, sizeof file, "%s.%s", name, e ? "exe" : "dll");
                if (dir_ci(dirs[i], file, p, sizeof p) && try_file(&im, "%s", p)) return im;
                char sub[1300]; if (dir_ci(dirs[i], name, sub, sizeof sub) && dir_ci(sub, file, p, sizeof p) && try_file(&im, "%s", p)) return im;
            }
        }
    }
    return other;
}
Image *image_asmref(Image *im, u32 row) {
    if (row - 1 >= im->t[T_ASMREF].rows) return NULL;
    if (im->asmrefs[row]) return im->asmrefs[row];
    const char *culture = md_name(im, T_ASMREF, row, 7);
    if (*culture) return NULL;
    const bool ro = image_refonly; image_refonly = im->refonly; Image *r = image_by_name(md_name(im, T_ASMREF, row, 6), im); static __thread u32 busy;
    if (!r && !im->corlib && !busy) { // hỏi AppDomain.AssemblyResolve: chương trình tự nhúng DLL của mình
        char full[1200]; u32 n; const u8 *k = md_blob(im, md(im, T_ASMREF, row, 5), &n); u8 tok[8]; if (n > 8) { public_key_token(k, n, tok); k = tok; n = 8; }
        int q = snprintf(full, sizeof full, "%s, Version=%u.%u.%u.%u, Culture=neutral, PublicKeyToken=", md_name(im, T_ASMREF, row, 6), md(im, T_ASMREF, row, 0), md(im, T_ASMREF, row, 1), md(im, T_ASMREF, row, 2), md(im, T_ASMREF, row, 3));
        if (n == 8) for (u32 i = 0; i < 8; i++) q += snprintf(full + q, sizeof full - (size_t)q, "%02x", k[i]); else snprintf(full + q, sizeof full - (size_t)q, "null");
        extern Image *clr_resolve_asm(const char *, Image *); busy = 1; r = clr_resolve_asm(full, im); busy = 0;
    }
    image_refonly = ro;
    return im->asmrefs[row] = r;
}
static Class *exported(Image *im, u32 row);
Class *image_find(Image *im, const char *ns, const char *name) {
    for (i32 i = im->name_hash[name_hash(ns, name) & im->name_mask]; i >= 0; i = im->names[i].next)
        if (!strcmp(md_name(im, T_TYPEDEF, (u32)i, 1), name) && !strcmp(md_name(im, T_TYPEDEF, (u32)i, 2), ns)) return cls_typedef(im, (u32)i);
    for (u32 i = 1; i <= im->t[T_EXPTYPE].rows; i++)
        if (!strcmp(md_name(im, T_EXPTYPE, i, 2), name) && !strcmp(md_name(im, T_EXPTYPE, i, 3), ns)) return exported(im, i);
    return NULL;
}
Image *image_module(Image *im, u32 row) {
    if (row - 1 >= im->t[T_FILE].rows || (md(im, T_FILE, row, 0) & 1)) return NULL; LOCKED(); if (!im->files) im->files = perm((im->t[T_FILE].rows + 1) * sizeof(void *)); Image *r = im->files[row];
    if (!r && !im->from_bytes) { // nằm cạnh tệp chính
        char p[2048]; const char *s = strrchr(im->path, '/'); snprintf(p, sizeof p, "%.*s/%s", s ? (int)(s - im->path) : 0, im->path, md_name(im, T_FILE, row, 1)); const int fd = open(p, O_RDONLY | O_CLOEXEC); struct stat st;
        if (fd >= 0 && !fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_size >= 0x200) {
            void *m = mmap(NULL, (size_t)st.st_size + 64, PROT_READ | PROT_WRITE, MAP_PRIVATE, fd, 0); Image *n = perm(sizeof *n); if (m != MAP_FAILED) { n->file = m; n->file_size = (size_t)st.st_size; snprintf(n->path, sizeof n->path, "%.1023s", p); if (image_parse(n, true)) { r = n; r->manifest = im; r->name = im->name; r->culture = im->culture; memcpy(r->ver, im->ver, sizeof r->ver); memcpy(r->token, im->token, 8); r->has_token = im->has_token; r->corlib = false; r->dom = im->dom; r->refonly = im->refonly; im->files[row] = r; } else munmap(m, (size_t)st.st_size + 64); }
        }
        if (fd >= 0) close(fd);
    }
    UNLOCK(); return r;
}
static Class *exported(Image *im, u32 row) {
    const u32 impl = md(im, T_EXPTYPE, row, 4);
    if ((impl & 3) == 1) { Image *to = image_asmref(im, impl >> 2); return to && to != im ? image_find(to, md_name(im, T_EXPTYPE, row, 3), md_name(im, T_EXPTYPE, row, 2)) : NULL; }
    if (!(impl & 3) && impl) { Image *to = image_module(im, impl >> 2); return to ? image_find(to, md_name(im, T_EXPTYPE, row, 3), md_name(im, T_EXPTYPE, row, 2)) : NULL; }
    return NULL;
}
const char *image_resource(Image *im, const char *name, const u8 **p, u32 *n) {
    for (u32 i = 1; i <= im->t[T_MANRES].rows; i++) {
        const char *nm = md_name(im, T_MANRES, i, 2);
        if (strcmp(nm, name)) continue;
        const u32 impl = md(im, T_MANRES, i, 3);
        if (impl) return NULL;
        const u8 *q = im->res + md(im, T_MANRES, i, 0); *n = R32(q); *p = q + 4;
        return nm;
    }
    return NULL;
}
// ---- SHA-1, chỉ để tính public key token ----
void sha1_buf(const u8 *p, size_t n, u8 out[20]) {
    u32 h[5] = { 0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476, 0xc3d2e1f0 };
    const size_t total = ((n + 8) / 64 + 1) * 64; u8 *d = calloc(1, total);
    memcpy(d, p, n); d[n] = 0x80; for (int i = 0; i < 8; i++) d[total - 1 - i] = (u8)((u64)n * 8 >> 8 * i);
    for (size_t k = 0; k < total; k += 64) {
        u32 w[80], a = h[0], b = h[1], c = h[2], e = h[4], dd = h[3];
        for (int i = 0; i < 16; i++) w[i] = (u32)d[k + 4 * i] << 24 | (u32)d[k + 4 * i + 1] << 16 | (u32)d[k + 4 * i + 2] << 8 | d[k + 4 * i + 3];
        for (int i = 16; i < 80; i++) { const u32 x = w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16]; w[i] = x << 1 | x >> 31; }
        for (int i = 0; i < 80; i++) {
            const u32 fv = i < 20 ? (b & c) | (~b & dd) : i < 40 ? b ^ c ^ dd : i < 60 ? (b & c) | (b & dd) | (c & dd) : b ^ c ^ dd;
            const u32 t = (a << 5 | a >> 27) + fv + e + w[i] + (i < 20 ? 0x5a827999 : i < 40 ? 0x6ed9eba1 : i < 60 ? 0x8f1bbcdc : 0xca62c1d6);
            e = dd; dd = c; c = b << 30 | b >> 2; b = a; a = t;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += dd; h[4] += e;
    }
    free(d);
    for (int i = 0; i < 20; i++) out[i] = (u8)(h[i / 4] >> (24 - 8 * (i % 4)));
}
void public_key_token(const u8 *key, u32 n, u8 out[8]) {
    if (n == 16 && key[0] == 0 && key[8] == 4) { memcpy(out, (u8[]){ 0xb7, 0x7a, 0x5c, 0x56, 0x19, 0x34, 0xe0, 0x89 }, 8); return; } // khoá ECMA
    u8 h[20]; sha1_buf(key, n, h); for (int i = 0; i < 8; i++) out[i] = h[19 - i];
}
void asm_fullname(Image *im, char *out, size_t cap) {
    char tok[17] = "null"; if (im->has_token) for (int i = 0; i < 8; i++) sprintf(tok + 2 * i, "%02x", im->token[i]);
    snprintf(out, cap, "%s, Version=%u.%u.%u.%u, Culture=%s, PublicKeyToken=%s", im->name, im->ver[0], im->ver[1], im->ver[2], im->ver[3], *im->culture ? im->culture : "neutral", tok);
}
