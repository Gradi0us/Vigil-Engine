// Chuyển màn: game do một trình khởi động mở nằm ở tiến trình con, không có mặt vẽ của Android. Nó ghi khung vào một vùng nhớ dùng chung,
// tiến trình của app đưa khung lên mặt vẽ và gửi thao tác ngược lại. Trình khởi động thoát trước thì app ở lại tới khi game xong.
// Khung đi qua bộ nhớ CPU nên chậm hơn mở thẳng EXE của game.
#include "screen.h"
#include "vigil_android.h"
#include <errno.h>
#include <fcntl.h>
#include <linux/futex.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

enum { MAGIC = 0x4d4e4756, BUFS = 3, KIDS = 16, RING = 256, MAX_W = 3840, MAX_H = 2160 };
typedef struct {
    u32 magic; _Atomic i32 kid[KIDS], owner;                 // owner: tiến trình đang giữ màn hình
    _Atomic u32 seq, reading;                                // seq: khung mới nhất, bao giờ cũng khác 0 khi đã có khung; reading: khay app đang đọc + 1
    struct { i32 w, h; _Atomic u32 seq; } buf[BUFS]; _Atomic u32 newest;
    _Atomic u32 put_at, get_at; ScreenEvent ring[RING];
} Share;
#define BYTES ((size_t)MAX_W * MAX_H * 4)
#define TOTAL (65536 + BYTES * BUFS)                         // chỉ phần đã ghi mới tốn chỗ
static Share *sh; static u8 *pixels(int i) { return (u8 *)sh + 65536 + BYTES * (size_t)i; }
_Static_assert(sizeof(Share) < 65536, "đầu vùng chung quá to");
static void futex_wait(_Atomic u32 *a, u32 v, long ms) { syscall(SYS_futex, a, FUTEX_WAIT, v, &(struct timespec){ ms / 1000, ms % 1000 * 1000000 }, NULL, 0); }
static void futex_wake(_Atomic u32 *a) { syscall(SYS_futex, a, FUTEX_WAKE, 8, NULL, NULL, 0); }
static bool map_share(int fd) {
    void *p = mmap(NULL, TOTAL, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_NORESERVE, fd, 0);
    if (p == MAP_FAILED) return false;
    sh = p; return true;
}
static bool run(void *(*fn)(void *)) {
    pthread_t t; pthread_attr_t a; pthread_attr_init(&a); pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED); pthread_attr_setstacksize(&a, 256 << 10);
    const int r = pthread_create(&t, &a, fn, NULL); pthread_attr_destroy(&a); return r == 0;
}

// ---- tiến trình con ----
static void *kid_events(void *arg) { (void)arg; for (;;) { const u32 v = atomic_load(&sh->put_at); if (v != atomic_load(&sh->get_at)) screen_wake(); futex_wait(&sh->put_at, v, 1000); } return NULL; }
static bool kid_open(int w, int h) { (void)w; (void)h; atomic_store(&sh->get_at, atomic_load(&sh->put_at)); return run(kid_events); }
static void kid_present(const u32 *px, int w, int h, int pitch, u64 frame) {
    (void)frame; if (w <= 0 || h <= 0 || w > MAX_W || h > MAX_H) return;
    const u32 busy = atomic_load(&sh->reading), last = atomic_load(&sh->newest); int i = 0;
    while (i < BUFS - 1 && ((u32)i + 1 == busy || (u32)i + 1 == last)) i++; // ba khay: luôn có một khay không ai đọc và không phải khung mới nhất
    for (int y = 0; y < h; y++) memcpy(pixels(i) + (size_t)y * (size_t)w * 4, (const u8 *)px + (ptrdiff_t)y * pitch, (size_t)w * 4);
    sh->buf[i].w = w; sh->buf[i].h = h;
    atomic_store(&sh->newest, (u32)i + 1); atomic_store(&sh->owner, getpid());
    atomic_fetch_add(&sh->seq, 1); futex_wake(&sh->seq);
}
static bool kid_poll(ScreenEvent *e) {
    const u32 at = atomic_load(&sh->get_at); if (at == atomic_load(&sh->put_at)) return false;
    *e = sh->ring[at % RING]; atomic_store(&sh->get_at, at + 1); return true;
}
pid_t __real_fork(void);
pid_t __wrap_fork(void);                                     // cmake: -Wl,--wrap=fork. Ghi tên con ngay lúc sinh ra: trình khởi động có thể thoát trước khi con kịp chạy
pid_t __wrap_fork(void) {
    const pid_t p = __real_fork(); const int keep = errno;
    if (p > 0 && sh) for (int i = 0; i < KIDS; i++) { i32 was = atomic_load(&sh->kid[i]); if ((!was || (kill(was, 0) && errno == ESRCH)) && atomic_compare_exchange_strong(&sh->kid[i], &was, p)) break; }
    if (p > 0 && ban_on) ban_kid(p);
    errno = keep;
    return p;
}
static const ScreenBackend screen_relay = { kid_open, kid_present, kid_poll };
void relay_join(void);
void relay_join(void) { // run_main.c: vừa mở. Phép thử không có VIGIL_MAN nên không vào đây
    const char *p = getenv("VIGIL_MAN"), *b = getenv("VIGIL_SCREEN_BACKEND");
    if (!p || !*p || (b && !strcmp(b, "headless")) || !map_share(atoi(p))) return;
    if (sh->magic != MAGIC) { munmap(sh, TOTAL); sh = NULL; return; }
    screen_backend = &screen_relay;
}

