#include "../chen_khung.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>

typedef struct {
    uint64_t last, id, interval, real, generated, attempts, max_error;
    bool busy, lost;
} Target;

static bool enqueue(void *opaque, uint64_t id, uint64_t source, uint64_t at, bool generated) {
    Target *t = opaque;
    assert(source && id > t->id && at > t->last);
    t->id = id;
    if (generated) {
        ++t->attempts;
        if (t->busy) return false;
        ++t->generated;
    } else {
        if (t->lost) return false;
        ++t->real;
    }
    if (t->last && t->interval) {
        uint64_t dt = at-t->last;
        uint64_t err = dt > t->interval ? dt-t->interval : t->interval-dt;
        if (err > t->max_error) t->max_error = err;
    }
    t->last = at;
    return true;
}

static FluidFrame example(void) {
    return (FluidFrame){ .time=1000000000, .period=33333333, .refresh=16666667,
        .budget=2000000, .generation=1, .mode=2, .surface=true, .scene=true,
        .depth=true, .matrix=true, .hud=true, .shaders=true };
}

static FluidReason step(FluidClock *c, Target *t, FluidFrame f, uint64_t cost, uint32_t holes) {
    FluidPlan p = fluid_begin(c,f);
    assert(p.real>=f.time && p.real-f.time<=f.period);
    if (p.middle) assert(p.middle<p.real);
    FluidResult r = {p.source,p.generation,f.time+cost,1000,holes,true};
    FluidReason why = fluid_submit(c,p,r,f.time+(p.middle ? cost : 0),enqueue,t);
    assert(fluid_submit(c,p,r,f.time+cost,enqueue,t)==FM_RESET);
    return why;
}

static void cadence(void) {
    const int fps[] = {20,24,30,40,45,50,60,72,90,120};
    for (size_t k=0;k<sizeof fps/sizeof *fps;k++) {
        FluidFrame f = example();
        f.period = 1000000000u/fps[k];
        f.refresh = f.period/2;
        Target t = {.interval=f.refresh};
        FluidClock c = {0};
        for (uint64_t i=0;i<10000;i++) {
            f.time = 1000000000+i*1000000000/fps[k];
            FluidReason why = step(&c,&t,f,1000000,0);
            assert(why==(i ? FM_OK : FM_START));
            assert(t.last-f.time<=f.period);
        }
        assert(t.real==10000 && t.generated==9999 && t.max_error<=1);
        assert(c.second.real==(uint64_t)fps[k] && c.second.generated==c.second.real);
        assert(c.second.submitted==2*c.second.real && !c.second.dropped);
        printf("%d fps: 10000 real, 9999 generated, max error %llu ns\n",
               fps[k],(unsigned long long)t.max_error);
    }
}

