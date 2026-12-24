// Hai cách phát phim trọn gói của Media Foundation, đều chạy trên máy phát của nt_mf_ds.c: IMFMediaEngine (Unity, game dùng Direct3D 11 vẽ khung phim lên ảnh của mình)
// và IMFMediaSession cùng sơ đồ nối (IMFTopology), nơi hình đi thẳng ra cửa sổ. Bộ biến đổi do chương trình cắm vào sơ đồ thì báo không nối được, không lặng lẽ bỏ qua.
#define _GNU_SOURCE
#include "nt_mf.h"
#include "snd.h"
#include <math.h>
#include <pthread.h>

#define UNUSED __attribute__((unused))
#define F(n) static u64 f_##n(Cpu *c UNUSED)
#define COUNT(a) (int)(sizeof(a) / sizeof(*(a)))
#define MIN(a, b) ((a) < (b) ? (a) : (b))
#define MAX(a, b) ((a) > (b) ? (a) : (b))
enum { S_OK = 0, S_FALSE = 1 };
#define E_NOTIMPL 0x80004001u
#define E_NOINTERFACE 0x80004002u
#define E_POINTER 0x80004003u
#define E_FAIL 0x80004005u
#define E_OUTOFMEMORY 0x8007000Eu
#define E_INVALIDARG 0x80070057u
#define MF_E(n) (0xC00D0000u | (n))
#define E_SHUTDOWN MF_E(0x3E85)
#define E_REQUEST MF_E(0x36B2)
#define E_SERVICE MF_E(0x36BA)
#define GUID(n, ...) static const Guid n = { __VA_ARGS__ }
GUID(IID_IUnknown, 0, 0, 0, { 0xc0, 0, 0, 0, 0, 0, 0, 0x46 });
GUID(IID_Engine, 0x98a1b0bb, 0x03eb, 0x4935, { 0xae, 0x7c, 0x93, 0xc1, 0xfa, 0x0e, 0x1c, 0x93 });
GUID(IID_EngineEx, 0x83015ead, 0xb1e6, 0x40d0, { 0xa9, 0x8a, 0x37, 0x14, 0x5f, 0xfe, 0x1a, 0xd1 });
GUID(IID_EngineFactory, 0x4d645ace, 0x26aa, 0x4688, { 0x9b, 0xe1, 0xdf, 0x35, 0x16, 0x99, 0x0b, 0x93 });
GUID(IID_EngineNotify, 0xfee7c112, 0xe776, 0x42b5, { 0x9b, 0xbf, 0x00, 0x48, 0x52, 0x4e, 0x2b, 0xd5 });
GUID(IID_TimeRange, 0xdb71a2fc, 0x078a, 0x414e, { 0x9d, 0xf9, 0x8c, 0x25, 0x31, 0xb0, 0xaa, 0x6c });
GUID(IID_MediaError, 0xfc0e10d2, 0xab2a, 0x4501, { 0xa9, 0x51, 0x06, 0xbb, 0x10, 0x75, 0x18, 0x4c });
GUID(CLSID_EngineFactory, 0xb44392da, 0x499b, 0x446b, { 0xa4, 0xcb, 0x00, 0x5f, 0xea, 0xd0, 0xe6, 0xd5 });
GUID(EN_CALLBACK, 0xc60381b8, 0x83a4, 0x41f8, { 0xa3, 0xd0, 0xde, 0x05, 0x07, 0x68, 0x49, 0xa9 });
GUID(EN_HWND, 0xd988879b, 0x67c9, 0x4d92, { 0xba, 0xa7, 0x6e, 0xad, 0xd4, 0x46, 0x03, 0x9d });
GUID(IID_Texture2D, 0x6f15aaf2, 0xd208, 0x4e89, { 0x9a, 0xb4, 0x48, 0x95, 0x35, 0xd3, 0x4f, 0x9c });
GUID(IID_Session, 0x90377834, 0x21d0, 0x4dee, { 0x82, 0x14, 0xba, 0x2e, 0x3e, 0x6c, 0x11, 0x27 });
GUID(IID_EventGen, 0x2cd0bd52, 0xbcd5, 0x4b89, { 0xb6, 0x2c, 0xea, 0xdc, 0x0c, 0x03, 0x1e, 0x7d });
GUID(IID_GetService, 0xfa993888, 0x4383, 0x415a, { 0xa9, 0x30, 0xdd, 0x47, 0x2a, 0x8c, 0xf6, 0xf7 });
GUID(IID_RateControl, 0x88ddcd21, 0x03c3, 0x4275, { 0x91, 0xed, 0x55, 0xee, 0x39, 0x29, 0x32, 0x8f });
GUID(IID_Display, 0xa490b1e4, 0xab84, 0x4d31, { 0xa1, 0xb2, 0x18, 0x1e, 0x03, 0xb1, 0x07, 0x7a });
GUID(IID_SimpleVol, 0x089edf13, 0xcf71, 0x4338, { 0x8d, 0x13, 0x9e, 0x56, 0x9d, 0xbd, 0xc3, 0x19 });
GUID(IID_Clock, 0x2eb1e945, 0x18b8, 0x4139, { 0x9b, 0x1a, 0xd5, 0xd5, 0x84, 0x81, 0x85, 0x30 });
GUID(IID_PresClock, 0x868ce85c, 0x8ea9, 0x4f55, { 0xab, 0x82, 0xb0, 0x09, 0xa9, 0x10, 0xa8, 0x05 });
GUID(IID_TimeSource, 0x7ff12cce, 0xf76f, 0x41c2, { 0x86, 0x3b, 0x16, 0x66, 0xc8, 0xe5, 0xe1, 0x39 });
GUID(IID_StateSink, 0xf6696e82, 0x74f7, 0x4f3d, { 0xa1, 0x78, 0x8a, 0x5e, 0x09, 0xc3, 0x65, 0x9f });
GUID(IID_Shutdown, 0x97ec2ea4, 0x0e42, 0x4937, { 0x97, 0xac, 0x9d, 0x6d, 0x32, 0x88, 0x24, 0xe1 });
GUID(IID_TopoLoader, 0xde9a6157, 0xf660, 0x4643, { 0xb5, 0x6a, 0xdf, 0x9f, 0x79, 0x98, 0xc7, 0xcd });
GUID(IID_Topology, 0x83cf873a, 0xf6da, 0x4bc8, { 0x82, 0x3f, 0xba, 0xcf, 0xd5, 0x5d, 0xc4, 0x33 });
GUID(IID_Node, 0x83cf873a, 0xf6da, 0x4bc8, { 0x82, 0x3f, 0xba, 0xcf, 0xd5, 0x5d, 0xc4, 0x30 });
GUID(IID_Attributes, 0x2cd2d921, 0xc447, 0x44a7, { 0xa1, 0x3c, 0x4a, 0xda, 0xbf, 0xc2, 0x47, 0xe3 });
GUID(SV_VIDEO, 0x1092a86c, 0xab1a, 0x459a, { 0xa3, 0x36, 0x83, 0x1f, 0xbc, 0x4d, 0x11, 0xff });
GUID(SV_VOLUME, 0x1abaa2ac, 0x9d3b, 0x47c6, { 0xab, 0x48, 0xc5, 0x95, 0x06, 0xde, 0x78, 0x4d });
GUID(SV_RATE, 0x866fa297, 0xb802, 0x4bf8, { 0x9d, 0xc9, 0x5e, 0x3b, 0x6a, 0x9f, 0x53, 0xc9 });
GUID(TN_SOURCE, 0x835c58ec, 0xe075, 0x4bc7, { 0xbc, 0xba, 0x4d, 0xe0, 0x00, 0xdf, 0x9a, 0xe6 });
GUID(EV_TOPO_STATUS, 0x30c5018d, 0x9a53, 0x454b, { 0xad, 0x9e, 0x6d, 0x5f, 0x8f, 0xa7, 0xc4, 0x3b });
GUID(VIGIL_SINK, 0x5be2a1f7, 0x3c90, 0x4a2e, { 0x91, 0x4d, 0x60, 0x3e, 0x77, 0x1b, 0xc4, 0x02 });   // trên IMFActivate của ta: 1 hình, 2 tiếng
GUID(VIGIL_HWND, 0x5be2a1f8, 0x3c90, 0x4a2e, { 0x91, 0x4d, 0x60, 0x3e, 0x77, 0x1b, 0xc4, 0x02 });

// Đối tượng chỉ có một mặt: {bảng hàm, số lượt giữ, ...}
typedef struct { u64 vt; _Atomic u32 ref; } Obj1;
F(o_addref) { return atomic_fetch_add(&P(Obj1, 0)->ref, 1) + 1; }
static u32 qi1(Cpu *c, const Guid *a, const Guid *b, const Guid *d) {
    u64 *o = P(u64, 2); const Guid *g = P(Guid, 1); if (!o) return E_POINTER; *o = 0;
    if (!guid_eq(g, &IID_IUnknown) && !(a && guid_eq(g, a)) && !(b && guid_eq(g, b)) && !(d && guid_eq(g, d))) return E_NOINTERFACE;
    atomic_fetch_add(&P(Obj1, 0)->ref, 1); *o = arg(c, 0); return S_OK;
}
static bool drop(Obj1 *o, u32 *n) { *n = atomic_fetch_sub(&o->ref, 1) - 1; return !*n; }
F(ok) { return S_OK; }
F(notimpl) { return E_NOTIMPL; }
static u64 ole(Cpu *c, const char *name, u64 a, u64 b) { const u64 f = api_address("oleaut32", name), q[2] = { a, b }; return f ? guest_call(c, f, 2, q) : 0; }

// ======== khoảng thời gian, lỗi ========

