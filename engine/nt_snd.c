// Tiếng của Windows: WASAPI (mmdevapi), XAudio2 và X3DAudio, DirectSound, winmm waveOut và PlaySound, avrt.
// Tất cả đổ về bộ trộn chung của snd.c. Mã Windows (callback) chỉ chạy trên luồng tạo bằng thread_start_host.
#define _GNU_SOURCE
#include "snd.h"
#include "toi_uu.h"
#include "snd_depth.h"
#include <ctype.h>
#include <errno.h>
#include <math.h>
#include <sched.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

bool thread_start_host(void (*fn)(void *), void *arg); // nt_thread.c
Obj *event_new(bool manual, bool set);
void event_set(Obj *o);
bool gui_post(u64 hwnd, u32 msg, u64 wp, u64 lp);
bool gui_post_thread(u32 tid, u32 msg, u64 wp, u64 lp);

#define UNUSED __attribute__((unused))
#define F(n) static u64 f_##n(Cpu *c UNUSED)
#define LOCK(m) pthread_mutex_lock(&(m))
#define UNLOCK(m) pthread_mutex_unlock(&(m))
#define COUNT(a) (sizeof(a) / sizeof(*(a)))
#define MIN(a, b) ((a) < (b) ? (a) : (b))
#define MAX(a, b) ((a) > (b) ? (a) : (b))
#define RELAXED memory_order_relaxed
enum { S_OK = 0, S_FALSE = 1 };
#define E_NOTIMPL 0x80004001u
#define E_NOINTERFACE 0x80004002u
#define E_POINTER 0x80004003u
#define E_FAIL 0x80004005u
#define E_OUTOFMEMORY 0x8007000Eu
#define E_INVALIDARG 0x80070057u
#define E_NOTFOUND 0x80070490u

static u32 rd32(const void *p) { u32 v; memcpy(&v, p, 4); return v; }
static u64 rd64(const void *p) { u64 v; memcpy(&v, p, 8); return v; }
static void wr32(void *p, u32 v) { memcpy(p, &v, 4); }
static void wr64(void *p, u64 v) { memcpy(p, &v, 8); }
static u64 api_call(const char *dll, const char *name, int n, const u64 *a) { u64 fn = api_address(dll, name); return fn ? guest_call(&self->cpu, fn, n, a) : 0; }
static void *task_alloc(size_t n) { const u64 a = n; return (void *)api_call("ole32", "CoTaskMemAlloc", 1, &a); } // bộ nhớ mà chương trình sẽ CoTaskMemFree
static u16 *task_text(const char *s) { const size_t n = strlen(s) + 1; u16 *w = task_alloc(2 * n); if (w) a2w(s, -1, w, n); return w; }
static void cond_mono(pthread_cond_t *cv) { pthread_condattr_t a; pthread_condattr_init(&a); pthread_condattr_setclock(&a, CLOCK_MONOTONIC); pthread_cond_init(cv, &a); pthread_condattr_destroy(&a); }
static void cond_wait_ms(pthread_cond_t *cv, pthread_mutex_t *m, u32 ms) { const u64 t = snd_now() + ms * 1000000ull; pthread_cond_timedwait(cv, m, &(struct timespec){ (time_t)(t / 1000000000u), (long)(t % 1000000000u) }); }

// ======== đối tượng COM: một struct có nhiều mặt, mỗi mặt là một giao diện ========

#define GUID(n, ...) static const Guid n = { __VA_ARGS__ }
GUID(IID_IUnknown, 0, 0, 0, { 0xc0, 0, 0, 0, 0, 0, 0, 0x46 });
typedef struct Face { u64 vt; struct Com *own; } Face;                                   // địa chỉ của Face là con trỏ giao diện mà chương trình cầm
typedef struct { const char *name; const ApiFn *fn; int n, group; const Guid *iid[4]; } FaceInfo; // QueryInterface chỉ đi lại giữa các mặt cùng group
typedef struct Com { _Atomic u32 ref; const FaceInfo *info; void (*destroy)(struct Com *); Face f[10]; } Com;
#define THIS(T) ((T *)P(Face, 0)->own)

static void com_init(Com *o, const FaceInfo *info, void (*destroy)(Com *)) {
    atomic_init(&o->ref, 1); o->info = info; o->destroy = destroy;
    for (int i = 0; info[i].name; i++) o->f[i] = (Face){ com_vtable(info[i].name, info[i].fn, info[i].n), o };
}
static u32 com_query(Com *o, int group, const Guid *iid, u64 *out) {
    if (!out) return E_POINTER;
    *out = 0;
    for (int i = 0; o->info[i].name; i++) {
        if (o->info[i].group != group) continue;
        bool hit = guid_eq(iid, &IID_IUnknown);
        for (int k = 0; k < 4 && o->info[i].iid[k] && !hit; k++) hit = guid_eq(iid, o->info[i].iid[k]);
        if (!hit) continue;
        atomic_fetch_add(&o->ref, 1);
        *out = (u64)&o->f[i];
        return S_OK;
    }
    return E_NOINTERFACE;
}
static u32 com_put(Com *o) { const u32 n = atomic_fetch_sub(&o->ref, 1) - 1; if (!n) o->destroy(o); return n; }
static u32 com_give(Com *o, const Guid *iid, void **out) { const u32 r = com_query(o, o->info[0].group, iid, (u64 *)out); com_put(o); return r; } // cho hàm tạo: bỏ lượt giữ ban đầu
F(com_qi) { Face *f = P(Face, 0); return com_query(f->own, f->own->info[f - f->own->f].group, P(Guid, 1), P(u64, 2)); }
F(com_addref) { return atomic_fetch_add(&P(Face, 0)->own->ref, 1) + 1; }
F(com_release) { return com_put(P(Face, 0)->own); }
#define UNK f_com_qi, f_com_addref, f_com_release
F(ok) { return S_OK; }
static void plain_free(Com *o) { free(o); }

// ======== WASAPI ========

GUID(CLSID_MMDeviceEnumerator, 0xbcde0395, 0xe52f, 0x467c, { 0x8e, 0x3d, 0xc4, 0x57, 0x92, 0x91, 0x69, 0x2e });
GUID(IID_IMMDeviceEnumerator, 0xa95664d2, 0x9614, 0x4f35, { 0xa7, 0x46, 0xde, 0x8d, 0xb6, 0x36, 0x17, 0xe6 });
GUID(IID_IMMDeviceCollection, 0x0bd7a1be, 0x7a1a, 0x44db, { 0x83, 0x97, 0xcc, 0x53, 0x92, 0x38, 0x7b, 0x5e });
GUID(IID_IMMDevice, 0xd666063f, 0x1587, 0x4e43, { 0x81, 0xf1, 0xb9, 0x48, 0xe8, 0x07, 0x36, 0x3f });
GUID(IID_IMMEndpoint, 0x1be09788, 0x6894, 0x4089, { 0x85, 0x86, 0x9a, 0x2a, 0x6c, 0x26, 0x5a, 0xc5 });
GUID(IID_IPropertyStore, 0x886d8eeb, 0x8cf2, 0x4446, { 0x8d, 0x02, 0xcd, 0xba, 0x1d, 0xbd, 0xcf, 0x99 });
GUID(IID_IAudioClient, 0x1cb9ad4c, 0xdbfa, 0x4c32, { 0xb1, 0x78, 0xc2, 0xf5, 0x68, 0xa7, 0x03, 0xb2 });
GUID(IID_IAudioClient2, 0x726778cd, 0xf60a, 0x4eda, { 0x82, 0xde, 0xe4, 0x76, 0x10, 0xcd, 0x78, 0xaa });
GUID(IID_IAudioClient3, 0x7ed4ee07, 0x8e67, 0x4cd4, { 0x8c, 0x1a, 0x2b, 0x7a, 0x59, 0x87, 0xad, 0x42 });
GUID(IID_IAudioRenderClient, 0xf294acfc, 0x3146, 0x4483, { 0xa7, 0xbf, 0xad, 0xdc, 0xa7, 0xc2, 0x60, 0xe2 });
GUID(IID_IAudioCaptureClient, 0xc8adbd64, 0xe71e, 0x48a0, { 0xa4, 0xde, 0x18, 0x5c, 0x39, 0x5c, 0xd3, 0x17 });
GUID(IID_IAudioClock, 0xcd63314f, 0x3fba, 0x4a1b, { 0x81, 0x2c, 0xef, 0x96, 0x35, 0x87, 0x28, 0xe7 });
GUID(IID_IAudioClock2, 0x6f49ff73, 0x6727, 0x49ac, { 0xa0, 0x08, 0xd9, 0x8c, 0xf5, 0xe7, 0x00, 0x48 });
GUID(IID_IAudioClockAdjustment, 0xf6e4c0a0, 0x46d9, 0x4fb8, { 0xbe, 0x21, 0x57, 0xa3, 0xef, 0x2b, 0x62, 0x6c });
GUID(IID_IAudioStreamVolume, 0x93014887, 0x242d, 0x4068, { 0x8a, 0x15, 0xcf, 0x5e, 0x93, 0xb9, 0x0f, 0xe3 });
GUID(IID_IChannelAudioVolume, 0x1c158861, 0xb533, 0x4b30, { 0xb1, 0xcf, 0xe8, 0x53, 0xe5, 0x1c, 0x59, 0xb8 });
GUID(IID_ISimpleAudioVolume, 0x87ce5498, 0x68d6, 0x44e5, { 0x92, 0x15, 0x6d, 0xa4, 0x7e, 0xf8, 0x83, 0xd8 });
GUID(IID_IAudioSessionControl, 0xf4b1a599, 0x7266, 0x4319, { 0xa8, 0xca, 0xe7, 0x0a, 0xcb, 0x11, 0xe8, 0xcd });
GUID(IID_IAudioSessionControl2, 0xbfb7ff88, 0x7239, 0x4fc9, { 0x8f, 0xa2, 0x07, 0xc9, 0x50, 0xbe, 0x9c, 0x6d });
GUID(IID_IAudioSessionManager, 0xbfa971f1, 0x4d5e, 0x40bb, { 0x93, 0x5e, 0x96, 0x70, 0x39, 0xbf, 0xbe, 0xe4 });
GUID(IID_IAudioSessionManager2, 0x77aa99a0, 0x1bd6, 0x484f, { 0x8b, 0xc7, 0x2c, 0x65, 0x4c, 0x9a, 0x9b, 0x6f });
GUID(IID_IAudioSessionEnumerator, 0xe2f5bb11, 0x0570, 0x40ca, { 0xac, 0xdd, 0x3a, 0xa0, 0x12, 0x77, 0xde, 0xe8 });
GUID(IID_IAudioEndpointVolume, 0x5cdf2c82, 0x841e, 0x4546, { 0x97, 0x22, 0x0c, 0xf7, 0x40, 0x78, 0x22, 0x9a });
GUID(IID_IAudioMeterInformation, 0xc02216f6, 0x8c67, 0x4b5b, { 0x9d, 0x00, 0xd0, 0x08, 0xe7, 0x3e, 0x00, 0x64 });
GUID(IID_IActivateOperation, 0x72a22d78, 0xcde4, 0x431d, { 0xb8, 0xcc, 0x84, 0x3a, 0x71, 0x19, 0x9b, 0x6d });

#define AUDCLNT(n) (0x88890000u | (n))
enum { STREAM_LOOPBACK = 0x20000, STREAM_EVENT = 0x40000, STREAM_CONVERT = (int)0x80000000 };
static const u8 mix_format[40] = { 0xfe, 0xff, 2, 0, 0x80, 0xbb, 0, 0, 0, 0xdc, 5, 0, 8, 0, 32, 0, 22, 0, 32, 0, 3, 0, 0, 0, 3, 0, 0, 0, 0, 0, 0x10, 0, 0x80, 0, 0, 0xaa, 0, 0x38, 0x9b, 0x71 }; // số thực 32 bit, 48 kHz, hai kênh

// ---- phiên tiếng: mọi luồng của một GUID chung âm lượng ----
typedef struct Session { struct Session *next; Guid id, group; float volume, ch[2]; bool mute; char name[128], icon[128]; int running; } Session;
typedef struct Client Client;
static pthread_mutex_t au_mu = PTHREAD_MUTEX_INITIALIZER;
static Session *sessions; static Client *clients;
static float end_volume = 1; static bool end_mute;

struct Client {
    Com com; Client *next, **link;
    bool capture, event_mode, running, inited, pending;
    SndFormat f; u8 wfx[40]; u32 size, period, asked, wfx_n;
    _Atomic(Obj *) event;
    SndVoice *voice;
    u8 *ring, *scratch;
    _Atomic u64 wr, rd;                                // đếm khung, không bao giờ quay về 0 trừ lúc Reset
    u32 tick;                                          // chỉ luồng trộn đụng
    float volume[SND_MAX_CH];
    Session *ses;
    bool loop; u64 loop_at;                            // loopback: chỗ đọc trong tiếng đã trộn
};

static Session *session_get(const Guid *id) { // giữ au_mu
    static const Guid none;
    if (!id) id = &none;
    for (Session *s = sessions; s; s = s->next) if (guid_eq(&s->id, id)) return s;
    Session *s = calloc(1, sizeof *s);
    if (!s) die("hết bộ nhớ");
    s->id = *id; s->volume = s->ch[0] = s->ch[1] = 1; s->next = sessions;
    return sessions = s;
}
static void client_volume(Client *a) { // giữ au_mu
    const Session *s = a->ses; const float g = s->mute ? 0 : s->volume;
    if (a->voice) snd_volume(a->voice, g * s->ch[0] * a->volume[0], g * s->ch[1] * a->volume[a->f.ch > 1]);
}
static void session_apply(Session *s) { for (Client *a = clients; a; a = a->next) if (a->ses == s && a->inited) client_volume(a); }

typedef struct { Com com; Session *s; } SessionFace;
F(ses_state) { *P(u32, 1) = THIS(SessionFace)->s->running > 0; return S_OK; }
static u32 give_text(Cpu *c, const char *s) { u64 *o = P(u64, 1); if (!o) return E_POINTER; *o = (u64)task_text(s); return *o ? S_OK : E_OUTOFMEMORY; }
F(ses_name) { return give_text(c, THIS(SessionFace)->s->name); }
F(ses_set_name) { if (!P(u16, 1)) return E_POINTER; Session *s = THIS(SessionFace)->s; w2a(P(u16, 1), -1, s->name, sizeof s->name); return S_OK; }
F(ses_icon) { return give_text(c, THIS(SessionFace)->s->icon); }
F(ses_set_icon) { if (!P(u16, 1)) return E_POINTER; Session *s = THIS(SessionFace)->s; w2a(P(u16, 1), -1, s->icon, sizeof s->icon); return S_OK; }
F(ses_group) { *P(Guid, 1) = THIS(SessionFace)->s->group; return S_OK; }
F(ses_set_group) { if (!P(Guid, 1)) return E_POINTER; THIS(SessionFace)->s->group = *P(Guid, 1); return S_OK; }
F(ses_id) { return give_text(c, "{0.0.0.00000000}.{vigil-audio}|vigil"); }
F(ses_pid) { *P(u32, 1) = *(u32 *)(c->gs + TEB_PID); return S_OK; }
F(ses_system) { return S_FALSE; }
F(vol_set) { const float v = argf(c, 1); if (!(v >= 0 && v <= 1)) return E_INVALIDARG; LOCK(au_mu); Session *s = THIS(SessionFace)->s; s->volume = v; session_apply(s); UNLOCK(au_mu); return S_OK; }
F(vol_get) { if (!P(float, 1)) return E_POINTER; *P(float, 1) = THIS(SessionFace)->s->volume; return S_OK; }
F(vol_mute) { LOCK(au_mu); Session *s = THIS(SessionFace)->s; s->mute = U32(1) != 0; session_apply(s); UNLOCK(au_mu); return S_OK; }
F(vol_muted) { if (!P(u32, 1)) return E_POINTER; *P(u32, 1) = THIS(SessionFace)->s->mute; return S_OK; }
F(chv_count) { *P(u32, 1) = 2; return S_OK; }
F(chv_set) { const float v = argf(c, 2); if (U32(1) > 1 || !(v >= 0 && v <= 1)) return E_INVALIDARG; LOCK(au_mu); Session *s = THIS(SessionFace)->s; s->ch[U32(1)] = v; session_apply(s); UNLOCK(au_mu); return S_OK; }
F(chv_get) { if (U32(1) > 1) return E_INVALIDARG; *P(float, 2) = THIS(SessionFace)->s->ch[U32(1)]; return S_OK; }
F(chv_set_all) { const float *v = P(float, 2); if (U32(1) != 2 || !v) return E_INVALIDARG; LOCK(au_mu); Session *s = THIS(SessionFace)->s; s->ch[0] = v[0]; s->ch[1] = v[1]; session_apply(s); UNLOCK(au_mu); return S_OK; }
F(chv_get_all) { if (U32(1) != 2 || !P(float, 2)) return E_INVALIDARG; memcpy(P(float, 2), THIS(SessionFace)->s->ch, 8); return S_OK; }
static const ApiFn v_control[] = { UNK, f_ses_state, f_ses_name, f_ses_set_name, f_ses_icon, f_ses_set_icon, f_ses_group, f_ses_set_group, f_ok, f_ok, f_ses_id, f_ses_id, f_ses_pid, f_ses_system, f_ok };
static const ApiFn v_simple[] = { UNK, f_vol_set, f_vol_get, f_vol_mute, f_vol_muted };
static const ApiFn v_chvol[] = { UNK, f_chv_count, f_chv_set, f_chv_get, f_chv_set_all, f_chv_get_all };
static const FaceInfo session_faces[] = {
    { "IAudioSessionControl2", v_control, COUNT(v_control), 0, { &IID_IAudioSessionControl2, &IID_IAudioSessionControl } },
    { "ISimpleAudioVolume", v_simple, COUNT(v_simple), 0, { &IID_ISimpleAudioVolume } },
    { "IChannelAudioVolume", v_chvol, COUNT(v_chvol), 0, { &IID_IChannelAudioVolume } }, { 0 } };
static u32 session_give(Session *s, const Guid *iid, void **out) {
    SessionFace *o = calloc(1, sizeof *o);
    if (!o) return E_OUTOFMEMORY;
    com_init(&o->com, session_faces, plain_free); o->s = s;
    return com_give(&o->com, iid, out);
}

// ---- luồng tiếng ----
static void client_tick(Client *a, u32 n) { // báo chương trình mỗi khi máy đã lấy xong một chu kỳ
    if ((a->tick += n) < a->period) return;
    a->tick %= a->period;
    Obj *e = atomic_load(&a->event);
    if (e) event_set(e);
}
static int client_fill(void *who, float *out, int n, int rate, int ch) {
    Client *a = who; (void)rate;
    u64 rd = atomic_load_explicit(&a->rd, RELAXED);
    const u64 have = atomic_load_explicit(&a->wr, memory_order_acquire) - rd;
    const int take = have < (u64)n ? (int)have : n;
    for (int left = take; left > 0;) {
        const u32 at = (u32)(rd % a->size), k = MIN((u32)left, a->size - at);
        snd_decode(&a->f, a->ring + (size_t)at * a->f.align, out, (int)k);
        out += k * (u32)ch; rd += k; left -= (int)k;
    }
    atomic_store_explicit(&a->rd, rd, memory_order_release);
    client_tick(a, (u32)n);
    return take;
}
static int capture_fill(void *who, float *out, int n, int rate, int ch) { // micro câm: chỉ đếm khung đã trôi qua
    Client *a = who; (void)rate;
    memset(out, 0, (size_t)n * (size_t)ch * sizeof(float));
    const u64 wr = atomic_load_explicit(&a->wr, RELAXED);
    if (wr - atomic_load(&a->rd) + (u64)n <= a->size) {
        for (int left = n; a->loop && left > 0;) { // đổi thẳng sang định dạng của chương trình rồi cất vào vòng đệm
            float t[128]; const int k = MIN(left, 64); snd_loop_read(&a->loop_at, t, k);
            for (int i = 0; i < k; i++) {
                u8 *o = a->ring + (size_t)((wr + (u64)(n - left + i)) % a->size) * a->f.align; memset(o, 0, a->f.align);
                for (int c = 0; c < MIN(a->f.ch, 2); c++) { const float v = a->f.ch == 1 ? 0.5f * (t[2 * i] + t[2 * i + 1]) : t[2 * i + c]; if (a->f.tag == 3 && a->f.bits == 32) memcpy(o + c * 4, &v, 4); else if (a->f.bits == 16) { const i16 q = (i16)lrintf(v * 32767); memcpy(o + c * 2, &q, 2); } else if (a->f.bits == 32) { const i32 q = (i32)lrint(v * 2147483392.0); memcpy(o + c * 4, &q, 4); } else if (a->f.bits == 24) { const i32 q = (i32)lrintf(v * 8388607); memcpy(o + c * 3, &q, 3); } }
            }
            left -= k;
        }
        atomic_store(&a->wr, wr + (u64)n);
    }
    client_tick(a, (u32)n);
    return n;
}
static u32 client_check(const u8 *f, SndFormat *o) { // 0: dùng thẳng được, 1: phải đổi
    if (!snd_format(o, f) || o->tag == 2) return AUDCLNT(8);
    return o->rate == SND_RATE && o->ch == 2 ? S_OK : S_FALSE;
}
static void client_stop(Client *a) { // giữ au_mu
    if (a->running) { a->running = false; a->ses->running--; snd_stop(a->voice); }
}
static void client_free(Com *o) {
    Client *a = (Client *)o;
    LOCK(au_mu);
    if (a->inited) client_stop(a);
    if ((*a->link = a->next)) a->next->link = a->link;
    SndVoice *v = a->voice; a->voice = NULL;
    UNLOCK(au_mu);
    snd_close(v);
    obj_put(atomic_load(&a->event));
    free(a->ring); free(a->scratch); free(a);
}
static u32 client_init(Client *a, u32 flags, u32 frames, u32 period, const u8 *fmt, const Guid *ses) {
    SndFormat f;
    if (!fmt) return E_POINTER;
    if (a->inited) return AUDCLNT(2);
    const u32 r = client_check(fmt, &f);
    if (r > 1 || (r && !(flags & (u32)STREAM_CONVERT))) return AUDCLNT(8);
    if (flags & STREAM_LOOPBACK) { if (a->capture) return AUDCLNT(3); a->capture = true; if (!(a->loop = f.rate == SND_RATE && snd_loop_open())) log_api("WASAPI: thu lại tiếng đang phát chỉ có ở 48 kHz, chương trình nhận im lặng"); a->loop_at = snd_loop_now(); }
    a->wfx_n = (u32)MIN(18 + (u32)(u16)rd32(fmt + 16), 40u); if (fmt[0] == 1 && !fmt[1]) a->wfx_n = 18;
    memcpy(a->wfx, fmt, a->wfx_n);
    if (fmt[0] == 1 && !fmt[1]) memset(a->wfx + 16, 0, 2);
    snd_format(&f, a->wfx);
    a->f = f; a->event_mode = flags & STREAM_EVENT;
    a->period = period ? period : (f.rate + 50) / 100;
    a->size = MAX(frames, a->period * 2 + a->period / 5); // Windows cũng cho dư hơn hai chu kỳ một chút
    a->ring = calloc(a->size, f.align); a->scratch = calloc(a->size, f.align);
    a->voice = a->ring && a->scratch ? snd_open(a->capture ? capture_fill : client_fill, a, (int)f.rate, f.ch) : NULL;
    if (!a->voice) return E_OUTOFMEMORY;
    if (a->capture) snd_volume(a->voice, 0, 0);
    LOCK(au_mu);
    a->ses = session_get(ses); a->inited = true;
    if (!a->capture) client_volume(a);
    UNLOCK(au_mu);
    log_api("WASAPI: mở %s %u Hz %u kênh %u bit, đệm %u khung, chu kỳ %u", a->capture ? "thu" : "phát", f.rate, f.ch, f.bits, a->size, a->period);
    return S_OK;
}
#define CLIENT(name) F(ac_##name) { Client *a = THIS(Client); if (!a->inited) return AUDCLNT(1);
F(ac_Initialize) {
    Client *a = THIS(Client); const u8 *f = P(u8, 5); const u64 dur = arg(c, 3);
    if (U32(1) > 1) return E_INVALIDARG;
    if (U32(1) == 1) return AUDCLNT(0xe); // chế độ độc quyền: máy đang chia loa cho nhiều app, như khi người dùng tắt nó trong Windows
    if (!f) return E_POINTER;
    if (dur > 100000000ull) return AUDCLNT(0x16);
    return client_init(a, U32(2), (u32)((dur * rd32(f + 4) + 9999999) / 10000000), 0, f, P(Guid, 6));
}
CLIENT(GetBufferSize) if (!P(u32, 1)) return E_POINTER; *P(u32, 1) = a->size; return S_OK; }
CLIENT(GetStreamLatency) if (!P(u64, 1)) return E_POINTER; *P(u64, 1) = (u64)snd_latency_frames() * 10000000u / SND_RATE; return S_OK; }
static u32 client_padding(Client *a) { return (u32)(atomic_load(&a->wr) - atomic_load(&a->rd)); }
CLIENT(GetCurrentPadding) if (!P(u32, 1)) return E_POINTER; *P(u32, 1) = client_padding(a); return S_OK; }
static u32 give_mix(u64 *o) { if (!o) return E_POINTER; void *p = task_alloc(sizeof mix_format); if (p) memcpy(p, mix_format, sizeof mix_format); *o = (u64)p; return p ? S_OK : E_OUTOFMEMORY; }
F(ac_IsFormatSupported) {
    SndFormat f; u64 *near = P(u64, 3);
    if (near) *near = 0;
    if (!P(u8, 2) || (!U32(1) && !near)) return E_POINTER;
    if (U32(1)) return U32(1) > 1 ? E_INVALIDARG : AUDCLNT(8);
    if (!client_check(P(u8, 2), &f)) return S_OK;
    const u32 r = give_mix(near);
    return r ? r : S_FALSE;
}
F(ac_GetMixFormat) { return give_mix(P(u64, 1)); }
F(ac_GetDevicePeriod) { if (!P(u64, 1) && !P(u64, 2)) return E_POINTER; if (P(u64, 1)) *P(u64, 1) = 100000; if (P(u64, 2)) *P(u64, 2) = 100000; return S_OK; }
CLIENT(Start)
    u32 r = S_OK;
    LOCK(au_mu);
    if (a->running) r = AUDCLNT(5);
    else if (a->event_mode && !atomic_load(&a->event)) r = AUDCLNT(0x14);
    else { a->running = true; a->ses->running++; snd_start(a->voice); }
    UNLOCK(au_mu);
    return r;
}
CLIENT(Stop) LOCK(au_mu); const bool was = a->running; client_stop(a); UNLOCK(au_mu); return was ? S_OK : S_FALSE; }
CLIENT(Reset)
    if (a->running) return AUDCLNT(5);
    if (a->pending) return AUDCLNT(0xb);
    SndVoice *v = snd_open(a->capture ? capture_fill : client_fill, a, (int)a->f.rate, a->f.ch), *old; // vị trí cũng phải về 0, nên mở nguồn mới
    if (!v) return E_OUTOFMEMORY;
    LOCK(au_mu); old = a->voice; a->voice = v; if (a->capture) snd_volume(v, 0, 0); else client_volume(a); UNLOCK(au_mu);
    snd_close(old);
    atomic_store(&a->rd, 0); atomic_store(&a->wr, 0); a->tick = 0;
    return S_OK;
}
CLIENT(SetEventHandle)
    if (!a->event_mode) return AUDCLNT(0x11);
    Obj *e = handle_get(arg(c, 1), OBJ_EVENT);
    if (!e) return E_INVALIDARG;
    if (atomic_load(&a->event)) { obj_put(e); return 0x800700b7; }
    atomic_store(&a->event, e);
    return S_OK;
}
F(ac_IsOffloadCapable) { if (!P(u32, 2)) return E_INVALIDARG; *P(u32, 2) = 0; return S_OK; }
F(ac_SetClientProperties) { return P(u8, 1) ? S_OK : E_POINTER; }
F(ac_GetBufferSizeLimits) { return AUDCLNT(0x24); } // chỉ dành cho luồng giao cho phần cứng
F(ac_GetSharedModeEnginePeriod) {
    SndFormat f;
    if (!P(u8, 1) || !P(u32, 2) || !P(u32, 3) || !P(u32, 4) || !P(u32, 5)) return E_POINTER;
    if (client_check(P(u8, 1), &f)) return AUDCLNT(8);
    for (int i = 2; i < 6; i++) *P(u32, i) = SND_BLOCK;
    return S_OK;
}
F(ac_GetCurrentSharedModeEnginePeriod) { if (!P(u32, 2)) return E_POINTER; *P(u32, 2) = SND_BLOCK; return give_mix(P(u64, 1)); }
F(ac_InitializeSharedAudioStream) { if (U32(2) != SND_BLOCK) return AUDCLNT(0x20); return client_init(THIS(Client), U32(1), 0, SND_BLOCK, P(u8, 3), P(Guid, 4)); }

