// dwrite.dll: phông, đo chữ, ngắt dòng, căn, trúng chỗ nào, và giao từng dải hình chữ cho nơi vẽ. Phông và nét viền lấy từ font.c.
// Chữ đi trái sang phải; chữ Ả Rập và Ấn Độ chưa được ghép dạng. Phông Windows không có trong máy thì thay bằng phông cùng số đo như phần GDI.
#include "ob.h"
#include "font_api.h"
#include <math.h>
#include <sys/stat.h>

#define DW_NOFONT 0x88985002u
#define DW_FILEFORMAT 0x88985000u
#define DW_FILENOTFOUND 0x88985003u
#define SMALLBUF 0x8007007Au
u64 gcall(u64 fn, int n, ...); // nt_user.c
#define gdi(name, n, ...) gcall(api_address("gdi32", name), n, __VA_ARGS__)
static const Guid IID_Fac[] = { { 0xb859ee5a, 0xd838, 0x4b5b, { 0xa2, 0xe8, 0x1a, 0xdc, 0x7d, 0x93, 0xdb, 0x48 } }, { 0x30572f99, 0xdac6, 0x41db, { 0xa1, 0x6e, 0x04, 0x86, 0x30, 0x7e, 0x60, 0x6a } }, { 0x0439fc60, 0xca44, 0x4994, { 0x8d, 0xee, 0x3a, 0x9a, 0xf7, 0xb7, 0x32, 0xec } }, { 0x9a1b41c3, 0xd3bb, 0x466a, { 0x87, 0xfc, 0xfe, 0x67, 0x55, 0x6a, 0x3b, 0x65 } }, { 0x4b0b5bd3, 0x0797, 0x4549, { 0x8a, 0xc5, 0xfe, 0x91, 0x5c, 0xc5, 0x38, 0x56 } }, { 0x958db99a, 0xbe2a, 0x4f09, { 0xaf, 0x7d, 0x65, 0x18, 0x98, 0x03, 0xd1, 0xd3 } }, { 0xf3744d80, 0x21f7, 0x42eb, { 0xb3, 0x5d, 0x99, 0x5b, 0xc7, 0x2f, 0xc2, 0x23 } }, { 0x35d0e0b3, 0x9076, 0x4d2e, { 0xa0, 0x16, 0xa9, 0x1b, 0x56, 0x8a, 0x06, 0xb4 } } }, IID_Col[] = { { 0xa84cee02, 0x3eea, 0x4eee, { 0xa8, 0x27, 0x87, 0xc1, 0xa0, 0x2a, 0x0f, 0xcc } }, { 0x53585141, 0xd9f8, 0x4095, { 0x83, 0x21, 0xd7, 0x3c, 0xf6, 0xbd, 0x11, 0x6c } }, { 0x514039c6, 0x4617, 0x4064, { 0xbf, 0x8b, 0x92, 0xea, 0x83, 0xe5, 0x06, 0xe0 } }, { 0xa4d055a6, 0xf9e3, 0x4e25, { 0x93, 0xb7, 0x9e, 0x30, 0x9f, 0x3a, 0xf8, 0xe9 } } }, IID_Fam[] = { { 0xda20d8ef, 0x812a, 0x4c43, { 0x98, 0x02, 0x62, 0xec, 0x4a, 0xbd, 0x7a, 0xdd } }, { 0x1a0d8438, 0x1d97, 0x4ec1, { 0xae, 0xf9, 0xa2, 0xfb, 0x86, 0xed, 0x6a, 0xcb } }, { 0xda20d8ef, 0x812a, 0x4c43, { 0x98, 0x02, 0x62, 0xec, 0x4a, 0xbd, 0x7a, 0xdf } }, { 0x3ed49e77, 0xa398, 0x4261, { 0xb9, 0xcf, 0xc1, 0x26, 0xc2, 0x13, 0x1e, 0xf3 } } }, IID_Fnt[] = { { 0xacd16696, 0x8c14, 0x4f5d, { 0x87, 0x7e, 0xfe, 0x3f, 0xc1, 0xd3, 0x27, 0x37 } }, { 0xacd16696, 0x8c14, 0x4f5d, { 0x87, 0x7e, 0xfe, 0x3f, 0xc1, 0xd3, 0x27, 0x38 } }, { 0x29748ed6, 0x8c9c, 0x4a6a, { 0xbe, 0x0b, 0xd9, 0x12, 0xe8, 0x53, 0x89, 0x44 } } },
    IID_Face[] = { { 0x5f49804d, 0x7024, 0x4d43, { 0xbf, 0xa9, 0xd2, 0x59, 0x84, 0xf5, 0x38, 0x49 } }, { 0xa71efdb4, 0x9fdb, 0x4838, { 0xad, 0x90, 0xcf, 0xc3, 0xbe, 0x8c, 0x3d, 0xaf } }, { 0xd8b768ff, 0x64bc, 0x4e66, { 0x98, 0x2b, 0xec, 0x8e, 0x87, 0xf6, 0x93, 0xf7 } }, { 0xd37d7598, 0x09be, 0x4222, { 0xa2, 0x36, 0x20, 0x81, 0x34, 0x1c, 0xc1, 0xf2 } }, { 0x27f2a904, 0x4eb8, 0x441d, { 0x96, 0x78, 0x05, 0x63, 0xf5, 0x3e, 0x3e, 0x2f } }, { 0x98eff3a5, 0xb667, 0x479a, { 0xb1, 0x45, 0xe2, 0xfa, 0x5b, 0x9f, 0xdc, 0x29 } }, { 0xc4b1fe1b, 0x6e84, 0x47d5, { 0xb5, 0x4c, 0xa5, 0x97, 0x98, 0x1b, 0x06, 0xad } } }, IID_Fmt[] = { { 0x9c906818, 0x31d7, 0x4fd3, { 0xa1, 0x51, 0x7c, 0x5e, 0x22, 0x5d, 0xb5, 0x5a } }, { 0x5f174b49, 0x0d8b, 0x4cfb, { 0x8b, 0xca, 0xf1, 0xcc, 0xe9, 0xd0, 0x6c, 0x67 } }, { 0xf67e0edd, 0x9e3d, 0x4ecc, { 0x8c, 0x32, 0x41, 0x83, 0x25, 0x3d, 0xfe, 0x70 } }, { 0x6d3b5641, 0xe550, 0x430d, { 0xa8, 0x5b, 0xb7, 0xbf, 0x48, 0xa9, 0x34, 0x27 } } }, IID_Lay[] = { { 0x53737037, 0x6d14, 0x410b, { 0x9b, 0xfe, 0x0b, 0x18, 0x2b, 0xb7, 0x09, 0x61 } }, { 0x9064d822, 0x80a7, 0x465c, { 0xa9, 0x86, 0xdf, 0x65, 0xf7, 0x8b, 0x8f, 0xeb } }, { 0x1093c18f, 0x8d5e, 0x43f0, { 0xb0, 0x64, 0x09, 0x17, 0x31, 0x1b, 0x52, 0x5e } }, { 0x9c906818, 0x31d7, 0x4fd3, { 0xa1, 0x51, 0x7c, 0x5e, 0x22, 0x5d, 0xb5, 0x5a } }, { 0x07ddcd52, 0x020e, 0x4de8, { 0xac, 0x33, 0x6c, 0x95, 0x3d, 0x83, 0xf9, 0x2d } }, { 0x05a9bf42, 0x223f, 0x4441, { 0xb5, 0xfb, 0x82, 0x63, 0x68, 0x5f, 0x55, 0xe9 } } }, IID_Ana[] = { { 0xb7e6163e, 0x7f46, 0x43b4, { 0x84, 0xb3, 0xe4, 0xe6, 0x24, 0x9c, 0x36, 0x5d } }, { 0x80dad800, 0xe21f, 0x4e83, { 0x96, 0xce, 0xbf, 0xcc, 0xe5, 0x00, 0xdb, 0x7c } } },
    IID_Gdi[] = { { 0x1edd9491, 0x9853, 0x4299, { 0x89, 0x8f, 0x64, 0x32, 0x98, 0x3b, 0x6f, 0x3a } }, { 0x4556be70, 0x3abd, 0x4f70, { 0x90, 0xbe, 0x42, 0x17, 0x80, 0xa6, 0xf5, 0x15 } } }, IID_Brt[] = { { 0x5e5a32a3, 0x8dff, 0x4773, { 0x9f, 0xf6, 0x06, 0x96, 0xea, 0xb7, 0x72, 0x67 } }, { 0x791e8298, 0x3ef3, 0x4230, { 0x98, 0x80, 0xc9, 0xbd, 0xec, 0xc4, 0x20, 0x64 } } }, IID_Gra[] = { { 0x7d97dbf7, 0xe085, 0x42d4, { 0x81, 0xe3, 0x6a, 0x88, 0x3b, 0xde, 0xd1, 0x18 } } }, IID_Par[] = { { 0x2f0da53a, 0x2add, 0x47cd, { 0x82, 0xee, 0xd9, 0xec, 0x34, 0x68, 0x8e, 0x75 } }, { 0x94413cf4, 0xa6fc, 0x4248, { 0x8b, 0x50, 0x66, 0x74, 0x34, 0x8f, 0xca, 0xd3 } }, { 0xf9d711c3, 0x9777, 0x40ae, { 0x87, 0xe8, 0x3e, 0x5a, 0xf9, 0xbf, 0x09, 0x48 } }, { 0xb7924baa, 0x391b, 0x412a, { 0x8c, 0x5c, 0xe4, 0x4c, 0xc2, 0xd8, 0x67, 0xdc } } }, IID_Str[] = { { 0x08256209, 0x099a, 0x4b34, { 0xb8, 0x6d, 0xc2, 0x2b, 0x11, 0x0e, 0x77, 0x71 } } },
    IID_Typ[] = { { 0x55f1112b, 0x1dc2, 0x4b3c, { 0x95, 0x41, 0xf4, 0x68, 0x94, 0xed, 0x85, 0xb6 } } }, IID_Num[] = { { 0x14885cc9, 0xbab0, 0x4f90, { 0xb6, 0xed, 0x5c, 0x36, 0x6a, 0x2c, 0xd0, 0x3d } } }, IID_Inl[] = { { 0x8339fde3, 0x106f, 0x47ab, { 0x83, 0x73, 0x1c, 0x62, 0x95, 0xeb, 0x10, 0xb3 } } }, IID_Fil[] = { { 0x739d886a, 0xcef5, 0x47dc, { 0x87, 0x69, 0x1a, 0x8b, 0x41, 0xbe, 0xbb, 0xb0 } } }, IID_Ldr[] = { { 0x727cad4e, 0xd6af, 0x4c9e, { 0x8a, 0x08, 0xd6, 0x95, 0xb1, 0x1c, 0xaa, 0x49 } }, { 0xb2d9f3ec, 0xc9fe, 0x4a11, { 0xa2, 0xec, 0xd8, 0x62, 0x08, 0xf7, 0xc0, 0xa2 } } }, IID_Fbk[] = { { 0xefa008f9, 0xf7a1, 0x48bf, { 0xb0, 0x5c, 0xf2, 0x24, 0x71, 0x3c, 0xc0, 0xff } }, { 0x2397599d, 0xdd0d, 0x4681, { 0xbd, 0x6a, 0xf4, 0xf3, 0x1e, 0xaa, 0xde, 0x77 } } }, IID_Stm[] = { { 0x6d4865fe, 0x0ab8, 0x4d91, { 0x8f, 0x62, 0x5d, 0xd6, 0xbe, 0x34, 0xa3, 0xe0 } } };

typedef struct { u32 pos, len; } TRange;
typedef struct { VFont v; int weight, sim; bool italic; void *file; } Fnt; // sim: 1 làm đậm, 2 làm nghiêng; file: tệp của phông riêng, NULL nếu là phông hệ thống
typedef struct { u16 name[64]; Fnt *f; int n; bool subst; } Family;
typedef struct { Ob o; Family *fam; int n; bool own; } Coll;
typedef struct { Ob o; Coll *c; Family *f; Fnt *list; int n; } FamO; // list khác NULL: kết quả của GetMatchingFonts
typedef struct { Ob o; Coll *c; Family *f; Fnt d; } FontO;
typedef struct { Ob o; VFont v; int sim; void *file; u16 fam[64]; int weight; bool italic; } FaceO; // fam rỗng: mặt phông tạo thẳng từ tệp
typedef struct { Ob o; void *loader; u8 *key; u32 key_n; u8 *data; size_t n; bool tried; } FileO;
typedef struct { Ob o; int n; u16 *s; } Strings;                     // chỉ một ngôn ngữ: en-us

// Phần DirectWrite 3 (nt_dwrite3.inc) mà các bảng hàm dưới đây cần.
static u64 fnt_CreateFontFace(Cpu *), fnt_GetPanose(Cpu *), fnt_GetUnicodeRanges(Cpu *), fnt_Equals(Cpu *), fnt_GetFontFaceReference(Cpu *), fnt_HasCharacter3(Cpu *), fnt_GetLocality(Cpu *);
static u64 fam_GetFontLocality(Cpu *), fam_GetFontFaceReference(Cpu *), fam_GetMatchingFontsAxes(Cpu *), fam_GetFontSet(Cpu *);
static u64 col_GetFontSet(Cpu *), col_GetMatchingFonts(Cpu *), col_GetFontFamilyModel(Cpu *), col_GetExpirationEvent(Cpu *);
static u64 face_GetFontFaceReference(Cpu *), face_GetPanose(Cpu *), face_GetWeight(Cpu *), face_GetStretch(Cpu *), face_GetStyle(Cpu *), face_GetFamilyNames(Cpu *), face_GetFaceNames(Cpu *), face_GetInformationalStrings(Cpu *), face_HasCharacter(Cpu *), face_IsLocal(Cpu *), face_AreLocal(Cpu *), face_GetGlyphImageFormatsAt(Cpu *), face_GetGlyphImageFormats(Cpu *), face_GetGlyphImageData(Cpu *), face_ReleaseGlyphImageData(Cpu *), face_GetFontAxisValueCount(Cpu *), face_GetFontAxisValues(Cpu *), face_HasVariations(Cpu *), face_GetFontResource(Cpu *), face_Equals(Cpu *), face_GetFamilyNamesModel(Cpu *), face_GetFaceNamesModel(Cpu *);
static u64 fmt_SetLineSpacing2(Cpu *), fmt_GetLineSpacing2(Cpu *), fmt_SetFontAxisValues(Cpu *), fmt_GetFontAxisValueCount(Cpu *), fmt_GetFontAxisValues(Cpu *), fmt_GetAutomaticFontAxes(Cpu *), fmt_SetAutomaticFontAxes(Cpu *);
static u64 lay_InvalidateLayout(Cpu *), lay_GetLineMetrics3(Cpu *), lay_SetFontAxisValues(Cpu *), lay_GetFontAxisValueCount(Cpu *), lay_GetFontAxisValues(Cpu *);
static u64 gdi_CreateFontFromLOGFONT1(Cpu *), gdi_GetFontSignatureFace(Cpu *), gdi_GetFontSignature(Cpu *), gdi_GetMatchingFontsByLOGFONT(Cpu *);
static FamO *list_near(Coll *c, Family *f, int weight, int style);

static size_t u16len(const u16 *s) { size_t n = 0; while (s && s[n]) n++; return n; }
static u16 *u16dup(const u16 *s, size_t n) { u16 *o = malloc((n + 1) * 2); if (o) { memcpy(o, s, n * 2); o[n] = 0; } return o; }
static u16 low(u16 c) { return c < 128 ? (u16)(c >= 'A' && c <= 'Z' ? c + 32 : c) : upper16(c); }
static bool same(const u16 *a, const u16 *b) { while (*a && low(*a) == low(*b)) a++, b++; return low(*a) == low(*b); }
static int name_cmp(const void *a, const void *b) { const u16 *x = ((const Family *)a)->name, *y = ((const Family *)b)->name; while (*x && low(*x) == low(*y)) x++, y++; return (int)low(*x) - (int)low(*y); }

// ==== danh mục phông ====
static Family *sys_fam; static int sys_n; static pthread_once_t sys_once = PTHREAD_ONCE_INIT;
static Family *fam_get(Family **list, int *n, const u16 *name) {
    for (int i = 0; i < *n; i++) if (same((*list)[i].name, name)) return &(*list)[i];
    Family *p = realloc(*list, (size_t)(*n + 1) * sizeof *p); if (!p) return NULL;
    *list = p; p += (*n)++; memset(p, 0, sizeof *p); for (int i = 0; i < 63 && name[i]; i++) p->name[i] = name[i];
    return p;
}
static void fam_add(Family *f, const Fnt *d) { Fnt *p = realloc(f->f, (size_t)(f->n + 1) * sizeof *p); if (p) f->f = p, p[f->n++] = *d; }
static void sys_make(void) {
    for (int i = 0, n = vfont_count(); i < n; i++) { Fnt d = { 0 }; void *f = vfont_at(i); if (!f || !vfont_info(f, &d.v) || !d.v.family) continue; d.weight = d.v.weight; d.italic = d.v.italic; Family *m = fam_get(&sys_fam, &sys_n, d.v.family); if (!m) continue; bool dup = false; for (int k = 0; k < m->n; k++) dup |= m->f[k].weight == d.weight && m->f[k].italic == d.italic; if (!dup) fam_add(m, &d); }
    const char *s;
    for (int i = 0; (s = vfont_subst(i)); i++) {
        u16 w[64]; a2w(s, -1, w, 64); bool has = false; for (int k = 0; k < sys_n; k++) has |= same(sys_fam[k].name, w);
        if (has || !strncmp(s, "MS Shell", 8)) continue;
        Family *m = fam_get(&sys_fam, &sys_n, w); if (!m) continue;
        m->subst = true;
        for (int k = 0; k < 4; k++) { Fnt d = { .weight = k & 1 ? 700 : 400, .italic = k & 2 }; if (!vfont_find(w, d.weight, d.italic, true, &d.v)) break; d.sim = (d.weight == 700 && d.v.weight < 600 ? 1 : 0) | (d.italic && !d.v.italic ? 2 : 0); fam_add(m, &d); }
        if (!m->n) sys_n--;
    }
    if (sys_fam) qsort(sys_fam, (size_t)sys_n, sizeof *sys_fam, name_cmp);
}
static Fnt fam_match(const Family *f, int weight, int style) { // gần nhất về độ đậm, thiếu thì làm giả như Windows
    int best = 0, cost = 1 << 30; const bool it = style != 0;
    for (int i = 0; i < f->n; i++) { const int w = f->f[i].weight, c = abs(w - weight) + ((weight >= 500) != (w >= 500) ? 300 : 0) + (f->f[i].italic != it ? 2000 : 0); if (c < cost) cost = c, best = i; }
    Fnt d = f->f[best];
    if (weight >= 600 && d.weight < 550) d.sim |= 1, d.weight = 700;
    if (it && !d.italic) d.sim |= 2, d.italic = true;
    return d;
}
static Family *coll_find(const Coll *c, const u16 *name) { for (int i = 0; i < c->n; i++) if (same(c->fam[i].name, name)) return &c->fam[i]; return NULL; }

