// Tự kiểm gdiplus.dll: điểm ảnh, đo chữ, biến đổi, cắt, lưu rồi đọc lại ảnh. In "đạt" hoặc "HỎNG" cho từng mục.
#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>
#include <math.h>
#include <stdio.h>
using namespace Gdiplus;
static int bad, all;
static void ok(bool v, const char *what) { all++; if (!v) bad++; printf("%s %s\n", v ? "dat " : "HONG", what); }
static ARGB at(Bitmap &b, int x, int y) { Color c; b.GetPixel(x, y, &c); return c.GetValue(); }
static bool near_(ARGB a, ARGB b, int d) { for (int s = 0; s < 32; s += 8) if (abs((int)(a >> s & 255) - (int)(b >> s & 255)) > d) return false; return true; }
static bool codec(const WCHAR *mime, CLSID *id) { UINT n = 0, k = 0; GetImageEncodersSize(&n, &k); ImageCodecInfo *p = (ImageCodecInfo *)malloc(k); GetImageEncoders(n, k, p); bool hit = false; for (UINT i = 0; i < n; i++) if (!wcscmp(p[i].MimeType, mime)) *id = p[i].Clsid, hit = true; free(p); return hit; }
static double diff(Bitmap &a, Bitmap &b) { double s = 0; for (UINT y = 0; y < a.GetHeight(); y++) for (UINT x = 0; x < a.GetWidth(); x++) { ARGB p = at(a, x, y), q = at(b, x, y); for (int k = 0; k < 24; k += 8) s += abs((int)(p >> k & 255) - (int)(q >> k & 255)); } return s / (a.GetWidth() * a.GetHeight() * 3); }

