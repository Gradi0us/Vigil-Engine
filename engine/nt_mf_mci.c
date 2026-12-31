// winmm: MCI, cho game đời cũ phát nhạc và phim bằng mciSendString, mciSendCommand. Thiết bị mpegvideo, waveaudio và avivideo dùng chung máy phát (Player) của nt_mf_ds.c.
// Không có bộ tổng hợp MIDI và ổ đĩa CD: sequencer, cdaudio báo mã lỗi mà Windows trả khi máy thiếu thiết bị đó.
#define _GNU_SOURCE
#include "nt_ext.h"
#include "mf_dec.h"
#include "nt_mf.h"
#include <ctype.h>
#include <pthread.h>
#include <time.h>
#include <unistd.h>
bool thread_start_host(void (*fn)(void *), void *arg); // nt_thread.c
bool gui_post(u64 h, u32 msg, u64 wp, u64 lp);         // nt_user.c
#define COUNT(a) (int)(sizeof(a) / sizeof(*(a)))
#define MIN(a, b) ((a) < (b) ? (a) : (b))
#define MAX(a, b) ((a) > (b) ? (a) : (b))

enum { E_ID = 257, E_KEYWORD = 259, E_COMMAND = 261, E_NAME = 263, E_MEMORY = 264, E_NODRIVER = 266, E_EMPTY = 267, E_SMALL = 268, E_STRING = 269, E_INTEGER = 270, E_PARAM = 273, E_UNSUPPORTED = 274, E_NOFILE = 275, E_ALL = 279, E_EXTENSION = 281, E_RANGE = 282, E_ALIAS = 289, E_NONAME = 292, E_TIME = 293, E_QUOTE = 294, E_FILE = 296, E_NULL = 297, E_NEEDFILE = 304, E_NOMIDI = 343 };
enum { D_MPEG, D_WAVE, D_AVI, D_SEQ, D_CD, D_NONE };
static const struct { const char *name; const char *product; u32 devtype; } kinds[] = { { "mpegvideo", "DirectShow", 520 }, { "waveaudio", "Sound", 522 }, { "avivideo", "Video for Windows", 520 }, { "sequencer", "MIDI Sequencer", 523 }, { "cdaudio", "CD Audio", 516 } };
enum { M_STOP = 525, M_PLAY = 526, M_PAUSE = 529 };
enum { FMT_MS = 0, FMT_HMS = 1, FMT_MSF = 2, FMT_FRAMES = 3, FMT_BYTES = 8, FMT_SAMPLES = 9, FMT_TMSF = 10 };
typedef struct Dev {
    struct Dev *next; u32 id; int refs, kind; bool dead, once; char alias[128], file[1024]; // once: mở ngầm bởi play, phát xong thì đóng
    Player *p; PlayInfo in; int fmt, mode; u32 cuts;                                  // cuts: mỗi lệnh phát, dừng, tua tăng một, để ai đang đợi biết lượt cũ đã bị thay
    i64 to; bool loop, muted[2]; int vol[2], speed;
    u64 hwnd; bool own;
    _Atomic u64 notify; _Atomic bool ended;
} Dev;
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static Dev *devs; static u32 ids; static bool watching;

static u64 call(const char *dll, const char *name, int n, const u64 *a) { const u64 f = api_address(dll, name); return f ? guest_call(&self->cpu, f, n, a) : 0; }
static bool client_size(u64 h, int *w, int *g) { i32 r[4] = { 0 }; if (!h || !call("user32", "GetClientRect", 2, (const u64[]){ h, (u64)r })) return false; *w = r[2]; *g = r[3]; return true; } // cả khi cửa sổ còn ẩn
static void nap(void) { nanosleep(&(struct timespec){ 0, 5000000 }, NULL); }
static void tell(Dev *d, u32 how) { const u64 h = atomic_exchange(&d->notify, 0); if (h) gui_post(h, 0x3b9, how, d->id); } // MM_MCINOTIFY: 1 xong, 2 bị thay, 4 bị ngắt
static void on_note(void *who, int what) { Dev *d = who; if (what == NOTE_END) { atomic_store(&d->ended, true); tell(d, 1); } } // luồng phát: không đụng tới mu
static void put_dev(Dev *d) { // không giữ mu
    pthread_mutex_lock(&mu); const bool last = !--d->refs; pthread_mutex_unlock(&mu);
    if (!last) return;
    mfp_quit(d->p);
    if (d->own && d->hwnd) call("user32", "DestroyWindow", 1, &d->hwnd);
    free(d);
}
static Dev *get_dev(u32 id, const char *name) { // theo số hoặc theo tên; đã thêm lượt giữ
    pthread_mutex_lock(&mu);
    Dev *d = devs; while (d && (name ? strcasecmp(name, d->alias) != 0 : d->id != id)) d = d->next;
    if (d) d->refs++;
    pthread_mutex_unlock(&mu);
    return d;
}
static int mode_of(Dev *d) { if (d->mode == M_PLAY && atomic_load(&d->ended)) d->mode = M_STOP; return d->mode; }
static void drop_dev(Dev *d) { // gỡ khỏi danh sách; người gọi vẫn giữ một lượt
    pthread_mutex_lock(&mu);
    bool was = false; for (Dev **q = &devs; *q; q = &(*q)->next) if (*q == d) { *q = d->next; was = true; break; }
    d->dead = true; d->cuts++;
    pthread_mutex_unlock(&mu);
    if (!was) return;
    mfp_state(d->p, P_STOP); tell(d, 4); put_dev(d);
}
static void sweep(void) { // đóng những thiết bị mở ngầm đã phát xong
    for (;;) {
        pthread_mutex_lock(&mu); Dev *d = devs; while (d && !(d->once && atomic_load(&d->ended))) d = d->next; if (d) d->refs++; pthread_mutex_unlock(&mu);
        if (!d) return;
        drop_dev(d); put_dev(d);
    }
}
static void watch(void *arg) { // canh điểm "to". Hết việc thì luồng tự thôi
    (void)arg;
    for (;;) {
        Dev *hit = NULL; bool any = false;
        pthread_mutex_lock(&mu);
        for (Dev *d = devs; d; d = d->next) if (d->mode == M_PLAY && d->to >= 0 && !atomic_load(&d->ended)) { any = true; if (mfp_pos(d->p) >= d->to) { hit = d; d->refs++; d->mode = M_STOP; break; } }
        if (!any) watching = false;
        pthread_mutex_unlock(&mu);
        if (hit) { mfp_state(hit->p, P_PAUSE); atomic_store(&hit->ended, true); tell(hit, 1); put_dev(hit); continue; }
        if (!any) return;
        nap();
    }
}

