// Thư viện C của Windows (msvcrt, ucrtbase, vcruntime140): khởi động, chuỗi, số, toán, thời gian, setjmp, bộ nhớ.
// stdio nằm ở nt_crt_stdio.c. Tệp này tự #include chính nó hai lần, với CH là char rồi u16, để sinh bản hẹp và bản rộng.
#ifndef CH
#define _GNU_SOURCE
#include "nt_obj.h"
#include "nt_nls.h"
#include "nt_crt_khach.h"
#include <errno.h>
#include <fcntl.h>
#include <malloc.h>
#include <math.h>
#include <signal.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>
#include "nt_winver.h"

// ---- chung với nt_crt_stdio.c ----
int *crt_err(void);
void crt_fail(void);
void crt_fail_win(u32 e);
void crt_invalid(Cpu *c, int e);
bool crt_ucrt;
// Tiến trình có thể nạp cả hai bản: hàm gọi qua msvcrt.dll thì theo nếp cũ, biết nhờ rip còn đứng ở cửa API của DLL đó
extern u64 msvcrt_low, msvcrt_size, ucrt_low, ucrt_size;                  // pe.c
#define UCRT (self->cpu.rip - msvcrt_low < msvcrt_size ? false : crt_ucrt || self->cpu.rip - ucrt_low < ucrt_size)
int crt_fmode, crt_umask, crt_codepage;
size_t crt_narrow(const u16 *s, size_t n, char *out, size_t cap, bool strict);
size_t crt_widen(const char *s, size_t n, u16 *out, size_t cap, bool strict);
int crt_utf8_put(char *o, u32 cp);
const char *crt_env(const char *name);
void crt_stdio_flush(void);
int crt_pause_key(void);
extern char crt_iob[][48];

enum { W_ENOENT = 2, W_E2BIG = 7, W_ENOMEM = 12, W_EACCES = 13, W_EEXIST = 17, W_EINVAL = 22, W_EDOM = 33, W_ERANGE = 34, W_EILSEQ = 42, W_STRUNCATE = 80, PMAX = 4096 };
#define ERR (*crt_err())
#define UNUSED __attribute__((unused))
#define FN_(n) static u64 crt_##n(Cpu *c UNUSED)
#define FN(n) FN_(n)
#define NEG ((u64)-1)
#define MIN(a, b) ((a) < (b) ? (a) : (b))
#define K32(name, ...) ({ static u64 at; u64 v_[] = { __VA_ARGS__ }; if (!at) at = api_address("kernel32", name); at ? guest_call(c, at, sizeof v_ / 8, v_) : 0; })

// ======================== trạng thái theo luồng, errno ========================
// Mỗi luồng Windows là một luồng của máy, nên dùng thẳng TLS của máy: tự có, tự mất
typedef struct {
    int err; u32 doserr, rnd;
    char *tok; u16 *wtok, *mtok;
    i32 tm[9], fpe;
    char time[64], msg[512], cvt[400]; u16 wtime[64], wmsg[512];
    u64 xcpt;
} Tls;
static __thread Tls tls = { .rnd = 1 };
int *crt_err(void) { return &tls.err; }

static int errno_of_host(int e) {
    if (e <= 34 && e != 26 && e != 15) return e;
    switch (e) {
    case EDEADLK: return 36; case ENAMETOOLONG: return 38; case ENOLCK: return 39; case ENOSYS: return 40; case ENOTEMPTY: return 41; case EILSEQ: return 42;
    case EOVERFLOW: return 132; case EADDRINUSE: return 100; case EADDRNOTAVAIL: return 101; case EAFNOSUPPORT: return 102; case EALREADY: return 103;
    case ECONNABORTED: return 106; case ECONNREFUSED: return 107; case ECONNRESET: return 108; case EINPROGRESS: return 112; case ELOOP: return 114;
    case ETIMEDOUT: return 138; case EOPNOTSUPP: return 130; case EDQUOT: return 28; case ETXTBSY: return 13;
    }
    return W_EINVAL;
}
void crt_fail(void) { int e = errno; tls.doserr = errno_to_win(e); tls.err = errno_of_host(e); }
void crt_fail_win(u32 e) {
    tls.doserr = e;
    switch (e) {
    case 2: case 3: case 15: case 18: case 53: case 67: case 123: case 161: case 206: case 267: tls.err = W_ENOENT; break;
    case 4: tls.err = 24; break;
    case 5: case 19: case 32: case 33: case 65: case 82: case 108: case 132: case 158: case 167: tls.err = W_EACCES; break;
    case 6: case 114: case 130: tls.err = 9; break;
    case 7: case 8: case 9: case 14: tls.err = W_ENOMEM; break;
    case 80: case 183: tls.err = W_EEXIST; break;
    case 109: case 232: tls.err = 32; break;
    case 112: tls.err = 28; break;
    case 145: tls.err = 41; break;
    default: tls.err = W_EINVAL;
    }
}
FN(_errno) { return (u64)&tls.err; }
FN(__doserrno) { return (u64)&tls.doserr; }
FN(_get_errno) { if (!arg(c, 0)) return W_EINVAL; *P(int, 0) = tls.err; return 0; }
FN(_set_errno) { tls.err = I32(0); return 0; }
FN(_get_doserrno) { if (!arg(c, 0)) return W_EINVAL; *P(u32, 0) = tls.doserr; return 0; }
FN(_set_doserrno) { tls.doserr = U32(0); return 0; }

// ucrt thật dừng hẳn chương trình khi không có handler. Mặc định ở đây chỉ trả lỗi, vì game lỏng lẻo hay vấp; VG_CRT_STRICT=1 thì làm đúng như ucrt.
static u64 bad_param_fns[2]; static __thread u64 bad_param_tlss[2]; // msvcrt và ucrt mỗi bên một handler riêng
#define bad_param_fn bad_param_fns[UCRT]
#define bad_param_tls bad_param_tlss[UCRT]
void crt_invalid(Cpu *c, int e) {
    u64 fn = bad_param_tls ? bad_param_tls : bad_param_fn;
    ERR = e;
    log_api("crt: tham số sai, errno %d", e);
    if (fn) { u64 a[5] = { 0 }; guest_call(c, fn, 5, a); return; }
    static int strict = -1;
    if (strict < 0) { const char *s = getenv("VG_CRT_STRICT"); strict = s && *s && *s != '0'; }
    if (strict && UCRT) { fprintf(stderr, "vigil: tham số sai trong hàm của ucrt, errno %d, gọi từ %#llx\n", e, (unsigned long long)*(u64 *)c->r[RSP]); process_exit(0xc0000409); }
}
static u64 swap64(u64 *p, u64 v) { u64 old = *p; *p = v; return old; }
FN(_set_invalid_parameter_handler) { return swap64(&bad_param_fn, arg(c, 0)); }
FN(_get_invalid_parameter_handler) { return bad_param_fn; }
FN(_set_thread_local_invalid_parameter_handler) { return swap64(&bad_param_tls, arg(c, 0)); }
FN(_get_thread_local_invalid_parameter_handler) { return bad_param_tls; }
FN(_invalid_parameter_noinfo) { crt_invalid(c, W_EINVAL); return 0; }

static const char *const err_text[] = {
    "No error", "Operation not permitted", "No such file or directory", "No such process", "Interrupted function call", "Input/output error", "No such device or address",
    "Arg list too long", "Exec format error", "Bad file descriptor", "No child processes", "Resource temporarily unavailable", "Not enough space", "Permission denied", "Bad address",
    "Unknown error", "Resource device", "File exists", "Improper link", "No such device", "Not a directory", "Is a directory", "Invalid argument", "Too many open files in system",
    "Too many open files", "Inappropriate I/O control operation", "Unknown error", "File too large", "No space left on device", "Invalid seek", "Read-only file system", "Too many links",
    "Broken pipe", "Domain error", "Result too large", "Unknown error", "Resource deadlock avoided", "Unknown error", "Filename too long", "No locks available",
    "Function not implemented", "Directory not empty", "Illegal byte sequence", "Unknown error"
};
static const char *const err_net[] = { // 100 trở đi, chỉ ucrt có
    "address in use", "address not available", "address family not supported", "connection already in progress", "bad message", "operation canceled", "connection aborted", "connection refused",
    "connection reset", "destination address required", "host unreachable", "identifier removed", "operation in progress", "already connected", "too many symbolic link levels", "message size",
    "network down", "network reset", "network unreachable", "no buffer space", "no message available", "no link", "no message", "no protocol option", "no stream resources", "not a stream",
    "not connected", "state not recoverable", "not a socket", "not supported", "operation not supported", "Unknown error", "value too large", "owner dead", "protocol error",
    "protocol not supported", "wrong protocol type", "stream timeout", "timed out", "text file busy", "operation would block"
};
static const char *err_str(int e) {
    if (e >= 0 && e <= 43) return err_text[e];
    if (UCRT && e >= 100 && e <= 140) return err_net[e - 100];
    return "Unknown error";
}
static const char *err_msg(const char *pre) { // "tiền tố: lỗi\n"
    if (pre && *pre) snprintf(tls.msg, sizeof tls.msg, "%.400s: %s\n", pre, err_str(tls.err)); else snprintf(tls.msg, sizeof tls.msg, "%s\n", err_str(tls.err));
    return tls.msg;
}
static u16 *wide_msg(const char *s) { a2w(s, -1, tls.wmsg, 512); return tls.wmsg; }
FN(strerror) { strcpy(tls.msg, err_str(I32(0))); return (u64)tls.msg; }
FN(_wcserror) { return (u64)wide_msg(err_str(I32(0))); }
FN(_strerror) { const char *p = P(char, 0); return (u64)(p ? err_msg(p) : err_str(tls.err)); }
FN(__wcserror) { char p[512] = ""; if (arg(c, 0)) w2a(P(u16, 0), -1, p, sizeof p); return (u64)wide_msg(err_msg(p)); }
static u64 err_copy(void *out, size_t cap, const char *s, bool w) {
    if (!out || !cap) return W_EINVAL;
    if (w) a2w(s, -1, out, cap); else { size_t n = strnlen(s, cap - 1); memcpy(out, s, n); ((char *)out)[n] = 0; }
    return 0;
}
FN(strerror_s) { return err_copy(P(void, 0), arg(c, 1), err_str(I32(2)), false); }
FN(_wcserror_s) { return err_copy(P(void, 0), arg(c, 1), err_str(I32(2)), true); }
static void to_stderr(const char *s) { crt_stdio_flush(); if (write(2, s, strlen(s)) < 0) return; }
FN(_strerror_s) { char t[512]; const char *p = P(char, 2); if (p) snprintf(t, sizeof t, "%s", err_msg(p)); return err_copy(P(void, 0), arg(c, 1), p ? t : err_str(tls.err), false); }
FN(__wcserror_s) { char p[512] = ""; if (arg(c, 2)) w2a(P(u16, 2), -1, p, sizeof p); return err_copy(P(void, 0), arg(c, 1), err_msg(p), true); }
FN(perror) { to_stderr(err_msg(P(char, 0))); return 0; }
FN(_wperror) { char p[512] = ""; if (arg(c, 0)) w2a(P(u16, 0), -1, p, sizeof p); to_stderr(err_msg(p)); return 0; }

// ======================== môi trường và tham số dòng lệnh ========================
// CRT giữ bản chép riêng, lấy từ kernel32 lúc khởi động; _putenv sửa cả hai bên
static pthread_mutex_t env_mu = PTHREAD_MUTEX_INITIALIZER;
static char **env_a; static u16 **env_w; static int env_n, env_cap;
static char **var_initenv; static u16 **var_winitenv;
static int var_argc; static char **var_argv; static u16 **var_wargv;
static char *var_acmdln; static u16 *var_wcmdln; static char *var_pgm; static u16 *var_wpgm;
static bool started;

static char *dup_a(const u16 *s) { size_t n = w2a(s, -1, NULL, 0); char *r = malloc(n + 1); w2a(s, -1, r, n + 1); return r; }
static u16 *dup_w(const char *s) { size_t n = a2w(s, -1, NULL, 0); u16 *r = malloc((n + 1) * 2); a2w(s, -1, r, n + 1); return r; }
static void env_room(int need) {
    if (need < env_cap) return;
    int cap = need * 2 + 32;
    // Không giải phóng mảng cũ: chương trình có thể đang giữ _environ
    char **a = calloc((size_t)cap, 8); u16 **w = calloc((size_t)cap, 8);
    if (env_n) { memcpy(a, env_a, (size_t)env_n * 8); memcpy(w, env_w, (size_t)env_n * 8); }
    env_a = a; env_w = w; env_cap = cap;
}
static void khach_start(Cpu *c);
static void crt_start(Cpu *c) {
    if (started) return;
    started = true;
    khach_start(c);
    u16 *block = (u16 *)K32("GetEnvironmentStringsW", 0);
    env_room(1);
    if (block) {
        for (u16 *p = block; *p; p += wlen(p) + 1) {
            if (*p == '=') continue; // biến ẩn kiểu "=C:"
            env_room(env_n + 1);
            env_a[env_n] = dup_a(p); env_w[env_n] = dup_w(env_a[env_n]); env_n++;
        }
        K32("FreeEnvironmentStringsW", (u64)block);
    }
    var_initenv = env_a; var_winitenv = env_w;
    var_argc = g_argc; var_argv = g_argv;
    var_wargv = calloc((size_t)g_argc + 1, 8);
    for (int i = 0; i < g_argc; i++) var_wargv[i] = dup_w(g_argv[i]);
    var_acmdln = cmdline_utf8 ? cmdline_utf8 : (char *)"";
    var_wcmdln = dup_w(var_acmdln);
    var_pgm = g_argc ? g_argv[0] : (char *)"";
    var_wpgm = dup_w(var_pgm);
}
static int env_find(const char *name, size_t n) {
    for (int i = 0; i < env_n; i++) if (!strncasecmp(env_a[i], name, n) && env_a[i][n] == '=') return i;
    return -1;
}
static const char *env_get(const char *name) {
    pthread_mutex_lock(&env_mu);
    int i = *name ? env_find(name, strlen(name)) : -1;
    const char *r = i < 0 ? NULL : env_a[i] + strlen(name) + 1;
    pthread_mutex_unlock(&env_mu);
    return r;
}
const char *crt_env(const char *name) { if (self) crt_start(&self->cpu); return env_get(name); }
static u64 crt_setenv(Cpu *c, const char *name, size_t n, const char *val) { // val rỗng: xóa
    crt_start(c);
    if (!n || memchr(name, '=', n)) { crt_invalid(c, W_EINVAL); return NEG; }
    char *line = malloc(n + strlen(val) + 2);
    memcpy(line, name, n); line[n] = '='; strcpy(line + n + 1, val);
    pthread_mutex_lock(&env_mu);
    int i = env_find(name, n);
    if (*val) {
        if (i < 0) { env_room(env_n + 1); i = env_n++; }
        env_a[i] = line; env_w[i] = dup_w(line);
    } else if (i >= 0) {
        for (; i < env_n; i++) { env_a[i] = env_a[i + 1]; env_w[i] = env_w[i + 1]; }
        env_n--;
    }
    pthread_mutex_unlock(&env_mu);
    u16 *wl = dup_w(line);
    size_t eq = 0; while (wl[eq] != '=') eq++;
    wl[eq] = 0;
    K32("SetEnvironmentVariableW", (u64)wl, *val ? (u64)(wl + eq + 1) : 0);
    free(wl);
    if (!*val) free(line);
    return 0;
}
FN(_getdrives) { return K32("GetLogicalDrives", 0); }
FN(_putenv) { char *s = P(char, 0), *e = s ? strchr(s, '=') : NULL; if (!e) { crt_invalid(c, W_EINVAL); return NEG; } return crt_setenv(c, s, (size_t)(e - s), e + 1); }
FN(_wputenv) { if (!arg(c, 0)) return NEG; char *s = dup_a(P(u16, 0)), *e = strchr(s, '='); u64 r = e ? crt_setenv(c, s, (size_t)(e - s), e + 1) : NEG; free(s); return r; }
FN(_putenv_s) { char *n = P(char, 0), *v = P(char, 1); if (!n || !v) return W_EINVAL; return crt_setenv(c, n, strlen(n), v) ? W_EINVAL : 0; }
FN(_wputenv_s) { if (!arg(c, 0) || !arg(c, 1)) return W_EINVAL; char *n = dup_a(P(u16, 0)), *v = dup_a(P(u16, 1)); u64 r = crt_setenv(c, n, strlen(n), v); free(n); free(v); return r ? W_EINVAL : 0; }
FN(getenv) { const char *n = P(char, 0); if (!n) { crt_invalid(c, W_EINVAL); return 0; } return (u64)crt_env(n); }
static const u16 *wgetenv_(Cpu *c, const u16 *name) {
    crt_start(c);
    char *n = dup_a(name);
    pthread_mutex_lock(&env_mu);
    int i = *n ? env_find(n, strlen(n)) : -1;
    const u16 *r = i < 0 ? NULL : env_w[i] + wlen(name) + 1;
    pthread_mutex_unlock(&env_mu);
    free(n);
    return r;
}
FN(_wgetenv) { const u16 *n = P(u16, 0); if (!n) { crt_invalid(c, W_EINVAL); return 0; } return (u64)wgetenv_(c, n); }
static u64 getenv_s_(Cpu *c, bool w) {
    size_t *need = P(size_t, 0), cap = arg(c, 2); void *out = P(void, 1), *name = P(void, 3);
    if (!need || !name) { crt_invalid(c, W_EINVAL); return W_EINVAL; }
    const void *v = w ? (const void *)wgetenv_(c, name) : (const void *)crt_env(name);
    size_t n = !v ? 0 : (w ? wlen(v) : strlen(v)) + 1;
    *need = n;
    if (out && cap) { if (w) *(u16 *)out = 0; else *(char *)out = 0; }
    if (!n) return 0;
    if (!out || cap < n) return cap ? W_ERANGE : 0;
    memcpy(out, v, n * (w ? 2 : 1));
    return 0;
}
FN(getenv_s) { return getenv_s_(c, false); }
FN(_wgetenv_s) { return getenv_s_(c, true); }
static u64 dupenv_(Cpu *c, bool w) {
    void **out = P(void *, 0); size_t *cnt = P(size_t, 1); void *name = P(void, 2);
    if (!out || !name) { crt_invalid(c, W_EINVAL); return W_EINVAL; }
    const void *v = w ? (const void *)wgetenv_(c, name) : (const void *)crt_env(name);
    size_t n = !v ? 0 : (w ? wlen(v) : strlen(v)) + 1;
    *out = n ? malloc(n * (w ? 2 : 1)) : NULL;
    if (n) memcpy(*out, v, n * (w ? 2 : 1));
    if (cnt) *cnt = n;
    return 0;
}
FN(_dupenv_s) { return dupenv_(c, false); }
FN(_wdupenv_s) { return dupenv_(c, true); }

FN(__getmainargs) {
    int *n = P(int, 0); char ***v = P(char **, 1), ***e = P(char **, 2);
    crt_start(c);
    *n = var_argc; *v = var_argv; *e = env_a;
    return 0;
}
FN(__wgetmainargs) {
    int *n = P(int, 0); u16 ***v = P(u16 **, 1), ***e = P(u16 **, 2);
    crt_start(c);
    *n = var_argc; *v = var_wargv; *e = env_w;
    return 0;
}
FN(_configure_narrow_argv) { crt_ucrt = true; crt_start(c); return 0; }
FN(_get_initial_narrow_environment) { crt_start(c); return (u64)env_a; }
FN(_get_initial_wide_environment) { crt_start(c); return (u64)env_w; }
#define ADDR(name, var) FN(name) { crt_start(c); return (u64)&(var); }
ADDR(__p___argc, var_argc) ADDR(__p___argv, var_argv) ADDR(__p___wargv, var_wargv) ADDR(__p__acmdln, var_acmdln) ADDR(__p__wcmdln, var_wcmdln)
ADDR(__p__environ, env_a) ADDR(__p__wenviron, env_w) ADDR(__p__pgmptr, var_pgm) ADDR(__p__wpgmptr, var_wpgm) ADDR(__p___initenv, var_initenv) ADDR(__p___winitenv, var_winitenv)
FN(_get_pgmptr) { char **o = P(char *, 0); crt_start(c); *o = var_pgm; return 0; }
FN(_get_wpgmptr) { u16 **o = P(u16 *, 0); crt_start(c); *o = var_wpgm; return 0; }
FN(_get_narrow_winmain_command_line) { // phần sau tên chương trình
    crt_start(c);
    char *p = var_acmdln; bool q = false;
    while (*p && (q || (*p != ' ' && *p != '\t'))) q ^= *p++ == '"';
    while (*p == ' ' || *p == '\t') p++;
    return (u64)p;
}
FN(_get_wide_winmain_command_line) {
    crt_start(c);
    u16 *p = var_wcmdln; bool q = false;
    while (*p && (q || (*p != ' ' && *p != '\t'))) q ^= *p++ == '"';
    while (*p == ' ' || *p == '\t') p++;
    return (u64)p;
}

// ======================== khởi động và kết thúc ========================
static int var_commode, var_app_type; static u64 matherr_fn;
FN(zero) { return 0; }  // các hàm không có việc gì phải làm
FN(one) { return 1; }
FN(same) { return arg(c, 0); }
FN(minus1) { ERR = 40; return NEG; } // chưa hỗ trợ: ENOSYS
FN(_set_app_type) { crt_ucrt = true; var_app_type = I32(0); return 0; }
FN(__set_app_type) { var_app_type = I32(0); return 0; }
FN(_query_app_type) { return (u64)var_app_type; }
FN(__setusermatherr) { matherr_fn = arg(c, 0); return 0; }
FN(__p__fmode) { return (u64)&crt_fmode; }
FN(__p__commode) { return (u64)&var_commode; }
FN(_set_fmode) { int m = I32(0); if (m != 0x4000 && m != 0x8000) return W_EINVAL; crt_fmode = m; return 0; }
FN(_get_fmode) { *P(int, 0) = crt_fmode ? crt_fmode : 0x4000; return 0; }
FN(_configthreadlocale) { // chỉ nhớ lựa chọn: setlocale vẫn đổi chung cho mọi luồng
    static __thread int mode = 2; int v = I32(0), old = mode;
    if (v < 0 || v > 2) { ERR = W_EINVAL; return NEG; }
    if (v) mode = v;
    return (u64)old;
}
static int new_mode; static u64 new_handler;
FN(_set_new_mode) { int o = new_mode; new_mode = I32(0); return (u64)o; }
FN(_query_new_mode) { return (u64)new_mode; }
FN(_set_new_handler) { return swap64(&new_handler, arg(c, 0)); }
FN(_query_new_handler) { return new_handler; }
FN(_callnewh) { u64 n = arg(c, 0); return new_handler ? (u32)guest_call(c, new_handler, 1, &n) != 0 : 0; }

FN(_initterm) {
    u64 *p = P(u64, 0), *e = P(u64, 1);
    khach_start(c);
    for (; p < e; p++) if (*p) guest_call(c, *p, 0, NULL);
    return 0;
}
FN(_initterm_e) {
    u64 *p = P(u64, 0), *e = P(u64, 1);
    for (; p < e; p++) if (*p) { u32 r = (u32)guest_call(c, *p, 0, NULL); if (r) return r; }
    return 0;
}

