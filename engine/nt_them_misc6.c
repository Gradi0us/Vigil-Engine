// Hàm lẻ A11, dùng lại các đối tượng và luồng COM của engine.
#include "nt_ext.h"
#include "nt_thieu.h"
#include <strings.h>
#include <pthread.h>
#include <netdb.h>
#include <arpa/inet.h>
#include <math.h>
#define F(n) static u64 m_##n(Cpu *c)
#define INVALID 0x80070057u
#define PTRERR 0x80004003u
#define MEMERR 0x8007000eu
#define CALL(d,n,...) guest_call(c,api_address(d,n),sizeof((u64[]){__VA_ARGS__})/8,(u64[]){__VA_ARGS__})
typedef struct { u16 type,pad[3]; u64 value,extra; } Value;
F(InitPropVariantFromFileTime) {
    if (!arg(c,0) || !arg(c,1)) return PTRERR;
    Value v={.type=64};
    memcpy(&v.value,P(void,0),8); *P(Value,1)=v; return 0;
}
static u32 store_prop(Cpu *c,bool write) {
    u32 key[5];
    if (!arg(c,0) || !arg(c,1) || !arg(c,2)) return PTRERR;
    u32 hr=com_call(P(void,1),3,1,(u64[]){(u64)key});
    if (hr) return hr;
    return com_call(P(void,0),write?6:5,2,(u64[]){(u64)key,arg(c,2)});
}
F(PSGetPropertyValue) { return store_prop(c,false); }
F(PSSetPropertyValue) { return store_prop(c,true); }
static u32 bag_write(Cpu *c,u16 type) {
    if (!arg(c,0) || !arg(c,1)) return PTRERR;
    Value v={.type=type,.value=type?arg(c,2):0};
    if (type==11) v.value=U32(2)?65535:0;
    if (type==8 && arg(c,2)) {
        v.value=CALL("oleaut32","SysAllocString",arg(c,2));
        if (!v.value) return MEMERR;
    }
    u32 hr=com_call(P(void,0),4,2,(u64[]){arg(c,1),(u64)&v});
    if (type==8 && v.value) CALL("oleaut32","SysFreeString",v.value);
    return hr;
}
static u32 bag_read(Cpu *c,u16 type,int bytes) {
    if (!arg(c,0) || !arg(c,1) || !arg(c,2)) return PTRERR;
    Value v={.type=type};
    u32 hr=com_call(P(void,0),3,3,(u64[]){arg(c,1),(u64)&v,0});
    if (!hr && v.type!=type) hr=CALL("oleaut32","VariantChangeType",(u64)&v,(u64)&v,0,type);
    if (!hr) {
        if (type==11) *P(u32,2)=(u16)v.value!=0;
        else if (type==8 && bytes==0) {
            size_t n=wlen((u16*)v.value);
            if (U32(3)<=n) hr=0x8007007au;
            else { if (n) memcpy(P(void,2),(void*)v.value,n*2); P(u16,2)[n]=0; }
        } else if (type==8 && bytes==-1) {
            size_t n=wlen((u16*)v.value);
            u16 *s=proc_alloc(2*n+2,true);
            if (!s) hr=MEMERR;
            else if (n) memcpy(s,(void*)v.value,n*2);
            *P(u16*,2)=s;
        } else { memcpy(P(void,2),&v.value,bytes); v.type=0; }
    }
    if (v.type) CALL("oleaut32","VariantClear",(u64)&v);
    return hr;
}
#define BAG(n,t,b) F(PSPropertyBag_Read##n) { return bag_read(c,t,b); } \
    F(PSPropertyBag_Write##n) { return bag_write(c,t); }
BAG(BOOL,11,4) BAG(SHORT,2,2) BAG(LONG,3,4) BAG(Int,3,4) BAG(DWORD,19,4)
BAG(ULONGLONG,21,8) BAG(BSTR,8,8) BAG(Str,8,0)
F(PSPropertyBag_ReadStrAlloc) { return bag_read(c,8,-1); }
F(PSPropertyBag_Delete) { return bag_write(c,0); }
F(PSPropertyBag_WriteUnknown) { return bag_write(c,13); }
F(PSPropertyBag_WriteStream) { return bag_write(c,13); }
typedef struct Entry { struct Entry *next; Value v; u16 name[]; } Entry;
typedef struct { u64 vt; _Atomic u32 ref; u32 count; Entry *first; } Named;
F(named_add) { return ++P(Named,0)->ref; }
F(named_qi) {
    static const Guid iid={0x71604b0f,0x97b0,0x4764,{0x85,0x77,0x2f,0x13,0xe9,0x8a,0x14,0x22}};
    static const Guid unk={0,0,0,{192,0,0,0,0,0,0,70}};
    if (!arg(c,2)) return PTRERR;
    *P(u64,2)=0;
    if (!arg(c,1) || (!guid_eq(&iid,P(Guid,1)) && !guid_eq(&unk,P(Guid,1)))) return 0x80004002u;
    *P(u64,2)=arg(c,0); m_named_add(c); return 0;
}
F(named_release) {
    Named *s=P(Named,0);
    u32 n=--s->ref;
    if (!n) {
        while (s->first) {
            Entry *e=s->first; s->first=e->next;
            CALL("ole32","PropVariantClear",(u64)&e->v); free(e);
        }
        free(s);
    }
    return n;
}
static u32 named_value(Cpu *c,bool set) {
    if (!arg(c,1) || !arg(c,2)) return PTRERR;
    Named *s=P(Named,0);
    Entry **p=&s->first;
    size_t n=wlen(P(u16,1));
    while (*p && (wlen((*p)->name)!=n || memcmp((*p)->name,P(void,1),2*n))) p=&(*p)->next;
    if (!set) {
        *P(Value,2)=(Value){0};
        return *p?CALL("ole32","PropVariantCopy",arg(c,2),(u64)&(*p)->v):0x80070490u;
    }
    Value v={0};
    u32 hr=CALL("ole32","PropVariantCopy",(u64)&v,arg(c,2));
    if (hr) return hr;
    if (!*p) {
        *p=calloc(1,sizeof(Entry)+2*n+2);
        if (!*p) { CALL("ole32","PropVariantClear",(u64)&v); return MEMERR; }
        memcpy((*p)->name,P(void,1),2*n); s->count++;
    } else CALL("ole32","PropVariantClear",(u64)&(*p)->v);
    (*p)->v=v; return 0;
}
F(named_get) { return named_value(c,false); }
F(named_set) { return named_value(c,true); }
F(named_count) {
    if (!arg(c,1)) return PTRERR;
    *P(u32,1)=P(Named,0)->count; return 0;
}
F(named_at) {
    if (!arg(c,2)) return PTRERR;
    Entry *e=P(Named,0)->first;
    for (u32 i=0;e && i<U32(1);i++) e=e->next;
    if (!e) return INVALID;
    *P(u64,2)=CALL("oleaut32","SysAllocString",(u64)e->name);
    return *P(u64,2)?0:MEMERR;
}
F(CreateNamedPropertyStore) {
    static const ApiFn methods[]={m_named_qi,m_named_add,m_named_release,m_named_get,m_named_set,m_named_count,m_named_at};
    if (!arg(c,0)) return PTRERR;
    Named *s=calloc(1,sizeof *s);
    *P(Named*,0)=s;
    if (!s) return MEMERR;
    s->ref=1; s->vt=com_vtable("INamedPropertyStore",methods,7);
    return 0;
}
F(MFConvertFromFP16Array) {
    if (!arg(c,0) || !arg(c,1)) return PTRERR;
    for (u32 i=0;i<U32(2);i++) {
        u16 h=P(u16,1)[i];
        u32 exp=(h>>10)&31,m=h&1023;
        float v=exp==31?(m?NAN:INFINITY):ldexpf(exp?1024+m:m,exp?(int)exp-25:-24);
        P(float,0)[i]=h&0x8000?-v:v;
    }
    return 0;
}
F(MFConvertToFP16Array) {
    if (!arg(c,0) || !arg(c,1)) return PTRERR;
    for (u32 i=0;i<U32(2);i++) {
        u32 bits;
        memcpy(&bits,P(float,1)+i,4);
        int e=(int)((bits>>23)&255)-112;
        u32 m=bits&0x7fffff,v;
        if (e>=31) v=e==143 && m?0x7e00:0x7c00;
        else if (e< -10) v=0;
        else {
            u32 shift=e<=0?14-e:13;
            if (e<=0) m|=0x800000;
            u32 round=(1u<<(shift-1))-1+((m>>shift)&1);
            v=(e>0?(u32)e*1024:0)+((m+round)>>shift);
        }
        P(u16,0)[i]=((bits>>16)&0x8000)|v;
    }
    return 0;
}
F(MFCalculateBitmapImageSize) {
    u32 *h=P(u32,0);
    if (!h || !arg(c,2)) return PTRERR;
    if (U32(1)<40 || h[0]<40 || h[0]>U32(1) || (i32)h[1]<=0 || !h[2]) return INVALID;
    u32 bpp=h[3]>>16;
    u64 height=llabs((i32)h[2]),size=h[5];
    bool known=h[4]==0 || h[4]==3;
    if (known) {
        if (!bpp || bpp>64) return INVALID;
        u64 pitch=(((u64)h[1]*bpp+31)/32)*4;
        if (pitch>0xffffffffu/height) return INVALID;
        size=pitch*height;
    } else if (h[4]==0x3231564e || h[4]==0x30323449 || h[4]==0x32315659) {
        known=true; size=(u64)h[1]*height*3/2;
    }
    if (size>0xffffffffu) return INVALID;
    *P(u32,2)=size;
    if (arg(c,3)) *P(u32,3)=known;
    return 0;
}
static u32 stream_io(void *stream,bool write,void *buf,u32 n) {
    u32 done=0;
    u32 hr=com_call(stream,write?4:3,3,(u64[]){(u64)buf,n,(u64)&done});
    if (hr>>31) return hr;
    return done==n?0:write?0x8003001du:0x8003001eu;
}
F(IStream_Copy) {
    if (!arg(c,0) || !arg(c,1)) return PTRERR;
    u64 got=0,wrote=0;
    return com_call(P(void,0),7,4,(u64[]){arg(c,1),U32(2),(u64)&got,(u64)&wrote});
}
F(IStream_WriteStr) {
    size_t n=wlen(P(u16,1));
    if (n>65535) return INVALID;
    u16 size=n;
    u32 hr=stream_io(P(void,0),true,&size,2);
    return hr || !size?hr:stream_io(P(void,0),true,P(void,1),2*size);
}
F(IStream_ReadStr) {
    if (!arg(c,0) || !arg(c,1)) return PTRERR;
    *P(u64,1)=0;
    u16 n;
    u32 hr=stream_io(P(void,0),false,&n,2);
    if (hr || !n) return hr;
    u16 *p=proc_alloc(n*2+2,true);
    if (!p) return MEMERR;
    hr=stream_io(P(void,0),false,p,n*2);
    if (hr) proc_free(p); else *P(u16*,1)=p;
    return hr;
}
F(IStream_WritePidl) {
    u8 *p=P(u8,1);
    u32 len=0;
    if (p) for (;;) {
        u16 size; memcpy(&size,p+len,2);
        if (!size) { len+=2; break; }
        if (size<2 || size>65533-len) return INVALID;
        len+=size;
    }
    u16 n=len;
    u32 hr=stream_io(P(void,0),true,&n,2);
    return hr || !n?hr:stream_io(P(void,0),true,p,n);
}
F(IStream_ReadPidl) {
    if (!arg(c,1)) return PTRERR;
    *P(u64,1)=0;
    u16 n;
    u32 hr=stream_io(P(void,0),false,&n,2);
    if (hr || !n) return hr;
    u8 *p=proc_alloc(n,false);
    if (!p) return MEMERR;
    hr=stream_io(P(void,0),false,p,n);
    if (!hr) {
        u32 k=0;
        for (;;) {
            u16 size=0;
            if (k+2<=n) memcpy(&size,p+k,2);
            if (!size) { if (k+2!=n) hr=INVALID; break; }
            if (size<2 || k+size>n) { hr=INVALID; break; }
            k+=size;
        }
    }
    if (hr) proc_free(p); else *P(u8*,1)=p;
    return hr;
}

// DriverProc chạy trong tiến trình khách. Chỉ nhận tên DLL tường minh.
typedef struct Driver { struct Driver *next; u64 module,fn,id; u32 refs; bool closing; } Driver;
static Driver *drivers;
static pthread_mutex_t driver_lock=PTHREAD_MUTEX_INITIALIZER;
static Driver *driver_get(u64 h,bool close) {
    pthread_mutex_lock(&driver_lock);
    Driver *d=drivers;
    while (d && (u64)d!=h) d=d->next;
    if (d && !d->closing && (!close || !d->refs)) { d->refs++; d->closing=close; }
    else d=NULL;
    pthread_mutex_unlock(&driver_lock);
    return d;
}
static void driver_drop(Driver *d) {
    pthread_mutex_lock(&driver_lock); d->refs--; pthread_mutex_unlock(&driver_lock);
}
static u64 message(Cpu *c,Driver *d,u32 msg,u64 a,u64 b) {
    return guest_call(c,d->fn,5,(u64[]){d->id,(u64)d,msg,a,b});
}
F(OpenDriver) {
    if (!arg(c,0) || arg(c,1)) {
        if (arg(c,1)) missing_event(c,"winmm","OpenDriver section");
        return 0;
    }
    u64 mod=CALL("kernel32","LoadLibraryW",arg(c,0));
    if (!mod) return 0;
    u64 fn=CALL("kernel32","GetProcAddress",mod,(u64)"DriverProc");
    Driver *d=fn?calloc(1,sizeof *d):NULL;
    if (d) {
        d->module=mod; d->fn=fn;
        if (message(c,d,1,0,0)) {
            message(c,d,2,0,0);
            d->id=message(c,d,3,0,arg(c,2));
            if (d->id) {
                pthread_mutex_lock(&driver_lock);
                d->next=drivers; drivers=d;
                pthread_mutex_unlock(&driver_lock);
                return (u64)d;
            }
            message(c,d,5,0,0); message(c,d,6,0,0);
        }
        free(d);
    }
    CALL("kernel32","FreeLibrary",mod); return 0;
}
F(SendDriverMessage) {
    Driver *d=driver_get(arg(c,0),false);
    if (!d) return 0;
    u64 result=message(c,d,U32(1),arg(c,2),arg(c,3));
    driver_drop(d); return result;
}
F(GetDriverModuleHandle) {
    Driver *d=driver_get(arg(c,0),false);
    if (!d) return 0;
    u64 mod=d->module; driver_drop(d); return mod;
}
F(CloseDriver) {
    Driver *d=driver_get(arg(c,0),true);
    if (!d) return 0;
    u64 result=message(c,d,4,arg(c,1),arg(c,2));
    d->id=0; message(c,d,5,0,0); message(c,d,6,0,0);
    pthread_mutex_lock(&driver_lock);
    Driver **p=&drivers;
    while (*p!=d) p=&(*p)->next;
    *p=d->next;
    pthread_mutex_unlock(&driver_lock);
    CALL("kernel32","FreeLibrary",d->module); free(d); return result;
}
F(DefDriverProc) { return U32(2)>=1 && U32(2)<=6; }
F(mciDriverNotify) { return CALL("user32","PostMessageW",arg(c,0),0x3b9,U32(2),U32(1)); }
F(mciExecute) {
    const char *cmd=P(char,0);
    if (!cmd) return 0;
    if (!strcasecmp(cmd,"stop all") || !strcasecmp(cmd,"close all"))
        return CALL("winmm","PlaySoundA",0,0,0);
    if (strncasecmp(cmd,"play ",5)) { missing_event(c,"winmm","mciExecute command"); return 0; }
    const char *s=cmd+5;
    while (*s==' ') s++;
    bool quoted=*s=='"';
    if (quoted) s++;
    size_t n=strcspn(s,quoted?"\"":" ");
    if (!n || (quoted && !s[n])) return 0;
    const char *options=s+n+quoted;
    while (*options==' ') options++;
    if (*options && strcasecmp(options,"wait")) { missing_event(c,"winmm","mciExecute flags"); return 0; }
    char *path=malloc(n+1);
    if (!path) return 0;
    memcpy(path,s,n); path[n]=0;
    u64 ok=CALL("winmm","PlaySoundA",(u64)path,0,*options?0x20002:0x20003);
    free(path); return ok;
}
F(GetAdapterOrderMap) {
    u32 size=0;
    CALL("iphlpapi","GetIfTable",0,(u64)&size,0);
    if (size<4) return 0;
    u8 *table=malloc(size);
    if (!table) return 0;
    if (CALL("iphlpapi","GetIfTable",(u64)table,(u64)&size,0)) { free(table); return 0; }
    u32 n=*(u32*)table;
    u32 *out=proc_alloc(4ull+4ull*n,false);
    if (out) {
        out[0]=n;
        for (u32 i=0;i<n;i++) memcpy(out+1+i,table+516+i*860,4);
    }
    free(table); return (u64)out;
}
static pthread_mutex_t services=PTHREAD_MUTEX_INITIALIZER;
static u32 service_name(Cpu *c,bool wide,bool to_name) {
    if (!arg(c,0) || !arg(c,1)) { set_err(c,10014); return ~0u; }
    Guid id={0,0,0,{192,0,0,0,0,0,0,70}};
    char name[256];
    u32 error=10109;
    pthread_mutex_lock(&services);
    if (to_name) {
        Guid *in=P(Guid,0);
        id.a=in->a;
        u32 proto=id.a>>16;
        if ((proto==9 || proto==10) && guid_eq(&id,in)) {
            struct servent *s=getservbyport(htons((u16)id.a),proto==9?"tcp":"udp");
            if (s) {
                size_t n=strlen(s->s_name)+1;
                if (n*(wide?2:1)>U32(2)) error=10014;
                else {
                    if (wide) a2w(s->s_name,-1,P(u16,1),n); else memcpy(P(void,1),s->s_name,n);
                    error=0;
                }
            }
        }
    } else {
        if (wide) w2a(P(u16,0),-1,name,sizeof name);
        const char *n=wide?name:P(char,0);
        struct servent *s=getservbyname(n,"tcp");
        if (!s) s=getservbyname(n,"udp");
        if (s) {
            id.a=(!strcmp(s->s_proto,"tcp")?0x90000:0xa0000)|ntohs(s->s_port);
            *P(Guid,1)=id; error=0;
        }
    }
    pthread_mutex_unlock(&services);
    if (error) { set_err(c,error); return ~0u; }
    return 0;
}
F(GetTypeByNameA) { return service_name(c,false,false); }
F(GetTypeByNameW) { return service_name(c,true,false); }
F(GetNameByTypeA) { return service_name(c,false,true); }
F(GetNameByTypeW) { return service_name(c,true,true); }
F(SymEnumSym) { return CALL("dbghelp","SymEnumSymbols",arg(c,0),arg(c,1),0,arg(c,2),arg(c,3)); }
// Mỗi danh sách dừng ở usage 0 hoặc cuối bộ đệm.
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
F(no_hid) { set_err(c,6); return 0; }
F(SHRegGetValueFromHKCUHKLM) {
    u32 *size=P(u32,5),cap=size?*size:0;
    for (u64 key=0xffffffff80000001ull;;key++) {
        u32 err=CALL("advapi32","RegGetValueW",key,arg(c,0),arg(c,1),U32(2),arg(c,3),arg(c,4),arg(c,5));
        if ((err!=2 && err!=3) || key==0xffffffff80000002ull) return err;
        if (size) *size=cap;
    }
}
F(SHRegGetBoolValueFromHKCUHKLM) {
    return CALL("shlwapi","SHRegGetBoolUSValueW",arg(c,0),arg(c,1),0,U32(2));
}
F(PathIsSlowA) {
    char *s=P(char,0);
    return s && s[0]=='\\' && s[1]=='\\' && s[2] && s[2]!='?' && s[2]!='.';
}
F(PathIsSlowW) {
    u16 *s=P(u16,0);
    return s && s[0]=='\\' && s[1]=='\\' && s[2] && s[2]!='?' && s[2]!='.';
}
#define API_ROW(d,n) {#d,#n,m_##n,NULL}
#define PS(n) API_ROW(propsys,n)
#define PAIR(n) PS(PSPropertyBag_Read##n),PS(PSPropertyBag_Write##n)
#define MM(n) API_ROW(winmm,n)
#define SH(n) API_ROW(shlwapi,n)
#define SERVICE(n) API_ROW(mswsock,n)
const Api api_misc6[]={
    PS(InitPropVariantFromFileTime),PS(PSGetPropertyValue),PS(PSSetPropertyValue),
    PAIR(BOOL),PAIR(SHORT),PAIR(LONG),PAIR(Int),PAIR(DWORD),PAIR(ULONGLONG),PAIR(BSTR),PAIR(Str),
    PS(PSPropertyBag_Delete),PS(PSPropertyBag_ReadStrAlloc),PS(PSPropertyBag_WriteStream),PS(PSPropertyBag_WriteUnknown),
    API_ROW(mf,CreateNamedPropertyStore),API_ROW(mfplat,MFCalculateBitmapImageSize),
    API_ROW(mfplat,MFConvertFromFP16Array),API_ROW(mfplat,MFConvertToFP16Array),
    MM(OpenDriver),MM(CloseDriver),MM(SendDriverMessage),MM(DefDriverProc),MM(GetDriverModuleHandle),
    {"winmm","DrvGetModuleHandle",m_GetDriverModuleHandle,NULL},MM(mciDriverNotify),MM(mciExecute),
    SERVICE(GetTypeByNameA),SERVICE(GetTypeByNameW),SERVICE(GetNameByTypeA),SERVICE(GetNameByTypeW),
    API_ROW(iphlpapi,GetAdapterOrderMap),API_ROW(dbghelp,SymEnumSym),
    API_ROW(hid,HidP_UsageListDifference),
    {"hid","HidD_GetConfiguration",m_no_hid,NULL},{"hid","HidD_SetConfiguration",m_no_hid,NULL},
    {"hid","HidD_GetMsGenreDescriptor",m_no_hid,NULL},
    SH(SHRegGetValueFromHKCUHKLM),SH(SHRegGetBoolValueFromHKCUHKLM),
    SH(IStream_Copy),SH(IStream_ReadStr),SH(IStream_WriteStr),SH(IStream_ReadPidl),SH(IStream_WritePidl),
    API_ROW(shell32,PathIsSlowA),API_ROW(shell32,PathIsSlowW),{0}
};