// ---- thời gian ----
static double samples_rate(const Dev *d) { return d->in.rate ? d->in.rate : 44100; }
static u32 to_units(const Dev *d, i64 t) { // 100 ns -> đơn vị đang chọn
    const u32 ms = (u32)((t + 5000) / 10000), s = ms / 1000;
    switch (d->fmt) {
    case FMT_FRAMES: return (u32)((double)t * (d->in.fps > 0 ? d->in.fps : 30) / 1e7 + .5);
    case FMT_SAMPLES: return (u32)((double)t * samples_rate(d) / 1e7 + .5);
    case FMT_BYTES: return (u32)((double)t * samples_rate(d) / 1e7 + .5) * (u32)(d->in.ch ? d->in.ch : 2) * 2;
    case FMT_HMS: return s / 3600 | (s / 60 % 60) << 8 | (s % 60) << 16;
    case FMT_MSF: return s / 60 | (s % 60) << 8 | (ms % 1000 * 75 / 1000) << 16;
    case FMT_TMSF: return 1 | (s / 60) << 8 | (s % 60) << 16 | (ms % 1000 * 75 / 1000) << 24;
    }
    return ms;
}
static i64 from_units(const Dev *d, u32 v) {
    switch (d->fmt) {
    case FMT_FRAMES: return (i64)(v * 1e7 / (d->in.fps > 0 ? d->in.fps : 30));
    case FMT_SAMPLES: return (i64)(v * 1e7 / samples_rate(d));
    case FMT_BYTES: return (i64)(v / (double)((d->in.ch ? d->in.ch : 2) * 2) * 1e7 / samples_rate(d));
    case FMT_HMS: return ((i64)(v & 255) * 3600 + (v >> 8 & 255) * 60 + (v >> 16 & 255)) * 10000000;
    case FMT_MSF: return ((i64)(v & 255) * 60 + (v >> 8 & 255)) * 10000000 + (i64)(v >> 16 & 255) * 10000000 / 75;
    case FMT_TMSF: return ((i64)(v >> 8 & 255) * 60 + (v >> 16 & 255)) * 10000000 + (i64)(v >> 24) * 10000000 / 75;
    }
    return (i64)v * 10000;
}

