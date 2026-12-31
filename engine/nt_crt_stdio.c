// stdio của thư viện C trên Windows: lowio (_open, _read...), FILE, printf, scanf, thư mục và tìm tệp.
// Bảng xuất hàm nằm ở cuối nt_crt.c.
#define _GNU_SOURCE
#include "nt_obj.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <strings.h>
#include <sys/stat.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>
#include <poll.h>

// ---- chung với nt_crt.c ----
int *crt_err(void);                                   // errno kiểu Windows của luồng này
void crt_fail(void);                                  // chép errno của máy sang errno Windows
void crt_fail_win(u32 e);                             // chép mã lỗi Windows sang errno
void crt_invalid(Cpu *c, int e);                      // tham số sai: đặt errno, gọi handler nếu chương trình có đặt
char crt_locale_point(const void *locale);           // nt_crt.c: dấu thập phân của một _locale_t, NULL là của chương trình
static __thread char point_l;                        // dấu riêng của lời gọi printf, scanf có kèm _locale_t
#define POINT (point_l ? point_l : crt_point)
extern char crt_point;                               // nt_crt.c
extern bool crt_ucrt;                                 // chương trình dùng ucrt, không phải msvcrt
extern u64 msvcrt_low, msvcrt_size, ucrt_low, ucrt_size;                  // pe.c
#define UCRT (self->cpu.rip - msvcrt_low < msvcrt_size ? false : crt_ucrt || self->cpu.rip - ucrt_low < ucrt_size) // xem nt_crt.c
extern int crt_fmode, crt_umask;
size_t crt_narrow(const u16 *s, size_t n, char *out, size_t cap, bool strict); // SIZE_MAX khi strict mà không đổi được
size_t crt_widen(const char *s, size_t n, u16 *out, size_t cap, bool strict);
int crt_utf8_put(char *o, u32 cp);
extern int crt_codepage;                              // 0: locale "C"; 65001: UTF-8; khác: một byte một ký tự
const char *crt_env(const char *name);
void crt_stdio_flush(void);

enum { W_ENOENT = 2, W_EBADF = 9, W_EACCES = 13, W_EEXIST = 17, W_EINVAL = 22, W_EMFILE = 24, W_ERANGE = 34, W_EILSEQ = 42, PMAX = 4096 };
#define ERR (*crt_err())
#define UNUSED __attribute__((unused))
#define FN(n) u64 crt_##n(Cpu *c UNUSED)
#define NEG ((u64)-1)
#define MIN(a, b) ((a) < (b) ? (a) : (b))

// Gọi một hàm kernel32 từ C. Đọc hết tham số của mình trước, vì thanh ghi sẽ bị ghi đè.
#define K32(name, ...) ({ static u64 at; u64 v_[] = { __VA_ARGS__ }; if (!at) at = api_address("kernel32", name); at ? guest_call(c, at, sizeof v_ / 8, v_) : 0; })

static inline u32 at(const void *s, size_t i, bool w) { return w ? ((const u16 *)s)[i] : ((const u8 *)s)[i]; }
static inline void put_at(void *s, size_t i, bool w, u32 v) { if (w) ((u16 *)s)[i] = (u16)v; else ((char *)s)[i] = (char)v; }

// ======================== lowio: số hiệu tệp ========================
enum {
    O_W_WRONLY = 1, O_W_RDWR = 2, O_W_APPEND = 8, O_W_TEMP = 0x40, O_W_CREAT = 0x100, O_W_TRUNC = 0x200, O_W_EXCL = 0x400,
    O_W_TEXT = 0x4000, O_W_BINARY = 0x8000, O_W_WTEXT = 0x10000, O_W_U16TEXT = 0x20000, O_W_U8TEXT = 0x40000
};
enum { UNI_NONE, UNI_16, UNI_8 };
typedef struct {
    int host;                 // fd của máy, -1 nếu chỉ có handle
    bool used, text, append, own_handle;
    u8 uni;
    int pend;                 // byte đọc dư khi dò LF sau CR, -1 là không có
    u64 handle;               // HANDLE đã trao cho chương trình
    char *tmp;                // tệp phải xóa khi đóng (_O_TEMPORARY)
} Fd;
#define NFD 8192
static Fd fds[NFD];           // 0..2 được đặt trong stdio_init
static pthread_mutex_t fd_mu = PTHREAD_MUTEX_INITIALIZER;

static Fd *fd_get(int i) {
    if (i < 0 || i >= NFD || !fds[i].used) { ERR = W_EBADF; return NULL; }
    return &fds[i];
}
static int fd_add(Fd v) {
    pthread_mutex_lock(&fd_mu);
    int i = 0;
    while (i < NFD && fds[i].used) i++;
    if (i < NFD) { fds[i] = v; fds[i].used = true; fds[i].pend = -1; } else { i = -1; ERR = W_EMFILE; }
    pthread_mutex_unlock(&fd_mu);
    return i;
}
static bool fd_translates(const Fd *d) { return d->text && d->uni != UNI_16; }

static i64 raw_read(Fd *d, void *buf, size_t n) {
    if (!n) return 0;
    if (d->pend >= 0) { *(u8 *)buf = (u8)d->pend; d->pend = -1; return 1; }
    if (d->host < 0) {
        Cpu *c = &self->cpu; u32 got = 0;
        if (!K32("ReadFile", d->handle, (u64)buf, n, (u64)&got, 0) && get_err(c) != 109 && get_err(c) != 38) { crt_fail_win(get_err(c)); return -1; }
        return got;
    }
    ssize_t r;
    do r = read(d->host, buf, n); while (r < 0 && errno == EINTR);
    if (r < 0) crt_fail();
    return r;
}
static i64 raw_write(Fd *d, const char *p, size_t n) {
    size_t done = 0;
    while (done < n) {
        if (d->host < 0) {
            Cpu *c = &self->cpu; u32 put = 0;
            if (!K32("WriteFile", d->handle, (u64)(p + done), n - done, (u64)&put, 0) || !put) { crt_fail_win(get_err(c)); break; }
            done += put;
            continue;
        }
        ssize_t r = write(d->host, p + done, n - done);
        if (r < 0) {
            if (errno == EINTR) continue;
            if (errno == EAGAIN) { struct pollfd q = { d->host, POLLOUT, 0 }; poll(&q, 1, -1); continue; }
            crt_fail();
            break;
        }
        done += (size_t)r;
    }
    return done || !n ? (i64)done : -1;
}
static i64 fd_seek(Fd *d, i64 off, int whence) {
    if (whence == SEEK_CUR && d->pend >= 0) off--;
    d->pend = -1;
    if (d->host < 0) {
        Cpu *c = &self->cpu; i64 at_ = 0;
        if (!K32("SetFilePointerEx", d->handle, (u64)off, (u64)&at_, (u64)whence)) { crt_fail_win(get_err(c)); return -1; }
        return at_;
    }
    i64 r = lseek(d->host, off, whence);
    if (r < 0) crt_fail();
    return r;
}
static i64 fd_tell(Fd *d) {
    int p = d->pend;
    if (d->host < 0) return fd_seek(d, 0, SEEK_CUR);
    i64 r = lseek(d->host, 0, SEEK_CUR);
    if (r < 0) crt_fail();
    return r < 0 ? r : r - (p >= 0);
}

// CRLF thành LF, dừng ở Ctrl-Z
static size_t from_crlf(const char *in, size_t n, char *out, bool *ctrlz) {
    size_t o = 0;
    for (size_t i = 0; i < n; i++) {
        char ch = in[i];
        if (ch == '\r' && i + 1 < n && in[i + 1] == '\n') continue;
        if (ch == 0x1a) { *ctrlz = true; break; }
        out[o++] = ch;
    }
    return o;
}
// Đọc byte thô cho luồng văn bản: nếu byte cuối là CR thì nhìn thêm một byte để không chẻ đôi CRLF. buf cần n + 1 chỗ.
static i64 text_read(Fd *d, char *buf, size_t n) {
    i64 r = raw_read(d, buf, n);
    if (r > 0 && buf[r - 1] == '\r') {
        char x;
        if (raw_read(d, &x, 1) == 1) { if (x == '\n') buf[r++] = x; else d->pend = (u8)x; }
    }
    return r;
}
// Trả về số byte của chương trình đã ghi xong, không tính CR thêm vào
static i64 fd_write(Fd *d, const char *p, size_t n) {
    if (d->append && d->host < 0) fd_seek(d, 0, SEEK_END);
    if (!fd_translates(d)) return raw_write(d, p, n);
    char tmp[4096];
    size_t i = 0;
    while (i < n) {
        size_t o = 0, from = i, cr = 0;
        while (i < n && o < sizeof tmp - 1) {
            if (p[i] == '\n') { tmp[o++] = '\r'; cr++; }
            tmp[o++] = p[i++];
        }
        i64 r = raw_write(d, tmp, o);
        if (r < (i64)o) return from ? (i64)from : r <= 0 ? -1 : (i64)MIN((size_t)r, i - from - (cr ? 1 : 0));
    }
    return (i64)n;
}

static void copy_str(char *o, size_t cap, const char *s) { size_t n = strnlen(s, cap - 1); memcpy(o, s, n); o[n] = 0; }
static bool ieq(const char *a, const char *b) { return !strcasecmp(a, b); }
// 1 NUL, 2 CON/CONOUT$, 3 CONIN$
static int device_name(const char *s) {
    char t[12]; size_t n = strlen(s);
    if (!strncmp(s, "\\\\.\\", 4)) { s += 4; n -= 4; }
    if (n && s[n - 1] == ':') n--;
    if (!n || n >= sizeof t) return 0;
    memcpy(t, s, n); t[n] = 0;
    return ieq(t, "NUL") ? 1 : ieq(t, "CON") || ieq(t, "CONOUT$") ? 2 : ieq(t, "CONIN$") ? 3 : 0;
}
extern bool host_device(const char *host); extern int host_unlink(const char *host); // nt_core_fsmeta.h: từ chối nút thiết bị của máy
// Đọc tham số đường dẫn (chuỗi hẹp hay rộng) thành UTF-8 của Windows
static bool win_arg(Cpu *c, const void *s, bool w, char *out) {
    if (!s) { *out = 0; crt_invalid(c, W_EINVAL); return false; }
    if (w) w2a(s, -1, out, PMAX); else copy_str(out, PMAX, s);
    return true;
}
static bool host_arg(Cpu *c, const void *s, bool w, char *out) {
    char u[PMAX];
    if (!win_arg(c, s, w, u)) return false;
    out[0] = 0;
    if (device_name(u) == 1) { strcpy(out, "/dev/null"); return true; }
    if (u[0]) path_host(u, out, PMAX);
    if (!out[0]) { ERR = W_ENOENT; return false; }
    return true;
}

static int open_host(const char *path, int wf, int pmode) {
    int f = O_CLOEXEC | ((wf & 3) == O_W_RDWR ? O_RDWR : (wf & 3) == O_W_WRONLY ? O_WRONLY : O_RDONLY);
    if (wf & O_W_APPEND) f |= O_APPEND;
    if (wf & O_W_CREAT) f |= O_CREAT;
    if (wf & O_W_TRUNC) f |= O_TRUNC;
    if ((wf & O_W_EXCL) && (wf & O_W_CREAT)) f |= O_EXCL;
    if ((wf & O_W_TRUNC) && !(wf & 3)) f &= ~O_TRUNC;
    int h = open(path, f, (wf & O_W_CREAT) && !(pmode & ~crt_umask & 0x80) ? 0444 : 0666);
    struct stat st;
    if (h >= 0 && !fstat(h, &st) && S_ISDIR(st.st_mode)) { close(h); errno = EACCES; h = -1; }
    if (h < 0) { if (errno == EISDIR) errno = EACCES; crt_fail(); }
    return h;
}
static int do_open(Cpu *c, const void *name, bool w, int wf, int pmode) {
    char u[PMAX], h[PMAX];
    if (!win_arg(c, name, w, u)) return -1;
    if (!u[0]) { ERR = W_ENOENT; return -1; }
    int dev = device_name(u), host;
    if (dev >= 2) {
        extern int console_fd(bool in); // nt_core.c
        host = console_fd(!(wf & 3));
        if (host < 0) { ERR = W_ENOENT; return -1; }
    } else {
        if (!host_arg(c, name, w, h)) return -1;
        host = open_host(h, dev ? wf & 3 : wf, pmode);
        if (host < 0) return -1;
    }
    Fd d = { .host = host, .append = wf & O_W_APPEND };
    int kind = wf & (O_W_TEXT | O_W_BINARY | O_W_WTEXT | O_W_U16TEXT | O_W_U8TEXT);
    d.text = kind ? !(kind & O_W_BINARY) : !(crt_fmode & O_W_BINARY);
    if (kind & (O_W_U16TEXT | O_W_WTEXT)) d.uni = UNI_16;
    if (kind & O_W_U8TEXT) d.uni = UNI_8;
    if (d.uni) { // BOM: đọc thì dò, tệp mới thì ghi
        u8 b[3] = { 0 };
        i64 size = lseek(host, 0, SEEK_END);
        if (size > 0) {
            ssize_t n = pread(host, b, 3, 0);
            int skip = 0;
            if (n >= 2 && b[0] == 0xff && b[1] == 0xfe) { d.uni = UNI_16; skip = 2; }
            else if (n >= 3 && b[0] == 0xef && b[1] == 0xbb && b[2] == 0xbf) { d.uni = UNI_8; skip = 3; }
            else if (kind & O_W_WTEXT) d.uni = UNI_NONE;
            if (!(wf & O_W_APPEND)) lseek(host, skip, SEEK_SET);
        } else if (wf & 3) {
            if (write(host, d.uni == UNI_8 ? "\xef\xbb\xbf" : "\xff\xfe", d.uni == UNI_8 ? 3 : 2) < 0) { crt_fail(); close(host); return -1; }
        }
    } else if (wf & O_W_APPEND) lseek(host, 0, SEEK_END);
    if (wf & O_W_TEMP && !dev) d.tmp = strdup(h);
    int i = fd_add(d);
    if (i < 0) close(host);
    return i;
}
static int fd_close(int i) {
    Fd *d = fd_get(i);
    if (!d) return -1;
    Fd v = *d;
    pthread_mutex_lock(&fd_mu);
    *d = (Fd){ .host = -1, .pend = -1 };
    pthread_mutex_unlock(&fd_mu);
    if (v.own_handle) { Cpu *c = &self->cpu; K32("CloseHandle", v.handle); }
    if (v.host > 2) close(v.host); // 0..2 của máy còn dùng cho nhật ký
    if (v.tmp) { host_unlink(v.tmp); free(v.tmp); }
    return 0;
}

