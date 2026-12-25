// Từ engine: gcc -std=gnu11 -O2 -Wall -Wextra tests/vai_thu.c toi_uu.c ../core/nhip.c -pthread -lm -o /tmp/vai_thu
#include "../dieu_phoi.c"
#include <assert.h>

char vg_root[1024]; bool wow_on;

static void check_layout(double *power, int n, int top, int main_count, int bg_count) {
    Tiers t = tiers_of(power, n);
    Choice c = {-1,-1,0};
    choose_cpu(&c, power, n);
    Masks m;
    bool enabled = make_masks(&m, &t, n, c.current);
    assert(enabled == (top >= 0));
    if (!enabled) return;
    assert(c.current == top && CPU_ISSET(top, &m.main));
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
    check_layout(triple, 8, 7, 4, 4);
    check_layout(dual, 8, 4, 4, 4);
    check_layout(pair, 8, 6, 2, 6);
    check_layout(equal, 8, -1, 0, 0);
    check_layout(tiny, 2, -1, 0, 0);
    double edge[] = {900,901,999,1000};
    Tiers t = tiers_of(edge, 4);
    assert(t.count == 2 && t.tier[0] == 2 && t.tier[1] == 1);

    Choice c = {-1,-1,0};
    choose_cpu(&c, triple, 8);
    Core big = { .capacity = 1000, .max = 3000, .fd = -1, .now_fd = -1 };
    triple[7] = effective(big, 2100);
    for (int i = 0; i < 3; i++) choose_cpu(&c, triple, 8);
    assert(c.current == 7);
    triple[7] = effective(big, 1800);
    choose_cpu(&c, triple, 8); assert(c.current == 7);
    choose_cpu(&c, triple, 8); assert(c.current == 4);
    check_layout(triple, 8, 4, 3, 5);
    triple[7] = effective(big, 3000);
    choose_cpu(&c, triple, 8); assert(c.current == 4);
    choose_cpu(&c, triple, 8); assert(c.current == 7 && c.changes == 2);

    // Máy giấu trần xung: nhân đỉnh đo được 1,5 trên 4,2 GHz thì phải nhường tầng dưới, một phút sau thử lại
    Core hot[8]; Clock clocks[8] = {0}; double live[8];
    for (int i = 0; i < 8; i++) hot[i] = (Core){ .capacity = i < 4 ? 477 : i < 7 ? 871 : 1024, .max = i < 4 ? 2700 : i < 7 ? 3500 : 4210, .fd = -1, .now_fd = -1 };
    read_power(hot, live, 8, 1); assert(live[7] == 1024 && live[4] == 871);
    clocks[7] = (Clock){ 1500 * 40, 40 }; clocks[5] = (Clock){ 100 * 3, 3 }; // quá ít mẫu thì bỏ
    clock_done(hot, clocks, 8, 1); read_power(hot, live, 8, 2);
    assert(live[7] < 370 && live[5] == 871 && !clocks[7].count);
    c = (Choice){7,-1,0}; choose_cpu(&c, live, 8); choose_cpu(&c, live, 8); assert(c.current == 4);
    clocks[5] = (Clock){ 2400 * 40, 40 }; clock_done(hot, clocks, 8, 3); read_power(hot, live, 8, 4);
    assert(live[4] == live[6] && live[4] < 600); choose_cpu(&c, live, 8); choose_cpu(&c, live, 8); assert(c.current == 4);
    read_power(hot, live, 8, 60000000002ll); assert(live[7] == 1024);
    assert(running_on((int)syscall(SYS_gettid)) >= 0);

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
