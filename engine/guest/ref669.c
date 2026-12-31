// x86 only. Exercise both normal execution and the Windows SEH status.
#include <windows.h>
#include <stdio.h>
static __declspec(noinline) DWORD bound_case(int value){
    int limits[2]={-5,7};
    __try {
        __asm {
            lea edx,limits
            mov eax,value
            _emit 0x62
            _emit 0x02
        }
    } __except(EXCEPTION_EXECUTE_HANDLER){return GetExceptionCode();}
    return 0;
}
static __declspec(noinline) DWORD into_case(int value){
    __try {
        __asm {
            mov eax,value
            add eax,1
            _emit 0xce
        }
    } __except(EXCEPTION_EXECUTE_HANDLER){return GetExceptionCode();}
    return 0;
}
int main(void){
    int b=0;
    for(int v=-7;v<=9;v++){
        DWORD expected=(v < -5 || v > 7)?EXCEPTION_ARRAY_BOUNDS_EXCEEDED:0;
        b+=bound_case(v)==expected;
    }
    int o=(into_case(0)==0)+(into_case(0x7fffffff)==EXCEPTION_INT_OVERFLOW);
    printf("QA669 bound=%d into=%d\n",b,o);
    return b!=17||o!=2;
}
