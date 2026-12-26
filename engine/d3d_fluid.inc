// Chỉ luồng trình đọc thống kê và nộp. Luồng game ghi A/B theo thứ tự queue.
static const u32 fluid_spv[] =
#include "d3d_fluid_spv.h"
;

u64 fluid_submitted(void) { return atomic_load(&fluid_sent); }

static void fluid_stop(Swap *s) {
    pthread_mutex_lock(&s->m);
    s->quit = true;
    pthread_cond_broadcast(&s->cv);
    while (s->threaded) pthread_cond_wait(&s->cv, &s->m);
    s->quit = false;
    pthread_mutex_unlock(&s->m);
}
static void fluid_destroy(Swap *s) {
    FluidGpu *g = s->fm;
    if (!g) return;
    Dev *d = s->d;
    Frame *f = &g->extra;
    if (f->pool) d->vkDestroyCommandPool(d->h, f->pool, NULL);
    if (f->fence) d->vkDestroyFence(d->h, f->fence, NULL);
    if (f->got) d->vkDestroySemaphore(d->h, f->got, NULL);
    if (g->pipe) d->vkDestroyPipeline(d->h, g->pipe, NULL);
    if (g->layout) d->vkDestroyPipelineLayout(d->h, g->layout, NULL);
    if (g->pool) d->vkDestroyDescriptorPool(d->h, g->pool, NULL);
    if (g->bindings) d->vkDestroyDescriptorSetLayout(d->h, g->bindings, NULL);
    if (g->query) d->vkDestroyQueryPool(d->h, g->query, NULL);
    if (g->buf) d->vkDestroyBuffer(d->h, g->buf, NULL);
    if (g->stats.buf) d->vkDestroyBuffer(d->h, g->stats.buf, NULL);
    gpu_free(d, &g->mem);
    gpu_free(d, &g->stats.mem);
    free(g);
    s->fm = NULL;
    s->fluid.active = false;
}

