// d3dcompiler_47: biên dịch được hay không với nhiều đặc điểm của HLSL, reflection, tiền xử lý, các phần của blob.
#define COBJMACROS
#define INITGUID
#include "../probe.h"
#include <d3d11_1.h>
#include <d3dcompiler.h>
#include <d3d11shader.h>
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


typedef struct { const char *n, *t, *s; } Src;
static ID3D10Blob *build(const char *src, const char *entry, const char *target_, UINT flags, HRESULT *h, int *msg) { ID3D10Blob *b = NULL, *e = NULL; *h = D3DCompile(src, strlen(src), "x.hlsl", NULL, NULL, entry, target_, flags, 0, &b, &e); if (msg) *msg = e != NULL; REL(e); return b; }
static void each(const Src *t, int n) { int i; for (i = 0; i < n; i++) { HRESULT h; int m; char s[96]; ID3D10Blob *b = build(t[i].s, "main", t[i].t, 0, &h, &m); P_HR(t[i].n, h); if (FAILED(h)) { sprintf(s, "%s message", t[i].n); P_NUM(s, m); } REL(b); } }
#define ALL(t) each(t, (int)(sizeof t / sizeof *t))
#define PS "float4 main(float4 p:SV_Position):SV_Target{"
static void accepts(void) {
    static const Src t[] = {
        { "ps_4_0", "ps_4_0", PS "return p;}" }, { "ps_4_1", "ps_4_1", PS "return p;}" }, { "ps_5_1", "ps_5_1", PS "return p;}" }, { "ps_4_0_level_9_1", "ps_4_0_level_9_1", "float4 main(float4 c:COLOR):SV_Target{return c;}" }, { "ps_4_0_level_9_3", "ps_4_0_level_9_3", "float4 main(float4 c:COLOR):SV_Target{return c;}" }, { "ps_3_0", "ps_3_0", "sampler2D s;float4 main(float2 u:TEXCOORD0):COLOR{return tex2D(s,u);}" }, { "ps_2_0", "ps_2_0", "float4 main(float4 c:COLOR0):COLOR{return c*2;}" }, { "vs_2_0", "vs_2_0", "float4x4 m;float4 main(float4 p:POSITION):POSITION{return mul(p,m);}" }, { "vs_3_0", "vs_3_0", "float4 main(float4 p:POSITION):POSITION{return p;}" }, { "cs_4_0", "cs_4_0", "RWStructuredBuffer<uint> o:register(u0);[numthreads(4,1,1)]void main(uint3 i:SV_DispatchThreadID){o[i.x]=i.x;}" },
        { "interface and class", "ps_5_0", "interface I{float4 f();};class A:I{float4 k;float4 f(){return k;}};class B:I{float4 f(){return 1;}};cbuffer C{A a;B b;};I i;" PS "return i.f();}" }, { "class instance direct", "ps_5_0", "interface I{float4 f();};class A:I{float4 k;float4 f(){return k*2;}};A a;" PS "return a.f();}" }, { "namespace", "ps_5_0", "namespace N{float f(){return 1;}static const float k=2;}" PS "return N::f()*N::k;}" }, { "struct inheritance", "ps_5_0", "struct A{float x;};struct B:A{float y;};" PS "B b;b.x=1;b.y=2;return b.x+b.y;}" }, { "double vector", "ps_5_0", PS "double2 d=double2(p.x,p.y);d=d*d;return float4((float)d.x,(float)d.y,0,1);}" }, { "double fma", "ps_5_0", PS "double d=fma((double)p.x,(double)p.y,(double)p.z);return (float)d;}" }, { "asdouble", "ps_5_0", PS "double d=asdouble(asuint(p.x),asuint(p.y));uint a,b;asuint(d,a,b);return a;}" },
        { "min precision", "ps_5_0", "min16float4 main(min16float4 c:COLOR,min10float d:D):SV_Target{min16int i=(min16int)c.x;return c*d+i;}" }, { "half fixed", "ps_4_0", "half4 main(half4 c:COLOR):SV_Target{return c*0.5h;}" }, { "matrix swizzle", "ps_5_0", "float4x4 m;" PS "return float4(m._m00_m11_m22,m._44)+m[1].wzyx;}" }, { "row major", "ps_5_0", "row_major float4x3 m;column_major float3x2 n;" PS "return float4(mul(p,m),n[1][0]);}" }, { "pragma pack_matrix", "ps_5_0", "#pragma pack_matrix(row_major)\nfloat4x4 m;" PS "return mul(p,m);}" }, { "packoffset", "ps_5_0", "cbuffer C:register(b3){float2 a:packoffset(c1.z);float4 b:packoffset(c4);};" PS "return b+a.x;}" }, { "tbuffer", "ps_5_0", "tbuffer T:register(t4){float4 a;float b;};" PS "return a*b;}" }, { "typedef array", "ps_5_0", "typedef float F3[3];static const F3 k={1,2,3};" PS "return k[(uint)p.x%3];}" },
        { "unrolled texture array", "ps_5_0", "Texture2D t[4];SamplerState s;" PS "float4 r=0;[unroll]for(int i=0;i<4;i++)r+=t[i].Sample(s,p.xy);return r;}" }, { "texture array dynamic 5_1", "ps_5_1", "Texture2D t[4]:register(t0);SamplerState s;" PS "return t[NonUniformResourceIndex((uint)p.x)].Sample(s,p.xy);}" }, { "spaces 5_1", "ps_5_1", "Texture2D a:register(t0,space1);struct K{float4 c;};ConstantBuffer<K> k:register(b0,space2);" PS "return a[uint2(0,0)]+k.c;}" }, { "root signature", "ps_5_1", "[RootSignature(\"CBV(b0)\")]" PS "return p;}" }, { "ordered view 5_1", "ps_5_1", "RasterizerOrderedTexture2D<float4> u:register(u0);" PS "u[uint2(p.xy)]=p;return 1;}" }, { "sampler state block", "ps_5_0", "SamplerState s{Filter=MIN_MAG_MIP_LINEAR;AddressU=Wrap;};Texture2D t;" PS "return t.Sample(s,p.xy);}" }, { "effect technique ignored", "ps_5_0", PS "return p;}technique11 T{pass P{SetPixelShader(CompileShader(ps_5_0,main()));}}" }, { "blend state object", "ps_5_0", "BlendState b{BlendEnable[0]=TRUE;};" PS "return p;}" }, { "annotations", "ps_5_0", "float x<string UIName=\"a\";float m=1;> =1;" PS "return x;}" },
        { "status feedback", "ps_5_0", "Texture2D t;SamplerState s;" PS "uint f;float4 c=t.Sample(s,p.xy,int2(0,0),0,f);return CheckAccessFullyMapped(f)?c:0;}" }, { "gather channels", "ps_5_0", "Texture2D t;SamplerState s;SamplerComparisonState c;" PS "return t.GatherRed(s,p.xy)+t.GatherAlpha(s,p.xy,int2(1,1),int2(2,2),int2(-3,3),int2(0,0))+t.GatherCmpRed(c,p.xy,0.5);}" }, { "evaluate attribute", "ps_5_0", "float4 main(float4 p:SV_Position,float4 c:C):SV_Target{return EvaluateAttributeAtSample(c,1)+EvaluateAttributeSnapped(c,int2(1,2))+EvaluateAttributeCentroid(c);}" }, { "evaluate at centroid name", "ps_5_0", "float4 main(float4 p:SV_Position,float4 c:C):SV_Target{return EvaluateAttributeAtCentroid(c);}" }, { "sample position", "ps_5_0", PS "return float4(GetRenderTargetSamplePosition(1),GetRenderTargetSampleCount(),0);}" }, { "conservative depth", "ps_5_0", "float4 main(float4 p:SV_Position,out float d:SV_DepthGreaterEqual):SV_Target{d=p.z+0.1;return 1;}" }, { "stencil ref out", "ps_5_0", "float4 main(float4 p:SV_Position,out uint s:SV_StencilRef):SV_Target{s=3;return 1;}" }, { "early depth attribute", "ps_5_0", "[earlydepthstencil]" PS "return 1;}" }, { "inner coverage", "ps_5_0", "float4 main(float4 p:SV_Position,uint c:SV_InnerCoverage):SV_Target{return c;}" },
        { "printf abort", "ps_5_0", PS "if(p.x<0)abort();return p;}" }, { "string literal global", "ps_5_0", "string s=\"abc\";" PS "return p;}" }, { "noise folded", "ps_2_0", "float4 main(float4 c:COLOR):COLOR{return noise(0.5);}" }, { "D3DCOLORtoUBYTE4", "vs_5_0", "float4 main(float4 p:P):SV_Position{return D3DCOLORtoUBYTE4(p);}" }, { "process quad tess", "hs_5_0", "struct V{float4 p:P;};struct C{float e[4]:SV_TessFactor;float i[2]:SV_InsideTessFactor;};C pc(){C o;float4 e;float2 i,u;ProcessQuadTessFactorsAvg(float4(1,2,3,4),1,e,i,u);o.e[0]=e.x;o.e[1]=e.y;o.e[2]=e.z;o.e[3]=e.w;o.i[0]=i.x;o.i[1]=i.y;return o;}[domain(\"quad\")][partitioning(\"integer\")][outputtopology(\"triangle_cw\")][outputcontrolpoints(4)][patchconstantfunc(\"pc\")]V main(InputPatch<V,4> p,uint i:SV_OutputControlPointID){return p[i];}" }, { "gs multiple streams", "gs_5_0", "struct V{float4 p:P;};[maxvertexcount(2)]void main(point V i[1],inout PointStream<V> a,inout PointStream<V> b){a.Append(i[0]);b.Append(i[0]);}" }, { "inout entry parameter", "vs_5_0", "void main(inout float4 p:SV_Position){p.x+=1;}" }, { "uniform entry parameter", "ps_5_0", "float4 main(float4 p:SV_Position,uniform float k):SV_Target{return p*k;}" }, { "semantic on struct variable", "vs_5_0", "struct A{float4 a;float4 b;};float4 main(A a:TEXCOORD2):SV_Position{return a.a+a.b;}" }, { "forward declaration", "ps_5_0", "float4 f(float x);" PS "return f(p.x);}float4 f(float x){return x;}" }, { "default argument", "ps_5_0", "float f(float a,float b=2){return a*b;}" PS "return f(p.x);}" }, { "loop attributes", "ps_5_0", PS "float s=0;[loop]for(int i=0;i<p.x;i++)s+=i;[branch]if(s>2)s=1;[flatten]if(s>1)s=2;[forcecase]switch((int)p.y){case 0:s=1;break;default:s=2;}return s;}" }, { "switch fallthrough empty", "ps_5_0", PS "switch((uint)p.x){case 0:case 1:return 1;}return 0;}" }, { "globallycoherent", "cs_5_0", "globallycoherent RWTexture2D<float> u;[numthreads(1,1,1)]void main(){u[uint2(0,0)]=1;DeviceMemoryBarrier();}" }, { "vector compare select", "ps_5_0", PS "float3 a=p.xyz>1?p.zxy:2;return float4(a,all(p.xy==1));}" }, { "literal suffixes", "ps_5_0", PS "return 1.5f+.5+2.+1e-3+0x1F+017+3u+4L+0.5h;}" }, { "utf8 comment", "ps_5_0", "// ti\xE1\xBA\xBFng Vi\xE1\xBB\x87t\n" PS "return 1;}" }, { "line continuation", "ps_5_0", "#define F(x) \\\n (x+ \\\n 1)\n" PS "return F(p.x);}" }, { "stringize", "ps_5_0", "#define S(x) #x\nstring q=S(abc);" PS "return 1;}" }, { "defined operator", "ps_5_0", "#define A 3\n#if defined(A)&&A>2&&!defined B\n" PS "return 1;}\n#endif\n" }, { "max array cbuffer", "ps_5_0", "cbuffer C{float4 a[4096];};" PS "return a[(uint)p.x];}" } };
    ALL(t);
}
static void rejects(void) {
    static const Src t[] = {
        { "syntax", "ps_5_0", PS "return p}" }, { "undeclared", "ps_5_0", PS "return q;}" }, { "no main", "ps_5_0", "float4 other():SV_Target{return 1;}" }, { "bad profile", "ps_9_0", PS "return p;}" }, { "profile 6_0", "ps_6_0", PS "return p;}" }, { "missing return", "ps_5_0", PS "}" }, { "path without return", "ps_5_0", PS "if(p.x>1)return p;}" }, { "missing semantic", "ps_5_0", "float4 main(float4 p):SV_Target{return p;}" }, { "uninitialized", "ps_5_0", PS "float4 a;return a;}" }, { "implicit truncation is warning", "ps_5_0", PS "float2 a=p;return a.xyxy;}" }, { "vector grow", "ps_5_0", PS "float2 a=p.xy;float4 b=a;return b;}" }, { "float shift", "ps_5_0", PS "return p.x<<2;}" }, { "float modulo", "ps_5_0", PS "return p.x%2.5;}" }, { "write const", "ps_5_0", "cbuffer C{float4 a;};" PS "a=1;return a;}" }, { "write static const", "ps_5_0", "static const float k=1;" PS "k=2;return k;}" }, { "recursion", "ps_5_0", "float f(float x){return x>1?f(x-1):x;}" PS "return f(p.x);}" }, { "array out of bounds", "ps_5_0", PS "float a[2]={1,2};return a[3];}" }, { "divide by zero literal", "ps_5_0", PS "return 1/0;}" },
        { "sample in vertex shader", "vs_5_0", "Texture2D t;SamplerState s;float4 main(float4 p:P):SV_Position{return t.Sample(s,p.xy);}" }, { "ddx in vertex shader", "vs_5_0", "float4 main(float4 p:P):SV_Position{return ddx(p);}" }, { "gradient in varying loop", "ps_5_0", "Texture2D t;SamplerState s;" PS "float4 r=0;for(int i=0;i<p.x;i++)r+=t.Sample(s,p.xy*i);return r;}" }, { "discard in vs", "vs_5_0", "float4 main(float4 p:P):SV_Position{discard;return p;}" }, { "cs without numthreads", "cs_5_0", "void main(){}" }, { "numthreads too many", "cs_5_0", "[numthreads(1024,2,1)]void main(){}" }, { "numthreads zero", "cs_5_0", "[numthreads(0,1,1)]void main(){}" }, { "groupshared in ps", "ps_5_0", "groupshared float g;" PS "g=1;return g;}" }, { "uav in ps_4_0", "ps_4_0", "RWTexture2D<float4> u;" PS "u[uint2(0,0)]=1;return 1;}" }, { "typed uav load float4", "cs_5_0", "RWTexture2D<float4> u;[numthreads(1,1,1)]void main(){u[uint2(0,0)]=u[uint2(1,1)];}" }, { "partial typed store", "cs_5_0", "RWTexture2D<float4> u;[numthreads(1,1,1)]void main(){u[uint2(0,0)].x=1;}" }, { "duplicate register", "ps_5_0", "Texture2D a:register(t0);Texture2D b:register(t0);" PS "return a[uint2(0,0)]+b[uint2(0,0)];}" }, { "duplicate target", "ps_5_0", "void main(out float4 a:SV_Target0,out float4 b:SV_Target0){a=b=1;}" }, { "target 8", "ps_5_0", "float4 main():SV_Target8{return 1;}" }, { "redefinition", "ps_5_0", "float4 a;float4 a;" PS "return a;}" }, { "wrong argument count", "ps_5_0", PS "return sin(p,p);}" }, { "wrong register type", "ps_5_0", "Texture2D a:register(b0);" PS "return a[uint2(0,0)];}" }, { "cbuffer too large", "ps_5_0", "cbuffer C{float4 a[4097];};" PS "return a[(uint)p.x];}" }, { "gs without count", "gs_5_0", "struct V{float4 p:SV_Position;};void main(point V i[1],inout PointStream<V> s){s.Append(i[0]);}" }, { "offset too large", "ps_5_0", "Texture2D t;SamplerState s;" PS "return t.Sample(s,p.xy,int2(9,0));}" }, { "error directive", "ps_5_0", "#error stop\n" PS "return 1;}" }, { "missing include", "ps_5_0", "#include \"none.h\"\n" PS "return 1;}" }, { "unterminated if", "ps_5_0", "#if 1\n" PS "return 1;}" }, { "infinite loop", "ps_5_0", PS "float a=0;while(true){a+=1;}return a;}" }, { "wave intrinsic", "ps_5_0", PS "return WaveGetLaneIndex();}" }, { "template keyword", "ps_5_0", "template<typename T> T f(T a){return a;}" PS "return f(p);}" } };
    ALL(t);
}
static void flags(void) {
    static const char *warn = PS "float2 a=p;return a.xyxy;}", *sem = "float4 main(float4 p:POSITION):COLOR{return p;}"; HRESULT h; int m; ID3D10Blob *b, *e = NULL; D3D_SHADER_MACRO def[3] = { { "K", "2" }, { "EMPTY", NULL }, { NULL, NULL } }; UINT f[] = { D3DCOMPILE_DEBUG, D3DCOMPILE_SKIP_OPTIMIZATION, D3DCOMPILE_OPTIMIZATION_LEVEL3, D3DCOMPILE_PACK_MATRIX_ROW_MAJOR, D3DCOMPILE_ENABLE_STRICTNESS, D3DCOMPILE_IEEE_STRICTNESS, D3DCOMPILE_PREFER_FLOW_CONTROL, D3DCOMPILE_AVOID_FLOW_CONTROL }; int i; char s[32];
    for (i = 0; i < 8; i++) { b = build(PS "return p;}", "main", "ps_5_0", f[i], &h, NULL); sprintf(s, "flag 0x%x", f[i]); P_HR(s, h); REL(b); }
    b = build(warn, "main", "ps_5_0", 0, &h, &m); P_HR("warning", h); P_NUM("warning message", m); REL(b); b = build(warn, "main", "ps_5_0", D3DCOMPILE_WARNINGS_ARE_ERRORS, &h, &m); P_HR("warnings are errors", h); REL(b); b = build(sem, "main", "ps_4_0", 0, &h, &m); P_HR("old semantic without compat", h); REL(b); b = build(sem, "main", "ps_4_0", D3DCOMPILE_ENABLE_BACKWARDS_COMPATIBILITY, &h, &m); P_HR("old semantic with compat", h); REL(b); b = build(sem, "main", "ps_4_0", D3DCOMPILE_ENABLE_STRICTNESS, &h, &m); P_HR("old semantic strict", h); REL(b); b = build("sampler2D s;" PS "return tex2D(s,p.xy);}", "main", "ps_5_0", 0, &h, &m); P_HR("tex2D in 5_0", h); REL(b); b = build("sampler2D s;" PS "return tex2D(s,p.xy);}", "main", "ps_4_0", D3DCOMPILE_ENABLE_BACKWARDS_COMPATIBILITY, &h, &m); P_HR("tex2D compat", h); REL(b);
    { static const char *q = "#ifdef EMPTY\n" PS "return K;}\n#endif\n"; P_HR("macros", D3DCompile(q, strlen(q), NULL, def, NULL, "main", "ps_5_0", 0, 0, &b, &e)); REL(b); REL(e); P_HR("null entry", D3DCompile(q, strlen(q), NULL, def, NULL, NULL, "ps_5_0", 0, 0, &b, &e)); REL(b); REL(e); P_HR("null target", D3DCompile(q, strlen(q), NULL, def, NULL, "main", NULL, 0, 0, &b, &e)); REL(b); REL(e); P_HR("empty source", D3DCompile("", 0, NULL, NULL, NULL, "main", "ps_5_0", 0, 0, &b, &e)); REL(b); REL(e); }
    { static const char *q = "#define A(x) (x*2)\nA(3) // gone\n#if 0\nno\n#else\nyes\n#endif\n"; P_HR("preprocess", D3DPreprocess(q, strlen(q), "a", NULL, NULL, &b, &e)); if (b) { const char *o = (const char *)BP(b); P_NUM("macro expanded", strstr(o, "3") != NULL && strstr(o, "A(") == NULL); P_NUM("comment gone", strstr(o, "gone") == NULL); P_NUM("branch kept", strstr(o, "yes") != NULL && strstr(o, "no\n") == NULL); P_NUM("line directive", strstr(o, "#line") != NULL); } REL(b); REL(e); }
    { static const char *q = "#line 77 \"other.fx\"\n" PS "return zz;}"; b = NULL; D3DCompile(q, strlen(q), "x.hlsl", NULL, NULL, "main", "ps_5_0", 0, 0, &b, &e); if (e) { const char *o = (const char *)BP(e); P_NUM("message has file", strstr(o, "other.fx") != NULL); P_NUM("message has line", strstr(o, "(77,") != NULL); P_NUM("message has code X3004", strstr(o, "X3004") != NULL); P_NUM("message names identifier", strstr(o, "'zz'") != NULL); } REL(b); REL(e); }
}
static void blobs(void) {
    static const char *q = "Texture2D t;SamplerState s;float4 main(float4 p:SV_Position,float2 u:TEXCOORD3):SV_Target{return t.Sample(s,u);}"; HRESULT h; ID3D10Blob *a = build(q, "main", "ps_5_0", 0, &h, NULL), *b = NULL, *c = NULL; UINT tag; ID3D11ShaderReflection *r = NULL; void *x = NULL; size_t full_;
    REQ(a); P_NUM("refs", refs(a)); memcpy(&tag, BP(a), 4); P_NUM("magic DXBC", tag == 0x43425844); { UINT n; memcpy(&n, (BYTE *)BP(a) + 24, 4); P_NUM("size in header", n == BN(a)); memcpy(&n, (BYTE *)BP(a) + 28, 4); P_NUM("chunks", n); memcpy(&tag, (BYTE *)BP(a) + 32, 4); if (tag + 4 <= BN(a)) P_HEX("first chunk tag", (BYTE *)BP(a) + tag, 4); } full_ = BN(a); c = build(q, "main", "ps_5_0", 0, &h, NULL); if (c) P_NUM("same source same bytes", BN(c) == full_ && !memcmp(BP(a), BP(c), full_)); REL(c); P_HR("blob QI wrong", CALL(a, QueryInterface, &IID_ID3D11Buffer, &x));
    P_HR("input signature", D3DGetInputSignatureBlob(BP(a), BN(a), &b)); if (b) P_NUM("input signature smaller", BN(b) < full_); REL(b); P_HR("output signature", D3DGetOutputSignatureBlob(BP(a), BN(a), &b)); REL(b); P_HR("both signatures", D3DGetInputAndOutputSignatureBlob(BP(a), BN(a), &b)); REL(b); P_HR("part input", D3DGetBlobPart(BP(a), BN(a), D3D_BLOB_INPUT_SIGNATURE_BLOB, 0, &b)); REL(b); P_HR("part debug absent", D3DGetBlobPart(BP(a), BN(a), D3D_BLOB_DEBUG_INFO, 0, &b)); REL(b); P_HR("part private absent", D3DGetBlobPart(BP(a), BN(a), D3D_BLOB_PRIVATE_DATA, 0, &b)); REL(b); P_HR("part bad flags", D3DGetBlobPart(BP(a), BN(a), D3D_BLOB_INPUT_SIGNATURE_BLOB, 7, &b)); REL(b);
    P_HR("set private", D3DSetBlobPart(BP(a), BN(a), D3D_BLOB_PRIVATE_DATA, 0, "hello", 6, &b)); if (b) { P_HR("get private", D3DGetBlobPart(BP(b), BN(b), D3D_BLOB_PRIVATE_DATA, 0, &c)); if (c) P_NUM("private equal", BN(c) >= 6 && !memcmp(BP(c), "hello", 6)); REL(c); } REL(b);
    P_HR("strip", D3DStripShader(BP(a), BN(a), D3DCOMPILER_STRIP_REFLECTION_DATA | D3DCOMPILER_STRIP_DEBUG_INFO, &b)); if (b) { P_NUM("strip smaller", BN(b) < full_); P_HR("reflect stripped", D3DReflect(BP(b), BN(b), &IID_ID3D11ShaderReflection, (void **)&r)); REL(r); } REL(b); P_HR("disassemble", D3DDisassemble(BP(a), BN(a), 0, NULL, &b)); if (b) { const char *o = (const char *)BP(b); P_NUM("disassembly profile", strstr(o, "ps_5_0") != NULL); P_NUM("disassembly sample", strstr(o, "sample") != NULL); P_NUM("disassembly dcl_resource", strstr(o, "dcl_resource_texture2d (float,float,float,float) t0") != NULL); P_NUM("disassembly buffer list", strstr(o, "Resource Bindings:") != NULL); } REL(b);
    P_HR("reflect garbage", D3DReflect("garbage garbage garbage garbage garbage", 40, &IID_ID3D11ShaderReflection, (void **)&r)); REL(r); P_HR("reflect wrong iid", D3DReflect(BP(a), BN(a), &IID_ID3D11Buffer, &x)); P_HR("create blob", D3DCreateBlob(10, &b)); if (b) P_NUM("create blob size", (long long)BN(b)); REL(b); P_HR("read missing file", D3DReadFileToBlob(L"vigil_none.bin", &b)); REL(b); P_HR("write file", D3DWriteBlobToFile(a, L"vigil_blob.tmp", TRUE)); P_HR("write again", D3DWriteBlobToFile(a, L"vigil_blob.tmp", FALSE)); P_HR("read file", D3DReadFileToBlob(L"vigil_blob.tmp", &b)); if (b) P_NUM("read equal", BN(b) == full_ && !memcmp(BP(a), BP(b), full_)); REL(b); DeleteFileA("vigil_blob.tmp"); REL(a);
}
static void exports(void) { // các hàm khác mà game và công cụ hay gọi
    static const char *nm[] = { "D3DCompile", "D3DCompile2", "D3DCompileFromFile", "D3DCompressShaders", "D3DDecompressShaders", "D3DCreateFunctionLinkingGraph", "D3DCreateLinker", "D3DDisassemble10Effect", "D3DDisassembleRegion", "D3DGetTraceInstructionOffsets", "D3DLoadModule", "D3DReflectLibrary", "D3DSetBlobPart" }; HMODULE m = LoadLibraryA("d3dcompiler_47.dll"); size_t i; REQ(m); for (i = 0; i < sizeof nm / sizeof *nm; i++) P_NUM(nm[i], GetProcAddress(m, nm[i]) != NULL);
    { static const char *lib = "export float4 f(float4 a){return a*2;}"; ID3D10Blob *b, *e = NULL; ID3D11LibraryReflection *r = NULL; HRESULT h = D3DCompile(lib, strlen(lib), NULL, NULL, NULL, NULL, "lib_5_0", 0, 0, &b, &e); P_HR("compile library", h); if (SUCCEEDED(h) && b) { P_HR("reflect library", D3DReflectLibrary(BP(b), BN(b), &IID_ID3D11LibraryReflection, (void **)&r)); if (r) { D3D11_LIBRARY_DESC d; CALL(r, GetDesc, &d); P_NUM("library functions", d.FunctionCount); } REL(r); REL(b); } REL(e); } FreeLibrary(m);
}
static void reflect(void) {
    static const char *q = "struct L{float3 pos;float range;float4 col[2];};cbuffer Frame:register(b2){float4x4 vp;row_major float3x4 w;float2 a;float b;L lights[3];bool flag;int3 iv;float def=2.5;};cbuffer Unused:register(b5){float4 z;};\n"
        "Texture2D<float4> Albedo:register(t1);TextureCube<float> Env:register(t4);StructuredBuffer<L> Buf:register(t7);ByteAddressBuffer Raw:register(t8);Buffer<uint2> Typed:register(t9);Texture2DMS<float4,4> Ms:register(t10);SamplerState Smp:register(s3);SamplerComparisonState Cmp:register(s4);RWTexture2D<float4> Out:register(u2);Texture2D Arr[3]:register(t12);\n"
        "struct I{float4 p:SV_Position;float2 uv:TEXCOORD0;nointerpolation uint id:ID2;float3 n:NORMAL;bool f:SV_IsFrontFace;};struct O{float4 c:SV_Target0;uint2 d:SV_Target1;float z:SV_Depth;};\n"
        "O main(I i){O o;Out[uint2(1,1)]=1;o.c=Albedo.Sample(Smp,i.uv)*b+Env.SampleCmpLevelZero(Cmp,i.n,0.5)+mul(vp,float4(mul(w,i.p),1))+lights[1].col[1]*lights[i.id].range+Buf[i.id].col[0]+Raw.Load(0)+Ms.Load(int2(0,0),0)+iv.y+def+flag+Arr[2].Load(int3(0,0,0));o.d=Typed[0];o.z=a.y;if(!i.f)discard;return o;}\n";
    HRESULT h; ID3D10Blob *b = build(q, "main", "ps_5_0", 0, &h, NULL); ID3D11ShaderReflection *r = NULL; D3D11_SHADER_DESC d; UINT i, x, y, z; char s[96]; ID3D11ShaderReflectionConstantBuffer *cb; D3D11_SHADER_BUFFER_DESC bd; D3D_FEATURE_LEVEL fl = (D3D_FEATURE_LEVEL)0; D3D11_SHADER_INPUT_BIND_DESC bi;
    P_HR("compile", h); REQ(b); P_HR("reflect", D3DReflect(BP(b), BN(b), &IID_ID3D11ShaderReflection, (void **)&r)); REQ(r); memset(&d, 0, sizeof d); P_HR("desc", CALL(r, GetDesc, &d)); P_NUM("version", d.Version); P_NUM("constant buffers", d.ConstantBuffers); P_NUM("bound resources", d.BoundResources); P_NUM("inputs", d.InputParameters); P_NUM("outputs", d.OutputParameters); P_NUM("has instructions", d.InstructionCount > 0); P_NUM("feature level hr", CALL(r, GetMinFeatureLevel, &fl)); P_NUM("feature level", fl); P_NUM("requires", (long long)CALL0(r, GetRequiresFlags)); P_NUM("sample frequency", CALL0(r, IsSampleFrequencyShader));
    for (i = 0; i < d.BoundResources && i < 20; i++) { if (FAILED(CALL(r, GetResourceBindingDesc, i, &bi))) continue; printf("binding %u : %s type %d point %u count %u flags %u ret %d dim %d samples %u\n", i, bi.Name, bi.Type, bi.BindPoint, bi.BindCount, bi.uFlags, bi.ReturnType, bi.Dimension, bi.NumSamples); }
    P_HR("binding past end", CALL(r, GetResourceBindingDesc, 99, &bi)); P_HR("binding by name", CALL(r, GetResourceBindingDescByName, "Env", &bi)); P_NUM("binding by name point", bi.BindPoint); P_HR("binding by unused name", CALL(r, GetResourceBindingDescByName, "Nope", &bi));
    for (i = 0; i < d.InputParameters + d.OutputParameters && i < 20; i++) { D3D11_SIGNATURE_PARAMETER_DESC p; int in = i < d.InputParameters; UINT k = in ? i : i - d.InputParameters; if (FAILED(in ? CALL(r, GetInputParameterDesc, k, &p) : CALL(r, GetOutputParameterDesc, k, &p))) continue; printf("%s %u : %s %u reg %d value %d type %d mask %u rw %u stream %u\n", in ? "input" : "output", k, p.SemanticName, p.SemanticIndex, (int)p.Register, p.SystemValueType, p.ComponentType, p.Mask, p.ReadWriteMask, p.Stream); }
    cb = CALL(r, GetConstantBufferByName, "Frame"); memset(&bd, 0, sizeof bd); P_HR("cbuffer desc", CALL(cb, GetDesc, &bd)); P_NUM("cbuffer size", bd.Size); P_NUM("cbuffer variables", bd.Variables); P_NUM("cbuffer type", bd.Type); P_NUM("cbuffer flags", bd.uFlags);
    for (i = 0; i < bd.Variables && i < 16; i++) { ID3D11ShaderReflectionVariable *v = CALL(cb, GetVariableByIndex, i); D3D11_SHADER_VARIABLE_DESC vd; D3D11_SHADER_TYPE_DESC td; ID3D11ShaderReflectionType *t; memset(&vd, 0, sizeof vd); memset(&td, 0, sizeof td); if (FAILED(CALL(v, GetDesc, &vd))) continue; t = CALL0(v, GetType); CALL(t, GetDesc, &td); printf("variable %u : %s at %u size %u flags %u default %d class %d type %d %ux%u elements %u members %u name %s\n", i, vd.Name, vd.StartOffset, vd.Size, vd.uFlags, vd.DefaultValue != NULL, td.Class, td.Type, td.Rows, td.Columns, td.Elements, td.Members, td.Name ? td.Name : "(null)"); if (td.Members) { UINT m; for (m = 0; m < td.Members; m++) { D3D11_SHADER_TYPE_DESC md; ID3D11ShaderReflectionType *mt = CALL(t, GetMemberTypeByIndex, m); const char *mn = CALL(t, GetMemberTypeName, m); memset(&md, 0, sizeof md); if (mt) CALL(mt, GetDesc, &md); printf("variable %u member %u : %s at %u elements %u\n", i, m, mn ? mn : "(null)", md.Offset, md.Elements); } } }
    cb = CALL(r, GetConstantBufferByIndex, 50); P_NUM("missing cbuffer not null", cb != NULL); if (cb) P_NUM("missing cbuffer desc fails", FAILED(CALL(cb, GetDesc, &bd))); cb = CALL(r, GetConstantBufferByName, "Unused"); P_NUM("unused cbuffer desc fails", cb ? FAILED(CALL(cb, GetDesc, &bd)) : 1); REL(r); REL(b); (void)s;
    b = build("[numthreads(8,4,2)]void main(uint3 i:SV_DispatchThreadID){}", "main", "cs_5_0", 0, &h, NULL); if (b) D3DReflect(BP(b), BN(b), &IID_ID3D11ShaderReflection, (void **)&r); if (r) { x = y = z = 0; P_NUM("thread total", CALL(r, GetThreadGroupSize, &x, &y, &z)); P_NUM("thread x", x); P_NUM("thread z", z); } REL(r); REL(b);
    b = build("struct V{float4 p:SV_Position;float2 a:A;float2 b:B;};[instance(2)][maxvertexcount(6)]void main(triangle V i[3],inout TriangleStream<V> s){s.Append(i[0]);}", "main", "gs_5_0", 0, &h, NULL); if (b) D3DReflect(BP(b), BN(b), &IID_ID3D11ShaderReflection, (void **)&r); if (r) { CALL(r, GetDesc, &d); P_NUM("gs input primitive", d.InputPrimitive); P_NUM("gs output topology", d.GSOutputTopology); P_NUM("gs max vertices", d.GSMaxOutputVertexCount); P_NUM("gs instances", d.cGSInstanceCount); P_NUM("gs primitive method", CALL0(r, GetGSInputPrimitive)); } REL(r); REL(b);
    b = build("float4 g;float h1;static float s1=1;float4 main(float3 p:POSITION,uint i:SV_InstanceID):SV_Position{return g*h1*s1+float4(p,i);}", "main", "vs_4_0", 0, &h, NULL); if (b) D3DReflect(BP(b), BN(b), &IID_ID3D11ShaderReflection, (void **)&r); if (r) { cb = CALL(r, GetConstantBufferByIndex, 0); memset(&bd, 0, sizeof bd); CALL(cb, GetDesc, &bd); P_STR("globals name", bd.Name); P_NUM("globals size", bd.Size); P_NUM("globals variables", bd.Variables); CALL(r, GetMinFeatureLevel, &fl); P_NUM("vs_4_0 feature level", fl); } REL(r); REL(b);
}
static void legacy(void) { // các hàm biên dịch nằm trong d3d10.dll cũng dùng chung bộ dịch; thử nạp qua tên bản cũ
    static const char *dll[3] = { "d3dcompiler_47.dll", "d3d11.dll", "dxgi.dll" }; int i; for (i = 0; i < 3; i++) { HMODULE m = LoadLibraryA(dll[i]); P_NUM(dll[i], m != NULL); if (m) FreeLibrary(m); }
}
PROBE_MAIN({ "accepts", accepts }, { "rejects", rejects }, { "flags", flags }, { "blobs", blobs }, { "exports", exports }, { "reflect", reflect }, { "legacy", legacy })
