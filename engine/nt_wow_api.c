// Những hàm phải viết riêng cho mã 32 bit: hoặc bố cục khác hẳn bản 64 bit, hoặc liên quan tới module và ngoại lệ 32 bit.
#include "nt_wow.h"
#include "nt_obj.h"
#include "nt_ldr.h"
#include "nt_thieu.h"
#include "pe_loader_args.h"
#include "nt_winver.h"
#define set_err(c, e) api_set_error((c), (e))
#include <strings.h>
#include <unistd.h>

const char *wow_native_info(u32 k, void **fn);
u32 wow_iob(void);
extern int crt_fmode;                     // nt_crt.c
u32 *wow_fmode;                           // ô _fmode mà chương trình thấy
#define S(n) static bool s_##n(__attribute__((unused)) Cpu *c, __attribute__((unused)) u32 *a, __attribute__((unused)) u64 *out)
#define RET(v) do { *out = (u64)(v); return true; } while (0)
#define PTR(T, v) ((T *)(u64)(v))

// Gọi một hàm của engine bằng tham số 64 bit
u64 wow_engine_at(Cpu *c, u64 at, int n, const u64 *v) { // at: cửa API của bản 64 bit
    u64 r[16]; void *fn = NULL; u32 k;
    if (at && wow_is_stub(at, &k)) wow_native_info(k, &fn);
    if (!fn) die("chưa có hàm mà lớp 32 bit cần");
    memcpy(r, c->r, sizeof r);
    u64 f = ((c->r[RSP] - 8 * (u64)(n < 4 ? 4 : n)) & ~15ull) - 8;
    memset((void *)f, 0, 40); if (n) memcpy((void *)(f + 8), v, 8 * (size_t)n);
    c->r[RSP] = f; c->r[RCX] = n > 0 ? v[0] : 0; c->r[RDX] = n > 1 ? v[1] : 0; c->r[R8] = n > 2 ? v[2] : 0; c->r[R9] = n > 3 ? v[3] : 0;
    u64 x = ((ApiFn)fn)(c);
    memcpy(c->r, r, sizeof r);
    return x;
}

static u64 wow_engine(Cpu *c, const char *dll, const char *name, int n, const u64 *v) {
    u64 at = api_address(dll, name);
    if (!at) die("chưa có hàm %s.%s (lớp 32 bit cần)", dll, name);
    return wow_engine_at(c, at, n, v);
}

// ---- biến của msvcrt ----
static u16 *low_wide(const char *s) { size_t n = a2w(s, -1, NULL, 0); u16 *w = wow_calloc(n + 2, 2); if (!w) die("hết bộ nhớ thấp"); a2w(s, -1, w, n + 1); return w; }
static u32 cell(u32 v) { u32 *p = wow_malloc(4); if (!p) die("hết bộ nhớ thấp"); *p = v; return (u32)(u64)p; }
static u32 text_table(char **v, int n, bool w) {
    u32 *t = wow_calloc((size_t)n + 1, 4);
    if (!t) die("hết bộ nhớ thấp");
    for (int k = 0; k < n; k++) t[k] = w ? (u32)(u64)low_wide(v[k]) : (u32)(u64)wow_low_str(v[k]);
    return (u32)(u64)t;
}
static struct { const char *name; u32 at; } vars[] = {
    { "_acmdln", 0 }, { "_wcmdln", 0 }, { "_pgmptr", 0 }, { "_wpgmptr", 0 }, { "__argc", 0 }, { "__argv", 0 }, { "__wargv", 0 }, { "_environ", 0 }, { "_wenviron", 0 }, { "__initenv", 0 }, { "__winitenv", 0 },
    { "_fmode", 0 }, { "_commode", 0 }, { "_iob", 0 }, { "__mb_cur_max", 0 }, { "_HUGE", 0 }, { "_timezone", 0 }, { "_daylight", 0 }, { "_pctype", 0 }, { "_ctype", 0 }, { "_pwctype", 0 }, { "_osver", 0 }, { "_winver", 0 }, { "_winmajor", 0 }, { "_winminor", 0 },
    { "_adjust_fdiv", 0 }, { "_sys_nerr", 0 }, { "_sys_errlist", 0 } };
u32 wow_data(const char *name) {
    size_t k = 0;
    while (k < sizeof vars / sizeof *vars && strcmp(vars[k].name, name)) k++;
    if (k == sizeof vars / sizeof *vars) return 0;
    if (vars[k].at) return vars[k].at;
    u32 v = 0; bool w = strstr(name, "_w") != NULL || strstr(name, "__w") != NULL;
    if (strstr(name, "cmdln")) v = w ? cell((u32)(u64)low_wide(cmdline_utf8)) : cell((u32)(u64)wow_low_str(cmdline_utf8));
    else if (strstr(name, "pgmptr")) v = w ? cell((u32)(u64)low_wide(wow_modules->path)) : cell((u32)(u64)wow_low_str(wow_modules->path));
    else if (!strcmp(name, "__argc")) v = cell((u32)g_argc);
    else if (strstr(name, "argv")) v = cell(text_table(g_argv, g_argc, w));
    else if (strstr(name, "environ")) { int n = 0; char **e = env_copy(&n); v = cell(text_table(e, n, w)); }
    else if (strstr(name, "initenv")) v = wow_data(w ? "_wenviron" : "_environ");
    else if (!strcmp(name, "_fmode")) { v = cell((u32)crt_fmode); wow_fmode = PTR(u32, v); }
    else if (!strcmp(name, "_iob")) v = wow_iob();
    else if (!strcmp(name, "__mb_cur_max")) v = cell(1);
    else if (!strcmp(name, "_HUGE")) { double *d = wow_malloc(8); *d = __builtin_inf(); v = (u32)(u64)d; }
    else if (!strcmp(name, "_osver")) v = cell(WIN_BUILD);
    else if (!strcmp(name, "_winver")) v = cell(0xa00);
    else if (!strcmp(name, "_winmajor")) v = cell(10);
    else if (strstr(name, "ctype")) { // bảng 257 ô, _pctype trỏ vào ô thứ hai
        u64 at = api_address("crt", name[1] == 'p' ? name : "_ctype"); u16 *t = wow_malloc(514);
        if (!at || !t) return 0;
        memcpy(t, name[1] == 'p' ? *(u16 **)at - 1 : (u16 *)at, 514);
        v = name[1] == 'p' ? cell((u32)(u64)(t + 1)) : (u32)(u64)t;
    }
    else if (!strcmp(name, "_sys_errlist")) return 0;
    else v = cell(0);
    return vars[k].at = v;
}
#define VAR(fn, var) S(fn) { RET(wow_data(var)); }
VAR(p_acmdln, "_acmdln") VAR(p_wcmdln, "_wcmdln") VAR(p_pgmptr, "_pgmptr") VAR(p_wpgmptr, "_wpgmptr") VAR(p_argc, "__argc") VAR(p_argv, "__argv") VAR(p_wargv, "__wargv") VAR(p_environ, "_environ") VAR(p_wenviron, "_wenviron")
VAR(p_initenv, "__initenv") VAR(p_winitenv, "__winitenv") VAR(p_fmode, "_fmode") VAR(p_commode, "_commode") VAR(iob_func, "_iob")
S(errno_) { if (!wow_errno) { wow_errno = (int *)wow_engine(c, "crt", "_errno", 0, NULL); *(i32 *)(c->fs + WOW_ERRNO) = *wow_errno; } RET(c->fs + WOW_ERRNO); }
// MSVCP holds addresses of three fields in the guest FILE, not host pointers.
S(stream_ptrs) {
    u32 base = wow_iob(), stream = a[0];
    if (!base || stream - base >= 64 * 32 || (stream - base) % 32) RET(22);
    if (a[1]) *PTR(u32, a[1]) = stream + 8;
    if (a[2]) *PTR(u32, a[2]) = stream;
    if (a[3]) *PTR(u32, a[3]) = stream + 4;
    RET(0);
}
S(pctype_table) { u32 t = wow_data("_pctype"); RET(t ? *PTR(u32, t) : 0); }
S(pwctype_table) { u32 t = wow_data("_pwctype"); RET(t ? *PTR(u32, t) : 0); }
S(locale_names) {
    typedef struct { u32 ptr[6]; u16 names[6][64]; } Locale32;
    static __thread Locale32 *view;
    if (!view) view = wow_calloc(1, sizeof(*view));
    u16 **src = (u16 **)wow_engine(c, "crt", "___lc_locale_name_func", 0, NULL);
    if (!view || !src) RET(0);
    for (int i = 0; i < 6; ++i) {
        if (src[i]) memcpy(view->names[i], src[i], sizeof(view->names[i]));
        view->ptr[i] = src[i] ? (u32)(u64)view->names[i] : 0;
    }
    RET(view->ptr);
}
S(locale_handles) {
    static __thread u32 *view;
    if (!view) view = wow_calloc(6, sizeof(u32));
    u32 *src = (u32 *)wow_engine(c, "crt", "___lc_handle_func", 0, NULL);
    if (!view || !src) RET(0);
    memcpy(view, src, 6 * sizeof(u32));
    RET(view);
}
S(acrt_iob) { RET(wow_iob() + 32 * (a[0] & 63)); }
extern const char *crt_env(const char *);
S(getmainargs) { crt_env("PATH"); /* CRT chụp biến môi trường ngay lúc này, không phải ở lần getenv đầu */ *PTR(u32, a[0]) = (u32)g_argc; *PTR(u32, a[1]) = *PTR(u32, wow_data("__argv")); *PTR(u32, a[2]) = *PTR(u32, wow_data("_environ")); RET(0); }
S(wgetmainargs) { crt_env("PATH"); *PTR(u32, a[0]) = (u32)g_argc; *PTR(u32, a[1]) = *PTR(u32, wow_data("__wargv")); *PTR(u32, a[2]) = *PTR(u32, wow_data("_wenviron")); RET(0); }
S(initterm) { for (u32 p = a[0]; p < a[1]; p += 4) if (*PTR(u32, p)) wow_call(c, *PTR(u32, p), 0, NULL); RET(0); }
S(initterm_e) { for (u32 p = a[0]; p < a[1]; p += 4) if (*PTR(u32, p)) { u64 r = (u32)wow_call(c, *PTR(u32, p), 0, NULL); if (r) RET(r); } RET(0); }
S(dllonexit) {
    u32 *b = PTR(u32, a[1]), *e = PTR(u32, a[2]), n = (*e - *b) / 4, *v = wow_realloc(PTR(void, *b), (n + 1) * 4);
    if (!v) RET(0);
    v[n] = a[0]; *b = (u32)(u64)v; *e = (u32)(u64)(v + n + 1);
    RET(a[0]);
}

