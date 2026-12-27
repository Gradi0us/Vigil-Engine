#include <windows.h>
#include <stdio.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { printf("SAI %d %s\n", __LINE__, #x); return 1; } } while (0)
#define LOAD(m, n) ((void *)GetProcAddress(m, #n))
typedef void *HS;
typedef HRESULT (WINAPI *Trim)(HS, HS, HS *);

int main(void) {
    HMODULE rt = LoadLibraryA("combase.dll"), crt = LoadLibraryA("ucrtbase.dll");
    CHECK(rt && crt);
    HRESULT (WINAPI *make)(LPCWSTR, UINT, HS *) = LOAD(rt, WindowsCreateString);
    HRESULT (WINAPI *drop)(HS) = LOAD(rt, WindowsDeleteString);
    LPCWSTR (WINAPI *raw)(HS, UINT *) = LOAD(rt, WindowsGetStringRawBuffer);
    Trim start = LOAD(rt, WindowsTrimStringStart), end = LOAD(rt, WindowsTrimStringEnd);
    HRESULT (WINAPI *replace)(HS, HS, HS, HS *) = LOAD(rt, WindowsReplaceString);
    HRESULT (WINAPI *unreg)(void *) = LOAD(rt, RoUnregisterForApartmentShutdown);
    CHECK(make && drop && raw && start && end && replace && unreg);
    HS s = NULL, cut = NULL, a = NULL, b = NULL, x = NULL, y = NULL, z = NULL;
    UINT n = 0;
    CHECK(make(L" .aa\0aa. ", 9, &s)==S_OK && make(L". ", 2, &cut)==S_OK);
    CHECK(make(L"aa", 2, &a)==S_OK && make(L"X", 1, &b)==S_OK);
    CHECK(start(s, NULL, &x)==E_INVALIDARG && end(s, cut, NULL)==E_INVALIDARG);
    CHECK(start(s, cut, &x)==S_OK && end(x, cut, &y)==S_OK);
    CHECK(replace(y, NULL, b, &z)==E_INVALIDARG && replace(y, a, b, &z)==S_OK);
    CHECK(!memcmp(raw(z, &n), L"X\0X", 8) && n==3);
    drop(z);
    CHECK(replace(a, a, NULL, &z)==S_OK && !z);
    drop(s); drop(cut); drop(a); drop(b); drop(x); drop(y);
    CHECK(unreg(NULL)==E_NOTIMPL);

    void *(__cdecl *alloc_al)(size_t,size_t) = LOAD(crt, _aligned_malloc);
    void *(__cdecl *grow)(void *,size_t,size_t,size_t) = LOAD(crt, _aligned_recalloc);
    void *(__cdecl *offset)(void *,size_t,size_t,size_t,size_t) = LOAD(crt, _aligned_offset_recalloc);
    void (__cdecl *release)(void *) = LOAD(crt, _aligned_free);
    int *(__cdecl *err)(void) = LOAD(crt, _errno);
    CHECK(alloc_al && grow && offset && release && err);
    CHECK(!alloc_al(16, 3) && *err()==22);
    CHECK(!alloc_al((size_t)-1, 32) && *err()==12);
    BYTE *p = alloc_al(4, 32);
    CHECK(p && !((ULONG_PTR)p & 31));
    p[0]=42;
    CHECK(!grow(p, (size_t)-1, 2, 32) && *err()==12 && p[0]==42);
    CHECK(!offset(NULL, (size_t)-1, 2, 32, 1) && *err()==12);
    p = grow(p, 2, 4, 32);
    CHECK(p && p[0]==42 && !p[4] && !p[7]);
    release(p);

    BOOL (WINAPI *precise)(ULONGLONG *,ULONGLONG *,BOOL *) =
        LOAD(GetModuleHandleA("kernel32.dll"), GetSystemTimeAdjustmentPrecise);
    ULONGLONG adj = ~0ull, inc = ~0ull;
    DWORD old, step;
    BOOL disabled, previous;
    CHECK(precise && GetSystemTimeAdjustment(&old, &step, &previous));
    CHECK(precise(&adj, &inc, &disabled) && adj==old && inc==step && disabled==previous);
    CHECK(!precise(NULL, &inc, &disabled) && GetLastError()==ERROR_INVALID_PARAMETER);
    puts("R18 runtime OK");
    return 0;
}