// ---- lệnh ----
typedef struct { const char *name, *type, *alias; u64 parent; u32 style; bool has_style; } Open;
static int kind_named(const char *s) { for (int i = 0; i < COUNT(kinds); i++) if (!strcasecmp(s, kinds[i].name)) return i; return !strcasecmp(s, "digitalvideo") ? D_AVI : !strcasecmp(s, "mpegvideo2") ? D_MPEG : D_NONE; }
static int kind_of_file(const char *s) {
    static const struct { const char *ext; int kind; } t[] = { { ".wav", D_WAVE }, { ".avi", D_AVI }, { ".mid", D_SEQ }, { ".midi", D_SEQ }, { ".rmi", D_SEQ }, { ".cda", D_CD }, { ".mp3", D_MPEG }, { ".mp2", D_MPEG }, { ".mpa", D_MPEG }, { ".mpg", D_MPEG }, { ".mpeg", D_MPEG }, { ".mpe", D_MPEG }, { ".m1v", D_MPEG }, { ".wma", D_MPEG }, { ".wmv", D_MPEG }, { ".asf", D_MPEG }, { ".aif", D_MPEG }, { ".aiff", D_MPEG }, { ".au", D_MPEG }, { ".snd", D_MPEG }, { ".m3u", D_MPEG } };
    const char *e = strrchr(s, '.'); if (!e || strpbrk(e, "\\/")) return D_NONE;
    for (int i = 0; i < COUNT(t); i++) if (!strcasecmp(e, t[i].ext)) return t[i].kind;
    return D_NONE;
}
static void apply_volume(Dev *d) { mfp_volume(d->p, d->muted[0] ? 0 : (float)d->vol[0] / 1000, d->muted[1] ? 0 : (float)d->vol[1] / 1000); }
static void make_window(Dev *d, u64 parent, u32 style, bool has_style) { // Windows cũng tự dựng cửa sổ cho phim; ẩn cho tới khi phát
    const u32 st = has_style ? style & ~0x10000000u : parent ? 0x40000000u : 0x80000000u;
    const u64 a[12] = { 0, (u64)"STATIC", (u64)d->alias, st, 0, 0, (u64)d->in.w, (u64)d->in.h, parent, 0, 0, 0 };
    d->hwnd = call("user32", "CreateWindowExA", 12, a); d->own = d->hwnd != 0;
    if (d->hwnd) mfp_window(d->p, d->hwnd, NULL);
}
static u32 dev_open(const Open *o, u32 *id) {
    char type[64] = "", name[1024], host[4096]; int kind = D_NONE;
    if (!o->name || !*o->name) return E_NONAME;
    snprintf(name, sizeof name, "%s", o->name);
    char *bang = strchr(name, '!'); // kiểu!tệp
    if (o->type) snprintf(type, sizeof type, "%s", o->type); else if (bang) { *bang = 0; snprintf(type, sizeof type, "%.63s", name); memmove(name, bang + 1, strlen(bang + 1) + 1); }
    if (*type) { if ((kind = kind_named(type)) == D_NONE) return E_NAME; }
    else if ((kind = kind_named(name)) != D_NONE) { if (kind != D_CD && kind != D_SEQ) return E_NEEDFILE; } // tên thiết bị trống, không tệp
    else if ((kind = kind_of_file(name)) == D_NONE) return strrchr(name, '.') ? E_EXTENSION : E_NAME;
    if (kind == D_CD) return E_NODRIVER;
    const char *alias = o->alias && *o->alias ? o->alias : name;
    Dev *old = get_dev(0, alias); if (old) { put_dev(old); return E_ALIAS; }
    if (!strcasecmp(name, "new")) return E_UNSUPPORTED; // thu âm
    if (!path_host(name, host, sizeof host) || access(host, R_OK)) return E_NOFILE;
    if (kind == D_SEQ) { log_api("MCI: máy không có bộ tổng hợp MIDI, bỏ qua %s", name); return E_NOMIDI; }
    Dev *d = calloc(1, sizeof *d); Src src; if (!d) return E_MEMORY;
    if (!src_file(&src, host)) { free(d); return E_NOFILE; }
    if (!(d->p = mfp_open(&src, on_note, d, false))) { free(d); return E_FILE; }
    snprintf(d->alias, sizeof d->alias, "%.127s", alias); snprintf(d->file, sizeof d->file, "%s", name);
    mfp_info(d->p, &d->in); d->kind = kind; d->mode = M_STOP; d->to = -1; d->vol[0] = d->vol[1] = d->speed = 1000; d->refs = 1; d->fmt = kind == D_AVI ? FMT_FRAMES : FMT_MS;
    if (d->in.video && kind != D_WAVE) make_window(d, o->parent, o->style, o->has_style);
    pthread_mutex_lock(&mu); *id = d->id = ++ids; d->next = devs; devs = d; pthread_mutex_unlock(&mu);
    return 0;
}
static void show(Dev *d, u32 how) { if (d->own) call("user32", "ShowWindow", 2, (const u64[]){ d->hwnd, how }); }
static u32 finish(Dev *d, u32 cut) { while (!d->dead && d->cuts == cut && mode_of(d) == M_PLAY) nap(); return 0; } // cờ wait
static u32 dev_play(Dev *d, bool has_from, u32 from, bool has_to, u32 to, bool loop, bool full, bool wait, u64 notify) {
    i64 at = has_from ? from_units(d, from) : mfp_pos(d->p); const i64 end = has_to ? from_units(d, to) : -1;
    if (at > d->in.dur + 10000 || end > d->in.dur + 10000 + d->in.dur / 50 || (has_to && end < at)) return E_RANGE;
    tell(d, 2);
    if (full && d->own) { const u64 w = call("user32", "GetSystemMetrics", 1, (const u64[]){ 0 }), h = call("user32", "GetSystemMetrics", 1, (const u64[]){ 1 }); call("user32", "SetWindowPos", 7, (const u64[]){ d->hwnd, ~0ull, 0, 0, w, h, 0x40 }); }
    if (d->in.video) show(d, 5);
    const bool again = !has_from && (atomic_load(&d->ended) ? d->to < 0 : false); // đã hết phim mà phát tiếp: về đầu
    if (again || at >= d->in.dur) at = 0;
    pthread_mutex_lock(&mu);
    atomic_store(&d->ended, false); d->loop = loop; d->to = has_to && !loop && end < d->in.dur ? end : -1; d->mode = M_PLAY; const u32 cut = ++d->cuts;
    const bool start = d->to >= 0 && !watching; if (start) watching = true;
    pthread_mutex_unlock(&mu);
    if (notify) atomic_store(&d->notify, notify);
    mfp_loop(d->p, loop);
    if (has_from || again || at == 0) mfp_seek(d->p, at);
    mfp_state(d->p, P_RUN);
    if (start && !thread_start_host(watch, NULL)) { pthread_mutex_lock(&mu); watching = false; pthread_mutex_unlock(&mu); }
    return wait && !loop ? finish(d, cut) : 0;
}
static u32 dev_halt(Dev *d, int st) { // dừng hoặc tạm dừng: giữ nguyên vị trí
    const int was = mode_of(d); pthread_mutex_lock(&mu); d->cuts++; if (st == P_STOP || was == M_PLAY) d->mode = st == P_PAUSE ? M_PAUSE : M_STOP; pthread_mutex_unlock(&mu);
    if (was == M_PLAY) mfp_state(d->p, P_PAUSE);
    if (st == P_STOP) tell(d, 4);
    return 0;
}
static u32 dev_resume(Dev *d) { if (mode_of(d) == M_PAUSE) { pthread_mutex_lock(&mu); d->mode = M_PLAY; pthread_mutex_unlock(&mu); mfp_state(d->p, P_RUN); } return 0; }
static u32 dev_seek(Dev *d, i64 at) {
    if (at < 0 || at > d->in.dur + 10000) return E_RANGE;
    tell(d, 4); pthread_mutex_lock(&mu); d->cuts++; d->mode = M_STOP; atomic_store(&d->ended, false); pthread_mutex_unlock(&mu);
    mfp_state(d->p, P_PAUSE); mfp_seek(d->p, MIN(at, d->in.dur));
    return 0;
}
static u32 dev_volume(Dev *d, int side, u32 v) { if (v > 1000) return E_RANGE; if (side != 1) d->vol[0] = (int)v; if (side != 0) d->vol[1] = (int)v; apply_volume(d); return 0; } // side: 0 trái, 1 phải, 2 cả hai
static u32 dev_speed(Dev *d, u32 v) { if (v < 100 || v > 4000) return E_RANGE; d->speed = (int)v; mfp_rate(d->p, v / 1000.); return 0; }
static u32 dev_format(Dev *d, int f) { if (f == FMT_FRAMES ? d->kind == D_WAVE || d->in.fps <= 0 : (f == FMT_BYTES || f == FMT_SAMPLES) ? d->kind != D_WAVE : f == FMT_TMSF || f == FMT_MSF || f == FMT_HMS) return E_TIME; d->fmt = f; return 0; }
static void dev_window(Dev *d, u64 h) { if (h == d->hwnd) return; if (d->own) { const u64 o = d->hwnd; mfp_window(d->p, 0, NULL); call("user32", "DestroyWindow", 1, &o); d->own = false; } d->hwnd = h; mfp_window(d->p, h, NULL); if (!h && d->in.video) make_window(d, 0, 0, false); }
static void dev_put(Dev *d, const i32 *r, bool window) { // r: x, y, rộng, cao
    if (window && d->own) call("user32", "SetWindowPos", 7, (const u64[]){ d->hwnd, 0, (u64)r[0], (u64)r[1], (u64)r[2], (u64)r[3], 0x14 });
    else { const i32 q[4] = { r[0], r[1], r[0] + r[2], r[1] + r[3] }; mfp_window(d->p, d->hwnd, q); }
}
static u32 now_at(Dev *d) { return to_units(d, atomic_load(&d->ended) && d->to < 0 ? d->in.dur : mfp_pos(d->p)); }

