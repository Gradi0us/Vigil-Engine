// DirectWrite 3 (IDWriteFactory3 đến 7): tập phông, tham chiếu mặt phông, bộ dựng tập, tài nguyên phông, trục phông. Nằm trong nt_dwrite.c.
// Phông biến thể được dùng ở dạng mặc định của tệp: năm trục cổ điển chỉ là cách nói khác của đậm, rộng, nghiêng.
static const Guid IID_Lst[] = { { 0xda20d8ef, 0x812a, 0x4c43, { 0x98, 0x02, 0x62, 0xec, 0x4a, 0xbd, 0x7a, 0xde } }, { 0xc0763a34, 0x77af, 0x445a, { 0xb7, 0x35, 0x08, 0xc3, 0x7b, 0x0a, 0x5b, 0xf5 } } };
static const Guid IID_Ref[] = { { 0x5e7fa7ca, 0xdde3, 0x424c, { 0x89, 0xf0, 0x9f, 0xcd, 0x6f, 0xed, 0x58, 0xcd } }, { 0xc081fe77, 0x2fd1, 0x41ac, { 0xa5, 0xa3, 0x34, 0x98, 0x3c, 0x4b, 0xa6, 0x1a } } };
static const Guid IID_Set[] = { { 0x53585141, 0xd9f8, 0x4095, { 0x83, 0x21, 0xd7, 0x3c, 0xf6, 0xbd, 0x11, 0x6b } }, { 0x7e9fda85, 0x6c92, 0x4053, { 0xbc, 0x47, 0x7a, 0xe3, 0x53, 0x0d, 0xb4, 0xd3 } }, { 0xdc7ead19, 0xe54c, 0x43af, { 0xb2, 0xda, 0x4e, 0x2b, 0x79, 0xba, 0x3f, 0x7f } } };
static const Guid IID_Bld[] = { { 0x2f642afe, 0x9c68, 0x4f40, { 0xb8, 0xbe, 0x45, 0x74, 0x01, 0xaf, 0xcb, 0x3d } }, { 0x3ff7715f, 0x3cdc, 0x4dc6, { 0x9b, 0x72, 0xec, 0x56, 0x21, 0xdc, 0xca, 0xfd } }, { 0xee5ba612, 0xb131, 0x463c, { 0x8f, 0x4f, 0x31, 0x89, 0xb9, 0x40, 0x1e, 0x45 } } };
static const Guid IID_Res[] = { { 0x1f803a76, 0x6871, 0x48e8, { 0x98, 0x7f, 0xb9, 0x75, 0x55, 0x1c, 0x50, 0xf2 } } };
static const Guid IID_Stl[] = { { 0xcfee3140, 0x1257, 0x47ca, { 0x8b, 0x85, 0x31, 0xbf, 0xcf, 0x3f, 0x2d, 0x0e } } };
static const Guid IID_Mem[] = { { 0xdc102f47, 0xa12d, 0x4b1c, { 0x82, 0x2d, 0x9e, 0x11, 0x7e, 0x33, 0x04, 0x3f } } };
static const Guid IID_Que[] = { { 0xb71e6052, 0x5aea, 0x4fa3, { 0x83, 0x2e, 0xf6, 0x0d, 0x43, 0x1f, 0x7e, 0x91 } } };
static const Guid IID_Fbb[] = { { 0xfd882d06, 0x8aba, 0x4fb8, { 0xb8, 0x49, 0x8b, 0xe8, 0xb7, 0x3e, 0x14, 0xde } } };
typedef struct { u32 tag; float v; } Axis;
typedef struct { u32 tag; float lo, hi; } AxisR;
typedef struct { u32 id; const u16 *value, *locale; } Prop;
typedef struct { Fnt d; u16 fam[64]; } SetI;                        // d.file là một tham chiếu riêng của tập
typedef struct { Ob o; SetI *it; u32 n; } SetO;                     // tập phông, và cả bộ dựng tập
typedef struct { Ob o; SetI i; u32 index; bool ok; } RefO;          // ok: đã đọc được phông; chưa đọc được thì chỉ có tệp và số thứ tự
typedef struct { Ob o; u16 (*s)[128]; u32 n; } StlO;
typedef struct { Ob o; SetI i; } ResO;
#define TAG4(a, b, c, d) ((u32)(a) | (u32)(b) << 8 | (u32)(c) << 16 | (u32)(d) << 24)
enum { AX_WGHT = TAG4('w', 'g', 'h', 't'), AX_WDTH = TAG4('w', 'd', 't', 'h'), AX_ITAL = TAG4('i', 't', 'a', 'l'), AX_SLNT = TAG4('s', 'l', 'n', 't') };
static const float widths[10] = { 100, 50, 62.5f, 75, 87.5f, 100, 112.5f, 125, 150, 200 };

// ==== trục phông ====
static void axes_read(const Axis *a, u32 n, int *weight, int *style, int *stretch) {
    for (u32 i = 0; a && i < n; i++) {
        if (a[i].tag == AX_WGHT) *weight = (int)a[i].v;
        else if (a[i].tag == AX_ITAL && a[i].v > 0) *style = 2;
        else if (a[i].tag == AX_SLNT && a[i].v != 0 && !*style) *style = 1;
        else if (a[i].tag == AX_WDTH) { int best = 5; for (int k = 1; k < 10; k++) if (fabsf(widths[k] - a[i].v) < fabsf(widths[best] - a[i].v)) best = k; *stretch = best; }
    }
}
static void axes_make(int weight, int style, int stretch, Axis o[4]) { o[0] = (Axis){ AX_WGHT, (float)weight }; o[1] = (Axis){ AX_WDTH, widths[stretch > 0 && stretch < 10 ? stretch : 5] }; o[2] = (Axis){ AX_ITAL, style == 2 }; o[3] = (Axis){ AX_SLNT, style == 1 ? -20.f : 0 }; }
static int style_of(const Fnt *d) { return d->italic ? d->sim & 2 ? 1 : 2 : 0; }
static u32 axes_give(const Fnt *d, Axis *o, u32 cap) { if (!o) return E_INVALIDARG; if (cap < 4) return SMALLBUF; axes_make(d->weight, style_of(d), 5, o); return 0; }

