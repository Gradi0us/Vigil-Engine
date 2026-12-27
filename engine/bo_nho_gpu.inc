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
