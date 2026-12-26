// Mật mã cho TLS và chứng chỉ: băm, HMAC, AES-GCM, ChaCha20-Poly1305, X25519, đường cong NIST, RSA. Viết theo FIPS 180-4, 197, 186-5, SP 800-38D, RFC 7748, 8439, 8017.
// Băm, AES và số lớn cùng gốc với nt_core_crypt.h, nơi mọi thứ là static của nt_core.c.
#define _GNU_SOURCE
#include "nt_them_mang2.h"
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <pthread.h>
#include <unistd.h>
#if defined __x86_64__
#include <immintrin.h>
#elif defined __aarch64__
#include <arm_neon.h>
#include "arm_caps.h"
#endif

typedef MHash Hash;
enum { H_NONE, H_MD5, H_SHA1, H_SHA256, H_SHA384, H_SHA512 };
void m_random(void *p, size_t n) {
    static _Atomic int fd = -1; if (fd < 0) fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
    for (u8 *b = p; n;) { ssize_t r = read(fd, b, n); if (r > 0) { b += r; n -= (size_t)r; } else if (r == 0 || errno != EINTR) { fprintf(stderr, "không đọc được /dev/urandom\n"); abort(); } }
}
#define random_fill m_random
bool m_same(const void *a, const void *b, size_t n) { const u8 *x = a, *y = b; u8 d = 0; while (n--) d |= *x++ ^ *y++; return !d; }

// ======== băm ========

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
static void xor16(u8 *a, const u8 *b) { u64 x[2], y[2]; memcpy(x, a, 16); memcpy(y, b, 16); x[0] ^= y[0]; x[1] ^= y[1]; memcpy(a, x, 16); }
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

u32 mh_size(int a) { return hash_size(a); }
void mh_begin(MHash *s, int a) { hash_begin(s, a); }
void mh_add(MHash *s, const void *p, u64 n) { if (n) hash_add(s, p, n); }
void mh_end(MHash *s, u8 *out) { hash_end(s, out); }
void mh_once(int a, const void *p, u64 n, u8 *out) { hash_once(a, p, n, out); }
void mh_hmac(int alg, const u8 *key, u64 kn, const void *a, u64 an, const void *b, u64 bn, u8 *out) {
    Hash h; u8 k[128] = { 0 }; u32 bl = hash_block(alg);
    if (kn > bl) hash_once(alg, key, kn, k); else if (kn) memcpy(k, key, kn);
    for (u32 i = 0; i < bl; i++) k[i] ^= 0x36;
    hash_begin(&h, alg); hash_add(&h, k, bl); if (an) hash_add(&h, a, an); if (bn) hash_add(&h, b, bn); hash_end(&h, out);
    for (u32 i = 0; i < bl; i++) k[i] ^= 0x36 ^ 0x5c;
    hash_begin(&h, alg); hash_add(&h, k, bl); hash_add(&h, out, hash_size(alg)); hash_end(&h, out);
}

