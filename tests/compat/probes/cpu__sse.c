// SSE tới SSE4.2: xáo trộn, số nguyên bão hoà, so sánh, so chuỗi, AES, nhân không nhớ. In nguyên 16 byte kết quả.
#include "../probe.h"
#include <intrin.h>
#include <immintrin.h>

static __m128i L(const void *volatile p) { return _mm_loadu_si128((const __m128i *)p); } // volatile: trình dịch không tính sẵn được
static __m128 LF(const void *volatile p) { return _mm_loadu_ps((const float *)p); }
static __m128d LD(const void *volatile p) { return _mm_loadu_pd((const double *)p); }
#define VI(name, e) do { __m128i v_ = (e); P_HEX(name, &v_, 16); } while (0)
#define VF(name, e) VI(name, _mm_castps_si128(e))
#define VD(name, e) VI(name, _mm_castpd_si128(e))

static const unsigned char A8[16] = { 0, 1, 0x7f, 0x80, 0xff, 0xfe, 0x55, 0xaa, 9, 200, 100, 50, 0x81, 0x7e, 3, 0xf0 };
static const unsigned char B8[16] = { 1, 0xff, 0x7f, 0x80, 0x80, 2, 0xaa, 0x55, 10, 100, 200, 50, 0x82, 0x01, 0xfd, 0x0f };
static const short A16[8] = { 0, 1, -1, 32767, -32768, 1234, -1234, 256 }, B16[8] = { 1, -1, -1, 32767, -32768, -4321, 300, -256 };
static const int A32[4] = { 1, -1, 0x7fffffff, (int)0x80000000 }, B32[4] = { 70000, -70000, 2, -1 };
static const long long A64[2] = { 0x7fffffffffffffffll, -5 }, B64[2] = { 1, 0x100000003ll };
static const float FA[4] = { 1.5f, -2.25f, 1e10f, -0.0f }, FB[4] = { 0.5f, 4.0f, -3.0f, 0.0f };
static const double DA[2] = { 1.5, -1e100 }, DB[2] = { -0.25, 3.0 };
static int ecx1(void) { int r[4]; __cpuid(r, 1); return r[2]; }

static void int_arith(void) {
    __m128i a = L(A8), b = L(B8), c = L(A16), d = L(B16), e = L(A32), f = L(B32), g = L(A64), h = L(B64);
    VI("paddb", _mm_add_epi8(a, b)); VI("paddw", _mm_add_epi16(c, d)); VI("paddd", _mm_add_epi32(e, f)); VI("paddq", _mm_add_epi64(g, h));
    VI("psubb", _mm_sub_epi8(a, b)); VI("psubw", _mm_sub_epi16(c, d)); VI("psubd", _mm_sub_epi32(e, f)); VI("psubq", _mm_sub_epi64(g, h));
    VI("paddsb", _mm_adds_epi8(a, b)); VI("paddsw", _mm_adds_epi16(c, d)); VI("paddusb", _mm_adds_epu8(a, b)); VI("paddusw", _mm_adds_epu16(c, d));
    VI("psubsb", _mm_subs_epi8(a, b)); VI("psubsw", _mm_subs_epi16(c, d)); VI("psubusb", _mm_subs_epu8(a, b)); VI("psubusw", _mm_subs_epu16(c, d));
    VI("pmullw", _mm_mullo_epi16(c, d)); VI("pmulhw", _mm_mulhi_epi16(c, d)); VI("pmulhuw", _mm_mulhi_epu16(c, d)); VI("pmuludq", _mm_mul_epu32(e, f)); VI("pmaddwd", _mm_madd_epi16(c, d)); VI("pmaddwd_min", _mm_madd_epi16(_mm_set1_epi16(-32768), _mm_set1_epi16(-32768)));
    VI("psadbw", _mm_sad_epu8(a, b)); VI("pavgb", _mm_avg_epu8(a, b)); VI("pavgw", _mm_avg_epu16(c, d));
    VI("pminub", _mm_min_epu8(a, b)); VI("pmaxub", _mm_max_epu8(a, b)); VI("pminsw", _mm_min_epi16(c, d)); VI("pmaxsw", _mm_max_epi16(c, d));
    VI("pcmpeqb", _mm_cmpeq_epi8(a, b)); VI("pcmpgtb", _mm_cmpgt_epi8(a, b)); VI("pcmpeqw", _mm_cmpeq_epi16(c, d)); VI("pcmpgtw", _mm_cmpgt_epi16(c, d)); VI("pcmpeqd", _mm_cmpeq_epi32(e, f)); VI("pcmpgtd", _mm_cmpgt_epi32(e, f));
    P_NUM("pmovmskb", _mm_movemask_epi8(a));
}