F(arc_GetBuffer) {
    Client *a = THIS(Client); const u32 n = U32(1); u64 *o = P(u64, 2);
    if (!o) return E_POINTER;
    *o = 0;
    if (a->pending) return AUDCLNT(7);
    if (n > a->size - client_padding(a)) return AUDCLNT(6);
    if (n) a->pending = true;
    a->asked = n; *o = (u64)a->scratch;
    return S_OK;
}
F(arc_ReleaseBuffer) {
    Client *a = THIS(Client); const u32 n = U32(1), align = a->f.align;
    if (!n) { a->pending = false; return S_OK; }
    if (!a->pending) return AUDCLNT(7);
    if (n > a->asked) return AUDCLNT(9);
    const u64 wr = atomic_load(&a->wr);
    const u32 at = (u32)(wr % a->size), k = MIN(n, a->size - at);
    if (U32(2) & 2) memset(a->scratch, a->f.tag == 1 && a->f.bits == 8 ? 128 : 0, (size_t)n * align); // AUDCLNT_BUFFERFLAGS_SILENT
    memcpy(a->ring + (size_t)at * align, a->scratch, (size_t)k * align);
    memcpy(a->ring, a->scratch + (size_t)k * align, (size_t)(n - k) * align);
    atomic_store_explicit(&a->wr, wr + n, memory_order_release);
    a->pending = false;
    return S_OK;
}
F(acc_GetNextPacketSize) { Client *a = THIS(Client); if (!P(u32, 1)) return E_POINTER; const u32 n = client_padding(a); *P(u32, 1) = n >= a->period ? a->period : 0; return S_OK; }
F(acc_GetBuffer) {
    Client *a = THIS(Client); u64 *o = P(u64, 1);
    if (!o || !P(u32, 2) || !P(u32, 3)) return E_POINTER;
    if (a->pending) return AUDCLNT(7);
    *o = 0; *P(u32, 2) = 0; *P(u32, 3) = 0;
    if (client_padding(a) < a->period) return 0x08890001; // AUDCLNT_S_BUFFER_EMPTY
    memset(a->scratch, a->f.tag == 1 && a->f.bits == 8 ? 128 : 0, (size_t)a->period * a->f.align);
    bool any = false;
    if (a->loop) { const u64 rd = atomic_load(&a->rd); for (u32 i = 0; i < a->period; i++) memcpy(a->scratch + (size_t)i * a->f.align, a->ring + (size_t)((rd + i) % a->size) * a->f.align, a->f.align); for (size_t i = 0; i < (size_t)a->period * a->f.align && !any; i++) any = a->scratch[i] != 0; }
    *o = (u64)a->scratch; *P(u32, 2) = a->asked = a->period; *P(u32, 3) = any ? 0 : 2; a->pending = true;
    if (P(u64, 4)) *P(u64, 4) = atomic_load(&a->rd);
    if (P(u64, 5)) *P(u64, 5) = snd_now() / 100;
    return S_OK;
}
F(acc_ReleaseBuffer) {
    Client *a = THIS(Client); const u32 n = U32(1);
    if (n && !a->pending) return AUDCLNT(7);
    if (n && n != a->asked) return AUDCLNT(9);
    atomic_fetch_add(&a->rd, n); a->pending = false;
    return S_OK;
}
F(clk_GetFrequency) { Client *a = THIS(Client); if (!P(u64, 1)) return E_POINTER; *P(u64, 1) = (u64)a->f.rate * a->f.align; return S_OK; }
static u64 client_pos(Client *a) { return a->capture ? atomic_load(&a->wr) : (u64)snd_pos(a->voice); }
F(clk_GetPosition) { Client *a = THIS(Client); if (!P(u64, 1)) return E_POINTER; *P(u64, 1) = client_pos(a) * a->f.align; if (P(u64, 2)) *P(u64, 2) = snd_now() / 100; return S_OK; }
F(clk_GetCharacteristics) { if (!P(u32, 1)) return E_POINTER; *P(u32, 1) = 1; return S_OK; }
F(clk2_GetDevicePosition) { Client *a = THIS(Client); if (!P(u64, 1)) return E_POINTER; *P(u64, 1) = client_pos(a) * SND_RATE / a->f.rate; if (P(u64, 2)) *P(u64, 2) = snd_now() / 100; return S_OK; }
F(cadj_SetSampleRate) { Client *a = THIS(Client); const float r = argf(c, 1); if (!(r >= 100 && r <= 768000)) return E_INVALIDARG; snd_rate(a->voice, r); return S_OK; }
F(sv_count) { *P(u32, 1) = THIS(Client)->f.ch; return S_OK; }
F(sv_set) { Client *a = THIS(Client); const float v = argf(c, 2); if (U32(1) >= a->f.ch || !(v >= 0 && v <= 1)) return E_INVALIDARG; LOCK(au_mu); a->volume[U32(1)] = v; client_volume(a); UNLOCK(au_mu); return S_OK; }
F(sv_get) { Client *a = THIS(Client); if (U32(1) >= a->f.ch) return E_INVALIDARG; *P(float, 2) = a->volume[U32(1)]; return S_OK; }
F(sv_set_all) { Client *a = THIS(Client); if (U32(1) != a->f.ch || !P(float, 2)) return E_INVALIDARG; LOCK(au_mu); memcpy(a->volume, P(float, 2), 4 * a->f.ch); client_volume(a); UNLOCK(au_mu); return S_OK; }
F(sv_get_all) { Client *a = THIS(Client); if (U32(1) != a->f.ch || !P(float, 2)) return E_INVALIDARG; memcpy(P(float, 2), a->volume, 4 * a->f.ch); return S_OK; }

F(ac_GetService);
static const ApiFn v_client[] = { UNK, f_ac_Initialize, f_ac_GetBufferSize, f_ac_GetStreamLatency, f_ac_GetCurrentPadding, f_ac_IsFormatSupported, f_ac_GetMixFormat, f_ac_GetDevicePeriod, f_ac_Start, f_ac_Stop, f_ac_Reset, f_ac_SetEventHandle, f_ac_GetService,
    f_ac_IsOffloadCapable, f_ac_SetClientProperties, f_ac_GetBufferSizeLimits, f_ac_GetSharedModeEnginePeriod, f_ac_GetCurrentSharedModeEnginePeriod, f_ac_InitializeSharedAudioStream };
static const ApiFn v_render[] = { UNK, f_arc_GetBuffer, f_arc_ReleaseBuffer };
static const ApiFn v_capture[] = { UNK, f_acc_GetBuffer, f_acc_ReleaseBuffer, f_acc_GetNextPacketSize };
static const ApiFn v_clock[] = { UNK, f_clk_GetFrequency, f_clk_GetPosition, f_clk_GetCharacteristics };
static const ApiFn v_clock2[] = { UNK, f_clk2_GetDevicePosition };
static const ApiFn v_adjust[] = { UNK, f_cadj_SetSampleRate };
static const ApiFn v_stream[] = { UNK, f_sv_count, f_sv_set, f_sv_get, f_sv_set_all, f_sv_get_all };
static const FaceInfo client_faces[] = {
    { "IAudioClient3", v_client, COUNT(v_client), 0, { &IID_IAudioClient, &IID_IAudioClient2, &IID_IAudioClient3 } },
    { "IAudioRenderClient", v_render, COUNT(v_render), 1, { &IID_IAudioRenderClient } }, { "IAudioCaptureClient", v_capture, COUNT(v_capture), 2, { &IID_IAudioCaptureClient } },
    { "IAudioClock", v_clock, COUNT(v_clock), 3, { &IID_IAudioClock } }, { "IAudioClock2", v_clock2, COUNT(v_clock2), 3, { &IID_IAudioClock2 } },
    { "IAudioClockAdjustment", v_adjust, COUNT(v_adjust), 4, { &IID_IAudioClockAdjustment } }, { "IAudioStreamVolume", v_stream, COUNT(v_stream), 5, { &IID_IAudioStreamVolume } }, { 0 } };
F(ac_GetService) {
    Client *a = THIS(Client); const Guid *iid = P(Guid, 1); u64 *o = P(u64, 2);
    if (!o || !iid) return E_POINTER;
    *o = 0;
    if (!a->inited) return AUDCLNT(1);
    if (guid_eq(iid, a->capture ? &IID_IAudioRenderClient : &IID_IAudioCaptureClient)) return AUDCLNT(3);
    for (int g = 1; g <= 5; g++) if (!guid_eq(iid, &IID_IUnknown) && !com_query(&a->com, g, iid, o)) return S_OK;
    return session_give(a->ses, iid, (void **)o);
}
static u32 client_new(bool capture, const Guid *iid, void **out) {
    Client *a = calloc(1, sizeof *a);
    if (!a) return E_OUTOFMEMORY;
    com_init(&a->com, client_faces, client_free);
    a->capture = capture;
    for (int i = 0; i < SND_MAX_CH; i++) a->volume[i] = 1;
    LOCK(au_mu); a->link = &clients; if ((a->next = clients)) clients->link = &a->next; clients = a; UNLOCK(au_mu);
    return com_give(&a->com, iid, out);
}

// ---- quản lý phiên, âm lượng chung, đo mức ----
static u32 mgr_session(Cpu *c, const Guid *iid) { void **o = P(void *, 3); if (!o) return E_POINTER; LOCK(au_mu); Session *s = session_get(P(Guid, 1)); UNLOCK(au_mu); return session_give(s, iid, o); }
F(mgr_control) { return mgr_session(c, &IID_IAudioSessionControl); }
F(mgr_simple) { return mgr_session(c, &IID_ISimpleAudioVolume); }
F(senum_count) { int n = 0; LOCK(au_mu); for (Session *s = sessions; s; s = s->next) n++; UNLOCK(au_mu); *P(u32, 1) = (u32)n; return S_OK; }
F(senum_get) { int n = I32(1); LOCK(au_mu); Session *s = n < 0 ? NULL : sessions; while (s && n--) s = s->next; UNLOCK(au_mu); return s ? session_give(s, &IID_IAudioSessionControl, P(void *, 2)) : E_INVALIDARG; }
static const ApiFn v_senum[] = { UNK, f_senum_count, f_senum_get };
static const FaceInfo senum_faces[] = { { "IAudioSessionEnumerator", v_senum, COUNT(v_senum), 0, { &IID_IAudioSessionEnumerator } }, { 0 } };
static u32 simple_new(const FaceInfo *info, const Guid *iid, void **out) { Com *o = calloc(1, sizeof *o); if (!o) return E_OUTOFMEMORY; com_init(o, info, plain_free); return com_give(o, iid, out); }
F(mgr_enum) { return P(void *, 1) ? simple_new(senum_faces, &IID_IAudioSessionEnumerator, P(void *, 1)) : E_POINTER; }
static const ApiFn v_manager[] = { UNK, f_mgr_control, f_mgr_simple, f_mgr_enum, f_ok, f_ok, f_ok, f_ok };
static const FaceInfo manager_faces[] = { { "IAudioSessionManager2", v_manager, COUNT(v_manager), 0, { &IID_IAudioSessionManager2, &IID_IAudioSessionManager } }, { 0 } };

static void end_apply(void) { snd_master(end_mute ? 0 : end_volume); }
static float to_db(float v) { return v > 0 ? MAX(20 * log10f(v), -96.f) : -96; }
static u32 end_set(float v) { if (!(v >= 0 && v <= 1)) return E_INVALIDARG; end_volume = v; end_apply(); return S_OK; }
F(ev_count) { *P(u32, 1) = 2; return S_OK; }
F(ev_set_db) { const float d = argf(c, 1); return d >= -96 && d <= 0 ? end_set(powf(10, d / 20)) : E_INVALIDARG; }
F(ev_set) { return end_set(argf(c, 1)); }
F(ev_get_db) { *P(float, 1) = to_db(end_volume); return S_OK; }
F(ev_get) { *P(float, 1) = end_volume; return S_OK; }
F(ev_chset_db) { const float d = argf(c, 2); return U32(1) > 1 || !(d >= -96 && d <= 0) ? E_INVALIDARG : end_set(powf(10, d / 20)); }
F(ev_chset) { return U32(1) > 1 ? E_INVALIDARG : end_set(argf(c, 2)); }
F(ev_chget_db) { if (U32(1) > 1) return E_INVALIDARG; *P(float, 2) = to_db(end_volume); return S_OK; }
F(ev_chget) { if (U32(1) > 1) return E_INVALIDARG; *P(float, 2) = end_volume; return S_OK; }
F(ev_mute) { const bool on = U32(1) != 0, same = on == end_mute; end_mute = on; end_apply(); return same ? S_FALSE : S_OK; }
F(ev_muted) { *P(u32, 1) = end_mute; return S_OK; }
F(ev_step) { *P(u32, 1) = (u32)lrintf(end_volume * 50); if (P(u32, 2)) *P(u32, 2) = 51; return S_OK; }
F(ev_up) { return end_set(MIN(end_volume + 0.02f, 1.f)); }
F(ev_down) { return end_set(MAX(end_volume - 0.02f, 0.f)); }
F(ev_hw) { *P(u32, 1) = 0; return S_OK; }
F(ev_range) { *P(float, 1) = -96; *P(float, 2) = 0; *P(float, 3) = 0.5f; return S_OK; }
static const ApiFn v_endpoint[] = { UNK, f_ok, f_ok, f_ev_count, f_ev_set_db, f_ev_set, f_ev_get_db, f_ev_get, f_ev_chset_db, f_ev_chset, f_ev_chget_db, f_ev_chget, f_ev_mute, f_ev_muted, f_ev_step, f_ev_up, f_ev_down, f_ev_hw, f_ev_range };
static const FaceInfo endpoint_faces[] = { { "IAudioEndpointVolume", v_endpoint, COUNT(v_endpoint), 0, { &IID_IAudioEndpointVolume } }, { 0 } };
F(mt_peak) { if (!P(float, 1)) return E_POINTER; *P(float, 1) = snd_peak(); return S_OK; }
F(mt_peaks) { float *o = P(float, 2); if (U32(1) != 2 || !o) return E_INVALIDARG; o[0] = o[1] = snd_peak(); return S_OK; }
static const ApiFn v_meter[] = { UNK, f_mt_peak, f_ev_count, f_mt_peaks, f_ev_hw };
static const FaceInfo meter_faces[] = { { "IAudioMeterInformation", v_meter, COUNT(v_meter), 0, { &IID_IAudioMeterInformation } }, { 0 } };

// ---- thiết bị ----
typedef struct { Com com; bool capture; } Device;
typedef struct { Com com; int n; bool capture[2]; } Devices;
static const char *const device_id[2] = { "{0.0.0.00000000}.{5a1f6b3c-7d20-4e55-9c1e-56494749414c}", "{0.0.1.00000000}.{5a1f6b3d-7d20-4e55-9c1e-56494749414c}" };
static const char *const device_name[2] = { "Speakers (Vigil Audio)", "Microphone (Vigil Audio)" };
typedef struct { Guid g; u32 pid; } PropKey;
static const PropKey keys[] = {
    { { 0xa45c254e, 0xdf1c, 0x4efd, { 0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0 } }, 14 }, { { 0xa45c254e, 0xdf1c, 0x4efd, { 0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0 } }, 2 }, // tên đầy đủ, tên loại
    { { 0x026e516e, 0xb814, 0x414b, { 0x83, 0xcd, 0x85, 0x6d, 0x6f, 0xef, 0x48, 0x22 } }, 2 },                                                                                         // tên card
    { { 0xf19f064d, 0x082c, 0x4e27, { 0xbc, 0x73, 0x68, 0x82, 0xa1, 0xbb, 0x8e, 0x4c } }, 0 }, { { 0xe4870e26, 0x3cc5, 0x4cd2, { 0xba, 0x46, 0xca, 0x0a, 0x9a, 0x70, 0xed, 0x04 } }, 3 }, // định dạng
    { { 0x1da5d803, 0xd492, 0x4edd, { 0x8c, 0x23, 0xe0, 0xc0, 0xff, 0xee, 0x7f, 0x0e } }, 0 }, { { 0x1da5d803, 0xd492, 0x4edd, { 0x8c, 0x23, 0xe0, 0xc0, 0xff, 0xee, 0x7f, 0x0e } }, 3 }, // kiểu thiết bị, mặt nạ loa
    { { 0x1da5d803, 0xd492, 0x4edd, { 0x8c, 0x23, 0xe0, 0xc0, 0xff, 0xee, 0x7f, 0x0e } }, 4 } };                                                                                      // GUID cho DirectSound
F(ps_count) { if (!P(u32, 1)) return E_POINTER; *P(u32, 1) = COUNT(keys); return S_OK; }
F(ps_at) { if (U32(1) >= COUNT(keys)) return E_INVALIDARG; *P(PropKey, 2) = keys[U32(1)]; return S_OK; }
F(ps_value) {
    const Device *d = THIS(Device); const PropKey *k = P(PropKey, 1); u8 *v = P(u8, 2);
    if (!k || !v) return E_POINTER;
    memset(v, 0, 24);
    int i = 0;
    while (i < (int)COUNT(keys) && (keys[i].pid != k->pid || !guid_eq(&keys[i].g, &k->g))) i++;
    const char *text = i == 0 ? device_name[d->capture] : i == 1 ? (d->capture ? "Microphone" : "Speakers") : i == 2 ? "Vigil Audio" : i == 7 ? device_id[d->capture] + 17 : NULL;
    if (text) { v[0] = 31; wr64(v + 8, (u64)task_text(text)); }                                                                        // VT_LPWSTR
    else if (i == 3 || i == 4) { u64 p; const u32 r = give_mix(&p); if (r) return r; v[0] = 65; wr32(v + 8, sizeof mix_format); wr64(v + 16, p); } // VT_BLOB
    else if (i == 5) { v[0] = 19; wr32(v + 8, d->capture ? 4 : 1); }                                                                    // VT_UI4
    else if (i == 6) { v[0] = 19; wr32(v + 8, 3); }
    return S_OK;
}
F(ps_set) { return 0x80030005; } // STG_E_ACCESSDENIED
static const ApiFn v_props[] = { UNK, f_ps_count, f_ps_at, f_ps_value, f_ps_set, f_ok };
static const FaceInfo props_faces[] = { { "IPropertyStore", v_props, COUNT(v_props), 0, { &IID_IPropertyStore } }, { 0 } };

static u32 device_activate(bool capture, const Guid *iid, void **o) {
    if (!iid || !o) return E_POINTER;
    *o = NULL;
    if (guid_eq(iid, &IID_IAudioClient) || guid_eq(iid, &IID_IAudioClient2) || guid_eq(iid, &IID_IAudioClient3)) return client_new(capture, iid, o);
    if (guid_eq(iid, &IID_IAudioSessionManager) || guid_eq(iid, &IID_IAudioSessionManager2)) return simple_new(manager_faces, iid, o);
    if (guid_eq(iid, &IID_IAudioEndpointVolume)) return simple_new(endpoint_faces, iid, o);
    if (guid_eq(iid, &IID_IAudioMeterInformation)) return simple_new(meter_faces, iid, o);
    log_api("IMMDevice::Activate: chưa có giao diện %08x-%04x-%04x", iid->a, iid->b, iid->c); // gồm ISpatialAudioClient, IDeviceTopology
    return E_NOINTERFACE;
}
F(dev_activate) { return device_activate(THIS(Device)->capture, P(Guid, 1), P(void *, 4)); }
F(dev_props) {
    if (!P(void *, 2)) return E_POINTER;
    Device *o = calloc(1, sizeof *o);
    if (!o) return E_OUTOFMEMORY;
    com_init(&o->com, props_faces, plain_free); o->capture = THIS(Device)->capture;
    return com_give(&o->com, &IID_IPropertyStore, P(void *, 2));
}
F(dev_id) { return give_text(c, device_id[THIS(Device)->capture]); }
F(dev_state) { if (!P(u32, 1)) return E_POINTER; *P(u32, 1) = 1; return S_OK; }
F(ep_flow) { if (!P(u32, 1)) return E_POINTER; *P(u32, 1) = THIS(Device)->capture; return S_OK; }
static const ApiFn v_device[] = { UNK, f_dev_activate, f_dev_props, f_dev_id, f_dev_state };
static const ApiFn v_flow[] = { UNK, f_ep_flow };
static const FaceInfo device_faces[] = { { "IMMDevice", v_device, COUNT(v_device), 0, { &IID_IMMDevice } }, { "IMMEndpoint", v_flow, COUNT(v_flow), 0, { &IID_IMMEndpoint } }, { 0 } };
static u32 device_new(bool capture, void **out) {
    if (!out) return E_POINTER;
    Device *o = calloc(1, sizeof *o);
    if (!o) return E_OUTOFMEMORY;
    com_init(&o->com, device_faces, plain_free); o->capture = capture;
    return com_give(&o->com, &IID_IMMDevice, out);
}
F(col_count) { if (!P(u32, 1)) return E_POINTER; *P(u32, 1) = (u32)THIS(Devices)->n; return S_OK; }
F(col_item) { Devices *d = THIS(Devices); if (U32(1) >= (u32)d->n) return E_INVALIDARG; return device_new(d->capture[U32(1)], P(void *, 2)); }
static const ApiFn v_devices[] = { UNK, f_col_count, f_col_item };
static const FaceInfo devices_faces[] = { { "IMMDeviceCollection", v_devices, COUNT(v_devices), 0, { &IID_IMMDeviceCollection } }, { 0 } };
F(en_list) {
    if (!P(void *, 3)) return E_POINTER;
    if (U32(1) > 2 || !(U32(2) & 15)) return E_INVALIDARG;
    Devices *d = calloc(1, sizeof *d);
    if (!d) return E_OUTOFMEMORY;
    com_init(&d->com, devices_faces, plain_free);
    if (U32(2) & 1) { if (U32(1) != 1) d->capture[d->n++] = false; if (U32(1) != 0) d->capture[d->n++] = true; }
    return com_give(&d->com, &IID_IMMDeviceCollection, P(void *, 3));
}
F(en_default) { if (U32(1) > 1 || U32(2) > 2) return E_INVALIDARG; return device_new(U32(1) == 1, P(void *, 3)); }
static int device_of(const u16 *id) { char s[128]; w2a(id, -1, s, sizeof s); for (int i = 0; i < 2; i++) if (strcasestr(s, device_id[i])) return i; return -1; }
F(en_get) { if (!P(u16, 1) || !P(void *, 2)) return E_POINTER; const int i = device_of(P(u16, 1)); if (i < 0) { char s[8]; w2a(P(u16, 1), 6, s, sizeof s); return strncmp(s, "{0.0.", 5) ? E_INVALIDARG : E_NOTFOUND; } return device_new(i, P(void *, 2)); }
typedef struct { Com com; void *note[32]; } Enumer;              // chỉ có một thiết bị ảo, không bao giờ đổi: giữ danh sách IMMNotificationClient cho đúng luật, không có gì để báo
F(en_watch) {
    Enumer *d = THIS(Enumer); void *cb = P(void, 1); int at = -1;
    if (!cb) return E_POINTER;
    LOCK(au_mu); for (int i = 0; i < (int)COUNT(d->note) && at < 0; i++) if (!d->note[i]) d->note[at = i] = cb; UNLOCK(au_mu);
    if (at < 0) return E_OUTOFMEMORY;
    com_call(cb, 1, 0, NULL);
    return S_OK;
}
F(en_unwatch) {
    Enumer *d = THIS(Enumer); void *cb = P(void, 1); bool hit = false;
    if (!cb) return E_POINTER;
    LOCK(au_mu); for (int i = 0; i < (int)COUNT(d->note) && !hit; i++) if (d->note[i] == cb) d->note[i] = NULL, hit = true; UNLOCK(au_mu);
    if (!hit) return E_NOTFOUND;
    com_call(cb, 2, 0, NULL);
    return S_OK;
}
static const ApiFn v_enum[] = { UNK, f_en_list, f_en_default, f_en_get, f_en_watch, f_en_unwatch };
static const FaceInfo enum_faces[] = { { "IMMDeviceEnumerator", v_enum, COUNT(v_enum), 0, { &IID_IMMDeviceEnumerator } }, { 0 } };
static u32 enumerator_create(const Guid *iid, void **out) { Enumer *o = calloc(1, sizeof *o); if (!o) return E_OUTOFMEMORY; com_init(&o->com, enum_faces, plain_free); return com_give(&o->com, iid, out); }

