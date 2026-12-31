// Tự kiểm lớp Direct3D 11: vẽ vào ảnh nhỏ, đọc ngược từng điểm rồi so với số tính trước. In "đạt" hoặc "SAI" cho từng mục, mã thoát 1 nếu có mục sai.
// d11.exe [chữ...]: chỉ chạy các mục có một trong các chữ đó trong tên. Shader ghép tay bằng d3d_dxbc.h.
#include <windows.h>
#include <d3d11_4.h>
#include <dxgi1_6.h>
#include <d3dcommon.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "d3d_dxbc.h"

static int good, bad; static int only_n; static char **only; static const char *section;
static bool begin(const char *name) { section = name; for (int k = 0; k < only_n; k++) if (strstr(name, only[k])) return true; return !only_n; }
static void check(bool ok, const char *what, double got = 0, double must = 0) { if (ok) good++; else { bad++; printf("SAI %s, %s: được %g, phải là %g\n", section, what, got, must); fflush(stdout); } }
static void hr(HRESULT r, const char *what) { if (FAILED(r)) { bad++; printf("SAI %s, %s: %08lx\n", section, what, (unsigned long)r); fflush(stdout); } else good++; }
#define OK(x) hr(x, #x)
#define REL(p) do { if (p) { (p)->Release(); p = NULL; } } while (0)
static ID3D11Device *dev; static ID3D11DeviceContext *ctx; static D3D_FEATURE_LEVEL level;
static bool query_result(ID3D11Query *q, void *data, UINT size) {
    memset(data, 0xff, size);
    HRESULT hr = S_FALSE;
    for (int i = 0; i < 5000 && hr == S_FALSE; i++) {
        hr = ctx->GetData(q, data, size, 0);
        if (hr == S_FALSE) Sleep(1);
    }
    check(hr == S_OK, "GetData S_OK", hr, S_OK);
    return hr == S_OK;
}
static void statistics(bool valid, bool zero, const char *name) {
    if (zero && !getenv("VIGIL_REQUIRE_STATS")) printf("BỎ QUA %s: toàn số 0, không xác nhận được bộ đếm GPU\n", name);
    else check(valid, name);
}

// ==== shader ====
enum { SAMPLE_L = 72, USHR = 85, ISHL = 41, FTOU = 28, EMIT = 19, CUT = 9, GSIN = 1, STRUCT_LD = 167, STRUCT_ST = 168, RAW_LD = 165, RAW_ST = 166, ALLOC = 178, CONSUME = 179, ATOMIC_IADD = 173 };
enum { D1D = 2, D2D = 3, D3D = 5, DCUBE = 6, D1DA = 7, D2DA = 8, DCUBEA = 10 };
static void globals(Code &c) { op(c, 106 | 1 << 11, {}); }
static std::vector<BYTE> pack(UINT kind, const std::vector<Sig> &in, const std::vector<Sig> &out, const std::vector<Sig> &patch, const Code &body) { // như dxbc() nhưng có thêm PCSG
    auto put = [](std::vector<BYTE> &b, UINT v) { for (int k = 0; k < 4; k++) b.push_back((BYTE)(v >> 8 * k)); };
    std::vector<BYTE> a = dxbc(kind, in, out, body), p = dxbc(kind, in, patch, body); // mượn cách ghép chữ ký của dxbc()
    auto chunk = [&](std::vector<BYTE> &f, int k) { UINT at = *(UINT *)&f[32 + 4 * k], n = *(UINT *)&f[at + 4]; return std::vector<BYTE>(f.begin() + at, f.begin() + at + 8 + n); };
    std::vector<BYTE> part[4] = { chunk(a, 0), chunk(a, 1), chunk(p, 1), chunk(a, 2) }; memcpy(&part[2][0], "PCSG", 4);
    std::vector<BYTE> f; f.insert(f.end(), { 'D', 'X', 'B', 'C' }); f.insert(f.end(), 16, 0); put(f, 1); UINT total = 32 + 16; for (auto &q : part) total += (UINT)q.size(); put(f, total); put(f, 4);
    UINT at = 48; for (auto &q : part) { put(f, at); at += (UINT)q.size(); }
    for (auto &q : part) f.insert(f.end(), q.begin(), q.end());
    return f;
}
static const std::vector<Sig> POSOUT = { { "SV_Position", 0, 1, 3, 0, XYZW, 0 } }, TARGET = { { "SV_Target", 0, 0, 3, 0, XYZW, 0 } };
// VS: hình chữ nhật cb0[0] = x y w h, z ở cb0[2].x, dựng từ SV_VertexID; dịch thêm theo SV_InstanceID * cb0[2].y
static std::vector<BYTE> vs_quad(bool inst = false) {
    Code c; globals(c); op(c, 89, { cbuf(0, 5, ALL) }); op(c, 96, { dst(VREG, 0, X) }, { 6 }); if (inst) op(c, 96, { dst(VREG, 1, X) }, { 8 });
    op(c, 103, { dst(OUTPUT, 0, XYZW) }, { 1 }); op(c, 104, {}, { 2 });
    op(c, AND, { dst(TEMP, 0, X), srcr(VREG, 0, 0), immu(1, 1, 1, 1) }); op(c, USHR, { dst(TEMP, 0, Y), srcr(VREG, 0, 0), immu(1, 1, 1, 1) }); op(c, UTOF, { dst(TEMP, 0, XY), srcr(TEMP, 0, ALL) });
    op(c, MAD, { dst(TEMP, 0, XY), srcr(TEMP, 0, ALL), cbuf(0, 0, swz(2, 3, 2, 3)), cbuf(0, 0, ALL) });
    if (inst) { op(c, UTOF, { dst(TEMP, 1, X), srcr(VREG, 1, 0) }); op(c, MAD, { dst(TEMP, 0, X), srcr(TEMP, 1, 0), cbuf(0, 2, swz(1, 1, 1, 1)), srcr(TEMP, 0, 0) }); }
    op(c, MOV, { dst(OUTPUT, 0, XY), srcr(TEMP, 0, ALL) }); op(c, MOV, { dst(OUTPUT, 0, Z), cbuf(0, 2, 0) }); op(c, MOV, { dst(OUTPUT, 0, W), imm(1, 1, 1, 1) }); op(c, RET, {});
    std::vector<Sig> in = { { "SV_VertexID", 0, 6, 1, 0, X, X } }; if (inst) in.push_back({ "SV_InstanceID", 0, 8, 1, 1, X, X });
    return dxbc(1, in, POSOUT, c);
}
static std::vector<BYTE> ps_flat() { Code c; globals(c); op(c, 89, { cbuf(0, 5, ALL) }); op(c, 101, { dst(OUTPUT, 0, XYZW) }); op(c, MOV, { dst(OUTPUT, 0, XYZW), cbuf(0, 1, ALL) }); op(c, RET, {}); return dxbc(0, POSOUT, TARGET, c); }
static std::vector<BYTE> ps_two() { // hai đích: đích 1 lấy cb0[3]
    Code c; globals(c); op(c, 89, { cbuf(0, 5, ALL) }); op(c, 101, { dst(OUTPUT, 0, XYZW) }); op(c, 101, { dst(OUTPUT, 1, XYZW) }); op(c, MOV, { dst(OUTPUT, 0, XYZW), cbuf(0, 1, ALL) }); op(c, MOV, { dst(OUTPUT, 1, XYZW), cbuf(0, 3, ALL) }); op(c, RET, {});
    return dxbc(0, POSOUT, { { "SV_Target", 0, 0, 3, 0, XYZW, 0 }, { "SV_Target", 1, 0, 3, 1, XYZW, 0 } }, c);
}
static std::vector<BYTE> ps_sample(int dim) { // t0.SampleLevel(s0, cb0[3], cb0[4].x)
    Code c; globals(c); op(c, 89, { cbuf(0, 5, ALL) }); op(c, 90, { samp(0) }); op(c, 88 | (UINT)dim << 11, { Op{ { RESOURCE << 12 | 1u << 20, 0 }, 2 } }, { 0x5555 });
    op(c, 101, { dst(OUTPUT, 0, XYZW) }); op(c, SAMPLE_L, { dst(OUTPUT, 0, XYZW), cbuf(0, 3, ALL), srcr(RESOURCE, 0, ALL), samp(0), cbuf(0, 4, 0) }); op(c, RET, {});
    return dxbc(0, POSOUT, TARGET, c);
}
static std::vector<BYTE> ps_vertex_color() { Code c; globals(c); op(c, 98 | 2 << 11, { dst(VREG, 1, XYZW) }); op(c, 101, { dst(OUTPUT, 0, XYZW) }); op(c, MOV, { dst(OUTPUT, 0, XYZW), srcr(VREG, 1, ALL) }); op(c, RET, {}); return dxbc(0, { { "SV_Position", 0, 1, 3, 0, XYZW, 0 }, { "COLOR", 0, 0, 3, 1, XYZW, XYZW } }, TARGET, c); }
static const std::vector<Sig> POSCOL = { { "SV_Position", 0, 1, 3, 0, XYZW, 0 }, { "COLOR", 0, 0, 3, 1, XYZW, 0 } };
static std::vector<BYTE> vs_pass() { // POSITION.xy + OFFSET.xy (theo instance), màu đi thẳng
    Code c; globals(c); for (UINT k = 0; k < 3; k++) op(c, 95, { dst(VREG, k, k == 1 ? XYZW : XY) }); op(c, 103, { dst(OUTPUT, 0, XYZW) }, { 1 }); op(c, 101, { dst(OUTPUT, 1, XYZW) });
    op(c, ADD, { dst(OUTPUT, 0, XY), srcr(VREG, 0, ALL), srcr(VREG, 2, ALL) }); op(c, MOV, { dst(OUTPUT, 0, Z | W), imm(0, 0, 0, 1) }); op(c, MOV, { dst(OUTPUT, 1, XYZW), srcr(VREG, 1, ALL) }); op(c, RET, {});
    return dxbc(1, { { "POSITION", 0, 0, 3, 0, XY, XY }, { "COLOR", 0, 0, 3, 1, XYZW, XYZW }, { "OFFSET", 0, 0, 3, 2, XY, XY } }, POSCOL, c);
}
static Op src2(UINT type, UINT a, UINT b, UINT s) { return Op{ { 2 | 1 << 2 | s << 4 | type << 12 | 2u << 20, a, b }, 3 }; } // v[a][b]
static Op src1(UINT type, UINT a, int comp) { return Op{ { 2 | 2 << 2 | (UINT)comp << 4 | type << 12 | 1u << 20, a }, 2 }; }
static std::vector<BYTE> gs_expand() { // mỗi điểm thành một ô vuông cạnh 0.5
    Code c; globals(c); op(c, 97, { Op{ { 2 | XYZW << 4 | VREG << 12 | 2u << 20, 1, 0 }, 3 } }, { 1 }); op(c, 95, { Op{ { 2 | XYZW << 4 | VREG << 12 | 2u << 20, 1, 1 }, 3 } });
    op(c, 104, {}, { 1 }); op(c, 93 | GSIN << 11, {}); op(c, 92 | 5 << 11, {}); op(c, 103, { dst(OUTPUT, 0, XYZW) }, { 1 }); op(c, 101, { dst(OUTPUT, 1, XYZW) }); op(c, 94, {}, { 4 });
    for (int k = 0; k < 4; k++) { op(c, ADD, { dst(OUTPUT, 0, XYZW), src2(VREG, 0, 0, ALL), imm(k & 1 ? 0.5f : 0, k & 2 ? -0.5f : 0, 0, 0) }); op(c, MOV, { dst(OUTPUT, 1, XYZW), src2(VREG, 0, 1, ALL) }); op(c, EMIT, {}); }
    op(c, CUT, {}); op(c, RET, {});
    return dxbc(2, { { "SV_Position", 0, 1, 3, 0, XYZW, XYZW }, { "COLOR", 0, 0, 3, 1, XYZW, XYZW } }, POSCOL, c);
}
static const UINT IN_CP = 25, DOMAIN_LOC = 28;
static std::vector<BYTE> hs_tri(float factor) {
    Code c; op(c, 113, {}); op(c, 147 | 3 << 11, {}); op(c, 148 | 3 << 11, {}); op(c, 149 | 2 << 11, {}); op(c, 150 | 1 << 11, {}); op(c, 151 | 3 << 11, {}); globals(c); // tam giác, chia nguyên, thuận kim đồng hồ
    op(c, 115, {});                                                                                             // hs_fork_phase
    const UINT siv[4] = { 17, 18, 19, 20 };                                                                     // finalTriUeq0, Veq0, Weq0, Inside
    for (UINT k = 0; k < 4; k++) op(c, 103, { dst(OUTPUT, k, X) }, { siv[k] });
    for (UINT k = 0; k < 4; k++) op(c, MOV, { dst(OUTPUT, k, X), Op{ { 1 | 4 << 12, bits(factor) }, 2 } });
    op(c, RET, {});
    return pack(3, POSCOL, POSCOL, { { "SV_TessFactor", 0, 13, 3, 0, X, (BYTE)14 }, { "SV_TessFactor", 1, 13, 3, 1, X, (BYTE)14 }, { "SV_TessFactor", 2, 13, 3, 2, X, (BYTE)14 }, { "SV_InsideTessFactor", 0, 14, 3, 3, X, (BYTE)14 } }, c);
}
static std::vector<BYTE> ds_tri() { // nội suy ba đỉnh theo SV_DomainLocation
    Code c; op(c, 147 | 3 << 11, {}); op(c, 149 | 2 << 11, {}); globals(c); op(c, 95, { Op{ { 2 | XYZ << 4 | DOMAIN_LOC << 12 }, 1 } });
    for (UINT k = 0; k < 2; k++) op(c, 95, { Op{ { 2 | XYZW << 4 | IN_CP << 12 | 2u << 20, 3, k }, 3 } });
    op(c, 103, { dst(OUTPUT, 0, XYZW) }, { 1 }); op(c, 101, { dst(OUTPUT, 1, XYZW) }); op(c, 104, {}, { 1 });
    auto loc = [](int k) { return Op{ { 2 | 1 << 2 | swz(k, k, k, k) << 4 | DOMAIN_LOC << 12 }, 1 }; };
    for (UINT k = 0; k < 2; k++) {
        op(c, MUL, { dst(TEMP, 0, XYZW), loc(0), src2(IN_CP, 0, k, ALL) }); op(c, MAD, { dst(TEMP, 0, XYZW), loc(1), src2(IN_CP, 1, k, ALL), srcr(TEMP, 0, ALL) });
        op(c, MAD, { dst(OUTPUT, k, XYZW), loc(2), src2(IN_CP, 2, k, ALL), srcr(TEMP, 0, ALL) });
    }
    op(c, RET, {});
    return pack(4, POSCOL, POSCOL, { { "SV_TessFactor", 0, 13, 3, 0, X, 0 }, { "SV_TessFactor", 1, 13, 3, 1, X, 0 }, { "SV_TessFactor", 2, 13, 3, 2, X, 0 }, { "SV_InsideTessFactor", 0, 14, 3, 3, X, 0 } }, c);
}
static Op uav(UINT k) { return Op{ { UAV << 12 | 1u << 20, k }, 2 }; }
static Op uavd(UINT k, UINT m) { return dst(UAV, k, m); }
static Op res(UINT k) { return Op{ { RESOURCE << 12 | 1u << 20, k }, 2 }; }
static std::vector<BYTE> cs(const Code &body) { Code c; globals(c); c.insert(c.end(), body.begin(), body.end()); return dxbc(5, {}, {}, c); }
static void cs_head(Code &c, UINT n, UINT temps = 2) { op(c, 95, { Op{ { 2 | XYZ << 4 | THREAD_ID << 12 }, 1 } }); op(c, 104, {}, { temps }); op(c, 155, {}, { n, 1, 1 }); }
static std::vector<BYTE> cs_struct() { // u0[i] = { t0[i].x * 3 + 1, t0[i].y }: phần tử 8 byte
    Code c; op(c, 162, { res(0) }, { 8 }); op(c, 158, { uav(0) }, { 8 }); cs_head(c, 8);
    op(c, STRUCT_LD, { dst(TEMP, 0, XY), tid(0), immu(0, 0, 0, 0), srcr(RESOURCE, 0, swz(0, 1, 0, 1)) });
    op(c, 35, { dst(TEMP, 0, X), srcr(TEMP, 0, 0), immu(3, 3, 3, 3), immu(1, 1, 1, 1) }); // imad
    op(c, STRUCT_ST, { uavd(0, XY), tid(0), immu(0, 0, 0, 0), srcr(TEMP, 0, ALL) }); op(c, RET, {});
    return cs(c);
}
static std::vector<BYTE> cs_raw() { // u0.Store(i * 4, i * i + t0.Load(i * 4)); u0.InterlockedAdd(32, i)
    Code c; op(c, 161, { res(0) }); op(c, 157, { uav(0) }); cs_head(c, 8);
    op(c, ISHL, { dst(TEMP, 0, X), tid(0), immu(2, 2, 2, 2) }); op(c, RAW_LD, { dst(TEMP, 0, Y), srcr(TEMP, 0, 0), srcr(RESOURCE, 0, 0) }); op(c, 35, { dst(TEMP, 0, Y), tid(0), tid(0), srcr(TEMP, 0, swz(1, 1, 1, 1)) });
    op(c, RAW_ST, { uavd(0, X), srcr(TEMP, 0, 0), srcr(TEMP, 0, swz(1, 1, 1, 1)) }); op(c, ATOMIC_IADD, { uav(0), immu(32, 32, 32, 32), tid(0) }); op(c, RET, {});
    return cs(c);
}
static std::vector<BYTE> cs_append() { // if (i & 1) u0.Append(i)
    Code c; op(c, 158 | 1 << 23, { uav(0) }, { 4 }); cs_head(c, 8);
    op(c, AND, { dst(TEMP, 0, X), tid(0), immu(1, 1, 1, 1) }); op(c, 31 | 1 << 18, { src1(TEMP, 0, 0) });
    op(c, ALLOC, { dst(TEMP, 0, Y), uav(0) }); op(c, STRUCT_ST, { uavd(0, X), srcr(TEMP, 0, swz(1, 1, 1, 1)), immu(0, 0, 0, 0), tid(0) }); op(c, 21, {}); op(c, RET, {});
    return cs(c);
}
static std::vector<BYTE> cs_consume() { // u1[i] = u0.Consume() * 2, 4 luồng
    Code c; op(c, 158 | 1 << 23, { uav(0) }, { 4 }); op(c, 158, { uav(1) }, { 4 }); cs_head(c, 4);
    op(c, CONSUME, { dst(TEMP, 0, X), uav(0) }); op(c, STRUCT_LD, { dst(TEMP, 0, Y), srcr(TEMP, 0, 0), immu(0, 0, 0, 0), srcr(UAV, 0, 0) }); op(c, ISHL, { dst(TEMP, 0, Y), srcr(TEMP, 0, swz(1, 1, 1, 1)), immu(1, 1, 1, 1) });
    op(c, STRUCT_ST, { uavd(1, X), tid(0), immu(0, 0, 0, 0), srcr(TEMP, 0, swz(1, 1, 1, 1)) }); op(c, RET, {});
    return cs(c);
}
static std::vector<BYTE> cs_cb() { // u0[i] = cb0[i] ép sang uint: thử *SetConstantBuffers1 và Map
    Code c; op(c, 89 | 1 << 11, { cbuf(0, 16, ALL) }); op(c, 158, { uav(0) }, { 4 }); cs_head(c, 4);
    op(c, MOV, { dst(TEMP, 0, X), tid(0) }); op(c, MOV, { dst(TEMP, 0, Y), Op{ { 2 | 1 << 2 | 0u << 4 | CB << 12 | 2u << 20 | 0u << 22 | 2u << 25, 0, 2 | 2 << 2 | 0 << 4 | TEMP << 12 | 1u << 20, 0 }, 4 } });
    op(c, FTOU, { dst(TEMP, 0, Y), srcr(TEMP, 0, swz(1, 1, 1, 1)) }); op(c, STRUCT_ST, { uavd(0, X), tid(0), immu(0, 0, 0, 0), srcr(TEMP, 0, swz(1, 1, 1, 1)) }); op(c, RET, {});
    return cs(c);
}

