// Read-only Win32 projection of the retained CERT_CONTEXT and CERT_INFO.
// A WOW guest dereferences these structures between calls. A transient stack
// translation (or the 64-bit layout itself) is not valid for these pointers.
typedef struct { u32 bytes, data; } CertBlob32;
typedef struct { u32 oid; CertBlob32 args; } CertAlg32;
typedef struct { u32 oid, critical; CertBlob32 value; } CertExt32;
typedef struct {
    u32 version;
    CertBlob32 serial;
    CertAlg32 algorithm;
    CertBlob32 issuer;
    u32 validity[4];
    CertBlob32 subject;
    CertAlg32 keyalg;
    CertBlob32 key;
    u32 unused, unique[6], count, extensions;
} CertInfo32;
typedef struct {
    u32 encoding, encoded, bytes, info, store;
} CertPublic32;
typedef struct CertView32 {
    struct CertView32 *next;
    Ctx *owner;
    CertPublic32 pub;
    CertInfo32 info;
    CertExt32 ext[];
} CertView32;
_Static_assert(sizeof(CertPublic32)==20 && sizeof(CertInfo32)==112 &&
               sizeof(CertExt32)==16,"WOW certificate ABI");
static CertView32 *cert_views[256];
static pthread_mutex_t view_lock=PTHREAD_MUTEX_INITIALIZER;
static unsigned view_index(u64 p) { return (p>>5)&255; }
static CertBlob32 cert_blob32(Blob v) { return (CertBlob32){v.n,(u32)(u64)v.p}; }
static Blob cert_blob64(CertBlob32 v) { return (Blob){v.bytes,0,(u8 *)(u64)v.data}; }
static CertView32 *ctx_view(Ctx *k) { return (CertView32 *)(u64)k->p0; }
static bool ctx_prepare32(Ctx *k) {
    const Info *i=k->info;
    // All native allocations returned to the guest use the WOW low heap.
    CertView32 *v=calloc(1,sizeof *v+(size_t)i->next*sizeof(CertExt32));
    if(!v || (u64)v>UINT32_MAX) {free(v);return false;}
    v->owner=k;
    v->pub=(CertPublic32){k->enc,(u32)(u64)k->der,k->n,(u32)(u64)&v->info,(u32)k->store};
    v->info=(CertInfo32){.version=i->ver,.serial=cert_blob32(i->serial),
        .algorithm={(u32)(u64)i->alg,cert_blob32(i->algp)},.issuer=cert_blob32(i->issuer),
        .subject=cert_blob32(i->subject),.keyalg={(u32)(u64)i->key.oid,cert_blob32(i->key.par)},
        .key=cert_blob32(i->key.key),.unused=(u32)i->key.unused,.count=i->next,
        .extensions=i->next?(u32)(u64)v->ext:0};
    memcpy(v->info.validity,&i->from,8);
    memcpy(v->info.validity+2,&i->to,8);
    for(u32 n=0;n<i->next;n++) {
        const Ext *e=i->ext+n;
        v->ext[n]=(CertExt32){(u32)(u64)e->oid,e->crit,cert_blob32(e->v)};
    }
    k->p0=(u32)(u64)v;
    unsigned at=view_index((u64)&v->pub);
    pthread_mutex_lock(&view_lock);
    v->next=cert_views[at];cert_views[at]=v;
    pthread_mutex_unlock(&view_lock);
    return true;
}
static void ctx_drop32(Ctx *k) {
    CertView32 *v=ctx_view(k);
    if(!v)return;
    unsigned at=view_index((u64)&v->pub);
    pthread_mutex_lock(&view_lock);
    CertView32 **p=&cert_views[at];
    while(*p && *p!=v)p=&(*p)->next;
    if(*p)*p=v->next;
    pthread_mutex_unlock(&view_lock);
    free(v);
}
static u64 ctx_public(Ctx *k) {
    if(!wow_on || !k)return (u64)k;
    return (u64)&ctx_view(k)->pub;
}
static Ctx *ctx_from32(u64 address) {
    // Do not accept a client-supplied owner pointer. Only registered live
    // projections are valid, with the same lifetime as the native context.
    pthread_mutex_lock(&view_lock);
    CertView32 *v=cert_views[view_index(address)];
    while(v && (u64)&v->pub!=address)v=v->next;
    Ctx *k=v?v->owner:NULL;
    pthread_mutex_unlock(&view_lock);
    return k;
}
