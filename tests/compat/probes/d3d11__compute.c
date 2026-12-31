// Compute: buffer các kiểu, nguyên tử, append và consume, nhóm chung, vẽ gián tiếp, UAV có kiểu, và phép tính HLSL so với giá trị đúng.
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
#define UA D3D11_BIND_UNORDERED_ACCESS
#define DEF D3D11_USAGE_DEFAULT
#define ST D3D11_RESOURCE_MISC_BUFFER_STRUCTURED
#define RAW D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS
static ID3D11Buffer *obuf; static ID3D11UnorderedAccessView *oview; static UINT U[64]; static float *const Fp = (float *)U;
static int open_(void) { if (!dev()) return 0; if (!obuf) { obuf = mkbuf(256, UA, DEF, 0, ST, 4, NULL); if (obuf) DV(CreateUnorderedAccessView, RES(obuf), NULL, &oview); } if (!oview) { P_SKIP("output"); return 0; } return 1; }
static int go(const char *src, UINT x, UINT y, UINT z) { static const UINT zero[4] = { 0, 0, 0, 0 }; ID3D11ComputeShader *c = mkcs(src, "cs"); memset(U, 0, sizeof U); if (!c) return 0; CX(ClearUnorderedAccessViewUint, oview, zero); CX(CSSetUnorderedAccessViews, 0, 1, &oview, NULL); CX(CSSetShader, c, NULL, 0); CX(Dispatch, x, y, z); rdbuf(obuf, U, 256); REL(c); return 1; }
#define OUTU "RWStructuredBuffer<uint> O:register(u0);"
#define OUTF "RWStructuredBuffer<float> O:register(u0);"
static ID3D11UnorderedAccessView *uav(ID3D11Buffer *b, DXGI_FORMAT f, UINT n, UINT flags) { D3D11_UNORDERED_ACCESS_VIEW_DESC d; ID3D11UnorderedAccessView *v = NULL; if (!b) return NULL; memset(&d, 0, sizeof d); d.Format = f; d.ViewDimension = D3D11_UAV_DIMENSION_BUFFER; d.Buffer.NumElements = n; d.Buffer.Flags = flags; DV(CreateUnorderedAccessView, RES(b), &d, &v); return v; }
static void ids(void) {
    if (!open_()) return;
    go(OUTU "[numthreads(4,2,1)]void cs(uint3 g:SV_GroupID,uint3 t:SV_GroupThreadID,uint3 d:SV_DispatchThreadID,uint i:SV_GroupIndex){O[g.x*8+i]=d.x*100+d.y*10+t.x+g.z*1000;}", 2, 1, 1); P_NUM("thread 0", U[0]); P_NUM("thread 7", U[7]); P_NUM("thread 15", U[15]); P_NUM("untouched", U[16]);
    go(OUTU "groupshared uint S[8];[numthreads(8,1,1)]void cs(uint i:SV_GroupIndex,uint3 g:SV_GroupID){S[i]=i*i+g.x;GroupMemoryBarrierWithGroupSync();O[g.x*8+i]=S[7-i];}", 2, 1, 1); P_NUM("groupshared reversed", U[1]); P_NUM("groupshared second group", U[8]);
    go(OUTU "groupshared uint S;[numthreads(16,1,1)]void cs(uint i:SV_GroupIndex){if(!i)S=0;GroupMemoryBarrierWithGroupSync();InterlockedAdd(S,i);uint o;InterlockedMax(O[1],i,o);InterlockedMin(O[2],i);InterlockedOr(O[3],1u<<i);InterlockedXor(O[4],i);GroupMemoryBarrierWithGroupSync();if(!i)O[0]=S;}", 1, 1, 1); P_NUM("shared add", U[0]); P_NUM("max", U[1]); P_NUM("min", U[2]); P_NUM("or", U[3]); P_NUM("xor", U[4]);
    go(OUTU "[numthreads(1,1,1)]void cs(){uint a;InterlockedExchange(O[0],5,a);O[1]=a;InterlockedCompareExchange(O[0],5,9,a);O[2]=a;InterlockedCompareExchange(O[0],5,7,a);O[3]=a;InterlockedCompareStore(O[4],0,3);InterlockedAnd(O[4],2);int s;O[5]=O[63];O[100]=77;}", 1, 1, 1); P_NUM("exchange", U[0]); P_NUM("compare exchange old", U[2]); P_NUM("compare exchange fail", U[3]); P_NUM("compare store and", U[4]);
    go(OUTU "[numthreads(1,1,1)]void cs(){O[0]=1;}", 0, 1, 1); P_NUM("zero groups", U[0]); go(OUTU "[numthreads(1,1,1)]void cs(){uint n,s;O.GetDimensions(n,s);O[0]=n;O[1]=s;}", 1, 1, 1); P_NUM("structured count", U[0]); P_NUM("structured stride", U[1]);
}
static void buffers(void) {
    UINT in[16], i, a[16], cnt; ID3D11Buffer *b, *r, *c, *n; ID3D11ShaderResourceView *v[3] = { NULL, NULL, NULL }; ID3D11UnorderedAccessView *w = NULL, *none = NULL; D3D11_SHADER_RESOURCE_VIEW_DESC d;
    if (!open_()) return;
    for (i = 0; i < 16; i++) in[i] = i * 3 + 1; b = mkbuf(64, SR | UA, DEF, 0, 0, 0, in); r = mkbuf(64, SR | UA, DEF, 0, RAW, 0, in); c = mkbuf(64, SR | UA, DEF, 0, ST, 16, in); n = mkbuf(16, SR | UA, DEF, 0, RAW, 0, NULL); REQ(b); REQ(r); REQ(c); REQ(n);
    memset(&d, 0, sizeof d); d.Format = DXGI_FORMAT_R32_UINT; d.ViewDimension = D3D11_SRV_DIMENSION_BUFFER; d.Buffer.FirstElement = 4; d.Buffer.NumElements = 8; DV(CreateShaderResourceView, RES(b), &d, &v[0]); d.Format = DXGI_FORMAT_R32_TYPELESS; d.ViewDimension = D3D11_SRV_DIMENSION_BUFFEREX; d.BufferEx.FirstElement = 0; d.BufferEx.NumElements = 16; d.BufferEx.Flags = 1; DV(CreateShaderResourceView, RES(r), &d, &v[1]); DV(CreateShaderResourceView, RES(c), NULL, &v[2]); CX(CSSetShaderResources, 0, 3, v);
    go("Buffer<uint> B:register(t0);ByteAddressBuffer R:register(t1);struct S{uint a;uint3 b;};StructuredBuffer<S> C:register(t2);" OUTU "[numthreads(1,1,1)]void cs(){O[0]=B[0];O[1]=B[7];O[2]=B[8];O[3]=R.Load(12);uint4 q=R.Load4(16);O[4]=q.x+q.w;O[5]=R.Load(64);O[6]=C[2].b.y;O[7]=C[9].a;uint n,s;B.GetDimensions(n);O[8]=n;R.GetDimensions(n);O[9]=n;C.GetDimensions(n,s);O[10]=n;O[11]=s;O[12]=R.Load2(60).y;}", 1, 1, 1);
    { static const char *nm[13] = { "typed first element", "typed last", "typed past end", "raw load", "raw load4", "raw past end", "structured field", "structured past end", "typed count", "raw bytes", "structured elements", "structured size", "raw partly past end" }; for (i = 0; i < 13; i++) P_NUM(nm[i], U[i]); }
    CALL0(C, ClearState); w = uav(r, DXGI_FORMAT_R32_TYPELESS, 16, D3D11_BUFFER_UAV_FLAG_RAW); REQ(w); CX(CSSetUnorderedAccessViews, 1, 1, &w, NULL); go(OUTU "RWByteAddressBuffer R:register(u1);[numthreads(1,1,1)]void cs(){R.Store(0,99);R.Store3(4,uint3(7,8,9));uint o;R.InterlockedAdd(0,1,o);O[0]=o;O[1]=R.Load(0);R.Store(64,5);}", 1, 1, 1); P_NUM("raw atomic old", U[0]); P_NUM("raw atomic new", U[1]); rdbuf(r, a, 64); P_NUM("raw store3", a[3]); P_NUM("raw untouched", a[4]); REL(w);
    CALL0(C, ClearState); { ID3D11Buffer *q = mkbuf(64, SR | UA, DEF, 0, ST, 4, NULL); ID3D11UnorderedAccessView *p = uav(q, DXGI_FORMAT_UNKNOWN, 16, D3D11_BUFFER_UAV_FLAG_APPEND), *k; ID3D11Buffer *q2 = mkbuf(64, SR | UA, DEF, 0, ST, 4, NULL); cnt = 2; REQ(p); CX(CSSetUnorderedAccessViews, 1, 1, &p, &cnt); go(OUTU "AppendStructuredBuffer<uint> A:register(u1);[numthreads(5,1,1)]void cs(uint i:SV_GroupIndex){A.Append(i+10);}", 1, 1, 1); CX(CopyStructureCount, n, 4, p); rdbuf(n, a, 16); P_NUM("append count", a[1]); rdbuf(q, a, 64); P_NUM("append sum", a[2] + a[3] + a[4] + a[5] + a[6]); cnt = (UINT)-1; CX(CSSetUnorderedAccessViews, 1, 1, &p, &cnt); go(OUTU "ConsumeStructuredBuffer<uint> A:register(u1);[numthreads(1,1,1)]void cs(){O[0]=A.Consume()>9;}", 1, 1, 1); P_NUM("consume", U[0]); CX(CopyStructureCount, n, 8, p); rdbuf(n, a, 16); P_NUM("consume count", a[2]); REL(p); REL(q);
      k = uav(q2, DXGI_FORMAT_UNKNOWN, 16, D3D11_BUFFER_UAV_FLAG_COUNTER); REQ(k); cnt = 7; CX(CSSetUnorderedAccessViews, 1, 1, &k, &cnt); go(OUTU "RWStructuredBuffer<uint> A:register(u1);[numthreads(1,1,1)]void cs(){O[0]=A.IncrementCounter();O[1]=A.IncrementCounter();O[2]=A.DecrementCounter();}", 1, 1, 1); P_NUM("increment returns old", U[0]); P_NUM("increment again", U[1]); P_NUM("decrement returns new", U[2]); REL(k); REL(q2); }
    CALL0(C, ClearState); { UINT ar[4] = { 0, 3, 1, 1 }; ID3D11Buffer *g = mkbuf(16, 0, DEF, 0, D3D11_RESOURCE_MISC_DRAWINDIRECT_ARGS, 0, ar); ID3D11ComputeShader *s = mkcs(OUTU "[numthreads(1,1,1)]void cs(uint3 g:SV_GroupID){InterlockedAdd(O[0],1);O[1+g.x]=g.x+5;}", "cs"); static const UINT zero[4] = { 0, 0, 0, 0 }; REQ(g); REQ(s); CX(ClearUnorderedAccessViewUint, oview, zero); CX(CSSetUnorderedAccessViews, 0, 1, &oview, NULL); CX(CSSetShader, s, NULL, 0); CX(DispatchIndirect, g, 4); rdbuf(obuf, U, 256); P_NUM("indirect groups", U[0]); P_NUM("indirect last", U[3]); REL(g); REL(s); }
    CX(CSSetUnorderedAccessViews, 0, 1, &none, NULL); for (i = 0; i < 3; i++) REL(v[i]); REL(b); REL(r); REL(c); REL(n);
}
static void textures(void) { // UAV có kiểu: ghi, đọc R32, nguyên tử, vẽ có UAV
    ID3D11Texture2D *t, *q; ID3D11UnorderedAccessView *v = NULL, *w = NULL; UINT x; D3D11_TEXTURE3D_DESC d3; ID3D11Texture3D *t3 = NULL;
    if (!open_()) return;
    t = mktex(4, 4, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, UA, 0, 1); q = mktex(4, 4, 1, 1, DXGI_FORMAT_R32_UINT, UA, 0, 1); REQ(t); REQ(q); DV(CreateUnorderedAccessView, RES(t), NULL, &v); DV(CreateUnorderedAccessView, RES(q), NULL, &w); REQ(v); REQ(w); { static const UINT three[4] = { 3, 3, 3, 3 }; CX(ClearUnorderedAccessViewUint, w, three); } CX(CSSetUnorderedAccessViews, 1, 1, &v, NULL); CX(CSSetUnorderedAccessViews, 2, 1, &w, NULL);
    go(OUTU "RWTexture2D<unorm float4> T:register(u1);RWTexture2D<uint> Q:register(u2);[numthreads(4,4,1)]void cs(uint3 i:SV_DispatchThreadID){T[i.xy]=float4(i.x/255.0,i.y/255.0,2,-1);InterlockedAdd(Q[i.xy],i.x+1);Q[uint2(0,0)]=50;uint w,h;Q.GetDimensions(w,h);O[0]=w;T[uint2(9,9)]=1;}", 1, 1, 1); P_PX("texture store", t, 0, 3, 2); rdtex(q, 0, 3, 3, &x, 4); P_NUM("texture atomic", x); P_NUM("uav width", U[0]); go(OUTU "RWTexture2D<uint> Q:register(u2);[numthreads(1,1,1)]void cs(){O[0]=Q[uint2(0,0)];O[1]=Q[uint2(7,7)];}", 1, 1, 1); P_NUM("typed load", U[0]); P_NUM("typed load outside", U[1]);
    CALL0(C, ClearState); { ID3D11Texture2D *o = NULL; ID3D11RenderTargetView *r = target(4, 4, DXGI_FORMAT_R8G8B8A8_UNORM, &o); ID3D11PixelShader *p = mkps("RWTexture2D<uint> Q:register(u1);float4 ps(float4 p:SV_Position):SV_Target{InterlockedAdd(Q[uint2(1,1)],1);return 1;}", "ps"); static const UINT zero[4] = { 0, 0, 0, 0 }; REQ(r); REQ(p); CX(ClearUnorderedAccessViewUint, w, zero); CX(OMSetRenderTargetsAndUnorderedAccessViews, 1, &r, NULL, 1, 1, &w, NULL); full(p); rdtex(q, 0, 1, 1, &x, 4); P_NUM("pixel shader atomic", x); CX(OMSetRenderTargetsAndUnorderedAccessViews, 0, NULL, NULL, 1, 1, &w, NULL); full(p); rdtex(q, 0, 1, 1, &x, 4); P_NUM("no target with viewport", x); REL(p); REL(r); REL(o); }
    REL(v); REL(w); REL(t); REL(q); memset(&d3, 0, sizeof d3); d3.Width = d3.Height = d3.Depth = 4; d3.MipLevels = 1; d3.Format = DXGI_FORMAT_R32_FLOAT; d3.BindFlags = UA; DV(CreateTexture3D, &d3, NULL, &t3); REQ(t3); DV(CreateUnorderedAccessView, RES(t3), NULL, &v); REQ(v); CALL0(C, ClearState); CX(CSSetUnorderedAccessViews, 1, 1, &v, NULL); go(OUTU "RWTexture3D<float> T:register(u1);[numthreads(4,4,4)]void cs(uint3 i:SV_DispatchThreadID){T[i]=i.z*2;AllMemoryBarrierWithGroupSync();if(!any(i))O[0]=T[uint3(1,2,3)];}", 1, 1, 1); P_NUM("3d uav", U[0]); REL(v); REL(t3);
}
// Mỗi phép tính lấy đầu vào từ hằng số lúc chạy (K) để bộ dịch không tính sẵn.
static ID3D11Buffer *kb;
static int konst(void) { static const float k[16] = { 1, 2, 3, 4, -1.5f, 0.25f, 0, 100, 0.5f, -0.5f, 1.5f, 2.5f, 7, -7, 3, 1e30f }; if (!kb) kb = mkbuf(64, D3D11_BIND_CONSTANT_BUFFER, DEF, 0, 0, 0, k); if (!kb) return 0; CX(CSSetConstantBuffers, 0, 1, &kb); return 1; }
#define KDECL "cbuffer K:register(b0){float4 A,B,G,H;};"
static void fl(const char *n, const char *e, float want, float tol) { // in đúng/sai theo dung sai; inf và nan so theo loại
    char s[1024]; float g; sprintf(s, KDECL OUTF "[numthreads(1,1,1)]void cs(){O[0]=%s;}", e); if (!go(s, 1, 1, 1)) { P_SKIP(n); return; } g = Fp[0]; P_NUM(n, fabsf(g - want) <= tol * (1 + fabsf(want)));
}
static void un(const char *n, const char *e) { char s[1024]; sprintf(s, KDECL OUTU "[numthreads(1,1,1)]void cs(){O[0]=%s;}", e); if (!go(s, 1, 1, 1)) { P_SKIP(n); return; } P_NUM(n, U[0]); }
static void arith(void) {
    static const struct { const char *n, *e; float w; } t[] = {
        { "mul add", "A.x*A.y+A.z", 5 }, { "dot4", "dot(A,B)", 399 }, { "cross", "cross(A.xyz,B.xyz).z", 3.25f }, { "length", "length(A.zw)", 5 }, { "normalize", "normalize(A.zw).x", 0.6f }, { "sqrt", "sqrt(A.w)", 2 }, { "rsqrt", "rsqrt(A.w)", 0.5f }, { "rcp", "rcp(A.w)", 0.25f }, { "exp2", "exp2(A.z)", 8 }, { "log2", "log2(A.w)", 2 }, { "pow", "pow(A.y,A.z)", 8 }, { "exp", "exp(A.x)", 2.7182818f }, { "log", "log(B.w)", 4.6051702f }, { "log10", "log10(B.w)", 2 }, { "sin", "sin(A.x)", 0.8414710f }, { "cos", "cos(A.x)", 0.5403023f }, { "tan", "tan(A.x)", 1.5574077f }, { "asin", "asin(G.x)", 0.5235988f }, { "acos", "acos(G.x)", 1.0471976f }, { "atan", "atan(A.x)", 0.7853982f }, { "atan2", "atan2(A.x,-A.x)", 2.3561945f }, { "atan2 low", "atan2(-A.x,-A.x)", -2.3561945f }, { "sinh", "sinh(A.x)", 1.1752012f }, { "cosh", "cosh(A.x)", 1.5430806f }, { "tanh", "tanh(A.x)", 0.7615942f },
        { "frac negative", "frac(B.x)", 0.5f }, { "floor", "floor(B.x)", -2 }, { "ceil", "ceil(B.x)", -1 }, { "trunc", "trunc(B.x)", -1 }, { "round half even 0.5", "round(G.x)", 0 }, { "round half even 1.5", "round(G.z)", 2 }, { "round half even 2.5", "round(G.w)", 2 }, { "fmod negative", "fmod(H.y,H.z)", -1 }, { "modf", "0;float q;O[0]=modf(B.x,q)", -0.5f }, { "saturate", "saturate(B.x)+saturate(B.w)", 1 }, { "clamp", "clamp(B.w,A.x,A.z)", 3 }, { "lerp", "lerp(A.x,A.z,B.y)", 1.5f }, { "smoothstep", "smoothstep(0,A.w,A.x)", 0.15625f }, { "step", "step(A.y,A.y)", 1 }, { "sign", "sign(B.x)", -1 }, { "distance", "distance(A.xy,A.zw)", 2.8284271f }, { "reflect", "reflect(A.xy,float2(0,1)).y", -2 }, { "refract total", "refract(normalize(float2(1,-.1)),float2(0,1),A.y).x", 0 }, { "faceforward", "faceforward(A.xy,A.xy,A.xy).x", -1 }, { "determinant", "determinant(float2x2(A))", -2 }, { "mul matrix vector", "mul(float2x2(A),A.xy).y", 11 }, { "mul vector matrix", "mul(A.xy,float2x2(A)).y", 10 }, { "transpose", "transpose(float2x2(A))[0][1]", 3 }, { "ldexp", "ldexp(A.z,A.y)", 12 }, { "mad", "mad(A.x,A.y,A.z)", 5 }, { "dst", "dst(A,A).y", 4 }, { "lit", "lit(A.x,A.x,A.x).z", 1 }, { "degrees", "degrees(A.x)", 57.29578f }, { "radians", "radians(B.w)", 1.7453293f }, { "min nan", "min(B.z/B.z,A.x)", 1 }, { "max nan", "max(B.z/B.z,A.x)", 1 }, { "saturate nan", "saturate(B.z/B.z)", 0 }, { "f16 round trip", "f16tof32(f32tof16(B.x))", -1.5f }, { "int to float", "(float)(int)B.x", -1 }, { "bool to float", "(float)(A.x>B.x)", 1 }, { "ternary vector", "(A>2.5?A:B).x", -1.5f }, { "dynamic index", "A[(uint)A.y]", 3 }, { "loop", "0;for(int i=0;i<(int)H.x;i++)O[0]+=i", 21 }, { "asfloat", "asfloat(asuint(B.x))", -1.5f }, { "abs neg", "-abs(B.x)", -1.5f } };
    size_t i; if (!open_() || !konst()) return;
    for (i = 0; i < sizeof t / sizeof *t; i++) fl(t[i].n, t[i].e, t[i].w, 1e-3f);
    un("is inf", "isinf(A.x/B.z)"); un("is nan", "isnan(B.z/B.z)"); un("is finite", "isfinite(A.x)"); un("sqrt negative is nan", "isnan(sqrt(B.x))"); un("log zero is inf", "isinf(log2(B.z))"); un("rcp zero bits", "asuint(rcp(B.z))"); un("nan compare equal", "(B.z/B.z)==(B.z/B.z)"); un("nan compare not equal", "(B.z/B.z)!=(B.z/B.z)"); un("nan less", "(B.z/B.z)<A.x"); un("overflow to inf", "isinf(H.w*H.w)"); un("denormal flushed", "asuint(asfloat(1u)*A.x)"); un("negative zero", "asuint(-B.z)");
}
static void integers(void) {
    static const struct { const char *n, *e; } t[] = { { "float to uint negative", "(uint)B.x" }, { "float to uint large", "(uint)H.w" }, { "float to int large", "(uint)(int)H.w" }, { "float to int nan", "(uint)(int)(B.z/B.z)" }, { "int divide", "(uint)((int)H.y/(int)A.y)" }, { "int modulo", "(uint)((int)H.y%(int)A.z)" }, { "uint divide", "(uint)H.x/(uint)A.y" }, { "uint divide zero", "(uint)H.x/(uint)B.z" }, { "uint modulo zero", "(uint)H.x%(uint)B.z" }, { "shift left over", "1u<<((uint)A.x+32)" }, { "shift right signed", "(uint)((int)H.y>>1)" }, { "shift right unsigned", "((uint)(int)H.y)>>28" }, { "countbits", "countbits(0xF0F0u*(uint)A.x)" }, { "reversebits", "reversebits((uint)A.x)" }, { "firstbithigh", "firstbithigh((uint)B.w)" }, { "firstbitlow", "firstbitlow((uint)B.w)" }, { "firstbithigh zero", "firstbithigh((uint)B.z)" }, { "firstbithigh signed", "firstbithigh((int)H.y)" }, { "f32tof16", "f32tof16(A.x)" }, { "f32tof16 overflow", "f32tof16(H.w)" }, { "abs int", "(uint)abs((int)H.y)" }, { "imul wrap", "(uint)H.x*0x40000001u" }, { "min signed", "(uint)min((int)H.y,(int)H.x)" }, { "bool not", "!(uint)B.z" }, { "xor not", "~(uint)A.x^3u" }, { "clamp uint", "clamp((uint)B.w,1u,9u)" }, { "msad4", "msad4(0x01020304u*(uint)A.x,uint2(0x02030405u,0u),uint4(0,0,0,0)).x" }, { "bool and", "(A.x>0&&B.x<0)" }, { "any all", "any(B<0)*2+all(A>0)" }, { "asuint bits", "asuint(A.x)" }, { "uint to float to uint", "(uint)(float)(16777217u*(uint)A.x)" } };
    size_t i; if (!open_() || !konst()) return;
    for (i = 0; i < sizeof t / sizeof *t; i++) un(t[i].n, t[i].e);
}
static void program(void) { // luồng điều khiển, struct, hàm, mảng
    if (!open_() || !konst()) return;
#define PRG(n, src, k) if (go(KDECL OUTU src, 1, 1, 1)) P_NUM(n, U[k]); else P_SKIP(n)
    PRG("switch", "[numthreads(1,1,1)]void cs(){uint r=0;switch((uint)A.z){case 1:r=1;break;case 2:case 3:r=30;break;default:r=9;}O[0]=r;}", 0); PRG("while break continue", "[numthreads(1,1,1)]void cs(){uint i=0,s=0;while(true){i++;if(i==3)continue;if(i>(uint)H.x)break;s+=i;}O[0]=s;}", 0); PRG("do while", "[numthreads(1,1,1)]void cs(){uint i=0;do{i+=2;}while(i<(uint)H.x);O[0]=i;}", 0); PRG("nested loops", "[numthreads(1,1,1)]void cs(){uint s=0;for(uint i=0;i<(uint)A.w;i++)for(uint j=i;j<(uint)A.w;j++)s+=i*j;O[0]=s;}", 0);
    PRG("indexed temp array", "[numthreads(1,1,1)]void cs(){uint a[8];for(uint i=0;i<8;i++)a[i]=i*i;a[(uint)A.z]=100;O[0]=a[(uint)A.z]+a[(uint)H.x];}", 0); PRG("static const table", "static const uint T[5]={5,4,3,2,1};[numthreads(1,1,1)]void cs(){O[0]=T[(uint)A.w];}", 0); PRG("inout parameter", "void f(inout uint a,out uint b){a+=2;b=a*3;}[numthreads(1,1,1)]void cs(){uint a=(uint)A.x,b;f(a,b);O[0]=a*100+b;}", 0); PRG("early return", "uint f(uint x){if(x>2)return 7;x+=1;return x;}[numthreads(1,1,1)]void cs(){O[0]=f((uint)A.z)*10+f((uint)A.x);}", 0); PRG("overload", "uint f(uint a){return 1;}uint f(float a){return 2;}[numthreads(1,1,1)]void cs(){O[0]=f(A.x)*10+f((uint)A.x);}", 0); PRG("struct nested", "struct I{uint2 v;};struct S{I i[2];float f;};[numthreads(1,1,1)]void cs(){S s=(S)0;s.i[1].v=uint2(3,4);S t=s;t.i[1].v.x+=1;O[0]=t.i[1].v.x*10+s.i[1].v.x;}", 0); PRG("struct method", "struct S{uint a;uint g(uint k){return a*k;}};[numthreads(1,1,1)]void cs(){S s;s.a=(uint)A.z;O[0]=s.g(5);}", 0);
    PRG("swizzle write", "[numthreads(1,1,1)]void cs(){uint4 v=(uint4)A;v.zx=v.xy;O[0]=v.x*1000+v.y*100+v.z*10+v.w;}", 0); PRG("matrix row write", "[numthreads(1,1,1)]void cs(){float3x3 m=0;m[1]=A.xyz;m._m02=9;m._31=5;O[0]=(uint)(m[1][2]*100+m[0].z*10+m[2][0]);}", 0); PRG("increment order", "[numthreads(1,1,1)]void cs(){uint i=(uint)A.x;uint a=i++ +10*i;uint b=++i;O[0]=a*10+b;}", 0); PRG("short circuit side effect", "uint n;[numthreads(1,1,1)]void cs(){uint k=0;bool b=(A.x<0)&&(k++>0);O[0]=k*10+b;}", 0); PRG("comma operator", "[numthreads(1,1,1)]void cs(){uint a=1,b=2;a=(b+=3,b*2);O[0]=a;}", 0); PRG("scope shadow", "[numthreads(1,1,1)]void cs(){uint a=1;{uint a=5;O[1]=a;}O[0]=a;}", 0); PRG("macro paste", "\n#define P(a,b) a##b\n#define S(x) ((x)*(x))\n[numthreads(1,1,1)]void cs(){uint xy=4;O[0]=S(P(x,y)+1);}", 0);
    PRG("unbound structured count", "struct Q{float a;float2 b;float3 c;float d[2];float e;};StructuredBuffer<Q> X:register(t5);[numthreads(1,1,1)]void cs(){uint n,s;X.GetDimensions(n,s);O[0]=n+1;}", 0); PRG("break in switch in loop", "[numthreads(1,1,1)]void cs(){uint s=0;for(uint i=0;i<5;i++){switch(i){case 1:s+=10;break;case 3:s+=100;break;default:s++;}}O[0]=s;}", 0);
}
PROBE_MAIN({ "ids", ids }, { "buffers", buffers }, { "textures", textures }, { "arith", arith }, { "integers", integers }, { "program", program })
