// Shader của Direct3D 9: mã vs_1_1 .. vs_3_0, ps_1_1 .. ps_3_0 và phần dựng hình cố định -> SPIR-V.
// Mọi thanh ghi là biến Private vec4; driver tự gỡ thành SSA. Phân nhánh của D3D9 vốn lồng đúng cấu trúc nên phát thẳng.
#include "d3d_sm3.h"
#include "d3d_spv.h"
#include <math.h>
#include <pthread.h>

enum { R_TEMP, R_INPUT, R_CONST, R_ADDR, R_RAST, R_ATTR, R_OUT, R_CONSTI, R_COLOR, R_DEPTH, R_SAMPLER, R_CONST2, R_CONST3, R_CONST4, R_CONSTB, R_LOOP, R_HALF, R_MISC, R_LABEL, R_PRED };
enum { U_POSITION, U_WEIGHT, U_INDICES, U_NORMAL, U_PSIZE, U_TEXCOORD, U_TANGENT, U_BINORMAL, U_TESS, U_POSITIONT, U_COLOR, U_FOG, U_DEPTH, U_SAMPLE, U_N };
static const char *const usage_name[U_N] = { "POSITION", "BLENDWEIGHT", "BLENDINDICES", "NORMAL", "PSIZE", "TEXCOORD", "TANGENT", "BINORMAL", "TESSFACTOR", "POSITIONT", "COLOR", "FOG", "DEPTH", "SAMPLE" };

int sm3_link(u32 usage, u32 index) {
    static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER; static u16 extra[32]; static int n = LINK_FOG + 1;
    if (usage == U_COLOR && index < 2) return LINK_COLOR + (int)index;
    if (usage == U_TEXCOORD && index < 8) return LINK_TEX + (int)index;
    if (usage == U_FOG && !index) return LINK_FOG;
    u16 key = (u16)(usage << 8 | index); int at = -1;
    pthread_mutex_lock(&mu);
    for (int k = LINK_FOG + 1; k < n; k++) if (extra[k] == key) at = k;
    if (at < 0 && n < 31) { at = n; extra[n++] = key; }
    pthread_mutex_unlock(&mu); return at;
}

typedef struct { int type, num, mod; bool rel; u32 rel_tok, sw; } Src;
typedef struct { int type, num, mod, shift; u32 mask; bool rel; u32 rel_tok; } Dst;
typedef struct { u32 op, ctl; bool pred; int n; const u32 *p; } Ins;
typedef struct { u32 usage, index, mask; int reg; bool centroid, used; } Decl;
typedef struct {
    Spv m; const ShOpts *o; Shader *out; const char *err;
    const u32 *t; size_t n; int maj, min, ver; bool ps, strict;
    u32 f, u, i, b, v2, v3, v4, i4, u4, b4, tvoid, fvoid;
    u32 var[8][32];                                 // thanh ghi rời theo loại
    u32 in, oarr, a0, aL, p0, pos, fog, pts, depth, tc[8];
    u32 cb[3], cbn[3], cbt[3];
    Decl dcl[32]; int dcl_n; Decl odcl[32]; int odcl_n; u8 samp[20]; u32 tex_used, tex_cmp, simg[20], ssmp[20], tsimg[20], tsi[20];
    struct { int reg; float v[4]; } def[256]; int def_n; struct { int reg; u32 v[4]; } defi[16]; int defi_n; struct { int reg; u32 v; } defb[16]; int defb_n;
    u32 label[2048]; /* 0..1023 hàm con, 1024..1055 ngõ vào PS theo location, 1100 PointCoord, cuối mảng: bước của vòng lặp */ u16 label_seen[2048]; bool has_rel;
    struct { u8 kind; u32 a, b, c, d; u32 save_al; } flow[64]; int depth_n;
    int color_mask, cmax, imax;
    u32 iface[400]; int iface_n; u32 main; u32 pad[2]; int pad_n; u32 bumpdot[2];
    bool dead, writes_depth, oc_used[4], uses_vpos, uses_face; u32 vpos, vface;
} C;

#define V(op, type, ...) SPV_VAL(&c->m, op, type, __VA_ARGS__)
#define G(fn, type, ...) SPV_GLSL(&c->m, type, GLSLstd450##fn, __VA_ARGS__)
#define E(op, ...) SPV_OP(&c->m, SPV_CODE, op, __VA_ARGS__)
#define KF(v) spv_f(&c->m, v)
#define KU(v) spv_u(&c->m, v)
#define KI(v) spv_i(&c->m, v)
static void fail(C *c, const char *why) { if (!c->err) c->err = why; }
static u32 kv4(C *c, float x, float y, float z, float w) { return spv_unique(&c->m, SpvOpConstantComposite, true, 5, (u32[]){ c->v4, KF(x), KF(y), KF(z), KF(w) }); }
static u32 load(C *c, u32 type, u32 p) { return V(SpvOpLoad, type, p); }
static void store(C *c, u32 p, u32 v) { E(SpvOpStore, p, v); }
static u32 ext(C *c, u32 type, u32 v, u32 k) { return V(SpvOpCompositeExtract, type, v, k); }
static u32 ex(C *c, u32 v, u32 k) { return ext(c, c->f, v, k); }
static u32 mk(C *c, u32 x, u32 y, u32 z, u32 w) { return V(SpvOpCompositeConstruct, c->v4, x, y, z, w); }
static u32 splat(C *c, u32 x) { return mk(c, x, x, x, x); }
static u32 xyz(C *c, u32 v) { return V(SpvOpVectorShuffle, c->v3, v, v, 0, 1, 2); }
static u32 v3to4(C *c, u32 v, u32 w) { return V(SpvOpCompositeConstruct, c->v4, v, w); }
static void label(C *c, u32 id) { E(SpvOpLabel, id); }
static u32 begin_types(C *c, const ShOpts *o, Shader *out, bool ps) {
    memset(c, 0, sizeof *c); spv_begin(&c->m); c->o = o; c->out = out; c->ps = ps; Spv *m = &c->m;
    c->f = spv_float(m, 32); c->u = spv_int(m, 32, false); c->i = spv_int(m, 32, true); c->b = spv_bool(m); c->tvoid = spv_void(m);
    c->v2 = spv_vec(m, c->f, 2); c->v3 = spv_vec(m, c->f, 3); c->v4 = spv_vec(m, c->f, 4); c->i4 = spv_vec(m, c->i, 4); c->u4 = spv_vec(m, c->u, 4); c->b4 = spv_vec(m, c->b, 4);
    c->fvoid = SPV_TYPE(m, SpvOpTypeFunction, c->tvoid); c->strict = o->spec[0] >> 7 & 1;
    if (o->float_controls) { spv_cap(m, SpvCapabilitySignedZeroInfNanPreserve); }
    return c->main = spv_id(m);
}
static u32 priv(C *c, u32 type, bool zero) { // biến Private, có giá trị đầu là 0
    u32 id = spv_id(&c->m), p = spv_ptr(&c->m, SpvStorageClassPrivate, type);
    if (zero) SPV_OP(&c->m, SPV_GLOBALS, SpvOpVariable, p, id, SpvStorageClassPrivate, spv_unique(&c->m, SpvOpConstantNull, true, 1, &type));
    else SPV_OP(&c->m, SPV_GLOBALS, SpvOpVariable, p, id, SpvStorageClassPrivate);
    if (c->iface_n < 400) c->iface[c->iface_n++] = id;
    return id;
}
static u32 io(C *c, int storage, u32 type) { u32 id = spv_var(&c->m, storage, type); if (c->iface_n < 400) c->iface[c->iface_n++] = id; return id; }
static u32 var(C *c, int kind, int n) { u32 *p = &c->var[kind][n & 31]; if (!*p) *p = priv(c, c->v4, true); return *p; } // kind: 0 r, 1 t, 2 oD, 3 oT, 4 oC
static u32 at(C *c, int storage, u32 elem, u32 base, u32 idx) { return V(SpvOpAccessChain, spv_ptr(&c->m, storage, elem), base, idx); }

static void add_res(C *c, ShRes r, u32 var_id) {
    ShLoc l = { 0 }; Shader *s = c->out;
    if (!c->o->locate || !c->o->locate(c->o->who, s->stage, &r, &l) || l.how != LOC_SET) return fail(c, "không có chỗ đặt tài nguyên");
    SPV_DECO(&c->m, var_id, SpvDecorationDescriptorSet, l.set); SPV_DECO(&c->m, var_id, SpvDecorationBinding, l.binding);
    ShRes *n = realloc(s->res, sizeof *n * (size_t)(s->res_n + 1)); if (!n) return fail(c, "hết bộ nhớ");
    s->res = n; n[s->res_n++] = r; if (c->iface_n < 400) c->iface[c->iface_n++] = var_id;
}
static u32 cbuf(C *c, int slot, u32 count) { // khai uniform buffer ở lần dùng đầu
    if (c->cb[slot]) return c->cb[slot];
    Spv *m = &c->m; u32 el = slot == CB_IB ? c->u4 : c->v4, arr = spv_id(m), st = spv_id(m);
    SPV_OP(m, SPV_GLOBALS, SpvOpTypeArray, arr, el, KU(count)); SPV_DECO(m, arr, SpvDecorationArrayStride, 16);
    SPV_OP(m, SPV_GLOBALS, SpvOpTypeStruct, st, arr); SPV_DECO(m, st, SpvDecorationBlock); SPV_DECO_M(m, st, 0, SpvDecorationOffset, 0);
    u32 id = spv_var(m, SpvStorageClassUniform, st); c->cb[slot] = id; c->cbn[slot] = count;
    add_res(c, (ShRes){ .cls = RES_CBV, .reg = (u32)slot, .count = 1, .size = count }, id); return id;
}
static u32 cbload(C *c, int slot, u32 idx) { u32 el = slot == CB_IB ? c->u4 : c->v4; return load(c, el, V(SpvOpAccessChain, spv_ptr(&c->m, SpvStorageClassUniform, el), c->cb[slot], KU(0), idx)); }
static u32 sys(C *c, u32 k) { cbuf(c, CB_SYS, c->o->spec[6] ? (c->ps ? FFP_SYS : FFV_SYS) : (c->ps ? SYSP_N : SYSV_N)); return cbload(c, CB_SYS, KU(k)); }

// ---- số học theo quy tắc D3D9 ----
static u32 fmul(C *c, u32 t, u32 a, u32 b) {
    u32 r = V(SpvOpFMul, t, a, b); if (!c->strict) return r;
    u32 bt = t == c->f ? c->b : spv_vec(&c->m, c->b, t == c->v4 ? 4 : t == c->v3 ? 3 : 2), z = spv_unique(&c->m, SpvOpConstantNull, true, 1, &t);
    u32 any = V(SpvOpLogicalOr, bt, V(SpvOpFOrdEqual, bt, a, z), V(SpvOpFOrdEqual, bt, b, z)); return V(SpvOpSelect, t, any, z, r);
}
static u32 fadd(C *c, u32 t, u32 a, u32 b) { return V(SpvOpFAdd, t, a, b); }
static u32 fsub(C *c, u32 t, u32 a, u32 b) { return V(SpvOpFSub, t, a, b); }
static u32 dot(C *c, u32 a, u32 b, int n) {
    if (c->strict) { u32 p = fmul(c, c->v4, a, b), s = ex(c, p, 0); for (int k = 1; k < n; k++) s = fadd(c, c->f, s, ex(c, p, (u32)k)); return s; }
    if (n == 4) return V(SpvOpDot, c->f, a, b);
    if (n == 3) return V(SpvOpDot, c->f, xyz(c, a), xyz(c, b));
    return V(SpvOpDot, c->f, V(SpvOpVectorShuffle, c->v2, a, a, 0, 1), V(SpvOpVectorShuffle, c->v2, b, b, 0, 1));
}
// Kết quả không bao giờ là vô cùng: nhờ vậy 0 nhân với nó vẫn bằng 0 mà không cần so từng phép nhân
#define BIG 3.402823466e38f
static u32 fin(C *c, u32 x) { return G(NClamp, c->f, x, KF(-BIG), KF(BIG)); }
static u32 rcp(C *c, u32 x) { return V(SpvOpSelect, c->f, V(SpvOpFOrdEqual, c->b, x, KF(0)), KF(BIG), fin(c, V(SpvOpFDiv, c->f, KF(1), x))); }
static u32 rsq(C *c, u32 x) { u32 a = G(FAbs, c->f, x); return V(SpvOpSelect, c->f, V(SpvOpFOrdEqual, c->b, a, KF(0)), KF(BIG), fin(c, G(InverseSqrt, c->f, a))); }
static u32 log2a(C *c, u32 x) { u32 a = G(FAbs, c->f, x); return V(SpvOpSelect, c->f, V(SpvOpFOrdEqual, c->b, a, KF(0)), KF(-BIG), fin(c, G(Log2, c->f, a))); }
static u32 sat(C *c, u32 t, u32 v) { u32 z = t == c->f ? KF(0) : kv4(c, 0, 0, 0, 0), o = t == c->f ? KF(1) : kv4(c, 1, 1, 1, 1); return G(NClamp, t, v, z, o); }
static u32 nrm3(C *c, u32 v3) { return V(SpvOpVectorTimesScalar, c->v3, v3, rsq(c, V(SpvOpDot, c->f, v3, v3))); }

