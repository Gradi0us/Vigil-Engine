// NDK clang --target=aarch64-linux-android29 -O2 npu_filters_android.c -landroid -ldl -lvulkan -lm
#include "../npu.c"
#include <signal.h>

// Chỉ thử mã kiểu W4 có tài liệu của SDK đang dùng, không quét số enum lạ.
static const char *probe_w4(NpuBackend b) {
    Driver d={0};
    const char *result="unknown (driver unavailable)";
    if(load_api(&d,&b)) goto done;
    int (*resolve)(void *,const char *,uint16_t,int32_t *)=dlsym(d.lib,
        d.neuron?"NeuronModel_getExtensionOperandType":"ANeuralNetworksModel_getExtensionOperandType");
    result="unknown (no extension API)";
    if(!resolve || (!d.neuron && !accelerator(&d,b.device))) goto done;
    const char *name=getenv("NPU_W4_EXTENSION"),*code=getenv("NPU_W4_CODE");
    result="unknown (need vendor W4 extension and code)";
    if(!name || !*name || !code || !*code) goto done;
    char *end;
    long id=strtol(code,&end,0);
    if(*end || id<0 || id>UINT16_MAX) goto done;
    if(d.Model_create(&d.model)) goto done;
    int32_t type;
    result="rejected (W4 extension)";
    if(resolve(d.model,name,(uint16_t)id,&type)) goto done;
    result="rejected (W4A8 conv)";
    Filter f={.d=&d,.w=8,.h=8};
    uint32_t shape[]={1,8,8,4},weights[]={4,1,1,4},w=0,bias=0;
    int32_t zero[4]={0};
    uint8_t pack[8]={1,0,16,0,0,1,0,16};
    uint32_t input=qarg(&f,4,shape,1.f/255,-128,NULL,0);
    if(f.failed || operand(&d,&w,(int)type,4,weights,.25f,pack,sizeof pack) ||
       operand(&d,&bias,ANEURALNETWORKS_TENSOR_INT32,1,weights,.25f/255,zero,sizeof zero)) goto done;
    uint32_t one=integer(&f,1),none=integer(&f,0);
    uint32_t output=qop(&f,ANEURALNETWORKS_CONV_2D,7,
        (uint32_t[]){input,w,bias,one,one,one,none},4,1,1.f/255,-128);
    if(!f.failed && !d.Model_identifyInputsAndOutputs(d.model,1,&input,1,&output) &&
       !d.Model_finish(d.model) && !compile_checked(&d,1)) result="accepted (W4A8 conv)";
done:
    if(d.comp) d.Compilation_free(d.comp);
    if(d.model) d.Model_free(d.model);
    if(d.lib) dlclose(d.lib);
    return result;
}

static void expired(int sig) {
    (void)sig;
    static const char msg[]="FAIL timeout\n";
    ssize_t written=write(2,msg,sizeof msg-1);
    (void)written;
    _exit(2);
}

int main(int argc,char **argv) {
    NpuBackend list[32];
    const char *mode=argc>2?argv[2]:"both";
    if(argc>5 || (argc>4 && strcmp(argv[4],"tiles")) || (argc>3 && strcmp(argv[3],"sync")) ||
       (strcmp(mode,"fp16") && strcmp(mode,"int8") && strcmp(mode,"both"))) {
        fprintf(stderr,"usage: %s [backend [fp16|int8|both [sync [tiles]]]]\n",argv[0]);
        return 4;
    }
    signal(SIGALRM,expired);
    alarm(60);
    int count=npu_probe(list,32);
    int tried=0;
    for(int i=0;i<count;i++) {
        NpuBackend b=list[i];
        if(b.reason[0] || (argc>1 && strcmp(argv[1],b.name))) continue;
        if(argc>3 && !b.sync_fd) continue;
        printf("%s INT4 %s\n",b.name,probe_w4(b));
        int failed=0;
        tried++;
        for(int m=NPU_RCAS;m<=NPU_OPTICS_LIGHT;m++) {
            for(int half=0;half<=1;half++) {
                if(!strcmp(mode,half?"int8":"fp16")) continue;
                RoiCost cost;
                int rc=npu_calibrate(stdout,&b,m,half,.85f,&cost);
                if(rc==NPU_TIMEOUT) { puts("FAIL timeout"); return 2; }
                failed+=rc!=0;
            }
        }
        if(!failed) { puts("PASS"); return 0; }
        printf("%s rejected, trying next backend\n",b.name);
    }
    if(argc>1 || tried) { puts("FAIL backend unavailable"); return 3; }
    puts("PASS GPU fallback (no accelerator)");
    return 0;
}
