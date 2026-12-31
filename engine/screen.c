// Phần máy của màn hình ảo: đồng hồ, sổ khung, nhịp trình, backend headless (ghi ảnh, phát lại thao tác), thống kê.
#define GUI_INTERNAL
#include <unistd.h>
#include "toi_uu.h"
#include "screen.h"
#include "nt_ban.h"
#include <errno.h>
#include <math.h>
#include <strings.h>
#include <time.h>

int screen_w = 1280, screen_h = 720, screen_top, screen_poll_ms = 250;
const ScreenBackend *screen_backend =
#ifdef __ANDROID__
    &screen_android;
#else
    &screen_headless;
#endif
nhip_ledger *screen_ledger;
void (*audio_sink)(const void *, u32, u32, u32, u32);

static nhip_ledger page __attribute__((aligned(4096)));
static pthread_mutex_t show_lock = PTHREAD_MUTEX_INITIALIZER;
static nhip_pacer pacer;
static bool pace, stats, opened, begun;
static _Atomic u64 frames;

// ---- đồng hồ ----
static u64 mono_ns(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (u64)t.tv_sec * 1000000000u + (u64)t.tv_nsec;
}
double screen_ms(void) { return (double)mono_ns() / 1e6; }

u64 screen_clock(void) {
#ifdef __aarch64__
    u64 v;
    __asm__ volatile("isb; mrs %0, cntvct_el0" : "=r"(v));
    return v;
#else
    return mono_ns();
#endif
}
static u64 clock_hz(void) {
#ifdef __aarch64__
    u64 v;
    __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(v));
    return v;
#else
    return 1000000000u;
#endif
}

// ---- thống kê: giữ mọi khoảng cách khung, tính lúc thoát ----
static float *gap;          // ms giữa hai lần trình
static u32 gaps, gap_cap;
static double first_ms, last_ms, work_sum;

static void note(double now, double work) {
    if (!first_ms) first_ms = now;
    else if (stats) {
        if (gaps == gap_cap) {
            u32 cap = gap_cap ? gap_cap * 2 : 4096;
            float *p = realloc(gap, cap * sizeof(float));
            if (p) gap = p, gap_cap = cap;
        }
        if (gaps < gap_cap) gap[gaps++] = (float)(now - last_ms);
    }
    last_ms = now;
    work_sum += work;
}

static int cmp_float(const void *a, const void *b) {
    float x = *(const float *)a, y = *(const float *)b;
    return (x > y) - (x < y);
}

static void script_load(void);
static void shots_load(void);

static void init_once(void) {
    const char *e = getenv("VIGIL_SCREEN");
    int w, h;
    if (e && sscanf(e, "%dx%d", &w, &h) == 2 && w >= 160 && h >= 120 && w <= 8192 && h <= 8192) screen_w = w, screen_h = h;
    const char *k = getenv("VIGIL_KHUNG"); if (k) screen_top = MIN(MAX(atoi(k), 0), screen_h / 4);
    screen_ledger = nhip_create(&page, sizeof(page), clock_hz());
    e = getenv("VIGIL_PACE");
    pace = e && *e == '1';
    e = getenv("VIGIL_STATS");
    stats = e && *e == '1';
    nhip_pace_init(&pacer, 1000. / 60, 8);
    script_load();
    shots_load();
}
void screen_init(void) {
    static pthread_once_t once = PTHREAD_ONCE_INIT;
    pthread_once(&once, init_once);
}
u64 screen_frames(void) { return atomic_load_explicit(&frames, memory_order_relaxed); }

// Mốc đầu khung là thông điệp hay nét vẽ đầu tiên sau lần trình trước, không phải lúc trình: thời gian ngồi chờ không tính vào khung.
void screen_touch(void) {
    if (begun || !screen_ledger) return;
    begun = true;
    nhip_open(screen_ledger, frames, screen_clock());
}

