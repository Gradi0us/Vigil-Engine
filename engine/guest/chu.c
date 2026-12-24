// Tự kiểm phần chữ: chọn phông, số đo, hình chữ, canh lề, DrawText, chữ Việt. Mỗi mục in "ok" hoặc "SAI", mã thoát là số mục sai.
//   x86_64-w64-mingw32-gcc -O2 -static -mwindows chu.c -o chu.exe -lgdi32 -luser32
// Vẽ xong một trang chữ mẫu thì thoát; "chu.exe xem" để cửa sổ mở. Mọi phép so đều lấy số trong chính tệp phông, nên chạy được với phông nào cũng được.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <math.h>
#include <stdarg.h>
#include <stdlib.h>

static int fails, checks;
static HANDLE out;
static void say(const char *fmt, ...) { char b[1100]; va_list v; va_start(v, fmt); int n = wvsprintfA(b, fmt, v); va_end(v); DWORD w; WriteFile(out, b, n, &w, NULL); }
static void check(BOOL ok, const char *name) { checks++; if (!ok) fails++; say("%s %s\n", ok ? "ok " : "SAI", name); }

enum { W = 640, H = 200 };
static HDC dc; static DWORD *px;
static HFONT font(const char *face, int height, int weight, BOOL italic) { return CreateFontA(height, 0, 0, 0, weight, italic, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, face); }
static void white(void) { PatBlt(dc, 0, 0, W, H, WHITENESS); }
static RECT ink(int l, int t, int r, int b) { // hình bao của các điểm sẫm hơn nửa
    RECT o = { r, b, l, t };
    for (int y = t; y < b; y++) for (int x = l; x < r; x++) if ((px[y * W + x] >> 8 & 255) < 128) { if (x < o.left) o.left = x; if (x >= o.right) o.right = x + 1; if (y < o.top) o.top = y; if (y >= o.bottom) o.bottom = y + 1; }
    return o;
}
static int be16(const BYTE *p) { return (short)(p[0] << 8 | p[1]); }

static int font_total, viet_total, japan_total;
static int CALLBACK count_font(const LOGFONTW *lf, const TEXTMETRICW *tm, DWORD type, LPARAM lp) { (void)tm; (void)type; (void)lp; font_total++; viet_total += lf->lfCharSet == VIETNAMESE_CHARSET; japan_total += lf->lfCharSet == SHIFTJIS_CHARSET; return 1; }
static int CALLBACK find_style(const LOGFONTA *lf, const TEXTMETRICA *tm, DWORD type, LPARAM lp) { (void)type; if (tm->tmWeight >= 600 && !lstrcmpiA(lf->lfFaceName, "Arial")) *(int *)lp = 1; return 1; }

