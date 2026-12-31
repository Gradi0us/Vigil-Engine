#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <intrin.h>
#include <immintrin.h>
#include <stdint.h>
#include <stdio.h>

enum { STEPS=250000, LANES=8, BLOCKS=4 };
// M?i n?a YMM c? c?a s? MPSADBW ri?ng. ??i chi?u v?i ph?p t?nh v? h??ng.
static bool matches_sad(const uint8_t *a,const uint8_t *b,const uint16_t *out,int imm){
    for(int j=0;j<8;j++){
        int sum=0;
        for(int k=0;k<4;k++){
            int x=a[(imm&4)+j+k]-b[4*(imm&3)+k];
            sum+=x<0?-x:x;
        }
        if(out[j]!=sum)return false;
    }
    return true;
}
template<int Imm> static bool verify_sad(const uint8_t *a,const uint8_t *b){
    uint16_t out[16];
    __m128i x=_mm_loadu_si128((const __m128i*)a),y=_mm_loadu_si128((const __m128i*)b);
    x=_mm_mpsadbw_epu8(x,y,Imm&7);
    _mm_storeu_si128((__m128i*)out,x);
    if(!matches_sad(a,b,out,Imm))return false;
    y=_mm_mpsadbw_epu8(y,_mm_loadu_si128((const __m128i*)a),Imm&7);
    _mm_storeu_si128((__m128i*)out,y);
    if(!matches_sad(b,a,out,Imm))return false;
#ifdef SIMD655
    __m256i l=_mm256_loadu_si256((const __m256i*)a),r=_mm256_loadu_si256((const __m256i*)b);
    l=_mm256_mpsadbw_epu8(l,r,Imm);
    _mm256_storeu_si256((__m256i*)out,l);
    if(!matches_sad(a,b,out,Imm)||!matches_sad(a+16,b+16,out+8,Imm>>3))return false;
#endif
    return true;
}
#ifdef SIMD655
extern "C" bool vex_test(){
#else
static bool sse_test(){
#endif
    uint8_t a[32],b[32];
    for(unsigned t=0;t<256;t++){
        for(unsigned i=0;i<32;i++){
            a[i]=(uint8_t)(t*17+i*73);b[i]=(uint8_t)(t*89-i*67);
        }
        if(!verify_sad<0>(a,b)||!verify_sad<49>(a,b)||!verify_sad<26>(a,b)||!verify_sad<43>(a,b)||
           !verify_sad<20>(a,b)||!verify_sad<13>(a,b)||!verify_sad<38>(a,b)||!verify_sad<63>(a,b))return false;
        uint16_t values[8],out[8];
        for(unsigned i=0;i<8;i++)values[i]=0xffff;
        values[t%8]=values[(t/8)%8]=(uint16_t)t;
        if(t==255)values[7]=0xffff;
        __m128i v=_mm_loadu_si128((const __m128i*)values);
        v=_mm_minpos_epu16(v);
        _mm_storeu_si128((__m128i*)out,v);
        unsigned idx=0;
        for(unsigned i=1;i<8;i++)if(values[i]<values[idx])idx=i;
        if(out[0]!=values[idx]||out[1]!=idx)return false;
        for(unsigned i=2;i<8;i++)if(out[i])return false;
    }
    return true;
}
#ifdef SIMD655
extern "C" void sad_bench(uint8_t *data,int n){
    __m256i a=_mm256_loadu_si256((const __m256i*)data);
    __m256i b=_mm256_loadu_si256((const __m256i*)(data+32));
    for(int i=0;i<n;i++){
        a=_mm256_mpsadbw_epu8(a,b,43);
        b=_mm256_mpsadbw_epu8(b,a,20);
    }
    _mm256_storeu_si256((__m256i*)data,a);
}
extern "C" void avx_run(uint32_t *out, int steps) {
    __m256i v=_mm256_loadu_si256((const __m256i*)out);
    const __m256i k=_mm256_set1_epi32(17);
    for(int i=0;i<steps;i++) {
        v=_mm256_add_epi32(v,k);
        v=_mm256_xor_si256(v,_mm256_srli_epi32(v,7));
        v=_mm256_mullo_epi32(v,k);
    }
    _mm256_storeu_si256((__m256i*)out,v);
}
#else
extern "C" void avx_run(uint32_t *,int);
extern "C" bool vex_test();
extern "C" void sad_bench(uint8_t *,int);
static LARGE_INTEGER freq;
static LONGLONG now(){
    LARGE_INTEGER t; QueryPerformanceCounter(&t); return t.QuadPart;
}
static void elapsed(const char* name,LONGLONG start) {
    printf("TIME655 %s us=%lld\n",name,(now()-start)*1000000/freq.QuadPart);
}
static volatile LONG tickets;
static unsigned long long sums[BLOCKS];
static HANDLE gate;
static DWORD WINAPI worker(void *arg){
    if(WaitForSingleObject(gate,10000)!=WAIT_OBJECT_0)return 1;
    unsigned long long sum=0;
    for(int i=0;i<STEPS;i++)sum+=InterlockedIncrement(&tickets);
    sums[(ULONG_PTR)arg]=sum;
    return 0;
}
static bool atomic_test(){
    HANDLE th[BLOCKS];
    gate=CreateEventW(NULL,TRUE,FALSE,NULL);
    if(!gate)return false;
    for(int i=0;i<BLOCKS;i++) {
        th[i]=CreateThread(NULL,0,worker,(void*)(ULONG_PTR)i,0,NULL);
        if(!th[i])return false;
    }
    LONGLONG start=now();
    if(!SetEvent(gate)||WaitForMultipleObjects(BLOCKS,th,TRUE,60000)!=WAIT_OBJECT_0)return false;
    elapsed("lock",start);
    unsigned long long sum=0,n=STEPS*BLOCKS;
    for(int i=0;i<BLOCKS;i++){
        DWORD status=1;
        if(!GetExitCodeThread(th[i],&status)||status)return false;
        sum+=sums[i]; CloseHandle(th[i]);
    }
    CloseHandle(gate);
    if(tickets!=STEPS*BLOCKS||sum!=n*(n+1)/2)return false;
    printf("QA655 lock=%ld sum=%llu\n",tickets,sum);
    return true;
}
// Dùng biến volatile để nhận biết lần trở về từ RtlRestoreContext.
static volatile unsigned phase;
static CONTEXT saved;
__declspec(noinline) static bool context_test(){
    LONGLONG start=now();
    for(unsigned i=0;i<100000;i++){
        phase=0;
        RtlCaptureContext(&saved);
        if(!saved.Rip||!saved.Rsp)return false;
        if(!phase){phase=1;RtlRestoreContext(&saved,NULL);}
        if(phase!=1)return false;
    }
    elapsed("context",start);
    puts("QA655 context=100000");
    return true;
}
static bool has_avx2(){
    int a[4];
    __cpuid(a,0);if(a[0]<7)return false;
    __cpuidex(a,1,0);
    if((a[2]&0x1c000000)!=0x1c000000||(_xgetbv(0)&6)!=6)return false;
    __cpuidex(a,7,0);return (a[1]&32)!=0;
}
static bool simd(){
    uint32_t buf[LANES],expected[LANES];
    for(unsigned i=0;i<LANES;i++){
        uint32_t v=0x80001001u+i*1993u;
        buf[i]=v;
        for(int j=0;j<STEPS;j++){
            v+=17;v^=v>>7;v*=17;
        }
        expected[i]=v;
    }
    LONGLONG start=now();avx_run(buf,STEPS);elapsed("avx2",start);
    if(memcmp(buf,expected,sizeof buf))return false;
    printf("QA655 avx2=%d first=%08x last=%08x\n",STEPS*LANES,buf[0],buf[7]);
    return true;
}
int main(){
    setvbuf(stdout,NULL,_IONBF,0);
    if(!QueryPerformanceFrequency(&freq)||!freq.QuadPart)return 1;
    if(!atomic_test())return 2;
    if(!context_test())return 3;
    int leaf[4]; __cpuid(leaf,1);
    if(leaf[2]&(1<<19)){
        LONGLONG start=now();
        if(!sse_test())return 5;
        elapsed("sse41",start);puts("QA655 sse41=256");
    }else puts("SKIP655 sse41");
    if(!has_avx2()){puts("SKIP655 avx2");return 0;}
    if(!vex_test())return 6;
    puts("QA655 vex=256");
    uint8_t data[64];
    for(unsigned i=0;i<64;i++)data[i]=(uint8_t)(i*67);
    LONGLONG start=now();
    sad_bench(data,100000);
    elapsed("mpsadbw",start);
    unsigned sum=0;
    for(unsigned i=0;i<32;i++)sum=sum*31+data[i];
    printf("QA655 mpsadbw=%08x\n",sum);
    return simd()?0:4;
}
#endif
