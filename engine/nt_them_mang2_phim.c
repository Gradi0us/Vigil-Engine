// msacm32: năm bộ đổi mà Windows 11 có sẵn (IMA ADPCM, MS ADPCM, G.711, GSM 6.10, MP3) và bộ đổi PCM. Viết theo mô tả định dạng của Microsoft và ETSI GSM 06.10.
// Cách làm tròn của bộ mã hoá và bộ đổi tần số được đối chiếu với đầu ra của Windows thật.
#include "nt_them_mang2.h"
#include "mf_dec.h"
#include <math.h>

#define COUNT(a) (sizeof(a) / sizeof *(a))
#define MIN(a, b) ((a) < (b) ? (a) : (b))

#define ACM(n) u64 m_##n(Cpu *c __attribute__((unused)))
enum { BADHANDLE = 5, NODRIVER = 6, NOMEM = 7, NOTSUPPORTED = 8, INVALFLAG = 10, INVALPARAM = 11, NOTPOSSIBLE = 512, UNPREPARED = 514, CANCELED = 515 };
enum { PCM = 1, MSADPCM = 2, ALAW = 6, ULAW = 7, IMA = 17, GSM = 49, MP3 = 85 };
enum { ID0 = 0xac10, HAD0 = 0xac30, MG = 0x4D434153 };
typedef struct { u16 tag, ch; u32 rate, bps; u16 align, bits, extra; } __attribute__((packed)) Wfx;
static u32 get16(const u8 *p) { return p[0] | (u32)p[1] << 8; }
static void put16(u8 *p, int v) { p[0] = (u8)v; p[1] = (u8)(v >> 8); }
static i16 clip(int v) { return (i16)(v < -32768 ? -32768 : v > 32767 ? 32767 : v); }

// ======== G.711 ========
static i16 g711(int tag, u8 v) { int s, e, m, t; if (tag == ULAW) { v = (u8)~v; t = (((v & 15) << 3) + 0x84) << (v >> 4 & 7); return (i16)(v & 0x80 ? 0x84 - t : t - 0x84); } v ^= 0x55; s = v & 0x80; e = v >> 4 & 7; m = v & 15; t = e ? ((m << 4) + 0x108) << (e - 1) : (m << 4) + 8; return (i16)(s ? t : -t); }
static u8 to_g711(int tag, i16 x) {
    int s = x < 0, v = s ? -(int)x : x, e = 7; if (tag == ULAW) { if (v > 32635) v = 32635; v += 0x84; while (e && !(v & (0x80 << e))) e--; if (!e && v > 0x84) v--; /* đoạn đầu: điểm giữa về phía 0 */ return (u8)~((s ? 0x80 : 0) | e << 4 | (v >> (e + 3) & 15)); }
    if (v > 32767) v = 32767;
    while (e && !(v & (0x80 << e))) e--;
    const u8 r = (u8)(e ? e << 4 | (v >> (e + 3) & 15) : v >> 4 & 15);
    return (u8)((r | (s ? 0 : 0x80)) ^ 0x55);
}

// ======== IMA ADPCM ========
static const u16 ima_step[89] = { 7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767 };
static int ima_apply(int *pr, int *ix, int q) { const int st = ima_step[*ix]; int d = st >> 3; if (q & 1) d += st >> 2; if (q & 2) d += st >> 1; if (q & 4) d += st; *pr = clip(q & 8 ? *pr - d : *pr + d); *ix += q & 4 ? 2 * (q & 3) + 2 : -1; *ix = *ix < 0 ? 0 : *ix > 88 ? 88 : *ix; return *pr; }
static u32 ima_dec(const u8 *p, u32 n, int ch, i16 *o) { // n: số byte của khối, khối cuối có thể ngắn
    int pr[2], ix[2]; const u32 frames = 1 + (n - 4 * (u32)ch) / (4 * (u32)ch) * 8;
    for (int k = 0; k < ch; k++, p += 4) { pr[k] = (i16)get16(p); ix[k] = p[2] > 88 ? 88 : p[2]; o[k] = (i16)pr[k]; }
    for (u32 at = 1; at + 7 < frames; at += 8) for (int k = 0; k < ch; k++, p += 4) for (u32 i = 0; i < 8; i++) o[(at + i) * (u32)ch + (u32)k] = (i16)ima_apply(&pr[k], &ix[k], p[i / 2] >> (i & 1 ? 4 : 0) & 15);
    return frames;
}
static void ima_enc(const i16 *s, u32 frames, int ch, int *ix, u8 *o) { // frames = 8k + 1; bậc lượng tử giữ từ khối trước
    int pr[2];
    for (int k = 0; k < ch; k++, o += 4) { pr[k] = s[k]; put16(o, s[k]); o[2] = (u8)ix[k]; o[3] = 0; }
    for (u32 at = 1; at + 7 < frames; at += 8) for (int k = 0; k < ch; k++, o += 4) for (u32 i = 0; i < 8; i++) {
        int e = s[(at + i) * (u32)ch + (u32)k] - pr[k], q = 0, st = ima_step[ix[k]];
        if (e < 0) q = 8, e = -e;
        for (int b = 4; b; b >>= 1, st >>= 1) if (e >= st) q |= b, e -= st;
        ima_apply(&pr[k], &ix[k], q);
        o[i / 2] = (u8)(i & 1 ? o[i / 2] | q << 4 : q);
    }
}

// ======== MS ADPCM ========
static const i16 ms_std[7][2] = { { 256, 0 }, { 512, -256 }, { 0, 0 }, { 192, 64 }, { 240, 0 }, { 460, -208 }, { 392, -232 } };
static const u16 ms_adapt[16] = { 230, 230, 230, 230, 307, 409, 512, 614, 768, 614, 512, 409, 307, 230, 230, 230 };
typedef struct { int c0, c1, de, s1, s2; } MsCh;
static int ms_apply(MsCh *m, int v) { const int s = clip((i32)((u32)((m->s1 * m->c0 + m->s2 * m->c1) >> 8) + (u32)(v & 8 ? v - 16 : v) * (u32)m->de)); /* dữ liệu hỏng: tràn 32 bit như Windows */ m->s2 = m->s1; m->s1 = s; m->de = (i32)(ms_adapt[v] * (u32)m->de) >> 8; if (m->de < 16) m->de = 16; return s; }
static u32 ms_dec(const u8 *p, u32 n, int ch, const i16 (*coef)[2], int ncoef, i16 *o) {
    MsCh m[2]; const u8 *q = p; const u32 frames = 2 + (n - 7 * (u32)ch) * 2 / (u32)ch;
    for (int k = 0; k < ch; k++) { const int i = *q++; m[k].c0 = coef[i < ncoef ? i : 0][0]; m[k].c1 = coef[i < ncoef ? i : 0][1]; }
    for (int k = 0; k < ch; k++, q += 2) m[k].de = (i16)get16(q);
    for (int k = 0; k < ch; k++, q += 2) o[ch + k] = (i16)(m[k].s1 = (i16)get16(q));
    for (int k = 0; k < ch; k++, q += 2) o[k] = (i16)(m[k].s2 = (i16)get16(q));
    for (u32 i = 0; i < (frames - 2) * (u32)ch; i++) o[2 * (u32)ch + i] = (i16)ms_apply(&m[ch == 2 ? i & 1 : 0], i & 1 ? q[i / 2] & 15 : q[i / 2] >> 4);
    return frames;
}
static void ms_enc(const i16 *s, u32 frames, int ch, u8 *o) { // Windows mã hoá một lượt: luôn dùng bộ hệ số 2 (0, 0), bậc đầu bằng 1/4 biên độ trung bình của ba mẫu sau hai mẫu mồi
    MsCh m[2]; u8 *q = o;
    for (int k = 0; k < ch; k++) {
        int sum = 0, n = 0;
        for (u32 i = 2; i < 5 && i < frames; i++, n++) sum += abs(s[i * (u32)ch + (u32)k]);
        m[k] = (MsCh){ 0, 0, n ? sum / n / 4 : 16, s[ch + k], s[k] };
        if (m[k].de < 16) m[k].de = 16;
        *q++ = 2;
    }
    for (int k = 0; k < ch; k++, q += 2) put16(q, m[k].de);
    for (int k = 0; k < ch; k++, q += 2) put16(q, m[k].s1);
    for (int k = 0; k < ch; k++, q += 2) put16(q, m[k].s2);
    for (u32 i = 0; i < (frames - 2) * (u32)ch; i++) {
        MsCh *x = &m[ch == 2 ? i & 1 : 0]; int v = s[2 * (u32)ch + i] / x->de; // chia cắt về 0
        v = (v < -8 ? -8 : v > 7 ? 7 : v) & 15; ms_apply(x, v);
        q[i / 2] = (u8)(i & 1 ? q[i / 2] | v : v << 4);
    }
}