// ==== đồ dùng ====
struct Cb { float rect[4], color[4], z[4], uv[4], lod[4]; };
static ID3D11Buffer *cb; static ID3D11VertexShader *vq; static ID3D11PixelShader *pf;
static ID3D11Texture2D *tex2d(UINT w, UINT h, DXGI_FORMAT f, UINT bind, UINT mips = 1, UINT layers = 1, UINT samples = 1, UINT misc = 0, const D3D11_SUBRESOURCE_DATA *init = NULL) {
    D3D11_TEXTURE2D_DESC d = { w, h, mips, layers, f, { samples, 0 }, D3D11_USAGE_DEFAULT, bind, 0, misc }; ID3D11Texture2D *t = NULL; hr(dev->CreateTexture2D(&d, init, &t), "CreateTexture2D"); return t;
}
static ID3D11Buffer *buf(UINT size, UINT bind, const void *p = NULL, UINT misc = 0, UINT stride = 0, D3D11_USAGE u = D3D11_USAGE_DEFAULT, UINT cpu = 0) {
    D3D11_BUFFER_DESC d = { size, u, bind, cpu, misc, stride }; D3D11_SUBRESOURCE_DATA s = { p, 0, 0 }; ID3D11Buffer *b = NULL; hr(dev->CreateBuffer(&d, p ? &s : NULL, &b), "CreateBuffer"); return b;
}
static void *px(ID3D11Texture2D *t, UINT sub, UINT x, UINT y, UINT size) { // một điểm ảnh, qua ảnh staging
    static BYTE out[16]; memset(out, 0xcd, 16); D3D11_TEXTURE2D_DESC d; t->GetDesc(&d); d.Usage = D3D11_USAGE_STAGING; d.BindFlags = 0; d.MiscFlags = 0; d.CPUAccessFlags = D3D11_CPU_ACCESS_READ; ID3D11Texture2D *s = NULL;
    if (FAILED(dev->CreateTexture2D(&d, NULL, &s))) { check(false, "ảnh staging"); return out; }
    ctx->CopySubresourceRegion(s, sub, 0, 0, 0, t, sub, NULL); D3D11_MAPPED_SUBRESOURCE m = {}; HRESULT r = ctx->Map(s, sub, D3D11_MAP_READ, 0, &m);
    if (FAILED(r)) hr(r, "Map ảnh staging"); else { memcpy(out, (BYTE *)m.pData + y * m.RowPitch + x * size, size); ctx->Unmap(s, sub); }
    s->Release(); return out;
}
static void want8(ID3D11Texture2D *t, UINT x, UINT y, UINT must, const char *what, UINT sub = 0, int slack = 1) {
    UINT v = *(UINT *)px(t, sub, x, y, 4); bool ok = true; for (int k = 0; k < 32; k += 8) if (abs((int)(v >> k & 255) - (int)(must >> k & 255)) > slack) ok = false;
    if (ok) good++; else { bad++; printf("SAI %s, %s (%u,%u): %08x, phải là %08x\n", section, what, x, y, v, must); fflush(stdout); }
}
static std::vector<UINT> read(ID3D11Buffer *b) {
    D3D11_BUFFER_DESC d; b->GetDesc(&d); ID3D11Buffer *s = buf(d.ByteWidth, 0, NULL, 0, 0, D3D11_USAGE_STAGING, D3D11_CPU_ACCESS_READ); std::vector<UINT> o(d.ByteWidth / 4, 0xcdcdcdcd); if (!s) return o;
    ctx->CopyResource(s, b); D3D11_MAPPED_SUBRESOURCE m; if (SUCCEEDED(ctx->Map(s, 0, D3D11_MAP_READ, 0, &m))) { memcpy(o.data(), m.pData, d.ByteWidth); ctx->Unmap(s, 0); } else check(false, "Map buffer staging"); s->Release(); return o;
}
static void set_cb(Cb v, ID3D11DeviceContext *c = NULL) { (c ? c : ctx)->UpdateSubresource(cb, 0, NULL, &v, 0, 0); }
static Cb quad(float x, float y, float w, float h, float r, float g, float b, float a, float z = 0.5f) { return Cb{ { x, y, w, -h }, { r, g, b, a }, { z, 0, 0, 0 }, {}, {} }; }
static Cb full(float r, float g, float b, float a, float z = 0.5f) { return quad(-1, 1, 2, 2, r, g, b, a, z); }
static void base(ID3D11RenderTargetView *rt, ID3D11DepthStencilView *ds, float w, float h, ID3D11DeviceContext *c = NULL) { // trạng thái đầu cho mỗi mục
    if (!c) c = ctx; c->ClearState(); D3D11_VIEWPORT vp = { 0, 0, w, h, 0, 1 }; c->RSSetViewports(1, &vp); c->OMSetRenderTargets(rt ? 1 : 0, &rt, ds); c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    c->VSSetShader(vq, NULL, 0); c->PSSetShader(pf, NULL, 0); c->VSSetConstantBuffers(0, 1, &cb); c->PSSetConstantBuffers(0, 1, &cb);
}
struct Target { ID3D11Texture2D *t; ID3D11RenderTargetView *v; Target(UINT w, UINT h, DXGI_FORMAT f = DXGI_FORMAT_R8G8B8A8_UNORM, UINT more = 0, UINT samples = 1) { v = NULL; t = tex2d(w, h, f, D3D11_BIND_RENDER_TARGET | more, 1, 1, samples); hr(dev->CreateRenderTargetView(t, NULL, &v), "CreateRenderTargetView"); } ~Target() { REL(v); REL(t); } void clear(float r, float g, float b, float a) { float k[4] = { r, g, b, a }; ctx->ClearRenderTargetView(v, k); } };
template <class T> static T *vs_new(const std::vector<BYTE> &b, HRESULT (STDMETHODCALLTYPE ID3D11Device::*f)(const void *, SIZE_T, ID3D11ClassLinkage *, T **), const char *what) { T *s = NULL; hr((dev->*f)(b.data(), b.size(), NULL, &s), what); return s; }
#define SHADER(kind, code) vs_new<ID3D11##kind##Shader>(code, &ID3D11Device::Create##kind##Shader, "Create" #kind "Shader " #code)

