// Nhiều tiến trình: CreateProcess, ống có tên, event/mutex/semaphore và vùng nhớ có tên dùng chung, nhóm việc (job).
//
//   Mỗi tiến trình Windows là một tiến trình của máy, chạy chính tệp vigil-run này. Mọi thứ chúng chia nhau nằm trong một thư mục
//   chạy riêng cho mỗi ổ C: (VIGIL_RUN, hoặc /tmp/vigil-<uid>-<ổ> trên Linux, hoặc cạnh ổ C:):
//     p/<pid>   một trang nhớ chung cho mỗi tiến trình: mã thoát 32 bit, đường dẫn. Khóa trên tệp còn giữ nghĩa là tiến trình còn sống
//     n/<tên>   socket của ống có tên; đuôi .m là kiểu thông điệp, .b là kiểu dòng byte
//     m/<tên>   vùng nhớ có tên
//     sync      bảng đối tượng đồng bộ có tên, mỗi ô 512 byte, chờ bằng futex chung
#define _GNU_SOURCE
#include "nt_ext.h"
#include "nt_winver.h"
extern bool path_host_read(const char *, char *, size_t);
#include "toi_uu.h"
#include "screen.h"
#include <dirent.h>
#include <stdarg.h>
#include <strings.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <linux/futex.h>
#include <poll.h>
#include <sched.h>
#include <semaphore.h>
#include <signal.h>
#include <sys/eventfd.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/uio.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#ifndef F_OFD_SETLK
#define F_OFD_GETLK 36
#define F_OFD_SETLK 37
#define F_OFD_SETLKW 38
#endif

#define F(n) static u64 f_##n(__attribute__((unused)) Cpu *c)
#define AW(n) static u64 x_##n(Cpu *c, bool w); F(n##A) { return x_##n(c, false); } F(n##W) { return x_##n(c, true); } \
    static u64 x_##n(__attribute__((unused)) Cpu *c, __attribute__((unused)) bool w)
#define LOCK(m) pthread_mutex_lock(&(m))
#define UNLOCK(m) pthread_mutex_unlock(&(m))
#define MUTEX(m) static pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER
#define BAD (~0ull)
enum { E_NOFILE = 2, E_NOPATH = 3, E_ACCESS = 5, E_HANDLE = 6, E_MEMORY = 8, E_NOTSUPPORTED = 50, E_PARAM = 87, E_BROKENPIPE = 109, E_SMALLBUF = 122, E_NAME = 123, E_BADPIPE = 230, E_PIPEBUSY = 231, E_NODATA = 232, E_NOTCONNECTED = 233, E_MOREDATA = 234,
    E_TIMEOUT = 258, E_NOTOWNER = 288, E_POSTS = 298, E_PIPECONNECTED = 535, E_LISTENING = 536, E_ABORTED = 995, E_PENDING = 997, E_NOTFOUND = 1168, E_EXISTS = 183, E_NOMOREFILES = 18 };
enum { WAIT_ABANDONED = 0x80, WAIT_APC = 0xC0, WAIT_TIMEOUT = 258 };
static u64 fail(Cpu *c, u32 e) { set_err(c, e); return 0; }

// nt_thread.c
Obj *event_new(bool manual, bool set);
void event_set(Obj *o);
u32 wait_objs(int n, Obj **objs, bool all, i64 deadline, bool alertable);
i64 deadline_ms(u32 ms);

static i64 now_ns(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (i64)t.tv_sec * 1000000000 + t.tv_nsec; }
static u64 now_ft(void) { struct timespec t; clock_gettime(CLOCK_REALTIME, &t); return (u64)t.tv_sec * 10000000 + (u64)t.tv_nsec / 100 + 116444736000000000ull; }
static void nap(i64 ns) { struct timespec t = { ns / 1000000000, ns % 1000000000 }; nanosleep(&t, NULL); }
static void futex_sleep(void *a, u32 v, i64 until) { struct timespec t = { until / 1000000000, until % 1000000000 }; syscall(SYS_futex, a, FUTEX_WAIT_BITSET, v, until < 0 ? NULL : &t, NULL, FUTEX_BITSET_MATCH_ANY); }
static void futex_ring(void *a, int n) { syscall(SYS_futex, a, FUTEX_WAKE, n, NULL, NULL, 0); }
static char *text_arg(Cpu *c, int i, bool w) { // người gọi free; NULL giữ là NULL
    if (!arg(c, i)) return NULL;
    if (!w) return strdup(P(char, i));
    size_t n = w2a(P(u16, i), -1, NULL, 0); char *s = malloc(n + 1);
    if (s) w2a(P(u16, i), -1, s, n + 1);
    return s;
}

// ======== thư mục chạy ========

static char run_dir[PATH_MAX - 300]; static bool run_ok;
static bool own_dir(const char *p) { struct stat s; mkdir(p, 0700); return !lstat(p, &s) && S_ISDIR(s.st_mode) && s.st_uid == getuid(); } // người khác tạo sẵn thì không tin
static void run_init_(void) {
    char p[PATH_MAX], b[1200]; const char *e = getenv("VIGIL_RUN");
    path_host("C:\\", b, sizeof(b)); // để ổ C: có thật
    int n;
    if (e && *e) n = snprintf(run_dir, sizeof(run_dir), "%s", e);
#ifndef __ANDROID__
    else if (!access("/tmp", W_OK | X_OK)) {
        struct stat s = { 0 };
        stat(vg_root, &s);
        n = snprintf(run_dir, sizeof(run_dir), "/tmp/vigil-%u-%llx.%llx", getuid(), (unsigned long long)s.st_dev, (unsigned long long)s.st_ino);
    }
#endif
    // Android: /tmp có thể cho ghi nhưng hết trang tmpfs khi chạm mmap.
    // Đặt c.run cạnh c để dọn cùng thư mục cha của bài thử, ngoài ổ C:.
    else n = snprintf(run_dir, sizeof(run_dir), "%s.run", vg_root);
    run_ok = n > 0 && (size_t)n < sizeof(run_dir) && own_dir(run_dir);
    for (const char *d = "pnm"; *d && run_ok; d++) { snprintf(p, sizeof(p), "%s/%c", run_dir, *d); run_ok = own_dir(p); }
    if (!run_ok) log_api("không dùng được thư mục chạy %s: đối tượng có tên chỉ thấy được trong tiến trình này", run_dir);
}
static bool run_ready(void) { static pthread_once_t once = PTHREAD_ONCE_INIT; pthread_once(&once, run_init_); return run_ok; }
const char *vg_rpc_session(void);
const char *vg_rpc_session(void) { return run_ready() ? run_dir : NULL; }

