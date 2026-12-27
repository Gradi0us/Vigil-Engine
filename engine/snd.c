// Bộ trộn tiếng chung: lấy tiếng từ các nguồn, đổi tần số, trộn về 48 kHz hai kênh số thực, đưa ra máy.
// Đầu ra: AAudio trên Android, tệp WAV khi có VIGIL_WAV=tep.wav, còn lại là đồng hồ câm chạy đúng nhịp thật.
#include "snd.h"
#include "bo_nho.h"
#include "toi_uu.h"
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <sched.h>
#include <sys/resource.h>
#include <time.h>
#include <unistd.h>
#ifdef __ANDROID__
#include <aaudio/AAudio.h>
#include <dlfcn.h>
#endif

typedef float V4 __attribute__((vector_size(16), aligned(4), may_alias));
#define VOICE_MAX 512

u64 snd_now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (u64)t.tv_sec * 1000000000u + (u64)t.tv_nsec; }

// ======== đổi tần số: sinc có cửa sổ Kaiser, 256 pha, nội suy giữa hai pha ========

enum { PHASES = 256, HALF = 16, HALF_MAX = 128, KERNELS = 13, CAP = 2560 };
struct SndKernel { int half; float c[]; };          // c[pha][2 * half]
static SndKernel *_Atomic kernels[KERNELS];
static pthread_mutex_t kernel_mu = PTHREAD_MUTEX_INITIALIZER;

// Một bộ đổi tần còn sống có thể đang đọc bất kỳ bộ lọc nào.
static unsigned rs_live;
static size_t filter_bytes;
static void filter_shrink(int level) {
    (void)level;
    if (pthread_mutex_trylock(&kernel_mu)) return;
    if (!rs_live) {
        for (int i = 0; i < KERNELS; i++) free(atomic_exchange(&kernels[i], NULL));
        filter_bytes = 0;
        ram_sample(Z_SOUND, 0, 0);
    }
    pthread_mutex_unlock(&kernel_mu);
}
static void filter_pin(bool add) {
    pthread_mutex_lock(&kernel_mu);
    if (add) rs_live++; else rs_live--;
    ram_touch(Z_SOUND);
    atomic_store(&ram_zones[Z_SOUND].used, rs_live ? filter_bytes : 0);
    pthread_mutex_unlock(&kernel_mu);
}
static double bessel0(double x) { double s = 1, t = 1; for (int k = 1; k < 40; k++) { t *= x / (2 * k); s += t * t; } return s; }
static SndKernel *kernel_get(double step) {         // hạ tần số thì phải cắt thấp hơn, tức là bộ lọc dài hơn
    int k = step <= 1.0001 ? 0 : (int)ceil(log2(step) * 4);
    if (k >= KERNELS) k = KERNELS - 1;
    SndKernel *r = atomic_load(&kernels[k]);
    if (r) return r;
    pthread_mutex_lock(&kernel_mu);
    if (!(r = atomic_load(&kernels[k]))) {
        const double wide = pow(2, k / 4.), cut = 0.92 / wide, beta = 8.5, top = bessel0(beta);
        const int half = ((int)ceil(HALF * wide) + 1) & ~1, taps = 2 * half;
        if ((r = malloc(sizeof *r + sizeof(float) * (size_t)((PHASES + 1) * taps)))) {
            r->half = half;
            for (int p = 0; p <= PHASES; p++) {
                double sum = 0, v[2 * HALF_MAX];
                for (int i = 0; i < taps; i++) {
                    const double t = i - (half - 1) - (double)p / PHASES, u = t / half, a = M_PI * t * cut;
                    v[i] = fabs(u) >= 1 ? 0 : (fabs(a) < 1e-9 ? 1 : sin(a) / a) * bessel0(beta * sqrt(1 - u * u)) / top;
                    sum += v[i];
                }
                for (int i = 0; i < taps; i++) r->c[p * taps + i] = (float)(v[i] / sum); // mọi pha cùng độ lợi ở tần số 0
            }
            if (opt_on(OPT_MEM_DYNAMIC)) {
                filter_bytes += sizeof *r + sizeof(float) * (size_t)((PHASES + 1) * taps);
                atomic_store(&ram_zones[Z_SOUND].shrink, filter_shrink);
                ram_sample(Z_SOUND, filter_bytes, filter_bytes);
            }
            atomic_store(&kernels[k], r);
        }
    }
    pthread_mutex_unlock(&kernel_mu);
    return r ? r : atomic_load(&kernels[0]);
}

bool snd_rs_init(SndRs *r, int ch) {
    memset(r, 0, sizeof *r);
    r->ch = ch; r->have = HALF_MAX; r->pos = HALF_MAX;
    r->buf = calloc((size_t)ch * CAP, sizeof(float));
    r->tmp = malloc((size_t)ch * CAP * sizeof(float));
    atomic_init(&r->step, 1.0);
    if (opt_on(OPT_MEM_DYNAMIC) && r->buf) filter_pin(true);
    SndKernel *k = r->buf || !opt_on(OPT_MEM_DYNAMIC) ? kernel_get(1) : NULL;
    atomic_init(&r->kernel, k);
    if (r->buf && r->tmp && k) return true;
    snd_rs_free(r);
    return false;
}
void snd_rs_free(SndRs *r) { if (r->buf && opt_on(OPT_MEM_DYNAMIC)) filter_pin(false); free(r->buf); free(r->tmp); r->buf = r->tmp = NULL; }
void snd_rs_step(SndRs *r, double step) {
    if (!(step > 1e-6)) step = 1e-6;
    if (step > 1024) step = 1024;
    if (fabs(step - 1) < 1e-9) step = 1;
    if (step == atomic_load_explicit(&r->step, memory_order_relaxed)) return;
    atomic_store(&r->kernel, kernel_get(step));
    atomic_store(&r->step, step);
}
double snd_rs_ahead(const SndRs *r) { return r->have - r->pos; }

