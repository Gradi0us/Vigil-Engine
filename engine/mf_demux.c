// Bộ tách tệp: MP4/MOV (cả loại chia mảnh), AVI, WAV, ADTS, MP3; ASF chỉ đọc tên codec để báo cho đúng. Và Dec: một luồng đã giải mã, tua được.
// Mọi độ dài trong tệp đều bị chặn theo cỡ tệp: tệp hỏng thì ra ít mẫu hơn, không sập.
#define _GNU_SOURCE
#include "mf_dec.h"
#include <fcntl.h>
#include <math.h>
#include <sys/stat.h>
#include <unistd.h>

#define MIN(a, b) ((a) < (b) ? (a) : (b))
#define MAX(a, b) ((a) > (b) ? (a) : (b))
static u32 b16(const u8 *p) { return (u32)p[0] << 8 | p[1]; }
static u32 b32(const u8 *p) { return b16(p) << 16 | b16(p + 2); }
static u64 b64(const u8 *p) { return (u64)b32(p) << 32 | b32(p + 4); }
static u32 l16(const u8 *p) { return p[0] | (u32)p[1] << 8; }
static u32 l32(const u8 *p) { return l16(p) | l16(p + 2) << 16; }

// ======== nguồn ========

static i64 file_read(Src *s, u64 at, void *b, u64 n) { return pread(s->fd, b, n, (off_t)at); }
static void file_close(Src *s) { close(s->fd); }
bool src_file(Src *s, const char *host) {
    struct stat st;
    memset(s, 0, sizeof *s);
    s->fd = open(host, O_RDONLY | O_CLOEXEC);
    if (s->fd < 0) return false;
    if (fstat(s->fd, &st) || !S_ISREG(st.st_mode)) { close(s->fd); return false; }
    s->size = (u64)st.st_size; s->read = file_read; s->close = file_close;
    return true;
}
static i64 mem_read(Src *s, u64 at, void *b, u64 n) { if (at >= s->size) return 0; n = MIN(n, s->size - at); memcpy(b, (u8 *)s->p + at, n); return (i64)n; }
static void mem_close(Src *s) { free(s->p); }
void src_memory(Src *s, void *data, u64 n) { memset(s, 0, sizeof *s); s->p = data; s->size = n; s->read = mem_read; s->close = mem_close; }
static u32 rd(Media *m, u64 at, void *b, u32 n) { u32 k = 0; while (k < n) { const i64 r = m->src.read(&m->src, at + k, (u8 *)b + k, n - k); if (r <= 0) break; k += (u32)r; } if (k < n) memset((u8 *)b + k, 0, n - k); return k; }

static Track *track_add(Media *m, int kind, u32 codec) {
    if (m->ntrk >= 32) return NULL;
    Track *q = realloc(m->trk, (size_t)(m->ntrk + 1) * sizeof *q);
    if (!q) return NULL;
    m->trk = q; q += m->ntrk++;
    memset(q, 0, sizeof *q); q->kind = kind; q->codec = codec;
    return q;
}
static bool unit_add(Track *t, Unit u) {
    if (t->n == t->cap) { const u32 c = t->cap ? t->cap * 2 : 256; if (c > 1u << 24) return false; Unit *q = realloc(t->u, c * sizeof *q); if (!q) return false; t->u = q; t->cap = c; }
    t->u[t->n++] = u;
    return true;
}
static void extra_set(Track *t, const u8 *d, u32 n) { free(t->extra); t->extra = malloc(n + 1u); t->extra_n = t->extra ? n : 0; if (t->extra) memcpy(t->extra, d, n); }

// ======== WAVEFORMATEX, dùng chung cho WAV và AVI ========

static void wave_format(Track *t, const u8 *f, u32 n) {
    u32 tag = l16(f);
    t->ch = (int)l16(f + 2); t->rate = (int)l32(f + 4); t->bitrate = l32(f + 8) * 8; t->align = (int)l16(f + 12); t->bits = (int)l16(f + 14);
    if (tag == 0xfffe && n >= 40) tag = l16(f + 24);
    const u32 cb = n >= 18 ? MIN(l16(f + 16), n - 18) : 0;
    t->codec = tag == 1 ? CC4('P','C','M',' ') : tag == 3 ? CC4('F','L','T',' ') : tag == 2 ? CC4('M','S','A','D') : tag == 0x11 ? CC4('I','M','A',' ') : tag == 0x55 ? CC4('M','P','3',' ') : tag == 0xff || tag == 0x1610 ? CC4('A','A','C',' ') : tag;
    if ((tag == 2 || tag == 0x11) && cb >= 2) t->per_block = (int)l16(f + 18);
    if (tag == 2 && cb >= 4) extra_set(t, f + 22, cb - 4);
    if (tag == 0xff) extra_set(t, f + 18, cb);
    if (t->ch < 1 || t->ch > 8 || t->rate < 1000 || t->rate > 400000) t->codec = 0;
}
static void pcm_units(Media *m, Track *t, u64 off, u64 len) { // chia đều: khối nguyên của ADPCM, hoặc 1/10 giây như nguồn WAV của Windows
    if (off > m->src.size) return;
    len = MIN(len, m->src.size - off);
    if (t->align < 1) return;
    const bool ad = t->codec == CC4('M','S','A','D') || t->codec == CC4('I','M','A',' ');
    const u32 fr = ad ? (u32)MAX(t->per_block, 1) : (u32)MAX(t->rate / 10, 1), sz = ad ? (u32)t->align : fr * (u32)t->align;
    u64 frames = 0;
    for (u64 at = 0; at < len; at += sz) {
        const u32 k = (u32)MIN(sz, len - at), f = ad ? fr : k / (u32)t->align;
        const i64 p = (i64)(frames * 10000000ull / (u32)t->rate);
        if (!unit_add(t, (Unit){ off + at, k, true, p, p, (i32)(f * 10000000ull / (u32)t->rate) })) break;
        frames += f;
    }
    t->dur = (i64)(frames * 10000000ull / (u32)t->rate);
}

