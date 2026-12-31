#include <windows.h>
#include <stdio.h>

// Read-only. Use the local display name so localized hosts need no translation.
#define CHECK(x) do { if (!(x)) { printf("FAIL685 line=%d k=%d cap=%lu err=%lu len=%lu\n",__LINE__,k,cap,err,len); return 1; } } while(0)
int main(void) {
    SC_HANDLE m=OpenSCManagerW(NULL,NULL,SC_MANAGER_CONNECT);
    if(!m)return 1;
    char db[512]; wchar_t dw[512];
    DWORD n=512;
    if(!GetServiceDisplayNameA(m,"Dnscache",db,&n)) return 2;
    n=512;
    if(!GetServiceDisplayNameW(m,L"Dnscache",dw,&n)) return 3;
    int checks=0;
    for(int k=0;k<4;k++){
        int wide=k&1;
        DWORD size=k>=2 ? 8 : wide ? lstrlenW(dw) : lstrlenA(db);
        DWORD units=k>=2 ? 8 : lstrlenW(dw);
        DWORD lens[]={0,1,2,3,size,size+1,size+2,512};
        for(int missing=0;missing<2;missing++) for(int z=-1;z<8;z++) {
            DWORD cap=z<0 ? 0 : lens[z], len=cap;
            wchar_t out[512]={0x4141,0x4242};
            void *dst=z<0 ? NULL:out;
            const char *a=missing?"VigilMissing685":k>=2?db:"Dnscache";
            const wchar_t *w=missing?L"VigilMissing685":k>=2?dw:L"Dnscache";
            BOOL ok=k==0?GetServiceDisplayNameA(m,a,dst,&len):
                    k==1?GetServiceDisplayNameW(m,w,dst,&len):
                    k==2?GetServiceKeyNameA(m,a,dst,&len):GetServiceKeyNameW(m,w,dst,&len);
            DWORD err=GetLastError();
            if(!missing && cap>size) {
                CHECK(ok && len==(wide?units:cap));
                CHECK(wide ? !lstrcmpiW(out,k>=2?L"Dnscache":dw) :
                             !lstrcmpiA((char*)out,k>=2?"Dnscache":db));
            } else {
                CHECK(!ok && err==(missing?ERROR_SERVICE_DOES_NOT_EXIST:ERROR_INSUFFICIENT_BUFFER));
                DWORD mincap=wide?2:1;
                CHECK(len==(missing?(cap<mincap?mincap:cap):units*(wide?1:2)));
                CHECK(out[0]==(cap<mincap?0x4141:wide?0:0x4100) && out[1]==0x4242);
            }
            ++checks;
        }
    }
    CloseServiceHandle(m);
    printf("QA685 name_cases=%d\n",checks);
    return 0;
}