static float dot(const float *x, const float *c, int taps) {
    V4 s = { 0 }, t = { 0 };
    for (int i = 0; i < taps; i += 8) { s += *(const V4 *)(x + i) * *(const V4 *)(c + i); t += *(const V4 *)(x + i + 4) * *(const V4 *)(c + i + 4); }
    s += t;
    return s[0] + s[1] + s[2] + s[3];
}
static void rs_need(SndRs *r, int need, SndPull pull, void *who) {
    if (need <= r->have) return;
    int drop = (int)r->pos - HALF_MAX; // giữ đủ quá khứ cho bộ lọc dài nhất, để đổi tần số giữa chừng không khựng
    if (drop > r->have) { // tua rất nhanh: phần nhảy qua lấy ra rồi bỏ
        for (int skip = drop - r->have, n; skip > 0; skip -= n) pull(who, r->tmp, n = skip < CAP ? skip : CAP);
        r->pos -= drop; need -= drop; r->have = drop = 0;
    }
    if (drop > 0) {
        for (int c = 0; c < r->ch; c++) memmove(r->buf + c * CAP, r->buf + c * CAP + drop, (size_t)(r->have - drop) * sizeof(float));
        r->have -= drop; r->pos -= drop; need -= drop;
    }
    if (need > CAP) need = CAP;
    const int n = need - r->have;
    pull(who, r->tmp, n);
    for (int c = 0; c < r->ch; c++) { float *d = r->buf + c * CAP + r->have; const float *s = r->tmp + c; for (int i = 0; i < n; i++) d[i] = s[i * r->ch]; }
    r->have = need;
}
static void copy_pull(void *who, float *out, int n) { memcpy(out, ((const float **)who)[0], sizeof(float) * (size_t)n * ((const size_t *)who)[1]); }
void snd_rs_push(SndRs *r, const float *in, int frames) { const void *w[2] = { in, (void *)(size_t)r->ch }; rs_need(r, r->have + frames, copy_pull, w); }
void snd_rs_read(SndRs *r, float *out, int frames, SndPull pull, void *who) {
    const double step = atomic_load(&r->step);
    const SndKernel *k = atomic_load(&r->kernel);
    const int ch = r->ch, taps = 2 * k->half;
    while (frames > 0) {
        if (step == 1 && r->pos == floor(r->pos)) { // cùng tần số: chép thẳng, không trễ
            const int n = frames < CAP - HALF_MAX ? frames : CAP - HALF_MAX;
            rs_need(r, (int)r->pos + n, pull, who);
            for (int c = 0; c < ch; c++) { const float *s = r->buf + c * CAP + (int)r->pos; for (int i = 0; i < n; i++) out[i * ch + c] = s[i]; }
            r->pos += n; out += n * ch; frames -= n;
            continue;
        }
        int n = (int)((CAP - 2 * HALF_MAX - 4) / step);
        n = n < 1 ? 1 : n > frames ? frames : n;
        rs_need(r, (int)(r->pos + (n - 1) * step) + k->half + 1, pull, who);
        for (int i = 0; i < n; i++, r->pos += step) {
            const int at = (int)r->pos;
            const double ph = (r->pos - at) * PHASES;
            const int p = (int)ph;
            const V4 f = { (float)(ph - p), (float)(ph - p), (float)(ph - p), (float)(ph - p) };
            const float *a = k->c + p * taps, *b = a + taps;
            float c[2 * HALF_MAX] __attribute__((aligned(16)));
            for (int j = 0; j < taps; j += 4) { const V4 x = *(const V4 *)(a + j); *(V4 *)(c + j) = x + f * (*(const V4 *)(b + j) - x); }
            for (int q = 0; q < ch; q++) *out++ = dot(r->buf + q * CAP + at - k->half + 1, c, taps);
        }
        frames -= n;
    }
}

// ======== nguồn phát ========

struct SndVoice {
    SndFill fill; void *who;
    int ch, rate0, slot;
    _Atomic double rate;
    _Atomic float l, r;
    _Atomic bool on, count;
    _Atomic u64 taken, under;
    // từ đây xuống chỉ luồng trộn đụng tới, trừ khối mốc giờ đọc qua seq
    SndRs rs;
    float m[2][SND_MAX_CH], cl, cr, last[SND_MAX_CH];
    bool full, ramped;
    int pad;                                        // số khung im lặng nằm cuối đệm của bộ đổi tần số
    _Atomic u32 seq; _Atomic u64 t0; _Atomic double c0, c1, slope;
    _Atomic double shown;
};
static SndVoice *_Atomic voices[VOICE_MAX];
static _Atomic int voice_top, voices_on;
static _Atomic u32 epoch;                           // lẻ: luồng trộn đang ở giữa một lượt
static _Atomic u64 st_blocks, st_under, st_late, st_restart;
static _Atomic float master = 1, peak;
static _Atomic int dev_latency;                     // từ lúc trộn xong tới lúc ra loa, tính bằng khung 48 kHz
static _Atomic bool background;
static const char *_Atomic backend = "chưa mở";
static bool limit;