// Tên của Windows -> tên tệp. Tên dài thì thay phần đuôi bằng mã băm.
static void run_path(char *out, size_t cap, char kind, const char *name, const char *tail) {
    static const char hex[] = "0123456789abcdef";
    size_t n = (size_t)snprintf(out, cap, "%s/%c/", run_dir, kind), base = n; u64 h = 14695981039346656037ull;
    for (const u8 *p = (const u8 *)name; *p; p++) {
        h = (h ^ *p) * 1099511628211ull;
        if (n - base > 150) continue;
        if ((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9') || *p == '-' || *p == '_') out[n++] = (char)*p;
        else { out[n++] = '%'; out[n++] = hex[*p >> 4]; out[n++] = hex[*p & 15]; }
    }
    if (n - base > 150) n += (size_t)snprintf(out + n, cap - n, "~%016llx", (unsigned long long)h);
    snprintf(out + n, cap - n, "%s", tail);
}
static bool file_lock(int fd, int type, bool wait) { struct flock l = { .l_type = (short)type, .l_whence = SEEK_SET, .l_start = 0, .l_len = 1 }; int r; do r = fcntl(fd, wait ? F_OFD_SETLKW : F_OFD_SETLK, &l); while (r && errno == EINTR && wait); return !r; }
static bool file_free(int fd) { struct flock l = { .l_type = F_WRLCK, .l_whence = SEEK_SET, .l_start = 0, .l_len = 1 }; return !fcntl(fd, F_OFD_GETLK, &l) && l.l_type == F_UNLCK; } // không ai còn giữ khóa

// ======== hồ sơ tiến trình ========

enum { REC_MAGIC = 0x56475052, REC_SIZE = 0x4000, RUNNING = 1, ENDED = 2, ENDING = 3 };
typedef struct {
    u32 magic; _Atomic u32 state, code;        // code: mã thoát đủ 32 bit, có nghĩa khi state = ENDED
    u32 pid, parent, tid; _Atomic u32 go;      // go: 0 là còn bị treo (CREATE_SUSPENDED)
    u64 born; _Atomic u64 died;
    char path[2048], cmd[8192];
    _Atomic u32 input_idle; // 1 đã chờ thông điệp, 2 tiến trình console
    _Atomic u32 machine;
    _Atomic u32 held;       // số lần SuspendThread thêm khi go còn là 0
    _Atomic u32 job, priority; _Atomic u64 mem_limit; // job: ô của job trong bảng chung. priority 0: chưa ai đặt. mem_limit: mức cấp phát tối đa mà job cho phép
} Rec;
static Rec *my_rec; static int my_rec_fd = -1; // fd giữ khóa cho tới khi tiến trình chết
static Rec *rec_map(int fd) { Rec *r = mmap(NULL, REC_SIZE, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0); return r == MAP_FAILED ? NULL : r; }
static int rec_open(u32 pid) { char p[PATH_MAX]; if (!run_ready()) return -1; snprintf(p, sizeof(p), "%s/p/%u", run_dir, pid); return open(p, O_RDWR | O_CLOEXEC); }
static bool rec_alive(int fd) { return !file_free(fd); }
static void my_rec_free(void) { char p[PATH_MAX]; if (my_rec) { snprintf(p, sizeof(p), "%s/p/%u", run_dir, (u32)getpid()); unlink(p); } }
// Gọi khi EXE đã nạp xong. Tiến trình do người dùng mở thẳng tự lập hồ sơ; con thì dùng hồ sơ mẹ đưa.
extern bool wow_on __attribute__((weak));
static u16 local_machine(void) { return &wow_on && wow_on ? 0x14c : 0x8664; }
void proc_begin(void) {
    bool x86 = local_machine() == 0x14c;
    env_set("PROCESSOR_ARCHITECTURE", x86 ? "x86" : "AMD64");
    env_set("PROCESSOR_ARCHITEW6432", x86 ? "AMD64" : NULL);
    static const char *const dirs[2][3] = { { "ProgramFiles", "ProgramFiles(x86)", "ProgramW6432" }, { "CommonProgramFiles", "CommonProgramFiles(x86)", "CommonProgramW6432" } };
    for (int i = 0; i < 2; i++) { char *v = env_dup(dirs[i][x86 ? 1 : 2]); if (v) env_set(dirs[i][0], v); free(v); } // mẹ và con có thể khác số bit
    if (!my_rec && run_ready()) {
        char p[PATH_MAX]; snprintf(p, sizeof(p), "%s/p/%u", run_dir, (u32)getpid());
        unlink(p);
        int fd = open(p, O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
        if (fd >= 0 && file_lock(fd, F_WRLCK, false) && !ftruncate(fd, REC_SIZE) && (my_rec = rec_map(fd))) { my_rec_fd = fd; my_rec->go = 1; my_rec->parent = 0; }
        else if (fd >= 0) { unlink(p); close(fd); }
    }
    if (!my_rec) return;
    atomic_store(&my_rec->machine, local_machine());
    if (main_module && pe_subsystem() == 3) {
        atomic_store(&my_rec->input_idle, 2);
        futex_ring(&my_rec->input_idle, INT_MAX);
    }
    my_rec->magic = REC_MAGIC; my_rec->pid = (u32)getpid(); my_rec->tid = self ? self->id : 0x100; my_rec->born = now_ft();
    snprintf(my_rec->path, sizeof(my_rec->path), "%s", main_module ? main_module->path : "C:\\Windows\\System32\\cmd.exe");
    snprintf(my_rec->cmd, sizeof(my_rec->cmd), "%s", cmdline_utf8 ? cmdline_utf8 : "");
    u32 none = 0; atomic_compare_exchange_strong(&my_rec->state, &none, RUNNING);
    while (!atomic_load(&my_rec->go)) futex_sleep(&my_rec->go, 0, -1);
}
// Process, TerminateProcess and job teardown share one exit record. Publish
// ENDED only after the winning writer has committed the full DWORD and time.
static void rec_finish(Rec *r, u32 code) {
    if (!r) return;
    u32 state = atomic_load(&r->state);
    while (state == RUNNING || state == 0) {
        if (atomic_compare_exchange_weak(&r->state, &state, ENDING)) {
            atomic_store(&r->code, code);
            atomic_store(&r->died, now_ft());
            atomic_store(&r->state, ENDED);
            break;
        }
    }
}
void proc_end(u32 code) { // ngay trước _exit
    extern void svc_shutdown(void);
    svc_shutdown();
    if (!my_rec) return;
    rec_finish(my_rec, code);
    my_rec_free();
}
u32 proc_parent(void) { return my_rec && my_rec->parent ? my_rec->parent : 4; }

// ======== tiến trình khác nhìn từ đây ========

// Handle của tiến trình (và luồng chính của nó) là một event của nt_thread.c, bật khi tiến trình kết thúc; nhờ vậy mọi hàm chờ dùng được ngay.
// Bảng bên dưới cho biết event nào là của tiến trình nào.
typedef struct Proc { struct Proc *next; Obj *ev, *primary; void (*destroy)(Obj *); Rec *rec; u32 pid, code; u64 launch; _Atomic bool done; bool child; int channel; pthread_mutex_t transfer_mu; } Proc;
static Proc *procs;
MUTEX(proc_mu);
static void proc_gone(Obj *o) {
    Proc *p = NULL;
    LOCK(proc_mu); for (Proc **q = &procs; *q; q = &(*q)->next) if ((*q)->ev == o) { p = *q; *q = p->next; break; } UNLOCK(proc_mu);
    if (!p) return;
    if(p->channel) close(p->channel-1);
    pthread_mutex_destroy(&p->transfer_mu);
    p->destroy(o);
    if (p->rec) munmap(p->rec, REC_SIZE);
    free(p);
}
// A primary thread has its own waitable object. Its last handle can outlive
// every process handle, so keep the process record until both are gone.
static void primary_gone(Obj *o) {
    LOCK(proc_mu);
    Proc *p = procs;
    while (p && p->primary != o) p = p->next;
    if (p) p->primary = NULL;
    UNLOCK(proc_mu);
    if (p) {
        p->destroy(o);
        obj_put(p->ev);
    }
}
static Obj *primary_new(Proc *p) {
    obj_ref(p->ev);
    LOCK(proc_mu);
    bool done = atomic_load(&p->done);
    Obj *o = event_new(true, done);
    o->destroy = primary_gone;
    p->primary = o;
    if (!done) obj_ref(o); // proc_finished holds this through event_set
    UNLOCK(proc_mu);
    return o;
}
static u32 status_code(int st) { // không để lại mã thoát: bị nhân của máy giết, hoặc engine dừng giữa chừng
    if (WIFEXITED(st)) return (u32)WEXITSTATUS(st);
    int s = WTERMSIG(st);
    return s == SIGSEGV || s == SIGBUS ? 0xC0000005 : s == SIGILL ? 0xC000001D : s == SIGFPE ? 0xC0000094 : s == SIGINT ? 0xC000013A : s == SIGABRT ? 0xC0000409 : 1;
}
static void job_ring(void);
static void proc_finished(Proc *p, int st) {
    p->code = p->rec && atomic_load(&p->rec->state) == ENDED ? atomic_load(&p->rec->code) : status_code(st);
    if (p->child && main_module && strstr(main_module->name, "setup") && getenv("VIGIL_HISTORY"))
        fprintf(stderr, "[R1823] child=%u exit=%08x host_status=%d\n", p->pid, p->code, st);
    LOCK(proc_mu);
    atomic_store(&p->done, true);
    Obj *primary = p->primary;
    UNLOCK(proc_mu);
    // The process handle may remain open long after exit.
    LOCK(p->transfer_mu);
    if (p->channel) { close(p->channel - 1); p->channel = 0; }
    UNLOCK(p->transfer_mu);
    log_api("child_exit parent=%d child=%u code=%08x", getpid(), p->pid, p->code);
    if (p->launch) ban_end_launch(p->launch, p->code);
    if (p->rec) futex_ring(&p->rec->input_idle, INT_MAX);
    if (primary) {
        event_set(primary);
        obj_put(primary);
    }
    event_set(p->ev);
    job_ring();
}
static void *proc_watch(void *a) {
    extern void role_worker(void) __attribute__((weak)); if (role_worker) role_worker(); // một luồng nhỏ cho mỗi tiến trình được theo dõi, tới khi nó chết
    Proc *p = a; int st = 0;
    if (p->child) { while (waitpid((pid_t)p->pid, &st, 0) < 0 && errno == EINTR) {} char f[PATH_MAX]; snprintf(f, sizeof(f), "%s/p/%u", run_dir, p->pid); unlink(f); }
    else { int fd = rec_open(p->pid); if (fd >= 0) { file_lock(fd, F_RDLCK, true); close(fd); } }
    proc_finished(p, st);
    obj_put(p->ev);
    return NULL;
}
static Proc *proc_new(u32 pid, Rec *rec, bool child) { // trả về đã có một lượt giữ trên ev
    Proc *p = calloc(1, sizeof(*p)); pthread_t t; pthread_attr_t a;
    if (!p) return NULL;
    p->ev = event_new(true, false); p->destroy = p->ev->destroy; p->ev->destroy = proc_gone;
    if (pthread_mutex_init(&p->transfer_mu, NULL)) die("IPC lock");
    p->pid = pid; p->rec = rec; p->child = child;
    if (child) p->launch = ban_begin_launch();
    LOCK(proc_mu); p->next = procs; procs = p; UNLOCK(proc_mu);
    obj_ref(p->ev);
    pthread_attr_init(&a); pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED); pthread_attr_setstacksize(&a, 256 << 10);
    int error = role_create(&t, &a, proc_watch, p);
    pthread_attr_destroy(&a);
    if (error) {
        // No watcher can signal the handles. The caller still owns rec.
        if (p->launch) ban_end_launch(p->launch, E_MEMORY);
        p->rec = NULL;
        obj_put(p->ev);
        obj_put(p->ev);
        return NULL;
    }
    return p;
}
// NULL và LastError = 6 nếu không phải tiến trình khác. Xong thì obj_put(p->ev). Handle của chính mình: xem is_me.
static Proc *proc_get(u64 h) {
    Obj *o = handle_get(h, OBJ_EVENT); Proc *p = NULL;
    if (!o) return NULL;
    LOCK(proc_mu); for (p = procs; p && p->ev != o; p = p->next) {} UNLOCK(proc_mu);
    if (!p) { obj_put(o); if (self) set_err(&self->cpu, E_HANDLE); }
    return p;
}
static bool is_me(u64 h) {
    if (h == BAD) return true;
    // Remote process handles are backed by events. A type-specific probe
    // would set ERROR_INVALID_HANDLE even on a successful query.
    Obj *o = handle_get(h, OBJ_ANY);
    bool local = o == &process_obj;
    obj_put(o);
    return local;
}

void proc_input_idle(void) {
    u32 zero = 0;
    if (my_rec && !atomic_load(&my_rec->input_idle) &&
        atomic_compare_exchange_strong(&my_rec->input_idle, &zero, 1))
        futex_ring(&my_rec->input_idle, INT_MAX);
}
u64 user32_WaitForInputIdle(Cpu *c) {
    if (is_me(arg(c, 0))) { set_err(c, 1471); return ~0u; }
    Proc *p = proc_get(arg(c, 0));
    if (!p) { set_err(c, E_HANDLE); return ~0u; }
    u32 result = ~0u, ms = U32(1);
    i64 end = now_ns() + (i64)ms * 1000000;
    if (!p->rec) set_err(c, E_HANDLE);
    else for (;;) {
        u32 idle = atomic_load(&p->rec->input_idle);
        if (idle == 1) { result = 0; break; }
        if (idle || atomic_load(&p->done)) { set_err(c, 1471); break; }
        i64 now = now_ns(), until = now + 100000000;
        if (ms != ~0u && now >= end) { result = 258; break; }
        futex_sleep(&p->rec->input_idle, 0, ms != ~0u && end < until ? end : until);
    }
    obj_put(p->ev);
    return result;
}

int proc_list(WinProc *out, int max) { // mọi tiến trình đang sống của ổ C: này, kể cả mình
    char d[PATH_MAX]; int n = 0; bool ok = run_ready(); snprintf(d, sizeof(d), "%s/p", run_dir);
    DIR *dir = ok ? opendir(d) : NULL;
    for (struct dirent *e; dir && n < max && (e = readdir(dir));) {
        u32 pid = (u32)atoi(e->d_name); int fd = pid ? rec_open(pid) : -1;
        if (fd < 0) continue;
        bool mine = pid == (u32)getpid(); Rec *r = mine || rec_alive(fd) ? rec_map(fd) : NULL;
        if (r && r->magic == REC_MAGIC) { out[n].pid = pid; out[n].parent = r->parent; snprintf(out[n].path, sizeof(out[n].path), "%s", r->path); n++; }
        if (r) munmap(r, REC_SIZE); else unlinkat(dirfd(dir), e->d_name, 0); // người chết để lại
        close(fd);
    }
    if (dir) closedir(dir);
    if (!n && max) { out[0].pid = (u32)getpid(); out[0].parent = 4; snprintf(out[0].path, sizeof(out[0].path), "%s", main_module ? main_module->path : ""); n = 1; }
    return n;
}

extern u64 handle_new_access(Obj *, u32);
F(OpenProcess) {
    u32 pid = U32(2); u64 h;
    if (pid == (u32)getpid()) {
        h = handle_new_access(obj_ref(&process_obj), U32(0));
        if (!h) { obj_put(&process_obj); return fail(c, E_MEMORY); }
        if (U32(1)) handle_flag(h, 1);
        return h;
    }
    if (pid == 4) return fail(c, E_ACCESS); // System: có thật nhưng không ai mở được
    int fd = pid ? rec_open(pid) : -1;
    Rec *r = fd >= 0 && rec_alive(fd) ? rec_map(fd) : NULL;
    if (fd >= 0) close(fd);
    if (!r || r->magic != REC_MAGIC) { // đã chết: vẫn mở được khi còn handle nào giữ nó
        if (r) munmap(r, REC_SIZE);
        LOCK(proc_mu);
        Proc *q = procs; while (q && (q->pid != pid || (q->rec && atomic_load(&q->rec->state) != ENDED && !atomic_load(&q->done)))) q = q->next;
        // ev đang về 0 thì proc_gone chờ proc_mu: không được giữ lại
        extern bool handle_held(const Obj *, const Obj *);
        int n = q && handle_held(q->ev, q->primary) ? atomic_load(&q->ev->refcount) : 0; // luồng theo dõi cũng giữ ev nhưng không tính
        while (n && !atomic_compare_exchange_weak(&q->ev->refcount, &n, n + 1)) {}
        UNLOCK(proc_mu);
        if (!n) return fail(c, E_PARAM);
        h = handle_new_access(q->ev, U32(0));
        if (!h) { obj_put(q->ev); return fail(c, E_MEMORY); }
        if (U32(1)) handle_flag(h, 1);
        return h;
    }
    Proc *p = proc_new(pid, r, false);
    if (!p) { munmap(r, REC_SIZE); return fail(c, E_MEMORY); }
    h = handle_new_access(p->ev, U32(0));
    if (!h) { obj_put(p->ev); return fail(c, E_MEMORY); }
    if (U32(1)) handle_flag(h, 1);
    return h;
}
// PROCESS_QUERY_INFORMATION or PROCESS_QUERY_LIMITED_INFORMATION.
// Return a held reference for a remote process, NULL for this process.
static u32 process_query(u64 h, Proc **out) {
    bool local = is_me(h);
    Proc *p = local ? NULL : proc_get(h);
    if (!local && !p) return E_HANDLE;
    u32 rights = (u32)h == ~0u ? ~0u : mapping_rights(h, local ? &process_obj : p->ev);
    if (!(rights & 0x80001400u)) {
        if (p) obj_put(p->ev);
        return E_ACCESS;
    }
    *out = p;
    return 0;
}
// Reuse the same access check and hold the remote object throughout.
u32 proc_query_times(u64 h, bool *local, u64 *born, u64 *died);
u32 proc_query_times(u64 h, bool *local, u64 *born, u64 *died) {
    Proc *p;
    u32 error = process_query(h, &p);
    if (error) return error;
    *local = !p;
    if (p) {
        *born = p->rec ? p->rec->born : 0;
        *died = p->rec ? atomic_load(&p->rec->died) : 0;
        obj_put(p->ev);
    }
    return 0;
}
F(GetProcessId) {
    Proc *p;
    u32 error = process_query(arg(c, 0), &p);
    if (error) return fail(c, error);
    if (!p) return (u32)getpid();
    u32 pid = p->pid;
    obj_put(p->ev);
    return pid;
}
u32 proc_guest_machine(u64 h, u16 *machine);
u32 proc_guest_machine(u64 h, u16 *machine) {
    Proc *p;
    u32 error = process_query(h, &p);
    if (error) return error;
    u32 m = !p ? local_machine() : p->rec ? atomic_load(&p->rec->machine) : 0;
    if (p) obj_put(p->ev);
    if (m != 0x8664 && m != 0x14c) return 299; // ERROR_PARTIAL_COPY, child not loaded yet
    *machine = (u16)m;
    return 0;
}
F(GetExitCodeProcess) {
    Proc *p;
    u32 error = process_query(arg(c, 0), &p);
    if (error) return fail(c, error);
    u32 code = p && atomic_load(&p->done) ? p->code : 259;
    if (p) obj_put(p->ev);
    if (!arg(c, 1)) return fail(c, 998);
    *P(u32, 1) = code;
    return 1;
}
static void proc_kill(Proc *p, u32 code) {
    if (atomic_load(&p->done)) return;
    rec_finish(p->rec, code);
    kill((pid_t)p->pid, SIGKILL);
}
_Noreturn void process_kill_self(u32 code); // nt_core.c
F(TerminateProcess) {
    u64 h = arg(c, 0);
    if (is_me(h)) {
        if ((u32)h != ~0u && !(mapping_rights(h, &process_obj) & 1)) return fail(c, E_ACCESS);
        log_api("TerminateProcess %x", U32(1)); process_kill_self(U32(1));
    }
    Proc *p = proc_get(h); if (!p) return 0;
    if (!(mapping_rights(h, p->ev) & 1)) { obj_put(p->ev); return fail(c, E_ACCESS); }
    bool gone = atomic_load(&p->done) || (p->rec && atomic_load(&p->rec->state) == ENDED);
    if (!gone) proc_kill(p, U32(1));
    obj_put(p->ev);
    return gone ? fail(c, E_ACCESS) : 1;
}
bool proc_info(u64 h, WinProc *o) { // tiến trình khác; false: là mình hoặc handle sai
    if (is_me(h)) return false;
    Proc *p = proc_get(h);
    if (!p) return false;
    o->pid = p->pid; o->parent = p->rec ? p->rec->parent : 0; o->done = atomic_load(&p->done); o->code = o->done ? p->code : 259;
    o->born = p->rec ? p->rec->born : 0; o->died = p->rec ? atomic_load(&p->rec->died) : 0;
    snprintf(o->path, sizeof(o->path), "%s", p->rec ? p->rec->path : "");
    obj_put(p->ev);
    return true;
}

// Luồng chính của tiến trình con mang cùng kiểu handle. Những hàm luồng hay dùng với nó được chặn ở đây, còn lại chuyển cho nt_thread.c
static ApiFn thread_api(const char *name) { for (const Api *a = api_thread; a->name; a++) if (!strcmp(a->name, name)) return a->fn; return NULL; }
#define NEXT(name) ({ static ApiFn fn_; if (!fn_) fn_ = thread_api(#name); fn_(c); })
static Proc *foreign_thread(u64 h, u32 *rights) {
    Obj *o = handle_get(h, OBJ_ANY);
    if (!o) return NULL;
    Proc *p = NULL;
    if (o->destroy == primary_gone) {
        LOCK(proc_mu);
        for (p = procs; p && p->primary != o; p = p->next) {}
        if (p) obj_ref(p->ev);
        UNLOCK(proc_mu);
        if (p) *rights = mapping_rights(h, o);
    }
    obj_put(o);
    return p;
}
F(ResumeThread) {
    u32 rights;
    Proc *p = foreign_thread(arg(c, 0), &rights); if (!p) return NEXT(ResumeThread);
    if (!(rights & 2)) { obj_put(p->ev); set_err(c, E_ACCESS); return ~0u; }
    u32 old = 1;
    if (p->rec) {
        u32 more = atomic_load(&p->rec->held);
        while (more && !atomic_compare_exchange_weak(&p->rec->held, &more, more - 1)) {}
        if (more) old = more + 1;
        else { old = !atomic_exchange(&p->rec->go, 1); futex_ring(&p->rec->go, INT_MAX); }
    }
    obj_put(p->ev); return old;
}
F(SuspendThread) { u32 rights; Proc *p = foreign_thread(arg(c, 0), &rights); if (!p) return NEXT(SuspendThread);
    // Con chưa chạy lệnh nào thì chỉ cần đếm. Con đang chạy: không dừng riêng một luồng của nó được
    if (rights & 2 && p->rec && !atomic_load(&p->rec->go)) { u32 old = atomic_fetch_add(&p->rec->held, 1) + 1; obj_put(p->ev); return old; }
    obj_put(p->ev); set_err(c, E_ACCESS); return ~0u;
}
// THREAD_QUERY_INFORMATION, THREAD_QUERY_LIMITED_INFORMATION or GENERIC_READ
#define PRIMARY_QUERY(name) \
    u32 rights; Proc *p = foreign_thread(arg(c, 0), &rights); \
    if (!p) return NEXT(name); \
    if (!(rights & 0x80000840u)) { obj_put(p->ev); return fail(c, E_ACCESS); }
F(GetThreadId) {
    PRIMARY_QUERY(GetThreadId)
    u32 tid = p->rec && p->rec->tid ? p->rec->tid : 0x100;
    obj_put(p->ev);
    return tid;
}
F(GetProcessIdOfThread) {
    PRIMARY_QUERY(GetProcessIdOfThread)
    u32 pid = p->pid;
    obj_put(p->ev);
    return pid;
}
F(GetExitCodeThread) {
    PRIMARY_QUERY(GetExitCodeThread)
    u32 code = atomic_load(&p->done) ? p->code : 259;
    obj_put(p->ev);
    if (!arg(c, 1)) return fail(c, 998);
    *P(u32, 1) = code;
    return 1;
}
#undef PRIMARY_QUERY
F(TerminateThread) {
    u32 rights;
    Proc *p = foreign_thread(arg(c, 0), &rights); if (!p) return NEXT(TerminateThread);
    if (!(rights & 1)) { obj_put(p->ev); return fail(c, E_ACCESS); }
    proc_kill(p, U32(1)); obj_put(p->ev); return 1;
}

// ======== event, mutex, semaphore có tên: ô nhớ chung ========

enum { S_FREE, S_EVENT, S_MUTEX, S_SEMAPHORE, S_JOB, S_SLOTS = 4096, S_HOLDERS = 24 };
typedef struct {
    u32 type, param;                             // param: event tự tắt là 0, bật tới khi có người tắt là 1; semaphore: mức tối đa
    _Atomic u32 state, waiters;                  // event: đang bật; mutex: 1 là đang giữ; semaphore: số lượt còn
    _Atomic u32 owner_pid, owner_tid; u32 depth;
    u32 hold_n; struct { u32 pid, n; } hold[S_HOLDERS]; // ai đang mở. Người giữ chết hết thì ô coi như trống
    char name[272];
    // Previously zeroed padding. Keep all existing offsets and the 512-byte slot.
    u32 leased_holders;
} Sync;
_Static_assert(sizeof(Sync) <= 512, "Sync");
_Static_assert(offsetof(Sync, leased_holders) == 496 && S_HOLDERS <= 32, "sync file ABI");
typedef struct { Obj o; Sync *s; } Shared;

int guest_sync_type(const Obj *o);
int guest_sync_type(const Obj *o) {
    const Shared *shared = (const Shared *)o;
    switch (shared->s->type) {
        case S_EVENT: return OBJ_EVENT;
        case S_MUTEX: return OBJ_MUTEX;
        case S_SEMAPHORE: return OBJ_SEMAPHORE;
        default: return OBJ_OTHER;
    }
}
typedef struct { u32 limits, n, total, max; u32 pids[512]; u8 info[144]; } JobData;
#define SYNC_BYTES ((512 + sizeof(JobData)) * S_SLOTS)
static u64 job_handle(Cpu *c, Sync *slot, u32 rights);
static u8 *sync_mem; static int sync_fd = -1;
static _Atomic u32 shared_open;                  // số đối tượng chung mà tiến trình này từng mở: 0 thì mọi hàm đi đường cũ
static _Atomic u64 shared_bits[64];              // lọc nhanh: handle nào có thể là đối tượng chung
MUTEX(sync_mu);
static __thread u32 my_tid;
static u32 tid(void) { return my_tid ? my_tid : (my_tid = (u32)syscall(SYS_gettid)); }
static Sync *sync_at(u32 i) { return (Sync *)(sync_mem + 512 * (u64)i); }
static JobData *job_data(Sync *s) {
    return (JobData *)(sync_mem + 512 * S_SLOTS) + ((u8 *)s - sync_mem) / 512;
}
// An Android PID can be recycled by an unrelated app. kill(pid, 0) then
// succeeds or reports EPERM even after the last guest closed. Use one OFD
// byte lock per process, released by the kernel even on an abrupt exit.
// Byte zero is reserved for table_lock. No new file or work per frame/wait.
static bool sync_leased;
static int sync_lease(int fd, u32 pid, bool claim) {
    struct flock l = { .l_type = F_WRLCK, .l_whence = SEEK_SET, .l_start = (off_t)pid+1, .l_len = 1 };
    int rc;
    do rc = fcntl(fd, claim ? F_OFD_SETLK : F_OFD_GETLK, &l); while (rc && errno == EINTR);
    if (rc) return -1;
    return claim || l.l_type != F_UNLCK;
}
static void sync_drop_holder(Sync *s, u32 i) {
    u32 last = --s->hold_n;
    s->hold[i] = s->hold[last];
    u32 leased = (s->leased_holders >> last) & 1u;
    s->leased_holders &= ~((1u << last) | (1u << i));
    if (i != last) s->leased_holders |= leased << i;
    if (!last) s->type = S_FREE;
}
static void sync_init(void) {
    char p[PATH_MAX];
    if (!run_ready()) return;
    snprintf(p, sizeof(p), "%s/sync", run_dir);
    int fd = open(p, O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (fd < 0 || ftruncate(fd, SYNC_BYTES)) { if (fd >= 0) close(fd); return; }
    u8 *m = mmap(NULL, SYNC_BYTES, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (m == MAP_FAILED) { close(fd); return; }
    if (!file_lock(fd, F_WRLCK, true)) { munmap(m, SYNC_BYTES); close(fd); return; }
    sync_mem = m; sync_fd = fd;
    u32 pid = (u32)getpid();
    if (*(u32 *)m >= S_SLOTS) *(u32 *)m = S_SLOTS - 1;
    for (u32 i = 1; i <= *(u32 *)m; i++) {
        Sync *s = sync_at(i);
        if (s->hold_n > S_HOLDERS) s->hold_n = 0;
        for (u32 k = 0; k < s->hold_n;) {
            if (s->hold[k].pid == pid) sync_drop_holder(s, k);
            else k++;
        }
        if (!s->hold_n) s->type = S_FREE;
    }
    sync_leased = sync_lease(fd, pid, true) == 1;
    file_lock(fd, F_UNLCK, false);
}
static bool sync_ready(void) { static pthread_once_t once = PTHREAD_ONCE_INIT; pthread_once(&once, sync_init); return sync_mem != NULL; }
static void table_lock(void) { LOCK(sync_mu); file_lock(sync_fd, F_WRLCK, true); }
static void table_unlock(void) { file_lock(sync_fd, F_UNLCK, false); UNLOCK(sync_mu); }
static bool sync_owner_gone(u32 pid, bool leased) {
    if (pid == (u32)getpid()) return false;
    if (!pid || pid > INT_MAX) return true;
    if (leased) {
        int status = sync_lease(sync_fd, pid, false);
        if (status >= 0) return status == 0;
    }
    // Old files have no lease. Never mistake a reused non-guest PID for
    // an owner. Preserve the handle on transient errors (e.g. EMFILE).
    if (kill((pid_t)pid, 0) && errno == ESRCH) return true;
    int fd = rec_open(pid);
    if (fd < 0) return errno == ENOENT;
    bool gone = !rec_alive(fd);
    close(fd);
    return gone;
}
static void sync_prune(Sync *s) { // bỏ những người giữ đã chết
    for (u32 i = 0; i < s->hold_n;) {
        bool leased = (s->leased_holders >> i) & 1u;
        if (!sync_owner_gone(s->hold[i].pid, leased)) { i++; continue; }
        if (getenv("VIGIL_HISTORY")) fprintf(stderr, "[sync] stale type=%u lease=%u\n", s->type, leased);
        sync_drop_holder(s,i);
    }
    if (!s->hold_n) s->type = S_FREE;
}
static bool sync_hold(Sync *s, u32 pid, int d) { // đang giữ khóa bảng
    for (u32 i = 0; i < s->hold_n; i++) if (s->hold[i].pid == pid) {
        s->hold[i].n += (u32)d;
        if (!s->hold[i].n) sync_drop_holder(s,i);
        return true;
    }
    if (d < 0) return true;
    if (s->hold_n == S_HOLDERS) return false;
    if (sync_leased) s->leased_holders |= 1u << s->hold_n;
    else s->leased_holders &= ~(1u << s->hold_n);
    s->hold[s->hold_n].pid = pid; s->hold[s->hold_n++].n = (u32)d;
    return true;
}
static void shared_destroy(Obj *o) { Shared *x = (Shared *)o; table_lock(); sync_hold(x->s, (u32)getpid(), -1); table_unlock(); free(x); }
extern Obj *sync_handle(Cpu *, u64, int, u32);

void sync_duplicate(Obj *o, u64 h) {
    if (o->type == OBJ_SHARED) atomic_fetch_or(&shared_bits[(h >> 8) & 63], 1ull << (h >> 2 & 63));
}
static u64 shared_handle(Cpu *c, Sync *s, u32 access) { // đã giữ một lượt trong ô
    Shared *x = calloc(1, sizeof(*x));
    if (!x) die("hết bộ nhớ");
    obj_init(&x->o, OBJ_SHARED, shared_destroy); x->s = s;
    u64 h = handle_new_access(&x->o, access);
    if (!h) { obj_put(&x->o); return c ? fail(c, E_MEMORY) : 0; }
    atomic_fetch_add(&shared_open, 1);
    atomic_fetch_or(&shared_bits[(h >> 8) & 63], 1ull << (h >> 2 & 63));
    return h;
}
static void event_fill(Obj *old, Obj *now) {
    extern bool event_peek(Obj *, bool *, bool *);
    bool manual = false, set = false; Sync *s = ((Shared *)now)->s;
    event_peek(old, &manual, &set); s->param = manual; atomic_store(&s->state, set);
}
static u64 sync_open(Cpu *c, const char *name, u32 type, u32 param, u32 state, bool own, bool create, u32 access);
extern bool obj_access_ok(const void *, u32); // nt_core_sec.h
const void *shared_slot(Obj *o); const void *shared_slot(Obj *o) { return ((Shared *)o)->s; }
bool event_share(Cpu *c, u64 h);
bool event_share(Cpu *c, u64 h) { // event riêng chưa ai chờ thì dời vào bảng chung. Không dời được thì để nguyên
    extern bool event_peek(Obj *, bool *, bool *), handle_swap(Obj *, Obj *, int, void (*)(Obj *, Obj *));
    bool manual, set, ok = false; u32 e = get_err(c); Obj *o = handle_get(h, OBJ_ANY);
    if (o && event_peek(o, &manual, &set) && sync_ready()) {
        u64 t = sync_open(c, NULL, S_EVENT, manual, set, false, true, ~0u); Obj *now = t ? handle_get(t, OBJ_SHARED) : NULL;
        if (now) { ok = handle_swap(o, now, 1, event_fill); obj_put(now); }
        if (t) handle_close(t);
    }
    obj_put(o); set_err(c, e);
    return ok;
}
static Shared *shared_get(u64 h) { // NULL nếu không phải; không đụng LastError
    if (!atomic_load_explicit(&shared_open, memory_order_relaxed) || !(atomic_load_explicit(&shared_bits[(h >> 8) & 63], memory_order_relaxed) >> (h >> 2 & 63) & 1)) return NULL;
    u32 e = get_err(&self->cpu); Obj *o = handle_get(h, OBJ_SHARED); set_err(&self->cpu, e);
    return (Shared *)o;
}
// Tên đối tượng về dạng dùng chung: bỏ Local\ và Session\N\, giữ Global\ vì đó là không gian tên khác. Tên dài thì thay phần đuôi bằng mã băm.
extern bool private_alias(const char *name, size_t n); // nt_core_ext.h
u32 sync_name(const char *name, char *out, size_t cap);
u32 sync_name(const char *name, char *out, size_t cap) { // 0 hay mã lỗi Windows
    size_t len = strlen(name);
    if (len && len < cap && !memchr(name, '\\', len)) { memcpy(out, name, len + 1); return 0; } // tên trần: phần lớn các lần gọi
    const char *n = !strncasecmp(name, "Local\\", 6) ? name + 6 : !strncasecmp(name, "Session\\", 8) && strchr(name + 8, '\\') ? strchr(name + 8, '\\') + 1 : name;
    const bool global = !strncasecmp(n, "Global\\", 7); const char *leaf = global ? n + 7 : n, *cut = strchr(leaf, '\\');
    if (cut && (global || !private_alias(leaf, (size_t)(cut - leaf)) || strchr(cut + 1, '\\'))) return E_NOPATH;
    if (!*leaf || (cut && !cut[1])) return E_HANDLE;
    if (strlen(leaf) > 32000) return 206;
    size_t k = (size_t)snprintf(out, cap, "%s%s", global ? "Global\\" : "", leaf);
    if (k >= cap) { u64 h = 14695981039346656037ull; for (const u8 *p = (const u8 *)leaf; *p; p++) h = (h ^ *p) * 1099511628211ull; snprintf(out + cap - 18, 18, "~%016llx", (unsigned long long)h); }
    return 0;
}
enum { S_KEY = 256 }; _Static_assert(sizeof(((Sync *)0)->name) >= S_KEY, "tên trong ô dùng chung");
bool sync_name_taken(const char *name);
bool sync_name_taken(const char *name) { // tên đang thuộc về một đối tượng đồng bộ dùng chung
    char key[S_KEY]; bool hit = false; if (!sync_mem || sync_name(name, key, sizeof key)) return false; // chưa ai đụng tới bảng thì khỏi mở
    table_lock();
    for (u32 i = 1, top = *(u32 *)sync_mem; i <= top && !hit; i++) { Sync *s = sync_at(i); if (!s->type || strncmp(s->name, key, sizeof s->name)) continue; sync_prune(s); hit = s->type != 0; }
    table_unlock(); return hit;
}
// name NULL: đối tượng không tên nhưng được thừa kế. create = false: chỉ mở cái đang có
static u64 sync_open(Cpu *c, const char *name, u32 type, u32 param, u32 state, bool own, bool create, u32 access) {
    Sync *hit = NULL, *room = NULL; bool old = false; u32 err = 0;
    char key[S_KEY]; const u32 bad = name ? sync_name(name, key, sizeof key) : 0; if (bad) return fail(c, bad);
    if (name) { Obj *o = named_get(name); if (o) { obj_put(o); return fail(c, E_HANDLE); } } // tên đang thuộc về vùng nhớ hay đồng hồ
    table_lock();
    u32 *top = (u32 *)sync_mem; // ô 0 ghi số ô đã từng dùng
    for (u32 i = 1; i <= *top; i++) {
        Sync *s = sync_at(i);
        if (!s->type) { if (!room) room = s; continue; }
        if (!name || strncmp(s->name, key, sizeof s->name)) continue;
        sync_prune(s);
        if (s->type) { hit = s; break; }
        room = s; // chủ cũ đã chết hết
    }
    if (hit) { old = true; if (hit->type != type) err = E_HANDLE; else if (!obj_access_ok(hit, access)) err = 5; } // DACL chương trình đã đặt: từ chối
    else if (!create) err = E_NOFILE;
    else if (!room && *top < S_SLOTS - 1) room = sync_at(++*top);
    else if (!room) { for (u32 i = 1; i < S_SLOTS && !room; i++) { sync_prune(sync_at(i)); if (!sync_at(i)->type) room = sync_at(i); } if (!room) err = 1450; }
    if (!err && !hit) {
        hit = room; memset(hit, 0, 512); hit->type = type; hit->param = param; atomic_store(&hit->state, state);
        if (name) strcpy(hit->name, key);
        if (type == S_JOB) memset(job_data(hit), 0, sizeof(JobData));
        if (own) { atomic_store(&hit->owner_pid, (u32)getpid()); atomic_store(&hit->owner_tid, tid()); hit->depth = 1; }
    }
    if (!err && !sync_hold(hit, (u32)getpid(), 1)) err = E_MEMORY;
    table_unlock();
    if (err) return fail(c, err);
    u64 h = type == S_JOB ? job_handle(c, hit, access) : shared_handle(c, hit, access);
    if (h) set_err(c, old && create ? E_EXISTS : 0);
    return h;
}
static u32 sync_try(Sync *s) { // 0 lấy được, WAIT_ABANDONED lấy được mutex bị bỏ rơi, WAIT_TIMEOUT chưa được
    u32 v = atomic_load(&s->state);
    if (s->type == S_EVENT) return s->param ? v ? 0 : WAIT_TIMEOUT : v && atomic_compare_exchange_strong(&s->state, &v, 0) ? 0 : WAIT_TIMEOUT;
    if (s->type == S_SEMAPHORE) { while (v) if (atomic_compare_exchange_weak(&s->state, &v, v - 1)) return 0; return WAIT_TIMEOUT; }
    u32 pid = (u32)getpid(), me = tid(), r = 0;
    if (v) {
        u32 op = atomic_load(&s->owner_pid), ot = atomic_load(&s->owner_tid);
        if (op == pid && ot == me) { s->depth++; return 0; }
        if (!op || !ot || syscall(SYS_tgkill, op, ot, 0) == 0 || errno != ESRCH) return WAIT_TIMEOUT;
        if (!atomic_compare_exchange_strong(&s->owner_tid, &ot, me)) return WAIT_TIMEOUT; // chủ chết khi còn giữ
        r = WAIT_ABANDONED;
    } else { if (!atomic_compare_exchange_strong(&s->state, &v, 1)) return WAIT_TIMEOUT; atomic_store(&s->owner_tid, me); }
    atomic_store(&s->owner_pid, pid); s->depth = 1;
    return r;
}
static void sync_undo(Sync *s) { // trả lại thứ vừa lấy bằng sync_try
    if (s->type == S_EVENT) { if (!s->param) atomic_store(&s->state, 1); }
    else if (s->type == S_SEMAPHORE) atomic_fetch_add(&s->state, 1);
    else if (!--s->depth) { atomic_store(&s->owner_pid, 0); atomic_store(&s->owner_tid, 0); atomic_store(&s->state, 0); }
    if (atomic_load(&s->waiters)) futex_ring(&s->state, s->type == S_EVENT && s->param ? INT_MAX : 1);
}
enum { SLICE = 50000000 }; // chờ từng quãng 50 ms: để nhận APC, để thấy chủ mutex chết, và để không treo nếu lỡ một lần gọi dậy
static u32 sync_wait(Sync *s, i64 deadline, bool alertable) {
    for (;;) {
        u32 r = sync_try(s);
        if (r != WAIT_TIMEOUT) return r;
        if (wait_objs(0, NULL, false, 0, alertable) == WAIT_APC) return WAIT_APC;
        i64 now = now_ns(), until = now + SLICE;
        if (deadline >= 0) { if (now >= deadline) return WAIT_TIMEOUT; if (deadline < until) until = deadline; }
        atomic_fetch_add(&s->waiters, 1);
        u32 v = atomic_load(&s->state);
        if (s->type == S_MUTEX ? v : !v) futex_sleep(&s->state, v, until);
        atomic_fetch_sub(&s->waiters, 1);
    }
}
static u32 sync_set(Sync *s) {
    u32 old = atomic_exchange(&s->state, 1);
    if (atomic_load(&s->waiters)) futex_ring(&s->state, s->param ? INT_MAX : 1);
    return old;
}
bool shared_watch_auto(Obj *o) {
    Sync *s = ((Shared *)o)->s;
    return s->type == S_EVENT && !s->param;
}
bool shared_watch_take(Obj *o) {
    Sync *s = ((Shared *)o)->s;
    // Never acquire guest mutex ownership on a polling worker.
    return (s->type == S_EVENT || s->type == S_SEMAPHORE) && sync_try(s) != WAIT_TIMEOUT;
}
Obj *completion_event_get(u64 h) {
    Obj *o = handle_get(h, OBJ_ANY);
    if (o && (o->type == OBJ_EVENT || (o->type == OBJ_SHARED && ((Shared *)o)->s->type == S_EVENT))) return o;
    obj_put(o);
    return NULL;
}
void event_reset(Obj *o);
void completion_event_reset(Obj *o) {
    if (o->type == OBJ_EVENT) event_reset(o);
    else atomic_store(&((Shared *)o)->s->state, 0);
}
void completion_event_set(Obj *o) {
    if (o->type == OBJ_EVENT) event_set(o);
    else sync_set(((Shared *)o)->s);
}
void signal_handle(u64 h) { // bật event đứng sau handle, từ luồng nào cũng được
    Obj *o = completion_event_get(h);
    if (o) completion_event_set(o);
    obj_put(o);
}

// Chờ nhiều thứ mà trong đó có đối tượng chung: ngủ trên phần riêng, mỗi mili giây hỏi lại phần chung
static u32 mixed_wait(Cpu *c, u32 n, const u64 *h, bool all, i64 deadline, bool alertable) {
    Obj *o[64], *local[64]; int at[64], ln = 0; u32 got = 0, r = ~0u;
    if (!n || n > 64) { set_err(c, E_PARAM); return ~0u; }
    while (got < n && (o[got] = sync_handle(c, h[got], OBJ_ANY, 0x100000))) got++;
    if (got < n) goto out;
    if (all) for (u32 i = 1; i < n; i++) for (u32 j = 0; j < i; j++)
        if (o[i] == o[j] || (o[i]->type == OBJ_SHARED && o[j]->type == OBJ_SHARED && ((Shared *)o[i])->s == ((Shared *)o[j])->s)) {
            set_err(c, E_PARAM);
            goto out;
        }
    for (u32 i = 0; i < n; i++) if (o[i]->type != OBJ_SHARED) { at[ln] = (int)i; local[ln++] = o[i]; }
    for (;;) {
        if (!all) {
            for (u32 i = 0; i < n; i++) { u32 k = o[i]->type == OBJ_SHARED ? sync_try(((Shared *)o[i])->s) : wait_objs(1, &o[i], false, 0, false); if (k != WAIT_TIMEOUT) { r = k + i; goto out; } }
        } else {
            u32 i = 0, bits = 0, k;
            for (; i < n; i++) if (o[i]->type == OBJ_SHARED) { if ((k = sync_try(((Shared *)o[i])->s)) == WAIT_TIMEOUT) break; bits |= k; }
            if (i == n) { k = ln ? wait_objs(ln, local, true, 0, false) : 0; if (k != WAIT_TIMEOUT) { r = (k | bits) & WAIT_ABANDONED; goto out; } }
            while (i--) if (o[i]->type == OBJ_SHARED) sync_undo(((Shared *)o[i])->s);
        }
        i64 now = now_ns(), until = now + 1000000;
        if (deadline >= 0) { if (now >= deadline) { r = WAIT_TIMEOUT; goto out; } if (deadline < until) until = deadline; }
        u32 k = all ? wait_objs(0, NULL, false, until, alertable) : wait_objs(ln, local, false, until, alertable);
        if (k == WAIT_APC) { r = k; goto out; }
        if (!all && ln && k != WAIT_TIMEOUT) { r = (k & WAIT_ABANDONED) + (u32)at[k & 63]; goto out; }
    }
out:
    while (got) obj_put(o[--got]);
    return r;
}
static bool any_shared(u32 n, const u64 *h) { if (atomic_load_explicit(&shared_open, memory_order_relaxed)) for (u32 i = 0; i < n && i < 64; i++) { Shared *x = shared_get(h[i]); if (x) { obj_put(&x->o); return true; } } return false; }
static bool shared_allowed(Cpu *c, Shared *x, u64 h, u32 need) {
    Obj *o = sync_handle(c, h, OBJ_SHARED, need);
    bool ok = o == &x->o;
    obj_put(o);
    return ok;
}
static u32 one_wait(Cpu *c, Shared *x, u32 ms, bool alertable) {
    if (!shared_allowed(c, x, arg(c, 0), 0x100000)) { obj_put(&x->o); return ~0u; }
    u32 r = sync_wait(x->s, ms == ~0u ? -1 : ms ? now_ns() + ms * 1000000ll : 0, alertable); obj_put(&x->o); return r; }
F(WaitForSingleObject) { Shared *x = shared_get(arg(c, 0)); return x ? one_wait(c, x, U32(1), false) : NEXT(WaitForSingleObject); }
F(WaitForSingleObjectEx) { Shared *x = shared_get(arg(c, 0)); return x ? one_wait(c, x, U32(1), U32(2)) : NEXT(WaitForSingleObjectEx); }
F(WaitForMultipleObjects) { return any_shared(U32(0), P(u64, 1)) ? mixed_wait(c, U32(0), P(u64, 1), U32(2) && U32(0) > 1, deadline_ms(U32(3)), false) : NEXT(WaitForMultipleObjects); }
F(WaitForMultipleObjectsEx) { return any_shared(U32(0), P(u64, 1)) ? mixed_wait(c, U32(0), P(u64, 1), U32(2) && U32(0) > 1, deadline_ms(U32(3)), U32(4)) : NEXT(WaitForMultipleObjectsEx); }

static u64 shared_op_ex(Cpu *c, Shared *x, u32 type, int op, u32 *previous) {
    Sync *s = x->s; u64 r = 1;
    if (s->type != type) r = fail(c, E_HANDLE);
    else if (type != S_MUTEX && !shared_allowed(c, x, arg(c, 0), 2)) r = 0;
    else if (type == S_EVENT) {
        // Trả về giá trị ngay trước phép đổi, kể cả khi luồng chờ đã thức dậy.
        u32 old = op == 1 ? atomic_exchange(&s->state, 0) : sync_set(s);
        if (op == 2) { sched_yield(); atomic_store(&s->state, 0); }
        if (previous) *previous = old;
    }
    else if (type == S_MUTEX) { if (atomic_load(&s->owner_pid) != (u32)getpid() || atomic_load(&s->owner_tid) != tid() || !atomic_load(&s->state)) r = fail(c, E_NOTOWNER); else sync_undo(s); }
    else {
        u32 n = U32(1), v = atomic_load(&s->state);
        if ((i32)n <= 0) r = fail(c, E_PARAM);
        else for (;;) { if (n > s->param - v) { r = fail(c, E_POSTS); break; } if (atomic_compare_exchange_weak(&s->state, &v, v + n)) { if (P(u32, 2)) *P(u32, 2) = v; if (atomic_load(&s->waiters)) futex_ring(&s->state, (int)n); break; } }
    }
    obj_put(&x->o);
    return r;
}
static u64 shared_op(Cpu *c, Shared *x, u32 type, int op) {
    return shared_op_ex(c, x, type, op, NULL);
}
F(SetEvent) { Shared *x = shared_get(arg(c, 0)); return x ? shared_op(c, x, S_EVENT, 0) : NEXT(SetEvent); }
F(ResetEvent) { Shared *x = shared_get(arg(c, 0)); return x ? shared_op(c, x, S_EVENT, 1) : NEXT(ResetEvent); }
F(PulseEvent) { Shared *x = shared_get(arg(c, 0)); return x ? shared_op(c, x, S_EVENT, 2) : NEXT(PulseEvent); }
F(ReleaseMutex) { Shared *x = shared_get(arg(c, 0)); return x ? shared_op(c, x, S_MUTEX, 0) : NEXT(ReleaseMutex); }
F(ReleaseSemaphore) { Shared *x = shared_get(arg(c, 0)); return x ? shared_op(c, x, S_SEMAPHORE, 0) : NEXT(ReleaseSemaphore); }
// Lối vào của ntdll: đối tượng dùng chung giữa các tiến trình đi cùng một đường với bản kernel32, còn lại về nt_thread.c
static i64 nt_deadline(const i64 *t) { // đơn vị 100 ns; âm là tương đối, dương là giờ thật
    if (!t) return -1;
    if (*t <= 0) return now_ns() - *t * 100;
    struct timespec r; clock_gettime(CLOCK_REALTIME, &r); i64 left = *t - 116444736000000000ll - ((i64)r.tv_sec * 10000000 + r.tv_nsec / 100);
    return now_ns() + (left > 0 ? left * 100 : 0);
}
static u64 nt_result(Cpu *c, u64 ok) { return ok ? 0 : get_err(c) == E_ACCESS ? 0xC0000022u : *(u32 *)(c->gs + TEB_ERR) == E_NOTOWNER ? 0xC0000046u : *(u32 *)(c->gs + TEB_ERR) == E_POSTS ? 0xC0000047u : 0xC0000008u; }
#define NT_OP(n, type, op) F(n) { \
    Shared *x = shared_get(arg(c, 0)); \
    if (!x) return NEXT(n); \
    if (type == S_MUTEX && arg(c, 1)) *P(u32, 1) = 0; \
    return nt_result(c, shared_op_ex(c, x, type, op, type == S_EVENT ? P(u32, 1) : NULL)); \
}
NT_OP(NtSetEvent, S_EVENT, 0) NT_OP(NtPulseEvent, S_EVENT, 2) NT_OP(NtReleaseMutant, S_MUTEX, 0) NT_OP(NtReleaseSemaphore, S_SEMAPHORE, 0)
NT_OP(NtResetEvent, S_EVENT, 1)
F(NtClearEvent) { Shared *x = shared_get(arg(c, 0)); return x ? nt_result(c, shared_op(c, x, S_EVENT, 1)) : NEXT(NtClearEvent); }
static u64 nt_wait_code(Cpu *c, u32 r) {
    if (r != ~0u) return r == WAIT_TIMEOUT ? 0x102 : r;
    if (get_err(c) == E_PARAM) return 0xC000000D;
    return get_err(c) == E_ACCESS ? 0xC0000022 : 0xC0000008;
}
F(NtWaitForSingleObject) { Shared *x = shared_get(arg(c, 0)); if (!x) return NEXT(NtWaitForSingleObject); if (!shared_allowed(c, x, arg(c, 0), 0x100000)) { obj_put(&x->o); return 0xC0000022; } u32 r = sync_wait(x->s, nt_deadline(P(i64, 2)), U32(1) & 0xff); obj_put(&x->o); return nt_wait_code(c, r); }
F(NtWaitForMultipleObjects) { u32 n = U32(0); return any_shared(n, P(u64, 1)) ? nt_wait_code(c, (u32)mixed_wait(c, n, P(u64, 1), !(U32(2) & 0xff) && n > 1, nt_deadline(P(i64, 4)), U32(3) & 0xff)) : NEXT(NtWaitForMultipleObjects); }
F(SignalObjectAndWait) {
    Shared *a = shared_get(arg(c, 0)), *b = shared_get(arg(c, 1));
    if (!a && !b) return NEXT(SignalObjectAndWait);
    u64 h = arg(c, 0), g = arg(c, 1); u32 ms = U32(2), al = U32(3), type = a ? a->s->type : 0; u64 ok;
    obj_put((Obj *)b);
    if (a) { c->r[RDX] = 1; c->r[R8] = 0; ok = shared_op(c, a, type, 0); }
    else { Obj *o = handle_get(h, OBJ_ANY); int t = o ? o->type : 0; obj_put(o); c->r[RDX] = 1; c->r[R8] = 0; ok = t == OBJ_EVENT ? NEXT(SetEvent) : t == OBJ_MUTEX ? NEXT(ReleaseMutex) : t == OBJ_SEMAPHORE ? NEXT(ReleaseSemaphore) : fail(c, E_HANDLE); }
    c->r[RDX] = ms; c->r[R8] = al; c->r[RCX] = g;
    return ok ? f_WaitForSingleObjectEx(c) : ~0u;
}

// Tạo và mở. Không tên và không được thừa kế thì là việc riêng của tiến trình: nt_thread.c lo
static bool sa_inherit(u64 sa) { return sa && *(u32 *)(sa + 16); }
static u64 with_inherit(u64 h, u64 sa) { if (h && sa_inherit(sa)) handle_flag(h, 1); return h; }
#define MAKE(fn, W, name_i, type, param, state, own) \
    F(fn) { u64 sa = arg(c, 0); if (name_i == 1 && U32(2) & ~(type == S_MUTEX ? 1u : 3u)) return fail(c, E_PARAM); char *n = text_arg(c, name_i, W); \
        if ((!n || !*n) && !sa_inherit(sa) && !(type == S_EVENT && getenv("VIGIL_SHARED_EVENTS"))) { free(n); return NEXT(fn); } \
        if (!sync_ready()) { free(n); return NEXT(fn); } \
        u64 h = sync_open(c, n && *n ? n : NULL, type, param, state, own, true, name_i == 1 ? U32(3) : ~0u); free(n); return with_inherit(h, sa); }
MAKE(CreateEventW, true, 3, S_EVENT, U32(1) != 0, U32(2) != 0, false)
MAKE(CreateEventA, false, 3, S_EVENT, U32(1) != 0, U32(2) != 0, false)
MAKE(CreateEventExW, true, 1, S_EVENT, U32(2) & 1, U32(2) >> 1 & 1, false)
MAKE(CreateEventExA, false, 1, S_EVENT, U32(2) & 1, U32(2) >> 1 & 1, false)
MAKE(CreateMutexW, true, 2, S_MUTEX, 0, U32(1) != 0, U32(1) != 0)
MAKE(CreateMutexA, false, 2, S_MUTEX, 0, U32(1) != 0, U32(1) != 0)
MAKE(CreateMutexExW, true, 1, S_MUTEX, 0, U32(2) & 1, U32(2) & 1)
MAKE(CreateMutexExA, false, 1, S_MUTEX, 0, U32(2) & 1, U32(2) & 1)
static u64 make_semaphore(Cpu *c, int name_i, bool w, bool ex, ApiFn next) { // ex: (.., cờ = 0, quyền)
    if (ex && U32(4)) return fail(c, E_PARAM);
    char *n = text_arg(c, name_i, w); u64 sa = arg(c, 0);
    if (((!n || !*n) && !sa_inherit(sa)) || I32(2) <= 0 || I32(1) < 0 || I32(1) > I32(2) || !sync_ready()) { free(n); return next(c); }
    u64 h = sync_open(c, n && *n ? n : NULL, S_SEMAPHORE, U32(2), U32(1), false, true, ex ? U32(5) : ~0u); free(n);
    return with_inherit(h, sa);
}
#define SEM(fn, W) F(fn) { static ApiFn fn_; if (!fn_) fn_ = thread_api(#fn); return make_semaphore(c, 3, W, strstr(#fn, "Ex") != NULL, fn_); }
SEM(CreateSemaphoreW, true) SEM(CreateSemaphoreA, false) SEM(CreateSemaphoreExW, true) SEM(CreateSemaphoreExA, false)
#define OPEN(fn, W, type) F(fn) { char *n = text_arg(c, 2, W); if (!n || !sync_ready()) { free(n); return NEXT(fn); } u64 h = sync_open(c, n, type, 0, 0, false, false, U32(0)); free(n); if (h && U32(1)) handle_flag(h, 1); return h; }
OPEN(OpenEventW, true, S_EVENT) OPEN(OpenEventA, false, S_EVENT) OPEN(OpenMutexW, true, S_MUTEX) OPEN(OpenMutexA, false, S_MUTEX) OPEN(OpenSemaphoreW, true, S_SEMAPHORE) OPEN(OpenSemaphoreA, false, S_SEMAPHORE)

// Vùng nhớ có tên: tệp trong thư mục chạy. Ai còn mở thì giữ khóa đọc; không còn ai thì người tới sau làm lại từ đầu.
// Trả về fd, *size là cỡ. create: tạo nếu chưa có; *old báo là đã có. target khác NULL: vùng của một tệp thật
int named_section(const char *name, bool create, const char *target, u64 *size, u32 *prot, bool *old) {
    char p[PATH_MAX]; *old = false;
    if (!run_ready()) { errno = ENOSYS; return -1; }
    char key[S_KEY]; if (sync_name(name, key, sizeof key)) { errno = EINVAL; return -1; }
    run_path(p, sizeof(p), 'm', key, "");
    for (int turn = 0; turn < 8; turn++) {
        int fd = open(p, O_RDWR | O_CLOEXEC | (create ? O_CREAT : 0), 0600); struct stat a, b; u64 head[3];
        if (fd < 0) return -1;
        bool fresh = file_lock(fd, F_WRLCK, false); // được khóa ghi: không ai đang dùng
        if (fresh && !create) { unlink(p); close(fd); errno = ENOENT; return -1; }
        if (!fresh) file_lock(fd, F_RDLCK, true); // người tạo giữ khóa ghi tới khi viết xong đầu tệp
        if (stat(p, &a) || fstat(fd, &b) || a.st_ino != b.st_ino) { close(fd); continue; } // người khác vừa xóa
        if (fresh) {
            if (b.st_size) { unlink(p); close(fd); continue; } // của người đã chết: có thể vẫn còn ai đó ánh xạ, nên không cắt mà làm tệp mới
            // đầu tệp ghi cỡ, quyền và đường dẫn; dữ liệu bắt đầu sau 64 KB để vẫn thẳng hàng khi ánh xạ
            memset(head, 0, sizeof(head)); head[0] = *size; head[1] = *prot; head[2] = target != NULL;
            if (ftruncate(fd, (off_t)(0x10000 + (target ? 0 : (*size + 0xffff) & ~0xffffull))) || pwrite(fd, head, sizeof(head), 16) != sizeof(head) || (target && pwrite(fd, target, strlen(target) + 1, 64) < 0)) { int e = errno; unlink(p); close(fd); errno = e; return -1; }
            file_lock(fd, F_RDLCK, true);
        } else if (pread(fd, head, sizeof(head), 16) == sizeof(head) && head[0]) { *old = true; *size = head[0]; *prot = (u32)head[1]; }
        else { close(fd); nap(1000000); continue; }
        return fd;
    }
    errno = EBUSY; return -1;
}
void named_section_close(int fd, const char *name) { // đóng handle cuối của tiến trình này; không còn ai dùng thì tên biến mất
    char p[PATH_MAX]; struct stat a, b;
    char key[S_KEY]; if (sync_name(name, key, sizeof key)) return;
    run_path(p, sizeof(p), 'm', key, "");
    if (file_lock(fd, F_WRLCK, false) && !stat(p, &a) && !fstat(fd, &b) && a.st_ino == b.st_ino) unlink(p);
}
int named_section_file(int fd, char *path, size_t cap) { u64 t = 0; if (pread(fd, &t, 8, 32) != 8 || !t) return 0; ssize_t n = pread(fd, path, cap - 1, 64); if (n < 0) n = 0; path[n] = 0; return 1; } // 1: vùng của tệp thật

// ======== ống ========

// Đi kèm một File: ống có tên phía chủ (listen) hoặc phía khách. Kiểu thông điệp đặt 4 byte độ dài trước mỗi thông điệp.
typedef struct Pipe {
    char *name; bool server, message, read_message, nowait, overlapped, parted; int listen; u32 max, in, out;
    u32 left; bool have;                         // số byte còn lại của thông điệp đang đọc dở
    pthread_mutex_t r; sem_t w;                  // w: luồng ghi hộ có thể trả lại thay cho luồng đã gọi
    File *f; bool waiting; struct Pipe *wnext;   // waiting: bản này đang nghe, xếp hàng trong Listener. Giữ pipe_mu khi đụng tới
} Pipe;
// Bảng chung giữa chủ và khách, trong tệp cạnh socket: còn mấy bản đang nghe. Hết bản thì khách gặp ERROR_PIPE_BUSY như Windows
typedef struct { _Atomic i32 free, count; u32 access, timeout, max, message; } PipeCtl;
typedef struct Listener { struct Listener *next; int fd, refs, ctl_fd; u32 count, max, access; bool message; PipeCtl *ctl; Pipe *head; char path[108 + PATH_MAX], name[]; } Listener;
static Listener *listeners; static int op_bell = -1;
MUTEX(pipe_mu);
static Listener *listener_of(const char *n) { Listener *l = listeners; while (l && strcmp(l->name, n)) l = l->next; return l; }
static void pipe_pump(Listener *l) { // giao khách đang chờ cho các bản theo đúng thứ tự bắt đầu nghe
    bool any = false; int fd; u64 one = 1;
    while (l && l->head && (fd = accept4(l->fd, NULL, NULL, SOCK_CLOEXEC)) >= 0) {
        Pipe *p = l->head; l->head = p->wnext; p->waiting = p->have = false; p->left = 0; any = true;
        atomic_store((_Atomic int *)&p->f->fd, fd);
    }
    if (any && op_bell >= 0 && write(op_bell, &one, 8) < 0) {}
}
static void pipe_listen(Listener *l, Pipe *p) {
    if (p->waiting) return;
    Pipe **e = &l->head; while (*e) e = &(*e)->wnext;
    *e = p; p->wnext = NULL; p->waiting = true; p->parted = false;
    if (l->ctl) atomic_fetch_add(&l->ctl->free, 1);
}
static void pipe_unlisten(Listener *l, Pipe *p) { // khách đã giành chỗ mà chưa nối xong thì đợi một lát rồi cắt
    for (Pipe **e = &l->head; *e; e = &(*e)->wnext) if (*e == p) { *e = p->wnext; break; }
    p->waiting = false;
    if (!l->ctl) return;
    for (int turn = 0; turn < 50; turn++) {
        i32 v = atomic_load(&l->ctl->free);
        while (v > 0) if (atomic_compare_exchange_weak(&l->ctl->free, &v, v - 1)) return;
        int fd = accept4(l->fd, NULL, NULL, SOCK_CLOEXEC); if (fd >= 0) { close(fd); return; }
        nap(1000000);
    }
}
static int ctl_open(const char *n, bool create, PipeCtl **out) { // khóa đọc: còn chủ
    char p[PATH_MAX]; run_path(p, sizeof(p), 'n', n, ".i"); *out = NULL;
    if (create) unlink(p);
    int fd = open(p, O_RDWR | O_CLOEXEC | (create ? O_CREAT : 0), 0600); if (fd < 0) return -1;
    struct stat st;
    if ((create ? ftruncate(fd, 4096) : fstat(fd, &st) || st.st_size < 4096) || (*out = mmap(NULL, sizeof(PipeCtl), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0)) == MAP_FAILED) { *out = NULL; close(fd); return -1; }
    if (create) file_lock(fd, F_RDLCK, false);
    else if (file_lock(fd, F_WRLCK, false)) { munmap(*out, sizeof(PipeCtl)); *out = NULL; unlink(p); close(fd); return -1; } // chủ đã chết
    return fd;
}

static bool sock_name(struct sockaddr_un *a, socklen_t *len, const char *path) { // đường dẫn dài quá 108 byte thì đi vòng qua thư mục đã mở
    static int dir = -1; const char *file = strrchr(path, '/') + 1;
    memset(a, 0, sizeof(*a)); a->sun_family = AF_UNIX;
    if (strlen(path) < sizeof(a->sun_path)) strcpy(a->sun_path, path);
    else {
        if (dir < 0) { char d[PATH_MAX]; snprintf(d, sizeof(d), "%s/n", run_dir); dir = open(d, O_PATH | O_DIRECTORY | O_CLOEXEC); }
        if ((size_t)snprintf(a->sun_path, sizeof(a->sun_path), "/proc/self/fd/%d/%s", dir, file) >= sizeof(a->sun_path)) { errno = ENAMETOOLONG; return false; }
    }
    *len = (socklen_t)(offsetof(struct sockaddr_un, sun_path) + strlen(a->sun_path) + 1);
    return true;
}
// Có nơi SELinux không cho tạo tệp socket (adb shell trong /data/local/tmp): khi đó dùng tên trừu tượng cùng nội dung, không cần tệp.
static bool sock_abstract(struct sockaddr_un *a, socklen_t *len, const char *path) {
    size_t n = strlen(path), max = sizeof(a->sun_path) - 1; if (n > max) { path += n - max; n = max; } // phần cuối là tên đã băm hoặc tên ống, đủ phân biệt
    memset(a, 0, sizeof(*a)); a->sun_family = AF_UNIX; memcpy(a->sun_path + 1, path, n);
    *len = (socklen_t)(offsetof(struct sockaddr_un, sun_path) + 1 + n); return true;
}
static int sock_bind(int fd, const char *path) {
    struct sockaddr_un a; socklen_t len;
    if (!sock_name(&a, &len, path)) return -1;
    if (!bind(fd, (void *)&a, len)) return 0;
    if (errno != EACCES && errno != EPERM) return -1;
    sock_abstract(&a, &len, path); if (bind(fd, (void *)&a, len)) return -1;
    int mark = open(path, O_WRONLY | O_CREAT | O_CLOEXEC, 0600); if (mark >= 0) close(mark); // WaitNamedPipe và lượt liệt kê tìm ống bằng tệp
    return 0;
}
static int sock_connect(int fd, const char *path) { // errno là của lượt đầu nếu cả hai lượt đều không thấy ai
    struct sockaddr_un a; socklen_t len;
    if (!sock_name(&a, &len, path)) return -1;
    if (!connect(fd, (void *)&a, len)) return 0;
    int e = errno; if (e != ECONNREFUSED && e != ENOENT && e != EACCES && e != EPERM) return -1; // tệp đánh dấu báo ECONNREFUSED
    sock_abstract(&a, &len, path); if (!connect(fd, (void *)&a, len)) return 0;
    if (errno == ECONNREFUSED) errno = e; // tên trừu tượng không có chủ cũng báo như vậy
    return -1;
}
// Cho máy chủ driver (nt_driver*.c): cùng thư mục, cùng cách nối
bool run_name(char *out, size_t cap, const char *name, const char *tail);
bool run_name(char *out, size_t cap, const char *name, const char *tail) { if (!run_ready()) return false; run_path(out, cap, 'n', name, tail); return true; }
int run_sock(const char *path, bool serve);
int run_sock(const char *path, bool serve) {
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0); if (fd < 0) return -1;
    if (serve) unlink(path);
    if (serve ? !sock_bind(fd, path) && !listen(fd, 64) : !sock_connect(fd, path)) return fd;
    close(fd); return -1;
}
const char *pipe_name(const char *p) { // phần sau "\\.\pipe\", NULL nếu không phải ống
    if ((p[0] != '\\' && p[0] != '/') || (p[1] != '\\' && p[1] != '/')) return NULL;
    const char *s = p + 2; size_t n = strcspn(s, "\\/");
    bool local = (n == 1 && (*s == '.' || *s == '?')) || !strncasecmp(s, "localhost", 9) || !strncasecmp(s, "VIGIL", 5);
    if (!local || !s[n] || strncasecmp(s + n + 1, "pipe", 4) || (s[n + 5] != '\\' && s[n + 5] != '/') || !s[n + 6]) return NULL;
    return s + n + 6;
}
static void lower(char *s) { for (; *s; s++) if (*s >= 'A' && *s <= 'Z') *s += 32; }
static u64 pipe_handle(Cpu *c, int fd, u32 access, u32 flags, Pipe *p) {
    pthread_mutex_init(&p->r, NULL); sem_init(&p->w, 0, 1);
    p->overlapped = flags & 0x40000000;
    Obj *o = file_obj(fd, access, flags, p, NULL); p->f = (File *)o;
    if (p->server) { LOCK(pipe_mu); Listener *l = listener_of(p->name); if (l) pipe_listen(l, p); UNLOCK(pipe_mu); }
    u64 h = handle_new(o); if (!h) obj_put(o);
    return h ? h : fail(c, E_MEMORY);
}
static int pipe_connect(const char *name, u32 access, bool *message, u32 *err) {
    char n[300], p[PATH_MAX]; PipeCtl *ctl; int cfd, fd = -1;
    snprintf(n, sizeof(n), "%s", name); lower(n);
    *err = E_NOFILE;
    if (!run_ready()) return -1;
    if ((cfd = ctl_open(n, false, &ctl)) >= 0) {
        bool rd = access & 0x90000001u, wr = access & 0x50000002u; i32 v = atomic_load(&ctl->free);
        if ((rd && !(ctl->access & 2)) || (wr && !(ctl->access & 1))) { *err = E_ACCESS; v = 0; }
        else { while (v > 0 && !atomic_compare_exchange_weak(&ctl->free, &v, v - 1)) {} if (v <= 0) *err = E_PIPEBUSY; }
        close(cfd);
        if (v <= 0) { munmap(ctl, sizeof(*ctl)); return -1; }
    }
    for (int k = 0; k < 2; k++) {
        run_path(p, sizeof(p), 'n', n, k ? ".b" : ".m");
        fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
        if (fd < 0) break;
        if (!sock_connect(fd, p)) { *message = !k; break; }
        if (errno == EAGAIN) *err = E_PIPEBUSY;
        if (errno == ECONNREFUSED) unlink(p); // chủ ống đã chết mà không kịp dọn
        close(fd); fd = -1;
    }
    if (ctl) { if (fd < 0) atomic_fetch_add(&ctl->free, 1); munmap(ctl, sizeof(*ctl)); }
    return fd;
}
u64 pipe_open(Cpu *c, const char *name, u32 access, u32 flags) { // CreateFile("\\.\pipe\...")
    bool message; u32 e; int fd = pipe_connect(name, access, &message, &e);
    if (fd < 0) { set_err(c, e); return BAD; }
    Pipe *p = calloc(1, sizeof(*p));
    if (!p) die("hết bộ nhớ");
    p->message = message; p->listen = -1; p->max = 255; p->name = strdup(name);
    u64 h = pipe_handle(c, fd, access, flags, p);
    set_err(c, 0);
    return h ? h : BAD;
}
static u64 create_pipe(Cpu *c, bool w) {
    char *full = text_arg(c, 0, w), path[PATH_MAX]; const char *name = full ? pipe_name(full) : NULL; u32 open_mode = U32(1), mode = U32(2), max = U32(3), err = 0;
    if (!name || strlen(name) > 256) { free(full); set_err(c, E_NAME); return BAD; }
    if (!(open_mode & 3) || !max || max > 255 || (mode & 6) == 2) { // đọc theo thông điệp thì ống phải là kiểu thông điệp
        free(full); set_err(c, E_PARAM); return BAD; }
    char n[300]; snprintf(n, sizeof(n), "%s", name); lower(n);
    LOCK(pipe_mu);
    Listener *l = listener_of(n); PipeCtl *ctl;
    if (l) { if (l->count >= l->max) err = E_PIPEBUSY; else if ((open_mode & 0x80000) || l->access != (open_mode & 3)) err = E_ACCESS; }
    else if (!run_ready()) err = E_NOTSUPPORTED;
    else {
        int other = ctl_open(n, false, &ctl); // tiến trình khác đang giữ tên này
        if (other >= 0) { err = open_mode & 0x80000 ? E_ACCESS : E_PIPEBUSY; munmap(ctl, sizeof(*ctl)); close(other); }
        else {
            run_path(path, sizeof(path), 'n', n, mode & 4 ? ".b" : ".m"); unlink(path); // tên cũ của chủ đã chết, kiểu khác
            run_path(path, sizeof(path), 'n', n, mode & 4 ? ".m" : ".b"); unlink(path);
            int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
            if (fd < 0 || sock_bind(fd, path) || listen(fd, 255)) { err = errno_to_win(errno); if (fd >= 0) close(fd); }
            else {
                l = calloc(1, sizeof(*l) + strlen(n) + 1); if (!l) die("hết bộ nhớ");
                l->fd = fd; l->max = max; l->message = mode & 4; l->access = open_mode & 3; strcpy(l->name, n); snprintf(l->path, sizeof(l->path), "%s", path);
                l->ctl_fd = ctl_open(n, true, &l->ctl);
                if (l->ctl) { l->ctl->access = l->access; l->ctl->timeout = U32(6); l->ctl->max = max; l->ctl->message = l->message; }
                l->next = listeners; listeners = l;
            }
        }
    }
    Pipe *p = NULL;
    if (!err) { l->count++; l->refs++; if (l->ctl) atomic_fetch_add(&l->ctl->count, 1); p = calloc(1, sizeof(*p)); if (!p) die("hết bộ nhớ"); p->server = true; p->message = l->message; p->read_message = mode & 2; p->nowait = mode & 1; p->listen = fcntl(l->fd, F_DUPFD_CLOEXEC, 3); p->max = max; p->out = U32(4); p->in = U32(5); p->name = strdup(n); }
    UNLOCK(pipe_mu);
    free(full);
    if (err) { set_err(c, err); return BAD; }
    u64 h = pipe_handle(c, -1, (open_mode & 1 ? 0x80000000u : 0) | (open_mode & 2 ? 0x40000000u : 0), open_mode, p);
    if (h && sa_inherit(arg(c, 7))) handle_flag(h, 1);
    set_err(c, 0);
    return h ? h : BAD;
}
F(CreateNamedPipeA) { return create_pipe(c, false); }
F(CreateNamedPipeW) { return create_pipe(c, true); }
void pipe_destroy(Pipe *p) {
    if (p->server && p->listen >= 0) {
        LOCK(pipe_mu);
        for (Listener **q = &listeners; *q; q = &(*q)->next) if (!strcmp((*q)->name, p->name)) {
            Listener *l = *q; l->count--;
            if (p->waiting) pipe_unlisten(l, p);
            if (l->ctl) atomic_fetch_sub(&l->ctl->count, 1);
            if (!--l->refs) {
                char ctl[PATH_MAX]; run_path(ctl, sizeof(ctl), 'n', l->name, ".i");
                *q = l->next; if (l->ctl) { unlink(ctl); munmap(l->ctl, sizeof(*l->ctl)); close(l->ctl_fd); }
                unlink(l->path); close(l->fd); free(l);
            }
            break;
        }
        UNLOCK(pipe_mu);
        close(p->listen);
    }
    pthread_mutex_destroy(&p->r); sem_destroy(&p->w);
    free(p->name); free(p);
}

static ssize_t full_io(int fd, void *b, size_t n, bool wr) { // đủ n byte, hoặc ít hơn nếu đầu kia đóng
    size_t k = 0;
    while (k < n) { ssize_t r = wr ? send(fd, (u8 *)b + k, n - k, MSG_NOSIGNAL) : read(fd, (u8 *)b + k, n - k); if (r < 0) { if (errno == EINTR) continue; if (errno == ENOTSOCK && wr) { r = write(fd, (u8 *)b + k, n - k); if (r < 0) return -1; } else return -1; } if (!r) break; k += (size_t)r; }
    return (ssize_t)k;
}
// Đọc hoặc ghi một lượt, chờ nếu cần. Trả về mã lỗi Windows
static u32 pipe_io(File *f, void *buf, u32 n, u32 *done, bool wr) {
    Pipe *p = f->pipe; int fd = f->fd; u32 err = 0; ssize_t r = 0;
    *done = 0;
    if (fd < 0) return p->server && !p->parted ? E_LISTENING : E_NOTCONNECTED;
    if (wr) {
        while (sem_wait(&p->w)) {}
        if (p->message && full_io(fd, &n, 4, true) != 4) err = E_NODATA;
        if (!err && (r = full_io(fd, buf, n, true)) != (ssize_t)n) err = E_NODATA;
        sem_post(&p->w);
        if (r > 0) *done = (u32)r;
        return err;
    }
    LOCK(p->r);
    for (;;) {
        if (p->message && !p->have) {
            if (*done || r < 0) { u32 k; if (recv(fd, &k, 4, MSG_PEEK | MSG_DONTWAIT) != 4) break; } // đã có dữ liệu: chỉ nối thêm thứ sẵn có
            if (full_io(fd, &p->left, 4, false) != 4) { if (!*done) err = E_BROKENPIPE; break; }
            p->have = true;
        }
        u32 want = p->message && p->left < n - *done ? p->left : n - *done;
        if (want || !p->message) {
            u8 *at = (u8 *)buf + *done;
            if (p->read_message) r = full_io(fd, at, want, false); else do r = read(fd, at, want); while (r < 0 && errno == EINTR);
            if (r < 0 && errno == EFAULT) { void *t = malloc(want); if (t) { r = read(fd, t, want); if (r > 0) memcpy(at, t, (size_t)r); free(t); } }
            if (r <= 0 && want) { if (!*done) err = E_BROKENPIPE; break; }
        }
        if (r > 0) *done += (u32)r;
        if (!p->message) break;
        p->left -= r > 0 ? (u32)r : 0;
        if (!p->left) p->have = false; else if (p->read_message) err = E_MOREDATA;
        if (p->read_message || *done >= n) break;                // đọc kiểu byte trên ống thông điệp: các thông điệp nối liền nhau
        if (!*done) r = -1;
    }
    UNLOCK(p->r);
    return err;
}
static bool readable(File *f) { Pipe *p = f->pipe; if (p->message && p->have) return true; struct pollfd q = { f->fd, POLLIN, 0 }; return f->fd < 0 || poll(&q, 1, 0) > 0; }

// Việc chưa xong của handle mở với OVERLAPPED: một luồng canh mọi fd rồi báo xong như nhân Windows
typedef struct IoOp { struct IoOp *next; File *f; void *buf; u32 n; u64 ov; int kind; u64 id; } IoOp; // kind: 0 đọc, 1 ghi, 2 chờ khách
static IoOp *ops; static u64 op_id;
MUTEX(op_mu);
static bool pipe_take(File *f) { // nhận khách nếu đã có người nối vào; true: đang có khách
    if (f->fd >= 0 || !f->pipe->waiting) return f->fd >= 0;
    LOCK(pipe_mu); pipe_pump(listener_of(f->pipe->name)); UNLOCK(pipe_mu);
    return f->fd >= 0;
}
static void op_finish(IoOp *o, u32 err, u32 n) { io_done(o->f, o->ov, err, n); obj_put(&o->f->o); free(o); }
static void *op_main(void *u) {
    extern void role_worker(void) __attribute__((weak)); if (role_worker) role_worker();
    (void)u;
    for (;;) {
        struct pollfd q[256]; u64 ids[256]; int n = 1;
        q[0] = (struct pollfd){ op_bell, POLLIN, 0 };
        LOCK(op_mu); for (IoOp *o = ops; o && n < 256; o = o->next, n++) { ids[n] = o->id; q[n] = (struct pollfd){ o->kind == 2 ? o->f->pipe->listen : o->f->fd, o->kind == 1 ? POLLOUT : POLLIN, 0 }; } UNLOCK(op_mu);
        if (poll(q, (nfds_t)n, -1) < 0) continue;
        if (q[0].revents) { u64 v; if (read(op_bell, &v, 8) < 0) {} }
        for (;;) { // khách có thể do luồng khác nhận hộ, nên xét mọi việc chờ khách sau mỗi lần thức
            IoOp *hit = NULL;
            LOCK(op_mu); for (IoOp **p = &ops; *p && !hit; ) if ((*p)->kind == 2 && (pipe_take((*p)->f) || !(*p)->f->pipe->waiting)) { hit = *p; *p = hit->next; } else p = &(*p)->next; UNLOCK(op_mu);
            if (!hit) break;
            op_finish(hit, hit->f->fd >= 0 ? 0 : E_NOTCONNECTED, 0);
        }
        for (int i = 1; i < n; i++) if (q[i].revents) {
            IoOp *hit = NULL, *first = NULL;
            LOCK(op_mu); // việc đọc của cùng một ống xong theo đúng thứ tự gọi
            // Trong lúc poll, pipe_cancel có thể đã giải phóng và tái dùng địa chỉ cũ.
            for (hit = ops; hit && hit->id != ids[i]; hit = hit->next) {}
            if (hit && hit->kind == 2) hit = NULL;
            if (hit) for (first = ops; first != hit; first = first->next)
                if (first->kind == hit->kind && first->f == hit->f) break;
            if (hit == first && hit) for (IoOp **p = &ops; *p; p = &(*p)->next) if (*p == hit) { *p = hit->next; break; }
            UNLOCK(op_mu);
            if (!hit || hit != first) continue;
            u32 done = 0, err = pipe_io(hit->f, hit->buf, hit->n, &done, hit->kind == 1);
            op_finish(hit, err, done);
        }
    }
    return NULL;
}
static u64 op_queue(Cpu *c, File *f, int kind, void *buf, u32 n, Ov *ov) { // trả FALSE và ERROR_IO_PENDING
    IoOp *o = calloc(1, sizeof(*o)); u64 one = 1;
    if (!o) return fail(c, E_MEMORY);
    ov->bytes = 0; atomic_store((_Atomic u64 *)&ov->internal, 0x103);
    if (ov->event & ~1ull) { Cpu t = *c; t.r[RCX] = ov->event & ~1ull; f_ResetEvent(&t); }
    obj_ref(&f->o);
    LOCK(op_mu);
    *o = (IoOp){ NULL, f, buf, n, (u64)ov, kind, ++op_id };
    if (op_bell < 0) {
        pthread_t t; pthread_attr_t a; op_bell = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
        pthread_attr_init(&a); pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED); pthread_attr_setstacksize(&a, 256 << 10);
        role_create(&t, &a, op_main, NULL); pthread_attr_destroy(&a);
    }
    IoOp **e = &ops; while (*e) e = &(*e)->next;
    *e = o;
    UNLOCK(op_mu);
    if (write(op_bell, &one, 8) < 0) {}
    return fail(c, E_PENDING);
}
static bool op_waiting(File *f, int kind) { bool r = false; LOCK(op_mu); for (IoOp *o = ops; o; o = o->next) r |= o->f == f && o->kind == kind; UNLOCK(op_mu); return r; }
int pipe_cancel(File *f, u64 ov) { // số việc đã hủy; ov 0 là tất cả
    IoOp *hit = NULL; int n = 0; u64 one = 1;
    LOCK(op_mu);
    for (IoOp **p = &ops; *p;) if ((*p)->f == f && (!ov || (*p)->ov == ov)) { IoOp *o = *p; *p = o->next; o->next = hit; hit = o; } else p = &(*p)->next;
    UNLOCK(op_mu);
    for (IoOp *o; (o = hit); n++) { hit = o->next; op_finish(o, E_ABORTED, 0); }
    if (n && write(op_bell, &one, 8) < 0) {}
    return n;
}
// Ghi OVERLAPPED: gửi được bao nhiêu hay bấy nhiêu, phần còn lại giao cho một luồng riêng để người gọi không bị giữ
typedef struct { File *f; u8 *data; size_t n, sent; u64 ov; u32 total; } Rest;
static void *write_rest(void *a) {
    extern void role_worker(void) __attribute__((weak)); if (role_worker) role_worker();
    Rest *r = a; ssize_t k = full_io(r->f->fd, r->data + r->sent, r->n - r->sent, true);
    sem_post(&r->f->pipe->w);
    bool ok = k == (ssize_t)(r->n - r->sent);
    io_done(r->f, r->ov, ok ? 0 : E_NODATA, ok ? r->total : 0);
    obj_put(&r->f->o); free(r->data); free(r);
    return NULL;
}
static u64 pipe_write_async(Cpu *c, File *f, const void *buf, u32 n, u32 *got, Ov *ov) {
    Rest *r = calloc(1, sizeof(*r)); size_t head = f->pipe->message ? 4 : 0;
    if (!r || !(r->data = malloc(n + head + 1))) { free(r); return fail(c, E_MEMORY); }
    if (head) memcpy(r->data, &n, 4);
    memcpy(r->data + head, buf, n);
    r->f = f; r->n = n + head; r->ov = (u64)ov; r->total = n;
    ov->bytes = 0; atomic_store((_Atomic u64 *)&ov->internal, 0x103);
    while (sem_wait(&f->pipe->w)) {}
    while (r->sent < r->n) { ssize_t k = send(f->fd, r->data + r->sent, r->n - r->sent, MSG_NOSIGNAL | MSG_DONTWAIT); if (k > 0) r->sent += (size_t)k; else if (errno != EINTR) break; }
    if (r->sent == r->n || errno != EAGAIN) {
        bool ok = r->sent == r->n; sem_post(&f->pipe->w); free(r->data); free(r);
        // A synchronous rejection transfers no ownership of OVERLAPPED.
        // Windows leaves Internal pending and posts no completion packet.
        if (!ok) return fail(c, E_NODATA);
        io_done(f, (u64)ov, 0, n);
        if (got) *got = n;
        return 1;
    }
    if (ov->event & ~1ull) { Cpu t = *c; t.r[RCX] = ov->event & ~1ull; f_ResetEvent(&t); }
    obj_ref(&f->o);
    pthread_t t; pthread_attr_t a; pthread_attr_init(&a); pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED); pthread_attr_setstacksize(&a, 256 << 10);
    if (role_create(&t, &a, write_rest, r)) write_rest(r);
    pthread_attr_destroy(&a);
    return fail(c, E_PENDING);
}
static void pipe_late(File *f) { if (f->fd < 0) pipe_take(f); } // khách đã vào mà chủ chưa gọi ConnectNamedPipe: Windows coi như đã nối
u64 pipe_rw(Cpu *c, File *f, void *buf, u32 n, u32 *got, Ov *ov, bool wr) {
    pipe_late(f);
    u32 done = 0, err;
    if (f->fd >= 0 && !wr && f->pipe->nowait && !readable(f)) return fail(c, E_NODATA);
    if (ov && f->pipe->overlapped && f->fd >= 0) {
        if (wr) return pipe_write_async(c, f, buf, n, got, ov);
        if (!readable(f) || op_waiting(f, 0)) return op_queue(c, f, 0, buf, n, ov);
    }
    err = pipe_io(f, buf, n, &done, wr);
    if (got) *got = done;
    if (ov && (!err || err == E_MOREDATA)) io_done(f, (u64)ov, err, done); else if (ov) { ov->bytes = done; atomic_store_explicit((_Atomic u64 *)&ov->internal, 0xC000014B, memory_order_release); }
    return err ? fail(c, err) : 1;
}
static File *pipe_get(Cpu *c, u64 h) { File *f = (File *)handle_get(h, OBJ_FILE); if (f && !f->pipe) { obj_put(&f->o); set_err(c, E_HANDLE); return NULL; } return f; }
// Ống không tên lúc đầu chỉ là một fd. Khi chương trình đổi cách đọc hay ngắt nó thì gắn thêm phần trạng thái; đầu đọc là phía chủ
static File *pipe_adopt(Cpu *c, u64 h) {
    File *f = (File *)handle_get(h, OBJ_FILE); if (!f || f->pipe) return f;
    if (f->type != 3) { obj_put(&f->o); set_err(c, E_HANDLE); return NULL; }
    Pipe *p = calloc(1, sizeof(*p)); if (!p) die("hết bộ nhớ");
    pthread_mutex_init(&p->r, NULL); sem_init(&p->w, 0, 1); p->listen = -1; p->max = 1; p->server = !(f->access & 2) && (f->access & 1); p->name = strdup(""); p->f = f;
    LOCK(pipe_mu); if (!f->pipe) { f->pipe = p; p = NULL; } UNLOCK(pipe_mu);
    if (p) pipe_destroy(p);
    return f;
}
static bool peer_gone(File *f) { struct pollfd q = { f->fd, 0, 0 }; return poll(&q, 1, 0) > 0 && (q.revents & POLLHUP); }
F(ConnectNamedPipe) {
    File *f = pipe_adopt(c, arg(c, 0)); Ov *ov = P(Ov, 1); u64 r; Listener *l;
    if (!f) return 0;
    Pipe *p = f->pipe;
    if (!p->server) r = fail(c, 1);
    else if (pipe_take(f)) r = fail(c, peer_gone(f) ? E_NODATA : E_PIPECONNECTED);
    else if (p->listen < 0) r = fail(c, E_NOTCONNECTED);
    else {
        bool fresh = !p->waiting;
        LOCK(pipe_mu); if ((l = listener_of(p->name))) pipe_listen(l, p); UNLOCK(pipe_mu);
        if (ov && p->overlapped) r = op_queue(c, f, 2, NULL, 0, ov);
        else if (p->nowait) r = fresh ? 1 : fail(c, E_LISTENING);
        else {
            struct pollfd q = { p->listen, POLLIN, 0 };
            while (!pipe_take(f) && p->waiting) { if (poll(&q, 1, 50) <= 0) wait_objs(0, NULL, false, 0, false); }
            r = f->fd >= 0 ? 1 : fail(c, E_NOTCONNECTED);
        }
    }
    obj_put(&f->o);
    return r;
}
F(DisconnectNamedPipe) {
    File *f = pipe_adopt(c, arg(c, 0)); if (!f) return 0;
    Pipe *p = f->pipe; Listener *l;
    if (!p->server) { obj_put(&f->o); return fail(c, 1); }
    pipe_take(f); pipe_cancel(f, 0);
    LOCK(pipe_mu); bool was = p->waiting; if (was && (l = listener_of(p->name))) pipe_unlisten(l, p); UNLOCK(pipe_mu);
    int fd = atomic_exchange((_Atomic int *)&f->fd, -1);
    if (fd >= 0) { shutdown(fd, SHUT_RDWR); close(fd); }
    bool ok = was || fd >= 0; p->parted = true; p->have = false; p->left = 0;
    obj_put(&f->o);
    return ok ? 1 : fail(c, E_NOTCONNECTED);
}
static u64 wait_pipe(Cpu *c, bool w) { // có bản đang nghe là được; bận thì đợi tới hạn
    char *full = text_arg(c, 0, w), n[300], p[PATH_MAX]; const char *name = full ? pipe_name(full) : NULL; struct stat s; u32 err = name ? E_NOFILE : E_NAME, ms = U32(1); i64 end = 0;
    if (name && run_ready()) for (snprintf(n, sizeof(n), "%s", name), lower(n);;) {
        PipeCtl *ctl; int fd = ctl_open(n, false, &ctl);
        if (fd < 0) { for (int k = 0; k < 2 && err; k++) { run_path(p, sizeof(p), 'n', n, k ? ".b" : ".m"); if (!stat(p, &s)) err = 0; } break; } // driver và chủ không có bảng
        if (!ms) ms = ctl->timeout ? ctl->timeout : 50;
        if (!end) end = ms == ~0u ? -1 : now_ns() + ms * 1000000ll;
        bool ok = atomic_load(&ctl->free) > 0; munmap(ctl, sizeof(*ctl)); close(fd);
        if (ok) { err = 0; break; }
        if (end > 0 && now_ns() >= end) { err = 121; break; }    // ERROR_SEM_TIMEOUT
        wait_objs(0, NULL, false, deadline_ms(2), false);
    }
    free(full);
    return err ? fail(c, err) : 1;
}
F(WaitNamedPipeA) { return wait_pipe(c, false); }
F(WaitNamedPipeW) { return wait_pipe(c, true); }
F(PeekNamedPipe) { // dùng được cho cả ống không tên
    File *f = (File *)handle_get(arg(c, 0), OBJ_FILE); void *buf = P(void, 1); u32 cap = U32(2), n = 0, left = 0, err = 0; int avail = 0;
    if (!f) return 0;
    if (!(f->access & 1)) { obj_put(&f->o); set_err(c, 5); return 0; }
    if (f->pipe) pipe_late(f);
    if (f->fd < 0) err = E_BADPIPE;
    else if (ioctl(f->fd, FIONREAD, &avail)) err = 1;
    else {
        Pipe *p = f->pipe; struct pollfd q = { f->fd, POLLIN, 0 };
        if (!avail && !(p && p->have) && poll(&q, 1, 0) > 0 && (q.revents & (POLLHUP | POLLIN))) err = E_BROKENPIPE;
        else if (p && p->message) { // xem trong một thông điệp, nhưng đếm byte của mọi thông điệp đang chờ
            size_t have = (size_t)avail, at = 0; u32 len = p->left, sum = 0; u8 *t = malloc(have + 1);
            ssize_t k = t && have ? recv(f->fd, t, have, MSG_PEEK | MSG_DONTWAIT) : 0; have = k > 0 ? (size_t)k : 0;
            if (!p->have) { len = 0; if (have >= 4) memcpy(&len, t, 4), at = 4; }
            size_t here = have - at < len ? have - at : len; sum = (u32)here;
            if (buf) memcpy(buf, t + at, n = cap < here ? cap : (u32)here);
            for (size_t i = at + here; i + 4 <= have;) { u32 z; memcpy(&z, t + i, 4); i += 4; if (z > have - i) z = (u32)(have - i); sum += z; i += z; }
            avail = (int)sum; left = len - n; free(t);
        } else { if (buf && cap && avail) { ssize_t k = recv(f->fd, buf, cap, MSG_PEEK | MSG_DONTWAIT); if (k > 0) n = (u32)k; } left = 0u - n; } // ống byte: Windows trả hiệu âm này
    }
    obj_put(&f->o);
    if (err) return fail(c, err);
    if (P(u32, 3)) *P(u32, 3) = n;
    if (P(u32, 4)) *P(u32, 4) = (u32)avail;
    if (P(u32, 5)) *P(u32, 5) = left;
    return 1;
}
F(SetNamedPipeHandleState) {
    File *f = pipe_adopt(c, arg(c, 0)); if (!f) return 0;
    if (P(u32, 1)) { u32 m = *P(u32, 1); if ((m & ~3u) || ((m & 2) && !f->pipe->message)) { obj_put(&f->o); return fail(c, E_PARAM); } f->pipe->read_message = m & 2; f->pipe->nowait = m & 1; }
    obj_put(&f->o); return 1;
}
static u64 pipe_state(Cpu *c, bool w) {
    File *f = pipe_adopt(c, arg(c, 0)); u32 count = 1; if (!f) return 0;
    if (f->pipe->server) { LOCK(pipe_mu); Listener *l = listener_of(f->pipe->name); if (l) count = l->count; UNLOCK(pipe_mu); }
    if (P(u32, 1)) *P(u32, 1) = (f->pipe->read_message ? 2 : 0) | f->pipe->nowait;
    if (P(u32, 2)) *P(u32, 2) = count;
    if (P(u32, 3)) *P(u32, 3) = 0;
    if (P(u32, 4)) *P(u32, 4) = 0;
    if (P(void, 5) && U32(6)) { if (w) a2w("vigil", -1, P(u16, 5), U32(6)); else snprintf(P(char, 5), U32(6), "vigil"); }
    obj_put(&f->o); return 1;
}
F(GetNamedPipeHandleStateA) { return pipe_state(c, false); }
F(GetNamedPipeHandleStateW) { return pipe_state(c, true); }
F(GetNamedPipeInfo) {
    File *f = (File *)handle_get(arg(c, 0), OBJ_FILE); if (!f) return 0;
    Pipe *p = f->pipe;
    if (f->type != 3) { obj_put(&f->o); return fail(c, E_HANDLE); }
    if (P(u32, 1)) *P(u32, 1) = p ? (p->server ? 1u : 0) | (p->message ? 4u : 0) : (f->access & 3) == 1;
    if (P(u32, 2)) *P(u32, 2) = p && p->out ? p->out : 4096;
    if (P(u32, 3)) *P(u32, 3) = p && p->in ? p->in : 4096;
    if (P(u32, 4)) *P(u32, 4) = p ? p->max : 1;
    obj_put(&f->o);
    return 1;
}
static u64 peer(Cpu *c) {
    File *f = pipe_get(c, arg(c, 0)); struct ucred u = { 0 }; socklen_t n = sizeof(u); if (!f) return 0;
    int r = f->fd < 0 ? -1 : getsockopt(f->fd, SOL_SOCKET, SO_PEERCRED, &u, &n); obj_put(&f->o);
    if (r) return fail(c, E_NOTCONNECTED);
    *P(u32, 1) = (u32)u.pid; return 1;
}
F(GetNamedPipeClientProcessId) { return peer(c); }
F(GetNamedPipeServerProcessId) { return peer(c); }
F(GetNamedPipeClientSessionId) { *P(u32, 1) = 1; return 1; }
F(GetNamedPipeServerSessionId) { *P(u32, 1) = 1; return 1; }
F(ImpersonateNamedPipeClient) { return 1; } // mọi tiến trình cùng một người dùng
F(TransactNamedPipe) {
    File *f = pipe_get(c, arg(c, 0)); u32 done = 0, err; if (!f) return 0;
    if (!f->pipe->message || !f->pipe->read_message) { obj_put(&f->o); return fail(c, E_BADPIPE); }
    int unread = 0; if (f->pipe->have || (f->fd >= 0 && !ioctl(f->fd, FIONREAD, &unread) && unread)) { obj_put(&f->o); return fail(c, E_PIPEBUSY); }
    err = pipe_io(f, P(void, 1), U32(2), &done, true);
    u64 r = err ? fail(c, err) : pipe_rw(c, f, P(void, 3), U32(4), P(u32, 5), P(Ov, 6), false);
    obj_put(&f->o); return r;
}
static u64 call_pipe(Cpu *c, bool w) {
    char *full = text_arg(c, 0, w); const char *name = full ? pipe_name(full) : NULL; bool message; u32 e = E_NAME, done = 0; int fd = name ? pipe_connect(name, 0xC0000000u, &message, &e) : -1;
    free(full);
    if (fd < 0) return fail(c, e);
    Pipe p = { .message = message, .read_message = true, .listen = -1, .r = PTHREAD_MUTEX_INITIALIZER }; File f = { .fd = fd, .pipe = &p };
    sem_init(&p.w, 0, 1);
    if (!message) e = E_BADPIPE; else if (!(e = pipe_io(&f, P(void, 1), U32(2), &done, true))) e = pipe_io(&f, P(void, 3), U32(4), P(u32, 5), false);
    close(fd);
    return e ? fail(c, e) : 1;
}
F(CallNamedPipeA) { return call_pipe(c, false); }
F(CallNamedPipeW) { return call_pipe(c, true); }
// Đầu kia đóng: chỉ hỏng khi còn dữ liệu chưa ai đọc (nhân báo ECONNRESET). Đọc hết rồi mới đóng là việc thường
bool pipe_flush(File *f) { int n = 1; while (f->fd >= 0 && !ioctl(f->fd, TIOCOUTQ, &n) && n > 0) { struct pollfd q = { f->fd, 0, 0 }; if (poll(&q, 1, 0) > 0 && (q.revents & POLLHUP)) { int e = 0; socklen_t l = sizeof e; if (!getsockopt(f->fd, SOL_SOCKET, SO_ERROR, &e, &l) && !e) return true; errno = EPIPE; return false; } wait_objs(0, NULL, false, deadline_ms(1), false); } return true; }
F(CreatePipe) { // cặp socket thay cho pipe(): xem trước được nội dung bằng PeekNamedPipe
    int p[2], size = (int)U32(3); if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, p)) { set_errno_err(c); return 0; }
    shutdown(p[0], SHUT_WR); if (size > 212992) setsockopt(p[1], SOL_SOCKET, SO_SNDBUF, &size, sizeof(size));
    *P(u64, 0) = handle_from_fd(p[0], 0x80000000u, true); *P(u64, 1) = handle_from_fd(p[1], 0x40000000, true);
    if (sa_inherit(arg(c, 2))) { handle_flag(*P(u64, 0), 1); handle_flag(*P(u64, 1), 1); }
    return 1;
}

