// So chuỗi, khóa sắp xếp, đổi dạng chữ, chuẩn hóa Unicode. Nạp trong nt_core.c.
// Trọng số xếp theo mô hình của Windows (MS-UCODEREF): chữ chính, dấu, hoa thường, kiểu kana, rồi dấu nối và nháy đơn.
// ---- trọng số ----
enum { SF_CASE = 1, SF_MARK = 2, SF_SYMBOL = 4, SF_NUMBER = 8, SF_LCASE = 0x10, SF_LMARK = 0x20, SF_STRING = 0x1000, SF_KANA = 0x10000, SF_WIDTH = 0x20000, SF_CASING = 0x8000000 };
enum { CK_KANA = 1, CK_SMALL = 2, CK_KATA = 4, CK_HALF = 8 };
typedef struct { u32 prim; u8 dw, cw, kana, pad; } Ce;               // prim: các byte 0 ở đuôi không ghi vào khóa
typedef struct { const char *lang; const u16 *own; u32 han; } Sort; // own: nhóm chữ riêng của tiếng đó; han: bảng mã cho thứ tự chữ Hán
typedef struct {
    const u16 *s; size_t n, i; u32 fl; const Sort *sort;
    const Ce *ascii; Ce q[24]; int qn, qi; u32 count, digits; u8 vowel;
    struct { u32 at; u8 w; } spec[64]; int specs;               // dấu nối, nháy đơn: chỉ phân hạng sau cùng
} CeIter;

