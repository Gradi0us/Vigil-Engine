#include <windows.h>
#include <stdio.h>
#include <wchar.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { \
    fprintf(stderr, "r32_fs line %d, %s (error %lu)\n", __LINE__, #x, GetLastError()); \
    goto cleanup; \
} } while (0)

int main(void) {
    WCHAR dir[MAX_PATH], name[MAX_PATH], first[MAX_PATH], second[MAX_PATH];
    WCHAR longdir[MAX_PATH], slash[MAX_PATH];
    const WCHAR prefix[] = L"\x4fdd\x5b58\x6a94-extra";
    DWORD len = GetTempPathW(MAX_PATH, dir);
    int owned = 0, made_first = 0, made_second = 0, result = 1;
    CHECK(len && len < MAX_PATH - 40);
    swprintf(dir + len, MAX_PATH - len, L"r32fs-%08lX-%08lX", GetCurrentProcessId(), GetTickCount());
    CHECK(CreateDirectoryW(dir, NULL));
    owned = 1;
    len = (DWORD)wcslen(dir);

    // A supplied number formats a name without reserving a file.
    CHECK(GetTempFileNameW(dir, prefix, 0x1234abcd, name) == 0xabcd);
    CHECK(!wcsncmp(name, dir, len) && !wcscmp(name + len, L"\\\x4fdd\x5b58\x6a94" L"ABCD.tmp"));
    CHECK(GetFileAttributesW(name) == INVALID_FILE_ATTRIBUTES && GetLastError() == ERROR_FILE_NOT_FOUND);
    swprintf(slash, MAX_PATH, L"%ls/", dir);
    CHECK(GetTempFileNameW(slash, L"save", 1, name) == 1);
    CHECK(!wcscmp(name + len, L"/\\sav1.tmp"));

    // Zero reserves a distinct file on each call, including for non-ASCII prefixes.
    made_first = GetTempFileNameW(dir, prefix, 0, first) != 0;
    CHECK(made_first && !wcsncmp(first + len, L"\\\x4fdd\x5b58\x6a94", 4));
    made_second = GetTempFileNameW(dir, prefix, 0, second) != 0;
    CHECK(made_second && wcscmp(first, second));
    CHECK(GetFileAttributesW(first) != INVALID_FILE_ATTRIBUTES);
    CHECK(GetFileAttributesW(second) != INVALID_FILE_ATTRIBUTES);

    // Windows checks the directory length before attempting to resolve it.
    memcpy(longdir, dir, (len + 1) * sizeof(*dir));
    longdir[len++] = '\\';
    while (len < MAX_PATH - 12) longdir[len++] = 'x';
    longdir[len] = 0;
    CHECK(!GetTempFileNameW(longdir, L"sav", 1, name) && GetLastError() == ERROR_BUFFER_OVERFLOW);
    longdir[len - 1] = 0;
    CHECK(!GetTempFileNameW(longdir, L"sav", 1, name) && GetLastError() == ERROR_DIRECTORY);
    result = 0;
cleanup:
    if (made_second && !DeleteFileW(second)) result = 1;
    if (made_first && !DeleteFileW(first)) result = 1;
    if (owned && !RemoveDirectoryW(dir)) result = 1;
    if (!result) puts("r32_fs OK");
    return result;
}
