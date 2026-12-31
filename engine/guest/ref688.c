// Read-only lookup, changes search path only inside the test process.
#define _WIN32_WINNT 0x0602
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>
int main(void) {
    const wchar_t *dirs[]={NULL,L"",L"C:\\Vigil QA\\bin",L"C:\\Windows"};
    for (unsigned i=0;i<4;i++) {
        wchar_t w[128]={0};
        char a[128]={0};
        if(!SetDllDirectoryW(dirs[i]))return 1;
        DWORD n=GetDllDirectoryW(128,w), m=GetDllDirectoryA(128,a);
        if(wcscmp(w,dirs[i]?dirs[i]:L"")){printf("FAIL688 n=%lu m=%lu dir=%ls\n",n,m,w);return 2;}
        DWORD rw=GetDllDirectoryW(0,NULL),ra=GetDllDirectoryA(0,NULL);
        printf("QA688 case=%u len=%lu alen=%lu w=%lu a=%lu text=%s\n",i,n,m,rw,ra,a);
    }
    for(unsigned cap=1;cap<=13;cap++) {
        char buf[32]={0};
        DWORD n=GetDllDirectoryA(cap,buf);
        printf("QA688 cap=%u n=%lu len=%u\n",cap,n,(unsigned)strlen(buf));
    }
    char path[64]={0};
    if(!SetDllDirectoryA("C:\\nap\\phu"))return 8;
    DWORD length=GetDllDirectoryA(sizeof(path),path);
    printf("QA688 ansi=%lu len=%u\n",length,(unsigned)strlen(path));
    if(!SetDllDirectoryW(NULL))return 3;
    DLL_DIRECTORY_COOKIE bad=AddDllDirectory(L"relative");
    DWORD e=GetLastError();
    if(bad || e!=ERROR_INVALID_PARAMETER)return 4;
    wchar_t dir[MAX_PATH];
    if(!GetSystemDirectoryW(dir,MAX_PATH))return 5;
    DLL_DIRECTORY_COOKIE good=AddDllDirectory(dir);
    if(!good||!RemoveDllDirectory(good))return 6;
    HMODULE h=LoadLibraryExW(L"version.dll",NULL,LOAD_LIBRARY_SEARCH_SYSTEM32);
    if(!h||!GetProcAddress(h,"GetFileVersionInfoW"))return 7;
    FreeLibrary(h);
    puts("QA688 relative=87 system=1 version=1");
    return 0;
}
