// Sổ RAM, mức áp lực, hàng dọn, và lớp mem.nguoi: đẩy đúng phần nguội ra swap trước khi máy phải tự chọn.
//
// Tìm phần nguội mà không khóa tiến trình: xóa bit "đã đụng" qua /proc/self/clear_refs phải giữ khóa ghi của cả bản đồ bộ nhớ
// (đo được 43 ms với 4 GB, game đứng hình chừng ấy), và smaps chỉ cho một con số cho cả vùng. Ở đây thăm dò từng ô 2 MB:
// đẩy MỘT trang của ô ra swap rồi vài giây sau xem nó đã bị kéo về chưa. Về rồi là ô nóng, lần sau hỏi thưa gấp đôi.
// Hai lượt liền không ai đụng thì cả ô là nguội, chờ tới lượt bị đẩy, nguội lâu nhất đi trước.
#define _GNU_SOURCE
#include "bo_nho.h"
#include "toi_uu.h"
#include "ram_cpu.h"
#include <errno.h>
#include <fcntl.h>
#include <linux/futex.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/statvfs.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>
#ifndef MADV_COLD
#define MADV_COLD 20
#endif
#ifndef MADV_PAGEOUT
#define MADV_PAGEOUT 21
#endif

static _Atomic i64 held[RAM_KINDS], held_all;
static _Atomic int level_now, hint_level; static _Atomic i64 hint_until, looked;
static _Atomic u32 bell, started; static _Atomic bool burst;
static i64 now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000ll + t.tv_nsec / 1000000; }
static u64 page(void) { static u64 p; if (!p) p = (u64)sysconf(_SC_PAGESIZE); return p; }

_Atomic bool ram_stats, ram_driver;
static _Atomic i64 live[LOG_COUNT], high[LOG_COUNT];
void ram_log_add(int k, i64 delta) {
    i64 n = atomic_fetch_add_explicit(&live[k], delta, memory_order_relaxed) + delta;
    i64 old = atomic_load_explicit(&high[k], memory_order_relaxed);
    while (n > old && !atomic_compare_exchange_weak_explicit(&high[k], &old, n, memory_order_relaxed, memory_order_relaxed)) {}
}
static _Atomic u64 machine_ram;
void ram_stats_start(void) {
    if (opt_on(OPT_MEM_PREPARE) || opt_on(OPT_MEM_YIELD) || opt_on(OPT_MEM_PROTECT)) ram_start();
    if (opt_on(OPT_MEM_DYNAMIC)) {
        RamInfo s;
        ram_info(&s);
        atomic_store(&machine_ram, s.total);
        ram_start();
    }
    const char *s = getenv("VIGIL_STATS");
    if (s && *s == '1') { atomic_store(&ram_stats, true); ram_start(); }
}
void ram_add(int kind, i64 bytes) {
    if (atomic_load_explicit(&ram_stats, memory_order_relaxed)) {
        switch (kind) {
        case RAM_HEAP: ram_log_add(LOG_HEAP, bytes); break;
        case RAM_CODE: ram_log_add(LOG_CODE, bytes); break;
        case RAM_FILE: ram_log_add(LOG_FILE, bytes); break;
        case RAM_SHADER: ram_log_add(LOG_SHADER, bytes); break;
        }
    }
    i64 total = atomic_fetch_add_explicit(&held[kind], bytes, memory_order_relaxed) + bytes;
    if (kind == RAM_CODE && opt_on(OPT_MEM_DYNAMIC))
        ram_sample(Z_CODE, total > 0 ? (u64)total : 0, total > 0 ? (u64)total : 0);
    if (kind == RAM_STACK) return; // giữ chỗ chứ chưa đụng: không phải lý do để bật luồng nền
    i64 all = atomic_fetch_add_explicit(&held_all, bytes, memory_order_relaxed) + bytes;
    if (__builtin_expect(all > 64 << 20 && !atomic_load_explicit(&started, memory_order_relaxed), 0)) ram_start();
}
u64 ram_held(int kind) { i64 v = atomic_load_explicit(&held[kind], memory_order_relaxed); return v > 0 ? (u64)v : 0; }

// ======== số thật của máy ========

static size_t slurp(const char *path, char *b, size_t cap) { int fd = open(path, O_RDONLY | O_CLOEXEC); if (fd < 0) return 0; ssize_t n = read(fd, b, cap - 1); close(fd); if (n < 0) n = 0; b[n] = 0; return (size_t)n; }
static u64 field(const char *b, const char *name) { // "Tên:   123 kB"
    size_t k = strlen(name);
    for (const char *p = b; (p = strstr(p, name)); p += k) if ((p == b || p[-1] == '\n') && (p[k] == ':' || p[k] == ' ')) return strtoull(p + k + 1, NULL, 10);
    return 0;
}
static char cg_dir[400]; static bool cg_v2; static pthread_once_t cg_once = PTHREAD_ONCE_INIT; // cgroup bộ nhớ của tiến trình; rỗng là không có giới hạn đọc được
static u64 cg_num(const char *name) { char p[480], b[64]; snprintf(p, sizeof p, "%s/%s", cg_dir, name); return slurp(p, b, sizeof b) && b[0] >= '0' && b[0] <= '9' ? strtoull(b, NULL, 10) : ~0ull; }
static void cg_find(void) {
    char b[4096], *save, *v2 = NULL;
    if (!slurp("/proc/self/cgroup", b, sizeof b)) return;
    for (char *l = strtok_r(b, "\n", &save); l; l = strtok_r(NULL, "\n", &save)) {
        char *a = strchr(l, ':'), *p = a ? strchr(a + 1, ':') : NULL; if (!p) continue;
        *p++ = 0;
        if (!strcmp(a, ":memory")) { snprintf(cg_dir, sizeof cg_dir, "/sys/fs/cgroup/memory%s", p); if (cg_num("memory.limit_in_bytes") != ~0ull) return; }
        else if (!a[1]) v2 = p;
    }
    if (v2) { cg_v2 = true; snprintf(cg_dir, sizeof cg_dir, "/sys/fs/cgroup%s", v2); if (cg_num("memory.current") != ~0ull) return; }
    cg_dir[0] = 0;
}
static void sys_info(RamInfo *o) {
    char b[8192];
    *o = (RamInfo){ .total = 4ull << 30, .avail = 2ull << 30 };
    if (slurp("/proc/meminfo", b, sizeof b)) {
        u64 t = field(b, "MemTotal"), a = field(b, "MemAvailable");
        if (t) o->total = t << 10;
        o->avail = (a ? a : field(b, "MemFree") + field(b, "Cached")) << 10;
        o->swap_total = field(b, "SwapTotal") << 10; o->swap_free = field(b, "SwapFree") << 10;
    }
    pthread_once(&cg_once, cg_find);
    if (!cg_dir[0]) return;
    u64 lim = cg_num(cg_v2 ? "memory.max" : "memory.limit_in_bytes");
    if (lim >= o->total) return;
    u64 use = cg_num(cg_v2 ? "memory.current" : "memory.usage_in_bytes"); char p[480]; snprintf(p, sizeof p, "%s/memory.stat", cg_dir);
    u64 cache = slurp(p, b, sizeof b) ? field(b, cg_v2 ? "inactive_file" : "total_inactive_file") + field(b, cg_v2 ? "active_file" : "total_active_file") : 0;
    u64 left = use < lim ? lim - use : 0; left += cache < use ? cache : use;
    o->total = lim; if (left < o->avail) o->avail = left;
}
void ram_info(RamInfo *o) {
    char b[4096]; struct rusage r;
    sys_info(o);
    if (slurp("/proc/self/status", b, sizeof b)) { o->rss = field(b, "VmRSS") << 10; o->swap = field(b, "VmSwap") << 10; o->anon = field(b, "RssAnon") << 10; o->file = (field(b, "RssFile") + field(b, "RssShmem")) << 10; }
    if (!getrusage(RUSAGE_SELF, &r)) { o->minflt = (u64)r.ru_minflt; o->majflt = (u64)r.ru_majflt; }
}
// Game chọn cỡ cache theo RAM của máy. Báo đủ 12 GB trên điện thoại thì game giữ luôn cả phần Android và GPU đang cần, rồi cả máy phải đảo swap.
static void guest_auto(RamInfo *o) {
    if (opt_on(OPT_MEM_REAL)) {
        u64 a = ram_room(o);
        if (a < o->avail) o->avail = a;
        return;
    }
    if (!opt_on(OPT_MEM_GUEST) || o->total < 2ull << 30) return;
    const u64 all = o->total, keep = all / 10 > 1ull << 30 ? all / 10 : 1ull << 30, least = 256ull << 20, own = o->anon + o->swap;
#ifdef __ANDROID__
    const u64 gpu = all / 5; // GPU điện thoại luôn ăn chung RAM
#else
    const u64 gpu = 0;
#endif
    o->total = all - keep - gpu > 1ull << 30 ? all - keep - gpu : 1ull << 30;
    const u64 left = o->total > own ? o->total - own : 0, phone = o->avail > keep ? o->avail - keep : 0;
    o->avail = left < phone ? left : phone;
    if (o->avail < least) o->avail = least; // báo 0 thì có game tự thoát thay vì nhả bớt
    if (o->swap_total > o->total / 2) o->swap_total = o->total / 2;
    if (o->swap_free > o->swap_total) o->swap_free = o->swap_total;
    opt_count(OPT_MEM_GUEST, 0);
}
static int map_fd(void) { static _Atomic int fd = -2; int v = atomic_load(&fd); if (v == -2) { v = open("/proc/self/pagemap", O_RDONLY | O_CLOEXEC); int e = -2; if (!atomic_compare_exchange_strong(&fd, &e, v)) { if (v >= 0) close(v); v = e; } } return v; }
static u64 pages_in(u64 at, u64 size, u64 mask) {
    u64 pg = page(), q[256], n = 0; int fd = map_fd();
    if (fd < 0) return 0;
    for (u64 i = at / pg, e = (at + size + pg - 1) / pg; i < e;) {
        u64 k = e - i < 256 ? e - i : 256; ssize_t r = pread(fd, q, k * 8, (off_t)(i * 8)); if (r <= 0) break;
        for (ssize_t j = 0; j < r / 8; j++) n += (q[j] & mask) != 0;
        i += (u64)r / 8;
    }
    return n * pg;
}
RamPageStats ram_pages;
#include "bo_nho_dot.h"
extern u64 dvk_memory_used(void) __attribute__((weak));
u64 ram_limit(void) { return opt_on(OPT_MEM_LIMIT) ? (u64)opt_ram_mb << 20 : 0; }
#define ZONE(label, minimum, maximum, share) \
    { .name = label, .floor = minimum, .ceiling = maximum, .divisor = share }
