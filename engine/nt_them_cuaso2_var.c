// oleaut32: DECIMAL 96 bit, phép tính trên VARIANT, định dạng số và ngày, tách số trong chữ.
#define _GNU_SOURCE
#include "nt_them_cuaso2.h"
#include "nt_thieu.h"
#define OA(fn, ...) WIN("oleaut32", fn, __VA_ARGS__)
#define DISP_E_DIVBYZERO 0x80020012u
#define DISP_E_BADVARTYPE 0x80020008u
enum { V_EMPTY, V_NULL, V_I2, V_I4, V_R4, V_R8, V_CY, V_DATE, V_BSTR, V_DISP, V_ERR, V_BOOL, V_VAR, V_UNK, V_DEC, V_I1 = 16, V_UI1, V_UI2, V_UI4, V_I8, V_UI8, V_INT, V_UINT };
typedef unsigned __int128 u128; typedef __int128 i128;
typedef struct { u16 res; u8 scale, sign; u32 hi; u64 lo; } Dec; // sign 0x80 là âm
_Static_assert(sizeof(Dec) == 16, "DECIMAL");
u32 var_dec_change(void *out16, u16 to, const void *in, u16 from); // nt_com.c gọi khi một phía là VT_DECIMAL

// ======== số nguyên 256 bit nhỏ gọn cho nhân, cộng DECIMAL ========
typedef struct { u32 v[8]; } Big;
static Big big(u128 m) { Big b = { { (u32)m, (u32)(m >> 32), (u32)(m >> 64), (u32)(m >> 96), 0, 0, 0, 0 } }; return b; }
static void big_mul(Big *b, u32 k) { u64 c = 0; for (int i = 0; i < 8; i++) { c += (u64)b->v[i] * k; b->v[i] = (u32)c; c >>= 32; } }
static u32 big_div(Big *b, u32 k) { u64 r = 0; for (int i = 7; i >= 0; i--) { r = r << 32 | b->v[i]; b->v[i] = (u32)(r / k); r %= k; } return (u32)r; }
static int big_cmp(const Big *a, const Big *b) { for (int i = 7; i >= 0; i--) if (a->v[i] != b->v[i]) return a->v[i] < b->v[i] ? -1 : 1; return 0; }
static void big_add(Big *a, const Big *b) { u64 c = 0; for (int i = 0; i < 8; i++) { c += (u64)a->v[i] + b->v[i]; a->v[i] = (u32)c; c >>= 32; } }
static void big_sub(Big *a, const Big *b) { i64 c = 0; for (int i = 0; i < 8; i++) { c += (i64)a->v[i] - b->v[i]; a->v[i] = (u32)c; c >>= 32; } }
static bool big_wide(const Big *b) { return b->v[3] | b->v[4] | b->v[5] | b->v[6] | b->v[7]; }
static u128 dm(const Dec *d) { return (u128)d->hi << 64 | d->lo; }
static bool neg(const Dec *d) { return d->sign & 0x80; }
static u32 dec_fit(Big b, int scale, bool minus, Dec *o) { // rút về 96 bit và tối đa 28 chữ số lẻ, tròn về số chẵn
    u32 last = 0; bool rest = false; while (big_wide(&b) || scale > 28) { if (scale <= 0) return DISP_E_OVERFLOW; rest |= last != 0; last = big_div(&b, 10); scale--; }
    if (last > 5 || (last == 5 && (rest || b.v[0] & 1))) { const Big one = big(1); big_add(&b, &one); if (big_wide(&b)) return dec_fit(b, scale, minus, o); }
    *o = (Dec){ 0, (u8)scale, minus && (b.v[0] | b.v[1] | b.v[2]) ? 0x80 : 0, b.v[2], (u64)b.v[1] << 32 | b.v[0] }; return 0; }
static Dec dec_int(i128 v) { const bool m = v < 0; const u128 u = m ? (u128)-v : (u128)v; return (Dec){ 0, 0, m ? 0x80 : 0, (u32)(u >> 64), (u64)u }; }
static u32 dec_add(const Dec *a, const Dec *b, bool minus, Dec *o) {
    Big x = big(dm(a)), y = big(dm(b)); int s = MAX(a->scale, b->scale); for (int i = a->scale; i < s; i++) big_mul(&x, 10); for (int i = b->scale; i < s; i++) big_mul(&y, 10);
    const bool na = neg(a), nb = neg(b) != minus; if (na == nb) { big_add(&x, &y); return dec_fit(x, s, na, o); } if (big_cmp(&x, &y) >= 0) { big_sub(&x, &y); return dec_fit(x, s, na, o); } big_sub(&y, &x); return dec_fit(y, s, nb, o); }
static u32 dec_mul(const Dec *a, const Dec *b, Dec *o) { Big r = { { 0 } }; const u32 p[3] = { (u32)b->lo, (u32)(b->lo >> 32), b->hi }; for (int i = 0; i < 3; i++) { Big t = big(dm(a)); big_mul(&t, p[i]); for (int k = 0; k < i; k++) { memmove(t.v + 1, t.v, 28); t.v[0] = 0; } big_add(&r, &t); } return dec_fit(r, a->scale + b->scale, neg(a) != neg(b), o); }
static u32 dec_div(const Dec *a, const Dec *b, Dec *o) {
    const u128 d = dm(b), top = ((u128)1 << 96) - 1; if (!d) return DISP_E_DIVBYZERO; u128 q = dm(a) / d, r = dm(a) % d; int s = a->scale - b->scale;
    while (s < 0) { if (q > top / 10) return DISP_E_OVERFLOW; r *= 10; q = q * 10 + r / d; r %= d; s++; } while (r && s < 28 && q <= (top - 9) / 10) { r *= 10; q = q * 10 + r / d; r %= d; s++; }
    if (r * 2 > d || (r * 2 == d && q & 1)) q++; return dec_fit(big(q), s, neg(a) != neg(b), o); }
static int dec_cmp(const Dec *a, const Dec *b) { Dec d; if (!dm(a) && !dm(b)) return 0; if (dec_add(a, b, true, &d)) return neg(a) ? -1 : 1; return !dm(&d) ? 0 : neg(&d) ? -1 : 1; }
static Dec dec_cut(const Dec *d, int places, int mode) { // mode 0 bỏ phần lẻ, 1 về phía âm vô cực, 2 tròn chẵn
    Dec o = *d; if (d->scale <= places) return o; u128 m = dm(d); bool rest = false; u32 last = 0; for (int i = d->scale; i > places; i--) { rest |= last != 0; last = (u32)(m % 10); m /= 10; }
    if ((mode == 1 && neg(d) && (last || rest)) || (mode == 2 && (last > 5 || (last == 5 && (rest || m & 1))))) m++; o.scale = (u8)places; o.hi = (u32)(m >> 64); o.lo = (u64)m; if (!m) o.sign = 0; return o; }
static void dec_text(const Dec *d, char *o) { char t[48]; int n = 0; u128 m = dm(d); do { t[n++] = (char)('0' + (int)(m % 10)); m /= 10; } while (m || n <= d->scale); char *p = o; if (neg(d)) *p++ = '-'; while (n) { if (n == d->scale) *p++ = '.'; *p++ = t[--n]; } *p = 0; }
static void dec_trim(char *t) { if (strchr(t, '.')) { size_t n = strlen(t); while (t[n - 1] == '0') t[--n] = 0; if (t[n - 1] == '.') t[n - 1] = 0; } }
static double dec_r8(const Dec *d) { char t[64]; dec_text(d, t); return strtod(t, NULL); }          // qua chữ để tròn đúng trên mọi máy
static u32 dec_scan(const char *s, Dec *o) { // "[-]d.d[e±n]"
    while (*s == ' ') s++; bool m = false; if (*s == '-' || *s == '+') m = *s++ == '-'; Big b = big(0); int scale = 0, digits = 0; bool dot = false; for (; *s; s++) { if (*s == '.' && !dot) { dot = true; continue; } if (*s == ',') continue; if (*s < '0' || *s > '9') break; digits++; if (scale < 40 || !dot) { if (b.v[7]) return DISP_E_OVERFLOW; big_mul(&b, 10); const Big k = big((u32)(*s - '0')); big_add(&b, &k); if (dot) scale++; } }
    if (!digits) return DISP_E_TYPEMISMATCH; if ((*s | 32) == 'e') { char *e; const long x = strtol(s + 1, &e, 10); s = e; if (x > 60) return DISP_E_OVERFLOW; for (long i = 0; i < x; i++) { if (scale > 0) scale--; else big_mul(&b, 10); } if (x < 0) { if (x < -60) { *o = dec_int(0); return 0; } scale += (int)-x; } } while (*s == ' ') s++; if (*s) return DISP_E_TYPEMISMATCH; return dec_fit(b, scale, m, o); }