static pthread_mutex_t exit_mu = PTHREAD_MUTEX_INITIALIZER;
typedef struct { u64 *v; size_t n, cap; } FnList;
static FnList at_exit, at_quick;
static u64 tls_exit_cb;
static bool list_add(FnList *l, u64 fn) {
    pthread_mutex_lock(&exit_mu);
    if (l->n == l->cap) { l->cap = l->cap * 2 + 32; l->v = realloc(l->v, l->cap * 8); }
    l->v[l->n++] = fn;
    pthread_mutex_unlock(&exit_mu);
    return true;
}
static void list_run(Cpu *c, FnList *l) { // lấy ra trước rồi mới gọi: hàm được gọi có thể đăng ký thêm hoặc gọi exit lần nữa
    for (;;) {
        pthread_mutex_lock(&exit_mu);
        u64 fn = l->n ? l->v[--l->n] : 0;
        bool more = l->n || fn;
        pthread_mutex_unlock(&exit_mu);
        if (!more) return;
        if (fn) guest_call(c, fn, 0, NULL);
    }
}
FN(_onexit) { u64 f = arg(c, 0); list_add(&at_exit, f); return f; }
FN(atexit) { list_add(&at_exit, arg(c, 0)); return 0; }
FN(_crt_at_quick_exit) { list_add(&at_quick, arg(c, 0)); return 0; }
static void *any_realloc(void *p, u64 n);
FN(__dllonexit) { // (hàm, đầu bảng, cuối bảng) của riêng DLL
    u64 fn = arg(c, 0), **b = P(u64 *, 1), **e = P(u64 *, 2);
    size_t n = (size_t)(*e - *b);
    u64 *v = any_realloc(*b, (n + 1) * 8); // bảng do DLL tự cấp bằng malloc của nó, tức trên heap của tiến trình
    if (!v) return 0;
    v[n] = fn; *b = v; *e = v + n + 1;
    return fn;
}
FN(_register_thread_local_exe_atexit_callback) { tls_exit_cb = arg(c, 0); return 0; }
typedef struct { u64 *first, *last, *end; } OnExit; // _onexit_table_t
FN(_initialize_onexit_table) { OnExit *t = P(OnExit, 0); if (!t) return NEG; if (t->first == t->end) *t = (OnExit){ 0 }; return 0; }
FN(_register_onexit_function) {
    OnExit *t = P(OnExit, 0); u64 fn = arg(c, 1);
    if (!t) return NEG;
    pthread_mutex_lock(&exit_mu);
    if (t->last == t->end) {
        size_t n = (size_t)(t->last - t->first), cap = n * 2 + 32;
        u64 *v = realloc(t->first, cap * 8);
        t->first = v; t->last = v + n; t->end = v + cap;
    }
    *t->last++ = fn;
    pthread_mutex_unlock(&exit_mu);
    return 0;
}
FN(_execute_onexit_table) {
    OnExit *t = P(OnExit, 0);
    if (!t) return NEG;
    for (;;) {
        pthread_mutex_lock(&exit_mu);
        bool any = t->last != t->first;
        u64 fn = any ? *--t->last : 0;
        if (!any) { free(t->first); *t = (OnExit){ 0 }; }
        pthread_mutex_unlock(&exit_mu);
        if (!any) return 0;
        if (fn) guest_call(c, fn, 0, NULL);
    }
}
static void run_exit(Cpu *c) {
    if (tls_exit_cb) { u64 a[3] = { 0, 0, 0 }, f = tls_exit_cb; tls_exit_cb = 0; guest_call(c, f, 3, a); }
    list_run(c, &at_exit);
    crt_stdio_flush();
}
FN(exit) { u32 code = U32(0); run_exit(c); process_exit(code); }
FN(_exit) { process_exit(U32(0)); }
FN(quick_exit) { u32 code = U32(0); list_run(c, &at_quick); process_exit(code); }
FN(_cexit) { run_exit(c); return 0; }

// ---- tín hiệu ----
static u64 sig_fn[24]; // 0 mặc định, 1 bỏ qua
static int sig_slot(int s) { return s == 6 ? 22 : s == 2 || s == 4 || s == 8 || s == 11 || s == 15 || s == 21 || s == 22 ? s : -1; }
FN(signal) {
    int s = sig_slot(I32(0)); u64 fn = arg(c, 1);
    if (s < 0) { ERR = W_EINVAL; return NEG; }
    if (fn == 2) return sig_fn[s]; // SIG_GET
    return swap64(&sig_fn[s], fn);
}
static _Noreturn void do_abort(Cpu *c) {
    u64 fn = sig_fn[22];
    sig_fn[22] = 0;
    if (fn > 1) { u64 a = 22; guest_call(c, fn, 1, &a); }
    crt_stdio_flush();
    if (!UCRT) to_stderr("\nThis application has requested the Runtime to terminate it in an unusual way.\nPlease contact the application's support team for more information.\n");
    process_exit(3);
}
FN(raise) {
    int n = I32(0), s = sig_slot(n);
    if (s < 0) { ERR = W_EINVAL; return NEG; }
    u64 fn = sig_fn[s];
    if (fn == 1) return 0;
    if (!fn) { if (s == 22) do_abort(c); run_exit(c); process_exit(3); }
    sig_fn[s] = 0;
    u64 a[2] = { (u64)n, s == 8 ? 0x8cu : 0 }; // _FPE_EXPLICITGEN
    guest_call(c, fn, s == 8 ? 2 : 1, a);
    return 0;
}
// Đổi mã ngoại lệ thành tín hiệu. 0: tìm tiếp, -1: chạy tiếp
static u64 xcpt_filter(Cpu *c, u32 code, u64 ptrs) {
    static const struct { u32 code; u8 sig; u8 fpe; } map[] = {
        { 0xc0000005, 11, 0 }, { 0xc000001d, 4, 0 }, { 0xc0000096, 4, 0 }, { 0xc000008d, 8, 0x82 }, { 0xc000008e, 8, 0x83 }, { 0xc000008f, 8, 0x86 }, { 0xc0000090, 8, 0x81 },
        { 0xc0000091, 8, 0x84 }, { 0xc0000092, 8, 0x8a }, { 0xc0000093, 8, 0x85 }
    };
    for (size_t i = 0; i < sizeof map / sizeof *map; i++) {
        if (map[i].code != code) continue;
        u64 fn = sig_fn[map[i].sig];
        if (!fn) return 0;
        if (fn == 1) return NEG;
        sig_fn[map[i].sig] = 0;
        u64 old = swap64(&tls.xcpt, ptrs), a[2] = { map[i].sig, map[i].fpe };
        tls.fpe = map[i].fpe;
        guest_call(c, fn, map[i].fpe ? 2 : 1, a);
        tls.xcpt = old;
        return NEG;
    }
    return 0;
}
FN(_seh_filter_exe) { return xcpt_filter(c, U32(0), arg(c, 1)); }
FN(_seh_filter_dll) { return U32(0) == 0xe06d7363 ? xcpt_filter(c, U32(0), arg(c, 1)) : 0; }
FN(__pxcptinfoptrs) { return (u64)&tls.xcpt; }
FN(__fpecode) { return (u64)&tls.fpe; }

static u64 term_fn, purecall_fn;
FN(abort) { do_abort(c); }
FN(set_terminate) { return swap64(&term_fn, arg(c, 0)); }
FN(_get_terminate) { return term_fn; }
FN(terminate) { u64 f = term_fn; term_fn = 0; if (f) guest_call(c, f, 0, NULL); do_abort(c); }
FN(_set_purecall_handler) { return swap64(&purecall_fn, arg(c, 0)); }
FN(_get_purecall_handler) { return purecall_fn; }
FN(_purecall) { if (purecall_fn) guest_call(c, purecall_fn, 0, NULL); to_stderr("runtime error R6025\r\n- pure virtual function call\r\n"); do_abort(c); }
FN(_amsg_exit) { char t[64]; snprintf(t, sizeof t, "\r\nruntime error R60%02d\r\n", I32(0)); to_stderr(t); process_exit(255); }
FN(_invalid_parameter_noinfo_noreturn) { crt_invalid(c, W_EINVAL); process_exit(UCRT ? 0xc0000409 : 0xc0000417); }
FN(__report_gsfailure) { process_exit(0xc0000409); }
FN(_assert) {
    char t[2048];
    snprintf(t, sizeof t, "Assertion failed: %s, file %s, line %d\n", P(char, 0), P(char, 1), I32(2));
    to_stderr(t);
    do_abort(c);
}
FN(_wassert) {
    char e[1024], f[1024], t[2200];
    w2a(P(u16, 0), -1, e, sizeof e); w2a(P(u16, 1), -1, f, sizeof f);
    snprintf(t, sizeof t, "Assertion failed: %s, file %s, line %d\n", e, f, I32(2));
    to_stderr(t);
    do_abort(c);
}

// ======================== locale và bộ mã ========================
int crt_utf8_put(char *o, u32 u) {
    if (u < 0x80) { o[0] = (char)u; return 1; }
    if (u < 0x800) { o[0] = (char)(0xc0 | u >> 6); o[1] = (char)(0x80 | (u & 63)); return 2; }
    if (u < 0x10000) { o[0] = (char)(0xe0 | u >> 12); o[1] = (char)(0x80 | (u >> 6 & 63)); o[2] = (char)(0x80 | (u & 63)); return 3; }
    o[0] = (char)(0xf0 | u >> 18); o[1] = (char)(0x80 | (u >> 12 & 63)); o[2] = (char)(0x80 | (u >> 6 & 63)); o[3] = (char)(0x80 | (u & 63));
    return 4;
}
// Độ dài ký tự UTF-8 tại s; 0: thiếu byte, -1: sai
static int utf8_len(const u8 *s, size_t n, u32 *cp) {
    if (!n) return 0;
    u32 a = s[0];
    if (a < 0x80) { *cp = a; return 1; }
    int k = a >= 0xf0 && a < 0xf5 ? 4 : a >= 0xe0 && a < 0xf0 ? 3 : a >= 0xc2 && a < 0xe0 ? 2 : -1;
    if (k < 0) return -1;
    u32 v = k == 4 ? a & 7 : k == 3 ? a & 15 : a & 31;
    for (int i = 1; i < k; i++) {
        if ((size_t)i >= n) return 0;
        if ((s[i] & 0xc0) != 0x80) return -1;
        v = v << 6 | (s[i] & 63);
    }
    if ((k == 3 && (v < 0x800 || (v >= 0xd800 && v < 0xe000))) || (k == 4 && (v < 0x10000 || v > 0x10ffff))) return -1;
    *cp = v;
    return k;
}
// strict: đúng luật của locale "C" (một byte một ký tự). Không strict: printf và bạn bè, khi đó chữ ngoài ASCII là UTF-8 như phần còn lại của engine
size_t crt_widen(const char *s, size_t n, u16 *out, size_t cap, bool strict) {
    if (crt_codepage && crt_codepage != 65001) {
        bool bad = false;
        size_t count = nls_dec(crt_codepage, (const u8 *)s, n, out, cap, &bad);
        if (count < cap) out[count] = 0;
        return strict && bad ? SIZE_MAX : count;
    }
    size_t o = 0;
    bool utf8 = crt_codepage == 65001 || !strict;
    for (size_t i = 0; i < n;) {
        u32 cp = (u8)s[i]; int k = 1;
        if (cp >= 0x80 && utf8) {
            k = utf8_len((const u8 *)s + i, n - i, &cp);
            if (k <= 0) { if (strict) return SIZE_MAX; cp = crt_codepage == 65001 ? 0xfffd : (u8)s[i]; k = 1; }
        }
        i += (size_t)k;
        if (cp > 0xffff) { if (o < cap) out[o] = (u16)(0xd800 + ((cp - 0x10000) >> 10)); o++; cp = 0xdc00 | (cp & 0x3ff); }
        if (o < cap) out[o] = (u16)cp;
        o++;
    }
    if (o < cap) out[o] = 0;
    return o;
}
size_t crt_narrow(const u16 *s, size_t n, char *out, size_t cap, bool strict) {
    if (crt_codepage && crt_codepage != 65001) {
        bool bad = false;
        size_t count = nls_enc(crt_codepage, s, n, (u8 *)out, cap, '?', &bad);
        if (count < cap) out[count] = 0;
        return strict && bad ? SIZE_MAX : count;
    }
    size_t o = 0;
    for (size_t i = 0; i < n; i++) {
        u32 cp = s[i]; char b[4]; int k;
        if (strict && crt_codepage != 65001) { if (cp > 0xff) return SIZE_MAX; b[0] = (char)cp; k = 1; }
        else {
            if (cp >= 0xd800 && cp < 0xdc00 && i + 1 < n && s[i + 1] >= 0xdc00 && s[i + 1] < 0xe000) cp = 0x10000 + ((cp - 0xd800) << 10) + (s[++i] - 0xdc00u);
            else if (cp >= 0xd800 && cp < 0xe000) { if (strict) return SIZE_MAX; cp = 0xfffd; }
            k = crt_utf8_put(b, cp);
        }
        for (int j = 0; j < k; j++, o++) if (o < cap) out[o] = b[j];
    }
    if (o < cap) out[o] = 0;
    return o;
}
static u64 mbcs_len(void) { return crt_codepage == 65001 ? 4 : nls_two(crt_codepage) ? 2 : 1; }

static int var_mbmax = 1;
static char loc_name[6][64] = { "C", "C", "C", "C", "C", "C" }; // 0 ALL (không dùng), 1 COLLATE, 2 CTYPE, 3 MONETARY, 4 NUMERIC, 5 TIME
static pthread_mutex_t loc_mu = PTHREAD_MUTEX_INITIALIZER;
static const char *const cat_name[] = { "", "LC_COLLATE", "LC_CTYPE", "LC_MONETARY", "LC_NUMERIC", "LC_TIME" };
static u8 mbctype_tab[257];
static const NlsLoc *loc_info[6];
static u32 loc_page[6];
static bool loc_put(int cat, const char *n) {
    char buf[64], result[64], lang[128] = "English", country[128] = "United States", acp[16] = "1252";
    const NlsLoc *l = NULL;
    u32 page = 0;
    if (!*n) n = "English_United States.utf8";
    if (strlen(n) >= sizeof buf) return false;
    if (!strcmp(n, "C") || !strcmp(n, "POSIX")) strcpy(result, "C");
    else {
        strcpy(buf, n);
        char *suffix = strchr(buf, '.');
        if (suffix) *suffix++ = 0;
        l = nls_name(buf);
        bool tag = l != NULL;
        if (!*buf) l = nls_name("en-US");
        else if (!l) {
            char *region = strchr(buf, '_');
            if (region) *region++ = 0;
            l = nls_words(buf, region);
        }
        if (!l) return false;
        nls_text(l, 0x1004, acp, sizeof acp);
        if (!suffix) page = atoi(acp);
        else if (!strcasecmp(suffix, "utf8") || !strcasecmp(suffix, "utf-8")) page = 65001;
        else {
            if (!*suffix || strlen(suffix) > 5 || suffix[strspn(suffix, "0123456789")]) return false;
            page = atoi(suffix);
        }
        if (page != 65001 && !nls_page(page)) return false;
        if (tag) strcpy(result, n);
        else {
            nls_text(l, 0x1001, lang, sizeof lang);
            nls_text(l, 0x1002, country, sizeof country);
            snprintf(acp, sizeof acp, "%u", page);
            if (snprintf(result, sizeof result, "%s_%s.%s", lang, country, page == 65001 ? "utf8" : acp) >= (int)sizeof result) return false;
        }
    }
    for (int i = 1; i < 6; i++) if (!cat || cat == i) {
        strcpy(loc_name[i], result);
        loc_info[i] = l;
        loc_page[i] = page;
    }
    return true;
}
static void update_lconv(void);
char crt_point = '.';                           // dấu thập phân của LC_NUMERIC, nt_crt_stdio.c cũng dùng
static const char *do_setlocale(int cat, const char *n) {
    static char all[512];
    if (cat < 0 || cat > 5) return NULL;
    pthread_mutex_lock(&loc_mu);
    const char *r = NULL;
    bool ok = true;
    if (n && !strncmp(n, "LC_", 3)) { // chuỗi ghép do chính setlocale(LC_ALL, NULL) trả về
        char t[512], *save, previous[6][64];
        memcpy(previous, loc_name, sizeof previous);
        if (strlen(n) >= sizeof t) ok = false;
        snprintf(t, sizeof t, "%s", n);
        for (char *p = strtok_r(t, ";", &save); p; p = strtok_r(NULL, ";", &save)) {
            char *e = strchr(p, '=');
            if (!e) { ok = false; break; }
            *e = 0;
            int i = 1;
            while (i < 6 && strcmp(p, cat_name[i])) i++;
            if (i == 6 || (cat && cat != i) || !loc_put(i, e + 1)) { ok = false; break; }
        }
        if (!ok) for (int i = 1; i < 6; i++) loc_put(i, previous[i]);
    } else if (n) ok = loc_put(cat, n);
    if (ok && n) {
        crt_codepage = loc_page[2];
        var_mbmax = (int)mbcs_len();
        for (int i = 0; i < 256; i++) mbctype_tab[i+1] = nls_lead(crt_codepage, i) ? 4 : 0;
        update_lconv();
    }
    if (ok && cat) r = loc_name[cat];
    else if (ok) {
        bool same = true;
        for (int i = 2; i < 6; i++) same &= !strcmp(loc_name[1], loc_name[i]);
        if (same) r = loc_name[1];
        else {
            all[0] = 0;
            for (int i = 1; i < 6; i++) snprintf(all + strlen(all), sizeof all - strlen(all), "%s%s=%s", i > 1 ? ";" : "", cat_name[i], loc_name[i]);
            r = all;
        }
    }
    pthread_mutex_unlock(&loc_mu);
    return r;
}
FN(setlocale) { return (u64)do_setlocale(I32(0), P(char, 1)); }
FN(_wsetlocale) {
    static u16 keep[512]; char n[512];
    if (arg(c, 1)) w2a(P(u16, 1), -1, n, sizeof n);
    const char *r = do_setlocale(I32(0), arg(c, 1) ? n : NULL);
    if (!r) return 0;
    a2w(r, -1, keep, 512);
    return (u64)keep;
}
typedef struct { const char *s[10]; char v[8]; const u16 *w[8]; } Lconv;
static const u16 w_empty[1] = { 0 }, w_dot[2] = { '.', 0 };
static Lconv lconv_c = {
    { ".", "", "", "", "", "", "", "", "", "" }, { 127, 127, 127, 127, 127, 127, 127, 127 }, { w_dot, w_empty, w_empty, w_empty, w_empty, w_empty, w_empty, w_empty }
};
static void update_lconv(void) {
    static char narrow[2][32], group[16];
    static u16 wide[2][16];
    const NlsLoc *l = loc_info[4];
    for (int i = 0; i < 2; i++) {
        char text[32];
        strcpy(text, i ? (l ? "," : "") : ".");
        if (l) nls_text(l, 0xe + i, text, sizeof text);
        a2w(text, -1, wide[i], 16);
        crt_narrow(wide[i], wlen(wide[i]), narrow[i], sizeof narrow[i], false);
        if (!i) crt_point = narrow[0][0] ? narrow[0][0] : '.';
        lconv_c.s[i] = narrow[i];
        lconv_c.w[i] = wide[i];
    }
    char pattern[32] = "3;0";
    if (l) nls_text(l, 0x10, pattern, sizeof pattern);
    int k = 0;
    if (l) for (char *p = pattern; *p && k < 15; p++) if (*p >= '0' && *p <= '9') group[k++] = *p - '0';
    group[k] = 0;
    lconv_c.s[2] = group;
}
FN(___lc_collate_cp_func) { return loc_page[1]; }
FN(localeconv) { return (u64)&lconv_c; }
FN(___lc_codepage_func) { return (u64)crt_codepage; }
FN(___mb_cur_max_func) { return mbcs_len(); }
FN(___lc_locale_name_func) {
    static u16 names[6][64], *v[6];
    for (int i = 1; i < 6; i++) {
        v[i] = loc_info[i] ? names[i] : NULL;
        if (v[i]) a2w(loc_info[i]->name, -1, v[i], 64);
    }
    return (u64)v;
}
FN(___lc_handle_func) { static u32 v[6]; for (int i = 1; i < 6; i++) v[i] = loc_info[i] ? loc_info[i]->lcid : 0; return (u64)v; }

