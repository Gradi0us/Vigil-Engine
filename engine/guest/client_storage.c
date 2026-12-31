// User-mode regression probe for mounted game libraries. Read-only in the
// game directory. Writes are CREATE_NEW probes under LocalLow and TMP only,
// deleted on close. No file data, names or paths are logged.
#define _WIN32_WINNT 0x0601
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shlobj.h>
#include <stdio.h>
#include <wchar.h>
#include <string.h>
static int checks, errors;
#define CHECK(expr) do { ++checks; if (!(expr)) { ++errors; printf("ERR storage line=%d winerr=%lu\n",__LINE__,GetLastError()); } } while(0)
static void read_asset(const wchar_t *name, unsigned id) {
    HANDLE f=CreateFileW(name,GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
                         NULL,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,NULL);
    CHECK(f!=INVALID_HANDLE_VALUE);
    if(f==INVALID_HANDLE_VALUE)return;
    LARGE_INTEGER size={0}, pos={0};
    CHECK(GetFileSizeEx(f,&size)&&size.QuadPart>0);
    unsigned char buf[32];
    DWORD got=0;
    CHECK(ReadFile(f,buf,sizeof buf,&got,NULL)&&got==sizeof buf);
    HANDLE mapping=CreateFileMappingW(f,NULL,PAGE_READONLY,0,0,NULL);
    CHECK(mapping!=NULL);
    if(mapping) {
        const void *p=MapViewOfFile(mapping,FILE_MAP_READ,0,0,sizeof buf);
        CHECK(p && !memcmp(p,buf,sizeof buf));
        if(p)UnmapViewOfFile(p);
        pos.QuadPart=(size.QuadPart-1)&~65535LL;
        if(size.QuadPart-pos.QuadPart>=sizeof buf) {
            CHECK(SetFilePointerEx(f,pos,NULL,FILE_BEGIN)&&ReadFile(f,buf,sizeof buf,&got,NULL)&&got==sizeof buf);
            p=MapViewOfFile(mapping,FILE_MAP_READ,pos.HighPart,pos.LowPart,sizeof buf);
            CHECK(p && !memcmp(p,buf,sizeof buf));
            if (p)UnmapViewOfFile(p);
        }
        CloseHandle(mapping);
    }
    wchar_t path[1024]={0},opened[1024]={0},expected[1024]={0};
    DWORD a=GetFinalPathNameByHandleW(f,path,1024,FILE_NAME_NORMALIZED);
    DWORD b=GetFinalPathNameByHandleW(f,opened,1024,FILE_NAME_OPENED);
    DWORD n=GetFullPathNameW(name,1024,expected,NULL);
    CHECK(a>0&&a<1024&&b>0&&b<1024&&n>0&&n<1024);
    int same=b>4&&b<1024&&!_wcsicmp(opened+4,expected);
    BY_HANDLE_FILE_INFORMATION info={0},again={0};
    CHECK(GetFileInformationByHandle(f,&info));
    HANDLE copy=a>0&&a<1024 ? CreateFileW(path,GENERIC_READ,7,NULL,OPEN_EXISTING,0,NULL):INVALID_HANDLE_VALUE;
    CHECK(copy!=INVALID_HANDLE_VALUE && GetFileInformationByHandle(copy,&again)&&
          again.nFileIndexHigh==info.nFileIndexHigh && again.nFileIndexLow==info.nFileIndexLow &&
          again.dwVolumeSerialNumber==info.dwVolumeSerialNumber);
    if(copy!=INVALID_HANDLE_VALUE)CloseHandle(copy);
    printf("QA asset id=%u bytes=%lld opened_same=%d normalized_same=%d\n",id,(long long)size.QuadPart,
           same,a>4&&a<1024&&!_wcsicmp(path+4,expected));
    CloseHandle(f);
}
static void check_writable(const WCHAR *dir) {
    size_t len=wcslen(dir);
    if(!len){CHECK(0);return;}
    WCHAR path[1024];int n=swprintf(path,1024,L"%ls%lsvg-qa-%lu-%lu.tmp",dir,
        dir[len-1]==L'\\'?L"":L"\\",GetCurrentProcessId(),GetTickCount());
    if(n<=0||n>=1024){CHECK(0);return;}
    HANDLE h=CreateFileW(path,GENERIC_READ|GENERIC_WRITE|DELETE,0,NULL,CREATE_NEW,
                         FILE_ATTRIBUTE_TEMPORARY|FILE_FLAG_DELETE_ON_CLOSE,NULL);
    CHECK(h!=INVALID_HANDLE_VALUE);
    if(h==INVALID_HANDLE_VALUE)return;
    DWORD nbytes=0;char b[4]={0};
    CHECK(WriteFile(h,"VGT",3,&nbytes,NULL)&&nbytes==3);
    CHECK(SetFilePointer(h,0,NULL,FILE_BEGIN)==0 && ReadFile(h,b,3,&nbytes,NULL)&&nbytes==3&&!memcmp(b,"VGT",3));
    CloseHandle(h);
    CHECK(GetFileAttributesW(path)==INVALID_FILE_ATTRIBUTES);
}
static void check_profile(void) {
    PWSTR dir=NULL;
    HRESULT hr=SHGetKnownFolderPath(&FOLDERID_LocalAppDataLow,KF_FLAG_CREATE,NULL,&dir);
    CHECK(SUCCEEDED(hr)&&dir);
    if(SUCCEEDED(hr)&&dir)check_writable(dir);
    CoTaskMemFree(dir);
    WCHAR tmp[1024]={0};
    DWORD needed=GetTempPathW(0,NULL);
    DWORD n=GetTempPathW(1024,tmp);
    CHECK(n>0 && n<1024 && n+1==needed && tmp[n-1]==L'\\' && !tmp[n]);
    if(!n||n>=1024)return;
    DWORD attr=GetFileAttributesW(tmp);
    CHECK(attr!=INVALID_FILE_ATTRIBUTES&&(attr&FILE_ATTRIBUTE_DIRECTORY));
    ULARGE_INTEGER available={0},total={0};
    CHECK(GetDiskFreeSpaceExW(tmp,&available,&total,NULL)&&available.QuadPart<=total.QuadPart);
    printf("QA temporary availableMiB=%llu drive_c=%d\n",available.QuadPart>>20,
           !_wcsnicmp(tmp,L"C:\\",3));
    if(attr!=INVALID_FILE_ATTRIBUTES&&(attr&FILE_ATTRIBUTE_DIRECTORY))check_writable(tmp);
}
int wmain(int argc,wchar_t **argv) {
    static const wchar_t *names[]={L"pkg_version",L"config.ini",L"GenshinImpact.exe"};
    setvbuf(stdout,NULL,_IONBF,0);
    check_profile();
    const wchar_t *root=argc>1 ? argv[1]:L"C:\\HoYoPlay\\games\\Genshin Impact game";
    ULARGE_INTEGER free_bytes={0},total={0};
    CHECK(GetDiskFreeSpaceExW(root,&free_bytes,&total,NULL)&&free_bytes.QuadPart<=total.QuadPart);
    printf("QA volume availableMiB=%llu totalMiB=%llu\n",free_bytes.QuadPart>>20,total.QuadPart>>20);
    CHECK(SetCurrentDirectoryW(root));
    for(unsigned i=0;i<sizeof names/sizeof *names;i++)read_asset(names[i],i);
    printf("QA STORAGE checks=%d errors=%d\n",checks,errors);
    return errors!=0;
}
