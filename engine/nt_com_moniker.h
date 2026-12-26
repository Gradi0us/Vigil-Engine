typedef struct {
    u64 vt;
    _Atomic u32 refs;
    Guid id;
    bool cls;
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
    id.a=P(Moniker,0)->cls?0x31a:0x303;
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
    *P(u32,1)=P(Moniker,0)->cls?7:2;
    return 0;
}
static u32 bind_name(Moniker *m,const Guid *iid,u64 *out,bool storage) {
    if (!iid || !out) return E_POINTER;
    *out=0;
    if (m->cls) return class_object(5,&m->id,iid,out);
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
F(mk_storage) { return bind_name(P(Moniker,0),P(Guid,3),P(u64,4),true); }
static u32 moniker(const u16 *name,const Guid *cls,Moniker **out) {
    static const ApiFn methods[23]={[0]=f_mk_qi,[1]=f_mk_add,[2]=f_mk_release,[3]=f_mk_class,
        [8]=f_mk_bind,[9]=f_mk_storage,[20]=f_mk_display,[22]=f_mk_kind};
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
