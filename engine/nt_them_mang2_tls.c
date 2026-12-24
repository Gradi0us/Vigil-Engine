// TLS 1.3 (RFC 8446) và 1.2 (RFC 5246, 5288, 7905, 7627) phía khách. Chỉ có bộ mã AEAD với trao đổi khoá ECDHE; không CBC, không RC4, không trao đổi khoá RSA.
// Máy trạng thái thuần: byte vào qua tls_feed, byte ra ở tls_out. Socket hay SSPI lo phần chuyển.
#include "nt_them_mang2.h"
#include <time.h>

bool bytes_add(Bytes *b, const void *p, size_t n) {
    if (b->at && b->n + n > b->cap) { memmove(b->p, b->p + b->at, b->n - b->at); b->n -= b->at; b->at = 0; }
    if (b->n + n > b->cap) { size_t c = (b->n + n) * 3 / 2 + 1024; u8 *q = realloc(b->p, c); if (!q) return false; b->p = q; b->cap = c; }
    if (n) memcpy(b->p + b->n, p, n);
    b->n += n; return true;
}
void bytes_eat(Bytes *b, size_t n) { b->at += n; if (b->at >= b->n) b->at = b->n = 0; }
void bytes_free(Bytes *b) { free(b->p); *b = (Bytes){ 0 }; }
#define LEFT(b) ((b)->n - (b)->at)
#define HEAD(b) ((b)->p + (b)->at)

enum { S_HELLO, S_ENC_EXT, S_CERT13, S_CERTV, S_FIN13, S_CERT12, S_SKE, S_DONE12, S_CCS12, S_FIN12, S_OPEN, S_DEAD };
struct Tls {
    char host[256], alpn_got[32], err[96]; char alpn[4][16]; int nalpn, versions; u32 ignore, cert_err;
    Bytes in, out, plain, hs, tr;            // tr: mọi thông điệp bắt tay, vì hàm băm chỉ biết sau ServerHello
    int state, ver, suite, ha, keyn, group; bool retried, ems, renc, wenc, want_cert, ended, closed; u8 ctx_byte;
    u8 crand[32], srand[32], sid[32], xk[32], xp[32], pk[48], pp[96], cookie[512]; u32 ncookie; int pcurve;
    u8 master[48], hsec[64], ctraf[64], straf[64], cap[64], sap[64]; Aead rk, wk; u8 riv[12], wiv[12]; u64 rseq, wseq;
    X509 *chain[10]; int nchain;
};
static void put16(u8 *p, u32 v) { p[0] = (u8)(v >> 8); p[1] = (u8)v; }
static void put24(u8 *p, u32 v) { p[0] = (u8)(v >> 16); put16(p + 1, v); }
static u32 get16(const u8 *p) { return (u32)p[0] << 8 | p[1]; }
static u32 get24(const u8 *p) { return (u32)p[0] << 16 | get16(p + 1); }
static void nonce(const u8 *iv, u64 seq, u8 *o) { memcpy(o, iv, 12); for (int i = 0; i < 8; i++) o[11 - i] ^= (u8)(seq >> (8 * i)); }

// ---- lớp bản ghi ----
static bool put_record(Tls *t, u8 type, const u8 *p, size_t n) { // n tối đa 16384
    u8 h[13], iv[12], tag[16], aad[13]; put16(h + 1, 0x0303);
    if (!t->wenc) { h[0] = type; put16(h + 3, (u32)n); if (type == 22 && t->state == S_HELLO && !t->retried) h[2] = 1; return bytes_add(&t->out, h, 5) && bytes_add(&t->out, p, n); }
    if (t->wseq == ~0ull) return false;
    if (t->ver == 0x304) {
        h[0] = 23; put16(h + 3, (u32)n + 17); if (!bytes_add(&t->out, h, 5) || !bytes_add(&t->out, p, n) || !bytes_add(&t->out, &type, 1)) return false;
        u8 *b = t->out.p + t->out.n - n - 1; nonce(t->wiv, t->wseq++, iv); aead_seal(&t->wk, iv, h, 5, b, n + 1, b, tag); return bytes_add(&t->out, tag, 16);
    }
    bool gcm = t->wk.kind != AEAD_CHACHA; u32 ex = gcm ? 8 : 0; h[0] = type; put16(h + 3, (u32)n + ex + 16); for (int i = 0; i < 8; i++) h[5 + i] = (u8)(t->wseq >> (56 - 8 * i));
    memcpy(aad, h + 5, 8); memcpy(aad + 8, h, 3); put16(aad + 11, (u32)n); if (gcm) { memcpy(iv, t->wiv, 4); memcpy(iv + 4, h + 5, 8); } else nonce(t->wiv, t->wseq, iv);
    if (!bytes_add(&t->out, h, 5 + ex) || !bytes_add(&t->out, p, n)) return false;
    t->wseq++; u8 *b = t->out.p + t->out.n - n; aead_seal(&t->wk, iv, aad, 13, b, n, b, tag); return bytes_add(&t->out, tag, 16);
}
static bool fail(Tls *t, int alert, const char *why) { if (t->state == S_DEAD) return false; snprintf(t->err, sizeof t->err, "%s", why); if (alert) put_record(t, 21, (u8[2]){ 2, (u8)alert }, 2); t->state = S_DEAD; t->ended = true; log_api("tls %s: %s", t->host, why); return false; }
static bool send_hs(Tls *t, u8 type, const u8 *body, size_t n) { u8 *m = malloc(n + 4); if (!m) return false; m[0] = type; put24(m + 1, (u32)n); if (n) memcpy(m + 4, body, n); bool ok = bytes_add(&t->tr, m, n + 4) && put_record(t, 22, m, n + 4); free(m); return ok; }

