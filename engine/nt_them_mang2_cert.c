// crypt32 (ngữ cảnh chứng chỉ, kho, chuỗi, tên), secur32 (Schannel) và ncrypt đứng trên lõi ở nt_them_mang2_*.c. Bảng nằm trong api_net vì phải đứng trước api_nhan.
#define _GNU_SOURCE
#include "nt_them_mang2.h"
#include <ctype.h>
#include <errno.h>
#include <pthread.h>
#include <time.h>
#include <sys/stat.h>
#include <unistd.h>

#define API(dll, n) u64 m_##n(Cpu *c __attribute__((unused)))
#define PASS(dll, n, to) API(dll, n) { return m_##to(c); }
static u64 bad(Cpu *c, u32 e) { set_err(c, e); return 0; }
enum { NOT_FOUND = 0x80092004u, BADTAG = 0x8009310Bu, MORE = 234, INVAL = 0x80070057u, EXISTS = 0x80092005u, NO_FILE = 2 };
static u64 to_ft(i64 t) { return ((u64)t + 11644473600ull) * 10000000ull; }
static i64 from_ft(u64 f) { return (i64)(f / 10000000ull) - 11644473600ll; }
typedef struct { u32 n, pad; u8 *p; } Blob;
typedef struct { char *oid; Blob par; Blob key; u64 unused; } KeyInfo; // CERT_PUBLIC_KEY_INFO
typedef struct { char *oid; u32 crit, pad; Blob v; } Ext;
typedef struct { u32 ver, p0; Blob serial; char *alg; Blob algp, issuer; u64 from, to; Blob subject; KeyInfo key; u64 uid[6]; u32 next, p1; Ext *ext; } Info; // CERT_INFO
typedef struct Prop { struct Prop *next; u32 id, n; u8 *p; } Prop;
typedef struct Ctx { u32 enc, p0; u8 *der; u32 n, p1; Info *info; u64 store; u32 magic; _Atomic int refs; X509 *x; Prop *props; Info in; u8 *serial; char oids[2][64]; int enum_hint; struct Ctx *source; struct Store *origin; } Ctx; // 40 byte đầu là CERT_CONTEXT
static pthread_mutex_t mu = PTHREAD_RECURSIVE_MUTEX_INITIALIZER_NP;
#include "cert_context32.inc"
static Ctx *ctx_new(X509 *x) { // nhận một lượt giữ x
    Ctx *k = calloc(1, sizeof *k); Info *i; Der d, q, e; Span s; int n = 0; if (!k) { x509_free(x); return NULL; }
    *k = (Ctx){ .enc = 1, .der = x->der, .n = (u32)x->n, .magic = 0x54524543, .x = x }; atomic_init(&k->refs, 1); i = k->info = &k->in; i->ver = (u32)x->version;
    k->serial = malloc(x->serial.n + 1); if (!k->serial) { x509_free(x); free(k); return NULL; } for (size_t j = 0; j < x->serial.n; j++) k->serial[j] = x->serial.p[x->serial.n - 1 - j]; i->serial = (Blob){ (u32)x->serial.n, 0, k->serial }; // Windows để byte thấp trước
    s = x->sigalg; if (der_want(&s, 0x30, &q) && der_want(&q.body, 6, &d)) { oid_text(d.body, k->oids[0], 64); i->algp = (Blob){ (u32)q.body.n, 0, (u8 *)q.body.p }; } i->alg = k->oids[0];
    i->issuer = (Blob){ (u32)x->issuer.n, 0, (u8 *)x->issuer.p }; i->subject = (Blob){ (u32)x->subject.n, 0, (u8 *)x->subject.p }; i->from = to_ft(x->from); i->to = to_ft(x->to);
    s = x->spki; if (der_want(&s, 0x30, &q) && der_want(&q.body, 0x30, &e)) { if (der_want(&e.body, 6, &d)) oid_text(d.body, k->oids[1], 64); i->key.par = (Blob){ (u32)e.body.n, 0, (u8 *)e.body.p }; if (der_want(&q.body, 3, &d) && d.body.n) i->key.key = (Blob){ (u32)d.body.n - 1, 0, (u8 *)d.body.p + 1 }; } i->key.oid = k->oids[1];
    s = x->exts; while (der_want(&s, 0x30, &q)) n++;
    if (n) { u8 *m = calloc((size_t)n, sizeof(Ext) + 64); if (!m) { free(k->serial); x509_free(x); free(k); return NULL; } i->ext = (Ext *)m; char *t = (char *)(m + (size_t)n * sizeof(Ext)); i->next = (u32)n; s = x->exts; for (Ext *o = i->ext; der_want(&s, 0x30, &q); o++, t += 64) { if (der_want(&q.body, 6, &d)) oid_text(d.body, t, 64); o->oid = t; if (der_want(&q.body, 1, &d)) o->crit = d.body.n && d.body.p[0]; if (der_want(&q.body, 4, &d)) o->v = (Blob){ (u32)d.body.n, 0, (u8 *)d.body.p }; } }
    if (wow_on && !ctx_prepare32(k)) { free(i->ext); free(k->serial); x509_free(x); free(k); return NULL; }
    return k;
}
static Ctx *ctx_ok(u64 p) {
    if (wow_on) return ctx_from32(p);
    Ctx *k=(Ctx *)p;
    return k && k->magic==0x54524543 ? k : NULL;
}
static void ctx_put(Ctx *k) { if (!k || atomic_fetch_sub(&k->refs, 1) != 1) return; if (wow_on) ctx_drop32(k); if (k->source) { ctx_put(k->source); k->magic=0; free(k); return; } for (Prop *p; (p = k->props);) { k->props = p->next; free(p->p); free(p); } if (k->store) handle_close(k->store); free(k->in.ext); free(k->serial); x509_free(k->x); k->magic = 0; free(k); }
static Ctx *ctx_ref(Ctx *k) { atomic_fetch_add(&k->refs, 1); return k; }
static Ctx *ctx_base(Ctx *p) { return p && p->source ? p->source : p; }