// ---- chuỗi lệnh ----
typedef struct { char buf[2048]; char *w[64]; int n; } Words;
static u32 split(const char *s, Words *t) {
    char *o = t->buf, *const end = t->buf + sizeof t->buf - 2; t->n = 0;
    while (*s && t->n < COUNT(t->w)) {
        while (isspace((u8)*s)) s++;
        if (!*s) break;
        t->w[t->n++] = o;
        if (*s == '"') { for (s++; *s && *s != '"' && o < end; ) *o++ = *s++; if (*s != '"') return E_QUOTE; s++; }
        else while (*s && !isspace((u8)*s) && o < end) *o++ = *s++;
        *o++ = 0;
        if (o >= end) return E_NAME;
    }
    return 0;
}
static int find(const Words *t, int from, const char *k) { for (int i = from; i < t->n; i++) if (!strcasecmp(t->w[i], k)) return i; return -1; }
static bool number(const char *s, u32 *v) { // cũng nhận dạng a:b:c:d của msf, tmsf
    char *e; u32 r = 0; if (!s || !*s) return false;
    if (!strchr(s, ':')) { const i64 n = strtoll(s, &e, 0); *v = (u32)n; return !*e; }
    for (int k = 0; k < 4; k++) { r |= ((u32)strtoul(s, &e, 10) & 255) << (8 * k); if (e == s) return false; if (*e != ':') break; s = e + 1; }
    *v = r; return !*e;
}
static bool arg_number(const Words *t, int from, const char *k, bool *has, u32 *v) { const int i = find(t, from, k); *has = i >= 0; return i < 0 || (i + 1 < t->n && number(t->w[i + 1], v)); }
static const char *unit_name(int f) { return f == FMT_FRAMES ? "frames" : f == FMT_BYTES ? "bytes" : f == FMT_SAMPLES ? "samples" : f == FMT_HMS ? "hms" : f == FMT_MSF ? "msf" : f == FMT_TMSF ? "tmsf" : "milliseconds"; }
static const char *mode_name(int m) { return m == M_PLAY ? "playing" : m == M_PAUSE ? "paused" : "stopped"; }
static u32 s_status(Dev *d, const Words *t, char *o, size_t cap) {
    const char *k = t->n > 2 ? t->w[2] : ""; const char *k2 = t->n > 3 ? t->w[3] : "";
    #define IS(s) !strcasecmp(k, s)
    #define NUM(v) return snprintf(o, cap, "%u", (u32)(v)), 0
    if (!*k) return E_PARAM;
    if (IS("mode")) return snprintf(o, cap, "%s", mode_name(mode_of(d))), 0;
    if (IS("length")) NUM(to_units(d, d->in.dur));
    if (IS("position") || IS("start")) NUM(IS("start") || find(t, 3, "track") >= 0 || find(t, 3, "start") >= 0 ? 0 : now_at(d));
    if (IS("number")) NUM(1);                                   // number of tracks
    if (IS("current")) NUM(1);
    if (IS("ready") || IS("media")) return snprintf(o, cap, "true"), 0;
    if (IS("time")) return snprintf(o, cap, "%s", unit_name(d->fmt)), 0;
    if (IS("volume")) NUM((d->vol[0] + d->vol[1]) / 2);
    if (IS("left") && !strcasecmp(k2, "volume")) NUM(d->vol[0]);
    if (IS("right") && !strcasecmp(k2, "volume")) NUM(d->vol[1]);
    if (IS("audio")) return snprintf(o, cap, d->muted[0] && d->muted[1] ? "off" : "on"), 0;
    if (IS("video")) return snprintf(o, cap, d->in.video ? "on" : "off"), 0;
    if (IS("speed")) NUM(d->speed);
    if (IS("window")) NUM(d->hwnd);
    if (IS("nominal") || IS("frame")) NUM(d->in.fps * 1000 + .5);
    if (IS("channels")) NUM(d->in.ch);
    if (IS("samplespersec")) NUM(d->in.rate);
    if (IS("bitspersample")) NUM(16);
    if (IS("bytespersec")) NUM(d->in.rate * d->in.ch * 2);
    if (IS("alignment")) NUM(d->in.ch * 2);
    if (IS("format")) return snprintf(o, cap, "pcm"), 0;
    return E_KEYWORD;
    #undef NUM
}
static u32 s_set(Dev *d, const Words *t) {
    for (int i = 2; i < t->n; i++) {
        const char *k = t->w[i], *v = i + 1 < t->n ? t->w[i + 1] : ""; u32 n;
        if (IS("time") && !strcasecmp(v, "format")) {
            static const struct { const char *s; int f; } u[] = { { "milliseconds", FMT_MS }, { "ms", FMT_MS }, { "frames", FMT_FRAMES }, { "bytes", FMT_BYTES }, { "samples", FMT_SAMPLES }, { "hms", FMT_HMS }, { "msf", FMT_MSF }, { "tmsf", FMT_TMSF } };
            const char *w = i + 2 < t->n ? t->w[i + 2] : ""; int f = -1; for (int q = 0; q < COUNT(u); q++) if (!strcasecmp(w, u[q].s)) f = u[q].f;
            if (f < 0) return E_TIME;
            const u32 e = dev_format(d, f); if (e) return e;
            i += 2;
        } else if (IS("audio") || IS("video")) {
            const bool a = IS("audio"); int side = 2; if (i + 1 < t->n) { if (!strcasecmp(v, "left")) side = 0, i++; else if (!strcasecmp(v, "right")) side = 1, i++; else if (!strcasecmp(v, "all")) i++; }
            const char *w = i + 1 < t->n ? t->w[i + 1] : ""; const bool off = !strcasecmp(w, "off"); if (!off && strcasecmp(w, "on")) return E_PARAM;
            if (a) { if (side != 1) d->muted[0] = off; if (side != 0) d->muted[1] = off; apply_volume(d); }
            i++;
        } else if (IS("speed")) { if (!number(v, &n)) return E_INTEGER; const u32 e = dev_speed(d, n); if (e) return e; i++; }
        else if (IS("door")) { i++; if (d->kind != D_CD) return E_UNSUPPORTED; }
        else if (IS("seek")) i += 2; // seek exactly on|off
        else if (IS("wait") || IS("notify")) continue;
        else if (IS("channels") || IS("bitspersample") || IS("samplespersec") || IS("alignment") || IS("bytespersec") || IS("input") || IS("output") || IS("format")) i++;
        else return E_KEYWORD;
    }
    return 0;
}
static u32 s_setaudio(Dev *d, const Words *t) {
    int side = 2, i = 2; u32 v = 0;
    if (i < t->n && !strcasecmp(t->w[i], "left")) side = 0, i++; else if (i < t->n && !strcasecmp(t->w[i], "right")) side = 1, i++;
    if (i >= t->n) return E_PARAM;
    if (!strcasecmp(t->w[i], "volume")) { i++; if (i < t->n && !strcasecmp(t->w[i], "to")) i++; if (i >= t->n || !number(t->w[i], &v)) return E_INTEGER; return dev_volume(d, side, v); }
    const bool off = !strcasecmp(t->w[i], "off"); if (off || !strcasecmp(t->w[i], "on")) { if (side != 1) d->muted[0] = off; if (side != 0) d->muted[1] = off; apply_volume(d); return 0; }
    return E_KEYWORD;
}
static u32 s_capability(Dev *d, const Words *t, char *o, size_t cap) {
    const char *k = t->n > 2 ? t->w[2] : "", *v = t->n > 3 ? t->w[3] : "";
    if (IS("device")) return snprintf(o, cap, "%s", d->kind == D_WAVE ? "waveaudio" : "digitalvideo"), 0;
    bool yes; if (IS("can")) yes = !strcasecmp(v, "play") || (d->kind != D_WAVE && !strcasecmp(v, "stretch")); else if (IS("has")) yes = !strcasecmp(v, "audio") ? d->in.audio || d->kind == D_MPEG : d->kind != D_WAVE; else if (IS("uses") || IS("compound")) yes = true; else return E_KEYWORD;
    return snprintf(o, cap, yes ? "true" : "false"), 0;
}
static u32 opened(int kind) { u32 n = 0; pthread_mutex_lock(&mu); for (Dev *d = devs; d; d = d->next) n += kind == D_NONE || d->kind == kind; pthread_mutex_unlock(&mu); return n; }
static u32 sysinfo(int kind, bool open, bool name, u32 number, char *o, size_t cap) {
    if (!name) return snprintf(o, cap, "%u", open ? opened(kind) : kind == D_NONE ? (u32)COUNT(kinds) : 1), 0;
    if (!number) return E_RANGE;
    if (!open) { if (kind != D_NONE) { if (number > 1) return E_RANGE; return snprintf(o, cap, "%s", kinds[kind].name), 0; } if (number > (u32)COUNT(kinds)) return E_RANGE; return snprintf(o, cap, "%s", kinds[number - 1].name), 0; }
    u32 e = E_RANGE; pthread_mutex_lock(&mu); for (Dev *d = devs; d; d = d->next) if ((kind == D_NONE || d->kind == kind) && !--number) { snprintf(o, cap, "%s", d->alias); e = 0; break; } pthread_mutex_unlock(&mu);
    return e;
}
static u32 s_put(Dev *d, const Words *t) {
    const int at = find(t, 2, "at"); const bool window = find(t, 2, "window") >= 0; i32 r[4] = { 0, 0, d->in.w, d->in.h };
    if (!d->in.video) return E_UNSUPPORTED;
    if (find(t, 2, "source") >= 0) return 0; // vùng nguồn: luôn là cả hình
    if (at < 0) { if (!window) mfp_window(d->p, d->hwnd, NULL); return 0; }
    for (int i = 0; i < 4; i++) { u32 v; if (at + 1 + i >= t->n || !number(t->w[at + 1 + i], &v)) return E_INTEGER; r[i] = (i32)v; }
    dev_put(d, r, window);
    return 0;
}
static u32 send_string(const char *s, char *o, size_t cap, u64 notify_to) {
    Words t; u32 e = split(s, &t), v = 0; if (e) return e;
    if (!t.n) return E_EMPTY;
    const char *k = t.w[0], *name = t.n > 1 ? t.w[1] : NULL; const bool wait = t.n > 2 && find(&t, 2, "wait") >= 0; const u64 note = t.n > 2 && find(&t, 2, "notify") >= 0 ? notify_to : 0;
    sweep();
    if (!name) return E_NONAME;
    if (IS("sysinfo")) {
        const int kind = !strcasecmp(name, "all") ? D_NONE : kind_named(name); if (kind == D_NONE && strcasecmp(name, "all")) return E_NAME;
        const int nm = find(&t, 2, "name"); const bool open = find(&t, 2, "open") >= 0; if (nm >= 0 && (nm + 1 >= t.n || !number(t.w[nm + 1], &v))) return E_INTEGER;
        if (nm < 0 && find(&t, 2, "quantity") < 0) return E_PARAM;
        return sysinfo(kind, open, nm >= 0, v, o, cap);
    }
    if (IS("open")) {
        Open p = { .name = name }; u32 id = 0; int i;
        if ((i = find(&t, 2, "type")) >= 0) { if (i + 1 >= t.n) return E_STRING; p.type = t.w[i + 1]; }
        if ((i = find(&t, 2, "alias")) >= 0) { if (i + 1 >= t.n) return E_STRING; p.alias = t.w[i + 1]; }
        if ((i = find(&t, 2, "parent")) >= 0) { if (i + 1 >= t.n || !number(t.w[i + 1], &v)) return E_INTEGER; p.parent = v; }
        if ((i = find(&t, 2, "style")) >= 0 && i + 1 < t.n) { p.has_style = true; p.style = !strcasecmp(t.w[i + 1], "child") ? 0x40000000u : !strcasecmp(t.w[i + 1], "popup") ? 0x80000000u : !strcasecmp(t.w[i + 1], "overlapped") ? 0x00cf0000u : number(t.w[i + 1], &v) ? v : 0; }
        if ((e = dev_open(&p, &id))) return e;
        snprintf(o, cap, "%u", id); if (note) gui_post(note, 0x3b9, 1, id);
        return 0;
    }
    if (!strcasecmp(name, "all")) {
        if (!IS("close") && !IS("stop") && !IS("pause") && !IS("resume")) return E_ALL;
        for (u32 last = ~0u;;) { // từ mới tới cũ
            pthread_mutex_lock(&mu); Dev *d = devs; while (d && d->id >= last) d = d->next; if (d) d->refs++, last = d->id; pthread_mutex_unlock(&mu);
            if (!d) return 0;
            if (IS("close")) drop_dev(d); else if (IS("resume")) dev_resume(d); else dev_halt(d, IS("stop") ? P_STOP : P_PAUSE);
            put_dev(d);
        }
    }
    Dev *d = get_dev(0, name); bool fresh = false;
    if (!d) { // Windows mở ngầm khi tên là một tệp có đuôi quen
        if (!IS("play") || kind_of_file(name) == D_NONE) return E_NAME;
        const Open p = { .name = name }; u32 id = 0; if ((e = dev_open(&p, &id))) return e;
        if (!(d = get_dev(id, NULL))) return E_NAME;
        fresh = true;
    }
    if (IS("play")) {
        bool hf, ht; u32 from = 0, to = 0;
        if (!arg_number(&t, 2, "from", &hf, &from) || !arg_number(&t, 2, "to", &ht, &to)) e = E_INTEGER;
        else { d->once = fresh; e = dev_play(d, hf, from, ht, to, find(&t, 2, "repeat") >= 0, find(&t, 2, "fullscreen") >= 0, wait, note); }
        if (e && fresh) drop_dev(d);
        put_dev(d); return e;
    }
    if (IS("close")) drop_dev(d);
    else if (IS("stop")) e = dev_halt(d, P_STOP);
    else if (IS("pause")) e = dev_halt(d, P_PAUSE);
    else if (IS("resume")) e = dev_resume(d);
    else if (IS("seek")) {
        bool has; if (!arg_number(&t, 2, "to", &has, &v)) { const int i = find(&t, 2, "to"); const char *w = i + 1 < t.n ? t.w[i + 1] : ""; e = !strcasecmp(w, "start") ? dev_seek(d, 0) : !strcasecmp(w, "end") ? dev_seek(d, d->in.dur) : E_INTEGER; } else e = has ? dev_seek(d, from_units(d, v)) : E_PARAM;
    } else if (IS("status")) e = s_status(d, &t, o, cap);
    else if (IS("set")) e = s_set(d, &t);
    else if (IS("setaudio")) e = s_setaudio(d, &t);
    else if (IS("capability")) e = s_capability(d, &t, o, cap);
    else if (IS("info")) snprintf(o, cap, "%s", find(&t, 2, "file") >= 0 ? d->file : kinds[d->kind].product);
    else if (IS("put")) e = s_put(d, &t);
    else if (IS("window")) {
        int i; if (!d->in.video) e = E_UNSUPPORTED;
        else if ((i = find(&t, 2, "handle")) >= 0) { if (i + 1 < t.n && !strcasecmp(t.w[i + 1], "default")) dev_window(d, 0); else if (i + 1 < t.n && number(t.w[i + 1], &v)) dev_window(d, v); else e = E_INTEGER; }
        else if ((i = find(&t, 2, "state")) >= 0 && i + 1 < t.n) show(d, !strcasecmp(t.w[i + 1], "hide") ? 0 : 5);
        else if ((i = find(&t, 2, "text")) >= 0 && i + 1 < t.n && d->own) call("user32", "SetWindowTextA", 2, (const u64[]){ d->hwnd, (u64)t.w[i + 1] });
    } else if (IS("where")) { i32 r[4] = { 0, 0, d->in.w, d->in.h }; if (!d->in.video) e = E_UNSUPPORTED; else { int w, h; if (find(&t, 2, "source") < 0 && client_size(d->hwnd, &w, &h)) r[2] = w, r[3] = h; snprintf(o, cap, "%d %d %d %d", r[0], r[1], r[2], r[3]); } }
    else if (IS("cue") || IS("update") || IS("realize") || IS("configure") || IS("setvideo") || IS("signal") || IS("break") || IS("load") || IS("freeze") || IS("unfreeze")) e = 0;
    else if (IS("record") || IS("save") || IS("delete") || IS("step") || IS("spin") || IS("copy") || IS("cut") || IS("paste") || IS("capture") || IS("escape")) e = E_UNSUPPORTED;
    else e = E_COMMAND;
    if (!e && note && !IS("close")) gui_post(note, 0x3b9, 1, d->id);
    put_dev(d);
    return e;
}
static u64 give(Cpu *c, const char *s, bool wide) { // đưa kết quả ra bộ đệm của chương trình
    if (!arg(c, 1) || !U32(2)) return 0;
    if (wide) { a2w(s, -1, P(u16, 1), U32(2)); P(u16, 1)[U32(2) - 1] = 0; } else snprintf(P(char, 1), U32(2), "%s", s);
    return strlen(s) >= U32(2) ? E_SMALL : 0;
}
static u64 string_api(Cpu *c, bool wide) { // (lệnh, *kết quả, cỡ, cửa sổ nhận MM_MCINOTIFY)
    char s[2048], o[1200] = ""; if (!arg(c, 0)) return E_EMPTY;
    if (wide) w2a(P(u16, 0), -1, s, sizeof s); else snprintf(s, sizeof s, "%s", P(char, 0));
    const u32 e = send_string(s, o, sizeof o, arg(c, 3)); const u64 r = give(c, o, wide);
    if (e) log_api("MCI: \"%s\" lỗi %u", s, e);
    return e ? e : r;
}
u64 mci_mciSendStringA(Cpu *c) { return string_api(c, false); } u64 mci_mciSendStringW(Cpu *c) { return string_api(c, true); }
u64 mci_mciExecute(Cpu *c) { char o[1200]; return arg(c, 0) && !send_string(P(char, 0), o, sizeof o, 0); }

