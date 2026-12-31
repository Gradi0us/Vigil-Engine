// Lõi mã hoá, chứng chỉ và TLS dùng chung cho winhttp, wininet, secur32, crypt32, ncrypt. Không phần nào ở đây biết tới Cpu hay API của Windows.
#pragma once
#pragma GCC diagnostic ignored "-Wmisleading-indentation" // nhiều câu ngắn trên một dòng là cố ý
#include "nt_ext.h"
// Xoá khoá khỏi bộ nhớ mà trình dịch không được bỏ qua (Android không có explicit_bzero)
static inline void wipe(void *p, size_t n) { memset(p, 0, n); __asm__ volatile("" : : "r"(p) : "memory"); }

// ---- băm, HMAC, mã đối xứng (nt_them_mang2_ma.c) ----
enum { MH_NONE, MH_MD5, MH_SHA1, MH_SHA256, MH_SHA384, MH_SHA512 };
typedef struct { int alg; u64 len; union { u32 w[8]; u64 q[8]; } h; u8 buf[128]; } MHash;
u32 mh_size(int alg);
void mh_begin(MHash *s, int alg); void mh_add(MHash *s, const void *p, u64 n); void mh_end(MHash *s, u8 *out); // mh_end làm hỏng s: muốn dùng tiếp thì chép trước
void mh_once(int alg, const void *p, u64 n, u8 *out);
void mh_hmac(int alg, const u8 *key, u64 kn, const void *a, u64 an, const void *b, u64 bn, u8 *out);
void m_random(void *p, size_t n);
bool m_same(const void *a, const void *b, size_t n); // so không để lộ chỗ khác nhau qua thời gian
enum { AEAD_AES128 = 1, AEAD_AES256, AEAD_CHACHA };
typedef struct { int kind, rounds; _Alignas(16) u8 rk[240]; u64 hh[16], hl[16]; u8 key[32], h[16]; } Aead;
void aead_key(Aead *k, int kind, const u8 *key);
void aead_seal(const Aead *k, const u8 iv[12], const u8 *aad, size_t an, const u8 *in, size_t n, u8 *out, u8 tag[16]);
bool aead_open(const Aead *k, const u8 iv[12], const u8 *aad, size_t an, const u8 *in, size_t n, u8 *out, const u8 tag[16]);
bool aes_fast(void); // máy có lệnh AES

// ---- khoá công khai ----
enum { CV_P256 = 1, CV_P384, CV_P521, CV_X25519 };
u32 ec_bytes(int curve);                                                  // cỡ một toạ độ
bool ec_keygen(int curve, u8 *priv, u8 *pub);                             // pub: x || y, hoặc 32 byte với X25519
bool ec_public(int curve, const u8 *priv, u8 *pub);
bool ec_shared(int curve, const u8 *priv, const u8 *pub, u8 *x);          // false nếu điểm không nằm trên đường cong
bool ec_verify(int curve, const u8 *pub, const u8 *hash, u32 hn, const u8 *r, const u8 *s); // r, s dài đúng ec_bytes
bool ec_sign(int curve, const u8 *priv, const u8 *hash, u32 hn, u8 *r, u8 *s);
typedef struct { u8 n[1024], e[8], d[1024], p[512], q[512]; u32 bytes, en; bool priv; } RsaKey; // số lớn đứng trước, n và d dài đúng bytes, p và q dài bytes / 2
bool rsa_public(const RsaKey *k, const u8 *in, u8 *out);
bool rsa_private(const RsaKey *k, const u8 *in, u8 *out);
bool rsa_generate(RsaKey *k, u32 bits);
bool rsa_fill_d(RsaKey *k);                                               // tính d từ p, q, e
enum { PAD_PKCS1 = 1, PAD_PSS, PAD_OAEP };
bool rsa_check(const RsaKey *k, int pad, int alg, const u8 *hash, u32 hn, const u8 *sig, i32 salt); // salt < 0: nhận mọi độ dài
bool rsa_sign(const RsaKey *k, int pad, int alg, const u8 *hash, u32 hn, u8 *sig, u32 salt);
bool rsa_encrypt(const RsaKey *k, int pad, int alg, const u8 *in, u32 n, u8 *out);
i64 rsa_decrypt(const RsaKey *k, int pad, int alg, const u8 *in, u8 *out); // độ dài, -1 là hỏng

