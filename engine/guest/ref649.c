#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <psapi.h>
#include <stdio.h>
#include <stdlib.h>
#define VERIFY(expr) do {if(!(expr)){printf("FAIL line=%d error=%lu\n",__LINE__,GetLastError());return 1;}}while(0)
int main(int argc,char **argv){
    MEMORYSTATUSEX m={0};
    PERFORMANCE_INFORMATION p={0};
    DWORD type=0,cb=0;
    m.dwLength=sizeof(m);
    VERIFY(GlobalMemoryStatusEx(&m));
    VERIFY(GetPerformanceInfo(&p,sizeof(p)));
    VERIFY(p.PageSize && p.PhysicalTotal && p.PhysicalAvailable<=p.PhysicalTotal);
    VERIFY(m.ullTotalPhys==p.PhysicalTotal*p.PageSize);
    VERIFY(m.ullAvailPhys<=m.ullTotalPhys && m.dwMemoryLoad<=100);
    VERIFY(m.ullAvailPageFile<=m.ullTotalPageFile && m.ullTotalPageFile<=p.CommitLimit*p.PageSize);
    VERIFY(p.CommitTotal<=p.CommitLimit && p.CommitPeak>=p.CommitTotal);
    VERIFY(!RegGetValueW(HKEY_LOCAL_MACHINE,L"SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Memory Management",L"PagingFiles",RRF_RT_REG_MULTI_SZ,&type,NULL,&cb));
    VERIFY(type==REG_MULTI_SZ && cb>=sizeof(WCHAR));
    if(argc>1){
        ULONGLONG budget=_strtoui64(argv[1],NULL,10)<<20;
        VERIFY(m.ullTotalPageFile>=m.ullTotalPhys && m.ullTotalPageFile-m.ullTotalPhys<=budget);
        VERIFY(m.ullAvailPageFile>=m.ullAvailPhys && m.ullAvailPageFile-m.ullAvailPhys<=budget);
        if(argc>2)VERIFY(m.ullTotalPhys<=(_strtoui64(argv[2],NULL,10)<<20));
    }
    printf("MEM phys=%llu available=%llu commitLimit=%llu commitAvailable=%llu\n",m.ullTotalPhys,m.ullAvailPhys,m.ullTotalPageFile,m.ullAvailPageFile);
    puts("QA649 memory=1 commit=1 peak=1 registry=1");
    return 0;
}
