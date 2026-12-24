// DirectShow tối thiểu cho game cũ: FilterGraph dựng sẵn thành một máy phát tệp, không có bộ lọc rời. Và máy phát (Player): một luồng giải mã, tiếng làm đồng hồ, hình đưa vào cửa sổ.
// Đủ cho: RenderFile, Run, Pause, Stop, chờ hết phim, tua, âm lượng, cửa sổ của game, VMR9 không cửa sổ. Tự nối bộ lọc bằng tay thì báo không nối được.
#define _GNU_SOURCE
#include "nt_ext.h"
#include "snd.h"
#include "mf_dec.h"
#include "nt_mf.h"
#include "bo_nho.h"
#include <math.h>
#include <pthread.h>
#include <unistd.h>
#include <time.h>
bool thread_start_host(void (*fn)(void *), void *arg); // nt_thread.c
bool gui_post(u64 h, u32 msg, u64 wp, u64 lp);         // nt_user.c
#define UNUSED __attribute__((unused))
#define F(n) static u64 f_##n(Cpu *c UNUSED)
#define COUNT(a) (int)(sizeof(a) / sizeof(*(a)))
#define MIN(a, b) ((a) < (b) ? (a) : (b))
#define MAX(a, b) ((a) > (b) ? (a) : (b))
enum { S_OK = 0, S_FALSE = 1 };
#define E_NOTIMPL 0x80004001u
#define E_NOINTERFACE 0x80004002u
#define E_POINTER 0x80004003u
#define E_ABORT 0x80004004u
#define E_OUTOFMEMORY 0x8007000Eu
#define E_INVALIDARG 0x80070057u

// ======== máy phát ========

