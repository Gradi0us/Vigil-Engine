// Link with ole32, shell32 and uuid. No shortcuts are opened or executed.
#define COBJMACROS
#include <windows.h>
#include <shlobj.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

#define CHECK(x) do { if (!(x)) { printf("r32_com failed at %d: %s\n", __LINE__, #x); goto cleanup; } } while (0)

int main(void) {
    IShellLinkW *link = NULL;
    IShellLinkA *ansi = NULL;
    IPersistFile *file = NULL;
    LPITEMIDLIST source = NULL, first = NULL, second = NULL;
    WCHAR target[MAX_PATH], temp[MAX_PATH], name[MAX_PATH], path[MAX_PATH];
    int owned = 0, result = 1;
    HRESULT init = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    CHECK(SUCCEEDED(init));
    DWORD len = GetModuleFileNameW(NULL, target, MAX_PATH);
    CHECK(len && len < MAX_PATH);
    len = GetTempPathW(MAX_PATH, temp);
    CHECK(len && len < MAX_PATH - 16);
    CHECK(GetTempFileNameW(temp, L"r32", 0, name));
    owned = 1;
    size_t count = wcslen(name);
    CHECK(count + 4 < MAX_PATH);
    memcpy(path, name, count * sizeof(WCHAR));
    memcpy(path + count, L".lnk", sizeof(L".lnk"));
    CHECK(MoveFileW(name, path));
    memcpy(name, path, (count + 5) * sizeof(WCHAR));

    CHECK(CoCreateInstance(&CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER,
                           &IID_IShellLinkW, (void **)&link) == S_OK && link);
    CHECK(IShellLinkW_QueryInterface(link, &IID_IShellLinkA, (void **)&ansi) == S_OK && ansi);
    CHECK(IShellLinkW_QueryInterface(link, &IID_IPersistFile, (void **)&file) == S_OK && file);
    source = ILCreateFromPathW(target);
    CHECK(source);
    CHECK(IShellLinkA_SetIDList(ansi, source) == S_OK);
    ILFree(source);
    source = NULL;
    CHECK(IPersistFile_IsDirty(file) == S_OK);
    CHECK(IShellLinkW_GetPath(link, path, MAX_PATH, NULL, SLGP_RAWPATH) == S_OK);
    CHECK(!lstrcmpiW(target, path));
    CHECK(IShellLinkW_GetIDList(link, &first) == S_OK && first);
    CHECK(IShellLinkA_GetIDList(ansi, &second) == S_OK && second && first != second);
    CHECK(ILIsEqual(first, second));
    CHECK(IPersistFile_Save(file, name, TRUE) == S_OK);
    CHECK(IShellLinkW_SetPath(link, temp) == S_OK);
    CHECK(SHGetPathFromIDListW(first, path) && !lstrcmpiW(path, target));
    CHECK(IPersistFile_Load(file, name, STGM_READ) == S_OK);
    ILFree(second);
    second = NULL;
    CHECK(IShellLinkW_GetIDList(link, &second) == S_OK && second);
    CHECK(SHGetPathFromIDListW(second, path) && !lstrcmpiW(path, target));
    result = 0;
cleanup:
    if (source) ILFree(source);
    if (second && second != first) ILFree(second);
    if (first) ILFree(first);
    if (file) IPersistFile_Release(file);
    if (ansi) IShellLinkA_Release(ansi);
    if (link) IShellLinkW_Release(link);
    if (SUCCEEDED(init)) CoUninitialize();
    if (owned && !DeleteFileW(name)) result = 1;
    if (!result) puts("r32_com OK");
    return result;
}
