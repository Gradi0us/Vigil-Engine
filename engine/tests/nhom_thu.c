#define _GNU_SOURCE
#include <assert.h>
#include "../../android/hieu_nang.c"

bool wow_on;
char vg_root[1024];
static int opened, closed;
static char token;
static Session *open_mock(Manager *m, const i32 *ids, size_t n, i64 goal) {
    assert(!m && goal == 10000000);
    opened++;
    if (n > HOT) return NULL;
    assert(n == HOT);
    for (int i = 0; i < HOT; i++) assert(ids[i] == i + 3);
    return (Session *)&token;
}
static void close_mock(Session *s) {
    assert(s == (Session *)&token);
    closed++;
}
int main(void) {
    char presets[] = "bat", enable[] = "cao", off[] = "tat";
    char explicit_on[] = "cao;nhip.nhom=1;nhip.thuvien=1";
    char overrides[] = "cao;nhip.nhom=0;nhip.thuvien=0";
    assert(!opt_on(OPT_SYNC_GROUP) && !opt_on(OPT_SYNC_LIBRARY));
    opt_live(presets);
    assert(!opt_on(OPT_SYNC_GROUP) && !opt_on(OPT_SYNC_LIBRARY));
    opt_live(enable);
    assert(!opt_on(OPT_SYNC_GROUP) && !opt_on(OPT_SYNC_LIBRARY));
    opt_live(explicit_on);
    assert(opt_on(OPT_SYNC_GROUP) && opt_on(OPT_SYNC_LIBRARY));
    opt_live(overrides);
    assert(!opt_on(OPT_SYNC_GROUP) && !opt_on(OPT_SYNC_LIBRARY));
    opt_live(off);
    assert(!opt_on(OPT_SYNC_GROUP) && !opt_on(OPT_SYNC_LIBRARY));
    assert(group_limit(-1) == HOT && group_limit(128) == GROUP_MAX);
    Hot all[9];
    for (int i = 0; i < 9; i++) all[i] = (Hot){i + 1, 0, i == 8 ? 10u : 11u + (u32)i};
    i32 now[GROUP_MAX], fallback[HOT];
    int k = select_hot(all, 9, 10, now, group_limit(8));
    assert(k == 8);
    for (int i = 0; i < k; i++) assert(now[i] == 8 - i);
    memcpy(fallback, now, sizeof fallback);
    qsort(now, (size_t)k, sizeof *now, by_tid);
    ph.create = open_mock;
    ph.close = close_mock;
    session = (Session *)&token;
    int cooldown = 0;
    assert(update_group(NULL, now, k, fallback, 10000000, &cooldown) == HOT);
    assert(opened == 2 && closed == 1 && cooldown == 60 && session);
    Hot stale = {2147483647, 0, 1000000};
    int n = 1;
    bool heavy = true;
    assert(!hot_threads(&stale, &n, 1, now, &heavy, true) && !heavy && !stale.took);
    assert(!n);
    const char *names[] = {"12 (vg-odia) S", "90 (vg-ram) R", "2 (vg-ram-other) S",
                           "21 (GXWorker:1) R", "33 (name (vg-ram)) S", "invalid"};
    for (int j = 0; j < 6; j++)
        assert(maintenance_thread(names[j], strrchr(names[j], ')')) == (j < 2));
    end_hints();
    end_hints();
    assert(!session && closed == 2 && !vigil_hinted());
    float gaps[4];
    tick(); tick();
    assert(vigil_frames() == 2 && vigil_present_tid());
    assert(vigil_gaps(gaps, 4) == 1);
    tick();
    vigil_metrics_background(true);
    vigil_metrics_background(true);
    tick(); tick();
    assert(!vigil_present_tid() && vigil_frames() == 3 && !vigil_gaps(gaps, 4));
    vigil_metrics_background(false);
    tick();
    assert(vigil_frames() == 4 && !vigil_gaps(gaps, 4));
    vigil_metrics_background(false);
    tick();
    assert(vigil_frames() == 5 && vigil_gaps(gaps, 4) == 1);
    assert(atomic_load(&visibility_epoch) == 2);
    puts("nhom_thu OK");
    return 0;
}