void snd_downmix(int ch, float m[2][SND_MAX_CH]) {
    const float h = 0.70710678f;
    memset(m, 0, sizeof(float) * 2 * SND_MAX_CH);
    if (ch == 1) { m[0][0] = m[1][0] = 1; return; }
    m[0][0] = m[1][1] = 1;
    const int back = ch == 4 ? 2 : ch >= 5 ? 4 : 0;  // 4: FL FR BL BR. 5.1: FL FR FC LFE BL BR. 7.1: thêm SL SR
    if (ch == 3 || ch >= 5) m[0][2] = m[1][2] = h;
    if (ch == 5) { m[0][3] = m[1][4] = h; return; }
    for (int i = back; back && i + 1 < ch; i += 2) m[0][i] = m[1][i + 1] = h;
    if (ch >= 6) for (int s = 0; s < 2; s++) for (int i = 0; i < ch; i++) m[s][i] *= h; // chừa chỗ để không vỡ tiếng
}

static void device_wake(void);
SndVoice *snd_open(SndFill fill, void *who, int rate, int channels) {
    if (!fill || rate <= 0 || channels < 1 || channels > SND_MAX_CH) return NULL;
    SndVoice *v = calloc(1, sizeof *v);
    if (!v) return NULL;
    if (!snd_rs_init(&v->rs, channels)) { free(v); return NULL; }
    v->fill = fill; v->who = who; v->ch = channels; v->rate0 = rate; v->slot = -1;
    atomic_init(&v->count, true); atomic_init(&v->l, 1); atomic_init(&v->r, 1);
    snd_downmix(channels, v->m);
    snd_rate(v, rate);
    for (int i = 0; i < VOICE_MAX; i++) {
        SndVoice *none = NULL;
        if (!atomic_compare_exchange_strong(&voices[i], &none, v)) continue;
        v->slot = i;
        for (int top = atomic_load(&voice_top); top <= i && !atomic_compare_exchange_weak(&voice_top, &top, i + 1);) {}
        return v;
    }
    snd_rs_free(&v->rs); free(v);
    return NULL;
}
void snd_start(SndVoice *v) { if (!atomic_exchange(&v->on, true)) { atomic_fetch_add(&voices_on, 1); device_wake(); } }
void snd_stop(SndVoice *v) { if (atomic_exchange(&v->on, false)) atomic_fetch_sub(&voices_on, 1); }
void snd_close(SndVoice *v) {
    if (!v) return;
    snd_stop(v);
    atomic_store(&voices[v->slot], NULL);
    const u32 e = atomic_load(&epoch);
    if (e & 1) while (atomic_load(&epoch) == e) nanosleep(&(struct timespec){ 0, 100000 }, NULL); // lượt trộn này có thể còn cầm v
    snd_rs_free(&v->rs);
    free(v);
}
void snd_volume(SndVoice *v, float left, float right) { atomic_store_explicit(&v->l, left, memory_order_relaxed); atomic_store_explicit(&v->r, right, memory_order_relaxed); }
void snd_rate(SndVoice *v, double rate) { atomic_store(&v->rate, rate); snd_rs_step(&v->rs, rate / SND_RATE); }
void snd_count_underruns(SndVoice *v, bool on) { atomic_store(&v->count, on); }
u64 snd_taken(SndVoice *v) { return atomic_load(&v->taken); }
u64 snd_underruns(SndVoice *v) { return atomic_load(v ? &v->under : &st_under); }
double snd_pos(SndVoice *v) {
    u32 s; u64 t0; double c0, c1, slope;
    do {
        while ((s = atomic_load(&v->seq)) & 1) sched_yield();
        t0 = atomic_load(&v->t0); c0 = atomic_load(&v->c0); c1 = atomic_load(&v->c1); slope = atomic_load(&v->slope);
    } while (atomic_load(&v->seq) != s);
    if (!t0) return 0;
    double at = c0 + (double)(snd_now() - t0) * 1e-9 * slope;
    if (at > c1) at = c1;
    double old = atomic_load(&v->shown);
    while (at > old) if (atomic_compare_exchange_weak(&v->shown, &old, at)) return at;
    return old;
}

