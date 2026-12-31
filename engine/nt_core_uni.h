// Tra bảng Unicode (nt_uni.inc) và chuẩn hóa chữ. Nạp trong nt_core.c.
typedef struct { u32 from; u16 at; u8 n, join; } UniMap;
#include "nt_uni.inc"
#define COUNT(t) (sizeof(t) / sizeof *(t))

// ---- tra bảng Unicode ----
static const UniMap *uni_find(const UniMap *t, size_t n, u32 u) {
    size_t lo = 0, hi = n;
    while (lo < hi) { size_t m = (lo + hi) / 2; if (t[m].from < u) lo = m + 1; else hi = m; }
    return lo < n && t[lo].from == u ? t + lo : NULL;
}
#define UNI_RUN(t, u) ({ size_t lo_ = 0, hi_ = COUNT(t); while (lo_ + 1 < hi_) { size_t m_ = (lo_ + hi_) / 2; if ((t)[m_].at <= (u)) lo_ = m_; else hi_ = m_; } (t)[lo_].v; })
static u8 uni_class(u32 u) { return u < 0x300 ? 0 : UNI_RUN(uni_ccc, u); }
enum { UK_NONE, UK_LU, UK_LL, UK_LT, UK_LM, UK_LO, UK_MN, UK_MC, UK_ME, UK_ND, UK_NL, UK_NO, UK_ZS, UK_ZL, UK_CC, UK_CF, UK_CS, UK_CO, UK_P = 20, UK_SM = 24, UK_SC, UK_SK, UK_SO };
static u8 uni_type(u16 u) { return UNI_RUN(uni_kind, u); }
static int uni_split(u32 u, bool compat, u32 *o) { // tách hết mức; o đủ 18 ô
    if (u < 0xA0) { *o = u; return 1; }
    if (u - 0xAC00u < 11172) { u32 s = u - 0xAC00; o[0] = 0x1100 + s / 588; o[1] = 0x1161 + s % 588 / 28; if (!(s % 28)) return 2; o[2] = 0x11A7 + s % 28; return 3; }
    const UniMap *m = uni_find(uni_canon, COUNT(uni_canon), u);
    if (!m && compat) m = uni_find(uni_compat, COUNT(uni_compat), u);
    if (!m) { *o = u; return 1; }
    int k = 0;
    for (int i = 0; i < m->n; i++) k += uni_split(uni_pool[m->at + i], compat, o + k);
    return k;
}
static u32 uni_join(u32 a, u32 b) { // 0: hai chữ này không ghép được
    if (a - 0x1100u < 19 && b - 0x1161u < 21) return 0xAC00 + ((a - 0x1100) * 21 + b - 0x1161) * 28;
    if (a - 0xAC00u < 11172 && !((a - 0xAC00) % 28) && b - 0x11A8u < 27) return a + b - 0x11A7;
    size_t lo = 0, hi = COUNT(uni_pair);
    while (lo < hi) { size_t m = (lo + hi) / 2; if (uni_pair[m][0] < a || (uni_pair[m][0] == a && uni_pair[m][1] < b)) lo = m + 1; else hi = m; }
    return lo < COUNT(uni_pair) && uni_pair[lo][0] == a && uni_pair[lo][1] == b ? uni_pair[lo][2] : 0;
}
static size_t w_get(const u16 *s, size_t n, size_t i, u32 *u) {
    *u = s[i];
    if (s[i] >> 10 == 0x36 && i + 1 < n && s[i + 1] >> 10 == 0x37) { *u = 0x10000 + ((u32)(s[i] & 0x3FF) << 10) + (s[i + 1] & 0x3FF); return 2; }
    return 1;
}
static size_t w_put(u16 *o, u32 u) { if (u < 0x10000) { *o = (u16)u; return 1; } o[0] = (u16)(0xD7C0 + (u >> 10)); o[1] = (u16)(0xDC00 + (u & 0x3FF)); return 2; }
// Bốn dạng chuẩn hóa. Trả chuỗi mới; *bad là vị trí nửa cặp surrogate lẻ
static u16 *uni_normal(const u16 *s, size_t n, bool join, bool compat, size_t *len, i64 *bad) {
    size_t cap = n * 4 + 32, k = 0; u32 *t = malloc(cap * 4);
    *bad = -1;
    for (size_t i = 0; i < n;) {
        u32 u; size_t step = w_get(s, n, i, &u);
        if (step == 1 && u - 0xD800 < 0x800 && *bad < 0) *bad = (i64)i;
        if (k + 20 > cap) t = realloc(t, (cap *= 2) * 4);
        k += (size_t)uni_split(u, compat, t + k); i += step;
    }
    for (size_t i = 1; i < k; i++) { // xếp dấu theo lớp, giữ thứ tự cũ khi bằng lớp
        u8 cc = uni_class(t[i]); if (!cc) continue;
        size_t j = i; u32 v = t[i];
        while (j && uni_class(t[j - 1]) > cc) { t[j] = t[j - 1]; j--; }
        t[j] = v;
    }
    if (join && k) {
        size_t w = 1, base = uni_class(t[0]) ? SIZE_MAX : 0; u8 last = 0;
        for (size_t i = 1; i < k; i++) {
            u8 cc = uni_class(t[i]); u32 v;
            if (base != SIZE_MAX && (w == base + 1 || (last && last < cc)) && (v = uni_join(t[base], t[i]))) { t[base] = v; continue; }
            if (!cc) base = w;
            last = cc; t[w++] = t[i];
        }
        k = w;
    }
    u16 *o = malloc((k * 2 + 1) * 2); size_t m = 0;
    for (size_t i = 0; i < k; i++) m += w_put(o + m, t[i]);
    free(t); *len = m; return o;
}

