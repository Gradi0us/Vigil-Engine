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
typedef struct Proc { struct Proc *next; Obj *ev, *primary; void (*destroy)(Obj *); Rec *rec; u32 pid, code; u64 launch; _Atomic bool done; bool child; struct Job *job; int channel; pthread_mutex_t transfer_mu; } Proc;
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
    int fd = pid ? rec_open(pid) : -1;
    Rec *r = fd >= 0 && rec_alive(fd) ? rec_map(fd) : NULL;
    if (fd >= 0) close(fd);
    if (!r || r->magic != REC_MAGIC) { if (r) munmap(r, REC_SIZE); return fail(c, E_PARAM); }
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
    bool gone = atomic_load(&p->done);
    proc_kill(p, U32(1)); obj_put(p->ev);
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
    u32 old = 1; if (p->rec) { old = !atomic_exchange(&p->rec->go, 1); futex_ring(&p->rec->go, INT_MAX); }
    obj_put(p->ev); return old;
}
F(SuspendThread) { u32 rights; Proc *p = foreign_thread(arg(c, 0), &rights); if (!p) return NEXT(SuspendThread); obj_put(p->ev); set_err(c, E_ACCESS); return ~0u; }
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
static Shared *shared_get(u64 h) { // NULL nếu không phải; không đụng LastError
    if (!atomic_load_explicit(&shared_open, memory_order_relaxed) || !(atomic_load_explicit(&shared_bits[(h >> 8) & 63], memory_order_relaxed) >> (h >> 2 & 63) & 1)) return NULL;
    u32 e = get_err(&self->cpu); Obj *o = handle_get(h, OBJ_SHARED); set_err(&self->cpu, e);
    return (Shared *)o;
}
static const char *bare(const char *n) { return !strncmp(n, "Local\\", 6) ? n + 6 : !strncmp(n, "Global\\", 7) ? n + 7 : !strncmp(n, "Session\\", 8) && strchr(n + 8, '\\') ? strchr(n + 8, '\\') + 1 : n; }
// name NULL: đối tượng không tên nhưng được thừa kế. create = false: chỉ mở cái đang có
static u64 sync_open(Cpu *c, const char *name, u32 type, u32 param, u32 state, bool own, bool create, u32 access) {
    Sync *hit = NULL, *room = NULL; bool old = false; u32 err = 0;
    if (name && strchr(bare(name), '\\')) return fail(c, E_NOPATH);
    if (name && strlen(bare(name)) >= sizeof(hit->name)) return fail(c, 206);
    table_lock();
    u32 *top = (u32 *)sync_mem; // ô 0 ghi số ô đã từng dùng
    for (u32 i = 1; i <= *top; i++) {
        Sync *s = sync_at(i);
        if (!s->type) { if (!room) room = s; continue; }
        if (!name || strncmp(s->name, bare(name), sizeof s->name)) continue;
        sync_prune(s);
        if (s->type) { hit = s; break; }
        room = s; // chủ cũ đã chết hết
    }
    if (hit) { old = true; if (hit->type != type) err = E_HANDLE; }
    else if (!create) err = E_NOFILE;
    else if (!room && *top < S_SLOTS - 1) room = sync_at(++*top);
    else if (!room) { for (u32 i = 1; i < S_SLOTS && !room; i++) { sync_prune(sync_at(i)); if (!sync_at(i)->type) room = sync_at(i); } if (!room) err = 1450; }
    if (!err && !hit) {
        hit = room; memset(hit, 0, 512); hit->type = type; hit->param = param; atomic_store(&hit->state, state);
        if (name) strcpy(hit->name, bare(name));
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
    F(fn) { u64 sa = arg(c, 0); char *n = text_arg(c, name_i, W); \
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
static u64 make_semaphore(Cpu *c, int name_i, bool w, ApiFn next) {
    char *n = text_arg(c, name_i, w); u64 sa = arg(c, 0);
    if (((!n || !*n) && !sa_inherit(sa)) || I32(2) <= 0 || I32(1) < 0 || I32(1) > I32(2) || !sync_ready()) { free(n); return next(c); }
    u64 h = sync_open(c, n && *n ? n : NULL, S_SEMAPHORE, U32(2), U32(1), false, true, ~0u); free(n);
    return with_inherit(h, sa);
}
#define SEM(fn, W) F(fn) { static ApiFn fn_; if (!fn_) fn_ = thread_api(#fn); return make_semaphore(c, 3, W, fn_); }
SEM(CreateSemaphoreW, true) SEM(CreateSemaphoreA, false) SEM(CreateSemaphoreExW, true) SEM(CreateSemaphoreExA, false)
#define OPEN(fn, W, type) F(fn) { char *n = text_arg(c, 2, W); if (!n || !sync_ready()) { free(n); return NEXT(fn); } u64 h = sync_open(c, n, type, 0, 0, false, false, U32(0)); free(n); if (h && U32(1)) handle_flag(h, 1); return h; }
OPEN(OpenEventW, true, S_EVENT) OPEN(OpenEventA, false, S_EVENT) OPEN(OpenMutexW, true, S_MUTEX) OPEN(OpenMutexA, false, S_MUTEX) OPEN(OpenSemaphoreW, true, S_SEMAPHORE) OPEN(OpenSemaphoreA, false, S_SEMAPHORE)

// Vùng nhớ có tên: tệp trong thư mục chạy. Ai còn mở thì giữ khóa đọc; không còn ai thì người tới sau làm lại từ đầu.
// Trả về fd, *size là cỡ. create: tạo nếu chưa có; *old báo là đã có. target khác NULL: vùng của một tệp thật
int named_section(const char *name, bool create, const char *target, u64 *size, u32 *prot, bool *old) {
    char p[PATH_MAX]; *old = false;
    if (!run_ready()) { errno = ENOSYS; return -1; }
    run_path(p, sizeof(p), 'm', bare(name), "");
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
    run_path(p, sizeof(p), 'm', bare(name), "");
    if (file_lock(fd, F_WRLCK, false) && !stat(p, &a) && !fstat(fd, &b) && a.st_ino == b.st_ino) unlink(p);
}
int named_section_file(int fd, char *path, size_t cap) { u64 t = 0; if (pread(fd, &t, 8, 32) != 8 || !t) return 0; ssize_t n = pread(fd, path, cap - 1, 64); if (n < 0) n = 0; path[n] = 0; return 1; } // 1: vùng của tệp thật

// ======== ống ========

// Đi kèm một File: ống có tên phía chủ (listen) hoặc phía khách. Kiểu thông điệp đặt 4 byte độ dài trước mỗi thông điệp.
typedef struct Pipe {
    char *name; bool server, message, read_message, nowait, overlapped, parted; int listen; u32 max, in, out;
    u32 left; bool have;                         // số byte còn lại của thông điệp đang đọc dở
    pthread_mutex_t r; sem_t w;                  // w: luồng ghi hộ có thể trả lại thay cho luồng đã gọi
} Pipe;
typedef struct Listener { struct Listener *next; int fd, refs; u32 count, max; bool message; char path[108 + PATH_MAX], name[]; } Listener;
static Listener *listeners;
MUTEX(pipe_mu);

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
    u64 h = file_wrap(fd, access, flags, p);
    return h ? h : fail(c, E_MEMORY);
}
static int pipe_connect(const char *name, bool *message, u32 *err) {
    char n[300], p[PATH_MAX];
    snprintf(n, sizeof(n), "%s", name); lower(n);
    *err = E_NOFILE;
    if (!run_ready()) return -1;
    for (int k = 0; k < 2; k++) {
        run_path(p, sizeof(p), 'n', n, k ? ".b" : ".m");
        int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
        if (fd < 0) return -1;
        if (!sock_connect(fd, p)) { *message = !k; return fd; }
        if (errno == EAGAIN) *err = E_PIPEBUSY;
        if (errno == ECONNREFUSED) unlink(p); // chủ ống đã chết mà không kịp dọn
        close(fd);
    }
    return -1;
}
u64 pipe_open(Cpu *c, const char *name, u32 access, u32 flags) { // CreateFile("\\.\pipe\...")
    bool message; u32 e; int fd = pipe_connect(name, &message, &e);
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
    if (!(open_mode & 3) || !max || max > 255) { free(full); set_err(c, E_PARAM); return BAD; }
    char n[300]; snprintf(n, sizeof(n), "%s", name); lower(n);
    LOCK(pipe_mu);
    Listener *l = listeners; while (l && strcmp(l->name, n)) l = l->next;
    if (l) { if (open_mode & 0x80000) err = E_ACCESS; else if (l->message != !!(mode & 4)) err = E_ACCESS; else if (l->count >= l->max) err = E_PIPEBUSY; }
    else if (!run_ready()) err = E_NOTSUPPORTED;
    else {
        bool message; u32 e;
        int probe = pipe_connect(name, &message, &e); // tiến trình khác đang giữ tên này
        if (probe >= 0) { close(probe); err = open_mode & 0x80000 ? E_ACCESS : E_PIPEBUSY; }
        else {
            run_path(path, sizeof(path), 'n', n, mode & 4 ? ".m" : ".b"); unlink(path);
            int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
            if (fd < 0 || sock_bind(fd, path) || listen(fd, 64)) { err = errno_to_win(errno); if (fd >= 0) close(fd); }
            else { l = calloc(1, sizeof(*l) + strlen(n) + 1); if (!l) die("hết bộ nhớ"); l->fd = fd; l->max = max; l->message = mode & 4; strcpy(l->name, n); snprintf(l->path, sizeof(l->path), "%s", path); l->next = listeners; listeners = l; }
        }
    }
    int fd = -1; Pipe *p = NULL;
    if (!err) { l->count++; l->refs++; p = calloc(1, sizeof(*p)); if (!p) die("hết bộ nhớ"); p->server = true; p->message = l->message; p->read_message = mode & 2; p->nowait = mode & 1; p->listen = fcntl(l->fd, F_DUPFD_CLOEXEC, 3); p->max = max; p->out = U32(4); p->in = U32(5); p->name = strdup(n); fd = fcntl(l->fd, F_DUPFD_CLOEXEC, 3); }
    UNLOCK(pipe_mu);
    free(full);
    if (err) { set_err(c, err); return BAD; }
    close(fd); // chưa có khách: File mang fd -1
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
            if (!--l->refs) { *q = l->next; unlink(l->path); close(l->fd); free(l); }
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
    if (p->message && !p->have) { ssize_t k = full_io(fd, &p->left, 4, false); if (k != 4) err = E_BROKENPIPE; else p->have = true; }
    if (!err) {
        u32 want = p->message && p->left < n ? p->left : n;
        if (want || !p->message) {
            do r = read(fd, buf, want); while (r < 0 && errno == EINTR);
            if (r < 0 && errno == EFAULT) { void *t = malloc(want); if (t) { r = read(fd, t, want); if (r > 0) memcpy(buf, t, (size_t)r); free(t); } }
            if (r <= 0 && want) err = E_BROKENPIPE;
        }
        if (r > 0) *done = (u32)r;
        if (p->message && !err) { p->left -= *done; if (!p->left) p->have = false; else if (p->read_message) err = E_MOREDATA; }
    }
    UNLOCK(p->r);
    return err;
}
static bool readable(File *f) { Pipe *p = f->pipe; if (p->message && p->have) return true; struct pollfd q = { f->fd, POLLIN, 0 }; return f->fd < 0 || poll(&q, 1, 0) > 0; }

// Việc chưa xong của handle mở với OVERLAPPED: một luồng canh mọi fd rồi báo xong như nhân Windows
typedef struct IoOp { struct IoOp *next; File *f; void *buf; u32 n; u64 ov; int kind; u64 id; } IoOp; // kind: 0 đọc, 1 ghi, 2 chờ khách
static IoOp *ops; static u64 op_id; static int op_bell = -1;
MUTEX(op_mu);
static u32 pipe_accept(File *f) { // 0 là đã có khách
    f->pipe->parted = false; int fd = accept4(f->pipe->listen, NULL, NULL, SOCK_CLOEXEC);
    if (fd < 0) return errno == EAGAIN || errno == EINTR || errno == ECONNABORTED ? E_LISTENING : errno_to_win(errno);
    f->pipe->have = false; f->pipe->left = 0;
    atomic_store((_Atomic int *)&f->fd, fd);
    return 0;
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
        for (int i = 1; i < n; i++) if (q[i].revents) {
            IoOp *hit = NULL, *first = NULL;
            LOCK(op_mu); // việc đọc của cùng một ống xong theo đúng thứ tự gọi
            // Trong lúc poll, pipe_cancel có thể đã giải phóng và tái dùng địa chỉ cũ.
            for (hit = ops; hit && hit->id != ids[i]; hit = hit->next) {}
            if (hit) for (first = ops; first != hit; first = first->next)
                if (first->kind == hit->kind && first->f == hit->f) break;
            if (hit == first && hit) for (IoOp **p = &ops; *p; p = &(*p)->next) if (*p == hit) { *p = hit->next; break; }
            UNLOCK(op_mu);
            if (!hit || hit != first) continue;
            u32 done = 0, err;
            if (hit->kind == 2) {
                if (hit->f->fd >= 0) err = E_PIPECONNECTED; else err = pipe_accept(hit->f);
                if (err == E_LISTENING) { LOCK(op_mu); hit->next = ops; ops = hit; UNLOCK(op_mu); continue; } // bản khác của ống nhận mất khách này
            } else err = pipe_io(hit->f, hit->buf, hit->n, &done, hit->kind == 1);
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
static void pipe_late(File *f) { // khách đã vào mà chủ chưa gọi ConnectNamedPipe: Windows coi như đã nối
    if (f->fd >= 0 || !f->pipe->server || f->pipe->parted || f->pipe->listen < 0) return;
    struct pollfd q = { f->pipe->listen, POLLIN, 0 }; if (poll(&q, 1, 0) > 0) pipe_accept(f);
}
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
F(ConnectNamedPipe) {
    File *f = pipe_get(c, arg(c, 0)); Ov *ov = P(Ov, 1); u64 r;
    if (!f) return 0;
    if (!f->pipe->server) r = fail(c, 1); else if (f->fd >= 0) { char b; ssize_t k = recv(f->fd, &b, 1, MSG_PEEK | MSG_DONTWAIT); r = fail(c, k == 0 ? E_NODATA : E_PIPECONNECTED); }
    else if (f->pipe->listen < 0) r = fail(c, E_NOTCONNECTED);
    else {
        struct pollfd q = { f->pipe->listen, POLLIN, 0 };
        if (ov && f->pipe->overlapped) { fcntl(f->pipe->listen, F_SETFL, O_NONBLOCK); u32 e = pipe_accept(f); r = e == E_LISTENING ? op_queue(c, f, 2, NULL, 0, ov) : e ? fail(c, e) : fail(c, E_PIPECONNECTED); }
        else if (poll(&q,1,0)>0 && (q.revents & POLLIN)) {
            // A client opened the pipe before ConnectNamedPipe. Keep the
            // accepted endpoint, but report the Windows pre-connected state.
            u32 e = pipe_accept(f);
            r = fail(c,e ? e : E_PIPECONNECTED);
        }
        else if (f->pipe->nowait) r = fail(c, E_LISTENING);
        else { u32 e; while ((e = poll(&q, 1, 50) > 0 ? pipe_accept(f) : E_LISTENING) == E_LISTENING) wait_objs(0, NULL, false, 0, false); r = e ? fail(c, e) : 1; }
    }
    obj_put(&f->o);
    return r;
}
F(DisconnectNamedPipe) {
    File *f = pipe_get(c, arg(c, 0)); if (!f) return 0;
    pipe_cancel(f, 0);
    int fd = f->pipe->server ? atomic_exchange((_Atomic int *)&f->fd, -1) : -1;
    if (fd >= 0) { shutdown(fd, SHUT_RDWR); close(fd); f->pipe->parted = true; }
    obj_put(&f->o);
    return fd >= 0 ? 1 : fail(c, E_NOTCONNECTED);
}
static u64 wait_pipe(Cpu *c, bool w) { // có chủ đang nghe là được: khách nối vào thì xếp hàng chờ chủ nhận
    char *full = text_arg(c, 0, w), n[300], p[PATH_MAX]; const char *name = full ? pipe_name(full) : NULL; struct stat s; bool ok = false;
    if (name && run_ready()) { snprintf(n, sizeof(n), "%s", name); lower(n); for (int k = 0; k < 2 && !ok; k++) { run_path(p, sizeof(p), 'n', n, k ? ".b" : ".m"); ok = !stat(p, &s); } }
    free(full);
    return ok ? 1 : fail(c, name ? E_NOFILE : E_NAME);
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
        else if (p && p->message) { // chỉ xem trong một thông điệp
            u32 skip = 0, len = p->left; u8 *t;
            if (!p->have) { if (avail >= 4 && recv(f->fd, &len, 4, MSG_PEEK | MSG_DONTWAIT) == 4) skip = 4; else len = 0; }
            u32 here = (u32)avail - (skip && (u32)avail >= skip ? skip : 0);
            n = buf ? cap < len ? cap : len : 0; if (n > here) n = here;
            if (n && (t = malloc(n + skip))) { ssize_t k = recv(f->fd, t, n + skip, MSG_PEEK | MSG_DONTWAIT); if (k > (ssize_t)skip) memcpy(buf, t + skip, n = (u32)k - skip); free(t); }
            avail = (int)(here < len ? here : p->read_message ? len : here); left = len - n;
        } else if (buf && cap && avail) { ssize_t k = recv(f->fd, buf, cap, MSG_PEEK | MSG_DONTWAIT); if (k > 0) n = (u32)k; }
    }
    obj_put(&f->o);
    if (err) return fail(c, err);
    if (P(u32, 3)) *P(u32, 3) = n;
    if (P(u32, 4)) *P(u32, 4) = (u32)avail;
    if (P(u32, 5)) *P(u32, 5) = left;
    return 1;
}
F(SetNamedPipeHandleState) {
    File *f = (File *)handle_get(arg(c, 0), OBJ_FILE); if (!f) return 0;
    if (f->pipe && P(u32, 1)) { u32 m = *P(u32, 1); if ((m & ~3u) || ((m & 2) && !f->pipe->message)) { obj_put(&f->o); return fail(c, E_PARAM); } f->pipe->read_message = m & 2; f->pipe->nowait = m & 1; }
    obj_put(&f->o); return 1;
}
static u64 pipe_state(Cpu *c, bool w) {
    File *f = pipe_get(c, arg(c, 0)); if (!f) return 0;
    if (P(u32, 1)) *P(u32, 1) = (f->pipe->read_message ? 2 : 0) | f->pipe->nowait;
    if (P(u32, 2)) *P(u32, 2) = 1;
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
    if (P(u32, 1)) *P(u32, 1) = p ? (p->server ? 1u : 0) | (p->message ? 4u : 0) : 0;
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
    err = pipe_io(f, P(void, 1), U32(2), &done, true);
    u64 r = err ? fail(c, err) : pipe_rw(c, f, P(void, 3), U32(4), P(u32, 5), P(Ov, 6), false);
    obj_put(&f->o); return r;
}
static u64 call_pipe(Cpu *c, bool w) {
    char *full = text_arg(c, 0, w); const char *name = full ? pipe_name(full) : NULL; bool message; u32 e = E_NAME, done = 0; int fd = name ? pipe_connect(name, &message, &e) : -1;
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
static u64 start_std[3]; static Buf start_buf; static u32 start_handles;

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
    int rec = (int)get32(&b); u32 parent = get32(&b), flags = get32(&b);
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
            if (kind == H_PIPE && (p = calloc(1, sizeof(*p)))) { pthread_mutex_init(&p->r, NULL); sem_init(&p->w, 0, 1); p->listen = -1; p->max = 255; p->message = x & 1; p->read_message = x & 2; p->overlapped = flags & 0x40000000; p->name = strdup(name ? name : ""); }
            o = file_obj(fd, a, flags, p, name && !p ? name : NULL);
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
    for (int i = 0; i < 3; i++) if (start_std[i]) std_handle_set(i, start_std[i]);
    pipe_receiver_start();
    start_handles = 0; // vùng đệm để lại: đường dẫn và dòng lệnh trỏ vào đó
}

static void describe(Buf *b, u64 h, int *keep, int *keep_n) { // một handle được thừa kế
    Obj *o = handle_get(h, OBJ_ANY); int fd = -1; u32 kind = 0, a = 0, flags = 0; u64 x = 0; const char *name = NULL;
    if (!o) return;
    if (o->type == OBJ_FILE) { File *f = (File *)o; if (f->fd >= 0) { kind = f->pipe ? H_PIPE : H_FILE; fd = f->fd; a = f->access; flags = f->flags; if (f->pipe) { x = f->pipe->message | (f->pipe->read_message ? 2 : 0); name = f->pipe->name; } else name = f->host; } }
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

struct Job; static void job_adopt(Proc *p);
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
        put64(&b, given[i]);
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
    if (!line) return E_PARAM;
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
    if (!exe[0] && !(app ? is_file(name, exe, cap) : search_exe(name, exe, cap))) return strpbrk(name, "\\/") && !app ? E_NOFILE : E_NOFILE;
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
    char *quoted = NULL;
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
        job_adopt(p);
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

typedef struct Job { Obj o; struct Job *next; Sync *slot; JobData *data; u64 port, key; } Job;
static Job *my_job; // job mà chính tiến trình này đã tự xin vào: con mở ra sau đó cũng vào theo
MUTEX(job_mu);
static void job_kill(Job *j, u32 code) {
    for (u32 i = 0; i < j->data->n; i++) {
        int fd = rec_open(j->data->pids[i]); Rec *r = fd >= 0 && rec_alive(fd) ? rec_map(fd) : NULL;
        if (r) { rec_finish(r, code); kill((pid_t)j->data->pids[i], SIGKILL); munmap(r, REC_SIZE); }
        if (fd >= 0) close(fd);
    }
}
static void job_destroy(Obj *o) {
    Job *j = (Job *)o;
    if (j->slot) {
        table_lock();
        sync_prune(j->slot);
        sync_hold(j->slot, (u32)getpid(), -1);
        if (!j->slot->hold_n && (j->data->limits & 0x2000)) job_kill(j, 0);
        table_unlock();
    } else {
        if (j->data->limits & 0x2000) job_kill(j, 0);
        free(j->data);
    }
    free(j);
}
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
static void job_unlock(Job *j) { if (j->slot) table_unlock(); else { UNLOCK(job_mu); } } // KILL_ON_JOB_CLOSE
static void job_add(Job *j, u32 pid) { job_lock(j); if (j->data->n < 512) j->data->pids[j->data->n++] = pid; j->data->total++; job_unlock(j); if (j->port) { Obj *p = handle_get(j->port, OBJ_ANY); if (p) port_complete(p, j->key, pid, 6, 0); obj_put(p); } }
static void job_adopt(Proc *p) { if (my_job) job_add(my_job, p->pid); }
static Job *job_get(Cpu *c, u64 h) { Job *j = (Job *)handle_get(h, OBJ_OTHER); if (j && j->o.destroy != job_destroy && !named_is(&j->o, job_destroy)) { obj_put(&j->o); set_err(c, E_HANDLE); return NULL; } return j; }
AW(CreateJobObject) {
    char *n = text_arg(c, 1, w); if (n && *n && sync_ready()) {
        u64 result = sync_open(c, n, S_JOB, 0, 0, false, true, ~0u);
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
    Job *j = job_get(c, arg(c, 0)); if (!j) return 0;
    if (is_me(arg(c, 1))) { if (!my_job) { obj_ref(&j->o); my_job = j; } obj_put(&j->o); return 1; }
    Proc *p = proc_get(arg(c, 1)); if (!p) { obj_put(&j->o); return 0; }
    job_add(j, p->pid); p->job = j; obj_put(p->ev); obj_put(&j->o); return 1;
}
F(IsProcessInJob) { bool in = false; if (is_me(arg(c, 0))) in = my_job != NULL; else { Proc *p = proc_get(arg(c, 0)); if (!p) return 0; in = p->job != NULL; obj_put(p->ev); } *P(u32, 2) = in; return 1; }
F(SetInformationJobObject) {
    Job *j = job_get(c, arg(c, 0)); u32 k = U32(1), n = U32(3); u8 *in = P(u8, 2); if (!j) return 0;
    if ((k == 2 || k == 9) && n >= 64) { job_lock(j); j->data->limits = *(u32 *)(in + 16); j->data->max = *(u32 *)(in + 40); memcpy(j->data->info, in, n < sizeof(j->data->info) ? n : sizeof(j->data->info)); job_unlock(j); }
    else if (k == 7 && n >= 16) { j->key = *(u64 *)in; j->port = *(u64 *)(in + 8); }
    obj_put(&j->o); return 1;
}
F(QueryInformationJobObject) {
    Job *j = arg(c, 0) ? job_get(c, arg(c, 0)) : my_job ? (Job *)obj_ref(&my_job->o) : NULL; u32 k = U32(1), n = U32(3), need = k == 1 ? 48 : k == 2 ? 64 : k == 9 ? 144 : k == 3 ? 8 : 0; u8 *o = P(u8, 2), b[144] = { 0 };
    if (!j) return arg(c, 0) ? 0 : fail(c, E_ACCESS);
    if (!need || n < need) { obj_put(&j->o); return fail(c, need ? 24 : E_PARAM); }
    job_lock(j); u32 alive = 0; for (u32 i = 0; i < j->data->n; i++) { int fd = rec_open(j->data->pids[i]); if (fd >= 0) { if (rec_alive(fd)) { if (k == 3 && 16 + 8 * alive <= n) *(u64 *)(o + 8 + 8 * alive) = j->data->pids[i]; alive++; } close(fd); } }
    if (k == 3) { ((u32 *)o)[0] = alive; ((u32 *)o)[1] = 8 + 8 * alive <= n ? alive : (n - 8) / 8; }
    else { if (k == 1) { ((u32 *)b)[9] = j->data->total; ((u32 *)b)[10] = alive; } else memcpy(b, j->data->info, need); memcpy(o, b, need); }
    if (P(u32, 4)) *P(u32, 4) = k == 3 ? 8 + 8 * alive : need;
    job_unlock(j);
    obj_put(&j->o); return 1;
}
F(TerminateJobObject) { Job *j = job_get(c, arg(c, 0)); if (!j) return 0; job_lock(j); job_kill(j, U32(1)); job_unlock(j); obj_put(&j->o); return 1; }

// ======== cmd.exe nhỏ: đủ cho "cmd /c ..." và tệp .bat đơn giản của bộ cài và trình khởi chạy ========
// Có: echo, set, cd, if (exist, errorlevel, so chuỗi), goto, call, start, del, copy, move, md, rd, type, exit, &, &&, ||, chuyển hướng ra tệp.
// Chưa có: for, ngoặc nhiều dòng, ống giữa hai lệnh, ký tự đại diện. Gặp thì báo và trả mã 1.

typedef struct { char **line; int n, at; char *arg[10]; int argc; } Batch;
static u32 cmd_level; static bool cmd_quit, cmd_echo = true;
static void say(const char *f, ...) { va_list a; va_start(a, f); vdprintf(1, f, a); va_end(a); }
static void expand(const char *s, char *o, size_t cap, const Batch *b) {
    size_t n = 0;
    #define ADD(t) do { const char *t_ = (t); while (*t_ && n + 1 < cap) o[n++] = *t_++; } while (0)
    while (*s && n + 1 < cap) {
        if (*s != '%') { o[n++] = *s++; continue; }
        const char *e; char t[1100];
        if (b && s[1] == '%') { o[n++] = '%'; s += 2; }
        else if (b && s[1] == '*') { for (int i = 1; i < b->argc; i++) { if (i > 1) ADD(" "); ADD(b->arg[i]); } s += 2; }
        else if (b && s[1] >= '0' && s[1] <= '9') { int i = s[1] - '0'; if (i < b->argc) ADD(b->arg[i]); s += 2; }
        else if (b && s[1] == '~') { // %~1, %~dp0, %~f0, %~nx0
            const char *p = s + 2; bool d = false, full = false, name = false; for (; *p && (*p < '0' || *p > '9') && p - s < 8; p++) { if (*p == 'd' || *p == 'p') d = true; if (*p == 'f') full = true; if (*p == 'n' || *p == 'x') name = true; }
            int i = *p >= '0' && *p <= '9' ? *p - '0' : 10; char v[1024] = ""; if (i < b->argc) snprintf(v, sizeof(v), "%s", b->arg[i]);
            if (v[0] == '"') { memmove(v, v + 1, strlen(v)); char *q = strchr(v, '"'); if (q) *q = 0; }
            if ((d || full || name) && path_full(v, t, sizeof(t))) { char *k = strrchr(t, '\\'); if (name && !d) ADD(k ? k + 1 : t); else { if (d && !name && k) k[1] = 0; ADD(t); } } else ADD(v);
            s = *p ? p + 1 : p;
        } else if ((e = strchr(s + 1, '%')) && e > s + 1 && e - s < 256) {
            snprintf(t, sizeof(t), "%.*s", (int)(e - s - 1), s + 1);
            char *v = env_dup(t), num[32];
            if (!v && !strcasecmp(t, "errorlevel")) { snprintf(num, sizeof(num), "%d", (i32)cmd_level); ADD(num); } else if (!v && !strcasecmp(t, "cd")) { cwd_get(t, sizeof(t)); ADD(t); } else if (v) ADD(v); else if (!b) { o[n++] = '%'; s++; free(v); continue; }
            free(v); s = e + 1;
        } else { if (!b) o[n++] = '%'; s++; }
    }
    o[n] = 0;
}
static char *word(char **p) { // tách một từ, giữ nguyên dấu nháy bên trong trừ cặp bao ngoài; sửa ngay trên chuỗi
    char *s = *p; while (*s == ' ' || *s == '\t' || *s == ',' || *s == ';' || *s == '=') s++;
    if (!*s) { *p = s; return NULL; }
    char *r = s; bool q = false;
    for (; *s && (q || (*s != ' ' && *s != '\t')); s++) if (*s == '"') q = !q;
    if (*s) *s++ = 0;
    *p = s;
    size_t n = strlen(r); if (n > 1 && r[0] == '"' && r[n - 1] == '"') { r[n - 1] = 0; r++; }
    return r;
}
static u32 run_line(char *s, Batch *b);
static u32 run_batch(const char *line) { // chạy tệp .bat đứng đầu dòng lệnh
    char copy[8192], host[PATH_MAX], *p = copy; Batch b = { 0 }; snprintf(copy, sizeof(copy), "%s", line);
    for (char *w; b.argc < 10 && (w = word(&p));) b.arg[b.argc++] = w;
    if (!b.argc || (!is_file(b.arg[0], host, sizeof(host)) && !search_exe(b.arg[0], host, sizeof(host)))) { say("'%s' is not recognized as an internal or external command.\r\n", b.argc ? b.arg[0] : ""); return 1; }
    char full[PATH_MAX]; if (tail_of(b.arg[0]) == b.arg[0]) { path_win(host, full, sizeof(full)); b.arg[0] = full; }
    FILE *f = fopen(host, "r"); char t[8192]; if (!f) return 1;
    while (fgets(t, sizeof(t), f)) { t[strcspn(t, "\r\n")] = 0; char **m = realloc(b.line, ((size_t)b.n + 1) * sizeof(*m)); if (!m) break; b.line = m; b.line[b.n++] = strdup(t); }
    fclose(f);
    while (b.at < b.n && !cmd_quit) { char *l = b.line[b.at++], big[8192]; while (*l == ' ' || *l == '\t') l++; if (b.at == 1 && !strncmp(l, "\xef\xbb\xbf", 3)) l += 3; bool quiet = *l == '@'; if (quiet) l++; if (*l == ':' || !*l) continue; if (cmd_echo && !quiet) { cwd_get(t, sizeof(t)); say("\r\n%s>%s\r\n", t, l); } expand(l, big, sizeof(big), &b); cmd_level = run_line(big, &b); }
    for (int i = 0; i < b.n; i++) free(b.line[i]);
    free(b.line);
    return cmd_level;
}
static u32 run_program(char *s, bool wait, const char *cwd, int show) {
    u32 code = 0; char name[1024], host[PATH_MAX], *t = strdup(s), *p = t, *w = word(&p); snprintf(name, sizeof(name), "%s", w ? w : ""); free(t);
    bool found = search_exe(name, host, sizeof(host)); // cho phép tên không đuôi trỏ vào .bat, .cmd
    for (int k = 0; !found && k < 2; k++) { char n[1100]; snprintf(n, sizeof(n), "%s%s", name, k ? ".cmd" : ".bat"); found = search_exe(n, host, sizeof(host)); if (found && wait) { char l[8192]; const char *rest = strstr(s, name); snprintf(l, sizeof(l), "\"%s\" %s", n, rest ? rest + strlen(name) : ""); return run_batch(l); } }
    if (found && is_script(host) && wait) return run_batch(s);
    u32 e = proc_run(NULL, s, cwd, show, wait, &code, NULL);
    if (e == E_NOFILE) { say("'%s' is not recognized as an internal or external command,\r\noperable program or batch file.\r\n", name); return 9009; }
    if (e) { say("%s: error %u\r\n", name, e); return 1; }
    return code;
}
static u32 report_fs(u32 e) { if (e) say(e == E_NOFILE || e == E_NOPATH ? "The system cannot find the file specified.\r\n" : e == E_EXISTS ? "A subdirectory or file already exists.\r\n" : "Access is denied.\r\n"); return e != 0; }
static u32 run_simple(char *s, Batch *b) {
    while (*s == ' ' || *s == '\t' || *s == '@') s++;
    for (size_t n = strlen(s); n && (s[n - 1] == ' ' || s[n - 1] == '\t');) s[--n] = 0;
    if (!*s) return cmd_level;
    size_t k = strcspn(s, " \t/.:=\\\"("); char *rest = s + k, name[32]; snprintf(name, sizeof(name), "%.*s", (int)(k < 31 ? k : 31), s);
    #define IS(n) (!strcasecmp(name, n))
    if (*rest == '\\' || *rest == ':' || (*rest == '.' && !IS("echo") && !IS("cd"))) return run_program(s, true, NULL, 1); // "a.exe", "C:\x"
    char *a = rest; while (*a == ' ' || *a == '\t') a++;
    if (IS("echo")) { if (!strcasecmp(a, "off")) cmd_echo = false; else if (!strcasecmp(a, "on")) cmd_echo = true; else if (!*rest) say("ECHO is %s.\r\n", cmd_echo ? "on" : "off"); else say("%s\r\n", *rest == ' ' ? rest + 1 : rest + 1); return 0; }
    if (IS("rem") || IS("title") || IS("cls") || IS("setlocal") || IS("endlocal") || IS("color") || IS("chcp") || IS("verify") || IS("break") || IS("pause")) return cmd_level;
    if (IS("exit")) { bool local = !strncasecmp(a, "/b", 2); if (local) { a += 2; if (b) b->at = b->n; else cmd_quit = true; } else cmd_quit = true; while (*a == ' ') a++; return *a ? (u32)strtoll(a, NULL, 0) : cmd_level; }
    if (IS("ver")) { say("\r\nMicrosoft Windows [Version 10.0.19045.5011]\r\n"); return 0; }
    if (IS("set")) { if (*a == '"') { a++; char *q = strrchr(a, '"'); if (q) *q = 0; } char *e = strchr(a, '='); if (e && *a != '/') { *e = 0; env_set(a, e[1] ? e + 1 : NULL); return 0; } if (*a == '/') { say("set %s: not supported\r\n", a); return 1; } int n; char **v = env_copy(&n); u32 r = *a != 0; for (int i = 0; i < n; i++) if (v[i][0] != '=' && !strncasecmp(v[i], a, strlen(a))) { say("%s\r\n", v[i]); r = 0; } env_free(v, n); return r; }
    if (IS("cd") || IS("chdir")) { if (!strncasecmp(a, "/d", 2)) { a += 2; while (*a == ' ') a++; } if (*a == '"') { a++; char *q = strchr(a, '"'); if (q) *q = 0; } if (!*a) { char t[4096]; cwd_get(t, sizeof(t)); say("%s\r\n", t); return 0; } u32 e = cwd_set(a); if (e) say("The system cannot find the path specified.\r\n"); return e != 0; }
    if (IS("goto")) { if (!b) return 1; if (*a == ':') a++; if (!strcasecmp(a, "eof")) { b->at = b->n; return cmd_level; } for (int i = 0; i < b->n; i++) { char *l = b->line[i]; while (*l == ' ' || *l == '\t') l++; if (*l == ':' && !strncasecmp(l + 1, a, strcspn(l + 1, " \t")) && strlen(a) == strcspn(l + 1, " \t")) { b->at = i + 1; return cmd_level; } } say("The system cannot find the batch label specified - %s\r\n", a); b->at = b->n; return 1; }
    if (IS("call")) { if (*a == ':') { say("call :label: not supported\r\n"); return 1; } return run_program(a, true, NULL, 1); }
    if (IS("start")) {
        bool wait = false; char cwd[1024] = "";
        if (*a == '"') { char *q = strchr(a + 1, '"'); if (q) { a = q + 1; while (*a == ' ') a++; } } // tiêu đề cửa sổ
        while (*a == '/') { char *n = a + strcspn(a, " "); if (!strncasecmp(a, "/w", 2)) wait = true; if (!strncasecmp(a, "/d", 2)) { char *p = a[2] == ' ' ? n : a + 2, *w = word(&p); if (w) snprintf(cwd, sizeof(cwd), "%s", w); n = p; } a = n; while (*a == ' ') a++; }
        return *a ? run_program(a, wait, cwd[0] ? cwd : NULL, 1) : 0;
    }
    if (IS("if")) {
        bool no = false, ok = false, ci = false, bad = false; char *w;
        for (;;) { if (!strncasecmp(a, "not ", 4)) { no = !no; a += 4; } else if (!strncasecmp(a, "/i ", 3)) { ci = true; a += 3; } else break; while (*a == ' ') a++; }
        if (!strncasecmp(a, "exist ", 6)) { a += 6; w = word(&a); char h[PATH_MAX]; struct stat st; ok = w && path_host(w, h, sizeof(h)) && !stat(h, &st); }
        else if (!strncasecmp(a, "errorlevel ", 11)) { a += 11; w = word(&a); ok = w && (i32)cmd_level >= atoi(w); }
        else if (!strncasecmp(a, "defined ", 8)) { a += 8; w = word(&a); char *v = w ? env_dup(w) : NULL; ok = v != NULL; free(v); }
        else { char *e = strstr(a, "=="); if (!e) { char *x = word(&a), *op = word(&a), *y = word(&a); int d = x && y ? atoi(x) - atoi(y) : 0; bad = !op || !y; if (!bad) ok = !strcasecmp(op, "equ") ? !strcasecmp(x, y) : !strcasecmp(op, "neq") ? strcasecmp(x, y) != 0 : !strcasecmp(op, "lss") ? d < 0 : !strcasecmp(op, "leq") ? d <= 0 : !strcasecmp(op, "gtr") ? d > 0 : d >= 0; }
            else { *e = 0; char *x = a; a = e + 2; while (*a == ' ') a++; for (char *q = e; q > x && q[-1] == ' ';) *--q = 0; bool q = false; char *y = a; for (; *a && (q || *a != ' '); a++) if (*a == '"') q = !q; if (*a) *a++ = 0; ok = !(ci ? strcasecmp(x, y) : strcmp(x, y)); } }
        while (*a == ' ') a++;
        if (*a == '(') { char *q = strrchr(a, ')'); if (!q) bad = true; else { *q = 0; a++; char *other = strstr(q + 1, "else"); if (ok == no) { if (!other) return cmd_level; a = other + 4; while (*a == ' ' || *a == '(') a++; char *z = strrchr(a, ')'); if (z) *z = 0; ok = !no; } } }
        if (bad) { say("The syntax of the command is incorrect.\r\n"); return 1; }
        return ok != no ? run_line(a, b) : cmd_level;
    }
    if (IS("md") || IS("mkdir")) { char *w = word(&a); return w ? report_fs(fs_mkdir(w)) : 1; }
    if (IS("rd") || IS("rmdir")) { bool all = false; char *w; while ((w = word(&a)) && *w == '/') all |= !strcasecmp(w, "/s"); return w ? report_fs(fs_delete(w, true, all)) : 1; }
    if (IS("del") || IS("erase")) { u32 r = 0; for (char *w; (w = word(&a));) if (*w != '/') r = fs_delete(w, false, false); if (r) say("Could Not Find %s\r\n", rest + 1); return 0; }
    if (IS("copy") || IS("move") || IS("ren") || IS("rename")) { char *w, *v[2] = { 0 }; int n = 0; while ((w = word(&a))) if (*w != '/' && n < 2) v[n++] = w; u32 e = n < 1 ? E_NOFILE : IS("copy") ? fs_copy(v[0], n > 1 ? v[1] : ".") : fs_move(v[0], n > 1 ? v[1] : ".", IS("ren") || IS("rename")); if (!e && !IS("ren") && !IS("rename")) say("        1 file(s) %s.\r\n", IS("copy") ? "copied" : "moved"); return report_fs(e); }
    if (IS("type")) { char *w = word(&a), h[PATH_MAX], t[4096]; int fd = w && path_host(w, h, sizeof(h)) ? open(h, O_RDONLY | O_CLOEXEC) : -1; ssize_t n; if (fd < 0) return report_fs(E_NOFILE); while ((n = read(fd, t, sizeof(t))) > 0) if (write(1, t, (size_t)n) < 0) break; close(fd); return 0; }
    if (IS("timeout")) { char *w = word(&a); if (w && *w == '/') w = word(&a); nap((w ? atoi(w) : 1) * 1000000000ll); return 0; }
    if (IS("for") || *s == '(') { say("%s: not supported\r\n", name[0] ? name : "("); return 1; }
    return run_program(s, true, NULL, 1);
}
static u32 run_line(char *s, Batch *b) { // tách &, &&, || và chuyển hướng, rồi chạy từng lệnh
    u32 r = cmd_level; bool go = true;
    while (*s && !cmd_quit) {
        bool q = false; char *e = s, op = 0; int depth = 0, save[3] = { -1, -1, -1 }; char *file[3] = { 0 }; bool more[3] = { 0 }, both = false; char next = 0;
        for (; *e; e++) { if (*e == '"') q = !q; else if (!q && *e == '^' && e[1]) { memmove(e, e + 1, strlen(e)); } else if (!q && *e == '(') depth++; else if (!q && *e == ')') depth--; else if (!q && depth <= 0 && (*e == '&' || *e == '|') && !(e > s && e[-1] == '>')) { op = *e; next = e[1]; break; } }
        char *after = e + (op ? next == op ? 2 : 1 : 0); if (op) *e = 0;
        if (op == '|' && next != '|') { say("pipes between commands are not supported\r\n"); return 1; }
        q = false; if (depth || strncasecmp(s, "if ", 3)) for (char *p = s; *p; p++) { // tìm >, >>, <
            if (*p == '"') q = !q;
            if (q || (*p != '>' && *p != '<')) continue;
            char *cut = p; int fd = *p == '<' ? 0 : 1; if (p > s && (p[-1] == '1' || p[-1] == '2') && (p - 1 == s || p[-2] == ' ')) { fd = p[-1] - '0'; cut = p - 1; }
            bool add = *p == '>' && p[1] == '>'; p += add ? 2 : 1;
            if (*p == '&') { both = true; char *z = p + 2; memmove(cut, z, strlen(z) + 1); p = cut - 1; if (p < s) p = s; continue; }
            char *tail = p, *w = word(&tail); if (w) { file[fd] = strdup(w); more[fd] = add; }
            memmove(cut, tail, strlen(tail) + 1); p = cut > s ? cut - 1 : s; if (!*p) break;
        }
        if (go) {
            bool ok = true;
            for (int i = 0; i < 3; i++) if (file[i]) { char h[PATH_MAX]; int fd = path_host(file[i], h, sizeof(h)) ? open(h, i ? O_WRONLY | O_CREAT | O_CLOEXEC | (more[i] ? O_APPEND : O_TRUNC) : O_RDONLY | O_CLOEXEC, 0666) : -1; if (fd < 0) { ok = false; break; } save[i] = fcntl(i, F_DUPFD_CLOEXEC, 10); dup2(fd, i); close(fd); }
            if (both && ok) { save[2] = fcntl(2, F_DUPFD_CLOEXEC, 10); dup2(1, 2); }
            r = ok ? run_simple(s, b) : report_fs(E_NOPATH);
            for (int i = 0; i < 3; i++) if (save[i] >= 0) { dup2(save[i], i); close(save[i]); }
            cmd_level = r;
        }
        for (int i = 0; i < 3; i++) free(file[i]);
        go = op == '&' && next == '&' ? !r : op == '|' ? r != 0 : true;
        s = after;
    }
    return r;
}
// args: phần sau "cmd.exe" trong dòng lệnh. Trả về mã thoát
u32 cmd_main(const char *args) {
    char line[8192], big[8192]; const char *p = args; bool strict = false;
    for (;;) {
        while (*p == ' ') p++;
        if (*p != '/') break;
        char k = (char)(p[1] | 32); p += 2; if (k == 's') strict = true;
        if (k == 'c' || k == 'k' || k == 'r') {
            while (*p == ' ') p++;
            snprintf(line, sizeof(line), "%s", p); size_t n = strlen(line);
            int quotes = 0; for (size_t i = 0; i < n; i++) quotes += line[i] == '"';
            char *last = strrchr(line, '"');
            if (line[0] == '"' && (strict || quotes > 2 || strpbrk(line, "&<>()@^|") || !last || last[1])) { if (quotes > 2 || strict || (last && !last[1])) { if (last > line) memmove(last, last + 1, strlen(last)); memmove(line, line + 1, strlen(line)); } } // luật bỏ dấu nháy ngoài của cmd /?
            expand(line, big, sizeof(big), NULL);
            u32 r = run_line(big, NULL);
            return r;
        }
        while (*p && *p != ' ' && *p != '/') p++;
    }
    while (!cmd_quit && fgets(line, sizeof(line), stdin)) { line[strcspn(line, "\r\n")] = 0; expand(line, big, sizeof(big), NULL); cmd_level = run_line(big, NULL); }
    return cmd_level;
}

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
