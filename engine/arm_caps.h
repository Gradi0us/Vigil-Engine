#ifndef VIGIL_ARM_CAPS_H
#define VIGIL_ARM_CAPS_H
#include <stdbool.h>
#include <stdlib.h>
#include <sys/auxv.h>

typedef struct { bool lse, crc, aes, pmull, sha2, rcpc, rcpc2, rcpc3, ecv; } ArmCaps;

// Chỉ được bớt tính năng từ tập chung mà hệ điều hành công bố.
static inline ArmCaps arm_caps(unsigned long h, unsigned long h2) {
    ArmCaps c;
    c.lse = (h & (1ul << 8)) && !getenv("VG_NO_LSE");
    c.crc = (h & (1ul << 7)) && !getenv("VG_NO_CRC32");
    c.aes = (h & (1ul << 3)) && !getenv("VG_NO_AES");
    c.pmull = (h & (1ul << 4)) && !getenv("VG_NO_PMULL");
    c.sha2 = (h & (1ul << 6)) && !getenv("VG_NO_SHA2");
    c.rcpc = (h & (1ul << 15)) && !getenv("VG_NO_RCPC") && !getenv("VG_NO_LRCPC");
    c.rcpc2 = c.rcpc && (h & (1ul << 26)) && !getenv("VG_NO_LRCPC2");
    c.rcpc3 = c.rcpc2 && (h2 & (1ull << 46)) && !getenv("VG_NO_LRCPC3");
    c.ecv = (h2 & (1ul << 19)) && !getenv("VG_NO_ECV");
    return c;
}
static inline ArmCaps host_caps(void) {
    return arm_caps(getauxval(AT_HWCAP), getauxval(AT_HWCAP2));
}
static inline unsigned cache_step(unsigned long ctr) {
    unsigned i = ctr & 15, d = (ctr >> 16) & 15;
    return 4u << (i < d ? i : d);
}
#endif