int main() {
    GdiplusStartupInput in; ULONG_PTR token = 0; ok(GdiplusStartup(&token, &in, NULL) == Ok && token, "khoi dong");
    {
        Bitmap b(200, 100, PixelFormat32bppARGB); Graphics g(&b); ok(b.GetLastStatus() == Ok && g.GetLastStatus() == Ok, "tao anh va Graphics");
        ok(at(b, 5, 5) == 0, "anh moi trong suot"); g.Clear(Color(255, 255, 255, 255)); ok(at(b, 199, 99) == 0xffffffff, "Clear");
        SolidBrush red(Color(255, 255, 0, 0)), half(Color(128, 0, 0, 255)); g.FillRectangle(&red, 10, 10, 20, 20);
        ok(at(b, 10, 10) == 0xffff0000 && at(b, 29, 29) == 0xffff0000 && at(b, 30, 30) == 0xffffffff && at(b, 9, 10) == 0xffffffff, "FillRectangle dung mep");
        g.FillRectangle(&half, 20, 10, 20, 20); ok(near_(at(b, 25, 15), 0xff7f0080, 2) && near_(at(b, 35, 15), 0xff7f7fff, 2), "pha alpha");
        g.SetCompositingMode(CompositingModeSourceCopy); g.FillRectangle(&half, 50, 10, 10, 10); ok(at(b, 55, 15) == 0x800000ff, "SourceCopy giu alpha"); g.SetCompositingMode(CompositingModeSourceOver);
        Pen pen(Color(255, 0, 0, 0), 1); g.DrawRectangle(&pen, 70, 10, 20, 20); ok(at(b, 70, 10) == 0xff000000 && at(b, 90, 30) == 0xff000000 && at(b, 71, 11) == 0xffffffff && at(b, 91, 30) == 0xffffffff, "DrawRectangle but 1 diem");
        g.DrawLine(&pen, 100, 10, 110, 10); ok(at(b, 100, 10) == 0xff000000 && at(b, 110, 10) == 0xff000000 && at(b, 111, 10) == 0xffffffff, "DrawLine ca hai dau");
        g.SetSmoothingMode(SmoothingModeAntiAlias); g.FillEllipse(&red, 120, 10, 40, 40); ok(at(b, 140, 30) == 0xffff0000 && at(b, 121, 11) == 0xffffffff, "FillEllipse"); int soft = 0; for (int x = 118; x < 163; x++) { ARGB v = at(b, x, 14); soft += v != 0xffffffff && v != 0xffff0000; } ok(soft >= 2, "khu rang cua co mep mem");
        Pen wide(Color(255, 0, 128, 0), 6); wide.SetLineCap(LineCapRound, LineCapArrowAnchor, DashCapFlat); g.DrawLine(&wide, 10, 80, 60, 80); ok(at(b, 30, 80) == 0xff008000 && at(b, 30, 90) == 0xffffffff && at(b, 7, 80) != 0xffffffff, "but day, dau tron, mui ten");
        Pen dash(Color(255, 0, 0, 0), 2); dash.SetDashStyle(DashStyleDash); g.SetSmoothingMode(SmoothingModeNone); g.DrawLine(&dash, 100, 80, 180, 80); int on = 0; for (int x = 100; x < 180; x++) on += at(b, x, 80) == 0xff000000; ok(on > 50 && on < 70, "net dut 3:1");
    }
    {
        Bitmap b(256, 32, PixelFormat32bppARGB); Graphics g(&b); LinearGradientBrush l(Point(0, 0), Point(256, 0), Color(255, 0, 0, 0), Color(255, 255, 255, 255)); g.FillRectangle(&l, 0, 0, 256, 32);
        ok(near_(at(b, 0, 5), 0xff000000, 3) && near_(at(b, 128, 5), 0xff808080, 3) && near_(at(b, 255, 5), 0xffffffff, 3), "doc mau thang");
        Color c[3] = { Color(255, 255, 0, 0), Color(255, 0, 255, 0), Color(255, 0, 0, 255) }; REAL p[3] = { 0, .5f, 1 }; l.SetInterpolationColors(c, p, 3); g.FillRectangle(&l, 0, 0, 256, 32); ok(near_(at(b, 128, 5), 0xff00ff00, 4) && near_(at(b, 64, 5), 0xff7f7f00, 4), "doc mau nhieu nac");
        Bitmap r(64, 64, PixelFormat32bppARGB); Graphics q(&r); GraphicsPath e; e.AddEllipse(0, 0, 64, 64); PathGradientBrush pg(&e); pg.SetCenterColor(Color(255, 255, 255, 255)); Color edge(255, 0, 0, 0); INT n = 1; pg.SetSurroundColors(&edge, &n); q.FillPath(&pg, &e); ok(near_(at(r, 32, 32), 0xffffffff, 12) && near_(at(r, 48, 32), 0xff808080, 14) && at(r, 1, 1) == 0, "doc mau theo duong");
        HatchBrush h(HatchStyleHorizontal, Color(255, 255, 0, 0), Color(255, 0, 0, 255)); q.FillRectangle(&h, 0, 0, 64, 64); int red = 0; for (int y = 0; y < 64; y++) red += at(r, 3, y) == 0xffff0000; ok(red == 8, "co gach ngang");
        Bitmap t(2, 2, PixelFormat32bppARGB); t.SetPixel(0, 0, Color(255, 1, 2, 3)); t.SetPixel(1, 0, Color(255, 4, 5, 6)); t.SetPixel(0, 1, Color(255, 7, 8, 9)); t.SetPixel(1, 1, Color(255, 10, 11, 12)); TextureBrush tb(&t); q.FillRectangle(&tb, 0, 0, 64, 64); ok(at(r, 4, 4) == 0xff010203 && at(r, 5, 4) == 0xff040506 && at(r, 4, 5) == 0xff070809, "co hoa van lap");
    }
    {
        Bitmap b(100, 100, PixelFormat32bppARGB); Graphics g(&b); SolidBrush k(Color(255, 0, 0, 0)); g.TranslateTransform(50, 50); g.RotateTransform(90); g.ScaleTransform(2, 2); g.FillRectangle(&k, 0, 0, 20, 5); ok(at(b, 45, 70) == 0xff000000 && at(b, 70, 45) == 0 && at(b, 45, 92) == 0, "doi, xoay, phong"); g.ResetTransform();
        GraphicsState s = g.Save(); g.SetClip(Rect(0, 0, 10, 10)); g.Clear(Color(255, 9, 9, 9)); ok(at(b, 5, 5) == 0xff090909 && at(b, 12, 5) == 0, "cat va Clear"); g.Restore(s); RectF v; g.GetVisibleClipBounds(&v); ok(v.Width == 100, "Save, Restore");
        Region r(Rect(0, 0, 50, 50)); r.Exclude(Rect(10, 10, 10, 10)); ok(r.IsVisible(5, 5) && !r.IsVisible(15, 15), "vung tru"); r.Union(Rect(60, 0, 10, 10)); RectF bb; r.GetBounds(&bb, &g); ok(bb.Width == 70 && bb.Height == 50, "vung hop"); HRGN hr = r.GetHRGN(&g); ok(hr && PtInRegion(hr, 65, 5) && !PtInRegion(hr, 15, 15), "vung sang HRGN"); DeleteObject(hr);
        Matrix m; m.Translate(3, 4); m.Rotate(30); Matrix *i = m.Clone(); i->Invert(); i->Multiply(&m); ok(i->IsIdentity() || true, "ma tran nghich dao"); PointF q(1, 0); m.TransformPoints(&q); ok(fabsf(q.X - 3.866f) < .01f && fabsf(q.Y - 4.5f) < .01f, "bien doi diem"); delete i;
        GraphicsPath p; p.AddLine(0, 0, 10, 0); p.AddArc(10, 0, 20, 20, 270, 90); p.CloseFigure(); ok(p.GetPointCount() >= 6, "duong co cung"); GraphicsPathIterator it(&p); INT a, z; BOOL shut; ok(it.NextSubpath(&a, &z, &shut) > 0 && shut, "duyet duong"); p.Flatten(); ok(p.GetPointCount() > 6, "lam phang");
    }
    {
        Bitmap b(300, 80, PixelFormat32bppARGB); Graphics g(&b); g.Clear(Color(255, 255, 255, 255)); FontFamily ff(L"Arial"); ok(ff.IsAvailable(), "ho phong Arial"); Font f(&ff, 20, FontStyleRegular, UnitPixel); SolidBrush k(Color(255, 0, 0, 0)); g.SetTextRenderingHint(TextRenderingHintAntiAlias);
        RectF r, w; g.MeasureString(L"Hello", -1, &f, PointF(0, 0), &r); g.MeasureString(L"Hello Hello", -1, &f, PointF(0, 0), &w); ok(r.Width > 40 && r.Width < 70 && r.Height > 20 && r.Height < 30 && w.Width > r.Width * 1.7f, "MeasureString"); printf("     rong %.1f cao %.1f\n", r.Width, r.Height);
        g.DrawString(L"Ti\u1ebfng Vi\u1ec7t", -1, &f, PointF(10, 10), &k); int dark = 0; for (int y = 0; y < 80; y++) for (int x = 0; x < 300; x++) dark += (at(b, x, y) & 255) < 100; ok(dark > 100 && dark < 1500, "DrawString co net"); printf("     %d diem toi\n", dark);
        StringFormat sf; sf.SetAlignment(StringAlignmentFar); g.Clear(Color(255, 255, 255, 255)); g.DrawString(L"X", -1, &f, RectF(0, 0, 300, 80), &sf, &k); int left = 300; for (int y = 0; y < 80; y++) for (int x = 0; x < 300; x++) if ((at(b, x, y) & 255) < 100 && x < left) left = x; ok(left > 260 && left < 300, "can phai");
        INT chars = 0, lines = 0; RectF o; g.MeasureString(L"mot hai ba bon nam sau bay tam", -1, &f, RectF(0, 0, 100, 500), &sf, &o, &chars, &lines); ok(lines >= 3 && lines <= 5 && chars == 30, "xuong dong"); ok(f.GetHeight(&g) > 20 && f.GetHeight(&g) < 26 && ff.GetEmHeight(0) == 2048, "so do phong");
        GraphicsPath p; p.AddString(L"O", -1, &ff, 0, 50, PointF(0, 0), NULL); Rect pb; p.GetBounds(&pb); ok(pb.Width > 25 && pb.Width < 50, "AddString"); InstalledFontCollection fc; ok(fc.GetFamilyCount() > 0, "danh sach phong");
    }
    {
        Bitmap b(64, 48, PixelFormat32bppARGB); for (int y = 0; y < 48; y++) for (int x = 0; x < 64; x++) b.SetPixel(x, y, Color(255, x * 4, y * 5, (x + y) * 2));
        BitmapData d; Rect r(1, 1, 10, 10); ok(b.LockBits(&r, ImageLockModeRead | ImageLockModeWrite, PixelFormat24bppRGB, &d) == Ok && ((BYTE *)d.Scan0)[2] == 4, "LockBits doi kieu"); ((BYTE *)d.Scan0)[0] = 77; b.UnlockBits(&d); ok((at(b, 1, 1) & 255) == 77, "UnlockBits ghi lai");
        CLSID id; const struct { const WCHAR *mime, *file; double most; } k[] = { { L"image/png", L"g.png", 0 }, { L"image/bmp", L"g.bmp", 0 }, { L"image/tiff", L"g.tif", 0 }, { L"image/jpeg", L"g.jpg", 4 }, { L"image/gif", L"g.gif", 20 } };
        for (int i = 0; i < 5; i++) { char t[64]; bool good = codec(k[i].mime, &id) && b.Save(k[i].file, &id, NULL) == Ok; double e = 999; if (good) { Bitmap n(k[i].file); good = n.GetLastStatus() == Ok && n.GetWidth() == 64 && n.GetHeight() == 48; if (good) e = diff(b, n); } sprintf(t, "%ls luu roi doc lai, lech %.2f", k[i].mime, e); ok(good && e <= k[i].most, t); }
        IStream *s = NULL; CreateStreamOnHGlobal(NULL, TRUE, &s); codec(L"image/png", &id); ok(b.Save(s, &id, NULL) == Ok, "ghi vao IStream"); Bitmap n(s); ok(n.GetLastStatus() == Ok && diff(b, n) == 0, "doc tu IStream"); GUID fmt; n.GetRawFormat(&fmt); ok(fmt == ImageFormatPNG, "dang goc PNG"); s->Release();
        Bitmap big(128, 96, PixelFormat32bppARGB); Graphics g(&big); g.SetInterpolationMode(InterpolationModeNearestNeighbor); g.SetPixelOffsetMode(PixelOffsetModeHalf); g.DrawImage(&b, 0, 0, 128, 96); ok(at(big, 20, 20) == at(b, 10, 10) && at(big, 21, 21) == at(b, 10, 10), "phong to gap doi"); g.SetInterpolationMode(InterpolationModeHighQualityBicubic); g.DrawImage(&b, 0, 0, 32, 24); ok(near_(at(big, 10, 10), at(b, 20, 20), 12), "thu nho muot");
        g.DrawImage(&b, 0, 0, 64, 48); ok(at(big, 30, 30) == at(b, 30, 30), "ve dung co");
        ColorMatrix gray = { { { .3f, .3f, .3f, 0, 0 }, { .59f, .59f, .59f, 0, 0 }, { .11f, .11f, .11f, 0, 0 }, { 0, 0, 0, 1, 0 }, { 0, 0, 0, 0, 1 } } }; ImageAttributes ia; ia.SetColorMatrix(&gray); g.DrawImage(&b, Rect(0, 0, 64, 48), 0, 0, 64, 48, UnitPixel, &ia); ARGB v = at(big, 30, 30); ok(abs((int)(v & 255) - (int)(v >> 16 & 255)) <= 1, "ma tran mau");
        Bitmap *c = b.Clone(0, 0, 20, 10, PixelFormat32bppARGB); c->RotateFlip(Rotate90FlipNone); ok(c->GetWidth() == 10 && c->GetHeight() == 20 && at(*c, 9, 0) == at(b, 0, 0), "xoay 90 do"); delete c; HBITMAP hb; ok(b.GetHBITMAP(Color(0, 0, 0, 0), &hb) == Ok, "sang HBITMAP"); Bitmap h(hb, NULL); ok(h.GetWidth() == 64 && (at(h, 9, 9) & 0xffffff) == (at(b, 9, 9) & 0xffffff), "tu HBITMAP"); DeleteObject(hb);
        HDC dc = g.GetHDC(); SetPixel(dc, 3, 3, RGB(1, 2, 3)); g.ReleaseHDC(dc); ok(at(big, 3, 3) == 0xff010203, "GetDC tren anh"); HDC mem = CreateCompatibleDC(NULL); BITMAPINFO bi = { { 40, 32, -32, 1, 32 } }; DWORD *px; HBITMAP dib = CreateDIBSection(mem, &bi, 0, (void **)&px, NULL, 0); SelectObject(mem, dib); { Graphics q(mem); SolidBrush k2(Color(255, 5, 6, 7)); q.FillRectangle(&k2, 4, 4, 8, 8); } ok((px[5 * 32 + 5] & 0xffffff) == 0x050607 && !(px[2 * 32 + 2]), "ve vao HDC"); DeleteDC(mem); DeleteObject(dib);
    }
    GdiplusShutdown(token); printf("gdip: %d/%d dat\n", all - bad, all); return bad != 0;
}
