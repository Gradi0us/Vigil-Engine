// AVX2 guard-page regression. Active lanes stay in the mapped page.
#include <windows.h>
#include <immintrin.h>
#include <stdio.h>
#include <intrin.h>
static __declspec(noinline) int check(int *p, unsigned mask) {
    int lanes[8], values[8], got[8];
    for(int i=0;i<8;i++){
        lanes[i]=(mask & (1u<<i))?-1:0;
        values[i]=100+i;
    }
    __m256i m=_mm256_loadu_si256((__m256i*)lanes);
    __m256i ix=_mm256_setr_epi32(0,1,2,3,4,5,6,7);
    __m256i q=_mm256_mask_i32gather_epi32(_mm256_set1_epi32(-77),p,ix,m,4);
    _mm256_storeu_si256((__m256i*)got,q);
    for(int i=0;i<8;i++)if(got[i]!=(lanes[i]?i+10:-77))return 1;
    q=_mm256_maskload_epi32(p,m);
    _mm256_storeu_si256((__m256i*)got,q);
    for(int i=0;i<8;i++)if(got[i]!=(lanes[i]?i+10:0))return 2;
    _mm256_maskstore_epi32(p,m,_mm256_loadu_si256((__m256i*)values));
    return 0;
}
int main(void) {
    int regs[4];
    __cpuidex(regs,7,0);
    if(!(regs[1]&32))return 4;
    SYSTEM_INFO sys;GetSystemInfo(&sys);
    DWORD page=sys.dwPageSize,old;
    char *base=(char*)VirtualAlloc(NULL,page*2,MEM_COMMIT|MEM_RESERVE,PAGE_READWRITE);
    if(!base||!VirtualProtect(base+page,page,PAGE_NOACCESS,&old))return 5;
    int runs=0;
    for(unsigned n=0;n<=8;n++) for(unsigned m=0;m<(1u<<n);m++){
        int *p=(int*)(base+page)-n;
        for(unsigned j=0;j<n;j++)p[j]=10+j;
        int e=check(p,m);
        if(e)return e;
        for(unsigned j=0;j<n;j++)if(p[j]!=(int)(j+((m>>j&1)?100:10)))return 3;
        runs++;
    }
    VirtualFree(base,0,MEM_RELEASE);
    printf("QA662 gather_mask_cases=%d\n",runs);
    return runs==511?0:6;
}
