#include <stdlib.h>
#include <string.h>

static inline u64 wave_majflt(const char *buf, u64 last) {
    const char *p = strrchr(buf, ')');
    // Sau tên trong ngoặc là trường 3. majflt là trường 12.
    for (int k = 3; p && k <= 12; k++) p = strchr(p + 1, ' ');
    if (!p || p[1] < '0' || p[1] > '9') return last;
    return strtoull(p + 1, NULL, 10);
}
static inline int wave_source(const u64 *entries, u64 n) {
    int source = 0;
    for (u64 i = 0; i < n; i++) {
        if (entries[i] >> 62 & 1) return 1;
        if (!(entries[i] >> 63)) source = -1;
    }
    return source;
}
// Cửa sổ theo thời gian thật, bỏ mẫu quá hạn kể cả khi luồng nền ngủ lâu.
typedef struct { u64 ms[64], size[64], peak; unsigned hand; } WaveWindow;
static inline void wave_sample(WaveWindow *w, u64 ms, u64 size) {
    for (unsigned i = 0; i < 64; i++)
        if (w->ms[i] && ms - w->ms[i] <= 15000 && size > w->size[i] &&
            size - w->size[i] > w->peak) w->peak = size - w->size[i];
    unsigned k = w->hand++ % 64;
    w->ms[k] = ms;
    w->size[k] = size;
}
static inline u64 wave_goal(u64 total, u64 peak) {
    return !peak ? total / 8 : peak > total / 3 ? total / 3 : peak;
}
static inline bool wave_busy(u64 total, u64 pg, u64 ms, u64 faults, u64 in, u64 out) {
    if (!total || !ms) return false;
    double pages = (double)total / pg * ms / 1000.;
    return faults > pages / 4096 || in > pages / 256 || out > pages / 256;
}
static inline bool wave_buffered(bool cache, u64 cap, bool page_file, int speed) {
    (void)speed; // Chọn tốc độ không đổi cách mở ổ.
    return cache || cap || page_file;
}
static inline u64 wave_loss(u64 before, u64 now, u64 ms) {
    return ms && before > now ? (before - now) * 1000 / ms : 0;
}
static inline bool wave_urgent(u64 total, u64 avail, u64 room, int pressure) {
    return avail <= total / 8 || room <= total / 24 || pressure == 3;
}
// Age of a cold region changes in seconds. Rewalking the entire pagemap at
// 100 Hz when it yielded no candidates competes with the game and the driver.
// Never slow the first retry, active reclaim, a sharp drop or a tight reserve.
static inline unsigned wave_retry_ms(unsigned empty, u64 total, u64 avail,
                                     u64 room, u64 loss, int pressure) {
    if (empty < 2 || !total || avail <= total / 9 || room <= total / 32 ||
        pressure >= 3 || loss >= (128ull << 20)) return 10;
    return empty >= 5 ? 125 : 10u << (empty - 1);
}
// Quét lại mincore + pagemap cho từng ô 2 MiB không giúp tìm ô lạnh mới.
// Chỉ gộp khâu thống kê cache, không trì hoãn xếp hạng hay đẩy trang ra đĩa.
typedef struct { u64 checked, written, limit; } WaveCache;
static inline bool wave_cache_due(WaveCache *c, bool playing, u64 now, u64 written, u64 limit,
                                  u64 cached, u64 total, u64 avail, u64 loss, int pressure) {
    if (playing && c->checked && now >= c->checked && now - c->checked < 100000000 &&
        written == c->written && limit == c->limit && cached <= limit && total &&
        avail > total / 12 && loss < (128ull << 20) && pressure < 3)
        return false;
    *c = (WaveCache){ now, written, limit };
    return true;
}
typedef struct { u64 budget; bool rescue; } WavePlan;
static inline WavePlan wave_plan(bool busy, bool quiet, bool urgent, u64 loss,
                                 u64 goal, u64 avail, u64 chunk) {
    // Dùng hết công suất đến mẫu tiếp theo khi RAM tụt vì trả một ô
    // zram thường thu về ít hơn kích thước ô.
    if (urgent || (busy && loss)) return (WavePlan){UINT64_MAX, true};
    if (busy) return (WavePlan){chunk, false};
    return (WavePlan){quiet && goal > avail ? goal - avail : 0, false};
}
static inline bool wave_pick(bool busy, bool rescue, bool swapped, int pass) {
    if (!busy && !rescue) return pass == 0;
    return pass == 0 ? !swapped : rescue && swapped;
}
static inline bool wave_allowed(bool busy, bool resident, bool rescue) {
    return !busy || resident || rescue;
}
enum { WAVE_OK, WAVE_IO, WAVE_GPU, WAVE_QUOTA, WAVE_AGE, WAVE_EMPTY, WAVE_GOAL, WAVE_WAIT };
static inline u64 wave_check(u64 key, u64 peak) {
    return (key ^ 0x5647444f540001ull) + peak * 0x9e3779b97f4a7c15ull;
}
static inline bool wave_valid(u64 key, u64 total, const u64 record[3]) {
    return record[0] == key && record[1] && record[1] <= total &&
           record[2] == wave_check(key, record[1]);
}