typedef struct { Obj1 o; u32 n; double r[8][2]; } TRange;
#define RG P(TRange, 0)
F(tr_qi) { return qi1(c, &IID_TimeRange, NULL, NULL); }
F(tr_release) { u32 n; if (drop(P(Obj1, 0), &n)) free(RG); return n; }
F(tr_len) { return RG->n; }
F(tr_start) { if (U32(1) >= RG->n) return E_INVALIDARG; memcpy(P(u8, 2), &RG->r[U32(1)][0], 8); return S_OK; }
F(tr_end) { if (U32(1) >= RG->n) return E_INVALIDARG; memcpy(P(u8, 2), &RG->r[U32(1)][1], 8); return S_OK; }
F(tr_has) { const double t = argd(c, 1); for (u32 i = 0; i < RG->n; i++) if (t >= RG->r[i][0] && t <= RG->r[i][1]) return 1; return 0; }
static u32 range_add(TRange *g, double a, double b) { // gộp các khoảng chồng nhau, giữ thứ tự tăng
    if (!(a <= b)) return E_INVALIDARG;
    u32 k = 0; for (u32 i = 0; i < g->n; i++) { if (g->r[i][1] < a || g->r[i][0] > b) { g->r[k][0] = g->r[i][0]; g->r[k++][1] = g->r[i][1]; } else { a = MIN(a, g->r[i][0]); b = MAX(b, g->r[i][1]); } }
    if (k == 8) return E_OUTOFMEMORY;
    u32 at = k; while (at && g->r[at - 1][0] > a) { g->r[at][0] = g->r[at - 1][0]; g->r[at][1] = g->r[at - 1][1]; at--; }
    g->r[at][0] = a; g->r[at][1] = b; g->n = k + 1; return S_OK;
}
F(tr_add) { return range_add(RG, argd(c, 1), argd(c, 2)); }
F(tr_clear) { RG->n = 0; return S_OK; }
static const ApiFn v_range[] = { f_tr_qi, f_o_addref, f_tr_release, f_tr_len, f_tr_start, f_tr_end, f_tr_has, f_tr_add, f_tr_clear };
static u32 range_new(double a, double b, void **out) { if (!out) return E_POINTER; TRange *g = calloc(1, sizeof *g); *out = g; if (!g) return E_OUTOFMEMORY; g->o.vt = com_vtable("IMFMediaTimeRange", v_range, COUNT(v_range)); atomic_init(&g->o.ref, 1); if (b > a) range_add(g, a, b); return S_OK; }
typedef struct { Obj1 o; u32 code, hr; } MediaErr;
F(me_qi) { return qi1(c, &IID_MediaError, NULL, NULL); }
F(me_release) { u32 n; if (drop(P(Obj1, 0), &n)) free(P(void, 0)); return n; }
F(me_code) { return P(MediaErr, 0)->code; }
F(me_hr) { return P(MediaErr, 0)->hr; }
F(me_set) { if (U32(1) > 5) return E_INVALIDARG; P(MediaErr, 0)->code = U32(1); return S_OK; }
F(me_sethr) { P(MediaErr, 0)->hr = U32(1); return S_OK; }
static const ApiFn v_err[] = { f_me_qi, f_o_addref, f_me_release, f_me_code, f_me_hr, f_me_set, f_me_sethr };
static u32 err_new(u32 code, u32 hr, void **out) { if (!out) return E_POINTER; MediaErr *e = calloc(1, sizeof *e); *out = e; if (!e) return E_OUTOFMEMORY; e->o.vt = com_vtable("IMFMediaError", v_err, COUNT(v_err)); atomic_init(&e->o.ref, 1); e->code = code; e->hr = hr; return S_OK; }

// ======== IMFMediaEngineEx ========

enum { EV_LOADSTART = 1, EV_ABORT = 4, EV_ERROR = 5, EV_EMPTIED = 6, EV_PLAY = 8, EV_PAUSE = 9, EV_META = 10, EV_DATA = 11, EV_PLAYING = 13, EV_CANPLAY = 14, EV_THROUGH = 15, EV_SEEKING = 16, EV_SEEKED = 17, EV_TIME = 18, EV_ENDED = 19, EV_RATE = 20, EV_DURATION = 21, EV_VOLUME = 22, EV_FORMAT = 1000, EV_BALANCE = 1003, EV_FIRST = 1009 };
enum { EN_AUDIO_ONLY = 1, EN_MUTED = 8 };          // MF_MEDIA_ENGINE_AUDIOONLY, MF_MEDIA_ENGINE_FORCEMUTE
typedef struct { Obj1 o; pthread_mutex_t mu; void *cb; u64 hwnd; Player *p; PlayInfo in; u16 *url; void *bytes; u32 flags, gen, loaded;
    double vol, bal, rate, drate; bool muted, loop, autoplay, paused, ended, seeking, down, waiting; u32 net, ready, preload, code, hr; u64 seen; i32 rect[4]; bool has_rect; } Eng;