// ======== ChaCha20-Poly1305 ========
static void chacha_block(const u32 *in, u8 *out) {
    u32 x[16]; memcpy(x, in, 64);
#define QR(a, b, c, d) x[a] += x[b]; x[d] = rol(x[d] ^ x[a], 16); x[c] += x[d]; x[b] = rol(x[b] ^ x[c], 12); x[a] += x[b]; x[d] = rol(x[d] ^ x[a], 8); x[c] += x[d]; x[b] = rol(x[b] ^ x[c], 7);
    for (int i = 0; i < 10; i++) { QR(0, 4, 8, 12) QR(1, 5, 9, 13) QR(2, 6, 10, 14) QR(3, 7, 11, 15) QR(0, 5, 10, 15) QR(1, 6, 11, 12) QR(2, 7, 8, 13) QR(3, 4, 9, 14) }
#undef QR
    for (int i = 0; i < 16; i++) x[i] += in[i];
    memcpy(out, x, 64);
}
static void chacha_init(u32 *s, const u8 *key, const u8 *iv, u32 ctr) { s[0] = 0x61707865; s[1] = 0x3320646e; s[2] = 0x79622d32; s[3] = 0x6b206574; memcpy(s + 4, key, 32); s[12] = ctr; memcpy(s + 13, iv, 12); }
// Bốn khối một lượt bằng véc tơ của trình biên dịch: SSE2 và NEON đều có sẵn
typedef u32 V4 __attribute__((vector_size(16)));
static void chacha_run(const u8 *key, const u8 *iv, const u8 *in, u8 *out, size_t n) {
    u32 s[16]; chacha_init(s, key, iv, 1);
#define R(v, k) ((v) << (k) | (v) >> (32 - (k)))
    for (; n >= 256; n -= 256, in += 256, out += 256, s[12] += 4) {
        V4 b[16], x[16]; for (int i = 0; i < 16; i++) b[i] = (V4){ s[i], s[i], s[i], s[i] }; b[12] += (V4){ 0, 1, 2, 3 };
        memcpy(x, b, sizeof x);
#define QR(a, b, c, d) x[a] += x[b]; x[d] ^= x[a]; x[d] = R(x[d], 16); x[c] += x[d]; x[b] ^= x[c]; x[b] = R(x[b], 12); x[a] += x[b]; x[d] ^= x[a]; x[d] = R(x[d], 8); x[c] += x[d]; x[b] ^= x[c]; x[b] = R(x[b], 7);
        for (int i = 0; i < 10; i++) { QR(0, 4, 8, 12) QR(1, 5, 9, 13) QR(2, 6, 10, 14) QR(3, 7, 11, 15) QR(0, 5, 10, 15) QR(1, 6, 11, 12) QR(2, 7, 8, 13) QR(3, 4, 9, 14) }
#undef QR
        for (int i = 0; i < 16; i++) x[i] += b[i];
#ifdef __clang__ // clang (NDK của Android) không có __builtin_shuffle
#define MIX4(a, b, ...) __builtin_shufflevector(a, b, __VA_ARGS__)
#else
#define MIX4(a, b, ...) __builtin_shuffle(a, b, (V4){ __VA_ARGS__ })
#endif
        for (int i = 0; i < 16; i += 4) { // chuyển vị 4x4: mỗi khối 64 byte lấy một làn
            V4 a0 = MIX4(x[i], x[i + 1], 0, 4, 1, 5), a1 = MIX4(x[i], x[i + 1], 2, 6, 3, 7), a2 = MIX4(x[i + 2], x[i + 3], 0, 4, 1, 5), a3 = MIX4(x[i + 2], x[i + 3], 2, 6, 3, 7);
            V4 r[4] = { MIX4(a0, a2, 0, 1, 4, 5), MIX4(a0, a2, 2, 3, 6, 7), MIX4(a1, a3, 0, 1, 4, 5), MIX4(a1, a3, 2, 3, 6, 7) };
            for (int l = 0; l < 4; l++) { V4 d; memcpy(&d, in + l * 64 + i * 4, 16); d ^= r[l]; memcpy(out + l * 64 + i * 4, &d, 16); }
        }
    }
#undef R
    for (u8 ks[64]; n; s[12]++) { size_t m = n < 64 ? n : 64; chacha_block(s, ks); for (size_t i = 0; i < m; i++) out[i] = in[i] ^ ks[i]; in += m; out += m; n -= m; }
}
typedef struct { u64 r0, r1, h0, h1, h2, s0, s1; } Poly;
static u64 le64(const u8 *p) { u64 v; memcpy(&v, p, 8); return v; }
static void poly_init(Poly *p, const u8 *k) { p->r0 = le64(k) & 0x0ffffffc0fffffffull; p->r1 = le64(k + 8) & 0x0ffffffc0ffffffcull; p->s0 = le64(k + 16); p->s1 = le64(k + 24); p->h0 = p->h1 = p->h2 = 0; }
static void poly_block(Poly *p, const u8 *m, u64 hi) { // h = (h + m) * r mod 2^130 - 5
    typedef unsigned __int128 W;
    W t = (W)p->h0 + le64(m); u64 h0 = (u64)t; t = (W)p->h1 + le64(m + 8) + (u64)(t >> 64); u64 h1 = (u64)t, h2 = p->h2 + hi + (u64)(t >> 64), s1 = p->r1 + (p->r1 >> 2);
    W d0 = (W)h0 * p->r0 + (W)h1 * s1, d1 = (W)h0 * p->r1 + (W)h1 * p->r0 + (W)(h2 * s1); u64 d2 = h2 * p->r0;
    h0 = (u64)d0; d1 += (u64)(d0 >> 64); h1 = (u64)d1; d2 += (u64)(d1 >> 64);
    u64 c = (d2 >> 2) + (d2 & ~3ull); h2 = d2 & 3;
    t = (W)h0 + c; h0 = (u64)t; t = (W)h1 + (u64)(t >> 64); h1 = (u64)t; h2 += (u64)(t >> 64);
    p->h0 = h0; p->h1 = h1; p->h2 = h2;
}
static void poly_pad(Poly *p, const u8 *m, size_t n) { for (; n >= 16; m += 16, n -= 16) poly_block(p, m, 1); if (n) { u8 b[16] = { 0 }; memcpy(b, m, n); poly_block(p, b, 1); } }
static void poly_end(Poly *p, u8 *tag) {
    typedef unsigned __int128 W; u64 h0 = p->h0, h1 = p->h1, h2 = p->h2;
    W t = (W)h0 + 5; u64 g0 = (u64)t; t = (W)h1 + (u64)(t >> 64); u64 g1 = (u64)t, g2 = h2 + (u64)(t >> 64), m = -(g2 >> 2); // vượt p thì lấy h - p
    h0 = (h0 & ~m) | (g0 & m); h1 = (h1 & ~m) | (g1 & m);
    t = (W)h0 + p->s0; h0 = (u64)t; h1 += p->s1 + (u64)(t >> 64); memcpy(tag, &h0, 8); memcpy(tag + 8, &h1, 8);
}
static void poly_tag(const u8 *key, const u8 *iv, const u8 *aad, size_t an, const u8 *ct, size_t n, u8 *tag) {
    u32 s[16]; u8 k[64]; u64 l[2] = { an, n }; Poly p; chacha_init(s, key, iv, 0); chacha_block(s, k); poly_init(&p, k); poly_pad(&p, aad, an); poly_pad(&p, ct, n); poly_pad(&p, (u8 *)l, 16); poly_end(&p, tag);
}