// ==== đọc bảng OS/2 ====
static const u8 *os2_of(void *face, u32 need) { u32 n = 0; const u8 *p = vfont_table(face, 0x4f532f32, &n); return p && n >= need ? p : NULL; }
static void panose_of(void *face, u8 *o) { const u8 *p = os2_of(face, 42); if (!o) return; if (p) memcpy(o, p + 32, 10); else memset(o, 0, 10); }
static u32 be32(const u8 *p) { return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3]; }
static u32 fontsig_of(void *face, u32 o[6]) { const u8 *p = os2_of(face, 86); if (!o) return E_INVALIDARG; memset(o, 0, 24); if (!p) return 0; for (int i = 0; i < 4; i++) o[i] = be32(p + 42 + i * 4); o[4] = be32(p + 78); o[5] = be32(p + 82); return 0; }

// ==== tên và thuộc tính ====
static bool info_text(const u16 *fam, const Fnt *d, u32 id, u16 t[128]) { // DWRITE_INFORMATIONAL_STRING_ID
    size_t n = u16len(fam); if (n > 63) n = 63;
    memcpy(t, fam, n * 2); t[n] = 0;
    if (id == 12 || id == 10) return true;
    if (id == 11 || id == 13) { const u16 *s = style_name(d); memcpy(t, s, (u16len(s) + 1) * 2); return true; }
    if (id != 14 && id != 15 && id != 17) return false;
    t[n++] = id == 17 ? '-' : ' '; for (const u16 *s = style_name(d); *s; ) t[n++] = *s++;
    t[n] = 0; return true;
}
static u32 info_give(const u16 *fam, const Fnt *d, u32 id, void **out, u32 *has) { u16 t[128]; if (!out || !has) return E_INVALIDARG; *out = NULL; *has = 0; if (info_text(fam, d, id, t)) { if (!(*out = str_new(t))) return E_OUTOFMEMORY; *has = 1; } return 0; }
static bool prop_text(const SetI *i, u32 id, u16 t[128]) { // DWRITE_FONT_PROPERTY_ID
    static const u8 info[14] = { 0, 10, 10, 11, 14, 12, 17, 0, 0, 0, 0, 0, 0, 11 }; char a[16];
    if (id > 13) return false;
    if (info[id]) return info_text(i->fam, &i->d, info[id], t);
    if (id < 10) return false;
    snprintf(a, sizeof a, "%d", id == 10 ? i->d.weight : id == 11 ? 5 : style_of(&i->d)); a2w(a, -1, t, 128); return true;
}
static bool prop_is(const SetI *i, const Prop *p) { u16 t[128]; return p->value && prop_text(i, p->id, t) && same(t, p->value); }

// ==== danh sách chuỗi ====
static void stl_fin(void *p) { free(((StlO *)p)->s); }
M(stl, GetCount) { return P(StlO, 0)->n; }
M(stl, GetLocaleNameLength) { if (!P(u32, 2)) return E_INVALIDARG; const bool ok = U32(1) < P(StlO, 0)->n; *P(u32, 2) = ok ? 5 : ~0u; return ok ? 0 : E_FAIL; }
M(stl, GetLocaleName) { return U32(1) < P(StlO, 0)->n ? text_give(u"en-us", P(u16, 2), U32(3)) : E_FAIL; }
M(stl, GetStringLength) { StlO *l = P(StlO, 0); if (!P(u32, 2)) return E_INVALIDARG; const bool ok = U32(1) < l->n; *P(u32, 2) = ok ? (u32)u16len(l->s[U32(1)]) : ~0u; return ok ? 0 : E_FAIL; }
M(stl, GetString) { StlO *l = P(StlO, 0); return U32(1) < l->n ? text_give(l->s[U32(1)], P(u16, 2), U32(3)) : E_FAIL; }
static const ApiFn vt_stl[] = { o_QueryInterface, o_AddRef, o_Release, stl_GetCount, stl_GetLocaleNameLength, stl_GetLocaleName, stl_GetStringLength, stl_GetString };

// ==== tham chiếu mặt phông ====
static void ref_fin(void *p) { com_release(((RefO *)p)->i.d.file); }
static void face_named(FaceO *f, const SetI *i) { if (f) f->italic = i->d.italic, f->weight = i->d.weight, memcpy(f->fam, i->fam, sizeof f->fam); }
static FaceO *seti_face(const SetI *i, int sim) { FaceO *f = face_new(&i->d.v, sim, i->d.file); face_named(f, i); return f; }
static u32 ref_load(RefO *r) { // tệp chỉ được đọc khi cần, như Windows: tham chiếu tới tệp chưa có vẫn tạo được
    if (r->ok) return 0;
    const u32 e = file_load(r->i.d.file); if (e) return e;
    FileO *f = r->i.d.file; void *p = vfont_load(f->data, f->n, (int)r->index); Fnt *d = &r->i.d;
    if (!p || !vfont_info(p, &d->v)) return DW_FILEFORMAT;
    d->v.index = (int)r->index; d->weight = d->sim & 1 && d->v.weight < 550 ? 700 : d->v.weight; d->italic = d->v.italic || d->sim & 2;
    if (d->v.family) name_put(r->i.fam, 64, d->v.family);
    r->ok = true; return 0;
}
M(ref, CreateFontFaceWithSimulations) { OUT(2); RefO *r = P(RefO, 0); const u32 e = ref_load(r); if (e) return e; GIVE(seti_face(&r->i, I32(1) & 3)); }
M(ref, CreateFontFace) { OUT(1); RefO *r = P(RefO, 0); const u32 e = ref_load(r); if (e) return e; GIVE(seti_face(&r->i, r->i.d.sim)); }
static void *fnt_file(const Fnt *d) { // tệp của một phông, kèm một tham chiếu
    if (d->file || !d->v.path) return com_addref(d->file);
    char win[2048]; u16 w[2048]; path_win(d->v.path, win, sizeof win); const size_t n = a2w(win, -1, w, 2048); return file_new(w, (u32)(n + 1) * 2, NULL);
}
static bool file_same(const FileO *a, const FileO *b) { return a == b || (a && b && a->loader == b->loader && a->key_n == b->key_n && !memcmp(a->key, b->key, a->key_n)); }
static bool ref_same(const RefO *a, const RefO *b) { if (!b || a->index != b->index || a->i.d.sim != b->i.d.sim) return false; FileO *x = fnt_file(&a->i.d), *y = fnt_file(&b->i.d); const bool r = file_same(x, y); com_release(x); com_release(y); return r; }
M(ref, Equals) { return ref_same(P(RefO, 0), P(RefO, 1)); }
M(ref, GetFontFaceIndex) { return P(RefO, 0)->index; }
M(ref, GetSimulations) { return (u32)P(RefO, 0)->i.d.sim; }
M(ref, GetFontFile) { OUT(1); GIVE(fnt_file(&P(RefO, 0)->i.d)); }
M(ref, GetFileSize) { FileO *f = fnt_file(&P(RefO, 0)->i.d); u64 n = 0; if (f && !file_load(f)) n = f->n; com_release(f); return n; }
M(ref, GetFileTime) { if (!P(u64, 1)) return E_INVALIDARG; *P(u64, 1) = 0; FileO *f = fnt_file(&P(RefO, 0)->i.d); struct stat st; char win[2048], host[4096]; u32 r = DW_FILENOTFOUND; if (f && !f->loader) { w2a((const u16 *)(const void *)f->key, -1, win, sizeof win); path_host(win, host, sizeof host); if (!stat(host, &st)) *P(u64, 1) = ((u64)st.st_mtim.tv_sec + 11644473600u) * 10000000u + (u64)st.st_mtim.tv_nsec / 100, r = 0; } else if (f) r = 0; com_release(f); return r; }
M(ref, GetLocality) { return 3; } // DWRITE_LOCALITY_LOCAL
M(ref, Enqueue) { return 0; } // mọi phông đã ở trong máy
M(ref, GetFontAxisValueCount) { return 4; }
M(ref, GetFontAxisValues) { RefO *r = P(RefO, 0); const u32 e = ref_load(r); return e ? e : axes_give(&r->i.d, P(Axis, 1), U32(2)); }
static const ApiFn vt_ref[] = { o_QueryInterface, o_AddRef, o_Release, ref_CreateFontFace, ref_CreateFontFaceWithSimulations, ref_Equals, ref_GetFontFaceIndex, ref_GetSimulations, ref_GetFontFile, ref_GetFileSize, ref_GetFileSize, ref_GetFileTime, ref_GetLocality, ref_Enqueue, ref_Enqueue, ref_Enqueue, ref_Enqueue, 
    ref_CreateFontFace, ref_GetFontAxisValueCount, ref_GetFontAxisValues };