// ---- dẫn khoá ----
static void tr_hash(Tls *t, u8 *o) { mh_once(t->ha, t->tr.p, t->tr.n, o); }
static void expand(int ha, const u8 *sec, const void *info, size_t in, u8 *out, size_t n) { u8 b[64 + 520 + 1], h[64]; u32 hs = mh_size(ha); size_t have = 0; for (u8 i = 1; n; i++) { memcpy(b, h, have); memcpy(b + have, info, in); b[have + in] = i; mh_hmac(ha, sec, hs, b, have + in + 1, NULL, 0, h); size_t k = n < hs ? n : hs; memcpy(out, h, k); out += k; n -= k; have = hs; } }
static void label(int ha, const u8 *sec, const char *l, const u8 *ctx, size_t cn, u8 *out, size_t n) { u8 i[128]; size_t ln = strlen(l), k = 0; put16(i, (u32)n); i[2] = (u8)(ln + 6); memcpy(i + 3, "tls13 ", 6); memcpy(i + 9, l, ln); k = 9 + ln; i[k++] = (u8)cn; if (cn) memcpy(i + k, ctx, cn); expand(ha, sec, i, k + cn, out, n); }
static void prf(int ha, const u8 *sec, size_t sn, const char *l, const u8 *a, size_t an, const u8 *b, size_t bn, u8 *out, size_t n) {
    u8 seed[256], A[64], h[64], two[64 + 256]; size_t ln = strlen(l), s = ln + an + bn; u32 hs = mh_size(ha); memcpy(seed, l, ln); memcpy(seed + ln, a, an); if (bn) memcpy(seed + ln + an, b, bn);
    mh_hmac(ha, sec, sn, seed, s, NULL, 0, A); while (n) { memcpy(two, A, hs); memcpy(two + hs, seed, s); mh_hmac(ha, sec, sn, two, hs + s, NULL, 0, h); size_t k = n < hs ? n : hs; memcpy(out, h, k); out += k; n -= k; mh_hmac(ha, sec, sn, A, hs, NULL, 0, two); memcpy(A, two, hs); }
}
static const struct { u16 id; u8 kind, ha, ver, ec; } suites[] = { { 0x1301, AEAD_AES128, MH_SHA256, 13, 0 }, { 0x1302, AEAD_AES256, MH_SHA384, 13, 0 }, { 0x1303, AEAD_CHACHA, MH_SHA256, 13, 0 }, { 0xc02b, AEAD_AES128, MH_SHA256, 12, 1 }, { 0xc02f, AEAD_AES128, MH_SHA256, 12, 0 }, { 0xc02c, AEAD_AES256, MH_SHA384, 12, 1 }, { 0xc030, AEAD_AES256, MH_SHA384, 12, 0 }, { 0xcca9, AEAD_CHACHA, MH_SHA256, 12, 1 }, { 0xcca8, AEAD_CHACHA, MH_SHA256, 12, 0 } };
static int suite_index(int id) { for (size_t i = 0; i < sizeof suites / sizeof *suites; i++) if (suites[i].id == id) return (int)i; return -1; }
static void use_traffic(Tls *t, bool rd, const u8 *sec) { u8 k[32]; label(t->ha, sec, "key", NULL, 0, k, (size_t)t->keyn); label(t->ha, sec, "iv", NULL, 0, rd ? t->riv : t->wiv, 12); aead_key(rd ? &t->rk : &t->wk, suites[t->suite].kind, k); if (rd) t->rseq = 0, t->renc = true; else t->wseq = 0, t->wenc = true; }

