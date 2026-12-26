#include "canh.h"
#include <string.h>

void scene_size_add(SceneCounts *c, unsigned w, unsigned h) {
    if (!w || !h) return;
    for (unsigned i = 0; i < c->sizes; i++)
        if (c->size[i].w == w && c->size[i].h == h) return;
    if (c->sizes == SCENE_SIZES) { c->overflow = 1; return; }
    c->size[c->sizes].w = w;
    c->size[c->sizes++].h = h;
}

void scene_count_add(SceneCounts *dst, const SceneCounts *src) {
    dst->lists += src->lists;
    dst->draws += src->draws;
    dst->passes += src->passes;
    dst->overflow |= src->overflow;
    for (unsigned i = 0; i < src->sizes; i++)
        scene_size_add(dst,src->size[i].w,src->size[i].h);
}

void scene_tally(SceneSummary *s, const SceneCounts *c, const char *reason) {
    unsigned i = 0;
    while (i < s->used && strcmp(s->row[i].reason,reason)) i++;
    if (i >= SCENE_REASONS-1) { i = SCENE_REASONS-1; reason = "khác"; }
    if (i == s->used) s->row[s->used++].reason = reason;
    s->frames++;
    s->row[i].frames++;
    s->row[i].lists += c->lists;
    s->row[i].draws += c->draws;
    s->row[i].passes += c->passes;
    scene_count_add(&s->total,c);
}

// Dấu hiệu để quan sát. Riêng phép nhân ghi w chưa chứng minh được phép chiếu.
uint32_t scene_shader(const uint32_t *words, uint32_t n) {
    if (!words || n < 2 || words[1] != n || (words[0] & 65535) > 0x50) return 0;
    unsigned stage = words[0] >> 16;
    if (stage > 1) return 0;
    bool screen_xy = false;
    uint32_t pos = UINT32_MAX, flags = 0, temp[64] = {0};
    for (uint32_t i = 2; i < n;) {
        const uint32_t *p = words+i;
        unsigned len = p[0] >> 24 & 127, op = p[0] & 2047;
        if (!len || len > n-i) return 0;
        i += len;
        if (!stage) {
            if (op == 100 && len == 4 && p[3] == 1 && (p[1] & 0x30)) screen_xy = true;
            if (op == 11 || op == 12 || op == 46 || (op >= 69 && op <= 74) ||
                op == 108 || op == 109 || (op >= 122 && op <= 128)) flags |= SC_UNSAFE;
            if (op == 45) flags |= SC_LOAD;
            if (op == 61) flags |= SC_DIMENSIONS;
            continue;
        }
        if (op == 103 && len == 4 && p[3] == 1) { pos = p[2]; continue; }
        // Chỉ theo w trên đoạn thẳng, không suy qua nhánh hoặc địa chỉ động.
        if (op == 2 || op == 3 || op == 4 || op == 5 || op == 18 || op == 21 ||
            op == 22 || op == 31 || op == 48 || op == 63 || op == 76) return 0;
        if (len < 3 || !(p[1] & 128)) continue;
        uint32_t dst = p[1] & ~0xf0u, value = 0;
        if (op == 54 && ((len == 8 && p[3] == 0x4002 && p[7] == 0x3f800000) ||
                         (len == 5 && p[3] == 0x4001 && p[4] == 0x3f800000))) value = SC_FLAT;
        else if (op == 56 && len == 7 && (p[1] & 240) == 240) value = SC_PERSPECTIVE;
        else if (op == 54 && len == 5 && p[3] == 0x100e46 && p[4] < 64) value = temp[p[4]];
        if (dst == 0x100002 && p[2] < 64) temp[p[2]] = value;
        if (dst == 0x102002 && p[2] == pos) {
            if (flags || !value) return 0;
            flags = value;
        }
    }
    if (screen_xy && !(flags & SC_LOAD)) flags |= SC_UNSAFE;
    return flags;
}