// ---- kho: ROOT lấy từ máy, kho khác sống trong tiến trình ----
typedef struct Store { Obj o; Ctx **v; int n, cap; bool root; char name[32]; u64 col[32]; u32 priority[32]; int ncol; bool collection; u32 scope; } Store;
enum { STORE_NAMES = 64 };
static Store *named[STORE_NAMES];
static void store_destroy(Obj *o) {
    Store *s = (Store *)o;
    // An enumerator can outlive its store. Break the non-owning membership
    // links before releasing the store references, including on a close race.
    pthread_mutex_lock(&mu);
    for (int i=0;i<s->n;++i) if (s->v[i]->origin==s) s->v[i]->origin=NULL;
    pthread_mutex_unlock(&mu);
    for (int i=0;i<s->n;++i) ctx_put(s->v[i]);
    free(s->v);
    for (int i=0;i<s->ncol;++i) handle_close(s->col[i]);
    free(s);
}
static Store *store_get(Cpu *c, u64 h) { Obj *o = handle_get(h, OBJ_OTHER); if (!o || o->destroy != store_destroy) { obj_put(o); set_err(c, INVAL); return NULL; } return (Store *)o; }
static bool store_push(Store *s, Ctx *k) {
    if (!s || !k) return false;
    if (s->n == s->cap) {
        if (s->cap > INT32_MAX/2) return false;
        int cap = s->cap ? s->cap * 2 : 8;
        if ((size_t)cap > SIZE_MAX / sizeof(*s->v)) return false;
        Ctx **v = realloc(s->v, (size_t)cap * sizeof *v);
        if (!v) return false;
        s->v = v;
        s->cap = cap;
    }
    s->v[s->n++] = k;
    return true;
}
// Takes ownership of a newly created context, including on error. Shared
// message snapshots use store_push instead and keep their original owner.
static bool store_take(Store *s, Ctx *k) {
    if (!store_push(s,k)) { ctx_put(k); return false; }
    k->origin=s;
    k->enum_hint=s->n-1;
    return true;
}
static Store *store_new(const char *name) {
    Store *s=calloc(1,sizeof *s);
    if (!s) return NULL;
    obj_init(&s->o,OBJ_OTHER,store_destroy);
    if (name) snprintf(s->name,sizeof s->name,"%s",name);
    s->root=name && !strcasecmp(name,"ROOT");
    if (s->root) {
        int n=0;
        X509 **roots=roots_get(&n);
        if (n && !roots) { obj_put(&s->o); return NULL; }
        for (int i=0;i<n;i++) if (!store_take(s,ctx_new(roots[i]))) {
            for (int j=i+1;j<n;j++) x509_free(roots[j]);
            free(roots);
            obj_put(&s->o);
            return NULL;
        }
        free(roots);
    }
    return s;
}
static bool store_known(const char *n) { // kho hệ thống Windows luôn có sẵn
    static const char *const v[] = { "My", "Root", "CA", "Trust", "Disallowed", "AuthRoot", "TrustedPeople", "TrustedPublisher", "TrustedDevices", "SmartCardRoot", "ClientAuthIssuer", "AddressBook", "UserDS", "REQUEST", "ACRS", "Local NonRemovable Certificates", "Remote Desktop", "WindowsServerUpdateServices" };
    for (size_t i=0;i<sizeof v/sizeof *v;i++) if (!strcasecmp(v[i],n)) return true;
    return false;
}
static u64 store_scoped(Cpu *c, const char *name, u32 scope, bool must) { // must: CERT_STORE_OPEN_EXISTING_FLAG
    const char *b = strrchr(name,'\\');
    if (b) name = b+1;
    if (!*name || strlen(name) >= sizeof(((Store *)0)->name)) return bad(c,INVAL);
    pthread_mutex_lock(&mu);
    Store *s = NULL;
    int i = 0;
    for (; i < STORE_NAMES && named[i]; ++i)
        if (named[i]->scope==scope && !strcasecmp(named[i]->name,name)) { s=named[i]; break; }
    if (!s && must && !store_known(name)) { pthread_mutex_unlock(&mu); return bad(c,NO_FILE); }
    if (!s) {
        // Only the machine/system view exposes the host trust anchors. A query
        // for group policy or enterprise registry stores must not duplicate
        // every anchor into each otherwise empty store.
        s = store_new(scope ? NULL : name);
        if (s) {
            s->scope = scope;
            if (scope) snprintf(s->name,sizeof s->name,"%s",name);
            if (i < STORE_NAMES) named[i] = (Store *)obj_ref(&s->o);
        }
    } else obj_ref(&s->o);
    pthread_mutex_unlock(&mu);
    if (!s) return bad(c,8);
    u64 h=handle_new(&s->o);
    if (!h) obj_put(&s->o);
    return h;
}
static u64 store_named(Cpu *c, const char *name) { return store_scoped(c,name,0,false); }
u64 cert_context_chain(X509 *const *x, int n) {
    if (!x || n<=0) return 0;
    Store *s=store_new(NULL);
    if (!s) return 0;
    for (int i=0;i<n;++i) if (!store_take(s,ctx_new(x509_ref(x[i])))) {
        obj_put(&s->o);
        return 0;
    }
    Ctx *k=ctx_new(x509_ref(x[0]));
    if (!k || !(k->store=handle_new(&s->o))) {
        obj_put(&s->o);
        ctx_put(k);
        return 0;
    }
    if (wow_on) ctx_view(k)->pub.store=(u32)k->store;
    return ctx_public(k);
}
static void pem_cb(void *u, const u8 *d, size_t n) { X509 *x = x509_parse(d, n); if (x) store_take(u, ctx_new(x)); }
static int p7_certs(Span s, void (*cb)(void *, const u8 *, size_t), void *u) { // SignedData: phần certificates [0]
    Der a, id, w, sd, t; int n = 0; if (!der_want(&s, 0x30, &a) || !der_want(&a.body, 6, &id) || !oid_is(id.body, "1.2.840.113549.1.7.2") || !der_want(&a.body, 0xa0, &w) || !der_want(&w.body, 0x30, &sd)) return -1;
    while (der_next(&sd.body, &t)) if (t.tag == 0xa0) { Der e; while (der_next(&t.body, &e)) if (e.tag == 0x30) { cb(u, e.all.p, e.all.n); n++; } } return n;
}
static int load_blob(Store *s, const u8 *p, size_t n) { // PEM, DER, PKCS#7
    int was = s->n; if (pem_each((const char *)p, n, pem_cb, s)) return s->n - was; if (p7_certs((Span){ p, n }, pem_cb, s) < 0) pem_cb(s, p, n); return s->n - was;
}
static u8 *read_all(const char *win, size_t *n) { char h[1024]; if (!path_host(win, h, sizeof h)) return NULL; FILE *f = fopen(h, "rb"); if (!f) return NULL; struct stat st; u8 *b = NULL; if (!fstat(fileno(f), &st) && st.st_size < 64 << 20 && (b = malloc((size_t)st.st_size + 1))) *n = fread(b, 1, (size_t)st.st_size, f); fclose(f); return b; }
API(crypt32, CertOpenStore) { // (loại, mã, prov, cờ, tham số)
    u64 k = arg(c, 0), p = arg(c, 4); char t[1024] = ""; if (k > 0xffff) { const char *s = (const char *)k; k = !strcasecmp(s, "Memory") ? 2 : !strcasecmp(s, "File") ? 8 : !strcasecmp(s, "PKCS7") ? 5 : !strcasecmp(s, "Collection") ? 11 : !strcasecmp(s, "System") || !strcasecmp(s, "SystemRegistry") ? 10 : 0; }
    if (k == 9 || k == 12) snprintf(t, sizeof t, "%s", p ? (char *)p : ""); else if ((k == 10 || k == 13 || k == 8 || k == 14) && p) w2a((u16 *)p, -1, t, sizeof t);
    if (k == 9 || k == 10 || k == 12 || k == 13) {
        u32 scope=U32(3)&0x00ff0000u;
        if (scope==0x20000 || (scope==0x10000 && k<=10)) scope=0;
        return p ? store_scoped(c,t,scope,U32(3)&0x4000) : bad(c, INVAL);
    }
    Store *s = store_new(NULL); if (!s) return bad(c,8); s->collection=(k==11); if (k == 7) snprintf(t, sizeof t, "%s", p ? (char *)p : "");
    if (k == 7 || k == 8) { size_t n = 0; u8 *b = read_all(t, &n); if (!b) { obj_put(&s->o); return bad(c, NO_FILE); } int got = load_blob(s, b, n); free(b); if (!got && n) { obj_put(&s->o); return bad(c, BADTAG); } }
    else if (k == 5 || k == 6) { Blob *b = (Blob *)p; if (!b || load_blob(s, b->p, b->n) < 1) { obj_put(&s->o); return bad(c, BADTAG); } }
    else if (k != 2 && k != 11) { obj_put(&s->o); return bad(c, NO_FILE); }
    u64 h=handle_new(&s->o);
    if (!h) obj_put(&s->o);
    return h;
}
API(crypt32, CertOpenSystemStoreA) { return arg(c, 1) ? store_named(c, P(char, 1)) : bad(c, INVAL); }
API(crypt32, CertOpenSystemStoreW) { char t[256]; if (!arg(c, 1)) return bad(c, INVAL); w2a(P(u16, 1), -1, t, sizeof t); return store_named(c, t); }
API(crypt32, CertCloseStore) { return arg(c, 0) ? handle_close(arg(c, 0)) : 1; }
API(crypt32, CertDuplicateStore) {
    Store *s=store_get(c,arg(c,0));
    if (!s) return 0;
    u64 h=handle_new(&s->o);
    if (!h) obj_put(&s->o);
    return h;
}
// Traversal is linear across all sibling stores. Keep the position in
// the outer store, not the offset remaining inside the last child.
static Ctx *store_raw(Cpu *c,u64 h,int *index) {
    Store *s=store_get(c,h);
    if (!s) return NULL;
    Ctx *r=NULL;
    if (*index>=0 && *index<s->n) r=ctx_ref(s->v[*index]);
    else {
        *index-=s->n;
        for (int j=0;j<s->ncol && !r;++j) r=store_raw(c,s->col[j],index);
    }
    obj_put(&s->o);
    return r;
}
static Ctx *store_at(Cpu *c,u64 h,int *index) {
    pthread_mutex_lock(&mu);
    Ctx *r=store_raw(c,h,index);
    // Immutable DER fields are initialized once by ctx_new.
    pthread_mutex_unlock(&mu);
    return r;
}
// Consume one reference. A repeated or nested store can contain the exact
// same child context more than once. An independent cursor is essential:
// overwriting a shared hint would also break concurrent callers.
static Ctx *store_result(Cpu *c,u64 h,Ctx *r,int index) {
    if (!r) return NULL;
    pthread_mutex_lock(&mu);
    Store *s=store_get(c,h);
    bool view=s && s->collection;
    if (s) obj_put(&s->o);
    if (!view) r->enum_hint=index;
    pthread_mutex_unlock(&mu);
    if (!view) return r;
    Ctx *v=calloc(1,sizeof *v);
    if (!v) { ctx_put(r); set_err(c,8); return NULL; }
    v->enc=r->enc; v->der=r->x->der; v->n=(u32)r->x->n; v->info=r->info;
    v->store=h; v->magic=r->magic; v->x=r->x; v->in=r->in; v->serial=r->serial;
    atomic_init(&v->refs,1);
    v->source=r; v->enum_hint=index;
    if (wow_on && !ctx_prepare32(v)) { ctx_put(v); set_err(c,8); return NULL; }
    return v;
}
static int ctx_index(Cpu *c, u64 h, Ctx *p) {
    // ADD_ALWAYS can create distinct contexts with identical DER. Resuming at
    // the first byte match would return the second context forever.
    if (p->source && p->store==h) {
        int link=p->enum_hint;
        Ctx *test=store_at(c,h,&link);
        bool same=test==p->source;
        if (test) ctx_put(test);
        if (same) return p->enum_hint;
    }
    p=ctx_base(p);
    // A flat store generally has an exact index. Verify membership under
    // the store lock, since an insertion/removal can move its successor.
    pthread_mutex_lock(&mu);
    Store *s=store_get(c,h);
    int at=p->enum_hint;
    bool exact=s && at>=0 && at<s->n && s->v[at]==p;
    if (s) obj_put(&s->o);
    pthread_mutex_unlock(&mu);
    if (exact) return at;
    int equivalent = -1;
    for (int i = 0;; i++) {
        int j = i;
        Ctx *k = store_at(c, h, &j);
        if (!k) return equivalent;
        bool exact = k == p;
        if (!exact && equivalent < 0 && k->x->n == p->x->n &&
                !memcmp(k->x->der, p->x->der, k->x->n)) equivalent = i;
        ctx_put(k);
        if (exact) return i;
    }
}
// Optional, bounded observations. No host name, subject, fingerprint,
// certificate body or key is emitted by this probe.
static void store_trace(u32 kind, int cursor, bool more) {
    static _Thread_local int enabled;
    static _Thread_local unsigned calls;
    static _Atomic unsigned samples;
    if (!enabled) enabled = getenv("VIGIL_CERT_METRICS") ? 1 : -1;
    if (enabled < 0 || calls >= (1u << 30)) return;
    ++calls;
    if (calls > 8 && (calls & (calls - 1))) return;
    if (atomic_fetch_add_explicit(&samples,1,memory_order_relaxed) >= 160) return;
    fprintf(stderr,"[R315CRT] pid=%d tid=%d n=%u kind=%x slot=%d hit=%d\n",getpid(),gettid(),calls,kind,cursor,more);
}
API(crypt32, CertEnumCertificatesInStore) {
    Ctx *p = ctx_ok(arg(c, 1)), *k = NULL;
    u64 h = arg(c, 0);
    pthread_mutex_lock(&mu);
    Store *s = store_get(c, h);
    if (s) {
        // Resume a flat store in O(1). A removal, replacement or collection
        // must still use the original exact-context / equivalent-DER search.
        if (!s->ncol && (!p || (p->enum_hint >= 0 && p->enum_hint < s->n && s->v[p->enum_hint] == p))) {
            int i = p ? p->enum_hint + 1 : 0;
            if (i < s->n) {
                k = ctx_ref(s->v[i]);
                k->enum_hint = i;
                // Game kiểu OpenSSL (d2i_X509) đẩy pbCertEncoded đi; lần duyệt sau phải thấy lại đầu DER.
                if (k->der != k->x->der) k->der = k->x->der;
                if (wow_on && ctx_view(k)) ctx_view(k)->pub.encoded = (u32)(u64)k->x->der;
            }
        } else {
            int i = p ? ctx_index(c, h, p) + 1 : 0;
            int at=i;
            k=store_result(c,h,store_at(c,h,&i),at);
            // store_result keeps the outer cursor across repeated views.
        }
        obj_put(&s->o);
    }
    int at=k?k->enum_hint:-1;
    pthread_mutex_unlock(&mu);
    if (p) ctx_put(p);
    store_trace(~0u,at,k!=NULL);
    return k ? ctx_public(k) : bad(c, NOT_FOUND);
}
static void name_text(Span n, char *o, size_t cap, u32 how, const char *sep);
static bool name_attr(Span n, const char *oid, char *o, size_t cap);
API(crypt32, CertFindCertificateInStore) { // (kho, mã, cờ, kiểu, tham số, trước)
    Ctx *p = ctx_ok(arg(c, 5)); u32 t = U32(3); u64 a = arg(c, 4); int i = p ? ctx_index(c, arg(c, 0), p) + 1 : 0; if (p) ctx_put(p); char want[512] = ""; if (t == 0x80007 || t == 0x80004) w2a((u16 *)a, -1, want, sizeof want); else if (t == 0x70007 || t == 0x70004) snprintf(want, sizeof want, "%s", (char *)a);
    // pvFindPara is a tagged union. The WOW marshaller sees a void pointer,
    // so use the active type to locate its nested buffer exactly once.
    Blob value={0};
    if (t==0x10000 || t==0x40000 || t==0x20007 || t==0x20004 || t==0x60000) {
        if (!a) return bad(c,INVAL);
        if (wow_on) {
            CertBlob32 b32;
            memcpy(&b32,(const u8 *)a+(t==0x60000?sizeof(CertAlg32):0),sizeof b32);
            value=cert_blob64(b32);
        } else value=t==0x60000?((const KeyInfo *)a)->key:*(const Blob *)a;
        if (!value.p && value.n) return bad(c,INVAL);
    }
    for (;; i++) {
        int j = i; Ctx *k = store_at(c, arg(c, 0), &j); if (!k) return bad(c, NOT_FOUND); bool hit = false; Blob *b = &value; u8 h[32]; X509 *x = k->x; char s[1024];
        switch (t) {
        case 0: hit = true; break;
        case 0x10000: mh_once(MH_SHA1, k->x->der, k->x->n, h); hit = b->n == 20 && !memcmp(h, b->p, 20); break;
        case 0x40000: mh_once(MH_MD5, k->x->der, k->x->n, h); hit = b->n == 16 && !memcmp(h, b->p, 16); break;
        case 0x20007: hit = b->n == x->subject.n && !memcmp(b->p, x->subject.p, b->n); break;
        case 0x20004: hit = b->n == x->issuer.n && !memcmp(b->p, x->issuer.p, b->n); break;
        case 0xb0000: {
            if (!a) { ctx_put(k); return bad(c, INVAL); }
            const Info *f=(const Info *)a;
            const CertInfo32 *f32=(const CertInfo32 *)a;
            Blob serial=wow_on ? cert_blob64(f32->serial) : f->serial;
            Blob issuer=wow_on ? cert_blob64(f32->issuer) : f->issuer;
            hit = serial.n==x->serial.n && serial.p && !memcmp(serial.p,k->serial,serial.n) &&
                  issuer.n==x->issuer.n && issuer.p && !memcmp(issuer.p,x->issuer.p,issuer.n);
            break;
        }
        case 0xc0000: { Ctx *q = ctx_ok(a); hit = q && x509_signed_by(q->x, x); break; }
        case 0xd0000: { Ctx *q = ctx_ok(a); hit = q && q->n == k->n && !memcmp(q->der, k->x->der, k->x->n); break; }
        case 0x60000: hit = b->n == k->in.key.key.n && b->n && !memcmp(b->p,k->in.key.key.p,b->n); break;
        case 0x80007: case 0x70007: name_text(x->subject, s, sizeof s, 1, ", "); hit = strcasestr(s, want) != NULL; break;
        case 0x80004: case 0x70004: name_text(x->issuer, s, sizeof s, 1, ", "); hit = strcasestr(s, want) != NULL; break;
        default: ctx_put(k); return bad(c, INVAL);
        }
        if (hit) { store_trace(t,i,true); return ctx_public(store_result(c,arg(c,0),k,i)); }
        ctx_put(k);
    }
}
API(crypt32, CertGetSubjectCertificateFromStore) { u64 *r = arg_home(c); (void)r; Info *f = P(Info, 2); if (!f) return bad(c, INVAL); for (int i = 0;; i++) { int j = i; Ctx *k = store_at(c, arg(c, 0), &j); if (!k) return bad(c, NOT_FOUND); if (f->serial.n == k->in.serial.n && !memcmp(f->serial.p, k->serial, f->serial.n) && f->issuer.n == k->in.issuer.n && !memcmp(f->issuer.p, k->in.issuer.p, f->issuer.n)) return ctx_public(store_result(c,arg(c,0),k,i)); ctx_put(k); } }
API(crypt32, CertCreateCertificateContext) { X509 *x = arg(c, 1) ? x509_parse(P(u8, 1), U32(2)) : NULL; if (!x) return bad(c, BADTAG); return ctx_public(ctx_new(x)); }
API(crypt32, CertDuplicateCertificateContext) { Ctx *k = ctx_ok(arg(c, 0)); return k ? ctx_public(ctx_ref(k)) : 0; }
API(crypt32, CertFreeCertificateContext) { Ctx *k = ctx_ok(arg(c, 0)); if (k) ctx_put(k); return 1; }
static u64 store_add(Cpu *c, u64 h, X509 *x, Ctx *from, u32 how, u64 *out) { // how: CERT_STORE_ADD_*
    Store *s = store_get(c, h); if (!s) { x509_free(x); return 0; } pthread_mutex_lock(&mu); Ctx *k = NULL; int at = -1; for (int i = 0; i < s->n; i++) if (s->v[i]->n == x->n && !memcmp(s->v[i]->der, x->der, x->n)) at = i;
    if (at >= 0 && how == 1) { pthread_mutex_unlock(&mu); obj_put(&s->o); x509_free(x); return bad(c, EXISTS); }
    from=ctx_base(from);
    if (at >= 0 && how != 4) { k=s->v[at]; x509_free(x); }
    else {
        k=ctx_new(x);
        if (!k) goto no_memory;
        if (from) for (Prop *p=from->props;p;p=p->next) {
            Prop *q=malloc(sizeof *q);
            if (!q) { ctx_put(k); goto no_memory; }
            *q=(Prop){k->props,p->id,p->n,malloc((size_t)p->n+1)};
            if (!q->p) { free(q); ctx_put(k); goto no_memory; }
            if (p->n) memcpy(q->p,p->p,p->n);
            k->props=q;
        }
        if (!store_take(s,k)) goto no_memory;
        if (s->root) roots_add(k->x);
    }
    if (out) *out = ctx_public(ctx_ref(k)); pthread_mutex_unlock(&mu); obj_put(&s->o); return 1;
no_memory:
    pthread_mutex_unlock(&mu);
    obj_put(&s->o);
    return bad(c,8);
}
API(crypt32, CertAddEncodedCertificateToStore) { X509 *x = arg(c, 2) ? x509_parse(P(u8, 2), U32(3)) : NULL; return x ? store_add(c, arg(c, 0), x, NULL, U32(4), P(u64, 5)) : bad(c, BADTAG); }
API(crypt32, CertAddCertificateContextToStore) { Ctx *k = ctx_ok(arg(c, 1)); return k ? store_add(c, arg(c, 0), x509_ref(k->x), k, U32(2), P(u64, 3)) : bad(c, INVAL); }
PASS(crypt32, CertAddCertificateLinkToStore, CertAddCertificateContextToStore)
API(crypt32, CertAddEncodedCertificateToSystemStoreA) { u64 h = store_named(c, P(char, 0)); X509 *x = x509_parse(P(u8, 1), U32(2)); u64 r = !h ? 0 : x ? store_add(c, h, x, NULL, 2, NULL) : bad(c, BADTAG); if (h) handle_close(h); return r; }
API(crypt32, CertAddEncodedCertificateToSystemStoreW) { char t[256]; w2a(P(u16, 0), -1, t, sizeof t); u64 h = store_named(c, t); X509 *x = x509_parse(P(u8, 1), U32(2)); u64 r = !h ? 0 : x ? store_add(c, h, x, NULL, 2, NULL) : bad(c, BADTAG); if (h) handle_close(h); return r; }
API(crypt32, CertDeleteCertificateFromStore) {
    Ctx *p=ctx_ok(arg(c,0));
    if (!p) return bad(c,INVAL);
    Ctx *k=ctx_base(p);
    pthread_mutex_lock(&mu);
    Store *s=k->origin;
    if (s) for (int i=0;i<s->n;++i) {
        if (s->v[i]!=k) continue;
        if (s->root) roots_remove(k->x);
        k->origin=NULL;
        --s->n;
        memmove(&s->v[i],&s->v[i+1],(size_t)(s->n-i)*sizeof *s->v);
        for (int j=i;j<s->n;++j) s->v[j]->enum_hint=j;
        s->v[s->n]=NULL;
        ctx_put(k);
        break;
    }
    pthread_mutex_unlock(&mu);
    ctx_put(p);
    return 1;
}
// Called with mu held. Bound pathological trees and reject a back edge
// before acquiring the strong store reference.
static bool store_reaches(Cpu *c,Store *from,Store *to,unsigned depth,unsigned *visited) {
    if (from==to || depth>32 || ++*visited>4096) return true;
    for (int i=0;i<from->ncol;i++) {
        Store *child=store_get(c,from->col[i]);
        if (!child) return true;
        bool hit=store_reaches(c,child,to,depth+1,visited);
        obj_put(&child->o);
        if (hit) return true;
    }
    return false;
}
API(crypt32, CertAddStoreToCollection) {
    Store *s=store_get(c,arg(c,0));
    if (!s) return 0;
    if (!arg(c,1)) { obj_put(&s->o); return 1; }
    Store *a=store_get(c,arg(c,1));
    if (!a) { obj_put(&s->o); return 0; }
    pthread_mutex_lock(&mu);
    unsigned visited=0;
    bool invalid=!s->collection || store_reaches(c,a,s,0,&visited);
    u64 h=!invalid && s->ncol<(int)(sizeof s->col/sizeof s->col[0]) ? handle_new(&a->o) : 0;
    if (h) {
        int i=s->ncol++;
        u32 rank=U32(3);
        while (i && s->priority[i-1]<rank) {
            s->col[i]=s->col[i-1]; s->priority[i]=s->priority[i-1]; i--;
        }
        s->col[i]=h; s->priority[i]=rank;
    }
    pthread_mutex_unlock(&mu);
    if (!h) obj_put(&a->o);
    obj_put(&s->o);
    return h ? 1 : bad(c,invalid?INVAL:8);
}
API(crypt32, CertRemoveStoreFromCollection) {
    Store *s=store_get(c,arg(c,0)),*a=store_get(c,arg(c,1));
    pthread_mutex_lock(&mu);
    if (s && a) for (int i=0;i<s->ncol;i++) {
        Obj *o=handle_get(s->col[i],OBJ_OTHER);
        bool hit=o==&a->o;
        obj_put(o);
        if (!hit) continue;
        handle_close(s->col[i]);
        --s->ncol;
        for (;i<s->ncol;i++) { s->col[i]=s->col[i+1]; s->priority[i]=s->priority[i+1]; }
        break;
    }
    pthread_mutex_unlock(&mu);
    if (s) obj_put(&s->o);
    if (a) obj_put(&a->o);
    return 0;
}
API(crypt32, CertControlStore) { Store *s = store_get(c, arg(c, 0)); if (!s) return 0; obj_put(&s->o); return 1; } // kho luôn mới: đồng bộ và báo đổi không còn gì phải làm
API(crypt32, CertSaveStore) { // (kho, mã, kiểu lưu, đích, đích, cờ): PKCS#7 chỉ gồm chứng chỉ
    Bytes b = { 0 }; if (U32(2) != 2) return bad(c, 50); for (int i = 0;; i++) { int j = i; Ctx *k = store_at(c, arg(c, 0), &j); if (!k) break; bytes_add(&b, k->x->der, k->x->n); ctx_put(k); }
    size_t n = b.n; u8 *o = malloc(n + 128), *q = malloc(n + 128); static const u8 head[] = { 2, 1, 1, 0x31, 0, 0x30, 11, 6, 9, 0x2a, 0x86, 0x48, 0x86, 0xf7, 13, 1, 7, 1 }, sd[] = { 6, 9, 0x2a, 0x86, 0x48, 0x86, 0xf7, 13, 1, 7, 2 }; memcpy(o, head, sizeof head); size_t at = sizeof head; at += der_wrap(0xa0, b.p, n, o + at); o[at++] = 0x31; o[at++] = 0; at = der_wrap(0x30, o, at, q); at = der_wrap(0xa0, q, at, o); memcpy(q, sd, sizeof sd); memcpy(q + sizeof sd, o, at); at = der_wrap(0x30, q, sizeof sd + at, o); bytes_free(&b); free(q);
    u32 to = U32(3); u64 ok = 1; if (to == 2) { Blob *d = P(Blob, 4); if (!d->p) d->n = (u32)at; else if (d->n < at) { d->n = (u32)at; ok = bad(c, MORE); } else { memcpy(d->p, o, at); d->n = (u32)at; } } else if (to == 3 || to == 4) { char t[1024], h[1024]; if (to == 4) w2a(P(u16, 4), -1, t, sizeof t); else snprintf(t, sizeof t, "%s", P(char, 4)); FILE *f = path_host(t, h, sizeof h) ? fopen(h, "wb") : NULL; if (!f || fwrite(o, 1, at, f) != at) ok = bad(c, 5); if (f) fclose(f); } else ok = bad(c, INVAL); free(o); return ok;
}
// ---- thuộc tính ----
API(crypt32, CertGetCertificateContextProperty) { // (ctx, mục, ra, *cỡ)
    Ctx *k = ctx_base(ctx_ok(arg(c, 0))); u32 id = U32(1), *len = P(u32, 3), n = 0; u8 t[64]; const u8 *v = t; if (!k || !len) return bad(c, INVAL);
    // Prop buffers may be replaced concurrently on a duplicate context.
    pthread_mutex_lock(&mu);
    for (Prop *p=k->props;p;p=p->next) if (p->id==id) {
        u32 cap=*len; *len=p->n;
        bool small=arg(c,2) && cap<p->n;
        if (arg(c,2) && !small && p->n) memcpy(P(void,2),p->p,p->n);
        pthread_mutex_unlock(&mu);
        return small ? bad(c,MORE) : 1;
    }
    pthread_mutex_unlock(&mu);
    if (!n) switch (id) { case 3: mh_once(MH_SHA1, k->x->der, k->x->n, t); n = 20; break; case 4: mh_once(MH_MD5, k->x->der, k->x->n, t); n = 16; break; case 107: mh_once(MH_SHA256, k->x->der, k->x->n, t); n = 32; break; case 25: mh_once(MH_MD5, k->in.key.key.p, k->in.key.key.n, t); n = 16; break;
        case 15: mh_once(MH_SHA1, k->x->tbs.p, k->x->tbs.n, t); n = 20; break; case 20: for (u32 i = 0; i < k->in.next; i++) if (!strcmp(k->in.ext[i].oid, "2.5.29.14") && k->in.ext[i].v.n > 2) { v = k->in.ext[i].v.p + 2; n = k->in.ext[i].v.n - 2; } if (!n) { mh_once(MH_SHA1, k->in.key.key.p, k->in.key.key.n, t); n = 20; } break; }
    if (!n) return bad(c, NOT_FOUND);
    u32 cap = *len; *len = n; if (!arg(c, 2)) return 1; if (cap < n) return bad(c, MORE); memcpy(P(void, 2), v, n); return 1;
}
API(crypt32, CertSetCertificateContextProperty) {
    Ctx *k=ctx_base(ctx_ok(arg(c,0)));
    u32 id=U32(1);
    if (!k) return bad(c,INVAL);
    Prop *next=NULL;
    if (arg(c,3)) {
        u64 value=arg(c,3);
        Blob blob={0};
        if (id==5 || id==1) {
            blob.n=wow_on ? 4 : 8;
            blob.p=(u8 *)&value;
        } else if (wow_on) {
            CertBlob32 b32;
            memcpy(&b32,P(void,3),sizeof b32);
            blob=cert_blob64(b32);
        } else memcpy(&blob,P(void,3),sizeof blob);
        if (blob.n && !blob.p) return bad(c,INVAL);
        next=calloc(1,sizeof *next);
        if (!next || !(next->p=malloc((size_t)blob.n+1))) {
            free(next);
            return bad(c,8);
        }
        next->id=id;
        next->n=blob.n;
        if (blob.n) memcpy(next->p,blob.p,blob.n);
        next->p[blob.n]=0;
    }
    // Publish a complete value, preserving the existing one on allocation failure.
    pthread_mutex_lock(&mu);
    Prop **slot=&k->props;
    while (*slot && (*slot)->id!=id) slot=&(*slot)->next;
    Prop *old=*slot;
    if (old) *slot=old->next;
    if (next) { next->next=k->props; k->props=next; }
    pthread_mutex_unlock(&mu);
    if (old) { free(old->p); free(old); }
    return 1;
}
API(crypt32, CertEnumCertificateContextProperties) {
    Ctx *k=ctx_base(ctx_ok(arg(c,0)));
    static const u32 own[]={3,4,107};
    u32 prev=U32(1);
    if(!k)return 0;
    if(!prev)return own[0];
    for(int i=0;i<2;i++)if(own[i]==prev)return own[i+1];
    pthread_mutex_lock(&mu);
    Prop *p=k->props;
    if(prev!=107) { while(p && p->id!=prev)p=p->next; if(p)p=p->next; }
    while(p && (p->id==3 || p->id==4 || p->id==107))p=p->next;
    u32 id=p?p->id:0;
    pthread_mutex_unlock(&mu);
    return id;
}
// ---- tên X.500 ----
static const struct { const char *oid, *key; } keys[] = { { "2.5.4.3", "CN" }, { "2.5.4.6", "C" }, { "2.5.4.7", "L" }, { "2.5.4.8", "S" }, { "2.5.4.10", "O" }, { "2.5.4.11", "OU" }, { "1.2.840.113549.1.9.1", "E" }, { "0.9.2342.19200300.100.1.25", "DC" }, { "2.5.4.5", "SERIALNUMBER" }, { "2.5.4.9", "STREET" }, { "2.5.4.12", "T" }, { "2.5.4.42", "G" }, { "2.5.4.4", "SN" } };
static void val_text(Der v, char *o, size_t cap) { // PrintableString, UTF8String, BMPString...
    if (v.tag == 0x1e) { u16 w[256]; size_t n = v.body.n / 2; if (n > 255) n = 255; for (size_t i = 0; i < n; i++) w[i] = (u16)(v.body.p[2 * i] << 8 | v.body.p[2 * i + 1]); w2a(w, (i64)n, o, cap); } else snprintf(o, cap, "%.*s", (int)(v.body.n < 1000 ? v.body.n : 1000), (const char *)v.body.p);
}
// CERT_NAME_STR_REVERSE_FLAG reverses the RDNs, not the attributes of one RDN.
// Keep the common case on the stack. Use the same formatting for both name APIs.
static const char *rdn_sep(u32 flags) {
    return flags & 0x40000000u ? "; " : flags & 0x08000000u ? "\r\n" : ", ";
}
static void name_text(Span n, char *o, size_t cap, u32 flags, const char *sep) {
    Der q, set, at, id, v;
    if (!cap) return;
    *o = 0;
    if (!der_want(&n, 0x30, &q)) return;
    u32 how = flags & 0xffff;
    if (!how) how = 1;
    bool reverse = !!(flags & 0x02000000u);
    Span local[16], *rdns = local, list = q.body;
    size_t count = 0, k = 0;
    if (reverse) {
        while (der_want(&list, 0x31, &set)) count++;
        if (count > sizeof(local) / sizeof(*local) &&
            !(rdns = calloc(count, sizeof(*rdns)))) return;
        list = q.body;
        for (size_t i = 0; i < count; i++) {
            if (!der_want(&list, 0x31, &set)) goto done;
            rdns[i] = set.body;
        }
    }
    for (;;) {
        if (reverse) {
            if (!count) break;
            set.body = rdns[--count];
        } else if (!der_want(&list, 0x31, &set)) break;
        for (bool first = true; der_want(&set.body, 0x30, &at); first = false) {
            char t[1024], oid[64], pre[80] = "";
            if (!der_want(&at.body, 6, &id) || !der_next(&at.body, &v)) goto done;
            val_text(v, t, sizeof t);
            if (how != 1) {
                oid_text(id.body, oid, sizeof oid);
                const char *key = NULL;
                for (size_t i = 0; how == 3 && i < sizeof keys / sizeof *keys; i++)
                    if (!strcmp(keys[i].oid, oid)) { key = keys[i].key; break; }
                snprintf(pre, sizeof pre, "%s%s=", !key && how == 3 ? "OID." : "", key ? key : oid);
            }
            const char *join = !k ? "" : first ? sep : flags & 0x20000000u ? " " : " + ";
            size_t a = strlen(join), b = strlen(pre), len = strlen(t), extra = 0;
            bool quote = !(flags & 0x10000000u) && (!len || isspace((u8)t[0]) ||
                         isspace((u8)t[len-1]) || strpbrk(t, ",+\"=<>#;\r\n"));
            if (quote) {
                extra = 2;
                for (size_t i = 0; i < len; i++) extra += t[i] == '"';
            }
            if (a + b + len + extra >= cap - k) goto done;
            memcpy(o + k, join, a); k += a;
            memcpy(o + k, pre, b); k += b;
            if (quote) o[k++] = '"';
            for (size_t i = 0; i < len; i++) {
                if (quote && t[i] == '"') o[k++] = '"';
                o[k++] = t[i];
            }
            if (quote) o[k++] = '"';
            o[k] = 0;
        }
    }
done:
    if (rdns != local) free(rdns);
}
static bool name_attr(Span n, const char *oid, char *o, size_t cap) { Der q, set, at, id, v; bool hit = false; if (!der_want(&n, 0x30, &q)) return false; while (der_want(&q.body, 0x31, &set)) while (der_want(&set.body, 0x30, &at)) if (der_want(&at.body, 6, &id) && der_next(&at.body, &v) && oid_is(id.body, oid)) { val_text(v, o, cap); hit = true; } return hit; }
static u32 text_out(const char *s, u64 out, u32 cap, bool wide) {
    u32 n = (wide ? (u32)a2w(s, -1, NULL, 0) : (u32)strlen(s)) + 1;
    if (!out || !cap) return n;
    if (wide) a2w(s, -1, (u16 *)out, cap);
    else snprintf((char *)out, cap, "%s", s);
    return n < cap ? n : cap;
}
// Friendly names are mutable UTF-16 properties shared by duplicated contexts.
// Do not keep a property pointer after releasing mu or write guest memory under it.
static u32 friendly_display(Ctx *k, u64 out, u32 cap, bool wide) {
    k = ctx_base(k);
    u16 local[128], *s = local;
    size_t chars = 0;
    bool found = false;
    pthread_mutex_lock(&mu);
    for (Prop *p = k->props; p; p = p->next) if (p->id == 11) {
        const u16 *value = (const u16 *)p->p;
        while (chars < p->n / 2 && value[chars]) chars++;
        if (chars > sizeof(local)/sizeof(*local)) s = malloc(chars * sizeof(*s));
        if (s) {
            if (chars) memcpy(s, value, chars * sizeof(*s));
            found = true;
        }
        break;
    }
    pthread_mutex_unlock(&mu);
    if (!found) return 0;
    u32 n;
    if (wide) {
        n = (u32)chars + 1;
        if (out && cap) {
            if (n > cap) n = cap;
            memcpy((u16 *)out, s, (n - 1) * sizeof(*s));
            ((u16 *)out)[n-1] = 0;
        }
    } else {
        n = (u32)w2a(s, (i64)chars, (char *)out, out ? cap : 0) + 1;
        if (out && cap && n > cap) n = cap;
    }
    if (s != local) free(s);
    return n;
}
static u64 get_name(Cpu *c, bool wide) {
    Ctx *k = ctx_ok(arg(c, 0));
    char t[4096] = "";
    if (!k) return text_out("", arg(c, 4), U32(5), wide);
    Span n = U32(2) & 1 ? k->x->issuer : k->x->subject;
    Span s = U32(2) & 1 ? (Span){0} : k->x->san;
    Der d;
    switch (U32(1)) {
    case 1:
        while (der_next(&s, &d)) if (d.tag == 0x81) { val_text(d, t, sizeof t); break; }
        if (!*t) name_attr(n, "1.2.840.113549.1.9.1", t, sizeof t);
        break;
    case 2: {
        u32 flags = 1;
        if (arg(c, 3)) memcpy(&flags, P(void, 3), sizeof flags);
        name_text(n, t, sizeof t, flags, rdn_sep(flags));
        break;
    }
    case 3: {
        const char *oid = arg(c, 3) > 0xffff ? P(char, 3) : "2.5.4.3";
        name_attr(n, oid, t, sizeof t);
        break;
    }
    case 4: case 5: {
        if (U32(1) == 5) {
            u32 have = friendly_display(k, arg(c, 4), U32(5), wide);
            if (have) return have;
        }
        static const char *const o[] = { "2.5.4.3", "2.5.4.11", "2.5.4.10", "1.2.840.113549.1.9.1" };
        for (int i = 0; i < 4 && !*t; i++) name_attr(n, o[i], t, sizeof t);
        if (!*t) while (der_next(&s, &d)) if (d.tag == 0x81) { val_text(d, t, sizeof t); break; }
        if (!*t) {
            Der q, set, a, id;
            if (der_want(&n, 0x30, &q) && der_want(&q.body, 0x31, &set) &&
                der_want(&set.body, 0x30, &a) && der_want(&a.body, 6, &id) &&
                der_next(&a.body, &d)) val_text(d, t, sizeof t);
        }
        break;
    }
    case 6: case 7: {
        u8 tag = U32(1) == 6 ? 0x82 : 0x86;
        while (der_next(&s, &d)) if (d.tag == tag) { val_text(d, t, sizeof t); break; }
        if (!*t && tag == 0x82) name_attr(n, "2.5.4.3", t, sizeof t);
        break;
    }
    }
    return text_out(t, arg(c, 4), U32(5), wide);
}
API(crypt32, CertGetNameStringA) { return get_name(c, false); }
API(crypt32, CertGetNameStringW) { return get_name(c, true); }
static u64 name_to_str(Cpu *c, bool wide) {
    Blob *b = P(Blob, 1);
    char t[4096];
    u32 f = U32(2);
    if (!b || (!b->p && b->n)) return bad(c, INVAL);
    name_text((Span){ b->p, b->n }, t, sizeof t, f, rdn_sep(f));
    return text_out(t, arg(c, 3), U32(4), wide);
}
API(crypt32, CertNameToStrA) { return name_to_str(c, false); } API(crypt32, CertNameToStrW) { return name_to_str(c, true); }
static size_t name_make(const char *s, u8 *out, size_t cap) { // "CN=a, O=b" -> DER, 0 nếu sai cú pháp
    u8 all[2048]; size_t n = 0; while (*s) {
        while (*s == ' ' || *s == ',' || *s == ';') s++; if (!*s) break; const char *eq = strchr(s, '='); char key[64], v[512]; if (!eq || eq - s > 60) return 0; snprintf(key, sizeof key, "%.*s", (int)(eq - s), s); s = eq + 1; while (*s == ' ') s++; size_t k = 0; if (*s == '"') { for (s++; *s && k < 511; s++) { if (*s == '"') { if (s[1] != '"') { s++; break; } s++; } v[k++] = *s; } } else while (*s && *s != ',' && *s != ';' && *s != '+' && k < 511) v[k++] = *s++; while (k && v[k - 1] == ' ') k--;
        const char *oid = NULL; for (size_t i = 0; i < sizeof keys / sizeof *keys; i++) if (!strcasecmp(keys[i].key, key)) oid = keys[i].oid; if (!oid && !strncasecmp(key, "OID.", 4)) oid = key + 4; if (!oid && *key >= '0' && *key <= '2') oid = key; if (!oid) return 0;
        u8 a[640], b[700], o[40]; size_t on = oid_make(oid, o, sizeof o), at = der_wrap(6, o, on, a); if (!on) return 0; bool ps = true; for (size_t i = 0; i < k; i++) ps &= (u8)v[i] < 128 && (isalnum((u8)v[i]) || strchr(" '()+,-./:=?", v[i])); at += der_wrap(!strcmp(oid, "1.2.840.113549.1.9.1") ? 0x16 : ps ? 0x13 : 0x0c, v, k, a + at); at = der_wrap(0x30, a, at, b); at = der_wrap(0x31, b, at, a); if (n + at > sizeof all) return 0; memcpy(all + n, a, at); n += at;
    }
    size_t need = der_wrap(0x30, all, n, NULL); if (out && need <= cap) der_wrap(0x30, all, n, out); return need;
}
static u64 str_to_name(Cpu *c, bool wide) { char t[1024]; if (wide) w2a(P(u16, 1), -1, t, sizeof t); else snprintf(t, sizeof t, "%s", P(char, 1)); u32 *len = P(u32, 5); size_t n = name_make(t, P(u8, 4), arg(c, 4) ? *len : 0); if (!n) return bad(c, 0x80092023u); u32 cap = *len; *len = (u32)n; return !arg(c, 4) || cap >= n ? 1 : bad(c, MORE); }
API(crypt32, CertStrToNameA) { return str_to_name(c, false); } API(crypt32, CertStrToNameW) { return str_to_name(c, true); }
// Certificate usage metadata. A property can narrow the extension. Absent
// usage information and a present but empty intersection have different
// meanings on Windows. Never turn malformed input into an empty success.
typedef struct { Span ids[256]; u32 n; bool present; } CertUsage;
static bool usage_parse(Span encoded,CertUsage *list) {
    Der seq,item;
    if(!der_want(&encoded,0x30,&seq)||encoded.n)return false;
    list->present=true;
    while(seq.body.n) {
        if(list->n>=256 || !der_want(&seq.body,6,&item) || !item.body.n ||
           item.body.n>96 || (item.body.p[item.body.n-1]&0x80))return false;
        list->ids[list->n++]=item.body;
    }
    return true;
}
static bool usage_contains(const CertUsage *list,Span id) {
    for(u32 i=0;i<list->n;i++)
        if(id.n==list->ids[i].n && !memcmp(id.p,list->ids[i].p,id.n))return true;
    return false;
}
static u32 usage_size(u32 n,bool aligned) { return aligned?(n+7u)&~7u:n; }
static void usage_pointer(u8 *where,const void *p) {
    if(wow_on) { u32 v=(u32)(u64)p; memcpy(where,&v,4); }
    else memcpy(where,&p,8);
}
static u64 usage_output(Cpu *c,const CertUsage *ext,const CertUsage *prop,u32 flags,u8 *dst,u32 *bytes) {
    const CertUsage *primary=ext->present?ext:prop;
    bool both=ext->present && prop->present;
    const bool aligned=(flags&6)!=0;
    if(aligned && !primary->present) return bad(c,NOT_FOUND);
    const u32 ptr=wow_on?4:8;
    u32 strings=0,n=0;
    char oid[512];
    for(u32 i=0;i<primary->n;i++) {
        Span id=primary->ids[i];
        if(both && !usage_contains(prop,id))continue;
        oid_text(id,oid,sizeof oid);
        strings+=usage_size((u32)strlen(oid)+1,aligned);
        n++;
    }
    u32 offset=2*ptr+usage_size(n*ptr,aligned);
    const u32 need=offset+strings,cap=dst?*bytes:0;
    *bytes=need;
    if(dst) {
        if(cap<need)return bad(c,MORE);
        if(wow_on && (u64)dst>UINT32_MAX-need)return bad(c,INVAL);
        memset(dst,0,need);
        memcpy(dst,&n,4);
        if(n)usage_pointer(dst+ptr,dst+2*ptr);
        u32 pos=2*ptr;
        for(u32 i=0;i<primary->n;i++) {
            Span id=primary->ids[i];
            if(both && !usage_contains(prop,id))continue;
            oid_text(id,oid,sizeof oid);
            u32 len=(u32)strlen(oid)+1;
            usage_pointer(dst+pos,dst+offset);
            memcpy(dst+offset,oid,len);
            pos+=ptr;
            offset+=usage_size(len,aligned);
        }
    }
    if(!n)set_err(c,primary->present?0:NOT_FOUND);
    else if(!aligned && !prop->present)set_err(c,NOT_FOUND);
    return 1;
}
API(crypt32, CertGetEnhancedKeyUsage) {
    Ctx *k=ctx_base(ctx_ok(arg(c,0)));
    u32 *bytes=P(u32,3),flags=U32(1);
    if(!k || !bytes)return bad(c,INVAL);
    CertUsage ext={0},prop={0};
    if(!(flags&4)) {
        for(u32 i=0;i<k->in.next;i++) {
            const Ext *e=k->in.ext+i;
            if(strcmp(e->oid,"2.5.29.37"))continue;
            if(ext.present || !usage_parse((Span){e->v.p,e->v.n},&ext))return bad(c,BADTAG);
        }
    }
    u8 *copy=NULL;
    if(!(flags&2)) {
        u32 len=0;
        pthread_mutex_lock(&mu);
        const Prop *p=k->props;
        while(p && p->id!=9)p=p->next; // CERT_ENHKEY_USAGE_PROP_ID
        const bool present=p!=NULL;
        if(p && p->n && p->n<=(1u<<20)) {
            len=p->n;
            copy=malloc(len);
            if(copy)memcpy(copy,p->p,len);
        }
        pthread_mutex_unlock(&mu);
        if(present) {
            if(!len)return bad(c,BADTAG);
            if(!copy)return bad(c,8);
            if(!usage_parse((Span){copy,len},&prop)) {free(copy);return bad(c,BADTAG);}
        }
    }
    u64 r=usage_output(c,&ext,&prop,flags,P(u8,2),bytes);
    free(copy);
    return r;
}
API(crypt32, CertGetIntendedKeyUsage) {
    Info *f=P(Info,1);
    u32 n=U32(3);
    if(!f || (n && !arg(c,2)))return bad(c,INVAL);
    if(n)memset(P(void,2),0,n);
    for(u32 i=0;i<f->next;i++) {
        const CertExt32 *low=(const CertExt32 *)f->ext;
        const char *oid=wow_on?(const char *)(u64)low[i].oid:f->ext[i].oid;
        if(!oid || strcmp(oid,"2.5.29.15"))continue;
        Blob b=wow_on?cert_blob64(low[i].value):f->ext[i].v;
        Span s={b.p,b.n};Der d;
        if(!b.p || !der_want(&s,3,&d) || s.n || !d.body.n || d.body.p[0]>7)return bad(c,BADTAG);
        if(n)memcpy(P(void,2),d.body.p+1,n<d.body.n-1?n:d.body.n-1);
        return 1;
    }
    set_err(c,0);
    return 0;
}
// ---- chữ ký và băm ----
static int alg_of(u32 id) { return id == 0x8003 ? MH_MD5 : id == 0x8004 || !id ? MH_SHA1 : id == 0x800c ? MH_SHA256 : id == 0x800d ? MH_SHA384 : id == 0x800e ? MH_SHA512 : 0; }
static u64 hash_out(Cpu *c, int a, const void *p, u32 n, u64 out, u32 *len) { if (!a) return bad(c, 0x80090008u); u32 hs = mh_size(a), cap = *len; *len = hs; if (!out) return 1; if (cap < hs) return bad(c, MORE); mh_once(a, p, n, (u8 *)out); return 1; }
API(crypt32, CryptHashCertificate) { return hash_out(c, alg_of(U32(1)), P(void, 3), U32(4), arg(c, 5), P(u32, 6)); }
API(crypt32, CryptHashCertificate2) { char t[32]; w2a(P(u16, 0), -1, t, sizeof t); int a = !strcasecmp(t, "SHA1") ? MH_SHA1 : !strcasecmp(t, "SHA256") ? MH_SHA256 : !strcasecmp(t, "SHA384") ? MH_SHA384 : !strcasecmp(t, "SHA512") ? MH_SHA512 : !strcasecmp(t, "MD5") ? MH_MD5 : 0; return hash_out(c, a, P(void, 3), U32(4), arg(c, 5), P(u32, 6)); }
API(crypt32, CryptHashToBeSigned) { Span s = { P(u8, 2), U32(3) }; Der q, t; if (!der_want(&s, 0x30, &q) || !der_want(&q.body, 0x30, &t)) return bad(c, BADTAG); X509 *x = x509_parse(P(u8, 2), U32(3)); int a = MH_SHA1; if (x) { Der al, id; Span v = x->sigalg; if (der_want(&v, 0x30, &al) && der_want(&al.body, 6, &id)) a = oid_is(id.body, "1.2.840.113549.1.1.11") || oid_is(id.body, "1.2.840.10045.4.3.2") ? MH_SHA256 : oid_is(id.body, "1.2.840.113549.1.1.12") || oid_is(id.body, "1.2.840.10045.4.3.3") ? MH_SHA384 : MH_SHA1; x509_free(x); } return hash_out(c, a, t.all.p, (u32)t.all.n, arg(c, 4), P(u32, 5)); }
API(crypt32, CryptVerifyCertificateSignatureEx) { // (prov, mã, loại chủ thể, chủ thể, loại người ký, người ký, cờ, 0)
    X509 *x = NULL; bool own = false, ok = false; if (U32(2) == 1) { Blob *b = P(Blob, 3); x = x509_parse(b->p, b->n); own = true; } else if (U32(2) == 2) { Ctx *k = ctx_ok(arg(c, 3)); x = k ? k->x : NULL; } if (!x) return bad(c, BADTAG);
    if (U32(4) == 2) { Ctx *k = ctx_ok(arg(c, 5)); ok = k && sig_verify(x->sigalg, &k->x->key, x->tbs.p, x->tbs.n, x->sig); } else if (U32(4) == 1) { KeyInfo *i = P(KeyInfo, 5); u8 o[64], a[256], *b = malloc(i->key.n + 700ull), *t = b + i->key.n + 100; size_t on = oid_make(i->oid, o, sizeof o), n = der_wrap(6, o, on, a); if (i->par.n < 180) { memcpy(a + n, i->par.p, i->par.n); n += i->par.n; } n = der_wrap(0x30, a, n, t); b[0] = 0; memcpy(b + 1, i->key.p, i->key.n); u8 *all = malloc(i->key.n + 700ull); memcpy(all, t, n); n += der_wrap(3, b, i->key.n + 1ull, all + n); u8 *sp = malloc(n + 16); n = der_wrap(0x30, all, n, sp); PubKey pk; if (spki_parse((Span){ sp, n }, &pk)) { ok = sig_verify(x->sigalg, &pk, x->tbs.p, x->tbs.n, x->sig); } pubkey_drop(&pk); free(b); free(all); free(sp); }
    else if (U32(4) == 4) ok = sig_verify(x->sigalg, &x->key, x->tbs.p, x->tbs.n, x->sig); if (own) x509_free(x); return ok ? 1 : bad(c, 0x80090006u); // NTE_BAD_SIGNATURE
}
API(crypt32, CryptVerifyCertificateSignature) { Blob b = { U32(3), 0, P(u8, 2) }; u64 f = api_address("crypt32", "CryptVerifyCertificateSignatureEx"); return guest_call(c, f, 8, (u64[]){ 0, 1, 1, (u64)&b, 1, arg(c, 4), 0, 0 }); }
static u64 verify_with(Cpu *c, Ctx *k, Ctx *i, u32 *f) { u32 w = *f; *f = 0; if (w & 1 && !sig_verify(k->x->sigalg, &i->x->key, k->x->tbs.p, k->x->tbs.n, k->x->sig)) *f |= 1; i64 now = time(NULL); if (w & 2 && (now < k->x->from || now > k->x->to)) *f |= 2; (void)c; return 1; }
API(crypt32, CertVerifySubjectCertificateContext) { Ctx *k = ctx_ok(arg(c, 0)), *i = ctx_ok(arg(c, 1)); u32 *f = P(u32, 2); if (!k || !f || (*f & 1 && !i)) return bad(c, INVAL); return verify_with(c, k, i ? i : k, f); }
API(crypt32, CertGetIssuerCertificateFromStore) { // (kho, ctx, trước, *cờ)
    Ctx *k = ctx_ok(arg(c, 1)), *p = ctx_ok(arg(c, 2)); if (!k) return bad(c, INVAL); if (k->x->issuer.n == k->x->subject.n && !memcmp(k->x->issuer.p, k->x->subject.p, k->x->issuer.n)) { if (p) ctx_put(p); return bad(c, 0x80092007u); } int i = p ? ctx_index(c, arg(c, 0), p) + 1 : 0; if (p) ctx_put(p);
    for (;; i++) { int j = i; Ctx *q = store_at(c, arg(c, 0), &j); if (!q) return bad(c, NOT_FOUND); if (q->x->subject.n == k->x->issuer.n && !memcmp(q->x->subject.p, k->x->issuer.p, q->x->subject.n)) { if (arg(c, 3)) verify_with(c, k, q, P(u32, 3)); return ctx_public(store_result(c,arg(c,0),q,i)); } ctx_put(q); }
}
// ---- chuỗi ----
typedef struct { u32 err, info; } Trust;
typedef struct { u32 n, pad; Ctx *cert; Trust t; u64 rev, issuance, app, extra; } Elem; // CERT_CHAIN_ELEMENT
typedef struct { u32 n, p0; Trust t; u32 count, p1; Elem **el; u64 trust; u32 has, fresh; } Simple;
typedef struct { u32 n; Trust t; u32 count; Simple **ch; u32 low, p1; u64 lower; u32 has, fresh; u8 id[16]; u32 magic; _Atomic int refs; Simple one, *pone; Elem e[10], *pe[10]; } Chain;
static u32 trust_bits(u32 e) { return (e & VE_DATE ? 1 : 0) | (e & VE_SIG ? 8 : 0) | (e & VE_USAGE ? 0x10 : 0) | (e & VE_UNTRUSTED && !(e & VE_PARTIAL) ? 0x20 : 0) | (e & VE_PARTIAL ? 0x10000 : 0) | (e & VE_BAD ? 0x100 : 0); }
// QA only. Same clock as socket events, no hostnames or certificate contents.
typedef struct { unsigned id; long long ms; } CertSpan;
static long long cert_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}
static CertSpan cert_begin(const char *op) {
    static _Atomic unsigned seq;
    if (atomic_load(&seq) >= 80 || !getenv("VIGIL_HISTORY")) return (CertSpan){0};
    unsigned id = atomic_fetch_add(&seq, 1) + 1;
    if (id > 80) return (CertSpan){0};
    int saved = errno;
    long long ms = cert_ms();
    fprintf(stderr, "[R21CERT] pid=%d ms=%lld id=%u begin=%s\n", (int)getpid(), ms, id, op);
    errno = saved;
    return (CertSpan){id, ms};
}
static void cert_end(CertSpan t, u32 code) {
    int saved = errno;
    long long ms = cert_ms();
    fprintf(stderr, "[R21CERT] pid=%d ms=%lld id=%u elapsed_ms=%lld code=%08x\n",
            (int)getpid(), ms, t.id, ms-t.ms, (unsigned)code);
    errno = saved;
}
static u64 cert_inner_chain(Cpu *c, u32 *result) { // (máy, ctx, giờ, kho thêm, tham số, cờ, 0, ra)
    Ctx *k = ctx_ok(arg(c, 1)); u64 *out = P(u64, 7); if (!k || !out) return bad(c, INVAL); X509 *v[64], *path[10]; int n = 1, np = 0; v[0] = k->x; Ctx *hold[64]; int nh = 0;
    for (int i = 0; arg(c, 3) && n < 60; i++) { int j = i; Ctx *q = store_at(c, arg(c, 3), &j); if (!q) break; hold[nh++] = q; v[n++] = q->x; } u64 ca = store_named(c, "CA"); for (int i = 0; ca && n < 60; i++) { int j = i; Ctx *q = store_at(c, ca, &j); if (!q) break; hold[nh++] = q; v[n++] = q->x; } if (ca) handle_close(ca);
    bool server = false; const u8 *para = P(u8, 4); if (para && *(u32 *)para >= 32) { u32 cnt = *(u32 *)(para + 16); char **o = *(char ***)(para + 24); for (u32 i = 0; i < cnt && o; i++) server |= !strcmp(o[i], "1.3.6.1.5.5.7.3.1"); } // RequestedUsage
    i64 now = arg(c, 2) ? from_ft(*P(u64, 2)) : time(NULL); u32 e = x509_verify(v, n, NULL, now, server, path, &np, 10); Chain *r = calloc(1, sizeof *r); for (int i = 0; i < nh; i++) ctx_put(hold[i]);
    r->n = 72; r->t.err = r->one.t.err = trust_bits(e); r->t.info = r->one.t.info = 0x100; r->count = 1; r->pone = &r->one; r->ch = &r->pone; r->magic = 0x4e494843; atomic_init(&r->refs, 1); r->one.n = 56; r->one.count = (u32)np; r->one.el = r->pe;
    for (int i = 0; i < np; i++) { bool self_ = path[i]->issuer.n == path[i]->subject.n && !memcmp(path[i]->issuer.p, path[i]->subject.p, path[i]->issuer.n); u32 b = 0; if (now < path[i]->from || now > path[i]->to) b |= 1; if (self_ && i == np - 1 && e & VE_UNTRUSTED) b |= 0x20; if (!i) b |= trust_bits(e) & 0x110; r->e[i] = (Elem){ 56, 0, ctx_new(path[i]), { b, self_ ? 0xc : 4 }, 0, 0, 0, 0 }; r->pe[i] = &r->e[i]; } *result = r->t.err; *out = (u64)r; return 1;
}
API(crypt32, CertGetCertificateChain) {
    CertSpan t = cert_begin("chain");
    u32 result = 0;
    u64 ok = cert_inner_chain(c, &result);
    if (t.id) cert_end(t, ok ? result : get_err(c));
    return ok;
}
static Chain *chain_ok(u64 p) { Chain *r = (Chain *)p; return r && r->magic == 0x4e494843 ? r : NULL; }
API(crypt32, CertFreeCertificateChain) { Chain *r = chain_ok(arg(c, 0)); if (r && atomic_fetch_sub(&r->refs, 1) == 1) { for (u32 i = 0; i < r->one.count; i++) ctx_put(r->e[i].cert); r->magic = 0; free(r); } return 0; }
API(crypt32, CertDuplicateCertificateChain) { Chain *r = chain_ok(arg(c, 0)); if (r) atomic_fetch_add(&r->refs, 1); return (u64)r; }
static u64 cert_inner_policy(Cpu *c, u32 *result) { // (chính sách, chuỗi, tham số {cb, cờ, thêm}, ra {cb, lỗi, chuỗi, mắt, thêm})
    Chain *r = chain_ok(arg(c, 1)); u32 *o = P(u32, 3), pol = U32(0); const u8 *pa = P(u8, 2); if (!r || !o) return bad(c, INVAL); if (arg(c, 0) > 0xffff || pol < 1 || pol > 8) return bad(c, NO_FILE); u32 fl = pa && *(u32 *)pa >= 8 ? *(u32 *)(pa + 4) : 0, t = r->t.err, e = 0; i32 ch = 0, el = 0; const u8 *x = pa && *(u32 *)pa >= 16 ? *(const u8 *const *)(pa + 8) : NULL;
    if (pol == 4 && x && *(u32 *)x >= 24) { u32 ck = *(u32 *)(x + 8); if (ck & 0x100) t &= ~0x10020u; if (ck & 0x2000) t &= ~1u; if (ck & 0x200) t &= ~0x10u; } // fdwChecks của SSL_EXTRA_CERT_CHAIN_POLICY_PARA
    if (fl & 0x10) t &= ~0x20u; if (fl & 0xf) t &= ~1u; if (fl & 0x20) t &= ~0x10u;
    if (t & 8) e = 0x80096004u; else if (t & 0x10000) e = 0x800B010Au, el = (i32)r->one.count - 1; else if (t & 0x20) e = 0x800B0109u, el = (i32)r->one.count - 1; else if (t & 1) { e = 0x800B0101u; for (u32 i = 0; i < r->one.count; i++) if (r->e[i].t.err & 1) { el = (i32)i; break; } } else if (t & 0x10) e = 0x800B0110u; else if (t & 0x100) e = 0x800B010Au; // CERT_E_CHAINING, UNTRUSTEDROOT, EXPIRED, WRONG_USAGE
    if (!e && pol == 4 && r->one.count) { X509 *lf = r->e[0].cert->x; if (x && *(u32 *)x >= 24) { u64 nm = *(u64 *)(x + 16); char h[256]; if (nm && !(*(u32 *)(x + 8) & 0x1000)) { w2a((u16 *)nm, -1, h, sizeof h); if (!x509_host(lf, h)) e = 0x800B010Fu; } if (*(u32 *)(x + 4) == 2 && lf->has_eku && !lf->server_ok) e = 0x800B0110u; } } // CERT_E_CN_NO_MATCH
    if (!e && pol == 5) for (u32 i = 1; i < r->one.count && !e; i++) { const X509 *z = r->e[i].cert->x; if (z->version && (!z->has_bc || !z->ca)) e = 0x80096019u, el = (i32)i; } /* TRUST_E_BASIC_CONSTRAINTS */ if (!e && pol == 7) { e = 0x800B0109u; el = (i32)r->one.count - 1; } // gốc của Microsoft: kho của máy không có danh sách riêng đó
    *result = e; o[1] = e; ((i32 *)o)[2] = e ? ch : -1; ((i32 *)o)[3] = e ? el : -1; return 1;
}
API(crypt32, CertVerifyCertificateChainPolicy) {
    CertSpan t = cert_begin("policy");
    u32 result = 0;
    u64 ok = cert_inner_policy(c, &result);
    if (t.id) cert_end(t, ok ? result : get_err(c));
    return ok;
}
// ---- CryptQueryObject: đọc tệp hay khối chứng chỉ ----
#include "cert189.inc"
API(crypt32, CryptQueryObject) {
    size_t n=0;
    u8 *own=NULL;
    const u8 *p=NULL;
    u32 err=NO_FILE, mask=U32(2);
    bool embedded=false;
    if (!arg(c,1)) return bad(c,INVAL);
    if (U32(0)==1) {
        char t[1024]; w2a(P(u16,1),-1,t,sizeof t);
        if (mask & (1u<<10)) {
            own=embedded_cert(t,&n,&err);
            embedded=own!=NULL;
            history_graphics("cert_pe_read",embedded ? 0 : err);
            if (!own && mask==(1u<<10)) return bad(c,err);
        }
        if (!own) own=read_all(t,&n);
        if (!own) return bad(c,err);
        p=own;
    } else if (U32(0)==2) {
        Blob *b=P(Blob,1); p=b->p; n=b->n;
        if (!p || !n) return bad(c,INVAL);
    } else return bad(c,INVAL);
    Store *s=store_new(NULL);
    if (!s) { free(own); return bad(c,8); }
    Der q,id; Span z={p,n};
    bool p7=der_want(&z,0x30,&q) && der_want(&q.body,6,&id) && oid_is(id.body,"1.2.840.113549.1.7.2");
    bool pem=!embedded && n>10 && memmem(p,n,"-----BEGIN",10);
    u32 type=embedded ? 10 : p7 ? 8 : 1;
    u32 format=pem ? 2 : 1;
    u64 msg=0,store=0;
    err=0x80092009u;
    if ((embedded && !p7) || !(mask & (1u<<type)) || !(U32(3)&(1u<<format)) ||
        load_blob(s,p,n)<1) goto failed;
    err=8;
    if (p7 && arg(c,9)) {
        CertMessage *m=calloc(1,sizeof *m);
        if (!m) goto failed;
        obj_init(&m->o,OBJ_OTHER,msg_free);
        m->certs=store_new(NULL);
        if (!m->certs) { free(m); goto failed; }
        for (int i=0;i<s->n;i++) {
            if (!store_push(m->certs,s->v[i])) { obj_put(&m->o); goto failed; }
            ctx_ref(s->v[i]);
        }
        m->encoded=malloc(n);
        if (!m->encoded) { obj_put(&m->o); goto failed; }
        memcpy(m->encoded,p,n); m->bytes=(u32)n;
        msg=handle_new(&m->o);
        if (!msg) { obj_put(&m->o); goto failed; }
    }
    if (arg(c,8) && !(store=handle_new(&s->o))) goto failed;
    if (arg(c,5)) *P(u32,5)=0x10001;
    if (arg(c,6)) *P(u32,6)=type;
    if (arg(c,7)) *P(u32,7)=format;
    if (arg(c,9)) *P(u64,9)=msg;
    if (arg(c,10)) *P(u64,10)=p7 ? 0 : ctx_public(ctx_ref(s->v[0]));
    if (arg(c,8)) *P(u64,8)=store; else obj_put(&s->o);
    free(own); return 1;
failed:
    if (msg) handle_close(msg);
    obj_put(&s->o); free(own); return bad(c,err);
}
API(crypt32, CryptAcquireCertificatePrivateKey) { return bad(c, 0x8009200Bu); } // CRYPT_E_NO_KEY_PROPERTY: chứng chỉ nhập vào chưa kèm khoá riêng
API(crypt32, PFXIsPFXBlob) { Blob *b = P(Blob, 0); Span s = { b->p, b->n }; Der q, v, a, id; return der_want(&s, 0x30, &q) && der_want(&q.body, 2, &v) && v.body.n == 1 && v.body.p[0] == 3 && der_want(&q.body, 0x30, &a) && der_want(&a.body, 6, &id) && (oid_is(id.body, "1.2.840.113549.1.7.1") || oid_is(id.body, "1.2.840.113549.1.7.2")); }
API(crypt32, PFXImportCertStore) { if (!m_PFXIsPFXBlob(c)) return bad(c, BADTAG); return bad(c, 0x80090029u); } // NTE_NOT_SUPPORTED: chưa giải được khối PKCS#12


