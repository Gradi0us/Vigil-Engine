// Windows x64 reference and R18.2 guest. One round trip = two transfers.
// cl /O2 /MT ipc182.c
#include <windows.h>
#include <stdio.h>
#define CHECK(x) do { if (!(x)) { printf("FAIL line=%d err=%lu\n",__LINE__,GetLastError()); return 1; } } while(0)
enum { ROUNDS = 5000 };
int main(int argc, char **argv) {
    if (argc == 2) {
        HANDLE stop = OpenEventA(SYNCHRONIZE, FALSE, argv[1]);
        CHECK(stop);
        DWORD result = WaitForSingleObject(stop, 120000);
        CHECK(CloseHandle(stop));
        CHECK(result == WAIT_OBJECT_0);
        return 0;
    }
    char file[MAX_PATH], name[80], cmd[2 * MAX_PATH];
    DWORD len = GetModuleFileNameA(NULL, file, MAX_PATH);
    CHECK(len && len < MAX_PATH);
    snprintf(name,sizeof name,"Local\\VigilIpc182_%lu",GetCurrentProcessId());
    HANDLE stop = CreateEventA(NULL,TRUE,FALSE,name);
    CHECK(stop && GetLastError() != ERROR_ALREADY_EXISTS);
    snprintf(cmd,sizeof cmd,"\"%s\" %s",file,name);
    STARTUPINFOA si = {sizeof si};
    PROCESS_INFORMATION pi = {0};
    CHECK(CreateProcessA(file,cmd,NULL,NULL,FALSE,0,NULL,NULL,&si,&pi));
    CHECK(CloseHandle(pi.hThread));
    HANDLE here = GetCurrentProcess();
    HANDLE mapping = CreateFileMappingA(INVALID_HANDLE_VALUE,NULL,PAGE_READWRITE,0,4096,NULL);
    CHECK(mapping);
    volatile DWORD *view = MapViewOfFile(mapping,FILE_MAP_ALL_ACCESS,0,0,4096);
    CHECK(view);
    for (DWORD i=0; i<ROUNDS; ++i) {
        HANDLE remote = NULL, copy = NULL;
        *view = i;
        CHECK(DuplicateHandle(here,mapping,pi.hProcess,&remote,0,FALSE,DUPLICATE_SAME_ACCESS));
        CHECK(DuplicateHandle(pi.hProcess,remote,here,&copy,0,FALSE,DUPLICATE_SAME_ACCESS|DUPLICATE_CLOSE_SOURCE));
        volatile DWORD *other = MapViewOfFile(copy,FILE_MAP_ALL_ACCESS,0,0,4096);
        CHECK(other && *other == i);
        *other = ~i;
        CHECK(*view == ~i);
        CHECK(UnmapViewOfFile((const void *)other));
        CHECK(CloseHandle(copy));
    }
    // Restrict the outgoing handle, then pull it back with SAME_ACCESS.
    // Neither transport direction may silently restore write access.
    HANDLE owner = NULL, restricted = NULL, readOnly = NULL;
    CHECK(DuplicateHandle(here,here,here,&owner,PROCESS_DUP_HANDLE,FALSE,0));
    CHECK(DuplicateHandle(owner,mapping,pi.hProcess,&restricted,FILE_MAP_READ,FALSE,0));
    CHECK(DuplicateHandle(pi.hProcess,restricted,here,&readOnly,0,FALSE,DUPLICATE_SAME_ACCESS|DUPLICATE_CLOSE_SOURCE));
    CHECK(!MapViewOfFile(readOnly,FILE_MAP_WRITE,0,0,4096) && GetLastError()==ERROR_ACCESS_DENIED);
    const volatile DWORD *readView = MapViewOfFile(readOnly,FILE_MAP_READ,0,0,4096);
    CHECK(readView && *readView == *view);
    CHECK(UnmapViewOfFile((const void *)readView));
    CHECK(CloseHandle(readOnly));
    CHECK(CloseHandle(owner));
    HANDLE denied = NULL;
    CHECK(DuplicateHandle(here,here,here,&owner,PROCESS_QUERY_INFORMATION,FALSE,0));
    CHECK(!DuplicateHandle(owner,mapping,pi.hProcess,&denied,0,FALSE,DUPLICATE_SAME_ACCESS));
    CHECK(!DuplicateHandle(here,mapping,owner,&denied,0,FALSE,DUPLICATE_SAME_ACCESS));
    CHECK(CloseHandle(owner));
    CHECK(SetEvent(stop));
    CHECK(WaitForSingleObject(pi.hProcess,10000)==WAIT_OBJECT_0);
    DWORD code;
    CHECK(GetExitCodeProcess(pi.hProcess,&code) && !code);
    HANDLE stale = NULL;
    CHECK(!DuplicateHandle(here,mapping,pi.hProcess,&stale,0,FALSE,DUPLICATE_SAME_ACCESS));
    CHECK(UnmapViewOfFile((const void *)view));
    CHECK(CloseHandle(mapping));
    CHECK(CloseHandle(pi.hProcess));
    CHECK(CloseHandle(stop));
    printf("PASS transfers=%d shared_views=%d stale_target_rejected=1 reduced_rights=1 process_rights=1\n",ROUNDS*2,ROUNDS);
    return 0;
}