static void voice_pull(void *who, float *out, int n) {
    SndVoice *v = who;
    int got = v->fill(v->who, out, n, (int)atomic_load_explicit(&v->rate, memory_order_relaxed), v->ch);
    if (got < 0) got = 0;
    if (got > n) got = n;
    atomic_fetch_add_explicit(&v->taken, (u64)got, memory_order_relaxed);
    if (got) memcpy(v->last, out + (got - 1) * v->ch, (size_t)v->ch * sizeof(float));
    for (int i = got; i < n; i++) for (int c = 0; c < v->ch; c++) out[i * v->ch + c] = v->last[c] *= 0.97f; // tắt dần thay vì cắt cụt
    if (got < n) {
        for (int c = 0; c < v->ch; c++) if (fabsf(v->last[c]) < 1e-5f) v->last[c] = 0;
        if (v->full && atomic_load_explicit(&v->count, memory_order_relaxed)) { atomic_fetch_add(&v->under, 1); atomic_fetch_add(&st_under, 1); }
        v->pad = v->pad + n - got < CAP ? v->pad + n - got : CAP;
    } else v->pad = 0;
    v->full = got == n;
}
static double voice_centre(SndVoice *v) { // khung nguồn ứng với mẫu ra kế tiếp
    double ahead = snd_rs_ahead(&v->rs) - v->pad, c = (double)atomic_load_explicit(&v->taken, memory_order_relaxed) - (ahead > 0 ? ahead : 0);
    return c > 0 ? c : 0;
}
static void voice_mix(SndVoice *v, float *mix, int n, u64 now, u64 period) {
    float t[SND_BLOCK * SND_MAX_CH];
    const double before = voice_centre(v);
    snd_rs_read(&v->rs, t, n, voice_pull, v);
    // Bù tối đa 2,5% trong cả khối, kể cả khi loa vừa mở hoặc đổi tuyến.
    const double end = voice_centre(v), rate = atomic_load(&v->rate);
    const double start = atomic_load(&v->t0) ? atomic_load(&v->c1) : before;
    const double step = end - before, target = end - atomic_load(&dev_latency) * rate / SND_RATE;
    const double delta = step > 0 ? fmin(step * 1.025, fmax(step * .975, target - start))
                                  : fmin(end - start, rate * n / SND_RATE); // phát nốt đuôi khi nguồn đã hết
    atomic_fetch_add(&v->seq, 1);
    atomic_store(&v->t0, now); atomic_store(&v->c0, start);
    atomic_store(&v->c1, fmin(end, start + delta));
    atomic_store(&v->slope, delta * 1e9 / period);
    atomic_fetch_add(&v->seq, 1);
    const float l = atomic_load_explicit(&v->l, memory_order_relaxed), r = atomic_load_explicit(&v->r, memory_order_relaxed);
    if (!v->ramped) { v->ramped = true; v->cl = l; v->cr = r; }
    const float dl = (l - v->cl) / (float)n, dr = (r - v->cr) / (float)n; // trượt âm lượng trong một khối, khỏi nghe tiếng lách tách
    float gl = v->cl, gr = v->cr;
    if (v->ch == 2) for (int i = 0; i < n; i++) { mix[2 * i] += t[2 * i] * (gl += dl); mix[2 * i + 1] += t[2 * i + 1] * (gr += dr); }
    else if (v->ch == 1) for (int i = 0; i < n; i++) { mix[2 * i] += t[i] * (gl += dl); mix[2 * i + 1] += t[i] * (gr += dr); }
    else for (int i = 0; i < n; i++) {
        float a = 0, b = 0;
        for (int c = 0; c < v->ch; c++) { a += t[i * v->ch + c] * v->m[0][c]; b += t[i * v->ch + c] * v->m[1][c]; }
        mix[2 * i] += a * (gl += dl); mix[2 * i + 1] += b * (gr += dr);
    }
    v->cl = l; v->cr = r;
}
// Thu lại tiếng đang phát (loopback): giữ nửa giây cuối đã trộn, chỉ khi có người hỏi
enum { LOOP_FRAMES = 24000 };
static float *_Atomic loop_buf; static _Atomic u64 loop_n;
bool snd_loop_open(void) {
    if (atomic_load(&loop_buf)) return true;
    float *p = calloc(LOOP_FRAMES, 8), *none = NULL; if (!p) return false;
    if (!atomic_compare_exchange_strong(&loop_buf, &none, p)) free(p); // người khác vừa mở trước
    return true;
}
u64 snd_loop_now(void) { return atomic_load_explicit(&loop_n, memory_order_acquire); }
void snd_loop_read(u64 *at, float *out, int n) { // luồng trộn gọi. Thiếu thì là im lặng, tụt quá xa thì nhảy tới chỗ còn dữ liệu
    const float *b = atomic_load(&loop_buf); const u64 have = snd_loop_now(); if (have - *at > LOOP_FRAMES - 2 * SND_BLOCK) *at = have > SND_BLOCK ? have - SND_BLOCK : 0;
    for (int i = 0; i < n; i++) { const bool ok = b && *at < have; const u32 k = (u32)(*at % LOOP_FRAMES); out[2 * i] = ok ? b[2 * k] : 0; out[2 * i + 1] = ok ? b[2 * k + 1] : 0; *at += ok; }
}
static void mix_block(float *out, int n, u64 period) { // n <= SND_BLOCK
    const u64 now = snd_now();
    memset(out, 0, (size_t)n * 2 * sizeof(float));
    atomic_fetch_add(&epoch, 1);
    const int top = atomic_load(&voice_top);
    for (int i = 0; i < top; i++) {
        SndVoice *v = atomic_load(&voices[i]);
        if (v && atomic_load(&v->on)) voice_mix(v, out, n, now, period);
    }
    atomic_fetch_add(&epoch, 1);
    const float g = atomic_load_explicit(&master, memory_order_relaxed);
    float top_level = 0;
    for (int i = 0; i < 2 * n; i++) {
        float x = out[i] * g, a = fabsf(x);
        if (limit && a > 0.8f) x = copysignf(0.8f + 0.2f * tanhf((a - 0.8f) * 5), x);
        x = x >= -1 && x <= 1 ? x : x > 1 ? 1 : x < -1 ? -1 : 0; // NaN thành im lặng
        if (a > top_level) top_level = a;
        out[i] = x;
    }
    atomic_store_explicit(&peak, top_level < 1 ? top_level : 1, memory_order_relaxed);
    float *lb = atomic_load(&loop_buf); if (lb) { const u64 at = atomic_load_explicit(&loop_n, memory_order_relaxed); for (int i = 0; i < n; i++) { const u32 k = (u32)((at + (u64)i) % LOOP_FRAMES); lb[2 * k] = out[2 * i]; lb[2 * k + 1] = out[2 * i + 1]; } atomic_store_explicit(&loop_n, at + (u64)n, memory_order_release); }
    atomic_fetch_add_explicit(&st_blocks, 1, memory_order_relaxed);
}

