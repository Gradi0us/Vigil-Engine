// Các tầng shader: hình học, ghi ra luồng (stream output), DrawAuto, lát mảnh, giá trị hệ thống, định dạng đỉnh.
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
#define RT D3D11_BIND_RENDER_TARGET
#define DEF D3D11_USAGE_DEFAULT
#define VB D3D11_BIND_VERTEX_BUFFER
#define SOB D3D11_BIND_STREAM_OUTPUT
static ID3D11GeometryShader *mkgs(const char *src) { ID3D11GeometryShader *s = NULL; ID3D10Blob *b = comp(src, "gs", "gs_5_0"); if (b) DV(CreateGeometryShader, BP(b), BN(b), NULL, &s); REL(b); return s; }
static ID3D11GeometryShader *mkso(const char *src, const char *entry, const char *target_, const D3D11_SO_DECLARATION_ENTRY *d, UINT n, const UINT *st, UINT ns, UINT raster) { ID3D11GeometryShader *s = NULL; ID3D10Blob *b = comp(src, entry, target_); if (b) DV(CreateGeometryShaderWithStreamOutput, BP(b), BN(b), d, n, st, ns, raster, NULL, &s); REL(b); return s; }
static void grid(const char *n, ID3D11Texture2D *t, UINT sub) { BYTE row[8]; UINT x, y; memset(row, 0, 8); for (y = 0; y < 8; y++) for (x = 0; x < 8; x++) { BYTE p[4]; rdtex(t, sub, x, y, p, 4); if (p[0] | p[1] | p[2]) row[y] |= (BYTE)(0x80 >> x); } P_HEX(n, row, 8); }
static void floats(const char *n, const float *f, int k) { int i; printf("%s :", n); for (i = 0; i < k; i++) printf(" %.3f", fabsf(f[i]) < 0.0005f ? 0.0f : f[i]); printf("\n"); }
static ID3D11PixelShader *white(void) { static ID3D11PixelShader *p; if (!p) p = mkps("float4 ps():SV_Target{return 1;}", "ps"); return p; }
#define VID "struct V{float4 p:SV_Position;float4 c:COLOR;uint i:ID;};\n"
#define VSV VID "V vs(uint i:SV_VertexID){V o;o.p=float4(-0.75+0.5*i,0.75-0.5*i,0.5,1);o.c=float4(i,i*2,i*3,1);o.i=i;return o;}\n"
static void geometry(void) {
    ID3D11Texture2D *t = NULL, *a; ID3D11RenderTargetView *r, *ar = NULL; ID3D11VertexShader *v; ID3D11GeometryShader *g; ID3D11PixelShader *p; D3D11_VIEWPORT two[2]; UINT x;
    if (!dev()) return;
    r = target(8, 8, R8, &t); REQ(r); v = mkvs(VSV, "vs", NULL, 0, NULL); REQ(v); REQ(white()); CX(VSSetShader, v, NULL, 0); CX(PSSetShader, white(), NULL, 0); CX(IASetPrimitiveTopology, D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);
    g = mkgs(VID "[maxvertexcount(4)]void gs(point V i[1],inout TriangleStream<V> s){for(int k=0;k<4;k++){V o=i[0];o.p.xy+=float2(k&1,-(k>>1))*0.25;s.Append(o);}}"); REQ(g); CX(GSSetShader, g, NULL, 0); CX(Draw, 4, 0); grid("points to quads", t, 0); REL(g);
    { static const float z[4] = { 0, 0, 0, 0 }; CX(ClearRenderTargetView, r, z); } g = mkgs(VID "[maxvertexcount(8)]void gs(point V i[1],uint id:SV_PrimitiveID,inout TriangleStream<V> s){for(int j=0;j<2;j++){for(int k=0;k<3;k++){V o=i[0];o.p=float4(-1+j+(k==1),1-(k==2)-id,0,1);s.Append(o);}s.RestartStrip();}}"); REQ(g); CX(GSSetShader, g, NULL, 0); CX(Draw, 2, 0); grid("restart strip and primitive id", t, 0); REL(g);
    { static const float z[4] = { 0, 0, 0, 0 }; CX(ClearRenderTargetView, r, z); } g = mkgs(VID "[instance(3)][maxvertexcount(3)]void gs(point V i[1],uint n:SV_GSInstanceID,inout TriangleStream<V> s){for(int k=0;k<3;k++){V o=i[0];o.p=float4(-1+0.5*n+(k==1)*0.5,1-0.5*n-(k==2)*0.5,0,1);s.Append(o);}}"); REQ(g); CX(GSSetShader, g, NULL, 0); CX(Draw, 1, 0); grid("gs instances", t, 0); REL(g);
    { static const float z[4] = { 0, 0, 0, 0 }; CX(ClearRenderTargetView, r, z); } g = mkgs(VID "[maxvertexcount(2)]void gs(lineadj V i[4],inout LineStream<V> s){V o=i[0];o.p=float4(-1,1-(0.25*i[3].i+0.125),0,1);s.Append(o);o.p.x=1;s.Append(o);}"); if (g) { CX(IASetPrimitiveTopology, D3D11_PRIMITIVE_TOPOLOGY_LINELIST_ADJ); CX(GSSetShader, g, NULL, 0); CX(Draw, 4, 0); grid("line adjacency", t, 0); } else P_SKIP("line adjacency"); REL(g);
    a = mktex(8, 8, 1, 3, R8, RT, 0, 1); REQ(a); DV(CreateRenderTargetView, RES(a), NULL, &ar); REQ(ar); { static const float z[4] = { 0, 0, 0, 0 }; CX(ClearRenderTargetView, ar, z); } CX(OMSetRenderTargets, 1, &ar, NULL); memset(two, 0, sizeof two); two[0].Width = two[0].Height = 8; two[0].MaxDepth = 1; two[1] = two[0]; two[1].TopLeftX = 4; two[1].Width = 4; CX(RSSetViewports, 2, two); CX(IASetPrimitiveTopology, D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);
    g = mkgs(VID "struct G{float4 p:SV_Position;uint l:SV_RenderTargetArrayIndex;uint w:SV_ViewportArrayIndex;};[maxvertexcount(3)]void gs(point V i[1],inout TriangleStream<G> s){for(int k=0;k<3;k++){G o;o.p=float4(k==1?3:-1,k==2?-3:1,0,1);o.l=i[0].i;o.w=i[0].i&1;s.Append(o);}}"); REQ(g); CX(GSSetShader, g, NULL, 0); CX(Draw, 2, 0); grid("layer 0", a, 0); grid("layer 1 viewport 1", a, 1); grid("layer 2 untouched", a, 2); REL(g); REL(ar); REL(a);
    CALL0(C, ClearState); CX(OMSetRenderTargets, 1, &r, NULL); view(8, 8); CX(VSSetShader, v, NULL, 0); CX(IASetPrimitiveTopology, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    p = mkps("float4 ps(float4 p:SV_Position,uint i:SV_PrimitiveID,bool f:SV_IsFrontFace):SV_Target{return float4(i/255.0,f,p.w,1);}", "ps"); { ID3D11VertexShader *w = mkvs("float4 vs(uint i:SV_VertexID):SV_Position{uint k=i%3;return float4(k==1?3:-1,k==2?-3:1,0,1);}", "vs", NULL, 0, NULL); if (p && w) { CX(VSSetShader, w, NULL, 0); CX(PSSetShader, p, NULL, 0); CX(Draw, 9, 0); P_PX("primitive id and front face", t, 0, 3, 3); } REL(w); } REL(p); (void)x;
    REL(v); REL(r); REL(t);
}
static void interp(void) { // cách nội suy, đầu vào lệch kiểu, clip và cull distance
    ID3D11Texture2D *t = NULL; ID3D11RenderTargetView *r; ID3D11VertexShader *v; ID3D11PixelShader *p; static const float z[4] = { 0, 0, 0, 0 };
#define IV(q) "struct V{float4 p:SV_Position;" q " float2 c:C;};"
#define IVS "V vs(uint i:SV_VertexID){V o;float w=i==1?4:1;o.p=float4(i==1?3:-1,i==2?-3:1,0,1)*w;o.c=float2(i==1?2:0,i==2?2:0);return o;}float4 ps(V v):SV_Target{return float4(v.c,0,1);}"
    if (!dev()) return;
    r = target(8, 8, R8, &t); REQ(r); CX(IASetPrimitiveTopology, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
#define IP(n, q, R_, G_) v = mkvs(IV(q) IVS, "vs", NULL, 0, NULL); p = mkps(IV(q) IVS, "ps"); if (v && p) { CX(ClearRenderTargetView, r, z); CX(VSSetShader, v, NULL, 0); CX(PSSetShader, p, NULL, 0); CX(Draw, 3, 0); P_NEAR(n, t, 0, 3, 3, R_, G_, 0, 255, 2); } else P_SKIP(n); REL(v); REL(p)
    IP("perspective", "linear", 33, 134); IP("no perspective", "noperspective", 112, 112); IP("flat uses first vertex", "nointerpolation", 0, 0); IP("centroid", "centroid", 33, 134);
#define CLP(n, sem) v = mkvs("struct V{float4 p:SV_Position;float d:" sem ";};V vs(uint i:SV_VertexID){V o;o.p=float4(i==1?3:-1,i==2?-3:1,0,1);o.d=i==1?3:-1;return o;}", "vs", NULL, 0, NULL); if (v) { CX(ClearRenderTargetView, r, z); CX(VSSetShader, v, NULL, 0); CX(PSSetShader, white(), NULL, 0); CX(Draw, 3, 0); grid(n, t, 0); } else P_SKIP(n); REL(v)
    CLP("clip distance", "SV_ClipDistance"); CLP("cull distance partial", "SV_CullDistance"); v = mkvs("struct V{float4 p:SV_Position;float d:SV_CullDistance;};V vs(uint i:SV_VertexID){V o;o.p=float4(i==1?3:-1,i==2?-3:1,0,1);o.d=-1;return o;}", "vs", NULL, 0, NULL); if (v) { CX(ClearRenderTargetView, r, z); CX(VSSetShader, v, NULL, 0); CX(Draw, 3, 0); grid("cull distance all", t, 0); } REL(v); REL(r); REL(t);
}
static void stream(void) {
    static const D3D11_SO_DECLARATION_ENTRY d[2] = { { 0, "SV_Position", 0, 0, 4, 0 }, { 0, "COLOR", 0, 1, 2, 0 } }, dg[3] = { { 0, "COLOR", 0, 0, 4, 0 }, { 0, NULL, 0, 0, 2, 0 }, { 0, "ID", 0, 0, 1, 1 } }; UINT st[2] = { 24, 4 }, o[2] = { 0, 0 }, u[8]; float f[32]; ID3D11VertexShader *v; ID3D11GeometryShader *g; ID3D11Buffer *b[2]; D3D11_QUERY_DESC q; ID3D11Query *s = NULL, *ov = NULL; D3D11_QUERY_DATA_SO_STATISTICS ss; BOOL over = 9; int i;
    if (!dev()) return;
    v = mkvs(VSV, "vs", NULL, 0, NULL); REQ(v); g = mkso(VSV, "vs", "vs_5_0", d, 2, st, 1, D3D11_SO_NO_RASTERIZED_STREAM); P_NUM("so from vertex shader", g != NULL); REQ(g); b[0] = mkbuf(96, SOB | VB, DEF, 0, 0, 0, NULL); b[1] = mkbuf(64, SOB, DEF, 0, 0, 0, NULL); REQ(b[0]); REQ(b[1]);
    memset(&q, 0, sizeof q); q.Query = D3D11_QUERY_SO_STATISTICS; DV(CreateQuery, &q, &s); q.Query = D3D11_QUERY_SO_OVERFLOW_PREDICATE; DV(CreateQuery, &q, &ov); REQ(s); REQ(ov);
    CX(VSSetShader, v, NULL, 0); CX(GSSetShader, g, NULL, 0); CX(IASetPrimitiveTopology, D3D11_PRIMITIVE_TOPOLOGY_POINTLIST); CX(SOSetTargets, 1, b, o); CX(Begin, (ID3D11Asynchronous *)s); CX(Begin, (ID3D11Asynchronous *)ov); CX(Draw, 6, 0); CX(End, (ID3D11Asynchronous *)s); CX(End, (ID3D11Asynchronous *)ov);
    for (i = 0; i < 2000 && CX(GetData, (ID3D11Asynchronous *)s, &ss, sizeof ss, 0) == S_FALSE; i++) Sleep(1); P_NUM("primitives written", (long long)ss.NumPrimitivesWritten); P_NUM("primitives needed", (long long)ss.PrimitivesStorageNeeded); for (i = 0; i < 2000 && CX(GetData, (ID3D11Asynchronous *)ov, &over, sizeof over, 0) == S_FALSE; i++) Sleep(1); P_NUM("overflow", over); REL(s); REL(ov); rdbuf(b[0], f, 96); floats("vertex 0", f, 6); floats("vertex 3", f + 18, 6); REL(g);
    { ID3D11Buffer *none = NULL; ID3D11Texture2D *t = NULL; ID3D11RenderTargetView *r = target(8, 8, R8, &t); UINT stv = 24, z = 0; static const D3D11_INPUT_ELEMENT_DESC e[1] = { { "P", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 } }; ID3D11InputLayout *il = NULL; ID3D11VertexShader *w = mkvs("float4 vs(float4 p:P):SV_Position{return p;}", "vs", e, 1, &il); CX(SOSetTargets, 1, &none, &z); CX(GSSetShader, NULL, NULL, 0); if (w && il && r) { CX(IASetVertexBuffers, 0, 1, b, &stv, &z); CX(IASetInputLayout, il); CX(VSSetShader, w, NULL, 0); CX(PSSetShader, white(), NULL, 0); CALL0(C, DrawAuto); grid("DrawAuto", t, 0); } REL(w); REL(il); REL(r); REL(t); }
    CALL0(C, ClearState); st[0] = 24; st[1] = 4; g = mkso(VID "[maxvertexcount(2)]void gs(point V i[1],inout PointStream<V> s){V o=i[0];s.Append(o);o.c+=100;o.i+=50;s.Append(o);}", "gs", "gs_5_0", dg, 3, st, 2, D3D11_SO_NO_RASTERIZED_STREAM); P_NUM("so from geometry shader", g != NULL); if (g) { static const UINT zero[4] = { 0, 0, 0, 0 }; BYTE fill[96]; (void)zero; memset(fill, 0, 96); CX(UpdateSubresource, RES(b[0]), 0, NULL, fill, 0, 0); CX(VSSetShader, v, NULL, 0); CX(GSSetShader, g, NULL, 0); CX(IASetPrimitiveTopology, D3D11_PRIMITIVE_TOPOLOGY_POINTLIST); CX(SOSetTargets, 2, b, o); CX(Draw, 2, 0); rdbuf(b[0], f, 96); floats("gap skipped 1", f + 6, 6); rdbuf(b[1], u, 16); P_NUM("second buffer 1", u[1]); P_NUM("second buffer 2", u[2]); o[0] = (UINT)-1; o[1] = 0; CX(SOSetTargets, 2, b, o); CX(Draw, 1, 1); rdbuf(b[0], f, 96); REL(g); } o[0] = 0;
    { ID3D11GeometryShader *x = NULL; ID3D10Blob *c = comp(VSV, "vs", "vs_5_0"); D3D11_SO_DECLARATION_ENTRY bad = { 0, "NOPE", 0, 0, 4, 0 }; REQ(c);
#define SOE(n, ent, cnt, str, ns) x = NULL; P_HR(n, DV(CreateGeometryShaderWithStreamOutput, BP(c), BN(c), ent, cnt, str, ns, 0, NULL, &x)); REL(x)
      SOE("unknown semantic", &bad, 1, st, 1); bad = d[0]; bad.ComponentCount = 5; SOE("five components", &bad, 1, st, 1); bad = d[0]; bad.OutputSlot = 4; SOE("slot 4", &bad, 1, st, 1); bad = d[0]; bad.StartComponent = 2; SOE("start 2 count 4", &bad, 1, st, 1); bad = d[0]; bad.Stream = 1; SOE("stream 1 from vs", &bad, 1, st, 1); st[0] = 10; SOE("stride 10", d, 2, st, 1); st[0] = 8; SOE("stride too small", d, 2, st, 1); st[0] = 24; SOE("no entries", NULL, 0, NULL, 0); SOE("null entries", NULL, 2, st, 1); REL(c); }
    REL(v); REL(b[0]); REL(b[1]);
}
static void fetch(void) { // giải mã định dạng đỉnh, ghi ra luồng để đọc
    static const struct { const char *n; DXGI_FORMAT f; UINT b[4]; } t[] = {
        { "RGBA32_FLOAT", DXGI_FORMAT_R32G32B32A32_FLOAT, { 0x3F800000, 0xC0000000, 0x3E800000, 0x44800000 } }, { "RGB32_FLOAT", DXGI_FORMAT_R32G32B32_FLOAT, { 0x3F800000, 0xC0000000, 0x3E800000, 0x44800000 } }, { "RG32_FLOAT", DXGI_FORMAT_R32G32_FLOAT, { 0x3F800000, 0xC0000000, 0, 0 } }, { "R32_FLOAT", DXGI_FORMAT_R32_FLOAT, { 0x3F000000, 0, 0, 0 } }, { "RGBA16_FLOAT", DXGI_FORMAT_R16G16B16A16_FLOAT, { 0xC0003C00, 0x64003400, 0, 0 } }, { "RG16_FLOAT", DXGI_FORMAT_R16G16_FLOAT, { 0xC0003C00, 0, 0, 0 } }, { "RGBA16_SNORM", DXGI_FORMAT_R16G16B16A16_SNORM, { 0x80007FFF, 0x00008001, 0, 0 } }, { "RG16_UNORM", DXGI_FORMAT_R16G16_UNORM, { 0x3333FFFF, 0, 0, 0 } }, { "RG16_SNORM", DXGI_FORMAT_R16G16_SNORM, { 0x80007FFF, 0, 0, 0 } },
        { "RGBA8_UNORM", DXGI_FORMAT_R8G8B8A8_UNORM, { 0x993300FF, 0, 0, 0 } }, { "BGRA8_UNORM", DXGI_FORMAT_B8G8R8A8_UNORM, { 0x993300FF, 0, 0, 0 } }, { "RGBA8_SNORM", DXGI_FORMAT_R8G8B8A8_SNORM, { 0x007F8180, 0, 0, 0 } }, { "RGB10A2_UNORM", DXGI_FORMAT_R10G10B10A2_UNORM, { 1023u | 205u << 20 | 2u << 30, 0, 0, 0 } }, { "RG11B10_FLOAT", DXGI_FORMAT_R11G11B10_FLOAT, { 0x3C0u | 0x340u << 11 | 0x1E0u << 22, 0, 0, 0 } }, { "RG8_UNORM", DXGI_FORMAT_R8G8_UNORM, { 0x33FF, 0, 0, 0 } }, { "R16_FLOAT", DXGI_FORMAT_R16_FLOAT, { 0x3400, 0, 0, 0 } }, { "R8_UNORM", DXGI_FORMAT_R8_UNORM, { 0x33, 0, 0, 0 } } };
    static const D3D11_SO_DECLARATION_ENTRY d[1] = { { 0, "R", 0, 0, 4, 0 } }; static const char *src = "struct V{float4 r:R;};V vs(float4 a:A){V o;o.r=a;return o;}"; UINT st = 16, z = 0; size_t i; ID3D11Buffer *o; ID3D11GeometryShader *g; float f[4];
    if (!dev()) return;
    g = mkso(src, "vs", "vs_5_0", d, 1, &st, 1, D3D11_SO_NO_RASTERIZED_STREAM); o = mkbuf(16, SOB, DEF, 0, 0, 0, NULL); REQ(g); REQ(o);
    for (i = 0; i < sizeof t / sizeof *t; i++) { D3D11_INPUT_ELEMENT_DESC e; ID3D11InputLayout *il = NULL; ID3D11VertexShader *v; ID3D11Buffer *b = mkbuf(16, VB, DEF, 0, 0, 0, t[i].b); memset(&e, 0, sizeof e); e.SemanticName = "A"; e.Format = t[i].f; v = mkvs(src, "vs", &e, 1, &il); if (!v || !il || !b) { P_SKIP(t[i].n); REL(v); REL(il); REL(b); continue; } CX(IASetInputLayout, il); CX(IASetVertexBuffers, 0, 1, &b, &st, &z); CX(IASetPrimitiveTopology, D3D11_PRIMITIVE_TOPOLOGY_POINTLIST); CX(VSSetShader, v, NULL, 0); CX(GSSetShader, g, NULL, 0); CX(SOSetTargets, 1, &o, &z); CX(Draw, 1, 0); rdbuf(o, f, 16); floats(t[i].n, f, 4); REL(v); REL(il); REL(b); }
    REL(g); { static const UINT s16[2] = { 0xFFFE0003, 0x7FFF8000 }; static const char *si = "struct V{int4 r:R;};V vs(int4 a:A){V o;o.r=a;return o;}"; D3D11_INPUT_ELEMENT_DESC e; ID3D11InputLayout *il = NULL; ID3D11VertexShader *v; ID3D11Buffer *b = mkbuf(8, VB, DEF, 0, 0, 0, s16); int q[4]; memset(&e, 0, sizeof e); e.SemanticName = "A"; e.Format = DXGI_FORMAT_R16G16B16A16_SINT; v = mkvs(si, "vs", &e, 1, &il); g = mkso(si, "vs", "vs_5_0", d, 1, &st, 1, D3D11_SO_NO_RASTERIZED_STREAM); if (v && il && b && g) { CX(IASetInputLayout, il); CX(IASetVertexBuffers, 0, 1, &b, &st, &z); CX(VSSetShader, v, NULL, 0); CX(GSSetShader, g, NULL, 0); CX(SOSetTargets, 1, &o, &z); CX(Draw, 1, 0); rdbuf(o, q, 16); P_NUM("RGBA16_SINT x", q[0]); P_NUM("RGBA16_SINT y", q[1]); P_NUM("RGBA16_SINT z", q[2]); P_NUM("RGBA16_SINT w", q[3]); } REL(v); REL(il); REL(b); REL(g); } CALL0(C, ClearState); REL(o);
}
static void layout(void) { // luật của CreateInputLayout
    static const char *src = "float4 vs(float3 p:POSITION,float2 t:TEXCOORD1,uint i:SV_VertexID):SV_Position{return float4(p,t.x+i);}"; ID3D10Blob *b; D3D11_INPUT_ELEMENT_DESC e[3]; ID3D11InputLayout *l; ID3D11VertexShader *v = NULL; ID3D11PixelShader *p = NULL;
    if (!dev()) return;
    b = comp(src, "vs", "vs_5_0"); REQ(b);
#define LAY(n, count, change) memset(e, 0, sizeof e); e[0].SemanticName = "POSITION"; e[0].Format = DXGI_FORMAT_R32G32B32_FLOAT; e[1].SemanticName = "TEXCOORD"; e[1].SemanticIndex = 1; e[1].Format = DXGI_FORMAT_R32G32_FLOAT; e[1].AlignedByteOffset = D3D11_APPEND_ALIGNED_ELEMENT; e[2].SemanticName = "EXTRA"; e[2].Format = DXGI_FORMAT_R32_FLOAT; e[2].AlignedByteOffset = 20; change; l = NULL; P_HR(n, DV(CreateInputLayout, e, count, BP(b), BN(b), &l)); REL(l)
    LAY("exact", 2, (void)0); LAY("extra element", 3, (void)0); LAY("missing element", 1, (void)0); LAY("lower case name", 2, e[0].SemanticName = "position"); LAY("wrong index", 2, e[1].SemanticIndex = 0); LAY("int for float", 2, e[0].Format = DXGI_FORMAT_R32G32B32_SINT); LAY("fewer components", 2, e[0].Format = DXGI_FORMAT_R32_FLOAT); LAY("more components", 2, e[0].Format = DXGI_FORMAT_R32G32B32A32_FLOAT); LAY("format unknown", 2, e[0].Format = DXGI_FORMAT_UNKNOWN); LAY("format bc1", 2, e[0].Format = DXGI_FORMAT_BC1_UNORM); LAY("format depth", 2, e[0].Format = DXGI_FORMAT_D32_FLOAT); LAY("slot 32", 2, e[0].InputSlot = 32); LAY("offset unaligned", 2, e[1].AlignedByteOffset = 13); LAY("offsets overlap", 2, e[1].AlignedByteOffset = 4); LAY("step rate on vertex data", 2, e[0].InstanceDataStepRate = 1); LAY("instance step 0", 2, (e[1].InputSlot = 1, e[1].AlignedByteOffset = 0, e[1].InputSlotClass = D3D11_INPUT_PER_INSTANCE_DATA)); LAY("mixed class in slot", 2, (e[1].InputSlotClass = D3D11_INPUT_PER_INSTANCE_DATA, e[1].InstanceDataStepRate = 1)); LAY("class 5", 2, e[0].InputSlotClass = (D3D11_INPUT_CLASSIFICATION)5); LAY("duplicate semantic", 3, (e[2].SemanticName = "POSITION", e[2].SemanticIndex = 0));
    LAY("exact again", 2, (void)0); l = NULL; P_HR("zero elements", DV(CreateInputLayout, e, 0, BP(b), BN(b), &l)); REL(l); P_HR("null bytecode", DV(CreateInputLayout, e, 2, NULL, 0, &l)); REL(l); P_HR("null out", DV(CreateInputLayout, e, 2, BP(b), BN(b), NULL));
    { BYTE *c = (BYTE *)malloc(BN(b)); REQ(c); memcpy(c, BP(b), BN(b)); P_HR("vs as ps", DV(CreatePixelShader, c, BN(b), NULL, &p)); REL(p); c[BN(b) - 5] ^= 1; P_HR("corrupted body", DV(CreateVertexShader, c, BN(b), NULL, &v)); REL(v); memcpy(c, BP(b), BN(b)); c[0] = 'X'; P_HR("bad magic", DV(CreateVertexShader, c, BN(b), NULL, &v)); REL(v); memcpy(c, BP(b), BN(b)); P_HR("short size", DV(CreateVertexShader, c, BN(b) - 8, NULL, &v)); REL(v); P_HR("null out shader", DV(CreateVertexShader, c, BN(b), NULL, NULL)); P_HR("null shader", DV(CreateVertexShader, NULL, 0, NULL, &v)); REL(v); free(c); } REL(b);
}
static void tess(void) {
    static const char *common = "struct V{float4 p:POS;};V vs(uint i:SV_VertexID){V o;o.p=float4((i&1)?0.75:-0.75,(i>>1)?-0.75:0.75,0,1);return o;}\n"
        "struct C{float e[4]:SV_TessFactor;float i[2]:SV_InsideTessFactor;};cbuffer B:register(b0){float F;};C pc(InputPatch<V,4> p,uint id:SV_PrimitiveID){C o;for(int k=0;k<4;k++)o.e[k]=F;o.i[0]=o.i[1]=F;return o;}\n"
        "[domain(\"quad\")][partitioning(PART)][outputtopology(\"triangle_cw\")][outputcontrolpoints(4)][patchconstantfunc(\"pc\")]V hs(InputPatch<V,4> p,uint i:SV_OutputControlPointID){return p[i];}\n"
        "struct D{float4 p:SV_Position;float2 u:U;};[domain(\"quad\")]D ds(C c,float2 u:SV_DomainLocation,const OutputPatch<V,4> p){D o;o.p=lerp(lerp(p[0].p,p[1].p,u.x),lerp(p[2].p,p[3].p,u.x),u.y);o.u=u;return o;}\n";
    static const char *part[4] = { "\"integer\"", "\"fractional_odd\"", "\"fractional_even\"", "\"pow2\"" }; static const D3D11_SO_DECLARATION_ENTRY so[1] = { { 0, "U", 0, 0, 2, 0 } }; UINT st = 8, z = 0; ID3D11Texture2D *t = NULL; ID3D11RenderTargetView *r; ID3D11VertexShader *v; ID3D11Buffer *cb, *b; int i, k; D3D11_QUERY_DESC q; static const float black[4] = { 0, 0, 0, 0 };
    if (!dev()) return;
    v = mkvs(common, "vs", NULL, 0, NULL); if (!v) { char s[4096]; sprintf(s, "#define PART \"integer\"\n%s", common); v = mkvs(s, "vs", NULL, 0, NULL); } cb = mkbuf(16, D3D11_BIND_CONSTANT_BUFFER, DEF, 0, 0, 0, NULL); b = mkbuf(8 * 3 * 2 * 64, SOB, DEF, 0, 0, 0, NULL); REQ(v); REQ(cb); REQ(b);
    for (i = 0; i < 4; i++) {
        char s[4096], n[80]; ID3D10Blob *h, *d; ID3D11HullShader *hs = NULL; ID3D11DomainShader *ds = NULL; ID3D11GeometryShader *g; static const float f[4] = { 1, 2.5f, 4, 0 };
        sprintf(s, "#define PART %s\n%s", part[i], common); h = comp(s, "hs", "hs_5_0"); d = comp(s, "ds", "ds_5_0"); if (h) DV(CreateHullShader, BP(h), BN(h), NULL, &hs); if (d) DV(CreateDomainShader, BP(d), BN(d), NULL, &ds); g = mkso(s, "ds", "ds_5_0", so, 1, &st, 1, D3D11_SO_NO_RASTERIZED_STREAM); REL(h); REL(d); sprintf(n, "%s shaders", part[i]); P_NUM(n, hs && ds && g); if (!hs || !ds || !g) { REL(hs); REL(ds); REL(g); continue; }
        for (k = 0; k < 4; k++) { ID3D11Query *y = NULL; D3D11_QUERY_DATA_SO_STATISTICS ss; float c[4] = { 0, 0, 0, 0 }; int w; memset(&ss, 0, sizeof ss); c[0] = f[k]; CALL0(C, ClearState); CX(UpdateSubresource, RES(cb), 0, NULL, c, 0, 0); CX(VSSetShader, v, NULL, 0); CX(HSSetShader, hs, NULL, 0); CX(DSSetShader, ds, NULL, 0); CX(GSSetShader, g, NULL, 0); CX(HSSetConstantBuffers, 0, 1, &cb); CX(IASetPrimitiveTopology, D3D11_PRIMITIVE_TOPOLOGY_4_CONTROL_POINT_PATCHLIST); CX(SOSetTargets, 1, &b, &z); memset(&q, 0, sizeof q); q.Query = D3D11_QUERY_SO_STATISTICS; DV(CreateQuery, &q, &y); if (!y) continue; CX(Begin, (ID3D11Asynchronous *)y); CX(Draw, 4, 0); CX(End, (ID3D11Asynchronous *)y); for (w = 0; w < 2000 && CX(GetData, (ID3D11Asynchronous *)y, &ss, sizeof ss, 0) == S_FALSE; w++) Sleep(1); sprintf(n, "%s factor %g triangles", part[i], f[k]); P_NUM(n, (long long)ss.PrimitivesStorageNeeded); REL(y); }
        if (!i) { ID3D11PixelShader *p = mkps("float4 ps(float4 p:SV_Position,float2 u:U):SV_Target{return float4(u,0.2,1);}", "ps"); static const float one[4] = { 3, 0, 0, 0 }; CALL0(C, ClearState); r = target(8, 8, R8, &t); if (p && r) { CX(ClearRenderTargetView, r, black); CX(UpdateSubresource, RES(cb), 0, NULL, one, 0, 0); CX(VSSetShader, v, NULL, 0); CX(HSSetShader, hs, NULL, 0); CX(DSSetShader, ds, NULL, 0); CX(HSSetConstantBuffers, 0, 1, &cb); CX(PSSetShader, p, NULL, 0); CX(IASetPrimitiveTopology, D3D11_PRIMITIVE_TOPOLOGY_4_CONTROL_POINT_PATCHLIST); CX(Draw, 4, 0); grid("tessellated quad", t, 0); P_NEAR("domain location", t, 0, 3, 5, 106, 191, 51, 255, 3); CX(ClearRenderTargetView, r, black); CX(IASetPrimitiveTopology, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST); CX(Draw, 4, 0); grid("hull shader with triangle list", t, 0); } REL(p); REL(r); REL(t); }
        REL(hs); REL(ds); REL(g);
    }
    REL(v); REL(cb); REL(b);
}
PROBE_MAIN({ "geometry", geometry }, { "interp", interp }, { "stream", stream }, { "fetch", fetch }, { "layout", layout }, { "tess", tess })