typedef struct { Com com; void *handler; u64 result; u32 hr; Guid iid; bool capture; } Activation;
static void activation_free(Com *o) { Activation *a = (Activation *)o; if (a->result) com_call((void *)a->result, 2, 0, NULL); if (a->handler) com_call(a->handler, 2, 0, NULL); free(a); }
F(act_result) {
    Activation *a = THIS(Activation);
    if (!P(u32, 1) || !P(u64, 2)) return E_POINTER;
    *P(u32, 1) = a->hr; *P(u64, 2) = a->result;
    if (a->result) com_call((void *)a->result, 1, 0, NULL);
    return S_OK;
}
static const ApiFn v_activation[] = { UNK, f_act_result };
static const FaceInfo activation_faces[] = { { "IActivateAudioInterfaceAsyncOperation", v_activation, COUNT(v_activation), 0, { &IID_IActivateOperation } }, { 0 } };
static void activation_run(void *p) {
    Activation *a = p; void *o = NULL;
    a->hr = device_activate(a->capture, &a->iid, &o); a->result = (u64)o;
    const u64 op = (u64)&a->com.f[0];
    com_call(a->handler, 3, 1, &op);
    com_put(&a->com);
}
F(ActivateAudioInterfaceAsync) { // (đường dẫn thiết bị, iid, tham số, handler, *op)
    if (!P(u16, 0) || !P(Guid, 1) || !P(void, 3) || !P(u64, 4)) return E_POINTER;
    char path[160]; w2a(P(u16, 0), -1, path, sizeof path);
    Activation *a = calloc(1, sizeof *a);
    if (!a) return E_OUTOFMEMORY;
    com_init(&a->com, activation_faces, activation_free);
    a->iid = *P(Guid, 1); a->capture = strcasestr(path, "0.0.1.0") || strcasestr(path, "2eef81be-33fa-4800-9670-1cd474972c3f"); // DEVINTERFACE_AUDIO_CAPTURE
    void *h = P(void, 3); u64 *out = P(u64, 4);
    com_call(h, 1, 0, NULL); a->handler = h;
    atomic_fetch_add(&a->com.ref, 1);
    *out = (u64)&a->com.f[0];
    if (thread_start_host(activation_run, a)) return S_OK;
    com_put(&a->com); com_put(&a->com); *out = 0;
    return E_OUTOFMEMORY;
}

// ======== avrt ========
static u64 mm_thread(Cpu *c, bool two) { // tăng ưu tiên trong mức máy cho phép; máy không cho thì luồng vẫn chạy bình thường
    if (!P(void, 0) || !P(u32, two ? 2 : 1)) { set_err(c, 87); return 0; }
    setpriority(PRIO_PROCESS, (id_t)syscall(SYS_gettid), -10);
    *P(u32, two ? 2 : 1) = 1;
    return 0x4d4d0001;
}
F(AvSetMmThreadCharacteristicsA) { return mm_thread(c, false); }
F(AvSetMmThreadCharacteristicsW) { return mm_thread(c, false); }
F(AvSetMmMaxThreadCharacteristicsA) { return mm_thread(c, true); }
F(AvSetMmMaxThreadCharacteristicsW) { return mm_thread(c, true); }
F(AvRevertMmThreadCharacteristics) { if (arg(c, 0) != 0x4d4d0001) { set_err(c, 6); return 0; } setpriority(PRIO_PROCESS, (id_t)syscall(SYS_gettid), 0); return 1; }
F(AvSetMmThreadPriority) { if (arg(c, 0) != 0x4d4d0001) { set_err(c, 6); return 0; } setpriority(PRIO_PROCESS, (id_t)syscall(SYS_gettid), I32(1) >= 2 ? -16 : I32(1) == 1 ? -13 : I32(1) < 0 ? -4 : -10); return 1; }
F(AvQuerySystemResponsiveness) { if (!P(u32, 1)) { set_err(c, 87); return 0; } *P(u32, 1) = 20; return 1; }

// ======== XAudio2 ========
// Mỗi IXAudio2 có một luồng riêng tạo bằng thread_start_host. Cứ 10 ms tiếng nó chạy một lượt: lấy dữ liệu từ các giọng nguồn, gọi callback
// của chương trình, trộn qua submix tới giọng chính, rồi đẩy vào một vòng đệm mà bộ trộn chung đọc. Khoá mu được nhả mỗi khi gọi mã Windows.

GUID(IID_IXAudio2_27, 0x8bcf1f58, 0x9fe7, 0x4583, { 0x8a, 0xc6, 0xe2, 0xad, 0xc4, 0x65, 0xc8, 0xbb });
GUID(IID_IXAudio2_28, 0x60d8dac8, 0x5aa1, 0x4e8e, { 0xb5, 0x97, 0x2f, 0x5e, 0x28, 0x83, 0xd4, 0x84 });
GUID(IID_IXAudio2_29, 0x2b02e3cf, 0x2e0b, 0x4ec3, { 0xbe, 0x45, 0x1b, 0x2a, 0x3f, 0xe7, 0x21, 0x0d });
GUID(CLSID_XAudio27, 0x5a508685, 0xa254, 0x4fba, { 0x9b, 0x82, 0x9a, 0x24, 0xb0, 0x03, 0x06, 0xaf });
GUID(CLSID_XAudio27Debug, 0xdb05ea35, 0x0329, 0x4d4b, { 0xa5, 0x3a, 0x6d, 0xea, 0xd0, 0x3d, 0x38, 0x52 });
GUID(IID_IXAPO, 0xa410b984, 0x9839, 0x4819, { 0xa0, 0xbe, 0x28, 0x56, 0xae, 0x6b, 0x3a, 0xdb });
GUID(IID_IXAPOParameters, 0x26d95c66, 0x80f2, 0x499a, { 0xad, 0x54, 0x5a, 0xe7, 0xf0, 0x1c, 0x6d, 0x98 });
GUID(IID_IXAPO_27, 0xa90bc001, 0xe897, 0xe897, { 0x55, 0xe4, 0x9e, 0x47, 0, 0, 0, 0 });
GUID(IID_IXAPOParameters_27, 0xa90bc001, 0xe897, 0xe897, { 0x55, 0xe4, 0x9e, 0x47, 0, 0, 0, 1 });
#define XAUDIO2(n) (0x88960000u | (n)) // 1: gọi sai
enum { X_SOURCE, X_SUBMIX, X_MASTER };
enum { X_NOPITCH = 2, X_NOSRC = 4, X_USEFILTER = 8, X_SEND_FILTER = 0x80, X_QUEUE = 64, X_EOS = 0x40, X_FRAMES = 2000 };

typedef struct { u32 type; float f, q; } XFilter; // XAUDIO2_FILTER_PARAMETERS
typedef struct XEngine XEngine;
typedef struct XVoice XVoice;
typedef struct { XVoice *to; u32 flags; float *m, *cur; bool fresh; XFilter filter; float st[SND_MAX_CH][2]; } XSend; // m[đích * số kênh nguồn + nguồn]
typedef struct { void *apo, *param; int in, out; bool on, native, inplace; u8 *pending; u32 pending_n; } XFx;
typedef struct XBuf { struct XBuf *next; const u8 *data; u32 flags, bytes, begin, end, loop_begin, loop_end, loops; bool started; u64 ctx; } XBuf;
struct XVoice {
    u64 vt; XEngine *e; XVoice *next;
    int kind, ch, out_ch, frames; u32 rate, flags, stage; // frames: số khung mỗi lượt ở tần số của giọng này
    int pins; bool dead;
    XSend *sends; int nsend;
    XFx *fx; int nfx;
    float vol, chvol[SND_MAX_CH]; XFilter filter; float st[SND_MAX_CH][2];
    // giọng nguồn
    SndFormat fmt; u8 *wfx; void *cb; float ratio, max_ratio;
    bool on; int queued; XBuf *head, *tail, *flushed; u32 at; u64 played;
    float *block; int block_n; const u8 *block_of;     // khối ADPCM vừa giải mã
    // submix và giọng chính
    float *acc;
    SndRs rs; bool has_rs;                             // nguồn: đổi tần số vào. submix: đổi sang tần số của đích
};
typedef struct XOp { struct XOp *next; XVoice *v, *to; int kind; u32 set, a, n; float data[]; } XOp;
enum { OP_START, OP_STOP, OP_EXIT, OP_VOLUME, OP_CHANNELS, OP_MATRIX, OP_RATIO, OP_FILTER, OP_SEND_FILTER, OP_FX_ON, OP_FX_OFF, OP_FX_PARAM };
struct XEngine {
    Com com; int ver;
    pthread_mutex_t mu; pthread_cond_t cv;             // cv: có gì đó đổi, ai chờ thì xem lại
    XVoice *voices, *master;                           // voices: nguồn trước, rồi submix theo stage
    XOp *ops, *ready;
    void *callbacks[8];
    bool running, quit, alive, orphan, in_pass; pthread_t thread;
    _Atomic int want;                                  // số luồng đang chờ khoá: luồng trộn nhường giữa hai giọng
    SndVoice *out; float *ring; u32 ring_n; int ring_ch; _Atomic u64 wr, rd; _Atomic u32 wake;
    bool adaptive;
    SoundDepth depth;
    _Atomic unsigned target, restart;
    unsigned session; // để cuối: Com phải ở byte 0
};
_Static_assert(offsetof(struct XEngine, com) == 0, "Com phải đứng đầu");
static inline bool on_engine(XEngine *e) { return e->alive && pthread_equal(pthread_self(), e->thread); }
static void enter(XEngine *e) { atomic_fetch_add(&e->want, 1); LOCK(e->mu); atomic_fetch_sub(&e->want, 1); }
static void x_call(XEngine *e, void *obj, int slot, int n, const u64 *a) { UNLOCK(e->mu); com_call(obj, slot, n, a); LOCK(e->mu); }
static void futex_sleep(_Atomic u32 *a, u32 v, long ns) { syscall(SYS_futex, a, 128, v, &(struct timespec){ 0, ns }, NULL, 0); }   // FUTEX_WAIT_PRIVATE
static void futex_kick(_Atomic u32 *a) { atomic_fetch_add(a, 1); syscall(SYS_futex, a, 129, 1, NULL, NULL, 0); }                  // FUTEX_WAKE_PRIVATE

// ---- hiệu ứng viết sẵn: đo mức, vọng, dội, chỉnh âm bốn dải, nén đỉnh ----
enum { FX_METER, FX_REVERB, FX_ECHO, FX_EQ, FX_LIMIT, FX_ROOM, LINES = 8 }; // FX_ROOM: FXReverb của XAPOFX, cùng lưới trễ với FX_REVERB
typedef struct { Com com; int kind, in, out; u32 rate; pthread_mutex_t mu; u8 raw[64]; u32 raw_n; float peak[SND_MAX_CH], rms[SND_MAX_CH];
    float *line[LINES + 1]; int len[LINES + 1], at[LINES + 1], tap[2]; float gain[LINES], damp, lp[LINES], room[2], wet, refl, late, feed;
    float eq[4][5], z[4][SND_MAX_CH][2], env, fall, drive; } Effect; // eq: b0 b1 b2 a1 a2 của từng dải
static void fx_free(Com *o) { Effect *x = (Effect *)o; for (int i = 0; i <= LINES; i++) free(x->line[i]); free(x); }
static void fx_tune(Effect *x) { // giữ x->mu. Đọc tham số chương trình đặt thành hệ số
    if (!x->rate) return;
    if (x->kind == FX_ECHO) { // WetDryMix, Feedback, Delay(ms)
        float p[3]; memcpy(p, x->raw, 12);
        x->wet = p[0]; x->feed = p[1]; x->tap[0] = MAX(1, MIN((int)(p[2] * (float)x->rate / 1000), x->len[LINES] - 1));
    } else if (x->kind == FX_EQ) { // FXEQ_PARAMETERS: bốn bộ {tần số giữa, độ khuếch đại, bề rộng tính bằng quãng tám}
        for (int k = 0; k < 4; k++) {
            float p[3]; memcpy(p, x->raw + 12 * k, 12);
            const double f = MIN(MAX(p[0], 20.f), (float)x->rate * 0.45f), g = sqrt(MIN(MAX(p[1], 0.126f), 7.94f)), bw = MIN(MAX(p[2], 0.1f), 2.f), w = 2 * M_PI * f / x->rate, al = sin(w) * sinh(M_LN2 / 2 * bw * w / sin(w)), a0 = 1 + al / g; // bộ lọc đỉnh
            float *e = x->eq[k]; e[0] = (float)((1 + al * g) / a0); e[1] = e[3] = (float)(-2 * cos(w) / a0); e[2] = (float)((1 - al * g) / a0); e[4] = (float)((1 - al / g) / a0);
        }
    } else if (x->kind == FX_LIMIT) { // FXMASTERINGLIMITER_PARAMETERS: nhả (ms), độ to (1000 là giữ nguyên)
        u32 p[2]; memcpy(p, x->raw, 8); x->fall = expf(-1000.f / ((float)MIN(MAX(p[0], 1u), 20u) * 10 * (float)x->rate)); x->drive = (float)MIN(MAX(p[1], 1u), 1800u) / 1000;
    } else if (x->kind == FX_ROOM) { // FXREVERB_PARAMETERS: độ tán, cỡ phòng
        float p[2]; memcpy(p, x->raw, 8); const float d = MIN(MAX(p[0], 0.f), 1.f), size = MIN(MAX(p[1], 0.0001f), 1.f);
        x->wet = 0.35f; x->room[0] = x->room[1] = 1; x->refl = 0.5f - 0.25f * d; x->late = 0.2f + 0.2f * d; x->damp = 0.8f; x->tap[0] = 1 + (int)(0.004f * size * (float)x->rate); x->tap[1] = x->tap[0] + (int)(0.02f * size * (float)x->rate);
        for (int i = 0; i < LINES; i++) x->gain[i] = powf(10, -3 * (float)x->len[i] / ((float)x->rate * (0.2f + 2.8f * size)));
    } else if (x->kind == FX_REVERB) { // XAUDIO2FX_REVERB_PARAMETERS; bản 2.9 có thêm một byte SideDelay
        const int s = x->raw_n == 57; float g[8]; u32 delay;
        memcpy(&x->wet, x->raw, 4); memcpy(&delay, x->raw + 4, 4); memcpy(g, x->raw + 20 + s, 32); // RoomFilterFreq, Main, HF, ReflectionsGain, ReverbGain, DecayTime, Density, RoomSize
        x->wet /= 100; x->room[0] = powf(10, g[1] / 20);
        x->room[1] = 1 - expf(-2 * (float)M_PI * MIN(g[0], (float)x->rate * 0.45f) / (float)x->rate) * (1 - powf(10, g[2] / 20));
        x->refl = powf(10, g[3] / 20) * 0.5f; x->late = x->raw_n >= 56 && rd32(x->raw + 52 + s) ? 0 : powf(10, g[4] / 20) * 0.35f;
        x->tap[0] = MIN(1 + (int)(MIN(delay, 300u) * x->rate / 1000), x->len[LINES] - 1);
        x->tap[1] = MIN(x->tap[0] + (int)(MIN(x->raw[8], 85) * x->rate / 1000), x->len[LINES] - 1);
        const float decay = MAX(g[5], 0.1f);
        for (int i = 0; i < LINES; i++) x->gain[i] = powf(10, -3 * (float)x->len[i] / ((float)x->rate * decay)); // mỗi vòng mất vừa đủ để -60 dB sau decay giây
        const float hi = (float)(x->raw[18 + s] < 8 ? 8 - x->raw[18 + s] : 0) / 8; // HighEQGain dưới 8 là bớt tiếng cao ở phần vọng
        x->damp = 1 - 0.2f - 0.6f * hi;
    }
}
static u32 fx_lock(Effect *x, u32 rate, int in, int out) {
    if (in < 1 || in > SND_MAX_CH || (x->kind != FX_REVERB && in != out) || (x->kind == FX_ROOM && in > 2) || (x->kind == FX_REVERB && (in > 2 || (out != in && out != 6 && out != 2)))) return 0x88970001; // XAPO_E_FORMAT_UNSUPPORTED
    static const float ms[LINES] = { 29.7f, 34.1f, 37.3f, 41.1f, 44.9f, 50.3f, 55.7f, 61.9f };
    LOCK(x->mu);
    x->in = in; x->out = out; x->rate = rate;
    memset(x->z, 0, sizeof x->z); x->env = 0;
    for (int i = 0; i <= LINES && (x->kind == FX_REVERB || x->kind == FX_ECHO || x->kind == FX_ROOM); i++) {
        const int n = i == LINES ? (int)(rate * (x->kind == FX_ECHO ? 2.1f : 0.5f)) * (x->kind == FX_ECHO ? in : 1) : (int)(ms[i] * (float)rate / 1000);
        free(x->line[i]); x->line[i] = calloc((size_t)n + 1, sizeof(float)); x->len[i] = n / (i == LINES && x->kind == FX_ECHO ? in : 1); x->at[i] = 0;
        if (!x->line[i]) { x->rate = 0; UNLOCK(x->mu); return E_OUTOFMEMORY; }
    }
    fx_tune(x);
    UNLOCK(x->mu);
    return S_OK;
}
static void fx_run(Effect *x, const float *in, float *out, int n, bool on) {
    LOCK(x->mu);
    const int ci = x->in, co = x->out;
    if (x->kind == FX_METER) {
        for (int k = 0; k < ci; k++) { float p = 0, s = 0; for (int i = 0; i < n; i++) { const float v = in[i * ci + k]; p = MAX(p, fabsf(v)); s += v * v; } x->peak[k] = p; x->rms[k] = sqrtf(s / (float)n); }
        if (out != in) memcpy(out, in, (size_t)(n * ci) * sizeof(float));
    } else if (x->kind == FX_EQ && on) {
        if (out != in) memcpy(out, in, (size_t)(n * ci) * sizeof(float));
        for (int b = 0; b < 4; b++) {
            const float *e = x->eq[b]; float gain; memcpy(&gain, x->raw + 12 * b + 4, 4); if (gain == 1) continue; // dải giữ nguyên thì không đụng vào mẫu
            for (int k = 0; k < ci; k++) { float *z = x->z[b][k]; for (int i = 0; i < n; i++) { const float v = out[i * ci + k], y = e[0] * v + z[0]; z[0] = e[1] * v - e[3] * y + z[1]; z[1] = e[2] * v - e[4] * y; out[i * ci + k] = y; } if (fabsf(z[0]) < 1e-15f) z[0] = 0; if (fabsf(z[1]) < 1e-15f) z[1] = 0; }
        }
    } else if (x->kind == FX_LIMIT && on) { // đỉnh chung cho mọi kênh, để hình ảnh âm thanh không nghiêng
        for (int i = 0; i < n; i++) { float p = 0; for (int k = 0; k < ci; k++) p = MAX(p, fabsf(in[i * ci + k])); p *= x->drive; x->env = p > x->env ? p : p + (x->env - p) * x->fall; const float g = x->drive * (x->env > 1 ? 1 / x->env : 1); for (int k = 0; k < ci; k++) out[i * ci + k] = in[i * ci + k] * g; }
    } else if (x->kind == FX_EQ || x->kind == FX_LIMIT) { if (out != in) memcpy(out, in, (size_t)(n * ci) * sizeof(float));
    } else if (x->kind == FX_ECHO && on) {
        float *d = x->line[LINES]; const int len = x->len[LINES];
        for (int i = 0; i < n; i++) {
            const int r = (x->at[LINES] - x->tap[0] + len) % len;
            for (int k = 0; k < ci; k++) { const float dry = in[i * ci + k], w = d[r * ci + k]; d[x->at[LINES] * ci + k] = dry + w * x->feed; out[i * ci + k] = dry + (w - dry) * x->wet; }
            x->at[LINES] = (x->at[LINES] + 1) % len;
        }
    } else for (int i = 0; i < n; i++) { // lưới tám đường trễ phản hồi chéo (Hadamard)
        float dry[2] = { in[i * ci], in[i * ci + (ci > 1)] }, wet[2] = { 0, 0 };
        if (on && x->rate) {
            float *d = x->line[LINES], v[LINES]; const int len = x->len[LINES], at = x->at[LINES];
            x->lp[0] += (0.5f * (dry[0] + dry[1]) * x->room[0] - x->lp[0]) * x->room[1];
            d[at] = x->lp[0];
            const float early = d[(at - x->tap[0] + len) % len], feed = d[(at - x->tap[1] + len) % len];
            x->at[LINES] = (at + 1) % len;
            for (int k = 0; k < LINES; k++) v[k] = x->line[k][x->at[k]] * x->gain[k];
            wet[0] = early * x->refl + (v[0] + v[2] - v[4] - v[6]) * x->late; wet[1] = early * x->refl + (v[1] + v[3] - v[5] - v[7]) * x->late;
            for (int h = 1; h < LINES; h *= 2) for (int a = 0; a < LINES; a++) if (!(a & h)) { const float p = v[a], q = v[a + h]; v[a] = p + q; v[a + h] = p - q; }
            for (int k = 0; k < LINES; k++) { float *cell = &x->line[k][x->at[k]]; *cell = feed + v[k] * 0.35355339f * x->damp + (1 - x->damp) * *cell * x->gain[k] * 0.5f; if (fabsf(*cell) < 1e-15f) *cell = 0; x->at[k] = (x->at[k] + 1) % x->len[k]; }
        } else wet[0] = dry[0], wet[1] = dry[1];
        const float w = on ? x->wet : 1;
        if (co == 1) out[i] = dry[0] + (0.5f * (wet[0] + wet[1]) - dry[0]) * w;
        else { float *o = out + i * co; const float l = dry[0] + (wet[0] - dry[0]) * w, r = dry[1] + (wet[1] - dry[1]) * w; if (co == 6) { o[2] = o[3] = 0; o[4] = wet[0] * w; o[5] = wet[1] * w; } o[0] = l; o[1] = r; }
    }
    UNLOCK(x->mu);
}
F(apo_calc) { return U32(1); }
F(apo_init) { return S_OK; }
F(apo_lock) { Effect *x = THIS(Effect); const u8 *i = P(u8, 2), *o = P(u8, 4); if (U32(1) != 1 || U32(3) != 1 || !i || !o) return E_INVALIDARG; const u8 *fi = (const u8 *)rd64(i), *fo = (const u8 *)rd64(o); return fx_lock(x, rd32(fi + 4), fi[2], fo[2]); }
F(apo_process) { const u8 *i = P(u8, 2); u8 *o = P(u8, 4); const u32 n = rd32(i + 12); fx_run(THIS(Effect), (const float *)rd64(i), (float *)rd64(o), (int)n, U32(5)); wr32(o + 8, 2); wr32(o + 12, n); return 0; }
static u32 fx_set(Effect *x, const void *p, u32 n) {
    if (x->kind == FX_METER || !p || (x->kind == FX_REVERB ? n != 52 && n != 56 && n != 57 : n != (x->kind == FX_ECHO ? 12u : x->kind == FX_EQ ? 48u : 8u))) return E_INVALIDARG;
    LOCK(x->mu); memcpy(x->raw, p, n); x->raw_n = n; fx_tune(x); UNLOCK(x->mu);
    return S_OK;
}
F(apo_set) { fx_set(THIS(Effect), P(void, 1), U32(2)); return 0; }
F(apo_get) {
    Effect *x = THIS(Effect); u8 *o = P(u8, 1);
    LOCK(x->mu);
    if (x->kind == FX_METER) { // XAUDIO2FX_VOLUMEMETER_LEVELS: *đỉnh, *RMS, số kênh
        const u32 n = MIN(rd32(o + 16), (u32)x->in); float *p = (float *)rd64(o), *r = (float *)rd64(o + 8);
        if (p) memcpy(p, x->peak, 4 * n);
        if (r) memcpy(r, x->rms, 4 * n);
    } else memcpy(o, x->raw, MIN(U32(2), (u32)sizeof x->raw));
    UNLOCK(x->mu);
    return 0;
}
F(apo_unlock) { return 0; }
F(apo_props) { // XAPO_REGISTRATION_PROPERTIES: CLSID, tên, bản quyền, phiên bản, cờ, số đệm vào ra
    static const char *const names[] = { "VolumeMeter", "Reverb", "FXEcho", "FXEQ", "FXMasteringLimiter", "FXReverb" }; const Effect *x = THIS(Effect); if (!P(void *, 1)) return E_POINTER;
    u8 *p = proc_alloc(16 + 1024 + 32, true); *P(void *, 1) = p; if (!p) return E_OUTOFMEMORY; a2w(names[x->kind], -1, (u16 *)(p + 16), 256);
    const u32 t[7] = { 1, 0, x->kind == FX_REVERB ? 0x1fu & ~1u : 0x1f, 1, 1, 1, 1 }; memcpy(p + 1040, t, 28); return S_OK;
}
F(apo_format) { // (định dạng bên kia, định dạng hỏi, **gần nhất): số thực 32 bit, tối đa 8 kênh
    const u8 *w = P(u8, 2); if (P(u64, 3)) *P(u64, 3) = 0;
    if (!w) return E_POINTER;
    SndFormat f; return snd_format(&f, w) && f.tag == 3 && f.bits == 32 && f.ch <= SND_MAX_CH && f.rate >= 1000 && f.rate <= 200000 ? S_OK : 0x88970001u;
}
static const ApiFn v_apo[] = { UNK, f_apo_props, f_apo_format, f_apo_format, f_apo_init, f_apo_unlock, f_apo_lock, f_apo_unlock, f_apo_process, f_apo_calc, f_apo_calc };
static const ApiFn v_apo_param[] = { UNK, f_apo_set, f_apo_get };
static const FaceInfo fx_faces[] = { { "IXAPO", v_apo, COUNT(v_apo), 0, { &IID_IXAPO, &IID_IXAPO_27 } }, { "IXAPOParameters", v_apo_param, COUNT(v_apo_param), 0, { &IID_IXAPOParameters, &IID_IXAPOParameters_27 } }, { 0 } };
static Effect *fx_native(void *apo) { return apo && *(u64 *)apo == com_vtable(fx_faces[0].name, v_apo, COUNT(v_apo)) ? (Effect *)((Face *)apo)->own : NULL; }
static u32 fx_new(int kind, void **out) {
    if (!out) return E_POINTER;
    Effect *x = calloc(1, sizeof *x);
    if (!x) return E_OUTOFMEMORY;
    com_init(&x->com, fx_faces, fx_free); x->kind = kind; pthread_mutex_init(&x->mu, NULL);
    if (kind == FX_REVERB) { // giá trị mặc định của Windows
        static const u8 b[14] = { 5, 5, 6, 6, 27, 27, 8, 8, 8, 4, 8, 4 }; static const float g[8] = { 5000, 0, 0, 0, 0, 1, 100, 100 }; const float wet = 100; const u32 d = 5;
        memcpy(x->raw, &wet, 4); memcpy(x->raw + 4, &d, 4); memcpy(x->raw + 8, b, 12); memcpy(x->raw + 20, g, 32); x->raw_n = 52;
    } else if (kind == FX_ECHO) { static const float g[3] = { 0.5f, 0.5f, 500 }; memcpy(x->raw, g, 12); x->raw_n = 12; }
    else if (kind == FX_EQ) { static const float g[12] = { 100, 1, 1, 800, 1, 1, 2000, 1, 1, 10000, 1, 1 }; memcpy(x->raw, g, 48); x->raw_n = 48; }
    else if (kind == FX_LIMIT) { static const u32 g[2] = { 6, 1000 }; memcpy(x->raw, g, 8); x->raw_n = 8; }
    else if (kind == FX_ROOM) { static const float g[2] = { 0.9f, 0.6f }; memcpy(x->raw, g, 8); x->raw_n = 8; }
    *out = &x->com.f[0];
    return S_OK;
}
F(CreateAudioReverb) { return fx_new(FX_REVERB, P(void *, 0)); }
F(CreateAudioVolumeMeter) { return fx_new(FX_METER, P(void *, 0)); }
static u64 make_fx(Cpu *c, u32 unknown) { // xapofx. CLSID của XAudio2 2.8 trở lên, rồi của XAPOFX rời đời cũ
    static const struct { Guid id; int kind; } t[] = {
        { { 0xf5e01117, 0xd6c4, 0x485a, { 0xa3, 0xf5, 0x69, 0x51, 0x96, 0xf3, 0xdb, 0xfa } }, FX_EQ }, { { 0xc4137916, 0x2be1, 0x46fd, { 0x85, 0x99, 0x44, 0x15, 0x36, 0xf4, 0x98, 0x56 } }, FX_LIMIT },
        { { 0x7d9aca56, 0xcb68, 0x4807, { 0xb6, 0x32, 0xb1, 0x37, 0x35, 0x2e, 0x85, 0x96 } }, FX_ROOM }, { { 0x5039d740, 0xf736, 0x449a, { 0x84, 0xd3, 0xa5, 0x62, 0x02, 0x55, 0x7b, 0x87 } }, FX_ECHO },
        { { 0xa90bc001, 0xe897, 0xe897, { 0x74, 0x39, 0x43, 0x55, 0, 0, 0, 0 } }, FX_EQ }, { { 0xa90bc001, 0xe897, 0xe897, { 0x74, 0x39, 0x43, 0x55, 0, 0, 0, 1 } }, FX_LIMIT },
        { { 0xa90bc001, 0xe897, 0xe897, { 0x74, 0x39, 0x43, 0x55, 0, 0, 0, 2 } }, FX_ROOM }, { { 0xa90bc001, 0xe897, 0xe897, { 0x74, 0x39, 0x43, 0x55, 0, 0, 0, 3 } }, FX_ECHO } };
    const Guid *g = P(Guid, 0);
    if (!g || !P(void *, 1)) return E_POINTER;
    for (int i = 0; i < (int)COUNT(t); i++) if (guid_eq(g, &t[i].id)) return fx_new(t[i].kind, P(void *, 1));
    log_api("CreateFX: hiệu ứng %08x lạ", g->a);
    *P(void *, 1) = NULL;
    return unknown;
}
F(CreateFX) { return make_fx(c, 0x80040154); }
F(CreateFX8) { return make_fx(c, E_OUTOFMEMORY); } // xaudio2_8, xaudio2_9 trả mã này với CLSID lạ

