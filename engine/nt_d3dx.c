// d3dx9_24..43, d3dx10_33..43, d3dx11_42..43 của engine: toán, ảnh, shader, effect, sprite, chữ, lưới khối cơ bản.
// Mọi số phiên bản DLL dùng chung một mã; đối tượng Direct3D của chương trình được gọi qua bảng hàm COM của chính nó.
#include "d3d.h"
#pragma GCC diagnostic ignored "-Wmisleading-indentation" // nhiều câu ngắn chung dòng
#include <ctype.h>
#include <stddef.h>
#include <math.h>
#include <stdarg.h>
#include <strings.h>

#define COUNT(a) ((int)(sizeof(a) / sizeof *(a)))
#define F(n) static u64 n(Cpu *c)
#define INVALIDCALL 0x8876086Cu
#define NOTAVAIL    0x8876086Au
#define INVALIDDATA 0x88760b59u // D3DXERR_INVALIDDATA
#define FCC(a, b, c, d) ((u32)(a) | (u32)(b) << 8 | (u32)(c) << 16 | (u32)(d) << 24)
#define PI_F 3.14159265358979f
u32 hlsl_compile9(const char *src, size_t len, const char *file, const void *defs, void *inc, const char *entry, const char *target, u32 flags, const char *args, void **out, size_t *size, char **msg);
u32 hlsl_preprocess(const char *src, size_t len, const char *file, const void *defs, void *inc, void **out, size_t *size, char **msg);
u8 *gui_inflate(const u8 *src, u64 n, u64 limit, u64 *out_n);
const u8 *gui_resource(u64 inst, u32 type, u64 name, bool wide, u32 *size);

#define CALL(o, slot, ...) com_call((void *)(o), slot, (int)(sizeof((u64[]){ __VA_ARGS__ }) / 8), (u64[]){ __VA_ARGS__ })
#define CALL0(o, slot) com_call((void *)(o), slot, 0, NULL)
static void rel(void *o) { if (o) CALL0(o, 2); }
static void addref(void *o) { if (o) CALL0(o, 1); }