// ======== MP4 ========

typedef struct { u32 id, scale, dsize, ddur, dflags; i64 shift; u32 *cts_neg; } Mp4Trk;
typedef struct { Media *m; u8 *moov; u32 moov_n; Mp4Trk x[32]; } Mp4;
typedef struct { const u8 *p; u32 n; } Box;
static bool box_next(const u8 *d, u32 n, u32 *at, u32 *type, Box *b) {
    if (*at + 8 > n) return false;
    u64 len = b32(d + *at); u32 h = 8;
    *type = b32(d + *at + 4);
    if (len == 1) { if (*at + 16 > n) return false; len = b64(d + *at + 8); h = 16; }
    if (!len) len = n - *at;
    if (len < h) return false;
    if (len > n - *at) len = n - *at;
    b->p = d + *at + h; b->n = (u32)len - h; *at += (u32)len;
    return true;
}
static Box box_find(Box in, u32 want) { u32 at = 0, t; Box b; while (box_next(in.p, in.n, &at, &t, &b)) if (t == want) return b; return (Box){ NULL, 0 }; }
#define TAG(s) ((u32)(s)[0] << 24 | (u32)(s)[1] << 16 | (u32)(s)[2] << 8 | (u32)(s)[3])
static void esds(Track *t, Box b) { // tìm AudioSpecificConfig (thẻ 5) trong ES descriptor
    u32 at = 4; bool in = false;
    while (at + 2 <= b.n) {
        const u32 tag = b.p[at++]; u32 len = 0; for (int i = 0; i < 4 && at < b.n; i++) { const u8 c = b.p[at++]; len = len << 7 | (c & 127); if (!(c & 128)) break; }
        if (tag == 3) { if (at + 3 > b.n) return; const u8 f = b.p[at + 2]; at += 3; if (f & 128) at += 2; if (f & 64) { if (at >= b.n) return; at += 1u + b.p[at]; } if (f & 32) at += 2; }
        else if (tag == 4) { if (at + 13 > b.n) return; const u8 o = b.p[at]; t->bitrate = b32(b.p + at + 9); if (o == 0x69 || o == 0x6b) t->codec = CC4('M','P','3',' '); else if (o != 0x40 && o != 0x67) t->codec = 0; at += 13; in = true; }
        else if (tag == 5 && in) { if (at + len <= b.n) extra_set(t, b.p + at, len); return; }
        else at += len;
    }
}
static void stsd(Track *t, Box s) {
    u32 at = 8, type; Box e;
    if (s.n < 16 || !box_next(s.p, s.n, &at, &type, &e)) return;
    const u32 be = __builtin_bswap32(type);
    if (t->kind == TRK_VIDEO) {
        if (e.n < 78) return;
        t->w = (int)b16(e.p + 24); t->h = (int)b16(e.p + 26); t->codec = be;
        if (type == TAG("avc1") || type == TAG("avc3")) { const Box a = box_find((Box){ e.p + 78, e.n - 78 }, TAG("avcC")); t->codec = CC4('H','2','6','4'); if (a.p) extra_set(t, a.p, a.n); }
        return;
    }
    if (e.n < 28) return;
    const u32 ver = b16(e.p + 8); u32 skip = 28;
    t->ch = (int)b16(e.p + 16); t->bits = (int)b16(e.p + 18); t->rate = (int)b16(e.p + 24); t->codec = be;
    if (ver == 1) skip += 16; else if (ver == 2) skip += 36;
    if (skip > e.n) return;
    const Box in = { e.p + skip, e.n - skip };
    if (type == TAG("mp4a")) { t->codec = CC4('A','A','C',' '); Box d = box_find(in, TAG("esds")); if (!d.p) { const Box w = box_find(in, TAG("wave")); if (w.p) d = box_find(w, TAG("esds")); } if (d.p) esds(t, d); }
    else if (type == TAG(".mp3")) t->codec = CC4('M','P','3',' ');
    else if (type == TAG("sowt") || type == TAG("lpcm")) { t->codec = CC4('P','C','M',' '); t->align = t->ch * t->bits / 8; }
}
static i64 scaled(i64 v, u32 scale) { return scale ? (i64)((__int128)v * 10000000 / scale) : 0; }
static void trak(Mp4 *f, Box k) {
    Media *m = f->m;
    const Box tk = box_find(k, TAG("tkhd")), md = box_find(k, TAG("mdia")), mh = box_find(md, TAG("mdhd")), hd = box_find(md, TAG("hdlr")), st = box_find(box_find(md, TAG("minf")), TAG("stbl"));
    if (!tk.p || !mh.p || !hd.p || !st.p || tk.n < 24 || mh.n < 24 || hd.n < 12) return;
    const u32 h = b32(hd.p + 8), kind = h == TAG("vide") ? TRK_VIDEO : h == TAG("soun") ? TRK_AUDIO : 0;
    if (!kind) return;
    Track *t = track_add(m, (int)kind, 0);
    if (!t) return;
    Mp4Trk *x = &f->x[m->ntrk - 1];
    x->id = b32(tk.p + (tk.p[0] ? 20 : 12)); x->scale = b32(mh.p + (mh.p[0] ? 20 : 12));
    const u32 mo = tk.p[0] ? 52 : 40;
    if (tk.n >= mo + 36) { const i32 a = (i32)b32(tk.p + mo), b = (i32)b32(tk.p + mo + 4); t->rot = a < 0 ? 180 : b > 0 ? 90 : b < 0 ? 270 : 0; }
    const Box sd = box_find(st, TAG("stsd")), ts = box_find(st, TAG("stts")), ct = box_find(st, TAG("ctts")), sc = box_find(st, TAG("stsc")), sz = box_find(st, TAG("stsz")), co = box_find(st, TAG("stco")), c6 = box_find(st, TAG("co64")), ss = box_find(st, TAG("stss"));
    if (sd.p) stsd(t, sd);
    const Box el = box_find(box_find(k, TAG("edts")), TAG("elst")); // điểm bắt đầu của phim trong luồng: bù trễ do ảnh B và do bộ nén tiếng
    if (el.n >= 20 && b32(el.p + 4)) for (u32 i = 0, step = el.p[0] ? 20 : 12; i < b32(el.p + 4) && 8 + (i + 1) * step <= el.n; i++) { const i64 mt = el.p[0] ? (i64)b64(el.p + 8 + i * step + 8) : (i32)b32(el.p + 8 + i * step + 4); if (mt >= 0) { x->shift = mt; break; } }
    if (sz.n < 12 || sc.n < 8 || (co.n < 8 && c6.n < 8) || ts.n < 8) return;
    const u32 fix = b32(sz.p + 4), n = b32(sz.p + 8), nch = co.p ? MIN(b32(co.p + 4), (co.n - 8) / 4) : MIN(b32(c6.p + 4), (c6.n - 8) / 8);
    const u32 nsc = MIN(b32(sc.p + 4), (sc.n - 8) / 12), nts = MIN(b32(ts.p + 4), (ts.n - 8) / 8), nct = ct.n >= 8 ? MIN(b32(ct.p + 4), (ct.n - 8) / 8) : 0, nss = ss.n >= 8 ? MIN(b32(ss.p + 4), (ss.n - 8) / 4) : 0;
    u32 isc = 0, its = 0, lts = 0, ict = 0, lct = 0, iss = 0, k_ = 0; i64 dts = 0; const bool pcm = t->codec == CC4('P','C','M',' ');
    for (u32 c = 0; c < nch && k_ < n; c++) {
        while (isc + 1 < nsc && c + 1 >= b32(sc.p + 8 + (isc + 1) * 12)) isc++;
        u64 off = co.p ? b32(co.p + 8 + c * 4) : b64(c6.p + 8 + c * 8);
        u32 per = nsc ? b32(sc.p + 8 + isc * 12 + 4) : 1;
        if (pcm) { const u32 a = MIN(per, n - k_); unit_add(t, (Unit){ off, a * (u32)t->align, true, scaled(dts - x->shift, x->scale), scaled(dts - x->shift, x->scale), (i32)scaled(a, x->scale) }); dts += a; k_ += a; continue; }
        for (; per && k_ < n; per--, k_++) {
            if (!fix && (u64)k_ * 4 + 16 > sz.n) { k_ = n; break; }
            const u32 s = fix ? fix : b32(sz.p + 12 + k_ * 4);
            while (its < nts && lts >= b32(ts.p + 8 + its * 8)) { its++; lts = 0; }
            const u32 d = its < nts ? b32(ts.p + 8 + its * 8 + 4) : 0; lts++;
            i32 cts = 0;
            if (nct) { while (ict < nct && lct >= b32(ct.p + 8 + ict * 8)) { ict++; lct = 0; } if (ict < nct) cts = (i32)b32(ct.p + 8 + ict * 8 + 4); lct++; }
            bool key = !ss.p;
            if (nss) { while (iss < nss && b32(ss.p + 8 + iss * 4) < k_ + 1) iss++; key = iss < nss && b32(ss.p + 8 + iss * 4) == k_ + 1; }
            if (off > m->src.size || s > m->src.size - off) { k_ = n; break; }
            if (!unit_add(t, (Unit){ off, s, key, scaled(dts - x->shift, x->scale), scaled(dts + cts - x->shift, x->scale), (i32)MIN(scaled(d, x->scale), 0x7fffffff) })) { k_ = n; break; }
            off += s; dts += d;
        }
    }
}
static void moof(Mp4 *f, Box b, u64 base) {
    u32 at = 0, ty; Box tf;
    while (box_next(b.p, b.n, &at, &ty, &tf)) {
        if (ty != TAG("traf")) continue;
        const Box h = box_find(tf, TAG("tfhd")), d = box_find(tf, TAG("tfdt"));
        if (h.n < 8) continue;
        int k = -1; for (int i = 0; i < f->m->ntrk; i++) if (f->x[i].id == b32(h.p + 4)) k = i;
        if (k < 0) continue;
        Track *t = &f->m->trk[k]; Mp4Trk *x = &f->x[k];
        const u32 fl = b32(h.p) & 0xffffff; u32 p = 8, dd = x->ddur, ds = x->dsize, df = x->dflags; u64 off = base;
        if (h.n < 8 + 8u * (fl & 1) + 4u * (!!(fl & 2) + !!(fl & 8) + !!(fl & 16) + !!(fl & 32))) continue;
        if (fl & 1) { off = b64(h.p + p); p += 8; }
        if (fl & 2) p += 4;
        if (fl & 8) { dd = b32(h.p + p); p += 4; }
        if (fl & 16) { ds = b32(h.p + p); p += 4; }
        if (fl & 32) df = b32(h.p + p);
        i64 dts = d.n >= 8 ? d.p[0] && d.n >= 12 ? (i64)b64(d.p + 4) : b32(d.p + 4) : 0;
        if (!d.p && t->n) dts = (i64)((__int128)(t->u[t->n - 1].dts + t->u[t->n - 1].dur) * x->scale / 10000000) + x->shift;
        u32 a2 = 0, t2; Box r; u64 cur = off;
        while (box_next(tf.p, tf.n, &a2, &t2, &r)) {
            if (t2 != TAG("trun") || r.n < 8) continue;
            const u32 rf = b32(r.p) & 0xffffff, cnt = b32(r.p + 4), sz = 4u * (!!(rf & 0x100) + !!(rf & 0x200) + !!(rf & 0x400) + !!(rf & 0x800)); u32 q = 8, ff = df;
            if (rf & 1) { if (q + 4 > r.n) break; cur = off + (u64)(i64)(i32)b32(r.p + q); q += 4; }
            if (rf & 4) { if (q + 4 > r.n) break; ff = b32(r.p + q); q += 4; }
            for (u32 i = 0; i < cnt && q + sz <= r.n; i++) {
                u32 dur = dd, s = ds, fg = i ? df : ff; i32 cts = 0;
                if (rf & 0x100) { dur = b32(r.p + q); q += 4; }
                if (rf & 0x200) { s = b32(r.p + q); q += 4; }
                if (rf & 0x400) { fg = b32(r.p + q); q += 4; }
                if (rf & 0x800) { cts = (i32)b32(r.p + q); q += 4; }
                if (cur > f->m->src.size || s > f->m->src.size - cur) return;
                if (!unit_add(t, (Unit){ cur, s, t->kind == TRK_AUDIO || !(fg & 0x10000), scaled(dts - x->shift, x->scale), scaled(dts + cts - x->shift, x->scale), (i32)MIN(scaled(dur, x->scale), 0x7fffffff) })) return;
                cur += s; dts += dur;
            }
        }
    }
}
static const char *mp4_open(Media *m) {
    Mp4 *f = calloc(1, sizeof *f);
    if (!f) return "hết bộ nhớ";
    f->m = m; bool any = false;
    for (u64 at = 0; at + 8 <= m->src.size;) {
        u8 h[16]; rd(m, at, h, 16);
        u64 len = b32(h); const u32 ty = b32(h + 4); u32 hl = 8;
        if (len == 1) { len = b64(h + 8); hl = 16; }
        if (!len || len > m->src.size - at) len = m->src.size - at;
        if (len < hl) break;
        if ((ty == TAG("moov") || ty == TAG("moof")) && len < 256u << 20) {
            u8 *d = malloc(len); if (!d) break;
            const Box b = { d, rd(m, at + hl, d, (u32)(len - hl)) };
            if (ty == TAG("moov") && !any) {
                any = true; u32 p = 0, t; Box k;
                while (box_next(b.p, b.n, &p, &t, &k)) if (t == TAG("trak")) trak(f, k);
                const Box mv = box_find(b, TAG("mvex")); p = 0;
                while (mv.p && box_next(mv.p, mv.n, &p, &t, &k)) if (t == TAG("trex") && k.n >= 24) for (int i = 0; i < m->ntrk; i++) if (f->x[i].id == b32(k.p + 4)) { f->x[i].ddur = b32(k.p + 12); f->x[i].dsize = b32(k.p + 16); f->x[i].dflags = b32(k.p + 20); }
            } else if (ty == TAG("moof")) moof(f, b, at);
            free(d);
        }
        at += len;
    }
    free(f);
    for (int i = 0; i < m->ntrk; i++) { Track *t = &m->trk[i]; for (u32 k = 0; k < t->n; k++) t->dur = MAX(t->dur, t->u[k].pts + t->u[k].dur); }
    return m->ntrk ? NULL : "MP4 không có luồng phim hay tiếng nào đọc được";
}

