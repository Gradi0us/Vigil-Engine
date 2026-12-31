
#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
typedef uint64_t u64;
typedef uint32_t u32;
typedef uint16_t u16;
typedef uint8_t u8;
typedef struct {u64 args[12];} Cpu;
#define arg(c,i) ((c)->args[i])
#define U32(i) ((u32)arg(c,i))
#define P(t,i) ((t*)arg(c,i))
#define F(n) static u64 s_##n(Cpu *c)
static bool wow_on;
#define CHECK(e) do {if(!(e)){printf("line %d\n",__LINE__);return 1;}}while(0)

#define wlen wcslen
#define proc_free free
#define proc_alloc(n,z) malloc(n)
#define strncasecmp _strnicmp
static u32 err;
#define set_err(c,e) ((void)c,err=e)
static u64 error_code(Cpu *c,u32 e) { set_err(c,e); return 0; }
// wincrypt.h quy định cả bốn hàm này luôn trả ERROR_CALL_NOT_IMPLEMENTED.
F(async_unused) { return error_code(c,120); }
F(CryptCATAdminResolveCatalogPath) {
    if (arg(c,0)!=0x43415431 || !arg(c,1) || !arg(c,2) || *P(u32,2)!=524 || U32(3)) return error_code(c,87);
    // AcquireContext hiện chỉ cấp ngữ cảnh mặc định của hệ thống.
    static const u16 root[]=u"C:\\Windows\\system32\\CatRoot\\{127D0A1D-4EF2-11D1-8608-00C04FC295EE}\\";
    size_t start=sizeof root/sizeof *root-1,n=wlen(P(u16,1));
    if (n>=260-start) return error_code(c,8);
    u16 *dest=(u16*)(P(u8,2)+4);
    memmove(dest+start,P(u16,1),(n+1)*sizeof *dest);
    memcpy(dest,root,start*sizeof *dest);
    return 1;
}
static u32 parse_user(Cpu *c,bool wide) {
    if (!arg(c,0) || !arg(c,1) || !arg(c,3)) return 87;
    size_t n=wide?wlen(P(u16,0)):strlen(P(char,0)),unit=wide?2:1;
    if (!n || n>513) return 1315;
    size_t start=0,domain=0;
    for (size_t i=0;i<n;i++) if ((wide?P(u16,0)[i]:P(u8,0)[i])=='\\') {
        if (!i || start || i+1==n || (i==1 && (wide?P(u16,0)[0]:P(u8,0)[0])=='.')) return 1315;
        domain=i; start=i+1;
    }
    if (!start) {
        size_t at=0;
        while (at<n && (wide?P(u16,0)[at]:P(u8,0)[at])!='@') at++;
        if (!at || at+1>=n) return 1315;
    }
    if (n-start>=U32(2) || domain>=U32(4)) return 122;
    u8 temp[1028];
    memcpy(temp,P(void,0),(n+1)*unit);
    memcpy(P(void,1),temp+start*unit,(n-start+1)*unit);
    memcpy(P(void,3),temp,domain*unit); memset(P(u8,3)+domain*unit,0,unit);
    return 0;
}
F(CredUIParseUserNameA) { return parse_user(c,false); }
F(CredUIParseUserNameW) { return parse_user(c,true); }

