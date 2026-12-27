// Dịch độc lập bằng -x c.
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#define VG_PLAIN_MALLOC
#include "toi_uu.h"
#include "../ram_v2.h"
#include <assert.h>
#include <unistd.h>
#include <stdlib.h>

#define X(id, name, def, live, what) [OPT_##id] = (def) || (live),
static const int enabled[OPT_COUNT] = { OPTS(X) };
#undef X

static void check_zero(size_t page) {
    size_t n = 2u << 20;
    u8 *p = calloc(1, n);
    assert(p);
    RamZeroRun z = ram_zero_run(p, n, page);
    assert(z.offset == 0 && z.size == n);
    p[page - 1] = 1;
    p[page * 3] = 2;
    p[n - 1] = 3;
    z = ram_zero_run(p, n, page);
    assert(z.offset == page * 4 && z.size == n - page * 5);
    assert(!ram_zero_run(p, n - 1, page).size);
    memset(p, 1, n);
    assert(!ram_zero_run(p, n, page).size);
    free(p);
}

static void check_dual(size_t page) {
    int fd = memfd_create("ram-test", 0);
    if (fd < 0) { puts("SKIP memfd"); return; }
    assert(!ftruncate(fd, page * 3));
    u8 *w = mmap(NULL, page * 3, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    u8 *r = mmap(NULL, page * 3, PROT_READ, MAP_SHARED, fd, 0);
    close(fd);
    assert(w != MAP_FAILED && r != MAP_FAILED);
    memset(w, 42, page * 3);
    assert(r[page] == 42);
    if (!ram_dual_drop(w + page, page)) {
        for (size_t i = page; i < page * 2; i++) assert(!w[i] && !r[i]);
        w[page] = 1;
        assert(r[page] == 1);
    } else {
        assert(r[page] == 42);
        puts("SKIP MADV_REMOVE");
    }
    assert(r[page - 1] == 42 && r[page * 2] == 42);
    munmap(w, page * 3);
    munmap(r, page * 3);
}

int main(void) {
    assert(!enabled[OPT_RAM_DUAL] && !enabled[OPT_RAM_ZERO] && !enabled[OPT_RAM_IDLE]);
    assert(!enabled[OPT_RAM_AUDIT] && !enabled[OPT_RAM_POOL]);
    const u64 entries[] = {0, 1ull << 63, 1ull << 62, 0};
    const u8 counts[] = {1, 4, 3, 2};
    assert(ram_absent(entries, counts, 4) == 3 * 4096);
    for (u32 stride = 24; stride <= 40; stride += 16) {
        u32 cap = ram_pool_next(0, stride);
        assert(cap == 256);
        while (cap < 10000000) {
            u32 next = ram_pool_next(cap, stride);
            assert(next > cap && (next - cap) * stride <= (4u << 20));
            cap = next;
        }
        assert(!ram_pool_next(UINT32_MAX, stride));
    }
    assert(!ram_idle_due(0, 50) && !ram_idle_due(3, 4));
    assert(ram_idle_due(3, 5) && ram_idle_due(UINT32_MAX, 1));
    check_zero(4096);
    check_zero(16384);
    check_zero(65536);
    size_t page = (size_t)sysconf(_SC_PAGESIZE);
    check_dual(page);
    u8 *p = mmap(NULL, page * 3, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    assert(p != MAP_FAILED);
    memset(p, 5, page * 3);
    assert(!madvise(p + page, page, MADV_DONTNEED));
    assert(p[page - 1] == 5 && !p[page] && p[page * 2] == 5);
    munmap(p, page * 3);
    return 0;
}