static void fallback(void) {
    FluidMeter m={.active=true,.epoch=100};
    assert(!fluid_window(&m,99));
    ++fluid_window(&m,100)->real;
    ++fluid_window(&m,1000000100)->submitted;
    ++fluid_window(&m,999999999)->displayed;
    assert(fluid_window(&m,100)->real==1 && fluid_window(&m,100)->displayed==1);
    assert(!fluid_window(&m,100)->submitted && !fluid_window(&m,3000000100ull)->real);
    assert(!fluid_window(&m,100));
    FluidFrame f = example();
    FluidClock c = {0};
    Target t = {0};
#define NEXT(expected) do { f.time+=f.period; assert(step(&c,&t,f,0,0)==(expected)); } while (0)
    f.mode=0;
    NEXT(FM_OFF);
    assert(t.last==f.time && t.real==1 && !t.attempts);
    f.mode=2;
    NEXT(FM_START);
    f.time+=f.period;
    assert(step(&c,&t,f,f.budget+1,0)==FM_LATE && !t.attempts);
    assert(t.last==f.time+f.budget+1);
    NEXT(FM_START);
    t.busy=true;
    NEXT(FM_BUSY);
    t.busy=false;
    NEXT(FM_START);
    f.time+=f.period;
    assert(step(&c,&t,f,0,11)==FM_HOLES);
    assert(c.current.dropped==3 && !c.current.generated);
    NEXT(FM_START);
    f.cut=true; NEXT(FM_CUT); f.cut=false;
    f.hud=false; NEXT(FM_HUD); f.hud=true;
    f.matrix=false; NEXT(FM_DATA); f.matrix=true;
    f.depth=false; NEXT(FM_DATA); f.depth=true;
    f.shaders=false; NEXT(FM_SHADER); f.shaders=true;
    NEXT(FM_START);
    ++f.generation; NEXT(FM_RESET);
    f.refresh=8333333; NEXT(FM_RESET);
    f.refresh=16666667; NEXT(FM_RESET);
    f.surface=false; NEXT(FM_SURFACE); f.surface=true;
    NEXT(FM_START);
    NEXT(FM_OK);
    uint64_t before=t.generated;
    for (int i=0;i<100;i++) {
        f.time += i%2 ? 16000000 : 50000000;
        step(&c,&t,f,0,0);
    }
    assert(t.generated==before);
    f.mode=0; NEXT(FM_OFF);
    f.mode=2; NEXT(FM_START);
    f.time+=16000000;
    assert(step(&c,&t,f,0,0)==FM_CADENCE);
    NEXT(FM_START);
    f.time+=f.period;
    FluidPlan stale=fluid_begin(&c,f);
    ++f.generation;
    f.surface=false;
    NEXT(FM_SURFACE);
    assert(fluid_submit(&c,stale,(FluidResult){0},f.time,enqueue,&t)==FM_RESET);
    f.surface=true;
    NEXT(FM_START);
    t.lost=true;
    NEXT(FM_SURFACE);
    t.lost=false;
    NEXT(FM_START);
    f.budget=f.period/2+1;
    NEXT(FM_CADENCE);
#undef NEXT
    puts("fallback OK");
}

#ifdef FLUID_VK
#ifdef _WIN32
#include <vulkan_core.h>
#else
#include <vulkan/vulkan_core.h>
#endif
static void compute_test(void);
#endif
int main(void) {
    setbuf(stdout,NULL);
    cadence();
    fallback();
#ifdef FLUID_VK
    compute_test();
#endif
    return 0;
}

