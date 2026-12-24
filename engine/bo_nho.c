// Sổ RAM, mức áp lực, hàng dọn, và lớp mem.nguoi: đẩy đúng phần nguội ra swap trước khi máy phải tự chọn.
//
// Tìm phần nguội mà không khóa tiến trình: xóa bit "đã đụng" qua /proc/self/clear_refs phải giữ khóa ghi của cả bản đồ bộ nhớ
// (đo được 43 ms với 4 GB, game đứng hình chừng ấy), và smaps chỉ cho một con số cho cả vùng. Ở đây thăm dò từng ô 2 MB:
// đẩy MỘT trang của ô ra swap rồi vài giây sau xem nó đã bị kéo về chưa. Về rồi là ô nóng, lần sau hỏi thưa gấp đôi.
// Hai lượt liền không ai đụng thì cả ô là nguội, chờ tới lượt bị đẩy, nguội lâu nhất đi trước.
#include "bo_nho.h"
#include "toi_uu.h"
#include <errno.h>
#include <fcntl.h>
#include <linux/futex.h>
#include <pthread.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/resource.h>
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
static _Atomic u32 bell, started;
static i64 now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000ll + t.tv_nsec / 1000000; }
static u64 page(void) { static u64 p; if (!p) p = (u64)sysconf(_SC_PAGESIZE); return p; }

