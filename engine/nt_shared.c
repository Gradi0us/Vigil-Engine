// KUSER_SHARED_DATA: trang chỉ đọc ở 0x7FFE0000 mà nhân Windows luôn cập nhật giờ vào đó.
// Go và nhiều lớp bảo vệ của game đọc thẳng trang này thay vì gọi API. Trang bị khóa cho tới lần đọc đầu tiên,
// nên chương trình không dùng thì không tốn một luồng đếm giờ.
#define _GNU_SOURCE
#include "nt.h"
#include "toi_uu.h"
#include "smc.h"
#include <sys/mman.h>
#include <time.h>
#include "nt_winver.h"
#include <unistd.h>

void shared_page_init(void);
bool shared_page_touch(u64 at); // gọi từ xử lý SIGSEGV; true: đã mở trang, chạy lại lệnh

#define PAGE_AT 0x7ffe0000ull
static u8 *page;
static size_t page_size;
static _Atomic int opened;

static u64 ns(clockid_t id) { struct timespec t; clock_gettime(id, &t); return (u64)t.tv_sec * 1000000000ull + (u64)t.tv_nsec; }
static void put_time(u32 at, u64 v) { // người đọc so hai nửa cao để biết mình không đọc dở dang
    *(volatile i32 *)(page + at + 8) = (i32)(v >> 32); atomic_thread_fence(memory_order_release);
    *(volatile u32 *)(page + at) = (u32)v; atomic_thread_fence(memory_order_release);
    *(volatile i32 *)(page + at + 4) = (i32)(v >> 32);
}
static void update(void) {
    u64 up = ns(CLOCK_BOOTTIME);
    put_time(0x08, up / 100);
    put_time(0x14, ns(CLOCK_REALTIME) / 100 + 116444736000000000ull);
    put_time(0x320, up / 15625000); // mỗi nhịp 15,625 ms, khớp với hệ số ở 0x04
}
static void *ticker(void *p) {
    extern void role_worker(void) __attribute__((weak)); if (role_worker) role_worker();
    (void)p;
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    for (;;) {
        update();
        if ((t.tv_nsec += 1000000) >= 1000000000) { t.tv_nsec -= 1000000000; t.tv_sec++; }
        clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &t, NULL);
    }
    return NULL;
}

void shared_page_init(void) {
    page_size = (size_t)sysconf(_SC_PAGESIZE);
    if (page_size < 0x1000) page_size = 0x1000;
#ifndef MAP_FIXED_NOREPLACE
#define MAP_FIXED_NOREPLACE 0x100000
#endif
    page = mmap((void *)PAGE_AT, page_size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    if (page != (u8 *)PAGE_AT) { if (page != MAP_FAILED) munmap(page, page_size); page = NULL; return; }
    static const u16 root[] = u"C:\\Windows";
    u32 mult = 0x0fa00000, build = native_version.build, one = 1, major = native_version.major, suite = 0x100, session = 1, cpus = (u32)sysconf(_SC_NPROCESSORS_ONLN), pages = (u32)sysconf(_SC_PHYS_PAGES);
    u64 qpc = 10000000;
    memcpy(page + 0x04, &mult, 4); memcpy(page + 0x30, root, sizeof(root));
    memcpy(page + 0x260, &build, 4); memcpy(page + 0x264, &one, 4); page[0x268] = 1; page[0x26a] = 9;
    memcpy(page + 0x26c, &major, 4);
    memcpy(page + 0x270, &native_version.minor, 4);
    struct tm local;
    put_time(0x20, (u64)((i64)windows_bias(&local) * 600000000));
    static const u8 have[] = { 2, 3, 6, 8, 10, 12, 13, 14 }; // PF_*: CX8, SSE, SSE2, SSE3, CX16, NX... giống IsProcessorFeaturePresent
    for (size_t k = 0; k < sizeof(have); k++) page[0x274 + have[k]] = 1;
    if (cpu_avx) { page[0x274 + 17] = page[0x274 + 39] = page[0x274 + 40] = 1; page[0x3d8] = 7; } // XSAVE, AVX, AVX2; XState: x87, SSE, AVX
    memcpy(page + 0x2d0, &suite, 4); memcpy(page + 0x2d8, &session, 4); memcpy(page + 0x2e8, &pages, 4);
    memcpy(page + 0x300, &qpc, 8); memcpy(page + 0x3c0, &cpus, 4); page[0x3c4] = 1;
    mprotect(page, page_size, PROT_NONE);
}
bool vm_split_wait(u64 at); bool vm_track_fault(u64 at); // nt_core.c
bool shared_page_touch(u64 at) {
    bool opened_page = vm_track_fault(at);
    if (vm_split_wait(at) || vm_smc_fault(at) || opened_page) return true;
    if (!page || at - PAGE_AT >= page_size) return false;
    if (atomic_exchange(&opened, 1)) return mprotect(page, page_size, PROT_READ | PROT_WRITE) == 0;
    mprotect(page, page_size, PROT_READ | PROT_WRITE);
    update();
    pthread_t t; pthread_attr_t a;
    pthread_attr_init(&a); pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED); pthread_attr_setstacksize(&a, 256 << 10); // phải chứa cả vùng __thread của engine, 64 KB là không đủ
    role_create(&t, &a, ticker, NULL);
    pthread_attr_destroy(&a);
    return true;
}
