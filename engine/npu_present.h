#pragma once
#include "npu.h"
#include <stdlib.h>

enum { NP_SIDE=ROI_TILE+2, NP_INPUT=NP_SIDE*NP_SIDE*3, NP_OUTPUT=512*512*3 };
typedef struct { int mode,level; } NpConfig;
typedef struct { char name[128]; unsigned peak; } NpReady;

static inline int np_mode(int enabled,int level,int optics,unsigned w,unsigned h,unsigned dw,unsigned dh) {
    if(!enabled || w<ROI_CORE || h<ROI_CORE || w>4096 || h>4096) return 0;
    if(optics==3 && !level && dw==2*w && dh==2*h) return NPU_OPTICS_LIGHT;
    return !optics && level && dw==w && dh==h ? NPU_RCAS : 0;
}

static inline bool np_accept(uint64_t frame,uint64_t result,uint64_t now,uint64_t end) {
    return frame && frame==result && now<end;
}

static inline int np_limit(double frame,double gpu,double base_frame,double base_gpu) {
    return frame>base_frame*1.05 ? 1 : gpu>base_gpu*1.05 ? 2 : 0;
}

// Chỉ chọn lõi trọn vẹn. Lấy mẫu cặp pixel kề nhau để tránh bỏ sót sọc nhỏ.
static inline RoiTile np_pack(const unsigned char *src,int w,int h,int blue,unsigned char *out) {
    RoiTile best={0};
    for(int y=0;y<h;y+=ROI_CORE) for(int x=0;x<w;x+=ROI_CORE) {
        int a=x+ROI_CORE>w?w-ROI_CORE:x,b=y+ROI_CORE>h?h-ROI_CORE:y;
        unsigned score=0;
        for(int j=b;j<b+ROI_CORE;j+=8) for(int i=a;i<a+ROI_CORE;i+=8) {
            const unsigned char *v=src+4*(j*w+i);
            for(int c=0;c<3;c++) score+=abs(v[c]-v[c+4])+abs(v[c]-v[c+4*w]);
        }
        if(score>best.score) best=(RoiTile){a,b,score};
    }
    if(best.score<ROI_MIN_SCORE*6*30*30) return (RoiTile){0};
    for(int j=0;j<NP_SIDE;j++) for(int i=0;i<NP_SIDE;i++) {
        int x=(int)best.x+i-ROI_HALO-1,y=(int)best.y+j-ROI_HALO-1;
        x=x<0?0:x>=w?w-1:x;
        y=y<0?0:y>=h?h-1:y;
        const unsigned char *v=src+4*(y*w+x);
        *out++=v[blue]^128;
        *out++=v[1]^128;
        *out++=v[2-blue]^128;
    }
    return best;
}

#ifndef _WIN32
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <signal.h>
#include <unistd.h>
#include <errno.h>
static inline bool np_timeout(int fd) {
    struct timeval limit={0,250000};
    return !setsockopt(fd,SOL_SOCKET,SO_SNDTIMEO,&limit,sizeof limit) &&
           !setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&limit,sizeof limit);
}

static inline void np_reap(pid_t pid) {
    if(pid<=0) return;
    pid_t r;
    do r=waitpid(pid,NULL,WNOHANG); while(r<0 && errno==EINTR);
    if(!r) {
        kill(pid,SIGKILL);
        while(waitpid(pid,NULL,0)<0 && errno==EINTR) {}
    }
}
static inline bool np_io(int fd,void *data,size_t size,bool sending) {
    unsigned char *p=data;
    while(size) {
        ssize_t n=sending?send(fd,p,size,MSG_NOSIGNAL):recv(fd,p,size,0);
        if(n<0 && errno==EINTR) continue;
        if(n<=0) return false;
        p+=n;
        size-=n;
    }
    return true;
}

static inline bool np_exchange(int fd,uint64_t frame,uint64_t *result,unsigned char *input,
                               unsigned char *output,unsigned scale) {
    return np_io(fd,&frame,sizeof frame,true) && np_io(fd,input,NP_INPUT,true) &&
           np_io(fd,result,sizeof *result,false) && np_io(fd,output,3*ROI_TILE*ROI_TILE*scale*scale,false);
}
#endif
