// Ghép trong nt_gl.c. Phần OpenGL 1.1 mà GPU không làm được: tầng đỉnh chạy trên CPU cho selection, feedback, đường dày, đường đứt, glPolygonMode;
// vị trí raster, glDrawPixels, glBitmap, glCopyPixels, glPixelTransfer, glPixelMap.
#include <stddef.h>
typedef struct { float p[4], c[4], s[4], t[8][4], f, e[4], bc[4], bs[4]; bool edge; } SV; // p: tọa độ clip; e: tọa độ mắt; bc, bs: màu mặt sau
typedef struct { float mvp[16], mv[16], inv[16], ns; bool lit, two; } Scx;

static void leg_init(GL *g) {
    Leg *l = &g->leg; l->lstip = 0xffff; l->lrep = 1; l->pmb = 0x1B02; for (int k = 0; k < 8; k++) l->hint[k] = 0x1100;
    for (int k = 0; k < 4; k++) l->ps[k] = l->rcol[k] = 1; for (int k = 0; k < 8; k++) l->rtex[k][3] = 1;
    l->zs = l->zx = l->zy = 1; l->rwin[3] = l->rsec[3] = 1; l->rok = true; g->rmode = 0x1C00; g->fbk_ty = 0x600; g->cur[A_EDGE][0] = 1; for (int k = 0; k < 10; k++) g->pmap_n[k] = 1;
}

