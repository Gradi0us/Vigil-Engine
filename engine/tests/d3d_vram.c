// gcc -std=gnu11 -O2 -Wall -Wextra -Werror -pthread tests/d3d_vram.c -o /tmp/d3d_vram
#include <assert.h>
#include <pthread.h>
#include <sys/mman.h>
#include "../bo_nho_gpu.h"
#include "../d3d_breakdown.h"

typedef uint64_t u64;
typedef struct Soft {
    struct Soft *next;
    bool spill, raw_ok;
    unsigned pins;
    u64 one, layers, retired;
} Soft;
static pthread_mutex_t file_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_rwlock_t soft_mu = PTHREAD_RWLOCK_INITIALIZER;
static Soft *soft[2], *backing;
static _Atomic bool file_active = true;
static const u64 file_limit = 1024;
static _Atomic u64 file_written, file_fail;
static u64 back_time(void) { return 6000000000ull; }
static bool back_ready(Soft *s) { return s->raw_ok; }
static bool fail_io;
static Soft *saved;
static u64 saved_bytes;
enum { OPT_MEM_BC_BACK };
static void opt_count(int id, u64 n) { assert(id == OPT_MEM_BC_BACK); saved_bytes += n; }
static void *back_file(const void *src, u64 n) {
    assert(!src && n <= file_limit);
    return fail_io ? MAP_FAILED : &saved;
}
static void back_install(Soft *s, void *map, u64 n) {
    assert(map == &saved && n == s->one * s->layers);
    saved = s;
    s->spill = false;
}
#define OPT_VRAM_STREAM 0
#define opt_on(id) (id)
#include "../d3d_back.inc"

static void finish_io(void) {
    assert(back_started && !pthread_join(back_thread, NULL));
    back_started = false;
    assert(!backing && !back_busy);
}
static void test_back(void) {
    Soft a = {NULL, true, true, 0, 128, 1, 1};
    Soft b = {&a, true, true, 1, 256, 2, 1};
    soft[0] = &b;
    bc_pressure(false);
    assert(!back_started);
    bc_pressure(true);
    finish_io();
    assert(saved == &a && saved_bytes == 128 && b.spill);
    b.pins = 0;
    fail_io = true;
    bc_pressure(true);
    finish_io();
    assert(b.spill && file_fail == 1 && b.retired == back_time());
    bc_pressure(true);
    assert(!back_started);
    b.retired = 1;
    file_written = 513;
    bc_pressure(true);
    assert(!back_started);
    back_stop();
    soft[0] = NULL;
}
int main(void) {
    VramGroup groups[VR_GROUPS] = {0};
    unsigned sizes[] = {8, 2, 3, 9, 1, 8, 7};
    for (unsigned i = 0; i < 7; ++i) vram_record(groups + VR_RAW, sizes[i]);
    VramGroup g = groups[VR_RAW];
    assert(g.count == 7 && g.bytes == 38 && !groups[VR_DEFAULT].count);
    assert(g.top[0] == 9 && g.top[1] == 8 && g.top[2] == 8 && g.top[3] == 7 && g.top[4] == 3);
    assert(!vram_pressure(false, 100, 89, false));
    assert(vram_pressure(false, 100, 90, false));
    assert(vram_pressure(true, 100, 80, false));
    assert(!vram_pressure(true, 100, 79, false));
    assert(!vram_pressure(true, 0, 100, false));
    assert(vram_pressure(false, 0, 0, true));
    assert(vram_idle(5000000001ull, 1, 0));
    assert(!vram_idle(5000000001ull, 1, 1) && !vram_idle(2, 3, 0));
    assert(vram_pool(true, false) && !vram_pool(true, true) && !vram_pool(false, false));
    for (unsigned i = 0; i < 16; i++)
        assert(vram_views(i & 1, i & 2, i & 4, i & 8) == (i == 3));
    assert(vram_heap_kind(0) == VR_MIXED && vram_heap_kind(0x84) == VR_TARGET);
    assert(vram_heap_kind(0x1044) == VR_TEXTURE && vram_heap_kind(0xc0) == VR_BUFFER);
    VramEntry a[VR_COUNT] = {0}, *head = NULL;
    for (unsigned i = 0; i < VR_COUNT; i++) vram_add(&head, &a[i], 1u << i, i);
    a[0].at = 1;
    a[1].at = 2;
    a[2].bound = 2;
    VramTotals t = vram_total(head, 5000000001ull);
    assert(t.recent == 2 && t.bound == 4 && t.bytes[VR_STAGE] == 8);
    vram_remove(&a[4]);
    vram_remove(&a[1]);
    vram_remove(&a[3]);
    vram_remove(&a[0]);
    assert(head == &a[2] && !head->next);
    vram_remove(head);
    assert(!head);
    test_back();
    return 0;
}
