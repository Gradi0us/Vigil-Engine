
#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
typedef uint64_t u64;
typedef uint32_t u32;
typedef uint16_t u16;
typedef uint8_t u8;
typedef struct {u64 args[12];} Cpu;
#define arg(c,i) ((c)->args[i])
#define U32(i) ((u32)arg(c,i))
#define P(t,i) ((t*)arg(c,i))
#define F(n) static u64 s_##n(Cpu *c)
static bool wow_on;
#define CHECK(e) do {if(!(e)){printf("line %d\n",__LINE__);return 1;}}while(0)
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
static u64 sha_k[80]={0x428a2f98d728ae22ull,0x7137449123ef65cdull,0xb5c0fbcfec4d3b2full,0xe9b5dba58189dbbcull,0x3956c25bf348b538ull,0x59f111f1b605d019ull,0x923f82a4af194f9bull,0xab1c5ed5da6d8118ull,0xd807aa98a3030242ull,0x12835b0145706fbeull,0x243185be4ee4b28cull,0x550c7dc3d5ffb4e2ull,0x72be5d74f27b896full,0x80deb1fe3b1696b1ull,0x9bdc06a725c71235ull,0xc19bf174cf692694ull,0xe49b69c19ef14ad2ull,0xefbe4786384f25e3ull,0xfc19dc68b8cd5b5ull,0x240ca1cc77ac9c65ull,0x2de92c6f592b0275ull,0x4a7484aa6ea6e483ull,0x5cb0a9dcbd41fbd4ull,0x76f988da831153b5ull,0x983e5152ee66dfabull,0xa831c66d2db43210ull,0xb00327c898fb213full,0xbf597fc7beef0ee4ull,0xc6e00bf33da88fc2ull,0xd5a79147930aa725ull,0x6ca6351e003826full,0x142929670a0e6e70ull,0x27b70a8546d22ffcull,0x2e1b21385c26c926ull,0x4d2c6dfc5ac42aedull,0x53380d139d95b3dfull,0x650a73548baf63deull,0x766a0abb3c77b2a8ull,0x81c2c92e47edaee6ull,0x92722c851482353bull,0xa2bfe8a14cf10364ull,0xa81a664bbc423001ull,0xc24b8b70d0f89791ull,0xc76c51a30654be30ull,0xd192e819d6ef5218ull,0xd69906245565a910ull,0xf40e35855771202aull,0x106aa07032bbd1b8ull,0x19a4c116b8d2d0c8ull,0x1e376c085141ab53ull,0x2748774cdf8eeb99ull,0x34b0bcb5e19b48a8ull,0x391c0cb3c5c95a63ull,0x4ed8aa4ae3418acbull,0x5b9cca4f7763e373ull,0x682e6ff3d6b2b8a3ull,0x748f82ee5defb2fcull,0x78a5636f43172f60ull,0x84c87814a1f0ab72ull,0x8cc702081a6439ecull,0x90befffa23631e28ull,0xa4506cebde82bde9ull,0xbef9a3f7b2c67915ull,0xc67178f2e372532bull,0xca273eceea26619cull,0xd186b8c721c0c207ull,0xeada7dd6cde0eb1eull,0xf57d4f7fee6ed178ull,0x6f067aa72176fbaull,0xa637dc5a2c898a6ull,0x113f9804bef90daeull,0x1b710b35131c471bull,0x28db77f523047d84ull,0x32caab7b40c72493ull,0x3c9ebe0a15c9bebcull,0x431d67c49c100d4cull,0x4cc5d4becb3e42b6ull,0x597f299cfc657e2aull,0x5fcb6fab3ad6faecull,0x6c44198c4a475817ull},sha_iv512[8]={0x6a09e667f3bcc908ull,0xbb67ae8584caa73bull,0x3c6ef372fe94f82bull,0xa54ff53a5f1d36f1ull,0x510e527fade682d1ull,0x9b05688c2b3e6c1full,0x1f83d9abfb41bd6bull,0x5be0cd19137e2179ull},sha_iv384[8]={0xcbbb9d5dc1059ed8ull,0x629a292a367cd507ull,0x9159015a3070dd17ull,0x152fecd8f70e5939ull,0x67332667ffc00b31ull,0x8eb44a8768581511ull,0xdb0c2e0d64f98fa7ull,0x47b5481dbefa4fa4ull}; static u32 md5_k[64];
static void hash_begin(Hash *s, int alg) {
    static const u32 iv[5] = { 0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0 };
    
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
typedef struct { u32 magic; int alg, mode; bool mac; u32 flags; } BAlg;
typedef struct { u32 magic; bool reuse, done; u32 count; Mac now, first; } BHash;

#define MG_HASH 123
static BAlg alg={0,H_SHA256,0,false,64};
static BAlg *balg_get(u64 h){return h==1?&alg:NULL;}
static BHash *bhash_get(u64 h){return (BHash*)h;}
// Dùng chung vòng đời BHash và bộ băm của nt_core_crypt.h.
F(BCryptCreateMultiHash) {
    BAlg *alg=balg_get(arg(c,0));
    if (!alg) return NTS_HANDLE;
    if (!(alg->flags & 0x40) || !hash_size(alg->alg)) return NTS_NOTSUP;
    u32 count=U32(2);
    if (!arg(c,1)) return NTS_PARAM;
    *P(BHash*,1)=NULL;
    if (!count || count>65536 || (!arg(c,5) && U32(6)) ||
        (arg(c,3) && !U32(4)) || U32(7)) return NTS_PARAM;
    if (arg(c,3) && U32(4)<count*sizeof(BHash)) return NTS_SMALL;
    BHash *hashes=calloc(count,sizeof *hashes);
    if (!hashes) return NTS_NOMEM;
    mac_begin(&hashes->first,alg->alg,alg->mac,P(u8,5),U32(6));
    for (u32 i=0;i<count;i++) {
        hashes[i].magic=MG_HASH;
        hashes[i].reuse=true;
        hashes[i].first=hashes[i].now=hashes->first;
    }
    hashes->count=count;
    *P(BHash*,1)=hashes;
    return 0;
}
F(BCryptProcessMultiOperations) {
    BHash *hashes=bhash_get(arg(c,0));
    if (!hashes || !hashes->count) return NTS_HANDLE;
    u32 stride=wow_on?16:24;
    if (U32(1)!=1 || !arg(c,2) || !U32(3) || U32(3)%stride || U32(4)) return NTS_PARAM;
    for (u32 i=0;i<U32(3)/stride;i++) {
        u32 *p=(u32*)(P(u8,2)+i*stride);
        u64 data=p[2];
        if (!wow_on) data|=(u64)p[3]<<32;
        u32 n=p[wow_on?3:4];
        if (p[0]>=hashes->count || (!data && n)) return NTS_PARAM;
        BHash *h=hashes+p[0];
        if (p[1]==1) {
            if (n) hash_add(&h->now.in,(void*)data,n);
        } else if (p[1]==2 && n==hash_size(h->now.in.alg)) {
            mac_end(&h->now,(u8*)data); h->now=h->first;
        } else return NTS_PARAM;
    }
    return 0;
}

typedef struct {u32 i,op;u8 *buf;u32 len;} Op;
int main(void){
 BHash *hash=NULL;
 Cpu c={{1,(u64)&hash,2}};
 CHECK(!s_BCryptCreateMultiHash(&c)&&hash);
 u8 a[32],b[32],abc[]="abc";
 Op ops[]={{0,1,abc,3},{1,1,abc,1},{1,1,abc+1,2},{0,2,a,32},{1,2,b,32}};
 Cpu t={{(u64)hash,1,(u64)ops,sizeof ops}};
 for(int i=0;i<2;i++){
  CHECK(!s_BCryptProcessMultiOperations(&t));
  CHECK(!memcmp(a,b,32)&&a[0]==0xba&&a[31]==0xad);
 }
 ops[0].i=2;
 CHECK(s_BCryptProcessMultiOperations(&t)==NTS_PARAM);
 free(hash);
 puts("hash OK");return 0;
}
