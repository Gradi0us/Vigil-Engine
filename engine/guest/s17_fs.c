// X86/X64 guest. No arguments. Create one private TEMP directory and remove
// only files created by this run. Run identical binaries on Windows and Vigil.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>

#define REQUIRE(x) do { if (!(x)) { DWORD e = GetLastError(); \
    printf("FS17 FAIL line=%d error=%lu\n", __LINE__, e); goto done; } } while (0)
enum { ROUNDS = 3, QUERIES = 4096 };

static BOOL create_asset(const char *path, DWORD bytes, BOOL *owned) {
    HANDLE h = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    DWORD n = 0;
    BOOL ok;
    if (h == INVALID_HANDLE_VALUE) return FALSE;
    *owned = TRUE;
    ok = WriteFile(h, "0123456789", bytes, &n, NULL) && n == bytes;
    return CloseHandle(h) && ok;
}

static BOOL one(const char *path, const char *leaf, DWORD size) {
    WIN32_FIND_DATAA a;
    HANDLE h = FindFirstFileA(path, &a);
    BOOL ok;
    if (h == INVALID_HANDLE_VALUE) return FALSE;
    ok = !strcmp(a.cFileName, leaf) && !a.nFileSizeHigh && a.nFileSizeLow == size &&
         !(a.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) &&
         !FindNextFileA(h, &a) && GetLastError() == ERROR_NO_MORE_FILES;
    return FindClose(h) && ok;
}

static BOOL missing(const char *path, DWORD error) {
    WIN32_FIND_DATAA a;
    HANDLE h = FindFirstFileA(path, &a);
    if (h == INVALID_HANDLE_VALUE) return GetLastError() == error;
    FindClose(h);
    return FALSE;
}

static BOOL benchmark(const char *path, LONGLONG hz) {
    WIN32_FIND_DATAA a;
    LARGE_INTEGER start, end;
    DWORD sum = 0;
    if (!QueryPerformanceCounter(&start)) return FALSE;
    for (int i = 0; i < QUERIES; ++i) {
        HANDLE h = FindFirstFileA(path, &a);
        if (h == INVALID_HANDLE_VALUE) return FALSE;
        sum += a.nFileSizeLow;
        if (!FindClose(h)) return FALSE;
    }
    if (!QueryPerformanceCounter(&end) || end.QuadPart <= start.QuadPart || sum != QUERIES * 7u)
        return FALSE;
    printf("FS17 exact n=%d sum=%lu us=%lld\n", QUERIES, sum,
           (end.QuadPart - start.QuadPart) * 1000000LL / hz);
    return TRUE;
}