// ---- đọc lệnh ----
static bool next_ins(C *c, size_t *at, Ins *o) {
    for (;;) {
        if (*at >= c->n) return false;
        u32 t = c->t[*at], op = t & 0xffff;
        if (op == 0xffff) return false;
        if (op == 0xfffe) { *at += 1 + (t >> 16 & 0x7fff); continue; }
        size_t left = c->n - *at - 1; int len = 0;
        if (op == 0xfffd) len = 0;
        else if (c->maj >= 2) len = (int)(t >> 24 & 15);
        else if (op == 81) len = 5;
        else while ((size_t)len < left && c->t[*at + 1 + (size_t)len] >> 31) len++;
        if ((size_t)len > left) { fail(c, "mã shader bị cụt"); return false; }
        *o = (Ins){ op, t >> 16 & 0xff, c->maj >= 2 && t >> 28 & 1, len, c->t + *at + 1 }; *at += 1 + (size_t)len; return true;
    }
}
static int reg_type(u32 t) { return (int)((t >> 28 & 7) | (t >> 8 & 0x18)); }
static int get_src(C *c, const Ins *i, int k, Src *o) { // trả chỉ số tham số kế tiếp
    if (k >= i->n) { fail(c, "lệnh thiếu tham số"); *o = (Src){ .sw = 0xe4 }; return k; }
    u32 t = i->p[k++]; *o = (Src){ reg_type(t), (int)(t & 0x7ff), (int)(t >> 24 & 15), t >> 13 & 1, 0, t >> 16 & 0xff };
    if (o->rel) { if (c->maj >= 2) { if (k < i->n) o->rel_tok = i->p[k++]; else fail(c, "thiếu thanh ghi địa chỉ"); } else o->rel_tok = 0xb0000000u; }
    return k;
}
static int get_dst(C *c, const Ins *i, int k, Dst *o) {
    if (k >= i->n) { fail(c, "lệnh thiếu thanh ghi đích"); *o = (Dst){ .mask = 0 }; return k; }
    u32 t = i->p[k++]; int sh = (int)(t >> 24 & 15); *o = (Dst){ reg_type(t), (int)(t & 0x7ff), (int)(t >> 20 & 15), sh > 7 ? sh - 16 : sh, t >> 16 & 15, t >> 13 & 1, 0 };
    if (o->rel) { if (c->maj >= 2 && k < i->n) o->rel_tok = i->p[k++]; else o->rel_tok = 0xb0000000u; }
    return k;
}

static u32 rel_index(C *c, u32 tok, int base) { // a0.x hay aL cộng số thứ tự
    u32 v; if (reg_type(tok) == R_LOOP) { if (!c->aL) c->aL = priv(c, c->i, true); v = load(c, c->i, c->aL); }
    else { if (!c->a0) c->a0 = priv(c, c->i4, true); v = ext(c, c->i, load(c, c->i4, c->a0), tok >> 16 & 3); }
    return V(SpvOpIAdd, c->i, v, KI(base));
}
static u32 clamp_index(C *c, u32 idx, u32 n) { return V(SpvOpBitcast, c->u, G(SClamp, c->i, idx, KI(0), KI((i32)n - 1))); }
static u32 const_f(C *c, int num, bool rel, u32 tok) {
    u32 v;
    if (!rel) {
        for (int k = c->def_n - 1; k >= 0; k--) if (c->def[k].reg == num) { const float *d = c->def[k].v; return kv4(c, d[0], d[1], d[2], d[3]); }
        u32 n = c->has_rel ? 256 : (u32)c->cmax + 1; if ((u32)num >= n) return kv4(c, 0, 0, 0, 0);
        cbuf(c, CB_F, n); v = cbload(c, CB_F, KU((u32)num));
    } else {
        cbuf(c, CB_F, 256); u32 idx = rel_index(c, tok, num); v = cbload(c, CB_F, clamp_index(c, idx, 256));
        for (int k = 0; k < c->def_n && k < 64; k++) { const float *d = c->def[k].v; u32 same = V(SpvOpIEqual, c->b, idx, KI(c->def[k].reg)); v = V(SpvOpSelect, c->v4, V(SpvOpCompositeConstruct, c->b4, same, same, same, same), kv4(c, d[0], d[1], d[2], d[3]), v); }
    }
    if (c->ps && c->maj < 2) v = G(FClamp, c->v4, v, kv4(c, -1, -1, -1, -1), kv4(c, 1, 1, 1, 1));
    return v;
}
static u32 const_i(C *c, int num) { // ivec4
    for (int k = 0; k < c->defi_n; k++) if (c->defi[k].reg == num) return spv_unique(&c->m, SpvOpConstantComposite, true, 5, (u32[]){ c->i4, KI((i32)c->defi[k].v[0]), KI((i32)c->defi[k].v[1]), KI((i32)c->defi[k].v[2]), KI((i32)c->defi[k].v[3]) });
    cbuf(c, CB_IB, 20); return V(SpvOpBitcast, c->i4, cbload(c, CB_IB, KU((u32)num & 15)));
}
static u32 const_b(C *c, int num) {
    for (int k = 0; k < c->defb_n; k++) if (c->defb[k].reg == num) return V(SpvOpINotEqual, c->b, KU(c->defb[k].v), KU(0));
    cbuf(c, CB_IB, 20); return V(SpvOpINotEqual, c->b, ext(c, c->u, cbload(c, CB_IB, KU(16 + ((u32)num & 15) / 4)), (u32)num & 3), KU(0));
}
static u32 pred_var(C *c) { if (!c->p0) c->p0 = priv(c, c->b4, true); return c->p0; }
static u32 swz(C *c, u32 type, u32 v, u32 sw) { return sw == 0xe4 ? v : V(SpvOpVectorShuffle, type, v, v, sw & 3, sw >> 2 & 3, sw >> 4 & 3, sw >> 6 & 3); }
static u32 reg_read(C *c, const Src *s) { // giá trị thô, chưa hoán vị
    switch (s->type) {
    case R_TEMP: case R_HALF: return load(c, c->v4, var(c, 0, s->num));
    case R_INPUT:
        if (s->rel) return load(c, c->v4, at(c, SpvStorageClassPrivate, c->v4, c->in, clamp_index(c, rel_index(c, s->rel_tok, s->num), 32)));
        return load(c, c->v4, at(c, SpvStorageClassPrivate, c->v4, c->in, KU((u32)s->num & 31)));
    case R_CONST: return const_f(c, s->num, s->rel, s->rel_tok);
    case R_CONST2: case R_CONST3: case R_CONST4: return const_f(c, s->num + (s->type - R_CONST2 + 1) * 2048, false, 0);
    case R_ADDR: if (c->ps) return load(c, c->v4, var(c, 1, s->num & 15)); if (!c->a0) c->a0 = priv(c, c->i4, true); return V(SpvOpConvertSToF, c->v4, load(c, c->i4, c->a0));
    case R_LOOP: if (!c->aL) c->aL = priv(c, c->i, true); return splat(c, V(SpvOpConvertSToF, c->f, load(c, c->i, c->aL)));
    case R_CONSTI: return V(SpvOpConvertSToF, c->v4, const_i(c, s->num));
    case R_CONSTB: { u32 b = const_b(c, s->num); return splat(c, V(SpvOpSelect, c->f, b, KF(1), KF(0))); }
    case R_MISC: if (s->num ? c->vface : c->vpos) return load(c, c->v4, s->num ? c->vface : c->vpos); break;
    case R_COLOR: return load(c, c->v4, var(c, 4, s->num & 3));
    case R_SAMPLER: return kv4(c, 0, 0, 0, 0); // chỉ số thứ tự được dùng
    case R_OUT: if (!c->ps && c->maj >= 3) return load(c, c->v4, at(c, SpvStorageClassPrivate, c->v4, c->oarr, KU((u32)s->num % 12))); break;
    }
    fail(c, "loại thanh ghi nguồn lạ"); return kv4(c, 0, 0, 0, 0);
}
static u32 src_mod(C *c, u32 v, int mod) {
#define NEG(x) V(SpvOpFNegate, c->v4, x)
    switch (mod) {
    case 1: return NEG(v);
    case 2: return fsub(c, c->v4, v, kv4(c, .5f, .5f, .5f, .5f));
    case 3: return fsub(c, c->v4, kv4(c, .5f, .5f, .5f, .5f), v);
    case 4: case 5: v = fsub(c, c->v4, fadd(c, c->v4, v, v), kv4(c, 1, 1, 1, 1)); return mod == 5 ? NEG(v) : v;
    case 6: return fsub(c, c->v4, kv4(c, 1, 1, 1, 1), v);
    case 7: case 8: v = fadd(c, c->v4, v, v); return mod == 8 ? NEG(v) : v;
    case 9: case 10: { u32 r = rcp(c, ex(c, v, mod == 9 ? 2 : 3)); return mk(c, fmul(c, c->f, ex(c, v, 0), r), fmul(c, c->f, ex(c, v, 1), r), ex(c, v, 2), ex(c, v, 3)); }
    case 11: return G(FAbs, c->v4, v);
    case 12: return NEG(G(FAbs, c->v4, v));
    }
    return v;
}
static u32 src(C *c, const Src *s) { return src_mod(c, swz(c, c->v4, reg_read(c, s), s->sw), s->mod); }

// ---- ghi đích ----
static u32 dst_ptr(C *c, const Dst *d) {
    if (c->ps && (d->type == R_RAST || d->type == R_ATTR || d->type == R_OUT)) { fail(c, "thanh ghi đích không có trong ps"); return var(c, 0, 31); }
    switch (d->type) {
    case R_TEMP: case R_HALF: return var(c, 0, d->num);
    case R_ADDR: if (c->ps) return var(c, 1, d->num & 15); break;
    case R_RAST: if (d->num == 0) return c->pos; if (d->num == 1) { if (!c->fog) c->fog = priv(c, c->v4, true); return c->fog; } if (!c->pts) c->pts = priv(c, c->v4, true); return c->pts;
    case R_ATTR: return var(c, 2, d->num & 1);
    case R_OUT: if (c->maj >= 3) return at(c, SpvStorageClassPrivate, c->v4, c->oarr, d->rel ? clamp_index(c, rel_index(c, d->rel_tok, d->num), 12) : KU((u32)d->num % 12)); return var(c, 3, d->num & 7);
    case R_COLOR: c->oc_used[d->num & 3] = true; return var(c, 4, d->num & 3);
    case R_DEPTH: c->writes_depth = true; if (!c->depth) c->depth = priv(c, c->v4, true); return c->depth;
    }
    fail(c, "loại thanh ghi đích lạ"); return var(c, 0, 31);
}
static u32 pred_mask(C *c, const Src *p) { u32 v = swz(c, c->b4, load(c, c->b4, pred_var(c)), p->sw); return p->mod == 13 ? V(SpvOpLogicalNot, c->b4, v) : v; }
static void put(C *c, const Dst *d, u32 v, const Src *pred) {
    if (d->shift) { float k = ldexpf(1, d->shift); v = V(SpvOpVectorTimesScalar, c->v4, v, KF(k)); }
    if (d->mod & 1) v = sat(c, c->v4, v);
    u32 mask = d->mask ? d->mask : 15; if (d->type == R_DEPTH || (d->type == R_RAST && d->num)) { v = splat(c, ex(c, v, mask & 1 ? 0 : mask & 2 ? 1 : mask & 4 ? 2 : 3)); mask = 15; } // oDepth, oFog, oPts chỉ có một thành phần
    u32 p = dst_ptr(c, d);
    if (mask == 15 && !pred) { store(c, p, v); return; }
    u32 old = load(c, c->v4, p); if (pred) v = V(SpvOpSelect, c->v4, pred_mask(c, pred), v, old);
    if (mask != 15) v = V(SpvOpVectorShuffle, c->v4, old, v, mask & 1 ? 4 : 0, mask & 2 ? 5 : 1, mask & 4 ? 6 : 2, mask & 8 ? 7 : 3);
    store(c, p, v);
}

