#pragma once
#include "d3d.h"
#include "bo_nho_gpu.h"
#include "d3d_breakdown.h"
void gpu_group(const GpuMem *m, unsigned group);
bool gpu_target(Dev *d, const VkMemoryRequirements *q, bool dedicated, VkImage image, GpuMem *out);
void gpu_heap_kind(const GpuMem *m, u32 flags);
void gpu_bound(const GpuMem *m, u64 at);
void gpu_touch(const GpuMem *m);