void screen_show(const u32 *px, int w, int h, int pitch) {
    pthread_mutex_lock(&show_lock);
    if (!opened) {
        opened = true;
        if (!screen_backend->open(screen_w, screen_h)) fprintf(stderr, "vigil: backend màn hình không mở được, dùng headless\n"), screen_backend = &screen_headless;
    }
    screen_touch();
    u64 f = frames;
    nhip_mark(screen_ledger, f, NHIP_CPU_LAST, screen_clock());
    if (pace) {
        double at = nhip_pace(&pacer, screen_ms());
        struct timespec t = { (time_t)(at / 1000), (long)(fmod(at, 1000) * 1e6) };
        while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &t, NULL) == EINTR) {}
    }
    screen_backend->present(px, w, h, pitch, f + 1);
    nhip_mark(screen_ledger, f, NHIP_END, screen_clock());
    u64 v[NHIP_FIELDS];
    double work = nhip_read(screen_ledger, f, v) ? (double)(v[NHIP_CPU_LAST] - v[NHIP_BEGIN]) * 1000 / (double)screen_ledger->hz : 0;
    note(screen_ms(), work);
    begun = false;
    atomic_store(&frames, f + 1);
    pthread_mutex_unlock(&show_lock);
}

void gui_exit_report(void) {
    static atomic_flag once = ATOMIC_FLAG_INIT;
    if (!screen_ledger || atomic_flag_test_and_set(&once)) return;
    win_flush(true);
    // Screen initialization can precede decoding STARTF_USESTDHANDLES.
    // Recheck after child startup so the FPS summary stays out of guest stderr.
    const char *enabled = getenv("VIGIL_STATS");
    if (!stats || !enabled || *enabled != '1') return;
    u64 n = screen_frames();
    double mean = gaps ? (last_ms - first_ms) / gaps : 0, var = 0, p95 = 0;
    for (u32 i = 0; i < gaps; i++) var += (gap[i] - mean) * (gap[i] - mean);
    if (gaps) {
        qsort(gap, gaps, sizeof(*gap), cmp_float);
        p95 = gap[(u32)((gaps - 1) * .95)];
        var /= gaps;
    }
    fprintf(stderr, "vigil: %llu khung, %.1f FPS, trung bình %.2f ms, p95 %.2f ms, lệch chuẩn %.2f ms, CPU mỗi khung %.2f ms\n",
            (unsigned long long)n, mean > 0 ? 1000 / mean : 0, mean, p95, sqrt(var), n ? work_sum / (double)n : 0);
}

// ---- ghi ảnh ----
static u32 crc_table[256];
static u32 crc(u32 v, const u8 *p, size_t n) {
    if (!crc_table[1])
        for (u32 i = 0; i < 256; i++) {
            u32 x = i;
            for (int k = 0; k < 8; k++) x = x & 1 ? 0xedb88320u ^ x >> 1 : x >> 1;
            crc_table[i] = x;
        }
    for (size_t i = 0; i < n; i++) v = crc_table[(v ^ p[i]) & 255] ^ v >> 8;
    return v;
}
static void be32(u8 *p, u32 v) { p[0] = (u8)(v >> 24); p[1] = (u8)(v >> 16); p[2] = (u8)(v >> 8); p[3] = (u8)v; }
static void chunk(FILE *f, const char *type, const u8 *p, u32 n) {
    u8 h[8], t[4];
    be32(h, n);
    memcpy(h + 4, type, 4);
    be32(t, ~crc(crc(~0u, h + 4, 4), p, n));
    fwrite(h, 1, 8, f);
    fwrite(p, 1, n, f);
    fwrite(t, 1, 4, f);
}

