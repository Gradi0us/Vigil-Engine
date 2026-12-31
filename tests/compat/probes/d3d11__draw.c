// Vẽ đích nhỏ rồi đọc điểm ảnh: phủ điểm, cắt, trộn, chiều sâu, stencil, chỉ mục, thể hiện, vẽ gián tiếp, nhiều đích, MSAA.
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
#define DEF D3D11_USAGE_DEFAULT
#define VB D3D11_BIND_VERTEX_BUFFER
#define TRI D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST
typedef struct { float x, y, z, r, g, b, a; } Vx;
static ID3D11VertexShader *vs; static ID3D11PixelShader *ps, *red; static ID3D11InputLayout *il; static ID3D11Texture2D *T; static ID3D11RenderTargetView *R;
static int start(void) { // đích 8x8, shader vị trí + màu
    static const D3D11_INPUT_ELEMENT_DESC e[2] = { { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 }, { "COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, D3D11_APPEND_ALIGNED_ELEMENT, D3D11_INPUT_PER_VERTEX_DATA, 0 } };
    if (!dev()) return 0;
    if (!vs) vs = mkvs("struct O{float4 p:SV_Position;float4 c:COLOR;};O vs(float3 p:POSITION,float4 c:COLOR){O o;o.p=float4(p,1);o.c=c;return o;}", "vs", e, 2, &il);
    if (!ps) ps = mkps("float4 ps(float4 p:SV_Position,float4 c:COLOR):SV_Target{return c;}", "ps");
    if (!red) red = mkps("float4 ps():SV_Target{return float4(1,0,0,1);}", "ps");
    REL(R); REL(T); R = target(8, 8, R8, &T);
    if (!vs || !ps || !red || !il || !R) { P_SKIP("shaders"); return 0; }
    CX(IASetInputLayout, il); CX(IASetPrimitiveTopology, TRI); CX(VSSetShader, vs, NULL, 0); CX(PSSetShader, ps, NULL, 0); return 1;
}
static void verts(const Vx *v, UINT n) { UINT st = sizeof(Vx), o = 0; ID3D11Buffer *b = mkbuf(n * st, VB, DEF, 0, 0, 0, v); if (!b) return; CX(IASetVertexBuffers, 0, 1, &b, &st, &o); REL(b); } // ngữ cảnh giữ buffer
static void quad(float x0, float y0, float x1, float y1, float z, float r, float g, float b, float a) { // tọa độ clip, y0 trên
    Vx v[6]; int i; memset(v, 0, sizeof v); for (i = 0; i < 6; i++) { v[i].z = z; v[i].r = r; v[i].g = g; v[i].b = b; v[i].a = a; }
    v[0].x = v[3].x = v[5].x = x0; v[1].x = v[2].x = v[4].x = x1; v[0].y = v[1].y = v[3].y = y0; v[2].y = v[4].y = v[5].y = y1; verts(v, 6); CX(Draw, 6, 0);
}
static void grid(const char *n, ID3D11Texture2D *t) { // điểm nào có màu (kênh đỏ khác 0), mỗi hàng một byte
    BYTE row[8]; UINT x, y; memset(row, 0, 8); for (y = 0; y < 8; y++) for (x = 0; x < 8; x++) { BYTE p[4]; rdtex(t, 0, x, y, p, 4); if (p[0] | p[1] | p[2]) row[y] |= (BYTE)(0x80 >> x); } P_HEX(n, row, 8);
}
static void wipe(void) { static const float z[4] = { 0, 0, 0, 0 }; CX(ClearRenderTargetView, R, z); }
static void coverage(void) {
    static const Vx half_[3] = { { -1, 1, 0, 1, 1, 1, 1 }, { 1, 1, 0, 1, 1, 1, 1 }, { -1, -1, 0, 1, 1, 1, 1 } }, back[3] = { { -1, 1, 0, 1, 1, 1, 1 }, { -1, -1, 0, 1, 1, 1, 1 }, { 1, 1, 0, 1, 1, 1, 1 } }; D3D11_RASTERIZER_DESC d; ID3D11RasterizerState *r = NULL; D3D11_VIEWPORT v; D3D11_RECT q = { 2, 1, 5, 6 }; Vx l[4]; int i;
    if (!start()) return;
    verts(half_, 3); CX(Draw, 3, 0); grid("triangle top left", T); wipe(); verts(back, 3); CX(Draw, 3, 0); grid("back face culled", T);
    memset(&d, 0, sizeof d); d.FillMode = D3D11_FILL_SOLID; d.CullMode = D3D11_CULL_FRONT; d.DepthClipEnable = TRUE; DV(CreateRasterizerState, &d, &r); CX(RSSetState, r); CX(Draw, 3, 0); grid("cull front", T); REL(r); wipe(); d.FrontCounterClockwise = TRUE; DV(CreateRasterizerState, &d, &r); CX(RSSetState, r); CX(Draw, 3, 0); grid("front ccw cull front", T); REL(r);
    wipe(); CX(RSSetState, NULL); quad(-0.5f, 0.5f, 0.5f, -0.5f, 0, 1, 1, 1, 1); grid("quad exact pixels", T); wipe(); quad(-0.625f, 0.625f, 0.375f, -0.375f, 0, 1, 1, 1, 1); grid("quad half pixel rule", T); wipe(); quad(-0.05f, 0.05f, 0.05f, -0.05f, 0, 1, 1, 1, 1); grid("quad between centers", T);
    wipe(); memset(&d, 0, sizeof d); d.FillMode = D3D11_FILL_SOLID; d.CullMode = D3D11_CULL_BACK; d.DepthClipEnable = TRUE; d.ScissorEnable = TRUE; DV(CreateRasterizerState, &d, &r); CX(RSSetState, r); quad(-1, 1, 1, -1, 0, 1, 1, 1, 1); grid("scissor enabled no rect", T); CX(RSSetScissorRects, 1, &q); quad(-1, 1, 1, -1, 0, 1, 1, 1, 1); grid("scissor", T); REL(r); CX(RSSetState, NULL);
    wipe(); memset(&v, 0, sizeof v); v.TopLeftX = 4; v.TopLeftY = 2; v.Width = 3; v.Height = 4; v.MaxDepth = 1; CX(RSSetViewports, 1, &v); quad(-1, 1, 1, -1, 0, 1, 1, 1, 1); grid("viewport offset", T); wipe(); quad(-3, 3, 3, -3, 0, 1, 1, 1, 1); grid("viewport guard clip", T); wipe(); v.TopLeftX = 1.5f; v.TopLeftY = 0; v.Width = 3; CX(RSSetViewports, 1, &v); quad(-1, 1, 1, -1, 0, 1, 1, 1, 1); grid("viewport fraction", T); wipe(); CX(RSSetViewports, 0, NULL); quad(-1, 1, 1, -1, 0, 1, 1, 1, 1); grid("no viewport", T); view(8, 8);
    wipe(); quad(-1, 1, 1, -1, 1.5f, 1, 1, 1, 1); grid("z beyond far clipped", T); wipe(); quad(-1, 1, 1, -1, -0.5f, 1, 1, 1, 1); grid("z before near clipped", T); memset(&d, 0, sizeof d); d.FillMode = D3D11_FILL_SOLID; d.CullMode = D3D11_CULL_NONE; DV(CreateRasterizerState, &d, &r); CX(RSSetState, r); quad(-1, 1, 1, -1, 1.5f, 1, 1, 1, 1); grid("depth clip off", T); REL(r); CX(RSSetState, NULL);
    memset(l, 0, sizeof l); for (i = 0; i < 4; i++) l[i].r = l[i].g = l[i].b = l[i].a = 1; l[0].x = -0.875f; l[0].y = 0.375f; l[1].x = 0.875f; l[1].y = 0.375f; l[2].x = 0.125f; l[2].y = -0.125f; l[3].x = 0.125f; l[3].y = -0.875f;
    wipe(); verts(l, 4); CX(IASetPrimitiveTopology, D3D11_PRIMITIVE_TOPOLOGY_LINELIST); CX(Draw, 4, 0); grid("line list", T); wipe(); CX(IASetPrimitiveTopology, D3D11_PRIMITIVE_TOPOLOGY_POINTLIST); CX(Draw, 4, 0); grid("points", T); wipe(); CX(IASetPrimitiveTopology, D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED); CX(Draw, 4, 0); grid("undefined topology", T); CX(IASetPrimitiveTopology, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP); l[0].x = -1; l[0].y = 1; l[1].x = 1; l[1].y = 1; l[2].x = -1; l[2].y = -1; l[3].x = 1; l[3].y = -1; wipe(); verts(l, 4); CX(Draw, 4, 0); grid("strip of four", T); wipe(); CX(Draw, 4, 1); grid("start vertex past data", T); wipe(); CX(Draw, 0, 0); grid("zero vertices", T);
}
static void indexed(void) {
    static const Vx v[6] = { { -1, 1, 0, 1, 0, 0, 1 }, { 0, 1, 0, 1, 0, 0, 1 }, { -1, 0, 0, 1, 0, 0, 1 }, { 0, 0, 0, 1, 0, 0, 1 }, { 1, 0, 0, 1, 0, 0, 1 }, { 0, -1, 0, 1, 0, 0, 1 } }; static const USHORT s[12] = { 0, 1, 2, 0, 1, 2, 0xFFFF, 3, 4, 5, 9, 9 }; static const UINT w[6] = { 3, 4, 5, 0, 1, 2 }; ID3D11Buffer *a, *b, *arg; UINT ar[10] = { 3, 1, 0, 0, 0, 3, 1, 3, 0, 0 }, dr[4] = { 3, 1, 3, 0 };
    if (!start()) return;
    a = mkbuf(sizeof s, D3D11_BIND_INDEX_BUFFER, DEF, 0, 0, 0, s); b = mkbuf(sizeof w, D3D11_BIND_INDEX_BUFFER, DEF, 0, 0, 0, w); REQ(a); REQ(b); verts(v, 6);
    CX(DrawIndexed, 3, 0, 0); grid("no index buffer", T); wipe(); CX(IASetIndexBuffer, a, DXGI_FORMAT_R16_UINT, 0); CX(DrawIndexed, 3, 0, 0); grid("index 16", T); wipe(); CX(DrawIndexed, 3, 0, 3); grid("base vertex 3", T); wipe(); CX(IASetIndexBuffer, a, DXGI_FORMAT_R16_UINT, 14); CX(DrawIndexed, 3, 0, 0); grid("index offset", T); wipe(); CX(IASetIndexBuffer, a, DXGI_FORMAT_R16_UINT, 0); CX(DrawIndexed, 3, 7, 0); grid("start index", T); wipe(); CX(DrawIndexed, 3, 3, -3); grid("negative base", T); wipe(); CX(IASetIndexBuffer, b, DXGI_FORMAT_R32_UINT, 0); CX(DrawIndexed, 3, 0, 0); grid("index 32", T); wipe(); CX(DrawIndexed, 6, 0, 0); grid("index 32 both", T);
    wipe(); CX(IASetIndexBuffer, a, DXGI_FORMAT_R16_UINT, 0); CX(IASetPrimitiveTopology, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP); CX(DrawIndexed, 7, 3, 0); grid("strip cut", T); wipe(); CX(IASetPrimitiveTopology, TRI); CX(DrawIndexed, 3, 12, 0); grid("index past end reads zero", T);
    arg = mkbuf(sizeof ar, 0, DEF, 0, D3D11_RESOURCE_MISC_DRAWINDIRECT_ARGS, 0, ar); REQ(arg); wipe(); CX(IASetIndexBuffer, b, DXGI_FORMAT_R32_UINT, 0); CX(DrawIndexedInstancedIndirect, arg, 0); grid("indexed indirect", T); wipe(); CX(DrawIndexedInstancedIndirect, arg, 20); grid("indexed indirect offset", T); REL(arg); arg = mkbuf(sizeof dr, 0, DEF, 0, D3D11_RESOURCE_MISC_DRAWINDIRECT_ARGS, 0, dr); REQ(arg); wipe(); CX(DrawInstancedIndirect, arg, 0); grid("indirect", T); REL(arg); REL(a); REL(b);
}
static void instancing(void) {
    static const D3D11_INPUT_ELEMENT_DESC e[3] = { { "P", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 }, { "OFF", 0, DXGI_FORMAT_R32G32_FLOAT, 1, 0, D3D11_INPUT_PER_INSTANCE_DATA, 1 }, { "OFF", 1, DXGI_FORMAT_R32_FLOAT, 2, 0, D3D11_INPUT_PER_INSTANCE_DATA, 2 } };
    static const float p[12] = { 0, 0, 0.25f, 0, 0, -0.25f, 0.25f, 0, 0.25f, -0.25f, 0, -0.25f }, o[8] = { -1, 1, -0.5f, 0.5f, 0, 0, 0.5f, -0.5f }, g[2] = { 0, 0.25f }; ID3D11VertexShader *s; ID3D11InputLayout *l = NULL; ID3D11Buffer *b[3]; UINT st[3] = { 8, 8, 4 }, of[3] = { 0, 0, 0 }; ID3D11VertexShader *k;
    if (!start()) return;
    s = mkvs("float4 vs(float2 p:P,float2 o:OFF0,float y:OFF1):SV_Position{return float4(p+o+float2(y,0),0,1);}", "vs", e, 3, &l); REQ(s); REQ(l); b[0] = mkbuf(sizeof p, VB, DEF, 0, 0, 0, p); b[1] = mkbuf(sizeof o, VB, DEF, 0, 0, 0, o); b[2] = mkbuf(sizeof g, VB, DEF, 0, 0, 0, g); REQ(b[0]); REQ(b[1]); REQ(b[2]);
    CX(IASetInputLayout, l); CX(VSSetShader, s, NULL, 0); CX(PSSetShader, red, NULL, 0); CX(IASetVertexBuffers, 0, 3, b, st, of); CX(DrawInstanced, 6, 4, 0, 0); grid("four instances step 2", T); wipe(); CX(DrawInstanced, 6, 1, 0, 2); grid("start instance 2", T); wipe(); CX(DrawInstanced, 6, 0, 0, 0); grid("zero instances", T); wipe(); st[1] = 0; CX(IASetVertexBuffers, 0, 3, b, st, of); CX(DrawInstanced, 6, 4, 0, 0); grid("stride 0", T); wipe();
    k = mkvs("float4 vs(uint v:SV_VertexID,uint i:SV_InstanceID):SV_Position{float2 u=float2(v&1,v>>1);return float4(-1+u.x*.25+i*.5,1-u.y*.25-i*.25,0,1);}", "vs", NULL, 0, NULL); REQ(k); CX(IASetInputLayout, NULL); CX(VSSetShader, k, NULL, 0); CX(IASetPrimitiveTopology, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP); CX(DrawInstanced, 4, 3, 0, 0); grid("ids", T); wipe(); CX(DrawInstanced, 4, 1, 0, 2); grid("instance id ignores start", T); wipe(); CX(DrawInstanced, 3, 1, 1, 0); grid("vertex id ignores start", T); REL(k); REL(s); REL(l); REL(b[0]); REL(b[1]); REL(b[2]);
}
static void setblend(D3D11_BLEND s, D3D11_BLEND d, D3D11_BLEND_OP op, D3D11_BLEND sa, D3D11_BLEND da, D3D11_BLEND_OP oa, UINT8 mask, const float *f, UINT sm) {
    D3D11_BLEND_DESC b; ID3D11BlendState *q = NULL; memset(&b, 0, sizeof b); b.RenderTarget[0].BlendEnable = TRUE; b.RenderTarget[0].SrcBlend = s; b.RenderTarget[0].DestBlend = d; b.RenderTarget[0].BlendOp = op; b.RenderTarget[0].SrcBlendAlpha = sa; b.RenderTarget[0].DestBlendAlpha = da; b.RenderTarget[0].BlendOpAlpha = oa; b.RenderTarget[0].RenderTargetWriteMask = mask; DV(CreateBlendState, &b, &q); CX(OMSetBlendState, q, f, sm); REL(q);
}
static void blending(void) { // nền (0.2, 0.4, 0.6, 0.8), vẽ (0.6, 0.4, 0.2, 0.4)
    static const float bg[4] = { 0.2f, 0.4f, 0.6f, 0.8f }, bf[4] = { 0.2f, 0.4f, 0.6f, 1 };
#define BLD(n, r, g, b, a, ...) CX(ClearRenderTargetView, R, bg); setblend(__VA_ARGS__); quad(-1, 1, 1, -1, 0, 0.6f, 0.4f, 0.2f, 0.4f); P_NEAR(n, T, 0, 3, 3, r, g, b, a, 2)
#define X_(n) D3D11_BLEND_##n
#define O_(n) D3D11_BLEND_OP_##n
    if (!start()) return;
    BLD("alpha over", 92, 102, 112, 163, X_(SRC_ALPHA), X_(INV_SRC_ALPHA), O_(ADD), X_(ONE), X_(INV_SRC_ALPHA), O_(ADD), 15, NULL, ~0u); BLD("additive", 204, 204, 204, 255, X_(ONE), X_(ONE), O_(ADD), X_(ONE), X_(ONE), O_(ADD), 15, NULL, ~0u); BLD("subtract", 102, 0, 0, 0, X_(ONE), X_(ONE), O_(SUBTRACT), X_(ONE), X_(ONE), O_(SUBTRACT), 15, NULL, ~0u); BLD("rev subtract", 0, 0, 102, 102, X_(ONE), X_(ONE), O_(REV_SUBTRACT), X_(ONE), X_(ONE), O_(REV_SUBTRACT), 15, NULL, ~0u); BLD("min", 51, 102, 51, 102, X_(ZERO), X_(ZERO), O_(MIN), X_(ZERO), X_(ZERO), O_(MIN), 15, NULL, ~0u); BLD("max", 153, 102, 153, 204, X_(ZERO), X_(ZERO), O_(MAX), X_(ZERO), X_(ZERO), O_(MAX), 15, NULL, ~0u);
    BLD("multiply", 31, 41, 31, 82, X_(DEST_COLOR), X_(ZERO), O_(ADD), X_(DEST_ALPHA), X_(ZERO), O_(ADD), 15, NULL, ~0u); BLD("blend factor", 31, 41, 31, 102, X_(BLEND_FACTOR), X_(ZERO), O_(ADD), X_(BLEND_FACTOR), X_(ZERO), O_(ADD), 15, bf, ~0u); BLD("inv blend factor", 41, 61, 61, 0, X_(ZERO), X_(INV_BLEND_FACTOR), O_(ADD), X_(ZERO), X_(INV_BLEND_FACTOR), O_(ADD), 15, bf, ~0u); BLD("alpha saturate", 31, 20, 10, 102, X_(SRC_ALPHA_SAT), X_(ZERO), O_(ADD), X_(ONE), X_(ZERO), O_(ADD), 15, NULL, ~0u); BLD("write mask green alpha", 51, 102, 153, 102, X_(ONE), X_(ZERO), O_(ADD), X_(ONE), X_(ZERO), O_(ADD), 10, NULL, ~0u); BLD("sample mask 0", 51, 102, 153, 204, X_(ONE), X_(ZERO), O_(ADD), X_(ONE), X_(ZERO), O_(ADD), 15, NULL, 0); BLD("inv dest alpha", 31, 20, 10, 20, X_(INV_DEST_ALPHA), X_(ZERO), O_(ADD), X_(INV_DEST_ALPHA), X_(ZERO), O_(ADD), 15, NULL, ~0u);
    { ID3D11PixelShader *two = mkps("struct O{float4 a:SV_Target0;float4 b:SV_Target1;};O ps(){O o;o.a=float4(.2,.2,.2,1);o.b=float4(1,.5,0,1);return o;}", "ps"); REQ(two); CX(PSSetShader, two, NULL, 0); BLD("dual source", 102, 102, 51, 255, X_(ONE), X_(SRC1_COLOR), O_(ADD), X_(ONE), X_(ZERO), O_(ADD), 15, NULL, ~0u); REL(two); }
    { ID3D11Texture2D *t = NULL; ID3D11RenderTargetView *v = target(8, 8, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, &t); static const float w[4] = { 0, 0, 0, 1 }; REQ(v); CX(ClearRenderTargetView, v, w); CX(PSSetShader, ps, NULL, 0); setblend(X_(SRC_ALPHA), X_(INV_SRC_ALPHA), O_(ADD), X_(ONE), X_(ZERO), O_(ADD), 15, NULL, ~0u); quad(-1, 1, 1, -1, 0, 1, 1, 1, 0.5f); P_NEAR("srgb blends linearly", t, 0, 3, 3, 188, 188, 188, 128, 2); REL(v); REL(t); }
    { ID3D11Texture2D *t = NULL; ID3D11RenderTargetView *v = target(8, 8, DXGI_FORMAT_R16G16B16A16_FLOAT, &t); USHORT h[4]; REQ(v); setblend(X_(ONE), X_(ONE), O_(ADD), X_(ONE), X_(ONE), O_(ADD), 15, NULL, ~0u); quad(-1, 1, 1, -1, 0, 1, 2, -4, 0.5f); CX(Draw, 6, 0); rdtex(t, 0, 3, 3, h, 8); P_HEX("float target additive", h, 8); REL(v); REL(t); }
}
static ID3D11Texture2D *Z; static ID3D11DepthStencilView *ZV;
static void zs(BOOL on, D3D11_COMPARISON_FUNC f, BOOL write, const D3D11_DEPTH_STENCILOP_DESC *front, const D3D11_DEPTH_STENCILOP_DESC *back, UINT8 rm, UINT8 wm, UINT ref) {
    D3D11_DEPTH_STENCIL_DESC d; ID3D11DepthStencilState *s = NULL; static const D3D11_DEPTH_STENCILOP_DESC k = { D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_KEEP, D3D11_COMPARISON_ALWAYS };
    memset(&d, 0, sizeof d); d.DepthEnable = on; d.DepthFunc = f; d.DepthWriteMask = write ? D3D11_DEPTH_WRITE_MASK_ALL : D3D11_DEPTH_WRITE_MASK_ZERO; d.StencilEnable = front != NULL; d.StencilReadMask = rm; d.StencilWriteMask = wm; d.FrontFace = front ? *front : k; d.BackFace = back ? *back : k; DV(CreateDepthStencilState, &d, &s); CX(OMSetDepthStencilState, s, ref); REL(s);
}
static int depth_open(DXGI_FORMAT f) { if (!start()) return 0; REL(ZV); REL(Z); Z = mktex(8, 8, 1, 1, f, D3D11_BIND_DEPTH_STENCIL, 0, 1); if (Z) DV(CreateDepthStencilView, RES(Z), NULL, &ZV); if (!ZV) { P_SKIP("depth"); return 0; } CX(OMSetRenderTargets, 1, &R, ZV); return 1; }
static void depthtest(void) {
    static const char *nm[8] = { "never", "less", "equal", "less equal", "greater", "not equal", "greater equal", "always" }; int i; char s[64]; BYTE p[4], bit; float z, q[3] = { 0.25f, 0.5f, 0.75f }; D3D11_RASTERIZER_DESC d; ID3D11RasterizerState *r = NULL; D3D11_VIEWPORT v; ID3D11PixelShader *o;
    if (!depth_open(DXGI_FORMAT_D32_FLOAT)) return;
    for (i = 0; i < 8; i++) { int k; bit = 0; for (k = 0; k < 3; k++) { wipe(); CX(ClearDepthStencilView, ZV, D3D11_CLEAR_DEPTH, 0.5f, 0); zs(TRUE, (D3D11_COMPARISON_FUNC)(i + 1), TRUE, NULL, NULL, 255, 255, 0); quad(-1, 1, 1, -1, q[k], 1, 1, 1, 1); rdtex(T, 0, 3, 3, p, 4); if (p[0]) bit |= (BYTE)(1 << k); } sprintf(s, "func %s", nm[i]); P_NUM(s, bit); }
    CX(ClearDepthStencilView, ZV, D3D11_CLEAR_DEPTH, 1, 0); zs(TRUE, D3D11_COMPARISON_LESS, FALSE, NULL, NULL, 255, 255, 0); quad(-1, 1, 1, -1, 0.25f, 1, 1, 1, 1); rdtex(Z, 0, 3, 3, &z, 4); P_NUM("write mask zero keeps", z == 1); zs(FALSE, D3D11_COMPARISON_LESS, TRUE, NULL, NULL, 255, 255, 0); quad(-1, 1, 1, -1, 0.25f, 1, 1, 1, 1); rdtex(Z, 0, 3, 3, &z, 4); P_NUM("depth disabled does not write", z == 1); CX(OMSetDepthStencilState, NULL, 0); quad(-1, 1, 1, -1, 0.25f, 1, 1, 1, 1); rdtex(Z, 0, 3, 3, &z, 4); P_NUM("default state writes", z == 0.25f); wipe(); quad(-1, 1, 1, -1, 0.25f, 1, 1, 1, 1); rdtex(T, 0, 3, 3, p, 4); P_NUM("default func is less", p[0]);
    memset(&v, 0, sizeof v); v.Width = v.Height = 8; v.MinDepth = 0.5f; v.MaxDepth = 0.75f; CX(RSSetViewports, 1, &v); CX(ClearDepthStencilView, ZV, D3D11_CLEAR_DEPTH, 1, 0); quad(-1, 1, 1, -1, 0.5f, 1, 1, 1, 1); rdtex(Z, 0, 3, 3, &z, 4); P_NUM("viewport depth range", fabsf(z - 0.625f) < 1e-5f); view(8, 8);
    memset(&d, 0, sizeof d); d.FillMode = D3D11_FILL_SOLID; d.CullMode = D3D11_CULL_NONE; DV(CreateRasterizerState, &d, &r); CX(RSSetState, r); zs(TRUE, D3D11_COMPARISON_ALWAYS, TRUE, NULL, NULL, 255, 255, 0); quad(-1, 1, 1, -1, 3, 1, 1, 1, 1); rdtex(Z, 0, 3, 3, &z, 4); P_NUM("no clip clamps depth", z == 1); REL(r); d.DepthClipEnable = TRUE; d.DepthBias = 1 << 20; DV(CreateRasterizerState, &d, &r); CX(RSSetState, r); quad(-1, 1, 1, -1, 0.5f, 1, 1, 1, 1); rdtex(Z, 0, 3, 3, &z, 4); P_NUM("depth bias float x10000", (int)(z * 10000 + 0.5f)); REL(r); d.DepthBiasClamp = 0.01f; DV(CreateRasterizerState, &d, &r); CX(RSSetState, r); quad(-1, 1, 1, -1, 0.5f, 1, 1, 1, 1); rdtex(Z, 0, 3, 3, &z, 4); P_NUM("depth bias clamp x10000", (int)(z * 10000 + 0.5f)); REL(r); d.DepthBias = 0; d.DepthBiasClamp = 0; d.SlopeScaledDepthBias = 2; DV(CreateRasterizerState, &d, &r); CX(RSSetState, r); { Vx t[3] = { { -1, 1, 0, 1, 1, 1, 1 }, { 3, 1, 1, 1, 1, 1, 1 }, { -1, -3, 0, 1, 1, 1, 1 } }; verts(t, 3); CX(Draw, 3, 0); rdtex(Z, 0, 3, 3, &z, 4); P_NUM("slope bias", fabsf(z - (3.5f / 16 + 2.0f / 16)) < 0.002f); } REL(r); CX(RSSetState, NULL);
    o = mkps("float4 ps(float4 p:SV_Position,out float d:SV_Depth):SV_Target{d=p.x/16;return 1;}", "ps"); if (o) { CX(PSSetShader, o, NULL, 0); quad(-1, 1, 1, -1, 0.9f, 1, 1, 1, 1); rdtex(Z, 0, 4, 3, &z, 4); P_NUM("shader depth", z == 4.5f / 16); } REL(o); CX(OMSetRenderTargets, 1, &R, NULL); wipe(); CX(PSSetShader, ps, NULL, 0); zs(TRUE, D3D11_COMPARISON_NEVER, TRUE, NULL, NULL, 255, 255, 0); quad(-1, 1, 1, -1, 0.5f, 1, 1, 1, 1); rdtex(T, 0, 3, 3, p, 4); P_NUM("no depth buffer passes", p[0]);
}
static void stencil(void) {
    static const char *nm[8] = { "keep", "zero", "replace", "incr sat", "decr sat", "invert", "incr", "decr" }; static const UINT init[3] = { 0, 0x0F, 0xFF }; int i, k; UINT x, all; char s[64]; BYTE p[4]; D3D11_DEPTH_STENCILOP_DESC a = { D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_KEEP, D3D11_COMPARISON_ALWAYS }, b;
    if (!depth_open(DXGI_FORMAT_D24_UNORM_S8_UINT)) return;
#define STV(name, dv, sv) CX(ClearDepthStencilView, ZV, 3, dv, sv); quad(-1, 1, 1, -1, 0.5f, 1, 1, 1, 1); rdtex(Z, 0, 3, 3, &x, 4); P_NUM(name, x >> 24)
    for (i = 0; i < 8; i++) { a.StencilPassOp = (D3D11_STENCIL_OP)(i + 1); zs(TRUE, D3D11_COMPARISON_LESS, FALSE, &a, &a, 255, 255, 0x5A); all = 0; for (k = 0; k < 3; k++) { CX(ClearDepthStencilView, ZV, 3, 1, (UINT8)init[k]); quad(-1, 1, 1, -1, 0.5f, 1, 1, 1, 1); rdtex(Z, 0, 3, 3, &x, 4); all = all << 8 | x >> 24; } sprintf(s, "pass op %s", nm[i]); P_NUM(s, all); }
    a.StencilPassOp = D3D11_STENCIL_OP_REPLACE; a.StencilDepthFailOp = D3D11_STENCIL_OP_INVERT; a.StencilFailOp = D3D11_STENCIL_OP_ZERO; zs(TRUE, D3D11_COMPARISON_LESS, FALSE, &a, &a, 255, 255, 0x33); STV("depth fail inverts", 0.25f, 0x0F); a.StencilFunc = D3D11_COMPARISON_EQUAL; zs(TRUE, D3D11_COMPARISON_LESS, FALSE, &a, &a, 255, 255, 0x33); STV("func fail zeroes", 1, 0x0F); zs(TRUE, D3D11_COMPARISON_LESS, FALSE, &a, &a, 0x03, 255, 0x33); STV("read mask passes", 1, 0x0F); zs(TRUE, D3D11_COMPARISON_LESS, FALSE, &a, &a, 0x03, 0xF0, 0x33); STV("write mask keeps low", 1, 0x0F); a.StencilFunc = D3D11_COMPARISON_LESS; zs(TRUE, D3D11_COMPARISON_LESS, FALSE, &a, &a, 255, 255, 0x10); STV("less is ref less than value", 1, 0x20);
    a.StencilFunc = D3D11_COMPARISON_ALWAYS; b = a; b.StencilPassOp = D3D11_STENCIL_OP_INVERT; zs(TRUE, D3D11_COMPARISON_LESS, FALSE, &b, &a, 255, 255, 0x44); STV("front face op used", 1, 0x0F); a.StencilFunc = D3D11_COMPARISON_NEVER; zs(TRUE, D3D11_COMPARISON_LESS, FALSE, &a, &a, 255, 255, 1); wipe(); quad(-1, 1, 1, -1, 0.5f, 1, 1, 1, 1); rdtex(T, 0, 3, 3, p, 4); P_NUM("stencil never rejects", p[0]); a.StencilFunc = D3D11_COMPARISON_ALWAYS; zs(TRUE, D3D11_COMPARISON_LESS, FALSE, &a, &a, 255, 255, 0x1FF); STV("ref above 255", 1, 0);
}
static void targets(void) { // nhiều đích, ma trận đỉnh, đích là một lớp của mảng
    ID3D11Texture2D *t[3] = { NULL, NULL, NULL }; ID3D11RenderTargetView *v[3] = { NULL, NULL, NULL }; ID3D11PixelShader *p; D3D11_BLEND_DESC b; ID3D11BlendState *bs = NULL; int i; UINT u[4]; static const float z[4] = { 0, 0, 0, 0 };
    if (!start()) return;
    t[0] = mktex(8, 8, 1, 1, R8, RT, 0, 1); t[1] = mktex(8, 8, 1, 1, DXGI_FORMAT_R32G32B32A32_UINT, RT, 0, 1); t[2] = mktex(8, 8, 1, 1, DXGI_FORMAT_R8G8B8A8_SNORM, RT, 0, 1); for (i = 0; i < 3; i++) { REQ(t[i]); DV(CreateRenderTargetView, RES(t[i]), NULL, &v[i]); REQ(v[i]); CX(ClearRenderTargetView, v[i], z); }
    p = mkps("struct O{float4 a:SV_Target0;uint4 b:SV_Target1;float4 c:SV_Target2;};O ps(float4 p:SV_Position){O o;o.a=float4(1,0,1,1);o.b=uint4(p.x,p.y,7,0xFFFFFFFF);o.c=float4(-1,1,0,-1);return o;}", "ps"); REQ(p); CX(PSSetShader, p, NULL, 0); CX(OMSetRenderTargets, 3, v, NULL); quad(-1, 1, 1, -1, 0, 1, 1, 1, 1); P_PX("mrt 0", t[0], 0, 2, 5); rdtex(t[1], 0, 2, 5, u, 16); P_NUM("mrt 1 x", u[0]); P_NUM("mrt 1 y", u[1]); P_NUM("mrt 1 w", u[3]); P_PX("mrt 2", t[2], 0, 2, 5);
    for (i = 0; i < 3; i++) CX(ClearRenderTargetView, v[i], z); memset(&b, 0, sizeof b); b.IndependentBlendEnable = TRUE; for (i = 0; i < 8; i++) { b.RenderTarget[i].SrcBlend = b.RenderTarget[i].SrcBlendAlpha = D3D11_BLEND_ONE; b.RenderTarget[i].DestBlend = b.RenderTarget[i].DestBlendAlpha = D3D11_BLEND_ZERO; b.RenderTarget[i].BlendOp = b.RenderTarget[i].BlendOpAlpha = D3D11_BLEND_OP_ADD; } b.RenderTarget[0].RenderTargetWriteMask = 1; b.RenderTarget[2].RenderTargetWriteMask = 8; DV(CreateBlendState, &b, &bs); CX(OMSetBlendState, bs, NULL, ~0u); CX(Draw, 6, 0); P_PX("independent mask 0", t[0], 0, 2, 5); rdtex(t[1], 0, 2, 5, u, 16); P_NUM("independent mask 1", u[2]); P_PX("independent mask 2", t[2], 0, 2, 5); REL(bs); CX(OMSetBlendState, NULL, NULL, ~0u);
    { ID3D11RenderTargetView *g[3]; g[0] = v[0]; g[1] = NULL; g[2] = v[2]; for (i = 0; i < 3; i++) CX(ClearRenderTargetView, v[i], z); CX(OMSetRenderTargets, 3, g, NULL); CX(Draw, 6, 0); P_PX("gap target 0", t[0], 0, 1, 1); P_PX("gap target 2", t[2], 0, 1, 1); CX(PSSetShader, NULL, NULL, 0); CX(ClearRenderTargetView, v[0], z); CX(Draw, 6, 0); P_PX("null pixel shader", t[0], 0, 1, 1); }
    CALL0(C, ClearState); REL(p); for (i = 0; i < 3; i++) { REL(v[i]); REL(t[i]); }
}
static void multisample(void) {
    ID3D11Texture2D *m, *o, *f; ID3D11RenderTargetView *v = NULL; ID3D11ShaderResourceView *s = NULL; ID3D11PixelShader *rd, *id; static const float k[4] = { 0, 0, 1, 1 }; D3D11_BLEND_DESC b; ID3D11BlendState *bs = NULL; static const Vx tri[3] = { { -1, 1, 0, 1, 0, 0, 1 }, { 1, 1, 0, 1, 0, 0, 1 }, { -1, -1, 0, 1, 0, 0, 1 } }; BYTE p[4];
    if (!start()) return;
    m = mktex(8, 8, 1, 1, R8, RT | SR, 0, 4); o = mktex(8, 8, 1, 1, R8, RT, 0, 1); f = mktex(8, 8, 1, 1, R8, RT, 0, 1); REQ(m); REQ(o); REQ(f); DV(CreateRenderTargetView, RES(m), NULL, &v); DV(CreateShaderResourceView, RES(m), NULL, &s); REQ(v); REQ(s);
    CX(ClearRenderTargetView, v, k); CX(ResolveSubresource, RES(o), 0, RES(m), 0, R8); P_PX("resolve of clear", o, 0, 3, 3); CX(OMSetRenderTargets, 1, &v, NULL); verts(tri, 3); CX(Draw, 3, 0); CX(ResolveSubresource, RES(o), 0, RES(m), 0, R8); P_PX("resolve inside", o, 0, 1, 1); P_PX("resolve outside", o, 0, 7, 7); rdtex(o, 0, 3, 4, p, 4); P_NUM("resolve edge is mixed", p[0] > 0 && p[0] < 255 && p[2] > 0 && abs(p[0] + p[2] - 255) <= 1);
    rd = mkps("Texture2DMS<float4> T:register(t0);float4 ps(float4 p:SV_Position):SV_Target{uint w,h,n;T.GetDimensions(w,h,n);float4 a=T.Load(int2(1,1),3);return float4(a.r,w/255.0,h/255.0,n/255.0);}", "ps"); REQ(rd); CX(OMSetRenderTargets, 1, &R, NULL); CX(PSSetShaderResources, 0, 1, &s); full(rd); P_PX("load sample and dimensions", T, 0, 2, 2); REL(rd);
    CALL0(C, ClearState); start(); CX(OMSetRenderTargets, 1, &v, NULL); id = mkps("float4 ps(uint i:SV_SampleIndex):SV_Target{return i==2?float4(1,1,1,1):float4(0,0,0,0);}", "ps"); REQ(id); full(id); CX(ResolveSubresource, RES(o), 0, RES(m), 0, R8); P_NEAR("one sample of four", o, 0, 3, 3, 64, 64, 64, 64, 1); REL(id); id = mkps("float4 ps(out uint c:SV_Coverage):SV_Target{c=7;return 1;}", "ps"); REQ(id); CX(ClearRenderTargetView, v, k); full(id); CX(ResolveSubresource, RES(o), 0, RES(m), 0, R8); P_NEAR("coverage output 3 of 4", o, 0, 3, 3, 191, 191, 255, 255, 1); REL(id); CX(ClearRenderTargetView, v, k); CX(OMSetBlendState, NULL, NULL, 1); full(red); CX(ResolveSubresource, RES(o), 0, RES(m), 0, R8); P_NEAR("sample mask 1 of 4", o, 0, 3, 3, 64, 0, 191, 255, 1);
    memset(&b, 0, sizeof b); b.AlphaToCoverageEnable = TRUE; b.RenderTarget[0].SrcBlend = b.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE; b.RenderTarget[0].DestBlend = b.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ZERO; b.RenderTarget[0].BlendOp = b.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD; b.RenderTarget[0].RenderTargetWriteMask = 15; DV(CreateBlendState, &b, &bs); CX(OMSetBlendState, bs, NULL, ~0u); id = mkps("float4 ps():SV_Target{return float4(1,1,1,0);}", "ps"); REQ(id); CX(ClearRenderTargetView, v, k); full(id); CX(ResolveSubresource, RES(o), 0, RES(m), 0, R8); P_PX("alpha to coverage 0", o, 0, 3, 3); full(red); CX(ResolveSubresource, RES(o), 0, RES(m), 0, R8); P_PX("alpha to coverage 1", o, 0, 3, 3); REL(id); REL(bs);
    CX(ResolveSubresource, RES(f), 0, RES(o), 0, R8); CALL0(C, ClearState); REL(v); REL(s); REL(m); REL(o); REL(f);
}
PROBE_MAIN({ "coverage", coverage }, { "indexed", indexed }, { "instancing", instancing }, { "blending", blending }, { "depthtest", depthtest }, { "stencil", stencil }, { "targets", targets }, { "multisample", multisample })
