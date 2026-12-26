// Tham số truy xuất bất đồng bộ, tên đăng nhập, cấp phát RPC và kiểu phương tiện.
#include "nt_ext.h"
#include "nt_thieu.h"
#include <pthread.h>
#include <strings.h>
#define F(n) static u64 s_##n(Cpu *c)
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
F(IsAsyncMoniker) {
    static const Guid iid={0x79eac9d3,0xbaf9,0x11ce,{0x8c,0x82,0,0xaa,0,0x4b,0xa9,0x0b}};
    void *out=NULL;
    if (!arg(c,0)) return 0x80070057u;
    u32 hr=com_call(P(void,0),0,2,(u64[]){(u64)&iid,(u64)&out});
    if (!hr && out) com_call(out,2,0,NULL);
    return hr==0x80004002u?1:hr;
}
typedef struct MediaName { struct MediaName *next; u16 id; char name[]; } MediaName;
static MediaName *types;
static pthread_mutex_t media_lock=PTHREAD_MUTEX_INITIALIZER;
static u32 media_type(Cpu *c,const char *name,u16 *out,bool add) {
    if (!name || !*name || !out) return 0x80070057u;
    pthread_mutex_lock(&media_lock);
    MediaName *m=types;
    while (m && strcasecmp(m->name,name)) m=m->next;
    if (m) *out=m->id;
    pthread_mutex_unlock(&media_lock);
    if (m) return 0;
    if (!add) {
        static const char *const common[]={"text/plain","text/html","image/gif","image/jpeg","image/png","application/octet-stream"};
        for (size_t i=0;i<sizeof common/sizeof *common;i++)
            if (!strcasecmp(name,common[i])) { add=true; break; }
        if (!add) { *out=0; return 0x80070057u; }
    }
    u64 fn=api_address("user32","RegisterClipboardFormatA");
    if (!fn) return 0x80004001u;
    u16 id=guest_call(c,fn,1,(u64[]){(u64)name});
    if (!id) return 0x80004005u;
    m=malloc(sizeof *m+strlen(name)+1);
    if (!m) return 0x8007000eu;
    strcpy(m->name,name); *out=m->id=id;
    pthread_mutex_lock(&media_lock);
    m->next=types; types=m;
    pthread_mutex_unlock(&media_lock);
    return 0;
}
F(FindMediaType) { return media_type(c,P(char,0),P(u16,1),false); }
F(RegisterMediaTypes) {
    if (!U32(0) || !arg(c,1) || !arg(c,2)) return 0x80070057u;
    for (u32 i=0;i<U32(0);i++) {
        u32 hr=media_type(c,wow_on?(char*)(u64)P(u32,1)[i]:P(char*,1)[i],P(u16,2)+i,true);
        if (hr) return hr;
    }
    return 0;
}
#define E(d,n) {#d,#n,s_##n,NULL}
const Api api_misc7[]={
    {"crypt32","CryptCreateAsyncHandle",s_async_unused,NULL},{"crypt32","CryptCloseAsyncHandle",s_async_unused,NULL},
    {"crypt32","CryptGetAsyncParam",s_async_unused,NULL},{"crypt32","CryptSetAsyncParam",s_async_unused,NULL},
    E(wintrust,CryptCATAdminResolveCatalogPath),
    E(credui,CredUIParseUserNameA),E(credui,CredUIParseUserNameW),
    E(rpcrt4,RpcSmEnableAllocate),E(rpcrt4,RpcSmDisableAllocate),E(rpcrt4,RpcSmAllocate),E(rpcrt4,RpcSmFree),
    E(rpcrt4,RpcSsAllocate),{"rpcrt4","RpcSsFree",s_RpcSmFree,NULL},
    {"rpcrt4","RpcSsEnableAllocate",s_RpcSmEnableAllocate,NULL},
    {"rpcrt4","RpcSsDisableAllocate",s_RpcSmDisableAllocate,NULL},
    E(urlmon,CompareSecurityIds),E(urlmon,IsAsyncMoniker),E(urlmon,RegisterMediaTypes),E(urlmon,FindMediaType),{0}
};
