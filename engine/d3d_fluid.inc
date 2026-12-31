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
static void fluid_program_drop(Swap *s) {
    FluidProgram *p = &s->fluid_program;
    Dev *d = s->d;
    if (p->pipe) d->vkDestroyPipeline(d->h, p->pipe, NULL);
    if (p->layout) d->vkDestroyPipelineLayout(d->h, p->layout, NULL);
    if (p->bindings) d->vkDestroyDescriptorSetLayout(d->h, p->bindings, NULL);
    *p = (FluidProgram){0};
}
static bool fluid_program_make(Swap *s) {
    Dev *d = s->d;
    FluidProgram *p = &s->fluid_program;
    if (p->pipe) return true;
    VkDescriptorSetLayoutBinding bindings[2] = {
        {0,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1,VK_SHADER_STAGE_COMPUTE_BIT,NULL},
        {1,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1,VK_SHADER_STAGE_COMPUTE_BIT,NULL}
    };
    VkDescriptorSetLayoutCreateInfo dl = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
        .bindingCount = 2, .pBindings = bindings };
    if (d->vkCreateDescriptorSetLayout(d->h, &dl, NULL, &p->bindings)) { p->bindings = 0; return false; }
    VkPushConstantRange range = { VK_SHADER_STAGE_COMPUTE_BIT,0,16 };
    VkPipelineLayoutCreateInfo pl = { .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
        .setLayoutCount = 1, .pSetLayouts = &p->bindings, .pushConstantRangeCount = 1, .pPushConstantRanges = &range };
    if (d->vkCreatePipelineLayout(d->h, &pl, NULL, &p->layout)) { p->layout = 0; return false; }
    VkShaderModuleCreateInfo sm = { .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
        .codeSize = sizeof fluid_spv, .pCode = fluid_spv };
    VkShaderModule module;
    if (d->vkCreateShaderModule(d->h, &sm, NULL, &module)) return false;
    VkComputePipelineCreateInfo ci = { .sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,
        .layout = p->layout, .stage = { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
        .stage = VK_SHADER_STAGE_COMPUTE_BIT, .module = module, .pName = "main" } };
    VkResult r = d->vkCreateComputePipelines(d->h, d->cache, 1, &ci, NULL, &p->pipe);
    d->vkDestroyShaderModule(d->h, module, NULL);
    if (r) { p->pipe = 0; return false; }
    return true;
}

static void fluid_destroy(Swap *s) {
    FluidGpu *g = s->fm;
    if (!g) return;
    Dev *d = s->d;
    for (u32 slot=0;slot<FRAMES;slot++) {
        Frame *f = &g->stats[slot];
        if (f->got) d->vkDestroySemaphore(d->h, f->got, NULL);
        if (f->buf) d->vkDestroyBuffer(d->h, f->buf, NULL);
        gpu_free(d, &f->mem);
    }
    if (g->pool) d->vkDestroyDescriptorPool(d->h, g->pool, NULL);
    if (g->query) d->vkDestroyQueryPool(d->h, g->query, NULL);
    if (g->buf) d->vkDestroyBuffer(d->h, g->buf, NULL);
    gpu_free(d, &g->mem);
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
    g->depth = (spare+1)/2;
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
    if (d->vkBindBufferMemory2(d->h, 1, &bind)) return false;
    if (!fluid_program_make(s)) return false;
    VkDescriptorPoolSize capacity = {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,2*FRAMES};
    VkDescriptorPoolCreateInfo dp = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
        .maxSets = FRAMES, .poolSizeCount = 1, .pPoolSizes = &capacity };
    if (d->vkCreateDescriptorPool(d->h, &dp, NULL, &g->pool)) { g->pool = 0; return false; }
    VkDescriptorSetAllocateInfo alloc = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
        .descriptorPool = g->pool, .descriptorSetCount = 1, .pSetLayouts = &s->fluid_program.bindings };
    VkSemaphoreCreateInfo sem = { .sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
    for (u32 slot=0;slot<FRAMES;slot++) {
        Frame *stats = &g->stats[slot];
        if (d->vkCreateSemaphore(d->h,&sem,NULL,&stats->got)) { stats->got = 0; return false; }
        if (frame_room_usage(d,stats,8,VK_BUFFER_USAGE_STORAGE_BUFFER_BIT)) return false;
        if (d->vkAllocateDescriptorSets(d->h, &alloc, &g->set[slot])) return false;
        VkDescriptorBufferInfo buffers[] = {{g->buf,0,bytes},{stats->buf,0,8}};
        VkWriteDescriptorSet write[2];
        for (u32 i=0;i<2;i++) write[i] = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
            .dstSet = g->set[slot], .dstBinding = i, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
            .pBufferInfo = buffers+i };
        d->vkUpdateDescriptorSets(d->h, 2, write, 0, NULL);
    }
    // Timestamp slots and descriptors belong to this chain only.
    VkQueryPoolCreateInfo qp = { .sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO,
        .queryType = VK_QUERY_TYPE_TIMESTAMP, .queryCount = 2*FRAMES };
    if (g->bits && d->vkCreateQueryPool(d->h, &qp, NULL, &g->query)) g->query = 0;
    s->fluid = (FluidMeter){ .active = true, .epoch = now_ns() };
    s->fluid_reported = 0;
    s->fm_stale = false;
    s->threaded = true;
    if (!thread_start_host(show_loop, s)) { s->threaded = false; return false; }
    fprintf(stderr,"Vigil FluidMotion 2×: %ux%u, %u ảnh, tối đa %u khung bay, timing=%d, timestamp=%d\n",
            s->cw, s->ch, s->img_n, g->depth, man_cycle != NULL, g->query != 0);
    return true;
}

