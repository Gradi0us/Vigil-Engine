// Self-only Win32 conformance probe. The input is read as data, never run.
// Build with -municode -lpsapi. No paths or file contents are printed.
#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0601
#define PSAPI_VERSION 1
#include <windows.h>
#include <psapi.h>
#include <stdio.h>
#include <wchar.h>
#include <string.h>
#define CAP 1536
static int checks, errors;
#define CHECK(x) do { checks++; if (!(x)) { errors++; printf("ERR mapped line=%d winerr=%lu\n",__LINE__,GetLastError()); } } while (0)
static wchar_t normal[CAP], opened[CAP], device[CAP], suffix[CAP], guid[CAP], expected[CAP];
static unsigned char scratch[1024*1024];

static void paths(HANDLE f, const wchar_t *name) {
    DWORD a=GetFinalPathNameByHandleW(f,normal,CAP,0);
    DWORD b=GetFinalPathNameByHandleW(f,opened,CAP,FILE_NAME_OPENED);
    DWORD c=GetFinalPathNameByHandleW(f,device,CAP,VOLUME_NAME_NT);
    DWORD d=GetFinalPathNameByHandleW(f,suffix,CAP,VOLUME_NAME_NONE);
    DWORD g=GetFinalPathNameByHandleW(f,guid,CAP,VOLUME_NAME_GUID);
    DWORD n=GetFullPathNameW(name,CAP,expected,NULL);
    CHECK(a>6 && a<CAP && !wcsncmp(normal,L"\\\\?\\",4));
    CHECK(b>6 && b<CAP && !wcsncmp(opened,L"\\\\?\\",4));
    CHECK(c>8 && c<CAP && !wcsncmp(device,L"\\Device\\",8));
    CHECK(d>0 && d<CAP && a==d+6 && !wcscmp(normal+6,suffix));
    CHECK(g>d && g<CAP && !wcsncmp(guid,L"\\\\?\\Volume{",11) && !wcscmp(guid+g-d,suffix));
    CHECK(n>0 && n<CAP);
    wchar_t drive[3]={normal[4],L':',0}, prefix[CAP]={0}, vol[96]={0};
    memset(prefix,0xab,sizeof prefix);
    DWORD z=QueryDosDeviceW(drive,prefix,CAP);
    CHECK(z>1 && z<=CAP && !prefix[z-1] && !prefix[z-2]);
    prefix[CAP-1]=0;
    CHECK(z>1 && c>d && c<CAP && c-d==wcslen(prefix) && !wcsncmp(device,prefix,c-d) && !wcscmp(device+c-d,suffix));
    wchar_t root[4]={normal[4],L':',L'\\',0};
    CHECK(GetVolumeNameForVolumeMountPointW(root,vol,96) && g>d && g-d+1==wcslen(vol) && !wcsncmp(guid,vol,g-d+1));
    CHECK(GetFinalPathNameByHandleW(f,NULL,0,VOLUME_NAME_NT)==c+1);
    wchar_t tmp[CAP]={0};
    CHECK(GetFinalPathNameByHandleW(f,tmp,c,VOLUME_NAME_NT)==c+1);
    CHECK(GetFinalPathNameByHandleW(f,tmp,c+1,VOLUME_NAME_NT)==c && !wcscmp(tmp,device));
    SetLastError(0);
    DWORD bad=GetFinalPathNameByHandleW(f,tmp,CAP,VOLUME_NAME_NT|VOLUME_NAME_NONE);
    DWORD e=GetLastError();
    CHECK(!bad && e==ERROR_INVALID_PARAMETER);
    // Paths reported for mapped data must also reopen the same file.
    BY_HANDLE_FILE_INFORMATION original={0},again={0};
    CHECK(GetFileInformationByHandle(f,&original));
    for (int i=0;i<2;i++) {
        HANDLE fh=CreateFileW(i?guid:normal,GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
                              NULL,OPEN_EXISTING,0,NULL);
        CHECK(fh!=INVALID_HANDLE_VALUE && GetFileInformationByHandle(fh,&again) &&
              again.dwVolumeSerialNumber==original.dwVolumeSerialNumber &&
              again.nFileIndexHigh==original.nFileIndexHigh && again.nFileIndexLow==original.nFileIndexLow);
        if(fh!=INVALID_HANDLE_VALUE) CloseHandle(fh);
    }
    printf("QA path opened_same=%d normalized_same=%d opened_final=%d invalid_rc=%lu error=%lu\n",
           b>4 && !_wcsicmp(opened+4,expected),a>4 && !_wcsicmp(normal+4,expected),!wcscmp(opened,normal),bad,e);
}
static void mapped(const void *p) {
    HANDLE h=GetCurrentProcess();
    wchar_t buf[CAP]={0};
    DWORD n=GetMappedFileNameW(h,(void *)p,buf,CAP);
    CHECK(n>0 && n<CAP && n==wcslen(device) && !wcscmp(buf,device));
    char ansi[CAP]={0}, want[CAP]={0};
    CHECK(WideCharToMultiByte(CP_ACP,0,device,-1,want,CAP,NULL,NULL)>0);
    DWORD a=GetMappedFileNameA(h,(void *)p,ansi,CAP);
    CHECK(a>0 && a<CAP && a==strlen(want) && !strcmp(ansi,want));
    MEMORY_BASIC_INFORMATION mbi={0};
    CHECK(VirtualQuery(p,&mbi,sizeof mbi)==sizeof mbi && mbi.Type==MEM_MAPPED);
}
static void small(const void *p) {
    wchar_t w[12]={0};
    char a[12]={0};
    w[8]=L'!'; a[8]='!';
    SetLastError(0);
    DWORD x=GetMappedFileNameW(GetCurrentProcess(),(void *)p,w,8), we=GetLastError();
    SetLastError(0);
    DWORD y=GetMappedFileNameA(GetCurrentProcess(),(void *)p,a,8), ae=GetLastError();
    printf("QA small w=%lu err=%lu nul=%d a=%lu err=%lu nul=%d\n",x,we,w[7]==0,y,ae,a[7]==0);
    CHECK(w[8]==L'!' && a[8]=='!');
    CHECK(x==8 && we==ERROR_INSUFFICIENT_BUFFER && !w[7] && !wcsncmp(w,device,7));
    CHECK(y==8 && ae==ERROR_INSUFFICIENT_BUFFER && !a[7] && !strncmp(a,"\\Device",7));
}
static void miss(const char *which,void *p) {
    wchar_t w[64]={0};
    SetLastError(0);
    DWORD n=GetMappedFileNameW(GetCurrentProcess(),p,w,64), e=GetLastError();
    printf("QA missing %s rc=%lu err=%lu\n",which,n,e);
    CHECK(!n && e==(!strcmp(which,"pagefile") ? ERROR_FILE_INVALID : ERROR_UNEXP_NET_ERR));
}
int wmain(int argc, wchar_t **argv) {
#ifdef TEST_GAME
    const wchar_t *fallback=L"C:\\HoYoPlay\\games\\Genshin Impact game\\GenshinImpact.exe";
#else
    const wchar_t *fallback=L"sample.bin";
#endif
    const wchar_t *name=argc>1?argv[1]:fallback;
    HANDLE f=CreateFileW(name,GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,NULL,OPEN_EXISTING,0,NULL);
    CHECK(f!=INVALID_HANDLE_VALUE);
    if (f==INVALID_HANDLE_VALUE) return 2;
    LARGE_INTEGER sz={0};
    CHECK(GetFileSizeEx(f,&sz) && sz.QuadPart>65536 && sz.QuadPart<=(512LL<<20));
    if (errors) { CloseHandle(f); return 3; }
    paths(f,name);
    DWORD total=sz.LowPart, done=0;
    HANDLE m=CreateFileMappingW(f,NULL,PAGE_READONLY,0,0,NULL);
    CHECK(m!=NULL);
    if(!m) { CloseHandle(f); return 4; }
    unsigned char *first=MapViewOfFile(m,FILE_MAP_READ,0,0,0);
    unsigned char *partial=MapViewOfFile(m,FILE_MAP_READ,0,65536,0);
    CHECK(first && partial);
    if(first && partial) {
        mapped(first+1);
        small(first);
        while(done<total) {
            DWORD got=0, n=total-done;
            if (n>sizeof scratch) n=sizeof scratch;
            if (!ReadFile(f,scratch,n,&got,NULL) || got!=n || memcmp(scratch,first+done,n)) break;
            done+=got;
        }
        CHECK(done==total);
    }
    CHECK(CloseHandle(f));
    CHECK(CloseHandle(m));
    if(first && partial) {
        mapped(first+total-1);
        CHECK(first[65536]==partial[0] && first[total-1]==partial[total-65537]);
    }
    if(first) { CHECK(UnmapViewOfFile(first)); miss("released",first); }
    if(partial) { mapped(partial+total-65537); CHECK(UnmapViewOfFile(partial)); }
    HANDLE anon=CreateFileMappingW(INVALID_HANDLE_VALUE,NULL,PAGE_READWRITE,0,65536,NULL);
    CHECK(anon!=NULL);
    if(anon) {
        void *p=MapViewOfFile(anon,FILE_MAP_READ,0,0,0);
        CHECK(p!=NULL);
        CloseHandle(anon);
        if(p) { miss("pagefile",p); UnmapViewOfFile(p); }
    }
    miss("stack",&done);
    wchar_t image[CAP]={0};
    HMODULE mod=GetModuleHandleW(NULL);
    DWORD name_len=GetMappedFileNameW(GetCurrentProcess(),mod,image,CAP);
    CHECK(name_len>8 && name_len<CAP && !wcsncmp(image,L"\\Device\\",8));
    typedef DWORD (WINAPI *MappedW)(HANDLE,void *,LPWSTR,DWORD);
    MappedW k32=(MappedW)(void*)GetProcAddress(GetModuleHandleW(L"kernel32.dll"),"K32GetMappedFileNameW");
    wchar_t other[CAP]={0};
    CHECK(k32 && k32(GetCurrentProcess(),(char *)mod+1,other,CAP)==name_len && !wcscmp(image,other));
    // Capacity, cleanup and last-view lifetimes under repeated release.
    int cycles=0;
    for(;cycles<256;cycles++) {
        HANDLE file=CreateFileW(name,GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,NULL,OPEN_EXISTING,0,NULL);
        if(file==INVALID_HANDLE_VALUE) break;
        HANDLE section=CreateFileMappingW(file,NULL,PAGE_READONLY,0,0,NULL);
        CloseHandle(file);
        if(!section) break;
        void *view=MapViewOfFile(section,FILE_MAP_READ,0,0,4096);
        CloseHandle(section);
        if(!view) break;
        DWORD n=GetMappedFileNameW(GetCurrentProcess(),view,other,CAP);
        if(!UnmapViewOfFile(view) || !n || n>=CAP || wcscmp(other,device)) break;
    }
    CHECK(cycles==256);
    printf("QA repeated cycles=%d\n",cycles);
    printf("QA mapped bytes=%lu checks=%d errors=%d\n",done,checks,errors);
    return errors?1:0;
}