// PNG với khối deflate không nén: tệp to nhưng không cần thư viện nào.
bool screen_write(const char *path, const u32 *px, int w, int h, int pitch) {
    size_t row = (size_t)w * 3 + 1, raw = row * (size_t)h, blocks = raw / 65535 + 1, cap = raw + blocks * 5 + 6;
    u8 *img = malloc(raw), *z = malloc(cap);
    FILE *f = img && z ? fopen(path, "wb") : NULL;
    if (!f) { free(img); free(z); return false; }
    for (int y = 0; y < h; y++) {
        const u32 *s = (const u32 *)((const u8 *)px + (ptrdiff_t)y * pitch);
        u8 *d = img + row * (size_t)y;
        *d++ = 0;
        for (int x = 0; x < w; x++, d += 3) d[0] = (u8)(s[x] >> 16), d[1] = (u8)(s[x] >> 8), d[2] = (u8)s[x];
    }
    size_t len = strlen(path);
    if (len > 4 && !strcasecmp(path + len - 4, ".ppm")) {
        fprintf(f, "P6\n%d %d\n255\n", w, h);
        for (int y = 0; y < h; y++) fwrite(img + row * (size_t)y + 1, 1, row - 1, f);
    } else {
        u8 *o = z;
        *o++ = 0x78; *o++ = 1;
        u32 a = 1, b = 0;
        for (size_t at = 0; at < raw;) {
            u32 n = (u32)MIN(raw - at, (size_t)65535);
            *o++ = at + n == raw;
            *o++ = (u8)n; *o++ = (u8)(n >> 8); *o++ = (u8)~n; *o++ = (u8)(~n >> 8);
            memcpy(o, img + at, n);
            for (u32 i = 0; i < n;) {
                u32 e = MIN(n, i + 5552);
                for (; i < e; i++) a += o[i], b += a;
                a %= 65521; b %= 65521;
            }
            o += n; at += n;
        }
        be32(o, b << 16 | a); o += 4;
        u8 ih[13] = { 0 };
        be32(ih, (u32)w); be32(ih + 4, (u32)h); ih[8] = 8; ih[9] = 2;
        fwrite("\x89PNG\r\n\x1a\n", 1, 8, f);
        chunk(f, "IHDR", ih, 13);
        chunk(f, "IDAT", z, (u32)(o - z));
        chunk(f, "IEND", z, 0);
    }
    free(img); free(z);
    return fclose(f) == 0;
}

// ---- headless ----
static char shot_path[1024];
static u64 shot[256];
static int shots;
static void shots_load(void) { // VIGIL_SHOT="anh_%d.png:1,60,120"
    const char *e = getenv("VIGIL_SHOT"), *colon = e ? strrchr(e, ':') : NULL;
    if (!colon || (size_t)(colon - e) >= sizeof(shot_path)) return;
    memcpy(shot_path, e, (size_t)(colon - e));
    for (const char *p = colon + 1; *p && shots < 256;) {
        char *end;
        shot[shots] = strtoull(p, &end, 10);
        if (end == p) break;
        shots++;
        p = *end ? end + 1 : end;
    }
}

typedef struct { u64 frame; ScreenEvent e; } Script;
static Script *script;
static int script_n, script_at;
static double script_skew, idle_from; // khung thêm vào khi chương trình ngồi chờ mà không vẽ

static void script_add(u64 frame, ScreenEvent e) {
    Script *p = realloc(script, (size_t)(script_n + 1) * sizeof(*p));
    if (!p) return;
    script = p;
    int i = script_n++;
    for (; i > 0 && script[i - 1].frame > frame; i--) script[i] = script[i - 1];
    script[i] = (Script){ frame, e };
}
// ---- tay cầm giả, để thử tự động: "khung pad số nút down|up|press", "khung pad số cắm|lx|ly|rx|ry|lt|rt giá-trị" ----
typedef struct { u64 frame; u8 pad, what; i32 v; } PadStep; // what: 0..15 bit nút, 16 trái, 17 phải (cò), 18..21 cần, 22 cắm hoặc rút
static PadStep *pad_step; static int pad_steps, pad_at;
static struct { bool on; u32 packet; u16 buttons; u8 trig[2]; i16 axis[4]; u16 motor[2]; } sim[4];
static pthread_mutex_t pad_lock = PTHREAD_MUTEX_INITIALIZER;
bool vigil_pad_read(int index, u32 *packet, void *xinput_gamepad) __attribute__((weak)); // Android và backend khác đưa tay cầm thật vào
void vigil_pad_rumble(int index, u16 low, u16 high) __attribute__((weak));