// ======== gói khởi động: mẹ ghi vào một memfd, con đọc lại ========

typedef struct { u8 *p; size_t n, cap; bool bad; } Buf;
static void put(Buf *b, const void *v, size_t n) {
    if (b->n + n > b->cap) { b->cap = (b->n + n) * 2 + 4096; b->p = realloc(b->p, b->cap); if (!b->p) die("hết bộ nhớ"); }
    memcpy(b->p + b->n, v, n); b->n += n;
}
static void put32(Buf *b, u32 v) { put(b, &v, 4); }
static void put64(Buf *b, u64 v) { put(b, &v, 8); }
static void put_text(Buf *b, const char *s) { u32 n = s ? (u32)strlen(s) + 1 : 0; put32(b, n); if (n) put(b, s, n); }
static void get(Buf *b, void *v, size_t n) { if (b->bad || n > b->cap - b->n) { b->bad = true; memset(v, 0, n); return; } memcpy(v, b->p + b->n, n); b->n += n; }
static u32 get32(Buf *b) { u32 v; get(b, &v, 4); return v; }
static u64 get64(Buf *b) { u64 v; get(b, &v, 8); return v; }
static char *get_text(Buf *b) { u32 n = get32(b); if (!n || b->bad || n > b->cap - b->n) { if (n) b->bad = true; return NULL; } char *s = (char *)b->p + b->n; b->n += n; s[n - 1] = 0; return s; }