// ---- ClientHello ----
static void hello(Tls *t) {
    u8 m[2048], *p = m; put16(p, 0x0303); memcpy(p + 2, t->crand, 32); p[34] = 32; memcpy(p + 35, t->sid, 32); p += 67;
    u8 *cs = p; p += 2; static const u16 fast[] = { 0x1301, 0x1302, 0x1303, 0xc02b, 0xc02f, 0xc02c, 0xc030, 0xcca9, 0xcca8 }, soft[] = { 0x1303, 0x1301, 0x1302, 0xcca9, 0xcca8, 0xc02b, 0xc02f, 0xc02c, 0xc030 }; // không có lệnh AES thì ChaCha20 vừa nhanh vừa không lộ khoá qua bộ đệm
    const u16 *o = aes_fast() ? fast : soft; for (int i = 0; i < 9; i++) if (t->versions & (suites[suite_index(o[i])].ver == 13 ? TLS_13 : TLS_12)) { put16(p, o[i]); p += 2; } put16(cs, (u32)(p - cs - 2)); *p++ = 1; *p++ = 0;
    u8 *ex = p; p += 2;
#define EXT(id) put16(p, id); u8 *l = p + 2; p += 4;
#define END put16(l, (u32)(p - l - 2));
    bool ip = strchr(t->host, ':') || strspn(t->host, "0123456789.") == strlen(t->host);
    if (*t->host && !ip) { EXT(0) u32 n = (u32)strlen(t->host); while (n && t->host[n - 1] == '.') n--; put16(p, n + 3); p[2] = 0; put16(p + 3, n); memcpy(p + 5, t->host, n); p += 5 + n; END }
    { EXT(10) put16(p, 6); put16(p + 2, 29); put16(p + 4, 23); put16(p + 6, 24); p += 8; END }
    { EXT(13) static const u16 sa[] = { 0x0403, 0x0503, 0x0603, 0x0804, 0x0805, 0x0806, 0x0809, 0x080a, 0x080b, 0x0401, 0x0501, 0x0601 }; put16(p, sizeof sa); p += 2; for (size_t i = 0; i < sizeof sa / 2; i++) { put16(p, sa[i]); p += 2; } END }
    if (t->nalpn) { EXT(16) u8 *q = p; p += 2; for (int i = 0; i < t->nalpn; i++) { size_t n = strlen(t->alpn[i]); *p++ = (u8)n; memcpy(p, t->alpn[i], n); p += n; } put16(q, (u32)(p - q - 2)); END }
    if (t->versions & TLS_12) { { EXT(11) *p++ = 1; *p++ = 0; END } { EXT(23) END } { EXT(0xff01) *p++ = 0; END } }
    if (t->versions & TLS_13) {
        { EXT(43) *p++ = t->versions & TLS_12 ? 4 : 2; put16(p, 0x0304); p += 2; if (t->versions & TLS_12) { put16(p, 0x0303); p += 2; } END } { EXT(45) *p++ = 1; *p++ = 1; END }
        { EXT(51) u8 *q = p; p += 2; if (!t->group || t->group == 29) { put16(p, 29); put16(p + 2, 32); memcpy(p + 4, t->xp, 32); p += 36; } if (t->group == 23 || t->group == 24) { u32 n = 2 * ec_bytes(t->pcurve); put16(p, (u32)t->group); put16(p + 2, n + 1); p[4] = 4; memcpy(p + 5, t->pp, n); p += 5 + n; } put16(q, (u32)(p - q - 2)); END }
        if (t->ncookie) { EXT(44) put16(p, t->ncookie); memcpy(p + 2, t->cookie, t->ncookie); p += 2 + t->ncookie; END }
    }
    put16(ex, (u32)(p - ex - 2)); send_hs(t, 1, m, (size_t)(p - m));
}
Tls *tls_new(const char *host, int versions, u32 ignore, const char *const *alpn) {
    Tls *t = calloc(1, sizeof *t); if (!t) return NULL; snprintf(t->host, sizeof t->host, "%s", host ? host : ""); t->versions = versions & 3 ? versions & 3 : 3; t->ignore = ignore;
    for (; alpn && *alpn && t->nalpn < 4; alpn++) snprintf(t->alpn[t->nalpn++], 16, "%s", *alpn);
    m_random(t->crand, 32); m_random(t->sid, 32); ec_keygen(CV_X25519, t->xk, t->xp); return t;
}
void tls_free(Tls *t) { if (!t) return; for (int i = 0; i < t->nchain; i++) x509_free(t->chain[i]); bytes_free(&t->in); bytes_free(&t->out); bytes_free(&t->plain); bytes_free(&t->hs); bytes_free(&t->tr); explicit_bzero(t, sizeof *t); free(t); }
void tls_start(Tls *t) { hello(t); }