static u64 open_api(Cpu *c, bool w) { int f = I32(1); return (u64)(i64)do_open(c, P(void, 0), w, f, f & O_W_CREAT ? I32(2) : 0); }
FN(_open) { return open_api(c, false); }
FN(_wopen) { return open_api(c, true); }
static u64 sopen_api(Cpu *c, bool w) { int f = I32(1); return (u64)(i64)do_open(c, P(void, 0), w, f, f & O_W_CREAT ? I32(3) : 0); }
FN(_sopen) { return sopen_api(c, false); }
FN(_wsopen) { return sopen_api(c, true); }
static u64 sopen_s_api(Cpu *c, bool w) {
    int *out = P(int, 0); int f = I32(2), pm = I32(4); const void *name = P(void, 1);
    if (!out) { crt_invalid(c, W_EINVAL); return W_EINVAL; }
    *out = do_open(c, name, w, f, pm);
    return *out < 0 ? (u64)ERR : 0;
}
FN(_sopen_s) { return sopen_s_api(c, false); }
FN(_wsopen_s) { return sopen_s_api(c, true); }
static u64 sopen_dispatch(Cpu *c, bool w) { // (tên, cờ, chia sẻ, quyền, int *fd, bảo mật)
    int *out = P(int, 4); int f = I32(1), pm = I32(3); const void *name = P(void, 0);
    *out = do_open(c, name, w, f, pm);
    return *out < 0 ? (u64)ERR : 0;
}
FN(_sopen_dispatch) { return sopen_dispatch(c, false); }
FN(_wsopen_dispatch) { return sopen_dispatch(c, true); }
FN(_creat) { return (u64)(i64)do_open(c, P(void, 0), false, O_W_CREAT | O_W_TRUNC | O_W_RDWR, I32(1)); }
FN(_wcreat) { return (u64)(i64)do_open(c, P(void, 0), true, O_W_CREAT | O_W_TRUNC | O_W_RDWR, I32(1)); }
FN(_close) { return (u64)(i64)fd_close(I32(0)); }
FN(_read) {
    Fd *d = fd_get(I32(0)); char *buf = P(char, 1); u32 n = U32(2);
    if (!d) return NEG;
    if (!n) return 0;
    if (!fd_translates(d)) return (u64)raw_read(d, buf, n);
    char tmp[4096], *raw = n + 1 <= sizeof tmp ? tmp : malloc((size_t)n + 1);
    bool z = false;
    i64 r = text_read(d, raw, n);
    if (r > 0) {
        size_t o = from_crlf(raw, (size_t)r, buf, &z);
        r = (i64)o;
    }
    if (raw != tmp) free(raw);
    return (u64)r;
}
FN(_write) { Fd *d = fd_get(I32(0)); return d ? (u64)fd_write(d, P(char, 1), U32(2)) : NEG; }
FN(_lseek) { Fd *d = fd_get(I32(0)); return d ? (u64)fd_seek(d, I32(1), I32(2)) : NEG; }
FN(_lseeki64) { Fd *d = fd_get(I32(0)); return d ? (u64)fd_seek(d, (i64)arg(c, 1), I32(2)) : NEG; }
FN(_tell) { Fd *d = fd_get(I32(0)); return d ? (u64)fd_tell(d) : NEG; }
static int fd_dup(int from, int to) {
    Fd *d = fd_get(from);
    if (!d) return -1;
    if (from == to) return 0;
    Fd v = *d;
    v.tmp = NULL;
    if (v.host >= 0) {
        if (to >= 0 && to <= 2) { if (dup2(v.host, to) < 0) { crt_fail(); return -1; } v.host = to; } // handle chuẩn của kernel32 cũng đổi theo
        else if ((v.host = fcntl(v.host, F_DUPFD_CLOEXEC, 3)) < 0) { crt_fail(); return -1; }
        v.handle = 0;
    }
    v.own_handle = false;
    if (to < 0) return fd_add(v);
    if (to >= NFD) { ERR = W_EBADF; return -1; }
    if (fds[to].used) {
        if (to <= 2 && fds[to].host == to) fds[to].used = false; else fd_close(to);
    }
    pthread_mutex_lock(&fd_mu);
    fds[to] = v;
    pthread_mutex_unlock(&fd_mu);
    return 0;
}
FN(_dup) { return (u64)(i64)fd_dup(I32(0), -1); }
FN(_dup2) { int t = I32(1); if (t < 0) { ERR = W_EBADF; return NEG; } return (u64)(i64)fd_dup(I32(0), t); }
FN(_isatty) {
    Fd *d = fd_get(I32(0));
    if (!d) return 0;
    if (d->host < 0) return K32("GetFileType", d->handle) == 2;
    struct stat st;
    return !fstat(d->host, &st) && S_ISCHR(st.st_mode);
}
FN(_commit) { Fd *d = fd_get(I32(0)); if (!d) return NEG; if (d->host >= 0) fsync(d->host); return 0; }
static u64 chsize(Fd *d, i64 n) {
    if (!d) return NEG;
    if (n < 0) { ERR = W_EINVAL; return NEG; }
    if (d->host >= 0 && ftruncate(d->host, n) < 0) { crt_fail(); return NEG; }
    return 0;
}
FN(_chsize) { return chsize(fd_get(I32(0)), I32(1)); }
FN(_chsize_s) { return chsize(fd_get(I32(0)), (i64)arg(c, 1)) ? (u64)ERR : 0; }
static i64 fd_size(Fd *d) {
    struct stat st;
    if (d->host < 0) { Cpu *c = &self->cpu; i64 v = -1; K32("GetFileSizeEx", d->handle, (u64)&v); return v; }
    if (fstat(d->host, &st) < 0) { crt_fail(); return -1; }
    return st.st_size;
}
FN(_filelengthi64) { Fd *d = fd_get(I32(0)); return d ? (u64)fd_size(d) : NEG; }
FN(_eof) {
    Fd *d = fd_get(I32(0));
    if (!d) return NEG;
    i64 at_ = fd_tell(d);
    return at_ < 0 ? NEG : UCRT ? at_ == fd_size(d) : at_ >= fd_size(d); // ucrt: con trỏ nằm quá cuối tệp thì không phải là "ở cuối"
}
FN(_setmode) {
    Fd *d = fd_get(I32(0)); int m = I32(1);
    if (!d) return NEG;
    if (m != O_W_TEXT && m != O_W_BINARY && m != O_W_WTEXT && m != O_W_U16TEXT && m != O_W_U8TEXT) { crt_invalid(c, W_EINVAL); return NEG; }
    int old = !d->text ? O_W_BINARY : d->uni == UNI_16 ? O_W_U16TEXT : d->uni == UNI_8 ? O_W_U8TEXT : O_W_TEXT;
    d->text = m != O_W_BINARY;
    d->uni = m == O_W_U8TEXT ? UNI_8 : m == O_W_BINARY || m == O_W_TEXT ? UNI_NONE : UNI_16;
    return (u64)old;
}
FN(_get_osfhandle) {
    int i = I32(0);
    Fd *d = fd_get(i);
    if (!d) return NEG;
    if (d->handle) return d->handle;
    if (d->host >= 0 && d->host <= 2) return std_handle(d->host);
    int fl = fcntl(d->host, F_GETFL) & O_ACCMODE;
    u32 access = fl == O_RDONLY ? 0x80000000u : fl == O_WRONLY ? 0x40000000u : 0xc0000000u;
    u64 h = handle_from_fd(d->host, access, false);
    if (!h) { ERR = W_EBADF; return NEG; }
    d->handle = h; d->own_handle = true;
    return h;
}
FN(_open_osfhandle) {
    u64 h = arg(c, 0); int f = I32(1);
    Fd d = { .handle = h, .own_handle = true, .append = f & O_W_APPEND, .text = f & (O_W_TEXT | O_W_WTEXT | O_W_U16TEXT | O_W_U8TEXT) };
    d.uni = f & O_W_U8TEXT ? UNI_8 : f & (O_W_U16TEXT | O_W_WTEXT) ? UNI_16 : UNI_NONE;
    int host = handle_fd(h);
    // Nhân đôi để fd của CRT và handle cùng chung vị trí đọc ghi mà đóng riêng được
    d.host = host < 0 ? -1 : host <= 2 ? host : fcntl(host, F_DUPFD_CLOEXEC, 3);
    if (d.host >= 0 && d.host <= 2) d.own_handle = false;
    return (u64)(i64)fd_add(d);
}
FN(_pipe) {
    int *out = P(int, 0); int m = I32(2), p[2];
    if (pipe2(p, O_CLOEXEC) < 0) { crt_fail(); return NEG; }
    bool text = m & O_W_TEXT ? true : m & O_W_BINARY ? false : !(crt_fmode & O_W_BINARY);
    out[0] = fd_add((Fd){ .host = p[0], .text = text });
    out[1] = fd_add((Fd){ .host = p[1], .text = text });
    return 0;
}
FN(_locking) { return fd_get(I32(0)) ? 0 : NEG; }
FN(_umask) { int old = crt_umask; crt_umask = I32(0) & 0x180; return (u64)old; }
FN(_umask_s) { int m = I32(0), *old = P(int, 1); if (old) *old = crt_umask; crt_umask = m & 0x180; return 0; }

// ======================== FILE ========================
// Bố cục của msvcrt x64: chương trình cũ tự tính địa chỉ _iob[i] và dùng thẳng _ptr, _cnt trong getc/putc.
typedef struct GFile { char *ptr; i32 cnt; char *base; i32 flag, file, charbuf, bufsiz; char *tmpname; } GFile;
_Static_assert(sizeof(GFile) == 48, "FILE của msvcrt dài 48 byte");
enum { F_READ = 1, F_WRITE = 2, F_NBF = 4, F_MYBUF = 8, F_EOF = 0x10, F_ERR = 0x20, F_LBF = 0x40, F_RW = 0x80 };
enum { NFILE = 2048, BUFLEN = 4096 };
typedef struct {
    pthread_mutex_t mu;
    bool ready, used, ctrlz, commit;
    char *raw; int raw_n;     // bản thô của lần nạp gần nhất ở chế độ văn bản, để ftell tính đúng
    u16 hi;                   // nửa đầu của cặp surrogate đang chờ khi ghi
    u16 lo;                   // nửa sau đang chờ khi đọc
} FExt;
GFile crt_iob[NFILE];
static FExt fext[NFILE];
static pthread_mutex_t file_mu = PTHREAD_MUTEX_INITIALIZER;
#define IN (&crt_iob[0])
#define OUT (&crt_iob[1])
#define ERRF (&crt_iob[2])
#define EX(f) (&fext[(f) - crt_iob])

static void ext_ready(FExt *e) {
    if (e->ready) return;
    pthread_mutexattr_t a;
    pthread_mutexattr_init(&a);
    pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE);
    pthread_mutex_init(&e->mu, &a);
    pthread_mutexattr_destroy(&a);
    e->ready = true;
}
__attribute__((constructor)) static void stdio_init(void) {
    for (int i = 0; i < 3; i++) {
        fds[i] = (Fd){ .host = i, .used = true, .text = true, .pend = -1 };
        crt_iob[i].file = i;
        crt_iob[i].flag = i == 0 ? F_READ : i == 1 ? F_WRITE : F_WRITE | F_NBF;
        ext_ready(&fext[i]); fext[i].used = true;
    }
}
static bool file_ok(const GFile *f) { return f >= crt_iob && f < crt_iob + NFILE && fext[f - crt_iob].used; }
static GFile *file_arg(Cpu *c, GFile *f) {
    if (file_ok(f)) return f;
    crt_invalid(c, W_EINVAL);
    return NULL;
}
static void lockf_(GFile *f) { pthread_mutex_lock(&EX(f)->mu); }
static void unlockf_(GFile *f) { pthread_mutex_unlock(&EX(f)->mu); }

static GFile *file_new(void) {
    GFile *f = NULL;
    pthread_mutex_lock(&file_mu);
    for (int i = 0; i < NFILE; i++)
        if (!fext[i].used) { ext_ready(&fext[i]); fext[i].used = true; f = &crt_iob[i]; break; }
    pthread_mutex_unlock(&file_mu);
    if (!f) { ERR = W_EMFILE; return NULL; }
    FExt *e = EX(f);
    e->ctrlz = e->commit = false; e->raw_n = 0; e->hi = e->lo = 0;
    memset(f, 0, sizeof *f);
    f->file = -1;
    return f;
}
static void file_release(GFile *f) {
    pthread_mutex_lock(&file_mu);
    EX(f)->used = false;
    f->flag = 0; f->file = -1;
    pthread_mutex_unlock(&file_mu);
}
static bool fd_tty(const Fd *d) { return d->host >= 0 && isatty(d->host); }

static void need_buf(GFile *f) {
    if (f->base) return;
    Fd *d = &fds[f->file];
    if (!(f->flag & F_NBF) && (f == OUT || f == ERRF) && f->file >= 0 && fd_tty(d)) f->flag |= F_NBF;
    if (!(f->flag & F_NBF) && (f->base = malloc(BUFLEN))) { f->flag |= F_MYBUF; f->bufsiz = BUFLEN; }
    else { f->base = (char *)&f->charbuf; f->bufsiz = 1; }
    f->ptr = f->base;
    f->cnt = 0;
}
static void drop_buf(GFile *f) {
    if (f->flag & F_MYBUF) free(f->base);
    f->flag &= ~F_MYBUF;
    f->base = f->ptr = NULL; f->cnt = f->bufsiz = 0;
    FExt *e = EX(f);
    free(e->raw); e->raw = NULL; e->raw_n = 0;
}
static bool file_flush(GFile *f) {
    if (!(f->flag & F_WRITE) || !f->base) return true;
    size_t n = f->ptr > f->base ? (size_t)(f->ptr - f->base) : 0;
    f->ptr = f->base;
    f->cnt = f->flag & F_NBF ? 0 : f->bufsiz;
    if (!n) return true;
    Fd *d = fd_get(f->file);
    if (d && fd_write(d, f->base, n) == (i64)n) return true;
    f->flag |= F_ERR;
    return false;
}
static i64 file_tell(GFile *f) {
    Fd *d = fd_get(f->file);
    if (!d) return -1;
    i64 at_ = fd_tell(d);
    if (at_ < 0 || !f->base) return at_;
    if (f->flag & F_WRITE) {
        at_ += f->ptr - f->base;
        if (fd_translates(d)) for (char *p = f->base; p < f->ptr; p++) at_ += *p == '\n';
        return at_;
    }
    int cnt = f->cnt > 0 ? f->cnt : 0;
    FExt *e = EX(f);
    if (!fd_translates(d) || !e->raw_n) return at_ - cnt;
    i64 want = f->ptr - f->base; // đi lại trên bản thô tới đúng ký tự đang đứng
    int i = 0;
    while (i < e->raw_n && want > 0) {
        if (e->raw[i] == '\r' && i + 1 < e->raw_n && e->raw[i + 1] == '\n') i++;
        i++; want--;
    }
    return at_ - e->raw_n + i;
}
static void forget_read(GFile *f) { f->ptr = f->base; f->cnt = 0; EX(f)->raw_n = 0; EX(f)->lo = 0; EX(f)->ctrlz = false; }
static bool begin_write(GFile *f) {
    if (f->flag & F_WRITE) return true;
    if (!(f->flag & F_RW)) { ERR = W_EBADF; f->flag |= F_ERR; return false; }
    if (f->flag & F_READ) {
        i64 at_ = f->base && f->cnt > 0 ? file_tell(f) : -1;
        if (at_ >= 0) fd_seek(&fds[f->file], at_, SEEK_SET);
        if (f->base) forget_read(f);
    }
    f->flag = (f->flag & ~(F_READ | F_EOF)) | F_WRITE;
    if (f->base) f->cnt = f->flag & F_NBF ? 0 : f->bufsiz;
    return true;
}
static bool begin_read(GFile *f) {
    if (f->flag & F_READ) return true;
    if (!(f->flag & F_RW)) { ERR = W_EBADF; f->flag |= F_ERR; return false; }
    if (f->flag & F_WRITE) file_flush(f);
    f->flag = (f->flag & ~F_WRITE) | F_READ;
    if (f->base) forget_read(f);
    return true;
}
static bool file_fill(GFile *f) {
    if (!begin_read(f)) return false;
    need_buf(f);
    Fd *d = fd_get(f->file);
    FExt *e = EX(f);
    f->ptr = f->base; f->cnt = 0; e->raw_n = 0;
    if (!d) { f->flag |= F_ERR; return false; }
    i64 n;
    if (!fd_translates(d)) n = raw_read(d, f->base, (size_t)f->bufsiz);
    else if (e->ctrlz) n = 0;
    else {
        if (!e->raw) e->raw = malloc((size_t)f->bufsiz + 2);
        n = text_read(d, e->raw, f->bufsiz > 1 ? (size_t)f->bufsiz - 1 : 1);
        if (n > 0) { e->raw_n = (int)n; n = (i64)from_crlf(e->raw, (size_t)n, f->base, &e->ctrlz); }
    }
    if (n <= 0) { f->flag |= n < 0 ? F_ERR : F_EOF; return false; }
    f->cnt = (i32)n;
    return true;
}
static inline int file_getc(GFile *f) {
    if (!(f->flag & F_READ) || f->cnt <= 0) if (!file_fill(f)) return -1;
    f->cnt--;
    return (u8)*f->ptr++;
}
static int file_ungetc(GFile *f, int ch) {
    if (ch < 0 || !begin_read(f)) return -1;
    need_buf(f);
    if (f->cnt < 0) f->cnt = 0;
    if (f->ptr == f->base) { if (f->cnt) return -1; f->ptr++; EX(f)->raw_n = 0; }
    *--f->ptr = (char)ch;
    f->cnt++;
    f->flag &= ~F_EOF;
    return ch & 0xff;
}
static size_t file_write(GFile *f, const char *p, size_t n) {
    if (!begin_write(f)) return 0;
    need_buf(f);
    Fd *d = fd_get(f->file);
    if (!d) { f->flag |= F_ERR; return 0; }
    size_t left = n, size = (size_t)f->bufsiz;
    if (f->flag & F_NBF) {
        f->ptr = f->base; f->cnt = 0;
        i64 r = fd_write(d, p, n);
        if (r < (i64)n) f->flag |= F_ERR;
        return r < 0 ? 0 : (size_t)r;
    }
    while (left) {
        size_t have = (size_t)(f->ptr - f->base);
        if (!have && left >= size) {
            size_t k = left - left % size;
            i64 r = fd_write(d, p, k);
            if (r < (i64)k) { f->flag |= F_ERR; return n - left + (r > 0 ? (size_t)r : 0); }
            p += k; left -= k;
            continue;
        }
        if (have >= size) { if (!file_flush(f)) return n - left; continue; }
        size_t k = MIN(size - have, left);
        memcpy(f->ptr, p, k);
        f->ptr += k; p += k; left -= k;
    }
    f->cnt = (i32)(size - (size_t)(f->ptr - f->base));
    return n;
}
static inline int file_putc(GFile *f, int ch) {
    if ((f->flag & (F_WRITE | F_NBF)) == F_WRITE && f->cnt > 0 && f->base) { f->cnt--; *f->ptr++ = (char)ch; return ch & 0xff; }
    char b = (char)ch;
    return file_write(f, &b, 1) == 1 ? ch & 0xff : -1;
}
static size_t file_read(GFile *f, char *out, size_t n) {
    size_t got = 0;
    while (got < n) {
        if ((f->flag & F_READ) && f->cnt > 0) {
            size_t k = MIN((size_t)f->cnt, n - got);
            memcpy(out + got, f->ptr, k);
            f->ptr += k; f->cnt -= (i32)k; got += k;
            continue;
        }
        if (!begin_read(f)) break;
        need_buf(f);
        Fd *d = fd_get(f->file);
        if (d && !fd_translates(d) && n - got >= (size_t)f->bufsiz) { // khối lớn: đọc thẳng, khỏi qua đệm
            size_t k = f->bufsiz > 1 ? (n - got) - (n - got) % (size_t)f->bufsiz : n - got;
            i64 r = raw_read(d, out + got, k);
            forget_read(f);
            if (r <= 0) { f->flag |= r < 0 ? F_ERR : F_EOF; break; }
            got += (size_t)r;
            continue;
        }
        if (!file_fill(f)) break;
    }
    return got;
}
static int file_seek(GFile *f, i64 off, int whence) {
    Fd *d = fd_get(f->file);
    if (!d) return -1;
    if (whence < 0 || whence > 2) { ERR = W_EINVAL; return -1; }
    if ((f->flag & F_READ) && f->base && f->cnt >= 0 && !fd_translates(d) && whence != SEEK_END && !(f->flag & F_NBF)) {
        i64 end = fd_tell(d), start = end - f->cnt - (f->ptr - f->base); // đích còn trong đệm: chỉ dời con trỏ
        if (end >= 0) {
            i64 to = whence == SEEK_CUR ? end - f->cnt + off : off;
            if (to < 0) { ERR = W_EINVAL; return -1; }
            if (f->cnt && to >= start && to <= end) {
                f->ptr = f->base + (to - start); f->cnt = (i32)(end - to);
                f->flag &= ~F_EOF; EX(f)->lo = 0;
                return 0;
            }
        }
    }
    if (whence == SEEK_CUR) {
        i64 at_ = file_tell(f);
        if (at_ < 0) return -1;
        off += at_; whence = SEEK_SET;
        if (off < 0) { ERR = W_EINVAL; return -1; }
    }
    if (f->flag & F_WRITE) file_flush(f);
    if (f->base) { forget_read(f); if (f->flag & F_WRITE) f->cnt = f->flag & F_NBF ? 0 : f->bufsiz; }
    EX(f)->ctrlz = false;
    if (fd_seek(d, off, whence) < 0) return -1;
    f->flag &= ~F_EOF;
    if (f->flag & F_RW) { f->flag &= ~(F_READ | F_WRITE); f->cnt = 0; }
    return 0;
}
static int file_close(GFile *f, bool keep_slot) {
    int r = file_flush(f) ? 0 : -1;
    if (EX(f)->commit && f->file >= 0 && fds[f->file].host >= 0) fsync(fds[f->file].host);
    drop_buf(f);
    if (f->file >= 0 && fd_close(f->file) < 0) r = -1;
    if (f->tmpname) { host_unlink(f->tmpname); free(f->tmpname); f->tmpname = NULL; }
    if (!keep_slot) file_release(f);
    return r;
}
void crt_stdio_flush(void) {
    for (int i = 0; i < NFILE; i++) {
        if (!fext[i].used || !(crt_iob[i].flag & F_WRITE) || !crt_iob[i].base) continue;
        if (pthread_mutex_trylock(&fext[i].mu)) continue; // luồng khác đang giữ: thà bỏ qua còn hơn treo lúc thoát
        file_flush(&crt_iob[i]);
        pthread_mutex_unlock(&fext[i].mu);
    }
}

