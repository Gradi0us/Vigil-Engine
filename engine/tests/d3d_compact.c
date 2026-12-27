// gcc -std=gnu11 -O2 -Wall -Wextra -Werror tests/d3d_compact.c -o /tmp/d3d_compact
#include <assert.h>
#include "../bo_nho_gpu.h"
typedef uint64_t u64;
typedef uint32_t u32;
#define MIN(a,b) ((a)<(b)?(a):(b))
#define MAX(a,b) ((a)>(b)?(a):(b))
#define MB (1ull << 20)
#define BUFFER_CHUNK (16 * MB)
#define MEM_GPU 0
#define VK_NULL_HANDLE 0
#define OPT_VRAM_HEAP 1
#define OPT_VRAM_FINE 2
typedef struct { u64 size; u32 memoryTypeBits; } VkMemoryRequirements;
typedef struct { u64 mem, size; u32 type; } GpuMem;
typedef struct { GpuMem mem; u32 first, last; } HeapChunk;
typedef struct { bool fail; u64 serial; } Dev;
typedef struct { Dev *d; } Device;
typedef struct { _Atomic u64 allocated; } Detail;
typedef struct {
    struct { Device *dev; } o;
    Detail *detail;
    VkMemoryRequirements need;
    HeapChunk *chunks;
    GpuMem mem, *pages;
    bool compact, fine;
} MemHeap;
static u64 reported;
static void opt_count(int id, u64 bytes) { assert(id == OPT_VRAM_HEAP || id == OPT_VRAM_FINE); reported = bytes; }
static size_t page_count(MemHeap *h) { return h->need.size / MB; }
static u32 chunk_count(MemHeap *h) { return h->need.size / BUFFER_CHUNK; }
static bool gpu_alloc(Dev *d, VkMemoryRequirements *q, int kind, bool linear,
                      bool dedicated, int image, int buffer, GpuMem *out) {
    assert(!kind && linear && !dedicated && !image && !buffer);
    if (d->fail) return false;
    *out = (GpuMem){++d->serial, q->size, 0};
    return true;
}
static void gpu_free(Dev *d, GpuMem *m) { assert(d && m->mem); *m = (GpuMem){0}; }
static void chunk_span(HeapChunk *c, u32 *lo, u32 *hi) {
    if (c[*lo].last) *lo = c[*lo].first;
    if (c[*hi-1].last) *hi = c[*hi-1].last;
}
static void chunk_mark(HeapChunk *c, u32 lo, u32 hi) {
    for (u32 i = lo; i < hi; i++) { c[i].first = lo; c[i].last = hi; }
}
#include "../d3d_compact.inc"
int main(void) {
    assert(vram_buffer_heap(1, 0xc0, 0) && vram_buffer_heap(1, 0x10c0, 0));
    assert(!vram_buffer_heap(1, 0xc1, 0) && !vram_buffer_heap(1, 0xc0, 1));
    assert(!vram_buffer_heap(2, 0xc0, 0) && !vram_buffer_heap(1, 0x44, 0));
    Dev d = {0};
    Device dev = {&d};
    Detail detail = {0};
    HeapChunk chunks[4] = {0};
    MemHeap h = {.o = {&dev}, .detail = &detail, .need = {64*MB, 1},
                 .chunks = chunks, .compact = true};
    VkMemoryRequirements small = {65536, 1};
    assert(compact_place(&h, 0, small) && detail.allocated == MB);
    assert(compact_place(&h, 0, small) && d.serial == 1);
    assert(compact_place(&h, 20*MB, small) && detail.allocated == 6*MB);
    VkMemoryRequirements bridge = {2*MB, 1};
    d.fail = true;
    assert(!compact_place(&h, 15*MB, bridge) && detail.allocated == 6*MB);
    d.fail = false;
    assert(compact_place(&h, 15*MB, bridge) && detail.allocated == 21*MB);
    assert(chunks[1].first == 0 && !chunks[1].mem.mem);
    assert(!compact_place(&h, 0, (VkMemoryRequirements){65536, 2}));
    compact_report(&h);
    assert(reported == 43*MB);
    assert(compact_place(&h, 16*MB, (VkMemoryRequirements){33*MB, 1}));
    assert(detail.allocated == 64*MB);
    compact_report(&h);
    assert(!reported);
    HeapChunk tight[4] = {0};
    h.chunks = tight;
    h.fine = true;
    detail.allocated = 0;
    assert(compact_place(&h, 0, small) && detail.allocated == 65536);
    assert(compact_place(&h, 16*MB, small) && detail.allocated == 131072);
    assert(compact_place(&h, 15*MB, bridge) && detail.allocated == 17*MB);
    compact_report(&h);
    assert(reported == 47*MB);
    assert(compact_place(&h, 16*MB, (VkMemoryRequirements){33*MB, 1}));
    assert(detail.allocated == 64*MB);
    VramRate rate = {0};
    assert(!vram_rising(&rate, 1, MB));
    assert(!vram_rising(&rate, 250000001, 32*MB));
    assert(vram_rising(&rate, 500000001, 64*MB));
    assert(vram_rising(&rate, 1000000001, MB));
    assert(!vram_rising(&rate, 2500000001, MB));
    assert(!vram_rising(&rate, 6000000001, 500*MB));
    assert(vram_poll_ns(16*MB) == 4000000 && vram_poll_ns(0) == 16000000);
    assert(vram_batch_done(false, false, 2, 2));
    assert(!vram_batch_done(true, false, 2, 2));
    assert(!vram_batch_done(false, true, 2, 2));
    assert(!vram_batch_done(false, false, 3, 2));
    assert(!vram_batch_done(false, false, 0, 2));
    return 0;
}
