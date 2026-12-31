// Ngữ cảnh ghi sau, danh sách lệnh, truy vấn, vẽ có điều kiện, đổi bộ trạng thái, sự kiện.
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
#define DEF D3D11_USAGE_DEFAULT
#define VB D3D11_BIND_VERTEX_BUFFER
static ID3D11PixelShader *color(void) { static ID3D11PixelShader *p; if (!p) p = mkps("cbuffer B:register(b0){float4 K;};float4 ps():SV_Target{return K;}", "ps"); return p; }
static ID3D11VertexShader *fvs(void) { static ID3D11VertexShader *v; if (!v) v = mkvs(FULL, "vs", NULL, 0, NULL); return v; }
#define ON(c, m, ...) CALL(c, m, __VA_ARGS__)
static void setup(ID3D11DeviceContext *c, ID3D11RenderTargetView *r, ID3D11Buffer *k) { D3D11_VIEWPORT v; memset(&v, 0, sizeof v); v.Width = v.Height = 8; v.MaxDepth = 1; ON(c, OMSetRenderTargets, 1, &r, NULL); ON(c, RSSetViewports, 1, &v); ON(c, IASetPrimitiveTopology, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST); ON(c, VSSetShader, fvs(), NULL, 0); ON(c, PSSetShader, color(), NULL, 0); ON(c, PSSetConstantBuffers, 0, 1, &k); }
static void lists(void) {
    static const float red[4] = { 1, 0, 0, 1 }, green[4] = { 0, 1, 0, 1 }, blue[4] = { 0, 0, 1, 1 }; ID3D11DeviceContext *d = NULL, *e = NULL; ID3D11CommandList *l = NULL, *l2 = NULL; ID3D11Texture2D *t = NULL; ID3D11RenderTargetView *r, *g = NULL; ID3D11Buffer *k; D3D11_PRIMITIVE_TOPOLOGY tp = (D3D11_PRIMITIVE_TOPOLOGY)99; ID3D11Device *back = NULL; UINT n;
    if (!dev()) return;
    REQ(color()); REQ(fvs()); r = target(8, 8, R8, &t); k = mkbuf(16, D3D11_BIND_CONSTANT_BUFFER, DEF, 0, 0, 0, green); REQ(r); REQ(k);
    P_HR("create", DV(CreateDeferredContext, 0, &d)); REQ(d); P_HR("create flags 1", DV(CreateDeferredContext, 1, &e)); REL(e); P_HR("create null out", DV(CreateDeferredContext, 0, NULL)); P_NUM("type", CALL0(d, GetType)); P_NUM("flags", CALL0(d, GetContextFlags)); P_NUM("refs", refs(d)); P_HR("finish on immediate", CX(FinishCommandList, FALSE, &l)); P_NUM("finish on immediate clears", l == NULL);
    P_HR("empty list", ON(d, FinishCommandList, FALSE, &l)); P_NUM("empty list set", l != NULL); if (l) { P_NUM("list flags", CALL0(l, GetContextFlags)); CALL(l, GetDevice, &back); P_NUM("list device", back == D); REL(back); CX(ExecuteCommandList, l, FALSE); } REL(l);
    CX(ClearRenderTargetView, r, red); setup(d, r, k); ON(d, Draw, 3, 0); P_PX("nothing before execute", t, 0, 3, 3); P_HR("finish", ON(d, FinishCommandList, FALSE, &l)); REQ(l); ON(d, OMGetRenderTargets, 1, &g, NULL); P_NUM("state cleared after finish", g == NULL); REL(g);
    CX(IASetPrimitiveTopology, D3D11_PRIMITIVE_TOPOLOGY_LINESTRIP); CX(ExecuteCommandList, l, TRUE); P_PX("executed", t, 0, 3, 3); CX(IAGetPrimitiveTopology, &tp); P_NUM("state restored", tp); CX(OMGetRenderTargets, 1, &g, NULL); P_NUM("target restored", g == r); REL(g); CX(ClearRenderTargetView, r, red); CX(ExecuteCommandList, l, FALSE); P_PX("executed twice", t, 0, 3, 3); CX(IAGetPrimitiveTopology, &tp); P_NUM("state cleared", tp); P_NUM("list refs", refs(l)); REL(l);
    setup(d, r, k); ON(d, FinishCommandList, TRUE, &l); REL(l); ON(d, OMGetRenderTargets, 1, &g, NULL); P_NUM("state kept after finish restore", g == r); REL(g); ON(d, Draw, 3, 0); CX(UpdateSubresource, RES(k), 0, NULL, blue, 0, 0); ON(d, FinishCommandList, FALSE, &l); REQ(l); CX(ClearRenderTargetView, r, red); CX(ExecuteCommandList, l, FALSE); P_PX("buffer read at execute", t, 0, 3, 3); REL(l);
    setup(d, r, k); ON(d, UpdateSubresource, RES(k), 0, NULL, red, 0, 0); ON(d, Draw, 3, 0); ON(d, UpdateSubresource, RES(k), 0, NULL, green, 0, 0); ON(d, FinishCommandList, FALSE, &l); REQ(l); CX(ExecuteCommandList, l, FALSE); P_PX("deferred update order", t, 0, 3, 3); { float f[4]; rdbuf(k, f, 16); P_NUM("deferred update result", f[1] == 1); } 
    P_HR("deferred two", DV(CreateDeferredContext, 0, &e)); REQ(e); CX(ClearRenderTargetView, r, blue); ON(e, ExecuteCommandList, l, FALSE); ON(e, FinishCommandList, FALSE, &l2); REL(l); REQ(l2); P_PX("nested not yet", t, 0, 3, 3); CX(ExecuteCommandList, l2, FALSE); P_PX("nested list", t, 0, 3, 3); REL(l2);
    { D3D11_SUBRESOURCE_DATA sd; ID3D11Buffer *y = mkbuf(16, D3D11_BIND_CONSTANT_BUFFER, D3D11_USAGE_DYNAMIC, D3D11_CPU_ACCESS_WRITE, 0, 0, green), *s = mkbuf(16, 0, D3D11_USAGE_STAGING, D3D11_CPU_ACCESS_READ, 0, 0, NULL); D3D11_MAPPED_SUBRESOURCE m; HRESULT h; (void)sd; REQ(y); REQ(s); memset(&m, 0, sizeof m); P_HR("map no overwrite first", ON(d, Map, RES(y), 0, D3D11_MAP_WRITE_NO_OVERWRITE, 0, &m)); P_HR("map staging", ON(d, Map, RES(s), 0, D3D11_MAP_READ, 0, &m)); h = ON(d, Map, RES(y), 0, D3D11_MAP_WRITE_DISCARD, 0, &m); P_HR("map discard", h); if (SUCCEEDED(h) && m.pData) { memcpy(m.pData, blue, 16); ON(d, Unmap, RES(y), 0); } h = ON(d, Map, RES(y), 0, D3D11_MAP_WRITE_NO_OVERWRITE, 0, &m); P_HR("map no overwrite after", h); if (SUCCEEDED(h)) ON(d, Unmap, RES(y), 0); setup(d, r, y); ON(d, Draw, 3, 0); ON(d, FinishCommandList, FALSE, &l); REQ(l); CX(ExecuteCommandList, l, FALSE); P_PX("deferred map data", t, 0, 3, 3); REL(l); REL(y); REL(s); }
    { ID3D11Query *q = NULL; D3D11_QUERY_DESC qd; UINT64 v = 0; int i; memset(&qd, 0, sizeof qd); qd.Query = D3D11_QUERY_OCCLUSION; DV(CreateQuery, &qd, &q); REQ(q); P_HR("deferred GetData", ON(d, GetData, (ID3D11Asynchronous *)q, &v, 8, 0)); setup(d, r, k); ON(d, Begin, (ID3D11Asynchronous *)q); ON(d, Draw, 3, 0); ON(d, End, (ID3D11Asynchronous *)q); ON(d, FinishCommandList, FALSE, &l); REQ(l); CX(ExecuteCommandList, l, FALSE); for (i = 0; i < 2000 && CX(GetData, (ID3D11Asynchronous *)q, &v, 8, 0) == S_FALSE; i++) Sleep(1); P_NUM("query in list", (long long)v); REL(l); REL(q); }
    CX(IASetPrimitiveTopology, D3D11_PRIMITIVE_TOPOLOGY_LINELIST); n = 0; ON(d, IAGetPrimitiveTopology, &tp); P_NUM("contexts separate", tp); (void)n; P_NUM("deferred final release", CALL0(d, Release)); REL(e); REL(r); REL(t); REL(k);
}
static HRESULT waitq(ID3D11Asynchronous *a, void *p, UINT n) { HRESULT h = S_FALSE; int i; for (i = 0; i < 3000 && (h = CX(GetData, a, p, n, 0)) == S_FALSE; i++) Sleep(1); return h; }
#define AS(q) ((ID3D11Asynchronous *)(q))
static void queries(void) {
    static const UINT size[] = { 4, 8, 8, 16, 88, 4, 16, 4, 16, 4, 16, 4, 16, 4, 16, 4 }; ID3D11Query *q[16]; ID3D11Predicate *p = NULL; D3D11_QUERY_DESC d, g; int i; char s[64]; ID3D11Texture2D *t = NULL; ID3D11RenderTargetView *r; ID3D11Buffer *k; static const float one[4] = { 1, 1, 1, 1 }; UINT64 v = 0, a = 0, b = 0; BOOL e = 9; D3D11_QUERY_DATA_TIMESTAMP_DISJOINT dj; D3D11_QUERY_DATA_PIPELINE_STATISTICS ps; D3D11_VIEWPORT vp; D3D11_COUNTER_INFO ci;
    if (!dev()) return;
    for (i = 0; i < 16; i++) { memset(&d, 0, sizeof d); d.Query = (D3D11_QUERY)i; q[i] = NULL; sprintf(s, "create %d", i); P_HR(s, DV(CreateQuery, &d, &q[i])); if (q[i]) { sprintf(s, "size %d matches", i); P_NUM(s, CALL0(q[i], GetDataSize) == size[i]); } }
    d.Query = (D3D11_QUERY)16; P_HR("create 16", DV(CreateQuery, &d, (ID3D11Query **)&p)); REL(p); d.Query = D3D11_QUERY_OCCLUSION; P_HR("predicate occlusion", DV(CreatePredicate, &d, &p)); REL(p); d.Query = D3D11_QUERY_OCCLUSION_PREDICATE; d.MiscFlags = D3D11_QUERY_MISC_PREDICATEHINT; P_HR("predicate hint", DV(CreatePredicate, &d, &p)); if (p) { CALL(p, GetDesc, &g); P_NUM("predicate misc", g.MiscFlags); } REL(p); d.MiscFlags = 2; P_HR("misc 2", DV(CreateQuery, &d, NULL)); d.MiscFlags = 1; d.Query = D3D11_QUERY_EVENT; P_HR("hint on event", DV(CreateQuery, &d, NULL)); P_HR("null desc", DV(CreateQuery, NULL, NULL));
    for (i = 0; i < 6; i++) REQ(q[i]);
    REQ(color()); REQ(fvs()); r = target(8, 8, R8, &t); k = mkbuf(16, D3D11_BIND_CONSTANT_BUFFER, DEF, 0, 0, 0, one); REQ(r); REQ(k); setup(C, r, k);
    P_HR("GetData never issued", CX(GetData, AS(q[1]), &v, 8, 0)); CX(End, AS(q[0])); P_HR("event done", waitq(AS(q[0]), &e, 4)); P_NUM("event value", e); P_HR("event again", CX(GetData, AS(q[0]), &e, 4, 0)); P_HR("event null data", CX(GetData, AS(q[0]), NULL, 0, 0)); P_HR("event wrong size", CX(GetData, AS(q[0]), &v, 8, 0));
    CX(Begin, AS(q[1])); CX(Draw, 3, 0); CX(End, AS(q[1])); P_HR("occlusion done", waitq(AS(q[1]), &v, 8)); P_NUM("occlusion full", (long long)v); CX(Begin, AS(q[1])); CX(Draw, 3, 0); CX(Draw, 3, 0); CX(End, AS(q[1])); waitq(AS(q[1]), &v, 8); P_NUM("occlusion twice", (long long)v); memset(&vp, 0, sizeof vp); vp.Width = 3; vp.Height = 5; vp.MaxDepth = 1; CX(RSSetViewports, 1, &vp); CX(Begin, AS(q[1])); CX(Draw, 3, 0); CX(End, AS(q[1])); waitq(AS(q[1]), &v, 8); P_NUM("occlusion viewport", (long long)v); CX(Begin, AS(q[1])); CX(End, AS(q[1])); waitq(AS(q[1]), &v, 8); P_NUM("occlusion nothing", (long long)v); CX(Begin, AS(q[1])); P_HR("GetData while open", CX(GetData, AS(q[1]), &v, 8, 0)); CX(End, AS(q[1]));
    CX(Begin, AS(q[5])); CX(End, AS(q[5])); e = 9; P_HR("occlusion predicate", waitq(AS(q[5]), &e, 4)); P_NUM("occlusion predicate none", e); CX(Begin, AS(q[5])); CX(Draw, 3, 0); CX(End, AS(q[5])); waitq(AS(q[5]), &e, 4); P_NUM("occlusion predicate some", e);
    { ID3D11Query *q2 = NULL; memset(&d, 0, sizeof d); d.Query = D3D11_QUERY_TIMESTAMP; DV(CreateQuery, &d, &q2); REQ(q2); memset(&dj, 0, sizeof dj); CX(Begin, AS(q[3])); CX(End, AS(q[2])); for (i = 0; i < 20; i++) CX(Draw, 3, 0); CX(End, AS(q2)); CX(End, AS(q[3])); P_HR("disjoint", waitq(AS(q[3]), &dj, sizeof dj)); P_NUM("frequency positive", dj.Frequency > 0); P_HR("timestamp", waitq(AS(q[2]), &a, 8)); waitq(AS(q2), &b, 8); P_NUM("timestamps ordered", b >= a); P_NUM("timestamp not zero", a != 0); REL(q2); }
    memset(&ps, 0, sizeof ps); view(8, 8); CX(Begin, AS(q[4])); CX(Draw, 3, 0); CX(DrawInstanced, 3, 2, 0, 0); CX(End, AS(q[4])); P_HR("statistics", waitq(AS(q[4]), &ps, sizeof ps)); P_NUM("ia vertices", (long long)ps.IAVertices); P_NUM("ia primitives", (long long)ps.IAPrimitives); P_NUM("vs at least once each", ps.VSInvocations >= 3); P_NUM("gs none", (long long)ps.GSInvocations); P_NUM("clipper in", (long long)ps.CInvocations); P_NUM("ps enough", ps.PSInvocations >= 192); P_NUM("cs none", (long long)ps.CSInvocations);
    memset(&ci, 0xEE, sizeof ci); DV(CheckCounterInfo, &ci); P_NUM("counters listed", ci.LastDeviceDependentCounter); for (i = 0; i < 16; i++) REL(q[i]); REL(r); REL(t); REL(k);
}
static void predication(void) {
    static const float one[4] = { 1, 1, 1, 1 }, zero[4] = { 0, 0, 0, 0 }; ID3D11Predicate *no = NULL, *yes = NULL, *g = NULL; D3D11_QUERY_DESC d; ID3D11Texture2D *t = NULL; ID3D11RenderTargetView *r; ID3D11Buffer *k, *a, *b; BOOL v = 9, e; UINT x[4] = { 5, 6, 7, 8 }, z[4] = { 0, 0, 0, 0 }, o[4];
    if (!dev()) return;
    REQ(color()); REQ(fvs()); r = target(8, 8, R8, &t); k = mkbuf(16, D3D11_BIND_CONSTANT_BUFFER, DEF, 0, 0, 0, one); a = mkbuf(16, VB, DEF, 0, 0, 0, x); b = mkbuf(16, VB, DEF, 0, 0, 0, z); REQ(r); REQ(k); REQ(a); REQ(b); setup(C, r, k); memset(&d, 0, sizeof d); d.Query = D3D11_QUERY_OCCLUSION_PREDICATE; DV(CreatePredicate, &d, &no); DV(CreatePredicate, &d, &yes); REQ(no); REQ(yes); CX(Begin, AS(no)); CX(End, AS(no)); CX(Begin, AS(yes)); CX(Draw, 3, 0); CX(End, AS(yes)); waitq(AS(no), &e, 4); waitq(AS(yes), &e, 4);
#define PR(n, p, val) CX(SetPredication, NULL, FALSE); CX(ClearRenderTargetView, r, zero); CX(SetPredication, p, val); CX(Draw, 3, 0); CX(SetPredication, NULL, FALSE); P_PX(n, t, 0, 3, 3)
    PR("no samples, false", no, FALSE); PR("no samples, true", no, TRUE); PR("samples, false", yes, FALSE); PR("samples, true", yes, TRUE);
    CX(ClearRenderTargetView, r, zero); CX(SetPredication, no, FALSE); CX(ClearRenderTargetView, r, one); CX(CopyResource, RES(b), RES(a)); CX(SetPredication, NULL, FALSE); P_PX("clear is predicated", t, 0, 3, 3); rdbuf(b, o, 16); P_NUM("copy is predicated", o[0]); CX(SetPredication, no, FALSE); CX(UpdateSubresource, RES(b), 0, NULL, x, 0, 0); CX(GetPredication, &g, &v); P_NUM("get predicate", g == no); P_NUM("get value", v); REL(g); CX(SetPredication, NULL, FALSE); rdbuf(b, o, 16); P_NUM("update is predicated", o[0]);
    REL(no); REL(yes); REL(r); REL(t); REL(k); REL(a); REL(b);
}
static void states(void) { // ID3DDeviceContextState và lớp ngữ cảnh 1
    ID3D11Device1 *d1 = NULL; ID3D11DeviceContext1 *c1 = NULL; ID3DDeviceContextState *s = NULL, *old = NULL, *x = NULL; static const D3D_FEATURE_LEVEL lv[1] = { D3D_FEATURE_LEVEL_11_0 }; D3D_FEATURE_LEVEL got = (D3D_FEATURE_LEVEL)0; D3D11_PRIMITIVE_TOPOLOGY tp = (D3D11_PRIMITIVE_TOPOLOGY)99; ID3D11DeviceContext1 *dc = NULL;
    if (!dev()) return;
    CALL(D, QueryInterface, &IID_ID3D11Device1, (void **)&d1); CALL(C, QueryInterface, &IID_ID3D11DeviceContext1, (void **)&c1); REQ(d1); REQ(c1);
    P_HR("create state", CALL(d1, CreateDeviceContextState, 0, lv, 1, D3D11_SDK_VERSION, &IID_ID3D11Device1, &got, &s)); P_NUM("state level", got); REQ(s); P_HR("bad sdk", CALL(d1, CreateDeviceContextState, 0, lv, 1, 3, &IID_ID3D11Device1, &got, &x)); REL(x); P_HR("bad interface", CALL(d1, CreateDeviceContextState, 0, lv, 1, D3D11_SDK_VERSION, &IID_ID3D11Buffer, &got, &x)); REL(x);
    CX(IASetPrimitiveTopology, D3D11_PRIMITIVE_TOPOLOGY_LINELIST); CALL(c1, SwapDeviceContextState, s, &old); P_NUM("old returned", old != NULL); CX(IAGetPrimitiveTopology, &tp); P_NUM("new state is default", tp); CX(IASetPrimitiveTopology, D3D11_PRIMITIVE_TOPOLOGY_POINTLIST); if (old) { CALL(c1, SwapDeviceContextState, old, &x); P_NUM("swap gives first back", x == s); REL(x); CX(IAGetPrimitiveTopology, &tp); P_NUM("old state back", tp); CALL(c1, SwapDeviceContextState, s, NULL); CX(IAGetPrimitiveTopology, &tp); P_NUM("saved state kept", tp); CALL(c1, SwapDeviceContextState, old, NULL); }
    P_HR("deferred context 1", CALL(d1, CreateDeferredContext1, 0, &dc)); REL(dc); { ID3D11Buffer *a, *b; UINT v[8] = { 1, 2, 3, 4, 5, 6, 7, 8 }, z[8] = { 0 }, o[8]; D3D11_BOX q; a = mkbuf(32, VB, DEF, 0, 0, 0, v); b = mkbuf(32, D3D11_BIND_CONSTANT_BUFFER, DEF, 0, 0, 0, z); REQ(a); REQ(b); memset(&q, 0, sizeof q); q.right = 16; q.bottom = q.back = 1; CALL(c1, CopySubresourceRegion1, RES(b), 0, 16, 0, 0, RES(a), 0, &q, 0); rdbuf(b, o, 32); P_NUM("partial constant copy", o[4]); q.left = 16; q.right = 32; CALL(c1, UpdateSubresource1, RES(b), 0, &q, v, 0, 0, D3D11_COPY_NO_OVERWRITE); rdbuf(b, o, 32); P_NUM("partial constant update", o[7]); CALL(c1, DiscardResource, RES(a)); REL(a); REL(b); }
    CALL0(C, ClearState); REL(old); REL(s); REL(c1); REL(d1);
}
typedef struct { ID3D11DeviceContext *c; ID3D11CommandList *l; ID3D11RenderTargetView *r; ID3D11Buffer *k; } Job;
static DWORD WINAPI record(void *p) { Job *j = (Job *)p; int i; for (i = 0; i < 50; i++) { REL(j->l); setup(j->c, j->r, j->k); CALL(j->c, Draw, 3, 0); CALL(j->c, FinishCommandList, FALSE, &j->l); } return 0; }
static void threads(void) { // bốn luồng ghi cùng lúc, luồng chính phát
    static const float col[4][4] = { { 1, 0, 0, 1 }, { 0, 1, 0, 1 }, { 0, 0, 1, 1 }, { 1, 1, 1, 1 } }; Job j[4]; ID3D11Texture2D *t[4]; HANDLE h[4]; int i; char s[32];
    if (!dev()) return;
    REQ(color()); REQ(fvs()); memset(j, 0, sizeof j); for (i = 0; i < 4; i++) { t[i] = NULL; j[i].r = target(8, 8, R8, &t[i]); j[i].k = mkbuf(16, D3D11_BIND_CONSTANT_BUFFER, DEF, 0, 0, 0, col[i]); DV(CreateDeferredContext, 0, &j[i].c); REQ(j[i].r); REQ(j[i].k); REQ(j[i].c); } CALL0(C, ClearState);
    for (i = 0; i < 4; i++) h[i] = CreateThread(NULL, 0, record, &j[i], 0, NULL); P_NUM("threads done", WaitForMultipleObjects(4, h, TRUE, 20000)); for (i = 0; i < 4; i++) { CloseHandle(h[i]); if (j[i].l) CX(ExecuteCommandList, j[i].l, FALSE); sprintf(s, "thread %d", i); P_PX(s, t[i], 0, 3, 3); REL(j[i].l); REL(j[i].c); REL(j[i].r); REL(j[i].k); REL(t[i]); }
}
PROBE_MAIN({ "lists", lists }, { "queries", queries }, { "predication", predication }, { "states", states }, { "threads", threads })