// ---- tiến trình của app ----
void vigil_relay_frame(const u32 *px, int w, int h);         // screen_android.c
void vigil_relay_end(void);
static _Atomic bool stopping;
static pid_t host;
static bool gone(i32 pid) { // con đã xong mà chưa ai nhận mã thoát thì kill vẫn báo còn sống, nên xem cả trạng thái
    if (kill(pid, 0)) return errno == ESRCH;
    char p[64], b[256]; snprintf(p, sizeof p, "/proc/%d/stat", pid);
    const int fd = open(p, O_RDONLY | O_CLOEXEC); if (fd < 0) return false;
    const ssize_t n = read(fd, b, sizeof b - 1); close(fd); if (n <= 0) return false;
    b[n] = 0; const char *s = strrchr(b, ')'); return s && s[1] && s[2] == 'Z';
}
static bool any_kid(void) { bool y = false; for (int i = 0; i < KIDS; i++) { const i32 p = atomic_load(&sh->kid[i]); if (!p) continue; if (gone(p)) atomic_store(&sh->kid[i], 0); else y = true; } return y; }
static void *host_main(void *arg) {
    (void)arg; u32 seen = 0;
    for (;;) {
        const u32 now = atomic_load(&sh->seq);
        if (now != seen) {
            seen = now; const u32 k = atomic_load(&sh->newest); atomic_store(&sh->reading, k);
            if (k && k <= BUFS && atomic_load(&sh->newest) == k) { const int w = sh->buf[k - 1].w, h = sh->buf[k - 1].h; if (w > 0 && h > 0 && w <= MAX_W && h <= MAX_H) vigil_relay_frame((const u32 *)pixels((int)k - 1), w, h); } else seen--; // con vừa đổi khay: đọc lại
            atomic_store(&sh->reading, 0);
            continue;
        }
        const i32 o = atomic_load(&sh->owner);
        if (o && gone(o)) { atomic_store(&sh->owner, 0); vigil_relay_end(); }
        futex_wait(&sh->seq, now, 500);
    }
    return NULL;
}
void relay_host(void);
void relay_host(void) {
    char n[16]; const int fd = (int)syscall(SYS_memfd_create, "vigil-man", 0); // nằm trong RAM: tệp thật thì mỗi khung lại bị ghi xuống bộ nhớ máy
    const int up = fd < 0 ? -1 : fcntl(fd, F_DUPFD, 200);    // số cao, và không đóng khi exec: con thừa kế đúng số này
    if (fd >= 0) close(fd);
    if (up < 0 || ftruncate(up, (off_t)TOTAL) || !map_share(up)) { fprintf(stderr, "vigil: không mở được phần chuyển màn: %s\n", strerror(errno)); if (up >= 0) close(up); return; }
    snprintf(n, sizeof n, "%d", up);
    sh->magic = MAGIC; host = getpid();
    if (run(host_main)) setenv("VIGIL_MAN", n, 1);
}
bool relay_event(const ScreenEvent *e);
bool relay_event(const ScreenEvent *e) { // screen_android.c gọi khi giữ khoá hàng đợi: true là đã gửi cho con
    if (!sh || !atomic_load(&sh->owner)) return false;
    const u32 at = atomic_load(&sh->put_at), used = at - atomic_load(&sh->get_at);
    if (used >= (e->type == SE_MOVE || e->type == SE_RELATIVE ? RING - 64u : (u32)RING)) return true;
    sh->ring[at % RING] = *e; atomic_store(&sh->put_at, at + 1); futex_wake(&sh->put_at);
    return true;
}
void relay_stop(void);
void relay_stop(void) { atomic_store(&stopping, true); }
_Noreturn void __real__exit(int code);
_Noreturn void __wrap__exit(int code);                       // cmake: -Wl,--wrap=_exit
_Noreturn void __wrap__exit(int code) {
    if (sh && host == getpid()) {                            // không phải bản fork đang chờ exec
        // Retire the exiting host's windows before waiting for the launcher
        // children. Otherwise the old surface can cover the shared desktop.
        if (ban_on && !atomic_load(&stopping)) ban_linger(false);
        while (!atomic_load(&stopping) && any_kid()) usleep(200000); // trình khởi động đã xong, game còn chạy
        if (atomic_load(&stopping)) for (int i = 0; i < KIDS; i++) { const i32 k = atomic_load(&sh->kid[i]); if (k > 0 && !gone(k)) kill(k, SIGKILL); }
    }
    while (!atomic_load(&stopping) && ban_linger(false)) usleep(200000);
    if (atomic_load(&stopping)) ban_linger(true);
    __real__exit(code);
}