// ======== GSM 06.10 toàn tốc, đóng gói 65 byte cho hai khung như WAV ========
typedef struct { i16 dp[280], u[8], v[9], rp[8][2], z1, mp, msr; i32 l2; int nrp; i16 larp[8]; } GsmDir; // dp: 120 mẫu dư cũ đứng trước
static i16 g_mult(int a, int b) { return a == -32768 && b == -32768 ? 32767 : (i16)(a * b >> 15); }
static i16 g_mr(int a, int b) { return a == -32768 && b == -32768 ? 32767 : (i16)((a * b + 16384) >> 15); }
static i16 g_abs(int a) { return a == -32768 ? 32767 : (i16)(a < 0 ? -a : a); }
static int g_norm(i32 a) { return a < 0 ? (a <= -1073741824 ? 0 : __builtin_clz((u32)~a) - 1) : a ? __builtin_clz((u32)a) - 1 : 0; }
static i32 g_ladd(i32 a, i64 b) { const i64 v = a + b; return v > INT32_MAX ? INT32_MAX : v < INT32_MIN ? INT32_MIN : (i32)v; }
static const i16 g_A[8] = { 20480, 20480, 20480, 20480, 13964, 15360, 8534, 9036 }, g_B[8] = { 0, 0, 2048, -2560, 94, -1792, -341, -1144 }, g_MIC[8] = { -32, -32, -16, -16, -8, -8, -4, -4 }, g_MAC[8] = { 31, 31, 15, 15, 7, 7, 3, 3 }, g_INVA[8] = { 13107, 13107, 13107, 13107, 19223, 17476, 31454, 29708 };
static const i16 g_DLB[4] = { 6554, 16384, 26214, 32767 }, g_QLB[4] = { 3277, 11469, 21299, 32767 }, g_H[11] = { -134, -374, 0, 2054, 5741, 8192, 5741, 2054, 0, -374, -134 }, g_NRFAC[8] = { 29128, 26215, 23832, 21846, 20165, 18725, 17476, 16384 }, g_FAC[8] = { 18431, 20479, 22527, 24575, 26623, 28671, 30719, 32767 };
static const u8 g_lar_bits[8] = { 6, 6, 5, 5, 4, 4, 3, 3 };
typedef struct { i16 lar[8], n[4], b[4], m[4], xmax[4], x[4][13]; } GsmPar;
static void gsm_rp(GsmDir *g, const i16 *lar, int part, i16 *rp) { // hệ số phản xạ của một đoạn, nội suy với khung trước
    for (int i = 0; i < 8; i++) {
        const int a = g->larp[i], b = lar[i], v = part == 0 ? clip(clip((a >> 2) + (b >> 2)) + (a >> 1)) : part == 1 ? clip((a >> 1) + (b >> 1)) : part == 2 ? clip(clip((a >> 2) + (b >> 2)) + (b >> 1)) : b;
        int t = g_abs(v);
        t = t < 11059 ? t << 1 : t < 20070 ? t + 11059 : clip((t >> 2) + 26112);
        rp[i] = (i16)(v < 0 ? -t : t);
    }
}
static void gsm_lar(const i16 *code, i16 *lar) { for (int i = 0; i < 8; i++) { const int t = clip((clip(code[i] + g_MIC[i]) << 10) - (g_B[i] << 1)), v = g_mr(g_INVA[i], t); lar[i] = clip(v + v); } }
static const u8 g_part[5] = { 0, 13, 27, 40, 160 };
static void gsm_expo(int xmaxc, int *exp, int *mant) { int e = xmaxc > 15 ? (xmaxc >> 3) - 1 : 0, m = xmaxc - (e << 3); if (!m) e = -4, m = 7; else { while (m <= 7) m = m << 1 | 1, e--; m -= 8; } *exp = e; *mant = m; }
static void gsm_rpe(const i16 *xmc, int xmaxc, int m, i16 *ep) { // giải lượng tử và đặt lại vào lưới
    int e, k; gsm_expo(xmaxc, &e, &k);
    const int t2 = 6 - e, t3 = t2 > 0 ? 1 << (t2 - 1) : 0;
    memset(ep, 0, 80);
    for (int i = 0; i < 13; i++) ep[m + 3 * i] = (i16)(clip(g_mr(g_FAC[k], ((xmc[i] << 1) - 7) << 12) + t3) >> t2);
}
static void gsm_encode(GsmDir *g, const i16 *in, GsmPar *o) {
    i16 s[160], lar[8], rp[8]; i32 acf[9] = { 0 };
    for (int k = 0; k < 160; k++) { // bỏ thành phần một chiều, nhấn tần số cao
        const int so = in[k] >> 3 << 2, s1 = so - g->z1; g->z1 = (i16)so;
        const int msp = g->l2 >> 15, lsp = g->l2 - (msp << 15);
        g->l2 = g_ladd(msp * 32735, (i64)s1 * 32768 + g_mr(lsp, 32735));
        const int sof = g_ladd(g->l2, 16384) >> 15, p = g_mr(g->mp, -28180);
        g->mp = (i16)sof; s[k] = clip(sof + p);
    }
    int smax = 0; for (int k = 0; k < 160; k++) if (g_abs(s[k]) > smax) smax = g_abs(s[k]);
    int sc = smax ? 4 - g_norm(smax << 16) : 0; if (sc < 0) sc = 0;
    if (sc) for (int k = 0; k < 160; k++) s[k] = g_mr(s[k], 16384 >> (sc - 1));
    for (int k = 0; k < 9; k++) { i32 v = 0; for (int i = k; i < 160; i++) v += s[i] * s[i - k]; acf[k] = (i32)((u32)v << 1); }
    if (sc) for (int k = 0; k < 160; k++) s[k] = (i16)(s[k] << sc);
    i16 r[8] = { 0 }; // đệ quy Schur
    if (acf[0]) {
        i16 P[9], K[9]; const int sh = g_norm(acf[0]);
        for (int i = 0; i < 9; i++) P[i] = (i16)((i32)((u32)acf[i] << sh) >> 16);
        for (int i = 1; i < 8; i++) K[i] = P[i];
        for (int n = 1; n <= 8; n++) {
            const int t = g_abs(P[1]);
            if (P[0] < t) break;
            int q = 0; if (t) { if (t == P[0]) q = 32767; else for (int i = 0, a = t; i < 15; i++) { q <<= 1; a <<= 1; if (a >= P[0]) a -= P[0], q++; } }
            r[n - 1] = (i16)(P[1] > 0 ? -q : q);
            if (n == 8) break;
            P[0] = clip(P[0] + g_mr(P[1], r[n - 1]));
            for (int m = 1; m <= 8 - n; m++) { const i16 a = P[m + 1], b = K[m]; P[m] = clip(a + g_mr(b, r[n - 1])); K[m] = clip(b + g_mr(a, r[n - 1])); }
        }
    }
    for (int i = 0; i < 8; i++) {
        int t = g_abs(r[i]); t = t < 22118 ? t >> 1 : t < 31130 ? t - 11059 : (t - 26112) << 2;
        if (r[i] < 0) t = -t;
        t = clip(clip(g_mult(g_A[i], t) + g_B[i]) + 256) >> 9;
        o->lar[i] = (i16)((t > g_MAC[i] ? g_MAC[i] : t < g_MIC[i] ? g_MIC[i] : t) - g_MIC[i]);
    }
    gsm_lar(o->lar, lar);
    for (int part = 0; part < 4; part++) { // lọc phân tích ngắn hạn
        gsm_rp(g, lar, part, rp);
        for (int k = g_part[part]; k < g_part[part + 1]; k++) { i16 di = s[k], sav = di; for (int i = 0; i < 8; i++) { const i16 t = clip(g->u[i] + g_mr(rp[i], di)); di = clip(di + g_mr(rp[i], g->u[i])); g->u[i] = sav; sav = t; } s[k] = di; }
    }
    memcpy(g->larp, lar, sizeof lar);
    for (int j = 0; j < 4; j++) {
        i16 *d = s + 40 * j, *dp = g->dp + 120 + 40 * j, wt[50] = { 0 }, dpp[40], x[40], ep[40]; int dmax = 0;
        for (int k = 0; k < 40; k++) if (g_abs(d[k]) > dmax) dmax = g_abs(d[k]);
        const int nm = dmax ? g_norm(dmax << 16) : 0, scal = nm > 6 ? 0 : 6 - nm;
        for (int k = 0; k < 40; k++) wt[k] = (i16)(d[k] >> scal);
        i32 best = 0, power = 0; int lag = 40, bc;
        for (int l = 40; l <= 120; l++) { i32 v = 0; for (int k = 0; k < 40; k++) v += wt[k] * dp[k - l]; if (v > best) best = v, lag = l; }
        best = (i32)((u32)best << 1) >> (6 - scal);
        for (int k = 0; k < 40; k++) { const int t = dp[k - lag] >> 3; power += t * t; }
        power = (i32)((u32)power << 1);
        if (best <= 0) bc = 0; else if (best >= power) bc = 3;
        else { const int t = g_norm(power), R = (i32)((u32)best << t) >> 16, S = (i32)((u32)power << t) >> 16; for (bc = 0; bc < 3 && R > g_mult(S, g_DLB[bc]); bc++) ; }
        o->n[j] = (i16)lag; o->b[j] = (i16)bc;
        for (int k = 0; k < 40; k++) dpp[k] = g_mr(g_QLB[bc], dp[k - lag]), wt[5 + k] = clip(d[k] - dpp[k]);
        memset(wt, 0, 10); memset(wt + 45, 0, 10);
        for (int k = 0; k < 40; k++) { i32 v = 4096; for (int i = 0; i < 11; i++) v += wt[k + i] * g_H[i]; x[k] = clip(v >> 13); }
        i32 em = 0; int m = 0; for (int q = 0; q < 4; q++) { i32 v = 0; for (int i = 0; i < 13; i++) { const int t = x[q + 3 * i] >> 2; v += t * t; } if (v > em) em = v, m = q; }
        int xm = 0, e = 0, mant; for (int i = 0; i < 13; i++) if (g_abs(x[m + 3 * i]) > xm) xm = g_abs(x[m + 3 * i]);
        for (int t = xm >> 9; t > 0 && e < 6; t >>= 1) e++;
        const int xc = clip((xm >> (e + 5)) + (e << 3)); gsm_expo(xc, &e, &mant);
        for (int i = 0; i < 13; i++) o->x[j][i] = (i16)((g_mult((i16)(x[m + 3 * i] << (6 - e)), g_NRFAC[mant]) >> 12) + 4);
        o->m[j] = (i16)m; o->xmax[j] = (i16)xc;
        gsm_rpe(o->x[j], xc, m, ep); for (int k = 0; k < 40; k++) dp[k] = clip(ep[k] + dpp[k]);
    }
    memmove(g->dp, g->dp + 160, 240);
}
static void gsm_decode(GsmDir *g, const GsmPar *p, i16 *out) {
    i16 lar[8], rp[8], ep[40], *w = g->dp + 120;
    for (int j = 0; j < 4; j++, w += 40) {
        const int lag = p->n[j] < 40 || p->n[j] > 120 ? g->nrp : p->n[j]; g->nrp = lag;
        gsm_rpe(p->x[j], p->xmax[j], p->m[j], ep);
        for (int k = 0; k < 40; k++) w[k] = clip(ep[k] + g_mr(g_QLB[p->b[j]], w[k - lag]));
    }
    w = g->dp + 120; gsm_lar(p->lar, lar);
    for (int part = 0; part < 4; part++) {
        gsm_rp(g, lar, part, rp);
        for (int k = g_part[part]; k < g_part[part + 1]; k++) {
            int s = w[k]; for (int i = 7; i >= 0; i--) s = clip(s - g_mr(rp[i], g->v[i])), g->v[i + 1] = clip(g->v[i] + g_mr(rp[i], s));
            g->v[0] = (i16)s; g->msr = clip(s + g_mr(g->msr, 28180)); out[k] = (i16)(clip(g->msr + g->msr) & ~7);
        }
    }
    memcpy(g->larp, lar, sizeof lar); memmove(g->dp, g->dp + 160, 240);
}
static void gsm_bits(u8 *p, u32 *at, int n, i16 *v, bool put) { if (!put) *v = 0; for (int i = 0; i < n; i++, ++*at) { if (put) p[*at >> 3] = (u8)(p[*at >> 3] | (*v >> i & 1) << (*at & 7)); else *v = (i16)(*v | (p[*at >> 3] >> (*at & 7) & 1) << i); } }
static void gsm_pack(u8 *p, u32 *at, GsmPar *g, bool put) {
    for (int i = 0; i < 8; i++) gsm_bits(p, at, g_lar_bits[i], &g->lar[i], put);
    for (int j = 0; j < 4; j++) { gsm_bits(p, at, 7, &g->n[j], put); gsm_bits(p, at, 2, &g->b[j], put); gsm_bits(p, at, 2, &g->m[j], put); gsm_bits(p, at, 6, &g->xmax[j], put); for (int i = 0; i < 13; i++) gsm_bits(p, at, 3, &g->x[j][i], put); }
}

