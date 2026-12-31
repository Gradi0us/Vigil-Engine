#include "toi_uu.h"
// Dùng chung danh sách tệp dịch hiện có của engine và Android.
#include "opt_auto.c"
#include "canh.c"
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/syscall.h>
#include <unistd.h>

#include "frame_log.h"
_Atomic u64 fl_counts[CPU_FRAMELOG_COUNT], fl_mouse_at, fl_present_at, fl_serial;
_Thread_local u64 fl_sync, fl_jit, fl_blocks;
#include "frame_locks.h"
_Thread_local FlBuild fl_build;
_Thread_local u64 fl_d3d_start;
_Thread_local u64 fl_local[CPU_FRAMELOG_COUNT];
_Thread_local _Atomic u64 fl_signals, fl_signal_ns;
_Atomic u64 tap_frames, tap_reads;

CsSample *cs_samples;
bool lock_release, lock_trace;
_Atomic u32 lock_serial;
bool measure_wait12;
_Atomic u64 jit_reasons[JR_COUNT];
_Atomic u64 wait_reasons[WR_COUNT];
typedef struct { const char *name, *what; u8 def, live; } Info;
static const Info info[OPT_COUNT] = {
#define X(id, name, def, live, what) { name, what, def, live },
    OPTS(X)
#undef X
};
_Atomic u8 vg_opt[OPT_COUNT] = {
#define X(id, name, def, live, what) def,
    OPTS(X)
#undef X
};
_Atomic u64 vg_opt_hits[OPT_COUNT], vg_opt_gain[OPT_COUNT];
static const char *unit[OPT_COUNT];
static u8 pinned[OPT_COUNT]; // 1: đặt bằng tệp, 2: đặt bằng VIGIL_OPT

int opt_find(const char *name) { for (int k = 0; k < OPT_COUNT; k++) if (!strcasecmp(info[k].name, name)) return k; return -1; }
void opt_unit(int id, const char *u) { unit[id] = u; }
bool opt_pinned(int id) { return pinned[id] != 0; }
void opt_info(int id, const char **name, bool *def, bool *live) { if (name) *name = info[id].name; if (def) *def = info[id].def; if (live) *live = info[id].live; }

// Mức "cao": mọi công tắc tăng tốc đang tắt sẵn vì tốn pin hay chưa đo đủ máy. Không cái nào đụng tới hình.
static const u8 fast[] = {
    OPT_SYNC_CORE, OPT_SYNC_ROLE, OPT_SYNC_BALANCE, OPT_SYNC_PARK, OPT_SYNC_BUFFER,
    // Worker grouping, library affinity and X15 spinning require explicit opt-in.
    OPT_SYNC_SHORT, OPT_SYNC_SPREAD, OPT_GPU_SAMPLE, OPT_GPU_CREW,
    OPT_IO_AHEAD, OPT_MEM_FILE, OPT_MEM_COLD, OPT_CPU_VEC, OPT_CPU_L3,
    OPT_CPU_LOCK, OPT_GPU_ASK, OPT_CPU_D3DGATE, OPT_GPU_NEAR, OPT_CPU_DIRECT,
    OPT_CPU_LIGHTLOCK, OPT_MEM_RETRY
};
static const u8 slow[] = { OPT_SYNC_PACE }; // mức "cao" tắt: giữ khung cho đều là bắt luồng chính của game ngủ, game nghẽn CPU thì mất hẳn chừng đó thời gian (đo: 16,9 -> 19,5 khung/giây)
bool opt_fast(int id) { for (size_t k = 0; k < sizeof fast; k++) if (fast[k] == id) return true; return false; }
bool opt_ready(int id) { return id >= 0 && id < OPT_COUNT; }
static void put(int k, u8 on, u8 who) { if (pinned[k] <= who) { vg_opt[k] = on; pinned[k] = who; } }
// Thiết lập đổi hình đứng ngoài các mức tối ưu.
_Atomic u8 image_level[IMAGE_COUNT] = { [IMAGE_TILE] = 100, [IMAGE_NPU] = IMAGE_NPU_DEFAULT };
static struct { const char *name; int limit; _Atomic u8 pinned; } images[] = {
#define X(id, name, maxval) [IMAGE_##id] = { name, maxval, 0 },
    IMAGE_SETTINGS(X)
#undef X
};
bool scene_enabled(void) {
    return image_level[IMAGE_TACHCANH] && image_level[IMAGE_OPTICS] >= 2 &&
           image_level[IMAGE_TILE] < 100;
}

