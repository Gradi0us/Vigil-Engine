// Bộ dựng chữ: đọc TrueType và OpenType (glyf, CFF, CFF2), tìm phông trong máy, thay phông Windows, mượn chữ còn thiếu, dựng hình có khử răng cưa.
// nt_gdi.c gộp tệp này vào (định nghĩa GUI_UNITY rồi #include), nên dịch riêng thì ra tệp rỗng. Mọi hàm ở đây chạy khi đang giữ khoá chung.
#ifdef GUI_UNITY
#include "bo_nho.h"
#include "toi_uu.h"
#include <dirent.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

typedef struct { i32 height, width, esc, orient, weight; u8 italic, underline, strike, charset, out, clip, quality, pitch; u16 face[32]; } LogFont; // bố cục LOGFONTW
_Static_assert(sizeof(LogFont) == 92, "LOGFONTW");

// ==== tệp phông ====
#define FONT_TABLES(X) X(glyf, "glyf") X(loca, "loca") X(head, "head") X(hhea, "hhea") X(hmtx, "hmtx") X(cmap, "cmap") X(os2, "OS/2") X(name, "name") X(post, "post") X(kern, "kern") \
    X(cff, "CFF ") X(cff2, "CFF2") X(vdmx, "VDMX") X(hdmx, "hdmx") X(maxp, "maxp") X(gpos, "GPOS")
enum {
#define X(id, tag) FT_##id,
    FONT_TABLES(X)
#undef X
    FT_COUNT };
typedef struct FontFile { struct FontFile *next; char *path; u8 *p; size_t n; bool mapped, mem; int refs, id; } FontFile; // refs: số lần AddFontResource
typedef struct { u32 at, count, size, data, end; } CffIndex; // data: chỗ của phần tử số 0 trừ 1
typedef struct { bool ok, v2; CffIndex chars, gsubr; int fds; CffIndex *subr; u32 fdselect; int regions; } Cff;
typedef struct FontFace {
    FontFile *file; const u8 *p; size_t n;
    struct { u32 at, len; } t[FT_COUNT];
    u16 *names[14]; int name_n; u16 *full, *style;       // names[0] là họ chính, còn lại là tên bằng tiếng khác và tên họ rộng
    int upem, glyphs, hmetrics; bool long_loca, symbol, fixed, italic, dead;
    int asc, desc, gap, win_asc, win_desc, avg, weight, under_y, under_h, strike_y, strike_h, first, last;
    u32 cmap_at; int cmap_fmt; u32 usb[4], csb[2]; u8 panose[10];
    bool measured; int zone[4], over[4];                 // chân chữ, đỉnh x, đỉnh H, đỉnh d; và phần nhô thêm của chữ tròn
    Cff cff;
    int rank;                                            // thứ tự khi đi mượn chữ
} FontFace;

static FontFile *font_files; static FontFace **faces; static int face_n, face_cap; static u32 font_epoch = 1, font_gen = 1; // tăng khi danh sách phông đổi

static inline u32 f8(const FontFace *f, size_t at) { return at < f->n ? f->p[at] : 0; }
static inline u32 f16(const FontFace *f, size_t at) { return at + 2 <= f->n ? (u32)f->p[at] << 8 | f->p[at + 1] : 0; }
static inline i32 s16(const FontFace *f, size_t at) { return (i16)f16(f, at); }
static inline u32 f32be(const FontFace *f, size_t at) { return f16(f, at) << 16 | f16(f, at + 2); }

static u16 *font_name(const FontFace *f, u32 at, u32 len, bool wide) {
    if (at + len > f->n || len > 512) return NULL;
    u32 n = wide ? len / 2 : len;
    u16 *o = malloc((n + 1) * 2);
    if (!o) return NULL;
    for (u32 i = 0; i < n; i++) o[i] = (u16)(wide ? f16(f, at + i * 2) : f->p[at + i]);
    o[n] = 0;
    return o;
}
static void face_add_name(FontFace *f, u16 *w, bool first) {
    if (!w || !*w) { free(w); return; }
    for (int i = 0; i < f->name_n; i++) if (wsame(f->names[i], w)) { if (first) { u16 *t = f->names[0]; f->names[0] = f->names[i]; f->names[i] = t; } free(w); return; }
    if (f->name_n >= 14) { free(w); return; }
    f->names[f->name_n++] = w;
    if (first) { u16 *t = f->names[0]; f->names[0] = w; f->names[f->name_n - 1] = t; }
}
static void face_names(FontFace *f) {
    const u32 at = f->t[FT_name].at, count = f16(f, at + 2), text = at + f16(f, at + 4);
    if (!at) return;
    for (u32 i = 0; i < count && i < 4096; i++) {
        const u32 r = at + 6 + i * 12, plat = f16(f, r), lang = f16(f, r + 4), id = f16(f, r + 6), len = f16(f, r + 8), off = f16(f, r + 10);
        const bool en = plat == 3 ? lang == 0x409 : plat == 1 && lang == 0;
        if ((plat != 3 && plat != 1 && plat != 0) || (plat == 1 && !en)) continue;
        if (id == 1 || id == 16) face_add_name(f, font_name(f, text + off, len, plat != 1), en && id == 1);
        else if ((id == 4 || id == 2) && en && plat == 3) { u16 **slot = id == 4 ? &f->full : &f->style; free(*slot); *slot = font_name(f, text + off, len, true); }
    }
}
static void face_cmap(FontFace *f) {
    const u32 at = f->t[FT_cmap].at, count = f16(f, at + 2);
    int best = 0;
    for (u32 i = 0; at && i < count && i < 64; i++) {
        const u32 r = at + 4 + i * 8, plat = f16(f, r), enc = f16(f, r + 2), sub = at + f32be(f, r + 4), fmt = f16(f, sub);
        int score = 0;
        if (fmt == 12 && ((plat == 3 && enc == 10) || plat == 0)) score = 5;
        else if (fmt == 4 && ((plat == 3 && enc == 1) || plat == 0)) score = 4;
        else if (fmt == 4 && plat == 3 && enc == 0) score = 3;
        else if (fmt == 6 || fmt == 0) score = plat == 1 ? 1 : 2;
        if (score > best) best = score, f->cmap_at = sub, f->cmap_fmt = (int)fmt, f->symbol = plat == 3 && enc == 0;
    }
}
static u32 cmap_find(const FontFace *f, u32 ch) {
    const u32 at = f->cmap_at;
    if (!at) return 0;
    if (f->cmap_fmt == 12) {
        u32 lo = 0, hi = f32be(f, at + 12);
        while (lo < hi) {
            u32 k = (lo + hi) / 2, g = at + 16 + k * 12;
            if (ch < f32be(f, g)) hi = k; else if (ch > f32be(f, g + 4)) lo = k + 1; else return f32be(f, g + 8) + ch - f32be(f, g);
        }
        return 0;
    }
    if (ch > 0xffff) return 0;
    if (f->cmap_fmt == 4) {
        const u32 seg = f16(f, at + 6) / 2, ends = at + 14, starts = ends + seg * 2 + 2, deltas = starts + seg * 2, offs = deltas + seg * 2;
        u32 lo = 0, hi = seg;
        while (lo < hi) { u32 k = (lo + hi) / 2; if (f16(f, ends + k * 2) < ch) lo = k + 1; else hi = k; }
        if (lo >= seg || f16(f, starts + lo * 2) > ch) return 0;
        const u32 off = f16(f, offs + lo * 2);
        if (!off) return (ch + f16(f, deltas + lo * 2)) & 0xffff;
        const u32 g = f16(f, offs + lo * 2 + off + (ch - f16(f, starts + lo * 2)) * 2);
        return g ? (g + f16(f, deltas + lo * 2)) & 0xffff : 0;
    }
    if (f->cmap_fmt == 6) { const u32 a = f16(f, at + 6), n = f16(f, at + 8); return ch >= a && ch - a < n ? f16(f, at + 10 + (ch - a) * 2) : 0; }
    return ch < 256 ? f8(f, at + 6 + ch) : 0;
}
static u32 face_gid(const FontFace *f, u32 ch) {
    if (f->symbol && ch < 0x100) { u32 g = cmap_find(f, 0xf000 + ch); if (g) return g; }
    u32 g = cmap_find(f, ch);
    if (!g && ch == 0xa0) g = cmap_find(f, ' ');
    else if (!g && ch == 0x2011) g = cmap_find(f, 0x2010);
    return g < (u32)f->glyphs ? g : 0;
}

static bool cff_open(FontFace *f);
static FontFace *face_parse(FontFile *file, u32 base) {
    FontFace *f = calloc(1, sizeof(*f));
    if (!f) return NULL;
    f->file = file; f->p = file->p; f->n = file->n;
    const u32 tables = f16(f, base + 4);
    static const char tag[FT_COUNT][5] = {
#define X(id, tag) tag,
        FONT_TABLES(X)
#undef X
    };
    for (u32 i = 0; i < tables && i < 256; i++) {
        const u32 r = base + 12 + i * 16;
        if (r + 16 > f->n) break;
        for (int k = 0; k < FT_COUNT; k++) if (!memcmp(f->p + r, tag[k], 4)) { const u32 at = f32be(f, r + 8), len = f32be(f, r + 12); if (at < f->n) f->t[k].at = at, f->t[k].len = MIN(len, (u32)(f->n - at)); }
    }
    const u32 head = f->t[FT_head].at, hhea = f->t[FT_hhea].at, os2 = f->t[FT_os2].at, post = f->t[FT_post].at;
    f->upem = (int)f16(f, head + 18);
    f->long_loca = s16(f, head + 50) != 0;
    f->glyphs = (int)f16(f, f->t[FT_maxp].at + 4);
    f->hmetrics = (int)f16(f, hhea + 34);
    if (!head || !hhea || !f->upem || !f->glyphs || !f->t[FT_hmtx].at || !((f->t[FT_glyf].at && f->t[FT_loca].at) || f->t[FT_cff].at || f->t[FT_cff2].at)) { free(f); return NULL; } // phông chỉ có ảnh màu thì bỏ
    f->asc = s16(f, hhea + 4); f->desc = -s16(f, hhea + 6); f->gap = s16(f, hhea + 8);
    f->win_asc = f->asc; f->win_desc = f->desc; f->weight = f16(f, head + 44) & 1 ? 700 : 400; f->italic = f16(f, head + 44) & 2;
    f->under_y = -f->upem / 10; f->under_h = f->strike_h = f->upem / 20; f->strike_y = f->upem / 4; f->first = 32; f->last = 0xfffd;
    if (os2) {
        f->avg = s16(f, os2 + 2); f->weight = (int)f16(f, os2 + 4); f->strike_h = s16(f, os2 + 26); f->strike_y = s16(f, os2 + 28);
        for (int i = 0; i < 10; i++) f->panose[i] = (u8)f8(f, os2 + 32 + (u32)i);
        for (int i = 0; i < 4; i++) f->usb[i] = f32be(f, os2 + 42 + (u32)i * 4);
        f->italic |= f16(f, os2 + 62) & 1; f->first = (int)f16(f, os2 + 64); f->last = (int)f16(f, os2 + 66);
        if (f16(f, os2 + 74)) f->win_asc = (int)f16(f, os2 + 74), f->win_desc = (int)f16(f, os2 + 76);
        if (f16(f, os2)) f->csb[0] = f32be(f, os2 + 78), f->csb[1] = f32be(f, os2 + 82);
        if (f->weight < 10) f->weight *= 100;
    }
    if (post) f->under_y = s16(f, post + 8), f->under_h = s16(f, post + 10), f->fixed = f32be(f, post + 12) != 0;
    f->fixed |= f->panose[0] == 2 && f->panose[3] == 9;
    face_names(f);
    face_cmap(f);
    if (!f->name_n || !f->cmap_at) { for (int i = 0; i < f->name_n; i++) free(f->names[i]); free(f->full); free(f->style); free(f); return NULL; }
    if (face_n == face_cap) {
        int cap = face_cap ? face_cap * 2 : 128;
        FontFace **p = realloc(faces, (size_t)cap * sizeof(*p));
        if (!p) return NULL;
        faces = p; face_cap = cap;
    }
    faces[face_n++] = f;
    font_epoch++;
    return f;
}
static int file_parse(FontFile *file) { // trả về số mặt chữ
    FontFace t = { .p = file->p, .n = file->n };
    const u32 sig = f32be(&t, 0); int n = 0;
    if (sig == 0x74746366) { for (u32 i = 0; i < f32be(&t, 8) && i < 64; i++) n += face_parse(file, f32be(&t, 12 + i * 4)) != NULL; } // ttcf
    else if (sig == 0x00010000 || sig == 0x4f54544f || sig == 0x74727565) n = face_parse(file, 0) != NULL;
    return n;
}
static FontFile *file_open(const char *path) {
    for (FontFile *f = font_files; f; f = f->next) if (f->path && !strcmp(f->path, path)) return f;
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    struct stat st;
    if (fd < 0) return NULL;
    void *p = !fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_size > 64 ? mmap(NULL, (size_t)st.st_size, PROT_READ, MAP_PRIVATE, fd, 0) : MAP_FAILED;
    close(fd);
    if (p == MAP_FAILED) return NULL;
    static int ids;
    FontFile *f = calloc(1, sizeof(*f));
    if (!f) { munmap(p, (size_t)st.st_size); return NULL; }
    *f = (FontFile){ .path = strdup(path), .p = p, .n = (size_t)st.st_size, .mapped = true, .id = ++ids };
    if (!file_parse(f)) { munmap(p, f->n); free(f->path); free(f); return NULL; }
    f->next = font_files; font_files = f;
    return f;
}
static bool font_ext(const char *s) { const char *e = strrchr(s, '.'); return e && (!strcasecmp(e, ".ttf") || !strcasecmp(e, ".otf") || !strcasecmp(e, ".ttc") || !strcasecmp(e, ".otc")); }
static void font_dir(const char *dir, int depth) {
    DIR *d = opendir(dir);
    for (struct dirent *e; d && (e = readdir(d)); ) {
        char path[1024]; struct stat st;
        if (e->d_name[0] == '.' || snprintf(path, sizeof(path), "%s/%s", dir, e->d_name) >= (int)sizeof(path)) continue;
        if (font_ext(e->d_name)) { file_open(path); continue; }
        if (depth < 5 && !stat(path, &st) && S_ISDIR(st.st_mode)) font_dir(path, depth + 1);
    }
    if (d) closedir(d);
}

