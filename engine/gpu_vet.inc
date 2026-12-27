// Một hàng đồ họa, dùng chung suốt đời thiết bị. Chỉ ghi ngoài vùng vẽ.
typedef struct { u64 pass, draw, shader, api; } Vet;
static struct {
    Dev *d;
    VkBuffer buf;
    GpuMem mem;
    _Atomic u64 seq;
    _Atomic bool logged;
    PFN_vkQueueSubmit2 submit;
    PFN_vkWaitForFences fences;
    PFN_vkWaitSemaphores wait;
    PFN_vkGetSemaphoreCounterValue poll;
    PFN_vkQueueWaitIdle idle;
#ifdef VK_EXT_device_fault
    PFN_vkGetDeviceFaultInfoEXT fault;
#endif
} vet;

static VkResult vet_check(VkResult r, const char *where) {
    if (r != VK_ERROR_DEVICE_LOST || !vet.d || atomic_exchange(&vet.logged, true)) return r;
    Vet m = {0};
    if (vet.buf) m = *(volatile Vet *)vet.mem.map;
    fprintf(stderr, "gpu.vet VK_ERROR_DEVICE_LOST %s pass=%llu draw=%llu shader=%016llx api=%llu%s\n",
            where, (unsigned long long)m.pass, (unsigned long long)m.draw,
            (unsigned long long)m.shader, (unsigned long long)m.api, m.pass ? "" : " không có mốc dang dở");
#ifdef VK_EXT_device_fault
    if (vet.fault) {
        VkDeviceFaultCountsEXT n = { .sType = VK_STRUCTURE_TYPE_DEVICE_FAULT_COUNTS_EXT };
        if (vet.fault(vet.d->h, &n, NULL) == VK_SUCCESS) {
            VkDeviceFaultAddressInfoEXT addr[4];
            VkDeviceFaultVendorInfoEXT vendor[2];
            VkDeviceFaultInfoEXT info = { .sType = VK_STRUCTURE_TYPE_DEVICE_FAULT_INFO_EXT,
                .pAddressInfos = addr, .pVendorInfos = vendor };
            if (n.addressInfoCount > LEN(addr)) n.addressInfoCount = LEN(addr);
            if (n.vendorInfoCount > LEN(vendor)) n.vendorInfoCount = LEN(vendor);
            n.vendorBinarySize = 0;
            if (vet.fault(vet.d->h, &n, &info) >= 0)
                fprintf(stderr, "VK_EXT_device_fault %.180s address=%llx vendor=%llx\n", info.description,
                    n.addressInfoCount ? (unsigned long long)addr[0].reportedAddress : 0ull,
                    n.vendorInfoCount ? (unsigned long long)vendor[0].vendorFaultCode : 0ull);
        }
    }
#endif
    return r;
}
#ifdef VET_TEST
void vet_force(void) {
#ifdef VK_EXT_device_fault
    vet.fault = NULL; // Thiết bị thử vẫn hoạt động.
#endif
    vet_check(VK_ERROR_DEVICE_LOST, "test");
}
#endif
static VKAPI_ATTR VkResult VKAPI_CALL vet_submit(VkQueue q, u32 n, const VkSubmitInfo2 *i, VkFence f) {
    if (fl_on()) fl_add(CPU_FRAMELOG_SUBMIT, 1);
    return vet_check(vet.submit(q, n, i, f), "submit");
}
static VKAPI_ATTR VkResult VKAPI_CALL vet_fences(VkDevice d, u32 n, const VkFence *f, VkBool32 all, uint64_t t) {
    if (fl_on()) fl_add(CPU_FRAMELOG_WAIT, 1);
    return vet_check(vet.fences(d, n, f, all, t), "fence");
}
static VKAPI_ATTR VkResult VKAPI_CALL vet_wait(VkDevice d, const VkSemaphoreWaitInfo *i, uint64_t t) {
    if (fl_on()) fl_add(CPU_FRAMELOG_WAIT, 1);
    return vet_check(vet.wait(d, i, t), "wait");
}
static VKAPI_ATTR VkResult VKAPI_CALL vet_poll(VkDevice d, VkSemaphore s, uint64_t *p) {
    return vet_check(vet.poll(d, s, p), "poll");
}
static VKAPI_ATTR VkResult VKAPI_CALL vet_idle(VkQueue q) {
    if (fl_on()) fl_add(CPU_FRAMELOG_WAIT, 1);
    return vet_check(vet.idle(q), "idle");
}
static void vet_install(Dev *d) {
    if (opt_on(OPT_GPU_VET)) vet.d = d;
    vet.submit = d->vkQueueSubmit2; d->vkQueueSubmit2 = vet_submit;
    vet.fences = d->vkWaitForFences; d->vkWaitForFences = vet_fences;
    vet.wait = d->vkWaitSemaphores; d->vkWaitSemaphores = vet_wait;
    vet.idle = d->vkQueueWaitIdle; d->vkQueueWaitIdle = vet_idle;
    if (!vet.d) return;
    vet.poll = d->vkGetSemaphoreCounterValue; d->vkGetSemaphoreCounterValue = vet_poll;
#ifdef VK_EXT_device_fault
    if (dev_ext(d, "VK_EXT_device_fault"))
        vet.fault = (PFN_vkGetDeviceFaultInfoEXT)d->vkGetDeviceProcAddr(d->h, "vkGetDeviceFaultInfoEXT");
#endif
    VkBufferCreateInfo b = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = sizeof(Vet),
                             .usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT };
    VkBuffer buf;
    if (d->vkCreateBuffer(d->h, &b, NULL, &buf)) return;
    VkBufferMemoryRequirementsInfo2 i = { .sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_REQUIREMENTS_INFO_2, .buffer = buf };
    VkMemoryRequirements2 q = { .sType = VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2 };
    d->vkGetBufferMemoryRequirements2(d->h, &i, &q);
    if (gpu_alloc(d, &q.memoryRequirements, MEM_LIVE, true, true, VK_NULL_HANDLE, buf, &vet.mem)) {
        VkBindBufferMemoryInfo w = { .sType = VK_STRUCTURE_TYPE_BIND_BUFFER_MEMORY_INFO, .buffer = buf,
                                     .memory = vet.mem.mem, .memoryOffset = vet.mem.off };
        if (vet.mem.map && vet.mem.coherent && !d->vkBindBufferMemory2(d->h, 1, &w)) {
            memset(vet.mem.map, 0, sizeof(Vet));
            vet.buf = buf;
            return;
        }
        gpu_free(d, &vet.mem);
    }
    d->vkDestroyBuffer(d->h, buf, NULL);
}
void gpu_mark(Dev *d, VkCommandBuffer cb, u32 api, u64 draw, u64 shader) {
    if (!vet.buf) return;
    // Không để lệnh vẽ vượt qua mốc, hoặc mốc sau đè trước khi vẽ xong.
    VkMemoryBarrier2 b = { .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2,
        .srcStageMask = VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT | VK_PIPELINE_STAGE_2_COPY_BIT,
        .dstStageMask = VK_PIPELINE_STAGE_2_COPY_BIT };
    VkDependencyInfo dep = { .sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO, .memoryBarrierCount = 1, .pMemoryBarriers = &b };
    d->vkCmdPipelineBarrier2(cb, &dep);
    Vet m = { api ? atomic_fetch_add(&vet.seq, 1) + 1 : 0, draw, shader, api };
    d->vkCmdUpdateBuffer(cb, vet.buf, 0, sizeof m, &m);
    b.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
    b.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
    b.dstStageMask = VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT | VK_PIPELINE_STAGE_2_HOST_BIT;
    b.dstAccessMask = VK_ACCESS_2_HOST_READ_BIT;
    d->vkCmdPipelineBarrier2(cb, &dep);
    if (api) opt_count(OPT_GPU_VET, 0);
}
