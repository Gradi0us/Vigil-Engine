#pragma once
// Bảng băm trực tiếp. Va chạm chỉ làm mất một gợi ý.
typedef struct { u64 key; u32 last, count; } RamReturn;
typedef struct { RamReturn cells[8192], areas[2048]; } RamHistory;
static inline u32 ram_latency_bin(u64 ns) {
    return ns < 100000 ? 0 : ns < 300000 ? 1 : ns < 1000000 ? 2 :
           ns < 3000000 ? 3 : ns < 10000000 ? 4 : 5;
}
static inline u32 ram_recent(const RamReturn *p, u64 key, u32 now) {
    return p->key == key && now - p->last < 120 ? p->count : 0;
}
static inline u32 ram_record(RamReturn *p, u64 key, u32 now) {
    u32 n = ram_recent(p, key, now);
    *p = (RamReturn){key, now, n < 255 ? n + 1 : n};
    return p->count;
}
static inline u32 ram_area_index(u64 base) {
    return ((base >> 16) ^ (base >> 27) ^ (base >> 38)) % 2048;
}
static inline void ram_learn_area(RamHistory *h, u64 base, u32 now) {
    ram_record(&h->areas[ram_area_index(base)], base, now);
}
static inline u32 ram_learn(RamHistory *h, u64 at, u64 base, u32 now) {
    ram_learn_area(h, base, now);
    return ram_record(&h->cells[(at >> 21) % 8192], at, now);
}
static inline u32 ram_required(const RamHistory *h, u64 at, u64 base, u32 now,
                               u32 minimum, bool loading, bool rescue) {
    // disk_ready đã kiểm ngưỡng cũ trước khi xét chính sách bổ sung.
    if (rescue) return 0;
    u32 cell = ram_recent(&h->cells[(at >> 21) % 8192], at, now);
    u32 area = ram_recent(&h->areas[ram_area_index(base)], base, now);
    u32 age = minimum;
    if (cell || area) {
        if (age < 5) age = 5;
        if (cell || area >= 2) age *= 2;
        else age += 3;
    }
    return loading && age < 10 ? 10 : age;
}

typedef struct { u64 target, sent; u32 bad; } RamAhead;
static inline int ram_feedback(RamAhead *a, u64 at, u64 now) {
    if (!a->target) return 0;
    if (now - a->sent >= 3000000000ull) {
        a->target = 0;
        a->bad++;
        return -1;
    }
    if (a->target != at) return 0;
    a->bad = 0;
    a->target = 0;
    return 1;
}
static inline bool ram_main_window(u64 last, u64 now, u64 before, u64 after, u32 touches) {
    return last && now - last <= 1000000000 && after != UINT64_MAX &&
           after > before && touches == 1;
}
static inline bool ram_can_read(const RamAhead *a, u64 now, u64 cached, u64 limit) {
    return !a->target && a->bad < 2 && now - a->sent >= 500000000 &&
           cached <= limit && limit - cached >= (2u << 20);
}