#define EN P(Eng, 0)
typedef struct { Eng *e; u32 ev; u64 p1; u32 p2; } Note;
static void eng_free(Eng *e) { mfp_quit(e->p); o_release(e->cb); o_release(e->bytes); free(e->url); free(e); }
static void eng_put(Eng *e) { u32 n; if (drop(&e->o, &n)) eng_free(e); }
static void note_run(void *w) { Note *n = w; Eng *e = n->e; const u64 a[3] = { n->ev, n->p1, n->p2 }; if (!e->down && e->cb) com_call(e->cb, 3, 3, a); eng_put(e); free(n); }
static void eng_tell(Eng *e, u32 ev, u64 p1, u32 p2) { Note *n = malloc(sizeof *n); if (!n) return; atomic_fetch_add(&e->o.ref, 1); *n = (Note){ e, ev, p1, p2 }; if (mf_post(note_run, n)) { eng_put(e); free(n); } }
static void eng_volume(Eng *e) { const float v = e->muted || e->flags & EN_MUTED ? 0 : (float)e->vol; if (e->p) mfp_volume(e->p, v * (float)(e->bal > 0 ? 1 - e->bal : 1), v * (float)(e->bal < 0 ? 1 + e->bal : 1)); }
static void eng_note(void *who, int what) { // luồng phát: chỉ đổi cờ rồi gửi tin
    Eng *e = who;
    if (what == NOTE_END) { e->ended = true; e->paused = true; eng_tell(e, EV_TIME, 0, 0); eng_tell(e, EV_PAUSE, 0, 0); eng_tell(e, EV_ENDED, 0, 0); }
    else if (what == NOTE_FRAME) eng_tell(e, EV_FIRST, 0, 0);
    else if (what == NOTE_SEEKED && e->seeking) { e->seeking = false; eng_tell(e, EV_SEEKED, 0, 0); eng_tell(e, EV_TIME, 0, 0); }
    else if (what == NOTE_LOOPED) { eng_tell(e, EV_SEEKING, 0, 0); eng_tell(e, EV_SEEKED, 1, 0); }
}
static void eng_load(void *w) { // luồng việc: mở tệp, đọc mục lục
    Eng *e = w; Src s; char host[4096]; u32 hr = S_OK; Player *p = NULL, *old = NULL;
    pthread_mutex_lock(&e->mu); const u32 gen = e->gen; u16 *url = e->url; e->url = NULL; void *bytes = e->bytes; o_addref(bytes); if (url) { const size_t n = wlen(url) + 1; e->url = malloc(n * 2); if (e->url) memcpy(e->url, url, n * 2); } old = e->p; e->p = NULL; const bool down = e->down; pthread_mutex_unlock(&e->mu);
    mfp_quit(old);
    if (!down) {
        eng_tell(e, EV_LOADSTART, 0, 0);
        if (bytes) hr = mf_src_bytes(&s, bytes); else if (!url || !mf_url(url, host, sizeof host) || !src_file(&s, host)) hr = 0x80070002u;
        if (!hr && !(p = mfp_open(&s, eng_note, e, !(e->flags & EN_AUDIO_ONLY)))) hr = MF_E(0x36C4);
        pthread_mutex_lock(&e->mu);
        if (hr) { e->code = 4; e->hr = hr; e->net = 3; e->ready = 0; } // MF_MEDIA_ENGINE_ERR_SRC_NOT_SUPPORTED, NETWORK_NO_SOURCE
        else if (gen != e->gen || e->down) { old = p; p = NULL; }
        else {
            e->p = p; mfp_info(p, &e->in); e->code = 0; e->net = 1; e->ready = 4; e->ended = false; e->seen = 0; mfp_loop(p, e->loop); if (e->rate != 1) mfp_rate(p, e->rate); eng_volume(e);
            if (e->hwnd) mfp_window(p, e->hwnd, e->has_rect ? e->rect : NULL);
            if (e->autoplay) e->paused = false;
            mfp_state(p, e->paused ? P_PAUSE : P_RUN);
        }
        const bool play = p && !e->paused; e->loaded = gen; pthread_mutex_unlock(&e->mu);
        if (!p && !hr) mfp_quit(old);
        if (hr) eng_tell(e, EV_ERROR, 4, hr);
        else if (p) { eng_tell(e, EV_DURATION, 0, 0); eng_tell(e, EV_META, 0, 0); eng_tell(e, EV_DATA, 0, 0); eng_tell(e, EV_CANPLAY, 0, 0); eng_tell(e, EV_THROUGH, 0, 0); if (play) eng_tell(e, EV_PLAYING, 0, 0); }
    }
    o_release(bytes); free(url); eng_put(e);
}
static u32 eng_open(Eng *e) { pthread_mutex_lock(&e->mu); e->gen++; e->net = 2; e->ready = 0; e->code = 0; pthread_mutex_unlock(&e->mu); atomic_fetch_add(&e->o.ref, 1); const u32 r = mf_post(eng_load, e); if (r) eng_put(e); return r; }
F(en_qi) { return qi1(c, &IID_Engine, &IID_EngineEx, NULL); }
F(en_release) { Eng *e = EN; u32 n; if (drop(&e->o, &n)) eng_free(e); return n; }
#define LIVE Eng *e = EN; if (e->down) return E_SHUTDOWN
F(en_error) { LIVE; if (!P(void *, 1)) return E_POINTER; if (!e->code) { *P(void *, 1) = NULL; return S_OK; } return err_new(e->code, e->hr, P(void *, 1)); }
F(en_seterror) { LIVE; if (U32(1) > 5) return E_INVALIDARG; e->code = U32(1); return S_OK; }
static u32 eng_source(Eng *e, const u16 *url, void *bytes) {
    const size_t n = url ? wlen(url) + 1 : 0; u16 *k = n ? malloc(n * 2) : NULL; if (k) memcpy(k, url, n * 2); else if (n) return E_OUTOFMEMORY;
    o_addref(bytes); pthread_mutex_lock(&e->mu); u16 *ou = e->url; void *ob = e->bytes; e->url = k; e->bytes = bytes; pthread_mutex_unlock(&e->mu); free(ou); o_release(ob);
    return k || bytes ? eng_open(e) : S_OK;
}
F(en_source) { LIVE; return eng_source(e, P(u16, 1), NULL); }
F(en_getsource) { LIVE; if (!P(u64, 1)) return E_POINTER; *P(u64, 1) = e->url ? ole(c, "SysAllocString", (u64)e->url, 0) : 0; return S_OK; }
F(en_net) { return EN->net; }
F(en_preload) { return EN->preload; }
F(en_setpreload) { LIVE; if (U32(1) > 4) return E_INVALIDARG; e->preload = U32(1); return S_OK; }
static double eng_dur(const Eng *e) { return e->p ? (double)e->in.dur / 1e7 : 0; }
F(en_buffered) { LIVE; return range_new(0, eng_dur(e), P(void *, 1)); }
F(en_load) { LIVE; return (e->url || e->bytes) && e->loaded == e->gen ? eng_open(e) : S_OK; } // SetSource đã tự mở; lượt mở ấy chưa xong thì không mở lại
F(en_canplay) { // không có gì chắc chắn khi chưa mở tệp: 1 là có thể, 2 là gần như chắc
    char t[256] = ""; if (!P(u32, 2)) return E_POINTER;
    if (P(u16, 1)) w2a(P(u16, 1), -1, t, sizeof t);
    *P(u32, 2) = !strncasecmp(t, "video/mp4", 9) || !strncasecmp(t, "audio/mp4", 9) || !strncasecmp(t, "audio/mpeg", 10) || !strncasecmp(t, "audio/mp3", 9) || !strncasecmp(t, "audio/wav", 9) || !strncasecmp(t, "audio/x-wav", 11) ? strstr(t, "codecs") ? 2 : 1 : 0;
    return S_OK;
}
F(en_ready) { return EN->ready; }
F(en_isseeking) { return EN->seeking; }
F(en_time) { Eng *e = EN; pthread_mutex_lock(&e->mu); const double t = e->p ? (double)mfp_pos(e->p) / 1e7 : 0; pthread_mutex_unlock(&e->mu); return retd(c, t); }
static u32 eng_seek(Eng *e, double t) {
    if (!(t >= 0)) return E_INVALIDARG;
    pthread_mutex_lock(&e->mu); const bool on = e->p != NULL; if (on) { e->seeking = true; e->ended = false; eng_tell(e, EV_SEEKING, 0, 0); mfp_seek(e->p, (i64)(t * 1e7)); if (!e->in.video && !e->paused) mfp_state(e->p, P_RUN); } pthread_mutex_unlock(&e->mu);
    return on ? S_OK : MF_E(0x36B2);
}
F(en_settime) { LIVE; return eng_seek(e, argd(c, 1)); }
F(en_start) { return retd(c, 0); }
F(en_dur) { const Eng *e = EN; return retd(c, e->p ? eng_dur(e) : NAN); }
F(en_paused) { return EN->paused; }
F(en_drate) { return retd(c, EN->drate); }
F(en_setdrate) { LIVE; e->drate = argd(c, 1); return S_OK; }
F(en_rate) { return retd(c, EN->rate); }
static bool rate_ok(double r) { return r >= 0.25 && r <= 4; } // chưa phát lùi
F(en_setrate) { LIVE; const double r = argd(c, 1); if (!rate_ok(r)) return MF_E(0x36D0); pthread_mutex_lock(&e->mu); e->rate = r; if (e->p) mfp_rate(e->p, r); pthread_mutex_unlock(&e->mu); eng_tell(e, EV_RATE, 0, 0); return S_OK; }
F(en_ended) { return EN->ended; }
F(en_auto) { return EN->autoplay; }
F(en_setauto) { LIVE; e->autoplay = U32(1) != 0; return S_OK; }
F(en_loop) { return EN->loop; }
F(en_setloop) { LIVE; pthread_mutex_lock(&e->mu); e->loop = U32(1) != 0; if (e->p) mfp_loop(e->p, e->loop); pthread_mutex_unlock(&e->mu); return S_OK; }
F(en_play) {
    LIVE; pthread_mutex_lock(&e->mu); const bool was = e->paused; e->paused = false;
    if (e->p) { if (e->ended) { e->ended = false; mfp_seek(e->p, 0); } mfp_state(e->p, P_RUN); }
    const bool on = e->p != NULL; pthread_mutex_unlock(&e->mu);
    if (was) { eng_tell(e, EV_PLAY, 0, 0); if (on) eng_tell(e, EV_PLAYING, 0, 0); }
    return S_OK;
}
F(en_pause) { LIVE; pthread_mutex_lock(&e->mu); const bool was = e->paused; e->paused = true; e->autoplay = false; if (e->p) mfp_state(e->p, P_PAUSE); pthread_mutex_unlock(&e->mu); if (!was) { eng_tell(e, EV_TIME, 0, 0); eng_tell(e, EV_PAUSE, 0, 0); } return S_OK; }
F(en_muted) { return EN->muted; }
F(en_setmuted) { LIVE; pthread_mutex_lock(&e->mu); e->muted = U32(1) != 0; eng_volume(e); pthread_mutex_unlock(&e->mu); eng_tell(e, EV_VOLUME, 0, 0); return S_OK; }
F(en_vol) { return retd(c, EN->vol); }
F(en_setvol) { LIVE; const double v = argd(c, 1); if (!(v >= 0 && v <= 1)) return E_INVALIDARG; pthread_mutex_lock(&e->mu); e->vol = v; eng_volume(e); pthread_mutex_unlock(&e->mu); eng_tell(e, EV_VOLUME, 0, 0); return S_OK; }
F(en_hasvideo) { return EN->p && EN->in.video; }
F(en_hasaudio) { return EN->p && EN->in.audio; }
F(en_size) { LIVE; if (!P(u32, 1) && !P(u32, 2)) return E_POINTER; if (!e->p || !e->in.video) return E_FAIL; if (P(u32, 1)) *P(u32, 1) = (u32)e->in.w; if (P(u32, 2)) *P(u32, 2) = (u32)e->in.h; return S_OK; }
F(en_aspect) { LIVE; if (!e->p || !e->in.video) return E_FAIL; u32 a = (u32)e->in.w, b = (u32)e->in.h; while (b) { const u32 t = a % b; a = b; b = t; } if (P(u32, 1)) *P(u32, 1) = (u32)e->in.w / a; if (P(u32, 2)) *P(u32, 2) = (u32)e->in.h / a; return S_OK; }
F(en_shutdown) { LIVE; pthread_mutex_lock(&e->mu); e->down = true; e->gen++; Player *p = e->p; e->p = NULL; pthread_mutex_unlock(&e->mu); mfp_quit(p); return S_OK; }

