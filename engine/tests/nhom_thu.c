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
    char presets[] = "cao,bat", enable[] = "nhip.nhom=1,nhip.thuvien=1", off[] = "tat";
    assert(!opt_on(OPT_SYNC_GROUP) && !opt_on(OPT_SYNC_LIBRARY));
    opt_live(presets);
    assert(!opt_on(OPT_SYNC_GROUP) && !opt_on(OPT_SYNC_LIBRARY));
    opt_live(enable);
    assert(opt_on(OPT_SYNC_GROUP) && opt_on(OPT_SYNC_LIBRARY));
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
    puts("nhom_thu OK");
    return 0;
}
