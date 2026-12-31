// Tài nguyên hình của EXE: giải nén DEFLATE, đọc PNG, biểu tượng, con trỏ, ảnh; và các biểu tượng, con trỏ chuẩn do engine tự vẽ. nt_gui.c gộp tệp này vào.
#ifdef GUI_IMG
#include "nt_anh.h"

// ==== DEFLATE (RFC 1951) ====
typedef struct { const u8 *p, *end; u64 bits; int n; bool bad; } BitIn;
static u32 bits_in(BitIn *b, int k) { while (b->n < k) { if (b->p >= b->end) { b->bad = true; return 0; } b->bits |= (u64)*b->p++ << b->n; b->n += 8; } const u32 v = (u32)(b->bits & ((1ull << k) - 1)); b->bits >>= k; b->n -= k; return v; }
typedef struct { u16 count[16], sym[320]; } Huff;
static bool huff_make(Huff *h, const u8 *len, int n) {
    u16 at[16] = { 0 }; int left = 1;
    memset(h->count, 0, sizeof(h->count));
    for (int i = 0; i < n; i++) h->count[len[i]]++;
    h->count[0] = 0;
    for (int i = 1; i < 16; i++) { left = left * 2 - h->count[i]; if (left < 0) return false; if (i < 15) at[i + 1] = (u16)(at[i] + h->count[i]); }
    for (int i = 0; i < n; i++) if (len[i]) h->sym[at[len[i]]++] = (u16)i;
    return true;
}
static int huff_get(BitIn *b, const Huff *h) {
    int code = 0, first = 0, at = 0;
    for (int i = 1; i < 16; i++) { code |= (int)bits_in(b, 1); if (b->bad) return -1; const int c = h->count[i]; if (code - c < first) return h->sym[at + code - first]; at += c; first = (first + c) << 1; code <<= 1; }
    return -1;
}
u8 *gui_inflate(const u8 *src, u64 n, u64 limit, u64 *out_n) { // DEFLATE trần; NULL nếu hỏng. limit: cỡ tối đa của kết quả
    static const u16 len_base[29] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 }, dist_base[30] = { 1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577 };
    static const u8 len_more[29] = { [8] = 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 }, order[19] = { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };
    BitIn b = { src, src + n, 0, 0, false }; u64 cap = MIN(limit, n * 4 + 1024), at = 0; u8 *o = malloc(cap); bool last = false, ok = o != NULL;
#define ROOM(k) do { if (at + (k) > cap) { cap = MIN(MAX(cap * 2, at + (k)), limit); u8 *q = at + (k) <= cap ? realloc(o, cap) : NULL; if (!q) { ok = false; break; } o = q; } } while (0)
    while (ok && !last) {
        last = bits_in(&b, 1); const u32 kind = bits_in(&b, 2); Huff lit, dist;
        if (b.bad || kind == 3) { ok = false; break; }
        if (!kind) {
            bits_in(&b, b.n & 7);
            const u32 len = bits_in(&b, 16), inv = bits_in(&b, 16);
            if (b.bad || (len ^ inv) != 0xffff) { ok = false; break; }
            ROOM(len);
            for (u32 i = 0; ok && i < len; i++) { o[at++] = (u8)bits_in(&b, 8); if (b.bad) ok = false; }
            continue;
        }
        u8 len[320] = { 0 };
        if (kind == 1) { for (int i = 0; i < 288; i++) len[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8; huff_make(&lit, len, 288); for (int i = 0; i < 30; i++) len[i] = 5; huff_make(&dist, len, 30); }
        else {
            const int nl = (int)bits_in(&b, 5) + 257, nd = (int)bits_in(&b, 5) + 1, nc = (int)bits_in(&b, 4) + 4; u8 cl[19] = { 0 }; Huff h;
            for (int i = 0; i < nc; i++) cl[order[i]] = (u8)bits_in(&b, 3);
            if (b.bad || nl > 286 || nd > 30 || !huff_make(&h, cl, 19)) { ok = false; break; }
            for (int i = 0; ok && i < nl + nd;) {
                const int s = huff_get(&b, &h); int rep = 1; u8 v = (u8)s;
                if (s < 0) ok = false;
                else if (s == 16) { if (!i) ok = false; else v = len[i - 1], rep = 3 + (int)bits_in(&b, 2); }
                else if (s == 17) v = 0, rep = 3 + (int)bits_in(&b, 3);
                else if (s == 18) v = 0, rep = 11 + (int)bits_in(&b, 7);
                if (i + rep > nl + nd) ok = false;
                while (ok && rep--) len[i++] = v;
            }
            if (!ok || !huff_make(&lit, len, nl) || !huff_make(&dist, len + nl, nd)) { ok = false; break; }
        }
        for (;;) {
            const int s = huff_get(&b, &lit);
            if (s < 0 || s > 285) { ok = false; break; }
            if (s == 256) break;
            if (s < 256) { ROOM(1); if (!ok) break; o[at++] = (u8)s; continue; }
            const u32 l = len_base[s - 257] + bits_in(&b, len_more[s - 257]); const int d = huff_get(&b, &dist);
            if (d < 0 || d > 29) { ok = false; break; }
            const u64 back = dist_base[d] + bits_in(&b, d < 4 ? 0 : (d - 2) / 2);
            if (b.bad || back > at) { ok = false; break; }
            ROOM(l);
            if (!ok) break;
            for (u32 i = 0; i < l; i++, at++) o[at] = o[at - back];
        }
    }
#undef ROOM
    if (!ok) { free(o); return NULL; }
    *out_n = at;
    return o;
}

// ==== PNG ====
static u32 be32(const u8 *p) { return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3]; }
static Surf *png_load(const u8 *p, u64 n, ImgRaw *info) { // info NULL: alpha nhân sẵn; không thì để nguyên và ghi thêm bảng màu, độ phân giải. Không kiểm CRC
    static const u8 sig[8] = { 0x89, 'P', 'N', 'G', 13, 10, 26, 10 };
    if (n < 45 || memcmp(p, sig, 8) || memcmp(p + 12, "IHDR", 4)) return NULL;
    const u32 w = be32(p + 16), h = be32(p + 20); const int depth = p[24], kind = p[25]; const bool lace = p[28]; static const u8 chans[7] = { 1, 0, 3, 1, 2, 0, 4 };
    if (!w || !h || w > 16384 || h > 16384 || (u64)w * h > 1u << 26 || kind > 6 || !chans[kind] || !(depth == 1 || depth == 2 || depth == 4 || depth == 8 || depth == 16) || (kind == 3 && depth == 16) || (kind != 0 && kind != 3 && depth < 8) || p[28] > 1) return NULL;
    u32 pal[256]; int key[3] = { -1, -1, -1 }; u8 *z = malloc(n); u64 zn = 0;
    for (int i = 0; i < 256; i++) pal[i] = 0xff000000;
    for (u64 at = 8; z && at + 12 <= n;) {
        const u32 len = be32(p + at); const u8 *t = p + at + 4, *d = t + 4;
        if (len > n - at - 12) break;
        if (!memcmp(t, "PLTE", 4)) for (u32 i = 0; i < len / 3 && i < 256; i++) pal[i] = (pal[i] & 0xff000000) | (u32)d[i * 3] << 16 | (u32)d[i * 3 + 1] << 8 | d[i * 3 + 2];
        else if (!memcmp(t, "tRNS", 4)) { if (kind == 3) for (u32 i = 0; i < len && i < 256; i++) pal[i] = (pal[i] & 0xffffff) | (u32)d[i] << 24; else if (kind == 0 && len >= 2) key[0] = d[0] << 8 | d[1]; else if (kind == 2 && len >= 6) for (int i = 0; i < 3; i++) key[i] = d[i * 2] << 8 | d[i * 2 + 1]; }
        else if (!memcmp(t, "IDAT", 4)) memcpy(z + zn, d, len), zn += len;
        else if (info && !memcmp(t, "pHYs", 4) && len >= 9 && d[8] == 1) info->dpix = be32(d) * 0.0254, info->dpiy = be32(d + 4) * 0.0254;
        else if (!memcmp(t, "IEND", 4)) break;
        at += (u64)len + 12;
    }
    const int ch = chans[kind], bpp = MAX(ch * depth / 8, 1); const u64 full = ((u64)w * (u64)(ch * depth) + 7) / 8 + 1; u64 got = 0;
    u8 *raw = z && zn > 6 ? gui_inflate(z + 2, zn - 2, (full + 8) * (h + 8ull) * 2, &got) : NULL; Surf *o = raw ? surf_new((int)w, (int)h) : NULL;
    free(z);
    static const u8 x0[7] = { 0, 4, 0, 2, 0, 1, 0 }, y0[7] = { 0, 0, 4, 0, 2, 0, 1 }, xs[7] = { 8, 8, 4, 4, 2, 2, 1 }, ys[7] = { 8, 8, 8, 4, 4, 2, 2 };
    u8 *s = raw; bool ok = o != NULL;
    if (info && ok) { info->bpp = ch * depth; info->alpha = !(ch & 1) || key[0] >= 0; if (kind == 3) { info->ncol = 1 << depth; memcpy(info->pal, pal, sizeof pal); info->idx = calloc((size_t)w * h, 1); for (int i = 0; i < 256; i++) info->alpha |= pal[i] >> 24 != 255; } }
    for (int pass = 0; ok && pass < (lace ? 7 : 1); pass++) {
        const u32 sx = lace ? xs[pass] : 1, sy = lace ? ys[pass] : 1, ox = lace ? x0[pass] : 0, oy = lace ? y0[pass] : 0, pw = w > ox ? (w - ox + sx - 1) / sx : 0, ph = h > oy ? (h - oy + sy - 1) / sy : 0; const size_t row = ((size_t)pw * (size_t)(ch * depth) + 7) / 8; const u8 *up = NULL;
        if (!pw) continue;
        for (u32 y = 0; y < ph; y++) {
            if ((u64)(s - raw) + row + 1 > got) { ok = y > 0 || pass > 0; pass = 7; break; } // tệp cụt: giữ phần đã đọc
            const int f = *s++;
            for (size_t i = 0; i < row; i++) {
                const int a = i >= (size_t)bpp ? s[i - (size_t)bpp] : 0, b = up ? up[i] : 0, c = up && i >= (size_t)bpp ? up[i - (size_t)bpp] : 0; int q = 0;
                if (f == 1) q = a; else if (f == 2) q = b; else if (f == 3) q = (a + b) / 2;
                else if (f == 4) { const int e = a + b - c, pa = abs(e - a), pb = abs(e - b), pc = abs(e - c); q = pa <= pb && pa <= pc ? a : pb <= pc ? b : c; }
                s[i] = (u8)(s[i] + q);
            }
            u32 *d = (u32 *)(void *)(o->top + (ptrdiff_t)(oy + y * sy) * o->pitch);
            for (u32 x = 0; x < pw; x++) {
                u32 v[4] = { 0, 0, 0, 0 };
                for (int k = 0; k < ch; k++) { const size_t i = (size_t)x * (size_t)ch + (size_t)k; v[k] = depth == 8 ? s[i] : depth == 16 ? (u32)s[i * 2] << 8 | s[i * 2 + 1] : s[i * (size_t)depth / 8] >> (8 - depth - (int)(i * (size_t)depth & 7)) & ((1u << depth) - 1); }
                u32 a = 255, r, g, b;
                if (kind == 3) { const u32 e = pal[v[0]]; a = e >> 24; r = e >> 16 & 255; g = e >> 8 & 255; b = e & 255; }
                else {
                    const u32 top = (1u << depth) - 1;
                    if (key[0] >= 0 && (int)v[0] == key[0] && (kind == 0 || ((int)v[1] == key[1] && (int)v[2] == key[2]))) a = 0; else if (!(ch & 1)) a = v[ch - 1] * 255 / top;
                    r = v[0] * 255 / top; g = ch >= 3 ? v[1] * 255 / top : r; b = ch >= 3 ? v[2] * 255 / top : r;
                }
                if (info && info->idx) info->idx[(size_t)(oy + y * sy) * w + ox + x * sx] = (u8)v[0];
                if (info) d[ox + x * sx] = a << 24 | r << 16 | g << 8 | b; else d[ox + x * sx] = a << 24 | (r * a + 127) / 255 << 16 | (g * a + 127) / 255 << 8 | (b * a + 127) / 255;
            }
            up = s; s += row;
        }
    }
    free(raw);
    if (!ok) { surf_unref(o); return NULL; }
    return o;
}
Surf *surf_from_png(const u8 *p, u64 n) { return png_load(p, n, NULL); } // 32 bit, alpha đã nhân sẵn

// ==== mục tài nguyên trong EXE ====
static bool res_entry(const u8 *root, u32 dir, u64 key, bool any, u32 *next) { // key < 65536 là số, không thì là chuỗi UTF-16
    const u16 *h = (const u16 *)(const void *)(root + dir), *k = (const u16 *)key;
    const u32 *e = (const u32 *)(const void *)(root + dir + 16);
    for (int i = 0; i < h[6] + h[7]; i++, e += 2) {
        bool ok = any;
        if (!ok && e[0] >> 31 && key >= 0x10000) {
            const u16 *s = (const u16 *)(const void *)(root + (e[0] & 0x7fffffff));
            ok = wlen(k) == s[0];
            for (int j = 0; ok && j < s[0]; j++) ok = wlow(s[1 + j]) == wlow(k[j]);
        } else if (!ok) ok = key < 0x10000 && e[0] == (u32)key;
        if (ok) { *next = e[1]; return true; }
    }
    return false;
}
extern bool wow_on; bool wow_resource(u64 inst, u32 type, u64 name, u32 *size, const u8 **out);
static const u8 *resource(u64 inst, u32 type, u64 name, u32 *size) {
    if (__builtin_expect(wow_on, 0)) { const u8 *w; if (wow_resource(inst & ~3ull, type, name, size, &w)) return w; } // EXE 32 bit
    Module *m = inst ? module_at(inst & ~3ull) : main_module;
    u32 bytes = 0, at = 0;
    const u8 *root = m && !m->builtin ? pe_dir(m, 2, &bytes) : NULL;
    if (!root || !res_entry(root, 0, type, false, &at) || !res_entry(root, at & 0x7fffffff, name, false, &at) || (at >> 31 && !res_entry(root, at & 0x7fffffff, 0, true, &at))) return NULL;
    const u32 *d = (const u32 *)(const void *)(root + at);
    *size = d[1];
    return (const u8 *)(m->base + d[0]);
}
static u64 res_name(u64 p, bool wide, u16 **tmp) { // "#123" là số
    *tmp = p < 0x10000 ? NULL : text_arg(p, wide);
    if (!*tmp) return p;
    if ((*tmp)[0] != '#') return (u64)*tmp;
    u64 v = 0;
    for (u16 *s = *tmp + 1; *s >= '0' && *s <= '9'; s++) v = v * 10 + *s - '0';
    return v;
}
const u8 *gui_resource(u64 inst, u32 type, u64 name, bool wide, u32 *size) { u16 *t; const u8 *p = resource(inst, type, res_name(name, wide, &t), size); free(t); return p; }