static void test_metrics(void) {
    LOGFONTW all = { .lfCharSet = DEFAULT_CHARSET };
    EnumFontFamiliesExW(dc, &all, (FONTENUMPROCW)count_font, 0, 0);
    LOGFONTA arial = { .lfCharSet = DEFAULT_CHARSET, .lfFaceName = "Arial" }; int bold = 0;
    EnumFontFamiliesExA(dc, &arial, (FONTENUMPROCA)find_style, (LPARAM)&bold, 0);
    say("     %d dòng phông, %d có tiếng Việt, %d có tiếng Nhật\n", font_total, viet_total, japan_total);
    check(font_total > 0 && viet_total > 0 && bold, "EnumFontFamiliesEx thấy phông có tiếng Việt và Arial đậm");
    static const char *const faces[] = { "Arial", "Times New Roman", "Courier New", "Tahoma", "Segoe UI", "Verdana", "Calibri" };
    BOOL em = TRUE, cell = TRUE, sum = TRUE, wide = TRUE; int worst = 0;
    for (int f = 0; f < 7; f++) for (int size = 8; size <= 40; size += size < 24 ? 1 : 4) {
        HFONT a = font(faces[f], -size, 400, FALSE), b = font(faces[f], size + 6, 400, FALSE); HGDIOBJ old = SelectObject(dc, a); TEXTMETRICA t;
        GetTextMetricsA(dc, &t);
        em &= abs(t.tmHeight - t.tmInternalLeading - size) <= 1;
        sum &= t.tmAscent + t.tmDescent == t.tmHeight && t.tmAveCharWidth > 0 && t.tmMaxCharWidth >= t.tmAveCharWidth;
        // bề rộng từng chữ phải bằng số trong bảng hmtx nhân tỉ lệ, lệch không quá một điểm
        BYTE head[54], hhea[36]; WORD gid[95]; char s[95]; int w[95];
        for (int i = 0; i < 95; i++) s[i] = (char)(32 + i);
        if (GetFontData(dc, 0x64616568, 0, head, 54) == 54 && GetFontData(dc, 0x61656868, 0, hhea, 36) == 36 && GetGlyphIndicesA(dc, s, 95, gid, 0) == 95 && GetCharWidth32A(dc, 32, 126, w)) {
            const int upem = be16(head + 18), many = (WORD)be16(hhea + 34);
            for (int i = 0; i < 95; i++) { BYTE q[2]; GetFontData(dc, 0x78746d68, (gid[i] < many ? gid[i] : many - 1) * 4, q, 2); const int want = (int)((double)(WORD)be16(q) * size / upem + .5), d = abs(w[i] - want); if (d > worst) worst = d; wide &= d <= 1; }
        } else wide = FALSE;
        SelectObject(dc, b);
        GetTextMetricsA(dc, &t);
        cell &= t.tmHeight <= size + 6 && t.tmHeight >= size + 4;
        SelectObject(dc, old); DeleteObject(a); DeleteObject(b);
    }
    check(em, "lfHeight âm là cỡ em: tmHeight trừ tmInternalLeading");
    check(cell, "lfHeight dương là chiều cao cả ô");
    check(sum, "tmAscent cộng tmDescent bằng tmHeight");
    check(wide, "bề rộng 95 chữ ở 21 cỡ, 7 phông lệch không quá một điểm so với bảng hmtx");
    say("     lệch nhiều nhất %d điểm\n", worst);
    HFONT m = font("Courier New", -16, 400, FALSE); HGDIOBJ old = SelectObject(dc, m); SIZE a, b; TEXTMETRICA t; char name[64];
    GetTextExtentPoint32A(dc, "iiiiiiiiii", 10, &a); GetTextExtentPoint32A(dc, "WWWWWWWWWW", 10, &b); GetTextMetricsA(dc, &t); GetTextFaceA(dc, 64, name);
    check(a.cx == b.cx && a.cx == 10 * t.tmAveCharWidth && !(t.tmPitchAndFamily & TMPF_FIXED_PITCH) && !lstrcmpA(name, "Courier New"), "Courier New đều cỡ");
    SelectObject(dc, old); DeleteObject(m);
    m = font("Arial", -20, 400, FALSE); old = SelectObject(dc, m);
    GetTextExtentPoint32W(dc, L"Tiếng Việt", 10, &a);
    int fit = 0, dx[10];
    GetTextExtentExPointW(dc, L"Tiếng Việt", 10, a.cx / 2, &fit, dx, &b);
    BOOL up = TRUE; for (int i = 1; i < fit; i++) up &= dx[i] > dx[i - 1];
    check(b.cx == a.cx && fit >= 3 && fit <= 6 && dx[fit - 1] <= a.cx / 2 && up, "GetTextExtentExPoint đếm số chữ vừa khung");
    ABC abc[3]; int adv[3];
    GetCharABCWidthsW(dc, 'f', 'h', abc); GetCharWidth32W(dc, 'f', 'h', adv);
    check(abc[0].abcA + (int)abc[0].abcB + abc[0].abcC == adv[0] && abc[2].abcA + (int)abc[2].abcB + abc[2].abcC == adv[2] && abc[1].abcB > 0, "A + B + C bằng bề rộng chữ");
    UINT need = GetOutlineTextMetricsW(dc, 0, NULL);
    OUTLINETEXTMETRICW *o = calloc(1, need + 8);
    check(need > sizeof(*o) && GetOutlineTextMetricsW(dc, need, o) == need && o->otmEMSquare >= 256 && !lstrcmpiW((WCHAR *)((char *)o + (DWORD_PTR)o->otmpFamilyName), L"Arial") && o->otmTextMetrics.tmHeight == b.cy, "GetOutlineTextMetrics");
    free(o);
    SelectObject(dc, old); DeleteObject(m);
}

