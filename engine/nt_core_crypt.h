// Mật mã: băm, HMAC, AES, RC4, RSA viết theo FIPS 180-4, FIPS 197, SP 800-38D, RFC 1321, RFC 8017; và ba bộ API bcrypt, CryptoAPI, DPAPI đứng trên chúng.
// Được nt_core.c chèn vào.

#define NTS_PARAM 0xC000000Du
#define NTS_SMALL 0xC0000023u
#define NTS_NOTSUP 0xC00000BBu
#define NTS_HANDLE 0xC0000008u
#define NTS_NOTFOUND 0xC0000225u
#define NTS_BADSIG 0xC000A000u
#define NTS_TAG 0xC000A002u
#define NTS_BUFSIZE 0xC0000206u
#define NTS_NOMEM 0xC0000017u

// ======== băm ========

enum { H_NONE, H_MD5, H_SHA1, H_SHA256, H_SHA384, H_SHA512 };
typedef struct { int alg; u64 len; union { u32 w[8]; u64 q[8]; } h; u8 buf[128]; } Hash;
static u32 hash_size(int a) { return a == H_MD5 ? 16 : a == H_SHA1 ? 20 : a == H_SHA256 ? 32 : a == H_SHA384 ? 48 : a == H_SHA512 ? 64 : 0; }
static u32 hash_block(int a) { return a >= H_SHA384 ? 128 : 64; }
static u32 be32(const u8 *p) { return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3]; }
static u64 be64(const u8 *p) { return (u64)be32(p) << 32 | be32(p + 4); }
static void put_be32(u8 *p, u32 v) { p[0] = (u8)(v >> 24); p[1] = (u8)(v >> 16); p[2] = (u8)(v >> 8); p[3] = (u8)v; }
static void put_be64(u8 *p, u64 v) { put_be32(p, (u32)(v >> 32)); put_be32(p + 4, (u32)v); }
static u32 rol(u32 v, int n) { return v << n | v >> (32 - n); }
static u32 ror(u32 v, int n) { return v >> n | v << (32 - n); }
static u64 ror64(u64 v, int n) { return v >> n | v << (64 - n); }

// Hằng của SHA-2 là phần lẻ căn bậc ba và bậc hai của các số nguyên tố đầu; tính ra một lần thay vì chép bảng.
static u64 sha_k[80], sha_iv512[8], sha_iv384[8]; static u32 md5_k[64];
static u64 frac_root(u32 p, int cube) { // 64 bit phần lẻ của căn: tìm x lớn nhất với x^n <= p * 2^(64n)
    unsigned __int128 x = 0;
    for (int b = 67; b >= 0; b--) {
        unsigned __int128 t = x | (unsigned __int128)1 << b;
        u32 l[8] = { 0 }, m[4]; for (int i = 0; i < 4; i++) m[i] = (u32)(t >> (32 * i));
        u32 r[12] = { m[0], m[1], m[2], m[3] }; int n = 4;
        for (int k = 1; k < (cube ? 3 : 2); k++) { u32 o[12] = { 0 }; for (int i = 0; i < n; i++) { u64 cy = 0; for (int j = 0; j < 4 && i + j < 12; j++) { cy += (u64)r[i] * m[j] + o[i + j]; o[i + j] = (u32)cy; cy >>= 32; } if (i + 4 < 12) o[i + 4] = (u32)cy; } memcpy(r, o, sizeof r); n += 4; if (n > 12) n = 12; }
        (void)l; int top = cube ? 6 : 4; bool over = false; for (int i = 11; i > top; i--) over |= r[i] != 0;
        if (!over && (r[top] < p)) x = t; // phần nguyên nhỏ hơn p là chưa vượt; p không phải số chính phương nên không có trường hợp bằng
    }
    return (u64)x;
}
static void crypt_setup(void) {
    int n = 0; for (u32 p = 2; n < 80; p++) { bool prime = true; for (u32 d = 2; d * d <= p; d++) prime &= p % d != 0; if (!prime) continue; sha_k[n] = frac_root(p, 1); if (n < 8) sha_iv512[n] = frac_root(p, 0); else if (n < 16) sha_iv384[n - 8] = frac_root(p, 0); n++; }
    for (int i = 0; i < 64; i++) md5_k[i] = (u32)(i64)floor(fabs(sin(i + 1)) * 4294967296.0);
}
static pthread_once_t crypt_once = PTHREAD_ONCE_INIT;
static void hash_begin(Hash *s, int alg) {
    static const u32 iv[5] = { 0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0 };
    pthread_once(&crypt_once, crypt_setup);
    memset(s, 0, sizeof *s); s->alg = alg;
    if (alg == H_MD5 || alg == H_SHA1) memcpy(s->h.w, iv, 20); else if (alg == H_SHA256) for (int i = 0; i < 8; i++) s->h.w[i] = (u32)(sha_iv512[i] >> 32); else memcpy(s->h.q, alg == H_SHA384 ? sha_iv384 : sha_iv512, 64);
}
static void hash_chunk(Hash *s, const u8 *p) {
    if (s->alg == H_MD5) {
        static const u8 rot[16] = { 7, 12, 17, 22, 5, 9, 14, 20, 4, 11, 16, 23, 6, 10, 15, 21 };
        u32 m[16], a = s->h.w[0], b = s->h.w[1], d = s->h.w[2], e = s->h.w[3]; memcpy(m, p, 64);
        for (u32 i = 0; i < 64; i++) { u32 f, g; if (i < 16) f = (b & d) | (~b & e), g = i; else if (i < 32) f = (e & b) | (~e & d), g = (5 * i + 1) & 15; else if (i < 48) f = b ^ d ^ e, g = (3 * i + 5) & 15; else f = d ^ (b | ~e), g = 7 * i & 15; f += a + md5_k[i] + m[g]; a = e; e = d; d = b; b += rol(f, rot[(i >> 4) * 4 + (i & 3)]); }
        s->h.w[0] += a; s->h.w[1] += b; s->h.w[2] += d; s->h.w[3] += e;
    } else if (s->alg == H_SHA1) {
        u32 w[80], a = s->h.w[0], b = s->h.w[1], d = s->h.w[2], e = s->h.w[3], g = s->h.w[4];
        for (int i = 0; i < 80; i++) w[i] = i < 16 ? be32(p + 4 * i) : rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        for (int i = 0; i < 80; i++) { u32 t = rol(a, 5) + g + w[i] + (i < 20 ? ((b & d) | (~b & e)) + 0x5A827999 : i < 40 ? (b ^ d ^ e) + 0x6ED9EBA1 : i < 60 ? ((b & d) | (b & e) | (d & e)) + 0x8F1BBCDC : (b ^ d ^ e) + 0xCA62C1D6); g = e; e = d; d = rol(b, 30); b = a; a = t; }
        s->h.w[0] += a; s->h.w[1] += b; s->h.w[2] += d; s->h.w[3] += e; s->h.w[4] += g;
    } else if (s->alg == H_SHA256) {
        u32 w[64], v[8]; memcpy(v, s->h.w, 32);
        for (int i = 0; i < 64; i++) w[i] = i < 16 ? be32(p + 4 * i) : w[i - 16] + (ror(w[i - 15], 7) ^ ror(w[i - 15], 18) ^ w[i - 15] >> 3) + w[i - 7] + (ror(w[i - 2], 17) ^ ror(w[i - 2], 19) ^ w[i - 2] >> 10);
        for (int i = 0; i < 64; i++) {
            u32 t = v[7] + (ror(v[4], 6) ^ ror(v[4], 11) ^ ror(v[4], 25)) + ((v[4] & v[5]) ^ (~v[4] & v[6])) + (u32)(sha_k[i] >> 32) + w[i], u = (ror(v[0], 2) ^ ror(v[0], 13) ^ ror(v[0], 22)) + ((v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]));
            v[7] = v[6]; v[6] = v[5]; v[5] = v[4]; v[4] = v[3] + t; v[3] = v[2]; v[2] = v[1]; v[1] = v[0]; v[0] = t + u;
        }
        for (int i = 0; i < 8; i++) s->h.w[i] += v[i];
    } else {
        u64 w[80], v[8]; memcpy(v, s->h.q, 64);
        for (int i = 0; i < 80; i++) w[i] = i < 16 ? be64(p + 8 * i) : w[i - 16] + (ror64(w[i - 15], 1) ^ ror64(w[i - 15], 8) ^ w[i - 15] >> 7) + w[i - 7] + (ror64(w[i - 2], 19) ^ ror64(w[i - 2], 61) ^ w[i - 2] >> 6);
        for (int i = 0; i < 80; i++) {
            u64 t = v[7] + (ror64(v[4], 14) ^ ror64(v[4], 18) ^ ror64(v[4], 41)) + ((v[4] & v[5]) ^ (~v[4] & v[6])) + sha_k[i] + w[i], u = (ror64(v[0], 28) ^ ror64(v[0], 34) ^ ror64(v[0], 39)) + ((v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]));
            v[7] = v[6]; v[6] = v[5]; v[5] = v[4]; v[4] = v[3] + t; v[3] = v[2]; v[2] = v[1]; v[1] = v[0]; v[0] = t + u;
        }
        for (int i = 0; i < 8; i++) s->h.q[i] += v[i];
    }
}
static void hash_add(Hash *s, const void *data, u64 n) {
    const u8 *p = data; u32 b = hash_block(s->alg), at = (u32)(s->len % b); s->len += n;
    if (at) { u32 k = b - at; if (n < k) { if (n) memcpy(s->buf + at, p, n); return; } memcpy(s->buf + at, p, k); hash_chunk(s, s->buf); p += k; n -= k; }
    for (; n >= b; p += b, n -= b) hash_chunk(s, p);
    if (n) memcpy(s->buf, p, n);
}
static void hash_end(Hash *s, u8 *out) {
    u32 b = hash_block(s->alg), at = (u32)(s->len % b), tail = b == 128 ? 16 : 8; u64 bits = s->len * 8;
    s->buf[at++] = 0x80; if (at > b - tail) { memset(s->buf + at, 0, b - at); hash_chunk(s, s->buf); at = 0; }
    memset(s->buf + at, 0, b - at); if (s->alg == H_MD5) memcpy(s->buf + b - 8, &bits, 8); else put_be64(s->buf + b - 8, bits);
    hash_chunk(s, s->buf);
    u8 t[64]; if (s->alg == H_MD5) memcpy(t, s->h.w, 16); else if (s->alg <= H_SHA256) for (int i = 0; i < 8; i++) put_be32(t + 4 * i, s->h.w[i]); else for (int i = 0; i < 8; i++) put_be64(t + 8 * i, s->h.q[i]);
    memcpy(out, t, hash_size(s->alg));
}
typedef struct { Hash in, out; bool mac; } Mac; // out chỉ dùng khi là HMAC
static void mac_begin(Mac *m, int alg, bool mac, const u8 *key, u64 n) {
    m->mac = mac; hash_begin(&m->in, alg); if (!mac) return;
    u8 k[128] = { 0 }; u32 b = hash_block(alg);
    if (n > b) { hash_add(&m->in, key, n); hash_end(&m->in, k); hash_begin(&m->in, alg); } else if (n) memcpy(k, key, n);
    for (u32 i = 0; i < b; i++) k[i] ^= 0x36;
    hash_add(&m->in, k, b); hash_begin(&m->out, alg);
    for (u32 i = 0; i < b; i++) k[i] ^= 0x36 ^ 0x5c;
    hash_add(&m->out, k, b);
}
static void mac_end(Mac *m, u8 *out) { hash_end(&m->in, out); if (m->mac) { hash_add(&m->out, out, hash_size(m->in.alg)); hash_end(&m->out, out); } }
static void hash_once(int alg, const void *p, u64 n, u8 *out) { Hash h; hash_begin(&h, alg); hash_add(&h, p, n); hash_end(&h, out); }

// ======== AES ========