static u32 dec_real(double v, int sig, Dec *o) { if (!isfinite(v) || fabs(v) >= 7.9228162514264338e28) return DISP_E_OVERFLOW; char t[64]; snprintf(t, sizeof t, "%.*e", sig - 1, v); char *e = strchr(t, 'e'), x[16]; snprintf(x, sizeof x, "%s", e); *e = 0; dec_trim(t); strcat(t, x); return dec_scan(t, o); }
static u32 dec_i64(const Dec *d, i128 lo, i128 hi, i128 *o) { const Dec r = dec_cut(d, 0, 2); i128 v = (i128)dm(&r); if (neg(&r)) v = -v; if (v < lo || v > hi) return DISP_E_OVERFLOW; *o = v; return 0; }
u32 var_dec_change(void *out, u16 to, const void *in, u16 from) { // out, in: chỗ giá trị; DECIMAL trỏ thẳng vào 16 byte
    if (to == V_DEC) { Dec d; u32 e = 0; const Var *v = (const Var *)((const u8 *)in - 8); switch (from) { case V_EMPTY: d = dec_int(0); break; case V_I1: d = dec_int(v->i1); break; case V_UI1: d = dec_int(v->u1); break; case V_I2: d = dec_int(v->i2); break; case V_UI2: d = dec_int(v->u2); break; case V_I4: case V_INT: d = dec_int(v->i4); break; case V_UI4: case V_UINT: d = dec_int(v->u4); break; case V_I8: d = dec_int(v->i8); break; case V_UI8: d = dec_int((i128)v->q); break; case V_BOOL: d = dec_int(v->i2 ? -1 : 0); break;
            case V_R4: e = dec_real(v->r4, 7, &d); break; case V_R8: case V_DATE: e = dec_real(v->r8, 15, &d); break; case V_CY: { const u64 m = v->i8 < 0 ? -(u64)v->i8 : v->q; d = (Dec){ 0, 4, v->i8 < 0 ? 0x80 : 0, 0, m }; break; } case V_BSTR: { char *t = txt(v->p); if (!t) return DISP_E_TYPEMISMATCH; e = dec_scan(t, &d); free(t); break; } default: return DISP_E_TYPEMISMATCH; } if (!e) *(Dec *)out = d; return e; }
    const Dec *d = in; i128 n; u32 e = 0; u64 *q = out; switch (to) {
#define INT(t, lo, hi) if (!(e = dec_i64(d, lo, hi, &n))) *(t *)out = (t)n; break
        case V_I1: INT(i8, -128, 127); case V_UI1: INT(u8, 0, 255); case V_I2: INT(i16, -32768, 32767); case V_UI2: INT(u16, 0, 65535); case V_I4: case V_INT: INT(i32, INT32_MIN, INT32_MAX); case V_UI4: case V_UINT: INT(u32, 0, 0xffffffffll); case V_I8: INT(i64, INT64_MIN, INT64_MAX); case V_UI8: INT(u64, 0, UINT64_MAX);
        case V_BOOL: *(i16 *)out = dm(d) ? -1 : 0; break; case V_R4: *(float *)out = (float)dec_r8(d); break; case V_R8: *(double *)out = dec_r8(d); break; case V_DATE: { const double v = dec_r8(d); if (v < -657434.0 || v >= 2958466.0) return DISP_E_OVERFLOW; *(double *)out = v; break; }
        case V_CY: { Dec t = *d; const Dec k = dec_int(10000); if ((e = dec_mul(&t, &k, &t)) || (e = dec_i64(&t, INT64_MIN, INT64_MAX, &n))) return e; *(i64 *)out = (i64)n; break; }
        case V_BSTR: { char t[64]; dec_text(d, t); dec_trim(t); *q = bstr8(t); return *q ? 0 : E_OUTOFMEMORY; } default: return DISP_E_TYPEMISMATCH; } return e; }
// ---- VarDec*, và Var<X>FromDec ----
#define DO P(Dec, 0)
#define TODEC(name, vt_, fld, get) W(oleaut32, name) { Var v = { .vt = vt_ }; v.fld = get; return P(Dec, 1) ? var_dec_change(P(Dec, 1), V_DEC, &v.q, vt_) : E_INVALIDARG; }
TODEC(VarDecFromUI1, V_UI1, u1, (u8)U32(0)) TODEC(VarDecFromI2, V_I2, i2, (i16)U32(0)) TODEC(VarDecFromI4, V_I4, i4, I32(0)) TODEC(VarDecFromI8, V_I8, i8, (i64)arg(c, 0)) TODEC(VarDecFromR4, V_R4, r4, argf(c, 0)) TODEC(VarDecFromR8, V_R8, r8, argd(c, 0)) TODEC(VarDecFromDate, V_DATE, r8, argd(c, 0)) TODEC(VarDecFromCy, V_CY, i8, (i64)arg(c, 0)) TODEC(VarDecFromBool, V_BOOL, i2, (i16)U32(0)) TODEC(VarDecFromI1, V_I1, i1, (i8)U32(0)) TODEC(VarDecFromUI2, V_UI2, u2, (u16)U32(0)) TODEC(VarDecFromUI4, V_UI4, u4, U32(0)) TODEC(VarDecFromUI8, V_UI8, q, arg(c, 0))
W(oleaut32, VarDecFromStr) { char *t = txt(P(u16, 0)); if (!t) return DISP_E_TYPEMISMATCH; const u32 e = P(Dec, 3) ? dec_scan(t, P(Dec, 3)) : E_INVALIDARG; free(t); return e; }
#define FROMDEC(name, vt_) W(oleaut32, name) { return P(Dec, 0) && P(void, 1) ? var_dec_change(P(void, 1), vt_, P(Dec, 0), V_DEC) : E_INVALIDARG; }
FROMDEC(VarI1FromDec, V_I1) FROMDEC(VarUI1FromDec, V_UI1) FROMDEC(VarI2FromDec, V_I2) FROMDEC(VarUI2FromDec, V_UI2) FROMDEC(VarI4FromDec, V_I4) FROMDEC(VarUI4FromDec, V_UI4) FROMDEC(VarI8FromDec, V_I8) FROMDEC(VarUI8FromDec, V_UI8) FROMDEC(VarR4FromDec, V_R4) FROMDEC(VarR8FromDec, V_R8) FROMDEC(VarDateFromDec, V_DATE) FROMDEC(VarCyFromDec, V_CY) FROMDEC(VarBoolFromDec, V_BOOL)
W(oleaut32, VarBstrFromDec) { return P(Dec, 0) && P(u64, 3) ? var_dec_change(P(void, 3), V_BSTR, P(Dec, 0), V_DEC) : E_INVALIDARG; }
W(oleaut32, VarDecAdd) { return dec_add(P(Dec, 0), P(Dec, 1), false, P(Dec, 2)); }
W(oleaut32, VarDecSub) { return dec_add(P(Dec, 0), P(Dec, 1), true, P(Dec, 2)); }
W(oleaut32, VarDecMul) { return dec_mul(P(Dec, 0), P(Dec, 1), P(Dec, 2)); }
W(oleaut32, VarDecDiv) { return dec_div(P(Dec, 0), P(Dec, 1), P(Dec, 2)); }
W(oleaut32, VarDecCmp) { return (u32)(dec_cmp(P(Dec, 0), P(Dec, 1)) + 1); }
W(oleaut32, VarDecCmpR8) { Dec d; const u32 e = dec_real(argd(c, 1), 15, &d); return e ? (argd(c, 1) > 0 ? 0 : 2) : (u32)(dec_cmp(P(Dec, 0), &d) + 1); }
W(oleaut32, VarDecAbs) { *P(Dec, 1) = *P(Dec, 0); P(Dec, 1)->sign = 0; return 0; }
W(oleaut32, VarDecNeg) { *P(Dec, 1) = *P(Dec, 0); P(Dec, 1)->sign ^= 0x80; return 0; }
W(oleaut32, VarDecFix) { *P(Dec, 1) = dec_cut(P(Dec, 0), 0, 0); return 0; }
W(oleaut32, VarDecInt) { *P(Dec, 1) = dec_cut(P(Dec, 0), 0, 1); return 0; }
W(oleaut32, VarDecRound) { if (I32(1) < 0) return E_INVALIDARG; *P(Dec, 2) = dec_cut(P(Dec, 0), I32(1), 2); return 0; }
// ---- VarCy*: số nguyên nhân 10000 ----
#define CY(i) ((i64)arg(c, i))
static u32 cy_put(i128 v, i64 *o) { if (v < INT64_MIN || v > INT64_MAX) return DISP_E_OVERFLOW; *o = (i64)v; return 0; }
static i128 even_div(i128 a, i64 d) { i128 q = a / d, r = a % d; const i128 t = (r < 0 ? -r : r) * 2; if (t > d || (t == d && q & 1)) q += a < 0 ? -1 : 1; return q; }
W(oleaut32, VarCyAdd) { return cy_put((i128)CY(0) + CY(1), P(i64, 2)); }
W(oleaut32, VarCySub) { return cy_put((i128)CY(0) - CY(1), P(i64, 2)); }
W(oleaut32, VarCyMul) { return cy_put(even_div((i128)CY(0) * CY(1), 10000), P(i64, 2)); }
W(oleaut32, VarCyMulI4) { return cy_put((i128)CY(0) * I32(1), P(i64, 2)); }
W(oleaut32, VarCyMulI8) { return cy_put((i128)CY(0) * CY(1), P(i64, 2)); }
W(oleaut32, VarCyNeg) { return cy_put(-(i128)CY(0), P(i64, 1)); }
W(oleaut32, VarCyAbs) { return cy_put(CY(0) < 0 ? -(i128)CY(0) : CY(0), P(i64, 1)); }
W(oleaut32, VarCyFix) { return cy_put((i128)(CY(0) / 10000) * 10000, P(i64, 1)); }
W(oleaut32, VarCyInt) { i64 q = CY(0) / 10000; if (CY(0) % 10000 < 0) q--; return cy_put((i128)q * 10000, P(i64, 1)); }
W(oleaut32, VarCyRound) { static const i64 k[] = { 10000, 1000, 100, 10 }; const int n = I32(1); if (n < 0) return E_INVALIDARG; if (n >= 4) { *P(i64, 2) = CY(0); return 0; } return cy_put(even_div(CY(0), k[n]) * k[n], P(i64, 2)); }
W(oleaut32, VarCyCmp) { return CY(0) < CY(1) ? 0 : CY(0) > CY(1) ? 2 : 1; }
W(oleaut32, VarCyCmpR8) { const double a = (double)CY(0) / 10000, b = argd(c, 1); return a < b ? 0 : a > b ? 2 : 1; }
W(oleaut32, VarR4CmpR8) { const double a = argf(c, 0), b = argd(c, 1); return a < b ? 0 : a > b ? 2 : 1; }
W(oleaut32, VarR8Pow) { const double r = pow(argd(c, 0), argd(c, 1)); if (!isfinite(r)) return DISP_E_OVERFLOW; *P(double, 2) = r; return 0; }
static double r8_round(double v, int n) { if (n > 15) return v; char t[400]; const double p = pow(10, n), s = v * p; if (!isfinite(s)) return v; snprintf(t, sizeof t, "%.15g", s); const double e = nearbyint(strtod(t, NULL)); snprintf(t, sizeof t, "%.0fe-%d", e, n); return strtod(t, NULL); }
W(oleaut32, VarR8Round) { if (I32(1) < 0) return E_INVALIDARG; *P(double, 2) = r8_round(argd(c, 0), I32(1)); return 0; }
// ---- từ IDispatch: đọc thuộc tính mặc định rồi đổi kiểu ----
static u32 disp_get(void *d, u32 lcid, u16 vt, void *o, u32 size) { static const Guid none; Var v = { 0 }, r = { 0 }; u64 par[3] = { 0 }; if (!d) return DISP_E_BADVARTYPE; const u64 a[8] = { 0, (u64)&none, lcid, 2, (u64)par, (u64)&v, 0, 0 }; u32 e = com_call(d, 6, 8, a); if (e) return DISP_E_TYPEMISMATCH; e = (u32)OA("VariantChangeTypeEx", (u64)&r, (u64)&v, lcid, 0, vt); OA("VariantClear", (u64)&v); if (e) return e; memcpy(o, vt == V_DEC ? (void *)&r : (void *)&r.q, size); return 0; }
#define FROMDISP(name, vt_, n) W(oleaut32, name) { return P(void, 2) ? disp_get(P(void, 0), U32(1), vt_, P(void, 2), n) : E_INVALIDARG; }
FROMDISP(VarI1FromDisp, V_I1, 1) FROMDISP(VarUI1FromDisp, V_UI1, 1) FROMDISP(VarI2FromDisp, V_I2, 2) FROMDISP(VarUI2FromDisp, V_UI2, 2) FROMDISP(VarI4FromDisp, V_I4, 4) FROMDISP(VarUI4FromDisp, V_UI4, 4) FROMDISP(VarI8FromDisp, V_I8, 8) FROMDISP(VarUI8FromDisp, V_UI8, 8) FROMDISP(VarR4FromDisp, V_R4, 4) FROMDISP(VarR8FromDisp, V_R8, 8) FROMDISP(VarDateFromDisp, V_DATE, 8) FROMDISP(VarCyFromDisp, V_CY, 8) FROMDISP(VarBoolFromDisp, V_BOOL, 2) FROMDISP(VarDecFromDisp, V_DEC, 16)
W(oleaut32, VarBstrFromDisp) { return P(void, 3) ? disp_get(P(void, 0), U32(1), V_BSTR, P(void, 3), 8) : E_INVALIDARG; }