static u16 base_letter(u16 u) { // chữ Latin gốc, bỏ dấu; các chữ gạch ngang như đ, ø cũng về chữ gốc
    if (u < 0xC0) return u;
    static const u16 bar[][2] = { { 0xD8, 'O' }, { 0xF8, 'o' }, { 0x110, 'D' }, { 0x111, 'd' }, { 0xD0, 'D' }, { 0xF0, 'd' }, { 0x126, 'H' }, { 0x127, 'h' }, { 0x131, 'i' }, { 0x141, 'L' }, { 0x142, 'l' }, { 0x166, 'T' }, { 0x167, 't' }, { 0x17F, 's' } };
    for (size_t i = 0; i < COUNT(bar); i++) if (bar[i][0] == u) return bar[i][1];
    if (u >= 0x250 && (u < 0x1E00 || u >= 0x1F00)) return u;
    u32 t[18]; uni_split(u, false, t);
    return t[0] < 0x80 ? (u16)t[0] : u;
}
static u16 narrow_char(u16 u) { return u == 0x3000 ? ' ' : u >= 0xff01 && u <= 0xff5e ? u - 0xfee0 : u; }
static bool decimal_char(u16 u) { return u >= '0' && u <= '9'; }
static const char *expansion(u32 u) { // chữ ghép đọc như nhiều chữ
    switch (u) {
    case 0xC6: return "AE"; case 0xE6: return "ae"; case 0xDF: return "ss"; case 0x1E9E: return "SS"; case 0x152: return "OE"; case 0x153: return "oe"; case 0xDE: return "TH"; case 0xFE: return "th";
    default: return NULL;
    }
}
// Mỗi nhóm: chữ gốc rồi các chữ đứng ngay sau nó, là chữ riêng trong bảng chữ cái của tiếng đó
static const Sort sort_table[] = {
    { "vi", u"aăâ dđ eê oôơ uư", 0 }, { "es", u"nñ", 0 }, { "sv", u"zåäö", 0 }, { "fi", u"zåäö", 0 }, { "da", u"zæøå", 0 }, { "nb", u"zæøå", 0 }, { "nn", u"zæøå", 0 }, { "no", u"zæøå", 0 },
    { "pl", u"aą cć eę lł nń oó sś zźż", 0 }, { "cs", u"cč rř sš zž", 0 }, { "sk", u"aä cč oô sš zž", 0 }, { "hu", u"oö uü", 0 }, { "hr", u"cčć dđ sš zž", 0 }, { "bs", u"cčć dđ sš zž", 0 }, { "sl", u"cčć dđ sš zž", 0 },
    { "tr", u"cç gğ hı oö sş uü", 0 }, { "az", u"cç eə gğ hı oö sş uü", 0 }, { "ro", u"aăâ iî sșş tțţ", 0 }, { "is", u"aá dð eé ií oó uú yý zþæöå", 0 }, { "et", u"sšzž wõäöü", 0 }, { "lv", u"cč gģ kķ lļ nņ sš zž", 0 }, { "lt", u"cč sš zž", 0 },
    { "ja", NULL, 932 }, { "zh", NULL, 936 }, { "zh-TW", NULL, 950 }, { "zh-HK", NULL, 950 }, { "zh-MO", NULL, 950 },
};
static const Sort *sort_of(const NlsLoc *l) {
    if (!l || !*l->name) return NULL;
    static __thread const NlsLoc *last; static __thread const Sort *hit; // bảng ngôn ngữ là hằng: nhớ lần tra trước là đủ
    if (l == last) return hit;
    const Sort *r = NULL;
    for (size_t i = 0; i < COUNT(sort_table); i++) { size_t n = strlen(sort_table[i].lang); if (!strncasecmp(l->name, sort_table[i].lang, n) && (!l->name[n] || l->name[n] == '-')) r = &sort_table[i]; }
    last = l; hit = r;
    return r;
}
static const u8 latin_weight[26] = { 0x02, 0x09, 0x0a, 0x1a, 0x21, 0x23, 0x25, 0x2c, 0x32, 0x35, 0x36, 0x48, 0x51, 0x70, 0x7c, 0x7e, 0x89, 0x8a, 0x91, 0x99, 0x9f, 0xa2, 0xa4, 0xa6, 0xa7, 0xa9 };
static u32 three(u32 sm, u32 u) { return sm << 24 | (0x10 + (u >> 12)) << 16 | (2 + (u >> 6 & 63)) << 8 | (2 + (u & 63)); }
static u32 own_letter(const Sort *t, u16 u) { // u là chữ thường. Khác 0: chữ riêng, không tách dấu
    static const u16 cyr[] = u"абвгґдђеєжзѕиіїйјклљмнњопрстћуўфхцчџшщъыьэюя";
    if (u >= 0x430 && u < 0x4A0) for (u32 i = 0; cyr[i]; i++) if (cyr[i] == u) return 0x10u << 24 | (2 + i * 4) << 16;
    if (!t || !t->own || u < 0x80) return 0;
    u32 base = 0, rank = 0;
    for (const u16 *p = t->own; *p; p++) {
        if (*p == ' ') { base = 0; continue; }
        if (!base) { base = *p; rank = 0; continue; }
        if (*p < 0x80) { base = *p; rank = 0; continue; }
        rank++;
        if (*p == u) return 0x0Eu << 24 | (u32)latin_weight[base - 'a'] << 16 | 0xFE00 | (rank + 1);
    }
    return 0;
}
static u8 mark_weight(const Sort *t, u32 m) {
    if (t && !strcmp(t->lang, "vi")) switch (m) { case 0x300: return 2; case 0x309: return 3; case 0x303: return 4; case 0x301: return 5; case 0x323: return 6; } // huyền hỏi ngã sắc nặng
    switch (m) {
    case 0x3099: return 1; case 0x309A: return 2;
    case 0x301: return 0x0C; case 0x300: return 0x0D; case 0x307: return 0x0E; case 0x302: return 0x10; case 0x308: return 0x11; case 0x30C: return 0x12; case 0x306: return 0x13; case 0x304: return 0x15;
    case 0x303: return 0x17; case 0x30A: return 0x18; case 0x328: return 0x19; case 0x327: return 0x1A; case 0x30B: return 0x1B; case 0x309: return 0x1D; case 0x31B: return 0x1E; case 0x323: return 0x20;
    default: return (u8)(0x21 + (m & 31));
    }
}
static u32 symbol_weight(u32 u) {
    static const char order[] = "!\"#%&()*,./:;?@[\\]^_`{|}~";
    if (u == ' ' || u == 0xA0) return 0x07020000;
    if (u >= 9 && u <= 13) return 0x07000000 | (u32)((const u8[]){ 5, 6, 7, 8, 9 })[u - 9] << 16;
    const char *p = u < 0x80 ? strchr(order, (int)u) : NULL;
    if (p) { static const u8 w[] = { 0x1C, 0x1D, 0x1F, 0x21, 0x23, 0x25, 0x27, 0x29, 0x2B, 0x33, 0x35, 0x37, 0x39, 0x3B, 0x3D, 0x3F, 0x41, 0x42, 0x43, 0x44, 0x48, 0x4A, 0x4C, 0x4E, 0x50 }; return 0x07000000 | (u32)w[p - order] << 16; }
    if (u == '+' || (u >= '<' && u <= '>')) return 0x08000000 | (u == '+' ? 3u : u == '<' ? 0x0E : u == '=' ? 0x12 : 0x14) << 16;
    static const u16 money[] = { 0xA4, 0xA2, '$', 0xA3, 0xA5 };
    for (u32 i = 0; i < 5; i++) if (money[i] == u) return 0x0A000000 | (i + 2) << 16;
    u8 k = u < 0x10000 ? uni_type((u16)u) : UK_SO;
    return three(k == UK_SC ? 0x0A : k == UK_SM ? 0x08 : k == UK_P ? 0x07 : 0x0B, u & 0xFFFF);
}
static int kana_index(u16 h, bool *small) { // h: hiragana đã bỏ dấu đục. Vị trí trong bảng năm mươi âm
    static const u8 at[] = { // từ 3041; +100 là chữ nhỏ
        100,0,101,1,102,2,103,3,104,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13,14,14,15,15,16,16,117,17,17,18,18,19,19,20,21,22,23,24,25,25,25,26,26,26,27,27,27,28,28,28,29,29,29,
        30,31,32,33,34,135,35,136,36,137,37,38,39,40,41,42,143,43,44,45,46,47,2,105,108 };
    if (h < 0x3041 || h >= 0x3041 + sizeof at) return -1;
    u8 v = at[h - 0x3041]; *small = v >= 100; return v % 100;
}
static u8 kana_vowel(int i) { return (u8)(i < 35 ? i % 5 : i == 35 ? 0 : i == 36 ? 2 : i == 37 ? 4 : i < 43 ? i - 38 : i == 43 ? 0 : i == 44 ? 1 : i == 45 ? 3 : i == 46 ? 4 : 9) + 1; }
static u32 han_weight(const Sort *t, u32 u) {
    if (t && t->han && u < 0x10000) { // thứ tự trong bảng mã của tiếng đó (âm đọc hoặc số nét)
        u16 w = (u16)u; u8 b[2]; bool bad = false;
        if (nls_enc(t->han, &w, 1, b, 2, '?', &bad) == 2 && !bad) return three(0x80, (u32)b[0] << 8 | b[1]);
        return three(0x81, u);
    }
    return u < 0x10000 ? three(0x80, u) : 0x90u << 24 | (2 + (u >> 14 & 63)) << 16 | (2 + (u >> 7 & 127)) << 8 | (2 + (u & 127));
}
static void ce_push(CeIter *t, u32 prim, u32 dw, u32 cw, u32 kana) { if (t->qn < (int)COUNT(t->q)) t->q[t->qn++] = (Ce){ prim, (u8)(dw > 0xFF ? 0xFF : dw), (u8)cw, (u8)kana, 0 }; }
static void ce_spec(CeIter *t, u8 w) { if (t->specs < (int)COUNT(t->spec)) { t->spec[t->specs].at = t->count; t->spec[t->specs++].w = w; } }
static bool han_char(u32 u) { return (u >= 0x3400 && u < 0xA000) || (u >= 0xF900 && u < 0xFB00) || (u >= 0x20000 && u < 0x3FFFE); }
// Một chữ gốc (đã bỏ dấu) với tổng trọng số dấu
static void ce_letter(CeIter *t, u32 u, u32 dw, u32 cw, u32 kana) {
    bool tr = t->sort && (!strcmp(t->sort->lang, "tr") || !strcmp(t->sort->lang, "az"));
    if (tr && u == 'I') { ce_push(t, own_letter(t->sort, 0x131), dw, cw | 0x10, 0); return; }
    if (tr && u == 0x130) { ce_push(t, 0x0E320000, dw, cw | 0x10, 0); return; }
    u32 lo = u < 0x10000 ? lo16((u16)u) : u, own;
    if (lo != u) cw |= 0x10;
    if (lo >= 'a' && lo <= 'z') { ce_push(t, 0x0Eu << 24 | (u32)latin_weight[lo - 'a'] << 16, dw, cw, 0); return; }
    if (lo >= '0' && lo <= '9') { ce_push(t, 0x0Du << 24 | (lo == '0' ? 3u : 0x1A + 2 * (lo - '1')) << 16, dw, cw, 0); return; }
    if (lo < 0x80) {
        if ((lo == '-' || lo == '\'') && (t->fl & SF_STRING)) { ce_push(t, 0x06000000 | (lo == '-' ? 0x82u : 0x80u) << 16, dw, cw, 0); return; }
        ce_push(t, symbol_weight(lo), dw, cw, 0); return;
    }
    if ((own = own_letter(t->sort, (u16)lo)) && lo < 0x10000) { ce_push(t, own, dw, cw, 0); return; }
    const char *x = expansion(u);
    if (x) { for (; *x; x++) ce_letter(t, (u8)*x, dw, cw & ~0x10u, 0); return; }
    u16 b = lo < 0x250 ? base_letter((u16)lo) : 0;
    if (b < 0x80 && isalpha(b)) { ce_push(t, 0x0Eu << 24 | (u32)latin_weight[(b | 32) - 'a'] << 16, dw + (lo == 0x131 ? 1 : lo == 0xF8 ? 0x1F : 0x1C), cw, 0); return; }
    bool kata = u >= 0x30A1 && u <= 0x30F6, small = false;
    int k = kana_index((u16)(kata ? u - 0x60 : u < 0x10000 ? u : 0), &small);
    if (k >= 0) { t->vowel = kana_vowel(k); ce_push(t, 0x22u << 24 | (2 + (u32)k * 2) << 16, dw, cw, kana | CK_KANA | (small ? CK_SMALL : 0) | (kata ? CK_KATA : 0)); return; }
    if (u == 0x30FC && t->vowel && t->vowel < 10) { ce_push(t, 0x22u << 24 | (2 + (t->vowel - 1u) * 2) << 16, dw + 3, cw, kana | CK_KANA | CK_KATA); return; } // dấu kéo dài đọc như nguyên âm trước nó
    if (han_char(u)) { ce_push(t, han_weight(t->sort, u), dw, cw, 0); return; }
    if (u >= 0x1100 && (u < 0x1200 || (u >= 0xAC00 && u < 0xD7A4))) { ce_push(t, three(0x52, u), dw, cw, 0); return; }
    if (u >= 0x10000) { ce_push(t, 0x0Cu << 24 | (2 + (u >> 14 & 127)) << 16 | (2 + (u >> 7 & 127)) << 8 | (2 + (u & 127)), dw, cw, 0); return; }
    if (lo == 0x3C2) lo = 0x3C3, dw++;
    if (lo >= 0x3B1 && lo <= 0x3C9) { ce_push(t, 0x0Fu << 24 | (2 + (lo - 0x3B1) * 4) << 16, dw, cw, 0); return; }
    u8 kind = uni_type((u16)u);
    if (kind == UK_ND) { u32 d = 0; while (d < 9 && uni_type((u16)(u - d - 1)) == UK_ND) d++; ce_push(t, 0x0Du << 24 | (d ? 0x18 + 2 * d : 3) << 16, dw + 3, cw, 0); return; }
    const UniMap *m = uni_find(uni_compat, COUNT(uni_compat), u);
    if (m) { u32 p[18]; int n = uni_split(u, true, p); for (int i = 0; i < n; i++) if (!uni_class(p[i])) ce_letter(t, p[i], dw, (cw & ~0x10u) | 4, kana); return; }
    if (!kind || kind == UK_CC || kind == UK_CF || kind == UK_CS || (kind >= UK_MN && kind <= UK_ME)) return;
    if (kind <= UK_LO || kind == UK_NL || kind == UK_NO || kind == UK_CO) ce_push(t, three(lo < 0x370 ? 0x0E : lo < 0x400 ? 0x0F : lo < 0x530 ? 0x10 : lo < 0x590 ? 0x11 : lo < 0x600 ? 0x12 : lo < 0x700 ? 0x13 : lo >= 0xE00 && lo < 0xE80 ? 0x1E : kind == UK_CO ? 0xFD : 0x24, lo) | (lo < 0x530 ? 0xE00000 : 0), dw, cw, 0);
    else ce_push(t, symbol_weight(u), dw, cw, 0);
}
MUTEX(ascii_mu);
static void ce_fill(CeIter *t) { // đọc chữ kế tiếp cùng mọi dấu ghép theo sau
    const u16 *s = t->s; size_t n = t->n; u32 u, cw = 2, kana = 0;
    if (t->digits) t->digits--;
    if ((t->fl & SF_NUMBER) && !t->digits && decimal_char(narrow_char(s[t->i]))) { // cả dãy số là một giá trị: độ dài trước, từng chữ số sau
        size_t z = t->i, e; while (z < n && narrow_char(s[z]) == '0') z++;
        for (e = z; e < n && decimal_char(narrow_char(s[e])); ) e++;
        size_t zeros = z - t->i;
        ce_spec(t, (u8)(0xFF - (zeros > 200 ? 200 : zeros)));
        u32 len = (u32)(e - z); ce_push(t, 0x0D010000 | (2 + (len >> 7 & 127)) << 8 | (2 + (len & 127)), 2, 2, 0);
        t->i = z; t->digits = len + 1; return;
    }
    const u16 at = s[t->i];
    if (at < 0x80 && (t->i + 1 >= n || s[t->i + 1] < 0x80)) { // ASCII đứng riêng, không dấu ghép theo sau: tra bảng thay cho cả đoạn dưới
        const Ce *e = &t->ascii[at];
        if (e->prim) { if (!(t->fl & SF_SYMBOL) || e->prim >> 24 >= 0x0D) t->q[t->qn++] = *e; t->i++; return; }
    }
    t->i += w_get(s, n, t->i, &u);
    if (u >= 0xFF01 && u <= 0xFF5E) { u -= 0xFEE0; cw |= 1; }
    else if (u == 0x3000) { u = ' '; cw |= 1; }
    else if (u >= 0xFF61 && u <= 0xFF9D) { u = uni_pool[uni_find(uni_compat, COUNT(uni_compat), u)->at]; kana |= CK_HALF; }
    if ((u == '-' || u == '\'' || u == 0xAD || u == 0x2010 || u == 0x2011) && !(t->fl & SF_STRING)) { if (!(t->fl & SF_SYMBOL)) ce_spec(t, u == '\'' ? 0x80 : u == 0xAD ? 0x81 : 0x82); return; }
    if (u < 0x20 && !(u >= 9 && u <= 13)) { if (u) ce_spec(t, (u8)(3 + u)); return; }
    u32 part[40]; int k = u - 0xAC00u < 11172 ? (part[0] = u, 1) : uni_split(u, false, part);
    while (t->i < n && k < 20) { // dấu rời
        u32 v; size_t step = w_get(s, n, t->i, &v);
        if (v == 0xFF9E || v == 0xFF9F) v = v == 0xFF9E ? 0x3099 : 0x309A;
        if (v < 0x300 || (!uni_class(v) && uni_type((u16)v) != UK_MN)) break;
        k += uni_split(v, false, part + k); t->i += step;
    }
    u32 base = part[0], dw = 2; int first = 1;
    if (uni_class(base)) { base = 0; first = 0; }
    for (int i = first; i < k; i++) { // ghép lại dấu nào tạo thành chữ riêng (ê, ơ, й)
        u32 v = base ? uni_join(base, part[i]) : 0;
        if (v && v < 0x10000 && own_letter(t->sort, lo16((u16)v))) { base = v; part[i] = 0; }
        else if (v == 0x130 && t->sort && (!strcmp(t->sort->lang, "tr") || !strcmp(t->sort->lang, "az"))) { base = v; part[i] = 0; }
    }
    int from = t->qn;
    for (int i = first; i < k; i++) if (part[i] && uni_class(part[i])) dw += mark_weight(t->sort, part[i]);
    if (!base) { ce_push(t, 0, dw, 2, 0); return; }
    ce_letter(t, base, dw, cw, kana);
    for (int i = first; i < k; i++) if (part[i] && !uni_class(part[i])) ce_letter(t, part[i], 2, cw, kana);
    if (t->fl & SF_SYMBOL) { int w = from; for (int i = from; i < t->qn; i++) if (t->q[i].prim >> 24 >= 0x0D || !t->q[i].prim) t->q[w++] = t->q[i]; t->qn = w; }
}
static const Ce *ascii_table(const Sort *sort) { // prim 0: phải đi đường chung (dấu nối, nháy đơn, ký tự điều khiển, chữ I của tiếng Thổ)
    static Ce tab[2][128]; static _Atomic int ready;
    if (!atomic_load_explicit(&ready, memory_order_acquire)) {
        LOCK(ascii_mu);
        if (!ready) {
            for (u32 u = 9; u < 0x7F; u++) {
                if ((u > 13 && u < 0x20) || u == '-' || u == '\'') continue;
                CeIter t; memset(&t, 0, sizeof t); ce_letter(&t, u, 2, 2, 0);
                tab[0][u] = t.q[0]; if (u != 'I') tab[1][u] = t.q[0];
            }
            atomic_store_explicit(&ready, 1, memory_order_release);
        }
        UNLOCK(ascii_mu);
    }
    return tab[sort && (!strcmp(sort->lang, "tr") || !strcmp(sort->lang, "az"))];
}
static bool ce_next(CeIter *t, Ce *e) {
    for (;;) {
        while (t->qi == t->qn) { if (t->i >= t->n) return false; t->qi = t->qn = 0; ce_fill(t); }
        *e = t->q[t->qi++];
        u32 fl = t->fl;
        if (fl & SF_MARK || ((fl & SF_LMARK) && !(e->kana & CK_KANA))) e->dw = 2;
        if (fl & SF_MARK) e->kana &= (u8)~CK_SMALL;
        if (fl & SF_CASE) e->cw &= (u8)~0x10;
        if (fl & SF_WIDTH) { e->cw &= (u8)~1; e->kana &= (u8)~CK_HALF; }
        if (fl & SF_LCASE) e->cw = 2;
        if (fl & SF_KANA) e->kana &= (u8)~CK_KATA;
        if (!e->prim && e->dw == 2) continue;                    // dấu đứng một mình mà đã bỏ qua dấu
        t->count++;
        return true;
    }
}
static int collate(const Sort *sort, const u16 *a, size_t n, const u16 *b, size_t m, u32 fl) { // 1 nhỏ hơn, 2 bằng, 3 lớn hơn
    if (n == m && !memcmp(a, b, n * 2)) return 2;
    CeIter x, y; x.s = a; x.n = n; y.s = b; y.n = m;
    x.i = y.i = 0; x.fl = y.fl = fl; x.sort = y.sort = sort; x.qn = x.qi = y.qn = y.qi = x.specs = y.specs = 0; x.count = y.count = x.digits = y.digits = 0; x.vowel = y.vowel = 0; x.ascii = y.ascii = ascii_table(sort);
    int dw = 0, cw = 0, small = 0, kata = 0, half = 0;
    for (;;) {
        Ce p, q; bool have = ce_next(&x, &p), more = ce_next(&y, &q);
        if (!have || !more) { if (have != more) return have ? 3 : 1; break; }
        if (p.prim != q.prim) return p.prim < q.prim ? 1 : 3;
        if (!dw) dw = (int)p.dw - q.dw;
        if (!cw) cw = (int)p.cw - q.cw;
        if (!small) small = (q.kana & CK_SMALL) - (p.kana & CK_SMALL); // chữ nhỏ, katakana, nửa cỡ đều đứng trước
        if (!kata) kata = (q.kana & CK_KATA) - (p.kana & CK_KATA);
        if (!half) half = (q.kana & CK_HALF) - (p.kana & CK_HALF);
    }
    int d = dw ? dw : cw ? cw : small ? small : kata ? kata : half;
    for (int i = 0; !d; i++) { // dấu nối ở vị trí sớm hơn thì lớn hơn
        if (i >= x.specs || i >= y.specs) { d = x.specs - y.specs; break; }
        d = x.spec[i].at != y.spec[i].at ? (x.spec[i].at < y.spec[i].at ? 1 : -1) : (int)x.spec[i].w - y.spec[i].w;
    }
    return d < 0 ? 1 : d ? 3 : 2;
}
static size_t key_level(u8 *o, const Ce *e, size_t n, int what) { // một bậc của khóa: giá trị mặc định ở đuôi thì bỏ
    #define KEY_BYTE(x) (what == 0 ? (x).dw : what == 1 ? (x).cw : (x).kana & what ? 0xC4 : 0xE4)
    while (n && KEY_BYTE(e[n - 1]) == (what < 2 ? 2 : 0xE4)) n--;
    for (size_t i = 0; i < n; i++) o[i] = (u8)KEY_BYTE(e[i]);
    #undef KEY_BYTE
    return n;
}
static size_t sort_key(const Sort *sort, const u16 *s, size_t n, u32 fl, u8 **out) { // so bằng memcmp cho cùng thứ tự với collate
    CeIter t; memset(&t, 0, sizeof t); t.s = s; t.n = n; t.fl = fl; t.sort = sort; t.ascii = ascii_table(sort);
    size_t cap = n * 2 + 64, k = 0, c = 0; Ce *e = malloc(cap * sizeof *e);
    while (ce_next(&t, &e[c])) if (++c == cap) e = realloc(e, (cap *= 2) * sizeof *e);
    u8 *o = *out = malloc(c * 9 + (size_t)t.specs * 4 + 32); bool kana = false;
    for (size_t i = 0; i < c; i++) { for (u32 p = e[i].prim; p; p <<= 8) o[k++] = (u8)(p >> 24); kana |= e[i].kana & CK_KANA; }
    o[k++] = 1; k += key_level(o + k, e, c, 0);
    o[k++] = 1; k += key_level(o + k, e, c, 1);
    o[k++] = 1;
    if (kana) { k += key_level(o + k, e, c, CK_SMALL); o[k++] = 0xFF; o[k++] = 2; k += key_level(o + k, e, c, CK_KATA); o[k++] = 0xFF; k += key_level(o + k, e, c, CK_HALF); o[k++] = 0xFF; }
    o[k++] = 1;
    for (int i = 0; i < t.specs; i++) { u32 at = 0xFFFF - t.spec[i].at % 0xFE00; if (!(at & 0xFF)) at |= 1; o[k++] = (u8)(at >> 8); o[k++] = (u8)at; o[k++] = t.spec[i].w; o[k++] = 0x12; }
    o[k++] = 0; free(e); return k;
}
static bool sort_flags(u32 fl) { return !(fl & ~(0x3Fu | SF_STRING | SF_KANA | SF_WIDTH | SF_CASING | 0x40000000u)); }
static u64 compare_w(Cpu *c, const Sort *t, u32 fl, const u16 *a, i32 n, const u16 *b, i32 m) {
    if (!a || !b || n < -1 || m < -1) return fail(c, E_PARAM);
    if (!sort_flags(fl)) return fail(c, E_BADFLAGS);
    return (u64)collate(t, a, n < 0 ? wlen(a) : (size_t)n, b, m < 0 ? wlen(b) : (size_t)m, fl);
}
static i32 widen_ascii(const char *s, i32 n, u16 *o, i32 cap) { // -1: có chữ ngoài ASCII hoặc quá dài
    i32 i = 0;
    for (; n < 0 ? s[i] != 0 : i < n; i++) { if (i == cap || s[i] & 0x80) return -1; o[i] = (u8)s[i]; }
    return i;
}
static u64 compare_a(Cpu *c, const Sort *t, u32 fl, const char *a, i32 n, const char *b, i32 m) {
    if (!a || !b || n < -1 || m < -1) return fail(c, E_PARAM);
    if (!sort_flags(fl)) return fail(c, E_BADFLAGS);
    u16 x[128], y[128]; const i32 i = widen_ascii(a, n, x, 128), j = i < 0 ? -1 : widen_ascii(b, m, y, 128);
    if (j >= 0) return (u64)collate(t, x, (size_t)i, y, (size_t)j, fl);
    size_t p = a2w(a, n, NULL, 0) + 1, q = a2w(b, m, NULL, 0) + 1; u16 small[512], *w = p + q <= 512 ? small : malloc((p + q) * 2); a2w(a, n, w, p); a2w(b, m, w + p, q);
    int r = collate(t, w, p - 1, w + p, q - 1, fl); if (w != small) free(w); return (u64)r;
}
static const NlsLoc *loc_of(Cpu *c, int i, bool named);
#define SORT_ARG(named) const NlsLoc *l = loc_of(c, 0, named); if (!l) return fail(c, E_PARAM)
F(CompareStringW) { SORT_ARG(false); return compare_w(c, sort_of(l), U32(1), P(u16, 2), I32(3), P(u16, 4), I32(5)); }
F(CompareStringEx) { SORT_ARG(true); return compare_w(c, sort_of(l), U32(1), P(u16, 2), I32(3), P(u16, 4), I32(5)); }
F(CompareStringA) { SORT_ARG(false); return compare_a(c, sort_of(l), U32(1), P(char, 2), I32(3), P(char, 4), I32(5)); }
static int ordinal(const u16 *a, size_t n, const u16 *b, size_t m, bool ci) {
    for (size_t i = 0; i < n && i < m; i++) { u16 x = ci ? up16(a[i]) : a[i], y = ci ? up16(b[i]) : b[i]; if (x != y) return x < y ? -1 : 1; }
    return (n > m) - (n < m);
}
F(CompareStringOrdinal) { const u16 *a = P(u16, 0), *b = P(u16, 2); if (!a || !b || I32(1) < -1 || I32(3) < -1) return fail(c, E_PARAM); return (u64)(2 + ordinal(a, I32(1) < 0 ? wlen(a) : (size_t)I32(1), b, I32(3) < 0 ? wlen(b) : (size_t)I32(3), U32(4))); }
F(FindStringOrdinal) {
    u32 fl = U32(0); const u16 *a = P(u16, 1), *b = P(u16, 3); i64 n = I32(2) < 0 ? (i64)wlen(a) : I32(2), m = I32(4) < 0 ? (i64)wlen(b) : I32(4);
    set_err(c, 0);
    if (fl & 0xA00000) { for (i64 i = n - m; i >= 0; i--) if (!ordinal(a + i, (size_t)m, b, (size_t)m, U32(5))) return (u64)i; } // FIND_FROMEND
    else for (i64 i = 0; i + m <= n; i++) if (!ordinal(a + i, (size_t)m, b, (size_t)m, U32(5))) return (u64)i;
    return BAD32;
}
// Tìm b ngay tại a[0]: trả số ô khớp, -1 nếu không. Không dừng giữa một chữ và dấu ghép của nó
static i64 find_at(const Sort *sort, const u16 *a, size_t n, const u16 *b, size_t m, u32 fl) {
    CeIter x, y; memset(&x, 0, sizeof x); memset(&y, 0, sizeof y); x.s = a; x.n = n; y.s = b; y.n = m; x.fl = y.fl = fl; x.sort = y.sort = sort; x.ascii = y.ascii = ascii_table(sort);
    Ce p, q;
    while (ce_next(&y, &q)) if (!ce_next(&x, &p) || memcmp(&p, &q, sizeof p)) return -1;
    // Mẫu kết thúc bằng dấu nối, nháy đơn (không có trọng số riêng): nguồn phải ăn đúng các dấu ấy, như "-h" bắt đầu bằng "-"
    while (x.specs < y.specs && x.qi == x.qn && x.i < x.n) { x.qi = x.qn = 0; ce_fill(&x); }
    if (x.qi != x.qn || x.specs != y.specs) return -1;
    for (int i = 0; i < x.specs; i++) if (x.spec[i].at != y.spec[i].at || x.spec[i].w != y.spec[i].w) return -1;
    return (i64)x.i;
}
static u64 find_nls(Cpu *c, const Sort *t, i32 *found) {
    u32 fl = U32(1), how = fl & 0xF00000, cmp = fl & 0x0F0F003Fu; const u16 *a = P(u16, 2), *b = P(u16, 4);
    if (!a || !b || I32(3) < -1 || I32(5) < -1) return failv(c, E_PARAM, BAD32);
    if (how & (how - 1)) return failv(c, E_BADFLAGS, BAD32);
    i64 n = I32(3) < 0 ? (i64)wlen(a) : I32(3), m = I32(5) < 0 ? (i64)wlen(b) : I32(5); bool back = fl & 0xA00000;
    set_err(c, 0);
    for (i64 k = 0; k <= n; k++) {
        i64 i = back ? n - k : k, r;
        if (i && i < n && uni_class(a[i])) continue;
        if ((r = find_at(t, a + i, (size_t)(n - i), b, (size_t)m, cmp)) >= 0 && !((fl & 0x200000) && i + r != n)) { if (found) *found = (i32)r; return (u64)i; }
        if (fl & 0x100000) break;                                // FIND_STARTSWITH
    }
    return BAD32;
}

