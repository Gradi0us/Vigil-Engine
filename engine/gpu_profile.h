#pragma once
#include <stdint.h>
typedef struct {
    const char *name, *provider;
    char hardware[64], instance[96];
    uint32_t vendor, device, flags;
    uint64_t vram, shared;
} VigilGpuProfile;
const VigilGpuProfile *vigil_gpu_profile(void);
// Một phiên bản driver duy nhất cho registry, WMI, D3D9 và DXGI: trên Windows bốn nơi này luôn trùng nhau
#define VIGIL_DISPLAY_VERSION "31.0.101.5000"
#define VIGIL_DISPLAY_VERSION_HIGH (31u << 16 | 0u)
#define VIGIL_DISPLAY_VERSION_LOW (101u << 16 | 5000u)