// ---- đưa khung phim lên ảnh của game ----
typedef struct { const float *src; i32 dst[4]; u32 border; bool has_border, swap; int W, H; u32 *px; bool bad; } Blit;
static u32 lerp4(u32 a, u32 b, u32 f) { const u32 rb = a & 0xff00ff, ag = a >> 8 & 0xff00ff; return ((rb + (((b & 0xff00ff) - rb) * f >> 8)) & 0xff00ff) | (((ag + (((b >> 8 & 0xff00ff) - ag) * f >> 8)) & 0xff00ff) << 8); }
static void blit(void *who, const u32 *s, int w, int h) { // co giãn hai chiều kiểu tuyến tính, giữ nguyên từng điểm khi cỡ bằng nhau
    Blit *b = who; const float *q = b->src; const float x0 = (q ? q[0] : 0) * (float)w, y0 = (q ? q[1] : 0) * (float)h, x1 = (q ? q[2] : 1) * (float)w, y1 = (q ? q[3] : 1) * (float)h;
    const int L = b->dst[0], T = b->dst[1], dw = b->dst[2] - L, dh = b->dst[3] - T;
    if (!(x1 > x0 && y1 > y0) || dw < 1 || dh < 1) { b->bad = true; return; }
    if (b->has_border) for (size_t i = 0; i < (size_t)b->W * (size_t)b->H; i++) b->px[i] = b->border;
    const i64 sx = (i64)((x1 - x0) / (float)dw * 65536), sy = (i64)((y1 - y0) / (float)dh * 65536); const bool same = sx == 65536 && sy == 65536;
    for (int y = MAX(0, -T); y < dh && T + y < b->H; y++) {
        const i64 fy = MAX((i64)(y0 * 65536) + sy * y + (same ? 0 : sy / 2 - 32768), 0); const int j = MIN((int)(fy >> 16), h - 1), j1 = MIN(j + 1, h - 1); const u32 vy = (u32)(fy >> 8 & 255), *a = s + (size_t)j * (size_t)w, *a1 = s + (size_t)j1 * (size_t)w; u32 *d = b->px + (size_t)(T + y) * (size_t)b->W + L;
        for (int x = MAX(0, -L); x < dw && L + x < b->W; x++) {
            if (same) { d[x] = a[MIN((int)x0 + x, w - 1)] | 0xff000000u; continue; }
            const i64 fx = MAX((i64)(x0 * 65536) + sx * x + sx / 2 - 32768, 0); const int i = MIN((int)(fx >> 16), w - 1), i1 = MIN(i + 1, w - 1); const u32 vx = (u32)(fx >> 8 & 255);
            d[x] = lerp4(lerp4(a[i], a[i1], vx), lerp4(a1[i], a1[i1], vx), vy) | 0xff000000u;
        }
    }
    if (b->swap) for (size_t i = 0; i < (size_t)b->W * (size_t)b->H; i++) { const u32 v = b->px[i]; b->px[i] = (v & 0xff00ff00u) | (v >> 16 & 255) | (v & 255) << 16; }
}
F(en_transfer) { // (ảnh đích, vùng nguồn 0..1, vùng đích, màu viền)
    LIVE; void *tex = NULL, *dev = NULL, *ctx = NULL; const i32 *r = P(i32, 3); const u32 *bd = P(u32, 4); u32 hr;
    if (!P(void, 1)) return E_POINTER;
    if (o_query(P(void, 1), &IID_Texture2D, &tex) || !tex) return E_NOINTERFACE; // IWICBitmap chưa nhận
    struct { u32 w, h, mips, layers, fmt, samples, quality, usage, bind, cpu, misc; } d = { 0 }; u64 a[8] = { (u64)&d }; com_call(tex, 10, 1, a);
    const bool rgba = d.fmt >= 27 && d.fmt <= 32, bgra = d.fmt == 87 || d.fmt == 88 || (d.fmt >= 90 && d.fmt <= 93);
    if (!rgba && !bgra) { o_release(tex); return 0x887A0004u; } // DXGI_ERROR_UNSUPPORTED
    Blit b = { P(float, 2), { r ? r[0] : 0, r ? r[1] : 0, r ? r[2] : (i32)d.w, r ? r[3] : (i32)d.h }, bd ? *bd : 0, bd != NULL, rgba, (int)d.w, (int)d.h, NULL, false };
    const i32 vx = MAX(b.dst[0], 0), vy = MAX(b.dst[1], 0), vr = MIN(b.dst[2], (i32)d.w), vb = MIN(b.dst[3], (i32)d.h); // không có viền thì chỉ chạm vào vùng đích
    b.px = malloc((size_t)d.w * d.h * 4); if (!b.px) { o_release(tex); return E_OUTOFMEMORY; }
    pthread_mutex_lock(&e->mu); hr = e->p && mfp_frame(e->p, blit, &b) ? S_OK : MF_E(0x36B2); pthread_mutex_unlock(&e->mu);
    if (!hr && (b.bad || vr <= vx || vb <= vy)) hr = E_INVALIDARG;
    if (!hr) {
        a[0] = (u64)&dev; com_call(tex, 3, 1, a); a[0] = (u64)&ctx; if (dev) com_call(dev, 40, 1, a);
        const u32 box[6] = { bd ? 0 : (u32)vx, bd ? 0 : (u32)vy, 0, bd ? d.w : (u32)vr, bd ? d.h : (u32)vb, 1 }; const u32 *from = b.px + (size_t)box[1] * d.w + box[0];
        if (!ctx) hr = E_FAIL;
        else if (d.usage == 2) { // D3D11_USAGE_DYNAMIC: phải Map
            struct { u8 *p; u32 row, depth; } m = { 0 }; const u64 q[5] = { (u64)tex, 0, 4, 0, (u64)&m }; hr = com_call(ctx, 14, 5, q);
            if (!hr) { for (u32 y = 0; y < box[4] - box[1]; y++) memcpy(m.p + (size_t)(box[1] + y) * m.row + box[0] * 4, from + (size_t)y * d.w, (box[3] - box[0]) * 4); com_call(ctx, 15, 2, q); }
        } else { const u64 q[6] = { (u64)tex, 0, (u64)box, (u64)from, d.w * 4, 0 }; com_call(ctx, 48, 6, q); }
        o_release(ctx); o_release(dev);
    }
    free(b.px); o_release(tex); return hr;
}
F(en_tick) { // có khung mới kể từ lần hỏi trước
    LIVE; i64 t = 0; u64 n = 0; if (!P(i64, 1)) return E_POINTER;
    pthread_mutex_lock(&e->mu); if (e->p) n = mfp_frame_no(e->p, &t); const bool fresh = n && n != e->seen; if (fresh) e->seen = n; pthread_mutex_unlock(&e->mu);
    if (fresh) *P(i64, 1) = t;
    return fresh ? S_OK : S_FALSE;
}
F(en_bytes) { LIVE; if (!P(void, 1)) return E_POINTER; return eng_source(e, P(u16, 2), P(void, 1)); }
F(en_stats) { LIVE; u8 *v = P(u8, 2); if (!v) return E_POINTER; memset(v, 0, 24); *(u16 *)v = 19; pthread_mutex_lock(&e->mu); if (U32(1) == 0 && e->p) *(u32 *)(v + 8) = (u32)mfp_frame_no(e->p, NULL); pthread_mutex_unlock(&e->mu); return U32(1) > 5 ? E_INVALIDARG : S_OK; } // FRAMES_RENDERED
F(en_update) { LIVE; const i32 *r = P(i32, 2); if (r) { memcpy(e->rect, r, 16); e->has_rect = true; } pthread_mutex_lock(&e->mu); if (e->p && e->hwnd) mfp_window(e->p, e->hwnd, e->has_rect ? e->rect : NULL); pthread_mutex_unlock(&e->mu); return e->hwnd ? S_OK : E_REQUEST; }
F(en_bal) { return retd(c, EN->bal); }
F(en_setbal) { LIVE; const double v = argd(c, 1); if (!(v >= -1 && v <= 1)) return E_INVALIDARG; pthread_mutex_lock(&e->mu); e->bal = v; eng_volume(e); pthread_mutex_unlock(&e->mu); eng_tell(e, EV_BALANCE, 0, 0); return S_OK; }
F(en_rateok) { return rate_ok(argd(c, 1)); }
F(en_step) { LIVE; if (!e->p || !e->in.video || !e->paused) return E_REQUEST; return eng_seek(e, (double)mfp_pos(e->p) / 1e7 + (U32(1) ? 1 : -1) / (e->in.fps > 0 ? e->in.fps : 30)); }
F(en_chars) { LIVE; if (!P(u32, 1)) return E_POINTER; *P(u32, 1) = 4 | 0x10; return S_OK; }
F(en_attr) { LIVE; GUID(PD_DURATION, 0x6c990d33, 0xbb8e, 0x477a, { 0x85, 0x98, 0x0d, 0x5d, 0x96, 0xfc, 0xd8, 0x8a }); u8 *v = P(u8, 2); if (!v) return E_POINTER; memset(v, 0, 24); if (!e->p || !guid_eq(P(Guid, 1), &PD_DURATION)) return MF_E(0x36E6); *(u16 *)v = 21; *(i64 *)(v + 8) = e->in.dur; return S_OK; }
F(en_streams) { LIVE; if (!P(u32, 1)) return E_POINTER; if (!e->p) return E_REQUEST; *P(u32, 1) = (u32)e->in.video + e->in.audio; return S_OK; }
F(en_streamattr) { return P(u8, 3) ? MF_E(0x36E6) : E_POINTER; }
F(en_streamsel) { LIVE; if (!P(u32, 2)) return E_POINTER; if (!e->p || U32(1) >= (u32)e->in.video + e->in.audio) return MF_E(0x36B3); *P(u32, 2) = 1; return S_OK; }
F(en_setsel) { LIVE; if (!e->p || U32(1) >= (u32)e->in.video + e->in.audio) return MF_E(0x36B3); return U32(2) ? S_OK : E_NOTIMPL; }
F(en_false) { if (!P(u32, 1)) return E_POINTER; *P(u32, 1) = 0; return S_OK; }
F(en_no) { return 0; }
F(en_settimeex) { LIVE; return eng_seek(e, argd(c, 1)); }
static const ApiFn v_engine[] = { f_en_qi, f_o_addref, f_en_release, f_en_error, f_en_seterror, f_notimpl, f_en_source, f_en_getsource, f_en_net, f_en_preload, f_en_setpreload, f_en_buffered, f_en_load, f_en_canplay, f_en_ready, f_en_isseeking, f_en_time, f_en_settime, f_en_start, f_en_dur, f_en_paused, f_en_drate, f_en_setdrate,
    f_en_rate, f_en_setrate, f_en_buffered, f_en_buffered, f_en_ended, f_en_auto, f_en_setauto, f_en_loop, f_en_setloop, f_en_play, f_en_pause, f_en_muted, f_en_setmuted, f_en_vol, f_en_setvol, f_en_hasvideo, f_en_hasaudio, f_en_size, f_en_aspect, f_en_shutdown, f_en_transfer, f_en_tick,
    // Ex: từ SetSourceFromByteStream
    f_en_bytes, f_en_stats, f_en_update, f_en_bal, f_en_setbal, f_en_rateok, f_en_step, f_en_chars, f_en_attr, f_en_streams, f_en_streamattr, f_en_streamsel, f_en_setsel, f_ok, f_en_false, f_notimpl, f_notimpl, f_ok, f_notimpl, f_notimpl, f_ok, f_en_no, f_notimpl, f_notimpl, f_notimpl, f_notimpl,
    f_notimpl, f_notimpl, f_notimpl, f_en_false, f_ok, f_en_false, f_ok, f_en_false, f_ok, f_en_settimeex, f_ok };
F(ef_qi) { return qi1(c, &IID_EngineFactory, NULL, NULL); }
F(ef_release) { u32 n; if (drop(P(Obj1, 0), &n)) free(P(void, 0)); return n; }
F(ef_make) { // (cờ, thuộc tính, **ra)
    void *at = P(void, 2), **o = P(void *, 3); if (!at || !o) return E_POINTER; *o = NULL;
    void *cb = o_getu(at, &EN_CALLBACK, &IID_EngineNotify); if (!cb) return MF_E(0x36E6); // bắt buộc có người nghe
    Eng *e = calloc(1, sizeof *e); if (!e) { o_release(cb); return E_OUTOFMEMORY; }
    e->o.vt = com_vtable("IMFMediaEngineEx", v_engine, COUNT(v_engine)); atomic_init(&e->o.ref, 1); pthread_mutex_init(&e->mu, NULL); e->cb = cb; e->flags = U32(1); e->vol = e->rate = e->drate = 1; e->paused = true; u64 h = 0; if (o_get64(at, &EN_HWND, &h)) e->hwnd = h;
    *o = e; return S_OK;
}
F(ef_range) { return range_new(0, 0, P(void *, 1)); }
F(ef_error) { return err_new(0, 0, P(void *, 1)); }
static const ApiFn v_factory[] = { f_ef_qi, f_o_addref, f_ef_release, f_ef_make, f_ef_range, f_ef_error };
static u32 factory_make(const Guid *iid, void **out) { Obj1 *f = calloc(1, sizeof *f); if (!f) return E_OUTOFMEMORY; f->vt = com_vtable("IMFMediaEngineClassFactory", v_factory, COUNT(v_factory)); atomic_init(&f->ref, 1); const u32 e = o_query(f, iid, out); o_release(f); return e; }

// ======== sơ đồ nối ========

