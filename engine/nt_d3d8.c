// d3d8.dll của engine: lớp mỏng trên nt_d3d9.c. Tệp này được nt_d3d9.c gộp vào (cùng đơn vị dịch) để dùng thẳng Dev9, Tex, Buf;
// khi Makefile dịch riêng nó thì không có gì bên trong.
// Khác nhau giữa hai đời: shader và state block là số chứ không phải đối tượng, khai báo đỉnh đi kèm vertex shader, trạng thái lọc ảnh nằm trong SetTextureStageState.
#ifndef VIGIL_D3D9_INNER
typedef int d3d8_in_d3d9;
#else
#define ID8(n, a, b, c, ...) static const Guid IID8_##n = { a, b, c, { __VA_ARGS__ } };
ID8(D3D, 0x1DD9E8DA, 0x1C77, 0x4D40, 0xB0, 0xCF, 0x98, 0xFE, 0xFD, 0xFF, 0x95, 0x12) ID8(Device, 0x7385E5DF, 0x8FE8, 0x41D5, 0x86, 0xB6, 0xD7, 0xB4, 0x85, 0x47, 0xB6, 0xCF)
ID8(Resource, 0x1B36BB7B, 0x09B7, 0x410A, 0xB4, 0x45, 0x7D, 0x14, 0x30, 0xD7, 0xB3, 0x3F) ID8(VB, 0x8AEEEAC7, 0x05F9, 0x44D4, 0xB5, 0x91, 0x00, 0x0B, 0x0D, 0xF1, 0xCB, 0x95)
ID8(Volume, 0xBD7349F5, 0x14F1, 0x42E4, 0x9C, 0x79, 0x97, 0x23, 0x80, 0xDB, 0x40, 0xC0) ID8(SwapC, 0x928C088B, 0x76B9, 0x4C6B, 0xA5, 0x36, 0xA5, 0x90, 0x85, 0x38, 0x76, 0xCD)
ID8(Surface, 0xB96EEBCA, 0xB326, 0x4EA5, 0x88, 0x2F, 0x2F, 0xF5, 0xBA, 0xE0, 0x21, 0xDD) ID8(IB, 0x0E689C9A, 0x053D, 0x44A0, 0x9D, 0x92, 0xDB, 0x0E, 0x3D, 0x75, 0x0F, 0x86)
ID8(BaseTex, 0xB4211CFA, 0x51B9, 0x4A9F, 0xAB, 0x78, 0xDB, 0x99, 0xB2, 0xBB, 0x67, 0x8E) ID8(Texture, 0xE4CDD575, 0x2866, 0x4F01, 0xB1, 0x2E, 0x7E, 0xEC, 0xE1, 0xEC, 0x93, 0x58)
ID8(CubeTex, 0x3EE5B968, 0x2ACA, 0x4C34, 0x8B, 0xB5, 0x7E, 0x0C, 0x3D, 0x19, 0xB7, 0x50) ID8(VolTex, 0x4B8AAAFA, 0x140F, 0x42BA, 0x91, 0x31, 0x59, 0x7E, 0xAF, 0xAA, 0x2E, 0xAD)
static bool iid8_ok(const Res *r, const Guid *g) {
    if (guid_eq(g, &IID_UNK)) return true;
#define IS8(n) guid_eq(g, &IID8_##n)
    switch (r->kind) { case K_SURF: return IS8(Surface); case K_VOL: return IS8(Volume); case K_TEX: return IS8(Texture) || IS8(BaseTex) || IS8(Resource); case K_CUBE: return IS8(CubeTex) || IS8(BaseTex) || IS8(Resource);
    case K_VOLTEX: return IS8(VolTex) || IS8(BaseTex) || IS8(Resource); case K_VB: return IS8(VB) || IS8(Resource); case K_IB: return IS8(IB) || IS8(Resource); case K_SWAP: return IS8(SwapC); }
    return false;
}
// ---- tài nguyên ----
R(r8_qi) { Res *r = P(Res, 0); void **o = P(void *, 2); if (!o) return E_POINTER; *o = NULL; if (!iid8_ok(r, P(Guid, 1))) return E_NOINTERFACE; res_add(res_of(r)); *o = r; return 0; }
R(s8_container) { SF; void **o = P(void *, 2); const Guid *g = P(Guid, 1); if (!o) return INVALIDCALL; *o = NULL; if (!t->standalone) { if (!iid8_ok(&t->r, g)) return E_NOINTERFACE; res_add(&t->r); *o = t; return 0; }
    if (t->container && iid8_ok((Res *)t->container, g)) { res_add(t->container); *o = t->container; return 0; } if (guid_eq(g, &IID_UNK) || IS8(Device)) { atomic_fetch_add(&d->ref, 1); *o = d; return 0; } return E_NOINTERFACE; }