// ---- đổi dạng chữ ----
static u16 linguistic_up(u16 u) { // chữ hoa chỉ có khi viết hoa theo ngôn ngữ, bảng của tên tệp không đổi
    static const u16 t[][2] = { { 0xB5, 0x39C }, { 0x131, 'I' }, { 0x17F, 'S' }, { 0x3C2, 0x3A3 }, { 0x3D0, 0x392 }, { 0x3D1, 0x398 }, { 0x3D5, 0x3A6 }, { 0x3D6, 0x3A0 }, { 0x3F0, 0x39A }, { 0x3F1, 0x3A1 }, { 0x3F5, 0x395 }, { 0x1E9B, 0x1E60 }, { 0x1FBE, 0x399 } };
    for (size_t i = 0; i < COUNT(t); i++) if (t[i][0] == u) return t[i][1];
    return up16(u);
}
static u16 title_letter(u16 u) { u = up16(u); return u == 0x1C4 || u == 0x1C7 || u == 0x1CA || u == 0x1F1 ? (u16)(u + 1) : u; }
static size_t wide_letter(const u16 *s, size_t n, size_t i, u16 *o) { // nửa cỡ sang cả cỡ, ghép dấu đục của kana. Trả số ô đã đọc
    u16 u = s[i];
    if (u == ' ') u = 0x3000; else if (u >= 0x21 && u <= 0x7E) u += 0xFEE0;
    else for (size_t k = 0; k < COUNT(uni_width); k++) if (uni_width[k][0] == u) { u = uni_width[k][1]; break; }
    *o = u;
    if (s[i] >= 0xFF66 && s[i] <= 0xFF9D && i + 1 < n && (s[i + 1] == 0xFF9E || s[i + 1] == 0xFF9F)) { u32 v = uni_join(u, s[i + 1] == 0xFF9E ? 0x3099 : 0x309A); if (v) { *o = (u16)v; return 2; } }
    return 1;
}
static size_t half_letter(u16 u, u16 *o) { // cả cỡ sang nửa cỡ. Trả số ô đã ghi
    u32 p[18]; int n = 1; p[0] = u;
    if (u >= 0x30A1 && u <= 0x30FE) n = uni_split(u, false, p);
    for (int i = 0; i < n; i++) {
        o[i] = p[i] == 0x3099 ? 0xFF9E : p[i] == 0x309A ? 0xFF9F : narrow_char((u16)p[i]);
        for (size_t k = 0; k < COUNT(uni_width); k++) if (uni_width[k][1] == p[i]) { o[i] = uni_width[k][0]; break; }
    }
    return (size_t)n;
}
static u64 lcmap(Cpu *c, const Sort *sort, u32 fl, const u16 *s, i32 n, u16 *o, i32 cap, bool turkic) {
    if (!s || !n || n < -1 || cap < 0 || (cap && !o)) return fail(c, E_PARAM);
    u32 kana = fl & 0x300000, width = fl & 0xC00000, what = fl & 0x06F40F00u;
    if (!what || kana == 0x300000 || width == 0xC00000 || (fl & 0x06000000) == 0x06000000 || ((fl & 0x40400) && (fl & 0x06F00B00))) return fail(c, E_BADFLAGS);
    size_t len = n < 0 ? wlen(s) + 1 : (size_t)n;
    if (fl & 0x40400) { // LCMAP_SORTKEY, LCMAP_HASH: cap tính bằng byte
        u8 *q; size_t m = n < 0 ? len - 1 : len, need = sort_key(sort, s, m, fl & 0x3103F, &q); u32 h = 2166136261u;
        if (fl & 0x40000) { for (size_t i = 0; i < need; i++) h = (h ^ q[i]) * 16777619u; free(q); q = malloc(4); memcpy(q, &h, 4); need = 4; }
        bool fits = (size_t)cap >= need;
        if (cap && fits) memcpy(o, q, need);
        free(q); return cap && !fits ? fail(c, E_SMALLBUF) : need;
    }
    bool same = !width, word = true, ling = fl & 0x1000000;
    if (!cap && same) return len;
    if (same && (size_t)cap < len) return fail(c, E_SMALLBUF);
    u16 *t = same ? o : malloc(len * 3 * 2); size_t k = 0;
    for (size_t i = 0; i < len;) {
        u16 u; if (width == 0x800000) i += wide_letter(s, len, i, &u); else u = s[i++];
        if ((fl & 0x300) == 0x300) { u16 v = word ? title_letter(u) : lo16(u); word = !(ctype1(u) & 0x100); u = v; }
        else if (fl & 0x200) u = turkic && u == 'i' ? 0x130 : ling ? linguistic_up(u) : up16(u);
        else if (fl & 0x100) u = turkic && u == 'I' ? 0x131 : ling && u == 0x130 ? 'i' : lo16(u);
        if ((fl & 0x200000) && ((u >= 0x3041 && u <= 0x3096) || u == 0x309D || u == 0x309E)) u += 0x60; // sang katakana
        if ((fl & 0x100000) && ((u >= 0x30A1 && u <= 0x30F6) || u == 0x30FD || u == 0x30FE)) u -= 0x60;
        size_t at = k;
        if (width == 0x400000) k += half_letter(u, t + k); else t[k++] = u;
        if (fl & 0x800) for (; at < k; at++) t[at] = (u16)(t[at] >> 8 | t[at] << 8);
    }
    if (same) return k;
    bool fits = (size_t)cap >= k;
    if (cap && fits) memcpy(o, t, k * 2);
    free(t); return cap && !fits ? fail(c, E_SMALLBUF) : k;
}
static bool turkic_case(const NlsLoc *l, u32 flags) { u32 id = l->lcid & 1023; return (flags & 0x1000000) && (id == 31 || id == 44); }
F(LCMapStringW) { SORT_ARG(false); return lcmap(c, sort_of(l), U32(1), P(u16, 2), I32(3), P(u16, 4), I32(5), turkic_case(l, U32(1))); }
F(LCMapStringEx) { SORT_ARG(true); return lcmap(c, sort_of(l), U32(1), P(u16, 2), I32(3), P(u16, 4), I32(5), turkic_case(l, U32(1))); }
F(LCMapStringA) {
    SORT_ARG(false);
    const char *s = P(char, 2); i32 n = I32(3), cap = I32(5); if (!s || !n || n < -1 || cap < 0) return fail(c, E_PARAM);
    size_t len = n < 0 ? strlen(s) + 1 : (size_t)n, k = dec8(s, len, NULL, 0, NULL, NULL); u16 *t = malloc((k + 1) * 8), *q = t + k + 1; u64 r;
    dec8(s, len, t, k, NULL, NULL);
    if (U32(1) & 0x40400) r = lcmap(c, sort_of(l), U32(1), t, n < 0 ? -1 : (i32)k, P(u16, 4), cap, false);
    else if ((r = lcmap(c, sort_of(l), U32(1), t, (i32)k, q, (i32)(k * 3), turkic_case(l, U32(1))))) { r = enc8(q, r, cap ? P(char, 4) : NULL, (size_t)cap, NULL, NULL); if (cap && r > (u64)cap) r = fail(c, E_SMALLBUF); }
    free(t); return r;
}
static u16 digit_letter(u16 u) { // mọi chữ số thập phân, chỉ số trên và số trong vòng về '0'..'9'
    if (u < 0x80) return u;
    if (uni_type(u) == UK_ND) { u16 d = 0; while (d < 9 && uni_type((u16)(u - d - 1)) == UK_ND) d++; return '0' + d; }
    u32 p[18]; return uni_type(u) == UK_NO && uni_split(u, true, p) == 1 && p[0] >= '0' && p[0] <= '9' ? (u16)p[0] : u;
}
static u16 *fold_text(u32 fl, const u16 *s, size_t n, size_t *len) {
    u16 *o = malloc((n * 18 + 1) * 2); size_t k = 0; i64 bad;
    if (fl & 0x60) { u16 *t = uni_normal(s, n, fl & 0x20, false, &k, &bad); free(o); o = malloc((k * 18 + 1) * 2); memcpy(o, t, k * 2); free(t); }
    else { memcpy(o, s, n * 2); k = n; }
    if (fl & 0x2090) {
        u16 *t = malloc((k * 18 + 1) * 2); size_t m = 0;
        for (size_t i = 0; i < k; i++) {
            u16 u = o[i]; u32 p[18]; const char *x = fl & 0x2000 ? expansion(u) : NULL; const UniMap *z = (fl & 0x10) || ((fl & 0x2000) && u >= 0xFB00 && u <= 0xFB06) ? uni_find(uni_compat, COUNT(uni_compat), u) : NULL;
            if (fl & 0x80) u = digit_letter(u);
            if (x) while (*x) t[m++] = (u8)*x++;
            else if (z) { int q = uni_split(u, true, p); for (int j = 0; j < q; j++) t[m++] = (u16)p[j]; }
            else t[m++] = u;
        }
        free(o); o = t; k = m;
    }
    *len = k; return o;
}
F(FoldStringW) {
    const u16 *s = P(u16, 1); u32 fl = U32(0); i32 n = I32(2), cap = I32(4); if (!s || !n || n < -1 || cap < 0 || s == P(u16, 3)) return fail(c, E_PARAM);
    if (!fl || (fl & ~0x20F0u) || (fl & 0x60) == 0x60 || ((fl & 0x2000) && (fl & 0x60))) return fail(c, E_BADFLAGS);
    size_t k; u16 *t = fold_text(fl, s, n < 0 ? wlen(s) + 1 : (size_t)n, &k); bool fits = (size_t)cap >= k;
    if (cap && fits) memcpy(P(u16, 3), t, k * 2);
    free(t); return cap && !fits ? fail(c, E_SMALLBUF) : k;
}
static bool normal_form(u32 f) { return f == 1 || f == 2 || f == 5 || f == 6; }
F(IsNormalizedString) {
    const u16 *s = P(u16, 1); i32 n = I32(2); size_t len, k; i64 bad; if (!s || n < -1 || !normal_form(U32(0))) return fail(c, E_PARAM);
    len = n < 0 ? wlen(s) : (size_t)n; u16 *t = uni_normal(s, len, U32(0) & 1, U32(0) & 4, &k, &bad); bool ok = k == len && !memcmp(t, s, k * 2); free(t);
    set_err(c, bad >= 0 ? E_NOUNICODE : 0); return ok && bad < 0;
}
F(NormalizeString) { // thiếu chỗ thì trả số âm của cỡ cần
    const u16 *s = P(u16, 1); i32 n = I32(2), cap = I32(4); size_t k; i64 bad; if (!s || n < -1 || cap < 0 || !normal_form(U32(0))) return fail(c, E_PARAM);
    u16 *t = uni_normal(s, n < 0 ? wlen(s) + 1 : (size_t)n, U32(0) & 1, U32(0) & 4, &k, &bad); u64 r = k;
    if (bad >= 0) { set_err(c, E_NOUNICODE); r = (u32)-(i32)bad; }
    else if (cap && (size_t)cap < k) { set_err(c, E_SMALLBUF); r = (u32)-(i32)k; }
    else { if (cap) memcpy(P(u16, 3), t, k * 2); set_err(c, 0); }
    free(t); return r;
}