// ==== tên phông Windows và phông thay ====
enum { FK_SANS, FK_SERIF, FK_MONO, FK_JP, FK_SC, FK_TC, FK_KR, FK_SYMBOL, FK_COUNT };
static const char *const kind_list[FK_COUNT] = {
    "Liberation Sans|Arimo|Roboto|Noto Sans|Source Sans Pro|Droid Sans|DejaVu Sans|FreeSans|Inter", "Liberation Serif|Tinos|Noto Serif|Droid Serif|DejaVu Serif|FreeSerif",
    "Liberation Mono|Cousine|Roboto Mono|Droid Sans Mono|Noto Sans Mono|DejaVu Sans Mono|FreeMono|Cutive Mono",
    "Noto Sans CJK JP|Noto Sans JP|IPAGothic|IPAexGothic|VL Gothic|TakaoGothic|Droid Sans Japanese|Droid Sans Fallback|WenQuanYi Zen Hei",
    "Noto Sans CJK SC|Noto Sans SC|Source Han Sans SC|WenQuanYi Zen Hei|WenQuanYi Micro Hei|Droid Sans Fallback|Noto Sans CJK JP|IPAGothic",
    "Noto Sans CJK TC|Noto Sans TC|WenQuanYi Zen Hei|Droid Sans Fallback|Noto Sans CJK SC|IPAGothic", "Noto Sans CJK KR|Noto Sans KR|NanumGothic|UnDotum|Baekmuk Dotum|Droid Sans Fallback|WenQuanYi Zen Hei",
    "Symbol|OpenSymbol|Noto Sans Symbols|Noto Sans Symbols2|DejaVu Sans" };
// asc, desc: số đo của phông thật tính theo 1/2048 em, để dòng chữ cao đúng như Windows dù hình chữ là của phông khác. wide: phần trăm co giãn bề ngang.
// cell: phông Đông Á đều ô, chữ Latin rộng nửa em.
static const struct Subst { const char *name; u8 kind; const char *to; i16 asc, desc; u8 wide; bool cell, listed; } substs[] = {
    { "Arial", FK_SANS, "Liberation Sans|Arimo", 1854, 434, 100, false, true }, { "Helvetica", FK_SANS, "Liberation Sans|Arimo", 1854, 434, 100, false, false },
    { "Arial Black", FK_SANS, "Liberation Sans|Arimo", 2254, 634, 118, false, false }, { "Arial Narrow", FK_SANS, "Liberation Sans Narrow|Liberation Sans|Arimo", 1916, 434, 82, false, false },
    { "Arial Unicode MS", FK_SANS, "Liberation Sans|Arimo", 2189, 555, 100, false, false },
    { "Segoe UI", FK_SANS, "Selawik|Open Sans|Noto Sans|Roboto|Liberation Sans", 2210, 514, 100, false, true }, { "Segoe UI Semibold", FK_SANS, "Selawik Semibold|Open Sans|Noto Sans|Roboto|Liberation Sans", 2210, 514, 102, false, false },
    { "Segoe UI Light", FK_SANS, "Selawik Light|Open Sans|Noto Sans|Roboto|Liberation Sans", 2210, 514, 100, false, false }, { "Segoe UI Variable", FK_SANS, "Selawik|Open Sans|Noto Sans|Roboto|Liberation Sans", 2210, 514, 100, false, false },
    { "Tahoma", FK_SANS, "Wine Tahoma|Liberation Sans|Arimo|Roboto|DejaVu Sans Condensed", 2049, 423, 100, false, true }, { "Verdana", FK_SANS, "DejaVu Sans|Bitstream Vera Sans|Liberation Sans|Roboto", 2059, 430, 100, false, true },
    { "MS Shell Dlg", FK_SANS, "Liberation Sans|Arimo", 2049, 423, 100, false, false }, { "MS Shell Dlg 2", FK_SANS, "Liberation Sans|Arimo", 2049, 423, 100, false, false },
    { "MS Sans Serif", FK_SANS, "Liberation Sans|Arimo", 2049, 423, 100, false, true }, { "Microsoft Sans Serif", FK_SANS, "Liberation Sans|Arimo", 2049, 423, 100, false, true },
    { "System", FK_SANS, "Liberation Sans|Arimo", 1854, 434, 100, false, false }, { "Trebuchet MS", FK_SANS, "Fira Sans|Liberation Sans|Roboto", 1923, 455, 98, false, true },
    { "Calibri", FK_SANS, "Carlito|Liberation Sans|Roboto", 1950, 550, 100, false, true }, { "Corbel", FK_SANS, "Carlito|Liberation Sans", 1950, 550, 100, false, false }, { "Candara", FK_SANS, "Carlito|Liberation Sans", 1950, 550, 100, false, false },
    { "Franklin Gothic Medium", FK_SANS, "Liberation Sans", 1877, 443, 95, false, false }, { "Impact", FK_SANS, "Anton|Oswald|Liberation Sans Narrow|Liberation Sans", 2066, 432, 82, false, true }, { "Comic Sans MS", FK_SANS, "Comic Neue|Comic Relief|Liberation Sans", 2257, 597, 104, false, true },
    { "Lucida Sans Unicode", FK_SANS, "DejaVu Sans|Liberation Sans", 2246, 901, 95, false, false },
    { "Times New Roman", FK_SERIF, "Liberation Serif|Tinos", 1825, 443, 100, false, true }, { "Times", FK_SERIF, "Liberation Serif|Tinos", 1825, 443, 100, false, false }, { "MS Serif", FK_SERIF, "Liberation Serif|Tinos", 1825, 443, 100, false, false },
    { "Georgia", FK_SERIF, "Gelasio|Liberation Serif|Noto Serif", 1878, 449, 105, false, true }, { "Cambria", FK_SERIF, "Caladea|Liberation Serif", 1946, 455, 100, false, true }, { "Palatino Linotype", FK_SERIF, "TeX Gyre Pagella|Liberation Serif", 2150, 613, 105, false, false },
    { "Constantia", FK_SERIF, "Liberation Serif", 1950, 550, 104, false, false }, { "Garamond", FK_SERIF, "EB Garamond|Liberation Serif", 1765, 539, 95, false, false },
    { "Courier New", FK_MONO, "Liberation Mono|Cousine", 1705, 615, 100, false, true }, { "Courier", FK_MONO, "Liberation Mono|Cousine", 1705, 615, 100, false, false },
    { "Consolas", FK_MONO, "Inconsolata|Liberation Mono|Cousine|Roboto Mono", 1884, 514, 92, false, true }, { "Lucida Console", FK_MONO, "Liberation Mono|DejaVu Sans Mono", 1616, 432, 100, false, true }, { "Cascadia Mono", FK_MONO, "Liberation Mono", 1977, 480, 98, false, false }, { "Cascadia Code", FK_MONO, "Liberation Mono", 1977, 480, 98, false, false },
    { "MS Gothic", FK_JP, NULL, 1760, 288, 100, true, true }, { "MS PGothic", FK_JP, NULL, 1760, 288, 100, false, true }, { "MS UI Gothic", FK_JP, NULL, 1760, 288, 95, false, true }, { "MS Mincho", FK_JP, "Noto Serif CJK JP|IPAMincho|IPAexMincho", 1760, 288, 100, true, true },
    { "MS PMincho", FK_JP, "Noto Serif CJK JP|IPAPMincho|IPAMincho", 1760, 288, 100, false, false }, { "Meiryo", FK_JP, NULL, 2171, 901, 100, false, true }, { "Meiryo UI", FK_JP, NULL, 1960, 660, 95, false, false }, { "Yu Gothic", FK_JP, NULL, 1802, 1057, 100, false, true }, { "Yu Gothic UI", FK_JP, NULL, 2210, 514, 95, false, false },
    { "SimSun", FK_SC, NULL, 1760, 288, 100, true, true }, { "NSimSun", FK_SC, NULL, 1760, 288, 100, true, true }, { "SimHei", FK_SC, NULL, 1760, 288, 100, true, true }, { "Microsoft YaHei", FK_SC, NULL, 2167, 536, 100, false, true }, { "Microsoft YaHei UI", FK_SC, NULL, 2080, 536, 100, false, false }, { "KaiTi", FK_SC, NULL, 1760, 288, 100, true, false }, { "FangSong", FK_SC, NULL, 1760, 288, 100, true, false },
    { "MingLiU", FK_TC, NULL, 1638, 410, 100, true, true }, { "PMingLiU", FK_TC, NULL, 1638, 410, 100, false, true }, { "Microsoft JhengHei", FK_TC, NULL, 2196, 530, 100, false, true },
    { "Gulim", FK_KR, NULL, 1760, 288, 100, false, true }, { "GulimChe", FK_KR, NULL, 1760, 288, 100, true, false }, { "Dotum", FK_KR, NULL, 1760, 288, 100, false, true }, { "Batang", FK_KR, NULL, 1760, 288, 100, false, true }, { "Malgun Gothic", FK_KR, NULL, 2210, 514, 100, false, true },
    { "Symbol", FK_SYMBOL, NULL, 2059, 450, 100, false, false }, { "Wingdings", FK_SYMBOL, NULL, 1841, 432, 100, false, false }, { "Webdings", FK_SYMBOL, NULL, 1638, 410, 100, false, false }, { "Marlett", FK_SYMBOL, NULL, 2048, 0, 100, false, false },
    { "Segoe UI Symbol", FK_SYMBOL, NULL, 2210, 514, 100, false, false }, { "Segoe UI Emoji", FK_SYMBOL, NULL, 2210, 514, 100, false, false } };
enum { SUBSTS = sizeof(substs) / sizeof(*substs) };

static bool name_is(const u16 *w, const char *s, size_t n) { size_t i = 0; for (; i < n && w[i]; i++) if (wlow(w[i]) != wlow((u8)s[i])) return false; return i == n && !w[i]; }
static bool face_named(const FontFace *f, const u16 *w) { for (int i = 0; i < f->name_n; i++) if (wsame(f->names[i], w)) return true; return f->full && wsame(f->full, w); }
static bool face_named_a(const FontFace *f, const char *s, size_t n) { for (int i = 0; i < f->name_n; i++) if (name_is(f->names[i], s, n)) return true; return false; }

static void fonts_scan(void) { // một lần, lúc chương trình đụng tới chữ lần đầu
    static bool done;
    if (done) return;
    done = true;
    const char *extra = getenv("VIGIL_FONTS"); // thư mục thêm; "none": không dùng tệp phông nào
    char path[1100];
    if (extra && !strcmp(extra, "none")) return;
    snprintf(path, sizeof(path), "%s/Windows/Fonts", vg_root);
    font_dir(path, 0);
    snprintf(path, sizeof(path), "%s/windows/fonts", vg_root);
    font_dir(path, 0);
    if (extra && *extra) font_dir(extra, 0);
    static const char *const dirs[] = { "/system/fonts", "/product/fonts", "/data/fonts/files", "/usr/share/fonts", "/usr/local/share/fonts" };
    for (size_t i = 0; i < sizeof(dirs) / sizeof(*dirs); i++) font_dir(dirs[i], 0);
}