RamZone ram_zones[Z_COUNT] = {
    [Z_VK]     = ZONE("vk", 0, UINT64_MAX, 1),
    [Z_UPLOAD] = ZONE("upload_blocks", 0, UINT64_MAX, 1),
    [Z_DESC]   = ZONE("descriptor_sets", 0, 512 * 258 * 6, 2048),
    [Z_SLICE]  = ZONE("extra_slices", 0, UINT64_MAX, 32),
    [Z_HEAP]   = ZONE("heap_spare", 0, 32ull << 20, 128),
    [Z_GLYPH]  = ZONE("glyph", 0, 48ull << 20, 128),
    [Z_PAGE]   = ZONE("page_cache", 0, UINT64_MAX, 16),
    [Z_BC]     = ZONE("bc_scratch", 0, 80ull << 20, 32),
    [Z_CODE]   = ZONE("jit_code", 2ull << 20, 128ull << 20, 16),
    [Z_SOUND]  = ZONE("sound_filters", 0, 13ull * (4 + 257 * 256 * 4), 256),
    [Z_VIDEO]  = ZONE("video_rbsp", 0, (64ull << 20) + 64, 32),
    [Z_UNIT]   = ZONE("command_spare_n", 0, 256, 32ull << 20)
};
#undef ZONE
u64 ram_max(int id) {
    RamZone *z = &ram_zones[id];
    u64 base = ram_limit();
    if (!base) base = atomic_load_explicit(&machine_ram, memory_order_relaxed);
    if (!base) return z->ceiling;
    u64 n = base / z->divisor;
    // Đủ cho cả 13 bộ lọc nếu mọi tần số cùng phát.
    if (id == Z_SOUND && n < (2u << 20)) n = 2u << 20;
    return n < z->floor ? z->floor : n > z->ceiling ? z->ceiling : n;
}
u64 ram_grow(int id, u64 need, u64 step) {
    u64 cap = ram_max(id);
    if (need > cap) return 0;
    if (!step) return need;
    while (step < need && step <= cap / 2) step *= 2;
    return step < need || step > cap ? cap : step;
}
static void zone_peak(RamZone *z, u64 n) {
    u64 old = atomic_load(&z->peak);
    while (n > old && !atomic_compare_exchange_weak(&z->peak, &old, n)) {}
}
bool ram_take(int id, u64 bytes) {
    RamZone *z = &ram_zones[id];
    u64 cap = ram_max(id), n = atomic_load(&z->held);
    do {
        if (n > cap || bytes > cap - n) return false;
    } while (!atomic_compare_exchange_weak(&z->held, &n, n + bytes));
    zone_peak(z, n + bytes);
    ram_touch(id);
    return true;
}
void ram_give(int id, u64 bytes) {
    atomic_fetch_sub(&ram_zones[id].held, bytes);
}
void ram_sample(int id, u64 held_now, u64 used) {
    RamZone *z = &ram_zones[id];
    atomic_store(&z->held, held_now);
    atomic_store(&z->used, used);
    zone_peak(z, held_now);
}
static void zone_tick(int level, i64 now) {
    static u64 seen[Z_COUNT];
    static i64 since[Z_COUNT];
    static const int delay[] = { 4000, 2000, 500, 0 };
    for (int i = 0; i < Z_COUNT; i++) {
        RamZone *z = &ram_zones[i];
        RamShrink trim = atomic_load(&z->shrink);
        if (!trim || atomic_load(&z->held) <= z->floor) continue;
        u64 seq = atomic_load(&z->activity);
        if (seq != seen[i]) { seen[i] = seq; since[i] = now; }
        if (now - since[i] < delay[level] || !ram_gap()) continue;
        trim(level);
    }
}
u64 ram_gpu(void) {
    u64 n = dvk_memory_used ? dvk_memory_used() : ram_held(RAM_TEXTURE) + ram_held(RAM_BUFFER) + ram_held(RAM_UPLOAD);
    static _Atomic bool warned;
    if (ram_limit() && n > ram_limit() && !atomic_exchange(&warned, true))
        fprintf(stderr, "mem.tran: riêng GPU %.1f MB vượt trần %d MB, giữ sàn CPU\n", n / 1048576., opt_ram_mb);
    return n;
}
// RSS đã gồm JIT và phần cố định. Trang tệp đang ánh xạ cũng thuộc đệm, chỉ tính một lần.
u64 ram_cpu(const RamInfo *s) {
    // Bộ nhớ GPU được ánh xạ vào tiến trình nên nằm sẵn trong RssFile trên nhiều driver: trừ ra, nếu không sẽ bị tính hai lần
    u64 other = atomic_load(&ram_pages.mapped) + ram_gpu(), file = s->file > other ? s->file - other : 0;
    u64 cpu = s->anon + file, jit = ram_held(RAM_CODE);
    return cpu > jit ? cpu : jit;
}
u64 ram_gpu_budget(u64 budget) {
    u64 cap = ram_limit();
    if (!cap) return budget;
    RamInfo s; ram_info(&s);
    u64 cpu = ram_cpu(&s) + atomic_load(&ram_pages.cached);
    u64 left = cap > cpu ? cap - cpu : 0;
    if (left > cap / 2) left = cap / 2;
    return left < budget ? left : budget;
}
u64 ram_page_size(void) {
    if (opt_on(OPT_MEM_PAGE) && opt_page_mb) return opt_page_mb < 0 ? 0 : (u64)(opt_page_mb / 2) << 21;
    const char *v = getenv("VIGIL_ODIA_MB");
    u64 mb = v && *v ? strtoull(v, NULL, 10) : 8192;
    return mb >= 8192 ? 8192ull << 20 : (mb / 2) << 21;
}
u64 ram_cache_size(const RamInfo *s, int pressure) {
    if (!opt_on(OPT_MEM_CACHE) || pressure >= 3 || !ram_page_size()) return 0;
    u64 mb = ram_page_size() >> 20;
    u64 n = (u64)(opt_cache_mb ? opt_cache_mb : mb < 4096 ? 256 : mb < 8192 ? 512 : 768) << 20;
    if (n > s->total / 16) n = s->total / 16;
    if (opt_on(OPT_MEM_DYNAMIC) && n > ram_max(Z_PAGE)) n = ram_max(Z_PAGE);
    if (opt_on(OPT_MEM_HOT) || opt_on(OPT_MEM_DYNAMIC)) return pressure == 2 ? n / 2 : n;
    if (pressure) return 0;
    if (ram_limit()) {
        u64 used = ram_cpu(s) + ram_gpu(), target = ram_limit() * 95 / 100;
        if (used >= target) return 0;
        if (n > target - used) n = target - used;
    }
    return n;
}
void ram_guest(RamInfo *o) {
    u64 cap = ram_limit();
    if (!cap) guest_auto(o);
    else {
        u64 used = ram_cpu(o) + ram_gpu() + atomic_load(&ram_pages.cached);
        u64 room = ram_room(o), left = used < cap ? cap - used : 0;
        o->total = cap;
        o->avail = left < room ? left : room;
    }
    if (opt_on(OPT_MEM_PAGE) && opt_page_mb) {
        u64 used = atomic_load(&ram_pages.used);
        o->swap_total = ram_page_size();
        o->swap_free = used < o->swap_total ? o->swap_total - used : 0;
        extern char vg_root[] __attribute__((weak));
        if (o->swap_free && vg_root && *vg_root) {
            struct statvfs v;
            u64 free_bytes = statvfs(vg_root, &v) ? 0 : (u64)v.f_bavail * v.f_frsize;
            u64 left = free_bytes > 2ull << 30 ? free_bytes - (2ull << 30) : 0;
            left &= ~((2ull << 20) - 1);
            if (o->swap_free > left) o->swap_free = left;
        }
    }
}
static void page_report(FILE *out) {
    if (opt_on(OPT_RAM_PROBE) || opt_on(OPT_RAM_LEARN) || opt_on(OPT_RAM_CLUSTER)) {
        flockfile(out);
        fprintf(out, "mem.odia probe_us[<100,<300,<1000,<3000,<10000,>=10000]=");
        for (int i = 0; i < 6; i++)
            fprintf(out, "%s%llu", i ? "," : "", (unsigned long long)ram_pages.probe[i]);
        fprintf(out, " skip=%llu first_touch_s[<5,<30,>=30]=%llu,%llu,%llu repeat_fast=%llu deferred=%llu ahead[request,hit,miss]=%llu,%llu,%llu\n",
                (unsigned long long)ram_pages.probe_skip, (unsigned long long)ram_pages.revisit[0],
                (unsigned long long)ram_pages.revisit[1], (unsigned long long)ram_pages.revisit[2],
                (unsigned long long)ram_pages.repeat_fast, (unsigned long long)ram_pages.deferred,
                (unsigned long long)ram_pages.ahead_sent, (unsigned long long)ram_pages.ahead_hit,
                (unsigned long long)ram_pages.ahead_miss);
        funlockfile(out);
    }
    if (!ram_limit() && !opt_on(OPT_MEM_PAGE) && !opt_on(OPT_MEM_CACHE) && !opt_on(OPT_MEM_QUOTA) && !opt_on(OPT_MEM_WASTE)) return;
    RamInfo s; ram_info(&s);
    const double m = 1048576.;
    u64 gpu = ram_gpu();
    flockfile(out);
    fprintf(out, "mem.tran MB cap=%.0f cpu=%.1f gpu=%.1f page=%.1f/%.0f cache=%.1f hit=%llu miss=%llu read=%.1f write=%.1f back=%llu",
            ram_limit()/m, ram_cpu(&s)/m, gpu/m, ram_pages.used/m, ram_page_size()/m, ram_pages.cached/m,
            (unsigned long long)ram_pages.hits, (unsigned long long)ram_pages.misses, ram_pages.reads/m, ram_pages.writes/m, (unsigned long long)ram_pages.backs);
    if (opt_on(OPT_MEM_QUOTA)) {
        u64 limit = atomic_load(&ram_pages.limit);
        if (limit == UINT64_MAX) fprintf(out, " quota=%.3f/unlimited MB", ram_pages.quota/m);
        else fprintf(out, " quota=%.3f/%.0f MB%s", ram_pages.quota/m, limit ? limit/m : 32768., ram_pages.exhausted ? " EXHAUSTED" : "");
    }
    if (opt_on(OPT_MEM_REWRITE)) fprintf(out, " new=%llu rewrite=%llu", (unsigned long long)ram_pages.fresh, (unsigned long long)ram_pages.rewrite);
    fprintf(out, " waste_lt5=%.3f waste_5to30=%.3f waste_ge30=%.3f",
            ram_pages.waste[0]/m, ram_pages.waste[1]/m, ram_pages.waste[2]/m);
    if (opt_on(OPT_MEM_HOT)) fprintf(out, " hot=%llu", (unsigned long long)ram_pages.hot);
    fputc('\n', out);
    funlockfile(out);
}
u64 ram_present(u64 at, u64 size) { return pages_in(at, size, 1ull << 63); }
u64 ram_used(u64 at, u64 size) { return pages_in(at, size, 3ull << 62); }
static bool inside(u64 *at, u64 *size) { u64 pg = page(), a = (*at + pg - 1) & ~(pg - 1), e = (*at + *size) & ~(pg - 1); if (e <= a) return false; *at = a; *size = e - a; return true; }
void ram_cool(u64 at, u64 size) { if (inside(&at, &size)) { int e = errno; madvise((void *)at, size, MADV_COLD); errno = e; } }