// Diện tích của nét viền GGO_NATIVE, theo điểm ảnh. Phải khớp với tổng độ phủ của ảnh xám.
static double fx(const FIXED *f) { return f->value + f->fract / 65536.; }
static double outline_area(const BYTE *p, DWORD n) {
    double all = 0;
    for (const BYTE *end = p + n; p < end;) {
        const TTPOLYGONHEADER *h = (const TTPOLYGONHEADER *)p; const BYTE *q = p + sizeof(*h), *stop = p + h->cb;
        double x = fx(&h->pfxStart.x), y = fx(&h->pfxStart.y), sx = x, sy = y;
        while (q < stop) {
            const TTPOLYCURVE *k = (const TTPOLYCURVE *)q; const POINTFX *a = k->apfx;
#define GO(X, Y) do { double nx = (X), ny = (Y); all += x * ny - nx * y; x = nx; y = ny; } while (0)
            if (k->wType == TT_PRIM_LINE) for (int i = 0; i < k->cpfx; i++) GO(fx(&a[i].x), fx(&a[i].y));
            else for (int i = 0, step = k->wType == TT_PRIM_QSPLINE ? 1 : 3; i + step <= k->cpfx - (step == 1); i += step) {
                double p0x = x, p0y = y, c1x = fx(&a[i].x), c1y = fx(&a[i].y), c2x, c2y, ex, ey;
                if (step == 1) { ex = fx(&a[i + 1].x); ey = fx(&a[i + 1].y); if (i + 2 < k->cpfx) ex = (ex + c1x) / 2, ey = (ey + c1y) / 2; c2x = ex + (c1x - ex) * 2 / 3; c2y = ey + (c1y - ey) * 2 / 3; c1x = p0x + (c1x - p0x) * 2 / 3; c1y = p0y + (c1y - p0y) * 2 / 3; }
                else c2x = fx(&a[i + 1].x), c2y = fx(&a[i + 1].y), ex = fx(&a[i + 2].x), ey = fx(&a[i + 2].y);
                for (int s = 1; s <= 16; s++) { double t = s / 16., u = 1 - t; GO(u * u * u * p0x + 3 * u * u * t * c1x + 3 * u * t * t * c2x + t * t * t * ex, u * u * u * p0y + 3 * u * u * t * c1y + 3 * u * t * t * c2y + t * t * t * ey); }
            }
            q += sizeof(WORD) * 2 + k->cpfx * sizeof(POINTFX);
        }
        GO(sx, sy);
        p = stop;
    }
    return fabs(all / 2);
}
static void test_outline(void) {
    static const MAT2 one = { { 0, 1 }, { 0, 0 }, { 0, 0 }, { 0, 1 } };
    HFONT f = font("Times New Roman", -120, 400, FALSE); HGDIOBJ old = SelectObject(dc, f); GLYPHMETRICS g, g2; BOOL area = TRUE, box = TRUE, bits = TRUE; double worst = 0;
    static BYTE a[200000], b[200000];
    for (const WCHAR *s = L"ABgo&8ạềỗ"; *s; s++) {
        DWORD n = GetGlyphOutlineW(dc, *s, GGO_NATIVE, &g, sizeof(a), a, &one), m = GetGlyphOutlineW(dc, *s, GGO_GRAY8_BITMAP, &g2, sizeof(b), b, &one); double cover = 0;
        if (n == GDI_ERROR || m == GDI_ERROR || !n || !m) { area = FALSE; continue; }
        const int row = (g2.gmBlackBoxX + 3) & ~3;
        for (UINT y = 0; y < g2.gmBlackBoxY; y++) for (UINT x = 0; x < g2.gmBlackBoxX; x++) cover += b[y * row + x] / 64.;
        const double want = outline_area(a, n), d = fabs(cover - want) / want;
        if (d > worst) worst = d;
        area &= d < .02;
        box &= g2.gmptGlyphOrigin.y > 0 && g2.gmCellIncX > 0 && m == row * g2.gmBlackBoxY;
        m = GetGlyphOutlineW(dc, *s, GGO_BITMAP, &g2, sizeof(b), b, &one);
        int on = 0; const int r1 = (g2.gmBlackBoxX + 31) / 32 * 4;
        for (UINT y = 0; y < g2.gmBlackBoxY; y++) for (UINT x = 0; x < g2.gmBlackBoxX; x++) on += b[y * r1 + x / 8] >> (7 - x % 8) & 1;
        bits &= fabs(on - want) / want < .06;
    }
    check(area, "tổng độ phủ GGO_GRAY8_BITMAP khớp diện tích nét viền GGO_NATIVE (dưới 2%)");
    say("     lệch nhiều nhất %d phần vạn\n", (int)(worst * 10000));
    check(box && bits, "GLYPHMETRICS, GGO_BITMAP");
    check(GetGlyphOutlineW(dc, ' ', GGO_GRAY8_BITMAP, &g, 0, NULL, &one) == 0 && g.gmCellIncX > 0, "khoảng trắng không có hình nhưng có bề rộng");
    SelectObject(dc, old); DeleteObject(f);
}