SceneReport scene_present(SceneHistory *h, SceneImage back, int vw, int vh, const char *api) {
    int n = h->frame.n;
    ScenePlan p = scene_select(h,back,vw,vh,image_level[IMAGE_OPTICS],image_level[IMAGE_TILE]);
    p.reason = h->filtered && h->filtered == back.generation ? "đã phóng trước HUD" :
               p.reason ? p.reason : h->fallback ? h->fallback : "chưa có bản ghi nhỏ";
    h->filtered = 0;
    h->fallback = NULL;
    SceneSummary *s = &h->summary;
    scene_size_add(&h->counts,back.w,back.h);
    scene_tally(s,&h->counts,p.reason);
    h->counts = (SceneCounts){0};
    if (s->frames == 300) {
        SceneCounts *c = &s->total;
        char sizes[SCENE_SIZES*24+1] = {0};
        size_t at = 0;
        for (unsigned i = 0; i < c->sizes; i++)
            at += snprintf(sizes+at,sizeof sizes-at,"%s%ux%u",i ? "," : "",c->size[i].w,c->size[i].h);
        fprintf(stderr,"tachcanh %s frames=300 lists=%u draw=%u pass=%u targets=%s%s\n",
                api,c->lists,c->draws,c->passes,sizes,c->overflow ? ",..." : "");
        for (unsigned i = 0; i < s->used; i++)
            fprintf(stderr,"tachcanh %s frames=%u lists=%u draw=%u pass=%u reason=%s\n",
                    api,s->row[i].frames,s->row[i].lists,s->row[i].draws,s->row[i].passes,s->row[i].reason);
        *s = (SceneSummary){0};
    }
    if (h->samples < 9) h->samples++;
    else p.reason = NULL;
    return (SceneReport){p,back.w,back.h,n};
}

void scene_report(SceneReport r, const char *api) {
    fprintf(stderr,"tachcanh %s %ux%u draw=%d scene=%d post=%d hud=%d probe=%ux%u reason=%s\n",
            api,r.w,r.h,r.draws,r.plan.first,r.plan.post,r.plan.hud,r.plan.w,r.plan.h,r.plan.reason);
}