typedef struct Allocation { struct Allocation *next; void *p; } Allocation;
typedef struct Pool { struct Pool *prev; Allocation *head; } Pool;
static _Thread_local Pool *pool;
F(RpcSmEnableAllocate) {
    (void)c;
    Pool *p=calloc(1,sizeof *p);
    if (!p) return 14;
    p->prev=pool; pool=p; return 0;
}
F(RpcSmDisableAllocate) {
    (void)c;
    Pool *p=pool;
    if (!p) return 1775;
    pool=p->prev;
    while (p->head) {
        Allocation *a=p->head;
        p->head=a->next; proc_free(a->p); free(a);
    }
    free(p); return 0;
}
static u64 allocate(u64 n,u32 *status) {
    if (!pool) { *status=1775; return 0; }
    Allocation *a=malloc(sizeof *a);
    if (!a || !(a->p=proc_alloc(n?n:1,false))) { free(a); *status=14; return 0; }
    a->next=pool->head; pool->head=a;
    *status=0; return (u64)a->p;
}
F(RpcSmAllocate) { return arg(c,1)?allocate(arg(c,0),P(u32,1)):0; }
F(RpcSsAllocate) { u32 st; return allocate(arg(c,0),&st); }
F(RpcSmFree) {
    if (!pool) return 1775;
    Allocation **p=&pool->head;
    while (*p && (u64)(*p)->p!=arg(c,0)) p=&(*p)->next;
    if (!*p) return 87;
    Allocation *a=*p; *p=a->next; proc_free(a->p); free(a); return 0;
}
F(CompareSecurityIds) {
    if (!arg(c,0) || !arg(c,2) || U32(4)) return 0x80070057u;
    // Mã vùng URL gồm giao thức, dấu hai chấm, tên miền và DWORD vùng.
    const char *a=P(char,0),*b=P(char,2);
    const char *x=memchr(a,':',U32(1)),*y=memchr(b,':',U32(3));
    if (!x || !y) return 0x80070057u;
    size_t prefix=x-a+1;
    if (U32(1)!=U32(3) || prefix!=(size_t)(y-b+1) || U32(1)<=prefix+4) return 1;
    return strncasecmp(a,b,prefix)!=0 || memcmp(a+prefix,b+prefix,U32(1)-prefix)!=0;
}
static void usage_diff(const u16 *a,const u16 *b,u16 *out,u32 n) {
    u32 used=0;
    for (u32 i=0;i<n && a[i];i++) {
        u32 j=0;
        while (j<n && b[j] && b[j]!=a[i]) j++;
        if (j==n || !b[j]) out[used++]=a[i];
    }
    if (used<n) memset(out+used,0,(n-used)*sizeof *out);
}
F(HidP_UsageListDifference) {
    usage_diff(P(u16,0),P(u16,1),P(u16,2),U32(4));
    usage_diff(P(u16,1),P(u16,0),P(u16,3),U32(4));
    return 0x00110000u;
}

int main(void) {
 u16 a[64],b[64];
 Cpu c={{(u64)L"LAB\\player",(u64)a,64,(u64)b,64}};
 CHECK(!s_CredUIParseUserNameW(&c)&&!wcscmp(a,L"player")&&!wcscmp(b,L"LAB"));
 c.args[0]=(u64)L"player";
 CHECK(s_CredUIParseUserNameW(&c)==1315);
 c.args[0]=(u64)L"player@lab";
 CHECK(!s_CredUIParseUserNameW(&c)&&!wcscmp(a,L"player@lab")&&!b[0]);
 u32 cat[131]={524};
 Cpu t={{0x43415431,(u64)L"a.cat",(u64)cat,0}};
 CHECK(s_CryptCATAdminResolveCatalogPath(&t)&&wcsstr((u16*)(cat+1),L"}\\a.cat"));
 u32 st;
 Cpu r={{32,(u64)&st}};
 CHECK(!s_RpcSmEnableAllocate(&r));
 r.args[0]=s_RpcSmAllocate(&r);
 CHECK(r.args[0]&&!st&&!s_RpcSmFree(&r)&&!s_RpcSmDisableAllocate(&r));
 u16 old[]={2,5,7,0,8},cur[]={5,1,0,7,0},up[5],down[5];
 Cpu d={{(u64)old,(u64)cur,(u64)up,(u64)down,5}};
 CHECK(s_HidP_UsageListDifference(&d)==0x110000&&up[0]==2&&up[1]==7&&!up[2]&&down[0]==1&&!down[1]);
 puts("misc OK");return 0;
}
