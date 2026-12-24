// Phần ít gặp của msvcrt và ucrtbase: số phức, hàm toán nội bộ, tiến trình con, lớp C++ cũ và RTTI.
// Chỉ nt_crt.c dùng tệp này: nó cần các macro FN, P, K32 ở đó. Danh sách tên xuất nằm ở CRT_EXT cuối tệp.
#pragma once
#include <complex.h>
#undef I

// ======================== số phức ========================
// _Dcomplex và _Lcomplex dài 16 byte: truyền bằng con trỏ, trả về qua con trỏ ẩn ở tham số đầu. _Fcomplex dài 8 byte: nằm gọn trong một thanh ghi.
typedef double complex Zd; typedef float complex Zf;
static Zd zd_in(Cpu *c, int i) { Zd z; memcpy(&z, P(void, i), 16); return z; }
static Zf zf_in(Cpu *c, int i) { u64 v = arg(c, i); Zf z; memcpy(&z, &v, 8); return z; }
static u64 zd_out(Cpu *c, Zd z) { memcpy(P(void, 0), &z, 16); return arg(c, 0); }
static u64 zf_out(Zf z) { u64 v; memcpy(&v, &z, 8); return v; }
#define Z1(n) FN(n) { return zd_out(c, n(zd_in(c, 1))); } FN(n##f) { return zf_out(n##f(zf_in(c, 0))); }
#define ZR(n) FN(n) { return retd(c, n(zd_in(c, 0))); } FN(n##f) { return retf(c, n##f(zf_in(c, 0))); }
Z1(cacos) Z1(cacosh) Z1(casin) Z1(casinh) Z1(catan) Z1(catanh) Z1(ccos) Z1(ccosh) Z1(cexp) Z1(clog) Z1(conj) Z1(cproj) Z1(csin) Z1(csinh) Z1(csqrt) Z1(ctan) Z1(ctanh)
ZR(cabs) ZR(carg) ZR(cimag) ZR(creal)
FN(cpow) { return zd_out(c, cpow(zd_in(c, 1), zd_in(c, 2))); }
FN(cpowf) { return zf_out(cpowf(zf_in(c, 0), zf_in(c, 1))); }
FN(clog10) { return zd_out(c, clog(zd_in(c, 1)) * 0.43429448190325182765); }
FN(clog10f) { return zf_out((Zf)(clog((Zd)zf_in(c, 0)) * 0.43429448190325182765)); }
FN(norm) { Zd z = zd_in(c, 0); return retd(c, creal(z) * creal(z) + cimag(z) * cimag(z)); }
FN(normf) { Zf z = zf_in(c, 0); return retf(c, crealf(z) * crealf(z) + cimagf(z) * cimagf(z)); }
FN(_Cbuild) { return zd_out(c, __builtin_complex(argd(c, 1), argd(c, 2))); }
FN(_FCbuild) { return zf_out(__builtin_complex(argf(c, 0), argf(c, 1))); }
FN(_Cmulcc) { Zd a = zd_in(c, 1), b = zd_in(c, 2); return zd_out(c, __builtin_complex(creal(a) * creal(b) - cimag(a) * cimag(b), creal(a) * cimag(b) + cimag(a) * creal(b))); }
FN(_FCmulcc) { Zf a = zf_in(c, 0), b = zf_in(c, 1); return zf_out(__builtin_complex(crealf(a) * crealf(b) - cimagf(a) * cimagf(b), crealf(a) * cimagf(b) + cimagf(a) * crealf(b))); }
FN(_Cmulcr) { Zd a = zd_in(c, 1); double b = argd(c, 2); return zd_out(c, __builtin_complex(creal(a) * b, cimag(a) * b)); }
FN(_FCmulcr) { Zf a = zf_in(c, 0); float b = argf(c, 1); return zf_out(__builtin_complex(crealf(a) * b, cimagf(a) * b)); }

