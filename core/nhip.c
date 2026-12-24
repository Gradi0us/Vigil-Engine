#include "nhip.h"
#include <math.h>
#include <string.h>

nhip_ledger *nhip_create(void *shared, size_t bytes, uint64_t hz) {
    nhip_ledger *l = shared;
    if (!l || bytes < sizeof(*l) || ((uintptr_t)shared & 63) || !hz) return NULL;
    l->bytes = sizeof(*l);
    l->hz = hz;
    atomic_store_explicit(&l->version, NHIP_VERSION, memory_order_release);
    return l;
}

nhip_ledger *nhip_attach(void *shared, size_t bytes) {
    nhip_ledger *l = shared;
    if (!l || bytes < sizeof(*l) || ((uintptr_t)shared & 63)) return NULL;
    if (atomic_load_explicit(&l->version, memory_order_acquire) != NHIP_VERSION) return NULL;
    return l->bytes == sizeof(*l) && l->hz ? l : NULL;
}

static nhip_slot *slot(const nhip_ledger *l, uint64_t frame) {
    return (nhip_slot *)&l->slot[frame % NHIP_FRAMES];
}

void nhip_open(nhip_ledger *l, uint64_t frame, uint64_t now) {
    nhip_slot *s = slot(l, frame);
    atomic_store_explicit(&s->frame, 0, memory_order_relaxed);
    atomic_thread_fence(memory_order_release); // người đọc thấy số mới thì cũng thấy ô đã đóng
    for (int i = 0; i < NHIP_FIELDS; i++) atomic_store_explicit(&s->v[i], 0, memory_order_relaxed);
    atomic_store_explicit(&s->v[NHIP_BEGIN], now, memory_order_relaxed);
    atomic_store_explicit(&s->frame, frame + 1, memory_order_release);
}

// Một người ghi rất chậm có thể cộng vào ô vừa đổi khung. Khi đó một số đo lệch đi, hình không đổi.
void nhip_add(nhip_ledger *l, uint64_t frame, nhip_field f, uint64_t ticks) {
    nhip_slot *s = slot(l, frame);
    if (atomic_load_explicit(&s->frame, memory_order_acquire) == frame + 1)
        atomic_fetch_add_explicit(&s->v[f], ticks, memory_order_relaxed);
}

void nhip_mark(nhip_ledger *l, uint64_t frame, nhip_field f, uint64_t now) {
    nhip_slot *s = slot(l, frame);
    if (atomic_load_explicit(&s->frame, memory_order_acquire) == frame + 1)
        atomic_store_explicit(&s->v[f], now, memory_order_release);
}

bool nhip_read(const nhip_ledger *l, uint64_t frame, uint64_t out[NHIP_FIELDS]) {
    nhip_slot *s = slot(l, frame);
    if (atomic_load_explicit(&s->frame, memory_order_acquire) != frame + 1) return false;
    for (int i = 0; i < NHIP_FIELDS; i++) out[i] = atomic_load_explicit(&s->v[i], memory_order_relaxed);
    atomic_thread_fence(memory_order_acquire);
    return atomic_load_explicit(&s->frame, memory_order_relaxed) == frame + 1;
}

// Đoạn ngắn và nhiều vòng tốt hơn đoạn dài: cảnh trôi trong vài trăm khung, nên hai bên phải nằm sát nhau.
nt_config nt_defaults(void) {
    return (nt_config){ .block = 32, .settle = 4, .min_rounds = 10, .max_rounds = 30, .min_gain = .01, .t_keep = 3.5, .guard = .15 };
}

static void start(nt_conductor *c) {
    c->part = c->frames = 0;
    memset(c->sum, 0, sizeof(c->sum));
    memset(c->kept, 0, sizeof(c->kept));
}

static void next(nt_conductor *c) {
    c->trying = -1;
    for (int i = 0; i < c->knobs; i++) if (c->verdict[i] == NT_UNTRIED) { c->trying = i; break; }
    c->rounds = c->strikes = 0;
    c->g1 = c->g2 = 0;
    start(c);
}

void nt_init(nt_conductor *c, int knobs, nt_config cfg) {
    memset(c, 0, sizeof(*c));
    c->cfg = cfg;
    c->strikes_needed = 1;
    c->knobs = knobs < 0 ? 0 : knobs > NT_KNOBS ? NT_KNOBS : knobs;
    next(c);
}

static void settle_verdict(nt_conductor *c, nt_verdict v, double gain) {
    c->verdict[c->trying] = v;
    c->gain[c->trying] = gain;
    if (v == NT_ON) c->on |= 1u << c->trying;
    next(c);
}

