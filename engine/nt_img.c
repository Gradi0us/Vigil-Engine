// Tài nguyên hình của EXE: giải nén DEFLATE, đọc PNG, biểu tượng, con trỏ, ảnh; và các biểu tượng, con trỏ chuẩn do engine tự vẽ. nt_gui.c gộp tệp này vào.
#ifdef GUI_IMG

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
Surf *surf_from_png(const u8 *p, u64 n) { // 32 bit, alpha đã nhân sẵn. Không kiểm CRC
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
        else if (!memcmp(t, "IEND", 4)) break;
        at += (u64)len + 12;
    }
    const int ch = chans[kind], bpp = MAX(ch * depth / 8, 1); const u64 full = ((u64)w * (u64)(ch * depth) + 7) / 8 + 1; u64 got = 0;
    u8 *raw = z && zn > 6 ? gui_inflate(z + 2, zn - 2, (full + 8) * (h + 8ull) * 2, &got) : NULL; Surf *o = raw ? surf_new((int)w, (int)h) : NULL;
    free(z);
    static const u8 x0[7] = { 0, 4, 0, 2, 0, 1, 0 }, y0[7] = { 0, 0, 4, 0, 2, 0, 1 }, xs[7] = { 8, 8, 4, 4, 2, 2, 1 }, ys[7] = { 8, 8, 8, 4, 4, 2, 2 };
    u8 *s = raw; bool ok = o != NULL;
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
                d[ox + x * sx] = a << 24 | (r * a + 127) / 255 << 16 | (g * a + 127) / 255 << 8 | (b * a + 127) / 255;
            }
            up = s; s += row;
        }
    }
    free(raw);
    if (!ok) { surf_unref(o); return NULL; }
    return o;
}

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
static const u8 *resource(u64 inst, u32 type, u64 name, u32 *size) {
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
typedef struct { Surf *s; Pt hot; bool cursor; } Icon;
static Icon icons[4096], std_icons[2][256]; static u32 icon_n;
enum { ICON_BASE = 0x40000 };
static u64 icon_add(Surf *s, Pt hot, bool cur) {
    if (!s) return 0;
    gui_lock();
    u32 k = 0;
    while (k < icon_n && icons[k].s) k++;
    if (k < 4096) { icons[k] = (Icon){ s, hot, cur }; icon_n = MAX(icon_n, k + 1); } else surf_unref(s);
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
static u64 std_image(u64 id, bool cur) { return (cur ? STD_CURSOR : STD_ICON) + id; }
static struct { u64 inst, name; u16 *text; bool cur; u64 h; } shared[256]; static int shared_n; // LoadIcon, LoadCursor trả cùng một hình cho cùng một tên
static u64 load_icon(u64 inst, u64 name, bool wide, bool cur) {
    u16 *t; const u64 n = res_name(name, wide, &t);
    if (!inst && n < 0x10000) { free(t); return std_image(n, cur); }
    u64 h = 0;
    gui_lock();
    for (int i = 0; i < shared_n && !h; i++) if (shared[i].inst == inst && shared[i].cur == cur && (n < 0x10000 ? shared[i].name == n : shared[i].text && wsame(shared[i].text, (const u16 *)n))) h = shared[i].h;
    if (!h && (h = icon_group(inst, n, 32, cur)) && shared_n < 256) shared[shared_n].inst = inst, shared[shared_n].name = n < 0x10000 ? n : 1ull << 40, shared[shared_n].text = n < 0x10000 ? NULL : wdup((const u16 *)n), shared[shared_n].cur = cur, shared[shared_n++].h = h;
    gui_unlock();
    free(t);
    return h ? h : std_image(32512, cur); // thiếu hình thì dùng hình chung, để chương trình đi tiếp
}
API(user32_LoadIconA) { return load_icon(arg(c, 0), arg(c, 1), false, false); }
API(user32_LoadIconW) { return load_icon(arg(c, 0), arg(c, 1), true, false); }
API(user32_LoadCursorA) { return load_icon(arg(c, 0), arg(c, 1), false, true); }
API(user32_LoadCursorW) { return load_icon(arg(c, 0), arg(c, 1), true, true); }
u64 gui_load_icon(u64 inst, u64 name) { u32 n; return resource(inst, 14, name, &n) ? load_icon(inst, name, true, false) : 0; }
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
    return icon_add(s, hot, cur);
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
    const u64 h = arg(c, 0); bool keep = h < ICON_BASE || h >= ICON_BASE + 4096 * 4;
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
    const Icon *i = icon_get(arg(c, 0)); const int w = i ? i->s->w : 0, h = i ? i->s->h : 0; const u32 head[3] = { !(i && i->cursor), i ? (u32)i->hot.x : 0, i ? (u32)i->hot.y : 0 };
    Surf *m = i ? surf_new(w, h) : NULL, *k = i ? surf_new(w, h) : NULL;
    for (int y = 0; m && k && y < h; y++) for (int x = 0; x < w; x++) { // màu trả ra chưa nhân alpha; mặt nạ trắng là trong suốt
        const u32 v = ((const u32 *)(const void *)(i->s->top + (ptrdiff_t)y * i->s->pitch))[x], a = v >> 24; u32 *q = (u32 *)(void *)(k->top + (ptrdiff_t)y * k->pitch) + x;
        ((u32 *)(void *)(m->top + (ptrdiff_t)y * m->pitch))[x] = a ? 0 : 0xffffff;
        *q = a ? a << 24 | MIN((v >> 16 & 255) * 255 / a, 255u) << 16 | MIN((v >> 8 & 255) * 255 / a, 255u) << 8 | MIN((v & 255) * 255 / a, 255u) : 0;
    }
    const u64 hb[2] = { m ? gdi_bitmap_of(m) : 0, k ? gdi_bitmap_of(k) : 0 };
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
#endif
