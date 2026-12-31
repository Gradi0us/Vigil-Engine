// DXGI: factory, adapter, màn hình, swapchain trên cửa sổ ẩn.
#define COBJMACROS
#define INITGUID
#include "../probe.h"
#include <d3d11_1.h>
#include <d3dcompiler.h>
#include <dxgi1_6.h>
#include <math.h>
#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "d3dcompiler.lib")
#pragma comment(lib, "dxguid.lib")
#pragma comment(lib, "uuid.lib")
#pragma comment(lib, "user32.lib")

// ---- phần chung của các bộ dò d3d11 (chép vào từng tệp để mỗi tệp đứng riêng) ----
#define CALL(o, m, ...) ((o)->lpVtbl->m((o), __VA_ARGS__))
#define CALL0(o, m) ((o)->lpVtbl->m((o)))
#define DV(m, ...) CALL(D, m, __VA_ARGS__)
#define CX(m, ...) CALL(C, m, __VA_ARGS__)
#define RES(p) ((ID3D11Resource *)(p))
#define REL(p) do { if (p) { IUnknown *u_ = (IUnknown *)(p); u_->lpVtbl->Release(u_); (p) = NULL; } } while (0)
#define REQ(p) do { if (!(p)) { P_SKIP(#p); return; } } while (0)
static ID3D11Device *D; static ID3D11DeviceContext *C;
static unsigned long refs(void *p) { IUnknown *u = (IUnknown *)p; if (!u) return 0; u->lpVtbl->AddRef(u); return u->lpVtbl->Release(u); }
static int dev(void) { // luôn xin WARP để máy đáp án và máy thử đi cùng một đường
    static const D3D_FEATURE_LEVEL lv[2] = { D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0 };
    if (!D) D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, lv, 2, D3D11_SDK_VERSION, &D, NULL, &C);
    if (!D || !C) { P_SKIP("device"); return 0; }
    CALL0(C, ClearState);
    return 1;
}
static ID3D10Blob *comp(const char *src, const char *entry, const char *target) {
    ID3D10Blob *b = NULL, *e = NULL;
    D3DCompile(src, strlen(src), NULL, NULL, NULL, entry, target, 0, 0, &b, &e);
    REL(e);
    return b;
}
#define BP(b) CALL0(b, GetBufferPointer)
#define BN(b) CALL0(b, GetBufferSize)
static ID3D11VertexShader *mkvs(const char *src, const char *entry, const D3D11_INPUT_ELEMENT_DESC *el, UINT n, ID3D11InputLayout **il) {
    ID3D11VertexShader *s = NULL; ID3D10Blob *b = comp(src, entry, "vs_5_0");
    if (!b) return NULL;
    DV(CreateVertexShader, BP(b), BN(b), NULL, &s);
    if (il) { *il = NULL; DV(CreateInputLayout, el, n, BP(b), BN(b), il); }
    REL(b); return s;
}
static ID3D11PixelShader *mkps(const char *src, const char *entry) {
    ID3D11PixelShader *s = NULL; ID3D10Blob *b = comp(src, entry, "ps_5_0");
    if (b) DV(CreatePixelShader, BP(b), BN(b), NULL, &s);
    REL(b); return s;
}
static ID3D11ComputeShader *mkcs(const char *src, const char *entry) {
    ID3D11ComputeShader *s = NULL; ID3D10Blob *b = comp(src, entry, "cs_5_0");
    if (b) DV(CreateComputeShader, BP(b), BN(b), NULL, &s);
    REL(b); return s;
}
static ID3D11Buffer *mkbuf(UINT size, UINT bind, D3D11_USAGE use, UINT cpu, UINT misc, UINT stride, const void *init) {
    D3D11_BUFFER_DESC d; D3D11_SUBRESOURCE_DATA s; ID3D11Buffer *b = NULL;
    memset(&d, 0, sizeof d); memset(&s, 0, sizeof s);
    d.ByteWidth = size; d.BindFlags = bind; d.Usage = use; d.CPUAccessFlags = cpu; d.MiscFlags = misc; d.StructureByteStride = stride; s.pSysMem = init;
    DV(CreateBuffer, &d, init ? &s : NULL, &b);
    return b;
}
static ID3D11Texture2D *mktex(UINT w, UINT h, UINT mips, UINT layers, DXGI_FORMAT f, UINT bind, UINT misc, UINT samples) {
    D3D11_TEXTURE2D_DESC d; ID3D11Texture2D *t = NULL;
    memset(&d, 0, sizeof d);
    d.Width = w; d.Height = h; d.MipLevels = mips; d.ArraySize = layers; d.Format = f; d.SampleDesc.Count = samples; d.BindFlags = bind; d.MiscFlags = misc;
    DV(CreateTexture2D, &d, NULL, &t);
    return t;
}
static int rdtex(ID3D11Texture2D *t, UINT sub, UINT x, UINT y, void *out, UINT bytes) { // đọc một điểm (hay một khối) về CPU
    D3D11_TEXTURE2D_DESC d; D3D11_MAPPED_SUBRESOURCE m; ID3D11Texture2D *s = NULL; int ok = 0;
    memset(out, 0, bytes);
    CALL(t, GetDesc, &d);
    d.Usage = D3D11_USAGE_STAGING; d.BindFlags = 0; d.CPUAccessFlags = D3D11_CPU_ACCESS_READ; d.MiscFlags = 0;
    if (FAILED(DV(CreateTexture2D, &d, NULL, &s)) || !s) return 0;
    CX(CopyResource, RES(s), RES(t));
    memset(&m, 0, sizeof m);
    if (SUCCEEDED(CX(Map, RES(s), sub, D3D11_MAP_READ, 0, &m)) && m.pData) { memcpy(out, (const BYTE *)m.pData + (size_t)y * m.RowPitch + (size_t)x * bytes, bytes); CX(Unmap, RES(s), sub); ok = 1; }
    REL(s); return ok;
}
static int rdbuf(ID3D11Buffer *b, void *out, UINT n) {
    D3D11_BUFFER_DESC d; D3D11_MAPPED_SUBRESOURCE m; ID3D11Buffer *s = NULL; int ok = 0;
    memset(out, 0, n);
    CALL(b, GetDesc, &d);
    s = mkbuf(d.ByteWidth, 0, D3D11_USAGE_STAGING, D3D11_CPU_ACCESS_READ, 0, 0, NULL);
    if (!s) return 0;
    CX(CopyResource, RES(s), RES(b));
    memset(&m, 0, sizeof m);
    if (SUCCEEDED(CX(Map, RES(s), 0, D3D11_MAP_READ, 0, &m)) && m.pData) { memcpy(out, m.pData, n); CX(Unmap, RES(s), 0); ok = 1; }
    REL(s); return ok;
}
static void P_PX(const char *name, ID3D11Texture2D *t, UINT sub, UINT x, UINT y) { BYTE p[4]; rdtex(t, sub, x, y, p, 4); P_HEX(name, p, 4); }
static void P_NEAR(const char *name, ID3D11Texture2D *t, UINT sub, UINT x, UINT y, int r, int g, int b, int a, int tol) { // ảnh 4 x 8 bit
    BYTE p[4]; rdtex(t, sub, x, y, p, 4);
    P_NUM(name, abs(p[0] - r) <= tol && abs(p[1] - g) <= tol && abs(p[2] - b) <= tol && abs(p[3] - a) <= tol);
}
static void view(float w, float h) { D3D11_VIEWPORT v; memset(&v, 0, sizeof v); v.Width = w; v.Height = h; v.MaxDepth = 1; CX(RSSetViewports, 1, &v); }
static ID3D11RenderTargetView *target(UINT w, UINT h, DXGI_FORMAT f, ID3D11Texture2D **t) { // tạo đích vẽ, gắn vào, xóa về 0
    static const float zero[4] = { 0, 0, 0, 0 }; ID3D11RenderTargetView *v = NULL;
    *t = mktex(w, h, 1, 1, f, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE, 0, 1);
    if (!*t) return NULL;
    DV(CreateRenderTargetView, RES(*t), NULL, &v);
    if (!v) return NULL;
    CX(ClearRenderTargetView, v, zero); CX(OMSetRenderTargets, 1, &v, NULL); view((float)w, (float)h);
    return v;
}
// tam giác phủ kín đích, theo chiều kim đồng hồ
#define FULL "float4 vs(uint i:SV_VertexID):SV_Position{float2 u=float2((i<<1)&2,i&2);return float4(u*float2(2,-2)+float2(-1,1),0.5,1);}\n"
static void full(ID3D11PixelShader *ps) {
    static ID3D11VertexShader *vs; if (!vs) vs = mkvs(FULL, "vs", NULL, 0, NULL);
    if (!vs) return;
    CX(IASetInputLayout, NULL); CX(IASetPrimitiveTopology, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    CX(VSSetShader, vs, NULL, 0); CX(PSSetShader, ps, NULL, 0); CX(Draw, 3, 0);
}


static HWND window(void) {
    static ATOM cls; WNDCLASSA w; memset(&w, 0, sizeof w); w.lpfnWndProc = DefWindowProcA; w.hInstance = GetModuleHandleA(NULL); w.lpszClassName = "VigilDxgiProbe";
    if (!cls) cls = RegisterClassA(&w);
    return CreateWindowExA(0, "VigilDxgiProbe", "", WS_POPUP, 0, 0, 64, 48, NULL, NULL, w.hInstance, NULL);
}
static void factory(void) {
    IDXGIFactory *f = NULL; IDXGIFactory1 *f1 = NULL; IDXGIFactory2 *f2 = NULL; IDXGIFactory5 *f5 = NULL; IDXGIAdapter *a = (IDXGIAdapter *)1; void *p = (void *)1; BOOL b = 7; UINT n = 8;
    static const GUID id = { 0x51223344, 0x5566, 0x7788, { 1, 2, 3, 4, 5, 6, 7, 8 } };
    P_HR("CreateDXGIFactory", CreateDXGIFactory(&IID_IDXGIFactory, (void **)&f)); P_HR("CreateDXGIFactory1", CreateDXGIFactory1(&IID_IDXGIFactory1, (void **)&f1)); P_HR("CreateDXGIFactory2", CreateDXGIFactory2(0, &IID_IDXGIFactory2, (void **)&f2));
    P_HR("wrong iid", CreateDXGIFactory1(&IID_IDXGIAdapter, &p)); P_NUM("wrong iid clears", p == NULL);
    REQ(f); REQ(f1); REQ(f2);
    P_NUM("separate factories", (void *)f != (void *)f1); P_NUM("factory refs", refs(f1)); P_NUM("is current", CALL0(f1, IsCurrent)); P_NUM("windowed stereo", CALL0(f2, IsWindowedStereoEnabled));
#define FQ(t) do { p = NULL; P_HR("QI " #t, CALL(f1, QueryInterface, &IID_##t, &p)); if (p) { IUnknown *q = (IUnknown *)p; REL(q); } } while (0)
    FQ(IDXGIFactory); FQ(IDXGIFactory2); FQ(IDXGIFactory3); FQ(IDXGIFactory4); FQ(IDXGIFactory5); FQ(IDXGIFactory6); FQ(IDXGIFactory7); FQ(IDXGIObject); FQ(IDXGIAdapter);
    P_HR("EnumAdapters far", CALL(f, EnumAdapters, 1000, &a)); P_NUM("EnumAdapters far clears", a == NULL); P_HR("EnumAdapters null", CALL(f, EnumAdapters, 0, NULL));
    P_HR("GetParent", CALL(f, GetParent, &IID_IUnknown, &p)); P_HR("private set", CALL(f, SetPrivateData, &id, 4, "abc")); { char o[8]; P_HR("private get", CALL(f, GetPrivateData, &id, &n, o)); P_NUM("private size", n); }
    P_HR("CreateSoftwareAdapter null", CALL(f, CreateSoftwareAdapter, NULL, &a)); a = NULL;
    CALL(f1, QueryInterface, &IID_IDXGIFactory5, (void **)&f5);
    if (f5) { P_HR("tearing query", CALL(f5, CheckFeatureSupport, DXGI_FEATURE_PRESENT_ALLOW_TEARING, &b, sizeof b)); P_NUM("tearing is bool", b == 0 || b == 1); P_HR("tearing wrong size", CALL(f5, CheckFeatureSupport, DXGI_FEATURE_PRESENT_ALLOW_TEARING, &b, 8)); P_HR("feature 99", CALL(f5, CheckFeatureSupport, (DXGI_FEATURE)99, &b, sizeof b)); }
    REL(f5); REL(f2); REL(f1); P_NUM("factory final release", CALL0(f, Release));
}
static void adapter(void) {
    IDXGIFactory6 *f = NULL; IDXGIAdapter1 *a = NULL, *b = NULL; IDXGIAdapter3 *a3 = NULL; IDXGIAdapter *c = NULL; IDXGIOutput *o = (IDXGIOutput *)1; DXGI_ADAPTER_DESC1 d, e; LARGE_INTEGER v; IDXGIFactory1 *up = NULL; DXGI_QUERY_VIDEO_MEMORY_INFO q; UINT i, seen = 0;
    CreateDXGIFactory1(&IID_IDXGIFactory6, (void **)&f); REQ(f);
    P_HR("EnumAdapters1 0", CALL(f, EnumAdapters1, 0, &a)); if (a) { P_HR("desc1", CALL(a, GetDesc1, &d)); P_NUM("name not empty", d.Description[0] != 0); P_NUM("vendor not zero", d.VendorId != 0); P_NUM("luid not zero", d.AdapterLuid.LowPart != 0 || d.AdapterLuid.HighPart != 0);
        P_HR("by luid", CALL(f, EnumAdapterByLuid, d.AdapterLuid, &IID_IDXGIAdapter1, (void **)&b)); if (b) { CALL(b, GetDesc1, &e); P_NUM("by luid same", !memcmp(&d.AdapterLuid, &e.AdapterLuid, sizeof(LUID))); } REL(b); }
    { LUID bad; bad.LowPart = 0x7fffff01; bad.HighPart = 0x1234; P_HR("by bad luid", CALL(f, EnumAdapterByLuid, bad, &IID_IDXGIAdapter1, (void **)&b)); REL(b); }
    P_HR("by preference", CALL(f, EnumAdapterByGpuPreference, 0, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, &IID_IDXGIAdapter1, (void **)&b)); REL(b); P_HR("by preference far", CALL(f, EnumAdapterByGpuPreference, 1000, DXGI_GPU_PREFERENCE_UNSPECIFIED, &IID_IDXGIAdapter1, (void **)&b)); REL(b);
    for (i = 0; i < 32; i++) { b = NULL; if (FAILED(CALL(f, EnumAdapters1, i, &b)) || !b) break; CALL(b, GetDesc1, &e); if (e.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) seen = 1; REL(b); }
    P_NUM("software adapter in list", seen); REL(a);
    P_HR("warp", CALL(f, EnumWarpAdapter, &IID_IDXGIAdapter1, (void **)&a)); REQ(a);
    memset(&d, 0, sizeof d); CALL(a, GetDesc1, &d); P_WSTR("warp name", d.Description); P_NUM("warp vendor", d.VendorId); P_NUM("warp device", d.DeviceId); P_NUM("warp flags", d.Flags); P_NUM("warp dedicated video", (long long)d.DedicatedVideoMemory == 0);
    P_HR("warp output", CALL(a, EnumOutputs, 0, &o)); P_NUM("warp output clears", o == NULL); if (o == (IDXGIOutput *)1) o = NULL; REL(o); P_HR("output far", CALL(a, EnumOutputs, 500, &o)); REL(o);
    P_HR("CheckInterface device", CALL(a, CheckInterfaceSupport, &IID_IDXGIDevice, &v)); P_HR("CheckInterface d3d11", CALL(a, CheckInterfaceSupport, &IID_ID3D11Device, &v));
    P_HR("GetParent factory", CALL(a, GetParent, &IID_IDXGIFactory1, (void **)&up)); P_NUM("parent same", (void *)up == (void *)f); REL(up);
    CALL(a, QueryInterface, &IID_IDXGIAdapter3, (void **)&a3); P_NUM("adapter3", a3 != NULL);
    if (a3) { P_HR("memory local", CALL(a3, QueryVideoMemoryInfo, 0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &q)); P_NUM("budget positive", q.Budget > 0); P_HR("memory node 5", CALL(a3, QueryVideoMemoryInfo, 5, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &q)); P_HR("memory group 9", CALL(a3, QueryVideoMemoryInfo, 0, (DXGI_MEMORY_SEGMENT_GROUP)9, &q)); P_HR("reserve 0", CALL(a3, SetVideoMemoryReservation, 0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, 0)); REL(a3); }
    CALL(a, QueryInterface, &IID_IDXGIAdapter, (void **)&c);
    if (c) { ID3D11Device *d1 = NULL; D3D_FEATURE_LEVEL fl = (D3D_FEATURE_LEVEL)0; P_HR("device on warp adapter", D3D11CreateDevice(c, D3D_DRIVER_TYPE_UNKNOWN, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &d1, &fl, NULL)); P_NUM("device on warp level", fl); REL(d1); REL(c); }
    REL(a); REL(f);
}
static void output(void) {
    IDXGIFactory1 *f = NULL; IDXGIAdapter1 *a = NULL; IDXGIOutput *o = NULL; IDXGIOutput1 *o1 = NULL; UINT i, n = 0, all; DXGI_OUTPUT_DESC d; DXGI_MODE_DESC w, m, *l;
    CreateDXGIFactory1(&IID_IDXGIFactory1, (void **)&f); REQ(f);
    for (i = 0; i < 16 && !o; i++) { if (FAILED(CALL(f, EnumAdapters1, i, &a)) || !a) break; CALL(a, EnumOutputs, 0, &o); REL(a); }
    REL(f); REQ(o);
    P_HR("desc", CALL(o, GetDesc, &d)); P_NUM("attached", d.AttachedToDesktop); P_NUM("monitor set", d.Monitor != NULL); P_NUM("area positive", d.DesktopCoordinates.right > d.DesktopCoordinates.left); P_NUM("name prefix", d.DeviceName[0] == '\\' && d.DeviceName[1] == '\\' && d.DeviceName[2] == '.');
    P_HR("mode count", CALL(o, GetDisplayModeList, DXGI_FORMAT_R8G8B8A8_UNORM, 0, &n, NULL)); P_NUM("has modes", n > 0); all = n;
    l = (DXGI_MODE_DESC *)calloc(all + 1, sizeof *l);
    if (all && l) { P_HR("mode list", CALL(o, GetDisplayModeList, DXGI_FORMAT_R8G8B8A8_UNORM, 0, &n, l)); P_NUM("list filled", n == all); P_NUM("list format", l[0].Format); P_NUM("list ascending", l[0].Width <= l[n - 1].Width);
        if (all > 1) { n = 1; P_HR("mode list short", CALL(o, GetDisplayModeList, DXGI_FORMAT_R8G8B8A8_UNORM, 0, &n, l)); } else P_SKIP("mode list short");
        memset(&w, 0, sizeof w); w.Width = l[0].Width; w.Height = l[0].Height; w.Format = DXGI_FORMAT_R8G8B8A8_UNORM; P_HR("closest", CALL(o, FindClosestMatchingMode, &w, &m, NULL)); P_NUM("closest exact", m.Width == w.Width && m.Height == w.Height); }
    free(l); memset(&w, 0, sizeof w); w.Width = 640; w.Format = DXGI_FORMAT_R8G8B8A8_UNORM; P_HR("closest width only", CALL(o, FindClosestMatchingMode, &w, &m, NULL)); w.Height = 480; w.Format = DXGI_FORMAT_UNKNOWN; P_HR("closest unknown format", CALL(o, FindClosestMatchingMode, &w, &m, NULL));
    n = 5; P_HR("modes of R32F", CALL(o, GetDisplayModeList, DXGI_FORMAT_R32_FLOAT, 0, &n, NULL)); P_NUM("modes of R32F count", n);
    CALL(o, QueryInterface, &IID_IDXGIOutput1, (void **)&o1); P_NUM("output1", o1 != NULL); REL(o1); REL(o);
}
static void base(DXGI_SWAP_CHAIN_DESC *d, HWND w) { memset(d, 0, sizeof *d); d->BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM; d->SampleDesc.Count = 1; d->BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT; d->BufferCount = 1; d->OutputWindow = w; d->Windowed = TRUE; }
static IDXGIFactory2 *devfac(void) { // factory đã sinh ra thiết bị
    IDXGIDevice *g = NULL; IDXGIAdapter *a = NULL; IDXGIFactory2 *f = NULL; CALL(D, QueryInterface, &IID_IDXGIDevice, (void **)&g); if (!g) return NULL; CALL(g, GetAdapter, &a); REL(g); if (!a) return NULL; CALL(a, GetParent, &IID_IDXGIFactory2, (void **)&f); REL(a); return f;
}
static void run_chain(IDXGIFactory2 *f, HWND w, DXGI_SWAP_EFFECT fx, UINT count) {
    DXGI_SWAP_CHAIN_DESC d, g; IDXGISwapChain *s = NULL; IDXGISwapChain1 *s1 = NULL; IDXGISwapChain3 *s3 = NULL; ID3D11Texture2D *t = NULL, *t2 = NULL; ID3D11RenderTargetView *v = NULL; D3D11_TEXTURE2D_DESC td; ID3D11Device *back = NULL; static const float red[4] = { 1, 0, 0, 1 }; UINT n = 99; BOOL full_ = 5; IDXGIOutput *o = NULL; DXGI_SWAP_CHAIN_DESC1 d1; HWND h = NULL; int i;
    base(&d, w); d.SwapEffect = fx; d.BufferCount = count; d.BufferDesc.RefreshRate.Numerator = 60; d.BufferDesc.RefreshRate.Denominator = 1;
    P_HR("create", CALL(f, CreateSwapChain, (IUnknown *)D, &d, &s)); REQ(s);
    P_NUM("refs", refs(s)); P_HR("GetDesc", CALL(s, GetDesc, &g)); P_NUM("width from window", g.BufferDesc.Width); P_NUM("height from window", g.BufferDesc.Height); P_NUM("refresh", g.BufferDesc.RefreshRate.Numerator); P_NUM("count", g.BufferCount); P_NUM("usage", g.BufferUsage); P_NUM("effect", g.SwapEffect); P_NUM("flags", g.Flags); P_NUM("windowed", g.Windowed); P_NUM("window same", g.OutputWindow == w);
    P_HR("GetDevice", CALL(s, GetDevice, &IID_ID3D11Device, (void **)&back)); P_NUM("device same", back == D); REL(back);
    P_HR("GetBuffer 0", CALL(s, GetBuffer, 0, &IID_ID3D11Texture2D, (void **)&t)); REQ(t); P_HR("GetBuffer 1", CALL(s, GetBuffer, 1, &IID_ID3D11Texture2D, (void **)&t2)); REL(t2); P_HR("GetBuffer 40", CALL(s, GetBuffer, 40, &IID_ID3D11Texture2D, (void **)&t2)); REL(t2); P_HR("GetBuffer wrong iid", CALL(s, GetBuffer, 0, &IID_ID3D11Buffer, (void **)&t2)); REL(t2);
    CALL(s, GetBuffer, 0, &IID_ID3D11Texture2D, (void **)&t2); P_NUM("GetBuffer stable", t == t2); REL(t2);
    CALL(t, GetDesc, &td); P_NUM("back width", td.Width); P_NUM("back mips", td.MipLevels); P_NUM("back array", td.ArraySize); P_NUM("back format", td.Format); P_NUM("back usage", td.Usage); P_NUM("back bind", td.BindFlags); P_NUM("back misc", td.MiscFlags); P_NUM("back cpu", td.CPUAccessFlags);
    P_HR("rtv", DV(CreateRenderTargetView, RES(t), NULL, &v)); if (v) { CX(ClearRenderTargetView, v, red); P_PX("clear back", t, 0, 3, 3); }
    P_HR("resize while held", CALL(s, ResizeBuffers, 0, 32, 32, DXGI_FORMAT_UNKNOWN, 0)); CALL(s, GetDesc, &g); P_NUM("size after failed resize", g.BufferDesc.Width);
    REL(v); REL(t); CALL0(C, ClearState); CALL0(C, Flush);
    P_HR("resize", CALL(s, ResizeBuffers, 0, 32, 24, DXGI_FORMAT_UNKNOWN, 0)); CALL(s, GetDesc, &g); P_NUM("resized width", g.BufferDesc.Width); P_NUM("resized height", g.BufferDesc.Height); P_NUM("resized count", g.BufferCount);
    P_HR("resize to window", CALL(s, ResizeBuffers, count, 0, 0, DXGI_FORMAT_B8G8R8A8_UNORM, 0)); CALL(s, GetDesc, &g); P_NUM("window width again", g.BufferDesc.Width); P_NUM("new format", g.BufferDesc.Format);
    P_HR("resize typeless", CALL(s, ResizeBuffers, count, 0, 0, DXGI_FORMAT_R8G8B8A8_TYPELESS, 0)); P_HR("resize 17 buffers", CALL(s, ResizeBuffers, 17, 0, 0, DXGI_FORMAT_UNKNOWN, 0));
    P_HR("last count", CALL(s, GetLastPresentCount, &n)); P_NUM("count before present", n);
    for (i = 0; i < 3; i++) { static const char *nm[3] = { "present 0 ok", "present 1 ok", "present 2 ok" }; P_NUM(nm[i], SUCCEEDED(CALL(s, Present, 0, 0))); }
    P_NUM("present test ok", SUCCEEDED(CALL(s, Present, 0, DXGI_PRESENT_TEST))); P_HR("present interval 5", CALL(s, Present, 5, 0)); P_HR("present tearing without flag", CALL(s, Present, 0, DXGI_PRESENT_ALLOW_TEARING));
    P_HR("fullscreen state", CALL(s, GetFullscreenState, &full_, &o)); P_NUM("fullscreen", full_); P_NUM("fullscreen output", o == NULL); REL(o); P_HR("set windowed again", CALL(s, SetFullscreenState, FALSE, NULL)); P_HR("resize target", CALL(s, ResizeTarget, &d.BufferDesc)); P_HR("resize target null", CALL(s, ResizeTarget, NULL));
    CALL(s, QueryInterface, &IID_IDXGISwapChain1, (void **)&s1); CALL(s, QueryInterface, &IID_IDXGISwapChain3, (void **)&s3);
    if (s1) { DXGI_RGBA bg; DXGI_MODE_ROTATION rot = (DXGI_MODE_ROTATION)9; P_HR("desc1", CALL(s1, GetDesc1, &d1)); P_NUM("scaling", d1.Scaling); P_NUM("alpha", d1.AlphaMode); P_NUM("stereo", d1.Stereo); P_HR("GetHwnd", CALL(s1, GetHwnd, &h)); P_NUM("hwnd same", h == w); P_HR("GetCoreWindow", CALL(s1, GetCoreWindow, &IID_IUnknown, (void **)&o)); o = NULL; P_NUM("temp mono", CALL0(s1, IsTemporaryMonoSupported)); P_HR("background", CALL(s1, GetBackgroundColor, &bg)); P_HR("rotation", CALL(s1, GetRotation, &rot)); REL(s1); }
    if (s3) { UINT cs = 99, lat = 0; P_NUM("current index", CALL0(s3, GetCurrentBackBufferIndex)); P_HR("color space check", CALL(s3, CheckColorSpaceSupport, DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709, &cs)); P_NUM("color space present", cs & 1); P_HR("set color space", CALL(s3, SetColorSpace1, DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709)); P_HR("latency without waitable", CALL(s3, SetMaximumFrameLatency, 2)); P_HR("get latency without waitable", CALL(s3, GetMaximumFrameLatency, &lat)); P_NUM("no waitable object", CALL0(s3, GetFrameLatencyWaitableObject) == NULL); REL(s3); }
    P_NUM("final release", CALL0(s, Release)); CALL0(C, Flush);
}
#define CHAIN(name, fx, count) static void name(void) { HWND w; IDXGIFactory2 *f; if (!dev()) return; w = window(); f = devfac(); REQ(w); REQ(f); run_chain(f, w, fx, count); REL(f); DestroyWindow(w); }
CHAIN(chain_discard, DXGI_SWAP_EFFECT_DISCARD, 1) CHAIN(chain_sequential, DXGI_SWAP_EFFECT_SEQUENTIAL, 2) CHAIN(chain_flip, DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL, 2) CHAIN(chain_flipdiscard, DXGI_SWAP_EFFECT_FLIP_DISCARD, 3)
static void chain_errors(void) {
    IDXGIFactory2 *f; HWND w; DXGI_SWAP_CHAIN_DESC d; IDXGISwapChain *s = NULL;
    if (!dev()) return;
    w = window(); f = devfac(); REQ(w); REQ(f);
#define BAD(name, change) base(&d, w); change; s = NULL; P_HR(name, CALL(f, CreateSwapChain, (IUnknown *)D, &d, &s)); REL(s); CALL0(C, Flush)
    BAD("count 0", d.BufferCount = 0); BAD("count 17", d.BufferCount = 17); BAD("samples 0", d.SampleDesc.Count = 0); BAD("format unknown", d.BufferDesc.Format = DXGI_FORMAT_UNKNOWN); BAD("format typeless", d.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_TYPELESS); BAD("format depth", d.BufferDesc.Format = DXGI_FORMAT_D32_FLOAT); BAD("format bc1", d.BufferDesc.Format = DXGI_FORMAT_BC1_UNORM);
    BAD("window null", d.OutputWindow = NULL); BAD("window bad", d.OutputWindow = (HWND)(ULONG_PTR)0x7ffffff0); BAD("effect 2", d.SwapEffect = (DXGI_SWAP_EFFECT)2); BAD("effect 9", d.SwapEffect = (DXGI_SWAP_EFFECT)9); BAD("no usage", d.BufferUsage = 0);
    BAD("flip one buffer", d.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD); BAD("flip srgb", (d.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD, d.BufferCount = 2, d.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB)); BAD("flip msaa", (d.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD, d.BufferCount = 2, d.SampleDesc.Count = 4));
    BAD("blt msaa 4", d.SampleDesc.Count = 4); BAD("blt srgb", d.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB); BAD("blt bgra", d.BufferDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM); BAD("blt rgba16f", d.BufferDesc.Format = DXGI_FORMAT_R16G16B16A16_FLOAT); BAD("blt rgb10a2", d.BufferDesc.Format = DXGI_FORMAT_R10G10B10A2_UNORM); BAD("flip rgba16f", (d.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD, d.BufferCount = 2, d.BufferDesc.Format = DXGI_FORMAT_R16G16B16A16_FLOAT));
    BAD("blt waitable", d.Flags = DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT); BAD("blt tearing", d.Flags = DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING); BAD("mode switch flag", d.Flags = DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH); BAD("sampled usage", d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT | DXGI_USAGE_SHADER_INPUT); BAD("uav usage", d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT | DXGI_USAGE_UNORDERED_ACCESS); BAD("huge size", (d.BufferDesc.Width = 20000, d.BufferDesc.Height = 20000));
    base(&d, w); P_HR("device null", CALL(f, CreateSwapChain, NULL, &d, &s)); P_HR("desc null", CALL(f, CreateSwapChain, (IUnknown *)D, NULL, &s)); P_HR("out null", CALL(f, CreateSwapChain, (IUnknown *)D, &d, NULL));
    REL(f); DestroyWindow(w);
}
static void chain_hwnd(void) {
    IDXGIFactory2 *f; HWND w, got = NULL; DXGI_SWAP_CHAIN_DESC1 d; IDXGISwapChain1 *s = NULL, *two = NULL; IDXGISwapChain2 *s2 = NULL; UINT x = 0, y = 0; HANDLE h; DXGI_PRESENT_PARAMETERS pp; DXGI_SWAP_CHAIN_FULLSCREEN_DESC fd;
    if (!dev()) return;
    w = window(); f = devfac(); REQ(w); REQ(f); memset(&d, 0, sizeof d); memset(&pp, 0, sizeof pp);
    d.Format = DXGI_FORMAT_B8G8R8A8_UNORM; d.SampleDesc.Count = 1; d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT; d.BufferCount = 2; d.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD; d.Flags = DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;
    P_HR("create waitable", CALL(f, CreateSwapChainForHwnd, (IUnknown *)D, w, &d, NULL, NULL, &s)); REQ(s);
    P_HR("second flip chain on window", CALL(f, CreateSwapChainForHwnd, (IUnknown *)D, w, &d, NULL, NULL, &two)); REL(two);
    CALL(s, QueryInterface, &IID_IDXGISwapChain2, (void **)&s2); REQ(s2);
    P_HR("latency default hr", CALL(s2, GetMaximumFrameLatency, &x)); P_NUM("latency default", x); P_HR("latency 2", CALL(s2, SetMaximumFrameLatency, 2)); P_HR("latency 0", CALL(s2, SetMaximumFrameLatency, 0)); P_HR("latency 17", CALL(s2, SetMaximumFrameLatency, 17)); CALL(s2, GetMaximumFrameLatency, &x); P_NUM("latency now", x);
    h = CALL0(s2, GetFrameLatencyWaitableObject); P_NUM("waitable", h != NULL); if (h) { P_NUM("wait first", WaitForSingleObject(h, 1000)); CloseHandle(h); }
    P_HR("source size", CALL(s2, GetSourceSize, &x, &y)); P_NUM("source width", x); P_NUM("source height", y); P_HR("set source", CALL(s2, SetSourceSize, 16, 16)); CALL(s2, GetSourceSize, &x, &y); P_NUM("source now", x); P_HR("source too big", CALL(s2, SetSourceSize, 100, 100)); P_HR("matrix without composition", CALL(s2, SetMatrixTransform, &(DXGI_MATRIX_3X2_F){ 1, 0, 0, 1, 0, 0 }));
    P_NUM("present1 ok", SUCCEEDED(CALL(s, Present1, 0, 0, &pp))); P_HR("fullscreen desc", CALL(s, GetFullscreenDesc, &fd)); P_NUM("fullscreen desc windowed", fd.Windowed); P_HR("resize drops waitable", CALL(s, ResizeBuffers, 2, 32, 32, DXGI_FORMAT_UNKNOWN, 0)); P_HR("resize keeps waitable", CALL(s, ResizeBuffers, 2, 32, 32, DXGI_FORMAT_UNKNOWN, DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT)); P_HR("resize to one buffer", CALL(s, ResizeBuffers, 1, 32, 32, DXGI_FORMAT_UNKNOWN, DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT));
    REL(s2); REL(s); CALL0(C, ClearState); CALL0(C, Flush);
    P_HR("association", CALL(f, MakeWindowAssociation, w, DXGI_MWA_NO_ALT_ENTER)); P_HR("get association", CALL(f, GetWindowAssociation, &got)); P_NUM("association same", got == w); P_HR("association flags 8", CALL(f, MakeWindowAssociation, w, 8)); P_HR("association null window", CALL(f, MakeWindowAssociation, NULL, 0)); P_HR("association null flags", CALL(f, MakeWindowAssociation, NULL, DXGI_MWA_NO_ALT_ENTER));
    d.Flags = 0; d.Width = d.Height = 0; P_HR("composition zero size", CALL(f, CreateSwapChainForComposition, (IUnknown *)D, &d, NULL, &s)); REL(s); d.Width = d.Height = 16; P_HR("composition", CALL(f, CreateSwapChainForComposition, (IUnknown *)D, &d, NULL, &s)); if (s) P_HR("composition GetHwnd", CALL(s, GetHwnd, &got)); REL(s);
    REL(f); DestroyWindow(w);
}
PROBE_MAIN({ "factory", factory }, { "adapter", adapter }, { "output", output }, { "chain_discard", chain_discard }, { "chain_sequential", chain_sequential }, { "chain_flip", chain_flip }, { "chain_flipdiscard", chain_flipdiscard }, { "chain_errors", chain_errors }, { "chain_hwnd", chain_hwnd })
