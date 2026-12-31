// Tạo thiết bị, mức tính năng, giao diện, đếm lượt giữ, dữ liệu riêng.
#define COBJMACROS
#define INITGUID
#include "../probe.h"
#include <d3d11_1.h>
#include <d3dcompiler.h>
#include <d3d11_4.h>
#include <d3d10_1.h>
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


static HRESULT mk(D3D_DRIVER_TYPE type, UINT flags, const D3D_FEATURE_LEVEL *lv, UINT n, UINT sdk, ID3D11Device **d, D3D_FEATURE_LEVEL *got) {
    return D3D11CreateDevice(NULL, type, NULL, flags, lv, n, sdk, d, got, NULL);
}
static void create(void) {
    ID3D11Device *d = NULL; ID3D11DeviceContext *c = NULL; D3D_FEATURE_LEVEL fl = (D3D_FEATURE_LEVEL)0;
    P_HR("warp default", D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &d, &fl, &c));
    P_NUM("warp default level", fl); P_NUM("device set", d != NULL); P_NUM("context set", c != NULL);
    REQ(d); REQ(c);
    P_NUM("GetFeatureLevel same", CALL0(d, GetFeatureLevel) == fl);
    P_NUM("creation flags", CALL0(d, GetCreationFlags)); P_HR("removed reason", CALL0(d, GetDeviceRemovedReason));
    P_NUM("exception mode default", CALL0(d, GetExceptionMode));
    P_HR("SetExceptionMode 1", CALL(d, SetExceptionMode, D3D11_RAISE_FLAG_DRIVER_INTERNAL_ERROR)); P_NUM("exception mode 1", CALL0(d, GetExceptionMode));
    P_HR("SetExceptionMode bad", CALL(d, SetExceptionMode, 0x80)); P_NUM("exception mode after bad", CALL0(d, GetExceptionMode));
    P_NUM("context type", CALL0(c, GetType)); P_NUM("context flags", CALL0(c, GetContextFlags));
    REL(c); REL(d);
    P_HR("all outputs null", D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, 0, NULL, 0, D3D11_SDK_VERSION, NULL, NULL, NULL));
    P_HR("only level", D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, 0, NULL, 0, D3D11_SDK_VERSION, NULL, &fl, NULL));
    P_HR("only context", D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, 0, NULL, 0, D3D11_SDK_VERSION, NULL, NULL, &c));
    P_NUM("only context set", c != NULL); REL(c);
    P_HR("with null chain desc", D3D11CreateDeviceAndSwapChain(NULL, D3D_DRIVER_TYPE_WARP, NULL, 0, NULL, 0, D3D11_SDK_VERSION, NULL, NULL, &d, &fl, &c));
    P_NUM("with null chain device", d != NULL); REL(c); REL(d);
}
static void levels(void) {
    static const struct { const char *n; D3D_FEATURE_LEVEL v; } t[] = { { "9_1", D3D_FEATURE_LEVEL_9_1 }, { "9_2", D3D_FEATURE_LEVEL_9_2 }, { "9_3", D3D_FEATURE_LEVEL_9_3 }, { "10_0", D3D_FEATURE_LEVEL_10_0 }, { "10_1", D3D_FEATURE_LEVEL_10_1 }, { "11_0", D3D_FEATURE_LEVEL_11_0 }, { "11_1", D3D_FEATURE_LEVEL_11_1 } };
    D3D_FEATURE_LEVEL two[3], got; ID3D11Device *d; char s[64]; int i;
    for (i = 0; i < 7; i++) {
        d = NULL; got = (D3D_FEATURE_LEVEL)0;
        sprintf(s, "level %s", t[i].n); P_HR(s, mk(D3D_DRIVER_TYPE_WARP, 0, &t[i].v, 1, D3D11_SDK_VERSION, &d, &got));
        sprintf(s, "level %s got", t[i].n); P_NUM(s, got); REL(d);
    }
    two[0] = D3D_FEATURE_LEVEL_10_0; two[1] = D3D_FEATURE_LEVEL_11_0; d = NULL; got = (D3D_FEATURE_LEVEL)0;
    P_HR("order 10_0 11_0", mk(D3D_DRIVER_TYPE_WARP, 0, two, 2, D3D11_SDK_VERSION, &d, &got)); P_NUM("order 10_0 11_0 got", got); REL(d);
    two[0] = D3D_FEATURE_LEVEL_11_1; got = (D3D_FEATURE_LEVEL)0;
    P_HR("order 11_1 11_0", mk(D3D_DRIVER_TYPE_WARP, 0, two, 2, D3D11_SDK_VERSION, &d, &got)); P_NUM("order 11_1 11_0 at least 11_0", got >= D3D_FEATURE_LEVEL_11_0); REL(d);
    two[0] = (D3D_FEATURE_LEVEL)0x1234; two[1] = D3D_FEATURE_LEVEL_11_0; got = (D3D_FEATURE_LEVEL)0;
    P_HR("bad level first", mk(D3D_DRIVER_TYPE_WARP, 0, two, 2, D3D11_SDK_VERSION, &d, &got)); P_NUM("bad level first got", got); REL(d);
    got = (D3D_FEATURE_LEVEL)7; P_HR("bad level only", mk(D3D_DRIVER_TYPE_WARP, 0, two, 1, D3D11_SDK_VERSION, &d, &got)); P_NUM("bad level only device", d != NULL); REL(d);
    P_HR("levels with count 0", mk(D3D_DRIVER_TYPE_WARP, 0, two, 0, D3D11_SDK_VERSION, &d, &got)); REL(d);
    P_HR("null levels with count 1", mk(D3D_DRIVER_TYPE_WARP, 0, NULL, 1, D3D11_SDK_VERSION, &d, &got)); REL(d);
}
static void params(void) {
    ID3D11Device *d = NULL; ID3D11DeviceContext *c = NULL; D3D_FEATURE_LEVEL got; IDXGIFactory1 *f = NULL; IDXGIAdapter *a = NULL;
    P_HR("sdk 6", mk(D3D_DRIVER_TYPE_WARP, 0, NULL, 0, 6, &d, &got)); P_NUM("sdk 6 device", d != NULL); REL(d);
    P_HR("unknown without adapter", mk(D3D_DRIVER_TYPE_UNKNOWN, 0, NULL, 0, D3D11_SDK_VERSION, &d, &got)); REL(d);
    P_HR("software without module", mk(D3D_DRIVER_TYPE_SOFTWARE, 0, NULL, 0, D3D11_SDK_VERSION, &d, &got)); REL(d);
    P_HR("driver type 77", mk((D3D_DRIVER_TYPE)77, 0, NULL, 0, D3D11_SDK_VERSION, &d, &got)); REL(d);
    P_HR("flags bgra", mk(D3D_DRIVER_TYPE_WARP, D3D11_CREATE_DEVICE_BGRA_SUPPORT, NULL, 0, D3D11_SDK_VERSION, &d, &got)); if (d) P_NUM("flags bgra read", CALL0(d, GetCreationFlags)); REL(d);
    P_HR("flags unknown bit", mk(D3D_DRIVER_TYPE_WARP, 0x40000000, NULL, 0, D3D11_SDK_VERSION, &d, &got)); REL(d);
    P_HR("flags single threaded", mk(D3D_DRIVER_TYPE_WARP, D3D11_CREATE_DEVICE_SINGLETHREADED, NULL, 0, D3D11_SDK_VERSION, &d, &got));
    if (d) { P_NUM("single threaded read", CALL0(d, GetCreationFlags)); P_HR("single threaded deferred context", CALL(d, CreateDeferredContext, 0, &c)); P_NUM("single threaded deferred set", c != NULL); REL(c); }
    REL(d);
    P_HR("factory", CreateDXGIFactory1(&IID_IDXGIFactory1, (void **)&f)); REQ(f);
    CALL(f, EnumAdapters, 0, &a); REL(f); REQ(a);
    P_HR("adapter with warp type", D3D11CreateDevice(a, D3D_DRIVER_TYPE_WARP, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &d, &got, NULL)); REL(d);
    P_HR("adapter with hardware type", D3D11CreateDevice(a, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &d, &got, NULL)); REL(d);
    P_HR("adapter with software module", D3D11CreateDevice(a, D3D_DRIVER_TYPE_UNKNOWN, GetModuleHandleA(NULL), 0, NULL, 0, D3D11_SDK_VERSION, &d, &got, NULL)); REL(d);
    P_HR("adapter with unknown type", D3D11CreateDevice(a, D3D_DRIVER_TYPE_UNKNOWN, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &d, &got, NULL)); P_NUM("adapter device", d != NULL); REL(d);
    REL(a);
}
static void features(void) {
    static const BYTE size[20] = { 8, 4, 8, 8, 4, 56, 4, 4, 8, 4, 16, 4, 4, 16, 32, 4, 8, 4, 4, 4 }; // đúng thứ tự D3D11_FEATURE
    BYTE b[128]; char s[64]; int i; D3D11_FEATURE_DATA_D3D10_X_HARDWARE_OPTIONS x;
    if (!dev()) return;
    for (i = 0; i < 20; i++) {
        memset(b, 0, sizeof b); if (i == 2 || i == 3) b[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
        sprintf(s, "feature %d", i); P_HR(s, DV(CheckFeatureSupport, (D3D11_FEATURE)i, b, size[i]));
        sprintf(s, "feature %d wrong size", i); P_HR(s, DV(CheckFeatureSupport, (D3D11_FEATURE)i, b, size[i] + 4u));
    }
    P_HR("feature 500", DV(CheckFeatureSupport, (D3D11_FEATURE)500, b, 4));
    memset(&x, 0, sizeof x); DV(CheckFeatureSupport, D3D11_FEATURE_D3D10_X_HARDWARE_OPTIONS, &x, sizeof x); P_NUM("compute 4x at 11_0", x.ComputeShaders_Plus_RawAndStructuredBuffers_Via_Shader_4_x != 0);
}
static void qi(void *o, const char *what, const char *name, const IID *iid) { // chỉ in có nhận hay không, và mã lỗi
    void *p = NULL; char s[96]; sprintf(s, "%s %s", what, name); IUnknown *u = (IUnknown *)o;
    P_HR(s, u->lpVtbl->QueryInterface(u, iid, &p)); if (p) { IUnknown *q = (IUnknown *)p; q->lpVtbl->Release(q); }
}
#define QI(o, what, t) qi(o, what, #t, &IID_##t)
static void interfaces(void) {
    IUnknown *u1 = NULL, *u2 = NULL; IDXGIDevice *g = NULL; ID3D11Buffer *b; ID3D11Texture2D *t, *m, *a; ID3D11Device *back = NULL; ID3D11DeviceContext *c2 = NULL; void *p = (void *)1;
    if (!dev()) return;
    QI(D, "device", IUnknown); QI(D, "device", ID3D11Device); QI(D, "device", ID3D11Device1); QI(D, "device", ID3D11Device2); QI(D, "device", ID3D11Device3); QI(D, "device", ID3D11Device4); QI(D, "device", ID3D11Device5);
    QI(D, "device", IDXGIDevice); QI(D, "device", IDXGIDevice1); QI(D, "device", IDXGIDevice2); QI(D, "device", IDXGIDevice3); QI(D, "device", IDXGIObject); QI(D, "device", IDXGIAdapter);
    QI(D, "device", ID3D10Device); QI(D, "device", ID3D10Multithread); QI(D, "device", ID3D11Multithread); QI(D, "device", ID3D11DeviceContext); QI(D, "device", ID3D11Debug); QI(D, "device", ID3D11InfoQueue);
    QI(C, "context", ID3D11DeviceContext); QI(C, "context", ID3D11DeviceContext1); QI(C, "context", ID3D11DeviceContext2); QI(C, "context", ID3D11DeviceContext3); QI(C, "context", ID3D11DeviceContext4); QI(C, "context", ID3D11DeviceChild);
    QI(C, "context", ID3DUserDefinedAnnotation); QI(C, "context", ID3D11Multithread); QI(C, "context", ID3D11Device); QI(C, "context", ID3D10Multithread);
    CALL(D, QueryInterface, &IID_IUnknown, (void **)&u1); CALL(D, QueryInterface, &IID_IDXGIDevice, (void **)&g);
    if (g) { CALL(g, QueryInterface, &IID_IUnknown, (void **)&u2); P_NUM("IUnknown identity", u1 == u2); REL(u2); CALL(g, QueryInterface, &IID_ID3D11Device, (void **)&back); P_NUM("device from dxgi same", back == D); REL(back); REL(g); }
    REL(u1);
    CALL(D, QueryInterface, &IID_ID3D11DeviceContext, &p); P_NUM("failed QI clears pointer", p == NULL);
    CALL(D, GetImmediateContext, &c2); P_NUM("immediate context same", c2 == C); REL(c2);
    CALL(C, GetDevice, &back); P_NUM("context device same", back == D); REL(back);
    b = mkbuf(64, D3D11_BIND_VERTEX_BUFFER, D3D11_USAGE_DEFAULT, 0, 0, 0, NULL); t = mktex(8, 8, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_RENDER_TARGET, 0, 1);
    m = mktex(8, 8, 0, 1, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_SHADER_RESOURCE, 0, 1); a = mktex(8, 8, 1, 2, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_SHADER_RESOURCE, 0, 1);
    REQ(b); REQ(t); REQ(m); REQ(a);
    QI(b, "buffer", ID3D11Resource); QI(b, "buffer", ID3D11Buffer); QI(b, "buffer", ID3D11Texture2D); QI(b, "buffer", IDXGIResource); QI(b, "buffer", IDXGISurface);
    QI(t, "texture", ID3D11Texture2D); QI(t, "texture", ID3D11Texture2D1); QI(t, "texture", ID3D11Buffer); QI(t, "texture", IDXGIResource); QI(t, "texture", IDXGIResource1); QI(t, "texture", IDXGISurface); QI(t, "texture", IDXGISurface1); QI(t, "texture", IDXGISurface2);
    QI(t, "texture", IDXGIKeyedMutex); QI(t, "texture", ID3D10Texture2D); QI(m, "mipped texture", IDXGISurface); QI(a, "array texture", IDXGISurface); QI(a, "array texture", IDXGISurface2);
    REL(b); REL(t); REL(m); REL(a);
}
static void counting(void) {
    ID3D11Texture2D *t; ID3D11ShaderResourceView *v = NULL; ID3D11RenderTargetView *r = NULL; ID3D11Resource *q = NULL; ID3D11Buffer *b; ID3D11Device *d = NULL; ID3D11DeviceContext *c = NULL; unsigned long n; D3D_FEATURE_LEVEL fl;
    P_HR("fresh device", D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &d, &fl, &c)); REQ(d); REQ(c);
    P_NUM("context refs", refs(c)); n = refs(d); REL(c); P_NUM("device drop when context released", (long)(n - refs(d))); P_NUM("fresh device final release", CALL0(d, Release)); d = NULL;
    if (!dev()) return;
    n = refs(D); b = mkbuf(64, D3D11_BIND_VERTEX_BUFFER, D3D11_USAGE_DEFAULT, 0, 0, 0, NULL); REQ(b);
    P_NUM("new buffer refs", refs(b)); P_NUM("device gained by buffer", (long)(refs(D) - n)); { UINT s = 4, o = 0; CX(IASetVertexBuffers, 0, 1, &b, &s, &o); } P_NUM("bound buffer refs", refs(b));
    { ID3D11Buffer *g = NULL; UINT s, o; CX(IAGetVertexBuffers, 0, 1, &g, &s, &o); P_NUM("get returns same", g == b); P_NUM("refs after get", refs(b)); REL(g); }
    P_NUM("release while bound", CALL0(b, Release)); { ID3D11Buffer *g = NULL, *none = NULL; UINT s = 0, o = 0; CX(IAGetVertexBuffers, 0, 1, &g, &s, &o); P_NUM("still bound", g == b); P_NUM("stride kept", s); P_NUM("revived release", g ? (long)CALL0(g, Release) : -1); CX(IASetVertexBuffers, 0, 1, &none, &o, &o); }
    P_NUM("device refs back", (long)(refs(D) - n));
    t = mktex(8, 8, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET, 0, 1); REQ(t);
    DV(CreateShaderResourceView, RES(t), NULL, &v); DV(CreateRenderTargetView, RES(t), NULL, &r); REQ(v); REQ(r);
    P_NUM("texture refs with two views", refs(t)); P_NUM("view refs", refs(v)); CALL(v, GetResource, &q); P_NUM("view resource same", q == RES(t)); P_NUM("texture refs after GetResource", refs(t)); REL(q);
    P_NUM("texture release under view", CALL0(t, Release)); CALL(v, GetResource, &q); P_NUM("resource alive under view", q != NULL); REL(q);
    P_NUM("view final release", CALL0(v, Release)); P_NUM("second view final release", CALL0(r, Release)); P_NUM("device refs after views", (long)(refs(D) - n));
}
static void priv(void) {
    static const GUID id = { 0x11223344, 0x5566, 0x7788, { 1, 2, 3, 4, 5, 6, 7, 8 } }; char in[8] = "abcdefg", out[8]; UINT n; ID3D11Buffer *b, *x = NULL, *g = NULL;
    if (!dev()) return;
    b = mkbuf(64, D3D11_BIND_VERTEX_BUFFER, D3D11_USAGE_DEFAULT, 0, 0, 0, NULL); x = mkbuf(64, D3D11_BIND_INDEX_BUFFER, D3D11_USAGE_DEFAULT, 0, 0, 0, NULL); REQ(b); REQ(x);
    n = 8; memset(out, 0, 8); P_HR("get missing", CALL(b, GetPrivateData, &id, &n, out)); P_NUM("get missing size", n);
    P_HR("set", CALL(b, SetPrivateData, &id, 8, in)); n = 8; P_HR("get", CALL(b, GetPrivateData, &id, &n, out)); P_NUM("get size", n); P_NUM("get equal", !memcmp(in, out, 8));
    n = 0; P_HR("ask size", CALL(b, GetPrivateData, &id, &n, NULL)); P_NUM("asked size", n);
    n = 4; P_HR("small buffer", CALL(b, GetPrivateData, &id, &n, out)); P_NUM("small buffer size", n);
    n = 16; { char big[16]; P_HR("large buffer", CALL(b, GetPrivateData, &id, &n, big)); P_NUM("large buffer size", n); }
    P_HR("set shorter", CALL(b, SetPrivateData, &id, 3, in)); n = 8; CALL(b, GetPrivateData, &id, &n, out); P_NUM("shorter size", n);
    P_HR("clear", CALL(b, SetPrivateData, &id, 0, NULL)); P_HR("clear again", CALL(b, SetPrivateData, &id, 0, NULL)); n = 8; P_HR("get cleared", CALL(b, GetPrivateData, &id, &n, out));
    P_HR("set interface", CALL(b, SetPrivateDataInterface, &id, (IUnknown *)x)); P_NUM("interface refs", refs(x)); n = sizeof g; P_HR("get interface", CALL(b, GetPrivateData, &id, &n, &g)); P_NUM("got interface", g == x); P_NUM("interface refs after get", refs(x)); REL(g);
    P_HR("overwrite interface", CALL(b, SetPrivateData, &id, 8, in)); P_NUM("interface refs after overwrite", refs(x));
    CALL(b, SetPrivateDataInterface, &id, (IUnknown *)x); REL(b); P_NUM("interface refs after owner gone", refs(x)); REL(x);
    P_HR("device set", DV(SetPrivateData, &id, 8, in)); n = 8; P_HR("device get", DV(GetPrivateData, &id, &n, out)); DV(SetPrivateData, &id, 0, NULL);
}
static void dxgidev(void) {
    IDXGIDevice *g = NULL; IDXGIDevice1 *g1 = NULL; IDXGIAdapter *a = NULL, *a2 = NULL; IDXGIFactory *f = NULL; INT pr = 55; UINT n = 0; DXGI_SURFACE_DESC sd, got; IDXGISurface *s = NULL; ID3D11Texture2D *t = NULL; DXGI_ADAPTER_DESC ad; HANDLE ev;
    IDXGIDevice2 *g2 = NULL;
    if (!dev()) return;
    CALL(D, QueryInterface, &IID_IDXGIDevice, (void **)&g); REQ(g);
    P_HR("GetAdapter", CALL(g, GetAdapter, &a)); REQ(a); CALL(g, GetAdapter, &a2); P_NUM("adapter pointer stable", a == a2); REL(a2);
    P_HR("GetParent adapter", CALL(g, GetParent, &IID_IDXGIAdapter, (void **)&a2)); REL(a2); P_HR("adapter GetParent factory", CALL(a, GetParent, &IID_IDXGIFactory, (void **)&f)); REL(f); P_HR("GetParent wrong type", CALL(g, GetParent, &IID_IDXGIFactory, (void **)&f)); REL(f);
    P_HR("adapter desc", CALL(a, GetDesc, &ad)); P_WSTR("warp adapter name", ad.Description); P_NUM("warp vendor", ad.VendorId); REL(a);
    P_HR("get priority", CALL(g, GetGPUThreadPriority, &pr)); P_NUM("priority", pr); P_HR("priority 8", CALL(g, SetGPUThreadPriority, 8)); P_HR("priority 0", CALL(g, SetGPUThreadPriority, 0));
    memset(&sd, 0, sizeof sd); sd.Width = 16; sd.Height = 8; sd.Format = DXGI_FORMAT_R8G8B8A8_UNORM; sd.SampleDesc.Count = 1;
    P_HR("CreateSurface", CALL(g, CreateSurface, &sd, 1, DXGI_USAGE_RENDER_TARGET_OUTPUT, NULL, &s));
    if (s) { P_HR("surface desc", CALL(s, GetDesc, &got)); P_NUM("surface width", got.Width); P_NUM("surface format", got.Format); CALL(s, QueryInterface, &IID_ID3D11Texture2D, (void **)&t); P_NUM("surface is texture", t != NULL); REL(t); REL(s); }
    CALL(g, QueryInterface, &IID_IDXGIDevice1, (void **)&g1); CALL(g, QueryInterface, &IID_IDXGIDevice2, (void **)&g2); REL(g);
    if (g1) { P_HR("latency get", CALL(g1, GetMaximumFrameLatency, &n)); P_NUM("latency default", n); P_HR("latency 1", CALL(g1, SetMaximumFrameLatency, 1)); CALL(g1, GetMaximumFrameLatency, &n); P_NUM("latency now", n); P_HR("latency 17", CALL(g1, SetMaximumFrameLatency, 17)); P_HR("latency 0", CALL(g1, SetMaximumFrameLatency, 0)); CALL(g1, GetMaximumFrameLatency, &n); P_NUM("latency reset", n); REL(g1); }
    if (g2) { ev = CreateEventA(NULL, FALSE, FALSE, NULL); P_HR("EnqueueSetEvent", CALL(g2, EnqueueSetEvent, ev)); P_NUM("event signalled", WaitForSingleObject(ev, 5000)); CloseHandle(ev); REL(g2); }
}
static void annotation(void) {
    ID3DUserDefinedAnnotation *n = NULL; ID3D11Multithread *m = NULL; ID3D11Device1 *d1 = NULL;
    if (!dev()) return;
    CALL(C, QueryInterface, &IID_ID3DUserDefinedAnnotation, (void **)&n); CALL(C, QueryInterface, &IID_ID3D11Multithread, (void **)&m);
    if (n) { P_NUM("status", CALL0(n, GetStatus)); P_NUM("begin", CALL(n, BeginEvent, L"a")); P_NUM("end", CALL0(n, EndEvent)); P_NUM("end unmatched", CALL0(n, EndEvent)); CALL(n, SetMarker, L"m"); REL(n); }
    if (m) { P_NUM("protected default", CALL0(m, GetMultithreadProtected)); P_NUM("protect previous", CALL(m, SetMultithreadProtected, TRUE)); P_NUM("protected now", CALL0(m, GetMultithreadProtected)); CALL0(m, Enter); CALL0(m, Leave); P_NUM("unprotect previous", CALL(m, SetMultithreadProtected, FALSE)); REL(m); }
    CALL(D, QueryInterface, &IID_ID3D11Device1, (void **)&d1);
    if (d1) { ID3D11DeviceContext1 *c1 = NULL; ID3D11Texture2D *t = NULL; CALL(d1, GetImmediateContext1, &c1); P_NUM("context1 same object", (void *)c1 == (void *)C); REL(c1); P_HR("OpenSharedResource1 bad handle", CALL(d1, OpenSharedResource1, (HANDLE)(ULONG_PTR)0x7770, &IID_ID3D11Texture2D, (void **)&t)); REL(t); REL(d1); }
}
PROBE_MAIN({ "create", create }, { "levels", levels }, { "params", params }, { "features", features }, { "interfaces", interfaces }, { "counting", counting }, { "private", priv }, { "dxgidevice", dxgidev }, { "annotation", annotation })