typedef struct TopoNode { union { u64 vt; u8 raw[MF_ATTR_SIZE]; } at; u32 type; u64 id; void *obj; struct { struct TopoNode *to; u32 ix; void *type; } in[8], out[8]; u32 nin, nout; } TopoNode; // to: không giữ, để khỏi thành vòng
typedef struct { union { u64 vt; u8 raw[MF_ATTR_SIZE]; } at; u64 id; TopoNode *n[64]; u32 cnt; } Topo;
static _Atomic u64 topo_ids = 1;
static u32 at_query(Cpu *c, const Guid *own) { u64 *o = P(u64, 2); const Guid *g = P(Guid, 1); if (!o) return E_POINTER; *o = 0; if (!guid_eq(g, &IID_IUnknown) && !guid_eq(g, &IID_Attributes) && !guid_eq(g, own)) return E_NOINTERFACE; o_addref(P(void, 0)); *o = arg(c, 0); return S_OK; }
#define ND P(TopoNode, 0)
F(n_qi) { return at_query(c, &IID_Node); }
static void node_cut(TopoNode *n, u32 i) { TopoNode *t = n->out[i].to; if (t) { t->in[n->out[i].ix].to = NULL; n->out[i].to = NULL; } }
static void node_free(void *p) { TopoNode *n = p; for (u32 i = 0; i < 8; i++) { node_cut(n, i); if (n->in[i].to) n->in[i].to->out[n->in[i].ix].to = NULL; o_release(n->in[i].type); o_release(n->out[i].type); } o_release(n->obj); }
F(n_setobj) { TopoNode *n = ND; o_addref(P(void, 1)); void *old = n->obj; n->obj = P(void, 1); o_release(old); return S_OK; }
F(n_getobj) { TopoNode *n = ND; if (!P(void *, 1)) return E_POINTER; *P(void *, 1) = n->obj; if (!n->obj) return E_FAIL; o_addref(n->obj); return S_OK; }
F(n_type) { if (!P(u32, 1)) return E_POINTER; *P(u32, 1) = ND->type; return S_OK; }
F(n_id) { if (!P(u64, 1)) return E_POINTER; *P(u64, 1) = ND->id; return S_OK; }
F(n_setid) { ND->id = arg(c, 1); return S_OK; }
F(n_incount) { if (!P(u32, 1)) return E_POINTER; *P(u32, 1) = ND->nin; return S_OK; }
F(n_outcount) { if (!P(u32, 1)) return E_POINTER; *P(u32, 1) = ND->nout; return S_OK; }
F(n_connect) { TopoNode *n = ND, *t = P(TopoNode, 2); const u32 i = U32(1), k = U32(3); if (!t) return E_POINTER; if (i > 7 || k > 7 || n->type == 0 || t->type == 1) return E_INVALIDARG; node_cut(n, i); if (t->in[k].to) t->in[k].to->out[t->in[k].ix].to = NULL; n->out[i].to = t; n->out[i].ix = k; t->in[k].to = n; t->in[k].ix = i; n->nout = MAX(n->nout, i + 1); t->nin = MAX(t->nin, k + 1); return S_OK; }
F(n_disconnect) { TopoNode *n = ND; if (U32(1) >= n->nout) return E_INVALIDARG; if (!n->out[U32(1)].to) return MF_E(0x36B2); node_cut(n, U32(1)); return S_OK; }
#define LINK(fn, side, cnt) F(fn) { TopoNode *n = ND; const u32 i = U32(1); if (!P(void *, 2)) return E_POINTER; *P(void *, 2) = NULL; if (i >= n->cnt) return E_INVALIDARG; if (!n->side[i].to) return MF_E(0x36B2); o_addref(n->side[i].to); *P(void *, 2) = n->side[i].to; if (P(u32, 3)) *P(u32, 3) = n->side[i].ix; return S_OK; }
LINK(n_getin, in, nin) LINK(n_getout, out, nout)
#define PREF(set, get, side, cnt) F(set) { TopoNode *n = ND; const u32 i = U32(1); if (i > 7) return E_INVALIDARG; o_addref(P(void, 2)); o_release(n->side[i].type); n->side[i].type = P(void, 2); n->cnt = MAX(n->cnt, i + 1); return S_OK; } \
    F(get) { TopoNode *n = ND; if (!P(void *, 2)) return E_POINTER; *P(void *, 2) = NULL; if (U32(1) > 7) return E_INVALIDARG; void *t = n->side[U32(1)].type; if (!t) return E_FAIL; o_addref(t); *P(void *, 2) = t; return S_OK; }
PREF(n_setouttype, n_getouttype, out, nout) PREF(n_setintype, n_getintype, in, nin)
static void node_copy(TopoNode *from, TopoNode *to) { mf_attr_copy(from, to); to->id = from->id; o_addref(from->obj); o_release(to->obj); to->obj = from->obj; for (int i = 0; i < 8; i++) { o_addref(from->in[i].type); o_addref(from->out[i].type); o_release(to->in[i].type); o_release(to->out[i].type); to->in[i].type = from->in[i].type; to->out[i].type = from->out[i].type; } to->nin = from->nin; to->nout = from->nout; }
F(n_clone) { TopoNode *f = P(TopoNode, 1); if (!f) return E_POINTER; if (f->type != ND->type) return E_INVALIDARG; node_copy(f, ND); return S_OK; }
static ApiFn v_node[33 + 16] = { f_n_qi, [33] = f_n_setobj, f_n_getobj, f_n_type, f_n_id, f_n_setid, f_n_incount, f_n_outcount, f_n_connect, f_n_disconnect, f_n_getin, f_n_getout, f_n_setouttype, f_n_getouttype, f_n_setintype, f_n_getintype, f_n_clone };
static TopoNode *node_new(u32 type) { TopoNode *n = calloc(1, sizeof *n); if (!n) return NULL; mf_attr_embed(n, "IMFTopologyNode", v_node, COUNT(v_node), node_free); n->type = type; n->id = atomic_fetch_add(&topo_ids, 1); return n; }
F(MFCreateTopologyNode) { if (!P(void *, 1)) return E_POINTER; *P(void *, 1) = NULL; if (U32(0) > 3) return E_INVALIDARG; return (*P(void *, 1) = node_new(U32(0))) ? S_OK : E_OUTOFMEMORY; }
#define TO P(Topo, 0)
F(p_qi) { return at_query(c, &IID_Topology); }
static void topo_clear(Topo *t) { while (t->cnt) o_release(t->n[--t->cnt]); }
static void topo_free(void *p) { topo_clear(p); }
F(p_id) { if (!P(u64, 1)) return E_POINTER; *P(u64, 1) = TO->id; return S_OK; }
F(p_add) { Topo *t = TO; TopoNode *n = P(TopoNode, 1); if (!n) return E_POINTER; for (u32 i = 0; i < t->cnt; i++) if (t->n[i]->id == n->id) return E_INVALIDARG; if (t->cnt == 64) return E_OUTOFMEMORY; o_addref(n); t->n[t->cnt++] = n; return S_OK; }
F(p_remove) { Topo *t = TO; for (u32 i = 0; i < t->cnt; i++) if (t->n[i] == P(TopoNode, 1)) { TopoNode *n = t->n[i]; memmove(t->n + i, t->n + i + 1, (t->cnt - i - 1) * 8ull); t->cnt--; o_release(n); return S_OK; } return E_INVALIDARG; }
F(p_count) { if (!P(u16, 1)) return E_POINTER; *P(u16, 1) = (u16)TO->cnt; return S_OK; }
F(p_node) { Topo *t = TO; const u32 i = U32(1) & 0xffff; if (!P(void *, 2)) return E_POINTER; if (i >= t->cnt) return E_INVALIDARG; o_addref(t->n[i]); *P(void *, 2) = t->n[i]; return S_OK; }
F(p_clear) { topo_clear(TO); return S_OK; }
static u32 topo_copy(Topo *f, Topo *t) {
    topo_clear(t); mf_attr_copy(f, t);
    for (u32 i = 0; i < f->cnt; i++) { TopoNode *n = node_new(f->n[i]->type); if (!n) return E_OUTOFMEMORY; node_copy(f->n[i], n); t->n[t->cnt++] = n; }
    for (u32 i = 0; i < f->cnt; i++) for (u32 k = 0; k < 8; k++) if (f->n[i]->out[k].to) for (u32 j = 0; j < f->cnt; j++) if (f->n[j] == f->n[i]->out[k].to) { const u32 ix = f->n[i]->out[k].ix; t->n[i]->out[k].to = t->n[j]; t->n[i]->out[k].ix = ix; t->n[j]->in[ix].to = t->n[i]; t->n[j]->in[ix].ix = k; }
    return S_OK;
}
F(p_clone) { return P(Topo, 1) ? topo_copy(P(Topo, 1), TO) : E_POINTER; }
F(p_byid) { Topo *t = TO; if (!P(void *, 2)) return E_POINTER; *P(void *, 2) = NULL; for (u32 i = 0; i < t->cnt; i++) if (t->n[i]->id == arg(c, 1)) { o_addref(t->n[i]); *P(void *, 2) = t->n[i]; return S_OK; } return MF_E(0x36D5); } // MF_E_NOT_FOUND
static u32 topo_list(Topo *t, u32 type, void **o) { if (!o) return E_POINTER; const u64 a = (u64)o; const u32 e = (u32)guest_call(&self->cpu, api_address("mfplat", "MFCreateCollection"), 1, &a); if (!e) for (u32 i = 0; i < t->cnt; i++) if (t->n[i]->type == type) { const u64 b = (u64)t->n[i]; com_call(*o, 5, 1, &b); } return e; }
F(p_sources) { return topo_list(TO, 1, P(void *, 1)); }
F(p_outputs) { return topo_list(TO, 0, P(void *, 1)); }
static ApiFn v_topo[33 + 10] = { f_p_qi, [33] = f_p_id, f_p_add, f_p_remove, f_p_count, f_p_node, f_p_clear, f_p_clone, f_p_byid, f_p_sources, f_p_outputs };
static Topo *topo_new(void) { Topo *t = calloc(1, sizeof *t); if (!t) return NULL; mf_attr_embed(t, "IMFTopology", v_topo, COUNT(v_topo), topo_free); t->id = atomic_fetch_add(&topo_ids, 1); return t; }
F(MFCreateTopology) { if (!P(void *, 0)) return E_POINTER; return (*P(void *, 0) = topo_new()) ? S_OK : E_OUTOFMEMORY; }
F(MFGetTopoNodeCurrentType) { TopoNode *n = P(TopoNode, 0); if (!n || !P(void *, 3)) return E_POINTER; *P(void *, 3) = NULL; if (U32(1) > 7) return E_INVALIDARG; void *t = U32(2) ? n->out[U32(1)].type : n->in[U32(1)].type; if (!t) return MF_E(0x36B4); o_addref(t); *P(void *, 3) = t; return S_OK; }
F(tl_qi) { return qi1(c, &IID_TopoLoader, NULL, NULL); }
F(tl_release) { u32 n; if (drop(P(Obj1, 0), &n)) free(P(void, 0)); return n; }
F(tl_load) { Topo *f = P(Topo, 1), *t; if (!f || !P(void *, 2)) return E_POINTER; *P(void *, 2) = NULL; if (!f->cnt) return E_INVALIDARG; if (!(t = topo_new())) return E_OUTOFMEMORY; const u32 e = topo_copy(f, t); if (e) { o_release(t); return e; } *P(void *, 2) = t; return S_OK; } // bộ giải mã được máy phát tự chọn nên không cần chèn nút
static const ApiFn v_loader[] = { f_tl_qi, f_o_addref, f_tl_release, f_tl_load };
F(MFCreateTopoLoader) { if (!P(void *, 0)) return E_POINTER; Obj1 *f = calloc(1, sizeof *f); *P(void *, 0) = f; if (!f) return E_OUTOFMEMORY; f->vt = com_vtable("IMFTopoLoader", v_loader, COUNT(v_loader)); atomic_init(&f->ref, 1); return S_OK; }