static const WCHAR viet[] = L"àáảãạăằắẳẵặâầấẩẫậèéẻẽẹêềếểễệìíỉĩịòóỏõọôồốổỗộơờớởỡợùúủũụưừứửữựỳýỷỹỵđÀÁẢÃẠĂẰẮẲẴẶÂẦẤẨẪẬÈÉẺẼẸÊỀẾỂỄỆÌÍỈĨỊÒÓỎÕỌÔỒỐỔỖỘƠỜỚỞỠỢÙÚỦŨỤƯỪỨỬỮỰỲÝỶỸỴĐ";
static const char plain[] = "aaaaaaaaaaaaaaaaaeeeeeeeeeeeiiiiiooooooooooooooooouuuuuuuuuuuyyyyydAAAAAAAAAAAAAAAAAEEEEEEEEEEEIIIIIOOOOOOOOOOOOOOOOOUUUUUUUUUUUYYYYYD";
static void test_viet(void) {
    static DWORD keep[134][40 * 40];
    static const char *const faces[] = { "Arial", "Times New Roman", "Segoe UI", "MS Gothic" };
    for (int f = 0; f < 4; f++) {
        HFONT h = font(faces[f], -26, 400, FALSE); HGDIOBJ old = SelectObject(dc, h); int empty = 0, same = 0, twins = 0; char name[96];
        const int n = lstrlenW(viet);
        for (int i = 0; i < n; i++) {
            DWORD base[40 * 40]; WCHAR b = (BYTE)plain[i]; int on = 0, diff = 0;
            white(); TextOutW(dc, 4, 2, &b, 1);
            for (int y = 0; y < 40; y++) for (int x = 0; x < 40; x++) base[y * 40 + x] = px[y * W + x] & 0xffffff;
            white(); TextOutW(dc, 4, 2, &viet[i], 1);
            for (int y = 0; y < 40; y++) for (int x = 0; x < 40; x++) { const DWORD v = keep[i][y * 40 + x] = px[y * W + x] & 0xffffff; on += v != 0xffffff; diff += v != base[y * 40 + x]; }
            empty += on < 8; same += diff < 3;
            for (int k = 0; k < i; k++) twins += !memcmp(keep[k], keep[i], sizeof(keep[0]));
        }
        wsprintfA(name, "%d chữ Việt có dấu đều có hình riêng: %s", n, faces[f]);
        check(n == 134 && !empty && !same && !twins, name);
        if (empty || same || twins) say("      trống %d, giống chữ gốc %d, trùng nhau %d\n", empty, same, twins);
        SelectObject(dc, old); DeleteObject(h);
    }
    HFONT h = font("Arial", -26, 400, FALSE); HGDIOBJ old = SelectObject(dc, h); SIZE a, b;
    static DWORD one[40 * W];
    GetTextExtentPoint32W(dc, L"Việt", 4, &a); GetTextExtentPoint32W(dc, L"Vie\x323\x302t", 6, &b);
    white(); TextOutW(dc, 4, 2, L"Việt", 4); memcpy(one, px, sizeof(one));
    white(); TextOutW(dc, 4, 2, L"Vie\x323\x302t", 6);
    check(a.cx == b.cx && !memcmp(one, px, sizeof(one)), "dấu tổ hợp rời hiện giống hệt chữ dựng sẵn");
    int other = 0;
    for (const WCHAR *s = L"ΩЖ漢あ한→"; *s; s++) { DWORD box = 0, on = 0; white(); TextOutW(dc, 4, 2, s, 1); for (int i = 0; i < 40; i++) for (int x = 0; x < 40; x++) on += (px[i * W + x] & 0xffffff) != 0xffffff; (void)box; other += on > 20; }
    say("     %d trong 6 chữ Hy Lạp, Ki-rin, Hán, Nhật, Hàn, mũi tên có hình\n", other);
    check(other >= 2, "mượn chữ từ phông khác");
    SelectObject(dc, old); DeleteObject(h);
}

