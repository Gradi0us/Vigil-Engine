// Luật tham số của runtime Direct3D 12 trên Windows 11: sai thì trả lỗi ngay ở hàm tạo.
// Nhiều game dò khả năng máy bằng cách tạo thử, nên từ chối đúng chỗ cũng quan trọng như tạo được.
void dxbc_digest(const u8 *blob, size_t size, u32 *h) __attribute__((weak)); // nt_d3dc.c
#define NODE_BAD(n) ((n) & ~1u) // máy chỉ có một GPU: 0 và 1 là như nhau

// ---- hộp DXBC ----
static u32 code_check(const Code *c, bool full) { // full: tính lại tổng kiểm
    if (!c->p && !c->n) return 0;
    if (!c->p || !c->n) return E_INVALIDARG;
    const u8 *p = c->p; u32 size, h[4], sum[4];
    if (c->n < 32) return E_INVALIDARG;
    if (memcmp(p, "DXBC", 4)) return E_FAIL;
    memcpy(&size, p + 24, 4); if (size > c->n || size < 32) return E_INVALIDARG;
    memcpy(sum, p + 4, 16);
    // Toàn 0, 1 hay 2 là chữ ký để trống hoặc bỏ qua của DXC: vẫn nhận
    if (!full || !dxbc_digest || (sum[0] == sum[1] && sum[1] == sum[2] && sum[2] == sum[3])) return 0;
    dxbc_digest(p, size, h); return memcmp(h, sum, 16) ? E_INVALIDARG : 0;
}

// ---- root signature ----
typedef struct { u32 cls, space, lo, hi, vis; } RsSpan;
static bool rs_overlap(const RsSpan *a, const RsSpan *b) { return a->cls == b->cls && a->space == b->space && a->lo <= b->hi && b->lo <= a->hi && (a->vis == b->vis || !a->vis || !b->vis); }
static const char *rs_rules(const RootDesc *d) { // NULL: hợp lệ
    static const u8 cls_of[5] = { 0, 2, 2, 0, 1 }; // tham số root -> loại dải: SRV 0, UAV 1, CBV 2, SAMPLER 3
    const char *why = NULL; u32 n = 0; RsSpan *s = malloc(((size_t)d->np + d->nr + d->ns + 1) * sizeof *s); if (!s) return "out of memory";
    for (u32 i = 0; i < d->np && !why; i++) {
        const RsParam *p = &d->p[i]; if (p->vis > 7) { why = "ShaderVisibility is invalid"; break; }
        if (p->type) {
            s[n++] = (RsSpan){ cls_of[p->type], p->b, p->a, p->a, p->vis };
            if (p->type != 1 && d->ver >= 2 && (p->n & ~14u || p->n & (p->n - 1))) why = "root descriptor flags are invalid";
            continue;
        }
        bool samp = false, view = false, open = false;
        for (u32 k = 0; k < p->nr && !why; k++) {
            const RsRange *r = &d->r[p->r0 + k]; u32 data = r->flags & 14;
            if (r->type > 3) { why = "descriptor range type is invalid"; break; }
            if (r->type == 3) samp = true; else view = true;
            if (samp && view) why = "samplers cannot share a table with other descriptors";
            else if (!r->n) why = "descriptor range is empty";
            else if (r->n != ~0u && r->base + (r->n - 1) < r->base) why = "descriptor range runs past the last register";
            else if (open && r->off == ~0u) why = "range appended after an unbounded range";
            else if (d->ver >= 2 && ((r->flags & ~0x1000fu) || data & (data - 1) || (r->type == 3 && data) || ((r->flags & 1) && r->flags & 0x10008))) why = "descriptor range flags are invalid";
            open = r->n == ~0u; s[n++] = (RsSpan){ r->type, r->space, r->base, r->n == ~0u ? ~0u : r->base + (r->n - 1), p->vis };
        }
    }
    for (u32 i = 0; i < d->ns && !why; i++) {
        const u32 *q = d->s[i]; float bias; memcpy(&bias, q + 4, 4);
        for (int k = 1; k < 4; k++) if (!q[k] || q[k] > 5) why = "static sampler address mode is invalid";
        if (q[5] > 16) why = "static sampler MaxAnisotropy is above 16";
        if (!(bias >= -16.f && bias < 16.f)) why = "static sampler MipLODBias is out of range";
        if (q[12] > 7) why = "static sampler ShaderVisibility is invalid";
        s[n++] = (RsSpan){ 3, q[11], q[10], q[10], q[12] };
    }
    for (u32 i = 1; i < n && !why; i++) for (u32 k = 0; k < i; k++) if (rs_overlap(&s[i], &s[k])) { why = "two bindings use the same register"; break; }
    free(s); return why;
}
static bool rs_reserved(const RootDesc *d) { // space 0xFFFFFFF0 trở lên để dành cho driver
    for (u32 i = 0; i < d->np; i++) { const RsParam *p = &d->p[i]; if (p->type && p->b >= 0xfffffff0u) return true; for (u32 k = 0; !p->type && k < p->nr; k++) if (d->r[p->r0 + k].space >= 0xfffffff0u) return true; }
    for (u32 i = 0; i < d->ns; i++) if (d->s[i][11] >= 0xfffffff0u) return true;
    return false;
}