// ---- số liệu ngôn ngữ, ngày giờ, số và tiền ----
static const char *loc_value(const NlsLoc *l, u32 id, char *b, size_t cap); // nt_core.c. NULL: không có mục này
static char *loc_room(void) { static __thread char ring[8][400]; static __thread u32 at; return ring[at++ & 7]; } // đủ cho một biểu thức
#define LOC(l, id) loc_value(l, id, loc_room(), 400)
static bool lang_is(const NlsLoc *l, const char *s) { size_t n = strlen(s); return !strncasecmp(l->name, s, n) && (!l->name[n] || l->name[n] == '-'); }
static const char *era_name(const NlsLoc *l) {
    static const char *const t[][2] = { { "ja", "西暦" }, { "zh-TW", "西元" }, { "zh-HK", "公元" }, { "zh", "公元" }, { "ko", "서기" }, { "de", "n. Chr." }, { "fr", "ap. J.-C." }, { "es", "d. C." }, { "it", "d.C." }, { "pt", "d.C." }, { "nl", "n.Chr." },
        { "ru", "н.э." }, { "uk", "н.е." }, { "pl", "n.e." }, { "cs", "n. l." }, { "sv", "e.Kr." }, { "da", "e.Kr." }, { "nb", "e.Kr." }, { "fi", "jKr." }, { "tr", "MS" }, { "hu", "i. sz." }, { "th", "พ.ศ." } };
    for (size_t i = 0; i < COUNT(t); i++) if (lang_is(l, t[i][0])) return t[i][1];
    return "A.D.";
}
static const char *genitive(const NlsLoc *l, int m) { // tên tháng khi đi kèm ngày, ở các tiếng Slav
    static const char *const ru[] = { "января", "февраля", "марта", "апреля", "мая", "июня", "июля", "августа", "сентября", "октября", "ноября", "декабря" };
    static const char *const uk[] = { "січня", "лютого", "березня", "квітня", "травня", "червня", "липня", "серпня", "вересня", "жовтня", "листопада", "грудня" };
    static const char *const pl[] = { "stycznia", "lutego", "marca", "kwietnia", "maja", "czerwca", "lipca", "sierpnia", "września", "października", "listopada", "grudnia" };
    static const char *const cs[] = { "ledna", "února", "března", "dubna", "května", "června", "července", "srpna", "září", "října", "listopadu", "prosince" };
    return lang_is(l, "ru") ? ru[m] : lang_is(l, "uk") ? uk[m] : lang_is(l, "pl") ? pl[m] : lang_is(l, "cs") ? cs[m] : NULL;
}
static size_t utf8_first(const char *s) { u32 u; return *s ? (size_t)utf8_get((const u8 *)s, strlen(s), &u, NULL) : 0; }
static void picture(const NlsLoc *l, const char *f, const St *s, char *o, size_t cap, bool date, u32 flags) { // mẫu ngày giờ của Windows, phần chữ trong '...'
    size_t n = 0; bool skip = false, day = false; int year = s->year;
    for (const char *p = f; date && *p; p++) { if (*p == '\'') { while (p[1] && *++p != '\'') {} continue; } if (*p == 'd') { int k = 1; while (p[k] == 'd') k++; day |= k < 3; p += k - 1; } }
    if (date && !strcmp(LOC(l, 0x1009), "7")) year += 543;       // lịch Phật giáo
    #define OUT(...) (n += (size_t)snprintf(o + n, n < cap ? cap - n : 0, __VA_ARGS__), n = n < cap ? n : cap - 1)
    while (*f) {
        char ch = *f; int k = 0;
        if (skip && ch == ' ') { f++; continue; }
        skip = false;
        if (ch == '\'') { for (f++; *f; f++) { if (*f == '\'') { if (f[1] != '\'') { f++; break; } f++; } OUT("%c", *f); } continue; }
        while (f[k] == ch) k++;
        if (!date && ch == 'h' && (flags & 8)) ch = 'H';
        const char *two = k == 1 ? "%d" : "%02d";
        if (date && ch == 'd') { if (k < 3) OUT(two, s->day); else OUT("%s", LOC(l, (k == 3 ? 0x31u : 0x2Au) + (s->dow + 6) % 7)); }
        else if (date && ch == 'M') {
            int m = (s->month + 11) % 12; const char *g = k > 3 && day ? genitive(l, m) : NULL;
            if (k < 3) OUT(two, s->month); else OUT("%s", g ? g : LOC(l, (k == 3 ? 0x44u : 0x38u) + (u32)m));
        }
        else if (date && ch == 'y') { if (k < 3) OUT(two, year % 100); else OUT("%04d", year); }
        else if (date && ch == 'g') OUT("%s", era_name(l));
        else if (!date && ch == 'h') OUT(two, (s->hour + 11) % 12 + 1);
        else if (!date && ch == 'H') OUT(two, s->hour);
        else if (!date && ch == 'm') OUT(two, s->min);
        else if (!date && ch == 's') OUT(two, s->sec);
        else if (!date && ch == 't') {
            const char *t = flags & 4 ? "" : LOC(l, s->hour < 12 ? 0x28 : 0x29);
            if (*t) OUT("%.*s", (int)(k == 1 ? utf8_first(t) : strlen(t)), t);
            else if (!n) skip = true;                            // không có SA/CH thì khoảng trắng cạnh nó cũng mất
            else while (n && o[n - 1] == ' ') n--;
        }
        else OUT("%.*s", k, f);
        f += k;
    }
    o[n] = 0;
    #undef OUT
}
static void cut_time(char *f, bool minutes) { // bỏ giây, hoặc cả phút, kể cả dấu ngăn đứng trước
    size_t from = 0, to = 0; bool quote = false;
    for (size_t i = 0; f[i]; i++) {
        if (f[i] == '\'') { quote = !quote; continue; }
        if (quote) continue;
        if (f[i] == 'h' || f[i] == 'H' || (!minutes && f[i] == 'm')) from = i + 1;
        if (f[i] == 's' || (minutes && f[i] == 'm')) to = i + 1;
    }
    if (to > from) memmove(f + from, f + to, strlen(f + to) + 1);
}
static u64 date_time(Cpu *c, bool date, bool named, int fi, int oi, bool w) { // fi, oi: số thứ tự tham số mẫu và vùng ra
    const NlsLoc *l = loc_of(c, 0, named); u32 flags = U32(1), kind = flags & 0x8B; const St *s = P(St, 2);
    STR(f, fi); char o[1024], own[400]; St now;
    if (!l || I32(oi + 1) < 0) return fail(c, E_PARAM);
    if (date && ((kind & (kind - 1)) || (kind & 0x80) || (f && kind) || (flags & 0x3FFFFF00))) return fail(c, E_BADFLAGS);
    if (!date && (flags & 0x3FFFFFF0)) return fail(c, E_BADFLAGS);
    if (!s) { now = ft_st(now_ft() + (u64)(tz_off() * 10000000)); s = &now; }
    else if (date ? !st_valid(&(St){ s->year, s->month, 0, s->day, 0, 0, 0, 0 }) : s->hour > 23 || s->min > 59 || s->sec > 59) return fail(c, E_PARAM);
    else { now = *s; if (date) now.dow = ft_st(st_ft(&(St){ s->year, s->month, 0, s->day, 0, 0, 0, 0 })).dow; s = &now; }
    if (!f) {
        snprintf(own, sizeof own, "%s", LOC(l, date ? flags & 2 ? 0x20 : flags & 8 ? 0x1006 : 0x1F : 0x1003));
        if (!date && (flags & 3)) cut_time(own, flags & 1);
        f = own;
    }
    picture(l, f, s, o, sizeof o, date, flags);
    return nls_out(c, P(void, oi), I32(oi + 1), o, w);
}
AW(GetDateFormat) { return date_time(c, true, false, 3, 4, w); }
AW(GetTimeFormat) { return date_time(c, false, false, 3, 4, w); }
F(GetDateFormatEx) { return date_time(c, true, true, 3, 4, true); }
F(GetTimeFormatEx) { return date_time(c, false, true, 3, 4, true); }