// Họ qsort: cùng dãy so sánh và đổi chỗ với CRT Windows (xem guest/xep.c); mọi con trỏ đưa cho hàm so sánh đều nằm trong mảng của chương trình.
// Bản _s có thêm tham số ngữ cảnh đứng trước
typedef struct { Cpu *c; u32 fn, ctx; bool s; } Cmp32;
static int cmp32(const Cmp32 *k, u32 x, u32 y) { return (int)wow_call(k->c, k->fn, k->s ? 3 : 2, k->s ? (u64[]){ k->ctx, x, y } : (u64[]){ x, y }); }
static void swap_n(u32 x, u32 y, u32 n) { u8 *p = PTR(u8, x), *q = PTR(u8, y); while (n--) { u8 t = *p; *p++ = *q; *q++ = t; } }
static void sort32(const Cmp32 *k, u32 base, u32 n, u32 w) {
    struct { u32 lo, hi; } todo[32]; int top = 0;
    if (n < 2 || !w) return;
    u64 lo = base, hi = base + (u64)(n - 1) * w;
    for (;;) {
        u64 count = (hi - lo) / w + 1;
        if (count <= 8) {
            for (; hi > lo; hi -= w) {
                u64 most = lo;
                for (u64 p = lo + w; p <= hi; p += w) if (cmp32(k, (u32)p, (u32)most) > 0) most = p;
                if (most != hi) swap_n((u32)most, (u32)hi, w);
            }
        } else {
            u64 mid = lo + count / 2 * w, i = lo, j = hi;
            if (cmp32(k, (u32)lo, (u32)mid) > 0) swap_n((u32)lo, (u32)mid, w);
            if (cmp32(k, (u32)lo, (u32)hi) > 0) swap_n((u32)lo, (u32)hi, w);
            if (cmp32(k, (u32)mid, (u32)hi) > 0) swap_n((u32)mid, (u32)hi, w);
            for (;;) {
                if (mid > i) do i += w; while (i < mid && cmp32(k, (u32)i, (u32)mid) <= 0);
                if (mid <= i) do i += w; while (i <= hi && cmp32(k, (u32)i, (u32)mid) <= 0);
                do j -= w; while (j > mid && cmp32(k, (u32)j, (u32)mid) > 0);
                if (j < i) break;
                if (i != j) swap_n((u32)i, (u32)j, w);
                if (mid == j) mid = i;
            }
            j += w;
            if (mid < j) do j -= w; while (j > mid && !cmp32(k, (u32)j, (u32)mid));
            if (mid >= j) do j -= w; while (j > lo && !cmp32(k, (u32)j, (u32)mid));
            if (j - lo >= hi - i) {
                if (lo < j) { todo[top].lo = (u32)lo; todo[top++].hi = (u32)j; }
                if (i < hi) { lo = i; continue; }
            } else {
                if (i < hi) { todo[top].lo = (u32)i; todo[top++].hi = (u32)hi; }
                if (lo < j) { hi = j; continue; }
            }
        }
        if (!top) return;
        lo = todo[--top].lo; hi = todo[top].hi;
    }
}
static u32 search32(const Cmp32 *k, const u32 *a) {
    for (u32 lo = 0, hi = a[2]; lo < hi; ) { u32 mid = lo + (hi - lo) / 2, at = a[1] + mid * a[3]; int d = cmp32(k, a[0], at); if (!d) return at; if (d < 0) hi = mid; else lo = mid + 1; }
    return 0;
}
static u32 find32(const Cmp32 *k, const u32 *a, bool add) {
    u32 *n = PTR(u32, a[2]), i = 0;
    for (; i < *n; i++) if (!cmp32(k, a[0], a[1] + i * a[3])) return a[1] + i * a[3];
    if (!add) return 0;
    ++*n; memmove(PTR(void, a[1] + i * a[3]), PTR(void, a[0]), a[3]);
    return a[1] + i * a[3];
}
S(qsort) { sort32(&(Cmp32){ c, a[3], 0, false }, a[0], a[1], a[2]); RET(0); }
S(qsort_s) { sort32(&(Cmp32){ c, a[3], a[4], true }, a[0], a[1], a[2]); RET(0); }
S(bsearch) { RET(search32(&(Cmp32){ c, a[4], 0, false }, a)); }
S(bsearch_s) { RET(search32(&(Cmp32){ c, a[4], a[5], true }, a)); }
S(lfind) { RET(find32(&(Cmp32){ c, a[4], 0, false }, a, false)); }
S(lfind_s) { RET(find32(&(Cmp32){ c, a[4], a[5], true }, a, false)); }
S(lsearch) { RET(find32(&(Cmp32){ c, a[4], 0, false }, a, true)); }
S(lsearch_s) { RET(find32(&(Cmp32){ c, a[4], a[5], true }, a, true)); }
// Lớp chữ của bảng mã "C": ký tự ngoài ASCII không thuộc lớp nào
#define CT(n, e) S(n) { u32 v = a[0]; RET(e); }
CT(isupper, v - 'A' < 26) CT(islower, v - 'a' < 26 ? 2 : 0) CT(isdigit, v - '0' < 10 ? 4 : 0) CT(isalpha, (v | 32) - 'a' < 26 && v < 128 ? 0x100 : 0) CT(isalnum, ((v | 32) - 'a' < 26 && v < 128) || v - '0' < 10 ? 0x104 : 0)
CT(isxdigit, v - '0' < 10 || ((v | 32) - 'a' < 6 && v < 128) ? 0x80 : 0) CT(isspace, v == ' ' || v - 9 < 5 ? 8 : 0) CT(tolower, v - 'A' < 26 ? v + 32 : v) CT(toupper, v - 'a' < 26 ? v - 32 : v) CT(abs, (i32)v < 0 ? 0u - v : v)
S(llabs) { i64 v; memcpy(&v, a, 8); RET(v < 0 ? -v : v); }
// Hàm số của VC++ cũ: tham số và kết quả nằm trên ngăn xếp x87
static long double fpop(Cpu *c) { long double v = c->st[c->ftop]; c->ftag &= ~(1u << c->ftop); c->ftop = (c->ftop + 1) & 7; return v; }
S(ftol) { long double v = fpop(c); RET(v >= -9223372036854775808.0L && v < 9223372036854775808.0L ? (u64)(i64)v : 1ull << 63); }

