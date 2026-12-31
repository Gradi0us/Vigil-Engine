#include "../arm_caps.h"
#include <assert.h>

static unsigned enabled(ArmCaps c) {
    return c.lse | c.crc << 1 | c.aes << 2 | c.pmull << 3 | c.sha2 << 4 |
           c.rcpc << 5 | c.rcpc2 << 6 | c.rcpc3 << 7 | c.ecv << 8;
}
int main(void) {
    static const char *names[] = {"VG_NO_LSE","VG_NO_CRC32","VG_NO_AES","VG_NO_PMULL",
        "VG_NO_SHA2","VG_NO_RCPC","VG_NO_LRCPC2","VG_NO_LRCPC3","VG_NO_ECV"};
    unsetenv("VG_NO_LRCPC");
    for (int i = 0; i < 9; i++) unsetenv(names[i]);
    assert(enabled(arm_caps(0, ~0ul)) == 256);
    assert(enabled(arm_caps(~0ul, ~0ul)) == 511);
    for (int i = 0; i < 9; i++) {
        assert(!setenv(names[i], "1", 1));
        unsigned off = i == 5 ? 224 : i == 6 ? 192 : 1u << i;
        assert(enabled(arm_caps(~0ul, ~0ul)) == (511 ^ off));
        unsetenv(names[i]);
    }
    assert(cache_step(0) == 4);
    assert(cache_step(4 | 5 << 16) == 64);
    assert(cache_step(5 | 3 << 16) == 32);
    ArmCodeCache c = arm_code_cache(0, false);
    assert(c.clean_data && c.invalidate_code && c.step == 4);
    c = arm_code_cache(0x9444c004ul, false);
    assert(!c.clean_data && c.invalidate_code && c.step == 64);
    c = arm_code_cache(3ul << 28, false);
    assert(!c.clean_data && !c.invalidate_code);
    c = arm_code_cache(2ul << 28, false); // inconsistent capability pair
    assert(c.clean_data && c.invalidate_code);
    c = arm_code_cache(3ul << 28, true);
    assert(c.clean_data && c.invalidate_code);
    return 0;
}
