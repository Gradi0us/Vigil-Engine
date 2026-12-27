// Chỉ vg-odia. Tệp không bị ghi lại trong lúc đo, dù vùng game có thể đã trả.
static bool disk_uncached(u32 slot, u32 len) {
    unsigned char pages[DISK_CHUNK / 4096];
    void *v = disk_buffered ? disk_view + (u64)slot * DISK_CHUNK :
        mmap(NULL, len, PROT_NONE, MAP_SHARED, disk_fd, (off_t)slot * DISK_CHUNK);
    if (v == MAP_FAILED) return false;
    int rc = mincore(v, len, pages);
    if (!disk_buffered) munmap(v, len);
    if (rc) return false;
    for (u32 j = 0; j < len / host_page(); j++) if (pages[j] & 1) return false;
    return true;
}
static void disk_probe(u8 *copy, u32 top, u64 now) {
    static u64 last;
    static u32 cursor, attempts;
    if (!top || attempts >= 120 || now - last < 2000000000ull) return;
    last = now;
    u32 hp = host_page();
    for (u32 k = 0; k < 8 && k < top; k++) {
        u32 i = cursor++ % top;
        LOCK(vm_mu);
        DiskSlot s = disk_slot[i];
        UNLOCK(vm_mu);
        if (!s.at || !disk_origin[i] || s.extent < hp || !disk_uncached(i, hp)) continue;
        attempts++;
        memset(copy, 0, hp);
        u64 start = disk_clock();
        ssize_t n = pread(disk_fd, copy, hp, (off_t)i * DISK_CHUNK);
        u64 ns = disk_clock() - start;
        // Loại trang toàn 0 vì có thể là lỗ trong tệp thưa.
        if (n != (ssize_t)hp || (!copy[0] && !memcmp(copy, copy + 1, hp - 1))) break;
        atomic_fetch_add(&ram_pages.probe[ram_latency_bin(ns)], 1);
        return;
    }
    atomic_fetch_add(&ram_pages.probe_skip, 1);
}
// Nhánh trực tiếp không có vòng disk_cache. Chỉ kiểm phần đã gắn tệp.
static void disk_scan_direct(int map, u32 top) {
    static u32 cursor;
    u64 q[DISK_CHUNK / 4096], hp = host_page();
    for (u32 k = 0; k < top && k < 256; k++) {
        u32 i = cursor++ % top;
        LOCK(vm_mu);
        DiskSlot s = disk_slot[i];
        UNLOCK(vm_mu);
        if (!s.at || !disk_origin[i]) continue;
        u32 count = s.extent / hp;
        if (pread(map, q, count * 8, (off_t)(s.at / hp * 8)) != (ssize_t)(count * 8)) continue;
        for (u32 j = 0; j < count; j++) if ((q[j] >> 61 & 5) == 5) {
            LOCK(vm_mu);
            if (disk_slot[i].at == s.at) disk_touch(&disk_slot[i], disk_sec());
            UNLOCK(vm_mu);
            break;
        }
    }
}
static bool disk_main_fault(u64 now) {
    static int fd = -2;
    static u64 last, previous;
    if (fd == -2) {
        char path[80];
        snprintf(path, sizeof path, "/proc/self/task/%d/stat", getpid());
        fd = open(path, O_RDONLY | O_CLOEXEC);
    }
    char buf[1024];
    ssize_t n = fd < 0 ? -1 : pread(fd, buf, sizeof buf - 1, 0);
    if (n <= 0) { last = 0; return false; }
    buf[n] = 0;
    u64 faults = wave_majflt(buf, UINT64_MAX);
    bool ok = ram_main_window(last, now, previous, faults, disk_triggers);
    previous = faults;
    last = now;
    return ok;
}
static void disk_cluster(u64 at, u64 now, u32 top) {
    LOCK(vm_mu);
    Region *r = disk_fit(at);
    u32 slot = top;
    if (r) {
        for (u32 i = 0; i < top; i++) {
            DiskSlot *s = &disk_slot[i];
            if (s->at != at + DISK_CHUNK && s->at + DISK_CHUNK != at) continue;
            if (!s->at || !disk_origin[i] || s->extent != DISK_CHUNK || disk_fit(s->at) != r) continue;
            slot = i;
            if (s->at > at) break;
        }
    }
    u64 target = slot < top ? disk_slot[slot].at : 0;
    UNLOCK(vm_mu);
    if (!target || !disk_uncached(slot, DISK_CHUNK)) return;
    if (!posix_fadvise(disk_fd, (off_t)slot * DISK_CHUNK, DISK_CHUNK, POSIX_FADV_WILLNEED)) {
        disk_ahead.target = target;
        disk_ahead.sent = now;
        atomic_fetch_add(&ram_pages.ahead_sent, 1);
    }
}
static void disk_monitor(int map, u8 *copy, const RamInfo *m, u64 cached, u64 limit) {
    static u64 last;
    bool probe = opt_on(OPT_RAM_PROBE), cluster = opt_on(OPT_RAM_CLUSTER);
    u64 now = disk_clock();
    if (now - last < 200000000) return;
    last = now;
    LOCK(vm_mu);
    u32 top = disk_top;
    UNLOCK(vm_mu);
    bool safe = !ram_pressure() && m->avail > m->total / 8 && !disk_wave() && ram_gap();
    if (!disk_buffered && map >= 0 && m->avail > m->total / 8 && ram_pressure() < 2) disk_scan_direct(map, top);
    if (cluster) {
        if (ram_feedback(&disk_ahead, 0, disk_clock()) < 0) atomic_fetch_add(&ram_pages.ahead_miss, 1);
        if (disk_main_fault(now) && safe &&
            ram_can_read(&disk_ahead, now, cached, limit))
            disk_cluster(disk_trigger, now, top);
        disk_triggers = 0;
    }
    if (probe && safe && !disk_ahead.target) disk_probe(copy, top, now);
}