typedef struct { u32 e[60], d[60]; int rounds; } Aes;
static u8 sbox[256], sbox_inv[256]; static u32 aes_t[256], aes_ti[256]; static pthread_once_t aes_once = PTHREAD_ONCE_INIT;
static u8 gmul(u8 a, u8 b) { u8 r = 0; for (; b; b >>= 1, a = (u8)(a << 1 ^ (a & 0x80 ? 0x1b : 0))) if (b & 1) r ^= a; return r; }
static void aes_setup(void) {
    u8 p = 1, q = 1; sbox[0] = 0x63; // p chạy qua mọi phần tử khác 0, q luôn là nghịch đảo của p
    do { p = (u8)(p ^ p << 1 ^ (p & 0x80 ? 0x1b : 0)); q ^= (u8)(q << 1); q ^= (u8)(q << 2); q ^= (u8)(q << 4); if (q & 0x80) q ^= 9; u8 x = (u8)(q ^ (u8)(q << 1 | q >> 7) ^ (u8)(q << 2 | q >> 6) ^ (u8)(q << 3 | q >> 5) ^ (u8)(q << 4 | q >> 4)); sbox[p] = x ^ 0x63; } while (p != 1);
    for (int i = 0; i < 256; i++) sbox_inv[sbox[i]] = (u8)i;
    for (int i = 0; i < 256; i++) { u8 s = sbox[i], v = sbox_inv[i]; aes_t[i] = (u32)gmul(s, 2) | (u32)s << 8 | (u32)s << 16 | (u32)gmul(s, 3) << 24; aes_ti[i] = (u32)gmul(v, 14) | (u32)gmul(v, 9) << 8 | (u32)gmul(v, 13) << 16 | (u32)gmul(v, 11) << 24; }
}
static u32 sub_word(u32 w) { return sbox[w & 255] | (u32)sbox[w >> 8 & 255] << 8 | (u32)sbox[w >> 16 & 255] << 16 | (u32)sbox[w >> 24] << 24; }
static bool aes_key(Aes *k, const u8 *key, u32 n) {
    if (n != 16 && n != 24 && n != 32) return false;
    pthread_once(&aes_once, aes_setup);
    int nk = (int)n / 4, all; u8 rc = 1; k->rounds = nk + 6; all = 4 * (k->rounds + 1); memcpy(k->e, key, n);
    for (int i = nk; i < all; i++) { u32 t = k->e[i - 1]; if (i % nk == 0) { t = sub_word(ror(t, 8)) ^ rc; rc = gmul(rc, 2); } else if (nk > 6 && i % nk == 4) t = sub_word(t); k->e[i] = k->e[i - nk] ^ t; }
    for (int r = 0; r <= k->rounds; r++) for (int i = 0; i < 4; i++) { u32 w = k->e[4 * (k->rounds - r) + i]; if (r && r < k->rounds) w = aes_ti[sbox[w & 255]] ^ rol(aes_ti[sbox[w >> 8 & 255]], 8) ^ rol(aes_ti[sbox[w >> 16 & 255]], 16) ^ rol(aes_ti[sbox[w >> 24]], 24); k->d[4 * r + i] = w; }
    return true;
}
static void aes_run(const Aes *k, const u8 *in, u8 *out, bool dec) {
    const u32 *rk = dec ? k->d : k->e, *t = dec ? aes_ti : aes_t; const u8 *sb = dec ? sbox_inv : sbox; u32 s[4], n[4]; int a = dec ? 3 : 1, b = 2, e = dec ? 1 : 3;
    memcpy(s, in, 16); for (int i = 0; i < 4; i++) s[i] ^= rk[i];
    for (int r = 1; r < k->rounds; r++) { rk += 4; for (int i = 0; i < 4; i++) n[i] = t[s[i] & 255] ^ rol(t[s[(i + a) & 3] >> 8 & 255], 8) ^ rol(t[s[(i + b) & 3] >> 16 & 255], 16) ^ rol(t[s[(i + e) & 3] >> 24], 24) ^ rk[i]; memcpy(s, n, 16); }
    rk += 4; for (int i = 0; i < 4; i++) n[i] = (sb[s[i] & 255] | (u32)sb[s[(i + a) & 3] >> 8 & 255] << 8 | (u32)sb[s[(i + b) & 3] >> 16 & 255] << 16 | (u32)sb[s[(i + e) & 3] >> 24] << 24) ^ rk[i];
    memcpy(out, n, 16);
}
enum { M_CBC, M_ECB, M_CFB, M_GCM };
static void xor16(u8 *a, const u8 *b) { u64 x[2], y[2]; memcpy(x, a, 16); memcpy(y, b, 16); x[0] ^= y[0]; x[1] ^= y[1]; memcpy(a, x, 16); }
static void aes_blocks(const Aes *k, int mode, u8 *iv, const u8 *in, u8 *out, u64 n, bool dec, u32 seg) { // in và out được trùng nhau
    u8 t[16], u[16];
    if (mode == M_CFB) { for (u64 i = 0; i < n; i += seg) { u32 m = n - i < seg ? (u32)(n - i) : seg; aes_run(k, iv, t, false); memcpy(u, in + i, m); for (u32 j = 0; j < m; j++) out[i + j] = t[j] ^ u[j]; if (seg < 16) memmove(iv, iv + seg, 16 - seg); memcpy(iv + 16 - seg, dec ? u : out + i, m); } return; }
    for (u64 i = 0; i + 16 <= n; i += 16) {
        memcpy(t, in + i, 16);
        if (mode == M_ECB) aes_run(k, t, out + i, dec);
        else if (dec) { memcpy(u, t, 16); aes_run(k, t, t, true); xor16(t, iv); memcpy(out + i, t, 16); memcpy(iv, u, 16); }
        else { xor16(t, iv); aes_run(k, t, iv, false); memcpy(out + i, iv, 16); }
    }
}
// GHASH: bảng 16 mục cho mỗi khóa
typedef struct { u64 hi[16], lo[16]; } Ghash;
static void ghash_key(Ghash *g, const u8 *h) {
    u64 vh = be64(h), vl = be64(h + 8); memset(g, 0, sizeof *g); g->hi[8] = vh; g->lo[8] = vl;
    for (int i = 4; i; i >>= 1) { u64 c = vl & 1 ? 0xe100000000000000ull : 0; vl = vh << 63 | vl >> 1; vh = vh >> 1 ^ c; g->hi[i] = vh; g->lo[i] = vl; }
    for (int i = 2; i < 16; i *= 2) for (int j = 1; j < i; j++) { g->hi[i + j] = g->hi[i] ^ g->hi[j]; g->lo[i + j] = g->lo[i] ^ g->lo[j]; }
}
static void ghash_mul(const Ghash *g, u8 *y) {
    static const u16 red[16] = { 0, 0x1c20, 0x3840, 0x2460, 0x7080, 0x6ca0, 0x48c0, 0x54e0, 0xe100, 0xfd20, 0xd940, 0xc560, 0x9180, 0x8da0, 0xa9c0, 0xb5e0 };
    u64 zh = 0, zl = 0; for (int i = 15; i >= 0; i--) for (int s = 0; s < 8; s += 4) { if (i != 15 || s) { u32 r = zl & 15; zl = zh << 60 | zl >> 4; zh = zh >> 4 ^ (u64)red[r] << 48; } int k = y[i] >> s & 15; zh ^= g->hi[k]; zl ^= g->lo[k]; }
    put_be64(y, zh); put_be64(y + 8, zl);
}
static void ghash_add(const Ghash *g, u8 *y, const u8 *p, u64 n) { for (; n; ) { u32 m = n < 16 ? (u32)n : 16; for (u32 i = 0; i < m; i++) y[i] ^= p[i]; ghash_mul(g, y); p += m; n -= m; } }
static void gcm_run(const Aes *k, const u8 *iv, u64 ivn, const u8 *aad, u64 an, const u8 *in, u8 *out, u64 n, u8 *tag, bool dec) {
    Ghash g; u8 h[16] = { 0 }, j[16] = { 0 }, y[16] = { 0 }, s[16], ks[16], len[16]; aes_run(k, h, h, false); ghash_key(&g, h);
    if (ivn == 12) { memcpy(j, iv, 12); j[15] = 1; } else { ghash_add(&g, j, iv, ivn); memset(len, 0, 16); put_be64(len + 8, ivn * 8); ghash_add(&g, j, len, 16); }
    aes_run(k, j, s, false); ghash_add(&g, y, aad, an); if (dec) ghash_add(&g, y, in, n);
    u32 ctr = be32(j + 12); for (u64 i = 0; i < n; i += 16) { put_be32(j + 12, ++ctr); aes_run(k, j, ks, false); for (u32 b = 0; b < 16 && i + b < n; b++) out[i + b] = in[i + b] ^ ks[b]; }
    if (!dec) ghash_add(&g, y, out, n);
    put_be64(len, an * 8); put_be64(len + 8, n * 8); ghash_add(&g, y, len, 16); xor16(y, s); memcpy(tag, y, 16);
}
typedef struct { u8 s[256], i, j; } Rc4;
static void rc4_key(Rc4 *r, const u8 *k, u32 n) { for (int i = 0; i < 256; i++) r->s[i] = (u8)i; for (u32 i = 0, j = 0; i < 256 && n; i++) { j = (j + r->s[i] + k[i % n]) & 255; u8 t = r->s[i]; r->s[i] = r->s[j]; r->s[j] = t; } r->i = r->j = 0; }
static void rc4_run(Rc4 *r, const u8 *in, u8 *out, u64 n) { for (u64 k = 0; k < n; k++) { r->j = (u8)(r->j + r->s[++r->i]); u8 t = r->s[r->i]; r->s[r->i] = r->s[r->j]; r->s[r->j] = t; out[k] = in[k] ^ r->s[(u8)(r->s[r->i] + r->s[r->j])]; } }

// ======== số lớn và RSA ========

enum { BIG = 260 }; // tới 8192 bit
typedef struct { u32 v[BIG]; int n; } Big;
static void big_trim(Big *a) { while (a->n && !a->v[a->n - 1]) a->n--; }
static bool big_from(Big *a, const u8 *p, u32 len, bool le) { memset(a, 0, sizeof *a); while (len && !(le ? p[len - 1] : *p)) { if (!le) p++; len--; } if (len > 1024) return false; for (u32 i = 0; i < len; i++) a->v[i / 4] |= (u32)(le ? p[i] : p[len - 1 - i]) << (i % 4 * 8); a->n = (int)(len + 3) / 4; big_trim(a); return true; }
static void big_to(const Big *a, u8 *p, u32 len, bool le) { for (u32 i = 0; i < len; i++) { u8 b = i / 4 < BIG ? (u8)(a->v[i / 4] >> (i % 4 * 8)) : 0; p[le ? i : len - 1 - i] = b; } }
static int big_cmp(const u32 *a, const u32 *b, int n) { while (n--) if (a[n] != b[n]) return a[n] < b[n] ? -1 : 1; return 0; }
static u32 big_sub(u32 *a, const u32 *b, int n) { i64 c = 0; for (int i = 0; i < n; i++) { c += (i64)a[i] - b[i]; a[i] = (u32)c; c >>= 32; } return (u32)-c; }
static void mont_mul(u32 *r, const u32 *a, const u32 *b, const u32 *m, u32 inv, int n) {
    u32 t[BIG + 2] = { 0 };
    for (int i = 0; i < n; i++) {
        u64 c = 0; for (int j = 0; j < n; j++) { c += (u64)a[i] * b[j] + t[j]; t[j] = (u32)c; c >>= 32; } c += t[n]; t[n] = (u32)c; t[n + 1] = (u32)(c >> 32);
        u32 q = t[0] * inv; c = (u64)q * m[0] + t[0]; c >>= 32; for (int j = 1; j < n; j++) { c += (u64)q * m[j] + t[j]; t[j - 1] = (u32)c; c >>= 32; } c += t[n]; t[n - 1] = (u32)c; t[n] = t[n + 1] + (u32)(c >> 32);
    }
    if (t[n] || big_cmp(t, m, n) >= 0) big_sub(t, m, n);
    memcpy(r, t, (size_t)n * 4);
}
static bool mod_exp(Big *r, const Big *a, const Big *e, const Big *m) { // m lẻ
    int n = m->n; if (!n || !(m->v[0] & 1) || a->n > n || (a->n == n && big_cmp(a->v, m->v, n) >= 0)) return false;
    u32 inv = 1; for (int i = 0; i < 5; i++) inv *= 2 - m->v[0] * inv;
    inv = -inv;
    u32 one[BIG] = { 1 }, rr[BIG] = { 0 }, x[BIG], y[BIG]; rr[0] = 1; if (n == 1 && m->v[0] == 1) return false;
    for (int i = 0; i < 64 * n; i++) { u32 top = rr[n - 1] >> 31; for (int j = n - 1; j > 0; j--) rr[j] = rr[j] << 1 | rr[j - 1] >> 31; rr[0] <<= 1; if (top || big_cmp(rr, m->v, n) >= 0) big_sub(rr, m->v, n); }
    mont_mul(x, a->v, rr, m->v, inv, n); mont_mul(y, one, rr, m->v, inv, n);
    for (int i = 32 * e->n - 1; i >= 0; i--) { mont_mul(y, y, y, m->v, inv, n); if (e->v[i / 32] >> (i % 32) & 1) mont_mul(y, y, x, m->v, inv, n); }
    mont_mul(y, y, one, m->v, inv, n); memset(r, 0, sizeof *r); memcpy(r->v, y, (size_t)n * 4); r->n = n; big_trim(r); return true;
}
typedef struct { Big n, e, d; u32 bytes; bool priv; } Rsa;
static bool rsa_run(const Rsa *k, const u8 *in, u8 *out, bool priv) { Big a, r; if ((priv && !k->priv) || !big_from(&a, in, k->bytes, false) || !mod_exp(&r, &a, priv ? &k->d : &k->e, &k->n)) return false; big_to(&r, out, k->bytes, false); return true; }
static Rsa *rsa_new(const u8 *n, u32 nn, const u8 *e, u32 en, bool le) { Rsa *k = calloc(1, sizeof *k); if (!k || !big_from(&k->n, n, nn, le) || !big_from(&k->e, e, en, le) || k->n.n < 16 || !(k->n.v[0] & 1) || !k->e.n) { free(k); return NULL; } u32 top = k->n.v[k->n.n - 1], b = 0; while (top) { b++; top >>= 1; } k->bytes = ((u32)(k->n.n - 1) * 32 + b + 7) / 8; return k; }
static bool rsa_from_primes(Rsa *k, const u8 *p, const u8 *q, u32 pn, u32 qn) { // d = (t * phi + 1) / e với e vừa 32 bit
    Big a, b, f; if (k->e.n != 1 || !big_from(&a, p, pn, false) || !big_from(&b, q, qn, false) || a.n + b.n > BIG - 2 || !a.n || !b.n) return false;
    a.v[0]--; b.v[0]--; memset(&f, 0, sizeof f); for (int i = 0; i < a.n; i++) { u64 c = 0; for (int j = 0; j < b.n; j++) { c += (u64)a.v[i] * b.v[j] + f.v[i + j]; f.v[i + j] = (u32)c; c >>= 32; } f.v[i + b.n] = (u32)c; } f.n = a.n + b.n;
    u32 e = k->e.v[0]; u64 r = 0; for (int i = f.n - 1; i >= 0; i--) r = (r << 32 | f.v[i]) % e;
    i64 t0 = 0, t1 = 1, r0 = e, r1 = (i64)r; while (r1) { i64 z = r0 / r1, u = t0 - z * t1; t0 = t1; t1 = u; u = r0 - z * r1; r0 = r1; r1 = u; } if (r0 != 1) return false;
    u32 t = (u32)(((-t0) % (i64)e + e) % e); u64 c = 1; for (int i = 0; i < f.n; i++) { c += (u64)f.v[i] * t; f.v[i] = (u32)c; c >>= 32; } f.v[f.n++] = (u32)c;
    r = 0; for (int i = f.n - 1; i >= 0; i--) { r = r << 32 | f.v[i]; f.v[i] = (u32)(r / e); r %= e; } if (r) return false;
    big_trim(&f); k->d = f; k->priv = true; return true;
}
static u32 digest_info(int alg, u8 *o) { // phần đầu DER trước giá trị băm trong chữ ký PKCS#1
    static const u8 md5[] = { 0x30, 0x20, 0x30, 0x0c, 6, 8, 0x2a, 0x86, 0x48, 0x86, 0xf7, 0x0d, 2, 5, 5, 0, 4, 16 }, sha1[] = { 0x30, 0x21, 0x30, 9, 6, 5, 0x2b, 0x0e, 3, 2, 0x1a, 5, 0, 4, 20 }; u8 s2[] = { 0x30, 0, 0x30, 0x0d, 6, 9, 0x60, 0x86, 0x48, 1, 0x65, 3, 4, 2, 0, 5, 0, 4, 0 };
    if (alg == H_NONE) return 0;
    if (alg == H_MD5) { memcpy(o, md5, sizeof md5); return sizeof md5; }
    if (alg == H_SHA1) { memcpy(o, sha1, sizeof sha1); return sizeof sha1; }
    u32 n = hash_size(alg); s2[1] = (u8)(17 + n); s2[14] = (u8)(alg - H_SHA256 + 1); s2[18] = (u8)n; memcpy(o, s2, sizeof s2); return sizeof s2;
}
static bool pkcs1_block(u8 *o, u32 k, int alg, const u8 *h, u32 hn) { u8 di[32]; u32 d = digest_info(alg, di); if (k < d + hn + 11 || (alg && hn != hash_size(alg))) return false; o[0] = 0; o[1] = 1; memset(o + 2, 0xff, k - d - hn - 3); o[k - d - hn - 1] = 0; memcpy(o + k - d - hn, di, d); memcpy(o + k - hn, h, hn); return true; }
static void mgf1(int alg, const u8 *seed, u32 sn, u8 *out, u32 n) { u8 h[64], ct[4]; u32 hs = hash_size(alg); for (u32 i = 0, at = 0; at < n; i++, at += hs) { Hash s; put_be32(ct, i); hash_begin(&s, alg); hash_add(&s, seed, sn); hash_add(&s, ct, 4); hash_end(&s, h); for (u32 j = 0; j < hs && at + j < n; j++) out[at + j] ^= h[j]; } }
static int rsa_bits(const Rsa *k) { return (k->n.n - 1) * 32 + 32 - __builtin_clz(k->n.v[k->n.n - 1]); }
static bool pss_verify(const Rsa *k, const u8 *em, int alg, const u8 *mh, u32 salt) {
    u32 hs = hash_size(alg), bits = (u32)rsa_bits(k) - 1, n = (bits + 7) / 8, db = n - hs - 1; u8 t[1024], h[64], z[8] = { 0 }; em += k->bytes - n;
    if (n < hs + salt + 2 || em[n - 1] != 0xbc || (bits & 7 && em[0] >> (bits & 7))) return false;
    memcpy(t, em, db); mgf1(alg, em + db, hs, t, db); if (bits & 7) t[0] &= (u8)(0xff >> (8 - (bits & 7)));
    for (u32 i = 0; i < db - salt - 1; i++) if (t[i]) return false;
    if (t[db - salt - 1] != 1) return false;
    Hash s; hash_begin(&s, alg); hash_add(&s, z, 8); hash_add(&s, mh, hs); hash_add(&s, t + db - salt, salt); hash_end(&s, h); return !memcmp(h, em + db, hs);
}
static bool pss_make(const Rsa *k, u8 *em, int alg, const u8 *mh, u32 salt) {
    u32 hs = hash_size(alg), bits = (u32)rsa_bits(k) - 1, n = (bits + 7) / 8, db = n - hs - 1; u8 z[8] = { 0 }; if (n < hs + salt + 2) return false;
    memset(em, 0, k->bytes); em += k->bytes - n; em[db - salt - 1] = 1; random_fill(em + db - salt, salt);
    Hash s; hash_begin(&s, alg); hash_add(&s, z, 8); hash_add(&s, mh, hs); hash_add(&s, em + db - salt, salt); hash_end(&s, em + db);
    mgf1(alg, em + db, hs, em, db); if (bits & 7) em[0] &= (u8)(0xff >> (8 - (bits & 7))); em[n - 1] = 0xbc; return true;
}
static bool rsa_pad(const Rsa *k, u8 *em, const u8 *in, u32 n, int oaep, const u8 *label, u32 ln) { // oaep: loại băm, 0 là PKCS#1
    if (!oaep) { if (n + 11 > k->bytes) return false; em[0] = 0; em[1] = 2; u32 p = k->bytes - n - 3; random_fill(em + 2, p); for (u32 i = 0; i < p; i++) while (!em[2 + i]) random_fill(em + 2 + i, 1); em[2 + p] = 0; memcpy(em + 3 + p, in, n); return true; }
    u32 h = hash_size(oaep), db = k->bytes - h - 1; if (k->bytes < 2 * h + 2 + n) return false;
    memset(em, 0, k->bytes); u8 *d = em + 1 + h; hash_once(oaep, label, ln, d); d[db - n - 1] = 1; memcpy(d + db - n, in, n); random_fill(em + 1, h); mgf1(oaep, em + 1, h, d, db); mgf1(oaep, d, db, em + 1, h); return true;
}
static i64 rsa_unpad(const Rsa *k, u8 *em, int oaep, const u8 *label, u32 ln) { // chỗ dữ liệu bắt đầu, -1 là hỏng
    if (!oaep) { u32 i = 2; if (em[0] || em[1] != 2) return -1; while (i < k->bytes && em[i]) i++; return i < 10 || i >= k->bytes ? -1 : (i64)i + 1; }
    u32 h = hash_size(oaep), db = k->bytes - h - 1, i = h; u8 *d = em + 1 + h, lh[64]; if (k->bytes < 2 * h + 2 || em[0]) return -1;
    mgf1(oaep, d, db, em + 1, h); mgf1(oaep, em + 1, h, d, db); hash_once(oaep, label, ln, lh); if (memcmp(lh, d, h)) return -1;
    while (i < db && !d[i]) i++;
    return i < db && d[i] == 1 ? (i64)(1 + h + i + 1) : -1;
}

