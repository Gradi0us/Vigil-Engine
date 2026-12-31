// DirectInput 8 và các bản cũ (dinput8.dll, dinput.dll), phần tối thiểu của hid.dll.
// Bàn phím và chuột nhận đúng sự kiện mà nt_user.c nhận (dinput_tap); tay cầm hỏi screen_pad_read rồi tự so với lần trước.
#define GUI_INTERNAL
#include "nt_ext.h"
#include "toi_uu.h"
#include "tap.h"
#include <stddef.h>
#include <time.h>

#define F(n) static u64 f_##n(__attribute__((unused)) Cpu *c)
#define COUNT(a) (int)(sizeof(a) / sizeof(*(a)))
enum { DI_OK = 0, DI_NOEFFECT = 1, DI_OVERFLOW = 1, DI_NOTATTACHED = 1, DI_POLLED = 2 };
#define E_NOTIMPL 0x80004001u
#define E_NOINTERFACE 0x80004002u
#define E_POINTER 0x80004003u
#define E_OUTOFMEMORY 0x8007000Eu
#define E_INVALIDARG 0x80070057u
#define E_ACQUIRED 0x800700AAu
#define E_NOTACQUIRED 0x8007000Cu
#define E_INPUTLOST 0x8007001Eu
#define E_NOTFOUND 0x80070002u
#define E_NOTBUFFERED 0x80040207u
#define E_UNSUPPORTED 0x80004001u
#define E_NOTREG 0x80040154u
#define E_VERSION 0x8007047Eu
#define E_EFFECTPLAYING 0x80040208u
#define E_MOREDATA 0x80040202u
#define E_NOAGG 0x80040110u

// ---- mã nhận dạng: cả họ chỉ khác số đầu ----
#define DIG(a) { a, 0xc9f3, 0x11cf, { 0xbf, 0xc7, 0x44, 0x45, 0x53, 0x54, 0, 0 } }   // trục, nút
#define DEVG(a) { a, 0xd5a0, 0x11cf, { 0xbf, 0xc7, 0x44, 0x45, 0x53, 0x54, 0, 0 } }  // thiết bị
#define FXG(a) { a, 0x8e33, 0x11d0, { 0x9a, 0xd0, 0, 0xa0, 0xc9, 0xa0, 0x6e, 0x35 } } // hiệu ứng rung
static const Guid g_x = DIG(0xa36d02e0), g_y = DIG(0xa36d02e1), g_z = DIG(0xa36d02e2), g_rx = DIG(0xa36d02f4), g_ry = DIG(0xa36d02f5),
                  g_button = DIG(0xa36d02f0), g_pov = DIG(0xa36d02f2), g_key = { 0x55728220, 0xd33c, 0x11cf, { 0xbf, 0xc7, 0x44, 0x45, 0x53, 0x54, 0, 0 } };
static const Guid g_product_pad = { 0x028e045e, 0, 0, { 0, 0, 'P', 'I', 'D', 'V', 'I', 'D' } }; // số hiệu tay cầm Xbox 360: game có sẵn bảng nút cho nó
static const Guid iid_unknown = { 0, 0, 0, { 0xc0, 0, 0, 0, 0, 0, 0, 0x46 } };
static const Guid iid_effect = { 0xe7e1f7c0, 0x88d2, 0x11d0, { 0x9a, 0xd0, 0, 0xa0, 0xc9, 0xa0, 0x6e, 0x35 } };
typedef struct { Guid g; u8 wide, ver; } Face;
#define T1 { 0xbf, 0xc7, 0x44, 0x45, 0x53, 0x54, 0, 0 }
#define T7 { 0x8e, 0x9d, 0, 0xc0, 0x4f, 0x68, 0x44, 0xae }
static const Face di_faces[] = {
    { { 0x89521360, 0xaa8a, 0x11cf, T1 }, 0, 1 }, { { 0x89521361, 0xaa8a, 0x11cf, T1 }, 1, 1 }, { { 0x5944e662, 0xaa8a, 0x11cf, T1 }, 0, 2 }, { { 0x5944e663, 0xaa8a, 0x11cf, T1 }, 1, 2 },
    { { 0x9a4cb684, 0x236d, 0x11d3, T7 }, 0, 7 }, { { 0x9a4cb685, 0x236d, 0x11d3, T7 }, 1, 7 },
    { { 0xbf798030, 0x483a, 0x4da2, { 0xaa, 0x99, 0x5d, 0x64, 0xed, 0x36, 0x97, 0 } }, 0, 8 }, { { 0xbf798031, 0x483a, 0x4da2, { 0xaa, 0x99, 0x5d, 0x64, 0xed, 0x36, 0x97, 0 } }, 1, 8 } };
static const Face dev_faces[] = {
    { { 0x5944e680, 0xc92e, 0x11cf, T1 }, 0, 1 }, { { 0x5944e681, 0xc92e, 0x11cf, T1 }, 1, 1 }, { { 0x5944e682, 0xc92e, 0x11cf, T1 }, 0, 2 }, { { 0x5944e683, 0xc92e, 0x11cf, T1 }, 1, 2 },
    { { 0x57d7c6bc, 0x2356, 0x11d3, T7 }, 0, 7 }, { { 0x57d7c6bd, 0x2356, 0x11d3, T7 }, 1, 7 },
    { { 0x54d41080, 0xdc15, 0x4833, { 0xa4, 0x1b, 0x74, 0x8f, 0x73, 0xa3, 0x81, 0x79 } }, 0, 8 }, { { 0x54d41081, 0xdc15, 0x4833, { 0xa4, 0x1b, 0x74, 0x8f, 0x73, 0xa3, 0x81, 0x79 } }, 1, 8 } };
static const Face *face_of(const Face *f, int n, const Guid *g) { for (int i = 0; i < n; i++) if (guid_eq(&f[i].g, g)) return f + i; return NULL; }

enum { KIND_MOUSE, KIND_KEYBOARD, KIND_PAD };
enum { RELAXIS = 1, ABSAXIS = 2, AXIS = 3, PUSH = 4, BUTTON = 12, POV = 16, NODATA = 0x80, FF_ACTUATOR = 0x01000000, OPTIONAL = 0x80000000u };
typedef struct { const Guid *guid; u32 type; u32 native; const char *name; u16 page, usage; } Object; // type: loại | số thứ tự << 8, như DIDFT_*
#define INST(n) ((u32)(n) << 8)
static const Object mouse_obj[11] = {
    { &g_x, RELAXIS | INST(0), 0, "X-axis", 1, 0x30 }, { &g_y, RELAXIS | INST(1), 4, "Y-axis", 1, 0x31 }, { &g_z, RELAXIS | INST(2), 8, "Wheel", 1, 0x38 },
#define B(i) { &g_button, PUSH | INST(3 + i), 12 + i, "Button " #i, 9, i + 1 }
    B(0), B(1), B(2), B(3), B(4), B(5), B(6), B(7) };
#undef B
static const Object pad_obj[16] = { // như Windows bày tay cầm Xbox 360: hai cò chung trục Z
    { &g_x, ABSAXIS | FF_ACTUATOR | INST(0), 0, "X Axis", 1, 0x30 }, { &g_y, ABSAXIS | FF_ACTUATOR | INST(1), 4, "Y Axis", 1, 0x31 }, { &g_z, ABSAXIS | INST(2), 8, "Z Axis", 1, 0x32 },
    { &g_rx, ABSAXIS | INST(3), 12, "X Rotation", 1, 0x33 }, { &g_ry, ABSAXIS | INST(4), 16, "Y Rotation", 1, 0x34 }, { &g_pov, POV | INST(0), 32, "Hat Switch", 1, 0x39 },
#define B(i) { &g_button, PUSH | INST(i), 48 + i, "Button " #i, 9, i + 1 }
    B(0), B(1), B(2), B(3), B(4), B(5), B(6), B(7), B(8), B(9) };
#undef B
static Object key_obj[256]; static char key_name[256][24]; static int key_n; static u8 key_index[256]; // dựng một lần từ bảng mã quét của nt_user.c
u32 gui_dik(int vk);                                  // nt_user.c: mã DIK_* của một phím ảo, 0 nếu không có
void gui_pump(void);                                  // nt_user.c: lấy sự kiện máy đang chờ, dù chương trình không gọi PeekMessage

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER; // luôn giành sau khoá của nt_gui, và không giữ khi gọi mã Windows
static u32 sequence;

