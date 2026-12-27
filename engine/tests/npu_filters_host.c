#ifdef _WIN32
#include "../npu.h"
#else
#define NPU_FAKE
#include "../npu.c"
static int fake_execute(Npu *n) {
    return n->driver ? NPU_DRIVER : 0;
}
static int drain_tile(Npu *n,uint64_t frame) {
    for(int k=0;k<1000;k++) {
        int rc=npu_tile(n,frame,0,-1);
        if(rc!=NPU_BUSY) return rc;
        usleep(1000);
    }
    return NPU_BUSY;
}
#endif
#define CHECK(x) do { if(!(x)) { printf("FAIL line %d: %s\n",__LINE__,#x); return 1; } } while(0)

int main(void) {
    RoiTile t[3];
    RoiCost cost={12,3000,1000,1200,true};
    uint32_t scores[]={0,45,7,99,120,255};
#define PLAN(us) npu_plan(&cost,us,721,240,scores,4,t,3)
    CHECK(npu_capacity(NULL,3000,1)==0);
    CHECK(npu_capacity(&cost,3600,2)==2);
    CHECK(PLAN(1199)==0);
    CHECK(PLAN(3600)==1 && t[0].x==240);
    CHECK(npu_plan(&cost,2400,720,480,scores,6,t,3)==2);
    CHECK(t[0].x==480 && t[0].y==240 && t[1].x==240 && t[1].score==120);
    CHECK(npu_plan(&cost,2400,720,480,scores,5,t,3)==0);
    cost.gpu_us=1100;
    CHECK(!npu_capacity(&cost,3600,2));
    cost.gpu_us=1000;
    CHECK(!PLAN(3600));
    cost.gpu_us=3000;
    cost.verified=false;
    CHECK(!PLAN(3600));
    cost.verified=true;
    cost.samples=11;
    CHECK(!PLAN(3600));
    RoiPolicy p={0};
    uint64_t id=roi_begin(&p,1,10,100);
    CHECK(id && !roi_begin(&p,70000,10,100));
    CHECK(!roi_complete(&p,id,70001,10,true));
    for(int k=1;k<3;k++) {
        id=roi_begin(&p,k*80000,10,100);
        CHECK(id && !roi_complete(&p,id,k*80000+101,10,true));
    }
    CHECK(p.cooling && !roi_begin(&p,300000,10,100));
    id=roi_begin(&p,1300000,20,100);
    CHECK(id && roi_complete(&p,id,1300050,20,true));
    CHECK(!roi_usable(&p,id,1300060,20,false));
    CHECK(roi_usable(&p,id,1300060,20,true));
    CHECK(!roi_usable(&p,id,1300060,21,true));
    CHECK(!roi_usable(&p,id,1300060,20,true));
#ifndef _WIN32
    CHECK(npu_tile(NULL,1,0,-1)==NPU_UNAVAILABLE);
    CHECK(npu_calibrate(stdout,NULL,1,0,1,&cost)==NPU_UNAVAILABLE && !cost.verified);
    Npu *n=allocate_job();
    CHECK(n);
    n->execute=fake_execute;
    int fd=eventfd(0,EFD_CLOEXEC);
    CHECK(fd>=0);
    CHECK(npu_tile(n,1,(uint64_t)(now_ms()*1000)+60000,fd)==NPU_SUBMITTED);
    CHECK(npu_tile(n,1,0,-1)==NPU_BUSY);
    CHECK(!eventfd_write(fd,1));
    CHECK(drain_tile(n,2)==NPU_TIMEOUT);
    close(fd);
    usleep(ROI_PERIOD_US);
    CHECK(npu_tile(n,3,(uint64_t)(now_ms()*1000)+60000,-1)==NPU_SUBMITTED);
    CHECK(drain_tile(n,3)==NPU_OK);
    CHECK(npu_tile(n,3,0,-1)==NPU_INVALID);
    usleep(ROI_PERIOD_US);
    n->driver=n;
    CHECK(npu_tile(n,4,(uint64_t)(now_ms()*1000)+60000,-1)==NPU_SUBMITTED);
    CHECK(drain_tile(n,4)==NPU_DRIVER);
    npu_free(n);
#endif
    puts("PASS ROI");
    return 0;
}
