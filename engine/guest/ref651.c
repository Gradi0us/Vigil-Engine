#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#define TEST(x) do { if (!(x)){ printf("FAIL line=%u error=%lu\n",__LINE__,GetLastError());goto cleanup;} }while(0)
int wmain(void){
    WCHAR dir[MAX_PATH],name[MAX_PATH],other[MAX_PATH];
    ULARGE_INTEGER avail,total,freeb;
    DWORD n=GetTempPathW(MAX_PATH,dir),got;
    if(!n||n>MAX_PATH-60)return 2;
    HANDLE f=INVALID_HANDLE_VALUE;
    int rc=1,created=0,renamed=0,locked=0;
    OVERLAPPED ov={0};
    LARGE_INTEGER hz,t0,t1,t2,t3;
    TEST(QueryPerformanceFrequency(&hz)&&hz.QuadPart);
    char a[4096],b[4096];
    memset(a,88,sizeof a);
    swprintf_s(name,MAX_PATH,L"%lsVigil thử %lu-%llu.tmp",dir,GetCurrentProcessId(),GetTickCount64());
    swprintf_s(other,MAX_PATH,L"%ls.new",name);
    TEST(GetDiskFreeSpaceExW(dir,&avail,&total,&freeb)&&avail.QuadPart<=total.QuadPart&&freeb.QuadPart<=total.QuadPart);
    printf("TEMP drive=%lc available_MiB=%llu\n",dir[0],avail.QuadPart>>20);
    f=CreateFileW(name,GENERIC_READ|GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
    TEST(f!=INVALID_HANDLE_VALUE);created=1;
    TEST(LockFileEx(f,LOCKFILE_EXCLUSIVE_LOCK|LOCKFILE_FAIL_IMMEDIATELY,0,4096,0,&ov));locked=1;
    QueryPerformanceCounter(&t0);
    for(int i=0;i<64;i++){a[0]=(char)i;TEST(WriteFile(f,a,sizeof a,&got,NULL)&&got==sizeof a);}
    TEST(FlushFileBuffers(f));
    QueryPerformanceCounter(&t1);
    TEST(SetFilePointer(f,0,NULL,FILE_BEGIN)==0);
    for(int i=0;i<64;i++){
        a[0]=(char)i;
        TEST(ReadFile(f,b,sizeof b,&got,NULL)&&got==sizeof b&&!memcmp(a,b,sizeof a));
    }
    QueryPerformanceCounter(&t2);
    for(int i=0;i<64;i++){
        DWORD block=(i*17)%64;a[0]=(char)block;
        TEST(SetFilePointer(f,4096*block,NULL,FILE_BEGIN)==4096*block);
        TEST(ReadFile(f,b,sizeof b,&got,NULL)&&got==sizeof b&&!memcmp(a,b,sizeof a));
    }
    QueryPerformanceCounter(&t3);
    printf("IO651 bytes=262144 write_flush_us=%lld sequential_us=%lld shuffled_us=%lld\n",
        (t1.QuadPart-t0.QuadPart)*1000000/hz.QuadPart,(t2.QuadPart-t1.QuadPart)*1000000/hz.QuadPart,
        (t3.QuadPart-t2.QuadPart)*1000000/hz.QuadPart);
    TEST(UnlockFileEx(f,0,4096,0,&ov));locked=0;
    CloseHandle(f);f=INVALID_HANDLE_VALUE;
    TEST(MoveFileW(name,other));renamed=1;
    TEST(DeleteFileW(other));created=0;
    puts("QA651 unicode=1 create=1 lock=1 write=64 random_read=64 rename=1 delete=1");rc=0;
cleanup:
    if(locked)UnlockFileEx(f,0,4096,0,&ov);
    if(f!=INVALID_HANDLE_VALUE)CloseHandle(f);
    if(created)DeleteFileW(renamed?other:name);
    return rc;
}