typedef struct { u32 ofs, data, time, seq; u64 app; } Entry; // DIDEVICEOBJECTDATA
typedef struct { i32 lo, hi; u32 dead, sat; } AxisCfg;
typedef struct Device {
    u64 vt[2];                                        // [0] bản ANSI hoặc Unicode đang dùng
    _Atomic int ref;
    struct Device *next;
    u8 kind, ver; int pad;
    const Object *obj; int n;
    bool acquired, abs, lost;
    i32 val[256]; i32 told[256];                      // giá trị hiện tại; trục tương đối: đã cộng dồn, và phần đã báo
    i32 ofs[256];                                     // chỗ trong định dạng của chương trình, -1: không hỏi tới
    u64 app[256];
    AxisCfg cfg[256];
    u32 data_size, coop; bool has_format;
    Entry *buf; u32 cap, head, count; bool overflow;
    u64 event;
    u32 gain, autocenter, packet;
    struct Effect *effects;
} Device;
static Device *devices;                               // đang mở

static void keys_once(void) {
    for (int vk = 1; vk < 256; vk++) {
        const u32 dik = gui_dik(vk);
        if (vk == 0x10 || vk == 0x11 || vk == 0x12 || !dik || dik > 255 || key_index[dik]) continue;
        if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) key_name[key_n][0] = (char)vk;
        else snprintf(key_name[key_n], 24, "Key %02X", vk);
        key_obj[key_n] = (Object){ &g_key, PUSH | INST(dik), dik, key_name[key_n], 7, 0 };
        key_index[dik] = (u8)++key_n;                 // 0: chưa có
    }
}

// ---- dữ liệu đi vào ----
static bool is_axis(const Device *d, int i) { return d->obj[i].type & AXIS; }
static i32 scaled(const Device *d, int i, i32 raw) { // raw: -32768..32767 -> khoảng, vùng chết, bão hòa của chương trình
    const AxisCfg *a = &d->cfg[i];
    const double mid = ((double)a->lo + a->hi) / 2;
    double v = raw < 0 ? raw / 32768. : raw / 32767., m = v < 0 ? -v : v;
    const double dead = a->dead / 10000., sat = a->sat / 10000.;
    if (m <= dead) return (i32)mid;
    m = m >= sat || sat <= dead ? 1 : (m - dead) / (sat - dead);
    v = v < 0 ? mid - m * (mid - a->lo) : mid + m * (a->hi - mid);
    return (i32)(v < 0 ? v - .5 : v + .5);
}
static void record(Device *d, int i, i32 v, u32 time) { // giữ khoá
    if (d->ofs[i] < 0 || !d->cap) return;
    if (d->count == d->cap) { d->overflow = true; return; } // Windows giữ phần cũ và báo tràn
    d->buf[(d->head + d->count++) % d->cap] = (Entry){ (u32)d->ofs[i], (u32)v, time, sequence, d->app[i] };
}
static u32 now32(void) { return (u32)(u64)screen_ms(); }
void dinput_tap(const ScreenEvent *e) {               // nt_user.c gọi cho mọi sự kiện, đang giữ khoá của nó
    if (!devices) return;
    u64 wake[16]; int wakes = 0; const u32 t = now32();
    static Pt last; static bool known; int dx = e->x, dy = e->y;
    pthread_mutex_lock(&lock);
    if (e->type == SE_MOVE) { dx = known ? e->x - last.x : 0; dy = known ? e->y - last.y : 0; last = (Pt){ e->x, e->y }; known = true; }
    sequence++;
    for (Device *d = devices; d; d = d->next) {
        if (!d->acquired) continue;
        bool hit = false;
        if (d->kind == KIND_KEYBOARD && e->type == SE_KEY) {
            const u32 dik = gui_dik(e->key & 255); const int i = dik && dik < 256 ? key_index[dik] - 1 : -1;
            if (i >= 0 && d->val[i] != (e->down ? 0x80 : 0)) d->val[i] = e->down ? 0x80 : 0, record(d, i, d->val[i], t), hit = d->ofs[i] >= 0;
        } else if (d->kind == KIND_MOUSE) {
            if (e->type == SE_MOVE || e->type == SE_RELATIVE) {
                if (dx) d->val[0] += dx, record(d, 0, d->abs ? d->val[0] : dx, t), hit = true;
                if (dy) d->val[1] += dy, record(d, 1, d->abs ? d->val[1] : dy, t), hit = true;
            } else if (e->type == SE_WHEEL) d->val[2] += e->wheel, record(d, 2, d->abs ? d->val[2] : e->wheel, t), hit = true;
            else if (e->type == SE_BUTTON && e->button < 8) { const int i = 3 + e->button; d->val[i] = e->down ? 0x80 : 0; record(d, i, d->val[i], t); hit = d->ofs[i] >= 0; }
        }
        if (hit && d->event && wakes < 16) wake[wakes++] = d->event;
    }
    pthread_mutex_unlock(&lock);
    for (int i = 0; i < wakes; i++) signal_handle(wake[i]);
}

typedef struct { u16 buttons; u8 lt, rt; i16 lx, ly, rx, ry; } XPad;
static bool pad_values(int index, u32 *packet, i32 v[16]) { // thứ tự của pad_obj; trục ở thang -32768..32767
    XPad p;
    if (!screen_pad_read(index, packet, &p)) return false;
    static const i32 hat[16] = { -1, 0, 18000, -1, 27000, 31500, 22500, 27000, 9000, 4500, 13500, 9000, -1, 0, 18000, -1 }; // lên 1, xuống 2, trái 4, phải 8
    static const u16 bit[10] = { 0x1000, 0x2000, 0x4000, 0x8000, 0x100, 0x200, 0x20, 0x10, 0x40, 0x80 };
    v[0] = p.lx; v[1] = -1 - p.ly; v[2] = (p.lt - p.rt) * 32767 / 255; v[3] = p.rx; v[4] = -1 - p.ry; v[5] = hat[p.buttons & 15];
    for (int i = 0; i < 10; i++) v[6 + i] = p.buttons & bit[i] ? 0x80 : 0;
    return true;
}
static bool pad_update(Device *d) {                   // không giữ khoá. false: tay cầm đã rút
    i32 v[16]; u32 packet = 0; bool hit = false;
    const bool on = pad_values(d->pad, &packet, v);
    pthread_mutex_lock(&lock);
    d->lost = !on;
    if (on) {
        d->packet = packet;
        sequence++;
        for (int i = 0; i < d->n; i++) {
            const i32 now = is_axis(d, i) ? scaled(d, i, v[i]) : v[i];
            if (now == d->val[i]) continue;
            d->val[i] = now;
            if (d->acquired) record(d, i, now, now32()), hit |= d->ofs[i] >= 0;
        }
    }
    const u64 ev = hit ? d->event : 0;
    pthread_mutex_unlock(&lock);
    if (ev) signal_handle(ev);
    return on;
}