static void int_shift(void) {
    static const int n[] = { 0, 1, 7, 15, 16, 31, 32, 63, 64, 200 }; int i; char t[32];
    __m128i a = L(A16);
    for (i = 0; i < 10; i++) {
        __m128i k = _mm_cvtsi32_si128(n[i]);
        sprintf(t, "psllw_%d", n[i]); VI(t, _mm_sll_epi16(a, k)); sprintf(t, "psrlw_%d", n[i]); VI(t, _mm_srl_epi16(a, k)); sprintf(t, "psraw_%d", n[i]); VI(t, _mm_sra_epi16(a, k));
        sprintf(t, "pslld_%d", n[i]); VI(t, _mm_sll_epi32(a, k)); sprintf(t, "psrld_%d", n[i]); VI(t, _mm_srl_epi32(a, k)); sprintf(t, "psrad_%d", n[i]); VI(t, _mm_sra_epi32(a, k));
        sprintf(t, "psllq_%d", n[i]); VI(t, _mm_sll_epi64(a, k)); sprintf(t, "psrlq_%d", n[i]); VI(t, _mm_srl_epi64(a, k));
    }
    VI("psllw_huge", _mm_sll_epi16(a, L(B64 + 0))); // số đếm 64 bit: chỉ nửa thấp được dùng
    { static const long long big[2] = { 0x100000001ll, 0 }; VI("psrad_64bit_count", _mm_sra_epi32(a, L(big))); }
    VI("pslldq_5", _mm_slli_si128(a, 5)); VI("psrldq_5", _mm_srli_si128(a, 5)); VI("psrldq_16", _mm_srli_si128(a, 16)); VI("psrad_imm40", _mm_srai_epi32(a, 40)); VI("psllw_imm16", _mm_slli_epi16(a, 16));
}

static void shuffle(void) {
    __m128i a = L(A8), b = L(B8), c = L(A16), d = L(B16);
    VI("punpcklbw", _mm_unpacklo_epi8(a, b)); VI("punpckhbw", _mm_unpackhi_epi8(a, b)); VI("punpcklwd", _mm_unpacklo_epi16(c, d)); VI("punpckhwd", _mm_unpackhi_epi16(c, d)); VI("punpckldq", _mm_unpacklo_epi32(c, d)); VI("punpckhdq", _mm_unpackhi_epi32(c, d)); VI("punpcklqdq", _mm_unpacklo_epi64(a, b)); VI("punpckhqdq", _mm_unpackhi_epi64(a, b));
    VI("pshufd", _mm_shuffle_epi32(a, 0x1b)); VI("pshuflw", _mm_shufflelo_epi16(a, 0x93)); VI("pshufhw", _mm_shufflehi_epi16(a, 0x4e)); VF("shufps", _mm_shuffle_ps(LF(FA), LF(FB), 0x8d)); VD("shufpd", _mm_shuffle_pd(LD(DA), LD(DB), 1));
    VI("packsswb", _mm_packs_epi16(c, d)); VI("packuswb", _mm_packus_epi16(c, d)); VI("packssdw", _mm_packs_epi32(L(A32), L(B32)));
    VI("pinsrw", _mm_insert_epi16(a, 0x1234, 5)); P_NUM("pextrw", _mm_extract_epi16(a, 1)); VF("movhlps", _mm_movehl_ps(LF(FA), LF(FB))); VF("movlhps", _mm_movelh_ps(LF(FA), LF(FB))); VF("unpcklps", _mm_unpacklo_ps(LF(FA), LF(FB))); VF("unpckhps", _mm_unpackhi_ps(LF(FA), LF(FB)));
    VI("movq", _mm_move_epi64(a)); VI("movd", _mm_cvtsi32_si128(A32[3])); P_NUM("movmskps", _mm_movemask_ps(LF(FA))); P_NUM("movmskpd", _mm_movemask_pd(LD(DA)));
    { unsigned char m[16]; memset(m, 0x11, 16); _mm_maskmoveu_si128(a, L(B8), (char *)m); P_HEX("maskmovdqu", m, 16); }
    { unsigned char m[16]; memset(m, 0x11, 16); _mm_storel_epi64((__m128i *)(m + 3), a); P_HEX("storel", m, 16); _mm_storeh_pd((double *)(m + 7), _mm_castsi128_pd(b)); P_HEX("storeh", m, 16); }
}

