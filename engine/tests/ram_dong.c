// Dùng đồng hồ giả cho các mốc co, không phụ thuộc tốc độ máy thử.
#include "../bo_nho.c"
#include <assert.h>

bool wow_on; char vg_root[1024];
static u8 *data;
static size_t capacity;
static RamZone *zone = &ram_zones[Z_HEAP];

static bool resize_buffer(size_t need) {
    size_t size = ram_grow(Z_HEAP, need, 4096);
    if (!size) return false;
    if (size > capacity) {
        if (!ram_take(Z_HEAP, size - capacity)) return false;
        u8 *p = realloc(data, size);
        if (!p) { ram_give(Z_HEAP, size - capacity); return false; }
        data = p;
        capacity = size;
    }
    atomic_store(&zone->used, need);
    ram_touch(Z_HEAP);
    return true;
}
static void shrink_buffer(int level) {
    assert(level >= 0 && level <= 3);
    size_t size = atomic_load(&zone->used);
    if (size == capacity) return;
    if (size) { data = realloc(data, size); assert(data); }
    else { free(data); data = NULL; }
    ram_give(Z_HEAP, capacity - size);
    capacity = size;
}
static void check_data(void) {
    for (size_t i = 0; i < 4096; i++) assert(data[i] == (u8)(i * 37));
}
int main(void) {
    assert(opt_on(OPT_MEM_DYNAMIC));
    assert(ram_max(Z_HEAP) == 8388608);
    atomic_store(&zone->shrink, shrink_buffer);
    assert(resize_buffer(4096));
    for (size_t i = 0; i < 4096; i++) data[i] = (u8)(i * 37);
    assert(resize_buffer(4097) && capacity == 8192);
    assert(resize_buffer(8388608) && !resize_buffer(8388609));
    assert(!ram_take(Z_HEAP, 1) && !ram_take(Z_HEAP, UINT64_MAX));
    assert(resize_buffer(4096));
    zone_tick(0, 100);
    zone_tick(0, 4099);
    assert(capacity == 8388608);
    zone_tick(0, 4100);
    assert(capacity == 4096);
    check_data();
    assert(resize_buffer(65536) && resize_buffer(4096));
    zone_tick(2, 5000);
    ram_touch(Z_HEAP);
    zone_tick(2, 5499);
    zone_tick(2, 5998);
    assert(capacity == 65536);
    zone_tick(2, 5999);
    assert(capacity == 4096);
    check_data();
    assert(resize_buffer(8192) && resize_buffer(4096));
    vg_opt[OPT_MEM_FRAME] = 1;
    atomic_store(&frame_n, 8);
    atomic_store(&frame_at, now_ns());
    zone_tick(3, 6000);
    assert(capacity == 8192);
    atomic_store(&frame_n, 0);
    zone_tick(3, 6001);
    assert(capacity == 4096 && zone->held == 4096 && zone->peak == 8388608);
    check_data();
    ram_line(stdout);
    atomic_store(&zone->used, 0);
    zone_tick(3, 6002);
    assert(!capacity && !zone->held && !data);
    vg_opt[OPT_MEM_LIMIT] = 0;
    atomic_store(&machine_ram, 512ull << 20);
    assert(ram_max(Z_HEAP) == 4194304);
    return 0;
}
