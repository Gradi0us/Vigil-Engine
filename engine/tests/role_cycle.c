// Reproduce Android's temporary cpuset contraction on two disposable test
// threads. Only the affinity of the current test's own threads is modified.
#define _GNU_SOURCE
#include <assert.h>
#include <sched.h>
#include <unistd.h>
#include "../dieu_phoi.c"

char vg_root[1024];
bool wow_on;
static pthread_barrier_t sync_point;
static Member workers[2];
static void *idle(void *ctx) {
    Member *m = ctx;
    m->tid = (int)syscall(SYS_gettid);
    assert(!sched_getaffinity(0, sizeof m->old, &m->old));
    pthread_barrier_wait(&sync_point);
    pthread_barrier_wait(&sync_point);
    return NULL;
}
static void assign_mask(int tid, const cpu_set_t *mask) {
    assert(!sched_setaffinity(tid, sizeof *mask, mask));
}
static void matches(int tid, const cpu_set_t *want) {
    cpu_set_t set;
    assert(!sched_getaffinity(tid, sizeof set, &set));
    assert(CPU_EQUAL(&set, want));
}
int main(void) {
    cpu_set_t original, reduced, target, main_set, single;
    assert(!sched_getaffinity(0, sizeof original, &original));
    int n = CPU_COUNT(&original);
    if (n < 4) { puts("SKIP need at least four permitted CPUs"); return 77; }
    CPU_ZERO(&reduced); CPU_ZERO(&single);
    int first = -1, last = -1;
    for (int i = 0; i < CPU_SETSIZE; i++) if (CPU_ISSET(i, &original)) {
        if (first < 0) first = i;
        last = i;
        if (CPU_COUNT(&reduced) < n/2) CPU_SET(i, &reduced);
        role_power[i] = 500;
    }
    CPU_SET(first, &single);
    role_power[last] = 900;
    target = original;
    CPU_CLR(last, &target);
    CPU_ZERO(&main_set);
    CPU_SET(last, &main_set);
    role_n = last + 1;
    online = original;
    assert(!pthread_barrier_init(&sync_point, NULL, 3));
    pthread_t id[2];
    for (int i = 0; i < 2; i++)
        assert(!pthread_create(&id[i], NULL, idle, &workers[i]));
    pthread_barrier_wait(&sync_point);
    Member *main_worker = &workers[0], *other = &workers[1];
    members = main_worker;
    main_worker->next = other;
    main_worker->role = other->role = GAME;
    primary.current = main_worker->tid;
    vg_opt[OPT_SYNC_ROLE] = 0;
    vg_opt[OPT_SYNC_BALANCE] = 2;
    active = running = true;
    reserved_cpu = last;
    role_app_background(false);
    position(main_worker); position(other);
    matches(other->tid, &target);
    const int cycles = 100;
    for (int j = 0; j < cycles; j++) {
        role_app_background(true);
        assign_mask(0, &reduced);
        assign_mask(main_worker->tid, &reduced);
        assign_mask(other->tid, &reduced);
        sample_background_mask();
        position(other);
        matches(other->tid, &reduced);
        role_app_background(false);
        assert(!resume_roles(mono()));
        assign_mask(0, &original);
        assert(resume_roles(mono()));
        position(main_worker); position(other);
        matches(main_worker->tid, &main_set);
        matches(other->tid, &target);
    }
    assert(lifecycle.recovered == 2 * cycles);
    role_app_background(true);
    assign_mask(0, &reduced);
    assign_mask(other->tid, &single);
    sample_background_mask();
    assign_mask(0, &original);
    role_app_background(false);
    assert(resume_roles(mono()));
    position(other);
    matches(other->tid, &single);
    matches(0, &original);
    pthread_barrier_wait(&sync_point);
    for (int i = 0; i < 2; i++) assert(!pthread_join(id[i], NULL));
    pthread_barrier_destroy(&sync_point);
    printf("PASS cycles=%d available=%d worker=%d background=%d recovered=%u timeout=%u external_pin=kept\n",
           cycles, n, (int)CPU_COUNT(&target), (int)CPU_COUNT(&reduced), lifecycle.recovered, lifecycle.timeouts);
    return 0;
}