// ======== bcrypt ========

enum { A_RNG = 0x52, A_AES, A_RC4, A_RSA, A_PBKDF2 }; // ngoài H_*
typedef struct { u32 magic; int alg, mode; bool mac; u32 flags; } BAlg;
typedef struct { u32 magic; bool reuse, done; u32 count; Mac now, first; } BHash;
typedef struct { u32 magic; int alg, mode; u32 seg, secret_n; u8 secret[64], iv[16]; Aes aes; Rc4 rc4; Rsa *rsa; u32 padding; u32 calg; } BKey; // CryptoAPI dùng chung khóa này
enum { MG_ALG = 0x474C4142, MG_HASH = 0x48534142, MG_KEY = 0x59454B42, MG_CHASH = 0x48534143 };
static const struct { const char *name; int alg; } alg_names[] = { { "RNG", A_RNG }, { "FIPS186DSARNG", A_RNG }, { "MD5", H_MD5 }, { "SHA1", H_SHA1 }, { "SHA256", H_SHA256 }, { "SHA384", H_SHA384 }, { "SHA512", H_SHA512 }, { "AES", A_AES }, { "RC4", A_RC4 }, { "RSA", A_RSA }, { "RSA_SIGN", A_RSA }, { "PBKDF2", A_PBKDF2 } };
static int alg_by_name(const u16 *w) { char b[64]; if (!w) return 0; w2a(w, -1, b, sizeof b); for (size_t i = 0; i < sizeof alg_names / sizeof *alg_names; i++) if (!cmpi(b, alg_names[i].name)) return alg_names[i].alg; return 0; }
static const char *alg_name(int a) { for (size_t i = 0; i < sizeof alg_names / sizeof *alg_names; i++) if (alg_names[i].alg == a) return alg_names[i].name; return ""; }
static BAlg *balg_get(u64 h) { // handle giả của Windows 10: số nhỏ có đuôi 1
    static BAlg fixed[] = { { MG_ALG, H_MD5, 0, 0, 0 }, { MG_ALG, H_SHA1, 0, 0, 0 }, { MG_ALG, H_SHA256, 0, 0, 0 }, { MG_ALG, H_SHA384, 0, 0, 0 }, { MG_ALG, H_SHA512, 0, 0, 0 }, { MG_ALG, A_RC4, 0, 0, 0 }, { MG_ALG, A_RNG, 0, 0, 0 }, { MG_ALG, H_MD5, 0, 1, 0 }, { MG_ALG, H_SHA1, 0, 1, 0 }, { MG_ALG, H_SHA256, 0, 1, 0 }, { MG_ALG, H_SHA384, 0, 1, 0 }, { MG_ALG, H_SHA512, 0, 1, 0 }, { MG_ALG, A_RSA, 0, 0, 0 } },
        aes[] = { { MG_ALG, A_AES, M_CBC, 0, 0 }, { MG_ALG, A_AES, M_ECB, 0, 0 }, { MG_ALG, A_AES, M_CFB, 0, 0 }, { 0, 0, 0, 0, 0 }, { MG_ALG, A_AES, M_GCM, 0, 0 } }, kdf = { MG_ALG, A_PBKDF2, 0, 0, 0 };
    BAlg *a = h == 0x331 ? &kdf : (h & 15) == 1 && h >= 0x21 && h <= 0xe1 ? &fixed[(h >> 4) - 2] : (h & 15) == 1 && h >= 0x1a1 && h <= 0x1e1 ? &aes[(h >> 4) - 0x1a] : h < 0x10000 ? NULL : (BAlg *)h;
    return a && a->magic == MG_ALG ? a : NULL;
}
F(BCryptGenRandom) { if (!P(void, 1) && U32(2)) return NTS_PARAM; if (!arg(c, 0) && !(U32(3) & 2)) return NTS_HANDLE; random_fill(P(void, 1), U32(2)); return 0; }
F(BCryptOpenAlgorithmProvider) {
    int a = alg_by_name(P(u16, 1)); u32 fl = U32(3); if (!arg(c, 0) || !arg(c, 1)) return NTS_PARAM;
    *P(u64, 0) = 0; if (!a) return NTS_NOTFOUND;
    if (fl & ~0x78u || (fl & 0x48 && !hash_size(a))) return NTS_PARAM;
    BAlg *b = calloc(1, sizeof *b); if (!b) return NTS_NOMEM;
    *b = (BAlg){ MG_ALG, a, M_CBC, fl >> 3 & 1, fl }; *P(u64, 0) = (u64)b; return 0;
}
F(BCryptCloseAlgorithmProvider) { BAlg *a = balg_get(arg(c, 0)); if (!a) return NTS_HANDLE; if (arg(c, 0) >= 0x10000) { a->magic = 0; free(a); } return 0; }
static u32 prop_out(Cpu *c, const void *v, u32 n) { if (!P(u32, 4)) return NTS_PARAM; *P(u32, 4) = n; if (!P(void, 2)) return 0; if (U32(3) < n) return NTS_SMALL; memcpy(P(void, 2), v, n); return 0; }
static u32 prop_text(Cpu *c, const char *s) { u16 w[64]; size_t n = a2w(s, -1, w, 64); return prop_out(c, w, (u32)(n + 1) * 2); }
F(BCryptGetProperty) {
    char p[64]; u64 h = arg(c, 0); int alg, mode = 0; bool mac = false; u32 key_bits = 0; BKey *k = NULL; static const char *const modes[] = { "ChainingModeCBC", "ChainingModeECB", "ChainingModeCFB", "ChainingModeGCM" };
    if (!arg(c, 1)) return NTS_PARAM;
    w2a(P(u16, 1), -1, p, sizeof p); BAlg *a = balg_get(h); u32 magic = h >= 0x10000 ? *(u32 *)h : 0;
    if (a) { alg = a->alg; mode = a->mode; mac = a->mac; } else if (magic == MG_KEY) { k = (BKey *)h; alg = k->alg; mode = k->mode; key_bits = k->rsa ? k->rsa->bytes * 8 : k->secret_n * 8; } else if (magic == MG_HASH) { alg = ((BHash *)h)->now.in.alg; mac = ((BHash *)h)->now.mac; } else return NTS_HANDLE;
    u32 v, hs = hash_size(alg);
    if (!strcmp(p, "AlgorithmName")) return prop_text(c, alg_name(alg));
    if (!strcmp(p, "MultiObjectLength") && a && hs) {
        u32 lengths[2]={0,sizeof(BHash)};
        return prop_out(c,lengths,sizeof lengths);
    }
    if (!strcmp(p, "ObjectLength")) { if (!hs && alg != A_AES && alg != A_RC4) return NTS_NOTSUP; v = hs ? sizeof(BHash) : 654; return prop_out(c, &v, 4); }
    if (!strcmp(p, "HashDigestLength") && hs) return prop_out(c, &hs, 4);
    if (!strcmp(p, "HashBlockLength") && hs) { v = hash_block(alg); return prop_out(c, &v, 4); }
    if (!strcmp(p, "HashOIDList") || !strcmp(p, "ProviderHandle")) return NTS_NOTSUP;
    if (!strcmp(p, "BlockLength")) { if (alg == A_RSA && k) { v = k->rsa->bytes; return prop_out(c, &v, 4); } if (alg != A_AES && alg != A_RC4) return NTS_NOTSUP; v = alg == A_AES ? 16 : 1; return prop_out(c, &v, 4); }
    if (!strcmp(p, "ChainingMode") && alg == A_AES) return prop_text(c, modes[mode]);
    if (!strcmp(p, "ChainingMode")) return prop_text(c, "ChainingModeN/A");
    if (!strcmp(p, "MessageBlockLength") && alg == A_AES) { v = k ? k->seg : 1; return prop_out(c, &v, 4); }
    if ((!strcmp(p, "KeyLength") || !strcmp(p, "KeyStrength") || !strcmp(p, "PublicKeyLength")) && k) return prop_out(c, &key_bits, 4);
    if (!strcmp(p, "SignatureLength") && k && k->rsa) { v = k->rsa->bytes; return prop_out(c, &v, 4); }
    if (!strcmp(p, "KeyLengths")) { u32 s[3] = { 128, 256, 64 }; if (alg == A_RSA) s[0] = 512, s[1] = 8192; else if (alg == A_RC4) s[0] = 8, s[1] = 512, s[2] = 8; else if (alg != A_AES && !mac) return NTS_NOTSUP; return prop_out(c, s, 12); }
    if (!strcmp(p, "AuthTagLength") && alg == A_AES) { u32 s[3] = { 12, 16, 1 }; return prop_out(c, s, 12); }
    if (!strcmp(p, "PaddingSchemes") && alg == A_RSA) { v = 0xf; return prop_out(c, &v, 4); }
    if (!strcmp(p, "KeyDataBlob")) return NTS_NOTSUP;
    return NTS_NOTSUP;
}
F(BCryptSetProperty) {
    char p[64], v[64]; u64 h = arg(c, 0); if (!arg(c, 1) || !arg(c, 2)) return NTS_PARAM;
    w2a(P(u16, 1), -1, p, sizeof p); BAlg *a = balg_get(h); BKey *k = !a && h >= 0x10000 && *(u32 *)h == MG_KEY ? (BKey *)h : NULL; if (!a && !k) return NTS_HANDLE;
    if (!strcmp(p, "ChainingMode") && (a ? a->alg : k->alg) == A_AES) { w2a(P(u16, 2), (i64)wnlen(P(u16, 2), U32(3) / 2), v, sizeof v); int m = !strcmp(v, "ChainingModeCBC") ? M_CBC : !strcmp(v, "ChainingModeECB") ? M_ECB : !strcmp(v, "ChainingModeCFB") ? M_CFB : !strcmp(v, "ChainingModeGCM") ? M_GCM : -1; if (m < 0) return NTS_NOTSUP; if (a) { if (h < 0x10000) return NTS_HANDLE; a->mode = m; } else k->mode = m; return 0; }
    if (!strcmp(p, "MessageBlockLength") && k && (*P(u32, 2) == 1 || *P(u32, 2) == 16)) { k->seg = *P(u32, 2); return 0; }
    if (!strcmp(p, "IV") && k && U32(3) >= 16) { memcpy(k->iv, P(void, 2), 16); return 0; }
    return NTS_NOTSUP;
}
static BHash *bhash_get(u64 h) { return h >= 0x10000 && *(u32 *)h == MG_HASH ? (BHash *)h : NULL; }
#include "nt_multi_hash.h"
F(BCryptCreateHash) {
    BAlg *a = balg_get(arg(c, 0)); if (!a) return NTS_HANDLE; if (!hash_size(a->alg)) return NTS_NOTSUP; if (!arg(c, 1) || (arg(c, 2) && U32(3) < 1)) return NTS_PARAM;
    BHash *h = calloc(1, sizeof *h); if (!h) return NTS_NOMEM; // không dùng vùng nhớ chương trình cấp: nó được phép giải phóng ngay sau BCryptDestroyHash
    h->magic = MG_HASH; h->reuse = ((a->flags | U32(6)) & 0x20) != 0; mac_begin(&h->now, a->alg, a->mac, P(u8, 4), arg(c, 4) ? U32(5) : 0); h->first = h->now; *P(u64, 1) = (u64)h; return 0;
}
F(BCryptHashData) { BHash *h = bhash_get(arg(c, 0)); if (!h) return NTS_HANDLE; if (h->done) return NTS_HANDLE; if (U32(2)) hash_add(&h->now.in, P(void, 1), U32(2)); return 0; }
F(BCryptFinishHash) { BHash *h = bhash_get(arg(c, 0)); if (!h || h->done) return NTS_HANDLE; if (U32(2) != hash_size(h->now.in.alg) || !arg(c, 1)) return NTS_PARAM; mac_end(&h->now, P(u8, 1)); if (h->reuse) h->now = h->first; else h->done = true; return 0; }
F(BCryptDuplicateHash) { BHash *h = bhash_get(arg(c, 0)), *n; if (!h) return NTS_HANDLE; size_t bytes=(h->count?h->count:1)*sizeof *h; if (!(n = malloc(bytes))) return NTS_NOMEM; memcpy(n,h,bytes); *P(u64, 1) = (u64)n; return 0; }
F(BCryptDestroyHash) { BHash *h = bhash_get(arg(c, 0)); if (!h) return NTS_HANDLE; memset(h, 0, (h->count?h->count:1)*sizeof *h); free(h); return 0; }
F(BCryptHash) { BAlg *a = balg_get(arg(c, 0)); Mac m; if (!a || !hash_size(a->alg)) return NTS_HANDLE; if (U32(6) != hash_size(a->alg)) return NTS_PARAM; mac_begin(&m, a->alg, a->mac, P(u8, 1), arg(c, 1) ? U32(2) : 0); hash_add(&m.in, P(void, 3), U32(4)); mac_end(&m, P(u8, 5)); return 0; }
static void pbkdf2(int alg, const u8 *pw, u64 pn, const u8 *salt, u64 sn, u64 iter, u8 *out, u32 n) {
    Mac base, m; u8 u[64], t[64], ct[4]; u32 hs = hash_size(alg); mac_begin(&base, alg, true, pw, pn);
    for (u32 b = 1, at = 0; at < n; b++, at += hs) { m = base; put_be32(ct, b); hash_add(&m.in, salt, sn); hash_add(&m.in, ct, 4); mac_end(&m, u); memcpy(t, u, hs); for (u64 i = 1; i < iter; i++) { m = base; hash_add(&m.in, u, hs); mac_end(&m, u); for (u32 j = 0; j < hs; j++) t[j] ^= u[j]; } memcpy(out + at, t, n - at < hs ? n - at : hs); }
}
F(BCryptDeriveKeyPBKDF2) { BAlg *a = balg_get(arg(c, 0)); if (!a) return NTS_HANDLE; if (!hash_size(a->alg) || !a->mac || !arg(c, 5) || !U32(7)) return NTS_PARAM; pbkdf2(a->alg, P(u8, 1), U32(2), P(u8, 3), U32(4), arg(c, 5), P(u8, 6), U32(7)); return 0; }

