typedef struct {
    u64 vt;
    _Atomic u32 refs;
    Guid id;
    bool cls, item;
    u16 name[];
} Moniker;
static const Guid IID_IPersistFile;
F(mk_add) { return atomic_fetch_add(&P(Moniker,0)->refs,1)+1; }
F(mk_release) {
    Moniker *m=P(Moniker,0);
    u32 n=atomic_fetch_sub(&m->refs,1)-1;
    if (!n) free(m);
    return n;
}
F(mk_qi) {
    const Guid *g=P(Guid,1);
    if (!g || !arg(c,2)) return E_POINTER;
    *P(u64,2)=0;
    Guid id=IID_IUnknown;
    id.a=g->a;
    if (!guid_eq(g,&id) || (id.a && id.a!=15 && id.a!=0x109 && id.a!=0x10c)) return E_NOINTERFACE;
    *P(u64,2)=arg(c,0); f_mk_add(c); return 0;
}
F(mk_class) {
    if (!arg(c,1)) return E_POINTER;
    Guid id=IID_IUnknown;
    id.a=P(Moniker,0)->cls?0x31a:P(Moniker,0)->item?0x304:0x303;
    *P(Guid,1)=id;
    return 0;
}
F(mk_display) {
    if (!arg(c,3)) return E_POINTER;
    u16 *name=P(Moniker,0)->name;
    size_t n=(wlen(name)+1)*2;
    void *out=proc_alloc(n,false);
    if (!out) return E_OUTOFMEMORY;
    memcpy(out,name,n); *P(void *,3)=out;
    return 0;
}
F(mk_kind) {
    if (!arg(c,1)) return E_POINTER;
    *P(u32,1)=P(Moniker,0)->cls?7:P(Moniker,0)->item?4:2;
    return 0;
}
static u32 bind_name(Moniker *m,const Guid *iid,u64 *out,bool storage) {
    if (!iid || !out) return E_POINTER;
    *out=0;
    if (m->cls) return class_object(5,&m->id,iid,out);
    if (m->item) return E_INVALIDARG; // cần moniker chứa nó ở bên trái
    char file[4096];
    w2a(m->name,-1,file,sizeof file);
    if (storage && guid_eq(iid,&IID_IStream)) return stream_file(file,0,false,out);
    char *ext=strrchr(file,'.'),key[512];
    if (!ext || strlen(ext)>250) return 0x800401e6u;
    snprintf(key,sizeof key,"0 %s",ext);
    char *prog=reg_text(key,NULL);
    Guid cls;
    u32 hr=prog?clsid_from_progid(prog,&cls):0x800401e6u;
    free(prog);
    if (hr) return hr;
    u64 obj=0;
    hr=create_instance(5,&cls,0,&IID_IPersistFile,&obj);
    if (!hr) {
        hr=com_call((void *)obj,5,2,(u64[]){(u64)m->name,0});
        if (!hr) hr=com_qi((void *)obj,iid,(void **)out);
        com_release((void *)obj);
    }
    return hr;
}
F(mk_bind) { return bind_name(P(Moniker,0),P(Guid,3),P(u64,4),false); }
// Tên hiển thị của một moniker bất kỳ, kể cả moniker do chương trình tự viết
static bool mk_name(void *m,char *out,size_t cap) {
    u64 p=0;
    if (!m || com_call(m,20,3,(u64[]){0,0,(u64)&p}) || !p) return false;
    w2a((u16 *)p,-1,out,cap); proc_free((void *)p);
    return true;
}
F(mk_equal) {
    char a[2048],b[2048];
    return mk_name(P(void,0),a,sizeof a) && mk_name(P(void,1),b,sizeof b) && !strcasecmp(a,b)?S_OK:S_FALSE;
}
F(mk_hash) {
    if (!arg(c,1)) return E_POINTER;
    u32 h=0;
    for (const u16 *s=P(Moniker,0)->name;*s;s++) h=h*3^upper16(*s);
    *P(u32,1)=h;
    return 0;
}
static void *rot_find(const char *name);
F(mk_running) {
    char a[2048];
    void *o=mk_name(P(void,0),a,sizeof a)?rot_find(a):NULL;
    com_release(o);
    return o?S_OK:S_FALSE;
}
F(mk_storage) { return bind_name(P(Moniker,0),P(Guid,3),P(u64,4),true); }
static u32 moniker(const u16 *name,const Guid *cls,Moniker **out) {
    static const ApiFn methods[23]={[0]=f_mk_qi,[1]=f_mk_add,[2]=f_mk_release,[3]=f_mk_class,
        [8]=f_mk_bind,[9]=f_mk_storage,[13]=f_mk_equal,[14]=f_mk_hash,[15]=f_mk_running,[20]=f_mk_display,[22]=f_mk_kind};
    if (!out || (!name&&!cls)) return E_POINTER;
    *out=NULL;
    u16 buf[64];
    if (cls) {
        char id[40],s[64];
        guid_text(cls,id);
        snprintf(s,sizeof s,"clsid:%.36s:",id+1);
        a2w(s,-1,buf,64); name=buf;
    }
    size_t n=(wlen(name)+1)*2;
    Moniker *m=calloc(1,sizeof *m+n);
    if (!m) return E_OUTOFMEMORY;
    m->vt=com_vtable("IMoniker",methods,23);
    atomic_init(&m->refs,1);
    memcpy(m->name,name,n);
    if (cls) { m->cls=true; m->id=*cls; }
    *out=m; return 0;
}
static u32 parse_name(u16 *name,Moniker **out) {
    if (!name || !out) return E_POINTER;
    char text[128];
    w2a(name,-1,text,sizeof text);
    if (strncasecmp(text,"clsid:",6)) return moniker(name,NULL,out);
    Guid id;
    text[6+strcspn(text+6,":")]=0;
    if (!guid_parse(text+6,&id)) return 0x800401e4u;
    return moniker(NULL,&id,out);
}
F(CreateClassMoniker) { return moniker(NULL,P(Guid,0),P(Moniker *,1)); }
F(CreateFileMoniker) { return moniker(P(u16,0),NULL,P(Moniker *,1)); }
F(MkParseDisplayName) {
    if (!arg(c,2)) return E_POINTER;
    u32 hr=parse_name(P(u16,1),P(Moniker *,3));
    *P(u32,2)=hr?0:wlen(P(u16,1));
    return hr;
}
F(BindMoniker) {
    return com_call(P(void,0),8,4,(u64[]){0,0,arg(c,2),arg(c,3)});
}
F(CoGetObject) {
    Moniker *m;
    u32 hr=parse_name(P(u16,0),&m);
    if (hr) return hr;
    hr=bind_name(m,P(Guid,2),P(u64,3),false);
    com_release(m);
    return hr;
}
F(CreateItemMoniker) {
    const u16 *delim=P(u16,0),*item=P(u16,1);
    if (!item || !arg(c,2)) return E_INVALIDARG;
    size_t a=delim?wlen(delim):0,b=wlen(item);
    u16 *name=malloc((a+b+1)*2);
    if (!name) return E_OUTOFMEMORY;
    if (a) memcpy(name,delim,a*2);
    memcpy(name+a,item,(b+1)*2);
    u32 hr=moniker(name,NULL,P(Moniker *,2));
    if (!hr) (*P(Moniker *,2))->item=true;
    free(name); return hr;
}
// Bảng đối tượng đang chạy (ROT): trong một tiến trình
typedef struct Running { struct Running *next; u32 id; void *obj,*mk; u64 time; char name[]; } Running;
MUTEX(rot_mu);
static Running *rot;
static u32 rot_id;
static bool mk_id(const Guid *g,u32 a) { Guid id=IID_IUnknown; if (g && guid_eq(g,&id)) return true; id.a=a; return g && guid_eq(g,&id); }
F(rot_qi) {
    if (!arg(c,2)) return E_POINTER;
    bool ok=mk_id(P(Guid,1),0x10);
    *P(u64,2)=ok?arg(c,0):0;
    return ok?S_OK:missing_iid(P(Guid,1));
}
F(rot_one) { return 1; }
static void *rot_find(const char *name) { // trả về đối tượng đã giữ thêm một lượt
    void *o=NULL;
    LOCK(rot_mu);
    for (Running *r=rot;r && !o;r=r->next) if (!strcasecmp(r->name,name)) o=r->obj;
    UNLOCK(rot_mu);
    com_addref(o);
    return o;
}
F(rot_register) {
    char name[2048];
    if (!arg(c,2) || !arg(c,3) || !arg(c,4)) return E_INVALIDARG;
    if (!mk_name(P(void,3),name,sizeof name)) return E_INVALIDARG;
    Running *r=calloc(1,sizeof *r+strlen(name)+1);
    if (!r) return E_OUTOFMEMORY;
    strcpy(r->name,name); r->obj=P(void,2); r->mk=P(void,3);
    com_addref(r->obj); com_addref(r->mk);
    struct timespec t; clock_gettime(CLOCK_REALTIME,&t);
    r->time=(u64)t.tv_sec*10000000+(u64)t.tv_nsec/100+116444736000000000ull;
    bool twin=false;
    LOCK(rot_mu);
    for (Running *k=rot;k;k=k->next) twin|=!strcasecmp(k->name,name);
    r->id=++rot_id; r->next=rot; rot=r;
    *P(u32,4)=r->id;
    UNLOCK(rot_mu);
    return twin?0x000401E7u:S_OK; // MK_S_MONIKERALREADYREGISTERED
}
F(rot_revoke) {
    Running *hit=NULL;
    LOCK(rot_mu);
    for (Running **p=&rot;*p;p=&(*p)->next) if ((*p)->id==U32(1)) { hit=*p; *p=hit->next; break; }
    UNLOCK(rot_mu);
    if (!hit) return E_INVALIDARG;
    com_release(hit->obj); com_release(hit->mk); free(hit);
    return S_OK;
}
F(rot_running) {
    char name[2048];
    void *o=mk_name(P(void,1),name,sizeof name)?rot_find(name):NULL;
    com_release(o);
    return o?S_OK:S_FALSE;
}
F(rot_get) {
    char name[2048];
    if (!arg(c,2)) return E_POINTER;
    *P(u64,2)=0;
    if (!mk_name(P(void,1),name,sizeof name)) return E_INVALIDARG;
    *P(void *,2)=rot_find(name);
    return *P(u64,2)?S_OK:0x800401E3u; // MK_E_UNAVAILABLE
}
F(rot_note) {
    if (!arg(c,2)) return E_INVALIDARG;
    u32 hr=E_INVALIDARG;
    LOCK(rot_mu);
    for (Running *r=rot;r;r=r->next) if (r->id==U32(1)) { memcpy(&r->time,P(void,2),8); hr=S_OK; }
    UNLOCK(rot_mu);
    return hr;
}
F(rot_time) {
    char name[2048];
    if (!arg(c,2) || !mk_name(P(void,1),name,sizeof name)) return E_INVALIDARG;
    u32 hr=0x800401E3u;
    LOCK(rot_mu);
    for (Running *r=rot;r && hr;r=r->next) if (!strcasecmp(r->name,name)) { memcpy(P(void,2),&r->time,8); hr=S_OK; }
    UNLOCK(rot_mu);
    return hr;
}
typedef struct { u64 vt; _Atomic u32 refs; u32 n,at; void *mk[]; } EnumMk;
static EnumMk *enum_mk(u32 n);
F(em_qi) {
    if (!arg(c,2)) return E_POINTER;
    bool ok=mk_id(P(Guid,1),0x102);
    *P(u64,2)=ok?arg(c,0):0;
    if (ok) atomic_fetch_add(&P(EnumMk,0)->refs,1);
    return ok?S_OK:missing_iid(P(Guid,1));
}
F(em_add) { return atomic_fetch_add(&P(EnumMk,0)->refs,1)+1; }
F(em_release) {
    EnumMk *e=P(EnumMk,0);
    u32 n=atomic_fetch_sub(&e->refs,1)-1;
    if (!n) { for (u32 i=0;i<e->n;i++) com_release(e->mk[i]); free(e); }
    return n;
}
F(em_next) {
    EnumMk *e=P(EnumMk,0); u32 want=U32(1),n=0;
    if (!arg(c,2) || (want!=1 && !arg(c,3))) return E_INVALIDARG;
    for (;n<want && e->at<e->n;n++) { void *m=e->mk[e->at++]; com_addref(m); P(void *,2)[n]=m; }
    if (arg(c,3)) *P(u32,3)=n;
    return n==want?S_OK:S_FALSE;
}
F(em_skip) { EnumMk *e=P(EnumMk,0); u32 left=e->n-e->at,n=U32(1); e->at+=n<left?n:left; return n<=left?S_OK:S_FALSE; }
F(em_reset) { P(EnumMk,0)->at=0; return S_OK; }
F(em_clone) {
    EnumMk *e=P(EnumMk,0);
    if (!arg(c,1)) return E_POINTER;
    EnumMk *n=enum_mk(e->n);
    *P(void *,1)=n;
    if (!n) return E_OUTOFMEMORY;
    for (u32 i=0;i<e->n;i++) com_addref(n->mk[i]=e->mk[i]);
    n->at=e->at;
    return S_OK;
}
static EnumMk *enum_mk(u32 n) {
    static const ApiFn fn[]={f_em_qi,f_em_add,f_em_release,f_em_next,f_em_skip,f_em_reset,f_em_clone};
    EnumMk *e=calloc(1,sizeof *e+n*sizeof(void *));
    if (!e) return NULL;
    e->vt=com_vtable("IEnumMoniker",fn,7); atomic_init(&e->refs,1); e->n=n;
    return e;
}
F(rot_enum) {
    if (!arg(c,1)) return E_POINTER;
    LOCK(rot_mu);
    u32 n=0;
    for (Running *r=rot;r;r=r->next) n++;
    EnumMk *e=enum_mk(n);
    n=0;
    if (e) for (Running *r=rot;r;r=r->next) e->mk[n++]=r->mk;
    UNLOCK(rot_mu);
    if (e) for (u32 i=0;i<n;i++) com_addref(e->mk[i]);
    *P(void *,1)=e;
    return e?S_OK:E_OUTOFMEMORY;
}
static u64 rot_vt;
static u32 rot_open(u64 *out) {
    static const ApiFn fn[]={f_rot_qi,f_rot_one,f_rot_one,f_rot_register,f_rot_revoke,f_rot_running,f_rot_get,f_rot_note,f_rot_time,f_rot_enum};
    if (!out) return E_INVALIDARG;
    rot_vt=com_vtable("IRunningObjectTable",fn,10);
    *out=(u64)&rot_vt;
    return S_OK;
}
F(GetRunningObjectTable) { return U32(0)?E_UNEXPECTED:rot_open(P(u64,1)); }
// Ngữ cảnh gắn moniker: đối tượng giữ hộ, tuỳ chọn và tham số theo tên
typedef struct BindArg { struct BindArg *next; void *obj; u16 name[]; } BindArg;
typedef struct { u64 vt; _Atomic u32 refs; pthread_mutex_t mu; BindArg *bound,*args; u32 opt[12]; } BindCtx;
F(bc_qi) {
    if (!arg(c,2)) return E_POINTER;
    bool ok=mk_id(P(Guid,1),0x0e);
    *P(u64,2)=ok?arg(c,0):0;
    if (ok) atomic_fetch_add(&P(BindCtx,0)->refs,1);
    return ok?S_OK:missing_iid(P(Guid,1));
}
F(bc_add) { return atomic_fetch_add(&P(BindCtx,0)->refs,1)+1; }
static void bc_drop(BindCtx *b,BindArg **list) {
    LOCK(b->mu);
    BindArg *a=*list; *list=NULL;
    UNLOCK(b->mu);
    while (a) { BindArg *n=a->next; com_release(a->obj); free(a); a=n; }
}
F(bc_release) {
    BindCtx *b=P(BindCtx,0);
    u32 n=atomic_fetch_sub(&b->refs,1)-1;
    if (!n) { bc_drop(b,&b->bound); bc_drop(b,&b->args); pthread_mutex_destroy(&b->mu); free(b); }
    return n;
}
static u32 bc_put(BindCtx *b,BindArg **list,const u16 *name,void *obj) {
    size_t n=name?wlen(name)+1:1;
    BindArg *a=calloc(1,sizeof *a+n*2);
    if (!a) return E_OUTOFMEMORY;
    if (name) memcpy(a->name,name,n*2);
    com_addref(a->obj=obj);
    LOCK(b->mu); a->next=*list; *list=a; UNLOCK(b->mu);
    return S_OK;
}
static bool same_name(const u16 *a,const u16 *b) { while (*a && upper16(*a)==upper16(*b)) a++,b++; return upper16(*a)==upper16(*b); }
static BindArg *bc_take(BindCtx *b,BindArg **list,const u16 *name,void *obj) {
    BindArg *hit=NULL;
    LOCK(b->mu);
    for (BindArg **p=list;*p;p=&(*p)->next) if (name?same_name((*p)->name,name):(*p)->obj==obj) { hit=*p; *p=hit->next; break; }
    UNLOCK(b->mu);
    return hit;
}
F(bc_bound) { return arg(c,1)?bc_put(P(BindCtx,0),&P(BindCtx,0)->bound,NULL,P(void,1)):S_OK; }
F(bc_unbound) { BindArg *a=bc_take(P(BindCtx,0),&P(BindCtx,0)->bound,NULL,P(void,1)); if (!a) return 0x800401E9u; com_release(a->obj); free(a); return S_OK; } // MK_E_NOTBOUND
F(bc_free) { bc_drop(P(BindCtx,0),&P(BindCtx,0)->bound); return S_OK; }
F(bc_setopt) { u32 *o=P(u32,1); if (!o) return E_INVALIDARG; u32 n=*o<48?*o:48; if (n<4) return E_INVALIDARG; memcpy(P(BindCtx,0)->opt,o,n); return S_OK; }
F(bc_getopt) { u32 *o=P(u32,1); if (!o) return E_INVALIDARG; u32 n=*o<48?*o:48; if (n<4) return E_INVALIDARG; u32 size=*o; memcpy(o,P(BindCtx,0)->opt,n); *o=size; return S_OK; }
F(bc_rot) { return rot_open(P(u64,1)); }
F(bc_param) {
    if (!arg(c,1)) return E_INVALIDARG;
    BindArg *old=bc_take(P(BindCtx,0),&P(BindCtx,0)->args,P(u16,1),NULL);
    if (old) { com_release(old->obj); free(old); }
    return bc_put(P(BindCtx,0),&P(BindCtx,0)->args,P(u16,1),P(void,2));
}
F(bc_getparam) {
    if (!arg(c,1) || !arg(c,2)) return E_POINTER;
    BindCtx *b=P(BindCtx,0); void *o=NULL; bool hit=false;
    LOCK(b->mu);
    for (BindArg *a=b->args;a && !hit;a=a->next) if (same_name(a->name,P(u16,1))) { hit=true; o=a->obj; }
    UNLOCK(b->mu);
    com_addref(o);
    *P(void *,2)=o;
    return hit?S_OK:E_FAIL;
}
F(bc_noparam) { BindArg *a=arg(c,1)?bc_take(P(BindCtx,0),&P(BindCtx,0)->args,P(u16,1),NULL):NULL; if (!a) return S_FALSE; com_release(a->obj); free(a); return S_OK; }
F(CreateBindCtx) {
    static const ApiFn fn[]={f_bc_qi,f_bc_add,f_bc_release,f_bc_bound,f_bc_unbound,f_bc_free,f_bc_setopt,f_bc_getopt,f_bc_rot,f_bc_param,f_bc_getparam,[12]=f_bc_noparam};
    if (U32(0) || !arg(c,1)) return E_INVALIDARG;
    BindCtx *b=calloc(1,sizeof *b);
    if (!b) return E_OUTOFMEMORY;
    b->vt=com_vtable("IBindCtx",fn,13); atomic_init(&b->refs,1); pthread_mutex_init(&b->mu,NULL);
    b->opt[0]=wow_on?32:48; b->opt[2]=2; // STGM_READWRITE
    *P(void *,1)=b;
    return S_OK;
}