// ======== danh mục bộ đổi ========
typedef struct { const char *name, *full; u16 mid, pid; u32 support; u16 tags[3]; u8 ntags; } Drv;
static const Drv drvs[] = { // thứ tự như Windows 11. support: 1 mã hoá/giải mã, 2 đổi khuôn cùng tag
    { "IMA ADPCM", "Microsoft IMA ADPCM CODEC", 1, 34, 1, { PCM, IMA }, 2 }, { "MS-ADPCM", "Microsoft ADPCM CODEC", 1, 33, 1, { PCM, MSADPCM }, 2 }, { "Microsoft CCITT G.711", "Microsoft CCITT G.711 A-Law and u-Law CODEC", 1, 37, 1, { PCM, ALAW, ULAW }, 3 },
    { "GSM 6.10", "Microsoft GSM 6.10 Audio CODEC", 1, 36, 1, { PCM, GSM }, 2 }, { "MPEG Layer-3 Codec ", "Fraunhofer IIS MPEG Layer-3 Codec (decode only)", 1, 9, 1, { PCM, MP3 }, 2 }, { "MS-PCM", "Microsoft PCM Converter", 1, 35, 2, { PCM }, 1 } };
enum { D_IMA, D_MS, D_G711, D_GSM, D_MP3, D_PCM, NDRV };
static const struct { u16 tag; const char *name; u8 formats, bytes; } tags[] = { { PCM, "PCM", 32, 16 }, { IMA, "IMA ADPCM", 8, 20 }, { MSADPCM, "Microsoft ADPCM", 8, 50 }, { ALAW, "CCITT A-Law", 8, 18 }, { ULAW, "CCITT u-Law", 8, 18 }, { GSM, "GSM 6.10", 4, 20 }, { MP3, "MPEG Layer-3", 24, 30 } };
enum { NTAG = COUNT(tags) };
static int tag_at(u32 tag) { for (int i = 0; i < (int)NTAG; i++) if (tags[i].tag == tag) return i; return -1; }
static int drv_of(u64 h) { return h >= ID0 && h < ID0 + NDRV ? (int)(h - ID0) : h >= HAD0 && h < HAD0 + NDRV ? (int)(h - HAD0) : -1; } // nhận cả số nhận dạng lẫn handle
static bool drv_has(int d, u32 tag) { for (int i = 0; i < drvs[d].ntags; i++) if (drvs[d].tags[i] == tag) return true; return false; }
static u32 block_frames(const Wfx *w) { return w->tag == IMA ? (u32)(w->align - 4 * w->ch) / (4u * w->ch) * 8 + 1 : w->tag == MSADPCM ? (u32)(w->align - 7 * w->ch) * 2 / w->ch + 2 : w->tag == GSM ? 320 : 1; }
static void adpcm_format(int tag, int ch, u32 rate, u8 *o) { // dạng chuẩn mà acmFormatSuggest đề nghị, 50 hoặc 20 byte
    Wfx w = { (u16)tag, (u16)ch, rate, 0, (u16)((tag == GSM ? 65 : 256 * ch * (rate > 11025 ? (int)(rate / 11025) : 1))), (u16)(tag == GSM ? 0 : 4), (u16)(tag == MSADPCM ? 32 : 2) };
    const u32 n = block_frames(&w); w.bps = (u32)((u64)rate * w.align / n);
    memcpy(o, &w, 18); put16(o + 18, (int)n);
    if (tag == MSADPCM) put16(o + 20, 7), memcpy(o + 22, ms_std, sizeof ms_std);
}
static bool make_format(int tag, int ch, u32 rate, int bits, u8 *o) {
    if (tag == IMA || tag == MSADPCM || (tag == GSM && ch == 1)) { adpcm_format(tag, ch, rate, o); return true; }
    if (tag != PCM && tag != ALAW && tag != ULAW) return false;
    const u16 al = (u16)(ch * bits / 8); memcpy(o, &(Wfx){ (u16)tag, (u16)ch, rate, rate * al, al, (u16)bits, 0 }, tag == PCM ? 16 : 18);
    return true;
}
static u32 std_format(int tag, u32 i, u8 *o) { // khuôn chuẩn thứ i của một tag; trả cỡ, 0 nếu hết
    static const u32 rates[4] = { 8000, 11025, 22050, 44100 }, more[8] = { 8000, 11025, 12000, 16000, 22050, 24000, 32000, 44100 }, mp3r[6] = { 8000, 11025, 16000, 22050, 24000, 44100 };
    const int t = tag_at(tag); if (t < 0 || i >= tags[t].formats) return 0;
    if (tag == PCM) make_format(tag, 1 + (int)(i & 1), more[i / 4], i & 2 ? 16 : 8, o);
    else if (tag == GSM) make_format(tag, 1, rates[i], 0, o);
    else if (tag == MP3) {
        static const u16 kb[2][2] = { { 16, 32 }, { 56, 128 } }; const int ch = 1 + (int)(i & 1), lsf = mp3r[i / 4] < 32000; const u32 k = kb[!lsf][i / 2 & 1] * 1000u;
        memcpy(o, &(Wfx){ MP3, (u16)ch, mp3r[i / 4], k / 8, 1, 0, 12 }, 18); put16(o + 18, 1); wipe(o + 20, 10); put16(o + 20, 2); put16(o + 24, (int)((lsf ? 72 : 144) * k / mp3r[i / 4])); put16(o + 26, 1); put16(o + 28, 1393);
    } else make_format(tag, 1 + (int)(i & 1), rates[i / 2], 8, o);
    return tags[t].bytes;
}
static bool pcm_ok(const Wfx *w) { return w->tag == PCM && (w->ch == 1 || w->ch == 2) && w->rate && w->rate <= 384000 && (w->bits == 8 || w->bits == 16) && w->align == w->ch * w->bits / 8; }
static bool coded_ok(const Wfx *w) {
    if (!w->rate || !w->ch || w->ch > 2) return false;
    switch (w->tag) {
    case ALAW: case ULAW: return w->bits == 8 && w->align == w->ch;
    case IMA: return w->bits == 4 && w->extra >= 2 && w->align >= 8 * w->ch && w->align % (4 * w->ch) == 0 && get16((const u8 *)w + 18) == block_frames(w);
    case MSADPCM: return w->bits == 4 && w->extra >= 4 && w->align >= 8 * w->ch && get16((const u8 *)w + 18) <= block_frames(w) && get16((const u8 *)w + 18) > 2;
    case GSM: return w->ch == 1 && w->align == 65 && w->extra >= 2 && get16((const u8 *)w + 18) == 320;
    case MP3: return w->extra >= 12;
    }
    return false;
}
static int pick(const Wfx *i, const Wfx *o) { // bộ đổi làm được i -> o, -1 nếu không có. Bộ mã hoá không tự đổi tần số hay số kênh
    if (pcm_ok(i) && pcm_ok(o)) return D_PCM;
    const bool enc = pcm_ok(i); const Wfx *k = enc ? o : i, *p = enc ? i : o;
    if (!pcm_ok(p) || !coded_ok(k) || p->ch != k->ch || p->rate != k->rate) return -1;
    if (k->tag == MP3) return enc || p->bits != 16 ? -1 : D_MP3;
    return k->tag == IMA ? D_IMA : k->tag == MSADPCM ? D_MS : k->tag == GSM ? D_GSM : D_G711;
}

