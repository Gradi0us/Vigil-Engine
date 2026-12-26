#include <windows.h>
#include <avrt.h>
#include <stdio.h>
WINUSERAPI BOOL WINAPI EndTask(HWND,BOOL,BOOL);
#define CHECK(e) do { if (!(e)) { printf("ring line %d\n",__LINE__); return 1; } } while (0)
typedef struct { UINT kind; HANDLE value; } FileRef;
typedef struct { UINT kind; union { void *address; UINT registered[2]; } value; } BufferRef;
typedef struct { UINT_PTR id; HRESULT hr; ULONG_PTR bytes; } Completion;
typedef HRESULT (WINAPI *CreateFn)(UINT,UINT64,UINT,UINT,HANDLE*);
typedef HRESULT (WINAPI *ReadFn)(HANDLE,FileRef,BufferRef,UINT,UINT64,UINT_PTR,UINT);
typedef HRESULT (WINAPI *SubmitFn)(HANDLE,UINT,UINT,UINT*);
typedef HRESULT (WINAPI *PopFn)(HANDLE,Completion*);
typedef HRESULT (WINAPI *CloseFn)(HANDLE);
#define FIND(t,n) (t)(void*)GetProcAddress(lib,#n)
int main(void) {
    HMODULE lib=GetModuleHandleA("kernel32.dll");
    CreateFn create=FIND(CreateFn,CreateIoRing);
    ReadFn readfn=FIND(ReadFn,BuildIoRingReadFile);
    SubmitFn submit=FIND(SubmitFn,SubmitIoRing);
    PopFn pop=FIND(PopFn,PopIoRingCompletion);
    CloseFn closefn=FIND(CloseFn,CloseIoRing);
    HANDLE ring,group;
    GUID id={0};
    LARGE_INTEGER period={0};
    period.QuadPart=100000;
    CHECK(AvRtCreateThreadOrderingGroup(&group,&period,&id,NULL));
    CHECK(AvRtWaitOnThreadOrderingGroup(group));
    CHECK(AvRtDeleteThreadOrderingGroup(group));
    CHECK(create && readfn && submit && pop && closefn);
    CHECK(!create(1,0,4,8,&ring));
    char path[MAX_PATH],buf[2]={0};
    CHECK(GetModuleFileNameA(NULL,path,sizeof path));
    HANDLE file=CreateFileA(path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,FILE_FLAG_OVERLAPPED,NULL);
    CHECK(file!=INVALID_HANDLE_VALUE);
    FileRef f={0,file};
    BufferRef b={0,{buf}};
    Completion out;
    UINT count=0;
    CHECK(pop(ring,&out)==S_FALSE);
    CHECK(!readfn(ring,f,b,2,0,42,0));
    CHECK(!submit(ring,1,5000,&count) && count==1);
    CHECK(!pop(ring,&out) && out.id==42 && !out.hr && out.bytes==2);
    CHECK(buf[0]=='M' && buf[1]=='Z');
    CHECK(pop(ring,&out)==S_FALSE);
    CHECK(!closefn(ring));
    CloseHandle(file);
    CHECK(!EndTask(NULL,FALSE,FALSE));
    return 0;
}
