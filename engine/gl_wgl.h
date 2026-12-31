// Ghép trong nt_gl.c: WGL, định dạng điểm ảnh của GDI, wglUseFontBitmaps, wglUseFontOutlines.
u32 gdi_window_from_dc(u64 dc, u32 desktop); bool gdi_dc_pixels(u64 dc, int *w, int *h, const u32 *px); // nt_gdi.c. px: BGRX xếp sát, hàng đầu ở trên cùng; NULL: chỉ hỏi cỡ. false: không phải DC bộ nhớ
enum { E_HANDLE = 6, E_PARAM = 87, E_PROC = 127, E_BUSY = 170, E_PIXFMT = 2000, DC_SCREEN = 1, DC_MEM = 2 };
typedef struct { u64 key; int fmt, interval; } WinFmt; static WinFmt wf[128]; static pthread_mutex_t wf_mu = PTHREAD_MUTEX_INITIALIZER; // key: HWND, hay DC bộ nhớ cộng cờ ở bit cao
static u64 dc_key(u64 dc) { u32 w = gdi_window_from_dc(dc, DC_SCREEN); if (w == DC_SCREEN) return 1ull << 62 | dc; if (w) return w; int a, b; return dc && gdi_dc_pixels(dc, &a, &b, NULL) ? 1ull << 63 | dc : 0; } // 0: DC sai
static bool key_alive(u64 k) { int a, b; return k >> 63 ? gdi_dc_pixels(k & ~(1ull << 63), &a, &b, NULL) : k >> 62 ? true : gui_client_size(k, &a, &b); }
static WinFmt *wf_get(u64 k) { static WinFmt none; WinFmt *f = NULL; pthread_mutex_lock(&wf_mu); for (int i = 0; i < 128 && !f; i++) if (wf[i].key == k) f = &wf[i]; for (int i = 0; i < 128 && !f; i++) if (!wf[i].key || !key_alive(wf[i].key)) { wf[i] = (WinFmt){ k, 0, 1 }; f = &wf[i]; } pthread_mutex_unlock(&wf_mu); return f ? f : &none; }
#pragma pack(push, 1)
typedef struct { u16 size, ver; u32 flags; u8 type, color, rb, rs, gb, gs, bb, bs, ab, as, acc, ar, ag, abl, aa, depth, sten, aux, layer, res; u32 lm, vm, dm; } PFD;
#pragma pack(pop)
enum { PFD_DBL = 1, PFD_WIN = 4, PFD_BMP = 8, PFD_GDI = 16, PFD_GL = 32, PFD_GEN = 64, PFD_NODEPTH = 0x20000000, PFD_ANYDBL = 0x40000000 };
static const struct { u32 flags; u8 acc, ms; } pf[] = { { PFD_WIN | PFD_GL | PFD_DBL, 0, 0 }, { PFD_WIN | PFD_GL | PFD_DBL, 0, 4 }, { PFD_WIN | PFD_GL, 0, 0 }, { PFD_WIN | PFD_GL | PFD_DBL, 64, 0 }, { PFD_WIN | PFD_GL, 64, 0 }, { PFD_WIN | PFD_BMP | PFD_GDI | PFD_GL | PFD_GEN, 64, 0 } }; // số 1 và 2 giữ nguyên nghĩa cũ: không MSAA, MSAA 4 mẫu
enum { PF_N = sizeof pf / sizeof *pf };
static u64 wgl_fail(Cpu *c, u32 e) { set_err(c, e); return 0; }
static u64 wgl_describe(Cpu *c) {
    int i = I32(1); PFD *p = P(PFD, 3); if (!dc_key(arg(c, 0))) return wgl_fail(c, E_HANDLE); if (!p) return PF_N; if (i < 1 || i > PF_N || U32(2) < sizeof *p) return wgl_fail(c, E_PARAM);
    u8 a = pf[i - 1].acc; *p = (PFD){ .size = 40, .ver = 1, .flags = pf[i - 1].flags, .color = 32, .rb = 8, .rs = 16, .gb = 8, .gs = 8, .bb = 8, .ab = 8, .as = 24, .acc = a, .ar = a / 4, .ag = a / 4, .abl = a / 4, .aa = a / 4, .depth = 24, .sten = 8 }; return PF_N;
}
static u64 wgl_choose(Cpu *c) { // gần yêu cầu nhất: cờ bắt buộc trước, rồi tới số bit thiếu
    const PFD *p = P(PFD, 1); u64 k = dc_key(arg(c, 0)); if (!k) return wgl_fail(c, E_HANDLE); if (!p) return wgl_fail(c, E_PARAM); int best = 1, low = 1 << 30; u32 need = p->flags & (PFD_WIN | PFD_BMP | PFD_GDI | PFD_GL);
    for (int i = 0; i < PF_N; i++) { u32 f = pf[i].flags; if (pf[i].ms) continue; int s = 0; if (k >> 63 && !(f & PFD_BMP)) s += 100000; s += 20000 * __builtin_popcount(need & ~f); if (!(p->flags & PFD_ANYDBL) && ((p->flags ^ f) & PFD_DBL)) s += 10000; if (p->acc > pf[i].acc) s += 1000; else if (pf[i].acc && !p->acc) s += 10; if (f & PFD_GEN && !(p->flags & PFD_GEN)) s += 100; if (s < low) { low = s; best = i + 1; } } return (u64)best;
}
static u64 wgl_setfmt(Cpu *c) { int i = I32(1); u64 k = dc_key(arg(c, 0)); if (!k) return wgl_fail(c, E_HANDLE); if (i < 1 || i > PF_N) return wgl_fail(c, E_PARAM); if (k >> 63 && !(pf[i - 1].flags & PFD_BMP)) return wgl_fail(c, E_PIXFMT); WinFmt *w = wf_get(k); if (w->fmt && w->fmt != i) return wgl_fail(c, E_PIXFMT); w->fmt = i; return 1; } // mỗi cửa sổ chỉ đặt được một lần
static u64 wgl_getfmt(Cpu *c) { u64 k = dc_key(arg(c, 0)); int f = k ? wf_get(k)->fmt : 0; return f ? (u64)f : wgl_fail(c, E_PIXFMT); }
static GL *ctx_new(GL *share, int major, int minor, int profile, int samples) {
    Dev *d = dev_get(); if (!d) return NULL; GL *g = calloc(1, sizeof *g); if (!g) return NULL; g->d = d;
    leg_init(g); memset(g->stipple,255,128);
    for (int i=0;i<2;i++) for (int j=0;j<2;j++) g->grid[i][j][1]=1;
    if (!(g->g = gfx_new(d))) { free(g); return NULL; } if (share) { g->sh = share->sh; g->sh->refs++; many = true; } else if (!(g->sh = calloc(1, sizeof *g->sh))) { gfx_free(g->g); free(g); return NULL; } else g->sh->refs = 1;
    g->major = major; g->minor = minor; g->profile = profile; g->samples = samples; g->interval = 1; g->vao = &g->vao0; g->fb0.draw[0] = g->fb0.read = 0x405; g->fb0.ndraw = 1; g->en = E_DITHER | E_MSAA; memset(g->mask, 1, sizeof g->mask); g->zmask = true; g->zfunc = 0x201; g->cull = 0x405; g->front = 0x901; g->pmode = 0x1B02; g->cz = 1; g->zr[1] = 1; g->lw = g->psz = 1; g->lop = 0x1503; bl_set(g, 0, 8, 1, 0, 1, 0); be_set(g, 0, 8, 0x8006, 0x8006); for (int k = 0; k < 2; k++) { g->st[k].func = 0x207; g->st[k].rm = g->st[k].wm = ~0u; g->st[k].sf = g->st[k].zf = g->st[k].zp = 0x1E00; } g->pack[0] = g->unpack[0] = 4;
    for (int k = 0; k < NATT; k++) g->cur[k][3] = 1; for (int j = 0; j < 4; j++) g->cur[A_COLOR][j] = 1; g->cur[A_NORMAL][2] = 1; g->mm = 0x1700; m_id(g->mv.m[0]); m_id(g->pj.m[0]); for (int k = 0; k < 8; k++) { m_id(g->tx[k].m[0]); Light *l = &g->li[k]; l->amb[3] = l->dif[3] = l->spec[3] = 1; if (!k) for (int j = 0; j < 3; j++) l->dif[j] = l->spec[j] = 1; l->pos[2] = 1; l->dir[2] = -1; l->cut = 180; l->att[0] = 1; Env *e = &g->env[k]; e->mode = e->crgb = e->ca = 0x2100; e->csrc[0] = e->asrc[0] = 0x1702; e->csrc[1] = e->asrc[1] = 0x8578; e->csrc[2] = e->asrc[2] = 0x8576; e->cop[0] = e->cop[1] = 0x300; e->cop[2] = e->aop[0] = e->aop[1] = e->aop[2] = 0x302; e->rgbs = e->as = 1; for (int j = 0; j < 4; j++) e->gmode[j] = 0x2400; e->obj[0][0] = e->obj[1][1] = e->eye[0][0] = e->eye[1][1] = 1; }
    for (int k = 0; k < 2; k++) g->mat[k] = (Mat){ { 0.2f, 0.2f, 0.2f, 1 }, { 0.8f, 0.8f, 0.8f, 1 }, { 0, 0, 0, 1 }, { 0, 0, 0, 1 }, 0 }; g->lamb[0] = g->lamb[1] = g->lamb[2] = 0.2f; g->lamb[3] = 1; g->cmat_f = 0x408; g->cmat_m = 0x1602; g->shade = 0x1D01; g->fogm = 0x800; g->fogd = g->foge = 1; g->afunc = 0x207; g->lsep = 0x81F9; g->ffver = g->stipv = 1; g->imask = ~0u; g->cidx = 1; g->w = g->h = 1; return g;
}
// ======== ngữ cảnh ========
static GL *live_list; static pthread_mutex_t live_mu = PTHREAD_MUTEX_INITIALIZER; static pthread_key_t own_key; static pthread_once_t own_once = PTHREAD_ONCE_INIT; static __thread u64 cur_dc;
static bool ctx_ok(const GL *g) { bool ok = false; pthread_mutex_lock(&live_mu); for (GL *p = live_list; p && !ok; p = p->next_live) ok = p == g; pthread_mutex_unlock(&live_mu); return ok; }
static GL *ctx_add(GL *g) { if (g) { live++; pthread_mutex_lock(&live_mu); g->next_live = live_list; live_list = g; pthread_mutex_unlock(&live_mu); } return g; }
static void own_gone(void *g) { if (ctx_ok(g)) atomic_store(&((GL *)g)->busy, false); } // luồng tắt mà chưa trả ngữ cảnh
static void own_make(void) { pthread_key_create(&own_key, own_gone); }
static bool win_double(GL *g) { return !g->fmt || pf[g->fmt - 1].flags & PFD_DBL; }
static u64 wgl_create(Cpu *c) { u64 k = dc_key(arg(c, 0)); if (!k) return wgl_fail(c, E_HANDLE); int f = wf_get(k)->fmt; if (!f) return wgl_fail(c, E_PIXFMT); GL *g = ctx_add(ctx_new(NULL, 3, 3, 2, pf[f - 1].ms ? pf[f - 1].ms : 1)); if (!g) return wgl_fail(c, E_PIXFMT); g->fmt = f; return (u64)g; }
static u64 wgl_create_layer(Cpu *c) { return I32(1) ? wgl_fail(c, E_PARAM) : wgl_create(c); } // không có lớp phủ
static u64 wgl_create_attr(Cpu *c) {
    const i32 *a = P(i32, 2); int ma = 1, mi = 0, pr = 0; for (; a && a[0]; a += 2) { if (a[0] == 0x2091) ma = a[1]; else if (a[0] == 0x2092) mi = a[1]; else if (a[0] == 0x9126) pr = a[1]; } if (ma > 3 || (ma == 3 && mi > 3)) return wgl_fail(c, 0xC0072095u); int core = ma * 10 + mi >= 32 ? pr == 2 ? 2 : 1 : 2; GL *share = P(GL, 1); if (share && !ctx_ok(share)) return wgl_fail(c, E_HANDLE);
    u64 k = dc_key(arg(c, 0)); if (!k) return wgl_fail(c, E_HANDLE); int f = wf_get(k)->fmt; if (!f) return wgl_fail(c, E_PIXFMT); GL *g = ctx_add(ctx_new(share, ma, mi, core, pf[f - 1].ms ? pf[f - 1].ms : 1)); if (!g) return wgl_fail(c, E_PIXFMT); g->fmt = f; return (u64)g;
}
static void ctx_release(void) { GL *g = cur; if (!g) return; show_front(g); gfx_flush(g->g); cur = NULL; cur_dc = 0; pthread_setspecific(own_key, NULL); atomic_store(&g->busy, false); }
static u64 wgl_make(Cpu *c) {
    GL *g = P(GL, 1); u64 dc = arg(c, 0), k = dc_key(dc); pthread_once(&own_once, own_make); if (!g) { if (!cur && !k) return wgl_fail(c, E_HANDLE); ctx_release(); return 1; }
    if (!ctx_ok(g) || !k) return wgl_fail(c, E_HANDLE); int f = wf_get(k)->fmt; if (!f) return wgl_fail(c, E_PIXFMT); if (cur != g) { if (atomic_exchange(&g->busy, true)) return wgl_fail(c, E_BUSY); ctx_release(); }
    u64 w = k >> 62 ? 0 : k; if (w != g->hwnd) { if (g->swap) { gfx_finish(g->g); swap_free(g->swap); g->swap = NULL; } g->hwnd = w; } g->mdc = k >> 63 ? dc : 0; g->fmt = f; cur = g; cur_dc = dc; pthread_setspecific(own_key, g); return fb_size(g);
}
static u64 wgl_delete(Cpu *c) { // GL và các đối tượng chung để lại cho tiến trình dọn: chương trình có thể còn dùng con trỏ cũ
    GL *g = P(GL, 0); if (!ctx_ok(g)) return wgl_fail(c, E_HANDLE); if (cur == g) ctx_release(); if (atomic_exchange(&g->busy, true)) return wgl_fail(c, E_BUSY);
    pthread_mutex_lock(&live_mu); for (GL **p = &live_list; *p; p = &(*p)->next_live) if (*p == g) { *p = g->next_live; break; } pthread_mutex_unlock(&live_mu); live--;
    gfx_finish(g->g); if (g->swap) swap_free(g->swap); for (int k = 0; k < g->nsc; k++) gsamp_free(g->sc_[k].s); if (g->vcol) { gview_free(g->vcol); gview_free(g->vdep); gview_free(g->vback); gtex_free(g->col); gtex_free(g->dep); gtex_free(g->back); } if (g->pix) tex_free(g->pix); if (g->stm) gbuf_free(g->stm); gfx_free(g->g); g->sh->refs--; free(g->im); free(g->acc); free(g->sbuf); for (int i = 0; i < 18; i++) free(g->maps[i].points); for (int i = 0; i < 10; i++) free(g->pmap[i].v); g->im = NULL; g->sbuf = NULL; return 1;
}
static u64 wgl_cur(Cpu *c) { (void)c; return (u64)cur; } static u64 wgl_curdc(Cpu *c) { (void)c; return cur_dc; }
static bool share_used(const Share *s) { return s->refs > 1 || s->tex.next > 1 || s->buf.next > 1 || s->smp.next > 1 || s->prog.next > 1 || s->rbo.next > 1 || s->list.next > 1; }
static u64 wgl_share(Cpu *c) { GL *a = P(GL, 0), *b = P(GL, 1); if (!ctx_ok(a) || !ctx_ok(b)) return wgl_fail(c, E_HANDLE); if (a == b || share_used(b->sh)) return wgl_fail(c, E_PARAM); b->sh->refs--; b->sh = a->sh; a->sh->refs++; many = true; return 1; } // bên nhận phải chưa có đối tượng nào
static u64 wgl_copy(Cpu *c) { // như glPushAttrib ở bên này rồi glPopAttrib ở bên kia
    GL *a = P(GL, 0), *b = P(GL, 1); if (!ctx_ok(a) || !ctx_ok(b) || a == b || b == cur) return wgl_fail(c, E_HANDLE); if (atomic_exchange(&b->busy, true)) return wgl_fail(c, E_BUSY); if (b->npush < 16) { Cpu t = *c; t.r[RCX] = U32(2); int n = a->npush; if (n == 16) n = a->npush = 15; b_glPushAttrib(&t, a); if (a->npush > n) { a->npush = n; Push *p = a->push[n].p; if (a->sh != b->sh) memcpy(p->unit, b->unit, sizeof p->unit); b->push[b->npush++].p = p; b_glPopAttrib(&t, b); } } atomic_store(&b->busy, false); return 1;
}

