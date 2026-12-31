// Từ engine: gcc -std=gnu11 -O2 -Wall -Wextra tests/vai_thu.c toi_uu.c ../core/nhip.c -pthread -lm -o /tmp/vai_thu
#define _GNU_SOURCE
#include <sched.h>
#include <assert.h>
#include <sys/syscall.h>
#include <unistd.h>

// Giả lập mặt nạ để kiểm tra cả số lần ghi và việc hoàn tác trên máy ít nhân.
static cpu_set_t affinity[3];
static unsigned writes;
static int fake_get(pid_t tid, size_t size, cpu_set_t *out) {
    if (tid == (pid_t)syscall(SYS_gettid)) tid = 0;
    assert(tid >= 0 && tid < 3 && size == sizeof *out);
    *out = affinity[tid];
    return 0;
}
static int fake_set(pid_t tid, size_t size, const cpu_set_t *set) {
    assert(tid >= 0 && tid < 3 && size == sizeof *set);
    assert(!CPU_EQUAL(set, &affinity[tid]));
    writes++;
    affinity[tid] = *set;
    return 0;
}
#define sched_getaffinity fake_get
#define sched_setaffinity fake_set
#include "../dieu_phoi.c"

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
#ifdef __ANDROID__
    char path[] = "vai_thu.XXXXXX";
#else
    char path[] = "/tmp/vai_thu.XXXXXX";
