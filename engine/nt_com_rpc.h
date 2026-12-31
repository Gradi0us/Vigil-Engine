// RPC noi bo: dau goi co kich thuoc co dinh, du lieu NDR little endian.
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/time.h>
extern bool thread_start_host(void (*)(void *),void *);
static const Guid dispatch_id={0x20400,0,0,{192,0,0,0,0,0,0,70}};
typedef struct { Var *args; i32 *named; u32 count,names; } DispArgs;
typedef struct { u16 type[15],out; int count; bool dual; } Signature;
static bool type_signature(const Guid *,int,Signature *);
enum { RPC_MAX=32768, RPC_DROP=100, RPC_GET=101, RPC_CLASS=102 };
#define RPC_LOST 0x80010108u
typedef struct {
    Moved ref;
    Guid iid, reserved;
    u32 op,hr,n,lcid,flags,id,count,names;
    u64 offset;
    u8 data[RPC_MAX];
} Packet;
typedef struct Entry {
    struct Entry *next;
    Moved ref;
    void *obj;
    void *identity; // canonical IUnknown, valid while obj holds its reference
    unsigned busy;
    bool removed;
} Entry;
MUTEX(rpc_mu);
static Entry *objects;
static u64 serial;
static int listener=-1;
static void serve(void *);
static int endpoint(u32 pid,const Guid *cls,bool listen_here) {
    struct stat st;
    if (stat(vg_root,&st)) return -1;
    struct sockaddr_un a={.sun_family=AF_UNIX};
    char id[40]="";
    if (cls) guid_text(cls,id);
    int n=snprintf(a.sun_path+1,sizeof a.sun_path-1,"vg.%u.%llx.%llx.%u.%s",getuid(),
        (unsigned long long)st.st_dev,(unsigned long long)st.st_ino,pid,id);
    if (n<=0 || (size_t)n>=sizeof a.sun_path-1) return -1;
    socklen_t size=offsetof(struct sockaddr_un,sun_path)+1+n;
    int fd=socket(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC,0);
    if (fd<0) return -1;
    struct timeval timeout={15,0};
    if (setsockopt(fd,SOL_SOCKET,SO_SNDTIMEO,&timeout,sizeof timeout)) { close(fd); return -1; }
    if (listen_here) {
        if (!bind(fd,(void *)&a,size) && !listen(fd,16) && thread_start_host(serve,(void *)(intptr_t)fd)) return fd;
    } else if (!connect(fd,(void *)&a,size)) {
        struct ucred peer;
        socklen_t len=sizeof peer;
        if (!getsockopt(fd,SOL_SOCKET,SO_PEERCRED,&peer,&len) && peer.uid==getuid() &&
            (!pid || pid==(u32)peer.pid)) return fd;
    }
    close(fd);
    return -1;
}
static u32 export_ref(void *obj,const Guid *iid,u32 flags,Moved *out) {
    Entry *e=calloc(1,sizeof *e);
    if (!e) return E_OUTOFMEMORY;
    // IUnknown can differ from the exported tear-off. Never invoke guest
    // callbacks under rpc_mu. The existing interface keeps the identity live.
    if (guid_eq(iid,&IID_IUnknown)) e->identity=obj;
    else {
        u32 hr=com_qi(obj,&IID_IUnknown,&e->identity);
        if (hr || !e->identity) { free(e); return hr ? hr : E_NOINTERFACE; }
        com_release(e->identity);
    }
    LOCK(rpc_mu);
    if (listener<0) listener=endpoint(getpid(),NULL,true);
    if (listener<0) { UNLOCK(rpc_mu); free(e); return E_FAIL; }
    e->ref=*out=(Moved){MOVED,flags,getpid(),0,++serial,*iid};
    e->obj=obj; e->next=objects; objects=e;
    UNLOCK(rpc_mu);
    return 0;
}
static Entry *pin(const Moved *r,bool remove) {
    LOCK(rpc_mu);
    Entry **p=&objects;
    while (*p && memcmp(&(*p)->ref,r,sizeof *r)) p=&(*p)->next;
    Entry *e=*p;
    if (e) {
        e->busy++;
        if (remove) { *p=e->next; e->removed=true; }
    }
    UNLOCK(rpc_mu);
    return e;
}
static void unpin(Entry *e) {
    LOCK(rpc_mu);
    bool dispose=!--e->busy && e->removed;
    UNLOCK(rpc_mu);
    if (dispose) { com_release(e->obj); free(e); }
}
static u32 disconnect_exports(void *obj) {
    void *identity=NULL;
    u32 hr=com_qi(obj,&IID_IUnknown,&identity);
    if (hr || !identity) return hr ? hr : E_NOINTERFACE;
    Entry *retired=NULL;
    LOCK(rpc_mu);
    for (Entry **link=&objects; *link;) {
        Entry *e=*link;
        if (e->identity!=identity) { link=&e->next; continue; }
        *link=e->next;
        e->removed=true;
        // Last unpin owns release for an in-flight call.
        if (!e->busy) { e->next=retired; retired=e; }
    }
    UNLOCK(rpc_mu);
    while (retired) {
        Entry *e=retired;
        retired=e->next;
        com_release(e->obj);
        free(e);
    }
    com_release(identity);
    return S_OK;
}
static bool receive_packet(int fd,Packet *p) {
    struct timeval timeout={15,0};
    setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&timeout,sizeof timeout);
    ssize_t n=recv(fd,p,sizeof *p,MSG_TRUNC);
    return n>=(ssize_t)offsetof(Packet,data) && p->n<=RPC_MAX && (size_t)n==offsetof(Packet,data)+p->n;
}
static bool transmit(int fd,Packet *p) {
    size_t n=offsetof(Packet,data)+p->n;
    return p->n<=RPC_MAX && send(fd,p,n,MSG_NOSIGNAL)==(ssize_t)n;
}
static u32 exchange(Packet *p,int fd) {
    if (fd<0) return RPC_LOST;
    bool ok=transmit(fd,p) && receive_packet(fd,p);
    close(fd);
    return ok?p->hr:RPC_LOST;
}
static u32 request(Packet *p) { return exchange(p,endpoint(p->ref.pid,NULL,false)); }
static u32 drop_ref(const Moved *r) {
    if (r->pid!=(u32)getpid()) {
        Packet p={.ref=*r,.op=RPC_DROP};
        return request(&p);
    }
    Entry *e=pin(r,true);
    if (!e) return RPC_LOST;
    unpin(e);
    return 0;
}
typedef struct { u64 vt; _Atomic u32 refs; Moved ref; } Proxy;
static u32 make_proxy(const Moved *,void **);
static u32 import_ref(const Moved *r,const Guid *iid,void **out) {
    *out=NULL;
    if (r->pid==(u32)getpid()) {
        Entry *e=pin(r,!(r->flags&1));
        if (!e) return 0x800401fdu; // CO_E_OBJNOTCONNECTED
        u32 hr=com_qi(e->obj,iid,out);
        unpin(e);
        return hr;
    }
    Packet p={.ref=*r,.op=RPC_GET,.iid=*iid};
    u32 hr=request(&p);
    if (!hr) hr=make_proxy(&p.ref,out);
    return hr;
}
static bool encode_value(Packet *p,const Var *v) {
    u32 n=v->vt==VT_BSTR?bstr_bytes(v->q):0;
    if (p->n>RPC_MAX-16 || n>RPC_MAX-16-p->n || v->vt>23 ||
        v->vt==9 || v->vt==12 || v->vt==13 || v->vt==14 || v->vt==15) return false;
    u64 tag=v->vt, value=v->vt==VT_BSTR?n:v->q;
    memcpy(p->data+p->n,&tag,8);
    memcpy(p->data+p->n+8,&value,8);
    if (n) memcpy(p->data+p->n+16,(void *)v->q,n);
    p->n+=16+((n+7)&~7u);
    return true;
}
static bool decode_value(Packet *p,u32 *pos,Var *v) {
    if (*pos>p->n || p->n-*pos<16) return false;
    u64 tag,value;
    memcpy(&tag,p->data+*pos,8);
    memcpy(&value,p->data+*pos+8,8);
    *pos+=16;
    if (tag>23 || tag==9 || tag==12 || tag==13 || tag==14 || tag==15) return false;
    if (tag==VT_BSTR) {
        if (value>p->n-*pos || (value&1)) return false;
        u64 str=bstr_new(p->data+*pos,value);
        if (!str) return false;
        *pos+=(value+7)&~7ull;
        value=str;
    }
    *v=(Var){.vt=tag,.q=value};
    return true;
}
static u32 stub(void *obj,const Guid *iid,Packet *p) {
    u32 op=p->op;
    if (guid_eq(iid,&IID_IClassFactory) && op==4) return com_call(obj,4,1,(u64[]){p->flags});
    if (guid_eq(iid,&IID_IStream)) {
        if (op==5) return com_call(obj,5,3,(u64[]){p->offset,p->flags,(u64)&p->offset});
        if (op==6) return com_call(obj,6,1,&p->offset);
        if (op==8) return com_call(obj,8,1,(u64[]){p->flags});
        if (op==9) return com_call(obj,9,0,NULL);
        if (op==10 || op==11) {
            u64 length;
            if (p->n!=sizeof length) return E_INVALIDARG;
            memcpy(&length,p->data,sizeof length);
            p->n=0;
            return com_call(obj,op,3,(u64[]){p->offset,length,p->flags});
        }
        if (op==12) {
            u64 stat[10]={0};
            u32 hr=com_call(obj,12,2,(u64[]){(u64)stat,1});
            stat[0]=0; // STATFLAG_NONAME: không truyền con trỏ qua tiến trình.
            p->n=hr?0:sizeof stat;
            memcpy(p->data,stat,p->n);
            return hr;
        }
        if ((op!=3 && op!=4) || p->count>RPC_MAX || (op==4 && p->n!=p->count)) return E_INVALIDARG;
        u32 got=0,hr=com_call(obj,op,3,(u64[]){(u64)p->data,p->count,(u64)&got});
        if (got>p->count) return E_FAIL;
        p->n=op==3?got:0; p->count=got;
        return hr;
    }
    Signature sig={0};
    bool dispatch=guid_eq(iid,&dispatch_id);
    if (!dispatch && !type_signature(iid,op,&sig)) return E_NOINTERFACE;
    dispatch|=sig.dual && op<7;
    if (dispatch && op==3) return com_call(obj,3,1,(u64[]){(u64)&p->count});
    if (p->count>15 || p->names>p->count) return E_INVALIDARG;
    if (dispatch && op==5) {
        u16 *names[15]; i32 ids[15]={0};
        u32 at=0;
        for (u32 j=0;j<p->count;j++) {
            names[j]=(u16 *)(p->data+at);
            while (at+2<=p->n && (p->data[at]||p->data[at+1])) at+=2;
            if (at+2>p->n) return E_INVALIDARG;
            at+=2;
        }
        u32 hr=com_call(obj,5,5,(u64[]){(u64)&p->reserved,(u64)names,p->count,p->lcid,(u64)ids});
        p->n=p->count*4; memcpy(p->data,ids,p->n);
        return hr;
    }
    if (dispatch && op!=6) return E_NOTIMPL;
    if (!dispatch && (sig.count!=(int)p->count || op<3)) return E_INVALIDARG;
    Var args[15]={0},result={0};
    u64 a[15]={0};
    i32 named[15]={0};
    u32 pos=p->names*4,hr=E_INVALIDARG;
    if (pos>p->n) return hr;
    memcpy(named,p->data,pos);
    for (u32 j=0;j<p->count;j++) {
        if (!decode_value(p,&pos,args+j) || (!dispatch && args[j].vt!=sig.type[j])) goto end;
        a[j]=args[j].q;
    }
    if (dispatch) {
        DispArgs d={args,named,p->count,p->names};
        u64 ex[8]={0};
        hr=com_call(obj,6,8,(u64[]){p->id,(u64)&p->reserved,p->lcid,p->flags,(u64)&d,(u64)&result,(u64)ex,(u64)&p->id});
        bstr_free(ex[1]); bstr_free(ex[2]); bstr_free(ex[3]);
    } else {
        if (sig.out) { result.vt=sig.out; a[sig.count]=(u64)&result.q; }
        hr=com_call(obj,op,sig.count+!!sig.out,a);
    }
    p->n=0;
    if (!(hr>>31) && !encode_value(p,&result)) hr=E_NOTIMPL;
end:
    for (int j=0;j<15;j++) var_clear(args+j);
    var_clear(&result);
    return hr;
}
static u32 handle_packet(int fd,Packet *p,bool *published) {
    void *obj=NULL;
    u32 hr=0;
    if (p->op==RPC_CLASS) {
        LOCK(class_mu);
        for (Reg *r=regs;r;r=r->next) if (r->fd==fd && !(r->flags&4)) {
            atomic_fetch_add(&r->refs,1);
            if (!(r->flags&3)) r->flags|=4;
            UNLOCK(class_mu);
            hr=com_qi(r->factory,&p->iid,&obj);
            reg_put(r);
            goto publish;
        }
        UNLOCK(class_mu);
        return REGDB_E_CLASSNOTREG;
    }
    if (fd!=listener || p->ref.pid!=(u32)getpid()) return E_INVALIDARG;
    if (p->op==RPC_DROP) return drop_ref(&p->ref);
    Entry *e=pin(&p->ref,p->op==RPC_GET && !(p->ref.flags&1));
    if (!e) return p->op==RPC_GET ? 0x800401fdu : RPC_LOST;
    if (!p->op || p->op==RPC_GET) hr=com_qi(e->obj,&p->iid,&obj);
    else if (p->op==13 && guid_eq(&e->ref.iid,&IID_IStream)) {
        p->iid=IID_IStream;
        hr=com_call(e->obj,13,1,(u64[]){(u64)&obj});
    }
    else if (p->op==3 && guid_eq(&e->ref.iid,&IID_IClassFactory))
        hr=com_call(e->obj,3,3,(u64[]){0,(u64)&p->iid,(u64)&obj});
    else {
        hr=stub(e->obj,&e->ref.iid,p);
        unpin(e);
        return hr;
    }
    unpin(e);
publish:
    if (!hr) {
        if (!obj) return E_FAIL;
        hr=export_ref(obj,&p->iid,0,&p->ref);
        if (hr) com_release(obj);
        else *published=true;
    }
    return hr;
}
static void serve(void *ctx) {
    int fd=(intptr_t)ctx;
    for (;;) {
        int client=accept4(fd,NULL,NULL,SOCK_CLOEXEC);
        if (client<0) { if (errno==EINTR) continue; break; }
        struct ucred peer;
        socklen_t n=sizeof peer;
        Packet p={0};
        if (!getsockopt(client,SOL_SOCKET,SO_PEERCRED,&peer,&n) && peer.uid==getuid() && receive_packet(client,&p)) {
            bool published=false;
            p.hr=handle_packet(fd,&p,&published);
            if (p.hr==E_NOTIMPL) log_api("COM RPC: slot %u",p.op);
            if (!transmit(client,&p) && published) drop_ref(&p.ref);
        }
        close(client);
    }
    close(fd);
}
static u32 proxy_method(Cpu *c,u32 op) {
    Proxy *o=P(Proxy,0);
    Packet p={.op=op,.ref=o->ref};
    const Guid *iid=&o->ref.iid;
    if (!op || (op==3 && guid_eq(iid,&IID_IClassFactory))) {
        if (op && arg(c,1)) return CLASS_E_NOAGGREGATION;
        void **out=P(void *,op?3:2);
        if (!out || !arg(c,op?2:1)) return E_POINTER;
        *out=NULL;
        p.iid=*P(Guid,op?2:1);
        if (!op && guid_eq(iid,&p.iid)) { atomic_fetch_add(&o->refs,1); *out=o; return 0; }
        u32 hr=request(&p);
        return hr?hr:make_proxy(&p.ref,out);
    }
    if (guid_eq(iid,&IID_IClassFactory)) { p.flags=U32(1); return request(&p); }
    if (guid_eq(iid,&IID_IStream)) {
        if (op==3 || op==4) {
            u32 total=0,hr=0;
            if (!arg(c,1) && U32(2)) return E_POINTER;
            while (total<U32(2)) {
                u32 n=U32(2)-total;
                if (n>RPC_MAX) n=RPC_MAX;
                p.ref=o->ref; p.op=op; p.count=n; p.n=op==4?n:0;
                if (op==4) memcpy(p.data,P(u8,1)+total,n);
                hr=request(&p);
                if (hr>>31) break;
                if (p.count>n || (op==3 && p.n!=p.count)) return E_FAIL;
                if (op==3) memcpy(P(u8,1)+total,p.data,p.count);
                total+=p.count;
                if (hr || p.count<n) break;
            }
            if (arg(c,3)) *P(u32,3)=total;
            return hr;
        }
        if (op==13) {
            void **out=P(void *,1);
            if (!out) return E_POINTER;
            *out=NULL;
            u32 hr=request(&p);
            return hr?hr:make_proxy(&p.ref,out);
        }
        if (op==12) {
            if (!arg(c,1)) return E_POINTER;
            if (U32(2)!=1) return E_NOTIMPL;
            u32 hr=request(&p);
            if (hr) return hr;
            if (p.n!=80) return E_FAIL;
            memcpy(P(void,1),p.data,80);
            *P(u64,1)=0;
            return S_OK;
        }
        if (op==9) return request(&p);
        if (op==10 || op==11) {
            u64 length=arg(c,2);
            p.offset=arg(c,1); p.flags=U32(3); p.n=sizeof length;
            memcpy(p.data,&length,sizeof length);
            return request(&p);
        }
        if (op!=5 && op!=6 && op!=8) { log_api("IStream RPC %u",op); return E_NOTIMPL; }
        p.offset=arg(c,1); p.flags=op==5?U32(2):U32(1);
        u32 hr=request(&p);
        if (!hr && op==5 && arg(c,3)) *P(u64,3)=p.offset;
        return hr;
    }
    Signature sig={0};
    bool dispatch=guid_eq(iid,&dispatch_id);
    if (!dispatch && !type_signature(iid,op,&sig)) return E_NOTIMPL;
    dispatch|=sig.dual && op<7;
    if (dispatch && op==3) {
        if (!arg(c,1)) return E_POINTER;
        u32 hr=request(&p); *P(u32,1)=p.count; return hr;
    }
    if (dispatch && op==5) {
        p.count=U32(3); p.lcid=U32(4);
        if (p.count>15 || !arg(c,2) || !arg(c,5)) return E_INVALIDARG;
        for (u32 j=0;j<p.count;j++) {
            u16 *name=P(u16 *,2)[j];
            if (!name) return E_INVALIDARG;
            size_t n=2*(wlen(name)+1);
            if (n>RPC_MAX-p.n) return E_INVALIDARG;
            memcpy(p.data+p.n,name,n); p.n+=n;
        }
        u32 count=p.count,hr=request(&p);
        if (p.n==count*4) memcpy(P(void,5),p.data,p.n);
        else if (!hr) return E_FAIL;
        return hr;
    }
    if (dispatch) {
        if (op!=6) { log_api("IDispatch RPC %u",op); return E_NOTIMPL; }
        DispArgs *d=P(DispArgs,5);
        if (!d || d->count>15 || d->names>d->count || (d->count&&!d->args) || (d->names&&!d->named)) return E_INVALIDARG;
        p.id=U32(1); p.lcid=U32(3); p.flags=U32(4);
        p.count=d->count; p.names=d->names; p.n=d->names*4;
        if (p.n) memcpy(p.data,d->named,p.n);
        for (u32 i=0;i<d->count;i++) if (!encode_value(&p,d->args+i)) return DISP_E_TYPEMISMATCH;
    } else {
        p.count=sig.count;
        for (int i=0;i<sig.count;i++)
            if (!encode_value(&p,&(Var){.vt=sig.type[i],.q=arg(c,i+1)})) return DISP_E_TYPEMISMATCH;
    }
    u32 hr=request(&p),pos=0;
    if (hr>>31) {
        if (dispatch && hr==DISP_E_TYPEMISMATCH && arg(c,8)) *P(u32,8)=p.id;
        return hr;
    }
    Var result={0};
    if (!decode_value(&p,&pos,&result)) return E_FAIL;
    if (dispatch && arg(c,6)) *P(Var,6)=result;
    else if (!dispatch && sig.out && result.vt==sig.out && arg(c,sig.count+1))
        memcpy(P(void,sig.count+1),&result.q,sig.out==8||sig.out==20||sig.out==21?8:sig.out==2||sig.out==11?2:4);
    else var_clear(&result);
    return hr;
}
F(proxy_add) { return atomic_fetch_add(&P(Proxy,0)->refs,1)+1; }
F(proxy_release) {
    Proxy *o=P(Proxy,0);
    u32 n=atomic_fetch_sub(&o->refs,1)-1;
    if (!n) { drop_ref(&o->ref); free(o); }
    return n;
}
#define RPC_FN(n) F(proxy##n) { return proxy_method(c,n); }
RPC_FN(0) RPC_FN(3) RPC_FN(4) RPC_FN(5) RPC_FN(6) RPC_FN(7) RPC_FN(8)
RPC_FN(9) RPC_FN(10) RPC_FN(11) RPC_FN(12) RPC_FN(13) RPC_FN(14) RPC_FN(15)
#undef RPC_FN
static u32 make_proxy(const Moved *r,void **out) {
    static const ApiFn methods[]={f_proxy0,f_proxy_add,f_proxy_release,f_proxy3,f_proxy4,f_proxy5,f_proxy6,
        f_proxy7,f_proxy8,f_proxy9,f_proxy10,f_proxy11,f_proxy12,f_proxy13,f_proxy14,f_proxy15};
    Signature sig={0};
    if (!guid_eq(&r->iid,&IID_IUnknown) && !guid_eq(&r->iid,&IID_IClassFactory) &&
        !guid_eq(&r->iid,&IID_IStream) && !guid_eq(&r->iid,&dispatch_id) && !type_signature(&r->iid,-1,&sig)) {
        log_api("COM: IID %08x",r->iid.a); drop_ref(r); return E_NOINTERFACE;
    }
    Proxy *o=calloc(1,sizeof *o);
    if (!o) { drop_ref(r); return E_OUTOFMEMORY; }
    o->vt=com_vtable("Proxy",methods,16); o->ref=*r; atomic_init(&o->refs,1);
    *out=o;
    return 0;
}
static u32 local_server(const Guid *cls,const Guid *iid,u64 *out) {
    int fd=endpoint(0,cls,false);
    if (fd<0) {
        char key[128],id[40];
        guid_text(cls,id);
        snprintf(key,sizeof key,"0 CLSID\\%s\\LocalServer32",id);
        char *line=reg_text(key,NULL);
        if (!line) return REGDB_E_CLASSNOTREG;
        char *exe=reg_text(key,"ServerExecutable"), *cmd=NULL;
        int e=asprintf(&cmd,"%s -Embedding",line)<0 || proc_run(exe,cmd,NULL,1,false,NULL,NULL);
        free(cmd); free(exe); free(line);
        if (e) return 0x80080005u;
        for (int i=0;i<1200 && fd<0;i++) { usleep(50000); fd=endpoint(0,cls,false); }
        if (fd<0) return 0x80080005u;
    }
    Packet p={.op=RPC_CLASS,.iid=*iid};
    u32 hr=exchange(&p,fd);
    void *obj=NULL;
    if (!hr) hr=make_proxy(&p.ref,&obj);
    *out=(u64)obj;
    return hr;
}
