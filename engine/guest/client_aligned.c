// Win32 application-local allocation probe. No inspection of other processes.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdio.h>

typedef struct { uintptr_t low, high, alignment; } Range;
typedef struct { ULONGLONG type, address; } Extra;
typedef void *(WINAPI *Allocate)(HANDLE, void *, SIZE_T, DWORD, DWORD, void *, ULONG);
static unsigned checks,errors;
#define CHECK(x) do { ++checks; if (!(x)) { ++errors; printf("ERR aligned line=%d winerr=%lu\n",__LINE__,GetLastError()); } } while(0)
static Allocate alloc2;
static void *alloc(Range *range, size_t n, DWORD mode) {
    Extra extra={1,(uintptr_t)range};
    SetLastError(0);
    return alloc2(NULL,NULL,n,mode,PAGE_READWRITE,&extra,1);
}
static void positive(Range range,size_t n,DWORD mode) {
    BYTE *p=alloc(&range,n,mode);
    if(!p)printf("ERR request bits=%lu n=%lu bounded=%d winerr=%lu\n",(unsigned long)range.alignment,(unsigned long)n,!!range.low,GetLastError());
    CHECK(p!=NULL);
    if(!p)return;
    uintptr_t a=(uintptr_t)p;
    CHECK(a>=range.low && (!range.high||a+n-1<=range.high));
    CHECK((a&((range.alignment ? range.alignment : 65536)-1))==0);
    MEMORY_BASIC_INFORMATION m;
    CHECK(VirtualQuery(p,&m,sizeof(m))==sizeof(m) && m.AllocationBase==p &&
          m.State==((mode&MEM_COMMIT)?MEM_COMMIT:MEM_RESERVE));
    if((mode&MEM_COMMIT)||VirtualAlloc(p,n,MEM_COMMIT,PAGE_READWRITE)==p) {
        p[0]=19; p[n-1]=83;
        CHECK(p[0]==19&&p[n-1]==83);
    } else CHECK(0);
    CHECK(VirtualFree(p,0,MEM_RELEASE));
}
static void negative(Range range) {
    void *p=alloc(&range,65536,MEM_RESERVE);
    DWORD err=GetLastError();
    CHECK(!p && err==ERROR_INVALID_PARAMETER);
    if(p)VirtualFree(p,0,MEM_RELEASE);
}
int main(void) {
    setvbuf(stdout,NULL,_IONBF,0);
    HMODULE base=GetModuleHandleW(L"kernelbase.dll");
    if(!base)base=LoadLibraryW(L"kernelbase.dll");
    alloc2=base?(Allocate)(void*)GetProcAddress(base,"VirtualAlloc2"):NULL;
    if(!alloc2)printf("ERR base present=%d winerr=%lu\n",!!base,GetLastError());
    if(!alloc2){puts("ERR aligned unavailable");return 3;}
    positive((Range){0,0,0},65536,MEM_RESERVE|MEM_COMMIT);
    positive((Range){0,0,65536},4096,MEM_RESERVE|MEM_COMMIT);
    for (unsigned bits=20; bits<=25; ++bits)
        positive((Range){0,0,1u<<bits},131072,MEM_RESERVE);
    size_t n=8u<<20;
    void *slot=VirtualAlloc(NULL,n,MEM_RESERVE,PAGE_NOACCESS);
    CHECK(slot!=NULL);
    if(slot) {
        uintptr_t at=(uintptr_t)slot;
        CHECK(VirtualFree(slot,0,MEM_RELEASE));
        uintptr_t lo=(at+0xfffff)&~(uintptr_t)0xfffff;
        negative((Range){lo+65536,at+n-1,1u<<20});
        positive((Range){lo,at+n-1,1u<<20},65536,MEM_RESERVE|MEM_COMMIT);
        Range bounded={lo,lo+65535,65536};
        BYTE *first=alloc(&bounded,65536,MEM_RESERVE|MEM_COMMIT);
        CHECK(first==(BYTE*)lo);
        if(first) {
            first[0]=33;
            void *second=alloc(&bounded,65536,MEM_RESERVE);
            CHECK(!second && first[0]==33);
            if(second)VirtualFree(second,0,MEM_RELEASE);
            CHECK(VirtualFree(first,0,MEM_RELEASE));
        }
    }
    negative((Range){0,0,4096});
    negative((Range){0,0,196608});
    negative((Range){65537,0,65536});
    negative((Range){0,1u<<22,0});
    negative((Range){2u<<20,(2u<<20)-1,0});
    Range self={0,0,2u<<20};
    Extra one={1,(uintptr_t)&self};
    void *mine=alloc2(GetCurrentProcess(),NULL,65536,MEM_RESERVE,PAGE_READWRITE,&one,1);
    CHECK(mine!=NULL);
    if(mine) {
        CHECK(!((uintptr_t)mine&(self.alignment-1)));
        CHECK(VirtualFree(mine,0,MEM_RELEASE));
    }
    printf("QA aligned bits=%u checks=%u errors=%u\n",(unsigned)(sizeof(void*)*8),checks,errors);
    return !!errors;
}
