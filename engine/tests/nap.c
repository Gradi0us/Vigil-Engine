#include "../nap.h"
#include <assert.h>

int main(void) {
    LoadRate slow = {0}, fast = {0};
    assert(load_estimate(slow,1) == UINT64_MAX);
    load_learn(&slow,100000,2000000);
    load_learn(&fast,100000,200000);
    load_learn(&fast,0,999);
    load_learn(&fast,1000,0);
    assert(load_estimate(slow,50000) == 1000000);
    assert(load_estimate(fast,50000) == 100000);
    load_learn(&fast,100000,400000);
    assert(load_estimate(fast,50000) > 100000 && load_estimate(fast,50000) < 200000);

    LoadBudget b = {0};
    uint64_t now = 1000000000;
    assert(load_unlimited(&b,now,false));
    load_frame(&b,now);
    assert(!load_unlimited(&b,now,false));
    assert(b.limit == LOAD_TICK_NS/8);
    for (int i = 0; i < 10; i++) assert(load_take(&b,200000,false));
    assert(!load_take(&b,100000,false));
    assert(load_take(&b,0,false) && b.lists == 10);
    load_frame(&b,now += 33333333);
    assert(b.limit > LOAD_TICK_NS/8);
    assert(load_take(&b,UINT64_MAX,false) && b.spent == b.limit);
    assert(!load_take(&b,1,false));

    // Chờ fence phải nộp hết phần còn lại dù chưa có Present mới.
    for (int i = 1; i < 17; i++)
        assert(load_take(&b,UINT64_MAX,load_unlimited(&b,now,true)));
    assert(b.lists == 17 && !load_take(&b,1,false));
    assert(!load_unlimited(&b,now+load_idle(&b)-1,false));
    assert(load_unlimited(&b,now+load_idle(&b),false));
    for (int i = 0; i < 20; i++) load_frame(&b,now += 1000000);
    assert(b.limit == LOAD_FLOOR_NS);
    assert(load_take(&b,b.limit,false) && !load_take(&b,1,false));
    load_frame(&b,now+1000000000);
    assert(b.period == LOAD_TICK_NS);
    return 0;
}
