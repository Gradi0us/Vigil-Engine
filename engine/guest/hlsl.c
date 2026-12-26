// Thử d3dcompiler_47: biên dịch các shader kiểu game, đọc lại bằng D3DReflect, rồi chạy compute thật qua Direct3D 11 và so từng số với bản C.
// hlsl.exe [thư mục]: có tham số thì ghi mỗi shader thành một tệp .dxbc. Dùng lớp Direct3D nào cũng được (của engine hoặc DLL đặt cạnh EXE).
#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <d3d11shader.h>
#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

static int good, bad;
#define CHECK(c, ...) do { if (c) good++; else { bad++; printf("SAI "); printf(__VA_ARGS__); printf("\n"); fflush(stdout); } } while (0)
static const struct { const char *name, *target, *src; } samples[] = {
    { "position-z", "ps_5_0", "float4 main(float4 p:SV_Position,noperspective float u:TEXCOORD0):SV_Target{return float4(u,0,0,saturate(p.z*2));}" },
    { "position-yw", "ps_5_0", "float4 main(float4 p:SV_Position):SV_Target{return p.ywyw;}" },
  { "billboard", "gs_5_0",
    "cbuffer C { float4x4 VP; float3 right; float size; float3 up; }; struct GI { float3 p : POSITION; float4 c : COLOR; }; struct GO { float4 p : SV_Position; float2 uv : TEXCOORD0; float4 c : COLOR; };\n"
    "[maxvertexcount(4)] void main(point GI i[1], inout TriangleStream<GO> s) { static const float2 c[4] = { { -1, -1 }, { -1, 1 }, { 1, -1 }, { 1, 1 } }; GO o; for (int k = 0; k < 4; k++) { float3 p = i[0].p + (right * c[k].x + up * c[k].y) * size; o.p = mul(VP, float4(p, 1)); o.uv = c[k] * 0.5 + 0.5; o.c = i[0].c; s.Append(o); } s.RestartStrip(); }\n" },
  { "blur", "cs_5_0",
    "#define R 5\n"
    "static const float W[R + 1] = { 0.2270270270, 0.1945945946, 0.1216216216, 0.0540540541, 0.0162162162, 0.002 }; Texture2D<float4> Src : register(t0); RWTexture2D<float4> Dst : register(u0); cbuffer B { uint2 size; int2 dir; }; groupshared float4 g_Line[64 + 2 * R];\n"
    "[numthreads(64, 1, 1)] void main(uint3 gid : SV_GroupID, uint gi : SV_GroupIndex, uint3 id : SV_DispatchThreadID) {\n"
    "    int2 base = dir.x ? int2(gid.x * 64, gid.y) : int2(gid.y, gid.x * 64); g_Line[gi + R] = Src.Load(int3(clamp(base + dir * (int)gi, 0, (int2)size - 1), 0)); if (gi < R) g_Line[gi] = Src[clamp(base + dir * ((int)gi - R), 0, (int2)size - 1)]; if (gi >= 64 - R) g_Line[gi + 2 * R] = Src[clamp(base + dir * ((int)gi + R), 0, (int2)size - 1)];\n"
    "    GroupMemoryBarrierWithGroupSync(); float4 c = g_Line[gi + R] * W[0]; for (int k = 1; k <= R; k++) c += (g_Line[gi + R - k] + g_Line[gi + R + k]) * W[k]; Dst[base + dir * (int)gi] = c;\n"
    "}\n" },
  { "deferred", "ps_5_0",
    "Texture2DMS<float4, 4> G0; Texture2DMS<float4> G1; Texture2DMS<float> D; cbuffer C { float4x4 IVP; float4 sun; }; \n"
    "float3 dec(float2 e) { float3 n = float3(e, 1 - abs(e.x) - abs(e.y)); if (n.z < 0) n.xy = (1 - abs(n.yx)) * (n.xy >= 0 ? 1 : -1); return normalize(n); }\n"
    "float4 main(float4 p : SV_Position, uint s : SV_SampleIndex) : SV_Target { int2 c = p.xy; float4 a = G0.Load(c, s); float3 n = dec(G1.Load(c, s).xy * 2 - 1); float z = D.Load(c, s); uint w, h, k; G0.GetDimensions(w, h, k); float4 q = mul(float4((p.xy / float2(w, h)) * float2(2, -2) + float2(-1, 1), z, 1), IVP); q /= q.w; float fog = saturate(length(q.xyz) * 0.01); return float4(lerp(a.rgb * saturate(dot(n, sun.xyz)), 0.5, fog), k); }\n" },
  { "depthout", "ps_5_0",
    "Texture2D T; SamplerState S; [earlydepthstencil] void main(float4 p : SV_Position, float2 uv : TEXCOORD0, out float4 c : SV_Target0, out uint4 id : SV_Target1, out float d : SV_Depth) { c = T.Gather(S, uv); id = uint4(p.xy, T.GatherGreen(S, uv, int2(1, 2)).x * 255, 7); d = p.z * 0.5; }\n" },
  { "fxaa", "ps_5_0",
    "Texture2D T : register(t0); SamplerState S : register(s0); float4 rt; \n"
    "float luma(float3 c) { return dot(c, float3(0.299, 0.587, 0.114)); }\n"
    "float4 main(float4 p : SV_Position, float2 uv : TEXCOORD0) : SV_Target0 { float2 px = rt.zw; float nw = luma(T.Sample(S, uv, int2(-1, -1)).rgb), ne = luma(T.Sample(S, uv, int2(1, -1)).rgb), sw = luma(T.Sample(S, uv, int2(-1, 1)).rgb), se = luma(T.Sample(S, uv, int2(1, 1)).rgb); float3 m = T.Sample(S, uv).rgb; float l = luma(m); float lo = min(l, min(min(nw, ne), min(sw, se))), hi = max(l, max(max(nw, ne), max(sw, se))); [branch] if (hi - lo < max(0.0312, hi * 0.125)) return float4(m, 1); float2 d = float2(-((nw + ne) - (sw + se)), (nw + sw) - (ne + se)); float r = max((nw + ne + sw + se) * 0.03125, 0.0078125); float q = 1.0 / (min(abs(d.x), abs(d.y)) + r); d = clamp(d * q, -8, 8) * px; float3 a = 0.5 * (T.SampleLevel(S, uv + d * (1.0 / 3 - 0.5), 0).rgb + T.SampleLevel(S, uv + d * (2.0 / 3 - 0.5), 0).rgb); float3 b = a * 0.5 + 0.25 * (T.SampleLevel(S, uv - d * 0.5, 0).rgb + T.SampleLevel(S, uv + d * 0.5, 0).rgb); float lb = luma(b); return float4(lb < lo || lb > hi ? a : b, 1); }\n" },
  { "histogram", "cs_5_0",
    "Texture2D<float3> I; RWByteAddressBuffer H : register(u0); RWBuffer<uint> Tot : register(u1); \n"
    "uint bin(float3 c) { float l = dot(c, float3(.2125, .7154, .0721)); if (l < 0.005) return 0; float t = saturate((log2(l) + 8) / 12); return (uint)(t * 254 + 1); }\n"
    "[numthreads(8, 8, 1)] void main(uint2 id : SV_DispatchThreadID) { uint w, h; I.GetDimensions(w, h); if (id.x < w && id.y < h) { H.InterlockedAdd(bin(I[id]) * 4, 1); InterlockedAdd(Tot[0], 1); } }\n" },
  { "inst", "vs_5_0",
    "struct Inst { row_major float4x4 w; float4 col; }; StructuredBuffer<Inst> I : register(t0); Buffer<uint> Idx : register(t1); cbuffer V { float4x4 vp; }\n"
    "struct O { float4 p : SV_Position; float4 c : COLOR; float clip : SV_ClipDistance0; }; \n"
    "O main(float4 p : POSITION, uint i : SV_InstanceID, float4x4 extra : EXTRA) { O o; Inst n = I[Idx[i]]; float4 w = mul(p, n.w); w = mul(w, extra); o.p = mul(w, vp); o.c = n.col; o.clip = w.y; return o; }\n" },
  { "legacy", "ps_4_0_level_9_1",
    "sampler2D Base : register(s0); samplerCUBE Env : register(s1); float4 g_tint; float k = 0.5f;\n"
    "struct I { float4 pos : POSITION; float4 c : COLOR0; float2 t : TEXCOORD0; float3 r : TEXCOORD1; };\n"
    "float4 main(I i) : COLOR0 { float4 a = tex2D(Base, i.t); a.rgb += texCUBE(Env, i.r).rgb * k; return a * i.c * g_tint; }\n" },
  { "lightcull", "cs_5_0",
    "struct L { float4 posr; float4 col; }; StructuredBuffer<L> Lights; Texture2D<float> Z; RWStructuredBuffer<uint> List : register(u0); RWTexture2D<uint2> Grid : register(u1); globallycoherent RWStructuredBuffer<uint> Count : register(u2); cbuffer C { float4x4 IP; uint2 dim; uint n; }; groupshared uint minZ, maxZ, cnt; groupshared uint idx[256];\n"
    "[numthreads(16, 16, 1)] void main(uint3 g : SV_GroupID, uint3 id : SV_DispatchThreadID, uint i : SV_GroupIndex) { if (i == 0) { minZ = 0xffffffff; maxZ = 0; cnt = 0; } GroupMemoryBarrierWithGroupSync(); float z = Z[id.xy]; uint u = asuint(z); InterlockedMin(minZ, u); InterlockedMax(maxZ, u); GroupMemoryBarrierWithGroupSync(); float a = asfloat(minZ), b = asfloat(maxZ); for (uint k = i; k < n; k += 256) { L l = Lights[k]; if (l.posr.z + l.posr.w > a && l.posr.z - l.posr.w < b) { uint s; InterlockedAdd(cnt, 1, s); if (s < 256) idx[s] = k; } } GroupMemoryBarrierWithGroupSync(); if (i == 0) { uint o; InterlockedAdd(Count[0], cnt, o); Grid[g.xy] = uint2(o, cnt); for (uint q = 0; q < min(cnt, 256u); q++) List[o + q] = idx[q]; } }\n" },
  { "macro", "ps_5_0",
    "#define CAT(a, b) a##b\n"
    "#define DECL(n, t) CAT(Texture, n) CAT(tex_, t)\n"
    "#define SQ(x) ((x) * (x))\n"
    "#define LERP3(a, b, c, t) \\\n"
    "    lerp(lerp(a, b, t), c, t)\n"
    "#if defined(FOO) && FOO > 1\n"
    "#error no\n"
    "#elif !defined(BAR) || (1 << 3) == 8\n"
    "DECL(2D, albedo);\n"
    "#else\n"
    "#error never\n"
    "#endif\n"
    "#ifndef COUNT\n"
    "#define COUNT 3\n"
    "#endif\n"
    "SamplerState s; typedef float4 vec4; typedef float3 Tri[3]; /* chú\n"
    "thích */\n"
    "vec4 main(float2 uv : TEXCOORD0) : SV_TARGET { Tri t = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } }; vec4 r = 0; for (int i = 0; i < COUNT; i++) r.rgb += t[i] * SQ(uv.x + i); return LERP3(r, tex_albedo.Sample(s, uv), 1.0.xxxx, 0.5h); }\n" },
  { "parallax", "ps_5_0",
    "Texture2D H, A; SamplerState S; cbuffer C { float scale; uint maxS; }\n"
    "float4 main(float4 p : SV_Position, float2 uv : TEXCOORD0, float3 v : TEXCOORD1) : SV_Target { float2 dx = ddx(uv), dy = ddy(uv); float n = lerp(maxS, 8, abs(normalize(v).z)); float step = 1.0 / n, cur = 0; float2 d = v.xy / v.z * scale / n, t = uv; float h = H.SampleGrad(S, t, dx, dy).r; uint i = 0; while (i < maxS) { if (cur >= h) break; t -= d; h = H.SampleGrad(S, t, dx, dy).r; cur += step; i++; } float2 pt = t + d; float a = h - cur, b = H.SampleGrad(S, pt, dx, dy).r - cur + step; return A.SampleGrad(S, lerp(t, pt, a / (a - b)), dx, dy); }\n" },
  { "particle", "cs_5_0",
    "struct P { float3 pos; float life; float3 vel; uint seed; }; StructuredBuffer<P> In : register(t0); RWStructuredBuffer<P> Out : register(u0); AppendStructuredBuffer<uint> Dead : register(u1); RWByteAddressBuffer Args : register(u2); cbuffer T { float dt; float3 grav; uint count; };\n"
    "uint rnd(inout uint s) { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; } float frand(inout uint s) { return (rnd(s) & 0xffffff) / 16777216.0; }\n"
    "[numthreads(64, 1, 1)] void main(uint3 id : SV_DispatchThreadID) { if (id.x >= count) return; P p = In[id.x]; p.life -= dt; if (p.life <= 0) { p.pos = 0; p.vel = float3(frand(p.seed), frand(p.seed), frand(p.seed)) * 2 - 1; p.life = 1 + frand(p.seed); Dead.Append(id.x); uint o; Args.InterlockedAdd(4, 1, o); } else { p.vel += grav * dt; p.pos += p.vel * dt; if (p.pos.y < 0) { p.pos.y = -p.pos.y; p.vel.y *= -0.5; } } Out[id.x] = p; }\n" },
  { "pbr", "ps_5_0",
    "static const float PI = 3.14159265359;\n"
    "Texture2D AlbedoT : register(t0); Texture2D MRT : register(t1); TextureCube Irr : register(t2); TextureCube Pre : register(t3); Texture2D Brdf : register(t4); SamplerState S : register(s0); SamplerState SC : register(s1);\n"
    "cbuffer Frame : register(b0) { float3 cam; float exposure; float4 lp[4]; float4 lc[4]; };\n"
    "float D_GGX(float3 N, float3 H, float r) { float a = r * r; float a2 = a * a; float NdotH = max(dot(N, H), 0.0); float d = (NdotH * NdotH * (a2 - 1.0) + 1.0); return a2 / (PI * d * d); }\n"
    "float G1(float NdotV, float r) { r = r + 1.0; float k = (r * r) / 8.0; return NdotV / (NdotV * (1.0 - k) + k); }\n"
    "float G(float3 N, float3 V, float3 L, float r) { return G1(max(dot(N, V), 0), r) * G1(max(dot(N, L), 0), r); }\n"
    "float3 F(float c, float3 F0) { return F0 + (1.0 - F0) * pow(1.0 - c, 5.0); }\n"
    "float3 FR(float c, float3 F0, float r) { return F0 + (max((1.0 - r).xxx, F0) - F0) * pow(1.0 - c, 5.0); }\n"
    "struct I { float4 p : SV_Position; float3 w : POSITION0; float3 n : NORMAL; float4 t : TANGENT; float2 uv : TEXCOORD; };\n"
    "struct O { float4 c : SV_Target0; float4 b : SV_Target1; };\n"
    "O main(I i, bool front : SV_IsFrontFace) {\n"
    "    float3 albedo = pow(AlbedoT.Sample(S, i.uv).rgb, 2.2); float2 mr = MRT.Sample(S, i.uv).gb; float rough = mr.x, metal = mr.y; float3 N = normalize(front ? i.n : -i.n); float3 V = normalize(cam - i.w); float3 R = reflect(-V, N); float3 F0 = lerp(0.04.xxx, albedo, metal); float3 Lo = 0.0;\n"
    "    for (int k = 0; k < 4; ++k) { float3 L = normalize(lp[k].xyz - i.w); float3 H = normalize(V + L); float dist = length(lp[k].xyz - i.w); float3 rad = lc[k].rgb / (dist * dist); float ndf = D_GGX(N, H, rough); float g = G(N, V, L, rough); float3 f = F(clamp(dot(H, V), 0, 1), F0); float3 spec = ndf * g * f / (4 * max(dot(N, V), 0) * max(dot(N, L), 0) + 0.0001); float3 kd = (1 - f) * (1.0 - metal); Lo += (kd * albedo / PI + spec) * rad * max(dot(N, L), 0); }\n"
    "    float3 f = FR(max(dot(N, V), 0), F0, rough); float3 kd = (1 - f) * (1 - metal); float3 pre = Pre.SampleLevel(SC, R, rough * 4.0).rgb; float2 b = Brdf.Sample(SC, float2(max(dot(N, V), 0), rough)).rg;\n"
    "    float3 c = kd * Irr.Sample(SC, N).rgb * albedo + pre * (f * b.x + b.y) + Lo; O o; o.c = float4(1 - exp(-c * exposure), 1); o.b = dot(c, float3(0.2126, 0.7152, 0.0722)) > 1 ? float4(c, 1) : float4(0, 0, 0, 1); return o;\n"
    "}\n" },
  { "phong_ps", "ps_5_0",
    "#define NUM_LIGHTS 4\n"
    "struct Light { float3 pos; float range; float3 color; float pad; };\n"
    "cbuffer Lights : register(b1) { Light g_Lights[NUM_LIGHTS]; float3 EyePos; float SpecPower; int NumActive; };\n"
    "Texture2D DiffuseMap : register(t0); Texture2D NormalMap : register(t1); SamplerState LinearWrap : register(s0);\n"
    "struct PSIn { float4 pos : SV_POSITION; float3 wpos : TEXCOORD1; float3 nrm : NORMAL; float2 uv : TEXCOORD0; float4 col : COLOR0; };\n"
    "float3 Shade(Light l, float3 p, float3 n, float3 v, float3 albedo) {\n"
    "    float3 d = l.pos - p; float dist = length(d);\n"
    "    if (dist > l.range) return 0;\n"
    "    d /= dist; float3 h = normalize(d + v); float nl = saturate(dot(n, d)); float s = pow(saturate(dot(n, h)), SpecPower); float a = saturate(1 - dist / l.range); return (albedo * nl + s) * l.color * a * a;\n"
    "}\n"
    "float4 main(PSIn i) : SV_Target0 {\n"
    "    float4 t = DiffuseMap.Sample(LinearWrap, i.uv) * i.col; clip(t.a - 0.1f); float3 n = normalize(i.nrm); float3 v = normalize(EyePos - i.wpos); float3 c = t.rgb * 0.05f;\n"
    "    [loop] for (int k = 0; k < NumActive; ++k) c += Shade(g_Lights[k], i.wpos, n, v, t.rgb);\n"
    "    return float4(c, t.a);\n"
    "}\n" },
  { "phong_vs", "vs_5_0",
    "cbuffer PerObject : register(b0) { float4x4 World; float4x4 View; float4x4 Proj; float4 Tint; };\n"
    "struct VSIn { float3 pos : POSITION; float3 nrm : NORMAL; float2 uv : TEXCOORD0; };\n"
    "struct VSOut { float4 pos : SV_POSITION; float3 wpos : TEXCOORD1; float3 nrm : NORMAL; float2 uv : TEXCOORD0; float4 col : COLOR0; };\n"
    "VSOut main(VSIn i, uint id : SV_VertexID) { VSOut o = (VSOut)0; float4 w = mul(World, float4(i.pos, 1.0f)); o.wpos = w.xyz; o.pos = mul(Proj, mul(View, w)); o.nrm = normalize(mul((float3x3)World, i.nrm)); o.uv = i.uv; o.col = Tint * (id & 1 ? 0.5 : 1.0); return o; }\n" },
  { "shadow", "ps_5_0",
    "Texture2DArray<float> Shadow : register(t5); SamplerComparisonState Cmp : register(s5); cbuffer S { float4x4 LVP[4]; float4 split; float texel; };\n"
    "float PCF(float3 uv, int c) { float s = 0; [unroll] for (int y = -1; y <= 1; y++) [unroll] for (int x = -1; x <= 1; x++) s += Shadow.SampleCmpLevelZero(Cmp, float3(uv.xy + float2(x, y) * texel, c), uv.z - 0.001); return s / 9.0; }\n"
    "float4 main(float4 p : SV_Position, float3 w : TEXCOORD0, float d : TEXCOORD1) : SV_Target { int c = 3; for (int i = 3; i >= 0; i--) if (d < split[i]) c = i; float4 q = mul(float4(w, 1), LVP[c]); q.xyz /= q.w; float2 uv = q.xy * float2(0.5, -0.5) + 0.5; float s = any(uv < 0) || any(uv > 1) ? 1 : PCF(float3(uv, q.z), c); static const float4 dbg[4] = { float4(1, 0, 0, 1), float4(0, 1, 0, 1), float4(0, 0, 1, 1), float4(1, 1, 0, 1) }; return s * dbg[c]; }\n" },
  { "skin", "vs_5_0",
    "#define MAX_BONES 64\n"
    "cbuffer Bones : register(b1) { row_major float4x3 g_Bones[MAX_BONES]; }; cbuffer Cam : register(b0) { float4x4 VP; };\n"
    "struct VI { float3 p : POSITION; float3 n : NORMAL; uint4 bi : BLENDINDICES; float4 bw : BLENDWEIGHT; float2 uv : TEXCOORD0; };\n"
    "struct VO { float2 uv : TEXCOORD0; float3 n : NORMAL; float4 p : SV_Position; };\n"
    "VO main(in VI v) { VO o; float4x3 m = 0; for (int i = 0; i < 4; i++) m += g_Bones[v.bi[i]] * v.bw[i]; float3 p = mul(float4(v.p, 1), m); o.p = mul(float4(p, 1), VP); o.n = normalize(mul(v.n, (float3x3)m)); o.uv = v.uv; return o; }\n" },
  { "ssao", "ps_5_0",
    "Texture2D<float> Depth; Texture2D<float3> Norm; Texture2D Noise; SamplerState PointS; SamplerState WrapS; cbuffer SSAO { float4x4 Proj; float4x4 InvProj; float4 Kernel[32]; float2 noiseScale; float radius, bias; };\n"
    "float3 vpos(float2 uv) { float z = Depth.SampleLevel(PointS, uv, 0); float4 p = mul(InvProj, float4(uv * float2(2, -2) + float2(-1, 1), z, 1)); return p.xyz / p.w; }\n"
    "float main(float4 sp : SV_Position, float2 uv : TEXCOORD0) : SV_Target { float3 p = vpos(uv); float3 n = normalize(Norm.SampleLevel(PointS, uv, 0) * 2 - 1); float3 r = float3(Noise.Sample(WrapS, uv * noiseScale).xy * 2 - 1, 0); float3 t = normalize(r - n * dot(r, n)); float3x3 tbn = float3x3(t, cross(n, t), n); float occ = 0; for (uint i = 0; i < 32; ++i) { float3 s = p + mul(Kernel[i].xyz, tbn) * radius; float4 o = mul(Proj, float4(s, 1)); o.xy = o.xy / o.w * float2(0.5, -0.5) + 0.5; float d = vpos(o.xy).z; occ += (d <= s.z - bias ? 1.0 : 0.0) * smoothstep(0, 1, radius / abs(p.z - d)); } return 1 - occ / 32; }\n" },
  { "tess", "ds_5_0",
    "cbuffer C { float4x4 VP; }; Texture2D H; SamplerState S; struct I { float3 p : POSITION; float2 uv : TEXCOORD0; }; struct PC { float e[3] : SV_TessFactor; float i : SV_InsideTessFactor; float3 mid : MID; }; struct O { float4 p : SV_Position; float2 uv : TEXCOORD0; };\n"
    "[domain(\"tri\")] O main(PC c, float3 b : SV_DomainLocation, const OutputPatch<I, 3> t) { O o; float3 p = t[0].p * b.x + t[1].p * b.y + t[2].p * b.z; o.uv = t[0].uv * b.x + t[1].uv * b.y + t[2].uv * b.z; p.y += H.SampleLevel(S, o.uv, 0).r + c.mid.y * 0; o.p = mul(VP, float4(p, 1)); return o; }\n" },
  { "tess", "hs_5_0",
    "cbuffer C { float3 eye; float maxT; }; struct I { float3 p : POSITION; float2 uv : TEXCOORD0; }; struct PC { float e[3] : SV_TessFactor; float i : SV_InsideTessFactor; float3 mid : MID; };\n"
    "float f(float3 a, float3 b) { return clamp(maxT / (distance((a + b) * 0.5, eye) + 0.01), 1, 64); }\n"
    "PC pc(InputPatch<I, 3> p, uint id : SV_PrimitiveID) { PC o; o.e[0] = f(p[1].p, p[2].p); o.e[1] = f(p[2].p, p[0].p); o.e[2] = f(p[0].p, p[1].p); o.i = (o.e[0] + o.e[1] + o.e[2]) / 3; o.mid = (p[0].p + p[1].p + p[2].p) / 3 + id; return o; }\n"
    "[domain(\"tri\")] [partitioning(\"fractional_odd\")] [outputtopology(\"triangle_cw\")] [outputcontrolpoints(3)] [patchconstantfunc(\"pc\")] [maxtessfactor(64.0)] I main(InputPatch<I, 3> p, uint i : SV_OutputControlPointID) { return p[i]; }\n" },
  { "tess_grid", "vs_4_0",
    "Texture2D Height; SamplerState S; cbuffer C { matrix WVP; float scale; } \n"
    "void main(uint vid : SV_VertexID, uint iid : SV_InstanceID, out float4 pos : SV_Position, out float2 uv : TEXCOORD0, out nointerpolation uint mat : MATID) { uv = float2(vid % 16, vid / 16) / 15.0; float h = Height.SampleLevel(S, uv, 0).r * scale; pos = mul(float4(uv.x * 2 - 1, h, uv.y * 2 - 1, 1), WVP); mat = iid; }\n" },
  { "tonemap", "ps_5_0",
    "Texture2D Hdr : register(t0); Texture2D Bloom : register(t1); Texture2D<float> Lum : register(t2); SamplerState L; cbuffer C { float key, bloom, gamma; uint mode; };\n"
    "float3 ACES(float3 x) { const float a = 2.51, b = 0.03, c = 2.43, d = 0.59, e = 0.14; return saturate((x * (a * x + b)) / (x * (c * x + d) + e)); } float3 Unc(float3 x) { float A = .15, B = .5, C = .1, D = .2, E = .02, F = .3; return ((x * (A * x + C * B) + D * E) / (x * (A * x + B) + D * F)) - E / F; }\n"
    "float4 main(float4 p : SV_Position, float2 uv : TEXCOORD0) : SV_Target { float3 c = Hdr.Sample(L, uv).rgb + Bloom.Sample(L, uv).rgb * bloom; float lum = exp(Lum.Load(int3(0, 0, 0))); c *= key / max(lum, 1e-4f); switch (mode) { case 0: c = c / (1 + c); break; case 1: c = ACES(c); break; case 2: c = Unc(c * 2) / Unc(11.2); break; default: c = saturate(c); break; } return float4(pow(abs(c), 1 / gamma), 1); }\n" },
  { "water", "ps_4_0",
    "Texture2D N0; Texture2D Refl; SamplerState S; cbuffer W { float time; float3 eye; float4 deep; float4 shallow; float2 dir[2] = { { 1, 0 }, { 0, 1 } }; }\n"
    "float4 main(float4 p : SV_Position, float4 cp : TEXCOORD0, float3 w : TEXCOORD1) : SV_Target { float3 n = 0; [unroll(2)] for (int i = 0; i < 2; i++) n += N0.Sample(S, w.xz * 0.1 * (i + 1) + dir[i] * time).xyz * 2 - 1; n = normalize(n.xzy); float2 s = cp.xy / cp.w * float2(.5, -.5) + .5; float3 v = normalize(eye - w); float f = 0.02 + 0.98 * pow(1 - saturate(dot(n, v)), 5); return lerp(lerp(deep, shallow, saturate(n.y)), Refl.Sample(S, s + n.xz * 0.02), f); }\n" },
  { "wire", "gs_4_0",
    "struct V { float4 p : SV_Position; float3 n : NORMAL; }; struct G { V v; noperspective float3 d : DIST; uint prim : PRIM; };\n"
    "[maxvertexcount(3)] void main(triangle V i[3], uint pid : SV_PrimitiveID, inout TriangleStream<G> s) { G o; for (uint k = 0; k < 3; k++) { o.v = i[k]; o.d = float3(k == 0, k == 1, k == 2); o.prim = pid; s.Append(o); } }\n" },
};
static ID3DBlob *build(const char *name, const char *src, const char *target, const D3D_SHADER_MACRO *def) {
    ID3DBlob *b = NULL, *e = NULL; HRESULT r = D3DCompile(src, strlen(src), name, def, NULL, "main", target, 0, 0, &b, &e);
    CHECK(SUCCEEDED(r) && b, "%s: %08lx %s", name, (unsigned long)r, e ? (char *)ID3D10Blob_GetBufferPointer(e) : ""); if (e) ID3D10Blob_Release(e); return b;
}