// ---- tài nguyên và heap ----
static bool depth_capable(u32 f) { return f == 19 || f == 20 || f == 39 || f == 40 || f == 44 || f == 45 || f == 53 || f == 55; }
static u32 heap_props_check(const HeapProps *h) {
    if (!h || !h->type || h->type > 5 || NODE_BAD(h->create) || NODE_BAD(h->visible)) return E_INVALIDARG;
    if (h->type == 4) return !h->page || h->page > 3 || !h->pool || h->pool > 2 ? E_INVALIDARG : 0;
    return h->page || h->pool ? E_INVALIDARG : 0;
}
static bool tex_small(const ResDesc *d) { // căn 4 KB: mip lớn nhất phải vừa 16 ô 4 KB
    const DxFmt *f = dx_format(d->fmt); if (!f || !f->bytes || d->samples > 1 || d->flags & 3) return false;
    u32 per = 4096 / f->bytes, w = 1, h = 1; while (w * h * 2 <= per) { if (w <= h) w *= 2; else h *= 2; }
    if (d->dim == 2) { w *= h; h = 1; } if (d->dim == 4) return d->w * d->h * d->layers * f->bytes <= 65536;
    w *= MAX(f->bw, 1u); h *= MAX(f->bh, 1u); return ((d->w + w - 1) / w) * ((d->h + h - 1) / h) <= 16;
}
static u32 res_rules(const ResDesc *d) { // gọi sau res_check
    if (d->flags & ~0x1ffu) return E_INVALIDARG;
    if (d->dim == 1) return d->quality || (d->align && d->align != 65536) || d->flags & (2 | 0x20) ? E_INVALIDARG : 0;
    const DxFmt *f = dx_format(d->fmt); const bool rt = d->flags & 1, ds = d->flags & 2;
    if (d->quality && d->quality < 0xfffffffeu) return E_INVALIDARG; // mỗi cỡ MSAA chỉ báo một mức chất lượng
    if (ds && (d->flags & (1 | 4 | 0x20) || !depth_capable(d->fmt))) return E_INVALIDARG;
    if (d->flags & 8 && !ds) return E_INVALIDARG;
    if (d->samples > 1 && (d->dim != 3 || !(rt || ds) || d->flags & 0x20)) return E_INVALIDARG;
    if (f && f->bw > 1 && d->flags & 7) return E_INVALIDARG;
    if (d->align == 4096) return tex_small(d) ? 0 : E_INVALIDARG;
    if (d->align && d->align != 65536 && d->align != 4 << 20) return E_INVALIDARG;
    return 0;
}
typedef struct { u32 fmt; float v[4]; } ClearValue; // D3D12_CLEAR_VALUE: màu, hoặc {depth, stencil}
static u32 clear_check(const ResDesc *d, const ClearValue *v) {
    if (!v) return 0;
    if (d->dim == 1 || !(d->flags & 3)) return E_INVALIDARG;
    const DxFmt *a = dx_format(d->fmt), *b = dx_format(v->fmt); if (!a || !b || !v->fmt) return E_INVALIDARG;
    if (b->typeless == v->fmt) return E_INVALIDARG; // định dạng xoá phải có kiểu
    if (v->fmt != d->fmt && (!b->typeless || (a->typeless ? a->typeless : d->fmt) != b->typeless)) return E_INVALIDARG;
    return d->flags & 2 && !(v->v[0] >= 0 && v->v[0] <= 1) ? E_INVALIDARG : 0;
}
static u32 state_check(const HeapProps *h, u32 state) { // heap CPU chỉ nhận một trạng thái đầu
    if (h->type == 2) return state && state != 0xAC3 ? E_INVALIDARG : 0;
    return h->type == 3 && state && state != 0x400 ? E_INVALIDARG : 0;
}
enum { HF_NO_BUFFER = 4, HF_NO_TARGET = 0x40, HF_NO_PLAIN = 0x80 };
static u32 heap_flags_of(const ResDesc *d) { return d->dim == 1 ? HF_NO_TARGET | HF_NO_PLAIN : HF_NO_BUFFER | (d->flags & 3 ? HF_NO_PLAIN : HF_NO_TARGET); } // loại tài nguyên này nằm trong heap kiểu nào
static bool heap_allows(u32 heap_flags, const ResDesc *d) { return !(heap_flags & (d->dim == 1 ? HF_NO_BUFFER : d->flags & 3 ? HF_NO_TARGET : HF_NO_PLAIN)); }
static u32 heap_check(const HeapDesc *d) {
    if (!d || !d->size || heap_props_check(&d->p)) return E_INVALIDARG;
    if (d->align && d->align != 65536 && d->align != 4 << 20) return E_INVALIDARG;
    const u32 no = HF_NO_BUFFER | HF_NO_TARGET | HF_NO_PLAIN; return d->flags & ~0x1fedu || (d->flags & no) == no ? E_INVALIDARG : 0;
}

