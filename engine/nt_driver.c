// Bên gọi của driver .sys: handle thiết bị của chương trình nối sang tiến trình máy chủ (nt_driver_may.c).
// Máy chủ chết thì socket đứt: mọi yêu cầu đang chờ xong ngay với STATUS_DEVICE_REMOVED, không ai chờ mãi.
#define _GNU_SOURCE
#include "nt_driver.h"
#include "toi_uu.h"
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/uio.h>
#include <time.h>
#include <unistd.h>
#ifndef F_OFD_GETLK
#define F_OFD_GETLK 36
#endif

enum { GONE = 0xC00002B6u, DENIED = 0xC0000022u };
void event_set(Obj *o); void event_reset(Obj *o); // nt_thread.c

void drv_key(const char *name, char *out, size_t cap) {
    static const char *const same[] = { "\\??\\Global\\", "\\DosDevices\\Global\\", "\\GLOBAL??\\", "\\DosDevices\\", "\\\\.\\", "\\\\?\\" };
    const char *head = "";
    for (size_t i = 0; i < sizeof same / sizeof *same; i++) if (!strncasecmp(name, same[i], strlen(same[i]))) { head = "\\??\\"; name += strlen(same[i]); break; }
    if (*head && !strncasecmp(name, "GLOBALROOT\\", 11)) { head = ""; name += 10; }
    snprintf(out, cap, "%s%s", head, name);
    for (char *p = out; *p; p++) if (*p >= 'A' && *p <= 'Z') *p |= 32;
}
bool io_all(int fd, void *p, size_t n, bool wr) {
    for (u8 *b = p; n;) {
        ssize_t k = wr ? send(fd, b, n, MSG_NOSIGNAL) : recv(fd, b, n, 0);
        if (k < 0 && errno == EINTR) continue;
        if (k <= 0) return false;
        b += k; n -= (size_t)k;
    }
    return true;
}
static i64 mono_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (i64)t.tv_sec * 1000 + t.tv_nsec / 1000000; }

typedef struct Wait {
    struct Wait *next; u32 id, status, nout; int step, refs; bool sync; // step: 0 đang gửi, 1 driver đã treo, 2 xong
    u64 info; u8 *out; DevIo q; bool pending;
} Wait;
typedef struct Hold { struct Hold *next; u64 h; Obj *o; } Hold;
typedef struct { pthread_mutex_t mu, tx; pthread_cond_t cv; pthread_t reader; int fd; u32 id; bool dead, closing; Wait *w; Hold *held; File *f; } Conn;

