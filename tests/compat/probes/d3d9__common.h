// Phần dùng chung của các bộ dò d3d9__*.c: mở thiết bị, vẽ hình chữ nhật, đọc điểm ảnh, dịch HLSL.
// Thiết bị: thử HAL; máy không có GPU thì thử D3D9On12 (có sẵn trong Windows 11) trên WARP; không được nữa thì mục đó bỏ qua.
#pragma once
#include "probe.h"
#include <d3d9.h>
#include <d3dcommon.h>
#include <dxgi1_4.h>
#include <math.h>
#pragma comment(lib, "d3d9.lib")
#pragma comment(lib, "dxguid.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")

// Gọi hàm COM: C(đối tượng, Hàm, tham số...), C0 khi không có tham số
#define C(o, m, ...) ((o)->lpVtbl->m((o), __VA_ARGS__))
#define C0(o, m) ((o)->lpVtbl->m((o)))
#define REL(o) do { if (o) { C0(o, Release); (o) = NULL; } } while (0)
#define RS(s, v) C(g_dev, SetRenderState, (s), (DWORD)(v))
#define TSS(k, s, v) C(g_dev, SetTextureStageState, (k), (s), (DWORD)(v))
#define SS(k, s, v) C(g_dev, SetSamplerState, (k), (s), (DWORD)(v))
#define N(...) (sprintf(g_nm, __VA_ARGS__), g_nm)
#define FVF_T (D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_SPECULAR | D3DFVF_TEX1)
#define RTW 64

typedef struct { float x, y, z, w; DWORD c, s; float u, v; } VT;

static char g_nm[256];
static HWND g_wnd;
static IDirect3D9 *g_d3d;
static IDirect3DDevice9 *g_dev;
static IDirect3DTexture9 *g_rtt;
static IDirect3DSurface9 *g_rt, *g_ds;
static DWORD g_img[RTW * RTW];

static DWORD fb(float f) { DWORD d; memcpy(&d, &f, 4); return d; }