// ==== CFF ====
static bool cff_index(const FontFace *f, u32 at, bool v2, CffIndex *o) {
    const u32 count = v2 ? f32be(f, at) : f16(f, at), head = v2 ? 5 : 3, size = f8(f, at + head - 1);
    *o = (CffIndex){ .at = at + head, .count = count, .size = size, .end = at + head - 1 };
    if (!count) return true;
    if (size < 1 || size > 4 || (u64)count * size > f->n) return false;
    o->data = at + head + (count + 1) * size - 1;
    u32 last = 0;
    for (u32 k = 0; k < size; k++) last = last << 8 | f8(f, o->at + count * size + k);
    o->end = o->data + last;
    return o->end <= f->n;
}
static bool cff_item(const FontFace *f, const CffIndex *x, u32 i, u32 *at, u32 *len) {
    u32 v[2] = { 0, 0 };
    if (i >= x->count) return false;
    for (int j = 0; j < 2; j++) for (u32 k = 0; k < x->size; k++) v[j] = v[j] << 8 | f8(f, x->at + (i + (u32)j) * x->size + k);
    *at = x->data + v[0]; *len = v[1] - v[0];
    return v[1] >= v[0] && (u64)*at + *len <= f->n;
}
static int cff_dict(const FontFace *f, u32 at, u32 len, int want, double *out, int cap) { // số toán hạng của khoá want, 0 nếu không có. Khoá hai byte là 1200 + byte sau
    double v[64]; int n = 0;
    for (u32 end = at + len; at < end;) {
        const u32 b = f8(f, at++);
        if (b <= 21 || b == 24) {
            const int key = b == 12 ? 1200 + (int)f8(f, at++) : (int)b;
            if (key == want) { for (int i = 0; i < n && i < cap; i++) out[i] = v[i]; return MIN(n, cap); }
            n = 0;
            continue;
        }
        double x = 0;
        if (b == 28) x = s16(f, at), at += 2;
        else if (b == 29) x = (i32)f32be(f, at), at += 4;
        else if (b == 30) { // số thực viết bằng nửa byte
            char s[40]; int k = 0; bool stop = false;
            while (!stop && at < end && k < 36) {
                const u32 two = f8(f, at++);
                for (int h = 4; h >= 0 && !stop; h -= 4) { const u32 q = two >> h & 15; if (q < 10) s[k++] = (char)('0' + q); else if (q == 10) s[k++] = '.'; else if (q == 11) s[k++] = 'e'; else if (q == 12) s[k++] = 'e', s[k++] = '-'; else if (q == 14) s[k++] = '-'; else stop = true; }
            }
            s[k] = 0; x = strtod(s, NULL);
        } else if (b >= 32 && b <= 246) x = (int)b - 139;
        else if (b >= 247 && b <= 250) x = ((int)b - 247) * 256 + (int)f8(f, at++) + 108;
        else if (b >= 251 && b <= 254) x = -((int)b - 251) * 256 - (int)f8(f, at++) - 108;
        if (n < 64) v[n++] = x;
    }
    return 0;
}
static bool cff_open(FontFace *f) {
    Cff *k = &f->cff;
    if (k->ok) return true;
    k->v2 = !f->t[FT_cff].at;
    const u32 base = f->t[k->v2 ? FT_cff2 : FT_cff].at; u32 top = 0, top_len = 0; double v[4];
    if (!base) return false;
    CffIndex x;
    if (k->v2) { top = base + f8(f, base + 2); top_len = f16(f, base + 3); if (!cff_index(f, top + top_len, true, &k->gsubr)) return false; }
    else if (!cff_index(f, base + f8(f, base + 2), false, &x) || !cff_index(f, x.end, false, &x) || !cff_item(f, &x, 0, &top, &top_len) || !cff_index(f, x.end, false, &x) || !cff_index(f, x.end, false, &k->gsubr)) return false;
    if (!cff_dict(f, top, top_len, 17, v, 1) || !cff_index(f, base + (u32)v[0], k->v2, &k->chars)) return false;
    CffIndex fd = { 0 };
    const bool cid = cff_dict(f, top, top_len, 1236, v, 1) && cff_index(f, base + (u32)v[0], k->v2, &fd);
    if (cff_dict(f, top, top_len, 1237, v, 1)) k->fdselect = base + (u32)v[0];
    if (k->v2 && cff_dict(f, top, top_len, 24, v, 1)) { const u32 vs = base + (u32)v[0] + 2, d = vs + f32be(f, vs + 8); k->regions = (int)f16(f, d + 4); } // chỉ đọc nhóm trục đầu tiên
    k->fds = cid ? (int)MIN(fd.count, 256u) : 1;
    k->subr = calloc((size_t)k->fds, sizeof(*k->subr));
    if (!k->subr) return false;
    for (int i = 0; i < k->fds; i++) {
        u32 at = top, len = top_len, priv;
        if (cid && !cff_item(f, &fd, (u32)i, &at, &len)) continue;
        if (cff_dict(f, at, len, 18, v, 2) != 2) continue;
        priv = base + (u32)v[1];
        double s[1];
        if (cff_dict(f, priv, (u32)v[0], 19, s, 1)) cff_index(f, priv + (u32)s[0], k->v2, &k->subr[i]);
    }
    return k->ok = true;
}
static int cff_fd(const FontFace *f, u32 gid) {
    const u32 at = f->cff.fdselect;
    if (!at) return 0;
    if (f8(f, at) == 0) return (int)f8(f, at + 1 + gid);
    if (f8(f, at) != 3) return 0;
    u32 lo = 0, hi = f16(f, at + 1);
    while (lo + 1 < hi) { u32 k = (lo + hi) / 2; if (f16(f, at + 3 + k * 3) <= gid) lo = k; else hi = k; }
    return (int)f8(f, at + 5 + lo * 3);
}

// ==== nét viền ====
typedef struct { float x[3], y[3]; u8 op; } Seg;        // op: 0 dời tới, 1 đoạn thẳng, 2 cong bậc hai, 3 cong bậc ba. Điểm cuối ở [0], điểm điều khiển ở [1], [2]
typedef struct { Seg *s; int n, cap; } Outline;
static void seg_add(Outline *o, Seg s) {
    if (o->n == o->cap) { int cap = o->cap ? o->cap * 2 : 64; Seg *p = cap <= 1 << 20 ? realloc(o->s, (size_t)cap * sizeof(*p)) : NULL; if (!p) return; o->s = p; o->cap = cap; }
    o->s[o->n++] = s;
}
typedef struct { const FontFace *f; Outline *o; float st[64], x, y; int sp, hints, depth, budget; const CffIndex *local; } T2;
static void t2_line(T2 *t, float dx, float dy) { t->x += dx; t->y += dy; seg_add(t->o, (Seg){ { t->x }, { t->y }, 1 }); }
static void t2_curve(T2 *t, float a, float b, float c, float d, float e, float g) {
    const float x1 = t->x + a, y1 = t->y + b, x2 = x1 + c, y2 = y1 + d;
    t->x = x2 + e; t->y = y2 + g;
    seg_add(t->o, (Seg){ { t->x, x1, x2 }, { t->y, y1, y2 }, 3 });
}
static bool t2_run(T2 *t, u32 at, u32 len) { // true khi gặp endchar
    const FontFace *f = t->f; float *s = t->st;
    if (t->depth > 10) return true;
    for (u32 end = at + len; at < end;) {
        const u32 b = f8(f, at++);
        if (--t->budget < 0) return true;
        if (b >= 32 || b == 28) {
            float v;
            if (b == 28) v = (float)s16(f, at), at += 2;
            else if (b <= 246) v = (float)((int)b - 139);
            else if (b <= 250) v = (float)(((int)b - 247) * 256 + (int)f8(f, at++) + 108);
            else if (b <= 254) v = (float)(-((int)b - 251) * 256 - (int)f8(f, at++) - 108);
            else v = (float)(i32)f32be(f, at) / 65536, at += 4;
            if (t->sp < 64) s[t->sp++] = v;
            continue;
        }
        const int n = t->sp; int i = 0;
        switch (b) {
        case 1: case 3: case 18: case 23: t->hints += n / 2; break;
        case 19: case 20: t->hints += n / 2; at += (u32)(t->hints + 7) / 8; break;
        case 21: case 22: case 4:
            if (b == 21 && n >= 2) t->x += s[n - 2], t->y += s[n - 1]; else if (b == 22 && n) t->x += s[n - 1]; else if (b == 4 && n) t->y += s[n - 1];
            seg_add(t->o, (Seg){ { t->x }, { t->y }, 0 });
            break;
        case 5: for (; i + 1 < n; i += 2) t2_line(t, s[i], s[i + 1]); break;
        case 6: case 7: for (bool flat = b == 6; i < n; i++, flat = !flat) t2_line(t, flat ? s[i] : 0, flat ? 0 : s[i]); break;
        case 8: for (; i + 5 < n; i += 6) t2_curve(t, s[i], s[i + 1], s[i + 2], s[i + 3], s[i + 4], s[i + 5]); break;
        case 24: for (; i + 7 < n; i += 6) t2_curve(t, s[i], s[i + 1], s[i + 2], s[i + 3], s[i + 4], s[i + 5]); if (i + 1 < n) t2_line(t, s[i], s[i + 1]); break;
        case 25: for (; i + 7 < n; i += 2) t2_line(t, s[i], s[i + 1]); if (i + 5 < n) t2_curve(t, s[i], s[i + 1], s[i + 2], s[i + 3], s[i + 4], s[i + 5]); break;
        case 26: { float d = n & 1 ? s[i++] : 0; for (; i + 3 < n; i += 4, d = 0) t2_curve(t, d, s[i], s[i + 1], s[i + 2], 0, s[i + 3]); break; }
        case 27: { float d = n & 1 ? s[i++] : 0; for (; i + 3 < n; i += 4, d = 0) t2_curve(t, s[i], d, s[i + 1], s[i + 2], s[i + 3], 0); break; }
        case 30: case 31:
            for (bool flat = b == 31; i + 3 < n; i += 4, flat = !flat) {
                const float extra = n - i == 5 ? s[i + 4] : 0;
                if (flat) t2_curve(t, s[i], 0, s[i + 1], s[i + 2], extra, s[i + 3]); else t2_curve(t, 0, s[i], s[i + 1], s[i + 2], s[i + 3], extra);
            }
            break;
        case 10: case 29: {
            const CffIndex *x = b == 10 ? t->local : &f->cff.gsubr; u32 a, l;
            if (!n) return true;
            const int bias = x->count < 1240 ? 107 : x->count < 33900 ? 1131 : 32768, k = (int)s[--t->sp] + bias;
            if (k < 0 || !cff_item(f, x, (u32)k, &a, &l)) return true;
            t->depth++;
            const bool stop = t2_run(t, a, l);
            t->depth--;
            if (stop) return true;
            continue; }
        case 11: return false;
        case 14: return true;
        case 15: break;                                  // vsindex
        case 16: { // blend của CFF2: giữ giá trị mặc định, bỏ các độ lệch
            const int k = n ? (int)s[n - 1] : 0, keep = n - 1 - k * (f->cff.regions + 1);
            t->sp = k > 0 && keep >= 0 ? keep + k : 0;
            continue; }
        case 12: {
            const u32 e = f8(f, at++);
            if (e == 35 && n >= 12) { t2_curve(t, s[0], s[1], s[2], s[3], s[4], s[5]); t2_curve(t, s[6], s[7], s[8], s[9], s[10], s[11]); }
            else if (e == 34 && n >= 7) { t2_curve(t, s[0], 0, s[1], s[2], s[3], 0); t2_curve(t, s[4], 0, s[5], -s[2], s[6], 0); }
            else if (e == 36 && n >= 9) { t2_curve(t, s[0], s[1], s[2], s[3], s[4], 0); t2_curve(t, s[5], 0, s[6], s[7], s[8], -(s[1] + s[3] + s[7])); }
            else if (e == 37 && n >= 11) {
                const float dx = s[0] + s[2] + s[4] + s[6] + s[8], dy = s[1] + s[3] + s[5] + s[7] + s[9]; const bool flat = fabsf(dx) > fabsf(dy);
                t2_curve(t, s[0], s[1], s[2], s[3], s[4], s[5]); t2_curve(t, s[6], s[7], s[8], s[9], flat ? s[10] : -dx, flat ? -dy : s[10]);
            } else if (n >= 2 && (e == 10 || e == 11 || e == 12 || e == 24)) { const float p = s[n - 2], q = s[n - 1]; s[n - 2] = e == 10 ? p + q : e == 11 ? p - q : e == 12 ? (q != 0 ? p / q : 0) : p * q; t->sp--; continue; }
            else if (n && (e == 9 || e == 14)) { s[n - 1] = e == 9 ? fabsf(s[n - 1]) : -s[n - 1]; continue; }
            break; }
        default: break;
        }
        t->sp = 0;
    }
    return false;
}