static void fp_basic(void) {
    __m128 a = LF(FA), b = LF(FB); __m128d x = LD(DA), y = LD(DB);
    VF("addps", _mm_add_ps(a, b)); VF("subps", _mm_sub_ps(a, b)); VF("mulps", _mm_mul_ps(a, b)); VF("minps", _mm_min_ps(a, b)); VF("maxps", _mm_max_ps(a, b)); VF("divss", _mm_div_ss(a, b)); VF("sqrtps", _mm_sqrt_ps(_mm_andnot_ps(_mm_set1_ps(-0.0f), a)));
    VD("addpd", _mm_add_pd(x, y)); VD("mulpd", _mm_mul_pd(x, y)); VD("divpd", _mm_div_pd(x, y)); VD("sqrtsd", _mm_sqrt_sd(x, _mm_set1_pd(2.0))); VF("addss", _mm_add_ss(a, b)); VD("mulsd", _mm_mul_sd(x, y));
    VF("cmpltps", _mm_cmplt_ps(a, b)); VF("cmpleps", _mm_cmple_ps(a, b)); VF("cmpeqps", _mm_cmpeq_ps(a, b)); VF("cmpneqps", _mm_cmpneq_ps(a, b)); VF("cmpnltps", _mm_cmpnlt_ps(a, b)); VF("cmpordps", _mm_cmpord_ps(a, b)); VD("cmpgtpd", _mm_cmpgt_pd(x, y)); VD("cmpunordsd", _mm_cmpunord_sd(x, y));
    VF("cvtdq2ps", _mm_cvtepi32_ps(L(A32))); VI("cvtps2dq", _mm_cvtps_epi32(a)); VI("cvttps2dq", _mm_cvttps_epi32(a)); VD("cvtps2pd", _mm_cvtps_pd(a)); VF("cvtpd2ps", _mm_cvtpd_ps(x)); VD("cvtdq2pd", _mm_cvtepi32_pd(L(A32))); VI("cvtpd2dq", _mm_cvtpd_epi32(x)); VI("cvttpd2dq", _mm_cvttpd_epi32(x));
    { __m128 r = _mm_rcp_ps(_mm_set_ps(3.0f, -7.0f, 0.1f, 1000.0f)); float v[4], w[4] = { 1000.0f, 0.1f, -7.0f, 3.0f }; int i, ok = 1; _mm_storeu_ps(v, r); for (i = 0; i < 4; i++) if (v[i] * w[i] < 0.999f || v[i] * w[i] > 1.001f) ok = 0; P_NUM("rcpps_close", ok); }
    { __m128 r = _mm_rsqrt_ps(_mm_set_ps(4.0f, 9.0f, 2.0f, 1e-10f)); float v[4], w[4] = { 1e-10f, 2.0f, 9.0f, 4.0f }; int i, ok = 1; _mm_storeu_ps(v, r); for (i = 0; i < 4; i++) if (v[i] * v[i] * w[i] < 0.998f || v[i] * v[i] * w[i] > 1.002f) ok = 0; P_NUM("rsqrtps_close", ok); }
    { static const float z[4] = { 0.0f, -0.0f, 1.0f, 1.0f }; VF("rcp_zero", _mm_shuffle_ps(_mm_rcp_ps(LF(z)), _mm_setzero_ps(), 0x04)); VF("rsqrt_zero", _mm_shuffle_ps(_mm_rsqrt_ps(LF(z)), _mm_setzero_ps(), 0x04)); }
}