// ---- DER và chứng chỉ (nt_them_mang2_x509.c) ----
typedef struct { const u8 *p; size_t n; } Span;
typedef struct { u8 tag; Span body, all; } Der;                            // body: phần trong; all: cả thẻ và độ dài
bool der_next(Span *s, Der *d);                                            // lấy một phần tử, false khi hết hoặc hỏng
bool der_want(Span *s, u8 tag, Der *d);
bool oid_is(Span oid, const char *text);
void oid_text(Span oid, char *out, size_t cap);
size_t oid_make(const char *text, u8 *out, size_t cap);
size_t der_wrap(u8 tag, const void *body, size_t n, u8 *out);              // out có thể NULL để đo
typedef struct { int kind, curve; RsaKey *rsa; u8 pub[132]; } PubKey;       // kind: 1 RSA, 2 EC, 0 lạ
typedef struct X509 {
    u8 *der; size_t n; _Atomic int refs;
    Span tbs, serial, sigalg, issuer, subject, spki, sig, exts, keyalg, keybits; // spki là cả SubjectPublicKeyInfo
    int version; i64 from, to;                                              // giây theo Unix
    PubKey key; bool ca, has_bc, has_ku, has_eku, server_ok, bad_critical; int pathlen; u16 ku; Span san, constraints;
} X509;
X509 *x509_parse(const u8 *der, size_t n);                                  // chép der; NULL nếu hỏng
X509 *x509_ref(X509 *x); void x509_free(X509 *x);
bool spki_parse(Span spki, PubKey *k); void pubkey_drop(PubKey *k);
bool sig_verify(Span alg, const PubKey *k, const u8 *data, size_t n, Span sig);  // alg là AlgorithmIdentifier
bool x509_signed_by(const X509 *x, const X509 *issuer);
bool x509_host(const X509 *x, const char *host);
size_t pem_each(const char *text, size_t n, void (*cb)(void *, const u8 *, size_t), void *arg); // mọi khối CERTIFICATE
X509 **roots_get(int *n);                                                   // kho gốc của máy cộng các gốc chương trình thêm; mảng thuộc người gọi, từng phần tử đã thêm lượt giữ
void roots_add(X509 *x); bool roots_has(const X509 *x); bool roots_remove(const X509 *x);
enum { VE_OK = 0, VE_DATE = 1, VE_SIG = 2, VE_UNTRUSTED = 4, VE_NAME = 8, VE_USAGE = 16, VE_BAD = 32, VE_PARTIAL = 64 };
u32 x509_verify(X509 *const *chain, int n, const char *host, i64 now, bool server, X509 **path, int *np, int cap); // tổ hợp VE_*; path giữ thêm lượt

// ---- TLS phía khách, không dính socket (nt_them_mang2_tls.c) ----
typedef struct { u8 *p; size_t at, n, cap; } Bytes;
bool bytes_add(Bytes *b, const void *p, size_t n); void bytes_eat(Bytes *b, size_t n); void bytes_free(Bytes *b);
typedef struct Tls Tls;
enum { TLS_12 = 1, TLS_13 = 2 };
Tls *tls_new(const char *host, int versions, u32 ignore, const char *const *alpn); // ignore: các VE_* chương trình tự nhận bỏ qua
void tls_free(Tls *t);
void tls_start(Tls *t);                                                     // ghi ClientHello vào hàng gửi
bool tls_feed(Tls *t, const void *p, size_t n);                             // nhận byte thô từ mạng; false: hỏng, xem tls_error
bool tls_write(Tls *t, const void *p, size_t n);                            // mã hoá dữ liệu vào hàng gửi
void tls_close(Tls *t);                                                     // close_notify
Bytes *tls_out(Tls *t); Bytes *tls_plain(Tls *t);                            // hàng gửi đi, dữ liệu đã giải mã
bool tls_ready(const Tls *t); bool tls_ended(const Tls *t); const char *tls_error(const Tls *t); u32 tls_cert_error(const Tls *t);
int tls_version(const Tls *t); int tls_suite(const Tls *t); const char *tls_alpn(const Tls *t);
X509 **tls_chain(const Tls *t, int *n);                                     // chuỗi máy chủ gửi, thuộc về t
size_t tls_need(const Tls *t);                                              // số byte còn thiếu để đủ một bản ghi

// ---- msacm32 (nt_them_mang2_phim.c) ----
#define ACM_LIST(X) X(acmGetVersion) X(acmMetrics) X(acmDriverEnum) X(acmDriverID) X(acmDriverOpen) X(acmDriverClose) X(acmDriverDetailsA) X(acmDriverDetailsW) X(acmDriverMessage) X(acmDriverPriority) X(acmDriverAddA) X(acmDriverAddW) X(acmDriverRemove) \
    X(acmFormatTagDetailsA) X(acmFormatTagDetailsW) X(acmFormatTagEnumA) X(acmFormatTagEnumW) X(acmFormatDetailsA) X(acmFormatDetailsW) X(acmFormatEnumA) X(acmFormatEnumW) X(acmFormatSuggest) X(acmFormatChooseA) X(acmFormatChooseW) X(acmFilterEnumA) X(acmFilterEnumW) X(acmFilterTagEnumA) X(acmFilterTagEnumW) \
    X(acmStreamOpen) X(acmStreamClose) X(acmStreamReset) X(acmStreamMessage) X(acmStreamSize) X(acmStreamPrepareHeader) X(acmStreamUnprepareHeader) X(acmStreamConvert)