static void glyf_load(const FontFace *f, u32 gid, const float m[6], Outline *o, int depth) {
    if (gid >= (u32)f->glyphs || depth > 6) return;
    const u32 loca = f->t[FT_loca].at, a = f->long_loca ? f32be(f, loca + gid * 4) : f16(f, loca + gid * 2) * 2, z = f->long_loca ? f32be(f, loca + gid * 4 + 4) : f16(f, loca + gid * 2 + 2) * 2;
    u32 at = f->t[FT_glyf].at + a;
    if (z <= a || z > f->t[FT_glyf].len) return;
    const int rings = s16(f, at);
    at += 10;
    if (rings < 0) { // hình ghép
        for (int guard = 0; guard < 64; guard++) {
            const u32 fl = f16(f, at), sub = f16(f, at + 2); float k[6] = { 1, 0, 0, 1, 0, 0 };
            at += 4;
            if (fl & 1) { if (fl & 2) k[4] = (float)s16(f, at), k[5] = (float)s16(f, at + 2); at += 4; }
            else { if (fl & 2) k[4] = (i8)f8(f, at), k[5] = (i8)f8(f, at + 1); at += 2; }
            if (fl & 8) k[0] = k[3] = (float)s16(f, at) / 16384, at += 2;
            else if (fl & 0x40) k[0] = (float)s16(f, at) / 16384, k[3] = (float)s16(f, at + 2) / 16384, at += 4;
            else if (fl & 0x80) k[0] = (float)s16(f, at) / 16384, k[1] = (float)s16(f, at + 2) / 16384, k[2] = (float)s16(f, at + 4) / 16384, k[3] = (float)s16(f, at + 6) / 16384, at += 8;
            if (fl & 0x800) k[4] *= hypotf(k[0], k[1]), k[5] *= hypotf(k[2], k[3]);
            const float t[6] = { k[0] * m[0] + k[1] * m[2], k[0] * m[1] + k[1] * m[3], k[2] * m[0] + k[3] * m[2], k[2] * m[1] + k[3] * m[3], k[4] * m[0] + k[5] * m[2] + m[4], k[4] * m[1] + k[5] * m[3] + m[5] };
            glyf_load(f, sub, t, o, depth + 1);
            if (!(fl & 0x20)) break;
        }
        return;
    }
    if (!rings) return;
    const u32 ends = at; const int n = (int)f16(f, ends + (u32)(rings - 1) * 2) + 1;
    at += (u32)rings * 2;
    at += 2 + f16(f, at);
    u8 *fl = malloc((size_t)n); float *x = malloc((size_t)n * 8), *y = x ? x + n : NULL;
    for (int i = 0; fl && x && i < n;) {
        const u8 v = (u8)f8(f, at++); int rep = v & 8 ? (int)f8(f, at++) : 0;
        for (; rep >= 0 && i < n; rep--) fl[i++] = v;
    }
    for (int axis = 0; fl && x && axis < 2; axis++) {
        const u8 small = axis ? 4 : 2, same = axis ? 0x20 : 0x10; float *q = axis ? y : x; int v = 0;
        for (int i = 0; i < n; i++) {
            if (fl[i] & small) { const int d = (int)f8(f, at++); v += fl[i] & same ? d : -d; }
            else if (!(fl[i] & same)) v += s16(f, at), at += 2;
            q[i] = (float)v;
        }
    }
    for (int i = 0; fl && x && i < n; i++) { const float px = x[i], py = y[i]; x[i] = px * m[0] + py * m[2] + m[4]; y[i] = px * m[1] + py * m[3] + m[5]; }
    for (int r = 0, a0 = 0; fl && x && r < rings; r++) {
        const int e = (int)f16(f, ends + (u32)r * 2) + 1, k = e - a0;
        if (e > n) break;
        if (k < 2) { a0 = MAX(e, a0); continue; }
        int first = -1;
        for (int i = 0; i < k && first < 0; i++) if (fl[a0 + i] & 1) first = i;
        float sx = first >= 0 ? x[a0 + first] : (x[a0] + x[a0 + k - 1]) / 2, sy = first >= 0 ? y[a0 + first] : (y[a0] + y[a0 + k - 1]) / 2, cx = 0, cy = 0; bool ctrl = false;
        seg_add(o, (Seg){ { sx }, { sy }, 0 });
        for (int i = 1; i <= k + (first < 0); i++) {
            const bool last = i == k + (first < 0); const int j = a0 + (MAX(first, -1) + i) % k; const bool on = last || fl[j] & 1; const float px = last ? sx : x[j], py = last ? sy : y[j];
            if (on) { seg_add(o, ctrl ? (Seg){ { px, cx }, { py, cy }, 2 } : (Seg){ { px }, { py }, 1 }); ctrl = false; continue; }
            if (ctrl) seg_add(o, (Seg){ { (cx + px) / 2, cx }, { (cy + py) / 2, cy }, 2 });
            cx = px; cy = py; ctrl = true;
        }
        a0 = e;
    }
    free(fl); free(x);
}
static void face_outline(FontFace *f, u32 gid, Outline *o) { // đơn vị của phông, trục y hướng lên
    if (f->t[FT_glyf].at && f->t[FT_loca].at) { glyf_load(f, gid, (const float[6]){ 1, 0, 0, 1, 0, 0 }, o, 0); return; }
    u32 at, len;
    if (!cff_open(f) || !cff_item(f, &f->cff.chars, gid, &at, &len)) return;
    T2 t = { .f = f, .o = o, .budget = 200000, .local = &f->cff.subr[MIN(cff_fd(f, gid), f->cff.fds - 1)] };
    t2_run(&t, at, len);
}
static void outline_box(const Outline *o, float b[4]) { // chỉ tính theo điểm, gồm cả điểm điều khiển
    b[0] = b[1] = 1e9f; b[2] = b[3] = -1e9f;
    for (int i = 0; i < o->n; i++) for (int k = 0; k <= (o->s[i].op > 1 ? o->s[i].op - 1 : 0); k++) {
        b[0] = fminf(b[0], o->s[i].x[k]); b[1] = fminf(b[1], o->s[i].y[k]); b[2] = fmaxf(b[2], o->s[i].x[k]); b[3] = fmaxf(b[3], o->s[i].y[k]);
    }
}
static void face_measure(FontFace *f) { // các vạch ngang mà mắt nhìn thấy: chân, đỉnh chữ thường, đỉnh chữ hoa
    static const char flat[4] = { 'x', 'x', 'H', 'd' }, bowl[4] = { 'o', 'o', 'O', 0 };
    if (f->measured) return;
    f->measured = true;
    for (int i = 0; i < 4; i++) for (int k = 0; k < 2; k++) {
        const u32 ch = (u8)(k ? bowl : flat)[i], g = ch ? face_gid(f, ch) : 0; Outline o = { 0 }; float b[4];
        if (!g) continue;
        face_outline(f, g, &o);
        outline_box(&o, b);
        if (o.n) { const int v = (int)lroundf(i ? b[3] : b[1]); if (k) f->over[i] = abs(v - f->zone[i]); else f->zone[i] = v; }
        free(o.s);
    }
    f->zone[0] = 0;
}

// ==== tô: diện tích phủ đúng của từng điểm ảnh ====
// acc[i] cộng dồn từ trái sang phải cho ra phần điểm ảnh i bị phủ. Mỗi mẩu cạnh đi qua một ô góp d*(1 - m) vào ô đó và d*m vào ô sau,
// với d là chiều cao có dấu của mẩu và m là khoảng cách trung bình từ mép trái ô.
typedef struct { float *acc; int w, h; } Raster;
static void edge_row(float *restrict a, int w, float x0, float x1, float d) {
    if (x0 > x1) { const float t = x0; x0 = x1; x1 = t; }
    if (x1 <= 0) { a[0] += d; return; }
    if (x0 >= (float)w) return;
    if (x0 < 0) { const float cut = d * -x0 / (x1 - x0); a[0] += cut; d -= cut; x0 = 0; }
    int i = (int)x0; const int j = MIN((int)x1, w - 1);
    if (i >= j) { const float m = fminf((x0 + x1) / 2 - (float)i, 1); a[i] += d * (1 - m); a[i + 1] += d * m; return; }
    const float per = d / (x1 - x0);
    for (; i <= j; i++) {
        const float l = fmaxf(x0, (float)i), r = fminf(x1, (float)(i + 1)), part = (r - l) * per, m = (l + r) / 2 - (float)i;
        a[i] += part * (1 - m); a[i + 1] += part * m;
    }
}
static void edge(const Raster *r, float x0, float y0, float x1, float y1) {
    if (y0 == y1) return;
    const float sign = y0 < y1 ? 1 : -1;
    if (sign < 0) { float t = x0; x0 = x1; x1 = t; t = y0; y0 = y1; y1 = t; }
    const float slope = (x1 - x0) / (y1 - y0);
    if (y0 < 0) x0 -= y0 * slope, y0 = 0;
    y1 = fminf(y1, (float)r->h);
    for (int y = (int)y0; y0 < y1; y++) {
        const float b = fminf(y1, (float)(y + 1)), xn = x0 + (b - y0) * slope;
        edge_row(r->acc + (size_t)y * (size_t)(r->w + 2), r->w, x0, xn, (b - y0) * sign);
        x0 = xn; y0 = b;
    }
}
static void outline_draw(const Raster *r, const Outline *o, float ox, float oy) { // điểm ảnh, y hướng lên; (ox, oy) là gốc chữ trong khung
    float x = 0, y = 0, sx = 0, sy = 0;
    for (int i = 0; i < o->n; i++) {
        const Seg *s = &o->s[i]; const float ex = ox + s->x[0], ey = oy - s->y[0];
        if (s->op == 0) { edge(r, x, y, sx, sy); sx = ex; sy = ey; }
        else if (s->op == 1) edge(r, x, y, ex, ey);
        else {
            const float ax = ox + s->x[1], ay = oy - s->y[1], bx = s->op == 3 ? ox + s->x[2] : ax, by = s->op == 3 ? oy - s->y[2] : ay;
            const float bend = fmaxf(hypotf(x - 2 * ax + bx, y - 2 * ay + by), hypotf(ax - 2 * bx + ex, ay - 2 * by + ey)); int n = (int)(sqrtf(bend) * 1.5f) + 1;
            float px = x, py = y;
            n = MIN(n, 64);
            for (int k = 1; k <= n; k++) {
                const float t = (float)k / (float)n, u = 1 - t; float qx, qy;
                if (s->op == 2) qx = u * u * x + 2 * u * t * ax + t * t * ex, qy = u * u * y + 2 * u * t * ay + t * t * ey;
                else qx = u * u * u * x + 3 * u * u * t * ax + 3 * u * t * t * bx + t * t * t * ex, qy = u * u * u * y + 3 * u * u * t * ay + 3 * u * t * t * by + t * t * t * ey;
                edge(r, px, py, qx, qy);
                px = qx; py = qy;
            }
        }
        x = ex; y = ey;
    }
    edge(r, x, y, sx, sy);
}

// ==== phông đã chọn cỡ ====
typedef struct { i16 l, t, adv; u16 w, h; u32 gid; const FontFace *face; u8 px[]; } Glyph; // l: từ gốc tới cột trái, t: từ chân chữ lên hàng trên cùng. px: 0..255
typedef struct Font Font;
struct Font {
    Font *next; LogFont lf; double sx, sy, turn[4]; u32 epoch;                    // khoá tìm
    FontFace *face; const struct Subst *sub; int k;                              // face NULL: phông điểm 8x16 phóng k lần
    bool bold, italic, cell, turned, aa;
    double ex, ey, ppem;                                                         // điểm ảnh trên mỗi em theo chiều ngang, chiều dọc
    int ascent, descent, height, inner, outer, ave, widest, weight, under_y, under_h, strike_y, strike_h; // under_y, strike_y: từ đỉnh ô xuống
    u32 *key; Glyph **val; u32 cap, used;
};
static Font *fonts; static size_t glyph_bytes;
static void glyph_shrink(int level);
static void glyph_note(const Glyph *g) {
    glyph_bytes += sizeof *g + (size_t)g->w * g->h;
    if (opt_on(OPT_MEM_DYNAMIC)) {
        atomic_store(&ram_zones[Z_GLYPH].shrink, glyph_shrink);
        ram_sample(Z_GLYPH, glyph_bytes, glyph_bytes);
    }
}