static void sse3(void) {
    __m128 a = LF(FA), b = LF(FB); __m128d x = LD(DA), y = LD(DB); __m128i p = L(A8), q = L(B8), c = L(A16), d = L(B16);
    int f = ecx1();
    if (!(f & 1)) { P_SKIP("sse3"); return; }
    VF("haddps", _mm_hadd_ps(a, b)); VF("hsubps", _mm_hsub_ps(a, b)); VD("haddpd", _mm_hadd_pd(x, y)); VF("addsubps", _mm_addsub_ps(a, b)); VD("addsubpd", _mm_addsub_pd(x, y)); VF("movsldup", _mm_moveldup_ps(a)); VF("movshdup", _mm_movehdup_ps(a)); VD("movddup", _mm_movedup_pd(x)); VI("lddqu", _mm_lddqu_si128((const __m128i *)A8));
    if (!(f >> 9 & 1)) { P_SKIP("ssse3"); return; }
    VI("pshufb", _mm_shuffle_epi8(p, q)); VI("palignr_5", _mm_alignr_epi8(p, q, 5)); VI("palignr_20", _mm_alignr_epi8(p, q, 20)); VI("palignr_40", _mm_alignr_epi8(p, q, 40));
    VI("phaddw", _mm_hadd_epi16(c, d)); VI("phaddsw", _mm_hadds_epi16(c, d)); VI("phaddd", _mm_hadd_epi32(L(A32), L(B32))); VI("phsubw", _mm_hsub_epi16(c, d)); VI("phsubsw", _mm_hsubs_epi16(c, d)); VI("phsubd", _mm_hsub_epi32(L(A32), L(B32)));
    VI("pmaddubsw", _mm_maddubs_epi16(p, q)); VI("pmulhrsw", _mm_mulhrs_epi16(c, d)); VI("psignb", _mm_sign_epi8(p, q)); VI("psignw", _mm_sign_epi16(c, d)); VI("psignd", _mm_sign_epi32(L(A32), L(B32))); VI("pabsb", _mm_abs_epi8(p)); VI("pabsw", _mm_abs_epi16(c)); VI("pabsd", _mm_abs_epi32(L(A32)));
}