// ==== chuỗi theo ngôn ngữ ====
static void str_fin(void *p) { free(((Strings *)p)->s); }
M(str, GetCount) { return 1; }
M(str, FindLocaleName) { if (!P(u32, 2) || !P(u32, 3)) return E_INVALIDARG; char a[32] = ""; if (arg(c, 1)) w2a(P(u16, 1), -1, a, sizeof a); const bool ok = !strncasecmp(a, "en", 2); *P(u32, 2) = ok ? 0 : ~0u; *P(u32, 3) = ok; return 0; }
static u32 text_give(const u16 *s, u16 *out, u32 cap) { const size_t n = u16len(s); if (!out) return E_INVALIDARG; if (cap <= n) { if (cap) *out = 0; return SMALLBUF; } memcpy(out, s, (n + 1) * 2); return 0; }
M(str, GetLocaleNameLength) { if (!P(u32, 2)) return E_INVALIDARG; *P(u32, 2) = U32(1) ? ~0u : 5; return U32(1) ? E_FAIL : 0; }
M(str, GetLocaleName) { return U32(1) ? E_FAIL : text_give(u"en-us", P(u16, 2), U32(3)); }
M(str, GetStringLength) { if (!P(u32, 2)) return E_INVALIDARG; *P(u32, 2) = U32(1) ? ~0u : (u32)u16len(P(Strings, 0)->s); return U32(1) ? E_FAIL : 0; }
M(str, GetString) { return U32(1) ? E_FAIL : text_give(P(Strings, 0)->s, P(u16, 2), U32(3)); }
static const ApiFn vt_str[] = { o_QueryInterface, o_AddRef, o_Release, str_GetCount, str_FindLocaleName, str_GetLocaleNameLength, str_GetLocaleName, str_GetStringLength, str_GetString };
static Strings *str_new(const u16 *s) { Strings *o = ob_new(sizeof *o, VT(str, "IDWriteLocalizedStrings"), IID_Str, 1, str_fin); if (o) o->s = u16dup(s, u16len(s)); return o; }

// ==== tệp phông ====
static void file_fin(void *p) { FileO *f = p; com_release(f->loader); free(f->key); free(f->data); }
static u32 file_load(FileO *f) {
    if (f->tried) return f->data ? 0 : DW_FILENOTFOUND;
    f->tried = true;
    if (!f->loader) {
        char win[2048], host[4096]; w2a((const u16 *)(const void *)f->key, -1, win, sizeof win); path_host(win, host, sizeof host);
        FILE *h = fopen(host, "rb"); long n; if (!h) return DW_FILENOTFOUND;
        fseek(h, 0, SEEK_END); n = ftell(h); rewind(h); if (n > 0 && (f->data = malloc((size_t)n))) f->n = fread(f->data, 1, (size_t)n, h);
        fclose(h);
    } else {
        void *st = NULL, *cx = NULL; const void *p = NULL; u64 n = 0; const u64 a[3] = { (u64)f->key, f->key_n, (u64)&st }; u32 r = com_call(f->loader, 3, 3, a); if (r >> 31 || !st) return r >> 31 ? r : E_FAIL;
        const u64 b[1] = { (u64)&n }; r = com_call(st, 5, 1, b);
        if (!(r >> 31) && n && n < 1u << 30) { const u64 q[4] = { (u64)&p, 0, n, (u64)&cx }; r = com_call(st, 3, 4, q); if (!(r >> 31) && p && (f->data = malloc((size_t)n))) memcpy(f->data, p, (size_t)n), f->n = (size_t)n; if (!(r >> 31)) { const u64 z = (u64)cx; com_call(st, 4, 1, &z); } }
        com_release(st);
    }
    return f->data ? 0 : DW_FILENOTFOUND;
}
typedef struct { Ob o; u8 *p; u64 n; } StmO;
static void stm_fin(void *p) { free(((StmO *)p)->p); }
M(stm, ReadFileFragment) { StmO *s = P(StmO, 0); if (!P(void *, 1)) return E_INVALIDARG; *P(void *, 1) = NULL; if (P(void *, 4)) *P(void *, 4) = NULL; if (arg(c, 2) > s->n || arg(c, 3) > s->n - arg(c, 2)) return E_FAIL; *P(void *, 1) = s->p + arg(c, 2); return 0; }
M(stm, ReleaseFileFragment) { return 0; }
M(stm, GetFileSize) { if (!P(u64, 1)) return E_INVALIDARG; *P(u64, 1) = P(StmO, 0)->n; return 0; }
M(stm, GetLastWriteTime) { if (!P(u64, 1)) return E_INVALIDARG; *P(u64, 1) = 0; return 0; }
static const ApiFn vt_stm[] = { o_QueryInterface, o_AddRef, o_Release, stm_ReadFileFragment, stm_ReleaseFileFragment, stm_GetFileSize, stm_GetLastWriteTime };
static FileO *file_new(const void *key, u32 n, void *loader);
M(ldr, CreateStreamFromKey) { OUT(3); FileO *f = file_new(P(void, 1), U32(2), NULL); if (!f) return E_OUTOFMEMORY; const u32 r = file_load(f); StmO *s = r ? NULL : ob_new(sizeof *s, VT(stm, "IDWriteFontFileStream"), IID_Stm, 1, stm_fin); if (s) s->p = f->data, s->n = f->n, f->data = NULL; *out = s; ob_put(f); return r ? r : s ? 0 : E_OUTOFMEMORY; }
M(ldr, GetFilePathLengthFromKey) { if (!P(u32, 3)) return E_INVALIDARG; *P(u32, 3) = (u32)u16len(P(u16, 1)); return 0; }
M(ldr, GetFilePathFromKey) { return text_give(P(u16, 1), P(u16, 3), U32(4)); }
M(ldr, GetLastWriteTimeFromKey) { if (!P(u64, 3)) return E_INVALIDARG; *P(u64, 3) = 0; return 0; }
static const ApiFn vt_ldr[] = { o_QueryInterface, o_AddRef, o_Release, ldr_CreateStreamFromKey, ldr_GetFilePathLengthFromKey, ldr_GetFilePathFromKey, ldr_GetLastWriteTimeFromKey };
M(fil, GetReferenceKey) { FileO *f = P(FileO, 0); if (!P(void *, 1) || !P(u32, 2)) return E_INVALIDARG; *P(void *, 1) = f->key; *P(u32, 2) = f->key_n; return 0; }
M(fil, GetLoader) { OUT(1); FileO *f = P(FileO, 0); if (f->loader) { *out = com_addref(f->loader); return 0; } GIVE(ob_new(sizeof(Ob), VT(ldr, "IDWriteLocalFontFileLoader"), IID_Ldr, 2, NULL)); }
static int file_kind(const FileO *f, u32 *type, u32 *face) { // số mặt phông, 0 nếu không đọc được
    const u8 *p = f->data; if (f->n < 16) return 0;
    if (!memcmp(p, "ttcf", 4)) { *type = 3; *face = 1; return (int)((u32)p[8] << 24 | (u32)p[9] << 16 | (u32)p[10] << 8 | p[11]); } // TRUETYPE_COLLECTION
    if (!memcmp(p, "OTTO", 4)) { *type = 1; *face = 0; return 1; }
    if (!memcmp(p, "\0\1\0\0", 4) || !memcmp(p, "true", 4)) { *type = 2; *face = 1; return 1; }
    return 0;
}
M(fil, Analyze) { FileO *f = P(FileO, 0); u32 t = 0, k = 0; if (!P(u32, 1) || !P(u32, 2) || !P(u32, 4)) return E_INVALIDARG; const u32 r = file_load(f); const int n = r ? 0 : file_kind(f, &t, &k); *P(u32, 1) = n > 0; *P(u32, 2) = t; if (P(u32, 3)) *P(u32, 3) = n ? k : 6; *P(u32, 4) = (u32)n; return r; }
static const ApiFn vt_fil[] = { o_QueryInterface, o_AddRef, o_Release, fil_GetReferenceKey, fil_GetLoader, fil_Analyze };
static FileO *file_new(const void *key, u32 n, void *loader) { FileO *f = ob_new(sizeof *f, VT(fil, "IDWriteFontFile"), IID_Fil, 1, file_fin); if (!f) return NULL; if (!(f->key = calloc(1, n + 4ull))) { ob_put(f); return NULL; } memcpy(f->key, key, n); f->key_n = n; f->loader = com_addref(loader); return f; }

// ==== mặt phông ====
static void face_fin(void *p) { com_release(((FaceO *)p)->file); }
static FaceO *face_new(const VFont *v, int sim, void *file);
static bool face_mine(void *p);
static float em_of(const FaceO *f, float size) { return size / (float)f->v.upem; }
static float face_adv(const FaceO *f, u32 gid) { return (float)vfont_advance(f->v.face, gid) * f->v.wide; } // đơn vị phông
M(face, GetType) { u32 l; return vfont_table(P(FaceO, 0)->v.face, 0x66796c67, &l) ? 1 : 0; } // "glyf"
M(face, GetFiles) { FaceO *f = P(FaceO, 0); if (!P(u32, 1)) return E_INVALIDARG; if (P(void *, 2)) { if (!*P(u32, 1)) return E_INVALIDARG; if (!f->file && f->v.path) { char win[2048]; u16 w[2048]; path_win(f->v.path, win, sizeof win); const size_t n = a2w(win, -1, w, 2048); f->file = file_new(w, (u32)(n + 1) * 2, NULL); } if (!(*P(void *, 2) = com_addref(f->file))) return E_FAIL; } *P(u32, 1) = 1; return 0; }
M(face, GetIndex) { return (u32)P(FaceO, 0)->v.index; }
M(face, GetSimulations) { return (u32)P(FaceO, 0)->sim; }
M(face, IsSymbolFont) { return P(FaceO, 0)->v.symbol; }
static void metrics_of(const VFont *v, i16 o[24], bool more) { // DWRITE_FONT_METRICS, rồi phần thêm của METRICS1
    const int up = v->upem; o[0] = (i16)up; o[1] = (i16)v->asc; o[2] = (i16)v->desc; o[3] = (i16)v->gap; o[4] = (i16)(v->cap ? v->cap : up * 7 / 10); o[5] = (i16)(v->xh ? v->xh : up / 2); o[6] = (i16)v->under_y; o[7] = (i16)v->under_h; o[8] = (i16)v->strike_y; o[9] = (i16)v->strike_h;
    if (more) { const i16 m[14] = { 0, (i16)v->asc, (i16)up, (i16)-v->desc, 0, (i16)(-up / 8), (i16)(up * 2 / 3), (i16)(up * 2 / 3), 0, (i16)(up / 2), (i16)(up * 2 / 3), (i16)(up * 2 / 3), 1, 0 }; memcpy(o + 10, m, 28); }
}
M(face, GetMetrics) { if (P(i16, 1)) metrics_of(&P(FaceO, 0)->v, P(i16, 1), false); return 0; }
M(face, IDWriteFontFace1_GetMetrics) { if (P(i16, 1)) metrics_of(&P(FaceO, 0)->v, P(i16, 1), true); return 0; }
M(face, GetGlyphCount) { return (u16)P(FaceO, 0)->v.glyphs; }
static void glyph_box(const FaceO *f, u32 gid, float b[4]) { int n; VSeg *s = vfont_outline(f->v.face, gid, &n); b[0] = b[1] = 1e9f; b[2] = b[3] = -1e9f; for (int i = 0; i < n; i++) for (int k = 0; k <= (s[i].op > 1 ? s[i].op - 1 : 0); k++) { b[0] = fminf(b[0], s[i].x[k]); b[1] = fminf(b[1], s[i].y[k]); b[2] = fmaxf(b[2], s[i].x[k]); b[3] = fmaxf(b[3], s[i].y[k]); } free(s); if (n <= 0) b[0] = b[1] = b[2] = b[3] = 0; b[0] *= f->v.wide; b[2] *= f->v.wide; }
static void glyph_metrics(const FaceO *f, const u16 *g, u32 n, i32 *o) {
    for (u32 i = 0; i < n; i++, o += 7) { float b[4]; glyph_box(f, g[i], b); const int a = (int)lroundf(face_adv(f, g[i])), h = f->v.asc + f->v.desc; o[0] = (i32)floorf(b[0]); o[1] = a; o[2] = a - (i32)ceilf(b[2]); o[3] = f->v.asc - (i32)ceilf(b[3]); o[4] = h; o[5] = f->v.desc + (i32)floorf(b[1]); o[6] = f->v.asc; }
}
M(face, GetDesignGlyphMetrics) { FaceO *f = P(FaceO, 0); if (!arg(c, 1) || !arg(c, 3)) return E_INVALIDARG; for (u32 i = 0; i < U32(2); i++) if (P(u16, 1)[i] >= f->v.glyphs) return E_INVALIDARG; glyph_metrics(f, P(u16, 1), U32(2), P(i32, 3)); return 0; }
M(face, GetGlyphIndices) { FaceO *f = P(FaceO, 0); if (!arg(c, 1) || !arg(c, 3)) return E_INVALIDARG; for (u32 i = 0; i < U32(2); i++) P(u16, 3)[i] = (u16)vfont_gid(f->v.face, P(u32, 1)[i]); return 0; }
M(face, TryGetFontTable) { u32 n = 0; const u8 *p = vfont_table(P(FaceO, 0)->v.face, U32(1), &n); if (!P(void *, 2) || !P(u32, 3) || !P(u32, 5)) return E_INVALIDARG; *P(const void *, 2) = p; *P(u32, 3) = n; if (P(void *, 4)) *P(void *, 4) = NULL; *P(u32, 5) = p != NULL; return 0; }
M(face, ReleaseFontTable) { return 0; }
typedef struct { void *face; float em; u32 n; const u16 *gi; const float *adv; const float *off; u32 side, bidi; } Run;
typedef struct { Ob *sink; float at[2], last[2]; bool open; } Sink;
static void sink_pt(void *s, int slot, float x, float y, u64 more) { float p[2] = { x, y }; u64 a[2]; memcpy(a, p, 8); a[1] = more; com_call(s, slot, 2, a); }
static void run_outline(const FaceO *f, float em, const u16 *gi, const float *adv, const float *off, u32 n, bool rtl, void (*put)(void *, const float *, int), void *who) { // put: 0 mở (x, y), 1 thẳng, 3 cong bậc ba, -1 đóng
    float x = 0; const float k = em_of(f, em), kx = k * f->v.wide, slant = f->sim & 2 ? .3333f : 0;
    for (u32 g = 0; g < n; g++) {
        const float a = adv ? adv[g] : face_adv(f, gi[g]) * k; if (rtl) x -= a;
        const float ox = x + (off ? (rtl ? -off[g * 2] : off[g * 2]) : 0), oy = off ? -off[g * 2 + 1] : 0; int c; VSeg *s = vfont_outline(f->v.face, gi[g], &c); float lx = 0, ly = 0; bool open = false;
        for (int i = 0; i < c; i++) {
            float p[6]; const int m = s[i].op > 1 ? s[i].op : 1;
            for (int q = 0; q < m; q++) { const int z = q == m - 1 ? 0 : q + 1; p[q * 2] = ox + (s[i].x[z] * kx + s[i].y[z] * k * slant); p[q * 2 + 1] = oy - s[i].y[z] * k; }
            if (s[i].op == 0) { if (open) put(who, NULL, -1); put(who, p, 0); open = true; lx = p[0]; ly = p[1]; continue; }
            if (!open) { const float z[2] = { ox, oy }; put(who, z, 0); open = true; lx = ox; ly = oy; }
            if (s[i].op == 1) put(who, p, 1);
            else if (s[i].op == 2) { const float q[6] = { lx + (p[0] - lx) * 2 / 3, ly + (p[1] - ly) * 2 / 3, p[2] + (p[0] - p[2]) * 2 / 3, p[3] + (p[1] - p[3]) * 2 / 3, p[2], p[3] }; put(who, q, 3); }
            else put(who, p, 3);
            lx = p[m * 2 - 2]; ly = p[m * 2 - 1];
        }
        if (open) put(who, NULL, -1);
        free(s);
        if (!rtl) x += a;
    }
}
static void to_sink(void *who, const float *p, int op) { void *s = who; if (op == 0) sink_pt(s, 5, p[0], p[1], 0); else if (op < 0) { const u64 a = 1; com_call(s, 8, 1, &a); } else { const u64 a[2] = { (u64)p, 1 }; com_call(s, op == 1 ? 6 : 7, 2, a); } }
M(face, GetGlyphRunOutline) { // (em, gi, adv, off, n, nằm ngang, phải sang trái, sink)
    FaceO *f = P(FaceO, 0); const float em = argf(c, 1); void *s = P(void, 8); if (!arg(c, 2) || !s) return E_INVALIDARG;
    const u64 w = 1; com_call(s, 3, 1, &w); // FILL_MODE_WINDING
    run_outline(f, em, P(u16, 2), P(float, 3), P(float, 4), U32(5), U32(7), to_sink, s);
    return 0;
}
M(face, GetRecommendedRenderingMode) { if (!P(u32, 5)) return E_INVALIDARG; *P(u32, 5) = argf(c, 1) * argf(c, 2) > 48 ? 6 : 5; return 0; } // (em, ppd, measuring, params, mode*)
M(face, GetGdiCompatibleMetrics) { if (!P(i16, 4)) return E_INVALIDARG; metrics_of(&P(FaceO, 0)->v, P(i16, 4), false); return 0; }
M(face, IDWriteFontFace1_GetGdiCompatibleMetrics) { if (!P(i16, 4)) return E_INVALIDARG; metrics_of(&P(FaceO, 0)->v, P(i16, 4), true); return 0; }
M(face, GetGdiCompatibleGlyphMetrics) { FaceO *f = P(FaceO, 0); const float px = argf(c, 1) * argf(c, 2), k = px / (float)f->v.upem; if (!arg(c, 5) || !arg(c, 7) || px <= 0) return E_INVALIDARG; glyph_metrics(f, P(u16, 5), U32(6), P(i32, 7)); for (u32 i = 0; i < U32(6); i++) { i32 *o = P(i32, 7) + i * 7; const i32 a = (i32)lroundf(roundf((float)o[1] * k) / k); o[2] += a - o[1]; o[1] = a; } return 0; }
M(face, GetCaretMetrics) { i16 *o = P(i16, 1); if (o) { const bool it = P(FaceO, 0)->sim & 2 || P(FaceO, 0)->v.italic; o[0] = it ? 5 : 1; o[1] = it ? 1 : 0; o[2] = 0; } return 0; }
static u32 uni_ranges(void *face, u32 cap, u32 *o, u32 *real) { // (chỗ, ra {đầu, cuối}, số thật)
    u32 n = 0, from = 0; bool in = false; if (!real) return E_INVALIDARG;
    for (u32 ch = 1; ch <= 0x10000; ch++) { const bool h = ch < 0x10000 && vfont_gid(face, ch); if (h && !in) from = ch; if (!h && in) { if (n < cap && o) o[n * 2] = from, o[n * 2 + 1] = ch - 1; n++; } in = h; }
    *real = n; return n > cap ? SMALLBUF : 0;
}
M(face, GetUnicodeRanges) { return uni_ranges(P(FaceO, 0)->v.face, U32(1), P(u32, 2), P(u32, 3)); }
M(face, IsMonospacedFont) { return P(FaceO, 0)->v.fixed; }
M(face, GetDesignGlyphAdvances) { FaceO *f = P(FaceO, 0); for (u32 i = 0; i < U32(1); i++) P(i32, 3)[i] = (i32)lroundf(face_adv(f, P(u16, 2)[i])); return 0; }
M(face, GetGdiCompatibleGlyphAdvances) { FaceO *f = P(FaceO, 0); const float k = argf(c, 1) * argf(c, 2) / (float)f->v.upem; if (k <= 0) return E_INVALIDARG; for (u32 i = 0; i < U32(6); i++) P(i32, 8)[i] = (i32)lroundf(roundf(face_adv(f, P(u16, 7)[i]) * k) / k); return 0; }
M(face, GetKerningPairAdjustments) { FaceO *f = P(FaceO, 0); const u32 n = U32(1); if (!arg(c, 2) || !arg(c, 3)) return E_INVALIDARG; for (u32 i = 0; i < n; i++) P(i32, 3)[i] = i + 1 < n ? vfont_kern(f->v.face, P(u16, 2)[i], P(u16, 2)[i + 1]) : 0; return 0; }
M(face, HasKerningPairs) { u32 n; return vfont_table(P(FaceO, 0)->v.face, 0x6e72656b, &n) || vfont_table(P(FaceO, 0)->v.face, 0x534f5047, &n); }
M(face, IDWriteFontFace1_GetRecommendedRenderingMode) { if (!P(u32, 8)) return E_INVALIDARG; *P(u32, 8) = 5; return 0; }
M(face, GetVerticalGlyphVariants) { if (arg(c, 2) && arg(c, 3)) memcpy(P(void, 3), P(void, 2), U32(1) * 2ull); return 0; }
M(face, HasVerticalGlyphVariants) { return 0; }
M(face, IsColorFont) { return 0; }
M(face, GetColorPaletteCount) { return 0; }
M(face, GetPaletteEntryCount) { return 0; }
M(face, GetPaletteEntries) { return 0x8898500Cu; }
M(face, IDWriteFontFace2_GetRecommendedRenderingMode) { if (!P(u32, 9) || !P(u32, 10)) return E_INVALIDARG; *P(u32, 9) = 5; *P(u32, 10) = 0; return 0; }
static const ApiFn vt_face[] = { o_QueryInterface, o_AddRef, o_Release, face_GetType, face_GetFiles, face_GetIndex, face_GetSimulations, face_IsSymbolFont, face_GetMetrics, face_GetGlyphCount, face_GetDesignGlyphMetrics, face_GetGlyphIndices, 
    face_TryGetFontTable, face_ReleaseFontTable, face_GetGlyphRunOutline, face_GetRecommendedRenderingMode, face_GetGdiCompatibleMetrics, face_GetGdiCompatibleGlyphMetrics, face_IDWriteFontFace1_GetMetrics, 
    face_IDWriteFontFace1_GetGdiCompatibleMetrics, face_GetCaretMetrics, face_GetUnicodeRanges, face_IsMonospacedFont, face_GetDesignGlyphAdvances, face_GetGdiCompatibleGlyphAdvances, face_GetKerningPairAdjustments, 
    face_HasKerningPairs, face_IDWriteFontFace1_GetRecommendedRenderingMode, face_GetVerticalGlyphVariants, face_HasVerticalGlyphVariants, face_IsColorFont, face_GetColorPaletteCount, face_GetPaletteEntryCount, 
    face_GetPaletteEntries, face_IDWriteFontFace2_GetRecommendedRenderingMode, face_GetFontFaceReference, face_GetPanose, face_GetWeight, face_GetStretch, face_GetStyle, face_GetFamilyNames, face_GetFaceNames, face_GetInformationalStrings, 
    face_HasCharacter, face_IDWriteFontFace2_GetRecommendedRenderingMode, face_IsLocal, face_IsLocal, face_AreLocal, face_AreLocal, face_GetGlyphImageFormatsAt, face_GetGlyphImageFormats, face_GetGlyphImageData, face_ReleaseGlyphImageData, 
    face_GetFontAxisValueCount, face_GetFontAxisValues, face_HasVariations, face_GetFontResource, face_Equals, face_GetFamilyNamesModel, face_GetFaceNamesModel };