static void pad_set(const PadStep *s) { // đang giữ pad_lock
    const int p = s->pad;
    if (s->what < 16) sim[p].buttons = (u16)((sim[p].buttons & ~(1 << s->what)) | s->v << s->what);
    else if (s->what < 18) sim[p].trig[s->what - 16] = (u8)MIN(MAX(s->v, 0), 255);
    else if (s->what < 22) sim[p].axis[s->what - 18] = (i16)MIN(MAX(s->v, -32768), 32767);
    sim[p].on = s->what < 22 || s->v; sim[p].packet++;
}
#define PAD_NOW UINT64_MAX
static void pad_add(u64 at, int pad, int what, int v) {
    if (at == PAD_NOW) { pthread_mutex_lock(&pad_lock); pad_set(&(PadStep){ 0, (u8)pad, (u8)what, v }); pthread_mutex_unlock(&pad_lock); return; }
    PadStep *p = realloc(pad_step, (size_t)(pad_steps + 1) * sizeof(*p));
    if (!p) return;
    pad_step = p;
    int i = pad_steps++;
    for (; i > 0 && p[i - 1].frame > at; i--) p[i] = p[i - 1];
    p[i] = (PadStep){ at, (u8)pad, (u8)what, v };
}
static void pad_line(u64 at, const char *rest) {
    static const char *const name[23] = { "up", "down", "left", "right", "start", "back", "ls", "rs", "lb", "rb", "guide", "?", "a", "b", "x", "y", "lt", "rt", "lx", "ly", "rx", "ry", "plug" };
    int pad; char what[16], v[16] = "";
    if (sscanf(rest, "%d %15s %15s", &pad, what, v) < 2 || pad < 0 || pad > 3) return;
    for (int i = 0; i < 23; i++) {
        if (strcmp(what, name[i])) continue;
        if (i >= 16) { pad_add(at, pad, i, atoi(v)); return; }
        pad_add(at, pad, i, strcmp(v, "up") != 0);
        if (!strcmp(v, "press")) pad_add(at + 1, pad, i, 0);
        return;
    }
}
bool screen_pad_read(int i, u32 *packet, void *out) { // như vigil_pad_read; kịch bản, nếu có, thắng tay cầm thật
    if (i < 0 || i > 3) return false;
    screen_init();
    if (!pad_steps) return vigil_pad_read && vigil_pad_read(i, packet, out);
    gui_lock(); screen_idle(); const double now = (double)screen_frames() + script_skew; gui_unlock();
    pthread_mutex_lock(&pad_lock);
    for (; pad_at < pad_steps && (double)pad_step[pad_at].frame <= now; pad_at++) {
        pad_set(&pad_step[pad_at]);
    }
    const bool on = sim[i].on;
    if (on) { u8 *o = out; *packet = sim[i].packet; memcpy(o, &sim[i].buttons, 2); memcpy(o + 2, sim[i].trig, 2); memcpy(o + 4, sim[i].axis, 8); }
    pthread_mutex_unlock(&pad_lock);
    return on;
}
void screen_pad_rumble(int i, u16 low, u16 high) {
    if (i < 0 || i > 3) return;
    if (!pad_steps) { if (vigil_pad_rumble) vigil_pad_rumble(i, low, high); return; }
    pthread_mutex_lock(&pad_lock);
    const bool same = sim[i].motor[0] == low && sim[i].motor[1] == high;
    sim[i].motor[0] = low; sim[i].motor[1] = high;
    pthread_mutex_unlock(&pad_lock);
    if (!same) log_api("tay cầm %d rung %u %u", i, low, high);
}

