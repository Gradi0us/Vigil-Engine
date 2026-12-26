// Đọc lại swapchain headless ngay trước khi trình, đối chiếu với CPU.
#include "../d3d.h"
#include "../toi_uu.h"
#include <math.h>
#include <time.h>

bool trace_api;
__thread Thread *self;
char vg_root[1024];
u64 dvk_memory_used(void);
enum { N = 24, MAX_W = 72, MAX_H = 48 };
static int width = 48, height = 48, shown;
static Dev *d;
static VkCommandPool pool;
static VkCommandBuffer cmd;
static VkBuffer buf;
static GpuMem mem;
static VkFormat output;
static PFN_vkQueuePresentKHR present;
static PFN_vkCreateSwapchainKHR create;
static PFN_vkCreateGraphicsPipelines build;
static int builds, draws, blits;
static PFN_vkCmdDraw draw_cmd;
static PFN_vkCmdBlitImage2 blit_cmd;

static void VKAPI_PTR count_draw(VkCommandBuffer cb, u32 vertices, u32 instances, u32 first, u32 instance) {
    draws++;
    draw_cmd(cb, vertices, instances, first, instance);
}
static void VKAPI_PTR count_blit(VkCommandBuffer cb, const VkBlitImageInfo2 *info) {
    blits++;
    blit_cmd(cb, info);
}
static bool reject, record_motion;
static u32 penultimate[N*N], batch[4][N*N];
static int batch_count = -1, paired;
static PFN_vkQueueSubmit2 queue_submit;
static VkFence first_pair;
static PFN_vkCreateBuffer original_buffer;
static int rejected;
static PFN_vkAcquireNextImageKHR acquire_image;
static VkResult VKAPI_PTR busy_middle(VkDevice h, VkSwapchainKHR chain, uint64_t timeout,
        VkSemaphore sem, VkFence fence, u32 *index) {
    if (!timeout) return VK_NOT_READY;
    return acquire_image(h,chain,timeout,sem,fence,index);
}
static VkResult VKAPI_PTR reject_storage(VkDevice h, const VkBufferCreateInfo *ci,
        const VkAllocationCallbacks *a, VkBuffer *b) {
    if (ci->usage & VK_BUFFER_USAGE_STORAGE_BUFFER_BIT) {
        ++rejected;
        return VK_ERROR_OUT_OF_DEVICE_MEMORY;
    }
    return original_buffer(h,ci,a,b);
}
static u32 input[N*N], pixels[2800*1260], original[MAX_W*MAX_H];
#define REQUIRE(x) do { if (!(x)) { fprintf(stderr, "HỎNG dòng %d: %s\n", __LINE__, #x); exit(1); } } while (0)
#define VK_OK(x) REQUIRE((x) == VK_SUCCESS)

void log_api(const char *f, ...) { (void)f; }
bool gui_client_size(u64 h, int *w, int *g) { *w = width; *g = height; return h == 1; }
bool gui_present_image(u64 h, const u32 *p, int w, int g, int pitch) {
    (void)h; (void)p; (void)w; (void)g; (void)pitch; return false;
}
typedef struct { void (*fn)(void *); void *arg; } Worker;
static void *worker_run(void *p) {
    Worker w = *(Worker *)p;
    free(p);
    w.fn(w.arg);
    return NULL;
}
bool thread_start_host(void (*fn)(void *), void *arg) {
    Worker *w = malloc(sizeof *w);
    REQUIRE(w);
    *w = (Worker){fn,arg};
    pthread_t t;
    REQUIRE(!pthread_create(&t,NULL,worker_run,w));
    pthread_detach(t);
    return true;
}

