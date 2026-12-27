#include <android/native_window.h>
#include <vulkan/vulkan_core.h>
#include <vulkan/vulkan_android.h>
#include <math.h>

static const uint32_t shader[] =
#include "npu_spv.inc"
;

typedef struct {
    VkBuffer handle;
    VkDeviceMemory mem;
    float *map;
    AHardwareBuffer *ahb;
} Buffer;

typedef struct {
    VkInstance instance;
    VkPhysicalDevice physical;
    VkDevice device;
    VkQueue queue;
    uint32_t family, bits;
    float period;
    VkCommandPool pool;
    VkCommandBuffer cmd[3];
    VkFence fence[3];
    VkSemaphore sem[2];
    VkQueryPool queries;
    VkDescriptorSetLayout layout;
    VkDescriptorPool descriptors;
    VkPipelineLayout pl;
    VkShaderModule module;
    VkPipeline pipeline;
    Buffer pixels[2], tensors[2];
    PFN_vkGetAndroidHardwareBufferPropertiesANDROID properties;
    PFN_vkGetSemaphoreFdKHR export_fd;
    PFN_vkImportSemaphoreFdKHR import_fd;
    int sync, dirty;
    FILE *log;
} Gpu;

#define VK_TRY(call) do { VkResult result_ = (call); if (result_) { \
    fprintf(g->log," Vulkan line=%d rc=%d ",__LINE__,result_); \
    return result_==VK_TIMEOUT ? NPU_TIMEOUT : NPU_DRIVER; } } while(0)
#define ST(t) .sType=VK_STRUCTURE_TYPE_##t
#define HANDLE_AHB VK_EXTERNAL_MEMORY_HANDLE_TYPE_ANDROID_HARDWARE_BUFFER_BIT_ANDROID
#define HANDLE_FD VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_SYNC_FD_BIT

static void gpu_free(Gpu *g) {
    VkDevice d = g->device;
    if (d) {
        vkDestroyFence(d,g->fence[2],NULL);
        vkDestroyCommandPool(d,g->pool,NULL);
        vkDestroyQueryPool(d,g->queries,NULL);
        vkDestroyPipeline(d,g->pipeline,NULL);
        vkDestroyShaderModule(d,g->module,NULL);
        vkDestroyPipelineLayout(d,g->pl,NULL);
        vkDestroyDescriptorPool(d,g->descriptors,NULL);
        vkDestroyDescriptorSetLayout(d,g->layout,NULL);
        for (int i=0; i<2; i++) {
            vkDestroyFence(d,g->fence[i],NULL);
            vkDestroySemaphore(d,g->sem[i],NULL);
            for (int j=0; j<2; j++) {
                Buffer *b = j ? &g->pixels[i] : &g->tensors[i];
                if (b->map) vkUnmapMemory(d,b->mem);
                vkDestroyBuffer(d,b->handle,NULL);
                vkFreeMemory(d,b->mem,NULL);
                if (b->ahb) AHardwareBuffer_release(b->ahb);
            }
        }
        vkDestroyDevice(d,NULL);
    }
    if (g->instance) vkDestroyInstance(g->instance,NULL);
}

