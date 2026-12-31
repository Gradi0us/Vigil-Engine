// Direct3D 10 và 10.1: tạo thiết bị, luật tài nguyên, vẽ và đọc lại, truy vấn, khối trạng thái, effect.
#define COBJMACROS
#define INITGUID
#include "../probe.h"
#include <d3d11_1.h>
#include <d3dcompiler.h>
#include <d3d10_1.h>
#include <math.h>
#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "d3dcompiler.lib")
#pragma comment(lib, "dxguid.lib")
#pragma comment(lib, "uuid.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "d3d10.lib")
#pragma comment(lib, "d3d10_1.lib")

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


#define G(m, ...) CALL(E, m, __VA_ARGS__)
#define RS(p) ((ID3D10Resource *)(p))
static ID3D10Device *E;
static int open_(void) { if (!E) D3D10CreateDevice(NULL, D3D10_DRIVER_TYPE_WARP, NULL, D3D10_CREATE_DEVICE_BGRA_SUPPORT, D3D10_SDK_VERSION, &E); if (!E) { P_SKIP("device"); return 0; } CALL0(E, ClearState); return 1; }
static void create(void) {
    ID3D10Device *d = NULL; ID3D10Device1 *d1 = NULL; IUnknown *u = NULL; static const D3D10_FEATURE_LEVEL1 lv[5] = { D3D10_FEATURE_LEVEL_9_1, D3D10_FEATURE_LEVEL_9_3, D3D10_FEATURE_LEVEL_10_0, D3D10_FEATURE_LEVEL_10_1, (D3D10_FEATURE_LEVEL1)0x1234 }; int i; char s[32];
    P_HR("warp", D3D10CreateDevice(NULL, D3D10_DRIVER_TYPE_WARP, NULL, 0, D3D10_SDK_VERSION, &d)); REQ(d); P_NUM("refs", refs(d)); P_NUM("flags", CALL0(d, GetCreationFlags)); P_HR("removed reason", CALL0(d, GetDeviceRemovedReason)); P_NUM("exception mode", CALL0(d, GetExceptionMode));
    P_HR("QI device1", CALL(d, QueryInterface, &IID_ID3D10Device1, (void **)&u)); REL(u); P_HR("QI d3d11", CALL(d, QueryInterface, &IID_ID3D11Device, (void **)&u)); REL(u); P_HR("QI dxgi", CALL(d, QueryInterface, &IID_IDXGIDevice, (void **)&u)); REL(u); P_HR("QI multithread", CALL(d, QueryInterface, &IID_ID3D10Multithread, (void **)&u)); if (u) P_NUM("protected by default", CALL0((ID3D10Multithread *)u, GetMultithreadProtected)); REL(u); P_NUM("final release", CALL0(d, Release));
    P_HR("bad sdk", D3D10CreateDevice(NULL, D3D10_DRIVER_TYPE_WARP, NULL, 0, 5, &d)); P_HR("null out", D3D10CreateDevice(NULL, D3D10_DRIVER_TYPE_WARP, NULL, 0, D3D10_SDK_VERSION, NULL));
    for (i = 0; i < 5; i++) { d1 = NULL; sprintf(s, "10.1 level 0x%x", lv[i]); P_HR(s, D3D10CreateDevice1(NULL, D3D10_DRIVER_TYPE_WARP, NULL, 0, lv[i], D3D10_1_SDK_VERSION, &d1)); if (d1) { sprintf(s, "10.1 got 0x%x", lv[i]); P_NUM(s, CALL0(d1, GetFeatureLevel)); } REL(d1); }
}
static HRESULT buf10(UINT n, D3D10_USAGE us, UINT bind, UINT cpu, UINT misc, const void *init, ID3D10Buffer **o) { D3D10_BUFFER_DESC d; D3D10_SUBRESOURCE_DATA s; memset(&s, 0, sizeof s); d.ByteWidth = n; d.Usage = us; d.BindFlags = bind; d.CPUAccessFlags = cpu; d.MiscFlags = misc; s.pSysMem = init; *o = NULL; return G(CreateBuffer, &d, init ? &s : NULL, o); }
static ID3D10Texture2D *tex10(UINT w, UINT h, UINT mips, DXGI_FORMAT f, D3D10_USAGE us, UINT bind, UINT cpu, UINT n) { D3D10_TEXTURE2D_DESC d; ID3D10Texture2D *t = NULL; memset(&d, 0, sizeof d); d.Width = w; d.Height = h; d.MipLevels = mips; d.ArraySize = 1; d.Format = f; d.SampleDesc.Count = n; d.Usage = us; d.BindFlags = bind; d.CPUAccessFlags = cpu; G(CreateTexture2D, &d, NULL, &t); return t; }
static void px10(const char *n, ID3D10Texture2D *t, UINT x, UINT y) { D3D10_TEXTURE2D_DESC d; ID3D10Texture2D *s; D3D10_MAPPED_TEXTURE2D m; BYTE p[4] = { 0, 0, 0, 0 }; CALL(t, GetDesc, &d); s = tex10(d.Width, d.Height, d.MipLevels, d.Format, D3D10_USAGE_STAGING, 0, D3D10_CPU_ACCESS_READ, 1); if (!s) { P_SKIP(n); return; } G(CopyResource, RS(s), RS(t)); if (SUCCEEDED(CALL(s, Map, 0, D3D10_MAP_READ, 0, &m))) { memcpy(p, (BYTE *)m.pData + y * m.RowPitch + x * 4, 4); CALL(s, Unmap, 0); } P_HEX(n, p, 4); REL(s); }
static void resources(void) {
    ID3D10Buffer *b; void *p = NULL; UINT v[4] = { 1, 2, 3, 4 }, q = 0; ID3D10Texture2D *t; D3D10_MAPPED_TEXTURE2D m; D3D10_RESOURCE_DIMENSION k = (D3D10_RESOURCE_DIMENSION)9; D3D10_BUFFER_DESC d;
    if (!open_()) return;
    P_HR("vertex", buf10(64, D3D10_USAGE_DEFAULT, D3D10_BIND_VERTEX_BUFFER, 0, 0, NULL, &b)); if (b) { CALL(b, GetType, &k); P_NUM("dimension", k); CALL(b, GetDesc, &d); P_NUM("size", d.ByteWidth); P_HR("map default", CALL(b, Map, D3D10_MAP_WRITE_DISCARD, 0, &p)); } REL(b); P_HR("constant 20", buf10(20, D3D10_USAGE_DEFAULT, D3D10_BIND_CONSTANT_BUFFER, 0, 0, NULL, &b)); REL(b); P_HR("constant 65552", buf10(65552, D3D10_USAGE_DEFAULT, D3D10_BIND_CONSTANT_BUFFER, 0, 0, NULL, &b)); REL(b); P_HR("uav bind", buf10(64, D3D10_USAGE_DEFAULT, 0x80, 0, 0, NULL, &b)); REL(b); P_HR("structured misc", buf10(64, D3D10_USAGE_DEFAULT, D3D10_BIND_SHADER_RESOURCE, 0, 0x40, NULL, &b)); REL(b); P_HR("immutable no data", buf10(64, D3D10_USAGE_IMMUTABLE, D3D10_BIND_VERTEX_BUFFER, 0, 0, NULL, &b)); REL(b);
    P_HR("staging", buf10(16, D3D10_USAGE_STAGING, 0, D3D10_CPU_ACCESS_READ, 0, v, &b)); if (b) { P_HR("map read", CALL(b, Map, D3D10_MAP_READ, 0, &p)); P_NUM("map data", p ? ((UINT *)p)[2] : 0); CALL0(b, Unmap); P_HR("map write on read", CALL(b, Map, D3D10_MAP_WRITE, 0, &p)); } REL(b);
    t = tex10(8, 8, 1, DXGI_FORMAT_R8G8B8A8_UNORM, D3D10_USAGE_DYNAMIC, D3D10_BIND_SHADER_RESOURCE, D3D10_CPU_ACCESS_WRITE, 1); REQ(t); P_HR("texture map discard", CALL(t, Map, 0, D3D10_MAP_WRITE_DISCARD, 0, &m)); P_NUM("texture pitch", m.RowPitch >= 32); CALL(t, Unmap, 0); P_HR("texture map read", CALL(t, Map, 0, D3D10_MAP_READ, 0, &m)); REL(t); t = tex10(20000, 1, 1, DXGI_FORMAT_R8_UNORM, D3D10_USAGE_DEFAULT, D3D10_BIND_SHADER_RESOURCE, 0, 1); P_NUM("wide texture", t != NULL); REL(t); P_HR("quality 4x", G(CheckMultisampleQualityLevels, DXGI_FORMAT_R8G8B8A8_UNORM, 4, &q)); P_NUM("quality 4x some", q > 0); P_HR("format support", G(CheckFormatSupport, DXGI_FORMAT_R8G8B8A8_UNORM, &q)); P_NUM("format renderable", (q & D3D10_FORMAT_SUPPORT_RENDER_TARGET) != 0); P_HR("bc7 support", G(CheckFormatSupport, DXGI_FORMAT_BC7_UNORM, &q));
}
static void draw(void) {
    static const char *src = "cbuffer B:register(b0){float4 K;};" FULL "float4 ps(float4 p:SV_Position):SV_Target{return p.x<4?K:float4(0,0,1,1);}struct V{float4 p:SV_Position;};[maxvertexcount(3)]void gs(triangle V i[3],inout TriangleStream<V> s){for(int k=0;k<3;k++){V o=i[k];o.p.y=o.p.y*0.5+0.5;s.Append(o);}}"; ID3D10Blob *a = comp(src, "vs", "vs_4_0"), *b = comp(src, "ps", "ps_4_0"), *c = comp(src, "gs", "gs_4_0"), *n = comp(src, "ps", "ps_5_0"); ID3D10VertexShader *v = NULL; ID3D10PixelShader *p = NULL, *p5 = NULL; ID3D10GeometryShader *g = NULL; ID3D10Texture2D *t; ID3D10RenderTargetView *r = NULL, *back = NULL; ID3D10Buffer *k; D3D10_VIEWPORT w = { 0, 0, 8, 8, 0, 1 }; static const float green[4] = { 0, 1, 0, 1 }, zero[4] = { 0, 0, 0, 0 }; D3D10_QUERY_DESC qd = { D3D10_QUERY_OCCLUSION, 0 }; ID3D10Query *q = NULL; UINT64 cnt = 0; int i; D3D10_BLEND_DESC bd; ID3D10BlendState *bs = NULL, *b2 = NULL; UINT vn = 1;
    if (!open_()) return;
    REQ(a); REQ(b); REQ(c); P_HR("vs", G(CreateVertexShader, BP(a), BN(a), &v)); P_HR("ps", G(CreatePixelShader, BP(b), BN(b), &p)); P_HR("gs", G(CreateGeometryShader, BP(c), BN(c), &g)); if (n) P_HR("ps_5_0 refused", G(CreatePixelShader, BP(n), BN(n), &p5)); REL(p5); P_HR("vs as ps", G(CreatePixelShader, BP(a), BN(a), &p5)); REL(p5); REL(a); REL(b); REL(c); REL(n); REQ(v); REQ(p); REQ(g);
    t = tex10(8, 8, 1, DXGI_FORMAT_R8G8B8A8_UNORM, D3D10_USAGE_DEFAULT, D3D10_BIND_RENDER_TARGET | D3D10_BIND_SHADER_RESOURCE, 0, 1); REQ(t); G(CreateRenderTargetView, RS(t), NULL, &r); buf10(16, D3D10_USAGE_DEFAULT, D3D10_BIND_CONSTANT_BUFFER, 0, 0, green, &k); REQ(r); REQ(k); G(CreateQuery, &qd, &q); REQ(q);
    G(ClearRenderTargetView, r, zero); G(OMSetRenderTargets, 1, &r, NULL); G(OMGetRenderTargets, 1, &back, NULL); P_NUM("target same", back == r); REL(back); G(RSSetViewports, 1, &w); G(RSGetViewports, &vn, &w); P_NUM("viewport width", w.Width); G(IASetPrimitiveTopology, D3D10_PRIMITIVE_TOPOLOGY_TRIANGLELIST); G(VSSetShader, v); G(PSSetShader, p); G(PSSetConstantBuffers, 0, 1, &k); CALL0(q, Begin); G(Draw, 3, 0); CALL0(q, End); for (i = 0; i < 3000 && CALL(q, GetData, &cnt, 8, 0) == S_FALSE; i++) Sleep(1); P_NUM("occlusion", (long long)cnt); px10("left", t, 1, 1); px10("right", t, 6, 6); G(ClearRenderTargetView, r, zero); G(GSSetShader, g); G(Draw, 3, 0); px10("gs upper half", t, 1, 1); px10("gs lower half", t, 1, 6);
    memset(&bd, 0, sizeof bd); bd.SrcBlend = bd.SrcBlendAlpha = D3D10_BLEND_ONE; bd.DestBlend = bd.DestBlendAlpha = D3D10_BLEND_ONE; bd.BlendOp = bd.BlendOpAlpha = D3D10_BLEND_OP_ADD; bd.BlendEnable[0] = TRUE; bd.RenderTargetWriteMask[0] = 7; P_HR("blend", G(CreateBlendState, &bd, &bs)); G(CreateBlendState, &bd, &b2); P_NUM("blend same object", bs == b2); REL(b2); if (bs) { D3D10_BLEND_DESC o; CALL(bs, GetDesc, &o); P_NUM("blend dest reads", o.DestBlend); P_NUM("blend slot 1 mask", o.RenderTargetWriteMask[1]); G(OMSetBlendState, bs, NULL, ~0u); G(GSSetShader, NULL); { static const float h[4] = { 0.2f, 0, 0, 0.2f }; G(ClearRenderTargetView, r, h); } G(Draw, 3, 0); px10("blended", t, 1, 1); } REL(bs);
    { static const D3D10_SO_DECLARATION_ENTRY so[1] = { { "SV_Position", 0, 0, 4, 0 } }; ID3D10GeometryShader *s = NULL; ID3D10Buffer *o, *st; UINT z = 0; void *m = NULL; a = comp(src, "vs", "vs_4_0"); P_HR("stream output", G(CreateGeometryShaderWithStreamOutput, BP(a), BN(a), so, 1, 16, &s)); REL(a); buf10(48, D3D10_USAGE_DEFAULT, D3D10_BIND_STREAM_OUTPUT, 0, 0, NULL, &o); buf10(48, D3D10_USAGE_STAGING, 0, D3D10_CPU_ACCESS_READ, 0, NULL, &st); if (s && o && st) { G(GSSetShader, s); G(SOSetTargets, 1, &o, &z); G(Draw, 3, 0); G(CopyResource, RS(st), RS(o)); CALL(st, Map, D3D10_MAP_READ, 0, &m); P_NUM("streamed x of vertex 1", m ? (int)((float *)m)[4] : -99); if (m) CALL0(st, Unmap); } REL(s); REL(o); REL(st); }
    CALL0(E, ClearState); REL(q); REL(v); REL(p); REL(g); REL(r); REL(t); REL(k);
}
static void helpers(void) {
    D3D10_STATE_BLOCK_MASK m; ID3D10StateBlock *s = NULL; D3D10_PRIMITIVE_TOPOLOGY t = (D3D10_PRIMITIVE_TOPOLOGY)9; static const char *fx = "float4 K;float4 vs(uint i:SV_VertexID):SV_Position{return i;}float4 ps():SV_Target{return K;}technique10 T{pass P{SetVertexShader(CompileShader(vs_4_0,vs()));SetGeometryShader(NULL);SetPixelShader(CompileShader(ps_4_0,ps()));}}"; ID3D10Blob *b = NULL, *e = NULL; ID3D10Effect *f = NULL; ID3D10ShaderReflection *r = NULL;
    if (!open_()) return;
    P_STR("vs profile", D3D10GetVertexShaderProfile(E)); P_STR("gs profile", D3D10GetGeometryShaderProfile(E)); P_STR("ps profile", D3D10GetPixelShaderProfile(E));
    P_HR("mask all", D3D10StateBlockMaskEnableAll(&m)); P_HR("state block", D3D10CreateStateBlock(E, &m, &s)); if (s) { G(IASetPrimitiveTopology, D3D10_PRIMITIVE_TOPOLOGY_LINELIST); P_HR("capture", CALL0(s, Capture)); G(IASetPrimitiveTopology, D3D10_PRIMITIVE_TOPOLOGY_POINTLIST); P_HR("apply", CALL0(s, Apply)); G(IAGetPrimitiveTopology, &t); P_NUM("applied", t); } REL(s);
    P_HR("compile shader", D3D10CompileShader(fx, strlen(fx), NULL, NULL, NULL, "ps", "ps_4_0", 0, &b, &e)); if (b) { D3D10_SHADER_DESC d; P_HR("reflect", D3D10ReflectShader(BP(b), BN(b), &r)); if (r) { CALL(r, GetDesc, &d); P_NUM("reflect buffers", d.ConstantBuffers); } REL(r); } REL(b); REL(e);
    P_HR("compile effect", D3D10CompileEffectFromMemory((void *)fx, strlen(fx), NULL, NULL, NULL, 0, 0, &b, &e)); if (b) { P_HR("create effect", D3D10CreateEffectFromMemory(BP(b), BN(b), 0, E, NULL, &f)); if (f) { D3D10_EFFECT_DESC d; static float k[4] = { 1, 2, 3, 4 }; P_NUM("effect valid", CALL0(f, IsValid)); CALL(f, GetDesc, &d); P_NUM("effect techniques", d.Techniques); P_NUM("effect variables", d.GlobalVariables); P_NUM("technique valid", CALL0(CALL(f, GetTechniqueByName, "T"), IsValid)); P_HR("set vector", CALL(CALL0(CALL(f, GetVariableByName, "K"), AsVector), SetFloatVector, k)); P_HR("apply pass", CALL(CALL(CALL(f, GetTechniqueByName, "T"), GetPassByIndex, 0), Apply, 0)); } REL(f); } REL(b); REL(e);
}
PROBE_MAIN({ "create", create }, { "resources", resources }, { "draw", draw }, { "helpers", helpers })