// Chỉ nhận phép chép từng texel có kiểm tra cả x và y. Không có atomic,
// bộ nhớ nhóm, rào hay đọc ngoài t0. Các thanh ghi bên dưới thuộc DXBC SM5.
bool scene_compute(const uint32_t *w, uint32_t n, uint32_t *tx, uint32_t *ty) {
    static const uint32_t inputs[] = {
        0x100086a, 0x4001858,0x107000,0,0x5555, 0x400189c,0x11e000,0,0x5555,
        0x200005f,0x20032, 0x2000068,2, 0x400009b
    };
    static const uint32_t body[] = {
        0x700103d,0x100032,0,0x4001,0,0x107e46,0, // kích thước t0
        0x600004f,0x100012,1,0x20006,0x100006,0,
        0x600004f,0x100012,0,0x20556,0x100556,0,
        0x7000001,0x100012,0,0x100006,1,0x100006,0,
        0x304001f,0x10000a,0, // cả hai trục nằm trong ảnh
        0x4000036,0x100032,0,0x20046,
        0x8000036,0x100042,0,0x4002,0,0,0,0,
        0x5000036,0x1000b2,0,0x100846,0,
        0x8000036,0x100042,0,0x4002,0,0,0,0,
        0x700002d,0x1000f2,0,0x100e46,0,0x107e46,0,
        0x60000a4,0x11e0f2,0,0x20546,0x100e46,0,
        0x1000015,0x100003e
    };
    unsigned at = 2 + sizeof inputs/sizeof *inputs;
    if (!w || n != at+3+sizeof body/sizeof *body || w[0] != 0x50050 || w[1] != n ||
        memcmp(w+2,inputs,sizeof inputs) || memcmp(w+at+3,body,sizeof body) ||
        !w[at] || w[at] > 1024 || !w[at+1] || w[at+1] > 1024/w[at] || w[at+2] != 1) return false;
    *tx = w[at]; *ty = w[at+1];
    return true;
}

// Nhận chuỗi resinfo -> utof -> nhân vị trí -> nhân nghịch đảo -> ftoi -> ld.
// Chỉ sửa bản sao riêng. Từ chối khi không biết chắc hai trục và thanh ghi.
bool scene_patch_post(uint32_t *w, uint32_t n, int mode, int ratio, SceneImage *logical, uint32_t *sources) {
    if (!w || !logical || n < 2 || w[0] != 0x50 || w[1] != n ||
        mode < 2 || !optics_ratio(ratio) || ratio == 100) return false;
    uint32_t reg = UINT32_MAX, pos = UINT32_MAX, at = 0;
    int step = 0;
    uint32_t xy = UINT32_MAX, loads = 0;
    bool zero = false, overwritten = false, combine = false;
    for (uint32_t i = 2; i < n;) {
        uint32_t *p = w+i;
        unsigned len = p[0] >> 24 & 127, op = p[0] & 2047;
        if (!len || len > n-i || (p[0] & 0x80000000u)) return false;
        i += len;
        if (!step && (op == 106 || op == 88 || op == 101 || op == 104)) continue;
        if (!step && op == 100 && len == 4 && p[3] == 1 && p[1] == 0x101032) {
            pos = p[2]; continue;
        }
        if (!step && op == 61 && len == 7 && p[1] == 0x100032 && p[3] == 0x4001 &&
            !p[4] && p[5] == 0x107e46 && !p[6]) { reg = p[2]; step++; continue; }
        if (step >= 1 && step <= 4) {
            if (len < 5 || p[1] != 0x100032 || p[2] != reg) return false;
            if (step == 2) {
                if (op != 56 || len != 7 || p[3] != 0x101046 || p[4] != pos ||
                    p[5] != 0x100046 || p[6] != reg) return false;
            } else {
                if (p[3] != 0x100046 || p[4] != reg) return false;
                if (step == 3) {
                    if (op != 56 || len != 10 || p[5] != 0x4002) return false;
                    at = i-4;
                } else if (len != 5 || op != (step == 1 ? 86u : 27u)) return false;
            }
            step++; continue;
        }
        if (step != 5) return false;
        // Mỗi Load phải dùng đúng cặp xy đã đổi và mip 0. Không suy qua nhánh.
        if (!combine && op == 54 && len == 5 && p[1] == 0x100032 &&
            p[3] == 0x100046 && p[4] == reg && !overwritten) {
            xy = p[2]; zero = false; continue;
        }
        if (!combine && op == 54 && len == 8 && p[1] == 0x100042 &&
            p[2] == xy && p[3] == 0x4002 && !p[6]) { zero = true; continue; }
        if (!combine && op == 54 && len == 5 && p[1] == 0x1000b2 && p[2] == xy &&
            p[3] == 0x100846 && p[4] == xy) continue;
        if (!combine && op == 45 && len == 7 && p[3] == 0x100e46 &&
            p[4] == xy && zero && p[5] == 0x107e46 && p[6] == loads && loads <= SCENE_EXTRA) {
            if (p[1] != 0x1000f2 && p[1] != 0x1020f2) return false;
            overwritten |= p[1] == 0x1000f2 && p[2] == reg;
            loads++; xy = UINT32_MAX; zero = false; continue;
        }
        if (!loads || xy != UINT32_MAX) return false;
        combine = true;
        if (op == 54 && len == 5 && p[1] == 0x1020f2 && p[3] == 0x100e46) continue;
        if ((op == 0 || op == 56) && (len == 7 || len == 10) && p[3] == 0x100e46 &&
            (len == 7 ? p[5] == 0x100e46 : p[5] == 0x4002)) continue;
        if (op == 62 && len == 1 && i == n) { step++; continue; }
        return false;
    }
    if (step != 6 || !at) return false;
    float inv[2];
    memcpy(inv,w+at,sizeof inv);
    int size[2];
    for (int k = 0; k < 2; k++) {
        if (!(inv[k] >= 1.f/16384 && inv[k] <= 1.f/2)) return false;
        size[k] = (int)(1.f/inv[k]+0.5f);
        if (1.f/size[k] != inv[k]) return false;
        inv[k] = 1.f/optics_size(size[k],mode,ratio);
    }
    if (sources) *sources = loads;
    *logical = (SceneImage){.w=size[0],.h=size[1]};
    memcpy(w+at,inv,sizeof inv);
    return true;
}