// ======== RIFF: WAV và AVI ========

static const char *wav_open(Media *m) {
    Track *t = NULL; u64 at = 12;
    while (at + 8 <= m->src.size) {
        u8 h[8]; rd(m, at, h, 8); const u32 n = l32(h + 4);
        if (!memcmp(h, "fmt ", 4) && !t) { u8 f[128] = { 0 }; const u32 k = rd(m, at + 8, f, MIN(n, 128)); if (k < 14) break; t = track_add(m, TRK_AUDIO, 0); if (!t) break; wave_format(t, f, k); }
        else if (!memcmp(h, "data", 4) && t) {
            if (t->codec == CC4('M','P','3',' ')) { m->kind[0] = 0; return "wav-mp3"; }
            pcm_units(m, t, at + 8, n);
            return t->n ? NULL : "WAV rỗng";
        }
        at += 8 + (u64)n + (n & 1);
    }
    return "WAV thiếu phần fmt hoặc data";
}
static const char *avi_open(Media *m) {
    typedef struct { i64 frames; double rate; bool vbr; } St; St st[32]; memset(st, 0, sizeof st);
    u32 cc = 0; u8 h[12]; int depth = 0; u64 stack[8], movi = 0, movi_end = 0; u64 at = 12;
    while (at + 8 <= m->src.size) { // phần đầu
        rd(m, at, h, 12); const u32 n = l32(h + 4);
        if (!memcmp(h, "LIST", 4)) { if (!memcmp(h + 8, "movi", 4)) { movi = at + 12; movi_end = MIN(at + 8 + (u64)n, m->src.size); break; } at += 12; continue; }
        if (!memcmp(h, "strh", 4)) { u8 s[56]; rd(m, at + 8, s, 56); cc = !memcmp(s, "vids", 4) ? 1 : !memcmp(s, "auds", 4) ? 2 : 3; Track *t = track_add(m, cc == 1 ? TRK_VIDEO : cc == 2 ? TRK_AUDIO : 0, l32(s + 4)); if (!t) break; st[m->ntrk - 1].rate = l32(s + 20) ? (double)l32(s + 24) / l32(s + 20) : 25; st[m->ntrk - 1].vbr = !l32(s + 44); }
        if (!memcmp(h, "strf", 4) && m->ntrk) {
            u8 s[256] = { 0 }; const u32 k = rd(m, at + 8, s, MIN(n, 256)); Track *t = &m->trk[m->ntrk - 1];
            if (t->kind == TRK_VIDEO && k >= 40) { t->w = abs((i32)l32(s + 4)); t->h = abs((i32)l32(s + 8)); const u32 c = l32(s + 16); t->codec = c == CC4('H','2','6','4') || c == CC4('h','2','6','4') || c == CC4('X','2','6','4') || c == CC4('a','v','c','1') || c == CC4('A','V','C','1') ? CC4('H','2','6','4') : c; t->fps = st[m->ntrk - 1].rate; }
            else if (t->kind == TRK_AUDIO && k >= 14) wave_format(t, s, k);
        }
        at += 8 + (u64)n + (n & 1);
    }
    (void)depth; (void)stack;
    if (!movi) return "AVI thiếu phần movi";
    for (at = movi; at + 8 <= movi_end;) {
        rd(m, at, h, 12); const u32 n = l32(h + 4);
        if (!memcmp(h, "LIST", 4)) { at += 12; continue; }
        const int k = (h[0] - '0') * 10 + h[1] - '0';
        if (k >= 0 && k < m->ntrk && n && n <= m->src.size - at - 8) {
            Track *t = &m->trk[k]; St *s = &st[k];
            if (t->kind == TRK_VIDEO) { const i64 p = (i64)((double)s->frames * 1e7 / MAX(s->rate, 0.01)); unit_add(t, (Unit){ at + 8, n, !s->frames, p, p, (i32)(1e7 / MAX(s->rate, 0.01)) }); s->frames++; }
            else if (t->kind == TRK_AUDIO && t->rate) {
                i64 fr = t->codec == CC4('P','C','M',' ') || t->codec == CC4('F','L','T',' ') ? n / (u32)MAX(t->align, 1) : t->per_block ? (i64)(n / (u32)MAX(t->align, 1)) * t->per_block : t->codec == CC4('M','P','3',' ') ? (i64)((double)n * 8 * t->rate / MAX(t->bitrate, 8000u)) : 1024;
                const i64 p = (i64)((double)s->frames * 1e7 / t->rate);
                unit_add(t, (Unit){ at + 8, n, true, p, p, (i32)(fr * 10000000 / t->rate) }); s->frames += fr;
            }
        } else if (k >= 0 && k < m->ntrk && m->trk[k].kind == TRK_VIDEO) st[k].frames++;
        at += 8 + (u64)n + (n & 1);
    }
    for (int i = 0; i < m->ntrk; i++) if (m->trk[i].n) m->trk[i].dur = m->trk[i].u[m->trk[i].n - 1].pts + m->trk[i].u[m->trk[i].n - 1].dur;
    return m->ntrk ? NULL : "AVI không có luồng nào";
}