struct Player {
    pthread_mutex_t mu; pthread_cond_t cv; _Atomic int ref; Media *m; Dec *dv, *da; int tv, ta;
    int state; bool quit, seek, ended, veos, aeos, have; i64 seek_to, base; u64 mono; double apos;  // base: mốc phim ứng với mono (ns) hoặc apos (khung đã ra loa)
    SndVoice *voice; float *ring; u32 cap; _Atomic u32 rd, wr; int ch, rate; const float *pcm; int pn;
    u64 hwnd; int rx, ry, rw, rh; bool rect, visible; u32 *px, *canvas; size_t canvas_n; VidFrame vf; i64 vdur; bool shown;
    void (*done)(void *who); void *who; int vol, pan;
    // phần của MediaEngine và MediaSession
    void (*note)(void *who, int what); bool keep, loop, first; double speed; u32 *last; size_t last_n; int lw, lh; i64 last_pts; u64 frame_no; size_t ram; bool telling; pthread_cond_t told;
};
static int player_fill(void *who, float *out, int frames, int rate UNUSED, int ch) { // luồng trộn: chỉ chép
    Player *p = who; const u32 r = atomic_load_explicit(&p->rd, memory_order_relaxed), w = atomic_load_explicit(&p->wr, memory_order_acquire), n = MIN((u32)frames, w - r);
    for (u32 i = 0; i < n; i++) memcpy(out + i * (u32)ch, p->ring + ((r + i) % p->cap) * (u32)ch, (size_t)ch * 4);
    atomic_store_explicit(&p->rd, r + n, memory_order_release); return (int)n;
}
static bool audio_live(const Player *p) { return p->voice && !(p->aeos && atomic_load(&p->rd) == atomic_load(&p->wr)); }
static i64 player_time(Player *p) { // đang giữ mu
    if (p->state != P_RUN) return p->base;
    if (audio_live(p)) { const double at = snd_pos(p->voice); p->base += (i64)((at - p->apos) * 1e7 / p->rate); p->apos = at; p->mono = snd_now(); return p->base; }
    const u64 now = snd_now(); p->base += (i64)((double)(now - p->mono) / 100 * p->speed); p->mono = now; return p->base;
}
static void player_put(Player *p) {
    if (atomic_fetch_sub(&p->ref, 1) != 1) return;
    if (p->voice) snd_close(p->voice);
    dec_free(p->dv); dec_free(p->da); if (p->ring) ram_add(RAM_MEDIA, -(i64)p->cap * p->ch * 4); media_free(p->m); ram_add(RAM_MEDIA, -(i64)p->ram); free(p->ring); free(p->px); free(p->canvas); free(p->last); free(p);
}
static void player_show(Player *p) { // luồng phát, không giữ mu lúc đưa ảnh
    pthread_mutex_lock(&p->mu); const u64 h = p->hwnd; const bool on = p->visible, rect = p->rect; const int x = p->rx, y = p->ry, w = p->rw, hh = p->rh; pthread_mutex_unlock(&p->mu);
    int cw = 0, ch = 0; const int vw = p->vf.w, vh = p->vf.h;
    if (!h || !on || !gui_client_size(h, &cw, &ch) || cw < 1 || ch < 1) return;
    if (!rect || (x == 0 && y == 0 && w == cw && hh == ch)) { gui_present_image(h, p->px, vw, vh, vw * 4); return; }
    const size_t n = (size_t)cw * (size_t)ch; if (p->canvas_n < n) { u32 *q = realloc(p->canvas, n * 4); if (!q) return; p->canvas = q; p->canvas_n = n; }
    memset(p->canvas, 0, n * 4);
    for (int j = MAX(0, -y); j < hh && y + j < ch; j++) { const u32 *s = p->px + (size_t)((i64)j * vh / hh) * (size_t)vw; u32 *d = p->canvas + (size_t)(y + j) * (size_t)cw; for (int i = MAX(0, -x); i < w && x + i < cw; i++) d[x + i] = s[(i64)i * vw / w]; }
    gui_present_image(h, p->canvas, cw, ch, cw * 4);
}
static void player_tell(Player *p, int what) { pthread_mutex_lock(&p->mu); void (*fn)(void *, int) = p->note; void *w = p->who; p->telling = fn != NULL; pthread_mutex_unlock(&p->mu); if (!fn) return; fn(w, what); pthread_mutex_lock(&p->mu); p->telling = false; pthread_cond_broadcast(&p->told); pthread_mutex_unlock(&p->mu); }
static void player_loop(void *arg) {
    Player *p = arg;
    for (;;) {
        pthread_mutex_lock(&p->mu);
        if (p->quit) { pthread_mutex_unlock(&p->mu); break; }
        if (p->seek) {
            if (p->voice) snd_stop(p->voice);
            if (p->dv) dec_seek(p->dv, p->seek_to);
            if (p->da) dec_seek(p->da, p->seek_to);
            atomic_store(&p->rd, atomic_load(&p->wr)); p->base = p->seek_to; p->mono = snd_now(); if (p->voice) p->apos = snd_pos(p->voice);
            p->seek = p->ended = p->veos = p->have = p->shown = false; p->aeos = !p->da; p->pn = 0; if (!p->dv) p->veos = true;
            if (p->voice && p->state == P_RUN) snd_start(p->voice);
            pthread_mutex_unlock(&p->mu); player_tell(p, NOTE_SEEKED); pthread_mutex_lock(&p->mu);
        }
        const int st = p->state; pthread_mutex_unlock(&p->mu);
        if (st == P_STOP) { pthread_mutex_lock(&p->mu); if (p->state == P_STOP && !p->quit && !p->seek) pthread_cond_wait(&p->cv, &p->mu); pthread_mutex_unlock(&p->mu); continue; }
        // tiếng: giữ đầy nửa giây trở lên
        while (!p->aeos) {
            const u32 w = atomic_load(&p->wr), room = p->cap - (w - atomic_load(&p->rd));
            if (!p->pn) { i64 t; p->pn = dec_audio(p->da, &p->pcm, &t); if (p->pn <= 0) { p->pn = 0; p->aeos = true; break; } }
            const u32 k = MIN((u32)p->pn, room); if (!k) break;
            for (u32 i = 0; i < k; i++) memcpy(p->ring + ((w + i) % p->cap) * (u32)p->ch, p->pcm + i * (u32)p->ch, (size_t)p->ch * 4);
            atomic_store_explicit(&p->wr, w + k, memory_order_release); p->pcm += k * (u32)p->ch; p->pn -= (int)k;
        }
        if (!p->have && !p->veos) { if (dec_video(p->dv, &p->vf, &p->vdur)) p->have = true; else p->veos = true; }
        pthread_mutex_lock(&p->mu); const i64 now = player_time(p); bool show = false, end = false; i64 wait = 10000000; // ns
        if (p->have) { if (!p->shown || (st == P_RUN && p->vf.pts <= now + 20000)) { show = !p->shown || p->vf.pts + p->vdur * 2 > now; } else if (st == P_RUN) wait = MIN((p->vf.pts - now) * 100, 10000000); }
        if (st == P_RUN && p->veos && !p->have && !audio_live(p) && !p->ended && !p->seek) { end = p->ended = true; }
        const bool late = p->have && !show && st == P_RUN && p->vf.pts <= now; pthread_mutex_unlock(&p->mu);
        if (show) {
            const size_t n = (size_t)p->vf.w * (size_t)p->vf.h; static const size_t max = 8192ull * 8192; if (n > max) { p->have = false; continue; }
            u32 *q = realloc(p->px, n * 4);
            if (q) {
                p->px = q; yuv_bgra(&p->vf, (u8 *)q, p->vf.w * 4); player_show(p);
                if (p->keep) { pthread_mutex_lock(&p->mu); u32 *old = p->last; const size_t on = p->last_n; p->last = p->px; p->last_n = n; p->lw = p->vf.w; p->lh = p->vf.h; p->last_pts = p->vf.pts; p->frame_no++; if (on == n) p->px = old; else { free(old); p->px = NULL; } pthread_mutex_unlock(&p->mu); } // hai đệm đổi chỗ, không chép
                const size_t held = (p->px ? n : 0) + p->last_n + p->canvas_n; if (held * 4 != p->ram) { ram_add(RAM_MEDIA, (i64)(held * 4) - (i64)p->ram); p->ram = held * 4; }
            }
            if (!p->first) { p->first = true; player_tell(p, NOTE_FRAME); }
            p->shown = true; if (st == P_RUN) p->have = false; continue;
        }
        if (late) { p->have = false; continue; }   // trễ quá hai khung: bỏ, đuổi cho kịp tiếng
        if (end && p->loop) { pthread_mutex_lock(&p->mu); p->seek = true; p->seek_to = 0; pthread_mutex_unlock(&p->mu); player_tell(p, NOTE_LOOPED); continue; }
        if (end && p->done) p->done(p->who);
        if (end) player_tell(p, NOTE_END);
        struct timespec ts; clock_gettime(CLOCK_REALTIME, &ts); const i64 ns = ts.tv_nsec + MAX(wait, 500000); ts.tv_sec += ns / 1000000000; ts.tv_nsec = ns % 1000000000;
        pthread_mutex_lock(&p->mu); if (!p->quit && !p->seek && p->state == st) pthread_cond_timedwait(&p->cv, &p->mu, &ts); pthread_mutex_unlock(&p->mu);
    }
    player_put(p);
}
static Player *player_open_src(Src *s, void (*done)(void *), void *who, void (*note)(void *, int), bool keep) {
    const char *why = NULL; Media *m = media_open(s, &why); if (!m) { fprintf(stderr, "vigil: phim: %s\n", why ? why : "không mở được"); return NULL; }
    Player *p = calloc(1, sizeof *p); if (!p) { media_free(m); return NULL; }
    p->m = m; p->tv = p->ta = -1; atomic_init(&p->ref, 1); pthread_mutex_init(&p->mu, NULL); pthread_cond_init(&p->cv, NULL); pthread_cond_init(&p->told, NULL); p->done = done; p->who = who; p->note = note; p->keep = keep; p->speed = 1; p->visible = true;
    for (int i = 0; i < m->ntrk; i++) { int *k = m->trk[i].kind == TRK_VIDEO ? &p->tv : m->trk[i].kind == TRK_AUDIO ? &p->ta : NULL; Dec **d = k == &p->tv ? &p->dv : &p->da; if (!k || *k >= 0) continue; if ((*d = dec_open(m, i, &why))) *k = i; else fprintf(stderr, "vigil: phim: %s\n", why ? why : "không giải mã được"); }
    if (p->da) { p->ch = m->trk[p->ta].ch; p->rate = m->trk[p->ta].rate; p->cap = (u32)p->rate; p->ring = malloc((size_t)p->cap * (size_t)p->ch * 4); if (p->ring) { ram_add(RAM_MEDIA, (i64)p->cap * p->ch * 4); p->voice = snd_open(player_fill, p, p->rate, p->ch); } if (!p->voice) { dec_free(p->da); p->da = NULL; } else snd_count_underruns(p->voice, false); }
    p->aeos = !p->da; p->veos = !p->dv;
    if (!p->dv && !p->da) { player_put(p); return NULL; }
    atomic_fetch_add(&p->ref, 1); if (!thread_start_host(player_loop, p)) { player_put(p); player_put(p); return NULL; }
    return p;
}
static Player *player_open(const char *host, void (*done)(void *), void *who) { Src s; return src_file(&s, host) ? player_open_src(&s, done, who, NULL, false) : NULL; }
static void player_set(Player *p, int st) {
    pthread_mutex_lock(&p->mu); player_time(p);
    if (st != p->state) { if (p->voice) { if (st == P_RUN) { p->apos = snd_pos(p->voice); snd_start(p->voice); } else snd_stop(p->voice); } p->mono = snd_now(); if (p->state == P_STOP && st != P_STOP) p->shown = false; p->state = st; }
    pthread_cond_signal(&p->cv); pthread_mutex_unlock(&p->mu);
}
static void player_seek(Player *p, i64 at) { pthread_mutex_lock(&p->mu); p->seek = true; p->seek_to = MAX(0, MIN(at, p->m->dur)); p->base = p->seek_to; p->mono = snd_now(); if (p->voice) p->apos = snd_pos(p->voice); pthread_cond_signal(&p->cv); pthread_mutex_unlock(&p->mu); }
static i64 player_pos(Player *p) { pthread_mutex_lock(&p->mu); const i64 t = p->seek ? p->seek_to : player_time(p); pthread_mutex_unlock(&p->mu); return MIN(t, p->m->dur); }
static void player_volume(Player *p) { if (!p->voice) return; const float g = p->vol <= -10000 ? 0 : powf(10, (float)p->vol / 2000), l = p->pan > 0 ? powf(10, (float)-p->pan / 2000) : 1, r = p->pan < 0 ? powf(10, (float)p->pan / 2000) : 1; snd_volume(p->voice, g * l, g * r); }
static void player_window(Player *p, u64 h, bool rect, int x, int y, int w, int hh, bool on) { pthread_mutex_lock(&p->mu); p->hwnd = h; p->rect = rect && w > 0 && hh > 0; p->rx = x; p->ry = y; p->rw = w; p->rh = hh; p->visible = on; p->shown = p->shown && p->state == P_RUN; pthread_cond_signal(&p->cv); pthread_mutex_unlock(&p->mu); }
static void player_quit(Player *p) { pthread_mutex_lock(&p->mu); p->quit = true; p->done = NULL; p->note = NULL; while (p->telling) pthread_cond_wait(&p->told, &p->mu); if (p->voice) snd_stop(p->voice); pthread_cond_signal(&p->cv); pthread_mutex_unlock(&p->mu); player_put(p); }