// ---- rung ----
typedef struct Effect {
    u64 vt; _Atomic int ref; struct Effect *next; Device *d; // giữ một lượt của d
    Guid guid; u32 duration, gain, flags, cb; u8 spec[64]; double until; bool on;
} Effect;
static void rumble_mix(Device *d) {                   // giữ khoá: cộng các hiệu ứng đang chạy thành hai mô tơ
    double low = 0, high = 0; const double now = screen_ms();
    for (Effect *e = d->effects; e; e = e->next) {
        if (e->on && now >= e->until) e->on = false;
        if (!e->on) continue;
        i32 m = 0; const u32 k = e->guid.a - 0x13541c20;
        if (e->cb >= 4) memcpy(&m, e->spec, 4);
        if (k == 1 && e->cb >= 8) { i32 b; memcpy(&b, e->spec + 4, 4); m = (abs(m) + abs(b)) / 2; }
        if (k >= 7 && k <= 10) m = 0;                 // lò xo, cản: cần vô lăng thật, mô tơ rung không diễn được
        const double a = MIN(abs(m), 10000) / 10000. * e->gain / 10000. * d->gain / 10000.;
        u32 period = 100000;
        if (k >= 2 && k <= 6 && e->cb >= 16) memcpy(&period, e->spec + 12, 4);
        if (k < 2 || period >= 50000) low += a; else high += a; // sóng chậm vào mô tơ nặng
    }
    screen_pad_rumble(d->pad, (u16)(MIN(low, 1) * 65535), (u16)(MIN(high, 1) * 65535));
}
static bool worker_on;
static void *worker(void *p) {
    extern void role_worker(void) __attribute__((weak)); if (role_worker) role_worker();                        // chỉ sống khi có tay cầm đang mở: báo sự kiện và tắt rung đúng giờ, 125 lần mỗi giây
    (void)p;
    for (;;) {
        int n = 0; Device *hold[8];
        const struct timespec t = { 0, 8000000 };
        nanosleep(&t, NULL);
        pthread_mutex_lock(&lock);
        for (Device *d = devices; d; d = d->next) {
            if (d->kind != KIND_PAD) continue;
            bool run = false;
            for (Effect *e = d->effects; e; e = e->next) run |= e->on;
            if (run) rumble_mix(d);
            if ((run || (d->acquired && d->event)) && n < 8) atomic_fetch_add(&d->ref, 1), hold[n++] = d;
        }
        if (!n) { worker_on = false; pthread_mutex_unlock(&lock); return NULL; }
        pthread_mutex_unlock(&lock);
        extern void dinput_release(void *);
        for (int i = 0; i < n; i++) { pad_update(hold[i]); dinput_release(hold[i]); }
    }
}
static void worker_start(void) {                      // giữ khoá
    pthread_attr_t a; pthread_t id;
    if (worker_on) return;
    pthread_attr_init(&a); pthread_attr_setstacksize(&a, 256 << 10); pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
    worker_on = role_create(&id, &a, worker, NULL) == 0;
    pthread_attr_destroy(&a);
}

// ---- IDirectInputDevice ----
#define DEV Device *d = P(Device, 0)
static u64 dev_vt(int wide, int ver);
static void drop_buffer(Device *d) { d->head = d->count = 0; d->overflow = false; }
void dinput_release(void *p) {
    Device *d = p;
    if (atomic_fetch_sub(&d->ref, 1) != 1) return;
    pthread_mutex_lock(&lock);
    for (Device **q = &devices; *q; q = &(*q)->next) if (*q == d) { *q = d->next; break; }
    pthread_mutex_unlock(&lock);
    free(d->buf); free(d);
}
F(dev_qi) {
    DEV; const Guid *g = P(Guid, 1); u64 *out = P(u64, 2);
    if (!g || !out) return E_POINTER;
    const Face *f = face_of(dev_faces, COUNT(dev_faces), g);
    if (!f && !guid_eq(g, &iid_unknown)) { *out = 0; return E_NOINTERFACE; }
    if (f) d->vt[0] = dev_vt(f->wide, f->ver), d->ver = f->ver; // một đối tượng chỉ mang một mặt: chương trình không trộn hai bản
    atomic_fetch_add(&d->ref, 1); *out = (u64)d;
    return DI_OK;
}
F(dev_addref) { return (u64)atomic_fetch_add(&P(Device, 0)->ref, 1) + 1; }
F(dev_free) { DEV; const int left = atomic_load(&d->ref) - 1; dinput_release(d); return (u64)left; }

