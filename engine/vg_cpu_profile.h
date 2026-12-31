#pragma once
#include "vg.h"

#define VG_CPU_BRAND "Vigil Engine Virtual CPU @ 2.50GHz"
#define VG_CPU_VENDOR "GenuineIntel"
enum { VG_CPU_MHZ = 2500 };
extern int vg_cpu_count;
static inline u32 vg_cpu_signature(void) { return cpu_avx ? 0x000506e3 : 0x000106a5; }
static inline u32 vg_cpu_features(void) { return 1u << 0 | 1u << 4 | 1u << 8 | 1u << 15 | 1u << 19 | 1u << 23 | 1u << 24 | 1u << 25 | 1u << 26 | 1u << 28; }
static inline u16 vg_cpu_revision(void) {
    u32 sig = vg_cpu_signature();
    return (u16)(((sig >> 4 & 15) << 8) | ((sig >> 16 & 15) << 12) | (sig & 15));
}
static inline const char *vg_cpu_identifier(void) {
    return cpu_avx ? "Intel64 Family 6 Model 94 Stepping 3" : "Intel64 Family 6 Model 26 Stepping 5";
}
