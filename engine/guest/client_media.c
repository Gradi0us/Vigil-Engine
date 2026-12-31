// Differential test for shared buffers in Media Foundation. No codecs or camera required.
#define COBJMACROS
#define _WIN32_WINNT 0x0602
#include <windows.h>
#include <mfapi.h>
#include <mfobjects.h>
#include <stdio.h>

typedef HRESULT (WINAPI *Wrap)(IMFMediaBuffer *, DWORD, DWORD, IMFMediaBuffer **);
typedef HRESULT (WINAPI *Create)(DWORD, IMFMediaBuffer **);
#define REQ(x) do { if (!(x)) { printf("ERR line=%d\n", __LINE__); return 1; } } while (0)
int main(void) {
    HMODULE m = LoadLibraryW(L"mfplat.dll");
    Wrap wrap = (Wrap)(void *)GetProcAddress(m, "MFCreateMediaBufferWrapper");
    Create create = (Create)(void *)GetProcAddress(m, "MFCreateMemoryBuffer");
    IMFMediaBuffer *src = NULL, *view = NULL, *inner = NULL;
    BYTE *p = NULL, *q = NULL;
    DWORD cap = 0, len = 0;
    REQ(m && wrap && create);
    REQ(create(32, &src) == S_OK);
    REQ(IMFMediaBuffer_Lock(src, &p, &cap, &len) == S_OK && cap >= 32 && !len);
    for (DWORD i = 0; i < 32; ++i) p[i] = (BYTE)i;
    REQ(IMFMediaBuffer_Unlock(src) == S_OK);
    REQ(IMFMediaBuffer_SetCurrentLength(src, 17) == S_OK);
    const DWORD cases[][2] = {{0,0},{17,0},{18,0},{16,2},{16,1},{1,0xffffffffu},{0xffffffffu,2}};
    for (int i = 0; i < 7; ++i) {
        view = NULL;
        HRESULT hr = wrap(src, cases[i][0], cases[i][1], &view);
        printf("QA sub %u %u hr=%08lx view=%d\n", (unsigned)cases[i][0], (unsigned)cases[i][1], hr, !!view);
        if (view) IMFMediaBuffer_Release(view);
    }
    REQ(wrap(src, 3, 9, &view) == S_OK && view);
    REQ(IMFMediaBuffer_Lock(src, &p, NULL, NULL) == S_OK);
    REQ(IMFMediaBuffer_Lock(view, &q, &cap, &len) == S_OK);
    printf("QA sub lock max=%lu len=%lu alias=%d\n", cap, len, q == p + 3);
    REQ(q && q == p + 3 && q[0] == 3 && q[8] == 11);
    q[2] = 123;
    REQ(p[5] == 123);
    REQ(IMFMediaBuffer_Unlock(view) == S_OK && IMFMediaBuffer_Unlock(src) == S_OK);
    HRESULT too = IMFMediaBuffer_SetCurrentLength(view, 10);
    HRESULT cut = IMFMediaBuffer_SetCurrentLength(view, 5);
    REQ(IMFMediaBuffer_GetCurrentLength(view, &len) == S_OK);
    REQ(IMFMediaBuffer_GetCurrentLength(src, &cap) == S_OK);
    printf("QA sub length large=%08lx cut=%08lx view=%lu source=%lu\n", too, cut, len, cap);
    REQ(wrap(view, 2, 3, &inner) == S_OK && inner);
    IMFMediaBuffer_Release(src);
    IMFMediaBuffer_Release(view);
    REQ(IMFMediaBuffer_Lock(inner, &q, &cap, &len) == S_OK && q[0] == 123);
    printf("QA sub lifetime cap=%lu len=%lu byte=%u\n", cap, len, q[0]);
    REQ(IMFMediaBuffer_Unlock(inner) == S_OK);
    IMFMediaBuffer_Release(inner);
    FreeLibrary(m);
    return 0;
}