static FaceO *face_new(const VFont *v, int sim, void *file) { FaceO *f = ob_new(sizeof *f, VT(face, "IDWriteFontFace"), IID_Face, LEN(IID_Face), face_fin); if (f) f->v = *v, f->sim = sim, f->file = com_addref(file); return f; }
static bool face_mine(void *p) { return p && *(u64 *)p == VT(face, "IDWriteFontFace"); }
// Cho nt_d2d.c: nét viền của một dải chữ, gốc (0, 0), y xuống. false nếu mặt phông không phải của engine.
bool dwrite_run_outline(const void *run, void (*put)(void *, const float *, int), void *who);
bool dwrite_run_outline(const void *run, void (*put)(void *, const float *, int), void *who) { Run r; memcpy(&r, run, sizeof r); if (!face_mine(r.face) || (r.n && !r.gi)) return false; run_outline(r.face, r.em, r.gi, r.adv, r.off, r.n, r.bidi & 1, put, who); return true; }
bool dwrite_run_bold(const void *run); // mặt phông phải làm đậm giả
bool dwrite_run_bold(const void *run) { Run r; memcpy(&r, run, sizeof r); return face_mine(r.face) && ((FaceO *)r.face)->sim & 1; }

// ==== phông, họ phông, bộ phông ====
static FontO *font_new(Coll *c, Family *f, const Fnt *d);
static FamO *famo_new(Coll *c, Family *f);
static void font_fin(void *p) { ob_put(((FontO *)p)->c); }
M(fnt, GetFontFamily) { OUT(1); FontO *f = P(FontO, 0); GIVE(famo_new(f->c, f->f)); }
M(fnt, GetWeight) { return (u32)P(FontO, 0)->d.weight; }
M(fnt, GetStretch) { return 5; }
M(fnt, GetStyle) { const Fnt *d = &P(FontO, 0)->d; return d->italic ? d->sim & 2 ? 1 : 2 : 0; } // 1 nghiêng giả, 2 nghiêng thật
M(fnt, IsSymbolFont) { return P(FontO, 0)->d.v.symbol; }
static const u16 *style_name(const Fnt *d) { return d->weight >= 600 ? d->italic ? u"Bold Italic" : u"Bold" : d->italic ? u"Italic" : d->weight <= 300 ? u"Light" : u"Regular"; }
M(fnt, GetFaceNames) { OUT(1); GIVE(str_new(style_name(&P(FontO, 0)->d))); }
M(fnt, GetInformationalStrings) { // (mục, ra, có không)
    FontO *f = P(FontO, 0); void **out = P(void *, 2); const u32 id = U32(1); u16 t[128]; if (!out || !P(u32, 3)) return E_INVALIDARG;
    *out = NULL; *P(u32, 3) = 0; size_t n = u16len(f->f->name); memcpy(t, f->f->name, n * 2); t[n] = 0;
    if (id == 12 || id == 10) { *out = str_new(f->f->name); } else if (id == 11 || id == 13) *out = str_new(style_name(&f->d)); // WIN32_FAMILY, PREFERRED_FAMILY...
    else if (id == 14 || id == 15 || id == 17) { t[n++] = id == 17 ? '-' : ' '; const u16 *s = style_name(&f->d); while (*s && n < 126) t[n++] = *s++; t[n] = 0; *out = str_new(t); }
    *P(u32, 3) = *out != NULL;
    return 0;
}
M(fnt, GetSimulations) { return (u32)P(FontO, 0)->d.sim; }
M(fnt, GetMetrics) { if (P(i16, 1)) metrics_of(&P(FontO, 0)->d.v, P(i16, 1), false); return 0; }
M(fnt, IDWriteFont1_GetMetrics) { if (P(i16, 1)) metrics_of(&P(FontO, 0)->d.v, P(i16, 1), true); return 0; }
M(fnt, HasCharacter) { if (!P(u32, 2)) return E_INVALIDARG; *P(u32, 2) = vfont_gid(P(FontO, 0)->d.v.face, U32(1)) != 0; return 0; }
M(fnt, IsMonospacedFont) { return P(FontO, 0)->d.v.fixed; }
M(fnt, IsColorFont) { return 0; }
static const ApiFn vt_fnt[] = { o_QueryInterface, o_AddRef, o_Release, fnt_GetFontFamily, fnt_GetWeight, fnt_GetStretch, fnt_GetStyle, fnt_IsSymbolFont, fnt_GetFaceNames, fnt_GetInformationalStrings, fnt_GetSimulations, fnt_GetMetrics, fnt_HasCharacter, 
    fnt_CreateFontFace, fnt_IDWriteFont1_GetMetrics, fnt_GetPanose, fnt_GetUnicodeRanges, fnt_IsMonospacedFont, fnt_IsColorFont, fnt_CreateFontFace, fnt_Equals, fnt_GetFontFaceReference, fnt_HasCharacter3, fnt_GetLocality };
static FontO *font_new(Coll *c, Family *f, const Fnt *d) { FontO *o = ob_new(sizeof *o, VT(fnt, "IDWriteFont"), IID_Fnt, LEN(IID_Fnt), font_fin); if (o) o->c = ob_keep(c), o->f = f, o->d = *d; return o; }
static void famo_fin(void *p) { ob_put(((FamO *)p)->c); free(((FamO *)p)->list); }
M(fam, GetFontCollection) { OUT(1); *out = ob_keep(P(FamO, 0)->c); return 0; }
M(fam, GetFontCount) { const FamO *f = P(FamO, 0); return (u32)(f->list ? f->n : f->f->n); }
M(fam, GetFont) { OUT(2); FamO *f = P(FamO, 0); if (U32(1) >= (u32)(f->list ? f->n : f->f->n)) return E_INVALIDARG; GIVE(font_new(f->c, f->f, &(f->list ? f->list : f->f->f)[U32(1)])); }
M(fam, GetFamilyNames) { OUT(1); GIVE(str_new(P(FamO, 0)->f->name)); }
M(fam, GetFirstMatchingFont) { OUT(4); FamO *f = P(FamO, 0); const Fnt d = fam_match(f->f, I32(1), I32(3)); GIVE(font_new(f->c, f->f, &d)); }
M(fam, GetMatchingFonts) { OUT(4); FamO *f = P(FamO, 0); GIVE(list_near(f->c, f->f, I32(1), I32(3))); }
static const ApiFn vt_fam[] = { o_QueryInterface, o_AddRef, o_Release, fam_GetFontCollection, fam_GetFontCount, fam_GetFont, fam_GetFamilyNames, fam_GetFirstMatchingFont, fam_GetMatchingFonts, fam_GetFontLocality, fam_GetFont, fam_GetFontFaceReference, fam_GetMatchingFontsAxes, fam_GetFontSet };
static FamO *famo_new(Coll *c, Family *f) { FamO *o = ob_new(sizeof *o, VT(fam, "IDWriteFontFamily"), IID_Fam, LEN(IID_Fam), famo_fin); if (o) o->c = ob_keep(c), o->f = f; return o; }
static void col_fin(void *p) { Coll *c = p; if (c->own) { for (int i = 0; i < c->n; i++) { for (int j = 0; j < c->fam[i].n; j++) com_release(c->fam[i].f[j].file); free(c->fam[i].f); } free(c->fam); } }
M(col, GetFontFamilyCount) { return (u32)P(Coll, 0)->n; }
M(col, GetFontFamily) { OUT(2); Coll *k = P(Coll, 0); if (U32(1) >= (u32)k->n) return E_FAIL; GIVE(famo_new(k, &k->fam[U32(1)])); }
M(col, FindFamilyName) { Coll *k = P(Coll, 0); if (!arg(c, 1) || !P(u32, 2) || !P(u32, 3)) return E_INVALIDARG; Family *f = coll_find(k, P(u16, 1)); *P(u32, 2) = f ? (u32)(f - k->fam) : ~0u; *P(u32, 3) = f != NULL; return 0; }
M(col, GetFontFromFontFace) { OUT(2); Coll *k = P(Coll, 0); const FaceO *f = P(FaceO, 1); if (!face_mine(P(void, 1))) return E_INVALIDARG; for (int pass = 0; pass < 2; pass++) for (int i = 0; i < k->n; i++) for (int j = 0; j < k->fam[i].n; j++) if (k->fam[i].f[j].v.face == f->v.face && k->fam[i].f[j].sim == f->sim && k->fam[i].f[j].v.asc == f->v.asc) GIVE(font_new(k, &k->fam[i], &k->fam[i].f[j])); return DW_NOFONT; }
static const ApiFn vt_col[] = { o_QueryInterface, o_AddRef, o_Release, col_GetFontFamilyCount, col_GetFontFamily, col_FindFamilyName, col_GetFontFromFontFace, col_GetFontSet, col_GetFontFamily, col_GetFontFamily, col_GetMatchingFonts, col_GetFontFamilyModel, col_GetFontSet, col_GetExpirationEvent };
static Coll *coll_sys(void) { static Coll *one; static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER; pthread_once(&sys_once, sys_make); pthread_mutex_lock(&mu); if (!one && (one = ob_new(sizeof *one, VT(col, "IDWriteFontCollection"), IID_Col, LEN(IID_Col), NULL))) one->fam = sys_fam, one->n = sys_n; Coll *r = ob_keep(one); pthread_mutex_unlock(&mu); return r; }

// ==== khuôn chữ ====
typedef struct { u16 name[64], locale[32]; Coll *coll; int weight, style, stretch; float size, tab; u32 align, para, wrap, read, flow, trim[4], ls; float lsp, lbase; void *sign; u32 vert, lastwrap, optical, lgap, autoax; float llead; } Fm; // trim: kiểu, ký tự ngăn, số ngăn
typedef struct { Ob o; Fm f; } FmtO;
typedef struct Attr { u16 name[64], locale[32]; void *coll; int weight, style, stretch; float size, lead, trail, minadv; bool under, strike, kern; void *effect, *inl, *typo; FaceO *face; } Attr;
typedef struct { u32 pos, g, attr; u16 len, gn; float w; FaceO *face; float em; bool wrap, space, nl, soft, tab; void *inl; } Cl; // một cụm: các ký tự đi liền nhau, vẽ bằng gn hình chữ kể từ g
typedef struct { u32 c0, c1, pos, len, trail, nl; float w, wt, h, base, x, y; bool cut; float sign_x; } Ln;
typedef struct {
    Ob o; Fm f; u16 *text; u32 n; float mw, mh; u32 *at; Attr *attr; int attr_n; // at[i]: thuộc tính của ký tự i
    bool ready; Cl *cl; u32 cl_n; u16 *gi; float *ga; u32 g_n, g_cap; Ln *ln; u32 ln_n; float width, widtht, height; bool gdi; float ppd;
} Lay;
#define FM(c) (P(Ob, 0)->ids == IID_Fmt ? &P(FmtO, 0)->f : &P(Lay, 0)->f)
#define DIRTY(c) do { if (P(Ob, 0)->ids != IID_Fmt) P(Lay, 0)->ready = false; } while (0)
#define SETGET(name, field, max) M(fmt, Set##name) { if (U32(1) > (max)) return E_INVALIDARG; FM(c)->field = U32(1); DIRTY(c); return 0; } M(fmt, Get##name) { return FM(c)->field; }
SETGET(TextAlignment, align, 3) SETGET(ParagraphAlignment, para, 2) SETGET(WordWrapping, wrap, 4) SETGET(ReadingDirection, read, 3) SETGET(FlowDirection, flow, 3) SETGET(VerticalGlyphOrientation, vert, 1) SETGET(LastLineWrapping, lastwrap, ~0u) SETGET(OpticalAlignment, optical, 1)
M(fmt, SetIncrementalTabStop) { if (!(argf(c, 1) > 0)) return E_INVALIDARG; FM(c)->tab = argf(c, 1); DIRTY(c); return 0; }
M(fmt, GetIncrementalTabStop) { return retf(c, FM(c)->tab); }
M(fmt, SetTrimming) { Fm *f = FM(c); if (!arg(c, 1) || *P(u32, 1) > 2) return E_INVALIDARG; memcpy(f->trim, P(void, 1), 12); void *old = f->sign; f->sign = com_addref(P(void, 2)); com_release(old); DIRTY(c); return 0; }
M(fmt, GetTrimming) { Fm *f = FM(c); if (P(void, 1)) memcpy(P(void, 1), f->trim, 12); if (P(void *, 2)) *P(void *, 2) = com_addref(f->sign); return 0; }
M(fmt, SetLineSpacing) { Fm *f = FM(c); if (U32(1) > 2 || argf(c, 2) < 0) return E_INVALIDARG; f->ls = U32(1); f->lsp = argf(c, 2); f->lbase = argf(c, 3); DIRTY(c); return 0; }
M(fmt, GetLineSpacing) { Fm *f = FM(c); if (P(u32, 1)) *P(u32, 1) = f->ls; if (P(float, 2)) *P(float, 2) = f->lsp; if (P(float, 3)) *P(float, 3) = f->lbase; return 0; }
M(fmt, GetFontCollection) { OUT(1); Fm *f = FM(c); *out = f->coll ? ob_keep(f->coll) : (void *)coll_sys(); return 0; }
M(fmt, GetFontFamilyNameLength) { return (u32)u16len(FM(c)->name); }
M(fmt, GetFontFamilyName) { return text_give(FM(c)->name, P(u16, 1), U32(2)); }
M(fmt, GetFontWeight) { return (u32)FM(c)->weight; }
M(fmt, GetFontStyle) { return (u32)FM(c)->style; }
M(fmt, GetFontStretch) { return (u32)FM(c)->stretch; }
M(fmt, GetFontSize) { return retf(c, FM(c)->size); }
M(fmt, GetLocaleNameLength) { return (u32)u16len(FM(c)->locale); }
M(fmt, GetLocaleName) { return text_give(FM(c)->locale, P(u16, 1), U32(2)); }
M(fmt, SetFontFallback) { return 0; }
M(fmt, GetFontFallback) { if (P(void *, 1)) *P(void *, 1) = NULL; return 0; }
static const ApiFn vt_fmt[] = { o_QueryInterface, o_AddRef, o_Release, fmt_SetTextAlignment, fmt_SetParagraphAlignment, fmt_SetWordWrapping, fmt_SetReadingDirection, fmt_SetFlowDirection, fmt_SetIncrementalTabStop, fmt_SetTrimming, fmt_SetLineSpacing, 
    fmt_GetTextAlignment, fmt_GetParagraphAlignment, fmt_GetWordWrapping, fmt_GetReadingDirection, fmt_GetFlowDirection, fmt_GetIncrementalTabStop, fmt_GetTrimming, fmt_GetLineSpacing, fmt_GetFontCollection, 
    fmt_GetFontFamilyNameLength, fmt_GetFontFamilyName, fmt_GetFontWeight, fmt_GetFontStyle, fmt_GetFontStretch, fmt_GetFontSize, fmt_GetLocaleNameLength, fmt_GetLocaleName, fmt_SetVerticalGlyphOrientation, 
    fmt_GetVerticalGlyphOrientation, fmt_SetLastLineWrapping, fmt_GetLastLineWrapping, fmt_SetOpticalAlignment, fmt_GetOpticalAlignment, fmt_SetFontFallback, fmt_GetFontFallback, 
    fmt_SetLineSpacing2, fmt_GetLineSpacing2, fmt_SetFontAxisValues, fmt_GetFontAxisValueCount, fmt_GetFontAxisValues, fmt_GetAutomaticFontAxes, fmt_SetAutomaticFontAxes };
