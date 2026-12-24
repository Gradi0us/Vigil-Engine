// Siêu tệp: đọc và phát lại EMF, WMF. Chưa ghi được (CreateEnhMetaFile, CreateMetaFile vẫn báo hỏng). nt_gdi.c gộp tệp này vào.
#ifdef GUI_UNITY

typedef struct { bool used, old; u8 *p; u32 n; } MetaFile; // old: WMF
static MetaFile *metas[1024]; static int metas_n;
enum { METAS = 0xb0000 };
static MetaFile *meta_get(u64 h) { const u64 i = (h - METAS) / 8; return h >= METAS && !(h & 7) && i < (u64)metas_n && metas[i]->used ? metas[i] : NULL; }
static u32 m32(const u8 *p) { u32 v; memcpy(&v, p, 4); return v; }
static int mi(const u8 *p) { return (i32)m32(p); }
static int m16(const u8 *p) { i16 v; memcpy(&v, p, 2); return v; }
static u64 meta_new(const u8 *p, u64 n, bool old) { // chép dữ liệu, kiểm phần đầu
    if (old && n > 22 && m32(p) == 0x9ac6cdd7) p += 22, n -= 22; // phần đầu của WMF "đặt được chỗ"
    if (!p || n >= 1u << 30 || (old ? n < 18 || m16(p + 2) != 9 : n < 88 || m32(p) != 1 || m32(p + 40) != 0x464d4520 || m32(p + 4) < 88 || m32(p + 4) > n)) return 0;
    gui_lock();
    int i = 0; while (i < metas_n && metas[i]->used) i++;
    if (i == metas_n && i < 1024 && (metas[i] = calloc(1, sizeof(MetaFile)))) metas_n++;
    u8 *q = i < metas_n ? malloc(n) : NULL;
    if (q) memcpy(q, p, n), *metas[i] = (MetaFile){ true, old, q, (u32)n };
    gui_unlock();
    return q ? METAS + (u64)i * 8 : 0;
}
static u64 meta_drop(u64 h) { gui_lock(); MetaFile *m = meta_get(h); if (m) free(m->p), *m = (MetaFile){ 0 }; gui_unlock(); return m != NULL; }
static u64 meta_file(Cpu *c, bool wide, bool old) {
    char path[4096]; u16 *w = text_arg(arg(c, 0), wide); char *a = w2adup(w); FILE *f = a && path_host(a, path, sizeof(path)) ? fopen(path, "rb") : NULL; u64 h = 0; long n = 0; u8 *b;
    free(w); free(a);
    if (f && !fseek(f, 0, SEEK_END)) n = ftell(f), rewind(f);
    if (n > 0 && n < 1 << 28 && (b = malloc((size_t)n))) { if (fread(b, 1, (size_t)n, f) == (size_t)n) h = meta_new(b, (u64)n, old); free(b); }
    if (f) fclose(f);
    if (!h) set_err(c, f ? 13 : 2);
    return h;
}
API(gdi32_GetEnhMetaFileA) { return meta_file(c, false, false); }
API(gdi32_GetEnhMetaFileW) { return meta_file(c, true, false); }
API(gdi32_GetMetaFileA) { return meta_file(c, false, true); }
API(gdi32_GetMetaFileW) { return meta_file(c, true, true); }
API(gdi32_SetEnhMetaFileBits) { return meta_new(P(u8, 1), U32(0), false); }
API(gdi32_SetMetaFileBitsEx) { return meta_new(P(u8, 1), U32(0), true); }
API(gdi32_DeleteEnhMetaFile) { return meta_drop(arg(c, 0)); }
API(gdi32_DeleteMetaFile) { return meta_drop(arg(c, 0)); }
static u64 meta_bits(u64 h, u32 cap, u8 *o, u32 most) { gui_lock(); const MetaFile *m = meta_get(h); u32 n = m ? MIN(m->n, most) : 0; if (n && o) { n = MIN(n, cap); memcpy(o, m->p, n); } gui_unlock(); return n; }
API(gdi32_GetEnhMetaFileBits) { return meta_bits(arg(c, 0), U32(1), P(u8, 2), ~0u); }
API(gdi32_GetMetaFileBitsEx) { return meta_bits(arg(c, 0), U32(1), P(u8, 2), ~0u); }
API(gdi32_GetEnhMetaFileHeader) { return meta_bits(arg(c, 0), U32(1), P(u8, 2), 108); }