// ==== hình chuẩn, vẽ bằng khoảng cách tới đường gấp khúc ====
static void stroke(Surf *s, const float *p, int n, bool closed, float width, u32 fill, u32 line) { // toạ độ trong khung 32x32. closed: tô trong bằng fill rồi viền ngoài width bằng line; hở: chỉ là nét rộng width. n = 1: hình tròn (x, y, bán kính)
    const float k = (float)s->w / 32;
    for (int y = 0; y < s->h; y++) for (int x = 0; x < s->w; x++) {
        const float X = ((float)x + .5f) / k, Y = ((float)y + .5f) / k; float d = 1e9f; bool in = false;
        if (n == 1) d = hypotf(X - p[0], Y - p[1]) - p[2];
        else for (int i = closed ? 0 : 1, j = closed ? n - 1 : 0; i < n; j = i++) {
            const float ax = p[j * 2], ay = p[j * 2 + 1], bx = p[i * 2], by = p[i * 2 + 1], ex = bx - ax, ey = by - ay, len = ex * ex + ey * ey, t = len > 0 ? fminf(fmaxf(((X - ax) * ex + (Y - ay) * ey) / len, 0), 1) : 0;
            d = fminf(d, hypotf(X - ax - t * ex, Y - ay - t * ey));
            if (closed && (ay > Y) != (by > Y) && X < ax + (Y - ay) * ex / ey) in = !in;
        }
        if (n > 1 && closed && in) d = -d;
        u32 *o = (u32 *)(void *)(s->top + (ptrdiff_t)y * s->pitch) + x;
        for (int layer = 0; layer < 2; layer++) {
            const u32 c = layer ? fill : line; const float lim = !closed ? width / 2 : layer ? 0 : width, m = fminf(fmaxf((lim - d) * k + .5f, 0), 1);
            if ((!closed && layer) || (closed && !layer && width <= 0) || m <= 0) continue;
            const u32 a = (u32)(m * (float)(c >> 24) + .5f); u32 v = 0;
            for (int q = 0; q < 24; q += 8) v |= MIN(((c >> q & 255) * a + (*o >> q & 255) * (255 - a) + 127) / 255, 255u) << q;
            *o = v | MIN(a + ((*o >> 24) * (255 - a) + 127) / 255, 255u) << 24;
        }
    }
}
#define POLY(s, closed, w, fill, line, ...) stroke(s, (const float[]){ __VA_ARGS__ }, (int)(sizeof((const float[]){ __VA_ARGS__ }) / sizeof(float) / 2), closed, w, fill, line)
#define DISC(s, w, fill, line, ...) stroke(s, (const float[]){ __VA_ARGS__ }, 1, true, w, fill, line)
enum { INK = 0xff000000u, PAPER = 0xffffffffu };
static Surf *icon_drawn(u32 id, int size) {
    Surf *s = surf_new(size, size);
    if (!s) return NULL;
    switch (id) {
    case 32513: DISC(s, 0, 0xffd13438, 0, 16, 16, 14.5f); POLY(s, false, 3, 0, PAPER, 10.5f, 10.5f, 21.5f, 21.5f); POLY(s, false, 3, 0, PAPER, 21.5f, 10.5f, 10.5f, 21.5f); break; // lỗi
    case 32514: DISC(s, 0, 0xff0078d7, 0, 16, 16, 14.5f); POLY(s, false, 3, 0, PAPER, 11.5f, 12, 12.3f, 9.7f, 14, 8.3f, 16.2f, 7.9f, 18.5f, 8.5f, 20, 10, 20.5f, 12, 19.7f, 14, 17.5f, 15.7f, 16.2f, 17.2f, 16, 19.3f); DISC(s, 0, PAPER, 0, 16, 23.6f, 1.9f); break; // hỏi
    case 32515: POLY(s, true, 1.5f, 0xfffcc419, 0xffb8860b, 16, 3.5f, 29.5f, 28, 2.5f, 28); POLY(s, false, 3, 0, INK, 16, 12, 16, 19.5f); DISC(s, 0, INK, 0, 16, 24, 1.8f); break; // cảnh báo
    case 32516: DISC(s, 0, 0xff0078d7, 0, 16, 16, 14.5f); DISC(s, 0, PAPER, 0, 16, 9, 2); POLY(s, false, 3.2f, 0, PAPER, 16, 14.5f, 16, 23.5f); break; // thông tin
    case 32518: POLY(s, true, 1, 0xff0078d7, 0xff004578, 16, 2, 28, 6, 27.5f, 15, 24, 23, 16, 30, 8, 23, 4.5f, 15, 4, 6); POLY(s, true, 0, 0xfffcc419, 0, 16, 2, 28, 6, 27.5f, 15.5f, 16, 15.5f); POLY(s, true, 0, 0xfffcc419, 0, 4.4f, 15.5f, 16, 15.5f, 16, 30, 8, 23); break; // khiên
    default: POLY(s, true, 1, 0xfffafafa, 0xff505050, 3, 6, 29, 6, 29, 26, 3, 26); POLY(s, true, 0, 0xff0078d7, 0, 3, 6, 29, 6, 29, 11, 3, 11); break; // cửa sổ trống
    }
    return s;
}
static Surf *cursor_drawn(u32 id, Pt *hot) {
    Surf *s = surf_new(32, 32); *hot = (Pt){ 15, 15 };
    if (!s) return NULL;
#define ARROW(x, y) POLY(s, true, 1, PAPER, INK, x + 1.f, y + 1.5f, x + 1.f, y + 16.f, x + 4.4f, y + 12.8f, x + 6.9f, y + 18.4f, x + 9.f, y + 17.5f, x + 6.6f, y + 12.f, x + 11.3f, y + 12.f)
#define DOUBLE(ax, ay, bx, by, ...) do { POLY(s, false, 4, 0, PAPER, ax, ay, bx, by); POLY(s, true, 1, INK, PAPER, __VA_ARGS__); POLY(s, false, 1.6f, 0, INK, ax, ay, bx, by); } while (0)
    switch (id) {
    case 32513: POLY(s, false, 3, 0, PAPER, 15.5f, 7, 15.5f, 24); POLY(s, false, 3, 0, PAPER, 12, 6.5f, 19, 6.5f); POLY(s, false, 3, 0, PAPER, 12, 24.5f, 19, 24.5f); POLY(s, false, 1, 0, INK, 15.5f, 7, 15.5f, 24); POLY(s, false, 1, 0, INK, 12.5f, 6.5f, 18.5f, 6.5f); POLY(s, false, 1, 0, INK, 12.5f, 24.5f, 18.5f, 24.5f); break;
    case 32514: DISC(s, 0, 0xff0078d7, 0, 16, 16, 10); DISC(s, 0, 0xffcfe6fa, 0, 16, 16, 7); POLY(s, false, 3, 0, 0xff0078d7, 16, 16, 16, 7); break;
    case 32515: POLY(s, false, 3, 0, PAPER, 15.5f, 4, 15.5f, 27); POLY(s, false, 3, 0, PAPER, 4, 15.5f, 27, 15.5f); POLY(s, false, 1, 0, INK, 15.5f, 4, 15.5f, 27); POLY(s, false, 1, 0, INK, 4, 15.5f, 27, 15.5f); break;
    case 32516: *hot = (Pt){ 15, 4 }; POLY(s, true, 1, PAPER, INK, 15.5f, 5, 21, 12, 17.5f, 12, 17.5f, 25, 13.5f, 25, 13.5f, 12, 10, 12); break;
    case 32642: DOUBLE(11, 11, 20, 20, 8, 8, 14, 8, 8, 14); POLY(s, true, 0, INK, 0, 23, 23, 17, 23, 23, 17); break;
    case 32643: DOUBLE(20, 11, 11, 20, 23, 8, 23, 14, 17, 8); POLY(s, true, 0, INK, 0, 8, 23, 8, 17, 14, 23); break;
    case 32644: DOUBLE(9, 15.5f, 22, 15.5f, 5, 15.5f, 10, 11, 10, 20); POLY(s, true, 1, INK, PAPER, 26, 15.5f, 21, 11, 21, 20); POLY(s, false, 1.6f, 0, INK, 9, 15.5f, 22, 15.5f); break;
    case 32645: DOUBLE(15.5f, 9, 15.5f, 22, 15.5f, 5, 11, 10, 20, 10); POLY(s, true, 1, INK, PAPER, 15.5f, 26, 11, 21, 20, 21); POLY(s, false, 1.6f, 0, INK, 15.5f, 9, 15.5f, 22); break;
    case 32646: POLY(s, false, 4, 0, PAPER, 15.5f, 7, 15.5f, 24); POLY(s, false, 4, 0, PAPER, 7, 15.5f, 24, 15.5f); POLY(s, true, 1, INK, PAPER, 15.5f, 4, 12, 8.5f, 19, 8.5f); POLY(s, true, 1, INK, PAPER, 15.5f, 27, 12, 22.5f, 19, 22.5f); POLY(s, true, 1, INK, PAPER, 4, 15.5f, 8.5f, 12, 8.5f, 19); POLY(s, true, 1, INK, PAPER, 27, 15.5f, 22.5f, 12, 22.5f, 19); POLY(s, false, 1.6f, 0, INK, 15.5f, 7, 15.5f, 24); POLY(s, false, 1.6f, 0, INK, 7, 15.5f, 24, 15.5f); break;
    case 32648: DISC(s, 0, 0xffd13438, 0, 16, 16, 10); DISC(s, 0, PAPER, 0, 16, 16, 7); POLY(s, false, 3, 0, 0xffd13438, 11, 11, 21, 21); break;
    case 32649: *hot = (Pt){ 11, 5 }; POLY(s, true, 1, PAPER, INK, 10.5f, 6, 12.5f, 6, 12.8f, 13, 15, 12.8f, 16.5f, 13.6f, 18.5f, 13.5f, 20, 14.5f, 21.5f, 14.5f, 22.5f, 16, 22.5f, 20, 20.5f, 25.5f, 12.5f, 25.5f, 7, 18.5f, 7.5f, 16.8f, 10, 17.5f); break;
    case 32650: *hot = (Pt){ 0, 0 }; ARROW(0, 0); DISC(s, 0, 0xff0078d7, 0, 21, 11, 6); DISC(s, 0, 0xffcfe6fa, 0, 21, 11, 4); break;
    case 32651: *hot = (Pt){ 0, 0 }; ARROW(0, 0); POLY(s, false, 2, 0, 0xff0078d7, 17, 8, 18, 5.8f, 20.5f, 5, 23, 6, 23.7f, 8, 22.7f, 10, 21, 11.3f, 20.5f, 13.5f); DISC(s, 0, 0xff0078d7, 0, 20.5f, 17, 1.4f); break;
    default: *hot = (Pt){ 0, 0 }; ARROW(0, 0); break;
    }
    return s;
}