// ======== AES-GCM bằng lệnh của CPU ========
#if defined __x86_64__
#define HW __attribute__((target("aes,pclmul,ssse3,sse4.1")))
bool aes_fast(void) { static int v = -1; if (v < 0) v = __builtin_cpu_supports("aes") && __builtin_cpu_supports("pclmul") && __builtin_cpu_supports("sse4.1"); return v; }
typedef __m128i B16;
HW static inline B16 hw_rev(B16 v) { return _mm_shuffle_epi8(v, _mm_set_epi8(0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15)); }
HW static inline B16 hw_xor(B16 a, B16 b) { return _mm_xor_si128(a, b); }
HW static inline B16 hw_load(const void *p) { return _mm_loadu_si128(p); }
HW static inline void hw_store(void *p, B16 v) { _mm_storeu_si128(p, v); }
HW static inline B16 hw_aes(const B16 *k, int n, B16 v) { v = _mm_xor_si128(v, k[0]); for (int i = 1; i < n; i++) v = _mm_aesenc_si128(v, k[i]); return _mm_aesenclast_si128(v, k[n]); }
HW static inline void hw_aes4(const B16 *k, int n, B16 *v) { for (int j = 0; j < 4; j++) v[j] = _mm_xor_si128(v[j], k[0]); for (int i = 1; i < n; i++) for (int j = 0; j < 4; j++) v[j] = _mm_aesenc_si128(v[j], k[i]); for (int j = 0; j < 4; j++) v[j] = _mm_aesenclast_si128(v[j], k[n]); }
HW static inline void hw_mul(B16 a, B16 b, u64 *r) { // nhân đa thức 128 x 128 thành 256 bit
    B16 lo = _mm_clmulepi64_si128(a, b, 0), hi = _mm_clmulepi64_si128(a, b, 0x11), mid = _mm_xor_si128(_mm_clmulepi64_si128(a, b, 1), _mm_clmulepi64_si128(a, b, 0x10)); u64 l[2], h[2], m[2];
    _mm_storeu_si128((B16 *)l, lo); _mm_storeu_si128((B16 *)h, hi); _mm_storeu_si128((B16 *)m, mid); r[0] = l[0]; r[1] = l[1] ^ m[0]; r[2] = h[0] ^ m[1]; r[3] = h[1];
}
#elif defined __aarch64__
#define HW __attribute__((target("+crypto")))
bool aes_fast(void) {
    static _Atomic int cached = -1;
    int v = cached;
    if (v < 0) {
        ArmCaps caps = host_caps();
        v = caps.aes && caps.pmull;
        cached = v;
    }
    return v;
}
typedef uint8x16_t B16;
HW static inline B16 hw_rev(B16 v) { v = vrev64q_u8(v); return vextq_u8(v, v, 8); }
HW static inline B16 hw_xor(B16 a, B16 b) { return veorq_u8(a, b); }
HW static inline B16 hw_load(const void *p) { return vld1q_u8(p); }
HW static inline void hw_store(void *p, B16 v) { vst1q_u8(p, v); }
HW static inline B16 hw_aes(const B16 *k, int n, B16 v) { for (int i = 0; i < n - 1; i++) v = vaesmcq_u8(vaeseq_u8(v, k[i])); return veorq_u8(vaeseq_u8(v, k[n - 1]), k[n]); }
HW static inline void hw_aes4(const B16 *k, int n, B16 *v) { for (int i = 0; i < n - 1; i++) for (int j = 0; j < 4; j++) v[j] = vaesmcq_u8(vaeseq_u8(v[j], k[i])); for (int j = 0; j < 4; j++) v[j] = veorq_u8(vaeseq_u8(v[j], k[n - 1]), k[n]); }
HW static inline void hw_mul(B16 a, B16 b, u64 *r) {
    u64 x[2], y[2]; vst1q_u8((u8 *)x, a); vst1q_u8((u8 *)y, b); u64 l[2], h[2], m[2], q[2];
    vst1q_u64(l, vreinterpretq_u64_p128(vmull_p64(x[0], y[0]))); vst1q_u64(h, vreinterpretq_u64_p128(vmull_p64(x[1], y[1]))); vst1q_u64(m, vreinterpretq_u64_p128(vmull_p64(x[0], y[1]))); vst1q_u64(q, vreinterpretq_u64_p128(vmull_p64(x[1], y[0])));
    r[0] = l[0]; r[1] = l[1] ^ m[0] ^ q[0]; r[2] = h[0] ^ m[1] ^ q[1]; r[3] = h[1];
}
#else
#define HW
bool aes_fast(void) { return false; }
#endif
#if defined __x86_64__ || defined __aarch64__
// Tích 256 bit của GHASH nằm theo bit đảo: dịch trái một bit rồi rút theo x^128 + x^7 + x^2 + x + 1
static inline void gf_reduce(const u64 *t, u64 *o) {
    u64 r0 = t[0] << 1, r1 = t[1] << 1 | t[0] >> 63, r2 = t[2] << 1 | t[1] >> 63, r3 = t[3] << 1 | t[2] >> 63;
    r1 ^= r0 << 63 ^ r0 << 62 ^ r0 << 57; r2 ^= r0 ^ r0 >> 1 ^ r0 >> 2 ^ r0 >> 7; r3 ^= r1 ^ r1 >> 1 ^ r1 >> 2 ^ r1 >> 7; r2 ^= r1 << 63 ^ r1 << 62 ^ r1 << 57;
    o[0] = r2; o[1] = r3;
}
HW static void gf_mul_hw(u64 *y, const u64 *h) { u64 t[4]; hw_mul(hw_load(y), hw_load(h), t); gf_reduce(t, y); }
HW static void gh_add_hw(const Aead *k, u64 *y, const u8 *p, size_t n) {
    const u64 (*pw)[2] = (const u64 (*)[2])k->hh; // h^1..h^4, phần cao ở ô 1
    for (; n >= 64; p += 64, n -= 64) { // gộp bốn khối rồi mới rút
        u64 s[4] = { 0 }, t[4], b[2];
        for (int i = 0; i < 4; i++) { hw_store(b, hw_rev(hw_load(p + 16 * i))); if (!i) b[0] ^= y[0], b[1] ^= y[1]; hw_mul(hw_load(b), hw_load(pw[3 - i]), t); for (int j = 0; j < 4; j++) s[j] ^= t[j]; }
        gf_reduce(s, y);
    }
    while (n) { u8 b[16] = { 0 }; u64 v[2]; size_t m = n < 16 ? n : 16; memcpy(b, p, m); hw_store(v, hw_rev(hw_load(b))); y[0] ^= v[0]; y[1] ^= v[1]; gf_mul_hw(y, pw[0]); p += m; n -= m; }
}
HW static void gcm_hw(const Aead *k, const u8 *iv, const u8 *aad, size_t an, const u8 *in, u8 *out, size_t n, u8 *tag, bool dec) {
    B16 rk[15] = { 0 }; for (int i = 0; i <= k->rounds; i++) rk[i] = hw_load(k->rk + 16 * i);
    u8 j[16], z[16]; u64 y[2] = { 0 }, l[2] = { (u64)n * 8, (u64)an * 8 }; memcpy(j, iv, 12); put_be32(j + 12, 1); hw_store(z, hw_aes(rk, k->rounds, hw_load(j)));
    gh_add_hw(k, y, aad, an); u32 ctr = 1;
    for (size_t at = 0; at < n;) { // từng mẻ 4 KB: mã và băm cùng nằm trong bộ đệm gần
        size_t m = n - at < 4096 ? n - at : 4096, i = 0; if (dec) gh_add_hw(k, y, in + at, m);
        const u8 *a = in + at; u8 *b = out + at;
        for (; i + 64 <= m; i += 64) { B16 v[4]; for (int q = 0; q < 4; q++) { put_be32(j + 12, ++ctr); v[q] = hw_load(j); } hw_aes4(rk, k->rounds, v); for (int q = 0; q < 4; q++) hw_store(b + i + 16 * q, hw_xor(v[q], hw_load(a + i + 16 * q))); }
        for (; i < m; i += 16) { u8 s[16]; put_be32(j + 12, ++ctr); hw_store(s, hw_aes(rk, k->rounds, hw_load(j))); for (size_t q = 0; q < 16 && i + q < m; q++) b[i + q] = a[i + q] ^ s[q]; }
        if (!dec) gh_add_hw(k, y, b, m);
        at += m;
    }
    y[0] ^= l[0]; y[1] ^= l[1]; gf_mul_hw(y, (const u64 *)k->hh); hw_store(tag, hw_xor(hw_rev(hw_load(y)), hw_load(z)));
}
static void hw_setup(Aead *k) { // lũy thừa của H, để ở chỗ của bảng 4 bit
    u64 h[2]; h[1] = be64(k->h); h[0] = be64(k->h + 8); u64 (*pw)[2] = (u64 (*)[2])k->hh; memcpy(pw[0], h, 16); for (int i = 1; i < 4; i++) { memcpy(pw[i], pw[i - 1], 16); gf_mul_hw(pw[i], h); }
}
#endif
void aead_key(Aead *k, int kind, const u8 *key) {
    memset(k, 0, sizeof *k); k->kind = kind; if (kind == AEAD_CHACHA) { memcpy(k->key, key, 32); return; }
    Aes a; aes_key(&a, key, kind == AEAD_AES256 ? 32 : 16); k->rounds = a.rounds; memcpy(k->rk, a.e, (size_t)(a.rounds + 1) * 16); memcpy(k->key, key, kind == AEAD_AES256 ? 32 : 16); aes_run(&a, k->h, k->h, false);
#if defined __x86_64__ || defined __aarch64__
    if (aes_fast()) hw_setup(k);
#endif
}
static void aead_do(const Aead *k, const u8 *iv, const u8 *aad, size_t an, const u8 *in, u8 *out, size_t n, u8 *tag, bool dec) {
    if (k->kind == AEAD_CHACHA) { if (dec) poly_tag(k->key, iv, aad, an, in, n, tag); chacha_run(k->key, iv, in, out, n); if (!dec) poly_tag(k->key, iv, aad, an, out, n, tag); return; }
#if defined __x86_64__ || defined __aarch64__
    if (aes_fast()) { gcm_hw(k, iv, aad, an, in, out, n, tag, dec); return; }
#endif
    Aes a; memcpy(a.e, k->rk, sizeof k->rk); a.rounds = k->rounds; gcm_run(&a, iv, 12, aad, an, in, out, n, tag, dec);
}
void aead_seal(const Aead *k, const u8 iv[12], const u8 *aad, size_t an, const u8 *in, size_t n, u8 *out, u8 tag[16]) { aead_do(k, iv, aad, an, in, out, n, tag, false); }
bool aead_open(const Aead *k, const u8 iv[12], const u8 *aad, size_t an, const u8 *in, size_t n, u8 *out, const u8 tag[16]) { u8 t[16], want[16]; memcpy(want, tag, 16); aead_do(k, iv, aad, an, in, out, n, t, true); if (m_same(t, want, 16)) return true; memset(out, 0, n); return false; }