// ======== ADTS, MP3 ========

static const char *adts_open(Media *m, u64 at) {
    static const int rates[16] = { 96000, 88200, 64000, 48000, 44100, 32000, 24000, 22050, 16000, 12000, 11025, 8000, 7350 };
    Track *t = track_add(m, TRK_AUDIO, CC4('A','A','C',' ')); i64 fr = 0; u8 h[7];
    if (!t) return "hết bộ nhớ";
    while (at + 7 <= m->src.size) {
        rd(m, at, h, 7);
        if (h[0] != 0xff || (h[1] & 0xf6) != 0xf0) break;
        const u32 n = (h[3] & 3u) << 11 | (u32)h[4] << 3 | h[5] >> 5, hl = h[1] & 1 ? 7 : 9;
        if (n <= hl) break;
        if (!t->n) { const int r = h[2] >> 2 & 15, c = (h[2] & 1) << 2 | h[3] >> 6; t->rate = rates[r]; t->ch = c == 7 ? 8 : c; const u8 asc[2] = { (u8)(((h[2] >> 6) + 1) << 3 | r >> 1), (u8)(r << 7 | c << 3) }; extra_set(t, asc, 2); if (!t->rate) break; }
        const i64 p = fr * 10000000 / t->rate;
        unit_add(t, (Unit){ at + hl, n - hl, true, p, p, (i32)(10240000000ll / t->rate) }); fr += 1024; at += n;
    }
    t->dur = t->rate ? fr * 10000000 / t->rate : 0;
    return t->n ? NULL : "ADTS rỗng";
}
static const char *mp3_open(Media *m, u64 at) {
    Track *t = track_add(m, TRK_AUDIO, CC4('M','P','3',' ')); i64 fr = 0; int miss = 0; u8 h[4]; Mp3Head k;
    if (!t) return "hết bộ nhớ";
    while (at + 4 <= m->src.size && miss < 8192) {
        rd(m, at, h, 4);
        if (!mp3_head(h, 4, &k) || k.bytes < 24 || (t->rate && k.rate != t->rate)) { at++; miss++; continue; }
        if (!t->n) { u8 g[4]; Mp3Head k2; rd(m, at + (u32)k.bytes, g, 4); if (at + (u32)k.bytes + 4 <= m->src.size && !mp3_head(g, 4, &k2)) { at++; miss++; continue; } t->rate = k.rate; t->ch = k.ch; t->bitrate = (u32)k.kbps * 1000; }
        miss = 0;
        const i64 p = fr * 10000000 / t->rate; bool info = false;
        if (!t->n && !fr) { u8 b[64]; rd(m, at, b, 64); for (int i = 4; i < 44; i++) if (!memcmp(b + i, "Xing", 4) || !memcmp(b + i, "Info", 4)) info = true; }
        if (!info) { unit_add(t, (Unit){ at, (u32)MIN((u64)k.bytes, m->src.size - at), true, p, p, (i32)((i64)k.samples * 10000000 / k.rate) }); fr += k.samples; }
        at += (u32)k.bytes;
    }
    t->dur = t->rate ? fr * 10000000 / t->rate : 0;
    return t->n ? NULL : "không thấy khung MP3 nào";
}
static const char *asf_open(Media *m) { // chỉ đọc tên codec để nói cho đúng
    u8 *d = malloc(65536); if (!d) return "hết bộ nhớ";
    const u32 n = rd(m, 0, d, 65536); u32 fourcc = 0;
    static const u8 vid[16] = { 0xC0, 0xEF, 0x19, 0xBC, 0x4D, 0x5B, 0xCF, 0x11, 0xA8, 0xFD, 0x00, 0x80, 0x5F, 0x5C, 0x44, 0x2B };
    for (u32 i = 30; i + 120 < n; i++) if (!memcmp(d + i, vid, 16)) { const u32 bi = i + 54 + 11; if (bi + 40 < n) fourcc = l32(d + bi + 16); break; }
    free(d);
    static __thread char why[80];
    if (fourcc) { char c[5] = { 0 }; for (int i = 0; i < 4; i++) { const u8 b = (u8)(fourcc >> (i * 8)); c[i] = b >= 32 && b < 127 ? (char)b : '?'; } snprintf(why, sizeof why, "phim Windows Media, codec %s: chưa giải mã được", c); return why; }
    return "tệp Windows Media (WMA/WMV): chưa giải mã được";
}

