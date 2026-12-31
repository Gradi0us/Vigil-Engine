// AVX, AVX2, FMA, F16C, BMI1, BMI2: chỉ chạy khi CPUID và hệ điều hành đều nói có, không thì bỏ qua.
#include "../probe.h"
#include <intrin.h>
#include <immintrin.h>

static int has_avx, has_avx2, has_fma, has_f16c, has_bmi1, has_bmi2, has_adx;
static void detect(void) {
    int r[4], top; __cpuid(r, 0); top = r[0]; __cpuid(r, 1);
    if ((r[2] >> 27 & 1) && (r[2] >> 28 & 1) && (_xgetbv(0) & 6) == 6) { has_avx = 1; has_fma = r[2] >> 12 & 1; has_f16c = r[2] >> 29 & 1; }
    if (top >= 7) { __cpuidex(r, 7, 0); has_avx2 = has_avx && (r[1] >> 5 & 1); has_bmi1 = r[1] >> 3 & 1; has_bmi2 = r[1] >> 8 & 1; has_adx = r[1] >> 19 & 1; }
}
static __m256i L(const void *volatile p) { return _mm256_loadu_si256((const __m256i *)p); }
static __m256 LF(const void *volatile p) { return _mm256_loadu_ps((const float *)p); }
static __m256d LD(const void *volatile p) { return _mm256_loadu_pd((const double *)p); }
#define VI(name, e) do { unsigned char m_[32]; _mm256_storeu_si256((__m256i *)m_, (e)); P_HEX(name, m_, 32); } while (0)
#define VF(name, e) VI(name, _mm256_castps_si256(e))
#define VD(name, e) VI(name, _mm256_castpd_si256(e))
#define XI(name, e) do { unsigned char m_[16]; _mm_storeu_si128((__m128i *)m_, (e)); P_HEX(name, m_, 16); } while (0)

static const float FA[8] = { 1.5f, -2.25f, 1e10f, -0.0f, 7, 8.5f, -9, 0.1f }, FB[8] = { 0.5f, 4, -3, 0, 7, -8.5f, 2, 3 };
static const double DA[4] = { 1.5, -1e100, 3, -4 }, DB[4] = { -0.25, 3, 3, 1 };
static unsigned char A8[32], B8[32];
static const int IX[8] = { 7, 0, 3, 3, -1, 5, 2, 1 }, MK[8] = { -1, 0, 0, -1, (int)0x80000000, 1, -5, 0 };
static void fill(void) { int i; for (i = 0; i < 32; i++) { A8[i] = (unsigned char)(i * 37 + 11); B8[i] = (unsigned char)(i * 91 + 200); } }

static void agree(void) { // IsProcessorFeaturePresent phải khớp với CPUID
    int r[4]; detect(); __cpuid(r, 1);
    P_NUM("sse2", (IsProcessorFeaturePresent(10) != 0) == (r[3] >> 26 & 1)); P_NUM("sse3", (IsProcessorFeaturePresent(13) != 0) == (r[2] & 1)); P_NUM("ssse3", (IsProcessorFeaturePresent(36) != 0) == (r[2] >> 9 & 1)); P_NUM("sse41", (IsProcessorFeaturePresent(37) != 0) == (r[2] >> 19 & 1)); P_NUM("sse42", (IsProcessorFeaturePresent(38) != 0) == (r[2] >> 20 & 1));
    P_NUM("avx", (IsProcessorFeaturePresent(39) != 0) == has_avx); P_NUM("avx2", (IsProcessorFeaturePresent(40) != 0) == has_avx2); P_NUM("cx16", IsProcessorFeaturePresent(14) != 0); P_NUM("rdtsc", IsProcessorFeaturePresent(8) != 0); P_NUM("nx", IsProcessorFeaturePresent(12) != 0); P_NUM("fastfail", IsProcessorFeaturePresent(23) != 0); P_NUM("arm_neon", IsProcessorFeaturePresent(19) != 0); P_NUM("unknown", IsProcessorFeaturePresent(1000));
}