// ---- trộn ----
static bool filter_flat(const XFilter *f) { return f->type == 0 && f->f >= 1 && f->q >= 1; } // Microsoft: bộ giá trị này nghĩa là không lọc
static void filter_run(const XFilter *f, float st[][2], float *x, int n, int ch) {
    if (filter_flat(f)) return;
    for (int c = 0; c < ch; c++) {
        float lo = st[c][0], band = st[c][1];
        if (f->type >= 4) for (int i = 0; i < n; i++) { float *p = &x[i * ch + c]; lo += f->f * (*p - lo); *p = f->type == 4 ? lo : *p - lo; }
        else for (int i = 0; i < n; i++) {
            float *p = &x[i * ch + c];
            lo += f->f * band;
            const float hi = *p - lo - f->q * band;
            band += f->f * hi;
            *p = f->type == 0 ? lo : f->type == 1 ? band : f->type == 2 ? hi : hi + lo;
        }
        st[c][0] = fabsf(lo) < 1e-15f ? 0 : lo; st[c][1] = fabsf(band) < 1e-15f ? 0 : band;
    }
}
static void default_matrix(int s, int d, float *m) { // m[đích * s + nguồn]
    memset(m, 0, sizeof(float) * (size_t)(s * d));
    if (s == d) for (int i = 0; i < s; i++) m[i * s + i] = 1;
    else if (d == 1) for (int i = 0; i < s; i++) m[i] = 1.f / (float)s;
    else if (s == 1) m[0] = m[1] = 1;
    else if (d == 2) { float k[2][SND_MAX_CH]; snd_downmix(s, k); for (int i = 0; i < s; i++) { m[i] = k[0][i]; m[s + i] = k[1][i]; } }
    else for (int i = 0; i < MIN(s, d); i++) m[i * s + i] = 1;
}
static bool send_init(XSend *p, XVoice *to, u32 flags, int ch) {
    *p = (XSend){ .to = to, .flags = flags, .fresh = true, .filter = { 0, 1, 1 } };
    p->m = malloc(sizeof(float) * (size_t)(ch * to->ch)); p->cur = malloc(sizeof(float) * (size_t)(ch * to->ch));
    if (p->m) default_matrix(ch, to->ch, p->m);
    return p->m && p->cur;
}
static void sends_free(XSend *p, int n) { for (int i = 0; i < n; i++) { free(p[i].m); free(p[i].cur); } free(p); }

static void voice_out(XVoice *v, float *x) { // x: frames của đích, out_ch kênh. Giữ khoá từ đầu tới cuối
    const int s = v->out_ch;
    for (int k = 0; k < v->nsend; k++) {
        XSend *p = &v->sends[k]; const int d = p->to->ch, n = p->to->frames;
        float t[X_FRAMES * SND_MAX_CH], *to = p->to->acc;
        const bool cut = p->flags & X_SEND_FILTER && !filter_flat(&p->filter);
        if (cut) { memset(t, 0, sizeof(float) * (size_t)(n * d)); to = t; }
        for (int o = 0; o < d; o++) for (int i = 0; i < s; i++) {
            const float want = v->vol * v->chvol[i] * p->m[o * s + i], from = p->fresh ? want : p->cur[o * s + i], step = (want - from) / (float)n;
            p->cur[o * s + i] = want;
            if (want == 0 && from == 0) continue;
            float g = from;
            for (int j = 0; j < n; j++) to[j * d + o] += x[j * s + i] * (g += step);
        }
        p->fresh = false;
        if (cut) { filter_run(&p->filter, p->st, t, n, d); for (int j = 0; j < n * d; j++) p->to->acc[j] += t[j]; }
    }
}
// Chạy chuỗi hiệu ứng tại chỗ trong x. Hiệu ứng của chương trình là mã Windows, nên nhả khoá quanh lời gọi
static void fx_chain(XVoice *v, float *x, int n) {
    for (int k = 0; k < v->nfx; k++) {
        XFx *f = &v->fx[k];
        float t[X_FRAMES * SND_MAX_CH], *to = f->inplace ? x : t;
        if (f->pending) {
            u8 *p = f->pending; const u32 size = f->pending_n; f->pending = NULL;
            const u64 a[2] = { (u64)p, size };
            if (f->native) fx_set(fx_native(f->apo), p, size); else if (f->param) x_call(v->e, f->param, 3, 2, a);
            free(p);
        }
        if (f->native) fx_run(fx_native(f->apo), x, to, n, f->on);
        else {
            u8 in[16], out[16];
            wr64(in, (u64)x); wr32(in + 8, 2); wr32(in + 12, (u32)n); wr64(out, (u64)to); wr32(out + 8, 2); wr32(out + 12, (u32)n);
            if (to != x) memset(to, 0, sizeof(float) * (size_t)(n * f->out));
            const u64 a[5] = { 1, (u64)in, 1, (u64)out, f->on };
            x_call(v->e, f->apo, 10, 5, a);
            if (rd32(out + 8) == 1) memset(to, 0, sizeof(float) * (size_t)(n * f->out)); // XAPO_BUFFER_SILENT
        }
        if (to != x) memcpy(x, to, sizeof(float) * (size_t)(n * f->out));
    }
}

static void source_fire(XVoice *v, int slot, u64 ctx) { if (v->cb) x_call(v->e, v->cb, slot, slot == 2 ? 0 : 1, &ctx); }
static bool is_wma(const SndFormat *f);
static void source_read(XVoice *v, const XBuf *b, float *out, u32 n) {
    if (is_wma(&v->fmt)) { memset(out, 0, sizeof(float) * n * (size_t)v->ch); return; }
    if (v->fmt.tag != 2) { snd_decode(&v->fmt, b->data + (size_t)v->at * v->fmt.align, out, (int)n); return; }
    for (u32 at = v->at; n;) {
        const u32 k = at / v->fmt.block, in = at % v->fmt.block; const u8 *p = b->data + (size_t)k * v->fmt.align;
        if (v->block_of != p) { v->block_n = snd_adpcm(&v->fmt, p, MIN((u32)v->fmt.align, b->bytes - k * v->fmt.align), v->block); v->block_of = p; }
        const u32 m = MIN(n, v->fmt.block - in);
        for (u32 i = 0; i < m; i++) for (int c = 0; c < v->ch; c++) *out++ = in + i < (u32)v->block_n ? v->block[(in + i) * (u32)v->ch + (u32)c] : 0;
        n -= m; at += m;
    }
}
static void source_pull(void *who, float *out, int n) { // trên luồng của XAudio2, đang giữ khoá. Sau mỗi callback phải xem lại từ đầu, vì hàng đợi có thể đã đổi
    XVoice *v = who;
    while (n > 0) {
        XBuf *b = v->head;
        if (!b) { memset(out, 0, sizeof(float) * (size_t)(n * v->ch)); return; }
        if (!b->started) { b->started = true; v->at = b->begin; v->block_of = NULL; source_fire(v, 3, b->ctx); continue; }
        const u32 end = b->loops ? b->loop_end : b->end;
        if (v->at < end) {
            const u32 k = MIN((u32)n, end - v->at);
            source_read(v, b, out, k);
            v->at += k; v->played += k; out += k * (u32)v->ch; n -= (int)k;
            if (v->at < end) return;
        }
        if (b->loops) { if (b->loops != 255) b->loops--; v->at = b->loop_begin; source_fire(v, 5, b->ctx); continue; }
        if (!(v->head = b->next)) v->tail = NULL;
        v->queued--;
        if (b->flags & X_EOS) v->played = 0;
        source_fire(v, 4, b->ctx);
        if (b->flags & X_EOS) source_fire(v, 2, 0);
        free(b);
    }
}
static void silence_pull(void *who, float *out, int n) { memset(out, 0, sizeof(float) * (size_t)(n * ((SndRs *)who)->ch)); }
static void drop_flushed(XVoice *v) { while (v->flushed) { XBuf *b = v->flushed; v->flushed = b->next; source_fire(v, 4, b->ctx); free(b); } }
static void source_pass(XVoice *v) {
    float x[X_FRAMES * SND_MAX_CH];
    drop_flushed(v);
    if (!v->on) return;
    const int n = v->nsend ? v->sends[0].to->frames : SND_BLOCK;
    const double step = (double)v->fmt.rate * v->ratio / (n * 100.);
    snd_rs_step(&v->rs, step);
    if (v->cb) { // BytesRequired: còn thiếu bao nhiêu để lượt này không hụt
        i64 need = (i64)ceil(n * step) + 1;
        for (const XBuf *b = v->head; b && need > 0; b = b->next) need -= b->loops ? need : (i64)b->end - (b->started ? v->at : b->begin);
        const u64 a = need <= 0 ? 0 : v->fmt.tag == 2 ? (u64)((need + v->fmt.block - 1) / v->fmt.block) * v->fmt.align : (u64)need * v->fmt.align;
        x_call(v->e, v->cb, 0, 1, &a);
    }
    snd_rs_read(&v->rs, x, n, source_pull, v);
    if (v->flags & X_USEFILTER) filter_run(&v->filter, v->st, x, n, v->ch);
    fx_chain(v, x, n);
    voice_out(v, x);
    if (v->cb) x_call(v->e, v->cb, 1, 0, NULL);
}
static void submix_pass(XVoice *v) {
    float x[X_FRAMES * SND_MAX_CH];
    if (v->flags & X_USEFILTER) filter_run(&v->filter, v->st, v->acc, v->frames, v->ch);
    memcpy(x, v->acc, sizeof(float) * (size_t)(v->frames * v->ch));
    fx_chain(v, x, v->frames);
    if (!v->nsend) return;
    const int n = v->sends[0].to->frames;
    if (n != v->frames) {
        if (v->has_rs && v->rs.ch != v->out_ch) { snd_rs_free(&v->rs); v->has_rs = false; }
        if (!v->has_rs) { if (!snd_rs_init(&v->rs, v->out_ch)) return; v->has_rs = true; v->rs.have += 132; } // đi sau 132 khung im lặng để bộ lọc luôn đủ dữ liệu phía trước
        snd_rs_step(&v->rs, (double)v->frames / n);
        snd_rs_push(&v->rs, x, v->frames);
        snd_rs_read(&v->rs, x, n, silence_pull, &v->rs);
    }
    voice_out(v, x);
}
static void master_pass(XEngine *e, XVoice *v) {
    float x[X_FRAMES * SND_MAX_CH];
    const int n = v->frames;
    if (v->flags & X_USEFILTER) filter_run(&v->filter, v->st, v->acc, n, v->ch);
    memcpy(x, v->acc, sizeof(float) * (size_t)(n * v->ch));
    fx_chain(v, x, n);
    const u64 wr = atomic_load_explicit(&e->wr, RELAXED);
    for (int i = 0; i < n; i++) { float *o = e->ring + (wr + (u64)i) % e->ring_n * (u64)e->ring_ch; for (int c = 0; c < e->ring_ch; c++) o[c] = x[i * v->out_ch + c] * v->vol * v->chvol[c]; }
    atomic_store_explicit(&e->wr, wr + (u64)n, memory_order_release);
}
static int engine_fill(void *who, float *out, int n, int rate, int ch) { // luồng trộn chung
    XEngine *e = who; (void)rate;
    const u64 rd = atomic_load_explicit(&e->rd, RELAXED), have = atomic_load_explicit(&e->wr, memory_order_acquire) - rd;
    const int k = have < (u64)n ? (int)have : n;
    for (int i = 0; i < k; i++) memcpy(out + i * ch, e->ring + (rd + (u64)i) % e->ring_n * (u64)ch, sizeof(float) * (size_t)ch);
    if (e->adaptive) {
        unsigned session = atomic_load_explicit(&e->restart, memory_order_acquire);
        if (session != e->session) {
            e->session = session;
            e->depth = (SoundDepth){ .depth = 2 };
        }
        if (sound_step(&e->depth, (unsigned)k, (unsigned)n, (unsigned)rate))
            opt_count(OPT_SYNC_AUDIO, (u32)(n - k));
        atomic_store_explicit(&e->target, e->depth.depth, RELAXED);
    }
    atomic_store_explicit(&e->rd, rd + (u64)k, memory_order_release);
    futex_kick(&e->wake);
    return k;
}

static void voice_free(XVoice *v);
static void voice_drop(XVoice *v) { for (XVoice **p = &v->e->voices; *p; p = &(*p)->next) if (*p == v) { *p = v->next; break; } voice_free(v); } // giữ khoá
static void unpin(XVoice *v) { if (--v->pins) return; if (v->dead) voice_drop(v); else pthread_cond_broadcast(&v->e->cv); }
static XVoice *pin(XVoice *v) { if (v) v->pins++; return v; }
static XVoice *pin_next(XVoice *v) { XVoice *n = pin(v->next); unpin(v); return n; } // ghim giọng sau rồi mới thả giọng này: unpin có thể nhả khoá
static void op_apply(const XOp *o);
static void engine_pass(XEngine *e) {
    e->in_pass = true;
    for (int i = 0; i < 8; i++) if (e->callbacks[i]) x_call(e, e->callbacks[i], 0, 0, NULL);
    for (XOp *o; (o = e->ready);) { e->ready = o->next; op_apply(o); free(o); }
    for (XVoice *v = e->voices; v; v = v->next) if (v->acc) memset(v->acc, 0, sizeof(float) * (size_t)(v->frames * v->ch));
    for (XVoice *v = pin(e->voices); v; v = pin_next(v)) { // giọng đang ghim thì không ai gỡ được nó khỏi danh sách
        if (v->kind == X_SOURCE) source_pass(v); else if (v->kind == X_SUBMIX) submix_pass(v); else master_pass(e, v);
        if (atomic_load(&e->want)) { UNLOCK(e->mu); sched_yield(); LOCK(e->mu); }
    }
    for (int i = 0; i < 8; i++) if (e->callbacks[i]) x_call(e, e->callbacks[i], 1, 0, NULL);
    e->in_pass = false;
}
static void engine_destroy(XEngine *e);
static void engine_main(void *arg) {
    XEngine *e = arg;
    setpriority(PRIO_PROCESS, (id_t)syscall(SYS_gettid), -14);
    LOCK(e->mu);
    e->thread = pthread_self(); e->alive = true;
    while (!e->quit) {
        const u32 w = atomic_load(&e->wake);
        if (!e->running || !e->master) { // máy đứng: vẫn trả các khối vừa bị xả
            for (XVoice *v = pin(e->voices); v; v = pin_next(v)) if (v->kind == X_SOURCE) drop_flushed(v);
            if (!e->quit && (!e->running || !e->master)) cond_wait_ms(&e->cv, &e->mu, 50);
        } else if (atomic_load(&e->wr) - atomic_load(&e->rd) >= (e->adaptive ? atomic_load_explicit(&e->target, RELAXED) : 2u) * (u32)e->master->frames) { UNLOCK(e->mu); futex_sleep(&e->wake, w, 50000000); LOCK(e->mu); }
        else engine_pass(e);
    }
    e->alive = false;
    const bool orphan = e->orphan;
    pthread_cond_broadcast(&e->cv);
    UNLOCK(e->mu);
    if (orphan) engine_destroy(e);
}

// ---- giọng ----
#define V(i) XVoice *v = P(XVoice, 0); XEngine *e = v->e; (void)e
static void wait_idle(XVoice *v) { while (v->pins && !on_engine(v->e)) pthread_cond_wait(&v->e->cv, &v->e->mu); } // giữ khoá
static void bufs_free(XBuf *b) { while (b) { XBuf *n = b->next; free(b); b = n; } }
static void fxs_free(XFx *f, int n) { // không giữ khoá
    for (int i = 0; i < n; i++) { if (!f[i].native) com_call(f[i].apo, 9, 0, NULL); if (f[i].param) com_call(f[i].param, 2, 0, NULL); com_call(f[i].apo, 2, 0, NULL); free(f[i].pending); }
    free(f);
}
static void voice_free(XVoice *v) { // giữ khoá; đã gỡ khỏi danh sách
    XEngine *e = v->e;
    XFx *fx = v->fx; const int nfx = v->nfx; v->nfx = 0; v->fx = NULL;
    sends_free(v->sends, v->nsend); bufs_free(v->head); bufs_free(v->flushed);
    if (v->has_rs) snd_rs_free(&v->rs);
    free(v->wfx); free(v->block); free(v->acc); free(v);
    if (nfx) { UNLOCK(e->mu); fxs_free(fx, nfx); enter(e); }
}
static void ops_purge(XOp **p, const XVoice *v) { while (*p) { XOp *o = *p; if (o->v == v || o->to == v) { *p = o->next; free(o); } else p = &o->next; } }
static bool voice_fed(const XVoice *v) { for (const XVoice *o = v->e->voices; o; o = o->next) for (int i = 0; i < o->nsend && !o->dead; i++) if (o->sends[i].to == v) return true; return false; } // giữ khoá
static void voice_destroy(XVoice *v) { // giữ khoá
    XEngine *e = v->e;
    if (v->dead) return;
    wait_idle(v);
    v->dead = true; v->on = false; v->cb = NULL; // từ đây không gọi lại chương trình nữa. Còn ghim tức là chính callback của giọng này gọi: để nguyên trong danh sách, unpin sẽ gỡ
    ops_purge(&e->ops, v); ops_purge(&e->ready, v);
    for (XVoice *o = e->voices; o; o = o->next) for (int i = 0; i < o->nsend;) if (o->sends[i].to == v) { free(o->sends[i].m); free(o->sends[i].cur); o->sends[i] = o->sends[--o->nsend]; } else i++;
    if (e->master == v) {
        e->master = NULL;
        SndVoice *out = e->out; e->out = NULL;
        snd_close(out); // engine_fill không cầm khoá mu nên chờ ở đây không kẹt
        free(e->ring); e->ring = NULL;
    }
    if (!v->pins) voice_drop(v);
}
static u32 sends_build(XEngine *e, const XVoice *v, const u8 *list, int ch, XSend **out, int *count) { // XAUDIO2_VOICE_SENDS: số, *mảng { cờ, giọng }, xếp sát
    const u32 n = list ? rd32(list) : 1; const u8 *d = list ? (const u8 *)rd64(list + 4) : NULL;
    if (!list && !e->master) return XAUDIO2(1);
    if (n > 64) return XAUDIO2(1);
    XSend *p = calloc(n ? n : 1, sizeof *p);
    if (!p) return E_OUTOFMEMORY;
    for (u32 i = 0; i < n; i++) {
        XVoice *to = list ? (XVoice *)rd64(d + 12 * i + 4) : e->master;
        const bool bad = !to || to->e != e || to->kind == X_SOURCE || to == v || (i && to->rate != p[0].to->rate);
        if (bad || !send_init(&p[i], to, list ? rd32(d + 12 * i) : 0, ch)) { sends_free(p, (int)i + !bad); return bad ? XAUDIO2(1) : E_OUTOFMEMORY; }
    }
    *out = p; *count = (int)n;
    return S_OK;
}
static u32 fx_build(const u8 *chain, u32 rate, int frames, int ch, XFx **out, int *count, int *out_ch) { // XAUDIO2_EFFECT_CHAIN: số, *mảng { IUnknown *, bật sẵn, số kênh ra }. Không giữ khoá
    const u32 n = chain ? rd32(chain) : 0; const u8 *d = chain ? (const u8 *)rd64(chain + 4) : NULL;
    *out = NULL; *count = 0; *out_ch = ch;
    if (!n) return S_OK;
    if (n > 32) return XAUDIO2(1);
    XFx *f = calloc(n, sizeof *f);
    if (!f) return E_OUTOFMEMORY;
    u32 r = S_OK;
    for (u32 i = 0; i < n; i++, d += 16) {
        void *unk = (void *)rd64(d), *o = NULL; XFx *x = &f[i];
        u64 a[2] = { (u64)&IID_IXAPO, (u64)&o };
        if (!unk) { r = E_POINTER; }
        else if (com_call(unk, 0, 2, a) && (a[0] = (u64)&IID_IXAPO_27, r = com_call(unk, 0, 2, a))) {}
        if (r) { fxs_free(f, (int)i); return r; }
        *x = (XFx){ .apo = o, .in = ch, .out = (int)rd32(d + 12), .on = rd32(d + 8) != 0, .native = fx_native(o) != NULL };
        if (x->out < 1 || x->out > SND_MAX_CH) r = XAUDIO2(1);
        else if (x->native) r = fx_lock(fx_native(o), rate, x->in, x->out), x->inplace = x->in == x->out;
        else {
            u64 props = 0; const u64 q = (u64)&props;
            if (!com_call(o, 3, 1, &q) && props) { x->inplace = x->in == x->out && rd32((u8 *)props + 1048) & 0x30; api_call("ole32", "CoTaskMemFree", 1, &props); }
            u8 fi[40], fo[40], bi[12], bo[12];
            for (int k = 0; k < 2; k++) { u8 *w = k ? fo : fi; const int m = k ? x->out : x->in; memcpy(w, mix_format, 40); w[2] = (u8)m; wr32(w + 4, rate); wr32(w + 8, rate * 4u * (u32)m); w[12] = (u8)(4 * m); wr32(w + 20, m == 1 ? 4 : m == 2 ? 3 : m == 6 ? 0x3f : m == 8 ? 0x63f : (1u << m) - 1); }
            wr64(bi, (u64)fi); wr32(bi + 8, (u32)frames); wr64(bo, (u64)fo); wr32(bo + 8, (u32)frames);
            const u64 l[4] = { 1, (u64)bi, 1, (u64)bo };
            r = com_call(o, 8, 4, l);
            void *param = NULL;
            a[0] = (u64)&IID_IXAPOParameters; a[1] = (u64)&param;
            if (com_call(o, 0, 2, a)) { a[0] = (u64)&IID_IXAPOParameters_27; if (com_call(o, 0, 2, a)) param = NULL; }
            x->param = param;
        }
        if (r) { fxs_free(f, (int)i + 1); return r; }
        ch = x->out;
    }
    *out = f; *count = (int)n; *out_ch = ch;
    return S_OK;
}
static int voice_rate(const XVoice *v) { return v->kind == X_SOURCE ? v->nsend ? (int)v->sends[0].to->rate : SND_RATE : (int)v->rate; }

static void op_apply(const XOp *o) { // giữ khoá
    XVoice *v = o->v;
    switch (o->kind) {
    case OP_START: v->on = true; break;
    case OP_STOP: v->on = false; break;
    case OP_EXIT: if (v->head) v->head->loops = 0; break;
    case OP_VOLUME: v->vol = o->data[0]; break;
    case OP_CHANNELS: memcpy(v->chvol, o->data, o->n); break;
    case OP_RATIO: v->ratio = o->data[0]; break;
    case OP_FILTER: memcpy(&v->filter, o->data, sizeof v->filter); break;
    case OP_MATRIX: case OP_SEND_FILTER:
        for (int i = 0; i < v->nsend; i++) {
            XSend *p = &v->sends[i];
            if (p->to != o->to) continue;
            if (o->kind == OP_SEND_FILTER) memcpy(&p->filter, o->data, sizeof p->filter);
            else if (o->n == sizeof(float) * (size_t)(p->to->ch * v->out_ch)) memcpy(p->m, o->data, o->n);
        }
        break;
    case OP_FX_ON: case OP_FX_OFF: if (o->a < (u32)v->nfx) v->fx[o->a].on = o->kind == OP_FX_ON; break;
    case OP_FX_PARAM:
        if (o->a < (u32)v->nfx) { XFx *f = &v->fx[o->a]; free(f->pending); if ((f->pending = malloc(o->n + 1u))) { memcpy(f->pending, o->data, o->n); f->pending_n = o->n; } }
        break;
    }
}
static u32 op_do(XVoice *v, int kind, u32 set, u32 a, XVoice *to, const void *data, u32 n) {
    XEngine *e = v->e;
    XOp *o = malloc(sizeof *o + n);
    if (!o) return E_OUTOFMEMORY;
    *o = (XOp){ .v = v, .to = to, .kind = kind, .set = set, .a = a, .n = n };
    if (n) memcpy(o->data, data, n);
    enter(e);
    if (set) { XOp **p = &e->ops; while (*p) p = &(*p)->next; *p = o; }
    else { op_apply(o); free(o); }
    UNLOCK(e->mu);
    return S_OK;
}

