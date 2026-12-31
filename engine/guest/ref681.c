// cl /O2 /MT /arch:AVX2 ref681.c
#include <windows.h>
#include <immintrin.h>
#include <stdio.h>
#include <stdint.h>

static __declspec(noinline) int test64(long long *p, unsigned mask, int wide) {
    long long signs[4], src[4], dst[4];
    int lanes = wide ? 4 : 2;
    for (int j=0; j<4; ++j) {
        signs[j] = (mask & (1u<<j)) ? INT64_MIN : INT64_MAX;
        src[j] = 0x1234567800000000LL + j;
    }
    if (wide) {
        __m256i m = _mm256_loadu_si256((const __m256i*)signs);
        _mm256_storeu_si256((__m256i*)dst, _mm256_maskload_epi64(p,m));
        _mm256_maskstore_epi64(p,m,_mm256_loadu_si256((const __m256i*)src));
    } else {
        __m128i m = _mm_loadu_si128((const __m128i*)signs);
        _mm_storeu_si128((__m128i*)dst, _mm_maskload_epi64(p,m));
        _mm_maskstore_epi64(p,m,_mm_loadu_si128((const __m128i*)src));
    }
    for (int j=0; j<lanes; ++j)
        if (dst[j] != (signs[j]<0 ? 31+j : 0)) return 1;
    return 0;
}
int main(void) {
    SYSTEM_INFO info;
    GetSystemInfo(&info);
    DWORD size=info.dwPageSize, old;
    char *base=VirtualAlloc(NULL,2*size,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);
    if (!base || !VirtualProtect(base+size,size,PAGE_NOACCESS,&old)) return 2;
    int runs=0;
    for (int w=0; w<=1; ++w)
        for (int n=0; n<=(w?4:2); ++n)
            for (unsigned m=0; m<(1u<<n); ++m) {
                long long *p=(long long*)(base+size)-n;
                for (int j=0;j<n;++j) p[j]=31+j;
                if (test64(p,m,w)) return 3;
                for (int j=0;j<n;++j)
                    if (p[j] != ((m>>j&1)?0x1234567800000000LL+j:31+j)) return 4;
                ++runs;
            }
    VirtualFree(base,0,MEM_RELEASE);
    printf("QA681 mask64=%d\n",runs);
    return runs==38?0:5;
}
