// mem.odia: phần nguội của chương trình đi từ zram xuống ổ đĩa.
// zram nằm trong RAM: trang bị đẩy ra đó vẫn tốn chừng nửa chỗ. Ô 2 MB nào máy đã tự đẩy gần hết ra swap thì là ô nguội thật: ghi nó vào một tệp rồi đặt ánh xạ riêng
// của tệp ngay tại chỗ. Chương trình thấy y nguyên: đọc thì lấy từ tệp, ghi thì tự tách bản. Không dừng luồng nào: chỉ khóa ghi đúng ô ấy trong lúc so lại và đổi ánh xạ
// (dưới 1 ms), ai ghi vào thì vm_split_wait() giữ tới khi xong. Chỉ đụng vùng VirtualAlloc đọc ghi thường; mọi chỗ bỏ hay trả trang đã biết đường xử lý nhờ Region.filed.
// Ổ của điện thoại có hạn ghi: mặc định 32 GB mỗi giờ (cộng qua các lần chạy; một lần mở game nặng ghi chừng 2,5 GB), chừa 3 GB ở chế độ cũ, ít nhất 2 GB khi đặt trần.
enum { DISK_CHUNK = 2 << 20, DISK_SLOTS = 32768 };
#include "nt_core_rate.h"
#include "nt_core_nhip.h"
#include "ram_dot.h"
#include "ram_cpu.h"
#include "ram_v2.h"
#include "ram_v3.h"
static RamHistory disk_history;
static u64 disk_origin[DISK_SLOTS]; // base khi gắn tệp, xóa sau lần thấy đọc đầu
static u32 disk_attached[DISK_SLOTS];
static bool disk_tracking(void) {
    return opt_on(OPT_RAM_LEARN) || opt_on(OPT_RAM_PROBE) || opt_on(OPT_RAM_CLUSTER);
}
static u32 disk_sec(void);
static void disk_attach(u32 slot, u64 base) {
    if (!disk_tracking()) return;
    disk_origin[slot] = base;
    disk_attached[slot] = disk_sec();
}
static RamAhead disk_ahead;
static u64 disk_trigger;
static u32 disk_triggers;
typedef struct { u64 at; u32 since, wait, unread, bucket, extent; } DiskSlot; // extent: phần đầu ô đã đổi ánh xạ
static DiskSlot disk_slot[DISK_SLOTS]; static u32 disk_top;      // giữ vm_mu
static int disk_fd = -1, disk_log = -1; static u32 disk_max;
static bool disk_buffered, disk_can_sample;
static u8 *disk_view;
static _Atomic u64 disk_wrote, disk_back; static bool disk_try;  // disk_try: để thử, không đợi máy thiếu RAM