static RefO *ref_new(const Fnt *d, const u16 *fam) { RefO *r = ob_new(sizeof *r, VT(ref, "IDWriteFontFaceReference"), IID_Ref, LEN(IID_Ref), ref_fin); if (r) { r->i.d = *d; com_addref(r->i.d.file); name_put(r->i.fam, 64, fam); r->index = (u32)d->v.index; r->ok = true; } return r; }
static RefO *ref_file(FileO *f, u32 index, int sim) { RefO *r = ob_new(sizeof *r, VT(ref, "IDWriteFontFaceReference"), IID_Ref, LEN(IID_Ref), ref_fin); if (r) r->i.d.file = com_addref(f), r->i.d.sim = sim & 3, r->index = index; return r; }
static bool ref_mine(const void *p) { return p && *(const u64 *)p == VT(ref, "IDWriteFontFaceReference"); }

// ==== tài nguyên phông ====
static void res_fin(void *p) { com_release(((ResO *)p)->i.d.file); }
static void *res_new(const SetI *i);
M(res, GetFontFile) { OUT(1); GIVE(fnt_file(&P(ResO, 0)->i.d)); }
M(res, GetFontFaceIndex) { return (u32)P(ResO, 0)->i.d.v.index; }
M(res, GetFontAxisCount) { return 4; }
M(res, GetDefaultFontAxisValues) { return axes_give(&P(ResO, 0)->i.d, P(Axis, 1), U32(2)); }
static u32 ranges_give(const Fnt *d, AxisR *o, u32 cap, u32 *real) { Axis a[4]; if (real) *real = 4; if (cap < 4) return SMALLBUF; if (!o) return E_INVALIDARG; axes_make(d->weight, style_of(d), 5, a); for (int i = 0; i < 4; i++) o[i] = (AxisR){ a[i].tag, a[i].v, a[i].v }; return 0; }
M(res, GetFontAxisRanges) { return ranges_give(&P(ResO, 0)->i.d, P(AxisR, 1), U32(2), NULL); }
M(res, GetFontAxisAttributes) { return 0; }
M(res, GetAxisNames) { static const char *const nm[4] = { "Weight", "Width", "Italic", "Slant" }; u16 t[16]; OUT(2); if (U32(1) > 3) return E_INVALIDARG; a2w(nm[U32(1)], -1, t, 16); GIVE(str_new(t)); }
M(res, GetAxisValueNameCount) { return 0; }
M(res, GetAxisValueNames) { if (P(void *, 4)) *P(void *, 4) = NULL; return E_INVALIDARG; }
M(res, HasVariations) { return 0; }
static void sim_apply(SetI *i, int sim) { i->d.sim = sim & 3; if (sim & 1 && i->d.v.weight < 550) i->d.weight = 700; if (sim & 2) i->d.italic = true; }
M(res, CreateFontFace) { OUT(4); SetI i = P(ResO, 0)->i; sim_apply(&i, I32(1)); GIVE(seti_face(&i, i.d.sim)); }
M(res, CreateFontFaceReference) { OUT(4); SetI i = P(ResO, 0)->i; sim_apply(&i, I32(1)); GIVE(ref_new(&i.d, i.fam)); }
static const ApiFn vt_res[] = { o_QueryInterface, o_AddRef, o_Release, res_GetFontFile, res_GetFontFaceIndex, res_GetFontAxisCount, res_GetDefaultFontAxisValues, res_GetFontAxisRanges, res_GetFontAxisAttributes, res_GetAxisNames, res_GetAxisValueNameCount, res_GetAxisValueNames, res_HasVariations, 
    res_CreateFontFace, res_CreateFontFaceReference };
static void *res_new(const SetI *i) { ResO *r = ob_new(sizeof *r, VT(res, "IDWriteFontResource"), IID_Res, 1, res_fin); if (r) { r->i = *i; com_addref(r->i.d.file); if (r->i.d.sim) r->i.d.sim = 0, r->i.d.weight = r->i.d.v.weight, r->i.d.italic = r->i.d.v.italic; } return r; }