// ======== phép tính trên VARIANT ========
static bool plain(u16 t) { return t <= V_DATE || t == V_BSTR || t == V_BOOL || t == V_DEC || (t >= V_I1 && t <= V_UINT); }
static u32 v_load(Var *o, const Var *v) { if (!v) return E_INVALIDARG; const u32 e = v->vt & 0x4000 ? (u32)OA("VariantCopyInd", (u64)o, (u64)v) : (u32)OA("VariantCopy", (u64)o, (u64)v); if (e) return e; if (o->vt == V_DISP) { Var r = { 0 }; const u32 x = disp_get(o->p, 0x409, V_R8, &r.q, 8); if (x) return x; OA("VariantClear", (u64)o); r.vt = V_R8; *o = r; } return plain(o->vt) ? 0 : DISP_E_TYPEMISMATCH; }
static void v_drop(Var *v) { if (v->vt == V_BSTR || v->vt == V_DISP) OA("VariantClear", (u64)v); v->vt = 0; }
static u32 v_num(Var *v, u16 vt) { if (v->vt == vt) return 0; Var r = { 0 }; const u32 e = (u32)OA("VariantChangeType", (u64)&r, (u64)v, 0, vt); if (e) return e; v_drop(v); *v = r; return 0; }
static Dec v_dec(const Var *v) { Dec d; memcpy(&d, v, 16); d.res = 0; return d; }
static void v_setdec(Var *o, const Dec *d) { memset(o, 0, 24); memcpy(o, d, 16); o->vt = V_DEC; }
static int width_of(u16 t) { switch (t) { case V_UI1: return 1; case V_EMPTY: case V_I2: case V_BOOL: case V_I1: return 2; case V_I4: case V_INT: case V_UI2: return 3; case V_UI4: case V_UINT: case V_I8: case V_UI8: return 4; } return 0; } // cỡ số nguyên; 0 là không nguyên
static u32 v_int(Var *o, i128 v, int w, bool grow) { // nhỏ nhất đủ chỗ từ cỡ w trở lên; hết chỗ thì sang số thực
    memset(o, 0, 24); if (w <= 1 && v >= 0 && v <= 255) { o->vt = V_UI1; o->u1 = (u8)v; return 0; } if (w <= 2 && v >= -32768 && v <= 32767) { o->vt = V_I2; o->i2 = (i16)v; return 0; } if (w <= 3 && v >= INT32_MIN && v <= INT32_MAX) { o->vt = V_I4; o->i4 = (i32)v; return 0; }
    if (w == 4 && v >= INT64_MIN && v <= INT64_MAX) { o->vt = V_I8; o->i8 = (i64)v; return 0; } if (!grow) return DISP_E_OVERFLOW; o->vt = V_R8; o->r8 = (double)v; return 0; }