static void test_draw(void) {
    HFONT f = font("Arial", -24, 400, FALSE); HGDIOBJ old = SelectObject(dc, f); SIZE z; TEXTMETRICA t; RECT r;
    GetTextExtentPoint32A(dc, "Hxgp", 4, &z); GetTextMetricsA(dc, &t);
    SetBkMode(dc, OPAQUE); SetBkColor(dc, RGB(0, 255, 0)); SetTextColor(dc, RGB(0, 0, 0));
    PatBlt(dc, 0, 0, W, H, WHITENESS);
    TextOutA(dc, 20, 10, "Hxgp", 4);
    int l = W, rr = 0, tt = H, bb = 0;
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) if ((px[y * W + x] & 0xffffff) != 0xffffff) { if (x < l) l = x; if (x >= rr) rr = x + 1; if (y < tt) tt = y; if (y >= bb) bb = y + 1; }
    check(l == 20 && tt == 10 && rr == 20 + z.cx && bb == 10 + z.cy, "nền đặc phủ đúng khung của GetTextExtentPoint32");
    SetBkMode(dc, TRANSPARENT);
    white(); TextOutA(dc, 20, 10, "H", 1); r = ink(0, 0, W, H);
    check(abs(r.bottom - (10 + t.tmAscent)) <= 1 && r.bottom - r.top >= 15 && r.bottom - r.top <= 19, "chân chữ nằm trên đường tmAscent, chữ hoa cao khoảng 0,72 em");
    const RECT top = r;
    SetTextAlign(dc, TA_BASELINE | TA_RIGHT); white(); TextOutA(dc, 300, 100, "Hxgp", 4); r = ink(0, 0, W, H);
    BOOL ok = r.right <= 301 && r.right > 290 && r.left >= 300 - z.cx - 1;
    white(); TextOutA(dc, 300, 100, "H", 1); r = ink(0, 0, W, H); ok &= abs(r.bottom - 100) <= 1;
    SetTextAlign(dc, TA_CENTER | TA_BOTTOM); white(); TextOutA(dc, 300, 100, "H", 1); r = ink(0, 0, W, H); ok &= abs((r.left + r.right) / 2 - 300) <= 1 && abs(r.bottom - (100 - t.tmDescent)) <= 1;
    SetTextAlign(dc, TA_UPDATECP); MoveToEx(dc, 50, 10, NULL); TextOutA(dc, 0, 0, "Hx", 2); POINT p; GetCurrentPositionEx(dc, &p); SIZE hx; GetTextExtentPoint32A(dc, "Hx", 2, &hx); ok &= p.x == 50 + hx.cx && p.y == 10;
    SetTextAlign(dc, 0);
    check(ok, "TA_RIGHT, TA_CENTER, TA_BASELINE, TA_BOTTOM, TA_UPDATECP");
    const int dx[3] = { 60, 90, 10 };
    white(); ExtTextOutA(dc, 10, 10, 0, NULL, "HHH", 3, dx); r = ink(0, 0, W, H);
    const RECT a = ink(0, 0, 60, H), b = ink(65, 0, 155, H);
    check(b.left - a.left == 60 && r.right - a.right == 150, "lpDx đặt chỗ từng chữ");
    const RECT cut = { 15, 12, 28, 22 };
    white(); ExtTextOutA(dc, 10, 5, ETO_CLIPPED | ETO_OPAQUE, &cut, "MMMM", 4, NULL);
    int outside = 0, inside = 0; for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) if ((px[y * W + x] & 0xffffff) != 0xffffff) { const POINT q = { x, y }; if (PtInRect(&cut, q)) inside++; else outside++; }
    check(!outside && inside == 13 * 10, "ETO_CLIPPED, ETO_OPAQUE");
    // chữ đậm giả hay thật đều phải đậm hơn, chữ nghiêng phải nghiêng
    LONG dark[2];
    for (int k = 0; k < 2; k++) { HFONT q = font("Arial", -24, k ? 700 : 400, FALSE); SelectObject(dc, q); white(); TextOutA(dc, 10, 10, "Hamburg", 7); dark[k] = 0; for (int i = 0; i < W * 50; i++) dark[k] += 255 - (px[i] >> 8 & 255); SelectObject(dc, f); DeleteObject(q); }
    HFONT it = font("Arial", -48, 400, TRUE); SelectObject(dc, it); white(); TextOutA(dc, 30, 10, "l", 1); r = ink(0, 0, W, H); const RECT hi = ink(0, r.top, W, r.top + 8), lo = ink(0, r.bottom - 8, W, r.bottom); SelectObject(dc, f); DeleteObject(it);
    check(dark[1] * 10 > dark[0] * 12 && hi.left - lo.left >= 5, "chữ đậm, chữ nghiêng");
    // xoay 90 độ: chữ chạy lên trên
    LOGFONTA lf = { .lfHeight = -24, .lfWeight = 400, .lfEscapement = 900, .lfOrientation = 900, .lfFaceName = "Arial" };
    HFONT up = CreateFontIndirectA(&lf); SelectObject(dc, up); white(); TextOutA(dc, 100, 150, "Hxgp", 4); r = ink(0, 0, W, H); SelectObject(dc, f); DeleteObject(up);
    check(r.bottom <= 151 && r.bottom - r.top > z.cx - 8 && r.right - r.left <= z.cy && r.left >= 99, "lfEscapement 900 chạy từ dưới lên");
    // phép biến đổi: phóng đôi thì hình bao cũng đôi
    SetGraphicsMode(dc, GM_ADVANCED); const XFORM two = { 2, 0, 0, 2, 0, 0 }, id = { 1, 0, 0, 1, 0, 0 };
    SetWorldTransform(dc, &two); white(); TextOutA(dc, 20, 10, "H", 1); r = ink(0, 0, W, H); SetWorldTransform(dc, &id); SetGraphicsMode(dc, GM_COMPATIBLE);
    check(abs((r.right - r.left) - 2 * (top.right - top.left)) <= 2 && abs((r.bottom - r.top) - 2 * (top.bottom - top.top)) <= 2 && abs(r.left - 2 * top.left) <= 2, "SetWorldTransform phóng đôi");
    BeginPath(dc); TextOutA(dc, 20, 10, "H", 1); EndPath(dc); white(); SelectObject(dc, GetStockObject(BLACK_BRUSH)); FillPath(dc); r = ink(0, 0, W, H);
    check(abs(r.left - top.left) <= 1 && abs(r.right - top.right) <= 1 && abs(r.top - top.top) <= 1 && abs(r.bottom - top.bottom) <= 1, "chữ thành đường dẫn rồi FillPath");
    SelectObject(dc, old); DeleteObject(f);
}

