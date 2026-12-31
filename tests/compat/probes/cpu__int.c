// Lệnh số nguyên: cờ, dịch bit, quét bit, nhân chia rộng, lệnh nguyên tử, truy cập lệch hàng.
#include "../probe.h"
#include <intrin.h>
#include <immintrin.h>

// Biến volatile để trình dịch không tính sẵn kết quả
static volatile unsigned char c0 = 0, c1 = 1, u8a = 0xf0, u8b = 0x3c;
static volatile unsigned short u16a = 0xfff0, u16b = 0x1234;
static volatile unsigned u32a = 0xfffffff0u, u32b = 0x12345678u, u32z = 0, u32one = 1;
static volatile unsigned long long u64a = 0xfffffffffffffff0ull, u64b = 0x123456789abcdef0ull, u64z = 0;

#define HEX32(name, e) printf("%s = 0x%08x\n", name, (unsigned)(e))
#define HEX64(name, e) printf("%s = 0x%016llx\n", name, (unsigned long long)(e))

static void carry(void) {
    unsigned char r8; unsigned short r16; unsigned r32; unsigned char c;
    c = _addcarry_u8(c0, u8a, u8b, &r8); printf("addcarry8 = %u,%02x\n", c, r8);
    c = _addcarry_u8(c1, 0xff, c0, &r8); printf("addcarry8_in = %u,%02x\n", c, r8);
    c = _addcarry_u8(5, 0xff, c0, &r8); printf("addcarry8_in5 = %u,%02x\n", c, r8);
    c = _subborrow_u8(c0, u8b, u8a, &r8); printf("subborrow8 = %u,%02x\n", c, r8);
    c = _subborrow_u8(c1, c0, 0xff, &r8); printf("subborrow8_in = %u,%02x\n", c, r8);
    c = _addcarry_u16(c0, u16a, u16b, &r16); printf("addcarry16 = %u,%04x\n", c, r16);
    c = _subborrow_u16(c1, u16b, u16b, &r16); printf("subborrow16 = %u,%04x\n", c, r16);
    c = _addcarry_u32(c0, u32a, u32b, &r32); printf("addcarry32 = %u,%08x\n", c, r32);
    c = _addcarry_u32(c1, 0xffffffffu, u32z, &r32); printf("addcarry32_in = %u,%08x\n", c, r32);
    c = _addcarry_u32(c1, 0xffffffffu, 0xffffffffu, &r32); printf("addcarry32_max = %u,%08x\n", c, r32);
    c = _subborrow_u32(c1, u32z, 0xffffffffu, &r32); printf("subborrow32_max = %u,%08x\n", c, r32);
    { // số 256 bit bằng chuỗi nhớ
        unsigned a[8], b[8], s[8]; int i;
        for (i = 0; i < 8; i++) { a[i] = u32a + i * 3; b[i] = u32b * (i + 1); }
        c = 0; for (i = 0; i < 8; i++) c = _addcarry_u32(c, a[i], b[i], &s[i]);
        P_HEX("add256", s, 32); P_NUM("add256_cf", c);
        c = 0; for (i = 0; i < 8; i++) c = _subborrow_u32(c, b[i], a[i], &s[i]);
        P_HEX("sub256", s, 32); P_NUM("sub256_cf", c);
    }
#ifdef _M_X64
    { unsigned long long r;
      c = _addcarry_u64(c0, u64a, u64b, &r); printf("addcarry64 = %u,%016llx\n", c, r);
      c = _addcarry_u64(c1, ~0ull, ~0ull, &r); printf("addcarry64_max = %u,%016llx\n", c, r);
      c = _subborrow_u64(c0, u64b, u64a, &r); printf("subborrow64 = %u,%016llx\n", c, r);
      c = _subborrow_u64(c1, u64z, ~0ull, &r); printf("subborrow64_max = %u,%016llx\n", c, r); }
#else
    P_SKIP("addcarry64");
#endif
}

