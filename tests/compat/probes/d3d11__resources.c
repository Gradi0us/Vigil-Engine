// Buffer, texture: luật tạo, GetDesc, Map, UpdateSubresource, CopySubresourceRegion, dữ liệu đầu.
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


static HRESULT cb(UINT size, D3D11_USAGE use, UINT bind, UINT cpu, UINT misc, UINT stride, const void *init) {
    D3D11_BUFFER_DESC d; D3D11_SUBRESOURCE_DATA s; ID3D11Buffer *b = NULL; HRESULT h;
    memset(&s, 0, sizeof s); d.ByteWidth = size; d.Usage = use; d.BindFlags = bind; d.CPUAccessFlags = cpu; d.MiscFlags = misc; d.StructureByteStride = stride; s.pSysMem = init;
    h = DV(CreateBuffer, &d, init ? &s : NULL, &b); REL(b); return h;
}
static void create_buffer(void) {
    static BYTE z[4096]; D3D11_BUFFER_DESC d; ID3D11Buffer *b = NULL; D3D11_SUBRESOURCE_DATA s;
    if (!dev()) return;
#define VB D3D11_BIND_VERTEX_BUFFER
#define SR D3D11_BIND_SHADER_RESOURCE
#define UA D3D11_BIND_UNORDERED_ACCESS
#define CB_ D3D11_BIND_CONSTANT_BUFFER
#define WR D3D11_CPU_ACCESS_WRITE
#define RD D3D11_CPU_ACCESS_READ
#define DEF D3D11_USAGE_DEFAULT
#define DYN D3D11_USAGE_DYNAMIC
#define IMM D3D11_USAGE_IMMUTABLE
#define STG D3D11_USAGE_STAGING
    P_HR("vertex", cb(64, DEF, VB, 0, 0, 0, NULL)); P_HR("size 0", cb(0, DEF, VB, 0, 0, 0, NULL)); P_HR("size 1", cb(1, DEF, VB, 0, 0, 0, NULL)); P_HR("no bind", cb(64, DEF, 0, 0, 0, 0, NULL));
    P_HR("constant 16", cb(16, DEF, CB_, 0, 0, 0, NULL)); P_HR("constant 20", cb(20, DEF, CB_, 0, 0, 0, NULL)); P_HR("constant 65536", cb(65536, DEF, CB_, 0, 0, 0, NULL)); P_HR("constant with vertex", cb(64, DEF, CB_ | VB, 0, 0, 0, NULL)); P_HR("constant dynamic", cb(64, DYN, CB_, WR, 0, 0, NULL));
    P_HR("dynamic no cpu", cb(64, DYN, VB, 0, 0, 0, NULL)); P_HR("dynamic read", cb(64, DYN, VB, RD, 0, 0, NULL)); P_HR("dynamic read write", cb(64, DYN, VB, RD | WR, 0, 0, NULL)); P_HR("dynamic no bind", cb(64, DYN, 0, WR, 0, 0, NULL)); P_HR("dynamic uav", cb(64, DYN, UA, WR, 0, 0, NULL)); P_HR("dynamic stream output", cb(64, DYN, D3D11_BIND_STREAM_OUTPUT, WR, 0, 0, NULL));
    P_HR("immutable no data", cb(64, IMM, VB, 0, 0, 0, NULL)); P_HR("immutable", cb(64, IMM, VB, 0, 0, 0, z)); P_HR("immutable cpu write", cb(64, IMM, VB, WR, 0, 0, z)); P_HR("immutable no bind", cb(64, IMM, 0, 0, 0, 0, z)); P_HR("immutable uav", cb(64, IMM, UA, 0, 0, 0, z));
    P_HR("staging read", cb(64, STG, 0, RD, 0, 0, NULL)); P_HR("staging both", cb(64, STG, 0, RD | WR, 0, 0, NULL)); P_HR("staging no cpu", cb(64, STG, 0, 0, 0, 0, NULL)); P_HR("staging bind", cb(64, STG, VB, RD, 0, 0, NULL)); P_HR("default cpu write", cb(64, DEF, VB, WR, 0, 0, NULL)); P_HR("usage 9", cb(64, (D3D11_USAGE)9, VB, 0, 0, 0, NULL)); P_HR("cpu bad bit", cb(64, DYN, VB, WR | 1, 0, 0, NULL)); P_HR("bind depth", cb(64, DEF, D3D11_BIND_DEPTH_STENCIL, 0, 0, 0, NULL)); P_HR("bind render target", cb(64, DEF, D3D11_BIND_RENDER_TARGET, 0, 0, 0, NULL)); P_HR("bind bad bit", cb(64, DEF, 0x10000, 0, 0, 0, NULL));
#define ST D3D11_RESOURCE_MISC_BUFFER_STRUCTURED
#define RAW D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS
    P_HR("structured 16", cb(64, DEF, SR | UA, 0, ST, 16, NULL)); P_HR("structured stride 0", cb(64, DEF, SR, 0, ST, 0, NULL)); P_HR("structured stride 6", cb(60, DEF, SR, 0, ST, 6, NULL)); P_HR("structured stride 2048", cb(4096, DEF, SR, 0, ST, 2048, NULL)); P_HR("structured stride 2052", cb(4104, DEF, SR, 0, ST, 2052, NULL)); P_HR("structured not multiple", cb(68, DEF, SR, 0, ST, 16, NULL)); P_HR("structured dynamic", cb(64, DYN, SR, WR, ST, 16, NULL)); P_HR("structured vertex", cb(64, DEF, SR | VB, 0, ST, 16, NULL)); P_HR("structured index", cb(64, DEF, SR | D3D11_BIND_INDEX_BUFFER, 0, ST, 16, NULL)); P_HR("structured constant", cb(64, DEF, CB_, 0, ST, 16, NULL)); P_HR("structured no bind", cb(64, DEF, 0, 0, ST, 16, NULL)); P_HR("structured and raw", cb(64, DEF, SR, 0, ST | RAW, 16, NULL)); P_HR("stride without structured", cb(64, DEF, SR, 0, 0, 16, NULL));
    P_HR("raw", cb(64, DEF, SR | UA, 0, RAW, 0, NULL)); P_HR("raw size 66", cb(66, DEF, SR, 0, RAW, 0, NULL)); P_HR("raw vertex only", cb(64, DEF, VB, 0, RAW, 0, NULL)); P_HR("raw vertex uav", cb(64, DEF, VB | UA, 0, RAW, 0, NULL)); P_HR("indirect args", cb(64, DEF, UA, 0, D3D11_RESOURCE_MISC_DRAWINDIRECT_ARGS, 0, NULL)); P_HR("indirect dynamic", cb(64, DYN, VB, WR, D3D11_RESOURCE_MISC_DRAWINDIRECT_ARGS, 0, NULL)); P_HR("indirect structured", cb(64, DEF, UA, 0, D3D11_RESOURCE_MISC_DRAWINDIRECT_ARGS | ST, 16, NULL)); P_HR("generate mips misc", cb(64, DEF, SR, 0, D3D11_RESOURCE_MISC_GENERATE_MIPS, 0, NULL)); P_HR("cube misc", cb(64, DEF, SR, 0, D3D11_RESOURCE_MISC_TEXTURECUBE, 0, NULL));
    P_HR("null desc", DV(CreateBuffer, NULL, NULL, &b)); memset(&d, 0, sizeof d); d.ByteWidth = 64; d.BindFlags = VB; P_HR("null out", DV(CreateBuffer, &d, NULL, NULL)); d.ByteWidth = 0; P_HR("null out bad", DV(CreateBuffer, &d, NULL, NULL)); d.ByteWidth = 64; memset(&s, 0, sizeof s); P_HR("init without memory", DV(CreateBuffer, &d, &s, &b)); REL(b);
    d.StructureByteStride = 12; b = NULL; DV(CreateBuffer, &d, NULL, &b); REQ(b); { D3D11_BUFFER_DESC g; CALL(b, GetDesc, &g); P_NUM("desc size", g.ByteWidth); P_NUM("desc stride kept", g.StructureByteStride); P_NUM("desc bind", g.BindFlags); } { D3D11_RESOURCE_DIMENSION k = D3D11_RESOURCE_DIMENSION_UNKNOWN; CALL(b, GetType, &k); P_NUM("dimension", k); } P_NUM("eviction default", CALL0(b, GetEvictionPriority)); CALL(b, SetEvictionPriority, DXGI_RESOURCE_PRIORITY_HIGH); P_NUM("eviction set", CALL0(b, GetEvictionPriority)); REL(b);
}
static HRESULT ct(UINT w, UINT h, UINT mips, UINT n, DXGI_FORMAT f, UINT samples, UINT q, D3D11_USAGE use, UINT bind, UINT cpu, UINT misc) {
    D3D11_TEXTURE2D_DESC d; ID3D11Texture2D *t = NULL; HRESULT hr;
    d.Width = w; d.Height = h; d.MipLevels = mips; d.ArraySize = n; d.Format = f; d.SampleDesc.Count = samples; d.SampleDesc.Quality = q; d.Usage = use; d.BindFlags = bind; d.CPUAccessFlags = cpu; d.MiscFlags = misc;
    hr = DV(CreateTexture2D, &d, NULL, &t); REL(t); return hr;
}
static void create_texture(void) {
    static BYTE z[4096]; D3D11_TEXTURE2D_DESC d, g; D3D11_SUBRESOURCE_DATA s[3]; ID3D11Texture2D *t = NULL; D3D11_TEXTURE1D_DESC d1; ID3D11Texture1D *t1 = NULL; D3D11_TEXTURE3D_DESC d3; ID3D11Texture3D *t3 = NULL;
#define R8 DXGI_FORMAT_R8G8B8A8_UNORM
#define RT D3D11_BIND_RENDER_TARGET
#define DS_ D3D11_BIND_DEPTH_STENCIL
    if (!dev()) return;
    P_HR("plain", ct(8, 8, 1, 1, R8, 1, 0, DEF, SR, 0, 0)); P_HR("width 0", ct(0, 8, 1, 1, R8, 1, 0, DEF, SR, 0, 0)); P_HR("array 0", ct(8, 8, 1, 0, R8, 1, 0, DEF, SR, 0, 0)); P_HR("array 2048", ct(4, 4, 1, 2048, DXGI_FORMAT_R8_UNORM, 1, 0, DEF, SR, 0, 0)); P_HR("array 2049", ct(4, 4, 1, 2049, DXGI_FORMAT_R8_UNORM, 1, 0, DEF, SR, 0, 0)); P_HR("width 16384", ct(16384, 1, 1, 1, DXGI_FORMAT_R8_UNORM, 1, 0, DEF, SR, 0, 0)); P_HR("width 16385", ct(16385, 1, 1, 1, DXGI_FORMAT_R8_UNORM, 1, 0, DEF, SR, 0, 0));
    P_HR("mips 4 of 8", ct(8, 8, 4, 1, R8, 1, 0, DEF, SR, 0, 0)); P_HR("mips 5 of 8", ct(8, 8, 5, 1, R8, 1, 0, DEF, SR, 0, 0)); P_HR("samples 0", ct(8, 8, 1, 1, R8, 0, 0, DEF, RT, 0, 0)); P_HR("samples 3", ct(8, 8, 1, 1, R8, 3, 0, DEF, RT, 0, 0)); P_HR("samples 4", ct(8, 8, 1, 1, R8, 4, 0, DEF, RT, 0, 0)); P_HR("samples 4 quality 99", ct(8, 8, 1, 1, R8, 4, 99, DEF, RT, 0, 0)); P_HR("samples 1 quality 1", ct(8, 8, 1, 1, R8, 1, 1, DEF, RT, 0, 0)); P_HR("samples 4 mips", ct(8, 8, 2, 1, R8, 4, 0, DEF, RT, 0, 0)); P_HR("samples 4 uav", ct(8, 8, 1, 1, R8, 4, 0, DEF, RT | UA, 0, 0)); P_HR("samples 4 no target", ct(8, 8, 1, 1, R8, 4, 0, DEF, SR, 0, 0)); P_HR("samples 4 staging", ct(8, 8, 1, 1, R8, 4, 0, STG, 0, RD, 0)); P_HR("samples 4 array", ct(8, 8, 1, 3, R8, 4, 0, DEF, RT | SR, 0, 0));
    P_HR("format unknown", ct(8, 8, 1, 1, DXGI_FORMAT_UNKNOWN, 1, 0, DEF, SR, 0, 0)); P_HR("format 999", ct(8, 8, 1, 1, (DXGI_FORMAT)999, 1, 0, DEF, SR, 0, 0)); P_HR("format R1", ct(8, 8, 1, 1, DXGI_FORMAT_R1_UNORM, 1, 0, DEF, SR, 0, 0)); P_HR("typeless with srv", ct(8, 8, 1, 1, DXGI_FORMAT_R8G8B8A8_TYPELESS, 1, 0, DEF, SR | RT, 0, 0));
    P_HR("depth d32", ct(8, 8, 1, 1, DXGI_FORMAT_D32_FLOAT, 1, 0, DEF, DS_, 0, 0)); P_HR("depth d32 with srv", ct(8, 8, 1, 1, DXGI_FORMAT_D32_FLOAT, 1, 0, DEF, DS_ | SR, 0, 0)); P_HR("depth typeless with srv", ct(8, 8, 1, 1, DXGI_FORMAT_R32_TYPELESS, 1, 0, DEF, DS_ | SR, 0, 0)); P_HR("depth on r32f", ct(8, 8, 1, 1, DXGI_FORMAT_R32_FLOAT, 1, 0, DEF, DS_, 0, 0)); P_HR("depth on rgba8", ct(8, 8, 1, 1, R8, 1, 0, DEF, DS_, 0, 0)); P_HR("depth and target", ct(8, 8, 1, 1, DXGI_FORMAT_R32_TYPELESS, 1, 0, DEF, DS_ | RT, 0, 0)); P_HR("target on d24", ct(8, 8, 1, 1, DXGI_FORMAT_D24_UNORM_S8_UINT, 1, 0, DEF, RT, 0, 0));
    P_HR("bc1 8", ct(8, 8, 0, 1, DXGI_FORMAT_BC1_UNORM, 1, 0, DEF, SR, 0, 0)); P_HR("bc1 6", ct(6, 6, 1, 1, DXGI_FORMAT_BC1_UNORM, 1, 0, DEF, SR, 0, 0)); P_HR("bc1 target", ct(8, 8, 1, 1, DXGI_FORMAT_BC1_UNORM, 1, 0, DEF, RT, 0, 0)); P_HR("bc7 uav", ct(8, 8, 1, 1, DXGI_FORMAT_BC7_UNORM, 1, 0, DEF, UA, 0, 0)); P_HR("rgb9e5 target", ct(8, 8, 1, 1, DXGI_FORMAT_R9G9B9E5_SHAREDEXP, 1, 0, DEF, RT, 0, 0)); P_HR("srgb uav", ct(8, 8, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, 1, 0, DEF, UA, 0, 0));
    P_HR("cube 6", ct(8, 8, 1, 6, R8, 1, 0, DEF, SR, 0, D3D11_RESOURCE_MISC_TEXTURECUBE)); P_HR("cube 5", ct(8, 8, 1, 5, R8, 1, 0, DEF, SR, 0, D3D11_RESOURCE_MISC_TEXTURECUBE)); P_HR("cube 12", ct(8, 8, 1, 12, R8, 1, 0, DEF, SR, 0, D3D11_RESOURCE_MISC_TEXTURECUBE)); P_HR("cube not square", ct(8, 4, 1, 6, R8, 1, 0, DEF, SR, 0, D3D11_RESOURCE_MISC_TEXTURECUBE)); P_HR("genmips", ct(8, 8, 0, 1, R8, 1, 0, DEF, SR | RT, 0, D3D11_RESOURCE_MISC_GENERATE_MIPS)); P_HR("genmips no target", ct(8, 8, 0, 1, R8, 1, 0, DEF, SR, 0, D3D11_RESOURCE_MISC_GENERATE_MIPS)); P_HR("genmips uint", ct(8, 8, 0, 1, DXGI_FORMAT_R8G8B8A8_UINT, 1, 0, DEF, SR | RT, 0, D3D11_RESOURCE_MISC_GENERATE_MIPS)); P_HR("structured misc", ct(8, 8, 1, 1, R8, 1, 0, DEF, SR, 0, ST)); P_HR("shared", ct(8, 8, 1, 1, R8, 1, 0, DEF, SR | RT, 0, D3D11_RESOURCE_MISC_SHARED)); P_HR("shared and keyed", ct(8, 8, 1, 1, R8, 1, 0, DEF, SR | RT, 0, D3D11_RESOURCE_MISC_SHARED | D3D11_RESOURCE_MISC_SHARED_KEYEDMUTEX));
    P_HR("dynamic", ct(8, 8, 1, 1, R8, 1, 0, DYN, SR, WR, 0)); P_HR("dynamic mips", ct(8, 8, 2, 1, R8, 1, 0, DYN, SR, WR, 0)); P_HR("dynamic array", ct(8, 8, 1, 2, R8, 1, 0, DYN, SR, WR, 0)); P_HR("dynamic target", ct(8, 8, 1, 1, R8, 1, 0, DYN, RT, WR, 0)); P_HR("staging", ct(8, 8, 2, 2, R8, 1, 0, STG, 0, RD | WR, 0)); P_HR("staging bind", ct(8, 8, 1, 1, R8, 1, 0, STG, SR, RD, 0)); P_HR("immutable no data", ct(8, 8, 1, 1, R8, 1, 0, IMM, SR, 0, 0)); P_HR("no bind", ct(8, 8, 1, 1, R8, 1, 0, DEF, 0, 0, 0)); P_HR("vertex bind", ct(8, 8, 1, 1, R8, 1, 0, DEF, VB, 0, 0)); P_HR("a8 target", ct(8, 8, 1, 1, DXGI_FORMAT_A8_UNORM, 1, 0, DEF, RT, 0, 0)); P_HR("rgb32f", ct(8, 8, 1, 1, DXGI_FORMAT_R32G32B32_FLOAT, 1, 0, DEF, 0, 0, 0));
    memset(&d, 0, sizeof d); d.Width = 10; d.Height = 5; d.ArraySize = 2; d.Format = R8; d.SampleDesc.Count = 1; d.BindFlags = SR; DV(CreateTexture2D, &d, NULL, &t); REQ(t); CALL(t, GetDesc, &g); P_NUM("full chain levels", g.MipLevels); P_NUM("desc array", g.ArraySize); { D3D11_RESOURCE_DIMENSION k = D3D11_RESOURCE_DIMENSION_UNKNOWN; CALL(t, GetType, &k); P_NUM("dimension", k); } REL(t);
    P_HR("null desc", DV(CreateTexture2D, NULL, NULL, &t)); P_HR("null out", DV(CreateTexture2D, &d, NULL, NULL)); memset(s, 0, sizeof s); d.MipLevels = 1; d.ArraySize = 1; P_HR("init without memory", DV(CreateTexture2D, &d, s, &t)); REL(t); s[0].pSysMem = z; s[0].SysMemPitch = 40; d.Usage = IMM; P_HR("immutable", DV(CreateTexture2D, &d, s, &t)); REL(t);
    memset(&d1, 0, sizeof d1); d1.Width = 16; d1.ArraySize = 1; d1.Format = R8; d1.BindFlags = SR; P_HR("1d", DV(CreateTexture1D, &d1, NULL, &t1)); if (t1) { D3D11_TEXTURE1D_DESC o; CALL(t1, GetDesc, &o); P_NUM("1d levels", o.MipLevels); } REL(t1); d1.Format = DXGI_FORMAT_BC1_UNORM; P_HR("1d bc1", DV(CreateTexture1D, &d1, NULL, &t1)); REL(t1); d1.Format = R8; d1.Width = 16385; P_HR("1d 16385", DV(CreateTexture1D, &d1, NULL, &t1)); REL(t1);
    memset(&d3, 0, sizeof d3); d3.Width = 8; d3.Height = 4; d3.Depth = 16; d3.Format = R8; d3.BindFlags = SR | RT; P_HR("3d", DV(CreateTexture3D, &d3, NULL, &t3)); if (t3) { D3D11_TEXTURE3D_DESC o; CALL(t3, GetDesc, &o); P_NUM("3d levels", o.MipLevels); } REL(t3); d3.Depth = 2049; d3.MipLevels = 1; P_HR("3d 2049", DV(CreateTexture3D, &d3, NULL, &t3)); REL(t3); d3.Depth = 4; d3.Format = DXGI_FORMAT_D32_FLOAT; d3.BindFlags = DS_; P_HR("3d depth", DV(CreateTexture3D, &d3, NULL, &t3)); REL(t3); d3.Format = DXGI_FORMAT_BC3_UNORM; d3.BindFlags = SR; P_HR("3d bc3", DV(CreateTexture3D, &d3, NULL, &t3)); REL(t3);
}
static void map(void) {
    static const D3D11_MAP mode[5] = { D3D11_MAP_READ, D3D11_MAP_WRITE, D3D11_MAP_READ_WRITE, D3D11_MAP_WRITE_DISCARD, D3D11_MAP_WRITE_NO_OVERWRITE }; static const char *mn[5] = { "read", "write", "readwrite", "discard", "nooverwrite" };
    struct { const char *n; ID3D11Resource *r; } o[7]; int i, k; char s[80]; D3D11_MAPPED_SUBRESOURCE m; D3D11_TEXTURE2D_DESC d; ID3D11Texture2D *t; UINT v[4] = { 1, 2, 3, 4 }; ID3D11Buffer *b; UINT got[4];
    if (!dev()) return;
    memset(o, 0, sizeof o); memset(&d, 0, sizeof d);
    o[0].n = "default buffer"; o[0].r = RES(mkbuf(64, VB, DEF, 0, 0, 0, NULL)); o[1].n = "dynamic buffer"; o[1].r = RES(mkbuf(64, VB, DYN, WR, 0, 0, NULL)); o[2].n = "staging read"; o[2].r = RES(mkbuf(64, 0, STG, RD, 0, 0, NULL)); o[3].n = "staging write"; o[3].r = RES(mkbuf(64, 0, STG, WR, 0, 0, NULL)); o[4].n = "staging both"; o[4].r = RES(mkbuf(64, 0, STG, RD | WR, 0, 0, NULL));
    d.Width = 8; d.Height = 4; d.MipLevels = 1; d.ArraySize = 1; d.Format = R8; d.SampleDesc.Count = 1; d.Usage = DYN; d.BindFlags = SR; d.CPUAccessFlags = WR; t = NULL; DV(CreateTexture2D, &d, NULL, &t); o[5].n = "dynamic texture"; o[5].r = RES(t); o[6].n = "default texture"; o[6].r = RES(mktex(8, 8, 1, 1, R8, SR, 0, 1));
    for (i = 0; i < 7; i++) { if (!o[i].r) { P_SKIP(o[i].n); continue; }
        for (k = 0; k < 5; k++) { HRESULT h; memset(&m, 0, sizeof m); h = CX(Map, o[i].r, 0, mode[k], 0, &m); sprintf(s, "%s %s", o[i].n, mn[k]); P_HR(s, h); if (SUCCEEDED(h)) CX(Unmap, o[i].r, 0); } }
    if (o[2].r) { P_HR("bad subresource", CX(Map, o[2].r, 1, D3D11_MAP_READ, 0, &m)); P_HR("bad type 0", CX(Map, o[2].r, 0, (D3D11_MAP)0, 0, &m)); P_HR("bad type 6", CX(Map, o[2].r, 0, (D3D11_MAP)6, 0, &m)); P_HR("bad flags", CX(Map, o[2].r, 0, D3D11_MAP_READ, 1, &m)); if (SUCCEEDED(CX(Map, o[2].r, 0, D3D11_MAP_READ, 0, &m))) { D3D11_MAPPED_SUBRESOURCE m2; P_NUM("buffer row pitch", m.RowPitch); P_HR("map twice", CX(Map, o[2].r, 0, D3D11_MAP_READ, 0, &m2)); CX(Unmap, o[2].r, 0); } }
    if (o[1].r) P_HR("discard donotwait", CX(Map, o[1].r, 0, D3D11_MAP_WRITE_DISCARD, D3D11_MAP_FLAG_DO_NOT_WAIT, &m));
    if (o[5].r && SUCCEEDED(CX(Map, o[5].r, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) { P_NUM("texture pitch enough", m.RowPitch >= 32); P_NUM("texture pointer aligned 16", ((ULONG_PTR)m.pData & 15) == 0); CX(Unmap, o[5].r, 0); }
    for (i = 0; i < 7; i++) REL(o[i].r);
    b = mkbuf(16, VB, DYN, WR, 0, 0, NULL); REQ(b); CX(Map, RES(b), 0, D3D11_MAP_WRITE_DISCARD, 0, &m); if (m.pData) memcpy(m.pData, v, 16); CX(Unmap, RES(b), 0); rdbuf(b, got, 16); P_NUM("discard data", !memcmp(got, v, 16));
    CX(Map, RES(b), 0, D3D11_MAP_WRITE_NO_OVERWRITE, 0, &m); if (m.pData) ((UINT *)m.pData)[2] = 77; CX(Unmap, RES(b), 0); rdbuf(b, got, 16); P_NUM("nooverwrite kept", got[0]); P_NUM("nooverwrite written", got[2]); REL(b);
    b = mkbuf(16, 0, STG, RD | WR, 0, 0, v); REQ(b); CX(Map, RES(b), 0, D3D11_MAP_READ_WRITE, 0, &m); if (m.pData) ((UINT *)m.pData)[1] += 40; CX(Unmap, RES(b), 0); CX(Map, RES(b), 0, D3D11_MAP_READ, 0, &m); P_NUM("staging init", m.pData ? ((UINT *)m.pData)[0] : 0); P_NUM("staging modified", m.pData ? ((UINT *)m.pData)[1] : 0); CX(Unmap, RES(b), 0); REL(b);
}
static void update(void) {
    UINT v[64], got[16], i; ID3D11Buffer *b; ID3D11Texture2D *t; D3D11_BOX x; BYTE p[8];
    if (!dev()) return;
    for (i = 0; i < 64; i++) v[i] = i + 100;
    b = mkbuf(64, VB, DEF, 0, 0, 0, NULL); REQ(b); CX(UpdateSubresource, RES(b), 0, NULL, v, 0, 0); rdbuf(b, got, 64); P_NUM("whole buffer", !memcmp(got, v, 64));
    memset(&x, 0, sizeof x); x.left = 8; x.right = 16; x.bottom = 1; x.back = 1; CX(UpdateSubresource, RES(b), 0, &x, v + 40, 0, 0); rdbuf(b, got, 64); P_NUM("box before", got[1]); P_NUM("box start", got[2]); P_NUM("box end", got[3]); P_NUM("box after", got[4]);
    x.left = 4; x.right = 4; CX(UpdateSubresource, RES(b), 0, &x, v, 0, 0); rdbuf(b, got, 64); P_NUM("empty box ignored", got[1]);
    x.left = 1; x.right = 3; memset(p, 0xEE, 8); CX(UpdateSubresource, RES(b), 0, &x, p, 0, 0); rdbuf(b, got, 64); P_HEX("byte box", got, 4); REL(b);
    b = mkbuf(32, CB_, DEF, 0, 0, 0, NULL); REQ(b); CX(UpdateSubresource, RES(b), 0, NULL, v, 0, 0); rdbuf(b, got, 32); P_NUM("constant whole", got[7]); REL(b);
    b = mkbuf(16, VB, IMM, 0, 0, 0, v); REQ(b); CX(UpdateSubresource, RES(b), 0, NULL, v + 8, 0, 0); rdbuf(b, got, 16); P_NUM("immutable ignored", got[0]); REL(b);
    b = mkbuf(16, VB, DYN, WR, 0, 0, v); REQ(b); CX(UpdateSubresource, RES(b), 0, NULL, v + 8, 0, 0); rdbuf(b, got, 16); P_NUM("dynamic ignored", got[0]); REL(b);
    t = mktex(4, 4, 0, 2, DXGI_FORMAT_R32_UINT, SR, 0, 1); REQ(t); for (i = 0; i < 6; i++) CX(UpdateSubresource, RES(t), i, NULL, v, 16, 0);
    memset(&x, 0, sizeof x); x.left = 1; x.right = 3; x.top = 2; x.bottom = 4; x.back = 1; CX(UpdateSubresource, RES(t), 0, &x, v + 32, 8, 0);
    rdtex(t, 0, 1, 2, got, 4); P_NUM("texture box origin", got[0]); rdtex(t, 0, 2, 3, got, 4); P_NUM("texture box end", got[0]); rdtex(t, 0, 0, 2, got, 4); P_NUM("texture box outside", got[0]); rdtex(t, 4, 1, 1, got, 4); P_NUM("second slice mip 1", got[0]); rdtex(t, 5, 0, 0, got, 4); P_NUM("second slice mip 2", got[0]); rdtex(t, 3, 3, 3, got, 4); P_NUM("second slice mip 0", got[0]); REL(t);
}
static void copy(void) {
    UINT v[64], z[64], got[16], i; ID3D11Buffer *a, *b; ID3D11Texture2D *t, *u, *w; D3D11_BOX x; UINT64 blk[4], one[2];
    if (!dev()) return;
    for (i = 0; i < 64; i++) v[i] = i + 100; memset(z, 0, sizeof z);
    a = mkbuf(64, VB, DEF, 0, 0, 0, v); b = mkbuf(64, VB, DEF, 0, 0, 0, z); REQ(a); REQ(b);
    memset(&x, 0, sizeof x); x.left = 4; x.right = 12; x.bottom = x.back = 1; CX(CopySubresourceRegion, RES(b), 0, 20, 0, 0, RES(a), 0, &x); rdbuf(b, got, 64); P_NUM("buffer before", got[4]); P_NUM("buffer first", got[5]); P_NUM("buffer last", got[6]); P_NUM("buffer after", got[7]);
    CX(CopyResource, RES(b), RES(a)); rdbuf(b, got, 64); P_NUM("copy buffer", !memcmp(got, v, 64));
    x.left = 0; x.right = 16; CX(CopySubresourceRegion, RES(a), 0, 32, 0, 0, RES(a), 0, &x); rdbuf(a, got, 64); P_NUM("same buffer copy", got[8]);
    REL(b); b = mkbuf(32, VB, DEF, 0, 0, 0, z); REQ(b); CX(CopyResource, RES(b), RES(a)); rdbuf(b, got, 32); P_NUM("different size ignored", got[0]); REL(b); REL(a);
    t = mktex(4, 4, 1, 2, DXGI_FORMAT_R32_UINT, SR, 0, 1); u = mktex(4, 4, 1, 2, DXGI_FORMAT_R32_FLOAT, SR, 0, 1); w = mktex(4, 4, 1, 2, DXGI_FORMAT_R8G8B8A8_UNORM, SR, 0, 1); REQ(t); REQ(u); REQ(w);
    for (i = 0; i < 2; i++) { CX(UpdateSubresource, RES(t), i, NULL, v + 16 * i, 16, 0); CX(UpdateSubresource, RES(u), i, NULL, z, 16, 0); CX(UpdateSubresource, RES(w), i, NULL, z, 16, 0); }
    x.left = 1; x.right = 3; x.top = 1; x.bottom = 3; CX(CopySubresourceRegion, RES(u), 0, 2, 0, 0, RES(t), 1, &x); rdtex(u, 0, 2, 0, got, 4); P_NUM("same family formats", got[0]); rdtex(u, 0, 3, 1, got, 4); P_NUM("same family end", got[0]); rdtex(u, 0, 1, 0, got, 4); P_NUM("same family outside", got[0]);
    CX(CopySubresourceRegion, RES(w), 0, 0, 0, 0, RES(t), 0, NULL); rdtex(w, 0, 0, 0, got, 4); P_NUM("other family copied", got[0] == 100);
    CX(CopySubresourceRegion, RES(t), 1, 0, 0, 0, RES(t), 0, NULL); rdtex(t, 1, 3, 3, got, 4); P_NUM("between slices", got[0]);
    CX(CopySubresourceRegion, RES(t), 0, 2, 2, 0, RES(t), 1, NULL); rdtex(t, 0, 2, 2, got, 4); P_NUM("overflowing copy", got[0]); REL(t); REL(u); REL(w);
    blk[0] = 0x00000000F800F800ull; blk[1] = 0x0000000007E007E0ull; blk[2] = 0x00000000001F001Full; blk[3] = 0x00000000FFFFFFFFull;
    t = mktex(8, 8, 1, 1, DXGI_FORMAT_BC1_UNORM, SR, 0, 1); u = mktex(2, 2, 1, 1, DXGI_FORMAT_R16G16B16A16_UINT, SR, 0, 1); w = mktex(8, 8, 1, 1, DXGI_FORMAT_BC1_UNORM, SR, 0, 1); REQ(t); REQ(u); REQ(w); CX(UpdateSubresource, RES(t), 0, NULL, blk, 16, 0); one[0] = one[1] = 0;
    rdtex(t, 0, 1, 1, one, 8); P_NUM("bc1 readback", one[0] == blk[3]); memset(&x, 0, sizeof x); x.left = 4; x.right = 8; x.bottom = 4; x.back = 1; CX(CopySubresourceRegion, RES(w), 0, 0, 4, 0, RES(t), 0, &x); rdtex(w, 0, 0, 1, one, 8); P_NUM("bc1 block copy", one[0] == blk[1]);
    CX(CopySubresourceRegion, RES(w), 0, 0, 0, 0, RES(u), 0, NULL); { UINT64 q = 0x1122334455667788ull, all[4]; all[0] = all[1] = all[2] = all[3] = q; CX(UpdateSubresource, RES(u), 0, NULL, all, 16, 0); CX(CopySubresourceRegion, RES(w), 0, 0, 0, 0, RES(u), 0, NULL); rdtex(w, 0, 1, 1, one, 8); P_NUM("uint to bc1 copy", one[0] == q); } REL(t); REL(u); REL(w);
}
static void volume(void) { // ảnh 3 chiều: cập nhật, chép từng lớp
    D3D11_TEXTURE3D_DESC d; ID3D11Texture3D *t = NULL, *s = NULL; UINT v[64], i; D3D11_BOX x; D3D11_MAPPED_SUBRESOURCE m; ID3D11Texture2D *f; UINT got;
    if (!dev()) return;
    for (i = 0; i < 64; i++) v[i] = i; memset(&d, 0, sizeof d); d.Width = d.Height = d.Depth = 4; d.MipLevels = 1; d.Format = DXGI_FORMAT_R32_UINT; d.BindFlags = SR; DV(CreateTexture3D, &d, NULL, &t); d.BindFlags = 0; d.Usage = STG; d.CPUAccessFlags = RD; DV(CreateTexture3D, &d, NULL, &s); REQ(t); REQ(s);
    CX(UpdateSubresource, RES(t), 0, NULL, v, 16, 64); x.left = x.top = 1; x.front = 2; x.right = x.bottom = 2; x.back = 4; { UINT two[2] = { 900, 901 }; CX(UpdateSubresource, RES(t), 0, &x, two, 4, 4); }
    CX(CopyResource, RES(s), RES(t)); memset(&m, 0, sizeof m); CX(Map, RES(s), 0, D3D11_MAP_READ, 0, &m);
#define VX(a, b, c) (*(const UINT *)((const BYTE *)m.pData + (c) * (size_t)m.DepthPitch + (b) * (size_t)m.RowPitch + (a) * 4))
    if (m.pData) { P_NUM("voxel 3 3 3", VX(3, 3, 3)); P_NUM("voxel 1 1 2", VX(1, 1, 2)); P_NUM("voxel 1 1 3", VX(1, 1, 3)); P_NUM("voxel 2 1 2", VX(2, 1, 2)); CX(Unmap, RES(s), 0); }
    f = mktex(4, 4, 1, 1, DXGI_FORMAT_R32_UINT, SR, 0, 1); REQ(f); x.left = x.top = 0; x.right = x.bottom = 4; x.front = 3; x.back = 4; CX(CopySubresourceRegion, RES(f), 0, 0, 0, 0, RES(t), 0, &x); rdtex(f, 0, 2, 2, &got, 4); P_NUM("slice to 2d", got); REL(f); REL(t); REL(s);
}
PROBE_MAIN({ "create_buffer", create_buffer }, { "create_texture", create_texture }, { "map", map }, { "update", update }, { "copy", copy }, { "volume", volume })