// ---- lấy mẫu ảnh ----
static u32 sampled(C *c, int s, int kind) { // kind: TEX_*
    Spv *m = &c->m; bool cmp = c->tex_cmp >> s & 1 && kind != TEX_3D;
    if (!c->simg[s]) {
        int dim = kind == TEX_CUBE ? SpvDimCube : kind == TEX_3D ? SpvDim3D : SpvDim2D;
        u32 it = SPV_TYPE(m, SpvOpTypeImage, c->f, (u32)dim, cmp, 0, 0, 1, SpvImageFormatUnknown), st = spv_unique(m, SpvOpTypeSampler, false, 0, NULL);
        c->tsimg[s] = it; c->tsi[s] = SPV_TYPE(m, SpvOpTypeSampledImage, it); c->simg[s] = spv_var(m, SpvStorageClassUniformConstant, it); c->ssmp[s] = spv_var(m, SpvStorageClassUniformConstant, st);
        add_res(c, (ShRes){ .cls = RES_SRV, .dim = kind == TEX_CUBE ? DIM_CUBE : kind == TEX_3D ? DIM_3D : DIM_2D, .reg = (u32)s, .count = 1 }, c->simg[s]);
        add_res(c, (ShRes){ .cls = RES_SAMPLER, .compare = cmp, .reg = (u32)s, .count = 1 }, c->ssmp[s]);
    }
    return V(SpvOpSampledImage, c->tsi[s], load(c, c->tsimg[s], c->simg[s]), load(c, spv_unique(m, SpvOpTypeSampler, false, 0, NULL), c->ssmp[s]));
}
enum { S_IMPLICIT, S_BIAS, S_LOD, S_GRAD };
static u32 sample(C *c, int s, int kind, u32 co, bool proj, int mode, u32 a, u32 b) { // co: vec4. a: độ lệch hay mức (số), hoặc đạo hàm vec4
    if (s < 0 || s >= 20) { fail(c, "sampler lạ"); return kv4(c, 0, 0, 0, 1); }
    if (proj) co = V(SpvOpVectorTimesScalar, c->v4, co, rcp(c, ex(c, co, 3)));
    if (!c->ps && mode < S_LOD) { mode = S_LOD; a = KF(0); }
    u32 si = sampled(c, s, kind); bool cmp = c->tex_cmp >> s & 1 && kind != TEX_3D; int n = kind == TEX_2D ? 2 : 3; u32 ct = n == 2 ? c->v2 : c->v3;
#define CUT(v) (n == 2 ? V(SpvOpVectorShuffle, c->v2, v, v, 0, 1) : xyz(c, v))
    u32 at_ = CUT(co), w[8]; int k = 0; w[k++] = si; w[k++] = at_; if (cmp) w[k++] = sat(c, c->f, ex(c, co, kind == TEX_CUBE ? 3 : 2));
    if (mode == S_BIAS) { w[k++] = SpvImageOperandsBiasMask; w[k++] = a; } else if (mode == S_LOD) { w[k++] = SpvImageOperandsLodMask; w[k++] = a; } else if (mode == S_GRAD) { w[k++] = SpvImageOperandsGradMask; w[k++] = CUT(a); w[k++] = CUT(b); }
    (void)ct; bool lod = mode >= S_LOD; int op = cmp ? lod ? SpvOpImageSampleDrefExplicitLod : SpvOpImageSampleDrefImplicitLod : lod ? SpvOpImageSampleExplicitLod : SpvOpImageSampleImplicitLod;
    u32 r = spv_val(&c->m, op, cmp ? c->f : c->v4, k, w); return cmp ? splat(c, r) : r;
}
static int sampler_kind(C *c, int s) { if (c->maj < 2) return s < 8 ? (int)(c->o->spec[1] >> (2 * s) & 3) + 1 : TEX_2D; return s < 20 && c->samp[s] ? c->samp[s] : TEX_2D; }
static u32 sample_ps1(C *c, int s, u32 co, bool proj) {
    int n = proj ? (int)(c->o->spec[3] >> (3 * s) & 7) : 0;
    if (n >= 2 && n <= 4) co = V(SpvOpVectorTimesScalar, c->v4, co, rcp(c, ex(c, co, (u32)n - 1)));
    return sample(c, s, sampler_kind(c, s), co, false, S_IMPLICIT, 0, 0);
}
static u32 bump(C *c, int stage, u32 base, u32 s1) { // tọa độ + ma trận 2x2 của tầng nhân với độ lệch
    u32 m = sys(c, SYSP_BUMP + ((u32)stage & 7)), du = ex(c, s1, 0), dv = ex(c, s1, 1);
    u32 x = fadd(c, c->f, ex(c, base, 0), fadd(c, c->f, fmul(c, c->f, ex(c, m, 0), du), fmul(c, c->f, ex(c, m, 2), dv)));
    u32 y = fadd(c, c->f, ex(c, base, 1), fadd(c, c->f, fmul(c, c->f, ex(c, m, 1), du), fmul(c, c->f, ex(c, m, 3), dv)));
    return mk(c, x, y, ex(c, base, 2), ex(c, base, 3));
}
static void kill_if(C *c, u32 cond) {
    u32 yes = spv_id(&c->m), end = spv_id(&c->m); E(SpvOpSelectionMerge, end, 0); E(SpvOpBranchConditional, cond, yes, end); label(c, yes);
    if (c->o->demote) { spv_cap(&c->m, SpvCapabilityDemoteToHelperInvocation); spv_put(&c->m, SPV_CODE, 1 << 16 | SpvOpDemoteToHelperInvocation); E(SpvOpBranch, end); }
    else spv_put(&c->m, SPV_CODE, 1 << 16 | SpvOpKill);
    label(c, end);
}
static u32 any4(C *c, u32 b4) { return V(SpvOpAny, c->b, b4); }
static u32 compare(C *c, int how, u32 t, u32 a, u32 b) { static const u16 op[8] = { 0, SpvOpFOrdGreaterThan, SpvOpFOrdEqual, SpvOpFOrdGreaterThanEqual, SpvOpFOrdLessThan, SpvOpFUnordNotEqual, SpvOpFOrdLessThanEqual, 0 }; if (!op[how & 7]) { fail(c, "phép so lạ"); how = 1; } return V(op[how & 7], t, a, b); }

// ---- điều khiển luồng ----
enum { FL_IF, FL_ELSE, FL_LOOP };
static void branch_dead(C *c, u32 to) { E(SpvOpBranch, to); label(c, spv_id(&c->m)); }
static void begin_if(C *c, u32 cond) {
    if (c->depth_n >= 60) { fail(c, "lồng quá sâu"); return; }
    u32 y = spv_id(&c->m), n = spv_id(&c->m), e = spv_id(&c->m); E(SpvOpSelectionMerge, e, 0); E(SpvOpBranchConditional, cond, y, n); label(c, y);
    c->flow[c->depth_n].kind = FL_IF; c->flow[c->depth_n].a = n; c->flow[c->depth_n++].b = e;
}
static void begin_loop(C *c, u32 iv, bool loop) {
    if (c->depth_n >= 60) { fail(c, "lồng quá sâu"); return; }
    u32 cnt = priv(c, c->i, true); store(c, cnt, G(SClamp, c->i, ext(c, c->i, iv, 0), KI(0), KI(255))); u32 save = 0, step = 0;
    if (loop) { if (!c->aL) c->aL = priv(c, c->i, true); save = load(c, c->i, c->aL); store(c, c->aL, ext(c, c->i, iv, 1)); step = ext(c, c->i, iv, 2); }
    u32 h = spv_id(&c->m), t = spv_id(&c->m), body = spv_id(&c->m), cont = spv_id(&c->m), end = spv_id(&c->m);
    E(SpvOpBranch, h); label(c, h); E(SpvOpLoopMerge, end, cont, 0); E(SpvOpBranch, t); label(c, t);
    E(SpvOpBranchConditional, V(SpvOpSGreaterThan, c->b, load(c, c->i, cnt), KI(0)), body, end); label(c, body);
    c->flow[c->depth_n].kind = FL_LOOP; c->flow[c->depth_n].a = h; c->flow[c->depth_n].b = end; c->flow[c->depth_n].c = cont; c->flow[c->depth_n].d = cnt; c->flow[c->depth_n].save_al = save; c->pad[0] = step; c->label[2047 - c->depth_n] = step; c->depth_n++;
}
static void end_loop(C *c) {
    if (!c->depth_n || c->flow[c->depth_n - 1].kind != FL_LOOP) { fail(c, "endloop lạc chỗ"); return; }
    c->depth_n--; u32 cnt = c->flow[c->depth_n].d, step = c->label[2047 - c->depth_n]; E(SpvOpBranch, c->flow[c->depth_n].c); label(c, c->flow[c->depth_n].c);
    store(c, cnt, V(SpvOpISub, c->i, load(c, c->i, cnt), KI(1))); if (step) store(c, c->aL, V(SpvOpIAdd, c->i, load(c, c->i, c->aL), step));
    E(SpvOpBranch, c->flow[c->depth_n].a); label(c, c->flow[c->depth_n].b); if (c->flow[c->depth_n].save_al) store(c, c->aL, c->flow[c->depth_n].save_al);
}
static void do_break(C *c, u32 cond) {
    int k = c->depth_n - 1; while (k >= 0 && c->flow[k].kind != FL_LOOP) k--;
    if (k < 0) { fail(c, "break ngoài vòng lặp"); return; }
    if (!cond) { branch_dead(c, c->flow[k].b); return; }
    u32 y = spv_id(&c->m), e = spv_id(&c->m); E(SpvOpSelectionMerge, e, 0); E(SpvOpBranchConditional, cond, y, e); label(c, y); E(SpvOpBranch, c->flow[k].b); label(c, e);
}
static u32 bool_src(C *c, const Src *s) { // b# hoặc p0.x
    u32 v; if (s->type == R_CONSTB) v = const_b(c, s->num); else if (s->type == R_PRED) v = ext(c, c->b, load(c, c->b4, pred_var(c)), s->sw & 3); else { fail(c, "điều kiện lạ"); v = V(SpvOpINotEqual, c->b, KU(0), KU(0)); }
    return s->mod == 13 ? V(SpvOpLogicalNot, c->b, v) : v;
}
static void call(C *c, int l, int here) { if (l < 0 || l >= 1024 || !c->label_seen[l] || c->label_seen[l] - 1 <= here) { fail(c, "call tới nhãn lạ"); return; } if (!c->label[l]) c->label[l] = spv_id(&c->m); V(SpvOpFunctionCall, c->tvoid, c->label[l]); }

// ---- quét trước: khai báo, hằng, nhãn ----
static void scan(C *c) {
    size_t at_ = 1; Ins i; int labels = 0; c->cmax = 0;
    while (next_ins(c, &at_, &i)) {
        if (i.op == 81 && i.n >= 5) { if (c->def_n < 256) { c->def[c->def_n].reg = (int)(i.p[0] & 0x7ff); memcpy(c->def[c->def_n].v, i.p + 1, 16); for (int k = 0; k < 4; k++) if (!isfinite(c->def[c->def_n].v[k])) c->def[c->def_n].v[k] = isnan(c->def[c->def_n].v[k]) ? 0 : copysignf(BIG, c->def[c->def_n].v[k]); c->def_n++; } continue; }
        if (i.op == 48 && i.n >= 5) { if (c->defi_n < 16) { c->defi[c->defi_n].reg = (int)(i.p[0] & 0x7ff); memcpy(c->defi[c->defi_n++].v, i.p + 1, 16); } continue; }
        if (i.op == 47 && i.n >= 2) { if (c->defb_n < 16) { c->defb[c->defb_n].reg = (int)(i.p[0] & 0x7ff); c->defb[c->defb_n++].v = i.p[1]; } continue; }
        if (i.op == 31 && i.n >= 2) {
            Dst d; get_dst(c, &i, 1, &d); u32 us = i.p[0] & 31, ix = i.p[0] >> 16 & 15;
            if (d.type == R_SAMPLER) { u32 k = i.p[0] >> 27 & 15; if (d.num < 16) c->samp[d.num] = k == 3 ? TEX_CUBE : k == 4 ? TEX_3D : TEX_2D; }
            else if (d.type == R_MISC) { if (d.num) c->uses_face = true; else c->uses_vpos = true; }
            else if (d.type == R_OUT && !c->ps) { if (c->odcl_n < 32) c->odcl[c->odcl_n++] = (Decl){ us, ix, d.mask, d.num, false, true }; }
            else if (c->dcl_n < 32) { // ps_2: v# là màu, t# là tọa độ, không ghi semantic
                Decl k = { us, ix, d.mask, d.num, d.mod >> 2 & 1, true }; if (c->ps && c->maj < 3) { k.usage = d.type == R_INPUT ? U_COLOR : U_TEXCOORD; k.index = (u32)d.num; if (d.type != R_INPUT) k.reg = d.num + 16; }
                c->dcl[c->dcl_n++] = k;
            }
            continue;
        }
        if (i.op == 30 && i.n >= 1) { u32 l = i.p[0] & 0x7ff; if (l < 1024 && !c->label_seen[l]) c->label_seen[l] = (u16)(++labels + 1); continue; }
        if (i.op == 0xfffd) continue;
        int extra = i.op == 20 || i.op == 22 ? 3 : i.op == 21 || i.op == 23 ? 2 : i.op == 24 ? 1 : 0;
        for (int k = 0; k < i.n; k++) { // tham số nào là c# thì ghi mức cao nhất; tham số địa chỉ không phải c# nên không lẫn
            u32 t = i.p[k]; if (!(t >> 31)) continue;
            int ty = reg_type(t); if (ty == R_CONST && (k || c->maj < 1)) { int top = (int)(t & 0x7ff) + extra; if (t >> 13 & 1) c->has_rel = true; if (top > c->cmax && top < 256) c->cmax = top; }
        }
    }
}

