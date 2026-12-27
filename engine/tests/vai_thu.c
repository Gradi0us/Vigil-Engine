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
    assert(CPU_COUNT(&m.worker) == n - main_count && !CPU_ISSET(top, &m.worker));
    int strong = main_count > 1 ? main_count : 0;
    if (main_count == 1 && t.count > 2)
        for (int i = 0; i < n; i++) strong += t.tier[i] == 2;
    assert(CPU_COUNT(&m.strong) == strong);
    assert(heavy_room(&m) == strong - (main_count > 1));
    for (int i = 0; i < n; i++) {
        assert(!!CPU_ISSET(i, &m.main) == (t.tier[i] == 1));
        assert(!!CPU_ISSET(i, &m.background) == (t.tier[i] == t.count));
        assert(!!CPU_ISSET(i, &m.extra) == (t.tier[i] > (main_count > 1 ? 1 : 2) && t.tier[i] < t.count));
        assert(!!CPU_ISSET(i, &m.strong) == (main_count > 1 ? t.tier[i] == 1 : t.count > 2 && t.tier[i] == 2));
    }
    assert(CPU_COUNT(&m.background) == bg_count && !CPU_ISSET(top, &m.background));
    assert(role_mask(&m, MAIN, false, true) == &m.main);
    assert(role_mask(&m, WORKER, true, true) == &m.worker);
    assert(role_mask(&m, GAME, false, true) == &m.worker);
    assert(role_mask(&m, BACKGROUND, false, true) == &m.background);
    assert(!role_mask(&m, BACKGROUND, true, true));
    assert(!role_mask(&m, FREE, false, true));
}
static void check_probe(const double *power) {
    Hardware h = {.n = 8, .key = 9};
    memcpy(h.declared, power, 8 * sizeof(double));
    cpu_set_t up;
    CPU_ZERO(&up);
    for (int i = 0; i < 8; i++) CPU_SET(i, &up);
    assert(probe_roles(&h, &up) && fastest == 7);
    CPU_CLR(7, &up);
    assert(probe_roles(&h, &up) && fastest == 4 && CPU_COUNT(&masks.main) == 3);
    CPU_SET(7, &up);
    assert(probe_roles(&h, &up) && fastest == 7);
    Member member = {.old = up, .applied = masks.main, .moved = true};
    observe(&member, &masks.main);
    assert(member.moved && CPU_EQUAL(&member.old, &up));
    cpu_set_t narrow;
    CPU_ZERO(&narrow);
    CPU_SET(1, &narrow); CPU_SET(5, &narrow); CPU_SET(6, &narrow);
    observe(&member, &narrow);
    assert(!member.moved && CPU_EQUAL(&member.old, &narrow));
    Masks local;
    assert(local_masks(&local, role_power, role_n, &member.old));
    assert(CPU_COUNT(&local.main) == 2 && CPU_ISSET(5, &local.main) && CPU_ISSET(6, &local.main));
    assert(CPU_COUNT(&local.background) == 1 && CPU_ISSET(1, &local.background));
    CPU_CLR(1, &narrow);
    assert(!local_masks(&local, role_power, role_n, &narrow));
    measured_key = h.key;
    power_ready = true;
    for (int i = 0; i < 8; i++) measured[i] = i == 6 ? 204 : 111;
    assert(probe_roles(&h, &up) && fastest == 6);
    h.key++;
    assert(probe_roles(&h, &up) && fastest == 7);
    power_ready = false;
}
static void check_scores(void) {
    Hardware h = {.n = 3, .key = 42, .declared = {533,871,1024}};
    double s[] = {57,111,204}, copy[3];
    cpu_set_t allowed;
    CPU_ZERO(&allowed); CPU_SET(1, &allowed); CPU_SET(2, &allowed);
    assert(representative(&h, 0, &allowed) < 0 && representative(&h, 1, &allowed) == 1);
    assert(!same_cluster(h.cpu[0], h.cpu[1]));
    h.cpu[0].midr = h.cpu[1].midr = 123;
    assert(representative(&h, 0, &allowed) == 1);
    assert(same_cluster(h.cpu[0], h.cpu[1]) && !plausible(&h, s));
    h.cpu[1].freq = 4000;
    assert(!same_cluster(h.cpu[0], h.cpu[1]) && plausible(&h, s));
    assert(!plausible(&h, (double[]){57,111,NAN}));
    assert(!plausible(&h, (double[]){57,111,900}));
    char path[] = "/tmp/vai_thu.XXXXXX";
    int fd = mkstemp(path);
    assert(fd >= 0);
    close(fd);
    save_scores(path, &h, s);
    assert(load_scores(path, &h, copy) && !memcmp(s, copy, sizeof s));
    h.key++;
    assert(!load_scores(path, &h, copy));
    h.key--;
    assert(!truncate(path, 9) && !load_scores(path, &h, copy));
    unlink(path);
}
static void check_balance(const double *power, int peak, int second) {
    Member m[10] = {0};
    for (int i = 0; i < 10; i++) {
        m[i].tid = 10 + i;
        if (i < 9) m[i].next = &m[i + 1];
        for (int j = 0; j < 8; j++) CPU_SET(j, &m[i].old);
        m[i].spent = 100;
    }
    ChildStart child = {.old = m->old};
    CPU_SET(peak, &child.inherited);
    assert(inherited_pin(&child, &child.inherited));
    cpu_set_t changed = child.inherited;
    CPU_SET(second, &changed);
    assert(!inherited_pin(&child, &changed));
    m[9].role = BACKGROUND;
    m[1].spent = 1;
    m[1].strong_until = 60;
    m[0].spent = 79;
    assert(reserve_for(m, power, 8, 100, false) == -1);
    assert(reserve_for(m, power, 8, 100, true) == peak);
    m[0].spent = 64;
    assert(reserve_for(m, power, 8, 100, true) == -1);
    m[0].spent = 90;
    int reserved = reserve_for(m, power, 8, 100, false);
    assert(reserved == peak);
    plan_load(m, 10, reserved, power, 8, 100, 10);
    cpu_set_t used;
    CPU_ZERO(&used);
    for (int i = 0; i < 10; i++) {
        cpu_set_t set = balance_mask(&m[i], 10, reserved, power, 8, 10);
        assert(!!CPU_ISSET(peak, &set) == (i == 0));
        if (i == 1) assert(CPU_ISSET(second, &set));
        if (i >= 8) { assert(CPU_COUNT(&set) == 7); continue; }
        assert(CPU_COUNT(&set) == 1);
        CPU_OR(&used, &used, &set);
    }
    assert(CPU_COUNT(&used) == 8);
    cpu_set_t idle = balance_mask(&m[1], 10, reserved, power, 8, 61);
    assert(CPU_COUNT(&idle) == 7);
    m[2].strong_until = 60;
    plan_load(m, 10, reserved, power, 8, 100, 20);
    assert(m[2].boost_cpu == (peak == 6 ? second : second + 1));
    m[2].strong_until = 0;
    CPU_ZERO(&m[1].old);
    CPU_SET(3, &m[1].old);
    plan_load(m, 10, reserved, power, 8, 100, 20);
    cpu_set_t narrow = balance_mask(&m[1], 10, reserved, power, 8, 20);
    assert(CPU_EQUAL(&narrow, &m[1].old));
    plan_load(m, 10, -1, power, 8, 100, 61);
    cpu_set_t released = balance_mask(&m[9], 10, -1, power, 8, 61);
    assert(CPU_COUNT(&released) == 8);
}
int main(void) {
    double triple[] = {400,400,400,400,800,800,800,1000};
    double dual[] = {500,500,500,500,900,900,900,900};
    double pair[] = {500,500,500,500,500,500,900,900};
    double equal[] = {800,800,800,800,800,800,800,800};
    double tiny[] = {400,900};
    vg_opt[OPT_SYNC_BALANCE] = 0;
    check_balance(triple, 7, 4);
    check_balance(pair, 6, 7);
    check_balance(equal, 0, 1);
    check_layout(triple, 8, 7, 1, 4);
    check_layout(dual, 8, 4, 4, 4);
    check_layout(pair, 8, 6, 2, 6);
    check_layout(equal, 8, -1, 0, 0);
    check_layout(tiny, 2, 1, 1, 1);
    check_layout((double[]){1000,750,750,750,750,750,400,400}, 8, 0, 1, 2);
    check_layout((double[]){1000,750,750,750,550,550,350,350}, 8, 0, 1, 2);
    check_layout((double[]){1000,1000,700,700,700,300,300,300}, 8, 0, 2, 3);
    check_layout((double[]){1000,700,700,700,700,300,300,300}, 8, 0, 1, 3);
    check_layout((double[]){500,500,900,900,500,500}, 6, 2, 2, 4);
    check_layout((double[]){500,900,500,900}, 4, 1, 2, 2);
    check_layout((double[]){0}, 1, -1, 0, 0);
    check_probe(triple);
    check_scores();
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
    pick_heavy(1000000000, 1, 2);
    assert(m[1].heavy && !m[1].extra && m[3].extra && m[4].extra && !m[2].heavy);
    pick_heavy(1000000000, 3, 0);
    assert(!m[0].heavy && m[1].heavy && !m[2].heavy && m[3].heavy && m[4].heavy && !m[5].heavy && !m[6].heavy);
    m[4].spent = 250000000; pick_heavy(1000000000, 4, 0); assert(m[4].heavy && m[2].heavy); // chưa dưới 20% thì giữ chỗ
    m[4].spent = 150000000; pick_heavy(1000000000, 4, 0); assert(!m[4].heavy);
    pick_heavy(1000000000, 0, 0); assert(!m[1].heavy && !m[3].heavy);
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