// ---- phân loại ký tự ----
enum { C_UP = 1, C_LOW = 2, C_DIG = 4, C_SP = 8, C_PUN = 0x10, C_CTL = 0x20, C_BLK = 0x40, C_HEX = 0x80, C_ALPHA = 0x100 };
static u16 ctab[257], wtab[257]; // phần tử đầu là của EOF
static u16 *var_pctype = ctab + 1, *var_pwctype = wtab + 1;
__attribute__((constructor)) static void ctype_init(void) {
    for (int ch = 0; ch < 128; ch++) {
        u16 v = ch < 32 || ch == 127 ? C_CTL : 0;
        if (ch == ' ') v = C_SP | C_BLK;
        else if (ch >= 9 && ch <= 13) v |= C_SP;
        if (ch >= '0' && ch <= '9') v = C_DIG | C_HEX;
        else if (ch >= 'A' && ch <= 'Z') v = C_UP | (ch <= 'F' ? C_HEX : 0);
        else if (ch >= 'a' && ch <= 'z') v = C_LOW | (ch <= 'f' ? C_HEX : 0);
        else if (ch > 32 && ch < 127) v = C_PUN;
        ctab[ch + 1] = v;
        wtab[ch + 1] = v | (v & (C_UP | C_LOW) ? C_ALPHA : 0) | (ch == 9 ? C_BLK : 0);
    }
    for (int ch = 128; ch < 256; ch++) {
        u16 v = C_PUN;
        if (ch < 0xa0) v = C_CTL | (ch == 0x85 ? C_SP : 0);
        else if (ch == 0xa0) v = C_SP;
        else if (ch == 0xaa || ch == 0xb5 || ch == 0xba) v = C_LOW | C_ALPHA;
        else if (ch == 0xb2 || ch == 0xb3 || ch == 0xb9) v = C_DIG | C_PUN;
        else if (ch >= 0xc0 && ch != 0xd7 && ch != 0xf7) v = C_ALPHA | (ch < 0xdf ? C_UP : C_LOW);
        wtab[ch + 1] = v;
    }
}
// Chữ thường lo..hi cách nhau step; cộng delta ra chữ hoa
static const struct { u16 lo, hi; u8 step; i32 delta; } fold[] = {
    { 'a', 'z', 1, -32 }, { 0xe0, 0xf6, 1, -32 }, { 0xf8, 0xfe, 1, -32 }, { 0xff, 0xff, 1, 121 }, { 0x101, 0x12f, 2, -1 }, { 0x133, 0x137, 2, -1 }, { 0x13a, 0x148, 2, -1 },
    { 0x14b, 0x177, 2, -1 }, { 0x17a, 0x17e, 2, -1 }, { 0x1a1, 0x1a5, 2, -1 }, { 0x1a8, 0x1a8, 1, -1 }, { 0x1ad, 0x1ad, 1, -1 }, { 0x1b0, 0x1b0, 1, -1 }, { 0x1b4, 0x1b6, 2, -1 },
    { 0x1b9, 0x1b9, 1, -1 }, { 0x1bd, 0x1bd, 1, -1 }, { 0x1ce, 0x1dc, 2, -1 }, { 0x1df, 0x1ef, 2, -1 }, { 0x1f9, 0x21f, 2, -1 }, { 0x223, 0x233, 2, -1 }, { 0x253, 0x253, 1, -210 },
    { 0x254, 0x254, 1, -206 }, { 0x256, 0x257, 1, -205 }, { 0x259, 0x259, 1, -202 }, { 0x25b, 0x25b, 1, -203 }, { 0x3ac, 0x3ac, 1, -38 }, { 0x3ad, 0x3af, 1, -37 }, { 0x3b1, 0x3c1, 1, -32 },
    { 0x3c3, 0x3cb, 1, -32 }, { 0x3cc, 0x3cc, 1, -64 }, { 0x3cd, 0x3ce, 1, -63 }, { 0x430, 0x44f, 1, -32 }, { 0x450, 0x45f, 1, -80 }, { 0x461, 0x481, 2, -1 }, { 0x48b, 0x4bf, 2, -1 },
    { 0x4c2, 0x4ce, 2, -1 }, { 0x4d1, 0x52f, 2, -1 }, { 0x561, 0x586, 1, -48 }, { 0x1e01, 0x1e95, 2, -1 }, { 0x1ea1, 0x1eff, 2, -1 }, { 0x2170, 0x217f, 1, -16 }, { 0x24d0, 0x24e9, 1, -26 },
    { 0xff41, 0xff5a, 1, -32 }
};
static u32 uni_upper(u32 ch) {
    if (ch < 0x80) return ch - 'a' < 26u ? ch - 32 : ch;
    for (size_t i = 1; i < sizeof fold / sizeof *fold; i++) if (ch >= fold[i].lo && ch <= fold[i].hi && !((ch - fold[i].lo) % fold[i].step)) return (u32)((i32)ch + fold[i].delta);
    return ch;
}
static u32 uni_lower(u32 ch) {
    if (ch < 0x80) return ch - 'A' < 26u ? ch + 32 : ch;
    for (size_t i = 1; i < sizeof fold / sizeof *fold; i++) { u32 l = (u32)((i32)ch - fold[i].delta); if (l >= fold[i].lo && l <= fold[i].hi && !((l - fold[i].lo) % fold[i].step)) return l; }
    return ch;
}
static u32 wupper(u32 ch) { return ch < 0x80 || !crt_codepage ? (ch - 'a' < 26u ? ch - 32 : ch) : uni_upper(ch); } // locale "C" chỉ đổi ASCII
static u32 wlower(u32 ch) { return ch < 0x80 || !crt_codepage ? (ch - 'A' < 26u ? ch + 32 : ch) : uni_lower(ch); }
static u32 wclass(u32 ch) {
    if (ch == 0xffff) return 0;
    if (ch < 256) return wtab[ch + 1];
    if (uni_upper(ch) != ch) return C_ALPHA | C_LOW;
    if (uni_lower(ch) != ch) return C_ALPHA | C_UP;
    if ((ch >= 0x2000 && ch <= 0x200a) || ch == 0x3000 || ch == 0x202f || ch == 0x205f || ch == 0x1680) return C_SP | C_BLK;
    if (ch == 0x2028 || ch == 0x2029 ) return C_SP;
    if ((ch >= 0x200b && ch <= 0x200f) || (ch >= 0x202a && ch <= 0x202e) || ch == 0xfeff) return C_CTL;
    if ((ch >= 0x660 && ch <= 0x669) || (ch >= 0x6f0 && ch <= 0x6f9) || (ch >= 0x966 && ch <= 0x96f) || (ch >= 0xff10 && ch <= 0xff19)) return C_DIG;
    if ((ch >= 0x2010 && ch <= 0x206f) || (ch >= 0x20a0 && ch <= 0x20cf) || (ch >= 0x2190 && ch <= 0x2bff) || (ch >= 0x3001 && ch <= 0x3020) || (ch >= 0xff01 && ch <= 0xff0f) || (ch >= 0xff1a && ch <= 0xff20)) return C_PUN;
    if (ch >= 0xd800 && ch < 0xf900) return 0;
    if (ch >= 0x300 && ch <= 0x36f) return C_PUN;
    return C_ALPHA;
}
static u32 nclass(int ch) { return ch >= -1 && ch < 256 ? ctab[ch + 1] : 0; }
#define CLASS(name, wname, mask, wmask) FN(name) { return nclass(I32(0)) & (mask); } FN(wname) { return wclass((u16)arg(c, 0)) & (wmask); }
CLASS(isalpha, iswalpha, C_UP | C_LOW, C_UP | C_LOW | C_ALPHA) CLASS(isupper, iswupper, C_UP, C_UP) CLASS(islower, iswlower, C_LOW, C_LOW) CLASS(isdigit, iswdigit, C_DIG, C_DIG)
CLASS(isxdigit, iswxdigit, C_HEX, C_HEX) CLASS(isspace, iswspace, C_SP, C_SP) CLASS(ispunct, iswpunct, C_PUN, C_PUN) CLASS(iscntrl, iswcntrl, C_CTL, C_CTL)
CLASS(isalnum, iswalnum, C_UP | C_LOW | C_DIG, C_UP | C_LOW | C_DIG | C_ALPHA) CLASS(isgraph, iswgraph, C_UP | C_LOW | C_DIG | C_PUN, C_UP | C_LOW | C_DIG | C_PUN | C_ALPHA)
FN(isprint) { return nclass(I32(0)) & (C_UP | C_LOW | C_DIG | C_PUN | C_BLK); }
FN(iswprint) { u16 ch = (u16)arg(c, 0); return ch == 0xa0 && !UCRT ? C_BLK : wclass(ch) & (C_UP | C_LOW | C_DIG | C_PUN | C_ALPHA | C_BLK); } // msvcrt coi dấu cách không ngắt là in được
FN(isblank) { int ch = I32(0); return ch == ' ' || ch == '\t'; }
FN(iswblank) { u16 ch = (u16)arg(c, 0); return ch == '\t' || (wclass(ch) & C_BLK) != 0; }
FN(_isctype) { return nclass(I32(0)) & U32(1); }
FN(iswctype) { return wclass((u16)arg(c, 0)) & (u16)arg(c, 1); }
FN(__isascii) { return U32(0) < 128; }
FN(__toascii) { return U32(0) & 127; }
FN(__iscsym) { int ch = I32(0); return (nclass(ch) & (C_UP | C_LOW | C_DIG)) || ch == '_'; }
FN(__iscsymf) { int ch = I32(0); return (nclass(ch) & (C_UP | C_LOW)) || ch == '_'; }
FN(tolower) { int ch = I32(0); return (u64)(i64)(ch >= 'A' && ch <= 'Z' ? ch + 32 : ch); }
FN(toupper) { int ch = I32(0); return (u64)(i64)(ch >= 'a' && ch <= 'z' ? ch - 32 : ch); }
FN(_tolower) { return (u64)(i64)(I32(0) + 32); }
FN(_toupper) { return (u64)(i64)(I32(0) - 32); }
FN(towlower) { return wlower((u16)arg(c, 0)); }
FN(towupper) { return wupper((u16)arg(c, 0)); }
FN(wctype) {
    static const struct { const char *n; u16 v; } t[] = {
        { "alnum", 0x107 }, { "alpha", 0x103 }, { "cntrl", 0x20 }, { "digit", 4 }, { "graph", 0x117 }, { "lower", 2 }, { "print", 0x157 }, { "punct", 0x10 }, { "space", 8 }, { "upper", 1 }, { "xdigit", 0x80 }, { "blank", 0x40 }
    };
    for (size_t i = 0; i < sizeof t / sizeof *t; i++) if (!strcmp(P(char, 0), t[i].n)) return t[i].v;
    return 0;
}
FN(wctrans) { return !strcmp(P(char, 0), "tolower") ? 2 : !strcmp(P(char, 0), "toupper") ? 1 : 0; }
FN(towctrans) { u16 ch = (u16)arg(c, 0); return U32(1) == 2 ? wlower(ch) : U32(1) == 1 ? wupper(ch) : ch; }
FN(__pctype_func) { return (u64)var_pctype; }
FN(__pwctype_func) { return (u64)var_pwctype; }
// _locale_t: hai con trỏ, bản đầu mở ra được bằng macro của ucrt. Sau chúng engine để dấu riêng và dấu thập phân của locale đó
typedef struct { void *ctype, *mbc; u32 mark; char point; } LocaleT;
static struct { u16 *pctype; int mbmax; u32 page; } locale_data = { ctab + 1, 1, 0 };
enum { LOCALE_MARK = 0x4c4f4356 };
char crt_locale_point(const void *locale);
char crt_locale_point(const void *locale) { const LocaleT *l = locale; return l && l->ctype == &locale_data && l->mark == LOCALE_MARK && l->point ? l->point : crt_point; }
FN(_get_current_locale) {
    static LocaleT now = { &locale_data, &locale_data, LOCALE_MARK, 0 };
    locale_data.mbmax = var_mbmax; locale_data.page = crt_codepage;
    return (u64)&now;
}
static u64 locale_make(Cpu *c, int cat, const char *n) {
    const NlsLoc *l = NULL; char buf[64], text[32] = ".";
    if (!n || strlen(n) >= sizeof buf) return 0;
    if (*n && strcmp(n, "C") && strcmp(n, "POSIX")) { // chỉ cần ngôn ngữ, bỏ phần bảng mã
        snprintf(buf, sizeof buf, "%s", n); buf[strcspn(buf, ".")] = 0;
        if (*buf && !(l = nls_name(buf))) { char *region = strchr(buf, '_'); if (region) *region++ = 0; if (!(l = nls_words(buf, region))) return 0; }
    }
    if (l && (cat == 0 || cat == 4)) nls_text(l, 0xe, text, sizeof text);
    crt__get_current_locale(c);
    LocaleT *t = malloc(sizeof *t);
    if (t) *t = (LocaleT){ &locale_data, &locale_data, LOCALE_MARK, *text };
    return (u64)t;
}
FN(_create_locale) { return locale_make(c, I32(0), P(char, 1)); }
FN(_wcreate_locale) { char n[128]; if (!arg(c, 1)) return 0; w2a(P(u16, 1), -1, n, sizeof n); return locale_make(c, I32(0), n); }
FN(_free_locale) { LocaleT *t = P(LocaleT, 0); if (t && t->mark == LOCALE_MARK && t->point) { t->mark = 0; free(t); } return 0; }

// ---- đổi từng ký tự và cả chuỗi giữa hẹp và rộng ----
static i64 one_wide(u16 *out, const char *s, size_t n, u32 *keep) { // như mbrtowc. keep: byte dở dang, byte cao nhất là số lượng
    u8 b[8]; size_t k = 0, old;
    if (keep && *keep) { k = *keep >> 24; if (k > 3) { *keep = 0; ERR = W_EILSEQ; return -1; } memcpy(b, keep, k); }
    old = k;
    if (!n) return -2;
    u32 cp = 0;
    int r = 0;
    while (!r && k < 4 && k - old < n) {
        b[k] = (u8)s[k - old]; k++;
        if (crt_codepage == 65001) r = utf8_len(b, k, &cp);
        else if (!crt_codepage) { cp = b[0]; r = 1; }
        else if (k >= 2 || !nls_lead(crt_codepage, b[0])) {
            bool bad = false;
            u16 ch = 0;
            nls_dec(crt_codepage, b, k, &ch, 1, &bad);
            cp = ch; r = bad ? -1 : (int)k;
        }
    }
    if (r < 0) { if (keep) *keep = 0; ERR = W_EILSEQ; return -1; }
    if (!r) { if (keep) { u32 v = 0; memcpy(&v, b, k); *keep = v | (u32)k << 24; } return -2; }
    if (keep) *keep = 0;
    if (cp > 0xffff) { ERR = W_EILSEQ; return -1; }
    if (out) *out = (u16)cp;
    return cp ? r - (i64)old : 0;
}
static __thread u32 mb_state;
FN(mbrtowc) { u32 *st = P(u32, 3); if (!arg(c, 1)) { if (st) *st = 0; return 0; } return (u64)one_wide(P(u16, 0), P(char, 1), arg(c, 2), st ? st : &mb_state); }
FN(mbrlen) { u32 *st = P(u32, 2); if (!arg(c, 0)) return 0; return (u64)one_wide(NULL, P(char, 0), arg(c, 1), st ? st : &mb_state); }
FN(mbtowc) { if (!arg(c, 1) || !arg(c, 2)) return 0; i64 r = one_wide(P(u16, 0), P(char, 1), arg(c, 2), NULL); return r < 0 ? NEG : (u64)r; }
FN(mblen) { if (!arg(c, 0) || !arg(c, 1)) return 0; i64 r = one_wide(NULL, P(char, 0), arg(c, 1), NULL); return r < 0 ? NEG : (u64)r; }
static i64 one_narrow(char *out, u16 ch) { char b[8]; size_t n = crt_narrow(&ch, 1, b, sizeof b, true); if (n == SIZE_MAX) { ERR = W_EILSEQ; return -1; } memcpy(out, b, n); return (i64)n; }
FN(wcrtomb) { if (!arg(c, 0)) return 1; return (u64)one_narrow(P(char, 0), (u16)arg(c, 1)); }
FN(wctomb) { if (!arg(c, 0)) return 0; return (u64)one_narrow(P(char, 0), (u16)arg(c, 1)); }
FN(wctomb_s) { // (int *n, char *buf, cỡ, ký tự)
    char b[8]; i64 n = one_narrow(b, (u16)arg(c, 3)); int *o = P(int, 0);
    if (!arg(c, 1)) { if (o) *o = 0; return 0; }
    if (o) *o = (int)n;
    if (n < 0) return W_EILSEQ;
    if ((u64)n > arg(c, 2)) return W_ERANGE;
    memcpy(P(char, 1), b, (size_t)n);
    return 0;
}
FN(wcrtomb_s) { // (size_t *n, buf, cỡ, ký tự, trạng thái)
    char b[8]; i64 n = one_narrow(b, (u16)arg(c, 3));
    if (arg(c, 0)) *P(i64, 0) = n;
    if (n < 0) return W_EILSEQ;
    if (!arg(c, 1)) return 0;
    if ((u64)n > arg(c, 2)) return W_ERANGE;
    memcpy(P(char, 1), b, (size_t)n);
    return 0;
}
FN(btowc) { char b = (char)I32(0); u16 w; return U32(0) <= 255 && one_wide(&w, &b, 1, NULL) >= 0 ? w : 0xffff; }
FN(wctob) { char b[8]; return one_narrow(b, (u16)arg(c, 0)) == 1 ? (u8)b[0] : NEG; }
static size_t mbs_wide(u16 *out, const char *s, size_t cap) { // như mbstowcs
    size_t n = strlen(s), r = crt_widen(s, n, NULL, 0, true);
    if (r == SIZE_MAX) { ERR = W_EILSEQ; return r; }
    if (!out) return r;
    crt_widen(s, n, out, cap, true);
    return MIN(r, cap);
}
static size_t wcs_mb(char *out, const u16 *s, size_t cap) {
    size_t n = wlen(s);
    if (!out) { size_t r = crt_narrow(s, n, NULL, 0, true); if (r == SIZE_MAX) ERR = W_EILSEQ; return r; }
    size_t o = 0; // dừng trước ký tự không còn vừa
    for (size_t i = 0; i < n;) {
        char b[8]; size_t k = s[i] >= 0xd800 && s[i] < 0xdc00 && i + 1 < n ? 2 : 1, m = crt_narrow(s + i, k, b, sizeof b, true);
        if (m == SIZE_MAX) { ERR = W_EILSEQ; return m; }
        if (o + m > cap) return o;
        memcpy(out + o, b, m);
        o += m; i += k;
    }
    if (o < cap) out[o] = 0;
    return o;
}
FN(mbstowcs) { if (!arg(c, 1)) { crt_invalid(c, W_EINVAL); return NEG; } return mbs_wide(P(u16, 0), P(char, 1), arg(c, 2)); }
FN(wcstombs) { if (!arg(c, 1)) { crt_invalid(c, W_EINVAL); return NEG; } return wcs_mb(P(char, 0), P(u16, 1), arg(c, 2)); }
FN(mbsrtowcs) { const char **s = P(const char *, 1); u16 *o = P(u16, 0); size_t cap = arg(c, 2), r = mbs_wide(o, *s, cap); if (o && r != SIZE_MAX) *s = r < cap ? NULL : *s + crt_narrow(o, r, NULL, 0, false); return r; }
FN(wcsrtombs) { const u16 **s = P(const u16 *, 1); char *o = P(char, 0); size_t cap = arg(c, 2), r = wcs_mb(o, *s, cap); if (o && r != SIZE_MAX) *s = r < cap ? NULL : *s + crt_widen(o, r, NULL, 0, false); return r; }
// (size_t *đã đổi, đích, cỡ, nguồn, số lượng); *đã đổi tính cả số 0
static u64 to_wide_s(Cpu *c, const char *s) {
    size_t *o = P(size_t, 0), cap = arg(c, 2), cnt = arg(c, 4); u16 *d = P(u16, 1);
    if (!s || (!d && cap)) { if (d && cap) *d = 0; if (o) *o = 0; return W_EINVAL; }
    size_t n = strlen(s), r = crt_widen(s, n, NULL, 0, true);
    if (r == SIZE_MAX) { if (d) *d = 0; if (o) *o = 0; return W_EILSEQ; }
    if (!d) { if (o) *o = r + 1; return 0; }
    size_t k = MIN(r, cnt);
    bool trunc = k >= cap;
    if (trunc && cnt != SIZE_MAX) { *d = 0; crt_invalid(c, W_ERANGE); return W_ERANGE; }
    if (trunc) k = cap - 1;
    crt_widen(s, n, d, k, true);
    d[k] = 0;
    if (o) *o = k + 1;
    return trunc ? W_STRUNCATE : 0;
}
FN(mbstowcs_s) { return to_wide_s(c, P(char, 3)); }
FN(mbsrtowcs_s) { const char **s = P(const char *, 3); u64 r = s ? to_wide_s(c, *s) : W_EINVAL; if (!r && arg(c, 1)) *s = NULL; return r; }
static u64 to_mb_s(Cpu *c, const u16 *s) {
    size_t *o = P(size_t, 0), cap = arg(c, 2), cnt = arg(c, 4); char *d = P(char, 1);
    if (!s || (!d && cap)) { if (d && cap) *d = 0; if (o) *o = 0; return W_EINVAL; }
    size_t r = crt_narrow(s, wlen(s), NULL, 0, true);
    if (r == SIZE_MAX) { if (d) *d = 0; if (o) *o = 0; return W_EILSEQ; }
    if (!d) { if (o) *o = r + 1; return 0; }
    bool trunc = MIN(r, cnt) >= cap;
    if (trunc && cnt != SIZE_MAX) { *d = 0; crt_invalid(c, W_ERANGE); return W_ERANGE; }
    size_t k = wcs_mb(d, s, trunc ? cap - 1 : MIN(r, cnt));
    d[k] = 0;
    if (o) *o = k + 1;
    return trunc ? W_STRUNCATE : 0;
}
FN(wcstombs_s) { return to_mb_s(c, P(u16, 3)); }
FN(wcsrtombs_s) { const u16 **s = P(const u16 *, 3); u64 r = s ? to_mb_s(c, *s) : W_EINVAL; if (!r && arg(c, 1)) *s = NULL; return r; }
// char16_t, char32_t: luôn là UTF-8
FN(c32rtomb) { if (!arg(c, 0)) return 1; if (U32(1) > 0x10ffff) { ERR = W_EILSEQ; return NEG; } return (u64)crt_utf8_put(P(char, 0), U32(1)); }
FN(c16rtomb) {
    static __thread u16 hi; u16 ch = (u16)arg(c, 1);
    if (!arg(c, 0)) { hi = 0; return 1; }
    if (ch >= 0xd800 && ch < 0xdc00) { hi = ch; return 0; }
    u32 cp = hi && ch >= 0xdc00 && ch < 0xe000 ? 0x10000 + ((u32)(hi - 0xd800) << 10) + (ch - 0xdc00u) : ch;
    hi = 0;
    return (u64)crt_utf8_put(P(char, 0), cp);
}
static u64 mbrtoc(Cpu *c, bool c16) {
    static __thread u16 lo; const char *s = P(char, 1); u64 n = arg(c, 2); u32 cp = 0;
    if (c16 && lo) { if (arg(c, 0)) *P(u16, 0) = lo; lo = 0; return (u64)-3; }
    if (!s) return 0;
    int k = utf8_len((const u8 *)s, n, &cp);
    if (k < 0) { ERR = W_EILSEQ; return NEG; }
    if (!k) return (u64)-2;
    if (c16 && cp > 0xffff) { lo = (u16)(0xdc00 | (cp & 0x3ff)); cp = 0xd800 + ((cp - 0x10000) >> 10); }
    if (arg(c, 0)) { if (c16) *P(u16, 0) = (u16)cp; else *P(u32, 0) = cp; }
    return cp ? (u64)k : 0;
}
FN(mbrtoc16) { return mbrtoc(c, true); }
FN(mbrtoc32) { return mbrtoc(c, false); }

// ======================== bộ nhớ ========================
static u64 mem_ret(void *p) { if (!p) ERR = W_ENOMEM; return (u64)p; }
// Như Windows, malloc của CRT dùng chung heap với HeapAlloc (GetProcessHeap). Khối mà chính engine xin bằng malloc của máy rồi đưa cho
// chương trình (chuỗi _strdup, getcwd...) vẫn trả được ở đây: nhãn của khối cho biết nó là loại nào.
static u64 any_size(void *p) { u64 n = proc_size(p); return n == ~0ull ? malloc_usable_size(p) : n; }
static void any_free(void *p) { if (proc_size(p) == ~0ull) free(p); else proc_free(p); }
static void *any_realloc(void *p, u64 n) { return !p ? proc_alloc(n, false) : proc_size(p) == ~0ull ? realloc(p, n) : proc_realloc(p, n); }
FN(malloc) { u64 n = arg(c, 0); return mem_ret(proc_alloc(n ? n : 1, false)); } // malloc(0) là khối một byte
FN(calloc) { u64 n; return mem_ret(__builtin_mul_overflow(arg(c, 0), arg(c, 1), &n) || (wow_on && n >> 32) ? NULL : proc_alloc(n ? n : 1, true)); }
FN(realloc) { void *p = P(void, 0); u64 n = arg(c, 1); if (p && !n) { any_free(p); return 0; } return mem_ret(any_realloc(p, n)); }
FN(free) { any_free(P(void, 0)); return 0; }
FN(_msize) { void *p = P(void, 0); if (!p) { ERR = W_EINVAL; return NEG; } return any_size(p); }
extern bool proc_resize(void *p, u64 n);
FN(_expand) { void *p = P(void, 0); return p && arg(c, 1) <= any_size(p) && (proc_size(p) == ~0ull || proc_resize(p, arg(c, 1) ? arg(c, 1) : 1)) ? (u64)p : 0; }
FN(_recalloc) {
    char *p = P(char, 0); u64 n;
    if (__builtin_mul_overflow(arg(c, 1), arg(c, 2), &n)) { ERR = W_ENOMEM; return 0; }
    size_t old = p ? any_size(p) : 0;
    if (p && !n) { any_free(p); return 0; }
    p = any_realloc(p, n);
    if (p && n > old) memset(p + old, 0, n - old);
    return mem_ret(p);
}
// Khối căn lề: ngay trước con trỏ cất địa chỉ gốc và cỡ
typedef struct { void *raw; size_t size; } AlignHead;
static void *al_alloc(size_t n, size_t al, size_t off) {
    if (!al || (al & (al - 1)) || (off && off >= n)) { ERR = W_EINVAL; return NULL; }
    if (al < 16) al = 16;
    if (n > SIZE_MAX - al - sizeof(AlignHead)) { ERR = W_ENOMEM; return NULL; }
    char *raw = malloc(n + al + sizeof(AlignHead));
    if (!raw) { ERR = W_ENOMEM; return NULL; }
    u64 p = (((u64)raw + sizeof(AlignHead) + off + al - 1) & ~(u64)(al - 1)) - off;
    AlignHead h = { raw, n };
    memcpy((char *)p - sizeof h, &h, sizeof h);
    return (void *)p;
}
static AlignHead al_head(void *p) { AlignHead h; memcpy(&h, (char *)p - sizeof h, sizeof h); return h; }
static void al_free(void *p) { if (p) free(al_head(p).raw); }
static void *al_realloc(void *p, size_t n, size_t al, size_t off, bool zero) {
    if (!p) { void *q = al_alloc(n, al, off); if (q && zero) memset(q, 0, n); return q; }
    if (!n) { al_free(p); return NULL; }
    size_t old = al_head(p).size;
    void *q = al_alloc(n, al, off);
    if (!q) return NULL;
    memcpy(q, p, MIN(old, n));
    if (zero && n > old) memset((char *)q + old, 0, n - old);
    al_free(p);
    return q;
}
FN(_aligned_malloc) { return (u64)al_alloc(arg(c, 0), arg(c, 1), 0); }
FN(_aligned_free) { al_free(P(void, 0)); return 0; }
FN(_aligned_realloc) { return (u64)al_realloc(P(void, 0), arg(c, 1), arg(c, 2), 0, false); }
static u64 al_recalloc(Cpu *c, size_t offset) {
    u64 n;
    if (__builtin_mul_overflow(arg(c, 1), arg(c, 2), &n)) { ERR = W_ENOMEM; return 0; }
    return (u64)al_realloc(P(void, 0), n, arg(c, 3), offset, true);
}
FN(_aligned_recalloc) { return al_recalloc(c, 0); }
FN(_aligned_offset_malloc) { return (u64)al_alloc(arg(c, 0), arg(c, 1), arg(c, 2)); }
FN(_aligned_offset_realloc) { return (u64)al_realloc(P(void, 0), arg(c, 1), arg(c, 2), arg(c, 3), false); }
FN(_aligned_offset_recalloc) { return al_recalloc(c, arg(c, 4)); }
FN(_aligned_msize) { return al_head(P(void, 0)).size; }
FN(_heapchk) { return (u64)-2; }  // _HEAPOK
FN(_heapwalk) { return (u64)-5; } // _HEAPEND
FN(_get_heap_handle) { return K32("GetProcessHeap", 0); }

