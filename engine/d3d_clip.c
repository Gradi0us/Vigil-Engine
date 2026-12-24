// Clip distance và cull distance cho GPU không có (Mali): vá SPIR-V lúc dựng pipeline. Mọi bản Direct3D và OpenGL đi qua ba hàm Vulkan được bọc ở đây.
//  - Tầng hình học: biến dựng sẵn ClipDistance, CullDistance đổi thành biến nội suy thường ở location còn trống.
//  - Fragment shader: thêm một hàm vào mới, bỏ điểm ảnh khi khoảng cắt âm rồi mới gọi hàm cũ. Nội suy tuyến tính trong không gian clip nên mặt cắt đúng như phần cứng.
//  - Cull distance: tầng cuối ghi 0 hay 1 thay cho giá trị; điểm ảnh nhận 0 chỉ khi cả ba đỉnh đều âm, tức là cả hình phải bỏ.
// GPU có sẵn cả hai thì clip_install không làm gì.
#include "d3d_spv.h"
#include <stdatomic.h>
#define MIN(a, b) ((a) < (b) ? (a) : (b))
#define MAX(a, b) ((a) > (b) ? (a) : (b))

typedef struct Rec { struct Rec *next; VkShaderModule h; u32 *w; u32 n, clip, cull, locs; bool frag; } Rec; // w: chỉ giữ cho fragment shader và shader dùng khoảng cắt
typedef struct { u32 *w; size_t n, cap; bool bad; } Out;
static struct { pthread_mutex_t mu; Rec *tab[1024]; Dev *d; PFN_vkCreateShaderModule make; PFN_vkDestroyShaderModule drop; PFN_vkCreateGraphicsPipelines pipe; } K = { .mu = PTHREAD_MUTEX_INITIALIZER };
static _Atomic u32 users; // số module đang dùng khoảng cắt; 0 thì dựng pipeline không phải tra gì

static void put(Out *o, const u32 *w, size_t n) {
    if (o->n + n > o->cap) { size_t c = (o->n + n) * 2 + 64; u32 *t = realloc(o->w, c * 4); if (!t) { o->bad = true; return; } o->w = t; o->cap = c; }
    memcpy(o->w + o->n, w, n * 4); o->n += n;
}
#define OP(o, op, ...) do { const u32 a_[] = { 0, __VA_ARGS__ }; u32 h_ = (u32)COUNT_OF(a_) << 16 | (u32)(op); put(o, &h_, 1); put(o, a_ + 1, COUNT_OF(a_) - 1); } while (0)
#define COUNT_OF(a) (sizeof(a) / sizeof *(a))