// ==== tập phông ====
static void set_fin(void *p) { SetO *s = p; for (u32 i = 0; i < s->n; i++) com_release(s->it[i].d.file); free(s->it); }
static bool set_add(SetO *s, const Fnt *d, const u16 *fam) { SetI *p = s->n & 31 ? s->it : realloc(s->it, (s->n + 32ull) * sizeof *p); if (!p) return false; s->it = p; p += s->n++; p->d = *d; com_addref(d->file); name_put(p->fam, 64, fam); return true; }
static SetO *set_new(void);
static bool set_mine(const void *p);
static SetO *set_coll(const Coll *k) { SetO *s = set_new(); for (int i = 0; s && i < k->n; i++) for (int j = 0; j < k->fam[i].n; j++) set_add(s, &k->fam[i].f[j], k->fam[i].name); return s; }
static SetO *set_family(const Family *f) { SetO *s = set_new(); for (int j = 0; s && j < f->n; j++) set_add(s, &f->f[j], f->name); return s; }
#define SETI(k) const SetO *s = P(SetO, 0); if (U32(k) >= s->n) return E_INVALIDARG; const SetI *it = &s->it[U32(k)]
M(set, GetFontCount) { return P(SetO, 0)->n; }
M(set, GetFontFaceReference) { OUT(2); SETI(1); GIVE(ref_new(&it->d, it->fam)); }
static u32 set_find(const SetO *s, void *face, int sim, u32 *at, u32 *has) { if (!at || !has) return E_INVALIDARG; *at = ~0u; *has = 0; for (u32 i = 0; i < s->n && !*has; i++) if (s->it[i].d.v.face == face && s->it[i].d.sim == sim) *at = i, *has = 1; return 0; }
M(set, FindFontFaceReference) {
    const SetO *s = P(SetO, 0); if (!ref_mine(P(void, 1)) || !P(u32, 2) || !P(u32, 3)) return E_INVALIDARG; *P(u32, 2) = ~0u; *P(u32, 3) = 0;
    for (u32 i = 0; i < s->n; i++) { RefO *r = ref_new(&s->it[i].d, s->it[i].fam); const bool y = r && ref_same(r, P(RefO, 1)); ob_put(r); if (y) { *P(u32, 2) = i; *P(u32, 3) = 1; break; } }
    return 0;
}
M(set, FindFontFace) { if (!face_mine(P(void, 1))) return E_INVALIDARG; return set_find(P(SetO, 0), P(FaceO, 1)->v.face, P(FaceO, 1)->sim, P(u32, 2), P(u32, 3)); }
static int text_cmp(const void *a, const void *b) { const u16 *x = a, *y = b; while (*x && *x == *y) x++, y++; return (int)*x - (int)*y; }
static u32 set_values(const SetO *s, u32 id, void **out) { // các giá trị khác nhau, đã xếp
    if (!out) return E_INVALIDARG;
    *out = NULL; if (id < 1 || id > 13) return E_INVALIDARG;
    StlO *l = ob_new(sizeof *l, VT(stl, "IDWriteStringList"), IID_Stl, 1, stl_fin); if (!l || !(l->s = calloc(s->n + 1ull, sizeof *l->s))) { ob_put(l); return E_OUTOFMEMORY; }
    for (u32 i = 0; i < s->n; i++) l->n += prop_text(&s->it[i], id, l->s[l->n]);
    qsort(l->s, l->n, sizeof *l->s, text_cmp); u32 n = 0; for (u32 i = 0; i < l->n; i++) if (!n || text_cmp(l->s[n - 1], l->s[i])) { if (n != i) memcpy(l->s[n], l->s[i], sizeof *l->s); n++; }
    l->n = n; *out = l; return 0;
}
M(set, GetPropertyValues) { return set_values(P(SetO, 0), U32(1), P(void *, 2)); }
M(set, GetPropertyValuesLocale) { return set_values(P(SetO, 0), U32(1), P(void *, 3)); } // chỉ có một ngôn ngữ
M(set, GetPropertyValuesAt) { OUT(4); u16 t[128]; SETI(1); if (!P(u32, 3)) return E_INVALIDARG; *P(u32, 3) = 0; if (!prop_text(it, U32(2), t)) return 0; *P(u32, 3) = 1; GIVE(str_new(t)); }
M(set, GetPropertyOccurrenceCount) { const SetO *s = P(SetO, 0); u32 n = 0; if (!P(Prop, 1) || !P(u32, 2)) return E_INVALIDARG; for (u32 i = 0; i < s->n; i++) n += prop_is(&s->it[i], P(Prop, 1)); *P(u32, 2) = n; return 0; }
static int near_of(const Fnt *d, int weight, int style) { const int st = style_of(d); return abs(d->weight - weight) + ((weight >= 500) != (d->weight >= 500) ? 300 : 0) + ((st != 0) != (style != 0) ? 2000 : st != style ? 100 : 0); }
static SetO *set_near(const SetO *s, const Prop *p, int weight, int style) { // phông có thuộc tính p, gần nhất đứng trước
    SetO *o = set_new(); for (u32 i = 0; o && i < s->n; i++) if (prop_is(&s->it[i], p)) set_add(o, &s->it[i].d, s->it[i].fam);
    for (u32 i = 1; o && i < o->n; i++) for (u32 j = i; j && near_of(&o->it[j].d, weight, style) < near_of(&o->it[j - 1].d, weight, style); j--) { const SetI t = o->it[j]; o->it[j] = o->it[j - 1]; o->it[j - 1] = t; }
    return o;
}
M(set, GetMatchingFontsByFamily) { OUT(5); if (!arg(c, 1)) return E_INVALIDARG; const Prop p = { 1, P(u16, 1), NULL }; GIVE(set_near(P(SetO, 0), &p, I32(2), I32(4))); }
M(set, GetMatchingFontsByAxis) { OUT(4); int w = 400, st = 0, wd = 5; if (!P(Prop, 1)) return E_INVALIDARG; axes_read(P(Axis, 2), U32(3), &w, &st, &wd); GIVE(set_near(P(SetO, 0), P(Prop, 1), w, st)); }
static bool props_fit(const SetI *i, const Prop *p, u32 n, bool any) { bool all = true, one = !n; for (u32 k = 0; k < n; k++) { const bool y = prop_is(i, &p[k]); all &= y; one |= y; } return any ? one : all; }
static bool axes_fit(const SetI *i, const AxisR *r, u32 n, bool any) { Axis a[4]; bool all = true, one = !n; axes_make(i->d.weight, style_of(&i->d), 5, a); for (u32 k = 0; k < n; k++) { bool y = false; for (int j = 0; j < 4; j++) y |= a[j].tag == r[k].tag && a[j].v >= r[k].lo && a[j].v <= r[k].hi; all &= y; one |= y; } return any ? one : all; }
static u32 set_filter(const SetO *s, const void *p, u32 n, bool any, bool axes, void **out) { if (!out) return E_INVALIDARG; *out = NULL; if (!p && n) return E_INVALIDARG; SetO *o = set_new(); for (u32 i = 0; o && i < s->n; i++) if (axes ? axes_fit(&s->it[i], p, n, any) : props_fit(&s->it[i], p, n, any)) set_add(o, &s->it[i].d, s->it[i].fam); GIVE(o); }
static u32 set_which(const SetO *s, const void *p, u32 n, bool any, bool axes, u32 *o, u32 cap, u32 *real) { u32 k = 0; if (!real || (!p && n) || (!o && cap)) return E_INVALIDARG; for (u32 i = 0; i < s->n; i++) if (axes ? axes_fit(&s->it[i], p, n, any) : props_fit(&s->it[i], p, n, any)) { if (k < cap) o[k] = i; k++; } *real = k; return k > cap ? SMALLBUF : 0; }
M(set, GetMatchingFonts) { return set_filter(P(SetO, 0), P(void, 1), U32(2), false, false, P(void *, 3)); }
M(set, GetFirstFontResources) { OUT(1); const SetO *s = P(SetO, 0); SetO *o = set_new(); for (u32 i = 0; o && i < s->n; i++) { bool dup = false; for (u32 k = 0; k < o->n; k++) dup |= o->it[k].d.v.face == s->it[i].d.v.face; if (!dup) set_add(o, &s->it[i].d, s->it[i].fam); } GIVE(o); }
M(set, GetFilteredFontsAt) { OUT(3); const SetO *s = P(SetO, 0); if (!P(u32, 1) && U32(2)) return E_INVALIDARG; for (u32 i = 0; i < U32(2); i++) if (P(u32, 1)[i] >= s->n) return E_INVALIDARG; SetO *o = set_new(); for (u32 i = 0; o && i < U32(2); i++) { const SetI *q = &s->it[P(u32, 1)[i]]; set_add(o, &q->d, q->fam); } GIVE(o); }
M(set, GetFilteredFontsAxes) { return set_filter(P(SetO, 0), P(void, 1), U32(2), U32(3) != 0, true, P(void *, 4)); }
M(set, GetFilteredFontsProps) { return set_filter(P(SetO, 0), P(void, 1), U32(2), U32(3) != 0, false, P(void *, 4)); }
M(set, GetFilteredFontIndicesAxes) { return set_which(P(SetO, 0), P(void, 1), U32(2), U32(3) != 0, true, P(u32, 4), U32(5), P(u32, 6)); }
M(set, GetFilteredFontIndicesProps) { return set_which(P(SetO, 0), P(void, 1), U32(2), U32(3) != 0, false, P(u32, 4), U32(5), P(u32, 6)); }
M(set, GetFontAxisRangesAt) { SETI(1); return ranges_give(&it->d, P(AxisR, 2), U32(3), P(u32, 4)); }
M(set, GetFontAxisRanges) { // khoảng chung của cả tập
    const SetO *s = P(SetO, 0); AxisR *o = P(AxisR, 1), t[4]; if (P(u32, 3)) *P(u32, 3) = s->n ? 4 : 0;
    if (!s->n) return 0;
    if (U32(2) < 4) return SMALLBUF;
    if (!o) return E_INVALIDARG;
    for (u32 i = 0; i < s->n; i++) { ranges_give(&s->it[i].d, t, 4, NULL); for (int k = 0; k < 4; k++) if (!i) o[k] = t[k]; else o[k].lo = fminf(o[k].lo, t[k].lo), o[k].hi = fmaxf(o[k].hi, t[k].hi); }
    return 0;
}
M(set, CreateFontResource) { OUT(2); SETI(1); GIVE(res_new(it)); }
M(set, CreateFontFace) { OUT(2); SETI(1); GIVE(seti_face(it, it->d.sim)); }
M(set, GetFontLocality) { return 3; }
M(set, GetExpirationEvent) { return 0; } // danh mục phông không đổi khi đang chạy
static const ApiFn vt_set[] = { o_QueryInterface, o_AddRef, o_Release, set_GetFontCount, set_GetFontFaceReference, set_FindFontFaceReference, set_FindFontFace, set_GetPropertyValues, set_GetPropertyValuesLocale, set_GetPropertyValuesAt, set_GetPropertyOccurrenceCount, set_GetMatchingFontsByFamily, set_GetMatchingFonts, 
    set_GetMatchingFontsByAxis, set_GetFirstFontResources, set_GetFilteredFontsAt, set_GetFilteredFontsAxes, set_GetFilteredFontsProps, set_GetFilteredFontIndicesAxes, set_GetFilteredFontIndicesProps, set_GetFontAxisRangesAt, set_GetFontAxisRanges, 
    set_GetFontFaceReference, set_CreateFontResource, set_CreateFontFace, set_GetFontLocality, set_GetExpirationEvent };