// Các phép so sánh có dấu, không dấu đi qua SF, ZF, CF, OF
static void cmps(void) {
    static const int v[] = { 0, 1, -1, 2, 0x7fffffff, (int)0x80000000, (int)0x80000001 };
    int i, j; char t[64];
    for (i = 0; i < 7; i++) {
        volatile int a = v[i]; char *o = t;
        for (j = 0; j < 7; j++) {
            volatile int b = v[j]; int x = a, y = b;
            *o++ = (char)('A' + ((x < y) | (x <= y) << 1 | ((unsigned)x < (unsigned)y) << 2 | ((unsigned)x <= (unsigned)y) << 3 | (x == y) << 4));
        }
        *o = 0; { char n[32]; sprintf(n, "cmp32_row%d", i); P_STR(n, t); }
    }
    for (i = 0; i < 7; i++) {
        volatile signed char a = (signed char)(v[i] >> 24 | (v[i] & 3)); char *o = t;
        for (j = 0; j < 7; j++) {
            volatile signed char b = (signed char)(v[j] >> 24 | (v[j] & 3)); signed char x = a, y = b;
            *o++ = (char)('A' + ((x < y) | (x <= y) << 1 | ((unsigned char)x < (unsigned char)y) << 2 | ((unsigned char)x <= (unsigned char)y) << 3 | (x == y) << 4));
        }
        *o = 0; { char n[32]; sprintf(n, "cmp8_row%d", i); P_STR(n, t); }
    }
    { volatile long long a = -5000000000ll, b = 5000000000ll; P_NUM("cmp64", (a < b) | ((unsigned long long)a < (unsigned long long)b) << 1); P_NUM("neg64", -a); }
}

static void eflags(void) {
#ifdef _M_X64
    unsigned long long old = __readeflags(), f;
#else
    unsigned old = __readeflags(), f;
#endif
    P_NUM("reserved_bit1", old >> 1 & 1);
    P_NUM("df_clear", old >> 10 & 1);
    P_NUM("if_set", old >> 9 & 1);
#define RT(name, bits) __writeeflags((old & ~0x8d5u) | (bits)); f = __readeflags(); __writeeflags(old); HEX32(name, f & 0x8d5)
    RT("none", 0); RT("cf", 1); RT("pf", 4); RT("zf", 0x40); RT("sf", 0x80); RT("of", 0x800); RT("cf_zf", 0x41); RT("all_but_af", 0x8c5);
    RT("af", 0x10); RT("all", 0x8d5);
    __writeeflags(old | 0x200000); f = __readeflags(); __writeeflags(old); P_NUM("id_settable", f >> 21 & 1);
}

static void shifts(void) {
    static volatile int cnt[] = { 0, 1, 7, 8, 15, 16, 31 }; int i; char n[40];
    for (i = 0; i < 7; i++) {
        int k = cnt[i];
        sprintf(n, "rot8_%d", k); printf("%s = %02x %02x\n", n, _rotl8(0x96, (unsigned char)k), _rotr8(0x96, (unsigned char)k));
        sprintf(n, "rot16_%d", k); printf("%s = %04x %04x\n", n, _rotl16(0x9631, (unsigned char)k), _rotr16(0x9631, (unsigned char)k));
        sprintf(n, "rot32_%d", k); printf("%s = %08x %08x\n", n, _rotl(u32b, k), _rotr(u32b, k));
        sprintf(n, "shift32_%d", k); printf("%s = %08x %08x %08x\n", n, u32a << k, u32a >> k, (unsigned)((int)u32a >> k));
        sprintf(n, "shift64_%d", k); printf("%s = %016llx %016llx %016llx\n", n, u64b << k, u64b >> k, (unsigned long long)((long long)u64a >> k));
    }
    HEX64("rotl64_33", _rotl64(u64b, cnt[6] + 2)); HEX64("rotr64_33", _rotr64(u64b, cnt[6] + 2)); HEX64("rotl64_64", _rotl64(u64b, 2 * (cnt[6] + 1)));
    HEX64("ll_lshift_40", __ll_lshift(u64b, cnt[3] + 32)); HEX64("ull_rshift_40", __ull_rshift(u64b, cnt[3] + 32)); HEX64("ll_rshift_40", (unsigned long long)__ll_rshift((long long)u64a, cnt[3] + 32));
    HEX64("ll_lshift_65", __ll_lshift(u64b, 2 * cnt[5] + 33)); // chỉ lấy 6 bit của số đếm
#ifdef _M_X64
    HEX64("shiftleft128_0", __shiftleft128(u64a, u64b, (unsigned char)cnt[0])); HEX64("shiftleft128_9", __shiftleft128(u64a, u64b, (unsigned char)(cnt[3] + 1)));
    HEX64("shiftright128_9", __shiftright128(u64a, u64b, (unsigned char)(cnt[3] + 1))); HEX64("shiftleft128_63", __shiftleft128(u64a, u64b, (unsigned char)(cnt[6] + 32)));
    HEX64("shiftleft128_65", __shiftleft128(u64a, u64b, (unsigned char)(cnt[6] + 34)));
#else
    P_SKIP("shiftleft128");
#endif
}

