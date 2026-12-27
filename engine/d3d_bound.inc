// Bảng có thể giữ descriptor cũ. Chỉ tra số hiệu ảnh còn sống.
static pthread_mutex_t bound_mu = PTHREAD_MUTEX_INITIALIZER;
static Res *bound_images[4096];
static void vram_image(Res *r, bool add) {
    Res **p = &bound_images[r->serial % 4096];
    LOCK(bound_mu);
    if (add) {
        r->vram_next = *p;
        *p = r;
    } else {
        while (*p && *p != r) p = &(*p)->vram_next;
        if (*p) *p = r->vram_next;
    }
    UNLOCK(bound_mu);
}
static void vram_table(DHeap *h, u32 ix, const RootDesc *root, const RsParam *param) {
    LOCK(bound_mu);
    u64 now = now_ns();
    for (u32 k = 0; k < param->nr; k++) {
        const RsRange *range = root->r + param->r0 + k;
        if (range->type > 1) continue;
        u64 start = (u64)ix + range->off, end = MIN(start + range->n, h->d.n);
        for (u64 j = start; j < end; j++) {
            u32 id = atomic_load_explicit(&h->image_ids[j], memory_order_relaxed);
            if (!id) continue;
            for (Res *r = bound_images[id % 4096]; r; r = r->vram_next)
                if (r->serial == id) { gpu_bound(&r->mem, now); break; }
        }
    }
    UNLOCK(bound_mu);
}