// ---- module ----
static char *name_arg(u32 at, bool w) {
    if (!w) return strdup(PTR(char, at));
    size_t n = w2a(PTR(u16, at), -1, NULL, 0); char *s = malloc(n + 1);
    if (s) w2a(PTR(u16, at), -1, s, n + 1);
    return s;
}
static u64 lib(Cpu *c, u32 at, bool w, u32 flags) {
    if (!at) { set_err(c, 87); return 0; }
    char *s = name_arg(at, w);
    if (!s) { set_err(c, 8); return 0; }
    for (size_t n = strlen(s); n && s[n - 1] == ' ';) s[--n] = 0;
    if (!*s || ((flags & 0x100) && !pe_full_dll_name(s) && strpbrk(s, "\\/:"))) {
        free(s); set_err(c, 87); return 0;
    }
    u32 e, h = wow_library_flags(s, flags, &e);
    if (s && strlen(s)>=11 && !strcasecmp(s+strlen(s)-11,"cabinet.dll") && getenv("VIGIL_HISTORY"))
        fprintf(stderr,"[CAB27] load=%d error=%u\n",!!h,h?0:e);
    free(s);
    if (!h) set_err(c, e ? e : 126);
    return h;
}
S(LoadLibraryA) { RET(lib(c, a[0], false, 0)); }
S(LoadLibraryW) { RET(lib(c, a[0], true, 0)); }
static bool lib_ex(Cpu *c, u32 *a, bool wide, u64 *out) {
    if (!pe_valid_load_args(a[1], a[2]) || ((a[2] & 8) && (a[2] & 0x1f00))) {
        set_err(c, 87); RET(0);
    }
    RET(lib(c, a[0], wide, a[2]));
}
S(LoadLibraryExA) { return lib_ex(c, a, false, out); }
S(LoadLibraryExW) { return lib_ex(c, a, true, out); }
static bool handle_of(Cpu *c, u32 at, bool w, u64 *out) {
    if (!at) RET(wow_modules->base);
    char *s = name_arg(at, w);
    if (!s) { set_err(c, 8); RET(0); }
    u32 h = wow_module_query(s, 0, 2);
    Module *b = h ? NULL : module_find(s);
    free(s);
    if (!h && !b) set_err(c, 126);
    RET(h ? h : b ? (u32)b->base : 0);
}
S(GetModuleHandleA) { return handle_of(c, a[0], false, out); }
S(GetModuleHandleW) { return handle_of(c, a[0], true, out); }
static bool handle_ex(Cpu *c, u32 *a, bool w, u64 *out) {
    u64 h = 0;
    if (!a[2] || !pe_valid_module_query(a[0], a[1])) {
        if (a[2]) *PTR(u32, a[2]) = 0;
        set_err(c, 87); RET(0);
    }
    bool by_address = (a[0] & 4) != 0;
    char *name = !by_address && a[1] ? name_arg(a[1], w) : NULL;
    if (!by_address && a[1] && !name) {
        *PTR(u32, a[2]) = 0;
        set_err(c, 8); RET(0);
    }
    h = wow_module_query(name, a[1], a[0]);
    if (!h) {
        Module *b = by_address ? module_at(a[1]) : name ? module_find(name) : NULL;
        if (b) h = b->base;
        else set_err(c, 126);
    }
    free(name);
    *PTR(u32, a[2]) = (u32)h;
    RET(h != 0);
}
S(GetModuleHandleExA) { return handle_ex(c, a, false, out); }
S(GetModuleHandleExW) { return handle_ex(c, a, true, out); }
static bool file_name(Cpu *c, u32 *a, bool w, u64 *out) {
    if ((a[0] & 3) && wow_resource_handle(a[0])) { set_err(c, 126); RET(0); }
    Mod32 *m = a[0] ? wow_module_at(a[0]) : wow_modules;
    if (!m) return false;
    if (!a[2]) { set_err(c, 122); RET(0); }
    size_t n;
    if (w) { u16 *t = low_wide(m->path); n = wlen(t); size_t k = n < a[2] ? n : a[2] - 1; memcpy(PTR(u16, a[1]), t, 2 * k); PTR(u16, a[1])[k] = 0; wow_free(t); }
    else { n = strlen(m->path); size_t k = n < a[2] ? n : a[2] - 1; memcpy(PTR(char, a[1]), m->path, k); PTR(char, a[1])[k] = 0; }
    if (n >= a[2]) { set_err(c, 122); n = a[2]; }
    else set_err(c, 0);
    RET(n);
}
S(GetModuleFileNameA) { return file_name(c, a, false, out); }
S(GetModuleFileNameW) { return file_name(c, a, true, out); }
S(GetProcAddress) {
    if ((a[0] & 3) && wow_resource_handle(a[0])) { set_err(c, 126); RET(0); }
    u32 at = wow_proc(a[0] ? a[0] : wow_modules->base, a[1] >> 16 ? PTR(char, a[1]) : NULL, a[1]);
    if (getenv("VIGIL_HISTORY") && a[0]) {
        Module *owner=module_at(a[0]);
        if (owner && !strcasecmp(owner->name,"cabinet.dll"))
            fprintf(stderr,"[CAB27] proc=%.40s ordinal=%u found=%d\n",a[1]>>16?PTR(char,a[1]):"-",a[1]>>16?0:a[1],!!at);
    }
    if (!at) {
        u32 error = a[1] >> 16 ? 127 : 182;
        if (opt_on(OPT_MISSING) || opt_on(OPT_API_ERRORS)) {
            u32 h = a[0] ? a[0] : wow_modules->base;
            Mod32 *m = wow_module_at(h), *caller = wow_module_at(a[-1]);
            Module *b = m ? NULL : module_at(h), from = {0};
            if (caller) memcpy(from.name, caller->name, sizeof from.name);
            if ((m || b) && opt_on(OPT_API_ERRORS)) api_absent(m ? m->name : b->name, a[1] >> 16 ? PTR(char,a[1]) : NULL, (u16)a[1], error);
            if ((m || b) && opt_on(OPT_MISSING)) missing_symbol("GetProcAddress", m ? m->name : b->name,
                a[1] >> 16 ? PTR(char,a[1]) : NULL, (u16)a[1], caller ? &from : NULL);
        }
        set_err(c, error);
    }
    RET(at);
}
S(FreeLibrary) { if (wow_resource_handle(a[0])) { if (wow_unload(c, a[0])) RET(1); set_err(c, 126); RET(0); } return false; }
static u32 quiet_calls(u32 h) { // 0 là được. DLL có TLS tĩnh thì vẫn được báo, như Windows
    Mod32 *m = h ? wow_module_at(h) : NULL;
    if (m && m->base == h) { if (!m->tls_dir) m->quiet = true; return 0; }
    Module *b = m ? NULL : module_at(h);
    return h && b && b->base == h ? 0 : 0xc0000135u;
}
S(DisableThreadLibraryCalls) { if (!quiet_calls(a[0])) RET(1); set_err(c, 126); RET(0); }
S(FreeLibraryAndExitThread) { if (!wow_module_at(a[0])) return false; wow_unload(c, a[0]); RET(wow_engine(c, "kernel32", "ExitThread", 1, (u64[]){ a[1] })); }

// ---- TlsAlloc: 64 ô đầu nằm trong TEB32 ----
bool wow_tls_slot(u32 slot, bool all, u32 **at); // nt_wow_pe.c
S(TlsGetValue) { u32 *p; if (!wow_tls_slot(a[0], false, &p)) return false; set_err(c, 0); RET(*p); }
S(TlsGetValue2) { u32 *p; if (!wow_tls_slot(a[0], false, &p)) return false; RET(*p); }
S(TlsSetValue) { u32 *p; if (!wow_tls_slot(a[0], false, &p)) return false; *p = a[1]; RET(1); }
S(TlsFree) { u64 r = wow_engine(c, "kernel32", "TlsFree", 1, (u64[]){ a[0] }); if ((u32)r) wow_tls_slot(a[0], true, NULL); RET(r); }

S(BackTrace) { // RtlCaptureStackBackTrace: đi theo chuỗi ebp
    u32 skip = a[0], want = a[1], got = 0, hash = 0, at = a[-1], f = (u32)c->r[RBP], low = (u32)c->r[RSP];
    while (at >= 0x10000 && got < want && (wow_module_at(at) || module_at(at))) {
        if (skip) skip--; else { if (a[2]) PTR(u32, a[2])[got] = at; hash += at; got++; }
        if (f & 3 || f < low || f + 8ull > self->stack_high) break;
        at = PTR(u32, f)[1]; low = f + 8; f = *PTR(u32, f);
    }
    if (a[3]) *PTR(u32, a[3]) = hash;
    RET(got);
}

// ---- bộ nạp của ntdll: UNICODE_STRING ở đây 8 byte, và module là ảnh PE32 ----
static char *ustr32(u32 at) { // người gọi free
    const u16 *h = PTR(u16, at);
    if (!at || h[0] > 4094) return NULL;
    char *s = malloc(3u * h[0] + 4);
    if (s) w2a(PTR(u16, *PTR(u32, at + 4)), h[0] / 2, s, 3u * h[0] + 4);
    return s;
}
static u32 load_status(u32 e) { return e == 193 || e == 216 ? 0xc000007b : e == 1114 ? 0xc0000142 : e == 127 ? 0xc0000139 : e == 182 ? 0xc0000138 : e == 87 ? 0xc000000d : 0xc0000135; }
S(LdrLoadDll) {
    char *s = ustr32(a[2]); u32 e = 126, h = s && *s ? wow_library_flags(s, 0, &e) : 0;
    free(s);
    if (!h) RET(load_status(e));
    if (a[3]) *PTR(u32, a[3]) = h;
    RET(0);
}
static u32 dll_handle(u32 name, u32 flags, u32 to) {
    char *s = ustr32(name);
    if (!s) return 0xc000000d;
    u32 h = wow_module_query(s, 0, flags);
    Module *b = h ? NULL : module_find(s);
    free(s);
    if (b) h = (u32)b->base;
    if (!h) return 0xc0000135;
    if (to) *PTR(u32, to) = h;
    return 0;
}
S(LdrGetDllHandle) { RET(dll_handle(a[2], 2, a[3])); }
S(LdrGetDllHandleEx) { RET(dll_handle(a[3], a[0] & 1 ? 2 : a[0] & 2 ? 1 : 0, a[4])); }
S(LdrUnloadDll) { if (wow_module_at(a[0])) RET(wow_unload(c, a[0]) ? 0 : 0xc0000135u); return false; }
S(LdrAddRefDll) { if (!wow_module_at(a[1])) return false; RET(wow_module_query(NULL, a[1], a[0] & 1 ? 5 : 4) ? 0 : 0xc0000135u); }
S(LdrDisableThreadCallouts) { RET(quiet_calls(a[0])); }
S(LdrGetProcedureAddress) {
    Mod32 *m = wow_module_at(a[0]); Module *b = m ? NULL : module_at(a[0]); char n[512] = "";
    if (!(m ? m->base == a[0] : b && b->base == a[0])) RET(0xc0000135u);
    if (a[1]) snprintf(n, sizeof n, "%.*s", *PTR(u16, a[1]), PTR(char, *PTR(u32, a[1] + 4)));
    u32 at = wow_proc(a[0], a[1] ? n : NULL, a[2]);
    if (!at) RET(a[1] ? 0xc0000139u : 0xc0000138u);
    *PTR(u32, a[3]) = at;
    RET(0);
}
S(LdrFindEntry) {
    u32 peb = *(u32 *)(c->fs + 0x30), head = *PTR(u32, peb + 0xc) + 0xc;
    for (u32 l = *PTR(u32, head); l != head; l = *PTR(u32, l)) if (a[0] - *PTR(u32, l + 0x18) < *PTR(u32, l + 0x20)) { *PTR(u32, a[1]) = l; RET(0); }
    RET(0xc0000135u);
}
S(LdrRegisterDllNotification) { u64 cookie = 0; u32 r = pe_notice_add(a[0], a[1], a[2], a[3] ? &cookie : NULL); if (!r) *PTR(u32, a[3]) = wow_ptr32(cookie); RET(r); }
S(LdrUnregisterDllNotification) { RET(pe_notice_drop(wow_ptr64(a[0]))); }