void snd_master(float g) { atomic_store(&master, g); }
float snd_peak(void) { return atomic_load(&voices_on) ? atomic_load(&peak) : 0; }
int snd_latency_frames(void) { return SND_BLOCK + atomic_load(&dev_latency); }
void snd_stats(SndStats *s) { *s = (SndStats){ atomic_load(&backend), atomic_load(&st_blocks), atomic_load(&st_under), atomic_load(&st_late), atomic_load(&st_restart), snd_latency_frames(), atomic_load(&voices_on) }; }

// ======== đầu ra ========

static pthread_mutex_t dev_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t dev_cv;
static bool dev_thread;
static int wav = -1; static u32 wav_bytes;

static void wav_header(void) { // ghi lại sau mỗi khối: chương trình bị cắt ngang thì tệp vẫn đọc được
    u8 h[44] = "RIFF....WAVEfmt \x10\0\0\0\x01\0\x02\0\x80\xbb\0\0\0\xee\x02\0\x04\0\x10\0data";
    const u32 all = wav_bytes + 36;
    memcpy(h + 4, &all, 4); memcpy(h + 40, &wav_bytes, 4);
    if (pwrite(wav, h, 44, 0) != 44) { close(wav); wav = -1; }
}
static void wav_write(const float *x, int n) {
    i16 s[SND_BLOCK * 2];
    for (int i = 0; i < 2 * n; i++) s[i] = (i16)lrintf(x[i] * 32767);
    if (pwrite(wav, s, (size_t)n * 4, 44 + (off_t)wav_bytes) == n * 4) wav_bytes += (u32)n * 4;
    wav_header();
}

static void sleep_until(u64 t) { const struct timespec s = { (time_t)(t / 1000000000u), (long)(t % 1000000000u) }; while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &s, NULL) == EINTR) {} }
typedef struct { _Atomic bool done, ready; } Opening;
// Khi mở loa, giữ nhịp tới lúc cả luồng mở và lượt lấy đầu tiên đều xong.
static u64 run_clock(const Opening *opening, u64 longest) {
    float out[SND_BLOCK * 2];
    const u64 period = 1000000000ull * SND_BLOCK / SND_RATE, start = snd_now();
    u64 next = start, quiet = start, deadline = 0;
    for (;;) {
        const u64 now = snd_now();
        if (opening) {
            if (atomic_load(&opening->done)) {
                if (!deadline) deadline = now + 1000000000u;
                if (atomic_load(&opening->ready) || now >= deadline) return next;
            }
        } else {
            if (atomic_load(&voices_on)) quiet = now;
            else if (now - quiet > 2000000000u) return next;
            if (longest && now - start >= longest) return next;
        }
        if (now > next + 200000000u) { atomic_fetch_add(&st_late, 1); next = now; } // tiến trình vừa bị dừng: bỏ quãng đó, không phát bù
        if (now < next) { sleep_until(next); continue; }
        mix_block(out, SND_BLOCK, period);
        if (wav >= 0) wav_write(out, SND_BLOCK);
        next += period;
    }
}

#if defined(__ANDROID__) || defined(SND_CLOCK_TEST)
enum { RING_FRAMES = 32 * SND_BLOCK };
static struct {
    float data[2 * RING_FRAMES];
    _Atomic u64 written, read;
    _Atomic int request;
    double level;
} ring;