static void bits(void) {
    unsigned long k = 77; int r[4]; int i; static volatile unsigned v[] = { 0, 1, 0x80000000u, 0x00f0f000u, 0xffffffffu }; char n[40];
    int popcnt, lz, tz;
    __cpuid(r, 1); popcnt = r[2] >> 23 & 1;
    __cpuid(r, (int)0x80000000); lz = 0; if ((unsigned)r[0] >= 0x80000001u) { __cpuid(r, (int)0x80000001); lz = r[2] >> 5 & 1; }
    __cpuid(r, 0); tz = 0; if (r[0] >= 7) { __cpuidex(r, 7, 0); tz = r[1] >> 3 & 1; }
    for (i = 0; i < 5; i++) {
        unsigned char ok = _BitScanForward(&k, v[i]); sprintf(n, "bsf_%d", i); if (ok) printf("%s = 1,%lu\n", n, k); else printf("%s = 0\n", n);
        ok = _BitScanReverse(&k, v[i]); sprintf(n, "bsr_%d", i); if (ok) printf("%s = 1,%lu\n", n, k); else printf("%s = 0\n", n);
        if (popcnt) { sprintf(n, "popcnt_%d", i); printf("%s = %u %u\n", n, __popcnt(v[i]), __popcnt16((unsigned short)v[i])); }
        if (lz) { sprintf(n, "lzcnt_%d", i); printf("%s = %u %u\n", n, __lzcnt(v[i]), __lzcnt16((unsigned short)v[i])); }
        if (tz) { sprintf(n, "tzcnt_%d", i); P_NUM(n, _tzcnt_u32(v[i])); }
    }
    if (!popcnt) P_SKIP("popcnt"); if (!lz) P_SKIP("lzcnt"); if (!tz) P_SKIP("tzcnt");
#ifdef _M_X64
    if (_BitScanForward64(&k, 0x0010000000000000ull & u64b)) P_NUM("bsf64", k); else P_NUM("bsf64_none", 1);
    _BitScanReverse64(&k, u64b); P_NUM("bsr64", k); P_NUM("bsf64_zero", _BitScanForward64(&k, u64z));
    if (popcnt) P_NUM("popcnt64", __popcnt64(u64b));
    if (lz) { P_NUM("lzcnt64", __lzcnt64(u64b)); P_NUM("lzcnt64_0", __lzcnt64(u64z)); }
    if (tz) { P_NUM("tzcnt64", _tzcnt_u64(u64b)); P_NUM("tzcnt64_0", _tzcnt_u64(u64z)); }
#endif
    HEX32("bswap16", _byteswap_ushort(u16b)); HEX32("bswap32", _byteswap_ulong(u32b)); HEX64("bswap64", _byteswap_uint64(u64b));
    { long m[4] = { 0, 0, 0, 0 }; volatile long at = 69; // chỉ số vượt quá 32: trỏ sang ô nhớ sau
      P_NUM("bittest", _bittest(m, at)); P_NUM("bts", _bittestandset(m, at)); P_NUM("bts_again", _bittestandset(m, at)); P_HEX("bts_mem", m, 16);
      P_NUM("btc", _bittestandcomplement(m, at + 1)); P_NUM("btr", _bittestandreset(m, at)); P_HEX("btr_mem", m, 16);
      at = -3; P_NUM("bts_neg", _bittestandset(m + 2, at)); P_HEX("bts_neg_mem", m, 16); }
}