// ======== mức áp lực ========

// Ngưỡng theo phần nghìn RAM còn dùng được, có trần để máy nhiều RAM không báo động sớm vô ích
static const struct { u16 part; u16 cap_mb; } gate[4] = { { 0, 0 }, { 120, 2048 }, { 70, 1200 }, { 40, 700 } };
static u64 gate_at(const RamInfo *s, int l) { u64 v = s->total / 1000 * gate[l].part, cap = (u64)gate[l].cap_mb << 20; return v < cap ? v : cap; }
static pthread_once_t guard_once = PTHREAD_ONCE_INIT;
static u64 system_low, test_cap;
static void guard_init(void) {
    const char *s = getenv("VIGIL_LOW_BYTES"), *t = getenv("VIGIL_TEST_MB");
    if (s) system_low = strtoull(s, NULL, 10);
    if (t) test_cap = strtoull(t, NULL, 10) << 20;
}
static u64 reserve_bytes(const RamInfo *s) {
    u64 floor = s->total / 12;
    return system_low > floor ? system_low : floor;
}
u64 ram_room(const RamInfo *s) {
    pthread_once(&guard_once, guard_init);
    u64 low = reserve_bytes(s), a = test_cap && test_cap < s->avail ? test_cap : s->avail;
    return a > low ? a - low : 0;
}
int ram_guard(u64 need) {
    static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
    static RamInfo sample;
    static i64 due;
    i64 t = now_ms();
    pthread_mutex_lock(&mu);
    if (t >= due) { sys_info(&sample); due = t + 50; }
    RamInfo s = sample;
    pthread_mutex_unlock(&mu);
    u64 room = ram_room(&s);
    int p = ram_pressure();
    return room <= need || p >= 3 ? 2 : room - need < s.total / 24 || p >= 2 ? 1 : 0;
}
static u64 gate_out(const RamInfo *s, int l) { return gate_at(s, l) / 10 * 13; } // ra khỏi mức phải thừa hơn lúc vào 30%
static double psi(const char *b, const char *kind) { const char *p = strstr(b, kind); return p && (p = strstr(p, "avg10=")) ? strtod(p + 6, NULL) : 0; }
static double fault_rate; static u64 faults_seen; static i64 faults_at; static int lower_ms; // luồng nền hoặc người giữ look_mu
static pthread_mutex_t look_mu = PTHREAD_MUTEX_INITIALIZER;
static void (*watchers[8])(int); static _Atomic int watch_n;
static void look(RamInfo *s) { // đang giữ look_mu
    i64 t = now_ms(); struct rusage r; char b[256]; int cur = atomic_load(&level_now), up = 0;
    sys_info(s); getrusage(RUSAGE_SELF, &r); s->majflt = (u64)r.ru_majflt;
    i64 dt = t - faults_at;
    if (faults_at && dt > 0) { double now = (double)(s->majflt - faults_seen) * 1000 / (double)dt; fault_rate = dt >= 1000 ? now : fault_rate + (now - fault_rate) * (double)dt / 1000; }
    faults_seen = s->majflt; faults_at = t;
    for (int l = 1; l <= 3; l++) if (s->avail < (l <= cur ? gate_out(s, l) : gate_at(s, l))) up = l;
    if (s->avail < s->total / 4 && s->swap_total) { if (fault_rate > 3000 && up < 2) up = 2; else if (fault_rate > 500 && up < 1) up = 1; } // lỗi trang lớn lúc máy còn dư là đang nạp tệp, không phải thiếu RAM
    if (slurp("/proc/pressure/memory", b, sizeof b)) { double some = psi(b, "some"), full = psi(b, "full"); int p = full > 20 ? 3 : some > 25 ? 2 : some > 10 ? 1 : 0; if (p > up) up = p; }
    if (t < atomic_load(&hint_until) && atomic_load(&hint_level) > up) up = atomic_load(&hint_level);
    if (up >= cur) lower_ms = 0; else if ((lower_ms += (int)(dt < 2000 ? dt : 2000)) < 3000) up = cur; else { lower_ms = 0; up = cur - 1; } // xuống từng nấc, mỗi nấc phải yên 3 giây
    atomic_store(&looked, t);
    if (up == cur) return;
    atomic_store(&level_now, up);
    for (int i = 0, n = atomic_load(&watch_n); i < n; i++) watchers[i](up);
}
int ram_pressure(void) {
    if (!atomic_load_explicit(&started, memory_order_relaxed) && now_ms() - atomic_load(&looked) > 1000 && !pthread_mutex_trylock(&look_mu)) { RamInfo s; look(&s); pthread_mutex_unlock(&look_mu); }
    return atomic_load_explicit(&level_now, memory_order_relaxed);
}
static void ring(void) { atomic_fetch_add(&bell, 1); syscall(SYS_futex, &bell, FUTEX_WAKE_PRIVATE, 1, NULL, NULL, 0); }
void ram_pressure_hint(int level) { atomic_store(&hint_level, level < 0 ? 0 : level > 3 ? 3 : level); atomic_store(&hint_until, now_ms() + 30000); atomic_store(&looked, 0); if (level > 0) ram_start(); ring(); }
void ram_watch(void (*fn)(int)) { pthread_mutex_lock(&look_mu); int n = atomic_load(&watch_n); bool have = false; for (int i = 0; i < n; i++) have |= watchers[i] == fn; if (!have && n < 8) { watchers[n] = fn; atomic_store(&watch_n, n + 1); } pthread_mutex_unlock(&look_mu); }