int main(void) {
    char temp[MAX_PATH], dir[MAX_PATH], asset[MAX_PATH], other[MAX_PATH], lower[MAX_PATH];
    char mask[MAX_PATH], bad[MAX_PATH], old[MAX_PATH], rel[MAX_PATH], root[MAX_PATH];
    WCHAR wide[MAX_PATH];
    WIN32_FIND_DATAA a;
    WIN32_FIND_DATAW w;
    LARGE_INTEGER freq;
    BOOL own_dir = FALSE, own_asset = FALSE, own_other = FALSE, changed = FALSE;
    HANDLE find = INVALID_HANDLE_VALUE;
    int result = 1;
    DWORD n = GetTempPathA(MAX_PATH, temp);
    REQUIRE(n && n < MAX_PATH - 72);
    REQUIRE(QueryPerformanceFrequency(&freq) && freq.QuadPart > 0);
    n = GetCurrentDirectoryA(MAX_PATH, old);
    REQUIRE(n && n < MAX_PATH);
    for (unsigned attempt = 0; attempt < 32; ++attempt) {
        snprintf(dir, sizeof dir, "%svg17_%08lx_%08lx_%u", temp, GetCurrentProcessId(), GetTickCount(), attempt);
        if (CreateDirectoryA(dir, NULL)) { own_dir = TRUE; break; }
        REQUIRE(GetLastError() == ERROR_ALREADY_EXISTS);
    }
    REQUIRE(own_dir);
    snprintf(asset, sizeof asset, "%s\\Map.DAT", dir);
    snprintf(other, sizeof other, "%s\\New.DAT", dir);
    snprintf(lower, sizeof lower, "%s\\map.dat", dir);
    snprintf(mask, sizeof mask, "%s\\*.dat", dir);
    snprintf(bad, sizeof bad, "%s\\absent\\no.dat", dir);
    REQUIRE(missing(asset, ERROR_FILE_NOT_FOUND));
    REQUIRE(missing(bad, ERROR_PATH_NOT_FOUND));
    REQUIRE(create_asset(asset, 7, &own_asset));
    REQUIRE(one(asset, "Map.DAT", 7));
    REQUIRE(one(lower, "Map.DAT", 7));
    REQUIRE(MultiByteToWideChar(CP_ACP, 0, lower, -1, wide, MAX_PATH));
    find = FindFirstFileExW(wide, FindExInfoBasic, &w, FindExSearchNameMatch, NULL, 0);
    REQUIRE(find != INVALID_HANDLE_VALUE && !wcscmp(w.cFileName, L"Map.DAT") && w.nFileSizeLow == 7);
    REQUIRE(!FindNextFileW(find, &w) && GetLastError() == ERROR_NO_MORE_FILES);
    REQUIRE(FindClose(find));
    find = INVALID_HANDLE_VALUE;
    REQUIRE(SetCurrentDirectoryA(dir));
    changed = TRUE;
    REQUIRE(one(".\\Map.DAT", "Map.DAT", 7));
    REQUIRE(asset[1] == ':');
    snprintf(rel, sizeof rel, "%c:Map.DAT", asset[0]);
    REQUIRE(one(rel, "Map.DAT", 7));
    REQUIRE(one(asset + 2, "Map.DAT", 7));
    snprintf(root, sizeof root, "%c:/", asset[0]);
    REQUIRE(GetFileAttributesA(root) != INVALID_FILE_ATTRIBUTES);
    REQUIRE(SetCurrentDirectoryA(old));
    changed = FALSE;
    for (int i = 0; i < ROUNDS; ++i) REQUIRE(benchmark(asset, freq.QuadPart));
    REQUIRE(MoveFileA(asset, other));
    own_asset = FALSE;
    own_other = TRUE;
    REQUIRE(missing(lower, ERROR_FILE_NOT_FOUND));
    REQUIRE(one(other, "New.DAT", 7));
    REQUIRE(create_asset(asset, 3, &own_asset));
    REQUIRE(one(lower, "Map.DAT", 3));
    find = FindFirstFileA(mask, &a);
    REQUIRE(find != INVALID_HANDLE_VALUE);
    {
        unsigned seen = 0, count = 0;
        do {
            if (!strcmp(a.cFileName, "Map.DAT") && a.nFileSizeLow == 3) seen |= 1;
            if (!strcmp(a.cFileName, "New.DAT") && a.nFileSizeLow == 7) seen |= 2;
            ++count;
        } while (FindNextFileA(find, &a));
        REQUIRE(GetLastError() == ERROR_NO_MORE_FILES && seen == 3 && count == 2);
    }
    REQUIRE(FindClose(find));
    find = INVALID_HANDLE_VALUE;
    // File contents can change without changing the parent directory mtime.
    {
        HANDLE file = CreateFileA(asset, GENERIC_WRITE, 0, NULL, TRUNCATE_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        REQUIRE(file != INVALID_HANDLE_VALUE && CloseHandle(file));
    }
    REQUIRE(one(asset, "Map.DAT", 0));
    REQUIRE(one(lower, "Map.DAT", 0));
    REQUIRE(DeleteFileA(asset));
    own_asset = FALSE;
    REQUIRE(missing(lower, ERROR_FILE_NOT_FOUND));
    result = 0;
done:
    if (find != INVALID_HANDLE_VALUE && !FindClose(find)) result = 1;
    if (changed && !SetCurrentDirectoryA(old)) result = 1;
    if (own_asset && !DeleteFileA(asset)) result = 1;
    if (own_other && !DeleteFileA(other)) result = 1;
    if (own_dir && !RemoveDirectoryA(dir)) result = 1;
    printf("FS17 bits=%u %s\n", (unsigned)(8 * sizeof(void *)), result ? "FAIL" : "OK");
    return result;
}