static u32 dev_type(const Device *d) { // DI8DEVTYPE_* với bản 8, DIDEVTYPE_* với bản cũ
    static const u32 now[3] = { 0x112, 0x413, 0x10215 }, old[3] = { 0x102, 0x403, 0x10404 };
    return (d->ver == 8 ? now : old)[d->kind];
}
F(dev_caps) {
    DEV; u32 *o = P(u32, 1);
    if (!o || (o[0] != 44 && o[0] != 24)) return E_INVALIDARG;
    u32 v[11] = { o[0], 1, dev_type(d) }; // DIDC_ATTACHED
    if (d->kind == KIND_PAD) v[1] |= 0x104, v[6] = 1000, v[7] = 1000, v[8] = 1, v[9] = 1, v[10] = 1; // có rung, phải hỏi (POLLEDDEVICE)
    for (int i = 0; i < d->n; i++) { if (is_axis(d, i)) v[3]++; else if (d->obj[i].type & POV) v[5]++; else v[4]++; }
    memcpy(o, v, o[0]);
    return DI_OK;
}
static size_t put_name(u8 *o, const char *s, bool wide) { if (wide) a2w(s, -1, (u16 *)(void *)o, 260); else snprintf((char *)o, 260, "%s", s); return wide ? 520 : 260; }
static u32 object_fill(const Device *d, int i, u8 *o, u32 size, bool wide) { // DIDEVICEOBJECTINSTANCE
    const Object *k = &d->obj[i]; u8 b[576] = { 0 }; const u32 v[3] = { d->has_format && d->ofs[i] >= 0 ? (u32)d->ofs[i] : k->native, k->type, k->type & FF_ACTUATOR ? 1 : 0 };
    const u32 full = wide ? 576 : 316, old = wide ? 552 : 292;
    if (size != full && size != old) return 0;
    memcpy(b, &size, 4); memcpy(b + 4, k->guid, 16); memcpy(b + 20, v, 12);
    size_t at = 32 + put_name(b + 32, k->name, wide);
    const u32 force[2] = { k->type & FF_ACTUATOR ? 10000 : 0, 1 }; const u16 id[4] = { 0, 0, k->page, k->usage };
    memcpy(b + at, force, 8); memcpy(b + at + 8, id, 8);
    memcpy(o, b, size);
    return size;
}
static u64 enum_objects(Cpu *c, bool wide) { // (callback, dữ liệu, loại)
    DEV; const u64 fn = arg(c, 1), who = arg(c, 2); const u32 flags = U32(3), want = flags & 0xff;
    _Alignas(16) u8 b[576];
    if (!fn) return E_INVALIDARG;
    u32 required = flags & FF_ACTUATOR;
    if (d->ver == 8) {
        if (flags & 0xe0000020u) return E_INVALIDARG; // các bit không thuộc bộ lọc DIDFT_*
        required |= flags & (0x02000000u | 0x10000000u); // FFEFFECTTRIGGER, OUTPUT
        // wCollectionNumber của mọi đối tượng hiện là 0. NOCOLLECTION cần kèm loại.
        const u32 collection = flags & 0x00ffff00u;
        if (collection && (collection != 0x00ffff00u || !want)) return DI_OK;
    }
    for (int i = 0; i < d->n; i++) {
        if (want && !(d->obj[i].type & want)) continue;
        if ((d->obj[i].type & required) != required) continue;
        object_fill(d, i, b, wide ? 576 : 316, wide);
        if (!(u32)gcall(fn, 2, (u64)b, who)) break;
    }
    return DI_OK;
}
F(dev_objs_a) { return enum_objects(c, false); }
F(dev_objs_w) { return enum_objects(c, true); }
static int find_obj(const Device *d, u32 obj, u32 how) { // how: 1 theo chỗ trong định dạng, 2 theo loại và số thứ tự
    for (int i = 0; i < d->n; i++) {
        if (how == 1 && (d->has_format ? d->ofs[i] >= 0 && (u32)d->ofs[i] == obj : d->obj[i].native == obj)) return i;
        if (how == 2 && (d->obj[i].type & 0xffffff) == (obj & 0xffffff)) return i;
        if (how == 2 && (d->obj[i].type & 0xffff00) == (obj & 0xffff00) && d->obj[i].type & obj & 0xff) return i;
        if (how == 3 && (((u32)d->obj[i].page << 16) | d->obj[i].usage) == obj) return i; // DIMAKEUSAGEDWORD(page, usage)
    }
    return -1;
}
F(dev_getprop) {
    DEV; const u64 id = arg(c, 1); u32 *h = P(u32, 2);
    if (!h || h[1] != 16) return E_INVALIDARG;
    const int i = h[3] ? find_obj(d, h[2], h[3]) : -1;
    if (h[3] && i < 0) return E_NOTFOUND;
    if (d->kind == KIND_KEYBOARD && ((id >= 4 && id <= 6) || id == 18 || id == 19)) return E_UNSUPPORTED; // bàn phím không có trục
    switch (id) {
    case 1: h[4] = d->cap; return DI_OK;
    case 2: h[4] = !d->abs; return DI_OK;             // DIPROPAXISMODE_ABS 0, REL 1
    case 3: h[4] = d->kind == KIND_MOUSE && i == 2 ? 120 : 1; return DI_OK;
    case 4: case 18: case 19: { if (i < 0 && h[3]) return E_NOTFOUND; const AxisCfg *a = &d->cfg[i < 0 ? 0 : i]; if (d->kind != KIND_PAD) { h[4] = 0x80000000u; h[5] = 0x7fffffff; } else if (id == 4) memcpy(h + 4, &a->lo, 8); else h[4] = 0, h[5] = 65535; return DI_OK; }
    case 5: h[4] = i < 0 ? 0 : d->cfg[i].dead; return DI_OK;
    case 6: h[4] = i < 0 ? 10000 : d->cfg[i].sat; return DI_OK;
    case 7: h[4] = d->gain; return DI_OK;
    case 9: h[4] = d->autocenter; return DI_OK;
    case 12: { // DIPROPGUIDANDPATH
        if (h[0] < 16 + 16 + 520) return E_INVALIDARG;
        static const Guid hid = { 0x4d1e55b2, 0xf16f, 0x11cf, { 0x88, 0xcb, 0, 0x11, 0x11, 0, 0, 0x30 } };
        char p[128]; snprintf(p, sizeof(p), d->kind == KIND_PAD ? "\\\\?\\hid#vid_045e&pid_028e&ig_%02d#vigil#{4d1e55b2-f16f-11cf-88cb-001111000030}" : "\\\\?\\hid#vigil&%02d", d->pad);
        memcpy(h + 4, &hid, 16); a2w(p, -1, (u16 *)(void *)(h + 8), 260);
        return DI_OK; }
    case 13: case 14: if (h[0] < 16 + 520) return E_INVALIDARG; a2w(d->kind == KIND_PAD ? "Controller (XBOX 360 For Windows)" : d->kind == KIND_MOUSE ? "Mouse" : "Keyboard", -1, (u16 *)(void *)(h + 4), 260); return DI_OK;
    case 15: if (d->kind != KIND_PAD) return E_UNSUPPORTED; h[4] = (u32)d->pad; return DI_OK;
    case 20: if (i < 0 || h[0] < 16 + 520) return E_INVALIDARG; a2w(d->obj[i].name, -1, (u16 *)(void *)(h + 4), 260); return DI_OK;
    case 22: if (i < 0) return E_NOTFOUND; memcpy(h + 4, &d->app[i], 8); return DI_OK;
    case 23: if (i < 0 || d->kind != KIND_KEYBOARD) return E_UNSUPPORTED; h[4] = d->obj[i].native; return DI_OK;
    case 24: if (d->kind != KIND_PAD) return E_UNSUPPORTED; h[4] = g_product_pad.a; return DI_OK;
    default: return E_UNSUPPORTED;
    }
}
F(dev_setprop) {
    DEV; const u64 id = arg(c, 1); const u32 *h = P(u32, 2);
    if (!h || h[1] != 16 || h[0] < 20) return E_INVALIDARG;
    const int one = h[3] ? find_obj(d, h[2], h[3]) : -1; const int from = one < 0 ? 0 : one, to = one < 0 ? d->n : one + 1;
    if (h[3] && one < 0) return E_NOTFOUND;
    u64 r = DI_OK;
    pthread_mutex_lock(&lock);
    switch (id) {
    case 1:
        if (d->acquired) { r = E_ACQUIRED; break; }
        if (h[4] > 65536) { r = E_INVALIDARG; break; }
        free(d->buf); d->cap = h[4]; d->buf = d->cap ? malloc(d->cap * sizeof(Entry)) : NULL;
        if (d->cap && !d->buf) d->cap = 0, r = E_OUTOFMEMORY;
        drop_buffer(d);
        break;
    case 2: if (d->acquired) r = E_ACQUIRED; else if (h[4] > 1) r = E_INVALIDARG; else d->abs = !h[4]; break;
    case 4: if (h[0] < 24 || (i32)h[4] >= (i32)h[5]) r = E_INVALIDARG; else if (d->kind != KIND_PAD) r = E_UNSUPPORTED; else for (int i = from; i < to; i++) if (is_axis(d, i)) d->cfg[i].lo = (i32)h[4], d->cfg[i].hi = (i32)h[5]; break;
    case 5: case 6: if (h[4] > 10000) r = E_INVALIDARG; else if (d->kind != KIND_PAD) r = E_UNSUPPORTED; else for (int i = from; i < to; i++) *(id == 5 ? &d->cfg[i].dead : &d->cfg[i].sat) = h[4]; break;
    case 7: if (h[4] > 10000) r = E_INVALIDARG; else d->gain = h[4]; break;
    case 9: d->autocenter = h[4]; break;
    case 10: case 11: case 13: case 14: case 21: break;
    case 22: if (h[0] < 24) r = E_INVALIDARG; else for (int i = from; i < to; i++) memcpy(&d->app[i], h + 4, 8); break;
    default: r = E_UNSUPPORTED;
    }
    if (d->kind == KIND_PAD && id >= 4 && id <= 6) for (int i = from; i < to; i++) if (is_axis(d, i)) d->val[i] = 0x7fffffff; // tính lại ở lần hỏi sau
    pthread_mutex_unlock(&lock);
    if (d->kind == KIND_PAD && id >= 4 && id <= 6) { const bool a = d->acquired; d->acquired = false; pad_update(d); d->acquired = a; }
    return r;
}
F(dev_acquire) {
    DEV;
    if (!d->has_format) return E_INVALIDARG;
    if (d->acquired) return DI_NOEFFECT;
    gui_pump();
    if (d->kind == KIND_PAD && !pad_update(d)) return 0x80040209u; // DIERR_UNPLUGGED
    gui_lock();
    pthread_mutex_lock(&lock);
    if (d->kind == KIND_KEYBOARD) { const u8 *gui_async(void); const u8 *k = gui_async(); for (int vk = 1; vk < 256; vk++) { const u32 dik = vk >= 0x10 && vk <= 0x12 ? 0 : gui_dik(vk); if (dik && dik < 256 && key_index[dik]) d->val[key_index[dik] - 1] = k[vk] & 0x80; } }
    if (d->kind == KIND_MOUSE) memcpy(d->told, d->val, sizeof(d->told));
    drop_buffer(d);
    d->acquired = true;
    if (d->kind == KIND_PAD && d->event) worker_start();
    pthread_mutex_unlock(&lock);
    gui_unlock();
    return DI_OK;
}
F(dev_unacquire) {
    DEV; if (!d->acquired) return DI_NOEFFECT;
    pthread_mutex_lock(&lock); d->acquired = false;
    if (d->effects) { for (Effect *e = d->effects; e; e = e->next) e->on = false; rumble_mix(d); }
    pthread_mutex_unlock(&lock);
    return DI_OK;
}
static u32 refresh(Device *d) {                       // trước mỗi lần đọc
    if (!d->acquired) return E_NOTACQUIRED;
    if (d->kind != KIND_PAD) { gui_pump(); return DI_OK; }
    if (pad_update(d)) return DI_OK;
    d->acquired = false;
    return E_INPUTLOST;
}
F(dev_state) { // (cỡ, *ra)
    DEV; const u32 size = U32(1); u8 *o = P(u8, 2);
    if (!d->acquired) return E_NOTACQUIRED;
    if (!o || size != d->data_size) return E_INVALIDARG;
    const u32 r = refresh(d);
    if (r) return r;
    pthread_mutex_lock(&lock);
    memset(o, 0, size);
    if (d->kind == KIND_PAD) for (int i = 0; i < 4; i++) if (d->ofs[d->n + i] >= 0) memset(o + d->ofs[d->n + i], 0xff, 4); // POV mà tay cầm không có: -1
    for (int i = 0; i < d->n; i++) {
        if (d->ofs[i] < 0) continue;
        if (d->obj[i].type & (AXIS | POV)) {
            i32 v = d->val[i];
            if (d->kind == KIND_MOUSE && !d->abs) v -= d->told[i], d->told[i] = d->val[i];
            memcpy(o + d->ofs[i], &v, 4);
        } else o[d->ofs[i]] = (u8)d->val[i];
    }
    if (d->kind == KIND_PAD) tap_pad_seen(d->pad, d->packet); else tap_read();
    pthread_mutex_unlock(&lock);
    return DI_OK;
}
F(dev_data) { // (cỡ mỗi mục, *ra, *số, cờ)
    DEV; const u32 each = U32(1), peek = U32(4) & 1; u8 *o = P(u8, 2); u32 *n = P(u32, 3);
    if (!n || (each != 24 && each != 16)) return E_INVALIDARG;
    if (!d->cap) return E_NOTBUFFERED;
    u32 r = refresh(d), got = 0;
    if (r) { *n = 0; return r; }
    pthread_mutex_lock(&lock);
    while (got < *n && got < d->count) { if (o) memcpy(o + (size_t)got * each, &d->buf[(d->head + got) % d->cap], each); got++; }
    if (!peek) d->head = (d->head + got) % d->cap, d->count -= got;
    if (d->overflow) r = DI_OVERFLOW, d->overflow = peek;
    if (o) { if (d->kind == KIND_PAD) tap_pad_seen(d->pad, d->packet); else tap_read(); }
    pthread_mutex_unlock(&lock);
    *n = got;
    return r;
}
typedef struct { const Guid *guid; u32 ofs, type, flags, pad; } FormatObj;
typedef struct { u32 size, obj_size, flags, data_size, n, pad; const FormatObj *obj; } Format;
F(dev_format) {
    DEV; const Format *f = P(Format, 1);
    if (!f) return E_POINTER;
    if (f->size != 32 || f->obj_size != 24 || !f->obj || f->n > 4096 || f->data_size > 65536) return E_INVALIDARG;
    if (d->acquired) return E_ACQUIRED;
    i32 ofs[256]; int spare = d->n;
    memset(ofs, 0xff, sizeof(ofs));
    for (u32 k = 0; k < f->n; k++) {
        const FormatObj *w = &f->obj[k]; const u32 inst = w->type >> 8 & 0xffff; int hit = -1;
        for (int i = 0; i < d->n && hit < 0; i++) {
            const Object *o = &d->obj[i];
            if (ofs[i] >= 0 || (w->guid && !guid_eq(w->guid, o->guid)) || !(w->type & o->type & 0xff)) continue;
            if (inst != 0xffff && inst != (o->type >> 8 & 0xffff)) continue;
            hit = i;
        }
        const u32 need = w->type & (AXIS | POV) ? 4 : 1;
        if (w->ofs + need > f->data_size) return E_INVALIDARG;
        if (hit >= 0) ofs[hit] = (i32)w->ofs;
        else if (!(w->type & OPTIONAL)) return E_INVALIDARG;
        else if (w->type & POV && spare < d->n + 4) ofs[spare++] = (i32)w->ofs;
    }
    pthread_mutex_lock(&lock);
    memcpy(d->ofs, ofs, sizeof(ofs)); d->data_size = f->data_size; d->has_format = true;
    if (f->flags & 3) d->abs = f->flags & 1;          // DIDF_ABSAXIS 1, DIDF_RELAXIS 2
    pthread_mutex_unlock(&lock);
    return DI_OK;
}
F(dev_event) { DEV; if (d->acquired) return E_ACQUIRED; d->event = arg(c, 1); return DI_OK; }
F(dev_coop) { DEV; const u32 k = U32(2), a = k & 3, b = k & 12; if ((a != 1 && a != 2) || (b != 4 && b != 8)) return E_INVALIDARG; if (d->acquired) return E_ACQUIRED;
    if (arg(c, 1) ? !gcall(api_address("user32", "IsWindow"), 1, arg(c, 1)) : k != 10) return 0x80070006u; // không cửa sổ thì chỉ được NONEXCLUSIVE | BACKGROUND
    if (k == 9 && d->kind != KIND_PAD) return E_UNSUPPORTED; // giành riêng bàn phím, chuột ở phía sau: không cho
    d->coop = k; return DI_OK; }