// ---- thân shader ----
static u32 fn_open(C *c, u32 id) { E(SpvOpFunction, c->tvoid, id, 0, c->fvoid); label(c, spv_id(&c->m)); return id; }
static void fn_close(C *c) { spv_put(&c->m, SPV_CODE, 1 << 16 | SpvOpReturn); spv_put(&c->m, SPV_CODE, 1 << 16 | SpvOpFunctionEnd); }
static void body(C *c, u32 fn) {
    size_t at_ = 1; Ins i; int here = 0; bool in_main = true; fn_open(c, fn);
    while (!c->err && next_ins(c, &at_, &i)) {
        if (i.op == 0 || i.op == 31 || i.op == 81 || i.op == 47 || i.op == 48 || i.op == 0xfffd) continue;
        Dst d = { 0 }; Src s[4], pr; const Src *pred = NULL; int k = 0;
#define NEXT(n) k = get_src(c, &i, k, &s[n])
        switch (i.op) { // các lệnh không có đích
        case 25: NEXT(0); call(c, s[0].num, here); continue;
        case 26: { NEXT(0); NEXT(1); u32 y = spv_id(&c->m), e = spv_id(&c->m), q = bool_src(c, &s[1]); E(SpvOpSelectionMerge, e, 0); E(SpvOpBranchConditional, q, y, e); label(c, y); call(c, s[0].num, here); E(SpvOpBranch, e); label(c, e); continue; }
        case 27: NEXT(0); NEXT(1); begin_loop(c, const_i(c, s[1].num), true); continue;
        case 38: NEXT(0); begin_loop(c, const_i(c, s[0].num), false); continue;
        case 29: case 39: end_loop(c); continue;
        case 28: if (c->depth_n) { spv_put(&c->m, SPV_CODE, 1 << 16 | SpvOpReturn); label(c, spv_id(&c->m)); } else if (at_ < c->n) { // hết một hàm; nhãn sau đó mở hàm mới
                fn_close(c); in_main = false; Ins j; size_t save = at_; if (!next_ins(c, &at_, &j)) return; if (j.op != 30) { at_ = save; fail(c, "mã nằm sau ret"); return; }
                u32 l = j.n ? j.p[0] & 0x7ff : 2000; if (l >= 1024) { fail(c, "nhãn lạ"); return; } here = c->label_seen[l] - 1; if (!c->label[l]) c->label[l] = spv_id(&c->m); fn_open(c, c->label[l]);
            } continue;
        case 30: fail(c, "nhãn lạc chỗ"); continue;
        case 40: NEXT(0); begin_if(c, bool_src(c, &s[0])); continue;
        case 41: NEXT(0); NEXT(1); begin_if(c, compare(c, (int)i.ctl & 7, c->b, ex(c, src(c, &s[0]), 0), ex(c, src(c, &s[1]), 0))); continue;
        case 42: if (!c->depth_n || c->flow[c->depth_n - 1].kind != FL_IF) { fail(c, "else lạc chỗ"); continue; } E(SpvOpBranch, c->flow[c->depth_n - 1].b); label(c, c->flow[c->depth_n - 1].a); c->flow[c->depth_n - 1].kind = FL_ELSE; continue;
        case 43: { if (!c->depth_n || c->flow[c->depth_n - 1].kind == FL_LOOP) { fail(c, "endif lạc chỗ"); continue; } c->depth_n--; u32 e = c->flow[c->depth_n].b; E(SpvOpBranch, e); if (c->flow[c->depth_n].kind == FL_IF) { label(c, c->flow[c->depth_n].a); E(SpvOpBranch, e); } label(c, e); continue; }
        case 44: do_break(c, 0); continue;
        case 45: NEXT(0); NEXT(1); do_break(c, compare(c, (int)i.ctl & 7, c->b, ex(c, src(c, &s[0]), 0), ex(c, src(c, &s[1]), 0))); continue;
        case 96: NEXT(0); do_break(c, bool_src(c, &s[0])); continue;
        case 65: { // texkill: đọc thanh ghi viết ở chỗ đích
            get_dst(c, &i, 0, &d); u32 v; if (c->maj < 2 && c->min < 4 && c->ps) v = load(c, c->v4, c->tc[d.num & 7]); else v = load(c, c->v4, d.type == R_ADDR ? var(c, 1, d.num & 15) : var(c, 0, d.num));
            u32 mask = c->maj < 2 ? 7 : d.mask ? d.mask : 15; u32 w[4]; for (u32 j = 0; j < 4; j++) w[j] = mask >> j & 1 ? ex(c, v, j) : KF(0);
            u32 q = any4(c, V(SpvOpFOrdLessThan, c->b4, mk(c, w[0], w[1], w[2], w[3]), kv4(c, 0, 0, 0, 0)));
            if (i.pred && i.n > 1) { get_src(c, &i, 1, &pr); q = V(SpvOpLogicalAnd, c->b, q, ext(c, c->b, pred_mask(c, &pr), 0)); }
            kill_if(c, q); continue; }
        }
        k = get_dst(c, &i, 0, &d); if (i.pred) { k = get_src(c, &i, k, &pr); pred = &pr; }
        if (i.op == 94) { // setp
            NEXT(0); NEXT(1); u32 v = compare(c, (int)i.ctl & 7, c->b4, src(c, &s[0]), src(c, &s[1])), old = load(c, c->b4, pred_var(c)), mk_ = d.mask ? d.mask : 15; if (pred) v = V(SpvOpSelect, c->b4, pred_mask(c, pred), v, old);
            store(c, c->p0, V(SpvOpVectorShuffle, c->b4, old, v, mk_ & 1 ? 4 : 0, mk_ & 2 ? 5 : 1, mk_ & 4 ? 6 : 2, mk_ & 8 ? 7 : 3)); continue;
        }
        u32 a, b, e, v = 0, n = (u32)d.num & 7; if (!c->tc[0] && ((i.op == 64) || (i.op >= 67 && i.op <= 77) || (i.op >= 82 && i.op <= 87))) { fail(c, "lệnh texture của ps 1.x nằm sai chỗ"); continue; }
#define A NEXT(0); a = src(c, &s[0])
#define AB NEXT(0); NEXT(1); a = src(c, &s[0]); b = src(c, &s[1])
#define ABC NEXT(0); NEXT(1); NEXT(2); a = src(c, &s[0]); b = src(c, &s[1]); e = src(c, &s[2])
        switch (i.op) {
        case 1: A; v = a; if (!c->ps && d.type == R_ADDR) { v = G(Floor, c->v4, v); goto address; } break;
        case 46: A; v = G(RoundEven, c->v4, a);
        address: { v = V(SpvOpConvertFToS, c->i4, G(NClamp, c->v4, v, kv4(c, -8192, -8192, -8192, -8192), kv4(c, 8192, 8192, 8192, 8192))); if (!c->a0) c->a0 = priv(c, c->i4, true); u32 old = load(c, c->i4, c->a0), q = d.mask; if (pred) v = V(SpvOpSelect, c->i4, pred_mask(c, pred), v, old);
            store(c, c->a0, V(SpvOpVectorShuffle, c->i4, old, v, q & 1 ? 4 : 0, q & 2 ? 5 : 1, q & 4 ? 6 : 2, q & 8 ? 7 : 3)); continue; }
        case 2: AB; v = fadd(c, c->v4, a, b); break;
        case 3: AB; v = fsub(c, c->v4, a, b); break;
        case 4: ABC; v = fadd(c, c->v4, fmul(c, c->v4, a, b), e); break;
        case 5: AB; v = fmul(c, c->v4, a, b); break;
        case 6: A; v = splat(c, rcp(c, ex(c, a, 0))); break;
        case 7: A; v = splat(c, rsq(c, ex(c, a, 0))); break;
        case 8: AB; v = splat(c, dot(c, a, b, 3)); break;
        case 9: AB; v = splat(c, dot(c, a, b, 4)); break;
        case 10: AB; v = G(NMin, c->v4, a, b); break;
        case 11: AB; v = G(NMax, c->v4, a, b); break;
        case 12: AB; v = V(SpvOpSelect, c->v4, V(SpvOpFOrdLessThan, c->b4, a, b), kv4(c, 1, 1, 1, 1), kv4(c, 0, 0, 0, 0)); break;
        case 13: AB; v = V(SpvOpSelect, c->v4, V(SpvOpFOrdGreaterThanEqual, c->b4, a, b), kv4(c, 1, 1, 1, 1), kv4(c, 0, 0, 0, 0)); break;
        case 14: A; v = splat(c, fin(c, G(Exp2, c->f, ex(c, a, 3)))); break;
        case 78: A; if (c->maj >= 2 || c->ps) v = splat(c, fin(c, G(Exp2, c->f, ex(c, a, 3)))); else { u32 w = ex(c, a, 3), fl = G(Floor, c->f, w); v = mk(c, fin(c, G(Exp2, c->f, fl)), fsub(c, c->f, w, fl), fin(c, G(Exp2, c->f, w)), KF(1)); } break;
        case 15: A; v = splat(c, log2a(c, ex(c, a, 3))); break;
        case 79: A; if (c->maj >= 2 || c->ps) v = splat(c, log2a(c, ex(c, a, 3))); else { u32 w = G(FAbs, c->f, ex(c, a, 3)), l = log2a(c, w), fl = G(Floor, c->f, l), z = V(SpvOpFOrdEqual, c->b, w, KF(0)); v = mk(c, fl, V(SpvOpSelect, c->f, z, KF(1), fin(c, V(SpvOpFDiv, c->f, w, G(Exp2, c->f, fl)))), l, KF(1)); } break;
        case 16: { A; u32 x = ex(c, a, 0), y = ex(c, a, 1), p = G(FClamp, c->f, ex(c, a, 3), KF(-127.9961f), KF(127.9961f)); u32 ym = G(NMax, c->f, y, KF(0)); u32 q = V(SpvOpLogicalAnd, c->b, V(SpvOpFOrdGreaterThan, c->b, x, KF(0)), V(SpvOpFOrdGreaterThan, c->b, y, KF(0)));
            v = mk(c, KF(1), G(NMax, c->f, x, KF(0)), V(SpvOpSelect, c->f, q, fin(c, G(Exp2, c->f, fmul(c, c->f, p, log2a(c, ym)))), KF(0)), KF(1)); break; }
        case 17: AB; v = mk(c, KF(1), fmul(c, c->f, ex(c, a, 1), ex(c, b, 1)), ex(c, a, 2), ex(c, b, 3)); break;
        case 18: ABC; v = fadd(c, c->v4, fmul(c, c->v4, a, fsub(c, c->v4, b, e)), e); break;
        case 19: A; v = G(Fract, c->v4, a); break;
        case 20: case 21: case 22: case 23: case 24: { // m4x4: vector a nhân các hàng c[n], c[n+1]...
            static const u8 size[5] = { 4, 4, 3, 3, 3 }, rows[5] = { 4, 3, 4, 3, 2 }; A; NEXT(1); u32 w[4]; int q = (int)i.op - 20;
            for (int r = 0; r < 4; r++) { if (r < rows[q]) { Src row = s[1]; row.num += r; w[r] = dot(c, a, src(c, &row), size[q]); } else w[r] = KF(0); }
            v = mk(c, w[0], w[1], w[2], w[3]); d.mask &= (1u << rows[q]) - 1; if (!d.mask) d.mask = (1u << rows[q]) - 1; break; }
        case 32: AB; { u32 x = G(FAbs, c->f, ex(c, a, 0)), y = ex(c, b, 0); v = splat(c, V(SpvOpSelect, c->f, V(SpvOpFOrdEqual, c->b, y, KF(0)), KF(1), fin(c, G(Exp2, c->f, fmul(c, c->f, y, log2a(c, x)))))); } break;
        case 33: AB; v = v3to4(c, G(Cross, c->v3, xyz(c, a), xyz(c, b)), KF(0)); d.mask &= 7; break;
        case 34: A; v = G(FSign, c->v4, a); break;
        case 35: A; v = G(FAbs, c->v4, a); break;
        case 36: A; v = fmul(c, c->v4, a, splat(c, rsq(c, dot(c, a, a, 3)))); break;
        case 37: A; { u32 x = ex(c, a, 0); v = mk(c, G(Cos, c->f, x), G(Sin, c->f, x), KF(0), KF(0)); d.mask &= 3; } break;
        case 80: ABC; v = V(SpvOpSelect, c->v4, V(SpvOpFOrdGreaterThan, c->b4, a, kv4(c, .5f, .5f, .5f, .5f)), b, e); break;
        case 88: ABC; v = V(SpvOpSelect, c->v4, V(SpvOpFOrdGreaterThanEqual, c->b4, a, kv4(c, 0, 0, 0, 0)), b, e); break;
        case 90: ABC; v = splat(c, fadd(c, c->f, dot(c, a, b, 2), ex(c, e, 0))); break;
        case 91: A; v = V(SpvOpDPdx, c->v4, a); break;
        case 92: A; v = V(SpvOpDPdy, c->v4, a); break;
        case 89: AB; v = bump(c, (int)n, a, b); d.mask &= 3; break;
        // ---- ảnh ----
        case 64: if (c->min == 4 && c->maj == 1) { A; v = a; } else { v = load(c, c->v4, c->tc[n]); v = sat(c, c->v4, v); v = mk(c, ex(c, v, 0), ex(c, v, 1), ex(c, v, 2), KF(1)); } break;
        case 66:
            if (c->maj >= 2) { AB; int sm = s[1].num; v = sample(c, sm, sampler_kind(c, sm), a, i.ctl == 1, i.ctl == 2 ? S_BIAS : S_IMPLICIT, i.ctl == 2 ? ex(c, a, 3) : 0, 0); v = swz(c, c->v4, v, s[1].sw); }
            else if (c->min == 4) { A; v = sample_ps1(c, (int)n, a, false); }
            else v = sample_ps1(c, (int)n, load(c, c->v4, c->tc[n]), true);
            break;
        case 93: { AB; NEXT(2); NEXT(3); int sm = s[1].num; v = swz(c, c->v4, sample(c, sm, sampler_kind(c, sm), a, false, S_GRAD, src(c, &s[2]), src(c, &s[3])), s[1].sw); break; }
        case 95: { AB; int sm = s[1].num; v = swz(c, c->v4, sample(c, sm, sampler_kind(c, sm), a, false, S_LOD, ex(c, a, 3), 0), s[1].sw); break; }
        case 67: case 68: { A; u32 co = bump(c, (int)n, load(c, c->v4, c->tc[n]), a); v = sample_ps1(c, (int)n, co, false);
            if (i.op == 68) { u32 l = sys(c, SYSP_LUM + n); v = V(SpvOpVectorTimesScalar, c->v4, v, sat(c, c->f, fadd(c, c->f, fmul(c, c->f, ex(c, a, 2), ex(c, l, 0)), ex(c, l, 1)))); } break; }
        case 69: A; v = sample_ps1(c, (int)n, mk(c, ex(c, a, 3), ex(c, a, 0), KF(0), KF(1)), false); break;
        case 70: A; v = sample_ps1(c, (int)n, mk(c, ex(c, a, 1), ex(c, a, 2), KF(0), KF(1)), false); break;
        case 82: A; v = sample_ps1(c, (int)n, a, false); break;
        case 71: case 73: A; c->pad[c->pad_n++ & 1] = dot(c, load(c, c->v4, c->tc[n]), a, 3); continue;
        case 72: case 84: { A; u32 w = dot(c, load(c, c->v4, c->tc[n]), a, 3), u = c->pad_n ? c->pad[0] : KF(0); c->pad_n = 0; if (i.op == 72) v = sample_ps1(c, (int)n, mk(c, u, w, KF(0), KF(1)), false);
            else { u32 q = sat(c, c->f, V(SpvOpSelect, c->f, V(SpvOpFOrdEqual, c->b, w, KF(0)), KF(1), fmul(c, c->f, u, rcp(c, w)))); if (!c->depth) c->depth = priv(c, c->v4, true); c->writes_depth = true; store(c, c->depth, splat(c, q)); continue; } break; }
        case 74: case 76: case 77: case 86: { A; u32 w = dot(c, load(c, c->v4, c->tc[n]), a, 3), x = c->pad_n > 0 ? c->pad[0] : KF(0), y = c->pad_n > 1 ? c->pad[1] : KF(0); c->pad_n = 0; u32 nn = V(SpvOpCompositeConstruct, c->v3, x, y, w);
            if (i.op == 86) { v = v3to4(c, nn, KF(1)); break; }
            if (i.op != 74) { u32 eye; if (i.op == 76) { NEXT(1); eye = xyz(c, src(c, &s[1])); } else eye = V(SpvOpCompositeConstruct, c->v3, ex(c, load(c, c->v4, c->tc[(n + 6) & 7]), 3), ex(c, load(c, c->v4, c->tc[(n + 7) & 7]), 3), ex(c, load(c, c->v4, c->tc[n]), 3));
                u32 ne = V(SpvOpDot, c->f, nn, eye), q = fmul(c, c->f, fadd(c, c->f, ne, ne), rcp(c, V(SpvOpDot, c->f, nn, nn))); nn = V(SpvOpFSub, c->v3, V(SpvOpVectorTimesScalar, c->v3, nn, q), eye); }
            v = sample_ps1(c, (int)n, v3to4(c, nn, KF(1)), false); break; }
        case 83: A; v = sample_ps1(c, (int)n, mk(c, dot(c, load(c, c->v4, c->tc[n]), a, 3), KF(0), KF(0), KF(1)), false); break;
        case 85: A; v = splat(c, dot(c, load(c, c->v4, c->tc[n]), a, 3)); break;
        case 87: { u32 r = load(c, c->v4, var(c, 0, d.num)), g = ex(c, r, 1), q = sat(c, c->f, V(SpvOpSelect, c->f, V(SpvOpFOrdEqual, c->b, g, KF(0)), KF(1), fmul(c, c->f, ex(c, r, 0), rcp(c, g)))); if (!c->depth) c->depth = priv(c, c->v4, true); c->writes_depth = true; store(c, c->depth, splat(c, q)); continue; }
        default: { static __thread char w[64]; snprintf(w, sizeof w, "lệnh %u chưa hỗ trợ", i.op); fail(c, w); continue; }
        }
        put(c, &d, v, pred);
    }
    while (!c->err && c->depth_n) { fail(c, "khối lệnh chưa đóng"); }
    (void)in_main; fn_close(c);
}