// ======== mem.khe: khe trống của khung ========
//
// Khe tới từ ba nơi: nhịp trình biết chắc luồng trình khung ngủ tới lúc nào; lần chờ GPU hay vsync của các khung trước cho đoán khung này chờ từ đâu và bao lâu;
// và lúc mọi luồng của chương trình đều ngủ. Đoán sai thì luồng dọn làm lấn một miếng dưới 100 µs, không sai gì khác.
enum { SLOT_KEEP = 40000 };                          // chừa lại cuối khe
static _Atomic i64 slot_from, slot_to, all_until; static _Atomic u32 slot_bell; static _Atomic int hurry, sleeping;
static _Atomic i64 frame_at; static _Atomic u32 frame_n; static _Atomic bool watch_faults; static _Atomic u64 own_faults; // own_faults: của chính luồng dọn, không được tính là game vấp
static __thread bool tidier;                         // luồng dọn
static i64 piece_at, piece_end, piece_cost = 60000; static bool piece_in; // chỉ luồng dọn đụng
static u64 slot_pieces, slot_over, slot_over_ns, slot_worst, slot_free, slot_dole, slot_waits;
static i64 now_ns(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000000000ll + t.tv_nsec; }
static void slot_ring(void) { atomic_fetch_add(&slot_bell, 1); if (atomic_load(&sleeping)) syscall(SYS_futex, &slot_bell, FUTEX_WAKE_PRIVATE, 1, NULL, NULL, 0); }
static bool framed(i64 t) { return atomic_load_explicit(&frame_n, memory_order_relaxed) >= 8 && t - atomic_load_explicit(&frame_at, memory_order_relaxed) < 400000000; } // nửa giây không có khung là đang nạp cảnh hoặc không còn vẽ
bool ram_rendering(void) { return framed(now_ns()); }
bool ram_gap(void) {
    i64 t = now_ns();
    return !opt_on(OPT_MEM_FRAME) || !framed(t) || (t >= atomic_load(&slot_from) && t + 100000 < atomic_load(&slot_to)) || t + 100000 < atomic_load(&all_until);
}
void ram_slot(i64 from, i64 to) { atomic_store(&slot_to, 0); atomic_store(&slot_from, from); atomic_store(&slot_to, to); if (to > from && atomic_load(&sleeping)) slot_ring(); }
void ram_idle(bool on) { i64 t = now_ns(); if (on) ram_slot(t, t + 2000000); else atomic_store(&slot_to, 0); } // chưa biết ngủ bao lâu: cho 2 ms, dậy thì đóng ngay
void ram_all_idle(bool on) { if (!atomic_load_explicit(&frame_n, memory_order_relaxed)) return; atomic_store(&all_until, on ? now_ns() + 2000000 : 0); if (on && atomic_load(&sleeping)) slot_ring(); }
void ram_hurry(int d) { atomic_fetch_add(&hurry, d); if (d > 0 && atomic_load(&sleeping)) slot_ring(); }
void ram_burst(void) { if (!atomic_load_explicit(&started, memory_order_relaxed) || atomic_exchange(&burst, true)) return; ring(); slot_ring(); }
void ram_frame(i64 t) {
    atomic_store_explicit(&frame_at, t, memory_order_relaxed); atomic_fetch_add_explicit(&frame_n, 1, memory_order_relaxed);
    if (!atomic_load_explicit(&watch_faults, memory_order_relaxed)) return;
    static _Atomic u64 seen; struct rusage r; getrusage(RUSAGE_SELF, &r); u64 n = (u64)r.ru_majflt - atomic_load(&own_faults), was = atomic_exchange(&seen, n);
    if (was && n > was && n - was >= 48) ram_burst();           // hơn 48 lần đọc swap trong một khung: đổi cảnh
}
static void piece_done(i64 t) {
    if (!piece_in) return;
    piece_in = false; i64 took = t - piece_at; slot_pieces++; if ((u64)took > slot_worst) slot_worst = (u64)took;
    piece_cost += (took - piece_cost) / 8;
    if (piece_end && t > piece_end) { slot_over++; slot_over_ns += (u64)(t - piece_end); }
}
bool ram_yield(void) {
    if (!tidier) return true;
    i64 t = now_ns(), begun = t; piece_done(t);
    if (!opt_on(OPT_MEM_FRAME)) return true;
    const int e = errno;
    for (;; t = now_ns()) {
        u32 b = atomic_load(&slot_bell); int level = atomic_load_explicit(&level_now, memory_order_relaxed);
        i64 from = atomic_load(&slot_from), to = atomic_load(&slot_to), all = atomic_load(&all_until), cost = piece_cost < 300000 ? piece_cost : 300000;
        piece_end = 0;
        if (!framed(t)) break;
        if (level >= 3 || atomic_load(&hurry) > 0) { slot_free++; break; } // rất thiếu RAM, hay có luồng game đang chờ khóa: làm luôn
        if (t >= from && t + cost + SLOT_KEEP < to) { piece_end = to; break; }
        if (t + cost < all) { piece_end = all; break; }
        // Khung không có lúc nào trống (CPU là chỗ nghẽn): thỉnh thoảng làm một miếng, càng thiếu RAM càng thường
        i64 left = begun + (level == 2 ? 2000000 : level == 1 ? 16000000 : 200000000) - t;
        if (left <= 0) { slot_dole++; break; }
        if (from > t && from < to && from - t < left) left = from - t;
        struct timespec d = { left / 1000000000, left % 1000000000 };
        atomic_store(&sleeping, 1); syscall(SYS_futex, &slot_bell, FUTEX_WAIT_PRIVATE, b, &d, NULL, 0); atomic_store(&sleeping, 0); slot_waits++;
    }
    if (piece_end) opt_count(OPT_MEM_FRAME, 0);
    piece_at = now_ns(); piece_in = true; errno = e;
    return true;
}
extern void wow_unmapped(const void *p, size_t n) __attribute__((weak)); // nt_wow_mem.c
void ram_free(void *p, u64 n) {
    enum { BIT = 256 << 10 };
    if (tidier) for (u64 o = 0; o < n; o += BIT) { ram_yield(); madvise((u8 *)p + o, n - o < BIT ? n - o : BIT, MADV_DONTNEED); }
    munmap(p, n); if (wow_unmapped) wow_unmapped(p, n);
}
u64 ram_cap(u64 usual) { static const u8 part[4] = { 4, 3, 2, 1 }; return opt_on(OPT_MEM_TRIM) ? usual / 4 * part[ram_pressure() & 3] : usual; }

