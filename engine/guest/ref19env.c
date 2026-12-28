#include <stdlib.h>
// Build x64 with cl /W4 /O2 /MT ref19env.c. Compare stdout across runtimes.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#pragma comment(lib, "advapi32.lib")

static void emit(const char *group, const char *op, unsigned index, DWORD value) {
    printf("CASE %s.%s_%u %lu\n", group, op, index, value);
}

static DWORD status(BOOL ok) {
    return ok ? ERROR_SUCCESS : GetLastError();
}

static int files(void) {
    static const DWORD sizes[] = {0,1,7,255,512,4095,4096,4097,16384,65537};
    static BYTE src[65538], dst[65538];
    WCHAR dir[MAX_PATH], path[MAX_PATH];
    DWORD n = GetTempPathW(MAX_PATH,dir);
    if (!n || n >= MAX_PATH-14 || !GetTempFileNameW(dir,L"v19",0,path)) return 2;
    for (DWORD j=0;j<sizeof src;j++) src[j]=(BYTE)(37*j+11);
    for (unsigned i=0;i<_countof(sizes);i++) {
        DWORD size=sizes[i], bytes=0;
        LARGE_INTEGER pos, length;
        HANDLE h=CreateFileW(path,GENERIC_READ|GENERIC_WRITE,0,NULL,TRUNCATE_EXISTING,
                             FILE_ATTRIBUTE_NORMAL,NULL);
        if (h==INVALID_HANDLE_VALUE) { DeleteFileW(path); return 3; }
        HANDLE other=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,0,NULL);
        emit("file","exclusive",i,status(other!=INVALID_HANDLE_VALUE));
        if (other!=INVALID_HANDLE_VALUE) CloseHandle(other);
        emit("file","write",i,WriteFile(h,src,size,&bytes,NULL) ? bytes : MAXDWORD);
        emit("file","size",i,GetFileSizeEx(h,&length) && length.QuadPart==size);
        pos.QuadPart=0;
        emit("file","cursor",i,SetFilePointerEx(h,pos,&length,FILE_CURRENT) && length.QuadPart==size);
        emit("file","eof",i,ReadFile(h,dst,1,&bytes,NULL) ? bytes : MAXDWORD);
        pos.QuadPart=-(LONGLONG)size-1;
        emit("file","negative",i,status(SetFilePointerEx(h,pos,NULL,FILE_END)));
        pos.QuadPart=-(LONGLONG)size;
        emit("file","rewind",i,status(SetFilePointerEx(h,pos,NULL,FILE_END)));
        memset(dst,0xa5,sizeof dst);
        emit("file","overread",i,ReadFile(h,dst,size+1,&bytes,NULL) ? bytes : MAXDWORD);
        emit("file","content",i,!memcmp(src,dst,size) && dst[size]==0xa5);
        pos.QuadPart=size/2;
        emit("file","truncate",i,SetFilePointerEx(h,pos,NULL,FILE_BEGIN) && SetEndOfFile(h) &&
             GetFileSizeEx(h,&length) && length.QuadPart==pos.QuadPart);
        CloseHandle(h);
    }
    return DeleteFileW(path) ? 0 : 4;
}