FN(memcpy) { return (u64)memmove(P(void, 0), P(void, 1), arg(c, 2)); } // bản của msvcrt chịu được vùng chồng nhau
FN(memset) { return (u64)memset(P(void, 0), I32(1), arg(c, 2)); }
static u64 sign(i64 v) { return (u64)(i64)((v > 0) - (v < 0)); }
FN(memcmp) { return sign(memcmp(P(void, 0), P(void, 1), arg(c, 2))); }
FN(memchr) { return (u64)memchr(P(void, 0), I32(1), arg(c, 2)); }
FN(_memicmp) { const u8 *a = P(u8, 0), *b = P(u8, 1); for (u64 n = arg(c, 2); n--; a++, b++) { int x = (int)uni_lower(*a & 127) | (*a & 128), y = (int)uni_lower(*b & 127) | (*b & 128); if (x != y) return sign(x - y); } return 0; }
FN(_memccpy) { return (u64)memccpy(P(void, 0), P(void, 1), I32(2), arg(c, 3)); }
static u64 mem_s(Cpu *c, size_t unit) {
    void *d = P(void, 0); const void *s = P(void, 2); u64 cap = arg(c, 1), n = arg(c, 3);
    if (!n) return 0;
    if (!d) { crt_invalid(c, W_EINVAL); return W_EINVAL; }
    if (!s || cap < n) { memset(d, 0, cap * unit); int e = s ? W_ERANGE : W_EINVAL; crt_invalid(c, e); return (u64)e; }
    memmove(d, s, n * unit);
    return 0;
}
FN(memcpy_s) { return mem_s(c, 1); }
FN(wmemcpy_s) { return mem_s(c, 2); }
FN(_swab) { char *s = P(char, 0), *d = P(char, 1); for (int n = I32(2); n > 1; n -= 2, s += 2, d += 2) { char a = s[0], b = s[1]; d[0] = b; d[1] = a; } return 0; }

// ======================== chuỗi: phần chỉ có một bản, hoặc bản hẹp nhờ libc ========================
FN(strlen) { return strlen(P(char, 0)); }
FN(strcpy) { return (u64)strcpy(P(char, 0), P(char, 1)); }
FN(strcat) { return (u64)strcat(P(char, 0), P(char, 1)); }
FN(strcmp) { return sign(strcmp(P(char, 0), P(char, 1))); }
FN(strncmp) { return sign(strncmp(P(char, 0), P(char, 1), arg(c, 2))); }
FN(strncpy) { size_t n = arg(c, 2), k = strnlen(P(char, 1), n); char *d = P(char, 0); memcpy(d, P(char, 1), k); memset(d + k, 0, n - k); return (u64)d; }
FN(strncat) { char *d = P(char, 0), *e = d + strlen(d); size_t k = strnlen(P(char, 1), arg(c, 2)); memcpy(e, P(char, 1), k); e[k] = 0; return (u64)d; }
FN(strchr) { return (u64)strchr(P(char, 0), I32(1)); }
FN(strrchr) { return (u64)strrchr(P(char, 0), I32(1)); }
FN(strstr) { return (u64)strstr(P(char, 0), P(char, 1)); }
FN(strspn) { return strspn(P(char, 0), P(char, 1)); }
FN(strcspn) { return strcspn(P(char, 0), P(char, 1)); }
FN(strpbrk) { return (u64)strpbrk(P(char, 0), P(char, 1)); }
FN(wcslen) { return wlen(P(u16, 0)); }
FN(wcscpy) { u16 *d = P(u16, 0); memmove(d, P(u16, 1), (wlen(P(u16, 1)) + 1) * 2); return (u64)d; }
FN(wcscat) { u16 *d = P(u16, 0); memmove(d + wlen(d), P(u16, 1), (wlen(P(u16, 1)) + 1) * 2); return (u64)d; }
static u64 wcmp(const u16 *a, const u16 *b, u64 n) { for (; n; n--, a++, b++) { if (*a != *b) return *a < *b ? NEG : 1; if (!*a) break; } return 0; }
FN(wcscmp) { return wcmp(P(u16, 0), P(u16, 1), NEG); }
FN(wcsncmp) { return wcmp(P(u16, 0), P(u16, 1), arg(c, 2)); }
FN(wcsncpy) { u16 *d = P(u16, 0); const u16 *s = P(u16, 1); u64 n = arg(c, 2), i = 0; for (; i < n && s[i]; i++) d[i] = s[i]; for (; i < n; i++) d[i] = 0; return (u64)d; }
FN(wcsncat) { u16 *d = P(u16, 0), *e = d + wlen(d); const u16 *s = P(u16, 1); for (u64 n = arg(c, 2); n && *s; n--) *e++ = *s++; *e = 0; return (u64)d; }
static const u16 *wfind(const u16 *s, u16 ch) { for (;; s++) { if (*s == ch) return s; if (!*s) return NULL; } }
FN(wcschr) { return (u64)wfind(P(u16, 0), (u16)arg(c, 1)); }
FN(wcsrchr) { const u16 *s = P(u16, 0), *r = NULL; u16 ch = (u16)arg(c, 1); for (;; s++) { if (*s == ch) r = s; if (!*s) return (u64)r; } }
FN(wcsstr) {
    const u16 *a = P(u16, 0), *b = P(u16, 1); size_t n = wlen(b);
    if (!n) return (u64)a;
    for (; (a = wfind(a, *b)); a++) if (!wcmp(a, b, n)) return (u64)a;
    return 0;
}
FN(wcsspn) { const u16 *s = P(u16, 0), *p = s; while (*p && wfind(P(u16, 1), *p)) p++; return (u64)(p - s); }
static const u16 *wbrk(const u16 *s, const u16 *set) { while (*s && !wfind(set, *s)) s++; return s; }
FN(wcscspn) { return (u64)(wbrk(P(u16, 0), P(u16, 1)) - P(u16, 0)); }
FN(wcspbrk) { const u16 *r = wbrk(P(u16, 0), P(u16, 1)); return *r ? (u64)r : 0; }
FN(__strncnt) { return strnlen(P(char, 0), arg(c, 1)); }

static size_t mb_step(const u8 *s, size_t left) {
    if (!left) return 0;
    if (crt_codepage == 65001) {
        u32 ch;
        int n = utf8_len(s, left, &ch);
        return n < 0 ? 1 : (size_t)n;
    }
    if (!nls_lead(crt_codepage, *s)) return 1;
    return left < 2 ? 0 : s[1] ? 2 : 1;
}
static size_t mb_count(const u8 *s, size_t bytes, size_t chars, bool count_bytes) {
    size_t i = 0, n = 0;
    while (n < chars && i < bytes && s[i]) {
        size_t k = mb_step(s+i, bytes-i);
        if (!k) break;
        i += k; n++;
    }
    return count_bytes ? i : n;
}
FN(_mbclen) { return mb_step(P(u8, 0), 4); }
FN(_mbslen) { return mb_count(P(u8, 0), SIZE_MAX, SIZE_MAX, false); }
FN(_mbsnccnt) { return mb_count(P(u8, 0), arg(c, 1), SIZE_MAX, false); }
FN(_mbsnbcnt) { return mb_count(P(u8, 0), SIZE_MAX, arg(c, 1), true); }
FN(_mbsinc) { return arg(c, 0) + crt__mbclen(c); }
FN(_mbsdec) {
    u8 *s = P(u8, 0), *end = P(u8, 1), *prev = NULL;
    while (s < end) { prev = s; s += mb_step(s, 4); }
    return (u64)prev;
}
FN(_mbsnextc) {
    u8 *s = P(u8, 0); u32 val = 0;
    for (size_t i = 0, n = mb_step(s, 4); i < n; i++) val = val << 8 | s[i];
    return val;
}
FN(_mbsninc) { return arg(c, 0) + crt__mbsnbcnt(c); }
FN(_ismbblead) { return nls_lead(crt_codepage, (u8)arg(c, 0)); }
FN(_mbccpy) { memmove(P(u8, 0), P(u8, 1), mb_step(P(u8, 1), 4)); return 0; }

// ---- _itoa, strtol và các bản rộng: sinh từ phần cuối tệp ----
#define CH char
#define UCH u8
#define N(a, w) a
#include "nt_crt.c"
#undef CH
#undef UCH
#undef N
#define CH u16
#define UCH u16
#define N(a, w) w
#define WIDE
#include "nt_crt.c"
#undef CH
#undef UCH
#undef N

static bool search_env(const char *f, const char *var, char *out) { // out cần PMAX
    char h[PMAX] = "";
    path_host(f, h, sizeof h);
    if (h[0] && !access(h, F_OK)) { snprintf(out, PMAX, "%s", f); return true; }
    const char *e = crt_env(var);
    while (e && *e) {
        size_t n = strcspn(e, ";");
        snprintf(out, PMAX, "%.*s\\%s", (int)n, e, f);
        h[0] = 0; path_host(out, h, sizeof h);
        if (h[0] && !access(h, F_OK)) return true;
        e += n; e += *e == ';';
    }
    *out = 0;
    ERR = W_ENOENT;
    return false;
}
static u64 searchenv_(Cpu *c, bool w, bool safe) {
    char f[1024], v[256], t[PMAX]; void *out = P(void, 2); u64 cap = safe ? arg(c, 3) : 260;
    if (!arg(c, 0) || !arg(c, 1) || !out || !cap) { crt_invalid(c, W_EINVAL); return W_EINVAL; }
    if (w) { w2a(P(u16, 0), -1, f, sizeof f); w2a(P(u16, 1), -1, v, sizeof v); } else { snprintf(f, sizeof f, "%s", P(char, 0)); snprintf(v, sizeof v, "%s", P(char, 1)); }
    bool ok = search_env(f, v, t);
    err_copy(out, cap, t, w);
    return ok ? 0 : W_ENOENT;
}
FN(_searchenv) { searchenv_(c, false, false); return 0; }
FN(_wsearchenv) { searchenv_(c, true, false); return 0; }
FN(_searchenv_s) { return searchenv_(c, false, true); }
FN(_wsearchenv_s) { return searchenv_(c, true, true); }

// ---- _ecvt, _fcvt, _gcvt ----
static char *do_cvt(double v, int n, int *dec, int *neg, bool f, char *out) {
    char t[400];
    *neg = signbit(v) != 0;
    v = fabs(v);
    if (n > 60) n = 60;
    if (f) {
        snprintf(t, sizeof t, "%.*f", n < 0 ? 0 : n, v);
        char *dot = strchr(t, '.'); size_t k = dot ? (size_t)(dot - t) : strlen(t);
        if (dot) memmove(dot, dot + 1, strlen(dot));
        char *p = t; *dec = (int)k;
        while (*p == '0' && p[1]) { p++; (*dec)--; }
        if (!strcmp(p, "0")) { *dec = 0; if (v == 0) p++; }
        strcpy(out, p);
    } else {
        if (n < 1) { *out = 0; *dec = 0; return out; }
        snprintf(t, sizeof t, "%.*e", n - 1, v);
        char *e = strchr(t, 'e'), *o = out;
        *dec = v == 0 ? 0 : atoi(e + 1) + 1;
        for (char *p = t; p < e; p++) if (*p != '.') *o++ = *p;
        *o = 0;
    }
    return out;
}
FN(_ecvt) { return (u64)do_cvt(argd(c, 0), I32(1), P(int, 2), P(int, 3), false, tls.cvt); }
FN(_fcvt) { return (u64)do_cvt(argd(c, 0), I32(1), P(int, 2), P(int, 3), true, tls.cvt); }
static u64 cvt_s(Cpu *c, bool f) { // (buf, cỡ, số, chữ số, dec, sign)
    char t[400]; char *out = P(char, 0); u64 cap = arg(c, 1);
    do_cvt(argd(c, 2), I32(3), P(int, 4), P(int, 5), f, t);
    if (!out || strlen(t) >= cap) { if (out && cap) *out = 0; crt_invalid(c, W_ERANGE); return W_ERANGE; }
    strcpy(out, t);
    return 0;
}
FN(_ecvt_s) { return cvt_s(c, false); }
FN(_fcvt_s) { return cvt_s(c, true); }
static void do_gcvt(double v, int n, char *out, size_t cap) {
    char t[400];
    if (!UCRT && n > 0 && n < 17 && isfinite(v)) { // msvcrt làm tròn hai lượt: 17 chữ số trước, rồi nửa lên
        char d[40]; snprintf(d, sizeof d, "%.16e", v);
        char *p = strchr(d, '.') + n, *x = strchr(d, 'e'); // chữ số bỏ đi đầu tiên
        if (p < x && *p == '5') { p[0] = '6'; v = strtod(d, NULL); }
    }
    snprintf(t, sizeof t, "%.*g", MIN(n, 60), v);
    char *e = strchr(t, 'e');
    if (e && strlen(e) == 4) { memmove(e + 3, e + 2, 3); e[2] = '0'; } // _gcvt luôn viết mũ 3 chữ số, kể cả ở ucrt
    if (!strchr(t, '.') && isfinite(v)) { size_t at = e ? (size_t)(e - t) : strlen(t); memmove(t + at + 1, t + at, strlen(t + at) + 1); t[at] = '.'; }
    snprintf(out, cap, "%s", t);
}
FN(_gcvt) { char *o = P(char, 2); do_gcvt(argd(c, 0), I32(1), o, 400); return (u64)o; }
FN(_gcvt_s) { do_gcvt(argd(c, 2), I32(3), P(char, 0), arg(c, 1)); return 0; }
FN(_atoldbl) { *P(double, 0) = strtod(P(char, 1), NULL); return 0; }
FN(_atodbl) { *P(double, 0) = strtod(P(char, 1), NULL); return 0; }
static _Atomic u32 count_output;
FN(_set_printf_count_output) { return atomic_exchange(&count_output, U32(0) != 0); }
FN(_get_printf_count_output) { return count_output; }
FN(_atoflt) { *P(float, 0) = strtof(P(char, 1), NULL); return 0; }

// ======================== toán ========================
// Lỗi kiểu Windows: tham số ngoài miền cho -nan(ind) và EDOM, tràn hay chia cho 0 cho ERANGE. NaN mặc định của ARM64 mang dấu dương nên phải sửa lại.
static __attribute__((noinline)) double math_err(double r, double a, double b) {
    if (isnan(a) || isnan(b)) { if (!UCRT) ERR = W_EDOM; return r; } // msvcrt coi NaN là ngoài miền
    if (isnan(r)) { ERR = W_EDOM; u64 ind = 0xfff8000000000000ull; memcpy(&r, &ind, 8); }
    else if (isfinite(a) && isfinite(b)) ERR = W_ERANGE;
    return r;
}
static inline double mcheck(double r, double a, double b) { return __builtin_expect(isfinite(r), 1) ? r : math_err(r, a, b); }
#define M1(n) FN(n) { double a = argd(c, 0); return retd(c, mcheck(n(a), a, 0)); } FN(n##f) { float a = argf(c, 0); return retf(c, (float)mcheck((double)n##f(a), (double)a, 0)); }
#define MQ(n) FN(n) { return retd(c, n(argd(c, 0))); } FN(n##f) { return retf(c, n##f(argf(c, 0))); } // không bao giờ báo lỗi, kể cả với NaN
#define M2(n) FN(n) { double a = argd(c, 0), b = argd(c, 1); return retd(c, mcheck(n(a, b), a, b)); } FN(n##f) { float a = argf(c, 0), b = argf(c, 1); return retf(c, (float)mcheck((double)n##f(a, b), (double)a, (double)b)); }
M1(acos) M1(asin) M1(atan) M1(cos) M1(cosh) M1(exp) MQ(fabs) M1(log) M1(log10) M1(sin) M1(sinh) M1(sqrt) M1(tan) M1(tanh) MQ(ceil) MQ(floor) M1(trunc) M1(round)
M1(acosh) M1(asinh) M1(atanh) M1(cbrt) M1(erf) M1(erfc) M1(exp2) M1(expm1) M1(lgamma) M1(log1p) M1(log2) M1(logb) M1(tgamma)
M2(atan2) M2(fmod) M2(hypot) M2(copysign) M2(fdim) M2(fmax) M2(fmin) M2(remainder)
static double tiny(double r, bool lost) { if (__builtin_expect(lost, 0)) ERR = W_ERANGE; return r; } // kết quả tụt xuống 0 hay dưới chuẩn cũng là lỗi tầm
FN(pow) { double a = argd(c, 0), b = argd(c, 1), r = pow(a, b); return retd(c, r == 0 ? tiny(r, !wow_on && a != 0 && isfinite(a) && isfinite(b)) : mcheck(r, a, b)); }
FN(powf) { float a = argf(c, 0), b = argf(c, 1), r = powf(a, b); return retf(c, r == 0 ? (float)tiny((double)r, a != 0 && isfinite(a) && isfinite(b)) : (float)mcheck((double)r, (double)a, (double)b)); }
FN(nextafter) { double a = argd(c, 0), b = argd(c, 1), r = nextafter(a, b); return retd(c, tiny(mcheck(r, a, b), a != b && fabs(r) < 0x1p-1022)); }
FN(nextafterf) { float a = argf(c, 0), b = argf(c, 1), r = nextafterf(a, b); return retf(c, (float)tiny(mcheck((double)r, (double)a, (double)b), a != b && fabsf(r) < 0x1p-126f)); }
static double by_mode(Cpu *c, double v) { switch (c->mxcsr >> 13 & 3) { case 1: return floor(v); case 2: return ceil(v); case 3: return trunc(v); default: return rint(v); } } // chế độ làm tròn của chương trình
static float by_modef(Cpu *c, float v) { switch (c->mxcsr >> 13 & 3) { case 1: return floorf(v); case 2: return ceilf(v); case 3: return truncf(v); default: return rintf(v); } }
FN(rint) { return retd(c, by_mode(c, argd(c, 0))); }
FN(rintf) { return retf(c, by_modef(c, argf(c, 0))); }
static u64 to_int(double v, bool wide) { // ngoài tầm: số nguyên "không xác định" như lệnh cvtsd2si
    if (wide) return v >= -0x1p63 && v < 0x1p63 ? (u64)(i64)v : 1ull << 63;
    return v >= -0x1p31 && v < 0x1p31 ? (u64)(i64)v : (u64)(i64)INT32_MIN;
}
FN(lrint) { return to_int(by_mode(c, argd(c, 0)), false); }
FN(lrintf) { return to_int(by_modef(c, argf(c, 0)), false); }
FN(llrint) { return to_int(by_mode(c, argd(c, 0)), true); }
FN(llrintf) { return to_int(by_modef(c, argf(c, 0)), true); }
FN(lround) { return to_int(round(argd(c, 0)), false); }
FN(lroundf) { return to_int(roundf(argf(c, 0)), false); }
FN(llround) { return to_int(round(argd(c, 0)), true); }
FN(llroundf) { return to_int(roundf(argf(c, 0)), true); }
FN(frexp) { int e = 0; double v = frexp(argd(c, 0), &e); *P(int, 1) = e; return retd(c, v); }
FN(ldexp) { double a = argd(c, 0), r = ldexp(a, I32(1)); if (r == 0 && a != 0) ERR = W_ERANGE; return retd(c, mcheck(r, a, 0)); }
FN(scalbnf) { return retf(c, scalbnf(argf(c, 0), I32(1))); }
FN(modf) { double ip, v = modf(argd(c, 0), &ip); *P(double, 1) = ip; return retd(c, v); }
FN(modff) { float ip, v = modff(argf(c, 0), &ip); *P(float, 1) = ip; return retf(c, v); }
FN(fma) { return retd(c, fma(argd(c, 0), argd(c, 1), argd(c, 2))); }
FN(fmaf) { return retf(c, fmaf(argf(c, 0), argf(c, 1), argf(c, 2))); }
FN(remquo) { int q; double v = remquo(argd(c, 0), argd(c, 1), &q); *P(int, 2) = q; return retd(c, v); }
FN(remquof) { int q; float v = remquof(argf(c, 0), argf(c, 1), &q); *P(int, 2) = q; return retf(c, v); }
FN(nexttowardf) { return retf(c, nexttowardf(argf(c, 0), argd(c, 1))); }
static int ilog(double v) { return v == 0 ? INT32_MIN : !isfinite(v) ? INT32_MAX : ilogb(v); }
FN(ilogb) { return (u64)(i64)ilog(argd(c, 0)); }
FN(ilogbf) { return (u64)(i64)ilog((double)argf(c, 0)); }
FN(nan) { return retd(c, NAN); }
FN(nanf) { return retf(c, NAN); }
FN(_chgsign) { return retd(c, -argd(c, 0)); }
FN(_chgsignf) { return retf(c, -argf(c, 0)); }
FN(_j0) { return retd(c, j0(argd(c, 0))); }
FN(_j1) { return retd(c, j1(argd(c, 0))); }
FN(_jn) { return retd(c, jn(I32(0), argd(c, 1))); }
FN(_y0) { return retd(c, y0(argd(c, 0))); }
FN(_y1) { return retd(c, y1(argd(c, 0))); }
FN(_yn) { return retd(c, yn(I32(0), argd(c, 1))); }
FN(_cabs) { double *z = P(double, 0); return retd(c, hypot(z[0], z[1])); } // struct 16 byte truyền bằng con trỏ
FN(_finite) { return isfinite(argd(c, 0)) != 0; }
FN(_finitef) { return isfinite(argf(c, 0)) != 0; }
FN(_isnan) { return isnan(argd(c, 0)) != 0; }
FN(_isnanf) { return isnan(argf(c, 0)) != 0; }
static u64 fp_class(double v, bool snan) {
    bool n = signbit(v);
    switch (fpclassify(v)) {
    case FP_NAN: return snan ? 1 : 2;
    case FP_INFINITE: return n ? 4 : 0x200;
    case FP_ZERO: return n ? 0x20 : 0x40;
    case FP_SUBNORMAL: return n ? 0x10 : 0x80;
    default: return n ? 8 : 0x100;
    }
}
FN(_fpclass) { u64 b = c->x[0].q[0]; return fp_class(argd(c, 0), !(b >> 51 & 1)); }
FN(_fpclassf) {
    float v = argf(c, 0);
    if (fpclassify(v) == FP_SUBNORMAL) return signbit(v) ? 0x10 : 0x80;
    return fp_class((double)v, !(c->x[0].d[0] >> 22 & 1));
}
#define DCLASS(v) ({ int k_ = fpclassify(v); (u64)(i64)(k_ == FP_INFINITE ? 1 : k_ == FP_NAN ? 2 : k_ == FP_ZERO ? 0 : k_ == FP_SUBNORMAL ? -2 : -1); })
FN(_dclass) { return DCLASS(argd(c, 0)); }
FN(_fdclass) { return DCLASS(argf(c, 0)); }
FN(_dtest) { return DCLASS(*P(double, 0)); }
FN(_fdtest) { return DCLASS(*P(float, 0)); }
FN(_dsign) { return signbit(argd(c, 0)) ? 0x8000 : 0; }
FN(_fdsign) { return signbit(argf(c, 0)) ? 0x8000 : 0; }
static u64 fp_order(double a, double b) { return a < b ? 1 : a == b ? 2 : a > b ? 4 : 0; }
FN(_dpcomp) { return fp_order(argd(c, 0), argd(c, 1)); }
FN(_fdpcomp) { return fp_order((double)argf(c, 0), (double)argf(c, 1)); }