// Trang lớn. Trang 64 KB gần như không làm phình vì vùng của Windows cũng chia theo 64 KB; máy chỉ có trang 2 MB thì vẫn xin, nhưng chỉ cho phần tròn 2 MB.
static bool sys_word(const char *path, const char *a, const char *b) { char s[128]; return slurp(path, s, sizeof s) && (strstr(s, a) || strstr(s, b)); }
static int huge_kind(void) { // 0 không có, 1 trang 64 KB, 2 chỉ có trang 2 MB
    static _Atomic int k = -1; int v = atomic_load_explicit(&k, memory_order_relaxed); if (v >= 0) return v;
#define THP "/sys/kernel/mm/transparent_hugepage/"
    bool all = sys_word(THP "enabled", "[always]", "[madvise]");
    v = sys_word(THP "hugepages-64kB/enabled", "[always]", "[madvise]") || (all && sys_word(THP "hugepages-64kB/enabled", "[inherit]", "[inherit]")) ? 1 : all ? 2 : 0;
    atomic_store(&k, v); return v;
}
void ram_huge(void *p, u64 n) {
    if (!opt_on(OPT_MEM_HUGE) || !p || atomic_load_explicit(&level_now, memory_order_relaxed) > 1) return;
    int k = huge_kind(); u64 unit = k == 1 ? 64 << 10 : 2 << 20, a = ((u64)p + unit - 1) & ~(unit - 1), z = ((u64)p + n) & ~(unit - 1);
    if (!k || z <= a) return;
    int e = errno; if (!madvise(p, n, MADV_HUGEPAGE)) opt_count(OPT_MEM_HUGE, z - a); // cả vùng chứ không chỉ phần tròn: chẻ vùng làm hai thì mremap không dời được nữa
    errno = e;
}

// ======== hàng dọn ========

typedef struct { const char *name; int cost; RamTrim fn; void *who; u64 calls, bytes; } Trimmer;
static Trimmer trims[64]; static int trim_n; static pthread_mutex_t trim_mu = PTHREAD_MUTEX_INITIALIZER;
static u64 (*tidies[8])(int); static int tidy_n; static u64 tidy_bytes;
void ram_trimmer(const char *name, int cost, RamTrim fn, void *who) {
    ram_hurry(1); pthread_mutex_lock(&trim_mu); ram_hurry(-1);
    if (!fn) { int k = 0; for (int i = 0; i < trim_n; i++) if (trims[i].who != who || (name && strcmp(name, trims[i].name))) trims[k++] = trims[i]; trim_n = k; }
    else if (trim_n < 64) { int i = trim_n++; for (; i && trims[i - 1].cost > cost; i--) trims[i] = trims[i - 1]; trims[i] = (Trimmer){ name, cost, fn, who, 0, 0 }; }
    pthread_mutex_unlock(&trim_mu);
}
void ram_tidy(u64 (*fn)(int)) { ram_hurry(1); pthread_mutex_lock(&trim_mu); ram_hurry(-1); bool have = false; for (int i = 0; i < tidy_n; i++) have |= tidies[i] == fn; if (!have && tidy_n < 8) tidies[tidy_n++] = fn; pthread_mutex_unlock(&trim_mu); }
static u64 trim_run(int level, u64 need) {
    u64 got = 0;
    pthread_mutex_lock(&trim_mu);
    for (int i = 0; i < trim_n && got < need; i++) { ram_yield(); u64 b = trims[i].fn(level, trims[i].who); trims[i].calls++; trims[i].bytes += b; got += b; opt_count(OPT_MEM_TRIM, b); }
    pthread_mutex_unlock(&trim_mu);
    return got;
}
static void tidy_run(int level) {
    pthread_mutex_lock(&trim_mu);
    for (int i = 0; i < tidy_n; i++) { ram_yield(); u64 b = tidies[i](level); tidy_bytes += b; if (b) opt_count(OPT_MEM_BACK, b); }
    pthread_mutex_unlock(&trim_mu);
}

// ======== mem.nguoi ========