Media *media_open(Src *src, const char **why) {
    Media *m = calloc(1, sizeof *m); const char *e = "tệp không rõ định dạng"; u8 h[16] = { 0 };
    if (!m) { src->close(src); return NULL; }
    m->src = *src; rd(m, 0, h, 16);
    static const u8 asf[4] = { 0x30, 0x26, 0xB2, 0x75 };
    if (!memcmp(h, "RIFF", 4) && !memcmp(h + 8, "WAVE", 4)) { strcpy(m->kind, "wav"); e = wav_open(m); if (e && !strcmp(e, "wav-mp3")) { free(m->trk); m->trk = NULL; m->ntrk = 0; strcpy(m->kind, "mp3"); e = mp3_open(m, 12); } }
    else if (!memcmp(h, "RIFF", 4) && !memcmp(h + 8, "AVI ", 4)) { strcpy(m->kind, "avi"); e = avi_open(m); }
    else if (!memcmp(h + 4, "ftyp", 4) || !memcmp(h + 4, "moov", 4) || !memcmp(h + 4, "mdat", 4) || !memcmp(h + 4, "wide", 4) || !memcmp(h + 4, "free", 4)) { strcpy(m->kind, "mp4"); e = mp4_open(m); }
    else if (!memcmp(h, asf, 4)) { strcpy(m->kind, "asf"); e = asf_open(m); }
    else {
        u64 at = 0;
        if (!memcmp(h, "ID3", 3)) at = 10 + ((u64)(h[6] & 127) << 21 | (u64)(h[7] & 127) << 14 | (u64)(h[8] & 127) << 7 | (h[9] & 127));
        rd(m, at, h, 4); Mp3Head k;
        if (h[0] == 0xff && (h[1] & 0xf6) == 0xf0) { strcpy(m->kind, "aac"); e = adts_open(m, at); }
        else if (at || mp3_head(h, 4, &k)) { strcpy(m->kind, "mp3"); e = mp3_open(m, at); }
    }
    for (int i = 0; i < m->ntrk; i++) {
        Track *t = &m->trk[i];
        m->dur = MAX(m->dur, t->dur);
        if (t->kind == TRK_VIDEO && t->n && !t->fps && t->dur > 0) t->fps = t->n * 1e7 / (double)(t->u[t->n - 1].dts + t->u[t->n - 1].dur - t->u[0].dts + 1);
    }
    if (e) { if (why) *why = e; media_free(m); return NULL; }
    return m;
}
void media_free(Media *m) { if (!m) return; for (int i = 0; i < m->ntrk; i++) { free(m->trk[i].u); free(m->trk[i].extra); } free(m->trk); m->src.close(&m->src); free(m); }
u32 track_find(const Track *t, i64 at, bool key) {
    u32 best = 0;
    for (u32 i = 0; i < t->n; i++) { if (t->u[i].dts > at && i) break; if (t->u[i].pts <= at + 5 && (!key || t->u[i].key)) best = i; }
    return best;
}