static bool set_level(const char *name, int level, u8 who) {
    for (int i = 0; i < IMAGE_COUNT; i++) if (!strcasecmp(name, images[i].name)) {
        if (level < 0 || level > images[i].limit || (i == IMAGE_TILE && !optics_ratio(level))) return false;
        if (i == IMAGE_FLUID && level == 1) return false; // Chưa có tự động.
        if (who >= images[i].pinned) {
            images[i].pinned = who;
            image_level[i] = (u8)level;
        }
        return true;
    }
    return false;
}
bool image_set(const char *name, int level) { return set_level(name, level, 2); }
static void apply(char *s, u8 who) {
    for (char *save, *p = strtok_r(s, ";, \t\r\n", &save); p; p = strtok_r(NULL, ";, \t\r\n", &save)) {
        if (!strcasecmp(p, "tat")) for (int i = 0; i < IMAGE_COUNT; i++) set_level(images[i].name, i == IMAGE_TILE ? 100 : 0, who);
        if (!strcasecmp(p, "tat") || !strcasecmp(p, "bat")) { for (int k = 0; k < OPT_COUNT; k++) if ((k != OPT_GPU_VRS && k != OPT_SYNC_SPREAD && k != OPT_API_ERRORS && k != OPT_SYNC_LIBRARY && k != OPT_SYNC_GROUP && k != OPT_SYNC_BALANCE && k != OPT_CPU_X15_SPIN && k != OPT_CPU_AHEAD_ENABLE && k != OPT_CPU_FRAMELOG && k != OPT_GPU_SMOOTH && k != OPT_GPU_CHEAP && k != OPT_GPU_ASTC && k != OPT_GPU_BC_COLD && k != OPT_GPU_BC_FILE && k != OPT_MEM_PAGES && k != OPT_MEM_LIMIT && k != OPT_MEM_PAGE && k != OPT_MEM_CACHE && !(k >= OPT_MEM_QUOTA && k <= OPT_MEM_STALE) && !(k >= OPT_MEM_PREPARE && k <= OPT_RAM_CLUSTER)) || p[0] == 't' || p[0] == 'T') put(k, p[0] == 'b' || p[0] == 'B', who); continue; }
        if (!strcasecmp(p, "cao")) { for (size_t k = 0; k < sizeof fast; k++) put(fast[k], true, who); for (size_t k = 0; k < sizeof slow; k++) put(slow[k], false, who); continue; }
        char *eq = strchr(p, '='); if (eq) *eq = 0;
        if (!strncasecmp(p, "hinh.", 5)) {
            const char *v = eq ? eq + 1 : "";
            size_t n = strspn(v, "0123456789");
            if (!n || n > 3 || v[n] || !set_level(p, atoi(v), who))
                fprintf(stderr, "vigil: giá trị không hợp lệ %s=%s\n", p, v);
            continue;
        }
        int k = opt_find(p);
        if (k < 0) fprintf(stderr, "vigil: không có công tắc \"%s\"\n", p); else if (k == OPT_CPU_FRAMELOG && eq && !strcmp(eq + 1, "2")) put(k, 2, who);
        else if (k == OPT_SYNC_BALANCE && !eq) put(k, 1, who);
        else if (k == OPT_GPU_ASTC || k == OPT_SYNC_BALANCE) {
            if (eq && eq[1] >= '0' && eq[1] <= '3' && !eq[2]) put(k, (u8)(eq[1] - '0'), who);
        } else put(k, !eq || atoi(eq + 1) != 0, who);
    }
}
int opt_ram_mb, opt_page_mb, opt_cache_mb;
static int memory_mb(const char *key, int id) {
    const char *v = getenv(key);
    if (!v || !*v) return 0;
    char *end;
    long n = strtol(v, &end, 10);
    if (*end || !n || n > 65536 || (n < 0 && !(id == OPT_MEM_PAGE && n == -1))) return 0;
    put(id, 1, 2);
    return (int)n;
}
__attribute__((constructor)) void opt_init(void) {
    const char *stats = getenv("VIGIL_DEM");
    measure_wait12 = stats && !strcmp(stats, "1");
    if (!cs_samples && stats && *stats && strcmp(stats, "0"))
        cs_samples = (calloc)(CS_BUCKETS + CS_PROBES, sizeof *cs_samples);
    lock_trace = cs_samples && stats && !strcmp(stats, "1");
    opt_unit(OPT_RAM_DUAL, "byte mã đã bỏ");
    opt_unit(OPT_RAM_POOL, "byte bảng đã giải phóng");
    opt_unit(OPT_RAM_ZERO, "byte trang 0 đã bỏ");
    opt_unit(OPT_RAM_IDLE, "byte đệm có trang trước khi bỏ");
    opt_unit(OPT_MEM_VK_BUDGET, "byte trả");
    opt_unit(OPT_MEM_BC_BACK, "byte lưu");
    opt_unit(OPT_MEM_RT_POOL, "byte dùng lỗ cũ");
    opt_unit(OPT_GPU_RT_LIST, "ảnh giới hạn view");
    opt_unit(OPT_MEM_VRAM_LOG, "lần đo");
    opt_unit(OPT_VRAM_HEAP, "byte chưa cấp lúc huỷ");
    opt_unit(OPT_VRAM_RUSH, "byte khối trả");
    opt_unit(OPT_VRAM_FENCE, "byte thu qua lượt kiểm tra sớm");
    opt_unit(OPT_VRAM_SPLIT, "lần đo");
    opt_unit(OPT_VRAM_STREAM, "byte BC đã chuyển sang tệp");
    opt_unit(OPT_VRAM_FINE, "byte chưa cấp lúc huỷ");
    opt_unit(OPT_VRAM_BATCH, "byte mảnh trả");
    opt_unit(OPT_MEM_UP_PATCH, "byte chép bớt");
    opt_unit(OPT_MEM_BC_MIP, "byte chưa cấp khi huỷ ảnh");
    opt_unit(OPT_MEM_BC_STAGE, "byte vùng tạm bớt cấp");
    opt_unit(OPT_MEM_VK_DROP, "byte trả sớm");
    opt_unit(OPT_MEM_VK_REUSE, "byte dùng lại");
    opt_unit(OPT_GPU_SCOPE, "trạng thái thu hẹp");
    opt_unit(OPT_GPU_FIXED_FMT, "ảnh bỏ mutable");
    opt_unit(OPT_SYNC_SHORT, "ns bớt yêu cầu ngủ");
    opt_unit(OPT_MEM_RETRY, "ms giãn lần quét");
    opt_unit(OPT_SYNC_SPREAD, "lượt chia luồng");
    opt_unit(OPT_GPU_VRS, "pipeline 2x2");
    opt_unit(OPT_SYNC_AUDIO, "mẫu thiếu");
    opt_unit(OPT_GPU_THREAD, "lệnh xếp hàng");
    opt_unit(OPT_GPU_EARLY, "buffer xếp hàng");
    static bool done;
    const char *e = getenv("VIGIL_OPT");
    if (done) return;
    opt_ram_mb = memory_mb("VIGIL_RAM_MB", OPT_MEM_LIMIT);
    opt_page_mb = memory_mb("VIGIL_PAGE_MB", OPT_MEM_PAGE);
    opt_cache_mb = memory_mb("VIGIL_PAGE_CACHE_MB", OPT_MEM_CACHE);
    if (opt_page_mb > 0 || (opt_ram_mb && opt_page_mb != -1)) put(OPT_MEM_CACHE, 1, 2);
    if (opt_on(OPT_MEM_CACHE) && opt_page_mb != -1)
        for (int k = OPT_MEM_QUOTA; k <= OPT_MEM_EARLY; k++) put(k, 1, 2);
    if (getenv("VIGIL_PAGE_GUARD_GB") || getenv("VIGIL_PAGE_MBPS")) put(OPT_MEM_QUOTA,1,2);
    const char *gpu = getenv("VG_GPU_PROFILE");
    if (!e && !gpu) return;
    done = true;
    char s[4096]; snprintf(s, sizeof s, "%s", e ? e : "");
    apply(s, 2);
    if (gpu && !strcmp(gpu, "compat")) {
        put(OPT_GPU_MERGE, 0, 2);
        put(OPT_GPU_LOAD, 0, 2);
        put(OPT_GPU_TILE, 0, 2);
        put(OPT_GPU_BARRIER, 0, 2);
    }
}
extern void role_refresh(void) __attribute__((weak));
void opt_live(char *line) { apply(line, 2); if (role_refresh) role_refresh(); }
void opt_load(const char *path) {
    FILE *f = fopen(path, "re");
    char s[512];
    while (f && fgets(s, sizeof s, f)) { char *c = strchr(s, '#'); if (c) *c = 0; apply(s, 1); }
    if (f) fclose(f);
    // Android truyền sẵn cỡ ảo. Tiến trình con giữ nguyên cỡ của cha.
    int mode = image_level[IMAGE_OPTICS], ratio = image_level[IMAGE_TILE];
    if (mode == 1) fprintf(stderr, "Vigil Optics: 100%% (thiếu thời gian GPU tin cậy)\n");
    if (mode < 2 || ratio == 100 || getenv("VIGIL_OPTICS_BASE")) return;
    int w = 1280, h = 720;
    const char *base = getenv("VIGIL_SCREEN");
    if (base && (sscanf(base, "%dx%d", &w, &h) != 2 || w < 160 || h < 120 || w > 8192 || h > 8192)) return;
    int x = optics_size(w, mode, ratio), y = optics_size(h, mode, ratio);
    if (x < 160 || y < 120) return;
    snprintf(s, sizeof s, "%dx%d", w, h);
    if (setenv("VIGIL_OPTICS_BASE", s, 1)) return;
    snprintf(s, sizeof s, "%dx%d", x, y);
    setenv("VIGIL_SCREEN", s, 1);
}