typedef struct { u32 type, sc, len, elem; } Info; // type: kiểu (của biến là con trỏ). len: số phần tử nếu là mảng. elem: kiểu phần tử, hay kiểu được trỏ tới
// Đọc một lượt: location cao nhất, biến khoảng cắt
typedef struct { u32 var[2][2], len[2], locs, f32, boolean, voidt, model, entry; bool block; } Scan; // var[clip hay cull][vào hay ra]
static bool scan(const u32 *w, u32 n, Scan *s) {
    memset(s, 0, sizeof *s); if (n < 5 || w[3] > 1u << 22) return false;
    u32 bound = w[3]; Info *t = calloc(bound, sizeof *t); u32 *loc = calloc(bound, 4), *val = calloc(bound, 4); u8 *bi = calloc(bound, 1); bool ok = t && loc && val && bi;
    for (u32 k = 5; ok && k < n;) {
        u32 op = w[k] & 0xffff, c = w[k] >> 16; const u32 *a = w + k + 1; if (!c || k + c > n) { ok = false; break; } if (op == SpvOpFunction) break; c--;
#define ID(i) (c > (i) && a[i] < bound)
        if (op == SpvOpEntryPoint && c >= 2) { s->model = a[0]; s->entry = a[1]; }
        else if (op == SpvOpDecorate && c >= 3 && ID(0)) { if (a[1] == SpvDecorationLocation) loc[a[0]] = a[2] + 1; else if (a[1] == SpvDecorationBuiltIn) bi[a[0]] = a[2] == SpvBuiltInClipDistance ? 1 : a[2] == SpvBuiltInCullDistance ? 2 : 0; }
        else if (op == SpvOpMemberDecorate && c >= 4 && a[2] == SpvDecorationBuiltIn && (a[3] == SpvBuiltInClipDistance || a[3] == SpvBuiltInCullDistance)) s->block = true;
        else if (op == SpvOpTypeVoid && ID(0)) s->voidt = a[0];
        else if (op == SpvOpTypeBool && ID(0)) s->boolean = a[0];
        else if (op == SpvOpTypeFloat && ID(0) && a[1] == 32) s->f32 = a[0];
        else if (op == SpvOpConstant && c >= 3 && ID(1)) val[a[1]] = a[2];
        else if (op == SpvOpTypeMatrix && ID(0)) t[a[0]] = (Info){ .len = a[2], .elem = a[1] };
        else if (op == SpvOpTypeArray && ID(0) && ID(1) && ID(2)) t[a[0]] = (Info){ .len = val[a[2]], .elem = a[1] };
        else if (op == SpvOpTypePointer && ID(0) && ID(2)) t[a[0]] = (Info){ .sc = a[1], .elem = a[2] };
        else if (op == SpvOpVariable && ID(0) && ID(1) && (a[2] == SpvStorageClassInput || a[2] == SpvStorageClassOutput)) {
            u32 e = t[a[0]].elem, id = a[1], out = a[2] == SpvStorageClassOutput;
            if (bi[id]) { while (t[e].len && t[t[e].elem].len) e = t[e].elem; u32 q = bi[id] - 1u; s->var[q][out] = id; if (t[e].len > s->len[q]) s->len[q] = t[e].len; }
            else if (loc[id]) { u32 size = 1; for (; t[e].len; e = t[e].elem) if (t[t[e].elem].len || size == 1) size *= t[e].len; if (size > 32) size = 1; if (loc[id] - 1 + size > s->locs) s->locs = loc[id] - 1 + size; } // chiều "mỗi đỉnh" bị tính thừa, chỉ đẩy location ra xa hơn
        }
#undef ID
        k += c + 1;
    }
    free(t); free(loc); free(val); free(bi); return ok;
}
typedef struct { u32 at[2], n[2]; bool last, sample; } Plan; // at: location của clip và cull. n: số khoảng cắt mà tầng hình học cuối ghi ra
static bool is_var(const Scan *s, u32 id, int *q) { for (int k = 0; k < 2; k++) for (int j = 0; j < 2; j++) if (s->var[k][j] && s->var[k][j] == id) { *q = k; return true; } return false; }
// Trả module mới. frag: thêm hàm bỏ điểm ảnh
static u32 *patch(const Dev *d, const u32 *w, u32 n, const Plan *p, bool frag, size_t *out_n) {
    Scan s; Out o = { 0 }; if (!scan(w, n, &s) || s.block) return NULL;
    u32 id = w[3], fresh_f = 0, fresh_b = 0, fresh_v = 0, f32 = s.f32, bt = s.boolean, vt = s.voidt, in[2] = { s.var[0][0], s.var[1][0] }, len[2] = { p->n[0], p->n[1] }, shell = 0, c0 = 0, c1 = 0; bool add[2] = { 0 }, demote = frag && d->f13.shaderDemoteToHelperInvocation, globals = false;
    const bool mark = p->last && s.var[1][1]; // tầng cuối: ghi 0 hay 1 vào cull distance
    u8 *ptr = mark ? calloc(w[3], 1) : NULL; if (mark && !ptr) return NULL;
    if (!f32) f32 = fresh_f = id++;
    if (!bt) bt = fresh_b = id++;
    if (!vt) vt = fresh_v = id++;
    if (frag) { shell = id++; for (int q = 0; q < 2; q++) if (p->n[q] && !in[q]) { in[q] = id++; add[q] = true; } }
    put(&o, w, 5); bool caps = false, exts = false, decos = false;
    for (u32 k = 5; k < n && !o.bad;) {
        u32 op = w[k] & 0xffff, c = w[k] >> 16; const u32 *a = w + k + 1; int q = 0; bool keep = true;
        if (op == SpvOpCapability) {
            keep = a[0] != SpvCapabilityClipDistance && a[0] != SpvCapabilityCullDistance;
            if (!caps && demote) OP(&o, SpvOpCapability, SpvCapabilityDemoteToHelperInvocation);
            if (!caps && frag && p->sample) OP(&o, SpvOpCapability, SpvCapabilitySampleRateShading);
            caps = true;
        } else if (!exts) { // tên phần mở rộng đứng ngay sau các capability
            exts = true; static const char nm[] = "SPV_EXT_demote_to_helper_invocation"; bool have = !demote || w[1] >= 0x10600;
            for (u32 j = k; !have && j < n && (w[j] & 0xffff) == SpvOpExtension; j += w[j] >> 16) have = !strcmp((const char *)(w + j + 1), nm);
            if (!have) { u32 e[16]; int m = spv_str(e, nm); u32 h = (u32)(m + 1) << 16 | SpvOpExtension; put(&o, &h, 1); put(&o, e, (size_t)m); }
        }
        if (op == SpvOpEntryPoint && frag) { u32 more[2], m = 0; for (int j = 0; j < 2; j++) if (add[j]) more[m++] = in[j]; u32 h = (c + m) << 16 | op; put(&o, &h, 1); put(&o, a, 1); put(&o, &shell, 1); put(&o, a + 2, c - 3); put(&o, more, m); keep = false; }
        else if ((op == SpvOpExecutionMode || op == SpvOpExecutionModeId) && frag) { put(&o, w + k, 1); put(&o, &shell, 1); put(&o, a + 1, c - 2); keep = false; }
        else if (op == SpvOpDecorate && a[1] == SpvDecorationBuiltIn && is_var(&s, a[0], &q)) { OP(&o, SpvOpDecorate, a[0], SpvDecorationLocation, p->at[q]); if (frag && p->sample) OP(&o, SpvOpDecorate, a[0], SpvDecorationSample); keep = false; }
        else if (op == SpvOpFunction && !globals) {
            globals = true;
            if (mark || frag) { c0 = id++; OP(&o, SpvOpConstant, f32, c0, 0u); c1 = id++; OP(&o, SpvOpConstant, f32, c1, 0x3f800000u); }
        }
        // Chú thích và kiểu mới: kiểu phải đứng sau mọi chú thích, trước chỗ dùng đầu tiên
        if (op >= SpvOpTypeVoid && op <= SpvOpTypeFunction && !decos) {
            decos = true; for (int j = 0; j < 2 && frag; j++) if (add[j]) { OP(&o, SpvOpDecorate, in[j], SpvDecorationLocation, p->at[j]); if (p->sample) OP(&o, SpvOpDecorate, in[j], SpvDecorationSample); }
            if (fresh_f) OP(&o, SpvOpTypeFloat, f32, 32u);
            if (fresh_b) OP(&o, SpvOpTypeBool, bt);
            if (fresh_v) OP(&o, SpvOpTypeVoid, vt);
        }
        if (mark) {
            if ((op == SpvOpAccessChain || op == SpvOpInBoundsAccessChain) && a[2] == s.var[1][1]) ptr[a[1]] = 1;
            else if (op == SpvOpStore && ptr[a[0]]) { u32 neg = id++, v = id++; OP(&o, SpvOpFOrdLessThan, bt, neg, a[1], c0); OP(&o, SpvOpSelect, f32, v, neg, c0, c1); u32 x[2] = { a[0], v }; put(&o, w + k, 1); put(&o, x, 2); put(&o, a + 2, c - 3); keep = false; }
        }
        if (keep) put(&o, w + k, c);
        k += c;
    }
    if (frag && !o.bad) {
        // Phần khai báo mới phải nằm trước hàm đầu tiên: tách ra ở cuối rồi chèn vào
        Out g = { 0 }; u32 fnt = id++, pf = id++, u = id++, uc[8], ld[2][8], any = 0; OP(&g, SpvOpTypeInt, u, 32u, 0u);
        size_t at = 5; bool has_u = false; for (; at < o.n; at += o.w[at] >> 16) { u32 op = o.w[at] & 0xffff; if (op == SpvOpFunction) break; if (op == SpvOpTypeInt && o.w[at + 2] == 32 && !o.w[at + 3]) { u = o.w[at + 1]; has_u = true; } if (op == SpvOpTypeFunction && o.w[at + 2] == vt && o.w[at] >> 16 == 3) fnt = o.w[at + 1]; if (op == SpvOpTypePointer && o.w[at + 2] == SpvStorageClassInput && o.w[at + 3] == f32) pf = o.w[at + 1]; }
        if (has_u) g.n = 0;
        if (fnt >= w[3]) OP(&g, SpvOpTypeFunction, fnt, vt);
        if (pf >= w[3]) OP(&g, SpvOpTypePointer, pf, SpvStorageClassInput, f32);
        for (u32 j = 0; j < 8; j++) { uc[j] = id++; OP(&g, SpvOpConstant, u, uc[j], j); }
        for (int q = 0; q < 2; q++) if (add[q]) { u32 ln = id++, ar = id++, pa = id++; OP(&g, SpvOpConstant, u, ln, len[q]); OP(&g, SpvOpTypeArray, ar, f32, ln); OP(&g, SpvOpTypePointer, pa, SpvStorageClassInput, ar); OP(&g, SpvOpVariable, pa, in[q], SpvStorageClassInput); }
        else if (in[q] && s.len[q] < len[q]) len[q] = s.len[q];
        Out e = { 0 }; u32 lb = id++, no = id++, yes = id++, r = id++; OP(&e, SpvOpFunction, vt, shell, 0u, fnt); OP(&e, SpvOpLabel, lb);
        for (int q = 0; q < 2; q++) for (u32 j = 0; j < len[q] && j < 8; j++) {
            u32 pp = id++, c = id++; ld[q][j] = id++; OP(&e, SpvOpAccessChain, pf, pp, in[q], uc[j]); OP(&e, SpvOpLoad, f32, ld[q][j], pp);
            OP(&e, q ? SpvOpFOrdLessThanEqual : SpvOpFOrdLessThan, bt, c, ld[q][j], c0); if (any) { u32 t = id++; OP(&e, SpvOpLogicalOr, bt, t, any, c); any = t; } else any = c;
        }
        if (any) {
            OP(&e, SpvOpSelectionMerge, no, 0u); OP(&e, SpvOpBranchConditional, any, yes, no); OP(&e, SpvOpLabel, yes);
            if (demote) { OP(&e, SpvOpDemoteToHelperInvocation); OP(&e, SpvOpBranch, no); } else OP(&e, SpvOpKill);
            OP(&e, SpvOpLabel, no);
        }
        OP(&e, SpvOpFunctionCall, vt, r, s.entry); OP(&e, SpvOpReturn); OP(&e, SpvOpFunctionEnd);
        Out all = { 0 }; put(&all, o.w, at); put(&all, g.w, g.n); put(&all, o.w + at, o.n - at); put(&all, e.w, e.n); all.bad |= o.bad | g.bad | e.bad; free(o.w); free(g.w); free(e.w); o = all;
    }
    free(ptr); if (o.bad) { free(o.w); return NULL; }
    o.w[3] = id; *out_n = o.n; return o.w;
}