static u64 object_info(Cpu *c, bool wide) { DEV; u8 *o = P(u8, 1); const int i = find_obj(d, U32(2), U32(3)); if (!o) return E_POINTER; if (i < 0) return E_NOTFOUND; u32 n; memcpy(&n, o, 4); return object_fill(d, i, o, n, wide) ? DI_OK : E_INVALIDARG; }
F(dev_objinfo_a) { return object_info(c, false); }
F(dev_objinfo_w) { return object_info(c, true); }

static Guid instance_guid(int kind, int pad) { return kind == KIND_PAD ? (Guid){ 0x56494750, 0x4c30, 0x11ee, { 0x80, 1, 'V', 'I', 'G', 'I', 'L', (u8)pad } } : (Guid)DEVG(kind == KIND_MOUSE ? 0x6f1d2b60 : 0x6f1d2b61); }
static u32 device_fill(int kind, int pad, u32 type, u8 *o, u32 size, bool wide) { // DIDEVICEINSTANCE
    const u32 full = wide ? 1100 : 580, old = wide ? 1080 : 560;
    u8 b[1100] = { 0 };
    if (size != full && size != old) return 0;
    const Guid g = instance_guid(kind, pad); const char *name = kind == KIND_PAD ? "Controller (XBOX 360 For Windows)" : kind == KIND_MOUSE ? "Mouse" : "Keyboard";
    const u16 use[2] = { 1, kind == KIND_PAD ? 5 : kind == KIND_MOUSE ? 2 : 6 };
    memcpy(b, &size, 4); memcpy(b + 4, &g, 16); memcpy(b + 20, kind == KIND_PAD ? &g_product_pad : &g, 16); memcpy(b + 36, &type, 4);
    size_t at = 40; at += put_name(b + at, name, wide); at += put_name(b + at, name, wide);
    if (kind == KIND_PAD) memcpy(b + at, &iid_effect, 16);
    memcpy(b + at + 16, use, 4);
    memcpy(o, b, size);
    return size;
}
static u64 device_info(Cpu *c, bool wide) { DEV; u8 *o = P(u8, 1); u32 n; if (!o) return E_POINTER; memcpy(&n, o, 4); return device_fill(d->kind, d->pad, dev_type(d), o, n, wide) ? DI_OK : E_INVALIDARG; }
F(dev_info_a) { return device_info(c, false); }
F(dev_info_w) { return device_info(c, true); }
F(ok) { return DI_OK; }
F(noimpl) { return E_NOTIMPL; }
F(dev_poll) { DEV; if (!d->acquired) return E_NOTACQUIRED; if (d->kind != KIND_PAD) return DI_NOEFFECT; if (pad_update(d)) return DI_OK; d->acquired = false; return E_INPUTLOST; }