enum { START_MAGIC = 0x56475354, OPT_INTERP = 1, OPT_TSO = 2, OPT_TRACE = 4, OPT_STATS = 8,
       OPT_CAPTURED_STDERR = 32 };
enum { H_FILE = 1, H_PIPE, H_MAPPING, H_SYNC, H_PROCESS, H_MAPPING_RIGHTS, H_SYNC_RIGHTS,
       H_PROCESS_RIGHTS, H_PRIMARY_RIGHTS };
StartInfo start_info;
static u32 start_flags; static u64 start_std[3]; static Buf start_buf; static u32 start_handles;

// Trong con, trước khi làm bất cứ gì: lấy lựa chọn, ổ C:, thư mục hiện tại, dòng lệnh, môi trường
#include "nt_pipe_child.inc"
bool proc_start_read(int fd, StartBlob *o) {
    struct stat st; Buf b = { 0 };
    if (fstat(fd, &st) || st.st_size < 16) return false;
    b.cap = (size_t)st.st_size; b.p = malloc(b.cap);
    if (!b.p || pread(fd, b.p, b.cap, 0) != (ssize_t)b.cap || get32(&b) != START_MAGIC) return false;
    close(fd);
    u32 opt = get32(&b);
    o->interp = opt & OPT_INTERP; o->tso = opt & OPT_TSO; o->stats = opt & OPT_STATS; trace_api = opt & OPT_TRACE;
    // STARTF_USESTDHANDLES can connect stderr to an installer parser.
    // Keep guest writes intact but don't inject engine telemetry into its pipe.
    start_info.captured_stderr = (opt & OPT_CAPTURED_STDERR) != 0;
    if (start_info.captured_stderr) {
        unsetenv("VIGIL_HISTORY");
        unsetenv("VIGIL_STATS");
        o->stats = false;
        trace_api = false;
    }
    char *root = get_text(&b); if (!root) return false;
    snprintf(vg_root, sizeof(vg_root), "%s", root);
    char *run = get_text(&b); if (run) setenv("VIGIL_RUN", run, 1);
    o->exe = get_text(&b); o->script = get_text(&b); o->line = get_text(&b);
    int rec = (int)get32(&b); u32 parent = get32(&b), flags = start_flags = get32(&b);
    get(&b, start_info.v, sizeof(start_info.v)); start_info.show = (u16)get32(&b); start_info.title = get_text(&b);
    u32 n = get32(&b); char **env = calloc((size_t)n + 1, sizeof(*env));
    if (!env) return false;
    for (u32 i = 0; i < n; i++) if (!(env[i] = get_text(&b))) env[i] = "";
    env_replace(env, (int)n); free(env);
    for (int i = 0; i < 3; i++) start_std[i] = get64(&b);
    if(opt&16) { parent_pipe=(int)get32(&b); fcntl(parent_pipe,F_SETFD,FD_CLOEXEC); }
    start_handles = get32(&b); start_buf = b; // handle dựng sau, khi ổ C: đã sẵn
    if (b.bad) return false;
    fcntl(rec, F_SETFD, FD_CLOEXEC);
    if ((my_rec = rec_map(rec))) { my_rec_fd = rec; my_rec->parent = parent; if (!(flags & 4)) atomic_store(&my_rec->go, 1); }
    return true;
}
// Dựng lại các handle được thừa kế, đúng số cũ. Gọi trước khi có handle nào khác.
void proc_start_handles(void) {
    Buf *b = &start_buf;
    for (u32 i = 0; i < start_handles && !b->bad; i++) {
        u64 h = get64(b); u32 kind = get32(b), a = get32(b), flags = get32(b); int fd = (int)get32(b); u64 x = get64(b); char *name = get_text(b); Obj *o = NULL;
        if (fd >= 0) fcntl(fd, F_SETFD, FD_CLOEXEC);
        // Legacy H_SYNC records do not carry a rights field.
        u32 rights = (kind == H_MAPPING_RIGHTS || kind == H_SYNC_RIGHTS) ? get32(b) : ~0u;
        if (kind == H_FILE || kind == H_PIPE) {
            Pipe *p = NULL;
            if (kind == H_PIPE && (p = calloc(1, sizeof(*p)))) { pthread_mutex_init(&p->r, NULL); sem_init(&p->w, 0, 1); p->listen = -1; p->max = 255; p->message = x & 1; p->read_message = x & 2; p->server = x & 4; p->nowait = x & 8; p->overlapped = flags & 0x40000000; p->name = strdup(name ? name : ""); }
            o = file_obj(fd, a, flags, p, name && !p ? name : NULL); if (p) p->f = (File *)o;
        } else if (kind == H_MAPPING || kind == H_MAPPING_RIGHTS) {
            o = mapping_obj(fd, x, a, name, (flags & IPC_SECTION_SHIFT)!=0);
            ((Mapping *)o)->gpu_shared = (flags & IPC_SECTION_GPU)!=0;
        }
        else if ((kind == H_SYNC || kind == H_SYNC_RIGHTS) && sync_ready()) {
            Shared *s = calloc(1, sizeof(*s));
            if (s && x < S_SLOTS && sync_at((u32)x)->type) {
                obj_init(&s->o, OBJ_SHARED, shared_destroy); s->s = sync_at((u32)x); o = &s->o;
                table_lock(); sync_hold(s->s, (u32)getpid(), 1); table_unlock();
                atomic_fetch_add(&shared_open, 1); atomic_fetch_or(&shared_bits[(h >> 8) & 63], 1ull << (h >> 2 & 63));
            } else free(s);
        } else if (kind == H_PROCESS || kind == H_PROCESS_RIGHTS || kind == H_PRIMARY_RIGHTS) {
            if (kind != H_PROCESS) rights = a;
            int r = rec_open((u32)x);
            Rec *rec = r >= 0 ? rec_map(r) : NULL;
            if (r >= 0) close(r);
            if (rec) {
                Proc *p = proc_new((u32)x, rec, false);
                if (!p) munmap(rec, REC_SIZE);
                else if (kind == H_PRIMARY_RIGHTS) {
                    o = primary_new(p);
                    obj_put(p->ev);
                } else o = p->ev;
            }
        }
        if (o && !handle_put(h, o, 1, rights)) obj_put(o);
    }
    bool detached = start_flags & 8; extern void console_detached(void); if (detached) console_detached();
    for (int i = 0; i < 3; i++) if (start_std[i] == BAD) std_handle_set(i, 0); else if (start_std[i] || (detached && !(start_info.v[7] & 0x100))) std_handle_set(i, start_std[i]);
    pipe_receiver_start();
    start_handles = 0; // vùng đệm để lại: đường dẫn và dòng lệnh trỏ vào đó
}