static void fm_done(Fm *f) { ob_put(f->coll); com_release(f->sign); }
static void fmt_fin(void *p) { fm_done(&((FmtO *)p)->f); }

// ==== bố cục chữ ====
static void attr_hold(Attr *a) { ob_keep(a->coll); com_addref(a->effect); com_addref(a->inl); com_addref(a->typo); ob_keep(a->face); }
static void attr_drop(Attr *a) { ob_put(a->coll); com_release(a->effect); com_release(a->inl); com_release(a->typo); ob_put(a->face); }
static void lay_clear(Lay *l) { for (u32 i = 0; i < l->cl_n; i++) ob_put(l->cl[i].face); free(l->cl); free(l->gi); free(l->ga); free(l->ln); l->cl = NULL; l->gi = NULL; l->ga = NULL; l->ln = NULL; l->cl_n = l->g_n = l->g_cap = l->ln_n = 0; }
static void lay_fin(void *p) { Lay *l = p; lay_clear(l); for (int i = 0; i < l->attr_n; i++) attr_drop(&l->attr[i]); free(l->attr); free(l->at); free(l->text); fm_done(&l->f); }
static FaceO *attr_face(Attr *a) { // mặt phông ứng với tên, độ đậm, kiểu
    if (a->face) return a->face;
    Coll *c = a->coll ? ob_keep(a->coll) : coll_sys(); Family *f = coll_find(c, a->name); Fnt d = { 0 };
    if (f && f->n) d = fam_match(f, a->weight, a->style); else if (!vfont_find(a->name, a->weight, a->style != 0, false, &d.v)) { ob_put(c); return NULL; } else d.sim = (a->weight >= 600 && d.v.weight < 550 ? 1 : 0) | (a->style && !d.v.italic ? 2 : 0);
    ob_put(c);
    return a->face = face_new(&d.v, d.sim, NULL);
}
static Attr *range_edit(Lay *l, TRange r, u32 *memo, u32 i) { // bản sao sửa được của thuộc tính tại ký tự i; các ký tự liền nhau cùng thuộc tính dùng chung bản sao
    (void)r; const u32 old = l->at[i]; if (memo[0] == old && memo[1]) { l->at[i] = memo[1]; return NULL; }
    Attr *p = realloc(l->attr, (size_t)(l->attr_n + 1) * sizeof *p); if (!p) return NULL;
    l->attr = p; p[l->attr_n] = p[old]; attr_hold(&p[l->attr_n]); memo[0] = old; memo[1] = (u32)l->attr_n; l->at[i] = (u32)l->attr_n;
    return &p[l->attr_n++];
}
static TRange range_arg(const u64 *v) { TRange r; memcpy(&r, v, 8); return r; } // DWRITE_TEXT_RANGE đi trong một thanh ghi
// Đặt một thuộc tính cho cả dải. CODE dùng a (thuộc tính mới)
#define SETRANGE(k, CODE) Lay *l = P(Lay, 0); const u64 rv = arg(c, k); const TRange r = range_arg(&rv); if (r.len && r.pos < l->n) { u32 memo[2] = { 0, 0 }; const u32 end = r.len > l->n - r.pos ? l->n : r.pos + r.len; for (u32 i = r.pos; i < end; i++) { Attr *a = range_edit(l, r, memo, i); if (a) { CODE; } } } l->ready = false; return 0
#define NOFACE ob_put(a->face); a->face = NULL
static void name_put(u16 *d, size_t cap, const u16 *s) { size_t n = u16len(s); if (n >= cap) n = cap - 1; memset(d, 0, cap * 2); memcpy(d, s, n * 2); }
M(lay, SetMaxWidth) { if (argf(c, 1) < 0) return E_INVALIDARG; P(Lay, 0)->mw = argf(c, 1); P(Lay, 0)->ready = false; return 0; }
M(lay, SetMaxHeight) { if (argf(c, 1) < 0) return E_INVALIDARG; P(Lay, 0)->mh = argf(c, 1); P(Lay, 0)->ready = false; return 0; }
M(lay, GetMaxWidth) { return retf(c, P(Lay, 0)->mw); }
M(lay, GetMaxHeight) { return retf(c, P(Lay, 0)->mh); }
M(lay, SetFontCollection) { void *v = P(void, 1); SETRANGE(2, ob_keep(v); ob_put(a->coll); a->coll = v; NOFACE); }
M(lay, SetFontFamilyName) { const u16 *v = P(u16, 1); if (!v) return E_INVALIDARG; SETRANGE(2, name_put(a->name, 64, v); NOFACE); }
M(lay, SetFontWeight) { const int v = I32(1); SETRANGE(2, a->weight = v; NOFACE); }
M(lay, SetFontStyle) { const int v = I32(1); if ((u32)v > 2) return E_INVALIDARG; SETRANGE(2, a->style = v; NOFACE); }
M(lay, SetFontStretch) { const int v = I32(1); SETRANGE(2, a->stretch = v); }
M(lay, SetFontSize) { const float v = argf(c, 1); if (!(v > 0)) return E_INVALIDARG; SETRANGE(2, a->size = v); }
M(lay, SetUnderline) { const bool v = U32(1); SETRANGE(2, a->under = v); }
M(lay, SetStrikethrough) { const bool v = U32(1); SETRANGE(2, a->strike = v); }
M(lay, SetDrawingEffect) { void *v = P(void, 1); SETRANGE(2, com_addref(v); com_release(a->effect); a->effect = v); }
M(lay, SetInlineObject) { void *v = P(void, 1); SETRANGE(2, com_addref(v); com_release(a->inl); a->inl = v); }
M(lay, SetTypography) { void *v = P(void, 1); SETRANGE(2, com_addref(v); com_release(a->typo); a->typo = v); }
M(lay, SetLocaleName) { const u16 *v = P(u16, 1); if (!v) return E_INVALIDARG; SETRANGE(2, name_put(a->locale, 32, v)); }
M(lay, SetPairKerning) { const bool v = U32(1); SETRANGE(2, a->kern = v); }
M(lay, SetCharacterSpacing) { const float x = argf(c, 1), y = argf(c, 2), z = argf(c, 3); SETRANGE(4, a->lead = x; a->trail = y; a->minadv = z); }
static const Attr *attr_at(const Lay *l, u32 i) { return &l->attr[l->n ? l->at[i < l->n ? i : l->n - 1] : 0]; }
static void range_out(const Lay *l, u32 i, TRange *r) { if (!r) return; if (i >= l->n) { *r = (TRange){ l->n, ~0u - l->n }; return; } u32 a = i, b = i + 1; while (a && l->at[a - 1] == l->at[i]) a--; while (b < l->n && l->at[b] == l->at[i]) b++; *r = (TRange){ a, b == l->n ? ~0u - a : b - a }; }
#define GETRANGE(name, T, expr) M(lay, name) { const Lay *l = P(Lay, 0); if (!P(T, 2)) return E_INVALIDARG; const Attr *a = attr_at(l, U32(1)); *P(T, 2) = expr; range_out(l, U32(1), P(TRange, 3)); return 0; }
GETRANGE(IDWriteTextLayout_GetFontCollection, void *, a->coll ? ob_keep(a->coll) : (void *)coll_sys()) GETRANGE(IDWriteTextLayout_GetFontWeight, i32, a->weight) GETRANGE(IDWriteTextLayout_GetFontStyle, i32, a->style) GETRANGE(IDWriteTextLayout_GetFontStretch, i32, a->stretch) GETRANGE(IDWriteTextLayout_GetFontSize, float, a->size)
GETRANGE(GetUnderline, u32, a->under) GETRANGE(GetStrikethrough, u32, a->strike) GETRANGE(GetDrawingEffect, void *, com_addref(a->effect)) GETRANGE(GetInlineObject, void *, com_addref(a->inl)) GETRANGE(GetTypography, void *, com_addref(a->typo)) GETRANGE(GetPairKerning, u32, a->kern)
GETRANGE(IDWriteTextLayout_GetFontFamilyNameLength, u32, (u32)u16len(a->name)) GETRANGE(IDWriteTextLayout_GetLocaleNameLength, u32, (u32)u16len(a->locale))
M(lay, IDWriteTextLayout_GetFontFamilyName) { const Lay *l = P(Lay, 0); range_out(l, U32(1), P(TRange, 4)); return text_give(attr_at(l, U32(1))->name, P(u16, 2), U32(3)); }
M(lay, IDWriteTextLayout_GetLocaleName) { const Lay *l = P(Lay, 0); range_out(l, U32(1), P(TRange, 4)); return text_give(attr_at(l, U32(1))->locale, P(u16, 2), U32(3)); }
M(lay, GetCharacterSpacing) { const Lay *l = P(Lay, 0); const Attr *a = attr_at(l, U32(1)); if (P(float, 2)) *P(float, 2) = a->lead; if (P(float, 3)) *P(float, 3) = a->trail; if (P(float, 4)) *P(float, 4) = a->minadv; range_out(l, U32(1), P(TRange, 5)); return 0; }

