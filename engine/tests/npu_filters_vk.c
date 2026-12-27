// Bài thử độc lập, không cần AHB hay NPU. Chạy trong tiến trình riêng.
#include <vulkan/vulkan_core.h>
#include <stdint.h>
#include <stdio.h>
#include <math.h>
#include <string.h>

static const uint32_t shader[]=
#include "../npu_spv.inc"
;
#define ST(x) .sType=VK_STRUCTURE_TYPE_##x
#define CHECK(x) do { if(!(x)) { printf("FAIL line %d: %s\n",__LINE__,#x); return 1; } } while(0)
#define VK(x) CHECK((x)==VK_SUCCESS)
enum { BYTES=4*3*512*512 };
int main(void) {
    VkInstance instance;
    VkInstanceCreateInfo ii={ST(INSTANCE_CREATE_INFO)};
    VK(vkCreateInstance(&ii,NULL,&instance));
    uint32_t n=16;
    VkPhysicalDevice dev[16];
    VK(vkEnumeratePhysicalDevices(instance,&n,dev));
    CHECK(n);
    VkQueueFamilyProperties family[32];
    n=32;
    vkGetPhysicalDeviceQueueFamilyProperties(dev[0],&n,family);
    uint32_t f=0;
    while(f<n && !(family[f].queueFlags&VK_QUEUE_COMPUTE_BIT)) f++;
    CHECK(f<n);
    float priority=1;
    VkDeviceQueueCreateInfo qi={ST(DEVICE_QUEUE_CREATE_INFO),.queueFamilyIndex=f,
        .queueCount=1,.pQueuePriorities=&priority};
    VkDeviceCreateInfo di={ST(DEVICE_CREATE_INFO),.queueCreateInfoCount=1,.pQueueCreateInfos=&qi};
    VkDevice d;
    VK(vkCreateDevice(dev[0],&di,NULL,&d));
    VkQueue queue;
    vkGetDeviceQueue(d,f,0,&queue);
    VkPhysicalDeviceMemoryProperties mem;
    vkGetPhysicalDeviceMemoryProperties(dev[0],&mem);
    VkDescriptorBufferInfo info[2];
    VkDescriptorSetLayoutBinding bind[2];
    VkDeviceMemory alloc[2];
    void *ptr[2];
    for(uint32_t i=0;i<2;i++) {
        VkBufferCreateInfo bi={ST(BUFFER_CREATE_INFO),.size=BYTES,.usage=VK_BUFFER_USAGE_STORAGE_BUFFER_BIT};
        VK(vkCreateBuffer(d,&bi,NULL,&info[i].buffer));
        info[i].offset=0; info[i].range=BYTES;
        VkMemoryRequirements req;
        vkGetBufferMemoryRequirements(d,info[i].buffer,&req);
        uint32_t t=0,flags=VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
        while(t<mem.memoryTypeCount && (!(req.memoryTypeBits&(1u<<t)) ||
              (mem.memoryTypes[t].propertyFlags&flags)!=flags)) t++;
        CHECK(t<mem.memoryTypeCount);
        VkMemoryAllocateInfo ai={ST(MEMORY_ALLOCATE_INFO),.allocationSize=req.size,.memoryTypeIndex=t};
        VK(vkAllocateMemory(d,&ai,NULL,&alloc[i]));
        VK(vkBindBufferMemory(d,info[i].buffer,alloc[i],0));
        VK(vkMapMemory(d,alloc[i],0,BYTES,0,&ptr[i]));
        bind[i]=(VkDescriptorSetLayoutBinding){i,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1,VK_SHADER_STAGE_COMPUTE_BIT,NULL};
    }
    VkDescriptorSetLayout layout;
    VkDescriptorSetLayoutCreateInfo li={ST(DESCRIPTOR_SET_LAYOUT_CREATE_INFO),.bindingCount=2,.pBindings=bind};
    VK(vkCreateDescriptorSetLayout(d,&li,NULL,&layout));
    VkDescriptorPool pool;
    VkDescriptorPoolSize size={VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,2};
    VkDescriptorPoolCreateInfo pi={ST(DESCRIPTOR_POOL_CREATE_INFO),.maxSets=1,.poolSizeCount=1,.pPoolSizes=&size};
    VK(vkCreateDescriptorPool(d,&pi,NULL,&pool));
    VkDescriptorSet set;
    VkDescriptorSetAllocateInfo sa={ST(DESCRIPTOR_SET_ALLOCATE_INFO),.descriptorPool=pool,
        .descriptorSetCount=1,.pSetLayouts=&layout};
    VK(vkAllocateDescriptorSets(d,&sa,&set));
    VkWriteDescriptorSet wr={ST(WRITE_DESCRIPTOR_SET),.dstSet=set,.descriptorCount=2,
        .descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,.pBufferInfo=info};
    vkUpdateDescriptorSets(d,1,&wr,0,NULL);
    VkPipelineLayout pl;
    VkPushConstantRange range={VK_SHADER_STAGE_COMPUTE_BIT,0,36};
    VkPipelineLayoutCreateInfo pli={ST(PIPELINE_LAYOUT_CREATE_INFO),.setLayoutCount=1,
        .pSetLayouts=&layout,.pushConstantRangeCount=1,.pPushConstantRanges=&range};
    VK(vkCreatePipelineLayout(d,&pli,NULL,&pl));
    VkShaderModule module;
    VkShaderModuleCreateInfo sm={ST(SHADER_MODULE_CREATE_INFO),.codeSize=sizeof shader,.pCode=shader};
    VK(vkCreateShaderModule(d,&sm,NULL,&module));
    VkPipeline pipeline;
    VkComputePipelineCreateInfo cp={ST(COMPUTE_PIPELINE_CREATE_INFO),.layout=pl,
        .stage={ST(PIPELINE_SHADER_STAGE_CREATE_INFO),.stage=VK_SHADER_STAGE_COMPUTE_BIT,.module=module,.pName="main"}};
    VK(vkCreateComputePipelines(d,VK_NULL_HANDLE,1,&cp,NULL,&pipeline));
    VkCommandPool commands;
    VkCommandPoolCreateInfo ci={ST(COMMAND_POOL_CREATE_INFO),.queueFamilyIndex=f};
    VK(vkCreateCommandPool(d,&ci,NULL,&commands));
    VkFence fence;
    VkFenceCreateInfo fi={ST(FENCE_CREATE_INFO)};
    VK(vkCreateFence(d,&fi,NULL,&fence));
    float *src=ptr[0],*dst=ptr[1];
    uint32_t *score=ptr[1];
    uint8_t *bytes=ptr[1];
    for(unsigned test=0;test<7;test++) {
        unsigned mode=test<5 ? test+4 : test==5 ? 7 : 8;
        uint32_t args[]={258*258*3,0,mode,480,240,0,0,1,0};
        if(test>=5) {
            args[1]=1;
            args[7]=2;
            args[3]=args[4]=240;
        }
        float gain=.85f;
        memcpy(args+8,&gain,4);
        memset(src,0,BYTES);
        memset(dst,0,BYTES);
        uint32_t groups=2;
        if(test==5) {
            for(int i=0;i<240*240*3;i++) src[i]=1;
            groups=(args[0]/2+63)/64;
        } else if(test==6) {
            for(int i=0;i<512*512*3/2;i++) score[i]=0x3c003c00u;
            groups=480*480/64;
        } else if(mode==4 || mode==7) {
            for(int i=0;i<480*240;i++) for(int c=0;c<3;c++)
                src[i*3+c]=i%480<240 ? 0.f : (float)(i%2);
            if(mode==7) { args[5]=240; groups=(args[0]/4+63)/64; }
        } else if(mode==8) {
            memset(dst,127,BYTES);
            groups=240*240/64;
        } else {
            args[3]=args[4]=256;
            groups=mode==5?1024:4096;
            for(int i=0;i<258*258*3;i++) src[i]=.25f;
            for(int i=0;i<3;i++) src[(258+1)*3+i]=.375f;
        }
        VkCommandBuffer cmd;
        VkCommandBufferAllocateInfo ca={ST(COMMAND_BUFFER_ALLOCATE_INFO),.commandPool=commands,.commandBufferCount=1};
        VK(vkAllocateCommandBuffers(d,&ca,&cmd));
        VkCommandBufferBeginInfo begin={ST(COMMAND_BUFFER_BEGIN_INFO)};
        VK(vkBeginCommandBuffer(cmd,&begin));
        vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,pipeline);
        vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,pl,0,1,&set,0,NULL);
        vkCmdPushConstants(cmd,pl,VK_SHADER_STAGE_COMPUTE_BIT,0,36,args);
        vkCmdDispatch(cmd,groups,1,1);
        VkMemoryBarrier host={ST(MEMORY_BARRIER),.srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT,.dstAccessMask=VK_ACCESS_HOST_READ_BIT};
        vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_HOST_BIT,0,1,&host,0,NULL,0,NULL);
        VK(vkEndCommandBuffer(cmd));
        VkSubmitInfo submit={ST(SUBMIT_INFO),.commandBufferCount=1,.pCommandBuffers=&cmd};
        VK(vkResetFences(d,1,&fence));
        VK(vkQueueSubmit(queue,1,&submit,fence));
        VK(vkWaitForFences(d,1,&fence,VK_TRUE,5000000000ULL));
        if(mode==4) CHECK(score[0]==0 && score[1]==255);
        if(mode==5) CHECK(fabsf(dst[0]-.375f)<1e-5f && dst[3]==.25f);
        if(mode==6) CHECK(fabsf(dst[0]-(.25f+.125f*.7828125f*.7828125f))<1e-5f);
        if(test==5) {
            for(unsigned i=0;i<args[0]/2;i++) CHECK(score[i]==0x3c003c00u);
        } else if(mode==7) {
            for(int y=0;y<258;y++) for(int x=0;x<258;x++) {
                int col=231+x;
                CHECK(bytes[3*(y*258+x)]==(col>=480 || (col>=240 && col%2) ? 127 : 128));
            }
        }
        if(test==6) {
            float *row=src+480*3*100;
            CHECK(row[0]==0 && row[24]==.5f && row[48]==1 && row[479*3]==0);
        } else if(mode==8) {
            float *row=src+480*3*100;
            CHECK(row[0]==0 && row[12]==.5f && row[24]==1 && row[239*3]==0 && row[240*3]==0);
        }
    }
    vkDestroyFence(d,fence,NULL);
    vkDestroyCommandPool(d,commands,NULL);
    vkDestroyPipeline(d,pipeline,NULL);
    vkDestroyShaderModule(d,module,NULL);
    vkDestroyPipelineLayout(d,pl,NULL);
    vkDestroyDescriptorPool(d,pool,NULL);
    vkDestroyDescriptorSetLayout(d,layout,NULL);
    for(int i=0;i<2;i++) {
        vkUnmapMemory(d,alloc[i]);
        vkDestroyBuffer(d,info[i].buffer,NULL);
        vkFreeMemory(d,alloc[i],NULL);
    }
    vkDestroyDevice(d,NULL);
    vkDestroyInstance(instance,NULL);
    puts("PASS Vulkan ROI");
    return 0;
}