enum { ADD, SUB, MUL };
static u32 arith(Cpu *c, int op) {
    Var a = { 0 }, b = { 0 }, *o = P(Var, 2); if (!o) return E_INVALIDARG; u32 e = v_load(&a, P(Var, 0)); if (!e) e = v_load(&b, P(Var, 1)); Var r = { 0 }; if (e) goto end;
    if (a.vt == V_NULL || b.vt == V_NULL) { r.vt = V_NULL; goto end; } if (op == ADD && a.vt == V_BSTR && b.vt == V_BSTR) { r.vt = V_BSTR; e = (u32)OA("VarBstrCat", a.q, b.q, (u64)&r.q); goto end; }
    const int wa = width_of(a.vt), wb = width_of(b.vt); const bool date = a.vt == V_DATE || b.vt == V_DATE, both = a.vt == V_DATE && b.vt == V_DATE;
    if (wa && wb) { if ((e = v_num(&a, V_I8)) || (e = v_num(&b, V_I8))) goto end; const i128 v = op == ADD ? (i128)a.i8 + b.i8 : op == SUB ? (i128)a.i8 - b.i8 : (i128)a.i8 * b.i8; e = v_int(&r, v, MAX(wa, wb), true); }
    else if (a.vt == V_DEC || b.vt == V_DEC) { if ((e = v_num(&a, V_DEC)) || (e = v_num(&b, V_DEC))) goto end; Dec x = v_dec(&a), y = v_dec(&b), z; e = op == MUL ? dec_mul(&x, &y, &z) : dec_add(&x, &y, op == SUB, &z); if (!e) v_setdec(&r, &z); }
    else if ((a.vt == V_CY || b.vt == V_CY) && a.vt != V_R8 && b.vt != V_R8 && a.vt != V_R4 && b.vt != V_R4 && !date) { if ((e = v_num(&a, V_CY)) || (e = v_num(&b, V_CY))) goto end; r.vt = V_CY; e = cy_put(op == ADD ? (i128)a.i8 + b.i8 : op == SUB ? (i128)a.i8 - b.i8 : even_div((i128)a.i8 * b.i8, 10000), &r.i8); }
    else { const bool small = (a.vt == V_R4 || (wa && wa < 3)) && (b.vt == V_R4 || (wb && wb < 3)); if ((e = v_num(&a, V_R8)) || (e = v_num(&b, V_R8))) goto end; const double v = op == ADD ? a.r8 + b.r8 : op == SUB ? a.r8 - b.r8 : a.r8 * b.r8; if (!isfinite(v)) { e = DISP_E_OVERFLOW; goto end; } if (small && fabs(v) <= 3.4028234e38) { r.vt = V_R4; r.r4 = (float)v; } else { r.vt = date && op != MUL && !(both && op == SUB) ? V_DATE : V_R8; r.r8 = v; } }
end: v_drop(&a); v_drop(&b); if (!e) *o = r; else o->vt = V_EMPTY; return e; }
W(oleaut32, VarAdd) { return arith(c, ADD); }
W(oleaut32, VarSub) { return arith(c, SUB); }
W(oleaut32, VarMul) { return arith(c, MUL); }
#define TWO Var a = { 0 }, b = { 0 }, r = { 0 }, *o = P(Var, 2); if (!o) return E_INVALIDARG; u32 e = v_load(&a, P(Var, 0)); if (!e) e = v_load(&b, P(Var, 1)); if (e) goto end
#define TWOEND end: v_drop(&a); v_drop(&b); if (!e) *o = r; else o->vt = V_EMPTY; return e
W(oleaut32, VarDiv) { TWO; if (a.vt == V_NULL || b.vt == V_NULL) { r.vt = V_NULL; goto end; }
    if (a.vt == V_DEC || b.vt == V_DEC) { if ((e = v_num(&a, V_DEC)) || (e = v_num(&b, V_DEC))) goto end; Dec x = v_dec(&a), y = v_dec(&b), z; if (!(e = dec_div(&x, &y, &z))) v_setdec(&r, &z); goto end; }
    const bool small = (a.vt == V_R4 || (width_of(a.vt) && width_of(a.vt) < 3)) && (b.vt == V_R4 || (width_of(b.vt) && width_of(b.vt) < 3)) && (a.vt == V_R4 || b.vt == V_R4); if ((e = v_num(&a, V_R8)) || (e = v_num(&b, V_R8))) goto end;
    if (b.r8 == 0) { e = a.r8 == 0 ? DISP_E_OVERFLOW : DISP_E_DIVBYZERO; goto end; } const double v = a.r8 / b.r8; if (!isfinite(v)) { e = DISP_E_OVERFLOW; goto end; } if (small) r.vt = V_R4, r.r4 = (float)v; else r.vt = V_R8, r.r8 = v; TWOEND; }
static u32 idiv(Cpu *c, bool mod) { TWO; if (a.vt == V_NULL || b.vt == V_NULL) { r.vt = V_NULL; goto end; } const int wa = width_of(a.vt), wb = width_of(b.vt), w = wa && wb ? MAX(wa, wb) : wa == 4 || wb == 4 ? 4 : 3; if ((e = v_num(&a, V_I8)) || (e = v_num(&b, V_I8))) goto end; if (!b.i8) { e = DISP_E_DIVBYZERO; goto end; } e = v_int(&r, mod ? (i128)a.i8 % b.i8 : (i128)a.i8 / b.i8, w, false); TWOEND; }
W(oleaut32, VarIdiv) { return idiv(c, false); }
W(oleaut32, VarMod) { return idiv(c, true); }
W(oleaut32, VarPow) { TWO; if (a.vt == V_NULL || b.vt == V_NULL) { r.vt = V_NULL; goto end; } if ((e = v_num(&a, V_R8)) || (e = v_num(&b, V_R8))) goto end; r.vt = V_R8; r.r8 = pow(a.r8, b.r8); if (!isfinite(r.r8)) e = DISP_E_OVERFLOW; TWOEND; }
W(oleaut32, VarCat) { TWO; if (a.vt == V_NULL && b.vt == V_NULL) { r.vt = V_NULL; goto end; } if (a.vt == V_NULL) a.vt = V_EMPTY; if (b.vt == V_NULL) b.vt = V_EMPTY; if ((e = v_num(&a, V_BSTR)) || (e = v_num(&b, V_BSTR))) goto end; r.vt = V_BSTR; e = (u32)OA("VarBstrCat", a.q, b.q, (u64)&r.q); TWOEND; }
static u32 bits(Cpu *c, int op) { // 0 and, 1 or, 2 xor, 3 eqv, 4 imp. NULL là "không biết"
    TWO; const bool na = a.vt == V_NULL, nb = b.vt == V_NULL, bl = (a.vt == V_BOOL || na) && (b.vt == V_BOOL || nb); const int wa = width_of(a.vt), wb = width_of(b.vt), w = wa || wb ? MAX(MAX(wa, wb), 1) : 3; if ((!na && (e = v_num(&a, V_I8))) || (!nb && (e = v_num(&b, V_I8)))) goto end; i64 v = 0;
    if (na || nb) { const i64 k = na ? b.i8 : a.i8; bool known = false; if (na && nb) known = false; else if (op == 0 && k == 0) known = true, v = 0; else if (op == 1 && k == -1) known = true, v = -1; else if (op == 4 && ((!na && k == 0) || (!nb && k == -1))) known = true, v = -1; if (!known) { r.vt = V_NULL; goto end; } }
    else v = op == 0 ? a.i8 & b.i8 : op == 1 ? a.i8 | b.i8 : op == 2 ? a.i8 ^ b.i8 : op == 3 ? ~(a.i8 ^ b.i8) : ~a.i8 | b.i8;
    if (bl) r.vt = V_BOOL, r.i2 = (i16)v; else e = v_int(&r, w == 1 ? (u8)v : v, w, false); TWOEND; }
W(oleaut32, VarAnd) { return bits(c, 0); }
W(oleaut32, VarOr) { return bits(c, 1); }
W(oleaut32, VarXor) { return bits(c, 2); }
W(oleaut32, VarEqv) { return bits(c, 3); }
W(oleaut32, VarImp) { return bits(c, 4); }
enum { NEG, ABS, FIX, INTG, RND };
static u32 unary(const Var *in, Var *o, int op, int places) {
    Var a = { 0 }, r = { 0 }; if (!o) return E_INVALIDARG; u32 e = v_load(&a, in); if (e) return e; if (a.vt == V_NULL) { *o = (Var){ .vt = V_NULL }; return 0; } if (a.vt == V_BSTR && (e = v_num(&a, V_R8))) { v_drop(&a); return e; } const int w = width_of(a.vt); double d = 0; const u16 was = a.vt;
    if (w) { if (op >= FIX || (op == ABS && was == V_UI1)) { if (was == V_EMPTY || was == V_BOOL) { const i16 v = was == V_BOOL ? a.i2 : 0; r.vt = V_I2; r.i2 = v; } else r = a; } else { if ((e = v_num(&a, V_I8))) return e; e = v_int(&r, op == NEG ? -(i128)a.i8 : a.i8 < 0 ? -(i128)a.i8 : a.i8, MAX(w, 2), true); } }
    else if (was == V_DEC) { Dec x = v_dec(&a); if (op == NEG) { if (dm(&x)) x.sign ^= 0x80; } else if (op == ABS) x.sign = 0; else x = dec_cut(&x, op == RND ? places : 0, op == FIX ? 0 : op == INTG ? 1 : 2); v_setdec(&r, &x); }
    else if (was == V_CY) { r.vt = V_CY; const i64 v = a.i8; static const i64 k[] = { 10000, 1000, 100, 10, 1 }; if (op == NEG || (op == ABS && v < 0)) e = cy_put(-(i128)v, &r.i8); else if (op == ABS) r.i8 = v; else if (op == FIX) r.i8 = v / 10000 * 10000; else if (op == INTG) r.i8 = (v / 10000 - (v % 10000 < 0)) * 10000; else e = cy_put(even_div(v, k[MIN(places, 4)]) * k[MIN(places, 4)], &r.i8); }
    else { d = was == V_R4 ? a.r4 : a.r8; d = op == NEG ? -d : op == ABS ? fabs(d) : op == FIX ? trunc(d) : op == INTG ? floor(d) : r8_round(d, places); r.vt = was; if (was == V_R4) r.r4 = (float)d; else r.r8 = d; } if (!e) *o = r; return e; }
W(oleaut32, VarNeg) { return unary(P(Var, 0), P(Var, 1), NEG, 0); }
W(oleaut32, VarAbs) { return unary(P(Var, 0), P(Var, 1), ABS, 0); }
W(oleaut32, VarFix) { return unary(P(Var, 0), P(Var, 1), FIX, 0); }
W(oleaut32, VarInt) { return unary(P(Var, 0), P(Var, 1), INTG, 0); }
W(oleaut32, VarRound) { return I32(1) < 0 ? E_INVALIDARG : unary(P(Var, 0), P(Var, 2), RND, I32(1)); }
W(oleaut32, VarNot) { Var a = { 0 }, r = { 0 }; if (!P(Var, 1)) return E_INVALIDARG; u32 e = v_load(&a, P(Var, 0)); if (e) return e; if (a.vt == V_NULL) { P(Var, 1)->vt = V_NULL; return 0; } if (a.vt == V_BOOL) r.vt = V_BOOL, r.i2 = (i16)~a.i2; else if (a.vt == V_UI1) r.vt = V_UI1, r.u1 = (u8)~a.u1; else { const int w = width_of(a.vt) ? MAX(width_of(a.vt), 2) : 3; if ((e = v_num(&a, V_I8))) return e; e = v_int(&r, ~a.i8, w, false); } if (!e) *P(Var, 1) = r; return e; }