static int buffer_create(Gpu *g, Buffer *b, uint32_t bytes, int shared) {
    VkExternalMemoryBufferCreateInfo ext = {ST(EXTERNAL_MEMORY_BUFFER_CREATE_INFO),.handleTypes=HANDLE_AHB};
    VkBufferCreateInfo ci = {ST(BUFFER_CREATE_INFO),.pNext=shared?&ext:NULL,
        .size=bytes,.usage=VK_BUFFER_USAGE_STORAGE_BUFFER_BIT};
    VK_TRY(vkCreateBuffer(g->device,&ci,NULL,&b->handle));
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(g->device,b->handle,&req);
    VkMemoryAllocateInfo alloc = {ST(MEMORY_ALLOCATE_INFO),.allocationSize=req.size};
    VkImportAndroidHardwareBufferInfoANDROID imp = {ST(IMPORT_ANDROID_HARDWARE_BUFFER_INFO_ANDROID)};
    VkMemoryPropertyFlags flags = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    if (shared) {
        AHardwareBuffer_Desc desc = {.width=req.size,.height=1,.layers=1,
            .format=AHARDWAREBUFFER_FORMAT_BLOB,.usage=AHARDWAREBUFFER_USAGE_GPU_DATA_BUFFER |
            AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN | AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN};
        if (AHardwareBuffer_allocate(&desc,&b->ahb)) return NPU_UNAVAILABLE;
        VkAndroidHardwareBufferPropertiesANDROID p = {ST(ANDROID_HARDWARE_BUFFER_PROPERTIES_ANDROID)};
        VK_TRY(g->properties(g->device,b->ahb,&p));
        if (p.allocationSize < req.size) return NPU_UNAVAILABLE;
        imp.buffer = b->ahb;
        alloc.pNext = &imp;
        alloc.allocationSize = p.allocationSize;
        req.memoryTypeBits &= p.memoryTypeBits;
        flags = 0;
    }
    VkPhysicalDeviceMemoryProperties mem;
    vkGetPhysicalDeviceMemoryProperties(g->physical,&mem);
    uint32_t i = 0;
    for (; i<mem.memoryTypeCount; i++)
        if ((req.memoryTypeBits & (1u<<i)) && (mem.memoryTypes[i].propertyFlags & flags)==flags) break;
    if (i==mem.memoryTypeCount) return NPU_UNAVAILABLE;
    alloc.memoryTypeIndex = i;
    VK_TRY(vkAllocateMemory(g->device,&alloc,NULL,&b->mem));
    VK_TRY(vkBindBufferMemory(g->device,b->handle,b->mem,0));
    if (!shared) VK_TRY(vkMapMemory(g->device,b->mem,0,bytes,0,(void **)&b->map));
    return 0;
}

static int descriptor_pair(Gpu *g,VkDescriptorBufferInfo info[2],VkDescriptorSet *set) {

    VkDescriptorSetAllocateInfo ai = {ST(DESCRIPTOR_SET_ALLOCATE_INFO),.descriptorPool=g->descriptors,
        .descriptorSetCount=1,.pSetLayouts=&g->layout};
    VK_TRY(vkAllocateDescriptorSets(g->device,&ai,set));

    VkWriteDescriptorSet wr = {ST(WRITE_DESCRIPTOR_SET),.dstSet=*set,.descriptorCount=2,
        .descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,.pBufferInfo=info};
    vkUpdateDescriptorSets(g->device,1,&wr,0,NULL);
    return 0;
}

static int record_baseline(Gpu *g,const NpuGraph *p) {
    VkFenceCreateInfo fi={ST(FENCE_CREATE_INFO)};
    VK_TRY(vkCreateFence(g->device,&fi,NULL,&g->fence[2]));
    VkDescriptorSet set;
    VkDescriptorBufferInfo info[]={{g->pixels[0].handle,0,VK_WHOLE_SIZE},
                                   {g->pixels[1].handle,0,VK_WHOLE_SIZE}};
    int rc=descriptor_pair(g,info,&set);
    if(rc) return rc;
    VkCommandBuffer c=g->cmd[2];
    VkCommandBufferBeginInfo begin={ST(COMMAND_BUFFER_BEGIN_INFO)};
    VK_TRY(vkBeginCommandBuffer(c,&begin));
    if(g->bits) {
        vkCmdResetQueryPool(c,g->queries,4,2);
        vkCmdWriteTimestamp(c,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,g->queries,4);
    }
    vkCmdBindPipeline(c,VK_PIPELINE_BIND_POINT_COMPUTE,g->pipeline);
    vkCmdBindDescriptorSets(c,VK_PIPELINE_BIND_POINT_COMPUTE,g->pl,0,1,&set,0,NULL);
    uint32_t pc[]={0,0,4+p->filter,p->width,p->height,0,0,0,0};
    memcpy(pc+8,&p->gain,sizeof(float));
    vkCmdPushConstants(c,g->pl,VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof pc,pc);
    vkCmdDispatch(c,(elements(p,1)/3+63)/64,1,1);
    VkMemoryBarrier host={ST(MEMORY_BARRIER),.srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT,
                          .dstAccessMask=VK_ACCESS_HOST_READ_BIT};
    vkCmdPipelineBarrier(c,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_HOST_BIT,
                         0,1,&host,0,NULL,0,NULL);
    if(g->bits) vkCmdWriteTimestamp(c,VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,g->queries,5);
    VK_TRY(vkEndCommandBuffer(c));
    return 0;
}

