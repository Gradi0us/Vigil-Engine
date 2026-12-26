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
    puts("msvcp140 x86 OK");
    return 0;
}
