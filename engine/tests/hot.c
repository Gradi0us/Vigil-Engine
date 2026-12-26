// Hai bước nhảy xa, thay toán hạng trong khối thứ hai sau khi đã chạy nóng.
#include <windows.h>
#include <stdio.h>
#include <string.h>
int main(void) {
    unsigned char *p = VirtualAlloc(NULL, 24576, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!p) return 1;
    for (int j = 0; j < 2; j++) {
        unsigned char a[] = { 0xba,7,0,0,0, 0x83,0xc1,1, 0xe9,0,0,0,0 };
        // Kéo đoạn đầu qua mốc dò dừng giữa vết.
        int prefix = j ? 0 : 16 * 5;
        for (int i = 0; i < prefix; i += 5) memcpy(p + i, a, 5);
        int off = 8192 - prefix - (int)sizeof a;
        memcpy(a + 9, &off, 4);
        memcpy(p + j*8192 + prefix, a, sizeof a);
    }
    unsigned char end[] = { 0x8d,0x04,0x11,0x83,0xd0,0,0xc3 };
    memcpy(p + 16384, end, sizeof end);
    int (*fn)(int) = (int (*)(int))p;
    for (int j = 1; j <= 2; j++) {
        p[8192 + 7] = (unsigned char)j;
        if (!FlushInstructionCache(GetCurrentProcess(), j == 1 ? p : p + 8192 + 7, j == 1 ? 24576 : 1)) return 2;
        for (int k = 0; k < 200000; k++) {
            if (fn(k) != k + 8 + j) return 3;
            if (fn(-2) != 7 + j) return 4; // ADC nhận cờ nhớ sau JMP
            if (k == 5000) Sleep(40);
        }
    }
    puts("hot OK");
    return 0;
}