static void sse41(void) {
    __m128 a = LF(FA), b = LF(FB); __m128d x = LD(DA), y = LD(DB); __m128i p = L(A8), q = L(B8), c = L(A16), d = L(B16), e = L(A32), g = L(B32);
    if (!(ecx1() >> 19 & 1)) { P_SKIP("sse41"); return; }
    VI("pblendvb", _mm_blendv_epi8(p, q, c)); VF("blendvps", _mm_blendv_ps(a, b, _mm_castsi128_ps(e))); VD("blendvpd", _mm_blendv_pd(x, y, _mm_castsi128_pd(L(A64)))); VI("pblendw", _mm_blend_epi16(c, d, 0x5a)); VF("blendps", _mm_blend_ps(a, b, 6)); VD("blendpd", _mm_blend_pd(x, y, 2));
    VI("pmulld", _mm_mullo_epi32(e, g)); VI("pmuldq", _mm_mul_epi32(e, g)); VI("pminsb", _mm_min_epi8(p, q)); VI("pmaxsb", _mm_max_epi8(p, q)); VI("pminuw", _mm_min_epu16(c, d)); VI("pmaxuw", _mm_max_epu16(c, d)); VI("pminsd", _mm_min_epi32(e, g)); VI("pmaxsd", _mm_max_epi32(e, g)); VI("pminud", _mm_min_epu32(e, g)); VI("pmaxud", _mm_max_epu32(e, g));
    VI("packusdw", _mm_packus_epi32(e, g)); VI("pcmpeqq", _mm_cmpeq_epi64(L(A64), _mm_set1_epi64x(-5))); VI("phminposuw", _mm_minpos_epu16(d)); VI("mpsadbw_0", _mm_mpsadbw_epu8(p, q, 0)); VI("mpsadbw_7", _mm_mpsadbw_epu8(p, q, 7));
    VI("pmovsxbw", _mm_cvtepi8_epi16(p)); VI("pmovsxbd", _mm_cvtepi8_epi32(p)); VI("pmovsxbq", _mm_cvtepi8_epi64(p)); VI("pmovsxwd", _mm_cvtepi16_epi32(c)); VI("pmovsxwq", _mm_cvtepi16_epi64(c)); VI("pmovsxdq", _mm_cvtepi32_epi64(e)); VI("pmovzxbw", _mm_cvtepu8_epi16(p)); VI("pmovzxbd", _mm_cvtepu8_epi32(p)); VI("pmovzxbq", _mm_cvtepu8_epi64(p)); VI("pmovzxwd", _mm_cvtepu16_epi32(c)); VI("pmovzxwq", _mm_cvtepu16_epi64(c)); VI("pmovzxdq", _mm_cvtepu32_epi64(e));
    VI("pinsrb", _mm_insert_epi8(p, 0x77, 9)); VI("pinsrd", _mm_insert_epi32(p, 0x12345678, 2)); P_NUM("pextrb", _mm_extract_epi8(p, 4)); P_NUM("pextrd", _mm_extract_epi32(e, 3)); P_NUM("extractps", _mm_extract_ps(a, 1)); VF("insertps", _mm_insert_ps(a, b, 0x98)); VF("insertps_zero", _mm_insert_ps(a, b, 0x4f));
#ifdef _M_X64
    VI("pinsrq", _mm_insert_epi64(p, 0x1122334455667788ll, 1)); P_NUM("pextrq", _mm_extract_epi64(L(A64), 0));
#endif
    VF("dpps_ff", _mm_dp_ps(a, b, 0xff)); VF("dpps_7a", _mm_dp_ps(a, b, 0x7a)); VD("dppd_31", _mm_dp_pd(x, y, 0x31));
    P_NUM("ptest_z", _mm_testz_si128(p, q)); P_NUM("ptest_c", _mm_testc_si128(p, p)); P_NUM("ptest_nzc", _mm_testnzc_si128(p, q)); P_NUM("ptest_zero", _mm_testz_si128(_mm_setzero_si128(), p));
    { static const float r[4] = { 0.5f, 1.5f, -0.5f, -2.5f }; __m128 v = LF(r); VF("round_nearest", _mm_round_ps(v, 0)); VF("round_down", _mm_round_ps(v, 1)); VF("round_up", _mm_round_ps(v, 2)); VF("round_zero", _mm_round_ps(v, 3)); VF("round_cur", _mm_round_ps(v, 4)); VD("floor_sd", _mm_floor_sd(x, y)); VD("ceil_pd", _mm_ceil_pd(y)); }
}