// ---- mở, đóng ----
typedef struct { int wf, flag; bool commit; } Mode;
static bool parse_mode(const char *m, Mode *o) {
    *o = (Mode){ 0 };
    while (*m == ' ') m++;
    switch (*m++) {
    case 'r': o->flag = F_READ; break;
    case 'w': o->wf = O_W_WRONLY | O_W_CREAT | O_W_TRUNC; o->flag = F_WRITE; break;
    case 'a': o->wf = O_W_WRONLY | O_W_CREAT | O_W_APPEND; o->flag = F_WRITE; break;
    default: return false;
    }
    for (; *m; m++) switch (*m) {
        case '+': o->wf = (o->wf & ~3) | O_W_RDWR; o->flag = F_RW; break;
        case 'b': o->wf |= O_W_BINARY; break;
        case 't': o->wf |= O_W_TEXT; break;
        case 'x': o->wf |= O_W_EXCL; break;
        case 'D': o->wf |= O_W_TEMP; break;
        case 'c': o->commit = true; break;
        case 'n': o->commit = false; break;
        case ' ': case 'S': case 'R': case 'T': case 'N': break;
        case ',': {
            while (*m == ',' || *m == ' ') m++;
            if (strncasecmp(m, "ccs", 3)) return false;
            m += 3;
            while (*m == ' ' || *m == '=') m++;
            o->wf &= ~(O_W_TEXT | O_W_BINARY);
            o->wf |= !strncasecmp(m, "UTF-8", 5) ? O_W_U8TEXT : !strncasecmp(m, "UTF-16LE", 8) ? O_W_U16TEXT : !strncasecmp(m, "UNICODE", 7) ? O_W_WTEXT : 0;
            return true;
        }
        default: return false;
        }
    return true;
}
static GFile *do_fopen(Cpu *c, const void *name, const void *mode, bool w, GFile *into) {
    char m[64]; Mode o;
    if (!name || !mode) { crt_invalid(c, W_EINVAL); return NULL; }
    if (w) w2a(mode, -1, m, sizeof m); else copy_str(m, sizeof m, (const char *)mode);
    if (!parse_mode(m, &o)) { crt_invalid(c, W_EINVAL); return NULL; }
    GFile *f = into ? into : file_new();
    if (!f) return NULL;
    int fd = do_open(c, name, w, o.wf, 0x180);
    if (fd < 0) { if (!into) file_release(f); return NULL; }
    f->file = fd; f->flag = o.flag;
    FExt *e = EX(f);
    e->commit = o.commit; e->ctrlz = false; e->hi = e->lo = 0;
    return f;
}
FN(fopen) { return (u64)do_fopen(c, P(void, 0), P(void, 1), false, NULL); }
FN(_wfopen) { return (u64)do_fopen(c, P(void, 0), P(void, 1), true, NULL); }
static u64 fopen_s(Cpu *c, bool w) {
    GFile **out = P(GFile *, 0);
    if (!out) { crt_invalid(c, W_EINVAL); return W_EINVAL; }
    *out = NULL;
    GFile *f = do_fopen(c, P(void, 1), P(void, 2), w, NULL);
    *out = f;
    return f ? 0 : (u64)ERR;
}
FN(fopen_s) { return fopen_s(c, false); }
FN(_wfopen_s) { return fopen_s(c, true); }
static GFile *do_freopen(Cpu *c, const void *name, const void *mode, bool w, GFile *f) {
    if (!file_arg(c, f)) return NULL;
    lockf_(f);
    GFile *r;
    if (!name) { // chỉ đổi chế độ
        char m[64]; Mode o;
        if (w) w2a(mode, -1, m, sizeof m); else copy_str(m, sizeof m, (const char *)mode);
        file_flush(f);
        if (parse_mode(m, &o) && f->file >= 0) { if (o.wf & (O_W_BINARY | O_W_TEXT)) fds[f->file].text = !(o.wf & O_W_BINARY); r = f; } else r = NULL;
    } else {
        file_close(f, true);
        f->flag = 0; f->file = -1;
        r = do_fopen(c, name, mode, w, f);
    }
    unlockf_(f);
    if (!r) file_release(f);
    return r;
}
FN(freopen) { return (u64)do_freopen(c, P(void, 0), P(void, 1), false, P(GFile, 2)); }
FN(_wfreopen) { return (u64)do_freopen(c, P(void, 0), P(void, 1), true, P(GFile, 2)); }
static u64 freopen_s(Cpu *c, bool w) {
    GFile **out = P(GFile *, 0);
    if (!out) { crt_invalid(c, W_EINVAL); return W_EINVAL; }
    GFile *f = do_freopen(c, P(void, 1), P(void, 2), w, P(GFile, 3));
    *out = f;
    return f ? 0 : (u64)ERR;
}
FN(freopen_s) { return freopen_s(c, false); }
FN(_wfreopen_s) { return freopen_s(c, true); }
static u64 fdopen_api(Cpu *c, bool w) {
    int fd = I32(0); const void *mode = P(void, 1); char m[64]; Mode o;
    if (!fd_get(fd)) return 0;
    if (!mode) { crt_invalid(c, W_EINVAL); return 0; }
    if (w) w2a(mode, -1, m, sizeof m); else copy_str(m, sizeof m, (const char *)mode);
    if (!parse_mode(m, &o)) { crt_invalid(c, W_EINVAL); return 0; }
    GFile *f = file_new();
    if (!f) return 0;
    f->file = fd; f->flag = o.flag;
    if (o.wf & O_W_BINARY) fds[fd].text = false;
    if (o.wf & O_W_TEXT) fds[fd].text = true;
    if (o.wf & O_W_APPEND) fds[fd].append = true;
    return (u64)f;
}
FN(_fdopen) { return fdopen_api(c, false); }
FN(_wfdopen) { return fdopen_api(c, true); }
FN(fclose) {
    GFile *f = file_arg(c, P(GFile, 0));
    if (!f) return NEG;
    lockf_(f);
    int r = file_close(f, true);
    unlockf_(f);
    file_release(f);
    return (u64)(i64)r;
}
FN(_fcloseall) {
    u64 n = 0;
    for (int i = 3; i < NFILE; i++) if (fext[i].used) { file_close(&crt_iob[i], false); n++; }
    return n;
}
FN(fflush) {
    GFile *f = P(GFile, 0);
    if (!f) { crt_stdio_flush(); return 0; }
    if (!file_arg(c, f)) return NEG;
    lockf_(f);
    bool ok = file_flush(f);
    if (ok && EX(f)->commit && f->file >= 0 && fds[f->file].host >= 0) fsync(fds[f->file].host);
    unlockf_(f);
    return ok ? 0 : NEG;
}
FN(_flushall) { u64 n = 0; for (int i = 0; i < NFILE; i++) n += fext[i].used; crt_stdio_flush(); return n; }
FN(_fileno) { GFile *f = file_arg(c, P(GFile, 0)); return f ? (u64)(i64)f->file : NEG; }
FN(__iob_func) { return (u64)crt_iob; }
FN(__acrt_iob_func) { crt_ucrt = true; return (u64)&crt_iob[U32(0)]; }
FN(_lock_file) { GFile *f = P(GFile, 0); if (file_ok(f)) lockf_(f); return 0; }
FN(_unlock_file) { GFile *f = P(GFile, 0); if (file_ok(f)) unlockf_(f); return 0; }
FN(_get_stream_buffer_pointers) {
    GFile *f = file_arg(c, P(GFile, 0));
    if (!f) return W_EINVAL;
    if (arg(c, 1)) *P(char **, 1) = &f->base;
    if (arg(c, 2)) *P(char **, 2) = &f->ptr;
    if (arg(c, 3)) *P(i32 *, 3) = &f->cnt;
    return 0;
}

// ---- tệp tạm ----
static void temp_dir_win(char *out, size_t cap) {
    const char *t = crt_env("TMP");
    if (!t || !*t) t = crt_env("TEMP");
    copy_str(out, cap, t && *t ? t : ".");
    size_t n = strlen(out);
    while (n > 1 && (out[n - 1] == '\\' || out[n - 1] == '/')) out[--n] = 0;
}
static _Atomic u32 temp_seq;
static u32 temp_id(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (u32)(t.tv_nsec ^ (t.tv_sec << 12)) * 2654435761u + temp_seq++; }
static bool temp_name(const char *dir, const char *prefix, char *out, size_t cap) {
    char h[PMAX];
    for (int i = 0; i < 100; i++) {
        snprintf(out, cap, "%s\\%s%x.tmp", dir, prefix, temp_id() & 0xffffff);
        h[0] = 0;
        path_host(out, h, sizeof h);
        if (h[0] && access(h, F_OK)) return true;
    }
    return false;
}
static u64 do_tmpfile(void) {
    char t[2048];
    const char *dirs[] = { vg_root, getenv("TMPDIR"), "/tmp", "." };
    int host = -1;
    for (int i = 0; i < 4 && host < 0; i++) {
        if (!dirs[i] || !dirs[i][0]) continue;
        snprintf(t, sizeof t, "%s/vgXXXXXX", dirs[i]);
        if ((host = mkostemp(t, O_CLOEXEC)) >= 0) unlink(t);
    }
    if (host < 0) { crt_fail(); return 0; }
    int fd = fd_add((Fd){ .host = host });
    GFile *f = fd < 0 ? NULL : file_new();
    if (!f) { close(host); return 0; }
    f->file = fd; f->flag = F_RW;
    return (u64)f;
}
FN(tmpfile) { return do_tmpfile(); }
FN(tmpfile_s) { u64 *o = P(u64, 0); *o = do_tmpfile(); return *o ? 0 : (u64)ERR; }
static u64 tmpnam_api(void *buf, size_t cap, bool w) {
    static char keep[PMAX]; static u16 wkeep[PMAX];
    char dir[1024], t[PMAX];
    temp_dir_win(dir, sizeof dir);
    if (!temp_name(dir, "s", t, sizeof t)) return 0;
    if (!buf) { buf = w ? (void *)wkeep : (void *)keep; cap = PMAX; }
    if (w) a2w(t, -1, buf, cap); else copy_str(buf, cap, t);
    return (u64)buf;
}
FN(tmpnam) { return tmpnam_api(P(void, 0), 260, false); }
FN(_wtmpnam) { return tmpnam_api(P(void, 0), 260, true); }
FN(tmpnam_s) { return P(void, 0) && tmpnam_api(P(void, 0), arg(c, 1), false) ? 0 : W_EINVAL; }
FN(_wtmpnam_s) { return P(void, 0) && tmpnam_api(P(void, 0), arg(c, 1), true) ? 0 : W_EINVAL; }
static u64 tempnam_api(Cpu *c, bool w) {
    char dir[1024], pre[64] = "", t[PMAX];
    const void *d = P(void, 0), *p = P(void, 1);
    temp_dir_win(dir, sizeof dir);
    if (!crt_env("TMP") && d) { if (w) w2a(d, -1, dir, sizeof dir); else copy_str(dir, sizeof dir, (const char *)d); }
    if (p) { if (w) w2a(p, -1, pre, sizeof pre); else copy_str(pre, sizeof pre, (const char *)p); }
    if (!temp_name(dir, pre, t, sizeof t)) return 0;
    size_t n = strlen(t) + 1;
    if (!w) return (u64)strdup(t);
    u16 *r = malloc(n * 2);
    a2w(t, -1, r, n);
    return (u64)r;
}
FN(_tempnam) { return tempnam_api(c, false); }
FN(_wtempnam) { return tempnam_api(c, true); }
// Mẫu "tênXXXXXX": thay các chữ X
static u64 mktemp_api(void *s, size_t cap, bool w) {
    size_t n = 0;
    if (!s) { ERR = W_EINVAL; return 0; }
    while (n < cap && at(s, n, w)) n++;
    size_t x = n;
    while (x && at(s, x - 1, w) == 'X') x--;
    if (n == cap || n - x < 6) { ERR = W_EINVAL; return 0; }
    for (int t = 0; t < 26; t++) {
        u32 id = (u32)getpid();
        put_at(s, x, w, 'a' + (u32)t);
        for (size_t i = n; i-- > x + 1; id /= 10) put_at(s, i, w, '0' + id % 10);
        char u[PMAX], h[PMAX] = "";
        if (w) w2a(s, -1, u, sizeof u); else copy_str(u, sizeof u, (char *)s);
        path_host(u, h, sizeof h);
        if (h[0] && access(h, F_OK)) return (u64)s;
    }
    ERR = W_EEXIST;
    return 0;
}
FN(_mktemp) { return mktemp_api(P(void, 0), SIZE_MAX, false); }
FN(_wmktemp) { return mktemp_api(P(void, 0), SIZE_MAX, true); }
FN(_mktemp_s) { return mktemp_api(P(void, 0), arg(c, 1), false) ? 0 : (u64)ERR; }
FN(_wmktemp_s) { return mktemp_api(P(void, 0), arg(c, 1), true) ? 0 : (u64)ERR; }