static void fluid_barrier(Dev *d, VkCommandBuffer cmd) {
    VkMemoryBarrier2 m = { .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2,
        .srcStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, .srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT,
        .dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT | VK_PIPELINE_STAGE_2_HOST_BIT,
        .dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT | VK_ACCESS_2_HOST_READ_BIT };
    barriers(d, cmd, NULL, 0, &m);
}
static void fluid_record(Swap *s, Frame *f, u32 at, Picture area, int interval, u64 time, u32 w, u32 h, VkImage ready) {
    FluidGpu *g = s->fm;
    Dev *d = s->d;
    VkCommandBuffer cmd = f->cmd;
    if (time < s->fluid.epoch) time = s->fluid.epoch;
    u64 gap = time - g->previous;
    u32 slot = s->head%FRAMES;
    bool pair = g->previous && g->width == w && g->height == h && gap <= 100000000;
    g->width = w;
    g->height = h;
    g->previous = time;
    if (!pair) g->gap = 0;
    else g->gap = g->gap ? (7*g->gap+gap)/8 : gap;
    FluidJob *j = &g->jobs[slot];
    *j = (FluidJob){ .at=at, .area=area, .interval=interval, .time=time, .period=g->gap };
    if (atomic_load(&g->skip)) {
        // Only the final skipped frame can be the reference for the next pair.
        // The presenter only ever extends this counter. The producer alone
        // decrements it, so returning early cannot leave a stale A/B slot.
        u32 remaining = atomic_fetch_sub(&g->skip,1);
        j->throttled = true;
        if (remaining > 1) {
            if (ready == s->img[at]) {
                VkImageMemoryBarrier2 end = turn(ready,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,false,false);
                barriers(d,cmd,&end,1,NULL);
            }
            return;
        }
    } else if (pair && g->gap >= 8000000 && g->gap+500000 >= 2*atomic_load(&g->refresh)) {
        VkResult r = d->vkAcquireNextImageKHR(d->h,s->chain,0,g->stats[slot].got,0,&j->middle);
        j->compute = !r || r == VK_SUBOPTIMAL_KHR;
        j->missed = !j->compute;
        if (r < 0) s->fm_stale = true;
    }
    u32 pc[] = { s->cw,s->ch,(u32)(s->head&1),0 };
    VkImage im = ready ? ready : s->img[at];
    // Kết thúc cả đọc lẫn ghi SSBO của lần nộp trước khi xoay A/B.
    fluid_barrier(d,cmd);
    if (j->compute && g->query) {
        d->vkCmdResetQueryPool(cmd,g->query,2*slot,2);
        d->vkCmdWriteTimestamp2(cmd,VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,g->query,2*slot);
    }
    VkImageMemoryBarrier2 a = turn(im,VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,true,false);
    if (!ready) barriers(d,cmd,&a,1,NULL);
    VkBufferImageCopy2 z = { .sType = VK_STRUCTURE_TYPE_BUFFER_IMAGE_COPY_2,
        .bufferOffset = 4ull*s->cw*s->ch*pc[2], .imageSubresource = {1,0,0,1}, .imageExtent = {s->cw,s->ch,1} };
    VkCopyImageToBufferInfo2 copy = { .sType = VK_STRUCTURE_TYPE_COPY_IMAGE_TO_BUFFER_INFO_2,
        .srcImage = im, .srcImageLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, .dstBuffer = g->buf,
        .regionCount = 1, .pRegions = &z };
    d->vkCmdCopyImageToBuffer2(cmd,&copy);
    a = turn(im,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,false,false);
    if (im == s->img[at]) barriers(d,cmd,&a,1,NULL);
    if (!j->compute) return;
    d->vkCmdFillBuffer(cmd,g->stats[slot].buf,0,8,0);
    fluid_barrier(d,cmd);
    d->vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,s->fluid_program.pipe);
    d->vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,s->fluid_program.layout,0,1,&g->set[slot],0,NULL);
    // Snapshot once. A live settings change must not mix two flow algorithms.
    const u32 base = image_level[IMAGE_FLOW] ? 2 : 0;
    for (u32 pass=0;pass<2;pass++) {
        pc[3]=base+pass;
        u32 step = pass ? 8 : 32;
        d->vkCmdPushConstants(cmd,s->fluid_program.layout,VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof pc,pc);
        d->vkCmdDispatch(cmd,(s->cw+step-1)/step,(s->ch+step-1)/step,(pass || base) ? 1 : 2);
        fluid_barrier(d,cmd);
    }
    im = s->img[j->middle];
    a = turn(im,VK_IMAGE_LAYOUT_UNDEFINED,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,true,true);
    barriers(d,cmd,&a,1,NULL);
    z = (VkBufferImageCopy2){ .sType = VK_STRUCTURE_TYPE_BUFFER_IMAGE_COPY_2, .bufferOffset = 8ull*s->cw*s->ch,
        .imageSubresource = {1,0,0,1}, .imageExtent = {s->cw,s->ch,1} };
    VkCopyBufferToImageInfo2 output = { .sType = VK_STRUCTURE_TYPE_COPY_BUFFER_TO_IMAGE_INFO_2,
        .srcBuffer = g->buf, .dstImage = im, .dstImageLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        .regionCount = 1, .pRegions = &z };
    d->vkCmdCopyBufferToImage2(cmd,&output);
    a = turn(im,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,false,true);
    barriers(d,cmd,&a,1,NULL);
    if (g->query) d->vkCmdWriteTimestamp2(cmd,VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,g->query,2*slot+1);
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
    if (generated) atomic_fetch_add(&fluid_generated_count,1);
    FluidWindow *out = fluid_window(&s->fluid,now_ns());
    if (out) { ++out->submitted; out->generated += generated; }
    return true;
}
static bool fluid_valid(Swap *s, u32 slot, u64 period) {
    FluidGpu *g = s->fm;
    Dev *d = s->d;
    if (g->query) {
        u64 stamps[2];
        if (!d->vkGetQueryPoolResults(d->h,g->query,2*slot,2,sizeof stamps,stamps,8,VK_QUERY_RESULT_64_BIT)) {
            u64 ticks = (stamps[1]-stamps[0]) & (UINT64_MAX >> (64-g->bits));
            u64 ns = (u64)((double)ticks*d->props.limits.timestampPeriod);
            FluidWindow *out = fluid_window(&s->fluid,now_ns());
            if (out) { ++out->measured; out->gpu_ns += ns; }
            g->expensive = ns > period/4 ? g->expensive+1 : 0;
            if (g->expensive >= 4) {
                atomic_store(&g->skip,3);
                g->expensive = 0;
            }
        }
    }
    GpuMem *mem = &g->stats[slot].mem;
    if (!mem->coherent) {
        VkMappedMemoryRange range = { .sType = VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE,
            .memory = mem->mem, .offset = mem->off, .size = mem->size };
        if (d->vkInvalidateMappedMemoryRanges(d->h,1,&range)) return false;
    }
    const u32 *stats = mem->map;
    u32 cells = ((s->cw+3)/4)*((s->ch+3)/4);
    return stats[0] && stats[1]*5 < 2*cells;
}
// Chỉ xem fence đã công bố. Slot sau không thể tái sử dụng trước khi tail tăng.
static bool fluid_next_ready(Swap *s, u64 until) {
    pthread_mutex_lock(&s->m);
    bool queued = s->head-s->tail > 1;
    pthread_mutex_unlock(&s->m);
    if (!queued) return false;
    VkFence next = s->f[(s->tail+1)%FRAMES].fence;
    u64 now = now_ns();
    if (until > now)
        return s->d->vkWaitForFences(s->d->h,1,&next,1,until-now) == VK_SUCCESS;
    return s->d->vkGetFenceStatus(s->d->h,next) == VK_SUCCESS;
}
static void fluid_show(Swap *s) {
    FluidGpu *g = s->fm;
    Dev *d = s->d;
    u32 slot = s->tail%FRAMES;
    FluidJob j = g->jobs[slot];
    FluidWindow *in = fluid_window(&s->fluid,j.time);
    if (in) {
        ++in->real;
        in->missed += j.missed;
        in->throttled += j.throttled;
    }
    bool timed = man_read(s);
    u64 refresh = timed ? s->man.refresh : 0;
    g->refresh = refresh;
    VkResult r = d->vkWaitForFences(d->h,1,&s->f[slot].fence,1,UINT64_MAX);
    if (r) {
        s->fm_stale = true;
        fprintf(stderr,"Vigil FluidMotion fence: %d\n",r);
        return;
    }
    u64 now = now_ns(), real = now;
    if (pacing(j.interval)) {
        i64 t = frame_next_time(now,(refresh ? (i64)refresh : 16666667ll)*j.interval);
        if (t > 0 && (u64)t > real) real = (u64)t;
    }
    if (j.compute) {
        bool valid = fluid_valid(s,slot,j.period);
        // M đã nhận phải trả về cả khi shader chép nguyên B.
        u64 mid = now_ns();
        bool sent = fluid_present(s,j.middle,mid,timed,valid);
        real = mid;
        FluidWindow *out = fluid_window(&s->fluid,mid);
        if (!valid) {
            if (out) ++out->rejected;
        } else if (sent) {
            u64 half = j.period/2;
            if (half < refresh) half = refresh;
            real = mid+half;
            // Không cộng dồn trễ khi GPU trả nhiều khung cùng lúc.
            if (now_ns() >= real || fluid_next_ready(s,timed ? 0 : real)) {
                if (out) ++out->late;
                real = mid+refresh;
            }
        }
    }
    bool ok = fluid_present(s,j.at,real,timed,false);
    if (ok && gui_native_picture) gui_native_picture(s->window,j.area);
    now = now_ns();
    if (now-s->fluid.epoch >= 2000000000ull) {
        FluidWindow *w = fluid_window(&s->fluid,now-2000000000ull);
        if (w && w->start > s->fluid_reported) {
            s->fluid_reported = w->start;
            fprintf(stderr,"Vigil FluidMotion /s: %u thật, %u sinh, %u đã nộp, %u có phản hồi hiển thị, GPU %.3f ms (%u mẫu), thiếu ảnh %u, shader loại %u, trễ %u, quá tải %u\n",
                w->real,w->generated,w->submitted,w->displayed,
                w->measured ? w->gpu_ns/1e6/w->measured : -1.,w->measured,
                w->missed,w->rejected,w->late,w->throttled);
        }
    }
}
