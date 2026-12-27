// Lệnh có thể được ghi lại và nộp nhiều lần. Giữ buffer tới khi huỷ ảnh.
static VkBuffer mip_buffer(Soft *s, u32 m) {
    if (!s->parts) return s->raw;
    if (m >= s->mips) return VK_NULL_HANDLE;
    static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
    pthread_mutex_lock(&mu);
    MipRaw *p = s->parts + m;
    if (!p->h) {
        u64 n = stream_stride(s->at, s->one, s->mips, m) * s->layers;
        // Nếu hết vùng device-local, vẫn có thể ghi buffer host-visible bằng GPU.
        if (buf_new(n, raw_use, &p->h, &p->mem) ||
            buf_alloc(MEM_UPLOAD, n, raw_use, &p->h, &p->mem)) {
            if (opt_on(OPT_VRAM_SPLIT)) gpu_group(&p->mem, VR_RAW);
            atomic_fetch_add(&st_raw, n);
            atomic_fetch_add(&st_kind[s->kind][2], (i64)n);
            ram_note(LOG_BC, (i64)n);
        }
    }
    VkBuffer h = p->h;
    pthread_mutex_unlock(&mu);
    return h;
}

static void mip_drop(Soft *s) {
    u64 used = 0;
    for (u32 m = 0; m < s->mips; m++) {
        MipRaw *p = s->parts + m;
        if (!p->h) continue;
        used += stream_stride(s->at, s->one, s->mips, m) * s->layers;
        dv->vkDestroyBuffer(dv->h, p->h, NULL);
        gpu_free(dv, &p->mem);
    }
    atomic_fetch_sub(&st_raw, used);
    atomic_fetch_sub(&st_kind[s->kind][2], (i64)used);
    ram_note(LOG_BC, -(i64)used);
    opt_count(OPT_MEM_BC_MIP, s->one * s->layers - used);
    free(s->parts);
}