static SetO *set_new(void) { return ob_new(sizeof(SetO), VT(set, "IDWriteFontSet"), IID_Set, LEN(IID_Set), set_fin); }
static bool set_mine(const void *p) { return p && *(const u64 *)p == VT(set, "IDWriteFontSet"); }

// ==== bộ dựng tập phông ====
static u32 bld_file(SetO *s, FileO *f) { u32 t, z; if (!f || *(u64 *)f != VT(fil, "IDWriteFontFile")) return E_INVALIDARG; const u32 r = file_load(f); if (r) return r; const int n = file_kind(f, &t, &z); if (n <= 0) return DW_FILEFORMAT; for (int i = 0; i < n && i < 64; i++) { RefO *q = ref_file(f, (u32)i, 0); if (q && !ref_load(q)) set_add(s, &q->i.d, q->i.fam); ob_put(q); } return 0; }
M(bld, AddFontFaceReference) { RefO *r = P(RefO, 1); if (!ref_mine(r)) return E_INVALIDARG; const u32 e = ref_load(r); if (e) return e; return set_add(P(SetO, 0), &r->i.d, r->i.fam) ? 0 : E_OUTOFMEMORY; }
static const u16 *props_family(const Prop *p, u32 n, const u16 *old) { for (u32 i = 0; p && i < n; i++) if ((p[i].id == 1 || p[i].id == 2 || p[i].id == 5) && p[i].value) return p[i].value; return old; }
M(bld, AddFontFaceReferenceProps) { RefO *r = P(RefO, 1); if (!ref_mine(r)) return E_INVALIDARG; const u32 e = ref_load(r); if (e) return e; return set_add(P(SetO, 0), &r->i.d, props_family(P(Prop, 2), U32(3), r->i.fam)) ? 0 : E_OUTOFMEMORY; }
M(bld, AddFontSet) { const SetO *s = P(SetO, 1); if (!set_mine(s)) return E_INVALIDARG; for (u32 i = 0; i < s->n; i++) if (!set_add(P(SetO, 0), &s->it[i].d, s->it[i].fam)) return E_OUTOFMEMORY; return 0; }
M(bld, CreateFontSet) { OUT(1); const SetO *s = P(SetO, 0); SetO *o = set_new(); for (u32 i = 0; o && i < s->n; i++) set_add(o, &s->it[i].d, s->it[i].fam); GIVE(o); }
M(bld, AddFontFile) { return bld_file(P(SetO, 0), P(FileO, 1)); }
M(bld, AddFont) { // (tệp, số mặt, làm giả, trục, số, khoảng, số, thuộc tính, số)
    FileO *f = P(FileO, 1); if (!f || *(u64 *)f != VT(fil, "IDWriteFontFile")) return E_INVALIDARG;
    RefO *r = ref_file(f, U32(2), I32(3)); if (!r) return E_OUTOFMEMORY;
    const u32 e = ref_load(r); if (!e) set_add(P(SetO, 0), &r->i.d, props_family(P(Prop, 8), U32(9), r->i.fam));
    ob_put(r); return e;
}
M(bld, AddFontPath) { if (!arg(c, 1)) return E_INVALIDARG; FileO *f = file_new(P(void, 1), (u32)(u16len(P(u16, 1)) + 1) * 2, NULL); if (!f) return E_OUTOFMEMORY; const u32 r = bld_file(P(SetO, 0), f); com_release(f); return r; }
static const ApiFn vt_bld[] = { o_QueryInterface, o_AddRef, o_Release, bld_AddFontFaceReferenceProps, bld_AddFontFaceReference, bld_AddFontSet, bld_CreateFontSet, bld_AddFontFile, bld_AddFont, bld_AddFontPath };

