// Vài phép véc-tơ 128 bit dùng chung cho phim: cùng một mã chạy trên SSE2 và NEON. Phép cộng trừ nhân dịch so sánh viết thẳng bằng kiểu véc-tơ của GCC.
#pragma once
#include "vg.h"
#include <string.h>
typedef i16 W __attribute__((vector_size(16)));
typedef i32 V4 __attribute__((vector_size(16)));
typedef u8 B __attribute__((vector_size(16)));
#define VI static inline __attribute__((always_inline))
VI B ldb(const u8 *p) { B v; memcpy(&v, p, 16); return v; }
VI void stb(u8 *p, B v) { memcpy(p, &v, 16); }
VI W ldw(const i16 *p) { W v; memcpy(&v, p, 16); return v; }
VI void stw(i16 *p, W v) { memcpy(p, &v, 16); }
VI B ld8(const u8 *p) { u64 q; memcpy(&q, p, 8); return (B)(u64 __attribute__((vector_size(16)))){ q, 0 }; }
VI B ld4(const u8 *p) { u32 q; memcpy(&q, p, 4); return (B)(u32 __attribute__((vector_size(16)))){ q, 0, 0, 0 }; }
VI void st8(u8 *p, B v) { const u64 q = ((u64 __attribute__((vector_size(16))))v)[0]; memcpy(p, &q, 8); }
VI void st4(u8 *p, B v) { const u32 q = ((u32 __attribute__((vector_size(16))))v)[0]; memcpy(p, &q, 4); }
VI W dup(int v) { const i16 k = (i16)v; return (W){ k, k, k, k, k, k, k, k }; }
#ifdef __clang__ // clang (NDK của Android) không có __builtin_shuffle
#define SHUF8(a, b, ...) (B)__builtin_shufflevector((B)(a), (B)(b), __VA_ARGS__)
#else
#define SHUF8(a, b, ...) (B)__builtin_shuffle((B)(a), (B)(b), (B){ __VA_ARGS__ })
#endif
VI B zip8l(B a, B b) { return SHUF8(a, b, 0,16,1,17,2,18,3,19,4,20,5,21,6,22,7,23); }
VI B zip8h(B a, B b) { return SHUF8(a, b, 8,24,9,25,10,26,11,27,12,28,13,29,14,30,15,31); }
VI W zip16l(W a, W b) { return (W)SHUF8(a, b, 0,1,16,17,2,3,18,19,4,5,20,21,6,7,22,23); }
VI W zip16h(W a, W b) { return (W)SHUF8(a, b, 8,9,24,25,10,11,26,27,12,13,28,29,14,15,30,31); }
VI W zip32l(W a, W b) { return (W)SHUF8(a, b, 0,1,2,3,16,17,18,19,4,5,6,7,20,21,22,23); }
VI W zip32h(W a, W b) { return (W)SHUF8(a, b, 8,9,10,11,24,25,26,27,12,13,14,15,28,29,30,31); }
VI W zip64l(W a, W b) { return (W)SHUF8(a, b, 0,1,2,3,4,5,6,7,16,17,18,19,20,21,22,23); }
VI W zip64h(W a, W b) { return (W)SHUF8(a, b, 8,9,10,11,12,13,14,15,24,25,26,27,28,29,30,31); }
VI W wlo(B a) { return (W)zip8l(a, (B){ 0 }); }          // 8 byte thấp thành 8 số 16 bit
VI W whi(B a) { return (W)zip8h(a, (B){ 0 }); }
VI W ld8w(const u8 *p) { return wlo(ld8(p)); }
VI W sel(W m, W a, W b) { return (a & m) | (b & ~m); }    // m toàn bit 1: a
#if defined(__SSE2__)
#include <emmintrin.h>
VI B pack(W a, W b) { return (B)_mm_packus_epi16((__m128i)a, (__m128i)b); }  // kẹp về 0..255
VI W pack32(V4 a, V4 b) { return (W)_mm_packs_epi32((__m128i)a, (__m128i)b); }
VI B avgb(B a, B b) { return (B)_mm_avg_epu8((__m128i)a, (__m128i)b); }
VI W minw(W a, W b) { return (W)_mm_min_epi16((__m128i)a, (__m128i)b); }
VI W maxw(W a, W b) { return (W)_mm_max_epi16((__m128i)a, (__m128i)b); }
VI V4 maddl(W a, W b, int x, int y) { return (V4)_mm_madd_epi16((__m128i)zip16l(a, b), _mm_set1_epi32((int)((u32)(u16)x | (u32)y << 16))); } // a * x + b * y, 4 số đầu
VI V4 maddh(W a, W b, int x, int y) { return (V4)_mm_madd_epi16((__m128i)zip16h(a, b), _mm_set1_epi32((int)((u32)(u16)x | (u32)y << 16))); }
VI bool any(W m) { return _mm_movemask_epi8((__m128i)m); }
VI W mulhi(W a, int k) { return (W)_mm_mulhi_epi16((__m128i)a, _mm_set1_epi16((i16)k)); }
#else
#include <arm_neon.h>
VI B pack(W a, W b) { return (B)vcombine_u8(vqmovun_s16((int16x8_t)a), vqmovun_s16((int16x8_t)b)); }
VI W pack32(V4 a, V4 b) { return (W)vcombine_s16(vqmovn_s32((int32x4_t)a), vqmovn_s32((int32x4_t)b)); }
VI B avgb(B a, B b) { return (B)vrhaddq_u8((uint8x16_t)a, (uint8x16_t)b); }
VI W minw(W a, W b) { return (W)vminq_s16((int16x8_t)a, (int16x8_t)b); }
VI W maxw(W a, W b) { return (W)vmaxq_s16((int16x8_t)a, (int16x8_t)b); }
VI V4 maddl(W a, W b, int x, int y) { return (V4)vmlal_n_s16(vmull_n_s16(vget_low_s16((int16x8_t)a), (i16)x), vget_low_s16((int16x8_t)b), (i16)y); }
VI V4 maddh(W a, W b, int x, int y) { return (V4)vmlal_n_s16(vmull_n_s16(vget_high_s16((int16x8_t)a), (i16)x), vget_high_s16((int16x8_t)b), (i16)y); }
VI bool any(W m) { return vmaxvq_u32((uint32x4_t)m); }
VI W mulhi(W a, int k) { return (W)vuzp2q_s16(vreinterpretq_s16_s32(vmull_n_s16(vget_low_s16((int16x8_t)a), (i16)k)), vreinterpretq_s16_s32(vmull_n_s16(vget_high_s16((int16x8_t)a), (i16)k))); }
#endif
VI W absd(W a, W b) { return maxw(a - b, b - a); }