static void avx1(void) {
    __m256 a, b; __m256d x, y; float m[8]; int i;
    detect(); fill(); if (!has_avx) { P_SKIP("avx"); return; }
    a = LF(FA); b = LF(FB); x = LD(DA); y = LD(DB);
    VF("addps", _mm256_add_ps(a, b)); VF("mulps", _mm256_mul_ps(a, b)); VF("divps", _mm256_div_ps(b, _mm256_set1_ps(3))); VF("minps", _mm256_min_ps(a, b)); VF("maxps", _mm256_max_ps(a, b)); VD("sqrtpd", _mm256_sqrt_pd(_mm256_mul_pd(x, x))); VF("haddps", _mm256_hadd_ps(a, b)); VD("hsubpd", _mm256_hsub_pd(x, y)); VF("addsubps", _mm256_addsub_ps(a, b)); VF("dpps", _mm256_dp_ps(a, b, 0xf5));
    VF("cmp_lt_oq", _mm256_cmp_ps(a, b, _CMP_LT_OQ)); VF("cmp_nlt_uq", _mm256_cmp_ps(a, b, _CMP_NLT_UQ)); VF("cmp_eq_uq", _mm256_cmp_ps(a, b, _CMP_EQ_UQ)); VF("cmp_true", _mm256_cmp_ps(a, b, _CMP_TRUE_UQ)); VF("cmp_false", _mm256_cmp_ps(a, b, _CMP_FALSE_OQ)); VF("cmp_nge", _mm256_cmp_ps(a, b, _CMP_NGE_US)); { __m256 n = _mm256_sub_ps(_mm256_set1_ps(1), _mm256_div_ps(_mm256_setzero_ps(), _mm256_setzero_ps())); VF("cmp_nan_neq_oq", _mm256_cmp_ps(n, a, _CMP_NEQ_OQ)); VF("cmp_nan_neq_uq", _mm256_cmp_ps(LF(FA), _mm256_sub_ps(_mm256_set1_ps(1), _mm256_div_ps(_mm256_setzero_ps(), _mm256_setzero_ps())), _CMP_NEQ_UQ)); }
    a = LF(FA); b = LF(FB); x = LD(DA); y = LD(DB);
    VF("shufps", _mm256_shuffle_ps(a, b, 0x8d)); VD("shufpd", _mm256_shuffle_pd(x, y, 0x6)); VF("unpackhi", _mm256_unpackhi_ps(a, b)); VF("permute2f128", _mm256_permute2f128_ps(a, b, 0x21)); VF("permute2f128_zero", _mm256_permute2f128_ps(a, b, 0x83)); VF("permilps", _mm256_permute_ps(a, 0x1b)); VF("permilpsv", _mm256_permutevar_ps(a, L(IX))); VD("permilpd", _mm256_permute_pd(x, 5)); { static const long long k[4] = { 2, 0, 0, 2 }; VD("permilpdv", _mm256_permutevar_pd(x, L(k))); }
    VF("blendps", _mm256_blend_ps(a, b, 0xa5)); VF("blendvps", _mm256_blendv_ps(a, b, _mm256_castsi256_ps(L(MK)))); VF("insertf128", _mm256_insertf128_ps(a, _mm256_castps256_ps128(b), 1)); XI("extractf128", _mm_castps_si128(_mm256_extractf128_ps(a, 1))); VF("broadcastss", _mm256_broadcast_ss(FA + 1)); VF("broadcastf128", _mm256_broadcast_ps((const __m128 *)(const void *)A8)); VF("movsldup", _mm256_moveldup_ps(a)); VD("movddup", _mm256_movedup_pd(x));
    VF("round_floor", _mm256_floor_ps(a)); VI("cvtps2dq", _mm256_cvtps_epi32(a)); VI("cvttps2dq", _mm256_cvttps_epi32(a)); VF("cvtdq2ps", _mm256_cvtepi32_ps(L(IX))); XI("cvtpd2ps", _mm_castps_si128(_mm256_cvtpd_ps(x))); VD("cvtps2pd", _mm256_cvtps_pd(_mm256_castps256_ps128(a))); XI("cvttpd2dq", _mm256_cvttpd_epi32(x));
    P_NUM("movmskps", _mm256_movemask_ps(LF(FA))); P_NUM("movmskpd", _mm256_movemask_pd(LD(DA))); P_NUM("vtestz", _mm256_testz_ps(LF(FA), LF(FB))); P_NUM("vtestc", _mm256_testc_ps(LF(FA), LF(FA))); P_NUM("vptestnzc", _mm256_testnzc_si256(L(A8), L(B8)));
    for (i = 0; i < 8; i++) m[i] = 9; _mm256_maskstore_ps(m, L(MK), LF(FA)); P_HEX("maskstore", m, 32); VF("maskload", _mm256_maskload_ps(FB, L(MK)));
    { __m256 t = LF(FA); __m128 lo = _mm_add_ps(_mm256_castps256_ps128(t), _mm_set1_ps(1)); VF("vex128_clears_high", _mm256_insertf128_ps(_mm256_castps128_ps256(lo), _mm_setzero_ps(), 1)); }
    { // Mặt nạ bằng 0 thì không được chạm bộ nhớ, dù địa chỉ hỏng
      char *pg = (char *)VirtualAlloc(NULL, 8192, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE); DWORD o; if (pg) { VirtualProtect(pg + 4096, 4096, PAGE_NOACCESS, &o); memset(pg, 0x3c, 4096); { static const int half[8] = { -1, -1, 0, 0, 0, 0, 0, 0 }; VF("maskload_fault_suppressed", _mm256_maskload_ps((float *)(pg + 4096 - 8), L(half))); } VirtualFree(pg, 0, MEM_RELEASE); } }
}

