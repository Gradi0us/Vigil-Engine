// DLL đi kèm loader__delay, được nhập trễ
#include <windows.h>
static int attached;
__declspec(dllexport) int dl_mul(int a, int b) { return a * b; }
__declspec(dllexport) int dl_attached(void) { return attached; }
__declspec(dllexport) int dl_other(void) { return 17; }
BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, void *r) { (void)h; (void)r; if (reason == DLL_PROCESS_ATTACH) attached = 1; return TRUE; }