#endif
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
static void *reposition(void *arg) {
    pthread_mutex_lock(&role_mu);
    position(arg);
    pthread_mutex_unlock(&role_mu);
    return NULL;
}
static void check_balance(const double *power, int peak, int second) {
    Member m[2] = {{0}};
    for (int i = 0; i < 2; i++) {
        m[i].tid = i + 1;
        for (int j = 0; j < 8; j++) CPU_SET(j, &m[i].old);
        affinity[i + 1] = m[i].old;
    }
    m->next = &m[1];
    online = m->old;
    role_n = 8;
    memcpy(role_power, power, 8 * sizeof *power);
    ChildStart child = {.old = m->old};
    CPU_SET(peak, &child.inherited);
    assert(inherited_pin(&child, &child.inherited));
    cpu_set_t changed = child.inherited;
    CPU_SET(second, &changed);
    assert(!inherited_pin(&child, &changed));
    m[0].spent = 79;
    assert(reserve_for(m, power, 8, 100, false) == -1);
    assert(reserve_for(m, power, 8, 100, true) == peak);
    m[0].spent = 64;
    assert(reserve_for(m, power, 8, 100, true) == -1);
    m[0].spent = 90;
    int reserved = reserve_for(m, power, 8, 100, false);
    assert(reserved == peak);
    assert(reserve_for(m, power, 2, 100, false) == -1);
    for (unsigned bits = 1; bits < 256; bits++) {
        Member r = {.tid = 2};
        for (int j = 0; j < 8; j++) if (bits & (1u << j)) CPU_SET(j, &r.old);
        for (int boost = 0; boost <= 1; boost++) {
            cpu_set_t set = balance_mask(&r, 1, peak, power, 8, boost, NULL);
            cpu_set_t remaining = r.old;
            CPU_CLR(peak, &remaining);
            if (CPU_COUNT(&remaining) < 2) assert(CPU_EQUAL(&set, &r.old));
            else {
                assert(!CPU_ISSET(peak, &set) && CPU_COUNT(&set) >= 2);
                if (!boost) assert(CPU_EQUAL(&set, &remaining));
                for (int j = 0; j < 8; j++) assert(!CPU_ISSET(j, &set) || CPU_ISSET(j, &r.old));
            }
        }
    }

    members = m;
    active = true;
    primary.current = 1;
    vg_opt[OPT_SYNC_ROLE] = 1;
    for (int role = GAME; role <= HEAVY; role++) {
        if (role == BACKGROUND || role == MAIN) continue;
        m[1].role = role;
        vg_opt[OPT_SYNC_BALANCE] = 0;
        position(&m[1]);
        cpu_set_t normal = affinity[2];
        unsigned before = writes;
        vg_opt[OPT_SYNC_BALANCE] = 1;
        position(&m[1]);
        assert(CPU_EQUAL(&normal, &affinity[2]) && writes == before);
    }
    vg_opt[OPT_SYNC_ROLE] = 0;
    vg_opt[OPT_SYNC_CORE] = 1;
    m[1].role = GAME;
    vg_opt[OPT_SYNC_BALANCE] = 0;
    set_base(&m[1], &changed);
    vg_opt[OPT_SYNC_BALANCE] = 1;
    position(&m[1]);
    assert(CPU_EQUAL(&affinity[2], &changed));
    set_base(&m[1], NULL);
    vg_opt[OPT_SYNC_CORE] = 0;

    vg_opt[OPT_SYNC_BALANCE] = 2;
    reserved_cpu = peak;
    position(m);
    position(&m[1]);
    assert(CPU_EQUAL(&affinity[1], &child.inherited));
    assert(CPU_COUNT(&affinity[2]) == 7 && !CPU_ISSET(peak, &affinity[2]));
    unsigned before = writes;
    position(m);
    position(&m[1]);
    assert(writes == before);
    mine = m;
    assert(!library_begin() && writes == before);
    vg_opt[OPT_SYNC_LIBRARY] = 1;
    assert(library_begin() && CPU_EQUAL(&affinity[1], &m->old));
    pthread_t other;
    assert(!pthread_create(&other, NULL, reposition, m));
    assert(!pthread_join(other, NULL));
    bool nested = library_begin();
    assert(!nested);
    library_end(nested);
    assert(CPU_EQUAL(&affinity[1], &m->old));
    vg_opt[OPT_SYNC_LIBRARY] = 0;
    library_end(true);
    assert(CPU_EQUAL(&affinity[1], &child.inherited) && writes == before + 2);
    before = writes; // phần thư viện ở trên đã đổi mặt nạ hai lần
    presenter = 1;
    role_dependency(2, 0);
    assert(!atomic_load(&dependency));
    char high[] = "nhip.canbang=3";
    opt_live(high);
    m[1].guest = 42;
    pthread_mutex_lock(&role_mu);
    role_dependency(0, 42);
    assert(writes == before);
    i64 now = mono();
    process_hints(now);
    assert(CPU_COUNT(&affinity[2]) == (peak == 7 ? 3 : 7));
    assert(CPU_ISSET(second, &affinity[2]) && !CPU_ISSET(peak, &affinity[2]));
    process_hints(now + 50000001);
    assert(!m[1].strong_until && CPU_COUNT(&affinity[2]) == 7);
    vg_opt[OPT_SYNC_TAIL] = 1;
    mine = &m[1];
    mine->role = WORKER;
    role_last();
    now = atomic_load(&mine->tail_at);
    process_hints(now);
    assert(mine->strong_until == now + 50000000);
    assert(CPU_COUNT(&affinity[2]) == (peak == 7 ? 3 : 7));
    vg_opt[OPT_SYNC_TAIL] = 0;
    pthread_mutex_unlock(&role_mu);
    mine = NULL;
    char off[] = "nhip.canbang=0";
    opt_live(off);
    assert(!active && reserved_cpu == -1);
    for (int i = 0; i < 2; i++) assert(!m[i].moved && CPU_EQUAL(&affinity[i + 1], &m[i].old));
    members = NULL;
    presenter = 0;
}
static pthread_key_t test_key;
static void *leave_scope(void *unused) {
    (void)unused;
    mine = members = calloc(1, sizeof *mine);
    assert(mine && !pthread_setspecific(test_key, mine));
    mine->tid = 1;
    mine->old = online;
    affinity[1] = online;
    cpu_set_t one;
    CPU_ZERO(&one); CPU_SET(0, &one);
    move_member(mine, &one);
    assert(library_begin());
    affinity[1] = one;
    library_end(true);
    assert(CPU_EQUAL(&mine->old, &one) && !mine->moved);
    assert(library_begin());
    return NULL; // thoát ngay trong lời gọi thư viện
}
static u64 queue_total;
static bool queue_visible = true;
static bool fake_queue(int tid, u64 *q) {
    assert(tid >= 5 && tid <= 9);
    *q = queue_total;
    return queue_visible;
}
static void shared_top_trial(void) {
    const double cores[] = { 400,900,500,900,450,900,500,950 };
    Member leader = {.tid=8};
    cpu_set_t up, pool;
    CPU_ZERO(&up);
    for (int k = 0; k < 8; k++) CPU_SET(k,&up);
    leader.old = up;
    assert(spread_pool(&leader,cores,8,&up,&pool) == 7);
    assert(!CPU_ISSET(7,&pool) && CPU_COUNT(&pool)==7);
    CPU_CLR(7,&up);
    CPU_CLR(1,&leader.old);
    assert(spread_pool(&leader,cores,8,&up,&pool) == 3);
    assert(!CPU_ISSET(3,&pool) && !CPU_ISSET(7,&pool));
    Member a = {.spent=21}, b = {.spent=36}, c = {.spent=30};
    Member *workers[] = {&a,&b,&c};
    SpreadState state = {.pool=pool,.n=3};
    assign_slots(&state,workers,cores,8);
    assert(state.slot[1]==1 && state.slot[2]==5 && state.slot[0]==2);
    const double equal[] = { 700,700,700,700 };
    assert(spread_pool(&leader,equal,4,&up,&pool)==0 && CPU_COUNT(&pool)==3);
    CPU_ZERO(&leader.old);
    assert(spread_pool(&leader,equal,4,&up,&pool) == -1);
}
static void spread_trial(void) {
    cpu_set_t pool;
    CPU_ZERO(&pool);
    CPU_SET(1, &pool); CPU_SET(3, &pool); CPU_SET(5, &pool);
    Member t[5] = {0};
    for (int i = 0; i < 5; i++) {
        t[i].tid = 9-i; t[i].sampled = true; t[i].spent = 30;
        t[i].role = GAME; t[i].old = pool;
        if (i) t[i-1].next = t+i;
    }
    t[0].role = BACKGROUND;
    SpreadState gate = {0};
    #define trial() spread_team(&gate, t, 8, 100, &pool, fake_queue)
    assert(!trial()); // establish baseline
    queue_total += 3;
    assert(!trial()); // enough workers but little queueing
    queue_total += 11; assert(!trial());
    queue_total += 11; assert(trial() == 3);
    assert(!t[0].spread && !t[1].spread && t[2].spread == 6 && t[3].spread == 4 && t[4].spread == 2);
    t[3].spent = 15;
    queue_total += 4; assert(trial() == 3);
    t[3].spent = 10;
    assert(!trial());
    assert(!t[2].spread && !t[3].spread && !t[4].spread);
    t[3].spent = 30;
    CPU_CLR(5, &t[2].old);
    assert(!trial());
    t[2].old = pool; t[0].role = GAME;
    assert(!trial());
    assert(!spread_team(&gate, t, 8, 0, &pool, fake_queue));
    t[0].role = BACKGROUND;
    t[3].spent = 55;
    for (int i = 0; i < 4; i++) { queue_total += 10; assert(!trial()); }
    t[3].spent = 30;
    assert(!trial());
    queue_total += 10; assert(!trial());
    queue_total += 10; assert(trial() == 3);
    queue_visible = false; assert(!trial() && !t[2].spread && !t[4].spread);
    queue_visible = true; assert(!trial());
    queue_total += 10; assert(!trial());
    queue_total += 10; assert(trial() == 3);
    queue_total += 11; assert(trial() == 3);
    queue_total += 12; assert(trial() == 3);
    queue_total += 13; assert(!trial() && gate.cooldown == 14);
    for (int i = 0; i < 14; i++) { queue_total += 10; assert(!trial()); }
    assert(!trial());
    queue_total += 10; assert(!trial());
    queue_total += 10; assert(trial() == 3);
    t[3].tid = 9;
    assert(!trial()); // same worker count, different cohort
    t[3].tid = 6;
    t[4].spent = 1;
    assert(!trial()); // two eligible workers with three slots
    queue_total += 10; assert(!trial());
    queue_total += 10; assert(trial() == 2 && !t[4].spread);
    assert(t[2].spread && t[3].spread && t[2].spread != t[3].spread);
    CPU_CLR(3,&t[2].old);
    assert(!trial()); // external restriction, never reuse the old mapping
    queue_total += 10; assert(!trial());
    queue_total += 10; assert(trial()==2 && t[2].spread!=4 && t[3].spread!=4);
    gate.baseline_rate = 30;
    for (int i = 0; i < 3; i++) { queue_total += 1; assert(trial() == 2); }
    queue_total += 1; assert(!trial() && gate.cooldown==14);
    assert(!t[2].spread && !t[3].spread);
    #undef trial
}
static cpu_set_t from_bits(unsigned bits) {
    cpu_set_t result;
    CPU_ZERO(&result);
    for (int i = 0; i < 16; i++) if (bits & (1u << i)) CPU_SET(i, &result);
    return result;
}
static void check_resume(void) {
    // Exercise dynamic masks, including a restricted initial cpuset and a
    // non-contiguous layout with the fastest CPU at the low end.
    const unsigned layouts[][3] = {{255,15,7}, {255,15,0}, {0x3f,3,5}, {0xf5,0x15,5},
                                   {0xffff,0x55,13}, {7,3,2}};
    for (unsigned test = 0; test < sizeof layouts / sizeof layouts[0]; test++) {
        cpu_set_t all = from_bits(layouts[test][0]), limited = from_bits(layouts[test][1]);
        int peak = (int)layouts[test][2];
        Member w = {.tid=2, .role=GAME, .old=all};
        Member p = {.tid=1, .role=GAME, .old=all, .next=&w};
        for (int j = 0; j < 16; j++) role_power[j] = CPU_ISSET(j,&all) ? (j==peak?1000:500) : 0;
        role_n = 16;
        lifecycle = (typeof(lifecycle)){0};
        members = &p;
        active = running = true;
        vg_opt[OPT_SYNC_ROLE] = 0;
        vg_opt[OPT_SYNC_BALANCE] = 2;
        primary.current = 1;
        reserved_cpu = peak;
        affinity[0] = affinity[1] = affinity[2] = online = all;
        role_app_background(false);
        position(&p); position(&w);
        cpu_set_t pool = affinity[2], solo = affinity[1], bg;
        CPU_AND(&bg, &pool, &limited);
        assert(CPU_COUNT(&pool) == CPU_COUNT(&all)-1);
        unsigned before = writes;
        for (int k = 0; k < 100; k++) {
            role_app_background(true);
            role_app_background(true);
            affinity[0] = limited;
            affinity[2] = bg;
            if (!CPU_ISSET(peak,&limited)) affinity[1] = limited;
            sample_background_mask();
            w.spread = 3;
            w.spent = 20;
            spread_main = peak;
            position(&w);
            assert(CPU_EQUAL(&w.old,&all) && CPU_EQUAL(&affinity[2],&bg));
            role_app_background(false);
            role_app_background(false);
            assert(!w.spread && !w.spent && spread_main == -1);
            assert(!resume_roles(lifecycle.deadline-1));
            position(&w);
            assert(CPU_EQUAL(&affinity[2],&bg));
            affinity[0] = all;
            assert(resume_roles(lifecycle.deadline-1));
            position(&p); position(&w);
            assert(CPU_EQUAL(&w.old,&all) && CPU_EQUAL(&affinity[2],&pool));
            assert(CPU_EQUAL(&p.old,&all) && CPU_EQUAL(&affinity[1],&solo));
            assert(lifecycle.resumes == (unsigned)k+1);
        }
        assert(writes == before + (CPU_ISSET(peak,&limited) ? 0 : 100) +
               (CPU_EQUAL(&pool,&bg) ? 0 : 100));
        before = writes;
        role_app_background(true);
        affinity[0] = limited; sample_background_mask();
        cpu_set_t explicit_pin = from_bits(1u<<peak);
        affinity[2] = explicit_pin;
        role_app_background(false);
        affinity[0] = all;
        assert(resume_roles(mono()));
        position(&w);
        assert(CPU_EQUAL(&w.old,&explicit_pin) && writes==before);
        // Timeout: when Android never grants the old set, keep the new limit.
        w.old = all; w.moved = true; w.applied = pool;
        role_app_background(true);
        affinity[0] = limited; affinity[2] = bg;
        sample_background_mask();
        role_app_background(false);
        assert(resume_roles(lifecycle.deadline+1) && lifecycle.timeouts == 1);
        position(&w);
        assert(CPU_EQUAL(&affinity[2],&bg) && writes == before);
        assert(CPU_EQUAL(&pool,&bg) || CPU_EQUAL(&w.old,&bg));
        // A library that owns the thread, an external pin and a new thread
        // without a managed mask must all survive a lifecycle transition.
        for (int k = 0; k < 3; k++) {
            affinity[0] = all;
            role_app_background(false);
            w.old = all; w.moved = k != 1; w.in_library = k == 0; w.applied = pool;
            role_app_background(true);
            affinity[0] = limited;
            affinity[2] = bg;
            if (k != 2) sample_background_mask();
            affinity[0] = all;
            unsigned matches = lifecycle.recovered;
            role_app_background(false);
            assert(resume_roles(mono()));
            assert(lifecycle.recovered == matches);
        }
        active = running = false;
        primary.current = reserved_cpu = -1;
        members = NULL;
        vg_opt[OPT_SYNC_BALANCE] = 0;
    }
    lifecycle = (typeof(lifecycle)){0};
}
int main(void) {
    check_resume();
    assert(compile_limit(0, true, true) == 1);
    assert(compile_limit(2, true, true) == 1);
    assert(compile_limit(4, true, true) == 2);
    assert(compile_limit(8, true, true) == 3);
    assert(compile_limit(8, true, false) == 4);
    assert(compile_limit(16, true, true) == 6);
    assert(compile_limit(16, false, true) == 4);
    shared_top_trial();
    spread_trial();
    assert(image_level[IMAGE_NPU]==0);
    assert(!image_set("hinh.npu",2) && image_level[IMAGE_NPU]==0);
    assert(image_set("hinh.npu",1) && image_level[IMAGE_NPU]==1);
    assert(image_set("hinh.npu",0) && image_level[IMAGE_NPU]==0);
    double triple[] = {400,400,400,400,800,800,800,1000};
    double dual[] = {500,500,500,500,900,900,900,900};
    double pair[] = {500,500,500,500,500,500,900,900};
    double equal[] = {800,800,800,800,800,800,800,800};
    double tiny[] = {400,900};
    vg_opt[OPT_SYNC_ROLE] = vg_opt[OPT_SYNC_TAIL] = 0;
    for (int level = 3; level >= 0; level--) {
        char line[32];
        snprintf(line, sizeof line, "nhip.canbang=%d", level);
        opt_live(line);
        assert(balance_level() == level);
    }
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
    pthread_t thread;
    vg_opt[OPT_SYNC_LIBRARY] = 1;
    assert(!pthread_key_create(&test_key, forget_member));
    assert(!pthread_create(&thread, NULL, leave_scope, NULL));
    assert(!pthread_join(thread, NULL) && !members);
    assert(!pthread_key_delete(test_key));
    puts("vai_thu OK");
    return 0;
}