void scene_classify(SceneDraw *d) {
    if ((d->flags & (SC_BLEND | SC_FLAT)) != (SC_BLEND | SC_FLAT) || d->count != 1 ||
        d->shader != SC_LOAD || d->depth.generation || !d->clip_w || !d->clip_h) return;
    SceneImage font = d->input[0];
    if (font.w == d->clip_w && font.h == d->clip_h &&
        font.w < d->color.w/2 && font.h < d->color.h/2) d->flags |= SC_ATLAS;
}

static bool scene_same(SceneImage a, SceneImage b) {
    return a.generation && a.generation == b.generation && a.mip == b.mip && a.layer == b.layer;
}

static int scene_writer(const SceneLog *log, SceneImage image) {
    if (image.generation) for (int i = log->n - 1; i >= 0; --i) {
        const SceneDraw *d = &log->draws[i];
        if (scene_same(image,d->color) || scene_same(image,d->depth)) return i;
        for (unsigned j = 0; j < d->n_extra; j++) if (scene_same(image,d->extra[j])) return i;
    }
    return -1;
}

void scene_add(SceneLog *log, SceneDraw d) {
    if (log->error) return;
    if (log->n >= SCENE_LIMIT || d.count > SCENE_INPUTS || d.n_extra > SCENE_EXTRA) {
        log->error = "quá giới hạn đồ thị";
        return;
    }
    d.previous = scene_writer(log,d.color);
    d.previous_z = scene_writer(log,d.depth);
    for (unsigned j = 0; j < d.n_extra; j++) d.previous_extra[j] = scene_writer(log,d.extra[j]);
    for (unsigned j = 0; j < d.count; j++) d.writer[j] = scene_writer(log,d.input[j]);
    log->draws[log->n++] = d;
}

void scene_append(SceneLog *log, const SceneLog *list) {
    if (!list || list->error) {
        log->error = list ? list->error : "thiếu danh sách";
        return;
    }
    // Phải nối lại cạnh qua biên danh sách theo thứ tự nộp.
    for (int i = 0; i < list->n; i++) scene_add(log,list->draws[i]);
}

static bool scene_full(SceneImage a, SceneImage b) {
    return a.generation && !a.mip && !a.layer && a.w == b.w && a.h == b.h;
}

