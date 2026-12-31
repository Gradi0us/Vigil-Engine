// Tra ngôn ngữ và đổi chữ theo bảng mã
#include "nt_nls.h"
#include <pthread.h>

const NlsLoc *nls_name(const char *name) {
    // Các vùng dùng chữ Hán có cả tên kèm hệ chữ và tên rút gọn.
    static const struct { const char *full, *short_name; } aliases[] = {
        { "zh-Hans-CN", "zh-CN" }, { "zh-Hans-SG", "zh-SG" },
        { "zh-Hant-TW", "zh-TW" }, { "zh-Hant-HK", "zh-HK" }, { "zh-Hant-MO", "zh-MO" }
    };
    for (size_t i = 0; i < sizeof aliases / sizeof *aliases; i++)
        if (!strcasecmp(name, aliases[i].full)) { name = aliases[i].short_name; break; }
    int lo = 0, hi = nls_nlocs - 1;                                         // bảng xếp theo tên chữ thường
    while (lo <= hi) { int m = (lo + hi) / 2, d = strcasecmp(name, nls_locs[m].name); if (!d) return &nls_locs[m]; if (d < 0) hi = m - 1; else lo = m + 1; }
    return NULL;
}
const NlsLoc *nls_lcid(u32 lcid) {
    lcid &= 0xffff;                                                         // phần cao là cách xếp thứ tự
    static _Atomic int last; int at = atomic_load_explicit(&last, memory_order_relaxed); // game hỏi đi hỏi lại một ngôn ngữ
    if (nls_locs[at].lcid == lcid) return &nls_locs[at];
    for (int i = 0; i < nls_nlocs; i++) if (nls_locs[i].lcid == lcid) { atomic_store_explicit(&last, i, memory_order_relaxed); return &nls_locs[i]; }
    return NULL;
}
bool nls_text(const NlsLoc *l, u32 id, char *out, size_t cap) {
    for (const char *p = l->own, *e; *p; p = e + 1) {
        char *v; u32 k = (u32)strtoul(p, &v, 16);
        e = strchr(p, 1);
        if (k == id) { snprintf(out, cap, "%.*s", (int)(e - v - 1), v + 1); return true; }
    }
    return false;
}
static bool is(const NlsLoc *l, u32 full, u32 abbr, const char *s) {
    char t[128];
    if (!nls_text(l, full, t, sizeof t)) snprintf(t, sizeof t, "%s", full == 0x1001 ? "English" : "United States");
    if (!strcasecmp(t, s)) return true;
    if (!nls_text(l, abbr, t, sizeof t)) snprintf(t, sizeof t, "%s", abbr == 3 ? "ENU" : "USA");
    return !strcasecmp(t, s);
}
const NlsLoc *nls_words(const char *lang, const char *country) {
    const NlsLoc *def = NULL, *any = NULL; char t[90];
    for (int i = 0; i < nls_nlocs; i++) {
        const NlsLoc *l = &nls_locs[i];
        if (l->neutral || !is(l, 0x1001, 3, lang)) continue;
        if (country) { if (is(l, 0x1002, 7, country)) return l; continue; }
        if (l->lcid >> 10 == 1 && !def) def = l;                            // nước chính của một tiếng luôn mang số 1
        if (!any) any = l;
        if (nls_text(l, 3, t, sizeof t) && !strcasecmp(t, lang)) return l;
    }
    return def ? def : any;
}

static const NlsSb *one_byte(u32 cp) { for (int i = 0; i < nls_nsb; i++) if (nls_sb[i].cp == cp) return &nls_sb[i]; return NULL; }
static const NlsDb *two_byte(u32 cp) { for (int i = 0; i < nls_ndb; i++) if (nls_db[i].cp == cp) return &nls_db[i]; return NULL; }
bool nls_page(u32 cp) { return one_byte(cp) || two_byte(cp); }
bool nls_two(u32 cp) { return two_byte(cp); }
static bool lead(const NlsDb *d, u8 b) { for (int i = 0; i < 6 && d->lead[i]; i += 2) if (b >= d->lead[i] && b <= d->lead[i + 1]) return true; return false; }
bool nls_lead(u32 cp, u8 b) { const NlsDb *d = two_byte(cp); return d && lead(d, b); }
size_t nls_dec(u32 cp, const u8 *s, size_t n, u16 *o, size_t cap, bool *bad) {
    const NlsSb *t = one_byte(cp); const NlsDb *d = t ? NULL : two_byte(cp); size_t k = 0;
    for (size_t i = 0; i < n; k++) {
        u8 b = s[i++]; u16 u = b;
        if (t) { if (b >= 0x80 && !(u = t->hi[b - 0x80])) *bad = true, u = b; }
        else if (lead(d, b)) {
            u = i < n && s[i] >= 0x40 ? d->two[(b - d->lo) * 192 + s[i] - 0x40] : 0;
            if (i < n && s[i]) i++;                                         // byte sau là 0: chuỗi cụt, đừng nuốt dấu hết chuỗi
            if (!u) *bad = true, u = cp == 932 ? 0x30FB : 0x3F;                   // như Windows: tiếng Nhật là ・, còn lại là ?
        } else if (b >= 0x80 && !(u = d->one[b - 0x80])) *bad = true, u = b;
        if (k < cap) o[k] = u;
    }
    return k;
}
static const u16 *back(u32 cp) { // bảng ngược: ô UTF-16 -> 1 hoặc 2 byte. 0: không có. Dựng một lần rồi giữ
    static struct { u32 cp; u16 *t; } made[48]; static int n; static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
    pthread_mutex_lock(&mu);
    u16 *r = NULL;
    for (int i = 0; i < n && !r; i++) if (made[i].cp == cp) r = made[i].t;
    if (!r && n < 48 && (r = calloc(65536, 2))) {
        const NlsSb *t = one_byte(cp); const NlsDb *d = t ? NULL : two_byte(cp); const u16 *h = t ? t->hi : d->one;
        for (u32 i = 0; i < 128; i++) r[i] = (u16)i;
        for (u32 i = 0; i < 128; i++) if (h[i] && !r[h[i]]) r[h[i]] = (u16)(0x80 + i);
        if (d) for (u32 a = d->lo; a <= d->last; a++) for (u32 b = 0; b < 192; b++) {
            u16 u = d->two[(a - d->lo) * 192 + b];
            // Bảng 932 có vài chữ nằm ở hai chỗ: Windows chọn hàng NEC 13 rồi tới vùng IBM FA..FC, không chọn ED, EE. Trừ dấu phủ định 81CA và "do đó" 81E6
            if (u && (!r[u] || (cp == 932 && r[u] >> 8 >= 0xED && r[u] >> 8 <= 0xEE))) r[u] = (u16)(a << 8 | (b + 0x40));
        }
        made[n].cp = cp; made[n++].t = r;
    }
    pthread_mutex_unlock(&mu);
    return r;
}
size_t nls_enc(u32 cp, const u16 *s, size_t n, u8 *o, size_t cap, u8 def, bool *bad) {
    const u16 *t = back(cp); size_t k = 0;
    for (size_t i = 0; i < n; i++) {
        u16 v = t ? t[s[i]] : 0;
        if (!v && s[i]) { *bad = true; v = def; if (s[i] >> 10 == 0x36 && i + 1 < n && s[i + 1] >> 10 == 0x37) i++; }
        if (v >> 8) { if (k + 1 < cap) o[k] = (u8)(v >> 8), o[k + 1] = (u8)v; k += 2; }
        else { if (k < cap) o[k] = (u8)v; k++; }
    }
    return k;
}
