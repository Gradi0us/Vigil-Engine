// Independent Vulkan/Neuron workload. Render ticks consume only complete results.
#include "../npu.c"
#include "../roi_policy.h"
#include <assert.h>
static Gpu gpu;
static Npu *job;
static atomic_bool done;
static int result;
static void *infer(void *arg) {
    double times[5]; int fences=0;
    (void)arg;
    result=cycle(&gpu,job,times,&fences);
    atomic_store(&done,true);
    return NULL;
}
int main(void) {
    RoiPolicy p={0};
    for(int i=0;i<3;i++){
        uint64_t t=i*100000, id=roi_begin(&p,t,1,10000);
        assert(id && !roi_complete(&p,id,t+11000,1,true));
    }
    assert(!roi_begin(&p,310000,1,10000));
    uint64_t id=roi_begin(&p,1500000,1,20000);
    assert(id && !roi_begin(&p,1600000,2,20000));
    assert(!roi_complete(&p,id,1601000,2,true));
    NpuBackend b[32]; int n=npu_probe(b,32),i=0;
    while(i<n && (b[i].reason[0] || b[i].kind!=2)) i++;
    if(i==n) return 3;
    NpuGraph g={.filter=NPU_RCAS,.gain=.85f,.width=256,.height=144};
    gpu.log=stdout;
    if(gpu_init(&gpu,&g,b[i].sync_fd)) return 4;
    b[i].sync_fd=gpu.sync;
    if(npu_build(&job,b+i,&g))return 5;
    for(unsigned k=0;k<elements(&g,0);k++)gpu.pixels[0].map[k]=(k%256)/255.f;
    p=(RoiPolicy){0};
    int submitted=0,used=0;
    pthread_t worker_id;
    uint64_t gen=1;
    for(int frame=0;frame<90;frame++){
        uint64_t t=now_ms()*1000;
        if(frame==40)gen++;
        if(p.pending && atomic_load(&done)){
            pthread_join(worker_id,NULL);
            if(result)return 6;
            roi_complete(&p,p.ticket,t,gen,true);
        }
        // Only this fixed test pattern has an exact match. Simulate invalidation.
        assert(!roi_usable(&p,p.ticket,t,gen,false));
        if(roi_usable(&p,p.ticket,t,gen,true)) used++;
        if(roi_begin(&p,t,gen,40000)){
            atomic_store(&done,false);
            if(pthread_create(&worker_id,NULL,infer,NULL))return 7;
            submitted++;
        }
        usleep(16667);
    }
    if(p.pending)pthread_join(worker_id,NULL);
    if(result)return 8;
    double sq=0,err=filter_error(&g,&gpu,&sq);
    printf("ticks=90 submitted=%d eligible=%d error=%g\n",submitted,used,err);
    npu_free(job);gpu_free(&gpu);
    return !used || err>2./255;
}