// ======== tầng đỉnh ========
static void scx_make(GL *g, Scx *x) {
    memcpy(x->mv, top(&g->mv), 64); m_mul(x->mvp, top(&g->pj), x->mv); m_inv(x->inv, x->mv); const float *b = x->inv; float n = sqrtf(b[2] * b[2] + b[6] * b[6] + b[10] * b[10]);
    x->ns = n > 0 ? 1 / n : 1; x->lit = g->en & E_LIGHT; x->two = x->lit && g->ltwo;
}
static float dot3(const float *a, const float *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
static float dot4(const float *a, const float *b) { return dot3(a, b) + a[3] * b[3]; }
static void norm3(float *v) { float l = sqrtf(dot3(v, v)); if (l > 0) for (int k = 0; k < 3; k++) v[k] /= l; }
static void soft_light(GL *g, const float *eye, const float *nrm, const float *col, int face, float *c, float *s) { // cùng công thức với ff_make
    const Mat *m = &g->mat[face]; u32 cm = g->en & E_CMAT && (g->cmat_f == 0x408 || g->cmat_f == (face ? 0x405u : 0x404u)) ? g->cmat_m : 0;
    const float *am = cm == 0x1200 || cm == 0x1602 ? col : m->amb, *di = cm == 0x1201 || cm == 0x1602 ? col : m->dif, *sp = cm == 0x1202 ? col : m->spec, *em = cm == 0x1600 ? col : m->emi;
    float N[3], S[3] = { 0 }, V[3]; for (int k = 0; k < 3; k++) { N[k] = face ? -nrm[k] : nrm[k]; V[k] = eye[3] != 0 ? eye[k] / eye[3] : eye[k]; c[k] = em[k] + am[k] * g->lamb[k]; }
    for (int i = 0; i < 8; i++) if (g->lights >> i & 1) {
        const Light *l = &g->li[i]; float D[3], at = 1; for (int k = 0; k < 3; k++) D[k] = l->pos[3] != 0 ? l->pos[k] / l->pos[3] - V[k] : l->pos[k];
        if (l->pos[3] != 0) { float d = sqrtf(dot3(D, D)); at = 1 / (l->att[0] + d * (l->att[1] + d * l->att[2])); } norm3(D);
        if (l->cut != 180) { float dir[3] = { l->dir[0], l->dir[1], l->dir[2] }; norm3(dir); float sd = -dot3(D, dir); at *= sd < cosf(l->cut * 0.017453292f) ? 0 : powf(MAX(sd, 0.00001f), l->exp); }
        float H[3] = { 0, 0, 1 }, nl = MAX(dot3(N, D), 0); if (g->lview) { for (int k = 0; k < 3; k++) H[k] = -V[k]; norm3(H); } for (int k = 0; k < 3; k++) H[k] += D[k]; norm3(H);
        float pw = nl > 0 ? powf(MAX(dot3(N, H), 0.00001f), m->shin) : 0; for (int k = 0; k < 3; k++) { c[k] += at * (l->amb[k] * am[k] + nl * l->dif[k] * di[k]); S[k] += at * pw * l->spec[k] * sp[k]; }
    }
    c[3] = sat(di[3]); s[3] = 1; bool sep = g->lsep == 0x81FA; for (int k = 0; k < 3; k++) { c[k] = sat(sep ? c[k] : c[k] + S[k]); s[k] = sep ? sat(S[k]) : 0; }
}
static void sv_make(GL *g, const Scx *x, float (*a)[4], SV *o) {
    memset(o, 0, sizeof *o); m_vec(o->p, x->mvp, a[A_POS]); m_vec(o->e, x->mv, a[A_POS]); o->edge = a[A_EDGE][0] != 0;
    float n[3]; const float *q = a[A_NORMAL]; for (int k = 0; k < 3; k++) n[k] = x->inv[k * 4] * q[0] + x->inv[k * 4 + 1] * q[1] + x->inv[k * 4 + 2] * q[2]; if (g->en & E_NORM) norm3(n); else if (g->en & E_RESC) for (int k = 0; k < 3; k++) n[k] *= x->ns;
    if (x->lit) { soft_light(g, o->e, n, a[A_COLOR], 0, o->c, o->s); if (x->two) soft_light(g, o->e, n, a[A_COLOR], 1, o->bc, o->bs); }
    else { for (int k = 0; k < 4; k++) o->c[k] = sat(a[A_COLOR][k]); if (g->en & E_CSUM) for (int k = 0; k < 3; k++) o->s[k] = sat(a[A_SEC][k]); o->s[3] = 1; }
    o->f = g->fogsrc == 0x8451 ? a[A_FOG][0] : fabsf(o->e[2]);
    for (int u = 0; u < 8; u++) {
        const Env *v = &g->env[u]; float t[4]; memcpy(t, a[A_TEX + u], 16);
        for (int k = 0; k < 4; k++) if (v->gen >> k & 1) {
            float e[3] = { o->e[0], o->e[1], o->e[2] }, r[3]; if (v->gmode[k] == 0x2402 || v->gmode[k] == 0x8512) { norm3(e); float d = 2 * dot3(e, n); for (int j = 0; j < 3; j++) r[j] = e[j] - d * n[j]; }
            switch (v->gmode[k]) { case 0x2401: t[k] = dot4(a[A_POS], v->obj[k]); break; case 0x2400: t[k] = dot4(o->e, v->eye[k]); break; case 0x2402: { float m = 2 * sqrtf(r[0] * r[0] + r[1] * r[1] + (r[2] + 1) * (r[2] + 1)); t[k] = m > 0 ? r[k & 1] / m + 0.5f : 0.5f; break; } case 0x8512: t[k] = r[MIN(k, 2)]; break; default: t[k] = n[MIN(k, 2)]; }
        }
        m_vec(o->t[u], top(&g->tx[u]), t);
    }
}
static void sv_mix(SV *o, const SV *a, const SV *b, float t) { float *d = (float *)o; const float *x = (const float *)a, *y = (const float *)b; for (size_t k = 0; k < offsetof(SV, edge) / 4; k++) d[k] = x[k] + (y[k] - x[k]) * t; o->edge = true; }
static float plane_at(const GL *g, const SV *v, int k) { // khoảng cách có dấu tới mặt cắt thứ k: 6 mặt của khối nhìn rồi tới glClipPlane
    if (k < 6) return v->p[3] + (k & 1 ? -v->p[k / 2] : v->p[k / 2]); const double *c = g->clip[k - 6]; return (float)(c[0] * v->e[0] + c[1] * v->e[1] + c[2] * v->e[2] + c[3] * v->e[3]);
}
static bool plane_on(const GL *g, int k) { return k < 6 ? k < 4 || !(g->en & E_CLAMP) : g->clips >> (k - 6) & 1; }
static void to_win(const GL *g, const SV *v, float *o) { float i = v->p[3] != 0 ? 1 / v->p[3] : 1; o[0] = g->vp[0] + (v->p[0] * i + 1) * g->vp[2] * 0.5f; o[1] = g->vp[1] + (v->p[1] * i + 1) * g->vp[3] * 0.5f; o[2] = (float)(g->zr[0] + (v->p[2] * i + 1) * 0.5 * (g->zr[1] - g->zr[0])); }

// ======== selection, feedback ========
static void fb_put(GL *g, float v) { if (g->fbk_at < g->fbk_n) g->fbk[g->fbk_at++] = v; else g->fbk_over = true; }
static void fb_vert(GL *g, const SV *v) {
    float w[3]; to_win(g, v, w); u32 t = g->fbk_ty; fb_put(g, w[0]); fb_put(g, w[1]); if (t > 0x600) fb_put(g, w[2]); if (t == 0x604) fb_put(g, v->p[3]);
    if (t >= 0x602) for (int k = 0; k < 4; k++) fb_put(g, v->c[k]); if (t >= 0x603) for (int k = 0; k < 4; k++) fb_put(g, v->t[0][k]);
}
static void hit_z(GL *g, float z) { z = sat(z); if (!g->hit) { g->hit = true; g->hz[0] = g->hz[1] = z; } else { g->hz[0] = MIN(g->hz[0], z); g->hz[1] = MAX(g->hz[1], z); } }
static void sel_put(GL *g, u32 v) { if (g->sel_at < g->sel_n) g->sel[g->sel_at++] = v; else g->sel_over = true; }
static void hit_end(GL *g) { // ghi một bản ghi trước khi ngăn xếp tên đổi
    if (g->rmode != 0x1C02 || !g->hit) return; g->hit = false; sel_put(g, (u32)g->names); for (int k = 0; k < 2; k++) sel_put(g, (u32)(i64)((double)g->hz[k] * 4294967295.0)); for (int k = 0; k < g->names; k++) sel_put(g, g->name[k]); g->hits++;
}
G(glSelectBuffer) { CHK(I32(0) >= 0, 0x501) CHK(g->rmode != 0x1C02, 0x502) g->sel_n = I32(0); g->sel = P(u32, 1); return 0; }
G(glFeedbackBuffer) { CHK(I32(0) >= 0, 0x501) CHK(U32(1) >= 0x600 && U32(1) <= 0x604, 0x500) CHK(g->rmode != 0x1C01, 0x502) g->fbk_n = I32(0); g->fbk_ty = U32(1); g->fbk = P(float, 2); return 0; }
G(glRenderMode) {
    u32 m = U32(0); CHK(m >= 0x1C00 && m <= 0x1C02, 0x500) CHK(m == 0x1C00 || (m == 0x1C02 ? g->sel : (u32 *)g->fbk), 0x502) i32 r = 0;
    if (g->rmode == 0x1C02) { hit_end(g); r = g->sel_over ? -1 : g->hits; } else if (g->rmode == 0x1C01) r = g->fbk_over ? -1 : g->fbk_at;
    g->rmode = m; g->names = g->hits = g->sel_at = g->fbk_at = 0; g->hit = g->sel_over = g->fbk_over = false; return (u32)r;
}
L(glInitNames) { if (g->rmode == 0x1C02) { hit_end(g); g->names = 0; } return 0; }
L(glPushName) { if (g->rmode != 0x1C02) return 0; CHK(g->names < 64, 0x503) hit_end(g); g->name[g->names++] = U32(0); return 0; }
L(glPopName) { if (g->rmode != 0x1C02) return 0; CHK(g->names, 0x504) hit_end(g); g->names--; return 0; }
L(glLoadName) { if (g->rmode != 0x1C02) return 0; CHK(g->names, 0x502) hit_end(g); g->name[g->names - 1] = U32(0); return 0; }
L(glPassThrough) { if (g->rmode == 0x1C01) { fb_put(g, 0x700); fb_put(g, argf(c, 0)); } return 0; }

// ======== đưa đỉnh đã xong xuống GPU ========
static void soft_flush(GL *g) {
    int n = g->sbn; if (!n) return; g->sbn = 0; Arr a[NATT]; memset(a, 0, sizeof a); u64 b = (u64)g->sbuf;
#define SV_ARR(k, f, z) a[k] = (Arr){ .on = true, .size = z, .type = 0x1406, .stride = sizeof(SV), .ptr = b + offsetof(SV, f) }
    SV_ARR(A_POS, p, 4); SV_ARR(A_COLOR, c, 4); SV_ARR(A_SEC, s, 4); SV_ARR(A_FOG, f, 1); for (int k = 0; k < 8; k++) SV_ARR(A_TEX + k, t[k], 4);
    u32 en = g->en, pm = g->pmode; Prog *p = g->prog; g->en &= ~(u32)(E_CULL | (g->lines_ ? E_POFF : 0)); g->pmode = 0x1B02; g->prog = NULL; g->softing = true; draw(g, g->sbk, 0, n, 1, 0, 0, 0, 0, a, NULL); g->softing = false; g->en = en; g->pmode = pm; g->prog = p;
}
static void soft_kind(GL *g, u8 k, bool line) { if (g->sbk != k || g->lines_ != line) { soft_flush(g); g->sbk = k; g->lines_ = line; } }
static void soft_add(GL *g, const SV *v) { if (g->sbn == g->sbc) { int c = g->sbc ? g->sbc * 2 : 256; void *q = realloc(g->sbuf, (size_t)c * sizeof(SV)); if (!q) return; g->sbuf = q; g->sbc = c; } ((SV *)g->sbuf)[g->sbn++] = *v; }
static void soft_point(GL *g, const SV *v) {
    for (int k = 0; k < 14; k++) if (plane_on(g, k) && !(plane_at(g, v, k) >= 0)) return; float w[3]; to_win(g, v, w);
    if (g->rmode == 0x1C02) hit_z(g, w[2]); else if (g->rmode == 0x1C01) { fb_put(g, 0x701); fb_vert(g, v); } else { soft_kind(g, 0, true); soft_add(g, v); }
}
static void soft_line(GL *g, const SV *a, const SV *b, bool reset) {
    float t0 = 0, t1 = 1; if (reset) g->leg.lcount = 0; for (int k = 0; k < 14; k++) if (plane_on(g, k)) { float x = plane_at(g, a, k), y = plane_at(g, b, k); if (x < 0 && y < 0) return; if (x < 0) t0 = MAX(t0, x / (x - y)); else if (y < 0) t1 = MIN(t1, x / (x - y)); } if (t0 > t1) return;
    SV A = *a, B = *b; if (t0 > 0) sv_mix(&A, a, b, t0); if (t1 < 1) sv_mix(&B, a, b, t1); float u[3], v[3]; to_win(g, &A, u); to_win(g, &B, v);
    if (g->rmode == 0x1C02) { hit_z(g, u[2]); hit_z(g, v[2]); return; } if (g->rmode == 0x1C01) { fb_put(g, reset ? 0x707 : 0x702); fb_vert(g, &A); fb_vert(g, &B); return; }
    int wide = MAX((int)(g->lw + 0.5f), 1); bool stip = g->en & E_STIPL; if (wide == 1 && !stip) { soft_kind(g, 1, true); soft_add(g, &A); soft_add(g, &B); return; }
    int m = fabsf(v[0] - u[0]) >= fabsf(v[1] - u[1]) ? 0 : 1; float d = v[m] - u[m], sg = d < 0 ? -1 : 1, x0 = u[m] * sg, x1 = v[m] * sg; if (d == 0 || g->vp[2] == 0 || g->vp[3] == 0 || !(fabsf(d) < 1e5f) || !(fabsf(x0) < 1e6f)) return; // trục chính; đổi dấu để luôn đi về phía dương
    int i0 = (int)ceilf(x0 - 0.5f), n = (int)ceilf(x1 - 0.5f) - i0; float off = (float)wide / g->vp[3 - m]; soft_kind(g, 4, true); // điểm đầu có vẽ, điểm cuối thì không
    for (int k = 0; k < n;) {
        int e = n; if (stip) { u32 r = g->leg.lrep; bool on = g->leg.lstip >> (g->leg.lcount / r & 15) & 1; e = k; while (e < n && (g->leg.lstip >> (g->leg.lcount / r & 15) & 1) == on) { e++; g->leg.lcount++; } if (!on) { k = e; continue; } }
        SV q[4]; for (int j = 0; j < 2; j++) { float t = ((float)(i0 + (j ? e : k)) - x0) / (x1 - x0), w0 = A.p[3], w1 = B.p[3], z = w1 + t * (w0 - w1); t = z != 0 ? t * w0 / z : t; sv_mix(&q[j], &A, &B, t); q[3 - j] = q[j]; q[j].p[1 - m] -= off * q[j].p[3]; q[3 - j].p[1 - m] += off * q[3 - j].p[3]; }
        static const u8 ix[] = { 0, 1, 2, 0, 2, 3 }; for (int j = 0; j < 6; j++) soft_add(g, &q[ix[j]]); k = e;
    }
}
static void soft_poly(GL *g, const Scx *x, SV *v, int n, int prov) { // v còn chỗ cho 14 đỉnh thêm sau mỗi lượt cắt; bị sửa tại chỗ
    if (g->shade == 0x1D00) { SV q = v[prov]; for (int k = 0; k < n; k++) { memcpy(v[k].c, q.c, 16); memcpy(v[k].s, q.s, 16); memcpy(v[k].bc, q.bc, 16); memcpy(v[k].bs, q.bs, 16); } }
    SV *b = v + n + 14; const int most = n + 13; /* đa giác lõm có thể phình quá chỗ đã cấp */ for (int k = 0; k < 14 && n > 2; k++) if (plane_on(g, k)) {
        bool out = false; for (int i = 0; i < n && !out; i++) out = plane_at(g, &v[i], k) < 0; if (!out) continue; int m = 0;
        for (int i = 0; i < n && m < most; i++) { const SV *p = &v[i], *q = &v[(i + 1) % n]; float d = plane_at(g, p, k), e = plane_at(g, q, k); if (d >= 0) b[m++] = *p; if ((d >= 0) != (e >= 0)) { sv_mix(&b[m], p, q, d / (d - e)); b[m++].edge = d >= 0 ? true : p->edge; } }
        n = m; memcpy(v, b, (size_t)n * sizeof *v);
    }
    if (n < 3) return; double area = 0; float w0[3], wa[3], wb[3]; to_win(g, &v[0], w0); to_win(g, &v[1], wa); for (int k = 2; k < n; k++) { to_win(g, &v[k], wb); area += (double)(wa[0] - w0[0]) * (wb[1] - w0[1]) - (double)(wb[0] - w0[0]) * (wa[1] - w0[1]); memcpy(wa, wb, 12); }
    bool front = g->front == 0x901 ? area >= 0 : area <= 0; if (g->en & E_CULL && (g->cull == 0x408 || g->cull == (front ? 0x404u : 0x405u))) return;
    if (!front && x->two) for (int k = 0; k < n; k++) { memcpy(v[k].c, v[k].bc, 16); memcpy(v[k].s, v[k].bs, 16); }
    u32 pm = front ? g->pmode : g->leg.pmb; if (g->rmode == 0x1C02 && pm == 0x1B02) { for (int k = 0; k < n; k++) { float w[3]; to_win(g, &v[k], w); hit_z(g, w[2]); } return; }
    if (pm == 0x1B00) { for (int k = 0; k < n; k++) if (v[k].edge) soft_point(g, &v[k]); return; }
    if (pm == 0x1B01) { bool first = true; for (int k = 0; k < n; k++) if (v[k].edge) { soft_line(g, &v[k], &v[(k + 1) % n], first); first = false; } return; }
    if (g->rmode == 0x1C01) { fb_put(g, 0x703); fb_put(g, (float)n); for (int k = 0; k < n; k++) fb_vert(g, &v[k]); return; }
    soft_kind(g, 4, false); for (int k = 1; k + 1 < n; k++) { soft_add(g, &v[0]); soft_add(g, &v[k]); soft_add(g, &v[k + 1]); }
}
static bool soft_need(GL *g, u32 mode) {
    if (g->softing || g->profile == 1) return false; if (g->rmode != 0x1C00) return true; if (g->prog || mode == 0 || mode > 9) return false;
    return mode <= 3 ? g->en & E_STIPL || g->lw >= 1.5f : g->pmode != 0x1B02 || g->leg.pmb != 0x1B02;
}
static void soft_draw(GL *g, u32 mode, i64 first, i64 n, u32 it, u64 ip, int base, const Arr *arr, Buf *ibo) {
    if (n > 1 << 26 || mode > 9) return; const u8 *ix = NULL; if (it) { u64 z = it == 0x1401 ? 1 : it == 0x1403 ? 2 : 4; if (ibo) { buf_cpu(g, ibo); if (ip >= ibo->size) return; n = MIN(n, (i64)((ibo->size - ip) / z)); ix = ibo->data + ip; } else ix = (const u8 *)ip; if (!ix) return; }
    int ps = arr[A_POS].on ? A_POS : arr[0].on ? 0 : -1; if (ps < 0) return; if (g->rmode == 0x1C00 && !raster_state(g)) return;
    SV *v = malloc((size_t)n * sizeof *v), *q = malloc((size_t)(2 * (mode == 9 ? n : 4) + 48) * sizeof *q); if (!v || !q) { free(v); free(q); err(g, 0x505); return; } Scx x; scx_make(g, &x); float a[NATT][4]; memcpy(a, g->cur, sizeof a);
    for (i64 k = 0; k < n; k++) {
        u32 i = (u32)(it ? (it == 0x1401 ? ix[k] : it == 0x1403 ? ((const u16 *)(const void *)ix)[k] : ((const u32 *)(const void *)ix)[k]) + (u32)base : first + k);
        for (int j = 0; j < NATT; j++) { const Arr *r = &arr[j]; if (!r->on) continue; int z; attr_fmt(g, r, &z); if (!z) z = 16; u32 st = r->stride ? r->stride : (u32)z; const u8 *s = (const u8 *)r->ptr; if (r->buf) { buf_cpu(g, r->buf); if (r->ptr + (u64)i * st + (u64)z > r->buf->size) continue; s = r->buf->data + r->ptr; } if (s) attr_float(r, s + (u64)i * st, a[j == ps ? A_POS : j]); }
        sv_make(g, &x, a, &v[k]);
    }
    bool flat = g->shade == 0x1D00, pf = g->prov == 0x8E4D; g->sbn = 0;
#define S_LINE(i, j, rs) do { SV A = v[i], B = v[j]; if (flat) { const SV *z_ = pf ? &v[i] : &v[j]; memcpy(A.c, z_->c, 16); memcpy(B.c, z_->c, 16); } soft_line(g, &A, &B, rs); } while (0)
#define S_POLY(m, pr) soft_poly(g, &x, q, m, pf ? 0 : pr)
    switch (mode) {
    case 0: for (i64 k = 0; k < n; k++) soft_point(g, &v[k]); break;
    case 1: for (i64 k = 0; k + 1 < n; k += 2) S_LINE(k, k + 1, true); break;
    case 2: case 3: for (i64 k = 0; k + 1 < n; k++) S_LINE(k, k + 1, !k); if (mode == 2 && n > 1) S_LINE(n - 1, 0, false); break;
    case 4: for (i64 k = 0; k + 2 < n; k += 3) { memcpy(q, &v[k], 3 * sizeof *q); S_POLY(3, 2); } break;
    case 5: for (i64 k = 0; k + 2 < n; k++) { q[0] = v[k + (k & 1)]; q[1] = v[k + !(k & 1)]; q[2] = v[k + 2]; q[0].edge = q[1].edge = q[2].edge = true; S_POLY(3, 2); } break;
    case 6: for (i64 k = 1; k + 1 < n; k++) { q[0] = v[0]; q[1] = v[k]; q[2] = v[k + 1]; q[0].edge = q[1].edge = q[2].edge = true; S_POLY(3, 2); } break;
    case 7: for (i64 k = 0; k + 3 < n; k += 4) { memcpy(q, &v[k], 4 * sizeof *q); S_POLY(4, 3); } break;
    case 8: for (i64 k = 0; k + 3 < n; k += 2) { q[0] = v[k]; q[1] = v[k + 1]; q[2] = v[k + 3]; q[3] = v[k + 2]; for (int j = 0; j < 4; j++) q[j].edge = true; S_POLY(4, 2); } break;
    default: if (n > 2) { memcpy(q, v, (size_t)n * sizeof *q); soft_poly(g, &x, q, (int)n, 0); } break;
    }
    soft_flush(g); g->lines_ = false; free(v); free(q);
}

// ======== vị trí raster ========
static void rpos_set(GL *g, float X, float Y, float Z, float W) {
    float a[NATT][4]; memcpy(a, g->cur, sizeof a); a[A_POS][0] = X; a[A_POS][1] = Y; a[A_POS][2] = Z; a[A_POS][3] = W; Scx x; SV v; scx_make(g, &x); sv_make(g, &x, a, &v); Leg *l = &g->leg;
    l->rok = true; for (int k = 0; k < 14 && l->rok; k++) l->rok = !plane_on(g, k) || plane_at(g, &v, k) >= 0; if (!l->rok) return;
    to_win(g, &v, l->rwin); l->rwin[3] = v.p[3]; memcpy(l->rcol, v.c, 16); memcpy(l->rsec, v.s, 16); memcpy(l->rtex, v.t, sizeof l->rtex); l->rdist = v.f; if (g->rmode == 0x1C02) hit_z(g, l->rwin[2]);
}
static void rpos_sv(const GL *g, SV *v) { memset(v, 0, sizeof *v); const Leg *l = &g->leg; memcpy(v->c, l->rcol, 16); memcpy(v->s, l->rsec, 16); memcpy(v->t, l->rtex, sizeof v->t); v->f = l->rdist; v->p[3] = 1; for (int k = 0; k < 2; k++) v->p[k] = g->vp[2 + k] != 0 ? (l->rwin[k] - g->vp[k]) / g->vp[2 + k] * 2 - 1 : 0; double z = g->zr[1] - g->zr[0]; v->p[2] = z != 0 ? (float)((l->rwin[2] - g->zr[0]) / z * 2 - 1) : 0; }
#define RP(S, T, A) L(glRasterPos2##S) { rpos_set(g, (float)A(c, 0), (float)A(c, 1), 0, 1); return 0; } L(glRasterPos3##S) { rpos_set(g, (float)A(c, 0), (float)A(c, 1), (float)A(c, 2), 1); return 0; } L(glRasterPos4##S) { rpos_set(g, (float)A(c, 0), (float)A(c, 1), (float)A(c, 2), (float)A(c, 3)); return 0; } \
    LV(glRasterPos2##S##v, 0, 2 * sizeof(T)) { const T *v = P(T, 0); rpos_set(g, (float)v[0], (float)v[1], 0, 1); return 0; } LV(glRasterPos3##S##v, 0, 3 * sizeof(T)) { const T *v = P(T, 0); rpos_set(g, (float)v[0], (float)v[1], (float)v[2], 1); return 0; } LV(glRasterPos4##S##v, 0, 4 * sizeof(T)) { const T *v = P(T, 0); rpos_set(g, (float)v[0], (float)v[1], (float)v[2], (float)v[3]); return 0; }
RP(f, float, argf) RP(d, double, argd) RP(i, i32, AI) RP(s, i16, AS)
static void wpos_set(GL *g, float x, float y, float z) { Leg *l = &g->leg; l->rok = true; l->rwin[0] = x; l->rwin[1] = y; l->rwin[2] = (float)(g->zr[0] + sat(z) * (g->zr[1] - g->zr[0])); l->rwin[3] = 1; memcpy(l->rcol, g->cur[A_COLOR], 16); memcpy(l->rtex, g->cur[A_TEX], sizeof l->rtex); l->rdist = 0; }
#define WP(S, A) L(glWindowPos2##S) { wpos_set(g, (float)A(c, 0), (float)A(c, 1), 0); return 0; } L(glWindowPos3##S) { wpos_set(g, (float)A(c, 0), (float)A(c, 1), (float)A(c, 2)); return 0; }
WP(f, argf) WP(d, argd) WP(i, AI) WP(s, AS)
static void rect_draw(GL *g, float x, float y, float X, float Y) {
    if (!g->im_mask) { g->im_mask = 1u << A_POS | 1u << A_NORMAL | 1u << A_COLOR | 1u << A_TEX; g->im_st = 16; } u32 m = g->prim; g->in = true; g->prim = 7; g->im_n = 0; attr(g, A_POS, x, y, 0, 1); attr(g, A_POS, X, y, 0, 1); attr(g, A_POS, X, Y, 0, 1); attr(g, A_POS, x, Y, 0, 1); g->in = false; im_flush(g); g->prim = m;
}
#define RC(S, T, A) L(glRect##S) { rect_draw(g, (float)A(c, 0), (float)A(c, 1), (float)A(c, 2), (float)A(c, 3)); return 0; } static u64 glRect##S##v(Cpu *c) { GL *g = cur; const T *a = P(T, 0), *b = P(T, 1); if (!g) return 0; Cpu t = *c; for (int k = 0; k < 4; k++) t.x[k].f[0] = (float)(k < 2 ? a[k] : b[k - 2]); return glRectf(&t); }
RC(f, float, argf) RC(d, double, argd) RC(i, i32, AI) RC(s, i16, AS)

// ======== glPixelTransfer, glPixelMap ========
static void xf_note(GL *g) { const Leg *l = &g->leg; g->xf = l->mapc; for (int k = 0; k < 4; k++) g->xf |= l->ps[k] != 1 || l->pb[k] != 0; }
static u32 pix_xf(GL *g, u32 p, double v) {
    Leg *l = &g->leg; static const u16 sc[] = { 0xD14, 0xD18, 0xD1A, 0xD1C }; for (int k = 0; k < 4; k++) { if (p == sc[k]) { l->ps[k] = (float)v; xf_note(g); return 0; } if (p == sc[k] + 1u) { l->pb[k] = (float)v; xf_note(g); return 0; } }
    switch (p) { case 0xD10: l->mapc = v != 0; xf_note(g); return 0; case 0xD11: l->maps = v != 0; return 0; case 0xD12: l->ish = (int)v; return 0; case 0xD13: l->iof = (int)v; return 0; case 0xD1E: l->zs = (float)v; return 0; case 0xD1F: l->zb = (float)v; return 0; default: return 0x500; }
}
L(glPixelTransferf) { u32 e = pix_xf(g, U32(0), argf(c, 1)); CHK(!e, e) return 0; }
L(glPixelTransferi) { u32 e = pix_xf(g, U32(0), I32(1)); CHK(!e, e) return 0; }
L(glPixelZoom) { g->leg.zx = argf(c, 0); g->leg.zy = argf(c, 1); return 0; }
static float map_at(const GL *g, int k, float v) { const float *m = g->pmap[k].v; int n = g->pmap[k].n; return !m ? 0 : k < 6 ? m[(u32)(i32)v & (u32)(n - 1)] : m[(int)((v > 0 ? sat(v) : 0) * (float)(n - 1) + 0.5f)]; } // 0: I_TO_I, 1: S_TO_S, 2..5: I_TO_RGBA, 6..9: R_TO_R..A_TO_A
static void map_put(GL *g, u32 map, int n, const void *p, u32 ty) {
    u32 k = map - 0xC70; if (k > 9) { err(g, 0x500); return; } if (n < 1 || n > 65536 || (k < 6 && n & (n - 1))) { err(g, 0x501); return; } float *v = malloc((size_t)n * 4); if (!v) { err(g, 0x505); return; }
    for (int i = 0; i < n; i++) { float x = ty == 0x1406 ? ((const float *)p)[i] : ty == 0x1405 ? k < 2 ? (float)((const u32 *)p)[i] : NUI(((const u32 *)p)[i]) : k < 2 ? ((const u16 *)p)[i] : NUS(((const u16 *)p)[i]); v[i] = k < 2 ? x : sat(x); }
    free(g->pmap[k].v); g->pmap[k].v = v; g->pmap[k].n = n;
}
LV(glPixelMapfv, 2, MAX(I32(1), 0) * 4) { map_put(g, U32(0), I32(1), P(void, 2), 0x1406); return 0; } LV(glPixelMapuiv, 2, MAX(I32(1), 0) * 4) { map_put(g, U32(0), I32(1), P(void, 2), 0x1405); return 0; } LV(glPixelMapusv, 2, MAX(I32(1), 0) * 2) { map_put(g, U32(0), I32(1), P(void, 2), 0x1403); return 0; }
#define GPM(S, T, one) G(glGetPixelMap##S##v) { u32 k = U32(0) - 0xC70; CHK(k < 10, 0x500) T *o = P(T, 1); for (int i = 0; i < MAX(g->pmap[k].n, 1); i++) { double v = g->pmap[k].v ? g->pmap[k].v[i] : 0; o[i] = (T)(k < 2 ? v : v * (one)); } return 0; }
GPM(f, float, 1) GPM(ui, u32, 4294967295.0) GPM(us, u16, 65535)
static void xf_apply(const GL *g, float *p, u64 n) { const Leg *l = &g->leg; for (u64 i = 0; i < n; i++, p += 4) for (int k = 0; k < 4; k++) { p[k] = p[k] * l->ps[k] + l->pb[k]; if (l->mapc) p[k] = map_at(g, 6 + k, p[k]); } }
static u32 bits_at(const GL *g, const u8 *row, u32 x) { return g->unpack[6] ? row[x / 8] >> (x & 7) & 1 : row[x / 8] >> (7 - (x & 7)) & 1; }
static const u8 *bits_row(const GL *g, const u8 *s, u32 w, u32 y) { u64 al = (u64)g->unpack[0], r = ((u64)(g->unpack[1] ? g->unpack[1] : (int)w) + 7) / 8; r = (r + al - 1) / al * al; return s + ((u64)g->unpack[2] + y) * r; } // SKIP_PIXELS tính theo bit, người gọi cộng
// Ảnh của chương trình -> RGBA số thực, xếp sát, đã qua glPixelTransfer. Chỉ số màu đổi qua bảng I_TO_R, G, B, A. fm GL_DEPTH_COMPONENT, GL_STENCIL_INDEX: giá trị nằm ở ô đầu.
static float *px_float(GL *g, u32 fm, u32 ty, u32 w, u32 h, u32 d, const u8 *s) {
    float *o = malloc((size_t)w * h * d * 16 + 16); if (!o) { err(g, 0x505); return NULL; } const Leg *l = &g->leg; bool idx = fm == 0x1900 || fm == 0x1901; const GlFmt *rgba = gl_fmt(g->d, 0x8814, 0, 0); const int *u = g->unpack;
    u64 ps = idx ? (u64)gl_px_size(0x1903, ty == 0x1A00 ? 0x1401 : ty) : (u64)gl_px_size(fm, ty), al = (u64)u[0], row = (u64)(u[1] ? u[1] : (int)w) * ps; row = (row + al - 1) / al * al; u64 sl = row * (u64)(u[4] ? u[4] : (int)h);
    for (u32 z = 0; z < d; z++) for (u32 y = 0; y < h; y++) {
        float *q = o + ((u64)z * h + y) * w * 4; if (!idx) { gl_px_in(rgba, fm, ty, s + ((u64)u[5] + z) * sl + ((u64)u[2] + y) * row + (u64)u[3] * ps, (u8 *)q, w); if (fm == 0x1902) for (u32 x = 0; x < w; x++) q[x * 4] = q[x * 4] * l->zs + l->zb; else if (g->xf) xf_apply(g, q, w); continue; }
        const u8 *r = ty == 0x1A00 ? bits_row(g, s, w, y) : s + ((u64)u[5] + z) * sl + ((u64)u[2] + y) * row;
        for (u32 x = 0; x < w; x++) {
            u32 k = x + (u32)u[3]; double v; switch (ty) { case 0x1A00: v = bits_at(g, r, k); break; case 0x1400: v = (i8)r[k]; break; case 0x1401: v = r[k]; break; case 0x1402: v = ((const i16 *)(const void *)r)[k]; break; case 0x1403: v = ((const u16 *)(const void *)r)[k]; break; case 0x1404: v = ((const i32 *)(const void *)r)[k]; break; case 0x1405: v = ((const u32 *)(const void *)r)[k]; break; default: v = ((const float *)(const void *)r)[k]; }
            float i = (float)(ldexp(v, l->ish) + l->iof); if (fm == 0x1901) q[x * 4] = l->maps ? map_at(g, 1, i) : i; else for (int j = 0; j < 4; j++) q[x * 4 + (u32)j] = map_at(g, 2 + j, i);
        }
    }
    return o;
}
static void unpack_tight(GL *g, int *save) { memcpy(save, g->unpack, sizeof g->unpack); memset(g->unpack, 0, sizeof g->unpack); g->unpack[0] = 1; }
static void store_x(GL *g, Tex *t, int m, u32 x, u32 y, u32 z, u32 w, u32 h, u32 d, u32 fm, u32 ty, const u8 *s) {
    float *p = px_float(g, fm, ty, w, h, d, s); if (!p) return; int un[8]; unpack_tight(g, un); bool xf = g->xf; float zs = g->leg.zs, zb = g->leg.zb; g->xf = false; g->leg.zs = 1; g->leg.zb = 0; if (fm == 0x1902) for (u64 k = 0, n = (u64)w * h * d; k < n; k++) p[k] = p[k * 4];
    tex_store(g, t, m, x, y, z, w, h, d, fm == 0x1902 ? fm : 0x1908, 0x1406, (const u8 *)p); g->xf = xf; g->leg.zs = zs; g->leg.zb = zb; memcpy(g->unpack, un, sizeof un); free(p);
}
static bool grab_x(GL *g, GTex *t, const GlFmt *f, int m, int layer, int x, int y, u32 w, u32 h, u32 fm, u32 ty, u8 *dst, u64 row) {
    bool st = fm == 0x1901 && (g->leg.ish || g->leg.iof || g->leg.maps); if (!st && !xf_for(g, fm)) return grab(g, t, f, m, layer, x, y, w, h, fm, ty, dst, row);
    bool z = fm == 0x1902; if (f->base == GF_DEPTH || f->base == GF_DS ? !z && !st : z || st) return false; float *p = calloc((size_t)w * h, 16); if (!p) return false; bool ok = grab(g, t, f, m, layer, x, y, w, h, z || st ? fm : 0x1908, 0x1406, (u8 *)p, w * (z || st ? 4ull : 16ull)); const GlFmt *as = gl_fmt(g->d, z || st ? 0x822E : 0x8814, 0, 0); u32 of = z || st ? 0x1903 : fm; const Leg *l = &g->leg;
    if (ok && z) for (u64 k = 0; k < (u64)w * h; k++) p[k] = sat(p[k] * l->zs + l->zb); else if (ok && !st) xf_apply(g, p, (u64)w * h);
    if (ok && st) { for (u64 k = 0; k < (u64)w * h; k++) { float i = floorf(ldexpf(p[k], l->ish) + (float)l->iof); p[k] = l->maps ? map_at(g, 1, i) : i; } for (u32 j = 0; j < h; j++) for (u32 i = 0; i < w; i++) { float v = p[(u64)j * w + i]; u8 *o = dst + j * row; switch (ty) { case 0x1400: case 0x1401: o[i] = (u8)(i32)v; break; case 0x1402: case 0x1403: ((u16 *)(void *)o)[i] = (u16)(i32)v; break; case 0x1406: ((float *)(void *)o)[i] = v; break; default: ((u32 *)(void *)o)[i] = (u32)(i32)v; } } }
    else if (ok) for (u32 j = 0; ok && j < h; j++) ok = gl_px_out(as, of, ty, (const u8 *)p + (u64)j * w * as->bytes, dst + j * row, w);
    free(p); return ok;
}

// ======== vẽ hình chữ nhật có ảnh ========
#define VS_Q "#version 330\nlayout(location=0) in vec4 p;layout(location=1) in vec2 u;out vec2 q;void main(){gl_Position=p;q=u;}"
static int uni_named(const Prog *p, const char *n) { for (int k = 0; k < p->nu; k++) if (!strcmp(p->u[k].name, n)) return p->u[k].loc; return -1; }
static void quad(GL *g, Prog *p, Tex *t, float x0, float y0, float x1, float y1, float z, u32 off) { // theo điểm ảnh của đích; off: trạng thái phải tắt
    GView *rt[8], *ds; u32 w, h; bool noa[8]; if (!p || fb_views(g, g->dfb, rt, &ds, &w, &h, noa) < 0) return; if (x0 > x1) { float k = x0; x0 = x1; x1 = k; }
    float v[4][6], X[2] = { x0 / (float)w * 2 - 1, x1 / (float)w * 2 - 1 }, Y[2] = { y0 / (float)h * 2 - 1, y1 / (float)h * 2 - 1 }; bool fl = g->leg.zx < 0 && t; for (int k = 0; k < 4; k++) { float *q = v[k]; q[0] = X[k & 1]; q[1] = Y[k >> 1]; q[2] = z * 2 - 1; q[3] = 1; q[4] = (float)((k & 1) != fl); q[5] = (float)(k >> 1); }
    Arr a[NATT]; memset(a, 0, sizeof a); for (int k = 0; k < 2; k++) a[k] = (Arr){ .on = true, .size = k ? 2 : 4, .type = 0x1406, .stride = 24, .ptr = (u64)(&v[0][0] + k * 4) };
    u32 en = g->en, pm = g->pmode; float vp[4]; double zr[2]; Prog *old = g->prog; Tex *u0 = g->unit[0][1]; SmpObj *s0 = g->smp[0]; memcpy(vp, g->vp, 16); memcpy(zr, g->zr, 16);
    g->en &= ~(off | E_CULL | E_STIPP | E_POFF | E_CLAMP | E_RDISC); g->pmode = 0x1B02; g->vp[0] = g->vp[1] = 0; g->vp[2] = (float)w; g->vp[3] = (float)h; g->zr[0] = 0; g->zr[1] = 1; g->prog = p; if (t) g->unit[0][1] = t; g->smp[0] = NULL;
    bool so = g->softing; g->softing = true; draw(g, 5, 0, 4, 1, 0, 0, 0, 0, a, NULL); g->softing = so; g->en = en; g->pmode = pm; memcpy(g->vp, vp, 16); memcpy(g->zr, zr, 16); g->prog = old; g->unit[0][1] = u0; g->smp[0] = s0;
}
static void clear_quad(GL *g, GView *rt, GView *ds, u32 w, u32 h, const VkRect2D *r, const float *col, u32 mask, int s, u32 smask) { // vẽ thẳng lên một đích, có mặt nạ
    if (!g->pclr) g->pclr = prog_from(g, "#version 330\nvoid main(){vec2 p=vec2((gl_VertexID<<1)&2,gl_VertexID&2);gl_Position=vec4(p*2.0-1.0,0.0,1.0);}", "#version 330\nuniform vec4 k;out vec4 o;void main(){o=k;}"); Prog *p = g->pclr; if (!p) return;
    uni_set(g, p, uni_named(p, "k"), 1, col, GB_FLOAT, 4, 1, false); gfx_targets(g->g, &rt, rt ? 1 : 0, ds); VkViewport v = { 0, 0, (float)w, (float)h, 0, 1 }; gfx_viewports(g->g, &v, 1); if (r) gfx_scissors(g->g, r, 1);
    GBlend b; memset(&b, 0, sizeof b); b.sample_mask = ~0u; b.rt[0].mask = (u8)mask; gfx_blend(g->g, &b); GDepth z; memset(&z, 0, sizeof z); if (ds) { z.stencil = true; z.wmask = (u8)smask; z.rmask = 255; z.front.fail = z.front.zfail = z.front.pass = VK_STENCIL_OP_REPLACE; z.front.cmp = VK_COMPARE_OP_ALWAYS; memcpy(&z.back, &z.front, sizeof z.back); gfx_stencil_ref(g->g, (u32)s & 255); } gfx_depth(g->g, &z);
    GRaster q; memset(&q, 0, sizeof q); q.depth_clip = 1; q.msaa = 1; q.scissor = r != NULL; gfx_raster(g->g, &q); gfx_input(g->g, NULL, 0); if (!bind_uniforms(g, p)) return; gfx_shader(g->g, SH_VS, p->vs); gfx_shader(g->g, SH_GS, NULL); gfx_shader(g->g, SH_PS, rt ? fs_get(g, p, 0, false) : NULL); gfx_topology(g->g, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, 0, false); gfx_draw(g->g, 3, 1, 0, 0);
}
static Tex *pix_tex(GL *g, u32 ifmt, u32 w, u32 h, u32 fm, u32 ty, const u8 *s) {
    if (!g->pix && !(g->pix = tex_new(0, 0x0DE1))) return NULL; Tex *t = g->pix; t->s.min = t->s.mag = 0x2600; t->s.s = t->s.t = 0x812F; if (w > 16384 || h > 16384) { err(g, 0x505); return NULL; } lv_def(t, 0, w, h, 1, gl_fmt(g->d, ifmt, 0, 0)); bool xf = g->xf; float zs = g->leg.zs, zb = g->leg.zb; g->xf = false; g->leg.zs = 1; g->leg.zb = 0; tex_store(g, t, 0, 0, 0, 0, w, h, 1, fm, ty, s); g->xf = xf; g->leg.zs = zs; g->leg.zb = zb; return t;
}
static void px_draw(GL *g, u32 fm, u32 w, u32 h, float *p, const u8 *raw, u32 rf, u32 ty) { // p: RGBA số thực xếp sát (px_float), hoặc raw: ảnh 8 bit chưa đổi
    const Leg *l = &g->leg; Tex *t; int un[8]; bool zst = fm == 0x1902 || fm == 0x1901; if (p) { unpack_tight(g, un); if (zst) for (u64 k = 0; k < (u64)w * h; k++) p[k] = p[k * 4]; t = pix_tex(g, zst ? 0x822E : 0x8058, w, h, zst ? 0x1903 : 0x1908, 0x1406, (const u8 *)p); memcpy(g->unpack, un, sizeof un); } else t = pix_tex(g, 0x8058, w, h, rf, ty, raw); if (!t) return;
    float x = l->rwin[0], y = l->rwin[1], X = x + (float)w * l->zx, Y = y + (float)h * l->zy, z = l->rwin[2];
    if (fm == 0x1902) { if (!g->pdep) g->pdep = prog_from(g, VS_Q, "#version 330\nuniform sampler2D t0;uniform vec4 k;in vec2 q;out vec4 o;void main(){gl_FragDepth=clamp(texture(t0,q).r,0.0,1.0);o=k;}"); if (g->pdep) uni_set(g, g->pdep, uni_named(g->pdep, "k"), 1, l->rcol, GB_FLOAT, 4, 1, false); quad(g, g->pdep, t, x, y, X, Y, z, 0); return; }
    if (fm != 0x1901) { if (!g->ppix) g->ppix = prog_from(g, VS_Q, "#version 330\nuniform sampler2D t0;in vec2 q;out vec4 o;void main(){o=texture(t0,q);}"); quad(g, g->ppix, t, x, y, X, Y, z, 0); return; }
    if (!g->psten) g->psten = prog_from(g, VS_Q, "#version 330\nuniform sampler2D t0;uniform float k;in vec2 q;out vec4 o;void main(){int v=int(texture(t0,q).r);int b=int(k);if((v/b)%2==0&&b<256)discard;o=vec4(0.0);}"); if (!g->psten) return; // stencil: xóa về 0 rồi đặt từng bit một
    u8 st[sizeof g->st], mk[sizeof g->mask]; memcpy(st, g->st, sizeof st); memcpy(mk, g->mask, sizeof mk); u32 en = g->en; memset(g->mask, 0, sizeof g->mask); g->en |= E_STENCIL; u32 wm = g->st[0].wm;
    for (int b = -1; b < 8; b++) { for (int k = 0; k < 2; k++) { g->st[k].func = 0x207; g->st[k].rm = ~0u; g->st[k].ref = b < 0 ? 0 : 255; g->st[k].wm = b < 0 ? wm : wm & 1u << b; g->st[k].sf = g->st[k].zf = g->st[k].zp = 0x1E01; } if (!(g->st[0].wm & 255)) continue; float k = b < 0 ? 256.0f : (float)(1 << b); uni_set(g, g->psten, uni_named(g->psten, "k"), 1, &k, GB_FLOAT, 1, 1, false); quad(g, g->psten, t, x, y, X, Y, z, E_DEPTH | E_ALPHA | E_BLEND | E_LOGIC); }
    memcpy(g->st, st, sizeof st); memcpy(g->mask, mk, sizeof mk); g->en = en;
}
static bool px_token(GL *g, float tok) { if (g->rmode == 0x1C01) { SV v; rpos_sv(g, &v); fb_put(g, tok); fb_vert(g, &v); } return g->rmode != 0x1C00; }

// ======== lệnh có ảnh, ghi được vào display list: ảnh chép lại lúc ghi, xếp sát ========
static void replay(Cpu *c, u64 (*fn)(Cpu *, GL *)) { GL *g = cur; int un[8]; Buf *b = g->bind[4]; unpack_tight(g, un); g->bind[4] = NULL; if (g->in) err(g, 0x502); else fn(c, g); g->bind[4] = b; memcpy(g->unpack, un, sizeof un); }
static bool rec_px(GL *g, Cpu *c, ApiFn fn, int pa, i32 w, i32 h, u32 fm, u32 ty, u64 px) { // true: chỉ ghi, không chạy
    if (!g->list || g->ldepth) return false; const u8 *s = px || g->bind[4] ? src_ptr(g, px) : NULL; bool bits = ty == 0x1A00; int ps = bits ? 1 : fm == 0x1900 || fm == 0x1901 ? gl_px_size(0x1903, ty) : gl_px_size(fm, ty); u64 al = (u64)g->unpack[0], tr = bits ? ((u64)MAX(w, 0) + 7) / 8 : (u64)MAX(w, 0) * (u64)ps, n = w > 0 && h > 0 && s ? tr * (u64)h : 0;
    Node *q = node(g, fn, n); if (!q) { err(g, 0x505); return true; } for (int k = 0; k < 11; k++) q->a[k] = arg(c, k); for (int k = 0; k < 4; k++) memcpy(&q->x[k], &c->x[k], 8); if (n) q->parg = pa; else q->a[pa] = 0;
    if (n && bits) { for (u32 y = 0; y < (u32)h; y++) { const u8 *r = bits_row(g, s, (u32)w, y); for (u32 x = 0; x < (u32)w; x++) if (bits_at(g, r, x + (u32)g->unpack[3])) q->blob[y * tr + x / 8] |= (u8)(0x80 >> (x & 7)); } }
    else if (n) { u64 r = (u64)(g->unpack[1] ? g->unpack[1] : w) * (u64)ps; r = (r + al - 1) / al * al; for (u64 y = 0; y < (u64)h; y++) memcpy(q->blob + y * tr, s + ((u64)g->unpack[2] + y) * r + (u64)g->unpack[3] * (u64)ps, tr); } return g->lmode == 0x1300;
}
#define PIXCMD(n, pa, w, h, fm, ty) static u64 x_##n(Cpu *c, GL *g); static u64 r_##n(Cpu *c) { replay(c, x_##n); return 0; } G(n) { if (rec_px(g, c, r_##n, pa, w, h, fm, ty, arg(c, pa))) return 0; return x_##n(c, g); } static u64 x_##n(Cpu *c, GL *g)
PIXCMD(glDrawPixels, 4, I32(0), I32(1), U32(2), U32(3)) {
    i32 w = I32(0), h = I32(1); u32 fm = U32(2), ty = U32(3); CHK(w >= 0 && h >= 0, 0x501) bool idx = fm == 0x1900 || fm == 0x1901; CHK(px_type_ok(idx ? 0x1900 : fm, ty) && fm != 0x84F9, 0x500) if (!g->leg.rok || !w || !h || px_token(g, 0x705)) return 0; const u8 *s = src_ptr(g, arg(c, 4)); if (!s) return 0;
    if (!idx && fm != 0x1902 && !g->xf) { px_draw(g, fm, (u32)w, (u32)h, NULL, s, fm, ty); return 0; } float *p = px_float(g, fm, ty, (u32)w, (u32)h, 1, s); if (p) px_draw(g, fm, (u32)w, (u32)h, p, NULL, 0, 0); free(p); return 0;
}
PIXCMD(glBitmap, 6, I32(0), I32(1), 0x1900, 0x1A00) { // mỗi đoạn bit 1 liền nhau thành một hình chữ nhật: không phải dựng ảnh cho từng chữ
    i32 w = I32(0), h = I32(1); Leg *l = &g->leg; CHK(w >= 0 && h >= 0, 0x501) if (!l->rok) return 0; const u8 *s = arg(c, 6) || g->bind[4] ? src_ptr(g, arg(c, 6)) : NULL;
    if (w && h && s && !px_token(g, 0x704) && fb_size(g) && g->vp[2] != 0 && g->vp[3] != 0) {
        float x0 = floorf(l->rwin[0] - argf(c, 2)), y0 = floorf(l->rwin[1] - argf(c, 3)), sx = 2 / g->vp[2], sy = 2 / g->vp[3]; SV v; rpos_sv(g, &v); g->sbn = 0; soft_kind(g, 4, true);
        for (i32 y = 0; y < h; y++) { const u8 *r = bits_row(g, s, (u32)w, (u32)y); u32 k = (u32)g->unpack[3]; for (i32 x = 0; x < w;) { if (!bits_at(g, r, (u32)x + k)) { x++; continue; } i32 e = x; while (e < w && bits_at(g, r, (u32)e + k)) e++;
            static const u8 ix[] = { 0, 1, 3, 0, 3, 2 }; SV q[4]; for (int j = 0; j < 4; j++) { q[j] = v; q[j].p[0] = (x0 + (float)(j & 1 ? e : x) - g->vp[0]) * sx - 1; q[j].p[1] = (y0 + (float)(y + (j >> 1)) - g->vp[1]) * sy - 1; } for (int j = 0; j < 6; j++) soft_add(g, &q[ix[j]]); x = e; } }
        soft_flush(g); g->lines_ = false;
    }
    l->rwin[0] += argf(c, 4); l->rwin[1] += argf(c, 5); return 0;
}
L(glCopyPixels) {
    i32 w = I32(2), h = I32(3), x = I32(0), y = I32(1); u32 k = U32(4); int m, l; const GlFmt *f; CHK(w >= 0 && h >= 0, 0x501) CHK(k >= 0x1800 && k <= 0x1802, 0x500) if (!g->leg.rok || !w || !h || px_token(g, 0x706)) return 0; CHK(w <= 16384 && h <= 16384, 0x501)
    GTex *s = read_tex(g, k == 0x1800 ? 0x4000 : k == 0x1801 ? 0x100 : 0x400, &m, &l, &f); CHK(s, 0x502) u32 fm = k == 0x1800 ? 0x1908 : k == 0x1801 ? 0x1902 : 0x1901; bool one = k != 0x1800; float *p = calloc((size_t)w * (size_t)h, 16); CHK(p, 0x505)
    if (grab_x(g, s, f, m, l, x, y, (u32)w, (u32)h, fm, 0x1406, (u8 *)p, (u64)w * (one ? 4 : 16))) { if (one) for (i64 i = (i64)w * h - 1; i >= 0; i--) p[i * 4] = p[i]; px_draw(g, fm, (u32)w, (u32)h, p, NULL, 0, 0); } else err(g, 0x502); free(p); return 0;
}
PIXCMD(glTexImage1D, 7, I32(3), 1, U32(5), U32(6)) { tex_image(g, 1, U32(0), I32(1), U32(2), U32(3), 1, 1, U32(4), U32(5), U32(6), arg(c, 7)); return 0; }
PIXCMD(glTexImage2D, 8, I32(3), I32(4), U32(6), U32(7)) { tex_image(g, 2, U32(0), I32(1), U32(2), U32(3), U32(4), 1, U32(5), U32(6), U32(7), arg(c, 8)); return 0; }
PIXCMD(glTexSubImage1D, 6, I32(3), 1, U32(4), U32(5)) { tex_sub(g, U32(0), I32(1), I32(2), 0, 0, U32(3), 1, 1, U32(4), U32(5), arg(c, 6)); return 0; }
PIXCMD(glTexSubImage2D, 8, I32(4), I32(5), U32(6), U32(7)) { tex_sub(g, U32(0), I32(1), I32(2), I32(3), 0, U32(4), U32(5), 1, U32(6), U32(7), arg(c, 8)); return 0; }

// ======== chế độ bảng màu: định dạng điểm ảnh của engine đều là RGBA nên chỉ giữ trạng thái ========
LI(glIndexf) { g->cidx = argf(c, 0); return 0; } LI(glIndexd) { g->cidx = (float)argd(c, 0); return 0; } LI(glIndexi) { g->cidx = (float)I32(0); return 0; } LI(glIndexs) { g->cidx = (i16)arg(c, 0); return 0; } LI(glIndexub) { g->cidx = (u8)arg(c, 0); return 0; }
LVI(glIndexfv, 0, 4) { g->cidx = *P(float, 0); return 0; } LVI(glIndexdv, 0, 8) { g->cidx = (float)*P(double, 0); return 0; } LVI(glIndexiv, 0, 4) { g->cidx = (float)*P(i32, 0); return 0; } LVI(glIndexsv, 0, 2) { g->cidx = *P(i16, 0); return 0; } LVI(glIndexubv, 0, 1) { g->cidx = *P(u8, 0); return 0; }
L(glIndexMask) { g->imask = U32(0); return 0; } L(glClearIndex) { g->iclear = argf(c, 0); return 0; }
G(glAreTexturesResident) { CHK(I32(0) >= 0, 0x501) for (int k = 0; k < I32(0); k++) CHK(nm_get(&g->sh->tex, P(u32, 1)[k]), 0x501) return 1; } // GPU điện thoại dùng chung RAM: ảnh nào cũng ở sẵn

static int getv_old(GL *g, u32 p, double *o) {
    const Leg *l = &g->leg;
#define O1(v) do { o[0] = (double)(v); return 1; } while (0)
#define OV(a, n) do { for (int k = 0; k < (n); k++) o[k] = (double)(a)[k]; return n; } while (0)
    if (p >= 0xCB0 && p <= 0xCB9) O1(MAX(g->pmap[p - 0xCB0].n, 1)); if (hint_ix(p) >= 0) O1(l->hint[hint_ix(p)]); if (cl_slot(g, p) >= 0) O1(g->vao->a[cl_slot(g, p)].on);
    static const u16 ar[][2] = { { 0x807A, A_POS }, { 0x807D, A_NORMAL }, { 0x8081, A_COLOR }, { 0x8088, A_TEX }, { 0x845A, A_SEC }, { 0x8453, A_FOG } }; // ba tên liền nhau: SIZE, TYPE, STRIDE. NORMAL và FOG không có SIZE
    for (int k = 0; k < 6; k++) if (p - ar[k][0] < 3) { const Arr *a = &g->vao->a[ar[k][1] + (k == 3 ? g->cact : 0)]; u32 j = p - ar[k][0]; if (j == 0 && (k == 1 || k == 5)) break; if (!j) O1(a->size ? a->size : k == 4 ? 3 : 4); if (j == 1) O1(a->type ? a->type : 0x1406); O1(a->stride); }
    if (p >= 0x8896 && p <= 0x889D) { static const u8 k[] = { A_POS, A_NORMAL, A_COLOR, 0, A_TEX, 0, A_SEC, A_FOG }; const Arr *a = &g->vao->a[k[p - 0x8896] + (p == 0x889A ? g->cact : 0)]; O1(a->buf ? a->buf->name : 0); }
    switch (p) {
    case 0xB01: O1(g->cidx); case 0xB05: O1(1); case 0xB04: OV(l->rcol, 4); case 0xB06: OV(l->rtex[g->act & 7], 4); case 0xB07: OV(l->rwin, 4); case 0xB08: O1(l->rok); case 0xB09: O1(l->rdist); case 0xB43: O1(g->cur[A_EDGE][0]);
    case 0xB25: O1(l->lstip); case 0xB26: O1(l->lrep); case 0xB30: O1(g->list ? g->lmode : 0); case 0xB40: o[0] = g->pmode; o[1] = l->pmb; return 2; case 0xB51: O1(g->lview); case 0xB52: O1(g->ltwo); case 0x81F8: O1(g->lsep); case 0xB55: O1(g->cmat_f); case 0xB56: O1(g->cmat_m); case 0xB61: O1(0);
    case 0xBB0: O1(g->npush); case 0xBB1: O1(g->ncpush); case 0xBF0: O1(g->lop); case 0xC00: O1(0); case 0xC20: O1(g->iclear); case 0xC21: O1(g->imask); case 0xC40: O1(g->rmode);
    case 0xD10: O1(l->mapc); case 0xD11: O1(l->maps); case 0xD12: O1(l->ish); case 0xD13: O1(l->iof); case 0xD14: case 0xD18: case 0xD1A: case 0xD1C: O1(l->ps[p == 0xD14 ? 0 : (p - 0xD16) / 2]); case 0xD15: case 0xD19: case 0xD1B: case 0xD1D: O1(l->pb[p == 0xD15 ? 0 : (p - 0xD17) / 2]); case 0xD16: O1(l->zx); case 0xD17: O1(l->zy); case 0xD1E: O1(l->zs); case 0xD1F: O1(l->zb);
    case 0xD30: O1(32); case 0xD34: O1(65536); case 0xD37: O1(64); case 0xD51: O1(0); case 0xD70: O1(g->names); case 0xDF1: O1(g->fbk_n); case 0xDF2: O1(g->fbk_ty); case 0xDF4: O1(g->sel_n);
    case 0xDD0: case 0xDD2: { int n = p == 0xDD2 ? 2 : 1; for (int k = 0; k < n; k++) { const double *v = g->grid[n - 1][k]; o[k * 2] = v[0]; o[k * 2 + 1] = v[0] + v[1] * MAX(g->gseg[n - 1][k], 1); } return n * 2; } case 0xDD1: O1(MAX(g->gseg[0][0], 1)); case 0xDD3: o[0] = MAX(g->gseg[1][0], 1); o[1] = MAX(g->gseg[1][1], 1); return 2;
    case 0x8085: O1(g->index_type ? g->index_type : 0x1406); case 0x8086: O1(g->index_stride); case 0x808C: O1(g->vao->a[A_EDGE].stride);
    case 0xCF0: O1(g->unpack[7]); case 0xCF1: O1(g->unpack[6]); case 0x806D: O1(g->unpack[5]); case 0x806E: O1(g->unpack[4]); case 0xD00: O1(g->pack[7]); case 0xD01: O1(g->pack[6]); case 0x806B: O1(g->pack[5]); case 0x806C: O1(g->pack[4]);
    default: return 0; }
}

static u64 env_get(Cpu *c, GL *g, int kind) { // glGetTexEnv{f,i}v
    const Env *e = &g->env[g->act & 7]; u32 p = U32(1); CHK(U32(0) == 0x2300 || U32(0) == 0x8500 || U32(0) == 0x8861, 0x500) if (p == 0x2201) { for (int k = 0; k < 4; k++) give(c, kind, k, kind == 2 ? (double)sat(e->color[k]) * COL_INT : e->color[k]); return 0; }
    double v; if (p == 0x2200) v = e->mode; else if (p == 0x8571) v = e->crgb; else if (p == 0x8572) v = e->ca; else if (p == 0x8573) v = e->rgbs; else if (p == 0xD1C) v = e->as; else if (p >= 0x8580 && p <= 0x8582) v = e->csrc[p - 0x8580]; else if (p >= 0x8588 && p <= 0x858A) v = e->asrc[p - 0x8588]; else if (p >= 0x8590 && p <= 0x8592) v = e->cop[p - 0x8590]; else if (p >= 0x8598 && p <= 0x859A) v = e->aop[p - 0x8598]; else if (p == 0x8501 || p == 0x8862) v = 0; else { err(g, 0x500); return 0; } give(c, kind, 0, v); return 0;
}
G(glGetTexEnvfv) { return env_get(c, g, 1); } G(glGetTexEnviv) { return env_get(c, g, 2); }
G(glDebugMessageCallback) { return 0; } G(glDebugMessageControl) { return 0; } G(glObjectLabel) { return 0; } GI(glLockArraysEXT) { return 0; } GI(glUnlockArraysEXT) { return 0; }
