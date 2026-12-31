// Kênh riêng tới Looper. Không gọi ART từ luồng vẽ hay luồng thoát của game.
#include "vigil_android.h"
#include <errno.h>
#include <poll.h>
#include <stdatomic.h>
#include <stdio.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

static int channel = -1;
static pid_t owner;
static _Atomic long long next;
static atomic_flag ending = ATOMIC_FLAG_INIT;

int app_session(const char *path) {
    int fd;
    if (!path || sscanf(path, "socket:%d", &fd) != 1 || fd < 3) return 0;
    owner = getpid();
    channel = fd;
    return 1;
}

static void frame(void) {
    if (channel < 0 || !vigil_frames()) return;
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    long long now = t.tv_sec * 1000000000LL + t.tv_nsec;
    long long due = atomic_load(&next);
    if (now < due || !atomic_compare_exchange_strong(&next, &due, now + 1000000000LL)) return;
    int saved = errno;
    send(channel, "F", 1, MSG_DONTWAIT | MSG_NOSIGNAL);
    errno = saved;
}

void app_present(void);
void __wrap_frame_present(void) { app_present(); frame(); }
void __real_vigil_frame_shown(void);
void __wrap_vigil_frame_shown(void) { __real_vigil_frame_shown(); frame(); }

_Noreturn void __real__exit(int);
_Noreturn void app_exit(int code) {
    if (channel >= 0 && owner == getpid() && !atomic_flag_test_and_set(&ending)) {
        struct pollfd p = { .fd = channel, .events = POLLIN };
        if (send(channel, "X", 1, MSG_NOSIGNAL | MSG_DONTWAIT) == 1)
            (void)poll(&p, 1, 300);
    }
    __real__exit(code);
}
