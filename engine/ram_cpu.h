#pragma once
#include <sched.h>
#include <stdio.h>

static inline bool ram_small_mask(const cpu_set_t *allowed, const unsigned *power, cpu_set_t *small) {
    unsigned low = 0, high = 0;
    CPU_ZERO(small);
    for (int i = 0; i < CPU_SETSIZE; i++) {
        if (!CPU_ISSET(i, allowed)) continue;
        if (!power[i]) return false;
        if (power[i] > high) high = power[i];
        if (!low || power[i] < low) {
            low = power[i];
            CPU_ZERO(small);
        }
        if (power[i] == low) CPU_SET(i, small);
    }
    return low && low < high;
}

// Đăng ký vai trò sau bước này để bộ điều phối biết giới hạn ban đầu.
static inline void ram_background_cpu(void) {
    cpu_set_t allowed, small;
    unsigned power[CPU_SETSIZE] = {0};
    if (sched_getaffinity(0, sizeof allowed, &allowed)) return;
    for (int i = 0; i < CPU_SETSIZE; i++) {
        if (!CPU_ISSET(i, &allowed)) continue;
        char path[96];
        snprintf(path, sizeof path, "/sys/devices/system/cpu/cpu%d/cpu_capacity", i);
        FILE *file = fopen(path, "r");
        if (!file) return;
        int n = fscanf(file, "%u", &power[i]);
        fclose(file);
        if (n != 1) return;
    }
    if (ram_small_mask(&allowed, power, &small) && !sched_setaffinity(0, sizeof small, &small))
        opt_count(OPT_MEM_ECO, 0);
}