// ---- compute: cùng một phép tính ở hai bên ----
static ID3D11Device *dev; static ID3D11DeviceContext *ctx;
#define N 256
static ID3D11Buffer *buffer(UINT size, UINT bind, UINT stride, const void *init, D3D11_USAGE use) {
    D3D11_BUFFER_DESC d = { size, use, bind, use == D3D11_USAGE_STAGING ? D3D11_CPU_ACCESS_READ : 0, stride ? D3D11_RESOURCE_MISC_BUFFER_STRUCTURED : 0, stride }; D3D11_SUBRESOURCE_DATA s = { init, 0, 0 };
    ID3D11Buffer *b = NULL; HRESULT r = ID3D11Device_CreateBuffer(dev, &d, init ? &s : NULL, &b); CHECK(SUCCEEDED(r), "CreateBuffer %08lx", (unsigned long)r); return b;
}
static void run_cs(const char *name, const char *src, const void *in, UINT in_stride, void *out, UINT out_stride, const void *cb, UINT cb_size, UINT groups) {
    memset(out, 0, (size_t)out_stride * N); ID3DBlob *b = build(name, src, "cs_5_0", NULL); if (!b) return;
    ID3D11ComputeShader *cs = NULL; HRESULT r = ID3D11Device_CreateComputeShader(dev, ID3D10Blob_GetBufferPointer(b), ID3D10Blob_GetBufferSize(b), NULL, &cs); CHECK(SUCCEEDED(r), "%s: CreateComputeShader %08lx", name, (unsigned long)r); ID3D10Blob_Release(b); if (FAILED(r)) return;
    ID3D11Buffer *bi = buffer(in_stride * N, D3D11_BIND_SHADER_RESOURCE, in_stride, in, D3D11_USAGE_DEFAULT), *bo = buffer(out_stride * N, D3D11_BIND_UNORDERED_ACCESS, out_stride, NULL, D3D11_USAGE_DEFAULT), *bs = buffer(out_stride * N, 0, 0, NULL, D3D11_USAGE_STAGING), *bc = cb ? buffer(cb_size, D3D11_BIND_CONSTANT_BUFFER, 0, cb, D3D11_USAGE_DEFAULT) : NULL;
    ID3D11ShaderResourceView *sv = NULL; ID3D11UnorderedAccessView *uv = NULL, *none = NULL; ID3D11Device_CreateShaderResourceView(dev, (ID3D11Resource *)bi, NULL, &sv); ID3D11Device_CreateUnorderedAccessView(dev, (ID3D11Resource *)bo, NULL, &uv);
    ID3D11DeviceContext_CSSetShader(ctx, cs, NULL, 0); ID3D11DeviceContext_CSSetShaderResources(ctx, 0, 1, &sv); ID3D11DeviceContext_CSSetUnorderedAccessViews(ctx, 0, 1, &uv, NULL); if (bc) ID3D11DeviceContext_CSSetConstantBuffers(ctx, 0, 1, &bc);
    ID3D11DeviceContext_Dispatch(ctx, groups, 1, 1); ID3D11DeviceContext_CSSetUnorderedAccessViews(ctx, 0, 1, &none, NULL); ID3D11DeviceContext_CopyResource(ctx, (ID3D11Resource *)bs, (ID3D11Resource *)bo);
    D3D11_MAPPED_SUBRESOURCE m; if (SUCCEEDED(ID3D11DeviceContext_Map(ctx, (ID3D11Resource *)bs, 0, D3D11_MAP_READ, 0, &m))) { memcpy(out, m.pData, (size_t)out_stride * N); ID3D11DeviceContext_Unmap(ctx, (ID3D11Resource *)bs, 0); }
    if (bc) ID3D11Buffer_Release(bc);
    ID3D11ShaderResourceView_Release(sv); ID3D11UnorderedAccessView_Release(uv); ID3D11Buffer_Release(bi); ID3D11Buffer_Release(bo); ID3D11Buffer_Release(bs); ID3D11ComputeShader_Release(cs);
}
static bool near_(float a, float b, float tol) { return a == b || fabsf(a - b) <= tol * (1 + fabsf(b)) || (a != a && b != b); }
static void same(const char *name, const float *got, const float *want, int each, float tol, const char *const *part) {
    for (int k = 0; k < each; k++) { int wrong = 0, at = 0; for (int i = 0; i < N; i++) if (!near_(got[i * each + k], want[i * each + k], tol)) { if (!wrong) at = i; wrong++; } CHECK(!wrong, "%s.%s: %d/%d sai, mẫu %d được %.7g cần %.7g", name, part ? part[k] : "số", wrong, N, at, wrong ? got[at * each + k] : 0, wrong ? want[at * each + k] : 0); }
}
#define HEAD "struct I { float4 a, b; int4 i; uint4 u; }; StructuredBuffer<I> In : register(t0);\n"
typedef struct { float a[4], b[4]; int i[4]; unsigned u[4]; } In;
static In in[N]; static float got[N * 32], want[N * 32]; static int gi[N * 32], wi[N * 32];
static float dot3(const float *a, const float *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
static float sat(float x) { return x < 0 ? 0 : x > 1 ? 1 : x; }
static void compute(void) {
    {
        float src[N], dst[N];
        for (int i=0;i<N;i++) src[i]=(float)i;
        run_cs("methods",
            "struct Acc { float x; void add(float v) { x += v; } float scale(float k) { return this.x*k; } };"
            "StructuredBuffer<float> In:register(t0); RWStructuredBuffer<float> Out:register(u0);"
            "[numthreads(64,1,1)] void main(uint3 id:SV_DispatchThreadID) {"
            "Acc a; a.x=In[id.x]; a.add(3); Out[id.x]=a.scale(2); }",
            src,4,dst,4,NULL,0,N/64);
        for (int i=0;i<N;i++) CHECK(dst[i]==2*(i+3),"method %d = %g",i,dst[i]);
        D3D11_FEATURE_DATA_DOUBLES caps={0};
        if (SUCCEEDED(ID3D11Device_CheckFeatureSupport(dev,D3D11_FEATURE_DOUBLES,&caps,sizeof caps)) && caps.DoublePrecisionFloatShaderOps) {
            run_cs("double",
                "StructuredBuffer<float> In:register(t0); RWStructuredBuffer<float> Out:register(u0);"
                "[numthreads(64,1,1)] void main(uint3 id:SV_DispatchThreadID) {"
                "double x=In[id.x]; double y=x+16777216.0L; Out[id.x]=(float)(y-16777216.0L); }",
                src,4,dst,4,NULL,0,N/64);
            for (int i=0;i<N;i++) CHECK(dst[i]==src[i],"double %d = %g",i,dst[i]);
        }
    }
    unsigned s = 12345; for (int k = 0; k < N; k++) for (int c = 0; c < 4; c++) { s = s * 1664525 + 1013904223; in[k].a[c] = (float)(int)(s >> 8) / 16777216.f * 8 - 4; s = s * 1664525 + 1013904223; in[k].b[c] = (float)(int)(s >> 8) / 16777216.f * 8 - 4; s = s * 1664525 + 1013904223; in[k].i[c] = (int)(s >> 20) - 2048; s = s * 1664525 + 1013904223; in[k].u[c] = s; }
    { // hàm toán
        static const char *const nm[] = { "sin", "cos", "sqrt", "exp", "log", "pow", "frac", "floor", "atan2", "asin", "acos", "atan", "lerp", "smoothstep", "step", "fmod", "dot", "len", "round", "sign", "rsqrt", "tanh", "tan", "radians" };
        run_cs("math", HEAD "struct O { float v[24]; }; RWStructuredBuffer<O> Out : register(u0); [numthreads(64,1,1)] void main(uint3 id : SV_DispatchThreadID) { I x = In[id.x]; float a = x.a.x, b = x.b.x, p = abs(x.a.y); O o; o.v[0] = sin(a); o.v[1] = cos(a); o.v[2] = sqrt(p); o.v[3] = exp(a); o.v[4] = log(p + 0.1); o.v[5] = pow(p, 2.2); o.v[6] = frac(a); o.v[7] = floor(a); o.v[8] = atan2(a, b); o.v[9] = asin(a / 4); o.v[10] = acos(a / 4); o.v[11] = atan(a);\n"
            "o.v[12] = lerp(a, b, 0.3); o.v[13] = smoothstep(-2, 2, a); o.v[14] = step(a, b); o.v[15] = fmod(a * 3, b); o.v[16] = dot(x.a, x.b); o.v[17] = length(x.a.xyz - x.b.xyz); o.v[18] = round(a * 2); o.v[19] = sign(a); o.v[20] = rsqrt(p + 1); o.v[21] = tanh(a); o.v[22] = tan(a / 4); o.v[23] = radians(a) + degrees(b); Out[id.x] = o; }", in, sizeof(In), got, 96, NULL, 0, 4);
        for (int k = 0; k < N; k++) { float a = in[k].a[0], b = in[k].b[0], p = fabsf(in[k].a[1]), t = sat((a + 2) / 4), d[3] = { in[k].a[0] - in[k].b[0], in[k].a[1] - in[k].b[1], in[k].a[2] - in[k].b[2] }; float v[24] = { sinf(a), cosf(a), sqrtf(p), expf(a), logf(p + 0.1f), powf(p, 2.2f), a - floorf(a), floorf(a), atan2f(a, b), asinf(a / 4), acosf(a / 4), atanf(a), a + (b - a) * 0.3f, t * t * (3 - 2 * t), b >= a, fmodf(a * 3, b), dot3(in[k].a, in[k].b) + in[k].a[3] * in[k].b[3], sqrtf(dot3(d, d)), rintf(a * 2), (float)((a > 0) - (a < 0)), 1 / sqrtf(p + 1), tanhf(a), tanf(a / 4), a * 0.01745329252f + b * 57.29577951f }; memcpy(want + k * 24, v, 96); }
        same("math", got, want, 24, 2e-4f, nm);
    }
    { // số nguyên và bit
        run_cs("int", HEAD "struct O { int v[20]; }; RWStructuredBuffer<O> Out : register(u0); [numthreads(64,1,1)] void main(uint3 id : SV_DispatchThreadID) { I x = In[id.x]; int a = x.i.x, b = x.i.y; uint u = x.u.x, w = x.u.y; if (b == 0) b = 7; O o; o.v[0] = a / b; o.v[1] = a % b; o.v[2] = u / (w >> 8 | 1); o.v[3] = u % 1000; o.v[4] = a << 3; o.v[5] = a >> 2; o.v[6] = u >> 5; o.v[7] = a & b; o.v[8] = a ^ ~b; o.v[9] = countbits(u); o.v[10] = reversebits(u); o.v[11] = firstbithigh(u); o.v[12] = firstbitlow(u); o.v[13] = firstbithigh(a);\n"
            "o.v[14] = max(a, b) - min(a, b); o.v[15] = clamp(a, -100, 100); o.v[16] = asint(x.a.x); o.v[17] = f32tof16(1.5f) + (int)x.a.x; o.v[18] = (a > b) + (u > w) * 2 + (a != b && u >= w ? 4 : 0); o.v[19] = abs(a) * sign(b) + u * 3; Out[id.x] = o; }", in, sizeof(In), gi, 80, NULL, 0, 4);
        int wrong[20] = { 0 }; for (int k = 0; k < N; k++) { int a = in[k].i[0], b = in[k].i[1] ? in[k].i[1] : 7, fa; unsigned u = in[k].u[0], w = in[k].u[1], rv = 0; for (int q = 0; q < 32; q++) rv |= (u >> q & 1) << (31 - q); memcpy(&fa, &in[k].a[0], 4); int na = a < 0 ? ~a : a;
            int v[20] = { a / b, a % b, (int)(u / (w >> 8 | 1)), (int)(u % 1000), (int)((unsigned)a << 3), a >> 2, (int)(u >> 5), a & b, a ^ ~b, __builtin_popcount(u), (int)rv, u ? 31 - __builtin_clz(u) : -1, u ? __builtin_ctz(u) : -1, na ? 31 - __builtin_clz((unsigned)na) : -1, a > b ? a - b : b - a, a < -100 ? -100 : a > 100 ? 100 : a, fa, 0x3e00 + (int)in[k].a[0], (a > b) + (u > w) * 2 + (a != b && u >= w ? 4 : 0), (int)((unsigned)((a < 0 ? -a : a) * ((b > 0) - (b < 0))) + u * 3) }; memcpy(wi + k * 20, v, 80); for (int q = 0; q < 20; q++) if (gi[k * 20 + q] != v[q]) { if (!wrong[q]) printf("  int[%d] mẫu %d: được %d cần %d\n", q, k, gi[k * 20 + q], v[q]); wrong[q]++; } }
        for (int q = 0; q < 20; q++) CHECK(!wrong[q], "số nguyên mục %d: %d sai", q, wrong[q]);
    }
    { // ma trận, cbuffer, mảng chỉ số động, vòng lặp, hàm có out và return sớm
        struct { float m[4][4], r[4][4]; float arr[6][4]; int n; float k[3]; } cb; for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) { cb.m[i][j] = (float)(i * 4 + j + 1) * 0.1f; cb.r[i][j] = (float)((i + 1) * (j + 2) % 7) * 0.25f; } for (int i = 0; i < 6; i++) for (int j = 0; j < 4; j++) cb.arr[i][j] = (float)(i * 10 + j); cb.n = 5; cb.k[0] = 0.5f; cb.k[1] = 1.5f; cb.k[2] = 2.5f;
        run_cs("matrix", HEAD "cbuffer C : register(b0) { float4x4 M; row_major float4x4 R; float4 arr[6]; int n; float3 k; }; struct O { float v[16]; }; RWStructuredBuffer<O> Out : register(u0); static const float tab[5] = { 1, 2, 4, 8, 16 };\n"
            "float find(float x, out int at) { at = -1; for (int i = 0; i < n; i++) { if (arr[i].y > x) { at = i; return arr[i].z; } if (i == 3) continue; at = i + 100; } return -1; } float cls(float x) { if (x < 0) { if (x < -2) return 1; return 2; } if (x > 2) return 3; x *= 2; return x; }\n"
            "[numthreads(64,1,1)] void main(uint3 id : SV_DispatchThreadID) { I x = In[id.x]; O o; float4 a = mul(x.a, M), b = mul(M, x.a), c = mul(x.a, R); o.v[0] = a.y; o.v[1] = b.y; o.v[2] = c.z; float4x4 T = mul(M, transpose(R)); o.v[3] = T[1][2]; o.v[4] = mul(T, x.b).w; o.v[5] = arr[id.x % 6][id.x & 3]; o.v[6] = tab[id.x % 5]; int at; o.v[7] = find(x.a.x * 10, at); o.v[8] = at; o.v[9] = cls(x.a.x);\n"
            "float loc[4]; for (int i = 0; i < 4; i++) loc[i] = x.a[i] * k[i % 3]; loc[id.x & 3] += 10; o.v[10] = loc[0] + loc[1] * 2 + loc[2] * 4 + loc[3] * 8; float s = 0; int j = 0; while (true) { if (++j > (int)(id.x % 9)) break; if (j & 1) continue; s += j; } o.v[11] = s; float3x3 m3 = (float3x3)R; o.v[12] = determinant(m3); float4 sw = x.a; sw.zx = sw.xy; sw.w += sw.z; o.v[13] = sw.x + sw.z * 3 + sw.w; int e = 0; switch (id.x % 5) { case 0: e = 5; break; case 1: case 2: e = 6; if (x.a.x > 0) break; e = 7; break; case 3: e = 8; break; default: e = 9; } o.v[14] = e; o.v[15] = dot(reflect(x.a.xyz, normalize(x.b.xyz)), cross(x.a.xyz, k)); Out[id.x] = o; }", in, sizeof(In), got, 64, &cb, sizeof cb, 4);
        for (int q = 0; q < N; q++) {
            const float *A = in[q].a, *B = in[q].b; float *w = want + q * 16; float T[4][4]; // M trong shader xếp cột: M[r][c] = cb.m[c][r]
            #define M_(r, c) cb.m[c][r]
            w[0] = w[1] = w[2] = 0; for (int i = 0; i < 4; i++) { w[0] += A[i] * M_(i, 1); w[1] += M_(1, i) * A[i]; w[2] += A[i] * cb.r[i][2]; } for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) { T[i][j] = 0; for (int k = 0; k < 4; k++) T[i][j] += M_(i, k) * cb.r[j][k]; } w[3] = T[1][2]; w[4] = 0; for (int i = 0; i < 4; i++) w[4] += T[3][i] * B[i];
            w[5] = cb.arr[q % 6][q & 3]; w[6] = (float)(1 << (q % 5)); int at = -1; float f = -1; for (int i = 0; i < 5; i++) { if (cb.arr[i][1] > A[0] * 10) { at = i; f = cb.arr[i][2]; break; } if (i == 3) continue; at = i + 100; } w[7] = f; w[8] = (float)at; w[9] = A[0] < 0 ? (A[0] < -2 ? 1 : 2) : A[0] > 2 ? 3 : A[0] * 2;
            float loc[4]; for (int i = 0; i < 4; i++) loc[i] = A[i] * cb.k[i % 3]; loc[q & 3] += 10; w[10] = loc[0] + loc[1] * 2 + loc[2] * 4 + loc[3] * 8; w[11] = 0; for (int j = 1; j <= q % 9; j++) if (!(j & 1)) w[11] += (float)j;
            float (*r)[4] = cb.r; w[12] = r[0][0] * (r[1][1] * r[2][2] - r[1][2] * r[2][1]) - r[0][1] * (r[1][0] * r[2][2] - r[1][2] * r[2][0]) + r[0][2] * (r[1][0] * r[2][1] - r[1][1] * r[2][0]); w[13] = A[1] + A[0] * 3 + A[3] + A[0]; int e = q % 5; w[14] = e == 0 ? 5 : e < 3 ? (A[0] > 0 ? 6 : 7) : e == 3 ? 8 : 9;
            float l = 1 / sqrtf(dot3(B, B)), n[3] = { B[0] * l, B[1] * l, B[2] * l }, d = 2 * dot3(A, n), R[3] = { A[0] - d * n[0], A[1] - d * n[1], A[2] - d * n[2] }, X[3] = { A[1] * cb.k[2] - A[2] * cb.k[1], A[2] * cb.k[0] - A[0] * cb.k[2], A[0] * cb.k[1] - A[1] * cb.k[0] }; w[15] = dot3(R, X);
        }
        static const char *const nm[] = { "v*M", "M*v", "v*R", "M*Rt", "T*v", "cb[i][j]", "bảng hằng", "tìm", "out", "return sớm", "mảng động", "while", "det", "swizzle", "switch", "reflect" }; same("matrix", got, want, 16, 1e-4f, nm);
    }
    { // groupshared, rào chắn, cộng nguyên tử
        run_cs("group", HEAD "RWStructuredBuffer<uint> Out : register(u0); groupshared uint sum; groupshared uint g[64]; [numthreads(64,1,1)] void main(uint3 id : SV_DispatchThreadID, uint gi : SV_GroupIndex) { if (gi == 0) sum = 0; GroupMemoryBarrierWithGroupSync(); g[gi] = In[id.x].u.x & 255; InterlockedAdd(sum, g[gi]); GroupMemoryBarrierWithGroupSync(); uint pre = 0; for (uint k = 0; k <= gi; k++) pre += g[k]; Out[id.x] = pre * 65536 + sum; }", in, sizeof(In), gi, 4, NULL, 0, 4);
        int wrong = 0; for (int g = 0; g < 4; g++) { unsigned sum = 0, pre = 0; for (int k = 0; k < 64; k++) sum += in[g * 64 + k].u[0] & 255; for (int k = 0; k < 64; k++) { pre += in[g * 64 + k].u[0] & 255; if ((unsigned)gi[g * 64 + k] != pre * 65536 + sum) wrong++; } } CHECK(!wrong, "groupshared: %d sai", wrong);
    }
    { // ghi từng trường, từng thành phần của struct trong RWStructuredBuffer, đọc lại rồi sửa
        run_cs("field", HEAD "struct S { float2 t; float3 p[2]; float w; }; struct O { float a; S s; float4 q; float3x2 m; }; RWStructuredBuffer<O> Out : register(u0); [numthreads(64,1,1)] void main(uint3 id : SV_DispatchThreadID) { uint i = id.x; Out[i].a = In[i].b.w; Out[i].s.t = In[i].a.yx; Out[i].s.p[i & 1] = In[i].a.xyz; Out[i].s.p[1 - (i & 1)].zx = In[i].b.xy; Out[i].s.p[1 - (i & 1)].y = 5; Out[i].s.w = In[i].i.z; Out[i].q.yw = In[i].b.zw; Out[i].q.xz = float2(Out[i].a, Out[i].s.t.y) * 2; float3x2 m = float3x2(In[i].a, In[i].b.xy); m[1] += 1; m[i % 3].y = 9; Out[i].m = m; Out[i].q.w += m[2][i & 1]; }", in, sizeof(In), got, 80, NULL, 0, 4);
        for (int q = 0; q < N; q++) { const float *A = in[q].a, *B = in[q].b; float *w = want + q * 20; int o = q & 1; w[0] = B[3]; w[1] = A[1]; w[2] = A[0]; for (int k = 0; k < 3; k++) w[3 + o * 3 + k] = A[k]; float *z = w + 3 + (1 - o) * 3; z[2] = B[0]; z[0] = B[1]; z[1] = 5; w[9] = (float)in[q].i[2]; w[11] = B[2]; w[13] = B[3]; w[10] = w[0] * 2; w[12] = w[2] * 2; float m[3][2] = { { A[0], A[1] }, { A[2] + 1, A[3] + 1 }, { B[0], B[1] } }; m[q % 3][1] = 9; for (int c = 0; c < 2; c++) for (int r = 0; r < 3; r++) w[14 + c * 3 + r] = m[r][c]; w[13] += m[2][q & 1]; }
        same("field", got, want, 20, 1e-5f, NULL);
    }
    { // GGX, đúng như shader PBR
        run_cs("ggx", HEAD "RWStructuredBuffer<float4> Out : register(u0); static const float PI = 3.14159265359; float D(float n, float r) { float a = r * r, a2 = a * a; float d = n * n * (a2 - 1) + 1; return a2 / (PI * d * d); } float G(float n, float r) { float k = (r + 1) * (r + 1) / 8; return n / (n * (1 - k) + k); } [numthreads(64,1,1)] void main(uint3 id : SV_DispatchThreadID) { I x = In[id.x]; float3 N = normalize(x.a.xyz), V = normalize(x.b.xyz), L = normalize(float3(1, 2, 3)), H = normalize(V + L); float r = saturate(abs(x.a.w) * 0.25 + 0.05); float nv = saturate(dot(N, V)), nl = saturate(dot(N, L)); float3 F = 0.04 + 0.96 * pow(1 - saturate(dot(H, V)), 5); Out[id.x] = float4(D(saturate(dot(N, H)), r) * G(nv, r) * G(nl, r) * F / (4 * nv * nl + 0.001), nl); }", in, sizeof(In), got, 16, NULL, 0, 4);
        for (int q = 0; q < N; q++) { float NN[3], V[3], L[3] = { 1, 2, 3 }, H[3]; float a = 1 / sqrtf(dot3(in[q].a, in[q].a)), b = 1 / sqrtf(dot3(in[q].b, in[q].b)), c = 1 / sqrtf(14); for (int k = 0; k < 3; k++) { NN[k] = in[q].a[k] * a; V[k] = in[q].b[k] * b; L[k] *= c; H[k] = V[k] + L[k]; } float h = 1 / sqrtf(dot3(H, H)); for (int k = 0; k < 3; k++) H[k] *= h; float r = sat(fabsf(in[q].a[3]) * 0.25f + 0.05f), nv = sat(dot3(NN, V)), nl = sat(dot3(NN, L)), nh = sat(dot3(NN, H)); float a2 = r * r * r * r, d = nh * nh * (a2 - 1) + 1, k = (r + 1) * (r + 1) / 8; float F = 0.04f + 0.96f * powf(1 - sat(dot3(H, V)), 5); float v = a2 / (3.14159265359f * d * d) * (nv / (nv * (1 - k) + k)) * (nl / (nl * (1 - k) + k)) * F / (4 * nv * nl + 0.001f); want[q * 4] = want[q * 4 + 1] = want[q * 4 + 2] = v; want[q * 4 + 3] = nl; }
        same("ggx", got, want, 4, 3e-3f, NULL);
    }
}
static void reflect(void) {
    const char *src = "Texture2D Tex : register(t2); SamplerState Smp : register(s1); cbuffer Cam : register(b3) { float4x4 VP; float3 eye; float t; float2 a[3]; }; float4 tint = { 1, 0.5, 0.25, 1 }; struct V { float4 p : SV_Position; float2 uv : TEXCOORD0; float f : TEXCOORD1; }; float4 main(V i) : SV_Target1 { return Tex.Sample(Smp, i.uv) * tint * a[1].y + mul(VP, eye.xyzz) * i.f; }";
    ID3DBlob *b = build("reflect", src, "ps_5_0", NULL); if (!b) return; ID3D11ShaderReflection *r = NULL; HRESULT h = D3DReflect(ID3D10Blob_GetBufferPointer(b), ID3D10Blob_GetBufferSize(b), &IID_ID3D11ShaderReflection, (void **)&r); CHECK(SUCCEEDED(h) && r, "D3DReflect %08lx", (unsigned long)h); if (!r) return;
    D3D11_SHADER_DESC d; r->lpVtbl->GetDesc(r, &d); CHECK(d.ConstantBuffers == 2 && d.BoundResources == 4 && d.InputParameters == 3 && d.OutputParameters == 1 && d.InstructionCount > 4 && (d.Version >> 4 & 15) == 5, "GetDesc: %u cbuffer, %u tài nguyên, %u vào, %u ra, %u lệnh", d.ConstantBuffers, d.BoundResources, d.InputParameters, d.OutputParameters, d.InstructionCount);
    D3D11_SHADER_INPUT_BIND_DESC bd; h = r->lpVtbl->GetResourceBindingDescByName(r, "Tex", &bd); CHECK(!h && bd.BindPoint == 2 && bd.Type == D3D_SIT_TEXTURE && bd.Dimension == D3D_SRV_DIMENSION_TEXTURE2D, "bind Tex"); h = r->lpVtbl->GetResourceBindingDescByName(r, "Smp", &bd); CHECK(!h && bd.BindPoint == 1 && bd.Type == D3D_SIT_SAMPLER, "bind Smp"); CHECK(FAILED(r->lpVtbl->GetResourceBindingDescByName(r, "Khong", &bd)), "tên không có");
    ID3D11ShaderReflectionConstantBuffer *cb = r->lpVtbl->GetConstantBufferByName(r, "Cam"); D3D11_SHADER_BUFFER_DESC cd; h = cb->lpVtbl->GetDesc(cb, &cd); CHECK(!h && cd.Size == 128 && cd.Variables == 4, "Cam: %u byte, %u biến", cd.Size, cd.Variables);
    D3D11_SHADER_VARIABLE_DESC vd; D3D11_SHADER_TYPE_DESC td; ID3D11ShaderReflectionVariable *v = cb->lpVtbl->GetVariableByName(cb, "a"); h = v->lpVtbl->GetDesc(v, &vd); ID3D11ShaderReflectionType *t = v->lpVtbl->GetType(v); t->lpVtbl->GetDesc(t, &td); CHECK(!h && vd.StartOffset == 80 && vd.Size == 40 && td.Elements == 3 && td.Columns == 2 && td.Type == D3D_SVT_FLOAT, "a: %u, %u byte, %u phần tử", vd.StartOffset, vd.Size, td.Elements);
    v = cb->lpVtbl->GetVariableByName(cb, "VP"); t = v->lpVtbl->GetType(v); t->lpVtbl->GetDesc(t, &td); CHECK(td.Class == D3D_SVC_MATRIX_COLUMNS && td.Rows == 4, "VP: lớp %d", td.Class); v = cb->lpVtbl->GetVariableByName(cb, "t"); v->lpVtbl->GetDesc(v, &vd); CHECK(vd.StartOffset == 76 && !(vd.uFlags & D3D_SVF_USED), "t ở %u", vd.StartOffset);
    v = r->lpVtbl->GetVariableByName(r, "tint"); h = v->lpVtbl->GetDesc(v, &vd); CHECK(!h && vd.DefaultValue && ((float *)vd.DefaultValue)[1] == 0.5f, "giá trị đầu của tint"); v = r->lpVtbl->GetVariableByName(r, "khong"); CHECK(FAILED(v->lpVtbl->GetDesc(v, &vd)), "biến không có");
    D3D11_SIGNATURE_PARAMETER_DESC sd; r->lpVtbl->GetInputParameterDesc(r, 2, &sd); CHECK(!strcmp(sd.SemanticName, "TEXCOORD") && sd.SemanticIndex == 1 && sd.Register == 1 && sd.Mask == 4, "TEXCOORD1: v%u mặt nạ %u", sd.Register, sd.Mask); r->lpVtbl->GetOutputParameterDesc(r, 0, &sd); CHECK(sd.SystemValueType == D3D_NAME_TARGET && sd.Register == 1, "SV_Target1: %d o%u", sd.SystemValueType, sd.Register);
    r->lpVtbl->Release(r);
    ID3DBlob *t1 = NULL; h = D3DDisassemble(ID3D10Blob_GetBufferPointer(b), ID3D10Blob_GetBufferSize(b), 0, NULL, &t1); CHECK(!h && t1 && strstr(ID3D10Blob_GetBufferPointer(t1), "sample "), "D3DDisassemble"); if (t1) ID3D10Blob_Release(t1);
    t1 = NULL; h = D3DGetInputSignatureBlob(ID3D10Blob_GetBufferPointer(b), ID3D10Blob_GetBufferSize(b), &t1); CHECK(!h && t1, "D3DGetInputSignatureBlob"); if (t1) ID3D10Blob_Release(t1); t1 = NULL; h = D3DStripShader(ID3D10Blob_GetBufferPointer(b), ID3D10Blob_GetBufferSize(b), D3DCOMPILER_STRIP_REFLECTION_DATA, &t1); CHECK(!h && t1 && ID3D10Blob_GetBufferSize(t1) < ID3D10Blob_GetBufferSize(b), "D3DStripShader"); if (t1) ID3D10Blob_Release(t1); ID3D10Blob_Release(b);
}
typedef struct { ID3DInclude i; int opened, closed; } Inc;
static HRESULT STDMETHODCALLTYPE inc_open(ID3DInclude *i, D3D_INCLUDE_TYPE t, LPCSTR n, LPCVOID p, LPCVOID *d, UINT *z) { (void)t; (void)p; ((Inc *)i)->opened++; const char *s = !strcmp(n, "a.hlsli") ? "#include \"b.hlsli\"\nfloat4 fa(float x) { return fb(x); }\n" : !strcmp(n, "b.hlsli") ? "float4 fb(float x) { return x * K; }\n" : NULL; if (!s) return E_FAIL; *d = s; *z = (UINT)strlen(s); return S_OK; }
static HRESULT STDMETHODCALLTYPE inc_close(ID3DInclude *i, LPCVOID d) { (void)d; ((Inc *)i)->closed++; return S_OK; }
static void errors(void) {
    static const struct { const char *src, *want; } t[] = { { "float4 main() : SV_Target { return foo; }", "x.hlsl(1,36-38): error X3004: undeclared identifier 'foo'" }, { "float4 main() : SV_Target {\n  return 1 }", "x.hlsl(2,12): error X3000: syntax error: unexpected token '}'" }, { "float4 main() : SV_Target { float3 a = float2(1, 2); return a.xyzz; }", "error X3017" }, { "float4 f() : SV_Target { return 1; }", "error X3501: 'main': entrypoint not found" }, { "float f(float x) { return f(x); } float4 main() : SV_Target { return f(1); }", "error X3500" }, { "#include \"khong.h\"\n", "error X1507" }, { "#error dung lai\n", "error X1520: dung lai" } };
    for (size_t k = 0; k < sizeof t / sizeof *t; k++) { ID3DBlob *b = NULL, *e = NULL; HRESULT r = D3DCompile(t[k].src, strlen(t[k].src), "x.hlsl", NULL, NULL, "main", "ps_5_0", 0, 0, &b, &e); CHECK(FAILED(r) && !b && e && strstr(ID3D10Blob_GetBufferPointer(e), t[k].want), "lỗi %d: %08lx %s", (int)k, (unsigned long)r, e ? (char *)ID3D10Blob_GetBufferPointer(e) : "không có lời báo"); if (e) ID3D10Blob_Release(e); }
    static ID3DIncludeVtbl vt = { inc_open, inc_close }; Inc i = { { &vt }, 0, 0 }; D3D_SHADER_MACRO m[] = { { "K", "float4(1, 2, 3, 4)" }, { NULL, NULL } }; const char *s = "#include \"a.hlsli\"\nfloat4 main(float x : X) : SV_Target { return fa(x); }"; ID3DBlob *b = NULL, *e = NULL; HRESULT r = D3DCompile(s, strlen(s), "x.hlsl", m, &i.i, "main", "ps_5_0", 0, 0, &b, &e); CHECK(SUCCEEDED(r) && b && i.opened == 2 && i.closed == 2, "ID3DInclude: %08lx mở %d đóng %d %s", (unsigned long)r, i.opened, i.closed, e ? (char *)ID3D10Blob_GetBufferPointer(e) : ""); if (b) ID3D10Blob_Release(b); if (e) ID3D10Blob_Release(e);
    b = NULL; const char *pp = "#define A(x) x + 1\n#if 1\nint y = A(2);\n#endif\n"; r = D3DPreprocess(pp, strlen(pp), "p.hlsl", NULL, NULL, &b, NULL); CHECK(SUCCEEDED(r) && b && strstr(ID3D10Blob_GetBufferPointer(b), "int y = 2 + 1"), "D3DPreprocess"); if (b) ID3D10Blob_Release(b);
}
int main(int argc, char **argv) {
    ID3DBlob *fp=build("double_mul","float main(float x:X):SV_Target { double d=x; return (float)(d*d); }","ps_5_0",NULL);
    if (fp) ID3D10Blob_Release(fp);
    ID3DBlob *sm=build("sm51","cbuffer C:register(b2,space2){float4 k;} Texture2D tex:register(t3,space3); SamplerState s:register(s1,space1);"
        "float4 main(float2 uv:TEXCOORD):SV_Target {return tex.Sample(s,uv)*k;}","ps_5_1",NULL);
    if (sm) {
        const DWORD *w=ID3D10Blob_GetBufferPointer(sm);
        size_t n=ID3D10Blob_GetBufferSize(sm)/4;
        bool code=false,bindings=false;
        for (size_t i=8;n>=8 && i<n && i-8<w[7];i++) {
            size_t j=w[i]/4;
            if (j>=n || n-j<3) continue;
            if (w[j]==0x58454853) code=w[j+2]==0x51;
            if (w[j]==0x46454452 && n-j>=13 && w[j+4]==3 && w[j+12]==40) {
                size_t off=w[j+5]/4;
                if (off>n-j-2 || n-j-2-off<30) continue;
                const DWORD *r=w+j+2+off;
                unsigned seen=0;
                for (int k=0;k<3;k++,r+=10)
                    if (r[8]==r[5] && r[8]<=3) seen|=1u<<r[8];
                bindings=seen==14;
            }
        }
        CHECK(code && bindings,"ps_5_1 SHEX/RDEF");
        ID3D10Blob_Release(sm);
    }
    for (size_t k = 0; k < sizeof samples / sizeof *samples; k++) { ID3DBlob *b = build(samples[k].name, samples[k].src, samples[k].target, NULL); if (b && argc > 1) { char p[512]; snprintf(p, sizeof p, "%s\\%s.dxbc", argv[1], samples[k].name); FILE *f = fopen(p, "wb"); if (f) { fwrite(ID3D10Blob_GetBufferPointer(b), 1, ID3D10Blob_GetBufferSize(b), f); fclose(f); } } if (b) ID3D10Blob_Release(b); }
    printf("biên dịch mẫu: %d đạt, %d sai\n", good, bad); reflect(); errors(); printf("cộng reflection và lỗi: %d đạt, %d sai\n", good, bad); fflush(stdout);
    HRESULT r = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &dev, NULL, &ctx); if (FAILED(r)) { printf("bỏ qua phần chạy thật: không có Direct3D 11 (%08lx)\n", (unsigned long)r); } else {
        for (size_t k = 0; k < sizeof samples / sizeof *samples; k++) { ID3DBlob *b = build(samples[k].name, samples[k].src, samples[k].target, NULL); if (!b) continue; void *p = ID3D10Blob_GetBufferPointer(b); SIZE_T n = ID3D10Blob_GetBufferSize(b); IUnknown *s = NULL; char t = samples[k].target[0]; r = t == 'v' ? ID3D11Device_CreateVertexShader(dev, p, n, NULL, (ID3D11VertexShader **)&s) : t == 'p' ? ID3D11Device_CreatePixelShader(dev, p, n, NULL, (ID3D11PixelShader **)&s) : t == 'g' ? ID3D11Device_CreateGeometryShader(dev, p, n, NULL, (ID3D11GeometryShader **)&s) : t == 'h' ? ID3D11Device_CreateHullShader(dev, p, n, NULL, (ID3D11HullShader **)&s) : t == 'd' ? ID3D11Device_CreateDomainShader(dev, p, n, NULL, (ID3D11DomainShader **)&s) : ID3D11Device_CreateComputeShader(dev, p, n, NULL, (ID3D11ComputeShader **)&s); CHECK(SUCCEEDED(r) && s, "%s: tạo shader %08lx", samples[k].name, (unsigned long)r); if (s) IUnknown_Release(s); ID3D10Blob_Release(b); }
        compute(); ID3D11DeviceContext_Release(ctx); ID3D11Device_Release(dev);
    }
    printf("%s: %d đạt, %d sai\n", bad ? "SAI" : "đạt", good, bad); fflush(stdout); return bad ? 1 : 0;
}