// ---- cửa cho nt_mf_engine.c ----
Player *mfp_open(Src *src, void (*note)(void *, int), void *who, bool keep) { return player_open_src(src, NULL, who, note, keep); }
void mfp_quit(Player *p) { if (p) player_quit(p); }
void mfp_state(Player *p, int st) { player_set(p, st); }
void mfp_seek(Player *p, i64 at) { player_seek(p, at); }
i64 mfp_pos(Player *p) { return player_pos(p); }
void mfp_volume(Player *p, float l, float r) { if (p->voice) snd_volume(p->voice, l, r); }
void mfp_loop(Player *p, bool on) { pthread_mutex_lock(&p->mu); p->loop = on; pthread_mutex_unlock(&p->mu); }
void mfp_rate(Player *p, double rate) { pthread_mutex_lock(&p->mu); player_time(p); p->speed = rate; pthread_mutex_unlock(&p->mu); if (p->voice) snd_rate(p->voice, p->rate * rate); }
void mfp_window(Player *p, u64 h, const i32 *r) { player_window(p, h, r != NULL, r ? r[0] : 0, r ? r[1] : 0, r ? r[2] - r[0] : 0, r ? r[3] - r[1] : 0, h != 0); }
void mfp_info(Player *p, PlayInfo *o) {
    memset(o, 0, sizeof *o); o->dur = p->m->dur;
    if (p->dv) { const Track *t = &p->m->trk[p->tv]; o->video = true; o->w = t->w; o->h = t->h; o->fps = t->fps; }
    if (p->da) { o->audio = true; o->rate = p->rate; o->ch = p->ch; }
}
u64 mfp_frame_no(Player *p, i64 *pts) { pthread_mutex_lock(&p->mu); const u64 n = p->last ? p->frame_no : 0; if (pts) *pts = p->last_pts; pthread_mutex_unlock(&p->mu); return n; }
bool mfp_frame(Player *p, void (*fn)(void *, const u32 *, int, int), void *who) { pthread_mutex_lock(&p->mu); const bool ok = p->last != NULL; if (ok) fn(who, p->last, p->lw, p->lh); pthread_mutex_unlock(&p->mu); return ok; }

