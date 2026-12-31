// Build with $NDK/toolchains/llvm/prebuilt/<host>/bin/aarch64-linux-android26-clang -O2 -o vigil_clock vigil_clock.c
#include <stdint.h>
#include <stdio.h>
#include <time.h>
int main(void) {
    struct timespec m, b;
    if (clock_gettime(CLOCK_MONOTONIC, &m) || clock_gettime(CLOCK_BOOTTIME, &b)) return 1;
    printf("%lld %lld\n", (long long)m.tv_sec * 1000000000 + m.tv_nsec,
           (long long)b.tv_sec * 1000000000 + b.tv_nsec);
    return 0;
}