static u32 desc8(const Tex *t, u32 l, u32 *o) { // cỡ byte đứng chỗ của MultiSampleQuality
    u32 w = dim(t->w, l), h = dim(t->h, l), z = dim(t->d, l), us = t->usage & ~(u32)USE_AUTOGEN; if (!o) return INVALIDCALL;
    if (t->vol) { u32 v[8] = { t->f->d3d, rtype(t), us, t->pool, tex_pitch(t, l) * tex_rows(t, l) * z, w, h, z }; memcpy(o, v, sizeof v); } else { u32 v[8] = { t->f->d3d, rtype(t), us, t->pool, tex_pitch(t, l) * tex_rows(t, l), t->ms > 1 ? t->ms : 0, w, h }; memcpy(o, v, sizeof v); }
    return 0;
}
R(s8_desc) { SF; return desc8(t, s->level, P(u32, 1)); }
R(t8_desc) { TX; return U32(1) >= t->levels ? INVALIDCALL : desc8(t, U32(1), P(u32, 2)); }
#define RES8_HEAD r8_qi, r_add, r_rel, r_dev, r_priv_set, r_priv_get, r_priv_free, r_prio_set, r_prio, r_preload, r_type
#define TEX8_HEAD RES8_HEAD, t_setlod, t_lod, t_levels, t8_desc
static const ApiFn v8_surf[] = { r8_qi, r_add, r_rel, r_dev, r_priv_set, r_priv_get, r_priv_free, s8_container, s8_desc, s_lock, s_unlock };
static const ApiFn v8_vol[] = { r8_qi, r_add, r_rel, r_dev, r_priv_set, r_priv_get, r_priv_free, s8_container, s8_desc, v_lock, v_unlock };
static const ApiFn v8_tex[] = { TEX8_HEAD, t_sub, t_lock, t_unlock, t_dirty };
static const ApiFn v8_cube[] = { TEX8_HEAD, c_sub, c_lock, c_unlock, c_dirty };
static const ApiFn v8_voltex[] = { TEX8_HEAD, t_sub, vt_lockbox, t_unlock, vt_dirty };
static const ApiFn v8_buf[] = { RES8_HEAD, b_lock, b_unlock, b_desc };
static void d8_tex_vt(Tex *t) { // tex_new gọi cho mọi ảnh của thiết bị D3D8
    t->r.vt = t->cube ? com_vtable("IDirect3DCubeTexture8", v8_cube, COUNT(v8_cube)) : t->vol ? com_vtable("IDirect3DVolumeTexture8", v8_voltex, COUNT(v8_voltex)) : com_vtable("IDirect3DTexture8", v8_tex, COUNT(v8_tex));
    u64 s = t->vol ? com_vtable("IDirect3DVolume8", v8_vol, COUNT(v8_vol)) : com_vtable("IDirect3DSurface8", v8_surf, COUNT(v8_surf)); for (u32 k = 0; k < t->layers * t->levels; k++) t->subs[k].r.vt = s;
}
D(d8_newvb) { u32 e = d_newvb_(d, c); if (!e) (*P(Buf *, 5))->r.vt = com_vtable("IDirect3DVertexBuffer8", v8_buf, COUNT(v8_buf)); return e; }
D(d8_newib) { u32 e = d_newib_(d, c); if (!e) (*P(Buf *, 5))->r.vt = com_vtable("IDirect3DIndexBuffer8", v8_buf, COUNT(v8_buf)); return e; }
D(d8_newrt) { return newsurf(d, U32(1), U32(2), U32(3), USE_RT, 0, U32(4), U32(5), P(void *, 6)); }
D(d8_newds) { u32 f = U32(3); return newsurf(d, U32(1), U32(2), f, USE_DS, 0, U32(4), f == 70, P(void *, 5)); }
D(d8_newimg) { return newsurf(d, U32(1), U32(2), U32(3), 0, POOL_SYSMEM, 0, true, P(void *, 4)); }
D(d8_copyrects) { // chép giữa hai mặt bất kỳ, không co giãn, không đổi định dạng
    Surf *a = P(Surf, 1), *b = P(Surf, 4); const Rect *r = P(Rect, 2); u32 n = U32(3); const i32 *pt = P(i32, 5); if (!a || !b || a == b || a->t->f != b->t->f || a->t->f->depth) return INVALIDCALL; Tex *s = a->t, *t = b->t; Rect all = { 0, 0, (i32)dim(s->w, a->level), (i32)dim(s->h, a->level) }; if (!r || !n) { r = &all; n = 1; }
    i32 tw = (i32)dim(t->w, b->level), th = (i32)dim(t->h, b->level); for (u32 k = 0; k < n; k++) { i32 x = pt ? pt[2 * k] : r[k].l, y = pt ? pt[2 * k + 1] : r[k].t; if (r[k].l < 0 || r[k].t < 0 || r[k].r > all.r || r[k].b > all.b || r[k].r <= r[k].l || r[k].b <= r[k].t || x < 0 || y < 0 || x + r[k].r - r[k].l > tw || y + r[k].b - r[k].t > th) return INVALIDCALL; }
    tex_flush(t); u32 si = sub_of(s, a->layer, a->level), ti = sub_of(t, b->layer, b->level), bw = s->f->bw; bool gpu = s->pool == POOL_DEFAULT && t->pool == POOL_DEFAULT && s->vk == t->vk && s->ms == t->ms && !s->conv; if (gpu) tex_flush(s);
    else { if (!sys_need(s)) return E_OUTOFMEMORY; if (s->st[si].gpu) { if (!tex_read(s, si, s->sys + s->off[si], tex_pitch(s, a->level), false)) return E_FAIL; s->st[si].gpu = false; } }
    for (u32 k = 0; k < n; k++) {
        i32 x = pt ? pt[2 * k] : r[k].l, y = pt ? pt[2 * k + 1] : r[k].t; Box o = { (u32)x, (u32)y, (u32)(x + r[k].r - r[k].l), (u32)(y + r[k].b - r[k].t), 0, 1 };
        if (gpu) { gfx_copy_tex(d->g, t->g, b->level, b->layer, (VkOffset3D){ x, y, 0 }, s->g, a->level, a->layer, (VkOffset3D){ r[k].l, r[k].t, 0 }, (VkExtent3D){ o.r - o.l, o.b - o.t, 1 }); gpu_wrote(b); }
        else if (t->pool == POOL_DEFAULT) copy_up(t, b->layer, b->level, &o, s, a->layer, a->level, (u32)r[k].l, (u32)r[k].t);
        else { if (!sys_back(t, ti)) return E_OUTOFMEMORY; idle_out(t); u32 sp = tex_pitch(s, a->level), tp = tex_pitch(t, b->level), rows = (o.b - o.t + bw - 1) / bw, len = (o.r - o.l + bw - 1) / bw * s->f->bytes; for (u32 j = 0; j < rows; j++) memmove(t->sys + t->off[ti] + (size_t)tp * (o.t / bw + j) + (size_t)o.l / bw * s->f->bytes, s->sys + s->off[si] + (size_t)sp * ((u32)r[k].t / bw + j) + (size_t)r[k].l / bw * s->f->bytes, len); mark(t, ti, &o); d->dirty |= DI_TEX; idle_in(t); }
    }
    d->dirty |= DI_RT; return 0;
}
// ---- trạng thái ----
D(d8_setrs) {
    u32 r = U32(1), v = U32(2); if (r == 47) { d->zbias = v; CUR; float f = -(float)(v > 16 ? 16 : v) / 65536.f; if (d->rec) BIT(m->rs, 195); s->rs[195] = fbits(f); DIRTY(DI_RASTER); return 0; } // ZBIAS: 0 tới 16, số lớn nằm gần hơn
    return d_setrs_(d, c);
}
D(d8_getrs) { if (U32(1) == 47 && arg(c, 2)) { *P(u32, 2) = d->zbias; return 0; } return d_getrs_(d, c); }
static int samp8(u32 t) { static const u8 m[26] = { [13] = 1, [14] = 2, [25] = 3, [15] = 4, [16] = 5, [17] = 6, [18] = 7, [19] = 8, [20] = 9, [21] = 10 }; return t < 26 ? m[t] : 0; }
D(d8_settss) { u32 k = U32(1), t = U32(2), v = U32(3); int q = samp8(t); if (!q) return d_settss_(d, c); if (k >= 8) return INVALIDCALL; if (q >= 5 && q <= 7 && v > 3) v = 2; CUR; if (d->rec) m->samp[k] |= 1u << q; else if (s->samp[k][q] == v) return 0; else d->tex_new |= 1u << k; s->samp[k][q] = v; DIRTY(DI_TEX); return 0; }
D(d8_gettss) { u32 k = U32(1), t = U32(2); int q = samp8(t); if (!q) return d_gettss_(d, c); if (k >= 8 || !arg(c, 3)) return INVALIDCALL; *P(u32, 3) = d->st.samp[k][q]; return 0; }
D(d8_setrt) { Surf *a = P(Surf, 1), *z = P(Surf, 2); if ((a && !(a->t->usage & USE_RT)) || (z && !(z->t->usage & USE_DS))) return INVALIDCALL; if (a) { set_ref(&d->rt[0], a); d->dirty |= DI_BLEND; } set_ref(&d->ds, z); d->dirty |= DI_RT | DI_DEPTH; full_view(d); return 0; }
D(d8_getrt) { if (!arg(c, 1)) return INVALIDCALL; return give(d->rt[0], P(void *, 1)); }
D(d8_stream) { u32 k = U32(1); if (k >= 16) return INVALIDCALL; CUR; m->vb |= 1u << k; Buf *b = P(Buf, 2); if (s->vb[k] == b && !s->vboff[k] && s->stride[k] == U32(3)) return 0; set_ref(&s->vb[k], b); s->vboff[k] = 0; s->stride[k] = U32(3); DIRTY(DI_INPUT); return 0; }
D(d8_getstream) { u32 k = U32(1); if (k >= 16 || !arg(c, 2)) return INVALIDCALL; if (arg(c, 3)) *P(u32, 3) = d->st.stride[k]; return give(d->st.vb[k], P(void *, 2)); }
D(d8_setix) { CUR; m->ib = true; set_ref(&s->ib, P(Buf, 1)); s->base8 = U32(2); return 0; }
D(d8_getix) { if (arg(c, 2)) *P(u32, 2) = d->st.base8; return give(d->st.ib, P(void *, 1)); }
D(d8_drawix) { return draw_ix(d, U32(1), (i32)d->st.base8, U32(4), U32(5)); }
// ---- shader và state block: bảng số của thiết bị ----
typedef struct Obj8 { u8 kind; Decl *decl; Sh *sh; Block *sb; u32 *tok; u32 tok_n; const u32 *cst; u32 cst_n; } Obj8; // kind: 1 vertex shader, 2 pixel shader, 3 state block
static u32 h8_new(Dev9 *d, const Obj8 *o) { // số trả ra luôn lẻ: số chẵn là FVF
    int k = 0; while (k < d->h8_n && d->h8[k].kind) k++; if (k == d->h8_n) { int n = d->h8_n ? 2 * d->h8_n : 64; Obj8 *q = realloc(d->h8, (size_t)n * sizeof *q); if (!q) return 0; memset(q + d->h8_n, 0, (size_t)(n - d->h8_n) * sizeof *q); d->h8 = q; d->h8_n = n; } d->h8[k] = *o; return (u32)k << 1 | 1; }
