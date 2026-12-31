// cl /O2 /arch:AVX2 /MT ref687.c
#include <windows.h>
#include <immintrin.h>
#include <stdio.h>
#include <stdint.h>
static __declspec(noinline) int verify(long long *base,int count,int m,int wide) {
    long long indices[4],sign[4],out[4];
    int n=wide?4:2;
    for(int i=0;i<n;i++) {
        indices[i]=(i<count)?-1-i:i;
        sign[i]=(m&(1<<i))?INT64_MIN:INT64_MAX;
    }
    if(wide){
        __m256i r=_mm256_mask_i64gather_epi64(_mm256_set1_epi64x(-7),base,
            _mm256_loadu_si256((const __m256i*)indices),_mm256_loadu_si256((const __m256i*)sign),8);
        _mm256_storeu_si256((__m256i*)out,r);
    } else {
        __m128i r=_mm_mask_i64gather_epi64(_mm_set1_epi64x(-7),base,
            _mm_loadu_si128((const __m128i*)indices),_mm_loadu_si128((const __m128i*)sign),8);
        _mm_storeu_si128((__m128i*)out,r);
    }
    for(int i=0;i<n;i++)if(out[i]!=(sign[i]<0?0x1234567800000000LL+i:-7))return 1;
    return 0;
}
int main(void){
    SYSTEM_INFO s;GetSystemInfo(&s);
    DWORD page=s.dwPageSize,prev;
    char *p=VirtualAlloc(NULL,2*page,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);
    if(!p||!VirtualProtect(p+page,page,PAGE_NOACCESS,&prev))return 2;
    long long *base=(long long*)(p+page);
    for(int i=0;i<4;i++)base[-1-i]=0x1234567800000000LL+i;
    int total=0;
    for(int w=0;w<=1;w++)for(int n=0;n<=(w?4:2);n++)for(int m=0;m<(1<<n);m++){
        if(verify(base,n,m,w))return 3;
        total++;
    }
    VirtualFree(p,0,MEM_RELEASE);
    printf("QA687 signed_gather64=%d\n",total);
    return total!=38;
}
