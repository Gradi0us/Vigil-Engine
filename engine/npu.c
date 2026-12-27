#define _GNU_SOURCE
#include "npu.h"
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <sys/eventfd.h>
#include <time.h>
#include <unistd.h>

static double now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000. + t.tv_nsec / 1e6;
}

static int await_fd(int fd, double end) {
    struct pollfd p = {fd, POLLIN, 0};
    for (;;) {
        double left = end - now_ms();
        if (left <= 0) return NPU_TIMEOUT;
        int r = poll(&p, 1, left >= 2147483646 ? 2147483647 : (int)left + 1);
        if (r < 0 && errno == EINTR) continue;
        if (!r) return NPU_TIMEOUT;
        return r > 0 && (p.revents & POLLIN) && !(p.revents & POLLERR) ? 0 : NPU_FD;
    }
}

struct Npu {
    atomic_int refs, published, completed;
    int ready, done, input, output, pending, sync, status;
    double deadline;
    RoiPolicy policy;
    void *driver;
    int (*execute)(Npu *);
    void (*destroy)(void *);
};

#if defined(__ANDROID__) || defined(NPU_FAKE)
static Npu *allocate_job(void) {
    Npu *n = calloc(1, sizeof *n);
    if (!n) return NULL;
    atomic_init(&n->refs, 1);
    atomic_init(&n->published, 0);
    atomic_init(&n->completed, 0);
    n->input = n->output = -1;
    n->ready = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
    n->done = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
    if (n->ready < 0 || n->done < 0) { npu_free(n); return NULL; }
    return n;
}

#endif

void npu_free(Npu *n) {
    if (!n || atomic_fetch_sub(&n->refs, 1) != 1) return;
    if (n->destroy) n->destroy(n->driver);
    int fds[] = {n->input, n->output, n->ready, n->done};
    for (int i = 0; i < 4; i++) if (fds[i] >= 0) close(fds[i]);
    free(n);
}

static void publish(Npu *n, int fd) {
    n->output = fd;
    atomic_store(&n->published, 1);
    eventfd_write(n->ready, 1);
}

// Luồng giữ tham chiếu riêng nếu driver không trả về trước hạn.
static void *worker(void *arg) {
    Npu *n = arg;
    int rc = 0;
    if (n->input >= 0 && !n->sync) rc = await_fd(n->input, n->deadline);
    n->status = rc ? rc : n->execute(n);
    if (n->input >= 0) close(n->input);
    n->input = -1;
    if (!atomic_load(&n->published)) publish(n, -1);
    atomic_store(&n->completed, 1);
    eventfd_write(n->done, 1);
    npu_free(n);
    return NULL;
}

static int finish_until(Npu *n, double end) {
    int rc = await_fd(n->done, end);
    if (rc) return rc;
    eventfd_t v;
    if (eventfd_read(n->done, &v) || !atomic_load(&n->completed)) return NPU_SYSTEM;
    n->pending = 0;
    return n->status;
}

int npu_finish(Npu *n, int ms) {
    if (!n || n->pending != 2 || ms <= 0) return NPU_INVALID;
    return finish_until(n, now_ms() + ms);
}

static int launch(Npu *n, int in, int ms) {
    if (!n || in < -1 || ms <= 0) return NPU_INVALID;
    if (n->pending) return NPU_BUSY;
    if (in >= 0 && (n->input = fcntl(in, F_DUPFD_CLOEXEC, 0)) < 0) return NPU_FD;
    n->deadline = now_ms() + ms;
    atomic_store(&n->published, 0);
    atomic_store(&n->completed, 0);
    atomic_fetch_add(&n->refs, 1);
    pthread_t t;
    if (pthread_create(&t, NULL, worker, n)) {
        if (n->input >= 0) close(n->input);
        n->input = -1;
        npu_free(n);
        return NPU_SYSTEM;
    }
    pthread_detach(t);
    n->pending = 1;
    return 0;
}

int npu_run(Npu *n, int in, int *out, int ms) {
    if (!out) return NPU_INVALID;
    *out = -1;
    int rc = launch(n,in,ms);
    if (rc) return rc;
    double end = n->deadline;
    rc = await_fd(n->ready, end);
    if (rc) return rc;
    eventfd_t v;
    if (eventfd_read(n->ready, &v) || !atomic_load(&n->published)) return NPU_SYSTEM;
    if (n->output < 0) return finish_until(n, end);
    n->pending = 2;
    *out = n->output;
    n->output = -1;
    return 0;
}

// Chỉ lấy kết quả sau khi worker đã chờ xong sự kiện của driver.
int npu_tile(Npu *n, uint64_t frame, uint64_t expiry_us, int input_fd) {
    if (!n || !frame) return NPU_UNAVAILABLE;
    uint64_t now=(uint64_t)(now_ms()*1000);
    if (expiry_us) {
        if (now>=expiry_us || expiry_us-now>ROI_PERIOD_US) return NPU_TIMEOUT;
        if (n->pending) return NPU_BUSY;
        uint64_t ticket=roi_begin(&n->policy,now,frame,expiry_us-now);
        if (!ticket) return NPU_BUSY;
        int rc=launch(n,input_fd,(int)((expiry_us-now+999)/1000));
        if (rc) {
            roi_complete(&n->policy,ticket,now,frame,false);
            return rc;
        }
        n->pending=3;
        return NPU_SUBMITTED;
    }
    if (n->pending!=3) return NPU_INVALID;
    eventfd_t v;
    if (eventfd_read(n->done,&v)) return errno==EAGAIN || errno==EINTR ? NPU_BUSY : NPU_SYSTEM;
    if (!atomic_load(&n->completed) || eventfd_read(n->ready,&v)) return NPU_SYSTEM;
    if (n->output>=0) close(n->output);
    n->output=-1;
    n->pending=0;
    RoiPolicy *p=&n->policy;
    now=(uint64_t)(now_ms()*1000);
    bool valid=frame==p->generation && !n->status && now-p->started_us<p->budget_us;
    bool ready=roi_complete(p,p->ticket,now,p->generation,valid);
    if (n->status) return n->status;
    return ready ? NPU_OK : NPU_TIMEOUT;
}

#ifdef __ANDROID__
#include "npu_android.inc"
#include "npu_gpu.inc"
#include "npu_service.inc"
#else
int npu_calibrate(FILE *log,const NpuBackend *b,int mode,int half,float gain,RoiCost *cost) {
    (void)log; (void)b; (void)mode; (void)half; (void)gain;
    if(cost) *cost=(RoiCost){0};
    return NPU_UNAVAILABLE;
}
int npu_probe(NpuBackend *list, int cap) {
    if (!list || cap < 1) return 0;
    *list = (NpuBackend){.name="Linux", .reason="không có"};
    return 1;
}
int npu_build(Npu **out, const NpuBackend *b, const NpuGraph *g) {
    (void)b; (void)g;
    if (!out) return NPU_INVALID;
    *out = NULL;
    return NPU_UNAVAILABLE;
}
void npu_test(FILE *out) { fprintf(out, "NPU Linux: không có\n"); }
#endif
