#include <assert.h>
#include <stdint.h>
#include <stdlib.h>
#include <stdbool.h>
#include <string.h>
#include <strings.h>
#include <pthread.h>
#include <stdio.h>
typedef uint32_t u32;
typedef uint64_t u64;
#include "nt_driver_scm.h"
int main(void) {
    u32 a,b,n=0,s[10]={0},ids[128];
    pthread_mutex_lock(&drv_lock);
    DrvConfig cfg={.start=3,.severity=1,.path="Echo.sys"};
    for (int i=0;i<1000;i++) {
        assert(!drv_open("Lifecycle",1,0xf01ff,&a));
        assert(!drv_configure(a,&cfg,true));
        assert(!drv_open("lifecycle",0,1,&b));
        assert(drv_configure(b,&cfg,false)==5);
        assert(!drv_call(a,DRV_DELETE,NULL,0,NULL));
        assert(drv_configure(a,&cfg,false)==1072);
        assert(!drv_call(a,DRV_CLOSE,NULL,0,NULL));
        assert(drv_call(a,DRV_CLOSE,NULL,0,NULL)==6);
        assert(!drv_call(b,DRV_CLOSE,NULL,0,NULL));
        assert(drv_open("Lifecycle",0,1,&a)==1060);
    }
    assert(drv_open("bad/name",1,4,&a)==123);
    assert(drv_open("Echo",0,4,&a)==1060);
    assert(!drv_open("Echo",1,0xf01ff,&a));
    assert(drv_open("echo",1,4,&b)==1073);
    assert(!drv_open("ECHO",0,4,&b));
    assert(drv_call(a,DRV_START,NULL,0,NULL)==50);
    assert(drv_call(b,DRV_START,NULL,0,NULL)==5);
    assert(drv_call(b,DRV_DELETE,NULL,0,NULL)==5);
    assert(drv_call(a,DRV_QUERY_EX,NULL,0,&n)==122 && n==36);
    s[9]=42;
    assert(!drv_call(a,DRV_QUERY_EX,s,36,&n) && s[0]==1 && s[1]==1 && !s[7] && s[9]==42);
    assert(!drv_call(a,DRV_DELETE,NULL,0,NULL));
    assert(!drv_call(a,DRV_CLOSE,NULL,0,NULL));
    assert(drv_open("Echo",1,4,&n)==1072);
    assert(!drv_call(b,DRV_CLOSE,NULL,0,NULL));
    assert(!drv_open("Echo",2,4,&n));
    assert(drv_call(a,DRV_QUERY,s,28,NULL)==6);
    assert(!drv_call(n,DRV_QUERY,s,28,NULL) && s[0]==2);
    assert(!drv_call(n,DRV_CLOSE,NULL,0,NULL));
    for(int i=0;i<128;i++) assert(!drv_open("Echo",0,4,&ids[i]));
    assert(drv_open("Overflow",1,4,&a)==4);
    for(int i=0;i<128;i++) assert(!drv_call(ids[i],DRV_CLOSE,NULL,0,NULL));
    assert(drv_open("Overflow",0,4,&a)==1060);
    pthread_mutex_unlock(&drv_lock);
    puts("SCM driver lifecycle OK");
}
