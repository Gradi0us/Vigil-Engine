// DER, chứng chỉ X.509, kho gốc của máy và kiểm chuỗi theo RFC 5280, 6125. Mặc định là từ chối: thiếu một điều kiện cũng coi như hỏng.
#define _GNU_SOURCE
#include "nt_them_mang2.h"
#include <arpa/inet.h>
#include <dirent.h>
#include <pthread.h>
#include <time.h>

bool der_next(Span *s, Der *d) {
    if (s->n < 2) return false;
    const u8 *p = s->p; size_t n = s->n, l = p[1], at = 2; if ((p[0] & 31) == 31) return false; // thẻ nhiều byte: X.509 không dùng
    if (l & 0x80) { size_t k = l & 127; if (!k || k > 4 || n < 2 + k) return false; l = 0; for (size_t i = 0; i < k; i++) l = l << 8 | p[at++]; }
    if (l > n - at) return false;
    d->tag = p[0]; d->body = (Span){ p + at, l }; d->all = (Span){ p, at + l }; s->p += at + l; s->n -= at + l; return true;
}
bool der_want(Span *s, u8 tag, Der *d) { Span t = *s; if (!der_next(&t, d) || d->tag != tag) return false; *s = t; return true; }
size_t oid_make(const char *t, u8 *out, size_t cap) {
    u32 v[32]; int n = 0; while (*t && n < 32) { char *e; v[n++] = (u32)strtoul(t, &e, 10); if (e == t) return 0; t = *e == '.' ? e + 1 : e; if (*e && *e != '.') return 0; } if (n < 2) return 0;
    size_t at = 0; for (int i = 1; i < n; i++) { u32 x = i == 1 ? v[0] * 40 + v[1] : v[i]; u8 b[5]; int k = 0; do b[k++] = x & 127; while (x >>= 7); while (k--) { if (at >= cap) return 0; out[at++] = (u8)(b[k] | (k ? 128 : 0)); } } return at;
}
bool oid_is(Span o, const char *t) { u8 b[40]; size_t n = oid_make(t, b, sizeof b); return n && n == o.n && !memcmp(b, o.p, n); }
void oid_text(Span o, char *out, size_t cap) {
    size_t at = 0; u64 v = 0; bool first = true; if (cap) *out = 0;
    for (size_t i = 0; i < o.n; i++) { v = v << 7 | (o.p[i] & 127); if (o.p[i] & 128) continue; int k; if (first) { u64 a = v < 80 ? v / 40 : 2; k = snprintf(out + at, cap - at, "%llu.%llu", (unsigned long long)a, (unsigned long long)(v - a * 40)); first = false; } else k = snprintf(out + at, cap - at, ".%llu", (unsigned long long)v); if (k < 0 || (size_t)k >= cap - at) return; at += (size_t)k; v = 0; }
}
size_t der_wrap(u8 tag, const void *body, size_t n, u8 *out) {
    u8 h[6]; size_t k = 0; h[k++] = tag; if (n < 128) h[k++] = (u8)n; else { int b = n > 0xffffff ? 4 : n > 0xffff ? 3 : n > 255 ? 2 : 1; h[k++] = (u8)(0x80 | b); while (b--) h[k++] = (u8)(n >> (8 * b)); }
    if (out) { if (n) memmove(out + k, body, n); memcpy(out, h, k); } return k + n;
}
static bool der_time(Der d, i64 *t) {
    int v[7] = { 0 }, k = 0, y4 = d.tag == 0x18; const u8 *p = d.body.p; size_t n = d.body.n, at = 0; if ((d.tag != 0x17 && !y4) || n != (y4 ? 15u : 13u) || p[n - 1] != 'Z') return false;
    for (size_t i = 0; i < n - 1; i++) if (p[i] < '0' || p[i] > '9') return false;
    if (y4) { v[0] = (p[0] - '0') * 1000 + (p[1] - '0') * 100 + (p[2] - '0') * 10 + p[3] - '0'; at = 4; } else { v[0] = (p[0] - '0') * 10 + p[1] - '0'; v[0] += v[0] < 50 ? 2000 : 1900; at = 2; }
    for (k = 1; k < 6; k++, at += 2) v[k] = (p[at] - '0') * 10 + p[at + 1] - '0';
    struct tm m = { .tm_year = v[0] - 1900, .tm_mon = v[1] - 1, .tm_mday = v[2], .tm_hour = v[3], .tm_min = v[4], .tm_sec = v[5] }; if (v[1] < 1 || v[1] > 12 || v[2] < 1 || v[2] > 31 || v[3] > 23 || v[4] > 59 || v[5] > 60) return false; *t = timegm(&m); return true;
}
bool spki_parse(Span s, PubKey *k) {
    Der o, a, id, bits, par; memset(k, 0, sizeof *k); if (!der_want(&s, 0x30, &o) || !der_want(&o.body, 0x30, &a) || !der_want(&o.body, 3, &bits) || !bits.body.n || bits.body.p[0] || !der_want(&a.body, 6, &id)) return false;
    Span b = { bits.body.p + 1, bits.body.n - 1 };
    if (oid_is(id.body, "1.2.840.113549.1.1.1") || oid_is(id.body, "1.2.840.113549.1.1.10")) {
        Der q, n, e; if (!der_want(&b, 0x30, &q) || !der_want(&q.body, 2, &n) || !der_want(&q.body, 2, &e)) return false;
        while (n.body.n && !*n.body.p) n.body.p++, n.body.n--; while (e.body.n && !*e.body.p) e.body.p++, e.body.n--; if (n.body.n < 64 || n.body.n > 1024 || !e.body.n || e.body.n > 8 || !(n.body.p[n.body.n - 1] & 1)) return false;
        if (!(k->rsa = calloc(1, sizeof *k->rsa))) return false; memcpy(k->rsa->n, n.body.p, n.body.n); k->rsa->bytes = (u32)n.body.n; for (size_t i = 0; i < e.body.n; i++) k->rsa->e[i] = e.body.p[i]; k->rsa->en = (u32)e.body.n; k->kind = 1; return true;
    }
    if (oid_is(id.body, "1.2.840.10045.2.1") && der_want(&a.body, 6, &par)) {
        k->curve = oid_is(par.body, "1.2.840.10045.3.1.7") ? CV_P256 : oid_is(par.body, "1.3.132.0.34") ? CV_P384 : oid_is(par.body, "1.3.132.0.35") ? CV_P521 : 0; if (!k->curve) return true; // đường cong lạ: chứng chỉ vẫn đọc được, chỉ không dùng khoá được
        if (b.n != 2 * ec_bytes(k->curve) + 1 || b.p[0] != 4) return false; memcpy(k->pub, b.p + 1, b.n - 1); k->kind = 2;
    }
    return true;
}
void pubkey_drop(PubKey *k) { free(k->rsa); memset(k, 0, sizeof *k); }
static bool read_exts(X509 *x) {
    Span s = x->exts; Der e;
    while (s.n) {
        Der id, cr, val, q; bool crit = false; if (!der_want(&s, 0x30, &e) || !der_want(&e.body, 6, &id)) return false; if (der_want(&e.body, 1, &cr)) crit = cr.body.n && cr.body.p[0]; if (!der_want(&e.body, 4, &val)) return false; Span v = val.body;
        if (oid_is(id.body, "2.5.29.19")) { Der a, pl; if (!der_want(&v, 0x30, &q)) return false; x->has_bc = true; if (der_want(&q.body, 1, &a)) x->ca = a.body.n && a.body.p[0]; if (der_want(&q.body, 2, &pl)) { x->pathlen = 0; for (size_t i = 0; i < pl.body.n && i < 3; i++) x->pathlen = x->pathlen << 8 | pl.body.p[i]; } }
        else if (oid_is(id.body, "2.5.29.15")) { if (!der_want(&v, 3, &q) || q.body.n < 1) return false; x->has_ku = true; x->ku = (u16)((q.body.n > 1 ? q.body.p[1] : 0) | (q.body.n > 2 ? q.body.p[2] : 0) << 8); } // bit 0 là 0x80
        else if (oid_is(id.body, "2.5.29.37")) { Der u; if (!der_want(&v, 0x30, &q)) return false; x->has_eku = true; while (der_want(&q.body, 6, &u)) if (oid_is(u.body, "1.3.6.1.5.5.7.3.1") || oid_is(u.body, "2.5.29.37.0")) x->server_ok = true; }
        else if (oid_is(id.body, "2.5.29.17")) { if (!der_want(&v, 0x30, &q)) return false; x->san = q.body; }
        else if (oid_is(id.body, "2.5.29.30")) { if (!der_want(&v, 0x30, &q)) return false; x->constraints = q.body; }
        else if (crit && !oid_is(id.body, "2.5.29.32") && !oid_is(id.body, "2.5.29.36") && !oid_is(id.body, "2.5.29.54") && !oid_is(id.body, "2.5.29.33")) x->bad_critical = true;
    }
    return true;
}
X509 *x509_parse(const u8 *der, size_t n) {
    X509 *x = calloc(1, sizeof *x); Span s; Der top, tbs, t; if (!x || !n || n > 1 << 20 || !(x->der = malloc(n))) { free(x); return NULL; }
    memcpy(x->der, der, n); atomic_init(&x->refs, 1); x->pathlen = -1; s = (Span){ x->der, n }; if (!der_want(&s, 0x30, &top)) goto bad; x->n = top.all.n; s = top.body;
    if (!der_want(&s, 0x30, &tbs)) goto bad;
    x->tbs = tbs.all; if (!der_want(&s, 0x30, &t)) goto bad;
    x->sigalg = t.all; if (!der_want(&s, 3, &t) || !t.body.n || t.body.p[0]) goto bad;
    x->sig = (Span){ t.body.p + 1, t.body.n - 1 }; s = tbs.body;
    if (der_want(&s, 0xa0, &t)) { Der v; if (!der_want(&t.body, 2, &v) || v.body.n != 1) goto bad; x->version = v.body.p[0]; }
    if (!der_want(&s, 2, &t)) goto bad;
    x->serial = t.body; Der al; if (!der_want(&s, 0x30, &al) || al.all.n != x->sigalg.n || memcmp(al.all.p, x->sigalg.p, al.all.n)) goto bad; // hai nơi ghi thuật toán phải giống nhau
    if (!der_want(&s, 0x30, &t)) goto bad;
    x->issuer = t.all; Der val, a; if (!der_want(&s, 0x30, &val) || !der_next(&val.body, &a) || !der_time(a, &x->from) || !der_next(&val.body, &a) || !der_time(a, &x->to)) goto bad;
    if (!der_want(&s, 0x30, &t)) goto bad;
    x->subject = t.all; if (!der_want(&s, 0x30, &t)) goto bad;
    x->spki = t.all; if (!spki_parse(x->spki, &x->key)) goto bad;
    while (der_next(&s, &t)) if (t.tag == 0xa3) { Der e; if (!der_want(&t.body, 0x30, &e)) goto bad; x->exts = e.body; }
    if (!read_exts(x)) goto bad;
    return x;
bad: pubkey_drop(&x->key); free(x->der); free(x); return NULL;
}
X509 *x509_ref(X509 *x) { atomic_fetch_add(&x->refs, 1); return x; }
void x509_free(X509 *x) { if (!x || atomic_fetch_sub(&x->refs, 1) != 1) return; pubkey_drop(&x->key); free(x->der); free(x); }

