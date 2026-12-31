// Đối tượng trạng thái và ngữ cảnh: chuẩn hóa mô tả, gộp trùng, lỗi, Set rồi Get, ClearState, tự gỡ khi xung đột.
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

#define SR D3D11_BIND_SHADER_RESOURCE
#define RT D3D11_BIND_RENDER_TARGET
#define DEF D3D11_USAGE_DEFAULT

static D3D11_BLEND_DESC bdef(void) { D3D11_BLEND_DESC d; int i; memset(&d, 0, sizeof d); for (i = 0; i < 8; i++) { d.RenderTarget[i].SrcBlend = d.RenderTarget[i].SrcBlendAlpha = D3D11_BLEND_ONE; d.RenderTarget[i].DestBlend = d.RenderTarget[i].DestBlendAlpha = D3D11_BLEND_ZERO; d.RenderTarget[i].BlendOp = d.RenderTarget[i].BlendOpAlpha = D3D11_BLEND_OP_ADD; d.RenderTarget[i].RenderTargetWriteMask = 15; } return d; }
static void blend(void) {
    D3D11_BLEND_DESC d = bdef(), g; ID3D11BlendState *a = NULL, *b = NULL; ID3D11Device1 *d1 = NULL;
    if (!dev()) return;
    P_HR("default", DV(CreateBlendState, &d, &a)); P_HR("again", DV(CreateBlendState, &d, &b)); P_NUM("same object", a == b); P_NUM("refs of shared", refs(a)); REL(b);
    d.RenderTarget[3].SrcBlend = D3D11_BLEND_SRC_ALPHA; DV(CreateBlendState, &d, &b); P_NUM("ignored slot difference same", a == b); REL(b); d = bdef(); d.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA; DV(CreateBlendState, &d, &b); P_NUM("disabled factor difference same", a == b); if (b) { CALL(b, GetDesc, &g); P_NUM("disabled factor reads", g.RenderTarget[0].SrcBlend); } REL(b);
    d = bdef(); d.RenderTarget[0].BlendEnable = TRUE; d.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA; DV(CreateBlendState, &d, &b); if (b) { CALL(b, GetDesc, &g); P_NUM("slot 5 replicated enable", g.RenderTarget[5].BlendEnable); P_NUM("slot 5 replicated dest", g.RenderTarget[5].DestBlend); P_NUM("independent reads", g.IndependentBlendEnable); } REL(b);
#define BE(n, change) d = bdef(); d.RenderTarget[0].BlendEnable = TRUE; change; b = NULL; P_HR(n, DV(CreateBlendState, &d, &b)); REL(b)
    BE("enable 5", d.RenderTarget[0].BlendEnable = 5); BE("src 0", d.RenderTarget[0].SrcBlend = (D3D11_BLEND)0); BE("src 12", d.RenderTarget[0].SrcBlend = (D3D11_BLEND)12); BE("src 20", d.RenderTarget[0].SrcBlend = (D3D11_BLEND)20); BE("alpha uses color", d.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_SRC_COLOR); BE("alpha src alpha sat", d.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_SRC_ALPHA_SAT); BE("dest src alpha sat", d.RenderTarget[0].DestBlend = D3D11_BLEND_SRC_ALPHA_SAT); BE("op 6", d.RenderTarget[0].BlendOp = (D3D11_BLEND_OP)6); BE("dual source", d.RenderTarget[0].DestBlend = D3D11_BLEND_SRC1_COLOR); BE("mask 0x1F", d.RenderTarget[0].RenderTargetWriteMask = 0x1F); BE("disabled with bad factor", (d.RenderTarget[0].BlendEnable = FALSE, d.RenderTarget[0].SrcBlend = (D3D11_BLEND)77)); BE("independent bad slot 7", (d.IndependentBlendEnable = TRUE, d.RenderTarget[7].BlendEnable = TRUE, d.RenderTarget[7].BlendOp = (D3D11_BLEND_OP)0));
    P_HR("null desc", DV(CreateBlendState, NULL, &b)); d = bdef(); P_HR("null out", DV(CreateBlendState, &d, NULL)); CALL(D, QueryInterface, &IID_ID3D11Device1, (void **)&d1);
    if (d1) { ID3D11BlendState1 *s = NULL; D3D11_BLEND_DESC1 e; int i; memset(&e, 0, sizeof e); for (i = 0; i < 8; i++) { e.RenderTarget[i].SrcBlend = e.RenderTarget[i].SrcBlendAlpha = D3D11_BLEND_ONE; e.RenderTarget[i].DestBlend = e.RenderTarget[i].DestBlendAlpha = D3D11_BLEND_ZERO; e.RenderTarget[i].BlendOp = e.RenderTarget[i].BlendOpAlpha = D3D11_BLEND_OP_ADD; e.RenderTarget[i].LogicOp = D3D11_LOGIC_OP_NOOP; e.RenderTarget[i].RenderTargetWriteMask = 15; } P_HR("blend1", CALL(d1, CreateBlendState1, &e, &s)); P_NUM("blend1 same as blend", (void *)s == (void *)a); REL(s); e.RenderTarget[0].BlendEnable = e.RenderTarget[0].LogicOpEnable = TRUE; P_HR("blend and logic", CALL(d1, CreateBlendState1, &e, &s)); REL(s); REL(d1); }
    REL(a);
}
static void raster(void) {
    D3D11_RASTERIZER_DESC d, g; ID3D11RasterizerState *a = NULL, *b = NULL;
    if (!dev()) return;
    memset(&d, 0, sizeof d); d.FillMode = D3D11_FILL_SOLID; d.CullMode = D3D11_CULL_BACK; d.DepthClipEnable = 7; P_HR("default", DV(CreateRasterizerState, &d, &a)); REQ(a); CALL(a, GetDesc, &g); P_NUM("bool normalized", g.DepthClipEnable); d.DepthClipEnable = TRUE; DV(CreateRasterizerState, &d, &b); P_NUM("same object", a == b); REL(b); REL(a);
#define RE(n, change) memset(&d, 0, sizeof d); d.FillMode = D3D11_FILL_SOLID; d.CullMode = D3D11_CULL_BACK; change; P_HR(n, DV(CreateRasterizerState, &d, &b)); REL(b)
    RE("fill 0", d.FillMode = (D3D11_FILL_MODE)0); RE("fill 1", d.FillMode = (D3D11_FILL_MODE)1); RE("cull 0", d.CullMode = (D3D11_CULL_MODE)0); RE("cull 4", d.CullMode = (D3D11_CULL_MODE)4); RE("wireframe", d.FillMode = D3D11_FILL_WIREFRAME); RE("bias nan", d.SlopeScaledDepthBias = (float)sqrt(-1.0)); RE("bias large", (d.DepthBias = -100000, d.DepthBiasClamp = 1, d.SlopeScaledDepthBias = -5)); P_HR("null desc", DV(CreateRasterizerState, NULL, &b));
}
static void depth(void) {
    D3D11_DEPTH_STENCIL_DESC d, g; ID3D11DepthStencilState *a = NULL, *b = NULL; D3D11_DEPTH_STENCILOP_DESC k = { D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_KEEP, D3D11_COMPARISON_ALWAYS };
    if (!dev()) return;
#define DE(n, change) memset(&d, 0, sizeof d); d.DepthEnable = TRUE; d.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL; d.DepthFunc = D3D11_COMPARISON_LESS; d.StencilReadMask = d.StencilWriteMask = 255; d.FrontFace = d.BackFace = k; change; b = NULL; P_HR(n, DV(CreateDepthStencilState, &d, &b)); REL(b)
    DE("default", (void)0); DE("func 0", d.DepthFunc = (D3D11_COMPARISON_FUNC)0); DE("func 9", d.DepthFunc = (D3D11_COMPARISON_FUNC)9); DE("write mask 2", d.DepthWriteMask = (D3D11_DEPTH_WRITE_MASK)2); DE("depth off func 0", (d.DepthEnable = FALSE, d.DepthFunc = (D3D11_COMPARISON_FUNC)0)); DE("stencil off op 0", d.FrontFace.StencilFailOp = (D3D11_STENCIL_OP)0); DE("stencil on op 0", (d.StencilEnable = TRUE, d.FrontFace.StencilFailOp = (D3D11_STENCIL_OP)0)); DE("stencil on back func 9", (d.StencilEnable = TRUE, d.BackFace.StencilFunc = (D3D11_COMPARISON_FUNC)9)); DE("stencil decr", (d.StencilEnable = TRUE, d.BackFace.StencilPassOp = D3D11_STENCIL_OP_DECR)); DE("all zero", memset(&d, 0, sizeof d));
    memset(&d, 0, sizeof d); d.DepthFunc = D3D11_COMPARISON_LESS; d.FrontFace = d.BackFace = k; d.StencilReadMask = 0x12; DV(CreateDepthStencilState, &d, &a); REQ(a); CALL(a, GetDesc, &g); P_NUM("disabled read mask reads", g.StencilReadMask); P_NUM("disabled depth func reads", g.DepthFunc); d.DepthFunc = D3D11_COMPARISON_GREATER; DV(CreateDepthStencilState, &d, &b); P_NUM("disabled difference same", a == b); REL(a); REL(b);
}
static void sampler(void) {
    D3D11_SAMPLER_DESC d, g; ID3D11SamplerState *a = NULL, *b = NULL;
    if (!dev()) return;
#define SE(n, change) memset(&d, 0, sizeof d); d.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR; d.AddressU = d.AddressV = d.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP; d.ComparisonFunc = D3D11_COMPARISON_NEVER; d.MaxLOD = D3D11_FLOAT32_MAX; d.MaxAnisotropy = 1; change; b = NULL; P_HR(n, DV(CreateSamplerState, &d, &b)); REL(b)
    SE("linear", (void)0); SE("filter 2", d.Filter = (D3D11_FILTER)2); SE("filter 0x40", d.Filter = (D3D11_FILTER)0x40); SE("aniso 16", (d.Filter = D3D11_FILTER_ANISOTROPIC, d.MaxAnisotropy = 16)); SE("aniso 17", (d.Filter = D3D11_FILTER_ANISOTROPIC, d.MaxAnisotropy = 17)); SE("aniso 0", (d.Filter = D3D11_FILTER_ANISOTROPIC, d.MaxAnisotropy = 0)); SE("linear with aniso 99", d.MaxAnisotropy = 99); SE("address 0", d.AddressW = (D3D11_TEXTURE_ADDRESS_MODE)0); SE("address 6", d.AddressU = (D3D11_TEXTURE_ADDRESS_MODE)6); SE("mirror once", d.AddressU = D3D11_TEXTURE_ADDRESS_MIRROR_ONCE); SE("compare func 0", (d.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_MIP_LINEAR, d.ComparisonFunc = (D3D11_COMPARISON_FUNC)0)); SE("plain func 0", d.ComparisonFunc = (D3D11_COMPARISON_FUNC)0); SE("lod inverted", (d.MinLOD = 5, d.MaxLOD = 1)); SE("bias 20", d.MipLODBias = 20); SE("border 2", (d.AddressU = D3D11_TEXTURE_ADDRESS_BORDER, d.BorderColor[0] = 2));
    memset(&d, 0, sizeof d); d.AddressU = d.AddressV = d.AddressW = D3D11_TEXTURE_ADDRESS_WRAP; d.ComparisonFunc = D3D11_COMPARISON_LESS; d.MaxAnisotropy = 7; d.BorderColor[1] = 0.5f; DV(CreateSamplerState, &d, &a); REQ(a); CALL(a, GetDesc, &g); P_NUM("unused aniso reads", g.MaxAnisotropy); P_NUM("unused func reads", g.ComparisonFunc); P_NUM("unused border reads", g.BorderColor[1] == 0.5f); DV(CreateSamplerState, &d, &b); P_NUM("same object", a == b); REL(b); d.BorderColor[1] = 0; DV(CreateSamplerState, &d, &b); P_NUM("unused border difference same", a == b); REL(a); REL(b);
}
static void defaults(void) { // sau ClearState
    ID3D11BlendState *b = (ID3D11BlendState *)1; ID3D11DepthStencilState *d = (ID3D11DepthStencilState *)1; ID3D11RasterizerState *r = (ID3D11RasterizerState *)1; float f[4] = { 9, 9, 9, 9 }; UINT m = 9, s = 9, n; D3D11_PRIMITIVE_TOPOLOGY t = (D3D11_PRIMITIVE_TOPOLOGY)9; D3D11_VIEWPORT v[16]; D3D11_RECT q[16]; ID3D11Buffer *i = (ID3D11Buffer *)1; DXGI_FORMAT x = (DXGI_FORMAT)9; UINT o; ID3D11Predicate *p = (ID3D11Predicate *)1; BOOL pv = 9; ID3D11ClassInstance *ci[4]; UINT cn = 4; ID3D11PixelShader *ps = (ID3D11PixelShader *)1;
    if (!dev()) return;
    CX(OMGetBlendState, &b, f, &m); P_NUM("blend null", b == NULL); P_NUM("blend factor one", f[0] == 1 && f[3] == 1); P_NUM("sample mask", m); CX(OMGetDepthStencilState, &d, &s); P_NUM("depth null", d == NULL); P_NUM("stencil ref", s); CX(RSGetState, &r); P_NUM("raster null", r == NULL); CX(IAGetPrimitiveTopology, &t); P_NUM("topology", t); n = 16; CX(RSGetViewports, &n, v); P_NUM("viewports", n); n = 16; CX(RSGetScissorRects, &n, q); P_NUM("scissors", n); CX(IAGetIndexBuffer, &i, &x, &o); P_NUM("index null", i == NULL); P_NUM("index format", x); CX(GetPredication, &p, &pv); P_NUM("predicate null", p == NULL); P_NUM("predicate value", pv); CX(PSGetShader, &ps, ci, &cn); P_NUM("shader null", ps == NULL); P_NUM("class count", cn);
}
static void setget(void) {
    D3D11_VIEWPORT v[3], g[16]; D3D11_RECT q[2] = { { 1, 2, 3, 4 }, { 5, 6, 7, 8 } }, r[16]; UINT n, o = 8, st = 12, x = 0, y = 0; ID3D11Buffer *b, *c, *h[3]; DXGI_FORMAT f = (DXGI_FORMAT)9; ID3D11BlendState *bs = NULL, *bg = NULL; D3D11_BLEND_DESC bd = bdef(); float bf[4] = { 0.1f, 0.2f, 0.3f, 0.4f }, bo[4]; ID3D11SamplerState *none[2] = { (ID3D11SamplerState *)1, (ID3D11SamplerState *)1 }; ID3D11DeviceContext1 *c1 = NULL;
    if (!dev()) return;
    memset(v, 0, sizeof v); v[0].Width = 10; v[0].Height = 20; v[0].MaxDepth = 1; v[1].TopLeftX = 5; v[1].Width = 7.5f; v[1].Height = 1; v[1].MinDepth = 0.5f; v[1].MaxDepth = 0.75f; v[2] = v[0]; CX(RSSetViewports, 2, v); n = 0; CX(RSGetViewports, &n, NULL); P_NUM("viewport count", n); n = 2; CX(RSGetViewports, &n, g); P_NUM("viewport 1 width x10", (int)(g[1].Width * 10)); P_NUM("viewport 1 min x100", (int)(g[1].MinDepth * 100)); n = 1; CX(RSGetViewports, &n, g); P_NUM("viewport partial count", n); memset(g, 0xEE, sizeof g); n = 4; CX(RSGetViewports, &n, g); P_NUM("viewport over count", n); P_NUM("viewport past end zero", g[3].Width == 0);
    v[0].Width = -1; CX(RSSetViewports, 1, v); n = 1; CX(RSGetViewports, &n, g); P_NUM("negative width kept", g[0].Width < 0); v[0].Width = 4; v[0].MaxDepth = 2; CX(RSSetViewports, 1, v); n = 1; CX(RSGetViewports, &n, g); P_NUM("max depth 2 kept", g[0].MaxDepth == 2);
    CX(RSSetScissorRects, 2, q); n = 16; CX(RSGetScissorRects, &n, r); P_NUM("scissor count", n); n = 2; CX(RSGetScissorRects, &n, r); P_NUM("scissor 1 bottom", r[1].bottom);
    b = mkbuf(256, D3D11_BIND_VERTEX_BUFFER | D3D11_BIND_INDEX_BUFFER, DEF, 0, 0, 0, NULL); c = mkbuf(256, D3D11_BIND_CONSTANT_BUFFER, DEF, 0, 0, 0, NULL); REQ(b); REQ(c); CX(IASetVertexBuffers, 5, 1, &b, &st, &o); CX(IAGetVertexBuffers, 5, 1, h, &x, &y); P_NUM("vertex buffer", h[0] == b); P_NUM("stride", x); P_NUM("offset", y); REL(h[0]); CX(IASetIndexBuffer, b, DXGI_FORMAT_R16_UINT, 6); CX(IAGetIndexBuffer, h, &f, &x); P_NUM("index format", f); P_NUM("index offset", x); REL(h[0]);
    CX(IASetIndexBuffer, b, DXGI_FORMAT_R8_UINT, 0); CX(IAGetIndexBuffer, h, &f, &x); P_NUM("index r8 format reads", f); REL(h[0]);
    CX(PSSetConstantBuffers, 13, 1, &c); CX(PSGetConstantBuffers, 12, 2, h); P_NUM("constant 12", h[0] == NULL); P_NUM("constant 13", h[1] == c); REL(h[1]); CX(PSSetConstantBuffers, 0, 1, &b); CX(PSGetConstantBuffers, 0, 1, h); P_NUM("wrong bind constant reads", h[0] == b); REL(h[0]);
    DV(CreateBlendState, &bd, &bs); CX(OMSetBlendState, bs, bf, 0xF0F0); CX(OMGetBlendState, &bg, bo, &x); P_NUM("blend same", bg == bs); P_NUM("factor same", !memcmp(bf, bo, 16)); P_NUM("mask", x); REL(bg); CX(OMSetBlendState, NULL, NULL, 1); CX(OMGetBlendState, &bg, bo, &x); P_NUM("null factor becomes one", bo[0] == 1 && bo[3] == 1); REL(bg); REL(bs); CX(PSGetSamplers, 14, 2, none); P_NUM("samplers null", none[0] == NULL && none[1] == NULL); CX(IASetPrimitiveTopology, D3D11_PRIMITIVE_TOPOLOGY_7_CONTROL_POINT_PATCHLIST); { D3D11_PRIMITIVE_TOPOLOGY t = (D3D11_PRIMITIVE_TOPOLOGY)9; CX(IAGetPrimitiveTopology, &t); P_NUM("patch topology", t); }
    CALL(C, QueryInterface, &IID_ID3D11DeviceContext1, (void **)&c1); if (c1) { UINT first = 0, num = 16, ff = 9, nn = 9; CALL(c1, VSSetConstantBuffers1, 1, 1, &c, &first, &num); CALL(c1, VSGetConstantBuffers1, 1, 1, h, &ff, &nn); P_NUM("cb1 first", ff); P_NUM("cb1 count", nn); REL(h[0]); first = 5; CALL(c1, VSSetConstantBuffers1, 1, 1, &c, &first, &num); CALL(c1, VSGetConstantBuffers1, 1, 1, h, &ff, &nn); P_NUM("cb1 unaligned first", ff); REL(h[0]); CX(VSSetConstantBuffers, 1, 1, &c); CALL(c1, VSGetConstantBuffers1, 1, 1, h, &ff, &nn); P_NUM("cb plain count", nn); REL(h[0]); REL(c1); }
    CALL0(C, ClearState); REL(b); REL(c);
}
static void hazards(void) { // gắn làm đích thì Windows tự gỡ khỏi đầu vào và ngược lại
    ID3D11Texture2D *t, *m, *z; ID3D11ShaderResourceView *v = NULL, *g = NULL, *none = NULL, *mv = NULL, *zs = NULL; ID3D11RenderTargetView *r = NULL, *k = NULL, *m1 = NULL, *two[2], *back[2]; ID3D11UnorderedAccessView *u = NULL, *ug = NULL; ID3D11DepthStencilView *q = NULL, *qo = NULL, *qg = NULL; D3D11_SHADER_RESOURCE_VIEW_DESC sd; D3D11_RENDER_TARGET_VIEW_DESC rd; D3D11_DEPTH_STENCIL_VIEW_DESC dd; UINT x = (UINT)-1;
    if (!dev()) return;
    t = mktex(8, 8, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, SR | RT | D3D11_BIND_UNORDERED_ACCESS, 0, 1); m = mktex(8, 8, 2, 1, DXGI_FORMAT_R8G8B8A8_UNORM, SR | RT, 0, 1); z = mktex(8, 8, 1, 1, DXGI_FORMAT_R32_TYPELESS, SR | D3D11_BIND_DEPTH_STENCIL, 0, 1); REQ(t); REQ(m); REQ(z);
    DV(CreateShaderResourceView, RES(t), NULL, &v); DV(CreateRenderTargetView, RES(t), NULL, &r); DV(CreateUnorderedAccessView, RES(t), NULL, &u); REQ(v); REQ(r); REQ(u);
    memset(&sd, 0, sizeof sd); sd.Format = DXGI_FORMAT_R8G8B8A8_UNORM; sd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D; sd.Texture2D.MipLevels = 1; DV(CreateShaderResourceView, RES(m), &sd, &mv); memset(&rd, 0, sizeof rd); rd.Format = sd.Format; rd.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D; rd.Texture2D.MipSlice = 1; DV(CreateRenderTargetView, RES(m), &rd, &m1); REQ(mv); REQ(m1);
    sd.Format = DXGI_FORMAT_R32_FLOAT; DV(CreateShaderResourceView, RES(z), &sd, &zs); memset(&dd, 0, sizeof dd); dd.Format = DXGI_FORMAT_D32_FLOAT; dd.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D; DV(CreateDepthStencilView, RES(z), &dd, &q); dd.Flags = D3D11_DSV_READ_ONLY_DEPTH; DV(CreateDepthStencilView, RES(z), &dd, &qo); REQ(zs); REQ(q); REQ(qo);
#define PSG(n, want) CX(PSGetShaderResources, 0, 1, &g); P_NUM(n, g == (want)); REL(g)
#define RTG(n, want) CX(OMGetRenderTargets, 1, &k, NULL); P_NUM(n, k == (want)); REL(k)
    CX(PSSetShaderResources, 0, 1, &v); PSG("srv bound", v); CX(OMSetRenderTargets, 1, &r, NULL); PSG("srv removed by target", NULL); RTG("target bound", r); CX(PSSetShaderResources, 0, 1, &v); PSG("srv refused while target", NULL); RTG("target stays", r);
    CX(CSSetUnorderedAccessViews, 0, 1, &u, &x); RTG("target removed by cs uav", NULL); CX(CSGetUnorderedAccessViews, 0, 1, &ug); P_NUM("cs uav bound", ug == u); REL(ug); CX(VSSetShaderResources, 0, 1, &v); CX(VSGetShaderResources, 0, 1, &g); P_NUM("srv refused while uav", g == NULL); REL(g); CX(OMSetRenderTargets, 1, &r, NULL); CX(CSGetUnorderedAccessViews, 0, 1, &ug); P_NUM("cs uav removed by target", ug == NULL); REL(ug);
    CALL0(C, ClearState); CX(OMSetRenderTargets, 1, &m1, NULL); CX(PSSetShaderResources, 0, 1, &mv); PSG("other mip allowed", mv); RTG("other mip target", m1);
    CALL0(C, ClearState); CX(PSSetShaderResources, 0, 1, &zs); CX(OMSetRenderTargets, 0, NULL, q); PSG("depth write removes srv", NULL); CALL0(C, ClearState); CX(PSSetShaderResources, 0, 1, &zs); CX(OMSetRenderTargets, 0, NULL, qo); PSG("read only depth keeps srv", zs); CX(OMGetRenderTargets, 0, NULL, &qg); P_NUM("read only depth bound", qg == qo); REL(qg);
    CALL0(C, ClearState); two[0] = two[1] = r; CX(OMSetRenderTargets, 2, two, NULL); CX(OMGetRenderTargets, 2, back, NULL); P_NUM("same target twice 0", back[0] == r); P_NUM("same target twice 1", back[1] == r); REL(back[0]); REL(back[1]);
    CALL0(C, ClearState); { ID3D11Texture2D *big = mktex(16, 16, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, RT, 0, 1); ID3D11RenderTargetView *bv = NULL; REQ(big); DV(CreateRenderTargetView, RES(big), NULL, &bv); two[0] = r; two[1] = bv; CX(OMSetRenderTargets, 2, two, NULL); CX(OMGetRenderTargets, 2, back, NULL); P_NUM("mixed sizes 0", back[0] == r); P_NUM("mixed sizes 1", back[1] == bv); REL(back[0]); REL(back[1]); CALL0(C, ClearState); REL(bv); REL(big); }
    CX(OMSetRenderTargetsAndUnorderedAccessViews, 0, NULL, NULL, 1, 1, &u, &x); CX(OMGetRenderTargetsAndUnorderedAccessViews, 0, NULL, NULL, 1, 1, &ug); P_NUM("om uav bound", ug == u); REL(ug); CX(OMSetRenderTargets, 0, NULL, NULL); CX(OMGetRenderTargetsAndUnorderedAccessViews, 0, NULL, NULL, 1, 1, &ug); P_NUM("om uav removed by OMSetRenderTargets", ug == NULL); REL(ug); (void)none;
    CALL0(C, ClearState); REL(v); REL(r); REL(u); REL(mv); REL(m1); REL(zs); REL(q); REL(qo); REL(t); REL(m); REL(z);
}
PROBE_MAIN({ "blend", blend }, { "raster", raster }, { "depth", depth }, { "sampler", sampler }, { "defaults", defaults }, { "setget", setget }, { "hazards", hazards })
