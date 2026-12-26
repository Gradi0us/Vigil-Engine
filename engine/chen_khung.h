#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#ifndef _MSC_VER
// screen.h trước đây tìm thấy tệp cùng tên qua -I../core.
#include "../core/nhip.h"
#endif

typedef enum {
    FM_OK, FM_OFF, FM_START, FM_CUT, FM_DATA, FM_HUD, FM_SHADER,
    FM_RESET, FM_CADENCE, FM_LATE, FM_BUSY, FM_HOLES, FM_SURFACE
} FluidReason;

// Mốc đơn điệu tính bằng ns. Đổi generation khi đổi đích, cỡ hoặc miền màu.
typedef struct {
    uint64_t time, period, refresh, budget, generation;
    unsigned mode;
    bool surface, scene, depth, matrix, hud, shaders, cut, video, fov_jump;
} FluidFrame;

typedef struct {
    uint64_t real, generated, submitted, dropped;
} FluidCounts;

// Phản hồi trình về muộn, chừa một giây trước khi chốt cửa sổ.
typedef struct {
    uint64_t start;
    uint32_t real, submitted, displayed, generated, measured;
    uint32_t missed, rejected, late, throttled;
    uint64_t gpu_ns;
} FluidWindow;

typedef struct {
    FluidWindow slots[3];
    uint64_t epoch;
    bool active;
} FluidMeter;

static inline FluidWindow *fluid_window(FluidMeter *m, uint64_t time) {
    if (!m->active || time < m->epoch) return NULL;
    uint64_t second = (time - m->epoch) / 1000000000;
    FluidWindow *w = &m->slots[second % 3];
    uint64_t start = m->epoch + second * 1000000000;
    if (w->start > start) return NULL;
    if (w->start != start) *w = (FluidWindow){ .start = start };
    return w;
}

typedef struct {
    FluidFrame prev;
    uint64_t target, serial, present, window, last_sent;
    FluidCounts current, second;
    bool valid, started, pending;
} FluidClock;

typedef struct {
    uint64_t source, generation, middle, real;
    FluidReason reason;
} FluidPlan;

typedef struct {
    uint64_t source, generation, ready;
    uint32_t pixels, holes;
    bool complete;
} FluidResult;

// Đích thử nhận ngay hoặc từ chối trước acquire. Không chờ khi thiếu khe.
typedef bool (*FluidSubmit)(void *ctx, uint64_t id, uint64_t source,
                            uint64_t target, bool generated);
FluidReason fluid_scene(const FluidFrame *f);
FluidPlan fluid_begin(FluidClock *c, FluidFrame frame);
FluidReason fluid_submit(FluidClock *c, FluidPlan plan, FluidResult result,
                         uint64_t now, FluidSubmit submit, void *ctx);