// ---- đọc ghi ----
#define WITH(f, i, bad) GFile *f = file_arg(c, P(GFile, i)); if (!f) return bad; lockf_(f)
FN(fgetc) { WITH(f, 0, NEG); int r = file_getc(f); unlockf_(f); return (u64)(i64)r; }
FN(getchar) { lockf_(IN); int r = file_getc(IN); unlockf_(IN); return (u64)(i64)r; }
FN(fputc) { int ch = I32(0); WITH(f, 1, NEG); int r = file_putc(f, ch); unlockf_(f); return (u64)(i64)r; }
FN(putchar) { int ch = I32(0); lockf_(OUT); int r = file_putc(OUT, ch); unlockf_(OUT); return (u64)(i64)r; }
FN(ungetc) { int ch = I32(0); WITH(f, 1, NEG); int r = file_ungetc(f, ch); unlockf_(f); return (u64)(i64)r; }
FN(_filbuf) { WITH(f, 0, NEG); if (f->cnt < 0) f->cnt = 0; int r = file_getc(f); unlockf_(f); return (u64)(i64)r; }
FN(_flsbuf) { int ch = I32(0); WITH(f, 1, NEG); f->cnt = 0; char b = (char)ch; bool ok = file_write(f, &b, 1) == 1; unlockf_(f); return ok ? (u64)(ch & 0xff) : NEG; }
FN(fputs) {
    const char *s = P(char, 0);
    WITH(f, 1, NEG);
    size_t n = strlen(s);
    bool ok = file_write(f, s, n) == n;
    unlockf_(f);
    return ok ? 0 : NEG;
}
FN(puts) {
    const char *s = P(char, 0);
    size_t n = s ? strlen(s) : 0;
    char tmp[1024], *b = n < sizeof tmp ? tmp : malloc(n + 1); // gộp để ra thiết bị trong một lần ghi
    if (!s) { crt_invalid(c, W_EINVAL); return NEG; }
    memcpy(b, s, n); b[n] = '\n';
    lockf_(OUT);
    bool ok = file_write(OUT, b, n + 1) == n + 1;
    unlockf_(OUT);
    if (b != tmp) free(b);
    return ok ? 0 : NEG;
}
FN(fgets) {
    char *out = P(char, 0); int n = I32(1);
    if (!out || n <= 0) { if (n) crt_invalid(c, W_EINVAL); return 0; }
    WITH(f, 2, 0);
    int o = 0;
    bool line = false;
    while (o < n - 1 && !line) {
        if (!(f->flag & F_READ) || f->cnt <= 0) if (!file_fill(f)) break;
        size_t k = MIN((size_t)f->cnt, (size_t)(n - 1 - o));
        char *e = memchr(f->ptr, '\n', k);
        if (e) { k = (size_t)(e - f->ptr) + 1; line = true; }
        memcpy(out + o, f->ptr, k);
        f->ptr += k; f->cnt -= (i32)k; o += (int)k;
    }
    bool bad = (!o && n > 1) || (f->flag & F_ERR);
    if (!bad) out[o] = 0;
    unlockf_(f);
    return bad ? 0 : (u64)out;
}
static u64 gets_api(char *out, size_t cap) {
    size_t o = 0;
    int ch;
    lockf_(IN);
    while ((ch = file_getc(IN)) >= 0 && ch != '\n') if (o + 1 < cap) out[o++] = (char)ch;
    unlockf_(IN);
    if (ch < 0 && !o) return 0;
    out[o] = 0;
    return (u64)out;
}
FN(gets) { return gets_api(P(char, 0), SIZE_MAX); }
FN(gets_s) { return gets_api(P(char, 0), arg(c, 1)); }
FN(fread) {
    char *out = P(char, 0); u64 size = arg(c, 1), n = arg(c, 2);
    if (!size || !n) return 0;
    WITH(f, 3, 0);
    size_t r = file_read(f, out, size * n);
    unlockf_(f);
    return r / size;
}
FN(fread_s) {
    char *out = P(char, 0); u64 cap = arg(c, 1), size = arg(c, 2), n = arg(c, 3);
    if (!size || !n) return 0;
    if (size * n > cap) { if (out) memset(out, 0, cap); crt_invalid(c, W_ERANGE); return 0; }
    WITH(f, 4, 0);
    size_t r = file_read(f, out, size * n);
    unlockf_(f);
    return r / size;
}
FN(fwrite) {
    const char *p = P(char, 0); u64 size = arg(c, 1), n = arg(c, 2);
    if (!size || !n) return 0;
    WITH(f, 3, 0);
    size_t r = file_write(f, p, size * n);
    unlockf_(f);
    return r / size;
}
FN(_getw) { WITH(f, 0, NEG); i32 v; bool ok = file_read(f, (char *)&v, 4) == 4; unlockf_(f); return ok ? (u64)(i64)v : NEG; }
FN(_putw) { i32 v = I32(0); WITH(f, 1, NEG); bool ok = file_write(f, (char *)&v, 4) == 4; unlockf_(f); return ok ? (u64)(i64)v : NEG; }

// ---- vị trí, trạng thái ----
static u64 seek_api(Cpu *c, i64 off, int whence) { WITH(f, 0, NEG); int r = file_seek(f, off, whence); unlockf_(f); return (u64)(i64)r; }
FN(fseek) { return seek_api(c, I32(1), I32(2)); }
FN(_fseeki64) { return seek_api(c, (i64)arg(c, 1), I32(2)); }
FN(_ftelli64) { WITH(f, 0, NEG); i64 r = file_tell(f); unlockf_(f); return (u64)r; }
FN(ftell) { i64 r = (i64)crt__ftelli64(c); if (r > INT32_MAX) { ERR = W_EINVAL; return NEG; } return (u64)r; }
FN(rewind) { GFile *f = P(GFile, 0); seek_api(c, 0, SEEK_SET); if (file_ok(f)) f->flag &= ~(F_ERR | F_EOF); return 0; }
FN(fgetpos) {
    i64 *o = P(i64, 1);
    if (!o) { crt_invalid(c, W_EINVAL); return NEG; }
    i64 r = (i64)crt__ftelli64(c);
    if (r < 0) return NEG;
    *o = r;
    return 0;
}
FN(fsetpos) { i64 *p = P(i64, 1); if (!p) { crt_invalid(c, W_EINVAL); return NEG; } return seek_api(c, *p, SEEK_SET); }
FN(feof) { GFile *f = file_arg(c, P(GFile, 0)); return f ? (u64)(f->flag & F_EOF) : 0; }
FN(ferror) { GFile *f = file_arg(c, P(GFile, 0)); return f ? (u64)(f->flag & F_ERR) : 0; }
FN(clearerr) { GFile *f = file_arg(c, P(GFile, 0)); if (!f) return W_EINVAL; f->flag &= ~(F_EOF | F_ERR); EX(f)->ctrlz = false; return 0; }
static int do_setvbuf(GFile *f, char *buf, int mode, size_t size) {
    lockf_(f);
    file_flush(f);
    drop_buf(f);
    f->flag &= ~(F_NBF | F_LBF);
    if (mode == F_NBF) f->flag |= F_NBF;
    else {
        if (size < 2) size = 2;
        if (size > 1 << 30) size = 1 << 30;
        if (!buf) { buf = malloc(size); f->flag |= F_MYBUF; }
        if (mode == F_LBF) f->flag |= F_LBF;
        f->base = f->ptr = buf;
        f->bufsiz = (i32)size;
        f->cnt = f->flag & F_WRITE ? (i32)size : 0;
    }
    unlockf_(f);
    return 0;
}
FN(setvbuf) {
    GFile *f = file_arg(c, P(GFile, 0)); int m = I32(2);
    if (!f) return NEG;
    if (m != 0 && m != F_NBF && m != F_LBF) { crt_invalid(c, W_EINVAL); return NEG; }
    return (u64)(i64)do_setvbuf(f, P(char, 1), m, arg(c, 3));
}
FN(setbuf) { GFile *f = file_arg(c, P(GFile, 0)); if (f) do_setvbuf(f, P(char, 1), arg(c, 1) ? 0 : F_NBF, 512); return 0; }

// ======================== ký tự rộng qua FILE ========================
// stdin, stdout, stderr nói UTF-8 với máy chủ; tệp thường theo locale
static bool stream_utf8(const GFile *f, const Fd *d) { return d->uni == UNI_8 || crt_codepage == 65001 || (f->file >= 0 && f->file <= 2); }
static int file_putwc(GFile *f, u16 ch) {
    Fd *d = fd_get(f->file);
    if (!d) { f->flag |= F_ERR; return -1; }
    if (!d->text || d->uni == UNI_16) {
        if (d->text && ch == '\n') { u16 cr = '\r'; if (file_write(f, (char *)&cr, 2) != 2) return -1; }
        return file_write(f, (char *)&ch, 2) == 2 ? ch : -1;
    }
    if (ch < 0x80) return file_putc(f, ch) < 0 ? -1 : ch;
    char b[8]; int n;
    FExt *e = EX(f);
    if (!stream_utf8(f, d) && ch < 0x100) { b[0] = (char)ch; n = 1; }
    else {
        u32 cp = ch;
        if (ch >= 0xd800 && ch < 0xdc00) { e->hi = ch; return ch; }
        if (ch >= 0xdc00 && ch < 0xe000 && e->hi) cp = 0x10000 + ((u32)(e->hi - 0xd800) << 10) + (ch - 0xdc00u);
        e->hi = 0;
        n = crt_utf8_put(b, cp);
    }
    return file_write(f, b, (size_t)n) == (size_t)n ? ch : -1;
}
static int file_getwc(GFile *f) { // -1: hết tệp
    Fd *d = fd_get(f->file);
    FExt *e = EX(f);
    if (!d) { f->flag |= F_ERR; return -1; }
    if (e->lo) { int r = e->lo; e->lo = 0; return r; }
    if (!d->text || d->uni == UNI_16) {
        int a = file_getc(f), b = a < 0 ? -1 : file_getc(f);
        if (b < 0) return -1;
        int v = a | b << 8;
        if (d->text && v == '\r') { // CRLF của UTF-16
            int x = file_getc(f), y = x < 0 ? -1 : file_getc(f);
            if (y >= 0 && (x | y << 8) == '\n') return '\n';
            if (y >= 0) { if (f->ptr - f->base >= 2) { f->ptr -= 2; f->cnt += 2; } else e->lo = (u16)(x | y << 8); }
        }
        return v;
    }
    int a = file_getc(f);
    if (a < 0x80 || !stream_utf8(f, d)) return a;
    int more = a >= 0xf0 ? 3 : a >= 0xe0 ? 2 : a >= 0xc0 ? 1 : 0;
    u32 cp = more == 3 ? a & 7 : more == 2 ? a & 15 : more ? a & 31 : a;
    while (more-- > 0) {
        int b = file_getc(f);
        if ((b & 0xc0) != 0x80) { if (b >= 0) file_ungetc(f, b); return 0xfffd; }
        cp = cp << 6 | (b & 0x3f);
    }
    if (cp > 0xffff) { cp -= 0x10000; e->lo = (u16)(0xdc00 | (cp & 0x3ff)); return (int)(0xd800 | cp >> 10); }
    return (int)cp;
}
static int file_ungetwc(GFile *f, int ch) {
    if (ch < 0 || ch == 0xffff) return -1;
    Fd *d = fd_get(f->file);
    if (!d) return -1;
    if (ch < 0x80 && d->text && d->uni != UNI_16) return file_ungetc(f, ch) < 0 ? -1 : ch;
    if (EX(f)->lo) return -1;
    EX(f)->lo = (u16)ch;
    f->flag &= ~F_EOF;
    return ch;
}
#define WEOF16 0xffffull
static u64 wret(int r) { return r < 0 ? WEOF16 : (u64)(u16)r; }
FN(fgetwc) { WITH(f, 0, WEOF16); int r = file_getwc(f); unlockf_(f); return wret(r); }
FN(getwchar) { lockf_(IN); int r = file_getwc(IN); unlockf_(IN); return wret(r); }
FN(fputwc) { u16 ch = (u16)arg(c, 0); WITH(f, 1, WEOF16); int r = file_putwc(f, ch); unlockf_(f); return wret(r); }
FN(putwchar) { u16 ch = (u16)arg(c, 0); lockf_(OUT); int r = file_putwc(OUT, ch); unlockf_(OUT); return wret(r); }
FN(ungetwc) { int ch = (u16)arg(c, 0); WITH(f, 1, WEOF16); int r = file_ungetwc(f, ch); unlockf_(f); return wret(r); }
static bool file_putws(GFile *f, const u16 *s, size_t n) {
    // Gộp thành khối UTF-8 khi được, để in ra màn hình không bị xé từng ký tự
    Fd *d = fd_get(f->file);
    if (d && d->text && d->uni != UNI_16 && (f->flag & F_WRITE)) {
        char b[512]; int o = 0;
        for (size_t i = 0; i < n; i++) {
            if (s[i] < 0x80) { b[o++] = (char)s[i]; if (o == sizeof b) { if (file_write(f, b, (size_t)o) != (size_t)o) return false; o = 0; } continue; }
            if (o) { if (file_write(f, b, (size_t)o) != (size_t)o) return false; o = 0; }
            if (file_putwc(f, s[i]) < 0) return false;
        }
        return !o || file_write(f, b, (size_t)o) == (size_t)o;
    }
    for (size_t i = 0; i < n; i++) if (file_putwc(f, s[i]) < 0) return false;
    return true;
}
FN(fputws) { const u16 *s = P(u16, 0); WITH(f, 1, NEG); bool ok = file_putws(f, s, wlen(s)); unlockf_(f); return ok ? 0 : NEG; }
FN(_putws) { const u16 *s = P(u16, 0); lockf_(OUT); bool ok = file_putws(OUT, s, wlen(s)) && file_putwc(OUT, '\n') >= 0; unlockf_(OUT); return ok ? 0 : NEG; }
FN(fgetws) {
    u16 *out = P(u16, 0); int n = I32(1), o = 0;
    if (!out || n <= 0) { if (n) crt_invalid(c, W_EINVAL); return 0; }
    WITH(f, 2, 0);
    while (o < n - 1) {
        int ch = file_getwc(f);
        if (ch < 0) break;
        out[o++] = (u16)ch;
        if (ch == '\n') break;
    }
    unlockf_(f);
    if (!o && n > 1) return 0;
    out[o] = 0;
    return (u64)out;
}
static u64 getws_api(u16 *out, size_t cap) {
    size_t o = 0; int ch;
    lockf_(IN);
    while ((ch = file_getwc(IN)) >= 0 && ch != '\n') if (o + 1 < cap) out[o++] = (u16)ch;
    unlockf_(IN);
    if (ch < 0 && !o) return 0;
    out[o] = 0;
    return (u64)out;
}
FN(_getws) { return getws_api(P(u16, 0), SIZE_MAX); }
FN(_getws_s) { return getws_api(P(u16, 0), arg(c, 1)); }

// ======================== printf ========================
typedef struct {
    bool wide, bad;
    void *buf; size_t cap;    // sprintf
    GFile *f;                 // fprintf
    size_t n;                 // số ký tự đã in, kể cả phần không vừa buf
    size_t tn;
    union { char c[512]; u16 w[256]; } t;
} Out;
// PF_LEGACY: số thực kiểu msvcrt cũ (17 chữ số có nghĩa, mũ 3 chữ số, 1.#INF). PF_WIDE_S: trong hàm rộng, %s là chuỗi rộng.
enum { PF_LEGACY = 1, PF_WIDE_S = 2, PF_EVEN = 4, PF_EXP3 = 8, PF_OLDINF = 16 };

static void out_flush(Out *o) {
    if (!o->tn) return;
    if (!(o->wide ? file_putws(o->f, o->t.w, o->tn) : file_write(o->f, o->t.c, o->tn) == o->tn)) o->bad = true;
    o->tn = 0;
}
static inline void out1(Out *o, u32 ch) {
    if (o->f) {
        if (o->wide) { if (o->tn == 256) out_flush(o); o->t.w[o->tn++] = (u16)ch; }
        else { if (o->tn == 512) out_flush(o); o->t.c[o->tn++] = (char)ch; }
    } else if (o->n < o->cap) put_at(o->buf, o->n, o->wide, ch);
    o->n++;
}
static void outs(Out *o, const char *s, size_t n) { // chữ ASCII, hoặc byte nguyên khi đích hẹp
    if (!o->wide && !o->f) {
        if (o->n < o->cap) memmove((char *)o->buf + o->n, s, MIN(n, o->cap - o->n));
        o->n += n;
        return;
    }
    for (size_t i = 0; i < n; i++) out1(o, (u8)s[i]);
}
static void outw(Out *o, const u16 *s, size_t n) { for (size_t i = 0; i < n; i++) out1(o, s[i]); }
static void pad(Out *o, u32 ch, i64 n) { while (n-- > 0) out1(o, ch); }

// Giá trị = d[0].d[1]d[2]... nhân 10^e
typedef struct { char d[1200]; int n, e; } Digits;
static void cut(Digits *g, int nd, bool even) { // giữ nd chữ số, làm tròn phần bỏ đi
    if (nd >= g->n) return;
    if (nd < 0) { g->n = 0; return; }
    bool up = g->d[nd] >= '5';
    if (even && g->d[nd] == '5') {
        bool tie = true;
        for (int i = nd + 1; i < g->n && tie; i++) tie = g->d[i] == '0';
        if (tie) up = nd && (g->d[nd - 1] & 1);
    }
    g->n = nd;
    if (!up) return;
    int i = nd - 1;
    while (i >= 0 && g->d[i] == '9') g->d[i--] = '0';
    if (i >= 0) { g->d[i]++; return; }
    g->d[0] = '1'; g->e++;
    if (!nd) g->n = 1;
}
static inline void two_digits(char *o, u32 v) { u32 t = v * 205 >> 11; o[0] = (char)('0' + t); o[1] = (char)('0' + v - 10 * t); } // v < 100
static char *dec(char *e, u64 v) { // viết v lùi từ e, trả về chữ số đầu; v = 0 thì không viết gì
    while (v >> 32) { u64 q = v / 100; two_digits(e -= 2, (u32)(v - q * 100)); v = q; }
    u32 w = (u32)v;
    while (w >= 100) { two_digits(e -= 2, w % 100); w /= 100; }
    if (w >= 10) { two_digits(e -= 2, w); return e; }
    if (w) *--e = (char)('0' + w);
    return e;
}
// 18 chữ số đầu của v, cắt cụt, cộng một chữ số '1' nếu phía sau còn khác 0: đủ để làm tròn đúng khi giữ từ 17 chữ số trở xuống.
// Tính bằng số nguyên 128 bit nên chỉ nhận 1e-9 < v < 1e44; ngoài khoảng ấy trả false.
static bool digits_fast(double v, Digits *g) {
    static const u64 five[] = { 1, 5, 25, 125, 625, 3125, 15625, 78125, 390625, 1953125, 9765625, 48828125, 244140625, 1220703125, 6103515625, 30517578125, 152587890625, 762939453125, 3814697265625, 19073486328125,
        95367431640625, 476837158203125, 2384185791015625, 11920928955078125, 59604644775390625, 298023223876953125, 1490116119384765625, 7450580596923828125 };
    u64 bits, q; memcpy(&bits, &v, 8);
    int e = (int)(bits >> 52 & 0x7ff) - 1075;
    u64 m = (bits & ((1ull << 52) - 1)) | 1ull << 52;
    if (e < -82 || e > 93) return false;
    int x = ((e + 52) * 1233) >> 12;  // log10, thiếu nhiều nhất một
    bool rest;
    for (;; x++) {
        int k = 17 - x, sh = e + k;
        if (k > 27 || k < -27) return false;
        if (k >= 0) {
            u128 n = (u128)m * five[k];
            if (sh >= 0) { n <<= sh; rest = false; } else { rest = (n & (((u128)1 << -sh) - 1)) != 0; n >>= -sh; }
            q = n >> 64 ? ~0ull : (u64)n;
        } else {
            u128 n = (u128)m << sh, r = n / five[-k];
            rest = r * five[-k] != n; q = r >> 64 ? ~0ull : (u64)r;
        }
        if (q < 1000000000000000000ull) break;
    }
    if (q < 100000000000000000ull) return false;
    dec(g->d + 18, q);
    g->d[18] = rest ? '1' : '0';
    g->n = 19; g->e = x;
    return true;
}
static void digits_of(double v, int nd, Digits *g) { // nd chữ số có nghĩa, máy chủ làm tròn đúng
    char t[1200];
    if (nd < 1) nd = 1;
    if (nd > 1150) nd = 1150;
    snprintf(t, sizeof t, "%.*e", nd - 1, fabs(v));
    char *e = strchr(t, 'e');
    g->d[0] = t[0];
    g->n = nd;
    if (nd > 1) memcpy(g->d + 1, t + 2, (size_t)nd - 1);
    g->e = v == 0 ? 0 : atoi(e + 1);
}
static inline char dig(const Digits *g, int i) { return i >= 0 && i < g->n ? g->d[i] : '0'; }

