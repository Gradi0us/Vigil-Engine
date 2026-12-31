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
// CTR_EL0 as exposed to user space. Unknown capabilities (zero) always
// select both operations. The caller may force the conservative path.
typedef struct { unsigned step; bool clean_data, invalidate_code; } ArmCodeCache;
static inline ArmCodeCache arm_code_cache(unsigned long ctr, bool conservative) {
    bool idc = !conservative && (ctr & (1ul << 28));
    bool dic = idc && (ctr & (1ul << 29));
    return (ArmCodeCache){ cache_step(ctr), !idc, !dic };
}
#ifdef __aarch64__
// JIT uses separate RW and RX aliases. Synchronize the stores even with IDC,
// invalidate by execution address when required and always serialize fetch.
static inline void arm_publish_code(ArmCodeCache cache, unsigned long rw,
                                    unsigned long rx, unsigned long bytes) {
    if (!bytes) return;
    unsigned long mask = ~((unsigned long)cache.step - 1);
    if (cache.clean_data) {
        for (unsigned long p = rw & mask; p < rw + bytes; p += cache.step)
            __asm__ volatile("dc cvau, %0" :: "r"(p) : "memory");
    }
    __asm__ volatile("dsb ish" ::: "memory");
    if (cache.invalidate_code) {
        for (unsigned long p = rx & mask; p < rx + bytes; p += cache.step)
            __asm__ volatile("ic ivau, %0" :: "r"(p) : "memory");
        __asm__ volatile("dsb ish" ::: "memory");
    }
    __asm__ volatile("isb" ::: "memory");
}
#endif
#endif