// VIGIL_LIVE=tệp: điều khiển lúc đang chạy, mỗi lần đọc phần mới thêm vào cuối tệp.
// "pad số nút down|up|press|giá-trị", "shot N" (chụp khung kế vào %d của VIGIL_SHOT), "frames" (in số khung và giờ)
static _Atomic u64 shot_now;
static void *live(void *path) {
    extern void role_worker(void) __attribute__((weak)); if (role_worker) role_worker();
    long at = 0;
    for (;; usleep(20000)) {
        FILE *f = fopen(path, "r"); char line[128]; if (!f) continue;
        fseek(f, at, SEEK_SET);
        while (fgets(line, sizeof line, f) && strchr(line, '\n')) {
            at = ftell(f); char *press = strstr(line, "press");
            if (!strncmp(line, "pad ", 4) && press) { strcpy(press, "down"); pad_line(PAD_NOW, line + 4); usleep(150000); strcpy(press, "up"); pad_line(PAD_NOW, line + 4); usleep(50000); }
            else if (!strncmp(line, "pad ", 4)) pad_line(PAD_NOW, line + 4);
            else if (!strncmp(line, "shot ", 5)) atomic_store(&shot_now, strtoull(line + 5, NULL, 10));
            else if (!strncmp(line, "ram", 3)) { extern void ram_report(FILE *f); ram_report(stderr); }
            else if (!strncmp(line, "luot ", 5)) { extern void d12_line(u32) __attribute__((weak)); if (d12_line) d12_line((u32)strtoul(line + 5, NULL, 10)); }
            else if (!strncmp(line, "khoa ", 5)) { extern void lock_report(u32) __attribute__((weak)); if (lock_report) lock_report((u32)strtoul(line + 5, NULL, 10)); }
            else if (!strncmp(line, "xep", 3)) { extern void stack_report(void) __attribute__((weak)); if (stack_report) stack_report(); }
            else if (!strncmp(line, "opt ", 4)) opt_live(line + 4);
            else if (!strncmp(line, "try ", 4)) { extern void jit_try(const char *) __attribute__((weak)); line[strcspn(line, "\r\n")] = 0; if (jit_try) jit_try(line + 4); }
            else if (!strncmp(line, "jit ", 4)) { extern void jit_map(FILE *f) __attribute__((weak)); line[strcspn(line, "\r\n")] = 0; FILE *h = jit_map ? fopen(line + 4, "wb") : NULL; if (h) { jit_map(h); fclose(h); } } // bản đồ mã đã dịch
            else if (!strncmp(line, "malloc", 6)) { extern int malloc_info(int, FILE *); const char *to = getenv("VIGIL_MALLOC"); FILE *h = to ? fopen(to, "wb") : NULL; if (h) { malloc_info(0, h); fclose(h); } } // từng cỡ khối đang giữ
            else if (!strncmp(line, "frames", 6)) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); extern _Atomic u64 d12_busy __attribute__((weak)); fprintf(stderr, "khung %llu lúc %.3f gpu %.1f\n", (unsigned long long)screen_frames(), (double)t.tv_sec + (double)t.tv_nsec / 1e9, &d12_busy ? (double)atomic_load(&d12_busy) / 1e6 : 0); }
        }
        fclose(f);
    }
    return NULL;
}
static void script_load(void) {
    const char *lp = getenv("VIGIL_LIVE"); pthread_t lt;
    if (lp && *lp && !role_create(&lt, NULL, live, (void *)lp)) { pthread_detach(lt); pad_add(0, 0, 22, 1); }
    const char *path = getenv("VIGIL_INPUT");
    FILE *f = path && *path ? fopen(path, "r") : NULL;
    char line[512];
    if (path && *path && !f) fprintf(stderr, "vigil: không mở được VIGIL_INPUT %s\n", path);
    while (f && fgets(line, sizeof(line), f)) {
        unsigned long long at;
        char kind[16], a[32] = "", b[32] = "";
        int used = 0, x = 0, y = 0;
        if (line[0] == '#' || sscanf(line, "%llu %15s %n", &at, kind, &used) < 2) continue;
        const char *rest = line + used;
        ScreenEvent e = { 0 };
        if (!strcmp(kind, "key")) {
            if (sscanf(rest, "%31s %31s", a, b) < 1) continue;
            e.type = SE_KEY;
            e.key = (u16)strtoul(a, NULL, 0);
            e.down = strcmp(b, "up") != 0;
            script_add(at, e);
            if (!strcmp(b, "press")) e.down = false, script_add(at, e);
        } else if (!strcmp(kind, "mouse")) {
            int n = sscanf(rest, "%d %d %31s %31s", &x, &y, a, b);
            if (n < 2) continue;
            e.type = SE_MOVE; e.x = x; e.y = y;
            script_add(at, e);
            if (n < 3) continue;
            e.type = SE_BUTTON;
            e.button = !strcmp(a, "right") ? 1 : !strcmp(a, "middle") ? 2 : !strcmp(a, "x1") ? 3 : !strcmp(a, "x2") ? 4 : 0;
            e.down = strcmp(b, "up") != 0;
            script_add(at, e);
            if (!strcmp(b, "press")) e.down = false, script_add(at, e);
        } else if (!strcmp(kind, "rel") && sscanf(rest, "%d %d", &x, &y) == 2) {
            e.type = SE_RELATIVE; e.x = x; e.y = y;
            script_add(at, e);
        } else if (!strcmp(kind, "wheel") && sscanf(rest, "%d", &x) == 1) {
            e.type = SE_WHEEL; e.wheel = x;
            script_add(at, e);
        } else if (!strcmp(kind, "text")) {
            u16 u[512];
            size_t n = a2w(rest, (i64)strcspn(rest, "\r\n"), u, 512);
            for (size_t i = 0; i < n && i < 511; i++) e.type = SE_TEXT, e.ch = u[i], script_add(at, e);
        } else if (!strcmp(kind, "pad")) pad_line(at, rest);
        else if (!strcmp(kind, "close")) {
            e.type = SE_CLOSE;
            script_add(at, e);
        }
    }
    if (f) fclose(f);
    if (script_n && screen_backend == &screen_headless) screen_poll_ms = 5;
}

