// NDK clang --target=aarch64-linux-android29 -O2 npu_filters_android.c -landroid -ldl -lvulkan -lm
#include "../npu.c"

int main(int argc,char **argv) {
    NpuBackend list[32];
    int count=npu_probe(list,32);
    for(int i=0;i<count;i++) {
        NpuBackend b=list[i];
        if(b.reason[0] || (argc>1 && strcmp(argv[1],b.name))) continue;
        int failed=0;
        for(int sync=b.sync_fd;sync>=0;sync--) {
            b.sync_fd=sync;
            printf("request_sync %d\n",sync);
            for(int w=640;w<=1280;w*=2) for(int m=NPU_RCAS;m<=NPU_OPTICS_LIGHT;m++) {
                int rc=filter_test(stdout,b,m,w,w*9/16);
                if(rc<0) return 2;
                failed+=rc;
            }
        }
        return failed!=0;
    }
    return 3;
}