static bool int_fixed(Der d, u8 *o, u32 n) { while (d.body.n && !*d.body.p) d.body.p++, d.body.n--; if (d.body.n > n) return false; memset(o, 0, n); memcpy(o + n - d.body.n, d.body.p, d.body.n); return true; }
static int hash_oid(Span o) { return oid_is(o, "2.16.840.1.101.3.4.2.1") ? MH_SHA256 : oid_is(o, "2.16.840.1.101.3.4.2.2") ? MH_SHA384 : oid_is(o, "2.16.840.1.101.3.4.2.3") ? MH_SHA512 : oid_is(o, "1.3.14.3.2.26") ? MH_SHA1 : 0; }
bool sig_verify(Span alg, const PubKey *k, const u8 *data, size_t n, Span sig) {
    Der a, id; u8 h[64]; int ha; if (!der_want(&alg, 0x30, &a) || !der_want(&a.body, 6, &id)) return false; Span o = id.body;
    if (k->kind == 1) {
        if (sig.n != k->rsa->bytes) return false;
        if (oid_is(o, "1.2.840.113549.1.1.10")) { // PSS: băm ở [0], muối ở [2]
            Der p, f, q, hid, si; ha = MH_SHA1; i32 salt = 20; if (!der_want(&a.body, 0x30, &p)) return false;
            while (der_next(&p.body, &f)) { if (f.tag == 0xa0) { if (!der_want(&f.body, 0x30, &q) || !der_want(&q.body, 6, &hid) || !(ha = hash_oid(hid.body))) return false; } else if (f.tag == 0xa2) { if (!der_want(&f.body, 2, &si) || si.body.n != 1) return false; salt = si.body.p[0]; } }
            if (ha == MH_SHA1) return false; mh_once(ha, data, n, h); return rsa_check(k->rsa, PAD_PSS, ha, h, mh_size(ha), sig.p, salt);
        }
        ha = oid_is(o, "1.2.840.113549.1.1.11") ? MH_SHA256 : oid_is(o, "1.2.840.113549.1.1.12") ? MH_SHA384 : oid_is(o, "1.2.840.113549.1.1.13") ? MH_SHA512 : 0; if (!ha) return false; // MD5 và SHA-1 giả được: không nhận
        mh_once(ha, data, n, h); return rsa_check(k->rsa, PAD_PKCS1, ha, h, mh_size(ha), sig.p, 0);
    }
    if (k->kind == 2) {
        ha = oid_is(o, "1.2.840.10045.4.3.2") ? MH_SHA256 : oid_is(o, "1.2.840.10045.4.3.3") ? MH_SHA384 : oid_is(o, "1.2.840.10045.4.3.4") ? MH_SHA512 : 0; Der q, r, s; u8 rb[66], sb[66]; u32 b = ec_bytes(k->curve);
        if (!ha || !der_want(&sig, 0x30, &q) || !der_want(&q.body, 2, &r) || !der_want(&q.body, 2, &s) || !int_fixed(r, rb, b) || !int_fixed(s, sb, b)) return false;
        mh_once(ha, data, n, h); return ec_verify(k->curve, k->pub, h, mh_size(ha), rb, sb);
    }
    return false;
}
bool x509_signed_by(const X509 *x, const X509 *i) { return x->issuer.n == i->subject.n && !memcmp(x->issuer.p, i->subject.p, x->issuer.n) && sig_verify(x->sigalg, &i->key, x->tbs.p, x->tbs.n, x->sig); }