static bool fluid_make(Swap *s, u32 spare) {
    Dev *d = s->d;
    VkQueueFamilyProperties props[16];
    u32 count = LEN(props);
    d->vkGetPhysicalDeviceQueueFamilyProperties(d->phys, &count, props);
    if (!self || !spare || !net_rgba(s->cfmt) || d->family >= count ||
        !(props[d->family].queueFlags & VK_QUEUE_COMPUTE_BIT)) return false;
    u64 bytes = 12ull*s->cw*s->ch + 8ull*((s->cw+3)/4)*((s->ch+3)/4);
    if (bytes > d->props.limits.maxStorageBufferRange) return false;
    FluidGpu *g = s->fm = calloc(1, sizeof *g);
    if (!g) return false;
    g->depth = spare;
    g->bits = props[d->family].timestampValidBits;
    VkBufferCreateInfo bi = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = bytes,
        .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT };
    if (d->vkCreateBuffer(d->h, &bi, NULL, &g->buf)) { g->buf = 0; return false; }
    VkBufferMemoryRequirementsInfo2 info = { .sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_REQUIREMENTS_INFO_2, .buffer = g->buf };
    VkMemoryRequirements2 req = { .sType = VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2 };
    d->vkGetBufferMemoryRequirements2(d->h, &info, &req);
    if (!gpu_alloc(d, &req.memoryRequirements, MEM_GPU, true, true, 0, g->buf, &g->mem)) return false;
    VkBindBufferMemoryInfo bind = { .sType = VK_STRUCTURE_TYPE_BIND_BUFFER_MEMORY_INFO,
        .buffer = g->buf, .memory = g->mem.mem, .memoryOffset = g->mem.off };
    if (d->vkBindBufferMemory2(d->h, 1, &bind) || frame_room_usage(d, &g->stats, 8, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT)) return false;
    VkDescriptorSetLayoutBinding bindings[2] = {
        {0,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1,VK_SHADER_STAGE_COMPUTE_BIT,NULL},
        {1,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1,VK_SHADER_STAGE_COMPUTE_BIT,NULL}
    };
    VkDescriptorSetLayoutCreateInfo dl = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
        .bindingCount = 2, .pBindings = bindings };
    if (d->vkCreateDescriptorSetLayout(d->h, &dl, NULL, &g->bindings)) { g->bindings = 0; return false; }
    VkDescriptorPoolSize capacity = {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,2};
    VkDescriptorPoolCreateInfo dp = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
        .maxSets = 1, .poolSizeCount = 1, .pPoolSizes = &capacity };
    if (d->vkCreateDescriptorPool(d->h, &dp, NULL, &g->pool)) { g->pool = 0; return false; }
    VkDescriptorSetAllocateInfo alloc = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
        .descriptorPool = g->pool, .descriptorSetCount = 1, .pSetLayouts = &g->bindings };
    if (d->vkAllocateDescriptorSets(d->h, &alloc, &g->set)) return false;
    VkDescriptorBufferInfo buffers[] = {{g->buf,0,bytes},{g->stats.buf,0,8}};
    VkWriteDescriptorSet write[2];
    for (u32 i=0;i<2;i++) write[i] = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
        .dstSet = g->set, .dstBinding = i, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
        .pBufferInfo = buffers+i };
    d->vkUpdateDescriptorSets(d->h, 2, write, 0, NULL);
    VkPushConstantRange range = { VK_SHADER_STAGE_COMPUTE_BIT,0,16 };
    VkPipelineLayoutCreateInfo pl = { .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
        .setLayoutCount = 1, .pSetLayouts = &g->bindings, .pushConstantRangeCount = 1, .pPushConstantRanges = &range };
    if (d->vkCreatePipelineLayout(d->h, &pl, NULL, &g->layout)) { g->layout = 0; return false; }
    VkShaderModuleCreateInfo sm = { .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
        .codeSize = sizeof fluid_spv, .pCode = fluid_spv };
    VkShaderModule module;
    if (d->vkCreateShaderModule(d->h, &sm, NULL, &module)) return false;
    VkComputePipelineCreateInfo ci = { .sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,
        .layout = g->layout, .stage = { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
        .stage = VK_SHADER_STAGE_COMPUTE_BIT, .module = module, .pName = "main" } };
    VkResult r = d->vkCreateComputePipelines(d->h, 0, 1, &ci, NULL, &g->pipe);
    d->vkDestroyShaderModule(d->h, module, NULL);
    if (r) return false;
    VkQueryPoolCreateInfo qp = { .sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO,
        .queryType = VK_QUERY_TYPE_TIMESTAMP, .queryCount = 2 };
    if (g->bits && d->vkCreateQueryPool(d->h, &qp, NULL, &g->query)) g->query = 0;
    VkSemaphoreCreateInfo sem = { .sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
    if (d->vkCreateSemaphore(d->h, &sem, NULL, &g->extra.got)) { g->extra.got = 0; return false; }
    if (frame_init(d, &g->extra) || d->vkEndCommandBuffer(g->extra.cmd)) return false;
    s->fluid = (FluidMeter){ .active = true, .epoch = now_ns() };
    s->fluid_reported = 0;
    s->fm_stale = false;
    s->threaded = true;
    if (!thread_start_host(show_loop, s)) { s->threaded = false; return false; }
    fprintf(stderr,"Vigil FluidMotion 2×: %ux%u, %u ảnh, timing=%d, timestamp=%d\n",
            s->cw, s->ch, s->img_n, man_cycle != NULL, g->query != 0);
    return true;
}

