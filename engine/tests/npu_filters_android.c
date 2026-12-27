// NDK clang --target=aarch64-linux-android29 -O2 npu_filters_android.c -landroid -ldl -lvulkan -lm
#include "../npu.c"

int main(int argc,char **argv) {
    NpuBackend list[32];
    const char *mode=argc>2?argv[2]:"fp16";
    if(argc>5 || (argc>4 && strcmp(argv[4],"tiles")) || (argc>3 && strcmp(argv[3],"sync")) ||
       (strcmp(mode,"fp16") && strcmp(mode,"int8") && strcmp(mode,"both"))) {
        fprintf(stderr,"usage: %s [backend [fp16|int8|both [sync [tiles]]]]\n",argv[0]);
        return 4;
    }
    puts("INT4 unavailable through this NNAPI operand interface. Vendor hardware INT4 support unknown.");
    int count=npu_probe(list,32);
    for(int i=0;i<count;i++) {
        NpuBackend b=list[i];
        if(b.reason[0] || (argc>1 && strcmp(argv[1],b.name))) continue;
        if(argc>3 && !b.sync_fd) return 3;
        int failed=0;
        for(int sync=b.sync_fd;sync>=(argc>3?1:0);sync--) {
            b.sync_fd=sync;
            printf("request_sync %d\n",sync);
            for(int s=0;s<2;s++) for(int m=NPU_RCAS;m<=NPU_OPTICS_LIGHT;m++) {
                int w=argc>4?256:640*(s+1);
                int h=argc>4 && s?256:w*9/16;
                for(int half=0;half<=1;half++) {
                    if(!strcmp(mode,half?"int8":"fp16")) continue;
                    int rc=filter_test(stdout,b,m,w,h,half);
                    if(rc<0) return 2;
                    failed+=rc;
                }
            }
        }
        return failed!=0;
    }
    return 3;
}