F(xv_details) {
    V(0); u32 *o = P(u32, 1); int k = 0;
    if (!o) return 0;
    o[k++] = v->flags; if (e->ver > 27) o[k++] = v->flags;
    o[k++] = (u32)v->ch; o[k] = v->rate;
    return 0;
}
F(xv_outputs) {
    V(0); XSend *s; int n;
    if (v->kind == X_MASTER) return XAUDIO2(1);
    enter(e);
    u32 r = sends_build(e, v, P(u8, 1), v->out_ch, &s, &n);
    if (!r) { wait_idle(v); XSend *old = v->sends; const int on = v->nsend; v->sends = s; v->nsend = n; sends_free(old, on); }
    UNLOCK(e->mu);
    return r;
}
F(xv_effects) {
    V(0); XFx *f; int n, ch;
    enter(e); const int rate = voice_rate(v); UNLOCK(e->mu);
    const u32 r = fx_build(P(u8, 1), (u32)rate, (rate + 50) / 100, v->ch, &f, &n, &ch);
    if (r) return r;
    enter(e);
    wait_idle(v);
    XFx *old = v->fx; const int on = v->nfx;
    if (ch != v->out_ch) for (int i = 0; i < v->nsend; i++) { XVoice *to = v->sends[i].to; const u32 flags = v->sends[i].flags; free(v->sends[i].m); free(v->sends[i].cur); send_init(&v->sends[i], to, flags, ch); }
    v->fx = f; v->nfx = n; v->out_ch = ch;
    UNLOCK(e->mu);
    fxs_free(old, on);
    return S_OK;
}
F(xv_fx_on) { V(0); return U32(1) < (u32)v->nfx ? op_do(v, OP_FX_ON, U32(2), U32(1), NULL, NULL, 0) : XAUDIO2(1); }
F(xv_fx_off) { V(0); return U32(1) < (u32)v->nfx ? op_do(v, OP_FX_OFF, U32(2), U32(1), NULL, NULL, 0) : XAUDIO2(1); }
F(xv_fx_state) { V(0); enter(e); if (P(u32, 2)) *P(u32, 2) = U32(1) < (u32)v->nfx && v->fx[U32(1)].on; UNLOCK(e->mu); return 0; }
F(xv_fx_set) {
    V(0);
    if (U32(1) >= (u32)v->nfx || !P(void, 2) || !v->fx[U32(1)].apo) return XAUDIO2(1);
    if (U32(3) > 1u << 20) return E_INVALIDARG;
    return op_do(v, OP_FX_PARAM, U32(4), U32(1), NULL, P(void, 2), U32(3));
}
F(xv_fx_get) {
    V(0);
    enter(e);
    XFx *f = U32(1) < (u32)v->nfx ? &v->fx[U32(1)] : NULL; void *apo = NULL, *param = NULL;
    if (f && f->pending && U32(3) <= f->pending_n) { memcpy(P(void, 2), f->pending, U32(3)); UNLOCK(e->mu); return S_OK; } // vừa đặt mà luồng trộn chưa kịp áp
    if (f) { apo = f->native ? f->apo : NULL; param = f->param; }
    UNLOCK(e->mu);
    const u64 a[2] = { arg(c, 2), U32(3) };
    if (apo) com_call(&((Face *)apo)->own->f[1], 4, 2, a); else if (param) com_call(param, 4, 2, a); else return XAUDIO2(1);
    return S_OK;
}
static bool filter_ok(const XFilter *f) { return f && f->type < 6 && f->f >= 0 && f->f <= 1 && f->q > 0 && f->q <= 1.5f; }
F(xv_filter) { V(0); if (!(v->flags & X_USEFILTER)) return XAUDIO2(1); return filter_ok(P(XFilter, 1)) ? op_do(v, OP_FILTER, U32(2), 0, NULL, P(XFilter, 1), sizeof(XFilter)) : E_INVALIDARG; }
F(xv_get_filter) { V(0); if (P(XFilter, 1)) *P(XFilter, 1) = v->filter; return 0; }
static XSend *send_find(XVoice *v, const XVoice *to) { if (!to && v->nsend == 1) return v->sends; for (int i = 0; i < v->nsend; i++) if (v->sends[i].to == to) return &v->sends[i]; return NULL; } // giữ khoá. Đích NULL: đích duy nhất
F(xv_out_filter) {
    V(0);
    enter(e); XSend *s = send_find(v, P(XVoice, 1)); XVoice *to = s ? s->to : NULL; const u32 fl = s ? s->flags : 0; UNLOCK(e->mu);
    if (!to || !(fl & X_SEND_FILTER)) return XAUDIO2(1);
    return filter_ok(P(XFilter, 2)) ? op_do(v, OP_SEND_FILTER, U32(3), 0, to, P(XFilter, 2), sizeof(XFilter)) : E_INVALIDARG;
}
F(xv_get_out_filter) { V(0); enter(e); const XSend *s = send_find(v, P(XVoice, 1)); if (s && P(XFilter, 2)) *P(XFilter, 2) = s->filter; UNLOCK(e->mu); return 0; }
F(xv_volume) { V(0); const float g = argf(c, 1); if (!(fabsf(g) <= 16777216.f)) return E_INVALIDARG; return op_do(v, OP_VOLUME, U32(2), 0, NULL, &g, 4); }
F(xv_get_volume) { V(0); if (P(float, 1)) *P(float, 1) = v->vol; return 0; }
F(xv_channels) { V(0); if (U32(1) != (u32)v->out_ch || !P(float, 2)) return XAUDIO2(1); return op_do(v, OP_CHANNELS, U32(3), 0, NULL, P(float, 2), 4 * U32(1)); }
F(xv_get_channels) { V(0); if (P(float, 2) && U32(1) <= SND_MAX_CH) memcpy(P(float, 2), v->chvol, 4 * U32(1)); return 0; }
F(xv_matrix) {
    V(0); const u32 s = U32(2), d = U32(3);
    enter(e); XSend *p = send_find(v, P(XVoice, 1)); XVoice *to = p ? p->to : NULL; const bool ok = to && s == (u32)v->out_ch && d == (u32)to->ch; UNLOCK(e->mu);
    return ok && P(float, 4) ? op_do(v, OP_MATRIX, U32(5), 0, to, P(float, 4), 4 * s * d) : XAUDIO2(1);
}
F(xv_get_matrix) { V(0); enter(e); const XSend *p = send_find(v, P(XVoice, 1)); if (p && P(float, 4) && U32(2) == (u32)v->out_ch && U32(3) == (u32)p->to->ch) memcpy(P(float, 4), p->m, 4 * U32(2) * U32(3)); UNLOCK(e->mu); return 0; }
F(xv_destroy) { V(0); enter(e); if (!voice_fed(v)) voice_destroy(v); UNLOCK(e->mu); return 0; } // còn giọng khác đổ vào thì Windows không huỷ

F(xs_start) { V(0); if (U32(1)) return XAUDIO2(1); return op_do(v, OP_START, U32(2), 0, NULL, NULL, 0); }
F(xs_stop) { V(0); if (U32(1) & ~0x20u) return XAUDIO2(1); return op_do(v, OP_STOP, U32(2), 0, NULL, NULL, 0); }
F(xs_submit) { // XAUDIO2_BUFFER xếp sát: cờ, số byte, *dữ liệu, PlayBegin, PlayLength, LoopBegin, LoopLength, LoopCount, *ngữ cảnh
    V(0); const u8 *p = P(u8, 1);
    if (!p || !rd64(p + 8)) return E_INVALIDARG;
    const SndFormat *f = &v->fmt;
    XBuf b = { .flags = rd32(p), .bytes = rd32(p + 4), .data = (const u8 *)rd64(p + 8), .begin = rd32(p + 16), .loop_begin = rd32(p + 24), .loops = rd32(p + 32), .ctx = rd64(p + 36) };
    const u8 *seek = is_wma(f) ? P(u8, 2) : NULL; // XAUDIO2_BUFFER_WMA: *số byte PCM cộng dồn sau mỗi gói, số gói
    if (is_wma(f) && (!seek || !rd64(seek) || !rd32(seek + 8) || b.bytes % f->align || rd32(seek + 8) != b.bytes / f->align)) return XAUDIO2(1);
    const u32 total = seek ? rd32((const u8 *)rd64(seek) + 4 * (size_t)(rd32(seek + 8) - 1)) / (2u * f->ch) : f->tag == 2 ? (b.bytes + f->align - 1) / f->align * f->block : b.bytes / f->align, play = rd32(p + 20), loop = rd32(p + 28);
    b.end = play ? b.begin + play : total; b.loop_end = loop ? b.loop_begin + loop : b.end;
    if (!total || b.begin >= total || b.end > total || b.end <= b.begin || b.loops > 255) return XAUDIO2(1);
    if (b.loops ? b.loop_end <= b.loop_begin || b.loop_end > b.end || b.loop_end <= b.begin : b.loop_begin || loop) return XAUDIO2(1);
    XBuf *n = malloc(sizeof *n);
    if (!n) return E_OUTOFMEMORY;
    *n = b;
    enter(e);
    const bool full = v->queued >= X_QUEUE;
    if (!full) { if (v->tail) v->tail->next = n; else v->head = n; v->tail = n; v->queued++; }
    UNLOCK(e->mu);
    if (full) { free(n); return XAUDIO2(1); }
    return S_OK;
}
F(xs_flush) { // giọng đang chạy thì khối đang phát được phát nốt
    V(0);
    enter(e);
    XBuf *keep = v->on && v->head && v->head->started ? v->head : NULL, *drop = keep ? keep->next : v->head;
    if (keep) { keep->next = NULL; v->tail = keep; } else v->head = v->tail = NULL;
    v->queued = keep != NULL;
    XBuf **t = &v->flushed; while (*t) t = &(*t)->next;
    *t = drop;
    pthread_cond_broadcast(&e->cv);
    UNLOCK(e->mu);
    return S_OK;
}
F(xs_discontinuity) { V(0); enter(e); if (v->tail) v->tail->flags |= X_EOS; UNLOCK(e->mu); return S_OK; }
F(xs_exit) { V(0); return op_do(v, OP_EXIT, U32(1), 0, NULL, NULL, 0); }
F(xs_state) { // XAUDIO2_VOICE_STATE xếp sát: *ngữ cảnh, số khối, số mẫu đã phát
    V(0); u8 *o = P(u8, 1);
    if (!o) return 0;
    enter(e);
    wr64(o, v->head ? v->head->ctx : 0); wr32(o + 8, (u32)v->queued);
    wr64(o + 12, e->ver > 27 && U32(2) & 0x100 ? 0 : v->played); // XAUDIO2_VOICE_NOSAMPLESPLAYED; bản 2.7 không có tham số cờ
    UNLOCK(e->mu);
    return 0;
}
F(xs_ratio) { V(0); float r = argf(c, 1); if (v->flags & X_NOPITCH) return XAUDIO2(1); r = r >= 1 / 1024.f ? MIN(r, v->max_ratio) : 1 / 1024.f; return op_do(v, OP_RATIO, U32(2), 0, NULL, &r, 4); }
F(xs_get_ratio) { V(0); if (P(float, 1)) *P(float, 1) = v->ratio; return 0; }
F(xs_rate) { V(0); if (U32(1) < 1000 || U32(1) > 200000) return E_INVALIDARG; enter(e); const bool busy = v->queued && e->ver > 27; if (!busy) v->fmt.rate = v->rate = U32(1); UNLOCK(e->mu); return busy ? XAUDIO2(1) : S_OK; }
F(xm_mask) { V(0); if (P(u32, 1)) *P(u32, 1) = v->ch == 1 ? 4 : v->ch == 6 ? 0x3f : v->ch == 8 ? 0x63f : (1u << v->ch) - 1; return S_OK; }
#define VOICE_FNS f_xv_details, f_xv_outputs, f_xv_effects, f_xv_fx_on, f_xv_fx_off, f_xv_fx_state, f_xv_fx_set, f_xv_fx_get, f_xv_filter, f_xv_get_filter, f_xv_out_filter, f_xv_get_out_filter, \
    f_xv_volume, f_xv_get_volume, f_xv_channels, f_xv_get_channels, f_xv_matrix, f_xv_get_matrix, f_xv_destroy
static const ApiFn v_source[] = { VOICE_FNS, f_xs_start, f_xs_stop, f_xs_submit, f_xs_flush, f_xs_discontinuity, f_xs_exit, f_xs_state, f_xs_ratio, f_xs_get_ratio, f_xs_rate };
static const ApiFn v_submix[] = { VOICE_FNS };
static const ApiFn v_master[] = { VOICE_FNS, f_xm_mask };

static XVoice *voice_new(XEngine *e, int kind, int ch, u32 rate, u32 flags) {
    XVoice *v = calloc(1, sizeof *v);
    if (!v) return NULL;
    v->vt = kind == X_SOURCE ? com_vtable("IXAudio2SourceVoice", v_source, COUNT(v_source)) : kind == X_SUBMIX ? com_vtable("IXAudio2SubmixVoice", v_submix, COUNT(v_submix)) : com_vtable("IXAudio2MasteringVoice", v_master, COUNT(v_master));
    v->e = e; v->kind = kind; v->ch = v->out_ch = ch; v->rate = rate; v->flags = flags; v->frames = (int)(rate + 50) / 100;
    v->vol = v->ratio = v->max_ratio = 1; v->filter = (XFilter){ 0, 1, 1 };
    for (int i = 0; i < SND_MAX_CH; i++) v->chvol[i] = 1;
    if (kind != X_SOURCE && !(v->acc = calloc((size_t)(v->frames * ch), sizeof(float)))) { free(v); return NULL; }
    return v;
}
static u32 voice_finish(XEngine *e, XVoice *v, const u8 *sends, const u8 *chain, u64 *out) { // nối đầu ra, hiệu ứng, rồi vào danh sách
    u32 r = S_OK;
    if (v->kind != X_MASTER) { enter(e); r = sends_build(e, v, sends, v->ch, &v->sends, &v->nsend); UNLOCK(e->mu); }
    if (!r) {
        const int rate = voice_rate(v); int ch;
        r = fx_build(chain, (u32)rate, (rate + 50) / 100, v->ch, &v->fx, &v->nfx, &ch);
        if (!r && ch != v->out_ch) { v->out_ch = ch; for (int i = 0; i < v->nsend; i++) { XVoice *to = v->sends[i].to; const u32 fl = v->sends[i].flags; free(v->sends[i].m); free(v->sends[i].cur); send_init(&v->sends[i], to, fl, ch); } }
    }
    enter(e);
    if (r) voice_free(v);
    else {
        XVoice **p = &e->voices;
        while (*p && ((*p)->kind < v->kind || ((*p)->kind == v->kind && v->kind == X_SUBMIX && (*p)->stage <= v->stage))) p = &(*p)->next;
        v->next = *p; *p = v;
        *out = (u64)v;
    }
    UNLOCK(e->mu);
    return r;
}
static bool xwma_format(SndFormat *f, const u8 *w) { // WAVE_FORMAT_WMAUDIO2, WMAUDIO3. Chưa có bộ giải mã: chỉ giữ thời lượng để game vẫn chạy, và ghi nhật ký
    *f = (SndFormat){ .tag = (u16)rd32(w), .ch = (u16)(rd32(w) >> 16), .rate = rd32(w + 4), .align = (u16)rd32(w + 12), .bits = 16, .block = 1 };
    return (f->tag == 0x161 || f->tag == 0x162) && f->ch && f->ch <= SND_MAX_CH && f->align;
}
static bool is_wma(const SndFormat *f) { return f->tag == 0x161 || f->tag == 0x162; }
F(xa_source) { // (*giọng, WAVEFORMATEX, cờ, tỉ lệ tối đa, callback, đầu ra, hiệu ứng)
    XEngine *e = THIS(XEngine); u64 *o = P(u64, 1); const u8 *w = P(u8, 2); SndFormat f;
    if (!o) return E_INVALIDARG;
    *o = 0;
    if (e->ver > 27) { enter(e); const bool none = !e->master; UNLOCK(e->mu); if (none) return XAUDIO2(1); } // chưa có giọng chính thì mọi lời gọi đều sai, kể cả khi danh sách đích rỗng
    if (!w) return E_INVALIDARG;
    const bool wma = e->ver != 28 && xwma_format(&f, w); // bản 2.8 không nhận xWMA
    if ((!wma && !snd_format(&f, w)) || f.rate < 1000 || f.rate > 200000) { log_api("XAudio2: chưa phát được định dạng %#x, %u bit", (u32)w[0] | (u32)w[1] << 8, (u32)w[14]); return AUDCLNT(8); } // XMA chỉ có trên Xbox
    if (wma) log_api("XAudio2: chưa giải mã được xWMA %#x, giọng này im lặng nhưng chạy đúng thời lượng", f.tag);
    XVoice *v = voice_new(e, X_SOURCE, f.ch, f.rate, U32(3));
    if (!v) return E_OUTOFMEMORY;
    const size_t n = f.tag == 1 && w[0] == 1 && !w[1] ? 18 : 18 + (size_t)(u16)rd32(w + 16);
    v->has_rs = snd_rs_init(&v->rs, f.ch); v->wfx = calloc(1, n + 4);
    if (f.tag == 2) v->block = calloc((size_t)f.block * f.ch + 4, sizeof(float));
    if (!v->has_rs || !v->wfx || (f.tag == 2 && !v->block)) { enter(e); voice_free(v); UNLOCK(e->mu); return E_OUTOFMEMORY; }
    memcpy(v->wfx, w, n == 18 && w[0] == 1 ? 16 : n);
    if (wma) v->fmt = f; else snd_format(&v->fmt, v->wfx);
    v->max_ratio = argf(c, 4) > 0 ? MIN(argf(c, 4), 1024.f) : 2; v->cb = P(void, 5);
    return voice_finish(e, v, P(u8, 6), P(u8, 7), o);
}
F(xa_submix) { // (*giọng, số kênh, tần số, cờ, thứ tự, đầu ra, hiệu ứng)
    XEngine *e = THIS(XEngine); u64 *o = P(u64, 1);
    if (!o) return E_INVALIDARG;
    *o = 0;
    if (!U32(2) || U32(2) > SND_MAX_CH || U32(3) < 1000 || U32(3) > 200000) return E_INVALIDARG;
    XVoice *v = voice_new(e, X_SUBMIX, (int)U32(2), U32(3), U32(4));
    if (!v) return E_OUTOFMEMORY;
    v->stage = U32(5);
    return voice_finish(e, v, P(u8, 6), P(u8, 7), o);
}
F(xa_master) { // (*giọng, số kênh, tần số, cờ, thiết bị, hiệu ứng[, loại]); 0 là để máy tự chọn
    XEngine *e = THIS(XEngine); u64 *o = P(u64, 1); const u32 ch = U32(2) ? U32(2) : 2, rate = U32(3) ? U32(3) : SND_RATE;
    if (!o) return E_INVALIDARG;
    *o = 0;
    if (ch > SND_MAX_CH || rate < 1000 || rate > 200000 || (e->ver == 27 && U32(5))) return E_INVALIDARG;
    enter(e); const bool have = e->master != NULL; UNLOCK(e->mu);
    if (have) return XAUDIO2(1);
    XVoice *v = voice_new(e, X_MASTER, (int)ch, rate, U32(4));
    if (!v) return E_OUTOFMEMORY;
    const u32 r = voice_finish(e, v, NULL, P(u8, 6), o);
    if (r) return r;
    enter(e);
    e->ring_n = (u32)v->frames * 8; e->ring_ch = v->out_ch; e->ring = calloc((size_t)e->ring_n * (size_t)e->ring_ch, sizeof(float));
    atomic_store(&e->wr, 0); atomic_store(&e->rd, 0);
    if (e->adaptive) {
        atomic_store(&e->target, 2);
        atomic_fetch_add(&e->restart, 1);
    }
    e->out = e->ring ? snd_open(engine_fill, e, v->frames * 100, e->ring_ch) : NULL;
    e->master = v;
    const bool ok = e->out != NULL;
    if (ok && e->running) snd_start(e->out);
    if (!ok) { voice_destroy(v); *o = 0; }
    pthread_cond_broadcast(&e->cv);
    UNLOCK(e->mu);
    return ok ? S_OK : E_OUTOFMEMORY;
}
static u32 engine_run(XEngine *e, bool on) {
    enter(e);
    if (e->adaptive && on && !e->running) {
        atomic_store(&e->target, 2);
        atomic_fetch_add(&e->restart, 1);
    }
    e->running = on;
    if (e->out) { if (on) snd_start(e->out); else snd_stop(e->out); }
    pthread_cond_broadcast(&e->cv);
    while (!on && e->in_pass && !on_engine(e)) cond_wait_ms(&e->cv, &e->mu, 2); // StopEngine hứa không còn callback nào sau khi nó về
    UNLOCK(e->mu);
    return S_OK;
}
F(xa_start) { return engine_run(THIS(XEngine), true); }
F(xa_stop) { engine_run(THIS(XEngine), false); return 0; }
F(xa_commit) { // 0: mọi nhóm. Đang giữa lượt thì dời sang đầu lượt sau, để cả nhóm có hiệu lực cùng một lúc
    XEngine *e = THIS(XEngine); const u32 set = U32(1);
    enter(e);
    XOp **tail = &e->ready; while (*tail) tail = &(*tail)->next;
    for (XOp **p = &e->ops; *p;) { XOp *o = *p; if (set && o->set != set) { p = &o->next; continue; } *p = o->next; o->next = NULL; *tail = o; tail = &o->next; }
    if (!e->in_pass) for (XOp *o; (o = e->ready);) { e->ready = o->next; op_apply(o); free(o); }
    UNLOCK(e->mu);
    return S_OK;
}
F(xa_register) {
    XEngine *e = THIS(XEngine); void *cb = P(void, 1); int at = -1;
    if (!cb) return E_INVALIDARG;
    enter(e); for (int i = 0; i < 8; i++) if (!e->callbacks[i]) { e->callbacks[at = i] = cb; break; } UNLOCK(e->mu);
    return at < 0 ? E_OUTOFMEMORY : S_OK;
}
F(xa_unregister) { XEngine *e = THIS(XEngine); enter(e); for (int i = 0; i < 8; i++) if (e->callbacks[i] == P(void, 1)) e->callbacks[i] = NULL; while (e->in_pass && !on_engine(e)) cond_wait_ms(&e->cv, &e->mu, 2); UNLOCK(e->mu); return 0; }
F(xa_perf) {
    XEngine *e = THIS(XEngine); u8 *o = P(u8, 1);
    if (!o) return 0;
    memset(o, 0, 64);
    enter(e);
    u32 active = 0, total = 0, sub = 0;
    for (XVoice *v = e->voices; v; v = v->next) { if (v->kind == X_SOURCE) { total++; active += v->on; } else sub += v->kind == X_SUBMIX; }
    wr32(o + 28, (u32)(atomic_load(&e->wr) - atomic_load(&e->rd)) + (u32)snd_latency_frames());
    wr32(o + 32, e->out ? (u32)snd_underruns(e->out) : 0); wr32(o + 36, active); wr32(o + 40, total); wr32(o + 44, sub); wr32(o + 48, active); wr32(o + 52, active);
    UNLOCK(e->mu);
    return 0;
}
F(xa_nothing) { return 0; }
F(xa27_count) { if (!P(u32, 1)) return E_POINTER; *P(u32, 1) = 1; return S_OK; }
F(xa27_details) { // XAUDIO2_DEVICE_DETAILS: mã, tên, vai trò, định dạng
    u8 *o = P(u8, 2);
    if (U32(1)) return E_INVALIDARG;
    if (!o) return E_POINTER;
    memset(o, 0, 1068);
    a2w(device_id[0], -1, (u16 *)o, 256); a2w(device_name[0], -1, (u16 *)(o + 512), 256);
    wr32(o + 1024, 0xf); memcpy(o + 1028, mix_format, 40);
    return S_OK;
}
static const ApiFn v_xa27[] = { UNK, f_xa27_count, f_xa27_details, f_ok, f_xa_register, f_xa_unregister, f_xa_source, f_xa_submix, f_xa_master, f_xa_start, f_xa_stop, f_xa_commit, f_xa_perf, f_xa_nothing };
static const ApiFn v_xa28[] = { UNK, f_xa_register, f_xa_unregister, f_xa_source, f_xa_submix, f_xa_master, f_xa_start, f_xa_stop, f_xa_commit, f_xa_perf, f_xa_nothing };
static const FaceInfo xa27_faces[] = { { "IXAudio27", v_xa27, COUNT(v_xa27), 0, { &IID_IXAudio2_27 } }, { 0 } };
static const FaceInfo xa28_faces[] = { { "IXAudio28", v_xa28, COUNT(v_xa28), 0, { &IID_IXAudio2_28 } }, { 0 } };
static const FaceInfo xa29_faces[] = { { "IXAudio2", v_xa28, COUNT(v_xa28), 0, { &IID_IXAudio2_29 } }, { 0 } };
static void engine_destroy(XEngine *e) {
    enter(e);
    while (e->voices) { XVoice *v = e->voices; voice_destroy(v); }
    for (XOp *o; (o = e->ops);) { e->ops = o->next; free(o); }
    UNLOCK(e->mu);
    pthread_mutex_destroy(&e->mu); pthread_cond_destroy(&e->cv);
    free(e);
}
static void engine_release(Com *o) {
    XEngine *e = (XEngine *)o;
    enter(e);
    e->quit = true;
    pthread_cond_broadcast(&e->cv); futex_kick(&e->wake);
    if (on_engine(e)) { e->orphan = true; UNLOCK(e->mu); return; } // Release gọi trong callback: luồng tự dọn khi ra tới ngoài
    while (e->alive) cond_wait_ms(&e->cv, &e->mu, 20);
    UNLOCK(e->mu);
    engine_destroy(e);
}
static u32 engine_new(int ver, u64 *out) {
    XEngine *e = calloc(1, sizeof *e);
    if (!e) return E_OUTOFMEMORY;
    com_init(&e->com, ver == 27 ? xa27_faces : ver == 28 ? xa28_faces : xa29_faces, engine_release);
    pthread_mutex_init(&e->mu, NULL); cond_mono(&e->cv);
    e->adaptive = opt_on(OPT_SYNC_AUDIO);
    e->ver = ver; e->running = true;
    e->alive = true;                                    // trước khi luồng chạy, để Release sớm vẫn chờ nó
    if (!thread_start_host(engine_main, e)) { free(e); return E_OUTOFMEMORY; }
    *out = (u64)&e->com.f[0];
    return S_OK;
}
static u64 xaudio2_create(Cpu *c, int ver) { if (!P(u64, 0)) return E_INVALIDARG; if (U32(1) & ~0x1a001u) return XAUDIO2(1); return engine_new(ver, P(u64, 0)); } // cờ: DEBUG_ENGINE, STOP_ENGINE_WHEN_IDLE, 1024_QUANTUM, NO_VIRTUAL_AUDIO_CLIENT
F(XAudio2Create8) { return xaudio2_create(c, 28); }
F(XAudio2Create9) { return xaudio2_create(c, 29); }
static u32 xaudio27_create(const Guid *iid, void **out) { u64 o; const u32 r = engine_new(27, &o); return r ? r : com_give(((Face *)o)->own, iid, out); }