static void muldiv(void) {
    volatile int a = -7, b = 2, big = 0x7fffffff; volatile unsigned ub = 7;
    P_NUM("div_neg", a / b); P_NUM("mod_neg", a % b); P_NUM("div_negneg", a / -b); P_NUM("udiv", 0xffffffffu / ub); P_NUM("umod", 0xffffffffu % ub);
    HEX64("emul", (unsigned long long)__emul(a, big)); HEX64("emulu", __emulu(0xfffffff9u, (unsigned)big)); HEX32("imul_wrap", (unsigned)big * (unsigned)big);
    { volatile long long x = -1234567890123456789ll, y = 987654321; P_NUM("div64", x / y); P_NUM("mod64", x % y); P_NUM("mul64", (long long)((unsigned long long)x * (unsigned long long)y)); P_NUM("udiv64", (unsigned long long)x / (unsigned long long)y); }
    { volatile short s = -32768, t = 3; volatile signed char q = -128, w = 5; P_NUM("div16", s / t); P_NUM("mod16", s % t); P_NUM("div8", q / w); P_NUM("mod8", q % w); }
#ifdef _M_X64
    { long long hi; unsigned long long uhi, lo;
      lo = (unsigned long long)_mul128((long long)u64a, (long long)u64b, &hi); printf("mul128 = %016llx:%016llx\n", (unsigned long long)hi, lo);
      lo = _umul128(u64a, u64b, &uhi); printf("umul128 = %016llx:%016llx\n", uhi, lo);
      HEX64("mulh", (unsigned long long)__mulh((long long)u64a, (long long)u64b)); HEX64("umulh", __umulh(u64a, u64b)); }
#else
    P_SKIP("mul128");
#endif
}

static void crc(void) {
    int r[4]; __cpuid(r, 1);
    if (!(r[2] >> 20 & 1)) { P_SKIP("crc32"); return; }
    HEX32("crc8", _mm_crc32_u8(u32z, 0x61)); HEX32("crc16", _mm_crc32_u16(~u32z, u16b)); HEX32("crc32", _mm_crc32_u32(~u32z, u32b));
#ifdef _M_X64
    HEX64("crc64", _mm_crc32_u64(0xffffffffull, u64b));
#endif
    { const char *s = "123456789"; unsigned v = ~u32z; while (*s) v = _mm_crc32_u8(v, (unsigned char)*s++); HEX32("crc32c_check", ~v); }
}