enum { CHUNK = 2 << 20, PROBES = 4 };
typedef struct { u64 at; u32 next, group; u16 pres, swp; u16 probe[PROBES]; u8 probes, quiet, back; bool out, ahead; u16 had; } Chunk; // group: đợt bị đẩy ra. next: nhịp được hỏi lại. back: số lần đoán sai, mỗi lần chờ gấp đôi
static _Atomic u64 ram_chunk_alloc;
static Chunk *chunks; static u32 chunk_n; // chỉ luồng nền đụng
static u32 beat; static u64 cold_out, cold_back, cold_ahead, cold_probes; static i64 cold_mapped, fell_at; static bool cold_dead; static double falling; // falling: RAM còn dùng được đang tụt bao nhiêu byte mỗi giây
static u64 rnd(void) { static u64 s = 0x9E3779B97F4A7C15ull; s ^= s << 13; s ^= s >> 7; return s ^= s << 17; }
// Từng mẩu 64 KB rồi nghỉ một chút: mỗi lần gọi giữ khóa đọc của bản đồ bộ nhớ, để lâu thì VirtualAlloc và lỗi trang của game phải chờ.
// Cũng vì khóa ấy mà luồng này KHÔNG hạ độ ưu tiên: bị cướp nhân giữa lúc đang giữ khóa thì game chờ còn lâu hơn.
// Nghỉ là phần bắt buộc: gọi liền tù tì thì người đang chờ khóa ghi (mmap, munmap của game) bị vượt mặt mãi, đo được trung bình 11 ms mỗi lần; nghỉ 60 µs còn 0,07 ms.
static void breathe(long us) { struct timespec d = { 0, us * 1000 }; nanosleep(&d, NULL); if (opt_on(OPT_MEM_FRAME)) ram_yield(); }
static bool page_out(u64 at, u64 size) {
    enum { BIT = 64 << 10 };
    for (u64 o = 0; o < size; o += BIT) { if (madvise((void *)(at + o), size - o < BIT ? size - o : BIT, MADV_PAGEOUT) && errno == EINVAL) return false; breathe(60); }
    return true;
}
static void cold_map(void) { // liệt kê các ô 2 MB nằm trọn trong vùng nhớ riêng đọc ghi được, giữ lại hiểu biết cũ
    FILE *f = fopen("/proc/self/maps", "re"); char l[512]; Chunk *n = NULL; u32 k = 0, cap = 0, o = 0;
    if (!f) return;
    while (fgets(l, sizeof l, f)) {
        unsigned long long a, e, ino; char perm[8]; int used = 0;
        if (sscanf(l, "%llx-%llx %7s %*x %*s %llu%n", &a, &e, perm, &ino, &used) != 4 || ino || strncmp(perm, "rw-p", 4)) continue;
        const char *name = l + used; while (*name == ' ') name++;
        if (*name == '/' || !strncmp(name, "[stack", 6)) continue;
        for (u64 c = (a + CHUNK - 1) & ~(u64)(CHUNK - 1); c + CHUNK <= e && k < 65536; c += CHUNK) {
            if (k == cap) { Chunk *m = realloc(n, (cap = cap ? cap * 2 : 1024) * sizeof *m); if (!m) { free(n); fclose(f); return; } n = m; }
            while (o < chunk_n && chunks[o].at < c) o++;
            n[k++] = o < chunk_n && chunks[o].at == c ? chunks[o] : (Chunk){ .at = c };
        }
    }
    fclose(f); free(chunks); chunks = n; chunk_n = k;
    if (opt_on(OPT_RAM_AUDIT)) ram_chunk_alloc = cap * sizeof *n;
}
static int colder(const void *a, const void *b) { const Chunk *x = &chunks[*(const u32 *)a], *y = &chunks[*(const u32 *)b]; return x->quiet != y->quiet ? y->quiet - x->quiet : x->back != y->back ? x->back - y->back : y->pres - x->pres; }
// Kéo trước theo nhóm: các ô bị đẩy ra cùng đợt thường là đồ của cùng một cảnh, nên một vài ô bị kéo về dồn dập thì kéo nốt cả đợt ở luồng này, game chỉ còn lỗi trang nhỏ.
// Dùng POPULATE_READ chứ không WILLNEED: WILLNEED chỉ đưa vào bộ đệm swap, mà máy đang cạn thì chính các trang ấy (và phần còn sót lại của cảnh này, đang nằm cuối hàng) bị đuổi trước khi game đụng tới.
// Cứ tám ô chừa một ô làm đối chứng: hai giây sau ô ấy có tự về không, đó là tỉ lệ đoán trúng thật. Trúng ít thì tự hạ suất.
enum { AHEAD_BIT = 128 << 10 };
static u64 ahead_cap = 64 << 20; static u32 ahead_beat, ahead_runs, ahead_seq; static u64 ahead_hit, ahead_all;
static bool chunk_look(int fd, const Chunk *c, u32 *pres, u32 *swp) {
    u64 pg = page(), per = CHUNK / pg, q[512]; *pres = *swp = 0;
    if (pread(fd, q, per * 8, (off_t)(c->at / pg * 8)) != (ssize_t)(per * 8)) return false;
    for (u64 j = 0; j < per; j++) { *pres += (u32)(q[j] >> 63); *swp += (u32)(q[j] >> 62 & 1); }
    return true;
}
static bool ahead_on(void) { static _Atomic int k = -1; int v = atomic_load_explicit(&k, memory_order_relaxed); if (v < 0) { const char *e = getenv("VIGIL_KEO"); v = e && *e == '1'; atomic_store(&k, v); } return v; } // đo trên máy có zram thì chưa thấy lợi (giờ CPU thêm 40%, quay lại cảnh chậm hơn): chỉ bật bằng tay để đo tiếp trên điện thoại
static void ahead_step(const RamInfo *s) {
    u64 pg = page(), per = CHUNK / pg; int fd = map_fd(); u32 hot[16], first[16], hn = 0;
    if (fd < 0 || per > 512 || !chunk_n) return;
    for (u32 i = 0; i < chunk_n; i++) { // ô nào đang bị kéo về
        Chunk *c = &chunks[i]; u32 pres, swp; if (c->swp < per / 32 || !chunk_look(fd, c, &pres, &swp)) continue;
        if (swp + per / 32 <= c->swp && pres >= c->pres + per / 32) {
            u32 k = 0; while (k < hn && hot[k] != c->group) k++;
            if (k < 16) { if (k == hn) hn++; hot[k] = c->group; first[k] = i; } // giữ ô cuối: game đi tới đâu thì kéo tiếp từ đó
        }
        c->pres = (u16)pres; c->swp = (u16)swp;
    }
    if (!hn) return;
    u64 room = s->avail / 4 < ahead_cap ? s->avail / 4 : ahead_cap; // chỉ khi máy có chỗ: đang cạn mà kéo thêm thì đuổi đúng thứ sắp cần (đo được lỗi trang gấp đôi, có lần bị máy giết vì hết RAM)
    if (room < 8 << 20) return;
    ahead_runs++; ahead_beat = beat;
    for (u32 k = 0; k < hn && room; k++) for (u32 z = 1; z <= chunk_n && room; z++) {
        Chunk *c = &chunks[(first[k] + z) % chunk_n]; if (c->group != hot[k] || !c->swp || c->ahead) continue;
        u64 b = c->swp * pg; if (b > room) b = room;
        c->ahead = true; c->had = c->pres;
        if (++ahead_seq % 8 == 0) continue;
        for (u64 o = 0; o < CHUNK; o += AHEAD_BIT) { if (madvise((void *)(c->at + o), AHEAD_BIT, 22)) madvise((void *)(c->at + o), AHEAD_BIT, MADV_WILLNEED); struct timespec d = { 0, 20000 }; nanosleep(&d, NULL); } // không chờ khe: game đang vấp đúng những trang này
        c->had = 0xffff; room -= b; cold_ahead += b;
        struct rusage r; if (!getrusage(RUSAGE_THREAD, &r)) atomic_store(&own_faults, (u64)r.ru_majflt);
    }
}
static void cold_step(const RamInfo *s, int level, i64 t) {
    static const u16 ask[4] = { 0, 64, 128, 256 }, wait_ms[4] = { 0, 4000, 2000, 1000 }, push_mb[4] = { 0, 16, 32, 64 };
    u64 pg = page(), per = CHUNK / pg, q[512]; int fd = map_fd();
    if (falling >= 8 << 20) fell_at = t;
    bool protect = opt_on(OPT_MEM_PROTECT) && ram_wave.quiet && !ram_wave.busy;
    if (!protect && (!fell_at || t - fell_at > 10000)) return;
    if (cold_dead || fd < 0 || pg > 4096 * 16 || s->swap_free < (s->swap_total / 16 > 32 << 20 ? s->swap_total / 16 : 32 << 20)) return;
    if (!cold_mapped || t - cold_mapped > 4000) { cold_map(); cold_mapped = t; }
    beat++;
    u32 asked = 0, ready = 0, *pick = malloc((chunk_n + 1) * 4); if (!pick) return;
    u64 cooled = 0;
    static u32 from; u32 wait = (u32)wait_ms[level] / 250;
    for (u32 z = 0; z < chunk_n; z++) {
        u32 i = (from + z) % chunk_n; Chunk *c = &chunks[i];
        if (pread(fd, q, per * 8, (off_t)(c->at / pg * 8)) != (ssize_t)(per * 8)) { c->pres = 0; continue; }
        u32 pres = 0, swp = 0; for (u64 j = 0; j < per; j++) { pres += (u32)(q[j] >> 63); swp += (u32)(q[j] >> 62 & 1); }
        u32 was = c->pres, gone = c->swp; c->pres = (u16)pres; c->swp = (u16)swp;
        if (swp > gone + per / 16) c->group = beat / 8 + 1; // hai giây một đợt, ai đẩy cũng vậy
        if (c->ahead && beat > ahead_beat + 8) { c->ahead = false; if (c->had != 0xffff) { ahead_all++; ahead_hit += pres > c->had + per / 16; } }
        if (c->out && pres > was + per / 16) { // đẩy nhầm: nhớ lấy, và kéo nốt phần còn lại về bằng luồng này cho game khỏi vấp từng trang
            c->out = false; c->quiet = c->probes = 0; if (c->back < 7) c->back++;
            c->next = beat + (40u << c->back); cold_back += (pres - was) * pg;
            if (swp && ahead_on()) atomic_store(&burst, true);
            continue;
        }
        if (c->probes && beat >= c->next) { // tới hạn xem các trang thăm dò
            bool hot = false;
            for (int j = 0; j < c->probes; j++) {
                u64 entry = q[c->probe[j]];
                hot |= protect ? !(entry >> 62 & 1) : (entry >> 63) != 0;
            }
            c->probes = 0;
            if (hot) { if (c->back < 7) c->back++; c->quiet = 0; c->next = beat + (16u << c->back); } else if (c->quiet < 255) c->quiet++;
        }
        // Hai lần trang thử vẫn ở swap. Hạ ưu tiên thu hồi của phần nóng bằng
        // cách đưa riêng ô nguội xuống cuối LRU, không ép nén cả ô.
        if (protect && c->quiet >= 2 && !c->probes && pres && !c->back &&
            cooled + CHUNK <= s->total / 1024 && !madvise((void *)c->at, CHUNK, MADV_COLD)) {
            cooled += CHUNK;
            c->quiet = 0;
            c->next = beat + wait;
            continue;
        }
        if (c->quiet >= 2 && pres) { pick[ready++] = i; }
        if (c->probes || pres < 8 || beat < c->next || asked >= ask[level]) continue;
        int want = c->quiet ? PROBES : 1; // ô chưa biết: một trang là đủ để biết nóng, và ô nóng chỉ mất đúng một lần kéo về
        for (int j = 0; j < want; j++) for (int tries = 0; tries < 16; tries++) {
            u32 p = (u32)(rnd() % per); if (!(q[p] >> 63)) continue;
            if (madvise((void *)(c->at + p * pg), pg, MADV_PAGEOUT)) { if (errno == EINVAL && !cold_out && !cold_probes) { cold_dead = true; free(pick); return; } break; } // nhân cũ hơn 5.4
            q[p] = 0; c->probe[c->probes++] = (u16)p; cold_probes++; break;
        }
        if (c->probes) { if (++asked % 8 == 0) breathe(60); c->next = beat + wait; from = i + 1; }
    }
    if (ahead_all >= 6) { ahead_cap = ahead_hit * 2 >= ahead_all ? (ahead_cap < 256 << 20 ? ahead_cap * 2 : ahead_cap) : ahead_hit * 4 < ahead_all && ahead_cap > 4 << 20 ? ahead_cap / 2 : ahead_cap; ahead_all = ahead_hit = 0; }
    // Đẩy: nguội lâu nhất trước, tới khi dư ra khỏi mức 1 hoặc hết suất của nhịp này. Chỉ khi RAM đang tụt: đứng yên ở mức thấp thì không ai xin thêm, đẩy ra chỉ tốn CPU nén (1,4 ms mỗi MB) mà không ai hưởng.
    u64 goal = gate_out(s, 1), need = s->avail < goal ? goal - s->avail : 0, room = (u64)push_mb[level] << 20, sent = 0, soon = (u64)(falling * 2);
    if (soon < 16 << 20) need = 0; else if (need > soon) need = soon;
    if (need > room) need = room;
    if (ready && need && (!protect || (opt_on(OPT_MEM_COLD) && atomic_load(&level_now)))) {
        qsort(pick, ready, 4, colder);
        for (u32 i = 0; i < ready && sent < need; i++) {
            Chunk *c = &chunks[pick[i]]; u64 b = c->pres * pg;
            if (!page_out(c->at, CHUNK)) break;
            u64 left = ram_present(c->at, CHUNK); u64 went = b > left ? b - left : 0;
            c->pres = (u16)(left / pg); c->out = true; c->probes = 0; sent += went;
            if (!went) { c->quiet = 0; c->next = beat + 240; c->out = false; } // máy không nhận: khóa trang, dùng chung, hết swap
        }
        cold_out += sent; if (sent) opt_count(OPT_MEM_COLD, sent);
    }
    free(pick);
}