static void describe(Buf *b, u64 h, int *keep, int *keep_n) { // một handle được thừa kế
    Obj *o = handle_get(h, OBJ_ANY); int fd = -1; u32 kind = 0, a = 0, flags = 0; u64 x = 0; const char *name = NULL;
    if (!o) return;
    if (o->type == OBJ_FILE) { File *f = (File *)o; if (f->fd >= 0) { kind = f->pipe ? H_PIPE : H_FILE; fd = f->fd; a = f->access; flags = f->flags; if (f->pipe) { x = f->pipe->message | (f->pipe->read_message ? 2 : 0) | (f->pipe->server ? 4 : 0) | (f->pipe->nowait ? 8 : 0); name = f->pipe->name; } else name = f->host; } }
    else if (o->type == OBJ_MAPPING) { Mapping *m = (Mapping *)o; kind = H_MAPPING_RIGHTS; fd = m->fd; a = m->prot; x = m->size; flags = section_mode(m); name = m->name; }
    else if (o->type == OBJ_SHARED) { kind = H_SYNC_RIGHTS; x = (u64)((u8 *)((Shared *)o)->s - sync_mem) / 512; }
    else if (o == &process_obj) { kind = H_PROCESS_RIGHTS; x = (u32)getpid(); a = mapping_rights(h, o); }
    else if (o->type == OBJ_EVENT) {
        LOCK(proc_mu);
        for (Proc *p = procs; p; p = p->next) if (p->ev == o || p->primary == o) {
            kind = p->ev == o ? H_PROCESS_RIGHTS : H_PRIMARY_RIGHTS;
            x = p->pid;
            break;
        }
        UNLOCK(proc_mu);
        if (kind) a = mapping_rights(h, o);
    }
    if (kind) {
        if (fd >= 0) { fd = fcntl(fd, F_DUPFD_CLOEXEC, 10); if (fd >= 0) keep[(*keep_n)++] = fd; }
        put64(b, h); put32(b, kind); put32(b, a); put32(b, flags); put32(b, (u32)fd); put64(b, x); put_text(b, name);
        if (kind == H_MAPPING_RIGHTS || kind == H_SYNC_RIGHTS) put32(b, mapping_rights(h, o));
    }
    obj_put(o);
}