FN(abs) { i32 v = I32(0); return (u32)(v < 0 ? 0 - (u32)v : (u32)v); }
FN(llabs) { i64 v = (i64)arg(c, 0); return v < 0 ? 0 - (u64)v : (u64)v; }
FN(div) { i32 a = I32(0), b = I32(1); u32 q = b == -1 ? 0 - (u32)a : (u32)(a / b), r = b == -1 ? 0 : (u32)(a % b); return q | (u64)r << 32; }
FN(lldiv) { i64 *o = P(i64, 0), a = (i64)arg(c, 1), b = (i64)arg(c, 2); o[0] = b == -1 ? (i64)(0 - (u64)a) : a / b; o[1] = b == -1 ? 0 : a % b; return (u64)o; } // 16 byte: trả qua con trỏ ẩn
FN(_rotl) { u32 v = U32(0), n = U32(1) & 31; return n ? v << n | v >> (32 - n) : v; }
FN(_rotr) { u32 v = U32(0), n = U32(1) & 31; return n ? v >> n | v << (32 - n) : v; }
FN(_rotl64) { u64 v = arg(c, 0), n = U32(1) & 63; return n ? v << n | v >> (64 - n) : v; }
FN(_rotr64) { u64 v = arg(c, 0), n = U32(1) & 63; return n ? v >> n | v << (64 - n) : v; }
FN(_byteswap_ushort) { return __builtin_bswap16((u16)arg(c, 0)); }
FN(_byteswap_ulong) { return __builtin_bswap32(U32(0)); }
FN(_byteswap_uint64) { return __builtin_bswap64(arg(c, 0)); }

// ---- từ điều khiển số thực: dịch qua lại với MXCSR ----
static u32 cw_get(Cpu *c) {
    u32 m = c->mxcsr, v = (m >> 13 & 3) << 8;
    if (m & 1 << 7) v |= 0x10;
    if (m & 1 << 8) v |= 0x80000;
    if (m & 1 << 9) v |= 8;
    if (m & 1 << 10) v |= 4;
    if (m & 1 << 11) v |= 2;
    if (m & 1 << 12) v |= 1;
    u32 z = m & 0x8040;
    return v | (z == 0x8040 ? 0x01000000 : z == 0x40 ? 0x02000000 : z == 0x8000 ? 0x03000000 : 0);
}
u32 get_mxcsr(Cpu *c);                          // interp.c: gom cả cờ lỗi còn nằm ở FPU của máy
static void cw_set(Cpu *c, u32 v) {
    u32 m = get_mxcsr(c) & 0x3f, d = v & 0x03000000;
    m |= (v >> 8 & 3) << 13;
    m |= (v & 0x10 ? 1 << 7 : 0) | (v & 0x80000 ? 1 << 8 : 0) | (v & 8 ? 1 << 9 : 0) | (v & 4 ? 1 << 10 : 0) | (v & 2 ? 1 << 11 : 0) | (v & 1 ? 1 << 12 : 0);
    m |= d == 0x01000000 ? 0x8040 : d == 0x02000000 ? 0x40 : d == 0x03000000 ? 0x8000 : 0;
    set_mxcsr(c, m);
}
static u32 cw_change(Cpu *c, u32 v, u32 mask) { mask &= 0x0308031f; if (mask) cw_set(c, (cw_get(c) & ~mask) | (v & mask)); return cw_get(c); }
FN(_controlfp) { return cw_change(c, U32(0), U32(1) & ~0x80000u); } // riêng hàm này không đụng tới cờ DENORMAL
FN(_control87) { return cw_change(c, U32(0), U32(1)); }
FN(_controlfp_s) { u32 *o = P(u32, 0), r = cw_change(c, U32(1), U32(2) & ~0x80000u); if (o) *o = r; return 0; }
static u32 sw_get(Cpu *c) { u32 m = get_mxcsr(c) | (wow_on ? c->fsw & 0x3f : 0); return (m & 1 ? 0x10 : 0) | (m & 2 ? 0x80000 : 0) | (m & 4 ? 8 : 0) | (m & 8 ? 4 : 0) | (m & 16 ? 2 : 0) | (m & 32 ? 1 : 0); }
FN(_statusfp) { return sw_get(c); }
static void sw_drop(Cpu *c, u32 bits) { get_mxcsr(c); set_mxcsr(c, c->mxcsr & ~bits); if (wow_on) c->fsw &= (u16)~(bits | 0x80c0); } // bản 32 bit còn tính bằng x87
FN(_clearfp) { u32 r = sw_get(c); sw_drop(c, 0x3f); return r; }
FN(_fpreset) { set_mxcsr(c, 0x1f80); x87_reset(c); return 0; }
FN(fegetround) { return cw_get(c) & 0x300; }
FN(fesetround) { u32 r = U32(0); if (r & ~0x300u) return 1; cw_change(c, r, 0x300); return 0; }
FN(fegetenv) { u32 *e = P(u32, 0); e[0] = cw_get(c); e[1] = sw_get(c); return 0; }
static u32 sw_bits(u32 s) { return (s & 0x10 ? 1 : 0) | (s & 0x80000 ? 2 : 0) | (s & 8 ? 4 : 0) | (s & 4 ? 8 : 0) | (s & 2 ? 16 : 0) | (s & 1 ? 32 : 0); }
FN(fesetenv) { u32 *e = P(u32, 0); cw_set(c, e[0]); set_mxcsr(c, (c->mxcsr & ~0x3fu) | sw_bits(e[1])); return 0; }
FN(feholdexcept) { u32 *e = P(u32, 0); e[0] = cw_get(c); e[1] = sw_get(c); sw_drop(c, 0x3f); set_mxcsr(c, (c->mxcsr & ~0x3fu) | 0x1f80); return 0; }
FN(fetestexcept) { return sw_get(c) & U32(0); }
FN(fegetexceptflag) { *P(u32, 0) = sw_get(c) & U32(1); return 0; }
FN(fesetexceptflag) { u32 m = sw_bits(U32(1)); get_mxcsr(c); set_mxcsr(c, (c->mxcsr & ~m) | (sw_bits(*P(u32, 0)) & m)); return 0; }
FN(feclearexcept) { sw_drop(c, sw_bits(U32(0))); return 0; }
FN(feraiseexcept) { get_mxcsr(c); set_mxcsr(c, c->mxcsr | sw_bits(U32(0))); return 0; }
FN(feupdateenv) { u32 *e = P(u32, 0), now = sw_get(c); cw_set(c, e[0]); set_mxcsr(c, (c->mxcsr & ~0x3fu) | sw_bits(e[1] | now)); return 0; }

// ======================== số ngẫu nhiên, sắp xếp, tìm ========================
FN(srand) { tls.rnd = U32(0); return 0; }
FN(rand) { tls.rnd = tls.rnd * 214013u + 2531011u; return tls.rnd >> 16 & 0x7fff; }
FN(rand_s) {
    u32 *o = P(u32, 0);
    if (!o) { crt_invalid(c, W_EINVAL); return W_EINVAL; }
    if (syscall(SYS_getrandom, o, 4, 0) != 4) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); *o = (u32)t.tv_nsec * 2654435761u; }
    return 0;
}
// qsort, bsearch, _lfind, _lsearch là mã Windows nằm trong nt_crt_khach.h (nguồn: guest/xep.c), không có bản C ở đây.
// Bảng gỡ khung của chúng phải được khai trước khi hàm so sánh ném ngoại lệ đi qua.
static void exc_start(void);
static void khach_start(Cpu *c) {
    static _Atomic bool done;
    if (atomic_exchange(&done, true)) return;
    exc_start();
    K32("RtlAddFunctionTable", (u64)khach_code + KHACH_PDATA, KHACH_COUNT, (u64)khach_code);
}

// ======================== thời gian ========================
static const char *const day_name[] = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };
static const char *const mon_name[] = { "January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December" };
static char tz_std[64] = "PST", tz_dst[64] = "PDT"; static char *var_tzname[2] = { tz_std, tz_dst };
static i32 var_timezone = 28800, var_daylight = 1, var_dstbias = -3600;
// Biến TZ của chương trình ("EST5EDT", "<tên>[+-]giờ[:phút[:giây]][<tên giờ mùa hè>]"). Có nó thì CRT bỏ qua múi giờ của máy và dùng luật giờ mùa hè của Mỹ
static struct { bool on, dst; i32 west; } tz_own;
static bool tz_parse(const char *s) {
    if (!s || strlen(s) < 4) return false;
    char name[4]; i32 v = 0, unit = 3600; bool neg;
    memcpy(name, s, 3); name[3] = 0; s += 3;
    neg = *s == '-'; if (neg || *s == '+') s++;
    if (*s < '0' || *s > '9') return false;
    for (; unit; unit = unit == 3600 ? 60 : unit == 60 ? 1 : 0) { v += (i32)strtol(s, (char **)&s, 10) * unit; if (*s != ':') break; s++; }
    tz_own.west = neg ? -v : v; tz_own.dst = *s != 0;
    strcpy(tz_std, name); snprintf(tz_dst, sizeof tz_dst, "%.3s", s);
    return true;
}
static i64 day_count(int y, int m, int d) { y -= m <= 2; i64 era = (y >= 0 ? y : y - 399) / 400; int yoe = (int)(y - era * 400), doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1; return era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468; }
static bool tz_summer(i64 std) { // std: giây tính theo giờ chuẩn của nơi đó
    time_t v = std; struct tm h; gmtime_r(&v, &h);
    int y = h.tm_year + 1900; i64 a, b;
    if (!tz_own.dst || y < 1967) return false;
#define SUNDAY(m, d) ({ i64 q = day_count(y, m, d); q + (6 * (q + 4)) % 7; }) // chủ nhật đầu tiên từ ngày này; 1970-01-01 là thứ năm
    if (y >= 2007) { a = SUNDAY(3, 8); b = SUNDAY(11, 1); } else { a = y < 1987 ? SUNDAY(4, 24) : SUNDAY(4, 1); b = SUNDAY(10, 25); }
#undef SUNDAY
    return std >= a * 86400 + 7200 && std < b * 86400 + 3600;
}
static bool local_split(i64 t, struct tm *h) {
    time_t v = t;
    if (!tz_own.on) return localtime_r(&v, h) != NULL;
    v -= tz_own.west; bool dst = tz_summer(v);
    if (dst) v += 3600;
    if (!gmtime_r(&v, h)) return false;
    h->tm_isdst = dst;
    return true;
}
static i64 local_join(struct tm *h) {
    if (!tz_own.on) return mktime(h);
    int want = h->tm_isdst; i64 v = timegm(h);
    if (want > 0 || (want < 0 && tz_summer(v - 3600))) v -= 3600;
    v += tz_own.west;
    return local_split(v, h) ? v : -1;
}
static void do_tzset(void) {
    tz_own.on = tz_parse(crt_env("TZ"));
    if (tz_own.on) { var_timezone = tz_own.west; var_daylight = tz_own.dst; var_dstbias = tz_own.dst ? -3600 : 0; return; }
    tzset();
    var_timezone = (i32)timezone; var_daylight = daylight; var_dstbias = daylight ? -3600 : 0;
    snprintf(tz_std, sizeof tz_std, "%.63s", tzname[0]); snprintf(tz_dst, sizeof tz_dst, "%.63s", tzname[1]);
}
static void tm_out(i32 *o, const struct tm *t) { o[0] = t->tm_sec; o[1] = t->tm_min; o[2] = t->tm_hour; o[3] = t->tm_mday; o[4] = t->tm_mon; o[5] = t->tm_year; o[6] = t->tm_wday; o[7] = t->tm_yday; o[8] = t->tm_isdst; }
static struct tm tm_in(const i32 *o) { return (struct tm){ .tm_sec = o[0], .tm_min = o[1], .tm_hour = o[2], .tm_mday = o[3], .tm_mon = o[4], .tm_year = o[5], .tm_wday = o[6], .tm_yday = o[7], .tm_isdst = o[8] }; }
static i64 now(void) { return time(NULL); }
FN(_time64) { i64 t = now(); if (arg(c, 0)) *P(i64, 0) = t; return (u64)t; }
FN(_time32) { i32 t = (i32)now(); if (arg(c, 0)) *P(i32, 0) = t; return (u32)t; }
FN(clock) { // từ lúc tiến trình bắt đầu, theo đồng hồ thật chứ không phải giờ CPU
    static i64 zero; struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    i64 v = t.tv_sec * 1000 + t.tv_nsec / 1000000;
    if (!zero) { struct timespec p; clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &p); zero = v - (p.tv_sec * 1000 + p.tv_nsec / 1000000); }
    return (u32)(v - zero);
}
FN(difftime) { return retd(c, (double)((i64)arg(c, 0) - (i64)arg(c, 1))); }
FN(_difftime32) { return retd(c, (double)((i64)I32(0) - I32(1))); }
static int split_time(i32 *o, i64 t, bool utc) {
    struct tm h; time_t v = t;
    if (t < (utc ? -43200 : 0) || t > 32536850399ll || !(utc ? gmtime_r(&v, &h) != NULL : local_split(t, &h))) { memset(o, 0xff, 36); return ERR = W_EINVAL; }
    tm_out(o, &h);
    if (t < 0) o[6] = 4; // CRT Windows chia cụt về 0 nên ngày trước 1970 vẫn ra thứ năm
    return 0;
}
static u64 tm_api(Cpu *c, i64 t, bool utc) { (void)c; return split_time(tls.tm, t, utc) ? 0 : (u64)tls.tm; }
FN(_gmtime64) { return arg(c, 0) ? tm_api(c, *P(i64, 0), true) : 0; }
FN(_gmtime32) { return arg(c, 0) ? tm_api(c, *P(i32, 0), true) : 0; }
FN(_localtime64) { return arg(c, 0) ? tm_api(c, *P(i64, 0), false) : 0; }
FN(_localtime32) { return arg(c, 0) ? tm_api(c, *P(i32, 0), false) : 0; }
FN(_gmtime64_s) { return arg(c, 0) && arg(c, 1) ? (u64)split_time(P(i32, 0), *P(i64, 1), true) : W_EINVAL; }
FN(_gmtime32_s) { return arg(c, 0) && arg(c, 1) ? (u64)split_time(P(i32, 0), *P(i32, 1), true) : W_EINVAL; }
FN(_localtime64_s) { return arg(c, 0) && arg(c, 1) ? (u64)split_time(P(i32, 0), *P(i64, 1), false) : W_EINVAL; }
FN(_localtime32_s) { return arg(c, 0) && arg(c, 1) ? (u64)split_time(P(i32, 0), *P(i32, 1), false) : W_EINVAL; }
static u64 mk(Cpu *c, bool utc, bool t32) {
    i32 *o = P(i32, 0);
    if (!o) { crt_invalid(c, W_EINVAL); return NEG; }
    struct tm h = tm_in(o);
    if (utc) h.tm_isdst = 0;
    i64 t = utc ? timegm(&h) : local_join(&h);
    if (t < 0 || (t32 && t > INT32_MAX)) { ERR = W_EINVAL; return NEG; }
    tm_out(o, &h);
    return (u64)t;
}
FN(_mktime64) { return mk(c, false, false); }
FN(_mktime32) { return mk(c, false, true); }
FN(_mkgmtime64) { return mk(c, true, false); }
FN(_mkgmtime32) { return mk(c, true, true); }
static bool tm_ok(const i32 *t) { return t[4] >= 0 && t[4] < 12 && t[6] >= 0 && t[6] < 7 && t[3] >= 0 && t[3] < 32 && t[2] >= 0 && t[2] < 24 && t[1] >= 0 && t[1] < 60 && t[0] >= 0 && t[0] <= 60 && t[5] >= 0 && t[5] < 8100; }
static char *asc(const i32 *t, char *o) {
    if (!tm_ok(t)) { ERR = W_EINVAL; return NULL; }
    snprintf(o, 32, UCRT ? "%.3s %.3s %2d %02d:%02d:%02d %d\n" : "%.3s %.3s %02d %02d:%02d:%02d %d\n", day_name[t[6]], mon_name[t[4]], t[3], t[2], t[1], t[0], t[5] + 1900);
    return o;
}
static u16 *wasc(const i32 *t) { if (!asc(t, tls.time)) return NULL; a2w(tls.time, -1, tls.wtime, 64); return tls.wtime; }
FN(asctime) { return arg(c, 0) ? (u64)asc(P(i32, 0), tls.time) : 0; }
FN(_wasctime) { return arg(c, 0) ? (u64)wasc(P(i32, 0)) : 0; }
FN(asctime_s) { char t[64]; if (!arg(c, 0) || arg(c, 1) < 26 || !arg(c, 2) || !asc(P(i32, 2), t)) return W_EINVAL; strcpy(P(char, 0), t); return 0; }
FN(_wasctime_s) { char t[64]; if (!arg(c, 0) || arg(c, 1) < 26 || !arg(c, 2) || !asc(P(i32, 2), t)) return W_EINVAL; a2w(t, -1, P(u16, 0), arg(c, 1)); return 0; }
static u64 ct(i64 t, bool w) { i32 m[9]; if (split_time(m, t, false)) return 0; return w ? (u64)wasc(m) : (u64)asc(m, tls.time); }
FN(_ctime64) { return arg(c, 0) ? ct(*P(i64, 0), false) : 0; }
FN(_ctime32) { return arg(c, 0) ? ct(*P(i32, 0), false) : 0; }
FN(_wctime64) { return arg(c, 0) ? ct(*P(i64, 0), true) : 0; }
FN(_wctime32) { return arg(c, 0) ? ct(*P(i32, 0), true) : 0; }
static u64 ct_s(Cpu *c, i64 t, bool w) {
    if (!arg(c, 0) || arg(c, 1) < 26) return W_EINVAL;
    u64 r = ct(t, w);
    if (!r) return W_EINVAL;
    if (w) memcpy(P(u16, 0), (void *)r, (wlen((u16 *)r) + 1) * 2); else strcpy(P(char, 0), (char *)r);
    return 0;
}
FN(_ctime64_s) { return arg(c, 2) ? ct_s(c, *P(i64, 2), false) : W_EINVAL; }
FN(_ctime32_s) { return arg(c, 2) ? ct_s(c, *P(i32, 2), false) : W_EINVAL; }
FN(_wctime64_s) { return arg(c, 2) ? ct_s(c, *P(i64, 2), true) : W_EINVAL; }