// ======== đồ thị ========

#define GUID(n, ...) static const Guid n = { __VA_ARGS__ }
#define QUARTZ(n, a) GUID(n, a, 0x0ad4, 0x11ce, { 0xb0, 0x3a, 0x00, 0x20, 0xaf, 0x0b, 0xa7, 0x70 })
GUID(IID_IUnknown, 0, 0, 0, { 0xc0, 0, 0, 0, 0, 0, 0, 0x46 }); GUID(IID_IDispatch, 0x20400, 0, 0, { 0xc0, 0, 0, 0, 0, 0, 0, 0x46 });
QUARTZ(IID_IFilterGraph, 0x56a8689f); QUARTZ(IID_IGraphBuilder, 0x56a868a9); QUARTZ(IID_IMediaControl, 0x56a868b1); QUARTZ(IID_IMediaPosition, 0x56a868b2); QUARTZ(IID_IBasicAudio, 0x56a868b3); QUARTZ(IID_IVideoWindow, 0x56a868b4); QUARTZ(IID_IBasicVideo, 0x56a868b5); QUARTZ(IID_IMediaEvent, 0x56a868b6); QUARTZ(IID_IMediaEventEx, 0x56a868c0); QUARTZ(IID_IBaseFilter, 0x56a86895); QUARTZ(IID_IMediaFilter, 0x56a86899);
GUID(IID_IFilterGraph2, 0x36b73882, 0xc2c8, 0x11cf, { 0x8b, 0x46, 0x00, 0x80, 0x5f, 0x6c, 0xef, 0x60 });
GUID(IID_IMediaSeeking, 0x36b73880, 0xc2c8, 0x11cf, { 0x8b, 0x46, 0x00, 0x80, 0x5f, 0x6c, 0xef, 0x60 });
GUID(IID_IBasicVideo2, 0x329bb360, 0xf6ea, 0x11d1, { 0x90, 0x38, 0x00, 0xa0, 0xc9, 0x69, 0x72, 0x98 });
GUID(IID_IVMRWindowlessControl9, 0x8f537d09, 0xf85e, 0x4414, { 0xb2, 0x3b, 0x50, 0x2e, 0x54, 0xc7, 0x99, 0x27 });
GUID(IID_IVMRFilterConfig9, 0x5a804648, 0x4f66, 0x4867, { 0x9c, 0x43, 0x4f, 0x5c, 0x82, 0x2c, 0xf1, 0xb8 });
GUID(IID_VIGIL_VMR, 0x3f1b52c4, 0x2a77, 0x4c0e, { 0x8d, 0x14, 0x6b, 0x90, 0x1e, 0xa5, 0x37, 0xd2 });
GUID(CLSID_FilterGraph, 0xe436ebb3, 0x524f, 0x11ce, { 0x9f, 0x53, 0x00, 0x20, 0xaf, 0x0b, 0xa7, 0x70 });
GUID(CLSID_FilterGraphNoThread, 0xe436ebb8, 0x524f, 0x11ce, { 0x9f, 0x53, 0x00, 0x20, 0xaf, 0x0b, 0xa7, 0x70 });
GUID(CLSID_VMR9, 0x51b4abf3, 0x748f, 0x4e3b, { 0xa2, 0x76, 0xc8, 0x28, 0x33, 0x0e, 0x92, 0x6a });
GUID(TIME_MEDIA, 0x7b785574, 0x8c82, 0x11cf, { 0xbc, 0x0c, 0x00, 0xaa, 0x00, 0xac, 0x74, 0xf6 });
static u32 release(void *o) { return o ? com_call(o, 2, 0, NULL) : 0; }