typedef struct { char *p; size_t n; i64 zeros_at, zeros; } Num; // zeros: số 0 thêm tại vị trí zeros_at, để độ chính xác lớn khỏi cần đệm lớn
static void put_exp(char **p, int e, bool upper, bool three) {
    *(*p)++ = upper ? 'E' : 'e';
    *(*p)++ = e < 0 ? '-' : '+';
    if (e < 0) e = -e;
    if (three || e >= 100) { *(*p)++ = (char)('0' + e / 100); e %= 100; }
    *(*p)++ = (char)('0' + e / 10);
    *(*p)++ = (char)('0' + e % 10);
}
// Viết |v| vào b (cần 1600 chỗ). Trả về độ dài; *zat, *zn: chỗ và số lượng số 0 phải chèn thêm.
static size_t fmt_float(char *b, double v, char conv, int prec, bool alt, u32 opt, int *zat, int *zn) {
    char lower = conv | 0x20, *p = b;
    bool upper = conv < 'a', legacy = opt & PF_LEGACY, three = opt & (PF_LEGACY | PF_EXP3);
    *zat = *zn = 0;
    if (lower == 'a') {
        u64 bits; memcpy(&bits, &v, 8);
        u64 m = bits & ((1ull << 52) - 1); int e = (int)(bits >> 52 & 0x7ff);
        u64 lead = e ? 1 : 0;
        if (e) e -= 1023; else e = m ? -1022 : 0;
        if (prec < 0) prec = legacy ? 6 : 13;
        if (prec < 13) {
            int s = (13 - prec) * 4;
            u64 all = lead << 52 | m, half = 1ull << (s - 1), rest = all & ((1ull << s) - 1);
            all >>= s;
            if (rest > half || (rest == half && (all & 1))) all++;
            all <<= s;
            lead = all >> 52; m = all & ((1ull << 52) - 1);
        }
        const char *hex = upper ? "0123456789ABCDEF" : "0123456789abcdef";
        *p++ = '0'; *p++ = upper ? 'X' : 'x'; *p++ = (char)('0' + lead);
        if (prec || alt) *p++ = POINT;
        for (int i = 0; i < prec && i < 13; i++) *p++ = hex[m >> (48 - 4 * i) & 15];
        if (prec > 13) { *zat = (int)(p - b); *zn = prec - 13; }
        *p++ = upper ? 'P' : 'p'; *p++ = e < 0 ? '-' : '+';
        p += sprintf(p, "%d", abs(e));
        return (size_t)(p - b);
    }
    static __thread Digits g;
    bool even = (opt & PF_EVEN) && !legacy;
    if (prec < 0) prec = 6;
    if (!isfinite(v)) { // chỉ kiểu cũ đi tới đây: "1.#INF" bị làm tròn như một dãy chữ số
        u64 bits; memcpy(&bits, &v, 8);
        const char *s = isinf(v) ? "1#INF" : !(bits >> 51 & 1) ? "1#SNAN" : bits == 0xfff8000000000000ull ? "1#IND" : "1#QNAN";
        g.n = (int)strlen(s); g.e = 0;
        memcpy(g.d, s, (size_t)g.n);
    } else {
        bool fast = v == 0 ? (g.d[0] = '0', g.n = 1, g.e = 0, true) : digits_fast(v, &g);
        if (legacy) { if (fast) cut(&g, 17, true); else digits_of(v, 17, &g); }
        else {
            int nd = lower == 'f' ? g.e + 1 + prec : lower == 'e' ? prec + 1 : prec;
            if (!fast || (nd > 17 && g.n == 19 && g.d[18] != '0')) {
                digits_of(v, 41, &g);
                nd = lower == 'f' ? g.e + 1 + prec : lower == 'e' ? prec + 1 : prec;
                if (nd + 30 > g.n) { if (nd > 1100) nd = 1100; digits_of(v, nd + 30, &g); }
            }
        }
    }
    if (lower == 'g') {
        if (!prec) prec = 1;
        cut(&g, prec, even);
        int x = g.e;
        bool f_style = x >= -4 && x < prec;
        prec = f_style ? prec - 1 - x : prec - 1;
        if (!alt) { // bỏ số 0 cuối
            int last = g.n - 1;
            while (last > 0 && g.d[last] == '0') last--;
            int keep = f_style ? last - x : last;
            if (keep < 0) keep = 0;
            if (prec > keep) prec = keep;
        }
        lower = f_style ? 'f' : 'e';
    } else if (lower == 'e') cut(&g, prec + 1, even);
    else cut(&g, g.e + 1 + prec, even);
    int fp = MIN(prec, 1100);
    if (lower == 'e') {
        *p++ = dig(&g, 0);
        if (prec || alt) *p++ = POINT;
        for (int i = 1; i <= fp; i++) *p++ = dig(&g, i);
        if (prec > fp) { *zat = (int)(p - b); *zn = prec - fp; }
        put_exp(&p, g.n && g.d[0] != '0' ? g.e : 0, upper, three);
        return (size_t)(p - b);
    }
    if (g.e < 0 || !g.n) *p++ = '0';
    else for (int i = 0; i <= g.e; i++) *p++ = dig(&g, i);
    if (prec || alt) *p++ = POINT;
    for (int i = 1; i <= fp; i++) *p++ = g.n ? dig(&g, g.e + i) : '0';
    if (prec > fp) { *zat = (int)(p - b); *zn = prec - fp; }
    return (size_t)(p - b);
}

static void out_field(Out *o, const char *pre, size_t pn, const char *s, size_t n, int zat, int zn, int width, bool left, bool zero) {
    i64 gap = (i64)width - (i64)(pn + n) - zn;
    if (!left && !zero) pad(o, ' ', gap);
    outs(o, pre, pn);
    if (!left && zero) pad(o, '0', gap);
    if (zn) { outs(o, s, (size_t)zat); pad(o, '0', zn); outs(o, s + zat, n - (size_t)zat); } else outs(o, s, n);
    if (left) pad(o, ' ', gap);
}
static void out_text(Out *o, const void *s, size_t n, bool sw, int width, int prec, bool left, bool zero) {
    // Đổi giữa hẹp và rộng nếu nguồn khác đích
    char tc[512]; u16 tw[512];
    void *heap = NULL;
    if (sw && !o->wide) {
        size_t k = crt_narrow(s, n, NULL, 0, UCRT);
        if (k == SIZE_MAX) { ERR = W_EILSEQ; o->bad = true; return; } // ký tự không có trong bảng mã của ngôn ngữ đang đặt
        while (prec >= 0 && k > (size_t)prec) { n--; k = crt_narrow(s, n, NULL, 0, UCRT); }
        char *b = k < sizeof tc ? tc : (heap = malloc(k + 1));
        crt_narrow(s, n, b, k + 1, UCRT);
        s = b; n = k;
    } else if (!sw && o->wide) {
        size_t k = crt_widen(s, n, NULL, 0, false);
        u16 *b = k < 512 ? tw : (heap = malloc((k + 1) * 2));
        crt_widen(s, n, b, k + 1, false);
        s = b; n = prec >= 0 ? MIN(k, (size_t)prec) : k;
    }
    i64 gap = (i64)width - (i64)n;
    if (!left) pad(o, zero ? '0' : ' ', gap);
    if (o->wide) outw(o, s, n); else outs(o, s, n);
    if (left) pad(o, ' ', gap);
    free(heap);
}

static void format(Out *o, const void *fmt, const u64 *ap, u32 opt) {
    const bool w = o->wide;
    const u64 *first = ap;
    size_t i = 0;
    for (;;) {
        size_t j = i;
        while (at(fmt, j, w) && at(fmt, j, w) != '%') j++;
        if (j > i) { if (w) outw(o, (const u16 *)fmt + i, j - i); else outs(o, (const char *)fmt + i, j - i); }
        i = j;
        if (!at(fmt, i, w)) return;
        i++;
        const u64 *pos = NULL; // %n$ của họ printf_p
        size_t k = i; int num = 0;
        while (at(fmt, k, w) - '0' < 10u && num < 1000) num = num * 10 + (int)(at(fmt, k++, w) - '0');
        if (num && at(fmt, k, w) == '$') { pos = first + num - 1; i = k + 1; }
        bool left = false, plus = false, space = false, alt = false, zero = false;
        for (;; i++) {
            u32 ch = at(fmt, i, w);
            if (ch == '-') left = true; else if (ch == '+') plus = true; else if (ch == ' ') space = true;
            else if (ch == '#') alt = true; else if (ch == '0') zero = true; else break;
        }
        int width = 0, prec = -1;
#define STAR(x) do { i++; int q = 0; size_t s_ = i; while (at(fmt, s_, w) - '0' < 10u) q = q * 10 + (int)(at(fmt, s_++, w) - '0'); \
            if (q && at(fmt, s_, w) == '$') { x = (i32)first[q - 1]; i = s_ + 1; } else x = (i32)*ap++; } while (0)
        if (at(fmt, i, w) == '*') { STAR(width); if (width < 0) { left = true; width = -width; } }
        else while (at(fmt, i, w) - '0' < 10u) width = width * 10 + (int)(at(fmt, i++, w) - '0');
        if (at(fmt, i, w) == '.') {
            i++; prec = 0;
            if (at(fmt, i, w) == '*') { STAR(prec); if (prec < 0) prec = -1; }
            else while (at(fmt, i, w) - '0' < 10u) prec = prec * 10 + (int)(at(fmt, i++, w) - '0');
        }
        int size = 4; bool h = false, l = false;
        for (;; i++) {
            u32 ch = at(fmt, i, w), nx = ch ? at(fmt, i + 1, w) : 0;
            if (ch == 'h') { size = size == 2 ? 1 : 2; h = true; }
            else if (ch == 'l') { if (l) size = 8; l = true; }
            else if (ch == 'w') l = true;
            else if (ch == 'L') continue;
            else if (ch == 'j' || ch == 'z' || ch == 't') size = 8;
            else if (ch == 'I') {
                if (nx == '6' && at(fmt, i + 2, w) == '4') { size = 8; i += 2; }
                else if (nx == '3' && at(fmt, i + 2, w) == '2') { size = 4; i += 2; }
                else size = 8;
            } else break;
        }
        u32 conv = at(fmt, i, w);
        if (!conv) return;
        i++;
#define NEXT() (pos ? *pos : *ap++)
        char b[1600], pre[4]; size_t pn = 0;
        switch (conv) {
        case '%': out1(o, '%'); break;
        case 'd': case 'i': case 'u': case 'x': case 'X': case 'o': case 'p': {
            u64 v = NEXT(); bool neg = false;
            if (conv == 'p') { size = 8; prec = 16; alt = false; }
            if (conv == 'd' || conv == 'i') {
                i64 s = size == 1 ? (i8)v : size == 2 ? (i16)v : size == 4 ? (i32)v : (i64)v;
                neg = s < 0; v = neg ? 0 - (u64)s : (u64)s;
                if (neg) pre[pn++] = '-'; else if (plus) pre[pn++] = '+'; else if (space) pre[pn++] = ' ';
            } else v = size == 1 ? (u8)v : size == 2 ? (u16)v : size == 4 ? (u32)v : v;
            u32 base = conv == 'o' ? 8 : conv == 'x' || conv == 'X' || conv == 'p' ? 16 : 10;
            const char *dg = conv == 'x' ? "0123456789abcdef" : "0123456789ABCDEF";
            char *e = b + 80, *s = e;
            if (base == 10) s = dec(e, v); else for (u64 x = v; x; x >>= base == 8 ? 3 : 4) *--s = dg[x & (base - 1)];
            size_t n = (size_t)(e - s);
            if (base == 16 && alt && v) { pre[pn++] = '0'; pre[pn++] = (char)conv; }
            if (prec >= 0) zero = false; else prec = 1;
            if (base == 8 && alt && (i64)n >= prec && (v || !n)) { if (n) *--s = '0', n++; else prec = 1; }
            int zn = prec > (int)n ? prec - (int)n : 0;
            out_field(o, pre, pn, s, n, 0, zn, width, left, zero);
            break;
        }
        case 'e': case 'E': case 'f': case 'F': case 'g': case 'G': case 'a': case 'A': {
            u64 raw = NEXT(); double v; memcpy(&v, &raw, 8);
            int zat, zn; size_t n;
            if (raw >> 63) pre[pn++] = '-'; else if (plus) pre[pn++] = '+'; else if (space) pre[pn++] = ' ';
            if (!isfinite(v) && !(opt & (PF_LEGACY | PF_OLDINF))) {
                const char *s = isinf(v) ? "inf" : !(raw >> 51 & 1) ? "nan(snan)" : raw == 0xfff8000000000000ull ? "nan(ind)" : "nan";
                n = strlen(s);
                for (size_t q = 0; q <= n; q++) b[q] = conv < 'a' && s[q] >= 'a' ? (char)(s[q] - 32) : s[q];
                zat = zn = 0; zero = false;
            } else {
                if (prec > 100000000) prec = 100000000;
                n = fmt_float(b, v, (char)conv, prec, alt, opt, &zat, &zn);
                if ((conv | 0x20) == 'a') { pre[pn++] = b[0]; pre[pn++] = b[1]; memmove(b, b + 2, n -= 2); if (zn) zat -= 2; } // số 0 lấp đứng sau 0x
            }
            out_field(o, pre, pn, b, n, zat, zn, width, left, zero);
            break;
        }
        case 'c': case 'C': {
            bool sw = w ? (opt & PF_WIDE_S) != 0 : false;
            if (conv == 'C') sw = !sw;
            if (h) sw = false; else if (l) sw = true;
            u64 v = NEXT(); u16 wc = (u16)v; char nc = (char)v;
            out_text(o, sw ? (void *)&wc : (void *)&nc, 1, sw, width, -1, left, zero);
            break;
        }
        case 's': case 'S': case 'Z': {
            bool sw = w ? (opt & PF_WIDE_S) != 0 : false;
            if (conv == 'S') sw = !sw;
            if (conv == 'Z') sw = false;
            if (h) sw = false; else if (l) sw = true;
            const void *s = (const void *)NEXT(); size_t n = 0;
            if (conv == 'Z') { // ANSI_STRING, UNICODE_STRING
                const u16 *z = s;
                s = z ? *(void *const *)(z + 4) : NULL;
                if (s) { n = sw ? z[0] / 2 : z[0]; if (prec >= 0 && n > (size_t)prec) n = (size_t)prec; }
            } else if (s) while ((prec < 0 || n < (size_t)prec) && at(s, n, sw)) n++;
            if (!s) { s = "(null)"; sw = false; n = prec >= 0 && prec < 6 ? (size_t)prec : 6; }
            out_text(o, s, n, sw, width, prec, left, zero);
            break;
        }
        case 'n': {
            void *p = (void *)NEXT();
            if (!p) { o->bad = true; return; }
            if (size == 1) *(i8 *)p = (i8)o->n; else if (size == 2) *(i16 *)p = (i16)o->n; else if (size == 4) *(i32 *)p = (i32)o->n; else *(i64 *)p = (i64)o->n;
            break;
        }
        default: out1(o, conv); break;
        }
    }
}