static int iso_week(const i32 *t, int *year) { // tuần ISO 8601, *year là năm của tuần đó
    int wd = (t[6] + 6) % 7, y = t[5] + 1900, w = (t[7] - wd + 10) / 7;
#define LEAP(y) (!((y) % 4) && (((y) % 100) || !((y) % 400)))
#define DEC31(y) (((y) + (y) / 4 - (y) / 100 + (y) / 400) % 7)
#define WEEKS(y) (DEC31(y) == 4 || DEC31((y) - 1) == 3 ? 53 : 52)
    if (w < 1) { y--; w = WEEKS(y); } else if (w > WEEKS(y)) { w = 1; y++; }
    *year = y;
    return w;
}
// Tên thứ và tháng theo LC_TIME, UTF-8. day: 0 là chủ nhật
static const char *time_name(bool month, int k, bool brief, char *out, size_t cap) {
    const NlsLoc *l = loc_info[5]; u32 id = month ? (brief ? 0x44 : 0x38) + (u32)k : (brief ? 0x31 : 0x2a) + (u32)(k ? k - 1 : 6);
    if (!l || !nls_text(l, id, out, cap)) snprintf(out, cap, brief ? "%.3s" : "%s", month ? mon_name[k] : day_name[k]);
    return out;
}
// Trả về độ dài; -1 nếu mẫu sai. Ghi tối đa cap byte, không kể số 0.
static i64 fmt_time(char *out, size_t cap, const char *f, const i32 *t) {
    size_t n = 0;
    char b[256];
    for (; *f; f++) {
        if (*f != '%') { if (n < cap) out[n] = *f; n++; continue; }
        f++;
        bool alt = false;
        if (*f == '#') { alt = true; f++; }
        if (*f == 'E' || *f == 'O') f++;
        const char *z = alt ? "%d" : "%02d"; // '#' bỏ số 0 đứng đầu
        int h12 = t[2] % 12 ? t[2] % 12 : 12, y = t[5] + 1900, iy;
        const char *sub = NULL;
        b[0] = 0;
        if ((strchr("aA", *f) && (t[6] < 0 || t[6] > 6)) || (strchr("bBh", *f) && (t[4] < 0 || t[4] > 11))) return -1;
        switch (*f) {
        case 'a': time_name(false, t[6], true, b, sizeof b); break;
        case 'A': time_name(false, t[6], false, b, sizeof b); break;
        case 'b': case 'h': time_name(true, t[4], true, b, sizeof b); break;
        case 'B': time_name(true, t[4], false, b, sizeof b); break;
        case 'c': sub = alt ? "%A, %B %d, %Y %H:%M:%S" : UCRT ? "%a %b %e %H:%M:%S %Y" : "%m/%d/%y %H:%M:%S"; break;
        case 'C': snprintf(b, sizeof b, "%02d", y / 100); break;
        case 'd': snprintf(b, sizeof b, z, t[3]); break;
        case 'D': sub = "%m/%d/%y"; break;
        case 'e': snprintf(b, sizeof b, alt ? "%d" : "%2d", t[3]); break;
        case 'F': sub = "%Y-%m-%d"; break;
        case 'g': iso_week(t, &iy); snprintf(b, sizeof b, "%02d", iy % 100); break;
        case 'G': iso_week(t, &iy); snprintf(b, sizeof b, "%d", iy); break;
        case 'H': snprintf(b, sizeof b, z, t[2]); break;
        case 'I': snprintf(b, sizeof b, z, h12); break;
        case 'j': snprintf(b, sizeof b, alt ? "%d" : "%03d", t[7] + 1); break;
        case 'm': snprintf(b, sizeof b, z, t[4] + 1); break;
        case 'M': snprintf(b, sizeof b, z, t[1]); break;
        case 'n': strcpy(b, "\n"); break;
        case 'p': strcpy(b, t[2] < 12 ? "AM" : "PM"); break;
        case 'r': sub = "%I:%M:%S %p"; break;
        case 'R': sub = "%H:%M"; break;
        case 'S': snprintf(b, sizeof b, z, t[0]); break;
        case 't': strcpy(b, "\t"); break;
        case 'T': case 'X': sub = "%H:%M:%S"; break;
        case 'u': snprintf(b, sizeof b, "%d", t[6] ? t[6] : 7); break;
        case 'U': snprintf(b, sizeof b, z, (t[7] + 7 - t[6]) / 7); break;
        case 'V': snprintf(b, sizeof b, z, iso_week(t, &iy)); break;
        case 'w': snprintf(b, sizeof b, "%d", t[6]); break;
        case 'W': snprintf(b, sizeof b, z, (t[7] + 7 - (t[6] + 6) % 7) / 7); break;
        case 'x': sub = alt ? "%A, %B %d, %Y" : "%m/%d/%y"; break;
        case 'y': snprintf(b, sizeof b, z, ((y % 100) + 100) % 100); break;
        case 'Y': snprintf(b, sizeof b, "%d", y); break;
        case 'z': do_tzset(); if (UCRT) { int o = -(var_timezone + (t[8] > 0 ? var_dstbias : 0)) / 60; snprintf(b, sizeof b, "%c%02d%02d", o < 0 ? '-' : '+', abs(o) / 60, abs(o) % 60); break; } __attribute__((fallthrough));
        case 'Z': do_tzset(); snprintf(b, sizeof b, "%s", t[8] > 0 ? tz_dst : tz_std); break;
        case '%': strcpy(b, "%"); break;
        default: return -1;
        }
        if (sub) { i64 k = fmt_time(b, sizeof b - 1, sub, t); if (k < 0) return -1; b[k] = 0; }
        for (char *p = b; *p; p++, n++) if (n < cap) out[n] = *p;
    }
    return (i64)n;
}
FN(strftime) {
    char *o = P(char, 0); u64 cap = arg(c, 1);
    if (!o || !cap || !arg(c, 2) || !arg(c, 3)) { crt_invalid(c, W_EINVAL); return 0; }
    i64 n = fmt_time(o, cap - 1, P(char, 2), P(i32, 3));
    if (loc_info[5] && loc_page[5] != 65001 && n > 0 && (u64)n < cap) { // tên thứ, tháng có dấu: đổi từ UTF-8 sang bảng mã đang đặt
        bool plain = true; for (i64 i = 0; i < n; i++) plain &= (u8)o[i] < 128;
        if (!plain) { o[n] = 0; u16 *w = dup_w(o); bool bad; n = (i64)nls_enc(loc_page[5], w, wlen(w), (u8 *)o, cap - 1, '?', &bad); free(w); }
    }
    if (n < 0 || (u64)n >= cap) { *o = 0; ERR = n < 0 ? W_EINVAL : W_ERANGE; return 0; }
    o[n] = 0;
    return (u64)n;
}
FN(wcsftime) {
    u16 *o = P(u16, 0); u64 cap = arg(c, 1);
    if (!o || !cap || !arg(c, 2) || !arg(c, 3)) { crt_invalid(c, W_EINVAL); return 0; }
    char *f = dup_a(P(u16, 2)); size_t room = strlen(f) * 40 + 64; char *b = malloc(room);
    i64 n = fmt_time(b, room - 1, f, P(i32, 3));
    u64 r = 0;
    if (n >= 0) { b[MIN((size_t)n, room - 1)] = 0; r = a2w(b, -1, NULL, 0); }
    if (n < 0 || r >= cap) { *o = 0; ERR = n < 0 ? W_EINVAL : W_ERANGE; r = 0; } else a2w(b, -1, o, cap);
    free(f); free(b);
    return r;
}
static void date_time(char *o, bool date) {
    i32 t[9];
    split_time(t, now(), false);
    if (date) snprintf(o, 32, "%02d/%02d/%02d", t[4] + 1, t[3], t[5] % 100); else snprintf(o, 32, "%02d:%02d:%02d", t[2], t[1], t[0]);
}
FN(_strdate) { char t[32]; date_time(t, true); strcpy(P(char, 0), t); return arg(c, 0); }
FN(_strtime) { char t[32]; date_time(t, false); strcpy(P(char, 0), t); return arg(c, 0); }
FN(_strdate_s) { char t[32]; if (!arg(c, 0) || arg(c, 1) < 9) return W_EINVAL; date_time(t, true); strcpy(P(char, 0), t); return 0; }
FN(_strtime_s) { char t[32]; if (!arg(c, 0) || arg(c, 1) < 9) return W_EINVAL; date_time(t, false); strcpy(P(char, 0), t); return 0; }
FN(_wstrdate) { char t[32]; date_time(t, true); a2w(t, -1, P(u16, 0), 9); return arg(c, 0); }
FN(_wstrtime) { char t[32]; date_time(t, false); a2w(t, -1, P(u16, 0), 9); return arg(c, 0); }
FN(_wstrdate_s) { char t[32]; if (!arg(c, 0) || arg(c, 1) < 9) return W_EINVAL; date_time(t, true); a2w(t, -1, P(u16, 0), 9); return 0; }
FN(_wstrtime_s) { char t[32]; if (!arg(c, 0) || arg(c, 1) < 9) return W_EINVAL; date_time(t, false); a2w(t, -1, P(u16, 0), 9); return 0; }
FN(_wctime32_s) { return arg(c, 2) ? ct_s(c, *P(i32, 2), true) : W_EINVAL; }
FN(_getsystime) { // (struct tm *), trả về mili giây
    struct timespec t;
    clock_gettime(CLOCK_REALTIME, &t);
    split_time(P(i32, 0), t.tv_sec, false);
    return (u64)(t.tv_nsec / 1000000);
}
FN(_timespec32_get) { struct timespec t; if (U32(1) != 1) return 0; clock_gettime(CLOCK_REALTIME, &t); P(i32, 0)[0] = (i32)t.tv_sec; P(i32, 0)[1] = (i32)t.tv_nsec; return 1; }
FN(_ftime64) { // __timeb64: giây, mili giây, lệch múi giờ (phút), cờ giờ mùa hè
    u8 *o = P(u8, 0); struct timespec t; i32 m[9];
    clock_gettime(CLOCK_REALTIME, &t);
    do_tzset(); split_time(m, t.tv_sec, false);
    *(i64 *)o = t.tv_sec; *(u16 *)(o + 8) = (u16)(t.tv_nsec / 1000000); *(i16 *)(o + 10) = (i16)(var_timezone / 60); *(i16 *)(o + 12) = (i16)m[8];
    return 0;
}
FN(_ftime32) { u8 *o = P(u8, 0); struct timespec t; clock_gettime(CLOCK_REALTIME, &t); do_tzset(); *(i32 *)o = (i32)t.tv_sec; *(u16 *)(o + 4) = (u16)(t.tv_nsec / 1000000); *(i16 *)(o + 6) = (i16)(var_timezone / 60); *(i16 *)(o + 8) = 0; return 0; }
FN(_timespec64_get) { struct timespec t; if (U32(1) != 1) return 0; clock_gettime(CLOCK_REALTIME, &t); *P(i64, 0) = t.tv_sec; *(i32 *)(P(i64, 0) + 1) = (i32)t.tv_nsec; return 1; }
FN(_tzset) { do_tzset(); return 0; }
FN(__p__timezone) { do_tzset(); return (u64)&var_timezone; }
FN(__p__daylight) { do_tzset(); return (u64)&var_daylight; }
FN(__p__dstbias) { do_tzset(); return (u64)&var_dstbias; }
FN(__p__tzname) { do_tzset(); return (u64)var_tzname; }
FN(_get_timezone) { do_tzset(); *P(i32, 0) = var_timezone; return 0; }
FN(_get_daylight) { do_tzset(); *P(i32, 0) = var_daylight; return 0; }
FN(_get_dstbias) { do_tzset(); *P(i32, 0) = var_dstbias; return 0; }
FN(_get_tzname) { // (size_t *cần, buf, cỡ, 0 hoặc 1)
    do_tzset();
    if (!arg(c, 0) || U32(3) > 1) return W_EINVAL;
    const char *s = var_tzname[U32(3)];
    *P(size_t, 0) = strlen(s) + 1;
    if (!arg(c, 1)) return 0;
    if (strlen(s) >= arg(c, 2)) return W_ERANGE;
    strcpy(P(char, 1), s);
    return 0;
}
// Tên ngày tháng cho std::time_get của MSVC: ":Sun:Sunday:Mon:Monday..."
static u64 name_list(const char *const *v, int n, bool w) {
    char t[512] = "";
    for (int i = 0; i < n; i++) snprintf(t + strlen(t), sizeof t - strlen(t), ":%.3s:%s", v[i], v[i]);
    return w ? (u64)dup_w(t) : (u64)strdup(t);
}
FN(_Getdays) { return name_list(day_name, 7, false); }
FN(_Getmonths) { return name_list(mon_name, 12, false); }
FN(_W_Getdays) { return name_list(day_name, 7, true); }
FN(_W_Getmonths) { return name_list(mon_name, 12, true); }
FN(_Gettnames) { return (u64)calloc(1, 1024); }

// ======================== setjmp ========================
typedef struct { u64 frame, rbx, rsp, rbp, rsi, rdi, r12, r13, r14, r15, rip; u32 mxcsr; u16 fpcsr, spare; V128 xmm[10]; } __attribute__((packed)) JumpBuf;
_Static_assert(sizeof(JumpBuf) == 0x100, "_JUMP_BUFFER dài 256 byte");
FN(_setjmp) {
    u8 *b = P(u8, 0); const u64 *r = c->r;
    u64 v[11] = { arg(c, 1), r[RBX], r[RSP] + 8, r[RBP], r[RSI], r[RDI], r[R12], r[R13], r[R14], r[R15], *(u64 *)r[RSP] }; // rsp sau khi lệnh ret đã lấy địa chỉ về
    u32 m[2] = { c->mxcsr, c->fcw & 0xffff };
    memcpy(b, v, 88); memcpy(b + 88, m, 8); memcpy(b + 96, &c->x[6], 160);
    return 0;
}
bool seh_longjmp(Cpu *c, const void *jump_buffer, int value);
FN(longjmp) {
    const u8 *b = P(u8, 0); int val = I32(1); u64 v[11]; u32 m[2];
    seh_longjmp(c, b, val); // Frame khác 0: gỡ dần, có chạy __finally và hàm hủy ở giữa. Quay về đây là không tìm thấy khung đích: nhảy thẳng
    memcpy(v, b, 88); memcpy(m, b + 88, 8); memcpy(&c->x[6], b + 96, 160);
    c->r[RBX] = v[1]; c->r[RSP] = v[2]; c->r[RBP] = v[3]; c->r[RSI] = v[4]; c->r[RDI] = v[5];
    c->r[R12] = v[6]; c->r[R13] = v[7]; c->r[R14] = v[8]; c->r[R15] = v[9]; c->rip = v[10];
    set_mxcsr(c, (m[0] & ~0x3fu) | (c->mxcsr & 0x3f));
    c->r[RAX] = val ? (u32)val : 1;
    guest_resume(c);
}

// ======================== luồng và tiến trình ========================
FN(_beginthreadex) {
    u64 a[6] = { arg(c, 0), U32(1), arg(c, 2), arg(c, 3), U32(4), arg(c, 5) };
    if (!a[2]) { crt_invalid(c, W_EINVAL); return 0; }
    u64 h = K32("CreateThread", a[0], a[1], a[2], a[3], a[4], a[5]);
    if (!h) crt_fail_win(get_err(c));
    return h;
}
FN(_beginthread) {
    u64 fn = arg(c, 0), size = U32(1), p = arg(c, 2);
    if (!fn) { crt_invalid(c, W_EINVAL); return NEG; }
    u64 h = K32("CreateThread", 0, size, fn, p, 0, 0); // handle không tự đóng khi luồng xong: rò một handle, đổi lại không ai dùng nhầm handle đã đóng
    if (!h) { crt_fail_win(get_err(c)); return NEG; }
    return h;
}
FN(_endthreadex) { K32("ExitThread", U32(0)); return 0; }
FN(_endthread) { K32("ExitThread", 0); return 0; }
FN(__threadid) { static __thread u32 id; id = self->id; return (u64)&id; }
FN(__threadhandle) { return (u64)-2; }
FN(_getpid) { return *(u32 *)(self->teb + TEB_PID); }
FN(_sleep) { u32 n = U32(0); K32("Sleep", n); return 0; }
FN(_beep) { K32("Beep", U32(0), U32(1)); return 0; }
// Vài lệnh của cmd mà chương trình console hay gọi thì tự làm, còn lại là chạy chương trình con
u64 crt_run_line(Cpu *c, const char *line, const u64 *std);
u64 crt_wait_child(Cpu *c, u64 process);
static u64 do_system(Cpu *c, const char *s) {
    crt_stdio_flush();
    if (!s) return 0;
    while (*s == ' ') s++;
    if (!strncasecmp(s, "pause", 5)) {
        to_stderr("");
        if (write(1, "Press any key to continue . . . ", 32) < 0) return NEG;
        crt_pause_key();
        return write(1, "\n", 1) < 0;
    }
    if (!strcasecmp(s, "cls")) return write(1, "\x1b[H\x1b[2J", 7) < 0;
    if (!strncasecmp(s, "chcp", 4) || !strncasecmp(s, "color", 5) || !strncasecmp(s, "title", 5) || !strncasecmp(s, "mode ", 5)) return 0;
    u64 p = crt_run_line(c, s, NULL);
    return p ? crt_wait_child(c, p) : ERR == W_ENOENT ? 1 : NEG; // cmd trả 1 khi không thấy lệnh
}
FN(system) { return do_system(c, P(char, 0)); }
FN(_wsystem) { if (!arg(c, 0)) return do_system(c, NULL); char *s = dup_a(P(u16, 0)); u64 r = do_system(c, s); free(s); return r; }