static int record(Gpu *g, int side, uint32_t count, int half, int rgb) {
    int rc = buffer_create(g,&g->pixels[side],count*4,0);
    if (!rc) rc = buffer_create(g,&g->tensors[side],count*(1+half),1);
    if (rc) return rc;
    VkFenceCreateInfo fi = {ST(FENCE_CREATE_INFO)};
    VK_TRY(vkCreateFence(g->device,&fi,NULL,&g->fence[side]));
    if (g->sync) {
        VkExportSemaphoreCreateInfo ex = {ST(EXPORT_SEMAPHORE_CREATE_INFO),.handleTypes=HANDLE_FD};
        VkSemaphoreCreateInfo si = {ST(SEMAPHORE_CREATE_INFO),.pNext=side?NULL:&ex};
        VK_TRY(vkCreateSemaphore(g->device,&si,NULL,&g->sem[side]));
    }
    VkDescriptorSet set;
    VkDescriptorBufferInfo info[] = {{g->pixels[side].handle,0,VK_WHOLE_SIZE},
                                     {g->tensors[side].handle,0,VK_WHOLE_SIZE}};
    rc=descriptor_pair(g,info,&set);
    if(rc) return rc;
    VkCommandBuffer c = g->cmd[side];
    VkCommandBufferBeginInfo begin = {ST(COMMAND_BUFFER_BEGIN_INFO)};
    VK_TRY(vkBeginCommandBuffer(c,&begin));
    if (g->bits) {
        vkCmdResetQueryPool(c,g->queries,2*side,2);
        vkCmdWriteTimestamp(c,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,g->queries,2*side);
    }
    VkBufferMemoryBarrier barrier = {ST(BUFFER_MEMORY_BARRIER),
        .srcQueueFamilyIndex=VK_QUEUE_FAMILY_FOREIGN_EXT,.dstQueueFamilyIndex=g->family,
        .buffer=info[1].buffer,.size=VK_WHOLE_SIZE,
        .dstAccessMask=side ? VK_ACCESS_SHADER_READ_BIT : VK_ACCESS_SHADER_WRITE_BIT};
    vkCmdPipelineBarrier(c,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
        0,0,NULL,1,&barrier,0,NULL);
    vkCmdBindPipeline(c,VK_PIPELINE_BIND_POINT_COMPUTE,g->pipeline);
    vkCmdBindDescriptorSets(c,VK_PIPELINE_BIND_POINT_COMPUTE,g->pl,0,1,&set,0,NULL);
    uint32_t args[9] = {count,half,side | (rgb ? 2 : 0)};
    vkCmdPushConstants(c,g->pl,VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof args,args);
    vkCmdDispatch(c,(count*(1+half)/4+63)/64,1,1);
    barrier.srcAccessMask = barrier.dstAccessMask;
    barrier.dstAccessMask = 0;
    barrier.srcQueueFamilyIndex = g->family;
    barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_FOREIGN_EXT;
    VkMemoryBarrier host = {ST(MEMORY_BARRIER),.srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT,
        .dstAccessMask=VK_ACCESS_HOST_READ_BIT};
    vkCmdPipelineBarrier(c,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
        VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT | VK_PIPELINE_STAGE_HOST_BIT,0,side,&host,1,&barrier,0,NULL);
    if (g->bits) vkCmdWriteTimestamp(c,VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,g->queries,2*side+1);
    VK_TRY(vkEndCommandBuffer(c));
    return 0;
}