static u32 disk_sec(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (u32)t.tv_sec; }
// Giữ vm_mu. Tuổi tính từ khi thấy tập trang ổn định, không tính theo số lần quét.
typedef struct { u64 at; u32 since, shape, out, backing; } DiskLife;
static DiskLife disk_life[65536];
typedef struct { u64 area; u32 last, returns; } DiskArea;
static DiskArea disk_area[4096];
static DiskLife *disk_lifetime(u64 at) {
    u64 k = at / DISK_CHUNK;
    return &disk_life[(k ^ (k >> 16)) % 65536];
}
static void disk_reset(u64 a, u64 e) {
    if (!disk_max || a >= e) return;
    if (e - a >= 65536ull * DISK_CHUNK) {
        // Có thể trả một vùng địa chỉ thưa rất lớn. Chỉ duyệt sổ hữu hạn.
        for (u32 i = 0; i < 65536; i++)
            if (disk_life[i].at < e && disk_life[i].at + DISK_CHUNK > a) disk_life[i].at = 0;
        return;
    }
    u32 now = disk_sec();
    // Chỉ đếm một lần trả cho mỗi vùng 64 MB, kể cả khi trả nhiều ô.
    for (u64 at = a & ~((u64)DISK_CHUNK - 1); at < e; at += DISK_CHUNK) {
        DiskLife *d = disk_lifetime(at);
        if (d->at == at) d->at = 0;
        if (at / DISK_CHUNK != a / DISK_CHUNK && (at & ((64ull << 20) - 1))) continue;
        u64 area = at >> 26;
        DiskArea *h = &disk_area[area % 4096];
        if (h->area != area || now - h->last >= 30) *h = (DiskArea){.area = area};
        h->last = now;
        if (h->returns < 3) h->returns++;
    }
}
static void disk_observe(u64 at, u32 now, u32 shape, u32 out) {
    DiskLife *d = disk_lifetime(at);
    if (d->at != at || d->shape != shape || out < d->out)
        *d = (DiskLife){at, now, shape, out, d->at == at ? d->backing : 0};
    d->out = out;
}
static bool disk_ready(u64 at, u32 now, int pressure, bool slight, u32 *age) {
    DiskLife *d = disk_lifetime(at);
    *age = d->at == at ? now - d->since : 0;
    DiskArea *h = &disk_area[(at >> 26) % 4096];
    bool churn = h->area == (at >> 26) && h->returns >= 3 && now - h->last < 30;
    return *age >= disk_min_age(opt_on(OPT_MEM_WASTE), pressure, slight, churn, ram_pages.quota, disk_limit);
}
// Chỉ vg-odia gọi, giữ vm_mu. Đếm lần đầu thấy trang tệp, không suy từ waste.
static void disk_touch(DiskSlot *s, u32 now) {
    u64 base = disk_origin[s - disk_slot];
    if (base) {
        disk_origin[s - disk_slot] = 0;
        u32 bucket = disk_age_bucket(now - disk_attached[s - disk_slot]);
        atomic_fetch_add(&ram_pages.revisit[bucket], 1);
        if (bucket < 2 && ram_learn(&disk_history, s->at, base, now) > 1)
            atomic_fetch_add(&ram_pages.repeat_fast, 1);
        if (opt_on(OPT_RAM_CLUSTER)) {
            disk_trigger = s->at;
            disk_triggers++;
            int feedback = ram_feedback(&disk_ahead, s->at, disk_clock());
            if (feedback > 0) atomic_fetch_add(&ram_pages.ahead_hit, 1);
            if (feedback < 0) atomic_fetch_add(&ram_pages.ahead_miss, 1);
        }
    }
}
static bool disk_age_defer(u64 at, u64 base, u32 now, u32 age, int pressure, bool slight, bool rescue) {
    if (!opt_on(OPT_RAM_LEARN) || disk_try || pressure >= 2) return false;
    DiskArea *h = &disk_area[(at >> 26) % 4096];
    bool churn = h->area == (at >> 26) && h->returns >= 3 && now - h->last < 30;
    u32 minimum = disk_min_age(opt_on(OPT_MEM_WASTE), pressure, slight, churn, ram_pages.quota, disk_limit);
    bool loading = ram_wave.busy || ram_wave.blocked == WAVE_IO || ram_wave.loss >= (128ull << 20);
    if (age >= ram_required(&disk_history, at, base, now, minimum, loading, rescue)) return false;
    atomic_fetch_add(&ram_pages.deferred, 1);
    return true;
}
static void disk_waste(DiskSlot *s) {
    if (s->unread) {
        atomic_fetch_add(&ram_pages.waste[s->bucket], s->unread);
        if (opt_on(OPT_RAM_LEARN) && s->extent == DISK_CHUNK && disk_origin[s - disk_slot] && s->bucket < 2) {
            u32 now = disk_sec();
            if (now - disk_attached[s - disk_slot] < 30)
                ram_learn_area(&disk_history, disk_origin[s - disk_slot], now);
        }
    }
    s->unread = 0;
}
static void disk_forget(u64 a, u64 e) { // Bỏ một phần ô vẫn phải giữ chỗ cho phần còn lại.
    u32 top = 0;
    for (u32 i = 0; i < disk_top; i++) {
        DiskSlot *s = &disk_slot[i];
        if (s->at && s->at >= a && s->at + s->extent <= e) {
            disk_waste(s);
            s->at = 0;
            atomic_fetch_sub(&ram_pages.used, DISK_CHUNK);
            ram_note(LOG_ODIA, -(i64)DISK_CHUNK);
        }
        if (s->at) top = i + 1;
    }
    disk_top = top;
}
#include "nt_core_ghi.h"
static Region *disk_fit(u64 at) { // giữ vm_mu. Cả ô nằm trong một vùng VirtualAlloc, mọi trang đều đọc ghi thường
    Region *r = region_at(at); if (!r || r->type != MEM_PRIVATE || at < r->base || at + DISK_CHUNK > r->base + r->size) return NULL;
    for (u64 i = (at - r->base) / PG, e = i + DISK_CHUNK / PG; i < e; i++) if (r->pg[i] != PAGE_READWRITE) return NULL;
    for (u32 i = 0; i < offer_n; i++) if (offers[i].at < at + DISK_CHUNK && offers[i].end > at) return NULL; // chương trình đã nói bỏ: để hàm dọn lo
    return r;
}
static bool disk_cold(int map, u64 at, bool urgent) {
    u64 e[DISK_CHUNK / 4096]; const u64 hp = host_page(), n = DISK_CHUNK / hp; u32 out = 0;
    if (pread(map, e, n * 8, (off_t)(at / hp * 8)) != (ssize_t)(n * 8)) return false;
    u32 shape = 0;
    bool present = false;
    for (u64 i = 0; i < n; i++) {
        if ((e[i] >> 61 & 5) == 5) present = true;
        out += disk_try ? e[i] >> 62 != 0 : e[i] >> 62 & 1;
        if ((e[i] >> 61 & 5) == 4 || (e[i] >> 62 & 1)) shape = shape * 33 + (u32)i + 1;
    }
    int pressure = opt_on(OPT_RAM_LEARN) ? ram_pressure() : 0;
    LOCK(vm_mu);
    disk_observe(at, disk_sec(), shape, out);
    u32 backing = disk_lifetime(at)->backing;
    if (backing && disk_slot[backing - 1].at == at) {
        DiskSlot *s = &disk_slot[backing - 1];
        if (present) {
            if (disk_tracking()) disk_touch(s, disk_sec());
            s->unread = 0;
        }
        else if (shape || out) disk_waste(s);
    }
    bool cold = out >= n * 3 / 4;
    if (cold && opt_on(OPT_RAM_LEARN)) {
        Region *r = region_at(at);
        u32 now = disk_sec();
        if (r && disk_age_defer(at, r->base, now, now - disk_lifetime(at)->since, pressure, false, urgent))
            cold = false;
    }
    UNLOCK(vm_mu);
    return cold;
}
#include "nt_core_dot.h"
// Chỉ vg-odia giữ bản sao riêng này. Đường ghi từng phần tự trả đệm.
static u32 disk_copy_last;
static _Atomic u64 ram_copy_alloc, ram_pick_alloc;
static void disk_copy_idle(u8 *copy) {
    if (!opt_on(OPT_RAM_IDLE) || !ram_idle_due(disk_copy_last, disk_sec())) return;
    u64 used = ram_used((u64)copy, DISK_CHUNK);
    if (!madvise(copy, DISK_CHUNK, MADV_DONTNEED)) {
        disk_copy_last = 0;
        if (used) opt_count(OPT_RAM_IDLE, used);
    }
}
// Một ô. >1: số byte 0 đã trả, 1: đã xuống ổ, 0: bỏ qua, -1: hết chỗ hoặc hết hạn mức
static int disk_move(int map, u64 at, u8 *copy, int pressure, bool slight, bool rescue, bool prepare) {
    struct iovec to = { copy, DISK_CHUNK }, from = { (void *)at, DISK_CHUNK }; int slot = -1, old = -1; const u32 t = disk_sec();
    u32 age;
    LOCK(vm_mu);
    Region *initial = disk_ready(at, t, pressure, slight, &age) ? disk_fit(at) : NULL;
    bool fit = initial != NULL;
    bool allow_zero = prepare && opt_on(OPT_RAM_ZERO) && initial && !initial->filed && !initial->locked;
    for (u32 i = 0; i < disk_max && fit; i++) { if (!disk_slot[i].at) { if (slot < 0) slot = (int)i; if (i >= disk_top) break; } else if (disk_slot[i].at == at) old = (int)i; }
    const u32 extent = old < 0 ? 0 : disk_slot[old].extent;
    const u32 wait = old < 0 ? 0 : disk_slot[old].wait; if (old >= 0 && t - disk_slot[old].since < wait) fit = false;
    UNLOCK(vm_mu);
    if (!fit) return 0;
    bool yield = opt_on(OPT_MEM_YIELD), busy = disk_wave();
    if (yield && extent && extent < DISK_CHUNK) {
        int tail = disk_source(map, at + extent, DISK_CHUNK - extent);
        return disk_stream(map, at, copy, old, age, tail, rescue, extent);
    }
    if (slot < 0) { ram_wave.reason = WAVE_EMPTY; return -1; }
    int source = yield || atomic_load(&ram_stats) ? disk_source(map, at, DISK_CHUNK) : -1;
    if (!wave_allowed(busy, source == 0, rescue)) return 0;
    // Thay nguyên ô đã có bản cũ để không có hai ngăn cùng sở hữu.
    if (yield && source == 1 && old < 0)
        return disk_stream(map, at, copy, slot, age, source, rescue, 0);
    if (disk_wave() && !rescue && disk_source(map, at, DISK_CHUNK) != 0) return 0;
    if (opt_on(OPT_RAM_IDLE)) disk_copy_last = t;
    if (syscall(SYS_process_vm_readv, getpid(), &to, 1, &from, 1, 0) != DISK_CHUNK) return 0; // không đọc thẳng: vùng có thể vừa bị trả
    const bool blank = !copy[0] && !memcmp(copy, copy + 1, DISK_CHUNK - 1);
    RamZeroRun zero = {0, 0};
    if (!blank && allow_zero && old < 0 && !disk_wave() &&
        disk_source(map, at, DISK_CHUNK) == 0) {
        zero = ram_zero_run(copy, DISK_CHUNK, host_page());
        if (zero.size < (256u << 10)) zero.size = 0;
    }
    u64 before = disk_wrote;
    if (!zero.size && !blank && !disk_store(slot, copy)) return disk_busy ? -2 : -1;
    u32 written = (u32)(disk_wrote - before), bucket = disk_age_bucket(age);
    if (!zero.size && !blank && opt_on(OPT_MEM_REWRITE))
        atomic_fetch_add(old < 0 ? &ram_pages.fresh : &ram_pages.rewrite, 1);
    // Ghi có thể qua hết khe. Chờ khe mới trước khi khóa ghi, chưa giữ vm_mu.
    if (disk_buffered && !disk_fast) {
        for (int wait = 0; wait < 100 && !ram_gap(); wait++) usleep(300);
    }
    int done = 0; LOCK(vm_mu); Region *r = !disk_buffered || disk_fast || ram_gap() ? disk_fit(at) : NULL;
    if (zero.size && r && (r->filed || r->locked || disk_wave())) r = NULL;
    if (r) {
        atomic_store(&split_lo, at); atomic_store(&split_hi, at + DISK_CHUNK); atomic_fetch_add(&split_turn, 1);
        if (!mprotect((void *)at, DISK_CHUNK, PROT_READ) &&
            ((!disk_wave() && !(yield && source == 1)) || map < 0 || disk_source(map, at, DISK_CHUNK) == 0) && !memcmp((void *)at, copy, DISK_CHUNK)) {
            if (zero.size) {
                u64 a = at + zero.offset;
                watch_invalidate(a, a + zero.size, false);
                if (!madvise((void *)a, zero.size, MADV_DONTNEED)) {
                    disk_reset(a, a + zero.size);
                    done = (int)zero.size;
                }
            } else if (blank) { drop_pages(r, at, at + DISK_CHUNK); done = 1; }
            else if (mmap((void *)at, DISK_CHUNK, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_FIXED | MAP_NORESERVE, disk_fd, (off_t)slot * DISK_CHUNK) != MAP_FAILED) {
                span_forget(at, at + DISK_CHUNK); // cũng trả ngăn cũ của chính ô này
                atomic_fetch_add(&ram_pages.used, DISK_CHUNK);
                ram_note(LOG_ODIA, DISK_CHUNK);
                disk_attach(slot, r->base);
                disk_slot[slot] = (DiskSlot){ at, t, disk_try ? 0 : old < 0 ? 30 : wait < 600 ? wait * 2 : wait, disk_can_sample ? written : 0, bucket, DISK_CHUNK };
                if (disk_top <= (u32)slot) disk_top = (u32)slot + 1;
                r->filed = true; done = 1; if (old >= 0) atomic_fetch_add(&disk_back, 1);
            }
        }
        region_apply(r, (at - r->base) / PG, DISK_CHUNK / PG);
        atomic_store(&split_hi, 0); atomic_store(&split_lo, 0);
    }
    DiskLife *life = disk_lifetime(at);
    if (done == 1 && !blank && !disk_buffered)
        *life = (DiskLife){.at = at, .since = t, .backing = (u32)slot + 1};
    else if (life->at == at) life->at = 0;
    UNLOCK(vm_mu);
    if (zero.size) {
        if (done) {
            opt_count(OPT_RAM_ZERO, done);
            if (atomic_load(&ram_stats)) atomic_fetch_add(&ram_wave.moved, done);
        }
        return done;
    }
    if (!done && written) atomic_fetch_add(&ram_pages.waste[bucket], written);
    if (done) {
        opt_count(OPT_MEM_DISK, DISK_CHUNK);
        if (atomic_load(&ram_stats)) atomic_fetch_add(&ram_wave.moved, DISK_CHUNK);
    }
    else if (disk_buffered && !blank) {
        // Dữ liệu đã đổi lúc chép, không để bản nháp chiếm đệm.
        fdatasync(disk_fd);
        posix_fadvise(disk_fd, (off_t)slot * DISK_CHUNK, DISK_CHUNK, POSIX_FADV_DONTNEED);
    }
    if (done && !blank) disk_count_source(source);
    return done;
}
static u64 disk_next(u64 at) { // ô đáng xem kế tiếp từ at, 0 là hết
    LOCK(vm_mu); u64 best = 0;
    for (;;) {
        Region *r = region_at(at); if (!r) { int i = region_pos(at) + 1; if (i < region_n) r = regions[i]; }
        if (!r) break;
        u64 a = round_up(at > r->base ? at : r->base, DISK_CHUNK); if (r->type == MEM_PRIVATE && a + DISK_CHUNK <= r->base + r->size) { best = a; break; }
        at = r->base + r->size;
    }
    UNLOCK(vm_mu); return best;
}
#include "nt_core_dem.h"
static void *disk_main(void *unused UNUSED) {
    if (opt_on(OPT_MEM_ECO)) ram_background_cpu();
    sigset_t all; sigfillset(&all); sigdelset(&all, SIGSEGV); sigdelset(&all, SIGBUS); pthread_sigmask(SIG_BLOCK, &all, NULL);
    extern void role_background(void) __attribute__((weak)); if (role_background) role_background();
    prctl(PR_SET_NAME, "vg-odia"); if (nice(5) == -1) { }
    ram_wave.disk_tid = (int)syscall(SYS_gettid);
    char p[600]; int map = open("/proc/self/pagemap", O_RDONLY | O_CLOEXEC); u8 *copy = MAP_FAILED; RamInfo m;
    disk_can_sample = map >= 0;
    disk_buffered = wave_buffered(opt_on(OPT_MEM_CACHE), ram_limit(), opt_on(OPT_MEM_PAGE), disk_speed);
    if (map < 0 && !disk_buffered) return NULL;
    while (!disk_try && !disk_buffered && !opt_on(OPT_MEM_PREPARE) && !opt_on(OPT_MEM_YIELD)) { ram_info(&m); if (opt_on(OPT_MEM_DISK) && m.swap > 256ull << 20) break; sleep(2); }
    snprintf(p, sizeof p, "%s/.vigil", vg_root); mkdir(p, 0700);
    snprintf(p, sizeof p, "%s/.vigil/odia.%d", vg_root, getpid()); unlink(p);
    if (!disk_buffered) disk_fd = open(p, O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC | O_DIRECT, 0600);
    if (disk_fd < 0) disk_fd = open(p, O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    unlink(p); // tiến trình chết kiểu gì thì tệp cũng tự mất
    snprintf(p, sizeof p, "%s/.vigil/odia.gio", vg_root); disk_log = open(p, O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    LOCK(vm_mu);
    disk_max = (u32)(ram_page_size() / DISK_CHUNK);
    UNLOCK(vm_mu);
    if (disk_buffered && disk_fd >= 0) {
        if (ftruncate(disk_fd, (off_t)ram_page_size())) goto startup_failed;
        disk_view = mmap(NULL, ram_page_size(), PROT_NONE, MAP_SHARED, disk_fd, 0);
        if (disk_view == MAP_FAILED) goto startup_failed;
    }
    if (disk_fd >= 0 && disk_log >= 0) copy = mmap(NULL, DISK_CHUNK, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (copy == MAP_FAILED) goto startup_failed;
    if (opt_on(OPT_RAM_AUDIT)) ram_copy_alloc = DISK_CHUNK;
    if (opt_on(OPT_MEM_QUOTA)) disk_quota(0);
    if (disk_buffered) return disk_manage(map, copy);
    bool adaptive = opt_on(OPT_MEM_PREPARE) || opt_on(OPT_MEM_YIELD);
    DiskCandidate *pick = adaptive ? calloc(DISK_SLOTS, sizeof *pick) : NULL;
    if (pick && opt_on(OPT_RAM_AUDIT)) ram_pick_alloc = DISK_SLOTS * sizeof *pick;
    for (u32 rest = 250;;) {
        disk_copy_idle(copy);
        ram_info(&m);
        if (disk_tracking() && opt_on(OPT_MEM_DISK)) disk_monitor(map, copy, &m, 0, DISK_CHUNK);
        u32 got = 0; bool full = false, busy = false;
        if (pick && opt_on(OPT_MEM_DISK) && !disk_try && disk_special(map, copy, pick, &m, false, false)) continue;
        bool low = m.avail < m.total / 2 && (!adaptive || m.swap > 256ull << 20);
        if (opt_on(OPT_MEM_DISK) && (disk_try || low)) {
            for (u64 at = 0x10000; (at = disk_next(at)) && !full && opt_on(OPT_MEM_DISK) && !disk_wave(); at += DISK_CHUNK) {
                if (!disk_cold(map, at, m.avail < m.total / 8)) continue;
                int k = disk_move(map, at, copy, opt_on(OPT_MEM_WASTE) ? ram_pressure() : 0, false, false, false); full = k < 0; busy = k == -2;
                if (pick && k < 0 && disk_quota_blocked) ram_wave.reason = WAVE_QUOTA;
                if (k > 0) {
                    if (pick) ram_wave.reason = WAVE_OK;
                    got++; usleep(disk_try ? 200 : m.avail < m.total / 4 ? 3000 : 20000);
                    if (pick && disk_wave()) break;
                    if (!(got & 63)) {
                        ram_info(&m);
                        if (!disk_try && m.avail >= m.total / 2) break;
                    }
                }
            }
        }
        if (pick && got && disk_wave() && !full) continue;
        rest = busy ? 250 : full ? 10000 : got ? 250 : rest < 8000 ? rest * 2 : rest;
        usleep((disk_try ? 5 : pick && rest > 250 ? 250 : rest) * 1000);
    }
startup_failed:
    log_api("mem.odia: không mở được tệp trong %s/.vigil", vg_root);
    if (disk_view && disk_view != MAP_FAILED) munmap(disk_view, ram_page_size());
    disk_view = NULL;
    if (map >= 0) close(map);
    if (disk_fd >= 0) close(disk_fd);
    if (disk_log >= 0) close(disk_log);
    disk_fd = disk_log = -1;
    return NULL;
}
static void disk_start(void) {
    if (opt_on(OPT_MEM_PREPARE) || opt_on(OPT_MEM_YIELD) || opt_on(OPT_MEM_PROTECT)) ram_start();
    if (!ram_page_size()) return;
    const char *guard = getenv("VIGIL_PAGE_GUARD_GB"), *speed = getenv("VIGIL_PAGE_MBPS");
    disk_limit = disk_guard(guard ? atoi(guard) : 0);
    atomic_store(&ram_pages.limit,disk_limit);
    disk_speed = speed ? atoi(speed) : 0;
    if (disk_speed < -1 || disk_speed > 65536) disk_speed = 0;
    const char *t = getenv("VIGIL_ODIA_THU"); disk_try = t && *t == '1'; pthread_t h; pthread_attr_t a; opt_unit(OPT_MEM_DISK, "byte");
    pthread_attr_init(&a); pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED); pthread_attr_setstacksize(&a, 256 << 10); pthread_create(&h, &a, disk_main, NULL); pthread_attr_destroy(&a);
}