static BKey *bkey_get(u64 h) { return h >= 0x10000 && *(u32 *)h == MG_KEY ? (BKey *)h : NULL; }
static BKey *sym_key(int alg, int mode, const u8 *s, u32 n) { BKey *k = calloc(1, sizeof *k); if (!k) return NULL; k->magic = MG_KEY; k->alg = alg; k->mode = mode; k->seg = 1; k->secret_n = n; if (n > sizeof k->secret || !n || (alg == A_AES && !aes_key(&k->aes, s, n))) { free(k); return NULL; } memcpy(k->secret, s, n); if (alg == A_RC4) rc4_key(&k->rc4, s, n); return k; }
static void bkey_free(BKey *k) { if (k->rsa) { memset(k->rsa, 0, sizeof *k->rsa); free(k->rsa); } memset(k, 0, sizeof *k); free(k); }
F(BCryptGenerateSymmetricKey) {
    BAlg *a = balg_get(arg(c, 0)); BKey *k; u32 n = U32(5); if (!a) return NTS_HANDLE; if (!arg(c, 1) || !arg(c, 4)) return NTS_PARAM;
    if (a->alg == A_PBKDF2) { if (!(k = calloc(1, sizeof *k))) return NTS_NOMEM; k->magic = MG_KEY; k->alg = A_PBKDF2; if (n > 64) { bkey_free(k); return NTS_NOTSUP; } memcpy(k->secret, P(void, 4), n); k->secret_n = n; *P(u64, 1) = (u64)k; return 0; }
    if (a->alg != A_AES && a->alg != A_RC4) return NTS_NOTSUP;
    if (a->alg == A_AES) n = n >= 32 ? 32 : n >= 24 ? 24 : n; // Windows cắt bớt phần thừa
    k = sym_key(a->alg, a->mode, P(u8, 4), n); if (!k) return NTS_PARAM;
    *P(u64, 1) = (u64)k; return 0;
}
F(BCryptKeyDerivation) { // (khóa, danh sách tham số, out, cỡ, *kết quả, cờ): chỉ PBKDF2
    BKey *k = bkey_get(arg(c, 0)); struct { u32 ver, n; struct { u32 size, type; u8 *p; } *b; } *d = P(void, 1); int alg = H_SHA1; u64 iter = 10000; const u8 *salt = NULL; u32 sn = 0;
    if (!k) return NTS_HANDLE;
    if (k->alg != A_PBKDF2 || !d) return NTS_NOTSUP;
    for (u32 i = 0; i < d->n; i++) { if (d->b[i].type == 0) alg = alg_by_name((u16 *)(void *)d->b[i].p); else if (d->b[i].type == 0xF) { salt = d->b[i].p; sn = d->b[i].size; } else if (d->b[i].type == 0x10) memcpy(&iter, d->b[i].p, d->b[i].size < 8 ? d->b[i].size : 8); }
    if (!hash_size(alg) || !iter) return NTS_PARAM;
    pbkdf2(alg, k->secret, k->secret_n, salt, sn, iter, P(u8, 2), U32(3)); if (P(u32, 4)) *P(u32, 4) = U32(3); return 0;
}
F(BCryptDuplicateKey) { BKey *k = bkey_get(arg(c, 0)), *n; if (!k) return NTS_HANDLE; if (!(n = malloc(sizeof *n))) return NTS_NOMEM; *n = *k; if (k->rsa) { n->rsa = malloc(sizeof *n->rsa); if (n->rsa) *n->rsa = *k->rsa; } *P(u64, 1) = (u64)n; return 0; }
F(BCryptDestroyKey) { BKey *k = bkey_get(arg(c, 0)); if (!k) return NTS_HANDLE; bkey_free(k); return 0; }
static u32 rsa_import(const u8 *b, u32 n, BKey **out) { // BCRYPT_RSAKEY_BLOB: magic, số bit, cỡ e, n, p, q rồi e, n, p, q, dp, dq, qinv, d
    u32 h[6]; if (n < 24) return NTS_PARAM; memcpy(h, b, 24); u32 full = h[0] == 0x33415352, priv = h[0] == 0x32415352 || full; if (h[0] != 0x31415352 && !priv) return NTS_PARAM;
    u64 need = 24ull + h[2] + h[3] + (priv ? (u64)h[4] + h[5] : 0) + (full ? 2ull * h[4] + h[5] + h[3] : 0); if (h[2] > 1024 || h[3] > 1024 || h[4] > 1024 || h[5] > 1024 || need > n) return NTS_PARAM;
    const u8 *e = b + 24, *m = e + h[2], *p = m + h[3], *q = p + h[4]; Rsa *r = rsa_new(m, h[3], e, h[2], false); if (!r) return NTS_PARAM;
    if (full) { r->priv = big_from(&r->d, q + h[5] + 2ull * h[4] + h[5], h[3], false); } else if (priv && !rsa_from_primes(r, p, q, h[4], h[5])) { free(r); return NTS_PARAM; }
    BKey *k = calloc(1, sizeof *k); if (!k) { free(r); return NTS_NOMEM; } k->magic = MG_KEY; k->alg = A_RSA; k->rsa = r; *out = k; return 0;
}
F(BCryptImportKeyPair) { char t[40]; BAlg *a = balg_get(arg(c, 0)); BKey *k; if (!a) return NTS_HANDLE; if (!arg(c, 2) || !arg(c, 3) || !arg(c, 4)) return NTS_PARAM; w2a(P(u16, 2), -1, t, sizeof t); if (a->alg != A_RSA || (strcmp(t, "RSAPUBLICBLOB") && strcmp(t, "RSAPRIVATEBLOB") && strcmp(t, "RSAFULLPRIVATEBLOB") && strcmp(t, "PUBLICBLOB"))) return NTS_NOTSUP; u32 e = rsa_import(P(u8, 4), U32(5), &k); if (!e) *P(u64, 3) = (u64)k; return e; }
F(BCryptImportKey) { char t[40]; BAlg *a = balg_get(arg(c, 0)); const u8 *b = P(u8, 6); u32 h[3]; if (!a) return NTS_HANDLE; if (!arg(c, 2) || !b || U32(7) < 12) return NTS_PARAM; w2a(P(u16, 2), -1, t, sizeof t); memcpy(h, b, 12); if (strcmp(t, "KeyDataBlob")) return NTS_NOTSUP; if (h[0] != 0x4d42444b || h[2] > U32(7) - 12) return NTS_PARAM; BKey *k = sym_key(a->alg, a->mode, b + 12, h[2]); if (!k) return NTS_PARAM; *P(u64, 3) = (u64)k; return 0; }
F(BCryptExportKey) {
    BKey *k = bkey_get(arg(c, 0)); char t[40]; u8 b[3000]; u32 n = 0; if (!k) return NTS_HANDLE; if (!arg(c, 2) || !P(u32, 5)) return NTS_PARAM; w2a(P(u16, 2), -1, t, sizeof t);
    if (!strcmp(t, "KeyDataBlob") && !k->rsa) { u32 h[3] = { 0x4d42444b, 1, k->secret_n }; memcpy(b, h, 12); memcpy(b + 12, k->secret, k->secret_n); n = 12 + k->secret_n; }
    else if ((!strcmp(t, "RSAPUBLICBLOB") || !strcmp(t, "PUBLICBLOB")) && k->rsa) { u32 en = (u32)k->rsa->e.n * 4; while (en > 1 && !(k->rsa->e.v[(en - 1) / 4] >> ((en - 1) % 4 * 8) & 255)) en--; u32 h[6] = { 0x31415352, (u32)rsa_bits(k->rsa), en, k->rsa->bytes, 0, 0 }; memcpy(b, h, 24); big_to(&k->rsa->e, b + 24, en, false); big_to(&k->rsa->n, b + 24 + en, k->rsa->bytes, false); n = 24 + en + k->rsa->bytes; }
    else return NTS_NOTSUP;
    *P(u32, 5) = n; if (!arg(c, 3)) return 0; if (U32(4) < n) return NTS_SMALL; memcpy(P(void, 3), b, n); return 0;
}
F(BCryptGenerateKeyPair) { return NTS_NOTSUP; }
F(BCryptFinalizeKeyPair) { return NTS_NOTSUP; }
F(BCryptSecretAgreement) { return NTS_NOTSUP; }
F(BCryptDestroySecret) { return NTS_HANDLE; }
F(BCryptDeriveKey) { return NTS_NOTSUP; }
F(BCryptDeriveKeyCapi) { BHash *h = bhash_get(arg(c, 0)); u8 d[64], b[128]; if (!h) return NTS_HANDLE; u32 hs = hash_size(h->now.in.alg), n = U32(3); if (n > 2 * hs) return NTS_PARAM; Mac m = h->now; mac_end(&m, d); if (n <= hs) memcpy(P(void, 2), d, n); else for (int r = 0; r < 2; r++) { memset(b, r ? 0x5c : 0x36, 64); for (u32 i = 0; i < hs; i++) b[i] ^= d[i]; u8 o[64]; hash_once(h->now.in.alg, b, 64, o); u32 at = r ? hs : 0; if (at < n) memcpy(P(u8, 2) + at, o, n - at < hs ? n - at : hs); } return 0; }
typedef struct { u32 size, ver; u8 *nonce; u32 nonce_n, p0; u8 *aad; u32 aad_n, p1; u8 *tag; u32 tag_n, p2; u8 *mac; u32 mac_n, aad_total; u64 data_total; u32 flags, p3; } AuthInfo;
static u64 crypt_rw(Cpu *c, bool dec) { // (khóa, vào, n, pad, iv, ivn, ra, cỡ, *kết quả, cờ)
    BKey *k = bkey_get(arg(c, 0)); const u8 *in = P(u8, 1); u32 n = U32(2), fl = U32(9), cap = U32(7), *res = P(u32, 8), pad = 0; u8 *out = P(u8, 6), last[16], iv[16] = { 0 };
    if (!k) return NTS_HANDLE;
    if (!res) return NTS_PARAM;
    if (k->rsa) {
        u8 em[1024]; u32 kb = k->rsa->bytes; struct { const u16 *alg; const u8 *label; u32 n; } *o = P(void, 3); int h = fl & 4 && o ? alg_by_name(o->alg) : 0; if (fl & 4 && !hash_size(h)) return NTS_PARAM;
        if (!dec) { *res = kb; if (!out) return 0; if (cap < kb) return NTS_SMALL; if (fl & 1) { if (n != kb) return NTS_PARAM; memcpy(em, in, n); } else if (!rsa_pad(k->rsa, em, in, n, h, h ? o->label : NULL, h ? o->n : 0)) return NTS_PARAM; return rsa_run(k->rsa, em, out, false) ? 0 : NTS_PARAM; }
        if (!out) { *res = kb; return 0; }
        if (n != kb || !k->rsa->priv || !rsa_run(k->rsa, in, em, true)) return NTS_PARAM;
        i64 at = fl & 1 ? 0 : rsa_unpad(k->rsa, em, h, h ? o->label : NULL, h ? o->n : 0); if (at < 0) return 0xC0000001u; *res = kb - (u32)at; if (cap < *res) return NTS_SMALL; memcpy(out, em + at, *res); return 0;
    }
    if (k->alg == A_RC4) { *res = n; if (!out) return 0; if (cap < n) return NTS_SMALL; rc4_run(&k->rc4, in, out, n); return 0; }
    if (k->alg != A_AES) return NTS_NOTSUP;
    if (k->mode == M_GCM) {
        AuthInfo *a = P(AuthInfo, 3); u8 tag[16]; if (!a || a->ver != 1 || a->size != sizeof(AuthInfo)) return NTS_PARAM;
        *res = n; if (!out && n) return 0; if (cap < n) return NTS_SMALL; if (a->flags & 1) return NTS_NOTSUP; if (!a->nonce || !a->nonce_n || !a->tag || a->tag_n < 12 || a->tag_n > 16) return NTS_PARAM;
        gcm_run(&k->aes, a->nonce, a->nonce_n, a->aad, a->aad ? a->aad_n : 0, in, out, n, tag, dec);
        if (!dec) memcpy(a->tag, tag, a->tag_n); else { u8 d = 0; for (u32 i = 0; i < a->tag_n; i++) d |= tag[i] ^ a->tag[i]; if (d) { if (n) memset(out, 0, n); return NTS_TAG; } }
        return 0;
    }
    if (arg(c, 4)) { if (U32(5) != 16) return NTS_PARAM; memcpy(iv, P(void, 4), 16); }
    if (fl & 1 && !dec) pad = 16 - n % 16; else if (n % 16 && !(k->mode == M_CFB && k->seg == 1)) return NTS_BUFSIZE;
    *res = n + pad; if (!out) return 0;
    if (!dec) {
        if (cap < n + pad) return NTS_SMALL;
        u32 whole = pad ? n & ~15u : n; if (pad) { memset(last, (int)pad, 16); if (n - whole) memcpy(last, in + whole, n - whole); }
        aes_blocks(&k->aes, k->mode, iv, in, out, whole, false, k->seg); if (pad) aes_blocks(&k->aes, k->mode, iv, last, out + whole, 16, false, k->seg);
    } else {
        if (fl & 1) { // giải khối cuối trước để biết cỡ thật
            if (!n || n % 16) return NTS_BUFSIZE;
            u8 t[16]; memcpy(t, n >= 32 ? in + n - 32 : iv, 16); aes_blocks(&k->aes, k->mode, t, in + n - 16, last, 16, true, k->seg); u8 p = last[15]; if (!p || p > 16) return 0xC0000001u; for (int i = 16 - p; i < 16; i++) if (last[i] != p) return 0xC0000001u;
            *res = n - p; if (cap < n - p) return NTS_SMALL; aes_blocks(&k->aes, k->mode, iv, in, out, n - 16, true, k->seg); memcpy(out + n - 16, last, 16u - p);
        } else { if (cap < n) return NTS_SMALL; aes_blocks(&k->aes, k->mode, iv, in, out, n, true, k->seg); }
    }
    if (arg(c, 4)) memcpy(P(void, 4), iv, 16);
    return 0;
}
F(BCryptEncrypt) { return crypt_rw(c, false); }
F(BCryptDecrypt) { return crypt_rw(c, true); }
F(BCryptVerifySignature) { // (khóa, pad, băm, n, chữ ký, n, cờ)
    BKey *k = bkey_get(arg(c, 0)); u8 em[1024], w[1024]; struct { const u16 *alg; u32 salt; } *p = P(void, 1); if (!k || !k->rsa) return NTS_HANDLE; if (!p || U32(5) != k->rsa->bytes) return U32(5) != k->rsa->bytes && p ? NTS_BADSIG : NTS_PARAM;
    int h = alg_by_name(p->alg); if (p->alg && !hash_size(h)) return NTS_PARAM; if (!rsa_run(k->rsa, P(u8, 4), em, false)) return NTS_BADSIG;
    if (U32(6) & 8) return U32(3) == hash_size(h) && pss_verify(k->rsa, em, h, P(u8, 2), p->salt) ? 0 : NTS_BADSIG;
    return pkcs1_block(w, k->rsa->bytes, h, P(u8, 2), U32(3)) && !memcmp(em, w, k->rsa->bytes) ? 0 : NTS_BADSIG;
}
F(BCryptSignHash) { // (khóa, pad, băm, n, ra, cỡ, *kết quả, cờ)
    BKey *k = bkey_get(arg(c, 0)); u8 em[1024]; struct { const u16 *alg; u32 salt; } *p = P(void, 1); if (!k || !k->rsa) return NTS_HANDLE; if (!p || !P(u32, 6)) return NTS_PARAM; *P(u32, 6) = k->rsa->bytes; if (!arg(c, 4)) return 0;
    int h = alg_by_name(p->alg); if (U32(5) < k->rsa->bytes) return NTS_SMALL; if (!(U32(7) & 8 ? U32(3) == hash_size(h) && h && pss_make(k->rsa, em, h, P(u8, 2), p->salt) : pkcs1_block(em, k->rsa->bytes, h, P(u8, 2), U32(3)))) return NTS_PARAM; return rsa_run(k->rsa, em, P(u8, 4), true) ? 0 : NTS_NOTSUP;
}
F(BCryptGetFipsAlgorithmMode) { *P(u8, 0) = 0; return 0; }
F(BCryptFreeBuffer) { heap_free(&proc_heap, P(void, 0)); return 0; }
F(BCryptEnumAlgorithms) { // {tên, lớp, cờ}
    u32 want = U32(0), n = 0; if (!P(u32, 1) || !P(u64, 2)) return NTS_PARAM; size_t all = sizeof alg_names / sizeof *alg_names; u8 *b = heap_alloc(&proc_heap, 16 * all + 64 * all, true); u16 *t = (u16 *)(b + 16 * all);
    for (size_t i = 0; i < all; i++) { int a = alg_names[i].alg; u32 cls = hash_size(a) ? 2 : a == A_RNG ? 6 : a == A_RSA ? 3 : a == A_PBKDF2 ? 7 : 1; if (want && !(want >> (cls - 1) & 1)) continue; a2w(alg_names[i].name, -1, t, 32); *(u64 *)(b + 16 * n) = (u64)t; *(u32 *)(b + 16 * n + 8) = cls; t += 32; n++; }
    *P(u32, 1) = n; *P(u64, 2) = (u64)b; return 0;
}

