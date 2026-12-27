static bool disk_wave(void) { return opt_on(OPT_MEM_YIELD) && atomic_load(&ram_wave.busy); }
// 0 chỉ RAM, 1 có swap, -1 thiếu trang hoặc không biết. mincore có thể
// thấy cả swap cache nên không dùng nó để cho phép đọc lúc nghẽn.
static int disk_source(int map, u64 at, u32 len) {
    u64 entries[DISK_CHUNK / 4096], hp = host_page(), n = len / hp;
    if (map < 0 || !n || n > DISK_CHUNK / 4096 ||
        pread(map, entries, n * 8, (off_t)(at / hp * 8)) != (ssize_t)(n * 8)) return -1;
    return wave_source(entries, n);
}
static void disk_count_source(int source) {
    if (source >= 0 && atomic_load(&ram_stats))
        atomic_fetch_add(source ? &ram_wave.from_swap : &ram_wave.from_ram, 1);
}
// Một luồng ghi duy nhất. Chỉ dùng ngăn mới cho ô chưa có bản trên ổ.
// Mỗi đoạn đã đổi là một ánh xạ riêng hợp lệ, kể cả khi đoạn sau thất bại.
static int disk_stream(int map, u64 at, u8 *copy, int slot, u32 age, int source, bool rescue, u32 first) {
    enum { PART = 512 << 10 };
    u32 bucket = disk_age_bucket(age), moved = 0;
    int error = 0;
    if (source < 0 || host_page() > PART) return 0;
    madvise(copy, DISK_CHUNK, MADV_DONTNEED);
    for (u32 pos = first; pos < DISK_CHUNK; pos += PART) {
        u64 addr = at + pos;
        off_t off = (off_t)slot * DISK_CHUNK + pos;
        struct iovec to = {copy, PART}, from = {(void *)addr, PART};
        if (disk_buffered && !disk_fast) {
            for (int w = 0; w < 100 && !ram_gap(); w++) usleep(300);
            if (!ram_gap()) break;
        }
        disk_take(PART);
        if (disk_wave() && (!wave_allowed(true, source == 0, rescue) ||
            (source == 0 && disk_source(map, addr, PART) != 0))) break;
        if (syscall(SYS_process_vm_readv, getpid(), &to, 1, &from, 1, 0) != PART) break;
        if (!disk_reserve(PART)) { error = disk_busy ? -2 : -1; break; }
        disk_dirty[slot] = true;
        u64 start = disk_clock();
        ssize_t n = pwrite(disk_fd, copy, PART, off);
        disk_unlock();
        if (n != PART) { error = -1; break; }
        disk_latency(start, PART);
        atomic_fetch_add(&disk_wrote, PART);
        atomic_fetch_add(&ram_pages.writes, PART);
        if (disk_buffered && pos == first) disk_batch++;
        void *view = mmap(NULL, PART, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_NORESERVE, disk_fd, off);
        bool ok = false;
        if (view != MAP_FAILED) {
            LOCK(vm_mu);
            DiskSlot *s = &disk_slot[slot];
            Region *r = s->at == (pos ? at : 0) && (!pos || s->extent == pos) ? disk_fit(at) : NULL;
            if (r) {
                atomic_store(&split_lo, addr);
                atomic_store(&split_hi, addr + PART);
                atomic_fetch_add(&split_turn, 1);
                // Nếu nhân đã đẩy lại trang nguồn thì bỏ, không kéo lần hai để so.
                if (!mprotect((void *)addr, PART, PROT_READ) && disk_source(map, addr, PART) == 0 &&
                    !memcmp((void *)addr, copy, PART) &&
                    mremap(view, PART, PART, MREMAP_FIXED | MREMAP_MAYMOVE, (void *)addr) != MAP_FAILED) {
                    span_forget(addr, addr + PART);
                    if (!pos) {
                        disk_attach(slot, r->base);
                        *s = (DiskSlot){at, disk_sec(), 30, 0, bucket, 0};
                        if (disk_top <= (u32)slot) disk_top = (u32)slot + 1;
                        atomic_fetch_add(&ram_pages.used, DISK_CHUNK);
                        ram_note(LOG_ODIA, DISK_CHUNK);
                        if (opt_on(OPT_MEM_REWRITE)) atomic_fetch_add(&ram_pages.fresh, 1);
                    }
                    s->unread += PART;
                    s->extent = pos + PART;
                    *disk_lifetime(at) = (DiskLife){.at = at, .since = s->since, .backing = (u32)slot + 1};
                    r->filed = true;
                    ok = true;
                }
                region_apply(r, (addr - r->base) / PG, PART / PG);
                atomic_store(&split_hi, 0);
                atomic_store(&split_lo, 0);
            }
            UNLOCK(vm_mu);
            if (!ok) munmap(view, PART);
        }
        if (!ok) { atomic_fetch_add(&ram_pages.waste[bucket], PART); break; }
        moved += PART;
        if (atomic_load(&ram_stats)) atomic_fetch_add(&ram_wave.moved, PART);
        if (disk_wave() && !disk_fast) {
            madvise(copy, PART, MADV_DONTNEED);
            usleep(500);
        }
    }
    madvise(copy, PART, MADV_DONTNEED);
    if (moved) {
        opt_count(OPT_MEM_DISK, moved);
        disk_count_source(source);
    }
    return error ? error : moved != 0;
}