// ---- đích phát: chỉ là tờ khai, việc phát nằm trong MediaSession ----
static u32 sink_new(u32 kind, u64 hwnd, void **out) { if (!out) return E_POINTER; void *a = mf_activate(); *out = a; if (!a) return E_OUTOFMEMORY; o_set32(a, &VIGIL_SINK, kind); if (hwnd) o_set64(a, &VIGIL_HWND, hwnd); return S_OK; }
F(MFCreateVideoRendererActivate) { return sink_new(1, arg(c, 0), P(void *, 1)); }
F(MFCreateAudioRendererActivate) { return sink_new(2, 0, P(void *, 0)); }

// ======== IMFMediaSession ========

enum { SF_SESSION, SF_SERVICE, SF_DISPLAY, SF_VOLUME, SF_RATE, SF_CLOCK, SF_COUNT };
struct Sess; typedef struct { u64 vt; struct Sess *s; } SFace;
typedef struct Sess { SFace f[SF_COUNT]; _Atomic u32 ref; pthread_mutex_t mu; void *queue; Player *p; PlayInfo in; Topo *topo; u64 hwnd; i32 rect[4]; bool has_rect, mute, down, ended, video_on, full; float vol, rate; int state; u32 aspect, prefs, border; } Sess; // state: 0 chưa có gì, 1 chạy, 2 dừng, 3 tạm dừng, như MFCLOCK_STATE
#define SS (P(SFace, 0)->s)
F(z_qi) {
    static const struct { const Guid *id; int f; } map[] = { { &IID_IUnknown, 0 }, { &IID_Session, 0 }, { &IID_EventGen, 0 }, { &IID_GetService, SF_SERVICE }, { &IID_RateControl, SF_RATE }, { &IID_Display, SF_DISPLAY }, { &IID_SimpleVol, SF_VOLUME }, { &IID_Clock, SF_CLOCK }, { &IID_PresClock, SF_CLOCK } };
    if (!P(u64, 2)) return E_POINTER;
    *P(u64, 2) = 0; for (int i = 0; i < COUNT(map); i++) if (guid_eq(P(Guid, 1), map[i].id)) { atomic_fetch_add(&SS->ref, 1); *P(u64, 2) = (u64)&SS->f[map[i].f]; return S_OK; }
    return E_NOINTERFACE;
}
static void sess_put(Sess *s) { if (atomic_fetch_sub(&s->ref, 1) != 1) return; mfp_quit(s->p); com_call(s->queue, 9, 0, NULL); o_release(s->queue); o_release(s->topo); free(s); }
F(z_addref) { return atomic_fetch_add(&SS->ref, 1) + 1; }
F(z_release) { Sess *s = SS; const u32 n = atomic_load(&s->ref) - 1; sess_put(s); return n; }
#define ZCOM f_z_qi, f_z_addref, f_z_release
static u64 to_queue(Cpu *c, int slot, int n) { const u64 a[4] = { arg(c, 1), arg(c, 2), arg(c, 3), n > 3 ? arg(c, 4) : 0 }; return com_call(SS->queue, slot, n, a); }
F(z_get) { return to_queue(c, 3, 2); }
F(z_begin) { return to_queue(c, 4, 2); }
F(z_end) { return to_queue(c, 5, 2); }
F(z_put) { return to_queue(c, 7, 4); }
static void sess_tell(Sess *s, u32 type, u32 status, void *unk, u32 topo_status) { u8 v[24] = { 0 }; if (unk) { *(u16 *)v = 13; *(void **)(v + 8) = unk; } void *e = mf_event(type, status, v); if (!e) return; if (topo_status) o_set32(e, &EV_TOPO_STATUS, topo_status); mf_event_put(s->queue, e); }
enum { OP_TOPO, OP_CLEAR, OP_START, OP_PAUSE, OP_STOP, OP_CLOSE, OP_ENDED };
typedef struct { Sess *s; int op; Topo *t; i64 at; u32 flags; } SOp;
static void sess_window(Sess *s) { if (s->p && s->in.video && s->video_on) mfp_window(s->p, s->hwnd, s->has_rect ? s->rect : NULL); }
static void sess_sound(Sess *s) { if (s->p) mfp_volume(s->p, s->mute ? 0 : s->vol, s->mute ? 0 : s->vol); }
static void sess_note(void *who, int what);
static u32 sess_build(Sess *s, Topo *t, Player **out) { // nguồn và đích lấy từ sơ đồ; nút biến đổi của chương trình thì không nối được
    void *src = NULL; u64 hwnd = 0; bool video = false, audio = false; u32 e = S_OK; Src x;
    static const Guid any = { 0, 0, 0, { 0xc0, 0, 0, 0, 0, 0, 0, 0x46 } };
    for (u32 i = 0; i < t->cnt; i++) {
        TopoNode *n = t->n[i];
        if (n->type == 1 && !src) src = o_getu(n, &TN_SOURCE, &any);
        else if (n->type == 2) e = MF_E(0x5214);   // MF_E_TOPO_UNSUPPORTED
        else if (n->type == 0) { void *at = NULL; if (o_query(n->obj, &IID_Attributes, &at) || !at) { e = MF_E(0x5214); continue; } const u32 k = o_get32(at, &VIGIL_SINK, 0); if (k == 1) { video = true; o_get64(at, &VIGIL_HWND, &hwnd); } else if (k == 2) audio = true; else e = MF_E(0x5214); o_release(at); }
    }
    if (!src && !e) e = MF_E(0x521a);              // MF_E_TOPO_MISSING_SOURCE
    if (!e && !video && !audio) e = E_INVALIDARG;
    if (!e) e = mf_src_of(src, &x);
    o_release(src);
    if (e) return e;
    if (!(*out = mfp_open(&x, sess_note, s, false))) return MF_E(0x36C4);
    if (hwnd) s->hwnd = hwnd;
    s->video_on = video; if (!audio) s->mute = true;
    return S_OK;
}
static void sess_run(void *w) { // luồng việc: các lệnh chạy đúng thứ tự đã gọi
    SOp *o = w; Sess *s = o->s; Player *old = NULL;
    if (s->down) goto out;
    if (o->op == OP_TOPO) {
        Player *p = NULL; const u32 e = sess_build(s, o->t, &p);
        pthread_mutex_lock(&s->mu); if (!e) { old = s->p; s->p = p; mfp_info(p, &s->in); void *ot = s->topo; s->topo = o->t; o_addref(o->t); o_release(ot); s->state = 2; s->ended = false; sess_window(s); sess_sound(s); if (s->rate != 1) mfp_rate(p, s->rate); } pthread_mutex_unlock(&s->mu);
        mfp_quit(old); sess_tell(s, 101, e, o->t, 0); if (!e) sess_tell(s, 111, 0, o->t, 100); // MESessionTopologySet, MESessionTopologyStatus (sẵn sàng)
        if (!e) { pthread_mutex_lock(&s->mu); mfp_state(p, P_STOP); pthread_mutex_unlock(&s->mu); }
    } else if (o->op == OP_CLEAR || o->op == OP_CLOSE) { pthread_mutex_lock(&s->mu); old = s->p; s->p = NULL; s->state = 0; pthread_mutex_unlock(&s->mu); mfp_quit(old); sess_tell(s, o->op == OP_CLEAR ? 102 : 106, 0, NULL, 0); }
    else {
        pthread_mutex_lock(&s->mu); Player *p = s->p; u32 e = p ? S_OK : E_REQUEST, type = 0;
        if (o->op == OP_START) { type = 103; if (p) { if (o->flags) mfp_seek(p, o->at); else if (s->ended || s->state == 2) mfp_seek(p, 0); s->ended = false; mfp_state(p, P_RUN); s->state = 1; } }
        else if (o->op == OP_PAUSE) { type = 104; if (p && s->state != 1) e = MF_E(0x36FC); else if (p) { mfp_state(p, P_PAUSE); s->state = 3; } } // MF_E_SESSION_PAUSEWHILESTOPPED
        else if (o->op == OP_STOP) { type = 105; if (p) { mfp_state(p, P_STOP); mfp_seek(p, 0); s->state = 2; } }
        else if (o->op == OP_ENDED && p) { s->ended = true; s->state = 2; mfp_state(p, P_STOP); }
        pthread_mutex_unlock(&s->mu);
        if (type) sess_tell(s, type, e, NULL, 0); else { sess_tell(s, 211, 0, NULL, 0); sess_tell(s, 107, 0, NULL, 0); } // MEEndOfPresentation, MESessionEnded
    }
out: o_release(o->t); sess_put(s); free(o);
}
static u32 sess_op(Sess *s, int op, Topo *t, i64 at, u32 flags) { if (s->down) return E_SHUTDOWN; SOp *o = malloc(sizeof *o); if (!o) return E_OUTOFMEMORY; *o = (SOp){ s, op, t, at, flags }; o_addref(t); atomic_fetch_add(&s->ref, 1); const u32 e = mf_post(sess_run, o); if (e) { o_release(t); sess_put(s); free(o); } return e; }
static void sess_note(void *who, int what) { if (what == NOTE_END) sess_op(who, OP_ENDED, NULL, 0, 0); }
F(z_topo) { Topo *t = P(Topo, 2); if (!t) return U32(1) & 4 ? sess_op(SS, OP_CLEAR, NULL, 0, 0) : E_INVALIDARG; Topo *k = topo_new(); if (!k) return E_OUTOFMEMORY; topo_copy(t, k); k->id = t->id; const u32 e = sess_op(SS, OP_TOPO, k, 0, U32(1)); o_release(k); return e; } // chép lại: chương trình hay thả sơ đồ ngay
F(z_clear) { return sess_op(SS, OP_CLEAR, NULL, 0, 0); }
F(z_start) { static const Guid z; const u8 *v = P(u8, 2); if (P(Guid, 1) && !guid_eq(P(Guid, 1), &z)) return MF_E(0x36C6); const u16 t = v ? *(const u16 *)v : 0; if (t != 0 && t != 20 && t != 21) return MF_E(0x36BD); return sess_op(SS, OP_START, NULL, t ? *(const i64 *)(v + 8) : 0, t != 0); }
F(z_pause) { return sess_op(SS, OP_PAUSE, NULL, 0, 0); }
F(z_stop) { return sess_op(SS, OP_STOP, NULL, 0, 0); }
F(z_close) { return sess_op(SS, OP_CLOSE, NULL, 0, 0); }
F(z_down) { Sess *s = SS; if (s->down) return E_SHUTDOWN; pthread_mutex_lock(&s->mu); s->down = true; Player *p = s->p; s->p = NULL; pthread_mutex_unlock(&s->mu); mfp_quit(p); com_call(s->queue, 9, 0, NULL); return S_OK; }
F(z_clock) { Sess *s = SS; if (!P(void *, 1)) return E_POINTER; if (s->down) return E_SHUTDOWN; atomic_fetch_add(&s->ref, 1); *P(void *, 1) = &s->f[SF_CLOCK]; return S_OK; }
F(z_caps) { if (!P(u32, 1)) return E_POINTER; if (SS->down) return E_SHUTDOWN; *P(u32, 1) = SS->p ? 1 | 2 | 4 | 0x10 : 0; return S_OK; } // chạy, tua, tạm dừng, đổi tốc độ
F(z_full) { Sess *s = SS; if (!P(void *, 3)) return E_POINTER; *P(void *, 3) = NULL; if (!s->topo) return E_REQUEST; if (!(U32(1) & 1) && s->topo->id != arg(c, 2)) return E_INVALIDARG; o_addref(s->topo); *P(void *, 3) = s->topo; return S_OK; }
static const ApiFn v_session[] = { ZCOM, f_z_get, f_z_begin, f_z_end, f_z_put, f_z_topo, f_z_clear, f_z_start, f_z_pause, f_z_stop, f_z_close, f_z_down, f_z_clock, f_z_caps, f_z_full };
F(z_service) { // (dịch vụ, iid, **ra)
    static const struct { const Guid *id; int f; } map[] = { { &SV_VIDEO, SF_DISPLAY }, { &SV_VOLUME, SF_VOLUME }, { &SV_RATE, SF_RATE } };
    Sess *s = SS; if (!P(void *, 3)) return E_POINTER;
    *P(void *, 3) = NULL;
    for (int i = 0; i < COUNT(map); i++) if (guid_eq(P(Guid, 1), map[i].id)) { if (map[i].f == SF_DISPLAY && !(s->p && s->in.video)) return E_SERVICE; const u64 a[2] = { arg(c, 2), arg(c, 3) }; return com_call(&s->f[map[i].f], 0, 2, a); }
    return E_SERVICE;
}
static const ApiFn v_service[] = { ZCOM, f_z_service };
F(w_size) { const Sess *s = SS; for (int i = 1; i < 3; i++) if (P(i32, i)) { P(i32, i)[0] = s->in.w; P(i32, i)[1] = s->in.h; } return S_OK; }
F(w_ideal) { for (int i = 1; i < 3; i++) if (P(i32, i)) { P(i32, i)[0] = i == 1 ? 1 : 8192; P(i32, i)[1] = i == 1 ? 1 : 8192; } return S_OK; }
F(w_setpos) { Sess *s = SS; const i32 *r = P(i32, 2); if (!r && !P(void, 1)) return E_POINTER; if (r && (r[2] < r[0] || r[3] < r[1])) return E_INVALIDARG; pthread_mutex_lock(&s->mu); if (r) { memcpy(s->rect, r, 16); s->has_rect = true; } sess_window(s); pthread_mutex_unlock(&s->mu); return S_OK; }
F(w_getpos) { const Sess *s = SS; if (!P(float, 1) || !P(i32, 2)) return E_POINTER; memcpy(P(u8, 1), (const float[]){ 0, 0, 1, 1 }, 16); memcpy(P(i32, 2), s->rect, 16); return S_OK; }
F(w_setaspect) { if (U32(1) & ~15u) return E_INVALIDARG; SS->aspect = U32(1); return S_OK; }
F(w_getaspect) { if (!P(u32, 1)) return E_POINTER; *P(u32, 1) = SS->aspect; return S_OK; }
F(w_setwnd) { Sess *s = SS; if (!arg(c, 1)) return E_INVALIDARG; pthread_mutex_lock(&s->mu); s->hwnd = arg(c, 1); sess_window(s); pthread_mutex_unlock(&s->mu); return S_OK; }
F(w_getwnd) { if (!P(u64, 1)) return E_POINTER; *P(u64, 1) = SS->hwnd; return S_OK; }
F(w_repaint) { Sess *s = SS; pthread_mutex_lock(&s->mu); sess_window(s); pthread_mutex_unlock(&s->mu); return S_OK; }
F(w_setborder) { SS->border = U32(1); return S_OK; }
F(w_getborder) { if (!P(u32, 1)) return E_POINTER; *P(u32, 1) = SS->border; return S_OK; }
F(w_setprefs) { SS->prefs = U32(1); return S_OK; }
F(w_getprefs) { if (!P(u32, 1)) return E_POINTER; *P(u32, 1) = SS->prefs; return S_OK; }
F(w_setfull) { SS->full = U32(1) != 0; return S_OK; }
F(w_getfull) { if (!P(u32, 1)) return E_POINTER; *P(u32, 1) = SS->full; return S_OK; }
static const ApiFn v_display[] = { ZCOM, f_w_size, f_w_ideal, f_w_setpos, f_w_getpos, f_w_setaspect, f_w_getaspect, f_w_setwnd, f_w_getwnd, f_w_repaint, f_notimpl, f_w_setborder, f_w_getborder, f_w_setprefs, f_w_getprefs, f_w_setfull, f_w_getfull };
F(u_set) { Sess *s = SS; const float v = argf(c, 1); if (!(v >= 0 && v <= 1)) return E_INVALIDARG; pthread_mutex_lock(&s->mu); s->vol = v; sess_sound(s); pthread_mutex_unlock(&s->mu); return S_OK; }
F(u_get) { if (!P(float, 1)) return E_POINTER; *P(float, 1) = SS->vol; return S_OK; }
F(u_mute) { Sess *s = SS; pthread_mutex_lock(&s->mu); s->mute = U32(1) != 0; sess_sound(s); pthread_mutex_unlock(&s->mu); return S_OK; }
F(u_muted) { if (!P(u32, 1)) return E_POINTER; *P(u32, 1) = SS->mute; return S_OK; }
static const ApiFn v_volume[] = { ZCOM, f_u_set, f_u_get, f_u_mute, f_u_muted };
F(a_set) { Sess *s = SS; const float v = argf(c, 2); if (!(v >= 0.25f && v <= 4)) return MF_E(0x36D0); pthread_mutex_lock(&s->mu); s->rate = v; if (s->p) mfp_rate(s->p, v); pthread_mutex_unlock(&s->mu); sess_tell(s, 108, 0, NULL, 0); return S_OK; }
F(a_get) { if (P(u32, 1)) *P(u32, 1) = 0; if (!P(float, 2)) return E_POINTER; *P(float, 2) = SS->rate; return S_OK; }
static const ApiFn v_rate[] = { ZCOM, f_a_set, f_a_get };
static u32 clock_props(u8 *p) { if (!p) return E_POINTER; memset(p, 0, 48); *(u32 *)(p + 24) = 0; *(u64 *)(p + 32) = 10000000; *(u32 *)(p + 40) = 10; *(u32 *)(p + 44) = 10000; return S_OK; } // MFCLOCK_PROPERTIES
static i64 sess_time(Sess *s) { pthread_mutex_lock(&s->mu); const i64 t = s->p ? mfp_pos(s->p) : 0; pthread_mutex_unlock(&s->mu); return t; }
F(k_chars) { if (!P(u32, 1)) return E_POINTER; *P(u32, 1) = 2; return S_OK; }
F(k_corr) { if (!P(i64, 2) || !P(i64, 3)) return E_POINTER; *P(i64, 2) = sess_time(SS); *P(i64, 3) = (i64)(snd_now() / 100); return S_OK; }
F(k_key) { if (!P(u32, 1)) return E_POINTER; *P(u32, 1) = 0; return S_OK; }
F(k_state) { if (!P(u32, 2)) return E_POINTER; *P(u32, 2) = (u32)SS->state; return S_OK; }
F(k_props) { return clock_props(P(u8, 1)); }
F(k_time) { if (!P(i64, 1)) return E_POINTER; if (!SS->state) return MF_E(0x9c41); *P(i64, 1) = sess_time(SS); return S_OK; }
static const ApiFn v_sclock[] = { ZCOM, f_k_chars, f_k_corr, f_k_key, f_k_state, f_k_props, f_notimpl, f_notimpl, f_k_time, f_notimpl, f_notimpl, f_notimpl, f_notimpl, f_notimpl }; // đồng hồ của phiên: chương trình chỉ đọc
F(MFCreateMediaSession) {
    static const struct { const char *n; const ApiFn *f; int k; } t[SF_COUNT] = { { "IMFMediaSession", v_session, COUNT(v_session) }, { "IMFGetService", v_service, COUNT(v_service) }, { "IMFVideoDisplayControl", v_display, COUNT(v_display) }, { "IMFSimpleAudioVolume", v_volume, COUNT(v_volume) }, { "IMFRateControl", v_rate, COUNT(v_rate) }, { "IMFPresentationClock.s", v_sclock, COUNT(v_sclock) } };
    if (!P(void *, 1)) return E_POINTER;
    Sess *s = calloc(1, sizeof *s); *P(void *, 1) = s; if (!s) return E_OUTOFMEMORY;
    if (!(s->queue = mf_queue())) { free(s); *P(void *, 1) = NULL; return E_OUTOFMEMORY; }
    for (int i = 0; i < SF_COUNT; i++) { s->f[i].vt = com_vtable(t[i].n, t[i].f, t[i].k); s->f[i].s = s; }
    atomic_init(&s->ref, 1); pthread_mutex_init(&s->mu, NULL); s->vol = s->rate = 1; s->aspect = 1; return S_OK;
}