static u64 pr_file(Cpu *c, GFile *f, const void *fmt, const u64 *ap, u32 opt, bool w) {
    if (!file_arg(c, f)) return NEG;
    if (!fmt) { crt_invalid(c, W_EINVAL); return NEG; }
    Out o; o.wide = w; o.bad = false; o.buf = NULL; o.cap = 0; o.f = f; o.n = o.tn = 0;
    lockf_(f);
    if (!begin_write(f)) o.bad = true; else { format(&o, fmt, ap, opt); out_flush(&o); }
    unlockf_(f);
    return o.bad ? NEG : (u64)o.n;
}
// Cách đóng chuỗi khi thiếu chỗ
enum { R_OLD, R_C99, R_CUT }; // R_OLD: _snprintf, không đóng và trả -1. R_C99: đóng và trả độ dài cần. R_CUT: đóng và trả -1
static i64 pr_buf(void *buf, size_t cap, int rule, const void *fmt, const u64 *ap, u32 opt, bool w) {
    Out o; o.wide = w; o.bad = false; o.buf = buf; o.cap = buf ? cap : 0; o.f = NULL; o.n = o.tn = 0;
    if (!fmt) { crt_invalid(&self->cpu, W_EINVAL); return -1; }
    format(&o, fmt, ap, opt);
    if (o.bad) { if (buf && cap) put_at(buf, 0, w, 0); return -1; }
    if (!buf) return (i64)o.n;
    if (rule == R_OLD) { if (o.n < cap) put_at(buf, o.n, w, 0); return o.n <= cap ? (i64)o.n : -1; }
    if (cap) put_at(buf, MIN(o.n, cap - 1), w, 0);
    return rule == R_C99 || o.n < cap ? (i64)o.n : -1;
}
static u64 pr_buf_s(Cpu *c, void *buf, size_t size, size_t count, const void *fmt, const u64 *ap, u32 opt, bool w) {
    if (!buf || !size) { if (!buf && !size && !count) return 0; crt_invalid(c, W_EINVAL); return NEG; }
    size_t eff = count < size ? count + 1 : size;
    i64 r = pr_buf(buf, eff, R_CUT, fmt, ap, opt, w);
    if (r < 0 && count >= size && count != SIZE_MAX) { put_at(buf, 0, w, 0); crt_invalid(c, W_ERANGE); }
    return (u64)r;
}

// Họ tên cũ của msvcrt. K: vị trí tham số định dạng; các bản _l có thêm locale ngay sau; bản v nhận va_list.
#define OPT_OLD (PF_LEGACY | PF_WIDE_S)
static inline const u64 *va(Cpu *c, int i, bool v) { return v ? P(u64, i) : arg_list(c, i); }
#define PRINT_FILE(name, w, who, K) \
    FN(name) { return pr_file(c, who, P(void, K), va(c, K + 1, false), OPT_OLD, w); }
#define PRINT_FILE_V(name, w, who, K) \
    FN(name) { return pr_file(c, who, P(void, K), va(c, K + 1, true), OPT_OLD, w); }
#define PRINT_FILE_L(name, w, who, K) \
    FN(name) { return pr_file(c, who, P(void, K), va(c, K + 2, false), OPT_OLD, w); }
#define PRINT_FILE_VL(name, w, who, K) \
    FN(name) { return pr_file(c, who, P(void, K), va(c, K + 2, true), OPT_OLD, w); }
PRINT_FILE(printf, false, OUT, 0) PRINT_FILE_V(vprintf, false, OUT, 0) PRINT_FILE_L(_printf_l, false, OUT, 0) PRINT_FILE_VL(_vprintf_l, false, OUT, 0)
PRINT_FILE(wprintf, true, OUT, 0) PRINT_FILE_V(vwprintf, true, OUT, 0) PRINT_FILE_L(_wprintf_l, true, OUT, 0) PRINT_FILE_VL(_vwprintf_l, true, OUT, 0)
PRINT_FILE(fprintf, false, P(GFile, 0), 1) PRINT_FILE_V(vfprintf, false, P(GFile, 0), 1) PRINT_FILE_L(_fprintf_l, false, P(GFile, 0), 1) PRINT_FILE_VL(_vfprintf_l, false, P(GFile, 0), 1)
PRINT_FILE(fwprintf, true, P(GFile, 0), 1) PRINT_FILE_V(vfwprintf, true, P(GFile, 0), 1) PRINT_FILE_L(_fwprintf_l, true, P(GFile, 0), 1) PRINT_FILE_VL(_vfwprintf_l, true, P(GFile, 0), 1)

// (buf, fmt): không biết cỡ
#define PRINT_RAW(name, w, l, v) FN(name) { return (u64)pr_buf(P(void, 0), SIZE_MAX, R_C99, P(void, 1), va(c, 2 + l, v), OPT_OLD, w); }
PRINT_RAW(sprintf, false, 0, false) PRINT_RAW(vsprintf, false, 0, true) PRINT_RAW(_sprintf_l, false, 1, false) PRINT_RAW(_vsprintf_l, false, 1, true)
PRINT_RAW(_swprintf, true, 0, false) PRINT_RAW(_vswprintf, true, 0, true)
// (buf, n, fmt)
#define PRINT_N(name, w, l, v, rule) FN(name) { return (u64)pr_buf(P(void, 0), arg(c, 1), rule, P(void, 2), va(c, 3 + l, v), OPT_OLD, w); }
PRINT_N(_snprintf, false, 0, false, R_OLD) PRINT_N(_vsnprintf, false, 0, true, R_OLD) PRINT_N(_snprintf_l, false, 1, false, R_OLD) PRINT_N(_vsnprintf_l, false, 1, true, R_OLD)
PRINT_N(_snwprintf, true, 0, false, R_OLD) PRINT_N(_vsnwprintf, true, 0, true, R_OLD) PRINT_N(_snwprintf_l, true, 1, false, R_OLD) PRINT_N(_vsnwprintf_l, true, 1, true, R_OLD)
PRINT_N(snprintf, false, 0, false, R_C99) PRINT_N(vsnprintf, false, 0, true, R_C99)
PRINT_N(_snprintf_c, false, 0, false, R_CUT) PRINT_N(_vsnprintf_c, false, 0, true, R_CUT) PRINT_N(_snprintf_c_l, false, 1, false, R_CUT) PRINT_N(_vsnprintf_c_l, false, 1, true, R_CUT) PRINT_N(_swprintf_c, true, 0, false, R_CUT) PRINT_N(_vswprintf_c, true, 0, true, R_CUT)
PRINT_N(_swprintf_l, true, 1, false, R_CUT) PRINT_N(_vswprintf_l, true, 1, true, R_CUT)
// (buf, cỡ, fmt), tràn là lỗi
#define PRINT_S(name, w, l, v) FN(name) { u64 n = arg(c, 1); return pr_buf_s(c, P(void, 0), n, n ? n : 1, P(void, 2), va(c, 3 + l, v), OPT_OLD, w); }
PRINT_S(sprintf_s, false, 0, false) PRINT_S(vsprintf_s, false, 0, true) PRINT_S(_sprintf_s_l, false, 1, false) PRINT_S(_vsprintf_s_l, false, 1, true)
PRINT_S(swprintf_s, true, 0, false) PRINT_S(vswprintf_s, true, 0, true) PRINT_S(_swprintf_s_l, true, 1, false) PRINT_S(_vswprintf_s_l, true, 1, true)
// (buf, cỡ, số ký tự, fmt)
#define PRINT_NS(name, w, l, v) FN(name) { return pr_buf_s(c, P(void, 0), arg(c, 1), arg(c, 2), P(void, 3), va(c, 4 + l, v), OPT_OLD, w); }
PRINT_NS(_snprintf_s, false, 0, false) PRINT_NS(_vsnprintf_s, false, 0, true) PRINT_NS(_snprintf_s_l, false, 1, false) PRINT_NS(_vsnprintf_s_l, false, 1, true)
PRINT_NS(_snwprintf_s, true, 0, false) PRINT_NS(_vsnwprintf_s, true, 0, true) PRINT_NS(_snwprintf_s_l, true, 1, false) PRINT_NS(_vsnwprintf_s_l, true, 1, true)
// (fmt): chỉ đếm
#define PRINT_COUNT(name, w, l, v) FN(name) { return (u64)pr_buf(NULL, 0, R_C99, P(void, 0), va(c, 1 + l, v), OPT_OLD, w); }
PRINT_COUNT(_scprintf, false, 0, false) PRINT_COUNT(_vscprintf, false, 0, true) PRINT_COUNT(_scprintf_l, false, 1, false) PRINT_COUNT(_vscprintf_l, false, 1, true)
PRINT_COUNT(_scwprintf, true, 0, false) PRINT_COUNT(_vscwprintf, true, 0, true) PRINT_COUNT(_scwprintf_l, true, 1, false) PRINT_COUNT(_vscwprintf_l, true, 1, true)

#define WITH_LOCALE(i, e) ({ point_l = arg(c, i) ? crt_locale_point(P(void, i)) : 0; u64 r_ = (u64)(e); point_l = 0; r_; })
// ---- cửa vào của ucrt: (tùy chọn, ..., fmt, locale, va_list) ----
static u32 uopt(u64 o) {
    crt_ucrt = true;
    return (o & 4 ? PF_WIDE_S : 0) | (o & 0x20 ? PF_EVEN : 0) | (o & 0x10 ? PF_EXP3 : 0) | (o & 8 ? PF_OLDINF : 0);
}
FN(__stdio_common_vfprintf) { return WITH_LOCALE(3, pr_file(c, P(GFile, 1), P(void, 2), P(u64, 4), uopt(arg(c, 0)), false)); }
FN(__stdio_common_vfwprintf) { return WITH_LOCALE(3, pr_file(c, P(GFile, 1), P(void, 2), P(u64, 4), uopt(arg(c, 0)), true)); }
static u64 u_vsprintf(Cpu *c, bool w) {
    u64 o = arg(c, 0);
    return WITH_LOCALE(4, pr_buf(P(void, 1), arg(c, 2), o & 1 ? R_OLD : o & 2 ? R_C99 : R_CUT, P(void, 3), P(u64, 5), uopt(o), w));
}
FN(__stdio_common_vsprintf) { return u_vsprintf(c, false); }
FN(__stdio_common_vswprintf) { return u_vsprintf(c, true); }
FN(__stdio_common_vsprintf_s) { u64 n = arg(c, 2); return WITH_LOCALE(4, pr_buf_s(c, P(void, 1), n, n ? n : 1, P(void, 3), P(u64, 5), uopt(arg(c, 0)), false)); }
FN(__stdio_common_vswprintf_s) { u64 n = arg(c, 2); return WITH_LOCALE(4, pr_buf_s(c, P(void, 1), n, n ? n : 1, P(void, 3), P(u64, 5), uopt(arg(c, 0)), true)); }
FN(__stdio_common_vsnprintf_s) { return WITH_LOCALE(5, pr_buf_s(c, P(void, 1), arg(c, 2), arg(c, 3), P(void, 4), P(u64, 6), uopt(arg(c, 0)), false)); }
FN(__stdio_common_vsnwprintf_s) { return WITH_LOCALE(5, pr_buf_s(c, P(void, 1), arg(c, 2), arg(c, 3), P(void, 4), P(u64, 6), uopt(arg(c, 0)), true)); }

