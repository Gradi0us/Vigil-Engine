// Một ô đang bay. Luồng nền chỉ mượn Vulkan khi kiểm fence và lấy RGB.
#include "npu_present.h"
#include <spawn.h>
#include <signal.h>
#include <sys/wait.h>
#include <sys/eventfd.h>
#include <poll.h>

enum { NP_BOOT,NP_IDLE,NP_COPY,NP_DONE,NP_DEAD };
typedef struct NpSession {
    NpConfig cfg;
    Dev *dev;
    VkFormat fmt,dst;
    unsigned w,h,scale,bits;
    Frame read,upload;
    VkQueryPool query;
    bool measured[FRAMES],copied[FRAMES],running[FRAMES],disabled,started,retiring;
    unsigned upload_slot;
    bool uploading;
    u64 last,base_frame,base_gpu,sum_frame,sum_gpu,previous;
    unsigned count;
    pthread_mutex_t access;
    atomic_int state,refs;
    atomic_bool stop;
    int wake;
    NpReady ready;
    u64 frame,end,result,serial,extra_ns,windows;
    RoiTile tile;
    u8 alpha;
    atomic_uint sent;
    unsigned used,samples,times[127];
    bool found;
    unsigned char input[NP_INPUT],output[NP_OUTPUT],rgba[480*480*4];
} NpSession;

static void np_release(NpSession *p) {
    if(atomic_fetch_sub(&p->refs,1)!=1) return;
    if(p->wake>=0) close(p->wake);
    pthread_mutex_destroy(&p->access);
    free(p);
}

static pid_t np_spawn(int *fd) {
    Dl_info info;
    char path[4096];
    if(!dladdr((void *)np_spawn,&info) || !info.dli_fname) return -1;
    const char *slash=strrchr(info.dli_fname,'/');
    if(!slash || slash-info.dli_fname>4000) return -1;
    snprintf(path,sizeof path,"%.*s/libvigilrun.so",(int)(slash-info.dli_fname),info.dli_fname);
    int pair[2];
    if(socketpair(AF_UNIX,SOCK_STREAM|SOCK_CLOEXEC,0,pair)) return -1;
    pid_t pid=-1;
    posix_spawn_file_actions_t actions;
    if(!posix_spawn_file_actions_init(&actions)) {
        char *argv[]={path,"--vigil-npu",NULL};
        if(!posix_spawn_file_actions_adddup2(&actions,pair[1],3) &&
           posix_spawn(&pid,path,&actions,NULL,argv,environ)) pid=-1;
        posix_spawn_file_actions_destroy(&actions);
    }
    close(pair[1]);
    *fd=pair[0];
    return pid;
}

static int np_read_tile(NpSession *p) {
    Dev *d=p->dev;
    Frame *r=&p->read;
    VkResult rc=d->vkGetFenceStatus(d->h,r->fence);
    if(rc==VK_NOT_READY) return 0;
    if(rc) return -1;
    VkMappedMemoryRange range={.sType=VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE,
        .memory=r->mem.mem,.offset=r->mem.off,.size=r->mem.size};
    if(!r->mem.coherent && d->vkInvalidateMappedMemoryRanges(d->h,1,&range)) return -1;
    int blue=p->fmt==VF(B8G8R8A8_UNORM) || p->fmt==VF(B8G8R8A8_SRGB);
    p->tile=np_pack(r->mem.map,p->w,p->h,blue*2,p->input);
    // Alpha đồng nhất, kể cả ảnh XRGB có byte đệm bằng 0.
    if(p->tile.score) {
        const u8 *v=r->mem.map;
        p->alpha=v[4*(p->tile.y*p->w+p->tile.x)+3];
        unsigned x0=p->tile.x,y0=p->tile.y,x1=x0+ROI_CORE,y1=y0+ROI_CORE;
        if(p->scale==2) { x0-=x0>0; y0-=y0>0; x1+=x1<p->w; y1+=y1<p->h; }
        for(unsigned y=y0;y<y1;y++) for(unsigned x=x0;x<x1;x++)
            if(v[4*(y*p->w+x)+3]!=p->alpha) { p->tile.score=0; return 1; }
    }
    return 1;
}

static void np_unpack(NpSession *p) {
    unsigned s=p->scale,side=ROI_CORE*s;
    int blue=p->dst==VF(B8G8R8A8_UNORM) || p->dst==VF(B8G8R8A8_SRGB)?2:0;
    u8 *v=p->rgba;
    for(unsigned y=0;y<side;y++) for(unsigned x=0;x<side;x++) {
        const u8 *c=p->output+3*((y+ROI_HALO*s)*ROI_TILE*s+x+ROI_HALO*s);
        *v++=c[blue]^128;
        *v++=c[1]^128;
        *v++=c[2-blue]^128;
        *v++=p->alpha;
    }
}

