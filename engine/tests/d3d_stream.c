// gcc -std=gnu11 -O2 -Wall -Wextra -Werror -pthread tests/d3d_stream.c -o /tmp/d3d_stream
#include <assert.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdatomic.h>
#include <stdlib.h>

typedef uint64_t u64;
typedef int64_t i64;
typedef uint32_t u32;
enum { OPT_MEM_VK_DROP, OPT_MEM_BC_MIP, OPT_VRAM_SPLIT, LOG_BC };
static bool enabled[3];
static u64 gain[2];
static bool opt_on(int id) { return enabled[id]; }
static void opt_count(int id, u64 n) { gain[id] += n; }
typedef struct { u64 used; } Block;
typedef struct Chunk {
    struct Chunk *prev, *next, *bprev, *bnext;
    Block *block;
    u64 off, size;
    bool free;
} Chunk;
typedef struct { Chunk *bin[40]; u64 total; } Pool;
#include "../d3d_pool.inc"
#include "../d3d_stream.h"

static void test_pool(void) {
    Block b = { 1 };
    Pool p = { .total = 1 << 20 };
    Chunk k[257] = {0};
    for (int j = 0; j < 257; j++) {
        k[j].block = &b;
        k[j].size = j ? 1024 : 1536;
        k[j].off = 1;
        bin_in(&p, k + j);
    }
    assert(!pool_find(&p, 1024, 512, true));
    assert(!pool_rescue(&p, 1024, 512, true, true, true));
    Chunk *c = pool_rescue(&p, 1024, 512, false, false, true);
    assert(c == k && c->off == 512 && c->size == 1024 && !c->free);
    assert(c->prev->size == 511 && c->next->size == 1);
    bin_out(&p, c->prev);
    bin_out(&p, c->next);
    free(c->prev);
    free(c->next);
    assert(pool_rescue(&p, 1024, 1, false, true, false) == k + 256);
    assert(!pool_release(true, false, 0, 80));
    assert(pool_release(true, true, 0, 80) && pool_release(true, false, 1, 80));
    enabled[OPT_MEM_VK_DROP] = true;
    assert(!pool_release(false, true, 1, 80));
    assert(pool_release(true, false, 0, 80) && gain[OPT_MEM_VK_DROP] == 80);
}

typedef u64 VkBuffer;
typedef u64 GpuMem;
typedef struct { VkBuffer h; GpuMem mem; } MipRaw;
typedef struct {
    MipRaw *parts;
    VkBuffer raw;
    u64 at[3], one;
    u32 layers, mips, kind;
} Soft;
enum { VK_NULL_HANDLE = 0, raw_use = 7, MEM_UPLOAD = 1 };
static _Atomic u64 st_raw;
static _Atomic i64 st_kind[1][3];
static i64 balance;
static int created, destroyed;
static bool fail, fallback;
static bool buf_new(u64 n, int usage, VkBuffer *h, GpuMem *m) {
    assert(usage == raw_use);
    if (fail) return false;
    *m = n;
    *h = ++created;
    return true;
}
static bool buf_alloc(int kind, u64 n, int usage, VkBuffer *h, GpuMem *m) {
    assert(kind == MEM_UPLOAD && usage == raw_use);
    if (!fallback) return false;
    *m = n;
    *h = ++created;
    return true;
}
static void ram_note(int id, i64 n) { assert(id == LOG_BC); balance += n; }
static void destroy(int device, VkBuffer h, void *p) {
    assert(!device && h && !p);
    destroyed++;
}
typedef struct { int h; void (*vkDestroyBuffer)(int, VkBuffer, void *); } Device;
static Device mock = { 0, destroy }, *dv = &mock;
static void gpu_free(Device *d, GpuMem *m) { assert(d == dv && *m); }
#include "../d3d_breakdown.h"
static void gpu_group(GpuMem *m, unsigned group) { assert(*m && group == VR_RAW); }
#include "../d3d_mip.inc"

static void *worker(void *p) { assert(mip_buffer(p, 1) == 1); return NULL; }
static void test_mip(void) {
    Soft s = { .raw = 42, .at = {0, 65536, 81920}, .one = 86016, .layers = 2, .mips = 3 };
    assert(mip_buffer(&s, 0) == 42);
    assert(stream_split(false, false, false, 3, s.one));
    assert(!stream_split(true, false, false, 3, s.one));
    assert(!stream_split(false, true, false, 3, s.one));
    assert(!stream_split(false, false, true, 3, s.one));
    assert(!stream_split(false, false, false, 1, s.one));
    s.parts = calloc(s.mips, sizeof *s.parts);
    assert(s.parts && !mip_buffer(&s, 3));
    fail = true;
    assert(!mip_buffer(&s, 1) && !st_raw);
    fail = false;
    pthread_t t[4];
    for (int j = 0; j < 4; j++) assert(!pthread_create(t+j, NULL, worker, &s));
    for (int j = 0; j < 4; j++) assert(!pthread_join(t[j], NULL));
    assert(created == 1 && st_raw == 32768 && !s.parts[0].h);
    enabled[OPT_VRAM_SPLIT] = true;
    fail = fallback = true;
    assert(mip_buffer(&s, 2) == 2 && st_raw == 40960 && balance == 40960);
    mip_drop(&s);
    assert(!balance && !st_raw && !st_kind[0][2] && destroyed == 2);
    assert(gain[OPT_MEM_BC_MIP] == 131072);
}
int main(void) {
    test_pool();
    test_mip();
    u32 a = 16 << 20, b = 4 << 20;
    assert(!stream_scratch(0, &a, &b) && !stream_scratch(1 << 20, &a, &b));
    assert(a == 16 << 20 && b == 4 << 20);
    assert(stream_scratch(16384, &a, &b) && a == 2 << 20 && b == 1 << 19);
    assert(a >= 4096 * 128 && b >= 16384 * 16);
    return 0;
}
