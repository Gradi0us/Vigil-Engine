// Bộ ghép SPIR-V dùng chung cho các bộ dịch shader. Mỗi phần của module là một mảng từ riêng, cuối cùng nối lại đúng thứ tự.
#pragma once
#include "d3d.h"
#include <spirv/unified1/spirv.h>
#include <spirv/unified1/GLSL.std.450.h>

enum { SPV_CAPS, SPV_EXTS, SPV_IMPORTS, SPV_MODEL, SPV_ENTRY, SPV_MODES, SPV_NAMES, SPV_DECOS, SPV_GLOBALS, SPV_CODE, SPV_SECTIONS };
typedef struct { u32 *w; size_t n, cap; } SpvBuf;
typedef struct { SpvBuf s[SPV_SECTIONS]; u32 next; u32 *hash; u32 hash_n, hash_cap; u32 glsl; bool oom; } Spv; // hash: vị trí + 1 của các kiểu và hằng trong SPV_GLOBALS để không khai hai lần

static inline void spv_put(Spv *m, int sec, u32 v) {
    SpvBuf *b = &m->s[sec];
    if (b->n == b->cap) { size_t cap = b->cap ? b->cap * 2 : 256; u32 *w = realloc(b->w, cap * 4); if (!w) { m->oom = true; b->n = 0; return; } b->w = w; b->cap = cap; }
    b->w[b->n++] = v;
}
static inline u32 spv_id(Spv *m) { return m->next++; }
static inline void spv_op(Spv *m, int sec, int op, int n, const u32 *a) { spv_put(m, sec, (u32)(n + 1) << 16 | (u32)op); for (int k = 0; k < n; k++) spv_put(m, sec, a[k]); }
#define SPV_N(...) ((int)(sizeof((u32[]){ __VA_ARGS__ }) / 4))
#define SPV_OP(m, sec, op, ...) spv_op(m, sec, op, SPV_N(__VA_ARGS__), (u32[]){ __VA_ARGS__ })
// Lệnh có kết quả: OP type result args...
static inline u32 spv_val(Spv *m, int op, u32 type, int n, const u32 *a) {
    u32 id = spv_id(m); spv_put(m, SPV_CODE, (u32)(n + 3) << 16 | (u32)op); spv_put(m, SPV_CODE, type); spv_put(m, SPV_CODE, id);
    for (int k = 0; k < n; k++) spv_put(m, SPV_CODE, a[k]);
    return id;
}
#define SPV_VAL(m, op, type, ...) spv_val(m, op, type, SPV_N(__VA_ARGS__), (u32[]){ __VA_ARGS__ })
static inline u32 spv_glsl(Spv *m, u32 type, u32 fn, int n, const u32 *a) { // GLSL.std.450
    u32 id = spv_id(m); spv_put(m, SPV_CODE, (u32)(n + 5) << 16 | SpvOpExtInst); spv_put(m, SPV_CODE, type); spv_put(m, SPV_CODE, id); spv_put(m, SPV_CODE, m->glsl); spv_put(m, SPV_CODE, fn);
    for (int k = 0; k < n; k++) spv_put(m, SPV_CODE, a[k]);
    return id;
}
#define SPV_GLSL(m, type, fn, ...) spv_glsl(m, type, fn, SPV_N(__VA_ARGS__), (u32[]){ __VA_ARGS__ })
static inline int spv_str(u32 *out, const char *s) { size_t n = strlen(s) / 4 + 1; memset(out, 0, n * 4); memcpy(out, s, strlen(s)); return (int)n; } // trả số từ
static inline void spv_text(Spv *m, int sec, int op, int n, const u32 *before, const char *s) { // OpName, OpExtension...
    u32 w[80]; char cut[256]; snprintf(cut, sizeof cut, "%s", s); int k = spv_str(w, cut);
    spv_put(m, sec, (u32)(1 + n + k) << 16 | (u32)op); for (int i = 0; i < n; i++) spv_put(m, sec, before[i]); for (int i = 0; i < k; i++) spv_put(m, sec, w[i]);
}
// Kiểu và hằng: trùng thì trả số cũ. has_type: lệnh dạng OP type result ... (hằng), không thì OP result ... (kiểu)
static inline u32 spv_unique(Spv *m, int op, bool has_type, int n, const u32 *a) {
    u32 h = (u32)op * 2654435761u + (u32)n; for (int k = 0; k < n; k++) h = (h ^ a[k]) * 16777619u;
    h ^= h >> 15; int at = has_type ? 2 : 1; u32 len = (u32)n + 2;
    if (m->hash_n * 2 >= m->hash_cap) {
        u32 cap = m->hash_cap ? m->hash_cap * 2 : 512, *t = calloc(cap * 2ul, 4); if (!t) { m->oom = true; return 1; }
        for (u32 k = 0; k < m->hash_cap; k++) if (m->hash[2 * k]) { u32 j = m->hash[2 * k + 1]; while (t[2 * (j & (cap - 1))]) j++; t[2 * (j & (cap - 1))] = m->hash[2 * k]; t[2 * (j & (cap - 1)) + 1] = m->hash[2 * k + 1]; }
        free(m->hash); m->hash = t; m->hash_cap = cap;
    }
    u32 j = h;
    for (; m->hash[2 * (j & (m->hash_cap - 1))]; j++) {
        const u32 *e = &m->hash[2 * (j & (m->hash_cap - 1))], *w = m->s[SPV_GLOBALS].w + e[0] - 1; if (e[1] != h || w[0] != (len << 16 | (u32)op)) continue;
        bool same = true; for (int k = 0; same && k < n; k++) same = w[1 + k + (k + 1 >= at)] == a[k];
        if (same) return w[at];
    }
    u32 id = spv_id(m), pos = (u32)m->s[SPV_GLOBALS].n; spv_put(m, SPV_GLOBALS, len << 16 | (u32)op);
    for (int k = 0; k < n; k++) { if (k + 1 == at) spv_put(m, SPV_GLOBALS, id); spv_put(m, SPV_GLOBALS, a[k]); }
    if (n + 1 == at) spv_put(m, SPV_GLOBALS, id);
    m->hash[2 * (j & (m->hash_cap - 1))] = pos + 1; m->hash[2 * (j & (m->hash_cap - 1)) + 1] = h; m->hash_n++;
    return id;
}
#define SPV_TYPE(m, op, ...) spv_unique(m, op, false, SPV_N(__VA_ARGS__), (u32[]){ __VA_ARGS__ })
static inline u32 spv_void(Spv *m) { return spv_unique(m, SpvOpTypeVoid, false, 0, NULL); }
static inline u32 spv_bool(Spv *m) { return spv_unique(m, SpvOpTypeBool, false, 0, NULL); }
static inline u32 spv_int(Spv *m, int bits, bool sign) { return SPV_TYPE(m, SpvOpTypeInt, (u32)bits, sign); }
static inline u32 spv_float(Spv *m, int bits) { return SPV_TYPE(m, SpvOpTypeFloat, (u32)bits); }
static inline u32 spv_vec(Spv *m, u32 elem, int n) { return n == 1 ? elem : SPV_TYPE(m, SpvOpTypeVector, elem, (u32)n); }
static inline u32 spv_ptr(Spv *m, int storage, u32 type) { return SPV_TYPE(m, SpvOpTypePointer, (u32)storage, type); }
static inline u32 spv_const(Spv *m, u32 type, u32 v) { return spv_unique(m, SpvOpConstant, true, 2, (u32[]){ type, v }); }
static inline u32 spv_u(Spv *m, u32 v) { return spv_const(m, spv_int(m, 32, false), v); }
static inline u32 spv_i(Spv *m, i32 v) { return spv_const(m, spv_int(m, 32, true), (u32)v); }
static inline u32 spv_f(Spv *m, float v) { u32 b; memcpy(&b, &v, 4); return spv_const(m, spv_float(m, 32), b); }
static inline u32 spv_var(Spv *m, int storage, u32 type) { u32 id = spv_id(m); SPV_OP(m, SPV_GLOBALS, SpvOpVariable, spv_ptr(m, storage, type), id, (u32)storage); return id; } // biến toàn cục; nhớ kê vào OpEntryPoint
static inline void spv_cap(Spv *m, int cap) { SpvBuf *b = &m->s[SPV_CAPS]; for (size_t k = 1; k < b->n; k += 2) if (b->w[k] == (u32)cap) return; SPV_OP(m, SPV_CAPS, SpvOpCapability, (u32)cap); }
static inline void spv_ext(Spv *m, const char *name) { spv_text(m, SPV_EXTS, SpvOpExtension, 0, NULL, name); }
static inline void spv_name(Spv *m, u32 id, const char *s) { spv_text(m, SPV_NAMES, SpvOpName, 1, &id, s); }
#define SPV_DECO(m, id, ...) SPV_OP(m, SPV_DECOS, SpvOpDecorate, id, __VA_ARGS__)
// Chỉ áp dụng cho biến Input của fragment shader.
static inline void spv_interpolation(Spv *m, Shader *s, u32 id, u32 mode) {
    if (mode == 1) SPV_DECO(m, id, SpvDecorationFlat);
    if (mode == 4 || mode == 5 || mode == 7) SPV_DECO(m, id, SpvDecorationNoPerspective);
    if (mode == 3 || mode == 5) SPV_DECO(m, id, SpvDecorationCentroid);
    if (mode == 6 || mode == 7) {
        spv_cap(m, SpvCapabilitySampleRateShading);
        SPV_DECO(m, id, SpvDecorationSample);
        s->sample_rate = true;
    }
}
#define SPV_DECO_M(m, id, member, ...) SPV_OP(m, SPV_DECOS, SpvOpMemberDecorate, id, member, __VA_ARGS__)