// ======== tách số trong chữ: NUMPARSE ========
typedef struct { i32 digits; u32 in, out; i32 used, shift, pow10; } NumParse;
W(oleaut32, VarParseNumFromStr) { // cờ vào, ra: NUMPRS_* của oleauto.h
    const u16 *s = P(u16, 0); NumParse *p = P(NumParse, 3); u8 *d = P(u8, 4); if (!s || !p || !d) return E_INVALIDARG; const int cap = p->digits; const u32 in = p->in; u32 out = 0; int i = 0, n = 0, exp10 = 0; bool minus = false, dot = false, any = false, lost = false; p->shift = p->pow10 = 0;
    if (s[i] == ' ' && in & 1) { out |= 1; while (s[i] == ' ' || s[i] == 9) i++; } if (s[i] == '$' && in & 0x400) { out |= 0x400; i++; } if (s[i] == '-' && in & 0x10) { minus = true; out |= 0x10; i++; } else if (s[i] == '+' && in & 4) { out |= 4; i++; } else if (s[i] == '(' && in & 0x80) { minus = true; out |= 0x80; i++; } if (s[i] == '$' && in & 0x400) { out |= 0x400; i++; }
    if (s[i] == '&' && in & 0x40 && ((s[i + 1] | 32) == 'h' || (s[i + 1] | 32) == 'o')) { const bool hex = (s[i + 1] | 32) == 'h'; out |= 0x40; i += 2; for (;; i++) { const u16 ch = s[i]; const int v = ch >= '0' && ch <= '9' ? ch - '0' : hex && (ch | 32) >= 'a' && (ch | 32) <= 'f' ? (ch | 32) - 'a' + 10 : 99; if (v >= (hex ? 16 : 8)) break; if (!n && !v) { any = true; continue; } if (n >= cap) return DISP_E_OVERFLOW; d[n++] = (u8)v; any = true; } p->shift = hex ? 4 : 3; if (!any) return DISP_E_TYPEMISMATCH; if (!n) d[n++] = 0; p->digits = n; p->out = out; p->used = i; return s[i] ? DISP_E_TYPEMISMATCH : 0; }
    for (;; i++) { const u16 ch = s[i]; if (ch >= '0' && ch <= '9') { any = true; if (!n && ch == '0') { if (dot) exp10--; continue; } if (n < cap) { d[n++] = (u8)(ch - '0'); if (dot) exp10--; } else { lost |= ch != '0'; if (!dot) exp10++; } } else if (ch == '.' && in & 0x100 && !dot) { dot = true; out |= 0x100; } else if (ch == ',' && in & 0x200 && !dot && any) out |= 0x200; else break; }
    if (!any) return DISP_E_TYPEMISMATCH; if ((s[i] | 32) == 'e' && in & 0x800) { int k = i + 1, v = 0; bool m = false; if (s[k] == '+' || s[k] == '-') m = s[k++] == '-'; if (s[k] >= '0' && s[k] <= '9') { while (s[k] >= '0' && s[k] <= '9') { if (v < 10000) v = v * 10 + s[k] - '0'; k++; } exp10 += m ? -v : v; out |= 0x800; i = k; } }
    if (s[i] == ')' && out & 0x80) i++; else if (out & 0x80) return DISP_E_TYPEMISMATCH; if (s[i] == ' ' && in & 2) { out |= 2; while (s[i] == ' ' || s[i] == 9) i++; } if (s[i] == '-' && in & 0x20 && !minus) { minus = true; out |= 0x20; i++; } else if (s[i] == '+' && in & 8) { out |= 8; i++; }
    while (n > 1 && !d[n - 1]) n--, exp10++; if (!n) { d[n++] = 0; exp10 = 0; } if (lost) out |= 0x20000; if (minus) out |= 0x10000; if (exp10 < 0) out |= 0; p->digits = n; p->out = out; p->pow10 = exp10; p->used = i; return s[i] && !(in & 0x1000) ? DISP_E_TYPEMISMATCH : 0; }
W(oleaut32, VarNumFromParseNum) { // chọn kiểu hẹp nhất trong mặt nạ
    const NumParse *p = P(NumParse, 0); const u8 *d = P(u8, 1); const u32 want = U32(2); Var *o = P(Var, 3); if (!p || !d || !o) return E_INVALIDARG; memset(o, 0, 24); static const u8 order[] = { V_I1, V_UI1, V_I2, V_UI2, V_I4, V_UI4, V_I8, V_UI8 }; const bool m = p->out & 0x10000;
    if (p->shift) { u64 v = 0; for (int i = 0; i < p->digits; i++) { if (v >> (64 - p->shift)) return DISP_E_OVERFLOW; v = v << p->shift | d[i]; } static const u8 sz[] = { 1, 1, 2, 2, 4, 4, 8, 8 }; for (int i = 0; i < 8; i++) if (want & 1u << order[i] && (sz[i] == 8 || !(v >> (sz[i] * 8)))) { o->vt = order[i]; memcpy(&o->q, &v, sz[i]); return 0; } if (want & 1u << V_R8) { o->vt = V_R8; o->r8 = (double)v; return 0; } return DISP_E_OVERFLOW; }
    char t[400]; int n = 0; if (m) t[n++] = '-'; for (int i = 0; i < p->digits && n < 300; i++) t[n++] = (char)('0' + d[i]); snprintf(t + n, sizeof t - (size_t)n, "e%d", p->pow10); Dec x; const bool fits = !dec_scan(t, &x), whole = fits && x.scale == 0; const double v = strtod(t, NULL);
    if (whole) for (int i = 0; i < 8; i++) if (want & 1u << order[i] && !var_dec_change(&o->q, order[i], &x, V_DEC)) { o->vt = order[i]; return 0; }
    if (want & 1u << V_R4 && p->digits <= 7 && fabs(v) < 3.4e38 && !(want & 1u << V_R8)) { o->vt = V_R4; o->r4 = (float)v; return 0; } if (want & 1u << V_CY && fits && x.scale <= 4 && !var_dec_change(&o->q, V_CY, &x, V_DEC)) { o->vt = V_CY; return 0; } if (want & 1u << V_R8 && isfinite(v) && (p->digits <= 15 || !(want & 1u << V_DEC))) { o->vt = V_R8; o->r8 = v; return 0; } if (want & 1u << V_DEC && fits) { memcpy(o, &x, 16); o->vt = V_DEC; return 0; }
    for (int i = 0; i < 8 && fits; i++) if (want & 1u << order[i] && !var_dec_change(&o->q, order[i], &x, V_DEC)) { o->vt = order[i]; return 0; } if (want & 1u << V_R4 && fabs(v) < 3.4e38) { o->vt = V_R4; o->r4 = (float)v; return 0; } if (want & 1u << V_BOOL) { o->vt = V_BOOL; o->i2 = v != 0 ? -1 : 0; return 0; } return DISP_E_OVERFLOW; }

// ======== định dạng ========
typedef struct { u16 y, mo, wd, d, h, mi, s, ms; } St;
static const char *const months[] = { "January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December" }, *const days[] = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };
static u32 out_bstr(u64 *o, const char *s) { return (*o = bstr8(s)) ? 0 : E_OUTOFMEMORY; }
static void group(char *o, const char *t, int places, int lead, bool paren, bool grp) { // t: chữ của DECIMAL đã tròn
    const bool m = *t == '-'; if (m) t++; const char *dot = strchr(t, '.'); const int n = dot ? (int)(dot - t) : (int)strlen(t); char *p = o; if (m) *p++ = paren ? '(' : '-'; if (!(n == 1 && *t == '0' && !lead && places)) for (int i = 0; i < n; i++) { *p++ = t[i]; if (grp && (n - 1 - i) % 3 == 0 && i < n - 1) *p++ = ','; } if (places > 0) { *p++ = '.'; const char *f = dot ? dot + 1 : ""; for (int i = 0; i < places; i++) *p++ = *f ? *f++ : '0'; } if (m && paren) *p++ = ')'; *p = 0; }