static bool number_valid(const char *s) {
    if (!s) return false;
    if (*s == '-') s++;
    size_t n = strspn(s, "0123456789");
    s += n;
    if (*s == '.') { s++; size_t f = strspn(s, "0123456789"); n += f; s += f; }
    return n && !*s;
}
typedef struct { u32 digits, lead, neg, pos; const char *dot, *sep, *sign; u8 group[8]; int groups; bool repeat; } NumFmt;
static void group_text(NumFmt *f, const char *s) { // "3;2;0": 0 ở cuối là lặp lại nhóm trước nó
    for (f->groups = 0, f->repeat = false; *s; s += *s == ';') { u32 v = 0; while (*s >= '0' && *s <= '9') v = v * 10 + (u32)(*s++ - '0'); if (v && f->groups < 8) f->group[f->groups++] = (u8)v; else if (!v) f->repeat = f->groups > 0; if (*s && *s != ';') break; }
}
static u64 number_format(Cpu *c, const NlsLoc *l, const char *in, const u8 *f, void *o, i32 cap, bool w, bool money) {
    static const char *const neg_num[] = { "(n)", "-n", "- n", "n-", "n -" }, *const pos_cur[] = { "$n", "n$", "$ n", "n $" };
    static const char *const neg_cur[] = { "($n)", "-$n", "$-n", "$n-", "(n$)", "-n$", "n-$", "n$-", "-n $", "-$ n", "n $-", "$ n-", "$ -n", "n- $", "($ n)", "(n $)" };
    if (!l || cap < 0 || !number_valid(in)) return fail(c, E_PARAM);
    if (f && (U32(1) & 0x3FFFFFFF || U32(1) & 0x80000000u)) return fail(c, E_BADFLAGS);
    char dot[32], sep[32], sign[32], cur[64]; NumFmt k = { .dot = dot, .sep = sep, .sign = sign };
    snprintf(sign, sizeof sign, "%s", LOC(l, 0x51)); snprintf(cur, sizeof cur, "%s", LOC(l, 0x14));
    if (f) {
        const u32 *v = (const u32 *)(const void *)f; const u64 *p = (const u64 *)(const void *)(f + 16);
        k.digits = v[0]; k.lead = v[1]; k.neg = v[8]; k.pos = money ? v[9] : 0;
        if (k.digits > 9 || k.lead > 1 || k.neg > (money ? 15u : 4u) || k.pos > 3 || !p[0] || !p[1] || (money && !p[3])) return fail(c, E_PARAM);
        if (w) { w2a((const u16 *)p[0], -1, dot, sizeof dot); w2a((const u16 *)p[1], -1, sep, sizeof sep); if (money) w2a((const u16 *)p[3], -1, cur, sizeof cur); }
        else { snprintf(dot, sizeof dot, "%s", (const char *)p[0]); snprintf(sep, sizeof sep, "%s", (const char *)p[1]); if (money) snprintf(cur, sizeof cur, "%s", (const char *)p[3]); }
        char g[24], g2[48]; int n = 0; snprintf(g, sizeof g, "%u", v[2]);
        for (int i = 0; g[i]; i++) { if (i) g2[n++] = ';'; g2[n++] = g[i]; }
        g2[n] = 0; group_text(&k, g2); k.repeat = v[2] % 10 != 0;  // 3 và 32 lặp nhóm cuối, 30 thì không
    } else {
        #define NUM(id) ((u32)strtoul(LOC(l, id), NULL, 10))
        k.digits = NUM(money ? 0x19 : 0x11); k.lead = NUM(0x12); k.neg = NUM(money ? 0x1C : 0x1010); k.pos = NUM(0x1B);
        #undef NUM
        snprintf(dot, sizeof dot, "%s", LOC(l, money ? 0x16 : 0xE)); snprintf(sep, sizeof sep, "%s", LOC(l, money ? 0x17 : 0xF)); group_text(&k, LOC(l, money ? 0x18 : 0x10));
        if (k.neg > (money ? 15u : 4u)) k.neg = 1;
        if (k.pos > 3) k.pos = 0;
    }
    bool neg = *in == '-'; in += neg;
    while (*in == '0') in++;
    size_t ip = strcspn(in, "."), fp = in[ip] ? strlen(in + ip + 1) : 0, n = 0, total = 1 + ip + k.digits;
    char *d = malloc(total + 1), *x = malloc(total * 40 + 256); // d: chữ số đã làm tròn, có một số 0 dự phòng ở đầu
    d[0] = '0'; memcpy(d + 1, in, ip);
    for (size_t i = 0; i < k.digits; i++) d[1 + ip + i] = i < fp ? in[ip + 1 + i] : '0';
    if (fp > k.digits && in[ip + 1 + k.digits] >= '5') { size_t i = total; while (d[--i] == '9') d[i] = '0'; d[i]++; }
    bool zero = true; for (size_t i = 0; i < total; i++) zero &= d[i] == '0';
    if (zero) neg = false;
    char *a = d; size_t in_n = ip + 1; if (*a == '0') a++, in_n--;
    for (const char *p = neg ? (money ? neg_cur : neg_num)[k.neg] : money ? pos_cur[k.pos] : "n"; *p; p++) {
        if (*p == '$') n += (size_t)sprintf(x + n, "%s", cur);
        else if (*p == '-') n += (size_t)sprintf(x + n, "%s", sign);
        else if (*p != 'n') x[n++] = *p;
        else {
            if (!in_n && (k.lead || !k.digits)) x[n++] = '0';
            for (size_t i = 0; i < in_n; i++) {
                size_t left = in_n - i, at = 0; bool cut = false;
                for (int g = 0; g < k.groups && at < left; g++) { at += k.group[g]; cut |= at == left; }
                while (k.repeat && k.groups && at < left) { at += k.group[k.groups - 1]; cut |= at == left; }
                if (i && cut) n += (size_t)sprintf(x + n, "%s", sep);
                x[n++] = a[i];
            }
            if (k.digits) n += (size_t)sprintf(x + n, "%s%.*s", dot, (int)k.digits, a + in_n);
        }
    }
    x[n] = 0; u64 r = nls_out(c, o, cap, x, w); free(d); free(x); return r;
}
AW(GetNumberFormat) { STR(s, 2); return number_format(c, loc_of(c, 0, false), s, P(u8, 3), P(void, 4), I32(5), w, false); }
AW(GetCurrencyFormat) { STR(s, 2); return number_format(c, loc_of(c, 0, false), s, P(u8, 3), P(void, 4), I32(5), w, true); }
F(GetNumberFormatEx) { bool w = true; STR(s, 2); return number_format(c, loc_of(c, 0, true), s, P(u8, 3), P(void, 4), I32(5), true, false); }

