#include <windows.h>
#include <stdio.h>

static FARPROC by_number(const char *dll, WORD number, const char *name) {
    HMODULE m = LoadLibraryA(dll);
    FARPROC f = m ? GetProcAddress(m, MAKEINTRESOURCEA(number)) : NULL;
    return f && f == GetProcAddress(m, name) ? f : NULL;
}

int main(void) {
    BOOL (WINAPI *os)(DWORD) = (void *)by_number("shlwapi", 437, "IsOS");
    if (!os || !os(0) || os(0xffffffff)) return 1;
    void (WINAPI *init)(void) = (void *)by_number("comctl32", 17, "InitCommonControls");
    if (!init) return 2;
    init();
    struct Parsed { DWORD size; LPCWSTR protocol; UINT len; LPCWSTR rest; UINT chars, scheme; } parsed = {0};
    HRESULT (WINAPI *parse)(LPCWSTR, struct Parsed *) = (void *)by_number("shlwapi", 2, "ParseURLW");
    parsed.size = sizeof parsed;
    if (!parse || parse(L"http://test", &parsed) || parsed.len != 4 ||
        parsed.chars != 6 || parsed.scheme != 2 || lstrcmpW(parsed.rest,L"//test")) return 5;
    if (!by_number("shell32", 190, "ILCreateFromPathW") ||
        !by_number("shlwapi", 12, "SHCreateMemStream") ||
        !by_number("shell32", 701, "CDefFolderMenu_Create2") ||
        !by_number("shell32", 155, "ILFree") ||
        !by_number("oleaut32", 7, "SysStringLen") ||
        !by_number("ws2_32", 115, "WSAStartup")) return 3;
    if (!by_number("user32", 1832, "GetDesktopWindow") ||
        !by_number("gdi32", 1732, "GetStockObject")) return 4;
    puts("ordinal OK");
    return 0;
}