// ======================== hàm toán nội bộ mà msvcp140 gọi ========================
// Trả về loại số như _dtest: 0 là số 0, -1 thường, -2 rất nhỏ, 1 vô cực, 2 NaN
FN(_dexp) { double *p = P(double, 0); *p = argd(c, 1) == 0 ? 0 : ldexp(argd(c, 1) * exp(*p), I32(2)); return DCLASS(*p); }
FN(_fdexp) { float *p = P(float, 0); *p = argf(c, 1) == 0 ? 0 : (float)ldexp((double)argf(c, 1) * exp((double)*p), I32(2)); return DCLASS(*p); }
FN(_dlog) { return retd(c, I32(1) ? log10(argd(c, 0)) : log(argd(c, 0))); }
FN(_fdlog) { return retf(c, I32(1) ? log10f(argf(c, 0)) : logf(argf(c, 0))); }
FN(_dsin) { double x = argd(c, 0), v = U32(1) & 1 ? cos(x) : sin(x); return retd(c, U32(1) & 2 ? -v : v); } // sin(x + n pi/2)
FN(_fdsin) { float x = argf(c, 0), v = U32(1) & 1 ? cosf(x) : sinf(x); return retf(c, U32(1) & 2 ? -v : v); }
FN(_dpoly) { double x = argd(c, 0), v; const double *t = P(double, 1); v = *t; for (int n = I32(2); n > 0; n--) v = v * x + *++t; return retd(c, v); }
FN(_fdpoly) { float x = argf(c, 0), v; const float *t = P(float, 1); v = *t; for (int n = I32(2); n > 0; n--) v = v * x + *++t; return retf(c, v); }
FN(_dscale) { double *p = P(double, 0); *p = ldexp(*p, I32(1)); return DCLASS(*p); }
FN(_fdscale) { float *p = P(float, 0); *p = ldexpf(*p, I32(1)); return DCLASS(*p); }
FN(_dunscale) { double *p = P(double, 1); int e = 0; *p = frexp(*p, &e); *P(i16, 0) = (i16)(isfinite(*p) ? e : 0); return DCLASS(*p); }
FN(_fdunscale) { float *p = P(float, 1); int e = 0; *p = frexpf(*p, &e); *P(i16, 0) = (i16)(isfinite(*p) ? e : 0); return DCLASS(*p); }
FN(_d_int) { // bỏ phần nhỏ hơn 2^-n; trả 0 nếu không có gì để bỏ
    double *p = P(double, 0), v = *p; int n = (i16)U32(1);
    if (!isfinite(v) || v == 0) return DCLASS(v);
    *p = ldexp(trunc(ldexp(v, n)), -n);
    return *p == v ? 0 : (u64)-1;
}
FN(_fd_int) {
    float *p = P(float, 0), v = *p; int n = (i16)U32(1);
    if (!isfinite(v) || v == 0) return DCLASS(v);
    *p = ldexpf(truncf(ldexpf(v, n)), -n);
    return *p == v ? 0 : (u64)-1;
}
FN(_dnorm) { // số rất nhỏ: dịch phần lẻ cho tới khi bit ẩn hiện ra, trả số mũ tương ứng
    u64 *p = P(u64, 0), s = *p & 1ull << 63, m = *p & ((1ull << 52) - 1); int e = 1;
    if (m) for (; !(m >> 52); m <<= 1) e--;
    *p = s | (m & ((1ull << 52) - 1));
    return (u64)(i64)e;
}
FN(_fdnorm) { u32 *p = P(u32, 0), s = *p & 1u << 31, m = *p & 0x7fffff; int e = 1; if (m) for (; !(m >> 23); m <<= 1) e--; *p = s | (m & 0x7fffff); return (u64)(i64)e; }
FN(_fpieee_flt) { return 0; } // EXCEPTION_CONTINUE_SEARCH: engine không sinh ngoại lệ số thực, nên không có gì để xử lý

// ======================== vài hàm nhỏ chuyển sang kernel32 ========================
FN(_getdiskfree) { // struct { tổng cụm, cụm trống, sector mỗi cụm, byte mỗi sector }
    u32 *o = P(u32, 1), v[4]; u16 root[4] = { (u16)('A' + U32(0) - 1), ':', '\\', 0 };
    if (!o || U32(0) > 26) { crt_invalid(c, W_EINVAL); return 87; }
    if (!K32("GetDiskFreeSpaceW", U32(0) ? (u64)root : 0, (u64)&v[0], (u64)&v[1], (u64)&v[2], (u64)&v[3])) { crt_fail_win(get_err(c)); return get_err(c); }
    o[0] = v[3]; o[1] = v[2]; o[2] = v[0]; o[3] = v[1];
    return 0;
}
FN(_loaddll) { return K32("LoadLibraryA", arg(c, 0)); }
FN(_unloaddll) { return K32("FreeLibrary", arg(c, 0)) ? 0 : get_err(c); }
FN(_getdllprocaddr) { return K32("GetProcAddress", arg(c, 0), arg(c, 1) ? arg(c, 1) : arg(c, 2) & 0xffff); }
FN(_setsystime) { // (struct tm *, mili giây)
    const i32 *t = P(i32, 0); u16 s[8] = { (u16)(t[5] + 1900), (u16)(t[4] + 1), (u16)t[6], (u16)t[3], (u16)t[2], (u16)t[1], (u16)t[0], (u16)U32(1) };
    return (u32)K32("SetLocalTime", (u64)s) ? 0 : get_err(c);
}
FN(__crtLCMapStringA) { return K32("LCMapStringA", arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3), arg(c, 4), arg(c, 5)); }
FN(__crtLCMapStringW) { return K32("LCMapStringW", arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3), arg(c, 4), arg(c, 5)); }
FN(__crtCompareStringA) { return K32("CompareStringA", arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3), arg(c, 4), arg(c, 5)); }
FN(__crtCompareStringW) { return K32("CompareStringW", arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3), arg(c, 4), arg(c, 5)); }
FN(__crtGetStringTypeW) { return K32("GetStringTypeW", arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3)); }
FN(__crtGetLocaleInfoW) { return K32("GetLocaleInfoW", arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3)); }

// Hàm _mbs còn thiếu, một byte một ký tự
FN(_mbccpy_s) { // (đích, cỡ, *số byte đã chép, nguồn)
    u8 *d = P(u8, 0); const u8 *s = P(u8, 3); int *n = P(int, 2);
    if (n) *n = 0;
    if (!d || !arg(c, 1)) { crt_invalid(c, W_EINVAL); return W_EINVAL; }
    *d = 0;
    if (!s) { crt_invalid(c, W_EINVAL); return W_EINVAL; }
    *d = *s; if (n) *n = 1;
    return 0;
}
FN(_mbsspnp) { const char *s = P(char, 0) + strspn(P(char, 0), P(char, 1)); return *s ? (u64)s : 0; }