static int gpu_init(Gpu *g, NpuGraph *graph, int sync) {
    VkApplicationInfo app = {ST(APPLICATION_INFO),.apiVersion=VK_API_VERSION_1_1};
    VkInstanceCreateInfo ii = {ST(INSTANCE_CREATE_INFO),.pApplicationInfo=&app};
    VK_TRY(vkCreateInstance(&ii,NULL,&g->instance));
    uint32_t count = 0;
    VK_TRY(vkEnumeratePhysicalDevices(g->instance,&count,NULL));
    if (!count) return NPU_UNAVAILABLE;
    VkPhysicalDevice devices[count];
    VK_TRY(vkEnumeratePhysicalDevices(g->instance,&count,devices));
    const char *ext[] = {"VK_ANDROID_external_memory_android_hardware_buffer",
        "VK_EXT_queue_family_foreign","VK_KHR_external_semaphore_fd"};
    for (uint32_t i=0; i<count; i++) {
        VkPhysicalDevice p = devices[i];
        VkPhysicalDeviceProperties props;
        vkGetPhysicalDeviceProperties(p,&props);
        if (props.apiVersion < VK_API_VERSION_1_1) continue;
        uint32_t nq;
        vkGetPhysicalDeviceQueueFamilyProperties(p,&nq,NULL);
        VkQueueFamilyProperties q[nq];
        vkGetPhysicalDeviceQueueFamilyProperties(p,&nq,q);
        uint32_t f = 0;
        while (f<nq && !(q[f].queueFlags & VK_QUEUE_COMPUTE_BIT)) f++;
        if (f==nq) continue;
        float priority = 1;
        VkDeviceQueueCreateInfo qi = {ST(DEVICE_QUEUE_CREATE_INFO),.queueFamilyIndex=f,
            .queueCount=1,.pQueuePriorities=&priority};
        VkDeviceCreateInfo di = {ST(DEVICE_CREATE_INFO),.queueCreateInfoCount=1,.pQueueCreateInfos=&qi,
            .enabledExtensionCount=2,.ppEnabledExtensionNames=ext};
        VkPhysicalDeviceExternalSemaphoreInfo si = {ST(PHYSICAL_DEVICE_EXTERNAL_SEMAPHORE_INFO),.handleType=HANDLE_FD};
        VkExternalSemaphoreProperties sp = {ST(EXTERNAL_SEMAPHORE_PROPERTIES)};
        vkGetPhysicalDeviceExternalSemaphoreProperties(p,&si,&sp);
        unsigned both = VK_EXTERNAL_SEMAPHORE_FEATURE_EXPORTABLE_BIT | VK_EXTERNAL_SEMAPHORE_FEATURE_IMPORTABLE_BIT;
        VkDevice d = NULL;
        if (sync && (sp.externalSemaphoreFeatures & both)==both) {
            di.enabledExtensionCount = 3;
            if (vkCreateDevice(p,&di,NULL,&d)==VK_SUCCESS) g->sync = 1;
        }
        di.enabledExtensionCount = 2;
        if (!g->sync && vkCreateDevice(p,&di,NULL,&d)!=VK_SUCCESS) continue;
        g->device = d; g->physical = p; g->family = f;
        g->period = props.limits.timestampPeriod; g->bits = q[f].timestampValidBits;
        break;
    }
    VkDevice d = g->device;
    if (!d) return NPU_UNAVAILABLE;
    vkGetDeviceQueue(d,g->family,0,&g->queue);
#define GET(fn) (PFN_##fn)vkGetDeviceProcAddr(d,#fn)
    g->properties = GET(vkGetAndroidHardwareBufferPropertiesANDROID);
    g->export_fd = GET(vkGetSemaphoreFdKHR);
    g->import_fd = GET(vkImportSemaphoreFdKHR);
#undef GET
    if (!g->properties) return NPU_UNAVAILABLE;
    if (!g->export_fd || !g->import_fd) g->sync = 0;
    VkCommandPoolCreateInfo pi = {ST(COMMAND_POOL_CREATE_INFO),.queueFamilyIndex=g->family};
    VK_TRY(vkCreateCommandPool(d,&pi,NULL,&g->pool));
    VkCommandBufferAllocateInfo ca = {ST(COMMAND_BUFFER_ALLOCATE_INFO),.commandPool=g->pool,.commandBufferCount=3};
    VK_TRY(vkAllocateCommandBuffers(d,&ca,g->cmd));
    if (g->bits) {
        VkQueryPoolCreateInfo qp = {ST(QUERY_POOL_CREATE_INFO),.queryType=VK_QUERY_TYPE_TIMESTAMP,.queryCount=6};
        VK_TRY(vkCreateQueryPool(d,&qp,NULL,&g->queries));
    }
    VkDescriptorSetLayoutBinding bindings[2];
    for (unsigned i=0; i<2; i++) bindings[i] = (VkDescriptorSetLayoutBinding){
        i,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1,VK_SHADER_STAGE_COMPUTE_BIT,NULL};
    VkDescriptorSetLayoutCreateInfo li = {ST(DESCRIPTOR_SET_LAYOUT_CREATE_INFO),.bindingCount=2,.pBindings=bindings};
    VK_TRY(vkCreateDescriptorSetLayout(d,&li,NULL,&g->layout));
    VkDescriptorPoolSize pool = {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,6};
    VkDescriptorPoolCreateInfo dp = {ST(DESCRIPTOR_POOL_CREATE_INFO),.maxSets=3,.poolSizeCount=1,.pPoolSizes=&pool};
    VK_TRY(vkCreateDescriptorPool(d,&dp,NULL,&g->descriptors));
    VkPushConstantRange range = {VK_SHADER_STAGE_COMPUTE_BIT,0,36};
    VkPipelineLayoutCreateInfo pl = {ST(PIPELINE_LAYOUT_CREATE_INFO),.setLayoutCount=1,
        .pSetLayouts=&g->layout,.pushConstantRangeCount=1,.pPushConstantRanges=&range};
    VK_TRY(vkCreatePipelineLayout(d,&pl,NULL,&g->pl));
    VkShaderModuleCreateInfo sm = {ST(SHADER_MODULE_CREATE_INFO),.codeSize=sizeof shader,.pCode=shader};
    VK_TRY(vkCreateShaderModule(d,&sm,NULL,&g->module));
    VkComputePipelineCreateInfo cp = {ST(COMPUTE_PIPELINE_CREATE_INFO),.layout=g->pl,
        .stage={ST(PIPELINE_SHADER_STAGE_CREATE_INFO),.stage=VK_SHADER_STAGE_COMPUTE_BIT,.module=g->module,.pName="main"}};
    VK_TRY(vkCreateComputePipelines(d,NULL,1,&cp,NULL,&g->pipeline));
    // The test packer launches one invocation per 32-bit word.
    VkPhysicalDeviceProperties limits;
    vkGetPhysicalDeviceProperties(g->physical,&limits);
    for (int side=0; side<2; side++) {
        uint64_t bytes=(uint64_t)elements(graph,side)*(1+graph->fp16);
        if (!bytes || bytes%4 || (bytes+255)/256 > limits.limits.maxComputeWorkGroupCount[0] ||
            4ull*elements(graph,side)>limits.limits.maxStorageBufferRange) return NPU_INVALID;
    }
    uint32_t size = elements(graph,0);
    int rc = record(g,0,size,graph->fp16,graph->filter);
    if (!rc) rc = record(g,1,elements(graph,1),graph->fp16,graph->filter);
    if (!rc && graph->filter) {
        if ((elements(graph,1)/3+63)/64>limits.limits.maxComputeWorkGroupCount[0]) return NPU_INVALID;
        rc=record_baseline(g,graph);
    }
    graph->input = g->tensors[0].ahb;
    graph->output = g->tensors[1].ahb;
    return rc;
}