static void job_adopt(Proc *p, bool leave); static u32 job_may_spawn(u32 flags, bool *leave); static void job_ring(void);
// ======== CreateProcess ========

typedef struct { u64 attr, at, size; } Attr;
typedef struct { u32 max, n; u64 pad[2]; Attr a[]; } AttrList;
F(InitializeProcThreadAttributeList) { u64 *n = P(u64, 3), have = *n; *n = sizeof(AttrList) + sizeof(Attr) * U32(1); AttrList *l = P(AttrList, 0); if (!l || have < *n) return fail(c, E_SMALLBUF); memset(l, 0, *n); l->max = U32(1); return 1; }
F(UpdateProcThreadAttribute) {
    AttrList *l = P(AttrList, 0);
    if (!l) return fail(c, E_PARAM);
    for (u32 i = 0; i < l->n; i++) if (l->a[i].attr == arg(c, 2)) return fail(c, E_EXISTS);
    if (l->n == l->max) return fail(c, 24);
    l->a[l->n++] = (Attr){ arg(c, 2), arg(c, 3), arg(c, 4) };
    return 1;
}
F(DeleteProcThreadAttributeList) { return 0; }

bool opt_interp, opt_stats; // main.c đặt, để truyền cho con
typedef struct { u32 cb, pad; u64 reserved, desktop, title; u32 v[8]; u16 show, cb2; u32 pad2; u64 reserved2, std[3]; AttrList *attrs; } Startup;

static char *child_command(void) { const char *e = getenv("VIGIL_CHILD"); return e && *e ? strdup(e) : NULL; } // lệnh mở engine, các phần cách nhau bằng dấu cách; cần khi /proc/self/exe không chạy lại được (Android, qemu)
static u32 spawn_error(int e) { return e == ENOTDIR ? 267 : e == ENOENT ? E_NOFILE : e == EACCES ? E_ACCESS : e == ENOMEM ? E_MEMORY : e == EAGAIN ? 1450 : 31; }

