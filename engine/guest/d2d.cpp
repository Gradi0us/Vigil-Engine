// Tự kiểm WIC, DirectWrite, Direct2D: mỗi mục in "ok" hoặc "SAI", cuối cùng là tổng. Không cần GPU trừ phần vẽ lên ảnh Direct3D (bỏ qua nếu không tạo được thiết bị).
#define COBJMACROS_NO
#include <windows.h>
#include <initguid.h>
#include <wincodec.h>
#include <dwrite_1.h>
#include <d2d1_1.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <stdio.h>
#include <math.h>
#include <vector>
static int good, bad;
static void check(bool ok, const char *what) { ok ? good++ : bad++; if (!ok) printf("SAI %s\n", what); }
#define CK(x) check(!!(x), #x)
#define HR(x) do { HRESULT hr_ = (x); if (FAILED(hr_)) { bad++; printf("SAI %s = %08lx\n", #x, hr_); } else good++; } while (0)
typedef unsigned char u8; typedef unsigned u32;
static IWICImagingFactory *wic;
static u32 pix(int x, int y) { return 0xff000000u | (x * 4 & 255) << 16 | (y * 4 & 255) << 8 | ((x ^ y) * 4 & 255); }

static HGLOBAL encode(REFGUID box, WICPixelFormatGUID want, const std::vector<u32> &px, int w, int h, IStream **out, float quality = 0) {
    IWICBitmapEncoder *e; IWICBitmapFrameEncode *f; IPropertyBag2 *bag; IStream *st; HGLOBAL g = NULL;
    HR(CreateStreamOnHGlobal(NULL, TRUE, &st)); HR(wic->CreateEncoder(box, NULL, &e)); HR(e->Initialize(st, WICBitmapEncoderNoCache)); HR(e->CreateNewFrame(&f, &bag));
    if (quality > 0) { PROPBAG2 p = {}; VARIANT v; VariantInit(&v); p.pstrName = (LPOLESTR)L"ImageQuality"; v.vt = VT_R4; v.fltVal = quality; HR(bag->Write(1, &p, &v)); }
    HR(f->Initialize(bag)); HR(f->SetSize(w, h)); WICPixelFormatGUID got = want; HR(f->SetPixelFormat(&got));
    IWICBitmap *b; HR(wic->CreateBitmapFromMemory(w, h, GUID_WICPixelFormat32bppBGRA, w * 4, w * h * 4, (BYTE *)px.data(), &b));
    HR(f->WriteSource(b, NULL)); HR(f->Commit()); HR(e->Commit());
    b->Release(); bag->Release(); f->Release(); e->Release(); LARGE_INTEGER z = {}; st->Seek(z, STREAM_SEEK_SET, NULL); *out = st;
    return g;
}
static std::vector<u32> decode(IStream *st, int *w, int *h, GUID *box, GUID *fmt) {
    IWICBitmapDecoder *d; IWICBitmapFrameDecode *f; IWICFormatConverter *cv; std::vector<u32> px; UINT n = 0, W = 0, H = 0;
    HRESULT hr = wic->CreateDecoderFromStream(st, NULL, WICDecodeMetadataCacheOnDemand, &d); if (FAILED(hr)) { bad++; printf("SAI decoder %08lx\n", hr); return px; }
    HR(d->GetFrameCount(&n)); CK(n == 1); HR(d->GetContainerFormat(box)); HR(d->GetFrame(0, &f)); HR(f->GetSize(&W, &H)); HR(f->GetPixelFormat(fmt)); *w = W; *h = H;
    HR(wic->CreateFormatConverter(&cv)); HR(cv->Initialize(f, GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, NULL, 0, WICBitmapPaletteTypeCustom));
    px.resize(W * H); HR(cv->CopyPixels(NULL, W * 4, W * H * 4, (BYTE *)px.data())); cv->Release(); f->Release(); d->Release();
    return px;
}
static void test_wic() {
    HR(CoCreateInstance(CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, IID_IWICImagingFactory, (void **)&wic)); if (!wic) return;
    const int w = 61, h = 47; std::vector<u32> px(w * h); for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) px[y * w + x] = pix(x, y);
    std::vector<u32> al = px; for (int i = 0; i < w * h; i++) al[i] = (al[i] & 0xffffff) | (u32)(i % 256) << 24;
    IStream *st; int W, H; GUID box, fmt; std::vector<u32> back;
    encode(GUID_ContainerFormatPng, GUID_WICPixelFormat24bppBGR, px, w, h, &st); back = decode(st, &W, &H, &box, &fmt); st->Release(); CK(W == w && H == h && box == GUID_ContainerFormatPng && fmt == GUID_WICPixelFormat24bppBGR); CK(back == px);
    encode(GUID_ContainerFormatPng, GUID_WICPixelFormat32bppBGRA, al, w, h, &st); back = decode(st, &W, &H, &box, &fmt); st->Release(); CK(fmt == GUID_WICPixelFormat32bppBGRA); CK(back == al);
    encode(GUID_ContainerFormatPng, GUID_WICPixelFormat64bppRGBA, al, w, h, &st); back = decode(st, &W, &H, &box, &fmt); st->Release(); CK(fmt == GUID_WICPixelFormat64bppRGBA); CK(back == al);
    encode(GUID_ContainerFormatBmp, GUID_WICPixelFormat24bppBGR, px, w, h, &st); back = decode(st, &W, &H, &box, &fmt); st->Release(); CK(box == GUID_ContainerFormatBmp && fmt == GUID_WICPixelFormat24bppBGR); CK(back == px);
    std::vector<u32> smooth(w * h); for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) smooth[y * w + x] = 0xff000000u | (x * 4) << 16 | (y * 5) << 8 | (255 - x * 2 - y);
    encode(GUID_ContainerFormatJpeg, GUID_WICPixelFormat24bppBGR, smooth, w, h, &st, .95f); back = decode(st, &W, &H, &box, &fmt); st->Release(); CK(box == GUID_ContainerFormatJpeg && W == w && H == h);
    int worst = 0; for (size_t i = 0; i < back.size(); i++) for (int k = 0; k < 24; k += 8) { int e = abs((int)(back[i] >> k & 255) - (int)(smooth[i] >> k & 255)); if (e > worst) worst = e; } printf("jpeg lech nhieu nhat %d\n", worst); CK(back.size() && worst <= 8);
    IWICBitmap *b; IWICBitmapScaler *sc; IWICBitmapClipper *cl; IWICBitmapFlipRotator *fr; IWICBitmapLock *lk; UINT n = 0; BYTE *p = NULL;
    HR(wic->CreateBitmapFromMemory(w, h, GUID_WICPixelFormat32bppBGRA, w * 4, w * h * 4, (BYTE *)px.data(), &b));
    WICRect rc = { 5, 7, 20, 10 }; HR(wic->CreateBitmapClipper(&cl)); HR(cl->Initialize(b, &rc)); std::vector<u32> t(200); HR(cl->CopyPixels(NULL, 80, 800, (BYTE *)t.data())); CK(t[0] == pix(5, 7) && t[199] == pix(24, 16)); cl->Release();
    HR(wic->CreateBitmapFlipRotator(&fr)); HR(fr->Initialize(b, WICBitmapTransformRotate90)); UINT a1, a2; HR(fr->GetSize(&a1, &a2)); CK(a1 == (UINT)h && a2 == (UINT)w); t.resize(w * h); HR(fr->CopyPixels(NULL, h * 4, w * h * 4, (BYTE *)t.data())); CK(t[0] == pix(0, h - 1) && t[h - 1] == pix(0, 0) && t[(w - 1) * h] == pix(w - 1, h - 1)); fr->Release();
    HR(wic->CreateBitmapFlipRotator(&fr)); HR(fr->Initialize(b, WICBitmapTransformFlipHorizontal)); HR(fr->CopyPixels(NULL, w * 4, w * h * 4, (BYTE *)t.data())); CK(t[0] == pix(w - 1, 0)); fr->Release();
    std::vector<u32> one(64 * 64, 0xff204060u); IWICBitmap *b1; HR(wic->CreateBitmapFromMemory(64, 64, GUID_WICPixelFormat32bppBGRA, 256, 16384, (BYTE *)one.data(), &b1));
    for (int m = 0; m < 4; m++) { HR(wic->CreateBitmapScaler(&sc)); HR(sc->Initialize(b1, 23, 31, (WICBitmapInterpolationMode)m)); std::vector<u32> q(23 * 31); HR(sc->CopyPixels(NULL, 92, 92 * 31, (BYTE *)q.data())); bool ok = true; for (u32 v : q) ok &= v == 0xff204060u; CK(ok); sc->Release(); }
    b1->Release();
    WICRect lr = { 2, 3, 4, 5 }; UINT st2 = 0; HR(b->Lock(&lr, WICBitmapLockRead | WICBitmapLockWrite, &lk)); HR(lk->GetStride(&st2)); HR(lk->GetDataPointer(&n, &p)); CK(p && *(u32 *)p == pix(2, 3) && st2 >= (UINT)w * 4); lk->Release();
    IWICPalette *pl; HR(wic->CreatePalette(&pl)); HR(pl->InitializeFromBitmap(b, 16, FALSE)); HR(pl->GetColorCount(&n)); CK(n == 16);
    IWICFormatConverter *cv; HR(wic->CreateFormatConverter(&cv)); HR(cv->Initialize(b, GUID_WICPixelFormat8bppIndexed, WICBitmapDitherTypeNone, pl, 0, WICBitmapPaletteTypeCustom)); std::vector<u8> ix(64 * h); HR(cv->CopyPixels(NULL, 64, 64 * h, ix.data())); CK(ix[0] < 16); cv->Release(); pl->Release();
    HR(wic->CreateFormatConverter(&cv)); HR(cv->Initialize(b, GUID_WICPixelFormat128bppRGBAFloat, WICBitmapDitherTypeNone, NULL, 0, WICBitmapPaletteTypeCustom)); std::vector<float> fl(w * h * 4); HR(cv->CopyPixels(NULL, w * 16, w * h * 16, (BYTE *)fl.data())); CK(fabsf(fl[32 * 4] - .2159f) < .002f && fl[3] == 1); cv->Release(); // 128/255 của sRGB là 0,2159 tuyến tính
    IWICComponentInfo *ci; IWICPixelFormatInfo *pi; HR(wic->CreateComponentInfo(GUID_WICPixelFormat24bppBGR, &ci)); HR(ci->QueryInterface(IID_IWICPixelFormatInfo, (void **)&pi)); HR(pi->GetBitsPerPixel(&n)); CK(n == 24); pi->Release(); ci->Release(); b->Release();
    static const u8 gif[] = { 'G','I','F','8','9','a',2,0,2,0,0x80,0,0, 255,0,0, 0,0,255, 0x21,0xf9,4,0,10,0,0,0, 0x2c,0,0,0,0,2,0,2,0,0, 2,3,0x44,0x02,0x05,0, 0x3b };
    IWICStream *ws; HR(wic->CreateStream(&ws)); HR(ws->InitializeFromMemory((BYTE *)gif, sizeof gif)); back = decode(ws, &W, &H, &box, &fmt); CK(box == GUID_ContainerFormatGif && fmt == GUID_WICPixelFormat8bppIndexed && back.size() == 4); if (back.size() == 4) CK(back[0] == 0xffff0000u || back[0] == 0xff0000ffu); ws->Release();
    static const u8 junk[64] = { 1, 2, 3 }; IWICBitmapDecoder *d = NULL; HR(wic->CreateStream(&ws)); HR(ws->InitializeFromMemory((BYTE *)junk, sizeof junk)); CK(wic->CreateDecoderFromStream(ws, NULL, WICDecodeMetadataCacheOnDemand, &d) == WINCODEC_ERR_COMPONENTNOTFOUND && !d); ws->Release();
    if (__argc > 1 && strcmp(__argv[1], "-")) for (int i = 1; i < __argc; i++) { WCHAR n16[512]; MultiByteToWideChar(CP_UTF8, 0, __argv[i], -1, n16, 512); IWICBitmapDecoder *dd = NULL; HRESULT r = wic->CreateDecoderFromFilename(n16, NULL, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &dd); if (FAILED(r)) { printf("tep %s: %08lx\n", __argv[i], r); continue; }
        IWICBitmapFrameDecode *f; UINT fw = 0, fh = 0, nf = 0; dd->GetFrameCount(&nf); dd->GetFrame(0, &f); f->GetSize(&fw, &fh); IWICBitmapSource *cv2; HR(WICConvertBitmapSource(GUID_WICPixelFormat32bppBGRA, f, &cv2)); std::vector<u32> q(fw * fh); DWORD t0 = GetTickCount(); HR(cv2->CopyPixels(NULL, fw * 4, fw * fh * 4, (BYTE *)q.data())); u32 sum = 0; for (u32 v : q) sum = sum * 31 + v; printf("tep %s: %ux%u, %u khung, bam %08x, %lu ms\n", __argv[i], fw, fh, nf, sum, GetTickCount() - t0);
        FILE *o = fopen("anh.raw", i == 1 ? "wb" : "ab"); if (o) { fwrite(q.data(), 4, q.size(), o); fclose(o); } cv2->Release(); f->Release(); dd->Release(); }
}
#ifndef CHI_WIC
#include "d2d_ve.h"
#else
static void test_dwrite() {} static void test_d2d() {}
#endif
int main() {
    setvbuf(stdout, NULL, _IONBF, 0);
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    test_wic(); printf("WIC: %d ok, %d SAI\n", good, bad); test_dwrite(); printf("DWrite xong: %d ok, %d SAI\n", good, bad); test_d2d();
    printf("%d ok, %d SAI\n", good, bad);
    return bad ? 1 : 0;
}