// ---- hàm chỉ có ở bản 32 bit của kernel32, ntdll: ở x64 chúng là lệnh máy ----
S(InterlockedIncrement) { RET(__atomic_add_fetch(PTR(u32, a[0]), 1, __ATOMIC_SEQ_CST)); }
S(InterlockedDecrement) { RET(__atomic_sub_fetch(PTR(u32, a[0]), 1, __ATOMIC_SEQ_CST)); }
S(InterlockedExchange) { RET(__atomic_exchange_n(PTR(u32, a[0]), a[1], __ATOMIC_SEQ_CST)); }
S(InterlockedExchangeAdd) { RET(__atomic_fetch_add(PTR(u32, a[0]), a[1], __ATOMIC_SEQ_CST)); }
S(InterlockedCompareExchange) { u32 v = a[2]; __atomic_compare_exchange_n(PTR(u32, a[0]), &v, a[1], false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST); RET(v); }
S(InterlockedCompareExchange64) { u64 v, x; memcpy(&x, a + 1, 8); memcpy(&v, a + 3, 8); __atomic_compare_exchange_n(PTR(u64, a[0]), &v, x, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST); RET(v); }
#define LL(n, T, op, guard) S(n) { T x, y; memcpy(&x, a, 8); memcpy(&y, a + 2, 8); if (guard) { RET(0); } RET(x op y); }
LL(_allmul, u64, *, false) LL(_alldiv, i64, /, !y || (y == -1 && x == INT64_MIN)) LL(_allrem, i64, %, !y || y == -1) LL(_aulldiv, u64, /, !y) LL(_aullrem, u64, %, !y)
#define EDXEAX ((u64)(u32)c->r[RDX] << 32 | (u32)c->r[RAX])
S(_allshl) { u8 k = (u8)c->r[RCX]; RET(k > 63 ? 0 : EDXEAX << k); }
S(_aullshr) { u8 k = (u8)c->r[RCX]; RET(k > 63 ? 0 : EDXEAX >> k); }
S(_allshr) { u8 k = (u8)c->r[RCX]; RET((i64)EDXEAX >> (k > 63 ? 63 : k)); }

// ---- hệ thống ----
S(EncodePointer) { RET(a[0] ^ 0x5a3c96e1u); } // tự nghịch đảo: Decode là cùng một phép
S(IsWow64Process) { RET(wow_engine(c, "kernel32", "IsWow64Process", 2, (u64[]){ wow_ptr64(a[0]), a[1] })); }
S(IsWow64Process2) { RET(wow_engine(c, "kernel32", "IsWow64Process2", 3, (u64[]){ wow_ptr64(a[0]), a[1], a[2] })); }
static void system_info32(Cpu *c, u32 *o, bool native) {
    u64 n[6] = {0};
    wow_engine(c, "kernel32", "GetNativeSystemInfo", 1, (u64[]){ (u64)n });
    o[0] = native ? (u32)n[0] : 0;
    o[1] = n[0] >> 32; o[2] = (u32)n[1]; o[3] = 0x7ffeffff;
    o[4] = (u32)n[3]; o[5] = (u32)n[4] > 32 ? 32 : (u32)n[4];
    o[6] = native ? n[4] >> 32 : 586;
    o[7] = (u32)n[5]; o[8] = n[5] >> 32;
}
// Hai hàm này trả một dãy dòng theo bố cục 32 bit do nt_core.c tự dựng, không qua bảng đổi từng cấu trúc
S(GetLogicalProcessorInformation) { RET(wow_engine(c, "kernel32", "GetLogicalProcessorInformation", 2, (u64[]){ a[0], a[1] })); }
S(GetLogicalProcessorInformationEx) { RET(wow_engine(c, "kernel32", "GetLogicalProcessorInformationEx", 3, (u64[]){ a[0], a[1], a[2] })); }
// STARTUPINFO 32 bit. Các chuỗi của engine nằm trên 4 GB nên phải có bản sao ở vùng thấp, giữ suốt đời tiến trình
static bool startup32(Cpu *c, u32 *o, bool w, u64 *out) {
    static _Atomic u32 kept[2][2]; u64 s[13] = { 0 };
    wow_engine(c, "kernel32", "GetStartupInfoA", 1, (u64[]){ (u64)s });
    for (int i = 0; i < 2; i++) if (!kept[w][i]) { // hai luồng cùng tới thì cùng một nội dung, chỉ dư một bản
        const char *t = (const char *)s[2 + i];
        kept[w][i] = !t ? 0 : w ? (u32)(u64)low_wide(t) : (u32)(u64)wow_low_str(t);
    }
    memset(o, 0, 68); o[0] = 68; o[2] = kept[w][0]; o[3] = kept[w][1];
    memcpy(o + 4, s + 4, 34);       // dwX .. wShowWindow; cbReserved2 = 0
    for (int i = 0; i < 3; i++) o[14 + i] = (u32)s[10 + i];
    RET(0);
}
S(GetStartupInfoA) { return startup32(c, PTR(u32, a[0]), false, out); }
S(GetStartupInfoW) { return startup32(c, PTR(u32, a[0]), true, out); }
S(GetSystemInfo) { system_info32(c, PTR(u32, a[0]), false); RET(0); }
S(GetNativeSystemInfo) { system_info32(c, PTR(u32, a[0]), true); RET(0); }
static bool query(Cpu *c, u32 at, u32 to, u32 len, u64 *out) { // MEMORY_BASIC_INFORMATION: 28 byte ở đây, 48 byte trong engine
    u64 m[6] = { 0 }; u32 *o = PTR(u32, to);
    if (len < 28) { set_err(c, 24); RET(0); }
    if (at >= 0x7fff0000u || !wow_engine(c, "kernel32", "VirtualQuery", 3, (u64[]){ at, (u64)m, 48 })) { set_err(c, 87); RET(0); }
    const u8 *b = (u8 *)m; u64 size = m[3];
    // VirtualQuery làm tròn địa chỉ xuống đầu trang trước khi tính RegionSize.
    if (m[0] > at || size <= at - m[0]) { set_err(c, 87); RET(0); }
    if (size > 0x7fff0000ull - m[0]) size = 0x7fff0000ull - m[0];
    o[0] = (u32)m[0]; o[1] = (u32)m[1]; memcpy(o + 2, b + 16, 4); o[3] = (u32)size; memcpy(o + 4, b + 32, 12);
    Mod32 *image = wow_module_at(at);
    if (image) {
        o[1] = image->base; o[2] = 0x80; o[6] = 0x1000000;
        u32 end = image->base + ((image->size + 0xfff) & ~0xfffu);
        if (at < end && o[0] + o[3] > end) o[3] = end - o[0];
    } else if (o[1] && wow_module_at(o[1])) { o[1] = o[2] = o[6] = 0; o[4] = 0x10000; o[5] = 1; } // phần giữ chỗ tới mốc 64 KB không thuộc ảnh: với chương trình là chỗ trống
    RET(28);
}
S(VirtualQuery) { return query(c, a[0], a[1], a[2], out); }
S(VirtualQueryEx) { return query(c, a[1], a[2], a[3], out); }

// ---- cửa sổ: GetWindowLong của Win32 chính là GetWindowLongPtr ----
static bool own_slot(Cpu *c, u32 h, i32 at) { // ô riêng của cửa sổ, của lớp rộng đúng 4 byte ở đây; ghi 8 byte sẽ đè ô bên cạnh
    if (at < 0) return false;
    char t[16] = { 0 }; wow_engine(c, "user32", "GetClassNameA", 3, (u64[]){ wow_ptr64(h), (u64)t, 16 });
    return strcmp(t, "#32770") != 0;
}
static i32 long_at(Cpu *c, u32 h, i32 at) { // ô riêng của hộp thoại: DWL_DLGPROC là 4 ở đây, 8 trong engine; DWL_USER là 8 ở đây, 16 trong engine
    if (at != 4 && at != 8) return at;
    char t[16] = { 0 }; wow_engine(c, "user32", "GetClassNameA", 3, (u64[]){ wow_ptr64(h), (u64)t, 16 });
    return strcmp(t, "#32770") ? at : 2 * at;
}
#define LONGPTR(n, k) S(n) { if (own_slot(c, a[0], (i32)a[1])) RET((u32)wow_engine(c, "user32", #n, k, (u64[]){ wow_ptr64(a[0]), (u64)a[1], k > 2 ? a[2] : 0 })); u64 v[3] = { wow_ptr64(a[0]), (u64)(i64)(#n[3] == 'W' ? long_at(c, a[0], (i32)a[1]) : (i32)a[1]), k > 2 ? wow_param64(a[2]) : 0 }; char t[40]; size_t z = strlen(#n); snprintf(t, sizeof t, "%.*sPtr%c", (int)z - 1, #n, #n[z - 1]); RET(wow_ptr32(wow_engine(c, "user32", t, k, v))); }
LONGPTR(GetWindowLongA, 2) LONGPTR(GetWindowLongW, 2) LONGPTR(SetWindowLongA, 3) LONGPTR(SetWindowLongW, 3)
LONGPTR(GetClassLongA, 2) LONGPTR(GetClassLongW, 2) LONGPTR(SetClassLongA, 3) LONGPTR(SetClassLongW, 3)