enum { I_GRAPH, I_CONTROL, I_EVENT, I_SEEK, I_POS, I_WINDOW, I_VIDEO, I_AUDIO, I_COUNT };
struct Graph; typedef struct { u64 vt; struct Graph *g; } Face;
struct Vmr;
typedef struct Graph { Face face[I_COUNT]; _Atomic u32 ref; pthread_mutex_t mu; Player *p; struct Vmr *vmr; u64 ev, owner, drain, nwnd; u32 nmsg; u64 ndata; int codes[16]; u32 cr, cw; bool done; int x, y, w, h; bool rect, visible; int vol, pan, flags; } Graph;
typedef struct Vmr { Face face[3]; _Atomic u32 ref; Graph *owner; u64 hwnd; int x, y, w, h; bool rect; u32 border; int aspect; } Vmr; // ba mặt: bộ lọc, cấu hình, không cửa sổ
#define G (P(Face, 0)->g)
static void graph_window(Graph *g) { if (!g->p) return; const Vmr *v = g->vmr; if (v && v->hwnd) player_window(g->p, v->hwnd, v->rect, v->x, v->y, v->w, v->h, true); else player_window(g->p, g->owner, g->rect, g->x, g->y, g->w, g->h, g->visible); }
static void graph_event(Graph *g, int code) { pthread_mutex_lock(&g->mu); if (g->cw - g->cr < 16) g->codes[g->cw++ & 15] = code; const u64 h = g->nwnd, d = g->ndata; const u32 m = g->nmsg; pthread_mutex_unlock(&g->mu); if (g->ev) signal_handle(g->ev); if (h && !g->flags) gui_post(h, m, 0, d); if (code == 1) g->done = true; } // done đặt sau cùng: ai chờ hết phim xong thì thông điệp đã nằm trong hàng
static void graph_done(void *who) { graph_event(who, 1); } // EC_COMPLETE
F(g_qi) {
    static const struct { const Guid *id; int face; } map[] = { { &IID_IUnknown, 0 }, { &IID_IFilterGraph, 0 }, { &IID_IGraphBuilder, 0 }, { &IID_IFilterGraph2, 0 }, { &IID_IMediaControl, I_CONTROL }, { &IID_IDispatch, I_CONTROL }, { &IID_IMediaEvent, I_EVENT }, { &IID_IMediaEventEx, I_EVENT }, { &IID_IMediaSeeking, I_SEEK }, { &IID_IMediaPosition, I_POS }, { &IID_IVideoWindow, I_WINDOW }, { &IID_IBasicVideo, I_VIDEO }, { &IID_IBasicVideo2, I_VIDEO }, { &IID_IBasicAudio, I_AUDIO } };
    u64 *o = P(u64, 2); Graph *g = G; if (!o) return E_POINTER; *o = 0;
    for (int i = 0; i < COUNT(map); i++) if (guid_eq(P(Guid, 1), map[i].id)) { atomic_fetch_add(&g->ref, 1); *o = (u64)&g->face[map[i].face]; return S_OK; }
    return E_NOINTERFACE;
}
F(g_addref) { return atomic_fetch_add(&G->ref, 1) + 1; }
F(g_release) { Graph *g = G; const u32 n = atomic_fetch_sub(&g->ref, 1) - 1; if (!n) { Player *p = g->p; if (p) { pthread_mutex_lock(&p->mu); p->who = NULL; p->done = NULL; pthread_mutex_unlock(&p->mu); player_quit(p); } if (g->vmr) { g->vmr->owner = NULL; release(&g->vmr->face[0]); } if (g->ev) handle_close(g->ev); free(g); } return n; }
F(ok) { return S_OK; }
F(notimpl) { return E_NOTIMPL; }
#define COM f_g_qi, f_g_addref, f_g_release
#define DISP COM, f_notimpl, f_notimpl, f_notimpl, f_notimpl
static u32 render(Graph *g, const u16 *file) {
    char u[4096], h[4096]; if (!file) return E_POINTER;
    w2a(file, -1, u, sizeof u); if (!path_host(u, h, sizeof h) || access(h, R_OK)) return 0x80070002u;
    Player *p = player_open(h, graph_done, g); if (!p) return 0x80040218u; // VFW_E_CANNOT_RENDER
    if (g->p) player_quit(g->p);
    g->p = p; p->vol = g->vol; p->pan = g->pan; player_volume(p); graph_window(g);
    return S_OK;
}
F(g_render) { return render(G, P(u16, 1)); }
F(g_add) { Graph *g = G; void *v = NULL; const u64 a[2] = { (u64)&IID_VIGIL_VMR, (u64)&v }; if (!P(void, 1)) return E_POINTER; if (com_call(P(void, 1), 0, 2, a) || !v) return 0x80040217u; Vmr *old = g->vmr; g->vmr = ((Face *)v)->g ? (Vmr *)((u8 *)v - offsetof(Vmr, face)) : NULL; g->vmr->owner = g; if (old) release(&old->face[0]); graph_window(g); return S_OK; } // VFW_E_CANNOT_CONNECT: bộ lọc lạ thì không nối được
F(g_remove) { Graph *g = G; if (g->vmr && P(void, 1) == (void *)&g->vmr->face[0]) { Vmr *v = g->vmr; g->vmr = NULL; v->owner = NULL; release(&v->face[0]); } return S_OK; }
F(g_nofilter) { if (P(void *, 2)) *P(void *, 2) = NULL; return 0x80040216u; } // VFW_E_NOT_FOUND
F(g_noconnect) { return 0x80040217u; }
static const ApiFn v_graph[] = { COM, f_g_add, f_g_remove, f_notimpl, f_g_nofilter, f_g_noconnect, f_g_noconnect, f_ok, f_ok, f_g_noconnect, f_g_noconnect, f_g_render, f_notimpl, f_ok, f_ok, f_ok, f_notimpl, f_notimpl, f_g_noconnect };
static u32 to_state(Graph *g, int st) { if (g->p) player_set(g->p, st); return S_OK; }
F(c_run) { return to_state(G, P_RUN); }
F(c_pause) { return to_state(G, P_PAUSE); }
F(c_stop) { return to_state(G, P_STOP); }
F(c_state) { if (!P(i32, 2)) return E_POINTER; *P(i32, 2) = G->p ? G->p->state : 0; return S_OK; }
static const ApiFn v_control[] = { DISP, f_c_run, f_c_pause, f_c_stop, f_c_state, f_g_render, f_notimpl, f_notimpl, f_notimpl, f_c_stop };
F(e_handle) { if (!P(u64, 1)) return E_POINTER; *P(u64, 1) = G->ev; return S_OK; }
static bool wait_ms(u32 ms, u64 t0) { if (ms != 0xffffffffu && (snd_now() - t0) / 1000000 >= ms) return false; struct timespec t = { 0, 2000000 }; nanosleep(&t, NULL); return true; }
F(e_get) { Graph *g = G; const u64 *a = arg_list(c, 0), t0 = snd_now(); if (!a[1]) return E_POINTER; for (;;) { int code = 0; pthread_mutex_lock(&g->mu); if (g->cr != g->cw) code = g->codes[g->cr++ & 15]; const bool left = g->cr != g->cw; pthread_mutex_unlock(&g->mu); if (code) { if (left) signal_handle(g->ev); *(i32 *)a[1] = code; if (a[2]) *(u64 *)a[2] = 0; if (a[3]) *(u64 *)a[3] = 0; return S_OK; } if (!wait_ms((u32)a[4], t0)) { *(i32 *)a[1] = 0; return E_ABORT; } } }
F(e_wait) { Graph *g = G; const u64 t0 = snd_now(); if (P(i32, 2)) *P(i32, 2) = 0; if (!g->p || g->p->state != P_RUN) return 0x80040227u; while (!g->done) if (!wait_ms(U32(1), t0)) return E_ABORT; if (P(i32, 2)) *P(i32, 2) = 1; return S_OK; } // VFW_E_WRONG_STATE
F(e_notify) { Graph *g = G; pthread_mutex_lock(&g->mu); g->nwnd = arg(c, 1); g->nmsg = U32(2); g->ndata = arg(c, 3); const bool any = g->cr != g->cw; pthread_mutex_unlock(&g->mu); if (any && arg(c, 1)) gui_post(arg(c, 1), U32(2), 0, arg(c, 3)); return S_OK; }
F(e_setflags) { G->flags = (int)U32(1); return S_OK; }
F(e_getflags) { *P(i32, 1) = G->flags; return S_OK; }
static const ApiFn v_event[] = { DISP, f_e_handle, f_e_get, f_e_wait, f_ok, f_ok, f_ok, f_e_notify, f_e_setflags, f_e_getflags };
#define NEED Graph *g = G; if (!g->p) return 0x80040218u
F(s_caps) { *P(u32, 1) = 0x37 | 0x8; return S_OK; }
F(s_check) { *P(u32, 1) &= 0x3f; return S_OK; }
F(s_isfmt) { return guid_eq(P(Guid, 1), &TIME_MEDIA) ? S_OK : S_FALSE; }
F(s_getfmt) { *P(Guid, 1) = TIME_MEDIA; return S_OK; }
F(s_setfmt) { return guid_eq(P(Guid, 1), &TIME_MEDIA) ? S_OK : E_INVALIDARG; }
F(s_dur) { NEED; *P(i64, 1) = g->p->m->dur; return S_OK; }
F(s_cur) { NEED; *P(i64, 1) = player_pos(g->p); return S_OK; }
F(s_set) { NEED; i64 *a = P(i64, 1); const u32 fl = U32(2) & 3; if (a && fl) { const i64 at = fl == 2 ? player_pos(g->p) + *a : *a; player_seek(g->p, at); if (U32(2) & 8) *a = MAX(0, MIN(at, g->p->m->dur)); pthread_mutex_lock(&g->mu); g->done = false; pthread_mutex_unlock(&g->mu); } return S_OK; }
F(s_poss) { NEED; if (P(i64, 1)) *P(i64, 1) = player_pos(g->p); if (P(i64, 2)) *P(i64, 2) = g->p->m->dur; return S_OK; }
F(s_avail) { NEED; if (P(i64, 1)) *P(i64, 1) = 0; if (P(i64, 2)) *P(i64, 2) = g->p->m->dur; return S_OK; }
F(s_setrate) { return argd(c, 1) == 1.0 ? S_OK : E_NOTIMPL; }
F(s_getrate) { const double v = 1; memcpy(P(u8, 1), &v, 8); return S_OK; }
F(s_preroll) { *P(i64, 1) = 0; return S_OK; }
static const ApiFn v_seek[] = { COM, f_s_caps, f_s_check, f_s_isfmt, f_s_getfmt, f_s_getfmt, f_s_isfmt, f_s_setfmt, f_s_dur, f_s_dur, f_s_cur, f_notimpl, f_s_set, f_s_poss, f_s_avail, f_s_setrate, f_s_getrate, f_s_preroll };
F(p_dur) { NEED; const double v = (double)g->p->m->dur / 1e7; memcpy(P(u8, 1), &v, 8); return S_OK; }
F(p_put) { NEED; player_seek(g->p, (i64)(argd(c, 1) * 1e7)); pthread_mutex_lock(&g->mu); g->done = false; pthread_mutex_unlock(&g->mu); return S_OK; }
F(p_get) { NEED; const double v = (double)player_pos(g->p) / 1e7; memcpy(P(u8, 1), &v, 8); return S_OK; }
F(p_zero) { memset(P(u8, 1), 0, 8); return S_OK; }
F(p_can) { *P(i32, 1) = -1; return S_OK; }
static const ApiFn v_pos[] = { DISP, f_p_dur, f_p_put, f_p_get, f_p_dur, f_ok, f_p_zero, f_ok, f_s_setrate, f_s_getrate, f_p_can, f_p_can };
F(w_zero) { if (P(u32, 1)) *P(u32, 1) = 0; return S_OK; }
F(w_visible) { G->visible = U32(1) != 0; graph_window(G); return S_OK; }
F(w_getvisible) { *P(i32, 1) = G->visible ? -1 : 0; return S_OK; }
#define AXIS(n, fld) F(w_put_##n) { G->fld = (int)U32(1); graph_window(G); return S_OK; } F(w_get_##n) { *P(i32, 1) = G->fld; return S_OK; }
AXIS(x, x) AXIS(y, y) AXIS(w, w) AXIS(h, h)
F(w_owner) { G->owner = arg(c, 1); graph_window(G); return S_OK; }
F(w_getowner) { *P(u64, 1) = G->owner; return S_OK; }
F(w_drain) { G->drain = arg(c, 1); return S_OK; }
F(w_getdrain) { *P(u64, 1) = G->drain; return S_OK; }
F(w_setpos) { Graph *g = G; const u64 *a = arg_list(c, 0); g->x = (int)a[1]; g->y = (int)a[2]; g->w = (int)a[3]; g->h = (int)a[4]; g->rect = true; graph_window(g); return S_OK; }
F(w_getpos) { Graph *g = G; const u64 *a = arg_list(c, 0); const int v[4] = { g->x, g->y, g->w, g->h }; for (int i = 0; i < 4; i++) if (a[i + 1]) *(i32 *)a[i + 1] = v[i]; return S_OK; }
F(w_size) { NEED; if (!g->p->dv) return E_NOINTERFACE; const Track *t = &g->p->m->trk[g->p->tv]; if (P(i32, 1)) *P(i32, 1) = t->w; if (P(i32, 2)) *P(i32, 2) = t->h; return S_OK; }
static const ApiFn v_window[] = { DISP, f_ok, f_notimpl, f_ok, f_w_zero, f_ok, f_w_zero, f_ok, f_w_getvisible, f_ok, f_w_zero, f_ok, f_w_zero, f_w_visible, f_w_getvisible, f_w_put_x, f_w_get_x, f_w_put_w, f_w_get_w, f_w_put_y, f_w_get_y, f_w_put_h, f_w_get_h, f_w_owner, f_w_getowner, f_w_drain, f_w_getdrain, f_w_zero, f_ok, f_w_zero, f_ok, f_ok, f_ok, f_w_setpos, f_w_getpos, f_w_size, f_w_size, f_w_getpos, f_ok, f_w_zero };
F(b_frame) { NEED; if (!g->p->dv) return E_NOINTERFACE; const double v = g->p->m->trk[g->p->tv].fps > 0 ? 1 / g->p->m->trk[g->p->tv].fps : 0; memcpy(P(u8, 1), &v, 8); return S_OK; }
F(b_width) { NEED; if (!g->p->dv) return E_NOINTERFACE; *P(i32, 1) = g->p->m->trk[g->p->tv].w; return S_OK; }
F(b_height) { NEED; if (!g->p->dv) return E_NOINTERFACE; *P(i32, 1) = g->p->m->trk[g->p->tv].h; return S_OK; }
F(b_src) { NEED; const u64 *a = arg_list(c, 0); if (!g->p->dv) return E_NOINTERFACE; const Track *t = &g->p->m->trk[g->p->tv]; const int v[4] = { 0, 0, t->w, t->h }; for (int i = 0; i < 4; i++) if (a[i + 1]) *(i32 *)a[i + 1] = v[i]; return S_OK; }
F(b_image) { // chụp hình đang hiện thành DIB 32 bit lật
    NEED; Player *p = g->p; i32 *n = P(i32, 1); if (!n) return E_POINTER; if (!p->dv) return E_NOINTERFACE; const Track *t = &p->m->trk[p->tv]; const i32 need = 40 + t->w * t->h * 4;
    if (!P(u8, 2)) { *n = need; return S_OK; } if (*n < need) return E_OUTOFMEMORY;
    return p->state == P_PAUSE ? E_NOTIMPL : 0x80040227u;
}
static const ApiFn v_video[] = { DISP, f_b_frame, f_w_zero, f_w_zero, f_b_width, f_b_height, f_ok, f_w_zero, f_ok, f_b_width, f_ok, f_w_zero, f_ok, f_b_height, f_ok, f_w_zero, f_ok, f_b_width, f_ok, f_w_zero, f_ok, f_b_height, f_ok, f_b_src, f_ok, f_ok, f_b_src, f_ok, f_w_size, f_notimpl, f_b_image, f_ok, f_ok, f_w_size };
F(a_vol) { Graph *g = G; const i32 v = (i32)U32(1); if (v < -10000 || v > 0) return E_INVALIDARG; g->vol = v; if (g->p) { g->p->vol = v; player_volume(g->p); } return S_OK; }
F(a_getvol) { *P(i32, 1) = G->vol; return S_OK; }
F(a_pan) { Graph *g = G; const i32 v = (i32)U32(1); if (v < -10000 || v > 10000) return E_INVALIDARG; g->pan = v; if (g->p) { g->p->pan = v; player_volume(g->p); } return S_OK; }
F(a_getpan) { *P(i32, 1) = G->pan; return S_OK; }
static const ApiFn v_audio[] = { DISP, f_a_vol, f_a_getvol, f_a_pan, f_a_getpan };
Obj *event_new(bool manual, bool set);               // nt_thread.c
static u32 graph_make(const Guid *iid, void **out) {
    static const struct { const char *n; const ApiFn *f; int k; } t[I_COUNT] = { { "IFilterGraph2", v_graph, COUNT(v_graph) }, { "IMediaControl", v_control, COUNT(v_control) }, { "IMediaEventEx", v_event, COUNT(v_event) }, { "IMediaSeeking", v_seek, COUNT(v_seek) }, { "IMediaPosition", v_pos, COUNT(v_pos) }, { "IVideoWindow", v_window, COUNT(v_window) }, { "IBasicVideo2", v_video, COUNT(v_video) }, { "IBasicAudio", v_audio, COUNT(v_audio) } };
    Graph *g = calloc(1, sizeof *g); if (!g) return E_OUTOFMEMORY;
    for (int i = 0; i < I_COUNT; i++) { g->face[i].vt = com_vtable(t[i].n, t[i].f, t[i].k); g->face[i].g = g; }
    atomic_init(&g->ref, 1); pthread_mutex_init(&g->mu, NULL); g->visible = true; g->ev = handle_new(event_new(false, false));
    const u64 a[2] = { (u64)iid, (u64)out }; const u32 e = com_call(&g->face[0], 0, 2, a); release(&g->face[0]); return e;
}

