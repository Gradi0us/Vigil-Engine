#pragma once
// Last guest presentation path, independent of the Vulkan host backend.
#ifdef __ANDROID__
extern _Atomic int vigil_metric_api;
#define METRIC_API(id) __atomic_store_n((int *)&vigil_metric_api, (id), __ATOMIC_RELAXED)
#else
#define METRIC_API(id) ((void)0)
#endif