static void avx2(void) {
    __m256i a, b, x;
    detect(); fill(); if (!has_avx2) { P_SKIP("avx2"); return; }
#define R() a = L(A8); b = L(B8); x = L(IX)
#define T(name, e) R(); VI(name, e)
    x = _mm256_setzero_si256();
    T("paddb", _mm256_add_epi8(a, b)); T("paddsw", _mm256_adds_epi16(a, b)); T("psubusb", _mm256_subs_epu8(a, b)); T("pmullw", _mm256_mullo_epi16(a, b)); T("pmulld", _mm256_mullo_epi32(a, b)); T("pmulhrsw", _mm256_mulhrs_epi16(a, b)); T("pmaddubsw", _mm256_maddubs_epi16(a, b)); T("pmaddwd", _mm256_madd_epi16(a, b)); T("psadbw", _mm256_sad_epu8(a, b)); T("mpsadbw", _mm256_mpsadbw_epu8(a, b, 0x2b)); T("pmuludq", _mm256_mul_epu32(a, b)); T("pmuldq", _mm256_mul_epi32(a, b));
    T("pshufb", _mm256_shuffle_epi8(a, b)); T("palignr", _mm256_alignr_epi8(a, b, 6)); T("pshufd", _mm256_shuffle_epi32(a, 0x39)); T("pshufhw", _mm256_shufflehi_epi16(a, 0x1b)); T("packuswb", _mm256_packus_epi16(a, b)); T("packssdw", _mm256_packs_epi32(a, b)); T("punpcklbw", _mm256_unpacklo_epi8(a, b)); T("punpckhqdq", _mm256_unpackhi_epi64(a, b)); T("vpermd", _mm256_permutevar8x32_epi32(a, x)); T("vpermq", _mm256_permute4x64_epi64(a, 0x93)); T("vperm2i128", _mm256_permute2x128_si256(a, b, 0x12)); T("vpblendd", _mm256_blend_epi32(a, b, 0x96)); T("pblendw", _mm256_blend_epi16(a, b, 0x96)); T("pblendvb", _mm256_blendv_epi8(a, b, x));
    T("vpsllvd", _mm256_sllv_epi32(a, _mm256_and_si256(b, _mm256_set1_epi32(63)))); T("vpsrlvd", _mm256_srlv_epi32(a, _mm256_and_si256(b, _mm256_set1_epi32(63)))); T("vpsravd", _mm256_srav_epi32(a, _mm256_and_si256(b, _mm256_set1_epi32(63)))); T("vpsrlvd_neg", _mm256_srlv_epi32(a, x)); T("vpsllvq", _mm256_sllv_epi64(a, _mm256_and_si256(b, _mm256_set1_epi64x(127)))); T("psrlw_imm", _mm256_srli_epi16(a, 5)); T("psrad_cnt", _mm256_sra_epi32(a, _mm_cvtsi32_si128(9))); T("pslldq", _mm256_slli_si256(a, 3));
    T("vpbroadcastb", _mm256_broadcastb_epi8(_mm256_castsi256_si128(b))); T("vpbroadcastw", _mm256_broadcastw_epi16(_mm256_castsi256_si128(b))); T("vpbroadcastq", _mm256_broadcastq_epi64(_mm256_castsi256_si128(b))); T("vbroadcasti128", _mm256_broadcastsi128_si256(_mm256_castsi256_si128(b))); T("pmovzxbw", _mm256_cvtepu8_epi16(_mm256_castsi256_si128(a))); T("pmovsxbd", _mm256_cvtepi8_epi32(_mm256_castsi256_si128(b))); T("pmovsxwq", _mm256_cvtepi16_epi64(_mm256_castsi256_si128(b))); T("pmovzxdq", _mm256_cvtepu32_epi64(_mm256_castsi256_si128(a)));
    T("pcmpgtq", _mm256_cmpgt_epi64(a, b)); T("pcmpeqd", _mm256_cmpeq_epi32(a, _mm256_shuffle_epi32(a, 0xe0))); T("pabsd", _mm256_abs_epi32(a)); T("psignw", _mm256_sign_epi16(a, b)); T("pmaxsb", _mm256_max_epi8(a, b)); T("phaddd", _mm256_hadd_epi32(a, b)); T("inserti128", _mm256_inserti128_si256(a, _mm256_castsi256_si128(b), 0)); P_NUM("pmovmskb", _mm256_movemask_epi8(L(A8)));
    { static int t[16]; static double d[16]; static long long q[4] = { 3, -2, 8, 0 }; int i; for (i = 0; i < 16; i++) { t[i] = i * 111; d[i] = i * 1.25; }
      VI("vpgatherdd", _mm256_i32gather_epi32(t + 1, L(IX), 4)); VI("vpgatherdd_mask", _mm256_mask_i32gather_epi32(_mm256_set1_epi32(-7), t + 1, L(IX), L(MK), 4)); VD("vgatherqpd", _mm256_i64gather_pd(d + 2, L(q), 8)); VD("vgatherdpd", _mm256_i32gather_pd(d + 1, _mm_loadu_si128((const __m128i *)IX), 8)); XI("vpgatherqd", _mm256_i64gather_epi32(t + 2, L(q), 4)); }
    { int m[8]; memset(m, 0x11, 32); R(); _mm256_maskstore_epi32(m, L(MK), a); P_HEX("vpmaskmovd", m, 32); }
}