// Thứ tự A B B A khử phần trôi đều của cảnh và của nhiệt độ, vì mỗi bên có tâm thời gian trùng nhau.
uint32_t nt_frame(nt_conductor *c, double ms) {
    if (c->trying < 0) return c->on;
    const uint32_t bit = 1u << c->trying;
    if (++c->frames > c->cfg.settle && ms > 0 && isfinite(ms)) {
        // Khung giật (nạp cảnh, lưu game) không nói gì về công tắc: chặn trên ở 3 lần trung bình của đoạn.
        double m = c->kept[c->part] ? c->sum[c->part] / c->kept[c->part] : ms;
        c->sum[c->part] += ms > 3 * m ? 3 * m : ms;
        c->kept[c->part]++;
    }
    if (c->frames >= c->cfg.block) {
        int p = c->part;
        c->mean[p] = c->kept[p] ? c->sum[p] / c->kept[p] : 0;
        c->frames = 0;
        if ((p == 1 || p == 2) && c->mean[p] > c->mean[0] * (1 + c->cfg.guard)) {
            // Tắt ngay. Một đoạn chậm có thể chỉ vì máy bận, nên nơi nào nhiễu nhiều thì đòi lặp lại, và lặp lại nhiều hơn số vòng êm, mới kết là có hại.
            if (++c->strikes >= c->strikes_needed && c->strikes > c->rounds * (c->strikes_needed > 1)) settle_verdict(c, NT_HARMFUL, 1 - c->mean[p] / c->mean[0]);
            else if (c->strikes > c->cfg.max_rounds) settle_verdict(c, NT_OFF, 0);
            else start(c);
        } else if (++c->part == 4) {
            double a = (c->mean[0] + c->mean[3]) / 2, b = (c->mean[1] + c->mean[2]) / 2, g = a > 0 ? 1 - b / a : 0;
            c->g1 += g;
            c->g2 += g * g;
            int n = ++c->rounds;
            double avg = c->g1 / n, var = n > 1 ? (c->g2 - n * avg * avg) / (n - 1) : 0;
            // Phương sai của vài vòng đầu có thể tình cờ quá nhỏ, nên không tin mức nào dưới 0,4%.
            double se = sqrt((var > 1.6e-5 ? var : 1.6e-5) / n), t = avg / se;
            if (n >= c->cfg.min_rounds && t >= c->cfg.t_keep && avg >= c->cfg.min_gain) settle_verdict(c, NT_ON, avg);
            else if (n >= c->cfg.min_rounds && (t <= -2 || avg + 2 * se < c->cfg.min_gain)) settle_verdict(c, NT_OFF, avg);
            else if (n >= c->cfg.max_rounds) settle_verdict(c, NT_OFF, avg);
            else start(c);
        }
    }
    if (c->trying < 0) return c->on;
    return c->part == 1 || c->part == 2 ? c->on | (c->trying >= 0 ? 1u << c->trying : bit) : c->on;
}

bool nt_done(const nt_conductor *c) { return c->trying < 0; }

void nt_retry(nt_conductor *c, int knob) {
    if (knob < 0 || knob >= c->knobs) return;
    bool idle = c->trying < 0;
    if (knob == c->trying) { next(c); return; }
    c->on &= ~(1u << knob);
    c->verdict[knob] = NT_UNTRIED;
    if (idle) next(c); else start(c), c->rounds = c->strikes = 0, c->g1 = c->g2 = 0; // mốc A vừa đổi, đo lại từ đầu
}

void nt_preset(nt_conductor *c, int knob, nt_verdict v, double gain) {
    if (knob < 0 || knob >= c->knobs || v == NT_UNTRIED) return;
    c->verdict[knob] = v;
    c->gain[knob] = gain;
    if (v == NT_ON) c->on |= 1u << knob; else c->on &= ~(1u << knob);
    next(c);
}

void nhip_pace_init(nhip_pacer *p, double interval_ms, double max_hold_ms) {
    *p = (nhip_pacer){ .interval = interval_ms, .last = -1, .max_hold = max_hold_ms };
}

double nhip_pace(nhip_pacer *p, double ready) {
    if (p->last < 0) return p->last = ready;
    double at = p->last + p->interval, hold = at - ready;
    if (hold < 0) at = ready, hold = 0;                                  // muộn: đưa lên ngay
    if (hold > p->max_hold) at = ready + p->max_hold, hold = p->max_hold; // không giữ ảnh quá lâu
    // Giữ một khoảng đệm nhỏ: đệm hụt thì nhịp giãn ra, đệm dư thì nhịp thu lại, nên FPS không bị ghìm.
    p->cushion += .1 * (hold - p->cushion);
    p->interval += .02 * (at - p->last - p->interval) + .02 * (p->max_hold * .35 - p->cushion);
    if (p->interval < 1) p->interval = 1;
    return p->last = at;
}
