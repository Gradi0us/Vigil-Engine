// IFCE: kiểu 12 byte, instance 16 byte, mỗi nhóm slot có hai bảng song song.
typedef struct ClassInfo { struct ClassInfo *next; u32 desc[8]; char type[256], name[256]; } ClassInfo;
typedef struct { Ob o; ClassInfo *info; _Atomic u32 serial; } Link;
typedef struct { Ob o; Link *link; ClassInfo info; } Instance;
static pthread_mutex_t class_mu=PTHREAD_MUTEX_INITIALIZER;
static u32 class32(const u8 *p) { u32 v; memcpy(&v,p,4); return v; }
static u16 class16(const u8 *p) { u16 v; memcpy(&v,p,2); return v; }
static bool class_name(char *out,const u8 *data,u32 n,u32 off) {
    if (off>=n) return false;
    size_t size=strnlen((const char *)data+off,n-off);
    if (size>=256 || size==n-off) return false;
    memcpy(out,data+off,size+1); return true;
}
static void class_free(ClassInfo *p) {
    while (p) { ClassInfo *q=p->next; free(p); p=q; }
}
static bool class_register(Link *link,const u8 *data,u32 n) {
    if (n<28 || class32(data+12)>253) return false;
    u32 ni=class32(data),nt=class32(data+4),base=class32(data+20);
    if (nt>4096 || ni>4096 || (u64)base+12*nt+16*ni>n) return false;
    ClassInfo *head=NULL;
    for (u32 i=0;i<nt+ni;i++) {
        ClassInfo *p=calloc(1,sizeof *p); if (!p) goto bad;
        p->next=head; head=p;
        u32 type=i;
        if (i>=nt) {
            const u8 *r=data+base+12*nt+16*(i-nt); type=class16(r+4);
            if (type>=nt || !class_name(p->name,data,n,class32(r))) goto bad;
            for (int k=0;k<4;k++) p->desc[3+k]=class16(r+8+2*k);
            for (ClassInfo *q=p->next;q;q=q->next) if (!strcmp(p->name,q->name)) p->desc[1]++;
        }
        p->desc[2]=type;
        if (!class_name(p->type,data,n,class32(data+base+12*type))) goto bad;
    }
    pthread_mutex_lock(&class_mu);
    while (head) {
        ClassInfo *p=head; head=p->next;
        ClassInfo *q=link->info;
        while (q && (strcmp(q->type,p->type) || strcmp(q->name,p->name) || q->desc[1]!=p->desc[1])) q=q->next;
        if (q) free(p); else { p->next=link->info; link->info=p; }
    }
    pthread_mutex_unlock(&class_mu); return true;
bad:
    class_free(head); return false;
}
static u64 instance_new(Cpu *c,bool create) {
    Link *l=P(Link,0); void **out=P(void *,create?6:3);
    if (!out) return E_INVALIDARG;
    *out=NULL; const char *name=P(char,1); if (!name || !*name) return E_INVALIDARG;
    pthread_mutex_lock(&class_mu);
    ClassInfo *p=l->info;
    while (p && (create?(p->name[0] || strcmp(name,p->type)):(p->desc[1]!=U32(2) || strcmp(name,p->name)))) p=p->next;
    pthread_mutex_unlock(&class_mu);
    if (!p) return E_INVALIDARG;
    Instance *v=ob_new(l->o.dev,sizeof *v,K_INSTANCE,0); if (!v) return E_OUTOFMEMORY;
    v->link=l; ob_hold(l); v->info=*p;
    v->info.desc[0]=atomic_fetch_add(&l->serial,1);
    if (create) { for (int k=0;k<4;k++) v->info.desc[k+3]=U32(k+2); v->info.desc[7]=1; }
    return give(out,v);
}
F(link_Get) { return instance_new(c,false); }
F(link_Create) { return instance_new(c,true); }
F(ci_link) { if (P(void *,1)) { Link *l=P(Instance,0)->link; ob_add(l); *P(void *,1)=l; } return 0; }
F(ci_desc) { if (P(void,1)) memcpy(P(void,1),P(Instance,0)->info.desc,32); return 0; }
static u64 ci_text(Cpu *c,const char *s) {
    size_t *n=P(size_t,2); if (!n) return 0;
    if (P(char,1) && *n) snprintf(P(char,1),*n,"%s",s);
    *n=strlen(s)+1; return 0;
}
F(ci_name) { return ci_text(c,P(Instance,0)->info.name); }
F(ci_type) { return ci_text(c,P(Instance,0)->info.type); }
static Sha *class_shader(Sha *h,Instance **instances,u32 count) {
    u32 n=0, ids[253],slot=0;
    const u8 *p=dxbc_chunk(h->blob,h->size,"IFCE",&n);
    if (!p || n<28 || count>253 || count!=class32(p+12) || !instances) return NULL;
    u32 groups=class32(p+8),base=class32(p+24),types=class32(p+20);
    if (groups>count || (u64)base+16ull*groups>n) return NULL;
    for (u32 i=0;i<groups;i++) {
        const u8 *r=p+base+i*16;
        u32 span=class32(r),len=class32(r+4),ty=class32(r+8),tab=class32(r+12);
        if (span>count-slot || len>4096 || (u64)ty+2*len>n || (u64)tab+4*len>n) return NULL;
        for (u32 j=0;j<span;j++,slot++) {
            Instance *v=instances[slot]; if (!v || v->o.kind!=K_INSTANCE || v->link!=h->link) return NULL;
            u32 k=0;
            for (;k<len;k++) {
                u32 type=class16(p+ty+2*k); char name[256];
                if (type>=class32(p+4) || (u64)types+12ull*type+12>n ||
                    !class_name(name,p,n,class32(p+types+12*type))) return NULL;
                if (!strcmp(v->info.type,name)) break;
            }
            if (k==len) return NULL;
            ids[slot]=class32(p+tab+4*k);
        }
    }
    if (slot!=count) return NULL;
    ShOpts opts; opts_for(h->o.dev,&opts); opts.class_tables=ids; opts.class_count=count;
    Shader s={0};
    u32 hr=translate_stage11(h->o.dev,h->o.sub,h->blob,h->size,&opts,&s);
    if (hr) { log_api("D3D11 linkage: 0x%08x %s",hr,s.err); shader_free(&s); return NULL; }
    Sha *v=ob_new(h->o.dev,sizeof *v+count*sizeof(void *),K_SHADER,h->o.sub);
    if (v) {
        v->uav=shader_uses_uav11(&s,&opts);
        v->s=opts.gs_split ? gshader_split_gs(h->o.dev->d,&s) : gshader_new(h->o.dev->d,&s);
    }
    shader_free(&s);
    if (!v || !v->s) { if (v) ob_rel(v); return NULL; }
    v->original=h; ob_hold(h); v->nc=count;
    for (u32 i=0;i<count;i++) { v->ci[i]=instances[i]; ob_hold(instances[i]); }
    return v;
}