static u32 fmt_num(const Var *v, int places, int lead, int paren, int grp, bool percent, const char *cur, u64 *o) { // -2: theo máy, tức 2 số lẻ, số 0 đứng đầu, nhóm ba
    Var a = { 0 }; if (!o) return E_INVALIDARG; *o = 0; u32 e = v_load(&a, v); if (e) return e; if (a.vt == V_NULL) return out_bstr(o, ""); if ((e = v_num(&a, V_DEC))) { v_drop(&a); return e; } Dec d = v_dec(&a); if (percent) { const Dec k = dec_int(100); if ((e = dec_mul(&d, &k, &d))) return e; } if (places < 0) places = 2; const bool m = neg(&d); d = dec_cut(&d, places, 2);
    char t[64], b[160], r[200]; if (m && !dm(&d)) d.sign = 0; dec_text(&d, t); const bool pr = paren == -1 || (paren == -2 && cur); group(b, t, places, lead == -2 ? 1 : lead, pr, grp != 0); if (cur) { char *q = b; char s = 0; if (*q == '-' || *q == '(') s = *q++; snprintf(r, sizeof r, "%s%s%s", s ? (char[2]){ s, 0 } : "", cur, q); } else snprintf(r, sizeof r, "%s%s", b, percent ? "%" : ""); return out_bstr(o, r); }
W(oleaut32, VarFormatNumber) { return fmt_num(P(Var, 0), I32(1), I32(2), I32(3), I32(4), false, NULL, P(u64, 6)); }
W(oleaut32, VarFormatPercent) { return fmt_num(P(Var, 0), I32(1), I32(2), I32(3), I32(4), true, NULL, P(u64, 6)); }
W(oleaut32, VarFormatCurrency) { return fmt_num(P(Var, 0), I32(1), I32(2), I32(3), I32(4), false, "$", P(u64, 6)); }
static u32 to_st(const Var *v, St *s, double *d) { Var a = { 0 }; u32 e = v_load(&a, v); if (e) return e; if ((e = v_num(&a, V_DATE))) { v_drop(&a); return e; } *d = a.r8; const u64 f = api_address("oleaut32", "VariantTimeToSystemTime"); Cpu *c = &self->cpu; c->x[0].q[0] = a.q; const u64 g[2] = { a.q, (u64)s }; return guest_call(c, f, 2, g) ? 0 : DISP_E_OVERFLOW; }
static void date_std(char *o, size_t cap, const St *s, int kind) { const u32 h = s->h % 12 ? s->h % 12 : 12; const char *ap = s->h < 12 ? "AM" : "PM"; switch (kind) { case 1: snprintf(o, cap, "%s, %s %02u, %u", days[s->wd % 7], months[(s->mo + 11) % 12], s->d, s->y); break; case 2: snprintf(o, cap, "%u/%u/%u", s->mo, s->d, s->y); break; case 3: snprintf(o, cap, "%u:%02u:%02u %s", h, s->mi, s->s, ap); break; case 4: snprintf(o, cap, "%02u:%02u", s->h, s->mi); break; default: snprintf(o, cap, "%u/%u/%u %u:%02u:%02u %s", s->mo, s->d, s->y, h, s->mi, s->s, ap); } }
W(oleaut32, VarFormatDateTime) { St s; double d; if (!P(u64, 3)) return E_INVALIDARG; if (I32(1) < 0 || I32(1) > 4) return E_INVALIDARG; const u32 e = to_st(P(Var, 0), &s, &d); if (e) return e; char t[96]; int k = I32(1); if (!k) k = d == floor(d) ? 2 : fabs(d) < 1 ? 3 : 0; date_std(t, sizeof t, &s, k); return out_bstr(P(u64, 3), t); }
W(oleaut32, VarMonthName) { if (I32(0) < 1 || I32(0) > 12 || !P(u64, 3)) return E_INVALIDARG; char t[16]; snprintf(t, sizeof t, U32(1) ? "%.3s" : "%s", months[I32(0) - 1]); return out_bstr(P(u64, 3), t); }
W(oleaut32, VarWeekdayName) { const int first = I32(2); if (I32(0) < 1 || I32(0) > 7 || first < 0 || first > 7 || !P(u64, 4)) return E_INVALIDARG; char t[16]; snprintf(t, sizeof t, U32(1) ? "%.3s" : "%s", days[(I32(0) - 1 + (first ? first - 1 : 0)) % 7]); return out_bstr(P(u64, 4), t); }
static u32 fmt_date(const char *f, const Var *v, char *o, size_t cap) { St s; double d; const u32 e = to_st(v, &s, &d); if (e) return e; const bool ap = strcasestr(f, "am/pm") || strcasestr(f, "a/p"); size_t n = 0; bool after_h = false; o[0] = 0;
    for (const char *p = f; *p && n + 40 < cap;) { if (*p == '"') { p++; while (*p && *p != '"') o[n++] = *p++; if (*p) p++; continue; } if (*p == '\\' && p[1]) { o[n++] = p[1]; p += 2; continue; } if (!strncasecmp(p, "am/pm", 5)) { n += (size_t)sprintf(o + n, p[0] == 'a' ? "%s" : "%s", p[0] == 'a' ? s.h < 12 ? "am" : "pm" : s.h < 12 ? "AM" : "PM"); p += 5; continue; } if (!strncasecmp(p, "a/p", 3)) { o[n++] = p[0] == 'a' ? s.h < 12 ? 'a' : 'p' : s.h < 12 ? 'A' : 'P'; p += 3; continue; }
        const char k = (char)(*p | 32); int r = 0; while ((p[r] | 32) == k && p[r]) r++; const bool min = k == 'n' || (k == 'm' && (after_h || (p[r] == ':' && (p[r + 1] | 32) == 's')));
        if (k == 'd') { n += (size_t)(r == 1 ? sprintf(o + n, "%u", s.d) : r == 2 ? sprintf(o + n, "%02u", s.d) : r == 3 ? sprintf(o + n, "%.3s", days[s.wd % 7]) : r == 4 ? sprintf(o + n, "%s", days[s.wd % 7]) : (date_std(o + n, cap - n, &s, r == 5 ? 2 : 1), (int)strlen(o + n))); } else if (min) n += (size_t)sprintf(o + n, r == 1 ? "%u" : "%02u", s.mi); else if (k == 'm') n += (size_t)(r == 1 ? sprintf(o + n, "%u", s.mo) : r == 2 ? sprintf(o + n, "%02u", s.mo) : r == 3 ? sprintf(o + n, "%.3s", months[(s.mo + 11) % 12]) : sprintf(o + n, "%s", months[(s.mo + 11) % 12]));
        else if (k == 'y') { static const u16 cum[] = { 0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334 }; const bool leap = s.y % 4 == 0 && (s.y % 100 || s.y % 400 == 0); n += (size_t)(r == 1 ? sprintf(o + n, "%u", cum[(s.mo + 11) % 12] + s.d + (leap && s.mo > 2)) : r == 2 ? sprintf(o + n, "%02u", s.y % 100) : sprintf(o + n, "%04u", s.y)); } else if (k == 'h') { const u32 h = ap ? s.h % 12 ? s.h % 12 : 12 : s.h; n += (size_t)sprintf(o + n, r == 1 ? "%u" : "%02u", h); } else if (k == 's') n += (size_t)sprintf(o + n, r == 1 ? "%u" : "%02u", s.s); else if (k == 'q') n += (size_t)sprintf(o + n, "%u", (s.mo - 1u) / 3 + 1); else if (k == 'w' && r == 1) n += (size_t)sprintf(o + n, "%u", s.wd + 1u); else { r = 1; o[n++] = *p; }
        if (k == 'h') after_h = true; else if (k >= 'a' && k <= 'z') after_h = false; p += r; } o[n] = 0; return 0; }