// ==== biểu tượng và con trỏ ====
typedef struct { Surf *s; Pt hot; bool cursor, mono; } Icon; // mono: dựng từ hai mặt nạ 1 bit, không có ảnh màu
static Icon icons[4096], std_icons[2][256]; static u32 icon_n;
enum { ICON_BASE = 0x40000 };
static u64 icon_add(Surf *s, Pt hot, bool cur) {
    if (!s) return 0;
    gui_lock();
    u32 k = 0;
    while (k < icon_n && icons[k].s) k++;
    if (k < 4096) { icons[k] = (Icon){ s, hot, cur, false }; icon_n = MAX(icon_n, k + 1); } else surf_unref(s);
    gui_unlock();
    return k < 4096 ? ICON_BASE + k * 4 : 0;
}
static Icon *icon_get(u64 h) { // giữ khoá khi dùng kết quả
    const u32 k = ((u32)h - ICON_BASE) / 4;
    if (h >= ICON_BASE && h < ICON_BASE + 4096 * 4) return k < icon_n && icons[k].s ? &icons[k] : NULL;
    const bool cur = h >= STD_CURSOR; const u32 id = (u32)h - (cur ? STD_CURSOR : STD_ICON);
    if (h < STD_ICON || id < 32512 || id >= 32768) return NULL;
    Icon *i = &std_icons[cur][id - 32512];
    if (!i->s) { i->cursor = cur; i->s = cur ? cursor_drawn(id, &i->hot) : icon_drawn(id, 32); if (!cur) i->hot = (Pt){ 16, 16 }; }
    return i->s ? i : NULL;
}
bool icon_known(u64 h);                              // nt_user.c hỏi, đang giữ khoá
bool icon_known(u64 h) { return icon_get(h) != NULL; }
static u16 rd16(const u8 *p) { u16 v; memcpy(&v, p, 2); return v; }
static u32 rd32(const u8 *p) { u32 v; memcpy(&v, p, 4); return v; }
static u64 icon_bits(const u8 *p, u32 n, bool cur) {
    Pt hot = { 0, 0 };
    if (!p) return 0;
    if (cur && n > 4) hot = (Pt){ rd16(p), rd16(p + 2) }, p += 4, n -= 4;
    if (n > 40 && rd32(p) == 40) return icon_add(surf_from_dib(p, n, true), hot, cur);
    return icon_add(surf_from_png(p, n), hot, cur);
}
static u32 icon_pick(const u8 *g, u32 n, int want, bool cur) { // mục gần cỡ mong muốn nhất trong nhóm; thà thu nhỏ còn hơn phóng to
    u32 best = 0; int score = 1 << 30;
    for (u32 i = 0; g && i < rd16(g + 4) && 6 + (i + 1) * 14 <= n; i++) {
        const u8 *e = g + 6 + i * 14; const int w = cur ? rd16(e) : e[0] ? e[0] : 256, d = w - want, s = (d < 0 ? -d * 2 : d) * 64 - rd16(e + 6);
        if (s < score) score = s, best = rd16(e + 12);
    }
    return best;
}
static u64 icon_group(u64 inst, u64 name, int want, bool cur) {
    u32 n = 0; const u8 *g = resource(inst, cur ? 12 : 14, name, &n); const u32 id = icon_pick(g, n, want, cur); const u8 *p = id ? resource(inst, cur ? 1 : 3, id, &n) : NULL;
    return p ? icon_bits(p, n, cur) : 0;
}
bool guest_range_ok(const void *p, size_t bytes, bool write); // nt_core.c
static bool has_resources(u64 inst) { const u8 *b = (const u8 *)(inst & ~3ull); if (!guest_range_ok(b, 0x400, false) || rd16(b) != 0x5a4d || rd32(b + 0x3c) > 0x2f0) return false; const u8 *o = b + rd32(b + 0x3c) + 24; return rd32(o + (rd16(o) == 0x20b ? 112 : 96) + 16) != 0; }
static bool std_known(u64 id, bool cur) { return id >= 32512 && (id <= (cur ? 32516u : 32518u) || (cur && ((id >= 32631 && id <= 32651) || id == 32671 || id == 32672))); }
static u64 std_image(u64 id, bool cur) { return (cur ? STD_CURSOR : STD_ICON) + id; }
static struct { u64 inst, name; u16 *text; bool cur; u64 h; } shared[256]; static int shared_n; // LoadIcon, LoadCursor trả cùng một hình cho cùng một tên
static u64 load_icon(Cpu *c, u64 inst, u64 name, bool wide, bool cur) {
    u16 *t; const u64 n = res_name(name, wide, &t);
    if (!inst && n < 0x10000) { free(t); if (std_known(n, cur)) return std_image(n, cur); if (c) set_err(c, 1814); return 0; }
    u32 size; const bool there = inst && resource(inst, cur ? 12 : 14, n, &size);
    u64 h = 0;
    gui_lock();
    for (int i = 0; i < shared_n && !h; i++) if (shared[i].inst == inst && shared[i].cur == cur && (n < 0x10000 ? shared[i].name == n : shared[i].text && wsame(shared[i].text, (const u16 *)n))) h = shared[i].h;
    if (!h && (h = icon_group(inst, n, 32, cur)) && shared_n < 256) shared[shared_n].inst = inst, shared[shared_n].name = n < 0x10000 ? n : 1ull << 40, shared[shared_n].text = n < 0x10000 ? NULL : wdup((const u16 *)n), shared[shared_n].cur = cur, shared[shared_n++].h = h;
    gui_unlock();
    free(t);
    if (!h && !there) { if (c) set_err(c, has_resources(inst) ? 1814 : 1812); return 0; } // không có tên này, hay module không có tài nguyên
    return h ? h : std_image(32512, cur); // có mà không đọc được thì dùng hình chung, để chương trình đi tiếp
}
API(user32_LoadIconA) { return load_icon(c, arg(c, 0), arg(c, 1), false, false); }
API(user32_LoadIconW) { return load_icon(c, arg(c, 0), arg(c, 1), true, false); }
API(user32_LoadCursorA) { return load_icon(c, arg(c, 0), arg(c, 1), false, true); }
API(user32_LoadCursorW) { return load_icon(c, arg(c, 0), arg(c, 1), true, true); }
u64 gui_load_icon(u64 inst, u64 name) { u32 n; return resource(inst, 14, name, &n) ? load_icon(NULL, inst, name, true, false) : 0; }
u64 gui_load_bitmap(u64 inst, u64 name) { u32 n = 0; const u8 *p = resource(inst, 2, name, &n); return p ? gdi_bitmap_from_dib(p, n) : 0; }
void gui_icon_size(u64 h, int *cx, int *cy) { gui_lock(); const Icon *i = icon_get(h); *cx = i ? i->s->w : 0; *cy = i ? i->s->h : 0; gui_unlock(); }
void gui_icon_draw(u64 dc, u64 h, Rect to) { gui_lock(); const Icon *i = icon_get(h); if (i) gdi_draw_surf(dc, i->s, to, true); gui_unlock(); }
const Surf *gui_cursor_pic(u64 h, Pt *hot) { const Icon *i = icon_get(h); if (i) *hot = i->hot; return i ? i->s : NULL; } // giữ khoá
Surf *gui_icon_surf(u64 h) { const Icon *i = icon_get(h); return i ? i->s : NULL; }
u64 gui_icon_from(Surf *s) { return s ? icon_add(s, (Pt){ s->w / 2, s->h / 2 }, false) : 0; }
static u8 *read_file(u64 name, bool wide, size_t *n) {
    char path[4096]; u16 *w = text_arg(name, wide); char *a = w2adup(w);
    FILE *f = a && path_host(a, path, sizeof(path)) ? fopen(path, "rb") : NULL;
    u8 *b = NULL; long len = 0;
    free(w); free(a);
    *n = 0;
    if (!f) return NULL;
    if (!fseek(f, 0, SEEK_END)) len = ftell(f);
    rewind(f);
    if (len > 0 && len < 1 << 28 && (b = malloc((size_t)len))) *n = fread(b, 1, (size_t)len, f);
    fclose(f);
    return b;
}
static u64 icon_file(const u8 *b, size_t n, int want, bool cur) { // .ico, .cur
    u32 at = 0, len = 0; int score = 1 << 30; Pt hot = { 0, 0 };
    for (u32 i = 0; n > 22 && i < rd16(b + 4) && 6 + (i + 1) * 16 <= n; i++) {
        const u8 *e = b + 6 + i * 16; const int w = e[0] ? e[0] : 256, d = w - want, s = (d < 0 ? -d * 2 : d) * 64 - (rd16(b + 2) == 1 ? rd16(e + 6) : 0);
        if (s < score && rd32(e + 12) < n && rd32(e + 8) <= n - rd32(e + 12)) score = s, at = rd32(e + 12), len = rd32(e + 8), hot = (Pt){ rd16(e + 4), rd16(e + 6) };
    }
    u8 *p = at ? malloc(len) : NULL; // chép ra cho đúng căn lề
    if (!p) return 0;
    memcpy(p, b + at, len);
    const u64 h = icon_bits(p, len, false);
    free(p);
    if (h && cur) { gui_lock(); Icon *i = icon_get(h); if (i) i->cursor = true, i->hot = hot; gui_unlock(); }
    return h;
}
u64 gui_icon_data(const u8 *b, size_t n, int want, bool cur); // nt_com_picture.h
u64 gui_icon_data(const u8 *b, size_t n, int want, bool cur) { return icon_file(b, n, want, cur); }
static u64 load_image(Cpu *c, bool wide) { // (inst, tên, loại, cx, cy, cờ)
    const u64 inst = arg(c, 0), name = arg(c, 1); const u32 type = U32(2), fl = U32(5); const int cx = I32(3), cy = I32(4), want = cx ? cx : 32;
    u64 r = 0; size_t n; u16 *t; u32 len;
    if (fl & 0x10 && name >= 0x10000) { // LR_LOADFROMFILE
        u8 *b = read_file(name, wide, &n);
        if (b && !type && n > 54 && b[0] == 'B' && b[1] == 'M') r = gdi_bitmap_from_dib(memmove(b, b + 14, n - 14), n - 14); // dời về đầu cho đúng căn lề
        else if (b && type) r = icon_file(b, n, want, type == 2);
        free(b);
        if (!r) set_err(c, 2);
    } else {
        const u64 id = res_name(name, wide, &t);
        if (!type) { const u8 *p = resource(inst, 2, id, &len); if (p) r = gdi_bitmap_from_dib(p, len); }
        else if (!inst || (fl & 0x8000 && id >= 32512 && id < 32768)) r = id < 0x10000 ? std_image(id, type == 2) : 0;
        else r = icon_group(inst, id, want, type == 2);
        free(t);
        if (!r) set_err(c, 1814);
    }
    if (r && !type && cx > 0 && cy > 0) { // ảnh xin cỡ khác thì co giãn
        gui_lock();
        const Surf *s = surf_from_bitmap(r); Surf *o = s && (s->w != cx || s->h != cy) ? surf_new(cx, cy) : NULL;
        if (o) surf_stretch(o, (Rect){ 0, 0, cx, cy }, s, false), r = gdi_bitmap_of(o);
        gui_unlock();
    }
    return r;
}
API(user32_LoadImageA) { return load_image(c, false); }
API(user32_LoadImageW) { return load_image(c, true); }
static u64 load_bitmap(Cpu *c, bool wide) { u16 *t; const u64 id = res_name(arg(c, 1), wide, &t), h = arg(c, 0) ? gui_load_bitmap(arg(c, 0), id) : 0; free(t); if (!h) set_err(c, 1814); return h; }
API(user32_LoadBitmapA) { return load_bitmap(c, false); }
API(user32_LoadBitmapW) { return load_bitmap(c, true); }
API(user32_CreateIconIndirect) { // ICONINFO: loại, điểm bấm, mặt nạ, màu
    const u8 *p = P(u8, 0);
    if (!p) return 0;
    const bool cur = !rd32(p); Pt hot = { (i32)rd32(p + 4), (i32)rd32(p + 8) };
    u64 hb[2];
    memcpy(hb, p + 16, 16);
    gui_lock();
    Surf *mask = surf_from_bitmap(hb[0]), *col = surf_from_bitmap(hb[1]), *base = col ? col : mask;
    Surf *o = base ? surf_new(base->w, col ? base->h : MAX(base->h / 2, 1)) : NULL, *m = mask && o ? surf_new(o->w, mask->h) : NULL;
    if (o) {
        const Surf *half = base; Surf low = *base;
        if (!col) low.h = o->h, low.top = base->top + (ptrdiff_t)o->h * base->pitch, half = &low; // chỉ có mặt nạ: nửa dưới là hình
        surf_stretch(o, (Rect){ 0, 0, o->w, o->h }, half, false);
        if (m) surf_stretch(m, (Rect){ 0, 0, m->w, m->h }, mask, false);
        u32 *q = (u32 *)(void *)o->top, any = 0; const u32 *k = m ? (const u32 *)(const void *)m->top : NULL;
        const size_t n = (size_t)o->w * (size_t)o->h;
        for (size_t i = 0; i < n && col && col->bpp == 32; i++) any |= q[i] >> 24;
        for (size_t i = 0; i < n; i++) {
            if (!any) { q[i] = k && (int)(i / (size_t)o->w) < m->h && k[i] & 0xffffff ? 0 : q[i] | 0xff000000; continue; }
            const u32 a = q[i] >> 24, rb = (q[i] & 0xff00ff) * a + 0x800080, g = (q[i] >> 8 & 255) * a + 0x80;
            q[i] = a << 24 | (rb >> 8 & 0xff00ff) | (g & 0xff00);
        }
        if (!cur) hot = (Pt){ o->w / 2, o->h / 2 };
    }
    surf_unref(m);
    gui_unlock();
    return icon_add(o, hot, cur);
}
static u64 icon_masks(int w, int h, int bpp, const u8 *and_, const u8 *xor_, Pt hot, bool cur) { // hàng căn 2 byte, hàng trên đứng trước
    static const u32 vga[16] = { 0, 0x800000, 0x8000, 0x808000, 0x80, 0x800080, 0x8080, 0xc0c0c0, 0x808080, 0xff0000, 0xff00, 0xffff00, 0xff, 0xff00ff, 0xffff, 0xffffff };
    Surf *s = w > 0 && h > 0 && w <= 512 && h <= 512 && and_ && xor_ ? surf_new(w, h) : NULL;
    if (!s) return 0;
    const int ra = (w + 15) / 16 * 2, rx = (w * bpp + 15) / 16 * 2;
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
        const bool hole = and_[y * ra + x / 8] >> (7 - x % 8) & 1; const u8 *r = xor_ + y * rx; u32 v = 0, a = 255;
        if (bpp == 1) v = r[x / 8] >> (7 - x % 8) & 1 ? 0xffffff : 0;
        else if (bpp == 4) v = vga[r[x / 2] >> (x & 1 ? 0 : 4) & 15];
        else if (bpp == 8) v = r[x] * 0x10101u;
        else if (bpp == 16) { const u32 k = rd16(r + x * 2); v = (k >> 10 & 31) * 255 / 31 << 16 | (k >> 5 & 31) * 255 / 31 << 8 | (k & 31) * 255 / 31; }
        else if (bpp == 24) v = r[x * 3] | (u32)r[x * 3 + 1] << 8 | (u32)r[x * 3 + 2] << 16;
        else v = rd32(r + x * 4) & 0xffffff;
        if (hole) { if (v) v = 0; else a = 0; } // mặt nạ 1 mà hình khác 0 là đảo màu nền; ở đây vẽ thành đen
        ((u32 *)(void *)(s->top + (ptrdiff_t)y * s->pitch))[x] = a ? 0xff000000 | v : 0;
    }
    const u64 made = icon_add(s, hot, cur);
    if (made && bpp == 1) { gui_lock(); Icon *i = icon_get(made); if (i) i->mono = true; gui_unlock(); }
    return made;
}
API(user32_CreateIcon) { return icon_masks(I32(1), I32(2), MAX((int)(arg(c, 3) & 255), 1) * (int)(arg(c, 4) & 255), P(u8, 5), P(u8, 6), (Pt){ I32(1) / 2, I32(2) / 2 }, false); }
API(user32_CreateCursor) { return icon_masks(I32(3), I32(4), 1, P(u8, 5), P(u8, 6), (Pt){ I32(1), I32(2) }, true); }
API(user32_CreateIconFromResourceEx) { return icon_bits(P(u8, 0), U32(1), !U32(2)); }
API(user32_LookupIconIdFromDirectoryEx) { return icon_pick(P(u8, 0), ~0u, I32(2) ? I32(2) : 32, !U32(1)); }
API(user32_LookupIconIdFromDirectory) { return icon_pick(P(u8, 0), ~0u, 32, !U32(1)); }
API(user32_CopyIcon) { gui_lock(); Icon *i = icon_get(arg(c, 0)); const u64 r = i ? icon_add(surf_ref(i->s), i->hot, i->cursor) : 0; gui_unlock(); if (!r) set_err(c, 1402); return r; }
API(user32_CopyImage) {
    if (U32(1)) return user32_CopyIcon(c);
    gui_lock();
    Surf *s = surf_from_bitmap(arg(c, 0)), *o = s ? surf_new(I32(2) ? I32(2) : s->w, I32(3) ? I32(3) : s->h) : NULL;
    if (o) surf_stretch(o, (Rect){ 0, 0, o->w, o->h }, s, false);
    gui_unlock();
    return o ? gdi_bitmap_of(o) : 0;
}
API(user32_DestroyIcon) {
    const u64 h = arg(c, 0);
    if (!h) { set_err(c, 1402); return 0; } // ERROR_INVALID_CURSOR_HANDLE
    bool keep = h < ICON_BASE || h >= ICON_BASE + 4096 * 4;
    gui_lock();
    for (int i = 0; i < shared_n; i++) keep |= shared[i].h == h; // hình dùng chung không bị xoá
    Icon *i = keep ? NULL : icon_get(h);
    if (i) { surf_unref(i->s); i->s = NULL; }
    gui_unlock();
    return 1;
}
API(user32_GetIconInfo) {
    u8 *o = P(u8, 1);
    gui_lock();
    const Icon *i = icon_get(arg(c, 0)); const int w = i ? i->s->w : 0, h = i ? i->s->h : 0; const bool mono = i && i->mono; const u32 head[3] = { !(i && i->cursor), i ? (u32)i->hot.x : 0, i ? (u32)i->hot.y : 0 };
    Surf *m = i ? surf_new(w, mono ? h * 2 : h) : NULL, *k = i ? surf_new(w, h) : NULL; // hình đen trắng: mặt nạ AND ở trên, XOR ở dưới, không có ảnh màu
    for (int y = 0; m && k && y < h; y++) for (int x = 0; x < w; x++) { // màu trả ra chưa nhân alpha; mặt nạ trắng là trong suốt
        const u32 v = ((const u32 *)(const void *)(i->s->top + (ptrdiff_t)y * i->s->pitch))[x], a = v >> 24; u32 *q = (u32 *)(void *)(k->top + (ptrdiff_t)y * k->pitch) + x;
        ((u32 *)(void *)(m->top + (ptrdiff_t)y * m->pitch))[x] = a ? 0 : 0xffffff;
        if (mono) ((u32 *)(void *)(m->top + (ptrdiff_t)(y + h) * m->pitch))[x] = v & 0xffffff;
        *q = a ? a << 24 | MIN((v >> 16 & 255) * 255 / a, 255u) << 16 | MIN((v >> 8 & 255) * 255 / a, 255u) << 8 | MIN((v & 255) * 255 / a, 255u) : 0;
    }
    const u64 hb[2] = { m ? gdi_bitmap_of(m) : 0, k && !mono ? gdi_bitmap_of(k) : 0 };
    if (mono) surf_unref(k);
    gui_unlock();
    if (!i || !o) { set_err(c, 1402); return 0; }
    memset(o, 0, 32); memcpy(o, head, 12); memcpy(o + 16, hb, 16);
    return 1;
}
static u64 draw_icon(u64 dc, u64 h, int x, int y, int w, int hh, u64 brush, u32 fl) {
    int cx, cy;
    gui_icon_size(h, &cx, &cy);
    if (!cx) return 0;
    if (!w) w = fl & 8 ? 32 : cx;
    if (!hh) hh = fl & 8 ? 32 : cy;
    if (brush) gdi_fill(dc, (Rect){ x, y, x + w, y + hh }, brush);
    if (fl & 2 || !(fl & 3)) gui_icon_draw(dc, h, (Rect){ x, y, x + w, y + hh });
    return 1;
}
API(user32_DrawIconEx) { return draw_icon(arg(c, 0), arg(c, 3), I32(1), I32(2), I32(4), I32(5), arg(c, 7), U32(8)); }
API(user32_DrawIcon) { return draw_icon(arg(c, 0), arg(c, 3), I32(1), I32(2), 32, 32, 0, 3); }
// ======== đọc, ghi tệp ảnh: BMP, PNG, JPEG, GIF, TIFF, ICO ========