static void test_drawtext(void) {
    HFONT f = font("Tahoma", -13, 400, FALSE); HGDIOBJ old = SelectObject(dc, f); TEXTMETRICA t; SIZE z; RECT r = { 0, 0, 120, 0 }, k;
    GetTextMetricsA(dc, &t);
    const WCHAR *s = L"Dòng chữ này dài hơn khung nên phải xuống dòng theo từ, không cắt giữa từ.";
    int h = DrawTextW(dc, s, -1, &r, DT_CALCRECT | DT_WORDBREAK);
    check(h == r.bottom && h % t.tmHeight == 0 && h / t.tmHeight >= 4 && h / t.tmHeight <= 6 && r.right <= 120 && r.right > 80, "DT_WORDBREAK với DT_CALCRECT");
    r.right = 120; white(); DrawTextW(dc, s, -1, &r, DT_WORDBREAK); k = ink(0, 0, W, H);
    check(k.right <= 120 && k.bottom <= r.bottom && k.bottom > r.bottom - t.tmHeight, "DrawText vẽ vừa khung đã tính");
    SetRect(&r, 100, 40, 300, 80);
    GetTextExtentPoint32A(dc, "Canh", 4, &z);
    white(); DrawTextA(dc, "Canh", 4, &r, DT_SINGLELINE | DT_CENTER | DT_VCENTER); k = ink(0, 0, W, H);
    BOOL ok = abs((k.left + k.right) / 2 - 200) <= 2 && k.top >= 40 + (40 - z.cy) / 2 && k.bottom <= 80 - (40 - z.cy) / 2 + 1;
    white(); DrawTextA(dc, "Canh", 4, &r, DT_SINGLELINE | DT_RIGHT | DT_BOTTOM); k = ink(0, 0, W, H); ok &= k.right <= 301 && k.right > 295 && k.bottom <= 81 && k.bottom > 80 - t.tmDescent - 3;
    check(ok, "DT_CENTER, DT_VCENTER, DT_RIGHT, DT_BOTTOM");
    char path[64] = "C:\\Program Files\\Vigil\\engine\\game.exe"; SetRect(&r, 0, 0, 130, 20);
    DrawTextA(dc, path, -1, &r, DT_SINGLELINE | DT_PATH_ELLIPSIS | DT_MODIFYSTRING); const char *tail = path + lstrlenA(path) - 9;
    GetTextExtentPoint32A(dc, path, lstrlenA(path), &z);
    ok = z.cx <= 130 && !lstrcmpA(tail, "\\game.exe") && !memcmp(tail - 3, "...", 3);
    char end[64] = "Một tiêu đề rất dài không vừa"; DrawTextA(dc, end, -1, &r, DT_SINGLELINE | DT_END_ELLIPSIS | DT_MODIFYSTRING); ok &= !lstrcmpA(end + lstrlenA(end) - 3, "...");
    check(ok, "DT_PATH_ELLIPSIS, DT_END_ELLIPSIS, DT_MODIFYSTRING");
    SetRect(&r, 0, 0, 200, 40); white(); DrawTextA(dc, "&Mở && x", -1, &r, DT_SINGLELINE); k = ink(0, 0, 200, 40);
    GetTextExtentPoint32W(dc, L"M", 1, &z);
    int under = 0; for (int x = 0; x < z.cx; x++) for (int y = t.tmAscent + 1; y < t.tmHeight; y++) under += (px[y * W + x] >> 8 & 255) < 128;
    RECT c1 = { 0 }, c2 = { 0 }; DrawTextA(dc, "&Mở && x", -1, &c1, DT_SINGLELINE | DT_CALCRECT); DrawTextA(dc, "Mở & x", -1, &c2, DT_SINGLELINE | DT_CALCRECT | DT_NOPREFIX);
    check(under >= z.cx - 1 && c1.right == c2.right, "dấu & gạch chân chữ sau nó, && ra một dấu &");
    SetRect(&r, 0, 0, 400, 20); white(); DrawTextA(dc, "a\tb", 3, &r, DT_EXPANDTABS | DT_SINGLELINE); k = ink(8 * t.tmAveCharWidth - 1, 0, W, H);
    check(k.left >= 8 * t.tmAveCharWidth && k.left < 9 * t.tmAveCharWidth + 1, "DT_EXPANDTABS dừng ở cột thứ tám");
    SelectObject(dc, old); DeleteObject(f);
}