// Thông điệp gửi tới điều khiển: lParam có thể là struct có con trỏ
// at: chỗ của số thông điệp trong a. proc: tên thủ tục của engine sẽ nhận, NULL nếu người nhận là mã 32 bit: khi đó struct cứ để nguyên,
// lớp con của chương trình đọc đúng bố cục của nó rồi mới tới CallWindowProc.
static bool send(Cpu *c, const char *name, u32 *a, int at, const char *proc, u64 *out) {
    if ((!proc && a[at] != 0x4a) || a[at] == 0x220) return false; // WM_MDICREATE: MDIClient tự đọc bản 32 bit, vì con còn nhận lại chính con trỏ đó
    if (!proc) proc = "";
    if (wow_ptr64(a[at + 2]) != (u64)(i64)(i32)a[at + 2]) return false; // bản mượn của một struct trong engine
    int m = a[at + 2] >> 16 ? wow_message_layout(a[at], a[at + 1], 0) : -1; u8 t[512] = { 0 };
    u32 msg = a[at];
    if (msg == 0x1104 && a[at + 2] >> 16) { // TVM_GETITEMRECT: bốn byte đầu của RECT là HTREEITEM, trong engine là tám
        u64 r[2] = { wow_ptr64(*PTR(u32, a[at + 2])), 0 }, v[5] = { wow_ptr64(a[0]), a[1], a[2], 0, 0 };
        v[at] = msg; v[at + 1] = a[at + 1]; v[at + 2] = (u64)r; *out = wow_engine(c, "user32", name, at + 3, v);
        if ((u32)*out) memcpy(PTR(void, a[at + 2]), r, 16);
        return true;
    }
    if (a[at + 2] >> 16 && a[at + 1] && a[at + 1] <= 4096 && (msg == 0x414 || msg == 0x444) && wow_named[WL_TBBUTTON] >= 0) { // TB_ADDBUTTONS: mảng TBBUTTON
        const WowLayout *l = &wow_layouts[wow_named[WL_TBBUTTON]];
        if (!strcmp(proc, "vg_toolbar")) {
            u8 *v = calloc(a[at + 1], l->size64);
            if (!v) RET(0);
            for (u32 k = 0; k < a[at + 1]; k++) wow_conv(l, v + (size_t)k * l->size64, PTR(void, a[at + 2] + k * l->size32), true);
            u64 q[5] = { wow_ptr64(a[0]), a[1] }; q[at] = msg; q[at + 1] = a[at + 1]; q[at + 2] = (u64)v;
            *out = wow_engine(c, "user32", name, at + 3, q); free(v);
            return true;
        }
    }
    if (!strcmp(proc, "vg_toolbar") && (msg == 0x415 || msg == 0x443 || msg == 0x417)) m = WL_TBBUTTON; // chèn, đọc một nút
    if ((!strcmp(proc, "vg_toolbar") && msg == 0x413) || (!strcmp(proc, "vg_edit") && msg == 0x44b)) { // TBADDBITMAP { inst, số }, TEXTRANGE { đầu, cuối, bộ đệm }
        const u32 *p = PTR(u32, a[at + 2]); u64 b[2] = { wow_ptr64(p[0]), wow_ptr64(p[1]) }, q[5] = { wow_ptr64(a[0]), a[1] };
        if (msg == 0x44b) memcpy(b, p, 8), b[1] = wow_ptr64(p[2]);
        q[at] = msg; q[at + 1] = a[at + 1]; q[at + 2] = (u64)b;
        RET(wow_engine(c, "user32", name, at + 3, q));
    }
    if (m < 0 && a[at + 2] >> 16 && ((msg >= 0x404 && msg <= 0x40e) || (msg >= 0x432 && msg <= 0x43a))) { // số này mỗi loại điều khiển hiểu một kiểu
        if (!strcmp(proc, "vg_tooltip") && msg != 0x407 && msg != 0x40a && msg != 0x437) m = WL_TOOLINFO;
    }
    if (m < 0 || wow_named[m] < 0 || m == WL_NMHDR) return false;
    const WowLayout *l = &wow_layouts[wow_named[m]]; u64 v[5] = { wow_ptr64(a[0]), a[1], a[2], 0, 0 };
    if (l->size64 > sizeof t) return false;
    wow_conv(l, t, PTR(void, a[at + 2]), true);
    v[at] = a[at]; v[at + 1] = a[at + 1]; v[at + 2] = (u64)t;
    u64 r = wow_engine(c, "user32", name, at + 3, v);
    wow_conv(l, t, PTR(void, a[at + 2]), false);
    RET(wow_ptr32(r));
}
static const char *proc_of(Cpu *c, u64 hwnd) { return wow_stub_name(wow_engine(c, "user32", "GetWindowLongPtrW", 2, (u64[]){ hwnd, (u64)-4 })); }
static const char *item_proc(Cpu *c, u32 *a) { return proc_of(c, wow_engine(c, "user32", "GetDlgItem", 2, (u64[]){ wow_ptr64(a[0]), a[1] })); }
S(SendMessageA) { return a[3] >> 16 && send(c, "SendMessageA", a, 1, proc_of(c, wow_ptr64(a[0])), out); }
S(SendMessageW) { return a[3] >> 16 && send(c, "SendMessageW", a, 1, proc_of(c, wow_ptr64(a[0])), out); }
S(SendDlgItemMessageA) { return a[4] >> 16 && send(c, "SendDlgItemMessageA", a, 2, item_proc(c, a), out); }
S(SendDlgItemMessageW) { return a[4] >> 16 && send(c, "SendDlgItemMessageW", a, 2, item_proc(c, a), out); }
S(CallWindowProcA) { return a[4] >> 16 && send(c, "CallWindowProcA", a, 2, wow_stub_name(a[0]), out); }
S(CallWindowProcW) { return a[4] >> 16 && send(c, "CallWindowProcW", a, 2, wow_stub_name(a[0]), out); }
S(SendInput) { // INPUT: 28 byte ở đây, 40 byte trong engine
    u32 n = a[0] > 1024 ? 1024 : a[0]; u64 t[1024 / 8 * 5];
    if (a[2] != 28 || !a[1] || !n) { set_err(c, 87); RET(0); }
    u32 done = 0;
    while (done < n) {
        u32 k = n - done > 128 ? 128 : n - done; memset(t, 0, 40 * (size_t)k);
        for (u32 i = 0; i < k; i++) {
            const u8 *p = PTR(u8, a[1] + 28 * (done + i)); u8 *q = (u8 *)t + 40 * i; u32 type, x; memcpy(&type, p, 4); memcpy(q, p, 4); int body = type ? 12 : 20;
            memcpy(q + 8, p + 4, (size_t)body); memcpy(&x, p + 4 + body, 4); memcpy(q + 8 + body + 4, &x, 4);
        }
        u32 r = (u32)wow_engine(c, "user32", "SendInput", 3, (u64[]){ k, (u64)t, 40 }); done += r;
        if (r < k) break;
    }
    RET(done);
}
S(GetRawInputData) { // RAWINPUTHEADER: 16 byte ở đây, 24 byte trong engine
    u8 t[1200]; u32 n = sizeof t, *size = PTR(u32, a[3]);
    if (a[4] != 16 || !size) { set_err(c, 87); RET(~0u); }
    u32 r = (u32)wow_engine(c, "user32", "GetRawInputData", 5, (u64[]){ wow_ptr64(a[0]), a[1], (u64)t, (u64)&n, 24 });
    if (r == ~0u || r < 24) RET(r);
    if (!a[2]) { *size = r - 8; RET(0); }
    if (*size < r - 8) { *size = r - 8; set_err(c, 122); RET(~0u); }
    u64 dev, w; u32 total; memcpy(&total, t + 4, 4); memcpy(&dev, t + 8, 8); memcpy(&w, t + 16, 8);
    u32 *o = PTR(u32, a[2]); memcpy(o, t, 4); o[1] = total - 8; o[2] = wow_ptr32(dev); o[3] = (u32)w; memcpy(o + 4, t + 24, r - 24);
    RET(r - 8);
}

// Mảng RAWINPUTDEVICELIST (8 và 16 byte), RAWINPUTDEVICE (12 và 16 byte): bảng chữ ký chỉ đổi được một phần tử
S(GetRawInputDeviceList) {
    u64 t[2 * 64]; u32 *n = PTR(u32, a[1]), *o = PTR(u32, a[0]);
    if (!n || a[2] != 8) { set_err(c, 87); RET(~0u); }
    if (o && *n > 64) *n = 64;
    const u32 r = (u32)wow_engine(c, "user32", "GetRawInputDeviceList", 3, (u64[]){ o ? (u64)t : 0, (u64)n, 16 });
    for (u32 i = 0; o && r != ~0u && i < r; i++) o[i * 2] = wow_ptr32(t[i * 2]), o[i * 2 + 1] = (u32)t[i * 2 + 1];
    RET(r);
}
S(RegisterRawInputDevices) {
    u64 t[2 * 64]; const u32 *p = PTR(u32, a[0]);
    if (!p || a[2] != 12 || !a[1] || a[1] > 64) { set_err(c, 87); RET(0); }
    for (u32 i = 0; i < a[1]; i++) { memcpy(&t[i * 2], p + i * 3, 8); t[i * 2 + 1] = wow_ptr64(p[i * 3 + 2]); }
    RET(wow_engine(c, "user32", "RegisterRawInputDevices", 3, (u64[]){ (u64)t, a[1], 16 }));
}
S(GetRegisteredRawInputDevices) {
    u64 t[2 * 64]; u32 *n = PTR(u32, a[1]), *o = PTR(u32, a[0]);
    if (!n || a[2] != 12) { set_err(c, 87); RET(~0u); }
    if (o && *n > 64) *n = 64;
    const u32 r = (u32)wow_engine(c, "user32", "GetRegisteredRawInputDevices", 3, (u64[]){ o ? (u64)t : 0, (u64)n, 16 });
    for (u32 i = 0; o && r != ~0u && i < r; i++) { memcpy(o + i * 3, &t[i * 2], 8); o[i * 3 + 2] = wow_ptr32(t[i * 2 + 1]); }
    RET(r);
}
S(GetRawInputBuffer) { // WOW64 thật cũng để nguyên bản ghi 64 bit (đầu 24 byte), chương trình 32 bit tự bù 8 byte
    if (a[2] != 16) { set_err(c, 87); RET(~0u); }
    RET(wow_engine(c, "user32", "GetRawInputBuffer", 3, (u64[]){ a[0], a[1], 24 }));
}