static u32 le16(const u8 *p) { return (u32)p[0] | (u32)p[1] << 8; }
static u32 le32(const u8 *p) { return le16(p) | le16(p + 2) << 16; }
int img_kind(const void *q, u64 n) {
    const u8 *p = q;
    if (!p || n < 8) return 0;
    if (p[0] == 'B' && p[1] == 'M') return IMG_BMP;
    if (!memcmp(p, "\x89PNG", 4)) return IMG_PNG;
    if (p[0] == 0xff && p[1] == 0xd8) return IMG_JPEG;
    if (!memcmp(p, "GIF8", 4)) return IMG_GIF;
    if (!memcmp(p, "II*\0", 4) || !memcmp(p, "MM\0*", 4)) return IMG_TIFF;
    return !p[0] && !p[1] && (p[2] == 1 || p[2] == 2) && !p[3] ? IMG_ICO : 0;
}
static bool img_room(ImgRaw *o, i64 w, i64 h, bool idx) {
    if (w <= 0 || h <= 0 || w > 65535 || h > 65535 || w * h > 1 << 27) return false;
    o->w = (int)w; o->h = (int)h; o->px = calloc((size_t)(w * h), 4); o->idx = idx ? calloc((size_t)(w * h), 1) : NULL;
    return o->px && (!idx || o->idx);
}

// ---- BMP ----
static u32 mask_get(u32 v, u32 m) { if (!m) return 0; const int s = __builtin_ctz(m); const u32 top = m >> s; return (u32)((u64)((v & m) >> s) * 255 / top); }
static bool bmp_read(const u8 *p, u64 n, ImgRaw *o) {
    if (n < 26) return false;
    const u8 *h = p + 14; const u32 size = le32(h), off = le32(p + 10); const bool old = size == 12;
    if (size < 12 || size > n - 14 || (size != 12 && size < 40)) return false;
    const i64 w = old ? (i64)le16(h + 4) : (i32)le32(h + 4), hh = old ? (i64)le16(h + 6) : (i32)le32(h + 8); const int bpp = (int)le16(h + (old ? 10 : 14)); const u32 comp = old ? 0 : le32(h + 16);
    const bool down = hh < 0; const i64 H = down ? -hh : hh;
    if (!(bpp == 1 || bpp == 4 || bpp == 8 || bpp == 16 || bpp == 24 || bpp == 32) || !img_room(o, w, H, bpp <= 8)) return false;
    o->bpp = bpp; if (!old && size >= 40) o->dpix = le32(h + 24) * 0.0254, o->dpiy = le32(h + 28) * 0.0254;
    u32 m[4] = { 0x7c00, 0x3e0, 0x1f, 0 }; if (bpp == 32) m[0] = 0xff0000, m[1] = 0xff00, m[2] = 0xff;
    const u8 *t = h + size;
    if (comp == 3 || comp == 6) { const u8 *q = h + 40; const int k = comp == 6 || size >= 56 ? 4 : 3; if (q + k * 4 > p + n) return false; for (int i = 0; i < k; i++) m[i] = le32(q + i * 4); if (size == 40) t += k * 4; }
    if (bpp <= 8) { u32 k = old || !le32(h + 32) ? 1u << bpp : le32(h + 32); if (k > 1u << bpp) k = 1u << bpp; const int step = old ? 3 : 4; for (u32 i = 0; i < k && t + step <= p + n; i++, t += step) o->pal[i] = 0xff000000 | (u32)t[2] << 16 | (u32)t[1] << 8 | t[0]; o->ncol = (int)k; }
    const u8 *s = p + off, *end = p + n; if (off > n) return false;
    if ((comp == 1 && bpp != 8) || (comp == 2 && bpp != 4)) return false; // nén lặp chỉ có ở ảnh chỉ số
    if (comp == 1 || comp == 2) { // RLE8, RLE4
        i64 x = 0, y = 0;
#define PUT(v) do { if (x < w && y < H) o->idx[(H - 1 - y) * w + x] = (u8)(v); x++; } while (0)
        while (s + 2 <= end && y < H) {
            const int k = *s++, v = *s++;
            if (k) { for (int i = 0; i < k; i++) PUT(comp == 1 ? v : i & 1 ? v & 15 : v >> 4); continue; }
            if (v == 1) break;
            if (!v) { x = 0; y++; continue; }
            if (v == 2) { if (s + 2 > end) break; x += s[0]; y += s[1]; s += 2; continue; }
            const int bytes = comp == 1 ? v : (v + 1) / 2; if (s + bytes > end) break;
            for (int i = 0; i < v; i++) PUT(comp == 1 ? s[i] : i & 1 ? s[i / 2] & 15 : s[i / 2] >> 4);
            s += (bytes + 1) & ~1;
        }
#undef PUT
        for (i64 i = 0; i < w * H; i++) o->px[i] = o->pal[o->idx[i]];
        return true;
    }
    const u64 pitch = ((u64)w * (u64)bpp + 31) / 32 * 4; bool any = false;
    for (i64 y = 0; y < H; y++) {
        const u8 *r = s + (u64)y * pitch; u32 *d = o->px + (down ? y : H - 1 - y) * w; u8 *ix = o->idx ? o->idx + (down ? y : H - 1 - y) * w : NULL;
        if (r + pitch > end) break;
        for (i64 x = 0; x < w; x++) {
            if (bpp <= 8) { const int v = bpp == 8 ? r[x] : bpp == 4 ? r[x / 2] >> (x & 1 ? 0 : 4) & 15 : r[x / 8] >> (7 - (x & 7)) & 1; ix[x] = (u8)v; d[x] = o->pal[v]; }
            else if (bpp == 24) d[x] = 0xff000000 | (u32)r[x * 3 + 2] << 16 | (u32)r[x * 3 + 1] << 8 | r[x * 3];
            else { const u32 v = bpp == 16 ? le16(r + x * 2) : le32(r + x * 4), a = m[3] ? mask_get(v, m[3]) : 255; any |= m[3] && a != 0; d[x] = a << 24 | mask_get(v, m[0]) << 16 | mask_get(v, m[1]) << 8 | mask_get(v, m[2]); }
        }
    }
    o->alpha = any; if (m[3] && !any) for (i64 i = 0; i < w * H; i++) o->px[i] |= 0xff000000;
    return true;
}