static VkResult VKAPI_PTR count_build(VkDevice h, VkPipelineCache cache, u32 count,
        const VkGraphicsPipelineCreateInfo *ci, const VkAllocationCallbacks *a, VkPipeline *out) {
    builds++;
    if (reject) { *out = VK_NULL_HANDLE; return VK_ERROR_OUT_OF_DEVICE_MEMORY; }
    return build(h, cache, count, ci, a, out);
}
static void begin(void) {
    VK_OK(d->vkResetCommandPool(d->h, pool, 0));
    VkCommandBufferBeginInfo bi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
    VK_OK(d->vkBeginCommandBuffer(cmd, &bi));
}
static void finish(void) {
    VK_OK(d->vkEndCommandBuffer(cmd));
    VkCommandBufferSubmitInfo cs = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO, .commandBuffer = cmd };
    VkSubmitInfo2 si = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO_2, .commandBufferInfoCount = 1, .pCommandBufferInfos = &cs };
    VK_OK(d->vkQueueSubmit2(d->queue, 1, &si, 0));
    VK_OK(d->vkQueueWaitIdle(d->queue));
}
static void transition(VkImage im, VkImageLayout a, VkImageLayout b) {
    VkImageMemoryBarrier2 mb = { .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2, .image = im,
        .oldLayout = a, .newLayout = b, .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 },
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .srcStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, .dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
        .srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT, .dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT };
    VkDependencyInfo di = { .sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO, .imageMemoryBarrierCount = 1, .pImageMemoryBarriers = &mb };
    d->vkCmdPipelineBarrier2(cmd, &di);
}
static VkResult VKAPI_PTR capture_chain(VkDevice h, const VkSwapchainCreateInfoKHR *ci, const VkAllocationCallbacks *a, VkSwapchainKHR *out) {
    VkSwapchainCreateInfoKHR i = *ci;
    REQUIRE(i.imageExtent.width == (u32)width && i.imageExtent.height == (u32)height);
    i.imageUsage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    output = i.imageFormat;
    return create(h, &i, a, out);
}
static VkResult VKAPI_PTR capture(VkQueue q, const VkPresentInfoKHR *p) {
    VkImage images[8]; u32 count = 8;
    VK_OK(d->vkGetSwapchainImagesKHR(d->h, p->pSwapchains[0], &count, images));
    VkImage im = images[p->pImageIndices[0]];
    VK_OK(d->vkQueueWaitIdle(q));
    begin();
    transition(im, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    VkBufferImageCopy2 z = { .sType = VK_STRUCTURE_TYPE_BUFFER_IMAGE_COPY_2, .imageSubresource = { 1, 0, 0, 1 }, .imageExtent = { width, height, 1 } };
    VkCopyImageToBufferInfo2 copy = { .sType = VK_STRUCTURE_TYPE_COPY_IMAGE_TO_BUFFER_INFO_2,
        .srcImage = im, .srcImageLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, .dstBuffer = buf, .regionCount = 1, .pRegions = &z };
    d->vkCmdCopyImageToBuffer2(cmd, &copy);
    transition(im, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
    VkMemoryBarrier2 host = { .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2, .srcStageMask = VK_PIPELINE_STAGE_2_TRANSFER_BIT,
        .srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT, .dstStageMask = VK_PIPELINE_STAGE_2_HOST_BIT, .dstAccessMask = VK_ACCESS_2_HOST_READ_BIT };
    VkDependencyInfo di = { .sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO, .memoryBarrierCount = 1, .pMemoryBarriers = &host };
    d->vkCmdPipelineBarrier2(cmd, &di);
    finish();
    if (!mem.coherent) {
        VkMappedMemoryRange range = { .sType = VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE, .memory = mem.mem, .offset = mem.off, .size = mem.size };
        VK_OK(d->vkInvalidateMappedMemoryRanges(d->h, 1, &range));
    }
    if (record_motion) memcpy(penultimate,pixels,sizeof penultimate);
    memcpy(pixels, mem.map, width*height*4);
    if (batch_count >= 0) {
        REQUIRE(batch_count < 4);
        memcpy(batch[batch_count++],pixels,sizeof batch[0]);
    }
    shown++;
    return present(q, p);
}

static VkImage upload(VkFormat fmt, GpuMem *m, int w, int h) {
    VkImageCreateInfo ci = { .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D, .format = fmt,
        .extent = { w, h, 1 }, .mipLevels = 1, .arrayLayers = 1, .samples = VK_SAMPLE_COUNT_1_BIT,
        .usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_SAMPLED_BIT };
    VkImage im;
    VK_OK(d->vkCreateImage(d->h, &ci, NULL, &im));
    VkImageMemoryRequirementsInfo2 qi = { .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_REQUIREMENTS_INFO_2, .image = im };
    VkMemoryRequirements2 req = { .sType = VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2 };
    d->vkGetImageMemoryRequirements2(d->h, &qi, &req);
    REQUIRE(gpu_alloc(d, &req.memoryRequirements, MEM_GPU, false, false, 0, 0, m));
    VkBindImageMemoryInfo bind = { .sType = VK_STRUCTURE_TYPE_BIND_IMAGE_MEMORY_INFO, .image = im, .memory = m->mem, .memoryOffset = m->off };
    VK_OK(d->vkBindImageMemory2(d->h, 1, &bind));
    begin();
    if (w != N || h != N) {
        VkClearColorValue white = { .float32 = { 1, 1, 1, 1 } };
        VkImageSubresourceRange range = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
        transition(im, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL);
        d->vkCmdClearColorImage(cmd, im, VK_IMAGE_LAYOUT_GENERAL, &white, 1, &range);
        finish();
        return im;
    }
    d->vkCmdUpdateBuffer(cmd, buf, 0, sizeof(input), input);
    VkMemoryBarrier2 mb = { .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2, .srcStageMask = VK_PIPELINE_STAGE_2_TRANSFER_BIT,
        .dstStageMask = VK_PIPELINE_STAGE_2_TRANSFER_BIT, .srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT, .dstAccessMask = VK_ACCESS_2_TRANSFER_READ_BIT };
    VkDependencyInfo di = { .sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO, .memoryBarrierCount = 1, .pMemoryBarriers = &mb };
    d->vkCmdPipelineBarrier2(cmd, &di);
    transition(im, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL);
    VkBufferImageCopy2 z = { .sType = VK_STRUCTURE_TYPE_BUFFER_IMAGE_COPY_2, .imageSubresource = { 1, 0, 0, 1 }, .imageExtent = { N, N, 1 } };
    VkCopyBufferToImageInfo2 copy = { .sType = VK_STRUCTURE_TYPE_COPY_BUFFER_TO_IMAGE_INFO_2,
        .srcBuffer = buf, .dstImage = im, .dstImageLayout = VK_IMAGE_LAYOUT_GENERAL, .regionCount = 1, .pRegions = &z };
    d->vkCmdCopyBufferToImage2(cmd, &copy);
    finish();
    return im;
}

static double texel(int x, int y, bool srgb) {
    x = x < 0 ? 0 : x >= N ? N-1 : x;
    y = y < 0 ? 0 : y >= N ? N-1 : y;
    double c = (input[y*N+x] & 255)/255.;
    return !srgb ? c : c <= .04045 ? c/12.92 : pow((c+.055)/1.055, 2.4);
}
static double sample_at(double x, double y, bool srgb) {
    int i = floor(x), j = floor(y);
    double u = x-i, v = y-j;
    double c = (1-v)*((1-u)*texel(i,j,srgb)+u*texel(i+1,j,srgb)) +
        v*((1-u)*texel(i,j+1,srgb)+u*texel(i+1,j+1,srgb));
    return !srgb ? c : c <= .0031308 ? 12.92*c : 1.055*pow(c,1/2.4)-.055;
}
static double ramp(double a, double b, double x) {
    double t = fmin(1, fmax(0, (x-a)/(b-a)));
    return t*t*(3-2*t);
}
static double verify(int level, bool srgb, int pattern, double *contrast) {
    double total = 0;
    *contrast = 0;
    for (int j = 0; j < height; j++) for (int i = 0; i < width; i++) {
        double x = (i+.5)*N/width-.5, y = (j+.5)*N/height-.5;
        double c = sample_at(x,y,srgb), lo = c, hi = c, sum = 0;
        double p[] = { sample_at(x-1,y,srgb), sample_at(x+1,y,srgb), sample_at(x,y-1,srgb), sample_at(x,y+1,srgb) };
        for (int k = 0; k < 4; k++) { lo = fmin(lo,p[k]); hi = fmax(hi,p[k]); sum += p[k]; }
        double gain = level == 3 ? 1.4 : level == 2 ? .85 : level == 1 ? .45 : 0;
        double w = ramp(.008,.04,hi-lo)*(1-ramp(.2,.55,hi-lo));
        double want = fmin(hi, fmax(lo, c + gain*w*(c-sum/4)));
        u32 rgba = pixels[j*width+i];
        int value = rgba & 255;
        REQUIRE((rgba >> 24) == 189 && ((rgba >> 8) & 255) == (u32)value && ((rgba >> 16) & 255) == (u32)value);
        REQUIRE(value >= lround(255*lo)-1 && value <= lround(255*hi)+1);
        REQUIRE(labs(value-lround(255*want)) <= (pattern == 1 ? 3 : 1));
        total += value;
        *contrast += fabs(value-128.);
    }
    return total/(width*height);
}
static double exercise(int pattern, bool srgb) {
    for (int y = 0; y < N; y++) for (int x = 0; x < N; x++) {
        int value = pattern == 0 ? 106 : pattern == 1 ? ((x/3+y/3)%2 ? 144 : 112) :
            ((x == 6 || x == 15 || (x > 6 && x < 15 && y == 12)) && y >= 3 && y <= 20 ? 0 : 255);
        input[y*N+x] = 0xbd000000u | value*0x010101u;
    }
    VkFormat fmt = srgb ? VK_FORMAT_R8G8B8A8_SRGB : VK_FORMAT_R8G8B8A8_UNORM;
    GpuMem m;
    VkImage im = upload(fmt, &m, N, N);
    REQUIRE(image_set("hinh.net", 0));
    Swap *s = swap_new(d, 1);
    REQUIRE(s);
    width = height = pattern == 2 ? N : 48;
    int before = shown, old_builds = builds;
    int d0 = draws, b0 = blits;
    REQUIRE(!swap_present(s, im, VK_IMAGE_LAYOUT_GENERAL, fmt, N, N, 1));
    REQUIRE(shown == before+1 && draws == d0 && blits == b0+1);
    printf("Gốc %dx%d -> %dx%d, draw %d, blit %d, trình %d\n", N, N, width, height, draws-d0, blits-b0, shown-before);
    REQUIRE(output == VK_FORMAT_B8G8R8A8_UNORM || output == VK_FORMAT_R8G8B8A8_UNORM ||
        output == VK_FORMAT_B8G8R8A8_SRGB || output == VK_FORMAT_R8G8B8A8_SRGB);
    memcpy(original, pixels, width*height*4);
    int levels[] = {0,1,2,3,1,0,2};
    double contrast[4] = {0}, mean = 0;
    for (int i = 0; i < 7; i++) {
        int level = levels[i];
        char line[] = "hinh.net=0"; line[9] += level;
        opt_live(line);
        REQUIRE(image_level[IMAGE_NET] == level);
        if (i == 6 && pattern == 1) width = MAX_W;
        int nd = draws, nb = blits;
        REQUIRE(!swap_present_image(s, im, VK_IMAGE_LAYOUT_GENERAL, fmt, N, N, 1, true, 1));
        REQUIRE(shown == before+i+2);
        REQUIRE(draws == nd + !!level && blits == nb + !level);
        if (i == 0) REQUIRE(builds == old_builds);
        if (i == 1) REQUIRE(builds == old_builds+1);
        if (!level) REQUIRE(!memcmp(original, pixels, width*height*4));
        double avg = verify(level, srgb, pattern, &contrast[level]);
        if (i == 2) mean = avg;
        if (i == 3) {
            if (pattern == 1) REQUIRE(contrast[3] > contrast[2] && contrast[2] > contrast[1] && contrast[1] > contrast[0]);
        }
    }
    swap_free(s);
    if (pattern == 1) {
        width = 48;
        s = swap_new(d, 1);
        REQUIRE(s);
        reject = true;
        old_builds = builds;
        for (int k = 0; k < 2; k++) {
            REQUIRE(!swap_present_image(s, im, VK_IMAGE_LAYOUT_GENERAL, fmt, N, N, 1, true, 1));
            REQUIRE(builds == old_builds+1 && shown == before+9+k);
            REQUIRE(!memcmp(original, pixels, width*height*4));
        }
        reject = false;
        swap_free(s);
    }
    if (pattern == 1) {
        int ratios[] = {100,85,75,67,55,50};
        for (int j = 0; j < 6; j++) {
            // Nguồn cố định N, chọn đích sao cho làm tròn tỉ lệ trả lại đúng N.
            width = height = (N*100 + ratios[j]) / (2*ratios[j]) * 2;
            REQUIRE(optics_size(width, 3, ratios[j]) == N);
            s = swap_new(d, 1);
            REQUIRE(s && image_set("hinh.optics", 0) && image_set("hinh.net", 0));
            REQUIRE(!swap_present(s, im, VK_IMAGE_LAYOUT_GENERAL, fmt, N, N, 1));
            memcpy(original, pixels, width*height*4);
            for (int mode = 0; mode <= 5; mode++) for (int net = 0; net <= 3; net++) {
                REQUIRE(image_set("hinh.tile", ratios[j]));
                REQUIRE(image_set("hinh.optics", mode));
                REQUIRE(image_set("hinh.net", net));
                int nd = draws, nb = blits, np = shown;
                bool filter = mode >= 3 && ratios[j] < 100;
                bool draw = filter || net;
                REQUIRE(!swap_present_image(s, im, VK_IMAGE_LAYOUT_GENERAL, fmt, N, N, 1, true, 1));
                REQUIRE(shown == np+1 && draws == nd+draw && blits == nb+!draw);
                if (!draw) REQUIRE(!memcmp(original, pixels, width*height*4));
                if (!filter) verify(net, srgb, pattern, &contrast[net]);
                for (int k = 0; k < width*height; k++) {
                    int value = pixels[k] & 255;
                    REQUIRE((pixels[k] >> 24) == 189 && value >= 111 && value <= 145);
                }
            }
            if (j != 5) swap_free(s);
        }
        REQUIRE(image_set("hinh.tile", 67));
        int nd = draws, nb = blits, np = shown;
        REQUIRE(!swap_present_image(s, im, VK_IMAGE_LAYOUT_GENERAL, fmt, N, N, 1, false, 1));
        REQUIRE(draws == nd && blits == nb+1 && shown == np+1);
        REQUIRE(!memcmp(original, pixels, width*height*4));
        REQUIRE(swap_present_image(s, im, VK_IMAGE_LAYOUT_GENERAL, fmt, N, N, 1, true, 4) == DXGI_ERROR_INVALID_CALL);
        REQUIRE(draws == nd && blits == nb+1 && shown == np+1);
        char reset[] = "tat"; opt_live(reset);
        swap_free(s);
    }
    d->vkDestroyImage(d->h, im, NULL); gpu_free(d, &m);
    return mean;
}

static void borders(bool srgb) {
    GpuMem m;
    VkFormat fmt = srgb ? VK_FORMAT_R8G8B8A8_SRGB : VK_FORMAT_R8G8B8A8_UNORM;
    VkImage im = upload(fmt, &m, 1280, 720);
    width = 2800; height = 1260;
    for (int shape = 0; shape < 3; shape++) {
        if (!shape) unsetenv("VIGIL_FRAME");
        else setenv("VIGIL_FRAME", shape == 1 ? "1" : "2", 1);
        Swap *s = swap_new(d, 1);
        REQUIRE(s && image_set("hinh.tile", 67));
        for (int i = 0; i < 4; i++) {
            int nd = draws, nb = blits, np = shown;
            REQUIRE(image_set("hinh.optics", i ? 4 : 0));
            REQUIRE(image_set("hinh.net", i >= 2 ? 2 : 0));
            bool draw = i == 1 || i == 2;
            REQUIRE(!swap_present_image(s, im, VK_IMAGE_LAYOUT_GENERAL, fmt, 1280, 720, 1, i != 3, 1));
            REQUIRE(shown == np+1 && draws == nd+draw && blits == nb+!draw);
            for (int y = 0; y < height; y++) for (int x = 0; x < width; x++) {
                bool black = shape != 1 && (x < 280 || x >= 2520);
                REQUIRE(pixels[y*width+x] == (black ? 0xff000000u : 0xffffffffu));
            }
        }
        swap_free(s);
    }
    d->vkDestroyImage(d->h, im, NULL); gpu_free(d, &m);
}

static VkResult VKAPI_PTR count_pairs(VkQueue q, u32 n, const VkSubmitInfo2 *info, VkFence fence) {
    // Lệnh đọc lại của capture không có fence.
    if (fence) {
        REQUIRE(n==1 && info->commandBufferInfoCount==1);
        REQUIRE(info->waitSemaphoreInfoCount==2 && info->signalSemaphoreInfoCount==2);
        REQUIRE(info->pWaitSemaphoreInfos[0].semaphore!=info->pWaitSemaphoreInfos[1].semaphore);
        REQUIRE(info->pSignalSemaphoreInfos[0].semaphore!=info->pSignalSemaphoreInfos[1].semaphore);
        if (!paired++) first_pair=fence;
    }
    return queue_submit(q,n,info,fence);
}
static void slow_motion(VkImage *images) {
    width=height=N;
    REQUIRE(image_set("hinh.fluid",2));
    Swap *s=swap_new(d,1);
    REQUIRE(s);
    acquire_image=d->vkAcquireNextImageKHR;
    d->vkAcquireNextImageKHR=busy_middle;
    for (int i=0;i<2;i++) {
        if (i) nanosleep(&(struct timespec){0,40000000},NULL);
        REQUIRE(!swap_present(s,images[0],VK_IMAGE_LAYOUT_GENERAL,VK_FORMAT_R8G8B8A8_UNORM,N,N,0));
        swap_wait_latency(s,0);
    }
    d->vkAcquireNextImageKHR=acquire_image;
    VkSemaphoreTypeCreateInfo type={ .sType=VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO,
        .semaphoreType=VK_SEMAPHORE_TYPE_TIMELINE };
    VkSemaphoreCreateInfo ci={ .sType=VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO, .pNext=&type };
    VkSemaphore gate;
    VK_OK(d->vkCreateSemaphore(d->h,&ci,NULL,&gate));
    VkSemaphoreSubmitInfo wait={ .sType=VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO,
        .semaphore=gate, .value=1, .stageMask=VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT };
    VkSubmitInfo2 block={ .sType=VK_STRUCTURE_TYPE_SUBMIT_INFO_2,
        .waitSemaphoreInfoCount=1, .pWaitSemaphoreInfos=&wait };
    VK_OK(d->vkQueueSubmit2(d->queue,1,&block,0));
    queue_submit=d->vkQueueSubmit2;
    d->vkQueueSubmit2=count_pairs;
    batch_count=paired=0;
    // Khung B bị giữ qua cả chu kỳ. C là cắt cảnh, không được ghi đè thống kê B.
    for (int i=1;i<=2;i++) {
        nanosleep(&(struct timespec){0,i==1 ? 40000000 : 65000000},NULL);
        REQUIRE(!swap_present(s,images[i],VK_IMAGE_LAYOUT_GENERAL,VK_FORMAT_R8G8B8A8_UNORM,N,N,0));
    }
    REQUIRE(paired==2 && d->vkGetFenceStatus(d->h,first_pair)==VK_NOT_READY);
    VkSemaphoreSignalInfo signal={ .sType=VK_STRUCTURE_TYPE_SEMAPHORE_SIGNAL_INFO, .semaphore=gate, .value=1 };
    VK_OK(d->vkSignalSemaphore(d->h,&signal));
    swap_wait_latency(s,0);
    d->vkQueueSubmit2=queue_submit;
    REQUIRE(paired==2 && batch_count==4);
    for (int y=0;y<N;y++) for (int x=0;x<N;x++) {
        int i=y*N+x;
        if (y>=8 && y<16 && x>=8 && x<20) {
            REQUIRE(batch[0][i]==(x>=10 && x<18 ? 0xffffffffu : 0xff000000u));
            REQUIRE(batch[1][i]==(x>=12 ? 0xffffffffu : 0xff000000u));
        } else REQUIRE(batch[0][i]==batch[1][i]);
        REQUIRE(batch[2][i]==0xffffffffu && batch[3][i]==0xffffffffu);
    }
    batch_count=-1;
    d->vkDestroySemaphore(d->h,gate,NULL);
    swap_free(s);
    REQUIRE(image_set("hinh.fluid",0));
}
static void motion_test(void) {
    setenv("VIGIL_FRAME","1",1);
    REQUIRE(image_set("hinh.optics",0) && image_set("hinh.tile",100) && image_set("hinh.net",0));
    u64 start = dvk_memory_used();
    VkImage images[3];
    GpuMem storage[3];
    width = height = N;
    for (int k=0;k<3;k++) {
        for (int y=0;y<N;y++) for (int x=0;x<N;x++) {
            int left=8+4*k;
            u32 c=x>=left && x<left+8 && y>=8 && y<16 ? 0xffffffff : 0xff000000;
            if ((y==3 && x>=2 && x<=8) || (x==5 && y>=3 && y<=9)) c=0xff888888;
            input[y*N+x]=k==2 ? 0xffffffff : c;
        }
        images[k]=upload(VK_FORMAT_R8G8B8A8_UNORM,storage+k,N,N);
    }
    Swap *s=swap_new(d,1);
    REQUIRE(s);
    REQUIRE(!image_set("hinh.fluid",1));
    record_motion=true;
    int generated=0;
    for (int k=0;k<16;k++) {
        if (k==0 || k==13 || k==15) REQUIRE(image_set("hinh.fluid",0));
        if (k==2 || k==14) REQUIRE(image_set("hinh.fluid",2));
        if (k==10) {
            acquire_image=d->vkAcquireNextImageKHR;
            d->vkAcquireNextImageKHR=busy_middle;
        }
        if (k==12) width=height=2*N;
        if (k==14) {
            original_buffer=d->vkCreateBuffer;
            d->vkCreateBuffer=reject_storage;
        }
        int old=shown;
        int side=k==11 ? 2 : k%2;
        struct timespec t;
        clock_gettime(CLOCK_MONOTONIC,&t);
        REQUIRE(!swap_present(s,images[side],VK_IMAGE_LAYOUT_GENERAL,VK_FORMAT_R8G8B8A8_UNORM,N,N,0));
        swap_wait_latency(s,0);
        if (k==14) { d->vkCreateBuffer=original_buffer; REQUIRE(rejected); }
        if (k==10) d->vkAcquireNextImageKHR=acquire_image;
        if (k<3 || k==10 || k>=12) REQUIRE(shown==old+1);
        if (k==11) {
            REQUIRE(shown==old+2);
            REQUIRE(!memcmp(penultimate,pixels,sizeof penultimate));
        }
        REQUIRE(shown==old+1 || shown==old+2);
        if (shown==old+2 && k!=11) {
            ++generated;
            for (int y=0;y<N;y++) for (int x=0;x<N;x++) {
                int i=y*N+x;
                if (y>=8 && y<16 && x>=8 && x<20)
                    REQUIRE(penultimate[i]==(x>=10 && x<18 ? 0xffffffffu : 0xff000000u));
                else REQUIRE(penultimate[i]==pixels[i]);
            }
        }
        if (k<11) REQUIRE(pixels[10*N+8]==(side ? 0xff000000u : 0xffffffffu));
        if (k==11) REQUIRE(pixels[0]==0xffffffffu);
        t.tv_nsec+=70000000;
        if (t.tv_nsec>=1000000000) { t.tv_nsec-=1000000000; ++t.tv_sec; }
        clock_nanosleep(CLOCK_MONOTONIC,TIMER_ABSTIME,&t,NULL);
    }
    REQUIRE(generated>0);
    swap_free(s);
    slow_motion(images);
    for (int k=0;k<3;k++) {
        d->vkDestroyImage(d->h,images[k],NULL);
        gpu_free(d,storage+k);
    }
    REQUIRE(dvk_memory_used()==start);
    record_motion=false;
    printf("FluidMotion: %d khung giữa\n",generated);
}
int main(void) {
    static Thread fake;
    self = &fake;
    setenv("VIGIL_VK_WSI", "driver", 1);
    unsetenv("VIGIL_OPTICS_BASE");
    setenv("VIGIL_FRAME", "1", 1); // bài RCAS cũ kéo nguồn vuông ra 72×48
    char presets[] = "tat;bat;cao", off[] = "hinh.net=2;tat";
    opt_live(presets); REQUIRE(!image_level[IMAGE_NET]);
    opt_live(off); REQUIRE(!image_level[IMAGE_NET]);
    char config[] = "hinh.tile=67;hinh.optics=4;hinh.net=3;bat;cao;hinh.tile=60;hinh.optics=6;hinh.net=4";
    opt_live(config);
    REQUIRE(image_level[IMAGE_TILE] == 67 && image_level[IMAGE_OPTICS] == 4 && image_level[IMAGE_NET] == 3);
    REQUIRE(!image_set("hinh.tile", 0) && !image_set("hinh.net", -1));
    char reset[] = "tat;hinh.tile=100;hinh.tile=50x"; opt_live(reset);
    REQUIRE(image_level[IMAGE_TILE] == 100 && !image_level[IMAGE_OPTICS] && !image_level[IMAGE_NET]);
    d = dev_get(); REQUIRE(d && d->vkQueuePresentKHR && d->vkCreateSwapchainKHR);
    u64 start = dvk_memory_used();
    draw_cmd = d->vkCmdDraw; d->vkCmdDraw = count_draw;
    blit_cmd = d->vkCmdBlitImage2; d->vkCmdBlitImage2 = count_blit;
    present = d->vkQueuePresentKHR; create = d->vkCreateSwapchainKHR;
    build = d->vkCreateGraphicsPipelines; d->vkCreateGraphicsPipelines = count_build;
    d->vkQueuePresentKHR = capture; d->vkCreateSwapchainKHR = capture_chain;
    VkCommandPoolCreateInfo pi = { .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, .queueFamilyIndex = d->family };
    VK_OK(d->vkCreateCommandPool(d->h, &pi, NULL, &pool));
    VkCommandBufferAllocateInfo ai = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = pool, .commandBufferCount = 1 };
    VK_OK(d->vkAllocateCommandBuffers(d->h, &ai, &cmd));
    VkBufferCreateInfo bi = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = sizeof(pixels),
        .usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT };
    VK_OK(d->vkCreateBuffer(d->h, &bi, NULL, &buf));
    VkBufferMemoryRequirementsInfo2 qi = { .sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_REQUIREMENTS_INFO_2, .buffer = buf };
    VkMemoryRequirements2 req = { .sType = VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2 };
    d->vkGetBufferMemoryRequirements2(d->h, &qi, &req);
    REQUIRE(gpu_alloc(d, &req.memoryRequirements, MEM_READBACK, true, false, 0, 0, &mem));
    VkBindBufferMemoryInfo bind = { .sType = VK_STRUCTURE_TYPE_BIND_BUFFER_MEMORY_INFO, .buffer = buf, .memory = mem.mem, .memoryOffset = mem.off };
    VK_OK(d->vkBindBufferMemory2(d->h, 1, &bind));
    for (int i = 0; i < 3; i++) {
        double a = exercise(i, false);
        double b = exercise(i, true);
        REQUIRE(fabs(a-b) <= 1);
    }
    borders(false); borders(true);
    motion_test();
    d->vkQueuePresentKHR = present; d->vkCreateSwapchainKHR = create;
    d->vkCmdDraw = draw_cmd; d->vkCmdBlitImage2 = blit_cmd;
    d->vkCreateGraphicsPipelines = build;
    d->vkDestroyCommandPool(d->h, pool, NULL); d->vkDestroyBuffer(d->h, buf, NULL); gpu_free(d, &mem);
    REQUIRE(dvk_memory_used() == start);
    printf("ĐẠT %d khung headless\n", shown);
    return 0;
}