static int move_up(int fd) { int up = fcntl(fd, F_DUPFD_CLOEXEC, 10); if (up < 0) return fd; close(fd); return up; } // tránh 0, 1, 2 vì con sẽ ghi đè
// Mở một tiến trình của engine. exe: đường dẫn máy của EXE, hoặc NULL nếu là dòng lệnh cmd (script). Trả về mã lỗi, *out là tiến trình đã có một lượt giữ
static u32 spawn(const char *exe, const char *script, const char *line, const char *cwd, char **env, int env_n, u32 flags, const Startup *si, const char *title, const u64 *inherit, int inherit_n, Proc **out) {
    static _Atomic u32 serial;
    char host_cwd[PATH_MAX], rec_new[PATH_MAX], rec_final[PATH_MAX], num[16]; int keep[512], kept = 0, std[3] = { -1, -1, -1 }; Buf b = { 0 };
    if (!run_ready()) return E_NOTSUPPORTED;
    if (cwd ? !path_host(cwd, host_cwd, sizeof(host_cwd)) : !getcwd(host_cwd, sizeof(host_cwd))) return 267;
    { struct stat s; if (stat(host_cwd, &s) || !S_ISDIR(s.st_mode)) return 267; }
    snprintf(rec_new, sizeof(rec_new), "%s/p/moi-%u-%u", run_dir, (u32)getpid(), atomic_fetch_add(&serial, 1));
    int rec = open(rec_new, O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC, 0600), look = rec < 0 ? -1 : open(rec_new, O_RDWR | O_CLOEXEC), blob = (int)syscall(SYS_memfd_create, "vigil-start", 1u);
    Rec *r = look >= 0 && !ftruncate(rec, REC_SIZE) ? rec_map(look) : NULL;
    if (look >= 0) close(look);
    if (!r || blob < 0) { u32 e = errno_to_win(errno); if (rec >= 0) { close(rec); unlink(rec_new); } if (blob >= 0) close(blob); if (r) munmap(r, REC_SIZE); return e; }
    file_lock(rec, F_WRLCK, true); // khóa gắn với lần mở này: con thừa kế và giữ nó tới lúc chết
    // ResumeThread may be called before the child has read its startup blob.
    atomic_store(&r->go, !(flags & 4));
    rec = move_up(rec); blob = move_up(blob);
    int pair[2]={-1,-1};
    bool channel=exe && !script && !socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC,0,pair);
    bool use_std = si && si->v[7] & 0x100;
    // With no new redirection the grandchild inherits the same fd 2.
    bool captured = use_std ? si->std[2] != 0 : start_info.captured_stderr;
    put32(&b, START_MAGIC); put32(&b, (channel?16:0) | (captured ? OPT_CAPTURED_STDERR : 0) |
        (opt_interp ? OPT_INTERP : 0) | (tso ? OPT_TSO : 0) | (trace_api ? OPT_TRACE : 0) | (opt_stats ? OPT_STATS : 0));
    put_text(&b, vg_root); put_text(&b, run_dir); put_text(&b, exe); put_text(&b, script); put_text(&b, line);
    put32(&b, (u32)rec); put32(&b, (u32)getpid()); put32(&b, flags);
    static const u32 zero[8]; put(&b, si ? si->v : zero, 32); put32(&b, si ? si->show : 1); put_text(&b, title);
    put32(&b, (u32)env_n); for (int i = 0; i < env_n; i++) put_text(&b, env[i]);
    u64 given[3] = { 0 };
    for (int i = 0; i < 3; i++) {
        u64 h = use_std ? si->std[i] : std_handle(i);
        for (int k = 0; k < inherit_n; k++) if (inherit[k] == h && h) given[i] = h; // chỉ handle thật sự được thừa kế mới có nghĩa ở con
        int fd = h ? handle_fd(h) : -1;
        std[i] = fd >= 0 && (use_std || given[i]) ? fcntl(fd, F_DUPFD_CLOEXEC, 10) : -1;
        put64(&b, use_std && !si->std[i] ? BAD : given[i]); // mẹ nói rõ là không có handle này
    }
    if(channel) { put32(&b,pair[1]); keep[kept++]=pair[1]; }
    size_t count_at = b.n; u32 count = 0; put32(&b, 0);
    for (int i = 0; i < inherit_n && kept < 500; i++) { size_t was = b.n; describe(&b, inherit[i], keep, &kept); count += b.n != was; }
    memcpy(b.p + count_at, &count, 4);
    bool wrote = write(blob, b.p, b.n) == (ssize_t)b.n; free(b.p);

    char *cmd = child_command(), *argv[32]; int argc = 0;
    for (char *s = cmd; s && argc < 28 && (s = strtok(argc ? NULL : s, " ")); ) argv[argc++] = s;
    if (!argc) argv[argc++] = "/proc/self/exe";
    snprintf(num, sizeof(num), "%d", blob); argv[argc++] = "--start"; argv[argc++] = num; argv[argc] = NULL;
    char self_exe[PATH_MAX] = ""; ssize_t sl = readlink("/proc/self/exe", self_exe, sizeof(self_exe) - 1); if (sl > 0) self_exe[sl] = 0;
    char *qemu[] = { "qemu-aarch64", "-cpu", "max", "-L", "/usr/aarch64-linux-gnu", self_exe, "--start", num, NULL }; (void)qemu;
    int report[2] = { -1, -1 }, nul = open("/dev/null", O_RDWR | O_CLOEXEC); u32 err = 0;
    pid_t pid = wrote && !pipe2(report, O_CLOEXEC) ? fork() : -1;
    if (!pid) { // từ đây tới exec chỉ dùng lời gọi nhân: luồng khác có thể đang giữ khóa của malloc
        sigset_t none; sigemptyset(&none); sigprocmask(SIG_SETMASK, &none, NULL);
        for (int s = 1; s < 32; s++) if (s != SIGPIPE) signal(s, SIG_DFL);
        for (int i = 0; i < kept; i++) fcntl(keep[i], F_SETFD, 0);
        fcntl(rec, F_SETFD, 0); fcntl(blob, F_SETFD, 0);
        for (int i = 0; i < 3; i++) if (std[i] >= 0) dup2(std[i], i); else if (use_std) dup2(nul, i);
        if (chdir(host_cwd)) {
            // Directory can disappear between stat and fork. Never exec from the parent's cwd.
            int error = errno == EACCES || errno == EPERM ? EACCES : ENOTDIR;
            while (write(report[1], &error, sizeof error) < 0 && errno == EINTR) {}
            _exit(127);
        }
        if (strchr(argv[0], '/')) execv(argv[0], argv); else execvp(argv[0], argv); // execvp gặp tệp lạ thì gọi sh, không phải điều ta muốn
#if defined(__aarch64__)
        execvp(qemu[0], qemu); // đang thử bản ARM64 trên máy x86
#endif
        int e = errno; if (write(report[1], &e, sizeof(e)) < 0) {}
        _exit(127);
    }
    int fork_err = errno;
    if (report[1] >= 0) close(report[1]);
    if (pid < 0) err = spawn_error(fork_err);
    else { int e = 0; ssize_t k; while ((k = read(report[0], &e, sizeof(e))) < 0 && errno == EINTR) {} if (k == sizeof(e)) { err = spawn_error(e); waitpid(pid, NULL, 0); } } // pipe đóng khi exec thành công
    if (report[0] >= 0) close(report[0]);
    if (nul >= 0) close(nul);
    free(cmd); close(rec); close(blob);
    for (int i = 0; i < kept; i++) close(keep[i]);
    for (int i = 0; i < 3; i++) if (std[i] >= 0) close(std[i]);
    if (err) { if(channel) close(pair[0]); unlink(rec_new); munmap(r, REC_SIZE); return err; }
    static const u32 classes[][2] = { { 0x40, 0x40 }, { 0x4000, 0x4000 }, { 0x20, 0x20 }, { 0x8000, 0x8000 }, { 0x80, 0x80 }, { 0x100, 0x100 } };
    u32 prio = my_rec ? atomic_load(&my_rec->priority) : 0; if (prio != 0x40 && prio != 0x4000) prio = 0; // chỉ mức thấp mới truyền cho con
    for (int i = 0; i < 6; i++) if (flags & classes[i][0]) prio = classes[i][1];
    u32 unset = 0; if (prio) atomic_compare_exchange_strong(&r->priority, &unset, prio);
    r->pid = (u32)pid; r->parent = (u32)getpid(); r->tid = 0x100; r->born = now_ft(); // con sẽ tự ghi lại; điền trước để OpenProcess thấy ngay
    if (main_module && strstr(main_module->name, "setup") && getenv("VIGIL_HISTORY"))
        fprintf(stderr, "[R1823] child=%d redirected=%d archive=%d role=%s\n", pid, use_std,
                !!(exe && strcasestr(exe, "7z")), !exe ? "script" :
                strcasestr(exe, "vc_redist") ? "vcredist" : strcasestr(exe, "launcher.exe") ? "launcher" :
                strcasestr(exe, "7z.exe") ? "archive" : "other");
    if (exe) path_win(exe, r->path, sizeof(r->path)); else strcpy(r->path,script && !strcmp(script,"@driver")?"C:\\Windows\\System32\\vigil-driver.exe":script && !strcmp(script,"@msiexec")?"C:\\Windows\\System32\\msiexec.exe":"C:\\Windows\\System32\\cmd.exe");
    r->magic = REC_MAGIC;
    snprintf(rec_final, sizeof(rec_final), "%s/p/%u", run_dir, (u32)pid);
    if (rename(rec_new, rec_final)) unlink(rec_new);
    *out = proc_new((u32)pid, r, true);
    if (!*out) {
        // In particular, never leave a CREATE_SUSPENDED child stranded.
        if (channel) close(pair[0]);
        kill(pid, SIGKILL);
        while (waitpid(pid, NULL, 0) < 0 && errno == EINTR) {}
        unlink(rec_final);
        munmap(r, REC_SIZE);
        return E_MEMORY;
    }
    if (channel) {
        Proc *child = *out;
        LOCK(child->transfer_mu);
        if (!atomic_load(&child->done)) child->channel = pair[0] + 1;
        else close(pair[0]);
        UNLOCK(child->transfer_mu);
    }
    return 0;
}

static bool is_script(const char *p) { const char *e = strrchr(p, '.'); return e && (!strcasecmp(e, ".bat") || !strcasecmp(e, ".cmd")); }
static bool is_file(const char *win, char *host, size_t cap) { struct stat s; return path_host_read(win, host, cap) && !stat(host, &s) && S_ISREG(s.st_mode); }
static const char *tail_of(const char *p) { const char *t = p; for (; *p; p++) if (*p == '\\' || *p == '/' || *p == ':') t = p + 1; return t; }
static bool is_msi(const char *p) {
    const char *t = tail_of(p);
    return !strcasecmp(t,"msiexec") || !strcasecmp(t,"msiexec.exe");
}
static bool is_cmd(const char *p) { const char *t = tail_of(p); return !strcasecmp(t, "cmd.exe") || !strcasecmp(t, "cmd"); }
// Tìm EXE theo tên trong dòng lệnh: cạnh chương trình, thư mục hiện tại, System32, Windows, PATH
static bool search_exe(const char *name, char *host, size_t cap) {
    char t[PATH_MAX], file[1100]; const char *base = tail_of(name);
    snprintf(file, sizeof(file), "%s%s", name, strchr(base, '.') ? "" : ".exe");
    if (base != name) return is_file(file, host, cap);
    char dir[1024]; snprintf(dir, sizeof(dir), "%s", main_module ? main_module->path : "C:\\"); char *s = strrchr(dir, '\\'); if (s) *s = 0;
    const char *fixed[] = { dir, ".", "C:\\Windows\\System32", "C:\\Windows" };
    for (int i = 0; i < 4; i++) { snprintf(t, sizeof(t), "%s\\%s", fixed[i], file); if (is_file(t, host, cap)) return true; }
    char *path = env_dup("PATH"); bool ok = false;
    for (char *p = path, *e; p && *p && !ok; p = e) { e = p + strcspn(p, ";"); if (*e) *e++ = 0; if (*p) { snprintf(t, sizeof(t), "%s\\%s", p, file); ok = is_file(t, host, cap); } }
    free(path);
    return ok;
}
// Quyết định dòng lệnh này mở gì. exe hoặc script được điền; trả về mã lỗi
static u32 choose(const char *app, const char *line, char *exe, size_t cap, char **script, char **quoted) {
    char name[1024]; *script = NULL; exe[0] = 0; const char *rest = "";
    *quoted = NULL;
    if (app && (!line || !*line)) {
        if (asprintf(quoted, "\"%s\"", app) < 0) { *quoted = NULL; return E_MEMORY; }
        line = *quoted;
    }
    if (!line || (!app && !line[strspn(line, " \t\"")])) return E_PARAM;
    if (app) { snprintf(name, sizeof(name), "%s", app); rest = line ? line : ""; }
    else {
        while (*line == ' ' || *line == '\t') line++;
        if (*line == '"') { const char *e = strchr(line + 1, '"'); size_t n = e ? (size_t)(e - line - 1) : strlen(line + 1); snprintf(name, sizeof(name), "%.*s", (int)n, line + 1); rest = line; }
        else { // "C:\Program Files\a b.exe tham số": thử dài dần ở mỗi dấu cách
            size_t n = 0; bool ok = false;
            for (;;) {
                n += strcspn(line + n, " \t"); snprintf(name, sizeof(name), "%.*s", (int)n, line);
                if (is_cmd(name) || is_msi(name) || !strcmp(name, "@vigil-driver") || (ok = search_exe(name, exe, cap)) || !line[n] || n >= sizeof(name) - 1) break;
                n++;
            }
            if (!ok && !is_cmd(name) && !is_msi(name)) { snprintf(name, sizeof(name), "%.*s", (int)strcspn(line, " \t"), line); }
            rest = line;
        }
    }
    if (!*name) return E_NOFILE;
    if (!strcmp(name, "@vigil-driver") && opt_on(OPT_DRIVER)) { *script = strdup("@driver"); return *script ? 0 : E_MEMORY; } // nt_dichvu.c mở driver .sys
    if (is_msi(name)) { *script = strdup("@msiexec"); return *script ? 0 : E_MEMORY; }
    if (is_cmd(name)) { // cmd.exe tích hợp: phần sau tên chương trình
        const char *p = rest; if (app && !is_cmd("")) {}
        while (*p == ' ') p++;
        if (*p == '"') { p++; p += strcspn(p, "\""); if (*p) p++; } else p += strcspn(p, " \t/");
        while (*p == ' ' || *p == '\t') p++;
        *script = strdup(p); return 0;
    }
    if (!exe[0] && !(app ? is_file(name, exe, cap) : search_exe(name, exe, cap))) {
        char dir[PATH_MAX]; struct stat st;
        return app && path_host(name, dir, sizeof(dir)) && !stat(dir, &st) && S_ISDIR(st.st_mode) ? E_ACCESS : E_NOFILE;
    }
    if (is_script(exe)) { size_t n = strlen(rest) + strlen(name) + 16; *script = malloc(n); if (*script) snprintf(*script, n, "/c %s", *rest ? rest : name); exe[0] = 0; return 0; }
    u32 err = pe_probe(exe, NULL);
    // When probing consumed more than one token, Windows quotes only the
    // matched executable in the child's command line. Preserve the caller's
    // spelling and the exact argument tail, including tabs and empty args.
    if (!err && !app && *line != '"' && strpbrk(name, " \t")) {
        if (asprintf(quoted, "\"%s\"%s", name, line + strlen(name)) < 0) { *quoted = NULL; return E_MEMORY; }
    }
    return err;
}
static char **env_parse(const void *block, bool w, int *n) { // khối "A=1\0B=2\0\0" -> mảng, người gọi giải phóng bằng env_free
    char **v = NULL; *n = 0;
    for (const u8 *p = block;;) {
        size_t len = w ? wlen((const u16 *)p) : strlen((const char *)p);
        if (!len) break;
        char **more = realloc(v, ((size_t)*n + 1) * sizeof(*v)); if (!more) break;
        v = more;
        if (w) { size_t k = w2a((const u16 *)p, (i64)len, NULL, 0); v[*n] = malloc(k + 1); if (!v[*n]) break; w2a((const u16 *)p, (i64)len, v[*n], k + 1); } else v[*n] = strdup((const char *)p);
        (*n)++; p += (len + 1) * (w ? 2 : 1);
    }
    return v;
}
static void env_free(char **v, int n) { for (int i = 0; i < n; i++) free(v[i]); free(v); }

typedef struct { u64 process, thread; u32 pid, tid; } ProcessInfo;
static u64 create_process(Cpu *c, int first, bool w) { // first: chỗ của lpApplicationName trong tham số
    char *app = text_arg(c, first, w), *line = text_arg(c, first + 1, w), *cwd = text_arg(c, first + 7, w), *script = NULL, *title = NULL, exe[PATH_MAX]; u32 flags = U32(first + 5), err;
    const Startup *si = P(Startup, first + 8); ProcessInfo *pi = P(ProcessInfo, first + 9); bool inherit = U32(first + 4); Proc *p = NULL; char **env = NULL; int env_n = 0; u64 list[512]; int n = 0;
    char *quoted = NULL; bool leave = true;
    if ((!app && !line) || !si || !pi) { err = E_PARAM; goto out; }
    // These flag conflicts fail before Windows writes PROCESS_INFORMATION,
    // even if the executable cannot be resolved.
    const u32 console = 0x00000008u | 0x00000010u; // DETACHED_PROCESS | CREATE_NEW_CONSOLE
    const u32 vdm = 0x00000800u | 0x00001000u; // CREATE_SEPARATE_WOW_VDM | CREATE_SHARED_WOW_VDM
    if ((flags & console) == console || (flags & vdm) == vdm) { err = E_PARAM; goto out; }
    memset(pi, 0, sizeof(*pi));
    // EXTENDED_STARTUPINFO_PRESENT requires STARTUPINFOEX, including the attribute pointer.
    if ((flags & 0x80000u) && si->cb < sizeof(Startup)) { err = E_PARAM; goto out; }
    if ((err = choose(app, line, exe, sizeof(exe), &script, &quoted))) goto out;
    if (arg(c, first + 6)) env = env_parse(P(void, first + 6), flags & 0x400, &env_n); else env = env_copy(&env_n);
    if (si->title) { if (w) { size_t k = w2a((u16 *)si->title, -1, NULL, 0); title = malloc(k + 1); if (title) w2a((u16 *)si->title, -1, title, k + 1); } else title = strdup((char *)si->title); }
    if (inherit) {
        n = handle_inheritable(list, 512);
        AttrList *l = flags & 0x80000 && si->cb >= sizeof(Startup) ? si->attrs : NULL;
        for (u32 i = 0; l && i < l->n; i++) if (l->a[i].attr == 0x20002) { // PROC_THREAD_ATTRIBUTE_HANDLE_LIST: chỉ những cái được kể tên
            int m = 0; const u64 *want = (const u64 *)l->a[i].at;
            for (u64 k = 0; k < l->a[i].size / 8; k++) for (int j = m; j < n; j++) if (list[j] == want[k]) { u64 t = list[m]; list[m++] = list[j]; list[j] = t; break; }
            n = m;
        }
    }
    if ((err = job_may_spawn(flags, &leave))) goto out;
    err = spawn(exe[0] ? exe : NULL, script, quoted ? quoted : line, cwd, env, env_n, flags, si, title, list, n, &p);
    if (!err) {
        Obj *primary = primary_new(p);
        pi->process = handle_new(p->ev);
        pi->thread = pi->process ? handle_new(primary) : 0;
        if (!pi->thread) {
            proc_kill(p, 1);
            if (pi->process) handle_close(pi->process); else obj_put(p->ev);
            obj_put(primary);
            pi->process = 0;
            p = NULL;
            err = E_MEMORY;
            goto out;
        }
        extern void handle_mark_child(u64);
        handle_mark_child(pi->process);
        pi->pid = p->pid; pi->tid = 0x100;
        if (sa_inherit(arg(c, first + 2))) handle_flag(pi->process, 1);
        if (sa_inherit(arg(c, first + 3))) handle_flag(pi->thread, 1);
        job_adopt(p, leave);
    }
out:
    log_api("CreateProcess parent=%d child=%u error=%u", getpid(), p ? p->pid : 0, err);
    free(app); free(line); free(quoted); free(cwd); free(script); free(title); env_free(env, env_n);
    return err ? fail(c, err) : 1;
}
F(CreateProcessA) { return create_process(c, 0, false); }
F(CreateProcessW) { return create_process(c, 0, true); }
F(CreateProcessAsUserA) { return create_process(c, 1, false); } // chỉ có một người dùng: token không đổi gì
F(CreateProcessAsUserW) { return create_process(c, 1, true); }
F(CreateProcessInternalA) { return create_process(c, 1, false); }
F(CreateProcessInternalW) { return create_process(c, 1, true); }
F(CreateProcessWithTokenW) { // (token, cờ đăng nhập, app, dòng lệnh, cờ, môi trường, thư mục, si, pi)
    u64 a[10] = { arg(c, 2), arg(c, 3), 0, 0, 0, arg(c, 4) | 0x400, arg(c, 5), arg(c, 6), arg(c, 7), arg(c, 8) };
    return guest_call(c, api_address("kernel32", "CreateProcessW"), 10, a);
}

// Mở chương trình từ phía engine (ShellExecute, WinExec, cmd). wait: chờ xong và lấy mã thoát
u32 proc_run(const char *app, const char *line, const char *cwd, int show, bool wait, u32 *code, u64 *handle) {
    char exe[PATH_MAX], *script = NULL; Startup si = { .cb = 104 }; Proc *p = NULL; int n; u64 list[512];
    char *quoted = NULL;
    u32 e = choose(app, line, exe, sizeof(exe), &script, &quoted);
    if (!e) {
        char **env = env_copy(&n); si.v[7] = 1; si.show = (u16)show;
        e = spawn(exe[0] ? exe : NULL, script, quoted ? quoted : line, cwd, env, n, 0, &si, NULL, list, handle_inheritable(list, 512), &p); env_free(env, n);
    }
    free(quoted); free(script);
    if (e) return e;
    if (wait) { wait_objs(1, &p->ev, false, -1, false); if (code) *code = p->code; }
    if (handle) *handle = handle_new(p->ev); else obj_put(p->ev);
    return 0;
}
F(WinExec) { u32 e = proc_run(NULL, P(char, 0), NULL, I32(1), false, NULL, NULL); return e ? e > 31 ? 0 : e : 33; }