// ---- JPEG: tuần tự và luỹ tiến, 8 bit ----
typedef struct { u8 val[256]; i32 max[18], off[17]; bool ok; } JHuff;
typedef struct { int id, h, v, tq, td, ta, pred, bw, bh, cw, ch; i16 *coef; } JComp;
typedef struct { const u8 *p, *end; u32 bits; int nb, eob, restart, nc, w, h, hm, vm, adobe; bool prog, stop; u16 q[4][64]; JHuff dc[4], ac[4]; JComp c[4]; } Jpg;
static const u8 jz[80] = { 0, 1, 8, 16, 9, 2, 3, 10, 17, 24, 32, 25, 18, 11, 4, 5, 12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6, 7, 14, 21, 28, 35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63, [64] = 63, 63, 63, 63, 63, 63, 63, 63, 63, 63, 63, 63, 63, 63, 63, 63 };
static int jbit(Jpg *j) {
    if (!j->nb) {
        u32 b = 0;
        if (j->p < j->end && !j->stop) { b = *j->p++; if (b == 0xff) { while (j->p < j->end && *j->p == 0xff) j->p++; if (j->p < j->end && !*j->p) j->p++; else { j->stop = true; j->p--; b = 0; } } } else j->stop = true;
        j->bits = b; j->nb = 8;
    }
    return (int)(j->bits >> --j->nb & 1);
}
static int jbits(Jpg *j, int n) { int v = 0; while (n--) v = v << 1 | jbit(j); return v; }
static int jext(Jpg *j, int n) { if (!n) return 0; const int v = jbits(j, n); return v < 1 << (n - 1) ? v - (1 << n) + 1 : v; }
static int jsym(Jpg *j, const JHuff *h) { i32 code = 0; for (int i = 1; i <= 16; i++) { code = code << 1 | jbit(j); if (code < h->max[i]) return h->val[(code + h->off[i]) & 255]; if (j->stop && i > 8) break; } return 0; }
static void jhuff(JHuff *h, const u8 *count, const u8 *val, int n) { i32 code = 0, k = 0; memcpy(h->val, val, (size_t)n); for (int i = 1; i <= 16; i++) { h->off[i] = k - code; code += count[i - 1]; k += count[i - 1]; h->max[i] = code; code <<= 1; } h->ok = true; }
static void jblock(Jpg *j, JComp *c, i16 *b, int ss, int se, int ah, int al) {
    const JHuff *dc = &j->dc[c->td & 3], *ac = &j->ac[c->ta & 3];
    if (!j->prog) {
        c->pred += jext(j, jsym(j, dc) & 15); b[0] = (i16)c->pred;
        for (int k = 1; k < 64 && !j->stop;) { const int rs = jsym(j, ac), r = rs >> 4, s = rs & 15; if (!s) { if (r != 15) break; k += 16; continue; } k += r; if (k > 63) break; b[jz[k++]] = (i16)jext(j, s); }
        return;
    }
    if (!ss) { if (!ah) { c->pred += jext(j, jsym(j, dc) & 15); b[0] = (i16)(c->pred * (1 << al)); } else if (jbit(j)) b[0] |= (i16)(1 << al); return; }
    if (!ah) {
        if (j->eob) { j->eob--; return; }
        for (int k = ss; k <= se && !j->stop;) { const int rs = jsym(j, ac), r = rs >> 4, s = rs & 15; if (!s) { if (r < 15) { j->eob = (1 << r) - 1 + (r ? jbits(j, r) : 0); break; } k += 16; continue; } k += r; if (k > 63) break; b[jz[k++]] = (i16)(jext(j, s) * (1 << al)); }
        return;
    }
    const i16 p1 = (i16)(1 << al), m1 = (i16)-p1; int k = ss;
    if (!j->eob) for (; k <= se && !j->stop; k++) {
        const int rs = jsym(j, ac); int r = rs >> 4; i16 v = 0;
        if (rs & 15) v = jbit(j) ? p1 : m1; else if (r < 15) { j->eob = (1 << r) + (r ? jbits(j, r) : 0); break; }
        for (; k <= se; k++) { i16 *z = &b[jz[k]]; if (*z) { if (jbit(j) && !(*z & p1)) *z = (i16)(*z + (*z > 0 ? p1 : m1)); } else if (!r--) { if (v) *z = v; break; } }
    }
    if (j->eob) { for (; k <= se; k++) { i16 *z = &b[jz[k]]; if (*z && jbit(j) && !(*z & p1)) *z = (i16)(*z + (*z > 0 ? p1 : m1)); } j->eob--; }
}
static void jscan(Jpg *j, const int *pick, int n, int ss, int se, int ah, int al) {
    j->nb = 0; j->eob = 0; j->stop = false; int left = j->restart;
    for (int i = 0; i < n; i++) j->c[pick[i]].pred = 0;
    JComp *o = &j->c[pick[0]]; const bool one = n == 1;
    const int mw = one ? (o->cw + 7) / 8 : (j->w + j->hm * 8 - 1) / (j->hm * 8), mh = one ? (o->ch + 7) / 8 : (j->h + j->vm * 8 - 1) / (j->vm * 8);
    for (int my = 0; my < mh; my++) for (int mx = 0; mx < mw; mx++) {
        if (j->restart && !left) { // tìm mốc RSTn kế tiếp
            while (j->p + 1 < j->end && !(j->p[0] == 0xff && j->p[1] >= 0xd0 && j->p[1] <= 0xd7)) { if (j->p[0] == 0xff && j->p[1] && j->p[1] != 0xff) return; j->p++; }
            if (j->p + 1 >= j->end) return;
            j->p += 2; j->nb = 0; j->eob = 0; j->stop = false; left = j->restart; for (int i = 0; i < n; i++) j->c[pick[i]].pred = 0;
        }
        left--;
        if (one) jblock(j, o, o->coef + ((size_t)my * (size_t)o->bw + (size_t)mx) * 64, ss, se, ah, al);
        else for (int i = 0; i < n; i++) { JComp *c = &j->c[pick[i]]; for (int y = 0; y < c->v; y++) for (int x = 0; x < c->h; x++) jblock(j, c, c->coef + ((size_t)(my * c->v + y) * (size_t)c->bw + (size_t)(mx * c->h + x)) * 64, ss, se, ah, al); }
        if (j->stop && j->p + 2 >= j->end && !j->restart) return;
    }
}
static void jline(const i32 *d, int st, i32 out[8], int bias, int down) { // biến đổi 8 điểm bằng số nguyên 13 bit (Loeffler, Ligtenberg, Moschytz), làm tròn giống thư viện JPEG chuẩn nên từng điểm ảnh trùng Windows
    const i32 z1 = (d[2 * st] + d[6 * st]) * 4433, e2 = z1 - d[6 * st] * 15137, e3 = z1 + d[2 * st] * 6270, e0 = (d[0] + d[4 * st]) * 8192, e1 = (d[0] - d[4 * st]) * 8192, c0 = e0 + e3, c3 = e0 - e3, c1 = e1 + e2, c2 = e1 - e2;
    const i32 o7 = d[7 * st], o5 = d[5 * st], o3 = d[3 * st], o1 = d[st], z5 = (o7 + o3 + o5 + o1) * 9633, a1 = -(o7 + o1) * 7373, a2 = -(o5 + o3) * 20995, a3 = -(o7 + o3) * 16069 + z5, a4 = -(o5 + o1) * 3196 + z5;
    const i32 t0 = o7 * 2446 + a1 + a3, t1 = o5 * 16819 + a2 + a4, t2 = o3 * 25172 + a2 + a3, t3 = o1 * 12299 + a1 + a4;
    const i32 v[8] = { c0 + t3, c1 + t2, c2 + t1, c3 + t0, c3 - t0, c2 - t1, c1 - t2, c0 - t3 }; for (int i = 0; i < 8; i++) out[i] = (v[i] + bias) >> down;
}
static void jidct(const i16 *b, const u16 *q, u8 *o, int pitch) {
    bool flat = true; for (int i = 1; i < 64 && flat; i++) flat = !b[i];
    if (flat) { const int v = ((b[0] * q[0] + 4) >> 3) + 128; for (int y = 0; y < 8; y++) memset(o + y * pitch, v < 0 ? 0 : v > 255 ? 255 : v, 8); return; }
    i32 d[64], t[64], r[8]; for (int i = 0; i < 64; i++) { const i32 v = b[i] * q[i]; d[i] = v < -32768 ? -32768 : v > 32767 ? 32767 : v; } // tệp hỏng có thể cho hệ số quá lớn
    for (int x = 0; x < 8; x++) { jline(d + x, 8, r, 1 << 10, 11); for (int y = 0; y < 8; y++) t[y * 8 + x] = r[y] < -65535 ? -65535 : r[y] > 65535 ? 65535 : r[y]; }
    for (int y = 0; y < 8; y++) { jline(t + y * 8, 1, r, 1 << 17, 18); for (int x = 0; x < 8; x++) { const i32 v = r[x] + 128; o[y * pitch + x] = (u8)(v < 0 ? 0 : v > 255 ? 255 : v); } }
}
static int jup(const JComp *c, const u8 *pl, int hm, int vm, int x, int y) { // phóng kênh màu bị lấy mẫu thưa: tam giác 3:1 bằng số nguyên khi tỉ lệ là 2, còn lại lấy điểm gần nhất
    const int pitch = c->bw * 8, sx = hm / c->h, sy = vm / c->v; if (sx * c->h != hm || sy * c->v != vm || sx > 2 || sy > 2 || (sx == 2 && c->cw < 3)) return pl[(size_t)MIN(y * c->v / vm, c->ch - 1) * (size_t)pitch + (size_t)MIN(x * c->h / hm, c->cw - 1)];
    const int x0 = MIN(x / sx, c->cw - 1), y0 = MIN(y / sy, c->ch - 1); const u8 *r = pl + (size_t)y0 * (size_t)pitch, *n = r;
    if (sy == 2) { const int y1 = y & 1 ? y0 + 1 : y0 - 1; n = pl + (size_t)(y1 < 0 ? 0 : y1 >= c->ch ? c->ch - 1 : y1) * (size_t)pitch; }
    if (sx == 1) return sy == 2 ? (r[x0] * 3 + n[x0] + (y & 1 ? 2 : 1)) >> 2 : r[x0];
    const int x1 = x & 1 ? x0 + 1 : x0 - 1; const bool edge = x1 < 0 || x1 >= c->cw;
    if (sy == 1) return edge ? r[x0] : (r[x0] * 3 + r[x1] + (x & 1 ? 2 : 1)) >> 2;
    const int a = r[x0] * 3 + n[x0], b = edge ? a : r[x1] * 3 + n[x1]; return edge ? (a * 4 + (x & 1 ? 7 : 8)) >> 4 : (a * 3 + b + (x & 1 ? 7 : 8)) >> 4;
}
static int exif_orient(const u8 *p, u32 n) { // khối TIFF trong APP1
    if (n < 14 || memcmp(p, "Exif\0\0", 6)) return 0;
    p += 6; n -= 6; const bool be = p[0] == 'M';
#define E16(q) (be ? (u32)(q)[0] << 8 | (q)[1] : le16(q))
#define E32(q) (be ? be32(q) : le32(q))
    const u32 at = E32(p + 4); if (at + 2 > n || at > n) return 0;
    const u32 k = E16(p + at); for (u32 i = 0; i < k && at + 2 + i * 12 + 12 <= n; i++) { const u8 *e = p + at + 2 + i * 12; if (E16(e) == 0x112) { const u32 v = E16(e + 8); return v >= 1 && v <= 8 ? (int)v : 0; } }
    return 0;
#undef E16
#undef E32
}
static bool jpeg_read(const u8 *p, u64 n, ImgRaw *o) {
    Jpg *j = calloc(1, sizeof *j); bool ok = false, have = false; if (!j) return false;
    j->p = p + 2; j->end = p + n; j->adobe = -1; o->bpp = 24;
    while (j->p + 4 <= j->end) {
        if (*j->p != 0xff) { j->p++; continue; }
        const int m = j->p[1]; if (m == 0xff) { j->p++; continue; }
        j->p += 2; if (!m || m == 1 || (m >= 0xd0 && m <= 0xd8)) continue;
        if (m == 0xd9) break;
        if (j->p + 2 > j->end) break;
        u32 len = be32(j->p - 2) & 0xffff; const u8 *s = j->p + 2; if (len < 2 || (u64)(j->end - j->p) < len) break;
        j->p += len; len -= 2; const u8 *e = s + len;
        if (m == 0xdb) while (s < e) { const int k = *s & 3, wide = *s >> 4; s++; if (s + (wide ? 128 : 64) > e) break; for (int i = 0; i < 64; i++, s += wide ? 2 : 1) j->q[k][jz[i]] = wide ? (u16)(s[0] << 8 | s[1]) : *s; }
        else if (m == 0xc4) while (s + 17 <= e) { const int t = *s++; int k = 0; for (int i = 0; i < 16; i++) k += s[i]; if (k > 256 || s + 16 + k > e) break; jhuff(t >> 4 ? &j->ac[t & 3] : &j->dc[t & 3], s, s + 16, k); s += 16 + k; }
        else if (m == 0xdd && len >= 2) j->restart = s[0] << 8 | s[1];
        else if (m == 0xe0 && len >= 12 && !memcmp(s, "JFIF", 5)) { const double x = s[8] << 8 | s[9], y = s[10] << 8 | s[11]; if (s[7] == 1) o->dpix = x, o->dpiy = y; else if (s[7] == 2) o->dpix = x * 2.54, o->dpiy = y * 2.54; }
        else if (m == 0xe1) { const int v = exif_orient(s, len); if (v) o->orient = v; }
        else if (m == 0xee && len >= 12 && !memcmp(s, "Adobe", 5)) j->adobe = s[11];
        else if (m == 0xc0 || m == 0xc1 || m == 0xc2) {
            if (have || len < 6 || s[0] != 8) goto out;
            j->prog = m == 0xc2; j->h = s[1] << 8 | s[2]; j->w = s[3] << 8 | s[4]; j->nc = s[5];
            if (!(j->nc == 1 || j->nc == 3 || j->nc == 4) || len < 6u + 3u * (u32)j->nc || !img_room(o, j->w, j->h, false)) goto out;
            for (int i = 0; i < j->nc; i++) { JComp *c = &j->c[i]; const u8 *q = s + 6 + i * 3; c->id = q[0]; c->h = q[1] >> 4; c->v = q[1] & 15; c->tq = q[2] & 3; if (!c->h || !c->v || c->h > 4 || c->v > 4) goto out; j->hm = MAX(j->hm, c->h); j->vm = MAX(j->vm, c->v); }
            for (int i = 0; i < j->nc; i++) { JComp *c = &j->c[i]; const int mw = (j->w + j->hm * 8 - 1) / (j->hm * 8), mh = (j->h + j->vm * 8 - 1) / (j->vm * 8); c->bw = mw * c->h; c->bh = mh * c->v; c->cw = (j->w * c->h + j->hm - 1) / j->hm; c->ch = (j->h * c->v + j->vm - 1) / j->vm; if (!(c->coef = calloc((size_t)c->bw * (size_t)c->bh, 128))) goto out; }
            have = true;
        } else if (m == 0xda && have && len >= 4) {
            const int k = s[0]; int pick[4], got = 0; if (k < 1 || k > 4 || len < 4u + 2u * (u32)k) goto out;
            for (int i = 0; i < k; i++) for (int q = 0; q < j->nc; q++) if (j->c[q].id == s[1 + i * 2]) { j->c[q].td = s[2 + i * 2] >> 4; j->c[q].ta = s[2 + i * 2] & 15; pick[got++] = q; break; }
            const u8 *t = s + 1 + k * 2; if (got) jscan(j, pick, got, MIN(t[0], 63), MIN(t[1], 63), t[2] >> 4, t[2] & 15), ok = true;
        } else if (m == 0xc3 || (m >= 0xc5 && m <= 0xcf && m != 0xc8 && m != 0xcc)) goto out; // không mất dữ liệu, số học: hiếm
    }
    if (ok) {
        u8 *pl[4] = { 0 };
        for (int i = 0; i < j->nc && ok; i++) { JComp *c = &j->c[i]; const int pitch = c->bw * 8; if (!(pl[i] = malloc((size_t)pitch * (size_t)c->bh * 8))) { ok = false; break; } for (int y = 0; y < c->bh; y++) for (int x = 0; x < c->bw; x++) jidct(c->coef + ((size_t)y * (size_t)c->bw + (size_t)x) * 64, j->q[c->tq], pl[i] + (size_t)y * 8 * (size_t)pitch + x * 8, pitch); }
        const bool ycc = j->nc == 3 ? j->adobe != 0 && !(j->adobe < 0 && j->c[0].id == 'R' && j->c[1].id == 'G') : j->adobe == 2;
        for (int y = 0; y < j->h && ok; y++) for (int x = 0; x < j->w; x++) {
            int v[4] = { 0 };
            for (int i = 0; i < j->nc; i++) {
                const JComp *c = &j->c[i]; const int pitch = c->bw * 8;
                if (c->h == j->hm && c->v == j->vm) { v[i] = pl[i][(size_t)y * (size_t)pitch + (size_t)x]; continue; }
                v[i] = jup(c, pl[i], j->hm, j->vm, x, y);
            }
            int r = v[0], g = v[1], b = v[2]; if (j->nc == 1) g = b = r;
            if (ycc) { const int Y = v[0], cb = v[1] - 128, cr = v[2] - 128; r = Y + ((91881 * cr + 32768) >> 16); g = Y + ((-22554 * cb - 46802 * cr + 32768) >> 16); b = Y + ((116130 * cb + 32768) >> 16); r = r < 0 ? 0 : r > 255 ? 255 : r; g = g < 0 ? 0 : g > 255 ? 255 : g; b = b < 0 ? 0 : b > 255 ? 255 : b; }
            if (j->nc == 4) { if (j->adobe >= 0) { if (ycc) { r = 255 - r; g = 255 - g; b = 255 - b; } r = r * v[3] / 255; g = g * v[3] / 255; b = b * v[3] / 255; if (ycc) { r = (255 - v[0]) * v[3] / 255; } } else { r = (255 - r) * (255 - v[3]) / 255; g = (255 - g) * (255 - v[3]) / 255; b = (255 - b) * (255 - v[3]) / 255; } }
            o->px[(size_t)y * (size_t)j->w + (size_t)x] = 0xff000000 | (u32)r << 16 | (u32)g << 8 | (u32)b;
        }
        for (int i = 0; i < 4; i++) free(pl[i]);
        if (j->nc == 1) { o->bpp = 8; o->ncol = 256; for (int i = 0; i < 256; i++) o->pal[i] = 0xff000000 | (u32)i * 0x10101; }
    }
out:
    for (int i = 0; i < 4; i++) free(j->c[i].coef);
    free(j); return ok;
}