static bool conn_send(Conn *k, DrvReq r, const void *in, const void *out) {
    // conn_call đã đăng ký Wait. Không cấp phát bản sao cả gói ở đây:
    // nếu thiếu bộ nhớ trước khi gửi, luồng đọc sẽ không bao giờ nhận được trả lời.
    r.magic = DRV_MAGIC;
    struct iovec vec[3] = {{ &r, sizeof r }};
    struct msghdr msg = { .msg_iov = vec, .msg_iovlen = 1 };
    if (r.nin) vec[msg.msg_iovlen++] = (struct iovec){ (void *)in, r.nin };
    if ((r.flags & DRV_OUT) && r.nout) vec[msg.msg_iovlen++] = (struct iovec){ (void *)out, r.nout };
    pthread_mutex_lock(&k->tx);
    while (msg.msg_iovlen) {
        ssize_t sent = sendmsg(k->fd, &msg, MSG_NOSIGNAL);
        if (sent < 0 && errno == EINTR) continue;
        if (sent <= 0) break;
        size_t n = (size_t)sent;
        while (msg.msg_iovlen && n >= msg.msg_iov->iov_len) {
            n -= msg.msg_iov->iov_len;
            msg.msg_iov++;
            msg.msg_iovlen--;
        }
        if (n) {
            msg.msg_iov->iov_base = (u8 *)msg.msg_iov->iov_base + n;
            msg.msg_iov->iov_len -= n;
        }
    }
    bool ok = !msg.msg_iovlen;
    if (!ok) shutdown(k->fd, SHUT_RDWR); // gói dở dang: dừng trước khi luồng khác ghi tiếp
    pthread_mutex_unlock(&k->tx);
    return ok;
}
static void wait_put(Wait *w) { if (!--w->refs) { if (w->pending) obj_put(w->q.thread); free(w); } } // đang giữ mu
static void conn_done(Conn *k, Wait *w, u32 st, u64 info) { // đang giữ mu; w đã rời danh sách
    w->status = st; w->info = info; w->step = 2;
    if (w->pending) { DevIo q = w->q; pthread_mutex_unlock(&k->mu); dev_finish(k->f, &q, st, info); pthread_mutex_lock(&k->mu); }
    pthread_cond_broadcast(&k->cv);
    wait_put(w);
}
static void conn_event(Conn *k, const DrvRes *r) { // driver dùng event của chương trình: luôn do chính chương trình bật
    if (r->kind == DRV_HOLD) {
        Obj *o = handle_get(r->info, OBJ_EVENT); Hold *h = o ? malloc(sizeof *h) : NULL;
        if (h) { *h = (Hold){ k->held, r->id, o }; k->held = h; } else obj_put(o);
        conn_send(k, (DrvReq){ .major = DRV_HELD, .code = r->id, .nout = h != NULL }, NULL, NULL);
        return;
    }
    for (Hold **p = &k->held, *h; (h = *p); p = &h->next) if (h->h == r->id) {
        if (r->kind == DRV_SET) event_set(h->o); else if (r->kind == DRV_RESET) event_reset(h->o); else { *p = h->next; obj_put(h->o); free(h); }
        return;
    }
}
static bool take(int fd, u8 *out, u32 n, bool *bad) { // địa chỉ của chương trình có thể đã hỏng: vẫn phải đọc hết phần của tin này
    u8 trash[4096];
    while (n) {
        ssize_t k = *bad ? recv(fd, trash, n < sizeof trash ? n : sizeof trash, 0) : recv(fd, out, n, 0);
        if (k < 0 && errno == EINTR) continue;
        if (k < 0 && errno == EFAULT && !*bad) { *bad = true; continue; }
        if (k <= 0) return false;
        if (!*bad) out += k;
        n -= (u32)k;
    }
    return true;
}
static void *conn_reader(void *arg) {
    Conn *k = arg; DrvRes r;
    while (io_all(k->fd, &r, sizeof r, false)) {
        if (r.kind) { conn_event(k, &r); continue; }
        pthread_mutex_lock(&k->mu);
        Wait **p = &k->w, *w; while ((w = *p) && w->id != r.id) p = &w->next;
        pthread_mutex_unlock(&k->mu); // chỉ luồng này gỡ w khỏi danh sách
        bool bad = !w || r.n > w->nout;
        if (!take(k->fd, w ? w->out : NULL, r.n, &bad)) break;
        if (!w) continue;
        pthread_mutex_lock(&k->mu);
        if (r.status == 0x103) { w->step = 1; w->pending = !w->sync; pthread_cond_broadcast(&k->cv); }
        else { for (p = &k->w; *p != w; p = &(*p)->next) {} *p = w->next; conn_done(k, w, r.n && bad ? 0xC0000005u : r.status, r.info); }
        pthread_mutex_unlock(&k->mu);
    }
    pthread_mutex_lock(&k->mu); k->dead = true;
    for (Wait *w; (w = k->w);) { k->w = w->next; conn_done(k, w, k->closing ? 0xC0000120u : GONE, 0); }
    pthread_cond_broadcast(&k->cv); pthread_mutex_unlock(&k->mu);
    for (Hold *h; (h = k->held);) { k->held = h->next; obj_put(h->o); free(h); }
    return NULL;
}
static bool wait_until(Conn *k, i64 end) { // đang giữ mu. end < 0: chỉ dừng khi có tin. false: hết giờ
    if (end < 0) { pthread_cond_wait(&k->cv, &k->mu); return true; }
    struct timespec t = { end / 1000, end % 1000 * 1000000 };
    return pthread_cond_timedwait(&k->cv, &k->mu, &t) != ETIMEDOUT;
}
extern struct Mod32 *wow_modules;
static u32 conn_call(Conn *k, DrvReq r, const void *in, void *out, u64 *info, const DevIo *q, i64 end) {
    Wait *w = calloc(1, sizeof *w); if (!w) return 0xC000009Au;
    w->refs = 2; w->out = out; w->nout = r.nout; w->sync = !q;
    if (q) w->q = *q; // Chỉ nhận tham chiếu thread của bên gọi khi trả PENDING.
    r.pid = (u32)getpid(); r.tid = self ? self->id : 0; r.flags |= wow_modules ? DRV_WOW : 0;
    pthread_mutex_lock(&k->mu);
    if (k->dead) { w->refs = 1; wait_put(w); pthread_mutex_unlock(&k->mu); return GONE; }
    r.id = w->id = ++k->id; w->next = k->w; k->w = w;
    pthread_mutex_unlock(&k->mu);
    conn_send(k, r, in, out);
    pthread_mutex_lock(&k->mu);
    bool late = false;
    while (q ? !w->step : w->step != 2) if (!wait_until(k, end)) { late = true; end = -1; shutdown(k->fd, SHUT_RDWR); } // luồng đọc sẽ dọn
    // Sau PENDING chỉ luồng đọc báo xong, kể cả khi đã nhận kết quả trước lúc lấy lại mu.
    u32 st = late ? 0xC00000B5u : w->pending ? 0x103 : w->status;
    *info = w->pending ? 0 : w->info;
    wait_put(w); pthread_mutex_unlock(&k->mu);
    return st;
}
static bool page_ok(const u8 *p) {
    u8 b; struct iovec a = { &b, 1 }, z = { (void *)p, 1 };
    if (process_vm_readv(getpid(), &a, 1, &z, 1, 0) == 1) return true;
    if (errno == EFAULT) return false;
    static int fd[2] = { -1, -1 }; static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER; // nhân không cho dùng (qemu, vài bản Android): cho nhân chép qua ống
    pthread_mutex_lock(&mu);
    if (fd[0] < 0 && pipe2(fd, O_CLOEXEC | O_NONBLOCK)) fd[0] = -1;
    bool ok = fd[0] < 0 || write(fd[1], p, 1) == 1 || errno != EFAULT;
    if (ok && fd[0] >= 0 && read(fd[0], &b, 1) < 0) { }
    pthread_mutex_unlock(&mu); return ok;
}
static bool readable(const void *p, size_t n) { // con trỏ hỏng của chương trình: báo lỗi như Windows chứ không ngã
    const u8 *at = p, *end = at + n;
    if (end < at) return false;
    for (; at < end; at = (const u8 *)(((u64)at | 4095) + 1)) if (!page_ok(at)) return false;
    return true;
}
static u32 drv_io(File *f, int op, u32 code, u64 off, const void *in, u32 nin, void *out, u32 nout, u64 *info, const DevIo *q) {
    static const u8 major[] = { [DEV_READ] = IRP_READ, [DEV_WRITE] = IRP_WRITE, [DEV_IOCTL] = IRP_IOCTL, [DEV_FSCTL] = IRP_FSCTL, [DEV_FLUSH] = IRP_FLUSH };
    bool ctl = op == DEV_IOCTL || op == DEV_FSCTL;
    if (ctl && ((code >> 14 & 1 && !(f->access & 1)) || (code >> 15 & 1 && !(f->access & 2)))) return DENIED; // FILE_READ_ACCESS, FILE_WRITE_ACCESS trong mã
    if ((u64)nin + nout > DRV_MAX) return 0xC000009Au;
    if ((nin && !readable(in, nin)) || (nout && !readable(out, nout))) return 0xC0000005u;
    DrvReq r = { .major = major[op], .code = code, .nin = nin, .nout = nout, .off = off, .flags = ctl && code & 3 ? DRV_OUT : 0 };
    return conn_call(f->dev_data, r, in, out, info, q, -1);
}
static int drv_cancel(File *f, u64 iosb) {
    Conn *k = f->dev_data; u32 ids[256]; int n = 0;
    pthread_mutex_lock(&k->mu);
    for (Wait *w = k->w; w && n < 256; w = w->next) if (!w->sync && (!iosb || w->q.iosb == iosb)) ids[n++] = w->id;
    pthread_mutex_unlock(&k->mu);
    for (int i = 0; i < n; i++) conn_send(k, (DrvReq){ .major = DRV_CANCEL, .code = ids[i] }, NULL, NULL);
    return n;
}
static void conn_free(Conn *k) { shutdown(k->fd, SHUT_RDWR); pthread_join(k->reader, NULL); close(k->fd); pthread_mutex_destroy(&k->mu); pthread_mutex_destroy(&k->tx); pthread_cond_destroy(&k->cv); free(k); }
static void drv_close(File *f) { // máy chủ gửi CLEANUP, hủy phần còn treo, gửi CLOSE rồi đóng socket. Driver lì thì 5 giây là bỏ
    Conn *k = f->dev_data; i64 end = mono_ms() + 5000;
    conn_send(k, (DrvReq){ .major = IRP_CLOSE }, NULL, NULL);
    pthread_mutex_lock(&k->mu); k->closing = true; while (!k->dead && wait_until(k, end)) {} pthread_mutex_unlock(&k->mu);
    conn_free(k);
}
static const DevOps drv_ops = { drv_io, drv_cancel, drv_close };

