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
static inline u64 wave_budget(bool quiet, u64 goal, u64 avail, u64 total) {
    if (!quiet || goal <= avail) return 0;
    return goal - avail < total / 1024 ? goal - avail : total / 1024;
}
static inline bool wave_allowed(bool busy, bool resident, int pressure, bool fallback) {
    return !busy || resident || (pressure == 3 && fallback);
}
static inline u64 wave_check(u64 key, u64 peak) {
    return (key ^ 0x5647444f540001ull) + peak * 0x9e3779b97f4a7c15ull;
}
static inline bool wave_valid(u64 key, u64 total, const u64 record[3]) {
    return record[0] == key && record[1] && record[1] <= total &&
           record[2] == wave_check(key, record[1]);
}