static u32 slot_of(VkShaderModule h) { u64 x = (u64)h; return (u32)(x >> 4 ^ x >> 14) & 1023; }
static Rec *find(VkShaderModule h) { Rec *r = K.tab[slot_of(h)]; while (r && r->h != h) r = r->next; return r; }
static VKAPI_ATTR VkResult VKAPI_CALL make_module(VkDevice dev, const VkShaderModuleCreateInfo *i, const VkAllocationCallbacks *al, VkShaderModule *out) {
    VkResult q = K.make(dev, i, al, out); Scan s; if (q) return q;
    const u32 n = (u32)(i->codeSize / 4); if (!scan(i->pCode, n, &s) || s.model == SpvExecutionModelGLCompute) return q;
    Rec *r = calloc(1, sizeof *r); if (!r) return q;
    r->h = *out; r->n = n; r->clip = s.len[0]; r->cull = s.len[1]; r->locs = s.locs; r->frag = s.model == SpvExecutionModelFragment;
    if (r->frag || r->clip || r->cull) { r->w = malloc(i->codeSize); if (r->w) memcpy(r->w, i->pCode, i->codeSize); }
    if (r->clip || r->cull) atomic_fetch_add(&users, 1);
    pthread_mutex_lock(&K.mu); r->next = K.tab[slot_of(r->h)]; K.tab[slot_of(r->h)] = r; pthread_mutex_unlock(&K.mu); return q;
}
static VKAPI_ATTR void VKAPI_CALL drop_module(VkDevice dev, VkShaderModule h, const VkAllocationCallbacks *al) {
    pthread_mutex_lock(&K.mu); Rec **p = &K.tab[slot_of(h)]; while (*p && (*p)->h != h) p = &(*p)->next; Rec *r = *p; if (r) *p = r->next; pthread_mutex_unlock(&K.mu);
    if (r) { if (r->clip || r->cull) atomic_fetch_sub(&users, 1); free(r->w); free(r); }
    K.drop(dev, h, al);
}
static VkShaderModule module_of(VkDevice dev, const u32 *w, size_t n) {
    VkShaderModuleCreateInfo i = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, NULL, 0, n * 4, w }; VkShaderModule h = VK_NULL_HANDLE; if (K.make(dev, &i, NULL, &h)) return VK_NULL_HANDLE;
    const char *dir = getenv("VIGIL_SPV_CLIP"); if (dir) { static _Atomic int k; char f[600]; snprintf(f, sizeof f, "%s/clip_%03d.spv", dir, atomic_fetch_add(&k, 1)); FILE *o = fopen(f, "wb"); if (o) { fwrite(w, 4, n, o); fclose(o); } }
    return h;
}
static const u32 blank_fs[] = { 0x07230203, 0x10300, 0, 5, 0, 2 << 16 | SpvOpCapability, SpvCapabilityShader, 3 << 16 | SpvOpMemoryModel, 0, 1, 5 << 16 | SpvOpEntryPoint, SpvExecutionModelFragment, 3, 0x6e69616d, 0, 3 << 16 | SpvOpExecutionMode, 3, SpvExecutionModeOriginUpperLeft,
    2 << 16 | SpvOpTypeVoid, 1, 3 << 16 | SpvOpTypeFunction, 2, 1, 5 << 16 | SpvOpFunction, 1, 3, 0, 2, 2 << 16 | SpvOpLabel, 4, 1 << 16 | SpvOpReturn, 1 << 16 | SpvOpFunctionEnd };
