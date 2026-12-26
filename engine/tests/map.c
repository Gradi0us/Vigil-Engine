#include <stdio.h>
// EDX:EAX chia liên tiếp cho một, không đổi thương và số dư.
__attribute__((noinline)) static unsigned calculate(unsigned x) {
    unsigned high = 0;
    __asm__ volatile(".rept 512\n\tidivl %%ecx\n\t.endr"
                     : "+&a"(x), "+&d"(high) : "c"(1) : "cc");
    return x | high;
}
int main(void) {
    for (unsigned i = 1; i <= 1000; i++)
        if (calculate(i) != i) return 1;
    puts("map OK");
    return 0;
}