static u32 utf16_at(const u16 *s, u32 n, u32 i, u32 *len) { const u32 a = s[i]; if (a >= 0xd800 && a < 0xdc00 && i + 1 < n && s[i + 1] >= 0xdc00 && s[i + 1] < 0xe000) { *len = 2; return 0x10000 + ((a - 0xd800) << 10) + (s[i + 1] - 0xdc00u); } *len = 1; return a; }
static bool is_mark(u32 c) { return (c >= 0x300 && c < 0x370) || (c >= 0x483 && c < 0x48a) || (c >= 0x591 && c < 0x5be) || (c >= 0x64b && c < 0x660) || (c >= 0x1ab0 && c < 0x1b00) || (c >= 0x1dc0 && c < 0x1e00) || (c >= 0x20d0 && c < 0x2100) || (c >= 0x3099 && c < 0x309b) || (c >= 0xfe00 && c < 0xfe30) || c == 0x200d || c == 0x0e31 || (c >= 0xe34 && c < 0xe3b) || (c >= 0xe47 && c < 0xe4f); }
static bool is_space(u32 c) { return c == ' ' || c == '\t' || (c >= 0x2000 && c <= 0x200b && c != 0x2007) || c == 0x3000 || c == 0x1680 || c == 0x205f; }
static bool is_nl(u32 c) { return c == '\n' || c == '\r' || c == 0x0b || c == 0x0c || c == 0x85 || c == 0x2028 || c == 0x2029; }
static bool is_ideo(u32 c) { return (c >= 0x2e80 && c < 0xa000 && c != 0x3000) || (c >= 0xac00 && c < 0xd7a4) || (c >= 0xf900 && c < 0xfb00) || (c >= 0xff00 && c < 0xffa0) || (c >= 0x20000 && c < 0x40000); }
static bool no_start(u32 c) { static const u16 t[] = { '!', ')', ',', '.', ':', ';', '?', ']', '}', '%', 0x2019, 0x201d, 0x2026, 0x3001, 0x3002, 0x3009, 0x300b, 0x300d, 0x300f, 0x3011, 0x3015, 0x30fb, 0x30fc, 0xff01, 0xff09, 0xff0c, 0xff0e, 0xff1a, 0xff1b, 0xff1f, 0xff3d, 0xff5d, 0 }; for (int i = 0; t[i]; i++) if (t[i] == c) return true; return false; }
static bool no_end(u32 c) { return c == '(' || c == '[' || c == '{' || c == 0x2018 || c == 0x201c || c == 0x3008 || c == 0x300a || c == 0x300c || c == 0x300e || c == 0x3010 || c == 0x3014 || c == 0xff08 || c == 0xff3b || c == 0xff5b; }
static bool may_break(u32 a, u32 b) { // giữa ký tự a và b, a không phải khoảng trắng
    if (is_space(b) || is_nl(b) || no_start(b) || no_end(a) || a == 0xa0 || b == 0xa0 || a == 0x2060 || b == 0x2060 || is_mark(b)) return false;
    if (a == '-' || a == 0xad || a == 0x2010 || a == 0x2013 || a == 0x2014) return !(b >= '0' && b <= '9');
    return is_ideo(a) || is_ideo(b);
}
static bool glyph_add(Lay *l, u32 gid, float adv) { if (l->g_n == l->g_cap) { const u32 cap = l->g_cap ? l->g_cap * 2 : 64; u16 *a = realloc(l->gi, cap * 2ull); if (a) l->gi = a; float *b = realloc(l->ga, cap * 4ull); if (b) l->ga = b; if (!a || !b) return false; l->g_cap = cap; } l->gi[l->g_n] = (u16)gid; l->ga[l->g_n++] = adv; return true; }
static void inl_metrics(void *o, float m[4]) { u32 v[4] = { 0 }; const u64 a = (u64)v; m[0] = m[1] = m[2] = 0; if (!(com_call(o, 4, 1, &a) >> 31)) memcpy(m, v, 12); }
static void lay_clusters(Lay *l) {
    if (!(l->cl = calloc(l->n + 1ull, sizeof(Cl)))) return;
    for (u32 i = 0; i < l->n;) {
        u32 k; const u32 ch = utf16_at(l->text, l->n, i, &k); Attr *a = &l->attr[l->at[i]]; Cl *q = &l->cl[l->cl_n];
        if (a->inl) { u32 e = i + 1; while (e < l->n && l->at[e] == l->at[i]) e++; float m[4]; void *obj = a->inl; const u32 at = l->at[i]; inl_metrics(obj, m); *q = (Cl){ .pos = i, .len = (u16)(e - i > 65535 ? 65535 : e - i), .g = l->g_n, .attr = at, .w = m[0], .inl = obj, .em = a->size, .wrap = true }; q->face = ob_keep(attr_face(a)); l->cl_n++; i += q->len; continue; }
        FaceO *f = attr_face(a), *own = NULL; if (!f) return;
        const bool nl = is_nl(ch), ctl = ch < 32 || ch == 0xad || (ch >= 0x200b && ch <= 0x200f) || (ch >= 0x202a && ch <= 0x202e) || ch == 0x2060 || ch == 0xfeff;
        if (is_mark(ch) && l->cl_n && !l->cl[l->cl_n - 1].nl && l->cl[l->cl_n - 1].len < 60000) { Cl *p = &l->cl[l->cl_n - 1]; const u32 g = vfont_gid(p->face->v.face, ch); if (g && glyph_add(l, g, 0)) { p->gn++; } p->len = (u16)(p->len + k); i += k; continue; } // dấu rời: đi cùng chữ đứng trước
        u32 g = ctl || nl ? 0 : vfont_gid(f->v.face, ch);
        if (!g && !ctl && !nl) { void *b = vfont_borrow(ch); VFont v; if (b && vfont_info(b, &v) && (own = face_new(&v, f->sim, NULL))) f = own, g = vfont_gid(b, ch); }
        *q = (Cl){ .pos = i, .len = (u16)k, .g = l->g_n, .attr = l->at[i], .face = own ? own : ob_keep(f), .em = a->size, .nl = nl, .space = is_space(ch) || nl, .soft = ch == 0xad, .tab = ch == '\t' };
        if (nl && ch == '\r' && i + 1 < l->n && l->text[i + 1] == '\n') k = q->len = 2;
        if (!ctl && !nl) { float w = face_adv(f, g) * em_of(f, a->size); if (l->gdi && l->ppd > 0) w = roundf(w * l->ppd) / l->ppd; w += a->lead + a->trail; if (w < a->minadv) w = a->minadv; if (glyph_add(l, g, w)) q->gn = 1; q->w = w; }
        l->cl_n++; i += k;
    }
    for (u32 i = 0; i < l->cl_n; i++) {
        Cl *q = &l->cl[i]; if (i + 1 == l->cl_n) { q->wrap = true; break; }
        if (q->nl || q->inl) { q->wrap = true; continue; }
        const Cl *b = &l->cl[i + 1]; u32 t; const u32 x = utf16_at(l->text, l->n, q->pos, &t), y = utf16_at(l->text, l->n, b->pos, &t);
        q->wrap = q->space ? !b->space && x != 0xa0 : b->inl ? true : may_break(x, y);
        if (l->attr[q->attr].kern && q->face == b->face && q->gn == 1 && b->gn) { const float k = (float)vfont_kern(q->face->v.face, l->gi[q->g], l->gi[b->g]) * em_of(q->face, q->em) * q->face->v.wide; q->w += k; l->ga[q->g] += k; }
    }
}
static void lay_line(Lay *l, u32 c0, u32 c1) { // chốt một dòng gồm các cụm [c0, c1)
    if (l->ln_n % 16 == 0) { Ln *p = realloc(l->ln, (l->ln_n + 16) * sizeof *p); if (!p) return; l->ln = p; }
    Ln *q = &l->ln[l->ln_n++]; memset(q, 0, sizeof *q); q->c0 = c0; q->c1 = c1; q->pos = c0 < l->cl_n ? l->cl[c0].pos : l->n; float up = 0, down = 0; u32 last = c0;
    for (u32 i = c0; i < c1; i++) { const Cl *k = &l->cl[i]; q->len += k->len; q->wt += k->w; if (k->nl) q->nl += k->len; if (!k->space) q->w = q->wt, last = i + 1; }
    for (u32 i = last; i < c1; i++) q->trail += l->cl[i].len;
    for (u32 i = c0; i < c1 || i == c0; i++) {
        float a, d;
        if (i < c1 && l->cl[i].inl) { float m[4]; inl_metrics(l->cl[i].inl, m); a = m[2]; d = m[1] - m[2]; }
        else { const FaceO *f = i < c1 ? l->cl[i].face : attr_face(&l->attr[l->n ? l->at[l->n - 1] : 0]); if (!f) break; const float k = em_of(f, i < c1 ? l->cl[i].em : attr_at(l, l->n)->size); a = (float)(f->v.asc + f->v.gap) * k; d = (float)f->v.desc * k; }
        up = fmaxf(up, a); down = fmaxf(down, d);
        if (i >= c1) break;
    }
    q->h = up + down; q->base = up;
    if (l->f.ls == 1) q->h = l->f.lsp, q->base = l->f.lbase; else if (l->f.ls == 2) q->h *= l->f.lsp, q->base *= l->f.lbase;
}
static void lay_make(Lay *l) {
    if (l->ready) return;
    lay_clear(l); l->ready = true; lay_clusters(l);
    const u32 mode = l->f.wrap; const bool wrap = mode != 1; const float room = l->mw + .001f; u32 from = 0, brk = 0; float x = 0;
    for (u32 i = 0; i < l->cl_n; i++) {
        Cl *k = &l->cl[i];
        if (k->tab) { const float t = l->f.tab > 0 ? l->f.tab : l->f.size * 4; k->w = (floorf(x / t + .0001f) + 1) * t - x; }
        if (wrap && !k->space && x + k->w > room && i > from) {
            u32 cut = mode == 4 ? i : brk; if (cut <= from) cut = mode == 3 ? 0 : i; // từ dài hơn cả dòng: bẻ giữa từ, trừ kiểu giữ nguyên từ
            if (cut) { lay_line(l, from, cut); from = brk = cut; x = 0; for (u32 j = cut; j < i; j++) x += l->cl[j].w; }
        }
        x += k->w;
        if (k->nl) { lay_line(l, from, i + 1); from = brk = i + 1; x = 0; } else if (k->wrap) brk = i + 1;
    }
    if (from < l->cl_n || !l->cl_n || l->cl[l->cl_n - 1].nl) lay_line(l, from, l->cl_n);
    l->width = l->widtht = l->height = 0;
    for (u32 i = 0; i < l->ln_n; i++) {
        Ln *q = &l->ln[i];
        if (l->f.trim[0] && !l->f.wrap ? false : l->f.trim[0] && q->w > room) { // thừa bề ngang: cắt bớt và chừa chỗ cho dấu ba chấm
            float m[4] = { 0 }, w = 0; u32 e = q->c0, word = q->c0; if (l->f.sign) inl_metrics(l->f.sign, m);
            while (e < q->c1 && w + l->cl[e].w + m[0] <= room) { w += l->cl[e].w; if (l->cl[e++].wrap) word = e; }
            if (l->f.trim[0] == 2 && word > q->c0) e = word;
            w = 0; for (u32 j = q->c0; j < e; j++) w += l->cl[j].w;
            q->c1 = e; q->cut = true; q->sign_x = w; q->w = q->wt = w + m[0];
        }
        q->y = l->height; l->height += q->h; l->width = fmaxf(l->width, q->w); l->widtht = fmaxf(l->widtht, q->wt);
        if (l->f.align == 3 && i + 1 < l->ln_n && !q->nl && q->w < l->mw) { u32 gaps = 0, end = q->c1; while (end > q->c0 && l->cl[end - 1].space) end--; for (u32 j = q->c0; j < end; j++) gaps += l->cl[j].space; if (gaps) { const float add = (l->mw - q->w) / (float)gaps; for (u32 j = q->c0; j < end; j++) if (l->cl[j].space) { l->cl[j].w += add; if (l->cl[j].gn) l->ga[l->cl[j].g] += add; } q->w = l->mw; q->wt += l->mw - q->w; l->width = fmaxf(l->width, q->w); } }
        const u32 al = l->f.read == 1 && l->f.align < 2 ? l->f.align ^ 1 : l->f.align; q->x = al == 1 ? l->mw - q->w : al == 2 ? (l->mw - q->w) / 2 : 0;
    }
    const float top = l->f.para == 1 ? l->mh - l->height : l->f.para == 2 ? (l->mh - l->height) / 2 : 0; for (u32 i = 0; i < l->ln_n; i++) l->ln[i].y += top;
}
static float lay_left(const Lay *l) { float m = 1e9f; for (u32 i = 0; i < l->ln_n; i++) m = fminf(m, l->ln[i].x); return m < 1e9f ? m : 0; }
#define L Lay *l = P(Lay, 0); lay_make(l)
M(lay, Draw) { // (ngữ cảnh, người vẽ, x, y)
    const float ox = argf(c, 3), oy = argf(c, 4); L; void *rd = P(void, 2); const u64 cx = arg(c, 1); if (!rd) return E_INVALIDARG;
    u32 off = 1; float tr[6] = { 1, 0, 0, 1, 0, 0 }, ppd = 1; u64 a[8] = { cx, (u64)&off }; com_call(rd, 3, 2, a); a[1] = (u64)tr; com_call(rd, 4, 2, a); a[1] = (u64)&ppd; com_call(rd, 5, 2, a);
    const bool snap = !off && tr[1] == 0 && tr[2] == 0 && tr[3] > 0 && ppd > 0; ob_keep(l); u32 r = 0;
    for (u32 i = 0; i < l->ln_n && !(r >> 31); i++) {
        const Ln *q = &l->ln[i]; float x = ox + q->x, y = oy + q->y + q->base; if (snap) y = (roundf((y * tr[3] + tr[5]) * ppd) / ppd - tr[5]) / tr[3];
        for (u32 j = q->c0; j < q->c1 && !(r >> 31);) {
            const Cl *k = &l->cl[j]; Attr *at = &l->attr[k->attr]; u32 e = j; float w = 0; const u32 g0 = k->g; u32 gn = 0, chars = 0;
            if (k->inl) { const u64 v[7] = { cx, fbits(x), fbits(y - ({ float m[4]; inl_metrics(k->inl, m); m[2]; })), (u64)k->inl, 0, 0, (u64)at->effect }; r = ccall(rd, 9, 7, v); x += k->w; j++; continue; }
            while (e < q->c1 && !l->cl[e].inl && l->cl[e].attr == k->attr && l->cl[e].face->v.face == k->face->v.face && chars + l->cl[e].len < 60000) { w += l->cl[e].w; gn += l->cl[e].gn; chars += l->cl[e].len; e++; }
            if (e == j) break;
            u16 *map = calloc(chars + 1, 2); if (!map) break; { u32 z = 0; for (u32 t = j; t < e; t++) for (u32 v = 0; v < l->cl[t].len; v++) map[z++] = (u16)(l->cl[t].g - g0); }
            // tab và ký tự ẩn không có hình chữ: chèn khoảng trống bằng độ dời của hình kế tiếp
            float *offs = NULL; { float adv = 0, pen = 0; bool need = false; for (u32 t = j; t < e; t++) if (!l->cl[t].gn && l->cl[t].w != 0) need = true; if (need && (offs = calloc(gn + 1, 8))) for (u32 t = j; t < e; t++) { for (u32 v = 0; v < l->cl[t].gn; v++) { offs[(l->cl[t].g - g0 + v) * 2] = pen - adv; adv += l->ga[l->cl[t].g + v]; } pen += l->cl[t].w; } }
            const Run run = { k->face, k->em, gn, l->gi + g0, l->ga + g0, offs, 0, 0 }; struct { const u16 *loc, *s; u32 n, pad; const u16 *map; u32 pos, pad2; } ds = { at->locale, l->text + k->pos, chars, 0, map, k->pos, 0 };
            if (gn) { const u64 v[7] = { cx, fbits(x), fbits(y), l->gdi ? 1 : 0, (u64)&run, (u64)&ds, (u64)at->effect }; r = ccall(rd, 6, 7, v); }
            free(offs); free(map); at = &l->attr[k->attr];
            const float em = em_of(k->face, k->em); struct { float w, th, off, h; i32 rd_, fd; const u16 *loc; i32 mm, pad; } u = { w, (float)k->face->v.under_h * em, -(float)k->face->v.under_y * em, (float)(k->face->v.asc + k->face->v.desc) * em, 0, 0, at->locale, 0, 0 };
            struct { float w, th, off; i32 rd_, fd, pad; const u16 *loc; i32 mm, pad2; } s = { w, (float)k->face->v.strike_h * em, -(float)k->face->v.strike_y * em, 0, 0, 0, at->locale, 0, 0 };
            if (at->under) { const u64 v[5] = { cx, fbits(x), fbits(y), (u64)&u, (u64)at->effect }; ccall(rd, 7, 5, v); }
            if (at->strike) { const u64 v[5] = { cx, fbits(x), fbits(y), (u64)&s, (u64)at->effect }; ccall(rd, 8, 5, v); }
            x += w; j = e;
        }
        if (q->cut && l->f.sign) { float m[4]; inl_metrics(l->f.sign, m); const u64 v[7] = { cx, fbits(ox + q->x + q->sign_x), fbits(y - m[2]), (u64)l->f.sign, 0, 0, 0 }; ccall(rd, 9, 7, v); }
    }
    ob_put(l);
    return r;
}
M(lay, GetLineMetrics) { L; if (!P(u32, 3)) return E_INVALIDARG; *P(u32, 3) = l->ln_n; if (U32(2) < l->ln_n) return SMALLBUF; for (u32 i = 0; i < l->ln_n; i++) { u32 *o = P(u32, 1) + i * 6; const Ln *q = &l->ln[i]; o[0] = q->len; o[1] = q->trail; o[2] = q->nl; memcpy(o + 3, &q->h, 4); memcpy(o + 4, &q->base, 4); o[5] = q->cut; } return 0; }
static void lay_metrics(Lay *l, void *out) { struct { float l, t, w, wt, h, lw, lh; u32 bidi, lines; } m = { lay_left(l), l->ln_n ? l->ln[0].y : 0, l->width, l->widtht, l->height, l->mw, l->mh, 1, l->ln_n }; memcpy(out, &m, 36); }
M(lay, GetMetrics) { L; if (!P(void, 1)) return E_INVALIDARG; lay_metrics(l, P(void, 1)); return 0; }
M(lay, IDWriteTextLayout2_GetMetrics) { L; if (!P(void, 1)) return E_INVALIDARG; lay_metrics(l, P(void, 1)); memcpy(P(u8, 1) + 36, &l->height, 4); return 0; }
M(lay, GetOverhangMetrics) { // phần hình chữ lấn ra ngoài khung; âm là còn trống
    L; float *o = P(float, 1), b[4] = { 1e9f, 1e9f, -1e9f, -1e9f }; if (!o) return E_INVALIDARG;
    for (u32 i = 0; i < l->ln_n; i++) { const Ln *q = &l->ln[i]; float x = q->x; const float y = q->y + q->base; for (u32 j = q->c0; j < q->c1; j++) { const Cl *k = &l->cl[j]; if (k->gn && !k->space) { float g[4]; const float em = em_of(k->face, k->em); glyph_box(k->face, l->gi[k->g], g); b[0] = fminf(b[0], x + g[0] * em); b[1] = fminf(b[1], y - g[3] * em); b[2] = fmaxf(b[2], x + g[2] * em); b[3] = fmaxf(b[3], y - g[1] * em); } x += k->w; } }
    if (b[0] > b[2]) b[0] = b[1] = b[2] = b[3] = 0;
    o[0] = -b[0]; o[1] = -b[1]; o[2] = b[2] - l->mw; o[3] = b[3] - l->mh; return 0;
}
M(lay, GetClusterMetrics) { L; if (!P(u32, 3)) return E_INVALIDARG; *P(u32, 3) = l->cl_n; if (U32(2) < l->cl_n) return SMALLBUF; for (u32 i = 0; i < l->cl_n; i++) { u8 *o = P(u8, 1) + i * 8ull; const Cl *k = &l->cl[i]; const u16 v[2] = { k->len, (u16)(k->wrap | k->space << 1 | k->nl << 2 | k->soft << 3) }; memcpy(o, &k->w, 4); memcpy(o + 4, v, 4); } return 0; }
M(lay, DetermineMinWidth) { L; if (!P(float, 1)) return E_INVALIDARG; float m = 0, w = 0; for (u32 i = 0; i < l->cl_n; i++) { if (!l->cl[i].space) w += l->cl[i].w; m = fmaxf(m, w); if (l->cl[i].wrap) w = 0; } *P(float, 1) = m; return 0; }
typedef struct { u32 pos, len; float l, t, w, h; u32 bidi, text, cut; } Hit;
static Hit hit_of(const Lay *l, const Ln *q, u32 c, float x) { return (Hit){ c < l->cl_n ? l->cl[c].pos : l->n, c < l->cl_n ? l->cl[c].len : 0, x, q->y, c < l->cl_n ? l->cl[c].w : 0, q->h, 0, c < l->cl_n && !l->cl[c].inl, 0 }; }
M(lay, HitTestPoint) { // (x, y, cuối ký tự*, trong*, hit*)
    const float px = argf(c, 1), py = argf(c, 2); L; u32 i = 0; if (!P(u32, 3) || !P(u32, 4) || !P(Hit, 5) || !l->ln_n) return E_INVALIDARG;
    while (i + 1 < l->ln_n && py >= l->ln[i].y + l->ln[i].h) i++;
    const Ln *q = &l->ln[i]; float x = q->x; u32 j = q->c0; const u32 end = q->c1; while (j + 1 < end && px >= x + l->cl[j].w && !l->cl[j + 1].nl) x += l->cl[j++].w;
    Hit h = hit_of(l, q, j < end ? j : l->cl_n, x); *P(u32, 3) = h.len && px >= x + h.w / 2; *P(u32, 4) = h.len && px >= x && px < x + h.w && py >= q->y && py < q->y + q->h; *P(Hit, 5) = h; return 0;
}
static bool pos_find(const Lay *l, u32 pos, u32 *ln, u32 *cl, float *x) { for (u32 i = 0; i < l->ln_n; i++) { const Ln *q = &l->ln[i]; if (pos >= q->pos + q->len && i + 1 < l->ln_n) continue; *ln = i; *x = q->x; for (*cl = q->c0; *cl < q->c1 && l->cl[*cl].pos + l->cl[*cl].len <= pos; ++*cl) *x += l->cl[*cl].w; return true; } return false; }
M(lay, HitTestTextPosition) { // (vị trí, sau?, x*, y*, hit*)
    L; u32 i, k; float x; if (!P(float, 3) || !P(float, 4) || !P(Hit, 5) || !pos_find(l, U32(1), &i, &k, &x)) return E_INVALIDARG;
    const Hit h = hit_of(l, &l->ln[i], k < l->ln[i].c1 ? k : l->cl_n, x); *P(float, 3) = x + (U32(2) ? h.w : 0); *P(float, 4) = h.t; *P(Hit, 5) = h; return 0;
}
M(lay, HitTestTextRange) { // (vị trí, dài, x, y, hit*, chỗ, số thật*)
    const float ox = argf(c, 3), oy = argf(c, 4); L; const u32 a = U32(1), b = U32(2) > l->n - (a < l->n ? a : l->n) ? l->n : a + U32(2); u32 n = 0; if (!P(u32, 7)) return E_INVALIDARG;
    for (u32 i = 0; i < l->ln_n; i++) { const Ln *q = &l->ln[i]; if (q->pos >= b || q->pos + q->len <= a) continue; float x = q->x, x0 = 0, x1 = 0; u32 p0 = ~0u, p1 = 0; for (u32 j = q->c0; j < q->c1; j++) { const Cl *k = &l->cl[j]; if (k->pos < b && k->pos + k->len > a) { if (p0 == ~0u) p0 = k->pos, x0 = x; p1 = k->pos + k->len; x1 = x + k->w; } x += k->w; } if (p0 == ~0u) continue; if (n < U32(6) && P(Hit, 5)) P(Hit, 5)[n] = (Hit){ p0, p1 - p0, ox + x0, oy + q->y, x1 - x0, q->h, 0, 1, 0 }; n++; }
    *P(u32, 7) = n; return n > U32(6) ? SMALLBUF : 0;
}
static const ApiFn vt_lay[] = { o_QueryInterface, o_AddRef, o_Release, fmt_SetTextAlignment, fmt_SetParagraphAlignment, fmt_SetWordWrapping, fmt_SetReadingDirection, fmt_SetFlowDirection, fmt_SetIncrementalTabStop, fmt_SetTrimming, fmt_SetLineSpacing, 
    fmt_GetTextAlignment, fmt_GetParagraphAlignment, fmt_GetWordWrapping, fmt_GetReadingDirection, fmt_GetFlowDirection, fmt_GetIncrementalTabStop, fmt_GetTrimming, fmt_GetLineSpacing, fmt_GetFontCollection, 
    fmt_GetFontFamilyNameLength, fmt_GetFontFamilyName, fmt_GetFontWeight, fmt_GetFontStyle, fmt_GetFontStretch, fmt_GetFontSize, fmt_GetLocaleNameLength, fmt_GetLocaleName, lay_SetMaxWidth, lay_SetMaxHeight, 
    lay_SetFontCollection, lay_SetFontFamilyName, lay_SetFontWeight, lay_SetFontStyle, lay_SetFontStretch, lay_SetFontSize, lay_SetUnderline, lay_SetStrikethrough, lay_SetDrawingEffect, lay_SetInlineObject, 
    lay_SetTypography, lay_SetLocaleName, lay_GetMaxWidth, lay_GetMaxHeight, lay_IDWriteTextLayout_GetFontCollection, lay_IDWriteTextLayout_GetFontFamilyNameLength, lay_IDWriteTextLayout_GetFontFamilyName, 
    lay_IDWriteTextLayout_GetFontWeight, lay_IDWriteTextLayout_GetFontStyle, lay_IDWriteTextLayout_GetFontStretch, lay_IDWriteTextLayout_GetFontSize, lay_GetUnderline, lay_GetStrikethrough, lay_GetDrawingEffect, 
    lay_GetInlineObject, lay_GetTypography, lay_IDWriteTextLayout_GetLocaleNameLength, lay_IDWriteTextLayout_GetLocaleName, lay_Draw, lay_GetLineMetrics, lay_GetMetrics, lay_GetOverhangMetrics, lay_GetClusterMetrics, 
    lay_DetermineMinWidth, lay_HitTestPoint, lay_HitTestTextPosition, lay_HitTestTextRange, lay_SetPairKerning, lay_GetPairKerning, lay_SetCharacterSpacing, lay_GetCharacterSpacing, lay_IDWriteTextLayout2_GetMetrics, 
    fmt_SetVerticalGlyphOrientation, fmt_GetVerticalGlyphOrientation, fmt_SetLastLineWrapping, fmt_GetLastLineWrapping, fmt_SetOpticalAlignment, fmt_GetOpticalAlignment, fmt_SetFontFallback, fmt_GetFontFallback, 
    lay_InvalidateLayout, fmt_SetLineSpacing2, fmt_GetLineSpacing2, lay_GetLineMetrics3, lay_SetFontAxisValues, lay_GetFontAxisValueCount, lay_GetFontAxisValues, fmt_GetAutomaticFontAxes, fmt_SetAutomaticFontAxes };