static void interlocked(void) {
    __declspec(align(16)) static volatile LONG v; __declspec(align(16)) static volatile LONG64 q; static volatile SHORT s; static volatile CHAR b; static void *volatile p;
    v = 10;
    P_NUM("inc", InterlockedIncrement(&v)); P_NUM("dec", InterlockedDecrement(&v)); P_NUM("xadd", InterlockedExchangeAdd(&v, -20)); P_NUM("xadd_after", v); P_NUM("xchg", InterlockedExchange(&v, 0x55aa)); 
    P_NUM("and", InterlockedAnd(&v, 0xff)); P_NUM("or", InterlockedOr(&v, 0x100)); P_NUM("xor", InterlockedXor(&v, 0xfff)); P_NUM("xor_after", v);
    P_NUM("cas_fail", InterlockedCompareExchange(&v, 1, 2)); P_NUM("cas_fail_after", v); P_NUM("cas_ok", InterlockedCompareExchange(&v, 1, v)); P_NUM("cas_ok_after", v);
    v = 0x7fffffff; P_NUM("inc_wrap", InterlockedIncrement(&v));
    v = 5; P_NUM("bts", _interlockedbittestandset(&v, 3)); P_NUM("bts2", _interlockedbittestandset(&v, 3)); P_NUM("btr", _interlockedbittestandreset(&v, 0)); P_NUM("bts_after", v);
    s = 0x7fff; P_NUM("inc16", _InterlockedIncrement16(&s)); P_NUM("cas16", _InterlockedCompareExchange16(&s, 7, s)); P_NUM("cas16_after", s); P_NUM("xchg16", _InterlockedExchange16(&s, 9)); P_NUM("or16", _InterlockedOr16(&s, 0x70)); P_NUM("or16_after", s);
    b = 0x7f; P_NUM("xadd8", _InterlockedExchangeAdd8(&b, 1)); P_NUM("xadd8_after", b); P_NUM("cas8", _InterlockedCompareExchange8(&b, 3, b)); P_NUM("and8", _InterlockedAnd8(&b, 1)); P_NUM("and8_after", b);
    q = 0xffffffffll; P_NUM("inc64", InterlockedIncrement64(&q)); P_NUM("xadd64", InterlockedExchangeAdd64(&q, -1)); P_NUM("xadd64_after", q); P_NUM("cas64", InterlockedCompareExchange64(&q, 0x1122334455667788ll, 0xffffffffll)); P_NUM("cas64_after", q);
    P_NUM("cas64_fail", InterlockedCompareExchange64(&q, 0, 1)); P_NUM("and64", InterlockedAnd64(&q, 0xffff0000ffffll)); P_NUM("or64", InterlockedOr64(&q, 1ll << 62)); P_NUM("or64_after", q); P_NUM("xchg64", InterlockedExchange64(&q, -1));
    p = NULL; P_NUM("casptr", InterlockedCompareExchangePointer(&p, (void *)&v, NULL) == NULL); P_NUM("casptr_after", p == (void *)&v); P_NUM("xchgptr", InterlockedExchangePointer(&p, NULL) == (void *)&v);
}
static void cas128(void) {
#ifdef _M_X64
    __declspec(align(16)) static LONG64 m[2]; LONG64 cmp[2] = { 3, 4 }; int r[4];
    __cpuid(r, 1); if (!(r[2] >> 13 & 1)) { P_SKIP("cas128"); return; }
    m[0] = 1; m[1] = 2;
    P_NUM("fail", _InterlockedCompareExchange128(m, 9, 8, cmp)); printf("fail_cmp = %lld,%lld\n", cmp[0], cmp[1]); printf("fail_mem = %lld,%lld\n", m[0], m[1]);
    P_NUM("ok", _InterlockedCompareExchange128(m, 9, 8, cmp)); printf("ok_mem = %lld,%lld\n", m[0], m[1]);
    cmp[0] = 8; cmp[1] = 0; P_NUM("high_differs", _InterlockedCompareExchange128(m, 0, 0, cmp)); printf("high_cmp = %lld,%lld\n", cmp[0], cmp[1]);
#else
    P_SKIP("cas128");
#endif
}