// ======== X25519 (RFC 7748): năm khúc 51 bit ========
typedef u64 Fe[5]; typedef unsigned __int128 W2;
#define M51 0x7ffffffffffffull
static void fe_load(Fe o, const u8 *p) { u64 a[4]; memcpy(a, p, 32); o[0] = a[0] & M51; o[1] = (a[0] >> 51 | a[1] << 13) & M51; o[2] = (a[1] >> 38 | a[2] << 26) & M51; o[3] = (a[2] >> 25 | a[3] << 39) & M51; o[4] = a[3] >> 12 & M51; }
static void fe_carry(Fe o) { for (int k = 0; k < 2; k++) { for (int i = 0; i < 4; i++) { o[i + 1] += o[i] >> 51; o[i] &= M51; } o[0] += 19 * (o[4] >> 51); o[4] &= M51; } }
static void fe_store(u8 *p, const Fe v) {
    Fe t; memcpy(t, v, sizeof t); fe_carry(t); fe_carry(t);
    u64 q = (t[0] + 19) >> 51; for (int i = 1; i < 5; i++) q = (t[i] + q) >> 51; // q = 1 khi t >= p
    t[0] += 19 * q; for (int i = 0; i < 4; i++) { t[i + 1] += t[i] >> 51; t[i] &= M51; } t[4] &= M51;
    u64 a[4] = { t[0] | t[1] << 51, t[1] >> 13 | t[2] << 38, t[2] >> 26 | t[3] << 25, t[3] >> 39 | t[4] << 12 }; memcpy(p, a, 32);
}
static void fe_add(Fe o, const Fe a, const Fe b) { for (int i = 0; i < 5; i++) o[i] = a[i] + b[i]; }
static void fe_sub(Fe o, const Fe a, const Fe b) { static const u64 p4[5] = { 0x1fffffffffffb4ull, 0x1ffffffffffffcull, 0x1ffffffffffffcull, 0x1ffffffffffffcull, 0x1ffffffffffffcull }; for (int i = 0; i < 5; i++) o[i] = a[i] + p4[i] - b[i]; fe_carry(o); }
static void fe_mul(Fe o, const Fe a, const Fe b) {
    W2 t[5]; for (int i = 0; i < 5; i++) { t[i] = 0; for (int j = 0; j < 5; j++) t[i] += (W2)a[j] * (j <= i ? b[i - j] : 19 * b[5 + i - j]); }
    u64 c = 0; for (int i = 0; i < 5; i++) { t[i] += c; o[i] = (u64)t[i] & M51; c = (u64)(t[i] >> 51); }
    o[0] += 19 * c; o[1] += o[0] >> 51; o[0] &= M51;
}
static void x25519(u8 *out, const u8 *k, const u8 *u) {
    u8 e[32]; Fe x1, x2 = { 1 }, z2 = { 0 }, x3, z3 = { 1 }; memcpy(e, k, 32); e[0] &= 248; e[31] = (u8)((e[31] & 127) | 64); fe_load(x1, u); memcpy(x3, x1, sizeof x3); u64 swap = 0;
    for (int t = 254; t >= 0; t--) {
        u64 b = e[t >> 3] >> (t & 7) & 1, m = -(swap ^ b); swap = b;
        for (int i = 0; i < 5; i++) { u64 d = m & (x2[i] ^ x3[i]); x2[i] ^= d; x3[i] ^= d; d = m & (z2[i] ^ z3[i]); z2[i] ^= d; z3[i] ^= d; }
        Fe a, aa, b2, bb, e1, c, d, da, cb, t1; static const Fe a24 = { 121665 };
        fe_add(a, x2, z2); fe_mul(aa, a, a); fe_sub(b2, x2, z2); fe_mul(bb, b2, b2); fe_sub(e1, aa, bb); fe_add(c, x3, z3); fe_sub(d, x3, z3); fe_mul(da, d, a); fe_mul(cb, c, b2);
        fe_add(t1, da, cb); fe_mul(x3, t1, t1); fe_sub(t1, da, cb); fe_mul(t1, t1, t1); fe_mul(z3, x1, t1); fe_mul(x2, aa, bb); fe_mul(t1, a24, e1); fe_add(t1, aa, t1); fe_mul(z2, e1, t1);
    }
    u64 m = -swap; for (int i = 0; i < 5; i++) { u64 d = m & (x2[i] ^ x3[i]); x2[i] ^= d; d = m & (z2[i] ^ z3[i]); z2[i] ^= d; }
    Fe r = { 1 }, z; memcpy(z, z2, sizeof z); for (int i = 254; i >= 0; i--) { fe_mul(r, r, r); if (i > 4 || i == 3 || i == 1 || i == 0) fe_mul(r, r, z); } // z^(p-2), p - 2 = 2^255 - 21
    fe_mul(x2, x2, r); fe_store(out, x2);
}