static Obj8 *h8_get(Dev9 *d, u32 h, int kind) { u32 k = h >> 1; return h & 1 && k < (u32)d->h8_n && d->h8[k].kind == kind ? &d->h8[k] : NULL; }
static void h8_drop(Obj8 *o) { if (o->decl) unhold(o->decl); if (o->sh) unhold(o->sh); if (o->sb) unhold(o->sb); free(o->tok); memset(o, 0, sizeof *o); }
static void d8_free(Dev9 *d) { for (int k = 0; k < d->h8_n; k++) if (d->h8[k].kind) h8_drop(&d->h8[k]); free(d->h8); d->h8 = NULL; d->h8_n = 0; }
static u32 own(Dev9 *d, void *o) { Res *r = o; (void)d; atomic_store(&r->ref, 0); atomic_fetch_sub(&r->dev->ref, 1); return 0; } // đổi lượt giữ của chương trình thành lượt giữ nội bộ
static const u8 use8[17][2] = { { 0, 0 }, { 1, 0 }, { 2, 0 }, { 3, 0 }, { 4, 0 }, { 10, 0 }, { 10, 1 }, { 5, 0 }, { 5, 1 }, { 5, 2 }, { 5, 3 }, { 5, 4 }, { 5, 5 }, { 5, 6 }, { 5, 7 }, { 0, 1 }, { 3, 1 } };
static u32 vsd_parse(const u32 *t, Elem *e, u32 *len, u32 *regs) { // D3DVSD_* -> D3DVERTEXELEMENT9; không có token kết thúc trong 1024 ô thì từ chối
    u32 n = 0, stream = 0, off = 0, k = 0; *regs = 0;
    for (;; k++) { if (k >= 1024) return INVALIDCALL; u32 v = t[k]; if (v == 0xffffffffu) break;
        switch (v >> 29) {
        case 1: stream = v & 15; off = 0; break;
        case 2: if (v >> 28 & 1) { off += (v >> 16 & 15) * 4; break; } { u32 ty = v >> 16 & 15, r = v & 31; if (ty > 7 || r > 16 || n >= 64) return INVALIDCALL; e[n++] = (Elem){ (u16)stream, (u16)off, (u8)ty, 0, use8[r][0], use8[r][1] }; if (r < 16) *regs |= 1u << r; off += decl_size((int)ty); } break;
        case 4: k += (v >> 25 & 15) * 4; break;
        case 5: k += v >> 24 & 31; break;
        case 7: return INVALIDCALL;
        }
    }
    e[n] = (Elem){ 0xff, 0, 17, 0, 0, 0 }; *len = k + 1; return 0;
}
D(d8_newvs) {
    const u32 *dt = P(u32, 1), *code = P(u32, 2); u32 *out = P(u32, 3); if (!dt || !out) return INVALIDCALL; *out = 0; Elem e[66]; u32 len, regs, r = vsd_parse(dt, e, &len, &regs); if (r) return r; Obj8 o = { .kind = 1 };
    if (code) { // chèn khai báo dcl để dùng chung bộ dịch với D3D9
        int maj; size_t n = sh_len(code, true, &maj); if (!n || maj != 1) return INVALIDCALL; u32 *q = malloc((n + 3 * 16) * 4); if (!q) return E_OUTOFMEMORY; size_t w = 0; q[w++] = 0xfffe0101u; for (u32 k = 0; k < 16; k++) if (regs >> k & 1) { q[w++] = 31; q[w++] = 0x80000000u | use8[k][0] | (u32)use8[k][1] << 16; q[w++] = 0x900f0000u | k; } memcpy(q + w, code + 1, (n - 1) * 4);
        void *s; r = sh_new(d, q, true, &s); free(q); if (r) return r; o.sh = s; own(d, s);
    }
    r = decl_new(d, e, false, &o.decl); o.tok = malloc((size_t)len * 4); if (r || !o.tok) { h8_drop(&o); return r ? r : E_OUTOFMEMORY; } memcpy(o.tok, dt, (size_t)len * 4); o.tok_n = len; *out = h8_new(d, &o); if (!*out) { h8_drop(&o); return E_OUTOFMEMORY; } return 0;
}
D(d8_setvs) {
    u32 h = U32(1); if (!(h & 1)) { CUR; m->vs = true; s->vs8 = h; if (s->vs) { set_ref(&s->vs, NULL); DIRTY(DI_SHADER | DI_SYS | DI_VSC | DI_FF); } return d_setfvf_(d, c); }
    Obj8 *o = h8_get(d, h, 1); if (!o) return INVALIDCALL; CUR; m->vs = m->decl = true; s->vs8 = h; if (s->vs != o->sh) { set_ref(&s->vs, o->sh); DIRTY(DI_SHADER | DI_SYS | DI_VSC | DI_FF); } if (s->decl != o->decl) { set_ref(&s->decl, o->decl); DIRTY(DI_INPUT | DI_SHADER | DI_FF); } s->fvf = 0;
    for (u32 k = 0; k < o->tok_n; k++) { u32 v = o->tok[k]; if (v >> 29 == 4) { u32 a = v & 127, n = v >> 25 & 15; if (k + 4 * n >= o->tok_n) break; for (u32 j = 0; j < n && a + j < 96; j++) { memcpy(s->vsc[a + j], &o->tok[k + 1 + 4 * j], 16); if (d->rec) BIT(m->vsc, a + j); } vsc_touch(d, a, n); DIRTY(DI_VSC); k += 4 * n; } else if (v >> 29 == 5) k += v >> 24 & 31; }
    return 0;
}
D(d8_getvs) { if (!arg(c, 1)) return INVALIDCALL; *P(u32, 1) = d->st.vs8; return 0; }
D(d8_delvs) { Obj8 *o = h8_get(d, U32(1), 1); if (!o) return INVALIDCALL; if (d->st.vs8 == U32(1)) { set_ref(&d->st.vs, NULL); set_ref(&d->st.decl, NULL); d->st.vs8 = 0; d->dirty |= DI_ALL; } h8_drop(o); return 0; }
static u32 give_data(const void *p, u32 n, void *o, u32 *len) { if (!len) return INVALIDCALL; if (!o) { *len = n; return 0; } if (*len < n) { *len = n; return MOREDATA; } *len = n; memcpy(o, p, n); return 0; }
D(d8_vsdecl) { Obj8 *o = h8_get(d, U32(1), 1); return o ? give_data(o->tok, o->tok_n * 4, P(void, 2), P(u32, 3)) : INVALIDCALL; }
D(d8_vsfunc) { Obj8 *o = h8_get(d, U32(1), 1); if (!o || !o->sh) return INVALIDCALL; size_t k = 1; while (k + 2 < o->sh->n && (o->sh->code[k] & 0xffff) == 31) k += 3; u32 n = (u32)(o->sh->n - k + 1), *q = malloc(4 * (size_t)n); if (!q) return E_OUTOFMEMORY; q[0] = o->sh->code[0]; memcpy(q + 1, o->sh->code + k, 4 * (size_t)(n - 1)); u32 r = give_data(q, 4 * n, P(void, 2), P(u32, 3)); free(q); return r; }
D(d8_newps) { u32 *out = P(u32, 2); void *s; if (!out) return INVALIDCALL; *out = 0; u32 r = sh_new(d, P(u32, 1), false, &s); if (r) return r; if (((Sh *)s)->maj != 1) { ((Sh *)s)->maj = 1; } Obj8 o = { .kind = 2, .sh = s }; own(d, s); *out = h8_new(d, &o); if (!*out) { h8_drop(&o); return E_OUTOFMEMORY; } return 0; }
D(d8_setps) { u32 h = U32(1); Obj8 *o = h ? h8_get(d, h, 2) : NULL; if (h && !o) return INVALIDCALL; CUR; m->ps = true; s->ps8 = h; Sh *p = o ? o->sh : NULL; if (s->ps != p) { set_ref(&s->ps, p); DIRTY(DI_SHADER | DI_SYS | DI_PSC); } return 0; }
D(d8_getps) { if (!arg(c, 1)) return INVALIDCALL; *P(u32, 1) = d->st.ps8; return 0; }
D(d8_delps) { Obj8 *o = h8_get(d, U32(1), 2); if (!o) return INVALIDCALL; if (d->st.ps8 == U32(1)) { set_ref(&d->st.ps, NULL); d->st.ps8 = 0; d->dirty |= DI_ALL; } h8_drop(o); return 0; }
D(d8_psfunc) { Obj8 *o = h8_get(d, U32(1), 2); return o ? give_data(o->sh->code, (u32)o->sh->n * 4, P(void, 2), P(u32, 3)) : INVALIDCALL; }
static u32 sb8_put(Dev9 *d, Block *b, u32 *out) { Obj8 o = { .kind = 3, .sb = b }; own(d, b); *out = h8_new(d, &o); if (!*out) { h8_drop(&o); return E_OUTOFMEMORY; } return 0; }
D(d8_endsb) { if (!d->rec || !arg(c, 1)) return INVALIDCALL; Block *b = d->rec; d->rec = NULL; return sb8_put(d, b, P(u32, 1)); }
D(d8_newsb) { u32 t = U32(1); if (t < 1 || t > 3 || !arg(c, 2) || d->rec) return INVALIDCALL; Block *b = block_new(d); if (!b) return E_OUTOFMEMORY; mask_type(&b->m, t, &d->st); st_copy(&b->st, &d->st, &b->m); return sb8_put(d, b, P(u32, 2)); }
D(d8_applysb) { Obj8 *o = h8_get(d, U32(1), 3); if (!o || d->rec) return INVALIDCALL; Mask m = o->sb->m; if (!o->sb->st.decl) m.decl = false; st_copy(&d->st, &o->sb->st, &m); vsc_all(d); d->dirty = DI_ALL; return 0; }
D(d8_capsb) { Obj8 *o = h8_get(d, U32(1), 3); if (!o || d->rec) return INVALIDCALL; st_copy(&o->sb->st, &d->st, &o->sb->m); return 0; }
D(d8_delsb) { Obj8 *o = h8_get(d, U32(1), 3); if (!o) return INVALIDCALL; h8_drop(o); return 0; }
// ---- thiết bị ----
static void pp8_in(const u32 *a, PP *p) { memset(p, 0, sizeof *p); p->w = a[0]; p->h = a[1]; p->fmt = a[2]; p->count = a[3]; p->ms = a[4]; p->swap = a[5]; memcpy(&p->hwnd, a + 6, 8); p->windowed = a[8]; p->auto_ds = a[9]; p->ds_fmt = a[10]; p->flags = a[11]; p->hz = a[12]; p->interval = a[13]; if (p->windowed) p->interval = p->interval ? p->interval : 0x80000000u; if (p->swap == 4) p->swap = 3; }
static void pp8_out(u32 *a, const PP *p) { a[0] = p->w; a[1] = p->h; a[2] = p->fmt; a[3] = p->count; memcpy(a + 6, &p->hwnd, 8); }
static void caps8(Dev *v, u32 *o) { u32 q[76]; caps_fill(v, 0, q); q[3] = 0x20000000u | 0x80000u | 0x20000u; q[4] = 0; q[49] = 0xfffe0101u; q[50] = 96; q[51] = 0xffff0104u; memcpy(o, q, 53 * 4); }
D(d8_caps) { if (!arg(c, 1)) return INVALIDCALL; caps8(d->v, P(u32, 1)); return 0; }
D(d8_mode) { if (!arg(c, 1)) return INVALIDCALL; mode_now(P(u32, 1)); return 0; }
D(d8_reset) { u32 *a = P(u32, 1); if (!a) return INVALIDCALL; PP p; pp8_in(a, &p); u32 e = do_reset(d, &p); if (!e) pp8_out(a, &p); return e; }
D(d8_back) { return back(d->chain, U32(1), P(void *, 3)); }
D(d8_raster) { return raster(P(u32, 1)); }
R(d8_setgamma) { Dev9 *d = P(Dev9, 0); if (arg(c, 2)) { lock(d); gamma_set(d, P(u8, 2)); unlock(d); } return 0; }
R(d8_getgamma) { Dev9 *d = P(Dev9, 0); if (arg(c, 1)) memcpy(P(void, 1), d->gamma, 1536); return 0; }
D(d8_front) { return front(d->chain, P(Surf, 1)); }
R(ch8_back) { CH; e = back(ch, U32(1), P(void *, 3)); unlock(d); return e; }
R(ch8_present) { CH; e = chain_present(ch, P(Rect, 1), P(Rect, 2), arg(c, 3), 0); unlock(d); return e; }
static const ApiFn v8_chain[] = { r8_qi, r_add, r_rel, ch8_present, ch8_back };
D(d8_addchain) { u32 *a = P(u32, 1); void **o = P(void *, 2); if (!a || !o) return INVALIDCALL; *o = NULL; PP p; pp8_in(a, &p); if (!p.windowed || d->lost || pp_check(false, true, &p)) return INVALIDCALL; int k = 0; while (k < 8 && d->extra[k]) k++; if (k == 8) return INVALIDCALL; Chain *ch; u32 e = chain_new(d, &p, true, &ch); if (e) return e; ch->r.vt = com_vtable("IDirect3DSwapChain8", v8_chain, COUNT(v8_chain)); res_vol(&ch->r); d->extra[k] = ch; pp8_out(a, &p); *o = ch; return 0; }
D(d8_setpal) { u32 k = U32(1); return pal_set(d, k, P(u32, 2)); }
D(d8_info) { return arg(c, 2) ? 1 : INVALIDCALL; }
D(d8_procverts) { return procverts(d, U32(1), U32(2), U32(3), P(Buf, 4), NULL, U32(5)); }
R(d8_qi) { Dev9 *d = P(Dev9, 0); const Guid *g = P(Guid, 1); void **o = P(void *, 2); if (!o) return E_POINTER; *o = NULL; if (!guid_eq(g, &IID_UNK) && !IS8(Device)) return E_NOINTERFACE; atomic_fetch_add(&d->ref, 1); *o = d; return 0; }
static const ApiFn v8_dev[] = { d8_qi, d_add, d_rel, d_tcl, d_vidmem, d_ok, d_getd3d, d8_caps, d8_mode, d_params, d_cursorprop, d_cursorpos, d_showcursor, d8_addchain, d8_reset, d_present, d8_back, d8_raster, d8_setgamma, d8_getgamma,
    d_newtex, d_newvol, d_newcube, d8_newvb, d8_newib, d8_newrt, d8_newds, d8_newimg, d8_copyrects, d_updtex, d8_front, d8_setrt, d8_getrt, d_getds, d_begin, d_end, d_clear, d_setmat, d_getmat, d_mulmat, d_setvp, d_getvp, d_setmtl, d_getmtl, d_setlight, d_getlight, d_lighton, d_getlighton, d_setclip, d_getclip,
    d8_setrs, d8_getrs, d_beginsb, d8_endsb, d8_applysb, d8_capsb, d8_delsb, d8_newsb, d_setclipst, d_getclipst, d_gettex, d_settex, d8_gettss, d8_settss, d_validate, d8_info, d8_setpal, d_getpal, d_setcurpal, d_getcurpal, d_draw, d8_drawix, d_draw_up, d_draw_ixup, d8_procverts,
    d8_newvs, d8_setvs, d8_getvs, d8_delvs, c_vf_set, c_vf_get, d8_vsdecl, d8_vsfunc, d8_stream, d8_getstream, d8_setix, d8_getix, d8_newps, d8_setps, d8_getps, d8_delps, c_pf_set, c_pf_get, d8_psfunc, d_rectpatch, d_tripatch, d_delpatch };