static Lay *lay_new(const u16 *s, u32 n, void *fmt, float w, float h) {
    Ob *fo = fmt; if (!fo || (fo->ids != IID_Fmt && fo->ids != IID_Lay)) return NULL;
    Lay *l = ob_new(sizeof *l, VT(lay, "IDWriteTextLayout"), IID_Lay, LEN(IID_Lay), lay_fin); if (!l) return NULL;
    l->f = fo->ids == IID_Fmt ? ((FmtO *)fo)->f : ((Lay *)fo)->f; ob_keep(l->f.coll); com_addref(l->f.sign); l->n = n; l->mw = w; l->mh = h;
    l->text = u16dup(s ? s : u"", s ? n : 0); l->at = calloc(n + 1ull, 4); l->attr = calloc(1, sizeof(Attr)); if (!l->text || !l->at || !l->attr) { ob_put(l); return NULL; }
    Attr *a = l->attr; l->attr_n = 1; memcpy(a->name, l->f.name, sizeof a->name); memcpy(a->locale, l->f.locale, sizeof a->locale); a->coll = ob_keep(l->f.coll); a->weight = l->f.weight; a->style = l->f.style; a->stretch = l->f.stretch; a->size = l->f.size;
    return l;
}

// ==== dấu ba chấm, tính năng chữ, thay số ====
typedef struct { Ob o; Lay *l; } InlO;
static void inl_fin(void *p) { ob_put(((InlO *)p)->l); }
M(inl, Draw) { const float x = argf(c, 3), y = argf(c, 4); const u64 a[4] = { arg(c, 1), arg(c, 2), fbits(x), fbits(y) }; return ccall(P(InlO, 0)->l, 58, 4, a); }
M(inl, GetMetrics) { Lay *l = P(InlO, 0)->l; lay_make(l); if (!P(float, 1)) return E_INVALIDARG; const float m[3] = { l->width, l->height, l->ln_n ? l->ln[0].base : 0 }; memcpy(P(void, 1), m, 12); P(u32, 1)[3] = 0; return 0; }
M(inl, GetOverhangMetrics) { if (!P(void, 1)) return E_INVALIDARG; memset(P(void, 1), 0, 16); return 0; }
M(inl, GetBreakConditions) { if (!P(u32, 1) || !P(u32, 2)) return E_INVALIDARG; *P(u32, 1) = *P(u32, 2) = 0; return 0; }
static const ApiFn vt_inl[] = { o_QueryInterface, o_AddRef, o_Release, inl_Draw, inl_GetMetrics, inl_GetOverhangMetrics, inl_GetBreakConditions };
typedef struct { Ob o; u32 n, f[64][2]; } TypO;
M(typ, AddFontFeature) { TypO *t = P(TypO, 0); if (t->n >= 64) return E_OUTOFMEMORY; memcpy(t->f[t->n++], &c->r[RDX], 8); return 0; }
M(typ, GetFontFeatureCount) { return P(TypO, 0)->n; }
M(typ, GetFontFeature) { TypO *t = P(TypO, 0); if (U32(1) >= t->n || !arg(c, 2)) return E_INVALIDARG; memcpy(P(void, 2), t->f[U32(1)], 8); return 0; }
static const ApiFn vt_typ[] = { o_QueryInterface, o_AddRef, o_Release, typ_AddFontFeature, typ_GetFontFeatureCount, typ_GetFontFeature };
static const ApiFn vt_num[] = { o_QueryInterface, o_AddRef, o_Release };

// ==== phân tích chữ ====
static u16 *src_text(void *s, u32 pos, u32 len) { // gom cả đoạn chữ từ IDWriteTextAnalysisSource
    u16 *o = calloc(len + 1ull, 2); for (u32 at = 0; o && at < len;) { const u16 *p = NULL; u32 n = 0; const u64 a[3] = { pos + at, (u64)&p, (u64)&n }; if (com_call(s, 3, 3, a) >> 31 || !p || !n) break; if (n > len - at) n = len - at; memcpy(o + at, p, n * 2ull); at += n; }
    return o;
}
static u32 script_of(u32 c) { return c >= 0x3040 && c < 0x3100 ? 22 : is_ideo(c) ? 18 : c >= 0x400 && c < 0x530 ? 9 : c >= 0x370 && c < 0x400 ? 14 : c >= 0x600 && c < 0x780 ? 1 : c >= 0x590 && c < 0x600 ? 20 : (c < 0x80 && !((c | 32) >= 'a' && (c | 32) <= 'z')) ? 0 : 49; }
M(ana, AnalyzeScript) { void *s = P(void, 1), *k = P(void, 4); const u32 pos = U32(2), len = U32(3); if (!s || !k) return E_INVALIDARG; u16 *t = src_text(s, pos, len); if (!t) return E_OUTOFMEMORY; for (u32 i = 0; i < len;) { u32 q = script_of(t[i]), e = i + 1; while (e < len) { const u32 z = script_of(t[e]); if (z && q && z != q) break; if (z) q = z; e++; } struct { u16 script, pad; u32 shapes; } v = { (u16)q, 0, 0 }; const u64 a[3] = { pos + i, e - i, (u64)&v }; com_call(k, 3, 3, a); i = e; } free(t); return 0; }
M(ana, AnalyzeBidi) { void *s = P(void, 1), *k = P(void, 4); const u32 pos = U32(2), len = U32(3); if (!s || !k) return E_INVALIDARG; u16 *t = src_text(s, pos, len); if (!t) return E_OUTOFMEMORY; const u64 z = 0; const u32 base = com_call(s, 5, 0, &z) == 1; for (u32 i = 0; i < len;) { const bool r = t[i] >= 0x590 && t[i] < 0x800; u32 e = i + 1; while (e < len && (t[e] >= 0x590 && t[e] < 0x800) == r) e++; const u64 a[4] = { pos + i, e - i, base, r ? 1 : base ? 2 : 0 }; com_call(k, 5, 4, a); i = e; } free(t); return 0; }
M(ana, AnalyzeNumberSubstitution) { return 0; }
static void breaks_make(const u16 *t, u32 n, u8 *o) { // DWRITE_LINE_BREAKPOINT: trước (2 bit), sau (2 bit), khoảng trắng, gạch nối mềm. 0 trung tính, 1 được, 2 không, 3 phải
    for (u32 i = 0; i < n; i++) { u32 k; const u32 a = utf16_at(t, n, i, &k), b = i + k < n ? utf16_at(t, n, i + k, &k) : 0; const u32 after = is_nl(a) && !(a == '\r' && b == '\n') ? 3 : i + 1 == n ? 1 : is_space(a) ? (is_space(b) || is_nl(b) ? 2 : 1) : may_break(a, b) ? 1 : 2; o[i] = (u8)(after << 2 | (is_space(a) || is_nl(a) ? 16 : 0) | (a == 0xad ? 32 : 0)); }
    for (u32 i = 0; i < n; i++) o[i] |= i ? o[i - 1] >> 2 & 3 : 2;
}
M(ana, AnalyzeLineBreakpoints) { void *s = P(void, 1), *k = P(void, 4); const u32 pos = U32(2), len = U32(3); if (!s || !k) return E_INVALIDARG; u16 *t = src_text(s, pos, len); u8 *b = malloc(len + 1ull); if (t && b) { breaks_make(t, len, b); const u64 a[3] = { pos, len, (u64)b }; com_call(k, 4, 3, a); } free(b); free(t); return 0; }
M(ana, GetGlyphs) { // xem bảng tham số ở tài liệu: 1 chữ, 2 dài, 3 mặt, 12 chỗ, 13 bản đồ, 14 thuộc tính chữ, 15 hình, 16 thuộc tính hình, 17 số thật
    const u16 *t = P(u16, 1); const u32 n = U32(2), cap = U32(12); FaceO *f = P(FaceO, 3); u16 *map = P(u16, 13), *tp = P(u16, 14), *gi = P(u16, 15), *gp = P(u16, 16); u32 g = 0;
    if (!t || !face_mine(f) || !map || !gi || !P(u32, 17)) return E_INVALIDARG;
    for (u32 i = 0; i < n;) { u32 k; const u32 ch = utf16_at(t, n, i, &k); const bool mark = is_mark(ch) && g; if (g >= cap) return SMALLBUF; for (u32 j = 0; j < k; j++) { map[i + j] = (u16)(mark ? map[i - 1] : g); if (tp) tp[i + j] = 1; } gi[g] = (u16)(ch < 32 ? vfont_gid(f->v.face, ' ') : vfont_gid(f->v.face, ch)); if (gp) gp[g] = (u16)(mark ? 0x20 | 0x40 : 0x10 | (is_space(ch) ? 4 : 3)); g++; i += k; } // justification:4, isClusterStart, isDiacritic, isZeroWidthSpace
    *P(u32, 17) = g; return 0;
}
static u64 placements(Cpu *c, int adv, float px) { FaceO *f = P(FaceO, 8); const u16 *gi = P(u16, 5), *gp = P(u16, 6); float *a = P(float, adv), *o = P(float, adv + 1); const float em = argf(c, 9); if (!face_mine(f) || !gi || !a || !o) return E_INVALIDARG; for (u32 i = 0; i < U32(7); i++) { a[i] = gp && gp[i] & 0x20 ? 0 : face_adv(f, gi[i]) * em_of(f, em); if (px > 0) a[i] = roundf(a[i] * px) / px; o[i * 2] = o[i * 2 + 1] = 0; } return 0; }
M(ana, GetGlyphPlacements) { return placements(c, 17, 0); }
M(ana, GetGdiCompatibleGlyphPlacements) { return placements(c, 20, argf(c, 10)); }
M(ana, ApplyCharacterSpacing) { // (trước, sau, tối thiểu, số chữ, số hình, bản đồ, bề rộng, dời, thuộc tính, ra rộng, ra dời)
    const float a = argf(c, 1), b = argf(c, 2), m = argf(c, 3); const u32 n = U32(5); const float *w = P(float, 7), *o = P(float, 8); float *W = P(float, 10), *O = P(float, 11); if (!w || !o || !W || !O) return E_INVALIDARG;
    for (u32 i = 0; i < n; i++) { const float v = fmaxf(w[i] + a + b, m); O[i * 2] = o[i * 2] + (w[i] > 0 ? a : 0); O[i * 2 + 1] = o[i * 2 + 1]; W[i] = w[i] > 0 ? v : w[i]; } return 0;
}
M(ana, GetTextComplexity) { const u16 *t = P(u16, 1); const u32 n = U32(2); FaceO *f = P(FaceO, 3); u32 i = 0; if (!t || !P(u32, 4) || !P(u32, 5) || !face_mine(f)) return E_INVALIDARG; while (i < n && !is_mark(t[i]) && !(t[i] >= 0x590 && t[i] < 0x1100) && !(t[i] >= 0xd800 && t[i] < 0xe000)) { if (P(u16, 6)) P(u16, 6)[i] = (u16)vfont_gid(f->v.face, t[i]); i++; } *P(u32, 4) = i > 0; *P(u32, 5) = i ? i : n; return 0; }
static const ApiFn vt_ana[] = { o_QueryInterface, o_AddRef, o_Release, ana_AnalyzeScript, ana_AnalyzeBidi, ana_AnalyzeNumberSubstitution, ana_AnalyzeLineBreakpoints, ana_GetGlyphs, ana_GetGlyphPlacements, ana_GetGdiCompatibleGlyphPlacements, 
    ana_ApplyCharacterSpacing, NULL, NULL, NULL, NULL, ana_GetTextComplexity, NULL, NULL, NULL };

// ==== vẽ chữ ra điểm ảnh ====
typedef struct { Edges e; float at[2], first[2]; const float *m; } Pen; // m: ma trận 2x3
static void pen_map(const Pen *p, float x, float y, float o[2]) { o[0] = x * p->m[0] + y * p->m[2] + p->m[4]; o[1] = x * p->m[1] + y * p->m[3] + p->m[5]; }
static void pen_put(void *who, const float *p, int op) {
    Pen *q = who; float o[8];
    if (op < 0) { edges_add(&q->e, q->at[0], q->at[1], q->first[0], q->first[1]); return; }
    if (op == 0) { pen_map(q, p[0], p[1], q->first); memcpy(q->at, q->first, 8); return; }
    if (op == 1) { pen_map(q, p[0], p[1], o); edges_add(&q->e, q->at[0], q->at[1], o[0], o[1]); memcpy(q->at, o, 8); return; }
    memcpy(o, q->at, 8); for (int i = 0; i < 3; i++) pen_map(q, p[i * 2], p[i * 2 + 1], o + 2 + i * 2);
    edges_curve(&q->e, o); memcpy(q->at, o + 6, 8);
}
static u8 *run_cover(const Run *r, const float m[6], const i32 clip[4], i32 box[4]) {
    Pen p = { .m = m }; FaceO *f = r->face; run_outline(f, r->em, r->gi, r->adv, r->off, r->n, r->bidi & 1, pen_put, &p);
    if (f->sim & 1) { const int n = p.e.n; const float d = r->em / 24 * hypotf(m[0], m[1]); for (int i = 0; i < n; i++) edges_add(&p.e, p.e.e[i * 4] + d, p.e.e[i * 4 + 1], p.e.e[i * 4 + 2] + d, p.e.e[i * 4 + 3]); }
    u8 *o = cov_fill(p.e.e, p.e.n, false, clip, box); free(p.e.e); return o;
}
typedef struct { Ob o; bool gray; u8 *px; i32 box[4]; } GraO; // gray: mỗi điểm một byte, không thì ba
static void gra_fin(void *p) { free(((GraO *)p)->px); }
M(gra, GetAlphaTextureBounds) { GraO *g = P(GraO, 0); if (!P(void, 2) || U32(1) > 1) return E_INVALIDARG; memset(P(void, 2), 0, 16); if (g->px && (U32(1) == 0) == g->gray) memcpy(P(void, 2), g->box, 16); return 0; }
M(gra, CreateAlphaTexture) { GraO *g = P(GraO, 0); const i32 *r = P(i32, 2); u8 *d = P(u8, 3); if (!r || !d || U32(1) > 1 || r[2] < r[0] || r[3] < r[1]) return E_INVALIDARG; const u32 k = U32(1) ? 3 : 1, w = (u32)(r[2] - r[0]); if ((u64)w * k * (u32)(r[3] - r[1]) > U32(4)) return SMALLBUF; if ((U32(1) == 0) != g->gray) return 0x88985001u; memset(d, 0, (size_t)w * k * (u32)(r[3] - r[1])); const i32 bw = g->box[2] - g->box[0]; for (i32 y = r[1]; y < r[3]; y++) for (i32 x = r[0]; x < r[2]; x++) if (g->px && x >= g->box[0] && x < g->box[2] && y >= g->box[1] && y < g->box[3]) memcpy(d + ((size_t)(y - r[1]) * w + (size_t)(x - r[0])) * k, g->px + ((size_t)(y - g->box[1]) * (size_t)bw + (size_t)(x - g->box[0])) * k, k); return 0; }
M(gra, GetAlphaBlendParams) { if (P(float, 2)) *P(float, 2) = 1.8f; if (P(float, 3)) *P(float, 3) = .5f; if (P(float, 4)) *P(float, 4) = 1; return 0; }
static const ApiFn vt_gra[] = { o_QueryInterface, o_AddRef, o_Release, gra_GetAlphaTextureBounds, gra_CreateAlphaTexture, gra_GetAlphaBlendParams };
static u32 gra_make(const Run *r, const float *tr, u32 mode, bool gray, float x, float y, float ppd, void **out) {
    static const float id[6] = { 1, 0, 0, 1, 0, 0 }; const float *t = tr ? tr : id; if (!r || !face_mine(r->face)) return E_INVALIDARG;
    GraO *g = ob_new(sizeof *g, VT(gra, "IDWriteGlyphRunAnalysis"), IID_Gra, 1, gra_fin); if (!g) return E_OUTOFMEMORY;
    const float bx = (x * t[0] + y * t[2] + t[4]) * ppd, by = (x * t[1] + y * t[3] + t[5]) * ppd; const i32 clip[4] = { -98304, -32768, 98304, 32768 }; i32 b[4];
    g->gray = mode == 1 || gray;
    const float k = g->gray ? 1 : 3, m[6] = { t[0] * ppd * k, t[1] * ppd, t[2] * ppd * k, t[3] * ppd, bx * k, by }; u8 *c = run_cover(r, m, clip, b);
    if (c && g->gray) { g->px = c; memcpy(g->box, b, 16); if (mode == 1) for (size_t i = 0; i < (size_t)(b[2] - b[0]) * (size_t)(b[3] - b[1]); i++) c[i] = c[i] >= 128 ? 255 : 0; }
    else if (c) { // ClearType: mỗi màu là một phần ba điểm, lọc qua ba phần kề nhau
        const i32 l = (i32)floorf((float)(b[0] - 1) / 3), rr = (i32)ceilf((float)(b[2] + 1) / 3), w = rr - l, h = b[3] - b[1], cw = b[2] - b[0]; g->box[0] = l; g->box[1] = b[1]; g->box[2] = rr; g->box[3] = b[3];
        if ((g->px = malloc((size_t)w * 3 * (size_t)h))) for (i32 j = 0; j < h; j++) for (i32 i = 0; i < w * 3; i++) { int s = 0; for (int q = -1; q <= 1; q++) { const i32 z = l * 3 + i + q - b[0]; if (z >= 0 && z < cw) s += c[(size_t)j * (size_t)cw + (size_t)z]; } g->px[(size_t)j * (size_t)w * 3 + (size_t)i] = (u8)(s / 3); }
        free(c);
    }
    *out = g; return 0;
}
typedef struct { Ob o; u64 dc, bmp, old; u32 *px; i32 w, h; float ppd, m[6]; u32 aa; } BrtO;
static void brt_free(BrtO *b) { if (b->dc) { gdi("SelectObject", 2, b->dc, b->old); gdi("DeleteObject", 1, b->bmp); gdi("DeleteDC", 1, b->dc); } b->dc = 0; b->px = NULL; }
static bool brt_make(BrtO *b, i32 w, i32 h) { brt_free(b); u32 bi[12] = { 40, (u32)(w ? w : 1), (u32)-(h ? h : 1), 1 | 32u << 16 }; b->dc = gdi("CreateCompatibleDC", 1, (u64)0); b->bmp = gdi("CreateDIBSection", 6, (u64)0, (u64)bi, (u64)0, (u64)&b->px, (u64)0, (u64)0); b->old = gdi("SelectObject", 2, b->dc, b->bmp); b->w = w; b->h = h; return b->px != NULL; }
static void brt_fin(void *p) { brt_free(p); }
M(brt, DrawGlyphRun) { // (x, y, kiểu đo, dải, tham số, màu, RECT*)
    BrtO *b = P(BrtO, 0); const float x = argf(c, 1), y = argf(c, 2), k = b->ppd, *t = b->m; const Run *r = P(Run, 4); const u32 col = U32(6); i32 bx[4] = { 0 }; if (!r || !face_mine(r->face)) return E_INVALIDARG;
    const float m[6] = { t[0] * k, t[1] * k, t[2] * k, t[3] * k, (x * t[0] + y * t[2] + t[4]) * k, (x * t[1] + y * t[3] + t[5]) * k }; const i32 clip[4] = { 0, 0, b->w, b->h }; gdi("GdiFlush", 0, (u64)0); u8 *v = b->px ? run_cover(r, m, clip, bx) : NULL;
    if (v) for (i32 j = bx[1]; j < bx[3]; j++) for (i32 i = bx[0]; i < bx[2]; i++) { const u32 a = v[(size_t)(j - bx[1]) * (size_t)(bx[2] - bx[0]) + (size_t)(i - bx[0])]; u32 *d = &b->px[(size_t)j * (size_t)b->w + (size_t)i], o = 0; for (int q = 0; q < 3; q++) o |= (((*d >> (q * 8) & 255) * (255 - a) + (col >> (16 - q * 8) & 255) * a + 127) / 255) << (q * 8); *d = o; }
    free(v); if (P(void, 7)) memcpy(P(void, 7), bx, 16); return 0;
}
M(brt, GetMemoryDC) { return P(BrtO, 0)->dc; }
M(brt, GetPixelsPerDip) { return retf(c, P(BrtO, 0)->ppd); }
M(brt, SetPixelsPerDip) { if (!(argf(c, 1) > 0)) return E_INVALIDARG; P(BrtO, 0)->ppd = argf(c, 1); return 0; }
M(brt, GetCurrentTransform) { if (!P(void, 1)) return E_INVALIDARG; memcpy(P(void, 1), P(BrtO, 0)->m, 24); return 0; }
M(brt, SetCurrentTransform) { static const float id[6] = { 1, 0, 0, 1, 0, 0 }; memcpy(P(BrtO, 0)->m, P(void, 1) ? P(void, 1) : id, 24); return 0; }
M(brt, GetSize) { if (!P(i32, 1)) return E_INVALIDARG; P(i32, 1)[0] = P(BrtO, 0)->w; P(i32, 1)[1] = P(BrtO, 0)->h; return 0; }
M(brt, Resize) { return I32(1) >= 0 && I32(2) >= 0 && I32(1) < 32768 && I32(2) < 32768 && brt_make(P(BrtO, 0), I32(1), I32(2)) ? 0 : E_INVALIDARG; }
M(brt, GetTextAntialiasMode) { return P(BrtO, 0)->aa; }
M(brt, SetTextAntialiasMode) { P(BrtO, 0)->aa = U32(1); return 0; }
static const ApiFn vt_brt[] = { o_QueryInterface, o_AddRef, o_Release, brt_DrawGlyphRun, brt_GetMemoryDC, brt_GetPixelsPerDip, brt_SetPixelsPerDip, brt_GetCurrentTransform, brt_SetCurrentTransform, brt_GetSize, brt_Resize, brt_GetTextAntialiasMode, 
    brt_SetTextAntialiasMode };