// ======== đồng hồ trình chiếu rời và nguồn giờ hệ thống ========

typedef struct { Obj1 o; u64 vt2; pthread_mutex_t mu; u32 state; i64 at; u64 since; float rate; } SysTime; // at: mốc phim lúc since
static SysTime *st2(void *p) { return (SysTime *)((u8 *)p - offsetof(SysTime, vt2)); }
static i64 systime(SysTime *t) { return t->state == 1 ? t->at + (i64)((double)(snd_now() - t->since) / 100 * t->rate) : t->at; }
static u32 st_query(SysTime *t, const Guid *g, u64 *o) { if (!o) return E_POINTER; *o = 0; if (guid_eq(g, &IID_IUnknown) || guid_eq(g, &IID_Clock) || guid_eq(g, &IID_TimeSource)) *o = (u64)t; else if (guid_eq(g, &IID_StateSink)) *o = (u64)&t->vt2; else return E_NOINTERFACE; atomic_fetch_add(&t->o.ref, 1); return S_OK; }
static u32 st_put(SysTime *t) { u32 n; if (drop(&t->o, &n)) free(t); return n; }
F(st_qi) { return st_query(P(SysTime, 0), P(Guid, 1), P(u64, 2)); }
F(st_release) { return st_put(P(SysTime, 0)); }
F(st_chars) { if (!P(u32, 1)) return E_POINTER; *P(u32, 1) = 2 | 8; return S_OK; }
F(st_corr) { SysTime *t = P(SysTime, 0); if (!P(i64, 2) || !P(i64, 3)) return E_POINTER; pthread_mutex_lock(&t->mu); *P(i64, 2) = systime(t); *P(i64, 3) = (i64)(snd_now() / 100); pthread_mutex_unlock(&t->mu); return S_OK; }
F(st_state) { if (!P(u32, 2)) return E_POINTER; *P(u32, 2) = P(SysTime, 0)->state; return S_OK; }
F(st_under) { if (P(void *, 1)) *P(void *, 1) = NULL; return MF_E(0x36D7); }
static const ApiFn v_systime[] = { f_st_qi, f_o_addref, f_st_release, f_st_chars, f_st_corr, f_k_key, f_st_state, f_k_props, f_st_under };
F(s2_qi) { return st_query(st2(P(void, 0)), P(Guid, 1), P(u64, 2)); }
F(s2_addref) { return atomic_fetch_add(&st2(P(void, 0))->o.ref, 1) + 1; }
F(s2_release) { return st_put(st2(P(void, 0))); }
#define SYST(n, body) F(n) { SysTime *t = st2(P(void, 0)); pthread_mutex_lock(&t->mu); const i64 now = systime(t); body; t->since = snd_now(); pthread_mutex_unlock(&t->mu); return S_OK; }
SYST(s2_start, t->at = (i64)arg(c, 2) == INT64_MAX ? now : (i64)arg(c, 2); t->state = 1)
SYST(s2_stop, t->at = 0; t->state = 2; (void)now)
SYST(s2_pause, t->at = now; t->state = 3)
SYST(s2_restart, t->at = now; t->state = 1)
SYST(s2_rate, t->at = now; t->rate = argf(c, 2))
static const ApiFn v_statesink[] = { f_s2_qi, f_s2_addref, f_s2_release, f_s2_start, f_s2_stop, f_s2_pause, f_s2_restart, f_s2_rate };
F(MFCreateSystemTimeSource) { if (!P(void *, 0)) return E_POINTER; SysTime *t = calloc(1, sizeof *t); *P(void *, 0) = t; if (!t) return E_OUTOFMEMORY; t->o.vt = com_vtable("IMFPresentationTimeSource", v_systime, COUNT(v_systime)); t->vt2 = com_vtable("IMFClockStateSink", v_statesink, COUNT(v_statesink)); atomic_init(&t->o.ref, 1); pthread_mutex_init(&t->mu, NULL); t->rate = 1; t->state = 2; return S_OK; }
typedef struct { Obj1 o; void *src, *sink[17]; u32 n, state; bool down; } PClock; // sink[0] là của nguồn giờ
#define PK P(PClock, 0)
#define E_NOSOURCE MF_E(0x9c41)
F(pc_qi) { return qi1(c, &IID_Clock, &IID_PresClock, NULL); }
F(pc_release) { PClock *k = PK; u32 n; if (drop(&k->o, &n)) { for (int i = 0; i < 17; i++) o_release(k->sink[i]); o_release(k->src); free(k); } return n; }
F(pc_chars) { PClock *k = PK; if (!k->src) return E_NOSOURCE; const u64 a = arg(c, 1); return com_call(k->src, 3, 1, &a); }
F(pc_corr) { PClock *k = PK; if (!k->src) return E_NOSOURCE; const u64 a[3] = { arg(c, 1), arg(c, 2), arg(c, 3) }; return com_call(k->src, 4, 3, a); }
F(pc_state) { if (!P(u32, 2)) return E_POINTER; *P(u32, 2) = PK->state; return S_OK; }
F(pc_props) { PClock *k = PK; if (!k->src) return E_NOSOURCE; const u64 a = arg(c, 1); return com_call(k->src, 7, 1, &a); }
F(pc_setsrc) { PClock *k = PK; void *t = P(void, 1), *s = NULL; if (!t) return E_POINTER; if (o_query(t, &IID_StateSink, &s)) s = NULL; o_addref(t); o_release(k->src); o_release(k->sink[0]); k->src = t; k->sink[0] = s; k->state = 2; return S_OK; }
F(pc_getsrc) { PClock *k = PK; if (!P(void *, 1)) return E_POINTER; *P(void *, 1) = k->src; if (!k->src) return E_NOSOURCE; o_addref(k->src); return S_OK; }
F(pc_time) { PClock *k = PK; i64 sys; if (!P(i64, 1)) return E_POINTER; if (!k->src) return E_NOSOURCE; const u64 a[3] = { 0, arg(c, 1), (u64)&sys }; return com_call(k->src, 4, 3, a); }
F(pc_add) { PClock *k = PK; if (!P(void, 1)) return E_POINTER; if (k->n == 16) return E_OUTOFMEMORY; o_addref(P(void, 1)); k->sink[++k->n] = P(void, 1); return S_OK; }
F(pc_remove) { PClock *k = PK; for (u32 i = 1; i <= k->n; i++) if (k->sink[i] == P(void, 1)) { o_release(k->sink[i]); k->sink[i] = k->sink[k->n]; k->sink[k->n--] = NULL; return S_OK; } return E_INVALIDARG; }
static u32 pc_go(PClock *k, u32 state, int slot, int n, i64 v) { if (!k->src) return E_NOSOURCE; if (k->state == state && state != 1) return MF_E(0x9c42); if (state == 3 && k->state != 1) return E_REQUEST; k->state = state; u32 e = S_OK; const u64 a[2] = { snd_now() / 100, (u64)v }; for (u32 i = 0; i <= k->n; i++) if (k->sink[i]) { const u32 r = com_call(k->sink[i], slot, n, a); if ((i32)r < 0 && !e) e = r; } return e; }
F(pc_start) { return pc_go(PK, 1, 3, 2, (i64)arg(c, 1)); }
F(pc_stop) { return pc_go(PK, 2, 4, 1, 0); }
F(pc_pause) { return pc_go(PK, 3, 5, 1, 0); }
static const ApiFn v_pclock[] = { f_pc_qi, f_o_addref, f_pc_release, f_pc_chars, f_pc_corr, f_k_key, f_pc_state, f_pc_props, f_pc_setsrc, f_pc_getsrc, f_pc_time, f_pc_add, f_pc_remove, f_pc_start, f_pc_stop, f_pc_pause };
F(MFCreatePresentationClock) { if (!P(void *, 0)) return E_POINTER; PClock *k = calloc(1, sizeof *k); *P(void *, 0) = k; if (!k) return E_OUTOFMEMORY; k->o.vt = com_vtable("IMFPresentationClock", v_pclock, COUNT(v_pclock)); atomic_init(&k->o.ref, 1); return S_OK; }

// ---- hỏi dịch vụ, tắt đối tượng ----
F(MFGetService) { // (đối tượng, dịch vụ, iid, **ra)
    void *g = NULL; if (!P(void, 0) || !P(void *, 3)) return E_POINTER; *P(void *, 3) = NULL;
    const u32 e = o_query(P(void, 0), &IID_GetService, &g); if (e || !g) return e ? e : E_NOINTERFACE;
    const u64 a[3] = { arg(c, 1), arg(c, 2), arg(c, 3) }; const u32 r = com_call(g, 3, 3, a); o_release(g); return r;
}
F(MFShutdownObject) { void *s = NULL; if (P(void, 0) && !o_query(P(void, 0), &IID_Shutdown, &s) && s) { com_call(s, 3, 0, NULL); o_release(s); } return S_OK; }

__attribute__((constructor)) static void engine_classes(void) { com_register(&CLSID_EngineFactory, factory_make); }
#define X(dll, n) u64 mfe_##n(Cpu *c) { return f_##n(c); }
MFE_LIST(X) // bảng tên nằm ở nt_them_media2.c