// ======== CryptoAPI của advapi32 ========

enum { PROV = 0x43525950 };
#define NTE(x) (0x80090000u | (x))
typedef struct { u32 magic; int alg; u32 calg; Mac m; bool done, need_key; u8 val[64]; u8 key[64]; u32 key_n; } CHash;
static int calg_hash(u32 id) { return id == 0x8003 ? H_MD5 : id == 0x8004 ? H_SHA1 : id == 0x800c ? H_SHA256 : id == 0x800d ? H_SHA384 : id == 0x800e ? H_SHA512 : 0; }
static CHash *chash_get(Cpu *c, u64 h) { CHash *p = (CHash *)h; if (h < 0x10000 || p->magic != MG_CHASH) { set_err(c, NTE(2)); return NULL; } return p; } // NTE_BAD_HASH
static BKey *ckey_get(Cpu *c, u64 h) { BKey *k = bkey_get(h); if (!k) set_err(c, NTE(3)); return k; }
AW(CryptAcquireContext) { if (!P(u64, 0)) return fail(c, E_PARAM); if (U32(4) & 0x10) { *P(u64, 0) = 0; return 1; } *P(u64, 0) = PROV; return 1; } // 0x10: xóa kho khóa
F(CryptReleaseContext) { return arg(c, 0) == PROV ? 1 : fail(c, NTE(1)); }
F(CryptContextAddRef) { return 1; }
F(CryptGenRandom) { random_fill(P(void, 2), U32(1)); return 1; }
AW(CryptEnumProviders) { static const char *const names[] = { "Microsoft Base Cryptographic Provider v1.0", "Microsoft Enhanced RSA and AES Cryptographic Provider", "Microsoft Strong Cryptographic Provider" }; static const u32 type[] = { 1, 24, 1 }; u32 i = U32(0); if (i > 2) return fail(c, 259); if (P(u32, 3)) *P(u32, 3) = type[i]; u32 n = (u32)strlen(names[i]) + 1, need = w ? 2 * n : n, cap = *P(u32, 5); *P(u32, 5) = need; if (!arg(c, 4)) return 1; if (cap < need) return fail(c, 234); if (w) a2w(names[i], -1, P(u16, 4), n); else memcpy(P(void, 4), names[i], n); return 1; }
F(CryptGetProvParam) { u32 p = U32(1), *n = P(u32, 3), cap; if (!n) return fail(c, E_PARAM); cap = *n; if (p == 4) { static const char s[] = "Microsoft Enhanced RSA and AES Cryptographic Provider"; *n = sizeof s; if (!arg(c, 2)) return 1; if (cap < sizeof s) return fail(c, 234); memcpy(P(void, 2), s, sizeof s); return 1; } u32 v = p == 3 ? 2 : p == 5 ? 0x200 : p == 16 ? 24 : 0; if (!v) return fail(c, NTE(10)); *n = 4; if (!arg(c, 2)) return 1; if (cap < 4) return fail(c, 234); *P(u32, 2) = v; return 1; }
F(CryptSetProvParam) { return 1; }
F(CryptCreateHash) {
    u32 id = U32(1); int a = calg_hash(id); BKey *k = NULL; if (arg(c, 0) != PROV) return fail(c, NTE(1)); if (!a && id != 0x8009) return fail(c, NTE(8));
    if (id == 0x8009 && !(k = ckey_get(c, arg(c, 2)))) return 0;
    CHash *h = calloc(1, sizeof *h); h->magic = MG_CHASH; h->alg = a; h->calg = id; if (a) mac_begin(&h->m, a, false, NULL, 0); else { h->need_key = true; h->key_n = k->secret_n; memcpy(h->key, k->secret, k->secret_n); } *P(u64, 4) = (u64)h; return 1;
}
F(CryptHashData) { CHash *h = chash_get(c, arg(c, 0)); if (!h) return 0; if (h->done) return fail(c, NTE(12)); if (h->need_key && !h->alg) return fail(c, NTE(2)); if (U32(2)) hash_add(&h->m.in, P(void, 1), U32(2)); return 1; }
F(CryptHashSessionKey) { CHash *h = chash_get(c, arg(c, 0)); BKey *k = h ? ckey_get(c, arg(c, 1)) : NULL; if (!k) return 0; hash_add(&h->m.in, k->secret, k->secret_n); return 1; }
static void chash_finish(CHash *h) { if (!h->done) { mac_end(&h->m, h->val); h->done = true; } }
F(CryptGetHashParam) { CHash *h = chash_get(c, arg(c, 0)); u32 p = U32(1), *n = P(u32, 3), v; if (!h) return 0; if (!n) return fail(c, E_PARAM); u32 cap = *n, hs = hash_size(h->alg); const void *s = &v; u32 need = 4; if (p == 1) v = h->calg; else if (p == 4) v = hs; else if (p == 2) { need = hs; } else return fail(c, NTE(10)); *n = need; if (!arg(c, 2)) return 1; if (cap < need) return fail(c, 234); if (p == 2) { chash_finish(h); s = h->val; } memcpy(P(void, 2), s, need); return 1; }
F(CryptSetHashParam) { CHash *h = chash_get(c, arg(c, 0)); if (!h) return 0; if (U32(1) == 5) { h->alg = calg_hash(*P(u32, 2)); if (!h->alg) return fail(c, NTE(8)); mac_begin(&h->m, h->alg, true, h->key, h->key_n); return 1; } if (U32(1) == 2 && h->alg) { memcpy(h->val, P(void, 2), hash_size(h->alg)); h->done = true; return 1; } return fail(c, NTE(10)); }
F(CryptDuplicateHash) { CHash *h = chash_get(c, arg(c, 0)), *n; if (!h) return 0; n = malloc(sizeof *n); *n = *h; *P(u64, 3) = (u64)n; return 1; }
F(CryptDestroyHash) { CHash *h = chash_get(c, arg(c, 0)); if (!h) return 0; memset(h, 0, sizeof *h); free(h); return 1; }
static u32 calg_key(u32 id, u32 bits, int *alg) { switch (id) { case 0x660e: *alg = A_AES; return 16; case 0x660f: *alg = A_AES; return 24; case 0x6610: *alg = A_AES; return 32; case 0x6611: *alg = A_AES; return bits ? bits / 8 : 32; case 0x6801: *alg = A_RC4; return bits ? bits / 8 : 16; default: return 0; } }
static u64 ckey_new(Cpu *c, u32 id, const u8 *s, u32 n, u64 *out) { int a = 0; if (!calg_key(id, n * 8, &a)) return fail(c, NTE(8)); BKey *k = sym_key(a, M_CBC, s, n); if (!k) return fail(c, NTE(4)); k->calg = id; k->padding = 1; *out = (u64)k; return 1; }
F(CryptDeriveKey) { // (prov, thuật toán, băm, cờ, *khóa)
    CHash *h = chash_get(c, arg(c, 2)); int a = 0; u32 n = calg_key(U32(1), U32(3) >> 16, &a); u8 k[128], b[64]; if (!h) return 0; if (!n || n > 64) return fail(c, NTE(8)); chash_finish(h); u32 hs = hash_size(h->alg); memcpy(k, h->val, hs);
    if (n > hs || (a == A_AES && h->alg < H_SHA256)) for (int r = 0; r < 2; r++) { memset(b, r ? 0x5c : 0x36, 64); for (u32 i = 0; i < hs; i++) b[i] ^= h->val[i]; hash_once(h->alg, b, 64, k + (r ? hs : 0)); }
    return ckey_new(c, U32(1), k, n, P(u64, 4));
}
F(CryptGenKey) { int a = 0; u8 k[64]; u32 n = calg_key(U32(1), U32(2) >> 16, &a); if (!n || n > 64) return fail(c, NTE(8)); random_fill(k, n); return ckey_new(c, U32(1), k, n, P(u64, 3)); }
static u64 rsa_key(Cpu *c, Rsa *r, u64 *out) { if (!r) return fail(c, NTE(5)); BKey *k = calloc(1, sizeof *k); k->magic = MG_KEY; k->alg = A_RSA; k->rsa = r; k->calg = 0xa400; *out = (u64)k; return 1; }
F(CryptImportKey) { // (prov, blob, n, khóa, cờ, *ra)
    const u8 *b = P(u8, 1); u32 n = U32(2), id, v[3]; if (n < 12 || b[1] != 2) return fail(c, NTE(5)); memcpy(&id, b + 4, 4);
    if (b[0] == 8) { memcpy(v, b + 8, 4); if (v[0] > n - 12 || v[0] > 64) return fail(c, NTE(5)); if (id == 0x6602) { BKey *k = calloc(1, sizeof *k); k->magic = MG_KEY; k->calg = id; k->secret_n = v[0]; memcpy(k->secret, b + 12, v[0]); *P(u64, 5) = (u64)k; return 1; } return ckey_new(c, id, b + 12, v[0], P(u64, 5)); } // RC2 chỉ để đưa khóa cho HMAC
    if (n < 20) return fail(c, NTE(5));
    memcpy(v, b + 8, 12); u32 k = v[1] / 8;
    if (b[0] == 6 && v[0] == 0x31415352 && k <= 1024 && k <= n - 20) return rsa_key(c, rsa_new(b + 20, k, b + 16, 4, true), P(u64, 5));
    if (b[0] == 7 && v[0] == 0x32415352 && k <= 1024 && 20 + (u64)k * 9 / 2 <= n) { Rsa *r = rsa_new(b + 20, k, b + 16, 4, true); if (r) r->priv = big_from(&r->d, b + 20 + k + k / 2 * 5, k, true); return rsa_key(c, r, P(u64, 5)); }
    return fail(c, NTE(5));
}
F(CryptExportKey) { BKey *k = ckey_get(c, arg(c, 0)); u32 *n = P(u32, 5), cap, need; u8 *o = P(u8, 4); if (!k) return 0; cap = *n; if (U32(2) == 8 && !k->rsa) { need = 12 + k->secret_n; *n = need; if (!o) return 1; if (cap < need) return fail(c, 234); o[0] = 8; o[1] = 2; o[2] = o[3] = 0; memcpy(o + 4, &k->calg, 4); memcpy(o + 8, &k->secret_n, 4); memcpy(o + 12, k->secret, k->secret_n); return 1; } if (U32(2) == 6 && k->rsa) { need = 20 + k->rsa->bytes; *n = need; if (!o) return 1; if (cap < need) return fail(c, 234); u32 h[5] = { 0x206, k->calg, 0x31415352, k->rsa->bytes * 8, k->rsa->e.v[0] }; memcpy(o, h, 20); big_to(&k->rsa->n, o + 20, k->rsa->bytes, true); return 1; } return fail(c, NTE(10)); }
F(CryptDuplicateKey) { BKey *k = ckey_get(c, arg(c, 0)), *d; if (!k) return 0; d = malloc(sizeof *d); *d = *k; if (k->rsa) { d->rsa = malloc(sizeof *d->rsa); *d->rsa = *k->rsa; } *P(u64, 3) = (u64)d; return 1; }
F(CryptDestroyKey) { BKey *k = ckey_get(c, arg(c, 0)); if (!k) return 0; bkey_free(k); return 1; }
F(CryptSetKeyParam) { BKey *k = ckey_get(c, arg(c, 0)); u32 v; if (!k) return 0; if (U32(1) == 1) { if (P(void, 2)) memcpy(k->iv, P(void, 2), 16); else memset(k->iv, 0, 16); return 1; } if (!P(u32, 2)) return fail(c, E_PARAM); v = *P(u32, 2); if (U32(1) == 4 && k->alg == A_AES) { if (v == 1) k->mode = M_CBC; else if (v == 2) k->mode = M_ECB; else if (v == 4) k->mode = M_CFB; else return fail(c, NTE(10)); return 1; } if (U32(1) == 3) { k->padding = v == 1; return v == 1 ? 1 : fail(c, NTE(10)); } if (U32(1) == 5) return 1; return fail(c, NTE(10)); }
F(CryptGetKeyParam) { BKey *k = ckey_get(c, arg(c, 0)); u32 p = U32(1), *n = P(u32, 3), v; if (!k) return 0; if (!n) return fail(c, E_PARAM); u32 cap = *n; if (p == 1) { *n = 16; if (!arg(c, 2)) return 1; if (cap < 16) return fail(c, 234); memcpy(P(void, 2), k->iv, 16); return 1; } if (p == 7) v = k->calg; else if (p == 8) v = k->rsa ? k->rsa->bytes * 8 : k->alg == A_AES ? 128 : 0; else if (p == 9) v = k->rsa ? k->rsa->bytes * 8 : k->secret_n * 8; else if (p == 4) v = k->mode == M_CBC ? 1 : k->mode == M_ECB ? 2 : 4; else if (p == 3) v = 1; else if (p == 6) v = 0xffff; else return fail(c, NTE(10)); *n = 4; if (!arg(c, 2)) return 1; if (cap < 4) return fail(c, 234); *P(u32, 2) = v; return 1; }
static void rev(u8 *p, u32 n) { for (u32 i = 0; i < n / 2; i++) { u8 t = p[i]; p[i] = p[n - 1 - i]; p[n - 1 - i] = t; } }
F(CryptEncrypt) { // (khóa, băm, hết, cờ, dữ liệu, *n, cỡ)
    BKey *k = ckey_get(c, arg(c, 0)); u8 *d = P(u8, 4); u32 *pn = P(u32, 5), n, cap = U32(6); bool last = U32(2); if (!k) return 0; if (!pn) return fail(c, E_PARAM); n = *pn;
    if (k->rsa) { u8 em[1024]; *pn = k->rsa->bytes; if (!d) return 1; if (cap < k->rsa->bytes) return fail(c, 234); if (!rsa_pad(k->rsa, em, d, n, U32(3) & 0x40 ? H_SHA1 : 0, NULL, 0)) return fail(c, NTE(4)); if (!rsa_run(k->rsa, em, d, false)) return fail(c, NTE(3)); rev(d, k->rsa->bytes); return 1; }
    if (arg(c, 1) && d) { CHash *h = chash_get(c, arg(c, 1)); if (!h) return 0; hash_add(&h->m.in, d, n); }
    if (k->alg == A_RC4) { if (d) { rc4_run(&k->rc4, d, d, n); if (last) rc4_key(&k->rc4, k->secret, k->secret_n); } return 1; }
    if (k->alg != A_AES) return fail(c, NTE(8));
    u32 pad = last ? 16 - n % 16 : 0; *pn = n + pad; if (!d) return 1; if (cap < n + pad) return fail(c, 234); if (!last && n % 16) return fail(c, NTE(4)); memset(d + n, (int)pad, pad);
    u8 iv[16]; memcpy(iv, k->iv, 16); aes_blocks(&k->aes, k->mode, iv, d, d, n + pad, false, 1); if (!last) memcpy(k->iv, iv, 16); return 1;
}
F(CryptDecrypt) { // (khóa, băm, hết, cờ, dữ liệu, *n)
    BKey *k = ckey_get(c, arg(c, 0)); u8 *d = P(u8, 4); u32 *pn = P(u32, 5), n; bool last = U32(2); if (!k) return 0; if (!pn || !d) return fail(c, E_PARAM); n = *pn;
    if (k->rsa) { u8 em[1024]; if (n != k->rsa->bytes || !k->rsa->priv) return fail(c, NTE(3)); rev(d, n); if (!rsa_run(k->rsa, d, em, true)) return fail(c, NTE(5)); i64 at = rsa_unpad(k->rsa, em, U32(3) & 0x40 ? H_SHA1 : 0, NULL, 0); if (at < 0) return fail(c, NTE(5)); *pn = n - (u32)at; memcpy(d, em + at, *pn); return 1; }
    if (k->alg == A_RC4) { rc4_run(&k->rc4, d, d, n); if (last) rc4_key(&k->rc4, k->secret, k->secret_n); }
    else if (k->alg == A_AES) { if (n % 16 || (last && !n)) return fail(c, NTE(5)); u8 iv[16]; memcpy(iv, k->iv, 16); aes_blocks(&k->aes, k->mode, iv, d, d, n, true, 1); if (!last) memcpy(k->iv, iv, 16); else { u8 p = d[n - 1]; if (!p || p > 16) return fail(c, NTE(5)); for (u32 i = n - p; i < n; i++) if (d[i] != p) return fail(c, NTE(5)); n -= p; } *pn = n; }
    else return fail(c, NTE(8));
    if (arg(c, 1)) { CHash *h = chash_get(c, arg(c, 1)); if (!h) return 0; hash_add(&h->m.in, d, n); } return 1;
}
AW(CryptVerifySignature) { (void)w; CHash *h = chash_get(c, arg(c, 0)); BKey *k = h ? ckey_get(c, arg(c, 3)) : NULL; u8 s[1024], em[1024], want[1024]; if (!k) return 0; if (!k->rsa || U32(2) != k->rsa->bytes) return fail(c, NTE(6)); memcpy(s, P(void, 1), U32(2)); rev(s, U32(2)); chash_finish(h); bool ok = rsa_run(k->rsa, s, em, false) && pkcs1_block(want, k->rsa->bytes, U32(5) & 1 ? 0 : h->alg, h->val, hash_size(h->alg)) && !memcmp(em, want, k->rsa->bytes); return ok ? 1 : fail(c, NTE(6)); }
AW(CryptSignHash) { (void)w; return fail(c, NTE(13)); } // kho khóa riêng trống: NTE_NO_KEY
F(CryptGetUserKey) { return fail(c, NTE(13)); }

