#include "../../pc/svc/svc.h"
#include <assert.h>
#include <stdio.h>

int main(void) {
    uint64_t rows[256][4]={{6},{8},{8},{0}};
    uint16_t out[256]={0};
    assert(vsvc_plan(NULL,1,out,1)==87);
    assert(vsvc_plan(rows,257,out,256)==87);
    assert(vsvc_plan(rows,4,NULL,4)==87);
    assert(vsvc_plan(rows,4,out,3)==87);
    assert(vsvc_plan(rows,4,out,4)==0);
    assert(out[0]==3 && out[1]==1 && out[2]==2 && out[3]==0);
    rows[3][0]=1;
    assert(vsvc_plan(rows,4,out,4)==1059);
    rows[3][0]=16;
    assert(vsvc_plan(rows,4,out,4)==1075);
    for (unsigned i=0;i<256;i++) {
        rows[i][0]=0;
        if (i<255) rows[i][(i+1)/64]=UINT64_C(1)<<((i+1)%64);
    }
    assert(!vsvc_plan(rows,256,out,256) && out[255]==0);
    rows[255][0]=1;
    assert(vsvc_plan(rows,256,out,256)==1059);
    unsigned states[]={1,2,4,6,7,5,4,3,1};
    for (unsigned i=1;i<9;i++) assert(!vsvc_transition(states[i-1],states[i]));
    assert(vsvc_transition(1,4)==13 && vsvc_transition(3,4)==13);
    assert(vsvc_transition(8,1)==13 && vsvc_transition(1,UINT32_MAX)==13);
    for (unsigned old=0;old<10;old++) {
        static const unsigned valid[]={0,6,22,10,218,186,218,186,0,0};
        for (unsigned next=0;next<10;next++) {
            unsigned expected=valid[old]&(1u<<next) ? 0 : 13;
            assert(vsvc_transition(old,next)==expected);
        }
    }
    assert(vsvc_notify(4,8,0)==8 && vsvc_notify(4,64,1)==0);
    assert(vsvc_notify(7,576,1)==576);
    assert(vsvc_start(4,0,0)==1058 && !vsvc_start(3,0,0));
    assert(vsvc_start(3,0,1)==1062 && !vsvc_start(2,0,1));
    assert(vsvc_start(2,1,1)==1062 && !vsvc_start(2,1,2));
    assert(vsvc_failure(3,999,1,2)==((UINT64_C(4)<<32)|2));
    assert(vsvc_failure(3,1000,1,2)==((UINT64_C(1)<<32)|1));
    assert(vsvc_failure(UINT32_MAX,UINT64_MAX,UINT32_MAX,1)==UINT64_C(0xffffffff00000001));
    assert(!vsvc_failure(0,0,0,1025));
    assert(vsvc_trigger(2,1,2,7,7,1,3)==1);
    assert(!vsvc_trigger(2,1,2,7,7,1,4));
    assert(!vsvc_trigger(2,1,2,7,8,1,3));
    assert(vsvc_trigger(2,2,2,0,9,4,3)==2);
    puts("dichvu_core OK");
    return 0;
}