// ---- pipeline ----
static bool blend_ok(u32 f, bool alpha) { return f && f <= 21 && f != 12 && f != 13 && !(alpha && (f == 3 || f == 4 || f == 9 || f == 10 || f == 16 || f == 17)); }
static u32 gfx_rules(const GfxDesc *g, bool mesh) {
    if (NODE_BAD(g->node) || g->flags & ~0xfu) return E_INVALIDARG;
    if (g->samples > 1 && (g->samples & (g->samples - 1) || g->samples > 16)) return E_INVALIDARG;
    if (g->quality && g->quality < 0xfffffffeu) return E_INVALIDARG;
    for (u32 k = g->nrt; k < 8; k++) if (g->rtv[k]) return E_INVALIDARG;
    if (!mesh) {
        if (!g->topo || g->topo > 4 || g->cut > 2) return E_INVALIDARG;
        if ((g->topo == 4) != (g->hs.p != NULL)) return E_INVALIDARG;
    }
    if (g->rs.fill < 2 || g->rs.fill > 3 || !g->rs.cull || g->rs.cull > 3) return E_INVALIDARG;
    if (g->blend.rt[0].logic && g->blend.indep) return E_INVALIDARG;
    for (u32 k = 0; k < (g->blend.indep ? g->nrt : MIN(g->nrt, 1u)); k++) {
        const RtBlend *b = &g->blend.rt[k]; if (b->mask & ~15 || (b->on && b->logic)) return E_INVALIDARG;
        if (b->on && (!blend_ok(b->src, false) || !blend_ok(b->dst, false) || !blend_ok(b->srca, true) || !blend_ok(b->dsta, true) || !b->op || b->op > 5 || !b->opa || b->opa > 5)) return E_INVALIDARG;
        if (b->logic && b->lop > 15) return E_INVALIDARG;
    }
    const u32 *z = g->dsd.v; if (z[0] && (!z[2] || z[2] > 8 || z[1] > 1)) return E_INVALIDARG;
    if (z[3]) for (int k = 0; k < 2; k++) { const StencilSide *s = k ? &g->dsd.b : &g->dsd.f; if (!s->func || s->func > 8 || !s->fail || s->fail > 8 || !s->zfail || s->zfail > 8 || !s->pass || s->pass > 8) return E_INVALIDARG; }
    return 0;
}
static bool in_read(const Code *c, const ShElem *in) { // đầu vào này có được đọc không. DXIL: bộ dịch đánh dấu mọi đầu vào, nên hỏi thẳng chữ ký
    if (in->sysval || !in->used || !strncasecmp(in->name, "SV_", 3)) return false;
    u32 n = 0, k; const u8 *p; if (!dxbc_chunk(c->p, c->n, "DXIL", &k) || !(p = dxbc_chunk(c->p, c->n, "ISG1", &n)) || n < 8) return true;
    u32 cnt, at; memcpy(&cnt, p, 4); memcpy(&at, p + 4, 4);
    for (u32 i = 0; i < cnt && at <= n && n - at >= 32; i++, at += 32) { u32 w[3]; memcpy(w, p + at, 12); if (w[2] == in->index && w[1] < n && !strncasecmp((const char *)p + w[1], in->name, MIN(n - w[1], (u32)sizeof in->name - 1))) return p[at + 25] != 0; }
    return true;
}
static u32 layout_rules(const GfxDesc *g, const Root *root, const Shader *vs) { // bố cục đỉnh phải hợp lệ và cấp đủ đầu vào cho VS
    const InputLayout *il = &g->il; if (il->n > 32 || (il->n && !il->e)) return E_INVALIDARG;
    if (il->n && !(root->d.flags & 1)) return E_INVALIDARG;
    for (u32 i = 0; i < il->n; i++) {
        const InputElem *e = &il->e[i]; const DxFmt *f = dx_format(e->fmt); if (!e->name || !f || !f->bytes || f->bw > 1 || e->slot >= 32 || e->cls > 1 || (!e->cls && e->step)) return E_INVALIDARG;
        const size_t l = strlen(e->name); if (!l || (e->name[l - 1] >= '0' && e->name[l - 1] <= '9')) return E_INVALIDARG;
        if (e->off != ~0u && e->off % MIN(4u, (u32)f->bytes)) return E_INVALIDARG;
        for (u32 k = 0; k < i; k++) if (il->e[k].index == e->index && !strcasecmp(il->e[k].name, e->name)) return E_INVALIDARG;
    }
    for (int k = 0; k < vs->in_n; k++) {
        const ShElem *in = &vs->in[k]; if (!in_read(&g->vs, in)) continue;
        bool hit = false; for (u32 i = 0; i < il->n && !hit; i++) hit = il->e[i].index == in->index && !strcasecmp(il->e[i].name, in->name);
        if (!hit) return E_INVALIDARG;
    }
    return 0;
}
static bool stage_links(const Shader *from, const Shader *to, const Code *ps) { // PS đọc thứ mà tầng trước không ghi ra thì không nối được
    for (int k = 0; k < to->in_n; k++) {
        const ShElem *in = &to->in[k]; if (!in_read(ps, in)) continue;
        bool hit = false; for (int i = 0; i < from->out_n && !hit; i++) hit = from->out[i].index == in->index && !strcasecmp(from->out[i].name, in->name);
        if (!hit) return false;
    }
    return true;
}