static void fma_f16c(void) {
    detect();
    if (has_fma) {
        __m256 a = LF(FA), b = LF(FB), c = _mm256_set1_ps(0.1f);
        VF("fmaddps", _mm256_fmadd_ps(a, b, c)); a = LF(FA); b = LF(FB); c = _mm256_set1_ps(0.1f); VF("fmsubps", _mm256_fmsub_ps(a, b, c)); a = LF(FA); b = LF(FB); c = _mm256_set1_ps(0.1f); VF("fnmaddps", _mm256_fnmadd_ps(a, b, c)); a = LF(FA); b = LF(FB); c = _mm256_set1_ps(0.1f); VF("fnmsubps", _mm256_fnmsub_ps(a, b, c)); a = LF(FA); b = LF(FB); c = _mm256_set1_ps(0.1f); VF("fmaddsubps", _mm256_fmaddsub_ps(a, b, c)); a = LF(FA); b = LF(FB); c = _mm256_set1_ps(0.1f); VF("fmsubaddps", _mm256_fmsubadd_ps(a, b, c));
        { __m256d x = LD(DA), y = LD(DB); VD("fmaddpd", _mm256_fmadd_pd(x, y, y)); }
        { __m128d e = _mm_set_pd(7, 1.0 + 1.0 / 134217728), r = _mm_fmsub_sd(e, e, _mm_set_sd(1.0)); XI("fmsubsd_single_round", _mm_castpd_si128(r)); }
        XI("fmaddss_upper", _mm_castps_si128(_mm_fmadd_ss(_mm_loadu_ps(FA), _mm_loadu_ps(FB), _mm_set1_ps(2))));
    } else P_SKIP("fma");
    if (has_f16c) {
        static const unsigned short h[8] = { 0x3c00, 0xc000, 0x7bff, 0x7c00, 0xfc00, 0x0001, 0x8000, 0x03ff }; static const float f[8] = { 65504, 65520, 1e-8f, 5.96e-8f, -0.0f, 0.333333f, 1e10f, -65519 };
        VF("ph2ps", _mm256_cvtph_ps(_mm_loadu_si128((const __m128i *)h))); XI("ps2ph_nearest", _mm256_cvtps_ph(LF(f), 0)); XI("ps2ph_down", _mm256_cvtps_ph(LF(f), 1)); XI("ps2ph_up", _mm256_cvtps_ph(LF(f), 2)); XI("ps2ph_zero", _mm256_cvtps_ph(LF(f), 3)); XI("ps2ph_128", _mm_cvtps_ph(_mm_loadu_ps(f), 4));
    } else P_SKIP("f16c");
}