// ======== giải mã một luồng ========

struct Dec {
    Media *m; const Track *t; u32 next; u8 *buf; u32 cap; i64 from;
    H264 *h; Aac *aac; Mp3 *mp3; float *pcm; int pcm_cap; bool drain; void *hw; bool use_hw;
};
static u8 *unit_load(Dec *d, const Unit *u) {
    if (d->cap < u->size + 64) { free(d->buf); d->cap = u->size + u->size / 2 + 4096; d->buf = malloc(d->cap); if (!d->buf) { d->cap = 0; return NULL; } }
    const u32 n = rd(d->m, u->off, d->buf, u->size);
    memset(d->buf + n, 0, 64);
    return d->buf;
}
Dec *dec_open(Media *m, int k, const char **why) {
    static __thread char msg[64];
    Dec *d = calloc(1, sizeof *d); const Track *t = &m->trk[k];
    if (!d) return NULL;
    d->m = m; d->t = t; d->from = INT64_MIN;
    const char *e = NULL;
    if (t->codec == CC4('H','2','6','4')) {
        if (vigil_hw_video && vigil_hw_video(0, &d->hw, t->extra, t->extra_n, NULL, NULL)) d->use_hw = true;
        d->h = h264_new(); if (d->h && t->extra_n) h264_config(d->h, t->extra, t->extra_n); if (d->h) e = h264_error(d->h);
    } else if (t->codec == CC4('A','A','C',' ')) { d->aac = t->extra_n ? aac_new(t->extra, t->extra_n) : aac_new_plain(t->rate, t->ch); if (!d->aac) e = "AAC kiểu lạ (chỉ có AAC-LC)"; }
    else if (t->codec == CC4('M','P','3',' ')) d->mp3 = mp3_new();
    else if (t->codec != CC4('P','C','M',' ') && t->codec != CC4('F','L','T',' ') && t->codec != CC4('I','M','A',' ') && t->codec != CC4('M','S','A','D')) { char c[5] = { 0 }; for (int i = 0; i < 4; i++) { const u8 b = (u8)(t->codec >> (i * 8)); c[i] = b >= 32 && b < 127 ? (char)b : '?'; } snprintf(msg, sizeof msg, "codec %s: chưa giải mã được", c); e = msg; }
    if (d->aac) { m->trk[k].ch = aac_channels(d->aac); m->trk[k].rate = aac_rate(d->aac); } // tệp ghi một đằng, luồng một nẻo: tin luồng
    if (e || (!d->h && t->kind == TRK_VIDEO)) { if (why) *why = e ? e : "hết bộ nhớ"; dec_free(d); return NULL; }
    if (t->kind == TRK_AUDIO) { d->pcm_cap = MAX(8192, MAX(t->per_block, t->rate / 10)) * 8; d->pcm = malloc((size_t)d->pcm_cap * sizeof(float)); if (!d->pcm) { dec_free(d); return NULL; } }
    return d;
}
void dec_free(Dec *d) { if (!d) return; if (d->use_hw) vigil_hw_video(4, &d->hw, NULL, 0, NULL, NULL); h264_free(d->h); aac_free(d->aac); mp3_free(d->mp3); free(d->buf); free(d->pcm); free(d); }
void dec_seek(Dec *d, i64 at) {
    d->drain = false; d->from = at;
    if (d->use_hw) vigil_hw_video(3, &d->hw, NULL, 0, NULL, NULL);
    if (d->h) { h264_reset(d->h); d->next = track_find(d->t, at, true); return; }
    d->next = track_find(d->t, at, false);
    if (d->aac) aac_reset(d->aac);
    if (d->mp3) mp3_reset(d->mp3);
    if ((d->aac || d->mp3) && d->next) d->next -= MIN(d->next, d->mp3 ? 3u : 1u); // lấy đà cho phần chồng của khung trước
}
bool dec_video(Dec *d, VidFrame *f, i64 *dur) {
    for (;;) {
        if (d->use_hw ? vigil_hw_video(2, &d->hw, NULL, d->drain, &f->pts, f) : h264_get(d->h, f, d->drain)) {
            const i64 k = d->t->fps > 0 ? (i64)(1e7 / d->t->fps + 0.5) : 333333;
            if (dur) *dur = k;
            if (d->from != INT64_MIN && f->pts + k <= d->from) continue; // tua: bỏ ảnh trước mốc
            return true;
        }
        if (d->drain) return false;
        if (d->next >= d->t->n) { d->drain = true; continue; }
        const Unit *u = &d->t->u[d->next++]; const u8 *p = unit_load(d, u);
        if (!p) return false;
        if (d->use_hw) { i64 t = u->pts; vigil_hw_video(1, &d->hw, p, u->size, &t, NULL); } else h264_send(d->h, p, u->size, u->pts);
    }
}
int dec_audio(Dec *d, const float **pcm, i64 *pts) {
    const Track *t = d->t;
    while (d->next < t->n) {
        const Unit *u = &t->u[d->next++]; const u8 *p = unit_load(d, u); int n = 0;
        if (!p) return 0;
        if (d->aac) n = aac_decode(d->aac, p, u->size, d->pcm);
        else if (d->mp3) {
            Mp3Head h; n = mp3_decode(d->mp3, p, u->size, d->pcm);
            if (n > 0 && mp3_head(p, u->size, &h) && h.ch != t->ch) { // tệp đổi số kênh giữa chừng: giữ số kênh đã khai
                float *q = d->pcm; if (t->ch == 1) for (int i = 0; i < n; i++) q[i] = (q[i * 2] + q[i * 2 + 1]) * 0.5f; else if (t->ch == 2) for (int i = n; i-- > 0;) q[i * 2] = q[i * 2 + 1] = q[i]; else n = 0;
            }
        }
        else if (t->codec == CC4('I','M','A',' ')) n = ima_block(p, u->size, t->ch, MIN(t->per_block, d->pcm_cap / t->ch), d->pcm);
        else if (t->codec == CC4('M','S','A','D')) { i16 co[64]; const u32 k = MIN(t->extra_n / 4, 32); for (u32 i = 0; i < k * 2; i++) co[i] = (i16)l16(t->extra + i * 2); n = msadpcm_block(p, u->size, t->ch, MIN(t->per_block, d->pcm_cap / t->ch), co, (int)k, d->pcm); }
        else {
            const int by = MAX(t->bits / 8, 1), total = MIN((int)(u->size / (u32)by), d->pcm_cap); n = total / t->ch;
            for (int i = 0; i < n * t->ch; i++) { const u8 *q = p + i * by; float v; if (t->codec == CC4('F','L','T',' ')) { if (by == 8) { double w; memcpy(&w, q, 8); v = (float)w; } else memcpy(&v, q, MIN(by, 4)); } else v = by == 1 ? (float)(q[0] - 128) / 128 : by == 2 ? (float)(i16)l16(q) / 32768 : by == 3 ? (float)(i32)(l16(q) << 8 | (u32)q[2] << 24) / 2147483648.f : (float)(i32)l32(q) / 2147483648.f; d->pcm[i] = v; }
        }
        if (n <= 0) continue;
        if (d->from != INT64_MIN) { // tua: cắt phần trước mốc
            const int rate = t->rate; const i64 cut = (d->from - u->pts) * rate / 10000000;
            if (cut >= n) continue;
            const int ch = t->ch;
            d->from = INT64_MIN;
            if (cut > 0) { *pcm = d->pcm + cut * ch; *pts = u->pts + cut * 10000000 / rate; return n - (int)cut; }
        }
        *pcm = d->pcm; *pts = u->pts;
        return n;
    }
    return 0;
}

