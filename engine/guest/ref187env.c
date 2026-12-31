// x64 /MT. Process-local synthetic environment, lexical paths and system DLLs only.
#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0602
#include <windows.h>
#include <stdio.h>
#include <wchar.h>

static unsigned emitted;
static void row(const char *group,unsigned i,const char *test,DWORD value) {
    printf("CASE %s.%u.%s %lu\n",group,i,test,value);
    emitted++;
}

static int environment(void) {
    static const WCHAR *values[]={
        L"x",L"space separated",L"key=value",L"Vi\u1ec7t Nam",
        L"\u6e38\u620f",L"C:\\Program Files\\Vigil\\",L"a;b,c:d"
    };
    const WCHAR *name=L"VigilRef187_1E8A";
    for (unsigned i=0;i<ARRAYSIZE(values);i++) {
        WCHAR buf[128]={0},expected[128];
        const WCHAR *v=values[i];
        DWORD n=(DWORD)wcslen(v);
        if (!SetEnvironmentVariableW(name,v)) return 2;
        row("env187",i,"required",GetEnvironmentVariableW(name,NULL,0));
        row("env187",i,"short",GetEnvironmentVariableW(name,buf,n));
        row("env187",i,"exact",GetEnvironmentVariableW(name,buf,n+1)==n && !wcscmp(buf,v));
        row("env187",i,"case",GetEnvironmentVariableW(L"vigilref187_1e8a",buf,128));
        swprintf_s(expected,128,L"[%ls]",v);
        row("env187",i,"expandSize",ExpandEnvironmentStringsW(L"[%VigilRef187_1E8A%]",NULL,0));
        row("env187",i,"expand",ExpandEnvironmentStringsW(L"[%VigilRef187_1E8A%]",buf,128)==n+3 && !wcscmp(buf,expected));
    }
    return SetEnvironmentVariableW(name,NULL)?0:3;
}

static void paths(void) {
    static const struct {const WCHAR *raw,*out;} cases[]={
        {L"C:/dir/a.bin",L"C:\\dir\\a.bin"},
        {L"C:\\one\\.\\two.bin",L"C:\\one\\two.bin"},
        {L"C:\\one\\..\\two.bin",L"C:\\two.bin"},
        {L"C:\\..\\root.bin",L"C:\\root.bin"},
        {L"C:\\My Folder\\a b.dat",L"C:\\My Folder\\a b.dat"},
        {L"C:\\Data\\\u6e38\u620f.dll",L"C:\\Data\\\u6e38\u620f.dll"},
        {L"C:\\a\\\\b\\c.dat",L"C:\\a\\b\\c.dat"}
    };
    for (unsigned i=0;i<ARRAYSIZE(cases);i++) {
        WCHAR buf[128]={0},*leaf=NULL;
        DWORD n=GetFullPathNameW(cases[i].raw,128,buf,&leaf);
        row("path187",i,"length",n);
        row("path187",i,"canonical",n && n<128 && !wcscmp(buf,cases[i].out));
        row("path187",i,"leaf",n && n<128 && leaf && !wcscmp(leaf,wcsrchr(cases[i].out,L'\\')+1));
        row("path187",i,"short",GetFullPathNameW(cases[i].raw,2,buf,NULL));
    }
}

static void dlls(void) {
    static const struct {const WCHAR *dll; const char *proc;} cases[]={
        {L"KERNEL32.dll","GetTempPathW"},{L"USER32.dll","GetClientRect"},
        {L"ADVAPI32.dll","OpenServiceW"},{L"GDI32.dll","CreateCompatibleBitmap"},
        {L"OLE32.dll","CoInitializeEx"},{L"SHELL32.dll","SHGetFolderPathW"},
        {L"WS2_32.dll","WSAGetLastError"},{L"WINMM.dll","timeBeginPeriod"},
        {L"VERSION.dll","GetFileVersionInfoW"},{L"CRYPT32.dll","CryptQueryObject"}
    };
    for (unsigned i=0;i<ARRAYSIZE(cases);i++) {
        const WCHAR *name=cases[i].dll;
        HMODULE m=LoadLibraryExW(name,NULL,LOAD_LIBRARY_SEARCH_SYSTEM32);
        HMODULE peek=NULL,held=NULL;
        row("dll187",i,"system32",m!=NULL);
        row("dll187",i,"peek",m && GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,name,&peek) && peek==m);
        row("dll187",i,"acquire",m && GetModuleHandleExW(0,name,&held) && held==m);
        FARPROC p=m?GetProcAddress(m,cases[i].proc):NULL;
        row("dll187",i,"symbol",p!=NULL);
        BOOL released=m && FreeLibrary(m);
        row("dll187",i,"retained",released && held && p && GetProcAddress(held,cases[i].proc)==p);
        row("dll187",i,"release",held && FreeLibrary(held));
    }
}

int main(void) {
    int rc=environment();
    if (rc) return rc;
    paths();
    dlls();
    return emitted==130?0:4;
}