static void np_worker(void *arg) {
    NpSession *p=arg;
    int fd=-1;
    pid_t pid=np_spawn(&fd);
    if(pid<=0) goto done;
    if(!np_timeout(fd) || !np_io(fd,&p->cfg,sizeof p->cfg,true)) goto done;
    struct pollfd events[]={{fd,POLLIN,0},{p->wake,POLLIN,0}};
    if(poll(events,2,30000)<=0 || events[1].revents ||
       !np_io(fd,&p->ready,sizeof p->ready,false)) goto done;
    p->ready.name[127]=0;
    pthread_mutex_lock(&p->access);
    p->found=true;
    pthread_mutex_unlock(&p->access);
    atomic_store(&p->state,NP_IDLE);
    while(!atomic_load(&p->stop)) {
        if(poll(events,2,-1)<0) { if(errno==EINTR) continue; break; }
        if(events[0].revents || atomic_load(&p->stop)) break;
        eventfd_t value;
        if(eventfd_read(p->wake,&value) || atomic_load(&p->state)!=NP_COPY) break;
        int status=0;
        while(!status) {
            pthread_mutex_lock(&p->access);
            status=atomic_load(&p->stop)?-1:np_read_tile(p);
            pthread_mutex_unlock(&p->access);
            if(!status) usleep(100);
        }
        if(status<0) break;
        u64 now=now_ns()/1000;
        if(!p->tile.score || now+p->ready.peak>=p->end) {
            atomic_store(&p->state,NP_IDLE);
            continue;
        }
        atomic_fetch_add(&p->sent,1);
        if(!np_exchange(fd,p->frame,&p->result,p->input,p->output,p->scale)) break;
        np_unpack(p);
        pthread_mutex_lock(&p->access);
        p->times[p->samples++%LEN(p->times)]=(unsigned)(now_ns()/1000-now);
        pthread_mutex_unlock(&p->access);
        atomic_store(&p->state,NP_DONE);
    }
done:
    if(fd>=0) close(fd);
    np_reap(pid);
    atomic_store(&p->state,NP_DEAD);
    np_release(p);
}

static void np_stop(NpSession *p) {
    if(!atomic_exchange(&p->stop,true) && p->wake>=0) eventfd_write(p->wake,1);
    p->disabled=true;
}

static void np_drop(Swap *s) {
    NpSession *p=s->np;
    if(!p) return;
    np_stop(p);
    // Các lệnh dùng bộ đệm đã xong. Không giữ khóa này khi gọi driver NPU.
    pthread_mutex_lock(&p->access);
    Dev *d=s->d;
    if(p->found) {
        unsigned n=p->samples<LEN(p->times)?p->samples:LEN(p->times);
        for(unsigned i=1;i<n;i++) {
            unsigned v=p->times[i],j=i;
            while(j && p->times[j-1]>v) { p->times[j]=p->times[j-1]; j--; }
            p->times[j]=v;
        }
        unsigned sent=atomic_load(&p->sent);
        fprintf(stderr,"Vigil NPU %s submitted=%u used=%u late=%u median_ms=%.3f gpu_extra_us=%.2f\n",
            p->ready.name,sent,p->used,sent-p->used,n?(p->times[n/2]+p->times[(n-1)/2])/2000.:0.,
            p->windows?fmax(0,p->extra_ns/(double)p->windows-p->base_gpu)/1000.:0.);
    }
    for(int i=0;i<2;i++) {
        Frame *f=i?&p->upload:&p->read;
        if(f->fence) d->vkDestroyFence(d->h,f->fence,NULL);
        if(f->pool) d->vkDestroyCommandPool(d->h,f->pool,NULL);
        if(f->buf) d->vkDestroyBuffer(d->h,f->buf,NULL);
        gpu_free(d,&f->mem);
    }
    if(p->query) d->vkDestroyQueryPool(d->h,p->query,NULL);
    pthread_mutex_unlock(&p->access);
    s->np=NULL;
    np_release(p);
}

