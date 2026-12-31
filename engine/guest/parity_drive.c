// Test only in two fresh Vigil roots. The harness supplies mode and marker.
// Refuse to run on a normal Windows profile.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>
#pragma comment(lib, "advapi32.lib")
#define CHECK(expr) do {if (!(expr)) {printf("DRIVE FAIL line=%d last=%lu\n", __LINE__, GetLastError()); return 1;}} while (0)
int main(int argc, char **argv) {
    const char *path = "C:\\Users\\vigil\\Saved Games\\vigil-slot-probe.dat";
    const char *key = "Software\\VigilSlotProbe";
    DWORD size = sizeof(DWORD), n = 0, type = 0, reg = 0, file = 0, disp = 0;
    DWORD marker;
    char home[256], guard[64];
    HKEY hk;
    HANDLE h;
    if (argc != 3 || strlen(argv[2]) != 1 || !strchr("AB",argv[2][0])) return 2;
    if (!GetEnvironmentVariableA("VIGIL_TEST_DRIVE", guard, sizeof guard) || strcmp(guard, "fresh-root")) return 2;
    CHECK(GetEnvironmentVariableA("USERPROFILE",home,sizeof home) && !_stricmp(home,"C:\\Users\\vigil"));
    marker = 61000u + (unsigned char)argv[2][0];
    if (!strcmp(argv[1], "write")) {
        CHECK(GetFileAttributesA(path) == INVALID_FILE_ATTRIBUTES);
        CHECK(RegCreateKeyExA(HKEY_CURRENT_USER,key,0,NULL,0,KEY_READ|KEY_WRITE,NULL,&hk,&disp)==0);
        CHECK(disp==REG_CREATED_NEW_KEY);
        CHECK(RegSetValueExA(hk,"slot",0,REG_DWORD,(BYTE *)&marker,sizeof marker)==0);
        CHECK(RegCloseKey(hk)==0);
        h=CreateFileA(path,GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
        CHECK(h!=INVALID_HANDLE_VALUE);
        CHECK(WriteFile(h,&marker,sizeof marker,&n,NULL) && n==sizeof marker);
        CHECK(CloseHandle(h));
    } else if (strcmp(argv[1],"read")) return 2;
    CHECK(RegOpenKeyExA(HKEY_CURRENT_USER,key,0,KEY_QUERY_VALUE,&hk)==0);
    CHECK(RegQueryValueExA(hk,"slot",NULL,&type,(BYTE *)&reg,&size)==0);
    CHECK(type==REG_DWORD && size==sizeof(DWORD) && reg==marker);
    CHECK(RegCloseKey(hk)==0);
    h=CreateFileA(path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,0,NULL);
    CHECK(h!=INVALID_HANDLE_VALUE);
    CHECK(ReadFile(h,&file,sizeof file,&n,NULL) && n==sizeof marker && file==marker);
    CHECK(CloseHandle(h));
    printf("DRIVE %s %s bits=%u registry=%lu file=%lu OK\n",argv[1],argv[2],(unsigned)(8*sizeof(void *)),reg,file);
    return 0;
}
