// View: chuẩn hóa mô tả, luật tạo, xóa qua view, đọc typeless.
#define COBJMACROS
#define INITGUID
#include "../probe.h"
#include <d3d11_1.h>
#include <d3dcompiler.h>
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

#define R8 DXGI_FORMAT_R8G8B8A8_UNORM
#define SR D3D11_BIND_SHADER_RESOURCE
#define RT D3D11_BIND_RENDER_TARGET
#define UA D3D11_BIND_UNORDERED_ACCESS
#define DS_ D3D11_BIND_DEPTH_STENCIL
#define DEF D3D11_USAGE_DEFAULT
#define ST D3D11_RESOURCE_MISC_BUFFER_STRUCTURED
#define RAW D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS

static void srvd(const char *n, ID3D11Resource *r, const D3D11_SHADER_RESOURCE_VIEW_DESC *in) { // in cả mô tả đã chuẩn hóa: 4 số trong union
    ID3D11ShaderResourceView *v = NULL; D3D11_SHADER_RESOURCE_VIEW_DESC d; HRESULT h; const UINT *u;
    if (!r) { P_SKIP(n); return; }
    memset(&d, 0, sizeof d); h = DV(CreateShaderResourceView, r, in, &v); if (v) CALL(v, GetDesc, &d); u = (const UINT *)&d.Texture2DArray;
    switch (v ? d.ViewDimension : D3D11_SRV_DIMENSION_UNKNOWN) {
    case D3D11_SRV_DIMENSION_UNKNOWN: printf("%s = 0x%08lx\n", n, (unsigned long)h); break;
    case D3D11_SRV_DIMENSION_TEXTURE2DMS: printf("%s = 0x%08lx fmt %d dim %d\n", n, (unsigned long)h, d.Format, d.ViewDimension); break;
    case D3D11_SRV_DIMENSION_TEXTURE2DARRAY: case D3D11_SRV_DIMENSION_TEXTURE1DARRAY: case D3D11_SRV_DIMENSION_TEXTURECUBEARRAY: printf("%s = 0x%08lx fmt %d dim %d : %d %d %d %d\n", n, (unsigned long)h, d.Format, d.ViewDimension, (int)u[0], (int)u[1], (int)u[2], (int)u[3]); break;
    case D3D11_SRV_DIMENSION_BUFFEREX: printf("%s = 0x%08lx fmt %d dim %d : %d %d %d\n", n, (unsigned long)h, d.Format, d.ViewDimension, (int)u[0], (int)u[1], (int)u[2]); break;
    default: printf("%s = 0x%08lx fmt %d dim %d : %d %d\n", n, (unsigned long)h, d.Format, d.ViewDimension, (int)u[0], (int)u[1]); break;
    }
    REL(v);
}
static D3D11_SHADER_RESOURCE_VIEW_DESC sd(DXGI_FORMAT f, D3D11_SRV_DIMENSION m, UINT a, UINT b, UINT c, UINT d) {
    D3D11_SHADER_RESOURCE_VIEW_DESC o; memset(&o, 0, sizeof o); o.Format = f; o.ViewDimension = m; o.Texture2DArray.MostDetailedMip = a; o.Texture2DArray.MipLevels = b; o.Texture2DArray.FirstArraySlice = c; o.Texture2DArray.ArraySize = d; return o;
}
#define SV(n, r, f, m, a, b, c, d) do { D3D11_SHADER_RESOURCE_VIEW_DESC q_ = sd(f, D3D11_SRV_DIMENSION_##m, a, b, c, d); srvd(n, RES(r), &q_); } while (0)
static void srv(void) {
    ID3D11Texture2D *t, *a, *q, *ms, *z, *y, *n; ID3D11Buffer *b, *s, *w; D3D11_TEXTURE3D_DESC d3; ID3D11Texture3D *v = NULL; D3D11_TEXTURE1D_DESC d1; ID3D11Texture1D *one = NULL;
    if (!dev()) return;
    t = mktex(8, 8, 0, 1, R8, SR, 0, 1); a = mktex(8, 8, 2, 3, R8, SR, 0, 1); q = mktex(8, 8, 1, 12, R8, SR, D3D11_RESOURCE_MISC_TEXTURECUBE, 1); ms = mktex(8, 8, 1, 1, R8, SR | RT, 0, 4); z = mktex(8, 8, 1, 1, DXGI_FORMAT_R24G8_TYPELESS, SR | DS_, 0, 1); y = mktex(8, 8, 1, 1, DXGI_FORMAT_R8G8B8A8_TYPELESS, SR | RT, 0, 1); n = mktex(8, 8, 1, 1, R8, RT, 0, 1);
    b = mkbuf(64, SR, DEF, 0, 0, 0, NULL); s = mkbuf(64, SR | UA, DEF, 0, ST, 16, NULL); w = mkbuf(64, SR | UA, DEF, 0, RAW, 0, NULL);
    memset(&d3, 0, sizeof d3); d3.Width = d3.Height = d3.Depth = 8; d3.Format = R8; d3.BindFlags = SR | RT; DV(CreateTexture3D, &d3, NULL, &v); memset(&d1, 0, sizeof d1); d1.Width = 8; d1.ArraySize = 2; d1.Format = R8; d1.BindFlags = SR; DV(CreateTexture1D, &d1, NULL, &one);
    srvd("2d null desc", RES(t), NULL); srvd("array null desc", RES(a), NULL); srvd("cube 12 null desc", RES(q), NULL); srvd("ms null desc", RES(ms), NULL); srvd("3d null desc", RES(v), NULL); srvd("1d array null desc", RES(one), NULL); srvd("typeless null desc", RES(y), NULL); srvd("no bind null desc", RES(n), NULL); srvd("plain buffer null desc", RES(b), NULL); srvd("structured null desc", RES(s), NULL); srvd("raw null desc", RES(w), NULL);
    SV("2d all mips", t, R8, TEXTURE2D, 1, (UINT)-1, 0, 0); SV("2d mip range", t, R8, TEXTURE2D, 1, 2, 0, 0); SV("2d mips too many", t, R8, TEXTURE2D, 1, 4, 0, 0); SV("2d mip past end", t, R8, TEXTURE2D, 4, 1, 0, 0); SV("2d zero mips", t, R8, TEXTURE2D, 0, 0, 0, 0); SV("2d format unknown", t, DXGI_FORMAT_UNKNOWN, TEXTURE2D, 0, 1, 0, 0); SV("2d dimension unknown", t, R8, UNKNOWN, 0, 1, 0, 0);
    SV("2d as srgb", t, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, TEXTURE2D, 0, 1, 0, 0); SV("2d as uint", t, DXGI_FORMAT_R8G8B8A8_UINT, TEXTURE2D, 0, 1, 0, 0); SV("2d as r32", t, DXGI_FORMAT_R32_FLOAT, TEXTURE2D, 0, 1, 0, 0); SV("2d as array", t, R8, TEXTURE2DARRAY, 0, 1, 0, 1); SV("2d as cube", t, R8, TEXTURECUBE, 0, 1, 0, 0); SV("2d as 3d", t, R8, TEXTURE3D, 0, 1, 0, 0); SV("2d as ms", t, R8, TEXTURE2DMS, 0, 0, 0, 0); SV("2d as buffer", t, R8, BUFFER, 0, 1, 0, 0);
    SV("array part", a, R8, TEXTURE2DARRAY, 0, 1, 1, 2); SV("array rest", a, R8, TEXTURE2DARRAY, 0, (UINT)-1, 1, (UINT)-1); SV("array too many", a, R8, TEXTURE2DARRAY, 0, 1, 2, 2); SV("array past end", a, R8, TEXTURE2DARRAY, 0, 1, 3, 1); SV("array as 2d", a, R8, TEXTURE2D, 0, 1, 0, 0);
    SV("cube", q, R8, TEXTURECUBE, 0, 1, 0, 0); SV("cube array", q, R8, TEXTURECUBEARRAY, 0, 1, 0, 2); SV("cube array rest", q, R8, TEXTURECUBEARRAY, 0, 1, 6, (UINT)-1); SV("cube array offset 3", q, R8, TEXTURECUBEARRAY, 0, 1, 3, 1); SV("cube as 2d array", q, R8, TEXTURE2DARRAY, 0, 1, 0, 12); SV("ms", ms, R8, TEXTURE2DMS, 0, 0, 0, 0); SV("ms as 2d", ms, R8, TEXTURE2D, 0, 1, 0, 0);
    SV("depth as r24", z, DXGI_FORMAT_R24_UNORM_X8_TYPELESS, TEXTURE2D, 0, 1, 0, 0); SV("depth as stencil", z, DXGI_FORMAT_X24_TYPELESS_G8_UINT, TEXTURE2D, 0, 1, 0, 0); SV("depth as d24", z, DXGI_FORMAT_D24_UNORM_S8_UINT, TEXTURE2D, 0, 1, 0, 0); SV("depth as typeless", z, DXGI_FORMAT_R24G8_TYPELESS, TEXTURE2D, 0, 1, 0, 0); SV("typeless as srgb", y, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, TEXTURE2D, 0, 1, 0, 0); SV("typeless as sint", y, DXGI_FORMAT_R8G8B8A8_SINT, TEXTURE2D, 0, 1, 0, 0); SV("typeless as bgra", y, DXGI_FORMAT_B8G8R8A8_UNORM, TEXTURE2D, 0, 1, 0, 0);
    SV("buffer float4", b, DXGI_FORMAT_R32G32B32A32_FLOAT, BUFFER, 1, 3, 0, 0); SV("buffer too long", b, DXGI_FORMAT_R32G32B32A32_FLOAT, BUFFER, 1, 4, 0, 0); SV("buffer zero", b, DXGI_FORMAT_R32G32B32A32_FLOAT, BUFFER, 0, 0, 0, 0); SV("buffer float3", b, DXGI_FORMAT_R32G32B32_FLOAT, BUFFER, 0, 5, 0, 0); SV("buffer bc1", b, DXGI_FORMAT_BC1_UNORM, BUFFER, 0, 1, 0, 0); SV("buffer unknown format", b, DXGI_FORMAT_UNKNOWN, BUFFER, 0, 1, 0, 0);
    SV("structured", s, DXGI_FORMAT_UNKNOWN, BUFFER, 1, 3, 0, 0); SV("structured ex", s, DXGI_FORMAT_UNKNOWN, BUFFEREX, 0, 4, 0, 0); SV("structured with format", s, DXGI_FORMAT_R32_FLOAT, BUFFER, 0, 4, 0, 0); SV("raw", w, DXGI_FORMAT_R32_TYPELESS, BUFFEREX, 4, 12, 1, 0); SV("raw wrong format", w, DXGI_FORMAT_R32_UINT, BUFFEREX, 0, 4, 1, 0); SV("raw on plain", b, DXGI_FORMAT_R32_TYPELESS, BUFFEREX, 0, 4, 1, 0); SV("raw offset 1", w, DXGI_FORMAT_R32_TYPELESS, BUFFEREX, 1, 4, 1, 0);
    { ID3D11ShaderResourceView *o = NULL; P_HR("null resource", DV(CreateShaderResourceView, NULL, NULL, &o)); P_HR("null out", DV(CreateShaderResourceView, RES(t), NULL, NULL)); }
    REL(t); REL(a); REL(q); REL(ms); REL(z); REL(y); REL(n); REL(b); REL(s); REL(w); REL(v); REL(one);
}
static void rtv1(const char *n, ID3D11Resource *r, DXGI_FORMAT f, D3D11_RTV_DIMENSION m, UINT a, UINT b, UINT c, int null) {
    D3D11_RENDER_TARGET_VIEW_DESC d, g; ID3D11RenderTargetView *v = NULL; HRESULT h; char s[80]; if (!r) { P_SKIP(n); return; }
    memset(&d, 0, sizeof d); memset(&g, 0, sizeof g); d.Format = f; d.ViewDimension = m; d.Texture2DArray.MipSlice = a; d.Texture2DArray.FirstArraySlice = b; d.Texture2DArray.ArraySize = c;
    h = DV(CreateRenderTargetView, r, null ? NULL : &d, &v); P_HR(n, h);
    if (v) { CALL(v, GetDesc, &g); sprintf(s, "%s desc", n); if (g.ViewDimension == D3D11_RTV_DIMENSION_TEXTURE2DARRAY || g.ViewDimension == D3D11_RTV_DIMENSION_TEXTURE3D) printf("%s : %d %d %d %d %d\n", s, g.Format, g.ViewDimension, (int)g.Texture2DArray.MipSlice, (int)g.Texture2DArray.FirstArraySlice, (int)g.Texture2DArray.ArraySize); else printf("%s : %d %d\n", s, g.Format, g.ViewDimension); }
    REL(v);
}
#define RV(n, r, f, m, a, b, c) rtv1(n, RES(r), f, D3D11_RTV_DIMENSION_##m, a, b, c, 0)
static void rtv(void) {
    ID3D11Texture2D *t, *a, *ms, *y, *z, *e; D3D11_TEXTURE3D_DESC d3; ID3D11Texture3D *v = NULL; ID3D11Buffer *b;
    if (!dev()) return;
    t = mktex(8, 8, 2, 1, R8, SR | RT, 0, 1); a = mktex(8, 8, 1, 4, R8, SR | RT, 0, 1); ms = mktex(8, 8, 1, 2, R8, SR | RT, 0, 4); y = mktex(8, 8, 1, 1, DXGI_FORMAT_R16G16B16A16_TYPELESS, SR | RT, 0, 1); z = mktex(8, 8, 1, 1, R8, SR, 0, 1); e = mktex(8, 8, 1, 6, R8, SR | RT, D3D11_RESOURCE_MISC_TEXTURECUBE, 1); b = mkbuf(64, RT, DEF, 0, 0, 0, NULL);
    memset(&d3, 0, sizeof d3); d3.Width = d3.Height = d3.Depth = 8; d3.MipLevels = 2; d3.Format = R8; d3.BindFlags = SR | RT; DV(CreateTexture3D, &d3, NULL, &v);
    rtv1("2d null", RES(t), R8, D3D11_RTV_DIMENSION_UNKNOWN, 0, 0, 0, 1); rtv1("array null", RES(a), R8, D3D11_RTV_DIMENSION_UNKNOWN, 0, 0, 0, 1); rtv1("ms array null", RES(ms), R8, D3D11_RTV_DIMENSION_UNKNOWN, 0, 0, 0, 1); rtv1("3d null", RES(v), R8, D3D11_RTV_DIMENSION_UNKNOWN, 0, 0, 0, 1); rtv1("typeless null", RES(y), R8, D3D11_RTV_DIMENSION_UNKNOWN, 0, 0, 0, 1); rtv1("cube null", RES(e), R8, D3D11_RTV_DIMENSION_UNKNOWN, 0, 0, 0, 1); rtv1("no bind", RES(z), R8, D3D11_RTV_DIMENSION_UNKNOWN, 0, 0, 0, 1);
    RV("mip 1", t, R8, TEXTURE2D, 1, 0, 0); RV("mip 2", t, R8, TEXTURE2D, 2, 0, 0); RV("unknown format", t, DXGI_FORMAT_UNKNOWN, TEXTURE2D, 0, 0, 0); RV("srgb on unorm", t, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, TEXTURE2D, 0, 0, 0); RV("slice 2 rest", a, R8, TEXTURE2DARRAY, 0, 2, (UINT)-1); RV("slice 4", a, R8, TEXTURE2DARRAY, 0, 4, 1); RV("zero slices", a, R8, TEXTURE2DARRAY, 0, 0, 0); RV("3d part", v, R8, TEXTURE3D, 0, 2, 3); RV("3d rest", v, R8, TEXTURE3D, 1, 1, (UINT)-1); RV("3d too deep", v, R8, TEXTURE3D, 1, 2, 3);
    RV("typeless float", y, DXGI_FORMAT_R16G16B16A16_FLOAT, TEXTURE2D, 0, 0, 0); RV("typeless uint", y, DXGI_FORMAT_R16G16B16A16_UINT, TEXTURE2D, 0, 0, 0); RV("typeless stays", y, DXGI_FORMAT_R16G16B16A16_TYPELESS, TEXTURE2D, 0, 0, 0); RV("ms as 2d", ms, R8, TEXTURE2D, 0, 0, 0); RV("2d as ms", t, R8, TEXTURE2DMS, 0, 0, 0); RV("dimension unknown", t, R8, UNKNOWN, 0, 0, 0); RV("buffer", b, DXGI_FORMAT_R32G32B32A32_FLOAT, BUFFER, 0, 4, 0);
    REL(t); REL(a); REL(ms); REL(y); REL(z); REL(e); REL(v); REL(b);
}
static HRESULT dsv1(ID3D11Texture2D *t, DXGI_FORMAT f, UINT flags) { D3D11_DEPTH_STENCIL_VIEW_DESC d; ID3D11DepthStencilView *v = NULL; HRESULT h; if (!t) return (HRESULT)-1; memset(&d, 0, sizeof d); d.Format = f; d.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D; d.Flags = flags; h = DV(CreateDepthStencilView, RES(t), &d, &v); REL(v); return h; }
static HRESULT uav1(ID3D11Resource *r, DXGI_FORMAT f, D3D11_UAV_DIMENSION m, UINT a, UINT b, UINT c) { D3D11_UNORDERED_ACCESS_VIEW_DESC d; ID3D11UnorderedAccessView *v = NULL; HRESULT h; if (!r) return (HRESULT)-1; memset(&d, 0, sizeof d); d.Format = f; d.ViewDimension = m; d.Texture2DArray.MipSlice = a; d.Texture2DArray.FirstArraySlice = b; d.Texture2DArray.ArraySize = c; h = DV(CreateUnorderedAccessView, r, &d, &v); REL(v); return h; }
static void dsv_uav(void) {
    ID3D11Texture2D *z, *y, *t, *p; ID3D11Buffer *b, *s, *w; ID3D11DepthStencilView *v = NULL; ID3D11UnorderedAccessView *u = NULL; D3D11_UNORDERED_ACCESS_VIEW_DESC d;
    if (!dev()) return;
    z = mktex(8, 8, 1, 1, DXGI_FORMAT_D24_UNORM_S8_UINT, DS_, 0, 1); y = mktex(8, 8, 1, 1, DXGI_FORMAT_R32_TYPELESS, DS_ | SR, 0, 1); t = mktex(8, 8, 1, 2, DXGI_FORMAT_R8G8B8A8_TYPELESS, UA | SR, 0, 1); p = mktex(8, 8, 1, 1, DXGI_FORMAT_R32_FLOAT, SR | RT, 0, 1);
    P_HR("dsv null desc", z ? DV(CreateDepthStencilView, RES(z), NULL, &v) : -1); REL(v); P_HR("dsv typeless null desc", y ? DV(CreateDepthStencilView, RES(y), NULL, &v) : -1); REL(v); P_HR("dsv typeless d32", dsv1(y, DXGI_FORMAT_D32_FLOAT, 0)); P_HR("dsv typeless r32f", dsv1(y, DXGI_FORMAT_R32_FLOAT, 0)); P_HR("dsv wrong family", dsv1(y, DXGI_FORMAT_D16_UNORM, 0)); P_HR("dsv no bind", dsv1(p, DXGI_FORMAT_D32_FLOAT, 0)); P_HR("dsv read depth", dsv1(z, DXGI_FORMAT_D24_UNORM_S8_UINT, D3D11_DSV_READ_ONLY_DEPTH)); P_HR("dsv read both", dsv1(z, DXGI_FORMAT_D24_UNORM_S8_UINT, 3)); P_HR("dsv flag 4", dsv1(z, DXGI_FORMAT_D24_UNORM_S8_UINT, 4)); P_HR("dsv read stencil without stencil", dsv1(y, DXGI_FORMAT_D32_FLOAT, D3D11_DSV_READ_ONLY_STENCIL));
    b = mkbuf(64, UA, DEF, 0, 0, 0, NULL); s = mkbuf(64, SR | UA, DEF, 0, ST, 16, NULL); w = mkbuf(64, UA, DEF, 0, RAW, 0, NULL);
#define UB D3D11_UAV_DIMENSION_BUFFER
    P_HR("uav typed buffer", uav1(RES(b), DXGI_FORMAT_R32_UINT, UB, 0, 16, 0)); P_HR("uav typed too long", uav1(RES(b), DXGI_FORMAT_R32_UINT, UB, 1, 16, 0)); P_HR("uav structured", uav1(RES(s), DXGI_FORMAT_UNKNOWN, UB, 0, 4, 0)); P_HR("uav append", uav1(RES(s), DXGI_FORMAT_UNKNOWN, UB, 0, 4, D3D11_BUFFER_UAV_FLAG_APPEND)); P_HR("uav counter", uav1(RES(s), DXGI_FORMAT_UNKNOWN, UB, 0, 4, D3D11_BUFFER_UAV_FLAG_COUNTER)); P_HR("uav append and counter", uav1(RES(s), DXGI_FORMAT_UNKNOWN, UB, 0, 4, 6)); P_HR("uav append on typed", uav1(RES(b), DXGI_FORMAT_R32_UINT, UB, 0, 16, D3D11_BUFFER_UAV_FLAG_APPEND)); P_HR("uav raw", uav1(RES(w), DXGI_FORMAT_R32_TYPELESS, UB, 0, 16, D3D11_BUFFER_UAV_FLAG_RAW)); P_HR("uav raw on plain", uav1(RES(b), DXGI_FORMAT_R32_TYPELESS, UB, 0, 16, D3D11_BUFFER_UAV_FLAG_RAW)); P_HR("uav raw offset 2", uav1(RES(w), DXGI_FORMAT_R32_TYPELESS, UB, 2, 4, D3D11_BUFFER_UAV_FLAG_RAW)); P_HR("uav srgb texture", uav1(RES(t), DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, D3D11_UAV_DIMENSION_TEXTURE2DARRAY, 0, 0, 1)); P_HR("uav unorm texture", uav1(RES(t), R8, D3D11_UAV_DIMENSION_TEXTURE2DARRAY, 0, 0, (UINT)-1)); P_HR("uav r32 on rgba8 typeless", uav1(RES(t), DXGI_FORMAT_R32_UINT, D3D11_UAV_DIMENSION_TEXTURE2DARRAY, 0, 0, 1)); P_HR("uav slice past end", uav1(RES(t), R8, D3D11_UAV_DIMENSION_TEXTURE2DARRAY, 0, 1, 2));
    if (s) { DV(CreateUnorderedAccessView, RES(s), NULL, &u); if (u) { CALL(u, GetDesc, &d); P_NUM("uav structured null format", d.Format); P_NUM("uav structured null count", d.Buffer.NumElements); P_NUM("uav structured null flags", d.Buffer.Flags); } REL(u); }
    REL(z); REL(y); REL(t); REL(p); REL(b); REL(s); REL(w);
}
static void clear(void) { // xóa từng lớp, từng mức, chỗ khác phải giữ nguyên
    static const float c1[4] = { 1, 0, 0.2f, 1 }, c2[4] = { 0, 1, 0, 0 }; static const UINT u1[4] = { 0x11, 0x122, 3, 4 }; ID3D11Texture2D *t, *z, *i; D3D11_RENDER_TARGET_VIEW_DESC d; ID3D11RenderTargetView *v = NULL, *w = NULL; ID3D11DepthStencilView *q = NULL; ID3D11UnorderedAccessView *u = NULL; ID3D11DeviceContext1 *c = NULL; UINT x; float f; ID3D11Buffer *b; UINT got[4];
    if (!dev()) return;
    t = mktex(8, 8, 2, 2, R8, RT, 0, 1); REQ(t); memset(&d, 0, sizeof d); d.Format = R8; d.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2DARRAY; d.Texture2DArray.ArraySize = 2; DV(CreateRenderTargetView, RES(t), &d, &v); d.Texture2DArray.MipSlice = 1; d.Texture2DArray.FirstArraySlice = 1; d.Texture2DArray.ArraySize = 1; DV(CreateRenderTargetView, RES(t), &d, &w); REQ(v); REQ(w);
    CX(ClearRenderTargetView, v, c1); CX(ClearRenderTargetView, w, c2); P_PX("slice 0", t, 0, 2, 2); P_PX("slice 1", t, 2, 7, 7); P_PX("slice 1 mip 1", t, 3, 3, 3);
    CALL(C, QueryInterface, &IID_ID3D11DeviceContext1, (void **)&c); if (c) { D3D11_RECT r[2] = { { 1, 1, 3, 3 }, { 5, 5, 20, 20 } }; CALL(c, ClearView, (ID3D11View *)v, c2, r, 2); P_PX("ClearView inside", t, 0, 2, 2); P_PX("ClearView outside", t, 0, 4, 4); P_PX("ClearView clipped", t, 2, 7, 7); }
    REL(v); REL(w); REL(t);
    i = mktex(4, 4, 1, 1, DXGI_FORMAT_R8G8B8A8_SINT, RT | UA, 0, 1); REQ(i); DV(CreateRenderTargetView, RES(i), NULL, &v); DV(CreateUnorderedAccessView, RES(i), NULL, &u); { static const float k[4] = { -3.7f, 5.9f, 300, -1 }; if (v) { CX(ClearRenderTargetView, v, k); P_PX("sint clear", i, 0, 1, 1); } } if (u) { CX(ClearUnorderedAccessViewUint, u, u1); P_PX("uav uint clear truncates", i, 0, 1, 1); } REL(v); REL(u); REL(i);
    i = mktex(4, 4, 1, 1, DXGI_FORMAT_R16G16_FLOAT, UA, 0, 1); REQ(i); DV(CreateUnorderedAccessView, RES(i), NULL, &u); if (u) { static const float k[4] = { 0.5f, -2, 0, 0 }; CX(ClearUnorderedAccessViewFloat, u, k); P_PX("uav float clear", i, 0, 1, 1); CX(ClearUnorderedAccessViewUint, u, u1); P_PX("uav uint on float", i, 0, 1, 1); } REL(u); REL(i);
    b = mkbuf(16, UA, DEF, 0, ST, 4, NULL); REQ(b); DV(CreateUnorderedAccessView, RES(b), NULL, &u); if (u) { CX(ClearUnorderedAccessViewUint, u, u1); rdbuf(b, got, 16); P_NUM("structured clear", got[3]); } REL(u); REL(b);
    z = mktex(4, 4, 1, 1, DXGI_FORMAT_D32_FLOAT, DS_, 0, 1); REQ(z); DV(CreateDepthStencilView, RES(z), NULL, &q); REQ(q); CX(ClearDepthStencilView, q, D3D11_CLEAR_DEPTH, 0.25f, 0); rdtex(z, 0, 1, 1, &f, 4); P_NUM("depth 0.25", f == 0.25f); CX(ClearDepthStencilView, q, D3D11_CLEAR_DEPTH, 7.0f, 0); rdtex(z, 0, 1, 1, &f, 4); P_NUM("depth clamped", f == 1.0f); CX(ClearDepthStencilView, q, D3D11_CLEAR_STENCIL, 0, 0); rdtex(z, 0, 1, 1, &f, 4); P_NUM("stencil only keeps depth", f == 1.0f); if (c) { static const float k[4] = { 0.5f, 0, 0, 0 }; D3D11_RECT r = { 0, 0, 2, 2 }; CALL(c, ClearView, (ID3D11View *)q, k, &r, 1); rdtex(z, 0, 1, 1, &f, 4); P_NUM("ClearView depth", f == 0.5f); rdtex(z, 0, 3, 3, &f, 4); P_NUM("ClearView depth outside", f == 1.0f); } REL(q); REL(z);
    z = mktex(4, 4, 1, 1, DXGI_FORMAT_D24_UNORM_S8_UINT, DS_, 0, 1); REQ(z); DV(CreateDepthStencilView, RES(z), NULL, &q); REQ(q); CX(ClearDepthStencilView, q, D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.0f, 0x5A); rdtex(z, 0, 1, 1, &x, 4); P_NUM("d24s8 bits", x); CX(ClearDepthStencilView, q, D3D11_CLEAR_STENCIL, 0, 0x33); rdtex(z, 0, 1, 1, &x, 4); P_NUM("d24s8 stencil only", x); CX(ClearDepthStencilView, q, D3D11_CLEAR_DEPTH, 0, 0); rdtex(z, 0, 1, 1, &x, 4); P_NUM("d24s8 depth only", x); REL(q); REL(z); REL(c);
}
PROBE_MAIN({ "srv", srv }, { "rtv", rtv }, { "dsv_uav", dsv_uav }, { "clear", clear })