static NpSession *np_create(Swap *s,int mode,int level,VkFormat fmt,unsigned w,unsigned h) {
    Dev *d=s->d;
    VkQueueFamilyProperties props[16];
    u32 count=LEN(props);
    d->vkGetPhysicalDeviceQueueFamilyProperties(d->phys,&count,props);
    if(d->family>=count || !props[d->family].timestampValidBits) return NULL;
    NpSession *p=calloc(1,sizeof *p);
    if(!p) return NULL;
    if(pthread_mutex_init(&p->access,NULL)) { free(p); return NULL; }
    atomic_init(&p->refs,1);
    atomic_init(&p->stop,false);
    atomic_init(&p->sent,0);
    atomic_init(&p->state,NP_BOOT);
    p->wake=-1;
    p->dev=d;
    p->fmt=fmt;
    p->dst=s->cfmt;
    p->w=w;
    p->h=h;
    p->scale=mode==NPU_RCAS?1:2;
    p->cfg=(NpConfig){mode,level};
    p->bits=props[d->family].timestampValidBits;
    VkQueryPoolCreateInfo ci={.sType=VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO,
        .queryType=VK_QUERY_TYPE_TIMESTAMP,.queryCount=4*FRAMES};
    if(d->vkCreateQueryPool(d->h,&ci,NULL,&p->query)) { p->query=0; np_stop(p); }
    return p;
}

static void np_sample(NpSession *p,unsigned k,u64 now) {
    u64 dt=now-p->previous;
    p->previous=now;
    if(!p->measured[k]) return;
    p->measured[k]=false;
    Dev *d=p->dev;
    u64 ticks[4],mask=UINT64_MAX>>(64-p->bits);
    unsigned n=p->copied[k]?4:2;
    if(d->vkGetQueryPoolResults(d->h,p->query,4*k,n,sizeof ticks,ticks,8,VK_QUERY_RESULT_64_BIT)) return;
    u64 elapsed=(ticks[1]-ticks[0])&mask;
    if(n==4) elapsed+=(ticks[3]-ticks[2])&mask;
    u64 gpu=(u64)(elapsed*(double)d->props.limits.timestampPeriod);
    if(!gpu || !dt || (!p->running[k] && p->started)) return;
    p->sum_frame+=dt;
    p->sum_gpu+=gpu;
    if(p->running[k]) {
        p->windows++;
        p->extra_ns+=gpu;
    }
    if(++p->count<32) return;
    if(!p->started) {
        p->base_frame=p->sum_frame/32;
        p->base_gpu=p->sum_gpu/32;
        p->started=true;
        p->wake=eventfd(0,EFD_CLOEXEC|EFD_NONBLOCK);
        atomic_fetch_add(&p->refs,1);
        if(p->wake<0 || !thread_start_host(np_worker,p)) {
            np_release(p);
            np_stop(p);
        }
    } else {
        int limit=np_limit(p->sum_frame/32.,p->sum_gpu/32.,p->base_frame,p->base_gpu);
        if(limit) {
            fprintf(stderr,"Vigil NPU stop %s +5%%: %.2f -> %.2f us\n",limit==1?"frame":"GPU",
                (limit==1?p->base_frame:p->base_gpu)/1000.,(limit==1?p->sum_frame:p->sum_gpu)/32000.);
            np_stop(p);
        }
    }
    p->count=0;
    p->sum_frame=p->sum_gpu=0;
}

static void np_stamp(NpSession *p,VkCommandBuffer cmd,unsigned index) {
    Dev *d=p->dev;
    if(!(index&1)) d->vkCmdResetQueryPool(cmd,p->query,index,2);
    d->vkCmdWriteTimestamp2(cmd,VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,p->query,index);
}

static bool np_capture(NpSession *p,unsigned k,VkImage src,VkImageLayout layout) {
    Frame *f=&p->read;
    Dev *d=p->dev;
    if(f->busy && d->vkResetFences(d->h,1,&f->fence)) return false;
    f->busy=false;
    if(frame_room_usage(d,f,4ull*p->w*p->h,0) || frame_init(d,f) || !f->mem.map) return false;
    np_stamp(p,f->cmd,4*k+2);
    VkImageMemoryBarrier2 a=turn(src,layout,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,true,false);
    barriers(d,f->cmd,&a,1,NULL);
    VkBufferImageCopy2 region={.sType=VK_STRUCTURE_TYPE_BUFFER_IMAGE_COPY_2,
        .imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1},.imageExtent={p->w,p->h,1}};
    VkCopyImageToBufferInfo2 copy={.sType=VK_STRUCTURE_TYPE_COPY_IMAGE_TO_BUFFER_INFO_2,
        .srcImage=src,.srcImageLayout=a.newLayout,.dstBuffer=f->buf,.regionCount=1,.pRegions=&region};
    d->vkCmdCopyImageToBuffer2(f->cmd,&copy);
    a=turn(src,a.newLayout,layout,false,false);
    VkMemoryBarrier2 host={.sType=VK_STRUCTURE_TYPE_MEMORY_BARRIER_2,.srcStageMask=VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
        .srcAccessMask=VK_ACCESS_2_TRANSFER_WRITE_BIT,.dstStageMask=VK_PIPELINE_STAGE_2_HOST_BIT,.dstAccessMask=VK_ACCESS_2_HOST_READ_BIT};
    barriers(d,f->cmd,&a,1,&host);
    np_stamp(p,f->cmd,4*k+3);
    if(d->vkEndCommandBuffer(f->cmd) || submit(d,f->cmd,0,0,f->fence,false,0,0)) return false;
    f->busy=true;
    p->frame=p->serial;
    atomic_store(&p->state,NP_COPY);
    return !eventfd_write(p->wake,1);
}

