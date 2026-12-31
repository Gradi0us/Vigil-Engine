#include <intrin.h>
#include <stdio.h>
#include <stdlib.h>

// Verify the guest-visible feature set independently of host feature discovery.
int main(int argc, char **argv) {
    int a[4], b[4];
    if (argc != 3) return 2;
    int avx = atoi(argv[1]), disabled = atoi(argv[2]);
    __cpuidex(a, 1, 0);
    __cpuidex(b, 7, 0);
    unsigned ecx = a[2], ebx = b[1];
    int mask = ((ecx >> 12) & 1) | (((ecx >> 29) & 1) << 1)
             | (((ebx >> 3) & 1) << 2) | (((ebx >> 8) & 1) << 3);
    int ok = mask == ((avx ? 15 : 12) & ~disabled)
          && ((ecx >> 28) & 1) == avx && ((ebx >> 5) & 1) == avx;
    printf("QA658 avx=%d disabled=%d mask=%d ok=%d\n", avx, disabled, mask, ok);
    return !ok;
}