static int registry(void) {
    static const WCHAR sz[]=L"probe", multi[]=L"one\0two\0", expand[]=L"%TEMP%";
    static const BYTE raw[257]={0xff,0,3,5,0x80,23,0,0x56};
    static const struct { DWORD type, n; const void *data; } cases[]={
        {REG_DWORD,4,raw}, {REG_QWORD,8,raw}, {REG_BINARY,1,raw},
        {REG_BINARY,257,raw}, {REG_SZ,sizeof sz,sz}, {REG_MULTI_SZ,sizeof multi,multi},
        {REG_EXPAND_SZ,sizeof expand,expand}, {REG_NONE,3,raw},
        {REG_DWORD_BIG_ENDIAN,4,raw}, {REG_SZ,sizeof(WCHAR),L""}
    };
    WCHAR path[100];
    HKEY key=NULL;
    DWORD disposition=0;
    swprintf_s(path,_countof(path),L"Software\\VigilRef19_%lu_%lu",GetCurrentProcessId(),GetTickCount());
    if (RegCreateKeyExW(HKEY_CURRENT_USER,path,0,NULL,REG_OPTION_VOLATILE,KEY_READ|KEY_WRITE,
                        NULL,&key,&disposition)!=ERROR_SUCCESS) return 5;
    if (disposition!=REG_CREATED_NEW_KEY) { RegCloseKey(key); return 6; }
    for (unsigned i=0;i<_countof(cases);i++) {
        BYTE buf[258]={0};
        DWORD type=0, n=0, size=cases[i].n;
        emit("registry","set",i,RegSetValueExW(key,L"Value",0,cases[i].type,cases[i].data,size));
        emit("registry","size",i,!RegQueryValueExW(key,L"value",NULL,&type,NULL,&n) &&
             n==size && type==cases[i].type);
        n=size-1;
        emit("registry","short",i,RegQueryValueExW(key,L"Value",NULL,NULL,buf,&n));
        n=size;
        emit("registry","exact",i,!RegQueryValueExW(key,L"VALUE",NULL,&type,buf,&n) &&
             n==size && type==cases[i].type && !memcmp(buf,cases[i].data,size));
        emit("registry","delete",i,RegDeleteValueW(key,L"value"));
        emit("registry","absent",i,RegQueryValueExW(key,L"Value",NULL,NULL,NULL,&n));
    }
    RegCloseKey(key);
    return RegDeleteKeyW(HKEY_CURRENT_USER,path)==ERROR_SUCCESS ? 0 : 7;
}

static void libraries(void) {
    static const struct { const WCHAR *dll; const char *a,*b; } modules[]={
        {L"kernel32.dll","GetProcessHeap","GetEnvironmentStringsW"},
        {L"ntdll.dll","NtQueryInformationThread","RtlGetVersion"},
        {L"user32.dll","CreateWindowExW","PeekMessageW"},
        {L"advapi32.dll","OpenSCManagerW","QueryServiceStatusEx"},
        {L"shell32.dll","ShellExecuteW","SHGetFolderPathW"},
        {L"ole32.dll","CoInitializeEx","CoCreateInstance"},
        {L"oleaut32.dll","SysAllocString","SysFreeString"},
        {L"gdi32.dll","CreateCompatibleDC","DeleteDC"},
        {L"ws2_32.dll","WSAStartup","getaddrinfo"},
        {L"winhttp.dll","WinHttpOpen","WinHttpConnect"},
        {L"bcrypt.dll","BCryptOpenAlgorithmProvider","BCryptGenRandom"},
        {L"version.dll","GetFileVersionInfoW","VerQueryValueW"},
        {L"winmm.dll","timeGetTime","timeBeginPeriod"},
        {L"setupapi.dll","SetupDiGetClassDevsW","SetupDiEnumDeviceInterfaces"},
        {L"d3d11.dll","D3D11CreateDevice","D3D11CreateDeviceAndSwapChain"},
        {L"dxgi.dll","CreateDXGIFactory","CreateDXGIFactory1"}
    };
    for (unsigned i=0;i<_countof(modules);i++) {
        HMODULE m=LoadLibraryExW(modules[i].dll,NULL,LOAD_LIBRARY_SEARCH_SYSTEM32);
        emit("dll","load",i,status(m!=NULL));
        emit("dll","lookup_a",i,m && GetProcAddress(m,modules[i].a)!=NULL);
        emit("dll","lookup_b",i,m && GetProcAddress(m,modules[i].b)!=NULL);
        emit("dll","missing",i,m ? status(GetProcAddress(m,"VigilAbsent19")!=NULL) : MAXDWORD);
        BOOL visible=m && GetModuleHandleW(modules[i].dll)==m;
        BOOL released=m && FreeLibrary(m);
        emit("dll","release",i,visible && released);
    }
}

int main(void) {
    int rc=files();
    if (!rc) rc=registry();
    if (!rc) libraries();
    return rc;
}
