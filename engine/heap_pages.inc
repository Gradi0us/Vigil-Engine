// Heap chỉ có buffer, không cho UpdateTileMappings. Mọi alias của cùng
// khoảng heap dùng cùng trang vật lý, kể cả sau khi tài nguyên cũ bị hủy.
enum { HEAP_PAGE = 1 << 20 };
static size_t page_count(const MemHeap *h) { return (h->need.size + HEAP_PAGE - 1) / HEAP_PAGE; }
static void page_drop(MemHeap *h) {
    if (!h->pages) return;
    for (size_t i=0; i<page_count(h); i++)
        if (h->pages[i].mem) junk_add(h->o.dev, J_MEM, 0, h->pages+i);
    free(h->pages);
}
static bool page_bind(MemHeap *h, u64 off, VkBuffer buf, VkMemoryRequirements req) {
    Device *dev=h->o.dev;
    VKD;
    if (off>=h->need.size || !req.size || req.size>h->need.size-off ||
        off%req.alignment || 65536%req.alignment) return false;
    size_t first=off/HEAP_PAGE, last=(off+req.size-1)/HEAP_PAGE;
    VkSparseMemoryBind *parts=calloc(last-first+1,sizeof *parts);
    if (!parts) return false;
    drain_before(dev, req.size);
    static pthread_mutex_t mu=PTHREAD_MUTEX_INITIALIZER;
    LOCK(mu);
    bool ok=true;
    for (size_t i=first; i<=last; i++) {
        u64 base=(u64)i*HEAP_PAGE;
        GpuMem *p=h->pages+i;
        if (!p->mem) {
            VkMemoryRequirements q=h->need;
            q.size=MIN(h->need.size-base,(u64)HEAP_PAGE);
            q.memoryTypeBits &= req.memoryTypeBits;
            if (!gpu_alloc(v,&q,MEM_GPU,true,false,VK_NULL_HANDLE,VK_NULL_HANDLE,p)) {
                ok=false;
                break;
            }
            if (h->detail) atomic_fetch_add(&h->detail->allocated,p->size);
            opt_count(OPT_MEM_PAGES, 1);
        }
        if (!(req.memoryTypeBits >> p->type & 1)) { ok=false; break; }
        u64 lo=MAX(off,base), hi=MIN(off+req.size,base+HEAP_PAGE);
        parts[i-first]=(VkSparseMemoryBind){lo-off,hi-lo,p->mem,p->off+(lo-base),0};
    }
    UNLOCK(mu);
    if (ok) {
        VkSparseBufferMemoryBindInfo b={buf,(u32)(last-first+1),parts};
        VkBindSparseInfo si=VKS(VkBindSparseInfo, BIND_SPARSE_INFO), .bufferBindCount=1,.pBufferBinds=&b };
        VkFenceCreateInfo fi=VKS(VkFenceCreateInfo, FENCE_CREATE_INFO) };
        VkFence fence;
        ok=!v->vkCreateFence(v->h,&fi,NULL,&fence);
        if (ok) {
            LOCK(v->queue_mu);
            ok=!dev->bind_sparse(v->queue,1,&si,fence);
            UNLOCK(v->queue_mu);
            if (ok) {
                i64 start=now_ns();
                ok=!v->vkWaitForFences(v->h,1,&fence,VK_TRUE,UINT64_MAX);
                timing_wait(now_ns()-start);
            }
            v->vkDestroyFence(v->h,fence,NULL);
        }
    }
    free(parts);
    return ok;
}