// ---- đầu và cuối dùng chung cho shader và phần cố định ----
static void deco_builtin(C *c, u32 id, u32 what) { SPV_DECO(&c->m, id, SpvDecorationBuiltIn, what); }
static u32 link_in(C *c, int loc, bool color, bool centroid) { // ngõ vào PS theo location, có thay thế khi VS không ghi
    if (loc >= LINK_TEX && loc < LINK_TEX + 8 && c->o->spec[0] >> 9 & 1) { u32 p = c->label[1100]; if (!p) { p = c->label[1100] = io(c, SpvStorageClassInput, c->v2); deco_builtin(c, p, SpvBuiltInPointCoord); } u32 v = load(c, c->v2, p); return mk(c, ext(c, c->f, v, 0), ext(c, c->f, v, 1), KF(0), KF(1)); }
    if (loc < 0 || !(c->o->spec[4] >> loc & 1)) return loc == LINK_COLOR || loc == LINK_FOG ? kv4(c, 1, 1, 1, 1) : kv4(c, 0, 0, 0, 0);
    for (int k = 0; k < c->out->in_n; k++) if (c->out->in[k].reg == loc) return load(c, c->v4, c->label[1024 + loc]);
    u32 p = io(c, SpvStorageClassInput, c->v4); c->label[1024 + loc] = p; SPV_DECO(&c->m, p, SpvDecorationLocation, (u32)loc); if (color && c->o->spec[0] >> 8 & 1) SPV_DECO(&c->m, p, SpvDecorationFlat); if (centroid) SPV_DECO(&c->m, p, SpvDecorationCentroid);
    if (c->out->in_n < 32) { ShElem *e = &c->out->in[c->out->in_n++]; e->reg = (u8)loc; e->mask = e->used = 15; e->type = 3; }
    return load(c, c->v4, p);
}
static u32 ff_eq(C *c, u32 x, int n) { return V(SpvOpFOrdEqual, c->b, x, KF((float)n)); }
static u32 ff_pick(C *c, u32 cond, u32 a, u32 b) {
    return V(SpvOpSelect, c->v4, V(SpvOpCompositeConstruct, c->b4, cond, cond, cond, cond), a, b);
}
static u32 ff_fog(C *c, u32 mode, u32 q, u32 z) {
    u32 linear = fmul(c, c->f, fsub(c, c->f, ex(c, q, 1), z), ex(c, q, 3));
    u32 e = fmul(c, c->f, z, ex(c, q, 2));
    e = V(SpvOpSelect, c->f, ff_eq(c, mode, FOG_EXP2), fmul(c, c->f, e, e), e);
    return V(SpvOpSelect, c->f, ff_eq(c, mode, FOG_LINEAR), linear, G(Exp, c->f, V(SpvOpFNegate, c->f, e)));
}
static void ps_end(C *c, bool ff, bool fog_ok) { // alpha test, sương mù, ghi ra
    u32 s0 = c->o->spec[0]; int cmp = (int)(s0 & 15), fog = (int)(s0 >> 4 & 7);
    for (int k = 0; k < 4; k++) {
        if (!c->oc_used[k]) continue;
        u32 v = load(c, c->v4, var(c, 4, k));
        if (!k && ((cmp > 0 && cmp < 8) || (ff && c->o->spec[6]))) { // so theo bậc 1/255 như phần cứng 8 bit
            u32 a = G(RoundEven, c->f, fmul(c, c->f, sat(c, c->f, ex(c, v, 3)), KF(255))), r = ex(c, sys(c, SYSP_FOG), 3);
            static const u16 op[8] = { 0, 0, SpvOpFUnordGreaterThanEqual, SpvOpFUnordNotEqual, SpvOpFUnordGreaterThan, SpvOpFUnordLessThanEqual, SpvOpFOrdEqual, SpvOpFUnordLessThan }; // phép ngược: đúng thì bỏ điểm
            if (ff && c->o->spec[6]) {
                u32 mode = ex(c, sys(c, FFP_FLAGS), 0), kill = ff_eq(c, mode, 1);
                for (int j = 2; j < 8; j++)
                    kill = V(SpvOpLogicalOr, c->b, kill, V(SpvOpLogicalAnd, c->b, ff_eq(c, mode, j), V(op[j], c->b, a, r)));
                kill_if(c, kill);
            } else kill_if(c, cmp == 1 ? V(SpvOpIEqual, c->b, KU(0), KU(0)) : V(op[cmp], c->b, a, r));
        }
        bool table = ff && c->o->spec[6] && fog != FOG_VERTEX;
        if (!k && (fog || table) && fog_ok) {
            u32 original = v, mode = table ? ex(c, sys(c, FFP_FLAGS), 1) : 0;
            u32 q = sys(c, SYSP_FOGP), x;
            if (fog == FOG_VERTEX) x = ex(c, link_in(c, LINK_FOG, false, false), 0);
            else {
                if (!c->vpos) { c->vpos = io(c, SpvStorageClassInput, c->v4); deco_builtin(c, c->vpos, SpvBuiltInFragCoord); c->uses_vpos = false; c->pad[1] = c->vpos; }
                u32 fc = load(c, c->v4, c->pad[1]), z = s0 >> 10 & 1 ? rcp(c, ex(c, fc, 3)) : ex(c, fc, 2);
                if (table) x = ff_fog(c, mode, q, z);
                else if (fog == FOG_LINEAR) x = fmul(c, c->f, fsub(c, c->f, ex(c, q, 1), z), ex(c, q, 3));
                else { u32 e = fmul(c, c->f, z, ex(c, q, 2)); if (fog == FOG_EXP2) e = fmul(c, c->f, e, e); x = G(Exp, c->f, V(SpvOpFNegate, c->f, e)); }
            }
            x = sat(c, c->f, x); u32 col = xyz(c, sys(c, SYSP_FOG)), rgb = G(FMix, c->v3, col, xyz(c, v), V(SpvOpCompositeConstruct, c->v3, x, x, x)); v = v3to4(c, rgb, ex(c, v, 3));
            if (table) v = ff_pick(c, ff_eq(c, mode, FOG_OFF), original, v);
        }
        u32 p = io(c, SpvStorageClassOutput, c->v4); SPV_DECO(&c->m, p, SpvDecorationLocation, (u32)k); store(c, p, v);
        ShElem *e = &c->out->out[c->out->out_n++]; e->index = e->reg = (u8)k; e->mask = 15; e->sysval = 64; e->type = 3; snprintf(e->name, sizeof e->name, "SV_Target");
    }
    if (c->writes_depth && c->depth) { u32 p = io(c, SpvStorageClassOutput, c->f); deco_builtin(c, p, SpvBuiltInFragDepth); store(c, p, sat(c, c->f, ex(c, load(c, c->v4, c->depth), 0))); c->out->writes_depth = true; }
    (void)ff;
}
static void link_out(C *c, int loc, u32 v, u32 usage, u32 index) {
    if (loc < 0) return;
    u32 p = io(c, SpvStorageClassOutput, c->v4); SPV_DECO(&c->m, p, SpvDecorationLocation, (u32)loc); if (loc < LINK_TEX && c->o->spec[0] >> 8 & 1) SPV_DECO(&c->m, p, SpvDecorationFlat); store(c, p, v);
    ShElem *e = &c->out->out[c->out->out_n++]; e->reg = (u8)loc; e->index = (u8)index; e->mask = 15; e->type = 3; snprintf(e->name, sizeof e->name, "%s", usage < U_N ? usage_name[usage] : "?");
}
static void vs_end(C *c, u32 pos, u32 pts, bool scale_pts) { // clip plane, dời nửa điểm ảnh, cỡ điểm
    int n = (int)(c->o->spec[0] & 7);
    if (n) {
        spv_cap(&c->m, SpvCapabilityClipDistance); u32 arr = SPV_TYPE(&c->m, SpvOpTypeArray, c->f, KU((u32)n)), p = io(c, SpvStorageClassOutput, arr); deco_builtin(c, p, SpvBuiltInClipDistance);
        for (int k = 0; k < n && k < 6; k++) store(c, at(c, SpvStorageClassOutput, c->f, p, KU((u32)k)), V(SpvOpDot, c->f, pos, sys(c, SYSV_CLIP + (u32)k)));
    }
    u32 h = sys(c, SYSV_HALF), w = ex(c, pos, 3); u32 out = mk(c, fadd(c, c->f, ex(c, pos, 0), fmul(c, c->f, ex(c, h, 0), w)), fadd(c, c->f, ex(c, pos, 1), fmul(c, c->f, ex(c, h, 1), w)), ex(c, pos, 2), w);
    u32 p = io(c, SpvStorageClassOutput, c->v4); deco_builtin(c, p, SpvBuiltInPosition); store(c, p, out);
    if (c->o->point_size) { u32 q = sys(c, SYSV_POINT), v = pts ? pts : ex(c, q, 0); (void)scale_pts; u32 ps = io(c, SpvStorageClassOutput, c->f); deco_builtin(c, ps, SpvBuiltInPointSize); store(c, ps, G(NClamp, c->f, v, ex(c, q, 1), ex(c, q, 2))); }
}
static u32 vs_input(C *c, int loc) { // ngõ vào đỉnh, đổi kiểu theo spec
    Spv *m = &c->m; bool un = c->o->spec[1] >> loc & 1, si = c->o->spec[2] >> loc & 1; u32 t = un ? c->u4 : si ? c->i4 : c->v4, p = io(c, SpvStorageClassInput, t); SPV_DECO(m, p, SpvDecorationLocation, (u32)loc);
    u32 v = load(c, t, p); if (un) v = V(SpvOpConvertUToF, c->v4, v); else if (si) v = V(SpvOpConvertSToF, c->v4, v);
    if (c->o->spec[3] >> loc & 1) v = V(SpvOpVectorShuffle, c->v4, v, v, 2, 1, 0, 3);
    return v;
}
static bool finish(C *c) {
    Spv *m = &c->m; Shader *o = c->out;
    if (!c->err) {
        SPV_OP(m, SPV_MODEL, SpvOpMemoryModel, SpvAddressingModelLogical, SpvMemoryModelGLSL450);
        u32 w[404] = { c->ps ? SpvExecutionModelFragment : SpvExecutionModelVertex, c->main }; int k = 2 + spv_str(w + 2, "main");
        for (int j = 0; j < c->iface_n && k < 404; j++) { bool dup = false; for (int q = 0; q < j; q++) dup |= c->iface[q] == c->iface[j]; if (!dup) w[k++] = c->iface[j]; }
        spv_op(m, SPV_ENTRY, SpvOpEntryPoint, k, w);
        if (c->ps) { SPV_OP(m, SPV_MODES, SpvOpExecutionMode, c->main, SpvExecutionModeOriginUpperLeft); if (o->writes_depth) SPV_OP(m, SPV_MODES, SpvOpExecutionMode, c->main, SpvExecutionModeDepthReplacing); }
        if (c->o->float_controls) SPV_OP(m, SPV_MODES, SpvOpExecutionMode, c->main, SpvExecutionModeSignedZeroInfNanPreserve, 32);
        o->code = spv_finish(m, &o->words); if (!o->code) snprintf(o->err, sizeof o->err, "hết bộ nhớ");
    } else { snprintf(o->err, sizeof o->err, "%s", c->err); spv_drop(m); }
    if (!o->code) { free(o->res); o->res = NULL; o->res_n = 0; }
    bool ok = o->code != NULL; free(c); return ok;
}

