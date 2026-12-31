// Android test binary, outside the APK. Captures only the guest surface of
// an isolated QA session. No access to the host display, microphone or input.
#include "../../android/vigil_android.h"
#include <android/native_window.h>
#include <errno.h>
#include <media/NdkImageReader.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#ifndef QA_W
#define QA_W 1280
#define QA_H 720
#endif
enum { WIDTH=QA_W, HEIGHT=QA_H };
static pthread_mutex_t mu=PTHREAD_MUTEX_INITIALIZER;
static AImage *latest;
static unsigned frames;
static int report;
static void consume(void *ctx,AImageReader *reader) {
    (void)ctx;
    AImage *img=NULL;
    if (AImageReader_acquireLatestImage(reader,&img)!=AMEDIA_OK || !img) return;
    pthread_mutex_lock(&mu);
    AImage *before=latest;
    latest=img;
    frames++;
    pthread_mutex_unlock(&mu);
    if (before) AImage_delete(before);
}
static int snapshot(int tick,const char *folder) {
    char path[1536];
    if (snprintf(path,sizeof path,"%s/frame-%02d.ppm",folder,tick)>=(int)sizeof path) return -1;
    uint8_t *src=NULL,*copy=malloc(WIDTH*HEIGHT*3);
    if (!copy) return -1;
    int32_t len=0,stride=0,dx=0,w=0,h=0;
    pthread_mutex_lock(&mu);
    unsigned count=frames;
    int ok=latest &&
        !AImage_getWidth(latest,&w) && !AImage_getHeight(latest,&h) &&
        w==WIDTH && h==HEIGHT &&
        !AImage_getPlaneRowStride(latest,0,&stride) && !AImage_getPlanePixelStride(latest,0,&dx) &&
        !AImage_getPlaneData(latest,0,&src,&len) && dx==4 && stride>=w*dx &&
        (int64_t)(h-1)*stride+w*dx<=len;
    if (ok) {
        uint8_t *dst=copy;
        for (int y=0;y<h;y++) for (int x=0;x<w;x++) {
            uint8_t *p=src+(size_t)y*stride+x*4;
            *dst++=p[0]; *dst++=p[1]; *dst++=p[2];
        }
    }
    pthread_mutex_unlock(&mu);
    if (ok) {
        FILE *fp=fopen(path,"wb");
        if (!fp) ok=0;
        else {
            fprintf(fp,"P6\n%d %d\n255\n",w,h);
            ok=fwrite(copy,3,(size_t)w*h,fp)==(size_t)w*h;
            if (fclose(fp)) ok=0;
        }
    }
    free(copy);
    dprintf(report,"QA surface t=%d frames=%u width=%d height=%d saved=%d\n",tick,count,w,h,ok);
    return ok?0:-1;
}
int main(int argc,char **argv) {
    if (argc!=6) return 9;
    umask(077);
    report=dup(2);
    fcntl(report,F_SETFD,FD_CLOEXEC);
    int seconds=atoi(argv[4]);
    if (seconds<4 || seconds>180) return 10;
    AImageReader *reader=NULL;
    ANativeWindow *window=NULL;
    AImageReader_ImageListener listener={NULL,consume};
    if (AImageReader_new(WIDTH,HEIGHT,AIMAGE_FORMAT_RGBA_8888,5,&reader)!=AMEDIA_OK ||
        AImageReader_setImageListener(reader,&listener)!=AMEDIA_OK ||
        AImageReader_getWindow(reader,&window)!=AMEDIA_OK) return 11;
    char log[1536];
    if (snprintf(log,sizeof log,"%s/runtime.log",argv[3])>=(int)sizeof log) return 12;
    char geometry[32],commands[1536];
    snprintf(geometry,sizeof geometry,"%dx%d",WIDTH,HEIGHT);
    if (snprintf(commands,sizeof commands,"%s/qa-pointer",argv[3])>=(int)sizeof commands) return 17;
    setenv("VIGIL_SCREEN",geometry,1);
    vigil_surface(window);
    if (!strcmp(argv[5],"desktop")) {
        if (vigil_desk_open(argv[2],argv[3],log)) return 13;
        if (vigil_desk_run(argv[1],NULL,"--vg-profile=31")<0) return 14;
    } else {
        VigilStart s={ .exe=argv[1], .root=argv[2], .tmp=argv[3], .log=log, .options="" };
        if (vigil_start(&s)) return 15;
    }
    int ok=0;
    for (int n=1;n<=seconds;n++) {
        struct timespec t={1,0};
        while (nanosleep(&t,&t) && errno==EINTR) {}
        // Test-only input is confined to this guest. It cannot interact
        // with the lock screen or any other Android process.
        FILE *cmd=fopen(commands,"r");
        if (cmd) {
            int x,y;
            char verb[16];
            int fields=fscanf(cmd,"%15s %d %d",verb,&x,&y);
            fclose(cmd);
            unlink(commands);
            if (fields==3 && (!strcmp(verb,"click") || !strcmp(verb,"double")) && x>=0 && x<WIDTH && y>=0 && y<HEIGHT) {
                vigil_pointer((float)x/WIDTH,(float)y/HEIGHT);
                usleep(55000);
                vigil_button(0,true);
                usleep(85000);
                vigil_button(0,false);
                if (!strcmp(verb,"double")) {
                    usleep(85000);
                    vigil_button(0,true);
                    usleep(85000);
                    vigil_button(0,false);
                }
            } else if (fields>=1 && !strcmp(verb,"snap")) {
                snapshot(0,argv[3]);
            } else if (fields>=1 && !strcmp(verb,"end")) {
                break;
            }
        }
        if (n==2 || n==5 || n==10 || !(n%10) || n==seconds)
            if (!snapshot(n,argv[3])) ok++;
    }
    dprintf(report,"QA surface complete snapshots=%d\n",ok);
    vigil_surface(NULL);
    vigil_stop();
    sleep(4);
    _exit(ok?0:16);
}