#ifdef FLUID_VK
#define VK_CHECK(call) do { VkResult rc_=(call); if (rc_!=VK_SUCCESS) { \
    fprintf(stderr,"%s failed: %d\n",#call,(int)rc_); exit(1); } } while (0)
enum { W=64, H=32, N=W*H };
typedef struct { float x,y,z,w; } Vec;
typedef struct { float matrix[2][16], jitter[4]; Vec image[2*N]; } Scene;
typedef struct { uint32_t holes, hud[N], image[N]; } Output;

static VkPipeline load_pipeline(VkDevice device,VkPipelineLayout layout,const char *file) {
    uint32_t code[16384];
    FILE *fp=fopen(file,"rb");
    assert(fp);
    size_t length=fread(code,1,sizeof code,fp);
    assert(feof(fp) && length && !(length%4));
    fclose(fp);
    VkShaderModule module;
    VkShaderModuleCreateInfo shader={.sType=VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
        .codeSize=length,.pCode=code};
    VK_CHECK(vkCreateShaderModule(device,&shader,NULL,&module));
    VkComputePipelineCreateInfo info={.sType=VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,
        .stage={.sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
                .stage=VK_SHADER_STAGE_COMPUTE_BIT,.module=module,.pName="main"},
        .layout=layout};
    VkPipeline pipeline;
    VK_CHECK(vkCreateComputePipelines(device,VK_NULL_HANDLE,1,&info,NULL,&pipeline));
    vkDestroyShaderModule(device,module,NULL);
    return pipeline;
}

static void fill(Scene *s, Output *out, int test) {
    memset(s,0,sizeof *s);
    memset(out,0,sizeof *out);
    for (int side=0;side<2;side++) {
        float *m=s->matrix[side];
        m[0]=m[5]=m[10]=m[15]=1;
        if (test==0) m[12]=(side ? -4.0f : 4.0f)/W;
        if (test==3) {
            float angle=side ? -0.015f : 0.015f;
            m[0]=m[5]=cosf(angle);
            m[1]=sinf(angle)*W/H;
            m[4]=-sinf(angle)*H/W;
            m[12]=(side ? -4.0f*m[0] : 4.0f)/W;
            m[13]=side ? -4.0f*m[1]/W : 0;
        }
        for (int y=0;y<H;y++) for (int x=0;x<W;x++) {
            int u=x-2*side;
            Vec color={0,0,1,0.8f};
            if (test==0 || test==3) color.x=(float)((u+W)%W)/W;
            int dx=x-12-(test==3 ? 6 : 4)*side;
            if (test && dx>=0 && dx<12 && y>=8 && y<24)
                color=(Vec){1,(float)dx/12,0,0.4f};
            if (test==2 && x>=19 && x<=21) color=(Vec){0,1,0,0.1f};
            if (test==4) color=side ? (Vec){1,1,1,0.5f} : (Vec){0,0,0,0.5f};
            s->image[side*N+y*W+x]=color;
        }
    }
    if (test==1 || test==2) {
        for (int x=15;x<=23;x++) out->hud[10*W+x]=0xff298affu;
        for (int y=10;y<20;y++) out->hud[y*W+19]=0xff298affu;
    }
}

static void check_image(Vec *v, Output *o, int test) {
    printf("scene %d: %u holes\n",test,o->holes);
    if (test==4) {
        assert(o->holes==N);
        return;
    }
    if (!test) {
        float worst=0;
        for (int side=0;side<2;side++) for (int y=0;y<H;y++) for (int x=2;x<W-2;x++) {
            int i=side*N+y*W+x;
            float e=fabsf(v[i].x*W-(side ? -2.0f : 2.0f))+fabsf(v[i].y*H);
            worst=fmaxf(e,worst);
            assert(v[i].w==1 && v[2*N+i].x==v[i].x && v[2*N+i].y==v[i].y);
        }
        printf("camera max error %.4f px\n",worst);
        assert(worst<1);
    } else if (test==3) {
        for (int side=0;side<2;side++) for (int y=0;y<H;y++) for (int x=2;x<W-2;x++) {
            int i=side*N+y*W+x;
            Vec cam=v[i], total=v[2*N+i];
            float residual=(total.x-cam.x)*W;
            if (y<8 || y>=24) assert(residual==0 && total.y==cam.y);
            else if (x>=12+side*6 && x<24+side*6)
                assert(fabsf(residual-(side ? -4.0f : 4.0f))<0.01f);
        }
    } else {
        for (int i=0;i<N;i++) if (o->hud[i]) assert(o->image[i]==o->hud[i]);
        for (int y=8;y<24;y++) {
            if (test==1) {
                for (int x=12;x<24;x++) {
                    int i=y*W+x;
                    assert(fabsf(v[2*N+i].x*W-4)<0.1f);
                    assert(fabsf(v[3*N+i+4].x*W+4)<0.1f);
                    if (!o->hud[i+2]) assert((o->image[i+2]&255)==255);
                }
                assert(o->image[y*W+13]==0xffff0000u && o->image[y*W+26]==0xffff0000u);
            } else if (y>=20) {
                for (int x=19;x<=21;x++) assert(o->image[y*W+x]==0xff00ff00u);
                for (int x=14;x<26;x++) if (x<19 || x>21) assert((o->image[y*W+x]&255)==255);
            }
        }
    }
    assert(o->holes<=N/100);
}

typedef struct {
    Target timing;
    const uint32_t *a, *b, *middle;
    uint32_t output[3][N];
    unsigned used;
} Sink;

static bool show_image(void *ctx, uint64_t id, uint64_t source, uint64_t at, bool generated) {
    Sink *s=ctx;
    assert(s->used<3);
    const uint32_t *pixels=generated ? s->middle : source==1 ? s->a : s->b;
    memcpy(s->output[s->used++],pixels,sizeof s->output[0]);
    return enqueue(&s->timing,id,source,at,generated);
}

static void present_pair(const Scene *scene,const Output *out,bool steady_hud) {
    uint32_t real[2*N];
    for (int i=0;i<2*N;i++) {
        Vec p=scene->image[i];
        real[i]=0xff000000u | (uint32_t)roundf(p.x*255) |
                ((uint32_t)roundf(p.y*255)<<8) | ((uint32_t)roundf(p.z*255)<<16);
        if (out->hud[i%N] && (i>=N || steady_hud)) real[i]=out->hud[i%N];
    }
    for (int mode=0;mode<=2;mode+=2) {
        Sink s={.a=real,.b=real+N,.middle=out->image};
        FluidClock clock={0};
        FluidFrame f=example();
        f.mode=(unsigned)mode;
        for (int k=0;k<2;k++,f.time+=f.period) {
            FluidPlan plan=fluid_begin(&clock,f);
            FluidResult r={plan.source,f.generation,f.time,N,out->holes,true};
            FluidReason why=fluid_submit(&clock,plan,r,f.time,show_image,&s);
            FluidReason expected=out->holes>N/100 ? FM_HOLES : FM_OK;
            assert(why==(mode ? (k ? expected : FM_START) : FM_OFF));
        }
        bool generated=mode && out->holes<=N/100;
        assert(s.used==(generated ? 3u : 2u) && s.timing.real==2);
        assert(!memcmp(s.output[0],real,sizeof s.output[0]));
        assert(!memcmp(s.output[s.used-1],real+N,sizeof s.output[0]));
        if (generated) assert(!memcmp(s.output[1],out->image,sizeof s.output[0]));
    }
}

static void compute_test(void) {
    VkInstance instance;
    VkInstanceCreateInfo ii={.sType=VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    VK_CHECK(vkCreateInstance(&ii,NULL,&instance));
    uint32_t count=0;
    VK_CHECK(vkEnumeratePhysicalDevices(instance,&count,NULL));
    assert(count);
    VkPhysicalDevice *list=calloc(count,sizeof *list);
    assert(list);
    VK_CHECK(vkEnumeratePhysicalDevices(instance,&count,list));
    VkPhysicalDevice gpu=list[0];
    free(list);
    VkPhysicalDeviceProperties props;
    vkGetPhysicalDeviceProperties(gpu,&props);
    printf("Vulkan %s driver %u\n",props.deviceName,props.driverVersion);
    VkQueueFamilyProperties families[64];
    count=64;
    vkGetPhysicalDeviceQueueFamilyProperties(gpu,&count,families);
    uint32_t family=0;
    while (family<count && !(families[family].queueFlags & VK_QUEUE_COMPUTE_BIT)) ++family;
    assert(family<count);
    float priority=1;
    VkDeviceQueueCreateInfo qi={.sType=VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
        .queueFamilyIndex=family,.queueCount=1,.pQueuePriorities=&priority};
    VkDeviceCreateInfo di={.sType=VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
        .queueCreateInfoCount=1,.pQueueCreateInfos=&qi};
    VkDevice device;
    VK_CHECK(vkCreateDevice(gpu,&di,NULL,&device));
    VkQueue queue;
    vkGetDeviceQueue(device,family,0,&queue);
    VkPhysicalDeviceMemoryProperties mem;
    vkGetPhysicalDeviceMemoryProperties(gpu,&mem);
    VkBuffer buffers[3];
    VkDeviceMemory allocations[3];
    void *mapped[3];
    VkDeviceSize sizes[]={sizeof(Scene),4*N*sizeof(Vec),sizeof(Output)};
    VkDescriptorSetLayoutBinding bindings[3];
    VkDescriptorBufferInfo descriptors[3];
    for (uint32_t i=0;i<3;i++) {
        VkBufferCreateInfo bi={.sType=VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
            .size=sizes[i],.usage=VK_BUFFER_USAGE_STORAGE_BUFFER_BIT};
        VK_CHECK(vkCreateBuffer(device,&bi,NULL,&buffers[i]));
        VkMemoryRequirements req;
        vkGetBufferMemoryRequirements(device,buffers[i],&req);
        uint32_t type=0, flags=VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
        while (type<mem.memoryTypeCount && (!(req.memoryTypeBits & (1u<<type)) ||
               (mem.memoryTypes[type].propertyFlags&flags)!=flags)) ++type;
        assert(type<mem.memoryTypeCount);
        VkMemoryAllocateInfo ai={.sType=VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
            .allocationSize=req.size,.memoryTypeIndex=type};
        VK_CHECK(vkAllocateMemory(device,&ai,NULL,&allocations[i]));
        VK_CHECK(vkBindBufferMemory(device,buffers[i],allocations[i],0));
        VK_CHECK(vkMapMemory(device,allocations[i],0,sizes[i],0,&mapped[i]));
        bindings[i]=(VkDescriptorSetLayoutBinding){i,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1,VK_SHADER_STAGE_COMPUTE_BIT,NULL};
        descriptors[i]=(VkDescriptorBufferInfo){buffers[i],0,sizes[i]};
    }
    VkDescriptorSetLayout set_layout;
    VkDescriptorSetLayoutCreateInfo si={.sType=VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
        .bindingCount=3,.pBindings=bindings};
    VK_CHECK(vkCreateDescriptorSetLayout(device,&si,NULL,&set_layout));
    VkDescriptorPool pool;
    VkDescriptorPoolSize storage={VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,3};
    VkDescriptorPoolCreateInfo pi={.sType=VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
        .maxSets=1,.poolSizeCount=1,.pPoolSizes=&storage};
    VK_CHECK(vkCreateDescriptorPool(device,&pi,NULL,&pool));
    VkDescriptorSet set;
    VkDescriptorSetAllocateInfo sa={.sType=VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
        .descriptorPool=pool,.descriptorSetCount=1,.pSetLayouts=&set_layout};
    VK_CHECK(vkAllocateDescriptorSets(device,&sa,&set));
    VkWriteDescriptorSet write={.sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
        .dstSet=set,.descriptorCount=3,.descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,.pBufferInfo=descriptors};
    vkUpdateDescriptorSets(device,1,&write,0,NULL);
    VkPipelineLayout layout;
    VkPushConstantRange range={VK_SHADER_STAGE_COMPUTE_BIT,0,16};
    VkPipelineLayoutCreateInfo li={.sType=VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
        .setLayoutCount=1,.pSetLayouts=&set_layout,.pushConstantRangeCount=1,.pPushConstantRanges=&range};
    VK_CHECK(vkCreatePipelineLayout(device,&li,NULL,&layout));

    VkCommandPool commands;
    VkCommandPoolCreateInfo ci={.sType=VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,.queueFamilyIndex=family};
    VK_CHECK(vkCreateCommandPool(device,&ci,NULL,&commands));
    VkCommandBuffer cmd;
    VkCommandBufferAllocateInfo ca={.sType=VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
        .commandPool=commands,.commandBufferCount=1,.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY};
    VK_CHECK(vkAllocateCommandBuffers(device,&ca,&cmd));
    VkCommandBufferBeginInfo begin={.sType=VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    VK_CHECK(vkBeginCommandBuffer(cmd,&begin));
    vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,layout,0,1,&set,0,NULL);
    struct { int w,h,r; float gain; } push={W,H,6,1};
    vkCmdPushConstants(cmd,layout,VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof push,&push);
    const char *names[]={"van_toc.comp.spv","flow.comp.spv","giua.comp.spv"};
    VkPipeline pipelines[3];
    for (int i=0;i<3;i++) {
        pipelines[i]=load_pipeline(device,layout,names[i]);
        vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,pipelines[i]);
        vkCmdDispatch(cmd,W/8,H/8,i==2 ? 1 : 2);
        VkMemoryBarrier barrier={.sType=VK_STRUCTURE_TYPE_MEMORY_BARRIER,
            .srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT,
            .dstAccessMask=VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_HOST_READ_BIT};
        vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
            VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT|VK_PIPELINE_STAGE_HOST_BIT,0,1,&barrier,0,NULL,0,NULL);
    }
    VK_CHECK(vkEndCommandBuffer(cmd));
    VkSubmitInfo submit={.sType=VK_STRUCTURE_TYPE_SUBMIT_INFO,.commandBufferCount=1,.pCommandBuffers=&cmd};
    VkFence fence;
    VkFenceCreateInfo fi={.sType=VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    VK_CHECK(vkCreateFence(device,&fi,NULL,&fence));
    for (int i=0;i<5;i++) {
        fill(mapped[0],mapped[2],i);
        VK_CHECK(vkQueueSubmit(queue,1,&submit,fence));
        VK_CHECK(vkWaitForFences(device,1,&fence,VK_TRUE,30000000000ull));
        VK_CHECK(vkResetFences(device,1,&fence));
        check_image(mapped[1],mapped[2],i);
        present_pair(mapped[0],mapped[2],i==2);
    }
    VK_CHECK(vkResetCommandPool(device,commands,0));
    VkPipeline final=load_pipeline(device,layout,"anh_cuoi.comp.spv");
    VK_CHECK(vkBeginCommandBuffer(cmd,&begin));
    vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,layout,0,1,&set,0,NULL);
    vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,final);
    for (int phase=0;phase<2;phase++) {
        int params[]={W,H,1,phase};
        vkCmdPushConstants(cmd,layout,VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof params,params);
        vkCmdDispatch(cmd,phase ? W/8 : W/32,phase ? H/8 : H/32,phase ? 1 : 2);
        VkMemoryBarrier barrier={.sType=VK_STRUCTURE_TYPE_MEMORY_BARRIER,
            .srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT,
            .dstAccessMask=VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_HOST_READ_BIT};
        vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
            VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT|VK_PIPELINE_STAGE_HOST_BIT,0,1,&barrier,0,NULL,0,NULL);
    }
    VK_CHECK(vkEndCommandBuffer(cmd));
    uint32_t *img=mapped[0], *stats=mapped[1];
    for (int test=0;test<4;test++) {
        int cut=test==2;
        stats[0]=stats[1]=0;
        for (int side=0;side<2;side++) for (int y=0;y<H;y++) for (int x=0;x<W;x++) {
            int left=test==3 ? 8 : 8+4*(side^(test==1));
            uint32_t color=x>=left && x<left+8 && y>=8 && y<16 ? 0xffffffff : 0xff000000;
            if ((y==3 && x>=2 && x<=8) || (x==5 && y>=3 && y<=9)) color=0xff1259dc;
            img[side*N+y*W+x]=cut ? (side ? 0xffffffff : 0xff000000) : color;
        }
        VK_CHECK(vkQueueSubmit(queue,1,&submit,fence));
        VK_CHECK(vkWaitForFences(device,1,&fence,VK_TRUE,30000000000ull));
        VK_CHECK(vkResetFences(device,1,&fence));
        assert((stats[0]!=0)==(test!=3) && (stats[1]*5>=2*N/16)==cut);
        if (cut || test==3) {
            assert(!memcmp(img+2*N,img+N,N*sizeof *img));
            continue;
        }
        for (int y=0;y<H;y++) for (int x=0;x<W;x++) {
            int i=y*W+x;
            if (img[i]==img[N+i]) assert(img[2*N+i]==img[i]);
            if (y>=8 && y<16 && x>=8 && x<20) {
                uint32_t expected=x>=10 && x<18 ? 0xffffffff : 0xff000000;
                if (img[2*N+i]!=expected) fprintf(stderr,"(%d,%d) %08x\n",x,y,img[2*N+i]);
                assert(img[2*N+i]==expected);
            }
        }
    }
    puts("Final image OK");
    vkDestroyPipeline(device,final,NULL);
    vkDestroyFence(device,fence,NULL);
    vkDestroyCommandPool(device,commands,NULL);
    for (int i=0;i<3;i++) {
        vkDestroyPipeline(device,pipelines[i],NULL);
        vkUnmapMemory(device,allocations[i]);
        vkDestroyBuffer(device,buffers[i],NULL);
        vkFreeMemory(device,allocations[i],NULL);
    }
    vkDestroyPipelineLayout(device,layout,NULL);
    vkDestroyDescriptorPool(device,pool,NULL);
    vkDestroyDescriptorSetLayout(device,set_layout,NULL);
    vkDestroyDevice(device,NULL);
    vkDestroyInstance(instance,NULL);
    puts("Vulkan OK");
}
#endif