// ======== secur32: gói Schannel phía khách ========
#define SE(x) ((u32)(x))
enum { MG_CRED = 0x44524353, MG_SEC = 0x58544353 };
typedef struct { u32 magic; int versions; bool manual; } Cred;
typedef struct { u32 magic; Tls *t; u32 req; bool done, shut; u64 cert; pthread_mutex_t mu; } Sec;
typedef struct { u32 n, type; u8 *p; } SBuf; typedef struct { u32 ver, n; SBuf *b; } SDesc;
static u64 pkg_info(bool wide) { // SecPkgInfo {năng lực, bản, RPC id, cỡ token, tên, chú thích}
    static const char nm[] = "Microsoft Unified Security Protocol Provider", cm[] = "Schannel Security Package"; u8 *p = proc_alloc(400, true); if (!p) return 0; *(u32 *)p = 0x000107b3; *(u16 *)(p + 4) = 1; *(u16 *)(p + 6) = 14; *(u32 *)(p + 8) = 0x6000; u8 *t = p + 40; *(u64 *)(p + 16) = (u64)t; if (wide) { a2w(nm, -1, (u16 *)t, 60); t += 2 * sizeof nm; a2w(cm, -1, (u16 *)t, 60); } else { strcpy((char *)t, nm); t += sizeof nm; strcpy((char *)t, cm); } *(u64 *)(p + 24) = (u64)t; return (u64)p;
}
static bool pkg_ok(u64 name, bool wide) { char t[128] = ""; if (!name) return false; if (wide) w2a((u16 *)name, -1, t, sizeof t); else snprintf(t, sizeof t, "%s", (char *)name); return !strcasecmp(t, "Microsoft Unified Security Protocol Provider") || !strcasecmp(t, "Schannel") || !strcasecmp(t, "Default TLS SSP"); }
static u64 enum_pkgs(Cpu *c, bool w) { *P(u32, 0) = 1; *P(u64, 1) = pkg_info(w); return *P(u64, 1) ? 0 : SE(0x80090300); }
API(secur32, EnumerateSecurityPackagesA) { return enum_pkgs(c, false); } API(secur32, EnumerateSecurityPackagesW) { return enum_pkgs(c, true); }
API(secur32, QuerySecurityPackageInfoA) { if (!pkg_ok(arg(c, 0), false)) return SE(0x80090305); *P(u64, 1) = pkg_info(false); return 0; } API(secur32, QuerySecurityPackageInfoW) { if (!pkg_ok(arg(c, 0), true)) return SE(0x80090305); *P(u64, 1) = pkg_info(true); return 0; }
static u64 acquire(Cpu *c, bool wide) { // (chủ, gói, dùng, luid, dữ liệu, -, -, *cred, *hạn)
    if (!pkg_ok(arg(c, 1), wide)) return SE(0x80090305); if (!(U32(2) & 2)) return SE(0x80090302); // chỉ phía khách
    const u8 *d = P(u8, 4); int v = TLS_12 | TLS_13; bool manual = false; u32 ver = d ? *(u32 *)d : 0;
    if (ver == 4) { u32 pr = *(u32 *)(d + 56), fl = *(u32 *)(d + 72); if (pr) v = (pr & 0x800 ? TLS_12 : 0) | (pr & 0x2000 ? TLS_13 : 0); manual = fl & 8; } // SCHANNEL_CRED: grbitEnabledProtocols, dwFlags
    else if (ver == 5) { u32 fl = *(u32 *)(d + 52), cnt = *(u32 *)(d + 56); const u8 *tp = *(const u8 *const *)(d + 64); manual = fl & 8; for (u32 i = 0; i < cnt && tp && i < 16; i++) { u32 off = *(u32 *)(tp + 40 * i + 16); if (off & 0x800) v &= ~TLS_12; if (off & 0x2000) v &= ~TLS_13; } } // SCH_CREDENTIALS
    if (!v) return SE(0x80090331); Cred *k = calloc(1, sizeof *k); *k = (Cred){ MG_CRED, v, manual }; u64 *h = P(u64, 7); h[0] = (u64)k; h[1] = 0; if (arg(c, 8)) *P(u64, 8) = 0x7fffffffffffffffull; return 0;
}
API(secur32, AcquireCredentialsHandleA) { return acquire(c, false); } API(secur32, AcquireCredentialsHandleW) { return acquire(c, true); }
static Cred *cred_of(u64 *h) { return h && h[0] > 0xffff && *(u32 *)h[0] == MG_CRED ? (Cred *)h[0] : NULL; } static Sec *sec_of(u64 *h) { return h && h[0] > 0xffff && *(u32 *)h[0] == MG_SEC ? (Sec *)h[0] : NULL; }
API(secur32, FreeCredentialsHandle) { u64 *h = P(u64, 0); Cred *k = cred_of(h); if (!k) return SE(0x80090301); k->magic = 0; free(k); h[0] = 0; return 0; }
API(secur32, DeleteSecurityContext) { u64 *h = P(u64, 0); Sec *s = sec_of(h); if (!s) return SE(0x80090301); s->magic = 0; tls_free(s->t); pthread_mutex_destroy(&s->mu); free(s); h[0] = 0; return 0; }
static u32 sec_error(Sec *s) { u32 e = tls_cert_error(s->t) & ~VE_PARTIAL; const char *m = tls_error(s->t); return e && m && strstr(m, "chứng chỉ") ? (e & VE_UNTRUSTED ? SE(0x80090325) : e & VE_DATE ? SE(0x80090328) : e & VE_NAME ? SE(0x80090322) : SE(0x80090349)) : m && strstr(m, "bị sửa") ? SE(0x80090330) : m && strstr(m, "máy chủ báo") ? SE(0x80090326) : m && strstr(m, "phiên bản") ? SE(0x80090331) : SE(0x80090326); } // UNTRUSTED_ROOT, CERT_EXPIRED, WRONG_PRINCIPAL, CERT_WRONG_USAGE, DECRYPT_FAILURE, ILLEGAL_MESSAGE, ALGORITHM_MISMATCH
static u64 init_ctx(Cpu *c, bool wide) { // (cred, ctx, đích, yêu cầu, 0, biểu diễn, vào, 0, ctx mới, ra, *thuộc tính, *hạn)
    Sec *s = sec_of(P(u64, 1)); u32 req = U32(3); SDesc *in = P(SDesc, 6), *out = P(SDesc, 9); SBuf *ob = NULL, *ib = NULL, *ex = NULL, *ap = NULL; if (arg(c, 1) && !s) return SE(0x80090301);
    for (u32 i = 0; in && i < in->n; i++) { u32 t = in->b[i].type & 0xfffffff; if (t == 2 && !ib) ib = &in->b[i]; else if (t == 0 && !ex) ex = &in->b[i]; else if (t == 18) ap = &in->b[i]; } for (u32 i = 0; out && i < out->n; i++) if ((out->b[i].type & 0xfffffff) == 2 && !ob) ob = &out->b[i];
    if (!s) {
        Cred *k = cred_of(P(u64, 0)); if (!k) return SE(0x80090301); char host[256] = ""; if (arg(c, 2)) { if (wide) w2a(P(u16, 2), -1, host, sizeof host); else snprintf(host, sizeof host, "%s", P(char, 2)); }
        char al[4][16] = { "" }; const char *list[5] = { 0 }; int na = 0; if (ap && ap->n > 10) { const u8 *p = ap->p + 10, *e = ap->p + ap->n; while (p < e && na < 4 && p + 1 + *p <= e) { u32 l = *p; if (l < 16) { memcpy(al[na], p + 1, l); al[na][l] = 0; list[na] = al[na]; na++; } p += 1 + l; } } // SEC_APPLICATION_PROTOCOLS
        s = calloc(1, sizeof *s); s->magic = MG_SEC; pthread_mutex_init(&s->mu, NULL); s->t = tls_new(host, k->versions, k->manual || req & 0x80000 ? ~0u : 0, na ? list : NULL); s->req = req; u64 *h = P(u64, 8); if (!h) h = P(u64, 1); h[0] = (u64)s; h[1] = 0; tls_start(s->t); ib = NULL; // ISC_REQ_MANUAL_CRED_VALIDATION
    } else if (arg(c, 8)) { P(u64, 8)[0] = (u64)s; P(u64, 8)[1] = 0; }
    s->req = req; if (arg(c, 10)) *P(u32, 10) = (req & 0x8011c) | (req & 0x100 ? 0x100 : 0) | 0x8000 | 0x1c; if (arg(c, 11)) *P(u64, 11) = 0x7fffffffffffffffull; u32 r;
    if (s->shut) { tls_close(s->t); r = 0; } else {
        if (ib && ib->n) { // từng bản ghi một: phần thừa sau khi xong là dữ liệu của chương trình
            u32 at = 0; while (at < ib->n && !tls_ready(s->t) && !tls_error(s->t)) { u32 left = ib->n - at, l = left >= 5 ? ((u32)ib->p[at + 3] << 8 | ib->p[at + 4]) + 5 : 6; if (left < l) break; tls_feed(s->t, ib->p + at, l); at += l; }
            if (tls_error(s->t)) { r = sec_error(s); goto send; } if (!at) { if (ex) { ex->type = 4; ex->n = (u32)tls_need(s->t); } return SE(0x80090318); } if (ex) { if (at < ib->n) { ex->type = 5; ex->n = ib->n - at; } else ex->type = 0, ex->n = 0; } // INCOMPLETE_MESSAGE; SECBUFFER_EXTRA
        }
        r = tls_ready(s->t) ? 0 : 0x00090312; // SEC_I_CONTINUE_NEEDED
    }
send:;
    Bytes *o = tls_out(s->t); u32 n = (u32)(o->n - o->at); if (ob) { if (req & 0x100) { ob->p = n ? proc_alloc(n, false) : NULL; if (n) memcpy(ob->p, o->p + o->at, n); ob->n = n; } else { if (ob->n < n) return SE(0x80090321); if (n) memcpy(ob->p, o->p + o->at, n); ob->n = n; } bytes_eat(o, n); } if (!r) s->done = true; return r; // ISC_REQ_ALLOCATE_MEMORY; BUFFER_TOO_SMALL
}
static u64 traced_init_ctx(Cpu *c, bool wide) {
    CertSpan t = cert_begin("schannel");
    u64 status = init_ctx(c, wide);
    if (t.id) cert_end(t, (u32)status);
    return status;
}
API(secur32, InitializeSecurityContextA) { return traced_init_ctx(c, false); } API(secur32, InitializeSecurityContextW) { return traced_init_ctx(c, true); }
API(secur32, ApplyControlToken) { Sec *s = sec_of(P(u64, 0)); SDesc *d = P(SDesc, 1); if (!s) return SE(0x80090301); for (u32 i = 0; d && i < d->n; i++) if ((d->b[i].type & 0xfffffff) == 2 && d->b[i].n >= 4 && *(u32 *)d->b[i].p == 1) { s->shut = true; return 0; } return SE(0x80090302); } // SCHANNEL_SHUTDOWN
API(secur32, FreeContextBuffer) { proc_free(P(void, 0)); return 0; }
static u32 head_size(Tls *t) { return tls_version(t) == 0x304 || (tls_suite(t) & 0xfff0) == 0xcca0 ? 5 : 13; } static u32 tail_size(Tls *t) { return tls_version(t) == 0x304 ? 17 : 16; }
API(secur32, EncryptMessage) { // (ctx, 0, desc, 0): STREAM_HEADER, DATA, STREAM_TRAILER
    Sec *s = sec_of(P(u64, 0)); SDesc *d = P(SDesc, 2); SBuf *h = NULL, *b = NULL, *t = NULL; if (!s) return SE(0x80090301); for (u32 i = 0; d && i < d->n; i++) { u32 k = d->b[i].type & 0xfffffff; if (k == 7) h = &d->b[i]; else if (k == 1) b = &d->b[i]; else if (k == 6) t = &d->b[i]; } if (!h || !b || !t) return SE(0x80090308);
    u32 hn = head_size(s->t), tn = tail_size(s->t); if (h->n < hn || t->n < tn || b->n > 16384) return SE(0x80090321); pthread_mutex_lock(&s->mu); Bytes *o = tls_out(s->t); bytes_eat(o, o->n - o->at); bool ok = tls_write(s->t, b->p, b->n) && (b->n || true); u32 all = hn + b->n + tn; if (ok && b->n && o->n - o->at == all) { u8 *q = o->p + o->at; memcpy(h->p, q, hn); memcpy(b->p, q + hn, b->n); memcpy(t->p, q + hn + b->n, tn); h->n = hn; t->n = tn; } else ok = ok && !b->n; bytes_eat(o, o->n - o->at); pthread_mutex_unlock(&s->mu); return ok ? 0 : SE(0x80090317);
}
API(secur32, DecryptMessage) { // (ctx, desc, 0, *qop)
    Sec *s = sec_of(P(u64, 0)); SDesc *d = P(SDesc, 1); SBuf *b = NULL; if (!s) return SE(0x80090301); for (u32 i = 0; d && i < d->n; i++) if ((d->b[i].type & 0xfffffff) == 1) { b = &d->b[i]; break; } if (!b || d->n < 4) return SE(0x80090308);
    u32 l = b->n >= 5 ? ((u32)b->p[3] << 8 | b->p[4]) + 5 : 5; if (b->n < l || b->n < 5) { for (u32 i = 0; i < d->n; i++) if (d->b[i].type == 0) { d->b[i].type = 4; d->b[i].n = l - b->n; break; } return SE(0x80090318); }
    u8 *p = b->p; u32 total = b->n, hn = head_size(s->t); pthread_mutex_lock(&s->mu); bool ok = tls_feed(s->t, p, l); Bytes *o = tls_plain(s->t); u32 n = (u32)(o->n - o->at); if (n && n <= l) memcpy(p + (n + hn <= l ? hn : 0), o->p + o->at, n); bytes_eat(o, n); bool over = tls_ended(s->t); pthread_mutex_unlock(&s->mu); if (!ok) return sec_error(s); if (over && !n) return 0x00090317; // SEC_I_CONTEXT_EXPIRED
    d->b[0] = (SBuf){ hn, 7, p }; d->b[1] = (SBuf){ n, 1, p + hn }; d->b[2] = (SBuf){ l > n + hn ? l - n - hn : 0, 6, p + hn + n }; d->b[3] = total > l ? (SBuf){ total - l, 5, p + l } : (SBuf){ 0, 0, NULL }; return 0;
}
static u64 query_ctx(Cpu *c, bool wide) { // (ctx, mục, ra)
    Sec *s = sec_of(P(u64, 0)); u32 *o = P(u32, 2); if (!s) return SE(0x80090301); int id = tls_suite(s->t), v = tls_version(s->t); if (!s->done && U32(1) != 0x53) return SE(0x80090301); bool a128 = id == 0x1301 || id == 0xc02b || id == 0xc02f;
    switch (U32(1)) {
    case 0: o[0] = 0x6000; o[1] = 0; o[2] = 16; o[3] = 0; return 0;
    case 4: o[0] = head_size(s->t); o[1] = tail_size(s->t); o[2] = 16384; o[3] = 4; o[4] = 16; return 0;
    case 10: *(u64 *)(o + 2) = pkg_info(wide); *(u64 *)o = *(u64 *)(o + 2); o[2] = 0; return 0; // NEGOTIATION_INFO {gói, trạng thái}
    case 12: *(u64 *)o = pkg_info(wide); return 0;
    case 35: { const char *a = tls_alpn(s->t); memset(o, 0, 268); if (*a) { o[0] = 1; o[1] = 2; ((u8 *)o)[8] = (u8)strlen(a); memcpy((u8 *)o + 9, a, strlen(a)); } return 0; }
    case 0x53: { // SECPKG_ATTR_REMOTE_CERT_CONTEXT
        int n; X509 **k=tls_chain(s->t,&n);
        if (!o) return SE(0x8009035D);
        if (!n) return SE(0x8009030E);
        u64 value=cert_context_chain(k,n);
        if (!value) return SE(0x80090300);
        memcpy(o,&value,wow_on ? 4 : 8);
        return 0;
    }
    case 0x5a: o[0] = v == 0x304 ? 0x2000 : 0x800; o[1] = (id & 0xfff0) == 0xcca0 || id == 0x1303 ? 0 : a128 ? 0x660e : 0x6610; o[2] = a128 ? 128 : 256; o[3] = id == 0x1302 || id == 0xc02c || id == 0xc030 ? 0x800d : 0x800c; o[4] = 0; o[5] = 0xae06; o[6] = 255; return 0; // CONNECTION_INFO: ECDHE ngắn hạn
    }
    return SE(0x80090302);
}
API(secur32, QueryContextAttributesA) { return query_ctx(c, false); } API(secur32, QueryContextAttributesW) { return query_ctx(c, true); }
API(secur32, QueryCredentialsAttributesA) { if (!cred_of(P(u64, 0))) return SE(0x80090301); return SE(0x80090302); } PASS(secur32, QueryCredentialsAttributesW, QueryCredentialsAttributesA)
API(secur32, SetContextAttributesA) { return sec_of(P(u64, 0)) ? SE(0x80090302) : SE(0x80090301); } PASS(secur32, SetContextAttributesW, SetContextAttributesA)