// ======== luồng đổi ========
typedef struct { u32 magic; int drv; bool enc; Wfx in, out; u32 per, ncoef, cb; i16 coef[256][2]; int prepared; u64 call, inst; int ix[2]; GsmDir g; Mp3 *mp3; u8 *bits; u32 nbits; float *pcm; u32 at, have; } Acm; // enc: vào là PCM
typedef struct { u32 cb, status; u64 user, src; u32 srcn, srcused; u64 srcuser, dst; u32 dstn, dstused; u64 dstuser; } Hdr; // ACMSTREAMHEADER
enum { H_DONE = 0x10000, H_PREPARED = 0x20000, F_BLOCKALIGN = 4, F_START = 16, MP3_ROOM = 8192 };
static Acm *acm_of(u64 h) { return h > 0xffff && *(u32 *)h == MG ? (Acm *)h : NULL; }
static void acm_reset(Acm *a) { a->ix[0] = a->ix[1] = 0; memset(&a->g, 0, sizeof a->g); a->g.nrp = 40; a->nbits = a->at = a->have = 0; if (a->mp3) mp3_reset(a->mp3); }
static void acm_free(Acm *a) { a->magic = 0; mp3_free(a->mp3); free(a->bits); free(a->pcm); free(a); }
static void notify(const Acm *a, u64 handle, u32 msg, u64 lp) { // CALLBACK_FUNCTION, CALLBACK_EVENT, CALLBACK_WINDOW, CALLBACK_THREAD
    const u32 kind = a->cb & 0x70000; if (!a->call || !kind) return;
    if (kind == 0x30000) guest_call(&self->cpu, a->call, 5, (const u64[]){ handle, msg, a->inst, lp, 0 });
    else if (kind == 0x50000) { const u64 f = api_address("kernel32", "SetEvent"); if (msg == 0x3d6 && f) guest_call(&self->cpu, f, 1, &a->call); }
    else { const u64 f = api_address("user32", kind == 0x10000 ? "PostMessageA" : "PostThreadMessageA"); if (f) guest_call(&self->cpu, f, 4, (const u64[]){ a->call, msg, handle, lp }); }
}
static int src_sample(const Wfx *w, const u8 *p, u32 i) { return w->bits == 8 ? (p[i] - 128) << 8 : (i16)get16(p + 2 * i); }
static void convert_pcm(const Acm *a, Hdr *h) { // lấy mẫu gần nhất theo kiểu Bresenham như bộ đổi của Windows, không nội suy
    const u8 *s = (const u8 *)h->src; u8 *d = (u8 *)h->dst; const u32 nin = h->srcn / a->in.align, nout = h->dstn / a->out.align, ci = a->in.ch, co = a->out.ch, sr = a->in.rate, dr = a->out.rate; u32 i = 0, k = 0;
    i64 err = (i64)(sr >= dr ? sr : dr) / 2;
    const bool eight = a->in.bits == 8 && a->out.bits == 8;
    while (i < nin && k < nout) {
        if (sr > dr) { err -= dr; if (err >= 0) { i++; continue; } }
        int v[2]; for (u32 q = 0; q < ci; q++) v[q] = src_sample(&a->in, s + i * a->in.align, q);
        if (ci == 1) v[1] = v[0]; else if (co == 1) v[0] = eight ? clip(v[0] + v[1]) & ~255 : clip(v[0] + v[1]); // Windows cộng hai kênh, không lấy trung bình
        for (u32 q = 0; q < co; q++) if (a->out.bits == 8) d[k * co + q] = (u8)((v[q] >> 8) + 128); else put16(d + 2 * (k * co + q), v[q]);
        k++;
        if (sr > dr) i++, err += sr; else { err -= sr; if (err < 0) i++, err += dr; }
    }
    if (sr > dr && k == nout && i < nin) while (i < nin && err - dr >= 0) err -= dr, i++;
    h->srcused = i * a->in.align; h->dstused = k * a->out.align;
}
static bool convert_blocks(Acm *a, Hdr *h, bool whole) {
    const Wfx *k = a->enc ? &a->out : &a->in, *p = a->enc ? &a->in : &a->out; const u8 *s = (const u8 *)h->src; u8 *d = (u8 *)h->dst; const u32 ch = k->ch, per = a->per, pb = p->align; u32 used = 0, made = 0;
    i16 *t = malloc((size_t)(per + block_frames(k) + 16) * ch * 2); if (!t) return false;
    #define LOAD(n) for (u32 i_ = 0; i_ < (n) * ch; i_++) t[i_] = (i16)src_sample(p, s + used, i_)
    for (;;) {
        u32 left = h->srcn - used, room = h->dstn - made, n = per, bytes = k->align;
        if (a->enc) {
            if (left / pb < n) { // khối cuối ngắn: chỉ làm khi không đòi khối trọn
                if (whole) break;
                n = left / pb; if (k->tag == IMA) n = n ? (n - 1) / 8 * 8 + 1 : 0; else if (k->tag == GSM) n = 0;
                if (n < 2) break;
                if (k->tag == MSADPCM && ch == 1) n &= ~1u;
                bytes = k->tag == IMA ? 4 * ch + (n - 1) / 2 * ch : 7 * ch + (n - 2) * ch / 2;
            }
            if (room < bytes) break;
            LOAD(n);
            memset(d + made, 0, bytes);
            if (k->tag == IMA) ima_enc(t, n, (int)ch, a->ix, d + made); else if (k->tag == MSADPCM) ms_enc(t, n, (int)ch, d + made);
            else { GsmPar g; u32 at = 0; for (int f = 0; f < 2; f++) gsm_encode(&a->g, t + 160 * f, &g), gsm_pack(d + made, &at, &g, true); }
            used += n * pb; made += bytes;
        } else {
            if (left < bytes) { if (whole || k->tag == GSM || left < 8 * ch) break; bytes = left; }
            if (k->tag == GSM) { if (room < per * pb) break; GsmPar g; u32 at = 0; for (int f = 0; f < 2; f++) gsm_pack((u8 *)s + used, &at, &g, false), gsm_decode(&a->g, &g, t + 160 * f); }
            else { const u32 most = k->tag == IMA ? 1 + (bytes - 4 * ch) / (4 * ch) * 8 : 2 + (bytes - 7 * ch) * 2 / ch; if (room < MIN(most, per) * pb) break; n = k->tag == IMA ? ima_dec(s + used, bytes, (int)ch, t) : ms_dec(s + used, bytes, (int)ch, (const i16 (*)[2])a->coef, (int)a->ncoef, t); n = MIN(n, per); }
            for (u32 i = 0; i < n * ch; i++) if (p->bits == 8) d[made + i] = (u8)((t[i] >> 8) + 128); else put16(d + made + 2 * i, t[i]);
            used += bytes; made += n * pb;
        }
    }
    free(t); h->srcused = used; h->dstused = made;
    return true;
}
static void convert_g711(const Acm *a, Hdr *h) {
    const Wfx *k = a->enc ? &a->out : &a->in; const u8 *s = (const u8 *)h->src; u8 *d = (u8 *)h->dst; const u32 n = MIN(h->srcn / a->in.align, h->dstn / a->out.align), m = n * k->ch;
    for (u32 i = 0; i < m; i++) if (a->enc) d[i] = to_g711(k->tag, (i16)src_sample(&a->in, s, i)); else { const i16 v = g711(k->tag, s[i]); if (a->out.bits == 8) d[i] = (u8)((v >> 8) + 128); else put16(d + 2 * i, v); }
    h->srcused = n * a->in.align; h->dstused = n * a->out.align;
}
static void convert_mp3(Acm *a, Hdr *h) { // chương trình đưa byte theo mẩu tuỳ ý: giữ phần khung chưa đủ và phần tiếng chưa có chỗ
    const u8 *s = (const u8 *)h->src; u8 *d = (u8 *)h->dst; const u32 oc = a->out.ch; u32 used = 0, made = 0;
    for (;;) {
        for (; a->at < a->have && made + a->out.align <= h->dstn; a->at++, made += a->out.align) for (u32 q = 0; q < oc; q++) { const float v = a->pcm[a->at * oc + q] * 32768; put16(d + made + 2 * q, clip((int)lrintf(v < -40000 ? -40000 : v > 40000 ? 40000 : v))); }
        if (a->at < a->have) break;
        const u32 take = MIN(h->srcn - used, MP3_ROOM - a->nbits); memcpy(a->bits + a->nbits, s + used, take); a->nbits += take; used += take;
        u32 skip = 0; Mp3Head f; bool ok = false;
        while (a->nbits - skip >= 4 && !(ok = mp3_head(a->bits + skip, a->nbits - skip, &f) && f.layer == 3 && f.bytes > 0)) skip++;
        if (ok && a->nbits - skip >= (u32)f.bytes) {
            float two[1152 * 2]; const int n = mp3_decode(a->mp3, a->bits + skip, (size_t)f.bytes, two); skip += (u32)f.bytes; a->at = 0; a->have = n > 0 ? (u32)n : 0;
            for (u32 i = 0; i < a->have; i++) if (oc == (u32)f.ch) memcpy(a->pcm + i * oc, two + i * oc, 4 * oc); else if (oc == 2) a->pcm[2 * i] = a->pcm[2 * i + 1] = two[i]; else a->pcm[i] = (two[2 * i] + two[2 * i + 1]) / 2;
        } else ok = false;
        memmove(a->bits, a->bits + skip, a->nbits - skip); a->nbits -= skip;
        if (!ok && used == h->srcn) break;
        if (!ok && a->nbits == MP3_ROOM) a->nbits = 0;
    }
    h->srcused = used; h->dstused = made;
}
ACM(acmStreamOpen) { // (*luồng, trình, vào, ra, lọc, gọi lại, đối tượng, cờ)
    const Wfx *i = P(Wfx, 2), *o = P(Wfx, 3); const u32 f = U32(7);
    if (!i || !o || (!arg(c, 0) && !(f & 1))) return INVALPARAM;
    if (f & ~0x70007u) return INVALFLAG;
    if (arg(c, 1) && drv_of(arg(c, 1)) < 0) return BADHANDLE;
    const int d = pick(i, o);
    if (arg(c, 4) || d < 0 || (arg(c, 1) && drv_of(arg(c, 1)) != d)) return NOTPOSSIBLE;
    if (f & 1) return 0; // ACM_STREAMOPENF_QUERY
    Acm *a = calloc(1, sizeof *a); if (!a) return NOMEM;
    a->magic = MG; a->drv = d; a->enc = d != D_PCM && i->tag == PCM; memcpy(&a->in, i, i->tag == PCM ? 16 : 18); memcpy(&a->out, o, o->tag == PCM ? 16 : 18); a->cb = f & 0x70002; a->call = arg(c, 5); a->inst = arg(c, 6);
    const Wfx *k = a->enc ? o : i; a->per = block_frames(k);
    memcpy(a->coef, ms_std, sizeof ms_std); a->ncoef = 7;
    if (k->tag == MSADPCM) { const u8 *e = (const u8 *)k + 18; const u32 n = get16(e + 2); a->per = get16(e); if (!a->enc && n && n <= 256 && k->extra >= 4 + 4 * n) a->ncoef = n, memcpy(a->coef, e + 4, 4 * n); }
    if (d == D_MP3 && (!(a->mp3 = mp3_new()) || !(a->bits = malloc(MP3_ROOM + 8)) || !(a->pcm = malloc(1152 * 2 * 4)))) { acm_free(a); return NOMEM; }
    acm_reset(a); *P(u64, 0) = (u64)a;
    if (a->cb & 2) notify(a, (u64)a, 0x3d4, 0); // ACM_STREAMOPENF_ASYNC: MM_ACM_OPEN
    return 0;
}
ACM(acmStreamClose) { Acm *a = acm_of(arg(c, 0)); if (!a) return BADHANDLE; if (a->prepared) return INVALPARAM; if (a->cb & 2) notify(a, (u64)a, 0x3d5, 0); acm_free(a); return 0; }
ACM(acmStreamReset) { Acm *a = acm_of(arg(c, 0)); if (!a) return BADHANDLE; if (U32(1)) return INVALFLAG; acm_reset(a); return 0; }
ACM(acmStreamMessage) { return acm_of(arg(c, 0)) ? NOTSUPPORTED : BADHANDLE; }
ACM(acmStreamSize) { // cờ 0: biết cỡ nguồn hỏi cỡ đích, 1: ngược lại
    const Acm *a = acm_of(arg(c, 0)); u32 *o = P(u32, 2); const u32 n = U32(1), f = U32(3); u64 r;
    if (!a) return BADHANDLE;
    if (!o || !n) return INVALPARAM;
    if (f & ~1u) return INVALFLAG;
    *o = 0;
    if (a->drv == D_PCM) { const Wfx *x = f ? &a->out : &a->in, *y = f ? &a->in : &a->out; r = ((u64)(n / x->align) * y->rate + x->rate - 1) / x->rate * y->align; }
    else if (a->drv == D_G711) r = (u64)(f ? n / a->out.align : n / a->in.align) * (f ? a->in.align : a->out.align);
    else if (a->drv == D_MP3) { // khung 1152 mẫu, 576 với MPEG-2; cỡ khung suy từ tốc độ bit
        const u32 spf = a->in.rate < 32000 ? 576 : 1152, fb = a->in.bps ? (u32)((u64)a->in.bps * spf / a->in.rate) : 144, out = spf * a->out.align;
        r = f ? (u64)(n / out) * (fb ? fb : 1) : ((u64)n / (fb ? fb : 1) + 2) * out;
    } else { const u64 ib = a->enc ? (u64)a->per * a->in.align : a->in.align, ob = a->enc ? a->out.align : (u64)a->per * a->out.align; r = f ? n / ob * ib : (n + ib - 1) / ib * ob; }
    if (!r || r > 0xffffffffu) return NOTPOSSIBLE;
    *o = (u32)r;
    return 0;
}
ACM(acmStreamPrepareHeader) { Acm *a = acm_of(arg(c, 0)); Hdr *h = P(Hdr, 1); if (!a) return BADHANDLE; if (!h || h->cb < sizeof *h) return INVALPARAM; if (U32(2)) return INVALFLAG; if (h->status & H_PREPARED) return 0; if (!h->src || !h->dst) return INVALPARAM; h->status = H_PREPARED; a->prepared++; return 0; }
ACM(acmStreamUnprepareHeader) { Acm *a = acm_of(arg(c, 0)); Hdr *h = P(Hdr, 1); if (!a) return BADHANDLE; if (!h || h->cb < sizeof *h) return INVALPARAM; if (!(h->status & H_PREPARED)) return UNPREPARED; h->status &= ~H_PREPARED; if (a->prepared) a->prepared--; return 0; }
ACM(acmStreamConvert) { // (luồng, đầu, cờ): 4 chỉ khối trọn, 0x10 bắt đầu, 0x20 kết thúc
    Acm *a = acm_of(arg(c, 0)); Hdr *h = P(Hdr, 1); const u32 f = U32(2);
    if (!a) return BADHANDLE;
    if (!h || h->cb < sizeof *h) return INVALPARAM;
    if (f & ~0x34u) return INVALFLAG;
    if (!(h->status & H_PREPARED)) return UNPREPARED;
    if (f & F_START) acm_reset(a);
    h->srcused = h->dstused = 0;
    if (a->drv == D_PCM) convert_pcm(a, h); else if (a->drv == D_G711) convert_g711(a, h); else if (a->drv == D_MP3) convert_mp3(a, h); else if (!convert_blocks(a, h, f & F_BLOCKALIGN)) return NOMEM;
    h->status |= H_DONE;
    if (a->cb & 2) notify(a, (u64)a, 0x3d6, arg(c, 1)); // MM_ACM_DONE
    return 0;
}