// ---- LZW của GIF và TIFF ----
static u64 lzw_read(const u8 *s, u64 n, int root, bool tiff, u8 *o, u64 cap) { // trả về số byte ra
    typedef struct { u16 up; u8 last, first; } E; E *t = malloc(4096 * sizeof(E)); u8 *st = malloc(4100); u64 at = 0, bit = 0; const int clear = 1 << root; int size = root + 1, next = clear + 2, old = -1; if (!t || !st) { free(t); free(st); return 0; }
    for (int i = 0; i < clear; i++) t[i] = (E){ 0, (u8)i, (u8)i };
    while (at < cap && bit + (u64)size <= n * 8) {
        int code = 0;
        if (tiff) for (int i = 0; i < size; i++, bit++) code = code << 1 | (s[bit >> 3] >> (7 - (bit & 7)) & 1); else for (int i = 0; i < size; i++, bit++) code |= (s[bit >> 3] >> (bit & 7) & 1) << i;
        if (code == clear) { size = root + 1; next = clear + 2; old = -1; continue; }
        if (code == clear + 1) break;
        if (old < 0) { if (code >= clear) break; o[at++] = (u8)code; old = code; continue; }
        if (code > next) break;
        int k = 0, v = code; const int from = code < next ? code : old; if (code == next) st[k++] = t[old].first;
        for (v = from; v >= clear + 2 && k < 4098; v = t[v].up) st[k++] = t[v].last;
        st[k++] = (u8)v; const u8 first = (u8)v;
        while (k && at < cap) o[at++] = st[--k];
        if (next < 4096) { t[next] = (E){ (u16)old, first, t[old].first }; next++; if (next + (tiff ? 1 : 0) >= 1 << size && size < 12) size++; }
        old = code;
    }
    free(t); free(st); return at;
}
static bool gif_read(const u8 *p, u64 n, int frame, ImgRaw *o) {
    if (n < 13) return false;
    const int W = (int)le16(p + 6), H = (int)le16(p + 8); u32 glob[256] = { 0 }, loc[256]; int ng = 0; u64 at = 13; if (!img_room(o, W, H, true)) return false;
    o->loops = -1; o->bpp = 8;
    if (p[10] & 0x80) { ng = 2 << (p[10] & 7); for (int i = 0; i < ng && at + 3 <= n; i++, at += 3) glob[i] = 0xff000000 | (u32)p[at] << 16 | (u32)p[at + 1] << 8 | p[at + 2]; }
    int trans = -1, dispose = 0, delay = 0, k = 0; u32 *keep = NULL; bool all = true, done = false;
    while (at < n) {
        const int b = p[at++];
        if (b == 0x3b) break;
        if (b == 0x21 && at < n) {
            const int kind = p[at++];
            if (kind == 0xf9 && at + 5 < n) { trans = p[at + 1] & 1 ? p[at + 4] : -1; dispose = p[at + 1] >> 2 & 7; delay = (int)le16(p + at + 2) * 10; if (trans >= 0) o->alpha = true; }
            if (kind == 0xff && at + 16 < n && !memcmp(p + at + 1, "NETSCAPE2.0", 11)) o->loops = (int)le16(p + at + 14);
            while (at < n && p[at]) at += p[at] + 1u;
            at++; continue;
        }
        if (b != 0x2c || at + 10 > n) break;
        const int x0 = (int)le16(p + at), y0 = (int)le16(p + at + 2), w = (int)le16(p + at + 4), h = (int)le16(p + at + 6), fl = p[at + 8]; at += 9;
        const u32 *pal = glob; int np = ng; if (fl & 0x80) { np = 2 << (fl & 7); memset(loc, 0, sizeof loc); for (int i = 0; i < np && at + 3 <= n; i++, at += 3) loc[i] = 0xff000000 | (u32)p[at] << 16 | (u32)p[at + 1] << 8 | p[at + 2]; pal = loc; }
        if (at >= n) break;
        const int root = p[at++]; const u64 from = at; u64 len = 0; while (at < n && p[at]) { len += p[at]; at += p[at] + 1u; } at++;
        if (k <= frame && root >= 2 && root <= 11 && w && h) {
            u8 *z = malloc(len + 1), *px = calloc((size_t)w * (size_t)h, 1); u64 q = from, zn = 0; if (z && px) { while (q < n && p[q]) { const u64 m = MIN((u64)p[q], n - q - 1); memcpy(z + zn, p + q + 1, m); zn += m; q += p[q] + 1u; } lzw_read(z, zn, root, false, px, (u64)w * (u64)h); }
            if (dispose == 3) { free(keep); keep = malloc((size_t)W * (size_t)H * 4); if (keep) memcpy(keep, o->px, (size_t)W * (size_t)H * 4); }
            static const u8 is[4] = { 0, 4, 2, 1 }, id[4] = { 8, 8, 4, 2 }; int row = 0;
            for (int pass = 0; px && pass < (fl & 0x40 ? 4 : 1); pass++) for (int y = fl & 0x40 ? is[pass] : 0; y < h; y += fl & 0x40 ? id[pass] : 1, row++) for (int x = 0; x < w; x++) { const int v = px[(size_t)row * (size_t)w + (size_t)x], X = x0 + x, Y = y0 + y; if (X >= W || Y >= H || v == trans) continue; o->px[(size_t)Y * (size_t)W + (size_t)X] = pal[v]; o->idx[(size_t)Y * (size_t)W + (size_t)X] = (u8)v; }
            if (k) all = false;
            if (!k && (x0 || y0 || w < W || h < H)) all = false;
            free(z); free(px); if (k == frame) { o->delay_ms = delay; memcpy(o->pal, pal, sizeof o->pal); o->ncol = np; if (trans >= 0) o->pal[trans] = 0; if (all && trans >= 0) for (i64 i = 0; i < (i64)W * H; i++) if (!o->px[i]) o->idx[i] = (u8)trans; done = true; }
            else if (dispose == 2) { for (int y = y0; y < MIN(y0 + h, H); y++) for (int x = x0; x < MIN(x0 + w, W); x++) o->px[(size_t)y * (size_t)W + (size_t)x] = 0; } else if (dispose == 3 && keep) memcpy(o->px, keep, (size_t)W * (size_t)H * 4);
        }
        k++; trans = -1; dispose = 0; delay = 0;
    }
    free(keep); o->frames = MAX(k, 1); if (!all) { free(o->idx); o->idx = NULL; }
    return done;
}

// ---- TIFF ----
static bool tiff_read(const u8 *p, u64 n, int frame, ImgRaw *o) {
    const bool be = p[0] == 'M';
#define T16(q) (be ? (u32)(q)[0] << 8 | (q)[1] : le16(q))
#define T32(q) (be ? be32(q) : le32(q))
    u64 at = T32(p + 4); int k = 0; u64 dir = 0; for (; at && at + 2 <= n && k < 1000; k++) { if (k == frame) dir = at; const u32 e = T16(p + at); if (at + 2 + (u64)e * 12 + 4 > n) { k++; break; } at = T32(p + at + 2 + (u64)e * 12); }
    o->frames = MAX(k, 1); if (!dir) return false;
    struct { u32 n; const u8 *q; int type; } tag[512]; memset(tag, 0, sizeof tag); // thẻ 0..511
    const u32 cnt = T16(p + dir); for (u32 i = 0; i < cnt && dir + 2 + (u64)i * 12 + 12 <= n; i++) { const u8 *e = p + dir + 2 + i * 12; const u32 id = T16(e), type = T16(e + 2), c = T32(e + 4); static const u8 sz[13] = { 0, 1, 1, 2, 4, 8, 1, 1, 2, 4, 8, 4, 8 }; if (id >= 512 || type > 12) continue; const u64 b = (u64)c * sz[type]; const u8 *q = b <= 4 ? e + 8 : p + T32(e + 8); if (b > 4 && (T32(e + 8) > n || b > n - T32(e + 8))) continue; tag[id].n = c; tag[id].q = q; tag[id].type = (int)type; }
#define TV(id, i, def) ((u32)(i) < tag[id].n ? tag[id].type == 3 ? T16(tag[id].q + (i) * 2) : tag[id].type == 1 ? tag[id].q[i] : T32(tag[id].q + (i) * 4) : (u32)(def))
    const u32 w = TV(256, 0, 0), h = TV(257, 0, 0), comp = TV(259, 0, 1), phot = TV(262, 0, 1), spp = TV(277, 0, 1), rows = TV(278, 0, 0xffffffff), pred = TV(317, 0, 1), planar = TV(284, 0, 1), bits = TV(258, 0, 1);
    if (!(bits == 1 || bits == 4 || bits == 8 || bits == 16) || spp < 1 || spp > 8 || planar != 1 || !(comp == 1 || comp == 5 || comp == 8 || comp == 32946 || comp == 32773) || !tag[273].n || !tag[279].n || !rows || !img_room(o, w, h, false)) return false;
    o->bpp = (int)(bits * spp); o->alpha = spp == 4 && phot == 2; if (tag[282].n && tag[282].type == 5) { const u32 b = T32(tag[282].q + 4); o->dpix = o->dpiy = b ? (double)T32(tag[282].q) / b * (TV(296, 0, 2) == 3 ? 2.54 : 1) : 0; }
    const u64 row = ((u64)w * bits * spp + 7) / 8;
    for (u32 s = 0; s < tag[273].n && (u64)s * rows < h; s++) {
        const u64 off = TV(273, s, 0), len = TV(279, s, 0), need = row * MIN(rows, h - s * rows); if (off > n || len > n - off) continue;
        u8 *z = calloc(need + 8, 1); if (!z) return false; const u8 *q = p + off;
        if (comp == 1) memcpy(z, q, MIN(len, need)); else if (comp == 5) lzw_read(q, len, 8, true, z, need);
        else if (comp == 32773) { u64 i = 0, d = 0; while (i < len && d < need) { const int c = (i8)q[i++]; if (c >= 0) { const u64 m = MIN((u64)c + 1, MIN(len - i, need - d)); memcpy(z + d, q + i, m); i += (u64)c + 1; d += m; } else if (c != -128 && i < len) { const u64 m = MIN((u64)(1 - c), need - d); memset(z + d, q[i++], m); d += m; } } }
        else if (len > 6) { u64 g = 0; u8 *u = gui_inflate(q + 2, len - 2, need + 300, &g); if (u) memcpy(z, u, MIN(g, need)), free(u); }
        for (u32 y = 0; y < MIN(rows, h - s * rows); y++) {
            u8 *r = z + y * row; if (pred == 2 && bits == 8) for (u64 i = spp; i < row; i++) r[i] = (u8)(r[i] + r[i - spp]);
            u32 *d = o->px + (size_t)(s * rows + y) * w;
            for (u32 x = 0; x < w; x++) {
                u32 v[4] = { 0, 0, 0, 255 }; for (u32 i = 0; i < MIN(spp, 4u); i++) { const u64 b = ((u64)x * spp + i) * bits; v[i] = bits == 8 ? r[b / 8] : bits == 16 ? r[b / 8 + (be ? 0 : 1)] : r[b / 8] >> (8 - bits - (b & 7)) & ((1u << bits) - 1); }
                if (phot == 3) { const u32 m = 1u << bits; d[x] = 0xff000000 | (TV(320, v[0], 0) >> 8) << 16 | (TV(320, v[0] + m, 0) >> 8) << 8 | TV(320, v[0] + 2 * m, 0) >> 8; continue; }
                if (phot <= 1) { u32 g = bits < 8 ? v[0] * 255 / ((1u << bits) - 1) : v[0]; if (!phot) g = 255 - g; d[x] = 0xff000000 | g * 0x10101; continue; }
                if (phot == 5) { const u32 K = 255 - v[3]; d[x] = 0xff000000 | (255 - v[0]) * K / 255 << 16 | (255 - v[1]) * K / 255 << 8 | (255 - v[2]) * K / 255; continue; }
                d[x] = (spp >= 4 ? v[3] : 255) << 24 | v[0] << 16 | v[1] << 8 | v[2];
            }
        }
        free(z);
    }
    return true;
#undef T16
#undef T32
#undef TV
}
static bool straight_from(Surf *s, ImgRaw *o) { // mặt ảnh có alpha nhân sẵn -> không nhân
    if (!s || !img_room(o, s->w, s->h, false)) return false;
    for (int y = 0; y < s->h; y++) { const u32 *r = (const u32 *)(const void *)(s->top + (ptrdiff_t)y * s->pitch); for (int x = 0; x < s->w; x++) { const u32 v = r[x], a = v >> 24; o->px[(size_t)y * (size_t)s->w + (size_t)x] = !a ? 0 : a == 255 ? v : a << 24 | MIN((v >> 16 & 255) * 255 / a, 255u) << 16 | MIN((v >> 8 & 255) * 255 / a, 255u) << 8 | MIN((v & 255) * 255 / a, 255u); } }
    return true;
}
static void ico_colors(const u8 *d, u64 n, ImgRaw *o) { // mục 1, 4, 8 bit: lấy bảng màu, và giữ màu của cả những điểm bị mặt nạ che
    if (n < 40 || le32(d + 16)) return; const u32 bits = le16(d + 14), hd = le32(d); if (bits != 1 && bits != 4 && bits != 8) return;
    const u32 used = le32(d + 32), k = used && used <= 1u << bits ? used : 1u << bits; const u64 w = (u64)o->w, h = (u64)o->h, st = (w * bits + 31) / 32 * 4, ms = (w + 31) / 32 * 4, px = (u64)hd + k * 4ull, mask = px + st * h;
    if (hd > n || mask + ms * h > n) return; o->ncol = 1 << bits; memset(o->pal, 0, sizeof o->pal); for (u32 i = 0; i < k; i++) o->pal[i] = 0xff000000 | (le32(d + hd + i * 4) & 0xffffff);
    for (u64 y = 0; y < h; y++) { const u8 *s = d + px + (h - 1 - y) * st, *m = d + mask + (h - 1 - y) * ms; for (u64 x = 0; x < w; x++) { const u32 v = bits == 8 ? s[x] : bits == 4 ? s[x / 2] >> (x & 1 ? 0 : 4) & 15 : s[x / 8] >> (7 - (x & 7)) & 1; o->px[y * w + x] = (o->pal[v] & 0xffffff) | (m[x / 8] >> (7 - (x & 7)) & 1 ? 0 : 0xff000000); } }
}
bool img_decode(const void *q, u64 n, int frame, ImgRaw *o) {
    const u8 *p = q; memset(o, 0, sizeof *o); o->kind = img_kind(p, n); o->frames = 1; bool ok = false;
    switch (o->kind) {
    case IMG_BMP: ok = !frame && bmp_read(p, n, o); break;
    case IMG_PNG: { Surf *s = frame ? NULL : png_load(p, n, o); ok = s != NULL; if (ok) { o->w = s->w; o->h = s->h; o->px = malloc((size_t)s->w * (size_t)s->h * 4); if (o->px) for (int y = 0; y < s->h; y++) memcpy(o->px + (size_t)y * (size_t)s->w, s->top + (ptrdiff_t)y * s->pitch, (size_t)s->w * 4); ok = o->px != NULL; surf_unref(s); } break; }
    case IMG_JPEG: ok = !frame && jpeg_read(p, n, o); break;
    case IMG_GIF: ok = gif_read(p, n, frame, o); break;
    case IMG_TIFF: ok = tiff_read(p, n, frame, o); break;
    case IMG_ICO: { // mục lớn nhất, nhiều màu nhất
        const u32 k = le16(p + 4); u64 best = 0; const u8 *e = NULL; o->frames = (int)MAX(k, 1u);
        for (u32 i = 0; i < k && 6 + (u64)i * 16 + 16 <= n; i++) { const u8 *t = p + 6 + i * 16; const u64 v = (u64)(t[0] ? t[0] : 256) * 1000 + le16(t + 6); if (frame ? (int)i == frame : v > best) best = v, e = t; }
        if (!e || le32(e + 12) > n || le32(e + 8) > n - le32(e + 12)) break;
        const u8 *d = p + le32(e + 12); const u64 dn = le32(e + 8); const int kind = o->kind, fr = o->frames;
        if (img_kind(d, dn) == IMG_PNG) { ok = img_decode(d, dn, 0, o); o->kind = kind; o->frames = fr; } else { Surf *s = surf_from_dib(d, dn, true); ok = straight_from(s, o); surf_unref(s); if (ok) ico_colors(d, dn, o); }
        o->bpp = 32; o->alpha = true; break; }
    default: break;
    }
    if (!ok) { free(o->px); free(o->idx); o->px = NULL; o->idx = NULL; }
    return ok;
}