static ID3D11SamplerState *sampler(D3D11_FILTER f, D3D11_TEXTURE_ADDRESS_MODE a = D3D11_TEXTURE_ADDRESS_CLAMP, const float *border = NULL) {
    D3D11_SAMPLER_DESC d = { f, a, a, a, 0, 1, D3D11_COMPARISON_LESS, { 0, 0, 0, 0 }, 0, D3D11_FLOAT32_MAX }; if (border) memcpy(d.BorderColor, border, 16); ID3D11SamplerState *s = NULL; hr(dev->CreateSamplerState(&d, &s), "CreateSamplerState"); return s;
}
struct Vert { float p[2], c[4]; };
static ID3D11InputLayout *layout_for(const std::vector<BYTE> &v) {
    D3D11_INPUT_ELEMENT_DESC e[3] = { { "POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 }, { "color", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, D3D11_APPEND_ALIGNED_ELEMENT, D3D11_INPUT_PER_VERTEX_DATA, 0 }, { "OFFSET", 0, DXGI_FORMAT_R32G32_FLOAT, 1, 0, D3D11_INPUT_PER_INSTANCE_DATA, 1 } };
    ID3D11InputLayout *l = NULL; hr(dev->CreateInputLayout(e, 3, v.data(), v.size(), &l), "CreateInputLayout"); return l;
}
template <class T> static ULONG refs(T *p) { p->AddRef(); return p->Release(); }

// In từng từ theo thứ tự hàng, bỏ padding của staging.
static void gpu_pixels(ID3D11Texture2D *t, UINT sub, UINT w, UINT h) {
    D3D11_TEXTURE2D_DESC d; t->GetDesc(&d);
    d.Usage = D3D11_USAGE_STAGING; d.BindFlags = d.MiscFlags = 0; d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ID3D11Texture2D *s = NULL;
    OK(dev->CreateTexture2D(&d, NULL, &s)); if (!s) return;
    ctx->CopySubresourceRegion(s, sub, 0, 0, 0, t, sub, NULL);
    D3D11_MAPPED_SUBRESOURCE m = {};
    HRESULT result = ctx->Map(s, sub, D3D11_MAP_READ, 0, &m); OK(result);
    if (SUCCEEDED(result)) {
        for (UINT y = 0; y < h; y++) {
            const UINT *row = (const UINT *)((const BYTE *)m.pData + y * m.RowPitch);
            printf("GPU "); for (UINT x = 0; x < w; x++) printf("%08x", row[x]); printf("\n");
        }
        ctx->Unmap(s, sub);
    }
    REL(s);
}
static void gpu_bytes() {
    ID3D11Texture2D *t = tex2d(128, 128, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_RENDER_TARGET, 2, 2);
    D3D11_RENDER_TARGET_VIEW_DESC view = {}; view.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    view.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2DARRAY; view.Texture2DArray = { 1, 1, 1 };
    ID3D11RenderTargetView *rtv = NULL; OK(dev->CreateRenderTargetView(t, &view, &rtv));
    float blue[4] = { 0, 0, 1, 1 }; ctx->ClearRenderTargetView(rtv, blue);
    want8(t, 1, 1, 0xffff0000, "nền mip mảng", 3);
    ID3D11DeviceContext *dc = NULL; OK(dev->CreateDeferredContext(0, &dc));
    base(rtv, NULL, 64, 64, dc); set_cb(full(1, 0, 0, 1), dc);
    D3D11_RASTERIZER_DESC rd = {}; rd.FillMode = D3D11_FILL_SOLID; rd.CullMode = D3D11_CULL_NONE;
    rd.DepthClipEnable = rd.ScissorEnable = TRUE;
    ID3D11RasterizerState *rs = NULL; OK(dev->CreateRasterizerState(&rd, &rs)); dc->RSSetState(rs);
    D3D11_VIEWPORT vp = { -8, -4, 64, 64, 0, 1 }; dc->RSSetViewports(1, &vp);
    D3D11_RECT rects[] = { { 2, 3, 12, 15 }, { 19, 16, 30, 28 } };
    for (auto &rect : rects) { dc->RSSetScissorRects(1, &rect); dc->Draw(4, 0); }
    ID3D11CommandList *cmd = NULL; OK(dc->FinishCommandList(FALSE, &cmd)); ctx->ExecuteCommandList(cmd, FALSE);
    want8(t, 20, 20, 0xff0000ff, "đổi scissor", 3); want8(t, 40, 40, 0xffff0000, "giữ nền", 3);
    ID3D11DeviceContext1 *c1 = NULL; OK(ctx->QueryInterface(__uuidof(ID3D11DeviceContext1), (void **)&c1));
    D3D11_RECT part = { 48, 50, 61, 63 }; float green[4] = { 0, 1, 0, 1 };
    if (c1) c1->ClearView(rtv, green, &part, 1);
    gpu_pixels(t, 3, 64, 64);
    REL(c1); REL(cmd); REL(rs); REL(dc); REL(rtv); REL(t);
    Target ms(16, 16, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 4), out(16, 16);
    ms.clear(0, 0, 1, 1); base(ms.v, NULL, 16, 16); set_cb(quad(-1, 1, 1, 2, 1, 0, 0, 1)); ctx->Draw(4, 0);
    ctx->ResolveSubresource(out.t, 0, ms.t, 0, DXGI_FORMAT_R8G8B8A8_UNORM); gpu_pixels(out.t, 0, 16, 16);
    ctx->ClearState();
    // Cùng ảnh typeless, thử cả đường bỏ buffer tạm và mẫu phải chép nguyên byte.
    ID3D11Texture2D *image = tex2d(8, 8, DXGI_FORMAT_R8G8B8A8_TYPELESS, D3D11_BIND_UNORDERED_ACCESS);
    D3D11_UNORDERED_ACCESS_VIEW_DESC desc = {}; desc.Format = DXGI_FORMAT_R8G8B8A8_UINT;
    desc.ViewDimension = D3D11_UAV_DIMENSION_TEXTURE2D;
    ID3D11UnorderedAccessView *image_view = NULL; OK(dev->CreateUnorderedAccessView(image, &desc, &image_view));
    UINT samples[][4] = { { 255, 0, 255, 0 }, { 1, 17, 127, 250 } };
    for (auto &sample : samples) {
        ctx->ClearUnorderedAccessViewUint(image_view, sample);
        gpu_pixels(image, 0, 8, 8);
    }
    REL(image_view); REL(image);
    for (int k = 0; k < 4; k++) {
        UINT misc = k == 1 ? D3D11_RESOURCE_MISC_BUFFER_STRUCTURED : k == 2 ? D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS : 0;
        ID3D11Buffer *b = buf(64, D3D11_BIND_UNORDERED_ACCESS, NULL, misc, k == 1 ? 8 : 0);
        D3D11_UNORDERED_ACCESS_VIEW_DESC u = {}; u.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
        u.Format = k == 1 ? DXGI_FORMAT_UNKNOWN : k == 2 ? DXGI_FORMAT_R32_TYPELESS : k == 3 ? DXGI_FORMAT_R32G32_UINT : DXGI_FORMAT_R32_UINT;
        u.Buffer.NumElements = k == 1 || k == 3 ? 8 : 16; if (k == 2) u.Buffer.Flags = D3D11_BUFFER_UAV_FLAG_RAW;
        ID3D11UnorderedAccessView *uv = NULL; OK(dev->CreateUnorderedAccessView(b, &u, &uv));
        UINT bits[] = { 0x80000000u, 0x7fc01234u, 7, 9 }; ctx->ClearUnorderedAccessViewUint(uv, bits);
        auto words = read(b); printf("GPU "); for (UINT v : words) printf("%08x", v); printf("\n");
        REL(uv); REL(b);
    }
}

#include "canh_thu.h"
static int scene_test11(bool varying) {
    using namespace SceneTest;
    section = "tachcanh";
    typedef HRESULT (WINAPI *Compiler)(LPCVOID,SIZE_T,LPCSTR,const void *,void *,LPCSTR,LPCSTR,
                                      UINT,UINT,ID3DBlob **,ID3DBlob **);
    HMODULE lib = LoadLibraryA("d3dcompiler_47.dll");
    auto compiler = lib ? (Compiler)(void *)GetProcAddress(lib,"D3DCompile") : NULL;
    auto swap = chain(dev);
    if (!swap || !compiler) return 1;
    auto code = [&](const char *src,const char *profile) {
        ID3DBlob *b = NULL;
        OK(compiler(src,strlen(src),NULL,NULL,NULL,"main",profile,0,0,&b,NULL));
        std::vector<BYTE> bytes;
        if (b) {
            BYTE *p = (BYTE *)b->GetBufferPointer();
            bytes.assign(p,p+b->GetBufferSize());
            REL(b);
        }
        return bytes;
    };
    auto vertex = [&](const char *src) { auto b = code(src,"vs_5_0"); return SHADER(Vertex,b); };
    auto pixel = [&](const char *src) { auto b = code(src,"ps_5_0"); return SHADER(Pixel,b); };
    auto vs = vertex(varying ? varyingVS : perspective), plane = vertex(flat);
    auto scene = pixel(varying ? varyingPS : paint), letters = pixel(glyph), effect = pixel(post), overlay = pixel(hud);
    if (bad) return 1;
    Target mainRT(SceneWidth,H,format,D3D11_BIND_SHADER_RESOURCE), map(64,64), atlas(16,16,format,D3D11_BIND_SHADER_RESOURCE);
    auto depth = [](UINT w,UINT h) {
        auto t = tex2d(w,h,DXGI_FORMAT_D32_FLOAT,D3D11_BIND_DEPTH_STENCIL);
        ID3D11DepthStencilView *z = NULL;
        OK(dev->CreateDepthStencilView(t,NULL,&z)); REL(t);
        return z;
    };
    auto mainZ = depth(SceneWidth,H), shadow = depth(64,64);
    ID3D11ShaderResourceView *source = NULL, *font = NULL, *none = NULL;
    OK(dev->CreateShaderResourceView(mainRT.t,NULL,&source));
    OK(dev->CreateShaderResourceView(atlas.t,NULL,&font));
    D3D11_BLEND_DESC blend = {};
    blend.RenderTarget[0] = { TRUE,D3D11_BLEND_ONE,D3D11_BLEND_ONE,D3D11_BLEND_OP_ADD,
                               D3D11_BLEND_ONE,D3D11_BLEND_ZERO,D3D11_BLEND_OP_ADD,15 };
    ID3D11BlendState *add = NULL;
    OK(dev->CreateBlendState(&blend,&add));
    D3D11_RASTERIZER_DESC rs = {};
    rs.FillMode = D3D11_FILL_SOLID; rs.CullMode = D3D11_CULL_NONE;
    rs.DepthClipEnable = TRUE; rs.ScissorEnable = TRUE;
    ID3D11RasterizerState *clip = NULL;
    OK(dev->CreateRasterizerState(&rs,&clip));
    if (bad) return 1;
    ctx->RSSetState(clip);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    auto bind = [&](ID3D11RenderTargetView *rt,UINT w,UINT h,ID3D11DepthStencilView *z) {
        D3D11_VIEWPORT vp = {0,0,(float)w,(float)h,0,1};
        D3D11_RECT box = {0,0,(LONG)w,(LONG)h};
        ctx->RSSetViewports(1,&vp); ctx->RSSetScissorRects(1,&box);
        ctx->OMSetRenderTargets(1,&rt,z);
        if (z) ctx->ClearDepthStencilView(z,D3D11_CLEAR_DEPTH,1,0);
        ctx->VSSetShader(z ? vs : plane,NULL,0);
    };
    bind(atlas.v,16,16,NULL);
    ctx->PSSetShader(letters,NULL,0); ctx->Draw(3,0);
    for (int i = 0; i < N; i++) {
        ID3D11Texture2D *out = NULL;
        ID3D11RenderTargetView *view = NULL;
        OK(swap->GetBuffer(0,__uuidof(ID3D11Texture2D),(void **)&out));
        if (!out) return 1;
        OK(dev->CreateRenderTargetView(out,NULL,&view));
        ctx->PSSetShaderResources(0,1,&none);
        ctx->OMSetBlendState(NULL,NULL,~0u);
        ctx->PSSetShader(scene,NULL,0);
        bind(NULL,64,64,shadow); ctx->Draw(3,0);
        bind(map.v,64,64,NULL);
        ctx->PSSetShader(letters,NULL,0); ctx->Draw(3,0);
        ctx->PSSetShader(scene,NULL,0);
        bind(mainRT.v,SceneWidth,H,mainZ);
        const float black[4] = {0,0,0,1};
        ctx->ClearRenderTargetView(mainRT.v,black);
        for (int j = 0; j < 4; j++) ctx->Draw(3,0);
        bind(view,SceneWidth,H,NULL);
        ctx->PSSetShaderResources(0,1,&source);
        ctx->PSSetShader(effect,NULL,0); ctx->Draw(3,0);
        D3D11_RECT box = {32,32,48,48};
        ctx->RSSetScissorRects(1,&box);
        ctx->OMSetBlendState(add,NULL,~0u);
        ctx->PSSetShaderResources(0,1,&font);
        ctx->PSSetShader(overlay,NULL,0); ctx->Draw(3,0);
        ctx->OMSetRenderTargets(0,NULL,NULL);
        if (i == N-1) {
            D3D11_TEXTURE2D_DESC d = {};
            out->GetDesc(&d);
            d.Usage = D3D11_USAGE_STAGING; d.BindFlags = d.MiscFlags = 0;
            d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            ID3D11Texture2D *staging = NULL;
            OK(dev->CreateTexture2D(&d,NULL,&staging));
            if (!staging) return 1;
            ctx->CopyResource(staging,out);
            D3D11_MAPPED_SUBRESOURCE m = {};
            OK(ctx->Map(staging,0,D3D11_MAP_READ,0,&m));
            if (!m.pData) return 1;
            verify(m.pData,m.RowPitch);
            ctx->Unmap(staging,0); REL(staging);
        }
        REL(view); REL(out);
        check(swap->Present(0,0) == S_OK,"Present");
    }
    printf("D11 tachcanh %d frames, %d errors\n",N,bad);
    return bad != 0;
}

int main(int argc, char **argv) {
    only = argv + 1; only_n = argc - 1;
    static const D3D_FEATURE_LEVEL want[] = { D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0 };
    HRESULT r = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, want, 2, D3D11_SDK_VERSION, &dev, &level, &ctx); if (FAILED(r)) { printf("SAI D3D11CreateDevice: %08lx\n", (unsigned long)r); return 1; }
    if (argc == 2 && !strcmp(argv[1],"tachcanh")) return scene_test11(false);
    if (argc == 2 && !strcmp(argv[1],"tachcanh.uv")) return scene_test11(true);
#ifndef _WIN64
    if (begin("Map buffer x86")) {
        UINT words[33] = {};
        ID3D11Buffer *dynamic = buf(sizeof words, D3D11_BIND_VERTEX_BUFFER, words, 0, 0,
                                   D3D11_USAGE_DYNAMIC, D3D11_CPU_ACCESS_WRITE);
        words[0] = 19;
        ID3D11Buffer *source = buf(sizeof words, D3D11_BIND_VERTEX_BUFFER, words);
        if (dynamic && source) {
            for (int pass = 0; pass < 2; ++pass) {
                if (pass) ctx->CopyResource(dynamic, source);
                D3D11_MAPPED_SUBRESOURCE m = {};
                HRESULT result = ctx->Map(dynamic, 0, D3D11_MAP_WRITE_NO_OVERWRITE, 0, &m);
                OK(result);
                if (FAILED(result)) break;
                ((UINT *)m.pData)[32] = 42;
                ctx->Unmap(dynamic, 0);
            }
            words[32] = 42;
            auto actual = read(dynamic);
            if (actual.size() != 33) check(false, "số phần tử sau CopyResource", actual.size(), 33);
            else {
                size_t i = 0;
                while (i < 33 && actual[i] == words[i]) ++i;
                check(i == 33, "NO_OVERWRITE sau CopyResource", i == 33 ? 0 : actual[i], i == 33 ? 0 : words[i]);
            }
        }
        REL(source); REL(dynamic);
    }
#endif
    for (int stream = 1; stream <= 3; stream++) {
        D3D11_QUERY_DESC desc = { (D3D11_QUERY)(D3D11_QUERY_SO_STATISTICS_STREAM0 + 2 * stream), 0 };
        ID3D11Query *q = NULL;
        OK(dev->CreateQuery(&desc, &q));
        if (!q) continue;
        ctx->Begin(q); ctx->End(q);
        D3D11_QUERY_DATA_SO_STATISTICS data;
        if (query_result(q, &data, sizeof data))
            check(!data.NumPrimitivesWritten && !data.PrimitivesStorageNeeded, "SO không vẽ");
        REL(q);
    }
    section = "mở đầu"; cb = buf(sizeof(Cb), D3D11_BIND_CONSTANT_BUFFER); vq = SHADER(Vertex, vs_quad()); pf = SHADER(Pixel, ps_flat()); printf("mức %x\n", level); fflush(stdout);
    const DXGI_FORMAT RGBA = DXGI_FORMAT_R8G8B8A8_UNORM; const UINT RT = D3D11_BIND_RENDER_TARGET, SRV = D3D11_BIND_SHADER_RESOURCE, UA = D3D11_BIND_UNORDERED_ACCESS;

    if (begin("đối tượng")) {
        D3D11_BLEND_DESC bd = {}; bd.RenderTarget[0].RenderTargetWriteMask = 15; ID3D11BlendState *a, *b; OK(dev->CreateBlendState(&bd, &a)); OK(dev->CreateBlendState(&bd, &b)); check(a == b, "hai BlendState cùng mô tả là một"); b->Release();
        D3D11_BLEND_DESC back; a->GetDesc(&back); check(!memcmp(&back.RenderTarget[0], &bd.RenderTarget[0], sizeof bd.RenderTarget[0]) || back.RenderTarget[0].RenderTargetWriteMask == 15, "GetDesc của BlendState");
        ctx->OMSetBlendState(a, NULL, ~0u); check(refs(a) == 1, "gắn vào ngữ cảnh không tính vào lượt giữ", refs(a), 1); ID3D11BlendState *keep = a; a->Release(); float f[4]; UINT m; ctx->OMGetBlendState(&b, f, &m); check(b == keep && m == ~0u && f[0] == 1, "vẫn sống sau Release cuối vì còn gắn"); REL(b); ctx->OMSetBlendState(NULL, NULL, ~0u);
        ID3D11Buffer *x = buf(64, D3D11_BIND_VERTEX_BUFFER); ID3D11Device *o; x->GetDevice(&o); check(o == dev, "GetDevice"); o->Release();
        UINT v = 77, n = 4; const GUID id = { 1, 2, 3, { 4 } }; OK(x->SetPrivateData(id, 4, &v)); v = 0; OK(x->GetPrivateData(id, &n, &v)); check(v == 77 && n == 4, "private data", v, 77); n = 2; check(x->GetPrivateData(id, &n, &v) == DXGI_ERROR_MORE_DATA && n == 4, "private data thiếu chỗ");
        ID3D11Resource *q; OK(x->QueryInterface(__uuidof(ID3D11Resource), (void **)&q)); D3D11_RESOURCE_DIMENSION dim; q->GetType(&dim); check(dim == D3D11_RESOURCE_DIMENSION_BUFFER, "GetType"); q->Release(); ID3D11Texture2D *no = NULL; check(x->QueryInterface(__uuidof(ID3D11Texture2D), (void **)&no) == E_NOINTERFACE && !no, "buffer không phải texture"); x->Release();
        D3D11_BUFFER_DESC z = {}; ID3D11Buffer *bz = NULL; check(dev->CreateBuffer(&z, NULL, &bz) == E_INVALIDARG && !bz, "buffer cỡ 0"); z.ByteWidth = 16; z.Usage = D3D11_USAGE_IMMUTABLE; z.BindFlags = D3D11_BIND_VERTEX_BUFFER; check(dev->CreateBuffer(&z, NULL, &bz) == E_INVALIDARG, "IMMUTABLE không có dữ liệu");
        check(dev->CreateTexture2D(NULL, NULL, NULL) == E_INVALIDARG, "CreateTexture2D NULL"); IDXGIDevice *gd = NULL; OK(dev->QueryInterface(__uuidof(IDXGIDevice), (void **)&gd)); if (gd) { ID3D11Device *d2 = NULL; OK(gd->QueryInterface(__uuidof(ID3D11Device), (void **)&d2)); check(d2 == dev, "đi vòng qua IDXGIDevice"); REL(d2); REL(gd); }
        ID3D11Device5 *d5 = NULL; OK(dev->QueryInterface(__uuidof(ID3D11Device5), (void **)&d5)); REL(d5); ID3D11DeviceContext4 *c4 = NULL; OK(ctx->QueryInterface(__uuidof(ID3D11DeviceContext4), (void **)&c4)); REL(c4);
        ID3D11Texture2D *t = tex2d(8, 8, RGBA, RT); IDXGISurface *su = NULL; OK(t->QueryInterface(__uuidof(IDXGISurface), (void **)&su)); if (su) { DXGI_SURFACE_DESC sd; OK(su->GetDesc(&sd)); check(sd.Width == 8 && sd.Format == RGBA, "IDXGISurface::GetDesc"); su->Release(); } REL(t);
        UINT fs = 0; OK(dev->CheckFormatSupport(RGBA, &fs)); check((fs & (D3D11_FORMAT_SUPPORT_RENDER_TARGET | D3D11_FORMAT_SUPPORT_SHADER_SAMPLE | D3D11_FORMAT_SUPPORT_DISPLAY)) == (D3D11_FORMAT_SUPPORT_RENDER_TARGET | D3D11_FORMAT_SUPPORT_SHADER_SAMPLE | D3D11_FORMAT_SUPPORT_DISPLAY), "CheckFormatSupport RGBA8", fs);
        UINT ql = 0; OK(dev->CheckMultisampleQualityLevels(RGBA, 4, &ql)); check(ql >= 1, "MSAA 4x", ql, 1); D3D11_FEATURE_DATA_THREADING ft; OK(dev->CheckFeatureSupport(D3D11_FEATURE_THREADING, &ft, sizeof ft)); check(dev->CheckFeatureSupport(D3D11_FEATURE_THREADING, &ft, 4) == E_INVALIDARG, "CheckFeatureSupport sai cỡ");
    }
    if (begin("tô và cắt")) {
        Target t(32, 32); t.clear(0.2f, 0.4f, 0.6f, 1); want8(t.t, 5, 5, 0xff996633, "ClearRenderTargetView"); base(t.v, NULL, 32, 32); set_cb(quad(-1, 1, 1, 1, 1, 0, 0, 1)); ctx->Draw(4, 0); want8(t.t, 4, 4, 0xff0000ff, "ô trên trái"); want8(t.t, 20, 4, 0xff996633, "ngoài ô"); want8(t.t, 4, 20, 0xff996633, "dưới ô");
        D3D11_RASTERIZER_DESC rd = { D3D11_FILL_SOLID, D3D11_CULL_NONE, FALSE, 0, 0, 0, TRUE, TRUE, FALSE, FALSE }; ID3D11RasterizerState *rs; OK(dev->CreateRasterizerState(&rd, &rs)); ctx->RSSetState(rs); D3D11_RECT sc = { 8, 8, 16, 16 }; ctx->RSSetScissorRects(1, &sc); set_cb(full(0, 1, 0, 1)); ctx->Draw(4, 0); want8(t.t, 9, 9, 0xff00ff00, "trong scissor"); want8(t.t, 17, 9, 0xff996633, "ngoài scissor"); rs->Release();
        rd.ScissorEnable = FALSE; rd.CullMode = D3D11_CULL_FRONT; OK(dev->CreateRasterizerState(&rd, &rs)); ctx->RSSetState(rs); t.clear(0, 0, 0, 1); ctx->Draw(4, 0); want8(t.t, 9, 9, 0xff000000, "CULL_FRONT bỏ mặt thuận kim đồng hồ"); rs->Release(); rd.CullMode = D3D11_CULL_BACK; OK(dev->CreateRasterizerState(&rd, &rs)); ctx->RSSetState(rs); ctx->Draw(4, 0); want8(t.t, 9, 9, 0xff00ff00, "CULL_BACK giữ"); rs->Release();
        D3D11_VIEWPORT vp = { 16, 16, 16, 16, 0, 1 }; ctx->RSSetViewports(1, &vp); set_cb(full(0, 0, 1, 1)); ctx->Draw(4, 0); want8(t.t, 24, 24, 0xffff0000, "viewport lệch"); want8(t.t, 9, 24, 0xff00ff00, "ngoài viewport");
    }
    if (begin("trộn màu")) {
        Target t(16, 16); D3D11_BLEND_DESC bd = {}; bd.RenderTarget[0] = { TRUE, D3D11_BLEND_SRC_ALPHA, D3D11_BLEND_INV_SRC_ALPHA, D3D11_BLEND_OP_ADD, D3D11_BLEND_ONE, D3D11_BLEND_ZERO, D3D11_BLEND_OP_ADD, 15 }; ID3D11BlendState *b; OK(dev->CreateBlendState(&bd, &b));
        t.clear(1, 0, 0, 1); base(t.v, NULL, 16, 16); ctx->OMSetBlendState(b, NULL, ~0u); set_cb(full(0, 1, 0, 0.25f)); ctx->Draw(4, 0); want8(t.t, 3, 3, 0x400040bf, "SRC_ALPHA"); b->Release();
        bd.RenderTarget[0] = { TRUE, D3D11_BLEND_BLEND_FACTOR, D3D11_BLEND_ONE, D3D11_BLEND_OP_REV_SUBTRACT, D3D11_BLEND_ONE, D3D11_BLEND_ZERO, D3D11_BLEND_OP_ADD, 7 }; OK(dev->CreateBlendState(&bd, &b)); float f[4] = { 0.5f, 0.5f, 0.5f, 0.5f }; t.clear(1, 1, 1, 0.5f); ctx->OMSetBlendState(b, f, ~0u); set_cb(full(1, 0.5f, 0, 1)); ctx->Draw(4, 0); want8(t.t, 3, 3, 0x80ffbf80, "REV_SUBTRACT, BLEND_FACTOR, mặt nạ ghi"); b->Release();
        ID3D11PixelShader *p2 = SHADER(Pixel, ps_two()); bd.RenderTarget[0] = { TRUE, D3D11_BLEND_ONE, D3D11_BLEND_SRC1_COLOR, D3D11_BLEND_OP_ADD, D3D11_BLEND_ONE, D3D11_BLEND_ZERO, D3D11_BLEND_OP_ADD, 15 }; OK(dev->CreateBlendState(&bd, &b)); t.clear(1, 1, 1, 1); ctx->OMSetBlendState(b, NULL, ~0u); ctx->PSSetShader(p2, NULL, 0);
        Cb v = full(0.25f, 0, 0, 1); v.uv[0] = 0.5f; v.uv[1] = 0.25f; set_cb(v); ctx->Draw(4, 0); want8(t.t, 3, 3, 0xff0040bf, "trộn hai nguồn"); b->Release();
        Target u(16, 16); ID3D11RenderTargetView *two[2] = { t.v, u.v }; ctx->OMSetBlendState(NULL, NULL, ~0u); ctx->OMSetRenderTargets(2, two, NULL); ctx->Draw(4, 0); want8(t.t, 3, 3, 0xff000040, "đích 0"); want8(u.t, 3, 3, 0x00004080, "đích 1"); REL(p2);
    }
    if (begin("chiều sâu và stencil")) {
        Target t(16, 16); ID3D11Texture2D *z = tex2d(16, 16, DXGI_FORMAT_R24G8_TYPELESS, D3D11_BIND_DEPTH_STENCIL | SRV); D3D11_DEPTH_STENCIL_VIEW_DESC vd = {}; vd.Format = DXGI_FORMAT_D24_UNORM_S8_UINT; vd.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D; ID3D11DepthStencilView *dv = NULL; OK(dev->CreateDepthStencilView(z, &vd, &dv));
        t.clear(0, 0, 0, 1); ctx->ClearDepthStencilView(dv, 3, 0.6f, 5); base(t.v, dv, 16, 16); set_cb(full(1, 0, 0, 1, 0.5f)); ctx->Draw(4, 0); want8(t.t, 3, 3, 0xff0000ff, "gần hơn thì vẽ"); set_cb(full(0, 1, 0, 1, 0.55f)); ctx->Draw(4, 0); want8(t.t, 3, 3, 0xff0000ff, "xa hơn thì bỏ");
        D3D11_DEPTH_STENCIL_DESC dd = { FALSE, D3D11_DEPTH_WRITE_MASK_ZERO, D3D11_COMPARISON_ALWAYS, TRUE, 0xff, 0xff, { D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_INCR, D3D11_COMPARISON_EQUAL }, { D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_INCR, D3D11_COMPARISON_EQUAL } }; ID3D11DepthStencilState *ds; OK(dev->CreateDepthStencilState(&dd, &ds));
        ctx->OMSetDepthStencilState(ds, 5); set_cb(quad(-1, 1, 1, 2, 0, 0, 1, 1)); ctx->Draw(4, 0); want8(t.t, 3, 3, 0xffff0000, "stencil bằng 5"); set_cb(full(1, 1, 0, 1)); ctx->Draw(4, 0); want8(t.t, 3, 3, 0xffff0000, "stencil đã thành 6 thì bỏ"); want8(t.t, 12, 3, 0xff00ffff, "nửa phải vẫn là 5"); ds->Release();
        D3D11_SHADER_RESOURCE_VIEW_DESC sd = {}; sd.Format = DXGI_FORMAT_R24_UNORM_X8_TYPELESS; sd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D; sd.Texture2D.MipLevels = 1; ID3D11ShaderResourceView *sv = NULL; OK(dev->CreateShaderResourceView(z, &sd, &sv));
        ctx->PSSetShaderResources(0, 1, &sv); ID3D11ShaderResourceView *g = NULL; ctx->PSGetShaderResources(0, 1, &g); check(!g, "đọc chiều sâu đang gắn làm DSV thì bị gỡ"); REL(g); ctx->OMSetRenderTargets(1, &t.v, NULL); ctx->PSSetShaderResources(0, 1, &sv);
        ID3D11PixelShader *ps = SHADER(Pixel, ps_sample(D2D)); ID3D11SamplerState *s = sampler(D3D11_FILTER_MIN_MAG_MIP_POINT); ctx->PSSetShader(ps, NULL, 0); ctx->PSSetSamplers(0, 1, &s); Cb v = full(0, 0, 0, 0); v.uv[0] = v.uv[1] = 0.5f; set_cb(v); ctx->Draw(4, 0); want8(t.t, 3, 3, 0xff000080, "đọc chiều sâu qua SRV"); REL(ps); REL(s); REL(sv); REL(dv); REL(z);
    }
    if (begin("ảnh")) {
        Target t(8, 8); ID3D11SamplerState *s = sampler(D3D11_FILTER_MIN_MAG_MIP_POINT); ID3D11PixelShader *ps[12] = {}; ps[D2D] = SHADER(Pixel, ps_sample(D2D)); ps[D2DA] = SHADER(Pixel, ps_sample(D2DA)); ps[DCUBE] = SHADER(Pixel, ps_sample(DCUBE)); ps[D3D] = SHADER(Pixel, ps_sample(D3D)); ps[D1D] = SHADER(Pixel, ps_sample(D1D));
        base(t.v, NULL, 8, 8); ctx->PSSetSamplers(0, 1, &s);
        auto see = [&](int dim, ID3D11Resource *q, const D3D11_SHADER_RESOURCE_VIEW_DESC *d, float x, float y, float z, float lod, UINT must, const char *what) { ID3D11ShaderResourceView *sv = NULL; hr(dev->CreateShaderResourceView(q, d, &sv), what); ctx->PSSetShader(ps[dim], NULL, 0); ctx->PSSetShaderResources(0, 1, &sv); Cb v = full(0, 0, 0, 0); v.uv[0] = x; v.uv[1] = y; v.uv[2] = z; v.lod[0] = lod; set_cb(v); ctx->Draw(4, 0); want8(t.t, 2, 2, must, what); REL(sv); };
        UINT px4[16], one[6]; for (int k = 0; k < 16; k++) px4[k] = 0xff000000u + (UINT)k * 0x0a0b0cu; for (int k = 0; k < 6; k++) one[k] = 0xff000000u | 0x30u << k * 4; D3D11_SUBRESOURCE_DATA i4 = { px4, 16, 0 };
        ID3D11Texture2D *a = tex2d(4, 4, RGBA, SRV, 1, 1, 1, 0, &i4); see(D2D, a, NULL, 0.375f, 0.625f, 0, 0, px4[9], "điểm (1,2)"); REL(a);
        a = tex2d(16, 16, RGBA, SRV | RT, 0, 1, 1, D3D11_RESOURCE_MISC_GENERATE_MIPS); { D3D11_TEXTURE2D_DESC d; a->GetDesc(&d); check(d.MipLevels == 5, "đủ mức mip", d.MipLevels, 5); std::vector<UINT> half(256); for (int k = 0; k < 256; k++) half[k] = k % 16 & 1 ? 0xffffffff : 0xff000000; ctx->UpdateSubresource(a, 0, NULL, half.data(), 64, 0); ID3D11ShaderResourceView *sv; OK(dev->CreateShaderResourceView(a, NULL, &sv)); ctx->GenerateMips(sv); sv->Release(); see(D2D, a, NULL, 0.5f, 0.5f, 0, 2, 0xff808080, "GenerateMips"); }
        D3D11_BOX box = { 0, 0, 0, 2, 2, 1 }; UINT red[4] = { 0xff0000ff, 0xff0000ff, 0xff0000ff, 0xff0000ff }; ctx->UpdateSubresource(a, 3, &box, red, 8, 0); see(D2D, a, NULL, 0.5f, 0.5f, 0, 3, 0xff0000ff, "UpdateSubresource mức 3"); D3D11_SHADER_RESOURCE_VIEW_DESC sd = {}; sd.Format = RGBA; sd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D; sd.Texture2D.MostDetailedMip = 3; sd.Texture2D.MipLevels = (UINT)-1; see(D2D, a, &sd, 0.5f, 0.5f, 0, 0, 0xff0000ff, "view bắt đầu từ mức 3"); REL(a);
        D3D11_SUBRESOURCE_DATA six[6]; for (int k = 0; k < 6; k++) six[k] = { &one[k], 4, 0 }; a = tex2d(1, 1, RGBA, SRV, 1, 6, 1, D3D11_RESOURCE_MISC_TEXTURECUBE, six); see(DCUBE, a, NULL, 0, 1, 0, 0, one[2], "mặt +Y của khối"); see(DCUBE, a, NULL, 0, 0, -1, 0, one[5], "mặt -Z của khối");
        sd = {}; sd.Format = RGBA; sd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DARRAY; sd.Texture2DArray.MipLevels = 1; sd.Texture2DArray.FirstArraySlice = 1; sd.Texture2DArray.ArraySize = 4; see(D2DA, a, &sd, 0.5f, 0.5f, 2, 0, one[3], "lớp 3 của mảng"); REL(a);
        D3D11_TEXTURE3D_DESC d3 = { 2, 2, 4, 1, RGBA, D3D11_USAGE_DEFAULT, SRV, 0, 0 }; D3D11_SUBRESOURCE_DATA i3 = { px4, 8, 16 }; ID3D11Texture3D *v3 = NULL; OK(dev->CreateTexture3D(&d3, &i3, &v3)); see(D3D, v3, NULL, 0.75f, 0.25f, 0.625f, 0, px4[9], "ảnh ba chiều"); REL(v3);
        D3D11_TEXTURE1D_DESC d1 = { 16, 1, 1, RGBA, D3D11_USAGE_DEFAULT, SRV, 0, 0 }; ID3D11Texture1D *v1 = NULL; OK(dev->CreateTexture1D(&d1, &i4, &v1)); see(D1D, v1, NULL, 0.34375f, 0, 0, 0, px4[5], "ảnh một chiều"); REL(v1);
        a = tex2d(1, 1, DXGI_FORMAT_B8G8R8X8_UNORM, SRV, 1, 1, 1, 0, six); see(D2D, a, NULL, 0.5f, 0.5f, 0, 0, 0xff300000, "BGRX: đổi kênh, alpha là 1"); REL(a);
        BYTE bc1[8] = { 0x00, 0xf8, 0x1f, 0x00, 0, 0, 0, 0 }; D3D11_SUBRESOURCE_DATA ib = { bc1, 8, 0 }; a = tex2d(4, 4, DXGI_FORMAT_BC1_UNORM, SRV, 1, 1, 1, 0, &ib); see(D2D, a, NULL, 0.5f, 0.5f, 0, 0, 0xff0000ff, "BC1"); REL(a);
        float bcol[4] = { 0, 0.4f, 1, 1 }; REL(s); s = sampler(D3D11_FILTER_MIN_MAG_MIP_POINT, D3D11_TEXTURE_ADDRESS_BORDER, bcol); ctx->PSSetSamplers(0, 1, &s); a = tex2d(4, 4, RGBA, SRV, 1, 1, 1, 0, &i4); see(D2D, a, NULL, 1.5f, 0.5f, 0, 0, 0xffff6600, "màu viền"); REL(a);
        for (auto p : ps) REL(p); REL(s);
    }
    if (begin("typeless và sRGB")) {
        ID3D11Texture2D *a = tex2d(8, 8, DXGI_FORMAT_R8G8B8A8_TYPELESS, RT | SRV); D3D11_RENDER_TARGET_VIEW_DESC rd = {}; rd.Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB; rd.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D; ID3D11RenderTargetView *v = NULL, *u = NULL; OK(dev->CreateRenderTargetView(a, &rd, &v)); rd.Format = RGBA; OK(dev->CreateRenderTargetView(a, &rd, &u));
        check(dev->CreateRenderTargetView(a, &(rd.Format = DXGI_FORMAT_R32_FLOAT, rd), NULL) != S_OK, "view khác họ định dạng"); base(v, NULL, 8, 8); set_cb(full(0.5f, 0, 1, 1)); ctx->Draw(4, 0); want8(a, 3, 3, 0xffff00bc, "vẽ qua view sRGB"); float k[4] = { 0.5f, 0, 0, 1 }; ctx->ClearRenderTargetView(v, k); want8(a, 3, 3, 0xff0000bc, "xóa qua view sRGB"); ctx->OMSetRenderTargets(1, &u, NULL); ctx->Draw(4, 0); want8(a, 3, 3, 0xffff0080, "vẽ qua view thường"); REL(u); REL(v); REL(a);
    }
    if (begin("MSAA")) {
        Target m(16, 16, RGBA, 0, 4), t(16, 16); m.clear(0, 0, 0, 1); base(m.v, NULL, 16, 16); set_cb(quad(-1, 1, 0.0625f * 9, 2, 1, 1, 1, 1)); D3D11_RASTERIZER_DESC rd = { D3D11_FILL_SOLID, D3D11_CULL_NONE, FALSE, 0, 0, 0, TRUE, FALSE, TRUE, FALSE }; ID3D11RasterizerState *rs; OK(dev->CreateRasterizerState(&rd, &rs)); ctx->RSSetState(rs); ctx->Draw(4, 0); // mép ở x = 4.5
        ctx->ResolveSubresource(t.t, 0, m.t, 0, RGBA); want8(t.t, 2, 5, 0xffffffff, "trong hình"); want8(t.t, 8, 5, 0xff000000, "ngoài hình"); want8(t.t, 4, 5, 0xff808080, "mép nửa điểm", 0, 2); ctx->OMSetBlendState(NULL, NULL, 1); m.clear(0, 0, 0, 1); set_cb(full(1, 1, 1, 1)); ctx->Draw(4, 0); ctx->ResolveSubresource(t.t, 0, m.t, 0, RGBA); want8(t.t, 5, 5, 0xff404040, "mặt nạ mẫu 1 trên 4", 0, 2); REL(rs);
    }
    if (begin("lớp đỉnh, thể hiện, chỉ số")) {
        Target t(16, 16); std::vector<BYTE> code = vs_pass(); ID3D11VertexShader *v = SHADER(Vertex, code); ID3D11PixelShader *p = SHADER(Pixel, ps_vertex_color()); ID3D11InputLayout *l = layout_for(code);
        Vert vb[4] = { { { -1, 1 }, { 1, 0, 0, 1 } }, { { 0, 1 }, { 1, 0, 0, 1 } }, { { -1, 0 }, { 1, 0, 0, 1 } }, { { 0, 0 }, { 1, 0, 0, 1 } } }; float off[6] = { 0, 0, 1, 0, 0, -1 }; unsigned short ix[7] = { 9, 0, 1, 2, 2, 1, 3 }; ID3D11Buffer *b[2] = { buf(sizeof vb, D3D11_BIND_VERTEX_BUFFER, vb), buf(sizeof off, D3D11_BIND_VERTEX_BUFFER, off) }, *ib = buf(sizeof ix, D3D11_BIND_INDEX_BUFFER, ix); UINT st[2] = { sizeof(Vert), 8 }, of[2] = { 0, 0 };
        base(t.v, NULL, 16, 16); t.clear(0, 0, 0, 1); ctx->VSSetShader(v, NULL, 0); ctx->PSSetShader(p, NULL, 0); ctx->IASetInputLayout(l); ctx->IASetVertexBuffers(0, 2, b, st, of); ctx->DrawInstanced(4, 2, 0, 1); want8(t.t, 3, 3, 0xff000000, "thể hiện đầu bị bỏ qua"); want8(t.t, 12, 3, 0xff0000ff, "thể hiện 1"); want8(t.t, 3, 12, 0xff0000ff, "thể hiện 2"); want8(t.t, 12, 12, 0xff000000, "ô trống");
        t.clear(0, 0, 0, 1); ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST); ctx->IASetIndexBuffer(ib, DXGI_FORMAT_R16_UINT, 2); ctx->DrawIndexed(6, 0, 0); want8(t.t, 3, 3, 0xff0000ff, "DrawIndexed, chỉ số 16 bit, có độ lệch");
        UINT args[12] = { 0, 6, 1, 0, 0, 2, 4, 1, 0, 1, 0, 0 }; ID3D11Buffer *ia = buf(sizeof args, 0, args, D3D11_RESOURCE_MISC_DRAWINDIRECT_ARGS); t.clear(0, 0, 0, 1); ctx->DrawIndexedInstancedIndirect(ia, 4); want8(t.t, 3, 12, 0xff0000ff, "DrawIndexedInstancedIndirect"); ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP); ctx->DrawInstancedIndirect(ia, 24); want8(t.t, 12, 3, 0xff0000ff, "DrawInstancedIndirect"); REL(ia);
        ID3D11Buffer *gb[2] = {}; UINT gs[2], go[2]; ctx->IAGetVertexBuffers(0, 2, gb, gs, go); check(gb[1] == b[1] && gs[0] == sizeof(Vert), "IAGetVertexBuffers"); REL(gb[0]); REL(gb[1]);
        ID3D11GeometryShader *g = SHADER(Geometry, gs_expand()); ctx->GSSetShader(g, NULL, 0); ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_POINTLIST); t.clear(0, 0, 0, 1); ctx->DrawInstanced(1, 1, 0, 0); want8(t.t, 1, 1, 0xff0000ff, "geometry shader trong ô"); want8(t.t, 6, 1, 0xff000000, "geometry shader ngoài ô"); REL(g); ctx->GSSetShader(NULL, NULL, 0);
        if (begin("tessellation")) { ID3D11HullShader *h = SHADER(Hull, hs_tri(3)); ID3D11DomainShader *d = SHADER(Domain, ds_tri()); ctx->HSSetShader(h, NULL, 0); ctx->DSSetShader(d, NULL, 0); ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_3_CONTROL_POINT_PATCHLIST); t.clear(0, 0, 0, 1);
            D3D11_QUERY_DESC qd = { D3D11_QUERY_PIPELINE_STATISTICS, 0 }; ID3D11Query *q; OK(dev->CreateQuery(&qd, &q)); ctx->Begin(q); ctx->DrawInstanced(3, 1, 0, 0); ctx->End(q); want8(t.t, 2, 2, 0xff0000ff, "tam giác chia nhỏ"); want8(t.t, 7, 7, 0xff000000, "ngoài tam giác"); D3D11_QUERY_DATA_PIPELINE_STATISTICS ps; D3D11_QUERY_DATA_PIPELINE_STATISTICS empty = {}; if (query_result(q, &ps, sizeof ps)) statistics(ps.IAVertices == 3 && ps.CInvocations >= 13, !memcmp(&ps, &empty, sizeof ps), "PIPELINE_STATISTICS"); REL(q); REL(h); REL(d); }
        ctx->ClearState(); REL(v); REL(p); REL(l); REL(b[0]); REL(b[1]); REL(ib);
    }
    if (begin("stream output")) {
        D3D11_SO_DECLARATION_ENTRY e[2] = { { 0, "SV_Position", 0, 0, 2, 0 }, { 0, "COLOR", 0, 0, 1, 0 } }; UINT st = 12; std::vector<BYTE> code = gs_expand(), vc = vs_pass(); ID3D11GeometryShader *g = NULL; OK(dev->CreateGeometryShaderWithStreamOutput(code.data(), code.size(), e, 2, &st, 1, D3D11_SO_NO_RASTERIZED_STREAM, NULL, &g)); ID3D11VertexShader *v = SHADER(Vertex, vc); ID3D11InputLayout *l = layout_for(vc);
        Vert p1 = { { -0.5f, 0.25f }, { 0.75f, 0, 0, 1 } }; float zero[2] = { 0, 0 }; ID3D11Buffer *b[2] = { buf(sizeof p1, D3D11_BIND_VERTEX_BUFFER, &p1), buf(8, D3D11_BIND_VERTEX_BUFFER, zero) }, *so = buf(256, D3D11_BIND_STREAM_OUTPUT | D3D11_BIND_VERTEX_BUFFER); UINT s2[2] = { sizeof(Vert), 8 }, of[2] = { 0, 0 };
        ctx->ClearState(); ctx->IASetInputLayout(l); ctx->IASetVertexBuffers(0, 2, b, s2, of); ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_POINTLIST); ctx->VSSetShader(v, NULL, 0); ctx->GSSetShader(g, NULL, 0); UINT z = 0; ctx->SOSetTargets(1, &so, &z); D3D11_QUERY_DESC qd = { D3D11_QUERY_SO_STATISTICS, 0 }; ID3D11Query *q; OK(dev->CreateQuery(&qd, &q)); ctx->Begin(q); ctx->DrawInstanced(1, 1, 0, 0); ctx->End(q); ctx->SOSetTargets(0, NULL, NULL);
        std::vector<UINT> o = read(so); float *f = (float *)o.data(); check(f[0] == -0.5f && f[1] == 0.25f && f[2] == 0.75f, "đỉnh 0", f[0], -0.5f); check(f[3] == 0 && f[4] == 0.25f, "đỉnh 1", f[3], 0); check(f[6] == 0 || f[7] == -0.25f, "tam giác thứ hai"); D3D11_QUERY_DATA_SO_STATISTICS d = {}; query_result(q, &d, sizeof d); check(d.NumPrimitivesWritten == 2, "số tam giác ghi ra", (double)d.NumPrimitivesWritten, 2); REL(q); ctx->ClearState(); REL(g); REL(v); REL(l); REL(b[0]); REL(b[1]); REL(so);
    }
    if (begin("compute")) {
        UINT in[16]; for (int k = 0; k < 16; k++) in[k] = (UINT)(k * 5 + 2); ID3D11Buffer *a = buf(64, SRV, in, D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, 8), *b = buf(64, UA | SRV, NULL, D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, 8); ID3D11ShaderResourceView *sv = NULL; ID3D11UnorderedAccessView *uv = NULL, *none = NULL; OK(dev->CreateShaderResourceView(a, NULL, &sv)); OK(dev->CreateUnorderedAccessView(b, NULL, &uv)); ID3D11ComputeShader *s = SHADER(Compute, cs_struct());
        ctx->ClearState(); ctx->CSSetShader(s, NULL, 0); ctx->CSSetShaderResources(0, 1, &sv); ctx->CSSetUnorderedAccessViews(0, 1, &uv, NULL); ctx->Dispatch(1, 1, 1); std::vector<UINT> o = read(b); bool ok = true; for (int k = 0; k < 8; k++) ok = ok && o[k * 2] == in[k * 2] * 3 + 1 && o[k * 2 + 1] == in[k * 2 + 1]; check(ok, "structured buffer", o[2], in[2] * 3 + 1);
        ID3D11ShaderResourceView *back = NULL, *g = NULL; OK(dev->CreateShaderResourceView(b, NULL, &back)); ctx->CSSetShaderResources(1, 1, &back); ctx->CSGetShaderResources(1, 1, &g); check(!g, "đọc buffer đang là UAV thì bị gỡ"); REL(g); ctx->CSSetUnorderedAccessViews(0, 1, &none, NULL); ctx->CSSetShaderResources(1, 1, &back); ctx->CSSetUnorderedAccessViews(0, 1, &uv, NULL); ctx->CSGetShaderResources(1, 1, &g); check(!g, "gắn UAV thì gỡ SRV cùng buffer"); REL(g); REL(back); REL(s); REL(sv); REL(uv); REL(a); REL(b);
        a = buf(64, SRV, in, D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS); b = buf(64, UA, NULL, D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS); D3D11_SHADER_RESOURCE_VIEW_DESC sd = {}; sd.Format = DXGI_FORMAT_R32_TYPELESS; sd.ViewDimension = D3D11_SRV_DIMENSION_BUFFEREX; sd.BufferEx.NumElements = 16; sd.BufferEx.Flags = 1; D3D11_UNORDERED_ACCESS_VIEW_DESC ud = {}; ud.Format = DXGI_FORMAT_R32_TYPELESS; ud.ViewDimension = D3D11_UAV_DIMENSION_BUFFER; ud.Buffer.NumElements = 16; ud.Buffer.Flags = 1; OK(dev->CreateShaderResourceView(a, &sd, &sv)); OK(dev->CreateUnorderedAccessView(b, &ud, &uv));
        s = SHADER(Compute, cs_raw()); UINT seven[4] = { 7, 7, 7, 7 }; ctx->ClearUnorderedAccessViewUint(uv, seven); ctx->CSSetShader(s, NULL, 0); ctx->CSSetShaderResources(0, 1, &sv); ctx->CSSetUnorderedAccessViews(0, 1, &uv, NULL); UINT da[4] = { 9, 1, 1, 1 }; ID3D11Buffer *di = buf(16, 0, da, D3D11_RESOURCE_MISC_DRAWINDIRECT_ARGS); ctx->DispatchIndirect(di, 4); REL(di); o = read(b); ok = true; for (int k = 0; k < 8; k++) ok = ok && o[k] == (UINT)(k * k) + in[k]; check(ok, "raw buffer qua DispatchIndirect", o[3], 9 + in[3]); check(o[8] == 7 + 28, "InterlockedAdd", o[8], 35); check(o[9] == 7, "ClearUnorderedAccessViewUint", o[9], 7); ctx->ClearState(); REL(s); REL(sv); REL(uv); REL(a); REL(b);
        a = buf(64, UA, NULL, D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, 4); ud = {}; ud.ViewDimension = D3D11_UAV_DIMENSION_BUFFER; ud.Buffer.NumElements = 16; ud.Buffer.Flags = D3D11_BUFFER_UAV_FLAG_APPEND; OK(dev->CreateUnorderedAccessView(a, &ud, &uv)); s = SHADER(Compute, cs_append()); UINT zero = 0; ctx->CSSetShader(s, NULL, 0); ctx->CSSetUnorderedAccessViews(0, 1, &uv, &zero); ctx->Dispatch(1, 1, 1); b = buf(16, 0, NULL, 0, 0); ctx->CopyStructureCount(b, 4, uv); o = read(b); check(o[1] == 4, "số phần tử Append", o[1], 4); o = read(a); UINT sum = o[0] + o[1] + o[2] + o[3]; check(sum == 16, "tổng phần tử Append", sum, 16);
        REL(s); s = SHADER(Compute, cs_consume()); ID3D11Buffer *d = buf(16, UA, NULL, D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, 4); ID3D11UnorderedAccessView *uv2[2] = { uv, NULL }; OK(dev->CreateUnorderedAccessView(d, NULL, &uv2[1])); UINT keep[2] = { ~0u, ~0u }; ctx->CSSetShader(s, NULL, 0); ctx->CSSetUnorderedAccessViews(0, 2, uv2, keep); ctx->Dispatch(1, 1, 1); o = read(d); sum = o[0] + o[1] + o[2] + o[3]; check(sum == 32, "Consume", sum, 32); ctx->CopyStructureCount(b, 0, uv); o = read(b); check(o[0] == 0, "bộ đếm về 0", o[0], 0); ctx->ClearState(); REL(uv2[1]); REL(uv); REL(d); REL(a); REL(b); REL(s);
    }
    if (begin("hằng số và Map")) {
        ID3D11Buffer *big = buf(1024, D3D11_BIND_CONSTANT_BUFFER, NULL, 0, 0, D3D11_USAGE_DYNAMIC, D3D11_CPU_ACCESS_WRITE), *o = buf(16, UA, NULL, D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, 4); D3D11_MAPPED_SUBRESOURCE m = {}; check(ctx->Map(big, 0, D3D11_MAP_READ, 0, &m) == E_INVALIDARG, "Map đọc buffer DYNAMIC"); OK(ctx->Map(big, 0, D3D11_MAP_WRITE_DISCARD, 0, &m)); for (int k = 0; k < 256; k++) ((float *)m.pData)[k] = (float)k; ctx->Unmap(big, 0);
        ID3D11ComputeShader *s = SHADER(Compute, cs_cb()); ID3D11UnorderedAccessView *uv; OK(dev->CreateUnorderedAccessView(o, NULL, &uv)); ctx->ClearState(); ctx->CSSetShader(s, NULL, 0); ctx->CSSetUnorderedAccessViews(0, 1, &uv, NULL); ctx->CSSetConstantBuffers(0, 1, &big); ctx->Dispatch(1, 1, 1); std::vector<UINT> v = read(o); check(v[3] == 12, "đọc hằng số", v[3], 12);
        ID3D11DeviceContext1 *c1; OK(ctx->QueryInterface(__uuidof(ID3D11DeviceContext1), (void **)&c1)); UINT f = 32, n = 16; c1->CSSetConstantBuffers1(0, 1, &big, &f, &n); ctx->Dispatch(1, 1, 1); v = read(o); check(v[3] == 32 * 4 + 12, "CSSetConstantBuffers1 có độ lệch", v[3], 140); UINT gf = 0, gn = 0; ID3D11Buffer *gb = NULL; c1->CSGetConstantBuffers1(0, 1, &gb, &gf, &gn); check(gb == big && gf == 32 && gn == 16, "CSGetConstantBuffers1", gf, 32); REL(gb); REL(c1);
        for (int k = 0; k < 3; k++) { OK(ctx->Map(big, 0, D3D11_MAP_WRITE_DISCARD, 0, &m)); for (int j = 0; j < 256; j++) ((float *)m.pData)[j] = (float)(j + 1000 * k); ctx->Unmap(big, 0); ctx->CSSetConstantBuffers(0, 1, &big); ctx->Dispatch(1, 1, 1); } v = read(o); check(v[3] == 2012, "DISCARD nhiều lần", v[3], 2012);
        ID3D11Buffer *partial = buf(8208,0,NULL,0,0,D3D11_USAGE_STAGING,D3D11_CPU_ACCESS_READ | D3D11_CPU_ACCESS_WRITE);
        for (int pass = 0; pass < 3; ++pass) {
            m.pData = NULL;
            OK(ctx->Map(partial,0,D3D11_MAP_READ_WRITE,0,&m));
            if (!m.pData) break;
            BYTE *p = (BYTE *)m.pData;
            if (!pass) memset(p,0x31,8208);
            else if (pass == 1) p[0] = p[4096] = p[8207] = 7;
            else {
                UINT errors = 0;
                for (int j = 0; j < 8208; ++j) errors += p[j] != ((j == 0 || j == 4096 || j == 8207) ? 7 : 0x31);
                check(!errors,"Map buffer x86",errors,0);
            }
            ctx->Unmap(partial,0);
        }
        REL(partial);
        ID3D11Buffer *st = buf(16, 0, NULL, 0, 0, D3D11_USAGE_STAGING, D3D11_CPU_ACCESS_READ | D3D11_CPU_ACCESS_WRITE); OK(ctx->Map(st, 0, D3D11_MAP_READ_WRITE, 0, &m)); ((UINT *)m.pData)[2] = 55; ctx->Unmap(st, 0); ctx->CopyResource(o, st); v = read(o); check(v[2] == 55, "ghi qua staging", v[2], 55); check(ctx->Map(o, 0, D3D11_MAP_READ, 0, &m) == E_INVALIDARG, "Map buffer DEFAULT"); REL(st); ctx->ClearState(); REL(uv); REL(s); REL(o); REL(big);
        D3D11_TEXTURE2D_DESC td = { 4, 4, 1, 1, RGBA, { 1, 0 }, D3D11_USAGE_DYNAMIC, SRV, D3D11_CPU_ACCESS_WRITE, 0 }; ID3D11Texture2D *t; OK(dev->CreateTexture2D(&td, NULL, &t)); OK(ctx->Map(t, 0, D3D11_MAP_WRITE_DISCARD, 0, &m)); for (int y = 0; y < 4; y++) for (int x = 0; x < 4; x++) ((UINT *)((BYTE *)m.pData + y * m.RowPitch))[x] = 0xff000000u | (UINT)(y * 16 + x); ctx->Unmap(t, 0); want8(t, 3, 2, 0xff000023, "ảnh DYNAMIC", 0, 0); REL(t);
    }
    if (begin("drawqueue")) {
        Target t(16, 16); base(t.v, NULL, 16, 16);
        set_cb(quad(-1, 1, 1, 1, 1, 1, 1, 1));
        D3D11_QUERY_DESC desc = { D3D11_QUERY_OCCLUSION, 0 };
        ID3D11Query *q = NULL;
        OK(dev->CreateQuery(&desc, &q));
        if (q) {
            ctx->Begin(q);
            for (int i = 0; i < 1024; i++) ctx->Draw(4, 0);
            ctx->End(q);
            UINT64 samples = 0;
            if (query_result(q, &samples, sizeof samples))
                check(samples == 65536, "đủ 1024 lượt", (double)samples, 65536);
            want8(t.t, 3, 3, 0xffffffff, "đọc sau hàng vẽ");
            REL(q);
        }
    }
    if (begin("truy vấn")) {
        Target t(16, 16); base(t.v, NULL, 16, 16); set_cb(quad(-1, 1, 1, 1, 1, 1, 1, 1)); D3D11_QUERY_DESC qd = { D3D11_QUERY_OCCLUSION, 0 }; ID3D11Query *q; OK(dev->CreateQuery(&qd, &q)); ctx->Begin(q); ctx->Draw(4, 0); ctx->End(q); UINT64 n = 0; while (ctx->GetData(q, &n, 8, 0) == S_FALSE) Sleep(0); check(n == 64, "đếm điểm ảnh", (double)n, 64); REL(q);
        qd.Query = D3D11_QUERY_TIMESTAMP_DISJOINT; ID3D11Query *dj, *t0, *t1; OK(dev->CreateQuery(&qd, &dj)); qd.Query = D3D11_QUERY_TIMESTAMP; OK(dev->CreateQuery(&qd, &t0)); OK(dev->CreateQuery(&qd, &t1)); ctx->Begin(dj); ctx->End(t0); ctx->Draw(4, 0); ctx->End(t1); ctx->End(dj); UINT64 a = 0, b = 0; D3D11_QUERY_DATA_TIMESTAMP_DISJOINT d = {}; while (ctx->GetData(dj, &d, sizeof d, 0) == S_FALSE) Sleep(0); while (ctx->GetData(t0, &a, 8, 0) == S_FALSE) Sleep(0); while (ctx->GetData(t1, &b, 8, 0) == S_FALSE) Sleep(0); check(d.Frequency > 0 && !d.Disjoint && b >= a && a, "timestamp", (double)(b - a)); REL(dj); REL(t0); REL(t1);
        qd.Query = D3D11_QUERY_EVENT; OK(dev->CreateQuery(&qd, &q)); ctx->End(q); BOOL e = FALSE; while (ctx->GetData(q, &e, 4, 0) == S_FALSE) Sleep(0); check(e, "event"); REL(q);
        D3D11_QUERY_DESC pd = { D3D11_QUERY_OCCLUSION_PREDICATE, 0 }; ID3D11Predicate *p; OK(dev->CreatePredicate(&pd, &p)); ctx->Begin(p); set_cb(quad(5, 5, 1, 1, 1, 1, 1, 1)); ctx->Draw(4, 0); ctx->End(p); t.clear(0, 0, 0, 1); set_cb(full(1, 0, 0, 1)); ctx->SetPredication(p, FALSE); ctx->Draw(4, 0); ctx->SetPredication(NULL, FALSE); want8(t.t, 3, 3, 0xff000000, "SetPredication bỏ lệnh vẽ"); ctx->SetPredication(p, TRUE); ctx->Draw(4, 0); ctx->SetPredication(NULL, FALSE); want8(t.t, 3, 3, 0xff0000ff, "SetPredication cho vẽ"); REL(p);
    }
    if (only_n && begin("gpu.bytes")) gpu_bytes();
    if (begin("ghi trước rồi chạy")) {
        Target t(16, 16); ID3D11DeviceContext *dc; OK(dev->CreateDeferredContext(0, &dc)); check(dc->GetType() == D3D11_DEVICE_CONTEXT_DEFERRED, "GetType"); base(t.v, NULL, 16, 16, dc); float k[4] = { 0, 0, 1, 1 }; dc->ClearRenderTargetView(t.v, k); set_cb(quad(-1, 1, 1, 2, 1, 0, 0, 1), dc); dc->Draw(4, 0); ID3D11CommandList *l; OK(dc->FinishCommandList(FALSE, &l));
        ID3D11VertexShader *g = pf ? vq : NULL; g->AddRef(); g->Release(); ID3D11VertexShader *gv = NULL; dc->VSGetShader(&gv, NULL, NULL); check(!gv, "FinishCommandList(FALSE) dọn trạng thái"); REL(gv);
        t.clear(0, 1, 0, 1); want8(t.t, 3, 3, 0xff00ff00, "chưa chạy danh sách"); base(t.v, NULL, 16, 16); ctx->ExecuteCommandList(l, TRUE); want8(t.t, 3, 3, 0xff0000ff, "chạy danh sách, trái"); want8(t.t, 12, 3, 0xffff0000, "chạy danh sách, phải"); ctx->VSGetShader(&gv, NULL, NULL); check(gv == vq, "ExecuteCommandList(TRUE) giữ trạng thái"); REL(gv); set_cb(full(1, 1, 0, 1)); ctx->Draw(4, 0); want8(t.t, 12, 3, 0xff00ffff, "vẽ tiếp sau danh sách");
        ctx->ExecuteCommandList(l, FALSE); ctx->VSGetShader(&gv, NULL, NULL); check(!gv, "ExecuteCommandList(FALSE) dọn trạng thái"); REL(gv); want8(t.t, 12, 3, 0xffff0000, "chạy lại lần hai"); REL(l); REL(dc);
    }
    if (begin("D3D11.1")) {
        Target t(16, 16); ID3D11DeviceContext1 *c1; ID3D11Device1 *d1; OK(ctx->QueryInterface(__uuidof(ID3D11DeviceContext1), (void **)&c1)); OK(dev->QueryInterface(__uuidof(ID3D11Device1), (void **)&d1)); t.clear(0, 0, 0, 1); float k[4] = { 1, 0, 0, 1 }; D3D11_RECT rc = { 4, 4, 8, 8 }; c1->ClearView(t.v, k, &rc, 1); want8(t.t, 5, 5, 0xff0000ff, "ClearView trong khung"); want8(t.t, 9, 5, 0xff000000, "ClearView ngoài khung");
        ID3DDeviceContextState *s, *old = NULL, *o2 = NULL; D3D_FEATURE_LEVEL fl = level, got; OK(d1->CreateDeviceContextState(0, &fl, 1, D3D11_SDK_VERSION, __uuidof(ID3D11Device1), &got, &s)); base(t.v, NULL, 16, 16); c1->SwapDeviceContextState(s, &old); ID3D11VertexShader *g = NULL; ctx->VSGetShader(&g, NULL, NULL); check(!g, "bộ trạng thái mới trống"); REL(g); c1->SwapDeviceContextState(old, &o2); ctx->VSGetShader(&g, NULL, NULL); check(g == vq, "đổi lại bộ cũ"); check(o2 == s, "trả đúng bộ vừa dùng"); REL(g); set_cb(full(0, 1, 0, 1)); ctx->Draw(4, 0); want8(t.t, 9, 5, 0xff00ff00, "vẽ sau khi đổi lại"); REL(old); REL(o2); REL(s);
        ID3D11Device5 *d5 = NULL; ID3D11DeviceContext4 *c4 = NULL; if (SUCCEEDED(dev->QueryInterface(__uuidof(ID3D11Device5), (void **)&d5)) && SUCCEEDED(ctx->QueryInterface(__uuidof(ID3D11DeviceContext4), (void **)&c4))) { ID3D11Fence *f = NULL; OK(d5->CreateFence(3, D3D11_FENCE_FLAG_NONE, __uuidof(ID3D11Fence), (void **)&f)); if (f) { HANDLE e = CreateEventA(NULL, FALSE, FALSE, NULL); OK(f->SetEventOnCompletion(9, e)); check(WaitForSingleObject(e, 0) == WAIT_TIMEOUT, "hàng rào chưa tới"); OK(c4->Signal(f, 9)); c4->Flush(); check(WaitForSingleObject(e, 5000) == WAIT_OBJECT_0 && f->GetCompletedValue() == 9, "hàng rào tới 9", (double)f->GetCompletedValue(), 9); CloseHandle(e); f->Release(); } } REL(c4); REL(d5); REL(c1); REL(d1);
    }
    if (begin("bỏ lệnh trong danh sách ghi sau")) { // SetPredication ghi vào danh sách, kết quả chỉ biết lúc phát
        Target t(16, 16); ID3D11DeviceContext *dc = NULL; OK(dev->CreateDeferredContext(0, &dc)); D3D11_QUERY_DESC qd = { D3D11_QUERY_OCCLUSION_PREDICATE, 0 }; ID3D11Predicate *seen = NULL, *none = NULL; OK(dev->CreatePredicate(&qd, &seen)); OK(dev->CreatePredicate(&qd, &none));
        ID3D11Buffer *dy = buf(16, D3D11_BIND_CONSTANT_BUFFER, NULL, 0, 0, D3D11_USAGE_DYNAMIC, D3D11_CPU_ACCESS_WRITE); D3D11_MAPPED_SUBRESOURCE m = {};
        base(t.v, NULL, 16, 16, dc); set_cb(quad(-1, 1, 1, 1, 1, 0, 0, 1), dc); dc->Draw(4, 0);                       // trên trái: luôn vẽ
        dc->SetPredication(seen, FALSE); set_cb(quad(0, 1, 1, 1, 0, 1, 0, 1), dc); dc->Draw(4, 0);                    // trên phải: vẽ khi có thấy
        OK(dc->Map(dy, 0, D3D11_MAP_WRITE_DISCARD, 0, &m)); if (m.pData) { float f = 7; memcpy(m.pData, &f, 4); } dc->Unmap(dy, 0); // Map nằm giữa hai lệnh bị ràng buộc vẫn phải chạy
        dc->SetPredication(none, FALSE); set_cb(quad(-1, 0, 1, 1, 0, 0, 1, 1), dc); dc->Draw(4, 0);                   // dưới trái: không vẽ vì chẳng thấy gì
        dc->SetPredication(NULL, FALSE); set_cb(quad(0, 0, 1, 1, 1, 1, 0, 1), dc); dc->Draw(4, 0); ID3D11CommandList *l = NULL, *ll = NULL; OK(dc->FinishCommandList(FALSE, &l)); // dưới phải: luôn vẽ
        auto measure = [&](ID3D11Predicate *q, bool hit) { base(t.v, NULL, 16, 16); set_cb(hit ? full(0, 0, 0, 1) : quad(5, 5, 1, 1, 0, 0, 0, 1)); ctx->Begin(q); ctx->Draw(4, 0); ctx->End(q); };
        measure(seen, true); measure(none, false); t.clear(0, 0, 0, 1); ctx->ExecuteCommandList(l, FALSE); want8(t.t, 3, 3, 0xff0000ff, "không ràng buộc"); want8(t.t, 12, 3, 0xff00ff00, "truy vấn thấy điểm ảnh thì vẽ"); want8(t.t, 3, 12, 0xff000000, "truy vấn không thấy gì thì bỏ"); want8(t.t, 12, 12, 0xff00ffff, "sau SetPredication(NULL)"); check(((float *)read(dy).data())[0] == 7, "Map giữa hai đoạn");
        measure(seen, false); measure(none, true); t.clear(0, 0, 0, 1); ctx->ExecuteCommandList(l, FALSE); want8(t.t, 12, 3, 0xff000000, "phát lại, kết quả đã đổi: bỏ"); want8(t.t, 3, 12, 0xffff0000, "phát lại, kết quả đã đổi: vẽ");
        dc->ExecuteCommandList(l, FALSE); OK(dc->FinishCommandList(FALSE, &ll)); REL(l); t.clear(0, 0, 0, 1); ctx->ExecuteCommandList(ll, FALSE); want8(t.t, 3, 3, 0xff0000ff, "danh sách trong danh sách"); want8(t.t, 12, 3, 0xff000000, "danh sách trong danh sách, bỏ"); want8(t.t, 3, 12, 0xffff0000, "danh sách trong danh sách, vẽ"); REL(ll); REL(dy); REL(seen); REL(none); REL(dc);
    }
    if (begin("ghi đọc thẳng và Discard")) {
        ID3D11Device3 *d3 = NULL; OK(dev->QueryInterface(__uuidof(ID3D11Device3), (void **)&d3)); ID3D11DeviceContext1 *c1 = NULL; OK(ctx->QueryInterface(__uuidof(ID3D11DeviceContext1), (void **)&c1)); ID3D11Texture2D *a = tex2d(8, 8, RGBA, SRV | RT, 2); UINT in[64], out[64]; for (UINT k = 0; k < 64; k++) in[k] = 0xff000000u + k * 0x010203u;
        d3->WriteToSubresource(a, 0, NULL, in, 32, 0); memset(out, 0, sizeof out); d3->ReadFromSubresource(out, 32, 0, a, 0, NULL); check(!memcmp(in, out, sizeof in), "ReadFromSubresource cả ảnh");
        D3D11_BOX b = { 2, 3, 0, 4, 5, 1 }; UINT four[4] = { 1, 2, 3, 4 }; d3->WriteToSubresource(a, 0, &b, four, 8, 0); memset(out, 0, sizeof out); D3D11_BOX r = { 1, 3, 0, 5, 5, 1 }; d3->ReadFromSubresource(out, 16, 0, a, 0, &r); check(out[0] == in[25] && out[1] == 1 && out[2] == 2 && out[3] == in[28] && out[5] == 3 && out[6] == 4, "ghi và đọc một khung", out[1], 1);
        d3->WriteToSubresource(a, 1, NULL, in, 16, 0); out[0] = 0; D3D11_BOX o = { 3, 1, 0, 4, 2, 1 }; d3->ReadFromSubresource(out, 4, 0, a, 1, &o); check(out[0] == in[7], "mức mip 1"); REL(a); REL(d3);
        Target t(16, 16); t.clear(1, 0, 0, 1); want8(t.t, 3, 3, 0xff0000ff, "trước DiscardView"); c1->DiscardView(t.v); base(t.v, NULL, 16, 16); set_cb(full(0, 1, 0, 1)); ctx->Draw(4, 0); want8(t.t, 3, 3, 0xff00ff00, "DiscardView rồi vẽ kín"); c1->DiscardResource(t.t); t.clear(0, 0, 1, 1); want8(t.t, 9, 9, 0xffff0000, "DiscardResource rồi xóa");
        D3D11_RECT h = { 0, 0, 8, 16 }; c1->DiscardView1(t.v, &h, 1); want8(t.t, 12, 3, 0xffff0000, "DiscardView1 nửa trái, nửa phải còn nguyên"); REL(c1);
    }
    if (begin("ClearView có khung")) {
        ID3D11DeviceContext1 *c1 = NULL; OK(ctx->QueryInterface(__uuidof(ID3D11DeviceContext1), (void **)&c1)); D3D11_RECT rc[2] = { { 2, 2, 6, 6 }, { 10, 1, 12, 3 } }; float k[4] = { 7, 9.9f, 0, 3 }, one[4] = { 1, 0.5f, 0, 1 }; ctx->ClearState();
        ID3D11Texture2D *a = tex2d(16, 16, DXGI_FORMAT_R8G8B8A8_UINT, RT | UA); ID3D11RenderTargetView *rv = NULL; ID3D11UnorderedAccessView *uv = NULL; OK(dev->CreateRenderTargetView(a, NULL, &rv)); OK(dev->CreateUnorderedAccessView(a, NULL, &uv)); UINT z4[4] = { 1, 1, 1, 1 }; ctx->ClearUnorderedAccessViewUint(uv, z4);
        c1->ClearView(rv, k, rc, 2); want8(a, 3, 3, 0x03000907, "đích số nguyên, trong khung", 0, 0); want8(a, 11, 2, 0x03000907, "đích số nguyên, khung hai", 0, 0); want8(a, 7, 3, 0x01010101, "đích số nguyên, ngoài khung", 0, 0);
        ctx->ClearUnorderedAccessViewUint(uv, z4); c1->ClearView(uv, k, rc, 2); want8(a, 5, 5, 0x03000907, "UAV ảnh số nguyên", 0, 0); want8(a, 11, 2, 0x03000907, "UAV ảnh, khung hai", 0, 0); want8(a, 9, 2, 0x01010101, "UAV ảnh, ngoài khung", 0, 0); c1->ClearView(uv, k, NULL, 0); want8(a, 9, 2, 0x03000907, "UAV ảnh, cả ảnh", 0, 0); REL(uv); REL(rv); REL(a);
        a = tex2d(16, 16, RGBA, UA, 1, 3); D3D11_UNORDERED_ACCESS_VIEW_DESC ud = {}; ud.Format = RGBA; ud.ViewDimension = D3D11_UAV_DIMENSION_TEXTURE2DARRAY; ud.Texture2DArray.FirstArraySlice = 1; ud.Texture2DArray.ArraySize = 2; OK(dev->CreateUnorderedAccessView(a, &ud, &uv)); c1->ClearView(uv, one, rc, 1); want8(a, 3, 3, 0xff0080ff, "UAV mảng, lớp 2", 2); want8(a, 3, 3, 0, "UAV mảng, lớp 0 không đụng", 0); REL(uv); REL(a);
        ID3D11Buffer *b = buf(64, UA); ud = {}; ud.Format = DXGI_FORMAT_R32_UINT; ud.ViewDimension = D3D11_UAV_DIMENSION_BUFFER; ud.Buffer.FirstElement = 2; ud.Buffer.NumElements = 10; OK(dev->CreateUnorderedAccessView(b, &ud, &uv)); D3D11_RECT br = { 3, 0, 6, 1 }; ctx->UpdateSubresource(b, 0, NULL, std::vector<UINT>(16, 5).data(), 0, 0); c1->ClearView(uv, k, &br, 1); auto v = read(b); check(v[4] == 5 && v[5] == 7 && v[7] == 7 && v[8] == 5, "UAV buffer: phần tử 3 tới 5", v[5], 7); REL(uv); REL(b); REL(c1);
    }
    if (begin("hàng rào không chờ")) {
        ID3D11Device5 *d5 = NULL; ID3D11DeviceContext4 *c4 = NULL; OK(dev->QueryInterface(__uuidof(ID3D11Device5), (void **)&d5)); OK(ctx->QueryInterface(__uuidof(ID3D11DeviceContext4), (void **)&c4)); ID3D11Fence *f = NULL; OK(d5->CreateFence(0, D3D11_FENCE_FLAG_NONE, __uuidof(ID3D11Fence), (void **)&f));
        Target t(1024, 1024); base(t.v, NULL, 1024, 1024); D3D11_BLEND_DESC bd = {}; bd.RenderTarget[0] = { TRUE, D3D11_BLEND_SRC_ALPHA, D3D11_BLEND_INV_SRC_ALPHA, D3D11_BLEND_OP_ADD, D3D11_BLEND_ONE, D3D11_BLEND_ZERO, D3D11_BLEND_OP_ADD, 15 }; ID3D11BlendState *bs; OK(dev->CreateBlendState(&bd, &bs)); ctx->OMSetBlendState(bs, NULL, ~0u); set_cb(full(1, 1, 1, 0.01f)); for (int k = 0; k < 100; k++) ctx->Draw(4, 0);
        HANDLE h = CreateEventA(NULL, FALSE, FALSE, NULL); OK(c4->Signal(f, 5)); OK(f->SetEventOnCompletion(5, h)); OK(c4->Wait(f, 5)); check(WaitForSingleObject(h, 60000) == WAIT_OBJECT_0 && f->GetCompletedValue() == 5, "sự kiện khi GPU tới");
        bool quick = false; double sig = 0, all = 0; // máy đang tải nặng có thể ngắt luồng này đúng lúc đo, nên một lần chậm chưa nói lên gì: Signal có chờ GPU thì lần nào cũng chậm
        for (int go = 0; go < 5 && !quick; go++) {
            ID3D11Fence *g = NULL; if (FAILED(d5->CreateFence(0, D3D11_FENCE_FLAG_NONE, __uuidof(ID3D11Fence), (void **)&g))) break;
            for (int k = 0; k < 100; k++) ctx->Draw(4, 0);
            LARGE_INTEGER a, b, e, q; QueryPerformanceFrequency(&q); QueryPerformanceCounter(&a); c4->Signal(g, 1); QueryPerformanceCounter(&b); UINT64 early = g->GetCompletedValue(); g->SetEventOnCompletion(1, NULL); QueryPerformanceCounter(&e);
            sig = (double)(b.QuadPart - a.QuadPart) * 1e3 / q.QuadPart; all = (double)(e.QuadPart - a.QuadPart) * 1e3 / q.QuadPart; quick = all < 5 || (sig < all / 2 && early == 0); REL(g);
        }
        check(quick, "Signal trả về trước khi GPU xong", sig, all); printf("Signal mất %.2f ms, GPU mất %.2f ms\n", sig, all);
        OK(c4->Signal(f, 6)); OK(c4->Signal(f, 7)); OK(f->SetEventOnCompletion(7, NULL)); check(f->GetCompletedValue() == 7, "SetEventOnCompletion(NULL) chờ tại chỗ"); OK(f->SetEventOnCompletion(6, h)); check(WaitForSingleObject(h, 0) == WAIT_OBJECT_0, "mốc đã qua thì bật ngay");
        c4->Flush1(D3D11_CONTEXT_TYPE_ALL, h); check(WaitForSingleObject(h, 20000) == WAIT_OBJECT_0, "Flush1 bật sự kiện"); for (UINT64 k = 8; k < 200; k++) c4->Signal(f, k); OK(f->SetEventOnCompletion(199, h)); check(WaitForSingleObject(h, 20000) == WAIT_OBJECT_0 && f->GetCompletedValue() == 199, "nhiều mốc liền nhau"); CloseHandle(h); REL(bs); REL(f); REL(c4); REL(d5);
    }
    if (begin("tài nguyên dùng chung")) {
        ID3D11Device *dv2 = NULL; ID3D11DeviceContext *cx2 = NULL; OK(D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, &level, 1, D3D11_SDK_VERSION, &dv2, NULL, &cx2));
        ID3D11Texture2D *a = tex2d(16, 16, RGBA, RT | SRV, 1, 1, 1, D3D11_RESOURCE_MISC_SHARED), *b = NULL, *none = NULL; IDXGIResource *r = NULL; OK(a->QueryInterface(__uuidof(IDXGIResource), (void **)&r)); HANDLE h = NULL; OK(r->GetSharedHandle(&h)); REL(r); ID3D11RenderTargetView *v = NULL, *w = NULL; OK(dev->CreateRenderTargetView(a, NULL, &v)); float red[4] = { 1, 0, 0, 1 }, green[4] = { 0, 1, 0, 1 }; ctx->ClearRenderTargetView(v, red); ctx->Flush();
        OK(dv2->OpenSharedResource(h, __uuidof(ID3D11Texture2D), (void **)&b)); check(dv2->OpenSharedResource((HANDLE)(INT_PTR)0x1234, __uuidof(ID3D11Texture2D), (void **)&none) == E_INVALIDARG && !none, "handle lạ");
        if (b) { ID3D11Device *o = NULL; b->GetDevice(&o); check(o == dv2, "tài nguyên mở ra thuộc thiết bị hai"); REL(o); D3D11_TEXTURE2D_DESC d; b->GetDesc(&d); check(d.Width == 16 && d.Format == RGBA, "cùng mô tả");
            ID3D11Device *d1 = dev; ID3D11DeviceContext *c1 = ctx; ctx->Flush(); { ID3D11Query *q; D3D11_QUERY_DESC qd = { D3D11_QUERY_EVENT, 0 }; dev->CreateQuery(&qd, &q); ctx->End(q); while (ctx->GetData(q, NULL, 0, 0) != S_OK) Sleep(0); q->Release(); }
            dev = dv2; ctx = cx2; want8(b, 3, 3, 0xff0000ff, "thiết bị hai thấy nội dung"); OK(dev->CreateRenderTargetView(b, NULL, &w)); ctx->ClearRenderTargetView(w, green); { ID3D11Query *q; D3D11_QUERY_DESC qd = { D3D11_QUERY_EVENT, 0 }; dev->CreateQuery(&qd, &q); ctx->End(q); while (ctx->GetData(q, NULL, 0, 0) != S_OK) Sleep(0); q->Release(); } dev = d1; ctx = c1; want8(a, 9, 9, 0xff00ff00, "thiết bị một thấy phần thiết bị hai ghi"); }
        REL(v); REL(a); if (b) { ID3D11Device *d1 = dev; ID3D11DeviceContext *c1 = ctx; dev = dv2; ctx = cx2; want8(b, 5, 5, 0xff00ff00, "bản gốc bị thả, bản mở ra vẫn sống"); dev = d1; ctx = c1; } REL(w); REL(b);
        a = tex2d(8, 8, RGBA, RT, 1, 1, 1, D3D11_RESOURCE_MISC_SHARED_KEYEDMUTEX); IDXGIKeyedMutex *k1 = NULL, *k2 = NULL; OK(a->QueryInterface(__uuidof(IDXGIResource), (void **)&r)); OK(r->GetSharedHandle(&h)); REL(r); OK(dv2->OpenSharedResource(h, __uuidof(ID3D11Texture2D), (void **)&b)); OK(a->QueryInterface(__uuidof(IDXGIKeyedMutex), (void **)&k1)); if (b) OK(b->QueryInterface(__uuidof(IDXGIKeyedMutex), (void **)&k2));
        if (k1 && k2) { OK(k1->AcquireSync(0, 0)); check(k2->AcquireSync(0, 10) == (HRESULT)WAIT_TIMEOUT, "khóa đang bị giữ thì hết giờ"); check(k2->ReleaseSync(3) == DXGI_ERROR_INVALID_CALL, "thả khóa không phải của mình"); OK(k1->ReleaseSync(3)); check(k2->AcquireSync(0, 10) == (HRESULT)WAIT_TIMEOUT, "sai số khóa"); OK(k2->AcquireSync(3, 1000)); OK(k2->ReleaseSync(0)); } REL(k1); REL(k2); REL(b); REL(a);
        ID3D11Device1 *e1 = NULL; OK(dv2->QueryInterface(__uuidof(ID3D11Device1), (void **)&e1)); a = tex2d(8, 8, RGBA, RT, 1, 1, 1, D3D11_RESOURCE_MISC_SHARED | D3D11_RESOURCE_MISC_SHARED_NTHANDLE); IDXGIResource1 *r1 = NULL; OK(a->QueryInterface(__uuidof(IDXGIResource1), (void **)&r1)); HANDLE n = NULL; OK(r1->CreateSharedHandle(NULL, DXGI_SHARED_RESOURCE_READ, L"vigil-thu", &n)); REL(r1); OK(e1->OpenSharedResource1(n, __uuidof(ID3D11Texture2D), (void **)&b)); REL(b); OK(e1->OpenSharedResourceByName(L"vigil-thu", DXGI_SHARED_RESOURCE_READ, __uuidof(ID3D11Texture2D), (void **)&b)); REL(b); check(e1->OpenSharedResourceByName(L"khong-co", DXGI_SHARED_RESOURCE_READ, __uuidof(ID3D11Texture2D), (void **)&b) == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND), "tên lạ"); HANDLE copy = NULL;
        check(DuplicateHandle(GetCurrentProcess(), n, GetCurrentProcess(), &copy, 0, FALSE, DUPLICATE_SAME_ACCESS), "duplicate NT texture handle");
        CloseHandle(n);
        check(FAILED(e1->OpenSharedResource1(n, __uuidof(ID3D11Texture2D), (void **)&none)) && !none, "closed NT texture handle");
        HANDLE unrelated = CreateEventW(NULL, TRUE, FALSE, NULL);
        check(FAILED(e1->OpenSharedResource1(unrelated, __uuidof(ID3D11Texture2D), (void **)&none)) && !none, "unrelated event is not a texture");
        CloseHandle(unrelated);
        if (copy) { OK(e1->OpenSharedResource1(copy, __uuidof(ID3D11Texture2D), (void **)&b)); REL(b); CloseHandle(copy); }
        REL(a); REL(e1);
        cx2->ClearState(); REL(cx2); ULONG left = dv2->Release(); check(left == 0, "thiết bị hai hết lượt giữ", left, 0);
    }
    if (begin("trả lời đúng phần không có")) {
        ID3D11VideoDevice *vd = NULL; OK(dev->QueryInterface(__uuidof(ID3D11VideoDevice), (void **)&vd)); if (vd) { check(vd->GetVideoDecoderProfileCount() == 0, "không có bộ giải mã"); GUID g; check(FAILED(vd->GetVideoDecoderProfile(0, &g)), "hồ sơ 0"); BOOL ok = TRUE; check(vd->CheckVideoDecoderFormat(&g, DXGI_FORMAT_NV12, &ok) == S_OK && !ok, "NV12"); D3D11_VIDEO_DECODER_DESC dd = {}; D3D11_VIDEO_DECODER_CONFIG dc = {}; ID3D11VideoDecoder *de = (ID3D11VideoDecoder *)1; check(FAILED(vd->CreateVideoDecoder(&dd, &dc, &de)) && !de, "CreateVideoDecoder"); REL(vd); }
        ID3D11ClassLinkage *cl = NULL; OK(dev->CreateClassLinkage(&cl)); if (cl) { ID3D11ClassInstance *ci = (ID3D11ClassInstance *)1; check(FAILED(cl->GetClassInstance("x", 0, &ci)) && !ci, "GetClassInstance"); auto code = ps_flat(); ID3D11PixelShader *p = NULL; OK(dev->CreatePixelShader(code.data(), code.size(), cl, &p)); REL(p); REL(cl); }
        {
            Code body; globals(body); op(body,101,{dst(OUTPUT,0,XYZW)});
            for (UINT i=0;i<2;i++) { op(body,144,{}, {i}); op(body,145,{}, {i,1,i}); }
            op(body,146,{}, {0,1,0x10002,0,1});
            op(body,120,{}, {0,19u<<12|2u<<20,0,0}); op(body,RET,{});
            for (UINT i=0;i<2;i++) {
                op(body,44,{}, {17u<<12|1u<<20,i}); op(body,MOV,{dst(OUTPUT,0,XYZW),imm(1-i,i,0,1)}); op(body,RET,{});
            }
            auto blob=dxbc(0,POSOUT,TARGET,body);
            const UINT info[]={0x45434649,88,0,2,1,1,28,28,52,80,0,0,84,1,0,1,2,68,72,0x10000,0,1,'A','B'};
            blob.insert(blob.begin()+44,4,0);
            UINT *head=(UINT *)blob.data(); head[6]=(UINT)blob.size()+sizeof info; head[7]=4;
            for (int i=8;i<11;i++) head[i]+=4;
            head[11]=(UINT)blob.size(); blob.insert(blob.end(),(const BYTE *)info,(const BYTE *)(info+24));
            ID3D11ClassLinkage *link=NULL; ID3D11PixelShader *shader=NULL; ID3D11ClassInstance *instance=NULL;
            OK(dev->CreateClassLinkage(&link));
            if (link) {
                OK(dev->CreatePixelShader(blob.data(),blob.size(),link,&shader));
                OK(link->CreateClassInstance("B",0,0,0,0,&instance));
                if (instance && shader) {
                    Target t(8,8); base(t.v,NULL,8,8); set_cb(full(0,0,0,1));
                    ctx->PSSetShader(shader,&instance,1); ctx->Draw(4,0); want8(t.t,3,3,0xff00ff00,"class B");
                    UINT n=1; ID3D11ClassInstance *got=NULL; ctx->PSGetShader(NULL,&got,&n);
                    check(n==1 && got==instance,"PSGetShader class"); REL(got); ctx->PSSetShader(pf,NULL,0);
                }
                REL(instance); REL(shader); REL(link);
            }
        }
        ID3D11Texture2D *a = tex2d(8, 8, RGBA, SRV, 4, 1, 1, D3D11_RESOURCE_MISC_RESOURCE_CLAMP); ctx->SetResourceMinLOD(a, 1.5f); check(ctx->GetResourceMinLOD(a) == 1.5f, "GetResourceMinLOD", ctx->GetResourceMinLOD(a), 1.5);
        if (a) {
            UINT pixel=0xff112233; ctx->UpdateSubresource(a,3,NULL,&pixel,4,0);
            ID3D11ShaderResourceView *sv=NULL; OK(dev->CreateShaderResourceView(a,NULL,&sv));
            Target t(8,8); base(t.v,NULL,8,8); auto ps=SHADER(Pixel,ps_sample(D2D)); auto sm=sampler(D3D11_FILTER_MIN_MAG_MIP_POINT);
            ctx->PSSetSamplers(0,1,&sm); ctx->PSSetShader(ps,NULL,0); ctx->PSSetShaderResources(0,1,&sv);
            set_cb(full(0,0,0,0)); ctx->SetResourceMinLOD(a,3); ctx->Draw(4,0); want8(t.t,3,3,pixel,"clamp mip 3");
            REL(ps); REL(sm); REL(sv);
        }
        REL(a); a = tex2d(8, 8, RGBA, SRV, 4); ctx->SetResourceMinLOD(a, 1.5f); check(ctx->GetResourceMinLOD(a) == 0, "SetResourceMinLOD cần RESOURCE_CLAMP", ctx->GetResourceMinLOD(a), 0); REL(a);
        for (int k = 8; k < 16; k++) { D3D11_QUERY_DESC qd = { (D3D11_QUERY)k, 0 }; ID3D11Query *q = NULL; OK(dev->CreateQuery(&qd, &q)); if (q) check(q->GetDataSize() == (k & 1 ? 4u : 16u), "cỡ truy vấn SO theo stream", q->GetDataSize()); REL(q); }
    }
    if (begin("shader HLSL")) { // các lệnh ít gặp, chạy từ mã HLSL qua đúng đường của chương trình
        typedef HRESULT (WINAPI *Comp)(LPCVOID, SIZE_T, LPCSTR, const void *, void *, LPCSTR, LPCSTR, UINT, UINT, ID3DBlob **, ID3DBlob **); HMODULE dc = LoadLibraryA("d3dcompiler_47.dll"); Comp comp = dc ? (Comp)(void *)GetProcAddress(dc, "D3DCompile") : NULL; check(comp != NULL, "d3dcompiler_47");
        auto hlsl = [&](const char *src, const char *target) { std::vector<BYTE> o; ID3DBlob *b = NULL, *e = NULL; HRESULT q = comp ? comp(src, strlen(src), NULL, NULL, NULL, "main", target, 0, 0, &b, &e) : E_FAIL; if (FAILED(q)) { bad++; printf("SAI %s, %s: %s\n", section, target, e ? (char *)e->GetBufferPointer() : "không dịch được"); fflush(stdout); } else o.assign((BYTE *)b->GetBufferPointer(), (BYTE *)b->GetBufferPointer() + b->GetBufferSize()); REL(b); REL(e); return o; };
        const DXGI_FORMAT F4 = DXGI_FORMAT_R32G32B32A32_FLOAT; auto wantf = [&](ID3D11Texture2D *t, UINT x, UINT y, float a, float b, float c, float d, const char *what, float slack = 0.01f) { float v[4]; memcpy(v, px(t, 0, x, y, 16), 16); float m[4] = { a, b, c, d }; bool ok = true; for (int k = 0; k < 4; k++) ok &= fabsf(v[k] - m[k]) <= slack; if (ok) good++; else { bad++; printf("SAI %s, %s (%u,%u): %g %g %g %g, phải là %g %g %g %g\n", section, what, x, y, v[0], v[1], v[2], v[3], a, b, c, d); fflush(stdout); } };
        ID3D11VertexShader *fs = NULL; auto vb = hlsl("struct O { float4 p : SV_Position; float2 u : TEXCOORD0; }; O main(uint i : SV_VertexID) { O o; float2 q = float2(i & 1, i >> 1); o.p = float4(q.x * 2 - 1, 1 - q.y * 2, 0, 1); o.u = q * 8; return o; }", "vs_5_0"); if (!vb.empty()) fs = SHADER(Vertex, vb); // u: tọa độ điểm ảnh 0 tới 8
        auto run = [&](const char *src, Target &t) { auto b = hlsl(src, "ps_5_0"); if (b.empty() || !fs) return; ID3D11PixelShader *p = SHADER(Pixel, b); ctx->VSSetShader(fs, NULL, 0); ctx->PSSetShader(p, NULL, 0); ctx->Draw(4, 0); REL(p); (void)t; };
        ID3D11Texture2D *im = tex2d(8, 8, F4, SRV, 4); for (UINT m = 0; m < 4; m++) { std::vector<float> px4((8 >> m) * (8 >> m) * 4, (float)m + 1); ctx->UpdateSubresource(im, m, NULL, px4.data(), (8 >> m) * 16, 0); } ID3D11ShaderResourceView *sv; OK(dev->CreateShaderResourceView(im, NULL, &sv)); ID3D11SamplerState *sp = sampler(D3D11_FILTER_MIN_MAG_MIP_POINT, D3D11_TEXTURE_ADDRESS_WRAP), *cl = NULL; D3D11_SAMPLER_DESC cd = { D3D11_FILTER_MIN_MAG_MIP_POINT, D3D11_TEXTURE_ADDRESS_WRAP, D3D11_TEXTURE_ADDRESS_WRAP, D3D11_TEXTURE_ADDRESS_WRAP, 0, 1, D3D11_COMPARISON_LESS, {}, 0, 1 }; OK(dev->CreateSamplerState(&cd, &cl));
        {
            Target t(8, 8, F4); base(t.v, NULL, 8, 8); ctx->PSSetShaderResources(0, 1, &sv); ctx->PSSetSamplers(0, 1, &sp); ctx->PSSetSamplers(1, 1, &cl);
            run("Texture2D<float4> t; SamplerState s; float4 main(float4 p : SV_Position, float2 u : TEXCOORD0) : SV_Target { return float4(t.SampleBias(s, u / 8, 0).x, t.SampleBias(s, u / 8, 2).x, t.SampleBias(s, u / 4, 1).x, t.SampleBias(s, u / 2, -2).x); }", t); wantf(t.t, 3, 3, 1, 3, 3, 1, "SampleBias");
            run("Texture2D<float4> t; SamplerState s : register(s0), c : register(s1); float4 main(float4 p : SV_Position, float2 u : TEXCOORD0) : SV_Target { return float4(t.CalculateLevelOfDetail(s, u / 8), t.CalculateLevelOfDetail(s, u / 2), t.CalculateLevelOfDetail(c, u / 2), t.CalculateLevelOfDetailUnclamped(c, u / 2)); }", t); wantf(t.t, 4, 4, 0, 2, 1, 2, "CalculateLevelOfDetail", 0.02f);
            run("float4 main(float4 p : SV_Position, float2 u : TEXCOORD0) : SV_Target { float2 a = EvaluateAttributeSnapped(u, int2(4, -4)), b = EvaluateAttributeCentroid(u); return float4(a, b); }", t); wantf(t.t, 3, 5, 3.75f, 5.25f, 3.5f, 5.5f, "EvaluateAttributeSnapped, Centroid");
            run("float4 main(float4 p : SV_Position, float2 u : TEXCOORD0) : SV_Target { return float4(GetRenderTargetSampleCount(), 0, 0, 7); }", t); wantf(t.t, 1, 1, 1, 0, 0, 7, "GetRenderTargetSampleCount, 1 mẫu");
        }
        {
            Target t(8, 8, F4, 0, 4), o(8, 8, F4); base(t.v, NULL, 8, 8); static const float at[4][2] = { { -0.125f, -0.375f }, { 0.375f, -0.125f }, { -0.375f, 0.125f }, { 0.125f, 0.375f } };
            run("float4 main(float4 p : SV_Position, float2 u : TEXCOORD0) : SV_Target { return float4(EvaluateAttributeAtSample(u, 1) - floor(p.xy), EvaluateAttributeAtSample(u, 2) - floor(p.xy)); }", t); ctx->ResolveSubresource(o.t, 0, t.t, 0, F4); wantf(o.t, 3, 5, 0.5f + at[1][0], 0.5f + at[1][1], 0.5f + at[2][0], 0.5f + at[2][1], "EvaluateAttributeAtSample");
            run("float4 main(float4 p : SV_Position, float2 u : TEXCOORD0) : SV_Target { return float4(GetRenderTargetSampleCount(), 0, 0, 7); }", t); ctx->ResolveSubresource(o.t, 0, t.t, 0, F4); wantf(o.t, 1, 1, 4, 0, 0, 7, "GetRenderTargetSampleCount, 4 mẫu");
            run("float4 main(float4 p : SV_Position, float2 u : TEXCOORD0, uint i : SV_SampleIndex) : SV_Target { return float4(i, i * i, 0, 1); }", t); ctx->ResolveSubresource(o.t, 0, t.t, 0, F4); wantf(o.t, 1, 1, 1.5f, 3.5f, 0, 1, "SV_SampleIndex chạy từng mẫu");
        }
        if (level >= D3D_FEATURE_LEVEL_11_0) {
            Target t(8, 8, F4); float zero[4] = { 0, 0, 0, 0 }; auto pc = hlsl("struct O { float4 p : SV_Position; float4 c : COLOR; }; float4 main(O i) : SV_Target { return i.c; }", "ps_5_0"), vp = hlsl("float4 main(uint i : SV_VertexID) : POS { return float4((i & 1) * 2.0 - 1, 1 - (i >> 1) * 2.0, 0, 1); }", "vs_5_0"); ID3D11PixelShader *p = pc.empty() ? NULL : SHADER(Pixel, pc); ID3D11VertexShader *v = vp.empty() ? NULL : SHADER(Vertex, vp);
            #define HSBODY(dom, top, e, in_) "struct K { float e[" e "] : SV_TessFactor; " in_ " }; struct V { float4 p : POS; }; K pc(InputPatch<V, 4> v) { K k = (K)0; for (int j = 0; j < " e "; j++) k.e[j] = 4; SETIN return k; } [domain(\"" dom "\")] [partitioning(\"integer\")] [outputtopology(\"" top "\")] [outputcontrolpoints(4)] [patchconstantfunc(\"pc\")] V main(InputPatch<V, 4> v, uint i : SV_OutputControlPointID) { return v[i]; }"
            auto h1 = hlsl("#define SETIN k.i[0] = k.i[1] = 4;\n" HSBODY("quad", "triangle_cw", "4", "float i[2] : SV_InsideTessFactor;"), "hs_5_0"), h2 = hlsl("#define SETIN\n" HSBODY("isoline", "line", "2", ""), "hs_5_0");
            auto d1 = hlsl("struct K { float e[4] : SV_TessFactor; float i[2] : SV_InsideTessFactor; }; struct V { float4 p : POS; }; struct O { float4 p : SV_Position; float4 c : COLOR; }; [domain(\"quad\")] O main(K k, float2 u : SV_DomainLocation, const OutputPatch<V, 4> v) { O o; o.p = lerp(lerp(v[0].p, v[1].p, u.x), lerp(v[2].p, v[3].p, u.x), u.y); o.c = float4(u, k.e[2], k.i[1]); return o; }", "ds_5_0");
            auto d2 = hlsl("struct K { float e[2] : SV_TessFactor; }; struct V { float4 p : POS; }; struct O { float4 p : SV_Position; float4 c : COLOR; }; [domain(\"isoline\")] O main(K k, float2 u : SV_DomainLocation, const OutputPatch<V, 4> v) { O o; o.p = float4(u.x * 2 - 1, 1 - (u.y * 8 + 0.5) / 4, 0, 1); o.c = float4(u, k.e[1], 9); return o; }", "ds_5_0");
            ID3D11HullShader *hh[2] = { h1.empty() ? NULL : SHADER(Hull, h1), h2.empty() ? NULL : SHADER(Hull, h2) }; ID3D11DomainShader *dd[2] = { d1.empty() ? NULL : SHADER(Domain, d1), d2.empty() ? NULL : SHADER(Domain, d2) };
            for (int k = 0; k < 2; k++) if (hh[k] && dd[k] && p && v) {
                base(t.v, NULL, 8, 8); ctx->ClearRenderTargetView(t.v, zero); ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_4_CONTROL_POINT_PATCHLIST); ctx->VSSetShader(v, NULL, 0); ctx->HSSetShader(hh[k], NULL, 0); ctx->DSSetShader(dd[k], NULL, 0); ctx->PSSetShader(p, NULL, 0); ctx->Draw(4, 0);
                if (!k) { wantf(t.t, 1, 1, 1.5f / 8, 1.5f / 8, 4, 4, "DS quad, góc trên"); wantf(t.t, 6, 3, 6.5f / 8, 3.5f / 8, 4, 4, "DS quad, bên phải"); } else { wantf(t.t, 3, 2, 3.5f / 8, 0.25f, 4, 9, "isoline, đường thứ hai", 0.07f); wantf(t.t, 3, 6, 3.5f / 8, 0.75f, 4, 9, "isoline, đường thứ tư", 0.07f); wantf(t.t, 3, 3, 0, 0, 0, 0, "isoline, giữa hai đường"); }
            }
            for (int k = 0; k < 2; k++) { REL(hh[k]); REL(dd[k]); }
            auto gb = hlsl("struct V { float4 p : POS; }; struct O { float4 p : SV_Position; float4 c : COLOR; }; [instance(4)] [maxvertexcount(4)] void main(point V v[1], uint n : SV_GSInstanceID, uint id : SV_PrimitiveID, inout TriangleStream<O> s) { for (int k = 0; k < 4; k++) { O o; o.p = float4((n & 1) + (k & 1) - 1.0, 1.0 - (n >> 1) - (k >> 1), 0, 1); o.c = float4(n + 1, id, 5, 1); s.Append(o); } s.RestartStrip(); }", "gs_5_0"); ID3D11GeometryShader *g = gb.empty() ? NULL : SHADER(Geometry, gb);
            if (g && v && p) { base(t.v, NULL, 8, 8); ctx->ClearRenderTargetView(t.v, zero); ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_POINTLIST); ctx->VSSetShader(v, NULL, 0); ctx->GSSetShader(g, NULL, 0); ctx->PSSetShader(p, NULL, 0); ctx->Draw(1, 0); wantf(t.t, 1, 1, 1, 0, 5, 1, "GS lần chạy 0"); wantf(t.t, 6, 1, 2, 0, 5, 1, "GS lần chạy 1"); wantf(t.t, 1, 6, 3, 0, 5, 1, "GS lần chạy 2"); wantf(t.t, 6, 6, 4, 0, 5, 1, "GS lần chạy 3"); } REL(g);
            auto g2 = hlsl("struct V { float4 p : POS; }; struct A { float4 p : SV_Position; float2 a : AA; }; struct B { float b : BB; }; [maxvertexcount(6)] void main(point V v[1], uint id : SV_PrimitiveID, inout PointStream<A> s, inout PointStream<B> t) { A a; a.p = v[0].p; a.a = float2(id, id * 10); s.Append(a); for (uint k = 0; k < 3; k++) { B b; b.b = id * 100 + k; t.Append(b); } }", "gs_5_0");
            if (!g2.empty()) { // hai stream ra hai buffer, và truy vấn riêng cho stream 1
                D3D11_SO_DECLARATION_ENTRY so[2] = { { 0, "AA", 0, 0, 2, 0 }, { 1, "BB", 0, 0, 1, 1 } }; UINT st[2] = { 8, 4 }; OK(dev->CreateGeometryShaderWithStreamOutput(g2.data(), g2.size(), so, 2, st, 2, D3D11_SO_NO_RASTERIZED_STREAM, NULL, &g)); ID3D11Buffer *o[2] = { buf(64, D3D11_BIND_STREAM_OUTPUT), buf(64, D3D11_BIND_STREAM_OUTPUT) }; UINT z2[2] = { 0, 0 }; D3D11_QUERY_DESC qd = { D3D11_QUERY_SO_STATISTICS_STREAM1, 0 }, q0 = { D3D11_QUERY_SO_STATISTICS_STREAM0, 0 }; ID3D11Query *q = NULL, *r0 = NULL; OK(dev->CreateQuery(&qd, &q)); OK(dev->CreateQuery(&q0, &r0));
                if (g && v && q && r0) { base(NULL, NULL, 8, 8); ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_POINTLIST); ctx->VSSetShader(v, NULL, 0); ctx->GSSetShader(g, NULL, 0); ctx->PSSetShader(NULL, NULL, 0); ctx->SOSetTargets(2, o, z2); ctx->Begin(q); ctx->Draw(3, 0); ctx->End(q); ctx->Begin(r0); ctx->Draw(1, 0); ctx->End(r0); ctx->SOSetTargets(0, NULL, NULL); auto a = read(o[0]), b = read(o[1]); float f[2], e[3]; memcpy(f, &a[4], 8); memcpy(e, &b[3], 12); check(f[0] == 2 && f[1] == 20, "stream 0 ra buffer 0", f[1], 20); check(e[0] == 100 && e[1] == 101 && e[2] == 102, "stream 1 ra buffer 1", e[1], 101);
                    D3D11_QUERY_DATA_SO_STATISTICS sd = {}; if (query_result(q, &sd, sizeof sd)) statistics(sd.NumPrimitivesWritten == 9 && sd.PrimitivesStorageNeeded == 9, !sd.NumPrimitivesWritten && !sd.PrimitivesStorageNeeded, "SO_STATISTICS_STREAM1"); query_result(r0, &sd, sizeof sd); check(sd.NumPrimitivesWritten == 1, "SO_STATISTICS_STREAM0", (double)sd.NumPrimitivesWritten, 1); }
                REL(q); REL(r0); REL(o[0]); REL(o[1]); REL(g);
            }
            REL(p); REL(v);
        }
        ctx->ClearState(); REL(fs); REL(sv); REL(im); REL(sp); REL(cl);
    }
    if (begin("ảnh hai lớp NV12")) { // đường mà Unity, Unreal lấy khung phim
        typedef HRESULT (WINAPI *Comp)(LPCVOID, SIZE_T, LPCSTR, const void *, void *, LPCSTR, LPCSTR, UINT, UINT, ID3DBlob **, ID3DBlob **); HMODULE dc = LoadLibraryA("d3dcompiler_47.dll"); Comp comp = dc ? (Comp)(void *)GetProcAddress(dc, "D3DCompile") : NULL; check(comp != NULL, "d3dcompiler_47");
        auto hlsl = [&](const char *src, const char *target) { std::vector<BYTE> o; ID3DBlob *b = NULL, *e = NULL; HRESULT q = comp ? comp(src, strlen(src), NULL, NULL, NULL, "main", target, 0, 0, &b, &e) : E_FAIL; if (FAILED(q)) { bad++; printf("SAI %s, %s: %s\n", section, target, e ? (char *)e->GetBufferPointer() : "không dịch được"); fflush(stdout); } else o.assign((BYTE *)b->GetBufferPointer(), (BYTE *)b->GetBufferPointer() + b->GetBufferSize()); REL(b); REL(e); return o; };
        UINT sup = 0; OK(dev->CheckFormatSupport(DXGI_FORMAT_NV12, &sup)); check(sup & D3D11_FORMAT_SUPPORT_TEXTURE2D && sup & D3D11_FORMAT_SUPPORT_SHADER_SAMPLE, "CheckFormatSupport", sup);
        D3D11_TEXTURE2D_DESC d = {}; d.Width = 16; d.Height = 8; d.MipLevels = d.ArraySize = 1; d.Format = DXGI_FORMAT_NV12; d.SampleDesc.Count = 1; d.BindFlags = SRV; std::vector<BYTE> px0(24 * 12); for (UINT k = 0; k < px0.size(); k++) px0[k] = (BYTE)(k * 7 + 3); D3D11_SUBRESOURCE_DATA in = { px0.data(), 24, 0 };
        ID3D11Texture2D *a = NULL, *st = NULL, *dy = NULL, *odd = NULL; OK(dev->CreateTexture2D(&d, &in, &a)); d.Width = 15; check(dev->CreateTexture2D(&d, NULL, &odd) == E_INVALIDARG, "cỡ lẻ bị từ chối"); d.Width = 16; d.BindFlags = 0; d.Usage = D3D11_USAGE_STAGING; d.CPUAccessFlags = D3D11_CPU_ACCESS_READ | D3D11_CPU_ACCESS_WRITE; OK(dev->CreateTexture2D(&d, NULL, &st)); d.BindFlags = SRV; d.Usage = D3D11_USAGE_DYNAMIC; d.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE; OK(dev->CreateTexture2D(&d, NULL, &dy));
        if (a && st && dy) {
            D3D11_TEXTURE2D_DESC g; a->GetDesc(&g); check(g.Format == DXGI_FORMAT_NV12 && g.Width == 16 && g.Height == 8, "GetDesc", g.Format, 103);
            auto same = [&](ID3D11Texture2D *t, BYTE *w, const char *what) { ctx->CopyResource(st, t); D3D11_MAPPED_SUBRESOURCE m = {}; OK(ctx->Map(st, 0, D3D11_MAP_READ, 0, &m)); bool ok = m.pData != NULL; for (int y = 0; ok && y < 12; y++) ok = !memcmp((BYTE *)m.pData + y * m.RowPitch, w + y * 24, 16); ctx->Unmap(st, 0); check(ok, what); };
            same(a, px0.data(), "dữ liệu lúc tạo, chép ra rồi đọc"); std::vector<BYTE> p1 = px0; BYTE part[8 * 6]; for (int k = 0; k < 48; k++) part[k] = (BYTE)(200 - k); D3D11_BOX b = { 4, 2, 0, 12, 6, 1 }; ctx->UpdateSubresource(a, 0, &b, part, 8, 0); for (int y = 0; y < 4; y++) memcpy(&p1[(2 + y) * 24 + 4], part + y * 8, 8); for (int y = 0; y < 2; y++) memcpy(&p1[(8 + 1 + y) * 24 + 4], part + (4 + y) * 8, 8); same(a, p1.data(), "UpdateSubresource một khung");
            D3D11_MAPPED_SUBRESOURCE m = {}; OK(ctx->Map(dy, 0, D3D11_MAP_WRITE_DISCARD, 0, &m)); for (int y = 0; y < 12 && m.pData; y++) memcpy((BYTE *)m.pData + y * m.RowPitch, &p1[y * 24], 16); ctx->Unmap(dy, 0); same(dy, p1.data(), "Map ghi cả hai lớp");
            D3D11_SHADER_RESOURCE_VIEW_DESC vd = {}; vd.Format = DXGI_FORMAT_R8_UNORM; vd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D; vd.Texture2D.MipLevels = 1; ID3D11ShaderResourceView *v[2] = {}, *no = NULL; OK(dev->CreateShaderResourceView(dy, &vd, &v[0])); vd.Format = DXGI_FORMAT_R8G8_UNORM; OK(dev->CreateShaderResourceView(dy, &vd, &v[1])); vd.Format = DXGI_FORMAT_R8G8B8A8_UNORM; check(dev->CreateShaderResourceView(dy, &vd, &no) == E_INVALIDARG && dev->CreateShaderResourceView(dy, NULL, &no) == E_INVALIDARG, "view không hợp lớp nào");
            auto cs = hlsl("Texture2D<float> y : register(t0); Texture2D<float2> uv : register(t1); RWBuffer<uint> o : register(u0); [numthreads(16, 8, 1)] void main(uint3 i : SV_DispatchThreadID) { uint w, h, a, b; y.GetDimensions(w, h); uv.GetDimensions(a, b); float2 c = uv[i.xy / 2]; o[i.y * 16 + i.x] = (uint)(y[i.xy] * 255 + 0.5) | (uint)(c.x * 255 + 0.5) << 8 | (uint)(c.y * 255 + 0.5) << 16 | (w + a + h + b) << 24; }", "cs_5_0"); ID3D11ComputeShader *s = cs.empty() ? NULL : SHADER(Compute, cs);
            if (s) { ID3D11Buffer *o = buf(512, D3D11_BIND_UNORDERED_ACCESS); D3D11_UNORDERED_ACCESS_VIEW_DESC ud = {}; ud.Format = DXGI_FORMAT_R32_UINT; ud.ViewDimension = D3D11_UAV_DIMENSION_BUFFER; ud.Buffer.NumElements = 128; ID3D11UnorderedAccessView *u = NULL; OK(dev->CreateUnorderedAccessView(o, &ud, &u)); ctx->CSSetShader(s, NULL, 0); ctx->CSSetShaderResources(0, 2, v); ctx->CSSetUnorderedAccessViews(0, 1, &u, NULL); ctx->Dispatch(1, 1, 1); ctx->ClearState(); auto q = read(o); bool ok = true; for (UINT y = 0; y < 8; y++) for (UINT x = 0; x < 16; x++) { UINT w = p1[y * 24 + x] | p1[(8 + y / 2) * 24 + (x & ~1u)] << 8 | p1[(8 + y / 2) * 24 + (x | 1)] << 16 | 36u << 24; ok &= q[y * 16 + x] == w; } check(ok, "shader đọc lớp Y và lớp UV", q[17]); REL(u); REL(o); REL(s); }
            REL(v[0]); REL(v[1]);
        } REL(a); REL(st); REL(dy);
    }
    if (begin("cửa sổ và màn hình")) { // swapchain nhiều mẫu, ResizeBuffers, gamma, Alt+Enter, chụp màn hình, WARP
        WNDCLASSA wc = {}; wc.lpfnWndProc = DefWindowProcA; wc.lpszClassName = "d11-cua-so"; RegisterClassA(&wc); HWND h = CreateWindowA("d11-cua-so", "d11", WS_POPUP | WS_VISIBLE, 0, 0, 160, 120, NULL, NULL, NULL, NULL);
        IDXGIDevice *gd; IDXGIAdapter *ad; IDXGIFactory4 *f4 = NULL; OK(dev->QueryInterface(__uuidof(IDXGIDevice), (void **)&gd)); OK(gd->GetAdapter(&ad)); OK(ad->GetParent(__uuidof(IDXGIFactory4), (void **)&f4)); IDXGIOutput *out = NULL; IDXGIOutput1 *o1 = NULL; OK(ad->EnumOutputs(0, &out)); OK(out->QueryInterface(__uuidof(IDXGIOutput1), (void **)&o1));
        auto pump = [] { MSG m; while (PeekMessageA(&m, NULL, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageA(&m); } };
        { DXGI_SWAP_CHAIN_DESC sd = {}; sd.BufferDesc.Width = 160; sd.BufferDesc.Height = 120; sd.BufferDesc.Format = RGBA; sd.SampleDesc.Count = 4; sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT; sd.BufferCount = 1; sd.OutputWindow = h; sd.Windowed = TRUE; IDXGISwapChain *sc = NULL; OK(f4->CreateSwapChain(dev, &sd, &sc));
          if (sc) { ID3D11Texture2D *b = NULL; OK(sc->GetBuffer(0, __uuidof(ID3D11Texture2D), (void **)&b)); D3D11_TEXTURE2D_DESC d; b->GetDesc(&d); check(d.SampleDesc.Count == 4, "ảnh nền 4 mẫu", d.SampleDesc.Count, 4); ID3D11RenderTargetView *v; OK(dev->CreateRenderTargetView(b, NULL, &v)); base(v, NULL, 160, 120); float k[4] = { 0, 0, 0, 1 }; ctx->ClearRenderTargetView(v, k); set_cb(quad(-1, 1, 1, 2, 1, 0, 0, 1)); ctx->Draw(4, 0); ID3D11Texture2D *one = tex2d(160, 120, RGBA, RT); ctx->ResolveSubresource(one, 0, b, 0, RGBA); want8(one, 40, 60, 0xff0000ff, "vẽ vào ảnh nền nhiều mẫu"); OK(sc->Present(0, 0)); REL(one); REL(v); REL(b); ctx->ClearState(); REL(sc); } }
        DXGI_SWAP_CHAIN_DESC1 sd = {}; sd.Width = 160; sd.Height = 120; sd.Format = RGBA; sd.SampleDesc.Count = 1; sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT; sd.BufferCount = 2; sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD; IDXGISwapChain1 *sc = NULL; OK(f4->CreateSwapChainForHwnd(dev, h, &sd, NULL, NULL, &sc));
        IDXGISwapChain1 *no = (IDXGISwapChain1 *)1; check(FAILED(f4->CreateSwapChainForCoreWindow(dev, (IUnknown *)dev, &sd, NULL, &no)) && !no, "CreateSwapChainForCoreWindow"); no = NULL;
        HRESULT composition = f4->CreateSwapChainForComposition(dev, &sd, NULL, &no);
        check(composition == S_OK && no, "CreateSwapChainForComposition", (unsigned)composition, 0);
        REL(no);
        IDXGIAdapter1 *wa = NULL; OK(f4->EnumWarpAdapter(__uuidof(IDXGIAdapter1), (void **)&wa)); if (wa) { DXGI_ADAPTER_DESC1 d; wa->GetDesc1(&d); check(d.VendorId == 0x1414 && d.DeviceId == 0x8c && d.Flags & DXGI_ADAPTER_FLAG_SOFTWARE, "WARP khai đúng số"); ID3D11Device *wd = NULL; OK(D3D11CreateDevice(wa, D3D_DRIVER_TYPE_UNKNOWN, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &wd, NULL, NULL)); REL(wd); REL(wa); }
        IDXGIAdapter3 *a3 = NULL; OK(ad->QueryInterface(__uuidof(IDXGIAdapter3), (void **)&a3)); if (a3) { DXGI_QUERY_VIDEO_MEMORY_INFO i, j; OK(a3->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &i)); ID3D11Texture2D *big = tex2d(2048, 2048, DXGI_FORMAT_R32G32B32A32_FLOAT, RT); OK(a3->SetVideoMemoryReservation(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, 1 << 20)); OK(a3->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &j)); check(j.CurrentUsage >= i.CurrentUsage + (60u << 20), "ảnh 64 MB hiện ra trong CurrentUsage", (double)(j.CurrentUsage - i.CurrentUsage)); check(j.CurrentReservation == 1 << 20 && j.Budget > j.CurrentUsage, "SetVideoMemoryReservation"); REL(big); REL(a3); }
        if (sc) {
            auto frame = [&](float r, float g, float b) { ID3D11Texture2D *t = NULL; ID3D11RenderTargetView *v = NULL; sc->GetBuffer(0, __uuidof(ID3D11Texture2D), (void **)&t); if (!t) return; dev->CreateRenderTargetView(t, NULL, &v); float k[4] = { r, g, b, 1 }; if (v) ctx->ClearRenderTargetView(v, k); hr(sc->Present(0, 0), "Present"); REL(v); REL(t); pump(); };
            ID3D11Texture2D *b = NULL; OK(sc->GetBuffer(0, __uuidof(ID3D11Texture2D), (void **)&b)); check(sc->ResizeBuffers(0, 200, 150, DXGI_FORMAT_UNKNOWN, 0) == DXGI_ERROR_INVALID_CALL, "còn giữ ảnh nền thì ResizeBuffers từ chối"); ID3D11RenderTargetView *v; OK(dev->CreateRenderTargetView(b, NULL, &v)); REL(b); check(sc->ResizeBuffers(0, 200, 150, DXGI_FORMAT_UNKNOWN, 0) == DXGI_ERROR_INVALID_CALL, "còn giữ view cũng từ chối"); REL(v); OK(sc->ResizeBuffers(0, 160, 120, DXGI_FORMAT_UNKNOWN, 0));
            frame(1, 0, 0); IDXGIOutputDuplication *du = NULL; OK(o1->DuplicateOutput(dev, &du)); auto shot = [&](UINT must, const char *what) { if (!du) return; const DWORD t0 = GetTickCount(); again: Sleep(30); pump(); DXGI_OUTDUPL_FRAME_INFO fi; IDXGIResource *r = NULL; HRESULT e = du->AcquireNextFrame(5000, &fi, &r); if (FAILED(e)) { hr(e, what); return; } ID3D11Texture2D *t = NULL; HRESULT got = r->QueryInterface(__uuidof(ID3D11Texture2D), (void **)&t); /* đếm sau vòng thử lại, để số mục không đổi theo tốc độ máy */ if (t) { UINT v = *(UINT *)px(t, 0, 50, 50, 4); bool near_ = true; for (int k = 0; k < 24; k += 8) near_ &= abs((int)(v >> k & 255) - (int)(must >> k & 255)) <= 2; if (!near_ && GetTickCount() - t0 < 15000) { REL(t); REL(r); du->ReleaseFrame(); goto again; } want8(t, 50, 50, must, what, 0, 2); } hr(got, what); REL(t); REL(r); UINT n = 0; RECT rc[2]; OK(du->GetFrameDirtyRects(sizeof rc, rc, &n)); check(n == 16, "khung bẩn", n, 16); OK(du->ReleaseFrame()); };
            shot(0xffff0000, "chụp màn hình thấy khung đỏ"); if (du) { DXGI_OUTDUPL_FRAME_INFO fi; IDXGIResource *r = NULL; check(du->ReleaseFrame() == DXGI_ERROR_INVALID_CALL, "ReleaseFrame thừa"); HRESULT e = du->AcquireNextFrame(0, &fi, &r); if (SUCCEEDED(e)) { REL(r); du->ReleaseFrame(); e = du->AcquireNextFrame(0, &fi, &r); } check(e == DXGI_ERROR_WAIT_TIMEOUT, "không có khung mới"); }
            DXGI_GAMMA_CONTROL *gc = new DXGI_GAMMA_CONTROL; DXGI_GAMMA_CONTROL_CAPABILITIES *cap = new DXGI_GAMMA_CONTROL_CAPABILITIES; OK(out->GetGammaControlCapabilities(cap)); check(cap->NumGammaControlPoints == 1025 && cap->ControlPointPositions[1024] == 1, "khả năng gamma"); check(out->SetGammaControl(gc) == DXGI_ERROR_NOT_CURRENTLY_AVAILABLE, "gamma khi còn trong cửa sổ");
            OK(sc->SetFullscreenState(TRUE, NULL)); pump(); OK(out->GetGammaControl(gc)); check(fabs(gc->GammaCurve[512].Green - 0.5f) < 0.001f && gc->Scale.Red == 1, "gamma lúc đầu là đường thẳng"); for (int k = 0; k < 1025; k++) { float x = 1 - k / 1024.f; gc->GammaCurve[k].Red = x; gc->GammaCurve[k].Green = x * x; gc->GammaCurve[k].Blue = 0.25f; } OK(out->SetGammaControl(gc));
            frame(0.8f, 0.5f, 1); shot(0xff334040, "gamma đảo màu"); base(NULL, NULL, 8, 8); { Target t(8, 8); base(t.v, NULL, 8, 8); set_cb(full(0, 1, 0, 1)); ctx->Draw(4, 0); frame(0.8f, 0.5f, 1); ctx->Draw(4, 0); want8(t.t, 3, 3, 0xff00ff00, "trạng thái vẽ còn nguyên sau gamma"); } OK(sc->SetFullscreenState(FALSE, NULL)); pump(); frame(0.8f, 0.4f, 1); shot(0xffcc66ff, "về cửa sổ thì hết gamma"); delete gc; delete cap;
            auto key = [&](bool down) { SetForegroundWindow(h); if (down) { keybd_event(VK_MENU, 0, 0, 0); keybd_event(VK_RETURN, 0, 0, 0); } else { keybd_event(VK_RETURN, 0, KEYEVENTF_KEYUP, 0); keybd_event(VK_MENU, 0, KEYEVENTF_KEYUP, 0); } pump(); frame(0, 0, 1); }; BOOL full = FALSE;
            key(true); sc->GetFullscreenState(&full, NULL); check(full, "Alt+Enter vào toàn màn hình"); frame(0, 0, 1); sc->GetFullscreenState(&full, NULL); check(full, "giữ phím không đổi qua lại"); key(false); key(true); sc->GetFullscreenState(&full, NULL); check(!full, "Alt+Enter lần nữa thì về cửa sổ"); key(false); OK(f4->MakeWindowAssociation(h, DXGI_MWA_NO_ALT_ENTER)); key(true); sc->GetFullscreenState(&full, NULL); check(!full, "DXGI_MWA_NO_ALT_ENTER"); key(false); OK(f4->MakeWindowAssociation(NULL, 0));
            REL(du); ctx->ClearState(); REL(sc);
        }
        REL(o1); REL(out); REL(f4); REL(ad); REL(gd); DestroyWindow(h); pump();
    }
    if (only_n && begin("đo tạo shader")) { // chạy hai lần liền: lần hai lấy từ kho trên đĩa (gpu.cache)
        typedef HRESULT (WINAPI *Comp)(LPCVOID, SIZE_T, LPCSTR, const void *, void *, LPCSTR, LPCSTR, UINT, UINT, ID3DBlob **, ID3DBlob **); HMODULE dc = LoadLibraryA("d3dcompiler_47.dll"); Comp comp = dc ? (Comp)(void *)GetProcAddress(dc, "D3DCompile") : NULL; std::vector<ID3DBlob *> all;
        for (int k = 0; comp && k < 100; k++) { char src[2000]; snprintf(src, sizeof src, "Texture2D t[4]; SamplerState s; cbuffer C { float4 l[8]; float4x4 m; }; float4 main(float4 p : SV_Position, float2 u : TEXCOORD0, float3 n : NORMAL) : SV_Target { float4 c = 0; [unroll] for (int i = 0; i < 4; i++) c += t[i].Sample(s, u * %d) * l[i]; [loop] for (int j = 0; j < 8; j++) { float3 d = normalize(l[j].xyz - p.xyz); float q = saturate(dot(normalize(n), d)); c.rgb += pow(q, %d.5) * l[j].w / (1 + dot(d, d)); if (c.a > %d) break; } return mul(m, c); }", k + 1, k % 13 + 1, k + 3); ID3DBlob *b = NULL, *e = NULL; if (SUCCEEDED(comp(src, strlen(src), NULL, NULL, NULL, "main", "ps_5_0", 0, 0, &b, &e))) all.push_back(b); REL(e); }
        LARGE_INTEGER q, a, b; QueryPerformanceFrequency(&q); QueryPerformanceCounter(&a); for (auto x : all) { ID3D11PixelShader *p = NULL; hr(dev->CreatePixelShader(x->GetBufferPointer(), x->GetBufferSize(), NULL, &p), "CreatePixelShader"); REL(p); } QueryPerformanceCounter(&b); printf("%d shader, %.3f ms mỗi shader\n", (int)all.size(), (double)(b.QuadPart - a.QuadPart) * 1e3 / q.QuadPart / (all.empty() ? 1 : all.size())); for (auto x : all) x->Release();
    }
    if (only_n && begin("đo lệnh vẽ")) { // d11.exe đo: µs CPU cho mỗi lệnh vẽ, 10.000 lệnh, năm cách dùng
        Target t(16, 16); base(t.v, NULL, 16, 16); ID3D11PixelShader *ps[2] = { pf, SHADER(Pixel, ps_sample(D2D)) }, *two[2] = { SHADER(Pixel, ps_flat()), NULL }; ID3D11SamplerState *sa = sampler(D3D11_FILTER_MIN_MAG_MIP_POINT); ID3D11Texture2D *im[8]; ID3D11ShaderResourceView *sv[8]; for (int k = 0; k < 8; k++) { UINT px[16]; for (auto &x : px) x = 0xff000000u | (UINT)k << 4; D3D11_SUBRESOURCE_DATA i = { px, 16, 0 }; im[k] = tex2d(4, 4, RGBA, SRV, 1, 1, 1, 0, &i); OK(dev->CreateShaderResourceView(im[k], NULL, &sv[k])); }
        ID3D11Buffer *dy = buf(sizeof(Cb), D3D11_BIND_CONSTANT_BUFFER, NULL, 0, 0, D3D11_USAGE_DYNAMIC, D3D11_CPU_ACCESS_WRITE); Cb v = quad(-1, 1, 0.01f, 0.01f, 1, 0, 0, 1); set_cb(v); D3D11_VIEWPORT vp = { 0, 0, 16, 16, 0, 1 }; LARGE_INTEGER q, a, b; QueryPerformanceFrequency(&q); static const char *const name[5] = { "không đổi gì", "đặt lại y cũ", "đổi cbuffer", "đổi SRV", "đổi shader" };
        for (int kind = 0; kind < 5; kind++) {
            double best = 1e9; for (int round = 0; round < 5; round++) {
                base(t.v, NULL, 16, 16); ctx->PSSetSamplers(0, 1, &sa); ctx->PSSetShaderResources(0, 1, &sv[0]); ctx->PSSetShader(kind == 3 ? ps[1] : pf, NULL, 0); ctx->Draw(4, 0); ctx->Flush(); { ID3D11Query *e; D3D11_QUERY_DESC qd = { D3D11_QUERY_EVENT, 0 }; dev->CreateQuery(&qd, &e); ctx->End(e); while (ctx->GetData(e, NULL, 0, 0) != S_OK) Sleep(0); e->Release(); }
                QueryPerformanceCounter(&a);
                for (int k = 0; k < 10000; k++) {
                    if (kind == 1) { ctx->OMSetRenderTargets(1, &t.v, NULL); ctx->RSSetViewports(1, &vp); ctx->VSSetShader(vq, NULL, 0); ctx->PSSetShader(pf, NULL, 0); ctx->VSSetConstantBuffers(0, 1, &cb); ctx->PSSetConstantBuffers(0, 1, &cb); ctx->PSSetSamplers(0, 1, &sa); ctx->PSSetShaderResources(0, 1, &sv[0]); ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP); ctx->OMSetBlendState(NULL, NULL, ~0u); ctx->OMSetDepthStencilState(NULL, 0); ctx->RSSetState(NULL); }
                    else if (kind == 2) { D3D11_MAPPED_SUBRESOURCE m; if (SUCCEEDED(ctx->Map(dy, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) { v.color[0] = (float)k; memcpy(m.pData, &v, sizeof v); ctx->Unmap(dy, 0); } if (!k) { ctx->VSSetConstantBuffers(0, 1, &dy); ctx->PSSetConstantBuffers(0, 1, &dy); } }
                    else if (kind == 3) ctx->PSSetShaderResources(0, 1, &sv[k & 7]); else if (kind == 4) ctx->PSSetShader(k & 1 ? two[0] : pf, NULL, 0);
                    ctx->Draw(4, 0);
                }
                QueryPerformanceCounter(&b); double us = (double)(b.QuadPart - a.QuadPart) * 1e6 / q.QuadPart / 10000; if (us < best) best = us;
            }
            printf("%-14s %.3f µs mỗi lệnh vẽ\n", name[kind], best); fflush(stdout);
        }
        REL(dy); for (int k = 0; k < 8; k++) { REL(sv[k]); REL(im[k]); } REL(sa); REL(ps[1]); REL(two[0]);
    }
    if (begin("dọn")) { ctx->ClearState(); ctx->Flush(); REL(vq); REL(pf); REL(cb); ULONG n = ctx->Release(); ctx = NULL; check(n == 0, "ngữ cảnh hết lượt giữ", n, 0); n = dev->Release(); check(n == 0, "thiết bị hết lượt giữ", n, 0); }
    printf("%s: %d đạt, %d sai\n", bad ? "SAI" : "đạt", good, bad); fflush(stdout); return bad ? 1 : 0;
}