// ==== nối với GDI ====
typedef struct { i32 h, w, esc, ori, weight; u8 it, un, st, cs, out, clip, q, pf; u16 face[32]; } LogF;
M(gdi, CreateFontFromLOGFONT) { OUT(2); const LogF *l = P(LogF, 1); if (!l) return E_INVALIDARG; Coll *k = coll_sys(); u16 n[33] = { 0 }; memcpy(n, l->face, 64); Family *f = coll_find(k, n); if (!f || !f->n) { ob_put(k); return DW_NOFONT; } const Fnt d = fam_match(f, l->weight ? l->weight : 400, l->it ? 2 : 0); *out = font_new(k, f, &d); ob_put(k); return *out ? 0 : E_OUTOFMEMORY; }
static void to_logfont(LogF *l, const u16 *name, int weight, bool it) { memset(l, 0, sizeof *l); l->weight = weight; l->it = it; l->cs = 1; name_put(l->face, 32, name); }
M(gdi, ConvertFontToLOGFONT) { const FontO *f = P(FontO, 1); if (!f || !P(LogF, 2) || !P(u32, 3)) return E_INVALIDARG; to_logfont(P(LogF, 2), f->f->name, f->d.weight, f->d.italic); *P(u32, 3) = !f->c->own; return 0; }
M(gdi, ConvertFontFaceToLOGFONT) { const FaceO *f = P(FaceO, 1); if (!face_mine(P(void, 1)) || !P(LogF, 2)) return E_INVALIDARG; to_logfont(P(LogF, 2), f->v.family, f->sim & 1 ? 700 : f->v.weight, f->sim & 2 || f->v.italic); return 0; }
M(gdi, CreateFontFaceFromHdc) { OUT(2); LogF l = { 0 }; const u64 h = gdi("GetCurrentObject", 2, arg(c, 1), (u64)6); VFont v; if (!h || !gdi("GetObjectW", 3, h, (u64)sizeof l, (u64)&l) || !vfont_find(l.face, l.weight, l.it, false, &v)) return E_FAIL; GIVE(face_new(&v, (l.weight >= 600 && v.weight < 550 ? 1 : 0) | (l.it && !v.italic ? 2 : 0), NULL)); }
M(gdi, CreateBitmapRenderTarget) { OUT(4); if (U32(2) > 32767 || U32(3) > 32767) return E_INVALIDARG; BrtO *b = ob_new(sizeof *b, VT(brt, "IDWriteBitmapRenderTarget"), IID_Brt, 2, brt_fin); if (!b) return E_OUTOFMEMORY; b->ppd = 1; b->m[0] = b->m[3] = 1; if (!brt_make(b, I32(2), I32(3))) { ob_put(b); return E_OUTOFMEMORY; } *out = b; return 0; }
static const ApiFn vt_gdi[] = { o_QueryInterface, o_AddRef, o_Release, gdi_CreateFontFromLOGFONT, gdi_ConvertFontToLOGFONT, gdi_ConvertFontFaceToLOGFONT, gdi_CreateFontFaceFromHdc, gdi_CreateBitmapRenderTarget, gdi_CreateFontFromLOGFONT1, gdi_GetFontSignatureFace, gdi_GetFontSignature, gdi_GetMatchingFontsByLOGFONT };

// ==== tham số vẽ ====
typedef struct { Ob o; float gamma, con, ct, gcon; u32 geo, mode, fit; } ParO;
M(par, GetGamma) { return retf(c, P(ParO, 0)->gamma); }
M(par, GetEnhancedContrast) { return retf(c, P(ParO, 0)->con); }
M(par, GetClearTypeLevel) { return retf(c, P(ParO, 0)->ct); }
M(par, GetPixelGeometry) { return P(ParO, 0)->geo; }
M(par, GetRenderingMode) { const u32 m = P(ParO, 0)->mode; return m == 7 ? 5 : m; } // 7: đối xứng có thu nhỏ, chỉ bản 3 biết
M(par, GetRenderingMode1) { return P(ParO, 0)->mode; }
M(par, GetGrayscaleEnhancedContrast) { return retf(c, P(ParO, 0)->gcon); }
M(par, GetGridFitMode) { return P(ParO, 0)->fit; }
static const ApiFn vt_par[] = { o_QueryInterface, o_AddRef, o_Release, par_GetGamma, par_GetEnhancedContrast, par_GetClearTypeLevel, par_GetPixelGeometry, par_GetRenderingMode, par_GetGrayscaleEnhancedContrast, par_GetGridFitMode, par_GetRenderingMode1 };
static ParO *par_new(float g, float k, float gk, float ct, u32 geo, u32 mode, u32 fit) { ParO *p = ob_new(sizeof *p, VT(par, "IDWriteRenderingParams"), IID_Par, LEN(IID_Par), NULL); if (p) p->gamma = g, p->con = k, p->gcon = gk, p->ct = ct, p->geo = geo, p->mode = mode, p->fit = fit; return p; }

#include "nt_dwrite3.inc"

