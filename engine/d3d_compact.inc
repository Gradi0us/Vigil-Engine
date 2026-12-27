// Chỉ trước lần bind đầu. Giữ gốc 16 MiB cho chunk_bind, cắt đuôi chưa đặt.
static bool compact_place(MemHeap *h, u64 off, VkMemoryRequirements req) {
    if (h->mem.mem) return (req.memoryTypeBits >> h->mem.type) & 1;
    HeapChunk *c = h->chunks;
    u32 lo = off / BUFFER_CHUNK, hi = (off + req.size - 1) / BUFFER_CHUNK + 1;
    chunk_span(c, &lo, &hi);
    VkMemoryRequirements q = h->need;
    q.memoryTypeBits &= req.memoryTypeBits;
    if (!q.memoryTypeBits) return false;
    u64 base = (u64)lo * BUFFER_CHUNK, limit = MIN((u64)hi * BUFFER_CHUNK, h->need.size);
    u64 end = off + req.size;
    for (u32 i = lo; i < hi; i++) if (c[i].mem.mem)
        end = MAX(end, (u64)i * BUFFER_CHUNK + c[i].mem.size);
    // chunk_whole nhận lại cả khoảng khi chỉ còn một nhóm phủ toàn heap.
    if (h->fine && (base || limit != h->need.size))
        q.size = MIN(limit - base, (end - base + 65535) & ~65535ull);
    else q.size = vram_span_size(base, end, limit, h->need.size);
    if (c[lo].last != hi || c[lo].mem.size < q.size || !(q.memoryTypeBits >> c[lo].mem.type & 1)) {
        GpuMem fresh;
        Dev *v = h->o.dev->d;
        if (!gpu_alloc(v, &q, MEM_GPU, true, false, VK_NULL_HANDLE, VK_NULL_HANDLE, &fresh)) return false;
        for (u32 i = lo; i < hi; i++) if (c[i].mem.mem) {
            if (h->detail) atomic_fetch_sub(&h->detail->allocated, c[i].mem.size);
            gpu_free(v, &c[i].mem);
        }
        chunk_mark(c, lo, hi);
        c[lo].mem = fresh;
        if (h->detail) atomic_fetch_add(&h->detail->allocated, fresh.size);
    }
    h->need.memoryTypeBits = q.memoryTypeBits;
    return true;
}
static void compact_report(MemHeap *h) {
    if (!h->compact && !h->fine) return;
    u64 bytes = h->mem.size;
    if (h->pages) for (size_t i = 0; i < page_count(h); i++) bytes += h->pages[i].size;
    if (h->chunks) for (u32 i = 0; i < chunk_count(h); i++) bytes += h->chunks[i].mem.size;
    opt_count(h->fine ? OPT_VRAM_FINE : OPT_VRAM_HEAP, bytes < h->need.size ? h->need.size - bytes : 0);
}