_Static_assert(sizeof v8_dev / sizeof *v8_dev == 97, "bảng IDirect3DDevice8 lệch");
// ---- IDirect3D8 ----
R(o8_qi) { D3D *o = P(D3D, 0); const Guid *g = P(Guid, 1); void **p = P(void *, 2); if (!p) return E_POINTER; *p = NULL; if (!guid_eq(g, &IID_UNK) && !IS8(D3D)) return E_NOINTERFACE; atomic_fetch_add(&o->ref, 1); *p = o; return 0; }
R(o8_ident) { u8 *o = P(u8, 3); Dev *v = dev_get(); if (!o || U32(1)) return INVALIDCALL; memset(o, 0, 1068); const VigilGpuProfile *g = vigil_gpu_profile(); snprintf((char *)o, 512, "vigil8.dll"); snprintf((char *)o + 512, 512, "%s", g->name); u32 q[6] = { VIGIL_DISPLAY_VERSION_LOW, VIGIL_DISPLAY_VERSION_HIGH, g->vendor, g->device, 0, 0 }; memcpy(o + 1024, q, 24); if (v) memcpy(o + 1048, v->props.pipelineCacheUUID, 16); o[1064] = 1; return 0; }
R(o8_nmode) { return U32(1) ? 0 : (u64)mode_list(~0u, NULL) * 2; } // mỗi cỡ hai lần: 32 bit và 16 bit
R(o8_enum) { u32 k = U32(2), *o = P(u32, 3); if (!o || U32(1) || (int)(k / 2) >= mode_list(~0u, NULL)) return INVALIDCALL; mode_list(k / 2, o); o[3] = k & 1 ? 23 : 22; return 0; }
R(o8_caps) { Dev *v = dev_get(); if (!arg(c, 3) || U32(1)) return INVALIDCALL; if (!v) return NOTAVAILABLE; caps8(v, P(u32, 3)); return 0; }
R(o8_ms) { return ms_check(U32(3), U32(5)); }
R(o8_newdev) { u32 *a = P(u32, 5); if (U32(1) || !a) return INVALIDCALL; PP p; pp8_in(a, &p); u32 e = dev_new(P(D3D, 0), arg(c, 3), U32(4), &p, P(void *, 6)); if (!e) pp8_out(a, &p); return e; }
static const ApiFn v8_d3d[] = { o8_qi, o_add, o_rel, o_ok, o_one, o8_ident, o8_nmode, o8_enum, o_mode, o_type, o_format, o8_ms, o_dsmatch, o8_caps, o_mon, o8_newdev };
R(f_Direct3DCreate8) { u32 v = U32(0); if (v != 220 && v != 120 && v != 221) return 0; D3D *o = d3d_new(false); if (!o) return 0; o->d8 = true; o->vt = com_vtable("IDirect3D8", v8_d3d, COUNT(v8_d3d)); return (u64)o; }
R(f_ValidateShader8) { (void)c; return 0; }
const Api api_d3d8[] = { { "d3d8", "Direct3DCreate8", f_Direct3DCreate8, NULL }, { "d3d8", "ValidatePixelShader", f_ValidateShader8, NULL }, { "d3d8", "ValidateVertexShader", f_ValidateShader8, NULL }, { "d3d8", "DebugSetMute", f_ValidateShader8, NULL }, { 0 } };
#endif