static ScenePlan scene_trace(const SceneLog *log, SceneImage back) {
#define REJECT(s) return (ScenePlan){ .reason = (s) }
    if (log->error) REJECT(log->error);
    int last = scene_writer(log,back), post = last;
    while (post >= 0) {
        const SceneDraw *d = &log->draws[post];
        if (!(d->flags & SC_BLEND)) break;
        if (d->depth.generation || (d->flags & ~SC_FULL) != (SC_BLEND | SC_FLAT | SC_ATLAS) ||
            d->count != 1 || d->writer[0] >= 0) REJECT("chưa chứng minh chữ phẳng dùng atlas");
        post = d->previous;
    }
    if (last != log->n - 1 || post < 0 || post == last) REJECT("thiếu ranh giới chữ");
    const SceneDraw *p = &log->draws[post];
    if ((p->flags != (SC_FULL | SC_FLAT) && p->flags != SC_COMPUTE) || p->depth.generation || !p->count ||
        p->shader != (SC_DIMENSIONS | SC_LOAD) || p->previous >= 0 || !scene_full(p->input[0],back) || p->writer[0] < 0)
        REJECT("hậu kỳ chưa xác minh");
    int end = p->writer[0], first = end;
    const SceneImage color = p->input[0], z = log->draws[end].depth;
    if (!scene_full(z,back) || scene_same(z,back) || scene_same(color,z) || scene_same(color,back))
        REJECT("depth không khớp");
    const SceneDraw *group = &log->draws[end];
    if (p->count > 1+group->n_extra) REJECT("hậu kỳ có nguồn ngoài MRT");
    for (unsigned j = 1; j < p->count; j++) {
        if (!scene_same(p->input[j],group->extra[j-1]) || !scene_full(p->input[j],back) ||
            p->writer[j] != end) REJECT("hậu kỳ đọc sai nhóm MRT");
    }
    for (unsigned j = 0; j < group->n_extra; j++) {
        SceneImage a = group->extra[j];
        if (!scene_full(a,back) || scene_same(a,color) || scene_same(a,z) || scene_same(a,back))
            REJECT("MRT khác cỡ hoặc trùng đích");
        for (unsigned k = 0; k < j; k++) if (scene_same(a,group->extra[k])) REJECT("MRT lặp");
    }
    for (int i = end; i >= 0; i = log->draws[i].previous) {
        const SceneDraw *d = &log->draws[i];
        if (!scene_same(d->color,color) || !scene_same(d->depth,z) ||
            d->previous_z != d->previous || d->shader || d->flags != (SC_FULL | SC_PERSPECTIVE))
            REJECT("cảnh không đồng nhất hoặc chưa rõ phép chiếu");
        if (d->n_extra != group->n_extra) REJECT("MRT đổi số lượng");
        for (unsigned j = 0; j < d->n_extra; j++) {
            if (!scene_same(d->extra[j],group->extra[j]) || d->previous_extra[j] != d->previous)
                REJECT("MRT đổi đích");
        }
        if (first - i > 1) REJECT("lượt xen kẽ");
        first = i;
    }
    if (end - first < 2 || end + 1 != post) REJECT("quá ít draw hoặc có lượt xen kẽ");
    for (int i = 0; i < log->n; i++) {
        const SceneDraw *d = &log->draws[i];
        if (d->copy_src && (i != post || d->copy_src != color.generation || d->copy_dst != back.generation))
            REJECT("copy ngoài ranh giới hậu kỳ");
        if ((i < first || i > end) && d->n_extra) REJECT("MRT ngoài cảnh");
        if (d->flags & SC_UNSAFE) REJECT("tài nguyên hoặc lệnh chưa hỗ trợ");
        if (i > post && (!scene_same(d->color,back) || !(d->flags & SC_BLEND)))
            REJECT("lượt xen giữa chữ");
        if (i > end && (scene_same(d->depth,z) || scene_same(d->color,color)))
            REJECT("ghi lại sau cảnh");
        for (unsigned j = 0; j < d->count; j++) {
            SceneImage r = d->input[j];
            for (unsigned k = 0; k < group->n_extra; k++)
                if (i != post && r.generation == group->extra[k].generation) REJECT("đọc MRT ngoài chuỗi");
            if ((r.generation == color.generation && i != post) || r.generation == z.generation ||
                r.generation == back.generation) REJECT("đọc ngoài chuỗi");
            if (i >= first && i < post && d->writer[j] >= 0 && scene_full(r,back))
                REJECT("ảnh phụ cùng cỡ");
        }
    }
    return (ScenePlan){ .first = first, .post = post, .hud = post + 1 };
#undef REJECT
}

static uint64_t scene_hash(const SceneLog *g, int vw, int vh, int mode, int ratio) {
    uint64_t hash = ((uint64_t)(unsigned)vw << 32) | (unsigned)vh;
    hash = (hash * 7 + mode) * 101 + ratio;
    const unsigned char *bytes = (const unsigned char *)g->draws;
    for (size_t k = 0; k < sizeof(SceneDraw) * g->n; k++)
        hash = (hash ^ bytes[k]) * UINT64_C(1099511628211);
    return hash;
}

// Chỉ Present xác nhận một khung.
bool scene_matches(const SceneHistory *h, SceneImage back, int vw, int vh, int mode, int ratio) {
    if (h->frame.error || !h->frame.n || scene_trace(&h->frame,back).reason) return false;
    for (int k = 0; k < 2; k++) {
        if (h->slot[k].back == back.generation && h->slot[k].repeat == 3 &&
            h->slot[k].signature == scene_hash(&h->frame,vw,vh,mode,ratio)) return true;
    }
    return false;
}