// ======== ghi ========
typedef struct { u8 *p; u64 n, cap; bool bad; } Out;
static void out_put(Out *o, const void *s, u64 n) { if (o->n + n > o->cap) { const u64 cap = MAX(o->cap * 2, o->n + n + 4096); u8 *p = realloc(o->p, cap); if (!p) { o->bad = true; return; } o->p = p; o->cap = cap; } memcpy(o->p + o->n, s, n); o->n += n; }
static void out_b(Out *o, u32 v) { const u8 b = (u8)v; out_put(o, &b, 1); }
static void out_le(Out *o, u32 v, int n) { for (int i = 0; i < n; i++) out_b(o, (u32)((u64)v >> i * 8)); }
static void out_be(Out *o, u32 v, int n) { while (n--) out_b(o, v >> n * 8); }

typedef struct { Out *o; u64 bits; int n; } BitOut;
static void bit_put(BitOut *b, u32 v, int n) { b->bits |= (u64)v << b->n; b->n += n; while (b->n >= 8) { out_b(b->o, (u32)b->bits & 255); b->bits >>= 8; b->n -= 8; } }
static u32 bit_rev(u32 v, int n) { u32 r = 0; while (n--) r = r << 1 | (v & 1), v >>= 1; return r; }
static void lit_put(BitOut *b, int v) { if (v < 144) bit_put(b, bit_rev(0x30 + (u32)v, 8), 8); else if (v < 256) bit_put(b, bit_rev(0x190 + (u32)v - 144, 9), 9); else if (v < 280) bit_put(b, bit_rev((u32)v - 256, 7), 7); else bit_put(b, bit_rev(0xc0 + (u32)v - 280, 8), 8); }
static void deflate_put(Out *o, const u8 *s, u64 n) { // khối Huffman cố định, tìm lặp bằng bảng băm
    static const u16 lb[29] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 }, db[30] = { 1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577 };
    static const u8 lx[29] = { [8] = 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };
    BitOut b = { o, 0, 0 }; i64 *head = malloc(32768 * 8), *prev = malloc(32768 * 8); bit_put(&b, 1, 1); bit_put(&b, 1, 2);
    if (head && prev) for (int i = 0; i < 32768; i++) head[i] = -1;
    for (u64 i = 0; i < n;) {
        int best = 0; u64 dist = 0; u32 h = 0;
        if (head && prev && i + 3 <= n) {
            h = ((u32)s[i] | (u32)s[i + 1] << 8 | (u32)s[i + 2] << 16) * 2654435761u >> 17; const int most = (int)MIN(n - i, 258ull); int tries = 24;
            for (i64 k = head[h]; k >= 0 && i - (u64)k <= 32768 && tries--; k = prev[k & 32767]) { if (best && s[k + best] != s[i + (u64)best]) continue; int m = 0; while (m < most && s[k + m] == s[i + (u64)m]) m++; if (m > best) { best = m; dist = i - (u64)k; if (m == most) break; } }
        }
        u64 step = 1;
        if (best >= 4) { int l = 28; while (lb[l] > best) l--; lit_put(&b, 257 + l); bit_put(&b, (u32)(best - lb[l]), lx[l]); int d = 29; while (db[d] > dist) d--; bit_put(&b, bit_rev((u32)d, 5), 5); bit_put(&b, (u32)(dist - db[d]), d < 4 ? 0 : (d - 2) / 2); step = (u64)best; } else lit_put(&b, s[i]);
        for (u64 e = i + step; i < e; i++) if (head && prev && i + 3 <= n) { h = ((u32)s[i] | (u32)s[i + 1] << 8 | (u32)s[i + 2] << 16) * 2654435761u >> 17; prev[i & 32767] = head[h]; head[h] = (i64)i; }
    }
    lit_put(&b, 256); if (b.n) bit_put(&b, 0, 8 - b.n);
    free(head); free(prev);
}
static void png_chunk(Out *o, const char *name, const u8 *d, u64 n) { static u32 t[256]; if (!t[1]) for (u32 i = 0; i < 256; i++) { u32 v = i; for (int k = 0; k < 8; k++) v = v & 1 ? v >> 1 ^ 0xedb88320u : v >> 1; t[i] = v; } out_be(o, (u32)n, 4); out_put(o, name, 4); if (n) out_put(o, d, n); u32 v = ~0u; for (int i = 0; i < 4; i++) v = t[(v ^ (u8)name[i]) & 255] ^ v >> 8; for (u64 i = 0; i < n; i++) v = t[(v ^ d[i]) & 255] ^ v >> 8; out_be(o, ~v, 4); }
static void png_write(Out *o, const u32 *px, int w, int h, bool alpha, double dpi) {
    const int ch = alpha ? 4 : 3; const size_t row = (size_t)w * (size_t)ch; u8 *raw = malloc((row + 1) * (size_t)h), *cur = malloc(row * 2 + 2), *t = malloc(row); if (!raw || !cur || !t) { o->bad = true; free(raw); free(cur); free(t); return; }
    u8 *up = cur + row; memset(up, 0, row);
    for (int y = 0; y < h; y++) {
        const u32 *s = px + (size_t)y * (size_t)w; for (int x = 0; x < w; x++) { u8 *q = cur + x * ch; q[0] = (u8)(s[x] >> 16); q[1] = (u8)(s[x] >> 8); q[2] = (u8)s[x]; if (alpha) q[3] = (u8)(s[x] >> 24); }
        u64 low = ~0ull; u8 *d = raw + (row + 1) * (size_t)y;
        for (int f = 0; f < 5; f++) { // bộ lọc cho tổng nhỏ nhất
            u64 sum = 0; for (size_t i = 0; i < row; i++) { const int a = i >= (size_t)ch ? cur[i - (size_t)ch] : 0, b = up[i], c = i >= (size_t)ch ? up[i - (size_t)ch] : 0; int q = 0; if (f == 1) q = a; else if (f == 2) q = b; else if (f == 3) q = (a + b) / 2; else if (f == 4) { const int e = a + b - c, pa = abs(e - a), pb = abs(e - b), pc = abs(e - c); q = pa <= pb && pa <= pc ? a : pb <= pc ? b : c; } t[i] = (u8)(cur[i] - q); sum += (u64)abs((i8)t[i]); }
            if (sum < low) { low = sum; d[0] = (u8)f; memcpy(d + 1, t, row); }
        }
        memcpy(up, cur, row);
    }
    out_put(o, "\x89PNG\r\n\x1a\n", 8); u8 ih[13] = { (u8)(w >> 24), (u8)(w >> 16), (u8)(w >> 8), (u8)w, (u8)(h >> 24), (u8)(h >> 16), (u8)(h >> 8), (u8)h, 8, alpha ? 6 : 2, 0, 0, 0 }; png_chunk(o, "IHDR", ih, 13);
    if (dpi > 0) { const u32 m = (u32)lround(dpi / 0.0254); const u8 ph[9] = { (u8)(m >> 24), (u8)(m >> 16), (u8)(m >> 8), (u8)m, (u8)(m >> 24), (u8)(m >> 16), (u8)(m >> 8), (u8)m, 1 }; png_chunk(o, "pHYs", ph, 9); }
    Out z = { 0 }; out_put(&z, "\x78\x9c", 2); const u64 n = (row + 1) * (u64)h; deflate_put(&z, raw, n); u32 a = 1, b = 0; for (u64 i = 0; i < n; i++) { a = (a + raw[i]) % 65521; b = (b + a) % 65521; } out_be(&z, b << 16 | a, 4); png_chunk(o, "IDAT", z.p, z.n); png_chunk(o, "IEND", NULL, 0); o->bad |= z.bad;
    free(z.p); free(raw); free(cur); free(t);
}
static void bmp_write(Out *o, const u32 *px, int w, int h, bool alpha, double dpi) {
    const u32 bpp = alpha ? 32 : 24, pitch = ((u32)w * bpp + 31) / 32 * 4, ppm = (u32)lround((dpi > 0 ? dpi : 96) / 0.0254); out_put(o, "BM", 2); out_le(o, 54 + pitch * (u32)h, 4); out_le(o, 0, 4); out_le(o, 54, 4); out_le(o, 40, 4); out_le(o, (u32)w, 4); out_le(o, (u32)h, 4); out_le(o, 1, 2); out_le(o, bpp, 2); out_le(o, 0, 4); out_le(o, pitch * (u32)h, 4); out_le(o, ppm, 4); out_le(o, ppm, 4); out_le(o, 0, 8);
    u8 *r = calloc(pitch, 1); if (!r) { o->bad = true; return; }
    for (int y = h - 1; y >= 0; y--) { const u32 *s = px + (size_t)y * (size_t)w; for (int x = 0; x < w; x++) if (alpha) memcpy(r + x * 4, s + x, 4); else r[x * 3] = (u8)s[x], r[x * 3 + 1] = (u8)(s[x] >> 8), r[x * 3 + 2] = (u8)(s[x] >> 16); out_put(o, r, pitch); }
    free(r);
}
static void tiff_write(Out *o, const u32 *px, int w, int h, bool alpha, double dpi) { // một dải, không nén
    const u32 ch = alpha ? 4 : 3, size = (u32)w * (u32)h * ch, dir = 8 + size + (size & 1), n = alpha ? 13 : 12, ex = dir + 2 + n * 12 + 4; out_put(o, "II*\0", 4); out_le(o, dir, 4);
    for (i64 i = 0; i < (i64)w * h; i++) { out_b(o, px[i] >> 16); out_b(o, px[i] >> 8); out_b(o, px[i]); if (alpha) out_b(o, px[i] >> 24); } if (size & 1) out_b(o, 0);
    out_le(o, n, 2);
#define TAG(id, type, c, v) do { out_le(o, id, 2); out_le(o, type, 2); out_le(o, c, 4); out_le(o, v, 4); } while (0)
    TAG(256, 4, 1, (u32)w); TAG(257, 4, 1, (u32)h); TAG(258, 3, ch, ex); TAG(259, 3, 1, 1); TAG(262, 3, 1, 2); TAG(273, 4, 1, 8); TAG(277, 3, 1, ch); TAG(278, 4, 1, (u32)h); TAG(279, 4, 1, size); TAG(282, 5, 1, ex + 8); TAG(283, 5, 1, ex + 16); TAG(296, 3, 1, 2); if (alpha) TAG(338, 3, 1, 2);
#undef TAG
    out_le(o, 0, 4); for (u32 i = 0; i < 4; i++) out_le(o, 8, 2); for (int i = 0; i < 2; i++) { out_le(o, (u32)lround((dpi > 0 ? dpi : 96) * 100), 4); out_le(o, 100, 4); }
}
static void gif_write(Out *o, const u32 *px, int w, int h, bool alpha) { // tới 256 màu thì giữ nguyên, hơn thì theo bảng 6x6x6 kèm 40 mức xám
    u32 pal[256], key[1024]; i16 slot[1024]; int n = 0, trans = -1; const u64 all = (u64)w * (u64)h; u8 *ix = malloc(all); bool exact = true; memset(slot, -1, sizeof slot); if (!ix) { o->bad = true; return; }
    for (u64 i = 0; i < all && exact; i++) { u32 v = px[i] | 0xff000000; if (alpha && px[i] >> 24 < 128) v = 0; u32 k = v * 2654435761u >> 22; while (slot[k] >= 0 && key[k] != v) k = (k + 1) & 1023; if (slot[k] < 0) { if (n == 256) { exact = false; break; } key[k] = v; slot[k] = (i16)n; if (!v) trans = n; pal[n++] = v; } ix[i] = (u8)slot[k]; }
    if (!exact) { n = 256; for (int i = 0; i < 216; i++) pal[i] = 0xff000000 | (u32)(i / 36 * 51) << 16 | (u32)(i / 6 % 6 * 51) << 8 | (u32)(i % 6 * 51); for (int i = 216; i < 255; i++) pal[i] = 0xff000000 | (u32)((i - 215) * 6) * 0x10101; pal[255] = 0; trans = alpha ? 255 : -1;
        for (u64 i = 0; i < all; i++) { const int r = px[i] >> 16 & 255, g = px[i] >> 8 & 255, b = px[i] & 255; if (alpha && px[i] >> 24 < 128) { ix[i] = 255; continue; } if (abs(r - g) < 6 && abs(g - b) < 6 && g > 5 && g < 235) { ix[i] = (u8)(215 + g / 6); continue; } ix[i] = (u8)((r + 25) / 51 * 36 + (g + 25) / 51 * 6 + (b + 25) / 51); } }
    int root = 2; while (1 << root < n) root++;
    out_put(o, "GIF89a", 6); out_le(o, (u32)w, 2); out_le(o, (u32)h, 2); out_b(o, 0xf0 | (u32)(root - 1)); out_le(o, 0, 2); for (int i = 0; i < 1 << root; i++) { const u32 v = i < n ? pal[i] : 0; out_b(o, v >> 16); out_b(o, v >> 8); out_b(o, v); }
    if (trans >= 0) { out_put(o, "\x21\xf9\x04\x01\0\0", 6); out_b(o, (u32)trans); out_b(o, 0); }
    out_b(o, 0x2c); out_le(o, 0, 4); out_le(o, (u32)w, 2); out_le(o, (u32)h, 2); out_b(o, 0); out_b(o, (u32)root);
    Out z = { 0 }; BitOut b = { &z, 0, 0 }; const int clear = 1 << root; int size = root + 1, next = clear + 2; i16 (*tab)[256] = malloc(4096 * sizeof *tab); if (!tab) { o->bad = true; free(ix); return; } memset(tab, -1, 4096 * sizeof *tab); bit_put(&b, (u32)clear, size); int cur = ix[0];
    for (u64 i = 1; i < all; i++) { const int v = ix[i]; if (tab[cur][v] >= 0) { cur = tab[cur][v]; continue; } bit_put(&b, (u32)cur, size); if (next < 4096) { tab[cur][v] = (i16)next++; if (next - 1 == 1 << size && size < 12) size++; } else { bit_put(&b, (u32)clear, size); memset(tab, -1, 4096 * sizeof *tab); size = root + 1; next = clear + 2; } cur = v; }
    bit_put(&b, (u32)cur, size); next++; if (next - 1 == 1 << size && size < 12) size++;
    bit_put(&b, (u32)clear + 1, size); if (b.n) bit_put(&b, 0, 8 - b.n);
    for (u64 i = 0; i < z.n; i += 255) { const u64 m = MIN(z.n - i, 255ull); out_b(o, (u32)m); out_put(o, z.p + i, m); }
    out_b(o, 0); out_b(o, 0x3b); o->bad |= z.bad; free(z.p); free(tab); free(ix);
}
static const u8 jl_dc[2][16] = { { 0, 1, 5, 1, 1, 1, 1, 1, 1 }, { 0, 3, 1, 1, 1, 1, 1, 1, 1, 1, 1 } }, jl_ac[2][16] = { { 0, 2, 1, 3, 3, 2, 4, 3, 5, 5, 4, 4, 0, 0, 1, 0x7d }, { 0, 2, 1, 2, 4, 4, 3, 4, 7, 5, 4, 4, 0, 1, 2, 0x77 } }; // bảng mẫu ở phụ lục K của chuẩn
static const u8 jv_ac[2][162] = { { 1, 2, 3, 0, 4, 0x11, 5, 0x12, 0x21, 0x31, 0x41, 6, 0x13, 0x51, 0x61, 7, 0x22, 0x71, 0x14, 0x32, 0x81, 0x91, 0xa1, 8, 0x23, 0x42, 0xb1, 0xc1, 0x15, 0x52, 0xd1, 0xf0, 0x24, 0x33, 0x62, 0x72, 0x82, 9, 10, 0x16, 0x17, 0x18, 0x19, 0x1a, 0x25, 0x26, 0x27, 0x28, 0x29, 0x2a, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3a, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49, 0x4a, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5a, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69, 0x6a, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7a, 0x83, 0x84, 0x85, 0x86, 0x87, 0x88, 0x89, 0x8a, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99, 0x9a, 0xa2, 0xa3, 0xa4, 0xa5, 0xa6, 0xa7, 0xa8, 0xa9, 0xaa, 0xb2, 0xb3, 0xb4, 0xb5, 0xb6, 0xb7, 0xb8, 0xb9, 0xba, 0xc2, 0xc3, 0xc4, 0xc5, 0xc6, 0xc7, 0xc8, 0xc9, 0xca, 0xd2, 0xd3, 0xd4, 0xd5, 0xd6, 0xd7, 0xd8, 0xd9, 0xda, 0xe1, 0xe2, 0xe3, 0xe4, 0xe5, 0xe6, 0xe7, 0xe8, 0xe9, 0xea, 0xf1, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf8, 0xf9, 0xfa },
    { 0, 1, 2, 3, 0x11, 4, 5, 0x21, 0x31, 6, 0x12, 0x41, 0x51, 7, 0x61, 0x71, 0x13, 0x22, 0x32, 0x81, 8, 0x14, 0x42, 0x91, 0xa1, 0xb1, 0xc1, 9, 0x23, 0x33, 0x52, 0xf0, 0x15, 0x62, 0x72, 0xd1, 10, 0x16, 0x24, 0x34, 0xe1, 0x25, 0xf1, 0x17, 0x18, 0x19, 0x1a, 0x26, 0x27, 0x28, 0x29, 0x2a, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3a, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49, 0x4a, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5a, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69, 0x6a, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7a, 0x82, 0x83, 0x84, 0x85, 0x86, 0x87, 0x88, 0x89, 0x8a, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99, 0x9a, 0xa2, 0xa3, 0xa4, 0xa5, 0xa6, 0xa7, 0xa8, 0xa9, 0xaa, 0xb2, 0xb3, 0xb4, 0xb5, 0xb6, 0xb7, 0xb8, 0xb9, 0xba, 0xc2, 0xc3, 0xc4, 0xc5, 0xc6, 0xc7, 0xc8, 0xc9, 0xca, 0xd2, 0xd3, 0xd4, 0xd5, 0xd6, 0xd7, 0xd8, 0xd9, 0xda, 0xe2, 0xe3, 0xe4, 0xe5, 0xe6, 0xe7, 0xe8, 0xe9, 0xea, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf8, 0xf9, 0xfa } };