// ==== phần thêm của phông, họ, bộ phông, mặt phông ====
static u32 font_face3(FontO *f, void **out) { FaceO *q = face_new(&f->d.v, f->d.sim, f->d.file); if (q) q->italic = f->d.italic, q->weight = f->d.weight, memcpy(q->fam, f->f->name, sizeof q->fam); GIVE(q); }
M(fnt, CreateFontFace) { OUT(1); return font_face3(P(FontO, 0), out); }
M(fnt, GetPanose) { panose_of(P(FontO, 0)->d.v.face, P(u8, 1)); return 0; }
static u32 uni_ranges(void *face, u32 cap, u32 *o, u32 *real);
M(fnt, GetUnicodeRanges) { return uni_ranges(P(FontO, 0)->d.v.face, U32(1), P(u32, 2), P(u32, 3)); }
M(fnt, Equals) { const FontO *a = P(FontO, 0), *b = P(FontO, 1); return b && *(u64 *)(u64)b == *(u64 *)(u64)a && a->d.v.face == b->d.v.face && a->d.sim == b->d.sim; }
M(fnt, GetFontFaceReference) { OUT(1); FontO *f = P(FontO, 0); GIVE(ref_new(&f->d, f->f->name)); }
M(fnt, HasCharacter3) { return vfont_gid(P(FontO, 0)->d.v.face, U32(1)) != 0; }
M(fnt, GetLocality) { return 3; }
static const Fnt *famo_at(const FamO *f, u32 i) { return i < (u32)(f->list ? f->n : f->f->n) ? &(f->list ? f->list : f->f->f)[i] : NULL; }
M(fam, GetFontLocality) { return 3; }
M(fam, GetFontFaceReference) { OUT(2); FamO *f = P(FamO, 0); const Fnt *d = famo_at(f, U32(1)); if (!d) return E_FAIL; GIVE(ref_new(d, f->f->name)); }
M(fam, GetMatchingFontsAxes) { OUT(3); FamO *f = P(FamO, 0); int w = 400, st = 0, wd = 5; axes_read(P(Axis, 1), U32(2), &w, &st, &wd); GIVE(list_near(f->c, f->f, w, st)); }
M(fam, GetFontSet) { OUT(1); GIVE(set_family(P(FamO, 0)->f)); }
M(lst, GetFontSet) { OUT(1); FamO *f = P(FamO, 0); SetO *s = set_new(); for (int i = 0; s && i < f->n; i++) set_add(s, &f->list[i], f->f->name); GIVE(s); }
static const ApiFn vt_lst[] = { o_QueryInterface, o_AddRef, o_Release, fam_GetFontCollection, fam_GetFontCount, fam_GetFont, fam_GetFontLocality, fam_GetFont, fam_GetFontFaceReference, lst_GetFontSet };
static void famo_fin(void *p);
static FamO *list_near(Coll *c, Family *f, int weight, int style) { // mọi phông của họ, gần nhất đứng trước
    static const Guid base = { 0x1a0d8438, 0x1d97, 0x4ec1, { 0xae, 0xf9, 0xa2, 0xfb, 0x86, 0xed, 0x6a, 0xcb } }; static Guid ids[3]; ids[0] = base; ids[1] = IID_Lst[0]; ids[2] = IID_Lst[1];
    FamO *o = ob_new(sizeof *o, VT(lst, "IDWriteFontList"), ids, 3, famo_fin); if (!o) return NULL;
    o->c = ob_keep(c); o->f = f; if (!(o->list = malloc((size_t)(f->n + 1) * sizeof(Fnt)))) { ob_put(o); return NULL; }
    memcpy(o->list, f->f, (size_t)f->n * sizeof(Fnt)); o->n = f->n;
    for (int i = 1; i < o->n; i++) for (int j = i; j && near_of(&o->list[j], weight, style) < near_of(&o->list[j - 1], weight, style); j--) { const Fnt t = o->list[j]; o->list[j] = o->list[j - 1]; o->list[j - 1] = t; }
    return o;
}
M(col, GetFontSet) { OUT(1); GIVE(set_coll(P(Coll, 0))); }
M(col, GetMatchingFonts) { OUT(4); Coll *k = P(Coll, 0); if (!arg(c, 1)) return E_INVALIDARG; Family *f = coll_find(k, P(u16, 1)); int w = 400, st = 0, wd = 5; if (!f) return DW_NOFONT; axes_read(P(Axis, 2), U32(3), &w, &st, &wd); GIVE(list_near(k, f, w, st)); }
M(col, GetFontFamilyModel) { return 1; } // WEIGHT_STRETCH_STYLE
M(col, GetExpirationEvent) { return 0; }
static u32 coll_set(void *set, void **out) { // bộ phông từ một tập
    const SetO *s = set; if (!out) return E_INVALIDARG; *out = NULL; if (!set_mine(s)) return E_INVALIDARG;
    Coll *k = ob_new(sizeof *k, VT(col, "IDWriteFontCollection"), IID_Col, LEN(IID_Col), col_fin); if (!k) return E_OUTOFMEMORY; k->own = true;
    for (u32 i = 0; i < s->n; i++) { Family *m = fam_get(&k->fam, &k->n, s->it[i].fam); if (m) com_addref(s->it[i].d.file), fam_add(m, &s->it[i].d); }
    if (k->fam) qsort(k->fam, (size_t)k->n, sizeof *k->fam, name_cmp);
    *out = k; return 0;
}
static SetI face_seti(const FaceO *f) { SetI i = { 0 }; i.d.v = f->v; i.d.sim = f->sim; i.d.file = f->file; i.d.weight = f->weight ? f->weight : f->sim & 1 ? 700 : f->v.weight; i.d.italic = f->italic || f->v.italic || f->sim & 2; name_put(i.fam, 64, f->fam[0] ? f->fam : f->v.family); return i; }
#define FACEI const SetI i = face_seti(P(FaceO, 0))
M(face, GetFontFaceReference) { OUT(1); FACEI; GIVE(ref_new(&i.d, i.fam)); }
M(face, GetPanose) { panose_of(P(FaceO, 0)->v.face, P(u8, 1)); return 0; }
M(face, GetWeight) { FACEI; return (u32)i.d.weight; }
M(face, GetStretch) { return 5; }
M(face, GetStyle) { FACEI; return (u32)style_of(&i.d); }
M(face, GetFamilyNames) { OUT(1); FACEI; GIVE(str_new(i.fam)); }
M(face, GetFaceNames) { OUT(1); FACEI; GIVE(str_new(style_name(&i.d))); }
M(face, GetInformationalStrings) { FACEI; return info_give(i.fam, &i.d, U32(1), P(void *, 2), P(u32, 3)); }
M(face, HasCharacter) { return vfont_gid(P(FaceO, 0)->v.face, U32(1)) != 0; }
M(face, IsLocal) { return 1; }
M(face, AreLocal) { if (!P(u32, 4)) return E_INVALIDARG; *P(u32, 4) = 1; return 0; }
static u32 img_kind(const FaceO *f) { u32 l; return vfont_table(f->v.face, 0x66796c67, &l) ? 1 : 2; } // TRUETYPE hay CFF
M(face, GetGlyphImageFormatsAt) { if (!P(u32, 4)) return E_INVALIDARG; *P(u32, 4) = (int)U32(1) < P(FaceO, 0)->v.glyphs ? img_kind(P(FaceO, 0)) : 0; return 0; }
M(face, GetGlyphImageFormats) { return img_kind(P(FaceO, 0)); }
M(face, GetGlyphImageData) { if (P(void, 4)) memset(P(void, 4), 0, 56); if (P(void *, 5)) *P(void *, 5) = NULL; return E_INVALIDARG; } // không phông nào có hình màu
M(face, ReleaseGlyphImageData) { return 0; }
M(face, GetFontAxisValueCount) { return 4; }
M(face, GetFontAxisValues) { FACEI; return axes_give(&i.d, P(Axis, 1), U32(2)); }
M(face, HasVariations) { return 0; }
M(face, GetFontResource) { OUT(1); FACEI; GIVE(res_new(&i)); }
M(face, Equals) { const FaceO *a = P(FaceO, 0), *b = P(FaceO, 1); return face_mine(P(void, 1)) && a->v.face == b->v.face && a->sim == b->sim; }
M(face, GetFamilyNamesModel) { OUT(2); FACEI; GIVE(str_new(i.fam)); }
M(face, GetFaceNamesModel) { OUT(2); FACEI; GIVE(str_new(style_name(&i.d))); }