void ram_add(int kind, i64 bytes) {
    atomic_fetch_add_explicit(&held[kind], bytes, memory_order_relaxed);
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
u64 ram_present(u64 at, u64 size) { return pages_in(at, size, 1ull << 63); }
u64 ram_used(u64 at, u64 size) { return pages_in(at, size, 3ull << 62); }
static bool inside(u64 *at, u64 *size) { u64 pg = page(), a = (*at + pg - 1) & ~(pg - 1), e = (*at + *size) & ~(pg - 1); if (e <= a) return false; *at = a; *size = e - a; return true; }
void ram_cool(u64 at, u64 size) { if (inside(&at, &size)) { int e = errno; madvise((void *)at, size, MADV_COLD); errno = e; } }

// ======== mức áp lực ========

// Ngưỡng theo phần nghìn RAM còn dùng được, có trần để máy nhiều RAM không báo động sớm vô ích
static const struct { u16 part; u16 cap_mb; } gate[4] = { { 0, 0 }, { 120, 2048 }, { 70, 1200 }, { 40, 700 } };
static u64 gate_at(const RamInfo *s, int l) { u64 v = s->total / 1000 * gate[l].part, cap = (u64)gate[l].cap_mb << 20; return v < cap ? v : cap; }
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

// ======== hàng dọn ========

typedef struct { const char *name; int cost; RamTrim fn; void *who; u64 calls, bytes; } Trimmer;
static Trimmer trims[64]; static int trim_n; static pthread_mutex_t trim_mu = PTHREAD_MUTEX_INITIALIZER;
static u64 (*tidies[8])(int); static int tidy_n; static u64 tidy_bytes;
void ram_trimmer(const char *name, int cost, RamTrim fn, void *who) {
    pthread_mutex_lock(&trim_mu);
    if (!fn) { int k = 0; for (int i = 0; i < trim_n; i++) if (trims[i].who != who || (name && strcmp(name, trims[i].name))) trims[k++] = trims[i]; trim_n = k; }
    else if (trim_n < 64) { int i = trim_n++; for (; i && trims[i - 1].cost > cost; i--) trims[i] = trims[i - 1]; trims[i] = (Trimmer){ name, cost, fn, who, 0, 0 }; }
    pthread_mutex_unlock(&trim_mu);
}
void ram_tidy(u64 (*fn)(int)) { pthread_mutex_lock(&trim_mu); bool have = false; for (int i = 0; i < tidy_n; i++) have |= tidies[i] == fn; if (!have && tidy_n < 8) tidies[tidy_n++] = fn; pthread_mutex_unlock(&trim_mu); }
static u64 trim_run(int level, u64 need) {
    u64 got = 0;
    pthread_mutex_lock(&trim_mu);
    for (int i = 0; i < trim_n && got < need; i++) { u64 b = trims[i].fn(level, trims[i].who); trims[i].calls++; trims[i].bytes += b; got += b; opt_count(OPT_MEM_TRIM, b); }
    pthread_mutex_unlock(&trim_mu);
    return got;
}
static void tidy_run(int level) {
    pthread_mutex_lock(&trim_mu);
    for (int i = 0; i < tidy_n; i++) { u64 b = tidies[i](level); tidy_bytes += b; if (b) opt_count(OPT_MEM_BACK, b); }
    pthread_mutex_unlock(&trim_mu);
}

// ======== mem.nguoi ========

enum { CHUNK = 2 << 20, PROBES = 4 };
typedef struct { u64 at; u32 next; u16 pres, swp; u16 probe[PROBES]; u8 probes, quiet, back; bool out; } Chunk; // next: nhịp được hỏi lại. back: số lần đoán sai, mỗi lần chờ gấp đôi
static Chunk *chunks; static u32 chunk_n; // chỉ luồng nền đụng
static u32 beat; static u64 cold_out, cold_back, cold_ahead, cold_probes; static i64 cold_mapped; static bool cold_dead;
static u64 rnd(void) { static u64 s = 0x9E3779B97F4A7C15ull; s ^= s << 13; s ^= s >> 7; return s ^= s << 17; }
// Từng mẩu 64 KB rồi nghỉ một chút: mỗi lần gọi giữ khóa đọc của bản đồ bộ nhớ, để lâu thì VirtualAlloc và lỗi trang của game phải chờ.
// Cũng vì khóa ấy mà luồng này KHÔNG hạ độ ưu tiên: bị cướp nhân giữa lúc đang giữ khóa thì game chờ còn lâu hơn.
static void breathe(long us) { struct timespec d = { 0, us * 1000 }; nanosleep(&d, NULL); }
static bool page_out(u64 at, u64 size) {
    enum { BIT = 64 << 10 };
    for (u64 o = 0; o < size; o += BIT) { if (madvise((void *)(at + o), size - o < BIT ? size - o : BIT, MADV_PAGEOUT) && errno == EINVAL) return false; breathe(150); }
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
}
static int colder(const void *a, const void *b) { const Chunk *x = &chunks[*(const u32 *)a], *y = &chunks[*(const u32 *)b]; return x->quiet != y->quiet ? y->quiet - x->quiet : x->back != y->back ? x->back - y->back : y->pres - x->pres; }
static void cold_step(const RamInfo *s, int level, i64 t) {
    static const u16 ask[4] = { 0, 64, 128, 256 }, wait_ms[4] = { 0, 4000, 2000, 1000 }, push_mb[4] = { 0, 16, 32, 64 };
    u64 pg = page(), per = CHUNK / pg, q[512]; int fd = map_fd();
    if (cold_dead || fd < 0 || pg > 4096 * 16 || s->swap_free < (s->swap_total / 16 > 32 << 20 ? s->swap_total / 16 : 32 << 20)) return;
    if (!cold_mapped || t - cold_mapped > 4000) { cold_map(); cold_mapped = t; }
    beat++;
    u32 asked = 0, ready = 0, *pick = malloc((chunk_n + 1) * 4); if (!pick) return;
    static u32 from; u32 wait = (u32)wait_ms[level] / 250;
    for (u32 z = 0; z < chunk_n; z++) {
        u32 i = (from + z) % chunk_n; Chunk *c = &chunks[i];
        if (pread(fd, q, per * 8, (off_t)(c->at / pg * 8)) != (ssize_t)(per * 8)) { c->pres = 0; continue; }
        u32 pres = 0, swp = 0; for (u64 j = 0; j < per; j++) { pres += (u32)(q[j] >> 63); swp += (u32)(q[j] >> 62 & 1); }
        u32 was = c->pres; c->pres = (u16)pres; c->swp = (u16)swp;
        if (c->out && pres > was + per / 16) { // đẩy nhầm: nhớ lấy, và kéo nốt phần còn lại về bằng luồng này cho game khỏi vấp từng trang
            c->out = false; c->quiet = c->probes = 0; if (c->back < 7) c->back++;
            c->next = beat + (40u << c->back); cold_back += (pres - was) * pg;
            if (swp && pres * 4 > per && s->avail > (u64)swp * pg * 4) { madvise((void *)c->at, CHUNK, MADV_WILLNEED); cold_ahead += swp * pg; }
            continue;
        }
        if (!c->out && was && swp > 8 && pres > was + per / 8 && s->avail > (u64)swp * pg * 4) { madvise((void *)c->at, CHUNK, MADV_WILLNEED); cold_ahead += swp * pg; } // máy tự đẩy ra, nay bị kéo về dồn dập
        if (c->probes && beat >= c->next) { // tới hạn xem các trang thăm dò
            bool hot = false; for (int j = 0; j < c->probes; j++) hot |= q[c->probe[j]] >> 63;
            c->probes = 0;
            if (hot) { if (c->back < 7) c->back++; c->quiet = 0; c->next = beat + (16u << c->back); } else if (c->quiet < 255) c->quiet++;
        }
        if (c->quiet >= 2 && pres) { pick[ready++] = i; }
        if (c->probes || pres < 8 || beat < c->next || asked >= ask[level]) continue;
        int want = c->quiet ? PROBES : 1; // ô chưa biết: một trang là đủ để biết nóng, và ô nóng chỉ mất đúng một lần kéo về
        for (int j = 0; j < want; j++) for (int tries = 0; tries < 16; tries++) {
            u32 p = (u32)(rnd() % per); if (!(q[p] >> 63)) continue;
            if (madvise((void *)(c->at + p * pg), pg, MADV_PAGEOUT)) { if (errno == EINVAL && !cold_out && !cold_probes) { cold_dead = true; free(pick); return; } break; } // nhân cũ hơn 5.4
            q[p] = 0; c->probe[c->probes++] = (u16)p; cold_probes++; break;
        }
        if (c->probes) { if (++asked % 16 == 0) breathe(150); c->next = beat + wait; from = i + 1; }
    }
    // Đẩy: nguội lâu nhất trước, tới khi dư ra khỏi mức 1 hoặc hết suất của nhịp này
    u64 goal = gate_out(s, 1), need = s->avail < goal ? goal - s->avail : 0, room = (u64)push_mb[level] << 20, sent = 0;
    if (need > room) need = room;
    if (ready && need) {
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

static void *ram_main(void *unused) {
    (void)unused;
    prctl(PR_SET_NAME, "vg-ram");
    i64 trimmed = 0, tidied = now_ms(); u64 had = 0;
    for (;;) {
        RamInfo s; u32 b = atomic_load(&bell);
        pthread_mutex_lock(&look_mu); look(&s); pthread_mutex_unlock(&look_mu);
        int level = atomic_load(&level_now); i64 t = now_ms();
        if (opt_on(OPT_MEM_BACK) && t - tidied >= (level ? 1000 : 2000)) { tidied = t; tidy_run(level); }
        u64 out = gate_out(&s, 1);
        if (level && opt_on(OPT_MEM_TRIM) && t - trimmed >= (level == 1 ? 5000 : level == 2 ? 1000 : 250)) { trimmed = t; trim_run(level, s.avail < out ? out - s.avail : 16 << 20); }
        if (level && opt_on(OPT_MEM_COLD)) cold_step(&s, level, t);
        bool falling = s.avail + s.total / 20 < had; had = s.avail; i64 ms = level || falling ? 250 : 1000; /* RAM đang tụt nhanh thì đừng ngủ cả giây */ struct timespec d = { ms / 1000, ms % 1000 * 1000000 };
        syscall(SYS_futex, &bell, FUTEX_WAIT_PRIVATE, b, &d, NULL, 0);
    }
    return NULL;
}
void ram_start(void) {
    if (atomic_exchange(&started, 1)) return;
    int e = errno; pthread_t p; pthread_attr_t a; pthread_attr_init(&a); pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED); pthread_attr_setstacksize(&a, 256 << 10);
    if (pthread_create(&p, &a, ram_main, NULL)) atomic_store(&started, 0); // không có luồng nền: ram_pressure tự xem khi được hỏi
    pthread_attr_destroy(&a); errno = e;
}
__attribute__((constructor)) static void ram_units(void) { opt_unit(OPT_MEM_COLD, "byte"); opt_unit(OPT_MEM_BACK, "byte"); opt_unit(OPT_MEM_TRIM, "byte"); }

void ram_report(FILE *f) {
    static const char *const name[RAM_KINDS] = { "vùng game tự xin", "heap", "ngăn xếp", "ảnh EXE, DLL", "tệp ánh xạ", "mã đã dịch", "ảnh đồ hoạ", "buffer đồ hoạ", "đệm tải lên", "shader", "phim, tiếng", "khác" };
    RamInfo i; ram_info(&i); const double M = 1048576.0;
    fprintf(f, "RAM: đang ở trong máy %.1f MB (riêng %.1f, tệp %.1f), ở swap %.1f MB, máy còn %.0f trên %.0f MB, mức áp lực %d, lỗi trang lớn %llu (%.0f mỗi giây lúc cuối)\n",
            (double)i.rss / M, (double)i.anon / M, (double)i.file / M, (double)i.swap / M, (double)i.avail / M, (double)i.total / M, atomic_load(&level_now), (unsigned long long)i.majflt, fault_rate);
    fprintf(f, "  đã khai:"); for (int k = 0; k < RAM_KINDS; k++) if (ram_held(k)) fprintf(f, " %s %.1f;", name[k], (double)ram_held(k) / M);
    fprintf(f, " (MB)\n");
    if (cold_probes || cold_dead) fprintf(f, "  mem.nguoi: %llu trang thăm dò, đẩy %.1f MB, bị kéo về %.1f MB, kéo trước %.1f MB%s\n", (unsigned long long)cold_probes, (double)cold_out / M, (double)cold_back / M, (double)cold_ahead / M, cold_dead ? ", nhân máy không hỗ trợ" : "");
    if (tidy_bytes) fprintf(f, "  mem.tra: trả %.1f MB ở luồng nền\n", (double)tidy_bytes / M);
    for (int k = 0; k < trim_n; k++) if (trims[k].calls) fprintf(f, "  dọn %s: %llu lần, %.1f MB\n", trims[k].name, (unsigned long long)trims[k].calls, (double)trims[k].bytes / M);
}