static bool name_match(Span pat, const char *host) { // RFC 6125: dấu * chỉ thay đúng nhãn đầu tiên
    size_t n = strlen(host); while (n && host[n - 1] == '.') n--; if (memchr(pat.p, 0, pat.n)) return false;
    if (pat.n > 2 && pat.p[0] == '*' && pat.p[1] == '.') { const char *d = memchr(host, '.', n); if (!d || d == host || !memchr(pat.p + 2, '.', pat.n - 2)) return false; size_t r = n - (size_t)(d - host); return r == pat.n - 1 && !strncasecmp(d, (const char *)pat.p + 1, r); }
    return pat.n == n && !strncasecmp((const char *)pat.p, host, n);
}
static int host_ip(const char *h, u8 *ip) { char b[64]; snprintf(b, sizeof b, "%s", h); char *p = b; if (*p == '[') { p++; char *e = strchr(p, ']'); if (e) *e = 0; } return inet_pton(AF_INET, p, ip) == 1 ? 4 : inet_pton(AF_INET6, p, ip) == 1 ? 16 : 0; }
bool x509_host(const X509 *x, const char *host) { // chỉ tin SAN; tên trong CN đã bị bỏ từ RFC 2818
    u8 ip[16]; int k = host_ip(host, ip); Span s = x->san; Der d; while (der_next(&s, &d)) if (k ? d.tag == 0x87 && d.body.n == (size_t)k && !memcmp(d.body.p, ip, (size_t)k) : d.tag == 0x82 && name_match(d.body, host)) return true;
    return false;
}
static bool under(Span base, Span name) { if (base.n && base.p[0] == '.') base.p++, base.n--; if (!base.n) return true; return name.n >= base.n && !strncasecmp((const char *)name.p + name.n - base.n, (const char *)base.p, base.n) && (name.n == base.n || name.p[name.n - base.n - 1] == '.'); }
static bool constraints_ok(const X509 *ca, const X509 *leaf) { // NameConstraints cho tên miền và địa chỉ của chứng chỉ cuối
    Span s = ca->constraints; Der part; if (!s.n) return true;
    while (der_next(&s, &part)) {
        bool permit = part.tag == 0xa0; Span names = leaf->san; Der nm;
        while (der_next(&names, &nm)) {
            Span list = part.body; Der sub, base; bool seen = false, hit = false;
            while (der_want(&list, 0x30, &sub)) { if (!der_next(&sub.body, &base) || base.tag != nm.tag) continue; seen = true; if (nm.tag == 0x82) hit |= under(base.body, nm.body); else if (nm.tag == 0x87 && base.body.n == 2 * nm.body.n) { bool in = true; for (size_t i = 0; i < nm.body.n; i++) in &= (nm.body.p[i] & base.body.p[nm.body.n + i]) == base.body.p[i]; hit |= in; } }
            if (seen && (permit ? !hit : hit)) return false;
        }
    }
    return true;
}
// ---- PEM và kho gốc ----
size_t pem_each(const char *t, size_t n, void (*cb)(void *, const u8 *, size_t), void *arg) {
    size_t count = 0; const char *end = t + n; static const char B[] = "-----BEGIN CERTIFICATE-----", E[] = "-----END CERTIFICATE-----";
    for (const char *p = t; (p = memmem(p, (size_t)(end - p), B, sizeof B - 1));) {
        p += sizeof B - 1; const char *e = memmem(p, (size_t)(end - p), E, sizeof E - 1); if (!e) break;
        u8 *o = malloc((size_t)(e - p)); size_t k = 0; u32 v = 0; int bits = 0; if (!o) break;
        for (; p < e; p++) { int c = *p, d = c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52 : c == '+' ? 62 : c == '/' ? 63 : -1; if (d < 0) continue; v = v << 6 | (u32)d; if ((bits += 6) >= 8) { bits -= 8; o[k++] = (u8)(v >> bits); } }
        cb(arg, o, k); free(o); count++;
    }
    return count;
}
static X509 **roots; static int nroots, roots_cap; static bool roots_loaded; static pthread_mutex_t roots_mu = PTHREAD_MUTEX_INITIALIZER;
static bool same_der(const X509 *a, const X509 *b) { return a->n == b->n && !memcmp(a->der, b->der, a->n); }
static void root_push(X509 *x) { for (int i = 0; i < nroots; i++) if (same_der(roots[i], x)) { x509_free(x); return; } if (nroots == roots_cap) { int c = roots_cap ? roots_cap * 2 : 256; X509 **v = realloc(roots, (size_t)c * sizeof *v); if (!v) { x509_free(x); return; } roots = v; roots_cap = c; } roots[nroots++] = x; }
static void root_cb(void *u, const u8 *d, size_t n) { (void)u; X509 *x = x509_parse(d, n); if (x) root_push(x); }
static bool root_file(const char *path) { FILE *f = fopen(path, "rb"); if (!f) return false; char *b = NULL; size_t n = 0, cap = 0, r; do { if (n + 65536 > cap) { char *q = realloc(b, cap = cap * 2 + 65536); if (!q) break; b = q; } r = fread(b + n, 1, cap - n, f); n += r; } while (r); fclose(f); size_t k = b ? pem_each(b, n, root_cb, NULL) : 0; free(b); return k > 0; }
static void roots_load(void) { // đang giữ khoá
    if (roots_loaded) return;
    roots_loaded = true;
    static const char *const files[] = { "/etc/ssl/certs/ca-certificates.crt", "/etc/pki/tls/certs/ca-bundle.crt", "/etc/ssl/ca-bundle.pem", "/etc/ssl/cert.pem" }, *const dirs[] = { "/apex/com.android.conscrypt/cacerts", "/system/etc/security/cacerts", "/etc/ssl/certs" };
    for (int i = 0; i < 2; i++) { DIR *d = opendir(dirs[i]); int was = nroots; if (!d) continue; for (struct dirent *e; (e = readdir(d));) { char p[512]; if (e->d_name[0] == '.') continue; snprintf(p, sizeof p, "%s/%s", dirs[i], e->d_name); root_file(p); } closedir(d); if (nroots > was) return; } // Android: mỗi gốc một tệp
    for (size_t i = 0; i < sizeof files / sizeof *files; i++) if (root_file(files[i])) return;
    DIR *d = opendir(dirs[2]); if (d) { for (struct dirent *e; (e = readdir(d));) { char p[512]; if (e->d_name[0] == '.') continue; snprintf(p, sizeof p, "%s/%s", dirs[2], e->d_name); root_file(p); } closedir(d); }
}
X509 **roots_get(int *n) { pthread_mutex_lock(&roots_mu); roots_load(); X509 **v = malloc(sizeof *v * (size_t)(nroots + 1)); *n = v ? nroots : 0; for (int i = 0; i < *n; i++) v[i] = x509_ref(roots[i]); pthread_mutex_unlock(&roots_mu); return v; }
void roots_add(X509 *x) { pthread_mutex_lock(&roots_mu); roots_load(); root_push(x509_ref(x)); pthread_mutex_unlock(&roots_mu); }
bool roots_has(const X509 *x) { bool r = false; pthread_mutex_lock(&roots_mu); roots_load(); for (int i = 0; i < nroots && !r; i++) r = same_der(roots[i], x); pthread_mutex_unlock(&roots_mu); return r; }
bool roots_remove(const X509 *x) { bool r = false; pthread_mutex_lock(&roots_mu); roots_load(); for (int i = 0; i < nroots && !r; i++) if (same_der(roots[i], x)) { x509_free(roots[i]); roots[i] = roots[--nroots]; r = true; } pthread_mutex_unlock(&roots_mu); return r; }

