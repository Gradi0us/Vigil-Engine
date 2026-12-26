// Từ engine: gcc -std=gnu11 -O2 -Wall -Wextra tests/vai_thu.c toi_uu.c ../core/nhip.c -pthread -lm -o /tmp/vai_thu
#include "../dieu_phoi.c"
#include <assert.h>

char vg_root[1024]; bool wow_on;

static void check_layout(double *power, int n, int top, int main_count, int bg_count) {
    Tiers t = tiers_of(power, n);
    int best = strongest_cpu(power, n);
    Masks m;
    bool enabled = make_masks(&m, &t, n, best);
    assert(enabled == (top >= 0));
    if (!enabled) return;
    assert(best == top && CPU_ISSET(top, &m.main));
    assert(CPU_COUNT(&m.main) == main_count);
    assert(CPU_COUNT(&m.worker) == n - 1 && !CPU_ISSET(top, &m.worker));
    assert(CPU_COUNT(&m.background) == bg_count && !CPU_ISSET(top, &m.background));
    assert(role_mask(&m, MAIN, false, true) == &m.main);
    assert(role_mask(&m, WORKER, true, true) == &m.worker);
    assert(role_mask(&m, GAME, false, true) == &m.worker);
    assert(role_mask(&m, BACKGROUND, false, true) == &m.background);
    assert(!role_mask(&m, BACKGROUND, true, true));
    assert(!role_mask(&m, FREE, false, true));
}
int main(void) {
    double triple[] = {400,400,400,400,800,800,800,1000};
    double dual[] = {500,500,500,500,900,900,900,900};
    double pair[] = {500,500,500,500,500,500,900,900};
    double equal[] = {800,800,800,800,800,800,800,800};
    double tiny[] = {400,900};
    check_layout(triple, 8, 7, 1, 4);
    check_layout(dual, 8, 4, 4, 4);
    check_layout(pair, 8, 6, 2, 6);
    check_layout(equal, 8, -1, 0, 0);
    check_layout(tiny, 2, -1, 0, 0);
    double edge[] = {900,901,999,1000};
    Tiers t = tiers_of(edge, 4);
    assert(t.count == 2 && t.tier[0] == 2 && t.tier[1] == 1);

    // Sức nhân do máy khai, không đọc xung đang chạy: nhân đỉnh hạ xung vẫn đứng đầu
    double real[] = {533,533,533,533,871,871,896,1024};
    check_layout(real, 8, 7, 1, 4);
    t = tiers_of(real, 8);
    make_masks(&masks, &t, 8, 7);
    assert(CPU_COUNT(&masks.wide) == 4 && CPU_COUNT(&masks.strong) == 3 && !CPU_ISSET(7, &masks.strong) && !CPU_ISSET(3, &masks.strong));
    assert(role_mask(&masks, HEAVY, false, true) == &masks.strong);
    assert(!crowded(100000000, 1000000000) && crowded(200000000, 1000000000));
    (void)queue_ns((int)syscall(SYS_gettid));

    // Bốn luồng nặng tranh ba chỗ, luồng chính không tính, luồng nhẹ và việc nền đứng ngoài
    Member m[7] = {{0}};
    u64 load[] = {90,80,40,60,50,30,99};
    for (int i = 0; i < 7; i++) m[i] = (Member){ .next = i < 6 ? &m[i + 1] : NULL, .tid = 100 + i, .role = i == 6 ? BACKGROUND : GAME, .spent = load[i] * 10000000 };
    members = m; primary.current = 100;
    pick_heavy(1000000000, 3);
    assert(!m[0].heavy && m[1].heavy && !m[2].heavy && m[3].heavy && m[4].heavy && !m[5].heavy && !m[6].heavy);
    m[4].spent = 250000000; pick_heavy(1000000000, 4); assert(m[4].heavy && m[2].heavy); // chưa dưới 20% thì giữ chỗ
    m[4].spent = 150000000; pick_heavy(1000000000, 4); assert(!m[4].heavy);
    pick_heavy(1000000000, 0); assert(!m[1].heavy && !m[3].heavy);
    members = NULL; primary = (Choice){-1,-1,0};

    Choice lead = {-1,-1,0};
    int sequence[] = {1,1,2,1,2,1,2,2};
    for (int i = 0; i < 8; i++) {
        Winner w = {-1,0};
        compete(&w, GAME, 1, sequence[i] == 1 ? 90 : 60);
        compete(&w, GAME, 2, sequence[i] == 2 ? 90 : 60);
        compete(&w, FREE, 3, 100);
        compete(&w, BACKGROUND, 4, 110);
        compete(&w, WORKER, 5, 120);
        nominate(&lead, w.tid);
        assert(lead.current == (i == 0 ? -1 : i == 7 ? 2 : 1));
    }
    assert(lead.changes == 1);
    puts("vai_thu OK");
    return 0;
}
