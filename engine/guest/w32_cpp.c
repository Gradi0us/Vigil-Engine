#include <windows.h>
#include <stdio.h>
int main(void) {
    HMODULE m = LoadLibraryA("msvcp140.dll");
    if (!m) return 1;
    unsigned (__cdecl *size)(void) = (void *)GetProcAddress(m,"_Mtx_internal_imp_size_");
    int (__cdecl *map)(int) = (void *)GetProcAddress(m,"?_Winerror_map@std@@YAHH@Z");
    if (!size || size()!=48 || !map || map(2)!=2) return 2;
    void *(__attribute__((thiscall)) *init)(void *,int) = (void *)GetProcAddress(m,"??0_Lockit@std@@QAE@H@Z");
    void (__attribute__((thiscall)) *drop)(void *) = (void *)GetProcAddress(m,"??1_Lockit@std@@QAE@XZ");
    int object[2] = {-1,0x12345678};
    if (!init || !drop || init(object,3) != object || object[0] != 3 || object[1] != 0x12345678) return 3;
    drop(object);
    const char *old[] = {"msvcp120.dll","msvcp110.dll","msvcp100.dll","msvcp90.dll"};
    for (unsigned i = 0; i < sizeof old / sizeof *old; ++i) {
        HMODULE dll = LoadLibraryA(old[i]);
        if (!dll) return 4;
        const char *(__cdecl *message)(int) = (void *)GetProcAddress(dll,"?_Winerror_map@std@@YAPBDH@Z");
        if (!message) {
            printf("%s: missing _Winerror_map, error %lu\n", old[i], GetLastError());
            return 5;
        }
        const char *text = message(2);
        if (!text || !*text) {
            printf("%s: _Winerror_map(2) returned %s\n", old[i], text ? "empty" : "NULL");
            return 6;
        }
        if (GetProcAddress(dll,"_Mtx_internal_imp_size_")) {
            printf("%s: unexpected _Mtx_internal_imp_size_\n", old[i]);
            return 7;
        }
    }
    puts("msvcp140 x86 OK");
    return 0;
}
