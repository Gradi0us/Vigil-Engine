// DLL đi kèm loader__loadlib: chỉ có hàm và biến đơn giản
#include <windows.h>
static LONG calls;
__declspec(dllexport) int ll_value = 1234;
__declspec(dllexport) int ll_add(int a, int b) { return a + b; }
__declspec(dllexport) int ll_count(void) { return (int)InterlockedIncrement(&calls); }