// ==== khuôn chữ và đoạn chữ ====
typedef struct { u32 method; float h, base, lead; u32 gap; } Spacing;
M(fmt, SetLineSpacing2) { Fm *f = FM(c); const Spacing *s = P(Spacing, 1); if (!s || s->method > 2 || s->h < 0 || !(s->lead >= 0 && s->lead <= 1) || s->gap > 2) return E_INVALIDARG; f->ls = s->method; f->lsp = s->h; f->lbase = s->base; f->llead = s->lead; f->lgap = s->gap; DIRTY(c); return 0; }
M(fmt, GetLineSpacing2) { const Fm *f = FM(c); if (!P(Spacing, 1)) return E_INVALIDARG; *P(Spacing, 1) = (Spacing){ f->ls, f->lsp, f->lbase, f->llead, f->lgap }; return 0; }
M(fmt, SetFontAxisValues) { Fm *f = FM(c); if (!P(Axis, 1) && U32(2)) return E_INVALIDARG; axes_read(P(Axis, 1), U32(2), &f->weight, &f->style, &f->stretch); return 0; }
M(fmt, GetFontAxisValueCount) { return 4; }
M(fmt, GetFontAxisValues) { const Fm *f = FM(c); if (!P(Axis, 1)) return E_INVALIDARG; if (U32(2) < 4) return SMALLBUF; axes_make(f->weight, f->style, f->stretch, P(Axis, 1)); return 0; }
M(fmt, GetAutomaticFontAxes) { return FM(c)->autoax; }
M(fmt, SetAutomaticFontAxes) { if (U32(1) > 1) return E_INVALIDARG; FM(c)->autoax = U32(1); return 0; }
M(lay, InvalidateLayout) { P(Lay, 0)->ready = false; return 0; }
M(lay, GetLineMetrics3) { // như GetLineMetrics và hai khoảng dẫn
    L; if (!P(u32, 3)) return E_INVALIDARG; *P(u32, 3) = l->ln_n; if (U32(2) < l->ln_n) return SMALLBUF;
    u32 *o = P(u32, 1), n = 0; u32 *t = malloc((l->ln_n + 1ull) * 24); if (!t) return E_OUTOFMEMORY;
    const u64 a[3] = { (u64)t, l->ln_n, (u64)&n }; const u32 r = com_call(l, 59, 3, a);
    for (u32 i = 0; !r && i < l->ln_n; i++) memcpy(o + i * 8, t + i * 6, 24), o[i * 8 + 6] = o[i * 8 + 7] = 0;
    free(t); return r;
}
M(lay, SetFontAxisValues) { const Axis *x = P(Axis, 1); const u32 k = U32(2); if (!x && k) return E_INVALIDARG; SETRANGE(3, axes_read(x, k, &a->weight, &a->style, &a->stretch); NOFACE); }
M(lay, GetFontAxisValueCount) { return 4; }
M(lay, GetFontAxisValues) { const Lay *l = P(Lay, 0); if (!P(Axis, 2)) return E_INVALIDARG; if (U32(3) < 4) return SMALLBUF; const Attr *a = attr_at(l, U32(1)); axes_make(a->weight, a->style, a->stretch, P(Axis, 2)); range_out(l, U32(1), P(TRange, 4)); return 0; }