static int submit(Gpu *g, int side, int *fd) {
    VkPipelineStageFlags stage = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
    VkSubmitInfo si = {ST(SUBMIT_INFO),.commandBufferCount=1,.pCommandBuffers=&g->cmd[side]};
    if (!side && g->sync) {
        si.signalSemaphoreCount = 1;
        si.pSignalSemaphores = &g->sem[0];
    } else if (side && *fd >= 0) {
        VkImportSemaphoreFdInfoKHR imp = {ST(IMPORT_SEMAPHORE_FD_INFO_KHR),.semaphore=g->sem[1],
            .flags=VK_SEMAPHORE_IMPORT_TEMPORARY_BIT,.handleType=HANDLE_FD,.fd=*fd};
        if (g->import_fd(g->device,&imp)!=VK_SUCCESS) return NPU_FD;
        *fd = -1;
        si.waitSemaphoreCount = 1;
        si.pWaitSemaphores = &g->sem[1];
        si.pWaitDstStageMask = &stage;
    }
    VK_TRY(vkResetFences(g->device,1,&g->fence[side]));
    VK_TRY(vkQueueSubmit(g->queue,1,&si,g->fence[side]));
    g->dirty |= 1<<side;
    if (!side && g->sync) {
        VkSemaphoreGetFdInfoKHR info = {ST(SEMAPHORE_GET_FD_INFO_KHR),.semaphore=g->sem[0],.handleType=HANDLE_FD};
        if (g->export_fd(g->device,&info,fd)!=VK_SUCCESS) return NPU_FD;
    }
    return 0;
}