// ---- IDirectInputEffect ----
#define EFF Effect *e = P(Effect, 0)
typedef struct { u32 size, flags, duration, sample, gain, trigger, repeat, axes; u64 axis, dir, env; u32 cb, pad; u64 spec; u32 delay, pad2; } EffectParam;
static u32 effect_set(Effect *e, const EffectParam *p, u32 what) {
    if (!p || (p->size != 80 && p->size != 72)) return E_INVALIDARG;
    pthread_mutex_lock(&lock);
    if (what & 1) e->duration = p->duration;
    if (what & 4) e->gain = MIN(p->gain, 10000u);
    if (what & 0x100 && p->spec) { e->cb = MIN(p->cb, 64u); memcpy(e->spec, (void *)p->spec, e->cb); }
    if (what & 0x20000000 && !e->on) e->until = e->duration == ~0u ? 1e18 : screen_ms() + e->duration / 1000., e->on = true; // DIEP_START
    if (e->on) { rumble_mix(e->d); worker_start(); }
    pthread_mutex_unlock(&lock);
    return DI_OK;
}
F(eff_qi) { if (!guid_eq(P(Guid, 1), &iid_effect) && !guid_eq(P(Guid, 1), &iid_unknown)) { *P(u64, 2) = 0; return E_NOINTERFACE; } atomic_fetch_add(&P(Effect, 0)->ref, 1); *P(u64, 2) = arg(c, 0); return DI_OK; }
F(eff_addref) { return (u64)atomic_fetch_add(&P(Effect, 0)->ref, 1) + 1; }
F(eff_free) {
    EFF; const int left = atomic_fetch_sub(&e->ref, 1) - 1;
    if (left) return (u64)left;
    pthread_mutex_lock(&lock);
    for (Effect **q = &e->d->effects; *q; q = &(*q)->next) if (*q == e) { *q = e->next; break; }
    if (e->on) rumble_mix(e->d);
    pthread_mutex_unlock(&lock);
    dinput_release(e->d); free(e);
    return 0;
}
F(eff_guid) { *P(Guid, 1) = P(Effect, 0)->guid; return DI_OK; }
F(eff_get) {
    EFF; EffectParam *p = P(EffectParam, 1); const u32 what = U32(2);
    if (!p || (p->size != 80 && p->size != 72)) return E_INVALIDARG;
    if (what & 1) p->duration = e->duration;
    if (what & 2) p->sample = 0;
    if (what & 4) p->gain = e->gain;
    if (what & 8) p->trigger = ~0u;
    if (what & 0x100) { const u32 have = p->cb; p->cb = e->cb; if (have < e->cb || !p->spec) return E_MOREDATA; memcpy((void *)p->spec, e->spec, e->cb); }
    return DI_OK;
}
F(eff_set) { return effect_set(P(Effect, 0), P(EffectParam, 1), U32(2)); }
F(eff_start) { // (số lần, cờ: DIES_SOLO 1)
    EFF; const u32 times = U32(1);
    if (!e->d->acquired) return E_NOTACQUIRED;
    pthread_mutex_lock(&lock);
    if (U32(2) & 1) for (Effect *k = e->d->effects; k; k = k->next) k->on = false;
    e->until = e->duration == ~0u || times == ~0u ? 1e18 : screen_ms() + e->duration / 1000. * times; e->on = times != 0;
    rumble_mix(e->d); worker_start();
    pthread_mutex_unlock(&lock);
    return DI_OK;
}
F(eff_stop) { EFF; pthread_mutex_lock(&lock); e->on = false; rumble_mix(e->d); pthread_mutex_unlock(&lock); return DI_OK; }
F(eff_status) { EFF; *P(u32, 1) = e->on && screen_ms() < e->until; return DI_OK; }
F(dev_effect) { // (guid, tham số, *ra, ngoài)
    DEV; const Guid *g = P(Guid, 1); u64 *out = P(u64, 3);
    static const ApiFn fn[] = { f_eff_qi, f_eff_addref, f_eff_free, f_ok, f_eff_guid, f_eff_get, f_eff_set, f_eff_start, f_eff_stop, f_eff_status, f_ok, f_ok, f_noimpl };
    if (!g || !out) return E_POINTER;
    *out = 0;
    const Guid base = FXG(g->a);
    if (d->kind != KIND_PAD) return E_UNSUPPORTED;
    if (!guid_eq(g, &base) || g->a - 0x13541c20u > 11) return E_NOTREG;
    Effect *e = calloc(1, sizeof(*e));
    if (!e) return E_OUTOFMEMORY;
    e->vt = com_vtable("IDirectInputEffect", fn, COUNT(fn)); atomic_init(&e->ref, 1); e->d = d; e->guid = *g; e->gain = 10000; e->duration = ~0u;
    atomic_fetch_add(&d->ref, 1);
    pthread_mutex_lock(&lock); e->next = d->effects; d->effects = e; pthread_mutex_unlock(&lock);
    if (P(void, 2)) effect_set(e, P(EffectParam, 2), 0x1ff);
    *out = (u64)e;
    return DI_OK;
}
static const struct { u32 k, type; const char *name; } fx[11] = { { 0, 1, "Constant Force" }, { 1, 2, "Ramp Force" }, { 2, 3, "Square Wave" }, { 3, 3, "Sine Wave" }, { 4, 3, "Triangle Wave" }, { 5, 3, "Sawtooth Up Wave" }, { 6, 3, "Sawtooth Down Wave" } };
static void effect_info(int i, u8 *o, u32 size, bool wide) { // DIEFFECTINFO: cỡ, guid, loại, tham số tĩnh, tham số động, tên
    const Guid g = FXG(0x13541c20 + fx[i].k); const u32 v[3] = { fx[i].type, 0x1ff, 0x1ff };
    memset(o, 0, size); memcpy(o, &size, 4); memcpy(o + 4, &g, 16); memcpy(o + 20, v, 12); put_name(o + 32, fx[i].name, wide);
}
static u64 effects(Cpu *c, bool wide) { DEV; _Alignas(16) u8 b[552]; const u32 want = U32(3) & 0xff; if (d->kind != KIND_PAD) return DI_OK; for (int i = 0; i < 7; i++) { if (want && want != fx[i].type) continue; effect_info(i, b, wide ? 552 : 292, wide); if (!(u32)gcall(arg(c, 1), 2, (u64)b, arg(c, 2))) break; } return DI_OK; }
F(dev_effects_a) { return effects(c, false); }
F(dev_effects_w) { return effects(c, true); }
static u64 effect_one(Cpu *c, bool wide) { DEV; u8 *o = P(u8, 1); const u32 k = P(Guid, 2)->a - 0x13541c20u; if (d->kind != KIND_PAD || k > 6) return E_NOTREG; effect_info((int)k, o, wide ? 552 : 292, wide); return DI_OK; }
F(dev_effinfo_a) { return effect_one(c, false); }
F(dev_effinfo_w) { return effect_one(c, true); }
F(dev_ffstate) { DEV; if (d->kind != KIND_PAD) return E_UNSUPPORTED; if (!d->acquired) return E_NOTACQUIRED; bool any = false; pthread_mutex_lock(&lock); for (Effect *e = d->effects; e; e = e->next) any |= e->on; pthread_mutex_unlock(&lock); *P(u32, 1) = 0x10 | (d->effects ? 0 : 1) | (any ? 0 : 2); return DI_OK; } // ACTUATORSON, EMPTY, STOPPED
F(dev_ffcmd) { DEV; if (d->kind != KIND_PAD) return E_UNSUPPORTED; if (!d->acquired) return E_NOTACQUIRED; if (U32(1) & 3) { pthread_mutex_lock(&lock); for (Effect *e = d->effects; e; e = e->next) e->on = false; rumble_mix(d); pthread_mutex_unlock(&lock); } return DI_OK; }
F(dev_enumeff) { DEV; for (Effect *e = d->effects, *n; e; e = n) { n = e->next; if (!(u32)gcall(arg(c, 1), 2, (u64)e, arg(c, 2))) break; } return DI_OK; }

#define TAIL f_dev_ffstate, f_dev_ffcmd, f_dev_enumeff, f_noimpl, f_dev_poll, f_noimpl, f_noimpl, f_noimpl, f_noimpl, f_noimpl, f_noimpl
static const ApiFn dev_a[] = { f_dev_qi, f_dev_addref, f_dev_free, f_dev_caps, f_dev_objs_a, f_dev_getprop, f_dev_setprop, f_dev_acquire, f_dev_unacquire, f_dev_state, f_dev_data, f_dev_format, f_dev_event, f_dev_coop, f_dev_objinfo_a, f_dev_info_a, f_ok, f_ok,
                               f_dev_effect, f_dev_effects_a, f_dev_effinfo_a, TAIL };
static const ApiFn dev_w[] = { f_dev_qi, f_dev_addref, f_dev_free, f_dev_caps, f_dev_objs_w, f_dev_getprop, f_dev_setprop, f_dev_acquire, f_dev_unacquire, f_dev_state, f_dev_data, f_dev_format, f_dev_event, f_dev_coop, f_dev_objinfo_w, f_dev_info_w, f_ok, f_ok,
                               f_dev_effect, f_dev_effects_w, f_dev_effinfo_w, TAIL };
static u64 dev_vt(int wide, int ver) { return ver == 8 ? com_vtable(wide ? "IDirectInputDevice8W" : "IDirectInputDevice8A", wide ? dev_w : dev_a, COUNT(dev_a)) : com_vtable(wide ? "IDirectInputDevice7W" : "IDirectInputDevice7A", wide ? dev_w : dev_a, 29); }