// ---- mciSendCommand: khối tham số xếp sát, ô con trỏ 4 byte trong chương trình 32 bit ----
extern bool wow_on; // decode.c
static u64 cell(const u8 *p, int before, int at) { u64 v = 0; memcpy(&v, p + (wow_on ? 4 * before : 8 * before) + at, wow_on ? 4 : 8); return v; } // ô cỡ con trỏ đứng sau `before` ô cùng loại và `at` byte khác
static u32 word(const u8 *p, int before, int at) { u32 v; memcpy(&v, p + (wow_on ? 4 : 8) * before + at, 4); return v; }
static void put_word(u8 *p, int before, int at, u32 v) { memcpy(p + (wow_on ? 4 : 8) * before + at, &v, 4); }
static void put_cell(u8 *p, int before, int at, u64 v) { memcpy(p + (wow_on ? 4 * before : 8 * before) + at, &v, wow_on ? 4 : 8); }
static const char *text(u64 at, bool wide, char *b, size_t cap) { if (!at) return NULL; if (wide) w2a((const u16 *)at, -1, b, cap); else snprintf(b, cap, "%s", (const char *)at); return b; }
static u32 text_out(u64 at, u32 n, const char *s, bool wide) { if (!at || !n) return E_NULL; if (wide) { if (!(n /= 2)) return E_NULL; a2w(s, -1, (u16 *)at, n); ((u16 *)at)[n - 1] = 0; } else snprintf((char *)at, n, "%s", s); return strlen(s) >= n ? E_SMALL : 0; }
static u32 c_open(u8 *p, u32 f, bool wide) { // { gọi lại, số thiết bị, kiểu, tệp, bí danh, kiểu cửa sổ, cha }
    char type[64], file[1024], alias[128]; Open o = { 0 }; u32 id = 0; if (!p) return E_NULL;
    if (f & 0x2000) { const u64 t = cell(p, 1, 4); if (f & 0x1000) { for (int i = 0; i < COUNT(kinds); i++) if (kinds[i].devtype == (t & 0xffff)) o.type = kinds[i].name; if (!o.type) return E_NODRIVER; } else o.type = text(t, wide, type, sizeof type); }
    if (f & 0x200 && !(f & 0x800)) o.name = text(cell(p, 2, 4), wide, file, sizeof file);
    if (f & 0x400) o.alias = text(cell(p, 3, 4), wide, alias, sizeof alias);
    if (f & 0x10000) o.has_style = true, o.style = word(p, 4, 4);
    if (f & 0x20000) o.parent = cell(p, 4, 8);
    if (!o.name) { if (!o.type) return E_NONAME; o.name = o.type; if (kind_named(o.type) == D_WAVE || kind_named(o.type) == D_MPEG || kind_named(o.type) == D_AVI) return E_NEEDFILE; }
    const u32 e = dev_open(&o, &id); if (!e) put_word(p, 1, 0, id);
    return e;
}
static u32 c_status(Dev *d, u8 *p, u32 f) { // { gọi lại, kết quả, mục, đoạn }
    if (!p) return E_NULL;
    if (!(f & 0x100)) return E_PARAM;
    const u32 item = word(p, 2, 0); u64 r = 0;
    switch (item) {
    case 1: r = to_units(d, d->in.dur); break;
    case 2: r = f & 0x210 ? 0 : now_at(d); break;      // MCI_STATUS_START, MCI_TRACK
    case 3: case 8: r = 1; break;
    case 4: r = (u64)mode_of(d); break;
    case 5: case 7: r = 1; break;
    case 6: r = (u64)d->fmt; break;
    default:
        if (d->kind == D_WAVE) { const u32 w[] = { 1, (u32)d->in.ch, (u32)d->in.rate, (u32)(d->in.rate * d->in.ch * 2), (u32)d->in.ch * 2, 16 }; if (item - 0x4001 >= 6u) return E_UNSUPPORTED; r = w[item - 0x4001]; }
        else if (item == 0x4001) r = d->hwnd; else if (item == 0x4003) r = (u64)d->speed; else if (item == 0x4019) r = (u64)(f & 0x200000 ? d->vol[0] : f & 0x400000 ? d->vol[1] : (d->vol[0] + d->vol[1]) / 2); else return E_UNSUPPORTED;
    }
    put_cell(p, 1, 0, r);
    return 0;
}
static u32 c_set(Dev *d, const u8 *p, u32 f) { // { gọi lại, khuôn thời gian, kênh[, khuôn tệp, tốc độ] }
    u32 e = 0; if (!p) return E_NULL;
    if (f & 0x300) return E_UNSUPPORTED;
    if (f & 0x400 && (e = dev_format(d, (int)word(p, 1, 0)))) return e;
    if (f & 0x800 && f & 0x6000) { const u32 ch = word(p, 1, 4); const bool off = f & 0x4000; if (ch != 2) d->muted[0] = off; if (ch != 1) d->muted[1] = off; apply_volume(d); }
    if (f & 0x20000 && d->kind != D_WAVE) e = dev_speed(d, word(p, 1, 12));
    return e;
}
static u32 c_caps(Dev *d, u8 *p) { // { gọi lại, kết quả, mục }
    if (!p) return E_NULL;
    const u32 item = word(p, 1, 4); u32 r;
    switch (item) { case 1: case 7: case 9: r = 0; break; case 2: r = d->in.audio || d->kind == D_MPEG; break; case 3: r = d->kind != D_WAVE; break; case 4: r = kinds[d->kind].devtype; break; case 5: case 6: case 8: r = 1; break; default: r = 0; }
    put_word(p, 1, 0, r);
    return 0;
}
static u32 run_command(Dev *d, u32 msg, u32 f, u8 *p, bool wide) {
    const u64 note = f & 1 && p ? cell(p, 0, 0) & 0xffffffffu : 0; u32 e = 0; const i32 *r;
    switch (msg) {
    case 0x804: drop_dev(d); break;
    case 0x806: return !p && f & 13 ? E_NULL : dev_play(d, f & 4, f & 4 ? word(p, 1, 0) : 0, f & 8, f & 8 ? word(p, 1, 4) : 0, f & 0x10000 && d->kind != D_WAVE, f & 0x02000000 && d->kind == D_AVI, f & 2, note);
    case 0x807: e = f & 0x100 ? dev_seek(d, 0) : f & 0x200 ? dev_seek(d, d->in.dur) : f & 8 ? p ? dev_seek(d, from_units(d, word(p, 1, 0))) : E_NULL : E_PARAM; break;
    case 0x808: e = dev_halt(d, P_STOP); break;
    case 0x809: e = dev_halt(d, P_PAUSE); break;
    case 0x855: e = dev_resume(d); break;
    case 0x80a: e = p ? text_out(cell(p, 1, 0), word(p, 2, 0), f & 0x200 ? d->file : kinds[d->kind].product, wide) : E_NULL; break;
    case 0x80b: e = c_caps(d, p); break;
    case 0x80d: e = c_set(d, p, f); break;
    case 0x814: e = c_status(d, p, f); break;
    case 0x873: // MCI_SETAUDIO { gọi lại, mục, trị }
        if (!p) e = E_NULL;
        else if (f & 0x00800000 && f & 0x01000000 && word(p, 1, 0) == 0x4002) e = dev_volume(d, f & 0x200000 ? 0 : f & 0x400000 ? 1 : 2, word(p, 1, 4));
        else if (f & 0x6000) { const bool off = f & 0x4000; if (!(f & 0x400000)) d->muted[0] = off; if (!(f & 0x200000)) d->muted[1] = off; apply_volume(d); }
        else e = E_UNSUPPORTED;
        break;
    case 0x841: // MCI_WINDOW { gọi lại, cửa sổ, lệnh hiện, chữ }
        if (!p) e = E_NULL;
        else if (!d->in.video) e = E_UNSUPPORTED;
        else { if (f & 0x10000) dev_window(d, cell(p, 1, 0)); if (f & 0x40000) show(d, word(p, 2, 0)); }
        break;
    case 0x842: // MCI_PUT { gọi lại, vùng }: với thiết bị phim số, hai số sau là rộng và cao
        if (!p) e = E_NULL; else if (!d->in.video) e = E_UNSUPPORTED;
        else if (f & 0x20000) e = 0; else if (!(f & 0x10000)) mfp_window(d->p, d->hwnd, NULL);
        else { i32 q[4]; r = (const i32 *)(p + (wow_on ? 4 : 8)); memcpy(q, r, 16); dev_put(d, q, f & 0x200000); }
        break;
    case 0x843: if (!p) e = E_NULL; else if (!d->in.video) e = E_UNSUPPORTED; else { i32 q[4] = { 0, 0, d->in.w, d->in.h }; int w, h; if (!(f & 0x20000) && client_size(d->hwnd, &w, &h)) q[2] = w, q[3] = h; memcpy(p + (wow_on ? 4 : 8), q, 16); } break;
    case 0x830: case 0x840: case 0x844: case 0x845: case 0x850: case 0x854: case 0x876: case 0x811: break; // cue, realize, freeze, unfreeze, load, update, setvideo, break
    case 0x805: case 0x80c: case 0x80e: case 0x80f: case 0x813: case 0x851: case 0x852: case 0x853: case 0x856: e = E_UNSUPPORTED; break;
    default: e = E_COMMAND;
    }
    if (!e && note && msg != 0x804) gui_post(note, 0x3b9, 1, d->id);
    return e;
}
static u64 command_api(Cpu *c, bool wide) { // (số thiết bị, lệnh, cờ, khối tham số)
    const u32 id = U32(0), msg = U32(1), f = U32(2); u8 *p = P(u8, 3); u32 e;
    sweep();
    if (msg == 0x803) e = c_open(p, f, wide);
    else if (msg == 0x810) { // MCI_SYSINFO { gọi lại, bộ đệm, cỡ, số thứ tự, loại thiết bị }
        char o[256]; int kind = D_NONE; if (!p) return E_NULL;
        const u32 type = word(p, 2, 8); for (int i = 0; i < COUNT(kinds) && id != 0xffffffffu; i++) if (kinds[i].devtype == type) kind = i;
        if (f & 0x100) { const u64 at = cell(p, 1, 0); const u32 v = f & 0x200 ? opened(kind) : kind == D_NONE ? (u32)COUNT(kinds) : 1; if (!at || word(p, 2, 0) < 4) e = E_NULL; else memcpy((void *)at, &v, 4), e = 0; }
        else if (!(e = sysinfo(kind, f & 0x200, true, word(p, 2, 4), o, sizeof o))) e = text_out(cell(p, 1, 0), word(p, 2, 0), o, wide);
    } else if (id == 0xffffffffu) { if (msg != 0x804 && msg != 0x808 && msg != 0x809 && msg != 0x855) return E_ALL; char o[8]; e = send_string(msg == 0x804 ? "close all" : msg == 0x808 ? "stop all" : msg == 0x809 ? "pause all" : "resume all", o, sizeof o, 0); }
    else { Dev *d = get_dev(id, NULL); if (!d) return E_ID; e = run_command(d, msg, f, p, wide); put_dev(d); }
    if (e) log_api("MCI: lệnh %#x cờ %#x lỗi %u", msg, f, e);
    return e;
}
u64 mci_mciSendCommandA(Cpu *c) { return command_api(c, false); } u64 mci_mciSendCommandW(Cpu *c) { return command_api(c, true); }
static u64 id_api(Cpu *c, bool wide) { char b[1024]; const char *s = text(arg(c, 0), wide, b, sizeof b); if (!s) return 0; if (!strcasecmp(s, "all")) return 0xffffffffu; Dev *d = get_dev(0, s); const u32 id = d ? d->id : 0; if (d) put_dev(d); return id; }
u64 mci_mciGetDeviceIDA(Cpu *c) { return id_api(c, false); } u64 mci_mciGetDeviceIDW(Cpu *c) { return id_api(c, true); }
u64 mci_mciGetCreatorTask(Cpu *c) { Dev *d = get_dev(U32(0), NULL); if (!d) return 0; put_dev(d); return call("kernel32", "GetModuleHandleW", 1, (const u64[]){ 0 }); }
u64 mci_mciGetYieldProc(Cpu *c) { (void)c; return 0; } u64 mci_mciSetYieldProc(Cpu *c) { Dev *d = get_dev(U32(0), NULL); if (!d) return 0; put_dev(d); return 1; } // lệnh wait không gọi hàm nhường: luồng khác vẫn chạy
static u64 error_api(Cpu *c, bool wide) {
    static const struct { u16 code; const char *s; } t[] = {
        { 257, "Invalid MCI device ID. Use the ID returned when opening the MCI device." }, { 259, "The driver cannot recognize the specified command parameter." }, { 261, "The driver cannot recognize the specified command." }, { 262, "There is a problem with your media device. Make sure it is working correctly or contact the device manufacturer." },
        { 263, "The specified device is not open or is not recognized by MCI." }, { 264, "There is not enough memory available for this task. Quit one or more applications to increase available memory, and then try again." }, { 265, "The device name is already being used as an alias by this application. Use a unique alias." }, { 266, "There is an undetectable problem in loading the specified device driver." },
        { 267, "No command was specified." }, { 268, "The output string was too large to fit in the return buffer. Increase the size of the buffer." }, { 269, "The specified command requires a character-string parameter. Please provide one." }, { 270, "The specified integer is invalid for this command." }, { 273, "The specified command requires a parameter. Please supply one." },
        { 274, "The MCI device you are using does not support the specified command." }, { 275, "Cannot find the specified file. Make sure the path and filename are correct." }, { 276, "The device driver is not ready." }, { 277, "A problem occurred in initializing MCI. Try restarting Windows." }, { 279, "Cannot use 'all' as the device name with the specified command." },
        { 281, "Cannot determine the device type from the given filename extension." }, { 282, "The specified parameter is out of range for the specified command." }, { 289, "The specified alias is already being used in this application. Use a unique alias." }, { 292, "The specified command requires an alias, file, driver, or device name. Please supply one." },
        { 293, "The specified value for the time format is invalid. Refer to the MCI documentation for valid formats." }, { 294, "A closing double-quotation mark is missing from the parameter value. Please supply one." }, { 296, "The specified file cannot be played on the specified MCI device. The file may be corrupt, or not in the correct format." }, { 297, "A null parameter block was passed to MCI." },
        { 304, "The filename is invalid. Make sure the filename is correct and specify it again." }, { 306, "The specified MCI device is not installed on the system." }, { 343, "There are no MIDI devices installed on the system." } };
    const u32 e = U32(0); if (!arg(c, 1) || !U32(2)) return 0;
    if (e < 256) return !call("winmm", wide ? "waveOutGetErrorTextW" : "waveOutGetErrorTextA", 3, (const u64[]){ e, arg(c, 1), U32(2) }); // mã MMSYSERR
    for (int i = 0; i < COUNT(t); i++) if (t[i].code == e) { give(c, t[i].s, wide); return 1; }
    return 0;
}
u64 mci_mciGetErrorStringA(Cpu *c) { return error_api(c, false); } u64 mci_mciGetErrorStringW(Cpu *c) { return error_api(c, true); }