// ======================== scanf ========================
typedef struct { bool wide, eof; const void *s; size_t pos, lim; GFile *f; i64 n; } In;
static int in_get(In *in) {
    int r;
    if (in->f) r = in->wide ? file_getwc(in->f) : file_getc(in->f);
    else r = in->pos < in->lim && at(in->s, in->pos, in->wide) ? (int)at(in->s, in->pos++, in->wide) : -1;
    if (r < 0) in->eof = true; else in->n++;
    return r;
}
static void in_back(In *in, int ch) {
    if (ch < 0) return;
    in->n--;
    if (!in->f) in->pos--; else if (in->wide) file_ungetwc(in->f, ch); else file_ungetc(in->f, ch);
}
static bool sp(int ch) { return ch == ' ' || (ch >= 9 && ch <= 13); }
static int digit_of(int ch) { return ch >= '0' && ch <= '9' ? ch - '0' : (ch | 32) >= 'a' && (ch | 32) <= 'z' ? (ch | 32) - 'a' + 10 : 99; }
typedef struct { void *p; size_t cap, n; bool wide, full; } Sink; // đích của %s %c %[
static void sink_put(Sink *k, In *in, int ch) {
    if (!k->p) return;
    char b[8]; u16 u[2]; const void *src; size_t n = 1;
    if (in->wide == k->wide) { if (k->wide) u[0] = (u16)ch; else b[0] = (char)ch; src = k->wide ? (void *)u : (void *)b; }
    else if (k->wide) { b[0] = (char)ch; u[0] = (u8)ch; crt_widen(b, 1, u, 2, false); src = u; }
    else { u[0] = (u16)ch; n = crt_narrow(u, 1, b, sizeof b, false); src = b; }
    if (k->n + n > k->cap) { k->full = true; return; }
    memcpy((char *)k->p + k->n * (k->wide ? 2 : 1), src, n * (k->wide ? 2 : 1));
    k->n += n;
}
static u64 do_scan(Cpu *c, In *in, const void *fmt, const u64 *ap, bool w, bool secure, bool iso) {
    int done = 0;
    size_t i = 0;
    if (!fmt) { crt_invalid(c, W_EINVAL); return NEG; }
    in->wide = w;
    if (in->f) lockf_(in->f);
    for (;;) {
        u32 fc = at(fmt, i, w);
        if (!fc) break;
        int ch;
        if (sp((int)fc)) {
            while (sp((int)at(fmt, i, w))) i++;
            while (sp(ch = in_get(in))) {}
            in_back(in, ch);
            continue;
        }
        if (fc != '%' || at(fmt, i + 1, w) == '%') {
            if (fc == '%') { i++; while (sp(ch = in_get(in))) {} } else ch = in_get(in);
            if (ch != (int)at(fmt, i, w)) { in_back(in, ch); goto stop; }
            i++;
            continue;
        }
        i++;
        bool skip = false, h = false, l = false, dbl = false; int width = 0, size = 4;
        if (at(fmt, i, w) == '*') { skip = true; i++; }
        while (at(fmt, i, w) - '0' < 10u) width = width * 10 + (int)(at(fmt, i++, w) - '0');
        for (;; i++) {
            u32 m = at(fmt, i, w);
            if (m == 'h') { size = size == 2 ? 1 : 2; h = true; }
            else if (m == 'l') { if (l) size = 8; l = dbl = true; }
            else if (m == 'L') { dbl = true; size = 8; }
            else if (m == 'w') l = true;
            else if (m == 'j' || m == 'z' || m == 't') size = 8;
            else if (m == 'I') {
                if (at(fmt, i + 1, w) == '6' && at(fmt, i + 2, w) == '4') { size = 8; i += 2; }
                else if (at(fmt, i + 1, w) == '3' && at(fmt, i + 2, w) == '2') i += 2;
                else size = 8;
            } else break;
        }
        u32 conv = at(fmt, i, w);
        if (!conv) break;
        i++;
        if (conv == 'n') {
            if (!skip) { void *p = (void *)*ap++; if (size == 8) *(i64 *)p = in->n; else if (size == 2) *(i16 *)p = (i16)in->n; else *(i32 *)p = (i32)in->n; }
            continue;
        }
        if (conv != 'c' && conv != 'C' && conv != '[') { while (sp(ch = in_get(in))) {} in_back(in, ch); if (ch < 0) goto stop; }
        int left = width ? width : INT32_MAX;
        switch (conv) {
        case 'd': case 'i': case 'u': case 'x': case 'X': case 'o': case 'p': {
            u32 base = conv == 'i' ? 0 : conv == 'o' ? 8 : conv == 'd' || conv == 'u' ? 10 : 16;
            bool neg = false, any = false; u64 v = 0;
            if (conv == 'p') size = 8;
            ch = in_get(in); left--;
            if ((ch == '-' || ch == '+') && left > 0) { neg = ch == '-'; ch = in_get(in); left--; }
            if (ch == '0' && (base == 0 || base == 16)) {
                any = true;
                if (left > 0) {
                    ch = in_get(in); left--;
                    if (ch == 'x' || ch == 'X') { base = 16; if (left > 0) { ch = in_get(in); left--; } else { ch = -1; left = -1; } }
                    else if (!base) base = 8;
                } else { ch = -1; left = -1; }
            } else if (!base) base = 10;
            while (left >= 0 && ch >= 0 && (u32)digit_of(ch) < base) {
                v = v * base + (u32)digit_of(ch); any = true;
                if (!left) { left = -1; break; }
                ch = in_get(in); left--;
            }
            if (left >= 0 || !any) in_back(in, ch);
            if (!any) goto stop;
            if (neg) v = 0 - v;
            if (skip) break;
            void *p = (void *)*ap++;
            if (size == 1) *(u8 *)p = (u8)v; else if (size == 2) *(u16 *)p = (u16)v; else if (size == 4) *(u32 *)p = (u32)v; else *(u64 *)p = v;
            done++;
            break;
        }
        case 'e': case 'E': case 'f': case 'F': case 'g': case 'G': case 'a': case 'A': {
            char b[512]; int n = 0, nd = 0; bool hex = false, dot = false, ex = false;
#define TAKE() do { if (n < (int)sizeof b - 1) b[n++] = (char)ch; left--; ch = left > 0 ? in_get(in) : -2; } while (0)
            ch = in_get(in);
            if (ch == '-' || ch == '+') TAKE();
            if (ch >= 0 && ((ch | 32) == 'i' || (ch | 32) == 'n')) {
                const char *word = (ch | 32) == 'i' ? "infinity" : "nan";
                int q = 0;
                while (word[q] && ch >= 0 && (ch | 32) == word[q]) { TAKE(); q++; }
                if (ch >= 0) in_back(in, ch);
                if (q != 3 && q != 8) goto stop;
                nd = 1;
            } else {
                for (;;) {
                    if (ch >= '0' && ch <= '9') { nd++; TAKE(); }
                    else if (ch == (u8)POINT && !dot && !ex) { dot = true; ch = '.'; TAKE(); }
                    else if ((ch == 'x' || ch == 'X') && !hex && nd == 1 && b[n - 1] == '0') { hex = true; TAKE(); }
                    else if (hex && !ex && ch >= 0 && digit_of(ch) < 16) { nd++; TAKE(); }
                    else if (nd && !ex && ch >= 0 && (ch | 32) == (hex ? 'p' : 'e')) { ex = true; TAKE(); if (ch == '-' || ch == '+') TAKE(); }
                    else break;
                }
                if (ch >= 0) in_back(in, ch);
            }
            if (!nd) goto stop;
            b[n] = 0;
            if (ex && UCRT && (b[n - 1] < '0' || b[n - 1] > '9')) { if (ch < 0) in->eof = true; goto stop; } // "1e" rồi hết: không phải số
            double v = strtod(b, NULL);
            if (skip) break;
            void *p = (void *)*ap++;
            if (dbl) *(double *)p = v; else *(float *)p = (float)v;
            done++;
            break;
        }
        case 's': case 'S': case 'c': case 'C': case '[': {
            bool tw = w && !iso;
            if (conv == 'S' || conv == 'C') tw = !tw;
            if (h) tw = false; else if (l) tw = true;
            u8 *set = NULL; bool invert = false;
            if (conv == '[') {
                static __thread u8 bits[8192];
                set = bits;
                memset(set, 0, w ? 8192 : 32);
                if (at(fmt, i, w) == '^') { invert = true; i++; }
                bool begin = true; u32 prev = 0;
                for (; at(fmt, i, w) && (begin || at(fmt, i, w) != ']'); i++, begin = false) {
                    u32 a = at(fmt, i, w), z = a;
                    if (a == '-' && !begin && at(fmt, i + 1, w) && at(fmt, i + 1, w) != ']') { i++; z = at(fmt, i, w); a = prev; if (a > z) { u32 t = a; a = z; z = t; } }
                    for (u32 q = a; q <= z; q++) set[q >> 3] |= (u8)(1 << (q & 7));
                    prev = z;
                }
                if (at(fmt, i, w)) i++;
            }
            Sink k = { .wide = tw, .cap = SIZE_MAX };
            if (!skip) { k.p = (void *)*ap++; if (secure) k.cap = (u32)*ap++; }
            bool is_c = conv == 'c' || conv == 'C';
            if (is_c && !width) left = 1;
            if (!is_c && !skip && secure) { if (!k.cap) goto stop; k.cap--; }
            int got = 0;
            while (left > 0) {
                ch = in_get(in);
                if (ch < 0) break;
                if (!is_c && (set ? (((set[ch >> 3] >> (ch & 7)) & 1) != 0) == invert : sp(ch))) { in_back(in, ch); break; }
                sink_put(&k, in, ch);
                got++; left--;
                if (k.full) break;
            }
            if (k.full) { put_at(k.p, 0, tw, 0); ERR = 12; goto stop; }
            if (is_c && got && !UCRT) left = 0;       // msvcrt nhận cả khi thiếu ký tự
            if (is_c ? width && left > 0 : !got) { if (is_c && got) in->eof = true; goto stop; }
            if (is_c && !got) goto stop;
            if (skip) break;
            if (!is_c) put_at(k.p, k.n, tw, 0);
            done++;
            break;
        }
        default: goto stop;
        }
    }
stop:
    if (in->f) unlockf_(in->f);
    return !done && in->eof ? NEG : (u64)done;
}
static u64 sc_file(Cpu *c, GFile *f, const void *fmt, const u64 *ap, bool w, bool s) {
    if (!file_arg(c, f)) return NEG;
    In in = { .f = f };
    return do_scan(c, &in, fmt, ap, w, s, false);
}
static u64 sc_str(Cpu *c, const void *str, size_t n, const void *fmt, const u64 *ap, bool w, bool s) {
    if (!str) { crt_invalid(c, W_EINVAL); return NEG; }
    In in = { .s = str, .lim = n };
    return do_scan(c, &in, fmt, ap, w, s, false);
}
#define SCAN_FILE(name, w, who, K, l, v, s) FN(name) { return sc_file(c, who, P(void, K), va(c, K + 1 + l, v), w, s); }
SCAN_FILE(scanf, false, IN, 0, 0, false, false) SCAN_FILE(scanf_s, false, IN, 0, 0, false, true) SCAN_FILE(vscanf, false, IN, 0, 0, true, false)
SCAN_FILE(wscanf, true, IN, 0, 0, false, false) SCAN_FILE(wscanf_s, true, IN, 0, 0, false, true)
SCAN_FILE(fscanf, false, P(GFile, 0), 1, 0, false, false) SCAN_FILE(fscanf_s, false, P(GFile, 0), 1, 0, false, true) SCAN_FILE(vfscanf, false, P(GFile, 0), 1, 0, true, false)
SCAN_FILE(fwscanf, true, P(GFile, 0), 1, 0, false, false) SCAN_FILE(fwscanf_s, true, P(GFile, 0), 1, 0, false, true)
SCAN_FILE(_scanf_l, false, IN, 0, 1, false, false) SCAN_FILE(_wscanf_l, true, IN, 0, 1, false, false)
SCAN_FILE(_fscanf_l, false, P(GFile, 0), 1, 1, false, false) SCAN_FILE(_fwscanf_l, true, P(GFile, 0), 1, 1, false, false)
SCAN_FILE(_scanf_s_l, false, IN, 0, 1, false, true) SCAN_FILE(_wscanf_s_l, true, IN, 0, 1, false, true) SCAN_FILE(_fscanf_s_l, false, P(GFile, 0), 1, 1, false, true) SCAN_FILE(_fwscanf_s_l, true, P(GFile, 0), 1, 1, false, true)
#define SCAN_STR(name, w, l, v, s) FN(name) { return sc_str(c, P(void, 0), SIZE_MAX, P(void, 1), va(c, 2 + l, v), w, s); }
SCAN_STR(sscanf, false, 0, false, false) SCAN_STR(sscanf_s, false, 0, false, true) SCAN_STR(vsscanf, false, 0, true, false) SCAN_STR(_sscanf_l, false, 1, false, false) SCAN_STR(_sscanf_s_l, false, 1, false, true)
SCAN_STR(swscanf, true, 0, false, false) SCAN_STR(swscanf_s, true, 0, false, true) SCAN_STR(_swscanf_l, true, 1, false, false) SCAN_STR(_swscanf_s_l, true, 1, false, true)
FN(_snscanf) { return sc_str(c, P(void, 0), arg(c, 1), P(void, 2), arg_list(c, 3), false, false); }
FN(_snwscanf) { return sc_str(c, P(void, 0), arg(c, 1), P(void, 2), arg_list(c, 3), true, false); }
FN(_snscanf_s) { return sc_str(c, P(void, 0), arg(c, 1), P(void, 2), arg_list(c, 3), false, true); }
FN(_snwscanf_s) { return sc_str(c, P(void, 0), arg(c, 1), P(void, 2), arg_list(c, 3), true, true); }
FN(_snscanf_l) { return sc_str(c, P(void, 0), arg(c, 1), P(void, 2), arg_list(c, 4), false, false); }
FN(_snwscanf_l) { return sc_str(c, P(void, 0), arg(c, 1), P(void, 2), arg_list(c, 4), true, false); }
FN(_snscanf_s_l) { return sc_str(c, P(void, 0), arg(c, 1), P(void, 2), arg_list(c, 4), false, true); }
FN(_snwscanf_s_l) { return sc_str(c, P(void, 0), arg(c, 1), P(void, 2), arg_list(c, 4), true, true); }
// ucrt: tùy chọn bit 0 là bản _s, bit 1 là %s rộng trong hàm rộng
static u64 u_vsscanf(Cpu *c, bool w) {
    u64 o = arg(c, 0); const void *s = P(void, 1);
    if (!s) { crt_invalid(c, W_EINVAL); return NEG; }
    In in = { .s = s, .lim = arg(c, 2) };
    crt_ucrt = true;
    return do_scan(c, &in, P(void, 3), P(u64, 5), w, o & 1, !(o & 2));
}
FN(__stdio_common_vsscanf) { return u_vsscanf(c, false); }
FN(__stdio_common_vswscanf) { return u_vsscanf(c, true); }
static u64 u_vfscanf(Cpu *c, bool w) {
    u64 o = arg(c, 0); GFile *f = P(GFile, 1);
    if (!file_arg(c, f)) return NEG;
    In in = { .f = f };
    crt_ucrt = true;
    return do_scan(c, &in, P(void, 2), P(u64, 4), w, o & 1, !(o & 2));
}
FN(__stdio_common_vfscanf) { return u_vfscanf(c, false); }
FN(__stdio_common_vfwscanf) { return u_vfscanf(c, true); }

// ======================== conio ========================
static int con_back = -1; // _ungetch
static int con_key(bool echo) {
    if (con_back >= 0) { int k = con_back; con_back = -1; return k; }
    file_flush(OUT);
    struct termios old, raw;
    bool tty = !tcgetattr(0, &old);
    if (tty) { raw = old; raw.c_lflag &= ~(tcflag_t)(ICANON | (echo ? 0 : ECHO)); raw.c_cc[VMIN] = 1; raw.c_cc[VTIME] = 0; tcsetattr(0, TCSANOW, &raw); }
    u8 ch; i64 r = raw_read(&fds[0], &ch, 1);
    if (tty) tcsetattr(0, TCSANOW, &old);
    return r == 1 ? ch == '\n' ? '\r' : ch : -1;
}
FN(_getch) { return (u64)(i64)con_key(false); }
FN(_getche) { return (u64)(i64)con_key(true); }
FN(_ungetch) { if (con_back >= 0) return NEG; return (u64)(i64)(con_back = I32(0)); }
FN(_kbhit) { if (con_back >= 0) return 1; struct pollfd p = { 0, POLLIN, 0 }; return poll(&p, 1, 0) > 0 && (p.revents & POLLIN); }
FN(_putch) { char ch = (char)arg(c, 0); file_flush(OUT); raw_write(&fds[1], &ch, 1); return (u8)ch; }
FN(_putwch) { u16 ch = (u16)arg(c, 0); char b[8]; size_t n = crt_narrow(&ch, 1, b, sizeof b, false); file_flush(OUT); raw_write(&fds[1], b, n); return ch; }
FN(_cputws) { const u16 *s = P(u16, 0); lockf_(OUT); bool ok = file_putws(OUT, s, wlen(s)); file_flush(OUT); unlockf_(OUT); return ok ? 0 : NEG; }
FN(_cputs) { const char *s = P(char, 0); file_flush(OUT); raw_write(&fds[1], s, strlen(s)); return 0; }
static u64 con_print(Cpu *c, const void *fmt, const u64 *ap, u32 opt, bool w) { u64 r = pr_file(c, OUT, fmt, ap, opt, w); file_flush(OUT); return r; }
#define CON_PRINT(name, w, l, v) FN(name) { return con_print(c, P(void, 0), va(c, 1 + l, v), OPT_OLD, w); }
CON_PRINT(_cprintf, false, 0, false) CON_PRINT(_cwprintf, true, 0, false) CON_PRINT(_vcprintf, false, 0, true) CON_PRINT(_vcwprintf, true, 0, true)
CON_PRINT(_cprintf_l, false, 1, false) CON_PRINT(_cwprintf_l, true, 1, false) CON_PRINT(_vcprintf_l, false, 1, true) CON_PRINT(_vcwprintf_l, true, 1, true)
FN(__conio_common_vcprintf) { return con_print(c, P(void, 1), P(u64, 3), uopt(arg(c, 0)), false); }
FN(__conio_common_vcwprintf) { return con_print(c, P(void, 1), P(u64, 3), uopt(arg(c, 0)), true); }
int crt_pause_key(void) { return con_key(false); }
SCAN_FILE(_cscanf, false, IN, 0, 0, false, false) SCAN_FILE(_cwscanf, true, IN, 0, 0, false, false) SCAN_FILE(_cscanf_s, false, IN, 0, 0, false, true) SCAN_FILE(_cwscanf_s, true, IN, 0, 0, false, true)
SCAN_FILE(_cscanf_l, false, IN, 0, 1, false, false) SCAN_FILE(_cwscanf_l, true, IN, 0, 1, false, false) SCAN_FILE(_cscanf_s_l, false, IN, 0, 1, false, true) SCAN_FILE(_cwscanf_s_l, true, IN, 0, 1, false, true)
static u64 u_vcscanf(Cpu *c, bool w) { u64 o = arg(c, 0); In in = { .f = IN }; crt_ucrt = true; return do_scan(c, &in, P(void, 1), P(u64, 3), w, o & 1, !(o & 2)); }
FN(__conio_common_vcscanf) { return u_vcscanf(c, false); }
FN(__conio_common_vcwscanf) { return u_vcscanf(c, true); }
// Đọc một dòng ở console, bỏ ký tự xuống dòng. Trả về số ký tự, -1 nếu hết đầu vào.
static i64 con_line(void *out, size_t cap, bool w) {
    size_t n = 0; int ch;
    lockf_(IN);
    while ((ch = w ? file_getwc(IN) : file_getc(IN)) >= 0 && ch != '\n') if (n + 1 < cap) put_at(out, n++, w, (u32)ch);
    unlockf_(IN);
    if (cap) put_at(out, n, w, 0);
    return ch < 0 && !n ? -1 : (i64)n;
}
static u64 cgets_old(Cpu *c, bool w) { // ô đầu là chỗ chứa, ô thứ hai nhận độ dài, chữ bắt đầu từ ô thứ ba
    void *b = P(void, 0);
    if (!b || !at(b, 0, w)) { crt_invalid(c, W_EINVAL); return 0; }
    u8 *text = (u8 *)b + (w ? 4 : 2);
    i64 n = con_line(text, at(b, 0, w), w);
    put_at(b, 1, w, n < 0 ? 0 : (u32)n);
    return n < 0 ? 0 : (u64)text;
}
FN(_cgets) { return cgets_old(c, false); }
FN(_cgetws) { return cgets_old(c, true); }
static u64 cgets_new(Cpu *c, bool w) { // (đích, cỡ, *số đã đọc)
    size_t *got = P(size_t, 2); if (got) *got = 0;
    if (!arg(c, 0) || !arg(c, 1) || !got) { crt_invalid(c, W_EINVAL); return W_EINVAL; }
    i64 n = con_line(P(void, 0), arg(c, 1), w);
    if (n < 0) return (u64)ERR;
    *got = (size_t)n;
    return 0;
}
FN(_cgets_s) { return cgets_new(c, false); }
FN(_cgetws_s) { return cgets_new(c, true); }

// ---- _popen: chạy chương trình con, một đầu ống là FILE ----
u64 crt_run_line(Cpu *c, const char *line, const u64 *std); // nt_crt.c
static struct { GFile *f; u64 process; } kids[64];
static u64 popen_api(Cpu *c, bool w) {
    char mode[8] = "", *line; int fd[2]; bool rd;
    if (!arg(c, 0) || !arg(c, 1)) { crt_invalid(c, W_EINVAL); return 0; }
    if (w) { size_t n = w2a(P(u16, 0), -1, NULL, 0) + 1; line = malloc(n); w2a(P(u16, 0), -1, line, n); w2a(P(u16, 1), -1, mode, sizeof mode); } else { line = strdup(P(char, 0)); copy_str(mode, sizeof mode, P(char, 1)); }
    const char *m = mode + strspn(mode, " ");
    rd = *m == 'r';
    if ((!rd && *m != 'w') || pipe2(fd, O_CLOEXEC)) { free(line); ERR = W_EINVAL; return 0; }
    // rd: mình đọc fd[0], con ghi fd[1]
    u64 child = handle_from_fd(fd[rd], rd ? 0x40000000 : 0x80000000, true), std[3], r = 0;
    for (int k = 0; k < 3; k++) std[k] = std_handle(k);
    std[rd] = child;
    u64 p = crt_run_line(c, line, std);
    free(line);
    handle_close(child);
    if (!p) { close(fd[!rd]); return 0; }
    int slot = fd_add((Fd){ .host = fd[!rd], .text = strchr(m, 'b') ? false : strchr(m, 't') ? true : crt_fmode != 0x8000 });
    GFile *f = slot < 0 ? NULL : file_new();
    if (!f) { if (slot >= 0) fd_close(slot); else close(fd[!rd]); return 0; }
    f->file = slot; f->flag = rd ? F_READ : F_WRITE;
    pthread_mutex_lock(&file_mu);
    for (size_t k = 0; k < sizeof kids / sizeof *kids; k++) if (!kids[k].f) { kids[k].f = f; kids[k].process = p; r = (u64)f; break; }
    pthread_mutex_unlock(&file_mu);
    if (!r) { file_close(f, false); ERR = 24; }
    return r;
}
FN(_popen) { return popen_api(c, false); }
FN(_wpopen) { return popen_api(c, true); }
u64 crt_wait_child(Cpu *c, u64 process); // nt_crt.c
FN(_pclose) {
    GFile *f = P(GFile, 0); u64 p = 0;
    pthread_mutex_lock(&file_mu);
    for (size_t k = 0; k < sizeof kids / sizeof *kids; k++) if (f && kids[k].f == f) { p = kids[k].process; kids[k].f = NULL; break; }
    pthread_mutex_unlock(&file_mu);
    if (!p) { crt_invalid(c, W_EINVAL); return NEG; }
    lockf_(f); file_close(f, false);
    return crt_wait_child(c, p);
}