// ======== đưa ảnh ra cửa sổ ========
static bool show(GL *g, u64 w, int interval) {
    if (!g->swap && !(g->swap = swap_new(g->d, w))) return false; if (!fb_size(g)) return false; GTex *src = g->col, *tmp = NULL; const GTexDesc *q = gtex_desc(src); if (q->samples > 1) { GTexDesc r = *q; r.samples = 1; tmp = gtex_new(g->d, &r, NULL); if (!tmp) return false; gfx_resolve(g->g, tmp, 0, 0, src, 0, 0, q->fmt); src = tmp; }
    if (!g->flip) g->flip = prog_from(g, "#version 330\nvoid main(){vec2 p=vec2((gl_VertexID<<1)&2,gl_VertexID&2);gl_Position=vec4(p*2.0-1.0,0.0,1.0);}", "#version 330\nuniform sampler2D t0;out vec4 o;void main(){ivec2 z=textureSize(t0,0);ivec2 p=ivec2(gl_FragCoord.xy);o=vec4(texelFetch(t0,ivec2(p.x,z.y-1-p.y),0).rgb,1.0);}"); // lật trục y đúng một lần, ở đây
    if (g->flip) { GView *sv = plain_view(g, src, 0, 0, G_SRV), *rt = g->vback; gfx_targets(g->g, &rt, 1, NULL); VkViewport v = { 0, 0, (float)g->w, (float)g->h, 0, 1 }; gfx_viewports(g->g, &v, 1); GBlend b; memset(&b, 0, sizeof b); b.sample_mask = ~0u; b.rt[0].mask = 15; gfx_blend(g->g, &b); GDepth z; memset(&z, 0, sizeof z); gfx_depth(g->g, &z); GRaster r; memset(&r, 0, sizeof r); r.depth_clip = 1; gfx_raster(g->g, &r); gfx_input(g->g, NULL, 0); gfx_shader(g->g, SH_VS, g->flip->vs); gfx_shader(g->g, SH_GS, NULL); gfx_shader(g->g, SH_PS, fs_get(g, g->flip, 0, false)); gfx_topology(g->g, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, 0, false); if (sv) gfx_srv(g->g, SH_PS, 0, sv); gfx_draw(g->g, 3, 1, 0, 0); gfx_srv(g->g, SH_PS, 0, NULL); if (sv) gview_free(sv); }
    if (tmp) gtex_free(tmp);
    // gfx_present -> swap_present_image owns the frame boundary for GL
    // and D3D alike. A second tick here doubles FPS and halves ADPF periods.
    u32 r = gfx_present(g->g, g->swap, g->back, interval);
    g->frames++;
    if (!r) METRIC_API(2);
    return !(r >> 31);
}
static void show_dib(GL *g) { // vẽ vào bitmap của DC bộ nhớ
    int w, h; if (!gdi_dc_pixels(g->mdc, &w, &h, NULL) || (u32)w != g->w || (u32)h != g->h) return; size_t row = (size_t)w * 4; u8 *p = malloc(row * (size_t)h * 2), *q = p + row * (size_t)h; if (!p) return;
    if (grab(g, g->col, gl_fmt(g->d, 0x8058, 0, 0), 0, 0, 0, 0, (u32)w, (u32)h, 0x80E1, 0x1401, p, row)) { for (int y = 0; y < h; y++) memcpy(q + (size_t)y * row, p + (size_t)(h - 1 - y) * row, row); gdi_dc_pixels(g->mdc, &w, &h, (const u32 *)(const void *)q); } free(p);
}
static void show_front(GL *g) { // định dạng một bộ đệm, hay glDrawBuffer(GL_FRONT): glFlush, glFinish là lúc hình hiện ra
    if (g->mdc) { show_dib(g); return; } if (!g->hwnd || (win_double(g) && !g->fronted)) return; g->fronted = to_front(g); show(g, g->hwnd, 0);
}
static u64 wgl_swap(Cpu *c) { u64 k = dc_key(arg(c, 0)); GL *g = cur; if (!k) return wgl_fail(c, E_HANDLE); if (!g || k >> 62 || g->hwnd != k) return 1; g->fronted = false; return show(g, k, wf_get(k)->interval); }
static u64 wgl_swap_layer(Cpu *c) { return U32(1) & 1 ? wgl_swap(c) : 0; }
static u64 wgl_swap_many(Cpu *c) { u32 n = U32(0), r = 0; const struct { u64 dc; u32 flags; } *v = P(void, 1); if (n > 16 || (n && !v)) return wgl_fail(c, E_PARAM); for (u32 i = 0; i < n; i++) { Cpu t = *c; t.r[RCX] = v[i].dc; t.r[RDX] = v[i].flags; if (wgl_swap_layer(&t)) r |= 1u << i; } return r; }
static u64 wgl_interval(Cpu *c) { if (I32(0) < -1) return 0; GL *g = cur; if (g && g->hwnd) wf_get(g->hwnd)->interval = abs(I32(0)); return 1; } static u64 wgl_getint(Cpu *c) { (void)c; GL *g = cur; return g && g->hwnd ? (u64)wf_get(g->hwnd)->interval : 1; }
static u64 wgl_exts(Cpu *c) { (void)c; return (u64)"WGL_ARB_extensions_string WGL_EXT_extensions_string WGL_ARB_create_context WGL_ARB_create_context_profile WGL_ARB_pixel_format WGL_EXT_swap_control WGL_ARB_multisample WGL_ARB_framebuffer_sRGB "; }
static i32 pf_attr(int f, i32 a) { switch (a) { case 0x2000: return PF_N; case 0x2001: case 0x2010: return 1; case 0x2011: return f < 1 || pf[f - 1].flags & PFD_DBL; case 0x2002: return f > 0 && pf[f - 1].flags & PFD_BMP; case 0x200F: return f > 0 && pf[f - 1].flags & PFD_GDI; case 0x201D: return f > 0 ? pf[f - 1].acc : 0; case 0x2003: return f > 0 && pf[f - 1].flags & PFD_GEN ? 0x2025 : 0x2027; case 0x2007: return 0x2028; case 0x2013: return 0x202B; case 0x2014: return 32; case 0x2015: case 0x2017: case 0x2019: case 0x201B: return 8; case 0x2016: return 16; case 0x2018: return 8; case 0x201C: return 24; case 0x2022: return 24; case 0x2023: return 8; case 0x2041: return f > 0 && pf[f - 1].ms != 0; case 0x2042: return f > 0 ? pf[f - 1].ms : 0; case 0x20A9: return 0; default: return 0; } }
static u64 wgl_choose_arb(Cpu *c) { // mọi định dạng đạt yêu cầu; ít mẫu MSAA nhất đứng trước
    const i32 *a = P(i32, 1); u32 m = U32(3), n = 0; i32 *o = (i32 *)arg(c, 4); u32 *cnt = (u32 *)arg(c, 5); static const u8 order[] = { 1, 4, 2, 3, 5, 6 }; _Static_assert(sizeof order == PF_N, "thứ tự"); if (!dc_key(arg(c, 0))) return wgl_fail(c, E_HANDLE);
    for (int i = 0; i < PF_N; i++) { int f = order[i]; bool ok = true, dbl = false, acc = false; for (const i32 *q = a; q && q[0] && ok; q += 2) { i32 v = pf_attr(f, q[0]); dbl |= q[0] == 0x2011; acc |= q[0] == 0x2003; switch (q[0]) { case 0x2001: case 0x2002: case 0x200F: case 0x2010: case 0x2011: case 0x2012: case 0x2013: case 0x2003: ok = v == q[1] || q[1] == -1 || (q[0] == 0x2013 && q[1] != 0x21A0 && q[1] != 0x20A8 && q[1] != 0x202C); break; case 0x2007: case 0x2000: case 0x20A9: break; default: ok = q[1] == -1 || v >= q[1] || (q[0] == 0x2042 && q[1] > 4 && v == 4); } } if (!ok || (!dbl && !(pf[f - 1].flags & PFD_DBL)) || (!acc && pf[f - 1].flags & PFD_GEN)) continue; if (n < m && o) o[n] = f; n++; }
    if (cnt) *cnt = n; return 1;
}
static u64 wgl_attriv(Cpu *c) { int f = I32(1); u32 n = U32(3); const i32 *a = (const i32 *)arg(c, 4); i32 *o = (i32 *)arg(c, 5); if (f < 0 || f > PF_N) return 0; for (u32 k = 0; k < n; k++) o[k] = pf_attr(f, a[k]); return 1; } static u64 wgl_attrfv(Cpu *c) { int f = I32(1); u32 n = U32(3); const i32 *a = (const i32 *)arg(c, 4); float *o = (float *)arg(c, 5); for (u32 k = 0; k < n; k++) o[k] = (float)pf_attr(f, a[k]); return 1; }
static u64 wgl_proc(Cpu *c) { // như Windows: chỉ trả hàm mở rộng; hàm 1.1 phải lấy bằng GetProcAddress
    const char *n = P(char, 0); if (!cur) return wgl_fail(c, E_HANDLE); if (!n || (u64)n < 65536) return wgl_fail(c, E_PROC); u64 a = api_address("vigl", n); size_t z = strlen(n);
    if (!a && z > 3 && z < 80 && (!strcmp(n + z - 3, "ARB") || !strcmp(n + z - 3, "EXT"))) { char b[80]; memcpy(b, n, z - 3); b[z - 3] = 0; a = api_address("vigl", b); if (!a && !strncmp(b, "gl", 2)) a = api_address("opengl32", b); } // glBindTextureEXT...: tên mở rộng của hàm đã vào 1.1
    if (!a) { log_api("wglGetProcAddress(%s): chưa có", n); set_err(c, E_PROC); } return a;
}