bool shader_sm3(const u32 *t, size_t max, const ShOpts *o, Shader *out) {
    memset(out, 0, sizeof *out);
    if (!t || max < 2) { snprintf(out->err, sizeof out->err, "shader rỗng"); return false; }
    u32 v = t[0]; bool ps = v >> 16 == 0xffff; int maj = (int)(v >> 8 & 0xff), min = (int)(v & 0xff);
    if ((v >> 16 != 0xffff && v >> 16 != 0xfffe) || maj < 1 || maj > 3) { snprintf(out->err, sizeof out->err, "phiên bản shader lạ %08x", v); return false; }
    C *c = malloc(sizeof *c); if (!c) return false;
    out->stage = ps ? SH_PS : SH_VS; begin_types(c, o, out, ps); c->t = t; c->n = max; c->maj = maj; c->min = min; c->ver = maj << 8 | min;
    scan(c); Spv *m = &c->m; u32 fn = spv_id(m), arr = SPV_TYPE(m, SpvOpTypeArray, c->v4, KU(32)); c->in = priv(c, arr, true);
#define SLOT(k) at(c, SpvStorageClassPrivate, c->v4, c->in, KU((u32)(k)))
    if (ps) {
        c->tex_cmp = o->spec[2]; if (c->uses_vpos) c->vpos = priv(c, c->v4, true); if (c->uses_face) c->vface = priv(c, c->v4, true);
        if (maj < 2) for (int k = 0; k < 8; k++) c->tc[k] = priv(c, c->v4, true);
    } else {
        c->pos = priv(c, c->v4, true);
        if (maj >= 3) c->oarr = priv(c, SPV_TYPE(m, SpvOpTypeArray, c->v4, KU(12)), true);
    }
    // main nằm trước: gọi thân rồi ghép phần cuối. Thân đã phát xong mới biết thanh ghi nào được dùng, nên phát thân trước
    body(c, fn);
    if (c->err) return finish(c);
    fn_open(c, c->main);
    if (ps) {
        if (maj < 2) { store(c, SLOT(0), link_in(c, 0, true, false)); store(c, SLOT(1), link_in(c, 1, true, false)); for (int k = 0; k < (min == 4 ? 6 : 4); k++) if (c->var[1][k] || c->tc[k]) { u32 q = link_in(c, LINK_TEX + k, false, false); store(c, c->tc[k], q); store(c, var(c, 1, k), q); } }
        for (int k = 0; k < c->dcl_n; k++) {
            Decl *d = &c->dcl[k]; bool tex = maj < 3 && d->reg >= 16; int loc = sm3_link(d->usage, d->index);
            if (d->usage == U_POSITION && maj >= 3) continue; // vị trí không đọc được trong ps
            u32 q = link_in(c, loc, d->usage == U_COLOR, d->centroid); if (maj < 3 && d->usage == U_COLOR) q = sat(c, c->v4, q);
            if (tex) store(c, var(c, 1, d->reg - 16), q);
            else if (maj >= 3 && d->mask && d->mask != 15) { u32 p = SLOT(d->reg & 31), old = load(c, c->v4, p); store(c, p, V(SpvOpVectorShuffle, c->v4, old, q, d->mask & 1 ? 4 : 0, d->mask & 2 ? 5 : 1, d->mask & 4 ? 6 : 2, d->mask & 8 ? 7 : 3)); }
            else store(c, SLOT(d->reg & 31), q);
        }
        if (c->uses_vpos) { u32 p = io(c, SpvStorageClassInput, c->v4); deco_builtin(c, p, SpvBuiltInFragCoord); u32 q = G(Floor, c->v4, load(c, c->v4, p)); store(c, c->vpos, mk(c, ex(c, q, 0), ex(c, q, 1), KF(0), KF(1))); c->pad[1] = p; }
        if (c->uses_face) { u32 p = io(c, SpvStorageClassInput, c->b); deco_builtin(c, p, SpvBuiltInFrontFacing); store(c, c->vface, splat(c, V(SpvOpSelect, c->f, load(c, c->b, p), KF(1), KF(-1)))); }
        V(SpvOpFunctionCall, c->tvoid, fn);
        if (maj < 2) { store(c, var(c, 4, 0), load(c, c->v4, var(c, 0, 0))); c->oc_used[0] = true; }
        ps_end(c, false, maj < 3);
    } else {
        for (int k = 0; k < c->dcl_n; k++) { Decl *d = &c->dcl[k]; if (d->reg >= 16 || d->usage >= U_N) continue; store(c, SLOT(d->reg), vs_input(c, d->reg)); ShElem *e = &out->in[out->in_n++]; e->reg = (u8)d->reg; e->index = (u8)d->index; e->stream = (u8)d->usage; e->mask = e->used = 15; e->type = 3; snprintf(e->name, sizeof e->name, "%s", usage_name[d->usage]); if (out->in_n == 32) break; }
        V(SpvOpFunctionCall, c->tvoid, fn);
        u32 pos = c->pos, pts = 0;
        if (maj >= 3) {
            for (int k = 0; k < c->odcl_n; k++) {
                Decl *d = &c->odcl[k]; u32 q = load(c, c->v4, at(c, SpvStorageClassPrivate, c->v4, c->oarr, KU((u32)d->reg % 12)));
                if (d->usage == U_POSITION && !d->index) { store(c, c->pos, q); continue; }
                if (d->usage == U_PSIZE) { pts = ex(c, q, d->mask & 1 || !d->mask ? 0 : d->mask & 2 ? 1 : d->mask & 4 ? 2 : 3); continue; }
                int loc = sm3_link(d->usage, d->index); bool dup = false; for (int j = 0; j < out->out_n; j++) dup |= out->out[j].reg == loc;
                if (d->usage == U_FOG) q = splat(c, ex(c, q, d->mask & 1 || !d->mask ? 0 : d->mask & 2 ? 1 : d->mask & 4 ? 2 : 3));
                if (!dup) link_out(c, loc, q, d->usage, d->index);
            }
        } else {
            for (int k = 0; k < 2; k++) if (c->var[2][k]) link_out(c, LINK_COLOR + k, sat(c, c->v4, load(c, c->v4, c->var[2][k])), U_COLOR, (u32)k);
            for (int k = 0; k < 8; k++) if (c->var[3][k]) link_out(c, LINK_TEX + k, load(c, c->v4, c->var[3][k]), U_TEXCOORD, (u32)k);
            if (c->fog) link_out(c, LINK_FOG, sat(c, c->v4, load(c, c->v4, c->fog)), U_FOG, 0);
            if (c->pts) pts = ex(c, load(c, c->v4, c->pts), 0);
        }
        vs_end(c, load(c, c->v4, pos), pts, false);
    }
    fn_close(c); return finish(c);
}

