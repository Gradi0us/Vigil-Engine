#pragma once
#include <stdint.h>
typedef struct {
    const char *name, *provider;
    char hardware[64], instance[96];
    uint32_t vendor, device, flags;
    uint64_t vram, shared;
} VigilGpuProfile;
const VigilGpuProfile *vigil_gpu_profile(void);
#define VIGIL_DISPLAY_VERSION "21.1.0.0"
