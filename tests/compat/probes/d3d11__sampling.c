// Lấy mẫu: lọc, cách cuốn địa chỉ, mip, GenerateMips, cube, mảng, 3 chiều, Gather, so sánh. Kết quả kiểm theo dung sai.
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
#define FL DXGI_FORMAT_R32_FLOAT
static ID3D11Buffer *obuf; static ID3D11UnorderedAccessView *oview; static ID3D11ShaderResourceView *V; static float O[16];
static int open_(void) { if (!dev()) return 0; if (!obuf) { obuf = mkbuf(64, D3D11_BIND_UNORDERED_ACCESS, D3D11_USAGE_DEFAULT, 0, D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, 4, NULL); if (obuf) DV(CreateUnorderedAccessView, RES(obuf), NULL, &oview); } if (!oview) { P_SKIP("output"); return 0; } return 1; }
static void smp(D3D11_FILTER f, D3D11_TEXTURE_ADDRESS_MODE a, float border, float bias, float lo, float hi) { D3D11_SAMPLER_DESC d; ID3D11SamplerState *s = NULL; memset(&d, 0, sizeof d); d.Filter = f; d.AddressU = d.AddressV = d.AddressW = a; d.ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL; d.MaxAnisotropy = 1; d.MipLODBias = bias; d.MinLOD = lo; d.MaxLOD = hi; d.BorderColor[0] = d.BorderColor[1] = d.BorderColor[2] = d.BorderColor[3] = border; DV(CreateSamplerState, &d, &s); CX(CSSetSamplers, 0, 1, &s); REL(s); }
static int run(const char *decl, const char *body) { // body ghi vào O[0..15]
    char s[4096]; ID3D11ComputeShader *c; static const UINT zero[4] = { 0, 0, 0, 0 }; sprintf(s, "%s RWStructuredBuffer<float> O:register(u0);SamplerState S:register(s0);[numthreads(1,1,1)]void cs(){%s}", decl, body);
    memset(O, 0, sizeof O); c = mkcs(s, "cs"); if (!c) return 0; CX(ClearUnorderedAccessViewUint, oview, zero); CX(CSSetShaderResources, 0, 1, &V); CX(CSSetUnorderedAccessViews, 0, 1, &oview, NULL); CX(CSSetShader, c, NULL, 0); CX(Dispatch, 1, 1, 1); rdbuf(obuf, O, 64); REL(c); return 1;
}
static void eq(const char *n, float a, float b, float tol) { P_NUM(n, fabsf(a - b) <= tol); }
#define PT D3D11_FILTER_MIN_MAG_MIP_POINT
#define LN D3D11_FILTER_MIN_MAG_MIP_LINEAR
#define CLAMP D3D11_TEXTURE_ADDRESS_CLAMP
static ID3D11Texture2D *ramp(void) { ID3D11Texture2D *t = mktex(4, 4, 1, 1, DXGI_FORMAT_R16_FLOAT, SR, 0, 1); static const USHORT h[4] = { 0x0000, 0x3C00, 0x4000, 0x4200 }; USHORT a[16]; int i; if (!t) return NULL; for (i = 0; i < 16; i++) a[i] = h[i & 3]; CX(UpdateSubresource, RES(t), 0, NULL, a, 8, 0); REL(V); DV(CreateShaderResourceView, RES(t), NULL, &V); return t; } // cột 0 1 2 3
static void filter(void) {
    ID3D11Texture2D *t;
#define T2 "Texture2D<float> T:register(t0);"
    if (!open_()) return;
    t = ramp(); REQ(t); REQ(V);
    smp(PT, CLAMP, 0, 0, 0, 99); run(T2, "O[0]=T.SampleLevel(S,float2(.3,.5),0);O[1]=T.SampleLevel(S,float2(.26,.5),0);O[2]=T.SampleLevel(S,float2(.99,.5),0);O[3]=T.SampleLevel(S,float2(-5,.5),0);O[4]=T.SampleLevel(S,float2(7,.5),0);O[5]=T.SampleLevel(S,float2(.3,.5),0,int2(1,0));O[6]=T.SampleLevel(S,float2(.3,.5),0,int2(-3,0));");
    eq("point 0.3", O[0], 1, 0); eq("point 0.26", O[1], 1, 0); eq("point 0.99", O[2], 3, 0); eq("clamp low", O[3], 0, 0); eq("clamp high", O[4], 3, 0); eq("offset +1", O[5], 2, 0); eq("offset -3", O[6], 0, 0);
    smp(LN, CLAMP, 0, 0, 0, 99); run(T2, "O[0]=T.SampleLevel(S,float2(.25,.5),0);O[1]=T.SampleLevel(S,float2(.5,.5),0);O[2]=T.SampleLevel(S,float2(.4375,.5),0);O[3]=T.SampleLevel(S,float2(.0,.5),0);O[4]=T.SampleLevel(S,float2(.375,.5),0);"); eq("linear 0.25", O[0], 0.5f, 0.01f); eq("linear 0.5", O[1], 1.5f, 0.01f); eq("linear 0.4375", O[2], 1.25f, 0.01f); eq("linear edge", O[3], 0, 0.01f); eq("linear center", O[4], 1, 0.01f);
    smp(LN, D3D11_TEXTURE_ADDRESS_WRAP, 0, 0, 0, 99); run(T2, "O[0]=T.SampleLevel(S,float2(0,.5),0);O[1]=T.SampleLevel(S,float2(1.375,.5),0);O[2]=T.SampleLevel(S,float2(-.125,.5),0);"); eq("wrap edge", O[0], 1.5f, 0.01f); eq("wrap over", O[1], 1, 0.01f); eq("wrap under", O[2], 3, 0.01f);
    smp(PT, D3D11_TEXTURE_ADDRESS_MIRROR, 0, 0, 0, 99); run(T2, "O[0]=T.SampleLevel(S,float2(1.1,.5),0);O[1]=T.SampleLevel(S,float2(-.3,.5),0);O[2]=T.SampleLevel(S,float2(2.1,.5),0);"); eq("mirror over", O[0], 3, 0); eq("mirror under", O[1], 1, 0); eq("mirror twice", O[2], 0, 0);
    smp(PT, D3D11_TEXTURE_ADDRESS_MIRROR_ONCE, 0, 0, 0, 99); run(T2, "O[0]=T.SampleLevel(S,float2(-.3,.5),0);O[1]=T.SampleLevel(S,float2(-3,.5),0);O[2]=T.SampleLevel(S,float2(1.3,.5),0);"); eq("mirror once under", O[0], 1, 0); eq("mirror once far", O[1], 3, 0); eq("mirror once over", O[2], 3, 0);
    smp(PT, D3D11_TEXTURE_ADDRESS_BORDER, 0.25f, 0, 0, 99); run(T2, "O[0]=T.SampleLevel(S,float2(1.1,.5),0);O[1]=T.SampleLevel(S,float2(.9,.5),0);"); eq("border custom", O[0], 0.25f, 0.001f); eq("border inside", O[1], 3, 0); smp(LN, D3D11_TEXTURE_ADDRESS_BORDER, 1, 0, 0, 99); run(T2, "O[0]=T.SampleLevel(S,float2(1,.5),0);"); eq("border blend", O[0], 2, 0.01f);
    smp(D3D11_FILTER_MIN_POINT_MAG_LINEAR_MIP_POINT, CLAMP, 0, 0, 0, 99); run(T2, "O[0]=T.SampleGrad(S,float2(.5,.5),float2(.01,0),float2(0,.01));O[1]=T.SampleGrad(S,float2(.51,.5),float2(2,0),float2(0,2));"); eq("mag linear", O[0], 1.5f, 0.01f); eq("min point", O[1], 2, 0);
    run(T2, "O[0]=T.Load(int3(4,0,0));O[1]=T.Load(int3(-1,0,0));O[2]=T.Load(int3(2,3,1));O[3]=T.Load(int3(1,0,0),int2(2,0));O[4]=T[uint2(3,3)];O[5]=T.mips[0][uint2(1,1)];"); eq("load outside", O[0], 0, 0); eq("load negative", O[1], 0, 0); eq("load missing mip", O[2], 0, 0); eq("load offset", O[3], 3, 0); eq("index operator", O[4], 3, 0); eq("mips operator", O[5], 1, 0);
    REL(t); REL(V); run(T2, "O[0]=T.Load(int3(0,0,0))+1;uint w,h;T.GetDimensions(w,h);O[1]=w;"); eq("unbound load", O[0], 1, 0); eq("unbound width", O[1], 0, 0);
}
static void mips(void) {
    ID3D11Texture2D *t; UINT i; float a[256], q; UINT n;
    if (!open_()) return;
    t = mktex(8, 8, 0, 1, DXGI_FORMAT_R32_FLOAT, SR, 0, 1); REQ(t); for (i = 0; i < 4; i++) { for (n = 0; n < 64; n++) a[n] = (float)(i * 10); CX(UpdateSubresource, RES(t), i, NULL, a, 32, 0); } REL(V); DV(CreateShaderResourceView, RES(t), NULL, &V); REQ(V);
#define LV "O[0]=T.SampleLevel(S,.5,0);O[1]=T.SampleLevel(S,.5,1);O[2]=T.SampleLevel(S,.5,1.4);O[3]=T.SampleLevel(S,.5,1.6);O[4]=T.SampleLevel(S,.5,9);O[5]=T.SampleLevel(S,.5,-3);O[6]=T.SampleGrad(S,.5,float2(.25,0),float2(0,.25));O[7]=T.SampleGrad(S,.5,float2(.5,0),0);"
    smp(PT, CLAMP, 0, 0, 0, 99); run(T2, LV); eq("level 0", O[0], 0, 0); eq("level 1", O[1], 10, 0); eq("level 1.4 rounds", O[2], 10, 0); eq("level 1.6 rounds", O[3], 20, 0); eq("level past end", O[4], 30, 0); eq("level negative", O[5], 0, 0); eq("grad level 1", O[6], 10, 0); eq("grad level 2", O[7], 20, 0);
    smp(PT, CLAMP, 0, 1, 0, 99); run(T2, LV); eq("bias 1 level 0", O[0], 10, 0); smp(PT, CLAMP, 0, 0, 1, 2); run(T2, LV); eq("min lod", O[0], 10, 0); eq("max lod", O[4], 20, 0);
    run(T2, "uint w,h,l;T.GetDimensions(0,w,h,l);O[0]=w;O[1]=l;T.GetDimensions(2,w,h,l);O[2]=w;T.GetDimensions(7,w,h,l);O[3]=w;O[4]=l;"); eq("width", O[0], 8, 0); eq("levels", O[1], 4, 0); eq("width mip 2", O[2], 2, 0); eq("width mip 7", O[3], 0, 0); eq("levels at mip 7", O[4], 4, 0);
    { D3D11_SHADER_RESOURCE_VIEW_DESC d; memset(&d, 0, sizeof d); d.Format = FL; d.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D; d.Texture2D.MostDetailedMip = 1; d.Texture2D.MipLevels = 2; REL(V); DV(CreateShaderResourceView, RES(t), &d, &V); REQ(V); smp(PT, CLAMP, 0, 0, 0, 99); run(T2, "O[0]=T.SampleLevel(S,.5,0);O[1]=T.SampleLevel(S,.5,9);uint w,h,l;T.GetDimensions(0,w,h,l);O[2]=w;O[3]=l;O[4]=T.Load(int3(0,0,1));"); eq("view base mip", O[0], 10, 0); eq("view last mip", O[1], 20, 0); eq("view width", O[2], 4, 0); eq("view levels", O[3], 2, 0); eq("view load mip 1", O[4], 20, 0); } REL(t); REL(V);
    t = mktex(8, 8, 0, 2, DXGI_FORMAT_R16_FLOAT, SR | RT, D3D11_RESOURCE_MISC_GENERATE_MIPS, 1); REQ(t); { USHORT h[64]; for (i = 0; i < 64; i++) h[i] = (i / 8) & 1 ? 0x4000 : 0; for (i = 0; i < 2; i++) CX(UpdateSubresource, RES(t), 4 * i, NULL, h, 16, 0); h[0] = 0; for (i = 1; i < 4; i++) CX(UpdateSubresource, RES(t), i, NULL, h, 16, 0); } DV(CreateShaderResourceView, RES(t), NULL, &V); REQ(V); CX(GenerateMips, V);
    { USHORT h; rdtex(t, 1, 1, 1, &h, 2); q = h == 0x3C00; P_NUM("generated mip 1", (int)q); rdtex(t, 3, 0, 0, &h, 2); P_NUM("generated last mip", h == 0x3C00); rdtex(t, 7, 0, 0, &h, 2); P_NUM("generated slice 1", h == 0x3C00); rdtex(t, 0, 0, 1, &h, 2); P_NUM("mip 0 untouched", h == 0x4000); } REL(t); REL(V);
    t = mktex(4, 4, 0, 1, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, SR | RT, D3D11_RESOURCE_MISC_GENERATE_MIPS, 1); REQ(t); { UINT h[16]; for (i = 0; i < 16; i++) h[i] = i & 1 ? 0xFFFFFFFF : 0xFF000000; CX(UpdateSubresource, RES(t), 0, NULL, h, 16, 0); } DV(CreateShaderResourceView, RES(t), NULL, &V); REQ(V); CX(GenerateMips, V); P_NEAR("srgb mips are linear", t, 1, 0, 0, 188, 188, 188, 255, 2); REL(t); REL(V);
}
static void shapes(void) {
    ID3D11Texture2D *t; UINT i, n; float a[64]; D3D11_SHADER_RESOURCE_VIEW_DESC d; D3D11_TEXTURE3D_DESC d3; ID3D11Texture3D *t3 = NULL; D3D11_TEXTURE1D_DESC d1; ID3D11Texture1D *t1 = NULL;
    if (!open_()) return;
    t = mktex(2, 2, 1, 12, FL, SR, D3D11_RESOURCE_MISC_TEXTURECUBE, 1); REQ(t); for (i = 0; i < 12; i++) { for (n = 0; n < 4; n++) a[n] = (float)(i * 10 + n); CX(UpdateSubresource, RES(t), i, NULL, a, 8, 0); } smp(PT, CLAMP, 0, 0, 0, 99); memset(&d, 0, sizeof d); d.Format = FL; d.ViewDimension = D3D11_SRV_DIMENSION_TEXTURECUBE; d.TextureCube.MipLevels = 1; REL(V); DV(CreateShaderResourceView, RES(t), &d, &V); REQ(V);
    run("TextureCube<float> T:register(t0);", "float3 k[6]={float3(1,.5,.5),float3(-1,.5,.5),float3(.5,1,.5),float3(.5,-1,.5),float3(.5,.5,1),float3(.5,.5,-1)};for(int i=0;i<6;i++)O[i]=T.SampleLevel(S,k[i],0);"); { static const char *nm[6] = { "cube +x", "cube -x", "cube +y", "cube -y", "cube +z", "cube -z" }; for (i = 0; i < 6; i++) P_NUM(nm[i], (int)O[i]); } REL(V);
    d.ViewDimension = D3D11_SRV_DIMENSION_TEXTURECUBEARRAY; d.TextureCubeArray.MipLevels = 1; d.TextureCubeArray.NumCubes = 2; d.TextureCubeArray.First2DArrayFace = 0; d.TextureCubeArray.MostDetailedMip = 0; DV(CreateShaderResourceView, RES(t), &d, &V); REQ(V); run("TextureCubeArray<float> T:register(t0);", "O[0]=T.SampleLevel(S,float4(0.5,0.5,1,1),0);O[1]=T.SampleLevel(S,float4(0.5,0.5,1,9),0);uint w,h,e;T.GetDimensions(w,h,e);O[2]=e;"); P_NUM("cube array 1", (int)O[0]); P_NUM("cube array clamps", (int)O[1]); P_NUM("cube array elements", (int)O[2]); REL(V);
    d.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DARRAY; d.Texture2DArray.MostDetailedMip = 0; d.Texture2DArray.MipLevels = 1; d.Texture2DArray.FirstArraySlice = 2; d.Texture2DArray.ArraySize = 3; DV(CreateShaderResourceView, RES(t), &d, &V); REQ(V); run("Texture2DArray<float> T:register(t0);", "O[0]=T.SampleLevel(S,float3(.1,.1,1),0);O[1]=T.SampleLevel(S,float3(.1,.1,1.6),0);O[2]=T.SampleLevel(S,float3(.1,.1,50),0);O[3]=T.SampleLevel(S,float3(.1,.1,-4),0);O[4]=T.Load(int4(1,1,2,0));O[5]=T.Load(int4(1,1,3,0));uint w,h,e;T.GetDimensions(w,h,e);O[6]=e;"); P_NUM("array slice", (int)O[0]); P_NUM("array slice rounds", (int)O[1]); P_NUM("array slice clamps", (int)O[2]); P_NUM("array slice negative", (int)O[3]); P_NUM("array load", (int)O[4]); P_NUM("array load outside", (int)O[5]); P_NUM("array elements", (int)O[6]); REL(V); REL(t);
    memset(&d3, 0, sizeof d3); d3.Width = d3.Height = 2; d3.Depth = 4; d3.MipLevels = 1; d3.Format = DXGI_FORMAT_R32_FLOAT; d3.BindFlags = SR; DV(CreateTexture3D, &d3, NULL, &t3); REQ(t3); for (i = 0; i < 16; i++) a[i] = (float)(i / 4); CX(UpdateSubresource, RES(t3), 0, NULL, a, 8, 16); DV(CreateShaderResourceView, RES(t3), NULL, &V); REQ(V); run("Texture3D<float> T:register(t0);", "O[0]=T.SampleLevel(S,float3(.5,.5,.6),0);O[1]=T.Load(int4(1,1,3,0));uint w,h,e;T.GetDimensions(w,h,e);O[2]=e;"); eq("3d point", O[0], 2, 0); eq("3d load", O[1], 3, 0); eq("3d depth", O[2], 4, 0); REL(V); REL(t3);
    memset(&d1, 0, sizeof d1); d1.Width = 4; d1.MipLevels = 1; d1.ArraySize = 2; d1.Format = FL; d1.BindFlags = SR; DV(CreateTexture1D, &d1, NULL, &t1); REQ(t1); for (i = 0; i < 8; i++) a[i] = (float)i; CX(UpdateSubresource, RES(t1), 0, NULL, a, 16, 0); CX(UpdateSubresource, RES(t1), 1, NULL, a + 4, 16, 0); DV(CreateShaderResourceView, RES(t1), NULL, &V); REQ(V); run("Texture1DArray<float> T:register(t0);", "O[0]=T.SampleLevel(S,float2(.6,1),0);O[1]=T.Load(int3(3,0,0));"); eq("1d array sample", O[0], 6, 0); eq("1d array load", O[1], 3, 0); REL(V); REL(t1);
}
static void gather(void) {
    ID3D11Texture2D *t; float a[16]; UINT i; ID3D11SamplerState *s = NULL; D3D11_SAMPLER_DESC sd;
    if (!open_()) return;
    t = mktex(4, 4, 1, 1, FL, SR, 0, 1); REQ(t); for (i = 0; i < 16; i++) a[i] = (float)i; CX(UpdateSubresource, RES(t), 0, NULL, a, 16, 0); REL(V); DV(CreateShaderResourceView, RES(t), NULL, &V); REQ(V); smp(PT, CLAMP, 0, 0, 0, 99);
    run(T2, "float4 g=T.Gather(S,float2(.5,.5));O[0]=g.x;O[1]=g.y;O[2]=g.z;O[3]=g.w;g=T.Gather(S,float2(.5,.5),int2(1,-1));O[4]=g.x;O[5]=g.y;O[6]=g.z;O[7]=g.w;"); { static const char *nm[8] = { "gather x", "gather y", "gather z", "gather w", "gather offset x", "gather offset y", "gather offset z", "gather offset w" }; for (i = 0; i < 8; i++) P_NUM(nm[i], (int)O[i]); }
    for (i = 0; i < 16; i++) a[i] = i & 1 ? 0.75f : 0.25f; CX(UpdateSubresource, RES(t), 0, NULL, a, 16, 0); memset(&sd, 0, sizeof sd); sd.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_MIP_POINT; sd.AddressU = sd.AddressV = sd.AddressW = CLAMP; sd.ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL; sd.MaxLOD = 99; DV(CreateSamplerState, &sd, &s); CX(CSSetSamplers, 1, 1, &s); REL(s); sd.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT; DV(CreateSamplerState, &sd, &s); CX(CSSetSamplers, 2, 1, &s); REL(s); sd.ComparisonFunc = D3D11_COMPARISON_GREATER; DV(CreateSamplerState, &sd, &s); CX(CSSetSamplers, 3, 1, &s); REL(s);
    run(T2 "SamplerComparisonState P:register(s1);SamplerComparisonState L:register(s2);SamplerComparisonState G:register(s3);", "O[0]=T.SampleCmpLevelZero(P,float2(.1,.1),.5);O[1]=T.SampleCmpLevelZero(P,float2(.3,.1),.5);O[2]=T.SampleCmpLevelZero(L,float2(.25,.5),.5);O[3]=T.SampleCmpLevelZero(L,float2(.3125,.5),.5);O[4]=T.SampleCmpLevelZero(G,float2(.125,.5),.5);O[5]=T.SampleCmpLevelZero(P,float2(.1,.1),.25);float4 g=T.GatherCmp(P,float2(.5,.5),.5);O[6]=g.x;O[7]=g.y;"); eq("compare fails", O[0], 0, 0); eq("compare passes", O[1], 1, 0); eq("compare filtered half", O[2], 0.5f, 0.01f); eq("compare filtered 3/4", O[3], 0.75f, 0.01f); eq("compare greater", O[4], 1, 0.01f); eq("compare equal passes", O[5], 1, 0); eq("gather compare x", O[6], 1, 0); eq("gather compare y", O[7], 0, 0); REL(t); REL(V);
}
static void pixel(void) { // đạo hàm và mức mip tự chọn trong pixel shader
    ID3D11Texture2D *t, *o = NULL; ID3D11RenderTargetView *r; ID3D11PixelShader *p; ID3D11SamplerState *s = NULL; D3D11_SAMPLER_DESC sd; UINT i, k; UINT a[256];
    if (!open_()) return;
    t = mktex(16, 16, 0, 1, DXGI_FORMAT_R8G8B8A8_UNORM, SR, 0, 1); REQ(t); for (i = 0; i < 5; i++) { for (k = 0; k < 256; k++) a[k] = 0xFF000000u | i * 40; CX(UpdateSubresource, RES(t), i, NULL, a, 64, 0); } REL(V); DV(CreateShaderResourceView, RES(t), NULL, &V); REQ(V); memset(&sd, 0, sizeof sd); sd.Filter = PT; sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_WRAP; sd.MaxLOD = 99; DV(CreateSamplerState, &sd, &s); r = target(8, 8, DXGI_FORMAT_R8G8B8A8_UNORM, &o); REQ(r); CX(PSSetShaderResources, 0, 1, &V); CX(PSSetSamplers, 0, 1, &s);
#define TP "Texture2D T:register(t0);SamplerState S:register(s0);float4 ps(float4 p:SV_Position):SV_Target{"
#define PXS(n, body) p = mkps(TP body "}", "ps"); if (p) { full(p); P_PX(n, o, 0, 3, 3); } else P_SKIP(n); REL(p)
    PXS("auto mip 0", "return T.Sample(S,p.xy/16);"); PXS("auto mip 1", "return T.Sample(S,p.xy/8);"); PXS("auto mip 3", "return T.Sample(S,p.xy/2);"); PXS("bias 2", "return T.SampleBias(S,p.xy/16,2);"); PXS("calculate lod", "return float4(T.CalculateLevelOfDetail(S,p.xy/8)/255*10,T.CalculateLevelOfDetailUnclamped(S,p.xy/32)<-0.9,0,1);"); PXS("ddx ddy", "return float4(ddx(p.x*3)/255,ddy(p.y*5)/255,fwidth(p.x+p.y)/255,1);"); PXS("ddx fine coarse", "return float4(ddx_fine(p.x*p.y*2)/255,0,ddx_coarse(p.x)/255,1);"); PXS("discard odd", "if((uint)p.x&1)discard;return 1;"); PXS("position half", "return float4(frac(p.xy),p.z,p.w);");
    REL(s); REL(r); REL(o); REL(t); REL(V);
}
PROBE_MAIN({ "filter", filter }, { "mips", mips }, { "shapes", shapes }, { "gather", gather }, { "pixel", pixel })