// ---- IDirectInput ----
typedef struct { u64 vt; _Atomic int ref; u8 wide, ver; } Input;
static u64 input_vt(int wide, int ver);
#define IN Input *in = P(Input, 0)
F(in_qi) {
    IN; const Guid *g = P(Guid, 1); u64 *out = P(u64, 2);
    if (!g || !out) return E_POINTER;
    const Face *f = face_of(di_faces, COUNT(di_faces), g);
    if (!f && !guid_eq(g, &iid_unknown)) { *out = 0; return E_NOINTERFACE; }
    if (f) in->wide = f->wide, in->ver = f->ver, in->vt = input_vt(f->wide, f->ver);
    atomic_fetch_add(&in->ref, 1); *out = (u64)in;
    return DI_OK;
}
F(in_addref) { return (u64)atomic_fetch_add(&P(Input, 0)->ref, 1) + 1; }
F(in_free) { IN; const int left = atomic_fetch_sub(&in->ref, 1) - 1; if (!left) free(in); return (u64)left; }
static int device_kind(const Guid *g, int *index) {
    const Guid sys = DEVG(g->a), pad = instance_guid(KIND_PAD, g->d[7] & 3);
    *index = 0;
    if (guid_eq(g, &pad)) { *index = pad.d[7]; return KIND_PAD; }
    if (!guid_eq(g, &sys)) return -1;
    switch (g->a) {
    case 0x6f1d2b60: case 0x6f1d2b80: case 0x6f1d2b81: return KIND_MOUSE;
    case 0x6f1d2b61: case 0x6f1d2b82: case 0x6f1d2b83: return KIND_KEYBOARD;
    case 0x6f1d2b70: return KIND_PAD;
    default: return -1;
    }
}
static u32 open_device(Input *in, const Guid *g, u64 *out) {
    int index; const int kind = device_kind(g, &index);
    static pthread_once_t once = PTHREAD_ONCE_INIT; pthread_once(&once, keys_once);
    u32 packet; i32 v[16];
    if (kind < 0 || (kind == KIND_PAD && !pad_values(index, &packet, v))) return E_NOTREG;
    Device *d = calloc(1, sizeof(*d));
    if (!d) return E_OUTOFMEMORY;
    d->vt[0] = dev_vt(in->wide, in->ver); d->ver = in->ver; d->kind = (u8)kind; d->pad = index; atomic_init(&d->ref, 1);
    d->obj = kind == KIND_MOUSE ? mouse_obj : kind == KIND_PAD ? pad_obj : key_obj; d->n = kind == KIND_MOUSE ? 11 : kind == KIND_PAD ? 16 : key_n;
    d->gain = 10000; d->autocenter = 1; d->abs = kind == KIND_PAD;
    memset(d->ofs, 0xff, sizeof(d->ofs));
    for (int i = 0; i < 256; i++) d->cfg[i] = (AxisCfg){ 0, 65535, 0, 10000 }, d->app[i] = ~0ull;
    pthread_mutex_lock(&lock); d->next = devices; devices = d; pthread_mutex_unlock(&lock);
    *out = (u64)d;
    return DI_OK;
}
F(in_device) { IN; if (!P(Guid, 1) || !P(u64, 2)) return E_POINTER; *P(u64, 2) = 0; if (arg(c, 3)) return E_NOAGG; return open_device(in, P(Guid, 1), P(u64, 2)); }
F(in_device_ex) { // IDirectInput7: (guid, iid, *ra, ngoài)
    IN; if (!P(Guid, 1) || !P(Guid, 2) || !P(u64, 3)) return E_POINTER;
    *P(u64, 3) = 0;
    if (!face_of(dev_faces, COUNT(dev_faces), P(Guid, 2))) return E_NOINTERFACE;
    return open_device(in, P(Guid, 1), P(u64, 3));
}
static bool wants(u32 cls, int kind, int ver) {       // DI8DEVCLASS_* 0..4, hoặc đúng một DEVTYPE
    if (ver != 8) return !cls || cls == (u32[]){ 2, 3, 4 }[kind];
    return !cls || (cls == 2 && kind == KIND_MOUSE) || (cls == 3 && kind == KIND_KEYBOARD) || (cls == 4 && kind == KIND_PAD) || cls == (u32[]){ 0x12, 0x13, 0x15 }[kind];
}
F(in_enum) { // (loại, callback, dữ liệu, cờ)
    IN; const u32 cls = U32(1), fl = U32(4); const u64 fn = arg(c, 2), who = arg(c, 3);
    _Alignas(16) u8 b[1104];
    if (!fn) return E_INVALIDARG;
    if (in->ver == 8) {
        // DI8DEVCLASS_ALL..GAMECTRL, DI8DEVTYPE_DEVICE..SUPPLEMENTAL.
        if (cls > 4 && (cls < 0x11 || cls > 0x1c)) return E_INVALIDARG;
        // ATTACHEDONLY, FORCEFEEDBACK, INCLUDEALIASES, INCLUDEPHANTOMS, INCLUDEHIDDEN.
        if (fl & ~0x70101u) return E_INVALIDARG;
    }
    for (int k = 0; k < 6; k++) {
        const int kind = k == 0 ? KIND_MOUSE : k == 1 ? KIND_KEYBOARD : KIND_PAD, pad = MAX(k - 2, 0);
        u32 packet; i32 v[16];
        if (!wants(cls, kind, in->ver) || (fl & 0x100 && kind != KIND_PAD) || (kind == KIND_PAD && !pad_values(pad, &packet, v))) continue;
        const Device tmp = { .kind = (u8)kind, .ver = in->ver };
        device_fill(kind, pad, dev_type(&tmp), b, in->wide ? 1100 : 580, in->wide);
        if (!(u32)gcall(fn, 2, (u64)b, who)) break;
    }
    return DI_OK;
}
F(in_status) {
    IN; const Guid *g = P(Guid, 1); int index;
    if (!g) return E_POINTER;
    const int kind = device_kind(g, &index);
    if (in->ver == 8) {
        if (kind < 0) return E_NOTREG;
        // GUID_SysMouseEm[2], GUID_SysKeyboardEm[2] có thể mở nhưng không được liệt kê là đang gắn.
        if (g->a >= 0x6f1d2b80 && g->a <= 0x6f1d2b83) return DI_NOTATTACHED;
    }
    if (kind != KIND_PAD || (in->ver != 8 && g->a == 0x6f1d2b70)) return DI_OK;
    u32 packet; i32 v[16];
    if (pad_values(index, &packet, v)) return DI_OK;
    return g->a == 0x6f1d2b70 ? E_NOTREG : DI_NOTATTACHED;
}
F(in_init) { return U32(2) < 0x300 ? E_INVALIDARG : DI_OK; }
F(in_find) { return 0x80070002u; }
static u64 input_vt(int wide, int ver) {
    static const ApiFn old[] = { f_in_qi, f_in_addref, f_in_free, f_in_device, f_in_enum, f_in_status, f_ok, f_in_init, f_in_find, f_in_device_ex }, now[] = { f_in_qi, f_in_addref, f_in_free, f_in_device, f_in_enum, f_in_status, f_ok, f_in_init, f_in_find, f_noimpl, f_noimpl };
    return ver == 8 ? com_vtable(wide ? "IDirectInput8W" : "IDirectInput8A", now, 11) : com_vtable(wide ? "IDirectInput7W" : "IDirectInput7A", old, 10);
}
static u32 input_new(int wide, int ver, void **out) {
    Input *in = calloc(1, sizeof(*in));
    if (!in) return E_OUTOFMEMORY;
    atomic_init(&in->ref, 1); in->wide = (u8)wide; in->ver = (u8)ver; in->vt = input_vt(wide, ver); *out = in;
    return DI_OK;
}
static u32 input_iid(const Guid *g, bool eight, void **out) {
    const Face *f = face_of(di_faces, COUNT(di_faces), g);
    *out = NULL;
    if (guid_eq(g, &iid_unknown)) return input_new(0, eight ? 8 : 7, out);
    return f && (f->ver == 8) == eight ? input_new(f->wide, f->ver, out) : E_NOINTERFACE;
}
static u32 create8(const Guid *iid, void **out) { return input_iid(iid, true, out); }
static u32 create7(const Guid *iid, void **out) { return input_iid(iid, false, out); }
__attribute__((constructor)) static void dinput_classes(void) {
    static const Guid c8 = { 0x25e609e4, 0xb259, 0x11cf, T1 }, c7 = { 0x25e609e0, 0xb259, 0x11cf, T1 };
    com_register(&c8, create8); com_register(&c7, create7);
}
F(DirectInput8Create) { // (hinst, bản, iid, *ra, ngoài)
    if (!P(void *, 3) || !P(Guid, 2)) return E_POINTER;
    *P(void *, 3) = NULL;
    if (arg(c, 4)) return E_NOAGG;
    return !arg(c, 0) ? E_INVALIDARG : U32(1) < 0x800 ? 0x80070481u : U32(1) > 0x800 ? 0x8007047Eu : create8(P(Guid, 2), P(void *, 3)); // cũ quá, mới quá
}
F(DirectInputCreateA) { return P(void *, 2) ? input_new(0, 2, P(void *, 2)) : E_POINTER; }
F(DirectInputCreateW) { return P(void *, 2) ? input_new(1, 2, P(void *, 2)) : E_POINTER; }
F(DirectInputCreateEx) { return P(void *, 3) && P(Guid, 2) ? create7(P(Guid, 2), P(void *, 3)) : E_POINTER; }
F(class_object) { *P(u64, 2) = 0; return 0x80040111u; }

