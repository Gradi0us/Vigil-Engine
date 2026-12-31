// Scratch-only LocalLow file sharing probe. Build with -lshell32 -lole32.
#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0601
#include <windows.h>
#include <shlobj.h>
#include <stdio.h>
#include <wchar.h>
#include <string.h>
static int errors;
#define CHECK(c) do { if (!(c)) { ++errors; printf("FAIL line %d err %lu\n",__LINE__,GetLastError()); } } while(0)
static void close_valid(HANDLE h) { if(h!=INVALID_HANDLE_VALUE) CHECK(CloseHandle(h)); }
int main(void) {
    wchar_t *low=NULL, dir[MAX_PATH], path[MAX_PATH];
    const GUID low_id={0xa520a1a4,0x1780,0x4ff6,{0xbd,0x18,0x16,0x73,0x43,0xc5,0xaf,0x16}};
    HRESULT hr=SHGetKnownFolderPath(&low_id,KF_FLAG_CREATE,NULL,&low);
    printf("known hr=%08lx found=%d\n",(unsigned long)hr,low && low[0]);
    if(FAILED(hr)|| !low || !low[0] || wcslen(low)>MAX_PATH-65) return 2;
    swprintf(dir,MAX_PATH,L"%ls\\VigilFileQA-%lu-%lu",low,GetCurrentProcessId(),GetTickCount());
    CoTaskMemFree(low);
    if(!CreateDirectoryW(dir,NULL)) {printf("mkdir error=%lu\n",GetLastError());return 3;}
    swprintf(path,MAX_PATH,L"%ls\\OuTPut_LoG.TxT",dir);
    // A failed open must not create the log. Count one missing file separately.
    HANDLE missing=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,NULL);
    CHECK(missing==INVALID_HANDLE_VALUE && GetLastError()==ERROR_FILE_NOT_FOUND);
    close_valid(missing);
    for(int i=0;i<5;i++){
        DWORD n=0; char data[8]={0};
        if(i>0){
            HANDLE w=CreateFileW(path,GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,NULL,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,NULL);
            CHECK(w!=INVALID_HANDLE_VALUE);
            CHECK(WriteFile(w,"old",3,&n,NULL) && n==3);close_valid(w);
        }
        HANDLE r=INVALID_HANDLE_VALUE;
        if(i>=2){
            DWORD mask=i==2?FILE_SHARE_READ:FILE_SHARE_READ|FILE_SHARE_WRITE;
            r=CreateFileW(path,GENERIC_READ,mask,NULL,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,NULL);
            CHECK(r!=INVALID_HANDLE_VALUE);
        }
        SetLastError(12345);
        HANDLE out=CreateFileW(path,GENERIC_WRITE,i==4?0:FILE_SHARE_READ,NULL,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,NULL);
        DWORD err=GetLastError();
        int blocked=i==2||i==4;
        printf("case=%d ok=%d error=%lu ",i,out!=INVALID_HANDLE_VALUE,err);
        CHECK((out==INVALID_HANDLE_VALUE)==blocked);
        CHECK(err==(blocked?ERROR_SHARING_VIOLATION:(i?ERROR_ALREADY_EXISTS:0)));
        if(out!=INVALID_HANDLE_VALUE){
            CHECK(GetFileSize(out,NULL)==0);
            CHECK(WriteFile(out,"Q",1,&n,NULL)&&n==1);
        }
        close_valid(out);close_valid(r);
        HANDLE check=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE,NULL,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,NULL);
        CHECK(check!=INVALID_HANDLE_VALUE);
        CHECK(ReadFile(check,data,sizeof(data),&n,NULL));
        printf("size=%lu\n",n);
        CHECK(n==(blocked?3u:1u)&&!memcmp(data,blocked?"old":"Q",blocked?3u:1u));
        close_valid(check);
    }
    CHECK(DeleteFileW(path));CHECK(RemoveDirectoryW(dir));
    printf("QA logopen bits=%u errors=%d\n",(unsigned)(sizeof(void*)*8),errors);
    return errors!=0;
}
