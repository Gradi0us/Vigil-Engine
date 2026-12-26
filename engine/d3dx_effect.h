// Biến shared cùng tên và cùng kiểu dùng chung vùng giá trị.
typedef struct FxSlot { struct FxSlot *next; char *name; u32 type,cls,rows,cols,elems; u8 *data; } FxSlot;
typedef struct FxPool { u64 vt; _Atomic int ref; pthread_mutex_t mu; FxSlot *slots; } FxPool;
static u64 fx_pool_vt(void);
F(pool_qi) {
    static const Guid ids[]={{0,0,0,{192,0,0,0,0,0,0,70}},{0x9537ab04,0x3250,0x412e,{130,19,252,210,248,103,121,51}}};
    void **out=P(void *,2); if (!out) return 0x80004003u; *out=NULL;
    if (!P(Guid,1) || (memcmp(P(Guid,1),ids,16) && memcmp(P(Guid,1),ids+1,16))) return 0x80004002u;
    FxPool *pool=P(FxPool,0); pool->ref++; *out=pool; return 0;
}
F(pool_add) { return ++P(FxPool,0)->ref; }
static int pool_drop(FxPool *pool) {
    int n=--pool->ref;
    if (!n) {
        while (pool->slots) {
            FxSlot *s=pool->slots; pool->slots=s->next;
            if (s->type>=PT_TEXTURE && s->type<PT_SAMPLER)
                for (u32 i=0;i<(s->elems?s->elems:1);i++) rel(((void **)s->data)[i]);
            free(s->data); free(s->name); free(s);
        }
        pthread_mutex_destroy(&pool->mu); free(pool);
    }
    return n;
}
F(pool_rel) { return pool_drop(P(FxPool,0)); }
static u64 fx_pool_vt(void) {
    static const ApiFn methods[]={pool_qi,pool_add,pool_rel};
    return com_vtable("ID3DXEffectPool",methods,3);
}
F(x_pool) {
    void **out=P(void *,0); if (!out) return INVALIDCALL;
    FxPool *pool=*out=calloc(1,sizeof *pool); if (!pool) return E_OUTOFMEMORY;
    pool->vt=fx_pool_vt(); pool->ref=1; pthread_mutex_init(&pool->mu,NULL); return 0;
}
static bool fx_share(FxPool *pool, Par *p) {
    if (!(p->flags&1)) return true;
    if (p->cls==PC_STRUCT || p->type==PT_STRING || p->type>=PT_SAMPLER) return false;
    pthread_mutex_lock(&pool->mu);
    FxSlot *s=pool->slots;
    while (s && (strcmp(s->name,p->name) || s->type!=p->type || s->cls!=p->cls ||
           s->rows!=p->rows || s->cols!=p->cols || s->elems!=p->elems)) s=s->next;
    if (s) { free(p->val); p->val=s->data; }
    else {
        s=calloc(1,sizeof *s);
        if (s && !(s->name=strdup(p->name))) { free(s); s=NULL; }
        if (s) {
            s->type=p->type; s->cls=p->cls; s->rows=p->rows; s->cols=p->cols;
            s->elems=p->elems; s->data=p->val; s->next=pool->slots; pool->slots=s;
        }
    }
    pthread_mutex_unlock(&pool->mu); p->pooled=s!=NULL; return p->pooled;
}
static bool fx_children(Par *p, const Par *def) {
    if (!p->elems && !def) return true;
    int n= p->elems?(int)p->elems:def->nkid;
    p->kid=calloc(n,sizeof(Par)); if (!p->kid) return false;
    p->nkid=n;
    u8 *at=p->val;
    for (int i=0;i<n;i++) {
        Par *q=&p->kid[i];
        if (p->elems) {
            *q=*p; q->elems=0; q->bytes=p->bytes/p->elems;
            q->kid=NULL; q->nkid=0; q->ann=NULL; q->nann=0;
            q->val=at; if (!fx_children(q,def)) return false;
        } else {
            *q=def->kid[i]; q->val=at; q->kid=NULL; q->nkid=0;
            if (!fx_children(q,NULL)) return false;
        }
        at+=q->bytes;
    }
    return true;
}
// .fxo 9.1, vị trí tính từ đầu vùng dữ liệu sau hai DWORD.
typedef struct { const u8 *base; size_t n; } FxData;
static const char *fx_string(Eff *e,FxData d,u32 off) {
    if (!off) return "";
    if ((u64)off+4>d.n) return NULL;
    u32 len=g4(d.base+off);
    if (!len || (u64)off+4+len>d.n || len>4096 || d.base[(size_t)off+3+len]) return NULL;
    return keep(e,(const char *)d.base+off+4);
}
static bool fx_binary(Eff *e,const u8 *src,size_t n) {
    if (n<32 || g4(src)!=0xfeff0901) return false;
    FxData d={src+8,g4(src+4)};
    if (d.n>n-24) return false;
    const u8 *r=d.base+d.n, *end=src+n;
    u32 np=g4(r), nt=g4(r+4); r+=16;
    if (np>4096 || nt>4096 || !(e->par=calloc(np+1,sizeof(Par))) || !(e->tech=calloc(nt+1,sizeof(Tech)))) return false;
    size_t bytes=0;
    for (u32 i=0;i<np;i++,r+=16) {
        if (end-r<16 || g4(r+12)) return false;
        u32 off=g4(r), val=g4(r+4);
        if ((u64)off+28>d.n) return false;
        const u8 *t=d.base+off;
        Par *p=&e->par[e->np++];
        p->type=g4(t); p->cls=g4(t+4); p->flags=g4(r+8);
        if (p->cls>=PC_OBJ || p->type<1 || p->type>3) { p->type=0; return false; }
        p->name=fx_string(e,d,g4(t+8)); p->sem=fx_string(e,d,g4(t+12));
        p->elems=g4(t+16); p->cols=g4(t+20); p->rows=g4(t+24);
        if (!p->name || !p->sem || p->elems>4096 || p->rows-1>=4 || p->cols-1>=4) return false;
        p->bytes=par_size(p); bytes+=p->bytes;
        if (bytes>16777216 || (u64)val+p->bytes>d.n || !(p->val=calloc(1,p->bytes+64))) return false;
        memcpy(p->val,d.base+val,p->bytes);
    }
    for (u32 i=0;i<nt;i++) {
        if (end-r<12 || g4(r+4)) return false;
        Tech *t=&e->tech[e->nt++]; t->name=fx_string(e,d,g4(r)); u32 count=g4(r+8); r+=12;
        if (!t->name || count>4096 || count*12u>(size_t)(end-r) || !(t->pass=calloc(count+1,sizeof(Pass)))) return false;
        for (u32 j=0;j<count;j++,r+=12) {
            if (g4(r+4) || g4(r+8) || !(t->pass[t->np++].name=fx_string(e,d,g4(r)))) return false;
        }
    }
    return end-r==8 && !g4(r) && !g4(r+4);
}