// ======== đường cong NIST: Montgomery 64 bit, toạ độ Jacobi, a = -3 ========
enum { EL = 9 };
typedef struct { int n; u64 m[EL], inv, rr[EL], one[EL]; } Mont;
typedef struct { u64 x[EL], y[EL], z[EL]; } Pt;
typedef struct { int bytes; Mont p, q; u64 b[EL]; Pt g; bool ok; } Curve;
static void mm_mul(const Mont *k, u64 *r, const u64 *a, const u64 *b) {
    u64 t[EL + 2] = { 0 }; int n = k->n;
    for (int i = 0; i < n; i++) {
        W2 c = 0; for (int j = 0; j < n; j++) { c += (W2)a[i] * b[j] + t[j]; t[j] = (u64)c; c >>= 64; } c += t[n]; t[n] = (u64)c; t[n + 1] = (u64)(c >> 64);
        u64 q = t[0] * k->inv; c = (W2)q * k->m[0] + t[0]; c >>= 64; for (int j = 1; j < n; j++) { c += (W2)q * k->m[j] + t[j]; t[j - 1] = (u64)c; c >>= 64; } c += t[n]; t[n - 1] = (u64)c; t[n] = t[n + 1] + (u64)(c >> 64);
    }
    u64 s[EL]; W2 bw = 0; for (int j = 0; j < n; j++) { W2 d = (W2)t[j] - k->m[j] - (u64)bw; s[j] = (u64)d; bw = d >> 64 & 1; }
    u64 keep = -(u64)(t[n] < (u64)bw); for (int j = 0; j < n; j++) r[j] = (t[j] & keep) | (s[j] & ~keep);
}
static void mm_add(const Mont *k, u64 *r, const u64 *a, const u64 *b) {
    u64 t[EL], s[EL]; W2 c = 0, bw = 0; int n = k->n; for (int j = 0; j < n; j++) { c += (W2)a[j] + b[j]; t[j] = (u64)c; c >>= 64; }
    for (int j = 0; j < n; j++) { W2 d = (W2)t[j] - k->m[j] - (u64)bw; s[j] = (u64)d; bw = d >> 64 & 1; }
    u64 keep = -(u64)((u64)c < (u64)bw); for (int j = 0; j < n; j++) r[j] = (t[j] & keep) | (s[j] & ~keep);
}
static void mm_sub(const Mont *k, u64 *r, const u64 *a, const u64 *b) {
    u64 t[EL]; W2 bw = 0, c = 0; int n = k->n; for (int j = 0; j < n; j++) { W2 d = (W2)a[j] - b[j] - (u64)bw; t[j] = (u64)d; bw = d >> 64 & 1; }
    u64 m = -(u64)bw; for (int j = 0; j < n; j++) { c += (W2)t[j] + (k->m[j] & m); r[j] = (u64)c; c >>= 64; }
}
static bool n_zero(const u64 *a, int n) { u64 v = 0; for (int i = 0; i < n; i++) v |= a[i]; return !v; }
static int n_cmp(const u64 *a, const u64 *b, int n) { while (n--) if (a[n] != b[n]) return a[n] < b[n] ? -1 : 1; return 0; }
static void n_load(u64 *o, const u8 *p, int bytes) { memset(o, 0, EL * 8); for (int i = 0; i < bytes; i++) o[i / 8] |= (u64)p[bytes - 1 - i] << (i % 8 * 8); }
static void n_store(const u64 *a, u8 *p, int bytes) { for (int i = 0; i < bytes; i++) p[bytes - 1 - i] = (u8)(a[i / 8] >> (i % 8 * 8)); }
static void mm_init(Mont *k, const u64 *m, int n) {
    memset(k, 0, sizeof *k); k->n = n; memcpy(k->m, m, (size_t)n * 8); u64 v = 1; for (int i = 0; i < 6; i++) v *= 2 - m[0] * v; k->inv = -v;
    u64 r[EL] = { 1 }; for (int i = 0; i < 128 * n; i++) { if (i == 64 * n) memcpy(k->one, r, sizeof r); mm_add(k, r, r, r); } memcpy(k->rr, r, sizeof r);
}
static void mm_inv(const Mont *k, u64 *r, const u64 *a) { // a^(m-2)
    u64 e[EL], o[EL]; memcpy(e, k->m, sizeof e); e[0] -= 2; memcpy(o, k->one, sizeof o); // m lẻ và lớn, trừ 2 không mượn quá ô đầu
    for (int i = 64 * k->n - 1; i >= 0; i--) { mm_mul(k, o, o, o); if (e[i / 64] >> (i % 64) & 1) mm_mul(k, o, o, a); } memcpy(r, o, sizeof o);
}
static const struct { int bytes; const char *p, *b, *gx, *gy, *n; } curve_text[] = {
    { 32, "ffffffff00000001000000000000000000000000ffffffffffffffffffffffff", "5ac635d8aa3a93e7b3ebbd55769886bc651d06b0cc53b0f63bce3c3e27d2604b", "6b17d1f2e12c4247f8bce6e563a440f277037d812deb33a0f4a13945d898c296", "4fe342e2fe1a7f9b8ee7eb4a7c0f9e162bce33576b315ececbb6406837bf51f5", "ffffffff00000000ffffffffffffffffbce6faada7179e84f3b9cac2fc632551" },
    { 48, "fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffeffffffff0000000000000000ffffffff", "b3312fa7e23ee7e4988e056be3f82d19181d9c6efe8141120314088f5013875ac656398d8a2ed19d2a85c8edd3ec2aef", "aa87ca22be8b05378eb1c71ef320ad746e1d3b628ba79b9859f741e082542a385502f25dbf55296c3a545e3872760ab7", "3617de4a96262c6f5d9e98bf9292dc29f8f41dbd289a147ce9da3113b5f0b8c00a60b1ce1d7e819d7a431d7c90ea0e5f", "ffffffffffffffffffffffffffffffffffffffffffffffffc7634d81f4372ddf581a0db248b0a77aecec196accc52973" },
    { 66, "01ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff", "0051953eb9618e1c9a1f929a21a0b68540eea2da725b99b315f3b8b489918ef109e156193951ec7e937b1652c0bd3bb1bf073573df883d2c34f1ef451fd46b503f00", "00c6858e06b70404e9cd9e3ecb662395b4429c648139053fb521f828af606b4d3dbaa14b5e77efe75928fe1dc127a2ffa8de3348b3c1856a429bf97e7e31c2e5bd66", "011839296a789a3bc0045c8a5fb42c7d1bd998f54449579b446817afbd17273e662c97ee72995ef42640c550b9013fad0761353c7086a272c24088be94769fd16650", "01fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffa51868783bf2f966b7fcc0148f709a5d03bb5c9b8899c47aebb6fb71e91386409" },
};
static Curve curves[3]; static pthread_once_t curve_once = PTHREAD_ONCE_INIT;
static void hex_num(const char *h, u64 *o, int bytes) { u8 b[66]; for (int i = 0; i < bytes; i++) { u32 v = 0; for (int k = 0; k < 2; k++) { char ch = h[2 * i + k]; v = v << 4 | (u32)(ch <= '9' ? ch - '0' : ch - 'a' + 10); } b[i] = (u8)v; } n_load(o, b, bytes); }
static void curve_setup(void) {
    for (int i = 0; i < 3; i++) {
        Curve *k = &curves[i]; u64 t[EL]; int by = curve_text[i].bytes, n = (by + 7) / 8; k->bytes = by; hex_num(curve_text[i].p, t, by); mm_init(&k->p, t, n); hex_num(curve_text[i].n, t, by); mm_init(&k->q, t, n);
        hex_num(curve_text[i].b, t, by); mm_mul(&k->p, k->b, t, k->p.rr); hex_num(curve_text[i].gx, t, by); mm_mul(&k->p, k->g.x, t, k->p.rr); hex_num(curve_text[i].gy, t, by); mm_mul(&k->p, k->g.y, t, k->p.rr); memcpy(k->g.z, k->p.one, sizeof k->g.z);
    }
}
static const Curve *curve_of(int c) { pthread_once(&curve_once, curve_setup); return c >= CV_P256 && c <= CV_P521 ? &curves[c - 1] : NULL; }
static void pt_dbl(const Mont *k, Pt *r, const Pt *a) {
    u64 d[EL], g[EL], b[EL], al[EL], t[EL], u[EL]; mm_mul(k, d, a->z, a->z); mm_mul(k, g, a->y, a->y); mm_mul(k, b, a->x, g);
    mm_sub(k, t, a->x, d); mm_add(k, u, a->x, d); mm_mul(k, t, t, u); mm_add(k, al, t, t); mm_add(k, al, al, t);
    mm_add(k, t, a->y, a->z); mm_mul(k, t, t, t); mm_sub(k, t, t, g); mm_sub(k, r->z, t, d);
    mm_add(k, b, b, b); mm_add(k, b, b, b); mm_mul(k, t, al, al); mm_sub(k, t, t, b); mm_sub(k, r->x, t, b); // x = al^2 - 8b
    mm_sub(k, b, b, r->x); mm_mul(k, b, al, b); mm_mul(k, g, g, g); for (int i = 0; i < 3; i++) mm_add(k, g, g, g); mm_sub(k, r->y, b, g);
}
static void pt_add(const Mont *k, Pt *r, const Pt *a, const Pt *b) {
    int n = k->n; if (n_zero(a->z, n)) { *r = *b; return; } if (n_zero(b->z, n)) { *r = *a; return; }
    u64 z1[EL], z2[EL], u1[EL], u2[EL], s1[EL], s2[EL], h[EL], w[EL], hh[EL], hhh[EL], v[EL], t[EL];
    mm_mul(k, z1, a->z, a->z); mm_mul(k, z2, b->z, b->z); mm_mul(k, u1, a->x, z2); mm_mul(k, u2, b->x, z1); mm_mul(k, s1, a->y, b->z); mm_mul(k, s1, s1, z2); mm_mul(k, s2, b->y, a->z); mm_mul(k, s2, s2, z1);
    mm_sub(k, h, u2, u1); mm_sub(k, w, s2, s1);
    if (n_zero(h, n)) { if (n_zero(w, n)) { Pt c = *a; pt_dbl(k, r, &c); } else memset(r, 0, sizeof *r); return; }
    mm_mul(k, hh, h, h); mm_mul(k, hhh, hh, h); mm_mul(k, v, u1, hh); mm_mul(k, t, a->z, b->z); mm_mul(k, r->z, t, h);
    mm_mul(k, t, w, w); mm_sub(k, t, t, hhh); mm_sub(k, t, t, v); mm_sub(k, r->x, t, v); mm_sub(k, v, v, r->x); mm_mul(k, v, v, w); mm_mul(k, s1, s1, hhh); mm_sub(k, r->y, v, s1);
}
static void pt_mul(const Curve *c, Pt *r, const Pt *a, const u64 *e) { // luôn cộng rồi mới chọn, để thời gian không theo từng bit của khoá
    Pt o, s; memset(&o, 0, sizeof o); for (int i = 64 * c->p.n - 1; i >= 0; i--) { Pt d; pt_dbl(&c->p, &d, &o); pt_add(&c->p, &s, &d, a); u64 m = -(e[i / 64] >> (i % 64) & 1); for (size_t j = 0; j < sizeof o / 8; j++) ((u64 *)&o)[j] = (((u64 *)&s)[j] & m) | (((u64 *)&d)[j] & ~m); } *r = o;
}
static bool pt_affine(const Curve *c, const Pt *a, u64 *x, u64 *y) { // ra số thường
    if (n_zero(a->z, c->p.n)) return false;
    u64 zi[EL], z2[EL], one[EL] = { 1 }; mm_inv(&c->p, zi, a->z); mm_mul(&c->p, z2, zi, zi); mm_mul(&c->p, x, a->x, z2); mm_mul(&c->p, x, x, one);
    if (y) { mm_mul(&c->p, z2, z2, zi); mm_mul(&c->p, y, a->y, z2); mm_mul(&c->p, y, y, one); } return true;
}
static bool pt_load(const Curve *c, Pt *p, const u8 *pub) { // phải nằm trên đường cong: y^2 = x^3 - 3x + b
    u64 x[EL], y[EL], l[EL], r[EL], t[EL]; const Mont *k = &c->p; n_load(x, pub, c->bytes); n_load(y, pub + c->bytes, c->bytes); if (n_cmp(x, k->m, k->n) >= 0 || n_cmp(y, k->m, k->n) >= 0) return false;
    memset(p, 0, sizeof *p); mm_mul(k, p->x, x, k->rr); mm_mul(k, p->y, y, k->rr); memcpy(p->z, k->one, sizeof p->z);
    mm_mul(k, l, p->y, p->y); mm_mul(k, r, p->x, p->x); mm_mul(k, r, r, p->x); mm_add(k, t, p->x, p->x); mm_add(k, t, t, p->x); mm_sub(k, r, r, t); mm_add(k, r, r, c->b); return !n_cmp(l, r, k->n);
}
static bool scalar_ok(const Curve *c, const u64 *e) { return !n_zero(e, c->q.n) && n_cmp(e, c->q.m, c->q.n) < 0; }
u32 ec_bytes(int cv) { const Curve *c = curve_of(cv); return c ? (u32)c->bytes : cv == CV_X25519 ? 32 : 0; }
static void scalar_random(const Curve *c, u64 *e) { u8 b[66]; do { m_random(b, (size_t)c->bytes); if (c->bytes == 66) b[0] &= 1; n_load(e, b, c->bytes); } while (!scalar_ok(c, e)); }
bool ec_public(int cv, const u8 *priv, u8 *pub) {
    if (cv == CV_X25519) { static const u8 nine[32] = { 9 }; x25519(pub, priv, nine); return true; }
    const Curve *c = curve_of(cv); u64 e[EL], x[EL], y[EL]; Pt r; if (!c) return false; n_load(e, priv, c->bytes); if (!scalar_ok(c, e)) return false;
    pt_mul(c, &r, &c->g, e); if (!pt_affine(c, &r, x, y)) return false; n_store(x, pub, c->bytes); n_store(y, pub + c->bytes, c->bytes); return true;
}
bool ec_keygen(int cv, u8 *priv, u8 *pub) { const Curve *c = curve_of(cv); u64 e[EL]; if (cv == CV_X25519) m_random(priv, 32); else if (!c) return false; else { scalar_random(c, e); n_store(e, priv, c->bytes); } return ec_public(cv, priv, pub); }
bool ec_shared(int cv, const u8 *priv, const u8 *pub, u8 *x) {
    if (cv == CV_X25519) { u8 z = 0; x25519(x, priv, pub); for (int i = 0; i < 32; i++) z |= x[i]; return z != 0; } // toàn 0: bên kia đưa điểm bậc nhỏ
    const Curve *c = curve_of(cv); u64 e[EL], v[EL]; Pt p, r; if (!c || !pt_load(c, &p, pub)) return false; n_load(e, priv, c->bytes); if (!scalar_ok(c, e)) return false; pt_mul(c, &r, &p, e); if (!pt_affine(c, &r, v, NULL)) return false; n_store(v, x, c->bytes); return true;
}
static void hash_num(const Curve *c, const u8 *h, u32 hn, u64 *e) { u8 b[66] = { 0 }; u32 n = (u32)c->bytes; if (hn >= n) memcpy(b, h, n); else memcpy(b + n - hn, h, hn); n_load(e, b, c->bytes); if (n_cmp(e, c->q.m, c->q.n) >= 0) { u64 z[EL] = { 0 }; mm_sub(&c->q, e, e, z); u64 t = 0; for (int i = 0; i < c->q.n; i++) { W2 d = (W2)e[i] - c->q.m[i] - t; e[i] = (u64)d; t = d >> 64 & 1; } } }
bool ec_verify(int cv, const u8 *pub, const u8 *hash, u32 hn, const u8 *rb, const u8 *sb) {
    const Curve *c = curve_of(cv); u64 r[EL], s[EL], e[EL], w[EL], u1[EL], u2[EL], x[EL]; Pt q, gq, o; if (!c || !pt_load(c, &q, pub)) return false;
    n_load(r, rb, c->bytes); n_load(s, sb, c->bytes); if (!scalar_ok(c, r) || !scalar_ok(c, s)) return false; hash_num(c, hash, hn, e); const Mont *k = &c->q;
    mm_mul(k, w, s, k->rr); mm_inv(k, w, w); mm_mul(k, u1, e, w); mm_mul(k, u2, r, w); // w ở dạng Montgomery nên tích ra số thường
    pt_add(&c->p, &gq, &c->g, &q); memset(&o, 0, sizeof o);
    for (int i = 64 * k->n - 1; i >= 0; i--) { Pt t; pt_dbl(&c->p, &t, &o); int b = (int)(u1[i / 64] >> (i % 64) & 1) | (int)(u2[i / 64] >> (i % 64) & 1) << 1; if (b) pt_add(&c->p, &o, &t, b == 1 ? &c->g : b == 2 ? &q : &gq); else o = t; }
    if (!pt_affine(c, &o, x, NULL)) return false;
    if (n_cmp(x, k->m, k->n) >= 0) { u64 t = 0; for (int i = 0; i < k->n; i++) { W2 d = (W2)x[i] - k->m[i] - t; x[i] = (u64)d; t = d >> 64 & 1; } }
    return !n_cmp(x, r, k->n);
}
bool ec_sign(int cv, const u8 *priv, const u8 *hash, u32 hn, u8 *rb, u8 *sb) {
    const Curve *c = curve_of(cv); u64 d[EL], e[EL], k1[EL], r[EL], s[EL], t[EL]; Pt p; if (!c) return false; n_load(d, priv, c->bytes); if (!scalar_ok(c, d)) return false; hash_num(c, hash, hn, e); const Mont *k = &c->q;
    for (;;) {
        scalar_random(c, k1); pt_mul(c, &p, &c->g, k1); if (!pt_affine(c, &p, r, NULL)) continue;
        if (n_cmp(r, k->m, k->n) >= 0) { u64 b = 0; for (int i = 0; i < k->n; i++) { W2 q = (W2)r[i] - k->m[i] - b; r[i] = (u64)q; b = q >> 64 & 1; } } if (n_zero(r, k->n)) continue;
        mm_mul(k, t, d, k->rr); mm_mul(k, t, t, r); mm_add(k, s, t, e); mm_mul(k, t, k1, k->rr); mm_inv(k, t, t); mm_mul(k, s, s, t); if (n_zero(s, k->n)) continue; // s = (e + d r) / k
        n_store(r, rb, c->bytes); n_store(s, sb, c->bytes); return true;
    }
}
// ======== RSA cho phần ngoài ========
static bool rsa_open(const RsaKey *k, Rsa *r, bool priv) { memset(r, 0, sizeof *r); r->bytes = k->bytes; r->priv = priv && k->priv; return k->bytes >= 64 && k->bytes <= 1024 && k->en && k->en <= 8 && big_from(&r->n, k->n, k->bytes, false) && r->n.v[0] & 1 && big_from(&r->e, k->e, k->en, false) && r->e.n && (!priv || (k->priv && big_from(&r->d, k->d, k->bytes, false))); }
static bool rsa_do(const RsaKey *k, const u8 *in, u8 *out, bool priv) { Rsa *r = malloc(sizeof *r); bool ok = r && rsa_open(k, r, priv) && rsa_run(r, in, out, priv); free(r); return ok; }
bool rsa_public(const RsaKey *k, const u8 *in, u8 *out) { return rsa_do(k, in, out, false); }
bool rsa_private(const RsaKey *k, const u8 *in, u8 *out) { return rsa_do(k, in, out, true); }
bool rsa_check(const RsaKey *k, int pad, int alg, const u8 *hash, u32 hn, const u8 *sig, i32 salt) {
    u8 em[1024], want[1024]; Rsa *r = malloc(sizeof *r); bool ok = false; if (!r || !rsa_open(k, r, false) || !rsa_run(r, sig, em, false)) { free(r); return false; }
    if (pad == PAD_PKCS1) ok = pkcs1_block(want, k->bytes, alg, hash, hn) && m_same(want, em, k->bytes);
    else if (hn == hash_size(alg) && hn) { if (salt >= 0) ok = pss_verify(r, em, alg, hash, (u32)salt); else for (i32 s = 0; s <= 64 && !ok; s++) ok = pss_verify(r, em, alg, hash, (u32)s); }
    free(r); return ok;
}
bool rsa_sign(const RsaKey *k, int pad, int alg, const u8 *hash, u32 hn, u8 *sig, u32 salt) {
    u8 em[1024]; Rsa *r = malloc(sizeof *r); bool ok = r && rsa_open(k, r, true) && (pad == PAD_PKCS1 ? pkcs1_block(em, k->bytes, alg, hash, hn) : hn == hash_size(alg) && hn && pss_make(r, em, alg, hash, salt)) && rsa_run(r, em, sig, true); free(r); return ok;
}
bool rsa_encrypt(const RsaKey *k, int pad, int alg, const u8 *in, u32 n, u8 *out) { u8 em[1024]; Rsa *r = malloc(sizeof *r); bool ok = r && rsa_open(k, r, false) && rsa_pad(r, em, in, n, pad == PAD_OAEP ? alg : 0, NULL, 0) && rsa_run(r, em, out, false); free(r); return ok; }
i64 rsa_decrypt(const RsaKey *k, int pad, int alg, const u8 *in, u8 *out) { u8 em[1024]; Rsa *r = malloc(sizeof *r); i64 at = r && rsa_open(k, r, true) && rsa_run(r, in, em, true) ? rsa_unpad(r, em, pad == PAD_OAEP ? alg : 0, NULL, 0) : -1; if (at >= 0) memcpy(out, em + at, k->bytes - (size_t)at); free(r); return at < 0 ? -1 : (i64)k->bytes - at; }
bool rsa_fill_d(RsaKey *k) { Rsa *r = calloc(1, sizeof *r); bool ok = r && rsa_open(k, r, false) && rsa_from_primes(r, k->p, k->q, k->bytes / 2, k->bytes / 2); if (ok) { big_to(&r->d, k->d, k->bytes, false); k->priv = true; } free(r); return ok; }
static bool prime_ok(const Big *p) { // chia thử rồi Miller-Rabin 24 vòng
    static u16 small[600]; static _Atomic int n; if (!n) { int m = 0; for (u32 v = 3; m < 600; v += 2) { bool pr = true; for (u32 d = 3; d * d <= v; d += 2) if (v % d == 0) { pr = false; break; } if (pr) small[m++] = (u16)v; } n = 600; }
    for (int i = 0; i < 600; i++) { u64 r = 0; for (int j = p->n - 1; j >= 0; j--) r = (r << 32 | p->v[j]) % small[i]; if (!r) return false; }
    Big *d = malloc(4 * sizeof *d), *a = d + 1, *x = d + 2, *m1 = d + 3; bool ok = true; *m1 = *p; m1->v[0]--; *d = *m1; int s = 0; while (!(d->v[0] & 1)) { for (int i = 0; i < d->n; i++) d->v[i] = d->v[i] >> 1 | (i + 1 < d->n ? d->v[i + 1] << 31 : 0); big_trim(d); s++; }
    for (int t = 0; t < 24 && ok; t++) {
        memset(a, 0, sizeof *a); a->n = p->n; m_random(a->v, (size_t)p->n * 4 - 1); a->v[0] |= 2; big_trim(a); if (!mod_exp(x, a, d, p)) { ok = false; break; }
        if ((x->n == 1 && x->v[0] == 1) || (x->n == m1->n && !big_cmp(x->v, m1->v, x->n))) continue;
        bool pass = false; Big two = { { 2 }, 1 }; for (int i = 1; i < s && !pass; i++) { Big y = *x; mod_exp(x, &y, &two, p); pass = x->n == m1->n && !big_cmp(x->v, m1->v, x->n); } ok = pass;
    }
    free(d); return ok;
}
bool rsa_generate(RsaKey *k, u32 bits) { // e = 65537
    if (bits < 512 || bits > 8192 || bits % 64) return false;
    memset(k, 0, sizeof *k); k->bytes = bits / 8; k->en = 3; k->e[0] = 1; k->e[2] = 1; u32 h = k->bytes / 2; Big *p = malloc(3 * sizeof *p), *n = p + 2; if (!p) return false;
    do {
        for (int i = 0; i < 2; i++) for (;;) { u8 b[512]; m_random(b, h); b[0] |= 0xc0; b[h - 1] |= 1; big_from(&p[i], b, h, false); u64 r = 0; for (int j = p[i].n - 1; j >= 0; j--) r = (r << 32 | p[i].v[j]) % 65537; if (r != 1 && prime_ok(&p[i])) { memcpy(i ? k->q : k->p, b, h); break; } }
    } while (!memcmp(k->p, k->q, h));
    memset(n, 0, sizeof *n); for (int i = 0; i < p[0].n; i++) { u64 c = 0; for (int j = 0; j < p[1].n; j++) { c += (u64)p[0].v[i] * p[1].v[j] + n->v[i + j]; n->v[i + j] = (u32)c; c >>= 32; } n->v[i + p[1].n] = (u32)c; }
    big_to(n, k->n, k->bytes, false); free(p); return rsa_fill_d(k);
}