// ======================== tệp và thư mục ========================
#define HOST(var, i, w, bad) char var[PMAX]; if (!host_arg(c, P(void, i), w, var)) return bad
static u64 ok_or_err(int r) { if (r < 0) { crt_fail(); return NEG; } return 0; }
static u64 unlink_api(Cpu *c, bool w) { HOST(h, 0, w, NEG); int r = host_unlink(h); if (r < 0 && errno == EISDIR) errno = EACCES; return ok_or_err(r); }
FN(remove) { return unlink_api(c, false); }
FN(_wremove) { return unlink_api(c, true); }
static u64 rename_api(Cpu *c, bool w) {
    char wb[PMAX];
    HOST(a, 0, w, NEG);
    HOST(b, 1, w, NEG);
    struct stat x, y;
    if (stat(a, &x) < 0) { crt_fail(); return NEG; }
    if (!lstat(b, &y)) {
        if (x.st_ino != y.st_ino || x.st_dev != y.st_dev) { ERR = W_EEXIST; return NEG; }
        // Chỉ đổi hoa thường: dựng lại tên cuối theo đúng chữ chương trình đưa
        if (!win_arg(c, P(void, 1), w, wb)) return NEG;
        const char *last = wb;
        for (const char *p = wb; *p; p++) if (*p == '\\' || *p == '/' || *p == ':') last = p + 1;
        char *slash = strrchr(b, '/');
        if (slash && strlen(slash + 1) == strlen(last)) strcpy(slash + 1, last);
    }
    if (host_device(a) || host_device(b)) return ok_or_err(-1);
    return ok_or_err(rename(a, b));
}
FN(rename) { return rename_api(c, false); }
FN(_wrename) { return rename_api(c, true); }
static u64 mkdir_api(Cpu *c, bool w) { HOST(h, 0, w, NEG); return ok_or_err(mkdir(h, 0777)); }
FN(_mkdir) { return mkdir_api(c, false); }
FN(_wmkdir) { return mkdir_api(c, true); }
static u64 rmdir_api(Cpu *c, bool w) { HOST(h, 0, w, NEG); return ok_or_err(rmdir(h)); }
FN(_rmdir) { return rmdir_api(c, false); }
FN(_wrmdir) { return rmdir_api(c, true); }
static u64 access_api(Cpu *c, bool w) {
    int m = I32(1);
    HOST(h, 0, w, NEG);
    struct stat st;
    if (stat(h, &st) < 0) { crt_fail(); return NEG; }
    if ((m & 2) && !S_ISDIR(st.st_mode) && (!(st.st_mode & 0222) || access(h, W_OK))) { ERR = W_EACCES; return NEG; }
    return 0;
}
FN(_access) { return access_api(c, false); }
FN(_waccess) { return access_api(c, true); }
FN(_access_s) { return access_api(c, false) ? (u64)ERR : 0; }
FN(_waccess_s) { return access_api(c, true) ? (u64)ERR : 0; }
static u64 chmod_api(Cpu *c, bool w) {
    int m = I32(1);
    HOST(h, 0, w, NEG);
    struct stat st;
    if (stat(h, &st) < 0) { crt_fail(); return NEG; }
    if (host_device(h)) return 0;
    return ok_or_err(chmod(h, m & 0x80 ? st.st_mode | 0200 : st.st_mode & ~(mode_t)0222));
}
FN(_chmod) { return chmod_api(c, false); }
FN(_wchmod) { return chmod_api(c, true); }

// ---- _stat ----
enum { S64, S64I32, S32, S32I64 }; // cỡ của thời gian và của độ dài
static void put_stat(u8 *o, int kind, const struct stat *st, int dev, const char *name) {
    u16 m = S_ISDIR(st->st_mode) ? 0x4000 : S_ISCHR(st->st_mode) ? 0x2000 : S_ISFIFO(st->st_mode) || S_ISSOCK(st->st_mode) ? 0x1000 : 0x8000;
    u16 p = 0x100 | (st->st_mode & 0222 || S_ISDIR(st->st_mode) ? 0x80 : 0);
    const char *ext = name ? strrchr(name, '.') : NULL;
    if (S_ISDIR(st->st_mode) || (ext && (ieq(ext, ".exe") || ieq(ext, ".com") || ieq(ext, ".bat") || ieq(ext, ".cmd")))) p |= 0x40;
    m |= p | p >> 3 | p >> 6;
    memset(o, 0, kind == S64 ? 56 : kind == S64I32 ? 48 : kind == S32 ? 36 : 48);
    *(u32 *)o = *(u32 *)(o + 16) = (u32)dev;
    *(u16 *)(o + 6) = m;
    *(i16 *)(o + 8) = (i16)MIN(st->st_nlink, 32767u);
    i64 t[3] = { st->st_atim.tv_sec, st->st_mtim.tv_sec, st->st_ctim.tv_sec }, size = S_ISDIR(st->st_mode) ? 0 : st->st_size;
    if (t[2] > t[1]) t[2] = t[1]; // máy không giữ giờ tạo tệp; lấy giờ sửa cho khỏi vô lý
    if (kind == S64 || kind == S32I64) *(i64 *)(o + 24) = size; else *(u32 *)(o + 20) = (u32)size;
    for (int i = 0; i < 3; i++) switch (kind) {
        case S64: *(i64 *)(o + 32 + 8 * i) = t[i]; break;
        case S64I32: *(i64 *)(o + 24 + 8 * i) = t[i]; break;
        case S32: *(i32 *)(o + 24 + 4 * i) = (i32)t[i]; break;
        default: *(i32 *)(o + 32 + 4 * i) = (i32)t[i]; break;
        }
}
static u64 stat_api(Cpu *c, int kind, bool w) {
    u8 *o = P(u8, 1);
    char u[PMAX];
    if (!o || !win_arg(c, P(void, 0), w, u)) { crt_invalid(c, W_EINVAL); return NEG; }
    if (strpbrk(u, "*?")) { ERR = W_ENOENT; return NEG; }
    HOST(h, 0, w, NEG);
    struct stat st;
    if (stat(h, &st) < 0) { crt_fail(); return NEG; }
    size_t n = strlen(u);
    if (n > 1 && (u[n - 1] == '\\' || u[n - 1] == '/') && !S_ISDIR(st.st_mode)) { ERR = W_ENOENT; return NEG; }
    put_stat(o, kind, &st, u[0] && u[1] == ':' ? (u[0] | 32) - 'a' : 2, u);
    return 0;
}
static u64 fstat_api(Cpu *c, int kind) {
    Fd *d = fd_get(I32(0)); u8 *o = P(u8, 1);
    if (!d) return NEG;
    struct stat st = { 0 };
    if (d->host < 0) { st.st_mode = S_IFREG | 0666; st.st_nlink = 1; st.st_size = fd_size(d); }
    else if (fstat(d->host, &st) < 0) { crt_fail(); return NEG; }
    put_stat(o, kind, &st, S_ISREG(st.st_mode) ? 0 : I32(0), NULL);
    return 0;
}
FN(_stat64) { return stat_api(c, S64, false); }
FN(_stat64i32) { return stat_api(c, S64I32, false); }
FN(_stat32) { return stat_api(c, S32, false); }
FN(_stat32i64) { return stat_api(c, S32I64, false); }
FN(_wstat64) { return stat_api(c, S64, true); }
FN(_wstat64i32) { return stat_api(c, S64I32, true); }
FN(_wstat32) { return stat_api(c, S32, true); }
FN(_wstat32i64) { return stat_api(c, S32I64, true); }
FN(_fstat64) { return fstat_api(c, S64); }
FN(_fstat64i32) { return fstat_api(c, S64I32); }
FN(_fstat32) { return fstat_api(c, S32); }
FN(_fstat32i64) { return fstat_api(c, S32I64); }

static void read_times(const void *p, bool t64, struct timespec t[2]) {
    if (!p) { t[0].tv_nsec = t[1].tv_nsec = UTIME_NOW; t[0].tv_sec = t[1].tv_sec = 0; return; }
    for (int i = 0; i < 2; i++) { t[i].tv_sec = t64 ? ((const i64 *)p)[i] : ((const i32 *)p)[i]; t[i].tv_nsec = 0; }
}
static u64 utime_api(Cpu *c, bool w, bool t64) { struct timespec t[2]; read_times(P(void, 1), t64, t); HOST(h, 0, w, NEG); return ok_or_err(utimensat(AT_FDCWD, h, t, 0)); }
FN(_utime64) { return utime_api(c, false, true); }
FN(_utime32) { return utime_api(c, false, false); }
FN(_wutime64) { return utime_api(c, true, true); }
FN(_wutime32) { return utime_api(c, true, false); }
static u64 futime_api(Cpu *c, bool t64) { Fd *d = fd_get(I32(0)); struct timespec t[2]; if (!d) return NEG; read_times(P(void, 1), t64, t); return ok_or_err(futimens(d->host, t)); }
FN(_futime64) { return futime_api(c, true); }
FN(_futime32) { return futime_api(c, false); }

// ---- _findfirst ----
typedef struct { u32 magic; char dir[PMAX]; char pat[512]; DIR *d; bool one; } Find;
static bool wild(const char *p, const char *s) { // * và ?, không phân biệt hoa thường
    for (; *p; p++, s++) {
        if (*p == '*') {
            while (*p == '*') p++;
            if (!*p) return true;
            for (; ; s++) { if (wild(p, s)) return true; if (!*s) return false; }
        }
        if (!*s) return !strcmp(p, ".*") || !strcmp(p, "."); // "tên.*" khớp cả tên không đuôi
        if (*p == '?') { while ((s[1] & 0xc0) == 0x80) s++; continue; }
        if (*p != *s && ((u8)*p >= 128 || (u8)*s >= 128 || (*p | 32) != (*s | 32) || (*p | 32) < 'a' || (*p | 32) > 'z')) return false;
    }
    return !*s;
}
static void put_find(u8 *o, int kind, bool w, const char *name, const struct stat *st) {
    u32 attr = S_ISDIR(st->st_mode) ? 0x10 : 0x20;
    if (!(st->st_mode & 0222)) attr |= 1;
    if (name[0] == '.' && strcmp(name, ".") && strcmp(name, "..")) attr |= 2;
    i64 t[3] = { MIN(st->st_ctim.tv_sec, st->st_mtim.tv_sec), st->st_atim.tv_sec, st->st_mtim.tv_sec }, size = S_ISDIR(st->st_mode) ? 0 : st->st_size;
    size_t at_;
    *(u32 *)o = attr;
    if (kind == S64 || kind == S64I32) for (int i = 0; i < 3; i++) *(i64 *)(o + 8 + 8 * i) = t[i];
    else for (int i = 0; i < 3; i++) *(i32 *)(o + 4 + 4 * i) = (i32)t[i];
    switch (kind) {
    case S64: *(i64 *)(o + 32) = size; at_ = 40; break;
    case S64I32: *(u32 *)(o + 32) = (u32)size; at_ = 36; break;
    case S32: *(u32 *)(o + 16) = (u32)size; at_ = 20; break;
    default: *(i64 *)(o + 16) = size; at_ = 24; break;
    }
    if (w) a2w(name, -1, (u16 *)(o + at_), 260); else copy_str((char *)o + at_, 260, name);
}
static bool find_step(Find *f, u8 *o, int kind, bool w) {
    char p[PMAX + 300]; struct dirent *e; struct stat st;
    if (f->d) while ((e = readdir(f->d))) {
        if (!wild(f->pat, e->d_name)) continue;
        snprintf(p, sizeof p, "%s/%s", f->dir, e->d_name);
        if (stat(p, &st) < 0 && lstat(p, &st) < 0) continue;
        put_find(o, kind, w, e->d_name, &st);
        return true;
    }
    ERR = W_ENOENT;
    set_err(&self->cpu, 18); // ERROR_NO_MORE_FILES: opendir của mingw dựa vào mã này để biết là hết chứ không phải lỗi
    return false;
}
static u64 find_first(Cpu *c, int kind, bool w) {
    char u[PMAX], h[PMAX] = "";
    u8 *o = P(u8, 1);
    if (!o || !win_arg(c, P(void, 0), w, u)) { crt_invalid(c, W_EINVAL); return NEG; }
    char *last = u;
    for (char *p = u; *p; p++) if (*p == '\\' || *p == '/' || *p == ':') last = p + 1;
    if (!*last) { ERR = W_ENOENT; return NEG; }
    Find *f = calloc(1, sizeof *f);
    f->magic = 0x444e4946;
    struct stat st;
    if (!strpbrk(last, "*?")) {
        path_host(u, h, sizeof h);
        if (h[0] && !stat(h, &st)) {
            const char *b = strrchr(h, '/');
            put_find(o, kind, w, b && b[1] ? b + 1 : last, &st);
            return (u64)f;
        }
        free(f);
        ERR = W_ENOENT; set_err(c, 2);
        return NEG;
    }
    copy_str(f->pat, sizeof f->pat, !strcmp(last, "*.*") ? "*" : last);
    *last = 0;
    path_host(u[0] ? u : ".", h, sizeof h);
    copy_str(f->dir, sizeof f->dir, h[0] ? h : ".");
    f->d = opendir(f->dir);
    if (!f->d || !find_step(f, o, kind, w)) {
        set_err(c, f->d ? 2 : 3);
        if (f->d) closedir(f->d);
        free(f);
        ERR = W_ENOENT;
        return NEG;
    }
    return (u64)f;
}
static u64 find_next(Cpu *c, int kind, bool w) {
    Find *f = P(Find, 0);
    if (!f || f == (void *)NEG || f->magic != 0x444e4946) { crt_invalid(c, W_EINVAL); return NEG; }
    return find_step(f, P(u8, 1), kind, w) ? 0 : NEG;
}
FN(_findfirst64) { return find_first(c, S64, false); }
FN(_findfirst64i32) { return find_first(c, S64I32, false); }
FN(_findfirst32) { return find_first(c, S32, false); }
FN(_findfirst32i64) { return find_first(c, S32I64, false); }
FN(_findnext64) { return find_next(c, S64, false); }
FN(_findnext64i32) { return find_next(c, S64I32, false); }
FN(_findnext32) { return find_next(c, S32, false); }
FN(_findnext32i64) { return find_next(c, S32I64, false); }
FN(_wfindfirst64) { return find_first(c, S64, true); }
FN(_wfindfirst64i32) { return find_first(c, S64I32, true); }
FN(_wfindfirst32) { return find_first(c, S32, true); }
FN(_wfindfirst32i64) { return find_first(c, S32I64, true); }
FN(_wfindnext64) { return find_next(c, S64, true); }
FN(_wfindnext64i32) { return find_next(c, S64I32, true); }
FN(_wfindnext32) { return find_next(c, S32, true); }
FN(_wfindnext32i64) { return find_next(c, S32I64, true); }
FN(_findclose) {
    Find *f = P(Find, 0);
    if (!f || f == (void *)NEG || f->magic != 0x444e4946) { crt_invalid(c, W_EINVAL); return NEG; }
    f->magic = 0;
    if (f->d) closedir(f->d);
    free(f);
    return 0;
}

// ---- thư mục hiện tại: hỏi kernel32 để hai bên luôn khớp nhau ----
static u64 chdir_api(Cpu *c, bool w) {
    char u[PMAX]; u16 b[PMAX];
    if (!win_arg(c, P(void, 0), w, u)) return NEG;
    a2w(u, -1, b, PMAX);
    if (K32("SetCurrentDirectoryW", (u64)b)) return 0;
    crt_fail_win(get_err(c));
    return NEG;
}
FN(_chdir) { return chdir_api(c, false); }
FN(_wchdir) { return chdir_api(c, true); }
static u64 give(Cpu *c, void *buf, i64 cap, const u16 *s, bool w) { // trả chuỗi vào buf của chương trình, hoặc cấp mới
    size_t n = w ? wlen(s) : w2a(s, -1, NULL, 0);
    if (!buf) { size_t k = cap > (i64)n ? (size_t)cap : n + 1; buf = malloc(k * (w ? 2 : 1)); }
    else if (cap <= (i64)n) { (void)c; ERR = W_ERANGE; return 0; }
    if (w) memcpy(buf, s, (n + 1) * 2); else w2a(s, -1, buf, n + 1);
    return (u64)buf;
}
static u64 getcwd_api(Cpu *c, void *buf, i64 cap, bool w) {
    u16 b[PMAX] = { 0 };
    K32("GetCurrentDirectoryW", PMAX, (u64)b);
    return give(c, buf, cap, b, w);
}
FN(_getcwd) { return getcwd_api(c, P(void, 0), I32(1), false); }
FN(_wgetcwd) { return getcwd_api(c, P(void, 0), I32(1), true); }
FN(_getdcwd) { return getcwd_api(c, P(void, 1), I32(2), false); }
FN(_wgetdcwd) { return getcwd_api(c, P(void, 1), I32(2), true); }
FN(_getdrive) { u16 b[PMAX] = { 0 }; K32("GetCurrentDirectoryW", PMAX, (u64)b); return b[0] && b[1] == ':' ? (b[0] | 32u) - 'a' + 1 : 3; }
FN(_chdrive) { u16 b[4] = { (u16)('A' + I32(0) - 1), ':', 0 }; return K32("SetCurrentDirectoryW", (u64)b) ? 0 : NEG; }
static u64 fullpath_api(Cpu *c, bool w) {
    void *buf = P(void, 0); i64 cap = (i64)arg(c, 2); const void *s = P(void, 1);
    char u[PMAX]; u16 a[PMAX], b[PMAX] = { 0 };
    if (!s || !at(s, 0, w)) return getcwd_api(c, buf, cap, w);
    win_arg(c, s, w, u);
    a2w(u, -1, a, PMAX);
    if (!K32("GetFullPathNameW", (u64)a, PMAX, (u64)b, 0)) { crt_fail_win(get_err(c)); return 0; }
    return give(c, buf, cap, b, w);
}
FN(_fullpath) { return fullpath_api(c, false); }
FN(_wfullpath) { return fullpath_api(c, true); }
