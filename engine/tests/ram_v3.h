// Mỗi lượt cấp lại hai vùng tạm và một vùng sống lâu, tối đa 100 ô ghi.
// 8 ô đọc lại sau 12 s, 8 ô bị bỏ sau 18 s mà chưa đọc.
typedef struct { u32 moved, waste, back; } RamTrace;
static RamTrace ram_trace(bool enabled, u32 supply) {
    RamHistory h = {0};
    RamTrace t = {0};
    for (u32 round = 0; round < 5; round++) {
        u32 now = 100 + round * 40, sent = 0;
        bool written[16] = {0};
        for (u32 j = 0; j < supply && sent < 100; j++) {
            u64 base = (1ull + (j < 8 ? 0 : j < 16 ? 1 : 2)) << 30;
            u64 at = base + j * (2ull << 20);
            u32 age = j < 16 ? 6 + j % 4 : 40;
            if (enabled && age < ram_required(&h, at, base, now, 5, false, false)) continue;
            if (j < 16) written[j] = true;
            sent++;
        }
        t.moved += sent;
        for (u32 j = 0; j < 16; j++) if (written[j]) {
            if (j < 8) {
                t.back++;
                ram_learn(&h, (1ull << 30) + j * (2ull << 20), 1ull << 30, now + 12);
            } else {
                t.waste++;
                ram_learn_area(&h, 2ull << 30, now + 18);
            }
        }
    }
    return t;
}
static bool ram_v3_test(void) {
    const u64 cuts[] = {100000, 300000, 1000000, 3000000, 10000000};
    for (u32 i = 0; i < 5; i++)
        if (ram_latency_bin(cuts[i]-1) != i || ram_latency_bin(cuts[i]) != i+1) return false;
    RamHistory h = {0};
    u64 at = 2u << 20, next = 4u << 20;
    if (ram_learn(&h, at, at, 10) != 1 ||
        ram_required(&h, at, at, 11, 5, false, false) != 10 ||
        ram_required(&h, next, at, 11, 5, false, false) != 8 ||
        ram_required(&h, next, next, 11, 5, false, false) != 5 ||
        ram_required(&h, next, next, 11, 0, true, false) != 10 ||
        ram_required(&h, at, at, 11, 10, true, true) ||
        ram_learn(&h, at, at, 20) != 2 ||
        ram_required(&h, at, at, 140, 0, false, false)) return false;
    if (!ram_main_window(1, 2, 10, 11, 1) || ram_main_window(1, 2, 10, 10, 1) ||
        ram_main_window(1, 2, 10, 11, 2) || ram_main_window(1, 2, 10, UINT64_MAX, 1) ||
        ram_main_window(1, 1000000002, 10, 11, 1)) return false;
    RamAhead a = {.target = at, .sent = 1};
    if (ram_feedback(&a, next, 2) || ram_feedback(&a, at, 3) != 1 ||
        ram_can_read(&a, 500000000, 0, at) || ram_can_read(&a, 500000001, 1, at) ||
        !ram_can_read(&a, 500000001, 0, at)) return false;
    for (int j = 0; j < 2; j++) {
        a.target = next;
        a.sent += 4000000000ull;
        if (ram_feedback(&a, 0, a.sent + 3000000000ull) != -1) return false;
    }
    if (ram_can_read(&a, a.sent + 4000000000ull, 0, at)) return false;
    for (u32 supply = 112; supply <= 120; supply += 8) {
        RamTrace before = ram_trace(false, supply), after = ram_trace(true, supply);
        printf("RAM v3 supply=%u waste=%u->%u back=%u->%u moved_MiB=%u->%u\n",
               supply, before.waste, after.waste, before.back, after.back, before.moved*2, after.moved*2);
        if (!before.moved || after.waste >= before.waste || after.back >= before.back ||
            after.moved * 100 < before.moved * 95) return false;
    }
    return true;
}
