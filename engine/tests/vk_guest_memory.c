#include <assert.h>
#include <stdio.h>
#include "../vk_guest_memory.h"
static GuestAllocations state = GUEST_ALLOCATIONS_INIT;
static void *worker(void *arg) {
    uint64_t device = (uintptr_t)arg;
    for (int batch = 0; batch < 12; batch++) {
        for (uint64_t k = 1; k <= 512; k++) guest_allocated(&state, device, k, k * 4096);
        for (uint64_t k = 512; k; k--) guest_released(&state, device, k);
    }
    return NULL;
}
int main(void) {
    guest_allocated(&state, 1, 17, 4096);
    guest_allocated(&state, 2, 17, 8192);
    guest_allocated(&state, 2, 0, 512);
    guest_released(&state, 2, 0);
    guest_released(&state, 2, 11);
    assert(guest_total(&state) == 12288);
    guest_released(&state, 2, 17);
    assert(guest_total(&state) == 4096);
    guest_allocated(&state, 2, 17, UINT64_C(1)<<35);
    guest_device_gone(&state, 1, false);
    assert(guest_total(&state) == UINT64_C(1)<<35);
    guest_allocated(&state, 2, 19, UINT64_MAX);
    assert(guest_total(&state) == UINT64_MAX);
    guest_device_gone(&state, 2, true);
    assert(!guest_total(&state));
    pthread_t team[6];
    for (uintptr_t i = 0; i < 6; i++)
        assert(!pthread_create(team+i, NULL, worker, (void *)(i+1)));
    for (int i = 0; i < 6; i++) assert(!pthread_join(team[i], NULL));
    assert(!guest_total(&state));
    puts("vk_guest_memory OK");
    return 0;
}