static void fluid_barrier(Dev *d, VkCommandBuffer cmd) {
    VkMemoryBarrier2 m = { .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2,
        .srcStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, .srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT,
        .dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT | VK_PIPELINE_STAGE_2_HOST_BIT,
        .dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT | VK_ACCESS_2_HOST_READ_BIT };
    barriers(d, cmd, NULL, 0, &m);
}
static void fluid_record(Swap *s, Frame *f, u32 at, Picture area, int interval, u64 time, u32 w, u32 h) {
    FluidGpu *g = s->fm;
    Dev *d = s->d;
    VkCommandBuffer cmd = f->cmd;
    u64 gap = time - g->previous;
    bool stable = g->width == w && g->height == h && gap >= 8000000 && gap <= 100000000 &&
                  gap*4 >= g->gap*3 && gap*4 <= g->gap*5;
    g->width = w;
    g->height = h;
    g->gap = g->previous ? gap : 0;
    g->previous = time;
    bool compute = stable && gap+500000 >= 2*atomic_load(&g->refresh) &&
                   time >= atomic_load(&g->cooldown) && !atomic_exchange(&g->occupied,true);
    g->jobs[s->head%FRAMES] = (FluidJob){at,area,interval,time,g->gap,compute};
    u32 pc[] = { s->cw,s->ch,(u32)(s->head&1),0 };
    VkImage im = s->img[at];
    fluid_barrier(d,cmd);
    VkImageMemoryBarrier2 a = turn(im,VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,true,false);
    barriers(d,cmd,&a,1,NULL);
    VkBufferImageCopy2 z = { .sType = VK_STRUCTURE_TYPE_BUFFER_IMAGE_COPY_2,
        .bufferOffset = 4ull*s->cw*s->ch*pc[2], .imageSubresource = {1,0,0,1}, .imageExtent = {s->cw,s->ch,1} };
    VkCopyImageToBufferInfo2 copy = { .sType = VK_STRUCTURE_TYPE_COPY_IMAGE_TO_BUFFER_INFO_2,
        .srcImage = im, .srcImageLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, .dstBuffer = g->buf,
        .regionCount = 1, .pRegions = &z };
    d->vkCmdCopyImageToBuffer2(cmd,&copy);
    a = turn(im,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,false,false);
    barriers(d,cmd,&a,1,NULL);
    if (!compute) return;
    d->vkCmdFillBuffer(cmd,g->stats.buf,0,8,0);
    fluid_barrier(d,cmd);
    if (g->query) {
        d->vkCmdResetQueryPool(cmd,g->query,0,2);
        d->vkCmdWriteTimestamp2(cmd,VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,g->query,0);
    }
    d->vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,g->pipe);
    d->vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,g->layout,0,1,&g->set,0,NULL);
    for (pc[3]=0;pc[3]<2;pc[3]++) {
        u32 step = pc[3] ? 8 : 32;
        d->vkCmdPushConstants(cmd,g->layout,VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof pc,pc);
        d->vkCmdDispatch(cmd,(s->cw+step-1)/step,(s->ch+step-1)/step,pc[3] ? 1 : 2);
        fluid_barrier(d,cmd);
    }
    if (g->query) d->vkCmdWriteTimestamp2(cmd,VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,g->query,1);
}