static void font_drop_glyphs(Font *f) { for (u32 i = 0; i < f->cap; i++) free(f->val[i]); free(f->key); free(f->val); f->key = NULL; f->val = NULL; f->cap = f->used = 0; }
static Glyph **glyph_slot(Font *f, u32 key) { // key khác 0
    if (opt_on(OPT_MEM_DYNAMIC)) {
        ram_touch(Z_GLYPH);
        atomic_store(&ram_zones[Z_GLYPH].used, glyph_bytes);
    }
    if (f->used * 4 >= f->cap * 3) {
        const u32 cap = f->cap ? f->cap * 2 : 128;
        u32 *k = calloc(cap, 4); Glyph **v = calloc(cap, sizeof(*v));
        if (!k || !v) { free(k); free(v); return NULL; }
        for (u32 i = 0; i < f->cap; i++) if (f->key[i]) { u32 h = f->key[i] * 2654435761u & (cap - 1); while (k[h]) h = (h + 1) & (cap - 1); k[h] = f->key[i]; v[h] = f->val[i]; }
        free(f->key); free(f->val);
        f->key = k; f->val = v; f->cap = cap;
    }
    u32 h = key * 2654435761u & (f->cap - 1);
    while (f->key[h] && f->key[h] != key) h = (h + 1) & (f->cap - 1);
    if (!f->key[h]) f->key[h] = key, f->used++;
    return &f->val[h];
}
static int face_advance(const FontFace *f, u32 gid) { const u32 i = MIN(gid, (u32)MAX(f->hmetrics - 1, 0)); return (int)f16(f, f->t[FT_hmtx].at + i * 4); }
static int hdmx_advance(const FontFace *f, u32 gid, int ppem) { // bề rộng đã tinh chỉnh do người làm phông ghi sẵn cho từng cỡ
    const u32 at = f->t[FT_hdmx].at, n = f16(f, at + 2), size = f32be(f, at + 4);
    if (!at || ppem > 255) return -1;
    for (u32 i = 0; i < n && i < 256; i++) if ((int)f8(f, at + 8 + i * size) == ppem) return gid + 2 < size ? (int)f8(f, at + 8 + i * size + 2 + gid) : -1;
    return -1;
}
static bool wide_char(u32 c) { return (c >= 0x1100 && c <= 0x115f) || (c >= 0x2e80 && c <= 0xa4cf) || (c >= 0xac00 && c <= 0xd7a3) || (c >= 0xf900 && c <= 0xfaff) || (c >= 0xfe30 && c <= 0xfe6f) || (c >= 0xff00 && c <= 0xff60) || (c >= 0xffe0 && c <= 0xffe6) || (c >= 0x20000 && c <= 0x3ffff); }
static bool fit_char(u32 c) { return c < 0x590 || (c >= 0x1e00 && c < 0x2000) || (c >= 0x20a0 && c < 0x20d0); } // La-tinh, Hy Lạp, Ki-rin: có chân và đỉnh chữ để nắn

// Nắn theo chiều dọc: chân chữ, đỉnh chữ thường, đỉnh chữ hoa rơi đúng mép điểm ảnh, nên hàng ngang sắc nét dù phông không có lệnh tinh chỉnh.
typedef struct { float in[10], out[10], scale; int n; } Fit;
static void fit_make(FontFace *f, double ey, Fit *o) {
    face_measure(f);
    o->n = 0; o->scale = (float)(ey / f->upem);
    if (f->zone[1] <= 0 || ey > 100) return;
    float last = -1e9f, top = -1e9f;
    for (int i = 0; i < 4; i++) {
        const float z = (float)f->zone[i] * o->scale, v = MIN((float)f->over[i] * o->scale, .6f);
        if (i && z - last < (i == 1 ? 2.f : .8f)) continue; // hai vạch quá gần nhau
        float to = i ? roundf(z) : 0;
        if (to <= top) to = top + 1;
        if (!i && v > 0) o->in[o->n] = -v, o->out[o->n++] = 0;
        o->in[o->n] = z; o->out[o->n++] = to;
        if (i && v > 0) o->in[o->n] = z + v, o->out[o->n++] = to;
        last = z + v; top = to;
    }
}
static float fit_y(const Fit *f, float y) {
    if (!f->n) return y;
    if (y <= f->in[0]) return y - f->in[0] + f->out[0];
    for (int i = 1; i < f->n; i++) if (y <= f->in[i]) return f->out[i - 1] + (y - f->in[i - 1]) * (f->out[i] - f->out[i - 1]) / (f->in[i] - f->in[i - 1]);
    return y - f->in[f->n - 1] + f->out[f->n - 1];
}
// Nét viền tính bằng điểm ảnh, đã co giãn, nghiêng, nắn, xoay.
static void font_shape(const Font *f, FontFace *face, u32 gid, bool fit, double squeeze, Outline *o) {
    Fit z = { .n = 0 };
    const float kx = (float)(f->ex * squeeze / face->upem), ky = (float)(f->ey / face->upem), slant = f->italic && !face->italic ? .25f : 0;
    face_outline(face, gid, o);
    if (fit && !f->turned) fit_make(face, f->ey, &z);
    for (int i = 0; i < o->n; i++) for (int k = 0; k < 3; k++) {
        const float px = o->s[i].x[k] * kx, py = o->s[i].y[k] * ky, y = fit_y(&z, py), x = px + py * slant;
        if (f->turned) o->s[i].x[k] = (float)(x * f->turn[0] + y * f->turn[2]), o->s[i].y[k] = (float)(x * f->turn[1] + y * f->turn[3]);
        else o->s[i].x[k] = x, o->s[i].y[k] = y;
    }
}
static Glyph *outline_glyph(const Outline *o, int smear) { // smear: làm đậm bằng cách loang sang phải chừng này điểm
    float b[4] = { 0 }; int l = 0, t = 0, w = 0, h = 0;
    if (o->n) outline_box(o, b), l = (int)floorf(b[0]), t = (int)ceilf(b[3]), w = (int)ceilf(b[2]) - l, h = t - (int)floorf(b[1]);
    if (w <= 0 || h <= 0 || w > 8000 || h > 8000) l = t = w = h = 0;
    const int W = w ? w + smear : 0;
    Glyph *g = calloc(1, sizeof(*g) + (size_t)W * (size_t)h);
    if (!g) return NULL;
    g->l = (i16)l; g->t = (i16)t; g->w = (u16)W; g->h = (u16)h;
    Raster r = { w ? calloc((size_t)(w + 2) * (size_t)h, 4) : NULL, w, h };
    if (!r.acc) return g;
    outline_draw(&r, o, (float)-l, (float)t);
    for (int y = 0; y < h; y++) {
        const float *a = r.acc + (size_t)y * (size_t)(w + 2); u8 *q = g->px + (size_t)y * (size_t)W; float sum = 0;
        for (int x = 0; x < w; x++) { sum += a[x]; const float v = fabsf(sum); q[x] = (u8)(fminf(v, 1) * 255 + .5f); }
        for (int k = 0; k < smear; k++) for (int x = W - 1; x > 0; x--) if (q[x - 1] > q[x]) q[x] = q[x - 1];
    }
    free(r.acc);
    return g;
}

// ---- mượn chữ ----
static FontFace **chain; static int chain_n; static u32 chain_epoch;
static int cmp_rank(const void *a, const void *b) { return (*(FontFace *const *)a)->rank - (*(FontFace *const *)b)->rank; }
static void chain_make(void) {
    static const char *const prefer[] = { "Segoe UI", "Tahoma", "Arial", "Noto Sans", "Roboto", "Liberation Sans", "DejaVu Sans", "FreeSans", "Microsoft YaHei", "SimSun", "MS Gothic", "Malgun Gothic", "Noto Sans CJK JP", "Noto Sans CJK SC", "WenQuanYi Zen Hei", "IPAGothic", "Droid Sans Fallback" };
    if (chain_epoch == font_epoch) return;
    chain_epoch = font_epoch;
    FontFace **p = realloc(chain, (size_t)MAX(face_n, 1) * sizeof(*p));
    if (!p) return;
    chain = p; chain_n = 0;
    for (int i = 0; i < face_n; i++) {
        FontFace *f = faces[i];
        if (f->dead || f->symbol) continue;
        f->rank = 1000 + abs(f->weight - 400) + (f->italic ? 500 : 0) + (f->fixed ? 100 : 0) + (face_named_a(f, "Unifont", 7) || face_named_a(f, "Unifont-JP", 10) ? 5000 : 0);
        for (size_t k = 0; k < sizeof(prefer) / sizeof(*prefer); k++) if (f->rank < 1100 && face_named_a(f, prefer[k], strlen(prefer[k]))) f->rank = (int)k;
        chain[chain_n++] = f;
    }
    qsort(chain, (size_t)chain_n, sizeof(*chain), cmp_rank);
}
static FontFace *list_face(const char *list, u32 ch) { // mặt đầu tiên trong danh sách tên có chữ này, ưu tiên nét thường
    for (const char *s = list; s && *s;) {
        const char *e = strchr(s, '|'); const size_t n = e ? (size_t)(e - s) : strlen(s); FontFace *best = NULL;
        for (int i = 0; i < face_n; i++) if (!faces[i]->dead && face_named_a(faces[i], s, n) && (!ch || face_gid(faces[i], ch)) && (!best || abs(faces[i]->weight - 400) + faces[i]->italic * 500 < abs(best->weight - 400) + best->italic * 500)) best = faces[i];
        if (best) return best;
        s = e ? e + 1 : NULL;
    }
    return NULL;
}
static FontFace *borrow_face(u32 ch, u8 charset) {
    static struct { u32 ch, epoch; FontFace *f; } memo[2048];
    const u32 h = (ch * 2654435761u ^ (u32)charset * 77) >> 21;
    if (memo[h].ch == (ch | (u32)charset << 24) && memo[h].epoch == font_epoch) return memo[h].f;
    FontFace *f = NULL;
    if (wide_char(ch)) f = list_face(kind_list[charset == 128 ? FK_JP : charset == 136 ? FK_TC : charset == 129 ? FK_KR : charset == 134 ? FK_SC : ch >= 0x3040 && ch < 0x3100 ? FK_JP : ch >= 0xac00 && ch < 0xd7a4 ? FK_KR : FK_SC], ch);
    chain_make();
    for (int i = 0; i < chain_n && !f; i++) if (face_gid(chain[i], ch)) f = chain[i];
    memo[h].ch = ch | (u32)charset << 24; memo[h].epoch = font_epoch; memo[h].f = f;
    return f;
}