static bool set_hook(Cpu *c, const char *name, u32 *a, u64 *out) {
    u32 k = a[0] + 1;
    if (k == 6) wow_cb_note(a[1], WOW_CBT);
    else if (k < 16 && wow_hooks[k]) wow_cb_note(a[1], (u32)wow_hooks[k] - 1);
    RET(wow_ptr32(wow_engine(c, "user32", name, 4, (u64[]){ (u64)(i64)(i32)a[0], a[1], wow_ptr64(a[2]), a[3] })));
}
S(SetWindowsHookExA) { return set_hook(c, "SetWindowsHookExA", a, out); }
S(SetWindowsHookExW) { return set_hook(c, "SetWindowsHookExW", a, out); }

// Ngăn xếp mặc định của luồng: lấy ở tiêu đề PE32, vì vùng địa chỉ của chương trình chỉ có 2 GB
static u32 stack_reserve(void) { const u8 *b = PTR(u8, wow_modules->base); u32 n = *PTR(u32, wow_modules->base + *(const u32 *)(const void *)(b + 0x3c) + 0x60); return n < 0x10000 ? 0x100000 : n > 0x4000000 ? 0x4000000 : n; }
S(CreateThread) { if (!a[1] || !(a[4] & 0x10000)) { u32 n = stack_reserve(); if (a[1] < n) a[1] = n; a[4] |= 0x10000; } return false; }
S(beginthreadex) { u32 n = stack_reserve(); if (a[1] < n) a[1] = n; a[4] |= 0x10000; return false; }
S(beginthread) { u32 n = stack_reserve(); if (a[1] < n) a[1] = n; return false; }

// nt_wow_seh.c
#define X(n) bool wow_s_##n(Cpu *c, u32 *a, u64 *out);
X(uncaught_old) X(processing) X(current_ctx) X(adjust_ptr) X(destruct) X(tail) X(node) X(RtlRaiseException) X(RtlRaiseStatus) X(NtRaise) X(NtContinue) X(AddVch) X(RemoveVch) X(setjmp3) X(local_unwind2) X(local_unwind4) X(global_unwind2) X(longjmp_unwind) X(longjmp_unwind4) X(cast) X(typeid) X(castvoid) X(ti_name) X(ti_compare) X(ti_hash) X(exc_dtor) X(exc_what)
X(RaiseException) X(SetFilter) X(CallFilter) X(RtlUnwind) X(AddVeh) X(RemoveVeh) X(setjmp) X(longjmp) X(handler3) X(handler4) X(cxx3) X(cxxthrow) X(current) X(uncaught) X(excopy) X(exfree)
#undef X
bool wow_s_X3DAudioCalculate(Cpu *c, u32 *a, u64 *out); bool wow_s_MFTEnumEx(Cpu *c, u32 *a, u64 *out); bool wow_s_MFTEnum2(Cpu *c, u32 *a, u64 *out); // nt_wow_com.c
#define X(n) bool wow_r_##n(Cpu *c, u32 *a, u64 *out); // nt_wow_res.c
X(FindResourceA) X(FindResourceW) X(FindResourceExA) X(FindResourceExW) X(LoadResource) X(SizeofResource) X(LockResource) X(EnumResourceNamesA) X(EnumResourceNamesW)
X(SListInit) X(SListPush) X(SListPop) X(SListFlush) X(SListDepth) X(WSAStartup) X(GetAddrInfoExA) X(GetAddrInfoExW) X(FreeAddrInfoEx) X(getaddrinfo) X(GetAddrInfoW) X(freeaddrinfo) X(gethostbyname) X(gethostbyaddr) X(WSAPoll) X(GetThreadContext) X(SetThreadContext) X(RtlCaptureContext) X(QueuedEx)
#undef X

#define X(n) bool wow_e_##n(Cpu *c, u32 *a, u64 *out); // nt_wow_ex.c
X(SaCreate) X(SaCreateVector) X(SaAllocDesc) X(SaAllocDescEx) X(SaAllocData) X(SaDestroy) X(SaDestroyData) X(SaDestroyDesc) X(SaDim) X(SaElemsize) X(SaUBound) X(SaLBound) X(SaLock) X(SaUnlock) X(SaAccess) X(SaPtrOf) X(SaGet)
X(SaPut) X(SaCopy) X(SaCopyData) X(SaRedim) X(SaVartype) X(SaSetIID) X(SaGetIID) X(VariantClear) X(VariantCopy) X(SrwInit) X(SrwLock) X(SrwLockShared) X(SrwUnlock) X(SrwUnlockShared) X(SrwTry) X(SrwTryShared) X(CvWake) X(CvWakeAll)
X(CvSleepCs) X(CvSleepSrw) X(CvRtlCs) X(CvRtlSrw) X(OnceRun) X(OnceBegin) X(OnceEnd) X(RtlOnceRun) X(RtlOnceBegin) X(RtlOnceEnd) X(FibAdopt) X(FibNew) X(FibNewEx) X(FibIs) X(FibLeave) X(FibFree) X(FibGo) X(wglProc) X(glGetString)
X(glGetStringi) X(gluString) X(gluError) X(wglExtA) X(wglExtE) X(glMap) X(glMapRange) X(glUnmap) X(glFlushRange) X(servname) X(servport) X(protoname) X(protonum) X(WSAIoctl) X(BCryptEncrypt) X(BCryptDecrypt) X(BCryptSignHash)
X(BCryptVerify) X(MemoryInfo) X(DecodeEx) X(StringPair) X(NetworkParams) X(DnsA) X(DnsW) X(DnsFree)
X(MfAmType) X(GdipEncoders) X(GdipDecoders) X(TokenInfo) X(ProcAttr) X(WorkingSetEx) X(BarInit) X(BarEnter) X(BarDelete) X(OtmA) X(OtmW) X(CrackH) X(MakeH) X(CrackA) X(CrackW) X(MakeA) X(MakeW) X(AdaptersInfo) X(AdaptersAddresses) X(ArgvW)
X(NtLoadDriver) X(NtUnloadDriver) X(VectorFromBstr) X(BstrFromVector) X(VarDiv) X(BstrFromR8) X(CoCreateInstanceEx)
#undef X

// FormatMessage chèn theo chỉ số, không dùng cách đọc tuần tự của printf.
extern u64 nt_format_message(Cpu *c, bool w, const u32 *a);
S(FormatMessageA) { RET(nt_format_message(c, false, a)); }
S(FormatMessageW) { RET(nt_format_message(c, true, a)); }