// ======== X3DAudio ========
// Hệ toạ độ bên trái: x phải, y lên, z trước. Góc đo từ trước, theo chiều kim đồng hồ nhìn từ trên xuống.
typedef struct { float x, y, z; } Vec;
static Vec vec(const u8 *p) { Vec v; memcpy(&v, p, 12); return v; }
static float dot3(Vec a, Vec b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static Vec cross3(Vec a, Vec b) { return (Vec){ a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
static float len3(Vec a) { return sqrtf(dot3(a, a)); }
static float curve(const u8 *cv, float x, float at0, float at1) { // X3DAUDIO_DISTANCE_CURVE: *điểm { khoảng cách, giá trị }, số điểm. NULL: đường thẳng at0 tới at1
    if (!cv) return at0 + (at1 - at0) * MIN(MAX(x, 0.f), 1.f);
    const float *p = (const float *)rd64(cv); const u32 n = rd32(cv + 8);
    if (!n) return 1;
    if (x <= p[0]) return p[1];
    for (u32 i = 1; i < n; i++) if (x <= p[2 * i]) { const float w = p[2 * i] - p[2 * i - 2]; return p[2 * i - 1] + (w > 0 ? (x - p[2 * i - 2]) / w : 1) * (p[2 * i + 1] - p[2 * i - 1]); }
    return p[2 * n - 1];
}
static float cone_mix(const float *k, float angle, int in) { // nón: trong góc nhỏ lấy giá trị in, ngoài góc lớn lấy in + 1, ở giữa thì pha
    const float slack = 0.05f; // Windows nới cả hai biên của nón thêm chừng này (đo trên máy thật)
    const float a = k[0] / 2 + slack, b = k[1] / 2 + slack, t = angle <= a ? 0 : angle >= b ? 1 : b > a ? (angle - a) / (b - a) : 1;
    return k[in] + (k[in + 1] - k[in]) * t;
}
// Vị trí loa theo góc, nhưng chỉ số trong ma trận theo thứ tự bit của mặt nạ.
typedef struct { float deg; u32 channel; } Speaker;
static u32 speaker_layout(Speaker *layout, u32 mask, u32 dst, bool centre) {
    static const struct { u32 bit; float deg; } positions[] = {
        { 0x10, -135 }, { 0x200, -90 }, { 1, -45 }, { 0x40, -22.5f }, { 4, 0 },
        { 0x80, 22.5f }, { 2, 45 }, { 0x400, 90 }, { 0x20, 135 }, { 0x100, 180 }
    };
    u32 n = 0;
    for (size_t i = 0; i < COUNT(positions); i++) {
        const u32 bit = positions[i].bit;
        if (!(mask & bit) || (!centre && bit == 4 && dst > 1)) continue;
        const u32 ch = (u32)__builtin_popcount(mask & (bit - 1));
        if (ch >= dst) continue;
        float deg = positions[i].deg;
        if ((mask & ~8u) == 3) deg *= 2; // stereo và 2.1
        layout[n++] = (Speaker){ deg, ch };
    }
    return n;
}
// Chia theo góc giữa hai loa kề nhau, chuẩn hoá để tổng hệ số bằng gain.
static void pan(const Speaker *layout, u32 n, float deg, float gain, float *out, u32 stride) {
    if (!n || gain == 0) return;
    if (n == 1) { out[layout[0].channel * stride] += gain; return; }
    if (deg < layout[0].deg) deg += 360;
    if (deg >= layout[0].deg + 360) deg -= 360;
    u32 hi = 1;
    while (hi < n && layout[hi].deg <= deg) hi++;
    const Speaker left = layout[hi - 1], right = layout[hi % n];
    const float span = right.deg - left.deg + (hi == n ? 360.f : 0.f);
    const float t = (deg - left.deg) / span * (float)M_PI_2;
    const float a = cosf(t), b = sinf(t), w = gain / (a + b);
    out[left.channel * stride] += w * a;
    out[right.channel * stride] += w * b;
}
static u64 x3d_init(Cpu *c) { u8 *h = P(u8, 2); const float speed = argf(c, 1); if (!h || !(speed > 0)) return E_INVALIDARG; const u32 mask = U32(0); wr32(h, mask); wr32(h + 4, (u32)__builtin_popcount(mask)); wr32(h + 8, mask & 8 ? (u32)__builtin_popcount(mask & 7) : ~0u); memcpy(h + 12, &speed, 4); const float next = nextafterf(speed, INFINITY); memcpy(h + 16, &next, 4); return S_OK; } // mặt nạ, số loa, chỉ số loa trầm (-1: không có), tốc độ âm
F(X3DAudioInitialize) { return x3d_init(c); }
F(X3DAudioCalculate) { // (handle, X3DAUDIO_LISTENER, X3DAUDIO_EMITTER, cờ, X3DAUDIO_DSP_SETTINGS), mọi struct xếp sát
    const u8 *h = P(u8, 0), *l = P(u8, 1), *e = P(u8, 2); const u32 flags = U32(3); u8 *o = P(u8, 4);
    if (!h || !l || !e || !o) return E_INVALIDARG;
    const u32 mask = rd32(h), src = rd32(o + 16), dst = rd32(o + 20); float speed, radius, inner_angle, scale, doppler, ch_radius;
    memcpy(&speed, h + 12, 4); memcpy(&radius, e + 56, 4); memcpy(&inner_angle, e + 60, 4); memcpy(&ch_radius, e + 68, 4); memcpy(&scale, e + 120, 4); memcpy(&doppler, e + 124, 4);
    const Vec lf = vec(l), lt = vec(l + 12), lp = vec(l + 24), ep = vec(e + 32), to = { ep.x - lp.x, ep.y - lp.y, ep.z - lp.z }, lr = cross3(lt, lf);
    const float dist = len3(to), near = dist / (scale > 0 ? scale : 1);
    const float *ec = (const float *)rd64(e), *lc = (const float *)rd64(l + 48);
    float vol = 1, lpf = 1, rev_lpf = 1, rev = 1, cut = 0, angle = (float)M_PI_2;
    if (dist > 0 && (ec || (flags & 64))) {
        const Vec front = vec(e + 8);
        const float cosine = -dot3(front, to) / (dist * MAX(len3(front), 1e-6f));
        angle = acosf(MIN(MAX(cosine, -1.f), 1.f));
    }
    if (ec) {
        const float cone_angle = dist > 0 ? angle : 0;
        vol *= cone_mix(ec, cone_angle, 2); lpf *= cone_mix(ec, cone_angle, 4); rev_lpf = lpf; rev *= cone_mix(ec, cone_angle, 6);
    }
    if (lc && dist > 0) { const float a = acosf(MIN(MAX(dot3(lf, to) / dist, -1.f), 1.f)); vol *= cone_mix(lc, a, 2); cut = cone_mix(lc, a, 4); rev *= cone_mix(lc, a, 6); }
    const u8 *vc = (const u8 *)rd64(e + 80), *fc = (const u8 *)rd64(e + 88);
    const float attenuation = near > 1 ? 1 / near : 1;
    if (flags & 1 && rd64(o)) {
        const float fall = vc ? curve(vc, near, 1, 0) : attenuation;
        float *m = (float *)rd64(o); const float *az = (const float *)rd64(e + 72);
        Speaker layout[10];
        const u32 count = speaker_layout(layout, mask, dst, !(flags & 0x10000));
        const u32 lfe = mask & 8 ? (u32)__builtin_popcount(mask & 7) : dst;
        const float bass = lfe < dst && fc ? curve(fc, near, 1, 0) : attenuation;
        const float slope = sinf(inner_angle);
        memset(m, 0, sizeof(float) * src * dst);
        for (u32 s = 0; s < src; s++) {
            Vec p = to;
            if (src > 1 && az) {
                if (az[s] == 6.283185307f) { // X3DAUDIO_2PI, kênh trầm riêng
                    if (lfe < dst) m[lfe * src + s] = bass * vol;
                    continue;
                }
                const Vec f = vec(e + 8), t = vec(e + 20), r = cross3(t, f); const float a = sinf(az[s]) * ch_radius, b = cosf(az[s]) * ch_radius;
                p = (Vec){ to.x + r.x * a + f.x * b, to.y + r.y * a + f.y * b, to.z + r.z * a + f.z * b };
            }
            const float x = dot3(p, lr), z = dot3(p, lf), flat = sqrtf(x * x + z * z), g = vol * fall;
            // Bên trong bán kính, trộn thêm hướng đối diện. Nửa trong
            // cùng chuyển dần sang chia đều trên các loa toàn dải.
            const float extent = MAX(radius + dot3(p, lt) * slope, 4.f * __FLT_EPSILON__);
            const float focus = flat <= __FLT_EPSILON__ ? 0 : radius > 0 ? MIN(2 * flat / radius, 1.f) : 1;
            if (focus < 1 && count) {
                const float diffuse = g * (1 - focus) / (float)count;
                for (u32 i = 0; i < count; i++) m[layout[i].channel * src + s] += diffuse;
            }
            if (focus > 0) {
                const float azimuth = atan2f(x, z);
                const float deg = azimuth * 57.29578f;
                const float direct = flat < extent ? 1 / (1 + tanf((1 - flat / extent) * (float)M_PI_4)) : 1;
                // Windows XAudio 2.9 routes the exact -90 degree boundary
                // to front left for SPEAKER_5POINT1_SURROUND only.
                const bool front_left = mask == 0x60f && azimuth == -(float)M_PI_2;
                pan(layout, count, front_left ? -45.f : deg, g * focus * direct, m + s, src);
                if (direct < 1) pan(layout, count, deg + 180, g * focus * (1 - direct), m + s, src);
            }
            if ((flags & 0x20000) && lfe < dst) m[lfe * src + s] = bass * vol / (float)src;
        }
    }
    float v;
    if (flags & 2 && rd64(o + 8)) {
        float *d = (float *)rd64(o + 8);
        const float x = dot3(to, lr), z = dot3(to, lf), flat = sqrtf(x * x + z * z);
        const float ms = flat > 0 ? x / flat : 0;
        for (u32 i = 0; i < dst; i++) d[i] = 0;
        if (dst > 1) { d[0] = MAX(ms, 0); d[1] = MAX(-ms, 0); }
    }
    if (flags & 4) { v = MAX(lpf * curve((const u8 *)rd64(e + 96), near, 1, 0.75f) - cut, 0.f); /* nón của người nghe là số trừ, không phải hệ số nhân */ memcpy(o + 24, &v, 4); }
    if (flags & 8) { v = MAX(rev_lpf * curve((const u8 *)rd64(e + 104), near, 0.75f, 0.75f) - cut, 0.f); memcpy(o + 28, &v, 4); }
    if (flags & 16) { v = rev * curve((const u8 *)rd64(e + 112), near, 1, 0); memcpy(o + 32, &v, 4); }
    if (flags & 32) {
        float vl = 0, ve = 0;
        if (dist > 0) { vl = -dot3(vec(l + 36), to) / dist; ve = -dot3(vec(e + 44), to) / dist; } // thành phần theo hướng nguồn -> người nghe
        // Bound each scaled radial speed below the speed of sound. Keep the
        // unscaled components in the DSP output, including when Doppler is off.
        v = 1;
        if (doppler > 0 && speed > 0) {
            const float lim = nextafterf(speed, 0.f);
            const float a = MIN(MAX(vl * doppler, -lim), lim);
            const float b = MIN(MAX(ve * doppler, -lim), lim);
            v = (speed - a) / (speed - b);
        }
        memcpy(o + 36, &v, 4); memcpy(o + 48, &ve, 4); memcpy(o + 52, &vl, 4);
    }
    if (flags & 64) memcpy(o + 40, &angle, 4); // X3DAUDIO_CALCULATE_EMITTER_ANGLE
    memcpy(o + 44, &dist, 4);
    return S_OK;
}

// ======== DirectSound ========

GUID(CLSID_DirectSound, 0x47d4d946, 0x62e8, 0x11cf, { 0x93, 0xbc, 0x44, 0x45, 0x53, 0x54, 0, 0 });
GUID(CLSID_DirectSound8, 0x3901cc3f, 0x84b5, 0x4fa4, { 0xba, 0x35, 0xaa, 0x81, 0x72, 0xb8, 0xa0, 0x9b });
GUID(IID_IDirectSound, 0x279afa83, 0x4981, 0x11ce, { 0xa5, 0x21, 0x00, 0x20, 0xaf, 0x0b, 0xe5, 0x60 });
GUID(IID_IDirectSound8, 0xc50a7e93, 0xf395, 0x4834, { 0x9e, 0xf6, 0x7f, 0xa9, 0x9d, 0xe5, 0x09, 0x66 });
GUID(IID_IDirectSoundBuffer, 0x279afa85, 0x4981, 0x11ce, { 0xa5, 0x21, 0x00, 0x20, 0xaf, 0x0b, 0xe5, 0x60 });
GUID(IID_IDirectSoundBuffer8, 0x6825a449, 0x7524, 0x4d82, { 0x92, 0x0f, 0x50, 0xe3, 0x6a, 0xb3, 0xab, 0x1e });
GUID(IID_IDirectSoundNotify, 0xb0210783, 0x89cd, 0x11d0, { 0xaf, 0x08, 0x00, 0xa0, 0xc9, 0x25, 0xcd, 0x16 });
GUID(IID_IDirectSound3DListener, 0x279afa84, 0x4981, 0x11ce, { 0xa5, 0x21, 0x00, 0x20, 0xaf, 0x0b, 0xe5, 0x60 });
GUID(IID_IDirectSound3DBuffer, 0x279afa86, 0x4981, 0x11ce, { 0xa5, 0x21, 0x00, 0x20, 0xaf, 0x0b, 0xe5, 0x60 });
GUID(DS_DEVICE, 0x5a1f6b3c, 0x7d20, 0x4e55, { 0x9c, 0x1e, 0x56, 0x49, 0x47, 0x49, 0x41, 0x4c });   // cùng GUID trong device_id
GUID(DS_DEVICE_IN, 0x5a1f6b3d, 0x7d20, 0x4e55, { 0x9c, 0x1e, 0x56, 0x49, 0x47, 0x49, 0x41, 0x4c });
#define DSERR(n) (0x88780000u | (n))
enum { DSB_PRIMARY = 1, DSB_3D = 0x10, DSB_FREQ = 0x20, DSB_PAN = 0x40, DSB_VOLUME = 0x80, DSB_NOTIFY = 0x100, DSB_MUTE_FAR = 0x20000, DS_NOTIFIES = 64 };

typedef struct { _Atomic int ref; u8 data[]; } DsMem;                 // DuplicateSoundBuffer dùng chung dữ liệu
typedef struct { u32 size; Vec pos, vel; u32 in, out; Vec cone; i32 cone_volume; float near, far; u32 mode; } Ds3d;    // DS3DBUFFER
typedef struct { u32 size; Vec pos, vel, front, top; float distance, rolloff, doppler; } DsEar;                        // DS3DLISTENER
_Static_assert(sizeof(Ds3d) == 64 && sizeof(DsEar) == 64, "bố cục 3D của DirectSound");
typedef struct DsBuf DsBuf;
typedef struct Ds { Com com; _Atomic int hold; pthread_mutex_t mu; u32 level; bool ready; DsBuf *bufs, *primary; DsEar ear, ear_next; bool ear_dirty; i32 volume, pan; } Ds;
struct DsBuf {
    Com com; Ds *ds; DsBuf *next, **link;
    DsMem *mem; u32 flags, bytes, frames; SndFormat f; u8 wfx[40]; u32 wfx_n;
    SndVoice *voice;
    _Atomic bool playing, loop; _Atomic u64 total, seek; _Atomic u32 base; // chỗ sẽ lấy kế tiếp = (base + total) % frames. seek: total lúc đổi chỗ gần nhất
    int idle;
    i32 volume, pan; u32 freq;
    struct { u32 at; Obj *event; } notes[DS_NOTIFIES]; int note_n;
    Ds3d d, d_next; bool d_dirty;
};

static int ds_fill(void *who, float *out, int n, int rate, int ch) { // luồng trộn
    DsBuf *b = who; (void)rate;
    if (!atomic_load(&b->playing)) {
        if (++b->idle > 3) { snd_stop(b->voice); if (atomic_load(&b->playing)) snd_start(b->voice); } // phần đuôi trong bộ đổi tần số đã ra hết. Play có thể chen vào ngay lúc này
        return 0;
    }
    b->idle = 0;
    u64 t = atomic_load_explicit(&b->total, RELAXED); const u64 from = t;
    int done = 0;
    while (done < n) {
        const u32 at = (u32)((atomic_load(&b->base) + t) % b->frames), k = MIN((u32)(n - done), b->frames - at);
        snd_decode(&b->f, b->mem->data + (size_t)at * b->f.align, out + done * ch, (int)k);
        done += (int)k; t += k;
        for (int i = 0; i < b->note_n; i++) { const u32 m = b->notes[i].at; if (m != ~0u && m / b->f.align >= at && m / b->f.align < at + k) event_set(b->notes[i].event); }
        if (at + k == b->frames && !atomic_load(&b->loop)) { // hết: con trỏ về đầu
            atomic_store(&b->playing, false);
            atomic_store(&b->base, (b->frames - (u32)(t % b->frames)) % b->frames); atomic_store(&b->seek, t);
            for (int i = 0; i < b->note_n; i++) if (b->notes[i].at == ~0u) event_set(b->notes[i].event);
            break;
        }
    }
    atomic_store_explicit(&b->total, t, memory_order_release);
    return (int)(t - from);
}
static float db100(i32 v) { return v <= -10000 ? 0 : powf(10, (float)v / 2000); }
static void ds_apply(DsBuf *b) { // giữ ds->mu. Âm lượng, cân bằng, và vị trí trong không gian
    if (!b->voice) return;
    Ds *ds = b->ds;
    float g = db100(b->volume) * db100(ds->volume), l = g * (b->pan > 0 ? db100(-b->pan) : 1) * (ds->pan > 0 ? db100(-ds->pan) : 1), r = g * (b->pan < 0 ? db100(b->pan) : 1) * (ds->pan < 0 ? db100(ds->pan) : 1);
    double rate = b->freq;
    if (b->flags & DSB_3D && b->d.mode != 2) { // 2: DS3DMODE_DISABLE
        const DsEar *e = &ds->ear; const Ds3d *d = &b->d;
        const Vec to = b->d.mode == 1 ? d->pos : (Vec){ d->pos.x - e->pos.x, d->pos.y - e->pos.y, d->pos.z - e->pos.z }; // 1: tính theo đầu người nghe
        const Vec front = b->d.mode == 1 ? (Vec){ 0, 0, 1 } : e->front, top = b->d.mode == 1 ? (Vec){ 0, 1, 0 } : e->top, right = cross3(top, front);
        const float dist = len3(to), lim = MIN(MAX(dist, d->near), d->far);
        float a = d->near / (d->near + (lim - d->near) * e->rolloff);
        if (b->flags & DSB_MUTE_FAR && dist > d->far) a = 0;
        const Vec cone = d->cone; const float cl = len3(cone);
        if (dist > 0 && cl > 0 && d->in < 360) {
            const float ang = acosf(MIN(MAX(-dot3(cone, to) / (cl * dist), -1.f), 1.f)) * 114.59156f, in = (float)d->in, out = (float)MAX(d->out, d->in), o = db100(d->cone_volume);
            a *= ang <= in ? 1 : ang >= out ? o : 1 + (o - 1) * (ang - in) / (out - in);
        }
        const float x = dist > 0 ? MIN(MAX(dot3(to, right) / (dist * MAX(len3(right), 1e-6f)), -1.f), 1.f) : 0, t = (x + 1) * (float)M_PI_4;
        l *= a * cosf(t) * 1.41421356f; r *= a * sinf(t) * 1.41421356f;
        if (l > g) l = g;
        if (r > g) r = g;
        if (dist > 0 && e->doppler > 0) {
            const float c = 340 / MAX(e->distance, 1e-6f), vl = dot3(e->vel, to) / dist * e->doppler, vs = dot3(d->vel, to) / dist * e->doppler; // dương: người nghe tiến tới nguồn, nguồn lùi xa
            rate *= MIN(MAX((c + MIN(MAX(vl, -c * 0.9f), c * 0.9f)) / (c + MIN(MAX(vs, -c * 0.9f), c * 0.9f)), 0.25f), 4.f);
        }
    }
    snd_volume(b->voice, l, r);
    snd_rate(b->voice, rate);
}
static void ds_apply_all(Ds *ds) { for (DsBuf *b = ds->bufs; b; b = b->next) ds_apply(b); }
static void ds_drop(Ds *ds) { if (atomic_fetch_sub(&ds->hold, 1) == 1) { pthread_mutex_destroy(&ds->mu); free(ds); } }
static void dsb_free(Com *o) {
    DsBuf *b = (DsBuf *)o; Ds *ds = b->ds;
    LOCK(ds->mu);
    if (b->link && (*b->link = b->next)) b->next->link = b->link;
    if (ds->primary == b) ds->primary = NULL;
    SndVoice *v = b->voice; b->voice = NULL;
    UNLOCK(ds->mu);
    atomic_store(&b->playing, false);
    snd_close(v);
    for (int i = 0; i < b->note_n; i++) obj_put(b->notes[i].event);
    if (b->mem && atomic_fetch_sub(&b->mem->ref, 1) == 1) free(b->mem);
    free(b);
    ds_drop(ds);
}

F(dsb_qi) {
    const Guid *iid = P(Guid, 1); const DsBuf *b = THIS(DsBuf); const u32 f = b->flags;
    if (!P(u64, 2) || !iid) return E_POINTER;
    if ((guid_eq(iid, &IID_IDirectSoundNotify) && !(f & DSB_NOTIFY)) || (guid_eq(iid, &IID_IDirectSound3DBuffer) && (!(f & DSB_3D) || f & DSB_PRIMARY)) ||
        (guid_eq(iid, &IID_IDirectSound3DListener) && (f & (DSB_3D | DSB_PRIMARY)) != (DSB_3D | DSB_PRIMARY)) || (guid_eq(iid, &IID_IDirectSoundBuffer8) && f & DSB_PRIMARY)) { *P(u64, 2) = 0; return E_NOINTERFACE; }
    return f_com_qi(c); // IKsPropertySet (EAX) rơi vào đây: không có
}
F(dsb_caps) { const DsBuf *b = THIS(DsBuf); u32 *o = P(u32, 1); if (!o || o[0] < 20) return E_INVALIDARG; o[1] = b->flags | (b->flags & DSB_PRIMARY ? 0 : 8); o[2] = b->bytes; o[3] = o[4] = 0; return S_OK; } // DSBCAPS_LOCSOFTWARE
static u32 ds_cursors(DsBuf *b, u32 *read_pos) {
    const bool on = atomic_load(&b->playing);
    const u64 t = atomic_load(&b->total), since = t - MIN(t, atomic_load(&b->seek)); const double heard = b->voice ? snd_pos(b->voice) : 0;
    u64 lag = on && heard < (double)t ? t - (u64)heard : 0; if (lag > since) lag = since; // phần đã lấy đi trộn mà loa chưa phát
    const u64 n = b->frames, play = (atomic_load(&b->base) + t - lag) % n;
    const u64 lead = on ? snd_write_lead(n, b->freq, lag) : 0;
    if (read_pos) *read_pos = (u32)play * b->f.align;
    return (u32)((play + lead) % n) * b->f.align;
}
F(dsb_position) {
    u32 write_pos = ds_cursors(THIS(DsBuf), P(u32, 1));
    if (P(u32, 2)) *P(u32, 2) = write_pos;
    return S_OK;
}
F(dsb_format) { const DsBuf *b = THIS(DsBuf); if (P(u8, 1)) { const u32 n = MIN(U32(2), b->wfx_n); memcpy(P(u8, 1), b->wfx, n); if (P(u32, 3)) *P(u32, 3) = n; } else if (P(u32, 3)) *P(u32, 3) = b->wfx_n; else return E_INVALIDARG; return S_OK; }
F(dsb_get_volume) { const DsBuf *b = THIS(DsBuf); if (!P(i32, 1)) return E_INVALIDARG; if (!(b->flags & DSB_VOLUME)) return DSERR(30); *P(i32, 1) = b->flags & DSB_PRIMARY ? b->ds->volume : b->volume; return S_OK; }
F(dsb_get_pan) { const DsBuf *b = THIS(DsBuf); if (!P(i32, 1)) return E_INVALIDARG; if (!(b->flags & DSB_PAN)) return DSERR(30); *P(i32, 1) = b->flags & DSB_PRIMARY ? b->ds->pan : b->pan; return S_OK; }
F(dsb_get_freq) { const DsBuf *b = THIS(DsBuf); if (!P(u32, 1)) return E_INVALIDARG; if (!(b->flags & DSB_FREQ)) return DSERR(30); *P(u32, 1) = b->freq; return S_OK; }
F(dsb_status) { DsBuf *b = THIS(DsBuf); if (!P(u32, 1)) return E_INVALIDARG; const bool on = atomic_load(&b->playing); *P(u32, 1) = on ? 1 | (atomic_load(&b->loop) ? 4 : 0) : 0; return S_OK; }
F(dsb_init) { return DSERR(130); }
F(dsb_lock) { // (chỗ, số byte, **p1, *n1, **p2, *n2, cờ)
    DsBuf *b = THIS(DsBuf); u32 at = U32(1), n = U32(2); const u32 fl = U32(7);
    if (!P(u64, 3) || !P(u32, 4)) return E_INVALIDARG;
    if (!b->mem) return DSERR(70); // bộ đệm chính chỉ mở cho DSSCL_WRITEPRIMARY
    if (fl & 1) at = ds_cursors(b, NULL); // DSBLOCK_FROMWRITECURSOR
    if (fl & 2) n = b->bytes;
    if (at >= b->bytes || !n || n > b->bytes) return E_INVALIDARG;
    const u32 a = MIN(n, b->bytes - at);
    *P(u64, 3) = (u64)b->mem->data + at; *P(u32, 4) = a;
    if (P(u64, 5)) *P(u64, 5) = n > a ? (u64)b->mem->data : 0;
    if (P(u32, 6)) *P(u32, 6) = P(u64, 5) ? n - a : 0;
    return S_OK;
}
F(dsb_play) {
    DsBuf *b = THIS(DsBuf);
    if (!b->voice) return b->flags & DSB_PRIMARY ? S_OK : DSERR(170); // bộ đệm chính luôn chạy
    if (b->flags & DSB_PRIMARY && !(U32(3) & 1)) return E_INVALIDARG;
    atomic_store(&b->loop, U32(3) & 1);
    atomic_store(&b->playing, true);
    snd_start(b->voice);
    return S_OK;
}
static void ds_seek(DsBuf *b, u32 frame) { const u64 t = atomic_load(&b->total); atomic_store(&b->seek, t); atomic_store(&b->base, (u32)((frame + b->frames - t % b->frames) % b->frames)); }
F(dsb_seek) { DsBuf *b = THIS(DsBuf); if (b->flags & DSB_PRIMARY) return DSERR(50); if (U32(1) >= b->bytes) return E_INVALIDARG; ds_seek(b, U32(1) / b->f.align); return S_OK; }
static u32 dsb_setup(DsBuf *b, const u8 *w) {
    SndFormat f;
    if (!snd_format(&f, w) || f.tag == 2) return DSERR(100);
    b->wfx_n = w[0] == 1 && !w[1] ? 18 : MIN(18 + (u32)(u16)rd32(w + 16), 40u);
    memset(b->wfx, 0, sizeof b->wfx); memcpy(b->wfx, w, b->wfx_n == 18 ? 16 : b->wfx_n);
    b->f = f; b->freq = f.rate;
    return S_OK;
}
F(dsb_set_format) { DsBuf *b = THIS(DsBuf); if (!(b->flags & DSB_PRIMARY)) return DSERR(50); if (!P(u8, 1)) return E_INVALIDARG; if (b->ds->level < 2) return DSERR(70); return b->voice ? S_OK : dsb_setup(b, P(u8, 1)); }
F(dsb_volume) {
    DsBuf *b = THIS(DsBuf); const i32 v = I32(1);
    if (v > 0 || v < -10000) return E_INVALIDARG;
    if (!(b->flags & DSB_VOLUME)) return DSERR(30);
    LOCK(b->ds->mu); if (b->flags & DSB_PRIMARY) { b->ds->volume = v; ds_apply_all(b->ds); } else { b->volume = v; ds_apply(b); } UNLOCK(b->ds->mu);
    return S_OK;
}
F(dsb_pan) {
    DsBuf *b = THIS(DsBuf); const i32 v = I32(1);
    if (v > 10000 || v < -10000) return E_INVALIDARG;
    if (!(b->flags & DSB_PAN)) return DSERR(30);
    LOCK(b->ds->mu); if (b->flags & DSB_PRIMARY) { b->ds->pan = v; ds_apply_all(b->ds); } else { b->pan = v; ds_apply(b); } UNLOCK(b->ds->mu);
    return S_OK;
}
F(dsb_freq) { DsBuf *b = THIS(DsBuf); const u32 v = U32(1); if (!(b->flags & DSB_FREQ) || b->flags & DSB_PRIMARY) return DSERR(30); if (v && (v < 100 || v > 200000)) return E_INVALIDARG; LOCK(b->ds->mu); b->freq = v ? v : b->f.rate; ds_apply(b); UNLOCK(b->ds->mu); return S_OK; }
F(dsb_stop) { DsBuf *b = THIS(DsBuf); if (atomic_exchange(&b->playing, false)) for (int i = 0; i < b->note_n; i++) if (b->notes[i].at == ~0u) event_set(b->notes[i].event); return S_OK; }
F(dsb_unlock) { return S_OK; }
F(dsb_restore) { return S_OK; }
F(dsb_fx) { if (U32(1)) { log_api("DirectSound: SetFX chưa có"); if (P(u32, 3)) for (u32 i = 0; i < U32(1); i++) P(u32, 3)[i] = 4; return DSERR(0x10dc); } return S_OK; } // DSFXR_UNKNOWN, DSERR_FXUNAVAILABLE
F(dsb_path) { if (P(u64, 4)) *P(u64, 4) = 0; return DSERR(0x1161); }
F(dsn_set) { // mảng { chỗ, HANDLE } 16 byte. Chỉ đổi được khi đang dừng
    DsBuf *b = THIS(DsBuf); const u32 n = U32(1); const u8 *p = P(u8, 2);
    if (n > DS_NOTIFIES || (n && !p)) return E_INVALIDARG;
    if (atomic_load(&b->playing)) return DSERR(50);
    Obj *ev[DS_NOTIFIES];
    for (u32 i = 0; i < n; i++) {
        const u32 at = rd32(p + 16 * i);
        if ((at != ~0u && at >= b->bytes) || !(ev[i] = handle_get(rd64(p + 16 * i + 8), OBJ_EVENT))) { while (i--) obj_put(ev[i]); return E_INVALIDARG; }
    }
    SndVoice *v = snd_open(ds_fill, b, (int)b->freq, b->f.ch); // luồng trộn có thể còn đọc bảng cũ: thay nguồn rồi mới sửa
    if (!v) { for (u32 i = 0; i < n; i++) obj_put(ev[i]); return E_OUTOFMEMORY; }
    snd_count_underruns(v, false);
    LOCK(b->ds->mu); SndVoice *old = b->voice; b->voice = v; UNLOCK(b->ds->mu);
    snd_close(old);
    const u32 at = (u32)((atomic_load(&b->base) + atomic_load(&b->total)) % b->frames);
    atomic_store(&b->total, 0); atomic_store(&b->seek, 0); atomic_store(&b->base, at);
    for (int i = 0; i < b->note_n; i++) obj_put(b->notes[i].event);
    for (u32 i = 0; i < n; i++) { b->notes[i].at = rd32(p + 16 * i); b->notes[i].event = ev[i]; }
    b->note_n = (int)n;
    LOCK(b->ds->mu); ds_apply(b); UNLOCK(b->ds->mu);
    return S_OK;
}

// ---- âm 3D: apply 0 là ngay, 1 (DS3D_DEFERRED) là chờ CommitDeferredSettings ----
static u64 ear_put(Cpu *c, int at, const void *p, size_t n, u32 later) {
    Ds *ds = THIS(DsBuf)->ds;
    LOCK(ds->mu);
    memcpy((u8 *)&ds->ear_next + at, p, n);
    if (later) ds->ear_dirty = true; else { memcpy((u8 *)&ds->ear + at, p, n); ds_apply_all(ds); }
    UNLOCK(ds->mu);
    return S_OK;
}
static u64 pos_put(Cpu *c, int at, const void *p, size_t n, u32 later) {
    DsBuf *b = THIS(DsBuf);
    LOCK(b->ds->mu);
    memcpy((u8 *)&b->d_next + at, p, n);
    if (later) b->d_dirty = true; else { memcpy((u8 *)&b->d + at, p, n); ds_apply(b); }
    UNLOCK(b->ds->mu);
    return S_OK;
}
static Vec vec_arg(Cpu *c) { return (Vec){ argf(c, 1), argf(c, 2), argf(c, 3) }; }
#define EAR(field) offsetof(DsEar, field)
#define SRC(field) offsetof(Ds3d, field)
#define GET(n, from, type) F(n) { if (!P(type, 1)) return E_INVALIDARG; *P(type, 1) = THIS(DsBuf)->from; return S_OK; }
GET(ear_get_distance, ds->ear.distance, float) GET(ear_get_doppler, ds->ear.doppler, float) GET(ear_get_pos, ds->ear.pos, Vec) GET(ear_get_rolloff, ds->ear.rolloff, float) GET(ear_get_vel, ds->ear.vel, Vec)
GET(src_get_cone, d.cone, Vec) GET(src_get_cone_volume, d.cone_volume, i32) GET(src_get_far, d.far, float) GET(src_get_near, d.near, float) GET(src_get_mode, d.mode, u32) GET(src_get_pos, d.pos, Vec) GET(src_get_vel, d.vel, Vec)
F(ear_get) { DsEar *o = P(DsEar, 1); if (!o || o->size < sizeof *o) return E_INVALIDARG; *o = THIS(DsBuf)->ds->ear; o->size = sizeof *o; return S_OK; }
F(ear_get_dir) { const DsEar *e = &THIS(DsBuf)->ds->ear; if (P(Vec, 1)) *P(Vec, 1) = e->front; if (P(Vec, 2)) *P(Vec, 2) = e->top; return S_OK; }
F(ear_set) { const DsEar *p = P(DsEar, 1); if (!p || p->size < sizeof *p) return E_INVALIDARG; return ear_put(c, EAR(pos), &p->pos, sizeof *p - 4, U32(2)); }
F(ear_distance) { const float v = argf(c, 1); return v > 0 ? ear_put(c, EAR(distance), &v, 4, U32(2)) : E_INVALIDARG; }
F(ear_doppler) { const float v = argf(c, 1); return v >= 0 && v <= 10 ? ear_put(c, EAR(doppler), &v, 4, U32(2)) : E_INVALIDARG; }
F(ear_rolloff) { const float v = argf(c, 1); return v >= 0 && v <= 10 ? ear_put(c, EAR(rolloff), &v, 4, U32(2)) : E_INVALIDARG; }
F(ear_dir) { const Vec v[2] = { vec_arg(c), { argf(c, 4), argf(c, 5), argf(c, 6) } }; return ear_put(c, EAR(front), v, sizeof v, U32(7)); }
F(ear_pos) { const Vec v = vec_arg(c); return ear_put(c, EAR(pos), &v, 12, U32(4)); }
F(ear_vel) { const Vec v = vec_arg(c); return ear_put(c, EAR(vel), &v, 12, U32(4)); }
F(ear_commit) {
    Ds *ds = THIS(DsBuf)->ds;
    LOCK(ds->mu);
    if (ds->ear_dirty) { ds->ear = ds->ear_next; ds->ear_dirty = false; }
    for (DsBuf *b = ds->bufs; b; b = b->next) if (b->d_dirty) { b->d = b->d_next; b->d_dirty = false; }
    ds_apply_all(ds);
    UNLOCK(ds->mu);
    return S_OK;
}
F(src_get) { Ds3d *o = P(Ds3d, 1); if (!o || o->size < sizeof *o) return E_INVALIDARG; *o = THIS(DsBuf)->d; o->size = sizeof *o; return S_OK; }
F(src_get_angles) { const Ds3d *d = &THIS(DsBuf)->d; if (P(u32, 1)) *P(u32, 1) = d->in; if (P(u32, 2)) *P(u32, 2) = d->out; return S_OK; }
F(src_set) { const Ds3d *p = P(Ds3d, 1); if (!p || p->size < sizeof *p) return E_INVALIDARG; return pos_put(c, SRC(pos), &p->pos, sizeof *p - 4, U32(2)); }
F(src_angles) { const u32 v[2] = { U32(1), U32(2) }; return v[0] <= 360 && v[1] <= 360 && v[0] <= v[1] ? pos_put(c, SRC(in), v, 8, U32(3)) : E_INVALIDARG; }
F(src_cone) { const Vec v = vec_arg(c); return pos_put(c, SRC(cone), &v, 12, U32(4)); }
F(src_cone_volume) { const i32 v = I32(1); return v <= 0 && v >= -10000 ? pos_put(c, SRC(cone_volume), &v, 4, U32(2)) : E_INVALIDARG; }
F(src_far) { const float v = argf(c, 1); return v > 0 ? pos_put(c, SRC(far), &v, 4, U32(2)) : E_INVALIDARG; }
F(src_near) { const float v = argf(c, 1); return v > 0 ? pos_put(c, SRC(near), &v, 4, U32(2)) : E_INVALIDARG; }
F(src_mode) { const u32 v = U32(1); return v <= 2 ? pos_put(c, SRC(mode), &v, 4, U32(2)) : E_INVALIDARG; }
F(src_pos) { const Vec v = vec_arg(c); return pos_put(c, SRC(pos), &v, 12, U32(4)); }
F(src_vel) { const Vec v = vec_arg(c); return pos_put(c, SRC(vel), &v, 12, U32(4)); }
static const ApiFn v_dsbuf[] = { f_dsb_qi, f_com_addref, f_com_release, f_dsb_caps, f_dsb_position, f_dsb_format, f_dsb_get_volume, f_dsb_get_pan, f_dsb_get_freq, f_dsb_status, f_dsb_init, f_dsb_lock, f_dsb_play, f_dsb_seek, f_dsb_set_format,
    f_dsb_volume, f_dsb_pan, f_dsb_freq, f_dsb_stop, f_dsb_unlock, f_dsb_restore, f_dsb_fx, f_ok, f_dsb_path };
static const ApiFn v_notify[] = { f_dsb_qi, f_com_addref, f_com_release, f_dsn_set };
static const ApiFn v_ear[] = { f_dsb_qi, f_com_addref, f_com_release, f_ear_get, f_ear_get_distance, f_ear_get_doppler, f_ear_get_dir, f_ear_get_pos, f_ear_get_rolloff, f_ear_get_vel, f_ear_set, f_ear_distance, f_ear_doppler, f_ear_dir, f_ear_pos, f_ear_rolloff, f_ear_vel, f_ear_commit };
static const ApiFn v_src[] = { f_dsb_qi, f_com_addref, f_com_release, f_src_get, f_src_get_angles, f_src_get_cone, f_src_get_cone_volume, f_src_get_far, f_src_get_near, f_src_get_mode, f_src_get_pos, f_src_get_vel, f_src_set, f_src_angles, f_src_cone, f_src_cone_volume, f_src_far, f_src_near,
    f_src_mode, f_src_pos, f_src_vel };
static const FaceInfo dsbuf_faces[] = {
    { "IDirectSoundBuffer8", v_dsbuf, COUNT(v_dsbuf), 0, { &IID_IDirectSoundBuffer, &IID_IDirectSoundBuffer8 } }, { "IDirectSoundNotify", v_notify, COUNT(v_notify), 0, { &IID_IDirectSoundNotify } },
    { "IDirectSound3DListener", v_ear, COUNT(v_ear), 0, { &IID_IDirectSound3DListener } }, { "IDirectSound3DBuffer", v_src, COUNT(v_src), 0, { &IID_IDirectSound3DBuffer } }, { 0 } };

static DsBuf *dsb_new(Ds *ds, u32 flags) { // chưa vào danh sách
    DsBuf *b = calloc(1, sizeof *b);
    if (!b) return NULL;
    com_init(&b->com, dsbuf_faces, dsb_free);
    b->ds = ds; b->flags = flags; atomic_fetch_add(&ds->hold, 1);
    b->d = (Ds3d){ .size = sizeof b->d, .in = 360, .out = 360, .cone = { 0, 0, 1 }, .near = 1, .far = 1e9f }; b->d_next = b->d;
    return b;
}
static u32 dsb_open(DsBuf *b) { // có dữ liệu rồi: mở nguồn phát, vào danh sách
    b->frames = b->bytes / b->f.align;
    if (!(b->voice = snd_open(ds_fill, b, (int)b->f.rate, b->f.ch))) return E_OUTOFMEMORY;
    snd_count_underruns(b->voice, false);
    LOCK(b->ds->mu);
    b->link = &b->ds->bufs; if ((b->next = b->ds->bufs)) b->next->link = &b->next; b->ds->bufs = b;
    ds_apply(b);
    UNLOCK(b->ds->mu);
    return S_OK;
}
static bool dsb_memory(DsBuf *b, u32 bytes) { b->mem = malloc(sizeof(DsMem) + bytes); if (!b->mem) return false; atomic_init(&b->mem->ref, 1); memset(b->mem->data, b->f.tag == 1 && b->f.bits == 8 ? 128 : 0, bytes); b->bytes = bytes; return true; }
F(ds_create) { // (DSBUFFERDESC: cỡ, cờ, số byte, 0, *định dạng), **ra
    Ds *ds = THIS(Ds); const u8 *d = P(u8, 1); u64 *o = P(u64, 2);
    if (!d || !o || (rd32(d) != 40 && rd32(d) != 24)) return E_INVALIDARG;
    *o = 0;
    const u32 flags = rd32(d + 4), bytes = rd32(d + 8); const u8 *w = (const u8 *)rd64(d + 16);
    if (arg(c, 3)) return 0x80040110;
    if (!ds->ready) return DSERR(170);
    if (flags & DSB_PRIMARY) {
        if (w || bytes) return E_INVALIDARG;
        LOCK(ds->mu); DsBuf *p = ds->primary; if (p) atomic_fetch_add(&p->com.ref, 1); UNLOCK(ds->mu);
        if (!p) {
            static const u8 def[18] = { 1, 0, 2, 0, 0x44, 0xac, 0, 0, 0x10, 0xb1, 2, 0, 4, 0, 16, 0 }; // 44,1 kHz 16 bit hai kênh
            if (!(p = dsb_new(ds, flags))) return E_OUTOFMEMORY;
            dsb_setup(p, def); p->bytes = 32768; p->frames = 8192;
            if (ds->level == 4 && (!dsb_memory(p, 32768) || dsb_open(p))) { com_put(&p->com); return E_OUTOFMEMORY; }
            LOCK(ds->mu); ds->primary = p; UNLOCK(ds->mu);
        }
        *o = (u64)&p->com.f[0];
        return S_OK;
    }
    if (!w || bytes < 4 || bytes > 0x0fffffff) return E_INVALIDARG;
    DsBuf *b = dsb_new(ds, flags);
    if (!b) return E_OUTOFMEMORY;
    u32 r = dsb_setup(b, w);
    if (!r && b->f.ch > 1 && flags & DSB_3D && flags & DSB_PAN) r = E_INVALIDARG;
    if (!r && !dsb_memory(b, (bytes + b->f.align - 1) / b->f.align * b->f.align)) r = E_OUTOFMEMORY;
    if (!r) r = dsb_open(b);
    if (r) { com_put(&b->com); return r; }
    *o = (u64)&b->com.f[0];
    return S_OK;
}
#define DS_READY if (!THIS(Ds)->ready) return DSERR(170) // DSERR_UNINITIALIZED
F(ds_caps) { // DSCAPS 96 byte: mọi thứ làm bằng phần mềm
    u32 *o = P(u32, 1);
    DS_READY;
    if (!o || o[0] < 96) return E_INVALIDARG;
    memset(o + 1, 0, 92);
    o[1] = 0x1 | 0x2 | 0x4 | 0x8 | 0x10 | 0x100 | 0x200 | 0x400 | 0x800; o[2] = 100; o[3] = 200000; o[4] = o[5] = o[6] = o[7] = 1;
    return S_OK;
}
F(ds_duplicate) {
    Ds *ds = THIS(Ds); Face *f = P(Face, 1); u64 *o = P(u64, 2);
    if (!f || !o) return E_INVALIDARG;
    *o = 0;
    DsBuf *a = (DsBuf *)f->own;
    if (a->flags & DSB_PRIMARY || !a->mem) return DSERR(50);
    DsBuf *b = dsb_new(ds, a->flags);
    if (!b) return E_OUTOFMEMORY;
    b->mem = a->mem; atomic_fetch_add(&b->mem->ref, 1);
    b->bytes = a->bytes; memcpy(b->wfx, a->wfx, sizeof b->wfx); b->wfx_n = a->wfx_n; b->f = a->f; b->freq = a->freq; b->volume = a->volume; b->pan = a->pan; b->d = b->d_next = a->d;
    const u32 r = dsb_open(b);
    if (r) { com_put(&b->com); return r; }
    *o = (u64)&b->com.f[0];
    return S_OK;
}
F(ds_level) { DS_READY; if (U32(2) < 1 || U32(2) > 4) return E_INVALIDARG; THIS(Ds)->level = U32(2); return S_OK; }
F(ds_compact) { DS_READY; return THIS(Ds)->level < 2 ? DSERR(70) : S_OK; }
F(ds_speaker) { DS_READY; if (!P(u32, 1)) return E_INVALIDARG; *P(u32, 1) = 0x00140004; return S_OK; } // DSSPEAKER_STEREO, góc rộng
F(ds_verify) { DS_READY; if (!P(u32, 1)) return E_INVALIDARG; *P(u32, 1) = 1; return S_OK; }            // DS_UNCERTIFIED
static bool ds_known(const Guid *g) { return !g || guid_eq(g, &DS_DEVICE) || (g->a & ~2u) == 0xdef00000; } // NULL, thiết bị của ta, DSDEVID_Default*Playback
F(ds_speaker_set) { DS_READY; return S_OK; }
F(ds_init) { Ds *ds = THIS(Ds); if (ds->ready) return DSERR(162); if (!ds_known(P(Guid, 1))) return DSERR(120); ds->ready = true; return S_OK; } // đối tượng tạo bằng CoCreateInstance phải qua Initialize
static const ApiFn v_ds[] = { UNK, f_ds_create, f_ds_caps, f_ds_duplicate, f_ds_level, f_ds_compact, f_ds_speaker, f_ds_speaker_set, f_ds_init, f_ds_verify };
static const FaceInfo ds_faces[] = { { "IDirectSound8", v_ds, COUNT(v_ds), 0, { &IID_IDirectSound, &IID_IDirectSound8 } }, { 0 } };
static void ds_free(Com *o) { // IDirectSound mất thì mọi bộ đệm im, dù chương trình quên nhả chúng
    Ds *ds = (Ds *)o;
    LOCK(ds->mu); for (DsBuf *b = ds->bufs; b; b = b->next) atomic_store(&b->playing, false); UNLOCK(ds->mu);
    ds_drop(ds);
}
static u32 ds_make(const Guid *iid, void **out) {
    if (!out) return E_INVALIDARG;
    Ds *ds = calloc(1, sizeof *ds);
    if (!ds) return E_OUTOFMEMORY;
    com_init(&ds->com, ds_faces, ds_free);
    atomic_init(&ds->hold, 1); pthread_mutex_init(&ds->mu, NULL); ds->level = 1;
    ds->ear = (DsEar){ .size = sizeof ds->ear, .front = { 0, 0, 1 }, .top = { 0, 1, 0 }, .distance = 1, .rolloff = 1, .doppler = 1 }; ds->ear_next = ds->ear;
    return com_give(&ds->com, iid, out);
}
static u32 ds_open_api(Cpu *c, const Guid *iid) { void **o = P(void *, 1); if (o) *o = NULL; if (arg(c, 2)) return 0x80040110u; if (!ds_known(P(Guid, 0))) return DSERR(120); const u32 r = ds_make(iid, o); if (!r) ((Ds *)((Face *)*o)->own)->ready = true; return r; }
F(DirectSoundCreate) { return ds_open_api(c, &IID_IDirectSound); }
F(DirectSoundCreate8) { return ds_open_api(c, &IID_IDirectSound8); }
static u64 ds_list(Cpu *c, bool wide, bool in) {
    const u64 fn = arg(c, 0), ctx = arg(c, 1); u16 name[64], id[80];
    if (!fn) return E_INVALIDARG;
    for (int i = 0; i < 2; i++) {
        const char *n = i ? device_name[in] : in ? "Primary Sound Capture Driver" : "Primary Sound Driver", *m = i ? device_id[in] : "";
        a2w(n, -1, name, 64); a2w(m, -1, id, 80);
        const u64 a[4] = { i ? (u64)(in ? &DS_DEVICE_IN : &DS_DEVICE) : 0, wide ? (u64)name : (u64)n, wide ? (u64)id : (u64)m, ctx };
        if (!(u32)guest_call(c, fn, 4, a)) break;
    }
    return S_OK;
}
F(DirectSoundEnumerateA) { return ds_list(c, false, false); }
F(DirectSoundEnumerateW) { return ds_list(c, true, false); }
F(DirectSoundCaptureEnumerateA) { return arg(c, 0) ? S_OK : E_INVALIDARG; } // chưa thu được: danh sách rỗng
F(DirectSoundCaptureEnumerateW) { return arg(c, 0) ? S_OK : E_INVALIDARG; }
F(DirectSoundCaptureCreate) { if (P(u64, 1)) *P(u64, 1) = 0; return DSERR(120); }
F(DirectSoundFullDuplexCreate) { return DSERR(120); }
F(GetDeviceID) { const Guid *g = P(Guid, 0); if (!g || !P(Guid, 1)) return E_INVALIDARG; *P(Guid, 1) = (g->a & ~3u) == 0xdef00000 ? (g->a & 1 ? DS_DEVICE_IN : DS_DEVICE) : *g; return S_OK; }

// ======== phát từng khối (snd_wave_*) ========
// Hàng đợi không khoá, mỗi đầu một chủ: bên gọi nối vào tail, luồng trộn đi theo cur, luồng trả khối đi theo ret. Nút chỉ được giải phóng khi cả ba đã qua.
typedef struct Block { struct Block *_Atomic next; _Atomic bool finished; float *pcm; u32 frames, bytes, at; _Atomic u32 plays; void *tag; } Block;
struct SndWave {
    SndFormat f; u8 *wfx; SndVoice *v; double ratio; float l, r;
    Block *tail, *cur, *ret; bool paused;
    SndWaveDone done; void *who;
    pthread_mutex_t mu; pthread_cond_t cv; _Atomic u32 kick; _Atomic bool closing; bool alive, orphan, telling; pthread_t thread;
};
static int wave_fill(void *who, float *out, int n, int rate, int ch) {
    SndWave *w = who; int done = 0; (void)rate;
    while (done < n) {
        Block *b = atomic_load_explicit(&w->cur->next, memory_order_acquire);
        if (!b) break;
        const u32 k = MIN((u32)(n - done), b->frames - b->at);
        memcpy(out + done * ch, b->pcm + (size_t)b->at * (size_t)ch, sizeof(float) * k * (size_t)ch);
        done += (int)k; b->at += k;
        if (b->at < b->frames) break;
        u32 left = atomic_load(&b->plays);
        if (left > 1) { if (left != ~0u) atomic_compare_exchange_strong(&b->plays, &left, left - 1); b->at = 0; continue; }
        w->cur = b;
        atomic_store_explicit(&b->finished, true, memory_order_release);
        futex_kick(&w->kick);
    }
    return done;
}
static bool on_wave(const SndWave *w) { return w->alive && pthread_equal(pthread_self(), w->thread); }
static void wave_free(SndWave *w) {
    for (Block *b = w->ret, *n; b; b = n) { n = atomic_load(&b->next); free(b->pcm); free(b); }
    pthread_mutex_destroy(&w->mu); pthread_cond_destroy(&w->cv);
    free(w->wfx); free(w);
}
static void wave_main(void *arg) { // gọi done theo đúng thứ tự
    SndWave *w = arg;
    LOCK(w->mu); w->thread = pthread_self(); w->alive = true; UNLOCK(w->mu);
    for (;;) {
        const u32 k = atomic_load(&w->kick);
        Block *b = atomic_load_explicit(&w->ret->next, memory_order_acquire);
        if (b && atomic_load_explicit(&b->finished, memory_order_acquire)) {
            void *tag = b->tag;
            free(b->pcm); b->pcm = NULL;
            LOCK(w->mu); free(w->ret); w->ret = b; w->telling = true; UNLOCK(w->mu); // trước khi báo: thấy WHDR_DONE là chương trình được phép đóng ngay
            if (w->done) w->done(w->who, tag);
            LOCK(w->mu); w->telling = false; pthread_cond_broadcast(&w->cv); UNLOCK(w->mu);
            continue;
        }
        if (atomic_load(&w->closing) && !b) break;
        futex_sleep(&w->kick, k, 100000000);
    }
    LOCK(w->mu); w->alive = false; const bool orphan = w->orphan; pthread_cond_broadcast(&w->cv); UNLOCK(w->mu);
    if (orphan) wave_free(w);
}
static bool wave_voice(SndWave *w) { // mở nguồn mới, vị trí về 0
    SndVoice *v = snd_open(wave_fill, w, (int)w->f.rate, w->f.ch);
    if (!v) return false;
    snd_count_underruns(v, false); snd_volume(v, w->l, w->r); snd_rate(v, w->f.rate * w->ratio);
    w->v = v;
    if (!w->paused) snd_start(v);
    return true;
}
u32 snd_wave_open(SndWave **out, const void *wfx, SndWaveDone done, void *who) {
    SndFormat f; const u8 *p = wfx;
    if (!snd_format(&f, p)) return 32;
    if (!out) return 0;
    SndWave *w = calloc(1, sizeof *w);
    if (!w) return 7;
    const size_t n = f.tag == 1 && p[0] == 1 && !p[1] ? 16 : 18 + (size_t)(u16)rd32(p + 16);
    w->wfx = calloc(1, n + 4); w->tail = w->cur = w->ret = calloc(1, sizeof(Block));
    w->l = w->r = 1; w->ratio = 1; w->done = done; w->who = who;
    pthread_mutex_init(&w->mu, NULL); cond_mono(&w->cv);
    if (!w->wfx || !w->ret) { wave_free(w); return 7; }
    memcpy(w->wfx, p, n); snd_format(&w->f, w->wfx);
    w->alive = true;
    if (!wave_voice(w)) { wave_free(w); return 7; }
    if (!thread_start_host(wave_main, w)) { snd_close(w->v); wave_free(w); return 7; }
    *out = w;
    return 0;
}
u32 snd_wave_write(SndWave *w, const void *data, u32 bytes, u32 plays, void *tag) {
    const SndFormat *f = &w->f; const u8 *p = data;
    const u32 frames = f->tag == 2 ? (bytes + f->align - 1) / f->align * f->block : bytes / f->align;
    Block *b = calloc(1, sizeof *b);
    if (!b || !(b->pcm = malloc(sizeof(float) * f->ch * ((size_t)frames + f->block + 1)))) { free(b); return 7; }
    if (f->tag != 2) { snd_decode(f, p, b->pcm, (int)frames); b->frames = frames; }
    else for (u32 at = 0; at < bytes; at += f->align) b->frames += (u32)snd_adpcm(f, p + at, MIN(bytes - at, f->align), b->pcm + (size_t)b->frames * f->ch);
    b->bytes = bytes; b->tag = tag; atomic_init(&b->plays, b->frames && plays ? plays : 1);
    atomic_store_explicit(&w->tail->next, b, memory_order_release); w->tail = b;
    return 0;
}
void snd_wave_pause(SndWave *w, bool on) { w->paused = on; if (on) snd_stop(w->v); else snd_start(w->v); }
void snd_wave_reset(SndWave *w) {
    snd_close(w->v); w->v = NULL;                       // từ đây luồng trộn không còn đụng vào hàng đợi
    for (Block *b = atomic_load(&w->cur->next); b; b = atomic_load(&b->next)) { w->cur = b; atomic_store(&b->finished, true); }
    futex_kick(&w->kick);
    if (!on_wave(w)) { LOCK(w->mu); while (w->alive && (w->ret != w->cur || w->telling)) cond_wait_ms(&w->cv, &w->mu, 100); UNLOCK(w->mu); }
    w->paused = false;
    if (!wave_voice(w)) die("hết bộ nhớ cho tiếng");
}
void snd_wave_break(SndWave *w) { Block *b = atomic_load(&w->cur->next); if (b) atomic_store(&b->plays, 1); }
void snd_wave_volume(SndWave *w, u32 lr) { w->l = (float)(lr & 0xffff) / 65535; w->r = (float)(lr >> 16) / 65535; snd_volume(w->v, w->l, w->r); }
void snd_wave_speed(SndWave *w, double ratio) { w->ratio = ratio; snd_rate(w->v, w->f.rate * ratio); }
u64 snd_wave_bytes(SndWave *w) { const u64 n = (u64)snd_pos(w->v); return n / w->f.block * w->f.align; }
bool snd_wave_busy(SndWave *w) { LOCK(w->mu); const bool b = w->ret != w->tail; UNLOCK(w->mu); return b; }
void snd_wave_close(SndWave *w) {
    snd_close(w->v); w->v = NULL;
    for (Block *b = atomic_load(&w->cur->next); b; b = atomic_load(&b->next)) { w->cur = b; atomic_store(&b->finished, true); }
    LOCK(w->mu);
    atomic_store(&w->closing, true); futex_kick(&w->kick);
    if (on_wave(w)) { w->orphan = true; UNLOCK(w->mu); return; }
    while (w->alive) cond_wait_ms(&w->cv, &w->mu, 100);
    UNLOCK(w->mu);
    wave_free(w);
}

// ======== winmm: waveOut, PlaySound ========
typedef struct { u64 data; u32 bytes, recorded; u64 user; u32 flags, loops; u64 next, reserved; } WaveHdr; // WAVEHDR
_Static_assert(sizeof(WaveHdr) == 48, "WAVEHDR");
enum { WHDR_DONE = 1, WHDR_PREPARED = 2, WHDR_BEGIN = 4, WHDR_END = 8, WHDR_INQUEUE = 16, WAVES = 32, WAVE_HANDLE = 0x80001 };
typedef struct { bool used; SndWave *w; u32 flags, volume, avg, align, rate; u64 cb, inst; } WaveOut;
static WaveOut outs[WAVES]; static pthread_mutex_t wo_mu = PTHREAD_MUTEX_INITIALIZER;
static WaveOut *wo_get(u64 h) { const u32 i = (u32)h - WAVE_HANDLE; return i < WAVES && outs[i].used && outs[i].w ? &outs[i] : NULL; }
// DCB_TYPEMASK lives in bits 0..2 for DriverCallback, 16..18 for waveOut.
// Keep callback arguments pointer-sized and avoid guest re-entry for local notifications.
static bool mm_dispatch(Cpu *c, u64 cb, u32 flags, u64 h, u32 msg, u64 inst, u64 p1, u64 p2) {
    if (!cb) return false;
    switch (flags & 7u) {
    case 1: case 2: {
        // Let user32 handle HWND_BROADCAST and create the current thread's queue.
        const bool window = (flags & 7u) == 1;
        if (window && cb != 0xffff) return gui_post(cb, msg, h, p1);
        if (!window && (u32)cb != self->id) return gui_post_thread((u32)cb, msg, h, p1);
        const u64 args[4] = { cb, msg, h, p1 };
        return (u32)api_call("user32", window ? "PostMessageW" : "PostThreadMessageW", 4, args) != 0;
    }
    case 3: {                                                  // DCB_FUNCTION
        const u64 args[5] = { h, msg, inst, p1, p2 };
        guest_call(c, cb, 5, args);
        return true;
    }
    case 5: {                                                  // DCB_EVENT
        Obj *e = completion_event_get(cb);
        if (!e) return false;
        completion_event_set(e);
        obj_put(e);
        return true;
    }
    default: return false;
    }
}
F(DriverCallback) { return mm_dispatch(c, arg(c, 0), U32(1), arg(c, 2), U32(3), arg(c, 4), arg(c, 5), arg(c, 6)); }
static void wo_tell(const WaveOut *o, u32 msg, u64 hdr) {
    if (o->cb) mm_dispatch(&self->cpu, o->cb, o->flags >> 16, WAVE_HANDLE + (u64)(o - outs), msg, o->inst, hdr, 0);
}
static void wo_done(void *who, void *tag) { WaveHdr *h = tag; h->flags = (h->flags & ~(u32)WHDR_INQUEUE) | WHDR_DONE; wo_tell(who, 0x3bd, (u64)tag); } // WOM_DONE
F(waveOutOpen) { // (*handle, thiết bị, WAVEFORMATEX, callback, dữ liệu, cờ)
    u64 *out = P(u64, 0); const u8 *f = P(u8, 2); const u32 flags = U32(5); const u64 cb = arg(c, 3), inst = arg(c, 4);
    if (!f) return 11;
    if (U32(1) != ~0u && U32(1)) return 2;                               // MMSYSERR_BADDEVICEID
    if (flags & 1) return snd_wave_open(NULL, f, NULL, NULL);            // WAVE_FORMAT_QUERY
    if (!out) return 11;
    LOCK(wo_mu);
    WaveOut *o = NULL;
    for (int i = 0; i < WAVES && !o; i++) if (!outs[i].used) o = &outs[i];
    if (o) *o = (WaveOut){ .used = true, .flags = flags, .volume = ~0u, .avg = rd32(f + 8), .align = (u16)rd32(f + 12), .rate = rd32(f + 4), .cb = cb, .inst = inst };
    UNLOCK(wo_mu);
    if (!o) return 4;
    const u32 r = snd_wave_open(&o->w, f, wo_done, o);
    if (r) { o->used = false; return r; }
    *out = WAVE_HANDLE + (u64)(o - outs);
    wo_tell(o, 0x3bb, 0);                                                // WOM_OPEN
    return 0;
}
F(waveOutPrepareHeader) { WaveHdr *h = P(WaveHdr, 1); if (!wo_get(arg(c, 0))) return 5; if (!h || U32(2) < 32) return 11; h->flags = (h->flags & ~(u32)WHDR_DONE) | WHDR_PREPARED; return 0; }
F(waveOutUnprepareHeader) { WaveHdr *h = P(WaveHdr, 1); if (!wo_get(arg(c, 0))) return 5; if (!h) return 11; if (h->flags & WHDR_INQUEUE) return 33; h->flags &= ~(u32)WHDR_PREPARED; return 0; }
F(waveOutWrite) {
    WaveOut *o = wo_get(arg(c, 0)); WaveHdr *h = P(WaveHdr, 1);
    if (!o) return 5;
    if (!h || !h->data) return 11;
    if (!(h->flags & WHDR_PREPARED)) return 34;
    if (h->flags & WHDR_INQUEUE) return 33;
    h->flags = (h->flags & ~(u32)WHDR_DONE) | WHDR_INQUEUE;
    LOCK(wo_mu);                                                         // hai luồng cùng ghi vào một waveOut
    const u32 r = snd_wave_write(o->w, (const void *)h->data, h->bytes, (h->flags & 12) == 12 ? h->loops : 1, h);
    UNLOCK(wo_mu);
    if (r) h->flags &= ~(u32)WHDR_INQUEUE;
    return r;
}
F(waveOutPause) { WaveOut *o = wo_get(arg(c, 0)); if (!o) return 5; snd_wave_pause(o->w, true); return 0; }
F(waveOutRestart) { WaveOut *o = wo_get(arg(c, 0)); if (!o) return 5; snd_wave_pause(o->w, false); return 0; }
F(waveOutReset) { WaveOut *o = wo_get(arg(c, 0)); if (!o) return 5; snd_wave_reset(o->w); return 0; }
F(waveOutBreakLoop) { WaveOut *o = wo_get(arg(c, 0)); if (!o) return 5; snd_wave_break(o->w); return 0; }
F(waveOutClose) {
    WaveOut *o = wo_get(arg(c, 0));
    if (!o) return 5;
    if (snd_wave_busy(o->w)) return 33;
    SndWave *w = o->w; o->w = NULL;
    snd_wave_close(w);
    wo_tell(o, 0x3bc, 0);                                                // WOM_CLOSE
    o->used = false;
    return 0;
}
F(waveOutGetPosition) { // MMTIME: loại, rồi hợp
    WaveOut *o = wo_get(arg(c, 0)); u32 *t = P(u32, 1);
    if (!o) return 5;
    if (!t) return 11;
    const u64 b = snd_wave_bytes(o->w);
    if (t[0] == 1 && o->avg) t[1] = (u32)(b * 1000 / o->avg); else if (t[0] == 2 && o->align) t[1] = (u32)(b / o->align); else { t[0] = 4; t[1] = (u32)b; }
    return 0;
}
F(waveOutGetVolume) { const WaveOut *o = wo_get(arg(c, 0)); if (!P(u32, 1)) return 11; if (!o && U32(0) && U32(0) != ~0u) return 2; *P(u32, 1) = o ? o->volume : ~0u; return 0; }
F(waveOutSetVolume) { WaveOut *o = wo_get(arg(c, 0)); if (o) { o->volume = U32(1); snd_wave_volume(o->w, U32(1)); } return 0; }
F(waveOutSetPlaybackRate) { WaveOut *o = wo_get(arg(c, 0)); if (!o) return 5; if (!U32(1)) return 11; snd_wave_speed(o->w, U32(1) / 65536.); return 0; }
F(waveOutSetPitch) { return wo_get(arg(c, 0)) ? 8 : 5; }                                         // MMSYSERR_NOTSUPPORTED
F(waveOutGetPitch) { if (!P(u32, 1)) return 11; return wo_get(arg(c, 0)) ? 8 : 5; }
F(waveOutGetPlaybackRate) { WaveOut *o = wo_get(arg(c, 0)); if (!o) return 5; if (!P(u32, 1)) return 11; *P(u32, 1) = (u32)(o->w->ratio * 65536); return 0; }
F(waveOutGetNumDevs) { return 1; }
F(waveOutGetID) { if (!wo_get(arg(c, 0))) return 5; if (!P(u32, 1)) return 11; *P(u32, 1) = 0; return 0; }
F(waveOutMessage) { if (U32(0) && U32(0) != ~0u && !wo_get(arg(c, 0))) return 2; return 8; }
static u64 wo_caps(Cpu *c, bool wide) { // WAVEOUTCAPS
    u8 b[84] = { 1, 0, 1, 0, 0, 10 }; const u32 formats = 0xfffff; const size_t tail = 8 + (wide ? 64 : 32); // hãng, sản phẩm, phiên bản, tên, định dạng, số kênh, khả năng
    if (U32(0) != ~0u && U32(0) && !wo_get(arg(c, 0))) return 2;
    if (!P(u8, 1)) return 11;
    if (wide) a2w("Speakers (Vigil Audio)", -1, (u16 *)(b + 8), 32); else strcpy((char *)b + 8, "Speakers (Vigil Audio)");
    memcpy(b + tail, &formats, 4); b[tail + 4] = 2; b[tail + 8] = 0x2e;  // có âm lượng, từng kênh, đổi tốc độ, đếm mẫu chính xác
    memcpy(P(u8, 1), b, MIN(U32(2), (u32)tail + 12));
    return 0;
}
F(waveOutGetDevCapsA) { return wo_caps(c, false); }
F(waveOutGetDevCapsW) { return wo_caps(c, true); }
static u32 mm_error_text(Cpu *c, bool wide, bool midi) {
    static const char *const common[] = {
        "The specified command was carried out.",
        "Undefined external error.",
        "A device ID has been used that is out of range for your system.",
        "The driver was not enabled.",
        "The specified device is already in use.  Wait until it is free, and then try again.",
        "The specified device handle is invalid.",
        "There is no driver installed on your system.",
        "There is not enough memory available for this task.  Quit one or more applications to increase available memory, and then try again.",
        "This function is not supported.  Use the Capabilities function to determine which functions and messages the driver supports.",
        "An error number was specified that is not defined in the system.",
        "An invalid flag was passed to a system function.",
        "An invalid parameter was passed to a system function.",
        "Handle being used simultaneously on another thread (eg callback).",
        "Specified alias not found in WIN.INI.",
        "The registry database is corrupt.",
        "The specified registry key was not found.",
        "The registry could not be opened or could not be read.",
        "The registry could not be written to.",
        "The specified registry key could not be deleted.",
        "The specified registry key value could not be found.",
        "The driver did not generate a valid OPEN callback.",
    };
    static const char *const wave_errors[] = {
        "The specified format is not supported or cannot be translated.  Use the Capabilities function to determine the supported formats.",
        "Cannot perform this operation while media data is still playing.  Reset the device, or wait until the data is finished playing.",
        "The wave header was not prepared.  Use the Prepare function to prepare the header, and then try again.",
        "Cannot open the device without using the WAVE_ALLOWSYNC flag.  Use the flag, and then try again.",
    };
    static const char *const midi_errors[] = {
        "The MIDI header was not prepared.  Use the Prepare function to prepare the header, and then try again.",
        "Cannot perform this operation while media data is still playing.  Reset the device, or wait until the data is finished playing.",
        "A MIDI map was not found.  There may be a problem with the driver, or the MIDIMAP.CFG file may be corrupt or missing.",
        "The port is transmitting data to the device.  Wait until the data has been transmitted, and then try again.",
        "The current MIDI Mapper setup refers to a MIDI device that is not installed on the system.  Use MIDI Mapper to edit the setup.",
        "The current MIDI setup is damaged.  Copy the original MIDIMAP.CFG file to the Windows SYSTEM directory, and then try again.",
        "A MIDI call was made which is invalid with the current open mode. Reopen the device with the correct mode.",
        "Driver condition - do not callback this input event",
    };
    const u32 code = U32(0), cap = U32(2);
    if (!cap) return 0;
    if (!arg(c, 1)) return 11;
    const char *msg = NULL;
    if (code <= 20) msg = common[code];
    // Code 21 is in the system range but has no string. A NUL-only buffer skips lookup.
    else if (code == 21 && cap == 1) msg = "";
    else if (midi && code >= 64 && code <= 71) msg = midi_errors[code - 64];
    else if (!midi && code >= 32 && code <= 35) msg = wave_errors[code - 32];
    size_t n = msg ? strlen(msg) : 0;
    if (n >= cap) n = cap - 1;
    if (wide) {
        u16 *out = P(u16, 1);
        for (size_t i = 0; i < n; i++) out[i] = (u8)msg[i];
        out[n] = 0;
    } else {
        char *out = P(char, 1);
        if (n) memcpy(out, msg, n);
        out[n] = 0;
    }
    return msg ? 0 : 9; // MMSYSERR_BADERRNUM
}
F(midiInGetErrorTextA) { return mm_error_text(c, false, true); }
F(midiInGetErrorTextW) { return mm_error_text(c, true, true); }
F(midiOutGetErrorTextA) { return mm_error_text(c, false, true); }
F(midiOutGetErrorTextW) { return mm_error_text(c, true, true); }
F(waveInGetErrorTextA) { return mm_error_text(c, false, false); }
F(waveInGetErrorTextW) { return mm_error_text(c, true, false); }
F(waveOutGetErrorTextA) { return mm_error_text(c, false, false); }
F(waveOutGetErrorTextW) { return mm_error_text(c, true, false); }

// Mỗi lúc chỉ có một tiếng PlaySound
static pthread_mutex_t ps_mu = PTHREAD_MUTEX_INITIALIZER; static SndWave *ps_wave;
static void ps_stop(void) { LOCK(ps_mu); SndWave *w = ps_wave; ps_wave = NULL; UNLOCK(ps_mu); if (w) snd_wave_close(w); }
static bool wav_find(const u8 *p, size_t n, const u8 **fmt, const u8 **data, u32 *bytes) {
    *fmt = *data = NULL;
    if (n < 12 || memcmp(p, "RIFF", 4) || memcmp(p + 8, "WAVE", 4)) return false;
    for (size_t at = 12; at + 8 <= n;) {
        const size_t k = rd32(p + at + 4), left = n - at - 8;
        if (!memcmp(p + at, "fmt ", 4) && k >= 16 && k <= left) *fmt = p + at + 8;
        if (!memcmp(p + at, "data", 4)) { *data = p + at + 8; *bytes = (u32)MIN(k, left); break; }
        if (k > left) break;
        at += 8 + k + (k & 1);
    }
    return *fmt && *data;
}
static u64 play_sound(Cpu *c, bool wide, u64 module, u32 flags) {
    const u64 name = arg(c, 0);
    char text[1024], host[4096]; u8 *file = NULL; const u8 *p = NULL, *fmt, *data; size_t n = 0; u32 bytes;
    if (flags & 0x10) { LOCK(ps_mu); const bool busy = ps_wave && snd_wave_busy(ps_wave); UNLOCK(ps_mu); if (busy) return 0; } // SND_NOSTOP
    ps_stop();
    if (!name || flags & 0x40) return 1;                                 // SND_PURGE
    if ((flags & 0x40004) == 0x40004) {                                  // SND_RESOURCE
        const u16 type[] = { 'W', 'A', 'V', 'E', 0 };
        u16 w[256]; if (!wide && name > 0xffff) a2w((const char *)name, -1, w, 256);
        u64 a[3] = { module, !wide && name > 0xffff ? (u64)w : name, (u64)type }; const u64 r = api_call("kernel32", "FindResourceW", 3, a), b[2] = { module, r };
        if (r) { n = (u32)api_call("kernel32", "SizeofResource", 2, b); const u64 g = api_call("kernel32", "LoadResource", 2, b); p = (const u8 *)api_call("kernel32", "LockResource", 1, &g); }
    } else if (flags & 4) { p = (const u8 *)name; n = (size_t)rd32(p + 4) + 8; } // SND_MEMORY
    else {
        if (wide) w2a((const u16 *)name, -1, text, sizeof text - 4); else snprintf(text, sizeof text - 4, "%s", (const char *)name);
        bool ok = path_host(text, host, sizeof host) && !access(host, R_OK);
        if (!ok && !strrchr(text, '.')) { strcat(text, ".wav"); ok = path_host(text, host, sizeof host) && !access(host, R_OK); }
        FILE *f = ok ? fopen(host, "rb") : NULL;
        if (f) { fseek(f, 0, SEEK_END); const long k = ftell(f); rewind(f); if (k > 0 && k < 1 << 29 && (file = malloc((size_t)k))) n = fread(file, 1, (size_t)k, f); fclose(f); p = file; }
    }
    SndWave *w = NULL;
    const bool ok = p && wav_find(p, n, &fmt, &data, &bytes) && !snd_wave_open(&w, fmt, NULL, NULL) && !snd_wave_write(w, data, bytes, flags & 8 && flags & 1 ? ~0u : 1, NULL);
    free(file);
    if (!ok) { if (w) snd_wave_close(w); log_api("PlaySound: không có hay không đọc được tiếng này"); return 0; } // tiếng mặc định của Windows cũng không có
    if (flags & 1) { LOCK(ps_mu); SndWave *old = ps_wave; ps_wave = w; UNLOCK(ps_mu); if (old) snd_wave_close(old); }
    else { while (snd_wave_busy(w)) usleep(5000); snd_wave_close(w); }
    return 1;
}
F(PlaySoundA) { return play_sound(c, false, arg(c, 1), U32(2)); }
F(PlaySoundW) { return play_sound(c, true, arg(c, 1), U32(2)); }
F(sndPlaySoundA) { return play_sound(c, false, 0, U32(1)); }
F(sndPlaySoundW) { return play_sound(c, true, 0, U32(1)); }

// ======== bảng ========
F(DllGetClassObject) { const u64 a[5] = { arg(c, 0), 1, 0, arg(c, 1), arg(c, 2) }; return api_call("ole32", "CoGetClassObject", 5, a); } // chương trình tự nạp DLL rồi xin xưởng lớp
F(DllCanUnloadNow) { return S_FALSE; }
__attribute__((constructor)) static void snd_classes(void) { // CoCreateInstance tìm thấy các lớp này mà không cần registry
    static const Guid older[3] = { { 0x03219e78, 0x5bc3, 0x44d1, { 0xb9, 0x2e, 0xf6, 0x3d, 0x89, 0xcc, 0x65, 0x26 } }, { 0x4c9b6dde, 0x6809, 0x46e6, { 0xa2, 0x78, 0x9b, 0x6a, 0x97, 0x58, 0x86, 0x70 } }, { 0x3eda9b49, 0x2085, 0x498b, { 0x9b, 0xb2, 0x39, 0xa6, 0x77, 0x84, 0x93, 0xde } } };
    com_register(&CLSID_MMDeviceEnumerator, enumerator_create);
    com_register(&CLSID_XAudio27, xaudio27_create); com_register(&CLSID_XAudio27Debug, xaudio27_create);
    for (int i = 0; i < 3; i++) com_register(&older[i], xaudio27_create); // 2.4, 2.5, 2.6: cùng bảng hàm với 2.7
    com_register(&CLSID_DirectSound, ds_make); com_register(&CLSID_DirectSound8, ds_make);
}
#define A(dll, n) { dll, #n, f_##n, NULL },
#define X3D(dll) A(dll, X3DAudioInitialize) A(dll, X3DAudioCalculate)
#define XAPOFX(dll) A(dll, CreateFX)
#define XA2(dll, make) { dll, "XAudio2Create", make, NULL }, A(dll, CreateAudioReverb) A(dll, CreateAudioVolumeMeter) { dll, "CreateFX", f_CreateFX8, NULL }, X3D(dll)
#define COM(dll) A(dll, DllGetClassObject) A(dll, DllCanUnloadNow)
#define AV(n) A("kernel32", n) A("avrt", n)
#define W(n) A("winmm", n)
const Api api_snd[] = {
    A("mmdevapi", ActivateAudioInterfaceAsync) COM("mmdevapi") COM("dsound") COM("xaudio2_4") COM("xaudio2_5") COM("xaudio2_6") COM("xaudio2_7")
    XA2("xaudio2_8", f_XAudio2Create8) XA2("xaudio2_9", f_XAudio2Create9) XA2("xaudio2_9redist", f_XAudio2Create9) { "xaudio2_9", "XAudio2CreateWithVersionInfo", f_XAudio2Create9, NULL }, { "xaudio2_9redist", "XAudio2CreateWithVersionInfo", f_XAudio2Create9, NULL },
    X3D("x3daudio1_3") X3D("x3daudio1_4") X3D("x3daudio1_5") X3D("x3daudio1_6") X3D("x3daudio1_7") XAPOFX("xapofx1_1") XAPOFX("xapofx1_2") XAPOFX("xapofx1_3") XAPOFX("xapofx1_4") XAPOFX("xapofx1_5")
    A("dsound", DirectSoundCreate) A("dsound", DirectSoundCreate8) A("dsound", DirectSoundEnumerateA) A("dsound", DirectSoundEnumerateW) A("dsound", DirectSoundCaptureCreate) { "dsound", "DirectSoundCaptureCreate8", f_DirectSoundCaptureCreate, NULL },
    A("dsound", DirectSoundCaptureEnumerateA) A("dsound", DirectSoundCaptureEnumerateW) A("dsound", DirectSoundFullDuplexCreate) A("dsound", GetDeviceID)
    AV(AvSetMmThreadCharacteristicsA) AV(AvSetMmThreadCharacteristicsW) AV(AvSetMmMaxThreadCharacteristicsA) AV(AvSetMmMaxThreadCharacteristicsW) AV(AvRevertMmThreadCharacteristics) AV(AvSetMmThreadPriority) AV(AvQuerySystemResponsiveness)
    W(waveOutOpen) W(waveOutPrepareHeader) W(waveOutUnprepareHeader) W(waveOutWrite) W(waveOutPause) W(waveOutRestart) W(waveOutReset) W(waveOutBreakLoop) W(waveOutClose) W(waveOutGetPosition) W(waveOutGetVolume) W(waveOutSetVolume)
    W(DriverCallback) W(waveInGetErrorTextA) W(waveInGetErrorTextW)
    W(midiInGetErrorTextA) W(midiInGetErrorTextW) W(midiOutGetErrorTextA) W(midiOutGetErrorTextW)
    W(waveOutSetPlaybackRate) W(waveOutGetPlaybackRate) W(waveOutSetPitch) W(waveOutGetPitch) W(waveOutGetNumDevs) W(waveOutGetID) W(waveOutMessage) W(waveOutGetDevCapsA) W(waveOutGetDevCapsW) W(waveOutGetErrorTextA) W(waveOutGetErrorTextW)
    W(PlaySoundA) W(PlaySoundW) { "winmm", "PlaySound", f_PlaySoundA, NULL }, W(sndPlaySoundA) W(sndPlaySoundW)
    { NULL, NULL, NULL, NULL }
};