#define N_ARGS(...) (int)(sizeof((u64[]){ __VA_ARGS__ }) / 8)
#define G(name, ...) gcall(api_address("gdi32", #name), N_ARGS(__VA_ARGS__), __VA_ARGS__)
#define S(at) (u64)(i64)mi(p + (at))
typedef struct { double m[6]; int mode; Pt wo, vo, we, ve; } Page;   // m: phép biến đổi thế giới trong tệp
typedef struct { u64 dc; double fit[6]; Page now, save[32]; int saved; u64 *obj; u32 objs; } Play;
static void play_view(Play *y) { // thế giới của tệp, rồi trang của tệp, rồi đặt vừa khung đích: tất cả dồn vào một phép biến đổi của DC
    const Page *g = &y->now; const double sx_ = g->mode == 1 || !g->we.x ? 1 : (double)g->ve.x / g->we.x, sy_ = g->mode == 1 || !g->we.y ? 1 : (double)g->ve.y / g->we.y;
    const double a[6] = { g->m[0] * sx_, g->m[1] * sy_, g->m[2] * sx_, g->m[3] * sy_, (g->m[4] - g->wo.x) * sx_ + g->vo.x, (g->m[5] - g->wo.y) * sy_ + g->vo.y }, *f = y->fit;
    const float x[6] = { (float)(a[0] * f[0] + a[1] * f[2]), (float)(a[0] * f[1] + a[1] * f[3]), (float)(a[2] * f[0] + a[3] * f[2]), (float)(a[2] * f[1] + a[3] * f[3]), (float)(a[4] * f[0] + a[5] * f[2] + f[4]), (float)(a[4] * f[1] + a[5] * f[3] + f[5]) };
    G(SetWorldTransform, y->dc, (u64)x);
}
static u64 play_obj(const Play *y, u32 i) { return i >> 31 ? gdi_stock((int)(i & 31)) : i < y->objs ? y->obj[i] : 0; }
static void play_put(Play *y, u32 i, u64 h) { if (i < y->objs && !(i >> 31)) y->obj[i] = h; else if (h) G(DeleteObject, h); }
static void play_poly(Play *y, u32 type, const u8 *p, u32 n) { // các bản ghi nhiều điểm, toạ độ 16 hoặc 32 bit
    const bool small = type >= 85 && type <= 91, many = type == 7 || type == 8 || type == 90 || type == 91; const u32 t = small ? type - 83 : type, polys = many && n >= 32 ? m32(p + 24) : 0, count = n >= 28 ? m32(p + (many ? 28 : 24)) : 0, at = many ? 32 + polys * 4 : 28, each = small ? 4 : 8;
    if (!count || count > n || polys > n || (u64)at + (u64)count * each > n) return;
    Pt *o = malloc((size_t)count * sizeof(*o));
    if (!o) return;
    for (u32 i = 0; i < count; i++) o[i] = small ? (Pt){ m16(p + at + i * 4), m16(p + at + i * 4 + 2) } : (Pt){ mi(p + at + i * 8), mi(p + at + i * 8 + 4) };
    static const char *const f[] = { "PolyBezier", "Polygon", "Polyline", "PolyBezierTo", "PolylineTo", "PolyPolyline", "PolyPolygon" };
    u64 sum = 0; for (u32 i = 0; i < polys; i++) sum += m32(p + 32 + i * 4);
    if (!many) gcall(api_address("gdi32", f[t - 2]), 3, y->dc, (u64)o, (u64)count); else if (sum <= count) gcall(api_address("gdi32", f[t - 2]), 4, y->dc, (u64)o, (u64)(p + 32), (u64)polys);
    free(o);
}
static void play_image(Play *y, u32 type, const u8 *p, u32 n) { // BITBLT, STRETCHBLT, ALPHABLEND, TRANSPARENTBLT, STRETCHDIBITS, SETDIBITSTODEVICE
    const bool dib = type == 80 || type == 81; const u32 rop = dib ? type == 81 ? m32(p + 68) : 0xcc0020 : m32(p + 40), hi = dib ? 48 : 84, off = m32(p + hi), len = m32(p + hi + 4), bits = m32(p + hi + 8), size = m32(p + hi + 12); const int x = mi(p + 24), y0 = mi(p + 28);
    int w = dib ? type == 81 ? mi(p + 72) : mi(p + 40) : mi(p + 32), h = dib ? type == 81 ? mi(p + 76) : mi(p + 44) : mi(p + 36), sx_, sy_, sw, sh;
    if (!dib && !off) { G(PatBlt, y->dc, (u64)(i64)x, (u64)(i64)y0, (u64)(i64)w, (u64)(i64)h, (u64)rop); return; }
    if (len < 40 || off > n || len > n - off || bits > n || size > n - bits) return;
    if (dib) sx_ = mi(p + 32), sy_ = mi(p + 36), sw = mi(p + 40), sh = mi(p + 44); else sx_ = mi(p + 44), sy_ = mi(p + 48), sw = type == 76 ? w : mi(p + 100), sh = type == 76 ? h : mi(p + 104);
    const u8 *head = p + off, *px = p + bits; const u32 usage = dib ? m32(p + 64) : m32(p + 80); const int ih = mi(head + 8);
    if ((u64)labs((long)ih) * (((u64)(u32)mi(head + 4) * (u32)m16(head + 14) + 31) / 32 * 4) > size && !m32(head + 16)) return; // ảnh ngắn hơn phần đầu nói
    if (type == 114 || type == 116) {
        const u64 b = G(CreateDIBitmap, y->dc, (u64)head, (u64)4, (u64)px, (u64)head, (u64)usage), m = G(CreateCompatibleDC, y->dc), was = G(SelectObject, m, b);
        gcall(api_address("msimg32", type == 114 ? "AlphaBlend" : "TransparentBlt"), 11, y->dc, (u64)(i64)x, (u64)(i64)y0, (u64)(i64)w, (u64)(i64)h, m, (u64)(i64)sx_, (u64)(i64)sy_, (u64)(i64)sw, (u64)(i64)sh, (u64)rop);
        G(SelectObject, m, was); G(DeleteDC, m); G(DeleteObject, b);
        return;
    }
    if (!dib) sy_ = labs((long)ih) - sy_ - sh; // bản ghi BitBlt tính từ trên, StretchDIBits tính từ dưới
    G(StretchDIBits, y->dc, (u64)(i64)x, (u64)(i64)y0, (u64)(i64)w, (u64)(i64)h, (u64)(i64)sx_, (u64)(i64)sy_, (u64)(i64)sw, (u64)(i64)sh, (u64)px, (u64)head, (u64)usage, (u64)rop);
}
static void play_text(Play *y, const u8 *p, u32 n, bool wide) { // EMRTEXT nằm ở byte 36
    const u32 len = n >= 76 ? m32(p + 44) : 0, off = n >= 76 ? m32(p + 48) : 0, dx = n >= 76 ? m32(p + 72) : 0;
    if (off > n || (u64)len * (wide ? 2 : 1) > n - off) return;
    const bool adv = dx && dx < n && (u64)len * 4 <= n - dx;
    gcall(api_address("gdi32", wide ? "ExtTextOutW" : "ExtTextOutA"), 8, y->dc, S(36), S(40), (u64)m32(p + 52), (u64)(p + 56), (u64)(p + off), (u64)len, (u64)(adv ? p + dx : NULL));
}
static void play_record(Play *y, const u8 *p, u32 n) { // một bản ghi EMF: loại, cỡ, rồi tham số
    const u32 type = m32(p); const u64 dc = y->dc; Page *g = &y->now; bool view = true;
    static const u8 need[123] = { [9] = 16, 16, 16, 16, 16, [15] = 20, [17] = 12, 12, 12, 12, 12, 12, [24] = 12, 12, 16, 16, [29] = 24, 24, 24, 24, [34] = 12, 32, 36, 12, 28, 24, 12, 28, 24, 24, 32, 40, 40, 40, [54] = 16, 40, [57] = 12, 12, [67] = 12, [76] = 100, 108, [80] = 76, 80, [82] = 104, [94] = 32, 52, [114] = 108, [116] = 108 };
    if (type < 123 && n < need[type]) return;
    switch (type) { // các bản ghi đổi phép chiếu
    case 9: g->we = (Pt){ mi(p + 8), mi(p + 12) }; break;
    case 10: g->wo = (Pt){ mi(p + 8), mi(p + 12) }; break;
    case 11: g->ve = (Pt){ mi(p + 8), mi(p + 12) }; break;
    case 12: g->vo = (Pt){ mi(p + 8), mi(p + 12) }; break;
    case 17: { static const i16 inch[7] = { 0, 0, 254, 2540, 100, 1000, 1440 }; g->mode = mi(p + 8); if (g->mode >= 2 && g->mode <= 6) g->we = (Pt){ inch[g->mode], inch[g->mode] }, g->ve = (Pt){ 96, -96 }; break; } // đơn vị logic trong một inch
    case 31: g->ve = (Pt){ g->ve.x * mi(p + 8) / MAX(mi(p + 12), 1), g->ve.y * mi(p + 16) / MAX(mi(p + 20), 1) }; break;
    case 32: g->we = (Pt){ g->we.x * mi(p + 8) / MAX(mi(p + 12), 1), g->we.y * mi(p + 16) / MAX(mi(p + 20), 1) }; break;
    case 33: G(SaveDC, dc); if (y->saved < 32) y->save[y->saved] = *g; y->saved++; view = false; break;
    case 34: { int k = mi(p + 8); k = k < 0 ? -k : y->saved - k + 1; if (k < 1 || k > y->saved) return; G(RestoreDC, dc, (u64)(i64)-k); y->saved -= k; if (y->saved < 32) *g = y->save[y->saved]; break; }
    case 35: { float x[6]; memcpy(x, p + 8, 24); for (int i = 0; i < 6; i++) g->m[i] = x[i]; break; }
    case 36: {
        float f[6]; double a[6], b[6], *l = a, *r = b; const u32 how = m32(p + 32); memcpy(f, p + 8, 24);
        for (int i = 0; i < 6; i++) a[i] = f[i], b[i] = g->m[i];
        if (how == 1) { const double one[6] = { 1, 0, 0, 1, 0, 0 }; memcpy(g->m, one, sizeof(one)); break; }
        if (how == 3) l = b, r = a; else if (how == 4) { memcpy(g->m, a, sizeof(a)); break; } // 2 nhân bên trái, 3 bên phải
        const double o[6] = { l[0] * r[0] + l[1] * r[2], l[0] * r[1] + l[1] * r[3], l[2] * r[0] + l[3] * r[2], l[2] * r[1] + l[3] * r[3], l[4] * r[0] + l[5] * r[2] + r[4], l[4] * r[1] + l[5] * r[3] + r[5] };
        memcpy(g->m, o, sizeof(o)); break; }
    default: view = false; break;
    }
    if (view) { play_view(y); return; }
    switch (type) {
    case 2: case 3: case 4: case 5: case 6: case 7: case 8: case 85: case 86: case 87: case 88: case 89: case 90: case 91: play_poly(y, type, p, n); break;
    case 13: G(SetBrushOrgEx, dc, S(8), S(12), (u64)0); break;
    case 15: G(SetPixelV, dc, S(8), S(12), (u64)m32(p + 16)); break;
    case 18: G(SetBkMode, dc, S(8)); break;
    case 19: G(SetPolyFillMode, dc, S(8)); break;
    case 20: G(SetROP2, dc, S(8)); break;
    case 21: G(SetStretchBltMode, dc, S(8)); break;
    case 22: G(SetTextAlign, dc, S(8)); break;
    case 24: G(SetTextColor, dc, (u64)m32(p + 8)); break;
    case 25: G(SetBkColor, dc, (u64)m32(p + 8)); break;
    case 26: G(OffsetClipRgn, dc, S(8), S(12)); break;
    case 27: G(MoveToEx, dc, S(8), S(12), (u64)0); break;
    case 29: G(ExcludeClipRect, dc, S(8), S(12), S(16), S(20)); break;
    case 30: G(IntersectClipRect, dc, S(8), S(12), S(16), S(20)); break;
    case 37: { const u64 h = play_obj(y, m32(p + 8)); if (h) G(SelectObject, dc, h); break; }
    case 38: play_put(y, m32(p + 8), G(CreatePen, S(12), S(16), (u64)m32(p + 24))); break;
    case 39: { struct { u32 style, color; u64 hatch; } b = { m32(p + 12), m32(p + 16), m32(p + 20) }; play_put(y, m32(p + 8), G(CreateBrushIndirect, (u64)&b)); break; }
    case 40: { const u32 i = m32(p + 8); if (i < y->objs && y->obj[i]) G(DeleteObject, y->obj[i]), y->obj[i] = 0; break; }
    case 41: { float a[2]; memcpy(a, p + 20, 8); gui_lock(); DC *d = dc_get(dc); if (d) angle_arc(d, mi(p + 8), mi(p + 12), m32(p + 16), a[0], a[1]); gui_unlock(); break; }
    case 42: G(Ellipse, dc, S(8), S(12), S(16), S(20)); break;
    case 43: G(Rectangle, dc, S(8), S(12), S(16), S(20)); break;
    case 44: G(RoundRect, dc, S(8), S(12), S(16), S(20), S(24), S(28)); break;
    case 45: G(Arc, dc, S(8), S(12), S(16), S(20), S(24), S(28), S(32), S(36)); break;
    case 46: G(Chord, dc, S(8), S(12), S(16), S(20), S(24), S(28), S(32), S(36)); break;
    case 47: G(Pie, dc, S(8), S(12), S(16), S(20), S(24), S(28), S(32), S(36)); break;
    case 54: G(LineTo, dc, S(8), S(12)); break;
    case 55: G(ArcTo, dc, S(8), S(12), S(16), S(20), S(24), S(28), S(32), S(36)); break;
    case 57: G(SetArcDirection, dc, S(8)); break;
    case 59: G(BeginPath, dc); break;
    case 60: G(EndPath, dc); break;
    case 61: G(CloseFigure, dc); break;
    case 62: G(FillPath, dc); break;
    case 63: G(StrokeAndFillPath, dc); break;
    case 64: G(StrokePath, dc); break;
    case 65: G(FlattenPath, dc); break;
    case 66: G(WidenPath, dc); break;
    case 67: G(SelectClipPath, dc, S(8)); break;
    case 68: G(AbortPath, dc); break;
    case 75: { // EXTSELECTCLIPRGN: vùng tính bằng điểm của thiết bị gốc
        const u32 len = n >= 16 ? m32(p + 8) : 0; if (!len) { G(SelectClipRgn, dc, (u64)0); break; }
        if (len > n - 16 || len < 32) break;
        const float x[6] = { (float)y->fit[0], (float)y->fit[1], (float)y->fit[2], (float)y->fit[3], (float)y->fit[4], (float)y->fit[5] }; const u64 rg = G(ExtCreateRegion, (u64)x, (u64)len, (u64)(p + 16));
        if (rg) G(ExtSelectClipRgn, dc, rg, (u64)m32(p + 12)), G(DeleteObject, rg);
        break; }
    case 76: case 77: case 80: case 81: case 114: case 116: play_image(y, type, p, n); break;
    case 82: play_put(y, m32(p + 8), G(CreateFontIndirectW, (u64)(p + 12))); break;
    case 83: play_text(y, p, n, false); break;
    case 84: play_text(y, p, n, true); break;
    case 94: { const u32 off = m32(p + 16); if (off < n - 40) play_put(y, m32(p + 8), G(CreateDIBPatternBrushPt, (u64)(p + off), (u64)m32(p + 12))); break; }
    case 95: play_put(y, m32(p + 8), G(CreatePen, (u64)(m32(p + 28) & 15), S(32), (u64)m32(p + 40))); break; // bút hình học: giữ kiểu, bề rộng, màu
    default: break; // loại chưa hiểu thì bỏ qua, như một thiết bị không hỗ trợ
    }
}
typedef struct { u8 *p; u32 n; } Copy;
static Copy meta_copy(u64 h, bool old) { gui_lock(); const MetaFile *m = meta_get(h); Copy o = { NULL, 0 }; if (m && m->old == old && (o.p = malloc(m->n + 8))) memcpy(o.p, m->p, m->n), o.n = m->n; gui_unlock(); return o; } // phát trên bản chép, vì chương trình có thể xoá siêu tệp giữa chừng
static void play_begin(Play *y, u64 dc, const u8 *p, const Rect *to) { // khung của tệp (0,01 mm) -> khung đích (đơn vị logic của DC)
    const double wx = (double)mi(p + 72) / MAX(mi(p + 80), 1) / 100, wy = (double)mi(p + 76) / MAX(mi(p + 84), 1) / 100, l = mi(p + 24) * wx, t = mi(p + 28) * wy, w = (mi(p + 32) - mi(p + 24)) * wx, h = (mi(p + 36) - mi(p + 28)) * wy, kx = to && w ? (to->r - to->l) / w : 1, ky = to && h ? (to->b - to->t) / h : 1;
    float now[6] = { 1, 0, 0, 1, 0, 0 };
    *y = (Play){ .dc = dc, .objs = (u32)(u16)m16(p + 56), .now = { .m = { 1, 0, 0, 1, 0, 0 }, .mode = 1, .we = { 1, 1 }, .ve = { 1, 1 } } };
    y->obj = calloc((size_t)y->objs + 1, 8);
    G(SaveDC, dc); G(SetGraphicsMode, dc, (u64)2); G(GetWorldTransform, dc, (u64)now);
    const double a[6] = { kx, 0, 0, ky, to ? to->l - l * kx : 0, to ? to->t - t * ky : 0 };
    const double f[6] = { a[0] * now[0], a[0] * now[1], a[3] * now[2], a[3] * now[3], a[4] * now[0] + a[5] * now[2] + now[4], a[4] * now[1] + a[5] * now[3] + now[5] };
    memcpy(y->fit, f, sizeof(f));
    G(SetBkMode, dc, (u64)2); G(SetTextAlign, dc, (u64)0); G(SetPolyFillMode, dc, (u64)1);
    play_view(y);
}
static void play_end(Play *y) { while (y->saved-- > 0) G(RestoreDC, y->dc, ~0ull); G(RestoreDC, y->dc, ~0ull); for (u32 i = 0; y->obj && i < y->objs; i++) if (y->obj[i]) G(DeleteObject, y->obj[i]); free(y->obj); }
API(gdi32_PlayEnhMetaFile) {
    const u64 dc = arg(c, 0); const Rect *r = P(Rect, 2); const Copy m = meta_copy(arg(c, 1), false); Play *y = m.p && dc_get(dc) ? malloc(sizeof(*y)) : NULL;
    if (!y) { free(m.p); set_err(c, 6); return 0; }
    play_begin(y, dc, m.p, r);
    for (u32 at = m32(m.p + 4), n; at + 8 <= m.n && (n = m32(m.p + at + 4)) >= 8 && !(n & 3) && n <= m.n - at && m32(m.p + at) != 14; at += n) play_record(y, m.p + at, n);
    play_end(y);
    free(y); free(m.p);
    return 1;
}
API(gdi32_EnumEnhMetaFile) { // (dc, tệp, hàm, dữ liệu, *khung): đưa từng bản ghi cho chương trình
    const u64 dc = arg(c, 0), fn = arg(c, 2), user = arg(c, 3); const Copy m = meta_copy(arg(c, 1), false); u64 go = 1;
    if (!m.p) { set_err(c, 6); return 0; }
    u32 *table = calloc((size_t)(u16)m16(m.p + 56) + 1, 8);
    for (u32 at = 0, n; go && table && at + 8 <= m.n && (n = m32(m.p + at + 4)) >= 8 && n <= m.n - at; at += n) go = (u32)gcall(fn, 5, dc, (u64)table, (u64)(m.p + at), (u64)(u16)m16(m.p + 56), user);
    free(table); free(m.p);
    return go;
}
static void wmf_record(Play *y, u32 f, const u8 *p, int n) { // p: các tham số 16 bit, xếp ngược thứ tự của hàm
    const u64 dc = y->dc; u64 h = 0; bool make = false; int a[9] = { 0 };
    for (int i = 0; i < 9 && i < n; i++) a[i] = m16(p + i * 2);
#define A(i) (u64)(i64)a[i]
    switch (f) {
    case 0x201: G(SetBkColor, dc, (u64)m32(p)); break;
    case 0x209: G(SetTextColor, dc, (u64)m32(p)); break;
    case 0x102: G(SetBkMode, dc, A(0)); break;
    case 0x103: G(SetMapMode, dc, A(0)); break;
    case 0x104: G(SetROP2, dc, A(0)); break;
    case 0x106: G(SetPolyFillMode, dc, A(0)); break;
    case 0x107: G(SetStretchBltMode, dc, A(0)); break;
    case 0x12e: G(SetTextAlign, dc, A(0)); break;
    case 0x20b: G(SetWindowOrgEx, dc, A(1), A(0), (u64)0); break;
    case 0x20c: G(SetWindowExtEx, dc, A(1), A(0), (u64)0); break;
    case 0x20d: G(SetViewportOrgEx, dc, A(1), A(0), (u64)0); break;
    case 0x20e: G(SetViewportExtEx, dc, A(1), A(0), (u64)0); break;
    case 0x01e: G(SaveDC, dc); y->saved++; break;
    case 0x127: if (y->saved > 0) G(RestoreDC, dc, ~0ull), y->saved--; break;
    case 0x213: G(LineTo, dc, A(1), A(0)); break;
    case 0x214: G(MoveToEx, dc, A(1), A(0), (u64)0); break;
    case 0x416: G(IntersectClipRect, dc, A(3), A(2), A(1), A(0)); break;
    case 0x415: G(ExcludeClipRect, dc, A(3), A(2), A(1), A(0)); break;
    case 0x418: G(Ellipse, dc, A(3), A(2), A(1), A(0)); break;
    case 0x41b: G(Rectangle, dc, A(3), A(2), A(1), A(0)); break;
    case 0x61c: G(RoundRect, dc, A(5), A(4), A(3), A(2), A(1), A(0)); break;
    case 0x817: G(Arc, dc, A(7), A(6), A(5), A(4), A(3), A(2), A(1), A(0)); break;
    case 0x81a: G(Pie, dc, A(7), A(6), A(5), A(4), A(3), A(2), A(1), A(0)); break;
    case 0x830: G(Chord, dc, A(7), A(6), A(5), A(4), A(3), A(2), A(1), A(0)); break;
    case 0x41f: G(SetPixelV, dc, A(3), A(2), (u64)m32(p)); break;
    case 0x61d: G(PatBlt, dc, A(5), A(4), A(3), A(2), (u64)m32(p)); break;
    case 0x324: case 0x325: case 0x538: { // Polygon, Polyline, PolyPolygon
        const bool many = f == 0x538; const int k = many ? a[0] : 1; int sum = 0, at = 1 + (many ? k : 0); i32 cnt[256];
        if (k < 1 || k > 256 || at > n) break;
        for (int i = 0; i < k; i++) cnt[i] = m16(p + (many ? 1 + i : 0) * 2), sum += MAX(cnt[i], 0);
        Pt *o = sum > 0 && at + sum * 2 <= n ? malloc((size_t)sum * sizeof(*o)) : NULL; if (!o) break;
        for (int i = 0; i < sum; i++) o[i] = (Pt){ m16(p + (at + i * 2) * 2), m16(p + (at + i * 2 + 1) * 2) };
        if (many) G(PolyPolygon, dc, (u64)o, (u64)cnt, (u64)k); else gcall(api_address("gdi32", f == 0x324 ? "Polygon" : "Polyline"), 3, dc, (u64)o, (u64)sum);
        free(o); break; }
    case 0x521: { const int len = a[0], w_ = (len + 1) / 2; if (len > 0 && 1 + w_ + 2 <= n) G(TextOutA, dc, (u64)(i64)m16(p + (2 + w_) * 2), (u64)(i64)m16(p + (1 + w_) * 2), (u64)(p + 2), (u64)len); break; }
    case 0xa32: { const int len = a[2], clip = a[3] & 6 ? 4 : 0; Rect r = { a[4], a[5], a[6], a[7] }; if (len >= 0 && 4 + clip + (len + 1) / 2 <= n) G(ExtTextOutA, dc, A(1), A(0), (u64)(a[3] & 6), (u64)(clip ? &r : NULL), (u64)(p + (4 + clip) * 2), (u64)len, (u64)0); break; }
    case 0xf43: { const u8 *d = p + 22; if (n > 11 + 20 && m32(d) >= 40) { const u32 bpp = (u32)m16(d + 14), used = m32(d + 32), pal = bpp <= 8 ? (used ? MIN(used, 256u) : 1u << bpp) * 4 : 0, row = ((u32)mi(d + 4) * bpp + 31) / 32 * 4; if (40 + (u64)pal + (u64)row * (u64)labs((long)mi(d + 8)) <= (u64)(n - 11) * 2) G(StretchDIBits, dc, (u64)(i64)m16(p + 20), (u64)(i64)m16(p + 18), (u64)(i64)m16(p + 16), (u64)(i64)m16(p + 14), (u64)(i64)m16(p + 12), (u64)(i64)m16(p + 10), (u64)(i64)m16(p + 8), (u64)(i64)m16(p + 6), (u64)(d + m32(d) + pal), (u64)d, (u64)(u16)m16(p + 4), (u64)m32(p)); } break; }
    case 0x2fa: h = G(CreatePen, A(0), A(1), (u64)m32(p + 6)); make = true; break;
    case 0x2fc: { struct { u32 style, color; u64 hatch; } b = { (u32)a[0], m32(p + 2), (u64)(i64)a[3] }; h = G(CreateBrushIndirect, (u64)&b); make = true; break; }
    case 0x2fb: { u8 lf[60] = { 0 }; const i32 v[5] = { a[0], a[1], a[2], a[3], a[4] }; memcpy(lf, v, 20); memcpy(lf + 20, p + 10, 8); for (int i = 0; i < 31 && 18 + i < n * 2; i++) lf[28 + i] = p[18 + i]; h = G(CreateFontIndirectA, (u64)lf); make = true; break; }
    case 0x0f7: case 0x6ff: case 0x142: case 0x1f9: h = gdi_stock(5); make = true; break; // bảng màu, vùng, cọ hoạ tiết: chỉ giữ chỗ trong bảng
    case 0x12d: { const u64 o = play_obj(y, (u32)(u16)a[0]); if (o) G(SelectObject, dc, o); break; }
    case 0x1f0: { const u32 i = (u16)a[0]; if (i < y->objs && y->obj[i]) G(DeleteObject, y->obj[i]), y->obj[i] = 0; break; }
    default: break;
    }
#undef A
    if (make) { u32 i = 0; while (i < y->objs && y->obj[i]) i++; if (i < y->objs) y->obj[i] = h; else if (h) G(DeleteObject, h); } // ô trống đầu tiên
}
API(gdi32_PlayMetaFile) {
    const u64 dc = arg(c, 0); const Copy m = meta_copy(arg(c, 1), true); Play *y = m.p && dc_get(dc) ? calloc(1, sizeof(*y)) : NULL;
    if (!y) { free(m.p); set_err(c, 6); return 0; }
    y->dc = dc; y->objs = (u16)m16(m.p + 10); y->obj = calloc((size_t)y->objs + 1, 8);
    for (u64 at = 18, n; at + 6 <= m.n && (n = (u64)m32(m.p + at) * 2) >= 6 && n <= m.n - at && m16(m.p + at + 4); at += n) wmf_record(y, (u16)m16(m.p + at + 4), m.p + at + 6, (int)((n - 6) / 2));
    G(SelectObject, dc, gdi_stock(7)); G(SelectObject, dc, gdi_stock(0)); G(SelectObject, dc, gdi_stock(13));
    while (y->saved-- > 0) G(RestoreDC, dc, ~0ull);
    for (u32 i = 0; y->obj && i < y->objs; i++) if (y->obj[i]) G(DeleteObject, y->obj[i]);
    free(y->obj);
    free(y); free(m.p);
    return 1;
}
#undef G
#undef S
#endif