typedef struct { volatile LONG *a; volatile LONG64 *q; int n; } Job;
static DWORD WINAPI hammer(void *arg) { Job *j = (Job *)arg; int i; for (i = 0; i < j->n; i++) { InterlockedIncrement(j->a); InterlockedExchangeAdd64(j->q, 3); } return 0; }
static void threads_run(const char *name, volatile LONG *a, volatile LONG64 *q) {
    HANDLE h[4]; Job j; int i, n = 0; char t[64]; DWORD w;
    j.a = a; j.q = q; j.n = 20000;
    for (i = 0; i < 4; i++) { h[n] = CreateThread(NULL, 0, hammer, &j, 0, NULL); if (h[n]) n++; }
    w = WaitForMultipleObjects((DWORD)n, h, TRUE, 20000); for (i = 0; i < n; i++) CloseHandle(h[i]);
    sprintf(t, "%s_wait", name); P_NUM(t, w); 
    { LONG x; LONG64 y; memcpy(&x, (const void *)a, 4); memcpy(&y, (const void *)q, 8); sprintf(t, "%s_sum32", name); P_NUM(t, x); sprintf(t, "%s_sum64", name); P_NUM(t, y); }
}
static void atomic_threads(void) {
    __declspec(align(64)) static unsigned char m[256];
    memset(m, 0, sizeof m); threads_run("aligned", (volatile LONG *)(m + 16), (volatile LONG64 *)(m + 32));
    memset(m, 0, sizeof m); threads_run("in_line", (volatile LONG *)(m + 17), (volatile LONG64 *)(m + 35)); // lệch hàng nhưng nằm gọn trong 16 byte
    memset(m, 0, sizeof m); threads_run("cross_line", (volatile LONG *)(m + 62), (volatile LONG64 *)(m + 124)); // vắt qua hai dòng đệm
}

static void unaligned(void) {
    unsigned char m[64]; int i; char n[32];
    for (i = 0; i < 64; i++) m[i] = (unsigned char)(i * 7 + 1);
    for (i = 1; i < 9; i += 3) {
        unsigned char *volatile p = m + i;
        sprintf(n, "load16_%d", i); HEX32(n, *(unsigned short UNALIGNED *)p); sprintf(n, "load32_%d", i); HEX32(n, *(unsigned UNALIGNED *)p); sprintf(n, "load64_%d", i); HEX64(n, *(unsigned long long UNALIGNED *)p);
        *(unsigned UNALIGNED *)(p + 20) += 0x01010101; *(unsigned long long UNALIGNED *)(p + 33) ^= ~0ull;
    }
    P_HEX("after_store", m, 64);
    { char *pg = (char *)VirtualAlloc(NULL, 8192, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE); // vắt qua hai trang
      if (pg) { char *volatile p = pg + 4093; *(unsigned long long UNALIGNED *)p = u64b; HEX64("cross_page", *(unsigned long long UNALIGNED *)p); P_HEX("cross_page_bytes", pg + 4092, 10); VirtualFree(pg, 0, MEM_RELEASE); } }
}

static void strings(void) { // REP MOVS, REP STOS, kể cả vùng chồng nhau
    unsigned char m[64]; int i;
    for (i = 0; i < 64; i++) m[i] = (unsigned char)i;
    __movsb(m + 3, m, 20); P_HEX("movsb_overlap3", m, 32);
    for (i = 0; i < 64; i++) m[i] = (unsigned char)i;
    __movsb(m + 1, m, 20); P_HEX("movsb_overlap1", m, 32);
    for (i = 0; i < 64; i++) m[i] = (unsigned char)i;
    __movsd((unsigned long *)(m + 4), (const unsigned long *)m, 6); P_HEX("movsd_overlap4", m, 32);
    for (i = 0; i < 64; i++) m[i] = (unsigned char)i;
    __movsd((unsigned long *)(m + 2), (const unsigned long *)m, 6); P_HEX("movsd_overlap2", m, 32);
    __stosb(m, 0xaa, 5); __stosw((unsigned short *)(m + 8), 0x1234, 3); __stosd((unsigned long *)(m + 16), 0xdeadbeef, 2); __stosb(m + 40, 0xbb, 0); P_HEX("stos", m, 48);
}

