// Những việc phải làm trước mọi thứ khác khi chạy trên Android. Dùng chung cho thư viện của app và bản chạy như chương trình.
#define _GNU_SOURCE
#include "screen.h"
#include <errno.h>
#include <fcntl.h>
#include <malloc.h>
#include <signal.h>
#include <stdarg.h>
#include <sys/syscall.h>
#include <ucontext.h>
#include <unistd.h>

#ifndef M_BIONIC_SET_HEAP_TAGGING_LEVEL
#define M_BIONIC_SET_HEAP_TAGGING_LEVEL (-204)
#endif

__attribute__((constructor(101))) static void bionic_first(void) {
    // Từ Android 11, malloc có thể gắn thẻ vào byte cao nhất của con trỏ. Mã Windows hay cất dữ liệu của nó vào đó, và engine coi địa chỉ là 47 bit.
    mallopt(M_BIONIC_SET_HEAP_TAGGING_LEVEL, 0); // M_HEAP_TAGGING_LEVEL_NONE; máy cũ trả 0 và không có gì để tắt
    screen_backend = &screen_headless;           // vigil_start đổi sang màn hình thật; bản chạy như chương trình thì giữ nguyên
}

// ---- bộ lọc lời gọi nhân của Android ----
// Lời gọi không có trong danh sách của app thì nhân gửi SIGSYS và app chết. Đổi thành ENOSYS, như máy có nhân cũ: engine đã có đường lùi cho lỗi đó.
static void on_sigsys(int sig, siginfo_t *si, void *uc_) {
    if (si->si_code != 1) { signal(sig, SIG_DFL); raise(sig); return; } // 1: SYS_SECCOMP
    ucontext_t *uc = uc_;
#if defined(__aarch64__)
    const unsigned long nr = uc->uc_mcontext.regs[8]; uc->uc_mcontext.regs[0] = (unsigned long)-ENOSYS;
#elif defined(__x86_64__)
    const unsigned long nr = (unsigned long)uc->uc_mcontext.gregs[REG_RAX]; uc->uc_mcontext.gregs[REG_RAX] = -ENOSYS;
#endif
    static _Atomic unsigned long told[8]; // mỗi lời gọi chỉ báo một lần
    if (nr < 512 && !(atomic_fetch_or(&told[nr / 64], 1ul << (nr & 63)) >> (nr & 63) & 1)) {
        char b[80] = "vigil: Android chặn lời gọi nhân số ", d[8]; int n = (int)strlen(b), k = 0; unsigned long v = nr;
        do d[k++] = (char)('0' + v % 10); while (v /= 10);
        while (k) b[n++] = d[--k];
        b[n++] = '\n';
        const int keep = errno; if (write(2, b, (size_t)n) < 0) {} errno = keep;
    }
}
void bionic_begin(void);
void bionic_begin(void) {
    struct sigaction a = { .sa_sigaction = on_sigsys, .sa_flags = SA_SIGINFO | SA_ONSTACK | SA_RESTART };
    sigemptyset(&a.sa_mask);
    sigaction(SIGSYS, &a, NULL);
}

// memfd_create: Android 10 có máy chặn, có máy không. Thay bằng một tệp đã xoá tên trong thư mục của app; vùng ánh xạ từ tệp của app vẫn được phép chạy mã.
long __real_syscall(long nr, ...);
long __wrap_syscall(long nr, ...); // cmake: -Wl,--wrap=syscall
long __wrap_syscall(long nr, ...) {
    va_list v; va_start(v, nr);
    long a[6]; for (int i = 0; i < 6; i++) a[i] = va_arg(v, long);
    va_end(v);
    const long r = __real_syscall(nr, a[0], a[1], a[2], a[3], a[4], a[5]);
    if (r >= 0 || nr != SYS_memfd_create || (errno != ENOSYS && errno != EPERM && errno != EACCES)) return r;
    char path[1100]; const char *dir = getenv("TMPDIR");
    if (!dir || snprintf(path, sizeof path, "%s/vigil-XXXXXX", dir) >= (int)sizeof path) { errno = ENOSYS; return -1; }
    const int fd = mkostemp(path, O_CLOEXEC);
    if (fd >= 0) unlink(path);
    return fd;
}
