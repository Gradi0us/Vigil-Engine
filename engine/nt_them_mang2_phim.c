// msacm32: đổi khuôn âm thanh. PCM 8 và 16 bit, G.711 (A-law, mu-law), IMA ADPCM và MS ADPCM chỉ giải mã.
#include "nt_them_mang2.h"

#define ACM(n) u64 m_##n(Cpu *c __attribute__((unused)))
enum { BADHANDLE = 5, NODRIVER = 6, INVALPARAM = 11, INVALFLAG = 10, NOTPOSSIBLE = 512, BUSY = 513, UNPREPARED = 514 };
typedef struct { u16 tag, ch; u32 rate, bps; u16 align, bits, extra; } __attribute__((packed)) Wfx;
typedef struct { u32 magic; Wfx in, out; u16 spb, ncoef; i16 coef[32][2]; double pos; i16 last[2]; bool have; } Acm;
enum { MG = 0x4D434153, PCM = 1, MSADPCM = 2, ALAW = 6, ULAW = 7, IMA = 17 };
static bool fmt_ok(const Wfx *w, bool decode) {
    if (!w->ch || w->ch > 2 || w->rate < 1000 || w->rate > 384000 || !w->align) return false;
    if (w->tag == PCM) return (w->bits == 8 || w->bits == 16) && w->align == w->ch * w->bits / 8;
    if (w->tag == ALAW || w->tag == ULAW) return w->bits == 8 && w->align == w->ch;
    return decode && w->bits == 4 && ((w->tag == IMA && w->extra >= 2 && w->align >= 4 * w->ch) || (w->tag == MSADPCM && w->extra >= 4 && w->align >= 7 * w->ch));
}
static i16 g711(int tag, u8 v) { int s, e, m, t; if (tag == ULAW) { v = (u8)~v; t = (((v & 15) << 3) + 0x84) << (v >> 4 & 7); return (i16)(v & 0x80 ? 0x84 - t : t - 0x84); } v ^= 0x55; s = v & 0x80; e = v >> 4 & 7; m = v & 15; t = e ? ((m << 4) + 0x108) << (e - 1) : (m << 4) + 8; return (i16)(s ? t : -t); }
static u8 to_g711(int tag, i16 x) {
    int s = x < 0, v = s ? -(int)x : x, e = 7; if (tag == ULAW) { if (v > 32635) v = 32635; v += 0x84; while (e && !(v & (0x80 << e))) e--; return (u8)~((s ? 0x80 : 0) | e << 4 | (v >> (e + 3) & 15)); }
    if (s && v) v--; if (v > 32767) v = 32767; while (e && !(v & (0x80 << e))) e--; u8 r = (u8)(e ? e << 4 | (v >> (e + 3) & 15) : v >> 4 & 15); return (u8)((r | (s ? 0 : 0x80)) ^ 0x55);
}
static const u16 ima_step[89] = { 7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767 };
static i16 clip(int v) { return (i16)(v < -32768 ? -32768 : v > 32767 ? 32767 : v); }
static u32 block_frames(const Wfx *w) { return w->tag == IMA ? (u32)(w->align - 4 * w->ch) * 2 / w->ch + 1 : w->tag == MSADPCM ? (u32)(w->align - 7 * w->ch) * 2 / w->ch + 2 : 1; }
static u32 decode_block(const Acm *a, const u8 *p, i16 *o) { // một khối ra mẫu 16 bit xen kênh
    const Wfx *w = &a->in; int ch = w->ch; u32 n = block_frames(w);
    if (w->tag == PCM) { for (int k = 0; k < ch; k++) o[k] = w->bits == 8 ? (i16)((p[k] - 128) << 8) : (i16)(p[2 * k] | p[2 * k + 1] << 8); return 1; }
    if (w->tag != IMA && w->tag != MSADPCM) { for (int k = 0; k < ch; k++) o[k] = g711(w->tag, p[k]); return 1; }
    if (w->tag == IMA) {
        int pr[2], ix[2]; for (int k = 0; k < ch; k++, p += 4) { pr[k] = (i16)(p[0] | p[1] << 8); ix[k] = p[2] > 88 ? 88 : p[2]; o[k] = (i16)pr[k]; }
        for (u32 at = 1; at + 7 < n + 1; at += 8) for (int k = 0; k < ch; k++, p += 4) for (u32 i = 0; i < 8; i++) { int q = p[i / 2] >> (i & 1 ? 4 : 0) & 15, st = ima_step[ix[k]], d = st >> 3; if (q & 1) d += st >> 2; if (q & 2) d += st >> 1; if (q & 4) d += st; pr[k] = clip(q & 8 ? pr[k] - d : pr[k] + d); ix[k] += q & 4 ? 2 * (q & 3) + 2 : -1; ix[k] = ix[k] < 0 ? 0 : ix[k] > 88 ? 88 : ix[k]; if (at + i < n) o[(at + i) * (u32)ch + (u32)k] = (i16)pr[k]; }
        return n;
    }
    static const u16 adapt[16] = { 230, 230, 230, 230, 307, 409, 512, 614, 768, 614, 512, 409, 307, 230, 230, 230 }; int c0[2], c1[2], de[2], s1[2], s2[2]; const u8 *q = p;
    for (int k = 0; k < ch; k++) { int i = *q++; if (i >= a->ncoef) i = 0; c0[k] = a->coef[i][0]; c1[k] = a->coef[i][1]; } for (int k = 0; k < ch; k++, q += 2) de[k] = (i16)(q[0] | q[1] << 8); for (int k = 0; k < ch; k++, q += 2) s1[k] = (i16)(q[0] | q[1] << 8); for (int k = 0; k < ch; k++, q += 2) s2[k] = (i16)(q[0] | q[1] << 8);
    for (int k = 0; k < ch; k++) { o[k] = (i16)s2[k]; o[ch + k] = (i16)s1[k]; }
    for (u32 i = 0; i < (n - 2) * (u32)ch; i++) { int k = ch == 2 ? (int)(i & 1) : 0, v = i & 1 ? q[i / 2] & 15 : q[i / 2] >> 4, sg = v & 8 ? v - 16 : v, s = clip((s1[k] * c0[k] + s2[k] * c1[k]) / 256 + sg * de[k]); s2[k] = s1[k]; s1[k] = s; de[k] = (int)((i64)adapt[v] * de[k] / 256); if (de[k] < 16) de[k] = 16; o[2 * (u32)ch + i] = (i16)s; }
    return n;
}
static void put_frame(const Wfx *w, const float *s, u8 *o) { for (int k = 0; k < w->ch; k++) { i16 v = clip((int)(s[k] < 0 ? s[k] - 0.5f : s[k] + 0.5f)); if (w->tag == PCM && w->bits == 16) { o[2 * k] = (u8)v; o[2 * k + 1] = (u8)(v >> 8); } else o[k] = w->tag == PCM ? (u8)((v >> 8) + 128) : to_g711(w->tag, v); } }
static Acm *acm_of(u64 h) { return h > 0xffff && *(u32 *)h == MG ? (Acm *)h : NULL; }
ACM(acmGetVersion) { return 0x05000000; } ACM(acmDriverEnum) { return 0; } // bộ đổi nằm sẵn trong engine, không có trình điều khiển rời để liệt kê
ACM(acmDriverOpen) { return NODRIVER; } ACM(acmDriverClose) { return BADHANDLE; }
ACM(acmMetrics) { u32 *o = P(u32, 2); if (!o) return INVALPARAM; switch (U32(1)) { case 50: *o = 50; return 0; case 1: case 2: case 3: case 4: case 5: case 6: case 7: case 8: case 9: case 10: *o = 0; return 0; } return 8; } // MMSYSERR_NOTSUPPORTED; 50: ACM_METRIC_MAX_SIZE_FORMAT
ACM(acmStreamOpen) { // (*luồng, trình, vào, ra, lọc, gọi lại, đối tượng, cờ)
    const Wfx *i = P(Wfx, 2), *o = P(Wfx, 3); u32 f = U32(7); if (!i || !o || (!arg(c, 0) && !(f & 1))) return INVALPARAM; if (arg(c, 4)) return NOTPOSSIBLE; if (!fmt_ok(i, true) || !fmt_ok(o, false)) return NOTPOSSIBLE; if (f & 1) return 0; // ACM_STREAMOPENF_QUERY
    Acm *a = calloc(1, sizeof *a); if (!a) return 7; a->magic = MG; a->in = *i; a->out = *o; static const i16 std[7][2] = { { 256, 0 }, { 512, -256 }, { 0, 0 }, { 192, 64 }, { 240, 0 }, { 460, -208 }, { 392, -232 } }; memcpy(a->coef, std, sizeof std); a->ncoef = 7;
    if (i->tag == MSADPCM && i->extra >= 4) { const u8 *e = (const u8 *)i + 18; u16 n = (u16)(e[2] | e[3] << 8); if (n && n <= 32 && i->extra >= 4 + 4 * n) { a->ncoef = n; memcpy(a->coef, e + 4, 4u * n); } } *P(u64, 0) = (u64)a; return 0;
}
ACM(acmStreamClose) { Acm *a = acm_of(arg(c, 0)); if (!a) return BADHANDLE; a->magic = 0; free(a); return 0; } ACM(acmStreamReset) { Acm *a = acm_of(arg(c, 0)); if (!a) return BADHANDLE; a->pos = 0; a->have = false; return 0; } ACM(acmStreamMessage) { return 8; }
ACM(acmStreamSize) { Acm *a = acm_of(arg(c, 0)); u32 *o = P(u32, 2), n = U32(1); if (!a) return BADHANDLE; if (!o || !n) return INVALPARAM; double fr; if (U32(3) & 1) { fr = (double)(n / a->out.align) * a->in.rate / a->out.rate; u32 b = (u32)(fr / block_frames(&a->in)); *o = b * a->in.align; } else { fr = (double)((n + a->in.align - 1) / a->in.align) * block_frames(&a->in) * a->out.rate / a->in.rate; *o = ((u32)fr + 2) * a->out.align; } return *o ? 0 : NOTPOSSIBLE; } // cờ 1: biết đích, hỏi nguồn
typedef struct { u32 cb, status; u64 user, src; u32 srcn, srcused; u64 srcuser, dst; u32 dstn, dstused; u64 dstuser; } Hdr; // ACMSTREAMHEADER
ACM(acmStreamPrepareHeader) { Hdr *h = P(Hdr, 1); if (!acm_of(arg(c, 0))) return BADHANDLE; if (!h || h->cb < sizeof *h) return INVALPARAM; h->status = 0x20000; return 0; } ACM(acmStreamUnprepareHeader) { Hdr *h = P(Hdr, 1); if (!acm_of(arg(c, 0))) return BADHANDLE; if (!h || h->cb < sizeof *h) return INVALPARAM; if (!(h->status & 0x20000)) return UNPREPARED; h->status = 0; return 0; }
ACM(acmStreamConvert) { // (luồng, đầu, cờ): 0x10 bắt đầu, 4 chỉ khối trọn
    Acm *a = acm_of(arg(c, 0)); Hdr *h = P(Hdr, 1); if (!a) return BADHANDLE; if (!h || h->cb < sizeof *h) return INVALPARAM; if (!(h->status & 0x20000)) return UNPREPARED; if (U32(2) & 0x10) { a->pos = 0; a->have = false; }
    u32 bf = block_frames(&a->in), ch = a->in.ch, oc = a->out.ch, used = 0, made = 0; i16 *t = malloc((size_t)(bf + 8) * ch * 2); double step = (double)a->in.rate / a->out.rate; const u8 *s = (const u8 *)h->src; u8 *d = (u8 *)h->dst; if (!t) return 7;
    for (;;) { double from = a->have ? a->pos : 1; u64 want = from <= bf ? (u64)((bf - from) / step) + 1 : 0; if (h->srcn - used < a->in.align || made + want * a->out.align > h->dstn) break; // chỉ nhận khối nào còn đủ chỗ cho cả khối
        // nội suy tuyến tính giữa hai mẫu; pos tính từ mẫu trước khối
        u32 n = decode_block(a, s + used, t); used += a->in.align; if (!a->have) { memcpy(a->last, t, ch * 2); a->have = true; a->pos = 1; }
        for (; a->pos <= n && made + a->out.align <= h->dstn; a->pos += step) { u32 i = (u32)a->pos; float fr = (float)(a->pos - i), v[2] = { 0, 0 }; for (u32 k = 0; k < ch; k++) { float x = i ? t[(i - 1) * ch + k] : a->last[k], y = i < n ? t[i * ch + k] : x; v[k] = x + (y - x) * fr; } if (ch == 1) v[1] = v[0]; else if (oc == 1) v[0] = (v[0] + v[1]) / 2; put_frame(&a->out, v, d + made); made += a->out.align; }
        a->pos -= n; memcpy(a->last, t + (n - 1) * ch, ch * 2);
    } free(t); h->srcused = used; h->dstused = made; h->status |= 0x10000; return 0;
}
ACM(acmFormatSuggest) { // (trình, vào, ra, cỡ ra, cờ)
    const Wfx *i = P(Wfx, 1); Wfx *o = P(Wfx, 2); u32 f = U32(4); if (!i || !o || U32(3) < 18) return INVALPARAM; if (f & ~0xF0000u) return INVALFLAG; if (!fmt_ok(i, true)) return NOTPOSSIBLE; Wfx w = { PCM, i->ch, i->rate, 0, 0, 16, 0 }; if (f & 0x10000) w.tag = o->tag; if (f & 0x20000) w.ch = o->ch; if (f & 0x40000) w.rate = o->rate; if (f & 0x80000) w.bits = o->bits; else if (w.tag != PCM) w.bits = 8; w.align = (u16)(w.ch * w.bits / 8); w.bps = w.rate * w.align; if (!fmt_ok(&w, false)) return NOTPOSSIBLE; *o = w; return 0;
}