// ---- kiểm chuỗi ----
typedef struct { X509 *const *chain; int n; X509 **root; int nr; const char *host; i64 now; bool server; X509 *cur[10], *best[10]; int nbest; u32 best_err; int budget; } Walk;
static u32 step_err(const Walk *w, const X509 *x, int depth, bool is_root) { // lỗi riêng của một mắt xích; depth 0 là chứng chỉ cuối
    u32 e = 0; if (w->now < x->from || w->now > x->to) e |= VE_DATE;
    if (x->bad_critical) e |= VE_BAD;
    if (x->key.kind == 1 && x->key.rsa->bytes < 256 && !(depth == 0 && x->key.rsa->bytes >= 128 && !w->server)) e |= VE_BAD; // RSA dưới 2048 bit
    if (depth && !(is_root && x->version == 0)) { if (!x->has_bc || !x->ca || (x->pathlen >= 0 && depth - 1 > x->pathlen) || (x->has_ku && !(x->ku & 4))) e |= VE_USAGE; }
    if (w->server && x->has_eku && !x->server_ok) e |= VE_USAGE;
    if (depth && !constraints_ok(x, w->cur[0])) e |= VE_NAME;
    return e;
}
static void keep(Walk *w, int n, u32 err) { if (w->nbest && __builtin_popcount(w->best_err) <= __builtin_popcount(err) && !(w->best_err & VE_UNTRUSTED && !(err & VE_UNTRUSTED))) return; memcpy(w->best, w->cur, (size_t)n * sizeof *w->cur); w->nbest = n; w->best_err = err; }
static void walk(Walk *w, int n, u32 err) {
    X509 *x = w->cur[n - 1]; if (w->nbest && !w->best_err) return; if (--w->budget < 0) return;
    for (int i = 0; i < w->nr; i++) if (same_der(w->root[i], x)) { keep(w, n, err); return; }
    bool found = false;
    if (n < 10) for (int i = 0; i < w->nr; i++) if (x509_signed_by(x, w->root[i])) { w->cur[n] = w->root[i]; keep(w, n + 1, err | step_err(w, w->root[i], n, true)); found = true; if (!w->best_err) return; }
    if (n < 9) for (int i = 0; i < w->n; i++) { bool used = false; for (int j = 0; j < n; j++) used |= same_der(w->cur[j], w->chain[i]); if (used || !x509_signed_by(x, w->chain[i])) continue; w->cur[n] = w->chain[i]; walk(w, n + 1, err | step_err(w, w->chain[i], n, false)); found = true; if (w->nbest && !w->best_err) return; }
    if (!found) { bool self_signed = x->issuer.n == x->subject.n && !memcmp(x->issuer.p, x->subject.p, x->issuer.n); keep(w, n, err | VE_UNTRUSTED | (self_signed ? 0 : VE_PARTIAL)); }
}
u32 x509_verify(X509 *const *chain, int n, const char *host, i64 now, bool server, X509 **path, int *np, int cap) {
    if (np) *np = 0; if (n < 1 || !chain[0]) return VE_BAD | VE_UNTRUSTED;
    Walk *w = calloc(1, sizeof *w); if (!w) return VE_BAD | VE_UNTRUSTED; *w = (Walk){ .chain = chain, .n = n, .host = host, .now = now, .server = server, .budget = 64 }; w->root = roots_get(&w->nr); w->cur[0] = chain[0];
    u32 e = step_err(w, chain[0], 0, false); if (server && chain[0]->has_ku && !(chain[0]->ku & 0xa8)) e |= VE_USAGE; // ký, bọc khoá hoặc thoả thuận khoá
    if (chain[0]->key.kind == 0) e |= VE_BAD; if (host && !x509_host(chain[0], host)) e |= VE_NAME;
    walk(w, 1, e); u32 r = w->nbest ? w->best_err : VE_UNTRUSTED;
    if (path && np) for (int i = 0; i < w->nbest && i < cap; i++) path[(*np)++] = x509_ref(w->best[i]);
    for (int i = 0; i < w->nr; i++) x509_free(w->root[i]); free(w->root); free(w); return r;
}
