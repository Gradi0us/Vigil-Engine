// Chỉ chạy trong engine với VIGIL_ROOT riêng.
#define _WIN32_WINNT 0x0601
#include <windows.h>
#include <stdio.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "R18 %d %s (%lu)\n", __LINE__, #x, GetLastError()); return 1; } } while (0)
#ifdef PROBE32
int main(void) {
    HMODULE kernel = GetModuleHandleA("kernel32.dll");
    CHECK(kernel);
    for (int i = 0; i < 2; i++) {
        CHECK(!GetProcAddress(kernel,"VigilAbsentR18"));
        CHECK(GetLastError() == ERROR_PROC_NOT_FOUND);
    }
    return 0;
}
#else
static const char key[] = "Software\\VigilR18";
static const char src[] = "C:\\r18-source.bin", dst[] = "C:\\r18-dest.bin";
static int file_byte(const char *path, char expected, int write_it) {
    HANDLE f = CreateFileA(path, write_it ? GENERIC_WRITE : GENERIC_READ, FILE_SHARE_READ, NULL,
                           write_it ? CREATE_ALWAYS : OPEN_EXISTING, 0, NULL);
    CHECK(f != INVALID_HANDLE_VALUE);
    char b = 0;
    DWORD n = 0;
    if (write_it) CHECK(WriteFile(f,&expected,1,&n,NULL) && FlushFileBuffers(f));
    else CHECK(ReadFile(f,&b,1,&n,NULL) && b == expected && GetFileSize(f,NULL) == 1);
    CHECK(n == 1 && CloseHandle(f));
    return 0;
}
int main(int argc, char **argv) {
    CHECK(argc == 2);
    HKEY h = NULL;
    DWORD v = 42, n = sizeof v;
    if (!strcmp(argv[1],"seed")) {
        CHECK(!file_byte(src,'A',1) && !file_byte(dst,'B',1));
        CHECK(!RegCreateKeyA(HKEY_CURRENT_USER,key,&h));
        CHECK(!RegSetValueExA(h,"value",0,REG_DWORD,(BYTE *)&v,n));
        CHECK(!RegFlushKey(h) && !RegCloseKey(h));
        HANDLE locked = CreateFileA(dst,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,0,NULL);
        CHECK(locked != INVALID_HANDLE_VALUE);
        CHECK(!CopyFileA(src,dst,FALSE) && GetLastError() == ERROR_SHARING_VIOLATION);
        CHECK(CloseHandle(locked));
        locked = CreateFileA(src,GENERIC_WRITE,0,NULL,OPEN_EXISTING,0,NULL);
        CHECK(locked != INVALID_HANDLE_VALUE);
        CHECK(!CopyFileA(src,dst,FALSE) && GetLastError() == ERROR_SHARING_VIOLATION);
        CHECK(CloseHandle(locked));
        CHECK(!RegOpenKeyExA(HKEY_CURRENT_USER,key,0,KEY_READ,&h));
        CHECK(RegSetKeyValueA(h,NULL,"value",REG_DWORD,&v,n) == ERROR_ACCESS_DENIED);
        CHECK(RegDeleteKeyValueA(h,NULL,"value") == ERROR_ACCESS_DENIED);
        CHECK(!RegCloseKey(h));
        CHECK(RegFlushKey((HKEY)(ULONG_PTR)0x1234) == ERROR_INVALID_HANDLE);
        return 0;
    }
    CHECK(!RegOpenKeyExA(HKEY_CURRENT_USER,key,0,KEY_ALL_ACCESS,&h));
    if (!strcmp(argv[1],"unplug")) {
        v = 99;
        CHECK(RegSetValueExA(h,"value",0,REG_DWORD,(BYTE *)&v,n) == ERROR_DEVICE_NOT_CONNECTED);
        CHECK(RegDeleteValueA(h,"value") == ERROR_DEVICE_NOT_CONNECTED);
        CHECK(RegDeleteTreeA(h,NULL) == ERROR_DEVICE_NOT_CONNECTED);
        CHECK(RegFlushKey(h) == ERROR_DEVICE_NOT_CONNECTED);
        CHECK(!CopyFileA(src,dst,FALSE) && GetLastError() == ERROR_DEVICE_NOT_CONNECTED);
    } else if (!strcmp(argv[1],"ro")) {
        CHECK(RegSetValueExA(h,"value",0,REG_DWORD,(BYTE *)&v,n) == ERROR_WRITE_PROTECT);
        CHECK(RegDeleteValueA(h,"value") == ERROR_WRITE_PROTECT);
        CHECK(!CopyFileA(src,dst,FALSE) && GetLastError() == ERROR_WRITE_PROTECT);
    } else {
        CHECK(!strcmp(argv[1],"verify"));
        CHECK(!CopyFileA(src,dst,TRUE) && GetLastError() == ERROR_FILE_EXISTS);
    }
    v = 0;
    CHECK(!RegQueryValueExA(h,"value",NULL,NULL,(BYTE *)&v,&n) && v == 42);
    CHECK(!RegCloseKey(h));
    CHECK(!file_byte(src,'A',0) && !file_byte(dst,'B',0));
    if (!strcmp(argv[1],"verify")) {
        CHECK(CopyFileA(src,dst,FALSE));
        CHECK(!file_byte(dst,'A',0));
    }
    return 0;
}
#endif