// Lịch: chỉ có lịch Gregory (và lịch Phật giáo ở Thái Lan), lấy từ số liệu ngôn ngữ
static u64 calendar_info(Cpu *c, const NlsLoc *l, u32 cal, u32 type, void *o, i32 cap, u32 *value, bool w) {
    u32 id = type & 0xFFFF; char num[16]; const char *s = NULL;
    if (!l || cap < 0 || (cap && !o) || (cal != 1 && cal != 7)) return fail(c, E_PARAM);
    if (!!(type & 0x20000000) != !!value || (value && (o || cap))) return fail(c, E_PARAM);
    if (type & 0x20000000) {
        if (id == 1) *value = cal; else if (id == 48) *value = cal == 7 ? 2592 : 2049; else if (id == 3) *value = cal == 7 ? 543 : 0; else return fail(c, E_BADFLAGS);
        return w ? 2 : 4;
    }
    if (id == 1 || id == 48 || id == 3) { snprintf(num, sizeof num, "%d", id == 1 ? (int)cal : id == 48 ? (cal == 7 ? 2592 : 2049) : cal == 7 ? 543 : 0); s = num; }
    else if (id == 2) s = cal == 7 ? "Buddhist Calendar" : lang_is(l, "vi") ? "Dương lịch" : lang_is(l, "ja") ? "西暦 (日本語)" : "Gregorian Calendar";
    else if (id == 4) s = era_name(l);
    else if (id == 57) s = "AD";
    else if (id == 5) s = LOC(l, 0x1F); else if (id == 6) s = LOC(l, 0x20); else if (id == 47) s = LOC(l, 0x1006); else if (id == 56) s = lang_is(l, "ja") ? "M月d日" : LOC(l, 0x78);
    else if (id >= 7 && id <= 13) s = LOC(l, 0x2A + id - 7); else if (id >= 14 && id <= 20) s = LOC(l, 0x31 + id - 14);
    else if (id >= 21 && id <= 32) s = LOC(l, 0x38 + id - 21); else if (id >= 34 && id <= 45) s = LOC(l, 0x44 + id - 34);
    else if (id == 33 || id == 46) s = "";
    else if (id >= 49 && id <= 55) s = LOC(l, 0x60 + id - 49);
    return s ? nls_out(c, o, cap, s, w) : fail(c, E_BADFLAGS);
}
AW(GetCalendarInfo) { return calendar_info(c, loc_of(c, 0, false), U32(1), U32(2), P(void, 3), I32(4), P(u32, 5), w); }
F(GetCalendarInfoEx) { return calendar_info(c, loc_of(c, 0, true), U32(1), U32(3), P(void, 4), I32(5), P(u32, 6), true); }
static u16 *split_text(const u16 *s, size_t n, size_t *len) { i64 bad; return uni_normal(s, n, false, false, len, &bad); }