static u32 fmt_custom(const char *f, const Var *v, char *o, size_t cap) { // mẫu số: 0 # . , % "chữ" \x, tối đa bốn phần cách bằng ;
    Var a = { 0 }; u32 e = v_load(&a, v); if (e) return e; char sec[4][200] = { "", "", "", "" }; int ns = 0; { size_t k = 0; bool q = false; for (const char *p = f; *p; p++) { if (*p == '"') q = !q; if (*p == ';' && !q) { sec[ns][k] = 0; k = 0; if (++ns == 4) { ns = 3; break; } continue; } if (k < 199) sec[ns][k++] = *p; } sec[ns][k] = 0; ns++; }
    if (a.vt == V_NULL) { snprintf(o, cap, "%s", ns > 3 ? sec[3] : ""); return 0; } if ((e = v_num(&a, V_DEC))) { v_drop(&a); return e; } Dec d = v_dec(&a); bool sign = neg(&d); const char *s = sec[0]; if (sign && ns > 1 && *sec[1]) s = sec[1], sign = false; else if (!dm(&d) && ns > 2 && *sec[2]) s = sec[2]; d.sign = 0;
    int lead = 0, dec = 0, all = 0; bool dot = false, pct = false, grp = false, q = false; for (const char *p = s; *p; p++) { if (*p == '"') { q = !q; continue; } if (q) continue; if (*p == '\\') { if (p[1]) p++; continue; } if (*p == '.') dot = true; else if (*p == '%') pct = true; else if (*p == ',' && !dot) grp = true; else if (*p == '0' || *p == '#') { all++; if (dot) dec++; else if (*p == '0' || lead) lead++; } }
    if (pct) { const Dec k = dec_int(100); dec_mul(&d, &k, &d); } d = dec_cut(&d, dec, 2); if (!dm(&d)) sign = false; char t[64]; dec_text(&d, t); char *pt = strchr(t, '.'); char frac[40] = ""; if (pt) { snprintf(frac, sizeof frac, "%s", pt + 1); *pt = 0; } if (!strcmp(t, "0") && !lead) t[0] = 0; char ip[160]; { const int n = (int)strlen(t), w = MAX(n, lead); int k = 0; for (int i = 0; i < w; i++) { ip[k++] = i < w - n ? '0' : t[i - (w - n)]; if (grp && (w - 1 - i) % 3 == 0 && i < w - 1) ip[k++] = ','; } ip[k] = 0; }
    while ((int)strlen(frac) < dec) strcat(frac, "0"); { int keep = dec, k = 0; const char *p = s; bool in = false; char pat[40] = ""; for (; *p; p++) { if (*p == '.') in = true; else if (in && (*p == '0' || *p == '#') && k < 39) pat[k++] = *p, pat[k] = 0; } while (keep > 0 && pat[keep - 1] == '#' && frac[keep - 1] == '0') keep--; frac[keep] = 0; }
    size_t n = 0; if (sign) o[n++] = '-'; bool wrote = false; dot = q = false; int fi = 0; if (!all) { for (const char *p = s; *p && n + 2 < cap; p++) if (*p != '"') o[n++] = *p; o[n] = 0; return 0; }
    for (const char *p = s; *p && n + 170 < cap; p++) { if (*p == '"') { q = !q; continue; } if (q) { o[n++] = *p; continue; } if (*p == '\\' && p[1]) { o[n++] = *++p; continue; } if ((*p == '0' || *p == '#') && !dot) { if (!wrote) n += (size_t)sprintf(o + n, "%s", ip), wrote = true; } else if (*p == '0' || *p == '#') { if (frac[fi]) o[n++] = frac[fi++]; } else if (*p == ',' && !dot) continue; else if (*p == '.') { if (!wrote) n += (size_t)sprintf(o + n, "%s", ip), wrote = true; dot = true; o[n++] = '.'; } else o[n++] = *p; } o[n] = 0; return 0; }
static bool date_like(const char *f) { bool q = false; for (; *f; f++) { if (*f == '"') q = !q; else if (*f == '\\' && f[1]) f++; else if (!q && strchr("dDmMyYhHnNsSwWqQ", *f)) return true; } return false; }
static u32 fmt_any(const Var *v, const char *f, u64 *o) { // mẫu có tên, mẫu ngày, mẫu số, mẫu chữ
    static const struct { const char *n; const char *as; } named[] = { { "General Number", "" }, { "Currency", "$#,##0.00;($#,##0.00)" }, { "Fixed", "0.00" }, { "Standard", "#,##0.00" }, { "Percent", "0.00%" }, { "Long Date", "dddddd" }, { "Medium Date", "dd-mmm-yy" }, { "Short Date", "ddddd" }, { "Long Time", "h:nn:ss AM/PM" }, { "Medium Time", "hh:nn AM/PM" }, { "Short Time", "hh:nn" }, { "General Date", "" } };
    char r[1024]; if (!o) return E_INVALIDARG; *o = 0; if (!f) f = ""; if (!strcasecmp(f, "True/False") || !strcasecmp(f, "Yes/No") || !strcasecmp(f, "On/Off")) { Var a = { 0 }; u32 e = v_load(&a, v); if (!e) e = v_num(&a, V_BOOL); if (e) return e; const char *y = strchr(f, '/'); if (a.i2) snprintf(r, sizeof r, "%.*s", (int)(y - f), f); else snprintf(r, sizeof r, "%s", y + 1); return out_bstr(o, r); }
    for (size_t i = 0; i < sizeof named / sizeof *named; i++) if (!strcasecmp(f, named[i].n)) { f = named[i].as; break; } if (!*f) { Var a = { 0 }; u32 e = v_load(&a, v); if (e) return e; if (a.vt == V_NULL) return out_bstr(o, ""); e = v_num(&a, V_BSTR); if (e) return e; *o = a.q; return 0; }
    if (v->vt == V_BSTR && strpbrk(f, "@&<>")) { char *t = txt(v->p); if (!t) t = strdup(""); int slots_ = 0; for (const char *p = f; *p; p++) slots_ += *p == '@' || *p == '&'; const bool lo = strchr(f, '<') != NULL, up = strchr(f, '>') != NULL; const int len = (int)strlen(t); int skip = slots_ > len ? slots_ - len : 0, at = 0; size_t n = 0; for (const char *p = f; *p && n + 2 < sizeof r; p++) { if (*p == '@' || *p == '&') { if (skip) { skip--; if (*p == '@') r[n++] = ' '; } else if (t[at]) r[n++] = t[at++]; } else if (*p != '<' && *p != '>' && *p != '!') r[n++] = *p; } while (t[at] && n + 1 < sizeof r) r[n++] = t[at++]; if (n >= sizeof r) n = sizeof r - 1; r[n] = 0; for (size_t i = 0; i < n; i++) { if (lo && r[i] >= 'A' && r[i] <= 'Z') r[i] |= 32; if (up && r[i] >= 'a' && r[i] <= 'z') r[i] &= (char)~32; } free(t); return out_bstr(o, r); }
    const u32 e = date_like(f) ? fmt_date(f, v, r, sizeof r) : fmt_custom(f, v, r, sizeof r); return e ? e : out_bstr(o, r); }
W(oleaut32, VarFormat) { char *f = txt(P(u16, 1)); if (!P(Var, 0)) { free(f); return E_INVALIDARG; } const u32 e = fmt_any(P(Var, 0), f, P(u64, 5)); free(f); return e; }
W(oleaut32, VarTokenizeFormatString) { // chuỗi đã tách là {số ký tự, mẫu}: chỉ VarFormatFromTokens đọc
    const u16 *f = P(u16, 0) ? P(u16, 0) : u""; const u32 n = (u32)wlen(f), need = 4 + n * 2; if (!P(u8, 1)) return E_INVALIDARG; if (P(i32, 6)) *P(i32, 6) = (i32)need; if ((i32)need > I32(2)) return 0x80020013u; *P(u32, 1) = n; memcpy(P(u8, 1) + 4, f, n * 2); return 0; } // DISP_E_BUFFERTOOSMALL
W(oleaut32, VarFormatFromTokens) { const u8 *k = P(u8, 2); if (!P(Var, 0) || !k) return E_INVALIDARG; const u32 n = *(const u32 *)(const void *)k; if (n > 4096) return E_INVALIDARG; u16 *f = calloc(n + 1, 2); if (!f) return E_OUTOFMEMORY; memcpy(f, k + 4, n * 2); char *t = txt(f); free(f); const u32 e = fmt_any(P(Var, 0), t, P(u64, 4)); free(t); return e; }

// ======== UDATE và các hàm nhỏ ========
static u32 from_ud(Cpu *c, int f) { // UDATE {SYSTEMTIME, ngày thứ mấy trong năm}
    if (!arg(c, f) || !P(double, f == 0 ? 2 : 3)) return E_INVALIDARG; return OA("SystemTimeToVariantTime", arg(c, f), arg(c, f == 0 ? 2 : 3)) ? 0 : E_INVALIDARG; }
