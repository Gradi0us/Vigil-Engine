// cl /O2 /MT /arch:AVX2 ref691.c
#include <windows.h>
#include <immintrin.h>
#include <stdint.h>
#include <stdio.h>
static __declspec(noinline) int check(char *guard,int n,int m) {
    long long iq[4], mq[4], oq[4];
    int id[4], md[4], od[4];
    for(int k=0;k<4;k++){
        iq[k]=id[k]=k<n?-k-1:k;
        mq[k]=(m>>k&1)?INT64_MIN:INT64_MAX;
        md[k]=(m>>k&1)?INT32_MIN:INT32_MAX;
    }
    int *d=(int*)guard;
    for(int j=0;j<4;j++)d[-1-j]=j+31;
    __m128i a=_mm256_mask_i64gather_epi32(_mm_set1_epi32(-11),d,
        _mm256_loadu_si256((const __m256i*)iq),_mm_loadu_si128((const __m128i*)md),4);
    _mm_storeu_si128((__m128i*)od,a);
    for(int j=0;j<4;j++)if(od[j]!=(md[j]<0?31+j:-11))return 1;
    long long *q=(long long*)guard;
    for(int j=0;j<4;j++)q[-1-j]=0x1234567800000000LL+j;
    __m256i b=_mm256_mask_i32gather_epi64(_mm256_set1_epi64x(-9),q,
        _mm_loadu_si128((const __m128i*)id),_mm256_loadu_si256((const __m256i*)mq),8);
    _mm256_storeu_si256((__m256i*)oq,b);
    for(int j=0;j<4;j++)if(oq[j]!=(mq[j]<0?0x1234567800000000LL+j:-9))return 2;
    return 0;
}
int main(void){
    SYSTEM_INFO info;GetSystemInfo(&info);
    DWORD size=info.dwPageSize, old;
    char *p=VirtualAlloc(NULL,size*2,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);
    if(!p||!VirtualProtect(p+size,size,PAGE_NOACCESS,&old))return 3;
    int total=0;
    for(int n=0;n<=4;n++)for(int m=0;m<(1<<n);m++){
        int e=check(p+size,n,m);
        if(e)return e;
        total+=2;
    }
    VirtualFree(p,0,MEM_RELEASE);
    printf("QA691 mixed_gather=%d\n",total);
    return total!=62;
}