// Kịch bản đếm theo khung. Chương trình chỉ vẽ khi có thao tác thì khung đứng yên, nên lúc ngồi chờ đồng hồ trôi 60 khung mỗi giây.
void screen_idle(void) {
    double now = screen_ms();
    static u64 seen;
    if (seen != screen_frames() || !idle_from) seen = screen_frames(), idle_from = now;
    if (now - idle_from > 1000. / 60) script_skew += (now - idle_from) * .06, idle_from = now;
}

bool screen_auto(void) { // hộp thoại chặn tự trả lời: khi không có ai bấm được (headless, không kịch bản), hoặc theo VIGIL_MSGBOX=auto|show
    const char *e = getenv("VIGIL_MSGBOX");
    screen_init();
    return e && *e ? strcmp(e, "show") != 0 : ban_on ? ban_auto() : screen_backend == &screen_headless && !script_n;
}

static bool head_open(int w, int h) { (void)w; (void)h; return true; }
static void head_present(const u32 *px, int w, int h, int pitch, u64 frame) {
    u64 asked = atomic_exchange(&shot_now, 0);
    for (int i = asked ? -1 : 0; i < shots; i++) {
        if (i >= 0 && shot[i] != frame) continue;
        char path[1200], *mark = strstr(shot_path, "%d");
        if (mark) snprintf(path, sizeof(path), "%.*s%llu%s", (int)(mark - shot_path), shot_path, (unsigned long long)(i < 0 ? asked : frame), mark + 2);
        else snprintf(path, sizeof(path), "%s", shot_path);
        if (!screen_write(path, px, w, h, pitch)) fprintf(stderr, "vigil: không ghi được %s\n", path);
    }
}
static bool head_poll(ScreenEvent *e) {
    // Vòng DoEvents + Sleep không bao giờ ngủ trong hàng đợi nên không tới screen_idle: cả giây không có khung nào thì tự cho kịch bản trôi
    if (script_at < script_n && (!idle_from || screen_ms() - idle_from > 1000)) screen_idle();
    if (script_at >= script_n || (double)script[script_at].frame > (double)screen_frames() + script_skew) return false;
    *e = script[script_at++].e;
    return true;
}
const ScreenBackend screen_headless = { head_open, head_present, head_poll };

void screen_wake(void) { ban_input(); gui_wake_all(); }