static void bmi(void) {
    static volatile unsigned a = 0x00ff1234u, z = 0, m = 0xf0f0f0f0u, k; char n[32]; int i;
    detect();
    if (has_bmi1) {
        P_NUM("andn", _andn_u32(a, m)); P_NUM("blsi", _blsi_u32(a)); P_NUM("blsi_0", _blsi_u32(z)); P_NUM("blsr", _blsr_u32(a)); P_NUM("blsmsk", _blsmsk_u32(a)); P_NUM("blsmsk_0", _blsmsk_u32(z)); P_NUM("bextr", _bextr_u32(a, 4, 12)); P_NUM("bextr_over", _bextr_u32(a, 40, 8)); P_NUM("bextr_len0", _bextr_u32(a, 4, 0)); P_NUM("bextr_long", _bextr_u32(a, 8, 200));
    } else P_SKIP("bmi1");
    if (has_bmi2) {
        unsigned hi, lo;
        P_NUM("pdep", _pdep_u32(a, m)); P_NUM("pext", _pext_u32(a, m)); P_NUM("pdep_0", _pdep_u32(a, z)); for (i = 0; i < 3; i++) { static const unsigned c[3] = { 0, 9, 40 }; k = c[i]; sprintf(n, "bzhi_%u", c[i]); P_NUM(n, _bzhi_u32(m, k)); sprintf(n, "shlx_%u", c[i]); P_NUM(n, _shlx_u32(m, k)); sprintf(n, "shrx_%u", c[i]); P_NUM(n, _shrx_u32(m, k)); sprintf(n, "sarx_%u", c[i]); P_NUM(n, _sarx_i32((int)m, k)); }
        lo = _mulx_u32(m, a, &hi); printf("mulx = %08x:%08x\n", hi, lo); P_NUM("rorx", _rorx_u32(a, 13));
#ifdef _M_X64
        { volatile unsigned long long q = 0x0123456789abcdefull, w = 0xff00ff00ff00ff00ull; printf("pdep64 = %016llx\n", _pdep_u64(q, w)); printf("pext64 = %016llx\n", _pext_u64(q, w)); }
#endif
    } else P_SKIP("bmi2");
    if (has_adx) { unsigned r; unsigned char c = _addcarryx_u32(1, 0xffffffffu, z, &r); printf("adcx = %u,%08x\n", c, r); } else P_SKIP("adx");
}

PROBE_MAIN({ "agree", agree }, { "avx1", avx1 }, { "avx2", avx2 }, { "fma_f16c", fma_f16c }, { "bmi", bmi })