// ======== hỏi về bộ đổi và khuôn ========
static void put_text(u8 *o, bool wide, const char *s, u32 cap) { if (wide) a2w(s, -1, (u16 *)o, cap); else snprintf((char *)o, cap, "%s", s); }
static u32 rd(const u8 *p, int at) { u32 v; memcpy(&v, p + at, 4); return v; }
static void wr(u8 *p, int at, u32 v) { memcpy(p + at, &v, 4); }
ACM(acmGetVersion) { return 0x05000000; }
ACM(acmMetrics) {
    u32 *o = P(u32, 2); const u32 what = U32(1); if (!o) return INVALPARAM; *o = 0;
    switch (what) {
    case 1: *o = NDRV; return 0; case 2: *o = NDRV - 1; return 0; case 3: *o = 1; return 0;      // ACM_METRIC_COUNT_DRIVERS, CODECS, CONVERTERS
    case 4: case 5: case 6: case 20: case 21: case 22: case 23: case 24: case 30: case 31: return 0; // không có bộ lọc, phần cứng hay bộ đổi riêng của chương trình
    case 50: *o = 50; return 0; case 51: *o = 0; return 0;                                      // MAX_SIZE_FORMAT, MAX_SIZE_FILTER
    case 100: { const int d = drv_of(arg(c, 0)); if (d < 0) return BADHANDLE; *o = drvs[d].support; return 0; } // DRIVER_SUPPORT
    case 101: { const int d = drv_of(arg(c, 0)); if (d < 0) return BADHANDLE; *o = (u32)d + 1; return 0; } // DRIVER_PRIORITY
    }
    return NOTSUPPORTED;
}
ACM(acmDriverEnum) { if (!arg(c, 0)) return INVALPARAM; if (U32(2) & ~0xC0000000u) return INVALFLAG; for (int d = 0; d < NDRV; d++) if (!(u32)guest_call(c, arg(c, 0), 3, (const u64[]){ ID0 + (u64)d, arg(c, 1), drvs[d].support })) break; return 0; }
ACM(acmDriverID) { u64 *o = P(u64, 1); const int d = drv_of(arg(c, 0)); const Acm *a = d < 0 ? acm_of(arg(c, 0)) : NULL; if (!o) return INVALPARAM; if (d < 0 && !a) return BADHANDLE; *o = ID0 + (u64)(a ? a->drv : d); return 0; }
ACM(acmDriverOpen) { u64 *o = P(u64, 0); if (!o) return INVALPARAM; *o = 0; if (U32(2)) return INVALFLAG; const u64 id = arg(c, 1); if (id < ID0 || id >= ID0 + NDRV) return BADHANDLE; *o = HAD0 + (id - ID0); return 0; }
ACM(acmDriverClose) { const u64 h = arg(c, 0); return h >= HAD0 && h < HAD0 + NDRV ? 0 : BADHANDLE; }
ACM(acmDriverMessage) { return NOTSUPPORTED; } ACM(acmDriverPriority) { return drv_of(arg(c, 0)) < 0 ? BADHANDLE : 0; } ACM(acmDriverAddA) { return NOTSUPPORTED; } ACM(acmDriverAddW) { return NOTSUPPORTED; } ACM(acmDriverRemove) { return BADHANDLE; }
static u64 driver_details(Cpu *c, bool wide) {
    const int d = drv_of(arg(c, 0)); u8 *o = P(u8, 1); if (d < 0) return BADHANDLE; if (!o || rd(o, 0) < 44) return INVALPARAM;
    const u32 cap = rd(o, 0), size = wide ? 1804 : 924, z = wide ? 2 : 1; u8 t[1804] = { 0 };
    wr(t, 0, cap); wr(t, 4, 0x63647561); put16(t + 12, drvs[d].mid); put16(t + 14, drvs[d].pid); wr(t, 16, 0x03320000); wr(t, 20, 0x04000000); wr(t, 24, drvs[d].support); wr(t, 28, drvs[d].ntags); // fccType 'audc'
    u8 *q = t + 44; put_text(q, wide, drvs[d].name, 32); q += 32 * z; put_text(q, wide, drvs[d].full, 128); q += 128 * z; put_text(q, wide, "Copyright (C) Microsoft Corporation", 80); q += (80 + 128) * z; (void)q;
    memcpy(o + 4, t + 4, MIN(cap, size) - 4);
    return 0;
}
ACM(acmDriverDetailsA) { return driver_details(c, false); } ACM(acmDriverDetailsW) { return driver_details(c, true); }
static void tag_fill(u8 *o, bool wide, u32 index, int t, u32 support) { wr(o, 4, index); wr(o, 8, tags[t].tag); wr(o, 12, tags[t].bytes); wr(o, 16, support); wr(o, 20, tags[t].formats); put_text(o + 24, wide, tags[t].tag == PCM ? "PCM" : tags[t].name, 48); } // ACMFORMATTAGDETAILS
static int tag_owner(u32 tag) { if (tag == PCM) return D_PCM; for (int d = 0; d < NDRV; d++) if (drv_has(d, tag)) return d; return -1; }
static u64 tag_details(Cpu *c, bool wide) {
    u8 *o = P(u8, 1); const u32 how = U32(2) & 15; int d = arg(c, 0) ? drv_of(arg(c, 0)) : -1, t; u32 index = 0;
    if (!o || rd(o, 0) < 24 || rd(o, 16)) return INVALPARAM; // fdwSupport phải là 0
    if (U32(2) & ~15u || how > 2) return INVALFLAG;
    if (arg(c, 0) && d < 0) return BADHANDLE;
    if (how == 0) { if (d < 0) return BADHANDLE; index = rd(o, 4); if (index >= drvs[d].ntags) return INVALPARAM; t = tag_at(drvs[d].tags[index]); } // theo số thứ tự: cần một trình
    else if (how == 1) t = tag_at(rd(o, 8));
    else { t = -1; const u32 want = rd(o, 8); for (int i = 0; i < (int)NTAG; i++) if ((!want || tags[i].tag == want) && (d < 0 || drv_has(d, tags[i].tag)) && (t < 0 || tags[i].bytes > tags[t].bytes)) t = i; } // khuôn dài nhất
    if (t < 0 || (d >= 0 && !drv_has(d, tags[t].tag))) return NOTPOSSIBLE;
    if (d < 0) d = tag_owner(tags[t].tag);
    if (how) for (int i = 0; i < drvs[d].ntags; i++) if (drvs[d].tags[i] == tags[t].tag) index = (u32)i;
    tag_fill(o, wide, index, t, drvs[d].support);
    return 0;
}
ACM(acmFormatTagDetailsA) { return tag_details(c, false); } ACM(acmFormatTagDetailsW) { return tag_details(c, true); }
static u64 tag_enum(Cpu *c, bool wide) {
    u8 *o = P(u8, 1); const int only = arg(c, 0) ? drv_of(arg(c, 0)) : -1;
    if (!o || !arg(c, 2) || rd(o, 0) < 24) return INVALPARAM;
    if (U32(4)) return INVALFLAG;
    if (arg(c, 0) && only < 0) return BADHANDLE;
    for (int d = 0; d < NDRV; d++) for (int i = 0; i < drvs[d].ntags; i++) { // không chọn trình thì mỗi tag một lần
        if (only >= 0 ? d != only : tag_owner(drvs[d].tags[i]) != d) continue;
        tag_fill(o, wide, (u32)i, tag_at(drvs[d].tags[i]), drvs[d].support);
        if (!(u32)guest_call(c, arg(c, 2), 4, (const u64[]){ ID0 + (u64)d, (u64)o, arg(c, 3), drvs[d].support })) return 0;
    }
    return 0;
}
ACM(acmFormatTagEnumA) { return tag_enum(c, false); } ACM(acmFormatTagEnumW) { return tag_enum(c, true); }
static void format_name(const u8 *f, char *o, size_t cap) {
    const Wfx *w = (const Wfx *)f; const char *side = w->ch == 1 ? "Mono" : "Stereo";
    if (w->tag == MP3) snprintf(o, cap, "%u kBit/s, %u Hz, %s", w->bps / 125, w->rate, side);
    else if (w->tag == GSM) snprintf(o, cap, "%u.%03u kHz, %s", w->rate / 1000, w->rate % 1000, side);
    else snprintf(o, cap, "%u.%03u kHz, %u Bit, %s", w->rate / 1000, w->rate % 1000, w->bits, side);
}
// ACMFORMATDETAILS, xếp sát: cỡ 0, số thứ tự 4, tag 8, hỗ trợ 12, con trỏ khuôn 16, cỡ khuôn 24, tên 28
static u8 *fmt_ptr(const u8 *o) { u64 p; memcpy(&p, o + 16, 8); return (u8 *)p; }
static u64 format_details(Cpu *c, bool wide) {
    u8 *o = P(u8, 1), *f = o ? fmt_ptr(o) : NULL, tmp[64] = { 0 }; const int d = arg(c, 0) ? drv_of(arg(c, 0)) : -1; char name[64];
    if (!o || !f || rd(o, 0) < 28 || rd(o, 12)) return INVALPARAM;
    if (U32(2) > 1) return INVALFLAG;
    if (arg(c, 0) && d < 0) return BADHANDLE;
    if (U32(2) == 0) { // theo số thứ tự
        const u32 tag = rd(o, 8), n = std_format((int)tag, rd(o, 4), tmp);
        if (d < 0) return BADHANDLE;
        if (!drv_has(d, tag)) return NOTPOSSIBLE;
        if (!n || rd(o, 24) < n) return INVALPARAM;
        memcpy(f, tmp, n);
    } else { const Wfx *w = (const Wfx *)f; if (w->tag != rd(o, 8)) return INVALPARAM; if ((!pcm_ok(w) && !coded_ok(w)) || (d >= 0 && !drv_has(d, w->tag))) return NOTPOSSIBLE; }
    const int own = d < 0 ? tag_owner(rd(o, 8)) : d;
    wr(o, 12, drvs[own].support); format_name(f, name, sizeof name); put_text(o + 28, wide, name, 128);
    return 0;
}
ACM(acmFormatDetailsA) { return format_details(c, false); } ACM(acmFormatDetailsW) { return format_details(c, true); }
static u64 format_enum(Cpu *c, bool wide) { // cờ: 0x10000 tag, 0x20000 kênh, 0x40000 tần số, 0x80000 bit, 0x100000 đổi được từ khuôn đưa vào, 0x200000 khuôn được đề nghị
    u8 *o = P(u8, 1), *f = o ? fmt_ptr(o) : NULL, want[64] = { 0 }, tmp[64]; const u32 fl = U32(4); const int only = arg(c, 0) ? drv_of(arg(c, 0)) : -1; char name[64];
    if (!o || !f || !arg(c, 2) || rd(o, 0) < 28 || rd(o, 24) < 18) return INVALPARAM;
    if (fl & ~0x1FF0000u) return INVALFLAG;
    if (arg(c, 0) && only < 0) return BADHANDLE;
    const u32 cap = rd(o, 24); const Wfx *w = (const Wfx *)want; memcpy(want, f, 16);
    if (w->tag != PCM && fl & 0x300000) { memcpy(want, f, 18); if (w->extra <= sizeof want - 18 && 18u + w->extra <= cap) memcpy(want, f, 18u + w->extra); }
    if (fl & 0x400000) return 0; // chỉ bộ đổi bằng phần cứng: không có
    for (int d = 0; d < NDRV; d++) for (int i = 0; i < drvs[d].ntags; i++) {
        const u32 tag = drvs[d].tags[i]; u32 n;
        if (only >= 0 ? d != only : (!(fl & 0x300000) && tag_owner(tag) != d)) continue;
        if (fl & 0x10000 && tag != (u32)w->tag) continue;
        for (u32 k = 0; memset(tmp, 0, sizeof tmp), (n = std_format((int)tag, k, tmp)); k++) {
            const Wfx *x = (const Wfx *)tmp;
            if (n > cap || (fl & 0x20000 && x->ch != w->ch) || (fl & 0x40000 && x->rate != w->rate) || (fl & 0x80000 && x->bits != w->bits)) continue;
            if (fl & 0x300000 && pick(w, x) != d) continue;
            memset(f, 0, cap); memcpy(f, tmp, n); wr(o, 4, k); wr(o, 8, tag); wr(o, 12, drvs[d].support); format_name(tmp, name, sizeof name); put_text(o + 28, wide, name, 128);
            if (!(u32)guest_call(c, arg(c, 2), 4, (const u64[]){ ID0 + (u64)d, (u64)o, arg(c, 3), drvs[d].support })) return 0;
        }
    }
    return 0;
}
ACM(acmFormatEnumA) { return format_enum(c, false); } ACM(acmFormatEnumW) { return format_enum(c, true); }
ACM(acmFormatSuggest) { // (trình, vào, ra, cỡ ra, cờ)
    const Wfx *i = P(Wfx, 1); u8 *o = P(u8, 2), t[64] = { 0 }; const Wfx *w = (const Wfx *)o; const u32 f = U32(4), cap = U32(3);
    if (!i || !o || cap < 16) return INVALPARAM;
    if (f & ~0xF0000u) return INVALFLAG;
    if (arg(c, 0) && drv_of(arg(c, 0)) < 0) return BADHANDLE;
    const bool from = i->tag == PCM; if (from ? !pcm_ok(i) : !coded_ok(i)) return NOTPOSSIBLE;
    const int tag = f & 0x10000 ? w->tag : PCM, ch = f & 0x20000 ? w->ch : i->ch, bits = f & 0x80000 && w->bits ? w->bits : tag == PCM ? 16 : 8; const u32 rate = f & 0x40000 ? w->rate : i->rate;
    if ((ch != 1 && ch != 2) || !rate || !make_format(tag, ch, rate, bits, t)) return NOTPOSSIBLE;
    const Wfx *x = (const Wfx *)t; const int d = pick(i, x); const u32 n = tags[tag_at((u32)tag)].bytes;
    if (d < 0 || (arg(c, 0) && drv_of(arg(c, 0)) != d) || (f & 0x80000 && x->bits != w->bits)) return NOTPOSSIBLE;
    if (cap < n) return INVALPARAM;
    memcpy(o, t, MIN(cap, n < 18 ? 18 : n));
    return 0;
}
ACM(acmFormatChooseA) { return CANCELED; } ACM(acmFormatChooseW) { return CANCELED; } // không có hộp chọn: như người dùng bấm Huỷ
ACM(acmFilterEnumA) { return arg(c, 2) ? 0 : INVALPARAM; } ACM(acmFilterEnumW) { return arg(c, 2) ? 0 : INVALPARAM; } ACM(acmFilterTagEnumA) { return arg(c, 2) ? 0 : INVALPARAM; } ACM(acmFilterTagEnumW) { return arg(c, 2) ? 0 : INVALPARAM; }
