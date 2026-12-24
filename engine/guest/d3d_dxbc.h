// Ghép shader DXBC mức 5.0 bằng tay, dùng chung cho d3d11cube.cpp và d3d12cube.cpp: ở đây không có trình dịch HLSL.
// Định dạng: d3d11tokenizedprogramformat.hpp của Windows SDK. 16 byte tổng kiểm để trống, DXVK và VKD3D không xem; Windows thật sẽ từ chối.
#pragma once
#include <windows.h>
#include <string.h>
#include <initializer_list>
#include <vector>

typedef std::vector<UINT> Code;
struct Sig { const char *name; UINT index, sysval, type, reg; BYTE mask, used; }; // type: 1 uint, 3 float
enum { X = 1, Y = 2, Z = 4, W = 8, XY = 3, XYZ = 7, XYZW = 15 };
enum { TEMP = 0, VREG = 1, OUTPUT = 2, SAMPLER = 6, RESOURCE = 7, CB = 8, UAV = 30, THREAD_ID = 32 };
enum { MOV = 54, MUL = 56, MAD = 50, ADD = 0, DP3 = 16, RSQ = 68, RET = 62, SAMPLE = 69, UTOF = 86, IADD = 30, STORE_UAV_TYPED = 164, AND = 1, XOR = 87, SAT = 1 << 13 };
static UINT swz(int a, int b, int c, int d) { return (UINT)(a | b << 2 | c << 4 | d << 6); }
#define ALL swz(0, 1, 2, 3)
struct Op { UINT w[8]; int n; };
static Op dst(UINT type, UINT reg, UINT mask) { return Op{ { 2 | mask << 4 | type << 12 | 1u << 20, reg }, 2 }; }
static Op srcr(UINT type, UINT reg, UINT s) { return Op{ { 2 | 1 << 2 | s << 4 | type << 12 | 1u << 20, reg }, 2 }; }
[[maybe_unused]] static Op cbuf(UINT slot, UINT reg, UINT s) { return Op{ { 2 | 1 << 2 | s << 4 | CB << 12 | 2u << 20, slot, reg }, 3 }; }
static UINT bits(float f) { UINT u; memcpy(&u, &f, 4); return u; }
[[maybe_unused]] static Op imm(float a, float b, float c, float d) { return Op{ { 2 | 4 << 12, bits(a), bits(b), bits(c), bits(d) }, 5 }; }
[[maybe_unused]] static Op immu(UINT a, UINT b, UINT c, UINT d) { return Op{ { 2 | 4 << 12, a, b, c, d }, 5 }; }
[[maybe_unused]] static Op samp(UINT reg) { return Op{ { SAMPLER << 12 | 1u << 20, reg }, 2 }; }
[[maybe_unused]] static Op tid(UINT s) { return Op{ { 2 | 1 << 2 | s << 4 | THREAD_ID << 12 }, 1 }; } // vThreadID không có số thứ tự
static void op(Code &c, UINT code, std::initializer_list<Op> list, std::initializer_list<UINT> tail = {}) {
    size_t at = c.size(); c.push_back(code);
    for (const Op &o : list) c.insert(c.end(), o.w, o.w + o.n);
    c.insert(c.end(), tail);
    c[at] |= (UINT)(c.size() - at) << 24;
}
static std::vector<BYTE> dxbc(UINT kind, const std::vector<Sig> &in, const std::vector<Sig> &out, const Code &body) {
    auto put = [](std::vector<BYTE> &b, UINT v) { for (int k = 0; k < 4; k++) b.push_back((BYTE)(v >> 8 * k)); };
    auto sig = [&](const std::vector<Sig> &s) {
        std::vector<BYTE> b, names; put(b, (UINT)s.size()); put(b, 8);
        for (const Sig &e : s) {
            put(b, (UINT)(8 + 24 * s.size() + names.size())); put(b, e.index); put(b, e.sysval); put(b, e.type); put(b, e.reg); put(b, e.mask | e.used << 8);
            names.insert(names.end(), e.name, e.name + strlen(e.name) + 1);
        }
        while (names.size() % 4) names.push_back(0xab);
        b.insert(b.end(), names.begin(), names.end());
        return b;
    };
    std::vector<BYTE> code; put(code, kind << 16 | 0x50); put(code, (UINT)body.size() + 2);
    for (UINT v : body) put(code, v);
    struct { const char *tag; std::vector<BYTE> data; } part[3] = { { "ISGN", sig(in) }, { "OSGN", sig(out) }, { "SHEX", code } };
    std::vector<BYTE> f; UINT total = 32 + 12; for (auto &p : part) total += 8 + (UINT)p.data.size();
    f.insert(f.end(), { 'D', 'X', 'B', 'C' }); f.insert(f.end(), 16, 0); put(f, 1); put(f, total); put(f, 3); // 16 byte tổng kiểm để trống: DXVK không xem
    UINT at = 32 + 12; for (auto &p : part) { put(f, at); at += 8 + (UINT)p.data.size(); }
    for (auto &p : part) { f.insert(f.end(), p.tag, p.tag + 4); put(f, (UINT)p.data.size()); f.insert(f.end(), p.data.begin(), p.data.end()); }
    return f;
}
[[maybe_unused]] static std::vector<BYTE> cube_vs() { // o0 = mvp * v0; o1 = turn * v1; o2 = v2
    Code c;
    op(c, 106 | 1 << 11, {});                                                   // dcl_globalFlags refactoringAllowed
    op(c, 89, { cbuf(0, 8, ALL) });                                             // dcl_constantbuffer cb0[8]
    op(c, 95, { dst(VREG, 0, XYZ) }); op(c, 95, { dst(VREG, 1, XYZ) }); op(c, 95, { dst(VREG, 2, XY) });
    op(c, 103, { dst(OUTPUT, 0, XYZW) }, { 1 }); op(c, 101, { dst(OUTPUT, 1, XYZ) }); op(c, 101, { dst(OUTPUT, 2, XY) });
    op(c, 104, {}, { 1 });                                                      // dcl_temps 1
    op(c, MUL, { dst(TEMP, 0, XYZW), srcr(VREG, 0, swz(1, 1, 1, 1)), cbuf(0, 1, ALL) });
    op(c, MAD, { dst(TEMP, 0, XYZW), srcr(VREG, 0, swz(0, 0, 0, 0)), cbuf(0, 0, ALL), srcr(TEMP, 0, ALL) });
    op(c, MAD, { dst(TEMP, 0, XYZW), srcr(VREG, 0, swz(2, 2, 2, 2)), cbuf(0, 2, ALL), srcr(TEMP, 0, ALL) });
    op(c, ADD, { dst(OUTPUT, 0, XYZW), srcr(TEMP, 0, ALL), cbuf(0, 3, ALL) });
    op(c, MUL, { dst(TEMP, 0, XYZ), srcr(VREG, 1, swz(1, 1, 1, 1)), cbuf(0, 5, ALL) });
    op(c, MAD, { dst(TEMP, 0, XYZ), srcr(VREG, 1, swz(0, 0, 0, 0)), cbuf(0, 4, ALL), srcr(TEMP, 0, ALL) });
    op(c, MAD, { dst(OUTPUT, 1, XYZ), srcr(VREG, 1, swz(2, 2, 2, 2)), cbuf(0, 6, ALL), srcr(TEMP, 0, ALL) });
    op(c, MOV, { dst(OUTPUT, 2, XY), srcr(VREG, 2, ALL) });
    op(c, RET, {});
    return dxbc(1, { { "POSITION", 0, 0, 3, 0, XYZ, XYZ }, { "NORMAL", 0, 0, 3, 1, XYZ, XYZ }, { "TEXCOORD", 0, 0, 3, 2, XY, XY } },
        { { "SV_Position", 0, 1, 3, 0, XYZW, 0 }, { "NORMAL", 0, 0, 3, 1, XYZ, 8 }, { "TEXCOORD", 0, 0, 3, 2, XY, 12 } }, c);
}
[[maybe_unused]] static std::vector<BYTE> cube_ps() { // màu = texture * (0.3 + 0.8 * max(0, n . l))
    Code c;
    op(c, 106 | 1 << 11, {});
    op(c, 90, { samp(0) });                                                     // dcl_sampler s0, mode_default
    op(c, 88 | 3 << 11, { Op{ { RESOURCE << 12 | 1u << 20, 0 }, 2 } }, { 0x5555 }); // dcl_resource_texture2d (float x4) t0
    op(c, 98 | 2 << 11, { dst(VREG, 1, XYZ) }); op(c, 98 | 2 << 11, { dst(VREG, 2, XY) }); // dcl_input_ps linear
    op(c, 101, { dst(OUTPUT, 0, XYZW) }); op(c, 104, {}, { 2 });
    op(c, SAMPLE, { dst(TEMP, 0, XYZW), srcr(VREG, 2, swz(0, 1, 0, 0)), srcr(RESOURCE, 0, ALL), samp(0) });
    op(c, DP3, { dst(TEMP, 1, X), srcr(VREG, 1, ALL), srcr(VREG, 1, ALL) });
    op(c, RSQ, { dst(TEMP, 1, X), srcr(TEMP, 1, 0) });
    op(c, MUL, { dst(TEMP, 1, XYZ), srcr(TEMP, 1, 0), srcr(VREG, 1, ALL) });
    op(c, DP3 | SAT, { dst(TEMP, 1, X), srcr(TEMP, 1, ALL), imm(0.37f, 0.74f, -0.56f, 0) });
    op(c, MAD, { dst(TEMP, 1, X), srcr(TEMP, 1, 0), imm(0.8f, 0.8f, 0.8f, 0.8f), imm(0.3f, 0.3f, 0.3f, 0.3f) });
    op(c, MUL, { dst(OUTPUT, 0, XYZ), srcr(TEMP, 0, ALL), srcr(TEMP, 1, 0) });
    op(c, MOV, { dst(OUTPUT, 0, W), imm(1, 1, 1, 1) });
    op(c, RET, {});
    return dxbc(0, { { "SV_Position", 0, 1, 3, 0, XYZW, 0 }, { "NORMAL", 0, 0, 3, 1, XYZ, XYZ }, { "TEXCOORD", 0, 0, 3, 2, XY, XY } }, { { "SV_Target", 0, 0, 3, 0, XYZW, 0 } }, c);
}
