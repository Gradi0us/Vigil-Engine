// crypt32 (ngữ cảnh chứng chỉ, kho, chuỗi, tên), secur32 (Schannel) và ncrypt đứng trên lõi ở nt_them_mang2_*.c. Bảng nằm trong api_net vì phải đứng trước api_nhan.
#define _GNU_SOURCE
#include "nt_them_mang2.h"
#include <ctype.h>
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
typedef struct Ctx { u32 enc, p0; u8 *der; u32 n, p1; Info *info; u64 store; u32 magic; _Atomic int refs; X509 *x; Prop *props; Info in; u8 *serial; char oids[2][64]; } Ctx; // 40 byte đầu là CERT_CONTEXT
static pthread_mutex_t mu = PTHREAD_RECURSIVE_MUTEX_INITIALIZER_NP;
static Ctx *ctx_new(X509 *x) { // nhận một lượt giữ x
    Ctx *k = calloc(1, sizeof *k); Info *i; Der d, q, e; Span s; int n = 0; if (!k) { x509_free(x); return NULL; }
    *k = (Ctx){ .enc = 1, .der = x->der, .n = (u32)x->n, .magic = 0x54524543, .x = x }; atomic_init(&k->refs, 1); i = k->info = &k->in; i->ver = (u32)x->version;
    k->serial = malloc(x->serial.n + 1); for (size_t j = 0; j < x->serial.n; j++) k->serial[j] = x->serial.p[x->serial.n - 1 - j]; i->serial = (Blob){ (u32)x->serial.n, 0, k->serial }; // Windows để byte thấp trước
    s = x->sigalg; if (der_want(&s, 0x30, &q) && der_want(&q.body, 6, &d)) { oid_text(d.body, k->oids[0], 64); i->algp = (Blob){ (u32)q.body.n, 0, (u8 *)q.body.p }; } i->alg = k->oids[0];
    i->issuer = (Blob){ (u32)x->issuer.n, 0, (u8 *)x->issuer.p }; i->subject = (Blob){ (u32)x->subject.n, 0, (u8 *)x->subject.p }; i->from = to_ft(x->from); i->to = to_ft(x->to);
    s = x->spki; if (der_want(&s, 0x30, &q) && der_want(&q.body, 0x30, &e)) { if (der_want(&e.body, 6, &d)) oid_text(d.body, k->oids[1], 64); i->key.par = (Blob){ (u32)e.body.n, 0, (u8 *)e.body.p }; if (der_want(&q.body, 3, &d) && d.body.n) i->key.key = (Blob){ (u32)d.body.n - 1, 0, (u8 *)d.body.p + 1 }; } i->key.oid = k->oids[1];
    s = x->exts; while (der_want(&s, 0x30, &q)) n++;
    if (n) { u8 *m = calloc((size_t)n, sizeof(Ext) + 64); i->ext = (Ext *)m; char *t = (char *)(m + (size_t)n * sizeof(Ext)); i->next = (u32)n; s = x->exts; for (Ext *o = i->ext; der_want(&s, 0x30, &q); o++, t += 64) { if (der_want(&q.body, 6, &d)) oid_text(d.body, t, 64); o->oid = t; if (der_want(&q.body, 1, &d)) o->crit = d.body.n && d.body.p[0]; if (der_want(&q.body, 4, &d)) o->v = (Blob){ (u32)d.body.n, 0, (u8 *)d.body.p }; } }
    return k;
}
static Ctx *ctx_ok(u64 p) { Ctx *k = (Ctx *)p; return k && k->magic == 0x54524543 ? k : NULL; }
static void ctx_put(Ctx *k) { if (!k || atomic_fetch_sub(&k->refs, 1) != 1) return; for (Prop *p; (p = k->props);) { k->props = p->next; free(p->p); free(p); } if (k->store) handle_close(k->store); free(k->in.ext); free(k->serial); x509_free(k->x); k->magic = 0; free(k); }
static Ctx *ctx_ref(Ctx *k) { atomic_fetch_add(&k->refs, 1); return k; }