static bool fluid_present(Swap *s, u32 at, u64 target, bool timed, bool generated) {
    Dev *d = s->d;
    VkPresentTimeGOOGLE when = {0};
    VkPresentTimesInfoGOOGLE times = { VK_STRUCTURE_TYPE_PRESENT_TIMES_INFO_GOOGLE,NULL,1,&when };
    VkPresentInfoKHR p = { .sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR, .waitSemaphoreCount = 1,
        .pWaitSemaphores = &s->done[at], .swapchainCount = 1, .pSwapchains = &s->chain, .pImageIndices = &at };
    if (timed) {
        when.presentID = ++s->man.id;
        when.desiredPresentTime = target;
        p.pNext = &times;
    } else if (target > now_ns()) sleep_until(target);
    pthread_mutex_lock(&d->queue_mu);
    VkResult r = d->vkQueuePresentKHR(d->queue,&p);
    pthread_mutex_unlock(&d->queue_mu);
    if (r && (r != VK_SUBOPTIMAL_KHR || chain_moved(s))) s->fm_stale = true;
    if (r && r != VK_SUBOPTIMAL_KHR) {
        fprintf(stderr,"Vigil FluidMotion present: %d\n",r);
        return false;
    }
    atomic_fetch_add(&fluid_sent,1);
    FluidWindow *out = fluid_window(&s->fluid,now_ns());
    if (out) { ++out->submitted; out->generated += generated; }
    return true;
}
static bool fluid_ready(Swap *s, Frame *f, u64 deadline, u64 half) {
    FluidGpu *g = s->fm;
    Dev *d = s->d;
    u64 now = now_ns();
    if (d->vkWaitForFences(d->h,1,&f->fence,1,deadline > now ? deadline-now : 0)) {
        g->cooldown = now_ns()+half*4;
        return false;
    }
    if (g->query) {
        u64 stamps[2];
        if (!d->vkGetQueryPoolResults(d->h,g->query,0,2,sizeof stamps,stamps,8,VK_QUERY_RESULT_64_BIT)) {
            u64 ticks = (stamps[1]-stamps[0]) & (UINT64_MAX >> (64-g->bits));
            u64 ns = (u64)((double)ticks*d->props.limits.timestampPeriod);
            FluidWindow *out = fluid_window(&s->fluid,now_ns());
            if (out) { ++out->measured; out->gpu_ns += ns; }
            if (ns >= half) { g->cooldown = now_ns()+500000000; return false; }
        }
    }
    GpuMem *mem = &g->stats.mem;
    if (!mem->coherent) {
        VkMappedMemoryRange range = { .sType = VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE,
            .memory = mem->mem, .offset = mem->off, .size = mem->size };
        if (d->vkInvalidateMappedMemoryRanges(d->h,1,&range)) return false;
    }
    const u32 *stats = mem->map;
    u32 cells = ((s->cw+3)/4)*((s->ch+3)/4);
    return stats[0] && stats[1]*5 < cells && now_ns() < deadline;
}
static void fluid_middle(Swap *s, u64 deadline, bool timed) {
    Dev *d = s->d;
    FluidGpu *g = s->fm;
    Frame *f = &g->extra;
    if (f->busy) {
        if (d->vkGetFenceStatus(d->h,f->fence) || d->vkResetFences(d->h,1,&f->fence)) return;
        f->busy = false;
    }
    if (frame_init(d,f) || now_ns()+250000 >= deadline || pthread_mutex_trylock(&s->m)) return;
    if (s->quit || s->head-s->tail > 1 || image_level[IMAGE_FLUID] != 2) {
        pthread_mutex_unlock(&s->m);
        return;
    }
    u32 at;
    VkResult r = d->vkAcquireNextImageKHR(d->h,s->chain,0,f->got,0,&at);
    pthread_mutex_unlock(&s->m);
    if (r && r != VK_SUBOPTIMAL_KHR) {
        if (r < 0) s->fm_stale = true;
        return;
    }
    VkImage im = s->img[at];
    VkImageMemoryBarrier2 a = turn(im,VK_IMAGE_LAYOUT_UNDEFINED,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,true,true);
    barriers(d,f->cmd,&a,1,NULL);
    VkBufferImageCopy2 z = { .sType = VK_STRUCTURE_TYPE_BUFFER_IMAGE_COPY_2, .bufferOffset = 8ull*s->cw*s->ch,
        .imageSubresource = {1,0,0,1}, .imageExtent = {s->cw,s->ch,1} };
    VkCopyBufferToImageInfo2 copy = { .sType = VK_STRUCTURE_TYPE_COPY_BUFFER_TO_IMAGE_INFO_2,
        .srcBuffer = g->buf, .dstImage = im, .dstImageLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        .regionCount = 1, .pRegions = &z };
    d->vkCmdCopyBufferToImage2(f->cmd,&copy);
    a = turn(im,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,false,true);
    barriers(d,f->cmd,&a,1,NULL);
    if (d->vkEndCommandBuffer(f->cmd) || submit(d,f->cmd,f->got,s->done[at],f->fence,false)) {
        s->fm_stale = true;
        return;
    }
    f->busy = true;
    fluid_present(s,at,deadline,timed,true);
}
static void fluid_show(Swap *s) {
    FluidGpu *g = s->fm;
    FluidJob j = g->jobs[s->tail%FRAMES];
    FluidWindow *in = fluid_window(&s->fluid,j.time);
    if (in) ++in->real;
    bool timed = man_read(s);
    g->refresh = timed ? s->man.refresh : 0;
    u64 now = now_ns(), real = j.time;
    if (pacing(j.interval)) {
        i64 t = frame_next_time(now,(timed ? (i64)s->man.refresh : 16666667ll)*j.interval);
        if (t > 0 && (u64)t > real) real = (u64)t;
    }
    // Dành 3/8 chu kỳ cho GPU. Neo vào đầu vào để không tích lũy trễ.
    bool cadence = j.period >= 8000000 && j.period <= 100000000 &&
                   (!timed || j.period+500000 >= 2*s->man.refresh);
    if (cadence && real < j.time+j.period*7/8) real = j.time+j.period*7/8;
    if (j.compute) {
        u64 mid = g->target < real ? g->target+(real-g->target)/2 : 0;
        if (cadence && !s->fm_stale && g->target && mid > j.time &&
            fluid_ready(s,&s->f[s->tail%FRAMES],mid,j.period/2))
            fluid_middle(s,mid,timed);
        atomic_store(&g->occupied,false);
    }
    if (real < now_ns()) real = now_ns();
    bool ok = fluid_present(s,j.at,real,timed,false);
    g->target = ok ? real : 0;
    if (ok && gui_native_picture) gui_native_picture(s->window,j.area);
    now = now_ns();
    if (now-s->fluid.epoch >= 2000000000ull) {
        FluidWindow *w = fluid_window(&s->fluid,now-2000000000ull);
        if (w && w->start > s->fluid_reported) {
            s->fluid_reported = w->start;
            fprintf(stderr,"Vigil FluidMotion /s: %u thật, %u sinh, %u đã nộp, %u có phản hồi hiển thị, GPU %.3f ms (%u mẫu)\n",
                w->real,w->generated,w->submitted,w->displayed,
                w->measured ? w->gpu_ns/1e6/w->measured : -1.,w->measured);
        }
    }
}