// ======== ADPCM ========

static const i16 ima_step[89] = { 7,8,9,10,11,12,13,14,16,17,19,21,23,25,28,31,34,37,41,45,50,55,60,66,73,80,88,97,107,118,130,143,157,173,190,209,230,253,279,307,337,371,408,449,494,544,598,658,724,796,876,963,1060,1166,1282,1411,1552,1707,1878,2066,2272,2499,2749,3024,3327,3660,4026,4428,4871,5358,5894,6484,7132,7845,8630,9493,10442,11487,12635,13899,15289,16818,18500,20350,22385,24623,27086,29794,32767 };
static int ima_next(int *pr, int *ix, int c) {
    static const i8 adj[8] = { -1, -1, -1, -1, 2, 4, 6, 8 };
    const int s = ima_step[*ix]; int d = s >> 3;
    if (c & 1) d += s >> 2;
    if (c & 2) d += s >> 1;
    if (c & 4) d += s;
    *pr += c & 8 ? -d : d; *pr = *pr < -32768 ? -32768 : *pr > 32767 ? 32767 : *pr;
    *ix += adj[c & 7]; *ix = *ix < 0 ? 0 : *ix > 88 ? 88 : *ix;
    return *pr;
}
int ima_block(const u8 *d, size_t n, int ch, int per, float *out) {
    int pr[8], ix[8];
    if (ch < 1 || ch > 8 || n < (size_t)ch * 4 || per < 1) return 0;
    for (int c = 0; c < ch; c++) { pr[c] = (i16)l16(d + c * 4); ix[c] = MIN(d[c * 4 + 2], 88); out[c] = (float)pr[c] / 32768; }
    const u8 *p = d + ch * 4; size_t left = n - (size_t)ch * 4; int f = 1;
    while (left >= (size_t)ch * 4 && f < per) {
        for (int c = 0; c < ch; c++) for (int i = 0; i < 8; i++) { const int v = ima_next(&pr[c], &ix[c], p[c * 4 + (i >> 1)] >> (i & 1 ? 4 : 0) & 15); if (f + i < per) out[(f + i) * ch + c] = (float)v / 32768; }
        p += ch * 4; left -= (size_t)ch * 4; f += 8;
    }
    return MIN(f, per);
}
int msadpcm_block(const u8 *d, size_t n, int ch, int per, const i16 *co, int nco, float *out) {
    static const i16 def[14] = { 256, 0, 512, -256, 0, 0, 192, 64, 240, 0, 460, -208, 392, -232 }, ada[16] = { 230, 230, 230, 230, 307, 409, 512, 614, 768, 614, 512, 409, 307, 230, 230, 230 };
    int a[2], b[2], dl[2], s1[2], s2[2];
    if (ch < 1 || ch > 2 || n < (size_t)ch * 7 || per < 2) return 0;
    if (nco < 1) { co = def; nco = 7; }
    for (int c = 0; c < ch; c++) { const int k = MIN(d[c], nco - 1); a[c] = co[k * 2]; b[c] = co[k * 2 + 1]; dl[c] = (i16)l16(d + ch + c * 2); s1[c] = (i16)l16(d + ch * 3 + c * 2); s2[c] = (i16)l16(d + ch * 5 + c * 2); out[c] = (float)s2[c] / 32768; out[ch + c] = (float)s1[c] / 32768; }
    int k = 2 * ch; const int end = per * ch;
    for (size_t i = (size_t)ch * 7; i < n; i++) for (int h = 4; h >= 0 && k < end; h -= 4, k++) {
        const int c = k % ch, x = d[i] >> h & 15; int v = ((s1[c] * a[c] + s2[c] * b[c]) >> 8) + (x & 8 ? x - 16 : x) * dl[c];
        v = v < -32768 ? -32768 : v > 32767 ? 32767 : v;
        s2[c] = s1[c]; s1[c] = v; dl[c] = (int)((i64)ada[x] * dl[c] >> 8); if (dl[c] < 16) dl[c] = 16; if (dl[c] > 1 << 24) dl[c] = 1 << 24;
        out[k] = (float)v / 32768;
    }
    return k / ch;
}