// ---- kho: ROOT lấy từ máy, kho khác sống trong tiến trình ----
typedef struct Store { Obj o; Ctx **v; int n; bool root; char name[32]; u64 col[16]; int ncol; struct Store *same; } Store;
static Store *named[16];
static void store_destroy(Obj *o) { Store *s = (Store *)o; for (int i = 0; i < s->n; i++) ctx_put(s->v[i]); free(s->v); for (int i = 0; i < s->ncol; i++) handle_close(s->col[i]); free(s); }
static Store *store_get(Cpu *c, u64 h) { Obj *o = handle_get(h, OBJ_OTHER); if (!o || o->destroy != store_destroy) { obj_put(o); set_err(c, INVAL); return NULL; } return (Store *)o; }
static bool store_push(Store *s, Ctx *k) { Ctx **v = realloc(s->v, (size_t)(s->n + 1) * sizeof *v); if (!v) return false; s->v = v; v[s->n++] = k; return true; }
static Store *store_new(const char *name) { Store *s = calloc(1, sizeof *s); obj_init(&s->o, OBJ_OTHER, store_destroy); if (name) snprintf(s->name, sizeof s->name, "%s", name); s->root = name && !strcasecmp(name, "ROOT"); if (s->root) { int n; X509 **r = roots_get(&n); for (int i = 0; i < n; i++) { Ctx *k = ctx_new(r[i]); if (k) store_push(s, k); } free(r); } return s; }
static u64 store_named(Cpu *c, const char *name) { const char *b = strrchr(name, '\\'); if (b) name = b + 1; if (!*name) return bad(c, INVAL); pthread_mutex_lock(&mu); Store *s = NULL; int i = 0; for (; i < 16 && named[i]; i++) if (!strcasecmp(named[i]->name, name)) { s = named[i]; break; } if (!s) { s = store_new(name); if (i < 16) named[i] = (Store *)obj_ref(&s->o); } else obj_ref(&s->o); pthread_mutex_unlock(&mu); u64 h = handle_new(&s->o); if (!h) obj_put(&s->o); return h; }
u64 cert_context_chain(X509 *const *x, int n) { Ctx *k = ctx_new(x509_ref(x[0])); Store *s = store_new(NULL); for (int i = 0; i < n; i++) store_push(s, ctx_new(x509_ref(x[i]))); k->store = handle_new(&s->o); return (u64)k; } // kho đi kèm giữ cả chuỗi máy chủ gửi, trả lại khi ngữ cảnh mất
static void pem_cb(void *u, const u8 *d, size_t n) { X509 *x = x509_parse(d, n); if (x) store_push(u, ctx_new(x)); }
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
    if (k == 9 || k == 10 || k == 12 || k == 13) return p ? store_named(c, t) : bad(c, INVAL);
    Store *s = store_new(NULL); if (k == 7) snprintf(t, sizeof t, "%s", p ? (char *)p : "");
    if (k == 7 || k == 8) { size_t n = 0; u8 *b = read_all(t, &n); if (!b) { obj_put(&s->o); return bad(c, NO_FILE); } int got = load_blob(s, b, n); free(b); if (!got && n) { obj_put(&s->o); return bad(c, BADTAG); } }
    else if (k == 5 || k == 6) { Blob *b = (Blob *)p; if (!b || load_blob(s, b->p, b->n) < 1) { obj_put(&s->o); return bad(c, BADTAG); } }
    else if (k != 2 && k != 11) { obj_put(&s->o); return bad(c, NO_FILE); }
    return handle_new(&s->o);
}
API(crypt32, CertOpenSystemStoreA) { return arg(c, 1) ? store_named(c, P(char, 1)) : bad(c, INVAL); }
API(crypt32, CertOpenSystemStoreW) { char t[256]; if (!arg(c, 1)) return bad(c, INVAL); w2a(P(u16, 1), -1, t, sizeof t); return store_named(c, t); }
API(crypt32, CertCloseStore) { return arg(c, 0) ? handle_close(arg(c, 0)) : 1; }
API(crypt32, CertDuplicateStore) { Store *s = store_get(c, arg(c, 0)); return s ? handle_new(&s->o) : 0; } // mỗi bản là một handle riêng tới cùng kho
static Ctx *store_at(Cpu *c, u64 h, int *i) { // mục thứ *i, đi cả vào kho con; trả lượt giữ mới. d2i_X509(NULL, &ctx->pbCertEncoded, …) của chương trình đẩy con trỏ đi, nên trả nó về chỗ cũ
    Store *s = store_get(c, h); Ctx *k = NULL; if (!s) return NULL; if (*i < s->n) { k = ctx_ref(s->v[*i]); k->der = k->x->der; k->n = (u32)k->x->n; } else { *i -= s->n; for (int j = 0; j < s->ncol && !k; j++) k = store_at(c, s->col[j], i); } obj_put(&s->o); return k;
}
static int ctx_index(Cpu *c, u64 h, Ctx *p) {
    // ADD_ALWAYS can create distinct contexts with identical DER. Resuming at
    // the first byte match would return the second context forever.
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
API(crypt32, CertEnumCertificatesInStore) { Ctx *p = ctx_ok(arg(c, 1)); pthread_mutex_lock(&mu); int i = p ? ctx_index(c, arg(c, 0), p) + 1 : 0; Ctx *k = store_at(c, arg(c, 0), &i); pthread_mutex_unlock(&mu); if (p) ctx_put(p); return k ? (u64)k : bad(c, NOT_FOUND); }
static void name_text(Span n, char *o, size_t cap, u32 how, const char *sep);
static bool name_attr(Span n, const char *oid, char *o, size_t cap);
API(crypt32, CertFindCertificateInStore) { // (kho, mã, cờ, kiểu, tham số, trước)
    Ctx *p = ctx_ok(arg(c, 5)); u32 t = U32(3); u64 a = arg(c, 4); int i = p ? ctx_index(c, arg(c, 0), p) + 1 : 0; if (p) ctx_put(p); char want[512] = ""; if (t == 0x80007 || t == 0x80004) w2a((u16 *)a, -1, want, sizeof want); else if (t == 0x70007 || t == 0x70004) snprintf(want, sizeof want, "%s", (char *)a);
    for (;; i++) {
        int j = i; Ctx *k = store_at(c, arg(c, 0), &j); if (!k) return bad(c, NOT_FOUND); bool hit = false; Blob *b = (Blob *)a; u8 h[32]; X509 *x = k->x; char s[1024];
        switch (t) {
        case 0: hit = true; break;
        case 0x10000: mh_once(MH_SHA1, k->der, k->n, h); hit = b->n == 20 && !memcmp(h, b->p, 20); break;
        case 0x40000: mh_once(MH_MD5, k->der, k->n, h); hit = b->n == 16 && !memcmp(h, b->p, 16); break;
        case 0x20007: hit = b->n == x->subject.n && !memcmp(b->p, x->subject.p, b->n); break;
        case 0x20004: hit = b->n == x->issuer.n && !memcmp(b->p, x->issuer.p, b->n); break;
        case 0xb0000: { Info *f = (Info *)a; hit = f->serial.n == x->serial.n && !memcmp(f->serial.p, k->serial, f->serial.n) && f->issuer.n == x->issuer.n && !memcmp(f->issuer.p, x->issuer.p, f->issuer.n); break; }
        case 0xc0000: { Ctx *q = ctx_ok(a); hit = q && x509_signed_by(q->x, x); break; }
        case 0xd0000: { Ctx *q = ctx_ok(a); hit = q && q->n == k->n && !memcmp(q->der, k->der, k->n); break; }
        case 0x60000: { KeyInfo *q = (KeyInfo *)a; hit = q->key.n == k->in.key.key.n && !memcmp(q->key.p, k->in.key.key.p, q->key.n); break; }
        case 0x80007: case 0x70007: name_text(x->subject, s, sizeof s, 1, ", "); hit = strcasestr(s, want) != NULL; break;
        case 0x80004: case 0x70004: name_text(x->issuer, s, sizeof s, 1, ", "); hit = strcasestr(s, want) != NULL; break;
        default: ctx_put(k); return bad(c, INVAL);
        }
        if (hit) return (u64)k;
        ctx_put(k);
    }
}
API(crypt32, CertGetSubjectCertificateFromStore) { u64 *r = arg_home(c); (void)r; Info *f = P(Info, 2); if (!f) return bad(c, INVAL); for (int i = 0;; i++) { int j = i; Ctx *k = store_at(c, arg(c, 0), &j); if (!k) return bad(c, NOT_FOUND); if (f->serial.n == k->in.serial.n && !memcmp(f->serial.p, k->serial, f->serial.n) && f->issuer.n == k->in.issuer.n && !memcmp(f->issuer.p, k->in.issuer.p, f->issuer.n)) return (u64)k; ctx_put(k); } }
API(crypt32, CertCreateCertificateContext) { X509 *x = arg(c, 1) ? x509_parse(P(u8, 1), U32(2)) : NULL; if (!x) return bad(c, BADTAG); return (u64)ctx_new(x); }
API(crypt32, CertDuplicateCertificateContext) { Ctx *k = ctx_ok(arg(c, 0)); return k ? (u64)ctx_ref(k) : 0; }
API(crypt32, CertFreeCertificateContext) { Ctx *k = ctx_ok(arg(c, 0)); if (k) ctx_put(k); return 1; }
static u64 store_add(Cpu *c, u64 h, X509 *x, Ctx *from, u32 how, u64 *out) { // how: CERT_STORE_ADD_*
    Store *s = store_get(c, h); if (!s) { x509_free(x); return 0; } pthread_mutex_lock(&mu); Ctx *k = NULL; int at = -1; for (int i = 0; i < s->n; i++) if (s->v[i]->n == x->n && !memcmp(s->v[i]->der, x->der, x->n)) at = i;
    if (at >= 0 && how == 1) { pthread_mutex_unlock(&mu); obj_put(&s->o); x509_free(x); return bad(c, EXISTS); }
    if (at >= 0 && how != 4) { k = s->v[at]; x509_free(x); } else { if (s->root) roots_add(x); k = ctx_new(x); if (from) for (Prop *p = from->props; p; p = p->next) { Prop *q = malloc(sizeof *q); *q = (Prop){ k->props, p->id, p->n, malloc(p->n + 1) }; memcpy(q->p, p->p, p->n); k->props = q; } store_push(s, k); }
    if (out) *out = (u64)ctx_ref(k); pthread_mutex_unlock(&mu); obj_put(&s->o); return 1;
}
API(crypt32, CertAddEncodedCertificateToStore) { X509 *x = arg(c, 2) ? x509_parse(P(u8, 2), U32(3)) : NULL; return x ? store_add(c, arg(c, 0), x, NULL, U32(4), P(u64, 5)) : bad(c, BADTAG); }
API(crypt32, CertAddCertificateContextToStore) { Ctx *k = ctx_ok(arg(c, 1)); return k ? store_add(c, arg(c, 0), x509_ref(k->x), k, U32(2), P(u64, 3)) : bad(c, INVAL); }
PASS(crypt32, CertAddCertificateLinkToStore, CertAddCertificateContextToStore)
API(crypt32, CertAddEncodedCertificateToSystemStoreA) { u64 h = store_named(c, P(char, 0)); X509 *x = x509_parse(P(u8, 1), U32(2)); u64 r = !h ? 0 : x ? store_add(c, h, x, NULL, 2, NULL) : bad(c, BADTAG); if (h) handle_close(h); return r; }
API(crypt32, CertAddEncodedCertificateToSystemStoreW) { char t[256]; w2a(P(u16, 0), -1, t, sizeof t); u64 h = store_named(c, t); X509 *x = x509_parse(P(u8, 1), U32(2)); u64 r = !h ? 0 : x ? store_add(c, h, x, NULL, 2, NULL) : bad(c, BADTAG); if (h) handle_close(h); return r; }
API(crypt32, CertDeleteCertificateFromStore) { Ctx *k = ctx_ok(arg(c, 0)); if (!k) return bad(c, INVAL); pthread_mutex_lock(&mu); for (int q = 0; q < 16 && named[q]; q++) for (int i = 0; i < named[q]->n; i++) if (named[q]->v[i] == k) { if (named[q]->root) roots_remove(k->x); named[q]->v[i] = named[q]->v[--named[q]->n]; ctx_put(k); break; } pthread_mutex_unlock(&mu); ctx_put(k); return 1; }
API(crypt32, CertAddStoreToCollection) { Store *s = store_get(c, arg(c, 0)), *a; if (!s) return 0; if (!arg(c, 1)) { obj_put(&s->o); return 1; } if (!(a = store_get(c, arg(c, 1)))) { obj_put(&s->o); return 0; } u64 h = s->ncol < 16 ? handle_new(&a->o) : 0; if (h) s->col[s->ncol++] = h; else obj_put(&a->o); obj_put(&s->o); return h ? 1 : bad(c, 8); }
API(crypt32, CertRemoveStoreFromCollection) { Store *s = store_get(c, arg(c, 0)), *a = store_get(c, arg(c, 1)); if (s && a) for (int i = 0; i < s->ncol; i++) { Obj *o = handle_get(s->col[i], OBJ_OTHER); bool hit = o == &a->o; obj_put(o); if (hit) { handle_close(s->col[i]); s->col[i] = s->col[--s->ncol]; break; } } if (s) obj_put(&s->o); if (a) obj_put(&a->o); return 0; }
API(crypt32, CertControlStore) { Store *s = store_get(c, arg(c, 0)); if (!s) return 0; obj_put(&s->o); return 1; } // kho luôn mới: đồng bộ và báo đổi không còn gì phải làm
API(crypt32, CertSaveStore) { // (kho, mã, kiểu lưu, đích, đích, cờ): PKCS#7 chỉ gồm chứng chỉ
    Bytes b = { 0 }; if (U32(2) != 2) return bad(c, 50); for (int i = 0;; i++) { int j = i; Ctx *k = store_at(c, arg(c, 0), &j); if (!k) break; bytes_add(&b, k->der, k->n); ctx_put(k); }
    size_t n = b.n; u8 *o = malloc(n + 128), *q = malloc(n + 128); static const u8 head[] = { 2, 1, 1, 0x31, 0, 0x30, 11, 6, 9, 0x2a, 0x86, 0x48, 0x86, 0xf7, 13, 1, 7, 1 }, sd[] = { 6, 9, 0x2a, 0x86, 0x48, 0x86, 0xf7, 13, 1, 7, 2 }; memcpy(o, head, sizeof head); size_t at = sizeof head; at += der_wrap(0xa0, b.p, n, o + at); o[at++] = 0x31; o[at++] = 0; at = der_wrap(0x30, o, at, q); at = der_wrap(0xa0, q, at, o); memcpy(q, sd, sizeof sd); memcpy(q + sizeof sd, o, at); at = der_wrap(0x30, q, sizeof sd + at, o); bytes_free(&b); free(q);
    u32 to = U32(3); u64 ok = 1; if (to == 2) { Blob *d = P(Blob, 4); if (!d->p) d->n = (u32)at; else if (d->n < at) { d->n = (u32)at; ok = bad(c, MORE); } else { memcpy(d->p, o, at); d->n = (u32)at; } } else if (to == 3 || to == 4) { char t[1024], h[1024]; if (to == 4) w2a(P(u16, 4), -1, t, sizeof t); else snprintf(t, sizeof t, "%s", P(char, 4)); FILE *f = path_host(t, h, sizeof h) ? fopen(h, "wb") : NULL; if (!f || fwrite(o, 1, at, f) != at) ok = bad(c, 5); if (f) fclose(f); } else ok = bad(c, INVAL); free(o); return ok;
}
// ---- thuộc tính ----
API(crypt32, CertGetCertificateContextProperty) { // (ctx, mục, ra, *cỡ)
    Ctx *k = ctx_ok(arg(c, 0)); u32 id = U32(1), *len = P(u32, 3), n = 0; u8 t[64]; const u8 *v = t; if (!k || !len) return bad(c, INVAL);
    for (Prop *p = k->props; p; p = p->next) if (p->id == id) { v = p->p; n = p->n; }
    if (!n) switch (id) { case 3: mh_once(MH_SHA1, k->der, k->n, t); n = 20; break; case 4: mh_once(MH_MD5, k->der, k->n, t); n = 16; break; case 107: mh_once(MH_SHA256, k->der, k->n, t); n = 32; break; case 25: mh_once(MH_MD5, k->in.key.key.p, k->in.key.key.n, t); n = 16; break;
        case 15: mh_once(MH_SHA1, k->x->tbs.p, k->x->tbs.n, t); n = 20; break; case 20: for (u32 i = 0; i < k->in.next; i++) if (!strcmp(k->in.ext[i].oid, "2.5.29.14") && k->in.ext[i].v.n > 2) { v = k->in.ext[i].v.p + 2; n = k->in.ext[i].v.n - 2; } if (!n) { mh_once(MH_SHA1, k->in.key.key.p, k->in.key.key.n, t); n = 20; } break; }
    if (!n) return bad(c, NOT_FOUND);
    u32 cap = *len; *len = n; if (!arg(c, 2)) return 1; if (cap < n) return bad(c, MORE); memcpy(P(void, 2), v, n); return 1;
}
API(crypt32, CertSetCertificateContextProperty) { Ctx *k = ctx_ok(arg(c, 0)); u32 id = U32(1); if (!k) return bad(c, INVAL); pthread_mutex_lock(&mu); for (Prop **p = &k->props; *p;) if ((*p)->id == id) { Prop *q = *p; *p = q->next; free(q->p); free(q); } else p = &(*p)->next; if (arg(c, 3)) { bool raw = id == 5 || id == 1; const Blob *b = P(Blob, 3); Prop *q = malloc(sizeof *q); u32 n = raw ? 8 : b->n; *q = (Prop){ k->props, id, n, malloc(n + 1) }; if (raw) memcpy(q->p, &(u64){ arg(c, 3) }, 8); else memcpy(q->p, b->p, n); k->props = q; } pthread_mutex_unlock(&mu); return 1; }
API(crypt32, CertEnumCertificateContextProperties) { Ctx *k = ctx_ok(arg(c, 0)); static const u32 own[] = { 3, 4, 107 }; u32 prev = U32(1); if (!k) return 0; if (!prev) return own[0]; for (int i = 0; i < 2; i++) if (own[i] == prev) return own[i + 1]; Prop *p = k->props; if (prev != 107) { while (p && p->id != prev) p = p->next; p = p ? p->next : NULL; } return p ? p->id : 0; }
// ---- tên X.500 ----
static const struct { const char *oid, *key; } keys[] = { { "2.5.4.3", "CN" }, { "2.5.4.6", "C" }, { "2.5.4.7", "L" }, { "2.5.4.8", "S" }, { "2.5.4.10", "O" }, { "2.5.4.11", "OU" }, { "1.2.840.113549.1.9.1", "E" }, { "0.9.2342.19200300.100.1.25", "DC" }, { "2.5.4.5", "SERIALNUMBER" }, { "2.5.4.9", "STREET" }, { "2.5.4.12", "T" }, { "2.5.4.42", "G" }, { "2.5.4.4", "SN" } };
static void val_text(Der v, char *o, size_t cap) { // PrintableString, UTF8String, BMPString...
    if (v.tag == 0x1e) { u16 w[256]; size_t n = v.body.n / 2; if (n > 255) n = 255; for (size_t i = 0; i < n; i++) w[i] = (u16)(v.body.p[2 * i] << 8 | v.body.p[2 * i + 1]); w2a(w, (i64)n, o, cap); } else snprintf(o, cap, "%.*s", (int)(v.body.n < 1000 ? v.body.n : 1000), (const char *)v.body.p);
}
static void name_text(Span n, char *o, size_t cap, u32 how, const char *sep) { // how: 1 chỉ giá trị, 2 OID=, 3 CN=
    Der q, set, at, id, v; size_t k = 0; *o = 0; if (!der_want(&n, 0x30, &q)) return;
    while (der_want(&q.body, 0x31, &set)) for (bool first = true; der_want(&set.body, 0x30, &at); first = false) {
        char t[1024], oid[64], b[1400]; if (!der_want(&at.body, 6, &id) || !der_next(&at.body, &v)) return; val_text(v, t, sizeof t); oid_text(id.body, oid, sizeof oid); const char *key = NULL; for (size_t i = 0; how == 3 && i < sizeof keys / sizeof *keys; i++) if (!strcmp(keys[i].oid, oid)) key = keys[i].key;
        bool quote = how != 1 && (strpbrk(t, ",+\"=<>#;\n") || *t == ' '); char pre[80] = ""; if (how != 1) snprintf(pre, sizeof pre, key ? "%s=" : "%s%s=", key ? key : how == 3 ? "OID." : "", oid); snprintf(b, sizeof b, "%s%s%s%s%s", k ? (first ? sep : " + ") : "", pre, quote ? "\"" : "", t, quote ? "\"" : "");
        size_t l = strlen(b); if (k + l + 1 > cap) return; memcpy(o + k, b, l + 1); k += l;
    }
}
static bool name_attr(Span n, const char *oid, char *o, size_t cap) { Der q, set, at, id, v; bool hit = false; if (!der_want(&n, 0x30, &q)) return false; while (der_want(&q.body, 0x31, &set)) while (der_want(&set.body, 0x30, &at)) if (der_want(&at.body, 6, &id) && der_next(&at.body, &v) && oid_is(id.body, oid)) { val_text(v, o, cap); hit = true; } return hit; }
static u32 text_out(const char *s, u64 out, u32 cap, bool wide) { u32 n = (wide ? (u32)a2w(s, -1, NULL, 0) : (u32)strlen(s)) + 1; if (!out) return n; if (!cap) return 1; if (wide) a2w(s, -1, (u16 *)out, cap); else snprintf((char *)out, cap, "%s", s); return n < cap ? n : cap; }
static u64 get_name(Cpu *c, bool wide) { // (ctx, kiểu, cờ, tham số, ra, cỡ)
    Ctx *k = ctx_ok(arg(c, 0)); char t[2048] = "", oid[64]; if (!k) return text_out("", arg(c, 4), U32(5), wide); Span n = U32(2) & 1 ? k->x->issuer : k->x->subject; u32 how = arg(c, 3) ? *P(u32, 3) & 0xffff : 1; Der d; Span s = U32(2) & 1 ? (Span){ 0 } : k->x->san;
    switch (U32(1)) {
    case 1: if (!name_attr(n, "1.2.840.113549.1.9.1", t, sizeof t)) while (der_next(&s, &d)) if (d.tag == 0x81) { val_text(d, t, sizeof t); break; } break;
    case 2: name_text(n, t, sizeof t, how ? how : 1, ", "); break;
    case 3: if (arg(c, 3) > 0xffff) snprintf(oid, sizeof oid, "%.60s", P(char, 3)); else snprintf(oid, sizeof oid, "2.5.4.3"); name_attr(n, oid, t, sizeof t); break;
    case 4: case 5: { static const char *const o[] = { "2.5.4.3", "2.5.4.11", "2.5.4.10", "1.2.840.113549.1.9.1" }; for (int i = 0; i < 4 && !*t; i++) name_attr(n, o[i], t, sizeof t); if (!*t) while (der_next(&s, &d)) if (d.tag == 0x82) { val_text(d, t, sizeof t); break; } break; }
    case 6: while (der_next(&s, &d)) if (d.tag == 0x82) { val_text(d, t, sizeof t); break; } if (!*t) name_attr(n, "2.5.4.3", t, sizeof t); break;
    }
    return text_out(t, arg(c, 4), U32(5), wide);
}
API(crypt32, CertGetNameStringA) { return get_name(c, false); } API(crypt32, CertGetNameStringW) { return get_name(c, true); }
static u64 name_to_str(Cpu *c, bool wide) { Blob *b = P(Blob, 1); char t[4096]; u32 f = U32(2), how = f & 0xffff; name_text((Span){ b->p, b->n }, t, sizeof t, how ? how : 1, f & 0x40000000 ? "; " : f & 0x08000000 ? "\r\n" : ", "); return text_out(t, arg(c, 3), U32(4), wide); }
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
API(crypt32, CertGetEnhancedKeyUsage) { // CERT_ENHKEY_USAGE {n, char **}
    Ctx *k = ctx_ok(arg(c, 0)); u32 *len = P(u32, 3); if (!k || !len) return bad(c, INVAL); Span s = { 0 }; Der q, d; for (u32 i = 0; i < k->in.next; i++) if (!strcmp(k->in.ext[i].oid, "2.5.29.37")) s = (Span){ k->in.ext[i].v.p, k->in.ext[i].v.n }; char o[16][64]; u32 n = 0, need = 16; if (s.n && der_want(&s, 0x30, &q)) while (n < 16 && der_want(&q.body, 6, &d)) { oid_text(d.body, o[n], 64); need += 8 + (u32)strlen(o[n]) + 1; n++; }
    u32 cap = *len; *len = need; if (!arg(c, 2)) return 1; if (cap < need) return bad(c, MORE); u8 *b = P(u8, 2); *(u32 *)b = n; *(u64 *)(b + 8) = n ? (u64)(b + 16) : 0; char *t = (char *)(b + 16 + 8 * n); for (u32 i = 0; i < n; i++) { ((u64 *)(b + 16))[i] = (u64)t; t = stpcpy(t, o[i]) + 1; } set_err(c, n ? 0 : NOT_FOUND); return 1; // không có EKU: dùng cho mọi việc
}
API(crypt32, CertGetIntendedKeyUsage) { Info *f = P(Info, 1); u32 n = U32(3); memset(P(void, 2), 0, n); for (u32 i = 0; i < f->next; i++) if (!strcmp(f->ext[i].oid, "2.5.29.15")) { Span s = { f->ext[i].v.p, f->ext[i].v.n }; Der d; if (der_want(&s, 3, &d) && d.body.n > 1) { memcpy(P(void, 2), d.body.p + 1, n < d.body.n - 1 ? n : d.body.n - 1); return 1; } } set_err(c, 0); return 0; }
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
    for (;; i++) { int j = i; Ctx *q = store_at(c, arg(c, 0), &j); if (!q) return bad(c, NOT_FOUND); if (q->x->subject.n == k->x->issuer.n && !memcmp(q->x->subject.p, k->x->issuer.p, q->x->subject.n)) { if (arg(c, 3)) verify_with(c, k, q, P(u32, 3)); return (u64)q; } ctx_put(q); }
}
// ---- chuỗi ----
typedef struct { u32 err, info; } Trust;
typedef struct { u32 n, pad; Ctx *cert; Trust t; u64 rev, issuance, app, extra; } Elem; // CERT_CHAIN_ELEMENT
typedef struct { u32 n, p0; Trust t; u32 count, p1; Elem **el; u64 trust; u32 has, fresh; } Simple;
typedef struct { u32 n; Trust t; u32 count; Simple **ch; u32 low, p1; u64 lower; u32 has, fresh; u8 id[16]; u32 magic; _Atomic int refs; Simple one, *pone; Elem e[10], *pe[10]; } Chain;
static u32 trust_bits(u32 e) { return (e & VE_DATE ? 1 : 0) | (e & VE_SIG ? 8 : 0) | (e & VE_USAGE ? 0x10 : 0) | (e & VE_UNTRUSTED && !(e & VE_PARTIAL) ? 0x20 : 0) | (e & VE_PARTIAL ? 0x10000 : 0) | (e & VE_BAD ? 0x100 : 0); }
API(crypt32, CertGetCertificateChain) { // (máy, ctx, giờ, kho thêm, tham số, cờ, 0, ra)
    Ctx *k = ctx_ok(arg(c, 1)); u64 *out = P(u64, 7); if (!k || !out) return bad(c, INVAL); X509 *v[64], *path[10]; int n = 1, np = 0; v[0] = k->x; Ctx *hold[64]; int nh = 0;
    for (int i = 0; arg(c, 3) && n < 60; i++) { int j = i; Ctx *q = store_at(c, arg(c, 3), &j); if (!q) break; hold[nh++] = q; v[n++] = q->x; } u64 ca = store_named(c, "CA"); for (int i = 0; ca && n < 60; i++) { int j = i; Ctx *q = store_at(c, ca, &j); if (!q) break; hold[nh++] = q; v[n++] = q->x; } if (ca) handle_close(ca);
    bool server = false; const u8 *para = P(u8, 4); if (para && *(u32 *)para >= 32) { u32 cnt = *(u32 *)(para + 16); char **o = *(char ***)(para + 24); for (u32 i = 0; i < cnt && o; i++) server |= !strcmp(o[i], "1.3.6.1.5.5.7.3.1"); } // RequestedUsage
    i64 now = arg(c, 2) ? from_ft(*P(u64, 2)) : time(NULL); u32 e = x509_verify(v, n, NULL, now, server, path, &np, 10); Chain *r = calloc(1, sizeof *r); for (int i = 0; i < nh; i++) ctx_put(hold[i]);
    r->n = 72; r->t.err = r->one.t.err = trust_bits(e); r->t.info = r->one.t.info = 0x100; r->count = 1; r->pone = &r->one; r->ch = &r->pone; r->magic = 0x4e494843; atomic_init(&r->refs, 1); r->one.n = 56; r->one.count = (u32)np; r->one.el = r->pe;
    for (int i = 0; i < np; i++) { bool self_ = path[i]->issuer.n == path[i]->subject.n && !memcmp(path[i]->issuer.p, path[i]->subject.p, path[i]->issuer.n); u32 b = 0; if (now < path[i]->from || now > path[i]->to) b |= 1; if (self_ && i == np - 1 && e & VE_UNTRUSTED) b |= 0x20; if (!i) b |= trust_bits(e) & 0x110; r->e[i] = (Elem){ 56, 0, ctx_new(path[i]), { b, self_ ? 0xc : 4 }, 0, 0, 0, 0 }; r->pe[i] = &r->e[i]; } *out = (u64)r; return 1;
}
static Chain *chain_ok(u64 p) { Chain *r = (Chain *)p; return r && r->magic == 0x4e494843 ? r : NULL; }
API(crypt32, CertFreeCertificateChain) { Chain *r = chain_ok(arg(c, 0)); if (r && atomic_fetch_sub(&r->refs, 1) == 1) { for (u32 i = 0; i < r->one.count; i++) ctx_put(r->e[i].cert); r->magic = 0; free(r); } return 0; }
API(crypt32, CertDuplicateCertificateChain) { Chain *r = chain_ok(arg(c, 0)); if (r) atomic_fetch_add(&r->refs, 1); return (u64)r; }
API(crypt32, CertVerifyCertificateChainPolicy) { // (chính sách, chuỗi, tham số {cb, cờ, thêm}, ra {cb, lỗi, chuỗi, mắt, thêm})
    Chain *r = chain_ok(arg(c, 1)); u32 *o = P(u32, 3), pol = U32(0); const u8 *pa = P(u8, 2); if (!r || !o) return bad(c, INVAL); if (arg(c, 0) > 0xffff || pol < 1 || pol > 8) return bad(c, NO_FILE); u32 fl = pa && *(u32 *)pa >= 8 ? *(u32 *)(pa + 4) : 0, t = r->t.err, e = 0; i32 ch = 0, el = 0; const u8 *x = pa && *(u32 *)pa >= 16 ? *(const u8 *const *)(pa + 8) : NULL;
    if (pol == 4 && x && *(u32 *)x >= 24) { u32 ck = *(u32 *)(x + 8); if (ck & 0x100) t &= ~0x10020u; if (ck & 0x2000) t &= ~1u; if (ck & 0x200) t &= ~0x10u; } // fdwChecks của SSL_EXTRA_CERT_CHAIN_POLICY_PARA
    if (fl & 0x10) t &= ~0x20u; if (fl & 0xf) t &= ~1u; if (fl & 0x20) t &= ~0x10u;
    if (t & 8) e = 0x80096004u; else if (t & 0x10000) e = 0x800B010Au, el = (i32)r->one.count - 1; else if (t & 0x20) e = 0x800B0109u, el = (i32)r->one.count - 1; else if (t & 1) { e = 0x800B0101u; for (u32 i = 0; i < r->one.count; i++) if (r->e[i].t.err & 1) { el = (i32)i; break; } } else if (t & 0x10) e = 0x800B0110u; else if (t & 0x100) e = 0x800B010Au; // CERT_E_CHAINING, UNTRUSTEDROOT, EXPIRED, WRONG_USAGE
    if (!e && pol == 4 && r->one.count) { X509 *lf = r->e[0].cert->x; if (x && *(u32 *)x >= 24) { u64 nm = *(u64 *)(x + 16); char h[256]; if (nm && !(*(u32 *)(x + 8) & 0x1000)) { w2a((u16 *)nm, -1, h, sizeof h); if (!x509_host(lf, h)) e = 0x800B010Fu; } if (*(u32 *)(x + 4) == 2 && lf->has_eku && !lf->server_ok) e = 0x800B0110u; } } // CERT_E_CN_NO_MATCH
    if (!e && pol == 5) for (u32 i = 1; i < r->one.count && !e; i++) { const X509 *z = r->e[i].cert->x; if (z->version && (!z->has_bc || !z->ca)) e = 0x80096019u, el = (i32)i; } /* TRUST_E_BASIC_CONSTRAINTS */ if (!e && pol == 7) { e = 0x800B0109u; el = (i32)r->one.count - 1; } // gốc của Microsoft: kho của máy không có danh sách riêng đó
    o[1] = e; ((i32 *)o)[2] = e ? ch : -1; ((i32 *)o)[3] = e ? el : -1; return 1;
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
    if (arg(c,10)) *P(u64,10)=p7 ? 0 : (u64)ctx_ref(s->v[0]);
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
API(secur32, InitializeSecurityContextA) { return init_ctx(c, false); } API(secur32, InitializeSecurityContextW) { return init_ctx(c, true); }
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
    case 0x53: { int n; X509 **k = tls_chain(s->t, &n); if (!n) return SE(0x8009030E); *(u64 *)o = cert_context_chain(k, n); return 0; } // REMOTE_CERT_CONTEXT, kho kèm theo giữ cả chuỗi máy chủ gửi
    case 0x5a: o[0] = v == 0x304 ? 0x2000 : 0x800; o[1] = (id & 0xfff0) == 0xcca0 || id == 0x1303 ? 0 : a128 ? 0x660e : 0x6610; o[2] = a128 ? 128 : 256; o[3] = id == 0x1302 || id == 0xc02c || id == 0xc030 ? 0x800d : 0x800c; o[4] = 0; o[5] = 0xae06; o[6] = 255; return 0; // CONNECTION_INFO: ECDHE ngắn hạn
    }
    return SE(0x80090302);
}
API(secur32, QueryContextAttributesA) { return query_ctx(c, false); } API(secur32, QueryContextAttributesW) { return query_ctx(c, true); }
API(secur32, QueryCredentialsAttributesA) { if (!cred_of(P(u64, 0))) return SE(0x80090301); return SE(0x80090302); } PASS(secur32, QueryCredentialsAttributesW, QueryCredentialsAttributesA)
API(secur32, SetContextAttributesA) { return sec_of(P(u64, 0)) ? SE(0x80090302) : SE(0x80090301); } PASS(secur32, SetContextAttributesW, SetContextAttributesA)
