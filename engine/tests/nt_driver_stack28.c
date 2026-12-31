#include "../nt_driver_may.h"
#include <assert.h>
#include <stdio.h>
int main(void) {
    _Alignas(16) u8 base[DEV_SIZE]={0}, mid[DEV_SIZE]={0}, top[DEV_SIZE]={0};
    base[DEV_STACK]=mid[DEV_STACK]=top[DEV_STACK]=1;
    dev_set_alignment((u64)base,63);
    u64 out=0;
    assert(dev_attach(mid,base,&out)==base && out==(u64)base);
    assert(dev_alignment((u64)mid)==63 && mid[DEV_STACK]==2);
    dev_set_alignment((u64)mid,4095);
    assert(dev_attach(top,base,&out)==mid && out==(u64)mid);
    assert(dev_alignment((u64)top)==4095 && top[DEV_STACK]==3);
    assert(dev_alignment((u64)base)==63);
    assert(!dev_attach(top,base,&out) && out==(u64)mid);
    assert(!dev_attach(base,top,NULL));
    assert(!dev_attach(top,top,NULL));
    assert(!M(u64,top,DEV_ATTACHED));
    M(u64,mid,DEV_ATTACHED)=0;
    mid[DEV_STACK]=127;
    assert(!dev_attach(top,mid,NULL));
    assert(!M(u64,mid,DEV_ATTACHED) && top[DEV_STACK]==3);
    puts("WDK x64 alignment, filter inheritance, cycle rejection and depth limit PASS");
}