static void test_private(void) { // nạp chính tệp phông đang dùng từ bộ nhớ
    HFONT f = font("Arial", -24, 400, FALSE); HGDIOBJ old = SelectObject(dc, f);
    DWORD n = GetFontData(dc, 0, 0, NULL, 0), got = 0; BYTE *b = n != GDI_ERROR ? malloc(n) : NULL; HANDLE h = NULL;
    BOOL ok = b && GetFontData(dc, 0, 0, b, n) == n;
    if (ok) h = AddFontMemResourceEx(b, n, NULL, &got);
    BYTE bad[64] = { 0, 1, 0, 0, 0, 200, 9, 9 };
    check(ok && h && got >= 1 && RemoveFontMemResourceEx(h) && !AddFontMemResourceEx(bad, 64, NULL, &got), "AddFontMemResourceEx nhận phông tốt, từ chối dữ liệu hỏng");
    free(b);
    SelectObject(dc, old); DeleteObject(f);
}

static void page(HDC d, const RECT *r) {
    FillRect(d, r, GetStockObject(WHITE_BRUSH)); SetBkMode(d, TRANSPARENT);
    static const struct { const char *face; int size, weight; BOOL italic; const WCHAR *text; } row[] = {
        { "Segoe UI", 32, 600, 0, L"Vigil Engine 5.0 dựng chữ" }, { "Segoe UI", 20, 400, 0, L"Phong cảnh khuỷu sông uốn khúc, thuyền về bến lúc chiều tà." }, { "Arial", 16, 400, 0, L"Trăm năm trong cõi người ta, chữ tài chữ mệnh khéo là ghét nhau. (Arial 16)" },
        { "Times New Roman", 20, 400, 0, L"Trải qua một cuộc bể dâu, những điều trông thấy mà đau đớn lòng. (Times 20)" }, { "Times New Roman", 20, 400, 1, L"Lạ gì bỉ sắc tư phong, trời xanh quen thói má hồng đánh ghen. (nghiêng)" }, { "Tahoma", 13, 400, 0, L"Tahoma 13: Tệp  Sửa  Xem  Trợ giúp   Bạn có muốn lưu các thay đổi không? 0123456789" },
        { "Tahoma", 11, 400, 0, L"Tahoma 11: Tệp  Sửa  Xem  Trợ giúp   Bạn có muốn lưu các thay đổi không? 0123456789" }, { "Tahoma", 11, 700, 0, L"Tahoma 11 đậm: Tệp  Sửa  Xem  Trợ giúp   Bạn có muốn lưu các thay đổi không?" }, { "Courier New", 15, 400, 0, L"for (int i = 0; i < n; i++) s += a[i]; // đều cỡ" }, { "Consolas", 14, 400, 0, L"mov eax, [rbx+8]   ; 0xDEADBEEF  lần thứ 42" },
        { "Verdana", 12, 400, 0, L"Verdana 12: chữ nhỏ vẫn phải đọc được, ươ ưở ễ ậ ặ ỡ" }, { "Calibri", 15, 400, 0, L"Calibri 15: tháng mười hai, trời rét, uống trà gừng" }, { "MS Gothic", 16, 400, 0, L"ＭＳ ゴシック: 日本語のテキスト、カタカナ、ABC abc 123" }, { "Microsoft YaHei", 16, 400, 0, L"微软雅黑: 中文简体字, 繁體字, 한국어 텍스트" }, { "Arial", 16, 400, 0, L"Ελληνικά, Кириллица, Türkçe ığüşöç, Čeština řžš, € £ ¥ © ® ™ → ← ↑ ↓ ∞ ≈ ≠" } };
    int y = 10;
    for (size_t i = 0; i < sizeof(row) / sizeof(*row); i++) {
        HFONT f = font(row[i].face, -row[i].size, row[i].weight, row[i].italic); HGDIOBJ old = SelectObject(d, f); TEXTMETRICA t;
        SetTextColor(d, i == 0 ? RGB(0, 90, 160) : RGB(20, 20, 20));
        TextOutW(d, 14, y, row[i].text, lstrlenW(row[i].text)); GetTextMetricsA(d, &t); y += t.tmHeight + 4;
        SelectObject(d, old); DeleteObject(f);
    }
    RECT dark = { 14, y + 4, 470, y + 74 }; HBRUSH b = CreateSolidBrush(RGB(24, 28, 36)); FillRect(d, &dark, b); DeleteObject(b);
    for (int i = 0; i < 6; i++) { HFONT f = font("Segoe UI", -(11 + i * 2), 400, FALSE); HGDIOBJ old = SelectObject(d, f); SetTextColor(d, RGB(230, 235, 245)); TextOutW(d, 24 + i * 54 + i * i * 4, y + 30 - i * 2, L"Chữ sáng", 8); SelectObject(d, old); DeleteObject(f); }
    for (int a = 0; a < 360; a += 45) { LOGFONTW lf = { .lfHeight = -15, .lfEscapement = a * 10, .lfOrientation = a * 10, .lfFaceName = L"Arial" }; HFONT f = CreateFontIndirectW(&lf); HGDIOBJ old = SelectObject(d, f); SetTextColor(d, RGB(150, 40, 40)); TextOutW(d, 580, y + 20, L"   xoay chữ", 11); SelectObject(d, old); DeleteObject(f); }
}
static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    if (m == WM_PAINT) { PAINTSTRUCT ps; RECT r; HDC d = BeginPaint(h, &ps); GetClientRect(h, &r); page(d, &r); EndPaint(h, &ps); return 0; }
    if (m == WM_DESTROY) { PostQuitMessage(0); return 0; }
    return DefWindowProcA(h, m, wp, lp);
}

