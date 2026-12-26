#include "chen_khung.h"

static void advance(FluidClock *c, uint64_t now) {
    const uint64_t second = 1000000000;
    if (!c->started) {
        c->window = now;
        c->started = true;
    } else if (now >= c->window && now - c->window >= second) {
        uint64_t n = (now - c->window) / second;
        c->second = n == 1 ? c->current : (FluidCounts){0};
        c->current = (FluidCounts){0};
        c->window += n * second;
    }
}

FluidPlan fluid_begin(FluidClock *c, FluidFrame f) {
    FluidFrame a = c->prev;
    bool pair = c->valid && !c->pending;
    c->pending = true;
    advance(c, f.time);
    ++c->current.real;
    FluidPlan p = { .source = ++c->serial, .generation = f.generation,
                    .real = f.time, .reason = fluid_scene(&f) };
    c->prev = f;
    c->valid = false;
    if (p.reason != FM_OK) return p;
    uint64_t t = f.period, half = t / 2;
    if (!f.refresh || !half || t > 1000000000 || f.refresh > half + 1 ||
        f.budget > half || UINT64_MAX - f.time < t) {
        p.reason = FM_CADENCE;
        return p;
    }
    // Neo vào nguồn, không cộng dồn sai số làm tròn từng lần quét.
    uint64_t last = c->target;
    c->target = p.real = f.time + (t - half) + f.budget;
    c->valid = true;
    if (!pair) p.reason = FM_START;
    else if (a.generation != f.generation || a.refresh != f.refresh ||
             a.period != t || a.budget != f.budget) p.reason = FM_RESET;
    else {
        uint64_t gap = f.time - a.time;
        if (f.time <= a.time || gap < t - t/10 || gap > t + t/10 ||
            last >= p.real || last > f.time) {
            p.reason = FM_CADENCE;
            c->valid = false;
            p.real = f.time;
        } else {
            p.middle = last + (p.real - last) / 2;
        }
    }
    return p;
}

FluidReason fluid_submit(FluidClock *c, FluidPlan p, FluidResult r,
                         uint64_t now, FluidSubmit send, void *ctx) {
    if (p.source != c->serial || p.generation != c->prev.generation ||
        !c->pending || now < c->prev.time) return FM_RESET;
    advance(c, now);
    c->pending = false;
    if (!c->prev.surface) return FM_SURFACE;
    if (p.middle) {
        if (now > p.middle || !r.complete || r.ready > now) p.reason = FM_LATE;
        else if (r.source != p.source || r.generation != p.generation ||
                 r.ready < c->prev.time || !r.pixels) p.reason = FM_DATA;
        else if (r.holes > r.pixels / 100) p.reason = FM_HOLES;
        else if (!send(ctx, ++c->present, p.source, p.middle, true)) p.reason = FM_BUSY;
        if (p.reason == FM_OK) {
            ++c->current.generated;
            ++c->current.submitted;
        } else {
            ++c->current.dropped;
            c->valid = false;
            p.real = c->prev.time;
        }
    }
    // Khi nguồn bất ngờ nhanh lên, không hẹn B trước A đã nộp.
    if (p.real < now) p.real = now;
    if (p.real <= c->last_sent && c->present) p.real = c->last_sent + 1;
    if (!send(ctx, ++c->present, p.source, p.real, false)) {
        c->valid = false;
        return FM_SURFACE;
    }
    c->last_sent = p.real;
    ++c->current.submitted;
    return p.reason;
}
