#include <stdint.h>
#include <vulkan/vulkan.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
enum { W=1600,H=720,N=W*H };
#define VK_CHECK(call) do { VkResult rc_=(call); if (rc_!=VK_SUCCESS) { \
    fprintf(stderr,"%s failed: %d\n",#call,(int)rc_); exit(1); } } while (0)
static VkPipeline load_pipeline(VkDevice device,VkPipelineLayout layout,const char *file) {
    uint32_t code[32768];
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

// Default mode checks exact equivalence. --fast compares R16b phases 0/1
// in old.spv with R17 phases 2/3 in new.spv and checks image quality.
// Timing always excludes the CPU oracle, validation and host-side test setup.
static int hud(int x,int y) {
    return (x>=24 && x<384 && y>=24 && y<44) ||
           (abs(x-W/2)<=1 && abs(y-H/2)<=18) || (abs(y-H/2)<=1 && abs(x-W/2)<=18);
}

static uint32_t texture(int x,int y) {
    // Mathematical floor for negative offsets too. Keep data identical to
    // scenes 0..4 of the original benchmark at non-negative coordinates.
    uint32_t u=(x<0?(x-2)/3:x/3), v=(y<0?(y-2)/3:y/3);
    uint32_t val=(u+v*8191u)*2654435761u;
    return 0xff000000u | ((val^(val>>16))&0xffffffu);
}
static uint32_t average(uint32_t a,uint32_t b) {
    return (a&b)+(((a^b)&0xfefefefeu)>>1);
}

// t=0/2 for input, t=1 is the true halfway pose. Resample odd
// translations halfway between adjacent texels, not between frames.
static uint32_t render(int scene,int x,int y,int t) {
    if(scene==9) return t?0xffe0e0e0u:0xff121212u;
    if(scene>=7 && hud(x,y)) return y<44?0xff41c019u:0xffffffffu;
    if(scene==10) {
        // Vật gần đi sang phải, vật sau đi sang trái, nền vẫn chuyển động.
        int front=x-6*t, back=x+4*t;
        if(front>=540 && front<840 && y>=200 && y<530)
            return texture(front,y)^0x00ff0000u;
        if(back>=770 && back<1090 && y>=120 && y<450)
            return texture(back,y)^0x0000ffffu;
    }
    int dx=scene==1?4:scene==2?7:scene==4?3:scene==7?-4:8;
    int dy=scene==8?-4:0;
    int u=x+dx*t/2, v=y+dy*t/2;
    uint32_t a=texture(u,v);
    return dx*t%2?average(a,texture(u+1,v)):a;
}
static unsigned rgb_error(uint32_t a,uint32_t b) {
    unsigned error=0;
    for(int c=0;c<24;c+=8) error+=abs((int)((a>>c)&255)-(int)((b>>c)&255));
    return error;
}
typedef struct {
    double mae,copy,blend;
    unsigned hud_errors,invalid,copy_delta;
    int accepted;
} Score;

static Score score(int scene,int variant,const uint32_t *im,const uint32_t *output,const uint32_t *stat,int w,int h,int cells) {
    int n=w*h,truth=scene==1 || scene==2 || scene==4 || scene==7 || scene==8 || scene==10;
    uint64_t err=0,copy=0,blend=0;
    unsigned samples=0;
    Score s={.accepted=stat[0] && (uint64_t)stat[1]*5 < 2u*cells};
    if(stat[0]>(unsigned)cells || stat[1]>2u*cells) ++s.invalid;
    for(int y=0;y<h;y++) for(int x=0;x<w;x++){
        int i=y*w+x;
        uint32_t a=im[i],b=im[n+i],out=output[i];
        s.invalid+=(out>>24)!=255;
        s.copy_delta+=out!=b;
        if(((scene==5 || scene==6) && (x<80 || y<80)) ||
           ((scene==7 || scene==8 || scene==10) && hud(x,y))) {
            s.hud_errors+=out!=b;
            continue;
        }
        if(!truth) continue;
        // Chỉ tính tại biên hai vật, kể cả đoạn chồng lấp.
        if(scene==10 && !((y>=200 && y<530 && (abs(x-546)<=14 || abs(x-846)<=14)) ||
                          (y>=120 && y<450 && (abs(x-766)<=14 || abs(x-1086)<=14)))) continue;
        uint32_t mid=render(scene,x,y,1);
        err+=rgb_error(out,mid);
        copy+=rgb_error(b,mid);
        blend+=rgb_error(average(a,b),mid);
        ++samples;
    }
    s.mae=samples?err/(3.*samples):-1.;
    s.copy=samples?copy/(3.*samples):-1.;
    s.blend=samples?blend/(3.*samples):-1.;
    printf("quality scene=%d version=%d accepted=%d mae=%.4f copy_mae=%.4f blend_mae=%.4f hud_errors=%u invalid=%u copy_delta=%u\n",
           scene,variant,s.accepted,s.mae,s.copy,s.blend,s.hud_errors,s.invalid,s.copy_delta);
    return s;
}
static int passes(int scene,Score old,Score fast) {
    if(fast.invalid || fast.hud_errors) return 0;
    if(scene==0 || scene==3 || scene==9) return !fast.accepted && !fast.copy_delta;
    if(!fast.accepted || !fast.copy_delta) return 0;
    // A valid middle image must actually improve on copying or blending.
    // Allow up to two extra 8-bit channel levels vs an accepted reference.
    if(fast.mae>=0 && (fast.mae>=fast.copy || fast.mae>=fast.blend ||
                       (old.accepted && fast.mae>old.mae+2.))) return 0;
    return 1;
}

int main(int argc,char **argv) {
    int fast=argc==2 && !strcmp(argv[1],"--fast"),failed=0;
    if(argc!=1 && !fast) { fprintf(stderr,"Usage: %s [--fast]\n",argv[0]); return 1; }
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
    void *mapped[3]={0};
    VkDeviceSize sizes[]={13*N,8,13*N};
    VkDescriptorSetLayoutBinding bindings[2];
    VkDescriptorBufferInfo descriptors[2];
    for (uint32_t i=0;i<3;i++) {
        VkBufferCreateInfo bi={.sType=VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
            .size=sizes[i],.usage=VK_BUFFER_USAGE_STORAGE_BUFFER_BIT};
        // Ảnh tính toán ở bộ nhớ GPU như trong game. Buffer 2 chỉ để chuyển dữ liệu.
        if(i==2) bi.usage=0;
        if(i!=1) bi.usage|=VK_BUFFER_USAGE_TRANSFER_DST_BIT|VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
        VK_CHECK(vkCreateBuffer(device,&bi,NULL,&buffers[i]));
        VkMemoryRequirements req;
        vkGetBufferMemoryRequirements(device,buffers[i],&req);
        uint32_t type=0, flags=VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
        if(!i) flags=VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
        while (type<mem.memoryTypeCount && (!(req.memoryTypeBits & (1u<<type)) ||
               (mem.memoryTypes[type].propertyFlags&flags)!=flags)) ++type;
        assert(type<mem.memoryTypeCount);
        for(uint32_t k=type;i && k<mem.memoryTypeCount;k++) {
            uint32_t preferred=flags|VK_MEMORY_PROPERTY_HOST_CACHED_BIT;
            if((req.memoryTypeBits & (1u<<k)) && (mem.memoryTypes[k].propertyFlags&preferred)==preferred) {
                type=k;
                break;
            }
        }
        VkMemoryAllocateInfo ai={.sType=VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
            .allocationSize=req.size,.memoryTypeIndex=type};
        VK_CHECK(vkAllocateMemory(device,&ai,NULL,&allocations[i]));
        VK_CHECK(vkBindBufferMemory(device,buffers[i],allocations[i],0));
        if(i) VK_CHECK(vkMapMemory(device,allocations[i],0,sizes[i],0,&mapped[i]));
        if(i==2) continue;
        bindings[i]=(VkDescriptorSetLayoutBinding){i,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1,VK_SHADER_STAGE_COMPUTE_BIT,NULL};
        descriptors[i]=(VkDescriptorBufferInfo){buffers[i],0,sizes[i]};
    }
    VkDescriptorSetLayout set_layout;
    VkDescriptorSetLayoutCreateInfo si={.sType=VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
        .bindingCount=2,.pBindings=bindings};
    VK_CHECK(vkCreateDescriptorSetLayout(device,&si,NULL,&set_layout));
    VkDescriptorPool pool;
    VkDescriptorPoolSize storage={VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,2};
    VkDescriptorPoolCreateInfo pi={.sType=VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
        .maxSets=1,.poolSizeCount=1,.pPoolSizes=&storage};
    VK_CHECK(vkCreateDescriptorPool(device,&pi,NULL,&pool));
    VkDescriptorSet set;
    VkDescriptorSetAllocateInfo sa={.sType=VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
        .descriptorPool=pool,.descriptorSetCount=1,.pSetLayouts=&set_layout};
    VK_CHECK(vkAllocateDescriptorSets(device,&sa,&set));
    VkWriteDescriptorSet write={.sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
        .dstSet=set,.descriptorCount=2,.descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,.pBufferInfo=descriptors};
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

    assert(families[family].timestampValidBits);
    VkQueryPool qp;
    VkQueryPoolCreateInfo q={.sType=VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO,.queryType=VK_QUERY_TYPE_TIMESTAMP,.queryCount=3};
    VK_CHECK(vkCreateQueryPool(device,&q,NULL,&qp));
    VkPipeline pipes[]={load_pipeline(device,layout,"old.spv"),load_pipeline(device,layout,"new.spv")};
    uint32_t *im=malloc(8*N), *staging=mapped[2], *stat=mapped[1], *ref=malloc(5*N), saved[2]={0};
    uint32_t *candidate=fast?malloc(5*N):NULL,fast_stats[2]={0};
    assert(im && ref && (!fast || candidate));
    for(int scene=0;scene<11;scene++){
        Score scores[2]={{0}};
        int w=scene==4 ? W-1 : W,h=scene==4 ? H-3 : H;
        int n=w*h,cells=((w+3)/4)*((h+3)/4);
        for(int side=0;side<2;side++) for(int y=0;y<h;y++) for(int x=0;x<w;x++){
            if(scene>=7){
                im[side*n+y*w+x]=render(scene,x,y,side*2);
                continue;
            }
            int u=x+side*(scene==0?0:scene==1?4:scene==2?7:scene==3?80:3);
            uint32_t val=(u/3+y/3*8191u)*2654435761u;
            val^=val>>16;
            if(scene>=5){
                u=x+side*((y/80)%12-6);
                if(y<80 || x<80)u=x;
                val=(u*17+y*53)^((u/9+y/17)*104729);
                if(scene==6 && side && y>=80 && x>=80) val^=(x*y)&0x0f0f0f;
            }
            im[side*n+y*w+x]=0xff000000|(val&0xffffff);
        }
        int current=scene%2;
        memcpy(staging+current*n,im+n,4*n);
        memcpy(staging+(1-current)*n,im,4*n);
        int errors=0;
        for(int i=0;i<10;i++){
            int v=(i^(i>>1))&1;
            // A no-op output shader must not inherit a valid result from its peer.
            memset(staging+2*n,0,4*n+8*cells);
            VK_CHECK(vkResetCommandPool(device,commands,0));
            VK_CHECK(vkBeginCommandBuffer(cmd,&begin));
            vkCmdResetQueryPool(cmd,qp,0,3);
            vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,layout,0,1,&set,0,NULL);
            vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,pipes[v]);
            VkBufferCopy upload={0,0,12u*n+8u*cells};
            vkCmdCopyBuffer(cmd,buffers[2],buffers[0],1,&upload);
            VkMemoryBarrier ready={.sType=VK_STRUCTURE_TYPE_MEMORY_BARRIER,
                .srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT,
                .dstAccessMask=VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT};
            vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                                 0,1,&ready,0,NULL,0,NULL);
            vkCmdWriteTimestamp(cmd,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,qp,0);
            for(int phase=0;phase<2;phase++){
                int params[]={w,h,current,phase+(fast && v ? 2 : 0)},step=phase?8:32;
                vkCmdPushConstants(cmd,layout,VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof params,params);
                vkCmdDispatch(cmd,(w+step-1)/step,(h+step-1)/step,(phase || (fast && v))?1:2);
                VkMemoryBarrier barrier={.sType=VK_STRUCTURE_TYPE_MEMORY_BARRIER,
                    .srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT,
                    .dstAccessMask=VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_HOST_READ_BIT|VK_ACCESS_TRANSFER_READ_BIT};
                vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                    VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT|VK_PIPELINE_STAGE_HOST_BIT|VK_PIPELINE_STAGE_TRANSFER_BIT,0,1,&barrier,0,NULL,0,NULL);
                vkCmdWriteTimestamp(cmd,VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,qp,phase+1);
            }
            VkBufferCopy download={8u*n,8u*n,4u*n+8u*cells};
            vkCmdCopyBuffer(cmd,buffers[0],buffers[2],1,&download);
            ready.dstAccessMask=VK_ACCESS_HOST_READ_BIT;
            vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_HOST_BIT,
                                 0,1,&ready,0,NULL,0,NULL);
            VK_CHECK(vkEndCommandBuffer(cmd));
            VkSubmitInfo submit={.sType=VK_STRUCTURE_TYPE_SUBMIT_INFO,.commandBufferCount=1,.pCommandBuffers=&cmd};
            stat[0]=stat[1]=0;
            VK_CHECK(vkQueueSubmit(queue,1,&submit,VK_NULL_HANDLE));
            VK_CHECK(vkQueueWaitIdle(queue));
            uint64_t ts[3],mask=UINT64_MAX>>(64-families[family].timestampValidBits);
            VK_CHECK(vkGetQueryPoolResults(device,qp,0,3,sizeof ts,ts,8,VK_QUERY_RESULT_64_BIT));
            uint32_t *baseline=fast && v?candidate:ref,*counts=fast && v?fast_stats:saved;
            if(i==0 || (fast && i==1)) {
                memcpy(baseline,staging+2*n,4*n+8*cells);
                memcpy(counts,stat,8);
                if(fast) scores[v]=score(scene,v,im,baseline,stat,w,h,cells);
            } else if(memcmp(baseline,staging+2*n,4*n+8*cells)||memcmp(stat,counts,8)) errors++;
            if(i>=2)printf("%d %d %.4f %.4f %u %u\n",scene,v,((ts[1]-ts[0])&mask)*props.limits.timestampPeriod/1e6,
                ((ts[2]-ts[0])&mask)*props.limits.timestampPeriod/1e6,stat[0],stat[1]);
        }
        printf("scene %d mismatch %d\n",scene,errors);
        int ok=!errors && (!fast || passes(scene,scores[0],scores[1]));
        printf("verdict scene=%d %s\n",scene,ok?"PASS":"FAIL");
        failed+=!ok;
    }
    free(im);
    free(candidate);
    free(ref);
    vkDestroyQueryPool(device,qp,NULL);
    for(int i=0;i<2;i++) vkDestroyPipeline(device,pipes[i],NULL);
    vkDestroyCommandPool(device,commands,NULL);
    for (int i=0;i<3;i++) {
        if(mapped[i]) vkUnmapMemory(device,allocations[i]);
        vkDestroyBuffer(device,buffers[i],NULL);
        vkFreeMemory(device,allocations[i],NULL);
    }
    vkDestroyPipelineLayout(device,layout,NULL);
    vkDestroyDescriptorPool(device,pool,NULL);
    vkDestroyDescriptorSetLayout(device,set_layout,NULL);
    vkDestroyDevice(device,NULL);
    vkDestroyInstance(instance,NULL);
    printf("fluid_bench %s %s (%d failed)\n",fast?"fast":"exact",failed?"FAIL":"PASS",failed);
    return failed?2:0;
}