// ==== bộ nạp phông trong bộ nhớ ====
typedef struct { const u8 *p; u32 n; void *owner; } Blob;
typedef struct { Ob o; pthread_mutex_t mu; Blob *b; u32 n; } MemO;
static void mem_fin(void *p) { MemO *m = p; for (u32 i = 0; i < m->n; i++) if (m->b[i].owner) com_release(m->b[i].owner); else free((void *)(u64)m->b[i].p); free(m->b); pthread_mutex_destroy(&m->mu); }
M(mem, CreateStreamFromKey) {
    OUT(3); MemO *m = P(MemO, 0); u32 k; if (!P(void, 1) || U32(2) != 4) return E_INVALIDARG; memcpy(&k, P(void, 1), 4);
    pthread_mutex_lock(&m->mu); const Blob b = k < m->n ? m->b[k] : (Blob){ 0 }; pthread_mutex_unlock(&m->mu); if (!b.p) return DW_FILENOTFOUND;
    StmO *s = ob_new(sizeof *s, VT(stm, "IDWriteFontFileStream"), IID_Stm, 1, stm_fin); if (!s || !(s->p = malloc(b.n + 1ull))) { ob_put(s); return E_OUTOFMEMORY; } memcpy(s->p, b.p, b.n); s->n = b.n; *out = s; return 0;
}
M(mem, CreateInMemoryFontFileReference) { // (xưởng, dữ liệu, cỡ, chủ của dữ liệu, ra)
    OUT(5); MemO *m = P(MemO, 0); const u32 n = U32(3); if (!arg(c, 2) || !n) return E_INVALIDARG; Blob b = { P(u8, 2), n, com_addref(P(void, 4)) };
    if (!b.owner) { u8 *p = malloc(n); if (!p) return E_OUTOFMEMORY; memcpy(p, b.p, n); b.p = p; }
    pthread_mutex_lock(&m->mu); const u32 k = m->n; Blob *q = realloc(m->b, (k + 1ull) * sizeof *q); if (q) m->b = q, q[m->n++] = b; pthread_mutex_unlock(&m->mu);
    if (!q) { if (b.owner) com_release(b.owner); else free((void *)(u64)b.p); return E_OUTOFMEMORY; }
    GIVE(file_new(&k, 4, m));
}
M(mem, GetFileCount) { return P(MemO, 0)->n; }
static const ApiFn vt_mem[] = { o_QueryInterface, o_AddRef, o_Release, mem_CreateStreamFromKey, mem_CreateInMemoryFontFileReference, mem_GetFileCount };

// ==== hàng đợi tải phông: không phông nào phải tải ====
M(que, AddListener) { static _Atomic u32 token; if (!arg(c, 1) || !P(u32, 2)) return E_INVALIDARG; *P(u32, 2) = atomic_fetch_add(&token, 1) + 1; return 0; }
M(que, Done) { return 0; }
M(que, IsEmpty) { return 1; }
static const ApiFn vt_que[] = { o_QueryInterface, o_AddRef, o_Release, que_AddListener, que_Done, que_IsEmpty, que_Done, que_Done, que_Done };

// ==== GDI ====
M(gdi, CreateFontFromLOGFONT1) { OUT(3); const LogF *l = P(LogF, 1); if (!l) return E_INVALIDARG; Coll *k = arg(c, 2) && *P(u64, 2) == VT(col, "IDWriteFontCollection") ? ob_keep(P(void, 2)) : coll_sys(); u16 n[33] = { 0 }; memcpy(n, l->face, 64); Family *f = coll_find(k, n); if (!f || !f->n) { ob_put(k); return DW_NOFONT; } const Fnt d = fam_match(f, l->weight ? l->weight : 400, l->it ? 2 : 0); *out = font_new(k, f, &d); ob_put(k); return *out ? 0 : E_OUTOFMEMORY; }
M(gdi, GetFontSignatureFace) { return face_mine(P(void, 1)) ? fontsig_of(P(FaceO, 1)->v.face, P(u32, 2)) : E_INVALIDARG; }
M(gdi, GetFontSignature) { return arg(c, 1) ? fontsig_of(P(FontO, 1)->d.v.face, P(u32, 2)) : E_INVALIDARG; }
M(gdi, GetMatchingFontsByLOGFONT) { OUT(3); const LogF *l = P(LogF, 1); if (!l || !set_mine(P(void, 2))) return E_INVALIDARG; u16 n[33] = { 0 }; memcpy(n, l->face, 64); const Prop p = { 5, n, NULL }; GIVE(set_near(P(SetO, 2), &p, l->weight ? l->weight : 400, l->it ? 2 : 0)); }