// Tệp tên trong thư mục chạy ghi pid của máy chủ và bị nó khóa suốt đời; hết khóa là tên đã chết
static u32 owner_of(const char *key) {
    char p[4096], b[16] = ""; if (!run_name(p, sizeof p, key, "@d")) return 0;
    int fd = open(p, O_RDONLY | O_CLOEXEC); if (fd < 0) return 0;
    struct flock l = { .l_type = F_RDLCK, .l_len = 1 };
    bool live = !fcntl(fd, F_OFD_GETLK, &l) && l.l_type != F_UNLCK && read(fd, b, sizeof b - 1) > 0;
    close(fd); if (!live) unlink(p);
    return live ? (u32)atoi(b) : 0;
}
u64 driver_open(const char *name, u32 access, u32 *err) {
    char key[1024], path[4096], pid[24]; u32 host = 0; *err = 0;
    if (!opt_on(OPT_DRIVER)) return 0;
    drv_key(name, key, sizeof key);
    while (!(host = owner_of(key))) { char *s = strrchr(key, '\\'); if (!s || s < key + 5) return 0; *s = 0; } // \\.\Tên\phần sau: phần sau là tên tệp trong thiết bị
    *err = 2; snprintf(pid, sizeof pid, "%u", host); if (!run_name(path, sizeof path, pid, "@s")) return 0;
    int fd = run_sock(path, false); if (fd < 0) return 0;
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &(struct timeval){ 30, 0 }, sizeof(struct timeval));
    Conn *k = calloc(1, sizeof *k); pthread_condattr_t ca; if (!k) { close(fd); *err = 8; return 0; }
    pthread_mutex_init(&k->mu, NULL); pthread_mutex_init(&k->tx, NULL); pthread_condattr_init(&ca); pthread_condattr_setclock(&ca, CLOCK_MONOTONIC); pthread_cond_init(&k->cv, &ca);
    pthread_condattr_destroy(&ca);
    k->fd = fd; pthread_attr_t at; pthread_attr_init(&at); pthread_attr_setstacksize(&at, 256 << 10);
    int rc = pthread_create(&k->reader, &at, conn_reader, k);
    pthread_attr_destroy(&at);
    if (rc) {
        pthread_cond_destroy(&k->cv); pthread_mutex_destroy(&k->tx); pthread_mutex_destroy(&k->mu);
        close(fd); free(k); *err = 8; return 0;
    }
    u64 info;
    u32 st = conn_call(k, (DrvReq){ .major = IRP_CREATE, .nin = (u32)strlen(name), .access = access, .share = 7 }, name, NULL, &info, NULL, mono_ms() + 30000);
    if (st >> 30 == 3 || st >> 30 == 2) { log_api("mở %s: driver trả %08x", name, st); conn_free(k); *err = nt_to_win(st); if (!*err) *err = 31; return 0; }
    Obj *o = dev_obj(&drv_ops, k, access, 2); k->f = (File *)o;
    u64 h = handle_new(o); if (!h) { obj_put(o); *err = 8; return 0; }
    *err = 0; return h;
}
