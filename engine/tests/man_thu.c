#include "../nhip_man.h"
#include <assert.h>

int main(void) {
    ManStats s = {0};
    Man m = {100, 10, 1};
    assert(!man_target(&m, 101, 101));
    assert(man_target(&m, 101, 108) == 105);
    assert(!man_target(&m, 106, 108));
    for (unsigned i = 101; i < 500; i++)
        assert(man_target(&m, 101, i) <= i);
    for (int i = 1; i <= 100; ++i) man_add(&s, i, 100);
    assert(man_pct(&s, 50) == 50 && man_pct(&s, 95) == 95 && man_pct(&s, 99) == 99);
    for (int i = 0; i < 1024; ++i) man_add(&s, 30, 10);
    assert(man_pct(&s, 99) == 30 && s.repeats == 2048);
    return 0;
}