int WINAPI WinMain(HINSTANCE inst, HINSTANCE prev, LPSTR cmd, int show) {
    (void)prev; (void)show;
    out = GetStdHandle(STD_OUTPUT_HANDLE);
    BITMAPINFO bi = { { sizeof(BITMAPINFOHEADER), W, -H, 1, 32, BI_RGB, 0, 0, 0, 0, 0 }, { { 0 } } };
    dc = CreateCompatibleDC(NULL);
    HBITMAP bm = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, (void **)&px, NULL, 0); HGDIOBJ old = SelectObject(dc, bm);
    DWORD t0 = GetTickCount();
    test_metrics(); test_outline(); test_viet(); test_draw(); test_drawtext(); test_private();
    say("     phần kiểm mất %u ms\n", GetTickCount() - t0);
    SelectObject(dc, old); DeleteObject(bm); DeleteDC(dc);
    WNDCLASSA wc = { .lpfnWndProc = proc, .hInstance = inst, .hCursor = LoadCursorA(NULL, IDC_ARROW), .lpszClassName = "VigilChu" };
    RegisterClassA(&wc);
    RECT r = { 0, 0, 760, 560 };
    AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
    HWND h = CreateWindowExA(0, "VigilChu", "Chữ - tự kiểm", WS_OVERLAPPEDWINDOW | WS_VISIBLE, CW_USEDEFAULT, CW_USEDEFAULT, r.right - r.left, r.bottom - r.top, NULL, NULL, inst, NULL);
    MSG m;
    for (DWORD end = GetTickCount() + 200; !lstrcmpiA(cmd, "xem") || (LONG)(end - GetTickCount()) > 0;) { if (!PeekMessageA(&m, NULL, 0, 0, PM_REMOVE)) { Sleep(5); continue; } if (m.message == WM_QUIT) break; TranslateMessage(&m); DispatchMessageA(&m); }
    if (IsWindow(h)) DestroyWindow(h);
    say("%d mục, %d sai\n", checks, fails);
    return fails;
}
