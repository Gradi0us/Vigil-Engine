// Đếm mỗi vùng nhớ một lần kể cả khi nhiều ảnh dùng chung.
static void vram_tick(Dev *d) {
    static _Atomic u64 next;
    u64 now = now_ns(), prev = atomic_load(&next), budget, usage;
    if (now < prev || !atomic_compare_exchange_strong(&next, &prev, now + 500000000ull)) return;
    bool measured = dvk_memory_budget(d, &budget, &usage);
    bool high = vram_pressure(atomic_load(&vram_high), measured ? budget : 0, usage, ram_guard(0) > 0);
    atomic_store(&vram_high, high);
    if (opt_on(OPT_MEM_VRAM_LOG)) {
        u64 empty = 0;
        pthread_mutex_lock(&mem_mu);
        VramTotals t = vram_total(vram_live, now_ns());
        for (u32 i = 0; i < d->mem.memoryTypeCount; i++)
            for (int j = 0; j < 3; j++)
                for (Block *b = pools[i][j].blocks; b; b = b->next)
                    if (!b->used) empty += b->size;
        pthread_mutex_unlock(&mem_mu);
        const double mb = 1048576.;
        fprintf(stderr, "[vram MiB] texture=%.2f dich=%.2f buffer=%.2f staging=%.2f hon_hop=%.2f rong=%.2f lenh5s=%.2f bang5s=%.2f tra_ngay=%.2f budget=%.2f usage=%.2f ext=%d ap_luc=%d\n",
            t.bytes[VR_TEXTURE]/mb, t.bytes[VR_TARGET]/mb, t.bytes[VR_BUFFER]/mb, t.bytes[VR_STAGE]/mb, t.bytes[VR_MIXED]/mb,
            empty/mb, t.recent/mb, t.bound/mb, empty/mb, budget/mb, usage/mb, measured, high);
        opt_count(OPT_MEM_VRAM_LOG, 1);
    }
    if (high && opt_on(OPT_MEM_VK_BUDGET)) {
        u64 freed = mem_trim(d, now);
        if (freed) opt_count(OPT_MEM_VK_BUDGET, freed);
    }
    if (opt_on(OPT_MEM_BC_BACK) && !d->bc) bc_pressure(high);
}

// Chỉ tách khối trống dưới khoá. Luồng nền trả driver ngoài khoá.
static _Atomic bool trim_running;
static void *vram_release(void *arg) {
    Dev *d = arg;
    u64 now = now_ns();
    Chunk *list = NULL;
    pthread_mutex_lock(&mem_mu);
    for (u32 i = 0; i < d->mem.memoryTypeCount; i++) for (int j = 0; j < 3; j++) {
        Pool *p = &pools[i][j];
        for (int bin = 39; bin >= 0 && p->empties; bin--) {
            for (Chunk *k = p->bin[bin]; k; k = k->bnext) {
                Block *b = k->block;
                if (k->prev || k->next || b->used || b->idle > now || now - b->idle < 100000000ull) continue;
                bin_out(p, k);
                p->empties--;
                block_unlink(b);
                k->bnext = list;
                list = k;
                break;
            }
        }
    }
    if (list && opt_on(OPT_MEM_DYNAMIC)) ram_sample(Z_VK, ms.held, ms.used);
    pthread_mutex_unlock(&mem_mu);
    Chunk *k = list;
    while (k) {
        Chunk *next = k->bnext;
        Block *b = k->block;
        d->vkFreeMemory(d->h, b->mem, NULL);
        if (b->host) munmap(b->host, (b->size + host_align - 1) & ~(host_align - 1));
        opt_count(OPT_VRAM_RUSH, b->size);
        free(b);
        free(k);
        k = next;
    }
    atomic_store(&trim_running, false);
    return NULL;
}
static void vram_pretrim(Dev *d) {
    static VramRate rate;
    static _Atomic u64 next;
    u64 now = now_ns();
    if (now < atomic_load(&next) || atomic_load(&trim_running) || pthread_mutex_trylock(&mem_mu)) return;
    if (now < atomic_load(&next)) { pthread_mutex_unlock(&mem_mu); return; }
    atomic_store(&next, now + 250000000ull);
    bool launch = false;
    if (vram_rising(&rate, now, ms.used) && !atomic_load(&trim_running)) {
        for (u32 i = 0; i < d->mem.memoryTypeCount; i++)
            for (int j = 0; j < 3; j++) if (pools[i][j].empties) launch = true;
    }
    if (launch) atomic_store(&trim_running, true);
    pthread_mutex_unlock(&mem_mu);
    if (launch) {
        pthread_t thread;
        if (!pthread_create(&thread, NULL, vram_release, d)) pthread_detach(thread);
        else atomic_store(&trim_running, false);
    }
}