S(RegisterWaitForSingleObject) {
    RET(nt_register_wait(c, PTR(void,a[0]), wow_ptr64(a[1]), a[2], wow_param64(a[3]), a[4], a[5], wow_ptr32));
}
// HSTRING_HEADER 20 byte nằm trong vùng của người gọi và chính nó là HSTRING
S(WindowsCreateStringReference) {
    u32 *h = PTR(u32, a[2]), n = a[1];
    if (!h || !a[3] || (!a[0] && n) || (n && PTR(u16, a[0])[n])) RET(0x80070057u);
    h[0] = 1; h[1] = n; h[2] = h[3] = 0; h[4] = a[0];
    *PTR(u32, a[3]) = n ? a[2] : 0;
    RET(0);
}
extern bool clr_door32(Cpu *c, u32 *a, u64 *out); // clr_native.c
const WowSpecial wow_specials[] = {
    { "vigil_clr_delegate", 0, clr_door32 },
#define A(n, b) { #n, b, s_##n },
    A(RegisterWaitForSingleObject,24) A(WindowsCreateStringReference,16) A(CallWindowProcA,20) A(CallWindowProcW,20)
    { "__p__acmdln", -1, s_p_acmdln }, { "__p__wcmdln", -1, s_p_wcmdln }, { "__p__pgmptr", -1, s_p_pgmptr }, { "__p__wpgmptr", -1, s_p_wpgmptr }, { "__p___argc", -1, s_p_argc }, { "__p___argv", -1, s_p_argv }, { "__p___wargv", -1, s_p_wargv },
    { "__p__environ", -1, s_p_environ }, { "__p__wenviron", -1, s_p_wenviron }, { "__p___initenv", -1, s_p_initenv }, { "__p___winitenv", -1, s_p_winitenv }, { "__p__fmode", -1, s_p_fmode }, { "__p__commode", -1, s_p_commode },
    { "__pctype_func", -1, s_pctype_table }, { "__pwctype_func", -1, s_pwctype_table },
    { "___lc_locale_name_func", -1, s_locale_names }, { "___lc_handle_func", -1, s_locale_handles },
    { "_get_stream_buffer_pointers", -1, s_stream_ptrs },
    { "__iob_func", -1, s_iob_func }, { "__p__iob", -1, s_iob_func }, { "__acrt_iob_func", -1, s_acrt_iob }, { "_errno", -1, s_errno_ }, { "__getmainargs", -1, s_getmainargs }, { "__wgetmainargs", -1, s_wgetmainargs },
    { "_initterm", -1, s_initterm }, { "_initterm_e", -1, s_initterm_e }, { "__dllonexit", -1, s_dllonexit }, { "qsort", -1, s_qsort }, { "bsearch", -1, s_bsearch }, { "_lfind", -1, s_lfind }, { "_lsearch", -1, s_lsearch }, { "qsort_s", -1, s_qsort_s }, { "bsearch_s", -1, s_bsearch_s }, { "_lfind_s", -1, s_lfind_s }, { "_lsearch_s", -1, s_lsearch_s },
    A(isupper, -1) A(islower, -1) A(isdigit, -1) A(isalpha, -1) A(isalnum, -1) A(isxdigit, -1) A(isspace, -1) A(tolower, -1) A(toupper, -1) A(abs, -1) { "labs", -1, s_abs }, { "_abs64", -1, s_llabs }, { "llabs", -1, s_llabs }, { "_ftol", -1, s_ftol }, { "_ftol2", -1, s_ftol }, { "_ftol2_sse", -1, s_ftol },
    A(FormatMessageA, 28) A(FormatMessageW, 28)
    A(LoadLibraryA, 4) A(LoadLibraryW, 4) A(LoadLibraryExA, 12) A(LoadLibraryExW, 12) A(GetModuleHandleA, 4) A(GetModuleHandleW, 4) A(GetModuleHandleExA, 12) A(GetModuleHandleExW, 12)
    A(GetModuleFileNameA, 12) A(GetModuleFileNameW, 12) A(GetProcAddress, 8) { "GetProcAddressForCaller", 12, s_GetProcAddress }, A(FreeLibrary, 4) A(DisableThreadLibraryCalls, 4) A(FreeLibraryAndExitThread, 8)
    { "RtlCaptureStackBackTrace", 16, s_BackTrace }, { "CaptureStackBackTrace", 16, s_BackTrace }, A(TlsGetValue, 4) A(TlsGetValue2, 4) A(TlsSetValue, 8) A(TlsFree, 4)
    A(LdrLoadDll, 16) A(LdrGetDllHandle, 16) A(LdrGetDllHandleEx, 20) A(LdrUnloadDll, 4) A(LdrAddRefDll, 8) { "LdrDisableThreadCalloutsForDll", 4, s_LdrDisableThreadCallouts }, A(LdrGetProcedureAddress, 16) { "LdrGetProcedureAddressEx", 20, s_LdrGetProcedureAddress }, { "LdrGetProcedureAddressForCaller", 24, s_LdrGetProcedureAddress },
    { "LdrFindEntryForAddress", 8, s_LdrFindEntry }, A(LdrRegisterDllNotification, 16) A(LdrUnregisterDllNotification, 4)
    A(InterlockedIncrement, 4) A(InterlockedDecrement, 4) A(InterlockedExchange, 8) A(InterlockedExchangeAdd, 8) A(InterlockedCompareExchange, 12) A(InterlockedCompareExchange64, 20)
    A(_allmul, 16) A(_alldiv, 16) A(_allrem, 16) A(_aulldiv, 16) A(_aullrem, 16) A(_allshl, 0) A(_allshr, 0) A(_aullshr, 0)
    A(EncodePointer, 4) { "DecodePointer", 4, s_EncodePointer }, { "EncodeSystemPointer", 4, s_EncodePointer }, { "DecodeSystemPointer", 4, s_EncodePointer }, { "RtlEncodePointer", 4, s_EncodePointer }, { "RtlDecodePointer", 4, s_EncodePointer },
    A(CreateThread, 24) { "_beginthreadex", -1, s_beginthreadex }, { "_beginthread", -1, s_beginthread }, A(SetWindowsHookExA, 16) A(SetWindowsHookExW, 16) A(SendMessageA, 16) A(SendMessageW, 16) A(SendDlgItemMessageA, 20) A(SendDlgItemMessageW, 20) A(SendInput, 12) A(GetRawInputData, 20)
    A(GetRawInputDeviceList, 12) A(RegisterRawInputDevices, 12) A(GetRegisteredRawInputDevices, 12) A(GetRawInputBuffer, 12)
    A(GetStartupInfoA, 4) A(GetStartupInfoW, 4) A(GetLogicalProcessorInformation, 8) A(GetLogicalProcessorInformationEx, 12) A(IsWow64Process, 8) A(IsWow64Process2, 12) A(GetSystemInfo, 4) A(GetNativeSystemInfo, 4) A(VirtualQuery, 12) A(VirtualQueryEx, 16)
    A(GetWindowLongA, 8) A(GetWindowLongW, 8) A(SetWindowLongA, 12) A(SetWindowLongW, 12) A(GetClassLongA, 8) A(GetClassLongW, 8) A(SetClassLongA, 12) A(SetClassLongW, 12)
    { "RaiseException", 16, wow_s_RaiseException }, { "SetUnhandledExceptionFilter", 4, wow_s_SetFilter }, { "UnhandledExceptionFilter", 4, wow_s_CallFilter }, { "RtlUnwind", 16, wow_s_RtlUnwind },
    { "AddVectoredExceptionHandler", 8, wow_s_AddVeh }, { "RemoveVectoredExceptionHandler", 4, wow_s_RemoveVeh }, { "_setjmp", -1, wow_s_setjmp }, { "_setjmp3", -1, wow_s_setjmp3 }, { "setjmp", -1, wow_s_setjmp }, { "longjmp", -1, wow_s_longjmp },
    { "__uncaught_exception", -1, wow_s_uncaught_old }, { "__processing_throw", -1, wow_s_processing }, { "__current_exception_context", -1, wow_s_current_ctx }, { "__AdjustPointer", -1, wow_s_adjust_ptr }, { "__DestructExceptionObject", -1, wow_s_destruct },
    { "vg_seh_node", -1, wow_s_node }, { "vg_raise_tail", -1, wow_s_tail }, { "vg_exc_dtor", 4, wow_s_exc_dtor }, { "vg_exc_what", 0, wow_s_exc_what },
    { "RtlRaiseException", 4, wow_s_RtlRaiseException }, { "RtlRaiseStatus", 4, wow_s_RtlRaiseStatus }, { "NtRaiseException", 12, wow_s_NtRaise }, { "ZwRaiseException", 12, wow_s_NtRaise }, { "NtContinue", 8, wow_s_NtContinue }, { "ZwContinue", 8, wow_s_NtContinue }, { "RtlRestoreContext", 8, wow_s_NtContinue },
    { "RtlSetUnhandledExceptionFilter", 4, wow_s_SetFilter },
    { "RtlAddVectoredExceptionHandler", 8, wow_s_AddVeh }, { "RtlRemoveVectoredExceptionHandler", 4, wow_s_RemoveVeh }, { "AddVectoredContinueHandler", 8, wow_s_AddVch }, { "RtlAddVectoredContinueHandler", 8, wow_s_AddVch }, { "RemoveVectoredContinueHandler", 4, wow_s_RemoveVch }, { "RtlRemoveVectoredContinueHandler", 4, wow_s_RemoveVch },
    { "_local_unwind2", -1, wow_s_local_unwind2 }, { "_local_unwind4", -1, wow_s_local_unwind4 }, { "_global_unwind2", -1, wow_s_global_unwind2 }, { "_seh_longjmp_unwind", 4, wow_s_longjmp_unwind }, { "_seh_longjmp_unwind4", 4, wow_s_longjmp_unwind4 },
    { "__RTDynamicCast", -1, wow_s_cast }, { "__RTtypeid", -1, wow_s_typeid }, { "__RTCastToVoid", -1, wow_s_castvoid }, { "__std_type_info_name", -1, wow_s_ti_name }, { "__std_type_info_compare", -1, wow_s_ti_compare }, { "__std_type_info_hash", -1, wow_s_ti_hash },
    { "__CxxFrameHandler", -1, wow_s_cxx3 }, { "__CxxFrameHandler2", -1, wow_s_cxx3 }, { "__CxxFrameHandler3", -1, wow_s_cxx3 }, { "_CxxThrowException", 8, wow_s_cxxthrow },
    { "__current_exception", -1, wow_s_current }, { "__uncaught_exceptions", -1, wow_s_uncaught },
    { "__std_exception_copy", -1, wow_s_excopy }, { "__std_exception_destroy", -1, wow_s_exfree },
    { "_except_handler3", -1, wow_s_handler3 }, { "_except_handler4_common", -1, wow_s_handler4 },
    { "X3DAudioCalculate", -1, wow_s_X3DAudioCalculate }, { "MFTEnumEx", 36, wow_s_MFTEnumEx }, { "MFTEnum2", 40, wow_s_MFTEnum2 },
#define R(n, b) { #n, b, wow_r_##n },
    R(LockResource, 4)
    { "InitializeSListHead", 4, wow_r_SListInit }, { "RtlInitializeSListHead", 4, wow_r_SListInit }, { "InterlockedPushEntrySList", 8, wow_r_SListPush }, { "RtlInterlockedPushEntrySList", 8, wow_r_SListPush }, { "InterlockedPopEntrySList", 4, wow_r_SListPop }, { "RtlInterlockedPopEntrySList", 4, wow_r_SListPop },
    { "InterlockedFlushSList", 4, wow_r_SListFlush }, { "RtlInterlockedFlushSList", 4, wow_r_SListFlush }, { "QueryDepthSList", 4, wow_r_SListDepth }, { "RtlQueryDepthSList", 4, wow_r_SListDepth },
    R(GetAddrInfoExA, 40) R(GetAddrInfoExW, 40) R(FreeAddrInfoEx, 4) { "FreeAddrInfoExW", 4, wow_r_FreeAddrInfoEx },
    R(getaddrinfo, 16) { "GetAddrInfoA", 16, wow_r_getaddrinfo }, R(GetAddrInfoW, 16) R(freeaddrinfo, 4) { "FreeAddrInfoA", 4, wow_r_freeaddrinfo }, { "FreeAddrInfoW", 4, wow_r_freeaddrinfo }, R(gethostbyname, 4) R(gethostbyaddr, 12) R(WSAPoll, 12)
    R(WSAStartup, 8) R(GetThreadContext, 8) R(SetThreadContext, 8) R(RtlCaptureContext, 4) { "GetQueuedCompletionStatusEx", 24, wow_r_QueuedEx },
    { "SafeArrayCreate", 12, wow_e_SaCreate }, { "SafeArrayCreateVector", 12, wow_e_SaCreateVector }, { "SafeArrayCreateEx", 16, wow_e_SaCreate }, { "SafeArrayCreateVectorEx", 16, wow_e_SaCreateVector }, { "SafeArrayAllocDescriptor", 8, wow_e_SaAllocDesc },
    { "SafeArrayAllocDescriptorEx", 12, wow_e_SaAllocDescEx }, { "SafeArrayAllocData", 4, wow_e_SaAllocData }, { "SafeArrayDestroy", 4, wow_e_SaDestroy }, { "SafeArrayDestroyData", 4, wow_e_SaDestroyData }, { "SafeArrayDestroyDescriptor", 4, wow_e_SaDestroyDesc },
    { "SafeArrayGetDim", 4, wow_e_SaDim }, { "SafeArrayGetElemsize", 4, wow_e_SaElemsize }, { "SafeArrayGetUBound", 12, wow_e_SaUBound }, { "SafeArrayGetLBound", 12, wow_e_SaLBound }, { "SafeArrayLock", 4, wow_e_SaLock },
    { "SafeArrayUnlock", 4, wow_e_SaUnlock }, { "SafeArrayAccessData", 8, wow_e_SaAccess }, { "SafeArrayUnaccessData", 4, wow_e_SaUnlock }, { "SafeArrayPtrOfIndex", 12, wow_e_SaPtrOf }, { "SafeArrayGetElement", 12, wow_e_SaGet },
    { "SafeArrayPutElement", 12, wow_e_SaPut }, { "SafeArrayCopy", 8, wow_e_SaCopy }, { "SafeArrayCopyData", 8, wow_e_SaCopyData }, { "SafeArrayRedim", 8, wow_e_SaRedim }, { "SafeArrayGetVartype", 8, wow_e_SaVartype }, { "SafeArraySetIID", 8, wow_e_SaSetIID },
    { "SafeArrayGetIID", 8, wow_e_SaGetIID }, { "VectorFromBstr", 8, wow_e_VectorFromBstr }, { "BstrFromVector", 8, wow_e_BstrFromVector }, { "VarDiv", 12, wow_e_VarDiv }, { "VarBstrFromR8", 20, wow_e_BstrFromR8 }, { "CoCreateInstanceEx", 24, wow_e_CoCreateInstanceEx },
    { "VariantClear", 4, wow_e_VariantClear }, { "VariantCopy", 8, wow_e_VariantCopy }, { "InitializeSRWLock", 4, wow_e_SrwInit }, { "AcquireSRWLockExclusive", 4, wow_e_SrwLock },
    { "AcquireSRWLockShared", 4, wow_e_SrwLockShared }, { "ReleaseSRWLockExclusive", 4, wow_e_SrwUnlock }, { "ReleaseSRWLockShared", 4, wow_e_SrwUnlockShared }, { "TryAcquireSRWLockExclusive", 4, wow_e_SrwTry }, { "TryAcquireSRWLockShared", 4, wow_e_SrwTryShared },
    { "RtlInitializeSRWLock", 4, wow_e_SrwInit }, { "RtlAcquireSRWLockExclusive", 4, wow_e_SrwLock }, { "RtlAcquireSRWLockShared", 4, wow_e_SrwLockShared }, { "RtlReleaseSRWLockExclusive", 4, wow_e_SrwUnlock }, { "RtlReleaseSRWLockShared", 4, wow_e_SrwUnlockShared },
    { "RtlTryAcquireSRWLockExclusive", 4, wow_e_SrwTry }, { "RtlTryAcquireSRWLockShared", 4, wow_e_SrwTryShared }, { "InitializeConditionVariable", 4, wow_e_SrwInit }, { "RtlInitializeConditionVariable", 4, wow_e_SrwInit },
    { "WakeConditionVariable", 4, wow_e_CvWake }, { "WakeAllConditionVariable", 4, wow_e_CvWakeAll }, { "RtlWakeConditionVariable", 4, wow_e_CvWake }, { "RtlWakeAllConditionVariable", 4, wow_e_CvWakeAll }, { "SleepConditionVariableCS", 12, wow_e_CvSleepCs },
    { "SleepConditionVariableSRW", 16, wow_e_CvSleepSrw }, { "RtlSleepConditionVariableCS", 12, wow_e_CvRtlCs }, { "RtlSleepConditionVariableSRW", 16, wow_e_CvRtlSrw }, { "InitOnceInitialize", 4, wow_e_SrwInit }, { "RtlRunOnceInitialize", 4, wow_e_SrwInit },
    { "InitOnceExecuteOnce", 16, wow_e_OnceRun }, { "InitOnceBeginInitialize", 16, wow_e_OnceBegin }, { "InitOnceComplete", 12, wow_e_OnceEnd }, { "RtlRunOnceExecuteOnce", 16, wow_e_RtlOnceRun }, { "RtlRunOnceBeginInitialize", 12, wow_e_RtlOnceBegin },
    { "RtlRunOnceComplete", 12, wow_e_RtlOnceEnd }, { "ConvertThreadToFiber", 4, wow_e_FibAdopt }, { "ConvertThreadToFiberEx", 8, wow_e_FibAdopt }, { "CreateFiber", 12, wow_e_FibNew }, { "CreateFiberEx", 20, wow_e_FibNewEx },
    { "IsThreadAFiber", 0, wow_e_FibIs }, { "ConvertFiberToThread", 0, wow_e_FibLeave }, { "DeleteFiber", 4, wow_e_FibFree }, { "SwitchToFiber", 4, wow_e_FibGo }, { "wglGetProcAddress", 4, wow_e_wglProc }, { "wglGetDefaultProcAddress", 4, wow_e_wglProc },
    { "glGetString", 4, wow_e_glGetString }, { "glGetStringi", 8, wow_e_glGetStringi }, { "gluGetString", 4, wow_e_gluString }, { "gluErrorString", 4, wow_e_gluError }, { "wglGetExtensionsStringARB", 4, wow_e_wglExtA }, { "wglGetExtensionsStringEXT", 0, wow_e_wglExtE },
    { "glMapBuffer", 8, wow_e_glMap }, { "glMapBufferARB", 8, wow_e_glMap }, { "glMapBufferRange", 16, wow_e_glMapRange }, { "glUnmapBuffer", 4, wow_e_glUnmap }, { "glUnmapBufferARB", 4, wow_e_glUnmap }, { "glFlushMappedBufferRange", 12, wow_e_glFlushRange },
    { "getservbyname", 8, wow_e_servname }, { "getservbyport", 8, wow_e_servport }, { "getprotobyname", 4, wow_e_protoname }, { "getprotobynumber", 4, wow_e_protonum }, { "WSAIoctl", 36, wow_e_WSAIoctl }, { "BCryptEncrypt", 40, wow_e_BCryptEncrypt },
    { "BCryptDecrypt", 40, wow_e_BCryptDecrypt }, { "BCryptSignHash", 32, wow_e_BCryptSignHash }, { "BCryptVerifySignature", 28, wow_e_BCryptVerify },
    { "GdipGetImageEncoders", 12, wow_e_GdipEncoders }, { "GdipGetImageDecoders", 12, wow_e_GdipDecoders }, { "GetTokenInformation", 20, wow_e_TokenInfo }, { "UpdateProcThreadAttribute", 28, wow_e_ProcAttr }, { "K32QueryWorkingSetEx", 12, wow_e_WorkingSetEx }, { "QueryWorkingSetEx", 12, wow_e_WorkingSetEx }, { "InitializeSynchronizationBarrier", 12, wow_e_BarInit }, { "EnterSynchronizationBarrier", 8, wow_e_BarEnter }, { "DeleteSynchronizationBarrier", 4, wow_e_BarDelete },
    { "GetOutlineTextMetricsA", 12, wow_e_OtmA }, { "GetOutlineTextMetricsW", 12, wow_e_OtmW },
    { "WinHttpCrackUrl", 16, wow_e_CrackH }, { "WinHttpCreateUrl", 16, wow_e_MakeH }, { "InternetCrackUrlA", 16, wow_e_CrackA }, { "InternetCrackUrlW", 16, wow_e_CrackW }, { "InternetCreateUrlA", 16, wow_e_MakeA }, { "InternetCreateUrlW", 16, wow_e_MakeW },
    { "GetProcessMemoryInfo", 12, wow_e_MemoryInfo }, { "K32GetProcessMemoryInfo", 12, wow_e_MemoryInfo },
    { "CryptDecodeObjectEx", 32, wow_e_DecodeEx }, { "SystemFunction032", 8, wow_e_StringPair },
    { "SystemFunction033", 8, wow_e_StringPair }, { "GetNetworkParams", 8, wow_e_NetworkParams },
    { "DnsQuery_A", 24, wow_e_DnsA }, { "DnsQuery_UTF8", 24, wow_e_DnsA }, { "DnsQuery_W", 24, wow_e_DnsW },
    { "DnsFree", 8, wow_e_DnsFree }, { "DnsRecordListFree", 8, wow_e_DnsFree },
    { "GetAdaptersInfo", 8, wow_e_AdaptersInfo }, { "GetAdaptersAddresses", 20, wow_e_AdaptersAddresses },
    { "NtLoadDriver", 4, wow_e_NtLoadDriver }, { "ZwLoadDriver", 4, wow_e_NtLoadDriver }, { "NtUnloadDriver", 4, wow_e_NtUnloadDriver }, { "ZwUnloadDriver", 4, wow_e_NtUnloadDriver },
    { "CommandLineToArgvW", 8, wow_e_ArgvW }, { "MFCreateAMMediaTypeFromMFMediaType", 24, wow_e_MfAmType },
    { NULL, 0, NULL }
};