// ======== phần cố định: đỉnh ========
static u32 row(C *c, u32 k) { cbuf(c, CB_F, FFV_N); return cbload(c, CB_F, KU(k)); }
static u32 palette_mul(C *c, u32 v, u32 base, bool normal) {
    cbuf(c,CB_F,FFV_N);
    u32 sum=0;
    for (int i=0;i<(normal?3:4);i++) {
        u32 row_id=V(SpvOpIAdd,c->u,base,KU(FFV_PALETTE+(normal?4:0)+i));
        u32 term=V(SpvOpVectorTimesScalar,c->v4,cbload(c,CB_F,row_id),ext(c,c->f,v,i));
        sum=i?fadd(c,c->v4,sum,term):term;
    }
    return normal?xyz(c,sum):sum;
}
static u32 vecmat(C *c, u32 v, u32 base) { // vector hàng nhân ma trận 4 hàng
    u32 s = V(SpvOpVectorTimesScalar, c->v4, row(c, base), ex(c, v, 0)); for (u32 k = 1; k < 4; k++) s = fadd(c, c->v4, s, V(SpvOpVectorTimesScalar, c->v4, row(c, base + k), ex(c, v, k))); return s;
}
static u32 vecmat3(C *c, u32 v3, u32 base) { u32 s = V(SpvOpVectorTimesScalar, c->v4, row(c, base), ext(c, c->f, v3, 0)); for (u32 k = 1; k < 3; k++) s = fadd(c, c->v4, s, V(SpvOpVectorTimesScalar, c->v4, row(c, base + k), ext(c, c->f, v3, k))); return xyz(c, s); }
static u32 scale3(C *c, u32 v3, u32 s) { return V(SpvOpVectorTimesScalar, c->v3, v3, s); }
static u32 pow_(C *c, u32 x, u32 y) { return V(SpvOpSelect, c->f, V(SpvOpFOrdEqual, c->b, y, KF(0)), KF(1), fin(c, G(Exp2, c->f, fmul(c, c->f, y, log2a(c, x))))); }
bool ff_vs(const FfVs *k, const ShOpts *o, Shader *out) {
    memset(out, 0, sizeof *out); C *c = malloc(sizeof *c); if (!c) return false;
    out->stage = SH_VS; begin_types(c, o, out, false); fn_open(c, c->main); u32 in[FFL_FOG + 1] = { 0 };
    static const u8 us[FFL_FOG + 1][2] = { { U_POSITION, 0 }, { U_WEIGHT, 0 }, { U_INDICES, 0 }, { U_NORMAL, 0 }, { U_PSIZE, 0 }, { U_COLOR, 0 }, { U_COLOR, 1 }, { 5, 0 }, { 5, 1 }, { 5, 2 }, { 5, 3 }, { 5, 4 }, { 5, 5 }, { 5, 6 }, { 5, 7 }, { U_FOG, 0 } };
    for (int j = 0; j <= FFL_FOG; j++) if (k->has >> j & 1) { in[j] = vs_input(c, j); ShElem *e = &out->in[out->in_n++]; e->reg = (u8)j; e->index = us[j][1]; e->stream = j || !k->rhw ? us[j][0] : U_POSITIONT; e->mask = e->used = 15; e->type = 3; snprintf(e->name, sizeof e->name, "%s", usage_name[us[j][0]]); }
    u32 zero = kv4(c, 0, 0, 0, 0), one = kv4(c, 1, 1, 1, 1), p = in[FFL_POS] ? in[FFL_POS] : kv4(c, 0, 0, 0, 1), pos, eye = 0, nrm = 0, z3 = spv_unique(&c->m, SpvOpConstantComposite, true, 4, (u32[]){ c->v3, KF(0), KF(0), KF(0) });
    if (k->rhw) { // đã biến đổi sẵn: đổi điểm ảnh sang clip rồi nhân w
        u32 r = row(c, FFV_RHW), w = rcp(c, ex(c, p, 3)); w = V(SpvOpSelect, c->f, V(SpvOpFOrdEqual, c->b, ex(c, p, 3), KF(0)), KF(1), w);
        u32 x = fadd(c, c->f, fmul(c, c->f, ex(c, p, 0), ex(c, r, 0)), ex(c, r, 2)), y = fadd(c, c->f, fmul(c, c->f, ex(c, p, 1), ex(c, r, 1)), ex(c, r, 3));
        pos = mk(c, fmul(c, c->f, x, w), fmul(c, c->f, y, w), fmul(c, c->f, ex(c, p, 2), w), w); eye = z3; nrm = z3;
    } else {
        p = mk(c, ex(c, p, 0), ex(c, p, 1), ex(c, p, 2), KF(1)); u32 nn = in[FFL_NORMAL] ? xyz(c, in[FFL_NORMAL]) : z3, vp;
        if ((k->weights && in[FFL_WEIGHT]) || (k->indexed && !k->weights)) { // trộn tối đa 4 ma trận; trọng số cuối là phần còn lại
            u32 left = KF(1); vp = zero; u32 vn = z3;
            for (u32 j=0;j<=k->weights && j<4;j++) {
                u32 w=j<k->weights?ex(c,in[FFL_WEIGHT],j):left, pos, norm;
                left=fsub(c,c->f,left,w);
                if (k->indexed) {
                    u32 ix=ex(c,in[FFL_INDEX],j);
                    if (k->indexed==2) ix=fadd(c,c->f,V(SpvOpFMul,c->f,ix,KF(255)),KF(0.5f));
                    u32 index=clamp_index(c,V(SpvOpConvertFToS,c->i,ix),FFV_COUNT);
                    u32 base=V(SpvOpIMul,c->u,index,KU(7));
                    pos=palette_mul(c,p,base,false); norm=palette_mul(c,nn,base,true);
                } else { pos=vecmat(c,p,FFV_WV+4*j); norm=vecmat3(c,nn,FFV_NRM+3*j); }
                vp=fadd(c,c->v4,vp,V(SpvOpVectorTimesScalar,c->v4,pos,w));
                vn=fadd(c,c->v3,vn,scale3(c,norm,w));
            }
            nrm = vn;
        } else { vp = vecmat(c, p, FFV_WV); nrm = vecmat3(c, nn, FFV_NRM); }
        eye = xyz(c, vp); pos = vecmat(c, mk(c, ex(c, vp, 0), ex(c, vp, 1), ex(c, vp, 2), KF(1)), FFV_PROJ); if (k->normalize) nrm = nrm3(c, nrm);
    }
    u32 c1 = in[FFL_DIFFUSE] ? in[FFL_DIFFUSE] : one, c2 = in[FFL_SPECULAR] ? in[FFL_SPECULAR] : zero, diff = c1, spec = c2;
    u32 toeye = k->local_viewer ? scale3(c, nrm3(c, eye), KF(-1)) : spv_unique(&c->m, SpvOpConstantComposite, true, 4, (u32[]){ c->v3, KF(0), KF(0), KF(-1) });
    if (k->lighting && !k->rhw) {
#define MAT(src, slot) ((src) == 1 && in[FFL_DIFFUSE] ? c1 : (src) == 2 && in[FFL_SPECULAR] ? c2 : row(c, slot))
        u32 md = MAT(k->src_diff, FFV_MDIFF), ma = MAT(k->src_amb, FFV_MAMB), ms = MAT(k->src_spec, FFV_MSPEC), me = MAT(k->src_emis, FFV_MEMIS), sd = z3, ss = z3, sa = xyz(c, row(c, FFV_AMB)), pw = ex(c, row(c, FFV_MPOW), 0);
        for (u32 l = 0; l < 8; l++) if (k->light[l]) {
            u32 q = FFV_LIGHT + 7 * l, dir, att = KF(1), ld = row(c, q + 4);
            u32 type = o->spec[6] ? ex(c, sys(c, FFV_TYPES + l / 4), l % 4) : 0;
            if (!type && k->light[l] == 3) dir = scale3(c, nrm3(c, xyz(c, ld)), KF(-1));
            else {
                u32 lp = row(c, q + 3), d = V(SpvOpFSub, c->v3, xyz(c, lp), eye), len = G(Length, c->f, d), a = row(c, q + 5); dir = nrm3(c, d);
                u32 den = fadd(c, c->f, ex(c, a, 0), fmul(c, c->f, len, fadd(c, c->f, ex(c, a, 1), fmul(c, c->f, ex(c, a, 2), len))));
                att = V(SpvOpSelect, c->f, V(SpvOpFOrdLessThanEqual, c->b, len, ex(c, lp, 3)), rcp(c, den), KF(0));
                if (type || k->light[l] == 2) { u32 sp = row(c, q + 6), rho = V(SpvOpDot, c->f, scale3(c, dir, KF(-1)), nrm3(c, xyz(c, ld))), t = sat(c, c->f, fmul(c, c->f, fsub(c, c->f, rho, ex(c, sp, 1)), ex(c, sp, 2)));
                    t = pow_(c, t, ex(c, ld, 3)); t = V(SpvOpSelect, c->f, V(SpvOpFOrdGreaterThan, c->b, rho, ex(c, sp, 0)), KF(1), t); t = V(SpvOpSelect, c->f, V(SpvOpFOrdGreaterThan, c->b, rho, ex(c, sp, 1)), t, KF(0)); u32 spot = fmul(c, c->f, att, t);
                    att = type ? V(SpvOpSelect, c->f, ff_eq(c, type, 2), spot, att) : spot;
                }
                if (type) {
                    u32 sun = ff_eq(c, type, 3);
                    dir = V(SpvOpSelect, c->v3, sun, scale3(c, nrm3(c, xyz(c, ld)), KF(-1)), dir);
                    att = V(SpvOpSelect, c->f, sun, KF(1), att);
                }
            }
            u32 old_sa = sa, old_sd = sd, old_ss = ss;
            u32 nl = V(SpvOpDot, c->f, nrm, dir), nlc = G(NMax, c->f, nl, KF(0)); /* pháp tuyến dài hơn 1 thì sáng hơn, chỉ tổng cuối mới cắt ở 1 */ sa = fadd(c, c->v3, sa, scale3(c, xyz(c, row(c, q + 2)), att)); sd = fadd(c, c->v3, sd, scale3(c, xyz(c, row(c, q)), fmul(c, c->f, nlc, att)));
            if (k->specular) { u32 hv = nrm3(c, fadd(c, c->v3, toeye, dir)), nh = sat(c, c->f, V(SpvOpDot, c->f, nrm, hv)), t = V(SpvOpSelect, c->f, V(SpvOpFOrdGreaterThan, c->b, nl, KF(0)), pow_(c, nh, pw), KF(0)); ss = fadd(c, c->v3, ss, scale3(c, xyz(c, row(c, q + 1)), fmul(c, c->f, t, att))); }
            if (type) {
                u32 off = ff_eq(c, type, 0);
                sa = V(SpvOpSelect, c->v3, off, old_sa, sa);
                sd = V(SpvOpSelect, c->v3, off, old_sd, sd);
                if (k->specular) ss = V(SpvOpSelect, c->v3, off, old_ss, ss);
            }
        }
        u32 rgb = fadd(c, c->v3, xyz(c, me), fadd(c, c->v3, V(SpvOpFMul, c->v3, sa, xyz(c, ma)), V(SpvOpFMul, c->v3, sd, xyz(c, md)))); diff = v3to4(c, rgb, ex(c, md, 3));
        spec = k->specular ? v3to4(c, V(SpvOpFMul, c->v3, ss, xyz(c, ms)), ex(c, ms, 3)) : zero;
    }
    link_out(c, LINK_COLOR, sat(c, c->v4, diff), U_COLOR, 0); link_out(c, LINK_COLOR + 1, sat(c, c->v4, spec), U_COLOR, 1);
    for (int j = 0; j < 8; j++) if (k->tex[j].used) {
        int gen = k->tex[j].gen, cnt = k->tex[j].count; u32 v = k->tex[j].index < 8 && in[FFL_TEX + k->tex[j].index] ? in[FFL_TEX + k->tex[j].index] : zero;
        u32 coord = o->spec[6] ? sys(c, FFV_COORD + j) : 0;
        if (coord && !gen) {
            v = zero;
            for (int i = 0; i < 8; i++) if (in[FFL_TEX + i])
                v = ff_pick(c, ff_eq(c, ex(c, coord, 0), i), in[FFL_TEX + i], v);
        }
        if (gen == 1) v = v3to4(c, nrm, KF(1)); else if (gen == 2) v = v3to4(c, eye, KF(1));
        else if (gen >= 3) { u32 e = nrm3(c, eye), r = V(SpvOpFSub, c->v3, e, scale3(c, nrm, fmul(c, c->f, KF(2), V(SpvOpDot, c->f, e, nrm)))); if (gen == 3) v = v3to4(c, r, KF(1));
            else { u32 x = ext(c, c->f, r, 0), y = ext(c, c->f, r, 1), z = fsub(c, c->f, ext(c, c->f, r, 2), KF(1)), mm = fmul(c, c->f, KF(2), G(Sqrt, c->f, fadd(c, c->f, fadd(c, c->f, fmul(c, c->f, x, x), fmul(c, c->f, y, y)), fmul(c, c->f, z, z)))), im = rcp(c, mm); v = mk(c, fadd(c, c->f, fmul(c, c->f, x, im), KF(.5f)), fadd(c, c->f, fmul(c, c->f, y, im), KF(.5f)), KF(0), KF(1)); } }
        if (coord) {
            if (!k->rhw) v = ff_pick(c, ff_eq(c, ex(c, coord, 1), 0), v, vecmat(c, v, FFV_TEX + 4 * (u32)j));
            for (int i = 2; i < 4; i++)
                v = ff_pick(c, ff_eq(c, ex(c, coord, 2), i), v3to4(c, xyz(c, v), ex(c, v, i - 1)), v);
        } else if (cnt && !k->rhw) v = vecmat(c, v, FFV_TEX + 4 * (u32)j);
        if (k->tex[j].proj && cnt >= 2 && cnt < 4) { u32 q = ex(c, v, (u32)cnt - 1); v = mk(c, ex(c, v, 0), ex(c, v, 1), ex(c, v, 2), q); }
        link_out(c, LINK_TEX + j, v, U_TEXCOORD, (u32)j);
    }
    if (k->fog) {
        u32 q = row(c, FFV_FOG), x, z = k->rhw ? ex(c, p, 2) : k->range_fog ? G(Length, c->f, eye) : G(FAbs, c->f, ext(c, c->f, eye, 2));
        if (k->fog == FOG_VERTEX) x = in[FFL_SPECULAR] ? ex(c, c2, 3) : in[FFL_FOG] ? ex(c, in[FFL_FOG], 0) : KF(0); // không có công thức: alpha của màu phụ là hệ số sương; đỉnh không có màu phụ thì coi là 0, tức mờ hẳn, như Windows
        else if (k->fog == FOG_LINEAR) x = fmul(c, c->f, fsub(c, c->f, ex(c, q, 1), z), ex(c, q, 3));
        else { u32 e = fmul(c, c->f, z, ex(c, q, 2)); if (k->fog == FOG_EXP2) e = fmul(c, c->f, e, e); x = G(Exp, c->f, V(SpvOpFNegate, c->f, e)); }
        if (o->spec[6]) {
            u32 mode = ex(c, sys(c, FFV_COORD), 3);
            x = V(SpvOpSelect, c->f, ff_eq(c, mode, FOG_VERTEX), x, ff_fog(c, mode, q, z));
        }
        link_out(c, LINK_FOG, splat(c, sat(c, c->f, x)), U_FOG, 0);
    }
    u32 pts = in[FFL_PSIZE] ? ex(c, in[FFL_PSIZE], 0) : 0;
    if (o->point_size && o->spec[0] >> 11 & 1 && !k->rhw) { u32 a = sys(c, SYSV_SCALE), d = G(Length, c->f, eye), s = pts ? pts : ex(c, sys(c, SYSV_POINT), 0), den = fadd(c, c->f, ex(c, a, 0), fmul(c, c->f, d, fadd(c, c->f, ex(c, a, 1), fmul(c, c->f, ex(c, a, 2), d)))); pts = fmul(c, c->f, fmul(c, c->f, s, ex(c, a, 3)), rsq(c, den)); }
    vs_end(c, pos, pts, true); fn_close(c); return finish(c);
}