static int gpu_wait(Gpu *g, int side, double start, double *sample, double *wait) {
    double t = now_ms();
    VK_TRY(vkWaitForFences(g->device,1,&g->fence[side],VK_TRUE,2000000000ULL));
    g->dirty &= ~(1<<side);
    double end = now_ms();
    *wait += end-t;
    *sample = end-start;
    if (g->bits) {
        uint64_t ticks[2];
        VK_TRY(vkGetQueryPoolResults(g->device,g->queries,2*side,2,sizeof ticks,ticks,8,VK_QUERY_RESULT_64_BIT));
        *sample = ((ticks[1]-ticks[0]) & (UINT64_MAX>>(64-g->bits))) * (double)g->period / 1e6;
    }
    return 0;
}

static int cycle(Gpu *g, Npu *n, double times[5], int *fences) {
    int in = -1, out = -1;
    double start = now_ms();
    times[1] = 0;
    int rc = submit(g,0,&in);
    if (!rc && (in < 0 || !g->bits)) rc = gpu_wait(g,0,start,times,&times[1]);
    double run = now_ms();
    if (!rc) {
        rc = npu_run(n,in,&out,2000);
        if (out < 0) times[1] += now_ms()-run;
    }
    if (in >= 0) close(in);
    if (!rc && out >= 0) {
        (*fences)++;
        double t = now_ms();
        rc = await_fd(out,t+2000);
        if (!rc) rc = npu_finish(n,2000);
        times[1] += now_ms()-t;
    }
    times[2] = now_ms()-run;
    if (g->dirty&1) {
        int drain = gpu_wait(g,0,start,times,&times[1]);
        if (drain) rc = drain;
    }
    double unpack = now_ms();
    if (!rc) rc = submit(g,1,&out);
    if (out >= 0) close(out);
    if (!rc) rc = gpu_wait(g,1,unpack,&times[3],&times[1]);
    times[4] = now_ms()-start;
    return rc;
}

static double reference(const NpuGraph *p, Gpu *g) {
    unsigned w = p->width, h = p->height, s = p->upscale+1;
    const float *src = g->pixels[0].map, *dst = g->pixels[1].map;
    double worst = 0;
    for (unsigned y=0; y<h*s; y++) for (unsigned x=0; x<w*s; x++) {
        unsigned i = x/s, j = y/s;
        double sum = 0;
        for (unsigned b=0; b<=y%s; b++) for (unsigned a=0; a<=x%s; a++)
            if (i+a<w && j+b<h) sum += src[(j+b)*w+i+a];
        double delta = fabs(dst[y*w*s+x] - sum/((1+x%s)*(1+y%s)));
        if (!isfinite(delta)) return INFINITY;
        if (delta>worst) worst = delta;
    }
    return worst;
}

static int compare_ms(const void *a, const void *b) {
    double x = *(const double *)a, y = *(const double *)b;
    return (x>y)-(x<y);
}