// HID reports for the opt-in virtual keyboard and mouse only.
#include "vg_hid.h"
F(HidP_GetButtonCaps) {
    return vg_hid_caps(vg_hid_kind(P(void, 3)), U32(0), 0, 0, 0, 0, P(void, 1), P(u16, 2));
}
F(HidP_GetValueCaps) {
    return vg_hid_caps(vg_hid_kind(P(void, 3)), U32(0), 1, 0, 0, 0, P(void, 1), P(u16, 2));
}
F(HidP_GetSpecificButtonCaps) {
    return vg_hid_caps(vg_hid_kind(P(void, 6)), U32(0), 0, (u16)U32(1), (u16)U32(2), (u16)U32(3), P(void, 4), P(u16, 5));
}
F(HidP_GetSpecificValueCaps) {
    return vg_hid_caps(vg_hid_kind(P(void, 6)), U32(0), 1, (u16)U32(1), (u16)U32(2), (u16)U32(3), P(void, 4), P(u16, 5));
}
F(HidP_GetUsages) {
    return vg_hid_usages(vg_hid_kind(P(void, 5)), U32(0), (u16)U32(1), (u16)U32(2), 0,
        P(void, 3), P(u32, 4), P(u8, 6), U32(7));
}
F(HidP_GetUsagesEx) {
    return vg_hid_usages(vg_hid_kind(P(void, 4)), U32(0), 0, (u16)U32(1), 1,
        P(void, 2), P(u32, 3), P(u8, 5), U32(6));
}
F(HidP_MaxUsageListLength) {
    return vg_hid_usage_count(vg_hid_kind(P(void, 2)), U32(0), (u16)U32(1));
}
static u32 axis_report(Cpu *c, bool write, bool scaled) {
    return vg_hid_axis(vg_hid_kind(P(void, 5)), U32(0), (u16)U32(1), (u16)U32(2), (u16)U32(3),
        write ? NULL : P(u32, 4), write ? U32(4) : 0, write, scaled, P(u8, 6), U32(7));
}
F(HidP_GetUsageValue) { return axis_report(c, false, false); }
F(HidP_GetScaledUsageValue) { return axis_report(c, false, true); }
F(HidP_SetUsageValue) { return axis_report(c, true, false); }
F(HidP_SetScaledUsageValue) { return axis_report(c, true, true); }
F(HidP_GetUsageValueArray) {
    return vg_hid_set_array(vg_hid_kind(P(void, 6)), U32(0), (u16)U32(1), (u16)U32(2), (u16)U32(3), P(u8, 7), U32(8));
}
F(HidP_GetLinkCollectionNodes) {
    unsigned kind = vg_hid_kind(P(void, 2));
    if (!kind) return VG_HID_ERR(1);
    u32 *count = P(u32, 1);
    if (!count) return VG_HID_ERR(7);
    u32 n = *count;
    *count = 1;
    if (!P(void, 0) || !n) return VG_HID_ERR(7);
    u32 node[6] = { 0x10000u | (kind == 1 ? 2u : 6u), 0, 0, 1, 0, 0 };
    memcpy(P(void, 0), node, sizeof node);
    return VG_HID_OK;
}
F(HidP_MaxDataListLength) { return vg_hid_max(vg_hid_kind(P(void, 1)), U32(0)); }
F(HidP_InitializeReportForID) {
    return vg_hid_init(vg_hid_kind(P(void, 2)), U32(0), (u8)U32(1), P(u8, 3), U32(4));
}
F(HidP_GetData) {
    return vg_hid_data(vg_hid_kind(P(void, 3)), U32(0), P(VgHidData, 1), P(u32, 2), P(u8, 4), U32(5));
}
F(HidP_SetUsageValueArray) {
    return vg_hid_set_array(vg_hid_kind(P(void, 6)), U32(0), (u16)U32(1), (u16)U32(2), (u16)U32(3), P(u8, 7), U32(8));
}
F(HidP_GetCaps) {
    unsigned kind = vg_hid_kind(P(void, 0));
    if (!kind) return VG_HID_ERR(1);
    u16 *caps = P(u16, 1);
    if (!caps) return VG_HID_ERR(7);
    memset(caps, 0, 64);
    caps[0] = kind == 1 ? 2 : 6;
    caps[1] = 1;
    caps[2] = (u16)vg_hid_size(kind, 0);
    caps[3] = (u16)vg_hid_size(kind, 1);
    caps[22] = 1;
    caps[23] = kind == 1 ? 1 : 2;
    caps[24] = kind == 1 ? 3 : 0;
    caps[25] = kind == 1 ? 8 : 231;
    if (kind == 2) { caps[26] = 1; caps[28] = 5; }
    return VG_HID_OK;
}
F(HidD_GetHidGuid) { *P(Guid, 0) = (Guid){ 0x4d1e55b2, 0xf16f, 0x11cf, { 0x88, 0xcb, 0, 0x11, 0x11, 0, 0, 0x30 } }; return 0; }
F(hid_no) { set_err(c, 1167); return 0; }
F(hidp_no) { return 0xc0110001u; }                    // HIDP_STATUS_INVALID_PREPARSED_DATA

#define E(d, n) { d, #n, f_##n, NULL }
#define H(n) { "hid", #n, f_hid_no, NULL }
#define HP(n) { "hid", #n, f_hidp_no, NULL }
const Api api_dinput[] = {
    E("dinput8", DirectInput8Create), { "dinput8", "DllGetClassObject", f_class_object, NULL }, { "dinput8", "DllCanUnloadNow", f_ok, NULL }, { "dinput8", "DllRegisterServer", f_ok, NULL }, { "dinput8", "DllUnregisterServer", f_ok, NULL },
    E("dinput", DirectInputCreateA), E("dinput", DirectInputCreateW), E("dinput", DirectInputCreateEx), { "dinput", "DllGetClassObject", f_class_object, NULL }, { "dinput", "DllCanUnloadNow", f_ok, NULL },
    E("hid", HidD_GetHidGuid), H(HidD_GetAttributes), H(HidD_GetPreparsedData), H(HidD_FreePreparsedData), H(HidD_GetProductString), H(HidD_GetManufacturerString), H(HidD_GetSerialNumberString), H(HidD_GetIndexedString),
    H(HidD_GetFeature), H(HidD_SetFeature), H(HidD_GetInputReport), H(HidD_SetOutputReport), H(HidD_GetNumInputBuffers), H(HidD_SetNumInputBuffers), H(HidD_FlushQueue), H(HidD_GetPhysicalDescriptor),
    E("hid", HidP_MaxDataListLength), E("hid", HidP_InitializeReportForID), E("hid", HidP_GetData), E("hid", HidP_SetUsageValueArray),
    E("hid", HidP_GetCaps), E("hid", HidP_GetButtonCaps), E("hid", HidP_GetValueCaps), E("hid", HidP_GetSpecificButtonCaps), E("hid", HidP_GetSpecificValueCaps), E("hid", HidP_GetUsages), E("hid", HidP_GetUsagesEx), E("hid", HidP_GetUsageValue), E("hid", HidP_GetScaledUsageValue),
    E("hid", HidP_GetUsageValueArray), E("hid", HidP_GetLinkCollectionNodes), HP(HidP_SetUsages), E("hid", HidP_SetUsageValue), E("hid", HidP_SetScaledUsageValue), E("hid", HidP_MaxUsageListLength),
    { 0 } };
