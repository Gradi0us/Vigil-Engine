#pragma once
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>

// Explicit VkDeviceMemory requested via vulkan-1.dll. No draw, map, submit,
// or presentation hooks. Count memory blocks, never their image/buffer aliases.
typedef struct GuestBlock {
    struct GuestBlock *next;
    uint64_t device, memory, bytes;
} GuestBlock;
typedef struct {
    GuestBlock *bucket[256];
    uint64_t live;
    bool incomplete;
    pthread_mutex_t mutex;
} GuestAllocations;

#define GUEST_ALLOCATIONS_INIT { .mutex = PTHREAD_MUTEX_INITIALIZER }

static inline unsigned guest_bucket(uint64_t device, uint64_t memory) {
    return (unsigned)(((device ^ memory) * UINT64_C(11400714819323198485)) >> 56);
}

static inline void guest_allocated(GuestAllocations *g, uint64_t device, uint64_t memory, uint64_t size) {
    if (!memory || !size) return;
    GuestBlock *block = malloc(sizeof *block);
    unsigned k = guest_bucket(device, memory);
    pthread_mutex_lock(&g->mutex);
    if (block && size <= UINT64_MAX - g->live) {
        *block = (GuestBlock){ g->bucket[k], device, memory, size };
        g->bucket[k] = block;
        g->live += size;
    } else {
        // Telemetry must never fail a successful game allocation.
        g->incomplete = true;
        free(block);
    }
    pthread_mutex_unlock(&g->mutex);
}

static inline void guest_released(GuestAllocations *g, uint64_t device, uint64_t memory) {
    if (!memory) return;
    unsigned k = guest_bucket(device, memory);
    GuestBlock *old = NULL;
    pthread_mutex_lock(&g->mutex);
    for (GuestBlock **p = &g->bucket[k]; *p; p = &(*p)->next) {
        if ((*p)->memory == memory && (*p)->device == device) {
            old = *p;
            *p = old->next;
            g->live -= old->bytes;
            break;
        }
    }
    pthread_mutex_unlock(&g->mutex);
    free(old);
}

static inline void guest_device_gone(GuestAllocations *g, uint64_t device, bool last) {
    pthread_mutex_lock(&g->mutex);
    for (unsigned i = 0; i < 256; i++) {
        GuestBlock **p = &g->bucket[i];
        while (*p) {
            GuestBlock *old = *p;
            if (device != old->device && !last) { p = &old->next; continue; }
            *p = old->next;
            g->live -= old->bytes;
            free(old);
        }
    }
    if (last) g->incomplete = false;
    pthread_mutex_unlock(&g->mutex);
}

static inline uint64_t guest_total(GuestAllocations *g) {
    pthread_mutex_lock(&g->mutex);
    uint64_t value = g->incomplete ? UINT64_MAX : g->live;
    pthread_mutex_unlock(&g->mutex);
    return value;
}