static int width(const char *s) { int n = 0; for (; *s; s++) n += (*s & 0xc0) != 0x80; return n; } // số chữ thật, vì printf canh cột theo byte
static void cell(FILE *f, const char *s, int w) { int pad = w - width(s); fprintf(f, "%s%*s", s, pad > 0 ? pad : 0, ""); }
#include "nhip_man.h"
#include <pthread.h>
static ManStats display_stats;
static pthread_mutex_t display_mu = PTHREAD_MUTEX_INITIALIZER;
void man_sample(u64 gap, u64 period) {
    pthread_mutex_lock(&display_mu);
    man_add(&display_stats, gap, period);
    pthread_mutex_unlock(&display_mu);
}
// Đồng bộ cách băm và độ dài dò với sample_enter trong jit.c. Ô cuối gom lượt tràn.
void cs_sample(u64 addr, int field) {
    CsSample *q = cs_samples + (((addr ^ (addr >> 17)) >> 3) & (CS_BUCKETS - 1));
    for (int i = 0; i < CS_PROBES; i++, q++) {
        u64 key = atomic_load_explicit(&q->key, memory_order_relaxed);
        if (!key && atomic_compare_exchange_strong_explicit(&q->key, &key, addr, memory_order_relaxed, memory_order_relaxed)) break;
        if (key == addr) break;
        if (i == CS_PROBES - 1) { q = cs_samples + CS_BUCKETS + CS_PROBES - 1; break; }
    }
    atomic_fetch_add_explicit(&q->calls, 1, memory_order_relaxed);
    if (field) atomic_fetch_add_explicit(field == 1 ? &q->busy : &q->nested, 1, memory_order_relaxed);
}
static void cs_summary(FILE *f) {
    unsigned long long calls = 0, busy = 0, nested = 0, top = 0, key = 0;
    unsigned keys = 0;
    for (int i = 0; i < CS_BUCKETS + CS_PROBES; i++) {
        CsSample *q = cs_samples + i;
        u64 n = q->calls;
        calls += n; busy += q->busy; nested += q->nested;
        if (!q->key) continue;
        keys++;
        if (n > top) { top = n; key = q->key; }
    }
    fprintf(f, "CS Enter calls=%llu busy=%llu nested=%llu keys=%u top=%llx hits=%llu overflow=%llu\n",
            calls, busy, nested, keys, key, top, (unsigned long long)cs_samples[CS_BUCKETS + CS_PROBES - 1].calls);
    if (lock_trace && lock_sites) lock_sites(f, key);
}
_Atomic u64 jit_ticks[JT_COUNT], jit_freq, jit_frames;
void opt_counters(FILE *f) { // bộ đếm khoá, chờ và tra mã; chỉ có khi VIGIL_DEM=1
    if (cs_samples) {
        cs_summary(f);
        static const char *const label[JR_COUNT] = {
            "hash_hit", "look_collision", "built_by_peer", "build", "restore", "no_room",
            "drop_range", "evict", "flush", "probe", "no_index", "no_entry", "bad_record",
            "unreadable", "source_changed", "worker", "vm_page", "denied", "hash_before", "hash_after", "page_reuse", "cluster"
        };
        static const char *const reasons[WR_COUNT] = {
            "futex_wait", "eagain", "wake_calls", "wake_zero", "woken", "cv", "address", "yield", "pause", "nap", "wake_skip"
        };
        fputs("WAIT", f);
        for (int i = 0; i < WR_COUNT; i++) fprintf(f, " %s=%llu", reasons[i], (unsigned long long)wait_reasons[i]);
        fputc('\n', f);
        u64 freq = atomic_load(&jit_freq), frames = atomic_load(&jit_frames);
        if (freq) {
            double scale = 1000.0 / (double)freq / (double)(frames ? frames : 1);
            fprintf(f, "JIT_MAIN frames=%llu %s build=%.6f restore=%.6f clear=%.6f link=%.6f\n",
                (unsigned long long)frames, frames ? "ms/frame" : "ms",
                (double)jit_ticks[JT_BUILD] * scale, (double)jit_ticks[JT_RESTORE] * scale,
                (double)jit_ticks[JT_CLEAR] * scale, (double)jit_ticks[JT_LINK] * scale);
        }
        fputs("JIT", f);
        for (int i = 0; i < JR_COUNT; i++) fprintf(f, " %s=%llu", label[i], (unsigned long long)jit_reasons[i]);
        fputc('\n', f);
    }
}
_Atomic u64 cpu_ahead_wasted;
void cpu_ahead_report(FILE *f) {
    if (!opt_on(OPT_CPU_AHEAD_ENABLE)) return;
    u64 used = atomic_load(&vg_opt_gain[OPT_CPU_AHEAD_ENABLE]);
    u64 wasted = atomic_load(&cpu_ahead_wasted);
    u64 made = atomic_load(&vg_opt_hits[OPT_CPU_AHEAD_ENABLE]);
    fprintf(f, "CPU_AHEAD total=%llu used=%llu wasted=%llu pending=%llu\n",
        (unsigned long long)made, (unsigned long long)used, (unsigned long long)wasted,
        (unsigned long long)(made - used - wasted));
}
void opt_report(FILE *f) {
    cpu_ahead_report(f);
    opt_counters(f);
    if (opt_on(OPT_SYNC_MAN)) {
        pthread_mutex_lock(&display_mu);
        ManStats s = display_stats;
        pthread_mutex_unlock(&display_mu);
        if (s.n) fprintf(f, "nhip.man: p50 %.3f p95 %.3f p99 %.3f ms, lặp ước tính %llu (%llu khoảng)\n",
            man_pct(&s, 50) / 1e6, man_pct(&s, 95) / 1e6, man_pct(&s, 99) / 1e6,
            (unsigned long long)s.repeats, (unsigned long long)s.n);
    }
    cell(f, "công tắc", 15); cell(f, "", 5); cell(f, "số lần", 14); cell(f, "tiết kiệm", 24); fprintf(f, "việc làm\n");
    for (int k = 0; k < OPT_COUNT; k++) {
        char gain[48] = "-", hits[24];
        if (k == OPT_GPU_AREA && vg_opt_hits[k]) snprintf(gain, sizeof gain, "%.2f%% trung bình", (double)vg_opt_gain[k] / (100.0 * vg_opt_hits[k]));
        else if (vg_opt_gain[k]) snprintf(gain, sizeof gain, "%llu %s", (unsigned long long)vg_opt_gain[k], unit[k] ? unit[k] : "");
        snprintf(hits, sizeof hits, "%llu", (unsigned long long)vg_opt_hits[k]);
        cell(f, info[k].name, 15); cell(f, k == OPT_GPU_ASTC ? (const char *[]){"tắt", "nhẹ", "vừa", "mạnh"}[opt_compression()] : vg_opt[k] ? "bật" : "tắt", 5); cell(f, hits, 14); cell(f, gain, 24);
        fprintf(f, "%s%s\n", info[k].what, pinned[k] == 2 ? " (đặt tay)" : pinned[k] ? " (đặt trong tệp)" : "");
    }
}

// ---- cửa API không rào (toi_uu.h) ----
bool gate_light;
void gate_init(void) {
    bool gate = opt_on(OPT_CPU_GATE), release = opt_on(OPT_CPU_UNLOCK);
    bool registered = (gate || release) && !syscall(SYS_membarrier, 16, 0, 0);
    gate_light = gate && registered;
    lock_release = release && registered && !syscall(SYS_membarrier, 8, 0, 0);
    if (release && !lock_release) {
        atomic_store(&vg_opt[OPT_CPU_UNLOCK], 0);
        fputs("vigil: tắt cpu.nhakhoa vì thiếu membarrier PRIVATE_EXPEDITED\n", stderr);
    }
}
void stop_fence(void) { // mọi luồng của tiến trình đều qua một rào chắn đầy đủ trước khi hàm này về
    atomic_thread_fence(memory_order_seq_cst);
    if (gate_light && syscall(SYS_membarrier, 8, 0, 0)) { perror("vigil: membarrier"); abort(); } // MEMBARRIER_CMD_PRIVATE_EXPEDITED: đã đăng ký thì không hỏng được
}
