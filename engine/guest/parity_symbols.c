// So tên hàm công khai trong Windows SDK qua chính bộ nạp mà game dùng.
// Bảng tên do tools/win_game_parity.py sinh từ thư viện nhập của SDK.
#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    const char *dll;
    const char *symbol;
} Row;
static const Row entries[] = {
#include "game_imports.inc"
};

int main(void) {
    const unsigned n = (unsigned)ARRAYSIZE(entries);
    unsigned i = 0;
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
    printf("VGP1 BEGIN %u %u\n", (unsigned)sizeof(void *)*8, n);
    while (i < n) {
        const char *dll = entries[i].dll;
        HMODULE h = LoadLibraryA(dll);
        DWORD error = h ? 0 : GetLastError();
        int unknown = h && GetProcAddress(h, "VigilNonexistentGameApi_7461") != NULL;
        printf("VGP1 LIB %s %d %lu %d\n", dll, h != NULL, error, unknown);
        unsigned first = i;
        while (i < n && !strcmp(entries[i].dll, dll)) {
            char bits[81];
            unsigned j = 0;
            printf("VGP1 MAP %u ", i);
            while (i < n && !strcmp(entries[i].dll, dll) && j < sizeof(bits) - 1) {
                const char *key = entries[i].symbol;
                if (*key == '#') key = (const char *)(UINT_PTR)atoi(key+1);
                bits[j++] = (h && GetProcAddress(h, key)) ? '1' : '0';
                ++i;
            }
            bits[j] = 0;
            puts(bits);
        }
        printf("VGP1 DONE %u %u\n", first, i);
        fflush(stdout);
        // Các thư viện cùng tồn tại đến khi EXE kết thúc như ở một game.
    }
    printf("VGP1 END %u\n", i);
    return 0;
}
