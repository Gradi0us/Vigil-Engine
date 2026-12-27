// Ghép vào frame_log_impl.h. Một yêu cầu đang bay, không xếp chồng tín hiệu.
#include "nt.h"
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/syscall.h>
#include <unistd.h>
extern Thread *fl_current(void) __attribute__((weak));
extern bool jit_sample(const Cpu *, void *, u64 *, u64 *) __attribute__((weak));
extern Module *module_at(u64) __attribute__((weak));
extern u32 module_prot(Module *, u64, u64 *) __attribute__((weak));

enum { FL_SHOTS = 12, FL_DEPTH = 12, FL_STEP = 3000000 };
typedef struct { u64 pc[FL_DEPTH+1]; int count; } FlChain;
static struct {
    _Atomic(Cpu *) cpu;
    _Atomic int state; // 0 rảnh, tid chờ, -1 đang chép, -2 xong
    int sig, fd[2], sent, slots, words, used;
    Cpu *target;
    u64 frame, request, due, rip, stack[128];
    FlChain chain[FL_SHOTS];
} ft;
_Static_assert(sizeof fl_ring + sizeof ft <= 65536, "frame ring and trace");
void fl_forget(Cpu *c);
void fl_forget(Cpu *c) {
    if (atomic_compare_exchange_strong(&ft.cpu, &c, NULL)) {
        int tid = (int)syscall(SYS_gettid);
        atomic_compare_exchange_strong(&ft.state, &tid, 0);
    }
}

