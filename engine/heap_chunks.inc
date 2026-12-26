// Chỉ gắn VkBuffer khi sắp dùng. Khi game còn giữ heap, nó vẫn có thể
// đặt một buffer nối hai khúc bất kỳ: chọn khối liền trước khi lộ VA.
// Khi ref thấp đã về 0, chỉ còn tài nguyên giữ heap, không còn phép đặt mới.
enum { BUFFER_CHUNK = 16 << 20 };
typedef struct HeapChunk { GpuMem mem; u32 first, last; } HeapChunk;
static pthread_mutex_t chunk_mu = PTHREAD_MUTEX_INITIALIZER;
static u32 chunk_count(const MemHeap *h) { return (h->need.size + BUFFER_CHUNK - 1) / BUFFER_CHUNK; }
static void chunk_span(const HeapChunk *c, u32 *lo, u32 *hi) {
    if (c[*lo].last) *lo = c[*lo].first;
    if (c[*hi-1].last) *hi = c[*hi-1].last;
}
static void chunk_mark(HeapChunk *c, u32 lo, u32 hi) {
    for (u32 i=lo; i<hi; i++) { c[i].first=lo; c[i].last=hi; }
}
static void chunk_drop(MemHeap *h) {
    if (!h->chunks) return;
    for (u32 i=0; i<chunk_count(h); i++)
        if (h->chunks[i].mem.mem) junk_add(h->o.dev,J_MEM,0,&h->chunks[i].mem);
    free(h->chunks);
}
// Giữ chunk_mu. Trước lần gắn đầu, các khúc chưa chứa dữ liệu game.
static bool chunk_place(MemHeap *h, u64 off, VkMemoryRequirements req) {
    if (h->mem.mem) return (req.memoryTypeBits >> h->mem.type) & 1;
    u32 lo=off/BUFFER_CHUNK, hi=(off+req.size-1)/BUFFER_CHUNK+1;
    HeapChunk *c=h->chunks;
    chunk_span(c,&lo,&hi);
    VkMemoryRequirements q=h->need;
    q.memoryTypeBits &= req.memoryTypeBits;
    if (!q.memoryTypeBits) return false;
    if (c[lo].last == hi && (q.memoryTypeBits >> c[lo].mem.type & 1)) {
        h->need.memoryTypeBits=q.memoryTypeBits;
        return true;
    }
    q.size=MIN((u64)hi*BUFFER_CHUNK,h->need.size)-(u64)lo*BUFFER_CHUNK;
    GpuMem fresh;
    Dev *v=h->o.dev->d;
    if (!gpu_alloc(v,&q,MEM_GPU,true,false,VK_NULL_HANDLE,VK_NULL_HANDLE,&fresh)) return false;
    for (u32 i=lo; i<hi; i++) if (c[i].mem.mem) {
        if (h->detail) atomic_fetch_sub(&h->detail->allocated,c[i].mem.size);
        gpu_free(v,&c[i].mem);
        c[i].mem=(GpuMem){0};
    }
    h->need.memoryTypeBits=q.memoryTypeBits;
    chunk_mark(c,lo,hi);
    c[lo].mem=fresh;
    if (h->detail) atomic_fetch_add(&h->detail->allocated,fresh.size);
    opt_count(OPT_MEM_CHUNK,1);
    return true;
}
static bool chunk_whole(MemHeap *h) {
    if (h->mem.mem) return true;
    if (!chunk_place(h,0,h->need)) return false;
    h->mem=h->chunks[0].mem;
    h->chunks[0].mem=(GpuMem){0};
    return true;
}
static bool chunk_bind(Res *r) {
    MemHeap *h=r->heap;
    Device *dev=h->o.dev;
    VKD;
    LOCK(chunk_mu);
    bool ok=true;
    if (!atomic_load(&r->unbound)) goto done;
    if ((u32)atomic_load(&h->o.ref) && !chunk_whole(h)) { ok=false; goto done; }
    u64 offset=r->heap_off;
    if (h->mem.mem) r->mem=h->mem;
    else {
        u32 first=h->chunks[offset/BUFFER_CHUNK].first;
        r->mem=h->chunks[first].mem;
        offset-=(u64)first*BUFFER_CHUNK;
    }
    r->mem.off+=offset;
    if (r->mem.map) r->mem.map=(u8 *)r->mem.map+offset;
    VkBindBufferMemoryInfo b=VKS(VkBindBufferMemoryInfo,BIND_BUFFER_MEMORY_INFO),
        .buffer=r->buf,.memory=r->mem.mem,.memoryOffset=r->mem.off };
    if (h->prio > 0) gpu_priority(&r->mem,h->prio);
    if (v->vkBindBufferMemory2(v->h,1,&b)) { ok=false; goto done; }
    VkBufferDeviceAddressInfo a=VKS(VkBufferDeviceAddressInfo,BUFFER_DEVICE_ADDRESS_INFO),.buffer=r->buf };
    r->va=v->vkGetBufferDeviceAddress(v->h,&a);
    va_add(r);
    atomic_store(&r->unbound,false);
done:
    UNLOCK(chunk_mu);
    if (!ok) warn("mem.khuc: không gắn được bộ nhớ cho buffer");
    return ok;
}
static Res *ready_res(void *p) {
    Res *r=as(p,K_RES);
    if (r && atomic_load_explicit(&r->unbound,memory_order_acquire) && !chunk_bind(r)) return NULL;
    return r;
}
