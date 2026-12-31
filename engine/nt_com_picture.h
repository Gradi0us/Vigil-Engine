// Đối tượng ảnh của OLE (IPicture, IPersistStream): OleCreatePictureIndirect, OleLoadPicture. nt_com.c nạp tệp này sau phần IStream.
// WinForms đọc mọi con trỏ chuột riêng của nó qua đây.
#include "nt_anh.h"
enum { PIC_NONE = 0, PIC_BITMAP = 1, PIC_ICON = 3 }; // PICTYPE_*
typedef struct { u64 vt, vt2; _Atomic u32 ref; bool own; i16 type; int w, h; u64 handle, dc; u8 *raw; size_t n; } Pic; // raw: tệp ảnh gốc, để ghi lại đúng từng byte
#define PIC2(x) ((Pic *)((u8 *)(x) - 8))
u64 gui_icon_data(const u8 *b, size_t n, int want, bool cur); // nt_img.c
static u64 g32(const char *fn, int n, const u64 *a) { return guest_call(&self->cpu, api_address("gdi32", fn), n, a); }
static int himetric(int px) { return (int)(((i64)px * 2540 + 48) / 96); }
static void pic_empty(Pic *p) {
    if (p->own && p->handle) { if (p->type == PIC_ICON) u32fn("DestroyIcon", 1, &p->handle); else g32("DeleteObject", 1, &p->handle); }
    free(p->raw); p->raw = NULL; p->n = 0; p->handle = 0; p->type = PIC_NONE; p->w = p->h = 0;
}
static bool pic_measure(Pic *p) { // cỡ theo handle
    u64 bmp = p->handle, info[8] = { 0 };
    if (p->type == PIC_ICON) { if (!u32fn("GetIconInfo", 2, (u64[]){ p->handle, (u64)info })) return false; bmp = info[3] ? info[3] : info[2]; } // ICONINFO { fIcon, x, y, hbmMask, hbmColor }
    i32 b[8] = { 0 }; const bool ok = g32("GetObjectW", 3, (u64[]){ bmp, 32, (u64)b }); // BITMAP { loại, rộng, cao, ... }
    if (ok) p->w = b[1], p->h = p->type == PIC_ICON && !info[3] ? b[2] / 2 : b[2];
    if (p->type == PIC_ICON) for (int i = 2; i < 4; i++) if (info[i]) g32("DeleteObject", 1, &info[i]);
    return ok;
}
static u32 pic_set(Pic *p, u8 *raw, size_t n) { // nhận raw
    ImgRaw m; const bool ico = n > 6 && !raw[0] && !raw[1] && !raw[3] && (raw[2] == 1 || raw[2] == 2);
    pic_empty(p); p->raw = raw; p->n = n; p->own = true;
    if (ico) { p->handle = gui_icon_data(raw, n, 32, raw[2] == 2); p->type = PIC_ICON; }
    else if (img_kind(raw, n) && img_decode(raw, n, 0, &m)) {
        for (i64 i = 0; i < (i64)m.w * m.h; i++) if (m.px[i] >> 24 == 0) m.px[i] = 0xffffff; // chỗ trong suốt thành nền trắng
        p->handle = g32("CreateBitmap", 5, (u64[]){ (u64)m.w, (u64)m.h, 1, 32, (u64)m.px }); p->type = PIC_BITMAP;
        free(m.px); free(m.idx);
    }
    if (p->handle && pic_measure(p)) return S_OK;
    pic_empty(p); return 0x800A01E1u; // CTL_E_INVALIDPICTURE; WMF, EMF chưa có
}
static bool pic_read(void *s, void *b, u32 n) { u32 got = 0, all = 0; while (all < n) { const u64 a[3] = { (u64)b + all, n - all, (u64)&got }; got = 0; const u32 e = com_call(s, 3, 3, a); if (e >> 31 || !got) break; all += got; } return all == n; }
static u32 pic_load(Pic *p, void *s, u32 known) { // luồng: "lt\0\0" + số byte + tệp ảnh như IPersistStream::Save ghi, hoặc thẳng tệp ảnh
    u8 head[8]; if (!pic_read(s, head, 8)) return 0x80030009u;
    u8 *b = NULL; size_t n = 0;
    if (!memcmp(head, "lt\0\0", 4)) {
        const u32 k = *(u32 *)(void *)(head + 4); if (!k) { pic_empty(p); return S_OK; }
        if (k > 1u << 28 || !(b = malloc(k)) || !pic_read(s, b, k)) { free(b); return 0x80030009u; }
        n = k;
    } else {
        size_t cap = 4096; if (!(b = malloc(cap))) return E_OUTOFMEMORY;
        memcpy(b, head, 8); n = 8;
        for (;;) {
            if (n == cap) { u8 *q = cap < 1u << 28 ? realloc(b, cap *= 2) : NULL; if (!q) { free(b); return E_OUTOFMEMORY; } b = q; }
            u32 got = 0, want = (u32)(cap - n); if (known && known > n && known - n < want) want = known - (u32)n; else if (known && known <= n) break;
            const u64 a[3] = { (u64)b + n, want, (u64)&got };
            if (com_call(s, 3, 3, a) >> 31 || !got) break;
            n += got;
        }
    }
    return pic_set(p, b, n);
}
static const Guid IID_IPicture_ = { 0x7BF80980, 0xBF32, 0x101A, { 0x8B, 0xBB, 0, 0xAA, 0, 0x30, 0x0C, 0xAB } };
static u32 pic_qi(Pic *p, const Guid *g, u64 *out) {
    if (!out) return E_POINTER;
    Guid k = IID_IUnknown; *out = 0;
    if (!g) return E_INVALIDARG;
    if (guid_eq(g, &k) || guid_eq(g, &IID_IPicture_)) *out = (u64)&p->vt;
    else { k.a = 0x109; if (guid_eq(g, &k)) *out = (u64)&p->vt2; k.a = 0x10c; if (guid_eq(g, &k)) *out = (u64)&p->vt2; }
    if (!*out) return missing_iid(g);
    atomic_fetch_add(&p->ref, 1); return S_OK;
}
static u64 pic_drop(Pic *p) { const u32 n = atomic_fetch_sub(&p->ref, 1) - 1; if (!n) { pic_empty(p); free(p); } return n; }
F(pic_qi) { return pic_qi(P(Pic, 0), P(Guid, 1), P(u64, 2)); }
F(pic_add) { return atomic_fetch_add(&P(Pic, 0)->ref, 1) + 1; }
F(pic_rel) { return pic_drop(P(Pic, 0)); }
#define PICGET(name, T, v) F(name) { const Pic *p = P(Pic, 0); if (!arg(c, 1)) return E_POINTER; *P(T, 1) = (T)(v); return S_OK; }
PICGET(pic_handle, u32, p->handle) PICGET(pic_pal, u32, p->dc & 0) PICGET(pic_type, i16, p->type) PICGET(pic_w, i32, himetric(p->w)) PICGET(pic_h, i32, himetric(p->h))
PICGET(pic_dc, u64, p->dc) PICGET(pic_keep, i32, p->raw != NULL) PICGET(pic_attr, u32, p->type == PIC_ICON ? 2 : 0) // PICTURE_TRANSPARENT
F(pic_render) { // (this, dc, x, y, cx, cy, xSrc, ySrc, cxSrc, cySrc theo HIMETRIC gốc dưới trái, khung)
    const Pic *p = P(Pic, 0); const u64 dc = arg(c, 1); const i32 x = I32(2), y = I32(3), cx = I32(4), cy = I32(5); const i64 xs = I32(6), ys = I32(7), ws = I32(8), hs = I32(9);
    if (!cx || !cy || !ws || !hs) return 0x800A017Cu; // CTL_E_INVALIDPROPERTYVALUE
    const int W = himetric(p->w), H = himetric(p->h);
    if (p->type == PIC_ICON) return u32fn("DrawIconEx", 9, (u64[]){ dc, (u64)x, (u64)y, p->handle, (u64)cx, (u64)cy, 0, 0, 3 }) ? S_OK : 0x80004005u;
    if (p->type != PIC_BITMAP) return S_OK;
    const u64 mem = g32("CreateCompatibleDC", 1, &dc), old = g32("SelectObject", 2, (u64[]){ mem, p->handle });
    const u64 ok = g32("StretchBlt", 11, (u64[]){ dc, (u64)x, (u64)y, (u64)cx, (u64)cy, mem, (u64)(xs * p->w / W), (u64)((H - ys) * p->h / H), (u64)(ws * p->w / W), (u64)(-hs * p->h / H), 0xcc0020 });
    g32("SelectObject", 2, (u64[]){ mem, old }); g32("DeleteDC", 1, &mem);
    return ok ? S_OK : 0x80004005u;
}
F(pic_ok) { return S_OK; }
static u32 pic_write(void *s, const void *b, u32 n) { u32 put = 0; const u64 a[3] = { (u64)b, n, (u64)&put }; const u32 e = com_call(s, 4, 3, a); return e >> 31 ? e : put == n ? S_OK : 0x8003001Du; }
F(pic_save_file) { const Pic *p = P(Pic, 0); if (P(i32, 3)) *P(i32, 3) = 0; if (!p->raw) return E_NOTIMPL; const u32 e = pic_write(P(void, 1), p->raw, (u32)p->n); if (!e && P(i32, 3)) *P(i32, 3) = (i32)p->n; return e; }
F(ps_qi) { return pic_qi(PIC2(arg(c, 0)), P(Guid, 1), P(u64, 2)); }
F(ps_add) { return atomic_fetch_add(&PIC2(arg(c, 0))->ref, 1) + 1; }
F(ps_rel) { return pic_drop(PIC2(arg(c, 0))); }
F(ps_class) { if (!arg(c, 1)) return E_POINTER; *P(Guid, 1) = (Guid){ 0x0BE35204, 0x8F91, 0x11CE, { 0x9D, 0xE3, 0, 0xAA, 0, 0x4B, 0xB8, 0x51 } }; return S_OK; } // CLSID_StdPicture
F(ps_dirty) { return S_FALSE; }
F(ps_load) { return arg(c, 1) ? pic_load(PIC2(arg(c, 0)), P(void, 1), 0) : E_POINTER; }
F(ps_save) { const Pic *p = PIC2(arg(c, 0)); if (p->type && !p->raw) return E_NOTIMPL; const u32 h[2] = { 0x746c, (u32)p->n }; const u32 e = pic_write(P(void, 1), h, 8); return e || !p->n ? e : pic_write(P(void, 1), p->raw, (u32)p->n); }
F(ps_max) { if (!arg(c, 1)) return E_POINTER; *P(u64, 1) = 8 + PIC2(arg(c, 0))->n; return S_OK; }
static Pic *pic_new(void) {
    static const ApiFn a[] = { f_pic_qi, f_pic_add, f_pic_rel, f_pic_handle, f_pic_pal, f_pic_type, f_pic_w, f_pic_h, f_pic_render, NULL, f_pic_dc, NULL, f_pic_keep, f_pic_ok, f_pic_ok, f_pic_save_file, f_pic_attr };
    static const ApiFn b[] = { f_ps_qi, f_ps_add, f_ps_rel, f_ps_class, f_ps_dirty, f_ps_load, f_ps_save, f_ps_max };
    Pic *p = calloc(1, sizeof *p); if (!p) return NULL;
    p->vt = com_vtable("IPicture", a, 17); p->vt2 = com_vtable("IPersistStream", b, 8); atomic_init(&p->ref, 1); return p;
}
static u32 pic_give(Pic *p, u32 e, const Guid *iid, u64 *out) { if (!e) e = pic_qi(p, iid, out); pic_drop(p); return e; }
F(OleCreatePictureIndirect) { // PICTDESC { cỡ, loại, handle, ... }; NULL: ảnh rỗng để nạp sau
    const u32 *d = P(u32, 0); u64 *out = P(u64, 3); if (!out) return E_POINTER;
    *out = 0; Pic *p = pic_new(); if (!p) return E_OUTOFMEMORY;
    if (d && d[1] != PIC_NONE) {
        if (d[1] != PIC_BITMAP && d[1] != PIC_ICON) { pic_drop(p); return E_NOTIMPL; } // PICTYPE_METAFILE, PICTYPE_ENHMETAFILE
        p->type = (i16)d[1]; memcpy(&p->handle, d + 2, 8); if (!pic_measure(p)) { p->handle = 0; pic_drop(p); return E_INVALIDARG; }
        p->own = U32(2);
    }
    return pic_give(p, S_OK, P(Guid, 1), out);
}
F(OleLoadPicture) { // (luồng, số byte hoặc 0, giữ dạng gốc, iid, kết quả)
    u64 *out = P(u64, 4); if (!out || !arg(c, 0)) return E_POINTER;
    *out = 0; Pic *p = pic_new(); if (!p) return E_OUTOFMEMORY;
    return pic_give(p, pic_load(p, P(void, 0), U32(1)), P(Guid, 3), out);
}