// ---- phông điểm dự phòng ----
// Phông 8x16 tự vẽ: mỗi ký tự là 13 hàng, hàng đầu đặt ở hàng 3 của ô, chân chữ ở hàng 12, đuôi chữ xuống tới hàng 15.
static const u8 glyphs[95][13] = {
    { 0 },
    { 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0, 0x10, 0x10 },                    // !
    { 0x24, 0x24, 0x24 },                                                           // "
    { 0x24, 0x24, 0x24, 0x7e, 0x24, 0x24, 0x7e, 0x24, 0x24, 0x24 },                 // #
    { 0x10, 0x3c, 0x52, 0x50, 0x50, 0x3c, 0x12, 0x12, 0x52, 0x3c, 0x10 },           // $
    { 0x62, 0x64, 0x04, 0x08, 0x08, 0x10, 0x10, 0x20, 0x26, 0x46 },                 // %
    { 0x30, 0x48, 0x48, 0x48, 0x30, 0x52, 0x4a, 0x44, 0x4a, 0x32 },                 // &
    { 0x10, 0x10, 0x10 },                                                           // '
    { 0x08, 0x10, 0x10, 0x20, 0x20, 0x20, 0x20, 0x10, 0x10, 0x08 },                 // (
    { 0x20, 0x10, 0x10, 0x08, 0x08, 0x08, 0x08, 0x10, 0x10, 0x20 },                 // )
    { 0, 0, 0x10, 0x54, 0x38, 0x38, 0x54, 0x10 },                                   // *
    { 0, 0, 0x10, 0x10, 0x10, 0x7c, 0x10, 0x10, 0x10 },                             // +
    { 0, 0, 0, 0, 0, 0, 0, 0, 0x18, 0x18, 0x08, 0x10 },                             // ,
    { 0, 0, 0, 0, 0, 0x7c },                                                        // -
    { 0, 0, 0, 0, 0, 0, 0, 0, 0x18, 0x18 },                                         // .
    { 0x02, 0x04, 0x04, 0x08, 0x08, 0x10, 0x10, 0x20, 0x20, 0x40 },                 // /
    { 0x3c, 0x42, 0x42, 0x46, 0x4a, 0x52, 0x62, 0x42, 0x42, 0x3c },                 // 0
    { 0x10, 0x30, 0x50, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x7c },                 // 1
    { 0x3c, 0x42, 0x42, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40, 0x7e },                 // 2
    { 0x3c, 0x42, 0x02, 0x02, 0x1c, 0x02, 0x02, 0x02, 0x42, 0x3c },                 // 3
    { 0x04, 0x0c, 0x14, 0x24, 0x24, 0x44, 0x7e, 0x04, 0x04, 0x04 },                 // 4
    { 0x7e, 0x40, 0x40, 0x40, 0x7c, 0x02, 0x02, 0x02, 0x42, 0x3c },                 // 5
    { 0x1c, 0x20, 0x40, 0x40, 0x7c, 0x42, 0x42, 0x42, 0x42, 0x3c },                 // 6
    { 0x7e, 0x02, 0x02, 0x04, 0x04, 0x08, 0x08, 0x10, 0x10, 0x10 },                 // 7
    { 0x3c, 0x42, 0x42, 0x42, 0x3c, 0x42, 0x42, 0x42, 0x42, 0x3c },                 // 8
    { 0x3c, 0x42, 0x42, 0x42, 0x42, 0x3e, 0x02, 0x02, 0x04, 0x38 },                 // 9
    { 0, 0, 0, 0x18, 0x18, 0, 0, 0, 0x18, 0x18 },                                   // :
    { 0, 0, 0, 0x18, 0x18, 0, 0, 0, 0x18, 0x18, 0x08, 0x10 },                       // ;
    { 0, 0x04, 0x08, 0x10, 0x20, 0x40, 0x20, 0x10, 0x08, 0x04 },                    // <
    { 0, 0, 0, 0x7e, 0, 0, 0x7e },                                                  // =
    { 0, 0x40, 0x20, 0x10, 0x08, 0x04, 0x08, 0x10, 0x20, 0x40 },                    // >
    { 0x3c, 0x42, 0x42, 0x02, 0x04, 0x08, 0x10, 0, 0x10, 0x10 },                    // ?
    { 0x3c, 0x42, 0x42, 0x4e, 0x52, 0x52, 0x52, 0x4e, 0x40, 0x3e },                 // @
    { 0x18, 0x24, 0x24, 0x42, 0x42, 0x42, 0x7e, 0x42, 0x42, 0x42 },                 // A
    { 0x7c, 0x42, 0x42, 0x42, 0x7c, 0x42, 0x42, 0x42, 0x42, 0x7c },                 // B
    { 0x3c, 0x42, 0x40, 0x40, 0x40, 0x40, 0x40, 0x40, 0x42, 0x3c },                 // C
    { 0x78, 0x44, 0x42, 0x42, 0x42, 0x42, 0x42, 0x42, 0x44, 0x78 },                 // D
    { 0x7e, 0x40, 0x40, 0x40, 0x7c, 0x40, 0x40, 0x40, 0x40, 0x7e },                 // E
    { 0x7e, 0x40, 0x40, 0x40, 0x7c, 0x40, 0x40, 0x40, 0x40, 0x40 },                 // F
    { 0x3c, 0x42, 0x40, 0x40, 0x40, 0x4e, 0x42, 0x42, 0x46, 0x3a },                 // G
    { 0x42, 0x42, 0x42, 0x42, 0x7e, 0x42, 0x42, 0x42, 0x42, 0x42 },                 // H
    { 0x38, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x38 },                 // I
    { 0x0e, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x44, 0x44, 0x38 },                 // J
    { 0x42, 0x44, 0x48, 0x50, 0x60, 0x60, 0x50, 0x48, 0x44, 0x42 },                 // K
    { 0x40, 0x40, 0x40, 0x40, 0x40, 0x40, 0x40, 0x40, 0x40, 0x7e },                 // L
    { 0x82, 0xc6, 0xc6, 0xaa, 0xaa, 0x92, 0x92, 0x82, 0x82, 0x82 },                 // M
    { 0x42, 0x62, 0x62, 0x52, 0x52, 0x4a, 0x4a, 0x46, 0x46, 0x42 },                 // N
    { 0x3c, 0x42, 0x42, 0x42, 0x42, 0x42, 0x42, 0x42, 0x42, 0x3c },                 // O
    { 0x7c, 0x42, 0x42, 0x42, 0x42, 0x7c, 0x40, 0x40, 0x40, 0x40 },                 // P
    { 0x3c, 0x42, 0x42, 0x42, 0x42, 0x42, 0x42, 0x52, 0x4a, 0x3c, 0x06 },           // Q
    { 0x7c, 0x42, 0x42, 0x42, 0x7c, 0x50, 0x48, 0x44, 0x44, 0x42 },                 // R
    { 0x3c, 0x42, 0x40, 0x40, 0x30, 0x0c, 0x02, 0x02, 0x42, 0x3c },                 // S
    { 0x7c, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10 },                 // T
    { 0x42, 0x42, 0x42, 0x42, 0x42, 0x42, 0x42, 0x42, 0x42, 0x3c },                 // U
    { 0x42, 0x42, 0x42, 0x42, 0x42, 0x24, 0x24, 0x24, 0x18, 0x18 },                 // V
    { 0x82, 0x82, 0x82, 0x82, 0x92, 0x92, 0xaa, 0xaa, 0x44, 0x44 },                 // W
    { 0x42, 0x42, 0x24, 0x24, 0x18, 0x18, 0x24, 0x24, 0x42, 0x42 },                 // X
    { 0x44, 0x44, 0x44, 0x28, 0x28, 0x10, 0x10, 0x10, 0x10, 0x10 },                 // Y
    { 0x7e, 0x02, 0x04, 0x04, 0x08, 0x10, 0x20, 0x20, 0x40, 0x7e },                 // Z
    { 0x38, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x38 },                 // [
    { 0x40, 0x20, 0x20, 0x10, 0x10, 0x08, 0x08, 0x04, 0x04, 0x02 },                 // gạch chéo ngược
    { 0x38, 0x08, 0x08, 0x08, 0x08, 0x08, 0x08, 0x08, 0x08, 0x38 },                 // ]
    { 0x10, 0x28, 0x44 },                                                           // ^
    { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x7e },                                      // _
    { 0x20, 0x10, 0x08 },                                                           // `
    { 0, 0, 0, 0x3c, 0x02, 0x02, 0x3e, 0x42, 0x46, 0x3a },                          // a
    { 0x40, 0x40, 0x40, 0x5c, 0x62, 0x42, 0x42, 0x42, 0x62, 0x5c },                 // b
    { 0, 0, 0, 0x3c, 0x42, 0x40, 0x40, 0x40, 0x42, 0x3c },                          // c
    { 0x02, 0x02, 0x02, 0x3a, 0x46, 0x42, 0x42, 0x42, 0x46, 0x3a },                 // d
    { 0, 0, 0, 0x3c, 0x42, 0x42, 0x7e, 0x40, 0x42, 0x3c },                          // e
    { 0x0c, 0x12, 0x10, 0x10, 0x7c, 0x10, 0x10, 0x10, 0x10, 0x10 },                 // f
    { 0, 0, 0, 0x3a, 0x46, 0x42, 0x42, 0x42, 0x46, 0x3a, 0x02, 0x42, 0x3c },        // g
    { 0x40, 0x40, 0x40, 0x5c, 0x62, 0x42, 0x42, 0x42, 0x42, 0x42 },                 // h
    { 0, 0x10, 0, 0x30, 0x10, 0x10, 0x10, 0x10, 0x10, 0x38 },                       // i
    { 0, 0x04, 0, 0x0c, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x44, 0x38 },           // j
    { 0x40, 0x40, 0x40, 0x44, 0x48, 0x50, 0x60, 0x50, 0x48, 0x44 },                 // k
    { 0x30, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x38 },                 // l
    { 0, 0, 0, 0xec, 0x92, 0x92, 0x92, 0x92, 0x92, 0x92 },                          // m
    { 0, 0, 0, 0x5c, 0x62, 0x42, 0x42, 0x42, 0x42, 0x42 },                          // n
    { 0, 0, 0, 0x3c, 0x42, 0x42, 0x42, 0x42, 0x42, 0x3c },                          // o
    { 0, 0, 0, 0x5c, 0x62, 0x42, 0x42, 0x42, 0x62, 0x5c, 0x40, 0x40, 0x40 },        // p
    { 0, 0, 0, 0x3a, 0x46, 0x42, 0x42, 0x42, 0x46, 0x3a, 0x02, 0x02, 0x02 },        // q
    { 0, 0, 0, 0x5c, 0x62, 0x40, 0x40, 0x40, 0x40, 0x40 },                          // r
    { 0, 0, 0, 0x3e, 0x40, 0x40, 0x3c, 0x02, 0x02, 0x7c },                          // s
    { 0, 0x10, 0x10, 0x7c, 0x10, 0x10, 0x10, 0x10, 0x12, 0x0c },                    // t
    { 0, 0, 0, 0x42, 0x42, 0x42, 0x42, 0x42, 0x46, 0x3a },                          // u
    { 0, 0, 0, 0x42, 0x42, 0x42, 0x24, 0x24, 0x18, 0x18 },                          // v
    { 0, 0, 0, 0x82, 0x82, 0x92, 0x92, 0xaa, 0x44, 0x44 },                          // w
    { 0, 0, 0, 0x42, 0x42, 0x24, 0x18, 0x24, 0x42, 0x42 },                          // x
    { 0, 0, 0, 0x42, 0x42, 0x42, 0x42, 0x42, 0x46, 0x3a, 0x02, 0x42, 0x3c },        // y
    { 0, 0, 0, 0x7e, 0x04, 0x08, 0x10, 0x20, 0x40, 0x7e },                          // z
    { 0x0c, 0x10, 0x10, 0x10, 0x20, 0x10, 0x10, 0x10, 0x10, 0x0c },                 // {
    { 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10 },           // |
    { 0x30, 0x08, 0x08, 0x08, 0x04, 0x08, 0x08, 0x08, 0x08, 0x30 },                 // }
    { 0, 0, 0, 0, 0x32, 0x4c },                                                     // ~
};
static const u8 glyph_box[13] = { 0x7e, 0x42, 0x42, 0x42, 0x42, 0x42, 0x42, 0x42, 0x42, 0x7e };
// Chữ có dấu vẽ bằng chữ cái gốc không dấu: chưa đẹp nhưng đọc được, hơn là một dãy ô vuông.
static u32 plain_letter(u32 ch) {
    if (ch >= 0xc0 && ch <= 0xff) return (u8)"AAAAAAACEEEEIIIIDNOOOOOxOUUUUYPsaaaaaaaceeeeiiiidnooooo/ouuuuypy"[ch - 0xc0];
    if (ch >= 0x1ea0 && ch <= 0x1ef9) { const u32 k = ch - 0x1ea0; return (u8)(k < 0x18 ? 'A' : k < 0x28 ? 'E' : k < 0x2c ? 'I' : k < 0x44 ? 'O' : k < 0x52 ? 'U' : 'Y') + (k & 1) * 32; }
    switch (ch) {
    case 0x102: return 'A'; case 0x103: return 'a'; case 0x110: return 'D'; case 0x111: return 'd'; case 0x128: return 'I'; case 0x129: return 'i'; case 0x168: return 'U'; case 0x169: return 'u';
    case 0x1a0: return 'O'; case 0x1a1: return 'o'; case 0x1af: return 'U'; case 0x1b0: return 'u'; case 0xa0: return ' '; case 0x2013: case 0x2014: return '-'; case 0x2018: case 0x2019: return '\''; case 0x201c: case 0x201d: return '"'; case 0x2026: return '.';
    default: return ch;
    }
}
static const u8 *glyph_bits(u32 ch) { ch = plain_letter(ch); return ch < 32 ? glyphs[0] : ch < 127 ? glyphs[ch - 32] : glyph_box; }
static Glyph *dot_glyph(const Font *f, u32 ch) {
    const u8 *b = glyph_bits(ch); u32 row[13], all = 0; int t = 13, e = 0;
    for (int y = 0; y < 13; y++) { // bit 11 là cột trái của ô
        u32 v = (u32)b[y] << 4;
        if (f->bold) v |= v >> 1;
        if (f->italic) v = v << 2 >> ((y + 1) / 4);
        if ((row[y] = v)) t = MIN(t, y), e = y + 1;
        all |= v;
    }
    const int left = all ? 13 - (31 - __builtin_clz(all)) : 0, right = all ? 14 - __builtin_ctz(all) : 0, k = f->k, w = (right - left) * k, h = all ? (e - t) * k : 0;
    Glyph *g = calloc(1, sizeof(*g) + (size_t)w * (size_t)h);
    if (!g) return NULL;
    *g = (Glyph){ .l = (i16)((left - 2) * k), .t = (i16)((10 - t) * k), .adv = (i16)(8 * k), .w = (u16)w, .h = (u16)h, .gid = ch };
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) g->px[y * w + x] = row[t + y / k] >> (13 - left - x / k) & 1 ? 255 : 0;
    return g;
}