static void ring_reset(void) { // chỉ khi loa đã đóng
    atomic_store(&ring.written, 0);
    atomic_store(&ring.read, 0);
    atomic_store(&ring.request, 0);
    ring.level = 0;
}
static void ring_read(float *out, int n) {
    atomic_store(&ring.request, n);
    const u64 r = atomic_load_explicit(&ring.read, memory_order_relaxed);
    const int have = (int)(atomic_load_explicit(&ring.written, memory_order_acquire) - r);
    const int take = have < n ? have : n, at = (int)(r % RING_FRAMES);
    const int first = take < RING_FRAMES - at ? take : RING_FRAMES - at;
    memcpy(out, ring.data + 2 * at, (size_t)first * 2 * sizeof(float));
    if (take > first) memcpy(out + 2 * first, ring.data, (size_t)(take - first) * 2 * sizeof(float));
    atomic_store_explicit(&ring.read, r + take, memory_order_release);
    if (take < n) {
        memset(out + 2 * take, 0, (size_t)(n - take) * 2 * sizeof(float));
        atomic_fetch_add_explicit(&st_under, 1, memory_order_relaxed);
    }
}
static int ring_pending(void) {
    return (int)(atomic_load(&ring.written) - atomic_load_explicit(&ring.read, memory_order_acquire));
}
static void ring_latency(int hardware, int pending) {
    // Lọc tổng hai đệm vì mỗi lượt lấy chuyển khung từ đệm này sang đệm kia.
    int l = hardware + pending;
    l = l < 0 ? 0 : l > SND_RATE ? SND_RATE : l;
    const int old = atomic_load(&dev_latency);
    atomic_store(&dev_latency, old ? (15 * old + l + 8) / 16 : l);
}
static u64 ring_tick(void) {
    const u64 period = 1000000000ull * SND_BLOCK / SND_RATE;
    const int queued = ring_pending();
    if (queued > RING_FRAMES - SND_BLOCK) return period; // loa ngừng lấy, giữ nguyên nguồn
    // Ngay trước khi ghi, mức đầy quét từ 0 tới một lượt lấy. Chừa 3 ms cho trễ lịch.
    const double target = atomic_load(&ring.request) * .5 + SND_RATE * .003;
    ring.level += (queued - ring.level) / 8;
    double adjust = (ring.level - target) / (16 * SND_BLOCK);
    if (adjust < -.02) adjust = -.02;
    if (adjust > .02) adjust = .02;
    const u64 w = atomic_load_explicit(&ring.written, memory_order_relaxed);
    const u64 interval = (u64)(period * (1 + adjust));
    mix_block(ring.data + 2 * (w % RING_FRAMES), SND_BLOCK, interval);
    atomic_store_explicit(&ring.written, w + SND_BLOCK, memory_order_release);
    return interval;
}
#endif

#ifdef __ANDROID__
// Nạp libaaudio lúc chạy: hỏng thì vẫn còn đồng hồ câm, và không ràng buộc bản Android tối thiểu lúc liên kết.
#define AA(X) \
    X(createStreamBuilder, AAudio_createStreamBuilder) X(openStream, AAudioStreamBuilder_openStream) X(deleteBuilder, AAudioStreamBuilder_delete) \
    X(setFormat, AAudioStreamBuilder_setFormat) X(setChannels, AAudioStreamBuilder_setChannelCount) X(setRate, AAudioStreamBuilder_setSampleRate) \
    X(setMode, AAudioStreamBuilder_setPerformanceMode) X(setSharing, AAudioStreamBuilder_setSharingMode) X(setData, AAudioStreamBuilder_setDataCallback) \
    X(setError, AAudioStreamBuilder_setErrorCallback) X(start, AAudioStream_requestStart) X(stop, AAudioStream_requestStop) X(close, AAudioStream_close) \
    X(burst, AAudioStream_getFramesPerBurst) X(setBuffer, AAudioStream_setBufferSizeInFrames) X(getBuffer, AAudioStream_getBufferSizeInFrames) \
    X(xruns, AAudioStream_getXRunCount) X(written, AAudioStream_getFramesWritten) X(stamp, AAudioStream_getTimestamp) X(rate, AAudioStream_getSampleRate) \
    X(channels, AAudioStream_getChannelCount) X(format, AAudioStream_getFormat)
#define X(field, sym) __typeof__(&sym) field;
static struct { AA(X) void (*setUsage)(AAudioStreamBuilder *, i32); } aa; // setUsage chỉ có từ API 28
#undef X
static _Atomic bool aa_broken;
static _Atomic u64 aa_calls;
static int aa_bursts = 2;