W(oleaut32, VarDateFromUdate) { return from_ud(c, 0); }
W(oleaut32, VarDateFromUdateEx) { return arg(c, 0) && P(double, 3) ? OA("SystemTimeToVariantTime", arg(c, 0), arg(c, 3)) ? 0 : E_INVALIDARG : E_INVALIDARG; }
W(oleaut32, VarUdateFromDate) { const Var v = { .vt = V_DATE, .r8 = argd(c, 0) }; St s; double d; u16 *o = P(u16, 2); if (!o) return E_INVALIDARG; const u32 e = to_st(&v, &s, &d); if (e) return E_INVALIDARG; static const u16 cum[] = { 0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334 }; memcpy(o, &s, 16); o[8] = (u16)(cum[(s.mo + 11) % 12] + s.d + (s.mo > 2 && s.y % 4 == 0 && (s.y % 100 || s.y % 400 == 0))); return 0; }
W(oleaut32, GetAltMonthNames) { if (P(u64, 1)) *P(u64, 1) = 0; return 0; }                      // chỉ tiếng Ả Rập, Ba Lan, Nga mới có
W(oleaut32, VectorFromBstr) { const u64 b = arg(c, 0); if (!P(u64, 1)) return E_INVALIDARG; const u32 n = (u32)OA("SysStringByteLen", b); const u64 a = OA("SafeArrayCreateVector", 17, 0, n); if (!a) return E_OUTOFMEMORY; if (n) memcpy(*(void **)(void *)((u8 *)a + 16), (void *)b, n); *P(u64, 1) = a; return 0; }
W(oleaut32, BstrFromVector) { const u8 *a = P(u8, 0); if (!a || !P(u64, 1)) return E_INVALIDARG; if (*(const u16 *)(const void *)a != 1 || *(const u32 *)(const void *)(a + 4) != 1) return DISP_E_TYPEMISMATCH; return (*P(u64, 1) = OA("SysAllocStringByteLen", *(const u64 *)(const void *)(a + 16), *(const u32 *)(const void *)(a + 24))) ? 0 : E_OUTOFMEMORY; }
W(oleaut32, ClearCustData) { struct { u32 n, pad; u8 *it; } *d = P(void, 0); if (!d) return 0; for (u32 i = 0; d->it && i < d->n; i++) OA("VariantClear", (u64)(d->it + 40 * i + 16)); if (d->it) proc_free(d->it); d->n = 0; d->it = NULL; return 0; }
W(oleaut32, SafeArrayGetRecordInfo) { u8 *a = P(u8, 0); if (!a || !P(u64, 1)) return E_INVALIDARG; if (!(*(u16 *)(void *)(a + 2) & 0x20)) return E_INVALIDARG; void *r = *(void **)(void *)(a - 8); com_addref(r); *P(void *, 1) = r; return 0; }
W(oleaut32, SafeArraySetRecordInfo) { u8 *a = P(u8, 0); if (!a || !(*(u16 *)(void *)(a + 2) & 0x20)) return E_INVALIDARG; com_addref(P(void, 1)); void **s = (void **)(void *)(a - 8); com_release(*s); *s = P(void, 1); return 0; }
W(oleaut32, GetRecordInfoFromGuids) { if (P(u64, 5)) *P(u64, 5) = 0; return 0x8002801Du; }     // TYPE_E_LIBNOTREGISTERED
W(oleaut32, GetRecordInfoFromTypeInfo) {
    if (!arg(c, 0) || !arg(c, 1)) return E_INVALIDARG;
    *P(u64, 1) = 0;
    missing_event(c, "unsupported", "oleaut32.dll!GetRecordInfoFromTypeInfo");
    return 0x80004001;
}
W(oleaut32, SetOaNoCache) { return 0; }
W(oleaut32, UnRegisterTypeLibForUser) { return 0x8002801Cu; }                                      // TYPE_E_REGISTRYACCESS: chưa hề đăng ký
W(oleaut32, CreateTypeLib) { if (P(u64, 2)) *P(u64, 2) = 0; return E_NOTIMPL; }
W(oleaut32, CreateTypeLib2) { if (P(u64, 2)) *P(u64, 2) = 0; return E_NOTIMPL; }
W(oleaut32, OleTranslateColor) { u32 col = U32(0); if (P(u32, 2)) *P(u32, 2) = 0; if (col >> 24 == 0x80) { if ((col & 0xffff) > 30) return E_INVALIDARG; col = (u32)U32W("GetSysColor", col & 0xffff); } else if (col >> 24 > 2) return E_INVALIDARG; if (P(u32, 2)) *P(u32, 2) = col; return 0; }
W(oleaut32, OleIconToCursor) { return U32W("CopyIcon", arg(c, 1)); }
W(oleaut32, OleLoadPictureEx) { return (u32)OA("OleLoadPicture", arg(c, 0), U32(1), U32(2), arg(c, 3), arg(c, 7)); }
static char *var_text(const Var *v) { return v && v->vt == V_BSTR && v->p ? txt(v->p) : NULL; }
W(oleaut32, OleLoadPictureFile) { char *t = var_text(P(Var, 0)); if (P(u64, 1)) *P(u64, 1) = 0; if (!t) return 0x800A01E1u; u16 *w = task_w(t); free(t); u64 s = 0; u32 r = (u32)WIN("shlwapi", "SHCreateStreamOnFileW", (u64)w, 0x20, (u64)&s); proc_free(w); if (r) return 0x800A0035u; static const Guid disp = { 0x20400, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } }; r = (u32)OA("OleLoadPicture", s, 0, 0, (u64)&disp, arg(c, 1)); com_release((void *)s); return r ? 0x800A01E1u : 0; } // CTL_E_INVALIDPICTURE, CTL_E_FILENOTFOUND
W(oleaut32, OleSavePictureFile) { return 0x800A01E1u; }
W(oleaut32, OleCreatePropertyFrame) { return E_NOTIMPL; }
W(oleaut32, OleCreatePropertyFrameIndirect) { return E_NOTIMPL; }
VAL(oleaut32, DllCanUnloadNow, S_FALSE)
VAL(oleaut32, DllGetClassObject, 0x80040111u)
VAL(oleaut32, DllRegisterServer, 0)
VAL(oleaut32, DllUnregisterServer, 0)
// ---- đóng gói BSTR, VARIANT, SAFEARRAY cho stub do MIDL sinh ----
static u64 al(u64 p, u32 n) { return (p + n - 1) & ~(u64)(n - 1); }
static u64 bs_size(u64 at, u64 s) { return al(at, 4) + 12 + (s ? (u32)OA("SysStringByteLen", s) + 1u : 0) / 2 * 2; }
static u8 *bs_put(u8 *p, u64 s) { p = (u8 *)al((u64)p, 4); const u32 n = s ? (u32)OA("SysStringByteLen", s) : 0, k = (n + 1) / 2, h[3] = { k, s ? n : ~0u, k }; memcpy(p, h, 12); if (n) memcpy(p + 12, (void *)s, n); return p + 12 + k * 2; }
static u8 *bs_get(u8 *p, u64 *s) { p = (u8 *)al((u64)p, 4); u32 h[3]; memcpy(h, p, 12); OA("SysFreeString", *s); *s = h[1] == ~0u ? 0 : OA("SysAllocStringByteLen", (u64)(p + 12), h[1]); return p + 12 + h[2] * 2ull; }
W(oleaut32, BSTR_UserSize) { return bs_size(U32(1), *P(u64, 2)); }
W(oleaut32, BSTR_UserMarshal) { return (u64)bs_put(P(u8, 1), *P(u64, 2)); }
W(oleaut32, BSTR_UserUnmarshal) { return (u64)bs_get(P(u8, 1), P(u64, 2)); }
W(oleaut32, BSTR_UserFree) { if (P(u64, 1)) { OA("SysFreeString", *P(u64, 1)); *P(u64, 1) = 0; } return 0; }
W(oleaut32, VARIANT_UserSize) { const Var *v = P(Var, 2); u64 at = al(U32(1), 8) + 24; return v->vt == V_BSTR ? bs_size(at, v->q) : at; }
W(oleaut32, VARIANT_UserMarshal) { const Var *v = P(Var, 2); u8 *p = (u8 *)al(arg(c, 1), 8); memcpy(p, v, 24); return (u64)(v->vt == V_BSTR ? bs_put(p + 24, v->q) : p + 24); }
W(oleaut32, VARIANT_UserUnmarshal) { Var *v = P(Var, 2); u8 *p = (u8 *)al(arg(c, 1), 8); OA("VariantClear", (u64)v); Var t; memcpy(&t, p, 24); p += 24; if (t.vt == V_BSTR) { t.q = 0; p = bs_get(p, &t.q); *v = t; } else OA("VariantCopy", (u64)v, (u64)&t); return (u64)p; }
W(oleaut32, VARIANT_UserFree) { if (P(Var, 1)) OA("VariantClear", arg(c, 1)); return 0; }
static u64 sa_bytes(u64 a) { u64 n = 1; const u32 d = a ? *(u16 *)a : 0; for (u32 i = 0; i < d; i++) n *= *(u32 *)(a + 24 + 8 * i); return a ? n * *(u32 *)(a + 4) : 0; }
W(oleaut32, LPSAFEARRAY_UserSize) { const u64 a = *P(u64, 2); return al(U32(1), 8) + 16 + (a ? *(u16 *)a * 8ull + sa_bytes(a) : 0); }
W(oleaut32, LPSAFEARRAY_UserMarshal) { const u64 a = *P(u64, 2); u8 *p = (u8 *)al(arg(c, 1), 8); u16 vt = 0; if (a) OA("SafeArrayGetVartype", a, (u64)&vt); const u32 d = a ? *(u16 *)a : 0; const u32 h[4] = { a != 0, vt, d, (u32)sa_bytes(a) }; memcpy(p, h, 16); p += 16; if (a) { memcpy(p, (void *)(a + 24), d * 8ull); p += d * 8ull; memcpy(p, *(void **)(a + 16), h[3]); p += h[3]; } return (u64)p; }
W(oleaut32, LPSAFEARRAY_UserUnmarshal) { u8 *p = (u8 *)al(arg(c, 1), 8); u32 h[4]; memcpy(h, p, 16); p += 16; u64 *o = P(u64, 2); if (*o) OA("SafeArrayDestroy", *o); *o = 0; if (!h[0] || !h[2] || h[2] > 60) return (u64)p; u64 b[60]; for (u32 i = 0; i < h[2]; i++) memcpy(&b[h[2] - 1 - i], p + 8 * i, 8); p += h[2] * 8ull; const u64 a = OA("SafeArrayCreate", h[1], h[2], (u64)b); if (a && sa_bytes(a) == h[3]) memcpy(*(void **)(a + 16), p, h[3]); *o = a; return (u64)(p + h[3]); }
W(oleaut32, LPSAFEARRAY_UserFree) { if (P(u64, 1) && *P(u64, 1)) { OA("SafeArrayDestroy", *P(u64, 1)); *P(u64, 1) = 0; } return 0; }