static void np_begin(Swap *s,VkImage src,VkImageLayout layout,VkFormat fmt,
                     unsigned w,unsigned h,int level,int mode) {
    NpSession *p=s->np;
    unsigned k=s->head%FRAMES;
    // Khi đổi cấu hình, thu hồi từng slot sau frame_retire, không chờ cả queue.
    if(p && (p->retiring || p->cfg.mode!=mode || p->cfg.level!=level || p->fmt!=fmt || p->w!=w || p->h!=h)) {
        np_stop(p);
        p->retiring=true;
        p->measured[k]=false;
        for(unsigned i=0;i<FRAMES;i++) if(p->measured[i]) return;
        if(p->read.busy && s->d->vkGetFenceStatus(s->d->h,p->read.fence)==VK_NOT_READY) return;
        np_drop(s);
        p=NULL;
    }
    if(!mode || !self) return;
    if(!p) p=s->np=np_create(s,mode,level,fmt,w,h);
    if(!p || p->disabled) return;
    p->serial++;
    if(p->uploading && p->upload_slot==k) p->uploading=false;
    u64 now=now_ns();
    np_sample(p,k,now);
    int state=atomic_load(&p->state);
    if(state==NP_DEAD) np_stop(p);
    if(p->disabled || (p->started && state==NP_BOOT)) return;
    if(state==NP_DONE) atomic_store(&p->state,state=NP_IDLE);
    p->running[k]=p->started;
    p->copied[k]=false;
    now/=1000;
    if(state==NP_IDLE && now-p->last>=ROI_PERIOD_US && !p->uploading) {
        u64 budget=p->base_frame/1000;
        if(budget>ROI_PERIOD_US) budget=ROI_PERIOD_US;
        if(budget>p->ready.peak+750ull) {
            p->last=now;
            p->end=now+budget-500;
            if(frame_room_usage(s->d,&p->upload,sizeof p->rgba,VK_BUFFER_USAGE_TRANSFER_SRC_BIT) ||
               !p->upload.mem.map || !np_capture(p,k,src,layout)) { np_stop(p); return; }
            p->copied[k]=true;
        }
    }
    p->measured[k]=true;
}

static void np_overlay(Swap *s,Frame *f,unsigned at,Picture area) {
    NpSession *p=s->np;
    unsigned k=s->head%FRAMES;
    if(!p || p->disabled || !p->measured[k]) return;
    Dev *d=s->d;
    if(p->copied[k] && atomic_load(&p->state)==NP_DONE &&
       np_accept(p->serial,p->result,now_ns()/1000,p->end)) {
        unsigned side=ROI_CORE*p->scale;
        GpuMem *m=&p->upload.mem;
        memcpy(m->map,p->rgba,side*side*4);
        VkMappedMemoryRange range={.sType=VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE,
            .memory=m->mem,.offset=m->off,.size=m->size};
        if((m->coherent || !d->vkFlushMappedMemoryRanges(d->h,1,&range)) && now_ns()/1000<p->end) {
            VkImageLayout final=s->fm?VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL:VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
            VkImageMemoryBarrier2 a=turn(s->img[at],final,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,true,true);
            barriers(d,f->cmd,&a,1,NULL);
            VkBufferImageCopy2 region={.sType=VK_STRUCTURE_TYPE_BUFFER_IMAGE_COPY_2,
                .imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1},.imageExtent={side,side,1},
                .imageOffset={area.x+(int)(p->tile.x*p->scale),area.y+(int)(p->tile.y*p->scale),0}};
            VkCopyBufferToImageInfo2 copy={.sType=VK_STRUCTURE_TYPE_COPY_BUFFER_TO_IMAGE_INFO_2,
                .srcBuffer=p->upload.buf,.dstImage=a.image,.dstImageLayout=a.newLayout,.regionCount=1,.pRegions=&region};
            d->vkCmdCopyBufferToImage2(f->cmd,&copy);
            a=turn(s->img[at],a.newLayout,final,false,true);
            barriers(d,f->cmd,&a,1,NULL);
            p->upload_slot=k;
            p->uploading=true;
            p->used++;
        }
    }
    np_stamp(p,f->cmd,4*k+1);
}