static bool aa_load(void) {
    static int state;
    if (state) return state > 0;
    state = -1;
    void *lib = dlopen("libaaudio.so", RTLD_NOW | RTLD_LOCAL);
    if (!lib) return false;
#define X(field, sym) if (!(aa.field = (__typeof__(aa.field))dlsym(lib, #sym))) return false;
    AA(X)
#undef X
    aa.setUsage = (__typeof__(aa.setUsage))dlsym(lib, "AAudioStreamBuilder_setUsage");
    state = 1;
    return true;
}
// Máy mất tới hơn 200 ms mới mở xong loa. Trong lúc đó đồng hồ câm chạy thay, nếu không vị trí phát mà game đọc sẽ đứng im.
static Opening aa_opening;
static AAudioStream *aa_new;
static aaudio_data_callback_result_t aa_data(AAudioStream *s, void *who, void *out, i32 n) {
    (void)s; (void)who;
    ring_read(out, n);
    atomic_fetch_add(&aa_calls, 1);
    atomic_store(&aa_opening.ready, true);
    return AAUDIO_CALLBACK_RESULT_CONTINUE;
}
static void aa_error(AAudioStream *s, void *who, aaudio_result_t e) { (void)s; (void)who; (void)e; atomic_store(&aa_broken, true); } // không được đóng luồng ở đây: luồng tiếng của engine sẽ mở lại
static AAudioStream *aa_open(int sharing, int mode) {
    AAudioStreamBuilder *b; AAudioStream *s = NULL;
    if (aa.createStreamBuilder(&b) != AAUDIO_OK) return NULL;
    aa.setFormat(b, AAUDIO_FORMAT_PCM_FLOAT); aa.setChannels(b, 2); aa.setRate(b, SND_RATE);
    aa.setMode(b, mode); aa.setSharing(b, sharing);
    aa.setData(b, aa_data, NULL); aa.setError(b, aa_error, NULL);
    if (aa.setUsage) aa.setUsage(b, 14); // AAUDIO_USAGE_GAME
    const aaudio_result_t r = aa.openStream(b, &s);
    aa.deleteBuilder(b);
    if (r != AAUDIO_OK) return NULL;
    if (aa.format(s) != AAUDIO_FORMAT_PCM_FLOAT || aa.channels(s) != 2 || aa.rate(s) != SND_RATE) { aa.close(s); return NULL; }
    return s;
}
static void aa_latency(AAudioStream *s) {
    i64 frame, ns;
    int l;
    if (aa.stamp(s, CLOCK_MONOTONIC, &frame, &ns) == AAUDIO_OK) {
        const u64 calls = atomic_load(&aa_calls);
        l = (int)(aa.written(s) - frame - ((i64)snd_now() - ns) * SND_RATE / 1000000000);
        const int pending = ring_pending();
        if (calls == atomic_load(&aa_calls)) ring_latency(l, pending);
    } else ring_latency(aa.getBuffer(s), (int)ring.level);
}
static void *aa_opener(void *arg) {
    extern void role_worker(void) __attribute__((weak)); if (role_worker) role_worker();
    static const int tries[][2] = { { AAUDIO_SHARING_MODE_EXCLUSIVE, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY }, { AAUDIO_SHARING_MODE_SHARED, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY }, { AAUDIO_SHARING_MODE_SHARED, AAUDIO_PERFORMANCE_MODE_NONE } };
    AAudioStream *s = NULL; (void)arg;
    bool unpinned = library_begin();
    if (aa_load()) for (int i = 0; i < 3 && !s; i++) s = aa_open(tries[i][0], tries[i][1]);
    if (s) aa.setBuffer(s, aa.burst(s) * aa_bursts);
    if (s && aa.start(s) != AAUDIO_OK) { aa.close(s); s = NULL; }
    library_end(unpinned);
    aa_new = s;
    if (!s) atomic_store(&aa_opening.ready, true);
    atomic_store(&aa_opening.done, true);
    return NULL;
}
static bool run_aaudio(void) { // false: máy không mở được
    ring_reset();
    atomic_store(&aa_broken, false);
    atomic_store(&aa_opening.ready, false);
    atomic_store(&aa_opening.done, false);
    atomic_store(&backend, "null");
    pthread_t t;
    if (role_create(&t, NULL, aa_opener, NULL)) return false;
    u64 next = run_clock(&aa_opening, 0);
    pthread_join(t, NULL);
    AAudioStream *s = aa_new;
    if (!s) { sleep_until(next); return false; }
    if (!atomic_load(&aa_opening.ready)) { aa.stop(s); aa.close(s); return false; }
    atomic_store(&backend, "aaudio");
    u64 calls = atomic_load(&aa_calls), quiet = snd_now(), moved = quiet, calm = quiet;
    int xruns = 0;
    while (!atomic_load(&aa_broken) && !atomic_load(&background)) {
        sleep_until(next);
        const u64 now = snd_now(), k = atomic_load(&aa_calls);
        if (k != calls) { calls = k; moved = now; }
        else if (now - moved > 1000000000u) break; // có máy ngừng gọi lại mà không báo lỗi
        aa_latency(s);
        if (now > next + 10000000u) { atomic_fetch_add(&st_late, 1); next = now; }
        next += ring_tick();
        const int x = aa.xruns(s);
        if (x > xruns) {
            xruns = x; calm = now;
            if (aa_bursts < 6) aa.setBuffer(s, aa.burst(s) * ++aa_bursts);
        } else if (now - calm > 60000000000u && aa_bursts > 2) { calm = now; aa.setBuffer(s, aa.burst(s) * --aa_bursts); }
        if (atomic_load(&voices_on)) quiet = now;
        else if (now - quiet > 5000000000u) break; // không ai phát: trả loa cho máy ngủ
    }
    aa.stop(s);
    aa.close(s); // về khi hàm gọi lại cuối cùng đã xong
    atomic_store(&dev_latency, 0);
    return true;
}
#endif

static void *device_main(void *arg) {
    extern void role_worker(void) __attribute__((weak)); if (role_worker) role_worker();
    (void)arg;
    setpriority(PRIO_PROCESS, 0, -16); // không được cũng không sao
    for (;;) {
        pthread_mutex_lock(&dev_mu);
        while (!atomic_load(&voices_on)) pthread_cond_wait(&dev_cv, &dev_mu);
        pthread_mutex_unlock(&dev_mu);
#ifdef __ANDROID__
        const char *want = getenv("VIGIL_SOUND");
        if (wav < 0 && !(want && !strcmp(want, "null")) && !atomic_load(&background)) {
            if (run_aaudio()) { atomic_fetch_add(&st_restart, 1); continue; }
        }
        atomic_store(&backend, wav >= 0 ? "wav" : "null");
        run_clock(NULL, 1000000000u); // sau một giây thử mở loa lại
#else
        run_clock(NULL, 0);
#endif
    }
    return NULL;
}
static void device_init(void) {
    const char *path = getenv("VIGIL_WAV"), *lim = getenv("VIGIL_SND_LIMIT");
    limit = lim && *lim == '1';
    pthread_condattr_t a;
    pthread_condattr_init(&a); pthread_condattr_setclock(&a, CLOCK_MONOTONIC); pthread_cond_init(&dev_cv, &a); pthread_condattr_destroy(&a);
    if (path && *path) { wav = open(path, O_RDWR | O_CREAT | O_TRUNC | O_CLOEXEC, 0644); if (wav >= 0) wav_header(); else fprintf(stderr, "vigil: không ghi được %s\n", path); }
    atomic_store(&backend, wav >= 0 ? "wav" : "null");
    pthread_t t; pthread_attr_t at;
    pthread_attr_init(&at); pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED); pthread_attr_setstacksize(&at, 1 << 20);
    dev_thread = !role_create(&t, &at, device_main, NULL);
    pthread_attr_destroy(&at);
    if (!dev_thread) fprintf(stderr, "vigil: không tạo được luồng tiếng\n");
}
static void device_wake(void) {
    static pthread_once_t once = PTHREAD_ONCE_INIT;
    pthread_once(&once, device_init);
    pthread_mutex_lock(&dev_mu); pthread_cond_signal(&dev_cv); pthread_mutex_unlock(&dev_mu);
}
void snd_background(bool on) { atomic_store(&background, on); }