// ======== luồng nền ========

// Các làn có thể hoàn tất trái thứ tự nộp.
static int by_start(const void *a, const void *b) {
    u64 x = ((const GpuSpan *)a)->start, y = ((const GpuSpan *)b)->start;
    return (x > y) - (x < y);
}
u64 timing_union(GpuSpan *s, int n) {
    qsort(s, (size_t)n, sizeof *s, by_start);
    u64 total = 0, end = 0;
    for (int k = 0; k < n; k++) {
        u64 a = s[k].start > end ? s[k].start : end;
        if (s[k].end > a) { total += s[k].end - a; end = s[k].end; }
    }
    return total;
}
static pthread_mutex_t timing_mu = PTHREAD_MUTEX_INITIALIZER;
static u64 measured[4], cpu_frames, gpu_frames;
static _Thread_local u64 waited, last_wall, last_cpu;
void timing_wait(u64 ns) { if (atomic_load_explicit(&ram_stats, memory_order_relaxed)) waited += ns; }
void timing_gpu(u64 ns) {
    pthread_mutex_lock(&timing_mu);
    measured[0] += ns; gpu_frames++;
    pthread_mutex_unlock(&timing_mu);
}
static u64 clock_ns(clockid_t id) {
    struct timespec t;
    if (clock_gettime(id, &t)) return 0;
    return (u64)t.tv_sec * 1000000000 + t.tv_nsec;
}
void timing_present(void) {
    if (!atomic_load_explicit(&ram_stats, memory_order_relaxed)) return;
    u64 t = clock_ns(CLOCK_MONOTONIC), c = clock_ns(CLOCK_THREAD_CPUTIME_ID);
    if (last_wall && last_cpu && t > last_wall && c >= last_cpu) {
        u64 span = t - last_wall, busy = c - last_cpu;
        if (busy > span) busy = span;
        pthread_mutex_lock(&timing_mu);
        measured[1] += busy; measured[2] += span - busy; measured[3] += waited;
        cpu_frames++;
        pthread_mutex_unlock(&timing_mu);
    }
    last_cpu = c; last_wall = t; waited = 0;
}
void timing_read(double out[4]) {
    pthread_mutex_lock(&timing_mu);
    for (int k = 0; k < 4; k++) {
        u64 n = k ? cpu_frames : gpu_frames;
        out[k] = n ? (double)measured[k] / (1e6 * n) : -1.;
        measured[k] = 0;
    }
    cpu_frames = gpu_frames = 0;
    pthread_mutex_unlock(&timing_mu);
}
extern void dvk_buffer_report(FILE *) __attribute__((weak));
extern void d12_detail(FILE *) __attribute__((weak));
extern void load_report(FILE *) __attribute__((weak));
extern void bc_file_report(FILE *) __attribute__((weak));
void ram_detail(FILE *out) {
    if (dvk_buffer_report) dvk_buffer_report(out);
    if (d12_detail) d12_detail(out);
    if (bc_file_report) bc_file_report(out);
}
void ram_line(FILE *out) {
    static const char *names[] = { "image","buffer","upload","target","free","pending","bc","cmd","pipeline","odia","heap","jit","mapped","shader","cmd_pools_n","pipelines_n" };
    _Static_assert(sizeof names / sizeof *names == LOG_COUNT, "ram");
    RamInfo r; ram_info(&r);
    char status[4096] = {0}, line[2048];
    slurp("/proc/self/status", status, sizeof status);
    int n = snprintf(line, sizeof line, "RAM bytes MemAvailable=%llu RssAnon=%llu RssFile=%llu VmSwap=%llu",
        (unsigned long long)r.avail, (unsigned long long)r.anon, (unsigned long long)(field(status,"RssFile") << 10), (unsigned long long)r.swap);
    i64 pending = 0, peak = 0;
    for (int k = 0; k < LOG_COUNT && n >= 0 && (size_t)n < sizeof line; k++) {
        if ((k == LOG_CMD || k == LOG_PIPE) && !atomic_load(&ram_driver)) {
            n += snprintf(line+n, sizeof line-n, " %s=NA", names[k]);
            continue;
        }
        i64 bytes = atomic_load(&live[k]), top = atomic_load(&high[k]);
        if (k == LOG_PENDING) { pending = bytes; peak = top; }
        n += snprintf(line+n, sizeof line-n, " %s=%lld/%lld", names[k], (long long)bytes, (long long)top);
    }
    if (opt_on(OPT_MEM_DYNAMIC)) {
        for (int i = 0; i < Z_COUNT && n >= 0 && (size_t)n < sizeof line; i++) {
            RamZone *z = &ram_zones[i];
            n += snprintf(line+n, sizeof line-n, " %s=%llu/%llu/%llu/%llu", z->name,
                (unsigned long long)atomic_load(&z->held), (unsigned long long)atomic_load(&z->used),
                (unsigned long long)atomic_load(&z->peak), (unsigned long long)ram_max(i));
        }
    }
    fprintf(out, "%s pending_MiB=%.4f/%.4f\n", line,
        (double)pending/1048576., (double)peak/1048576.);
}
extern void dxgi_budget_poll(void) __attribute__((weak));
static void *ram_main(void *unused) {
    if (opt_on(OPT_MEM_ECO)) ram_background_cpu();
    extern void role_background(void) __attribute__((weak)); if (role_background) role_background();
    (void)unused;
    prctl(PR_SET_NAME, "vg-ram"); tidier = true;
    prctl(PR_SET_TIMERSLACK, 1000ul); // các lần nghỉ giữa hai miếng chỉ vài chục µs
    i64 load_at = now_ms() + 1000;
    i64 report = 0, trimmed = 0, tidied = now_ms(), had_at = 0; u64 had = 0;
    for (;;) {
        RamInfo s; u32 b = atomic_load(&bell);
        pthread_mutex_lock(&look_mu); look(&s); pthread_mutex_unlock(&look_mu);
        int level = atomic_load(&level_now); i64 t = now_ms();
        bool waves = opt_on(OPT_MEM_PREPARE) || opt_on(OPT_MEM_YIELD) || opt_on(OPT_MEM_PROTECT);
        if (waves || atomic_load(&ram_stats)) wave_tick(&s, t, atomic_load(&ram_stats));
        if (opt_on(OPT_MEM_DYNAMIC)) {
            atomic_store(&machine_ram, s.total);
            zone_tick(level, t);
        }
        if (ram_limit()) (void)ram_gpu();
        if (dxgi_budget_poll && (opt_on(OPT_MEM_ROOM) || ram_limit())) dxgi_budget_poll();
        if (atomic_load(&ram_stats) && t >= load_at && load_report) {
            load_report(stderr);
            do { load_at += 1000; } while (load_at <= t);
        }
        if (atomic_load(&ram_stats) && t >= report) {
            static i64 detail_at;
            ram_line(stderr);
            if (t >= detail_at) {
                ram_detail(stderr); page_report(stderr);
                detail_at = t + 10000;
            }
            report = t + 2000;
        }
        if (had && t - had_at >= 100) { double drop = had > s.avail ? (double)(had - s.avail) * 1000 / (double)(t - had_at) : 0; falling = drop > falling ? drop : falling * .7 + drop * .3; }
        bool sample = !had || t - had_at >= 100;
        if (opt_on(OPT_MEM_BACK) && t - tidied >= (level ? 1000 : 2000)) { tidied = t; tidy_run(level); }
        u64 out = gate_out(&s, 1);
        if (level && opt_on(OPT_MEM_TRIM) && t - trimmed >= (level == 1 ? 5000 : level == 2 ? 1000 : 250)) { trimmed = t; trim_run(level, s.avail < out ? out - s.avail : 16 << 20); }
        if ((level && opt_on(OPT_MEM_COLD) && !(opt_on(OPT_MEM_PROTECT) && ram_wave.busy)) ||
            (opt_on(OPT_MEM_PROTECT) && ram_wave.quiet))
            cold_step(&s, level ? level : 1, t);
        if (atomic_exchange(&burst, false) && opt_on(OPT_MEM_COLD) && ahead_on() &&
            !(opt_on(OPT_MEM_YIELD) && ram_wave.busy)) ahead_step(&s);
        if (opt_on(OPT_MEM_COLD) && ahead_on() && s.swap_total > s.swap_free) atomic_store(&watch_faults, true); // có thứ ở swap rồi thì mỗi khung mới cần đếm lỗi trang
        bool quick = s.avail + s.total / 20 < had; i64 ms = level || quick || waves ? 250 : 1000; /* RAM đang tụt nhanh thì đừng ngủ cả giây */ struct timespec d = { ms / 1000, ms % 1000 * 1000000 };
        if (atomic_load(&ram_stats) && load_report) {
            i64 left = load_at - now_ms();
            if (left < 1) left = 1;
            if (left < ms) d = (struct timespec){0, left * 1000000};
        }
        if (sample) { had = s.avail; had_at = t; }
        piece_done(now_ns());
        syscall(SYS_futex, &bell, FUTEX_WAIT_PRIVATE, b, &d, NULL, 0);
    }
    return NULL;
}
void ram_start(void) {
    if (atomic_exchange(&started, 1)) return;
    int e = errno; pthread_t p; pthread_attr_t a; pthread_attr_init(&a); pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED); pthread_attr_setstacksize(&a, 256 << 10);
    if (role_create(&p, &a, ram_main, NULL)) atomic_store(&started, 0); // không có luồng nền: ram_pressure tự xem khi được hỏi
    pthread_attr_destroy(&a); errno = e;
}
__attribute__((constructor)) static void ram_units(void) { opt_unit(OPT_MEM_COLD, "byte"); opt_unit(OPT_MEM_BACK, "byte"); opt_unit(OPT_MEM_TRIM, "byte"); opt_unit(OPT_MEM_HUGE, "byte"); }

