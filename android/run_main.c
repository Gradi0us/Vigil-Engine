// Bản chạy như chương trình: chỉ có main, còn lõi nằm trong libvigilengine.so cạnh nó. App dùng nó cho phép thử và cho tiến trình con của CreateProcess.
int vigil_run_main(int argc, char **argv);
#include <dlfcn.h>
#include <string.h>
#include <unistd.h>
int main(int argc, char **argv) {
    if(argc==2 && !strcmp(argv[1],"--vigil-npu")) {
        void *lib=dlopen("libvigilnpu.so",RTLD_NOW|RTLD_LOCAL);
        int (*serve)(int)=lib?dlsym(lib,"vigil_npu_serve"):NULL;
        _exit(serve?serve(3):1);
    }
    return vigil_run_main(argc, argv);
}