// ======================== tiến trình con: _spawn, _exec, _cwait, system ========================
typedef struct { u64 process, thread; u32 pid, tid; } KidInfo;
static bool is_file(const char *win) { char h[PMAX] = ""; struct stat st; return path_host(win, h, sizeof h) && !stat(h, &st) && S_ISREG(st.st_mode); }
static bool try_name(const char *dir, size_t dn, const char *name, char *out) { // thử thêm đuôi như CRT của Windows
    static const char *const ext[] = { "", ".com", ".exe", ".bat", ".cmd" };
    const char *base = name; for (const char *p = name; *p; p++) if (strchr("\\/:", *p)) base = p + 1;
    bool dot = strchr(base, '.') != NULL;
    for (int k = dot ? 0 : 1; k < (dot ? 1 : 5); k++) {
        snprintf(out, PMAX, "%.*s%s%s%s", (int)dn, dir, dn && !strchr("\\/", dir[dn - 1]) ? "\\" : "", name, ext[k]);
        if (is_file(out)) return true;
    }
    return false;
}
static bool find_program(const char *name, bool path, char *out) { // out cần PMAX
    if (try_name("", 0, name, out)) return true;
    if (!path || strpbrk(name, "\\/:")) return false;
    for (const char *e = crt_env("PATH"); e && *e;) {
        size_t n = strcspn(e, ";");
        if (n && try_name(e, n, name, out)) return true;
        e += n; e += *e == ';';
    }
    return false;
}
// Chạy một EXE. std: ba handle vào, ra, lỗi. Trả về handle tiến trình; 0 nếu hỏng, errno đã đặt.
static u64 run_child(Cpu *c, const char *app, const char *line, const u16 *env, const u64 *std, u32 flags) {
    struct { u32 cb, p0; u64 res, desk, title; u32 xy[7], flags; u16 show, res2; u32 p1; u64 ptr2, std[3]; } si = { .cb = 104, .flags = 0x100 };
    _Static_assert(sizeof si == 104, "STARTUPINFOW");
    KidInfo pi = { 0 };
    crt_stdio_flush();
    for (int k = 0; k < 3; k++) { si.std[k] = std ? std[k] : std_handle(k); if (si.std[k]) K32("SetHandleInformation", si.std[k], 1, 1); } // cho con thừa kế
    u16 *a = dup_w(app), *l = dup_w(line);
    u32 ok = (u32)K32("CreateProcessW", (u64)a, (u64)l, 0, 0, 1, flags | 0x400, (u64)env, 0, (u64)&si, (u64)&pi);
    free(a); free(l);
    if (!ok) { crt_fail_win(get_err(c)); return 0; }
    K32("CloseHandle", pi.thread);
    return pi.process;
}
u64 crt_wait_child(Cpu *c, u64 process) { // đợi xong rồi đóng handle, trả mã thoát
    u32 code = 0;
    K32("WaitForSingleObject", process, 0xffffffff);
    K32("GetExitCodeProcess", process, (u64)&code);
    K32("CloseHandle", process);
    return code;
}
static u64 spawn_api(Cpu *c, int mode, bool w, int k, bool list, bool path, bool has_env) { // k: vị trí của tên chương trình
    const void *name = P(void, k); void *const *v = list ? (void *const *)arg_list(c, k + 1) : P(void *, k + 1), *const *e = NULL;
    if (!name || !v || !*v || (u32)mode > 4) { crt_invalid(c, W_EINVAL); return NEG; }
    size_t n = 0, total = 1; while (v[n]) n++;
    if (has_env) e = list ? (void *const *)v[n + 1] : P(void *, k + 2);
    char *app = w ? dup_a(name) : strdup(name), found[PMAX], *line, *o;
    for (size_t i = 0; i < n; i++) total += (w ? w2a(v[i], -1, NULL, 0) : strlen(v[i])) + 1;
    o = line = malloc(total);
    for (size_t i = 0; i < n; i++) { // CRT của Windows chỉ nối bằng dấu cách, không thêm dấu nháy
        if (i) *o++ = ' ';
        if (w) o += w2a(v[i], -1, o, total - (size_t)(o - line)); else { strcpy(o, v[i]); o += strlen(o); }
    }
    *o = 0;
    u16 *env = NULL;
    if (e) {
        size_t m = 2, at = 0;
        for (size_t i = 0; e[i]; i++) m += (w ? wlen(e[i]) : a2w(e[i], -1, NULL, 0)) + 1;
        env = malloc(m * 2);
        for (size_t i = 0; e[i]; i++) { size_t q = w ? wlen(e[i]) : a2w(e[i], -1, NULL, 0); if (w) memcpy(env + at, e[i], q * 2 + 2); else a2w(e[i], -1, env + at, q + 1); at += q + 1; }
        if (!at) env[at++] = 0;
        env[at] = 0;
    }
    u64 r = NEG, p = 0;
    if (find_program(app, path, found)) p = run_child(c, found, line, env, NULL, mode == 4 ? 8 : 0); else ERR = W_ENOENT;
    free(app); free(line); free(env);
    if (!p) return NEG;
    switch (mode) {
    case 0: r = (u64)(i64)(i32)crt_wait_child(c, p); break;
    case 2: process_exit(crt_wait_child(c, p)); // _exec: Windows thoát ngay; ở đây đợi con xong để người gọi ngoài cùng nhận đúng mã thoát
    case 4: K32("CloseHandle", p); r = 0; break;
    default: r = p;
    }
    return r;
}
#define KID(x, l, p, e) FN(_spawn##x) { return spawn_api(c, I32(0), false, 1, l, p, e); } FN(_wspawn##x) { return spawn_api(c, I32(0), true, 1, l, p, e); } \
    FN(_exec##x) { return spawn_api(c, 2, false, 0, l, p, e); } FN(_wexec##x) { return spawn_api(c, 2, true, 0, l, p, e); }
KID(l, true, false, false) KID(le, true, false, true) KID(lp, true, true, false) KID(lpe, true, true, true) KID(v, false, false, false) KID(ve, false, false, true) KID(vp, false, true, false) KID(vpe, false, true, true)
FN(_cwait) { // (int *mã thoát, handle, tham số cũ)
    u64 h = arg(c, 1); u32 code = 0;
    if ((u32)K32("WaitForSingleObject", h, 0xffffffff) == 0xffffffff || !(u32)K32("GetExitCodeProcess", h, (u64)&code)) { crt_fail_win(get_err(c)); ERR = 10; if (arg(c, 0)) *P(u32, 0) = ~0u; return NEG; }
    K32("CloseHandle", h);
    if (arg(c, 0)) *P(u32, 0) = code;
    return h;
}
// Chạy một dòng lệnh kiểu cmd /c. Lệnh đơn gọi một EXE thì chạy thẳng, hiểu 2>&1, > NUL, 2> NUL; còn lại giao cho cmd.exe.
u64 crt_run_line(Cpu *c, const char *line, const u64 *std);
u64 crt_run_line(Cpu *c, const char *line, const u64 *std) {
    char app[PMAX], name[PMAX];
    u64 h[3], nul = 0, p = 0; for (int k = 0; k < 3; k++) h[k] = std ? std[k] : std_handle(k);
    char *l = strdup(line), *s = l + strspn(l, " \t"), *cut = NULL; bool q = false, plain = true;
    for (char *t = s; *t; t++) {
        if (*t == '"') q = !q;
        if (*t == '%') plain = false;                          // biến môi trường của cmd
        if (q || !strchr("|<>&^", *t)) continue;
        int fd = 1; char *from = t;
        if (*t != '>' || t[1] == '>') { plain = false; break; }
        if (t > s + 1 && (t[-1] == '1' || t[-1] == '2') && t[-2] == ' ') { fd = t[-1] - '0'; from = t - 1; }
        if (!cut) cut = from;
        t++;
        if (t[0] == '&' && (t[1] == '1' || t[1] == '2')) { h[fd] = h[t[1] - '0']; t++; continue; }
        t += strspn(t, " \t");
        if (strncasecmp(t, "nul", 3) || (t[3] && t[3] != ' ')) { plain = false; break; }
        if (!nul) nul = handle_from_fd(open("/dev/null", O_RDWR | O_CLOEXEC), 0xc0000000, true);
        h[fd] = nul; t += 2;
    }
    if (plain) {
        if (cut) *cut = 0;
        size_t n = strlen(s); while (n && strchr(" \t\r\n", s[n - 1])) s[--n] = 0;
        q = *s == '"';
        snprintf(name, sizeof name, "%.*s", (int)(q ? strcspn(s + 1, "\"") : strcspn(s, " \t")), s + q);
        if (*name && find_program(name, true, app) && (n = strlen(app)) > 4 && !strcasecmp(app + n - 4, ".exe")) p = run_child(c, app, s, NULL, h, 0);
    }
    if (!p) {
        const char *shell = crt_env("ComSpec"); size_t n = strlen(line) + 16; char *full = malloc(n);
        snprintf(full, n, "cmd.exe /c %s", line);
        p = run_child(c, shell ? shell : "C:\\Windows\\System32\\cmd.exe", full, NULL, std, 0);
        free(full);
        if (!p) ERR = W_ENOENT;
    }
    if (nul) K32("CloseHandle", nul);
    free(l);
    return p;
}

// ======================== lớp exception của C++ và RTTI ========================
// msvcrt cũ xuất exception, bad_cast, bad_typeid, __non_rtti_object. Bố cục: { bảng hàm, const char *what, int do_free }.
typedef struct { u64 vt; const char *what; i32 dofree, pad; } Exc;
static u64 vt_exc[4][3]; // mỗi lớp: [0] chỗ của RTTI (không có), [1] hàm hủy, [2] what
enum { E_EXC, E_CAST, E_TYPEID, E_NONRTTI };
static u64 exc_make(Cpu *c, int kind, const char *s, bool copy) { Exc *e = P(Exc, 0); e->vt = (u64)&vt_exc[kind][1]; e->dofree = copy && s; e->what = copy && s ? strdup(s) : s; return (u64)e; }
static void exc_done(Exc *e) { if (e->dofree) any_free((void *)e->what); e->what = NULL; e->dofree = 0; }
static u64 exc_copy(Cpu *c, int kind) { const Exc *s = P(Exc, 1); return exc_make(c, kind, s->what, s->dofree != 0); }
static u64 exc_assign(Cpu *c) { Exc *d = P(Exc, 0); const Exc *s = P(Exc, 1); if (d != s) { exc_done(d); d->dofree = s->dofree && s->what; d->what = d->dofree ? strdup(s->what) : s->what; } return (u64)d; }
FN(exc_dtor) { exc_done(P(Exc, 0)); return 0; }
FN(exc_delete) { // hàm hủy trong bảng: cờ 1 là trả bộ nhớ, cờ 2 là cả mảng
    Exc *e = P(Exc, 0); u32 f = U32(1);
    if (f & 2) { u64 *n = (u64 *)e - 1; for (u64 k = *n; k-- > 0;) exc_done(e + k); if (f & 1) any_free(n); return (u64)n; }
    exc_done(e); if (f & 1) any_free(e);
    return (u64)e;
}
FN(exc_what) { const Exc *e = P(Exc, 0); return (u64)(e->what ? e->what : "Unknown exception"); }
FN(exc_set) { return exc_assign(c); }
FN(exc_new) { return exc_make(c, E_EXC, NULL, false); }
FN(exc_new_s) { return exc_make(c, E_EXC, *P(const char *, 1), true); }
FN(exc_new_static) { return exc_make(c, E_EXC, *P(const char *, 1), false); }
FN(exc_new_copy) { return exc_copy(c, E_EXC); }
#define EXC(n, kind, text) FN(n##_s) { return exc_make(c, kind, P(const char, 1), true); } FN(n##_p) { return exc_make(c, kind, *P(const char *, 1), true); } \
    FN(n##_copy) { return exc_copy(c, kind); } FN(n##_def) { return exc_make(c, kind, text, true); }
EXC(cast, E_CAST, "bad cast") EXC(typeid, E_TYPEID, "bad typeid") EXC(nonrtti, E_NONRTTI, "bad typeid")

// Mô tả kiểu trong tệp PE x64: mọi địa chỉ là số 32 bit tính từ gốc module; bản thân COL chứa địa chỉ của chính nó nên suy ra được gốc
typedef struct { u32 sig, offset, cd; i32 type, tree, self; } Col;
typedef struct { u32 sig, attr, n; i32 list; } Tree;
typedef struct { i32 type; u32 inner; i32 mdisp, pdisp, vdisp; u32 attr; i32 tree; } Base;
typedef struct { u64 vt; const char *name; char raw[24]; } TypeDesc;
static const Col *col_of(const void *obj) { return (*(const Col *const *const *)obj)[-1]; }
static u64 col_base(const Col *k) { if (k->sig) return (u64)k - (u64)(i64)k->self; Module *m = module_at((u64)k); return m ? m->base : 0; }
static u8 *whole_object(void *obj, const Col *k) { return (u8 *)obj - k->offset - (k->cd ? *(i32 *)((u8 *)obj - k->cd) : 0); }

// Ném std::bad_cast hay std::bad_typeid từ C. Bảng mô tả dựng lúc chạy, địa chỉ tính từ đầu khối.
static _Noreturn void throw_std(Cpu *c, bool cast, const char *text) {
    typedef struct { u32 attr; i32 unwind, compat, list; } Info;
    typedef struct { u32 props; i32 type, disp[3], size, copy; } Kind;
    typedef struct { TypeDesc t[2]; Info info; i32 n, at[2]; Kind k[2]; Exc obj; } Blob;
    static Blob blob[2][2]; // [kiểu tên có std hay không][lớp]
    Blob *b = &blob[crt_ucrt][cast];
#define RVA(p) (i32)((u64)(p) - (u64)b)
    const char *ns = crt_ucrt ? "std@@" : "@";
    snprintf(b->t[0].raw, 24, ".?AV%s@%s", cast ? "bad_cast" : "bad_typeid", ns); snprintf(b->t[1].raw, 24, ".?AVexception@%s", ns);
    b->info.list = RVA(&b->n); b->n = 2;
    for (int i = 0; i < 2; i++) { b->k[i] = (Kind){ 0, RVA(&b->t[i]), { 0, -1, 0 }, sizeof(Exc), 0 }; b->at[i] = RVA(&b->k[i]); }
    Exc *e = malloc(sizeof *e); *e = (Exc){ (u64)&vt_exc[cast ? E_CAST : E_TYPEID][1], text, 0, 0 };
    u64 info[4] = { 0x19930520, (u64)e, RVA(&b->info) + (u64)b, (u64)b };
#undef RVA
    K32("RaiseException", 0xe06d7363, 1, 4, (u64)info);
    do_abort(c);
}
FN(__RTCastToVoid) { void *o = P(void, 0); return o ? (u64)whole_object(o, col_of(o)) : 0; }
FN(__RTtypeid) {
    void *o = P(void, 0);
    if (!o) throw_std(c, false, "Attempted a typeid of nullptr pointer!");
    const Col *k = col_of(o);
    return col_base(k) + (u32)k->type;
}
static bool same_type(u64 a, u64 b) { return a == b || !strcmp(((TypeDesc *)a)->raw, ((TypeDesc *)b)->raw); }
static u8 *base_at(u8 *whole, const Base *b) { u8 *p = whole + b->mdisp; if (b->pdisp >= 0) { p += b->pdisp; p += *(i32 *)(*(u8 **)(whole + b->pdisp) + b->vdisp); } return p; }
FN(__RTDynamicCast) { // (đối tượng, chỗ của bảng hàm trong kiểu nguồn, kiểu nguồn, kiểu đích, có phải tham chiếu)
    u8 *o = P(u8, 0), *r = NULL; u64 from = arg(c, 2), to = arg(c, 3);
    if (!o) return 0;
    const Col *k = col_of(o); u64 base = col_base(k);
    u8 *whole = whole_object(o, k), *src = o - I32(1);
    const Tree *t = (const Tree *)(base + (u32)k->tree); const i32 *list = (const i32 *)(base + (u32)t->list);
#define AT(i) ((const Base *)(base + (u32)list[i]))
    enum { HIDDEN = 1, AMBIGUOUS = 2, PRIVATE = 4 };
    int hits = 0; bool src_public = false; u8 *only = NULL;
    for (u32 i = 0; i < t->n; i++) { // đi xuống: một đích chứa đúng phần nguồn này, qua đường công khai
        const Base *b = AT(i);
        if (same_type(base + (u32)b->type, from) && !(b->attr & (HIDDEN | PRIVATE)) && base_at(whole, b) == src) src_public = true;
        if (!same_type(base + (u32)b->type, to)) continue;
        for (u32 j = i; j <= i + b->inner && j < t->n; j++) {
            const Base *s = AT(j);
            if (!same_type(base + (u32)s->type, from) || base_at(whole, s) != src || (j != i && s->attr & PRIVATE && !(b->attr & PRIVATE))) continue;
            u8 *p = base_at(whole, b);
            if (p != r) { r = p; hits++; }
            break;
        }
    }
    if (hits != 1) {
        r = NULL;
        if (!hits && src_public) { // đi ngang: đích phải là phần duy nhất và công khai của cả đối tượng
            int n = 0;
            for (u32 i = 0; i < t->n; i++) { const Base *b = AT(i); if (!same_type(base + (u32)b->type, to)) continue; u8 *p = base_at(whole, b); if (b->attr & (HIDDEN | PRIVATE | AMBIGUOUS)) { n = 2; break; } if (p != only) { only = p; n++; } }
            if (n == 1) r = only;
        }
    }
#undef AT
    if (!r && U32(4)) throw_std(c, true, "Bad dynamic_cast!");
    return (u64)r;
}
// Hàm đổi ngoại lệ hệ thống thành ngoại lệ C++, giữ theo luồng. nt_seh.c hỏi qua crt_se_translator() khi tìm khối catch.
static __thread u64 se_translator;
u64 crt_se_translator(void);
u64 crt_se_translator(void) { return se_translator; }
FN(_set_se_translator) { return swap64(&se_translator, arg(c, 0)); }

static void exc_start(void) { // bảng hàm chứa địa chỉ mà mã Windows gọi được, chỉ có sau khi pe.c đã sẵn sàng
    for (int k = 0; k < 4; k++) { vt_exc[k][1] = api_address("crt", "??_Gexception@@UEAAPEAXI@Z"); vt_exc[k][2] = api_address("crt", "?what@exception@@UEBAPEBDXZ"); }
}
static int var_fileinfo = -1; static u32 var_collate_cp, var_lc_handle[6];
static i32 var_setlc_active;
FN(___setlc_active_func) { return (u64)var_setlc_active; }
FN(___unguarded_readlc_active_add_func) { static i32 n; return (u64)&n; }

#define ZXL(n) X(n) X(n##f) A(n##l, n)
#define KIDS(x) X(_spawn##x) X(_wspawn##x) X(_exec##x) X(_wexec##x)
#define CRT_EXT \
    ZXL(cacos) ZXL(cacosh) ZXL(casin) ZXL(casinh) ZXL(catan) ZXL(catanh) ZXL(ccos) ZXL(ccosh) ZXL(cexp) ZXL(clog) ZXL(conj) ZXL(cproj) ZXL(csin) ZXL(csinh) ZXL(csqrt) ZXL(ctan) ZXL(ctanh) \
    ZXL(cabs) ZXL(carg) ZXL(cimag) ZXL(creal) ZXL(cpow) ZXL(clog10) ZXL(norm) X(_Cbuild) X(_FCbuild) A(_LCbuild, _Cbuild) X(_Cmulcc) X(_FCmulcc) A(_LCmulcc, _Cmulcc) X(_Cmulcr) X(_FCmulcr) A(_LCmulcr, _Cmulcr) \
    X(_dexp) X(_fdexp) A(_ldexp, _dexp) X(_dlog) X(_fdlog) A(_ldlog, _dlog) X(_dsin) X(_fdsin) A(_ldsin, _dsin) X(_dpoly) X(_fdpoly) A(_ldpoly, _dpoly) X(_dscale) X(_fdscale) A(_ldscale, _dscale) \
    X(_dunscale) X(_fdunscale) A(_ldunscale, _dunscale) X(_d_int) X(_fd_int) A(_ld_int, _d_int) X(_dnorm) X(_fdnorm) X(_fpieee_flt) \
    X(_getdiskfree) X(_loaddll) X(_unloaddll) X(_getdllprocaddr) X(_setsystime) X(__crtLCMapStringA) X(__crtLCMapStringW) X(__crtCompareStringA) X(__crtCompareStringW) X(__crtGetStringTypeW) X(__crtGetLocaleInfoW) \
    A(_get_sbh_threshold, zero) A(_set_sbh_threshold, zero) A(_heapadd, minus1) A(_heapused, zero) X(___setlc_active_func) X(___unguarded_readlc_active_add_func) \
    D(_fileinfo, &var_fileinfo) D(__lc_collate_cp, &var_collate_cp) D(__lc_handle, var_lc_handle) D(__setlc_active, &var_setlc_active) D(__unguarded_readlc_active, &var_setlc_active) \
    X(_mbccpy_s) A(_mbccpy_s_l, _mbccpy_s) X(_mbsspnp) A(_mbsspnp_l, _mbsspnp) A(_mbccpy_l, _mbccpy) \
    KIDS(l) KIDS(le) KIDS(lp) KIDS(lpe) KIDS(v) KIDS(ve) KIDS(vp) KIDS(vpe) X(_cwait) X(_set_se_translator) A(?_set_se_translator@@YAP6AXIPEAU_EXCEPTION_POINTERS@@@ZP6AXI0@Z@Z, _set_se_translator) D(__dcrt_initial_narrow_environment, &var_initenv) \
    A(??0exception@@QEAA@XZ, exc_new) A(??0exception@@QEAA@AEBQEBD@Z, exc_new_s) A(??0exception@@QEAA@AEBQEBDH@Z, exc_new_static) A(??0exception@@QEAA@AEBV0@@Z, exc_new_copy) \
    A(??1exception@@UEAA@XZ, exc_dtor) A(??4exception@@QEAAAEAV0@AEBV0@@Z, exc_set) A(?what@exception@@UEBAPEBDXZ, exc_what) A(??_Gexception@@UEAAPEAXI@Z, exc_delete) A(??_Eexception@@UEAAPEAXI@Z, exc_delete) \
    A(??0bad_cast@@QEAA@PEBD@Z, cast_s) A(??0bad_cast@@QEAA@AEBQEBD@Z, cast_p) A(??0bad_cast@@AEAA@PEBQEBD@Z, cast_p) A(??0bad_cast@@QEAA@AEBV0@@Z, cast_copy) A(??_Fbad_cast@@QEAAXXZ, cast_def) \
    A(??1bad_cast@@UEAA@XZ, exc_dtor) A(??4bad_cast@@QEAAAEAV0@AEBV0@@Z, exc_set) \
    A(??0bad_typeid@@QEAA@PEBD@Z, typeid_s) A(??0bad_typeid@@QEAA@AEBV0@@Z, typeid_copy) A(??_Fbad_typeid@@QEAAXXZ, typeid_def) A(??0bad_typeid@@QEAA@AEBQEBD@Z, typeid_p) A(??0__non_rtti_object@@QEAA@AEBQEBD@Z, nonrtti_p) A(??_F__non_rtti_object@@QEAAXXZ, nonrtti_def) A(??1bad_typeid@@UEAA@XZ, exc_dtor) A(??4bad_typeid@@QEAAAEAV0@AEBV0@@Z, exc_set) \
    A(??0__non_rtti_object@@QEAA@PEBD@Z, nonrtti_s) A(??0__non_rtti_object@@QEAA@AEBV0@@Z, nonrtti_copy) A(??1__non_rtti_object@@UEAA@XZ, exc_dtor) A(??4__non_rtti_object@@QEAAAEAV0@AEBV0@@Z, exc_set) \
    D(??_7exception@@6B@, &vt_exc[E_EXC][1]) D(??_7bad_cast@@6B@, &vt_exc[E_CAST][1]) D(??_7bad_typeid@@6B@, &vt_exc[E_TYPEID][1]) D(??_7__non_rtti_object@@6B@, &vt_exc[E_NONRTTI][1]) \
    A(?_query_new_handler@@YAP6AH_K@ZXZ, _query_new_handler) A(?_set_new_handler@@YAP6AH_K@ZP6AH0@Z@Z, _set_new_handler) A(?_query_new_mode@@YAHXZ, _query_new_mode) A(?_set_new_mode@@YAHH@Z, _set_new_mode) \
    A(?set_new_handler@@YAP6AXXZP6AXXZ@Z, zero) A(?set_unexpected@@YAP6AXXZP6AXXZ@Z, zero) A(?unexpected@@YAXXZ, terminate)
// Bản _l thêm locale ở cuối, bản của bảng mã Nhật không có gì để làm, và tên khác của hàm toán
#define CRT_EXT_L \
    A(__CppXcptFilter, _seh_filter_dll) A(__conio_common_vcprintf_p, __conio_common_vcprintf) A(__conio_common_vcwprintf_p, __conio_common_vcwprintf) A(__libm_sse2_acos, acos) A(__libm_sse2_acosf, acosf) A(__libm_sse2_asin, asin) \
    A(__libm_sse2_asinf, asinf) A(__libm_sse2_atan, atan) A(__libm_sse2_atan2, atan2) A(__libm_sse2_atanf, atanf) A(__libm_sse2_cos, cos) A(__libm_sse2_cosf, cosf) A(__libm_sse2_exp, exp) A(__libm_sse2_expf, expf) \
    A(__libm_sse2_log, log) A(__libm_sse2_log10, log10) A(__libm_sse2_log10f, log10f) A(__libm_sse2_logf, logf) A(__libm_sse2_pow, pow) A(__libm_sse2_powf, powf) A(__libm_sse2_sin, sin) A(__libm_sse2_sinf, sinf) \
    A(__libm_sse2_tan, tan) A(__libm_sse2_tanf, tanf) A(_cprintf_p, _cprintf) A(_cprintf_p_l, _cprintf_l) A(_cprintf_s_l, _cprintf_l) A(_cwprintf_p, _cwprintf) A(_cwprintf_p_l, _cwprintf_l) A(_cwprintf_s, _cwprintf) \
    A(_cwprintf_s_l, _cwprintf_l) A(_fprintf_p_l, _fprintf_l) A(_fwprintf_p_l, _fwprintf_l) A(_ismbbalnum, isalnum) A(_ismbbalnum_l, isalnum) A(_ismbbalpha, isalpha) A(_ismbbalpha_l, isalpha) A(_ismbbblank, isblank) \
    A(_ismbbblank_l, isblank) A(_ismbbgraph, isgraph) A(_ismbbgraph_l, isgraph) A(_ismbbkalnum, zero) A(_ismbbkalnum_l, zero) A(_ismbbkana, zero) A(_ismbbkana_l, zero) A(_ismbbkprint, zero) A(_ismbbkprint_l, zero) \
    A(_ismbbkpunct, zero) A(_ismbbkpunct_l, zero) A(_ismbbprint, isprint) A(_ismbbprint_l, isprint) A(_ismbbpunct, ispunct) A(_ismbbpunct_l, ispunct) A(_ismbcalnum_l, isalnum) A(_ismbcalpha_l, isalpha) A(_ismbcblank, isblank) \
    A(_ismbcblank_l, isblank) A(_ismbcdigit_l, isdigit) A(_ismbcgraph_l, isgraph) A(_ismbchira, zero) A(_ismbchira_l, zero) A(_ismbckata, zero) A(_ismbckata_l, zero) A(_ismbcl0, zero) A(_ismbcl0_l, zero) A(_ismbcl1, zero) \
    A(_ismbcl1_l, zero) A(_ismbcl2, zero) A(_ismbcl2_l, zero) A(_ismbclegal_l, one) A(_ismbclower_l, islower) A(_ismbcprint_l, isprint) A(_ismbcpunct_l, ispunct) A(_ismbcspace_l, isspace) A(_ismbcsymbol, zero) \
    A(_ismbcsymbol_l, zero) A(_ismbcupper_l, isupper) A(_ismbslead_l, zero) A(_ismbstrail_l, zero) A(_libm_sse2_acos_precise, acos) A(_libm_sse2_asin_precise, asin) A(_libm_sse2_atan_precise, atan) A(_libm_sse2_cos_precise, cos) \
    A(_libm_sse2_exp_precise, exp) A(_libm_sse2_log10_precise, log10) A(_libm_sse2_log_precise, log) A(_libm_sse2_pow_precise, pow) A(_libm_sse2_sin_precise, sin) A(_libm_sse2_sqrt_precise, sqrt) A(_libm_sse2_tan_precise, tan) \
    A(_mbbtombc_l, same) A(_mbbtype_l, zero) A(_mbcjistojms, zero) A(_mbcjistojms_l, zero) A(_mbcjmstojis, zero) A(_mbcjmstojis_l, zero) A(_mbclen_l, one) A(_mbctohira, same) A(_mbctohira_l, same) A(_mbctokata, same) \
    A(_mbctokata_l, same) A(_mbctolower_l, tolower) A(_mbctombb_l, same) A(_mbctoupper_l, toupper) A(_mbsbtype_l, zero) A(_mbscat_s_l, strcat_s) A(_mbschr_l, strchr) A(_mbscmp_l, strcmp) A(_mbscoll_l, strcmp) \
    A(_mbscpy_s_l, strcpy_s) A(_mbscspn_l, strcspn) A(_mbsdec_l, _mbsdec) A(_mbsicmp_l, _stricmp) A(_mbsicoll_l, _stricmp) A(_mbsinc_l, _mbsinc) A(_mbslen_l, strlen) A(_mbslwr_l, _strlwr) A(_mbslwr_s_l, _strlwr_s) \
    A(_mbsnbcat_l, strncat) A(_mbsnbcat_s_l, strncat_s) A(_mbsnbcmp_l, strncmp) A(_mbsnbcnt_l, strnlen) A(_mbsnbcoll_l, strncmp) A(_mbsnbcpy_l, strncpy) A(_mbsnbcpy_s_l, strncpy_s) A(_mbsnbicmp_l, _strnicmp) \
    A(_mbsnbicoll_l, _strnicmp) A(_mbsnbset_l, _strnset) A(_mbsnbset_s_l, _strnset_s) A(_mbsncat_l, strncat) A(_mbsncat_s_l, strncat_s) A(_mbsnccnt_l, strnlen) A(_mbsncmp_l, strncmp) A(_mbsncoll_l, strncmp) A(_mbsncpy_l, strncpy) \
    A(_mbsncpy_s_l, strncpy_s) A(_mbsnextc_l, _mbsnextc) A(_mbsnicmp_l, _strnicmp) A(_mbsnicoll_l, _strnicmp) A(_mbsninc_l, _mbsninc) A(_mbsnlen_l, strnlen) A(_mbsnset_l, _strnset) A(_mbsnset_s_l, _strnset_s) \
    A(_mbspbrk_l, strpbrk) A(_mbsrchr_l, strrchr) A(_mbsrev_l, _strrev) A(_mbsset_l, _strset) A(_mbsset_s_l, _strset_s) A(_mbsspn_l, strspn) A(_mbsstr_l, strstr) A(_mbstok_l, strtok) A(_mbstok_s_l, strtok_s) A(_mbstrlen_l, strlen) \
    A(_mbstrnlen_l, strnlen) A(_mbsupr_l, _strupr) A(_mbsupr_s_l, _strupr_s) A(_printf_p_l, _printf_l) A(_scprintf_p_l, _scprintf_l) A(_scwprintf_p_l, _scwprintf_l) A(_sprintf_p_l, _sprintf_s_l) A(_swprintf_c_l, _swprintf_l) \
    A(_swprintf_p_l, _swprintf_s_l) A(_vcprintf_p, _vcprintf) A(_vcprintf_p_l, _vcprintf_l) A(_vcprintf_s, _vcprintf) A(_vcprintf_s_l, _vcprintf_l) A(_vcwprintf_p, _vcwprintf) A(_vcwprintf_p_l, _vcwprintf_l) \
    A(_vcwprintf_s, _vcwprintf) A(_vcwprintf_s_l, _vcwprintf_l) A(_vfprintf_p_l, _vfprintf_l) A(_vfwprintf_p_l, _vfwprintf_l) A(_vprintf_p_l, _vprintf_l) A(_vscprintf_p_l, _vscprintf_l) A(_vscwprintf_p_l, _vscwprintf_l) \
    A(_vsprintf_p_l, _vsprintf_s_l) A(_vswprintf_c_l, _vswprintf_l) A(_vswprintf_p_l, _vswprintf_s_l) A(_vwprintf_p_l, _vwprintf_l) A(_wprintf_p_l, _wprintf_l)