// ======== VMR9 không cửa sổ ========

#define VM(i) ((Vmr *)(void *)(P(Face, 0)->g))
F(m_qi) { Vmr *v = VM(0); const Guid *g = P(Guid, 1); u64 *o = P(u64, 2); if (!o) return E_POINTER; *o = 0; const int k = guid_eq(g, &IID_IUnknown) || guid_eq(g, &IID_IBaseFilter) || guid_eq(g, &IID_IMediaFilter) || guid_eq(g, &IID_VIGIL_VMR) ? 0 : guid_eq(g, &IID_IVMRFilterConfig9) ? 1 : guid_eq(g, &IID_IVMRWindowlessControl9) ? 2 : -1; if (k < 0) return E_NOINTERFACE; atomic_fetch_add(&v->ref, 1); *o = (u64)&v->face[k]; return S_OK; }
F(m_addref) { return atomic_fetch_add(&VM(0)->ref, 1) + 1; }
F(m_release) { Vmr *v = VM(0); const u32 n = atomic_fetch_sub(&v->ref, 1) - 1; if (!n) free(v); return n; }
#define VCOM f_m_qi, f_m_addref, f_m_release
F(m_clsid) { *P(Guid, 1) = CLSID_VMR9; return S_OK; }
static const ApiFn v_filter[] = { VCOM, f_m_clsid, f_ok, f_ok, f_ok, f_notimpl, f_ok, f_notimpl, f_notimpl, f_notimpl, f_notimpl, f_ok, f_notimpl };
F(m_one) { *P(u32, 1) = 1; return S_OK; }
F(m_mode) { *P(u32, 1) = 2; return S_OK; }
static const ApiFn v_config[] = { VCOM, f_notimpl, f_ok, f_m_one, f_ok, f_m_one, f_ok, f_m_mode }; // SetImageCompositor, SetNumberOfStreams, Get.., SetRenderingPrefs, Get.., SetRenderingMode, Get..
static void vmr_apply(Vmr *v) { if (v->owner) graph_window(v->owner); }
F(m_native) { Vmr *v = VM(0); const u64 *a = arg_list(c, 0); const Player *p = v->owner ? v->owner->p : NULL; if (!p || !p->dv) return 0x80040218u; const Track *t = &p->m->trk[p->tv]; if (a[1]) *(i32 *)a[1] = t->w; if (a[2]) *(i32 *)a[2] = t->h; if (a[3]) *(i32 *)a[3] = t->w; if (a[4]) *(i32 *)a[4] = t->h; return S_OK; }
F(m_ideal) { if (P(i32, 1)) *P(i32, 1) = 1; if (P(i32, 2)) *P(i32, 2) = 1; return S_OK; }
F(m_setpos) { Vmr *v = VM(0); const i32 *r = P(i32, 2); if (r) { v->x = r[0]; v->y = r[1]; v->w = r[2] - r[0]; v->h = r[3] - r[1]; v->rect = true; } vmr_apply(v); return S_OK; }
F(m_getpos) { Vmr *v = VM(0); if (P(i32, 1)) { memset(P(i32, 1), 0, 16); if (v->owner && v->owner->p && v->owner->p->dv) { const Track *t = &v->owner->p->m->trk[v->owner->p->tv]; P(i32, 1)[2] = t->w; P(i32, 1)[3] = t->h; } } if (P(i32, 2)) { i32 *r = P(i32, 2); r[0] = v->x; r[1] = v->y; r[2] = v->x + v->w; r[3] = v->y + v->h; } return S_OK; }
F(m_getaspect) { *P(i32, 1) = VM(0)->aspect; return S_OK; }
F(m_aspect) { VM(0)->aspect = (int)U32(1); return S_OK; }
F(m_clip) { VM(0)->hwnd = arg(c, 1); vmr_apply(VM(0)); return S_OK; }
F(m_border) { VM(0)->border = U32(1); return S_OK; }
F(m_getborder) { *P(u32, 1) = VM(0)->border; return S_OK; }
static const ApiFn v_windowless[] = { VCOM, f_m_native, f_m_ideal, f_m_ideal, f_m_setpos, f_m_getpos, f_m_getaspect, f_m_aspect, f_m_clip, f_ok, f_ok, f_notimpl, f_m_border, f_m_getborder };
static u32 vmr_make(const Guid *iid, void **out) {
    Vmr *v = calloc(1, sizeof *v); if (!v) return E_OUTOFMEMORY;
    v->face[0].vt = com_vtable("IBaseFilter", v_filter, COUNT(v_filter)); v->face[1].vt = com_vtable("IVMRFilterConfig9", v_config, COUNT(v_config)); v->face[2].vt = com_vtable("IVMRWindowlessControl9", v_windowless, COUNT(v_windowless));
    for (int i = 0; i < 3; i++) v->face[i].g = (Graph *)(void *)v;
    atomic_init(&v->ref, 1); const u64 a[2] = { (u64)iid, (u64)out }; const u32 e = com_call(&v->face[0], 0, 2, a); release(&v->face[0]); return e;
}
__attribute__((constructor)) static void ds_classes(void) { com_register(&CLSID_FilterGraph, graph_make); com_register(&CLSID_FilterGraphNoThread, graph_make); com_register(&CLSID_VMR9, vmr_make); }
