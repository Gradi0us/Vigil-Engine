// cl /MT /O2 /arch:AVX2 ref683.c
#include <immintrin.h>
#include <stdint.h>
#include <stdio.h>
#include <intrin.h>

static __declspec(noinline) uint32_t convert(int mode) {
    uint32_t hash=2166136261u;
    const uint32_t edge[8]={0,0x80000000,0x387fffff,0x38800000,0x477ff000,0x48000000,0x7f800000,0xff800000};
    for (unsigned i=0; i<=8192; ++i) {
        uint32_t bits[8];
        uint16_t out[8];
        for (unsigned j=0; j<8; ++j) {
            unsigned k=i*8+j;
            bits[j]=i==8192 ? edge[j] : ((k&1)<<31) | ((113+(k/2)%30)<<23) |
                    (((k/60)&1023)<<13) | (4095+(k/180)%3);
        }
        __m256 x=_mm256_castsi256_ps(_mm256_loadu_si256((const __m256i*)bits));
        __m128i h;
        switch(mode) {
        case 0: h=_mm256_cvtps_ph(x,0); break;
        case 1: h=_mm256_cvtps_ph(x,1); break;
        case 2: h=_mm256_cvtps_ph(x,2); break;
        default:h=_mm256_cvtps_ph(x,3); break;
        }
        _mm_storeu_si128((__m128i*)out,h);
        for(int j=0;j<8;++j) hash=(hash^out[j])*16777619u;
    }
    return hash;
}
int main(void) {
    int regs[4]; __cpuid(regs,1);
    if(!(regs[2]&(1<<29))) return 2;
    for(int mode=0;mode<4;mode++) printf("QA683 mode=%d hash=%08x\n",mode,convert(mode));
    int values[32], indices[8]={-8,2,-1,0,7,-3,6,-7}, signs[8], result[8];
    for(int i=0;i<32;i++)values[i]=i*13;
    for(int m=0;m<256;m++) {
        for(int j=0;j<8;j++)signs[j]=(m&(1<<j))?INT32_MIN:INT32_MAX;
        __m256i y=_mm256_mask_i32gather_epi32(_mm256_set1_epi32(-1),values+12,
            _mm256_loadu_si256((__m256i*)indices),_mm256_loadu_si256((__m256i*)signs),4);
        _mm256_storeu_si256((__m256i*)result,y);
        for(int j=0;j<8;j++)if(result[j]!=(signs[j]<0?values[12+indices[j]]:-1))return 3;
    }
    puts("QA683 signed_gather=256");
    return 0;
}