// ======== định dạng ========

static u16 rd16(const u8 *p) { return (u16)(p[0] | p[1] << 8); }
static u32 rd32(const u8 *p) { return rd16(p) | (u32)rd16(p + 2) << 16; }
bool snd_format(SndFormat *f, const void *wfx) {
    static const u8 tail[12] = { 0, 0, 0x10, 0, 0x80, 0, 0, 0xaa, 0, 0x38, 0x9b, 0x71 }; // đuôi chung của KSDATAFORMAT_SUBTYPE_*, sau 4 byte đầu
    const u8 *p = wfx;
    if (!p) return false;
    *f = (SndFormat){ .tag = rd16(p), .ch = rd16(p + 2), .rate = rd32(p + 4), .align = rd16(p + 12), .bits = rd16(p + 14), .block = 1 };
    if (f->tag == 0xfffe) {
        if (rd16(p + 16) < 22 || memcmp(p + 28, tail, 12)) return false;
        f->mask = rd32(p + 20); f->tag = (u16)rd32(p + 24);
    }
    if (!f->ch || f->ch > SND_MAX_CH || !f->rate || !f->align) return false;
    if (f->tag == 1) return (f->bits == 8 || f->bits == 16 || f->bits == 24 || f->bits == 32) && f->align == f->ch * f->bits / 8;
    if (f->tag == 3) return f->bits == 32 && f->align == f->ch * 4;
    if (f->tag != 2) return false;
    if (rd16(p + 16) < 32 || f->ch > 2 || f->align <= 7 * f->ch) return false;
    f->block = rd16(p + 18); f->ncoef = rd16(p + 20); f->coef = p + 22;
    return f->ncoef >= 7 && rd16(p + 16) >= 4 + 4 * f->ncoef && f->block == (f->align - 7 * f->ch) * 2 / f->ch + 2;
}
void snd_decode(const SndFormat *f, const void *in, float *out, int frames) {
    const int n = frames * f->ch; const u8 *p = in;
    if (f->tag == 3) memcpy(out, in, (size_t)n * 4);
    else if (f->bits == 16) for (int i = 0; i < n; i++) out[i] = (float)(i16)rd16(p + 2 * i) * (1 / 32768.f);
    else if (f->bits == 8) for (int i = 0; i < n; i++) out[i] = (float)(p[i] - 128) * (1 / 128.f);
    else if (f->bits == 24) for (int i = 0; i < n; i++) out[i] = (float)((i32)((u32)rd16(p + 3 * i) << 8 | (u32)p[3 * i + 2] << 24)) * (1 / 2147483648.f);
    else for (int i = 0; i < n; i++) out[i] = (float)(i32)rd32(p + 4 * i) * (1 / 2147483648.f);
}
int snd_adpcm(const SndFormat *f, const u8 *p, u32 bytes, float *out) {
    static const i16 adapt[16] = { 230, 230, 230, 230, 307, 409, 512, 614, 768, 614, 512, 409, 307, 230, 230, 230 };
    const int ch = f->ch;
    if (bytes < 7u * f->ch) return 0;
    int c1[2], c2[2], delta[2], s1[2], s2[2];
    for (int c = 0; c < ch; c++) {
        const int k = p[c] < f->ncoef ? p[c] : 0;
        c1[c] = (i16)rd16(f->coef + 4 * k); c2[c] = (i16)rd16(f->coef + 4 * k + 2);
        delta[c] = (i16)rd16(p + ch + 2 * c); s1[c] = (i16)rd16(p + 3 * ch + 2 * c); s2[c] = (i16)rd16(p + 5 * ch + 2 * c);
        out[c] = (float)s2[c] / 32768; out[ch + c] = (float)s1[c] / 32768;
    }
    int n = 2 * ch;
    for (u32 i = 7u * f->ch; i < bytes && i < f->align; i++) for (int h = 0; h < 2; h++) {
        const int c = n % ch, e = h ? p[i] & 15 : p[i] >> 4;
        int v = (s1[c] * c1[c] + s2[c] * c2[c]) / 256 + (e >= 8 ? e - 16 : e) * delta[c];
        v = v > 32767 ? 32767 : v < -32768 ? -32768 : v;
        s2[c] = s1[c]; s1[c] = v;
        delta[c] = adapt[e] * delta[c] / 256; delta[c] = delta[c] < 16 ? 16 : delta[c] > 1 << 24 ? 1 << 24 : delta[c];
        out[n++] = (float)v / 32768;
    }
    return n / ch;
}
