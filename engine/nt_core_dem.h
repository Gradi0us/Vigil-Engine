// Chỉ luồng vg-odia đụng sổ này. Không cầm vm_mu khi chờ đĩa.
typedef struct {
    DiskReads reads;
    u64 at, last;
    u32 cached, present, ahead;
    bool hot;
    u64 resident[8], touched[8]; // tối đa 512 trang máy trong một ô
} DiskTrack;
static DiskTrack disk_track[DISK_SLOTS];
static u32 disk_seen, disk_epoch, disk_good, disk_bad;
static u64 disk_last_at;

static void disk_flush(void) {
    if (disk_batch) {
        u64 start = disk_clock();
        if (!fdatasync(disk_fd)) {
            disk_latency(start,(u64)disk_batch*DISK_CHUNK);
            disk_batch = 0;
        }
    }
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
static struct { u64 at; u32 since; } disk_hot[4096];
static bool disk_held(u64 at, u32 now) {
    for (size_t i = 0; i < 4096 && disk_hot[i].at; i++)
        if (disk_hot[i].at == at && now - disk_hot[i].since < 30) return true;
    return false;
}
// Chuẩn bị bản riêng ngoài khóa, so lại sau khi chặn ghi như disk_move.
static bool disk_restore(u32 slot, u64 at, u32 now) {
    static u32 hand;
    if (disk_wave() || !ram_gap()) return false;
    void *p = mmap(NULL, DISK_CHUNK, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (p == MAP_FAILED) return false;
    bool ok = false;
    struct iovec to = {p, DISK_CHUNK}, from = {(void *)at, DISK_CHUNK};
    if (syscall(SYS_process_vm_readv, getpid(), &to, 1, &from, 1, 0) == DISK_CHUNK) {
        LOCK(vm_mu);
        Region *r = disk_slot[slot].at == at && ram_gap() ? disk_fit(at) : NULL;
        if (r) {
            atomic_store(&split_lo, at); atomic_store(&split_hi, at + DISK_CHUNK); atomic_fetch_add(&split_turn, 1);
            if (!mprotect((void *)at, DISK_CHUNK, PROT_READ) && !memcmp((void *)at, p, DISK_CHUNK) &&
                mremap(p, DISK_CHUNK, DISK_CHUNK, MREMAP_MAYMOVE | MREMAP_FIXED, (void *)at) != MAP_FAILED) {
                span_forget(at, at + DISK_CHUNK);
                disk_hot[hand++ % 4096] = (__typeof__(*disk_hot)){at, now};
                atomic_fetch_add(&ram_pages.hot, 1);
                ok = true;
            }
            region_apply(r, (at - r->base) / PG, DISK_CHUNK / PG);
            atomic_store(&split_hi, 0); atomic_store(&split_lo, 0);
        }
        UNLOCK(vm_mu);
    }
    if (!ok) munmap(p, DISK_CHUNK);
    return ok;
}
// Đo lần ánh xạ lại qua pagemap. Không dùng DONTNEED trên địa chỉ game vì có trang đã tách bản.
static void disk_cache(int map, u64 limit) {
    u64 cached = 0, mapped = 0, next = 0, hp = host_page(), entries[DISK_CHUNK / 4096];
    disk_epoch++;
    u32 now = disk_sec(), restored = 0;
    LOCK(vm_mu);
    if (disk_seen < disk_top) disk_seen = disk_top;
    UNLOCK(vm_mu);
    for (u32 i = 0; i < disk_seen; i++) {
        DiskTrack *d = disk_track + i;
        LOCK(vm_mu);
        u64 at = disk_slot[i].at;
        bool unread = disk_slot[i].unread != 0;
        bool watch = disk_tracking() && disk_origin[i] != 0;
        UNLOCK(vm_mu);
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
            bool modified = false;
            for (u32 j = 0; j < DISK_CHUNK / hp; j++) {
                if ((entries[j] >> 61 & 5) == 5) {
                    present += hp;
                    touched[j / 64] |= 1ull << (j % 64);
                } else if (entries[j] >> 62) modified = true;
            }
            // Cùng mẫu có cả đọc lẫn sửa: ưu tiên lần đọc để khỏi tính thừa.
            if ((unread && (present || modified)) || (watch && present)) {
                LOCK(vm_mu);
                if (disk_slot[i].at == at) {
                    if (present) {
                        if (watch) disk_touch(&disk_slot[i], disk_sec());
                        disk_slot[i].unread = 0;
                    }
                    else disk_waste(&disk_slot[i]);
                }
                UNLOCK(vm_mu);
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
        if ((opt_on(OPT_MEM_HOT) || opt_on(OPT_MEM_DYNAMIC)) && (hit || miss)) d->hot = disk_repeat(&d->reads, now);
        if (d->hot && now - d->reads.when[(d->reads.count - 1) % 3] <= 30 &&
            restored < 4 && disk_restore(i, at, now)) {
            restored++;
            disk_discard(i);
            *d = (DiskTrack){0};
            continue;
        }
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
    if (next && !opt_on(OPT_RAM_CLUSTER) && !disk_wave() && cached + DISK_CHUNK <= limit && (disk_bad < 6 || disk_good * 3 >= disk_bad))
        for (u32 i = 0; i < disk_seen; i++) {
            DiskTrack *d = disk_track + i;
            if (d->at == next && !d->cached && !d->ahead) {
                disk_take(DISK_CHUNK);
                if (!posix_fadvise(disk_fd, (off_t)i * DISK_CHUNK, DISK_CHUNK, POSIX_FADV_WILLNEED)) d->ahead = disk_epoch;
                break;
            }
        }
    if (opt_on(OPT_MEM_DYNAMIC)) ram_sample(Z_PAGE, cached, mapped < cached ? mapped : cached);
    atomic_store(&ram_pages.cached, cached);
    atomic_store(&ram_pages.mapped, mapped < cached ? mapped : cached);
}

#include "ram_monitor.h"
#include "ram_mau.h"
static bool disk_has_zram(void) {
    FILE *f = fopen("/proc/swaps", "r");
    if (f) {
        char line[512];
        bool found = false;
        while (fgets(line, sizeof line, f))
            if (disk_zram_line(line)) { found = true; break; }
        fclose(f);
        return found;
    }
    // Một số máy giấu danh sách swap nhưng cho đọc kích thước zram.
    f = fopen("/sys/block/zram0/disksize", "r");
    if (!f) return false;
    unsigned long long bytes = 0;
    bool configured = fscanf(f, "%llu", &bytes) == 1 && bytes;
    fclose(f);
    return configured;
}
static bool disk_defer(int map, const DiskCandidate *d, u64 free_swap) {
    static DiskSamples samples;
    static int zram = -1;
    if (map < 0 || !disk_sample_due(&samples, disk_sec(), d, free_swap)) return false;
    if (zram < 0) zram = disk_has_zram();
    if (!zram || disk_source(map, d->at, DISK_CHUNK) != 0) return false;
    u32 words[256];
    struct iovec to = {words, sizeof words}, from[4];
    for (unsigned j = 0; j < 4; j++)
        from[j] = (struct iovec){(void *)(d->at + (2*j + 1) * (DISK_CHUNK / 8)), sizeof words / 4};
    if (syscall(SYS_process_vm_readv, getpid(), &to, 1, from, 4, 0) != (long)sizeof words)
        return false;
    return disk_rle_bytes(words) <= sizeof words / 2;
}
// Thử một trang như mem.nguoi. Khi không có swap, dùng tuổi của tập trang cư trú ổn định.
static u32 disk_rank(int map, DiskCandidate *pick, bool swap, bool over, int pressure, bool slight, bool special, bool rescue) {
    static DiskCandidate history[65536];
    u32 now = disk_sec();
    bool early = opt_on(OPT_MEM_EARLY) && !disk_try;
    bool young = false;
    u32 n = 0, hp = (u32)host_page(), per = DISK_CHUNK / hp;
    unsigned char pages[DISK_CHUNK / 4096];
    u64 q[DISK_CHUNK / 4096];
    for (u64 at = 0x10000; (at = disk_next(at)) && n < DISK_SLOTS; at += DISK_CHUNK) {
        if ((opt_on(OPT_MEM_HOT) || opt_on(OPT_MEM_DYNAMIC)) && disk_held(at, now)) continue;
        if (map < 0) {
            // Máy chặn pagemap: chỉ xét ô chưa ánh xạ tệp, không thăm dò swap.
            LOCK(vm_mu);
            bool backed = false;
            for (u32 j = 0; j < disk_top; j++) if (disk_slot[j].at == at) { backed = true; break; }
            UNLOCK(vm_mu);
            if (backed || mincore((void *)at, DISK_CHUNK, pages)) continue;
            for (u32 j = 0; j < per; j++) q[j] = (u64)(pages[j] & 1) << 63;
        } else if (pread(map, q, per * 8, (off_t)(at / hp * 8)) != (ssize_t)(per * 8)) continue;
        u32 anon = 0, out = 0, probe = 0, shape = 0;
        for (u32 j = 0; j < per; j++) {
            if ((q[j] >> 61 & 5) == 4) { anon++; probe = j; }
            out += q[j] >> 62 & 1;
            if ((q[j] >> 61 & 5) == 4 || (q[j] >> 62 & 1)) shape = shape * 33 + j + 1;
        }
        if (!anon && !out) continue;
        bool stable = special && !over && out < per * 3 / 4;
        bool eligible = over || disk_try || out >= per * 3 / 4 || (special && anon + out == per);
        if (!eligible && !opt_on(OPT_MEM_WASTE)) continue;
        LOCK(vm_mu);
        disk_observe(at, now, shape, out);
        u32 age;
        if (!eligible || !disk_ready(at, now, pressure, slight, &age) ||
            (stable && age < 5)) {
            if (eligible) young = true;
            UNLOCK(vm_mu);
            continue;
        }
        Region *region = disk_fit(at);
        bool fit = region != NULL;
        bool defer_age = fit && disk_age_defer(at, region->base, now, age, pressure, slight, rescue);
        if (fit && region->filed && !disk_try && opt_on(OPT_MEM_REWRITE)) {
            for (u32 j = 0; j < disk_top; j++) if (disk_slot[j].at == at) {
                u32 wait = disk_slot[j].wait;
                if (wait < 120 && !over) wait = 120;
                fit = now - disk_slot[j].since >= wait && disk_changed(anon + out, per, over);
                break;
            }
        }
        UNLOCK(vm_mu);
        if (!fit) continue;
        DiskCandidate *d = &history[(at / DISK_CHUNK) % 65536];
        // out tăng nghĩa là ô đang nguội dần (kể cả trang thử ở dưới), chỉ giảm mới là game vừa dùng lại
        if (d->at != at || d->count != anon + out || (early && out < d->swapped) || (d->probe && q[d->probe-1] >> 63))
            *d = (DiskCandidate){ .at = at, .count = anon + out };
        d->swapped = out;
        d->age++;
        // Giữ lịch sử quét để lượt cứu kế tiếp vẫn chọn được ô này.
        if (defer_age) { young = true; continue; }
        if (special) {
            if ((!stable && out) || d->age >= 3) {
                pick[n] = *d;
                pick[n++].age = age;
            } else young = true;
        } else if (early ? disk_stable(out, per, d->age, over) : (disk_try || out >= per * 3 / 4 || d->age >= 3)) pick[n++] = *d;
        else if (map >= 0 && swap && anon && !d->probe && ram_gap()) {
            if (!madvise((void *)(at + probe * hp), hp, 21)) {
                u64 entry;
                if (pread(map, &entry, 8, (off_t)((at / hp + probe) * 8)) == 8 && (entry >> 62 & 1)) d->probe = probe + 1;
            }
        }
    }
    if (!n && atomic_load(&ram_stats)) ram_wave.reason = young ? WAVE_AGE : WAVE_EMPTY;
    qsort(pick, n, sizeof *pick, special && map >= 0 && opt_on(OPT_MEM_RESIDENT) ?
          disk_ram_order : disk_order);
    return n;
}
// Cả đường trực tiếp và có đệm đều dùng cùng thứ tự khi nghẽn.
static bool disk_special(int map, u8 *copy, DiskCandidate *pick, const RamInfo *s, bool pushing, bool slight) {
    bool prepare = opt_on(OPT_MEM_PREPARE), yield = opt_on(OPT_MEM_YIELD);
    if (!prepare && !yield) return false;
    bool busy = disk_wave();
    int pressure = ram_pressure();
    bool urgent = wave_urgent(s->total, s->avail, ram_room(s), pressure);
    bool quiet = prepare && ram_wave.quiet && !pushing;
    WavePlan plan = wave_plan(busy, quiet, urgent, ram_wave.loss, ram_wave.target, s->avail, DISK_CHUNK);
    // Lấy tuổi trước khi vào đợt, kể cả khi chỉ bật nhường đợt.
    static u32 observed;
    if (!plan.rescue && !busy && !pushing && map >= 0 && s->avail < s->total / 2 &&
        plan.budget < DISK_CHUNK && disk_sec() - observed >= 2) {
        observed = disk_sec();
        disk_rank(map, pick, false, false, pressure, false, true, false);
    }
    if (!urgent && !busy && !quiet) {
        if (prepare && !pushing) ram_wave.reason = ram_wave.blocked;
        // Đường cũ xử lý trần RAM và áp lực nền.
        return false;
    }
    if (map < 0 && !plan.rescue) {
        if (!busy) return false;
        ram_wave.reason = WAVE_EMPTY;
        disk_flush();
        usleep(250000);
        return true;
    }
    if (plan.budget < DISK_CHUNK && pressure >= 2) return false;
    if (plan.budget < DISK_CHUNK || (busy && !plan.rescue && !pushing && !pressure && s->avail >= s->total / 2)) {
        ram_wave.reason = busy ? WAVE_WAIT : WAVE_GOAL;
        if (disk_buffered) disk_flush();
        usleep(250000);
        return true;
    }
    // Khi gấp vẫn xét cả ô có một phần ở swap nếu vượt trần.
    // disk_ready vẫn kiểm tra tuổi theo mem.ghithua.
    u32 n = disk_rank(map, pick, false, pushing && plan.rescue, pressure, slight, true, plan.rescue);
    u64 sent = 0;
    int k = 0;
    disk_fast = plan.rescue || quiet;
    u64 start = disk_clock();
    bool stop = false;
    for (int pass = 0; pass < 2 && !stop; pass++) {
        if (pass && !plan.rescue) break;
        for (u32 i = 0; i < n && plan.budget - sent >= DISK_CHUNK; i++) {
            if (!wave_pick(busy, plan.rescue, pick[i].swapped != 0, pass)) continue;
            if (!pass && plan.rescue && !sent && disk_clock() - start >= 250000000) {
                // Không để ô RAM liên tục đổi dữ liệu chặn lượt cứu bằng swap.
                start = disk_clock();
                break;
            }
            if (!opt_on(OPT_MEM_DISK) || disk_wave() != busy ||
                (!plan.rescue && !busy && !ram_wave.quiet) || disk_clock() - start >= 250000000) {
                stop = true;
                break;
            }
            if (!plan.rescue && !busy) {
                RamInfo live;
                ram_info(&live);
                if (live.avail + DISK_CHUNK > ram_wave.target) { ram_wave.reason = WAVE_GOAL; break; }
            }
            if (!plan.rescue && !busy && opt_on(OPT_MEM_SAMPLE) &&
                disk_defer(map, &pick[i], s->swap_free)) {
                opt_count(OPT_MEM_SAMPLE, 0);
                continue;
            }
            // Sau khi xếp hạng, ô RAM có thể đã bị đẩy ra swap.
            bool prefer = opt_on(OPT_MEM_RESIDENT) && map >= 0 && !pick[i].swapped;
            if (prefer && !plan.rescue && disk_source(map, pick[i].at, DISK_CHUNK) != 0) continue;
            k = disk_move(map, pick[i].at, copy, pressure, slight, plan.rescue && (pass || map < 0), quiet && !busy && !plan.rescue);
            if (prefer && k == 1) opt_count(OPT_MEM_RESIDENT, 0);
            if (k < 0) {
                if (disk_quota_blocked) ram_wave.reason = WAVE_QUOTA;
                else if (ram_wave.reason != WAVE_EMPTY) ram_wave.reason = WAVE_IO;
                stop = true;
                break;
            }
            if (k) {
                sent += k == 1 ? DISK_CHUNK : k;
                ram_wave.reason = WAVE_OK;
                if (disk_buffered && disk_batch >= 16) disk_flush();
            }
        }
    }
    disk_fast = false;
    // A candidate may have become ineligible between ranking and disk_move.
    // Count fruitless scans, not candidates. Only the disk manager writes this.
    static unsigned empty;
    if (sent || k < 0 || !plan.rescue || pushing || !opt_on(OPT_MEM_RETRY) || !ram_rendering()) empty = 0;
    else if (empty < 5) empty++;
    if (sent && pushing) opt_count(OPT_MEM_LIMIT, sent);
    if (disk_buffered && (disk_batch >= 16 || !sent)) disk_flush();
    if (k == -1) sleep(1);
    else if (!sent) {
        if (n && !ram_wave.reason) ram_wave.reason = busy && !plan.rescue ? WAVE_WAIT : WAVE_EMPTY;
        unsigned delay = plan.rescue ? 10 : 250;
        if (empty) {
            delay = wave_retry_ms(empty, s->total, s->avail, ram_room(s), ram_wave.loss, pressure);
            if (delay > 10) opt_count(OPT_MEM_RETRY, delay - 10);
        }
        usleep(delay * 1000);
    } else if (busy && !plan.rescue) usleep(100000);
    return true;
}
static void *disk_manage(int map, u8 *copy) {
    DiskCandidate *pick = calloc(DISK_SLOTS, sizeof *pick);
    if (!pick) return NULL;
    if (opt_on(OPT_RAM_AUDIT)) ram_pick_alloc = DISK_SLOTS * sizeof *pick;
    bool pushing = false;
    u64 misses = 0, moved = 0;
    u32 pause = 0, refresh = 0;
    u64 prev_gpu = 0, prev_avail = 0, prev_ms = 0, credit = 0;
    bool early = opt_on(OPT_MEM_EARLY) && !disk_try;
    WaveCache cache_sample = {0};
    for (;;) {
        disk_copy_idle(copy);
        RamInfo s; ram_info(&s);
        int pressure = ram_pressure();
        u64 cache_limit = ram_cache_size(&s, pressure);
        bool sample_cache = opt_on(OPT_MEM_RETRY) && !disk_try && !pushing && ram_rendering();
        if (wave_cache_due(&cache_sample, sample_cache, disk_clock(), atomic_load(&disk_wrote),
                           cache_limit, ram_pages.cached, s.total, s.avail, ram_wave.loss, pressure))
            disk_cache(map, cache_limit);
        if (disk_tracking() && opt_on(OPT_MEM_DISK)) disk_monitor(map, copy, &s, ram_pages.cached, cache_limit);
        u64 cap = ram_limit(), gpu = ram_gpu(), cpu = ram_cpu(&s);
        if (opt_on(OPT_MEM_QUOTA) && disk_sec() >= refresh) {
            disk_quota(0);
            refresh = disk_sec() + 10;
        }
        if (early || !disk_speed) {
            struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
            u64 ms = (u64)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
            if (ms > prev_ms) disk_loss = prev_avail > s.avail ? (prev_avail - s.avail)*1000/(ms-prev_ms) : 0;
            credit += disk_budget(prev_ms ? ms - prev_ms : 0,
                gpu > prev_gpu ? gpu - prev_gpu : 0, prev_avail > s.avail ? prev_avail - s.avail : 0, ram_rendering());
            if (credit > 256ull << 20) credit = 256ull << 20;
            prev_gpu = gpu; prev_avail = s.avail; prev_ms = ms;
        }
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
        bool reserve = early && map >= 0 && s.swap >= DISK_CHUNK;
        bool exhausted = opt_on(OPT_MEM_QUOTA) && atomic_load(&ram_pages.quota) >= disk_limit;
        bool more = false;
        if (!exhausted && !disk_try && opt_on(OPT_MEM_DISK) &&
            (disk_sec() >= pause || wave_urgent(s.total, s.avail, ram_room(&s), pressure) ||
             (disk_wave() && ram_wave.loss)) &&
            disk_special(map, copy, pick, &s, pushing, pushing && cpu + retained <= allowed + cap / 20)) continue;
        if (!exhausted && opt_on(OPT_MEM_DISK) && (disk_try || pushing || low || reserve) && disk_sec() >= pause) {
            bool slight = pushing && cpu + retained <= allowed + cap / 20;
            u32 n = disk_rank(map, pick, s.swap_free > 64ull << 20, pushing, pressure, slight, false, false);
            u64 sent = 0;
            u64 budget = early ? credit : 32ull << 20;
            if (disk_speed && !disk_try) budget = (disk_speed < 0 ? 128ull : (u64)disk_speed / 10 + 2) << 20;
            for (u32 i = 0; i < n && budget >= DISK_CHUNK; i++) {
                for (int wait = 0; wait < 100 && !ram_gap(); wait++) usleep(300);
                if (!ram_gap()) break;
                if (disk_wave()) break;
                int k = disk_move(map, pick[i].at, copy, pressure, slight, false, false);
                if (k < 0) { if (k != -2) pause = disk_sec() + 5; break; }
                budget -= DISK_CHUNK;
                if (k) sent += DISK_CHUNK;
                if (early && disk_batch >= 16) disk_flush();
                if (pushing && (sent + allowed * 95 / 100 >= cpu + retained || sent + floor >= cpu)) break;
            }
            moved = sent;
            more = disk_speed && sent && budget < DISK_CHUNK;
            if (early) credit = budget % DISK_CHUNK;
            if (sent && pushing) opt_count(OPT_MEM_LIMIT, sent);
            if (disk_batch >= 16 || (disk_batch && !sent)) disk_flush();
            if (sent) {
                ram_info(&s);
                disk_cache(map, ram_cache_size(&s, pressure));
            }
        } else { credit = 0; disk_flush(); }
        usleep(more ? 1000 : disk_try ? 20000 : pushing ? 150000 :
            (opt_on(OPT_MEM_PREPARE) || opt_on(OPT_MEM_YIELD)) ? 250000 : 500000);
    }
}

// Chỉ quét khi yêu cầu báo cáo. Không đọc dữ liệu game hay giữ vm_mu qua pread.
// Kết quả là ảnh chụp nhiều lát, có thể thay đổi giữa hai lát.
void ram_vm_inventory(u64 *tables, u64 *buffers, u64 *scanned, u64 *absent, int *complete) {
    *tables = sizeof disk_track + sizeof disk_slot + sizeof disk_life + sizeof disk_area +
              sizeof disk_origin + sizeof disk_attached + sizeof disk_history + sizeof disk_hot + sizeof disk_dirty + 65536ull * sizeof(DiskCandidate);
    *buffers = ram_copy_alloc + ram_pick_alloc;
    u64 hp = host_page(), cursor = 0;
    if (hp < PG || hp > 65536 || hp % PG) return;
    int fd = open("/proc/self/pagemap", O_RDONLY | O_CLOEXEC);
    if (fd < 0) return;
    *complete = 0;
    for (u32 pass = 0; pass < 65536; pass++) {
        u8 counts[512] = {0};
        u64 entries[512], bytes = 0;
        if (pthread_mutex_trylock(&vm_mu)) break;
        int i = region_pos(cursor);
        if (i < 0 || cursor >= regions[i]->base + regions[i]->size) i++;
        if (i >= region_n) {
            UNLOCK(vm_mu);
            *complete = 1;
            break;
        }
        Region *r = regions[i];
        u64 at = cursor > r->base ? cursor : r->base, end = r->base + r->size;
        if (r->type != MEM_PRIVATE) {
            cursor = end;
            UNLOCK(vm_mu);
            continue;
        }
        u64 first = at / hp;
        cursor = (first + 512) * hp;
        if (cursor > end) cursor = end;
        for (u64 a = at; a < cursor; a += PG) {
            u16 flags = r->pg[(a - r->base) / PG];
            if (flags && !(flags & PG_HOST)) {
                counts[a / hp - first]++;
                bytes += PG;
            }
        }
        UNLOCK(vm_mu);
        if (!bytes) continue;
        size_t n = (cursor + hp - 1) / hp - first;
        if (pread(fd, entries, n * 8, (off_t)(first * 8)) != (ssize_t)(n * 8)) break;
        *scanned += bytes;
        *absent += ram_absent(entries, counts, n);
    }
    close(fd);
}