static Glyph *face_glyph(const Font *f, FontFace *face, u32 gid, u32 ch) {
    const double natural = face_advance(face, gid) * f->ex / face->upem; double squeeze = 1; int room = 0;
    if (f->cell || !f->face) { room = ch && wide_char(ch) ? (int)lround(f->ex) : (int)lround(f->ex / 2); if (!f->face) room = ch && wide_char(ch) ? 16 * f->k : 8 * f->k; if (natural > room + .5) squeeze = room / natural; }
    const bool heavy = f->bold && face->weight < 550; const int smear = heavy ? MAX(1, (int)lround(f->ey / 24)) : 0;
    Outline o = { 0 };
    font_shape(f, face, gid, !ch || fit_char(ch), squeeze, &o);
    Glyph *g = outline_glyph(&o, smear);
    free(o.s);
    if (!g) return NULL;
    int adv = room ? room : -1;
    if (adv < 0 && !f->sub && fabs(f->ex - f->ey) < 1e-9 && !f->turned) adv = hdmx_advance(face, gid, (int)f->ppem);
    if (adv < 0) adv = (int)lround(natural);
    g->adv = (i16)(adv + (room || !adv ? 0 : heavy ? 1 : 0));
    if (room) g->l = (i16)(g->l + (int)lround((room - natural * squeeze) / 2));
    g->gid = gid; g->face = face;
    return g;
}
static const Glyph no_glyph;
static const Glyph *font_char(Font *f, u32 ch) {
    Glyph **slot = glyph_slot(f, ch + 1);
    if (!slot) return &no_glyph;
    if (*slot) return *slot;
    FontFace *face = f->face; u32 gid = face ? face_gid(face, ch) : 0; const bool blank = ch < 32 || ch == 0x200b || ch == 0x200c || ch == 0x200d || ch == 0xfeff || (ch >= 0xfe00 && ch <= 0xfe0f);
    if (!face && ch < 127) { *slot = dot_glyph(f, ch); goto done; }
    if (!gid && blank) { if ((*slot = calloc(1, sizeof(Glyph))) && ch < 32) (*slot)->adv = 0; goto done; }
    if (!gid) { FontFace *b = borrow_face(ch, f->lf.charset); if (b) face = b, gid = face_gid(b, ch); }
    *slot = face ? face_glyph(f, face, gid, ch) : dot_glyph(f, ch);
done:
    if (*slot) glyph_note(*slot);
    return *slot ? *slot : &no_glyph;
}
static const Glyph *font_gid(Font *f, u32 gid) { // ETO_GLYPH_INDEX
    if (!f->face) return font_char(f, gid);
    Glyph **slot = glyph_slot(f, 0x80000000u | gid);
    if (!slot) return &no_glyph;
    if (!*slot && (*slot = face_glyph(f, f->face, gid < (u32)f->face->glyphs ? gid : 0, 0))) glyph_note(*slot);
    return *slot ? *slot : &no_glyph;
}

// ---- chọn mặt chữ theo LOGFONT ----
static const struct Subst *subst_of(const u16 *name) { for (int i = 0; i < SUBSTS; i++) if (name_is(name, substs[i].name, strlen(substs[i].name))) return &substs[i]; return NULL; }
static int style_cost(const FontFace *f, const LogFont *lf) { const int want = lf->weight ? lf->weight : 400; return abs(f->weight - want) + (f->weight > 500 && want < 500 ? 200 : 0) + (f->italic != (lf->italic != 0) ? 400 : 0); }
static FontFace *best_named(const LogFont *lf, const u16 *w, const char *a, size_t n) {
    FontFace *best = NULL; int cost = 1 << 30;
    for (int i = 0; i < face_n; i++) {
        if (faces[i]->dead || !(w ? face_named(faces[i], w) : face_named_a(faces[i], a, n))) continue;
        int c = style_cost(faces[i], lf) + (w ? !wsame(faces[i]->names[0], w) : !name_is(faces[i]->names[0], a, n)) * 20;
        if (c < cost) cost = c, best = faces[i];
    }
    return best;
}
static FontFace *best_listed(const LogFont *lf, const char *list) {
    for (const char *s = list; s && *s;) {
        const char *e = strchr(s, '|'); const size_t n = e ? (size_t)(e - s) : strlen(s); FontFace *f = best_named(lf, NULL, s, n);
        if (f) return f;
        s = e ? e + 1 : NULL;
    }
    return NULL;
}
static FontFace *font_pick(const LogFont *lf, const struct Subst **sub) {
    u16 name[33]; memcpy(name, lf->face, 64); name[32] = 0;
    const u16 *w = name[0] == '@' ? name + 1 : name; // @ là bản chữ dọc
    *sub = NULL;
    FontFace *f = *w ? best_named(lf, w, NULL, 0) : NULL;
    if (f) return f;
    int kind = lf->charset == 128 ? FK_JP : lf->charset == 134 ? FK_SC : lf->charset == 136 ? FK_TC : lf->charset == 129 ? FK_KR : lf->charset == 2 ? FK_SYMBOL : (lf->pitch & 0xf0) == 0x10 ? FK_SERIF : (lf->pitch & 0xf0) == 0x30 || (lf->pitch & 3) == 1 ? FK_MONO : FK_SANS;
    if ((*sub = subst_of(w))) { kind = (*sub)->kind; if ((*sub)->to) f = best_listed(lf, (*sub)->to); }
    if (!f) f = best_listed(lf, kind_list[kind]);
    if (!f) f = best_listed(lf, kind_list[FK_SANS]);
    for (int cost = 1 << 30, i = 0; i < face_n && (!f || cost < 1 << 30); i++) if (!faces[i]->dead && !faces[i]->symbol && style_cost(faces[i], lf) < cost) cost = style_cost(faces[i], lf), f = faces[i];
    return f;
}
static bool vdmx_size(const FontFace *f, int ppem, int *asc, int *desc) { // bảng chiều cao đã tinh chỉnh của từng cỡ
    const u32 at = f->t[FT_vdmx].at, n = f16(f, at + 4);
    for (u32 i = 0; at && i < n; i++) {
        const u32 r = at + 6 + i * 4, x = f8(f, r + 1), lo = f8(f, r + 2), hi = f8(f, r + 3);
        if (x && !(lo <= x && x <= hi)) continue; // tỉ lệ 1:1
        const u32 g = at + f16(f, at + 6 + n * 4 + i * 2), k = f16(f, g);
        for (u32 j = 0; j < k; j++) if ((int)f16(f, g + 4 + j * 6) == ppem) { *asc = s16(f, g + 6 + j * 6); *desc = -s16(f, g + 8 + j * 6); return true; }
        return false;
    }
    return false;
}
static void size_at(const Font *f, int ppem, int *asc, int *desc) {
    if (f->sub) {
        if (f->sub->asc == 2210 && ppem == 12) { *asc = 12; *desc = 3; return; } // Segoe UI 9 point cao 15 điểm
        *asc = (int)lround(f->sub->asc * ppem / 2048.); *desc = (int)lround(f->sub->desc * ppem / 2048.);
    } else if (!vdmx_size(f->face, ppem, asc, desc)) *asc = (int)lround((double)f->face->win_asc * ppem / f->face->upem), *desc = (int)lround((double)f->face->win_desc * ppem / f->face->upem);
}
static bool dotted_name(const u16 *w) { return name_is(w, "Fixedsys", 8) || name_is(w, "Terminal", 8) || name_is(w, "Vigil", 5); }

static void fonts_flush(void) { while (fonts) { Font *f = fonts; fonts = f->next; font_drop_glyphs(f); free(f); } glyph_bytes = 0; font_gen++;
    if (opt_on(OPT_MEM_DYNAMIC)) ram_sample(Z_GLYPH, 0, 0);
}
// Tách bảng trong khoá, trả các ảnh chữ ngoài khoá.
static void glyph_shrink(int level) {
    (void)level;
    if (pthread_mutex_trylock(gui_mutex())) return;
    Font *old = fonts;
    fonts = NULL; glyph_bytes = 0; font_gen++;
    ram_sample(Z_GLYPH, 0, 0);
    pthread_mutex_unlock(gui_mutex());
    while (old) {
        Font *f = old; old = f->next;
        font_drop_glyphs(f); free(f);
    }
}
static void fonts_trim(void) { if (glyph_bytes > (opt_on(OPT_MEM_DYNAMIC) ? ram_max(Z_GLYPH) : 48u << 20)) fonts_flush(); } // chỉ gọi lúc chưa giữ con trỏ Glyph nào

// sx, sy: số điểm ảnh trên một đơn vị logic. turn: phép xoay thêm của DC (ma trận 2x2), NULL nếu không có.
static Font *font_open(const LogFont *want, double sx, double sy, const double *turn) {
    fonts_scan();
    LogFont lf = *want;
    u16 *end = lf.face + wlen(want->face[31] ? (const u16[1]){ 0 } : want->face); // xoá phần rác sau tên để so được bằng memcmp
    if (want->face[31]) end = lf.face + 31;
    memset(end, 0, (size_t)((u8 *)(lf.face + 32) - (u8 *)end));
    const double id[4] = { 1, 0, 0, 1 }, *t = turn ? turn : id; int count = 0;
    for (Font **p = &fonts; *p; p = &(*p)->next, count++) {
        Font *f = *p;
        if (f->epoch != font_epoch || memcmp(&f->lf, &lf, sizeof(lf)) || f->sx != sx || f->sy != sy || memcmp(f->turn, t, sizeof(f->turn))) continue;
        *p = f->next; f->next = fonts; fonts = f; // hay dùng thì đứng đầu
        return f;
    }
    if (count > 200) fonts_flush();
    Font *f = calloc(1, sizeof(*f));
    if (!f) die("hết bộ nhớ");
    f->lf = lf; f->sx = sx; f->sy = sy; memcpy(f->turn, t, sizeof(f->turn)); f->epoch = font_epoch;
    f->next = fonts; fonts = f;
    f->weight = lf.weight ? lf.weight : 400;
    f->aa = lf.quality != 3; // NONANTIALIASED_QUALITY
    f->face = dotted_name(lf.face) ? NULL : font_pick(&lf, &f->sub);
    f->bold = f->weight >= 600; f->italic = lf.italic;
    double h = lf.height * fabs(sy);
    if (!lf.height) h = 16;
    if (!f->face) {
        h = h < 0 ? -h * 16 / 13 : h; // chiều cao âm là cỡ chữ không kể phần đệm
        const int k = f->k = MAX(1, MIN(64, ((int)h + 7) / 16));
        f->ppem = f->ey = f->ex = 13 * k;
        f->ascent = 13 * k; f->descent = 3 * k; f->height = 16 * k; f->inner = 3 * k; f->ave = f->widest = 8 * k;
        f->under_y = 14 * k; f->strike_y = 8 * k; f->under_h = f->strike_h = k;
        return f;
    }
    int ppem = MAX((int)lround(fabs(h)), 1), a, d;
    if (h > 0) { // dương: chiều cao cả ô. Lấy cỡ lớn nhất còn vừa
        const double cell = f->sub ? (f->sub->asc + f->sub->desc) / 2048. : (double)(f->face->win_asc + f->face->win_desc) / f->face->upem;
        ppem = MAX((int)(h / (cell > 0 ? cell : 1.2)) + 2, 1);
        for (size_at(f, ppem, &a, &d); ppem > 1 && a + d > (int)lround(h); ) size_at(f, --ppem, &a, &d);
    }
    ppem = MIN(ppem, 4000);
    size_at(f, ppem, &a, &d);
    f->ppem = f->ey = ppem;
    f->ex = ppem * (f->sub ? f->sub->wide / 100. : 1);
    f->cell = f->sub && f->sub->cell;
    f->ascent = MAX(a, 1); f->descent = MAX(d, 0); f->height = f->ascent + f->descent; f->inner = MAX(f->height - ppem, 0);
    const int gap = f->face->gap - (f->face->win_asc + f->face->win_desc - f->face->asc - f->face->desc);
    f->outer = f->sub && f->sub->kind > FK_MONO ? 0 : MAX((int)lround((double)gap * ppem / f->face->upem), 0);
    const double avg = f->face->avg > 0 ? f->face->avg : f->face->upem / 2.;
    double natural = f->cell ? ppem / 2. : avg / f->face->upem * f->ex;
    if (lf.width && natural > 0) { const double w = fabs(lf.width * sx); f->ex *= w / natural; natural = w; f->cell = false; }
    f->ave = MAX((int)lround(natural), 1);
    f->widest = MAX((int)lround(f16(f->face, f->face->t[FT_hhea].at + 10) * f->ex / f->face->upem), f->ave);
    f->under_h = f->strike_h = MAX(1, (int)lround(f->face->under_h * f->ey / f->face->upem));
    f->under_y = f->ascent + MAX(1, (int)lround(-f->face->under_y * f->ey / f->face->upem) - f->under_h / 2);
    f->under_y = MIN(f->under_y, f->ascent + MAX(f->descent - f->under_h, 0));
    f->strike_y = f->ascent - (int)lround(f->face->strike_y * f->ey / f->face->upem);
    f->turned = lf.esc % 3600 != 0 || turn;
    if (lf.esc % 3600) { const double r = lf.esc * M_PI / 1800, c = cos(r), s = sin(r), m[4] = { c, s, -s, c }; for (int i = 0; i < 2; i++) f->turn[i * 2] = m[i * 2] * t[0] + m[i * 2 + 1] * t[2], f->turn[i * 2 + 1] = m[i * 2] * t[1] + m[i * 2 + 1] * t[3]; }
    return f;
}
static bool font_same_key(const Font *f, double sx, double sy) { return f->epoch == font_epoch && f->sx == sx && f->sy == sy; }

