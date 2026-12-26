// Chỉ luồng vg-odia đụng sổ này. Không cầm vm_mu khi chờ đĩa.
typedef struct {
    u64 at, last;
    u32 cached, present, ahead;
    u64 resident[8], touched[8]; // tối đa 512 trang máy trong một ô
} DiskTrack;
static DiskTrack disk_track[DISK_SLOTS];
static u32 disk_seen, disk_epoch, disk_good, disk_bad;
static u64 disk_last_at;

static void disk_flush(void) {
    if (disk_batch && !fdatasync(disk_fd)) disk_batch = 0;
}
static u32 disk_resident(u32 slot, u64 bits[8]) {
    unsigned char pages[DISK_CHUNK / 4096];
    u32 n = 0, hp = (u32)host_page();
    memset(bits, 0, 8 * sizeof *bits);
    if (mincore(disk_view + (u64)slot * DISK_CHUNK, DISK_CHUNK, pages)) return DISK_CHUNK;
    for (u32 i = 0; i < DISK_CHUNK / hp; i++) if (pages[i] & 1) {
        n++;
        bits[i / 64] |= 1ull << (i % 64);
    }
    return n * hp;
}
static void disk_discard(u32 slot) {
    posix_fadvise(disk_fd, (off_t)slot * DISK_CHUNK, DISK_CHUNK, POSIX_FADV_DONTNEED);
}
// Đo lần ánh xạ lại qua pagemap. Không dùng DONTNEED trên địa chỉ game vì có trang đã tách bản.
static void disk_cache(int map, u64 limit) {
    u64 cached = 0, mapped = 0, next = 0, hp = host_page(), entries[DISK_CHUNK / 4096];
    disk_epoch++;
    LOCK(vm_mu);
    if (disk_seen < disk_top) disk_seen = disk_top;
    UNLOCK(vm_mu);
    for (u32 i = 0; i < disk_seen; i++) {
        DiskTrack *d = disk_track + i;
        LOCK(vm_mu); u64 at = disk_slot[i].at; UNLOCK(vm_mu);
        if (!at) {
            if (d->at) { disk_discard(i); *d = (DiskTrack){0}; }
            continue;
        }
        u64 resident[8], touched[8] = {0};
        u32 bytes = disk_resident(i, resident), present = 0;
        if (d->at != at) {
            *d = (DiskTrack){ .at = at, .last = disk_epoch };
            memcpy(d->resident, resident, sizeof resident);
        }
        if (map >= 0 && pread(map, entries, DISK_CHUNK / hp * 8, (off_t)(at / hp * 8)) == (ssize_t)(DISK_CHUNK / hp * 8)) {
            for (u32 j = 0; j < DISK_CHUNK / hp; j++) if ((entries[j] >> 61 & 5) == 5) {
                present += hp;
                touched[j / 64] |= 1ull << (j % 64);
            }
        }
        u32 hit = 0, miss = 0, loaded = 0;
        for (u32 j = 0; j < 8; j++) {
            u64 fresh = touched[j] & ~d->touched[j];
            hit += __builtin_popcountll(fresh & d->resident[j]);
            miss += __builtin_popcountll(fresh & ~d->resident[j]);
            loaded += __builtin_popcountll(resident[j] & ~d->resident[j]);
        }
        memcpy(d->resident, resident, sizeof resident);
        memcpy(d->touched, touched, sizeof touched);
        if (hit || miss) {
            d->last = disk_epoch;
            atomic_fetch_add(&ram_pages.hits, hit);
            atomic_fetch_add(&ram_pages.misses, miss);
            if (d->ahead) { disk_good++; d->ahead = 0; }
            if (at == disk_last_at + DISK_CHUNK) next = at + DISK_CHUNK;
            else if (at + DISK_CHUNK == disk_last_at) next = at - DISK_CHUNK;
            disk_last_at = at;
        }
        if (loaded) atomic_fetch_add(&ram_pages.reads, loaded * hp);
        if (d->ahead && disk_epoch - d->ahead > 8) { disk_bad++; d->ahead = 0; }
        d->present = present;
        d->cached = bytes;
        cached += bytes;
        mapped += present;
    }
    if (cached > limit) {
        disk_flush();
        // Ưu tiên ô chưa chạm, sau đó mới xin nhân thu hồi trang đang ánh xạ.
        for (int pass = 0; pass < 2 && cached > limit; pass++)
            for (u32 i = 0; i < disk_seen && cached > limit; i++) {
                DiskTrack *d = disk_track + i;
                if (!d->cached || (!pass && (d->present || d->last == disk_epoch))) continue;
                if (d->present) {
                    LOCK(vm_mu);
                    if (disk_slot[i].at == d->at && disk_fit(d->at)) madvise((void *)d->at, DISK_CHUNK, 21); // MADV_PAGEOUT
                    UNLOCK(vm_mu);
                }
                disk_discard(i);
                cached -= d->cached;
                d->cached = disk_resident(i, d->resident);
                cached += d->cached;
            }
    }
    if (next && cached + DISK_CHUNK <= limit && (disk_bad < 6 || disk_good * 3 >= disk_bad))
        for (u32 i = 0; i < disk_seen; i++) {
            DiskTrack *d = disk_track + i;
            if (d->at == next && !d->cached && !d->ahead) {
                if (!posix_fadvise(disk_fd, (off_t)i * DISK_CHUNK, DISK_CHUNK, POSIX_FADV_WILLNEED)) d->ahead = disk_epoch;
                break;
            }
        }
    atomic_store(&ram_pages.cached, cached);
    atomic_store(&ram_pages.mapped, mapped < cached ? mapped : cached);
}

