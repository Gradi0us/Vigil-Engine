#include "npu_present.h"
#include <sys/prctl.h>
#include <signal.h>

// Chỉ chạy trong tiến trình đo riêng. Khi driver treo, không tái dùng AHB.
__attribute__((visibility("default"))) int vigil_npu_serve(int fd) {
    if(prctl(PR_SET_PDEATHSIG,SIGKILL) || getppid()==1) return 1;
    alarm(30);
    NpConfig cfg;
    if(!np_io(fd,&cfg,sizeof cfg,false) || (cfg.mode!=NPU_RCAS && cfg.mode!=NPU_OPTICS_LIGHT)) return 1;
    float gain=cfg.level==1?.45f:cfg.level==3?1.4f:.85f;
    NpuBackend list[32];
    int count=npu_probe(list,32);
    FILE *sink=fopen("/dev/null","w");
    if(!sink) return 1;
    NpuGraph graph;
    Npu *n=NULL;
    NpReady ready={0};
    for(int i=0;i<count;i++) {
        NpuBackend b=list[i];
        if(b.reason[0]) continue;
        b.sync_fd=0;
        RoiCost cost;
        int rc=npu_calibrate(sink,&b,cfg.mode,0,gain,&cost);
        if(rc==NPU_TIMEOUT) return 1;
        if(rc || !cost.verified || !cost.peak_us || cost.peak_us>ROI_PERIOD_US) continue;
        if(np_graph(&n,&b,cfg.mode,0,gain,&graph)) continue;
        ready.peak=cost.peak_us;
        snprintf(ready.name,sizeof ready.name,"%s",b.name);
        break;
    }
    fclose(sink);
    if(!n || !np_io(fd,&ready,sizeof ready,true)) return 1;
    alarm(0);
    uint64_t frame;
    while(np_io(fd,&frame,sizeof frame,false)) {
        alarm(2);
        void *ptr=NULL;
        if(AHardwareBuffer_lock(graph.input,AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN,-1,NULL,&ptr) ||
           !np_io(fd,ptr,NP_INPUT,false) || AHardwareBuffer_unlock(graph.input,NULL)) return 1;
        int out=-1;
        if(npu_run(n,-1,&out,200) || out>=0) return 1;
        if(AHardwareBuffer_lock(graph.output,AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN,-1,NULL,&ptr) ||
           !np_io(fd,&frame,sizeof frame,true) || !np_io(fd,ptr,elements(&graph,1),true) ||
           AHardwareBuffer_unlock(graph.output,NULL)) return 1;
        alarm(0);
    }
    npu_free(n);
    return 0;
}