// ======== job ========

// Số liệu của job nằm trong bảng chung nên con cháu và tiến trình khác cùng thấy. Ai gắn cổng hoàn tất thì có một luồng canh báo tin.
typedef struct Job { Obj o; struct Job *next; Sync *slot; JobData *data; Obj *port; u64 key; int bell; pthread_t watch; _Atomic bool stop; } Job;
static Job *watched;
MUTEX(job_mu); MUTEX(watch_mu);
enum { JOB_ASSIGN = 1, JOB_SET = 2, JOB_QUERY = 4, JOB_TERMINATE = 8, JL_ACTIVE = 8, JL_PRIORITY = 0x20, JL_PROCESS_MEMORY = 0x100, JL_JOB_MEMORY = 0x200, JL_BREAKAWAY = 0x800, JL_SILENT = 0x1000, JL_KILL = 0x2000 };
bool proc_exists(u32 pid);
static bool pid_alive(u32 pid) { int fd = rec_open(pid); bool ok = fd >= 0 && rec_alive(fd); if (fd >= 0) close(fd); return ok; }
bool proc_exists(u32 pid) { return pid_alive(pid); }
static void job_kill(Job *j, u32 code) {
    for (u32 i = 0; i < j->data->n; i++) {
        int fd = rec_open(j->data->pids[i]); Rec *r = fd >= 0 && rec_alive(fd) ? rec_map(fd) : NULL;
        if (r) { rec_finish(r, code); kill((pid_t)j->data->pids[i], SIGKILL); munmap(r, REC_SIZE); }
        if (fd >= 0) close(fd);
    }
}
static void job_ring(void) { u64 one = 1; LOCK(watch_mu); for (Job *j = watched; j; j = j->next) if (write(j->bell, &one, 8) < 0) {} UNLOCK(watch_mu); }
static void job_destroy(Obj *o) {
    Job *j = (Job *)o; u64 one = 1;
    if (j->port) {
        LOCK(watch_mu); for (Job **q = &watched; *q; q = &(*q)->next) if (*q == j) { *q = j->next; break; } UNLOCK(watch_mu);
        atomic_store(&j->stop, true); if (write(j->bell, &one, 8) < 0) {}
        pthread_join(j->watch, NULL); close(j->bell); obj_put(j->port);
    }
    if (j->slot) {
        table_lock();
        sync_prune(j->slot);
        sync_hold(j->slot, (u32)getpid(), -1);
        if (!j->slot->hold_n && (j->data->limits & JL_KILL)) job_kill(j, 0);
        table_unlock();
    } else {
        if (j->data->limits & JL_KILL) job_kill(j, 0);
        free(j->data);
    }
    free(j);
}
bool job_object(const Obj *o); // nt_thread.c: job chỉ có tín hiệu khi hết hạn giờ chạy, nên chờ nó là chờ mãi
bool job_object(const Obj *o) { return o->destroy == job_destroy || named_is((Obj *)o, job_destroy); }
static u64 job_handle(Cpu *c, Sync *slot, u32 rights) {
    Job *j = calloc(1, sizeof(*j));
    if (!j) die("job allocation");
    obj_init(&j->o, OBJ_OTHER, job_destroy);
    j->slot = slot;
    j->data = job_data(slot);
    u64 h = handle_new_access(&j->o, rights);
    if (!h) { obj_put(&j->o); return fail(c, E_MEMORY); }
    return h;
}
static void job_lock(Job *j) { if (j->slot) table_lock(); else { LOCK(job_mu); } }
static void job_unlock(Job *j) { if (j->slot) table_unlock(); else { UNLOCK(job_mu); } }
static void job_apply(const JobData *d, u32 slot, Rec *r) { // giới hạn mà chính tiến trình đó tự giữ
    const u64 *mem = (const u64 *)(const void *)(d->info + 112); u64 cap = 0;
    if (d->limits & JL_PROCESS_MEMORY) cap = mem[0];
    if ((d->limits & JL_JOB_MEMORY) && (!cap || mem[1] < cap)) cap = mem[1];
    atomic_store(&r->job, slot ? slot : ~0u); atomic_store(&r->mem_limit, cap);
    if (d->limits & JL_PRIORITY) atomic_store(&r->priority, *(const u32 *)(const void *)(d->info + 56));
}
static u32 job_active(const JobData *d) { u32 n = 0; for (u32 i = 0; i < d->n; i++) n += pid_alive(d->pids[i]); return n; }
static u32 job_put_pid(JobData *d, u32 slot, u32 pid, Rec *r) { // đang giữ khóa của job
    for (u32 i = 0; i < d->n; i++) if (d->pids[i] == pid) return 0;
    if ((d->limits & JL_ACTIVE) && job_active(d) >= d->max) return 1816; // ERROR_NOT_ENOUGH_QUOTA
    if (d->n == 512) { u32 k = 0; for (u32 i = 0; i < d->n; i++) if (pid_alive(d->pids[i])) d->pids[k++] = d->pids[i]; d->n = k; if (k == 512) return 1816; }
    d->pids[d->n++] = pid; d->total++;
    if (r) job_apply(d, slot, r);
    return 0;
}
static u32 slot_index(const Sync *s) { return s ? (u32)(((const u8 *)s - sync_mem) / 512) : 0; }
static u32 job_add(Job *j, u32 pid, Rec *r) { job_lock(j); u32 e = job_put_pid(j->data, slot_index(j->slot), pid, r); job_unlock(j); if (!e) job_ring(); return e; }
static Sync *my_job(void) { u32 i = my_rec ? atomic_load(&my_rec->job) : 0; return i && i < S_SLOTS && sync_ready() && sync_at(i)->type == S_JOB ? sync_at(i) : NULL; }
// Con của một tiến trình trong job cũng vào job, trừ khi job cho tách ra. Trả mã lỗi trước khi mở con
static u32 job_may_spawn(u32 flags, bool *leave) {
    Sync *s = my_job(); *leave = true; if (!s) return 0;
    JobData *d = job_data(s); u32 e = 0; table_lock();
    if (d->limits & JL_SILENT) {} else if (flags & 0x01000000) e = d->limits & JL_BREAKAWAY ? 0 : E_ACCESS; else { *leave = false; if ((d->limits & JL_ACTIVE) && job_active(d) >= d->max) e = 1816; }
    table_unlock(); return e;
}
static void job_adopt(Proc *p, bool leave) { Sync *s = leave ? NULL : my_job(); if (!s) return; table_lock(); job_put_pid(job_data(s), slot_index(s), p->pid, p->rec); table_unlock(); job_ring(); }
static bool job_has(JobData *d, u32 pid) { for (u32 i = 0; i < d->n; i++) if (d->pids[i] == pid) return true; return false; }
static Job *job_get(Cpu *c, u64 h, u32 need) {
    Job *j = (Job *)handle_get(h, OBJ_OTHER); if (!j) return NULL;
    if (!job_object(&j->o)) { obj_put(&j->o); set_err(c, E_HANDLE); return NULL; }
    if (need && !(mapping_rights(h, &j->o) & (need | 0x10000000))) { obj_put(&j->o); set_err(c, E_ACCESS); return NULL; }
    return j;
}
static void *job_watch(void *a) { // 6 vào job, 7 ra bình thường, 8 chết vì lỗi, 4 không còn ai
    extern void role_worker(void) __attribute__((weak)); if (role_worker) role_worker();
    Job *j = a; u32 seen = 0, now[512], n; struct { u32 pid; bool gone; } *t = calloc(65536, sizeof(*t));
    while (t && !atomic_load(&j->stop)) {
        job_lock(j); n = j->data->n; memcpy(now, j->data->pids, n * 4); job_unlock(j);
        bool left = false; u32 live = 0;
        for (u32 i = 0; i < n; i++) { u32 k = 0; while (k < seen && t[k].pid != now[i]) k++; if (k == seen && seen < 65536) { t[seen].pid = now[i]; t[seen++].gone = false; port_complete(j->port, j->key, now[i], 6, 0); } }
        for (u32 k = 0; k < seen; k++) if (!t[k].gone) {
            int fd = rec_open(t[k].pid);
            if (fd >= 0 && rec_alive(fd)) live++;
            else {
                u32 code = 0; Proc *p; LOCK(proc_mu); for (p = procs; p && p->pid != t[k].pid; p = p->next) {} if (p && p->rec) code = atomic_load(&p->rec->code); UNLOCK(proc_mu);
                t[k].gone = left = true; port_complete(j->port, j->key, t[k].pid, code >> 30 == 3 ? 8 : 7, 0);
            }
            if (fd >= 0) close(fd);
        }
        if (left && !live) port_complete(j->port, j->key, 0, 4, 0);
        struct pollfd q = { j->bell, POLLIN, 0 }; u64 v; if (poll(&q, 1, live ? 25 : 1000) > 0 && read(j->bell, &v, 8) < 0) {}
    }
    free(t); return NULL;
}
AW(CreateJobObject) {
    char *n = text_arg(c, 1, w); if (sync_ready()) {
        u64 result = sync_open(c, n && *n ? n : NULL, S_JOB, 0, 0, false, true, ~0u);
        free(n); return with_inherit(result, arg(c, 0));
    }
    Obj *old = n && *n ? named_get(n) : NULL; u64 h;
    if (old) { free(n); h = handle_new(old); set_err(c, E_EXISTS); return h; }
    Job *j = calloc(1, sizeof(*j)); if (!j) die("hết bộ nhớ");
    j->data = calloc(1, sizeof(JobData)); if (!j->data) die("job data");
    obj_init(&j->o, OBJ_OTHER, job_destroy); if (n && *n) named_set(n, &j->o);
    free(n); set_err(c, 0);
    return handle_new(&j->o);
}
AW(OpenJobObject) { char *n = text_arg(c, 2, w); if (n && *n && sync_ready()) {
        u64 result = sync_open(c, n, S_JOB, 0, 0, false, false, U32(0));
        if (result && U32(1)) handle_flag(result, 1);
        free(n); return result;
    }
    Obj *o = n ? named_get(n) : NULL; free(n); return o ? handle_new(o) : fail(c, E_NOFILE); }
F(AssignProcessToJobObject) {
    Job *j = job_get(c, arg(c, 0), JOB_ASSIGN); u32 e; if (!j) return 0;
    if (is_me(arg(c, 1))) { e = job_add(j, (u32)getpid(), my_rec); obj_put(&j->o); return e ? fail(c, e) : 1; }
    Proc *p = proc_get(arg(c, 1)); if (!p) { obj_put(&j->o); return 0; }
    e = atomic_load(&p->done) ? E_ACCESS : job_add(j, p->pid, p->rec);
    obj_put(p->ev); obj_put(&j->o); return e ? fail(c, e) : 1;
}
F(IsProcessInJob) {
    Rec *r = my_rec; u32 pid = (u32)getpid(); Proc *p = NULL; bool in;
    if (!is_me(arg(c, 0))) { p = proc_get(arg(c, 0)); if (!p) return 0; r = p->rec; pid = p->pid; }
    if (arg(c, 1)) { Job *j = job_get(c, arg(c, 1), JOB_QUERY); if (!j) { if (p) obj_put(p->ev); return 0; } job_lock(j); in = job_has(j->data, pid); job_unlock(j); obj_put(&j->o); }
    else in = r && atomic_load(&r->job);
    if (p) obj_put(p->ev);
    *P(u32, 2) = in; return 1;
}
// Chương trình 32 bit dùng con trỏ và cỡ 4 byte trong các cấu trúc giới hạn
static const struct { u8 to, from, n; } job_map32[] = { { 0, 0, 20 }, { 24, 20, 4 }, { 32, 24, 4 }, { 40, 28, 4 }, { 48, 32, 4 }, { 56, 36, 8 }, { 64, 48, 48 }, { 112, 96, 4 }, { 120, 100, 4 }, { 128, 104, 4 }, { 136, 108, 4 } };
#define JOB_WOW (&wow_on && wow_on)
static u32 job_limits_size(u32 k) { return JOB_WOW ? k == 2 ? 48 : 112 : k == 2 ? 64 : 144; }
F(SetInformationJobObject) {
    Job *j = job_get(c, arg(c, 0), JOB_SET); u32 k = U32(1), n = U32(3), err = 0; const u8 *in = P(u8, 2); if (!j) return 0;
    if (k == 2 || k == 9) {
        u8 b[144] = { 0 }; u32 need = job_limits_size(k), flags;
        if (n != need) err = 24;
        else {
            if (JOB_WOW) { for (size_t i = 0; i < sizeof(job_map32) / sizeof(*job_map32); i++) if (job_map32[i].from < need) memcpy(b + job_map32[i].to, in + job_map32[i].from, job_map32[i].n); } else memcpy(b, in, need);
            flags = *(u32 *)(void *)(b + 16);
            if (flags & ~(k == 2 ? 0xFFu : 0x7FFFu)) err = E_PARAM;
            else {
                job_lock(j); JobData *d = j->data; d->limits = flags; d->max = *(u32 *)(void *)(b + 40); memcpy(d->info, b, k == 2 ? 64 : 144);
                for (u32 i = 0; i < d->n; i++) { int fd = rec_open(d->pids[i]); Rec *r = fd >= 0 && rec_alive(fd) ? rec_map(fd) : NULL; if (r) { job_apply(d, slot_index(j->slot), r); munmap(r, REC_SIZE); } if (fd >= 0) close(fd); }
                job_unlock(j);
            }
        }
    } else if (k == 7) {
        u64 key = JOB_WOW ? ((const u32 *)(const void *)in)[0] : ((const u64 *)(const void *)in)[0], ph = JOB_WOW ? ((const u32 *)(const void *)in)[1] : ((const u64 *)(const void *)in)[1];
        if (n != (JOB_WOW ? 8u : 16u)) err = 24;
        else if (j->port) err = E_PARAM;
        else {
            Obj *port = handle_get(ph, OBJ_ANY);
            if (!port) err = E_HANDLE;
            else {
                j->key = key; j->port = port; j->bell = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
                pthread_attr_t a; pthread_attr_init(&a); pthread_attr_setstacksize(&a, 256 << 10);
                if (j->bell < 0 || role_create(&j->watch, &a, job_watch, j)) { if (j->bell >= 0) close(j->bell); obj_put(port); j->port = NULL; err = E_MEMORY; }
                else { LOCK(watch_mu); j->next = watched; watched = j; UNLOCK(watch_mu); }
                pthread_attr_destroy(&a);
            }
        }
    } else if (!k || k > 50) err = E_PARAM; // các loại còn lại (giao diện, bảo mật, CPU, mạng): nhận nhưng không áp
    obj_put(&j->o); return err ? fail(c, err) : 1;
}
F(QueryInformationJobObject) {
    u32 k = U32(1), n = U32(3), bad = 0; u8 *o = P(u8, 2), b[144] = { 0 }; Job mine = { 0 }, *j;
    if (arg(c, 0)) { if (!(j = job_get(c, arg(c, 0), JOB_QUERY))) return 0; }
    else { if (!(mine.slot = my_job())) return fail(c, E_ACCESS); mine.data = job_data(mine.slot); j = &mine; } // NULL: job của chính mình
    u32 id = JOB_WOW ? 4 : 8, need = k == 1 ? 48 : k == 8 ? 96 : k == 2 || k == 9 ? job_limits_size(k) : k == 3 ? 8 + id : k == 4 ? 4 : k == 11 ? 2 : k == 15 ? 8 : 0;
    if (!need) bad = E_PARAM; else if (k == 3 ? n < need : k == 11 ? n < need : n != need) bad = 24;
    else {
        job_lock(j); const JobData *d = j->data; u32 alive = 0;
        if (k == 3) {
            u32 room = (n - 8) / id, put = 0;
            for (u32 i = 0; i < d->n; i++) if (pid_alive(d->pids[i])) { if (put < room) { if (JOB_WOW) ((u32 *)(void *)(o + 8))[put++] = d->pids[i]; else ((u64 *)(void *)(o + 8))[put++] = d->pids[i]; } alive++; }
            ((u32 *)(void *)o)[0] = alive; ((u32 *)(void *)o)[1] = put; need = 8 + id * put; if (put < alive) bad = 234;
        } else {
            if (k == 1 || k == 8) { ((u32 *)(void *)b)[9] = d->total; ((u32 *)(void *)b)[10] = job_active(d); memcpy(o, b, need); }
            else if (k == 2 || k == 9) { if (JOB_WOW) { memset(o, 0, need); for (size_t i = 0; i < sizeof(job_map32) / sizeof(*job_map32); i++) if (job_map32[i].from < need) memcpy(o + job_map32[i].from, d->info + job_map32[i].to, job_map32[i].n); } else memcpy(o, d->info, need); }
            else memset(o, 0, need);
        }
        job_unlock(j);
        if (P(u32, 4)) *P(u32, 4) = need;
    }
    if (j != &mine) obj_put(&j->o);
    return bad ? fail(c, bad) : 1;
}
F(TerminateJobObject) { Job *j = job_get(c, arg(c, 0), JOB_TERMINATE); if (!j) return 0; job_lock(j); job_kill(j, U32(1)); job_unlock(j); obj_put(&j->o); return 1; }

// Mức ưu tiên và trần bộ nhớ: nt_core.c hỏi
u64 proc_mem_limit(void);
u64 proc_mem_limit(void) { return my_rec ? atomic_load_explicit(&my_rec->mem_limit, memory_order_relaxed) : 0; }
u32 proc_priority(u64 h, u32 set, bool *mine); // set 0 là hỏi. 0: handle sai
u32 proc_priority(u64 h, u32 set, bool *mine) {
    Proc *p = NULL; Rec *r = my_rec; *mine = is_me(h);
    if (!*mine) { if (!(p = proc_get(h))) return 0; r = p->rec; }
    if (r && set) atomic_store(&r->priority, set);
    u32 v = r ? atomic_load(&r->priority) : set; if (p) obj_put(p->ev);
    return v ? v : 0x20;
}

#include "nt_cmd.inc"

#define R(d, n) { d, #n, f_##n, NULL },
#define K(n) R("kernel32", n)
#define K2(n) K(n##A) K(n##W)
#define V(n) R("advapi32", n)
const Api api_proc[] = {
    K(OpenProcess) K(GetProcessId) K(GetExitCodeProcess) K(TerminateProcess) K2(CreateProcess) K2(CreateProcessInternal) K(WinExec) V(CreateProcessAsUserA) V(CreateProcessAsUserW) V(CreateProcessWithTokenW)
    K(InitializeProcThreadAttributeList) K(UpdateProcThreadAttribute) K(DeleteProcThreadAttributeList)
    K(ResumeThread) K(SuspendThread) K(GetThreadId) K(GetProcessIdOfThread) K(GetExitCodeThread) K(TerminateThread)
    K(WaitForSingleObject) K(WaitForSingleObjectEx) K(WaitForMultipleObjects) K(WaitForMultipleObjectsEx) K(SignalObjectAndWait) K(SetEvent) K(ResetEvent) K(PulseEvent) K(ReleaseMutex) K(ReleaseSemaphore)
    K2(CreateEvent) K2(CreateEventEx) K2(CreateMutex) K2(CreateMutexEx) K2(CreateSemaphore) K2(CreateSemaphoreEx) K2(OpenEvent) K2(OpenMutex) K2(OpenSemaphore)
    K(CreatePipe) K2(CreateNamedPipe) K(ConnectNamedPipe) K(DisconnectNamedPipe) K2(WaitNamedPipe) K(PeekNamedPipe) K(SetNamedPipeHandleState) K2(GetNamedPipeHandleState) K(GetNamedPipeInfo) K(TransactNamedPipe) K2(CallNamedPipe)
    K(GetNamedPipeClientProcessId) K(GetNamedPipeServerProcessId) K(GetNamedPipeClientSessionId) K(GetNamedPipeServerSessionId) V(ImpersonateNamedPipeClient)
    K2(CreateJobObject) K2(OpenJobObject) K(AssignProcessToJobObject) K(IsProcessInJob) K(SetInformationJobObject) K(QueryInformationJobObject) K(TerminateJobObject)
#define NZ(n) { "ntdll", "Nt" #n, f_Nt##n, NULL }, { "ntdll", "Zw" #n, f_Nt##n, NULL },
    NZ(SetEvent) NZ(ResetEvent) NZ(ClearEvent) NZ(PulseEvent) NZ(ReleaseMutant) NZ(ReleaseSemaphore) NZ(WaitForSingleObject) NZ(WaitForMultipleObjects)
    { NULL, NULL, NULL, NULL }
};
