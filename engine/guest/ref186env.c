// Isolated process-local changes. Each test uses only synthetic variables and paths.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <wchar.h>
#include <string.h>

static void emit(const char *id, DWORD value) {
    printf("CASE env186.%s %lu\n",id,value);
}
static void check(const char *id, const WCHAR *want) {
    WCHAR actual[1024];
    DWORD n=GetTempPathW(1024,actual);
    emit(id,n && n<1024 && !_wcsicmp(actual,want) && n==wcslen(actual));
}
static DWORD launch(const WCHAR *dir) {
    WCHAR exe[1024], cmd[1100];
    DWORD n=GetModuleFileNameW(NULL,exe,1024);
    if (!n || n>=1024) return 999;
    swprintf_s(cmd,1100,L"\"%ls\" child",exe);
    STARTUPINFOW si={sizeof(si)};
    PROCESS_INFORMATION pi={0};
    if (!CreateProcessW(exe,cmd,NULL,NULL,FALSE,0,NULL,dir,&si,&pi)) return GetLastError();
    DWORD code=998;
    if (WaitForSingleObject(pi.hProcess,10000)==WAIT_OBJECT_0)
        GetExitCodeProcess(pi.hProcess,&code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return code;
}
int main(int argc,char **argv) {
    WCHAR temp[1024],cwd[1024],buf[1024];
    DWORD n=GetCurrentDirectoryW(1024,cwd);
    if (!n || n>=1024) return 2;
    if (argc==2 && !strcmp(argv[1],"child")) {
        DWORD got=GetEnvironmentVariableW(L"Vigil186Expected",buf,1024);
        return got && got<1024 && !_wcsicmp(buf,cwd) ? 0 : 101;
    }
    if (!SetEnvironmentVariableW(L"Vigil186Expected",cwd)) return 3;
    emit("childInherit",launch(NULL));
    emit("childExplicit",launch(cwd));
    emit("childInvalid",launch(L"C:\\Vigil186-missing-18D9A7C1\\absent"));
    SetEnvironmentVariableW(L"USERPROFILE",L"C:\\Vigil 186\\Profile");
    SetEnvironmentVariableW(L"TEMP",L"C:\\Vigil 186\\Temp");
    SetEnvironmentVariableW(L"TMP",L"C:/Vigil 186/tmp/../first");
    check("priority",L"C:\\Vigil 186\\first\\");
    SetEnvironmentVariableW(L"TMP",L".\\tmp\\..\\here");
    if (!GetFullPathNameW(L"here\\",1024,buf,NULL)) return 4;
    check("relative",buf);
    SetEnvironmentVariableW(L"TMP",NULL);
    check("temp",L"C:\\Vigil 186\\Temp\\");
    SetEnvironmentVariableW(L"TEMP",NULL);
    check("profile",L"C:\\Vigil 186\\Profile\\");
    SetEnvironmentVariableW(L"USERPROFILE",NULL);
    if (!GetWindowsDirectoryW(buf,1023)) return 5;
    wcscat_s(buf,1024,L"\\");
    check("windows",buf);
    SetEnvironmentVariableW(L"TMP",L"C:\\Vigil186\\\u6e38\u620f\\");
    check("unicode",L"C:\\Vigil186\\\u6e38\u620f\\");
    emit("size",GetTempPathW(0,NULL));
    emit("short",GetTempPathW(2,temp));
    return 0;
}