static int measure(FILE *f, NpuBackend backend, NpuGraph p) {
    Gpu gpu = {.log=f};
    Gpu *g = &gpu;
    Npu *n = NULL;
    fprintf(f,"%s %ux%u %s %s ",backend.name,p.width,p.height,p.fp16?"FP16":"INT8",p.upscale?"2x":"identity");
    fflush(f);
    int rc = gpu_init(g,&p,backend.sync_fd);
    if (rc) fprintf(f,"GPU/AHB rc=%d\n",rc);
    else {
        backend.sync_fd = g->sync;
        double t = now_ms();
        rc = npu_build(&n,&backend,&p);
        fprintf(f,"build_ms=%.3f rc=%d gpu=%s ",now_ms()-t,rc,g->bits?"timestamp":"wall");
        if (n) fprintf(f,"compile_ms=%.3f ",((Driver *)n->driver)->compile_ms);
        fflush(f);
        if (rc) fprintf(f,"skip\n");
    }
    if (!rc) {
        double values[5][100], worst = 0;
        int fences = 0, k = 0;
        for (; k<100; k++) {
            for (unsigned i=0; i<p.width*p.height; i++)
                g->pixels[0].map[i] = ((int)((i*37u+(i/p.width)*13u+17u*k)%61)-30)/32.f;
            double times[5];
            rc = cycle(g,n,times,&fences);
            if (rc) break;
            for (int j=0; j<5; j++) values[j][k] = times[j];
            worst = fmax(worst,reference(&p,g));
            if (k%10==9) { fputc('.',f); fflush(f); }
        }
        fprintf(f," n=%d sync_fd=%d copies=0 max_abs=%.8g rc=%d",k,fences,worst,rc);
        if (k) {
            const char *name[] = {"pack","wait","npu","unpack","total"};
            for (int j=0; j<5; j++) {
                double sum = 0;
                for (int i=0; i<k; i++) sum += values[j][i];
                qsort(values[j],k,sizeof(double),compare_ms);
                fprintf(f," %s=%.3f/%.3f",name[j],sum/k,values[j][(95*k-1)/100]);
            }
        }
        fputc('\n',f);
    }
    fflush(f);
    npu_free(n);
    // Không hủy tài nguyên đang bay. Tiến trình đo sẽ thoát ngay khi gặp hạn.
    if (g->dirty || rc==NPU_TIMEOUT) return -1;
    gpu_free(g);
    return rc;
}

#include "npu_filter_test.inc"

void npu_test(FILE *f) {
    NpuBackend backends[32];
    fprintf(f,"ms mean/p95; wait=host fences + blocking run; npu=submit through completion (includes dependency); overlapping. copies=explicit CPU transfers only.\n");
    fprintf(f,"rc 0 OK 1 invalid 2 unavailable 3 system 4 timeout 5 driver 6 busy 7 fd\n");
    fflush(f);
    int count = npu_probe(backends,32);
    for (int i=0; i<count; i++)
        fprintf(f,"probe %s fd_api=%d %s\n",backends[i].name,backends[i].sync_fd,backends[i].reason);
    for (int i=0; i<count; i++) if (!backends[i].reason[0]) {
        // Test the actual display-space filters before the generic transfer cases.
        for (int w=640; w<=1280; w*=2) for (int mode=NPU_RCAS; mode<=NPU_OPTICS_LIGHT; mode++) {
            for (int half=0; half<=1; half++) {
                if (filter_test(f,backends[i],mode,w,w*9/16,half,.85f,NULL)<0) {
                    fprintf(f,"aborted: pending filter work or timeout\n");
                    return;
                }
            }
        }
        for (unsigned w=640; w<=1280; w+=320) for (int s=0; s<2; s++) for (int h=0; h<2; h++) {
            NpuGraph p = {.width=w,.height=w*9/16,.upscale=s,.fp16=h};
            int rc = measure(f,backends[i],p);
            if (rc==NPU_FD && backends[i].sync_fd) {
                NpuBackend b = backends[i];
                b.sync_fd = 0;
                fprintf(f,"retry without sync_fd\n");
                rc = measure(f,b,p);
            }
            if (rc<0) { fprintf(f,"aborted: pending work or timeout\n"); return; }
        }
    }
    fprintf(f,"done\n");
}
#undef ST
#undef VK_TRY