typedef struct { u64 at; u32 age, swapped, probe, count; } DiskCandidate;
static int disk_order(const void *x, const void *y) {
    const DiskCandidate *a = x, *b = y;
    if (a->swapped != b->swapped) return a->swapped > b->swapped ? -1 : 1;
    if (a->age != b->age) return a->age > b->age ? -1 : 1;
    return (a->at > b->at) - (a->at < b->at);
}
// Thử một trang như mem.nguoi. Khi không có swap, dùng tuổi của tập trang cư trú ổn định.
static u32 disk_rank(int map, DiskCandidate *pick, bool swap, bool over) {
    static DiskCandidate history[65536];
    u32 n = 0, hp = (u32)host_page(), per = DISK_CHUNK / hp;
    unsigned char pages[DISK_CHUNK / 4096];
    u64 q[DISK_CHUNK / 4096];
    for (u64 at = 0x10000; (at = disk_next(at)) && n < DISK_SLOTS; at += DISK_CHUNK) {
        if (map < 0) {
            // Máy chặn pagemap: chỉ xét ô chưa ánh xạ tệp, không thăm dò swap.
            LOCK(vm_mu);
            bool backed = false;
            for (u32 j = 0; j < disk_top; j++) if (disk_slot[j].at == at) { backed = true; break; }
            UNLOCK(vm_mu);
            if (backed || mincore((void *)at, DISK_CHUNK, pages)) continue;
            for (u32 j = 0; j < per; j++) q[j] = (u64)(pages[j] & 1) << 63;
        } else if (pread(map, q, per * 8, (off_t)(at / hp * 8)) != (ssize_t)(per * 8)) continue;
        u32 anon = 0, out = 0, probe = 0;
        for (u32 j = 0; j < per; j++) {
            if ((q[j] >> 61 & 5) == 4) { anon++; probe = j; }
            out += q[j] >> 62 & 1;
        }
        if (!anon && !out) continue;
        if (!over && !disk_try && out < per * 3 / 4) continue;
        LOCK(vm_mu); bool fit = disk_fit(at) != NULL; UNLOCK(vm_mu);
        if (!fit) continue;
        DiskCandidate *d = &history[(at / DISK_CHUNK) % 65536];
        if (d->at != at || d->count != anon + out || (d->probe && q[d->probe-1] >> 63))
            *d = (DiskCandidate){ .at = at, .count = anon + out };
        d->swapped = out;
        d->age++;
        if (disk_try || out >= per * 3 / 4 || d->age >= 3) pick[n++] = *d;
        else if (map >= 0 && swap && anon && !d->probe && ram_gap()) {
            if (!madvise((void *)(at + probe * hp), hp, 21)) {
                u64 entry;
                if (pread(map, &entry, 8, (off_t)((at / hp + probe) * 8)) == 8 && (entry >> 62 & 1)) d->probe = probe + 1;
            }
        }
    }
    qsort(pick, n, sizeof *pick, disk_order);
    return n;
}
static void *disk_manage(int map, u8 *copy) {
    DiskCandidate *pick = calloc(DISK_SLOTS, sizeof *pick);
    if (!pick) return NULL;
    bool pushing = false;
    u64 misses = 0, moved = 0;
    u32 pause = 0;
    for (;;) {
        RamInfo s; ram_info(&s);
        int pressure = ram_pressure();
        disk_cache(map, ram_cache_size(&s, pressure));
        u64 cap = ram_limit(), gpu = ram_gpu(), cpu = ram_cpu(&s);
        u64 retained = atomic_load(&ram_pages.cached);
        u64 floor = cap / 4 < 256ull << 20 ? cap / 4 : 256ull << 20;
        u64 allowed = cap > gpu + floor ? cap - gpu : floor;
        if (cap && cpu + retained > allowed) pushing = true;
        if (cpu + retained <= allowed * 95 / 100 || cpu <= floor) pushing = false;
        // Chỉ lùi khi chính RAM ảo bị nạp lại nhiều so với số vừa đẩy ra. Lỗi trang lấy từ zram không tính: máy thiếu RAM thì lúc nào cũng có,
        // tính cả chúng là luồng này nghỉ mãi. Máy sắp hết RAM thì không lùi, vì bị đóng còn tệ hơn chậm.
        u64 miss = atomic_load(&ram_pages.misses), again = (miss - misses) * host_page();
        misses = miss;
        if ((pressure < 2 || s.avail > s.total / 8) && moved && again > (8ull << 20) && again > moved / 2 && disk_sec() + 1 > pause) {
            pause = disk_sec() + 1;
            atomic_fetch_add(&ram_pages.backs, 1);
        }
        moved = 0;
        bool low = s.avail < s.total / 2 && s.swap > 256ull << 20;
        if (opt_on(OPT_MEM_DISK) && (disk_try || pushing || low) && disk_sec() >= pause) {
            u32 n = disk_rank(map, pick, s.swap_free > 64ull << 20, pushing);
            u64 sent = 0;
            for (u32 i = 0; i < n && sent < 32ull << 20; i++) {
                for (int wait = 0; wait < 100 && !ram_gap(); wait++) usleep(300);
                if (!ram_gap()) break;
                int k = disk_move(pick[i].at, copy);
                if (k < 0) { pause = disk_sec() + 5; break; }
                if (k) sent += DISK_CHUNK;
                if (pushing && (sent + allowed * 95 / 100 >= cpu + retained || sent + floor >= cpu)) break;
            }
            moved = sent;
            if (sent && pushing) opt_count(OPT_MEM_LIMIT, sent);
            if (disk_batch >= 16 || (disk_batch && !sent)) disk_flush();
            if (sent) {
                ram_info(&s);
                disk_cache(map, ram_cache_size(&s, pressure));
            }
        } else disk_flush();
        usleep(disk_try ? 20000 : pushing ? 150000 : 500000);
    }
}