typedef struct { Out *o; u32 bits; int n; } JOut;
static void jo_put(JOut *b, u32 v, int n) { b->bits = b->bits << n | (v & ((1u << n) - 1)); b->n += n; while (b->n >= 8) { const u32 x = b->bits >> (b->n - 8) & 255; out_b(b->o, x); if (x == 255) out_b(b->o, 0); b->n -= 8; } }
static void jpeg_write(Out *o, const u32 *px, int w, int h, int quality, double dpi) { // 4:4:4, bảng Huffman mẫu
    static const u8 qb[2][64] = { { 16, 11, 10, 16, 24, 40, 51, 61, 12, 12, 14, 19, 26, 58, 60, 55, 14, 13, 16, 24, 40, 57, 69, 56, 14, 17, 22, 29, 51, 87, 80, 62, 18, 22, 37, 56, 68, 109, 103, 77, 24, 35, 55, 64, 81, 104, 113, 92, 49, 64, 78, 87, 103, 121, 120, 101, 72, 92, 95, 98, 112, 100, 103, 99 }, { 17, 18, 24, 47, 99, 99, 99, 99, 18, 21, 26, 66, 99, 99, 99, 99, 24, 26, 56, 99, 99, 99, 99, 99, 47, 66, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99 } };
    quality = quality < 1 ? 1 : quality > 100 ? 100 : quality; const int sc = quality < 50 ? 5000 / quality : 200 - quality * 2; int q[2][64]; for (int t = 0; t < 2; t++) for (int i = 0; i < 64; i++) { const int v = (qb[t][i] * sc + 50) / 100; q[t][i] = v < 1 ? 1 : v > 255 ? 255 : v; }
    const u32 d = (u32)lround(dpi > 0 ? dpi : 96); out_put(o, "\xff\xd8\xff\xe0\0\x10JFIF\0\1\1\1", 14); out_be(o, d, 2); out_be(o, d, 2); out_be(o, 0, 2);
    for (int t = 0; t < 2; t++) { out_be(o, 0xffdb, 2); out_be(o, 67, 2); out_b(o, (u32)t); for (int i = 0; i < 64; i++) out_b(o, (u32)q[t][jz[i]]); }
    out_be(o, 0xffc0, 2); out_be(o, 17, 2); out_b(o, 8); out_be(o, (u32)h, 2); out_be(o, (u32)w, 2); out_b(o, 3); for (u32 i = 1; i <= 3; i++) { out_b(o, i); out_b(o, 0x11); out_b(o, i > 1); }
    static const u8 dcv[12] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 }; struct { u16 code; u8 len; } hd[2][12], ha[2][256]; memset(ha, 0, sizeof ha); memset(hd, 0, sizeof hd);
    for (int t = 0; t < 2; t++) for (int a = 0; a < 2; a++) { const u8 *cnt = a ? jl_ac[t] : jl_dc[t], *v = a ? jv_ac[t] : dcv; const int n = a ? 162 : 12; out_be(o, 0xffc4, 2); out_be(o, 19 + (u32)n, 2); out_b(o, (u32)(a << 4 | t)); out_put(o, cnt, 16); out_put(o, v, (u64)n); u32 code = 0; int k = 0; for (int i = 0; i < 16; i++, code <<= 1) for (int m = 0; m < cnt[i]; m++, code++, k++) { if (a) ha[t][v[k]].code = (u16)code, ha[t][v[k]].len = (u8)(i + 1); else hd[t][v[k]].code = (u16)code, hd[t][v[k]].len = (u8)(i + 1); } }
    out_be(o, 0xffda, 2); out_be(o, 12, 2); out_b(o, 3); for (u32 i = 1; i <= 3; i++) { out_b(o, i); out_b(o, i > 1 ? 0x11 : 0); } out_b(o, 0); out_b(o, 63); out_b(o, 0);
    float cs[8][8]; for (int x = 0; x < 8; x++) for (int u = 0; u < 8; u++) cs[u][x] = (float)((u ? 1 : M_SQRT1_2) * .5 * cos((2 * x + 1) * u * M_PI / 16));
    JOut b = { o, 0, 0 }; int pred[3] = { 0 };
    for (int by = 0; by < h; by += 8) for (int bx = 0; bx < w; bx += 8) for (int c = 0; c < 3; c++) {
        float s[64], t[64]; const int tb = c > 0;
        for (int i = 0; i < 64; i++) { const u32 v = px[(size_t)MIN(by + i / 8, h - 1) * (size_t)w + (size_t)MIN(bx + i % 8, w - 1)]; const float r = (float)(v >> 16 & 255), g = (float)(v >> 8 & 255), B = (float)(v & 255); s[i] = !c ? .299f * r + .587f * g + .114f * B - 128 : c == 1 ? -.168736f * r - .331264f * g + .5f * B : .5f * r - .418688f * g - .081312f * B; }
        for (int y = 0; y < 8; y++) for (int u = 0; u < 8; u++) { float v = 0; for (int x = 0; x < 8; x++) v += cs[u][x] * s[y * 8 + x]; t[y * 8 + u] = v; }
        int z[64]; for (int i = 0; i < 64; i++) { const int u = jz[i] & 7, v = jz[i] >> 3; float r = 0; for (int y = 0; y < 8; y++) r += cs[v][y] * t[y * 8 + u]; z[i] = (int)lrintf(r / (float)q[tb][jz[i]]); }
        int df = z[0] - pred[c]; pred[c] = z[0]; int m = df ? 32 - __builtin_clz((u32)abs(df)) : 0; jo_put(&b, hd[tb][m].code, hd[tb][m].len); if (m) jo_put(&b, (u32)(df < 0 ? df + (1 << m) - 1 : df), m);
        int run = 0; for (int i = 1; i < 64; i++) { if (!z[i]) { run++; continue; } while (run > 15) { jo_put(&b, ha[tb][0xf0].code, ha[tb][0xf0].len); run -= 16; } m = 32 - __builtin_clz((u32)abs(z[i])); const int rs = run << 4 | m; jo_put(&b, ha[tb][rs].code, ha[tb][rs].len); jo_put(&b, (u32)(z[i] < 0 ? z[i] + (1 << m) - 1 : z[i]), m); run = 0; }
        if (run) jo_put(&b, ha[tb][0].code, ha[tb][0].len);
    }
    if (b.n) jo_put(&b, 0x7f, 8 - b.n); // phần thừa điền bit 1
    out_be(o, 0xffd9, 2);
}
u8 *img_encode(int kind, const u32 *px, int w, int h, int quality, bool alpha, double dpi, u64 *n) {
    Out o = { 0 }; if (!px || w <= 0 || h <= 0 || w > 65500 || h > 65500) return NULL;
    switch (kind) { case IMG_BMP: bmp_write(&o, px, w, h, alpha, dpi); break; case IMG_PNG: png_write(&o, px, w, h, alpha, dpi); break; case IMG_JPEG: jpeg_write(&o, px, w, h, quality, dpi); break; case IMG_GIF: gif_write(&o, px, w, h, alpha); break; case IMG_TIFF: tiff_write(&o, px, w, h, alpha, dpi); break; default: return NULL; }
    if (o.bad) { free(o.p); return NULL; }
    *n = o.n; return o.p;
}
#endif