static int rank_of(VkShaderStageFlagBits s) { return s == VK_SHADER_STAGE_VERTEX_BIT ? 1 : s == VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT ? 2 : s == VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT ? 3 : s == VK_SHADER_STAGE_GEOMETRY_BIT || s == VK_SHADER_STAGE_MESH_BIT_EXT ? 4 : 0; }
static VkResult one(VkDevice dev, VkPipelineCache c, const VkGraphicsPipelineCreateInfo *in, const VkAllocationCallbacks *al, VkPipeline *out) {
    VkPipelineShaderStageCreateInfo st[8]; Rec rec[8]; VkShaderModule tmp[8]; u32 nt = 0, ns = in->stageCount; bool used = false, bad = false; int last = -1, frag = -1; Plan p = { 0 }; u32 locs = 0, most = 0;
    if (ns > 7) return K.pipe(dev, c, 1, in, al, out);
    pthread_mutex_lock(&K.mu); // chép ra: chương trình không được hủy module khi đang dựng pipeline bằng nó, nên r->w còn sống
    for (u32 k = 0; k < ns; k++) { st[k] = in->pStages[k]; Rec *r = find(st[k].module); rec[k] = r ? *r : (Rec){ 0 }; }
    pthread_mutex_unlock(&K.mu);
    for (u32 k = 0; k < ns; k++) {
        used |= rec[k].clip || rec[k].cull; locs = MAX(locs, rec[k].locs); most = MAX(most, rec[k].clip); if (st[k].stage == VK_SHADER_STAGE_FRAGMENT_BIT) frag = (int)k;
        if (rank_of(st[k].stage) && (last < 0 || rank_of(st[k].stage) > rank_of(st[last].stage))) last = (int)k;
    }
    if (!used || last < 0) return K.pipe(dev, c, 1, in, al, out);
    p.n[0] = MIN(rec[last].clip, 8u); p.n[1] = MIN(rec[last].cull, 8u); p.at[0] = locs; p.at[1] = locs + most;
    p.sample = in->pMultisampleState && in->pMultisampleState->rasterizationSamples > 1 && K.d->f.sampleRateShading;
    const u32 room = MIN(K.d->props.limits.maxVertexOutputComponents, K.d->props.limits.maxFragmentInputComponents) / 4;
    if (locs + most + 8 > room && locs + most + p.n[1] > room) { static _Atomic bool said; if (!atomic_exchange(&said, true)) fprintf(stderr, "vigil: hết location cho khoảng cắt (%u đã dùng), bỏ qua mặt phẳng cắt\n", locs); }
    for (u32 k = 0; k < ns && !bad; k++) {
        const bool f = (int)k == frag, cut = f && (p.n[0] || p.n[1]); if (!cut && !rec[k].clip && !rec[k].cull) continue;
        Plan q = p; q.last = (int)k == last; size_t n = 0; u32 *w = rec[k].w ? patch(K.d, rec[k].w, rec[k].n, &q, cut, &n) : NULL; VkShaderModule h = w ? module_of(dev, w, n) : VK_NULL_HANDLE; free(w);
        if (h) st[k].module = tmp[nt++] = h; else bad = true;
    }
    if (!bad && frag < 0 && (p.n[0] || p.n[1]) && !(in->pRasterizationState && in->pRasterizationState->rasterizerDiscardEnable)) { // chỉ vẽ chiều sâu: thêm fragment shader rỗng để còn chỗ mà bỏ điểm ảnh
        size_t n = 0; u32 *w = patch(K.d, blank_fs, COUNT_OF(blank_fs), &p, true, &n); VkShaderModule h = w ? module_of(dev, w, n) : VK_NULL_HANDLE; free(w);
        if (h) { tmp[nt++] = h; st[ns++] = (VkPipelineShaderStageCreateInfo){ .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_FRAGMENT_BIT, .module = h, .pName = "main" }; } else bad = true;
    }
    VkResult r = VK_ERROR_FEATURE_NOT_PRESENT; if (bad) fprintf(stderr, "vigil: không vá được shader có khoảng cắt\n"); // đưa nguyên cho driver thì driver sập
    else { VkGraphicsPipelineCreateInfo i = *in; i.pStages = st; i.stageCount = ns; r = K.pipe(dev, c, 1, &i, al, out); }
    for (u32 k = 0; k < nt; k++) K.drop(dev, tmp[k], NULL);
    return r;
}
static VKAPI_ATTR VkResult VKAPI_CALL make_pipes(VkDevice dev, VkPipelineCache c, uint32_t n, const VkGraphicsPipelineCreateInfo *i, const VkAllocationCallbacks *al, VkPipeline *out) {
    if (!atomic_load(&users)) return K.pipe(dev, c, n, i, al, out);
    VkResult r = VK_SUCCESS; for (u32 k = 0; k < n; k++) { out[k] = VK_NULL_HANDLE; VkResult q = one(dev, c, &i[k], al, &out[k]); if (q) r = q; } return r;
}
void clip_install(Dev *d) {
    if (d->f.shaderClipDistance && d->f.shaderCullDistance) return;
    K.d = d; K.make = d->vkCreateShaderModule; K.drop = d->vkDestroyShaderModule; K.pipe = d->vkCreateGraphicsPipelines;
    d->vkCreateShaderModule = make_module; d->vkDestroyShaderModule = drop_module; d->vkCreateGraphicsPipelines = make_pipes;
}