// ======== chữ thành display list ========
static u64 gdi_call(Cpu *c, const char *f, int n, const u64 *a) { u64 at = api_address("gdi32", f); return at ? guest_call(c, at, n, a) : 0; }
typedef struct { u32 w, h; i32 x, y; i16 dx, dy; } GlyphBox;
static u32 glyph(Cpu *c, bool wide, u64 dc, u32 ch, u32 fmt, GlyphBox *b, u8 **out) { // *out: malloc
    static const i32 one[4] = { 65536, 0, 0, 65536 }; const char *f = wide ? "GetGlyphOutlineW" : "GetGlyphOutlineA"; memset(b, 0, sizeof *b); *out = NULL; u32 n = (u32)gdi_call(c, f, 7, (u64[]){ dc, ch, fmt, (u64)b, 0, 0, (u64)one }); if (!n || n == ~0u) return n;
    if (!(*out = calloc(1, n + 16))) return ~0u; u32 r = (u32)gdi_call(c, f, 7, (u64[]){ dc, ch, fmt, (u64)b, n, (u64)*out, (u64)one }); return r == ~0u ? r : n;
}
static List *font_list(GL *g, u32 name) { List *o = nm_get(&g->sh->list, name), *l = calloc(1, sizeof *l); if (!l || !nm_set(&g->sh->list, name, l)) { free(l); return NULL; } if (o) list_free(o); g->lhead = g->ltail = NULL; return l; }
static void n_f(Node *n, int k, float v) { if (!n) return; float t[2] = { v, 0 }; if (k < 4) memcpy(&n->x[k], t, 8); memcpy(&n->a[k], t, 8); }
static u64 font_bitmaps(Cpu *c, bool wide) {
    u64 dc = arg(c, 0); u32 first = U32(1), n = U32(2), base = U32(3); GL *g = cur; if (!dc_key(dc)) return wgl_fail(c, E_HANDLE); if (!g || g->list || g->in) return wgl_fail(c, g ? E_PARAM : E_HANDLE);
    for (u32 i = 0; i < n; i++) {
        GlyphBox b; u8 *px; u32 z = glyph(c, wide, dc, first + i, 1, &b, &px); if (z == ~0u) { free(px); return 0; } List *l = font_list(g, base + i); if (!l) { free(px); return wgl_fail(c, 8); } u32 w = z ? b.w : 0, h = z ? b.h : 0, r4 = (w + 31) / 32 * 4, r1 = (w + 7) / 8;
        Node *q = node(g, r_glBitmap, (size_t)r1 * h); if (q) { q->a[0] = w; q->a[1] = h; n_f(q, 2, (float)-b.x); n_f(q, 3, (float)((i32)h - b.y)); n_f(q, 4, b.dx); n_f(q, 5, (float)-b.dy); if (w && h) { q->parg = 6; for (u32 y = 0; y < h; y++) memcpy(q->blob + y * r1, px + (h - 1 - y) * r4, r1); } } l->head = g->lhead; g->lhead = g->ltail = NULL; free(px);
    }
    return 1;
}
typedef struct { float x, y; } V2; typedef struct { V2 *p; int n, cap, *end, nc; } Path; // end: số đỉnh tới hết mỗi đường khép kín
static void path_add(Path *p, float x, float y) { if (p->n && p->p[p->n - 1].x == x && p->p[p->n - 1].y == y && (!p->nc || p->end[p->nc - 1] != p->n)) return; if (p->n == p->cap) { int k = p->cap ? p->cap * 2 : 256; V2 *q = realloc(p->p, (size_t)k * sizeof *q); if (!q) return; p->p = q; p->cap = k; } p->p[p->n++] = (V2){ x, y }; }
static void path_read(Path *o, const u8 *s, u32 n, float dev) { // chuỗi TTPOLYGONHEADER, đơn vị em
#define FX(at) ((float)((double)*(const i32 *)(const void *)(at) / 65536.0 / 1024.0))
    for (u32 at = 0; at + 16 <= n;) {
        u32 len = *(const u32 *)(const void *)(s + at), e = at + len, k = at + 16; if (len < 16 || e > n) return; int from = o->n; float x = FX(s + at + 8), y = FX(s + at + 12); path_add(o, x, y);
        while (k + 4 <= e) { u16 t = *(const u16 *)(const void *)(s + k), m = *(const u16 *)(const void *)(s + k + 2); const u8 *p = s + k + 4; if (k + 4 + m * 8u > e) break; k += 4 + m * 8u; if (t == 1) for (u32 i = 0; i < m; i++) path_add(o, x = FX(p + i * 8), y = FX(p + i * 8 + 4));
            else if (t == 2) for (u32 i = 0; i + 1 < m; i++) { float bx = FX(p + i * 8), by = FX(p + i * 8 + 4), cx = FX(p + i * 8 + 8), cy = FX(p + i * 8 + 12); if (i + 2 < m) { cx = (bx + cx) / 2; cy = (by + cy) / 2; } float d = hypotf(x - 2 * bx + cx, y - 2 * by + cy) / 4; int q = MIN(MAX((int)ceilf(sqrtf(d / dev)), 1), 32); for (int j = 1; j <= q; j++) { float v = (float)j / (float)q, u = 1 - v; path_add(o, u * u * x + 2 * u * v * bx + v * v * cx, u * u * y + 2 * u * v * by + v * v * cy); } x = cx; y = cy; } }
        while (o->n > from + 1 && o->p[o->n - 1].x == o->p[from].x && o->p[o->n - 1].y == o->p[from].y) o->n--; if (o->n - from < 3) o->n = from; else { int *q = realloc(o->end, (size_t)(o->nc + 1) * sizeof *q); if (!q) return; o->end = q; q[o->nc++] = o->n; } at = e;
    }
}
static void n_begin(GL *g, u32 m) { Node *n = node(g, glBegin, 0); if (n) n->a[0] = m; }
static void n_attr(GL *g, int k, float x, float y, float z) { Node *n = node(g, p_attr, 0); if (n) { n_f(n, 0, x); n_f(n, 1, y); n_f(n, 2, z); n_f(n, 3, 1); n->a[4] = (u64)k; } }
typedef struct { float x0, x1; int w; } Cross; static int cross_cmp(const void *a, const void *b) { float d = ((const Cross *)a)->x0 + ((const Cross *)a)->x1 - ((const Cross *)b)->x0 - ((const Cross *)b)->x1; return d < 0 ? -1 : d > 0; }
static int f_cmp(const void *a, const void *b) { float d = *(const float *)a - *(const float *)b; return d < 0 ? -1 : d > 0; }
static void path_fill(GL *g, const Path *p, float z, bool back) { // chia thành hình thang giữa các mức y có đỉnh, tô theo quy tắc khác không
    float *ys = malloc((size_t)p->n * 4 + 4); Cross *x = malloc((size_t)p->n * sizeof *x + 16); if (!ys || !x) { free(ys); free(x); return; } for (int i = 0; i < p->n; i++) ys[i] = p->p[i].y; qsort(ys, (size_t)p->n, 4, f_cmp); n_begin(g, 7); n_attr(g, A_NORMAL, 0, 0, back ? -1 : 1);
    for (int i = 0; i + 1 < p->n; i++) {
        float y0 = ys[i], y1 = ys[i + 1]; if (y1 <= y0) continue; int m = 0; for (int k = 0, a = 0; k < p->nc; a = p->end[k++]) for (int j = a; j < p->end[k]; j++) { V2 s = p->p[j], e = p->p[j + 1 < p->end[k] ? j + 1 : a]; int w = 1; if (s.y > e.y) { V2 t = s; s = e; e = t; w = -1; } if (s.y > y0 || e.y < y1 || s.y == e.y) continue; float q = (e.x - s.x) / (e.y - s.y); x[m++] = (Cross){ s.x + (y0 - s.y) * q, s.x + (y1 - s.y) * q, w }; }
        qsort(x, (size_t)m, sizeof *x, cross_cmp); for (int k = 0, w = 0, a = 0; k < m; k++) { if (!w) a = k; w += x[k].w; if (w) continue; float v[4][2] = { { x[a].x0, y0 }, { x[k].x0, y0 }, { x[k].x1, y1 }, { x[a].x1, y1 } }; for (int j = 0; j < 4; j++) { int q = back ? 3 - j : j; n_attr(g, A_POS, v[q][0], v[q][1], z); } }
    }
    node(g, glEnd, 0); free(ys); free(x);
}
static void path_line(GL *g, const Path *p, float z) { for (int k = 0, a = 0; k < p->nc; a = p->end[k++]) { n_begin(g, 2); for (int j = a; j < p->end[k]; j++) n_attr(g, A_POS, p->p[j].x, p->p[j].y, z); node(g, glEnd, 0); } }
static void path_side(GL *g, const Path *p, float depth, bool lines) {
    double area = 0; for (int k = 0, a = 0; k < p->nc; a = p->end[k++]) for (int j = a; j < p->end[k]; j++) { V2 s = p->p[j], e = p->p[j + 1 < p->end[k] ? j + 1 : a]; area += (double)s.x * e.y - (double)e.x * s.y; } float o = area < 0 ? 1 : -1; n_begin(g, lines ? 1 : 7);
    for (int k = 0, a = 0; k < p->nc; a = p->end[k++]) for (int j = a; j < p->end[k]; j++) {
        V2 s = p->p[j], e = p->p[j + 1 < p->end[k] ? j + 1 : a]; if (lines) { n_attr(g, A_POS, s.x, s.y, 0); n_attr(g, A_POS, s.x, s.y, -depth); continue; } float nx = -(e.y - s.y) * o, ny = (e.x - s.x) * o, l = hypotf(nx, ny); if (l > 0) { nx /= l; ny /= l; } n_attr(g, A_NORMAL, nx, ny, 0); if (o < 0) { V2 t = s; s = e; e = t; } n_attr(g, A_POS, s.x, s.y, -depth); n_attr(g, A_POS, s.x, s.y, 0); n_attr(g, A_POS, e.x, e.y, 0); n_attr(g, A_POS, e.x, e.y, -depth); }
    node(g, glEnd, 0);
}
static u64 font_outlines(Cpu *c, bool wide) { // chiều cao em thành 1 đơn vị
    u64 dc = arg(c, 0); u32 first = U32(1), n = U32(2), base = U32(3), fmt = U32(6); float dev = argf(c, 4), ext = argf(c, 5), (*gm)[6] = P(void, 7); GL *g = cur; if (!dc_key(dc)) return wgl_fail(c, E_HANDLE); if (!g || g->list || g->in) return wgl_fail(c, g ? E_PARAM : E_HANDLE); if (fmt > 1 || dev < 0 || ext < 0) return wgl_fail(c, E_PARAM);
    u8 lf[96] = { 0 }; u64 font = gdi_call(c, "GetCurrentObject", 2, (u64[]){ dc, 6 }); if (!font || !gdi_call(c, "GetObjectW", 3, (u64[]){ font, 92, (u64)lf })) return wgl_fail(c, E_PARAM); memcpy(lf, (i32[]){ -1024, 0 }, 8); u64 big = gdi_call(c, "CreateFontIndirectW", 1, (u64[]){ (u64)lf }); if (!big) return 0; gdi_call(c, "SelectObject", 2, (u64[]){ dc, big }); u64 ok = 1; if (dev < 0.0005f) dev = 0.0005f;
    for (u32 i = 0; i < n && ok; i++) {
        GlyphBox b; u8 *px; u32 z = glyph(c, wide, dc, first + i, 2, &b, &px); if (z == ~0u) { free(px); ok = 0; break; } Path p = { 0 }; if (z) path_read(&p, px, z, dev); free(px); List *l = font_list(g, base + i); if (!l) ok = 0;
        else { if (p.n) { if (fmt == 1) { path_fill(g, &p, 0, false); if (ext > 0) { path_fill(g, &p, -ext, true); path_side(g, &p, ext, false); } } else { path_line(g, &p, 0); if (ext > 0) { path_line(g, &p, -ext); path_side(g, &p, ext, true); } } } Node *t = node(g, glTranslatef, 0); n_f(t, 0, (float)b.dx / 1024); n_f(t, 1, (float)-b.dy / 1024); l->head = g->lhead; g->lhead = g->ltail = NULL; }
        if (gm) { float v[6] = { z ? (float)b.w / 1024 : 0, z ? (float)b.h / 1024 : 0, (float)b.x / 1024, (float)b.y / 1024, (float)b.dx / 1024, (float)-b.dy / 1024 }; memcpy(gm[i], v, 24); } free(p.p); free(p.end);
    }
    gdi_call(c, "SelectObject", 2, (u64[]){ dc, font }); gdi_call(c, "DeleteObject", 1, (u64[]){ big }); return ok;
}
static u64 wgl_fb_a(Cpu *c) { return font_bitmaps(c, false); } static u64 wgl_fb_w(Cpu *c) { return font_bitmaps(c, true); } static u64 wgl_fo_a(Cpu *c) { return font_outlines(c, false); } static u64 wgl_fo_w(Cpu *c) { return font_outlines(c, true); }
