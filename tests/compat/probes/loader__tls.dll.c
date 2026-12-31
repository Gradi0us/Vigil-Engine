// DLL đi kèm loader__tls: biến luồng tĩnh, TLS callback, nạp muộn khi đã có luồng chạy
#include <windows.h>
static __declspec(thread) int tv = 321; static __declspec(thread) int tz; static __declspec(thread) char tbuf[64] = "dll tls";
static __declspec(align(64)) __declspec(thread) int aligned = 9;
static LONG cb_attach, cb_tattach, cb_tdetach, cb_before_main = -1;
static void NTAPI callback(void *h, DWORD reason, void *r) { (void)h; (void)r; if (reason == 1) cb_attach++; if (reason == 2) InterlockedIncrement(&cb_tattach); if (reason == 3) InterlockedIncrement(&cb_tdetach); }
#ifdef _WIN64
#pragma comment(linker, "/INCLUDE:_tls_used")
#pragma comment(linker, "/INCLUDE:vp_tls_cb")
#pragma const_seg(".CRT$XLM")
extern const PIMAGE_TLS_CALLBACK vp_tls_cb;
const PIMAGE_TLS_CALLBACK vp_tls_cb = callback;
#pragma const_seg()
#else
#pragma comment(linker, "/INCLUDE:__tls_used")
#pragma comment(linker, "/INCLUDE:_vp_tls_cb")
#pragma data_seg(".CRT$XLM")
PIMAGE_TLS_CALLBACK vp_tls_cb = callback;
#pragma data_seg()
#endif
extern DWORD _tls_index;
__declspec(dllexport) int tls_get(void) { return tv; }
__declspec(dllexport) void tls_set(int v) { tv = v; tz = v; }
__declspec(dllexport) int tls_zero(void) { return tz; }
__declspec(dllexport) const char *tls_text(void) { return tbuf; }
__declspec(dllexport) int tls_aligned(void) { return ((ULONG_PTR)&aligned & 63) == 0 && aligned == 9; }
__declspec(dllexport) int tls_index(void) { return (int)_tls_index; }
__declspec(dllexport) int tls_cb(int k) { return k == 1 ? cb_attach : k == 2 ? cb_tattach : k == 3 ? cb_tdetach : cb_before_main; }
BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, void *r) { (void)h; (void)r; if (reason == 1) cb_before_main = cb_attach; return TRUE; }