// ---- thông điệp bắt tay ----
static bool got_hello(Tls *t, const u8 *p, size_t n) {
    static const u8 retry[32] = { 0xCF, 0x21, 0xAD, 0x74, 0xE5, 0x9A, 0x61, 0x11, 0xBE, 0x1D, 0x8C, 0x02, 0x1E, 0x65, 0xB8, 0x91, 0xC2, 0xA2, 0x11, 0x16, 0x7A, 0xBB, 0x8C, 0x5E, 0x07, 0x9E, 0x09, 0xE2, 0xC8, 0xA8, 0x33, 0x9C };
    if (n < 38 || n < 38u + p[34]) return fail(t, 50, "ServerHello cụt");
    u32 sn = p[34], at = 35 + sn; int ver = (int)get16(p), id = (int)get16(p + at), group = 0; const u8 *share = NULL; u32 shn = 0; bool hrr = !memcmp(p + 2, retry, 32), sid_same = sn == 32 && !memcmp(p + 35, t->sid, 32); if (p[at + 2]) return fail(t, 47, "nén không được phép");
    memcpy(t->srand, p + 2, 32); at += 3; size_t end = n; if (at + 2 <= n) { end = at + 2 + get16(p + at); at += 2; if (end > n) return fail(t, 50, "phần mở rộng cụt"); }
    while (at + 4 <= end) {
        u32 k = get16(p + at), l = get16(p + at + 2); const u8 *v = p + at + 4; at += 4 + l; if (at > end) return fail(t, 50, "phần mở rộng cụt");
        if (k == 43 && l == 2) ver = (int)get16(v); else if (k == 51 && l >= 2) { group = (int)get16(v); if (!hrr) { if (l < 4 || get16(v + 2) != l - 4) return fail(t, 50, "khoá chung cụt"); share = v + 4; shn = l - 4; } }
        else if (k == 23) t->ems = true; else if (k == 44 && hrr && l >= 2 && l - 2 <= sizeof t->cookie) { t->ncookie = l - 2; memcpy(t->cookie, v + 2, l - 2); } else if (k == 16 && l >= 3 && v[2] < 32 && v[2] + 3u <= l) { memcpy(t->alpn_got, v + 3, v[2]); t->alpn_got[v[2]] = 0; }
        else if (k == 0xff01 && (l != 1 || v[0])) return fail(t, 40, "renegotiation_info sai");
    }
    int s = suite_index(id); if (s < 0 || (ver != 0x304 && ver != 0x303) || !(t->versions & (ver == 0x304 ? TLS_13 : TLS_12)) || suites[s].ver != (ver == 0x304 ? 13 : 12)) return fail(t, ver == 0x304 || ver == 0x303 ? 47 : 70, "máy chủ chọn phiên bản hoặc bộ mã không được đưa ra");
    if (t->retried && (s != t->suite || ver != 0x304)) return fail(t, 47, "bộ mã đổi sau HelloRetryRequest");
    t->suite = s; t->ver = ver; t->ha = suites[s].ha; t->keyn = suites[s].kind == AEAD_AES128 ? 16 : 32;
    if (ver == 0x303) { if (t->versions & TLS_13 && !memcmp(t->srand + 24, "DOWNGRD", 7)) return fail(t, 47, "có kẻ ép hạ phiên bản TLS"); t->state = S_CERT12; return true; }
    if (!sid_same) return fail(t, 47, "session id không khớp");
    if (hrr) {
        if (t->retried || (group != 23 && group != 24 && !t->ncookie)) return fail(t, 47, "HelloRetryRequest không hợp lệ");
        u8 h[68]; size_t shl = t->tr.n; (void)shl; // transcript: thay ClientHello đầu bằng băm của nó
        size_t last = n + 4; mh_once(t->ha, t->tr.p, t->tr.n - last, h + 4); h[0] = 254; h[1] = h[2] = 0; h[3] = (u8)mh_size(t->ha); Bytes k = { 0 }; bytes_add(&k, h, 4 + h[3]); bytes_add(&k, t->tr.p + t->tr.n - last, last); bytes_free(&t->tr); t->tr = k;
        t->retried = true; if (group) { t->group = group; t->pcurve = group == 23 ? CV_P256 : CV_P384; ec_keygen(t->pcurve, t->pk, t->pp); } hello(t); return true;
    }
    u8 z[66], zero[64] = { 0 }, e[64], d[64], h[64], ds[64], salt[64]; u32 zn, hs = mh_size(t->ha); if (!share || group != (t->group ? t->group : 29)) return fail(t, 47, "nhóm khoá không khớp");
    if (group == 29) { zn = 32; if (shn != 32 || !ec_shared(CV_X25519, t->xk, share, z)) return fail(t, 47, "khoá X25519 hỏng"); } else { zn = ec_bytes(t->pcurve); if (shn != 2 * zn + 1 || share[0] != 4 || !ec_shared(t->pcurve, t->pk, share + 1, z)) return fail(t, 47, "điểm không nằm trên đường cong"); }
    mh_hmac(t->ha, zero, hs, zero, hs, NULL, 0, e); mh_once(t->ha, "", 0, h); label(t->ha, e, "derived", h, hs, salt, hs); mh_hmac(t->ha, salt, hs, z, zn, NULL, 0, t->hsec);
    tr_hash(t, d); label(t->ha, t->hsec, "c hs traffic", d, hs, t->ctraf, hs); label(t->ha, t->hsec, "s hs traffic", d, hs, t->straf, hs); label(t->ha, t->hsec, "derived", h, hs, ds, hs); mh_hmac(t->ha, ds, hs, zero, hs, NULL, 0, t->master);
    explicit_bzero(z, sizeof z); if (LEFT(&t->hs)) return fail(t, 10, "thông điệp dính qua lúc đổi khoá"); put_record(t, 20, (u8[1]){ 1 }, 1); use_traffic(t, true, t->straf); use_traffic(t, false, t->ctraf); t->state = S_ENC_EXT; return true; // CCS giả cho thiết bị giữa đường
}
static bool got_certs(Tls *t, const u8 *p, size_t n, bool v13) {
    size_t at = 0; if (v13) { if (n < 1 || n < 1u + p[0]) return fail(t, 50, "Certificate cụt"); at = 1 + p[0]; } if (at + 3 > n || at + 3 + get24(p + at) != n) return fail(t, 50, "Certificate cụt"); at += 3;
    while (at + 3 <= n) { u32 l = get24(p + at); at += 3; if (l > n - at) return fail(t, 50, "Certificate cụt"); if (t->nchain < 10) { X509 *x = x509_parse(p + at, l); if (!x && !t->nchain) return fail(t, 42, "không đọc được chứng chỉ máy chủ"); if (x) t->chain[t->nchain++] = x; } at += l; if (v13) { if (at + 2 > n || get16(p + at) > n - at - 2) return fail(t, 50, "Certificate cụt"); at += 2 + get16(p + at); } }
    if (!t->nchain) return fail(t, 42, "máy chủ không đưa chứng chỉ");
    t->cert_err = x509_verify(t->chain, t->nchain, *t->host ? t->host : NULL, time(NULL), true, NULL, NULL, 0); if (!*t->host) t->cert_err |= VE_NAME; u32 e = t->cert_err & ~VE_PARTIAL & ~t->ignore; if (!e) return true;
    return fail(t, e & VE_DATE ? 45 : e & VE_UNTRUSTED ? 48 : e & VE_NAME ? 42 : 46, e & VE_UNTRUSTED ? "chứng chỉ không do gốc tin cậy nào ký" : e & VE_DATE ? "chứng chỉ hết hạn hoặc chưa có hiệu lực" : e & VE_NAME ? "chứng chỉ không dành cho tên máy chủ này" : "chứng chỉ không dùng được cho máy chủ");
}
static bool check_sig(Tls *t, int scheme, const u8 *data, size_t n, const u8 *sig, u32 sn, bool v13) {
    const PubKey *k = &t->chain[0]->key; int hi = scheme >> 8, lo = scheme & 255, ha = 0; u8 h[64];
    if (hi == 8 && lo >= 4 && lo <= 11 && lo != 7 && lo != 8) { ha = MH_SHA256 + (lo >= 9 ? lo - 9 : lo - 4); if (k->kind != 1 || sn != k->rsa->bytes) return false; mh_once(ha, data, n, h); return rsa_check(k->rsa, PAD_PSS, ha, h, mh_size(ha), sig, (i32)mh_size(ha)); }
    ha = hi == 4 ? MH_SHA256 : hi == 5 ? MH_SHA384 : hi == 6 ? MH_SHA512 : 0; if (!ha) return false; mh_once(ha, data, n, h);
    if (lo == 1) return !v13 && k->kind == 1 && sn == k->rsa->bytes && rsa_check(k->rsa, PAD_PKCS1, ha, h, mh_size(ha), sig, 0);
    if (lo != 3 || k->kind != 2 || (v13 && k->curve != hi - 3)) return false;
    Span s = { sig, sn }; Der q, r, v; u8 rb[66] = { 0 }, sb[66] = { 0 }; u32 b = ec_bytes(k->curve); if (!der_want(&s, 0x30, &q) || !der_want(&q.body, 2, &r) || !der_want(&q.body, 2, &v)) return false;
    while (r.body.n && !*r.body.p) r.body.p++, r.body.n--; while (v.body.n && !*v.body.p) v.body.p++, v.body.n--; if (r.body.n > b || v.body.n > b) return false; memcpy(rb + b - r.body.n, r.body.p, r.body.n); memcpy(sb + b - v.body.n, v.body.p, v.body.n); return ec_verify(k->curve, k->pub, h, mh_size(ha), rb, sb);
}
static bool got_ske(Tls *t, const u8 *p, size_t n) { // ServerKeyExchange của 1.2: khoá ECDHE kèm chữ ký
    if (n < 4 || p[0] != 3) return fail(t, 47, "ServerKeyExchange lạ"); int g = (int)get16(p + 1); u32 pn = p[3], at = 4 + pn; if (at + 4 > n || get16(p + at + 2) != n - at - 4) return fail(t, 50, "ServerKeyExchange cụt");
    u8 *d = malloc(64 + at); if (!d) return false; memcpy(d, t->crand, 32); memcpy(d + 32, t->srand, 32); memcpy(d + 64, p, at); bool ok = check_sig(t, (int)get16(p + at), d, 64 + at, p + at + 4, (u32)(n - at - 4), false); free(d); if (!ok) return fail(t, 51, "chữ ký khoá của máy chủ sai");
    u8 z[66], pm[1]; (void)pm; if (g == 29) { if (pn != 32 || !ec_shared(CV_X25519, t->xk, p + 4, z)) return fail(t, 47, "khoá X25519 hỏng"); memcpy(t->master, z, 32); t->group = 29; }
    else if (g == 23 || g == 24) { t->pcurve = g == 23 ? CV_P256 : CV_P384; u32 b = ec_bytes(t->pcurve); if (pn != 2 * b + 1 || p[4] != 4 || !ec_keygen(t->pcurve, t->pk, t->pp) || !ec_shared(t->pcurve, t->pk, p + 5, z)) return fail(t, 47, "điểm không nằm trên đường cong"); memcpy(t->master, z, b); t->group = g; }
    else return fail(t, 47, "nhóm khoá không được đưa ra");
    explicit_bzero(z, sizeof z); t->state = S_DONE12; return true;
}
static bool finish12(Tls *t) { // ServerHelloDone: gửi khoá, đổi mã, Finished
    if (t->want_cert) send_hs(t, 11, (u8[3]){ 0, 0, 0 }, 3);
    u8 m[98], h[64], kb[88]; u32 b = t->group == 29 ? 32 : ec_bytes(t->pcurve), n = 0; if (t->group == 29) { m[0] = 32; memcpy(m + 1, t->xp, 32); n = 33; } else { m[0] = (u8)(2 * b + 1); m[1] = 4; memcpy(m + 2, t->pp, 2 * b); n = 2 * b + 2; } send_hs(t, 16, m, n);
    u8 pm[48]; memcpy(pm, t->master, b); tr_hash(t, h); if (t->ems) prf(t->ha, pm, b, "extended master secret", h, mh_size(t->ha), NULL, 0, t->master, 48); else prf(t->ha, pm, b, "master secret", t->crand, 32, t->srand, 32, t->master, 48); explicit_bzero(pm, sizeof pm);
    u32 ivn = suites[t->suite].kind == AEAD_CHACHA ? 12 : 4, kn = (u32)t->keyn; prf(t->ha, t->master, 48, "key expansion", t->srand, 32, t->crand, 32, kb, 2 * kn + 2 * ivn);
    put_record(t, 20, (u8[1]){ 1 }, 1); aead_key(&t->wk, suites[t->suite].kind, kb); aead_key(&t->rk, suites[t->suite].kind, kb + kn); memcpy(t->wiv, kb + 2 * kn, ivn); memcpy(t->riv, kb + 2 * kn + ivn, ivn); t->wseq = 0; t->wenc = true; explicit_bzero(kb, sizeof kb);
    tr_hash(t, h); u8 v[12]; prf(t->ha, t->master, 48, "client finished", h, mh_size(t->ha), NULL, 0, v, 12); send_hs(t, 20, v, 12); t->state = S_CCS12; return true;
}
static bool message(Tls *t, u8 type, const u8 *p, size_t n) { // transcript đã kể cả thông điệp này, trừ khi nói khác
    u32 hs = mh_size(t->ha); u8 h[64], k[64], v[64];
    if (type == 0 && t->ver != 0x304) { if (t->state == S_OPEN) put_record(t, 21, (u8[2]){ 1, 100 }, 2); return true; } // HelloRequest: không bắt tay lại
    switch (t->state) {
    case S_HELLO: return type == 2 ? got_hello(t, p, n) : fail(t, 10, "chờ ServerHello");
    case S_ENC_EXT: {
        if (type != 8 || n < 2 || get16(p) != n - 2) return fail(t, 10, "chờ EncryptedExtensions");
        for (size_t at = 2; at + 4 <= n;) { u32 e = get16(p + at), l = get16(p + at + 2); const u8 *x = p + at + 4; if (l > n - at - 4) return fail(t, 50, "phần mở rộng cụt"); if (e == 16 && l >= 3 && x[2] < 32 && x[2] + 3u <= l) { memcpy(t->alpn_got, x + 3, x[2]); t->alpn_got[x[2]] = 0; } at += 4 + l; } t->state = S_CERT13; return true; }
    case S_CERT13:
        if (type == 13 && !t->want_cert) { t->want_cert = true; if (n < 1 || p[0]) return fail(t, 47, "CertificateRequest lạ"); return true; }
        if (type != 11) return fail(t, 10, "chờ Certificate"); if (!got_certs(t, p, n, true)) return false; t->state = S_CERTV; return true;
    case S_CERTV: {
        if (type != 15 || n < 4 || get16(p + 2) != n - 4) return fail(t, 10, "chờ CertificateVerify"); u8 d[64 + 34 + 64]; memset(d, 32, 64); memcpy(d + 64, "TLS 1.3, server CertificateVerify", 34); mh_once(t->ha, t->tr.p, t->tr.n - n - 4, d + 98);
        if (!check_sig(t, (int)get16(p), d, 98 + hs, p + 4, (u32)n - 4, true)) return fail(t, 51, "chữ ký của máy chủ sai"); t->state = S_FIN13; return true; }
    case S_FIN13: {
        if (type != 20 || n != hs) return fail(t, 10, "chờ Finished"); label(t->ha, t->straf, "finished", NULL, 0, k, hs); mh_once(t->ha, t->tr.p, t->tr.n - n - 4, h); mh_hmac(t->ha, k, hs, h, hs, NULL, 0, v); if (!m_same(v, p, hs)) return fail(t, 51, "Finished sai"); if (LEFT(&t->hs) != 0) return fail(t, 10, "thông điệp dính qua lúc đổi khoá");
        tr_hash(t, h); label(t->ha, t->master, "c ap traffic", h, hs, t->cap, hs); label(t->ha, t->master, "s ap traffic", h, hs, t->sap, hs);
        if (t->want_cert) send_hs(t, 11, (u8[4]){ 0, 0, 0, 0 }, 4);
        label(t->ha, t->ctraf, "finished", NULL, 0, k, hs); tr_hash(t, h); mh_hmac(t->ha, k, hs, h, hs, NULL, 0, v); send_hs(t, 20, v, hs); use_traffic(t, true, t->sap); use_traffic(t, false, t->cap); t->state = S_OPEN; bytes_free(&t->tr); return true; }
    case S_CERT12: if (type != 11) return fail(t, 10, "chờ Certificate"); if (!got_certs(t, p, n, false)) return false; if (t->chain[0]->key.kind != (suites[t->suite].ec ? 2 : 1)) return fail(t, 47, "chứng chỉ không hợp bộ mã"); t->state = S_SKE; return true;
    case S_SKE: if (type == 22) return true; return type == 12 ? got_ske(t, p, n) : fail(t, 10, "chờ ServerKeyExchange"); // 22: CertificateStatus
    case S_DONE12: if (type == 13) { t->want_cert = true; return true; } return type == 14 && !n ? finish12(t) : fail(t, 10, "chờ ServerHelloDone");
    case S_CCS12: return type == 4 ? true : fail(t, 10, "Finished trước khi đổi mã");
    case S_FIN12: if (type == 4) return true; if (type != 20 || n != 12) return fail(t, 10, "chờ Finished"); mh_once(t->ha, t->tr.p, t->tr.n - n - 4, h); prf(t->ha, t->master, 48, "server finished", h, hs, NULL, 0, v, 12); if (!m_same(v, p, 12)) return fail(t, 51, "Finished sai"); t->state = S_OPEN; bytes_free(&t->tr); return true;
    case S_OPEN:
        if (t->ver == 0x304 && type == 4) return true; // vé phiên: không nối lại phiên nên bỏ
        if (t->ver == 0x304 && type == 24 && n == 1 && p[0] < 2) { label(t->ha, t->sap, "traffic upd", NULL, 0, v, hs); memcpy(t->sap, v, hs); use_traffic(t, true, t->sap); if (p[0]) { u8 m[5] = { 24, 0, 0, 1, 0 }; put_record(t, 22, m, 5); label(t->ha, t->cap, "traffic upd", NULL, 0, v, hs); memcpy(t->cap, v, hs); use_traffic(t, false, t->cap); } return true; }
        return fail(t, 10, "thông điệp lạ sau khi nối");
    }
    return false;
}
static bool record(Tls *t, u8 type, u8 *p, size_t n) { // đã giải mã
    switch (type) {
    case 20: if (n != 1 || p[0] != 1) return fail(t, 10, "ChangeCipherSpec lạ"); if (t->state == S_CCS12) { if (LEFT(&t->hs)) return fail(t, 10, "đổi mã giữa thông điệp"); t->renc = true; t->rseq = 0; t->state = S_FIN12; return true; } return t->ver == 0x304 && t->state != S_OPEN ? true : fail(t, 10, "ChangeCipherSpec sai lúc");
    case 21: if (n != 2) return fail(t, 50, "cảnh báo cụt"); if (p[1] == 0) { t->ended = true; return true; } if (p[0] == 1 && t->ver != 0x304) return true; { char m[64]; snprintf(m, sizeof m, "máy chủ báo lỗi TLS số %d", p[1]); return fail(t, 0, m); }
    case 22:
        if (!n || !bytes_add(&t->hs, p, n)) return fail(t, 10, "bản ghi bắt tay rỗng");
        while (LEFT(&t->hs) >= 4) {
            u32 l = get24(HEAD(&t->hs) + 1); if (l > 1 << 18) return fail(t, 50, "thông điệp bắt tay quá dài"); if (LEFT(&t->hs) < l + 4) break;
            u8 *m = malloc(l + 4); if (!m) return fail(t, 80, "hết bộ nhớ"); memcpy(m, HEAD(&t->hs), l + 4); bytes_eat(&t->hs, l + 4); if (t->state != S_OPEN && !(m[0] == 0 && t->ver != 0x304)) bytes_add(&t->tr, m, l + 4); bool ok = message(t, m[0], m + 4, l); free(m); if (!ok) return false;
        } return true;
    case 23: if (t->state != S_OPEN || LEFT(&t->hs)) return fail(t, 10, "dữ liệu trước khi bắt tay xong"); return bytes_add(&t->plain, p, n) || fail(t, 80, "hết bộ nhớ");
    }
    return fail(t, 10, "loại bản ghi lạ");
}
bool tls_feed(Tls *t, const void *p, size_t n) {
    if (t->state == S_DEAD || (n && !bytes_add(&t->in, p, n))) return false;
    while (LEFT(&t->in) >= 5 && !t->ended) {
        u8 *r = HEAD(&t->in), type = r[0], iv[12], aad[13]; size_t l = get16(r + 3); if (type < 20 || type > 23 || r[1] != 3) return fail(t, 70, "bên kia không nói TLS"); if (l > 16384 + 256) return fail(t, 22, "bản ghi quá dài"); if (LEFT(&t->in) < l + 5) break;
        u8 *b = r + 5; size_t m = l;
        if (t->renc && !(type == 20 && t->ver == 0x304)) {
            if (t->ver == 0x304) { if (type != 23 || l < 17) return fail(t, 10, "bản ghi không mã hoá"); nonce(t->riv, t->rseq++, iv); m = l - 16; if (!aead_open(&t->rk, iv, r, 5, b, m, b, b + m)) return fail(t, 20, "bản ghi bị sửa"); while (m && !b[m - 1]) m--; if (!m) return fail(t, 10, "bản ghi rỗng"); type = b[--m]; }
            else { u32 ex = t->rk.kind != AEAD_CHACHA ? 8 : 0; if (l < ex + 16) return fail(t, 20, "bản ghi cụt"); m = l - ex - 16; for (int i = 0; i < 8; i++) aad[i] = (u8)(t->rseq >> (56 - 8 * i)); aad[8] = type; aad[9] = 3; aad[10] = 3; put16(aad + 11, (u32)m); if (ex) { memcpy(iv, t->riv, 4); memcpy(iv + 4, b, 8); } else nonce(t->riv, t->rseq, iv); t->rseq++; b += ex; if (!aead_open(&t->rk, iv, aad, 13, b, m, b, b + m)) return fail(t, 20, "bản ghi bị sửa"); }
        }
        if (m > 16384) return fail(t, 22, "bản ghi quá dài"); if (!record(t, type, b, m)) return false; bytes_eat(&t->in, l + 5);
    }
    return true;
}
bool tls_write(Tls *t, const void *p, size_t n) { if (t->state != S_OPEN || t->closed) return false; const u8 *b = p; while (n) { size_t k = n < 16384 ? n : 16384; if (!put_record(t, 23, b, k)) return false; b += k; n -= k; } return true; }
void tls_close(Tls *t) { if (t->state != S_DEAD && !t->closed) { t->closed = true; put_record(t, 21, (u8[2]){ 1, 0 }, 2); } }
Bytes *tls_out(Tls *t) { return &t->out; } Bytes *tls_plain(Tls *t) { return &t->plain; }
bool tls_ready(const Tls *t) { return t->state == S_OPEN; } bool tls_ended(const Tls *t) { return t->ended; } const char *tls_error(const Tls *t) { return *t->err ? t->err : NULL; } u32 tls_cert_error(const Tls *t) { return t->cert_err; }
int tls_version(const Tls *t) { return t->ver; } int tls_suite(const Tls *t) { return t->ver ? suites[t->suite].id : 0; } const char *tls_alpn(const Tls *t) { return t->alpn_got; }
X509 **tls_chain(const Tls *t, int *n) { *n = t->nchain; return (X509 **)t->chain; }
size_t tls_need(const Tls *t) { size_t l = LEFT(&t->in); if (l < 5) return 5 - l; size_t w = get16(HEAD(&t->in) + 3) + 5; return w > l ? w - l : 0; }