// ==== kerning ====
static int gpos_class(const FontFace *f, u32 at, u32 gid) {
    if (f16(f, at) == 1) { const u32 a = f16(f, at + 2), n = f16(f, at + 4); return gid >= a && gid - a < n ? (int)f16(f, at + 6 + (gid - a) * 2) : 0; }
    for (u32 lo = 0, hi = f16(f, at + 2); lo < hi;) { const u32 k = (lo + hi) / 2, r = at + 4 + k * 6; if (gid < f16(f, r)) hi = k; else if (gid > f16(f, r + 2)) lo = k + 1; else return (int)f16(f, r + 4); }
    return 0;
}
static int gpos_cover(const FontFace *f, u32 at, u32 gid) {
    const bool one = f16(f, at) == 1;
    for (u32 lo = 0, hi = f16(f, at + 2); lo < hi;) {
        const u32 k = (lo + hi) / 2, r = at + 4 + k * (one ? 2 : 6), a = f16(f, r), b = one ? a : f16(f, r + 2);
        if (gid < a) hi = k; else if (gid > b) lo = k + 1; else return one ? (int)k : (int)(f16(f, r + 4) + gid - a);
    }
    return -1;
}
static bool gpos_pair(const FontFace *f, u32 at, u32 l, u32 r, int *out) { // một bảng con PairPos
    const int c = gpos_cover(f, at + f16(f, at + 2), l); const u32 v1 = f16(f, at + 4), v2 = f16(f, at + 6), n1 = (u32)__builtin_popcount(v1), n2 = (u32)__builtin_popcount(v2), adv = (u32)__builtin_popcount(v1 & 3) * 2;
    if (c < 0 || !(v1 & 4)) return false;
    if (f16(f, at) == 1) {
        const u32 set = at + f16(f, at + 10 + (u32)c * 2), step = 2 + (n1 + n2) * 2;
        for (u32 lo = 0, hi = f16(f, set); lo < hi;) { const u32 k = (lo + hi) / 2, p = set + 2 + k * step, g = f16(f, p); if (r < g) hi = k; else if (r > g) lo = k + 1; else { *out = s16(f, p + 2 + adv); return true; } }
        return false;
    }
    if (f16(f, at) != 2) return false;
    const u32 k1 = (u32)gpos_class(f, at + f16(f, at + 8), l), k2 = (u32)gpos_class(f, at + f16(f, at + 10), r), c2 = f16(f, at + 14);
    if (k1 >= f16(f, at + 12) || k2 >= c2) return false;
    *out = s16(f, at + 16 + (k1 * c2 + k2) * (n1 + n2) * 2 + adv);
    return true;
}
static int face_kern(const FontFace *f, u32 l, u32 r) { // đơn vị của phông
    const u32 k = f->t[FT_kern].at;
    if (k && f16(f, k) == 0) for (u32 i = 0, at = k + 4; i < f16(f, k + 2) && i < 8; at += MAX(f16(f, at + 2), 6u), i++) {
        if ((f16(f, at + 4) & 0xff07) != 1) continue; // dạng 0, chiều ngang
        const u32 key = l << 16 | r;
        for (u32 lo = 0, hi = f16(f, at + 6); lo < hi;) { const u32 m = (lo + hi) / 2, p = at + 14 + m * 6, v = f32be(f, p); if (key < v) hi = m; else if (key > v) lo = m + 1; else return s16(f, p + 4); }
    }
    const u32 g = f->t[FT_gpos].at;
    if (k || !g) return 0;
    const u32 feats = g + f16(f, g + 6), looks = g + f16(f, g + 8);
    for (u32 i = 0; i < f16(f, feats); i++) {
        if (f32be(f, feats + 2 + i * 6) != 0x6b65726e) continue; // 'kern'
        const u32 ft = feats + f16(f, feats + 6 + i * 6);
        for (u32 j = 0; j < f16(f, ft + 2); j++) {
            const u32 lk = looks + f16(f, looks + 2 + f16(f, ft + 4 + j * 2) * 2), type = f16(f, lk);
            for (u32 s = 0; s < f16(f, lk + 4); s++) {
                u32 sub = lk + f16(f, lk + 6 + s * 2); int v = 0;
                if (type == 9) { if (f16(f, sub + 2) != 2) continue; sub += f32be(f, sub + 4); } else if (type != 2) continue;
                if (gpos_pair(f, sub, l, r, &v)) return v;
            }
        }
        break;
    }
    return 0;
}

// ==== phông do chương trình thêm ====
static int font_add_path(const char *path) { fonts_scan(); FontFile *f = file_open(path); if (!f) return 0; f->refs++; int n = 0; for (int i = 0; i < face_n; i++) if (faces[i]->file == f) n++, faces[i]->dead = false; font_epoch++; return n; }
static int font_remove_path(const char *path) {
    for (FontFile *f = font_files; f; f = f->next) if (f->path && !strcmp(f->path, path) && f->refs > 0) { if (--f->refs == 0) { for (int i = 0; i < face_n; i++) if (faces[i]->file == f) faces[i]->dead = true; font_epoch++; } return 1; }
    return 0;
}
static int font_add_mem(const void *p, size_t n, int *count) { // trả về số hiệu, 0 nếu dữ liệu hỏng
    fonts_scan();
    static int ids = 0x1000;
    FontFile *f = calloc(1, sizeof(*f));
    if (!f || !(f->p = malloc(n + 1))) { free(f); return 0; }
    memcpy(f->p, p, n);
    f->n = n; f->mem = true; f->refs = 1; f->id = ++ids;
    if (!(*count = file_parse(f))) { free(f->p); free(f); return 0; }
    f->next = font_files; font_files = f;
    return f->id;
}
static int font_remove_mem(int id) { for (FontFile *f = font_files; f; f = f->next) if (f->mem && f->id == id && f->refs) { f->refs = 0; for (int i = 0; i < face_n; i++) if (faces[i]->file == f) faces[i]->dead = true; font_epoch++; return 1; } return 0; }

// ==== cho DirectWrite và Direct2D (nt_dwrite.c, nt_d2d.c). Mỗi hàm tự giữ khoá; mặt phông không bao giờ bị giải phóng nên con trỏ giữ lâu được ====
#include "font_api.h"
int vfont_count(void) { gui_lock(); fonts_scan(); const int n = face_n; gui_unlock(); return n; }
void *vfont_at(int i) { gui_lock(); void *f = i < face_n && !faces[i]->dead ? faces[i] : NULL; gui_unlock(); return f; }
// Số đo thiết kế (1/2048 em) mà GDI+ và DirectWrite đọc khác số đo GDI ở vài phông: khoảng cách dòng của Arial, Times New Roman; Microsoft Sans Serif có bảng VDMX riêng cho GDI
static bool design_metric(const struct Subst *b, int *asc, int *desc, int *gap) {
    static const struct { const char *name; i16 asc, desc, gap; } plus[] = { { "Arial", 1854, 434, 67 }, { "Helvetica", 1854, 434, 67 }, { "Times New Roman", 1825, 443, 87 }, { "Times", 1825, 443, 87 }, { "Microsoft Sans Serif", 1888, 430, 0 }, { "MS Sans Serif", 1888, 430, 0 }, { "MS Shell Dlg", 1888, 430, 0 } };
    for (size_t i = 0; i < sizeof plus / sizeof *plus; i++) if (!strcmp(b->name, plus[i].name)) { *asc = plus[i].asc; *desc = plus[i].desc; *gap = plus[i].gap; return true; }
    return false;
}
static void vfont_fill(FontFace *f, const struct Subst *b, VFont *o) {
    memset(o, 0, sizeof(*o));
    o->face = f; o->family = f->names[0]; o->style = f->style; o->path = f->file->path; o->data = f->file->p; o->size = f->file->n; o->upem = f->upem > 0 ? f->upem : 1000; o->glyphs = f->glyphs; o->weight = f->weight; o->italic = f->italic; o->fixed = f->fixed; o->symbol = f->symbol;
    for (int i = 0; i < face_n && faces[i] != f; i++) if (faces[i]->file == f->file) o->index++;
    face_measure(f);
    o->asc = f->win_asc; o->desc = f->win_desc; o->gap = MAX(f->gap - (f->win_asc + f->win_desc - f->asc - f->desc), 0); o->xh = f->zone[1]; o->cap = f->zone[2]; o->under_y = f->under_y; o->under_h = f->under_h; o->strike_y = f->strike_y; o->strike_h = f->strike_h; o->wide = 1;
    if (b) { o->asc = (int)lround(b->asc * o->upem / 2048.); o->desc = (int)lround(b->desc * o->upem / 2048.); o->gap = 0; o->wide = (float)b->wide / 100;
        int asc, desc, gap; if (design_metric(b, &asc, &desc, &gap)) o->asc = (int)lround(asc * o->upem / 2048.), o->desc = (int)lround(desc * o->upem / 2048.), o->gap = (int)lround(gap * o->upem / 2048.);
    }
}
bool vfont_info(void *face, VFont *o) { if (!face) return false; gui_lock(); vfont_fill(face, NULL, o); gui_unlock(); return true; }
bool vfont_find(const u16 *name, int weight, bool italic, bool exact, VFont *o) { // như CreateFont của Windows; exact: chỉ nhận họ có thật hoặc phông Windows mà engine thay được
    LogFont lf = { .weight = weight, .italic = italic, .charset = 1 }; const struct Subst *b = NULL;
    for (int i = 0; i < 31 && name && name[i]; i++) lf.face[i] = name[i];
    gui_lock(); fonts_scan();
    FontFace *f = lf.face[0] && best_named(&lf, lf.face, NULL, 0) ? best_named(&lf, lf.face, NULL, 0) : NULL;
    if (!f && (!exact || subst_of(lf.face))) f = font_pick(&lf, &b);
    if (f) vfont_fill(f, b, o);
    gui_unlock();
    return f != NULL;
}
const char *vfont_subst(int i) { return i >= 0 && i < SUBSTS ? substs[i].name : NULL; }
void *vfont_borrow(u32 ch) { gui_lock(); fonts_scan(); void *f = borrow_face(ch, 1); gui_unlock(); return f; }
u32 vfont_gid(void *f, u32 ch) { return face_gid(f, ch); }
int vfont_advance(void *f, u32 gid) { return face_advance(f, gid); }
int vfont_kern(void *f, u32 l, u32 r) { gui_lock(); const int k = face_kern(f, l, r); gui_unlock(); return k; }
VSeg *vfont_outline(void *f, u32 gid, int *n) { // malloc; toạ độ phông, y hướng lên
    _Static_assert(sizeof(VSeg) == sizeof(Seg), "VSeg là Seg");
    Outline o = { 0 }; gui_lock(); if (gid < (u32)MAX(((FontFace *)f)->glyphs, 1)) face_outline(f, gid, &o); gui_unlock(); *n = o.n; return (VSeg *)o.s;
}
const u8 *vfont_table(void *face, u32 tag, u32 *len) { // tag: bốn chữ, byte đầu ở thấp như DWRITE_MAKE_OPENTYPE_TAG
    const FontFace *f = face; const u8 *want = (const u8 *)&tag; *len = 0; u32 dir = 0;
    if (f->n > 16 && !memcmp(f->p, "ttcf", 4)) { int k = 0; for (int i = 0; i < face_n && faces[i] != f; i++) if (faces[i]->file == f->file) k++; dir = f32be(f, 12 + (size_t)k * 4); }
    for (u32 i = 0, n = f16(f, dir + 4); i < n; i++) { const size_t e = dir + 12 + (size_t)i * 16; if (e + 16 <= f->n && !memcmp(f->p + e, want, 4)) { const u32 at = f32be(f, e + 8), l = f32be(f, e + 12); if (at < f->n && l <= f->n - at) { *len = l; return f->p + at; } } }
    return NULL;
}
void *vfont_load(const void *p, size_t n, int index) { // phông do chương trình đưa vào: nằm ngoài danh sách tìm theo tên
    static struct { u64 hash; size_t n; int id; } seen[64]; static int seen_n; u64 h = 1469598103934665603ull; int id = 0, count = 0, k = 0; void *r = NULL;
    for (size_t i = 0; i < n; i += n > 1u << 20 ? 61 : 7) h = (h ^ ((const u8 *)p)[i]) * 1099511628211ull;
    gui_lock(); fonts_scan();
    for (int i = 0; i < seen_n; i++) if (seen[i].hash == h && seen[i].n == n) id = seen[i].id;
    if (!id && (id = font_add_mem(p, n, &count)) && seen_n < 64) seen[seen_n].hash = h, seen[seen_n].n = n, seen[seen_n++].id = id;
    for (int i = 0; id && i < face_n && !r; i++) if (faces[i]->file->mem && faces[i]->file->id == id && k++ == index) r = faces[i];
    gui_unlock();
    return r;
}
#endif