// ======== toán ========
typedef struct { float x, y; } V2; typedef struct { float x, y, z; } V3; typedef struct { float x, y, z, w; } V4; typedef struct { float m[4][4]; } M4;
static M4 m_id(void) { M4 r = { { { 1, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, 0, 1, 0 }, { 0, 0, 0, 1 } } }; return r; }
static M4 m_mul(const M4 *a, const M4 *b) { M4 r; for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) r.m[i][j] = a->m[i][0] * b->m[0][j] + a->m[i][1] * b->m[1][j] + a->m[i][2] * b->m[2][j] + a->m[i][3] * b->m[3][j]; return r; }
static M4 m_t(const M4 *a) { M4 r; for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) r.m[i][j] = a->m[j][i]; return r; }
static float d3(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static V3 cross(V3 a, V3 b) { return (V3){ a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
static V3 v_sub(V3 a, V3 b) { return (V3){ a.x - b.x, a.y - b.y, a.z - b.z }; }
static V3 norm3(V3 a) { float l = sqrtf(d3(a, a)); return l > 0 ? (V3){ a.x / l, a.y / l, a.z / l } : (V3){ 0, 0, 0 }; }
static float m_det(const M4 *a, double inv[16]) { // định thức, và ma trận phụ hợp chuyển vị nếu inv khác NULL
    double m[16], o[16]; for (int i = 0; i < 16; i++) m[i] = a->m[i / 4][i % 4];
    for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) { double s[9]; int n = 0; for (int y = 0; y < 4; y++) for (int x = 0; x < 4; x++) if (y != i && x != j) s[n++] = m[y * 4 + x]; double d = s[0] * (s[4] * s[8] - s[5] * s[7]) - s[1] * (s[3] * s[8] - s[5] * s[6]) + s[2] * (s[3] * s[7] - s[4] * s[6]); o[j * 4 + i] = (i + j) & 1 ? -d : d; }
    double d = 0; for (int j = 0; j < 4; j++) d += m[j] * o[j * 4]; if (inv) memcpy(inv, o, sizeof o); return (float)d;
}
static bool m_inv(M4 *r, const M4 *a, float *det) { double o[16]; float d = m_det(a, o); if (det) *det = d; if (d == 0 || !isfinite(d)) return false; double q = 0; for (int j = 0; j < 4; j++) q += (double)a->m[0][j] * o[j * 4]; for (int i = 0; i < 16; i++) r->m[i / 4][i % 4] = (float)(o[i] / q); return true; }
static M4 m_quat(V4 q) {
    M4 r = m_id(); r.m[0][0] = 1 - 2 * (q.y * q.y + q.z * q.z); r.m[0][1] = 2 * (q.x * q.y + q.z * q.w); r.m[0][2] = 2 * (q.x * q.z - q.y * q.w); r.m[1][0] = 2 * (q.x * q.y - q.z * q.w); r.m[1][1] = 1 - 2 * (q.x * q.x + q.z * q.z); r.m[1][2] = 2 * (q.y * q.z + q.x * q.w);
    r.m[2][0] = 2 * (q.x * q.z + q.y * q.w); r.m[2][1] = 2 * (q.y * q.z - q.x * q.w); r.m[2][2] = 1 - 2 * (q.x * q.x + q.y * q.y); return r;
}
static M4 m_tr(float x, float y, float z) { M4 r = m_id(); r.m[3][0] = x; r.m[3][1] = y; r.m[3][2] = z; return r; }
static V4 xf4(V4 v, const M4 *m) { return (V4){ v.x * m->m[0][0] + v.y * m->m[1][0] + v.z * m->m[2][0] + v.w * m->m[3][0], v.x * m->m[0][1] + v.y * m->m[1][1] + v.z * m->m[2][1] + v.w * m->m[3][1], v.x * m->m[0][2] + v.y * m->m[1][2] + v.z * m->m[2][2] + v.w * m->m[3][2], v.x * m->m[0][3] + v.y * m->m[1][3] + v.z * m->m[2][3] + v.w * m->m[3][3] }; }
static V3 coord(V3 v, const M4 *m) { V4 r = xf4((V4){ v.x, v.y, v.z, 1 }, m); return (V3){ r.x / r.w, r.y / r.w, r.z / r.w }; }
static V4 q_mul(V4 a, V4 b) { return (V4){ b.w * a.x + b.x * a.w + b.y * a.z - b.z * a.y, b.w * a.y - b.x * a.z + b.y * a.w + b.z * a.x, b.w * a.z + b.x * a.y - b.y * a.x + b.z * a.w, b.w * a.w - b.x * a.x - b.y * a.y - b.z * a.z }; }
static V4 q_ypr(float y, float p, float r) { float sy = sinf(y / 2), cy = cosf(y / 2), sp = sinf(p / 2), cp = cosf(p / 2), sr = sinf(r / 2), cr = cosf(r / 2); return (V4){ cy * sp * cr + sy * cp * sr, sy * cp * cr - cy * sp * sr, cy * cp * sr - sy * sp * cr, cy * cp * cr + sy * sp * sr }; }
static V4 q_axis(V3 v, float a) { v = norm3(v); float s = sinf(a / 2); return (V4){ v.x * s, v.y * s, v.z * s, cosf(a / 2) }; }
static V4 q_slerp(V4 a, V4 b, float t) {
    float dot = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w, e = 1, x = 1 - t, y = t; if (dot < 0) { e = -1; dot = -dot; }
    if (1 - dot > 0.001f) { float th = acosf(dot > 1 ? 1 : dot); x = sinf(th * x) / sinf(th); y = sinf(th * y) / sinf(th); } y *= e; return (V4){ x * a.x + y * b.x, x * a.y + y * b.y, x * a.z + y * b.z, x * a.w + y * b.w };
}
static V4 q_mat(const M4 *m) {
    V4 q; float t = m->m[0][0] + m->m[1][1] + m->m[2][2] + 1; if (t > 1) { float s = 2 * sqrtf(t); return (V4){ (m->m[1][2] - m->m[2][1]) / s, (m->m[2][0] - m->m[0][2]) / s, (m->m[0][1] - m->m[1][0]) / s, s / 4 }; }
    int k = m->m[1][1] > m->m[0][0]; if (m->m[2][2] > m->m[k][k]) k = 2;
    if (k == 0) { float s = 2 * sqrtf(1 + m->m[0][0] - m->m[1][1] - m->m[2][2]); q = (V4){ s / 4, (m->m[0][1] + m->m[1][0]) / s, (m->m[0][2] + m->m[2][0]) / s, (m->m[1][2] - m->m[2][1]) / s }; }
    else if (k == 1) { float s = 2 * sqrtf(1 + m->m[1][1] - m->m[0][0] - m->m[2][2]); q = (V4){ (m->m[0][1] + m->m[1][0]) / s, s / 4, (m->m[1][2] + m->m[2][1]) / s, (m->m[2][0] - m->m[0][2]) / s }; }
    else { float s = 2 * sqrtf(1 + m->m[2][2] - m->m[0][0] - m->m[1][1]); q = (V4){ (m->m[0][2] + m->m[2][0]) / s, (m->m[1][2] + m->m[2][1]) / s, s / 4, (m->m[0][1] - m->m[1][0]) / s }; }
    return q;
}
static V4 q_ln(V4 q) { if (fabsf(q.w) >= 1) return (V4){ q.x, q.y, q.z, 0 }; float t = acosf(q.w), s = sinf(t), k = s != 0 ? t / s : 1; return (V4){ q.x * k, q.y * k, q.z * k, 0 }; }
static V4 q_exp(V4 q) { float n = sqrtf(q.x * q.x + q.y * q.y + q.z * q.z); if (n == 0) return (V4){ 0, 0, 0, 1 }; float s = sinf(n) / n; return (V4){ q.x * s, q.y * s, q.z * s, cosf(n) }; }
static V4 q_inv(V4 q) { float n = q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w; if (n == 0) return (V4){ 0, 0, 0, 0 }; return (V4){ -q.x / n, -q.y / n, -q.z / n, q.w / n }; }
static M4 look(V3 e, V3 at, V3 up, bool rh) { V3 z = norm3(rh ? v_sub(e, at) : v_sub(at, e)), x = norm3(cross(up, z)), y = cross(z, x); M4 r = { { { x.x, y.x, z.x, 0 }, { x.y, y.y, z.y, 0 }, { x.z, y.z, z.z, 0 }, { -d3(x, e), -d3(y, e), -d3(z, e), 1 } } }; return r; }
static M4 persp(float l, float r, float b, float t, float n, float f, bool rh) { M4 m = { 0 }; m.m[0][0] = 2 * n / (r - l); m.m[1][1] = 2 * n / (t - b); float s = rh ? 1 : -1; m.m[2][0] = s * (l + r) / (r - l); m.m[2][1] = s * (t + b) / (t - b); m.m[2][2] = rh ? f / (n - f) : f / (f - n); m.m[2][3] = rh ? -1 : 1; m.m[3][2] = rh ? n * f / (n - f) : n * f / (n - f); return m; }
static M4 ortho(float l, float r, float b, float t, float n, float f, bool rh) { M4 m = m_id(); m.m[0][0] = 2 / (r - l); m.m[1][1] = 2 / (t - b); m.m[2][2] = rh ? 1 / (n - f) : 1 / (f - n); m.m[3][0] = (l + r) / (l - r); m.m[3][1] = (t + b) / (b - t); m.m[3][2] = n / (n - f); return m; }
#define OUTM(e) do { M4 r_ = e; *P(M4, 0) = r_; return arg(c, 0); } while (0)
F(x_det) { return retf(c, m_det(P(M4, 0), NULL)); }
F(x_mt) { OUTM(m_t(P(M4, 1))); }
F(x_mm) { OUTM(m_mul(P(M4, 1), P(M4, 2))); }
F(x_mmt) { M4 r = m_mul(P(M4, 1), P(M4, 2)); OUTM(m_t(&r)); }
F(x_minv) { M4 r; if (!m_inv(&r, P(M4, 2), P(float, 1))) return 0; *P(M4, 0) = r; return arg(c, 0); }
F(x_mscale) { M4 r = m_id(); r.m[0][0] = argf(c, 1); r.m[1][1] = argf(c, 2); r.m[2][2] = argf(c, 3); OUTM(r); }
F(x_mtrans) { OUTM(m_tr(argf(c, 1), argf(c, 2), argf(c, 3))); }
F(x_rx) { float s = sinf(argf(c, 1)), k = cosf(argf(c, 1)); M4 r = m_id(); r.m[1][1] = r.m[2][2] = k; r.m[1][2] = s; r.m[2][1] = -s; OUTM(r); }
F(x_ry) { float s = sinf(argf(c, 1)), k = cosf(argf(c, 1)); M4 r = m_id(); r.m[0][0] = r.m[2][2] = k; r.m[0][2] = -s; r.m[2][0] = s; OUTM(r); }
F(x_rz) { float s = sinf(argf(c, 1)), k = cosf(argf(c, 1)); M4 r = m_id(); r.m[0][0] = r.m[1][1] = k; r.m[0][1] = s; r.m[1][0] = -s; OUTM(r); }
F(x_raxis) { V3 v = norm3(*P(V3, 1)); float a = argf(c, 2), s = sinf(a), k = cosf(a), q = 1 - k; M4 r = { { { q * v.x * v.x + k, q * v.x * v.y + s * v.z, q * v.x * v.z - s * v.y, 0 }, { q * v.y * v.x - s * v.z, q * v.y * v.y + k, q * v.y * v.z + s * v.x, 0 }, { q * v.z * v.x + s * v.y, q * v.z * v.y - s * v.x, q * v.z * v.z + k, 0 }, { 0, 0, 0, 1 } } }; OUTM(r); }
F(x_rquat) { OUTM(m_quat(*P(V4, 1))); }
F(x_rypr) { OUTM(m_quat(q_ypr(argf(c, 1), argf(c, 2), argf(c, 3)))); }
static M4 m_scl(V3 s) { M4 r = m_id(); r.m[0][0] = s.x; r.m[1][1] = s.y; r.m[2][2] = s.z; return r; }
static void acc(M4 *m, M4 b) { *m = m_mul(m, &b); }
F(x_mtransf) { // Msc-1 Msr-1 Ms Msr Msc Mrc-1 Mr Mrc Mt
    const V3 *sc = P(V3, 1), *s = P(V3, 3), *rc = P(V3, 4), *t = P(V3, 6); const V4 *sr = P(V4, 2), *q = P(V4, 5); M4 r = m_id();
    if (sc) acc(&r, m_tr(-sc->x, -sc->y, -sc->z)); if (sr) acc(&r, m_quat(q_inv(*sr))); if (s) acc(&r, m_scl(*s)); if (sr) acc(&r, m_quat(*sr)); if (sc) acc(&r, m_tr(sc->x, sc->y, sc->z));
    if (rc) acc(&r, m_tr(-rc->x, -rc->y, -rc->z)); if (q) acc(&r, m_quat(*q)); if (rc) acc(&r, m_tr(rc->x, rc->y, rc->z)); if (t) acc(&r, m_tr(t->x, t->y, t->z)); OUTM(r);
}
F(x_mtransf2) { const V2 *sc = P(V2, 1), *s = P(V2, 3), *rc = P(V2, 4), *t = P(V2, 6); float sr = argf(c, 2), a = argf(c, 5); V3 z = { 0, 0, 1 }; M4 r = m_id(); if (sc) acc(&r, m_tr(-sc->x, -sc->y, 0)); if (s) { acc(&r, m_quat(q_axis(z, -sr))); acc(&r, m_scl((V3){ s->x, s->y, 1 })); acc(&r, m_quat(q_axis(z, sr))); } if (sc) acc(&r, m_tr(sc->x, sc->y, 0)); if (rc) acc(&r, m_tr(-rc->x, -rc->y, 0)); acc(&r, m_quat(q_axis(z, a))); if (rc) acc(&r, m_tr(rc->x, rc->y, 0)); if (t) acc(&r, m_tr(t->x, t->y, 0)); OUTM(r); }
F(x_maff) { float s = argf(c, 1); const V3 *rc = P(V3, 2), *t = P(V3, 4); const V4 *q = P(V4, 3); M4 r = m_scl((V3){ s, s, s }); if (rc) acc(&r, m_tr(-rc->x, -rc->y, -rc->z)); if (q) acc(&r, m_quat(*q)); if (rc) acc(&r, m_tr(rc->x, rc->y, rc->z)); if (t) acc(&r, m_tr(t->x, t->y, t->z)); OUTM(r); }
F(x_maff2) { float s = argf(c, 1), a = argf(c, 3); const V2 *rc = P(V2, 2), *t = P(V2, 4); M4 r = m_scl((V3){ s, s, 1 }); if (rc) acc(&r, m_tr(-rc->x, -rc->y, 0)); acc(&r, m_quat(q_axis((V3){ 0, 0, 1 }, a))); if (rc) acc(&r, m_tr(rc->x, rc->y, 0)); if (t) acc(&r, m_tr(t->x, t->y, 0)); OUTM(r); }
F(x_lookl) { OUTM(look(*P(V3, 1), *P(V3, 2), *P(V3, 3), false)); }
F(x_lookr) { OUTM(look(*P(V3, 1), *P(V3, 2), *P(V3, 3), true)); }
#define A_(i) argf(c, i)
F(x_pl) { OUTM(persp(-A_(1) / 2, A_(1) / 2, -A_(2) / 2, A_(2) / 2, A_(3), A_(4), false)); }
F(x_pr) { OUTM(persp(-A_(1) / 2, A_(1) / 2, -A_(2) / 2, A_(2) / 2, A_(3), A_(4), true)); }
static M4 fov(float fy, float asp, float n, float f, bool rh) { M4 m = { 0 }; float y = 1 / tanf(fy / 2); m.m[0][0] = y / asp; m.m[1][1] = y; m.m[2][2] = rh ? f / (n - f) : f / (f - n); m.m[2][3] = rh ? -1 : 1; m.m[3][2] = n * f / (n - f); return m; }
F(x_pfl) { OUTM(fov(A_(1), A_(2), A_(3), A_(4), false)); }
F(x_pfr) { OUTM(fov(A_(1), A_(2), A_(3), A_(4), true)); }
F(x_pol) { OUTM(persp(A_(1), A_(2), A_(3), A_(4), A_(5), A_(6), false)); }
F(x_por) { OUTM(persp(A_(1), A_(2), A_(3), A_(4), A_(5), A_(6), true)); }
F(x_ol) { OUTM(ortho(-A_(1) / 2, A_(1) / 2, -A_(2) / 2, A_(2) / 2, A_(3), A_(4), false)); }
F(x_or) { OUTM(ortho(-A_(1) / 2, A_(1) / 2, -A_(2) / 2, A_(2) / 2, A_(3), A_(4), true)); }
F(x_ool) { OUTM(ortho(A_(1), A_(2), A_(3), A_(4), A_(5), A_(6), false)); }
F(x_oor) { OUTM(ortho(A_(1), A_(2), A_(3), A_(4), A_(5), A_(6), true)); }
static V4 pl_norm(V4 p) { float l = sqrtf(p.x * p.x + p.y * p.y + p.z * p.z); return l > 0 ? (V4){ p.x / l, p.y / l, p.z / l, p.w / l } : (V4){ 0, 0, 0, 0 }; }
F(x_shadow) { V4 l = *P(V4, 1), p = pl_norm(*P(V4, 2)); float d = p.x * l.x + p.y * l.y + p.z * l.z + p.w * l.w; const float *a = &p.x, *b = &l.x; M4 r; for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) r.m[i][j] = (i == j ? d : 0) - a[i] * b[j]; OUTM(r); }
F(x_mreflect) { V4 p = pl_norm(*P(V4, 1)); const float *a = &p.x; M4 r = m_id(); for (int i = 0; i < 4; i++) for (int j = 0; j < 3; j++) r.m[i][j] -= 2 * a[i] * a[j]; OUTM(r); }
F(x_decompose) {
    M4 m = *P(M4, 3); *P(V3, 2) = (V3){ m.m[3][0], m.m[3][1], m.m[3][2] }; V3 s; float *q = &s.x; for (int i = 0; i < 3; i++) q[i] = sqrtf(m.m[i][0] * m.m[i][0] + m.m[i][1] * m.m[i][1] + m.m[i][2] * m.m[i][2]); if (m_det(&m, NULL) < 0) s.x = s.x * 1.f; *P(V3, 0) = s; if (s.x == 0 || s.y == 0 || s.z == 0) return INVALIDCALL;
    for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) m.m[i][j] /= q[i]; *P(V4, 1) = q_mat(&m); return 0;
}
// vector: viết chung cho 2, 3, 4 thành phần
static void herm(float *o, const float *a, const float *t1, const float *b, const float *t2, float s, int n) { float s2 = s * s, s3 = s * s2, h1 = 2 * s3 - 3 * s2 + 1, h2 = s3 - 2 * s2 + s, h3 = -2 * s3 + 3 * s2, h4 = s3 - s2, r[4]; for (int i = 0; i < n; i++) r[i] = h1 * a[i] + h2 * t1[i] + h3 * b[i] + h4 * t2[i]; memcpy(o, r, 4 * (size_t)n); }
static void catm(float *o, const float *a, const float *b, const float *d, const float *e, float s, int n) { float s2 = s * s, s3 = s * s2, r[4]; for (int i = 0; i < n; i++) r[i] = 0.5f * (2 * b[i] + (d[i] - a[i]) * s + (2 * a[i] - 5 * b[i] + 4 * d[i] - e[i]) * s2 + (e[i] - 3 * d[i] + 3 * b[i] - a[i]) * s3); memcpy(o, r, 4 * (size_t)n); }
static void bary(float *o, const float *a, const float *b, const float *d, float f, float g, int n) { float r[4]; for (int i = 0; i < n; i++) r[i] = a[i] + f * (b[i] - a[i]) + g * (d[i] - a[i]); memcpy(o, r, 4 * (size_t)n); }
static void nrm(float *o, const float *a, int n) { float l = 0, r[4]; for (int i = 0; i < n; i++) l += a[i] * a[i]; l = sqrtf(l); for (int i = 0; i < n; i++) r[i] = l > 0 ? a[i] / l : 0; memcpy(o, r, 4 * (size_t)n); }
#define VEC(n) \
F(x_nrm##n) { nrm(P(float, 0), P(float, 1), n); return arg(c, 0); } \
F(x_herm##n) { herm(P(float, 0), P(float, 1), P(float, 2), P(float, 3), P(float, 4), argf(c, 5), n); return arg(c, 0); } \
F(x_catm##n) { catm(P(float, 0), P(float, 1), P(float, 2), P(float, 3), P(float, 4), argf(c, 5), n); return arg(c, 0); } \
F(x_bary##n) { bary(P(float, 0), P(float, 1), P(float, 2), P(float, 3), argf(c, 4), argf(c, 5), n); return arg(c, 0); }
VEC(2) VEC(3) VEC(4)
typedef V4 (*VFn)(const float *v, const M4 *m, int n);
static V4 t_pt(const float *v, const M4 *m, int n) { return xf4((V4){ v[0], v[1], n > 2 ? v[2] : 0, n > 3 ? v[3] : 1 }, m); }
static V4 t_crd(const float *v, const M4 *m, int n) { V4 r = t_pt(v, m, n); return (V4){ r.x / r.w, r.y / r.w, r.z / r.w, 1 }; }
static V4 t_nml(const float *v, const M4 *m, int n) { return xf4((V4){ v[0], v[1], n > 2 ? v[2] : 0, 0 }, m); }
static void one(float *o, const float *v, const M4 *m, int n, int k, VFn f) { V4 r = f(v, m, n); memcpy(o, &r, 4 * (size_t)k); }
#define XF(nm, n, k, f) F(nm) { one(P(float, 0), P(float, 1), P(M4, 2), n, k, f); return arg(c, 0); } \
F(nm##_a) { const u8 *s = P(u8, 2); u8 *d = P(u8, 0); M4 m = *P(M4, 4); for (u32 i = 0, z = U32(5); i < z; i++) one((float *)(void *)(d + (size_t)i * U32(1)), (const float *)(const void *)(s + (size_t)i * U32(3)), &m, n, k, f); return arg(c, 0); }
XF(x_t2, 2, 4, t_pt) XF(x_tc2, 2, 2, t_crd) XF(x_tn2, 2, 2, t_nml) XF(x_t3, 3, 4, t_pt) XF(x_tc3, 3, 3, t_crd) XF(x_tn3, 3, 3, t_nml) XF(x_t4, 4, 4, t_pt)
static V4 t_pl(const float *v, const M4 *m, int n) { (void)n; return xf4((V4){ v[0], v[1], v[2], v[3] }, m); }
XF(x_tpl, 4, 4, t_pl)
F(x_cross4) { const V4 *u = P(V4, 1), *v = P(V4, 2), *w = P(V4, 3); float a = v->x * w->y - v->y * w->x, b = v->x * w->z - v->z * w->x, d = v->x * w->w - v->w * w->x, e = v->y * w->z - v->z * w->y, f = v->y * w->w - v->w * w->y, g = v->z * w->w - v->w * w->z; V4 r = { u->y * g - u->z * f + u->w * e, -(u->x * g) + u->z * d - u->w * b, u->x * f - u->y * d + u->w * a, -(u->x * e) + u->y * b - u->z * a }; *P(V4, 0) = r; return arg(c, 0); }
typedef struct { u32 x, y, w, h; float n, f; } Vp;
static M4 pvw(const M4 *w, const M4 *v, const M4 *p) { M4 r = m_id(); if (w) r = m_mul(&r, w); if (v) r = m_mul(&r, v); if (p) r = m_mul(&r, p); return r; }
static V3 proj(V3 v, const Vp *vp, const M4 *m) { V3 r = coord(v, m); if (vp) { r.x = (float)vp->x + (1 + r.x) * (float)vp->w / 2; r.y = (float)vp->y + (1 - r.y) * (float)vp->h / 2; r.z = vp->n + r.z * (vp->f - vp->n); } return r; }
static V3 unproj(V3 v, const Vp *vp, const M4 *inv) { if (vp) { v.x = 2 * (v.x - (float)vp->x) / (float)vp->w - 1; v.y = 1 - 2 * (v.y - (float)vp->y) / (float)vp->h; v.z = (v.z - vp->n) / (vp->f - vp->n); } return coord(v, inv); }
F(x_proj) { M4 m = pvw(P(M4, 5), P(M4, 4), P(M4, 3)); *P(V3, 0) = proj(*P(V3, 1), P(Vp, 2), &m); return arg(c, 0); }
F(x_unproj) { M4 m = pvw(P(M4, 5), P(M4, 4), P(M4, 3)), i; if (!m_inv(&i, &m, NULL)) i = m_id(); *P(V3, 0) = unproj(*P(V3, 1), P(Vp, 2), &i); return arg(c, 0); }
F(x_proj_a) { M4 m = pvw(P(M4, 7), P(M4, 6), P(M4, 5)); for (u32 i = 0; i < U32(8); i++) *(V3 *)(void *)(P(u8, 0) + (size_t)i * U32(1)) = proj(*(V3 *)(void *)(P(u8, 2) + (size_t)i * U32(3)), P(Vp, 4), &m); return arg(c, 0); }
F(x_unproj_a) { M4 m = pvw(P(M4, 7), P(M4, 6), P(M4, 5)), q; if (!m_inv(&q, &m, NULL)) q = m_id(); for (u32 i = 0; i < U32(8); i++) *(V3 *)(void *)(P(u8, 0) + (size_t)i * U32(1)) = unproj(*(V3 *)(void *)(P(u8, 2) + (size_t)i * U32(3)), P(Vp, 4), &q); return arg(c, 0); }
#define OUTQ(e) do { V4 r_ = e; *P(V4, 0) = r_; return arg(c, 0); } while (0)
F(x_qaxisof) { V4 q = *P(V4, 0); if (P(V3, 1)) *P(V3, 1) = (V3){ q.x, q.y, q.z }; if (P(float, 2)) *P(float, 2) = 2 * acosf(q.w); return 0; }
F(x_qmat) { OUTQ(q_mat(P(M4, 1))); }
F(x_qaxis) { OUTQ(q_axis(*P(V3, 1), argf(c, 2))); }
F(x_qypr) { OUTQ(q_ypr(argf(c, 1), argf(c, 2), argf(c, 3))); }
F(x_qmul) { OUTQ(q_mul(*P(V4, 1), *P(V4, 2))); }
F(x_qinv) { OUTQ(q_inv(*P(V4, 1))); }
F(x_qln) { OUTQ(q_ln(*P(V4, 1))); }
F(x_qexp) { OUTQ(q_exp(*P(V4, 1))); }
F(x_qslerp) { OUTQ(q_slerp(*P(V4, 1), *P(V4, 2), argf(c, 3))); }
F(x_qsquad) { float t = argf(c, 5); OUTQ(q_slerp(q_slerp(*P(V4, 1), *P(V4, 4), t), q_slerp(*P(V4, 2), *P(V4, 3), t), 2 * t * (1 - t))); }
F(x_qbary) { float f = argf(c, 4), g = argf(c, 5), s = f + g; if (s == 0) OUTQ(*P(V4, 1)); OUTQ(q_slerp(q_slerp(*P(V4, 1), *P(V4, 2), s), q_slerp(*P(V4, 1), *P(V4, 3), s), g / s)); }
static V4 q_near(V4 a, V4 b) { float p = 0, m = 0; for (int i = 0; i < 4; i++) { float x = (&a.x)[i], y = (&b.x)[i]; p += (x + y) * (x + y); m += (x - y) * (x - y); } return p < m ? (V4){ -b.x, -b.y, -b.z, -b.w } : b; }
static V4 q_inner(V4 q, V4 prev, V4 next) { V4 i = q_inv(q), a = q_ln(q_mul(i, next)), b = q_ln(q_mul(i, prev)); V4 s = { -(a.x + b.x) / 4, -(a.y + b.y) / 4, -(a.z + b.z) / 4, -(a.w + b.w) / 4 }; return q_mul(q, q_exp(s)); }
F(x_qsetup) { V4 q1 = *P(V4, 4), q0 = q_near(q1, *P(V4, 3)), q2 = q_near(q1, *P(V4, 5)), q3 = q_near(q2, *P(V4, 6)); V4 a = q_inner(q1, q0, q2), b = q_inner(q2, q1, q3); *P(V4, 0) = a; *P(V4, 1) = b; *P(V4, 2) = q2; return 0; }
F(x_plnorm) { OUTQ(pl_norm(*P(V4, 1))); }
F(x_plline) { V4 p = *P(V4, 1); V3 a = *P(V3, 2), b = *P(V3, 3), d = v_sub(b, a), n = { p.x, p.y, p.z }; float k = d3(n, d); if (k == 0) return 0; float t = (p.w + d3(n, a)) / k; *P(V3, 0) = (V3){ a.x - t * d.x, a.y - t * d.y, a.z - t * d.z }; return arg(c, 0); }
F(x_plpn) { V3 p = *P(V3, 1), n = *P(V3, 2); OUTQ(((V4){ n.x, n.y, n.z, -d3(p, n) })); }
F(x_plpts) { V3 a = *P(V3, 1), n = norm3(cross(v_sub(*P(V3, 2), a), v_sub(*P(V3, 3), a))); OUTQ(((V4){ n.x, n.y, n.z, -d3(a, n) })); }
F(x_csat) { V4 k = *P(V4, 1); float s = argf(c, 2), g = k.x * 0.2125f + k.y * 0.7154f + k.z * 0.0721f; OUTQ(((V4){ g + s * (k.x - g), g + s * (k.y - g), g + s * (k.z - g), k.w })); }
F(x_ccon) { V4 k = *P(V4, 1); float s = argf(c, 2); OUTQ(((V4){ 0.5f + s * (k.x - 0.5f), 0.5f + s * (k.y - 0.5f), 0.5f + s * (k.z - 0.5f), k.w })); }
F(x_fresnel) { float k = argf(c, 0), r = argf(c, 1), g = sqrtf(r * r - 1 + k * k), a = g + k, d = g - k; return retf(c, d * d * ((k * a - 1) * (k * a - 1) / ((k * d + 1) * (k * d + 1)) + 1) / (2 * a * a)); }
static u16 f2half(float f) { u32 u; memcpy(&u, &f, 4); u32 s = u >> 16 & 0x8000, e = u >> 23 & 255, m = u & 0x7fffff; if (e == 255) return (u16)(s | 0x7fff); int x = (int)e - 112; if (x > 30) return (u16)(s | 0x7fff); if (x <= 0) { if (x < -10) return (u16)s; m |= 0x800000; u32 sh = (u32)(14 - x), v = m >> sh, r = m & ((1u << sh) - 1), h = 1u << (sh - 1); if (r > h || (r == h && v & 1)) v++; return (u16)(s | v); } u32 v = (u32)x << 10 | m >> 13, r = m & 0x1fff; if (r > 0x1000 || (r == 0x1000 && v & 1)) v++; return (u16)(s | v); }
static float half2f(u16 h) { u32 s = (u32)(h & 0x8000) << 16, e = h >> 10 & 31, m = h & 1023, u; if (!e) { float f = (float)m * 0x1p-24f; return s ? -f : f; } u = s | (e + 112) << 23 | m << 13; float f; memcpy(&f, &u, 4); return f; } // D3DX coi mũ 31 là số thường
F(x_f2h) { for (u32 i = 0; i < U32(2); i++) P(u16, 0)[i] = f2half(P(float, 1)[i]); return arg(c, 0); }
F(x_h2f) { for (u32 i = 0; i < U32(2); i++) P(float, 0)[i] = half2f(P(u16, 1)[i]); return arg(c, 0); }
F(x_shadd) { int n = I32(1) * I32(1); if (n > 36) return 0; for (int i = 0; i < n; i++) P(float, 0)[i] = P(float, 2)[i] + P(float, 3)[i]; return arg(c, 0); }
F(x_shscale) { int n = I32(1) * I32(1); if (n > 36) return 0; float s = argf(c, 3); for (int i = 0; i < n; i++) P(float, 0)[i] = P(float, 2)[i] * s; return arg(c, 0); }
F(x_shdot) { int n = I32(0) * I32(0); float s = 0; if (n <= 36) for (int i = 0; i < n; i++) s += P(float, 1)[i] * P(float, 2)[i]; return retf(c, s); }
// ---- ngăn xếp ma trận ----
typedef struct { u64 vt; _Atomic int ref; int top, cap; M4 *m; } Stk;
F(sk_qi) { void **o = P(void *, 2); if (!o) return E_INVALIDARG; Stk *s = P(Stk, 0); s->ref++; *o = s; return 0; }
F(sk_add) { return (u32)++P(Stk, 0)->ref; }
F(sk_rel) { Stk *s = P(Stk, 0); int k = --s->ref; if (!k) { free(s->m); free(s); } return (u32)k; }
#define TOP (P(Stk, 0)->m[P(Stk, 0)->top])
F(sk_pop) { Stk *s = P(Stk, 0); if (s->top) s->top--; return 0; }
F(sk_push) { Stk *s = P(Stk, 0); if (s->top + 1 >= s->cap) { M4 *n = realloc(s->m, sizeof(M4) * (size_t)s->cap * 2); if (!n) return E_OUTOFMEMORY; s->m = n; s->cap *= 2; } s->m[s->top + 1] = s->m[s->top]; s->top++; return 0; }
F(sk_id) { TOP = m_id(); return 0; }
F(sk_load) { TOP = *P(M4, 1); return 0; }
F(sk_mul) { TOP = m_mul(&TOP, P(M4, 1)); return 0; }
F(sk_mull) { TOP = m_mul(P(M4, 1), &TOP); return 0; }
#define STK2(n, e) F(sk_##n) { M4 q = e; TOP = m_mul(&TOP, &q); return 0; } F(sk_##n##l) { M4 q = e; TOP = m_mul(&q, &TOP); return 0; }
STK2(axis, m_quat(q_axis(*P(V3, 1), argf(c, 2)))) STK2(ypr, m_quat(q_ypr(argf(c, 1), argf(c, 2), argf(c, 3)))) STK2(scl, m_scl((V3){ argf(c, 1), argf(c, 2), argf(c, 3) })) STK2(trn, m_tr(argf(c, 1), argf(c, 2), argf(c, 3)))
F(sk_top) { return (u64)&TOP; }
F(x_stack) { void **o = P(void *, 1); if (!o) return INVALIDCALL; Stk *s = calloc(1, sizeof *s); if (s) s->m = malloc(sizeof(M4) * 32); if (!s || !s->m) { free(s); return E_OUTOFMEMORY; } static const ApiFn f[] = { sk_qi, sk_add, sk_rel, sk_pop, sk_push, sk_id, sk_load, sk_mul, sk_mull, sk_axis, sk_axisl, sk_ypr, sk_yprl, sk_scl, sk_scll, sk_trn, sk_trnl, sk_top }; s->vt = com_vtable("ID3DXMatrixStack", f, COUNT(f)); s->ref = 1; s->cap = 32; s->m[0] = m_id(); *o = s; return 0; }

// ======== bộ đệm, chữ ========
typedef struct { u64 vt; _Atomic int ref; u8 *p; size_t n; } Bufo;
F(bf_qi) { void **o = P(void *, 2); if (!o) return E_INVALIDARG; Bufo *b = P(Bufo, 0); b->ref++; *o = b; return 0; }
F(bf_add) { return (u32)++P(Bufo, 0)->ref; }
F(bf_rel) { Bufo *b = P(Bufo, 0); int k = --b->ref; if (!k) { free(b->p); free(b); } return (u32)k; }
F(bf_ptr) { return (u64)P(Bufo, 0)->p; }
F(bf_len) { return P(Bufo, 0)->n; }
static void *buf_new(void *p, size_t n) { static const ApiFn f[] = { bf_qi, bf_add, bf_rel, bf_ptr, bf_len }; Bufo *b = calloc(1, sizeof *b); if (!b || !p) { free(b); free(p); return NULL; } b->vt = com_vtable("ID3DXBuffer", f, 5); b->ref = 1; b->p = p; b->n = n; return b; } // giữ luôn p
extern const size_t dx_buffer_at; const size_t dx_buffer_at = offsetof(Bufo, p);
void *dx_buffer(u32 n, u8 **at); void *dx_buffer(u32 n, u8 **at) { Bufo *b = buf_new(calloc(1, (size_t)n + 8), n); if (at) *at = b ? b->p : NULL; return b; } // nt_d3dx_mesh.c dùng
F(x_buffer) { void **o = P(void *, 1); if (!o || U32(0) > 1u << 30) return INVALIDCALL; *o = buf_new(calloc(1, (size_t)U32(0) + 8), U32(0)); return *o ? 0 : E_OUTOFMEMORY; }
static void set_blob(void **o, void *p, size_t n) { if (o) *o = p ? buf_new(p, n) : NULL; else free(p); }
static u8 *file_all(u64 name, bool wide, size_t *n, char *win, size_t cap) { // đọc cả tệp; win: đường dẫn UTF-8
    char w[2048], h[4096]; if (!name) return NULL; if (wide) w2a((const u16 *)name, -1, w, sizeof w); else snprintf(w, sizeof w, "%s", (const char *)name);
    if (win) snprintf(win, cap, "%s", w); if (!path_host(w, h, sizeof h)) return NULL; FILE *f = fopen(h, "rb"); if (!f) return NULL;
    size_t z = 0, a = 65536; u8 *b = malloc(a + 1); while (b) { size_t k = fread(b + z, 1, a - z, f); z += k; if (z < a) break; u8 *q = realloc(b, a * 2 + 1); if (!q) { free(b); b = NULL; break; } b = q; a *= 2; } fclose(f); if (b) { b[z] = 0; *n = z; } return b;
}
#define NOFILE 0x80070002u

// ======== shader: biên dịch, bảng hằng ========
static u32 compile(const char *s, size_t n, const char *file, const void *defs, void *inc, const char *entry, const char *prof, u32 flags, void **code, void **errs, void **table);
static const u32 *find_ctab(const u32 *t, u32 fourcc, u32 *bytes) { // đoạn chú thích trong mã shader
    if (!t) return NULL; u32 maj = t[0] >> 8 & 255; for (u32 i = 1; i < 1u << 20;) { u32 w = t[i]; if ((w & 0xffff) == 0xffff) return NULL; if ((w & 0xffff) == 0xfffe) { u32 k = w >> 16 & 0x7fff; if (k && t[i + 1] == fourcc) { *bytes = (k - 1) * 4; return t + i + 2; } i += k + 1; continue; } if (maj >= 2) i += 1 + (w >> 24 & 15); else { i++; if ((w & 0xffff) == 81) i += 5; else while (t[i] >> 31) i++; } }
    return NULL;
}
typedef struct Par { const char *name, *sem; u32 cls, type, rows, cols, elems, members, bytes, flags; struct Par *kid; int nkid; bool is_struct; u32 set, reg, cnt; const void *def; u8 *val; struct Par *ann; int nann; struct Par *root; int samp; u32 idx; bool dirty, pooled; const struct Par *layout; } Par; // val: giá trị, chỉ có trong effect
enum { PC_SCALAR, PC_VECTOR, PC_MROW, PC_MCOL, PC_OBJ, PC_STRUCT }; enum { PT_VOID, PT_BOOL, PT_INT, PT_FLOAT, PT_STRING, PT_TEXTURE, PT_SAMPLER = 10, PT_SAMPLERC = 14, PT_PS, PT_VS };
typedef struct Ctab { u64 vt; _Atomic int ref; u8 *raw; u32 len; Par *par; int n; u32 ver; const char *creator; } Ctab;
static u32 rd4(const Ctab *t, u64 at) { u32 v = 0; if (at + 4 <= t->len) memcpy(&v, t->raw + at, 4); return v; }
static const char *rds(const Ctab *t, u32 at) { return at < t->len && memchr(t->raw + at, 0, t->len - at) ? (const char *)t->raw + at : ""; }
static u32 regs_of(const Par *p) { return p->cls == PC_MROW ? p->rows : p->cls == PC_MCOL ? p->cols : p->cls == PC_STRUCT ? 0 : 1; }
static u32 par_size(const Par *p) { if (p->cls == PC_STRUCT) { u32 s = 0; int per = p->elems > 1 ? p->nkid / (int)p->elems : p->nkid; if (p->elems > 1) { for (int i = 0; i < p->nkid; i++) s += p->kid[i].bytes; return s; } for (int i = 0; i < per; i++) s += p->kid[i].bytes; return s; } return (p->cls == PC_OBJ ? 8 : p->rows * p->cols * 4) * (p->elems ? p->elems : 1); }
static bool ct_node(Ctab *t, Par *p, u32 type, u32 *reg, u32 end, int deep, bool elem) { // dựng cây từ bảng kiểu; reg chạy theo thanh ghi
    if (deep > 12) return false; u32 a = rd4(t, type), b = rd4(t, type + 4), e = rd4(t, type + 8), m = rd4(t, type + 12); p->cls = a & 0xffff; p->type = a >> 16; p->rows = b & 0xffff; p->cols = b >> 16; p->elems = elem ? 1 : e & 0xffff; p->members = e >> 16; if (!p->elems) p->elems = 1; if (p->elems > 4096 || p->members > 1024) return false; p->reg = *reg;
    if (p->elems > 1) { p->kid = calloc(p->elems, sizeof(Par)); if (!p->kid) return false; p->nkid = (int)p->elems; for (u32 i = 0; i < p->elems; i++) { Par *k = &p->kid[i]; k->name = p->name; k->set = p->set; k->idx = i; if (!ct_node(t, k, type, reg, end, deep + 1, true)) return false; } }
    else if (p->cls == PC_STRUCT) { p->kid = calloc(p->members + 1, sizeof(Par)); if (!p->kid) return false; p->nkid = (int)p->members; for (u32 i = 0; i < p->members; i++) { Par *k = &p->kid[i]; k->name = rds(t, rd4(t, m + 8 * i)); k->set = p->set; if (!ct_node(t, k, rd4(t, m + 8 * i + 4), reg, end, deep + 1, false)) return false; } }
    else *reg += p->set == 3 ? 1 : p->set == 2 ? regs_of(p) : p->rows * p->cols;
    u32 r = *reg < end ? *reg : end; p->cnt = r > p->reg ? r - p->reg : 0; p->bytes = par_size(p); return true;
}
static void par_free(Par *p, int n) { for (int i = 0; i < n; i++) { par_free(p[i].kid, p[i].nkid); par_free(p[i].ann, p[i].nann); } free(p); }
static Par *par_find(Par *l, int n, const char *path) { // "a.b[2].c"
    size_t k = strcspn(path, ".["); for (int i = 0; i < n; i++) if (l[i].name && strlen(l[i].name) == k && !memcmp(l[i].name, path, k)) { Par *p = &l[i]; path += k; while (*path == '[') { int x = atoi(path + 1); if (p->elems <= 1 || x < 0 || x >= p->nkid) return x == 0 && p->elems <= 1 ? p : NULL; p = &p->kid[x]; path = strchr(path, ']'); if (!path) return NULL; path++; } if (*path == '.') return par_find(p->kid, p->nkid, path + 1); return *path ? NULL : p; }
    return NULL;
}
static bool par_in(Par *l, int n, const void *h) { for (int i = 0; i < n; i++) { if ((void *)&l[i] == h || par_in(l[i].kid, l[i].nkid, h) || par_in(l[i].ann, l[i].nann, h)) return true; } return false; }
static Par *ct_get(Ctab *t, const void *h) { return !h ? NULL : par_in(t->par, t->n, h) ? (Par *)(uintptr_t)h : (uintptr_t)h < 65536 ? NULL : par_find(t->par, t->n, h); }
static void put_regs(void *dev, u32 ver, u32 set, u32 reg, const void *v, u32 n) { if (!n || !dev) return; bool vs = ver >> 16 == 0xfffe; int slot = set == 2 ? (vs ? 94 : 109) : set == 1 ? (vs ? 96 : 111) : (vs ? 98 : 113); CALL(dev, slot, reg, (u64)v, n); }
// Ghi giá trị vào thanh ghi. kind: 1 bool, 2 int, 3 float; mỗi phần tử có stride số, ma trận theo hàng, tr: đã chuyển vị
static float num_f(const void *s, u32 i, int kind) { u32 u; memcpy(&u, (const u8 *)s + 4 * (size_t)i, 4); if (kind == 3) { float f; memcpy(&f, &u, 4); return f; } return kind == 1 ? (u ? 1.f : 0.f) : (float)(i32)u; }
static void upload(void *dev, u32 ver, const Par *p, const void *src, int kind, u32 rs, u32 total, int tr) { // rs: số cột của một hàng trong src; total: số giá trị có trong src; tr: 1 đã chuyển vị, 2 dữ liệu xếp sát theo kiểu của biến
    u32 ne = p->elems ? p->elems : 1;
    if (p->cls == PC_STRUCT || (p->elems > 1 && p->kid && p->kid[0].cls == PC_STRUCT)) { u32 at = 0; for (int i = 0; i < p->nkid; i++) { u32 k = p->kid[i].bytes / 4; if (at + k > total) break; upload(dev, ver, &p->kid[i], (const u8 *)src + at * 4, kind, p->kid[i].cols, k, 2); at += k; } return; }
    bool mat = p->cls == PC_MROW || p->cls == PC_MCOL; u32 each = mat ? (tr != 2 && rs == 4 ? 16 : p->rows * p->cols) : rs;
    if (p->set == 2) {
        float r[4 * 256]; u32 n = 0; for (u32 e = 0; e < ne && (e + 1) * each <= total + (mat ? 0 : each - 1); e++) { const u8 *s = (const u8 *)src + 4 * (size_t)e * each; u32 k = regs_of(p); for (u32 q = 0; q < k && n < 256; q++, n++) { float *d = r + n * 4; for (u32 j = 0; j < 4; j++) { u32 row = p->cls == PC_MCOL ? j : q, col = p->cls == PC_MCOL ? q : j; if (tr == 1) { u32 z = row; row = col; col = z; } bool in = mat ? (p->cls == PC_MCOL ? j < p->rows : j < p->cols) : j < p->cols; u32 at = mat ? row * rs + col : j; d[j] = in && (u64)e * each + at < total ? num_f(s, at, kind) : 0; } } }
        if (n > p->cnt) n = p->cnt; put_regs(dev, ver, 2, p->reg, r, n);
    } else if (p->set == 0) { u32 b[16], n = p->cnt < 16 ? p->cnt : 16; if (n > total) n = total; for (u32 i = 0; i < n; i++) b[i] = num_f(src, i, kind) != 0; put_regs(dev, ver, 0, p->reg, b, n); }
    else if (p->set == 1) { i32 b[64] = { 0 }; u32 n = p->cnt < 16 ? p->cnt : 16; for (u32 i = 0; i < n * 4 && i < total; i++) b[i] = (i32)num_f(src, i, kind); put_regs(dev, ver, 1, p->reg, b, n); }
}
F(ct_qi) { void **o = P(void *, 2); if (!o) return E_INVALIDARG; Ctab *t = P(Ctab, 0); t->ref++; *o = t; return 0; }
F(ct_add) { return (u32)++P(Ctab, 0)->ref; }
static void ct_del(Ctab *t) { if (t && !--t->ref) { par_free(t->par, t->n); free(t->raw); free(t); } }
F(ct_rel) { Ctab *t = P(Ctab, 0); u32 k = (u32)t->ref - 1; ct_del(t); return k; }
F(ct_ptr) { return (u64)P(Ctab, 0)->raw; }
F(ct_len) { return P(Ctab, 0)->len; }
F(ct_desc) { Ctab *t = P(Ctab, 0); struct { const char *cr; u32 ver, n; } *d = P(void, 1); if (!d) return INVALIDCALL; d->cr = t->creator; d->ver = t->ver; d->n = (u32)t->n; return 0; }
typedef struct { const char *name; u32 set, reg, cnt, cls, type, rows, cols, elems, members, bytes; const void *def; } CDesc;
F(ct_cdesc) { Par *p = ct_get(P(Ctab, 0), P(void, 1)); CDesc *d = P(CDesc, 2); if (!p) return INVALIDCALL; if (d) *d = (CDesc){ p->name, p->set, p->reg, p->cnt, p->cls, p->type, p->rows, p->cols, p->elems, p->members, p->bytes, p->def }; if (P(u32, 3)) *P(u32, 3) = 1; return 0; }
F(ct_samp) { Par *p = ct_get(P(Ctab, 0), P(void, 1)); return p && p->set == 3 ? p->reg : ~0u; }
F(ct_const) { Ctab *t = P(Ctab, 0); Par *p = ct_get(t, P(void, 1)); u32 i = U32(2); if (!P(void, 1)) return (u64)(i < (u32)t->n ? &t->par[i] : NULL); return (u64)(p && i < (u32)p->nkid ? &p->kid[i] : NULL); }
F(ct_byname) { Ctab *t = P(Ctab, 0); Par *p = ct_get(t, P(void, 1)); if (!P(char, 2)) return 0; return (u64)(P(void, 1) ? (p ? par_find(p->kid, p->nkid, P(char, 2)) : NULL) : par_find(t->par, t->n, P(char, 2))); }
F(ct_elem) { Par *p = ct_get(P(Ctab, 0), P(void, 1)); u32 i = U32(2); return (u64)(p && p->elems > 1 && i < p->elems ? &p->kid[i] : p && !i ? p : NULL); }
F(ct_defs) { Ctab *t = P(Ctab, 0); if (!P(void, 1)) return INVALIDCALL; for (int i = 0; i < t->n; i++) if (t->par[i].def && t->par[i].set == 2) put_regs(P(void, 1), t->ver, 2, t->par[i].reg, t->par[i].def, t->par[i].cnt); return 0; }
#define CTP Ctab *t = P(Ctab, 0); void *dev = P(void, 1); Par *p = ct_get(t, P(void, 2)); if (!p || !dev) return INVALIDCALL; if (p->set == 3) return 0
F(ct_value) { CTP; if (!P(void, 3)) return INVALIDCALL; upload(dev, t->ver, p, P(void, 3), p->type == PT_BOOL ? 1 : p->type == PT_INT ? 2 : 3, p->cols, U32(4) / 4, 2); return 0; }
F(ct_bool) { CTP; u32 v = U32(3); upload(dev, t->ver, p, &v, 1, p->cols, 1, false); return 0; }
F(ct_bools) { CTP; upload(dev, t->ver, p, P(void, 3), 1, p->cols, U32(4), false); return 0; }
F(ct_int) { CTP; u32 v = U32(3); upload(dev, t->ver, p, &v, 2, p->cols, 1, false); return 0; }
F(ct_ints) { CTP; upload(dev, t->ver, p, P(void, 3), 2, p->cols, U32(4), false); return 0; }
F(ct_float) { CTP; float v = argf(c, 3); upload(dev, t->ver, p, &v, 3, p->cols, 1, false); return 0; }
F(ct_floats) { CTP; upload(dev, t->ver, p, P(void, 3), 3, p->cols, U32(4), false); return 0; }
F(ct_vec) { CTP; upload(dev, t->ver, p, P(void, 3), 3, 4, 4, false); return 0; }
F(ct_vecs) { CTP; upload(dev, t->ver, p, P(void, 3), 3, 4, U32(4) * 4, false); return 0; }
static u64 ct_mats(Cpu *c, bool many, bool ptrs, bool tr) { CTP; u32 n = many ? U32(4) : 1; if (!P(void, 3)) return INVALIDCALL; if (!ptrs) { upload(dev, t->ver, p, P(void, 3), 3, 4, n * 16, tr); return 0; } if (n > 256) n = 256; M4 *m = malloc(sizeof(M4) * (n + 1)); if (!m) return E_OUTOFMEMORY; for (u32 i = 0; i < n; i++) m[i] = *P(M4 *, 3)[i]; upload(dev, t->ver, p, m, 3, 4, n * 16, tr); free(m); return 0; }
F(ct_mat) { return ct_mats(c, false, false, false); }
F(ct_matn) { return ct_mats(c, true, false, false); }
F(ct_matp) { return ct_mats(c, true, true, false); }
F(ct_matt) { return ct_mats(c, false, false, true); }
F(ct_mattn) { return ct_mats(c, true, false, true); }
F(ct_mattp) { return ct_mats(c, true, true, true); }
static Ctab *ctab_new(const u32 *code) {
    u32 n; const u32 *raw = find_ctab(code, FCC('C', 'T', 'A', 'B'), &n); if (!raw || n < 28) return NULL; Ctab *t = calloc(1, sizeof *t); if (!t) return NULL; t->raw = malloc(n + 4); if (!t->raw) { free(t); return NULL; } memcpy(t->raw, raw, n); t->len = n; t->ref = 1; t->ver = rd4(t, 8); t->creator = rds(t, rd4(t, 4)); u32 k = rd4(t, 12), at = rd4(t, 16); if (k > 1024 || (u64)at + 20ull * k > n) k = 0; t->par = calloc(k + 1, sizeof(Par)); if (!t->par) { free(t->raw); free(t); return NULL; }
    for (u32 i = 0; i < k; i++) { Par *p = &t->par[t->n]; u32 a = at + 20 * i, sr = rd4(t, a + 4), cnt = rd4(t, a + 8) & 0xffff, def = rd4(t, a + 16), reg = sr >> 16; p->name = rds(t, rd4(t, a)); p->set = sr & 0xffff; bool ok = ct_node(t, p, rd4(t, a + 12), &reg, (sr >> 16) + cnt, 0, false); t->n++; p->reg = sr >> 16; p->cnt = cnt; if (def && (u64)def + cnt * 16ull <= n) p->def = t->raw + def; if (!ok) { par_free(p->kid, p->nkid); p->kid = NULL; p->nkid = 0; } }
    static const ApiFn f[] = { ct_qi, ct_add, ct_rel, ct_ptr, ct_len, ct_desc, ct_cdesc, ct_samp, ct_const, ct_byname, ct_elem, ct_defs, ct_value, ct_bool, ct_bools, ct_int, ct_ints, ct_float, ct_floats, ct_vec, ct_vecs, ct_mat, ct_matn, ct_matp, ct_matt, ct_mattn, ct_mattp }; t->vt = com_vtable("ID3DXConstantTable", f, COUNT(f)); return t;
}
F(x_gettable) { void **o = P(void *, 1); if (!o || !P(void, 0)) return INVALIDCALL; *o = ctab_new(P(u32, 0)); return *o ? 0 : INVALIDDATA; }
F(x_gettable_ex) { void **o = P(void *, 2); if (!o || !P(void, 0)) return INVALIDCALL; *o = ctab_new(P(u32, 0)); return *o ? 0 : INVALIDDATA; }
static u32 dx_flags(u32 f) { return (f & 8 ? 8 : 0) | (f & 4 ? 4 : 0) | (f & 1u << 14 ? 2 : 0); } // PACKMATRIX_ROWMAJOR, SKIPOPTIMIZATION
static u32 compile(const char *s, size_t n, const char *file, const void *defs, void *inc, const char *entry, const char *prof, u32 flags, void **code, void **errs, void **table) {
    if (code) *code = NULL; if (errs) *errs = NULL; if (table) *table = NULL; if (!s || !prof) return INVALIDCALL; void *b = NULL; size_t z = 0; char *m = NULL; u32 r = hlsl_compile9(s, n, file, defs, inc, entry, prof, dx_flags(flags), NULL, &b, &z, &m);
    if (m) { log_api("d3dx: %s", m); set_blob(errs, m, strlen(m) + 1); } if (r) return r == E_OUTOFMEMORY ? r : INVALIDDATA; if (table) *table = ctab_new(b); if (code) *code = buf_new(b, z); else free(b); return 0;
}
F(x_compile) { return compile(P(char, 0), U32(1), NULL, P(void, 2), P(void, 3), P(char, 4), P(char, 5), U32(6), P(void *, 7), P(void *, 8), P(void *, 9)); }
static u64 comp_file(Cpu *c, bool w) { char f[2048]; size_t n; u8 *s = file_all(arg(c, 0), w, &n, f, sizeof f); if (!s) return NOFILE; u32 r = compile((char *)s, n, f, P(void, 1), P(void, 2) ? P(void, 2) : (void *)1, P(char, 3), P(char, 4), U32(5), P(void *, 6), P(void *, 7), P(void *, 8)); free(s); return r; }
F(x_compile_fa) { return comp_file(c, false); }
F(x_compile_fw) { return comp_file(c, true); }
static u64 comp_res(Cpu *c, bool w) { u32 n; const u8 *s = gui_resource(arg(c, 0), 10, arg(c, 1), w, &n); return s ? compile((const char *)s, n, NULL, P(void, 2), P(void, 3), P(char, 4), P(char, 5), U32(6), P(void *, 7), P(void *, 8), P(void *, 9)) : INVALIDDATA; }
F(x_compile_ra) { return comp_res(c, false); }
F(x_compile_rw) { return comp_res(c, true); }
F(x_preproc) { void *b = NULL; size_t z = 0; char *m = NULL; u32 r = hlsl_preprocess(P(char, 0), U32(1), NULL, P(void, 2), P(void, 3), &b, &z, &m); if (m) set_blob(P(void *, 5), m, strlen(m) + 1); else if (P(void *, 5)) *P(void *, 5) = NULL; if (P(void *, 4)) *P(void *, 4) = NULL; if (r) return INVALIDDATA; set_blob(P(void *, 4), b, z); return 0; }
F(x_shsize) { const u32 *t = P(u32, 0); if (!t) return 0; u32 i = 1, maj = t[0] >> 8 & 255; while (i < 1u << 20) { u32 w = t[i]; if ((w & 0xffff) == 0xffff) return (i + 1) * 4; if ((w & 0xffff) == 0xfffe) i += 1 + (w >> 16 & 0x7fff); else if (maj >= 2) i += 1 + (w >> 24 & 15); else { i++; if ((w & 0xffff) == 81) i += 5; else while (t[i] >> 31) i++; } } return 0; }
F(x_shver) { return P(u32, 0) ? *P(u32, 0) : 0; }
F(x_comment) { u32 n; const u32 *p = P(u32, 0) ? find_ctab(P(u32, 0), U32(1), &n) : NULL; if (P(void *, 2)) *P(const void *, 2) = p; if (P(u32, 3)) *P(u32, 3) = p ? n : 0; return p ? 0 : 1; }
F(x_vsprof) { (void)c; return P(void, 0) ? (u64)"vs_3_0" : 0; }
F(x_psprof) { (void)c; return P(void, 0) ? (u64)"ps_3_0" : 0; }

// ---- hợp ngữ vs/ps 1.x tới 3.0 ----
typedef struct { const char *p; int line; u32 *w; int n, cap; bool ps; int maj, min; char err[256]; } As;
static void aw(As *a, u32 v) { if (a->n == a->cap) { int k = a->cap ? a->cap * 2 : 256; u32 *q = realloc(a->w, 4 * (size_t)k); if (!q) { snprintf(a->err, 256, "out of memory"); return; } a->w = q; a->cap = k; } a->w[a->n++] = v; }
static const struct { const char *n; u16 op; u8 args; } aops[] = { { "nop", 0, 0 }, { "mov", 1, 2 }, { "add", 2, 3 }, { "sub", 3, 3 }, { "mad", 4, 4 }, { "mul", 5, 3 }, { "rcp", 6, 2 }, { "rsq", 7, 2 }, { "dp3", 8, 3 }, { "dp4", 9, 3 }, { "min", 10, 3 }, { "max", 11, 3 }, { "slt", 12, 3 }, { "sge", 13, 3 }, { "exp", 14, 2 }, { "log", 15, 2 }, { "lit", 16, 2 }, { "dst", 17, 3 }, { "lrp", 18, 4 }, { "frc", 19, 2 }, { "m4x4", 20, 3 }, { "m4x3", 21, 3 }, { "m3x4", 22, 3 }, { "m3x3", 23, 3 }, { "m3x2", 24, 3 }, { "call", 25, 1 }, { "callnz", 26, 2 }, { "loop", 27, 2 }, { "ret", 28, 0 }, { "endloop", 29, 0 }, { "label", 30, 1 }, { "pow", 32, 3 }, { "crs", 33, 3 }, { "sgn", 34, 4 }, { "abs", 35, 2 }, { "nrm", 36, 2 }, { "sincos", 37, 2 }, { "rep", 38, 1 }, { "endrep", 39, 0 }, { "if", 40, 1 }, { "else", 42, 0 }, { "endif", 43, 0 }, { "break", 44, 0 }, { "mova", 46, 2 }, { "texcoord", 64, 1 }, { "texcrd", 64, 2 }, { "texkill", 65, 1 }, { "tex", 66, 1 }, { "texld", 66, 3 }, { "texbem", 67, 2 }, { "texbeml", 68, 2 }, { "texreg2ar", 69, 2 }, { "texreg2gb", 70, 2 }, { "texm3x2pad", 71, 2 }, { "texm3x2tex", 72, 2 }, { "texm3x3pad", 73, 2 }, { "texm3x3tex", 74, 2 }, { "texm3x3spec", 76, 3 }, { "texm3x3vspec", 77, 2 }, { "expp", 78, 2 }, { "logp", 79, 2 }, { "cnd", 80, 4 }, { "texreg2rgb", 82, 2 }, { "texdp3tex", 83, 2 }, { "texm3x2depth", 84, 2 }, { "texdp3", 85, 2 }, { "texm3x3", 86, 2 }, { "texdepth", 87, 1 }, { "cmp", 88, 4 }, { "bem", 89, 3 }, { "dp2add", 90, 4 }, { "dsx", 91, 2 }, { "dsy", 92, 2 }, { "texldd", 93, 5 }, { "texldl", 95, 3 }, { "breakp", 96, 1 } };
static void a_sp(As *a) { for (;;) { while (*a->p == ' ' || *a->p == '\t' || *a->p == '\r') a->p++; if (*a->p == ';' || (*a->p == '/' && a->p[1] == '/')) { while (*a->p && *a->p != '\n') a->p++; } else if (*a->p == '/' && a->p[1] == '*') { a->p += 2; while (*a->p && !(*a->p == '*' && a->p[1] == '/')) { if (*a->p == '\n') a->line++; a->p++; } if (*a->p) a->p += 2; } else return; } }
static bool a_ch(As *a, char k) { a_sp(a); if (*a->p != k) return false; a->p++; return true; }
static void a_id(As *a, char *o, size_t cap) { a_sp(a); size_t n = 0; while (isalnum((u8)*a->p) || *a->p == '_') { if (n + 1 < cap) o[n++] = (char)tolower((u8)*a->p); a->p++; } o[n] = 0; }
#define AERR(...) do { if (!a->err[0]) snprintf(a->err, 256, __VA_ARGS__); return; } while (0)
static u32 a_tok(u32 type, u32 num) { return 1u << 31 | (type & 7) << 28 | (type >> 3 & 3) << 11 | (num & 0x7ff); }
static void a_reg(As *a, const char *id, u32 *type, u32 *num) {
    static const struct { const char *n; u8 t; i8 num; } nm[] = { { "opos", 4, 0 }, { "ofog", 4, 1 }, { "opts", 4, 2 }, { "odepth", 9, 0 }, { "vpos", 17, 0 }, { "vface", 17, 1 }, { "al", 15, 0 }, { "oc", 8, -1 }, { "od", 5, -1 }, { "ot", 6, -1 }, { "o", 6, -1 }, { "r", 0, -1 }, { "v", 1, -1 }, { "c", 2, -1 }, { "a", 3, -1 }, { "t", 3, -1 }, { "i", 7, -1 }, { "s", 10, -1 }, { "b", 14, -1 }, { "l", 18, -1 }, { "p", 19, -1 } };
    for (int i = 0; i < COUNT(nm); i++) { size_t l = strlen(nm[i].n); if (strncmp(id, nm[i].n, l)) continue; if (nm[i].num >= 0 ? id[l] != 0 : !isdigit((u8)id[l]) && !(id[l] == 0 && a->p[0] == '[')) continue; *type = nm[i].t; *num = nm[i].num >= 0 ? (u32)nm[i].num : (u32)atoi(id + l); return; }
    AERR("error X2000: syntax error : unexpected token '%s'", id);
}
static u32 a_swz(As *a, bool mask) { static const char *const s[2] = { "xyzw", "rgba" }; char id[16]; a_id(a, id, sizeof id); u32 v = 0; int n = 0; for (; id[n] && n < 4; n++) { int k = -1; for (int z = 0; z < 2; z++) { const char *p = strchr(s[z], id[n]); if (p) k = (int)(p - s[z]); } if (k < 0) { snprintf(a->err, 256, "error X2001: invalid swizzle '%s'", id); return 0; } if (mask) v |= 1u << k; else for (int q = n; q < 4; q++) v = (v & ~(3u << (2 * q))) | (u32)k << (2 * q); } return v; }
static void a_opnd(As *a, bool dst, u32 dmod) {
    u32 mod = 0; bool sub1 = false; if (!dst) { if (a_ch(a, '-')) mod = 1; else if (a_ch(a, '!')) mod = 13; else if (a->ps && a->maj == 1 && (a_sp(a), a->p[0] == '1') && (a->p[1] == '-' || a->p[1] == ' ')) { a->p++; if (!a_ch(a, '-')) AERR("error X2000: syntax error"); mod = 6; sub1 = true; } } (void)sub1;
    char id[64]; a_id(a, id, sizeof id); char *u; if (a->ps || !dst || a->maj) { static const struct { const char *s; u8 v; } sm[] = { { "_bias", 2 }, { "_bx2", 4 }, { "_x2", 7 }, { "_dz", 9 }, { "_db", 9 }, { "_dw", 10 }, { "_da", 10 }, { "_abs", 11 } }; for (int i = 0; !dst && i < COUNT(sm); i++) { size_t l = strlen(sm[i].s), n = strlen(id); if (n > l && !strcmp(id + n - l, sm[i].s)) { id[n - l] = 0; mod = sm[i].v + (mod == 1); break; } } } (void)u;
    u32 type = 0, num = 0, rel = 0; a_reg(a, id, &type, &num); if (a->err[0]) return;
    if (a_ch(a, '[')) { char r[16]; do { a_sp(a); if (isdigit((u8)*a->p)) { num += (u32)strtoul(a->p, (char **)(uintptr_t)&a->p, 10); } else { a_id(a, r, sizeof r); u32 rt = 0, rn = 0; a_reg(a, r, &rt, &rn); if (a->err[0]) return; rel = a_tok(rt, rn) | 0xe4u << 16; if (a_ch(a, '.')) rel = (rel & ~0xff0000u) | a_swz(a, false) << 16; else if (rt == 3) rel &= ~0xff0000u; } } while (a_ch(a, '+')); if (!a_ch(a, ']')) AERR("error X2000: missing ']'"); }
    a_sp(a); if (!dst && !strncasecmp(a->p, "_abs", 4)) { a->p += 4; mod = mod == 1 ? 12 : 11; }
    u32 sw = dst ? 15 : 0xe4; if (a_ch(a, '.')) sw = a_swz(a, dst); aw(a, a_tok(type, num) | sw << 16 | (dst ? dmod : mod << 24) | (rel ? 1u << 13 : 0)); if (rel && a->maj >= 2) aw(a, rel);
}
static u32 a_usage(const char *s) { static const char *const u[] = { "position", "blendweight", "blendindices", "normal", "psize", "texcoord", "tangent", "binormal", "tessfactor", "positiont", "color", "fog", "depth", "sample" }; u32 best = ~0u; size_t bl = 0; for (u32 i = 0; i < 14; i++) { size_t l = strlen(u[i]); if (!strncmp(s, u[i], l) && l > bl) best = i | (u32)atoi(s + l) << 16, bl = l; } return best; }
static void a_line(As *a) {
    char id[64]; bool co = a_ch(a, '+'); a_sp(a); if (*a->p == '(') { AERR("error X2000: predicated instructions are not supported"); } a_id(a, id, sizeof id); if (!id[0]) { if (*a->p && *a->p != '\n') AERR("error X2000: syntax error : unexpected token '%c'", *a->p); return; }
    if ((!strncmp(id, "vs_", 3) || !strncmp(id, "ps_", 3)) && isdigit((u8)id[3])) { a->ps = id[0] == 'p'; a->maj = id[3] - '0'; const char *m = id + 5; a->min = *m == 'x' || *m == 'a' || *m == 'b' ? 1 : !strcmp(m, "sw") ? 255 : atoi(m); aw(a, (a->ps ? 0xffff0000u : 0xfffe0000u) | (u32)a->maj << 8 | (u32)a->min); return; }
    if (!a->maj) { if ((!strcmp(id, "vs") || !strcmp(id, "ps")) && *a->p == '.') { a->ps = id[0] == 'p'; a->maj = a->p[1] - '0'; a->min = a->p[2] == '.' ? a->p[3] - '0' : 0; a->p += 4; if (a->maj < 1 || a->maj > 3) AERR("error X2002: bad version"); aw(a, (a->ps ? 0xffff0000u : 0xfffe0000u) | (u32)a->maj << 8 | (u32)a->min); return; } AERR("error X2003: expected version"); }
    if (!strcmp(id, "def") || !strcmp(id, "defi") || !strcmp(id, "defb")) { int k = id[3]; aw(a, (k == 'i' ? 48 : k == 'b' ? 47 : 81) | (a->maj >= 2 ? (k == 'b' ? 2u : 5u) << 24 : 0)); a_opnd(a, true, 0); for (int i = 0; i < (k == 'b' ? 1 : 4); i++) { if (!a_ch(a, ',')) AERR("error X2000: missing ','"); a_sp(a); char *e; if (k == 'b') { char t[16]; a_id(a, t, 16); aw(a, !strcmp(t, "true") || atoi(t)); } else if (k == 'i') { aw(a, (u32)strtol(a->p, &e, 0)); a->p = e; } else { float f = strtof(a->p, &e); if (e == a->p) AERR("error X2000: number expected"); if (*e == 'f') e++; a->p = e; u32 u; memcpy(&u, &f, 4); aw(a, u); } } return; }
    if (!strncmp(id, "dcl", 3)) { u32 u = 0; char *q = id + 3; if (*q == '_') { q++; if (!strcmp(q, "2d")) u = 2u << 27; else if (!strcmp(q, "cube")) u = 3u << 27; else if (!strcmp(q, "volume") || !strcmp(q, "3d")) u = 4u << 27; else { u32 cent = 0; char *z = strstr(q, "_centroid"); if (z) { *z = 0; cent = 4u << 20; } u = a_usage(q); if (u == ~0u) { if (!strcmp(q, "pp") || !*q) u = 0; else AERR("error X2000: unknown usage '%s'", q); } (void)cent; } } aw(a, 31 | (a->maj >= 2 ? 2u << 24 : 0)); aw(a, 1u << 31 | u); a_opnd(a, true, 0); return; }
    u32 dm = 0, cmp = 0; char *us; while ((us = strrchr(id, '_')) && us != id) { static const struct { const char *s; u32 v; } im[] = { { "sat", 1u << 20 }, { "pp", 2u << 20 }, { "centroid", 4u << 20 }, { "x2", 1u << 24 }, { "x4", 2u << 24 }, { "x8", 3u << 24 }, { "d2", 15u << 24 }, { "d4", 14u << 24 }, { "d8", 13u << 24 } }; static const char *const cn[] = { "gt", "eq", "ge", "lt", "ne", "le" }; bool hit = false; for (int i = 0; i < COUNT(im); i++) if (!strcmp(us + 1, im[i].s)) dm |= im[i].v, hit = true; for (u32 i = 0; i < 6; i++) if (!strcmp(us + 1, cn[i])) cmp = i + 1, hit = true; if (!hit) break; *us = 0; }
    int op = -1, na = 0; u32 ctl = 0; bool nodst = false; if (cmp) { op = !strcmp(id, "if") ? 41 : !strcmp(id, "break") ? 45 : !strcmp(id, "setp") ? 94 : -1; na = op == 94 ? 3 : 2; nodst = op != 94; ctl = cmp; }
    else if (!strcmp(id, "texldp") || !strcmp(id, "texldb")) { op = 66; na = 3; ctl = id[5] == 'p' ? 1 : 2; } else for (int i = 0; i < COUNT(aops); i++) if (!strcmp(aops[i].n, id)) { op = aops[i].op; na = aops[i].args; break; }
    if (op < 0) AERR("error X2000: syntax error : unexpected token '%s'", id); if (op == 66 && a->maj == 1) na = a->min >= 4 ? 2 : 1; if (op == 37 && a->maj == 2) na = 4; if ((op >= 25 && op <= 27) || op == 30 || op == 38 || op == 40 || op == 96) nodst = true; if (op == 64 && a->maj == 1 && a->min >= 4) na = 2;
    int at = a->n; aw(a, (u32)op | ctl << 16 | (co ? 1u << 30 : 0)); for (int i = 0; i < na; i++) { if (i && !a_ch(a, ',')) AERR("error X2000: missing ','"); a_opnd(a, !i && !nodst, dm); if (a->err[0]) return; } if (a->maj >= 2 && !a->err[0]) a->w[at] |= (u32)(a->n - at - 1) << 24;
}
static u32 assemble(const char *s, size_t n, const void *defs, void *inc, void **code, void **errs) {
    if (code) *code = NULL; if (errs) *errs = NULL; if (!s) return INVALIDCALL; void *pp = NULL; size_t z = 0; char *m = NULL; char *t = calloc(1, n + 2); if (!t) return E_OUTOFMEMORY; for (size_t i = 0; i < n && s[i]; i++) t[i] = s[i]; for (char *q = t; *q; q++) if (*q == ';') while (*q && *q != '\n') *q++ = ' ';
    bool need = defs || inc || strchr(t, '#'); if (need && hlsl_preprocess(t, strlen(t), NULL, defs, inc, &pp, &z, &m)) { free(t); if (m) set_blob(errs, m, strlen(m) + 1); return INVALIDDATA; } free(m);
    As as = { .p = need ? pp : t, .line = 1 }, *a = &as; while (*a->p && !a->err[0]) { a_sp(a); if (*a->p == '\n') { a->p++; a->line++; continue; } if (*a->p == '#') { int l = 0; if (sscanf(a->p, "#line %d", &l) == 1) a->line = l - 1; while (*a->p && *a->p != '\n') a->p++; continue; } a_line(a); a_sp(a); if (!a->err[0] && *a->p && *a->p != '\n' && !(a->n == 1)) { a_sp(a); if (*a->p == '+') continue; if (isalpha((u8)*a->p)) continue; snprintf(a->err, 256, "error X2000: syntax error : unexpected token '%c'", *a->p); } }
    if (!a->err[0] && !a->n) snprintf(a->err, 256, "error X2003: empty shader"); aw(a, 0xffff); int line = a->line; free(pp); free(t);
    if (a->err[0]) { char *e = malloc(400); if (e) { int k = snprintf(e, 400, "memory(%d,1): %s\n", line, a->err); set_blob(errs, e, (size_t)k + 1); } free(a->w); return INVALIDDATA; }
    set_blob(code, a->w, (size_t)a->n * 4); return 0;
}
F(x_asm) { return assemble(P(char, 0), U32(1), P(void, 2), P(void, 3), P(void *, 5), P(void *, 6)); }
static u64 asm_file(Cpu *c, bool w) { size_t n; u8 *s = file_all(arg(c, 0), w, &n, NULL, 0); if (!s) return NOFILE; u32 r = assemble((char *)s, n, P(void, 1), P(void, 2) ? P(void, 2) : (void *)1, P(void *, 4), P(void *, 5)); free(s); return r; }
F(x_asm_fa) { return asm_file(c, false); }
F(x_asm_fw) { return asm_file(c, true); }

// ======== ảnh ========
u32 *wic_load_bgra(const void *data, size_t n, u32 *w, u32 *h) __attribute__((weak)); // nt_wic.c: PNG, JPEG, BMP, GIF, TIFF -> BGRA
enum { FM_R8G8B8 = 20, FM_A8R8G8B8 = 21, FM_X8R8G8B8, FM_R5G6B5, FM_X1R5G5B5, FM_A1R5G5B5, FM_A4R4G4B4, FM_A8 = 28, FM_X4R4G4B4 = 30, FM_A8B8G8R8 = 32, FM_X8B8G8R8, FM_L8 = 50, FM_A8L8 = 51, FM_A16F = 113, FM_A32F = 116 };
#define DXT(n) FCC('D', 'X', 'T', '0' + (n))
static bool is_bc(u32 f) { return f == DXT(1) || f == DXT(2) || f == DXT(3) || f == DXT(4) || f == DXT(5); }
static u32 fm_bytes(u32 f) { switch (f) { case 20: return 3; case 21: case 22: case 32: case 33: case 31: case 34: case 35: case 63: case 64: case 112: case 114: return 4; case 23: case 24: case 25: case 26: case 30: case 51: case 60: case 81: case 111: return 2; case 28: case 50: return 1; case 36: case 110: case 113: case 115: return 8; case 116: return 16; default: return 0; } }
static u32 fm_pitch(u32 f, u32 w) { return is_bc(f) ? (w + 3) / 4 * (f == DXT(1) ? 8 : 16) : fm_bytes(f) * w; }
static u32 fm_rows(u32 f, u32 h) { return is_bc(f) ? (h + 3) / 4 : h; }
typedef struct { u32 w, h, d, faces, mips, fmt, file; u8 *raw; size_t raw_n; u32 *px; bool cube, vol; } Img; // raw: dữ liệu DDS nguyên định dạng (trỏ vào vùng của người gọi); px: BGRA đã giải mã
static float un(u32 v, int bits) { return (float)v / (float)((1u << bits) - 1); }
static void px_get(u32 f, const u8 *p, float *o) { // một điểm -> RGBA thực
    u32 v = 0; memcpy(&v, p, fm_bytes(f) < 4 ? fm_bytes(f) : 4); o[0] = o[1] = o[2] = 0; o[3] = 1;
    switch (f) {
    case 20: case 22: case 21: o[0] = un(v >> 16 & 255, 8); o[1] = un(v >> 8 & 255, 8); o[2] = un(v & 255, 8); if (f == 21) o[3] = un(v >> 24, 8); break; case 32: case 33: o[2] = un(v >> 16 & 255, 8); o[1] = un(v >> 8 & 255, 8); o[0] = un(v & 255, 8); if (f == 32) o[3] = un(v >> 24, 8); break;
    case 23: o[0] = un(v >> 11, 5); o[1] = un(v >> 5 & 63, 6); o[2] = un(v & 31, 5); break; case 24: case 25: o[0] = un(v >> 10 & 31, 5); o[1] = un(v >> 5 & 31, 5); o[2] = un(v & 31, 5); if (f == 25) o[3] = (float)(v >> 15); break;
    case 26: case 30: o[0] = un(v >> 8 & 15, 4); o[1] = un(v >> 4 & 15, 4); o[2] = un(v & 15, 4); if (f == 26) o[3] = un(v >> 12, 4); break; case 28: o[3] = un(v, 8); break; case 50: o[0] = o[1] = o[2] = un(v, 8); break; case 51: o[0] = o[1] = o[2] = un(v & 255, 8); o[3] = un(v >> 8, 8); break;
    case 81: o[0] = o[1] = o[2] = un(v, 16); break; case 34: o[0] = un(v & 0xffff, 16); o[1] = un(v >> 16, 16); o[2] = 1; break; case 36: { u16 q[4]; memcpy(q, p, 8); for (int i = 0; i < 4; i++) o[i] = un(q[i], 16); break; }
    case 111: o[0] = half2f((u16)v); o[1] = o[2] = 1; break; case 112: o[0] = half2f((u16)v); o[1] = half2f((u16)(v >> 16)); o[2] = 1; break; case 113: { u16 q[4]; memcpy(q, p, 8); for (int i = 0; i < 4; i++) o[i] = half2f(q[i]); break; } case 114: memcpy(o, p, 4); o[1] = o[2] = 1; break; case 115: memcpy(o, p, 8); o[2] = 1; break; case 116: memcpy(o, p, 16); break;
    case 31: o[0] = un(v & 1023, 10); o[1] = un(v >> 10 & 1023, 10); o[2] = un(v >> 20 & 1023, 10); o[3] = un(v >> 30, 2); break; case 35: o[2] = un(v & 1023, 10); o[1] = un(v >> 10 & 1023, 10); o[0] = un(v >> 20 & 1023, 10); o[3] = un(v >> 30, 2); break; default: break;
    }
}
static u32 qn(float v, int bits) { float m = (float)((1u << bits) - 1); return v > 0 ? v < 1 ? (u32)(v * m + 0.5f) : (u32)m : 0; }
static void px_put(u32 f, u8 *p, const float *c) {
    u32 v = 0, n = fm_bytes(f); float l = c[0] * 0.2125f + c[1] * 0.7154f + c[2] * 0.0721f;
    switch (f) {
    case 20: case 21: case 22: v = qn(c[0], 8) << 16 | qn(c[1], 8) << 8 | qn(c[2], 8) | (f == 21 ? qn(c[3], 8) << 24 : 0xff000000u); break; case 32: case 33: v = qn(c[2], 8) << 16 | qn(c[1], 8) << 8 | qn(c[0], 8) | (f == 32 ? qn(c[3], 8) << 24 : 0xff000000u); break;
    case 23: v = qn(c[0], 5) << 11 | qn(c[1], 6) << 5 | qn(c[2], 5); break; case 24: case 25: v = qn(c[0], 5) << 10 | qn(c[1], 5) << 5 | qn(c[2], 5) | (f == 24 || c[3] >= 0.5f ? 0x8000u : 0); break; case 26: case 30: v = qn(c[0], 4) << 8 | qn(c[1], 4) << 4 | qn(c[2], 4) | (f == 30 ? 15 : qn(c[3], 4)) << 12; break;
    case 28: v = qn(c[3], 8); break; case 50: v = qn(l, 8); break; case 51: v = qn(l, 8) | qn(c[3], 8) << 8; break; case 81: v = qn(l, 16); break; case 34: v = qn(c[0], 16) | qn(c[1], 16) << 16; break; case 36: { u16 q[4]; for (int i = 0; i < 4; i++) q[i] = (u16)qn(c[i], 16); memcpy(p, q, 8); return; }
    case 111: v = f2half(c[0]); break; case 112: v = f2half(c[0]) | (u32)f2half(c[1]) << 16; break; case 113: { u16 q[4]; for (int i = 0; i < 4; i++) q[i] = f2half(c[i]); memcpy(p, q, 8); return; } case 114: memcpy(p, c, 4); return; case 115: memcpy(p, c, 8); return; case 116: memcpy(p, c, 16); return;
    case 31: v = qn(c[0], 10) | qn(c[1], 10) << 10 | qn(c[2], 10) << 20 | qn(c[3], 2) << 30; break; case 35: v = qn(c[2], 10) | qn(c[1], 10) << 10 | qn(c[0], 10) << 20 | qn(c[3], 2) << 30; break; default: return;
    }
    memcpy(p, &v, n);
}
static void bc_dec(u32 f, const u8 *b, float o[16][4]) { // một khối 4x4
    const u8 *k = f == DXT(1) ? b : b + 8; u16 a, z; memcpy(&a, k, 2); memcpy(&z, k + 2, 2); u32 ix; memcpy(&ix, k + 4, 4); float p[4][4]; px_get(23, (u8 *)&a, p[0]); px_get(23, (u8 *)&z, p[1]); bool four = f != DXT(1) || a > z;
    for (int i = 0; i < 3; i++) { p[2][i] = four ? (2 * p[0][i] + p[1][i]) / 3 : (p[0][i] + p[1][i]) / 2; p[3][i] = four ? (p[0][i] + 2 * p[1][i]) / 3 : 0; } p[2][3] = 1; p[3][3] = four ? 1 : 0; for (int i = 0; i < 16; i++) memcpy(o[i], p[ix >> (2 * i) & 3], 16);
    if (f == DXT(2) || f == DXT(3)) for (int i = 0; i < 16; i++) o[i][3] = un(b[i / 2] >> (i & 1 ? 4 : 0) & 15, 4);
    if (f == DXT(4) || f == DXT(5)) { float t[8] = { (float)b[0] / 255, (float)b[1] / 255 }; for (int i = 2; i < 8; i++) t[i] = b[0] > b[1] ? ((float)(8 - i) * t[0] + (float)(i - 1) * t[1]) / 7 : i < 6 ? ((float)(6 - i) * t[0] + (float)(i - 1) * t[1]) / 5 : i == 7; u64 q = 0; memcpy(&q, b + 2, 6); for (int i = 0; i < 16; i++) o[i][3] = t[q >> (3 * i) & 7]; }
}
static void bc_enc(u32 f, float o[16][4], u8 *b) { // nén nhanh: hai màu đầu là hai cực theo trục sáng tối
    int lo = 0, hi = 0; float ll = 9, lh = -1; bool cut = false; for (int i = 0; i < 16; i++) { if (f == DXT(1) && o[i][3] < 0.5f) { cut = true; continue; } float l = o[i][0] * 0.3f + o[i][1] * 0.59f + o[i][2] * 0.11f; if (l < ll) ll = l, lo = i; if (l > lh) lh = l, hi = i; }
    u16 a, z; px_put(23, (u8 *)&a, o[hi]); px_put(23, (u8 *)&z, o[lo]); if (cut ? a > z : a < z) { u16 t = a; a = z; z = t; } u8 *k = f == DXT(1) ? b : b + 8; memcpy(k, &a, 2); memcpy(k + 2, &z, 2); float p[4][4]; px_get(23, (u8 *)&a, p[0]); px_get(23, (u8 *)&z, p[1]); bool four = !cut && a > z; for (int i = 0; i < 3; i++) { p[2][i] = four ? (2 * p[0][i] + p[1][i]) / 3 : (p[0][i] + p[1][i]) / 2; p[3][i] = four ? (p[0][i] + 2 * p[1][i]) / 3 : 0; }
    u32 ix = 0; for (int i = 0; i < 16; i++) { int m = 0; float bd = 99; if (cut && o[i][3] < 0.5f) m = 3; else for (int j = 0; j < (four ? 4 : 3); j++) { float d = 0; for (int q = 0; q < 3; q++) d += (o[i][q] - p[j][q]) * (o[i][q] - p[j][q]); if (d < bd) bd = d, m = j; } ix |= (u32)m << (2 * i); } memcpy(k + 4, &ix, 4);
    if (f == DXT(2) || f == DXT(3)) { memset(b, 0, 8); for (int i = 0; i < 16; i++) b[i / 2] |= (u8)(qn(o[i][3], 4) << (i & 1 ? 4 : 0)); }
    if (f == DXT(4) || f == DXT(5)) { u32 mx = 0, mn = 255; for (int i = 0; i < 16; i++) { u32 v = qn(o[i][3], 8); if (v > mx) mx = v; if (v < mn) mn = v; } b[0] = (u8)mx; b[1] = (u8)mn; u64 q = 0; for (int i = 0; i < 16; i++) { int m = 0; float v = o[i][3] * 255, bd = 999; for (int j = 0; j < 8; j++) { float t = j == 0 ? (float)mx : j == 1 ? (float)mn : mx > mn ? ((float)(8 - j) * (float)mx + (float)(j - 1) * (float)mn) / 7 : (float)mx; if (fabsf(t - v) < bd) bd = fabsf(t - v), m = j; } q |= (u64)m << (3 * i); } memcpy(b + 2, &q, 6); }
}
static float *px_decode(u32 f, const u8 *p, u32 pitch, u32 w, u32 h) { // cả mặt ảnh -> RGBA thực; malloc
    if (!w || !h || (u64)w * h > 1u << 26 || (!is_bc(f) && !fm_bytes(f))) return NULL; float *o = malloc((size_t)w * h * 16); if (!o) return NULL;
    if (!is_bc(f)) { u32 b = fm_bytes(f); for (u32 y = 0; y < h; y++) for (u32 x = 0; x < w; x++) px_get(f, p + (size_t)y * pitch + (size_t)x * b, o + ((size_t)y * w + x) * 4); return o; }
    float t[16][4]; for (u32 y = 0; y < h; y += 4) for (u32 x = 0; x < w; x += 4) { bc_dec(f, p + (size_t)(y / 4) * pitch + (size_t)(x / 4) * (f == DXT(1) ? 8 : 16), t); for (u32 j = 0; j < 16; j++) if (y + j / 4 < h && x + j % 4 < w) memcpy(o + ((size_t)(y + j / 4) * w + x + j % 4) * 4, t[j], 16); } return o;
}
static void encode_px(u32 f, u8 *p, u32 pitch, u32 w, u32 h, const float *o) {
    if (!is_bc(f)) { u32 b = fm_bytes(f); for (u32 y = 0; y < h; y++) for (u32 x = 0; x < w; x++) px_put(f, p + (size_t)y * pitch + (size_t)x * b, o + ((size_t)y * w + x) * 4); return; }
    float t[16][4]; for (u32 y = 0; y < h; y += 4) for (u32 x = 0; x < w; x += 4) { for (u32 j = 0; j < 16; j++) { u32 yy = y + j / 4 < h ? y + j / 4 : h - 1, xx = x + j % 4 < w ? x + j % 4 : w - 1; memcpy(t[j], o + ((size_t)yy * w + xx) * 4, 16); } bc_enc(f, t, p + (size_t)(y / 4) * pitch + (size_t)(x / 4) * (f == DXT(1) ? 8 : 16)); }
}
static float *resize(const float *s, u32 w, u32 h, u32 W, u32 H, u32 filter) { // 1 không lọc, 2 điểm, 3 tuyến tính, 4 tam giác, 5 hộp
    float *o = calloc((size_t)W * H, 16); if (!o) return NULL; u32 k = filter & 255;
    if (k == 1) { for (u32 y = 0; y < H && y < h; y++) memcpy(o + (size_t)y * W * 4, s + (size_t)y * w * 4, (size_t)(w < W ? w : W) * 16); return o; }
    if ((k == 5 || k >= 3) && (W < w || H < h) && w % W == 0 && h % H == 0) { u32 fx = w / W, fy = h / H; for (u32 y = 0; y < H; y++) for (u32 x = 0; x < W; x++) { float *d = o + ((size_t)y * W + x) * 4; for (u32 j = 0; j < fy; j++) for (u32 i = 0; i < fx; i++) for (int q = 0; q < 4; q++) d[q] += s[((size_t)(y * fy + j) * w + x * fx + i) * 4 + (size_t)q]; for (int q = 0; q < 4; q++) d[q] /= (float)(fx * fy); } return o; }
    for (u32 y = 0; y < H; y++) for (u32 x = 0; x < W; x++) { float *d = o + ((size_t)y * W + x) * 4; if (k == 2) { memcpy(d, s + ((size_t)((u64)y * h / H) * w + (u64)x * w / W) * 4, 16); continue; } float u = ((float)x + 0.5f) * (float)w / (float)W - 0.5f, v = ((float)y + 0.5f) * (float)h / (float)H - 0.5f; int x0 = (int)floorf(u), y0 = (int)floorf(v); u -= (float)x0; v -= (float)y0; for (int q = 0; q < 4; q++) { float r[2]; for (int j = 0; j < 2; j++) { int yy = y0 + j < 0 ? 0 : y0 + j >= (int)h ? (int)h - 1 : y0 + j, xa = x0 < 0 ? 0 : x0, xb = x0 + 1 >= (int)w ? (int)w - 1 : x0 + 1; r[j] = s[((size_t)yy * w + (size_t)xa) * 4 + (size_t)q] * (1 - u) + s[((size_t)yy * w + (size_t)xb) * 4 + (size_t)q] * u; } d[q] = r[0] * (1 - v) + r[1] * v; } }
    return o;
}
static u32 g4(const u8 *p) { u32 v; memcpy(&v, p, 4); return v; }
static u32 dds_fmt(const u8 *p) { // p trỏ vào DDS_PIXELFORMAT
    u32 fl = g4(p + 4), cc4 = g4(p + 8), bits = g4(p + 12), r = g4(p + 16), g = g4(p + 20), a = g4(p + 28); (void)g; if (fl & 4) { if (cc4 == FCC('D', 'X', '1', '0')) return 0; return cc4; } bool al = fl & 1;
    if (fl & 0x40) { if (bits == 32) return r == 0xff0000 ? (al ? 21 : 22) : r == 0xff ? (al ? 32 : 33) : r == 0xffff ? 34 : r == 0x3ff ? 31 : r == 0x3ff00000 ? 35 : 0; if (bits == 24) return 20; if (bits == 16) return r == 0xf800 ? 23 : r == 0x7c00 ? (al ? 25 : 24) : r == 0xf00 ? (al ? 26 : 30) : 0; }
    if (fl & 0x20000) return bits == 8 ? 50 : bits == 16 ? (al && a == 0xff00 ? 51 : 81) : 0; if (fl & 2) return 28; if (fl & 0x80000) return bits == 16 ? 60 : bits == 32 ? 63 : 0; return 0;
}
static u32 *tga(const u8 *p, size_t n, u32 *w, u32 *h) {
    if (n < 18) return NULL; u32 idl = p[0], ty = p[2], W = p[12] | p[13] << 8, H = p[14] | p[15] << 8, bpp = p[16], cn = p[5] | p[6] << 8, cb = p[7]; bool rle = ty & 8; ty &= 7; if (!W || !H || p[1] > 1 || (ty != 1 && ty != 2 && ty != 3) || (bpp != 8 && bpp != 15 && bpp != 16 && bpp != 24 && bpp != 32) || (u64)W * H > 1u << 26) return NULL;
    size_t at = 18 + idl; const u8 *pal = p + at; if (p[1]) at += (size_t)cn * ((cb + 7) / 8); u32 b = (bpp + 7) / 8; if (at > n) return NULL; u32 *o = calloc((size_t)W * H, 4); if (!o) return NULL; u32 run = 0; bool raw = false; const u8 *px = p + at;
    #define TPX(q, z) ((z) == 1 ? 0xff000000u | (q)[0] * 0x10101u : (z) == 2 ? 0xff000000u | (u32)(((q)[1] >> 2 & 31) * 255 / 31) << 16 | (u32)((((q)[1] & 3) << 3 | (q)[0] >> 5) * 255 / 31) << 8 | (u32)(((q)[0] & 31) * 255 / 31) : (z) == 3 ? 0xff000000u | (u32)(q)[2] << 16 | (u32)(q)[1] << 8 | (q)[0] : g4(q))
    for (size_t i = 0; i < (size_t)W * H; i++) { if (rle) { if (!run) { if (at >= n) break; raw = !(p[at] & 128); run = (p[at++] & 127) + 1u; if (!raw) { px = p + at; at += b; } } run--; if (raw) { px = p + at; at += b; } } else { px = p + at; at += b; } if (at > n) break; u32 v; if (ty == 1) { u32 k = b == 2 ? (u32)(px[0] | px[1] << 8) : px[0], z = (cb + 7) / 8; v = k < cn && z ? TPX(pal + k * z, z) : 0; } else v = TPX(px, b); u32 x = (u32)(i % W), y = (u32)(i / W); if (p[17] & 16) x = W - 1 - x; if (!(p[17] & 32)) y = H - 1 - y; o[(size_t)y * W + x] = v; }
    *w = W; *h = H; return o;
}
static u32 *bmp(const u8 *p, size_t n, u32 *w, u32 *h, bool dib) { // DIB không nén, 8/16/24/32 bit
    size_t o0 = 0; u32 off; if (!dib) { if (n < 54 || p[0] != 'B' || p[1] != 'M') return NULL; off = g4(p + 10); o0 = 14; } else off = 0; const u8 *i = p + o0; if (n < o0 + 40 || g4(i) < 40) return NULL; i32 W = (i32)g4(i + 4), H = (i32)g4(i + 8); u32 bpp = i[14] | i[15] << 8, cmp = g4(i + 16), nc = g4(i + 32); bool up = H < 0; if (up) H = -H; if (W <= 0 || H <= 0 || (u64)W * (u64)H > 1u << 26 || (cmp && cmp != 3) || (bpp != 8 && bpp != 16 && bpp != 24 && bpp != 32)) return NULL;
    const u8 *pal = i + g4(i); if (bpp == 8 && !nc) nc = 256; if (dib) off = (u32)(o0 + g4(i) + (bpp == 8 ? nc * 4 : 0) + (cmp == 3 && g4(i) == 40 ? 12 : 0)); size_t row = ((size_t)W * bpp + 31) / 32 * 4; if (off + row * (size_t)H > n) return NULL; bool f565 = cmp == 3 && g4(i) >= 40 && (size_t)(i - p) + 44 <= n && g4(i + 40) == 0xf800; u32 *o = malloc((size_t)W * (size_t)H * 4); if (!o) return NULL;
    for (i32 y = 0; y < H; y++) { const u8 *s = p + off + row * (size_t)(up ? y : H - 1 - y); for (i32 x = 0; x < W; x++) { u32 v; if (bpp == 8) { u32 k = s[x]; v = k < nc && pal + k * 4 + 4 <= p + n ? g4(pal + k * 4) | 0xff000000u : 0xff000000u; } else if (bpp == 16) { u8 t[2] = { s[x * 2], s[x * 2 + 1] }; if (f565) { float q[4]; px_get(23, t, q); px_put(21, (u8 *)&v, q); } else v = TPX(t, 2); } else if (bpp == 24) v = TPX(s + x * 3, 3); else v = g4(s + x * 4) | (cmp ? 0 : 0xff000000u); o[(size_t)y * (size_t)W + (size_t)x] = v; } }
    *w = (u32)W; *h = (u32)H; return o;
}
static bool img_load(const u8 *p, size_t n, Img *m, bool info) { // info: chỉ cần kích thước
    memset(m, 0, sizeof *m); m->d = m->faces = m->mips = 1; (void)info; if (!p || n < 16) return false;
    if (n >= 128 && !memcmp(p, "DDS ", 4)) { m->h = g4(p + 12); m->w = g4(p + 16); m->mips = g4(p + 28); if (!m->mips) m->mips = 1; u32 c2 = g4(p + 112); m->cube = c2 >> 9 & 1; if (m->cube) m->faces = 6; m->vol = c2 >> 21 & 1; if (m->vol) m->d = g4(p + 24) ? g4(p + 24) : 1; m->fmt = dds_fmt(p + 76); size_t at = 128; if (!memcmp(p + 84, "DX10", 4)) { if (n < 148) return false; u32 dx = g4(p + 128); at = 148; m->fmt = dx == 28 || dx == 29 ? 32 : dx == 87 || dx == 91 ? 21 : dx == 71 || dx == 72 ? DXT(1) : dx == 74 || dx == 75 ? DXT(3) : dx == 77 || dx == 78 ? DXT(5) : dx == 10 ? 113 : dx == 2 ? 116 : dx == 61 ? 50 : 0; } m->file = 4; m->raw = (u8 *)(uintptr_t)p + at; m->raw_n = n - at; return m->w && m->h && m->w <= 16384 && m->h <= 16384 && m->mips <= 15 && m->d <= 2048 && (is_bc(m->fmt) || fm_bytes(m->fmt)); }
    m->fmt = 21; if (p[0] == 0x89 && p[1] == 'P') m->file = 3, m->fmt = n > 25 && (p[25] == 6 || p[25] == 4 || p[25] == 3) ? 21 : 22; else if (p[0] == 0xff && p[1] == 0xd8) m->file = 1, m->fmt = 22; else if (p[0] == 'B' && p[1] == 'M') { m->file = 0; m->px = bmp(p, n, &m->w, &m->h, false); m->fmt = 22; } else if (g4(p) == 40) { m->file = 6; m->px = bmp(p, n, &m->w, &m->h, true); m->fmt = 22; }
    if (!m->px && m->file != 6 && !(p[0] == 0 || p[0] > 200 ? tga(p, 0, &m->w, &m->h) != NULL : false) && wic_load_bgra) m->px = wic_load_bgra(p, n, &m->w, &m->h);
    if (!m->px && (m->px = tga(p, n, &m->w, &m->h))) { m->file = 2; m->fmt = p[16] == 32 ? 21 : 22; } return m->px != NULL;
}
static size_t dds_at(const Img *m, u32 face, u32 mip) { size_t at = 0; for (u32 f = 0; f <= face; f++) for (u32 k = 0; k < m->mips; k++) { if (f == face && k == mip) return at; u32 w = m->w >> k ? m->w >> k : 1, h = m->h >> k ? m->h >> k : 1, d = m->d >> k ? m->d >> k : 1; at += (size_t)fm_pitch(m->fmt, w) * fm_rows(m->fmt, h) * d; } return at; }
static float *img_level(const Img *m, u32 face, u32 mip, u32 slice, u32 *w, u32 *h) { // RGBA thực
    *w = m->w >> mip ? m->w >> mip : 1; *h = m->h >> mip ? m->h >> mip : 1; if (m->px) return mip ? NULL : px_decode(21, (u8 *)m->px, m->w * 4, m->w, m->h); size_t sz = (size_t)fm_pitch(m->fmt, *w) * fm_rows(m->fmt, *h), at = dds_at(m, face, mip) + sz * slice; if (at + sz > m->raw_n) return NULL; return px_decode(m->fmt, m->raw + at, fm_pitch(m->fmt, *w), *w, *h);
}
static u32 pow2(u32 v) { u32 r = 1; while (r < v) r <<= 1; return r; }
static u32 full_mips(u32 w, u32 h) { u32 n = 1; while (w > 1 || h > 1) { w >>= 1; h >>= 1; n++; } return n; }
typedef struct { i32 pitch; void *bits; } Lk;
typedef struct { u32 w, h, d, mips, fmt, type, file; } IInfo;
static void info_put(IInfo *o, const Img *m) { if (o) *o = (IInfo){ m->w, m->h, m->d, m->mips, m->fmt, m->cube ? 5 : m->vol ? 4 : 3, m->file }; }
// Tạo texture (2D, cube) từ ảnh đã đọc. Cùng cỡ, cùng định dạng thì chép thẳng dữ liệu; khác thì giải mã, lọc, mã hoá lại.
static u32 tex_make(void *dev, Img *m, u32 W, u32 H, u32 mips, u32 usage, u32 fmt, u32 pool, u32 filter, u32 mipf, u32 key, bool cube, void **out) {
    *out = NULL; if (cube && !m->cube) return INVALIDDATA; if (W == 0 || W == ~0u) W = pow2(m->w); else if (W >= ~2u) W = m->w; if (H == 0 || H == ~0u) H = pow2(m->h); else if (H >= ~2u) H = m->h; if (fmt == 0 || fmt == ~2u) fmt = m->fmt; if (fmt == 20) fmt = 22; if (!fm_bytes(fmt) && !is_bc(fmt)) return NOTAVAIL; if (is_bc(fmt) && ((W | H) & 3)) fmt = 21; if (W > 16384 || H > 16384) return INVALIDCALL;
    u32 all = full_mips(W, H); if (mips == ~2u) mips = m->mips; if (!mips || mips > all) mips = all; if (filter == ~0u || !(filter & 255)) filter = 4; if (mipf == ~0u || !(mipf & 255)) mipf = 5;
    bool staging = !pool && !(usage & 0x200); void *t = NULL, *st = NULL; u32 r = cube ? CALL(dev, 25, W, mips, usage, fmt, pool, (u64)&t, 0) : CALL(dev, 23, W, H, mips, usage, fmt, pool, (u64)&t, 0); if ((i32)r < 0) return r;
    if (staging) { r = cube ? CALL(dev, 25, W, mips, 0, fmt, 2, (u64)&st, 0) : CALL(dev, 23, W, H, mips, 0, fmt, 2, (u64)&st, 0); if ((i32)r < 0) { rel(t); return r; } } void *dst = staging ? st : t;
    for (u32 f = 0; f < (cube ? 6u : 1u) && !r; f++) { float *prev = NULL; u32 pw = 0, ph = 0;
        for (u32 k = 0; k < mips && !r; k++) {
            u32 w = W >> k ? W >> k : 1, h = H >> k ? H >> k : 1; Lk l = { 0 }; r = cube ? CALL(dst, 19, f, k, (u64)&l, 0, 0) : CALL(dst, 19, k, (u64)&l, 0, 0); if ((i32)r < 0) break; r = 0; u32 iw = m->w >> k ? m->w >> k : 1, ih = m->h >> k ? m->h >> k : 1; bool same = m->raw && k < m->mips && m->fmt == fmt && iw == w && ih == h && !key;
            size_t at = same ? dds_at(m, f, k) : 0, row = same ? fm_pitch(fmt, w) : 0; if (same && at + row * fm_rows(fmt, h) <= m->raw_n) { for (u32 y = 0; y < fm_rows(fmt, h); y++) memcpy((u8 *)l.bits + (ptrdiff_t)y * l.pitch, m->raw + at + y * row, row); free(prev); prev = NULL; }
            else { float *cur; u32 cw, ch; if (k == 0 || (!prev && k < m->mips)) { cur = img_level(m, f, k < m->mips ? k : 0, 0, &cw, &ch); if (cur && key && !k) for (size_t q = 0; q < (size_t)cw * ch; q++) { u32 v; px_put(21, (u8 *)&v, cur + q * 4); if (v == key) memset(cur + q * 4, 0, 16); } } else { if (!prev) { prev = img_level(m, f, m->mips - 1, 0, &pw, &ph); } cur = prev; prev = NULL; cw = pw; ch = ph; }
                if (!cur) { r = INVALIDDATA; } else { if (cw != w || ch != h) { float *z = resize(cur, cw, ch, w, h, k ? mipf : filter); free(cur); cur = z; } if (cur) encode_px(fmt, l.bits, (u32)l.pitch, w, h, cur); else r = E_OUTOFMEMORY; prev = cur; pw = w; ph = h; } }
            if (cube) CALL(dst, 20, f, k); else CALL(dst, 20, k);
        } free(prev); }
    if (staging) { if (!r) r = CALL(dev, 31, (u64)st, (u64)t); rel(st); } if (r) { rel(t); return r; } *out = t; return 0;
}
typedef struct { u32 W, H, mips, usage, fmt, pool, filter, mipf, key; IInfo *info; void **out; bool cube, ex; } TArg;
static u32 tex_mem(void *dev, const u8 *p, size_t n, TArg *a) { if (!a->out || !dev || !p) return INVALIDCALL; *a->out = NULL; Img m; if (!img_load(p, n, &m, false)) return INVALIDDATA; info_put(a->info, &m); u32 r = tex_make(dev, &m, a->W, a->cube ? a->W : a->H, a->mips, a->usage, a->fmt, a->pool, a->filter, a->mipf, a->key, a->cube, a->out); free(m.px); return r; }
static TArg targ(Cpu *c, int i, bool ex, bool cube) { TArg a = { .W = ~0u, .H = ~0u, .mips = ~0u, .fmt = 0, .pool = 1, .filter = ~0u, .mipf = ~0u, .cube = cube }; if (!ex) { a.out = P(void *, i); return a; } a.W = U32(i++); if (!cube) a.H = U32(i++); a.mips = U32(i++); a.usage = U32(i++); a.fmt = U32(i++); a.pool = U32(i++); a.filter = U32(i++); a.mipf = U32(i++); a.key = U32(i++); a.info = P(IInfo, i); a.out = P(void *, i + 2); return a; }
static u64 tex_file(Cpu *c, bool w, bool ex, bool cube) { TArg a = targ(c, 2, ex, cube); size_t n; u8 *p = file_all(arg(c, 1), w, &n, NULL, 0); if (!p) { if (a.out) *a.out = NULL; return INVALIDDATA; } u32 r = tex_mem(P(void, 0), p, n, &a); free(p); return r; }
static u64 tex_mem_(Cpu *c, bool ex, bool cube) { TArg a = targ(c, 3, ex, cube); return tex_mem(P(void, 0), P(u8, 1), U32(2), &a); }
static const u8 *res_any(u64 mod, u64 name, bool w, u32 *n, u8 **own) { *own = NULL; const u8 *p = gui_resource(mod, 10, name, w, n); return p ? p : gui_resource(mod, 2, name, w, n); }
static u64 tex_res(Cpu *c, bool w, bool ex, bool cube) { TArg a = targ(c, 3, ex, cube); u32 n = 0; u8 *own; const u8 *p = res_any(arg(c, 1), arg(c, 2), w, &n, &own); if (!p) { if (a.out) *a.out = NULL; return INVALIDDATA; } return tex_mem(P(void, 0), p, n, &a); }
#define TF(k, cb) F(x_##k##fa) { return tex_file(c, false, false, cb); } F(x_##k##fw) { return tex_file(c, true, false, cb); } F(x_##k##fxa) { return tex_file(c, false, true, cb); } F(x_##k##fxw) { return tex_file(c, true, true, cb); } F(x_##k##m) { return tex_mem_(c, false, cb); } F(x_##k##mx) { return tex_mem_(c, true, cb); } F(x_##k##ra) { return tex_res(c, false, false, cb); } F(x_##k##rw) { return tex_res(c, true, false, cb); } F(x_##k##rxa) { return tex_res(c, false, true, cb); } F(x_##k##rxw) { return tex_res(c, true, true, cb); }
TF(tx, false) TF(cb, true)
F(x_tex) { u32 W = U32(1), H = U32(2), f = U32(5); if (W == ~0u) W = 256; if (H == ~0u) H = 256; if (f == 20) f = 22; if (!f || f == ~0u) f = 21; if (is_bc(f)) { W = (W + 3) & ~3u; H = (H + 3) & ~3u; } if (!W) W = 1; if (!H) H = 1; u32 m = U32(3); return CALL(P(void, 0), 23, W, H, m == ~0u ? 0 : m, U32(4), f, U32(6), arg(c, 7), 0); }
F(x_cube) { u32 f = U32(4); return CALL(P(void, 0), 25, U32(1) == ~0u ? 256 : U32(1), U32(2) == ~0u ? 0 : U32(2), U32(3), !f || f == ~0u ? 21 : f, U32(5), arg(c, 6), 0); }
F(x_vol) { u32 f = U32(6); return CALL(P(void, 0), 24, U32(1), U32(2), U32(3), U32(4) == ~0u ? 0 : U32(4), U32(5), !f || f == ~0u ? 21 : f, U32(7), arg(c, 8), 0); }
F(x_req) { u32 *w = P(u32, 1), *h = P(u32, 2), *m = P(u32, 3), *f = P(u32, 5); if (w && *w == ~0u) *w = 256; if (h && *h == ~0u) *h = 256; if (f && (*f == 0 || *f == ~0u)) *f = 21; if (f && *f == 20) *f = 22; if (m && w && h) { u32 a = full_mips(*w, *h); if (!*m || *m > a) *m = a; } return 0; }
F(x_info_m) { Img m; if (!P(void, 0) || !P(void, 2)) return INVALIDCALL; if (!img_load(P(u8, 0), U32(1), &m, true)) return INVALIDDATA; info_put(P(IInfo, 2), &m); free(m.px); return 0; }
static u64 info_f(Cpu *c, bool w) { size_t n; u8 *p = file_all(arg(c, 0), w, &n, NULL, 0); if (!p) return INVALIDDATA; Img m; bool ok = img_load(p, n, &m, true); if (ok) info_put(P(IInfo, 1), &m); free(m.px); free(p); return ok ? 0 : INVALIDDATA; }
F(x_info_fa) { return info_f(c, false); }
F(x_info_fw) { return info_f(c, true); }
typedef struct { i32 l, t, r, b; } Rc; typedef struct { u32 fmt, type, usage, pool, ms, q, w, h; } SDesc;
static u32 surf_write(void *s, const Rc *dr, const float *px, u32 w, u32 h, u32 filter, u32 key) { // px: RGBA thực w x h
    SDesc d; u32 r = CALL(s, 12, (u64)&d); if ((i32)r < 0) return r; Rc f = dr ? *dr : (Rc){ 0, 0, (i32)d.w, (i32)d.h }; if (f.l < 0 || f.t < 0 || f.r > (i32)d.w || f.b > (i32)d.h || f.r <= f.l || f.b <= f.t) return INVALIDCALL; u32 W = (u32)(f.r - f.l), H = (u32)(f.b - f.t); float *t = NULL; const float *u = px; if (filter == ~0u || !(filter & 255)) filter = 4;
    if (key) { t = malloc((size_t)w * h * 16); if (!t) return E_OUTOFMEMORY; memcpy(t, px, (size_t)w * h * 16); for (size_t q = 0; q < (size_t)w * h; q++) { u32 v; px_put(21, (u8 *)&v, t + q * 4); if (v == key) memset(t + q * 4, 0, 16); } u = t; } if (W != w || H != h) { float *z = resize(u, w, h, W, H, filter); free(t); if (!z) return E_OUTOFMEMORY; u = t = z; }
    Lk l; void *tmp = NULL, *dev = NULL; r = CALL(s, 13, (u64)&l, (u64)&f, 0); if ((i32)r < 0) { // mặt ở bộ nhớ GPU: đi qua một mặt hệ thống
        if ((i32)CALL(s, 3, (u64)&dev) < 0) { free(t); return r; } r = CALL(dev, 36, W, H, d.fmt, 2, (u64)&tmp, 0); if (!r) r = CALL(tmp, 13, (u64)&l, 0, 0); if (r) { rel(tmp); rel(dev); free(t); return r; } encode_px(d.fmt, l.bits, (u32)l.pitch, W, H, u); CALL0(tmp, 14); i32 pt[2] = { f.l, f.t }; r = CALL(dev, 30, (u64)tmp, 0, (u64)s, (u64)pt); rel(tmp); rel(dev); free(t); return r; }
    encode_px(d.fmt, l.bits, (u32)l.pitch, W, H, u); CALL0(s, 14); free(t); return 0;
}
static float *surf_read(void *s, const Rc *sr, u32 *w, u32 *h) {
    SDesc d; if ((i32)CALL(s, 12, (u64)&d) < 0) return NULL; Rc f = sr ? *sr : (Rc){ 0, 0, (i32)d.w, (i32)d.h }; if (f.l < 0 || f.t < 0 || f.r > (i32)d.w || f.b > (i32)d.h || f.r <= f.l || f.b <= f.t) return NULL; Lk l; void *tmp = NULL, *dev = NULL, *from = s; if ((i32)CALL(s, 13, (u64)&l, 0, 0x10) < 0) { if ((i32)CALL(s, 3, (u64)&dev) < 0) return NULL; u32 r = CALL(dev, 36, d.w, d.h, d.fmt, 2, (u64)&tmp, 0); if (!r) r = CALL(dev, 32, (u64)s, (u64)tmp); if (!r) r = CALL(tmp, 13, (u64)&l, 0, 0x10); rel(dev); if (r) { rel(tmp); return NULL; } from = tmp; }
    float *a = px_decode(d.fmt, l.bits, (u32)l.pitch, d.w, d.h); CALL0(from, 14); rel(tmp); *w = (u32)(f.r - f.l); *h = (u32)(f.b - f.t); if (a && sr) for (u32 y = 0; y < *h; y++) memmove(a + (size_t)y * *w * 4, a + ((size_t)(y + (u32)f.t) * d.w + (u32)f.l) * 4, (size_t)*w * 16); return a;
}
static float *crop(float *a, u32 *w, u32 *h, const Rc *r) { if (!r || !a) return a; if (r->l < 0 || r->t < 0 || r->r > (i32)*w || r->b > (i32)*h || r->r <= r->l || r->b <= r->t) { free(a); return NULL; } u32 W = (u32)(r->r - r->l), H = (u32)(r->b - r->t); for (u32 y = 0; y < H; y++) memmove(a + (size_t)y * W * 4, a + ((size_t)(y + (u32)r->t) * *w + (u32)r->l) * 4, (size_t)W * 16); *w = W; *h = H; return a; }
static u32 surf_mem(void *s, const Rc *dr, const u8 *p, size_t n, const Rc *sr, u32 filter, u32 key, IInfo *info) { Img m; if (!s) return INVALIDCALL; if (!img_load(p, n, &m, false)) return INVALIDDATA; info_put(info, &m); u32 w, h; float *a = crop(img_level(&m, 0, 0, 0, &w, &h), &w, &h, sr); free(m.px); if (!a) return INVALIDDATA; u32 r = surf_write(s, dr, a, w, h, filter, key); free(a); return r; }
static u64 surf_file(Cpu *c, bool w) { size_t n; u8 *p = file_all(arg(c, 3), w, &n, NULL, 0); if (!p) return INVALIDDATA; u32 r = surf_mem(P(void, 0), P(Rc, 2), p, n, P(Rc, 4), U32(5), U32(6), P(IInfo, 7)); free(p); return r; }
F(x_sf_fa) { return surf_file(c, false); }
F(x_sf_fw) { return surf_file(c, true); }
F(x_sf_im) { return surf_mem(P(void, 0), P(Rc, 2), P(u8, 3), U32(4), P(Rc, 5), U32(6), U32(7), P(IInfo, 8)); }
static u64 surf_res(Cpu *c, bool w) { u32 n; u8 *own; const u8 *p = res_any(arg(c, 3), arg(c, 4), w, &n, &own); return p ? surf_mem(P(void, 0), P(Rc, 2), p, n, P(Rc, 5), U32(6), U32(7), P(IInfo, 8)) : INVALIDDATA; }
F(x_sf_ra) { return surf_res(c, false); }
F(x_sf_rw) { return surf_res(c, true); }
F(x_sf_surf) { if (!P(void, 0) || !P(void, 3)) return INVALIDCALL; u32 w, h; float *a = surf_read(P(void, 3), P(Rc, 5), &w, &h); if (!a) return INVALIDCALL; u32 r = surf_write(P(void, 0), P(Rc, 2), a, w, h, U32(6), U32(7)); free(a); return r; }
F(x_sf_mem) { const Rc *sr = P(Rc, 7); if (!P(void, 0) || !P(void, 3) || !sr || sr->r <= sr->l || sr->b <= sr->t) return INVALIDCALL; u32 f = U32(4), w = (u32)sr->r, h = (u32)sr->b; float *a = crop(px_decode(f, P(u8, 3), U32(5), w, h), &w, &h, sr); if (!a) return INVALIDCALL; u32 r = surf_write(P(void, 0), P(Rc, 2), a, w, h, U32(8), U32(9)); free(a); return r; }
static u32 filter_tex(void *t, u32 from, u32 f) {
    if (!t) return INVALIDCALL; bool cube = CALL0(t, 10) == 5; u32 n = CALL0(t, 13); if (from == ~0u) from = 0; if (f == ~0u || !(f & 255)) f = 5; for (u32 q = 0; q < (cube ? 6u : 1u); q++) for (u32 k = from + 1; k < n; k++) { void *a = NULL, *b = NULL; if (cube) { CALL(t, 18, q, k - 1, (u64)&a); CALL(t, 18, q, k, (u64)&b); } else { CALL(t, 18, k - 1, (u64)&a); CALL(t, 18, k, (u64)&b); } u32 w, h, r = INVALIDCALL; float *px = a && b ? surf_read(a, NULL, &w, &h) : NULL; if (px) r = surf_write(b, NULL, px, w, h, f, 0); free(px); rel(a); rel(b); if (r) return r; } return 0;
}
F(x_filter) { return filter_tex(P(void, 0), U32(2), U32(3)); }
static u32 crc_tab(u32 c, const u8 *p, size_t n) { c = ~c; while (n--) { c ^= *p++; for (int k = 0; k < 8; k++) c = c >> 1 ^ (c & 1 ? 0xedb88320u : 0); } return ~c; }
static void png_chunk(FILE *f, const char *tag, const u8 *p, size_t n) { u8 h[8] = { (u8)(n >> 24), (u8)(n >> 16), (u8)(n >> 8), (u8)n }; memcpy(h + 4, tag, 4); u32 c = crc_tab(crc_tab(0, h + 4, 4), p, n); fwrite(h, 1, 8, f); if (n) fwrite(p, 1, n, f); u8 e[4] = { (u8)(c >> 24), (u8)(c >> 16), (u8)(c >> 8), (u8)c }; fwrite(e, 1, 4, f); }
static u8 *img_save(u32 kind, const float *a, u32 w, u32 h, u32 fmt, size_t *n) { // BMP, TGA, PNG (không nén), DDS; malloc
    char *mem = NULL; size_t z = 0; FILE *f = open_memstream(&mem, &z); if (!f) return NULL; u8 px[16];
    if (kind == 4) { if (!fm_bytes(fmt) && !is_bc(fmt)) fmt = 21; u32 hd[32] = { 0x20534444, 124, 0x1007 | (is_bc(fmt) ? 0x80000 : 8), h, w, fm_pitch(fmt, w) * (is_bc(fmt) ? fm_rows(fmt, h) : 1), 0, 1 }; hd[19] = 32; hd[27] = 0x1000; if (is_bc(fmt)) { hd[20] = 4; hd[21] = fmt; } else if (fmt == 21 || fmt == 22) { hd[20] = 0x40 | (fmt == 21); hd[22] = 32; hd[23] = 0xff0000; hd[24] = 0xff00; hd[25] = 0xff; hd[26] = fmt == 21 ? 0xff000000u : 0; } else if (fmt == 23) { hd[20] = 0x40; hd[22] = 16; hd[23] = 0xf800; hd[24] = 0x7e0; hd[25] = 31; } else { hd[20] = 4; hd[21] = fmt; } fwrite(hd, 4, 32, f); u8 *b = calloc(fm_rows(fmt, h), fm_pitch(fmt, w)); if (b) { encode_px(fmt, b, fm_pitch(fmt, w), w, h, a); fwrite(b, fm_pitch(fmt, w), fm_rows(fmt, h), f); free(b); } }
    else if (kind == 3) { fwrite("\x89PNG\r\n\x1a\n", 1, 8, f); u8 ih[13] = { (u8)(w >> 24), (u8)(w >> 16), (u8)(w >> 8), (u8)w, (u8)(h >> 24), (u8)(h >> 16), (u8)(h >> 8), (u8)h, 8, 6, 0, 0, 0 }; png_chunk(f, "IHDR", ih, 13); size_t row = (size_t)w * 4 + 1, all = row * h, cap = all + all / 65535 * 5 + 16; u8 *b = malloc(all), *o = malloc(cap); size_t k = 0; if (b && o) { for (u32 y = 0; y < h; y++) { b[y * row] = 0; for (u32 x = 0; x < w; x++) px_put(32, b + y * row + 1 + (size_t)x * 4, a + ((size_t)y * w + x) * 4); } o[k++] = 0x78; o[k++] = 1; u32 s1 = 1, s2 = 0; for (size_t i = 0; i < all; i++) { s1 = (s1 + b[i]) % 65521; s2 = (s2 + s1) % 65521; } for (size_t i = 0; i < all;) { u32 m = all - i > 65535 ? 65535 : (u32)(all - i); o[k++] = i + m == all; o[k++] = (u8)m; o[k++] = (u8)(m >> 8); o[k++] = (u8)~m; o[k++] = (u8)(~m >> 8); memcpy(o + k, b + i, m); k += m; i += m; } o[k++] = (u8)(s2 >> 8); o[k++] = (u8)s2; o[k++] = (u8)(s1 >> 8); o[k++] = (u8)s1; png_chunk(f, "IDAT", o, k); } free(b); free(o); png_chunk(f, "IEND", NULL, 0); }
    else if (kind == 2) { u8 hd[18] = { 0, 0, 2, [12] = (u8)w, (u8)(w >> 8), (u8)h, (u8)(h >> 8), 32, 0x28 }; fwrite(hd, 1, 18, f); for (size_t i = 0; i < (size_t)w * h; i++) { px_put(21, px, a + i * 4); fwrite(px, 1, 4, f); } }
    else if (kind == 0 || kind == 6) { u32 img = w * h * 4; u8 fh[14] = { 'B', 'M' }; u32 sz = img + 54, of = 54; memcpy(fh + 2, &sz, 4); memcpy(fh + 10, &of, 4); if (!kind) fwrite(fh, 1, 14, f); u32 ih[10] = { 40, w, h, 1 | 32 << 16, 0, img }; fwrite(ih, 4, 10, f); for (u32 y = h; y-- > 0;) for (u32 x = 0; x < w; x++) { px_put(22, px, a + ((size_t)y * w + x) * 4); fwrite(px, 1, 4, f); } }
    else { fclose(f); free(mem); return NULL; } fclose(f); *n = z; return (u8 *)mem;
}
static u32 save_to(void *s, u32 kind, const Rc *r, u64 name, bool w, void **buf) { if (!s) return INVALIDCALL; SDesc d; CALL(s, 12, (u64)&d); u32 W, H; float *a = surf_read(s, r, &W, &H); if (!a) return INVALIDCALL; size_t n = 0; u8 *b = img_save(kind, a, W, H, d.fmt, &n); free(a); if (!b) return NOTAVAIL; if (buf) { set_blob(buf, b, n); return 0; } char p[2048], hst[4096]; if (w) w2a((const u16 *)name, -1, p, sizeof p); else snprintf(p, sizeof p, "%s", (const char *)name); path_host(p, hst, sizeof hst); FILE *f = fopen(hst, "wb"); if (!f) { free(b); return 0x80070005u; } bool ok = fwrite(b, 1, n, f) == n; ok &= !fclose(f); free(b); return ok ? 0 : E_FAIL; }
F(x_save_fa) { return save_to(P(void, 2), U32(1), P(Rc, 4), arg(c, 0), false, NULL); }
F(x_save_fw) { return save_to(P(void, 2), U32(1), P(Rc, 4), arg(c, 0), true, NULL); }
F(x_save_im) { return save_to(P(void, 2), U32(1), P(Rc, 4), 0, false, P(void *, 0)); }
static u64 save_tex(Cpu *c, bool w, bool mem) { void *s = NULL; if (!P(void, 2)) return INVALIDCALL; u32 r = CALL0(P(void, 2), 10) == 5 ? CALL(P(void, 2), 18, 0, 0, (u64)&s) : CALL(P(void, 2), 18, 0, (u64)&s); if (r) return r; r = save_to(s, U32(1), NULL, arg(c, 0), w, mem ? P(void *, 0) : NULL); rel(s); return r; }
F(x_savt_fa) { return save_tex(c, false, false); }
F(x_savt_fw) { return save_tex(c, true, false); }
F(x_savt_im) { return save_tex(c, false, true); }

// ======== effect (.fx dạng chữ) ========
typedef struct { u8 kind; u32 idx, state, val; Par *ref; } St; // kind: 0 render state, 1 texture stage, 2 sampler theo số, 5 texture theo số. ref: lấy giá trị từ tham số lúc áp dụng
typedef struct { const char *name; Par *ann; int nann; void *vs, *ps, *vcode, *pcode; bool has_vs, has_ps; Ctab *vc, *pc; St *st; int nst; } Pass;
typedef struct { const char *name; Par *ann; int nann; Pass *pass; int np; } Tech;
typedef struct { St *st; int n; } Samp;
typedef struct Eff { u64 vt; _Atomic int ref; void *dev, *block, *mgr; Par *par; int np; Tech *tech; int nt; int cur, pass; bool begun; Samp *samp; int ns; char *text; char **str; int nstr; char *source; size_t slen; u32 flags; struct FxPool *pool; Par types[64]; int ntypes; size_t binary; } Eff;
typedef struct { Eff *e; char *p, *s; char t[256]; int k; char err[400]; void *defs, *inc; u32 flags; } Fx; // k: 0 hết, 1 tên, 2 số, 3 chuỗi, 4 dấu
static void fx_next(Fx *x) {
    for (;;) { while (*x->p && isspace((u8)*x->p)) x->p++; if (*x->p == '#') { while (*x->p && *x->p != '\n') x->p++; continue; } break; } x->s = x->p; size_t n = 0; if (!*x->p) { x->k = 0; x->t[0] = 0; return; }
    if (isalpha((u8)*x->p) || *x->p == '_') { while (isalnum((u8)*x->p) || *x->p == '_') { if (n < 255) x->t[n++] = *x->p; x->p++; } x->k = 1; } else if (isdigit((u8)*x->p) || (*x->p == '.' && isdigit((u8)x->p[1]))) { while (isalnum((u8)*x->p) || *x->p == '.' || ((*x->p == '-' || *x->p == '+') && (x->p[-1] | 32) == 'e' && x->t[1] != 'x')) { if (n < 255) x->t[n++] = *x->p; x->p++; } x->k = 2; }
    else if (*x->p == '"') { x->p++; while (*x->p && *x->p != '"') { if (*x->p == '\\' && x->p[1]) x->p++; if (n < 255) x->t[n++] = *x->p; x->p++; } if (*x->p) x->p++; x->k = 3; } else { x->t[n++] = *x->p++; x->k = 4; } x->t[n] = 0;
}
static bool fx_is(Fx *x, const char *s) { return x->k && x->k != 3 && !strcmp(x->t, s); }
static bool fx_isi(Fx *x, const char *s) { return x->k == 1 && !strcasecmp(x->t, s); }
static bool fx_eat(Fx *x, const char *s) { if (!fx_is(x, s)) return false; fx_next(x); return true; }
static void fx_fail(Fx *x, const char *f, ...) { if (x->err[0]) return; va_list a; va_start(a, f); int n = snprintf(x->err, sizeof x->err, "error X3000: "); vsnprintf(x->err + n, sizeof x->err - (size_t)n, f, a); va_end(a); x->k = 0; x->p += strlen(x->p); }
static void fx_need(Fx *x, const char *s) { if (!fx_eat(x, s)) fx_fail(x, "syntax error: expected '%s' near '%s'", s, x->t); }
static void fx_skip(Fx *x, char open, char close) { int d = 0; do { if (x->k == 4 && x->t[0] == open) d++; else if (x->k == 4 && x->t[0] == close) d--; if (!x->k) return; fx_next(x); } while (d); }
static char *keep(Eff *e, const char *s) { char **q = realloc(e->str, sizeof(char *) * (size_t)(e->nstr + 1)); if (!q) return NULL; e->str = q; return e->str[e->nstr++] = strdup(s); }
static Par *fx_annot(Fx *x, int *n);
#include "d3dx_effect.h"
static bool fx_type(const char *t, Par *p) {
    static const struct { const char *n; u8 ty; } b[] = { { "float", 3 }, { "half", 3 }, { "double", 3 }, { "int", 2 }, { "uint", 2 }, { "dword", 2 }, { "bool", 1 } }; static const struct { const char *n; u8 ty; } o[] = { { "string", 4 }, { "texture", 5 }, { "texture1d", 6 }, { "texture2d", 7 }, { "texture3d", 8 }, { "texturecube", 9 }, { "sampler", 10 }, { "sampler1d", 11 }, { "sampler2d", 12 }, { "sampler3d", 13 }, { "samplercube", 14 }, { "pixelshader", 15 }, { "vertexshader", 16 } };
    for (int i = 0; i < COUNT(o); i++) if (!strcasecmp(t, o[i].n)) { p->cls = PC_OBJ; p->type = o[i].ty; return true; } if (!strcmp(t, "matrix")) { p->cls = PC_MCOL; p->type = 3; p->rows = p->cols = 4; return true; } if (!strcmp(t, "vector")) { p->cls = PC_VECTOR; p->type = 3; p->rows = 1; p->cols = 4; return true; }
    for (int i = 0; i < COUNT(b); i++) { size_t l = strlen(b[i].n); if (strncasecmp(t, b[i].n, l)) continue; const char *q = t + l; p->type = b[i].ty; if (!*q) { p->cls = PC_SCALAR; p->rows = p->cols = 1; return true; } if (*q >= '1' && *q <= '4' && !q[1]) { p->cls = PC_VECTOR; p->rows = 1; p->cols = (u32)(*q - '0'); return true; } if (*q >= '1' && *q <= '4' && q[1] == 'x' && q[2] >= '1' && q[2] <= '4' && !q[3]) { p->cls = PC_MCOL; p->rows = (u32)(*q - '0'); p->cols = (u32)(q[2] - '0'); return true; } } return false;
}
static double fx_expr(Fx *x, int lv) { // biểu thức hằng
    double v = 0; if (fx_eat(x, "-")) v = -fx_expr(x, 9); else if (fx_eat(x, "+")) v = fx_expr(x, 9); else if (fx_eat(x, "(")) { v = fx_expr(x, 0); fx_need(x, ")"); } else if (x->k == 2) { v = strncasecmp(x->t, "0x", 2) ? strtod(x->t, NULL) : (double)strtoul(x->t, NULL, 16); fx_next(x); } else if (x->k == 1) { if (fx_isi(x, "true")) v = 1; else if (!fx_isi(x, "false") && !fx_isi(x, "null")) { Par *q = par_find(x->e->par, x->e->np, x->t); if (q && q->val && q->cls <= PC_MCOL) v = num_f(q->val, 0, (int)q->type); else fx_fail(x, "unknown constant '%s'", x->t); } fx_next(x); } else fx_fail(x, "syntax error near '%s'", x->t);
    for (;;) { char o = x->k == 4 ? x->t[0] : 0; int l = o == '+' || o == '-' ? 1 : o == '*' || o == '/' ? 2 : 0; if (!l || l <= lv) return v; fx_next(x); double r = fx_expr(x, l); v = o == '+' ? v + r : o == '-' ? v - r : o == '*' ? v * r : r != 0 ? v / r : 0; }
}
static void put_num(u8 *d, u32 type, double v) { if (type == PT_FLOAT) { float f = (float)v; memcpy(d, &f, 4); } else { i32 i = type == PT_BOOL ? v != 0 : (i32)v; memcpy(d, &i, 4); } }
static void fx_values(Fx *x, Par *p, u32 *at, u32 max) { // { 1, 2, float2(3, 4) }
    if (fx_eat(x, "{")) { while (x->k && !fx_is(x, "}")) { fx_values(x, p, at, max); if (!fx_eat(x, ",")) break; } fx_need(x, "}"); return; }
    Par t = { 0 }; if (x->k == 1 && fx_type(x->t, &t)) { fx_next(x); fx_need(x, "("); while (x->k && !fx_is(x, ")")) { fx_values(x, p, at, max); if (!fx_eat(x, ",")) break; } fx_need(x, ")"); return; }
    double v = fx_expr(x, 0); if (*at < max) {
        u32 ty=p->type;
        if (p->layout) { u32 off=(*at%p->cols)*4; for (int i=0;i<p->layout->nkid;i++) {
            Par *m=p->layout->kid+i; if (off<m->bytes) { ty=m->type; break; } off-=m->bytes;
        } }
        put_num(p->val + 4 * *at, ty, v);
    } ++*at;
}
static const struct { const char *n; u16 id; char cat; } rsn[] = { { "ZEnable", 7, 'b' }, { "FillMode", 8, 'l' }, { "ShadeMode", 9, 'h' }, { "ZWriteEnable", 14, 'b' }, { "AlphaTestEnable", 15, 'b' }, { "SrcBlend", 19, 'x' }, { "DestBlend", 20, 'x' }, { "CullMode", 22, 'u' }, { "ZFunc", 23, 'c' }, { "AlphaRef", 24, 'i' }, { "AlphaFunc", 25, 'c' }, { "DitherEnable", 26, 'b' }, { "AlphaBlendEnable", 27, 'b' }, { "FogEnable", 28, 'b' }, { "SpecularEnable", 29, 'b' }, { "FogColor", 34, 'i' }, { "FogTableMode", 35, 'g' }, { "FogStart", 36, 'f' }, { "FogEnd", 37, 'f' }, { "FogDensity", 38, 'f' }, { "RangeFogEnable", 48, 'b' }, { "StencilEnable", 52, 'b' }, { "StencilFail", 53, 's' }, { "StencilZFail", 54, 's' }, { "StencilPass", 55, 's' }, { "StencilFunc", 56, 'c' }, { "StencilRef", 57, 'i' }, { "StencilMask", 58, 'i' }, { "StencilWriteMask", 59, 'i' }, { "TextureFactor", 60, 'i' }, { "Clipping", 136, 'b' }, { "Lighting", 137, 'b' }, { "Ambient", 139, 'i' }, { "FogVertexMode", 140, 'g' }, { "ColorVertex", 141, 'b' }, { "LocalViewer", 142, 'b' }, { "NormalizeNormals", 143, 'b' }, { "VertexBlend", 151, 'i' }, { "ClipPlaneEnable", 152, 'i' }, { "PointSize", 154, 'f' }, { "PointSize_Min", 155, 'f' }, { "PointSpriteEnable", 156, 'b' }, { "PointScaleEnable", 157, 'b' }, { "PointScale_A", 158, 'f' }, { "PointScale_B", 159, 'f' }, { "PointScale_C", 160, 'f' }, { "MultiSampleAntialias", 161, 'b' }, { "MultiSampleMask", 162, 'i' }, { "PointSize_Max", 166, 'f' }, { "ColorWriteEnable", 168, 'w' }, { "BlendOp", 171, 'o' }, { "ScissorTestEnable", 174, 'b' }, { "SlopeScaleDepthBias", 175, 'f' }, { "AntialiasedLineEnable", 176, 'b' }, { "TwoSidedStencilMode", 185, 'b' }, { "CCW_StencilFail", 186, 's' }, { "CCW_StencilZFail", 187, 's' }, { "CCW_StencilPass", 188, 's' }, { "CCW_StencilFunc", 189, 'c' }, { "ColorWriteEnable1", 190, 'w' }, { "ColorWriteEnable2", 191, 'w' }, { "ColorWriteEnable3", 192, 'w' }, { "BlendFactor", 193, 'i' }, { "SRGBWriteEnable", 194, 'b' }, { "DepthBias", 195, 'f' }, { "SeparateAlphaBlendEnable", 206, 'b' }, { "SrcBlendAlpha", 207, 'x' }, { "DestBlendAlpha", 208, 'x' }, { "BlendOpAlpha", 209, 'o' } },
    ssn[] = { { "AddressU", 1, 'a' }, { "AddressV", 2, 'a' }, { "AddressW", 3, 'a' }, { "BorderColor", 4, 'i' }, { "MagFilter", 5, 'm' }, { "MinFilter", 6, 'm' }, { "MipFilter", 7, 'm' }, { "MipMapLodBias", 8, 'f' }, { "MaxMipLevel", 9, 'i' }, { "MaxAnisotropy", 10, 'i' }, { "SRGBTexture", 11, 'b' } },
    tsn[] = { { "ColorOp", 1, 't' }, { "ColorArg1", 2, 'r' }, { "ColorArg2", 3, 'r' }, { "AlphaOp", 4, 't' }, { "AlphaArg1", 5, 'r' }, { "AlphaArg2", 6, 'r' }, { "TexCoordIndex", 11, 'i' }, { "TextureTransformFlags", 24, 'i' }, { "ColorArg0", 26, 'r' }, { "AlphaArg0", 27, 'r' }, { "ResultArg", 28, 'r' } };
static const struct { char cat; const char *n; u32 v; } envs[] = { { 'x', "Zero", 1 }, { 'x', "One", 2 }, { 'x', "SrcColor", 3 }, { 'x', "InvSrcColor", 4 }, { 'x', "SrcAlpha", 5 }, { 'x', "InvSrcAlpha", 6 }, { 'x', "DestAlpha", 7 }, { 'x', "InvDestAlpha", 8 }, { 'x', "DestColor", 9 }, { 'x', "InvDestColor", 10 }, { 'x', "SrcAlphaSat", 11 }, { 'x', "BlendFactor", 14 }, { 'x', "InvBlendFactor", 15 }, { 'c', "Never", 1 }, { 'c', "Less", 2 }, { 'c', "Equal", 3 }, { 'c', "LessEqual", 4 }, { 'c', "Greater", 5 }, { 'c', "NotEqual", 6 }, { 'c', "GreaterEqual", 7 }, { 'c', "Always", 8 }, { 'u', "None", 1 }, { 'u', "CW", 2 }, { 'u', "CCW", 3 }, { 'l', "Point", 1 }, { 'l', "Wireframe", 2 }, { 'l', "Solid", 3 }, { 'm', "None", 0 }, { 'm', "Point", 1 }, { 'm', "Linear", 2 }, { 'm', "Anisotropic", 3 }, { 'm', "PyramidalQuad", 6 }, { 'm', "GaussianQuad", 7 }, { 'a', "Wrap", 1 }, { 'a', "Mirror", 2 }, { 'a', "Clamp", 3 }, { 'a', "Border", 4 }, { 'a', "MirrorOnce", 5 }, { 'o', "Add", 1 }, { 'o', "Subtract", 2 }, { 'o', "RevSubtract", 3 }, { 'o', "Min", 4 }, { 'o', "Max", 5 }, { 's', "Keep", 1 }, { 's', "Zero", 2 }, { 's', "Replace", 3 }, { 's', "IncrSat", 4 }, { 's', "DecrSat", 5 }, { 's', "Invert", 6 }, { 's', "Incr", 7 }, { 's', "Decr", 8 }, { 'h', "Flat", 1 }, { 'h', "Gouraud", 2 }, { 'g', "None", 0 }, { 'g', "Exp", 1 }, { 'g', "Exp2", 2 }, { 'g', "Linear", 3 }, { 'w', "Red", 1 }, { 'w', "Green", 2 }, { 'w', "Blue", 4 }, { 'w', "Alpha", 8 }, { 't', "Disable", 1 }, { 't', "SelectArg1", 2 }, { 't', "SelectArg2", 3 }, { 't', "Modulate", 4 }, { 't', "Modulate2x", 5 }, { 't', "Modulate4x", 6 }, { 't', "Add", 7 }, { 't', "AddSigned", 8 }, { 't', "AddSigned2x", 9 }, { 't', "Subtract", 10 }, { 't', "AddSmooth", 11 }, { 't', "BlendDiffuseAlpha", 12 }, { 't', "BlendTextureAlpha", 13 }, { 't', "BlendFactorAlpha", 14 }, { 't', "BlendCurrentAlpha", 16 }, { 't', "DotProduct3", 24 }, { 't', "MultiplyAdd", 25 }, { 't', "Lerp", 26 }, { 'r', "Diffuse", 0 }, { 'r', "Current", 1 }, { 'r', "Texture", 2 }, { 'r', "TFactor", 3 }, { 'r', "Specular", 4 }, { 'r', "Temp", 5 }, { 'r', "Constant", 6 }, { 'r', "Complement", 16 }, { 'r', "AlphaReplicate", 32 } };
static bool st_find(const char *n, St *s, char *cat, bool samp) { if (samp || true) for (int i = 0; i < COUNT(ssn); i++) if (!strcasecmp(n, ssn[i].n)) { s->kind = 2; s->state = ssn[i].id; *cat = ssn[i].cat; return true; } for (int i = 0; i < COUNT(rsn); i++) if (!strcasecmp(n, rsn[i].n)) { s->kind = 0; s->state = rsn[i].id; *cat = rsn[i].cat; return true; } for (int i = 0; i < COUNT(tsn); i++) if (!strcasecmp(n, tsn[i].n)) { s->kind = 1; s->state = tsn[i].id; *cat = tsn[i].cat; return true; } if (!strcasecmp(n, "Texture")) { s->kind = 5; *cat = 'T'; return true; } return false; }
static void st_value(Fx *x, St *s, char cat) {
    bool par = fx_is(x, "<") || fx_is(x, "("); if (par) { char *p = x->p, *q = x->s; int k = x->k; char t0 = x->t[0]; fx_next(x); Par *r = x->k == 1 ? par_find(x->e->par, x->e->np, x->t) : NULL; if (r) { fx_next(x); if (fx_is(x, t0 == '<' ? ">" : ")")) { fx_next(x); s->ref = r; return; } } x->p = p; x->s = q; x->k = k; x->t[0] = t0; x->t[1] = 0; if (t0 == '<') { fx_fail(x, "unknown parameter in state"); return; } }
    if (x->k == 1) { Par *r = par_find(x->e->par, x->e->np, x->t); if (r) { s->ref = r; fx_next(x); return; } } if (cat == 'T') { if (!fx_isi(x, "null") && !(x->k == 2)) fx_fail(x, "texture '%s' not found", x->t); fx_next(x); return; }
    u32 v = 0; do { if (x->k == 1 && !fx_isi(x, "true") && !fx_isi(x, "false")) { bool hit = false; const char *us = strrchr(x->t, '_'); for (int i = 0; i < COUNT(envs); i++) if (envs[i].cat == cat && (!strcasecmp(envs[i].n, x->t) || (us && !strncmp(x->t, "D3D", 3) && !strcasecmp(envs[i].n, us + 1)))) { v |= envs[i].v; hit = true; } if (!hit) fx_fail(x, "unknown state value '%s'", x->t); fx_next(x); } else if (x->k == 2 && !strncasecmp(x->t, "0x", 2)) { v |= (u32)strtoul(x->t, NULL, 16); fx_next(x); } else { double d = fx_expr(x, 0); if (cat == 'f') { float f = (float)d; memcpy(&v, &f, 4); } else v |= d < 0 ? (u32)(i32)d : (u32)d; } } while (fx_eat(x, "|")); s->val = v;
}
static void fx_sampler(Fx *x, Par *p) { // sampler_state { Texture = <t>; ... }
    Eff *e = x->e; Samp *q = realloc(e->samp, sizeof(Samp) * (size_t)(e->ns + 1)); if (!q) return; e->samp = q; p->samp = e->ns; Samp *m = &e->samp[e->ns++]; *m = (Samp){ 0 }; fx_need(x, "{"); while (x->k && !fx_is(x, "}")) { St s = { 0 }; char cat = 0; if (!st_find(x->t, &s, &cat, true)) { fx_fail(x, "unknown sampler state '%s'", x->t); return; } fx_next(x); fx_need(x, "="); st_value(x, &s, cat); fx_need(x, ";"); St *z = realloc(m->st, sizeof(St) * (size_t)(m->n + 1)); if (!z) return; m->st = z; m->st[m->n++] = s; } fx_need(x, "}");
}
static bool fx_decl(Fx *x, Par **list, int *n, bool annot) { // một khai báo biến; false nếu không phải (hàm, struct)
    Par t = { .samp = -1, .set = 2 }; bool stat = false, shared = false; int maj = 0; while (x->k == 1) { if (fx_is(x, "static")) stat = true; else if (fx_is(x, "shared")) shared = true; else if (fx_is(x, "row_major")) maj = 1; else if (fx_is(x, "column_major")) maj = 2; else if (!fx_is(x, "const") && !fx_is(x, "uniform") && !fx_is(x, "extern") && !fx_is(x, "volatile")) break; fx_next(x); }
    char ty[256]; snprintf(ty, sizeof ty, "%s", x->t); bool known = x->k == 1 && fx_type(ty, &t);
    if (!known && !annot) {
        Par *def=par_find(x->e->types,x->e->ntypes,ty);
        if (def) { known=true; t.cls=PC_STRUCT; t.members=def->nkid; t.layout=def; t.rows=1; t.cols=def->bytes/4; }
    }
    fx_next(x); if (maj == 1 && t.cls == PC_MCOL) t.cls = PC_MROW; if (!known) return false;
    do {
        if (x->k != 1) { fx_fail(x, "syntax error near '%s'", x->t); return true; } Par p = t; p.name = keep(x->e, x->t); fx_next(x); if (fx_is(x, "(")) return false; while (fx_eat(x, "[")) { u32 k = (u32)fx_expr(x, 0); if (!k || k > 65536 || p.elems > 65536/k) { fx_fail(x, "invalid array size"); return true; } p.elems = p.elems ? p.elems * k : k; fx_need(x, "]"); }
        while (fx_eat(x, ":")) { if (fx_is(x, "register") || fx_is(x, "packoffset")) { fx_next(x); fx_skip(x, '(', ')'); } else { p.sem = keep(x->e, x->t); fx_next(x); } }
        if (fx_is(x, "<") && !annot) { char *a = x->s; p.ann = fx_annot(x, &p.nann); char *b = x->k ? x->s : x->p; ptrdiff_t o = a - x->e->text; for (ptrdiff_t i = 0; i < b - a; i++) if (x->e->source[o + i] != '\n') x->e->source[o + i] = ' '; }
        if (p.layout && (u64)p.cols*(p.elems?p.elems:1)>1048576) { fx_fail(x,"struct too large"); return true; }
        u32 num = p.rows * p.cols * (p.elems ? p.elems : 1); p.bytes = p.cls == PC_OBJ ? 8 * (p.elems ? p.elems : 1) : num * 4; p.val = calloc(1, (size_t)p.bytes + 64); if (!p.val) { fx_fail(x, "out of memory"); return true; } if (shared) p.flags = 1;
        if (fx_eat(x, "=")) { if (p.type == PT_STRING) { char *s = keep(x->e, x->t); memcpy(p.val, &s, 8); fx_next(x); } else if (p.type >= PT_SAMPLER && p.type <= PT_SAMPLERC) { fx_eat(x, "sampler_state"); fx_sampler(x, &p); } else if (p.cls == PC_OBJ) { while (x->k && !fx_is(x, ";")) fx_next(x); } else { u32 at = 0; fx_values(x, &p, &at, num); if (at == 1) for (u32 i = 1; i < num; i++) memcpy(p.val + 4 * i, p.val, 4); } } else if (fx_is(x, "{") && p.type >= PT_SAMPLER) fx_sampler(x, &p);
        if (stat && !annot) { free(p.val); par_free(p.ann, p.nann); if (0) return true; } else { const u64 was = (u64)*list; Par *q = realloc(*list, sizeof(Par) * (size_t)(*n + 1)); if (!q) return true; *list = q;
            Eff *e = x->e; if (list == &e->par && (u64)q != was) for (int i = 0; i < e->ns; i++) for (int k = 0; k < e->samp[i].n; k++) { St *t = &e->samp[i].st[k]; if (t->ref) t->ref = (Par *)((u64)t->ref - was + (u64)q); } // bảng tham số dời chỗ: sampler đang trỏ vào bảng cũ
            q[(*n)++] = p; }
    } while (fx_eat(x, ","));
    fx_need(x, ";"); return true;
}
static Par *fx_annot(Fx *x, int *n) { Par *l = NULL; *n = 0; fx_need(x, "<"); while (x->k && !fx_is(x, ">")) if (!fx_decl(x, &l, n, true)) { fx_fail(x, "invalid annotation"); break; } fx_need(x, ">"); return l; }
static void fx_shader(Fx *x, Pass *p, bool vs) {
    Eff *e = x->e; if (vs) p->has_vs = true; else p->has_ps = true; void *code = NULL; if (fx_isi(x, "null")) { fx_next(x); return; }
    if (fx_eat(x, "compile")) {
        char prof[256], ent[256], args[1024]; snprintf(prof, sizeof prof, "%s", x->t); fx_next(x); snprintf(ent, sizeof ent, "%s", x->t); fx_next(x); if (!fx_is(x, "(")) { fx_fail(x, "syntax error near '%s'", x->t); return; } char *a = x->p; fx_skip(x, '(', ')'); char *b = x->s; while (b > a && *b != ')') b--; size_t l = (size_t)(b - a); if (l >= sizeof args) l = sizeof args - 1; memcpy(args, a, l); args[l] = 0;
        void *o = NULL; size_t z = 0; char *m = NULL; u32 r = hlsl_compile9(e->source, e->slen, "effect", NULL, NULL, ent, prof, dx_flags(x->flags), args, &o, &z, &m); if (m) log_api("effect %s: %s", ent, m); if (r) { fx_fail(x, "%s", m ? m : "shader compilation failed"); free(m); return; } free(m); code = o;
    } else if (fx_eat(x, "asm")) { char *a = x->p; fx_skip(x, '{', '}'); char *b = x->s; while (b > a && *b != '}') b--; void *o = NULL, *er = NULL; if (assemble(a, (size_t)(b - a), NULL, NULL, &o, &er)) { fx_fail(x, "%s", er ? (char *)((Bufo *)er)->p : "asm"); rel(er); return; } Bufo *q = o; code = malloc(q->n); if (code) memcpy(code, q->p, q->n); rel(o); }
    else { fx_fail(x, "syntax error: expected 'compile' near '%s'", x->t); return; }
    if (vs) { p->vcode = code; p->vc = ctab_new(code); } else { p->pcode = code; p->pc = ctab_new(code); }
}
static void fx_pass(Fx *x, Tech *t) {
    fx_next(x); Pass *q = realloc(t->pass, sizeof(Pass) * (size_t)(t->np + 1)); if (!q) return; t->pass = q; Pass *p = &q[t->np++]; *p = (Pass){ 0 }; p->name = ""; if (x->k == 1) { p->name = keep(x->e, x->t); fx_next(x); } if (fx_is(x, "<")) p->ann = fx_annot(x, &p->nann); fx_need(x, "{");
    while (x->k && !fx_is(x, "}")) { if (fx_eat(x, ";")) continue; if (fx_isi(x, "VertexShader") || fx_isi(x, "PixelShader")) { bool vs = (x->t[0] | 32) == 'v'; fx_next(x); fx_need(x, "="); fx_shader(x, p, vs); fx_need(x, ";"); continue; } St s = { 0 }; char cat = 0; if (!st_find(x->t, &s, &cat, false)) { log_api("effect: bỏ qua trạng thái %s", x->t); while (x->k && !fx_is(x, ";")) fx_next(x); continue; } fx_next(x); if (fx_eat(x, "[")) { s.idx = (u32)fx_expr(x, 0); fx_need(x, "]"); } fx_need(x, "="); st_value(x, &s, cat); fx_need(x, ";"); St *z = realloc(p->st, sizeof(St) * (size_t)(p->nst + 1)); if (!z) return; p->st = z; z[p->nst++] = s; } fx_need(x, "}");
}
static void fx_parse(Fx *x) {
    Eff *e = x->e; fx_next(x); int first = -1; (void)first;
    while (x->k) {
        if (fx_eat(x, ";")) continue; char *start = x->s;
        if (fx_isi(x, "technique")) { while (x->k && !fx_is(x, "{") && !fx_is(x, "<")) fx_next(x); if (fx_is(x, "<")) while (x->k && !fx_is(x, ">")) fx_next(x); if (fx_is(x, ">")) fx_next(x); fx_skip(x, '{', '}'); char *end = x->k ? x->s : x->p; for (char *q = start; q < end; q++) if (*q != '\n') e->source[q - e->text] = ' '; continue; } // đọc ở lượt hai, khi mọi hàm và biến đã biết
        if (fx_eat(x,"struct")) {
            if (e->ntypes==64 || x->k!=1) { fx_fail(x,"invalid struct"); break; }
            Par *def=e->types+e->ntypes++; def->name=keep(e,x->t); fx_next(x); fx_need(x,"{");
            while (x->k && !fx_is(x,"}")) {
                if (!fx_decl(x,&def->kid,&def->nkid,true)) { fx_fail(x,"unsupported field"); break; }
            }
            fx_need(x,"}"); fx_need(x,";");
            for (int i=0;i<def->nkid;i++) {
                Par *m=def->kid+i;
                if (m->cls>=PC_OBJ || m->bytes>1048576-def->bytes) { fx_fail(x,"unsupported field"); break; }
                def->bytes+=m->bytes;
            }
            if (!def->bytes) fx_fail(x,"empty struct");
            continue;
        }
        if (fx_is(x, "cbuffer")) { while (x->k && !fx_is(x, "{")) fx_next(x); fx_skip(x, '{', '}'); while (x->k && !fx_is(x, ";")) fx_next(x); continue; } if (fx_is(x, "typedef")) { while (x->k && !fx_is(x, ";")) fx_next(x); continue; }
        if (!fx_decl(x, &e->par, &e->np, false)) { while (x->k && !fx_is(x, "(") && !fx_is(x, ";") && !fx_is(x, "=")) fx_next(x); if (fx_is(x, "(")) { fx_skip(x, '(', ')'); while (x->k && !fx_is(x, "{") && !fx_is(x, ";")) fx_next(x); if (fx_is(x, "{")) fx_skip(x, '{', '}'); } else while (x->k && !fx_is(x, ";")) fx_next(x); }
    }
    if (x->err[0]) return; x->p = e->text; fx_next(x);
    while (x->k) { if (fx_is(x, "{")) { fx_skip(x, '{', '}'); continue; } if (!fx_isi(x, "technique")) { fx_next(x); continue; } fx_next(x); Tech *q = realloc(e->tech, sizeof(Tech) * (size_t)(e->nt + 1)); if (!q) return; e->tech = q; Tech *t = &q[e->nt++]; *t = (Tech){ 0 }; t->name = ""; if (x->k == 1) { t->name = keep(e, x->t); fx_next(x); } if (fx_is(x, "<")) t->ann = fx_annot(x, &t->nann); fx_need(x, "{"); while (x->k && !fx_is(x, "}")) { if (!fx_isi(x, "pass")) { fx_fail(x, "syntax error: expected 'pass' near '%s'", x->t); break; } fx_pass(x, t); } fx_need(x, "}"); }
}
static void eff_free(Eff *e) {
    for (int i=0;i<e->ntypes;i++) {
        Par *p=e->types+i; for (int j=0;j<p->nkid;j++) free(p->kid[j].val);
        par_free(p->kid,p->nkid);
    }
    if (e->pool) pool_drop(e->pool);
    for (int i = 0; i < e->np; i++) { if (!e->par[i].pooled && e->par[i].type >= PT_TEXTURE && e->par[i].type < PT_SAMPLER) for (u32 k = 0; k < e->par[i].bytes / 8; k++) { void *t; memcpy(&t, e->par[i].val + 8 * k, 8); rel(t); } if (!e->par[i].pooled) free(e->par[i].val); for (int k = 0; k < e->par[i].nann; k++) free(e->par[i].ann[k].val); } par_free(e->par, e->np); for (int i = 0; i < e->nt; i++) { Tech *t = &e->tech[i]; for (int k = 0; k < t->np; k++) { Pass *p = &t->pass[k]; rel(p->vs); rel(p->ps); free(p->vcode); free(p->pcode); ct_del(p->vc); ct_del(p->pc); free(p->st); for (int z = 0; z < p->nann; z++) free(p->ann[z].val); par_free(p->ann, p->nann); } for (int z = 0; z < t->nann; z++) free(t->ann[z].val); par_free(t->ann, t->nann); free(t->pass); } free(e->tech); for (int i = 0; i < e->ns; i++) free(e->samp[i].st); free(e->samp); for (int i = 0; i < e->nstr; i++) free(e->str[i]); free(e->str); free(e->text); free(e->source); rel(e->block); rel(e->mgr); rel(e->dev); free(e); }
#define EF Eff *e = P(Eff, 0)
F(ef_qi) { void **o = P(void *, 2); if (!o) return E_INVALIDARG; EF; e->ref++; *o = e; return 0; }
F(ef_add) { return (u32)++P(Eff, 0)->ref; }
F(ef_rel) { EF; int k = --e->ref; if (!k) eff_free(e); return (u32)k; }
static Par *ep(Eff *e, const void *h) { if (!h || (uintptr_t)h < 65536) return NULL; if (par_in(e->par, e->np, h)) return (Par *)(uintptr_t)h; for (int i = 0; i < e->nt; i++) { if (par_in(e->tech[i].ann, e->tech[i].nann, h)) return (Par *)(uintptr_t)h; for (int k = 0; k < e->tech[i].np; k++) if (par_in(e->tech[i].pass[k].ann, e->tech[i].pass[k].nann, h)) return (Par *)(uintptr_t)h; if ((void *)&e->tech[i] == h) return NULL; } const char *s = h; const char *at = strchr(s, '@'); if (at) { char b[128]; size_t l = (size_t)(at - s); if (l >= sizeof b) return NULL; memcpy(b, s, l); b[l] = 0; Par *p = par_find(e->par, e->np, b); return p ? par_find(p->ann, p->nann, at + 1) : NULL; } return par_find(e->par, e->np, s); }
static Tech *et(Eff *e, const void *h) { if (!h || (uintptr_t)h < 65536) return NULL; for (int i = 0; i < e->nt; i++) if ((void *)&e->tech[i] == h) return &e->tech[i]; if (par_in(e->par, e->np, h)) return NULL; for (int i = 0; i < e->nt; i++) if (!strcmp(e->tech[i].name, h)) return &e->tech[i]; return NULL; }
static Pass *epass(Eff *e, const void *h) { for (int i = 0; i < e->nt; i++) for (int k = 0; k < e->tech[i].np; k++) if ((void *)&e->tech[i].pass[k] == h) return &e->tech[i].pass[k]; return NULL; }
F(ef_desc) { EF; struct { const char *cr; u32 np, nt, nf; } *d = P(void, 1); if (!d) return INVALIDCALL; d->cr = "Vigil HLSL Shader Compiler 1.0"; d->np = (u32)e->np; d->nt = (u32)e->nt; d->nf = 0; return 0; }
F(ef_pdesc) { EF; Par *p = ep(e, P(void, 1)); struct { const char *n, *s; u32 v[9]; } *d = P(void, 2); if (!p || !d) return INVALIDCALL; d->n = p->name; d->s = p->sem; u32 v[9] = { p->cls, p->type, p->cls == PC_OBJ ? 0 : p->rows, p->cls == PC_OBJ ? 0 : p->cols, p->elems, (u32)p->nann, p->members, p->flags, p->bytes }; memcpy(d->v, v, 36); return 0; }
F(ef_tdesc) { EF; Tech *t = et(e, P(void, 1)); struct { const char *n; u32 p, a; } *d = P(void, 2); if (!t || !d) return INVALIDCALL; d->n = t->name; d->p = (u32)t->np; d->a = (u32)t->nann; return 0; }
F(ef_psdesc) { EF; Pass *p = epass(e, P(void, 1)); struct { const char *n; u32 a; void *v, *f; } *d = P(void, 2); if (!p || !d) return INVALIDCALL; d->n = p->name; d->a = (u32)p->nann; d->v = p->vcode; d->f = p->pcode; return 0; }
F(ef_bad) { (void)c; return INVALIDCALL; }
F(ef_null) { (void)c; return 0; }
F(ef_element) { EF; Par *p=ep(e,P(void,1)); return p && U32(2)<p->elems?(u64)&p->kid[U32(2)]:0; }
F(ef_param) { EF; Par *p=ep(e,P(void,1)); if (p) return U32(2)<(u32)p->nkid?(u64)&p->kid[U32(2)]:0; u32 i = U32(2); return (u64)(!P(void, 1) && i < (u32)e->np ? &e->par[i] : NULL); }
F(ef_pname) { EF; Par *p=ep(e,P(void,1)); if (p && P(char,2)) return (u64)par_find(p->kid,p->nkid,P(char,2)); return (u64)(P(char, 2) && !P(void, 1) ? par_find(e->par, e->np, P(char, 2)) : NULL); }
F(ef_psem) { EF; if (P(char, 2) && !P(void, 1)) for (int i = 0; i < e->np; i++) if (e->par[i].sem && !strcasecmp(e->par[i].sem, P(char, 2))) return (u64)&e->par[i]; return 0; }
F(ef_tech) { EF; return (u64)(U32(1) < (u32)e->nt ? &e->tech[U32(1)] : NULL); }
F(ef_techn) { return (u64)(P(void, 1) ? et(P(Eff, 0), P(void, 1)) : NULL); }
F(ef_pass) { Tech *t = et(P(Eff, 0), P(void, 1)); return (u64)(t && U32(2) < (u32)t->np ? &t->pass[U32(2)] : NULL); }
F(ef_passn) { Tech *t = et(P(Eff, 0), P(void, 1)); if (t && P(char, 2)) for (int i = 0; i < t->np; i++) if (!strcmp(t->pass[i].name, P(char, 2))) return (u64)&t->pass[i]; return 0; }
static Par *anns(Eff *e, const void *h, int *n) { Tech *t = et(e, h); if (t) { *n = t->nann; return t->ann; } Pass *q = epass(e, h); if (q) { *n = q->nann; return q->ann; } Par *p = ep(e, h); *n = p ? p->nann : 0; return p ? p->ann : NULL; }
F(ef_ann) { int n; Par *l = anns(P(Eff, 0), P(void, 1), &n); return (u64)(U32(2) < (u32)n ? &l[U32(2)] : NULL); }
F(ef_annn) { int n; Par *l = anns(P(Eff, 0), P(void, 1), &n); return (u64)(P(char, 2) ? par_find(l, n, P(char, 2)) : NULL); }
#define EPN EF; Par *p = ep(e, P(void, 1)); if (!p || p->cls >= PC_OBJ) return INVALIDCALL; u32 ne = p->elems ? p->elems : 1, rc = p->rows * p->cols; (void)ne; (void)rc
static double get_num(const Par *p, u32 i) { return p->type == PT_FLOAT ? (double)num_f(p->val, i, 3) : (double)(i32)g4(p->val + 4 * (size_t)i); }
F(ef_setv) { EF; Par *p = ep(e, P(void, 1)); if (!p || !P(void, 2)) return INVALIDCALL; u32 n = U32(3) < p->bytes ? U32(3) : p->bytes; if (p->cls == PC_OBJ) { if (p->type >= PT_TEXTURE && p->type < PT_SAMPLER) for (u32 i = 0; i < n / 8; i++) { void *a, *b = P(void *, 2)[i]; memcpy(&a, p->val + 8 * i, 8); addref(b); rel(a); memcpy(p->val + 8 * i, &b, 8); } return 0; } memcpy(p->val, P(void, 2), n); return 0; }
F(ef_getv) { EF; Par *p = ep(e, P(void, 1)); if (!p || !P(void, 2)) return INVALIDCALL; memcpy(P(void, 2), p->val, U32(3) < p->bytes ? U32(3) : p->bytes); return 0; }
F(ef_setb) { EPN; for (u32 i = 0; i < ne * rc; i++) put_num(p->val + 4 * i, p->type, U32(2) != 0); return 0; }
F(ef_seti) { EPN; if (rc > 1 && p->type == PT_FLOAT) { u32 v = U32(2); static const u8 sh[4] = { 16, 8, 0, 24 }; for (u32 i = 0; i < 4 && i < rc; i++) put_num(p->val + 4 * i, 3, (v >> sh[i] & 255) / 255.0); return 0; } put_num(p->val, p->type, I32(2)); return 0; }
F(ef_setf) { EPN; put_num(p->val, p->type, argf(c, 2)); return 0; }
static u64 set_arr(Cpu *c, int kind) { EPN; if (!P(void, 2)) return INVALIDCALL; for (u32 i = 0; i < U32(3) && i < ne * rc; i++) put_num(p->val + 4 * i, p->type, (double)num_f(P(void, 2), i, kind)); return 0; }
static u64 get_arr(Cpu *c, int kind, u32 n) { EPN; if (!P(void, 2)) return INVALIDCALL; for (u32 i = 0; i < n && i < ne * rc; i++) put_num(P(u8, 2) + 4 * (size_t)i, (u32)kind, get_num(p, i)); return 0; }
F(ef_setba) { return set_arr(c, 1); } F(ef_setia) { return set_arr(c, 2); } F(ef_setfa) { return set_arr(c, 3); } F(ef_getb) { return get_arr(c, 1, 1); } F(ef_geti) { return get_arr(c, 2, 1); } F(ef_getf) { return get_arr(c, 3, 1); } F(ef_getba) { return get_arr(c, 1, U32(3)); } F(ef_getia) { return get_arr(c, 2, U32(3)); } F(ef_getfa) { return get_arr(c, 3, U32(3)); }
static u64 vecs(Cpu *c, u32 n, bool set) { EPN; float *v = P(float, 2); if (!v || p->cls > PC_VECTOR) return INVALIDCALL; for (u32 i = 0; i < n && i < ne; i++) for (u32 k = 0; k < 4; k++) if (k < rc) { if (set) put_num(p->val + 4 * (i * rc + k), p->type, v[i * 4 + k]); else v[i * 4 + k] = (float)get_num(p, i * rc + k); } else if (!set) v[i * 4 + k] = 0; return 0; }
F(ef_setvec) { return vecs(c, 1, true); } F(ef_getvec) { return vecs(c, 1, false); } F(ef_setveca) { return vecs(c, U32(3), true); } F(ef_getveca) { return vecs(c, U32(3), false); }
static u64 mats(Cpu *c, u32 n, bool set, bool ptr, bool tr) { EPN; if (!P(void, 2) || (p->cls != PC_MROW && p->cls != PC_MCOL)) return INVALIDCALL; for (u32 i = 0; i < n && i < ne; i++) { M4 *m = ptr ? P(M4 *, 2)[i] : P(M4, 2) + i; if (!set) memset(m, 0, sizeof *m); for (u32 y = 0; y < p->rows; y++) for (u32 x = 0; x < p->cols; x++) { float *f = tr ? &m->m[x][y] : &m->m[y][x]; u32 at = i * rc + y * p->cols + x; if (set) put_num(p->val + 4 * at, p->type, *f); else *f = (float)get_num(p, at); } } return 0; }
#define MT(n, k, s, q, t) F(ef_##n) { return mats(c, k, s, q, t); }
MT(sm, 1, true, false, false) MT(gm, 1, false, false, false) MT(sma, U32(3), true, false, false) MT(gma, U32(3), false, false, false) MT(smp, U32(3), true, true, false) MT(gmp, U32(3), false, true, false) MT(smt, 1, true, false, true) MT(gmt, 1, false, false, true) MT(smta, U32(3), true, false, true) MT(gmta, U32(3), false, false, true) MT(smtp, U32(3), true, true, true) MT(gmtp, U32(3), false, true, true)
F(ef_setstr) { EF; Par *p = ep(e, P(void, 1)); if (!p || p->type != PT_STRING || !P(char, 2)) return INVALIDCALL; char *s = keep(e, P(char, 2)); memcpy(p->val, &s, 8); return 0; }
F(ef_getstr) { Par *p = ep(P(Eff, 0), P(void, 1)); if (!p || p->type != PT_STRING || !P(void, 2)) return INVALIDCALL; memcpy(P(void, 2), p->val, 8); return 0; }
F(ef_settex) { EF; Par *p = ep(e, P(void, 1)); if (!p || p->type < PT_TEXTURE || p->type >= PT_SAMPLER) return INVALIDCALL; void *a, *b = P(void, 2); memcpy(&a, p->val, 8); addref(b); rel(a); memcpy(p->val, &b, 8); return 0; }
F(ef_gettex) { Par *p = ep(P(Eff, 0), P(void, 1)); if (!p || p->type < PT_TEXTURE || p->type >= PT_SAMPLER || !P(void *, 2)) return INVALIDCALL; void *a; memcpy(&a, p->val, 8); addref(a); *P(void *, 2) = a; return 0; }
F(ef_settech) { EF; Tech *t = et(e, P(void, 1)); if (!t) return INVALIDCALL; e->cur = (int)(t - e->tech); return 0; }
F(ef_curtech) { EF; return (u64)(e->nt ? &e->tech[e->cur] : NULL); }
static u32 tech_ready(Eff *e, Tech *t) { for (int i = 0; i < t->np; i++) { Pass *p = &t->pass[i]; if (p->vcode && !p->vs) { u32 r = CALL(e->dev, 91, (u64)p->vcode, (u64)&p->vs); if (r) return r; } if (p->pcode && !p->ps) { u32 r = CALL(e->dev, 106, (u64)p->pcode, (u64)&p->ps); if (r) return r; } } return 0; }
F(ef_valid) { EF; Tech *t = et(e, P(void, 1)); return t ? tech_ready(e, t) : INVALIDCALL; }
F(ef_nextvalid) { EF; void **o = P(void *, 2); if (!o) return INVALIDCALL; Tech *t = P(void, 1) ? et(e, P(void, 1)) : NULL; for (int i = t ? (int)(t - e->tech) + 1 : 0; i < e->nt; i++) if (!tech_ready(e, &e->tech[i])) { *o = &e->tech[i]; return 0; } *o = NULL; return 1; }
F(ef_used) { EF; Par *p = ep(e, P(void, 1)); Tech *t = et(e, P(void, 2)); if (!p || !t) return 0; for (int i = 0; i < t->np; i++) { Ctab *q[2] = { t->pass[i].vc, t->pass[i].pc }; for (int k = 0; k < 2; k++) if (q[k] && par_find(q[k]->par, q[k]->n, p->name)) return 1; } return 0; }
F(ef_begin) { EF; if (P(u32, 1)) *P(u32, 1) = e->nt ? (u32)e->tech[e->cur].np : 0; if (!e->nt) return INVALIDCALL; u32 r = tech_ready(e, &e->tech[e->cur]); if (r) return r; if (!(U32(2) & 1)) { if (!e->block) CALL(e->dev, 59, 1, (u64)&e->block); else CALL0(e->block, 4); } else if (e->block) { rel(e->block); e->block = NULL; } e->begun = true; e->pass = -1; return 0; }
static u32 st_val(const St *s) { if (!s->ref) return s->val; const Par *p = s->ref; if (!p->val || p->cls >= PC_OBJ) return 0; bool fl = false; for (int i = 0; i < COUNT(rsn) && !s->kind; i++) if (rsn[i].id == s->state && rsn[i].cat == 'f') fl = true; if (s->kind == 2 && s->state == 8) fl = true; u32 v; memcpy(&v, p->val, 4); if (p->cols >= 3 && p->type == PT_FLOAT && !fl) { float c4[4] = { num_f(p->val, 0, 3), num_f(p->val, 1, 3), num_f(p->val, 2, 3), p->cols > 3 ? num_f(p->val, 3, 3) : 1 }; px_put(21, (u8 *)&v, c4); return v; } return p->type == PT_FLOAT && !fl ? (u32)(i32)num_f(p->val, 0, 3) : v; }
static void set_samp(Eff *e, u32 reg, const Par *p) { if (p->samp < 0) return; const Samp *m = &e->samp[p->samp]; for (int i = 0; i < m->n; i++) { const St *s = &m->st[i]; if (s->kind == 5) { void *t = NULL; if (s->ref && s->ref->val) memcpy(&t, s->ref->val, 8); CALL(e->dev, 65, reg, (u64)t); } else if (s->kind == 2) CALL(e->dev, 69, reg, s->state, st_val(s)); } }
static void consts(Eff *e, Ctab *t) { if (!t) return; bool vs = t->ver >> 16 == 0xfffe; for (int i = 0; i < t->n; i++) { Par *q = &t->par[i], *p = par_find(e->par, e->np, q->name); if (!p) continue; if (q->set == 3) { set_samp(e, (vs ? 257 : 0) + q->reg, p); continue; } if (p->val && p->cls != PC_OBJ) upload(e->dev, t->ver, q, p->val, p->type == PT_BOOL ? 1 : p->type == PT_INT ? 2 : 3, p->cols, p->bytes / 4, 2); } }
static void commit(Eff *e) { if (e->pass < 0 || !e->nt) return; Pass *p = &e->tech[e->cur].pass[e->pass]; consts(e, p->vc); consts(e, p->pc); }
F(ef_bpass) { EF; if (!e->begun || U32(1) >= (u32)e->tech[e->cur].np) return INVALIDCALL; e->pass = I32(1); Pass *p = &e->tech[e->cur].pass[e->pass]; if (p->has_vs) CALL(e->dev, 92, (u64)p->vs); if (p->has_ps) CALL(e->dev, 107, (u64)p->ps); for (int i = 0; i < p->nst; i++) { St *s = &p->st[i]; if (s->kind == 0) CALL(e->dev, 57, s->state, st_val(s)); else if (s->kind == 1) CALL(e->dev, 67, s->idx, s->state, st_val(s)); else if (s->kind == 2) CALL(e->dev, 69, s->idx, s->state, st_val(s)); else { void *t = NULL; if (s->ref && s->ref->val) memcpy(&t, s->ref->val, 8); CALL(e->dev, 65, s->idx, (u64)t); } } commit(e); return 0; }
F(ef_commit) { commit(P(Eff, 0)); return 0; }
F(ef_epass) { P(Eff, 0)->pass = -1; return 0; }
F(ef_end) { EF; if (e->begun && e->block) CALL0(e->block, 5); e->begun = false; return 0; }
F(ef_dev) { EF; if (!P(void *, 1)) return INVALIDCALL; addref(e->dev); *P(void *, 1) = e->dev; return 0; }
F(ef_lost) { EF; rel(e->block); e->block = NULL; return 0; }
F(ef_pool) { EF; if (!P(void *,1)) return INVALIDCALL; if (e->pool) e->pool->ref++; *P(void *,1)=e->pool; return 0; }
F(ef_getsm) { if (P(void *, 1)) *P(void *, 1) = NULL; return 0; }
F(ef_raw) { EF; Par *p = ep(e, P(void, 1)); if (!p || !P(void, 2) || p->cls >= PC_OBJ) return INVALIDCALL; u32 off = U32(3), n = U32(4); if (off < p->bytes) memcpy(p->val + off, P(void, 2), n < p->bytes - off ? n : p->bytes - off); return 0; }
static u32 effect_new(void *dev, const char *s, size_t n, const char *file, const void *defs, void *inc, u32 flags, FxPool *pool, void **out, void **errs);
F(ef_clone) { EF; u32 r = effect_new(P(void, 1), e->text, e->binary?e->binary:strlen(e->text), NULL, NULL, NULL, e->flags,e->pool, P(void *, 2), NULL); if (!r) { Eff *d = *P(void *, 2); for (int i = 0; i < e->np && i < d->np; i++) { if (e->par[i].pooled) continue; if (e->par[i].cls != PC_OBJ) memcpy(d->par[i].val, e->par[i].val, e->par[i].bytes); else if (e->par[i].type >= PT_TEXTURE && e->par[i].type < PT_SAMPLER) { void *t; memcpy(&t, e->par[i].val, 8); addref(t); memcpy(d->par[i].val, &t, 8); } } } return r; }
static u32 effect_new(void *dev, const char *s, size_t n, const char *file, const void *defs, void *inc, u32 flags, FxPool *pool, void **out, void **errs) {
    if (errs) *errs = NULL; if (out) *out = NULL; if (!dev || !s || !out) return INVALIDCALL; bool bin=n>=4 && (g4((const u8 *)s)==0xfeff0901 || g4((const u8 *)s)==0xbcf00bcf);
    if (pool && pool->vt!=fx_pool_vt()) return INVALIDCALL;
    void *b = NULL; size_t z = 0; char *m = NULL; if (bin) { b=calloc(1,n+1); if (!b) return E_OUTOFMEMORY; memcpy(b,s,n); } else if (hlsl_preprocess(s, n, file, defs, inc, &b, &z, &m)) { if (m) set_blob(errs, m, strlen(m) + 1); return INVALIDDATA; } free(m); Eff *e = calloc(1, sizeof *e); if (!e) { free(b); return E_OUTOFMEMORY; } e->ref = 1; e->pass = -1; e->text = b; e->source = strdup(b); e->slen = strlen(b); e->dev = dev; e->flags = flags; addref(dev);
    Fx x = { .e = e, .p = e->text, .flags = flags };
    if (bin) { e->binary=n; if (!fx_binary(e,b,n)) fx_fail(&x,"invalid or unsupported .fxo"); }
    else fx_parse(&x);
    if (pool) { e->pool=pool; pool->ref++; }
    for (int i=0;!x.err[0] && i<e->np;i++) {
        Par *p=e->par+i;
        if ((pool && !fx_share(pool,p)) || !fx_children(p,p->layout)) fx_fail(&x,"unsupported shared type or allocation failure");
    }
    if (x.err[0]) { log_api("effect: %s", x.err); set_blob(errs, strdup(x.err), strlen(x.err) + 1); eff_free(e); return INVALIDDATA; }
    static const ApiFn f[] = { ef_qi, ef_add, ef_rel, ef_desc, ef_pdesc, ef_tdesc, ef_psdesc, ef_bad, ef_param, ef_pname, ef_psem, ef_element, ef_tech, ef_techn, ef_pass, ef_passn, ef_null, ef_null, ef_ann, ef_annn, ef_setv, ef_getv, ef_setb, ef_getb, ef_setba, ef_getba, ef_seti, ef_geti, ef_setia, ef_getia, ef_setf, ef_getf, ef_setfa, ef_getfa, ef_setvec, ef_getvec, ef_setveca, ef_getveca, ef_sm, ef_gm, ef_sma, ef_gma, ef_smp, ef_gmp, ef_smt, ef_gmt, ef_smta, ef_gmta, ef_smtp, ef_gmtp, ef_setstr, ef_getstr, ef_settex, ef_gettex, ef_bad, ef_bad, ef_bad,
        ef_pool, ef_settech, ef_curtech, ef_valid, ef_nextvalid, ef_used, ef_begin, ef_bpass, ef_commit, ef_epass, ef_end, ef_dev, ef_lost, ef_null, ef_bad, ef_getsm, ef_bad, ef_null, ef_bad, ef_bad, ef_clone, ef_raw }; e->vt = com_vtable("ID3DXEffect", f, COUNT(f)); *out = e; return 0;
}
F(x_eff) { return effect_new(P(void, 0), P(char, 1), U32(2), NULL, P(void, 3), P(void, 4), U32(5), P(FxPool, 6), P(void *, 7), P(void *, 8)); }
F(x_eff_ex) { return effect_new(P(void, 0), P(char, 1), U32(2), NULL, P(void, 3), P(void, 4), U32(6), P(FxPool, 7), P(void *, 8), P(void *, 9)); }
static u64 eff_file(Cpu *c, bool w, int k) { char f[2048]; size_t n; u8 *s = file_all(arg(c, 1), w, &n, f, sizeof f); if (!s) return INVALIDDATA; u32 r = effect_new(P(void, 0), (char *)s, n, f, P(void, 2), P(void, 3) ? P(void, 3) : (void *)1, U32(4 + k), P(FxPool, 5 + k), P(void *, 6 + k), P(void *, 7 + k)); free(s); return r; }
F(x_eff_fa) { return eff_file(c, false, 0); }
F(x_eff_fw) { return eff_file(c, true, 0); }
F(x_eff_fxa) { return eff_file(c, false, 1); }
F(x_eff_fxw) { return eff_file(c, true, 1); }
static u64 eff_res(Cpu *c, bool w) { u32 n; const u8 *p = gui_resource(arg(c, 1), 10, arg(c, 2), w, &n); return p ? effect_new(P(void, 0), (const char *)p, n, NULL, P(void, 3), P(void, 4), U32(5), P(FxPool, 6), P(void *, 7), P(void *, 8)) : INVALIDDATA; }
F(x_eff_ra) { return eff_res(c, false); }
F(x_eff_rw) { return eff_res(c, true); }

// ======== sprite, đường thẳng, chữ ========
typedef struct { float x, y, z; u32 c; float u, v; } SVx;
typedef struct { u64 vt; _Atomic int ref; void *dev, *block; M4 m; u32 flags; bool on; SVx *vx; int n, cap; void *tex; } Spr;
static void spr_state(void *dev, u32 flags) { // trạng thái vẽ 2D có trộn alpha
    static const u32 rsv[][2] = { { 7, 0 }, { 8, 3 }, { 9, 2 }, { 14, 0 }, { 15, 1 }, { 19, 5 }, { 20, 6 }, { 22, 1 }, { 24, 0 }, { 25, 5 }, { 27, 1 }, { 28, 0 }, { 29, 0 }, { 52, 0 }, { 136, 1 }, { 137, 0 }, { 151, 0 }, { 152, 0 }, { 168, 15 }, { 171, 1 }, { 174, 0 }, { 206, 0 } }; for (int i = 0; i < COUNT(rsv); i++) CALL(dev, 57, rsv[i][0], rsv[i][0] == 27 && !(flags & 16) ? 0 : rsv[i][0] == 15 && !(flags & 16) ? 0 : rsv[i][1]);
    static const u32 tsv[][2] = { { 1, 4 }, { 2, 2 }, { 3, 0 }, { 4, 4 }, { 5, 2 }, { 6, 0 }, { 11, 0 }, { 24, 0 } }; for (int i = 0; i < COUNT(tsv); i++) CALL(dev, 67, 0, tsv[i][0], tsv[i][1]); CALL(dev, 67, 1, 1, 1); CALL(dev, 67, 1, 4, 1); static const u32 ssv[][2] = { { 1, 3 }, { 2, 3 }, { 5, 2 }, { 6, 2 }, { 7, 2 }, { 11, 0 } }; for (int i = 0; i < COUNT(ssv); i++) CALL(dev, 69, 0, ssv[i][0], ssv[i][1]); CALL(dev, 92, 0); CALL(dev, 107, 0); CALL(dev, 89, 0x142);
}
static void spr_flush(Spr *s) { if (!s->n) return; CALL(s->dev, 65, 0, (u64)s->tex); if (!(s->flags & 4)) CALL(s->dev, 89, 0x142); CALL(s->dev, 83, 4, (u32)s->n / 3, (u64)s->vx, sizeof(SVx)); s->n = 0; }
#define SP Spr *s = P(Spr, 0)
F(sp_qi) { void **o = P(void *, 2); if (!o) return E_INVALIDARG; SP; s->ref++; *o = s; return 0; }
F(sp_add) { return (u32)++P(Spr, 0)->ref; }
F(sp_rel) { SP; int k = --s->ref; if (!k) { rel(s->block); rel(s->tex); rel(s->dev); free(s->vx); free(s); } return (u32)k; }
F(sp_dev) { SP; if (!P(void *, 1)) return INVALIDCALL; addref(s->dev); *P(void *, 1) = s->dev; return 0; }
F(sp_getm) { *P(M4, 1) = P(Spr, 0)->m; return 0; }
F(sp_setm) { SP; if (!P(M4, 1)) return INVALIDCALL; s->m = *P(M4, 1); return 0; }
F(sp_zero) { (void)c; return 0; }
static u32 spr_begin(Spr *s, u32 fl) {
    if (s->on) return INVALIDCALL; s->flags = fl; if (!(fl & 1)) { if (!s->block) CALL(s->dev, 59, 1, (u64)&s->block); else CALL0(s->block, 4); } if (!(fl & 2)) spr_state(s->dev, fl); else CALL(s->dev, 89, 0x142);
    if (!(fl & 4)) { Vp v; CALL(s->dev, 48, (u64)&v); M4 id = m_id(), p = ortho((float)v.x + 0.5f, (float)(v.x + v.w) + 0.5f, (float)(v.y + v.h) + 0.5f, (float)v.y + 0.5f, 0, 1, false); CALL(s->dev, 44, 256, (u64)&id); CALL(s->dev, 44, 2, (u64)&id); CALL(s->dev, 44, 3, (u64)&p); } s->on = true; return 0;
}
F(sp_begin) { return spr_begin(P(Spr, 0), U32(1)); }
static u32 spr_draw(Spr *s, void *tex, const Rc *r, const V3 *ctr, const V3 *pos, u32 col) {
    if (!s->on || !tex) return INVALIDCALL; SDesc d; if (CALL(tex, 17, 0, (u64)&d)) return INVALIDCALL; Rc f = r ? *r : (Rc){ 0, 0, (i32)d.w, (i32)d.h }; if (s->tex != tex) { spr_flush(s); addref(tex); rel(s->tex); s->tex = tex; } if (s->n + 6 > s->cap) { int k = s->cap ? s->cap * 2 : 384; if (k > 60000) { spr_flush(s); } else { SVx *q = realloc(s->vx, sizeof(SVx) * (size_t)k); if (!q) return E_OUTOFMEMORY; s->vx = q; s->cap = k; } }
    float w = (float)(f.r - f.l), h = (float)(f.b - f.t), ox = (pos ? pos->x : 0) - (ctr ? ctr->x : 0), oy = (pos ? pos->y : 0) - (ctr ? ctr->y : 0), oz = (pos ? pos->z : 0) - (ctr ? ctr->z : 0); static const u8 ix[6] = { 0, 1, 2, 0, 2, 3 }, cx[4] = { 0, 1, 1, 0 }, cy[4] = { 0, 0, 1, 1 };
    for (int i = 0; i < 6; i++) { int k = ix[i]; V3 p = coord((V3){ ox + w * cx[k], oy + h * cy[k], oz }, &s->m); s->vx[s->n++] = (SVx){ p.x, p.y, p.z, col, (float)(cx[k] ? f.r : f.l) / (float)d.w, (float)(cy[k] ? f.b : f.t) / (float)d.h }; } return 0;
}
F(sp_draw) { return spr_draw(P(Spr, 0), P(void, 1), P(Rc, 2), P(V3, 3), P(V3, 4), U32(5)); }
F(sp_flush) { SP; if (!s->on) return INVALIDCALL; spr_flush(s); return 0; }
static u32 spr_end(Spr *s) { if (!s->on) return INVALIDCALL; spr_flush(s); s->on = false; if (!(s->flags & 1) && s->block) CALL0(s->block, 5); rel(s->tex); s->tex = NULL; return 0; }
F(sp_end) { return spr_end(P(Spr, 0)); }
F(sp_lost) { SP; rel(s->block); s->block = NULL; rel(s->tex); s->tex = NULL; s->n = 0; return 0; }
static Spr *spr_new(void *dev) { Spr *s = calloc(1, sizeof *s); if (!s) return NULL; static const ApiFn f[] = { sp_qi, sp_add, sp_rel, sp_dev, sp_getm, sp_setm, sp_zero, sp_zero, sp_begin, sp_draw, sp_flush, sp_end, sp_lost, sp_zero }; s->vt = com_vtable("ID3DXSprite", f, COUNT(f)); s->ref = 1; s->dev = dev; addref(dev); s->m = m_id(); return s; }
F(x_sprite) { if (!P(void, 0) || !P(void *, 1)) return INVALIDCALL; return (*P(void *, 1) = spr_new(P(void, 0))) ? 0 : E_OUTOFMEMORY; }
typedef struct { u64 vt; _Atomic int ref; void *dev, *block; float w; bool on; } Lin;
F(ln_qi) { void **o = P(void *, 2); if (!o) return E_INVALIDARG; P(Lin, 0)->ref++; *o = P(void, 0); return 0; }
F(ln_add) { return (u32)++P(Lin, 0)->ref; }
F(ln_rel) { Lin *l = P(Lin, 0); int k = --l->ref; if (!k) { rel(l->block); rel(l->dev); free(l); } return (u32)k; }
F(ln_dev) { addref(P(Lin, 0)->dev); *P(void *, 1) = P(Lin, 0)->dev; return 0; }
static void ln_st(Lin *l) { if (!l->block) CALL(l->dev, 59, 1, (u64)&l->block); else CALL0(l->block, 4); spr_state(l->dev, 16); CALL(l->dev, 65, 0, 0); CALL(l->dev, 67, 0, 1, 3); CALL(l->dev, 67, 0, 4, 3); CALL(l->dev, 57, 15, 0); }
F(ln_begin) { Lin *l = P(Lin, 0); if (l->on) return INVALIDCALL; ln_st(l); l->on = true; return 0; }
F(ln_end) { Lin *l = P(Lin, 0); if (!l->on) return INVALIDCALL; l->on = false; if (l->block) CALL0(l->block, 5); return 0; }
static u64 ln_go(Lin *l, const V2 *v, const V3 *v3, const M4 *m, u32 n, u32 col) {
    if ((!v && !v3) || n < 2) return INVALIDCALL; bool own = !l->on; if (own) ln_st(l); Vp vp = { 0 }; if (v3) CALL(l->dev, 48, (u64)&vp); CALL(l->dev, 89, 0x44); struct { float x, y, z, w; u32 c; } q[4]; float h = l->w / 2;
    for (u32 i = 0; i + 1 < n; i++) { V2 a, b; if (v3) { V3 p = proj(v3[i], &vp, m), r = proj(v3[i + 1], &vp, m); a = (V2){ p.x, p.y }; b = (V2){ r.x, r.y }; } else { a = v[i]; b = v[i + 1]; } float dx = b.x - a.x, dy = b.y - a.y, k = sqrtf(dx * dx + dy * dy); if (k == 0) continue; float nx = -dy / k * h, ny = dx / k * h; const V2 p[4] = { { a.x + nx, a.y + ny }, { b.x + nx, b.y + ny }, { a.x - nx, a.y - ny }, { b.x - nx, b.y - ny } }; for (int j = 0; j < 4; j++) { q[j].x = p[j].x; q[j].y = p[j].y; q[j].z = 0; q[j].w = 1; q[j].c = col; } CALL(l->dev, 83, 5, 2, (u64)q, 20); } if (own && l->block) CALL0(l->block, 5); return 0;
}
F(ln_draw) { return ln_go(P(Lin, 0), P(V2, 1), NULL, NULL, U32(2), U32(3)); }
F(ln_drawt) { return ln_go(P(Lin, 0), NULL, P(V3, 1), P(M4, 3), U32(2), U32(4)); }
F(ln_zero) { (void)c; return 0; }
F(ln_ones) { (void)c; return 0xffffffff; }
F(ln_f1) { return retf(c, 1); }
F(ln_setw) { if (!(argf(c, 1) > 0)) return INVALIDCALL; P(Lin, 0)->w = argf(c, 1); return 0; }
F(ln_getw) { return retf(c, P(Lin, 0)->w); }
F(ln_lost) { Lin *l = P(Lin, 0); rel(l->block); l->block = NULL; return 0; }
F(x_line) { if (!P(void, 0) || !P(void *, 1)) return INVALIDCALL; Lin *l = calloc(1, sizeof *l); if (!l) return E_OUTOFMEMORY; static const ApiFn f[] = { ln_qi, ln_add, ln_rel, ln_dev, ln_begin, ln_draw, ln_drawt, ln_zero, ln_ones, ln_zero, ln_f1, ln_setw, ln_getw, ln_zero, ln_zero, ln_zero, ln_zero, ln_end, ln_lost, ln_zero }; l->vt = com_vtable("ID3DXLine", f, COUNT(f)); l->ref = 1; l->dev = P(void, 0); addref(l->dev); l->w = 1; *P(void *, 1) = l; return 0; }
// Chữ: vẽ cả câu bằng GDI của engine vào một ảnh, giữ lại làm texture, câu nào lặp lại thì dùng ảnh cũ
typedef struct { i32 h; u32 w, weight, mips; i32 italic; u8 cs, prec, qual, pitch; u16 face[32]; } FDesc;
typedef struct { u64 key; void *tex; u32 used, w, h; } FCache;
typedef struct { u64 vt; _Atomic int ref; void *dev; FDesc d; u64 dc, font; Spr *spr; FCache c[64]; u32 tick; } Font;
static u64 gcall(Cpu *c, const char *dll, const char *fn, int n, const u64 *a) { u64 f = api_address(dll, fn); return f ? guest_call(c, f, n, a) : 0; }
#define G(dll, fn, ...) gcall(c, dll, fn, (int)(sizeof((u64[]){ __VA_ARGS__ }) / 8), (u64[]){ __VA_ARGS__ })
F(fo_qi) { void **o = P(void *, 2); if (!o) return E_INVALIDARG; P(Font, 0)->ref++; *o = P(void, 0); return 0; }
F(fo_add) { return (u32)++P(Font, 0)->ref; }
static void fo_drop(Font *f) { for (int i = 0; i < 64; i++) { rel(f->c[i].tex); f->c[i] = (FCache){ 0 }; } }
F(fo_rel) { Font *f = P(Font, 0); int k = --f->ref; if (!k) { fo_drop(f); if (f->spr) rel(f->spr); G("gdi32", "DeleteDC", f->dc); G("gdi32", "DeleteObject", f->font); rel(f->dev); free(f); } return (u32)k; }
F(fo_dev) { addref(P(Font, 0)->dev); *P(void *, 1) = P(Font, 0)->dev; return 0; }
F(fo_descw) { if (!P(void, 1)) return INVALIDCALL; *P(FDesc, 1) = P(Font, 0)->d; return 0; }
F(fo_desca) { if (!P(void, 1)) return INVALIDCALL; memcpy(P(void, 1), &P(Font, 0)->d, offsetof(FDesc, face)); w2a(P(Font, 0)->d.face, -1, (char *)P(u8, 1) + offsetof(FDesc, face), 32); return 0; }
F(fo_tma) { return G("gdi32", "GetTextMetricsA", P(Font, 0)->dc, arg(c, 1)); }
F(fo_tmw) { return G("gdi32", "GetTextMetricsW", P(Font, 0)->dc, arg(c, 1)); }
F(fo_dc) { return P(Font, 0)->dc; }
F(fo_zero) { (void)c; return 0; }
F(fo_lost) { Font *f = P(Font, 0); fo_drop(f); if (f->spr) { rel(f->spr->block); f->spr->block = NULL; } return 0; }
static u64 fo_text(Cpu *c, bool wide) {
    Font *f = P(Font, 0); Spr *sp = P(Spr, 1); int n = I32(3); Rc *rc = P(Rc, 4); u32 fmt = U32(5), col = U32(6); if (!P(void, 2)) return 0; u16 *t = NULL; size_t len;
    if (wide) { len = n < 0 ? wlen(P(u16, 2)) : (size_t)n; t = malloc(len * 2 + 2); if (!t) return 0; memcpy(t, P(u16, 2), len * 2); } else { len = a2w(P(char, 2), n, NULL, 0); t = malloc(len * 2 + 2); if (!t) return 0; a2w(P(char, 2), n, t, len + 1); } t[len] = 0; if (!len) { free(t); return 0; }
    Rc z = rc ? *rc : (Rc){ 0, 0, 0, 0 }; Rc m = { 0, 0, z.r - z.l, 0 }; i32 th = (i32)G("user32", "DrawTextW", f->dc, (u64)t, len, (u64)&m, (fmt & ~0x10du) | 0x400); if (fmt & 0x400) { if (rc) { if (fmt & 2) { rc->l = rc->r - (m.r - m.l); } else if (fmt & 1) { rc->l = z.l + (z.r - z.l - m.r) / 2; rc->r = rc->l + m.r; } else rc->r = rc->l + m.r; if (fmt & 8) rc->t = rc->b - m.b; else rc->b = rc->t + m.b; } free(t); return (u64)(u32)th; }
    u32 w = (u32)(m.r > 0 ? m.r : 1), h = (u32)(m.b > 0 ? m.b : 1); if (w > 4096) w = 4096; if (h > 4096) h = 4096; u64 key = 1469598103934665603ull; for (size_t i = 0; i < len; i++) key = (key ^ t[i]) * 1099511628211ull; key = (key ^ ((u64)w << 32 | fmt)) * 1099511628211ull; FCache *k = NULL, *old = &f->c[0]; for (int i = 0; i < 64; i++) { if (f->c[i].tex && f->c[i].key == key) k = &f->c[i]; if (f->c[i].used < old->used) old = &f->c[i]; }
    if (!k) {
        u32 bi[10] = { 40, w, (u32)-(i32)h, 1 | 32 << 16 }; u32 *bits = NULL; u64 bm = G("gdi32", "CreateDIBSection", f->dc, (u64)bi, 0, (u64)&bits, 0, 0); if (!bm || !bits) { free(t); return 0; } memset(bits, 0, (size_t)w * h * 4); u64 ob = G("gdi32", "SelectObject", f->dc, bm); Rc q = { 0, 0, (i32)w, (i32)h }; G("user32", "DrawTextW", f->dc, (u64)t, len, (u64)&q, (fmt & ~0x40cu) | 0x100); G("gdi32", "GdiFlush", 0);
        void *tex = NULL; Lk l; u32 r = CALL(f->dev, 23, w, h, 1, 0, 21, 1, (u64)&tex, 0); if (!r) r = CALL(tex, 19, 0, (u64)&l, 0, 0); if (!r) { for (u32 y = 0; y < h; y++) for (u32 x = 0; x < w; x++) ((u32 *)(void *)((u8 *)l.bits + (ptrdiff_t)y * l.pitch))[x] = (bits[(size_t)y * w + x] >> 8 & 255) << 24 | 0xffffff; CALL(tex, 20, 0); } G("gdi32", "SelectObject", f->dc, ob); G("gdi32", "DeleteObject", bm); if (r) { rel(tex); free(t); return 0; } rel(old->tex); *old = (FCache){ key, tex, 0, w, h }; k = old;
    }
    k->used = ++f->tick; free(t); V3 p = { (float)(fmt & 2 ? z.r - (i32)w : fmt & 1 ? z.l + (z.r - z.l - (i32)w) / 2 : z.l), (float)(fmt & 0x20 && fmt & 8 ? z.b - (i32)h : fmt & 0x20 && fmt & 4 ? z.t + (z.b - z.t - (i32)h) / 2 : z.t), 0 };
    if (sp) spr_draw(sp, k->tex, NULL, NULL, &p, col); else { if (!f->spr) f->spr = spr_new(f->dev); if (f->spr && !spr_begin(f->spr, 16)) { spr_draw(f->spr, k->tex, NULL, NULL, &p, col); spr_end(f->spr); } } return (u64)(u32)th;
}
F(fo_ta) { return fo_text(c, false); }
F(fo_tw) { return fo_text(c, true); }
static u64 font_new(Cpu *c, void *dev, const FDesc *d, void **o) {
    if (!dev || !o) return INVALIDCALL; Font *f = calloc(1, sizeof *f); if (!f) return E_OUTOFMEMORY; static const ApiFn v[] = { fo_qi, fo_add, fo_rel, fo_dev, fo_desca, fo_descw, fo_tma, fo_tmw, fo_dc, fo_zero, fo_zero, fo_zero, fo_zero, fo_zero, fo_ta, fo_tw, fo_lost, fo_zero }; f->vt = com_vtable("ID3DXFont", v, COUNT(v)); f->ref = 1; f->dev = dev; addref(dev); f->d = *d; f->d.face[31] = 0;
    f->dc = G("gdi32", "CreateCompatibleDC", 0); f->font = G("gdi32", "CreateFontW", (u64)(i64)d->h, d->w, 0, 0, d->weight, (u32)d->italic, 0, 0, d->cs, d->prec, 0, d->qual, d->pitch, (u64)f->d.face); if (!f->dc || !f->font) { rel(dev); free(f); return E_FAIL; } G("gdi32", "SelectObject", f->dc, f->font); G("gdi32", "SetBkMode", f->dc, 1); G("gdi32", "SetTextColor", f->dc, 0xffffff); *o = f; return 0;
}
static u64 mkfont(Cpu *c, bool w) { FDesc d = { I32(1), U32(2), U32(3), U32(4), I32(5), (u8)U32(6), (u8)U32(7), (u8)U32(8), (u8)U32(9), { 0 } }; if (arg(c, 10)) { if (w) for (int i = 0; i < 31 && P(u16, 10)[i]; i++) d.face[i] = P(u16, 10)[i]; else a2w(P(char, 10), -1, d.face, 32); } return font_new(c, P(void, 0), &d, P(void *, 11)); }
F(x_fonta) { return mkfont(c, false); }
F(x_fontw) { return mkfont(c, true); }
F(x_fontiw) { return P(void, 1) ? font_new(c, P(void, 0), P(FDesc, 1), P(void *, 2)) : INVALIDCALL; }
F(x_fontia) { if (!P(void, 1)) return INVALIDCALL; FDesc d; memcpy(&d, P(void, 1), offsetof(FDesc, face)); a2w((char *)P(u8, 1) + offsetof(FDesc, face), -1, d.face, 32); return font_new(c, P(void, 0), &d, P(void *, 2)); }

// ======== lưới: phần lớn ở nt_d3dx_mesh.c ========
#define X(n) u64 dxm_##n(Cpu *c);
X(keyset) X(controller) X(skin) X(skin_fvf) X(hfa) X(hfw) X(hmem) X(fdestroy) X(ffind) X(fappend) X(fnum) X(freg) X(create_fvf) X(create) X(cylinder) X(torus) X(polygon) X(xfa) X(xfw) X(xmem) X(xres) X(normals) X(tangent) X(tangent_ex) X(weld) X(valid) X(clean) X(intersect) X(intersect_sub) X(fvf_from)
#undef X
static u32 fvf_size(u32 f) { static const u8 pos[8] = { 0, 12, 16, 16, 20, 24, 28, 32 }; u32 s = pos[f >> 1 & 7]; if ((f & 0x400e) == 0x4002) s = 16; if (f & 16) s += 12; if (f & 32) s += 4; if (f & 64) s += 4; if (f & 128) s += 4; u32 n = f >> 8 & 15; static const u8 tz[4] = { 8, 12, 16, 4 }; for (u32 i = 0; i < n && i < 8; i++) s += tz[f >> (16 + 2 * i) & 3]; return s; }
F(x_fvfsize) { return fvf_size(U32(0)); }
static const u8 dsz[] = { 4, 8, 12, 16, 4, 4, 4, 8, 4, 4, 8, 4, 8, 4, 4, 4, 8, 0 };
F(x_declsize) { const u8 *d = P(u8, 0); u32 m = 0; for (int i = 0; d && i < 65; i++, d += 8) { u16 st; memcpy(&st, d, 2); if (st == 0xff) break; if (st == U32(1) && d[4] < 18) { u16 o; memcpy(&o, d + 2, 2); if (o + dsz[d[4]] > (int)m) m = (u32)o + dsz[d[4]]; } } return m; }
F(x_decllen) { const u8 *d = P(u8, 0); u32 n = 0; while (d && n < 65 && !(d[0] == 0xff && !d[1])) { d += 8; n++; } return n; }
F(x_declfvf) { // khai báo đỉnh từ FVF
    u32 f = U32(0); u8 *o = P(u8, 1); if (!o) return INVALIDCALL; u32 at = 0; int n = 0; if (f >> 1 & 7 && (f & 0xe) > 4 && f & 0x4000) return INVALIDCALL;
    #define DE(ty, us, ix) do { u8 e_[8] = { 0, 0, (u8)at, (u8)(at >> 8), (ty), 0, (us), (u8)(ix) }; memcpy(o + 8 * n++, e_, 8); at += dsz[ty]; } while (0)
    if ((f & 0x400e) == 4) DE(3, 9, 0); else if ((f & 0x400e) == 0x4002) DE(3, 0, 0); else if (f & 0xe) DE(2, 0, 0);
    u32 bw = (f >> 1 & 7) >= 3 ? (f >> 1 & 7) - 2 : 0; if (bw) { bool ub = f & 0x1000, cl = f & 0x8000; u32 w = ub || cl ? bw - 1 : bw; if (w) DE(w - 1, 1, 0); if (ub) DE(5, 2, 0); else if (cl) DE(4, 2, 0); }
    if (f & 16) DE(2, 3, 0); if (f & 32) DE(0, 4, 0); if (f & 64) DE(4, 10, 0); if (f & 128) DE(4, 10, 1); static const u8 tt[4] = { 1, 2, 3, 0 }; for (u32 i = 0; i < (f >> 8 & 15) && i < 8; i++) DE(tt[f >> (16 + 2 * i) & 3], 5, i); static const u8 end[8] = { 0xff, 0, 0, 0, 17, 0, 0, 0 }; memcpy(o + 8 * n, end, 8); return 0;
}
typedef struct { V3 p, n; } PN;
static void *mesh_make(void *dev, u32 nf, u32 nv, u32 *hr) { void *m = NULL; *hr = (u32)guest_call(&self->cpu, api_address("d3dx9_43", "D3DXCreateMeshFVF"), 6, (u64[]){ nf, nv, 0x220, 0x12, (u64)dev, (u64)&m }); return m; }
static u64 shape(void *dev, const PN *v, u32 nv, const u16 *ix, u32 nf, void **out, void **adj) {
    if (!out) return INVALIDCALL; u32 r; void *m = mesh_make(dev, nf, nv, &r), *p; *out = NULL; if (adj) *adj = NULL; if (!m) return r; if (!CALL(m, 15, 0, (u64)&p)) { memcpy(p, v, nv * sizeof(PN)); CALL0(m, 16); } if (!CALL(m, 17, 0, (u64)&p)) { memcpy(p, ix, nf * 6); CALL0(m, 18); }
    if (adj) { u32 *a = malloc(nf * 12); if (a) { memset(a, 0xff, nf * 12); for (u32 f = 0; f < nf; f++) for (u32 e = 0; e < 3; e++) { V3 x = v[ix[f * 3 + e]].p, y = v[ix[f * 3 + (e + 1) % 3]].p; for (u32 g = 0; g < nf && a[f * 3 + e] == ~0u; g++) if (g != f) for (int k = 0; k < 3; k++) { V3 s = v[ix[g * 3 + (u32)k]].p, t = v[ix[g * 3 + (u32)(k + 1) % 3]].p; if (!memcmp(&x, &t, 12) && !memcmp(&y, &s, 12)) a[f * 3 + e] = g; } } *adj = buf_new(a, nf * 12); } } *out = m; return 0;
}
F(x_box) { float w = argf(c, 1) / 2, h = argf(c, 2) / 2, d = argf(c, 3) / 2; PN v[24]; u16 ix[36]; int n = 0, k = 0; for (int a = 0; a < 3; a++) for (int s = -1; s <= 1; s += 2) { float nn[3] = { 0 }, u[3] = { 0 }, t[3]; nn[a] = (float)s; u[(a + 1) % 3] = 1; V3 q = cross((V3){ nn[0], nn[1], nn[2] }, (V3){ u[0], u[1], u[2] }); memcpy(t, &q, 12); for (int i = 0; i < 4; i++) { float x = i == 1 || i == 2 ? 1 : -1, y = i > 1 ? 1 : -1; v[n + i].n = (V3){ nn[0], nn[1], nn[2] }; v[n + i].p = (V3){ (nn[0] + u[0] * x - t[0] * y) * w, (nn[1] + u[1] * x - t[1] * y) * h, (nn[2] + u[2] * x - t[2] * y) * d }; } static const u8 q6[6] = { 0, 2, 1, 0, 3, 2 }; for (int i = 0; i < 6; i++) ix[k++] = (u16)(n + q6[i]); n += 4; } return shape(P(void, 0), v, 24, ix, 12, P(void *, 4), P(void *, 5)); }
F(x_sphere) { float r = argf(c, 1); u32 sl = U32(2), st = U32(3); if (sl < 2 || st < 2 || (u64)sl * st > 60000) return INVALIDCALL; u32 nv = 2 + sl * (st - 1), nf = 2 * sl * (st - 1), k = 0, n = 0; PN *v = malloc(nv * sizeof(PN)); u16 *ix = malloc(nf * 6); if (!v || !ix) { free(v); free(ix); return E_OUTOFMEMORY; } v[n++].n = (V3){ 0, 0, 1 }; for (u32 i = 1; i < st; i++) for (u32 j = 0; j < sl; j++) { float a = PI_F * (float)i / (float)st, b = 2 * PI_F * (float)j / (float)sl; v[n++].n = (V3){ sinf(a) * sinf(b), sinf(a) * cosf(b), cosf(a) }; } v[n++].n = (V3){ 0, 0, -1 }; for (u32 i = 0; i < n; i++) v[i].p = (V3){ v[i].n.x * r, v[i].n.y * r, v[i].n.z * r };
    for (u32 j = 0; j < sl; j++) { ix[k++] = 0; ix[k++] = (u16)(1 + (j + 1) % sl); ix[k++] = (u16)(1 + j); } for (u32 i = 0; i + 2 < st; i++) for (u32 j = 0; j < sl; j++) { u16 a = (u16)(1 + i * sl + j), b = (u16)(1 + i * sl + (j + 1) % sl), e = (u16)(a + sl), f = (u16)(b + sl); u16 q[6] = { a, b, e, b, f, e }; memcpy(ix + k, q, 12); k += 6; } for (u32 j = 0; j < sl; j++) { ix[k++] = (u16)(nv - 1); ix[k++] = (u16)(1 + (st - 2) * sl + j); ix[k++] = (u16)(1 + (st - 2) * sl + (j + 1) % sl); } u64 q = shape(P(void, 0), v, nv, ix, nf, P(void *, 4), P(void *, 5)); free(v); free(ix); return q; }
F(x_bbox) { const u8 *p = P(u8, 0); if (!p || !P(V3, 3) || !P(V3, 4)) return INVALIDCALL; V3 a = { 0 }, b = { 0 }; for (u32 i = 0; i < U32(1); i++) { V3 v; memcpy(&v, p + (size_t)i * U32(2), 12); if (!i) a = b = v; a = (V3){ fminf(a.x, v.x), fminf(a.y, v.y), fminf(a.z, v.z) }; b = (V3){ fmaxf(b.x, v.x), fmaxf(b.y, v.y), fmaxf(b.z, v.z) }; } *P(V3, 3) = a; *P(V3, 4) = b; return 0; }
F(x_bsphere) { const u8 *p = P(u8, 0); if (!p || !P(V3, 3) || !P(float, 4)) return INVALIDCALL; V3 m = { 0 }; u32 n = U32(1); for (u32 i = 0; i < n; i++) { V3 v; memcpy(&v, p + (size_t)i * U32(2), 12); m.x += v.x / (float)n; m.y += v.y / (float)n; m.z += v.z / (float)n; } float r = 0; for (u32 i = 0; i < n; i++) { V3 v; memcpy(&v, p + (size_t)i * U32(2), 12); V3 d = v_sub(v, m); r = fmaxf(r, d3(d, d)); } *P(V3, 3) = m; *P(float, 4) = sqrtf(r); return 0; }
F(x_isph) { V3 d = v_sub(*P(V3, 2), *P(V3, 0)), v = *P(V3, 3); float r = argf(c, 1), a = d3(v, v), b = d3(d, v), k = d3(d, d) - r * r; return b * b - a * k > 0 && (k <= 0 || b < 0); }
F(x_ibox) { const float *a = P(float, 0), *b = P(float, 1), *o = P(float, 2), *d = P(float, 3); float lo = 0, hi = INFINITY; for (int i = 0; i < 3; i++) { if (d[i] == 0) { if (o[i] < a[i] || o[i] > b[i]) return 0; continue; } float t = (a[i] - o[i]) / d[i], u = (b[i] - o[i]) / d[i]; if (t > u) { float z = t; t = u; u = z; } if (t > lo) lo = t; if (u < hi) hi = u; } return lo <= hi; }
F(x_itri) { V3 a = *P(V3, 0), e = v_sub(*P(V3, 1), a), f = v_sub(*P(V3, 2), a), o = *P(V3, 3), d = *P(V3, 4), p = cross(d, f); float k = d3(e, p); if (k == 0) return 0; V3 t = v_sub(o, a), q = cross(t, e); float u = d3(t, p) / k, v = d3(d, q) / k, s = d3(f, q) / k; if (u < 0 || v < 0 || u + v > 1 || s < 0) return 0; if (P(float, 5)) *P(float, 5) = u; if (P(float, 6)) *P(float, 6) = v; if (P(float, 7)) *P(float, 7) = s; return 1; }

// ======== d3dx10, d3dx11 ========
static u64 dev_tex11(void *dev, bool v10, const u8 *p, size_t n, const u32 *want, void **tex, void **srv) { // want: D3DX11_IMAGE_LOAD_INFO, NULL là mặc định
    if (tex) *tex = NULL; if (srv) *srv = NULL; if (!dev || !p) return E_INVALIDARG; Img m; if (!img_load(p, n, &m, false)) return INVALIDDATA; (void)want; u32 dx = m.fmt == DXT(1) ? 71 : m.fmt == DXT(3) || m.fmt == DXT(2) ? 74 : m.fmt == DXT(5) || m.fmt == DXT(4) ? 77 : m.fmt == 113 ? 10 : m.fmt == 116 ? 2 : m.fmt == 50 ? 61 : m.fmt == 32 ? 28 : 0; bool direct = m.raw && dx; u32 mips = direct ? m.mips : full_mips(m.w, m.h), faces = m.faces; if (!direct) dx = 28;
    struct { void *p; u32 pitch, slice; } in[6 * 15]; u8 *own[6 * 15] = { 0 }; bool ok = true; if (mips > 15) mips = 15; for (u32 f = 0; f < faces; f++) { float *prev = NULL; for (u32 k = 0; k < mips; k++) { u32 w = m.w >> k ? m.w >> k : 1, h = m.h >> k ? m.h >> k : 1, i = f * mips + k; if (direct) { u32 pt = fm_pitch(m.fmt, w); size_t at = dds_at(&m, f, k); if (at + (size_t)pt * fm_rows(m.fmt, h) > m.raw_n) ok = false; in[i].p = m.raw + at; in[i].pitch = pt; in[i].slice = pt * fm_rows(m.fmt, h); continue; } u32 cw = w, ch = h; float *cur = k ? (prev ? resize(prev, m.w >> (k - 1) ? m.w >> (k - 1) : 1, m.h >> (k - 1) ? m.h >> (k - 1) : 1, w, h, 5) : NULL) : img_level(&m, f, 0, 0, &cw, &ch); free(prev); prev = cur; own[i] = malloc((size_t)w * h * 4); if (!cur || !own[i]) { ok = false; break; } encode_px(32, own[i], w * 4, w, h, cur); in[i].p = own[i]; in[i].pitch = w * 4; in[i].slice = w * h * 4; } free(prev); }
    u32 d[11] = { m.w, m.h, mips, faces, dx, 1, 0, 0, 8, 0, faces == 6 ? 4 : 0 }; void *t = NULL; u32 r = ok && !m.vol ? CALL(dev, v10 ? 73 : 5, (u64)d, (u64)in, (u64)&t) : INVALIDDATA; for (int i = 0; i < 90; i++) free(own[i]); free(m.px); if ((i32)r < 0) return r; if (srv) { r = CALL(dev, v10 ? 75 : 7, (u64)t, 0, (u64)srv); if ((i32)r < 0) { rel(t); return r; } } if (tex) *tex = t; else rel(t); return 0;
}
static u64 t11(Cpu *c, int src, bool srv, bool v10) { // src: 0 tệp A, 1 tệp W, 2 bộ nhớ
    size_t n = 0; u8 *own = NULL; const u8 *p; int o = src == 2 ? 5 : 4; if (src == 2) { p = P(u8, 1); n = arg(c, 2); } else { p = own = file_all(arg(c, 1), src == 1, &n, NULL, 0); if (!p) return 0x80070002u; } u64 r = dev_tex11(P(void, 0), v10, p, n, NULL, srv ? NULL : P(void *, o), srv ? P(void *, o) : NULL); free(own); if (P(u32, o + 1)) *P(u32, o + 1) = (u32)r; return r;
}
#define T11(n, s, v) F(x_##n##11) { return t11(c, s, v, false); } F(x_##n##10) { return t11(c, s, v, true); }
T11(sfa, 0, true) T11(sfw, 1, true) T11(sm, 2, true) T11(tfa, 0, false) T11(tfw, 1, false) T11(tm, 2, false)
u32 hlsl_compile(const char *src, size_t len, const char *file, const char *entry, const char *target, u32 flags, void **blob, size_t *size, char **messages);
static u64 comp11(Cpu *c, const char *s, size_t n, const char *f, int i) { // từ tham số i: defines, include, entry, profile, flags1, flags2, pump, shader, errors, hr
    void **o = P(void *, i + 7), **e = P(void *, i + 8); if (o) *o = NULL; if (e) *e = NULL; void *b = NULL; size_t z = 0; char *m = NULL; void *inc = P(void, i + 1); u32 r = hlsl_compile9(s, n, f, P(void, i), inc ? inc : f ? (void *)1 : NULL, P(char, i + 2), P(char, i + 3), U32(i + 4), NULL, &b, &z, &m); if (m) set_blob(e, m, strlen(m) + 1); if (!r) { if (o) *o = buf_new(b, z); else free(b); } if (P(u32, i + 9)) *P(u32, i + 9) = r; return r;
}
static u64 comp11f(Cpu *c, bool w) { char f[2048]; size_t n; u8 *s = file_all(arg(c, 0), w, &n, f, sizeof f); if (!s) return 0x80070002u; u64 r = comp11(c, (char *)s, n, f, 1); free(s); return r; }
F(x_c11fa) { return comp11f(c, false); }
F(x_c11fw) { return comp11f(c, true); }
F(x_c11m) { return comp11(c, P(char, 0), arg(c, 1), P(char, 2), 3); }
u32 fx10_make(const void *data, size_t n, const char *file, const void *defs, void *inc, const char *profile, u32 flags, void *dev, void *pool, void **out, void **errs); // nt_d3d10fx.c
static u64 fx10(Cpu *c, const u8 *s, size_t n, const char *f, int i) { // từ tham số i: defines, include, profile, flags, fx flags, device, pool, pump, effect, errors, hr
    void *inc = P(void, i + 1); u32 r = fx10_make(s, n, f, P(void, i), inc ? inc : f ? (void *)1 : NULL, P(char, i + 2), U32(i + 3), P(void, i + 5), P(void, i + 6), P(void *, i + 8), P(void *, i + 9)); if (P(u32, i + 10)) *P(u32, i + 10) = r; return r;
}
static u64 fx10f(Cpu *c, bool w) { char f[2048]; size_t n; u8 *s = file_all(arg(c, 0), w, &n, f, sizeof f); if (!s) return 0x80070002u; u64 r = fx10(c, s, n, f, 1); free(s); return r; }
F(x_fx10fa) { return fx10f(c, false); }
F(x_fx10fw) { return fx10f(c, true); }
F(x_fx10m) { return fx10(c, P(u8, 0), arg(c, 1), P(char, 2), 3); }
F(x_true) { (void)c; return 1; }
F(x_drv) { (void)c; return 0x900; }
F(x_nimpl) { (void)c; return 0x80004001u; }

// ======== bảng xuất ========
#define A2(d, n, f) { d, n, f, NULL }
#define MATH(d) A2(d, "D3DXMatrixDeterminant", x_det), A2(d, "D3DXMatrixTranspose", x_mt), A2(d, "D3DXMatrixMultiply", x_mm), A2(d, "D3DXMatrixMultiplyTranspose", x_mmt), A2(d, "D3DXMatrixInverse", x_minv), A2(d, "D3DXMatrixScaling", x_mscale), A2(d, "D3DXMatrixTranslation", x_mtrans), A2(d, "D3DXMatrixRotationX", x_rx), A2(d, "D3DXMatrixRotationY", x_ry), A2(d, "D3DXMatrixRotationZ", x_rz), A2(d, "D3DXMatrixRotationAxis", x_raxis), A2(d, "D3DXMatrixRotationQuaternion", x_rquat), A2(d, "D3DXMatrixRotationYawPitchRoll", x_rypr), A2(d, "D3DXMatrixTransformation", x_mtransf), A2(d, "D3DXMatrixTransformation2D", x_mtransf2), A2(d, "D3DXMatrixAffineTransformation", x_maff), A2(d, "D3DXMatrixAffineTransformation2D", x_maff2), \
    A2(d, "D3DXMatrixLookAtLH", x_lookl), A2(d, "D3DXMatrixLookAtRH", x_lookr), A2(d, "D3DXMatrixPerspectiveLH", x_pl), A2(d, "D3DXMatrixPerspectiveRH", x_pr), A2(d, "D3DXMatrixPerspectiveFovLH", x_pfl), A2(d, "D3DXMatrixPerspectiveFovRH", x_pfr), A2(d, "D3DXMatrixPerspectiveOffCenterLH", x_pol), A2(d, "D3DXMatrixPerspectiveOffCenterRH", x_por), A2(d, "D3DXMatrixOrthoLH", x_ol), A2(d, "D3DXMatrixOrthoRH", x_or), A2(d, "D3DXMatrixOrthoOffCenterLH", x_ool), A2(d, "D3DXMatrixOrthoOffCenterRH", x_oor), A2(d, "D3DXMatrixShadow", x_shadow), A2(d, "D3DXMatrixReflect", x_mreflect), A2(d, "D3DXMatrixDecompose", x_decompose), A2(d, "D3DXCreateMatrixStack", x_stack), \
    A2(d, "D3DXVec2Normalize", x_nrm2), A2(d, "D3DXVec2Hermite", x_herm2), A2(d, "D3DXVec2CatmullRom", x_catm2), A2(d, "D3DXVec2BaryCentric", x_bary2), A2(d, "D3DXVec2Transform", x_t2), A2(d, "D3DXVec2TransformCoord", x_tc2), A2(d, "D3DXVec2TransformNormal", x_tn2), A2(d, "D3DXVec2TransformArray", x_t2_a), A2(d, "D3DXVec2TransformCoordArray", x_tc2_a), A2(d, "D3DXVec2TransformNormalArray", x_tn2_a), A2(d, "D3DXVec3Normalize", x_nrm3), A2(d, "D3DXVec3Hermite", x_herm3), A2(d, "D3DXVec3CatmullRom", x_catm3), A2(d, "D3DXVec3BaryCentric", x_bary3), A2(d, "D3DXVec3Transform", x_t3), A2(d, "D3DXVec3TransformCoord", x_tc3), A2(d, "D3DXVec3TransformNormal", x_tn3), A2(d, "D3DXVec3TransformArray", x_t3_a), A2(d, "D3DXVec3TransformCoordArray", x_tc3_a), A2(d, "D3DXVec3TransformNormalArray", x_tn3_a), A2(d, "D3DXVec3Project", x_proj), A2(d, "D3DXVec3Unproject", x_unproj), A2(d, "D3DXVec3ProjectArray", x_proj_a), A2(d, "D3DXVec3UnprojectArray", x_unproj_a), \
    A2(d, "D3DXVec4Cross", x_cross4), A2(d, "D3DXVec4Normalize", x_nrm4), A2(d, "D3DXVec4Hermite", x_herm4), A2(d, "D3DXVec4CatmullRom", x_catm4), A2(d, "D3DXVec4BaryCentric", x_bary4), A2(d, "D3DXVec4Transform", x_t4), A2(d, "D3DXVec4TransformArray", x_t4_a), A2(d, "D3DXQuaternionToAxisAngle", x_qaxisof), A2(d, "D3DXQuaternionRotationMatrix", x_qmat), A2(d, "D3DXQuaternionRotationAxis", x_qaxis), A2(d, "D3DXQuaternionRotationYawPitchRoll", x_qypr), A2(d, "D3DXQuaternionMultiply", x_qmul), A2(d, "D3DXQuaternionNormalize", x_nrm4), A2(d, "D3DXQuaternionInverse", x_qinv), A2(d, "D3DXQuaternionLn", x_qln), A2(d, "D3DXQuaternionExp", x_qexp), A2(d, "D3DXQuaternionSlerp", x_qslerp), A2(d, "D3DXQuaternionSquad", x_qsquad), A2(d, "D3DXQuaternionSquadSetup", x_qsetup), A2(d, "D3DXQuaternionBaryCentric", x_qbary), \
    A2(d, "D3DXPlaneNormalize", x_plnorm), A2(d, "D3DXPlaneIntersectLine", x_plline), A2(d, "D3DXPlaneFromPointNormal", x_plpn), A2(d, "D3DXPlaneFromPoints", x_plpts), A2(d, "D3DXPlaneTransform", x_tpl), A2(d, "D3DXPlaneTransformArray", x_tpl_a), A2(d, "D3DXColorAdjustSaturation", x_csat), A2(d, "D3DXColorAdjustContrast", x_ccon), A2(d, "D3DXFresnelTerm", x_fresnel), A2(d, "D3DXFloat32To16Array", x_f2h), A2(d, "D3DXFloat16To32Array", x_h2f), A2(d, "D3DXSHAdd", x_shadd), A2(d, "D3DXSHScale", x_shscale), A2(d, "D3DXSHDot", x_shdot)
#define TEXN(d, b, k) A2(d, "D3DXCreate" b "FromFileA", x_##k##fa), A2(d, "D3DXCreate" b "FromFileW", x_##k##fw), A2(d, "D3DXCreate" b "FromFileExA", x_##k##fxa), A2(d, "D3DXCreate" b "FromFileExW", x_##k##fxw), A2(d, "D3DXCreate" b "FromFileInMemory", x_##k##m), A2(d, "D3DXCreate" b "FromFileInMemoryEx", x_##k##mx), A2(d, "D3DXCreate" b "FromResourceA", x_##k##ra), A2(d, "D3DXCreate" b "FromResourceW", x_##k##rw), A2(d, "D3DXCreate" b "FromResourceExA", x_##k##rxa), A2(d, "D3DXCreate" b "FromResourceExW", x_##k##rxw)
#define D9(d) MATH(d), TEXN(d, "Texture", tx), TEXN(d, "CubeTexture", cb), A2(d, "D3DXCheckVersion", x_true), A2(d, "D3DXDebugMute", x_true), A2(d, "D3DXGetDriverLevel", x_drv), A2(d, "D3DXCreateBuffer", x_buffer), A2(d, "D3DXCompileShader", x_compile), A2(d, "D3DXCompileShaderFromFileA", x_compile_fa), A2(d, "D3DXCompileShaderFromFileW", x_compile_fw), A2(d, "D3DXCompileShaderFromResourceA", x_compile_ra), A2(d, "D3DXCompileShaderFromResourceW", x_compile_rw), A2(d, "D3DXPreprocessShader", x_preproc), A2(d, "D3DXAssembleShader", x_asm), A2(d, "D3DXAssembleShaderFromFileA", x_asm_fa), A2(d, "D3DXAssembleShaderFromFileW", x_asm_fw), A2(d, "D3DXGetShaderConstantTable", x_gettable), A2(d, "D3DXGetShaderConstantTableEx", x_gettable_ex), A2(d, "D3DXGetShaderSize", x_shsize), A2(d, "D3DXGetShaderVersion", x_shver), A2(d, "D3DXFindShaderComment", x_comment), A2(d, "D3DXGetVertexShaderProfile", x_vsprof), A2(d, "D3DXGetPixelShaderProfile", x_psprof), \
    A2(d, "D3DXCreateTexture", x_tex), A2(d, "D3DXCreateCubeTexture", x_cube), A2(d, "D3DXCreateVolumeTexture", x_vol), A2(d, "D3DXCheckTextureRequirements", x_req), A2(d, "D3DXFilterTexture", x_filter), A2(d, "D3DXGetImageInfoFromFileA", x_info_fa), A2(d, "D3DXGetImageInfoFromFileW", x_info_fw), A2(d, "D3DXGetImageInfoFromFileInMemory", x_info_m), A2(d, "D3DXLoadSurfaceFromFileA", x_sf_fa), A2(d, "D3DXLoadSurfaceFromFileW", x_sf_fw), A2(d, "D3DXLoadSurfaceFromFileInMemory", x_sf_im), A2(d, "D3DXLoadSurfaceFromResourceA", x_sf_ra), A2(d, "D3DXLoadSurfaceFromResourceW", x_sf_rw), A2(d, "D3DXLoadSurfaceFromSurface", x_sf_surf), A2(d, "D3DXLoadSurfaceFromMemory", x_sf_mem), A2(d, "D3DXSaveSurfaceToFileA", x_save_fa), A2(d, "D3DXSaveSurfaceToFileW", x_save_fw), A2(d, "D3DXSaveSurfaceToFileInMemory", x_save_im), A2(d, "D3DXSaveTextureToFileA", x_savt_fa), A2(d, "D3DXSaveTextureToFileW", x_savt_fw), A2(d, "D3DXSaveTextureToFileInMemory", x_savt_im), \
    A2(d, "D3DXCreateEffect", x_eff), A2(d, "D3DXCreateEffectEx", x_eff_ex), A2(d, "D3DXCreateEffectFromFileA", x_eff_fa), A2(d, "D3DXCreateEffectFromFileW", x_eff_fw), A2(d, "D3DXCreateEffectFromFileExA", x_eff_fxa), A2(d, "D3DXCreateEffectFromFileExW", x_eff_fxw), A2(d, "D3DXCreateEffectFromResourceA", x_eff_ra), A2(d, "D3DXCreateEffectFromResourceW", x_eff_rw), A2(d, "D3DXCreateSprite", x_sprite), A2(d, "D3DXCreateLine", x_line), A2(d, "D3DXCreateFontA", x_fonta), A2(d, "D3DXCreateFontW", x_fontw), A2(d, "D3DXCreateFontIndirectA", x_fontia), A2(d, "D3DXCreateFontIndirectW", x_fontiw), \
    A2(d, "D3DXGetFVFVertexSize", x_fvfsize), A2(d, "D3DXGetDeclVertexSize", x_declsize), A2(d, "D3DXGetDeclLength", x_decllen), A2(d, "D3DXDeclaratorFromFVF", x_declfvf), A2(d, "D3DXCreateKeyframedAnimationSet", dxm_keyset), A2(d, "D3DXCreateAnimationController", dxm_controller), A2(d, "D3DXCreateSkinInfo", dxm_skin), A2(d, "D3DXCreateSkinInfoFVF", dxm_skin_fvf), A2(d, "D3DXLoadMeshHierarchyFromXA", dxm_hfa), A2(d, "D3DXLoadMeshHierarchyFromXW", dxm_hfw), A2(d, "D3DXLoadMeshHierarchyFromXInMemory", dxm_hmem), A2(d, "D3DXFrameDestroy", dxm_fdestroy), A2(d, "D3DXFrameFind", dxm_ffind), A2(d, "D3DXFrameAppendChild", dxm_fappend), A2(d, "D3DXFrameNumNamedMatrices", dxm_fnum), A2(d, "D3DXFrameRegisterNamedMatrices", dxm_freg), A2(d, "D3DXCreateMeshFVF", dxm_create_fvf), A2(d, "D3DXCreateMesh", dxm_create), A2(d, "D3DXCreateCylinder", dxm_cylinder), A2(d, "D3DXCreateTorus", dxm_torus), A2(d, "D3DXCreatePolygon", dxm_polygon), A2(d, "D3DXLoadMeshFromXA", dxm_xfa), A2(d, "D3DXLoadMeshFromXW", dxm_xfw), A2(d, "D3DXLoadMeshFromXInMemory", dxm_xmem), A2(d, "D3DXLoadMeshFromXResource", dxm_xres), A2(d, "D3DXComputeNormals", dxm_normals), A2(d, "D3DXComputeTangent", dxm_tangent), A2(d, "D3DXComputeTangentFrameEx", dxm_tangent_ex), A2(d, "D3DXWeldVertices", dxm_weld), A2(d, "D3DXValidMesh", dxm_valid), A2(d, "D3DXCleanMesh", dxm_clean), A2(d, "D3DXIntersect", dxm_intersect), A2(d, "D3DXIntersectSubset", dxm_intersect_sub), A2(d, "D3DXFVFFromDeclarator", dxm_fvf_from), A2(d, "D3DXCreateBox", x_box), A2(d, "D3DXCreateSphere", x_sphere), A2(d, "D3DXCreateTeapot", x_nimpl), A2(d, "D3DXCreateEffectPool", x_pool), A2(d, "D3DXComputeBoundingBox", x_bbox), A2(d, "D3DXComputeBoundingSphere", x_bsphere), A2(d, "D3DXSphereBoundProbe", x_isph), A2(d, "D3DXBoxBoundProbe", x_ibox), A2(d, "D3DXIntersectTri", x_itri)
#define D10(d) MATH(d), A2(d, "D3DX10CreateShaderResourceViewFromFileA", x_sfa10), A2(d, "D3DX10CreateShaderResourceViewFromFileW", x_sfw10), A2(d, "D3DX10CreateShaderResourceViewFromMemory", x_sm10), A2(d, "D3DX10CreateTextureFromFileA", x_tfa10), A2(d, "D3DX10CreateTextureFromFileW", x_tfw10), A2(d, "D3DX10CreateTextureFromMemory", x_tm10), A2(d, "D3DX10CompileFromFileA", x_c11fa), A2(d, "D3DX10CompileFromFileW", x_c11fw), A2(d, "D3DX10CompileFromMemory", x_c11m), A2(d, "D3DX10CheckVersion", x_true), A2(d, "D3DX10CreateEffectFromFileA", x_fx10fa), A2(d, "D3DX10CreateEffectFromFileW", x_fx10fw), A2(d, "D3DX10CreateEffectFromMemory", x_fx10m)
#define D11(d) A2(d, "D3DX11CreateShaderResourceViewFromFileA", x_sfa11), A2(d, "D3DX11CreateShaderResourceViewFromFileW", x_sfw11), A2(d, "D3DX11CreateShaderResourceViewFromMemory", x_sm11), A2(d, "D3DX11CreateTextureFromFileA", x_tfa11), A2(d, "D3DX11CreateTextureFromFileW", x_tfw11), A2(d, "D3DX11CreateTextureFromMemory", x_tm11), A2(d, "D3DX11CompileFromFileA", x_c11fa), A2(d, "D3DX11CompileFromFileW", x_c11fw), A2(d, "D3DX11CompileFromMemory", x_c11m), A2(d, "D3DX11CheckVersion", x_true)
extern const Api api_d3dx[];
const Api api_d3dx[] = { D9("d3dx9_43"), D9("d3dx9_42"), D9("d3dx9_41"), D9("d3dx9_40"), D9("d3dx9_39"), D9("d3dx9_38"), D9("d3dx9_37"), D9("d3dx9_36"), D9("d3dx9_35"), D9("d3dx9_34"), D9("d3dx9_33"), D9("d3dx9_32"), D9("d3dx9_31"), D9("d3dx9_30"), D9("d3dx9_29"), D9("d3dx9_28"), D9("d3dx9_27"), D9("d3dx9_26"), D9("d3dx9_25"), D9("d3dx9_24"),
    D10("d3dx10_43"), D10("d3dx10_42"), D10("d3dx10_41"), D10("d3dx10_40"), D10("d3dx10_39"), D10("d3dx10_38"), D10("d3dx10_37"), D10("d3dx10_36"), D10("d3dx10_35"), D10("d3dx10_34"), D10("d3dx10_33"), D11("d3dx11_43"), D11("d3dx11_42"), { 0 } };
