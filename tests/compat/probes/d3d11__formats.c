// Định dạng: phần mọi thiết bị 11_0 phải có, ghi màu rồi đọc lại, giải mã khi đọc trong shader (có cả BC1 tới BC7).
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


#define F_(n) DXGI_FORMAT_##n
static void support(void) {
    enum { BUF = D3D11_FORMAT_SUPPORT_BUFFER, VB = D3D11_FORMAT_SUPPORT_IA_VERTEX_BUFFER, IB = D3D11_FORMAT_SUPPORT_IA_INDEX_BUFFER, SO = D3D11_FORMAT_SUPPORT_SO_BUFFER, T1 = D3D11_FORMAT_SUPPORT_TEXTURE1D, T2 = D3D11_FORMAT_SUPPORT_TEXTURE2D, T3 = D3D11_FORMAT_SUPPORT_TEXTURE3D, CU = D3D11_FORMAT_SUPPORT_TEXTURECUBE,
        LD = D3D11_FORMAT_SUPPORT_SHADER_LOAD, SA = D3D11_FORMAT_SUPPORT_SHADER_SAMPLE, CM = D3D11_FORMAT_SUPPORT_SHADER_SAMPLE_COMPARISON, MI = D3D11_FORMAT_SUPPORT_MIP, AG = D3D11_FORMAT_SUPPORT_MIP_AUTOGEN, RT = D3D11_FORMAT_SUPPORT_RENDER_TARGET, BL = D3D11_FORMAT_SUPPORT_BLENDABLE, DS = D3D11_FORMAT_SUPPORT_DEPTH_STENCIL, RE = D3D11_FORMAT_SUPPORT_MULTISAMPLE_RESOLVE, MR = D3D11_FORMAT_SUPPORT_MULTISAMPLE_RENDERTARGET, UA = D3D11_FORMAT_SUPPORT_TYPED_UNORDERED_ACCESS_VIEW, TX = T1 | T2 | T3 | CU | MI, FLT = TX | LD | SA | AG | RT | BL };
    static const struct { const char *n; DXGI_FORMAT f; UINT m; } t[] = {
        { "RGBA32_FLOAT", F_(R32G32B32A32_FLOAT), BUF | VB | SO | TX | LD | RT | BL | UA }, { "RGBA32_UINT", F_(R32G32B32A32_UINT), BUF | VB | SO | TX | LD | RT | UA }, { "RGBA32_SINT", F_(R32G32B32A32_SINT), BUF | VB | SO | TX | LD | RT | UA }, { "RGB32_FLOAT", F_(R32G32B32_FLOAT), BUF | VB | SO },
        { "RGBA16_FLOAT", F_(R16G16B16A16_FLOAT), BUF | VB | FLT | UA | RE | MR }, { "RGBA16_UNORM", F_(R16G16B16A16_UNORM), BUF | VB | FLT | UA | RE | MR }, { "RGBA16_SNORM", F_(R16G16B16A16_SNORM), BUF | VB | FLT | UA }, { "RGBA16_UINT", F_(R16G16B16A16_UINT), BUF | VB | TX | LD | RT | UA },
        { "RG32_FLOAT", F_(R32G32_FLOAT), BUF | VB | SO | TX | LD | RT | BL | UA }, { "RG32_UINT", F_(R32G32_UINT), BUF | VB | SO | TX | LD | RT | UA }, { "RGB10A2_UNORM", F_(R10G10B10A2_UNORM), BUF | VB | FLT | UA | RE | MR }, { "RGB10A2_UINT", F_(R10G10B10A2_UINT), BUF | VB | TX | LD | RT | UA }, { "RG11B10_FLOAT", F_(R11G11B10_FLOAT), BUF | VB | FLT | UA | RE | MR },
        { "RGBA8_UNORM", F_(R8G8B8A8_UNORM), BUF | VB | FLT | UA | RE | MR }, { "RGBA8_SRGB", F_(R8G8B8A8_UNORM_SRGB), FLT | RE | MR }, { "RGBA8_UINT", F_(R8G8B8A8_UINT), BUF | VB | TX | LD | RT | UA }, { "RGBA8_SNORM", F_(R8G8B8A8_SNORM), BUF | VB | FLT | UA }, { "BGRA8_UNORM", F_(B8G8R8A8_UNORM), FLT | RE | MR }, { "BGRA8_SRGB", F_(B8G8R8A8_UNORM_SRGB), FLT | RE | MR },
        { "RG16_FLOAT", F_(R16G16_FLOAT), BUF | VB | FLT | UA | RE | MR }, { "RG16_UNORM", F_(R16G16_UNORM), BUF | VB | FLT | UA | RE | MR }, { "R32_FLOAT", F_(R32_FLOAT), BUF | VB | SO | TX | LD | CM | RT | BL | UA }, { "R32_UINT", F_(R32_UINT), BUF | VB | IB | SO | TX | LD | RT | UA }, { "R32_SINT", F_(R32_SINT), BUF | VB | SO | TX | LD | RT | UA },
        { "RG8_UNORM", F_(R8G8_UNORM), BUF | VB | FLT | UA | RE | MR }, { "R16_FLOAT", F_(R16_FLOAT), BUF | VB | FLT | UA | RE | MR }, { "R16_UNORM", F_(R16_UNORM), BUF | VB | FLT | UA | CM | RE | MR }, { "R16_UINT", F_(R16_UINT), BUF | VB | IB | TX | LD | RT | UA }, { "R8_UNORM", F_(R8_UNORM), BUF | VB | FLT | UA | RE | MR }, { "R8_UINT", F_(R8_UINT), BUF | VB | TX | LD | RT | UA }, { "A8_UNORM", F_(A8_UNORM), TX | LD | SA | RT | BL }, { "RGB9E5", F_(R9G9B9E5_SHAREDEXP), TX | LD | SA },
        { "BC1", F_(BC1_UNORM), T2 | T3 | CU | MI | LD | SA }, { "BC1_SRGB", F_(BC1_UNORM_SRGB), T2 | CU | MI | LD | SA }, { "BC2", F_(BC2_UNORM), T2 | CU | MI | LD | SA }, { "BC3", F_(BC3_UNORM), T2 | T3 | CU | MI | LD | SA }, { "BC4", F_(BC4_UNORM), T2 | CU | MI | LD | SA }, { "BC4_SNORM", F_(BC4_SNORM), T2 | CU | MI | LD | SA }, { "BC5", F_(BC5_UNORM), T2 | CU | MI | LD | SA }, { "BC6H_UF16", F_(BC6H_UF16), T2 | CU | MI | LD | SA }, { "BC6H_SF16", F_(BC6H_SF16), T2 | CU | MI | LD | SA }, { "BC7", F_(BC7_UNORM), T2 | T3 | CU | MI | LD | SA }, { "BC7_SRGB", F_(BC7_UNORM_SRGB), T2 | CU | MI | LD | SA },
        { "D32_FLOAT", F_(D32_FLOAT), T2 | CU | MI | DS | MR }, { "D24S8", F_(D24_UNORM_S8_UINT), T2 | CU | MI | DS | MR }, { "D16", F_(D16_UNORM), T2 | CU | MI | DS | MR }, { "D32S8", F_(D32_FLOAT_S8X24_UINT), T2 | CU | MI | DS | MR }, { "R24_X8", F_(R24_UNORM_X8_TYPELESS), T2 | CU | MI | LD | SA | CM }, { "X24_G8", F_(X24_TYPELESS_G8_UINT), T2 | LD }, { "R32F_X8X24", F_(R32_FLOAT_X8X24_TYPELESS), T2 | LD | CM } };
    UINT s, q; size_t i; char n[80]; D3D11_FEATURE_DATA_FORMAT_SUPPORT2 f2;
    if (!dev()) return;
    for (i = 0; i < sizeof t / sizeof *t; i++) { s = 0; sprintf(n, "%s", t[i].n); P_HR(n, DV(CheckFormatSupport, t[i].f, &s)); sprintf(n, "%s required", t[i].n); P_NUM(n, (s & t[i].m) == t[i].m); }
#define NOT(name, f, bits) s = 0; DV(CheckFormatSupport, f, &s); P_NUM(name, (s & (bits)) == 0)
    NOT("BC1 not renderable", F_(BC1_UNORM), RT | DS | UA | VB); NOT("D32 not sampled", F_(D32_FLOAT), SA | RT | UA); NOT("RGBA8_UINT not filtered", F_(R8G8B8A8_UINT), SA | BL | AG | RE); NOT("RGBA8 no depth no index", F_(R8G8B8A8_UNORM), DS | IB); NOT("SRGB no uav", F_(R8G8B8A8_UNORM_SRGB), UA | VB); NOT("typeless cannot load", F_(R8G8B8A8_TYPELESS), LD | SA | RT | VB);
    s = 7; P_HR("format 999", DV(CheckFormatSupport, (DXGI_FORMAT)999, &s)); P_NUM("format 999 value", s); P_HR("format R1", DV(CheckFormatSupport, F_(R1_UNORM), &s));
    f2.InFormat = F_(R32_UINT); f2.OutFormatSupport2 = 0; DV(CheckFeatureSupport, D3D11_FEATURE_FORMAT_SUPPORT2, &f2, sizeof f2); P_NUM("R32_UINT atomics", (f2.OutFormatSupport2 & 0x6F) == 0x6F); P_NUM("R32_UINT typed load store", (f2.OutFormatSupport2 & 0xC0) == 0xC0); f2.InFormat = F_(R8G8B8A8_UNORM); DV(CheckFeatureSupport, D3D11_FEATURE_FORMAT_SUPPORT2, &f2, sizeof f2); P_NUM("RGBA8 typed store", (f2.OutFormatSupport2 & 0x80) != 0);
    q = 77; P_HR("ms 1", DV(CheckMultisampleQualityLevels, F_(R8G8B8A8_UNORM), 1, &q)); P_NUM("ms 1 levels", q); DV(CheckMultisampleQualityLevels, F_(R8G8B8A8_UNORM), 4, &q); P_NUM("ms 4 supported", q > 0); DV(CheckMultisampleQualityLevels, F_(R8G8B8A8_UNORM), 8, &q); P_NUM("ms 8 supported", q > 0); DV(CheckMultisampleQualityLevels, F_(R16G16B16A16_FLOAT), 4, &q); P_NUM("ms 4 rgba16f", q > 0); DV(CheckMultisampleQualityLevels, F_(D24_UNORM_S8_UINT), 4, &q); P_NUM("ms 4 d24", q > 0);
    q = 77; P_HR("ms 3", DV(CheckMultisampleQualityLevels, F_(R8G8B8A8_UNORM), 3, &q)); P_NUM("ms 3 levels", q); q = 77; P_HR("ms 0", DV(CheckMultisampleQualityLevels, F_(R8G8B8A8_UNORM), 0, &q)); P_NUM("ms 0 levels", q); q = 77; P_HR("ms 33", DV(CheckMultisampleQualityLevels, F_(R8G8B8A8_UNORM), 33, &q)); q = 77; P_HR("ms bc1", DV(CheckMultisampleQualityLevels, F_(BC1_UNORM), 4, &q)); P_NUM("ms bc1 levels", q);
}
static void store(void) { // ClearRenderTargetView rồi đọc từng byte: màu chọn sao cho không rơi vào chỗ làm tròn nửa chừng
    static const float un[4] = { 1, 0, 0.2f, 0.6f }, fl[4] = { 1, -2, 0.25f, 1024 }, sn[4] = { -1, 1, 0, -3 }, in[4] = { 7, 300, 3, 1 }, over[4] = { 5, -5, 1, 1 };
    static const struct { const char *n; DXGI_FORMAT f; const float *c; UINT b; } t[] = {
        { "RGBA8_UNORM", F_(R8G8B8A8_UNORM), un, 4 }, { "RGBA8_UNORM clamp", F_(R8G8B8A8_UNORM), over, 4 }, { "BGRA8_UNORM", F_(B8G8R8A8_UNORM), un, 4 }, { "RGBA8_SNORM", F_(R8G8B8A8_SNORM), sn, 4 }, { "RGBA8_UINT", F_(R8G8B8A8_UINT), in, 4 }, { "RGBA16_UNORM", F_(R16G16B16A16_UNORM), un, 8 }, { "RGBA16_SNORM", F_(R16G16B16A16_SNORM), sn, 8 }, { "RGBA16_FLOAT", F_(R16G16B16A16_FLOAT), fl, 8 }, { "RGBA16_UINT", F_(R16G16B16A16_UINT), in, 8 }, { "RGBA32_FLOAT", F_(R32G32B32A32_FLOAT), fl, 16 }, { "RGBA32_UINT", F_(R32G32B32A32_UINT), in, 16 },
        { "RGB10A2_UNORM", F_(R10G10B10A2_UNORM), over, 4 }, { "RG11B10_FLOAT", F_(R11G11B10_FLOAT), fl, 4 }, { "RG16_FLOAT", F_(R16G16_FLOAT), fl, 4 }, { "RG16_UNORM", F_(R16G16_UNORM), un, 4 }, { "RG32_FLOAT", F_(R32G32_FLOAT), fl, 8 }, { "R32_FLOAT", F_(R32_FLOAT), fl, 4 }, { "R32_SINT", F_(R32_SINT), sn, 4 }, { "RG8_UNORM", F_(R8G8_UNORM), un, 2 }, { "R16_FLOAT", F_(R16_FLOAT), fl, 2 }, { "R16_UNORM", F_(R16_UNORM), un, 2 }, { "R8_UNORM", F_(R8_UNORM), un, 1 }, { "R8_UINT", F_(R8_UINT), in, 1 }, { "A8_UNORM", F_(A8_UNORM), un, 1 } };
    size_t i; BYTE p[16]; static const float half_[4] = { 0.5f, 0, 1, 0.6f };
    if (!dev()) return;
    for (i = 0; i < sizeof t / sizeof *t; i++) { ID3D11Texture2D *x = NULL; ID3D11RenderTargetView *v = target(4, 4, t[i].f, &x); if (!v) { P_SKIP(t[i].n); REL(x); continue; } CX(ClearRenderTargetView, v, t[i].c); rdtex(x, 0, 2, 2, p, t[i].b); P_HEX(t[i].n, p, t[i].b); REL(v); REL(x); }
    { ID3D11Texture2D *x = NULL; ID3D11RenderTargetView *v = target(4, 4, F_(R8G8B8A8_UNORM_SRGB), &x); REQ(v); CX(ClearRenderTargetView, v, half_); P_NEAR("srgb encodes 0.5", x, 0, 1, 1, 188, 0, 255, 153, 1); REL(v); REL(x); }
}
static ID3D11Buffer *obuf; static ID3D11UnorderedAccessView *oview; static ID3D11ComputeShader *csf, *csu;
static void decode(const char *n, DXGI_FORMAT f, const void *px, UINT bytes, UINT block, int integer) { // điền cả ảnh bằng một điểm (khối), đọc bằng Load
    BYTE all[256]; UINT w = block ? 8 : 4, k, cnt = block ? 4 : 16, row = block ? bytes * 2 : bytes * 4; ID3D11Texture2D *t; ID3D11ShaderResourceView *v = NULL, *none = NULL; float o[4]; UINT u[4]; int j;
    for (k = 0; k < cnt; k++) memcpy(all + k * bytes, px, bytes);
    t = mktex(w, w, 1, 1, f, D3D11_BIND_SHADER_RESOURCE, 0, 1); if (!t) { P_SKIP(n); return; }
    CX(UpdateSubresource, RES(t), 0, NULL, all, row, 0); DV(CreateShaderResourceView, RES(t), NULL, &v); if (!v) { P_SKIP(n); REL(t); return; }
    CX(CSSetShader, integer ? csu : csf, NULL, 0); CX(CSSetShaderResources, 0, 1, &v); CX(CSSetUnorderedAccessViews, 0, 1, &oview, NULL); CX(Dispatch, 1, 1, 1); CX(CSSetShaderResources, 0, 1, &none);
    if (integer) { rdbuf(obuf, u, 16); printf("%s : %u %u %u %u\n", n, u[0], u[1], u[2], u[3]); }
    else { rdbuf(obuf, o, 16); for (j = 0; j < 4; j++) if (fabsf(o[j]) < 0.0005f) o[j] = 0; printf("%s : %.2f %.2f %.2f %.2f\n", n, o[0], o[1], o[2], o[3]); }
    REL(v); REL(t);
}
static void bits(BYTE *b, UINT *at, UINT v, UINT n) { UINT i; for (i = 0; i < n; i++, (*at)++) if (v >> i & 1) b[*at / 8] |= (BYTE)(1 << (*at & 7)); }
static int decode_open(void) {
    if (!dev()) return 0;
    if (!csf) csf = mkcs("Texture2D<float4> T:register(t0);RWStructuredBuffer<float4> O:register(u0);[numthreads(1,1,1)]void cs(){O[0]=T.Load(int3(2,2,0));}", "cs");
    if (!csu) csu = mkcs("Texture2D<uint4> T:register(t0);RWStructuredBuffer<uint4> O:register(u0);[numthreads(1,1,1)]void cs(){O[0]=T.Load(int3(2,2,0));}", "cs");
    if (!obuf) { obuf = mkbuf(16, D3D11_BIND_UNORDERED_ACCESS, D3D11_USAGE_DEFAULT, 0, D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, 16, NULL); if (obuf) DV(CreateUnorderedAccessView, RES(obuf), NULL, &oview); }
    if (!csf || !csu || !oview) { P_SKIP("compute"); return 0; }
    return 1;
}
static void load(void) {
    static const BYTE b4[4] = { 255, 0, 51, 153 }, s4[4] = { 0x80, 0x81, 0x7F, 0 }; static const USHORT h4[4] = { 0x3C00, 0xC000, 0x3400, 0x6400 }, n4[4] = { 0xFFFF, 0, 0x3333, 0x8001 }; static const float f4[4] = { 1, -2, 0.25f, 1024 }; UINT x;
    if (!decode_open()) return;
    decode("RGBA8_UNORM", F_(R8G8B8A8_UNORM), b4, 4, 0, 0); decode("BGRA8_UNORM", F_(B8G8R8A8_UNORM), b4, 4, 0, 0); decode("BGRX8_UNORM", F_(B8G8R8X8_UNORM), b4, 4, 0, 0); decode("RGBA8_SNORM", F_(R8G8B8A8_SNORM), s4, 4, 0, 0); decode("RGBA8_SRGB", F_(R8G8B8A8_UNORM_SRGB), b4, 4, 0, 0); decode("RGBA8_UINT", F_(R8G8B8A8_UINT), b4, 4, 0, 1);
    decode("RGBA16_FLOAT", F_(R16G16B16A16_FLOAT), h4, 8, 0, 0); decode("RGBA16_UNORM", F_(R16G16B16A16_UNORM), n4, 8, 0, 0); decode("RGBA16_SNORM", F_(R16G16B16A16_SNORM), n4, 8, 0, 0); decode("RGBA16_UINT", F_(R16G16B16A16_UINT), n4, 8, 0, 1); decode("RG16_FLOAT", F_(R16G16_FLOAT), h4, 4, 0, 0); decode("R16_FLOAT", F_(R16_FLOAT), h4, 2, 0, 0); decode("R16_UNORM", F_(R16_UNORM), n4, 2, 0, 0); decode("RGBA32_FLOAT", F_(R32G32B32A32_FLOAT), f4, 16, 0, 0); decode("RG32_FLOAT", F_(R32G32_FLOAT), f4, 8, 0, 0); decode("R32_FLOAT", F_(R32_FLOAT), f4, 4, 0, 0); decode("R32_UINT", F_(R32_UINT), f4, 4, 0, 1);
    decode("RG8_UNORM", F_(R8G8_UNORM), b4, 2, 0, 0); decode("R8_UNORM", F_(R8_UNORM), b4 + 2, 1, 0, 0); decode("R8_UINT", F_(R8_UINT), b4 + 2, 1, 0, 1); decode("A8_UNORM", F_(A8_UNORM), b4 + 2, 1, 0, 0);
    x = 1023u | 0u << 10 | 205u << 20 | 2u << 30; decode("RGB10A2_UNORM", F_(R10G10B10A2_UNORM), &x, 4, 0, 0); decode("RGB10A2_UINT", F_(R10G10B10A2_UINT), &x, 4, 0, 1); x = 0x3C0u | 0x340u << 11 | 0x1E0u << 22; decode("RG11B10_FLOAT", F_(R11G11B10_FLOAT), &x, 4, 0, 0); x = 256u | 128u << 9 | 0u << 18 | 16u << 27; decode("RGB9E5", F_(R9G9B9E5_SHAREDEXP), &x, 4, 0, 0);
    x = 31u << 11 | 0u << 5 | 0u; decode("B5G6R5", F_(B5G6R5_UNORM), &x, 2, 0, 0); x = 1u << 15 | 0u << 10 | 31u << 5; decode("B5G5R5A1", F_(B5G5R5A1_UNORM), &x, 2, 0, 0); x = 0xF << 12 | 0xF << 8; decode("B4G4R4A4", F_(B4G4R4A4_UNORM), &x, 2, 0, 0);
}
static void blocks(void) {
    BYTE b[16]; UINT at; int i;
    if (!decode_open()) return;
    { static const BYTE red[8] = { 0x00, 0xF8, 0x00, 0x00, 0, 0, 0, 0 }, mix[8] = { 0x00, 0xF8, 0x1F, 0x00, 0xAA, 0xAA, 0xAA, 0xAA }, hole[8] = { 0x00, 0x00, 0x00, 0xF8, 0xFF, 0xFF, 0xFF, 0xFF }, half_[8] = { 0x1F, 0x00, 0x00, 0xF8, 0xAA, 0xAA, 0xAA, 0xAA };
      decode("BC1 first endpoint", F_(BC1_UNORM), red, 8, 1, 0); decode("BC1 two thirds", F_(BC1_UNORM), mix, 8, 1, 0); decode("BC1 transparent", F_(BC1_UNORM), hole, 8, 1, 0); decode("BC1 half", F_(BC1_UNORM), half_, 8, 1, 0); decode("BC1 srgb", F_(BC1_UNORM_SRGB), red, 8, 1, 0);
      memset(b, 0x33, 8); memcpy(b + 8, mix, 8); decode("BC2", F_(BC2_UNORM), b, 16, 1, 0); memset(b, 0, 8); b[0] = 51; b[1] = 255; memcpy(b + 8, red, 8); decode("BC3", F_(BC3_UNORM), b, 16, 1, 0); decode("BC4", F_(BC4_UNORM), b, 8, 1, 0); b[0] = 0x81; b[1] = 0x7F; decode("BC4 snorm", F_(BC4_SNORM), b, 8, 1, 0);
      memset(b, 0, 16); b[0] = 255; b[8] = 51; decode("BC5", F_(BC5_UNORM), b, 16, 1, 0); b[0] = 0x7F; b[8] = 0x81; decode("BC5 snorm", F_(BC5_SNORM), b, 16, 1, 0); }
    memset(b, 0, 16); b[0] = 10; b[1] = 60; for (i = 2; i < 8; i++) b[i] = 0xFF; decode("BC4 index 7 is one", F_(BC4_UNORM), b, 8, 1, 0);
    memset(b, 0, 16); at = 0; bits(b, &at, 0x40, 7); bits(b, &at, 127, 7); bits(b, &at, 127, 7); bits(b, &at, 0, 14); bits(b, &at, 25, 7); bits(b, &at, 25, 7); bits(b, &at, 16383, 14); bits(b, &at, 0, 2); // chế độ 6: hai đầu bằng nhau
    decode("BC7 mode 6", F_(BC7_UNORM), b, 16, 1, 0);
    memset(b, 0, 16); at = 0; bits(b, &at, 3, 5); bits(b, &at, 495, 10); bits(b, &at, 0, 10); bits(b, &at, 495, 10); bits(b, &at, 495, 10); bits(b, &at, 0, 10); bits(b, &at, 495, 10); decode("BC6H uf16 mode 11", F_(BC6H_UF16), b, 16, 1, 0);
    memset(b, 0, 16); decode("BC7 reserved mode", F_(BC7_UNORM), b, 16, 1, 0);
}
PROBE_MAIN({ "support", support }, { "store", store }, { "load", load }, { "blocks", blocks })