static inline void spv_begin(Spv *m) { memset(m, 0, sizeof *m); m->next = 1; m->glsl = spv_id(m); spv_cap(m, SpvCapabilityShader); spv_text(m, SPV_IMPORTS, SpvOpExtInstImport, 1, &m->glsl, "GLSL.std.450"); }
static inline void spv_drop(Spv *m) { for (int k = 0; k < SPV_SECTIONS; k++) free(m->s[k].w); free(m->hash); memset(m, 0, sizeof *m); }
static inline u32 *spv_finish(Spv *m, size_t *words) { // nối các phần; tự thêm OpMemoryModel nếu chưa có. NULL nếu hết bộ nhớ
    if (!m->s[SPV_MODEL].n) SPV_OP(m, SPV_MODEL, SpvOpMemoryModel, SpvAddressingModelLogical, SpvMemoryModelGLSL450);
    size_t n = 5; for (int k = 0; k < SPV_SECTIONS; k++) n += m->s[k].n;
    u32 *w = m->oom ? NULL : malloc(n * 4); size_t at = 5;
    if (w) { w[0] = SpvMagicNumber; w[1] = 0x00010600; w[2] = 0; w[3] = m->next; w[4] = 0; for (int k = 0; k < SPV_SECTIONS; k++) if (m->s[k].n) { memcpy(w + at, m->s[k].w, m->s[k].n * 4); at += m->s[k].n; } }
    *words = w ? n : 0; spv_drop(m); return w;
}