void d12_ram_report(FILE *f) __attribute__((weak)); void dvk_driver_report(FILE *f) __attribute__((weak)); void bc_ram_report(FILE *f) __attribute__((weak)); // d3d_vk.c; bản thử không ghép phần đồ hoạ thì bỏ qua
extern void ram_jit_inventory(u64 *, u64 *) __attribute__((weak));
extern void ram_vm_inventory(u64 *, u64 *, u64 *, u64 *, int *) __attribute__((weak));
static void ram_inventory(FILE *f) {
    u64 lookup = 0, ras = 0, tables = 0, buffers = 0, scanned = 0, absent = 0;
    int complete = -1;
    if (ram_jit_inventory) ram_jit_inventory(&lookup, &ras);
    if (ram_vm_inventory) ram_vm_inventory(&tables, &buffers, &scanned, &absent, &complete);
    fprintf(f, "mem.keram bytes commit=%llu heap=%llu mapped=%llu jit=%llu lookup=%llu "
            "stack_guest=%llu ras_map=%llu disk_tables=%llu buffers=%llu "
            "commit_scanned=%llu absent=%llu complete=%d\\n",
            (unsigned long long)ram_held(RAM_GAME), (unsigned long long)ram_held(RAM_HEAP),
            (unsigned long long)ram_held(RAM_FILE), (unsigned long long)ram_held(RAM_CODE),
            (unsigned long long)lookup, (unsigned long long)ram_held(RAM_STACK),
            (unsigned long long)ras, (unsigned long long)tables,
            (unsigned long long)(buffers + ram_chunk_alloc), (unsigned long long)scanned,
            (unsigned long long)absent, complete);
}
void ram_report(FILE *f) {
    if (opt_on(OPT_RAM_AUDIT)) ram_inventory(f);
    static const char *const name[RAM_KINDS] = { "vùng game tự xin", "heap", "ngăn xếp", "ảnh EXE, DLL", "tệp ánh xạ", "mã đã dịch", "ảnh đồ hoạ", "buffer đồ hoạ", "đệm tải lên", "shader", "phim, tiếng", "khác" };
    RamInfo i; ram_info(&i); const double M = 1048576.0;
    fprintf(f, "RAM: đang ở trong máy %.1f MB (riêng %.1f, tệp %.1f), ở swap %.1f MB, máy còn %.0f trên %.0f MB, mức áp lực %d, lỗi trang lớn %llu (%.0f mỗi giây lúc cuối)\n",
            (double)i.rss / M, (double)i.anon / M, (double)i.file / M, (double)i.swap / M, (double)i.avail / M, (double)i.total / M, atomic_load(&level_now), (unsigned long long)i.majflt, fault_rate);
    fprintf(f, "  đã khai:"); for (int k = 0; k < RAM_KINDS; k++) if (ram_held(k)) fprintf(f, " %s %.1f;", name[k], (double)ram_held(k) / M);
    fprintf(f, " (MB)\n"); if (dvk_driver_report) dvk_driver_report(f);
    page_report(f);
    if (bc_ram_report) bc_ram_report(f);
    if (d12_ram_report) d12_ram_report(f);
    if (cold_probes || cold_dead || ahead_runs) fprintf(f, "  mem.nguoi: %llu trang thăm dò, đẩy %.1f MB, bị kéo về %.1f MB, kéo trước %.1f MB trong %u đợt%s\n", (unsigned long long)cold_probes, (double)cold_out / M, (double)cold_back / M, (double)cold_ahead / M, ahead_runs, cold_dead ? ", nhân máy không hỗ trợ" : "");
    if (slot_pieces) fprintf(f, "  mem.khe: %llu miếng, lâu nhất %.0f µs, lấn ra ngoài khe %llu lần (tổng %.0f µs), làm lúc không có khe %llu, làm gấp %llu, chờ khe %llu lượt\n", (unsigned long long)slot_pieces, (double)slot_worst / 1000, (unsigned long long)slot_over, (double)slot_over_ns / 1000, (unsigned long long)slot_dole, (unsigned long long)slot_free, (unsigned long long)slot_waits);
    if (tidy_bytes) fprintf(f, "  mem.tra: trả %.1f MB ở luồng nền\n", (double)tidy_bytes / M);
    for (int k = 0; k < trim_n; k++) if (trims[k].calls) fprintf(f, "  dọn %s: %llu lần, %.1f MB\n", trims[k].name, (unsigned long long)trims[k].calls, (double)trims[k].bytes / M);
}