// MD5 kiểu cũ: ngữ cảnh do chương trình giữ, 104 byte {số bit 2, trạng thái 4, đệm 64, kết quả 16}
F(MD5Init) { u8 *x = P(u8, 0); Hash h; hash_begin(&h, H_MD5); memset(x, 0, 104); memcpy(x + 8, h.h.w, 16); return 0; }
static void md5_load(Hash *h, const u8 *x) { u64 bits; hash_begin(h, H_MD5); memcpy(&bits, x, 8); h->len = bits / 8; memcpy(h->h.w, x + 8, 16); memcpy(h->buf, x + 24, 64); }
F(MD5Update) { u8 *x = P(u8, 0); Hash h; md5_load(&h, x); hash_add(&h, P(void, 1), U32(2)); u64 bits = h.len * 8; memcpy(x, &bits, 8); memcpy(x + 8, h.h.w, 16); memcpy(x + 24, h.buf, 64); return 0; }
F(MD5Final) { u8 *x = P(u8, 0); Hash h; md5_load(&h, x); hash_end(&h, x + 88); return 0; }

// ======== crypt32: base64 và khóa công khai ========

static size_t b64_put(const u8 *p, size_t n, char *o, int line, const char *eol) { // o NULL: chỉ đếm
    static const char t[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/"; size_t k = 0, e = strlen(eol); int col = 0;
    for (size_t i = 0; i < n; i += 3) { u32 v = (u32)p[i] << 16 | (i + 1 < n ? (u32)p[i + 1] << 8 : 0) | (i + 2 < n ? p[i + 2] : 0); if (line && col == line) { if (o) memcpy(o + k, eol, e); k += e; col = 0; } if (o) { o[k] = t[v >> 18]; o[k + 1] = t[v >> 12 & 63]; o[k + 2] = i + 1 < n ? t[v >> 6 & 63] : '='; o[k + 3] = i + 2 < n ? t[v & 63] : '='; } k += 4; col += 4; }
    if (line && col) { if (o) memcpy(o + k, eol, e); k += e; }
    return k;
}
AW(CryptBinaryToString) { // (dữ liệu, n, cờ, chữ, *cỡ)
    const u8 *p = P(u8, 0); u32 n = U32(1), fl = U32(2), kind = fl & 0xff, *pc = P(u32, 4); const char *eol = fl & 0x40000000 ? "" : fl & 0x80000000 ? "\n" : "\r\n"; char *s; size_t k = 0; if (!p || !pc) return fail(c, E_PARAM);
    static const char *const head[] = { "CERTIFICATE", NULL, NULL, "NEW CERTIFICATE REQUEST" };
    if (kind == 0 || kind == 1 || kind == 3 || kind == 9) { const char *t = kind == 1 ? NULL : kind == 9 ? "X509 CRL" : head[kind]; size_t b = b64_put(p, n, NULL, *eol ? 64 : 0, eol); s = malloc(b + 128); if (!s) return fail(c, 8); if (t) k += (size_t)sprintf(s, "-----BEGIN %s-----%s", t, eol); k += b64_put(p, n, s + k, *eol ? 64 : 0, eol); if (t) k += (size_t)sprintf(s + k, "-----END %s-----%s", t, eol); }
    else if (kind == 0xc || kind == 4) { s = malloc((size_t)n * 5 + 8); if (!s) return fail(c, 8); for (u32 i = 0; i < n; i++) { k += (size_t)sprintf(s + k, "%02x", p[i]); if (kind == 4 && i + 1 < n) k += (size_t)sprintf(s + k, "%s", i % 16 == 15 ? eol : " "); } k += (size_t)sprintf(s + k, "%s", eol); }
    else if (kind == 2) { u32 cap = *pc; *pc = n; if (!arg(c, 3)) return 1; if (cap < n) return fail(c, 234); memcpy(P(void, 3), p, n); return 1; }
    else return fail(c, E_PARAM);
    s[k] = 0; u32 cap = *pc; if (!arg(c, 3)) { *pc = (u32)k + 1; free(s); return 1; }
    if (cap < k + 1) { *pc = (u32)k + 1; free(s); return fail(c, 234); }
    if (w) a2w(s, -1, P(u16, 3), k + 1); else memcpy(P(void, 3), s, k + 1);
    *pc = (u32)k; free(s); return 1;
}
static i64 b64_get(const char *s, size_t n, u8 *o) { u32 v = 0, k = 0, pad = 0; i64 at = 0; for (size_t i = 0; i < n; i++) { char ch = s[i]; int d = ch >= 'A' && ch <= 'Z' ? ch - 'A' : ch >= 'a' && ch <= 'z' ? ch - 71 : ch >= '0' && ch <= '9' ? ch + 4 : ch == '+' ? 62 : ch == '/' ? 63 : -1; if (ch == '=') { pad++; continue; } if (ch == ' ' || ch == '\r' || ch == '\n' || ch == '\t') continue; if (d < 0 || pad) return -1; v = v << 6 | (u32)d; if (++k == 4) { if (o) { o[at] = (u8)(v >> 16); o[at + 1] = (u8)(v >> 8); o[at + 2] = (u8)v; } at += 3; k = 0; v = 0; } } if (k == 1 || (pad && k + pad != 4)) return -1; if (k == 2) { if (o) o[at] = (u8)(v >> 4); at++; } else if (k == 3) { if (o) { o[at] = (u8)(v >> 10); o[at + 1] = (u8)(v >> 2); } at += 2; } return at; }
AW(CryptStringToBinary) { // (chữ, n, cờ, ra, *cỡ, *bỏ, *cờ thật)
    if (!arg(c, 0) || !P(u32, 4)) return fail(c, E_PARAM);
    char *s = w ? w2a_dup(P(u16, 0), U32(1) ? (i64)wnlen(P(u16, 0), U32(1)) : -1) : U32(1) ? strndup(P(char, 0), U32(1)) : strdup(P(char, 0)); u32 kind = U32(2) & 0xff, cap = *P(u32, 4), real = kind; i64 n = -1; char *b = s, *e = s + strlen(s); size_t skip = 0;
    u8 *o = malloc(strlen(s) + 4); char *h = strstr(s, "-----BEGIN ");
    if ((kind == 0 || kind == 6 || kind == 7 || kind == 3 || kind == 9) && h && strstr(h + 11, "-----")) { skip = (size_t)(h - s); b = strstr(h + 11, "-----") + 5; char *f = strstr(b, "-----END"); if (f) { e = f; n = b64_get(b, (size_t)(e - b), o); real = 0; } }
    else if (kind == 1 || kind == 6 || kind == 7) { n = b64_get(b, (size_t)(e - b), o); real = 1; }
    else if (kind == 0xc || kind == 4 || kind == 8) { u32 hi = 0; int half = 0; n = 0; for (; *b; b++) { int d = *b >= '0' && *b <= '9' ? *b - '0' : (*b | 32) >= 'a' && (*b | 32) <= 'f' ? (*b | 32) - 87 : -1; if (d < 0) { if (strchr(" \r\n\t", *b)) continue; n = -1; break; } if (half) o[n++] = (u8)(hi << 4 | (u32)d); hi = (u32)d; half = !half; } if (half) n = -1; }
    else if (kind == 2) { n = (i64)strlen(s); memcpy(o, s, (size_t)n); }
    u64 r = 1; if (n < 0) r = fail(c, 13); else { *P(u32, 4) = (u32)n; if (arg(c, 3)) { if (cap < n) r = fail(c, 234); else memcpy(P(void, 3), o, (size_t)n); } if (P(u32, 5)) *P(u32, 5) = (u32)skip; if (P(u32, 6)) *P(u32, 6) = real; }
    free(o); free(s); return r;
}
static bool der_next(const u8 **p, const u8 *end, u8 *tag, const u8 **v, u32 *n) { // một phần tử DER
    const u8 *q = *p; if (end - q < 2) return false; *tag = *q++; u32 l = *q++; if (l & 0x80) { u32 k = l & 0x7f; if (!k || k > 3 || (u32)(end - q) < k) return false; l = 0; while (k--) l = l << 8 | *q++; } if ((u64)(end - q) < l) return false; *v = q; *n = l; *p = q + l; return true;
}
static Rsa *rsa_der(const u8 *p, u32 n) { u8 t; const u8 *v, *e = p + n, *a; u32 k, an; if (!der_next(&p, e, &t, &v, &k) || t != 0x30) return NULL; p = v; e = v + k; if (!der_next(&p, e, &t, &a, &an) || t != 2 || !der_next(&p, e, &t, &v, &k) || t != 2) return NULL; return rsa_new(a, an, v, k, false); }
static Rsa *spki_rsa(Cpu *c, const u8 *info) { const char *oid = *(const char *const *)info; const u8 *key; u32 n; memcpy(&n, info + 24, 4); memcpy(&key, info + 32, 8); if (!oid || strcmp(oid, "1.2.840.113549.1.1.1")) { set_err(c, NTE(8)); return NULL; } Rsa *r = rsa_der(key, n); if (!r) set_err(c, 0x8009310bu); return r; } // CERT_PUBLIC_KEY_INFO
F(CryptImportPublicKeyInfo) { Rsa *r = spki_rsa(c, P(u8, 2)); return r ? rsa_key(c, r, P(u64, 3)) : 0; }
F(CryptImportPublicKeyInfoEx) { Rsa *r = spki_rsa(c, P(u8, 2)); return r ? rsa_key(c, r, P(u64, 6)) : 0; }
F(CryptImportPublicKeyInfoEx2) { Rsa *r = spki_rsa(c, P(u8, 1)); return r ? rsa_key(c, r, P(u64, 4)) : 0; }
static u64 decode_out(Cpu *c, const void *v, u32 n, u32 fl, u64 out, u32 *pn) { u32 cap; if (!pn) return fail(c, E_PARAM); cap = *pn; *pn = n; if (fl & 0x8000) { void *m = heap_alloc(&proc_heap, n, false); memcpy(m, v, n); *(u64 *)out = (u64)m; return 1; } if (!out) return 1; if (cap < n) return fail(c, 234); memcpy((void *)out, v, n); return 1; }
extern u64 crypt_decode_more(Cpu *, u64, const u8 *, u32, u32, u64, u32 *) __attribute__((weak)); // nt_them_mang2.c: các kiểu còn lại
static u64 decode_object(Cpu *c, u64 type, const u8 *p, u32 n, u32 fl, u64 out, u32 *pn) {
    u8 t; const u8 *v, *e = p + n; u32 k;
    if (type >= 0x10000) { const char *s = (const char *)type; if (!strcmp(s, "1.2.840.113549.1.1.1")) type = 19; else return crypt_decode_more ? crypt_decode_more(c, type, p, n, fl, out, pn) : fail(c, 2); }
    if (type == 19) { Rsa *r = rsa_der(p, n); u8 b[1044]; if (!r) return fail(c, 0x8009310bu); u32 h[5] = { 0x206, 0xa400, 0x31415352, r->bytes * 8, r->e.v[0] }, z = 20 + r->bytes; memcpy(b, h, 20); big_to(&r->n, b + 20, r->bytes, true); free(r); return decode_out(c, b, z, fl, out, pn); } // RSA_CSP_PUBLICKEYBLOB
    if (type == 8) { // X509_PUBLIC_KEY_INFO
        const u8 *al, *bs, *oid; u32 an, bn, on; if (!der_next(&p, e, &t, &v, &k) || t != 0x30) return fail(c, 0x8009310bu); p = v; e = v + k; if (!der_next(&p, e, &t, &al, &an) || t != 0x30 || !der_next(&p, e, &t, &bs, &bn) || t != 3 || !bn) return fail(c, 0x8009310bu);
        const u8 *q = al; if (!der_next(&q, al + an, &t, &oid, &on) || t != 6 || !on) return fail(c, 0x8009310bu);
        char name[256]; size_t s = (size_t)sprintf(name, "%u.%u", oid[0] / 40, oid[0] % 40); u32 acc = 0; for (u32 i = 1; i < on && s < 200; i++) { acc = acc << 7 | (oid[i] & 127); if (!(oid[i] & 128)) { s += (size_t)sprintf(name + s, ".%u", acc); acc = 0; } }
        u32 rest = (u32)(al + an - q), need = 48 + (u32)s + 1 + rest + bn - 1, cap; if (!pn) return fail(c, E_PARAM); cap = *pn; *pn = need; u8 *o = (u8 *)out; if (fl & 0x8000) { o = heap_alloc(&proc_heap, need, false); *(u64 *)out = (u64)o; } else { if (!out) return 1; if (cap < need) return fail(c, 234); }
        u8 *d = o + 48; memset(o, 0, 48); *(u64 *)(o + 0) = (u64)d; memcpy(d, name, s + 1); d += s + 1; *(u32 *)(o + 8) = rest; *(u64 *)(o + 16) = (u64)d; memcpy(d, q, rest); d += rest; *(u32 *)(o + 24) = bn - 1; *(u64 *)(o + 32) = (u64)d; memcpy(d, bs + 1, bn - 1); *(u32 *)(o + 40) = bs[0]; return 1;
    }
    return crypt_decode_more ? crypt_decode_more(c, type, p, n, fl, out, pn) : fail(c, 2);
}
// Mã hoá DER
typedef struct { u8 *p; u32 n; bool bad; } Der;
static void der_raw(Der *d, const void *s, u32 n) { u8 *q = d->bad || n > 1u << 24 ? NULL : realloc(d->p, d->n + (size_t)n + 1); if (!q) { d->bad = true; return; } d->p = q; if (n) memcpy(q + d->n, s, n); d->n += n; }
static void der_tlv(Der *d, u8 tag, const void *s, u32 n) { u8 h[6] = { tag, (u8)n }; u32 k = 2; if (n > 127) { u32 z = n > 0xffffff ? 4 : n > 0xffff ? 3 : n > 0xff ? 2 : 1; h[1] = (u8)(0x80 | z); while (z--) h[k++] = (u8)(n >> 8 * z); } der_raw(d, h, k); der_raw(d, s, n); }
static void der_wrap(Der *d, u8 tag, Der *in) { d->bad |= in->bad; der_tlv(d, tag, in->p, in->n); free(in->p); *in = (Der){ 0 }; }
static void der_int(Der *d, u8 tag, const u8 *le, u32 n, bool unsign) { // số nguyên, byte thấp trước
    u8 *t = malloc(n + 2ull); if (!t) { d->bad = true; return; }
    while (n > 1 && ((!le[n - 1] && (unsign || !(le[n - 2] & 0x80))) || (!unsign && le[n - 1] == 0xff && le[n - 2] & 0x80))) n--;
    u32 k = 0; if (!n || (unsign && le[n - 1] & 0x80)) t[k++] = 0;
    for (u32 i = n; i--;) t[k++] = le[i];
    der_tlv(d, tag, t, k); free(t);
}
static void der_oid(Der *d, const char *s) {
    u8 b[128]; u32 n = 0; u64 v[2] = { 0 }; int part = 0; if (!s) { d->bad = true; return; }
    while (*s && n < 110) { char *e; u64 x = strtoull(s, &e, 10); if (e == s || (*e && *e != '.')) { d->bad = true; return; } s = *e ? e + 1 : e; if (part < 1) { v[part++] = x; continue; } if (part == 1) x += v[0] * 40, part++; u8 t[10]; int k = 0; do t[k++] = x & 127; while (x >>= 7); while (k--) b[n++] = (u8)(t[k] | (k ? 0x80 : 0)); }
    if (part < 2) d->bad = true; else der_tlv(d, 6, b, n);
}
typedef struct { u32 n; const u8 *p; } DerIn;
static void der_algid(Der *d, const u8 *a) { Der in = { 0 }; DerIn b; memcpy(&b, a + 8, 16); der_oid(&in, *(const char *const *)(const void *)a); if (b.n) der_raw(&in, b.p, b.n); else if (!in.bad && *a) der_tlv(&in, 5, NULL, 0); der_wrap(d, 0x30, &in); } // CRYPT_ALGORITHM_IDENTIFIER
static void der_bits(Der *d, const u8 *a) { DerIn b; memcpy(&b, a, 16); const u8 un = a[16] & 7; u8 *t = malloc(b.n + 1ull); if (!t) { d->bad = true; return; } t[0] = b.n ? un : 0; if (b.n) memcpy(t + 1, b.p, b.n), t[b.n] &= (u8)(0xff << un); der_tlv(d, 3, t, b.n + 1); free(t); } // CRYPT_BIT_BLOB
static bool der_name(Der *d, const u8 *a) { // CERT_NAME_INFO: các RDN, mỗi RDN là một tập thuộc tính {oid, kiểu, giá trị}
    static const u8 tag[13] = { 0, 0, 4, 0x12, 0x13, 0x14, 0x15, 0x16, 0x19, 0x1a, 0x1b, 0x1c, 0x1e }; Der all = { 0 }; u32 n; const u8 *r; memcpy(&n, a, 4); memcpy(&r, a + 8, 8);
    for (u32 i = 0; i < n; i++, r += 16) { Der set = { 0 }; u32 k; const u8 *q; memcpy(&k, r, 4); memcpy(&q, r + 8, 8);
        for (; k--; q += 32) { Der one = { 0 }; u32 ty; DerIn v; memcpy(&ty, q + 8, 4); memcpy(&v, q + 16, 16); ty &= 0xff; der_oid(&one, *(const char *const *)(const void *)q);
            if (ty == 13) { char *u = w2a_dup((const u16 *)(const void *)v.p, v.n ? (i64)(v.n / 2) : -1); if (u) der_tlv(&one, 0x0c, u, (u32)strlen(u)); else one.bad = true; free(u); } // UTF8String từ UTF-16
            else if (ty == 12) { const u16 *w = (const u16 *)(const void *)v.p; const u32 z = v.n ? v.n / 2 : (u32)wlen(w); u8 *t = malloc(z * 2ull + 1); if (t) { for (u32 j = 0; j < z; j++) t[j * 2] = (u8)(w[j] >> 8), t[j * 2 + 1] = (u8)w[j]; der_tlv(&one, 0x1e, t, z * 2); free(t); } else one.bad = true; }
            else if (ty == 1) der_raw(&one, v.p, v.n);                // đã mã hoá sẵn
            else if (ty < 13 && tag[ty]) der_tlv(&one, tag[ty], v.p, v.n || ty == 2 ? v.n : v.p ? (u32)strlen((const char *)v.p) : 0);
            else one.bad = true;
            der_wrap(&set, 0x30, &one); }
        der_wrap(&all, 0x31, &set); }
    der_wrap(d, 0x30, &all); return true;
}
static void der_time(Der *d, u8 tag, const u8 *ft) { u64 t; memcpy(&t, ft, 8); const time_t s = (time_t)(t / 10000000) - (time_t)11644473600; struct tm m; char b[40]; if (!gmtime_r(&s, &m)) { d->bad = true; return; } if (tag == 0) tag = m.tm_year >= 50 && m.tm_year < 150 ? 0x17 : 0x18; if (tag == 0x17 && (m.tm_year < 50 || m.tm_year >= 150)) { d->bad = true; return; } const size_t n = strftime(b, sizeof b, tag == 0x17 ? "%y%m%d%H%M%SZ" : "%Y%m%d%H%M%SZ", &m); der_tlv(d, tag, b, (u32)n); }
static u64 encode_object(Cpu *c, u64 type, const u8 *s, u32 fl, u64 out, u32 *pn) {
    Der d = { 0 }, in = { 0 }; DerIn b; if (!s || !pn) return fail(c, E_PARAM);
    if (type >= 0x10000) { const char *o = (const char *)type; if (!strcmp(o, "1.2.840.113549.1.1.1")) type = 19; else { log_api("CryptEncodeObject: chưa có kiểu %s", o); return fail(c, 2); } }
    if (wow_on && type != 19 && type != 27 && type != 29 && type != 17 && type != 30) return fail(c, 2); // struct 32 bit có con trỏ chưa được đổi
    switch (type) {
        case 19: { u32 h[5]; memcpy(h, s, 20); if (h[2] != 0x31415352 || h[3] > 16384) return fail(c, E_PARAM); der_int(&in, 2, s + 20, h[3] / 8, true); der_int(&in, 2, s + 16, 4, true); der_wrap(&d, 0x30, &in); break; } // RSA_CSP_PUBLICKEYBLOB
        case 8: der_algid(&in, s); der_bits(&in, s + 24); der_wrap(&d, 0x30, &in); break; // X509_PUBLIC_KEY_INFO
        case 7: der_name(&d, s); break;                               // X509_NAME
        case 74: der_algid(&d, s); break;                             // X509_ALGORITHM_IDENTIFIER
        case 25: memcpy(&b, s, 16); der_tlv(&d, 4, b.p, b.n); break;  // X509_OCTET_STRING
        case 26: der_bits(&d, s); break;                              // X509_BITS
        case 27: der_int(&d, 2, s, 4, false); break;                  // X509_INTEGER
        case 28: memcpy(&b, s, 16); der_int(&d, 2, b.p, b.n, false); break; // X509_MULTI_BYTE_INTEGER
        case 38: memcpy(&b, s, 16); der_int(&d, 2, b.p, b.n, true); break; // X509_MULTI_BYTE_UINT
        case 29: der_int(&d, 10, s, 4, false); break;                 // X509_ENUMERATED
        case 30: der_time(&d, 0, s); break;                  // X509_CHOICE_OF_TIME
        case 17: der_time(&d, 0x17, s); break;                        // PKCS_UTC_TIME
        case 73: der_oid(&d, *(const char *const *)(const void *)s); break; // X509_OBJECT_IDENTIFIER
        default: log_api("CryptEncodeObject: chưa có kiểu %d", (int)type); return fail(c, 2);
    }
    const u64 r = d.bad ? fail(c, 0x80093100u) : decode_out(c, d.p, d.n, fl, out, pn); free(d.p); return r; // CRYPT_E_ASN1_ERROR
}
F(CryptEncodeObject) { return encode_object(c, arg(c, 1), P(u8, 2), 0, arg(c, 3), P(u32, 4)); }
F(CryptEncodeObjectEx) { return encode_object(c, arg(c, 1), P(u8, 2), U32(3), arg(c, 5), P(u32, 6)); }
F(CryptDecodeObject) { return decode_object(c, arg(c, 1), P(u8, 2), U32(3), U32(4) & ~0x8000u, arg(c, 5), P(u32, 6)); }
F(CryptDecodeObjectEx) { return decode_object(c, arg(c, 1), P(u8, 2), U32(3), U32(4), arg(c, 6), P(u32, 7)); }

// ======== DPAPI: khóa riêng của ổ này, nằm trong hồ sơ người dùng ========

static const u8 *dpapi_key(void) {
    static u8 k[32]; static bool ok; static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER; pthread_mutex_lock(&mu);
    if (!ok) {
        char d[PMAX], f[PMAX + 40]; snprintf(d, sizeof d, "%s/Users/vigil/AppData/Roaming/Microsoft/Protect", root_dir()); mkdirs(d); snprintf(f, sizeof f, "%s/vigil.key", d);
        int fd = open(f, O_RDWR | O_CREAT | O_CLOEXEC, 0600);
        if (fd >= 0) { flock(fd, LOCK_EX); if (pread(fd, k, 32, 0) != 32) { random_fill(k, 32); if (pwrite(fd, k, 32, 0) != 32) log_api("không ghi được khóa DPAPI"); } close(fd); ok = true; } else random_fill(k, 32); // ổ chỉ đọc: khóa chỉ sống tới hết tiến trình
    }
    pthread_mutex_unlock(&mu); return k;
}
typedef struct { u32 n, pad; u8 *p; } CBlob;
F(CryptProtectData) { // (vào, mô tả, entropy, -, -, cờ, ra). Khối: nhãn, cỡ mô tả, nonce 12, tag 16, mô tả, dữ liệu
    CBlob *in = P(CBlob, 0), *ent = P(CBlob, 2), *out = P(CBlob, 6); u32 dn = arg(c, 1) ? (u32)(wlen(P(u16, 1)) + 1) * 2 : 0; if (!in || !out || (!in->p && in->n)) return fail(c, E_PARAM);
    u32 n = 36 + dn + in->n; u8 *b = heap_alloc(&proc_heap, n, true); Aes a; if (!b) return fail(c, 8); memcpy(b, "VGDP", 4); memcpy(b + 4, &dn, 4); random_fill(b + 8, 12); if (dn) memcpy(b + 36, P(void, 1), dn); if (in->n) memcpy(b + 36 + dn, in->p, in->n);
    aes_key(&a, dpapi_key(), 32); gcm_run(&a, b + 8, 12, ent ? ent->p : NULL, ent ? ent->n : 0, b + 36, b + 36, dn + in->n, b + 20, false); out->n = n; out->p = b; return 1;
}
F(CryptUnprotectData) {
    CBlob *in = P(CBlob, 0), *ent = P(CBlob, 2), *out = P(CBlob, 6); u32 dn, n; u8 tag[16]; Aes a; if (!in || !out) return fail(c, E_PARAM); if (in->n < 36 || memcmp(in->p, "VGDP", 4)) return fail(c, 13); memcpy(&dn, in->p + 4, 4); n = in->n - 36; if (dn > n) return fail(c, 13);
    u8 *b = heap_alloc(&proc_heap, n + 2, true); aes_key(&a, dpapi_key(), 32); gcm_run(&a, in->p + 8, 12, ent ? ent->p : NULL, ent ? ent->n : 0, in->p + 36, b, n, tag, true); if (memcmp(tag, in->p + 20, 16)) { heap_free(&proc_heap, b); return fail(c, 13); }
    if (P(u64, 1)) { u8 *d = heap_alloc(&proc_heap, dn + 2, true); memcpy(d, b, dn); *P(u64, 1) = (u64)d; }
    memmove(b, b + dn, n - dn); out->n = n - dn; out->p = b; return 1;
}
F(CryptProtectMemory) { u32 n = U32(1); if (n % 16) return fail(c, E_PARAM); Aes a; u8 iv[16] = { 0 }; aes_key(&a, dpapi_key(), 32); aes_blocks(&a, M_CBC, iv, P(u8, 0), P(u8, 0), n, false, 16); return 1; }
F(CryptUnprotectMemory) { u32 n = U32(1); if (n % 16) return fail(c, E_PARAM); Aes a; u8 iv[16] = { 0 }; aes_key(&a, dpapi_key(), 32); aes_blocks(&a, M_CBC, iv, P(u8, 0), P(u8, 0), n, true, 16); return 1; }

#define C3(n) R("crypt32", n)
#define CRYPT_TABLE \
    B(BCryptGenRandom) B(BCryptOpenAlgorithmProvider) B(BCryptCloseAlgorithmProvider) B(BCryptGetProperty) B(BCryptSetProperty) B(BCryptCreateHash) B(BCryptCreateMultiHash) B(BCryptProcessMultiOperations) B(BCryptHashData) B(BCryptFinishHash) B(BCryptDuplicateHash) B(BCryptDestroyHash) B(BCryptHash) \
    B(BCryptDeriveKeyPBKDF2) B(BCryptGenerateSymmetricKey) B(BCryptKeyDerivation) B(BCryptDuplicateKey) B(BCryptDestroyKey) B(BCryptImportKeyPair) B(BCryptImportKey) B(BCryptExportKey) B(BCryptGenerateKeyPair) B(BCryptFinalizeKeyPair) B(BCryptSecretAgreement) \
    B(BCryptDestroySecret) B(BCryptDeriveKey) B(BCryptDeriveKeyCapi) B(BCryptEncrypt) B(BCryptDecrypt) B(BCryptVerifySignature) B(BCryptSignHash) B(BCryptGetFipsAlgorithmMode) B(BCryptFreeBuffer) B(BCryptEnumAlgorithms) \
    V2(CryptAcquireContext) V(CryptReleaseContext) V(CryptContextAddRef) V(CryptGenRandom) V2(CryptEnumProviders) V(CryptGetProvParam) V(CryptSetProvParam) V(CryptCreateHash) V(CryptHashData) V(CryptHashSessionKey) V(CryptGetHashParam) V(CryptSetHashParam) \
    V(CryptDuplicateHash) V(CryptDestroyHash) V(CryptDeriveKey) V(CryptGenKey) V(CryptImportKey) V(CryptExportKey) V(CryptDuplicateKey) V(CryptDestroyKey) V(CryptSetKeyParam) V(CryptGetKeyParam) V(CryptEncrypt) V(CryptDecrypt) V2(CryptVerifySignature) V2(CryptSignHash) \
    V(CryptGetUserKey) V(MD5Init) V(MD5Update) V(MD5Final) N(MD5Init) N(MD5Update) N(MD5Final) C3(CryptBinaryToStringA) C3(CryptBinaryToStringW) C3(CryptStringToBinaryA) C3(CryptStringToBinaryW) C3(CryptImportPublicKeyInfo) C3(CryptImportPublicKeyInfoEx) C3(CryptImportPublicKeyInfoEx2) \
    C3(CryptEncodeObject) C3(CryptEncodeObjectEx) C3(CryptDecodeObject) C3(CryptDecodeObjectEx) C3(CryptProtectData) C3(CryptUnprotectData) C3(CryptProtectMemory) C3(CryptUnprotectMemory)