#ifdef _M_IX86 // MSVC x86 mới nhận __asm
static void x86_only(void) {
    unsigned f, r;
    __asm { mov eax, 0x0f } __asm { add al, 1 } __asm { pushfd } __asm { pop f } HEX32("add_af", f & 0x8d5);
    __asm { mov eax, 0x10 } __asm { sub al, 1 } __asm { pushfd } __asm { pop f } HEX32("sub_af", f & 0x8d5);
    __asm { mov eax, 0x7fffffff } __asm { inc eax } __asm { pushfd } __asm { pop f } HEX32("inc_overflow", f & 0x8d4);
    __asm { mov eax, 0x8f } __asm { add al, 0x9a } __asm { lahf } __asm { mov r, eax } HEX32("lahf", r & 0xffff);
    __asm { mov eax, 0x79 } __asm { add al, 0x35 } __asm { daa } __asm { mov r, eax } HEX32("daa", r & 0xff);
    __asm { mov eax, 0x35 } __asm { sub al, 0x47 } __asm { das } __asm { mov r, eax } HEX32("das", r & 0xff);
    __asm { mov eax, 0x0008 } __asm { add al, 9 } __asm { aaa } __asm { mov r, eax } HEX32("aaa", r & 0xffff);
    __asm { mov eax, 63 } __asm { aam } __asm { mov r, eax } HEX32("aam", r & 0xffff);
    __asm { mov eax, 0x0603 } __asm { aad } __asm { mov r, eax } HEX32("aad", r & 0xffff);
    __asm { stc } __asm { mov eax, 0x80000001 } __asm { rcr eax, 1 } __asm { mov r, eax } HEX32("rcr1", r);
    __asm { stc } __asm { mov eax, 0x80000001 } __asm { rcl eax, 5 } __asm { mov r, eax } HEX32("rcl5", r);
    __asm { mov eax, 0x12345678 } __asm { mov edx, 0x9abcdef0 } __asm { shld eax, edx, 12 } __asm { mov r, eax } HEX32("shld", r);
    __asm { mov eax, 0x12345678 } __asm { mov edx, 0x9abcdef0 } __asm { shrd eax, edx, 12 } __asm { mov r, eax } HEX32("shrd", r);
    __asm { mov eax, 5 } __asm { mov edx, 9 } __asm { xadd eax, edx } __asm { shl eax, 8 } __asm { or eax, edx } __asm { mov r, eax } HEX32("xadd", r);
    __asm { mov ax, cs } __asm { and eax, 0xffff } __asm { mov r, eax } HEX32("cs", r);
    __asm { mov ax, fs } __asm { and eax, 0xffff } __asm { mov r, eax } HEX32("fs", r);
    { double a = 3.0, b = -7.5, q; unsigned short sw; // x87 với kết quả đúng tuyệt đối
      __asm { fld b } __asm { fabs } __asm { fmul a } __asm { fstp q } printf("x87_mul = %.17g\n", q);
      __asm { fld a } __asm { fld b } __asm { fprem } __asm { fstp q } __asm { fstp st(0) } printf("x87_fprem = %.17g\n", q);
      __asm { fld a } __asm { fcomp b } __asm { fnstsw ax } __asm { mov sw, ax } HEX32("x87_fcom", sw & 0x4500);
      __asm { fld b } __asm { frndint } __asm { fstp q } printf("x87_rndint = %.17g\n", q);
      __asm { fldz } __asm { fxam } __asm { fnstsw ax } __asm { fstp st(0) } __asm { mov sw, ax } HEX32("x87_fxam_zero", sw & 0x4700);
      __asm { fnstcw sw } HEX32("x87_cw", sw); }
}
#else
static void x86_only(void) { P_SKIP("x86_only"); }
#endif

PROBE_MAIN({ "carry", carry }, { "cmps", cmps }, { "eflags", eflags }, { "shifts", shifts }, { "bits", bits }, { "muldiv", muldiv }, { "crc", crc }, { "interlocked", interlocked }, { "cas128", cas128 },
           { "atomic_threads", atomic_threads }, { "unaligned", unaligned }, { "strings", strings }, { "x86_only", x86_only })