// ======== phần cố định: điểm ảnh ========
static u32 ff_combine(C *c, int op, const u32 a[3], u32 cur, u32 diff, u32 tex, u32 one) {
    u32 a0 = a[0], a1 = a[1], a2 = a[2], r; u32 half = kv4(c, .5f, .5f, .5f, .5f);
#define BY(x, s) V(SpvOpVectorTimesScalar, c->v4, x, KF(s))
#define MUL(x, y) V(SpvOpFMul, c->v4, x, y)
#define BLEND(f) G(FMix, c->v4, a2, a1, splat(c, ex(c, f, 3)))
    switch (op) {
    case 1: r = cur; break;
    case 2: r = a1; break; case 3: r = a2; break;
    case 4: r = MUL(a1, a2); break; case 5: r = BY(MUL(a1, a2), 2); break; case 6: r = BY(MUL(a1, a2), 4); break;
    case 7: r = fadd(c, c->v4, a1, a2); break;
    case 8: r = fsub(c, c->v4, fadd(c, c->v4, a1, a2), half); break;
    case 9: r = BY(fsub(c, c->v4, fadd(c, c->v4, a1, a2), half), 2); break;
    case 10: r = fsub(c, c->v4, a1, a2); break;
    case 11: r = fsub(c, c->v4, fadd(c, c->v4, a1, a2), MUL(a1, a2)); break;
    case 12: r = BLEND(diff); break; case 13: r = BLEND(tex); break; case 14: r = BLEND(sys(c, SYSP_FACTOR)); break; case 16: r = BLEND(cur); break;
    case 15: r = fadd(c, c->v4, a1, MUL(a2, fsub(c, c->v4, one, splat(c, ex(c, tex, 3))))); break;
    case 17: r = v3to4(c, xyz(c, a1), KF(1)); break; // PREMODULATE: gần đúng
    case 18: r = fadd(c, c->v4, a1, MUL(splat(c, ex(c, a1, 3)), a2)); break;
    case 19: r = fadd(c, c->v4, MUL(a1, a2), splat(c, ex(c, a1, 3))); break;
    case 20: r = fadd(c, c->v4, MUL(fsub(c, c->v4, one, splat(c, ex(c, a1, 3))), a2), a1); break;
    case 21: r = fadd(c, c->v4, MUL(fsub(c, c->v4, one, a1), a2), splat(c, ex(c, a1, 3))); break;
    case 24: { u32 x = fsub(c, c->v4, a1, half), y = fsub(c, c->v4, a2, half); r = splat(c, sat(c, c->f, fmul(c, c->f, KF(4), V(SpvOpDot, c->f, xyz(c, x), xyz(c, y))))); break; }
    case 25: r = fadd(c, c->v4, a0, MUL(a1, a2)); break;
    case 26: r = G(FMix, c->v4, a2, a1, a0); break;
    default: r = a1;
    }
#undef BY
#undef MUL
#undef BLEND
    return op == 1 ? r : sat(c, c->v4, r);
}

static u32 ff_arg(C *c, u32 arg, const u32 src[7], u32 one) {
    u32 bits = V(SpvOpConvertFToU, c->u, arg), index = V(SpvOpBitwiseAnd, c->u, bits, KU(15)), v = one;
    for (int i = 0; i < 7; i++) v = ff_pick(c, V(SpvOpIEqual, c->b, index, KU(i)), src[i], v);
    u32 inv = V(SpvOpINotEqual, c->b, V(SpvOpBitwiseAnd, c->u, bits, KU(16)), KU(0));
    u32 alpha = V(SpvOpINotEqual, c->b, V(SpvOpBitwiseAnd, c->u, bits, KU(32)), KU(0));
    v = ff_pick(c, inv, fsub(c, c->v4, one, v), v);
    return ff_pick(c, alpha, splat(c, ex(c, v, 3)), v);
}

bool ff_ps(const FfPs *k, const ShOpts *o, Shader *out) {
    memset(out, 0, sizeof *out); C *c = malloc(sizeof *c); if (!c) return false;
    out->stage = SH_PS; begin_types(c, o, out, true); fn_open(c, c->main); c->tex_cmp = o->spec[2];
    u32 zero = kv4(c, 0, 0, 0, 0), one = kv4(c, 1, 1, 1, 1), diff = link_in(c, 0, true, false), spec = link_in(c, 1, true, false), cur = diff, temp = zero, prev = 0; int prev_op = 0;
    for (int j = 0; j < 8; j++) {
        bool common = o->spec[6] != 0;
        u32 slot = FFP_OP + 3 * j;
        int cop = k->s[j].cop, aop = k->s[j].aop; if (cop <= 1) break; // D3DTOP_DISABLE dừng cả chuỗi
        u32 tex = one;
        if (k->s[j].tex) {
            u32 co = link_in(c, LINK_TEX + j, false, false); if (common || k->s[j].proj) {
                u32 projected = V(SpvOpVectorTimesScalar, c->v4, co, rcp(c, ex(c, co, 3)));
                co = common ? ff_pick(c, ff_eq(c, ex(c, sys(c, slot + 2), 1), 1), projected, co) : projected;
            }
            u32 lum = 0;
            if (prev && common) {
                u32 op = ex(c, sys(c, slot - 3), 0);
                lum = ff_eq(c, op, 23);
                co = ff_pick(c, V(SpvOpLogicalOr, c->b, ff_eq(c, op, 22), lum), bump(c, j - 1, co, prev), co);
            } else if (prev && (prev_op == 22 || prev_op == 23)) co = bump(c, j - 1, co, prev);
            tex = sample(c, j, k->s[j].tex, co, false, S_IMPLICIT, 0, 0);
            if (prev && (lum || prev_op == 23)) { u32 l = sys(c, SYSP_LUM + (u32)j - 1); u32 q = sat(c, c->f, fadd(c, c->f, fmul(c, c->f, ex(c, prev, 2), ex(c, l, 0)), ex(c, l, 1))); u32 lit = v3to4(c, scale3(c, xyz(c, tex), q), ex(c, tex, 3));
                tex = lum ? ff_pick(c, lum, lit, tex) : lit;
            }
        }
        if (cop == 22 || cop == 23) { prev = tex; prev_op = cop; continue; } // BUMPENVMAP: chỉ dời tọa độ của tầng sau
        prev = common ? tex : 0; u32 a[2][3], res[2];
        for (int al = 0; al < 2; al++) {
            u32 args = common ? sys(c, slot + al) : 0;
            const u8 *arg_ = al ? &k->s[j].aop : &k->s[j].cop; int op = arg_[0];
            for (int q = 0; q < 3; q++) { // arg_[1..3]: arg0, arg1, arg2
                if (common) {
                    u32 src[] = { diff, cur, tex, sys(c, SYSP_FACTOR), spec, temp, sys(c, SYSP_CONST + j) };
                    a[al][q] = ff_arg(c, ex(c, args, q + 1), src, one);
                    continue;
                }
                int w = arg_[1 + q]; u32 v; switch (w & 15) { case 0: v = diff; break; case 1: v = cur; break; case 2: v = tex; break; case 3: v = sys(c, SYSP_FACTOR); break; case 4: v = spec; break; case 5: v = temp; break; case 6: v = sys(c, SYSP_CONST + (u32)j); break; default: v = one; }
                if (w & 16) v = fsub(c, c->v4, one, v);
                if (w & 32 || (al && 0)) v = splat(c, ex(c, v, 3));
                a[al][q] = v;
            }
            if (common) {
                u32 mode = ex(c, args, 0), value = a[al][1];
                for (int i = 1; i <= 26; i++) {
                    if (i == 22 || i == 23) continue;
                    u32 x = ff_combine(c, i, a[al], cur, diff, tex, one);
                    value = ff_pick(c, ff_eq(c, mode, i), x, value);
                }
                res[al] = value;
            } else res[al] = ff_combine(c, op, a[al], cur, diff, tex, one);
        }
        u32 r = cop == 24 ? res[0] : v3to4(c, xyz(c, res[0]), ex(c, aop <= 1 ? cur : res[1], 3));
        if (common) {
            u32 alpha = ex(c, sys(c, slot + 1), 0);
            u32 av = V(SpvOpSelect, c->f, V(SpvOpFOrdLessThanEqual, c->b, alpha, KF(1)), ex(c, cur, 3), ex(c, res[1], 3));
            r = ff_pick(c, ff_eq(c, ex(c, sys(c, slot), 0), 24), res[0], v3to4(c, xyz(c, res[0]), av));
            u32 tmp = ff_eq(c, ex(c, sys(c, slot + 2), 0), 1);
            u32 op = ex(c, sys(c, slot), 0);
            u32 skip = V(SpvOpLogicalOr, c->b, ff_eq(c, op, 22), ff_eq(c, op, 23));
            temp = ff_pick(c, skip, temp, ff_pick(c, tmp, r, temp));
            cur = ff_pick(c, skip, cur, ff_pick(c, tmp, cur, r));
        } else if (k->s[j].temp) temp = r; else cur = r;
    }
    if (k->specular) cur = v3to4(c, sat(c, c->v4, fadd(c, c->v4, cur, spec)) ? xyz(c, sat(c, c->v4, fadd(c, c->v4, cur, spec))) : 0, ex(c, cur, 3));
    store(c, var(c, 4, 0), cur); c->oc_used[0] = true; ps_end(c, true, true); fn_close(c); return finish(c);
}