static LRESULT CALLBACK d9_wp(HWND h, UINT m, WPARAM w, LPARAM l) { return DefWindowProcA(h, m, w, l); }
static HWND d9_window(int w, int h) {
    static int reg; RECT r; HWND o;
    if (!reg) { WNDCLASSA wc; memset(&wc, 0, sizeof wc); wc.lpfnWndProc = d9_wp; wc.hInstance = GetModuleHandleA(NULL); wc.lpszClassName = "VigilProbeD9"; RegisterClassA(&wc); reg = 1; }
    r.left = r.top = 0; r.right = w; r.bottom = h; AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
    o = CreateWindowA("VigilProbeD9", "probe", WS_OVERLAPPEDWINDOW, 20, 20, r.right - r.left, r.bottom - r.top, NULL, NULL, GetModuleHandleA(NULL), NULL);
    if (o) ShowWindow(o, SW_SHOWNOACTIVATE);
    return o;
}
static void d9_pump(void) { MSG m; int k = 0; while (k++ < 200 && PeekMessageA(&m, NULL, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageA(&m); } }
static void d9_pp(D3DPRESENT_PARAMETERS *p, HWND h) {
    memset(p, 0, sizeof *p); p->BackBufferWidth = p->BackBufferHeight = 128; p->BackBufferFormat = D3DFMT_X8R8G8B8; p->BackBufferCount = 1; p->SwapEffect = D3DSWAPEFFECT_DISCARD; p->hDeviceWindow = h; p->Windowed = TRUE;
    p->PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
}

typedef struct { BOOL enable; IUnknown *dev; IUnknown *queues[2]; UINT nq, node; } D9On12Args;
typedef IDirect3D9 *(WINAPI *D9On12Fn)(UINT, D9On12Args *, UINT);
static IUnknown *d9_warp12(void) {
    static const GUID dev12 = { 0x189819f1, 0x1db6, 0x4b57, { 0xbe, 0x54, 0x18, 0x21, 0x33, 0x9b, 0x85, 0xf7 } };
    HMODULE a = LoadLibraryA("dxgi.dll"), b = LoadLibraryA("d3d12.dll"); IDXGIFactory4 *f = NULL; IUnknown *ad = NULL, *o = NULL;
    HRESULT (WINAPI *mk)(REFIID, void **); HRESULT (WINAPI *cd)(IUnknown *, int, REFIID, void **);
    if (!a || !b) return NULL;
    *(FARPROC *)&mk = GetProcAddress(a, "CreateDXGIFactory1"); *(FARPROC *)&cd = GetProcAddress(b, "D3D12CreateDevice"); if (!mk || !cd) return NULL;
    if (mk(&IID_IDXGIFactory4, (void **)&f) < 0 || !f) return NULL;
    if (C(f, EnumWarpAdapter, &IID_IDXGIAdapter, (void **)&ad) >= 0 && ad) { if (cd(ad, 0xb000, &dev12, (void **)&o) < 0) o = NULL; C0(ad, Release); }
    C0(f, Release); return o;
}
// Mở một IDirect3D9 mà CreateDevice chạy được. ds: có chiều sâu tự động hay không
static HRESULT d9_open(HWND h, DWORD flags, const D3DPRESENT_PARAMETERS *want) {
    HRESULT r = D3DERR_NOTAVAILABLE; int k; g_dev = NULL;
    for (k = 0; k < 3; k++) {
        D3DPRESENT_PARAMETERS p = *want; IDirect3D9 *o = NULL;
        if (!k) o = Direct3DCreate9(D3D_SDK_VERSION);
        else { D9On12Fn f; D9On12Args a; memset(&a, 0, sizeof a); *(FARPROC *)&f = GetProcAddress(GetModuleHandleA("d3d9.dll"), "Direct3DCreate9On12"); if (!f) break; a.enable = TRUE; if (k == 2 && !(a.dev = d9_warp12())) break; o = f(D3D_SDK_VERSION, &a, 1); if (a.dev) C0(a.dev, Release); }
        if (!o) continue;
        r = C(o, CreateDevice, 0, D3DDEVTYPE_HAL, h, flags, &p, &g_dev);
        if (r < 0) { p = *want; r = C(o, CreateDevice, 0, D3DDEVTYPE_HAL, h, (flags & ~(DWORD)(D3DCREATE_HARDWARE_VERTEXPROCESSING | D3DCREATE_PUREDEVICE)) | D3DCREATE_SOFTWARE_VERTEXPROCESSING, &p, &g_dev); }
        if (r >= 0 && g_dev) { g_d3d = o; return r; }
        g_dev = NULL; C0(o, Release);
    }
    return r < 0 ? r : D3DERR_NOTAVAILABLE;
}
static void d9_base(void) { // trạng thái gọn: không đèn, không cắt mặt, không chiều sâu, màu = màu đỉnh
    RS(D3DRS_LIGHTING, FALSE); RS(D3DRS_CULLMODE, D3DCULL_NONE); RS(D3DRS_ZENABLE, FALSE); RS(D3DRS_ALPHABLENDENABLE, FALSE); RS(D3DRS_ALPHATESTENABLE, FALSE); RS(D3DRS_DITHERENABLE, FALSE);
    TSS(0, D3DTSS_COLOROP, D3DTOP_SELECTARG2); TSS(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE); TSS(0, D3DTSS_COLORARG1, D3DTA_TEXTURE); TSS(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG2); TSS(0, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE); TSS(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE); TSS(1, D3DTSS_COLOROP, D3DTOP_DISABLE); TSS(1, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
    C(g_dev, SetFVF, FVF_T);
}
static int d9_begin(const char *sec) { // mở thiết bị, ảnh đích A8R8G8B8 64x64 và chiều sâu D24S8
    D3DPRESENT_PARAMETERS p; g_wnd = d9_window(128, 128); d9_pp(&p, g_wnd); g_rtt = NULL; g_rt = g_ds = NULL;
    if (d9_open(g_wnd, D3DCREATE_HARDWARE_VERTEXPROCESSING, &p) < 0) { P_SKIP(sec); if (g_wnd) DestroyWindow(g_wnd); g_wnd = NULL; return 0; }
    C(g_dev, CreateTexture, RTW, RTW, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &g_rtt, NULL);
    if (g_rtt) C(g_rtt, GetSurfaceLevel, 0, &g_rt);
    C(g_dev, CreateDepthStencilSurface, RTW, RTW, D3DFMT_D24S8, D3DMULTISAMPLE_NONE, 0, FALSE, &g_ds, NULL);
    if (!g_rt || !g_ds) printf("rt_ds_create = 0\n");
    if (g_rt) C(g_dev, SetRenderTarget, 0, g_rt);
    C(g_dev, SetDepthStencilSurface, g_ds);
    d9_base(); return 1;
}
static void d9_end(void) {
    int k; if (g_dev) { for (k = 0; k < 8; k++) C(g_dev, SetTexture, k, NULL); C(g_dev, SetDepthStencilSurface, NULL); }
    REL(g_rt); REL(g_ds); REL(g_rtt); REL(g_dev); REL(g_d3d); if (g_wnd) DestroyWindow(g_wnd); g_wnd = NULL; d9_pump();
}
static int d9_grab(IDirect3DSurface9 *s) { // ảnh đích 32 bit, tối đa 64x64 -> g_img
    D3DSURFACE_DESC d; IDirect3DSurface9 *m = NULL; D3DLOCKED_RECT l; UINT y; int ok = 0;
    memset(g_img, 0xcd, sizeof g_img); if (!s || C(s, GetDesc, &d) < 0) return 0;
    if (C(g_dev, CreateOffscreenPlainSurface, d.Width, d.Height, d.Format, D3DPOOL_SYSTEMMEM, &m, NULL) < 0) return 0;
    if (C(g_dev, GetRenderTargetData, s, m) >= 0 && C(m, LockRect, &l, NULL, D3DLOCK_READONLY) >= 0) { for (y = 0; y < d.Height && y < RTW; y++) memcpy(g_img + y * RTW, (BYTE *)l.pBits + (size_t)l.Pitch * y, 4 * (d.Width < RTW ? d.Width : RTW)); C0(m, UnlockRect); ok = 1; }
    C0(m, Release); return ok;
}
static int near_px(DWORD a, DWORD b, int tol) { int k; for (k = 0; k < 32; k += 8) { int d = (int)(a >> k & 255) - (int)(b >> k & 255); if (d > tol || d < -tol) return 0; } return 1; }
// In điểm ảnh; lệch trong khoảng cho phép (làm tròn của GPU) thì in giá trị lý thuyết
static void P_PX(const char *name, DWORD got, DWORD ideal, int tol) { printf("%s = %08lx\n", name, (unsigned long)(near_px(got, ideal, tol) ? ideal : got)); }
static void px(const char *name, int x, int y, DWORD ideal) { P_PX(name, g_img[y * RTW + x], ideal, 2); }
static void clr(DWORD c) { C(g_dev, Clear, 0, NULL, D3DCLEAR_TARGET | (g_ds ? D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL : 0), c, 1.0f, 0); }
static void begin(DWORD c) { clr(c); C0(g_dev, BeginScene); }
static void finish(void) { C0(g_dev, EndScene); if (!d9_grab(g_rt)) printf("grab = 0\n"); }
static HRESULT quad2(float l, float t, float r, float b, float z, DWORD c, DWORD s, float u0, float v0, float u1, float v1) {
    VT v[4]; int k; for (k = 0; k < 4; k++) { v[k].x = (k & 1 ? r : l) - 0.5f; v[k].y = (k & 2 ? b : t) - 0.5f; v[k].z = z; v[k].w = 1; v[k].c = c; v[k].s = s; v[k].u = k & 1 ? u1 : u0; v[k].v = k & 2 ? v1 : v0; }
    return C(g_dev, DrawPrimitiveUP, D3DPT_TRIANGLESTRIP, 2, v, sizeof *v);
}
static HRESULT quad(float l, float t, float r, float b, float z, DWORD c) { return quad2(l, t, r, b, z, c, 0, 0, 0, 1, 1); }
static HRESULT full(DWORD c) { return quad(0, 0, RTW, RTW, 0.5f, c); }
static IDirect3DTexture9 *tex32(UINT w, UINT h, UINT levels, const DWORD *d) { // MANAGED A8R8G8B8, mức 0
    IDirect3DTexture9 *t = NULL; D3DLOCKED_RECT l; UINT y; if (C(g_dev, CreateTexture, w, h, levels, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &t, NULL) < 0) return NULL;
    if (C(t, LockRect, 0, &l, NULL, 0) >= 0) { for (y = 0; y < h; y++) memcpy((BYTE *)l.pBits + (size_t)l.Pitch * y, d + (size_t)w * y, 4 * w); C(t, UnlockRect, 0); } return t;
}
static float *mat_id(float *m) { int k; memset(m, 0, 64); for (k = 0; k < 4; k++) m[5 * k] = 1; return m; }
static void P_D3DWORDS(const char *name, const DWORD *p, int n) { int k; printf("%s :", name); for (k = 0; k < n; k++) printf(" %lx", (unsigned long)p[k]); printf("\n"); }

// HLSL qua d3dcompiler_47. Trả mã đã chép ra (malloc), NULL khi không dịch được
typedef HRESULT (WINAPI *D9Compile)(const void *, SIZE_T, const char *, const void *, void *, const char *, const char *, UINT, UINT, ID3DBlob **, ID3DBlob **);
static DWORD *hlsl(const char *src, const char *entry, const char *target) {
    static D9Compile f; ID3DBlob *b = NULL, *e = NULL; DWORD *o = NULL;
    if (!f) { HMODULE m = LoadLibraryA("d3dcompiler_47.dll"); if (m) *(FARPROC *)&f = GetProcAddress(m, "D3DCompile"); if (!f) return NULL; }
    if (f(src, strlen(src), NULL, NULL, NULL, entry, target, 0, 0, &b, &e) >= 0 && b) { SIZE_T n = C0(b, GetBufferSize); o = (DWORD *)malloc(n); if (o) memcpy(o, C0(b, GetBufferPointer), n); }
    if (b) C0(b, Release); if (e) C0(e, Release); return o;
}
static IDirect3DVertexShader9 *vs_new(const char *src, const char *target) { IDirect3DVertexShader9 *s = NULL; DWORD *c = hlsl(src, "main", target); if (c) C(g_dev, CreateVertexShader, c, &s); free(c); return s; }
static IDirect3DPixelShader9 *ps_new(const char *src, const char *target) { IDirect3DPixelShader9 *s = NULL; DWORD *c = hlsl(src, "main", target); if (c) C(g_dev, CreatePixelShader, c, &s); free(c); return s; }