// So chuỗi SSE4.2: mỗi chế độ in chỉ số, mặt nạ và năm cờ
static void str_cmp(void) {
    static const char s1[17] = "aeiouAEIOU\0xyzab", s2[17] = "Hello, World\0ooo", rng[17] = "azAZ\0\0\0\0\0\0\0\0\0\0\0", sub[17] = "World\0\0\0\0\0\0\0\0\0\0\0";
    static const wchar_t w1[9] = L"abc\x4e00z\0\0\0", w2[9] = L"x\x4e00zabcz";
    __m128i a = L(s1), b = L(s2), r = L(rng), u = L(sub), x = L(w1), y = L(w2);
    if (!(ecx1() >> 20 & 1)) { P_SKIP("sse42"); return; }
    VI("pcmpgtq", _mm_cmpgt_epi64(L(A64), L(B64)));
#define IS(name, p, q, m) do { printf("%s = %d c%d z%d s%d o%d a%d\n", name, _mm_cmpistri(p, q, m), _mm_cmpistrc(p, q, m), _mm_cmpistrz(p, q, m), _mm_cmpistrs(p, q, m), _mm_cmpistro(p, q, m), _mm_cmpistra(p, q, m)); } while (0)
#define ES(name, p, n, q, k, m) do { printf("%s = %d c%d z%d s%d o%d a%d\n", name, _mm_cmpestri(p, n, q, k, m), _mm_cmpestrc(p, n, q, k, m), _mm_cmpestrz(p, n, q, k, m), _mm_cmpestrs(p, n, q, k, m), _mm_cmpestro(p, n, q, k, m), _mm_cmpestra(p, n, q, k, m)); } while (0)
    IS("i_any", a, b, 0x00); IS("i_any_msb", a, b, 0x40); IS("i_any_neg", a, b, 0x10); IS("i_any_maskneg", a, b, 0x30); IS("i_range", r, b, 0x04); IS("i_range_neg", r, b, 0x14); IS("i_each", b, b, 0x08); IS("i_each_neg", a, b, 0x18); IS("i_each_maskneg", a, b, 0x38); IS("i_ordered", u, b, 0x0c); IS("i_ordered_sb", u, b, 0x0e);
    IS("i_w_any", x, y, 0x01); IS("i_w_range", x, y, 0x05); IS("i_w_each", x, y, 0x09); IS("i_w_ordered", x, y, 0x0d); IS("i_sw_range", x, y, 0x07); IS("i_empty", _mm_setzero_si128(), b, 0x0c); IS("i_empty_both", _mm_setzero_si128(), _mm_setzero_si128(), 0x08);
    ES("e_any", a, 5, b, 12, 0x00); ES("e_each", a, 16, b, 16, 0x18); ES("e_ordered", u, 5, b, 12, 0x0c); ES("e_len0", u, 0, b, 12, 0x0c); ES("e_neglen", a, -3, b, -40, 0x00); ES("e_big", a, 100, b, 100, 0x00); ES("e_w", x, 3, y, 8, 0x0d); ES("e_msb", u, 1, b, 16, 0x40);
    VI("istrm_bits", _mm_cmpistrm(a, b, 0x00)); VI("istrm_bytes", _mm_cmpistrm(a, b, 0x40)); VI("istrm_words", _mm_cmpistrm(x, y, 0x41)); VI("istrm_ordered", _mm_cmpistrm(u, b, 0x4c)); VI("estrm_each", _mm_cmpestrm(a, 7, b, 9, 0x58)); VI("estrm_w", _mm_cmpestrm(x, 4, y, 6, 0x09));
}

static void crypto(void) {
    __m128i p = L(A8), q = L(B8); int f = ecx1();
    if (f >> 25 & 1) { VI("aesenc", _mm_aesenc_si128(p, q)); VI("aesenclast", _mm_aesenclast_si128(p, q)); VI("aesdec", _mm_aesdec_si128(p, q)); VI("aesdeclast", _mm_aesdeclast_si128(p, q)); VI("aesimc", _mm_aesimc_si128(p)); VI("aeskeygen", _mm_aeskeygenassist_si128(p, 0x1b)); } else P_SKIP("aes");
    if (f >> 1 & 1) { VI("clmul_00", _mm_clmulepi64_si128(p, q, 0x00)); VI("clmul_01", _mm_clmulepi64_si128(p, q, 0x01)); VI("clmul_10", _mm_clmulepi64_si128(p, q, 0x10)); VI("clmul_11", _mm_clmulepi64_si128(p, q, 0x11)); } else P_SKIP("pclmul");
    { int r[4]; __cpuid(r, 0); if (r[0] >= 7) { __cpuidex(r, 7, 0); } else r[1] = 0;
      if (r[1] >> 29 & 1) { VI("sha1rnds4", _mm_sha1rnds4_epu32(p, q, 1)); VI("sha1nexte", _mm_sha1nexte_epu32(p, q)); VI("sha1msg1", _mm_sha1msg1_epu32(p, q)); VI("sha1msg2", _mm_sha1msg2_epu32(p, q)); VI("sha256rnds2", _mm_sha256rnds2_epu32(p, q, L(A32))); VI("sha256msg1", _mm_sha256msg1_epu32(p, q)); VI("sha256msg2", _mm_sha256msg2_epu32(p, q)); } else P_SKIP("sha"); }
}

PROBE_MAIN({ "int_arith", int_arith }, { "int_shift", int_shift }, { "shuffle", shuffle }, { "fp_basic", fp_basic }, { "sse3", sse3 }, { "sse41", sse41 }, { "str_cmp", str_cmp }, { "crypto", crypto })
