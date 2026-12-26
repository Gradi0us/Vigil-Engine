#define COBJMACROS
#include <winsock2.h>
#include <windows.h>
#include <shlwapi.h>
#include <stdio.h>
#define CHECK(e) do { if (!(e)) { printf("misc6 line %d\n",__LINE__); return 1; } } while (0)
typedef HRESULT (WINAPI *Convert)(void*,const void*,DWORD);
typedef HRESULT (WINAPI *InitTime)(const FILETIME*,PROPVARIANT*);
int main(void) {
    typedef struct AddrEx {
        int flags,family,type,protocol;
        size_t len;
        char *name;
        struct sockaddr *addr;
        void *blob;
        size_t bloblen;
        GUID *provider;
        struct AddrEx *next;
    } AddrEx;
    typedef int (WINAPI *Lookup)(const char*,const char*,DWORD,GUID*,AddrEx*,AddrEx**,void*,void*,void*,HANDLE*);
    typedef void (WINAPI *ReleaseAddr)(AddrEx*);
    WSADATA data;
    CHECK(!WSAStartup(0x202,&data));
    HMODULE ws=GetModuleHandleA("ws2_32.dll");
    Lookup lookup=(Lookup)(void*)GetProcAddress(ws,"GetAddrInfoExA");
    ReleaseAddr release=(ReleaseAddr)(void*)GetProcAddress(ws,"FreeAddrInfoEx");
    AddrEx hint={0},*result=NULL;
    hint.family=AF_INET; hint.type=SOCK_STREAM;
    CHECK(lookup && release && !lookup("127.0.0.1","80",0,NULL,&hint,&result,NULL,NULL,NULL,NULL));
    CHECK(result && result->family==AF_INET && result->len==sizeof(struct sockaddr_in));
    CHECK(result->addr && ntohs(((struct sockaddr_in*)result->addr)->sin_port)==80);
    release(result);
    CHECK(!WSACleanup());
    HMODULE mf=LoadLibraryA("mfplat.dll"),ps=LoadLibraryA("propsys.dll");
    CHECK(mf && ps);
    Convert to=(Convert)(void*)GetProcAddress(mf,"MFConvertToFP16Array");
    Convert from=(Convert)(void*)GetProcAddress(mf,"MFConvertFromFP16Array");
    InitTime init=(InitTime)(void*)GetProcAddress(ps,"InitPropVariantFromFileTime");
    CHECK(to && from && init);
    typedef LONG (WINAPI *Diff)(WORD*,WORD*,WORD*,WORD*,ULONG);
    Diff diff=(Diff)(void*)GetProcAddress(LoadLibraryA("hid.dll"),"HidP_UsageListDifference");
    WORD prev[]={2,5,7,0,8},cur[]={5,1,0,7,0},up[5]={9,9,9,9,9},down[5]={9,9,9,9,9};
    CHECK(diff && diff(prev,cur,up,down,5)==0x00110000);
    CHECK(up[0]==2 && up[1]==7 && !up[2] && down[0]==1 && !down[1]);
    typedef BOOL (WINAPI *RegBool)(LPCWSTR,LPCWSTR,BOOL);
    typedef LONG (WINAPI *RegValue)(LPCWSTR,LPCWSTR,DWORD,DWORD*,void*,DWORD*);
    HMODULE sh=GetModuleHandleA("shlwapi.dll");
    RegBool getBool=(RegBool)(void*)GetProcAddress(sh,"SHRegGetBoolValueFromHKCUHKLM");
    RegValue getValue=(RegValue)(void*)GetProcAddress(sh,"SHRegGetValueFromHKCUHKLM");
    const WCHAR key[]=L"Software\\VigilMissingA11";
    DWORD bytes=0;
    CHECK(getBool && getValue && getBool(key,L"missing",TRUE) && !getBool(key,L"missing",FALSE));
    CHECK(getValue(key,L"missing",0xffff,NULL,NULL,&bytes)==ERROR_FILE_NOT_FOUND);
    WORD half[4];
    float src[4]={0,-1,0.5f,65504},out[4];
    CHECK(!to(half,src,4) && half[1]==0xbc00 && half[2]==0x3800);
    CHECK(!from(out,half,4) && !memcmp(src,out,sizeof src));
    FILETIME time={123,456};
    PROPVARIANT v;
    CHECK(!init(&time,&v) && v.vt==VT_FILETIME && v.filetime.dwHighDateTime==456);
    IStream *a,*b;
    CHECK(!CreateStreamOnHGlobal(NULL,TRUE,&a));
    CHECK(!CreateStreamOnHGlobal(NULL,TRUE,&b));
    CHECK(!IStream_WriteStr(a,L"abc"));
    LARGE_INTEGER zero={0};
    CHECK(!IStream_Seek(a,zero,STREAM_SEEK_SET,NULL));
    CHECK(!IStream_Copy(a,b,8));
    CHECK(!IStream_Seek(b,zero,STREAM_SEEK_SET,NULL));
    WCHAR *s=NULL;
    CHECK(!IStream_ReadStr(b,&s) && s && !wcscmp(s,L"abc"));
    CoTaskMemFree(s); IStream_Release(a); IStream_Release(b);
    return 0;
}