ScenePlan scene_select(SceneHistory *h, SceneImage back, int vw, int vh, int mode, int ratio) {
    SceneLog *g = &h->frame;
    ScenePlan p = {0};
    if (mode < 2 || mode > 5 || !optics_ratio(ratio) || ratio >= 100 ||
        vw <= 0 || vh <= 0 || back.w <= (unsigned)vw || back.h <= (unsigned)vh ||
        back.w > 16384 || back.h > 16384 || back.layer || back.mip)
        p.reason = "không đủ điều kiện hạ cỡ";
    else p = scene_trace(g,back);
    if (p.reason) memset(h->slot,0,sizeof h->slot);
    else {
        unsigned slot = 0;
        if (h->slot[0].back != back.generation) {
            if (h->slot[1].back == back.generation) slot = 1;
            else slot = h->next++ % 2;
        }
        if (h->slot[slot].back != back.generation) {
            h->slot[slot].back = back.generation;
            h->slot[slot].repeat = 0;
        }
        uint64_t hash = scene_hash(g,vw,vh,mode,ratio);
        if (hash != h->slot[slot].signature) h->slot[slot].repeat = 0;
        h->slot[slot].signature = hash;
        if (h->slot[slot].repeat < 3) h->slot[slot].repeat++;
        if (h->slot[slot].repeat < 3) p.reason = "chờ ba khung ổn định";
        else {
            p.w = optics_size(back.w,mode,ratio);
            p.h = optics_size(back.h,mode,ratio);
        }
    }
    g->n = 0;
    g->error = NULL;
    return p;
}

static int scene_edge(int v, uint32_t a, uint32_t b, bool upper) {
    if (v <= 0 || !a) return 0;
    if ((uint32_t)v >= a) return (int)b;
    return (int)(((uint64_t)v*b + (upper ? a-1 : 0))/a);
}

SceneRect scene_rect(SceneRect r, SceneImage a, SceneImage b) {
    if (r.left >= r.right || r.top >= r.bottom) return (SceneRect){0};
    return (SceneRect){ scene_edge(r.left,a.w,b.w,false), scene_edge(r.top,a.h,b.h,false),
                        scene_edge(r.right,a.w,b.w,true), scene_edge(r.bottom,a.h,b.h,true) };
}

bool scene_viewport(SceneViewport *v, SceneImage a, SceneImage b) {
    if (!a.w || !a.h || !b.w || !b.h) return false;
    float sx = (float)b.w/a.w, sy = (float)b.h/a.h;
    v->x *= sx;
    v->y *= sy;
    v->width *= sx;
    v->height *= sy;
    return true;
}

// Chỉ chép giữa hai ảnh cùng phép đổi cỡ, không kéo giãn bằng resolve.
bool scene_transfer(SceneRect *src, SceneRect *dst, SceneImage a, SceneImage b,
                    bool resolve, unsigned ns, unsigned nd) {
    if (!ns || !nd || !a.w || !a.h || !b.w || !b.h || (resolve ? ns <= 1 || nd != 1 : ns != nd)) return false;
    if (src->right <= src->left || src->bottom <= src->top ||
        dst->right <= dst->left || dst->bottom <= dst->top ||
        src->left < 0 || src->top < 0 || dst->left < 0 || dst->top < 0 ||
        (unsigned)src->right > a.w || (unsigned)dst->right > a.w ||
        (unsigned)src->bottom > a.h || (unsigned)dst->bottom > a.h ||
        src->right-src->left != dst->right-dst->left ||
        src->bottom-src->top != dst->bottom-dst->top) return false;
    SceneRect s = scene_rect(*src,a,b), d = scene_rect(*dst,a,b);
    if (s.right <= s.left || s.bottom <= s.top || s.right-s.left != d.right-d.left ||
        s.bottom-s.top != d.bottom-d.top) return false;
    *src = s;
    *dst = d;
    return true;
}

bool scene_load(int x, int y, SceneImage a, SceneImage b, int *u, int *v) {
    if ((unsigned)x >= a.w || (unsigned)y >= a.h || !b.w || !b.h) return false;
    *u = (int)(((2ull*x+1)*b.w)/(2ull*a.w));
    *v = (int)(((2ull*y+1)*b.h)/(2ull*a.h));
    return true;
}

bool scene_groups(uint32_t *x, uint32_t *y, SceneImage a, SceneImage b,
                  uint32_t tx, uint32_t ty, bool guarded, bool atomic_op) {
    if (!tx || !ty || !a.w || !a.h || !b.w || !b.h || atomic_op ||
        (!guarded && (a.w%tx || a.h%ty || b.w%tx || b.h%ty)) ||
        *x != 1+(a.w-1)/tx || *y != 1+(a.h-1)/ty) return false;
    *x = 1+(b.w-1)/tx;
    *y = 1+(b.h-1)/ty;
    return true;
}