// ==== xưởng ====
M(fac, GetSystemFontCollection) { OUT(1); GIVE(coll_sys()); }
static u32 coll_file(Coll *k, FileO *f) { // thêm mọi mặt phông của một tệp vào bộ
    u32 t, z; const u32 r = file_load(f); if (r) return r; const int n = file_kind(f, &t, &z);
    for (int i = 0; i < n && i < 64; i++) { Fnt d = { 0 }; void *p = vfont_load(f->data, f->n, i); if (!p || !vfont_info(p, &d.v) || !d.v.family) continue; d.v.index = i; d.weight = d.v.weight; d.italic = d.v.italic; Family *m = fam_get(&k->fam, &k->n, d.v.family); if (m) d.file = com_addref(f), fam_add(m, &d); }
    return 0;
}
M(fac, CreateCustomFontCollection) { // (bộ nạp, khoá, cỡ khoá, ra)
    OUT(4); void *it = NULL; const u64 a[4] = { arg(c, 0), arg(c, 2), U32(3), (u64)&it }; if (!arg(c, 1)) return E_INVALIDARG; u32 r = com_call(P(void, 1), 3, 4, a); if (r >> 31 || !it) return r >> 31 ? r : E_FAIL;
    Coll *k = ob_new(sizeof *k, VT(col, "IDWriteFontCollection"), IID_Col, LEN(IID_Col), col_fin); if (!k) { com_release(it); return E_OUTOFMEMORY; } k->own = true;
    for (int i = 0; i < 4096; i++) { u32 more = 0; void *f = NULL; u64 q = (u64)&more; if (com_call(it, 3, 1, &q) >> 31 || !more) break; q = (u64)&f; if (com_call(it, 4, 1, &q) >> 31 || !f) break; if (*(u64 *)f == VT(fil, "IDWriteFontFile")) coll_file(k, f); com_release(f); }
    com_release(it); *out = k; return 0;
}
M(fac, RegisterFontCollectionLoader) { return arg(c, 1) ? 0 : E_INVALIDARG; } // bộ nạp luôn được đưa thẳng vào hàm dùng nó, nên không cần giữ
M(fac, UnregisterFontCollectionLoader) { return arg(c, 1) ? 0 : E_INVALIDARG; }
M(fac, RegisterFontFileLoader) { return arg(c, 1) ? 0 : E_INVALIDARG; }
M(fac, UnregisterFontFileLoader) { return arg(c, 1) ? 0 : E_INVALIDARG; }
M(fac, CreateFontFileReference) { OUT(3); if (!arg(c, 1)) return E_INVALIDARG; GIVE(file_new(P(void, 1), (u32)(u16len(P(u16, 1)) + 1) * 2, NULL)); }
M(fac, CreateCustomFontFileReference) { OUT(4); if (!arg(c, 1) || !arg(c, 3)) return E_INVALIDARG; GIVE(file_new(P(void, 1), U32(2), P(void, 3))); }
M(fac, CreateFontFace) { OUT(6); FileO *f = U32(2) && P(void *, 3) ? *P(FileO *, 3) : NULL; VFont v; if (!f || *(u64 *)f != VT(fil, "IDWriteFontFile")) return E_INVALIDARG; const u32 r = file_load(f); if (r) return r; void *p = vfont_load(f->data, f->n, (int)U32(4)); if (!p || !vfont_info(p, &v)) return DW_FILEFORMAT; v.index = (int)U32(4); GIVE(face_new(&v, I32(5) & 3, f)); }
M(fac, CreateRenderingParams) { OUT(1); GIVE(par_new(1.8f, .5f, .5f, 1, 1, 0, 0)); }
M(fac, CreateMonitorRenderingParams) { OUT(2); GIVE(par_new(1.8f, .5f, .5f, 1, 1, 0, 0)); }
M(fac, CreateCustomRenderingParams) { OUT(6); if (!(argf(c, 1) > 0)) return E_INVALIDARG; GIVE(par_new(argf(c, 1), argf(c, 2), argf(c, 2), argf(c, 3), U32(4), U32(5), 0)); }
M(fac, IDWriteFactory1_CreateCustomRenderingParams) { OUT(7); if (!(argf(c, 1) > 0)) return E_INVALIDARG; GIVE(par_new(argf(c, 1), argf(c, 2), argf(c, 3), argf(c, 4), U32(5), U32(6), 0)); }
M(fac, IDWriteFactory2_CreateCustomRenderingParams) { OUT(8); if (!(argf(c, 1) > 0)) return E_INVALIDARG; GIVE(par_new(argf(c, 1), argf(c, 2), argf(c, 3), argf(c, 4), U32(5), U32(6), U32(7))); }
M(fac, CreateTextFormat) { // (họ, bộ phông, đậm, kiểu, rộng, cỡ, ngôn ngữ, ra)
    OUT(8); const float size = argf(c, 6); if (!arg(c, 1) || !(size > 0)) return E_INVALIDARG; FmtO *f = ob_new(sizeof *f, VT(fmt, "IDWriteTextFormat"), IID_Fmt, LEN(IID_Fmt), fmt_fin); if (!f) return E_OUTOFMEMORY;
    name_put(f->f.name, 64, P(u16, 1)); if (P(u16, 7)) name_put(f->f.locale, 32, P(u16, 7)); f->f.coll = arg(c, 2) && *P(u64, 2) == VT(col, "IDWriteFontCollection") ? ob_keep(P(void, 2)) : NULL; f->f.weight = I32(3); f->f.style = I32(4); f->f.stretch = I32(5); f->f.size = size; f->f.tab = size * 4; f->f.lastwrap = 1; *out = f; return 0;
}
M(fac, CreateTypography) { OUT(1); GIVE(ob_new(sizeof(TypO), VT(typ, "IDWriteTypography"), IID_Typ, 1, NULL)); }
M(fac, GetGdiInterop) { OUT(1); GIVE(ob_new(sizeof(Ob), VT(gdi, "IDWriteGdiInterop"), IID_Gdi, LEN(IID_Gdi), NULL)); }
M(fac, CreateTextLayout) { OUT(6); if ((!arg(c, 1) && U32(2)) || !arg(c, 3) || argf(c, 4) < 0 || argf(c, 5) < 0 || U32(2) > 1u << 24) return E_INVALIDARG; GIVE(lay_new(P(u16, 1), U32(2), P(void, 3), argf(c, 4), argf(c, 5))); }
M(fac, CreateGdiCompatibleTextLayout) { OUT(9); if ((!arg(c, 1) && U32(2)) || !arg(c, 3) || U32(2) > 1u << 24) return E_INVALIDARG; Lay *l = lay_new(P(u16, 1), U32(2), P(void, 3), argf(c, 4), argf(c, 5)); if (l) l->gdi = true, l->ppd = argf(c, 6); GIVE(l); }
M(fac, CreateEllipsisTrimmingSign) { OUT(2); if (!arg(c, 1)) return E_INVALIDARG; InlO *o = ob_new(sizeof *o, VT(inl, "IDWriteInlineObject"), IID_Inl, 1, inl_fin); if (!o) return E_OUTOFMEMORY; o->l = lay_new(u"…", 1, P(void, 1), 1e6f, 1e6f); if (o->l) { Fm *f = &o->l->f; com_release(f->sign); f->sign = NULL; f->trim[0] = f->align = f->para = 0; f->wrap = 1; } *out = o; return 0; }
M(fac, CreateTextAnalyzer) { OUT(1); GIVE(ob_new(sizeof(Ob), VT(ana, "IDWriteTextAnalyzer"), IID_Ana, 2, NULL)); }
M(fac, CreateNumberSubstitution) { OUT(4); GIVE(ob_new(sizeof(Ob), VT(num, "IDWriteNumberSubstitution"), IID_Num, 1, NULL)); }
M(fac, CreateGlyphRunAnalysis) { OUT(8); return gra_make(P(Run, 1), P(float, 3), U32(4), false, argf(c, 6), argf(c, 7), argf(c, 2), out); } // (dải, ppd, ma trận, kiểu vẽ, kiểu đo, x, y, ra)
M(fac, IDWriteFactory2_CreateGlyphRunAnalysis) { OUT(9); return gra_make(P(Run, 1), P(float, 2), U32(3), U32(6) == 1, argf(c, 7), argf(c, 8), 1, out); } // (dải, ma trận, kiểu vẽ, kiểu đo, nắn, khử răng cưa, x, y, ra)
M(fac, IDWriteFactory3_CreateGlyphRunAnalysis) { OUT(9); return gra_make(P(Run, 1), P(float, 2), U32(3), U32(6) == 1, argf(c, 7), argf(c, 8), 1, out); }
M(fac, GetEudcFontCollection) { OUT(1); Coll *k = ob_new(sizeof *k, VT(col, "IDWriteFontCollection"), IID_Col, LEN(IID_Col), NULL); GIVE(k); }
typedef struct { TRange *r; u32 rn; u16 (*fam)[64]; u32 fn; Coll *k; float scale; } FbMap; // r: ký tự đầu và cuối
typedef struct { Ob o; FbMap *m; u32 n; } FbkO;                     // bảng ưu tiên của chương trình, và cả bộ dựng bảng; hết bảng thì tới phông hệ thống
static void fbk_fin(void *p) { FbkO *f = p; for (u32 i = 0; i < f->n; i++) free(f->m[i].r), free(f->m[i].fam), ob_put(f->m[i].k); free(f->m); }
static bool fb_covers(const FbMap *m, u32 ch) { for (u32 i = 0; i < m->rn; i++) if (ch >= m->r[i].pos && ch <= m->r[i].len) return true; return false; }
static FontO *fb_pick(const FbkO *fb, Coll *k, Family *f, int wg, int st, const u16 *t, u32 n, u32 *len, float *scale) { // phông cho đoạn đầu của t, *len ký tự
    u32 z, i = 0; Fnt d; *len = 0; *scale = 1; if (!n) return NULL;
    const u32 ch = utf16_at(t, n, 0, &z);
    if (f && f->n && (d = fam_match(f, wg, st), vfont_gid(d.v.face, ch))) goto have;
    for (u32 m = 0; m < fb->n; m++) if (fb_covers(&fb->m[m], ch)) for (u32 q = 0; q < fb->m[m].fn; q++) {
        Coll *w = fb->m[m].k ? fb->m[m].k : k; f = coll_find(w, fb->m[m].fam[q]); if (!f || !f->n) continue;
        d = fam_match(f, wg, st); if (vfont_gid(d.v.face, ch)) { k = w; *scale = fb->m[m].scale; goto have; }
    }
    void *b = vfont_borrow(ch); VFont v; i = z; Coll *sys = coll_sys(); FontO *o = NULL;
    if (b && vfont_info(b, &v) && (f = coll_find(sys, v.family))) { while (i < n) { const u32 q = utf16_at(t, n, i, &z); if (vfont_borrow(q) != b) break; i += z; } d = fam_match(f, wg, st); o = font_new(sys, f, &d); }
    ob_put(sys); *len = i; return o;
have:
    while (i < n) { const u32 q = utf16_at(t, n, i, &z); if (!vfont_gid(d.v.face, q) && !is_space(q) && !is_nl(q)) break; i += z; }
    *len = i; return font_new(k, f, &d);
}
static FontO *fb_map(const FbkO *fb, void *src, u32 pos, u32 n, void *coll, const u16 *name, int wg, int st, u32 *len, float *scale, u32 *err) {
    u16 *t = src_text(src, pos, n); if (!t) { *err = E_OUTOFMEMORY; return NULL; }
    Coll *k = coll && *(u64 *)coll == VT(col, "IDWriteFontCollection") ? ob_keep(coll) : coll_sys(); FontO *f = fb_pick(fb, k, name ? coll_find(k, name) : NULL, wg, st, t, n, len, scale);
    free(t); ob_put(k); *err = 0; return f;
}
M(fbk, MapCharacters) { // (nguồn, vị trí, dài, bộ, họ, đậm, kiểu, rộng, dài*, font**, scale*)
    u32 e; if (!arg(c, 1) || !P(u32, 9) || !P(void *, 10) || !P(float, 11)) return E_INVALIDARG; *P(void *, 10) = NULL; *P(u32, 9) = 0; *P(float, 11) = 1;
    FontO *f = fb_map(P(FbkO, 0), P(void, 1), U32(2), U32(3), P(void, 4), P(u16, 5), I32(6), I32(7), P(u32, 9), P(float, 11), &e); *P(void *, 10) = f; return e;
}
M(fbk, MapCharactersAxes) { // (nguồn, vị trí, dài, bộ, họ, trục, số trục, dài*, scale*, mặt phông**)
    u32 e; int w = 400, st = 0, wd = 5; if (!arg(c, 1) || !P(u32, 8) || !P(float, 9) || !P(void *, 10)) return E_INVALIDARG; *P(void *, 10) = NULL; *P(u32, 8) = 0; *P(float, 9) = 1; axes_read(P(Axis, 6), U32(7), &w, &st, &wd);
    FontO *f = fb_map(P(FbkO, 0), P(void, 1), U32(2), U32(3), P(void, 4), P(u16, 5), w, st, P(u32, 8), P(float, 9), &e); if (f) e = font_face3(f, P(void *, 10)); ob_put(f); return e;
}
static const ApiFn vt_fbk[] = { o_QueryInterface, o_AddRef, o_Release, fbk_MapCharacters, fbk_MapCharactersAxes };
static bool fbb_add(FbkO *f, const FbMap *m) { FbMap *p = realloc(f->m, (f->n + 1ull) * sizeof *p), *q; if (!p) return false; f->m = p; q = p + f->n; *q = *m; q->r = malloc((m->rn + 1ull) * sizeof *q->r); q->fam = malloc((m->fn + 1ull) * sizeof *q->fam); if (!q->r || !q->fam) { free(q->r); free(q->fam); return false; } memcpy(q->r, m->r, m->rn * sizeof *q->r); memcpy(q->fam, m->fam, m->fn * sizeof *q->fam); ob_keep(q->k); f->n++; return true; }
M(fbb, AddMapping) { // (khoảng, số, họ, số, bộ, ngôn ngữ, họ gốc, tỉ lệ): ngôn ngữ và họ gốc chưa được xét
    FbMap m = { P(TRange, 1), U32(2), NULL, U32(4), arg(c, 5) && *P(u64, 5) == VT(col, "IDWriteFontCollection") ? P(Coll, 5) : NULL, argf(c, 8) }; const u16 **s = P(const u16 *, 3); if (!m.r || !m.rn || !s || !m.fn || m.fn > 1024) return E_INVALIDARG;
    if (!(m.fam = calloc(m.fn, sizeof *m.fam))) return E_OUTOFMEMORY;
    for (u32 i = 0; i < m.fn; i++) if (s[i]) name_put(m.fam[i], 64, s[i]);
    const bool ok = fbb_add(P(FbkO, 0), &m); free(m.fam); return ok ? 0 : E_OUTOFMEMORY;
}
M(fbb, AddMappings) { const FbkO *o = P(FbkO, 1); if (!o || *P(u64, 1) != VT(fbk, "IDWriteFontFallback")) return E_INVALIDARG; for (u32 i = 0; i < o->n; i++) if (!fbb_add(P(FbkO, 0), &o->m[i])) return E_OUTOFMEMORY; return 0; }
static FbkO *fbk_new(void) { return ob_new(sizeof(FbkO), VT(fbk, "IDWriteFontFallback"), IID_Fbk, LEN(IID_Fbk), fbk_fin); }
M(fbb, CreateFontFallback) { OUT(1); const FbkO *b = P(FbkO, 0); FbkO *f = fbk_new(); for (u32 i = 0; f && i < b->n; i++) fbb_add(f, &b->m[i]); GIVE(f); }
static const ApiFn vt_fbb[] = { o_QueryInterface, o_AddRef, o_Release, fbb_AddMapping, fbb_AddMappings, fbb_CreateFontFallback };
M(fac, GetSystemFontFallback) { OUT(1); GIVE(fbk_new()); }
M(fac, CreateFontFallbackBuilder) { OUT(1); GIVE(ob_new(sizeof(FbkO), VT(fbb, "IDWriteFontFallbackBuilder"), IID_Fbb, 1, fbk_fin)); }
M(fac, TranslateColorGlyphRun) { if (P(void *, 8)) *P(void *, 8) = NULL; return 0x8898500Cu; } // DWRITE_E_NOCOLOR
M(fac, TranslateColorGlyphRun4) { if (P(void *, 9)) *P(void *, 9) = NULL; return 0x8898500Cu; }
static u32 origins(const Run *r, float x, float y, const float *m, float *o) { // gốc của từng hình chữ, y xuống
    if (!r || !o || !face_mine(r->face) || (r->n && !r->gi)) return E_INVALIDARG;
    const float dir = r->bidi & 1 ? -1.f : 1.f;
    for (u32 i = 0; i < r->n; i++) {
        const float w = r->adv ? r->adv[i] : face_adv(r->face, r->gi[i]) * em_of(r->face, r->em), ax = r->off ? r->off[i * 2] : 0, up = r->off ? r->off[i * 2 + 1] : 0;
        if (dir < 0) x -= w;
        const float px = x + dir * ax, py = y - up;
        o[i * 2] = m ? px * m[0] + py * m[2] + m[4] : px; o[i * 2 + 1] = m ? px * m[1] + py * m[3] + m[5] : py;
        if (dir > 0) x += w;
    }
    return 0;
}
M(fac, ComputeGlyphOriginsPlain) { const u64 p = arg(c, 2); float b[2]; memcpy(b, &p, 8); return origins(P(Run, 1), b[0], b[1], NULL, P(float, 3)); }
M(fac, ComputeGlyphOrigins) { const u64 p = arg(c, 3); float b[2]; memcpy(b, &p, 8); return origins(P(Run, 1), b[0], b[1], P(float, 4), P(float, 5)); }
static bool file_mine(const void *p) { return p && *(const u64 *)p == VT(fil, "IDWriteFontFile"); }
M(fac, CreateFontFaceReference) { OUT(4); if (!file_mine(P(void, 1))) return E_INVALIDARG; GIVE(ref_file(P(FileO, 1), U32(2), I32(3))); }
M(fac, CreateFontFaceReferenceAxes) { OUT(6); if (!file_mine(P(void, 1))) return E_INVALIDARG; GIVE(ref_file(P(FileO, 1), U32(2), I32(3))); }
M(fac, CreateFontFaceReferencePath) { OUT(5); if (!arg(c, 1)) return E_INVALIDARG; FileO *f = file_new(P(void, 1), (u32)(u16len(P(u16, 1)) + 1) * 2, NULL); if (!f) return E_OUTOFMEMORY; *out = ref_file(f, U32(3), I32(4)); com_release(f); return *out ? 0 : E_OUTOFMEMORY; }
M(fac, CreateFontResource) { OUT(3); if (!file_mine(P(void, 1))) return E_INVALIDARG; RefO *r = ref_file(P(FileO, 1), U32(2), 0); if (!r) return E_OUTOFMEMORY; const u32 e = ref_load(r); if (!e) *out = res_new(&r->i); ob_put(r); return e ? e : *out ? 0 : E_OUTOFMEMORY; }
static u32 sys_set(void **out) { Coll *k = coll_sys(); if (!k) return E_OUTOFMEMORY; *out = set_coll(k); ob_put(k); return *out ? 0 : E_OUTOFMEMORY; }
M(fac, GetSystemFontSet) { OUT(1); return sys_set(out); }
M(fac, GetSystemFontSet6) { OUT(2); return sys_set(out); }
M(fac, GetSystemFontCollection3) { OUT(2); GIVE(coll_sys()); } // (gồm phông tải được, ra, xem lại)
M(fac, GetSystemFontCollection6) { OUT(3); if (U32(2) > 1) return E_INVALIDARG; GIVE(coll_sys()); }
M(fac, CreateFontSetBuilder) { OUT(1); GIVE(ob_new(sizeof(SetO), VT(bld, "IDWriteFontSetBuilder"), IID_Bld, LEN(IID_Bld), set_fin)); }
M(fac, CreateFontCollectionFromFontSet) { return coll_set(P(void, 1), P(void *, 2)); }
M(fac, CreateFontCollectionFromFontSet6) { return coll_set(P(void, 1), P(void *, 3)); }
M(fac, GetFontDownloadQueue) { OUT(1); GIVE(ob_new(sizeof(Ob), VT(que, "IDWriteFontDownloadQueue"), IID_Que, 1, NULL)); }
M(fac, CreateInMemoryFontFileLoader) { OUT(1); static Guid ids[2]; ids[0] = IID_Ldr[0]; ids[1] = IID_Mem[0]; MemO *m = ob_new(sizeof *m, VT(mem, "IDWriteInMemoryFontFileLoader"), ids, 2, mem_fin); if (m) pthread_mutex_init(&m->mu, NULL); GIVE(m); }
M(fac, CreateHttpFontFileLoader) { if (P(void *, 3)) *P(void *, 3) = NULL; return E_NOTIMPL; }
M(fac, AnalyzeContainerType) { const u8 *p = P(u8, 1); return !p || U32(2) < 4 ? 0 : !memcmp(p, "wOFF", 4) ? 1 : !memcmp(p, "wOF2", 4) ? 2 : 0; }
M(fac, UnpackFontFile) { if (P(void *, 4)) *P(void *, 4) = NULL; return DW_FILEFORMAT; } // WOFF chưa đọc được
M(fac, CreateTextFormat6) { // (họ, bộ phông, trục, số trục, cỡ, ngôn ngữ, ra)
    OUT(7); const float size = argf(c, 5); if (!arg(c, 1) || !(size > 0)) return E_INVALIDARG; FmtO *f = ob_new(sizeof *f, VT(fmt, "IDWriteTextFormat"), IID_Fmt, LEN(IID_Fmt), fmt_fin); if (!f) return E_OUTOFMEMORY;
    name_put(f->f.name, 64, P(u16, 1)); if (P(u16, 6)) name_put(f->f.locale, 32, P(u16, 6)); f->f.coll = arg(c, 2) && *P(u64, 2) == VT(col, "IDWriteFontCollection") ? ob_keep(P(void, 2)) : NULL;
    f->f.weight = 400; f->f.stretch = 5; axes_read(P(Axis, 3), U32(4), &f->f.weight, &f->f.style, &f->f.stretch); f->f.size = size; f->f.tab = size * 4; f->f.lastwrap = 1; *out = f; return 0;
}
static const ApiFn vt_fac[] = { o_QueryInterface, o_AddRef, o_Release, fac_GetSystemFontCollection, fac_CreateCustomFontCollection, fac_RegisterFontCollectionLoader, fac_UnregisterFontCollectionLoader, fac_CreateFontFileReference, 
    fac_CreateCustomFontFileReference, fac_CreateFontFace, fac_CreateRenderingParams, fac_CreateMonitorRenderingParams, fac_CreateCustomRenderingParams, fac_RegisterFontFileLoader, fac_UnregisterFontFileLoader, 
    fac_CreateTextFormat, fac_CreateTypography, fac_GetGdiInterop, fac_CreateTextLayout, fac_CreateGdiCompatibleTextLayout, fac_CreateEllipsisTrimmingSign, fac_CreateTextAnalyzer, fac_CreateNumberSubstitution, 
    fac_CreateGlyphRunAnalysis, fac_GetEudcFontCollection, fac_IDWriteFactory1_CreateCustomRenderingParams, fac_GetSystemFontFallback, fac_CreateFontFallbackBuilder, fac_TranslateColorGlyphRun, fac_IDWriteFactory2_CreateCustomRenderingParams, 
    fac_IDWriteFactory2_CreateGlyphRunAnalysis, fac_IDWriteFactory3_CreateGlyphRunAnalysis, fac_IDWriteFactory2_CreateCustomRenderingParams, fac_CreateFontFaceReference, fac_CreateFontFaceReferencePath, 
    fac_GetSystemFontSet, fac_CreateFontSetBuilder, fac_CreateFontCollectionFromFontSet, fac_GetSystemFontCollection3, fac_GetFontDownloadQueue, fac_TranslateColorGlyphRun4, fac_ComputeGlyphOriginsPlain, fac_ComputeGlyphOrigins, 
    fac_CreateFontSetBuilder, fac_CreateInMemoryFontFileLoader, fac_CreateHttpFontFileLoader, fac_AnalyzeContainerType, fac_UnpackFontFile, fac_CreateFontFaceReferenceAxes, fac_CreateFontResource, fac_GetSystemFontSet6, 
    fac_GetSystemFontCollection6, fac_CreateFontCollectionFromFontSet6, fac_CreateFontSetBuilder, fac_CreateTextFormat6, fac_GetSystemFontSet6, fac_GetSystemFontCollection6 };
M(dll, DWriteCreateFactory) { // (kiểu, iid, ra)
    static Ob *shared; static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER; if (!P(void *, 2)) return E_INVALIDARG;
    pthread_mutex_lock(&mu); Ob *o = !U32(0) && shared ? ob_keep(shared) : ob_new(sizeof *o, VT(fac, "IDWriteFactory"), IID_Fac, LEN(IID_Fac), NULL); if (o && !U32(0) && !shared) shared = ob_keep(o); pthread_mutex_unlock(&mu);
    if (!o) return E_OUTOFMEMORY;
    const u32 r = ob_qi(o, P(Guid, 1), P(void *, 2)); ob_put(o); return r;
}

// ==== fontsub.dll: gói phông để nhúng vào tài liệu ====
// Gói trả về là cả phông (mọi hình chữ được giữ), vẫn đúng định dạng và đúng hợp đồng: người gọi chỉ được lợi về cỡ khi có cắt bớt.
enum { FS_GENERIC = 1000, FS_MEM = 1005, FS_FORMAT = 1086 };
static u64 pack_font(Cpu *c, const u8 *src, u32 n, u64 **out, u32 *cap, u32 *wrote, u64 alloc) {
    if (!src || n < 12 || !out || !cap || !wrote) return FS_GENERIC;
    const u32 tag = (u32)src[0] << 24 | (u32)src[1] << 16 | (u32)src[2] << 8 | src[3];
    if (tag != 0x00010000 && tag != 0x74727565 && tag != 0x4F54544F) return FS_FORMAT; // bộ sưu tập TTC phải tách từng phông trước
    if (*cap < n || !*out) {
        if (!alloc) return FS_MEM;
        u64 want = n, p = guest_call(c, alloc, 1, &want);
        if (!p) return FS_MEM;
        *out = (u64 *)p; *cap = n;
    }
    memcpy(*out, src, n); *wrote = n;
    return 0;
}
static u64 dll_CreateFontPackage(Cpu *c) { return pack_font(c, P(u8, 0), U32(1), P(u64 *, 2), P(u32, 3), P(u32, 4), arg(c, 13)); }
static u64 dll_MergeFontPackage(Cpu *c) { return pack_font(c, P(u8, 2), U32(3), P(u64 *, 4), P(u32, 5), P(u32, 6), arg(c, 8)); } // gói mới đã đủ mọi hình chữ nên thay luôn bản cũ

const Api api_dwrite[] = { { "dwrite", "DWriteCreateFactory", dll_DWriteCreateFactory, NULL }, { "fontsub", "CreateFontPackage", dll_CreateFontPackage, NULL }, { "fontsub", "MergeFontPackage", dll_MergeFontPackage, NULL }, { NULL, NULL, NULL, NULL } };