// Để nhân kiểm tra địa chỉ thay vì chạm trực tiếp trang cấm trong handler.
static ssize_t fl_copy(void *dst, u64 src, size_t size) {
    ssize_t n, got;
    do n = write(ft.fd[1], (const void *)src, size); while (n < 0 && errno == EINTR);
    if (n <= 0) return 0;
    do got = read(ft.fd[0], dst, (size_t)n); while (got < 0 && errno == EINTR);
    return got;
}
static void fl_signal(int sig, siginfo_t *info, void *ctx) {
    (void)sig;
    int saved = errno;
    int tid = (int)syscall(SYS_gettid);
    if (info->si_code == SI_TKILL && info->si_pid == getpid() &&
        atomic_compare_exchange_strong(&ft.state, &tid, -1)) {
        Cpu *c = ft.target;
        ft.rip = 0;
        ft.words = 0;
        if (c && c == atomic_load(&ft.cpu) && atomic_load(&fl_serial) + 1 == ft.request) {
            u64 sp = c->r[RSP];
            ft.rip = c->rip;
            if (jit_sample) jit_sample(c, ctx, &ft.rip, &sp);
            const Thread *t = (const Thread *)c;
            if (sp >= t->stack_low && sp < t->stack_high) {
                u64 size = t->stack_high - sp;
                if (size > sizeof ft.stack) size = sizeof ft.stack;
                ft.words = (int)fl_copy(ft.stack, sp, size) / 8;
            }
        }
        atomic_store(&ft.state, -2);
    }
    errno = saved;
}
static void fl_trace_start(void) {
    if (!fl_current || ft.sig) return;
    _Static_assert(ATOMIC_POINTER_LOCK_FREE == 2 && ATOMIC_INT_LOCK_FREE == 2 && ATOMIC_LLONG_LOCK_FREE == 2, "signal atomics");
    int sig = SIGRTMIN + 12;
    struct sigaction prev, act = { .sa_sigaction = fl_signal, .sa_flags = SA_SIGINFO | SA_ONSTACK | SA_RESTART };
    sigfillset(&act.sa_mask);
    if (sig > SIGRTMAX || sigaction(sig, NULL, &prev) || prev.sa_handler != SIG_DFL ||
        pipe2(ft.fd, O_NONBLOCK | O_CLOEXEC)) return;
    if (sigaction(sig, &act, NULL)) { close(ft.fd[0]); close(ft.fd[1]); return; }
    ft.sig = sig; // Giữ handler và ống cho tín hiệu tới muộn.
}
static bool fl_return(u64 v) {
    Module *m = module_at ? module_at(v) : NULL;
    if (!m || v - m->base < 4096 || !module_prot || !(module_prot(m, v-1, NULL) & 0xf0)) return false;
    u8 b[8];
    if (fl_copy(b, v-8, sizeof b) != 8) return false;
    if (b[3] == 0xe8) return true;
    for (int i = 0; i <= 6; i++) {
        if (b[i] != 0xff || (b[i+1] & 0x38) != 0x10) continue;
        int mod = b[i+1] >> 6, rm = b[i+1] & 7;
        int sib = mod != 3 && rm == 4;
        if (sib && i == 6) continue;
        int base = sib ? b[i+2] & 7 : rm;
        int disp = mod == 1 ? 1 : mod == 2 || (!mod && base == 5) ? 4 : 0;
        if (i + 2 + sib + disp == 8) return true;
    }
    return false;
}
static void fl_group_stack(void) {
    FlChain x = { .pc = { ft.rip }, .count = 1 };
    int n = 1;
    for (int i = 0; i < ft.words && n <= FL_DEPTH; i++)
        if (fl_return(ft.stack[i])) x.pc[n++] = ft.stack[i];
    for (int i = 0; i < ft.used; i++)
        if (!memcmp(x.pc, ft.chain[i].pc, sizeof x.pc)) { ft.chain[i].count++; return; }
    if (ft.used < FL_SHOTS) ft.chain[ft.used++] = x;
}
static void fl_print_stack(void) {
    for (int j = 0; j < 3 && ft.used; j++) {
        int top = 0;
        for (int k = 1; k < ft.used; k++) if (ft.chain[k].count > ft.chain[top].count) top = k;
        FlChain x = ft.chain[top];
        ft.chain[top] = ft.chain[--ft.used];
        char line[1400];
        int n = snprintf(line, sizeof line, "FRAMELOG frame=%llu hits=%d rip=", (unsigned long long)ft.frame, x.count);
        for (int i = 0; i <= FL_DEPTH && x.pc[i] && n > 0 && n < (int)sizeof line; i++) {
            Module *m = module_at ? module_at(x.pc[i]) : NULL;
            n += snprintf(line+n, sizeof line-n, "%s%.64s+0x%llx", i ? " < " : "", m ? m->name : "guest",
                          (unsigned long long)(x.pc[i] - (m ? m->base : 0)));
        }
        fprintf(stderr, "%s\n", line);
    }
    ft.used = 0;
}
static u64 fl_threshold(u64 id);
// Chỉ writer gộp mẫu và in. Không giữ mu khi đọc mã khách hay ghi nhật ký.
static u64 fl_trace_tick(u64 deadline) {
    if (!ft.sig) return deadline;
    if (atomic_load(&ft.state) == -2) {
        pthread_mutex_unlock(&fl.mu);
        if (ft.request == ft.frame && ft.rip) fl_group_stack();
        atomic_store(&ft.state, 0);
        pthread_mutex_lock(&fl.mu);
    }
    u64 id = atomic_load(&fl_serial) + 1;
    if (ft.frame != id || fl.stop || (ft.slots == FL_SHOTS && !atomic_load(&ft.state))) {
        if (ft.used) {
            pthread_mutex_unlock(&fl.mu);
            fl_print_stack();
            pthread_mutex_lock(&fl.mu);
            id = atomic_load(&fl_serial) + 1;
        }
        if (ft.frame != id) {
            int pending = atomic_load(&ft.state);
            if (pending > 0 && pending != fl.tid) atomic_compare_exchange_strong(&ft.state, &pending, 0);
            ft.frame = id;
            ft.sent = ft.slots = 0;
            ft.due = fl.last + fl_threshold(id) + 1;
        }
    }
    Cpu *target = atomic_load(&ft.cpu);
    if (fl.stop || !fl_detail() || !target) return deadline;
    u64 now = fl_now();
    if (ft.slots < FL_SHOTS && now >= ft.due) {
        if (!atomic_load(&ft.state)) {
            ft.target = target;
            ft.request = id;
            atomic_store(&ft.state, fl.tid);
            if (syscall(SYS_tgkill, getpid(), fl.tid, ft.sig)) atomic_store(&ft.state, 0);
            else ft.sent++;
        }
        ft.slots++;
        ft.due = now + FL_STEP;
    }
    if (ft.slots == FL_SHOTS && now >= ft.due) {
        if (ft.used) {
            pthread_mutex_unlock(&fl.mu);
            fl_print_stack();
            pthread_mutex_lock(&fl.mu);
        }
        return deadline;
    }
    return ft.due < deadline ? ft.due : deadline;
}
