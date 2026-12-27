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

int main(void) {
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
    VkDeviceSize sizes[]={13*N,8,8};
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

    assert(families[family].timestampValidBits);
    VkQueryPool qp;
    VkQueryPoolCreateInfo q={.sType=VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO,.queryType=VK_QUERY_TYPE_TIMESTAMP,.queryCount=3};
    VK_CHECK(vkCreateQueryPool(device,&q,NULL,&qp));
    VkPipeline pipes[]={load_pipeline(device,layout,"old.spv"),load_pipeline(device,layout,"new.spv")};
    uint32_t *im=mapped[0], *stat=mapped[1], *ref=malloc(5*N), saved[2]={0};
    for(int scene=0;scene<7;scene++){
        int w=scene==4 ? W-1 : W,h=scene==4 ? H-3 : H;
        int n=w*h,cells=((w+3)/4)*((h+3)/4);
        for(int side=0;side<2;side++) for(int y=0;y<h;y++) for(int x=0;x<w;x++){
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
        int errors=0;
        for(int i=0;i<26;i++){
            int v=(i^(i>>1))&1;
            VK_CHECK(vkResetCommandPool(device,commands,0));
            VK_CHECK(vkBeginCommandBuffer(cmd,&begin));
            vkCmdResetQueryPool(cmd,qp,0,3);
            vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,layout,0,1,&set,0,NULL);
            vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,pipes[v]);
            vkCmdWriteTimestamp(cmd,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,qp,0);
            for(int phase=0;phase<2;phase++){
                int params[]={w,h,1,phase},step=phase?8:32;
                vkCmdPushConstants(cmd,layout,VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof params,params);
                vkCmdDispatch(cmd,(w+step-1)/step,(h+step-1)/step,phase?1:2);
                VkMemoryBarrier barrier={.sType=VK_STRUCTURE_TYPE_MEMORY_BARRIER,
                    .srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT,
                    .dstAccessMask=VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_HOST_READ_BIT};
                vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                    VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT|VK_PIPELINE_STAGE_HOST_BIT,0,1,&barrier,0,NULL,0,NULL);
                vkCmdWriteTimestamp(cmd,VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,qp,phase+1);
            }
            VK_CHECK(vkEndCommandBuffer(cmd));
            VkSubmitInfo submit={.sType=VK_STRUCTURE_TYPE_SUBMIT_INFO,.commandBufferCount=1,.pCommandBuffers=&cmd};
            stat[0]=stat[1]=0;
            VK_CHECK(vkQueueSubmit(queue,1,&submit,VK_NULL_HANDLE));
            VK_CHECK(vkQueueWaitIdle(queue));
            uint64_t ts[3],mask=UINT64_MAX>>(64-families[family].timestampValidBits);
            VK_CHECK(vkGetQueryPoolResults(device,qp,0,3,sizeof ts,ts,8,VK_QUERY_RESULT_64_BIT));
            if(i==0){memcpy(ref,im+2*n,4*n+8*cells);memcpy(saved,stat,8);}
            else if(memcmp(ref,im+2*n,4*n+8*cells)||memcmp(stat,saved,8)) errors++;
            if(i>=2)printf("%d %d %.4f %.4f %u %u\n",scene,v,((ts[1]-ts[0])&mask)*props.limits.timestampPeriod/1e6,
                ((ts[2]-ts[0])&mask)*props.limits.timestampPeriod/1e6,stat[0],stat[1]);
        }
        printf("scene %d mismatch %d\n",scene,errors);
        if(errors) return 2;
    }
    free(ref);
    vkDestroyQueryPool(device,qp,NULL);
    for(int i=0;i<2;i++) vkDestroyPipeline(device,pipes[i],NULL);
    vkDestroyCommandPool(device,commands,NULL);
    for (int i=0;i<3;i++) {
        vkUnmapMemory(device,allocations[i]);
        vkDestroyBuffer(device,buffers[i],NULL);
        vkFreeMemory(device,allocations[i],NULL);
    }
    vkDestroyPipelineLayout(device,layout,NULL);
    vkDestroyDescriptorPool(device,pool,NULL);
    vkDestroyDescriptorSetLayout(device,set_layout,NULL);
    vkDestroyDevice(device,NULL);
    vkDestroyInstance(instance,NULL);
    return 0;
}
