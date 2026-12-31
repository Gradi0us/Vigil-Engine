#define COBJMACROS
#include <windows.h>
#include <ole2.h>
#include <stdio.h>
int main(void) {
    FILETIME ft = {0};
    GetSystemTimeAsFileTime(&ft);
    printf("WOWQA clock=%d\n", ft.dwHighDateTime != 0);
    HRESULT hr = CoInitialize(NULL);
    if (FAILED(hr)) return 2;
    const WCHAR *ids[] = {L"Msxml2.DOMDocument", L"MSXML.DOMDocument"};
    int errors = !ft.dwHighDateTime;
    for (int i=0; i<2; ++i) {
        CLSID id;
        IDispatch *doc = NULL;
        HRESULT lookup = CLSIDFromProgID(ids[i], &id);
        if (FAILED(lookup)) { printf("WOWQA id=%d lookup=%08lx\n", i, lookup); ++errors; continue; }
        hr = CoCreateInstance(&id, NULL, CLSCTX_INPROC_SERVER, &IID_IDispatch, (void **)&doc);
        printf("WOWQA id=%d lookup=%08lx create=%08lx\n", i, lookup, hr);
        if (doc) IDispatch_Release(doc);
        else ++errors;
    }
    CoUninitialize();
    return errors;
}
