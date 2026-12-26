#pragma once
#include <stdbool.h>
#include <stdint.h>

static inline bool optics_ratio(int p) {
    return p == 50 || p == 55 || p == 67 || p == 75 || p == 85 || p == 100;
}
static inline int optics_size(int n, int mode, int percent) {
    if (mode < 2 || percent == 100) return n;
    int pairs = (n * percent + 100) / 200;
    return pairs ? pairs * 2 : 2;
}

enum { SCENE_LIMIT = 512, SCENE_INPUTS = 8, SCENE_EXTRA = 3 };
enum { SC_FULL = 1, SC_BLEND = 2, SC_FLAT = 4, SC_ATLAS = 8,
       SC_PERSPECTIVE = 16, SC_UNSAFE = 32, SC_DIMENSIONS = 64, SC_LOAD = 128, SC_COMPUTE = 256 };
typedef struct {
    uint32_t generation, mip, layer, w, h;
} SceneImage;
typedef struct {
    SceneImage color, depth, input[SCENE_INPUTS];
    uint32_t flags, count, shader, clip_w, clip_h;
    uint32_t pipeline, pixel_shader, vertices, instances, first_vertex, first_instance;
    uint32_t indexed, base_vertex, topology;
    SceneImage extra[SCENE_EXTRA];
    uint32_t n_extra;
    uint32_t copy_src, copy_dst, copy_x, copy_y, copy_to_x, copy_to_y, copy_w, copy_h;
    int previous_extra[SCENE_EXTRA];
    int previous, previous_z, writer[SCENE_INPUTS];
} SceneDraw;
typedef struct {
    SceneDraw draws[SCENE_LIMIT];
    int n;
    const char *error;
} SceneLog;
enum { SCENE_SIZES = 16, SCENE_REASONS = 96 };
typedef struct {
    unsigned lists, draws, passes, sizes, overflow;
    struct { unsigned w, h; } size[SCENE_SIZES];
} SceneCounts;
typedef struct {
    SceneCounts total;
    unsigned frames, used;
    struct { const char *reason; unsigned frames, lists, draws, passes; } row[SCENE_REASONS];
} SceneSummary;
void scene_size_add(SceneCounts *c, unsigned w, unsigned h);
void scene_count_add(SceneCounts *dst, const SceneCounts *src);
void scene_tally(SceneSummary *s, const SceneCounts *c, const char *reason);
typedef struct {
    SceneLog frame;
    SceneCounts counts;
    SceneSummary summary;
    unsigned samples;
    uintptr_t rt, ds;
    struct { uint64_t signature; uint32_t back; unsigned repeat; } slot[2];
    unsigned next;
    uint32_t filtered;
    const char *fallback;
} SceneHistory;
typedef struct {
    int first, post, hud;
    uint32_t w, h;
    const char *reason;
} ScenePlan;

bool scene_compute(const uint32_t *words, uint32_t n, uint32_t *tx, uint32_t *ty);
bool scene_patch_post(uint32_t *words, uint32_t n, int mode, int ratio, SceneImage *logical, uint32_t *sources);
uint32_t scene_shader(const uint32_t *words, uint32_t n);
void scene_classify(SceneDraw *draw);
void scene_add(SceneLog *log, SceneDraw draw);
void scene_append(SceneLog *log, const SceneLog *list);
bool scene_matches(const SceneHistory *history, SceneImage back, int vw, int vh, int mode, int ratio);
ScenePlan scene_select(SceneHistory *history, SceneImage back, int vw, int vh, int mode, int ratio);
typedef struct { ScenePlan plan; uint32_t w, h; int draws; } SceneReport;
SceneReport scene_present(SceneHistory *history, SceneImage back, int vw, int vh, const char *api);
void scene_report(SceneReport report, const char *api);
bool scene_enabled(void);

typedef struct { int left, top, right, bottom; } SceneRect;
typedef struct { float x, y, width, height, near_z, far_z; } SceneViewport;
bool scene_viewport(SceneViewport *v, SceneImage from, SceneImage to);
bool scene_transfer(SceneRect *src, SceneRect *dst, SceneImage from, SceneImage to,
                    bool resolve, unsigned src_samples, unsigned dst_samples);
SceneRect scene_rect(SceneRect r, SceneImage from, SceneImage to);
bool scene_load(int x, int y, SceneImage from, SceneImage to, int *u, int *v);
bool scene_groups(uint32_t *x, uint32_t *y, SceneImage from, SceneImage to,
                  uint32_t tx, uint32_t ty, bool guarded, bool atomic_op);