// ======================== vcruntime: kiểu và ngoại lệ của C++ ========================
#include "nt_undname.h"
typedef struct { const char *what; bool dofree; } ExcData;
FN(__std_exception_copy) {
    const ExcData *a = P(ExcData, 0); ExcData *b = P(ExcData, 1);
    if (!a->dofree || !a->what) { b->what = a->what; b->dofree = false; return 0; }
    b->what = strdup(a->what); b->dofree = true;
    return 0;
}
FN(__std_exception_destroy) { ExcData *a = P(ExcData, 0); if (a->dofree) free((void *)a->what); a->what = NULL; a->dofree = false; return 0; }
typedef struct { const char *name; char raw[]; } TypeData; // raw: tên đã mã hóa, dạng ".?AVlop@@"
char *crt_type_name(const char *decorated);     // nt_wow_seh.c dùng
char *crt_type_name(const char *decorated) { return un_decorated_type(decorated); }
static const char *type_cached(TypeData *t) {
    const char *old = __atomic_load_n(&t->name, __ATOMIC_ACQUIRE);
    if (old) return old;
    char *s = crt_type_name(t->raw);
    if (!__atomic_compare_exchange_n(&t->name, &old, s, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) { free(s); return old; }
    return s;
}
FN(__std_type_info_name) { return (u64)type_cached(P(TypeData, 0)); }
FN(__std_type_info_compare) { const TypeData *a = P(TypeData, 0), *b = P(TypeData, 1); return a == b ? 0 : sign(strcmp(a->raw + 1, b->raw + 1)); }
FN(__std_type_info_hash) { u64 h = 14695981039346656037ull; for (const u8 *p = (u8 *)P(TypeData, 0)->raw + 1; *p; p++) h = (h ^ *p) * 1099511628211ull; return h ^ h >> 32; }
// Bản cũ trong msvcrt: đối tượng type_info có con trỏ vtable đứng trước
#define TI(i) ((TypeData *)(P(u8, i) + 8))
FN(ti_name) { return (u64)type_cached(TI(0)); }
FN(ti_raw) { return (u64)TI(0)->raw; }
FN(ti_eq) { return !strcmp(TI(0)->raw, TI(1)->raw); }
FN(ti_ne) { return strcmp(TI(0)->raw, TI(1)->raw) != 0; }
FN(ti_before) { return strcmp(TI(0)->raw, TI(1)->raw) < 0; }

static double var_huge = HUGE_VAL;

FN(__p__mbctype) { return (u64)mbctype_tab; }
static u32 var_osver = WIN_BUILD, var_winver = 0x0a00, var_winmajor = 10, var_winminor, var_osplatform = 2;
FN(maxstdio) { return 2048; }
static int var_sys_nerr = 43;
static const char *var_sys_errlist[44];
__attribute__((constructor)) static void errlist_init(void) { for (int i = 0; i < 44; i++) var_sys_errlist[i] = err_text[i]; }
FN(__sys_nerr) { return (u64)&var_sys_nerr; }
FN(__sys_errlist) { return (u64)var_sys_errlist; }

#include "nt_crt_ext.h"

// ======================== bảng xuất ========================
// Các hàm nằm ở nt_crt_stdio.c
#define STDIO(X) \
    X(_open) X(_wopen) X(_sopen) X(_wsopen) X(_sopen_s) X(_wsopen_s) X(_sopen_dispatch) X(_wsopen_dispatch) X(_creat) X(_wcreat) X(_close) X(_read) X(_write) X(_lseek) X(_lseeki64) X(_tell) \
    X(_dup) X(_dup2) X(_isatty) X(_commit) X(_chsize) X(_chsize_s) X(_filelengthi64) X(_eof) X(_setmode) X(_get_osfhandle) X(_open_osfhandle) X(_pipe) X(_locking) X(_umask) X(_umask_s) \
    X(fopen) X(_wfopen) X(fopen_s) X(_wfopen_s) X(freopen) X(_wfreopen) X(freopen_s) X(_wfreopen_s) X(_fdopen) X(_wfdopen) X(fclose) X(_fcloseall) X(fflush) X(_flushall) X(_fileno) \
    X(__iob_func) X(__acrt_iob_func) X(_lock_file) X(_unlock_file) X(_get_stream_buffer_pointers) X(tmpfile) X(tmpfile_s) X(tmpnam) X(_wtmpnam) X(tmpnam_s) X(_wtmpnam_s) X(_tempnam) X(_wtempnam) \
    X(_mktemp) X(_wmktemp) X(_mktemp_s) X(_wmktemp_s) X(fgetc) X(getchar) X(fputc) X(putchar) X(ungetc) X(_filbuf) X(_flsbuf) X(fputs) X(puts) X(fgets) X(gets) X(gets_s) X(fread) X(fread_s) X(fwrite) \
    X(_getw) X(_putw) X(fseek) X(_fseeki64) X(_ftelli64) X(ftell) X(rewind) X(fgetpos) X(fsetpos) X(feof) X(ferror) X(clearerr) X(setvbuf) X(setbuf) X(fgetwc) X(getwchar) X(fputwc) X(putwchar) X(ungetwc) \
    X(fputws) X(_putws) X(fgetws) X(_getws) X(_getws_s) \
    X(printf) X(vprintf) X(_printf_l) X(_vprintf_l) X(wprintf) X(vwprintf) X(_wprintf_l) X(_vwprintf_l) X(fprintf) X(vfprintf) X(_fprintf_l) X(_vfprintf_l) X(fwprintf) X(vfwprintf) X(_fwprintf_l) X(_vfwprintf_l) \
    X(sprintf) X(vsprintf) X(_sprintf_l) X(_vsprintf_l) X(_swprintf) X(_vswprintf) X(_snprintf) X(_vsnprintf) X(_snprintf_l) X(_vsnprintf_l) X(_snwprintf) X(_vsnwprintf) X(_snwprintf_l) X(_vsnwprintf_l) \
    X(snprintf) X(vsnprintf) X(_snprintf_c) X(_vsnprintf_c) X(_swprintf_c) X(_vswprintf_c) X(_swprintf_l) X(_vswprintf_l) X(sprintf_s) X(vsprintf_s) X(_sprintf_s_l) X(_vsprintf_s_l) X(swprintf_s) X(vswprintf_s) \
    X(_swprintf_s_l) X(_vswprintf_s_l) X(_snprintf_s) X(_vsnprintf_s) X(_snprintf_s_l) X(_vsnprintf_s_l) X(_snwprintf_s) X(_vsnwprintf_s) X(_snwprintf_s_l) X(_vsnwprintf_s_l) \
    X(_scprintf) X(_vscprintf) X(_scprintf_l) X(_vscprintf_l) X(_scwprintf) X(_vscwprintf) X(_scwprintf_l) X(_vscwprintf_l) \
    X(__stdio_common_vfprintf) X(__stdio_common_vfwprintf) X(__stdio_common_vsprintf) X(__stdio_common_vswprintf) X(__stdio_common_vsprintf_s) X(__stdio_common_vswprintf_s) X(__stdio_common_vsnprintf_s) X(__stdio_common_vsnwprintf_s) \
    X(scanf) X(scanf_s) X(vscanf) X(wscanf) X(wscanf_s) X(fscanf) X(fscanf_s) X(vfscanf) X(fwscanf) X(fwscanf_s) X(_scanf_l) X(_wscanf_l) X(_fscanf_l) X(_fwscanf_l) X(_scanf_s_l) X(_wscanf_s_l) X(_fscanf_s_l) X(_fwscanf_s_l) X(sscanf) X(sscanf_s) X(vsscanf) X(_sscanf_l) X(_sscanf_s_l) \
    X(swscanf) X(swscanf_s) X(_swscanf_l) X(_swscanf_s_l) X(_snscanf) X(_snwscanf) X(_snscanf_s) X(_snwscanf_s) X(__stdio_common_vsscanf) X(__stdio_common_vswscanf) X(__stdio_common_vfscanf) X(__stdio_common_vfwscanf) \
    X(_getch) X(_getche) X(_ungetch) X(_kbhit) X(_putch) X(_putwch) X(_cputs) X(_cputws) X(_cprintf) X(_cwprintf) X(__conio_common_vcprintf) X(__conio_common_vcwprintf) \
    X(_vcprintf) X(_vcwprintf) X(_cprintf_l) X(_cwprintf_l) X(_vcprintf_l) X(_vcwprintf_l) X(_cscanf) X(_cwscanf) X(_cscanf_s) X(_cwscanf_s) X(_cscanf_l) X(_cwscanf_l) X(_cscanf_s_l) X(_cwscanf_s_l) \
    X(__conio_common_vcscanf) X(__conio_common_vcwscanf) X(_cgets) X(_cgetws) X(_cgets_s) X(_cgetws_s) X(_popen) X(_wpopen) X(_pclose) X(_snprintf_c_l) X(_vsnprintf_c_l) X(_snscanf_l) X(_snwscanf_l) X(_snscanf_s_l) X(_snwscanf_s_l) \
    X(remove) X(_wremove) X(rename) X(_wrename) X(_mkdir) X(_wmkdir) X(_rmdir) X(_wrmdir) X(_access) X(_waccess) X(_access_s) X(_waccess_s) X(_chmod) X(_wchmod) \
    X(_stat64) X(_stat64i32) X(_stat32) X(_stat32i64) X(_wstat64) X(_wstat64i32) X(_wstat32) X(_wstat32i64) X(_fstat64) X(_fstat64i32) X(_fstat32) X(_fstat32i64) \
    X(_utime64) X(_utime32) X(_wutime64) X(_wutime32) X(_futime64) X(_futime32) \
    X(_findfirst64) X(_findfirst64i32) X(_findfirst32) X(_findfirst32i64) X(_findnext64) X(_findnext64i32) X(_findnext32) X(_findnext32i64) X(_wfindfirst64) X(_wfindfirst64i32) X(_wfindfirst32) X(_wfindfirst32i64) \
    X(_wfindnext64) X(_wfindnext64i32) X(_wfindnext32) X(_wfindnext32i64) X(_findclose) \
    X(_chdir) X(_wchdir) X(_getcwd) X(_wgetcwd) X(_getdcwd) X(_wgetdcwd) X(_getdrive) X(_chdrive) X(_fullpath) X(_wfullpath)
#define DECL(n) u64 crt_##n(Cpu *c);
STDIO(DECL)

#include "nt_crt120.h"
#define X(n) { "crt", #n, crt_##n, NULL },
#define A(n, fn) { "crt", #n, crt_##fn, NULL },
#define D(n, var) { "crt", #n, NULL, (void *)(var) },
#define V(n) { "vcruntime140", #n, crt_##n, NULL },
#define XL(n) X(n) A(_##n##_l, n)             // bản _l: thêm locale ở cuối, bỏ qua được
#define XU(n) X(n) A(n##_l, n)
#define XF(n) X(n) X(n##f) A(n##l, n)         // long double của MSVC chính là double
const Api api_crt[] = {
    CRT120_TABLE
    STDIO(X)
    // tên khác của cùng một hàm
    A(getc, fgetc) A(putc, fputc) A(getwc, fgetwc) A(putwc, fputwc) A(_fgetchar, getchar) A(_fputchar, putchar) A(_fgetwchar, getwchar) A(_fputwchar, putwchar)
    A(_getc_nolock, fgetc) A(_putc_nolock, fputc) A(_fgetc_nolock, fgetc) A(_fputc_nolock, fputc) A(_ungetc_nolock, ungetc) A(_getwc_nolock, fgetwc) A(_putwc_nolock, fputwc) A(_fgetwc_nolock, fgetwc)
    A(_fputwc_nolock, fputwc) A(_ungetwc_nolock, ungetwc) A(_fread_nolock, fread) A(_fread_nolock_s, fread_s) A(_fwrite_nolock, fwrite) A(_fflush_nolock, fflush) A(_fclose_nolock, fclose)
    A(_fseek_nolock, fseek) A(_fseeki64_nolock, _fseeki64) A(_ftell_nolock, ftell) A(_ftelli64_nolock, _ftelli64) A(clearerr_s, clearerr)
    A(_unlink, remove) A(_wunlink, _wremove) A(_telli64, _tell) A(_filelength, _filelengthi64) A(_rmtmp, zero) A(_get_fileno, _fileno)
    A(_stat, _stat64i32) A(_stati64, _stat64) A(_wstat, _wstat64i32) A(_wstati64, _wstat64) A(_fstat, _fstat64i32) A(_fstati64, _fstat64)
    A(_findfirst, _findfirst64i32) A(_findfirsti64, _findfirst64) A(_findnext, _findnext64i32) A(_findnexti64, _findnext64) A(_wfindfirst, _wfindfirst64i32) A(_wfindfirsti64, _wfindfirst64)
    A(_wfindnext, _wfindnext64i32) A(_wfindnexti64, _wfindnext64) A(_utime, _utime64) A(_wutime, _wutime64) A(_futime, _futime64)
    A(_fsopen, fopen) A(_wfsopen, _wfopen) // tham số thứ ba là kiểu chia sẻ tệp, máy không có khái niệm này
    A(swprintf, _swprintf) A(vswprintf, _vswprintf)
    A(printf_s, printf) A(vprintf_s, vprintf) A(wprintf_s, wprintf) A(vwprintf_s, vwprintf) A(fprintf_s, fprintf) A(vfprintf_s, vfprintf) A(fwprintf_s, fwprintf) A(vfwprintf_s, vfwprintf)
    A(_printf_p, printf) A(_vprintf_p, vprintf) A(_fprintf_p, fprintf) A(_vfprintf_p, vfprintf) A(_wprintf_p, wprintf) A(_vwprintf_p, vwprintf) A(_fwprintf_p, fwprintf) A(_vfwprintf_p, vfwprintf)
    A(_printf_s_l, _printf_l) A(_vprintf_s_l, _vprintf_l) A(_fprintf_s_l, _fprintf_l) A(_vfprintf_s_l, _vfprintf_l) A(_wprintf_s_l, _wprintf_l) A(_vwprintf_s_l, _vwprintf_l) A(_fwprintf_s_l, _fwprintf_l) A(_vfwprintf_s_l, _vfwprintf_l)
    A(_sprintf_p, sprintf_s) A(_vsprintf_p, vsprintf_s) A(_swprintf_p, swprintf_s) A(_vswprintf_p, vswprintf_s) A(_scprintf_p, _scprintf) A(_vscprintf_p, _vscprintf) A(_scwprintf_p, _scwprintf) A(_vscwprintf_p, _vscwprintf)
    A(__stdio_common_vfprintf_s, __stdio_common_vfprintf) A(__stdio_common_vfwprintf_s, __stdio_common_vfwprintf) A(__stdio_common_vfprintf_p, __stdio_common_vfprintf) A(__stdio_common_vfwprintf_p, __stdio_common_vfwprintf)
    A(__stdio_common_vsprintf_p, __stdio_common_vsprintf_s) A(__stdio_common_vswprintf_p, __stdio_common_vswprintf_s) A(__conio_common_vcprintf_s, __conio_common_vcprintf) A(__conio_common_vcwprintf_s, __conio_common_vcwprintf)
    A(_getch_nolock, _getch) A(_getche_nolock, _getche) A(_putch_nolock, _putch) A(_getwch, _getch) A(_getwche, _getche) A(_getwch_nolock, _getch) A(_getwche_nolock, _getche) A(_ungetwch, _ungetch) A(_ungetch_nolock, _ungetch) A(_ungetwch_nolock, _ungetch) A(_putwch_nolock, _putwch) A(_vcprintf, vprintf) A(_vcwprintf, vwprintf) A(_cprintf_s, _cprintf)

    // mã Windows của riêng engine (guest/xep.c). Đứng trước các dòng cùng tên phía dưới nên được chọn
#define G(n, k) D(n, (const u8 *)khach_code + KHACH_##k)
    G(qsort, qsort) G(qsort_s, qsort_s) G(bsearch, bsearch) G(bsearch_s, bsearch_s) G(_lfind, lfind) G(_lsearch, lsearch) G(_lfind_s, lfind_s) G(_lsearch_s, lsearch_s)
#define GL(n) G(n, n) G(_##n##_l, n)
    GL(isupper) GL(islower) GL(isdigit) GL(isalpha) GL(isalnum) GL(isxdigit) GL(isspace) GL(tolower) GL(toupper) G(abs, abs) G(labs, abs) G(llabs, llabs) G(_abs64, llabs) G(imaxabs, llabs)

    // khởi động, kết thúc
    X(__getmainargs) X(__wgetmainargs) X(_initterm) X(_initterm_e) X(__set_app_type) X(_set_app_type) X(_query_app_type) X(__setusermatherr) X(_configthreadlocale) X(_configure_narrow_argv) A(_configure_wide_argv, _configure_narrow_argv)
    A(_initialize_narrow_environment, _configure_narrow_argv) A(_initialize_wide_environment, _configure_narrow_argv) X(_get_initial_narrow_environment) X(_get_initial_wide_environment)
    X(__p___argc) X(__p___argv) X(__p___wargv) X(__p__environ) X(__p__wenviron) X(__p__acmdln) X(__p__wcmdln) X(__p__pgmptr) X(__p__wpgmptr) X(__p___initenv) X(__p___winitenv) X(__p__commode) X(__p__fmode) X(_set_fmode) X(_get_fmode)
    X(_get_pgmptr) X(_get_wpgmptr) X(_get_narrow_winmain_command_line) X(_get_wide_winmain_command_line)
    X(_set_new_mode) X(_query_new_mode) X(_set_new_handler) X(_query_new_handler) X(_callnewh) A(_crt_atexit, atexit) X(_crt_at_quick_exit) A(at_quick_exit, _crt_at_quick_exit) X(_onexit) X(atexit) X(__dllonexit) X(_register_onexit_function) X(_initialize_onexit_table)
    X(_execute_onexit_table) X(_register_thread_local_exe_atexit_callback) X(_cexit) A(_c_exit, zero) X(exit) X(_exit) A(_Exit, _exit) X(quick_exit) X(abort) X(_amsg_exit) X(signal) X(raise) X(_seh_filter_exe) X(_seh_filter_dll)
    A(_XcptFilter, _seh_filter_exe) X(__pxcptinfoptrs) X(__fpecode) X(_set_invalid_parameter_handler) X(_get_invalid_parameter_handler)
    X(_set_thread_local_invalid_parameter_handler) X(_get_thread_local_invalid_parameter_handler) X(_invalid_parameter_noinfo) X(_invalid_parameter_noinfo_noreturn) A(_invoke_watson, _invalid_parameter_noinfo_noreturn)
    A(_invalid_parameter, _invalid_parameter_noinfo) X(terminate) X(set_terminate) X(_get_terminate) A(?terminate@@YAXXZ, terminate) A(?set_terminate@@YAP6AXXZP6AXXZ@Z, set_terminate) A(unexpected, terminate) A(set_unexpected, zero) A(_get_unexpected, zero)
    A(__crtTerminateProcess, _exit) A(__crtUnhandledException, zero) A(__crtSetUnhandledExceptionFilter, zero) X(__report_gsfailure) A(_crt_debugger_hook, zero) A(__crt_debugger_hook, zero)
    X(_purecall) X(_set_purecall_handler) X(_get_purecall_handler) X(_assert) X(_wassert) A(_set_abort_behavior, zero) A(_set_error_mode, zero) A(_seterrormode, zero) X(_set_printf_count_output) X(_get_printf_count_output)
    A(_get_output_format, zero) A(_set_output_format, zero) A(_lock, zero) A(_unlock, zero) A(_lock_locales, zero) A(_unlock_locales, zero) A(_set_FMA3_enable, zero) A(_get_FMA3_enable, zero) A(_resetstkoflw, one)
    A(_getmaxstdio, maxstdio) A(_setmaxstdio, maxstdio) A(_CrtSetReportMode, zero) A(_CrtSetReportFile, zero) A(_CrtSetDbgFlag, zero) A(_CrtDbgReport, zero) A(_CrtDbgReportW, zero)
    D(_acmdln, &var_acmdln) D(_wcmdln, &var_wcmdln) D(_fmode, &crt_fmode) D(_commode, &var_commode) D(__initenv, &var_initenv) D(__winitenv, &var_winitenv) D(_iob, crt_iob) D(_environ, &env_a) D(_wenviron, &env_w)
    D(__argc, &var_argc) D(__argv, &var_argv) D(__wargv, &var_wargv) D(_pctype, &var_pctype) D(_pwctype, &var_pwctype) D(_ctype, ctab) D(_wctype, wtab) D(__mb_cur_max, &var_mbmax) D(_HUGE, &var_huge) D(_sys_nerr, &var_sys_nerr) D(_sys_errlist, var_sys_errlist)
    D(_daylight, &var_daylight) D(_timezone, &var_timezone) D(_dstbias, &var_dstbias) D(_tzname, var_tzname) D(_pgmptr, &var_pgm) D(_wpgmptr, &var_wpgm) D(__lc_codepage, &crt_codepage) D(_mbctype, mbctype_tab) D(_mbcasemap, mbctype_tab)
    D(_osver, &var_osver) D(_winver, &var_winver) D(_winmajor, &var_winmajor) D(_winminor, &var_winminor) D(_osplatform, &var_osplatform)

    // errno
    X(_errno) X(__doserrno) X(_get_errno) X(_set_errno) X(_get_doserrno) X(_set_doserrno) X(strerror) X(_strerror) X(strerror_s) X(_wcserror) X(__wcserror) X(_wcserror_s) X(_strerror_s) X(__wcserror_s) X(perror) X(_wperror) X(__sys_nerr) X(__sys_errlist)
    // môi trường
    X(getenv) X(_wgetenv) X(getenv_s) X(_wgetenv_s) X(_dupenv_s) X(_wdupenv_s) X(_putenv) X(_wputenv) X(_putenv_s) X(_wputenv_s) X(_searchenv) X(_wsearchenv) X(_searchenv_s) X(_wsearchenv_s) X(_getdrives)
    // locale, ký tự
    X(setlocale) X(_wsetlocale) X(localeconv) X(___lc_codepage_func) X(___lc_collate_cp_func) X(___mb_cur_max_func) A(___mb_cur_max_l_func, ___mb_cur_max_func) X(___lc_locale_name_func) X(___lc_handle_func)
    X(_get_current_locale) X(_create_locale) X(_wcreate_locale) X(_free_locale) A(_getmbcp, ___lc_codepage_func) A(_setmbcp, zero) A(__initialize_lconv_for_unsigned_char, zero) A(__lconv_init, zero)
    XL(isalpha) XL(isupper) XL(islower) XL(isdigit) XL(isxdigit) XL(isspace) XL(ispunct) XL(iscntrl) XL(isalnum) XL(isgraph) XL(isprint) XL(isblank) XL(iswalpha) XL(iswupper) XL(iswlower) XL(iswdigit) XL(iswxdigit) XL(iswspace) XL(iswpunct) XL(iswcntrl)
    XL(iswalnum) XL(iswgraph) XL(iswprint) XL(iswblank) XU(_isctype) XL(iswctype) A(is_wctype, iswctype) X(__isascii) A(iswascii, __isascii) X(__toascii) X(__iscsym) X(__iscsymf) A(__iswcsym, __iscsym) A(__iswcsymf, __iscsymf) A(_iswcsym_l, __iscsym)
    A(_iswcsymf_l, __iscsymf) A(isleadbyte, _ismbblead) A(_isleadbyte_l, _ismbblead) X(tolower) A(_tolower_l, tolower) X(toupper) A(_toupper_l, toupper) X(_tolower) X(_toupper) XL(towlower) XL(towupper) X(wctype) X(wctrans) X(towctrans) X(__pctype_func) X(__pwctype_func)
    X(mbrtowc) X(mbrlen) XL(mbtowc) XL(mblen) X(wcrtomb) XL(wctomb) X(wctomb_s) A(_wctomb_s_l, wctomb_s) X(wcrtomb_s) X(btowc) X(wctob) XL(mbstowcs) XL(wcstombs) X(mbsrtowcs) X(wcsrtombs) X(mbstowcs_s) A(_mbstowcs_s_l, mbstowcs_s)
    X(wcstombs_s) A(_wcstombs_s_l, wcstombs_s) X(mbsrtowcs_s) X(wcsrtombs_s) X(c16rtomb) X(c32rtomb) X(mbrtoc16) X(mbrtoc32) X(__p__mbctype) A(__p__mbcasemap, __p__mbctype)

    // bộ nhớ
    X(malloc) X(calloc) X(realloc) X(free) A(_malloc_base, malloc) A(_calloc_base, calloc) A(_realloc_base, realloc) A(_free_base, free) X(_msize) A(_msize_base, _msize) X(_expand) X(_recalloc) A(_recalloc_base, _recalloc)
    X(_aligned_malloc) X(_aligned_free) X(_aligned_realloc) X(_aligned_recalloc) X(_aligned_offset_malloc) X(_aligned_offset_realloc) X(_aligned_msize) X(_aligned_offset_recalloc) X(_heapchk) X(_heapwalk) A(_heapmin, zero) A(_heapset, _heapchk) X(_get_heap_handle)
    A(??2@YAPEAX_K@Z, malloc) A(??_U@YAPEAX_K@Z, malloc) A(??3@YAXPEAX@Z, free) A(??_V@YAXPEAX@Z, free) A(??3@YAXPEAX_K@Z, free) A(??_V@YAXPEAX_K@Z, free)
    X(memcpy) A(memmove, memcpy) X(memset) X(memcmp) X(memchr) XU(_memicmp) X(_memccpy) X(memcpy_s) A(memmove_s, memcpy_s) X(wmemcpy_s) A(wmemmove_s, wmemcpy_s) X(_swab)

    // chuỗi
    X(strlen) X(strcpy) X(strcat) X(strcmp) X(strncmp) X(strncpy) X(strncat) X(strchr) X(strrchr) X(strstr) X(strspn) X(strcspn) X(strpbrk) X(wcslen) X(wcscpy) X(wcscat) X(wcscmp) X(wcsncmp) X(wcsncpy) X(wcsncat) X(wcschr) X(wcsrchr) X(wcsstr)
    X(wcsspn) X(wcscspn) X(wcspbrk) X(__strncnt) XL(strcoll) XL(wcscoll) XL(strxfrm) XL(wcsxfrm) A(__wcsncnt, wcsnlen)
#define BOTH(M) /* hẹp, rộng */ \
    M(strnlen, wcsnlen) M(_strdup, _wcsdup) M(_stricmp, _wcsicmp) M(_strnicmp, _wcsnicmp) M(_strlwr, _wcslwr) M(_strupr, _wcsupr) M(_strlwr_s, _wcslwr_s) M(_strupr_s, _wcsupr_s) M(_strrev, _wcsrev) M(_strset, _wcsset) M(_strnset, _wcsnset) \
    M(_strset_s, _wcsset_s) M(_strnset_s, _wcsnset_s) M(strtok, wcstok) M(strtok_s, wcstok_s) M(strcpy_s, wcscpy_s) M(strcat_s, wcscat_s) M(strncpy_s, wcsncpy_s) M(strncat_s, wcsncat_s) M(_itoa, _itow) M(_ltoa, _ltow) M(_ultoa, _ultow) \
    M(_i64toa, _i64tow) M(_ui64toa, _ui64tow) M(_itoa_s, _itow_s) M(_ltoa_s, _ltow_s) M(_ultoa_s, _ultow_s) M(_i64toa_s, _i64tow_s) M(_ui64toa_s, _ui64tow_s) M(strtol, wcstol) M(strtoul, wcstoul) M(strtoll, wcstoll) M(strtoull, wcstoull) \
    M(atoi, _wtoi) M(atoll, _wtoi64) M(atof, _wtof) M(strtod, wcstod) M(strtof, wcstof) M(_splitpath, _wsplitpath) M(_splitpath_s, _wsplitpath_s) M(_makepath, _wmakepath) M(_makepath_s, _wmakepath_s)
#define XX(a, w) X(a) X(w)
    BOTH(XX)
    A(_strcmpi, _stricmp) A(_stricoll, _stricmp) A(_wcsicoll, _wcsicmp) A(_strncoll, strncmp) A(_wcsncoll, wcsncmp) A(_strnicoll, _strnicmp) A(_wcsnicoll, _wcsnicmp) A(_stricmp_l, _stricmp) A(_wcsicmp_l, _wcsicmp) A(_strnicmp_l, _strnicmp) A(_wcsnicmp_l, _wcsnicmp)
    A(_stricoll_l, _stricmp) A(_wcsicoll_l, _wcsicmp) A(_strncoll_l, strncmp) A(_wcsncoll_l, wcsncmp) A(_strnicoll_l, _strnicmp) A(_wcsnicoll_l, _wcsnicmp) A(_strlwr_l, _strlwr) A(_wcslwr_l, _wcslwr) A(_strupr_l, _strupr) A(_wcsupr_l, _wcsupr)
    A(_strlwr_s_l, _strlwr_s) A(_wcslwr_s_l, _wcslwr_s) A(_strupr_s_l, _strupr_s) A(_wcsupr_s_l, _wcsupr_s)
    A(atol, atoi) A(_wtol, _wtoi) A(_atoi64, atoll) A(_wtoll, _wtoi64) A(_atoi_l, atoi) A(_atol_l, atoi) A(_atoll_l, atoll) A(_atoi64_l, atoll) A(_wtoi_l, _wtoi) A(_wtol_l, _wtoi) A(_wtoll_l, _wtoi64) A(_wtoi64_l, _wtoi64) X(_atof_l) X(_wtof_l)
    A(_strtoi64, strtoll) A(_strtoui64, strtoull) A(_wcstoi64, wcstoll) A(_wcstoui64, wcstoull) A(strtoimax, strtoll) A(strtoumax, strtoull) A(wcstoimax, wcstoll) A(wcstoumax, wcstoull) A(_strtol_l, strtol) A(_strtoul_l, strtoul) A(_wcstol_l, wcstol) A(_wcstoul_l, wcstoul)
    A(_strtoll_l, strtoll) A(_strtoull_l, strtoull) A(_wcstoll_l, wcstoll) A(_wcstoull_l, wcstoull) A(_strtoi64_l, strtoll) A(_strtoui64_l, strtoull) A(_wcstoi64_l, wcstoll) A(_wcstoui64_l, wcstoull) A(_strtoimax_l, strtoll) A(_strtoumax_l, strtoull)
    A(_wcstoimax_l, wcstoll) A(_wcstoumax_l, wcstoull) X(_strtod_l) X(_wcstod_l) X(_strtof_l) X(_wcstof_l) A(strtold, strtod) A(wcstold, wcstod) A(_strtold_l, _strtod_l) A(_wcstold_l, _wcstod_l)
    X(_ecvt) X(_fcvt) X(_gcvt) X(_ecvt_s) X(_fcvt_s) X(_gcvt_s) X(_atodbl) X(_atoldbl) X(_atoflt) A(_atodbl_l, _atodbl) A(_atoldbl_l, _atoldbl) A(_atoflt_l, _atoflt)
    // _mbs
    A(_mbscpy, strcpy) A(_mbscat, strcat) A(_mbscmp, strcmp) A(_mbscoll, strcmp) X(_mbslen) A(_mbstrlen, _mbslen) A(_mbsnlen, _mbsnccnt) A(_mbstrnlen, _mbsnccnt) A(_mbschr, strchr) A(_mbsrchr, strrchr) A(_mbsstr, strstr) A(_mbsspn, strspn) A(_mbscspn, strcspn)
    A(_mbspbrk, strpbrk) A(_mbsncpy, strncpy) A(_mbsnbcpy, strncpy) A(_mbsncat, strncat) A(_mbsnbcat, strncat) A(_mbsncmp, strncmp) A(_mbsnbcmp, strncmp) A(_mbsicmp, _stricmp) A(_mbsicoll, _stricmp) A(_mbsnicmp, _strnicmp) A(_mbsnbicmp, _strnicmp)
    A(_mbslwr, _strlwr) A(_mbsupr, _strupr) A(_mbslwr_s, _strlwr_s) A(_mbsupr_s, _strupr_s) A(_mbsrev, _strrev) A(_mbsset, _strset) A(_mbsdup, _strdup) A(_mbstok, strtok) A(_mbstok_s, strtok_s) A(_mbscpy_s, strcpy_s) A(_mbscat_s, strcat_s) A(_mbsncpy_s, strncpy_s)
    A(_mbsnbcpy_s, strncpy_s) A(_mbsncat_s, strncat_s) A(_mbsnbcat_s, strncat_s) X(_mbsnbcnt) X(_mbsnccnt) X(_mbsinc) X(_mbsdec) X(_mbsnextc) X(_mbsninc) X(_mbccpy) X(_mbclen) A(_mbsnbcoll, strncmp) A(_mbsncoll, strncmp) A(_mbsnicoll, _strnicmp) A(_mbsnbicoll, _strnicmp) A(_mbsnset, _strnset) A(_mbsnbset, _strnset) A(_mbsset_s, _strset_s) A(_mbsnset_s, _strnset_s) A(_mbsnbset_s, _strnset_s)
    A(_mbctombb, same) A(_mbbtombc, same) A(_mbctolower, tolower) A(_mbctoupper, toupper)
    X(_ismbblead) A(_ismbbtrail, zero) A(_ismbblead_l, _ismbblead) A(_ismbbtrail_l, zero) A(_ismbslead, zero) A(_ismbstrail, zero) A(_ismbcspace, isspace) A(_ismbcdigit, isdigit) A(_ismbcalpha, isalpha) A(_ismbcalnum, isalnum) A(_ismbcupper, isupper)
    A(_ismbclower, islower) A(_ismbcprint, isprint) A(_ismbcpunct, ispunct) A(_ismbcgraph, isgraph) A(_ismbclegal, one) A(_mbbtype, zero) A(_mbsbtype, zero)

    // toán
    XF(acos) XF(asin) XF(atan) XF(cos) XF(cosh) XF(exp) XF(fabs) XF(log) XF(log10) XF(sin) XF(sinh) XF(sqrt) XF(tan) XF(tanh) XF(ceil) XF(floor) XF(trunc) XF(round) XF(acosh) XF(asinh) XF(atanh) XF(cbrt) XF(erf) XF(erfc) XF(exp2) XF(expm1)
    XF(lgamma) XF(log1p) XF(log2) XF(logb) XF(tgamma) XF(atan2) XF(fmod) XF(pow) XF(hypot) XF(copysign) XF(fdim) XF(fmax) XF(fmin) XF(nextafter) XF(remainder) XF(rint) A(nearbyint, rint) A(nearbyintf, rintf) A(nearbyintl, rint)
    XF(lrint) XF(llrint) XF(lround) XF(llround) XF(fma) XF(remquo) XF(ilogb) XF(nan) XF(modf) X(frexp) A(frexpl, frexp) X(ldexp) A(ldexpl, ldexp) A(scalbn, ldexp) A(scalbln, ldexp) A(scalbnl, ldexp) A(scalblnl, ldexp) X(scalbnf) A(scalblnf, scalbnf)
    A(_scalb, ldexp) A(_scalbf, scalbnf) A(nexttoward, nextafter) A(nexttowardl, nextafter) X(nexttowardf) A(_hypot, hypot) A(_hypotf, hypotf) A(_copysign, copysign) A(_copysignf, copysignf) A(_nextafter, nextafter) A(_nextafterf, nextafterf) A(_logb, logb) A(_logbf, logbf)
    X(_chgsign) X(_chgsignf) X(_j0) X(_j1) X(_jn) X(_y0) X(_y1) X(_yn) X(_cabs) X(_finite) X(_finitef) X(_isnan) X(_isnanf) X(_fpclass) X(_fpclassf) X(_dclass) X(_fdclass) A(_ldclass, _dclass) X(_dtest) X(_fdtest) A(_ldtest, _dtest) X(_dsign) X(_fdsign) A(_ldsign, _dsign)
    X(_dpcomp) X(_fdpcomp) A(_ldpcomp, _dpcomp) X(abs) A(labs, abs) X(llabs) A(_abs64, llabs) A(imaxabs, llabs) X(div) A(ldiv, div) X(lldiv) A(imaxdiv, lldiv) X(_rotl) X(_rotr) A(_lrotl, _rotl) A(_lrotr, _rotr) X(_rotl64) X(_rotr64) X(_byteswap_ushort) X(_byteswap_ulong) X(_byteswap_uint64)
    X(_controlfp) X(_control87) X(_controlfp_s) A(_set_controlfp, _controlfp) X(_statusfp) X(_clearfp) X(_fpreset) X(fegetround) X(fesetround) X(fegetenv) X(fesetenv) X(feholdexcept) X(fetestexcept) X(feclearexcept) X(feraiseexcept) X(feupdateenv) X(fegetexceptflag) X(fesetexceptflag) A(__fpe_flt_rounds, one)
    X(rand) X(srand) X(rand_s)

    // thời gian
    X(_time64) A(time, _time64) X(_time32) X(clock) X(difftime) A(_difftime64, difftime) X(_difftime32) X(_gmtime64) A(gmtime, _gmtime64) X(_gmtime32) X(_localtime64) A(localtime, _localtime64) X(_localtime32) X(_gmtime64_s) X(_gmtime32_s) X(_localtime64_s) X(_localtime32_s)
    X(_mktime64) A(mktime, _mktime64) X(_mktime32) X(_mkgmtime64) A(_mkgmtime, _mkgmtime64) X(_mkgmtime32) X(asctime) X(asctime_s) X(_wasctime) X(_wasctime_s) X(_ctime64) A(ctime, _ctime64) X(_ctime32) X(_ctime64_s) X(_ctime32_s) X(_wctime64) A(_wctime, _wctime64) X(_wctime32) X(_wctime64_s)
    XL(strftime) XL(wcsftime) A(_Strftime, strftime) A(_Wcsftime, wcsftime) X(_strdate) X(_strtime) X(_strdate_s) X(_strtime_s) X(_wstrdate) X(_wstrtime) X(_ftime64) A(_ftime, _ftime64) A(_ftime64_s, _ftime64) A(_ftime_s, _ftime64) X(_ftime32) A(_ftime32_s, _ftime32)
    X(_wstrdate_s) X(_wstrtime_s) X(_wctime32_s) X(_getsystime) X(_timespec32_get) X(_timespec64_get) A(timespec_get, _timespec64_get) X(_tzset) X(__p__timezone) X(__p__daylight) X(__p__dstbias) X(__p__tzname) A(__timezone, __p__timezone) A(__daylight, __p__daylight) A(__dstbias, __p__dstbias) A(__tzname, __p__tzname)
    X(_get_timezone) X(_get_daylight) X(_get_dstbias) X(_get_tzname) X(_Getdays) X(_Getmonths) X(_W_Getdays) X(_W_Getmonths) X(_Gettnames) A(_W_Gettnames, _Gettnames)

    // setjmp, luồng, tiến trình
    X(_setjmp) A(_setjmpex, _setjmp) A(setjmp, _setjmp) A(__intrinsic_setjmp, _setjmp) A(__intrinsic_setjmpex, _setjmp) X(longjmp)
    X(_beginthread) X(_beginthreadex) X(_endthread) X(_endthreadex) X(__threadid) X(__threadhandle) X(_getpid) X(_sleep) X(_beep) X(system) X(_wsystem) 

    CRT_EXT
    CRT_EXT_L

    // C++ của msvcrt
    X(__std_exception_copy) X(__std_exception_destroy) X(__std_type_info_name) X(__std_type_info_compare) X(__std_type_info_hash) A(__std_type_info_destroy_list, zero) A(__unDName, zero) A(__unDNameEx, zero)
    A(_calloc_crt, calloc) A(_malloc_crt, malloc) A(__clean_type_info_names_internal, zero) A(?_type_info_dtor_internal_method@type_info@@QEAAXXZ, zero) // msvcr100-120: phần khởi động của DLL liên kết tĩnh gọi tới
    A(??1type_info@@UEAA@XZ, zero) A(??8type_info@@QEBAHAEBV0@@Z, ti_eq) A(??9type_info@@QEBAHAEBV0@@Z, ti_ne) A(?name@type_info@@QEBAPEBDXZ, ti_name) A(?raw_name@type_info@@QEBAPEBDXZ, ti_raw) A(?before@type_info@@QEBAHAEBV1@@Z, ti_before)

    V(__RTDynamicCast) V(__RTtypeid) V(__RTCastToVoid) V(_set_se_translator)
    V(memcpy) { "vcruntime140", "memmove", crt_memcpy, NULL }, V(memset) V(memcmp) V(memchr) V(strchr) V(strrchr) V(strstr) V(wcschr) V(wcsrchr) V(wcsstr) V(longjmp) V(_purecall) V(_set_purecall_handler) V(_get_purecall_handler)
    V(__std_exception_copy) V(__std_exception_destroy) V(__std_type_info_name) V(__std_type_info_compare) V(__std_type_info_hash) V(__report_gsfailure)
    { "vcruntime140", "__std_type_info_destroy_list", crt_zero, NULL }, { "vcruntime140", "__intrinsic_setjmp", crt__setjmp, NULL }, { "vcruntime140", "__intrinsic_setjmpex", crt__setjmp, NULL }, { "vcruntime140", "_setjmp", crt__setjmp, NULL },
    { "vcruntime140", "_setjmpex", crt__setjmp, NULL }, { "vcruntime140", "__telemetry_main_invoke_trigger", crt_zero, NULL }, { "vcruntime140", "__telemetry_main_return_trigger", crt_zero, NULL }, { "vcruntime140", "_get_unexpected", crt_zero, NULL },
    { NULL, NULL, NULL, NULL }
};

#else // ============================================================ phần mẫu: CH là char hoặc u16
#define T(x) N(x##_a, x##_w)

static size_t T(len)(const CH *s) { size_t n = 0; while (s[n]) n++; return n; }
static size_t T(nlen)(const CH *s, size_t cap) { size_t n = 0; while (n < cap && s[n]) n++; return n; }
static u32 T(low)(u32 ch) { return N(ch - 'A' < 26u ? ch + 32 : ch, wlower(ch)); }
static u32 T(up)(u32 ch) { return N(ch - 'a' < 26u ? ch - 32 : ch, wupper(ch)); }
static u64 T(icmp)(const CH *a, const CH *b, u64 n) {
    for (; n; n--, a++, b++) {
        u32 x = T(low)((UCH)*a), y = T(low)((UCH)*b);
        if (x != y) return x < y ? NEG : 1;
        if (!x) break;
    }
    return 0;
}
FN(N(strnlen, wcsnlen)) { return arg(c, 0) ? T(nlen)(P(CH, 0), arg(c, 1)) : 0; }
FN(N(strcoll, wcscoll)) { return N(sign(strcmp(P(char, 0), P(char, 1))), wcmp(P(u16, 0), P(u16, 1), NEG)); }
FN(N(strxfrm, wcsxfrm)) { CH *d = P(CH, 0); const CH *s = P(CH, 1); size_t cap = arg(c, 2), n = T(len)(s); if (d && cap) { size_t k = MIN(n, cap - 1); memcpy(d, s, k * sizeof(CH)); d[k] = 0; } return n; }
FN(N(_strdup, _wcsdup)) { const CH *s = P(CH, 0); if (!s) return 0; size_t n = (T(len)(s) + 1) * sizeof(CH); void *p = malloc(n); if (p) memcpy(p, s, n); return mem_ret(p); }
FN(N(_stricmp, _wcsicmp)) { return T(icmp)(P(CH, 0), P(CH, 1), NEG); }
FN(N(_strnicmp, _wcsnicmp)) { return T(icmp)(P(CH, 0), P(CH, 1), arg(c, 2)); }
FN(N(_strlwr, _wcslwr)) { for (CH *s = P(CH, 0); *s; s++) *s = (CH)T(low)((UCH)*s); return arg(c, 0); }
FN(N(_strupr, _wcsupr)) { for (CH *s = P(CH, 0); *s; s++) *s = (CH)T(up)((UCH)*s); return arg(c, 0); }
static u64 T(case_s)(Cpu *c, bool up) {
    CH *s = P(CH, 0); u64 cap = arg(c, 1);
    if (!s || T(nlen)(s, cap) >= cap) { if (s && cap) *s = 0; crt_invalid(c, W_EINVAL); return W_EINVAL; }
    for (; *s; s++) *s = (CH)(up ? T(up)((UCH)*s) : T(low)((UCH)*s));
    return 0;
}
FN(N(_strlwr_s, _wcslwr_s)) { return T(case_s)(c, false); }
FN(N(_strupr_s, _wcsupr_s)) { return T(case_s)(c, true); }
FN(N(_strrev, _wcsrev)) { CH *s = P(CH, 0); size_t n = T(len)(s); for (size_t i = 0; i < n / 2; i++) { CH t = s[i]; s[i] = s[n - 1 - i]; s[n - 1 - i] = t; } return (u64)s; }
FN(N(_strset, _wcsset)) { for (CH *s = P(CH, 0); *s; s++) *s = (CH)arg(c, 1); return arg(c, 0); }
FN(N(_strnset, _wcsnset)) { u64 n = arg(c, 2); for (CH *s = P(CH, 0); n && *s; s++, n--) *s = (CH)arg(c, 1); return arg(c, 0); }
FN(N(_strset_s, _wcsset_s)) { CH *s = P(CH, 0); if (!s || T(nlen)(s, arg(c, 1)) >= arg(c, 1)) return W_EINVAL; for (; *s; s++) *s = (CH)arg(c, 2); return 0; }
FN(N(_strnset_s, _wcsnset_s)) { CH *s = P(CH, 0); u64 n = arg(c, 3); if (!s || T(nlen)(s, arg(c, 1)) >= arg(c, 1)) return W_EINVAL; for (; n && *s; s++, n--) *s = (CH)arg(c, 2); return 0; }

static bool T(in_set)(const CH *set, CH ch) { for (; *set; set++) if (*set == ch) return true; return false; }
static u64 T(tok)(CH *s, const CH *set, CH **save) {
    if (!s && !(s = *save)) return 0;
    while (*s && T(in_set)(set, *s)) s++;
    if (!*s) { *save = s; return 0; }
    CH *b = s;
    while (*s && !T(in_set)(set, *s)) s++;
    if (*s) *s++ = 0;
    *save = s;
    return (u64)b;
}
FN(N(strtok, wcstok)) { // wcstok của ucrt có thêm con trỏ trạng thái, của msvcrt thì không
    CH **save = &tls.N(tok, wtok);
    if (sizeof(CH) == 2 && UCRT && arg(c, 2)) save = P(CH *, 2);
    return T(tok)(P(CH, 0), P(CH, 1), save);
}
FN(N(strtok_s, wcstok_s)) { CH **save = P(CH *, 2); if (!save || !arg(c, 1) || (!arg(c, 0) && !*save)) { crt_invalid(c, W_EINVAL); return 0; } return T(tok)(P(CH, 0), P(CH, 1), save); }

// Các bản _s: lỗi thì để đích rỗng
static u64 T(put_s)(Cpu *c, CH *d, u64 cap, u64 from, const CH *s, u64 count) { // nối s vào d tại from
    if (!d || !cap) { crt_invalid(c, W_EINVAL); return W_EINVAL; }
    if (!s) { if (count) { *d = 0; crt_invalid(c, W_EINVAL); return W_EINVAL; } d[from] = 0; return 0; }
    u64 n = T(nlen)(s, MIN(count, cap - from));
    bool trunc = count == NEG - 1;
    if (from + n >= cap) {
        if (trunc) { memmove(d + from, s, (cap - from - 1) * sizeof(CH)); d[cap - 1] = 0; return W_STRUNCATE; }
        *d = 0;
        crt_invalid(c, W_ERANGE);
        return W_ERANGE;
    }
    memmove(d + from, s, n * sizeof(CH));
    d[from + n] = 0;
    return 0;
}
static u64 T(count)(u64 n) { return n == NEG || (wow_on && (u32)n == ~0u) ? NEG - 1 : n; } // _TRUNCATE được đánh dấu riêng để không lẫn với "không giới hạn"
FN(N(strcpy_s, wcscpy_s)) { const CH *s = P(CH, 2); if (!s && arg(c, 0) && arg(c, 1)) { *P(CH, 0) = 0; crt_invalid(c, W_EINVAL); return W_EINVAL; } return T(put_s)(c, P(CH, 0), arg(c, 1), 0, s, NEG); }
FN(N(strncpy_s, wcsncpy_s)) { if (!arg(c, 0) && !arg(c, 1) && !arg(c, 3)) return 0; return T(put_s)(c, P(CH, 0), arg(c, 1), 0, P(CH, 2), T(count)(arg(c, 3))); }
static u64 T(cat_s)(Cpu *c, u64 count) {
    CH *d = P(CH, 0); u64 cap = arg(c, 1), n = d ? T(nlen)(d, cap) : 0;
    if (!d || n >= cap) { if (d && cap) *d = 0; crt_invalid(c, W_EINVAL); return W_EINVAL; }
    return T(put_s)(c, d, cap, n, P(CH, 2), count);
}
FN(N(strcat_s, wcscat_s)) { return T(cat_s)(c, NEG); }
FN(N(strncat_s, wcsncat_s)) { return T(cat_s)(c, T(count)(arg(c, 3))); }

// ---- số thành chuỗi ----
static bool T(put_int)(CH *o, u64 cap, u64 v, bool neg, u32 radix) {
    char t[72]; int n = 0;
    do t[n++] = "0123456789abcdefghijklmnopqrstuvwxyz"[v % radix]; while (v /= radix);
    if (neg) t[n++] = '-';
    if ((u64)n >= cap) return false;
    while (n) *o++ = (CH)t[--n];
    *o = 0;
    return true;
}
static u64 T(to_str)(Cpu *c, u64 v, i64 s, bool sign_, bool safe) { // (số, buf, cơ số) hoặc (số, buf, cỡ, cơ số)
    CH *o = P(CH, 1); u64 cap = safe ? arg(c, 2) : NEG; u32 radix = safe ? U32(3) : U32(2);
    bool neg = sign_ && radix == 10 && s < 0;
    if (!o || !cap || radix < 2 || radix > 36) { if (o && cap) *o = 0; crt_invalid(c, W_EINVAL); return safe ? W_EINVAL : (u64)o; }
    if (!T(put_int)(o, cap, neg ? 0 - (u64)s : v, neg, radix)) { *o = 0; crt_invalid(c, W_ERANGE); return W_ERANGE; }
    return safe ? 0 : (u64)o;
}
FN(N(_itoa, _itow)) { return T(to_str)(c, U32(0), I32(0), true, false); }
FN(N(_ltoa, _ltow)) { return T(to_str)(c, U32(0), I32(0), true, false); }
FN(N(_ultoa, _ultow)) { return T(to_str)(c, U32(0), 0, false, false); }
FN(N(_i64toa, _i64tow)) { return T(to_str)(c, arg(c, 0), (i64)arg(c, 0), true, false); }
FN(N(_ui64toa, _ui64tow)) { return T(to_str)(c, arg(c, 0), 0, false, false); }
FN(N(_itoa_s, _itow_s)) { return T(to_str)(c, U32(0), I32(0), true, true); }
FN(N(_ltoa_s, _ltow_s)) { return T(to_str)(c, U32(0), I32(0), true, true); }
FN(N(_ultoa_s, _ultow_s)) { return T(to_str)(c, U32(0), 0, false, true); }
FN(N(_i64toa_s, _i64tow_s)) { return T(to_str)(c, arg(c, 0), (i64)arg(c, 0), true, true); }
FN(N(_ui64toa_s, _ui64tow_s)) { return T(to_str)(c, arg(c, 0), 0, false, true); }

// ---- chuỗi thành số ----
static u64 T(parse)(const CH *s, CH **end, i32 base, bool *neg, bool *over) {
    const CH *p = s, *last = s;
    u64 v = 0;
    *neg = *over = false;
    if (base < 0 || base == 1 || base > 36) { ERR = W_EINVAL; if (end) *end = (CH *)s; return 0; }
    while (*p == ' ' || (*p >= 9 && *p <= 13)) p++;
    if (*p == '-' || *p == '+') *neg = *p++ == '-';
    if ((base == 0 || base == 16) && p[0] == '0' && (p[1] | 32) == 'x') {
        u32 d = (UCH)p[2];
        if (d - '0' < 10u || (d | 32) - 'a' < 6u) { p += 2; base = 16; }
        else { if (end) *end = (CH *)s; return 0; }  // "0x" trơ trọi: CRT Windows coi là không có số nào
    }
    if (!base) base = *p == '0' ? 8 : 10;
    for (;; p++) {
        u32 ch = (UCH)*p, d = ch - '0' < 10u ? ch - '0' : (ch | 32) - 'a' < 26u && ch < 128 ? (ch | 32) - 'a' + 10 : 99;
        if (d >= (u32)base) break;
        if (__builtin_mul_overflow(v, (u64)base, &v) || __builtin_add_overflow(v, (u64)d, &v)) { *over = true; v = NEG; }
        last = p + 1;
    }
    if (end) *end = (CH *)last;
    return v;
}
static i64 T(sint)(const CH *s, CH **end, i32 base, u64 max) { // max: số dương lớn nhất
    bool neg, over; u64 v = T(parse)(s, end, base, &neg, &over);
    if (over || v > max + neg) { ERR = W_ERANGE; return neg ? -(i64)max - 1 : (i64)max; }
    return (i64)(neg ? 0 - v : v);
}
static u64 T(uint)(const CH *s, CH **end, i32 base, u64 max) {
    bool neg, over; u64 v = T(parse)(s, end, base, &neg, &over);
    if (over || v > max) { ERR = W_ERANGE; return max; }
    return (neg ? 0 - v : v) & max;
}
#define NOSTR(bad) if (!arg(c, 0)) { crt_invalid(c, W_EINVAL); return bad; }
FN(N(strtol, wcstol)) { NOSTR(0) return (u64)T(sint)(P(CH, 0), P(CH *, 1), I32(2), INT32_MAX); }
FN(N(strtoul, wcstoul)) { NOSTR(0) return T(uint)(P(CH, 0), P(CH *, 1), I32(2), UINT32_MAX); }
FN(N(strtoll, wcstoll)) { NOSTR(0) return (u64)T(sint)(P(CH, 0), P(CH *, 1), I32(2), INT64_MAX); }
FN(N(strtoull, wcstoull)) { NOSTR(0) return T(uint)(P(CH, 0), P(CH *, 1), I32(2), UINT64_MAX); }
FN(N(atoi, _wtoi)) { NOSTR(0) if (!UCRT) { const CH *s = P(CH, 0); bool neg; u32 v = 0; while (*s == ' ' || (*s >= 9 && *s <= 13)) s++; neg = *s == '-'; if (neg || *s == '+') s++; for (; (u32)(UCH)*s - '0' < 10u; s++) v = v * 10 + (u32)(UCH)*s - '0'; return neg ? 0u - v : v; } // msvcrt để tràn
    return (u64)T(sint)(P(CH, 0), NULL, 10, INT32_MAX); }
FN(N(atoll, _wtoi64)) { NOSTR(0) return (u64)T(sint)(P(CH, 0), NULL, 10, INT64_MAX); }
static double T(dbl)(const CH *s, CH **end, bool f, const char point) { // f: làm tròn thẳng về float
    if (!s) { if (end) *end = NULL; return 0; }
    // Chép phần có thể là số ra vùng riêng: dấu thập phân theo ngôn ngữ đang đặt, và msvcrt không hiểu hex, inf, nan
    char t[256], *b = t, *e; size_t skip = 0, n = 0, start;
    while (s[skip] == ' ' || (s[skip] >= 9 && s[skip] <= 13)) skip++;
    for (u32 ch; (ch = (UCH)s[skip + n]) - '0' < 10u || (ch | 32) - 'a' < 26u || ch == '.' || ch == '+' || ch == '-' || ch == '(' || ch == ')' || ch == '_' || ch == (u8)point;) { if (ch > 127) break; n++; }
    if (n >= sizeof t) b = malloc(n + 1);
    for (size_t i = 0; i < n; i++) b[i] = (char)s[skip + i];
    b[n] = 0; start = *b == '-' || *b == '+';
    if (point != '.') {
        size_t i = strcspn(b, (char[]){ '.', point, 0 });
        if (b[i] == '.') b[i] = 0;
        else if (b[i]) { b[i] = '.'; b[i + 1 + strcspn(b + i + 1, (char[]){ '.', point, 0 })] = 0; }
    }
    if (!UCRT) { if ((b[start] | 32) == 'i' || (b[start] | 32) == 'n') b[start] = 0; else if (b[start] == '0' && (b[start + 1] | 32) == 'x') b[start + 1] = 0; }
    errno = 0;
    double v = f ? (double)strtof(b, &e) : strtod(b, &e);
    size_t used = e == b ? 0 : skip + (size_t)(e - b);
    if (b != t) free(b);
    if (errno == ERANGE && (v == 0 || isinf(v))) ERR = W_ERANGE; // số dưới chuẩn không phải là lỗi
    if (end) *end = (CH *)s + used;
    return v;
}
FN(N(strtod, wcstod)) { return retd(c, T(dbl)(P(CH, 0), P(CH *, 1), false, crt_point)); }
FN(N(strtof, wcstof)) { return retf(c, (float)T(dbl)(P(CH, 0), P(CH *, 1), true, crt_point)); }
FN(N(_strtod_l, _wcstod_l)) { return retd(c, T(dbl)(P(CH, 0), P(CH *, 1), false, crt_locale_point(P(void, 2)))); }
FN(N(_strtof_l, _wcstof_l)) { return retf(c, (float)T(dbl)(P(CH, 0), P(CH *, 1), true, crt_locale_point(P(void, 2)))); }
FN(N(_atof_l, _wtof_l)) { return retd(c, T(dbl)(P(CH, 0), NULL, false, crt_locale_point(P(void, 1)))); }
FN(N(atof, _wtof)) { return retd(c, T(dbl)(P(CH, 0), NULL, false, crt_point)); }

// ---- đường dẫn ----
static u64 T(split)(Cpu *c, const CH *p, CH *o[4], const u64 cap[4]) { // ổ đĩa, thư mục, tên, đuôi
    const CH *part[4]; u64 n[4];
    if (!p) { crt_invalid(c, W_EINVAL); return W_EINVAL; }
    part[0] = p; n[0] = p[0] && p[1] == ':' ? 2 : 0; p += n[0];
    const CH *name = p, *e, *dot = NULL;
    for (const CH *q = p; *q; q++) if (*q == '/' || *q == '\\') name = q + 1;
    for (e = name; *e; e++) if (*e == '.') dot = e;
    if (!dot) dot = e;
    part[1] = p; n[1] = (u64)(name - p); part[2] = name; n[2] = (u64)(dot - name); part[3] = dot; n[3] = (u64)(e - dot);
    for (int i = 0; i < 4; i++) {
        if (!o[i]) continue;
        if (n[i] >= cap[i]) { for (int j = 0; j < 4; j++) if (o[j] && cap[j]) *o[j] = 0; crt_invalid(c, W_ERANGE); return W_ERANGE; }
        memcpy(o[i], part[i], n[i] * sizeof(CH));
        o[i][n[i]] = 0;
    }
    return 0;
}
FN(N(_splitpath, _wsplitpath)) { CH *o[4] = { P(CH, 1), P(CH, 2), P(CH, 3), P(CH, 4) }; u64 cap[4] = { 3, 256, 256, 256 }; T(split)(c, P(CH, 0), o, cap); return 0; }
FN(N(_splitpath_s, _wsplitpath_s)) { CH *o[4] = { P(CH, 1), P(CH, 3), P(CH, 5), P(CH, 7) }; u64 cap[4] = { arg(c, 2), arg(c, 4), arg(c, 6), arg(c, 8) }; return T(split)(c, P(CH, 0), o, cap); }
static u64 T(make)(Cpu *c, CH *o, u64 cap, int k) {
    const CH *dr = P(CH, k), *dir = P(CH, k + 1), *name = P(CH, k + 2), *ext = P(CH, k + 3); u64 n = 0;
#define PUTC(ch) do { if (n + 1 >= cap) { if (o && cap) *o = 0; crt_invalid(c, W_ERANGE); return W_ERANGE; } o[n++] = (CH)(ch); } while (0)
    if (!o || !cap) { crt_invalid(c, W_EINVAL); return W_EINVAL; }
    if (dr && *dr) { PUTC(*dr); PUTC(':'); }
    if (dir && *dir) { while (*dir) { PUTC(*dir); dir++; } if (dir[-1] != '/' && dir[-1] != '\\') PUTC('\\'); }
    if (name) while (*name) { PUTC(*name); name++; }
    if (ext && *ext) { if (*ext != '.') PUTC('.'); while (*ext) { PUTC(*ext); ext++; } }
    o[n] = 0;
    return 0;
#undef PUTC
}
FN(N(_makepath, _wmakepath)) { T(make)(c, P(CH, 0), 260, 1); return 0; }
FN(N(_makepath_s, _wmakepath_s)) { return T(make)(c, P(CH, 0), arg(c, 1), 2); }
#undef T
#undef NOSTR
#endif
