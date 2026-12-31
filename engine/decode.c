// Đọc lệnh x86-64, chế độ 64 bit: SSE tới SSE4.2, AVX, AVX2, FMA, F16C, BMI, ADX, AES, SHA, MMX. Không có AVX-512 (CPUID cũng không khai).
#include "vg.h"

// Một số bài thử GPU liên kết riêng bộ giải mã, không có interp.c.
extern bool cpu_avx __attribute__((weak));
extern unsigned vg_cpu_disable __attribute__((weak));

#define X(n) #n,
const char *const op_name[] = { OPS(X) };
#undef X

// Dạng toán hạng của lệnh SSE. Chữ đầu là đích, chữ sau là nguồn; E là chỗ có thể nằm ở bộ nhớ.
enum { F_XE = 1, F_EX, F_XG, F_GX, F_MX, F_I = 16, F_M = 32, F_R = 64 }; // F_I: có byte hằng số. F_M, F_R: chỉ bộ nhớ, chỉ thanh ghi
enum { NP = 1, P66 = 2, PF3 = 4, PF2 = 8 };
// Dạng VEX của mỗi dòng. Mặc định: ba toán hạng, cả 128 lẫn 256 bit, cỡ bộ nhớ gấp đôi khi 256 bit.
enum { VU = 1, VN = 2, V1 = 4, VS = 8, VF = 16, VR = 32, W0 = 64, W1 = 128, V2 = 256, VG = 512, VW = 1024 };
// VU: vvvv phải bỏ trống. VN: không có dạng VEX. V1, V2: chỉ 128, chỉ 256. VS: vô hướng, bit L bị bỏ qua. VF: cỡ bộ nhớ không đổi theo L.
// VR: chỉ khi cả hai là thanh ghi mới dùng vvvv. W0, W1: bit W phải đúng. VG: size theo W. VW: W = 1 là lệnh kế trong bảng tên.
typedef struct { u8 map, pfx, opc; u16 op; u8 form, msize; u16 vx; } Row;
static const Row rows[] = {
    {1,NP|P66,0x10,O_V_MOV,F_XE,16,VU},{1,PF3,0x10,O_V_MOVSS,F_XE,4,VS|VR},{1,PF2,0x10,O_V_MOVSD,F_XE,8,VS|VR},
    {1,NP|P66,0x11,O_V_MOV,F_EX,16,VU},{1,PF3,0x11,O_V_MOVSS,F_EX,4,VS|VR},{1,PF2,0x11,O_V_MOVSD,F_EX,8,VS|VR},
    {1,NP,0x12,O_V_LOADL,F_XE,8,V1},{1,P66,0x12,O_V_LOADL,F_XE|F_M,8,V1},{1,PF3,0x12,O_V_MOVSLDUP,F_XE,16,VU},{1,PF2,0x12,O_V_MOVDDUP,F_XE,8,VU},{1,NP|P66,0x13,O_V_STOREL,F_EX|F_M,8,V1|VU},
    {1,NP,0x14,O_V_UNPCKLPS,F_XE,16,0},{1,P66,0x14,O_V_UNPCKLQ,F_XE,16,0},{1,NP,0x15,O_V_UNPCKHPS,F_XE,16,0},{1,P66,0x15,O_V_UNPCKHQ,F_XE,16,0},
    {1,NP,0x16,O_V_LOADH,F_XE,8,V1},{1,P66,0x16,O_V_LOADH,F_XE|F_M,8,V1},{1,PF3,0x16,O_V_MOVSHDUP,F_XE,16,VU},{1,NP|P66,0x17,O_V_STOREH,F_EX|F_M,8,V1|VU},
    {1,NP|P66,0x28,O_V_MOV,F_XE,16,VU},{1,NP|P66,0x29,O_V_MOV,F_EX,16,VU},{1,PF3,0x2a,O_V_SI2SS,F_XG,0,VS},{1,PF2,0x2a,O_V_SI2SD,F_XG,0,VS},{1,NP|P66,0x2b,O_V_MOV,F_EX|F_M,16,VU},
    {1,PF3,0x2c,O_V_TSS2SI,F_GX,4,VS|VU},{1,PF2,0x2c,O_V_TSD2SI,F_GX,8,VS|VU},{1,PF3,0x2d,O_V_SS2SI,F_GX,4,VS|VU},{1,PF2,0x2d,O_V_SD2SI,F_GX,8,VS|VU},
    {1,NP,0x2e,O_V_COMISS,F_XE,4,VS|VU},{1,P66,0x2e,O_V_COMISD,F_XE,8,VS|VU},{1,NP,0x2f,O_V_COMISS,F_XE,4,VS|VU},{1,P66,0x2f,O_V_COMISD,F_XE,8,VS|VU},
    {1,NP,0x50,O_V_MOVMSKPS,F_GX|F_R,16,VU},{1,P66,0x50,O_V_MOVMSKPD,F_GX|F_R,16,VU},
    {1,NP,0x51,O_V_SQRTPS,F_XE,16,VU},{1,P66,0x51,O_V_SQRTPD,F_XE,16,VU},{1,PF3,0x51,O_V_SQRTSS,F_XE,4,VS},{1,PF2,0x51,O_V_SQRTSD,F_XE,8,VS},
    {1,NP,0x52,O_V_RSQRTPS,F_XE,16,VU},{1,PF3,0x52,O_V_RSQRTSS,F_XE,4,VS},{1,NP,0x53,O_V_RCPPS,F_XE,16,VU},{1,PF3,0x53,O_V_RCPSS,F_XE,4,VS},
    {1,NP|P66,0x54,O_V_AND,F_XE,16,0},{1,NP|P66,0x55,O_V_ANDN,F_XE,16,0},{1,NP|P66,0x56,O_V_OR,F_XE,16,0},{1,NP|P66,0x57,O_V_XOR,F_XE,16,0},
#define FP4(o, n) {1,NP,o,O_V_##n##PS,F_XE,16,0},{1,P66,o,O_V_##n##PD,F_XE,16,0},{1,PF3,o,O_V_##n##SS,F_XE,4,VS},{1,PF2,o,O_V_##n##SD,F_XE,8,VS}
    FP4(0x58,ADD),FP4(0x59,MUL),FP4(0x5c,SUB),FP4(0x5d,MIN),FP4(0x5e,DIV),FP4(0x5f,MAX),
    {1,NP,0x5a,O_V_PS2PD,F_XE,8,VU},{1,P66,0x5a,O_V_PD2PS,F_XE,16,VU},{1,PF3,0x5a,O_V_SS2SD,F_XE,4,VS},{1,PF2,0x5a,O_V_SD2SS,F_XE,8,VS},
    {1,NP,0x5b,O_V_DQ2PS,F_XE,16,VU},{1,P66,0x5b,O_V_PS2DQ,F_XE,16,VU},{1,PF3,0x5b,O_V_TPS2DQ,F_XE,16,VU},
#define P(o, n) {1,P66,o,O_V_##n,F_XE,16,0}
#define PC(o, n) {1,P66,o,O_V_##n,F_XE,16,VF}
    P(0x60,PUNPCKLBW),P(0x61,PUNPCKLWD),P(0x62,UNPCKLPS),P(0x63,PACKSSWB),P(0x64,PCMPGTB),P(0x65,PCMPGTW),P(0x66,PCMPGTD),P(0x67,PACKUSWB),
    P(0x68,PUNPCKHBW),P(0x69,PUNPCKHWD),P(0x6a,UNPCKHPS),P(0x6b,PACKSSDW),P(0x6c,UNPCKLQ),P(0x6d,UNPCKHQ),
    {1,P66,0x6e,O_V_MOVD,F_XG,0,V1|VU|VG},{1,P66|PF3,0x6f,O_V_MOV,F_XE,16,VU},
    {1,P66,0x70,O_V_PSHUFD,F_XE|F_I,16,VU},{1,PF3,0x70,O_V_PSHUFHW,F_XE|F_I,16,VU},{1,PF2,0x70,O_V_PSHUFLW,F_XE|F_I,16,VU},
    P(0x74,PCMPEQB),P(0x75,PCMPEQW),P(0x76,PCMPEQD),{1,P66,0x7c,O_V_HADDPD,F_XE,16,0},{1,PF2,0x7c,O_V_HADDPS,F_XE,16,0},{1,P66,0x7d,O_V_HSUBPD,F_XE,16,0},{1,PF2,0x7d,O_V_HSUBPS,F_XE,16,0},
    {1,P66,0x7e,O_V_MOVD,F_MX,0,V1|VU|VG},{1,PF3,0x7e,O_V_MOVQ,F_XE,8,V1|VU},{1,P66|PF3,0x7f,O_V_MOV,F_EX,16,VU},
    {1,NP,0xc2,O_V_CMPPS,F_XE|F_I,16,0},{1,P66,0xc2,O_V_CMPPD,F_XE|F_I,16,0},{1,PF3,0xc2,O_V_CMPSS,F_XE|F_I,4,VS},{1,PF2,0xc2,O_V_CMPSD,F_XE|F_I,8,VS},
    {1,P66,0xc4,O_V_PINSRW,F_XG|F_I,2,V1|VG},{1,P66,0xc5,O_V_PEXTRW,F_GX|F_I|F_R,16,V1|VU|VG},{1,NP,0xc6,O_V_SHUFPS,F_XE|F_I,16,0},{1,P66,0xc6,O_V_SHUFPD,F_XE|F_I,16,0},
    {1,P66,0xd0,O_V_ADDSUBPD,F_XE,16,0},{1,PF2,0xd0,O_V_ADDSUBPS,F_XE,16,0},PC(0xd1,PSRLW),PC(0xd2,PSRLD),PC(0xd3,PSRLQ),P(0xd4,PADDQ),P(0xd5,PMULLW),{1,P66,0xd6,O_V_MOVQ,F_EX,8,V1|VU},{1,P66,0xd7,O_V_PMOVMSKB,F_GX|F_R,16,VU},
    P(0xd8,PSUBUSB),P(0xd9,PSUBUSW),P(0xda,PMINUB),P(0xdb,AND),P(0xdc,PADDUSB),P(0xdd,PADDUSW),P(0xde,PMAXUB),P(0xdf,ANDN),
    P(0xe0,PAVGB),PC(0xe1,PSRAW),PC(0xe2,PSRAD),P(0xe3,PAVGW),P(0xe4,PMULHUW),P(0xe5,PMULHW),{1,P66,0xe6,O_V_TPD2DQ,F_XE,16,VU},{1,PF3,0xe6,O_V_DQ2PD,F_XE,8,VU},{1,PF2,0xe6,O_V_PD2DQ,F_XE,16,VU},{1,P66,0xe7,O_V_MOV,F_EX|F_M,16,VU},
    P(0xe8,PSUBSB),P(0xe9,PSUBSW),P(0xea,PMINSW),P(0xeb,OR),P(0xec,PADDSB),P(0xed,PADDSW),P(0xee,PMAXSW),P(0xef,XOR),
    {1,PF2,0xf0,O_V_MOV,F_XE|F_M,16,VU},PC(0xf1,PSLLW),PC(0xf2,PSLLD),PC(0xf3,PSLLQ),P(0xf4,PMULUDQ),P(0xf5,PMADDWD),P(0xf6,PSADBW),{1,P66,0xf7,O_V_MASKMOV,F_XE|F_R,16,V1|VU},
    P(0xf8,PSUBB),P(0xf9,PSUBW),P(0xfa,PSUBD),P(0xfb,PSUBQ),P(0xfc,PADDB),P(0xfd,PADDW),P(0xfe,PADDD),
#define Q(o, n, m, v) {2,P66,o,O_V_##n,F_XE,m,v}
    Q(0x00,PSHUFB,16,0),Q(0x01,PHADDW,16,0),Q(0x02,PHADDD,16,0),Q(0x03,PHADDSW,16,0),Q(0x04,PMADDUBSW,16,0),Q(0x05,PHSUBW,16,0),Q(0x06,PHSUBD,16,0),Q(0x07,PHSUBSW,16,0),Q(0x08,PSIGNB,16,0),Q(0x09,PSIGNW,16,0),Q(0x0a,PSIGND,16,0),Q(0x0b,PMULHRSW,16,0),
    Q(0x10,PBLENDVB,16,VN),Q(0x14,BLENDVPS,16,VN),Q(0x15,BLENDVPD,16,VN),Q(0x17,PTEST,16,VU),Q(0x1c,PABSB,16,VU),Q(0x1d,PABSW,16,VU),Q(0x1e,PABSD,16,VU),
    Q(0x20,PMOVSXBW,8,VU),Q(0x21,PMOVSXBD,4,VU),Q(0x22,PMOVSXBQ,2,VU),Q(0x23,PMOVSXWD,8,VU),Q(0x24,PMOVSXWQ,4,VU),Q(0x25,PMOVSXDQ,8,VU),Q(0x28,PMULDQ,16,0),Q(0x29,PCMPEQQ,16,0),{2,P66,0x2a,O_V_MOV,F_XE|F_M,16,VU},Q(0x2b,PACKUSDW,16,0),
    Q(0x30,PMOVZXBW,8,VU),Q(0x31,PMOVZXBD,4,VU),Q(0x32,PMOVZXBQ,2,VU),Q(0x33,PMOVZXWD,8,VU),Q(0x34,PMOVZXWQ,4,VU),Q(0x35,PMOVZXDQ,8,VU),Q(0x37,PCMPGTQ,16,0),
    Q(0x38,PMINSB,16,0),Q(0x39,PMINSD,16,0),Q(0x3a,PMINUW,16,0),Q(0x3b,PMINUD,16,0),Q(0x3c,PMAXSB,16,0),Q(0x3d,PMAXSD,16,0),Q(0x3e,PMAXUW,16,0),Q(0x3f,PMAXUD,16,0),Q(0x40,PMULLD,16,0),Q(0x41,PHMINPOSUW,16,VU|V1),
    Q(0xdb,AESIMC,16,VU|V1),Q(0xdc,AESENC,16,0),Q(0xdd,AESENCLAST,16,0),Q(0xde,AESDEC,16,0),Q(0xdf,AESDECLAST,16,0),
#define H(o, n) {2,NP,o,O_V_##n,F_XE,16,VN}
    H(0xc8,SHA1NEXTE),H(0xc9,SHA1MSG1),H(0xca,SHA1MSG2),H(0xcb,SHA256RNDS2),H(0xcc,SHA256MSG1),H(0xcd,SHA256MSG2),{3,NP,0xcc,O_V_SHA1RNDS4,F_XE|F_I,16,VN},
#define T(o, n, f, m, v) {3,P66,o,O_V_##n,f|F_I,m,v}
    T(0x08,ROUNDPS,F_XE,16,VU),T(0x09,ROUNDPD,F_XE,16,VU),T(0x0a,ROUNDSS,F_XE,4,VS),T(0x0b,ROUNDSD,F_XE,8,VS),T(0x0c,BLENDPS,F_XE,16,0),T(0x0d,BLENDPD,F_XE,16,0),T(0x0e,PBLENDW,F_XE,16,0),T(0x0f,PALIGNR,F_XE,16,0),
    T(0x14,PEXTRB,F_MX,1,V1|VU|VG),T(0x15,PEXTRW,F_MX,2,V1|VU|VG),T(0x16,PEXTRD,F_MX,0,V1|VU|VG),T(0x17,EXTRACTPS,F_MX,4,V1|VU|VG),T(0x20,PINSRB,F_XG,1,V1|VG),T(0x21,INSERTPS,F_XE,4,V1),T(0x22,PINSRD,F_XG,0,V1|VG),T(0x40,DPPS,F_XE,16,0),T(0x41,DPPD,F_XE,16,V1),T(0x42,MPSADBW,F_XE,16,0),
    T(0x44,PCLMULQDQ,F_XE,16,0),T(0x60,PCMPESTRM,F_XE,16,V1|VU|VG),T(0x61,PCMPESTRI,F_XE,16,V1|VU|VG),T(0x62,PCMPISTRM,F_XE,16,V1|VU),T(0x63,PCMPISTRI,F_XE,16,V1|VU),T(0xdf,AESKEYGEN,F_XE,16,V1|VU),
};
static const Row vex_rows[] = { // chỉ có ở dạng VEX
    Q(0x0c,PERMILPS,16,W0),Q(0x0d,PERMILPD,16,W0),Q(0x0e,TESTPS,16,VU|W0),Q(0x0f,TESTPD,16,VU|W0),Q(0x13,CVTPH2PS,8,VU|W0),Q(0x16,PERMD,16,V2|W0),Q(0x36,PERMD,16,V2|W0),
    Q(0x18,BROADCASTD,4,VU|VF|W0),Q(0x19,BROADCASTQ,8,VU|VF|W0|V2),{2,P66,0x1a,O_V_BROADCASTF128,F_XE|F_M,16,VU|VF|W0|V2},{2,P66,0x5a,O_V_BROADCASTF128,F_XE|F_M,16,VU|VF|W0|V2},
    Q(0x58,BROADCASTD,4,VU|VF|W0),Q(0x59,BROADCASTQ,8,VU|VF|W0),Q(0x78,BROADCASTB,1,VU|VF|W0),Q(0x79,BROADCASTW,2,VU|VF|W0),
    {2,P66,0x2c,O_V_MASKMOVD,F_XE|F_M,16,W0},{2,P66,0x2d,O_V_MASKMOVQ,F_XE|F_M,16,W0},{2,P66,0x2e,O_V_MASKMOVD,F_EX|F_M,16,W0},{2,P66,0x2f,O_V_MASKMOVQ,F_EX|F_M,16,W0},
    {2,P66,0x8c,O_V_MASKMOVD,F_XE|F_M,16,VW},{2,P66,0x8e,O_V_MASKMOVD,F_EX|F_M,16,VW},Q(0x45,SRLVD,16,VW),Q(0x46,SRAVD,16,W0),Q(0x47,SLLVD,16,VW),
    T(0x00,PERMQ,F_XE,16,VU|V2|W1),T(0x01,PERMQ,F_XE,16,VU|V2|W1),T(0x02,BLENDPS,F_XE,16,W0),T(0x04,PERMILPS,F_XE,16,VU|W0),T(0x05,PERMILPD,F_XE,16,VU|W0),T(0x06,PERM2F128,F_XE,16,V2|W0),T(0x46,PERM2F128,F_XE,16,V2|W0),
    T(0x18,INSERTF128,F_XE,16,V2|W0|VF),T(0x38,INSERTF128,F_XE,16,V2|W0|VF),T(0x19,EXTRACTF128,F_EX,16,VU|V2|W0|VF),T(0x39,EXTRACTF128,F_EX,16,VU|V2|W0|VF),T(0x1d,CVTPS2PH,F_EX,8,VU|W0),
    T(0x4a,BLENDVPS,F_XE,16,W0),T(0x4b,BLENDVPD,F_XE,16,W0),T(0x4c,PBLENDVB,F_XE,16,W0),
};
static u16 lookup[3][4][256], vex_lookup[3][4][256]; // chỉ số + 1 trong rows và vex_rows
u64 stub_low, stub_high = ~0ull, wow_stub_low, wow_stub_high;
extern bool wow_door_at(u64 rip) __attribute__((weak)); // nt_wow.c: cửa API 32 bit nằm trong ảnh DLL tích hợp
bool wow_on;

void decode_init(void) {
    for (size_t k = 0; k < sizeof(rows) / sizeof(*rows); k++)
        for (int p = 0; p < 4; p++) if (rows[k].pfx >> p & 1) lookup[rows[k].map - 1][p][rows[k].opc] = k + 1;
    for (size_t k = 0; k < sizeof(vex_rows) / sizeof(*vex_rows); k++) vex_lookup[vex_rows[k].map - 1][1][vex_rows[k].opc] = k + 1; // mọi dòng đều có tiền tố 66
}

typedef struct { const u8 *p; u64 rip; Insn *i; int rex, o16, mod, reg, rm; const u8 *start; int vex, L, vv, sib; bool m32; int st; } D; // vex, L, vv: các trường của tiền tố VEX
static u64 take(D *d, int n) { u64 v = 0; memcpy(&v, d->p, n); d->p += n; return v; }
static i64 takes(D *d, int n) { u64 v = take(d, n); int s = 64 - 8 * n; return (i64)(v << s) >> s; }

// ModRM. Trả về số byte hằng số còn đứng sau, vì địa chỉ RIP tính từ cuối lệnh.
static void modrm16(D *d) { // địa chỉ 16 bit: BX, BP cộng SI, DI
    static const u8 b[8] = { RBX, RBX, RBP, RBP, RSI, RDI, RBP, RBX }, x[8] = { RSI, RDI, RSI, RDI, NOREG, NOREG, NOREG, NOREG };
    Insn *i = d->i;
    i->base = b[d->rm]; i->index = x[d->rm];
    if (d->rm == 6 && !d->mod) { i->base = NOREG; i->disp = take(d, 2); return; }
    if (d->mod == 1) i->disp = takes(d, 1);
    if (d->mod == 2) i->disp = takes(d, 2);
}
static void modrm(D *d, int tail) {
    Insn *i = d->i;
    u8 m = take(d, 1);
    i->modrm = m;
    d->mod = m >> 6; d->reg = (m >> 3 & 7) | (d->rex & 4) << 1; d->rm = m & 7;
    if (d->mod == 3) { d->rm |= (d->rex & 1) << 3; return; }
    if (i->a32 == 2) { modrm16(d); return; }
    if (d->rm == 4) {
        u8 s = take(d, 1);
        d->sib = s;
        int idx = (s >> 3 & 7) | (d->rex & 2) << 2;
        i->index = idx == 4 ? NOREG : idx;
        i->scale = s >> 6;
        i->base = (s & 7) == 5 && !d->mod ? NOREG : (s & 7) | (d->rex & 1) << 3;
        if ((s & 7) == 5 && !d->mod) i->disp = takes(d, 4);
    } else if (d->rm == 5 && !d->mod) {
        i->disp = takes(d, 4);
        if (!d->m32) i->disp += d->rip + (d->p - d->start) + tail;
        return;
    } else i->base = d->rm | (d->rex & 1) << 3;
    if (d->mod == 1) i->disp = takes(d, 1);
    if (d->mod == 2) i->disp = takes(d, 4);
}
static void set_g(D *d, u8 *k, u8 *r, int reg, int size) { // thanh ghi thường; không có REX thì 4..7 cỡ byte là AH..BH
    if (size == 1 && !d->rex && reg >= 4) { *k = K_H; *r = reg - 4; } else { *k = K_R; *r = reg; }
}
static void dst_e(D *d, int size) { if (d->mod == 3) set_g(d, &d->i->dk, &d->i->d, d->rm, size); else d->i->dk = K_M, d->i->msize = size; }
static void src_e(D *d, int size) { if (d->mod == 3) set_g(d, &d->i->sk, &d->i->s, d->rm, size); else d->i->sk = K_M, d->i->msize = size; }
static void dst_g(D *d, int size) { set_g(d, &d->i->dk, &d->i->d, d->reg, size); }
static void src_g(D *d, int size) { set_g(d, &d->i->sk, &d->i->s, d->reg, size); }

static bool shift_imm(D *d, u8 opc) { // 66 0F 71..73: dịch bit với hằng số
    static const u16 t[3][8] = { {0,0,O_V_PSRLW,0,O_V_PSRAW,0,O_V_PSLLW,0}, {0,0,O_V_PSRLD,0,O_V_PSRAD,0,O_V_PSLLD,0}, {0,0,O_V_PSRLQ,O_V_PSRLDQ,0,0,O_V_PSLLQ,O_V_PSLLDQ} };
    Insn *i = d->i;
    modrm(d, 1);
    i->op = t[opc - 0x71][d->reg & 7];
    i->dk = K_X; i->d = d->rm; i->sk = K_I; i->imm = take(d, 1);
    if (d->vex) { i->v = d->rm; i->d = d->vv; i->size = d->L ? 32 : 16; }
    return i->op && d->mod == 3;
}
static bool row(D *d, const Row *r) {
    Insn *i = d->i;
    int W = d->rex >> 3 & 1, f = r->form & 15, g = W && !d->m32 ? 8 : 4, vx = r->vx;
    modrm(d, r->form & F_I ? 1 : 0);
    i->op = r->op;
    i->size = g;
    bool mem = d->mod != 3;
    i->msize = r->msize ? r->msize : g;
    switch (f) {
    case F_XE: i->dk = K_X; i->d = d->reg; i->sk = mem ? K_M : K_X; i->s = d->rm; break;
    case F_EX: i->sk = K_X; i->s = d->reg; i->dk = mem ? K_M : K_X; i->d = d->rm; break;
    case F_XG: i->dk = K_X; i->d = d->reg; i->sk = mem ? K_M : K_R; i->s = d->rm; break;
    case F_GX: i->dk = K_R; i->d = d->reg; i->sk = mem ? K_M : K_X; i->s = d->rm; break;
    case F_MX: i->sk = K_X; i->s = d->reg; i->dk = mem ? K_M : K_R; i->d = d->rm; break;
    }
    if (r->form & F_I) i->imm = take(d, 1);
    if (r->form & (mem ? F_R : F_M)) return false;
    if (!d->vex) return true;
    if (vx & VN || (vx & V1 && d->L) || (vx & V2 && !d->L) || (vx & W0 && W) || (vx & W1 && !W)) return false;
    if (vx & VU || (vx & VR && mem)) { if (d->vv) return false; } else i->v = d->vv;
    if (!(vx & (VS | VG))) i->size = d->L ? 32 : 16;
    if (d->L && !(vx & (VS | VF))) i->msize = i->op == O_V_MOVDDUP ? 32 : 2 * i->msize;
    if (vx & VW) i->op += W;
    if (r->map == 3 && r->opc >= 0x4a && r->opc <= 0x4c) i->imm = i->imm >> 4 & 15; // VBLENDV: số thanh ghi mặt nạ
    return true;
}
// Lệnh trên thanh ghi mm. Toán hạng xếp theo quy ước của mmx_exec(): d là ô reg của ModRM, s là ô rm, sk = K_M nếu có bộ nhớ
static bool mmx(D *d, int map, u8 o, int pfx) {
    enum { MEM = 1, REG = 2 };
    int only = 0, imm = 0, n = 8, g = d->rex >> 3 & 1 ? 8 : 4;
    if (map == 2) { if (pfx || !(o < 0x0c || (o >= 0x1c && o <= 0x1e))) return false; }
    else if (map == 3) { if (pfx || o != 0x0f) return false; imm = 1; }
    else switch (o) {
    case 0x2a:
        if (pfx > 1) return false;
        break;
    case 0x2c: case 0x2d: if (pfx > 1) return false; n = pfx ? 16 : 8; break;
    case 0xd6: if (pfx < 2) return false; only = REG; break;            // MOVQ2DQ, MOVDQ2Q
    case 0x6e: case 0x7e: if (pfx) return false; n = g; break;
    case 0x70: if (pfx) return false; imm = 1; break;
    case 0x71: case 0x72: case 0x73: {
        if (pfx) return false;
        int k = *d->p >> 3 & 7;
        if (k != 2 && k != 6 && (k != 4 || o == 0x73)) return false;
        imm = 1; only = REG; break;
    }
    case 0xc4: if (pfx) return false; imm = 1; n = 2; break;
    case 0xc5: if (pfx) return false; imm = 1; only = REG; break;
    case 0xd7: case 0xf7: if (pfx) return false; only = REG; break;
    case 0xe7: if (pfx) return false; only = MEM; break;
    case 0xd0: case 0xe6: case 0xf0: case 0xff: return false;
    default:
        if (pfx || !((o >= 0x60 && o < 0x6c) || o == 0x6f || (o >= 0x74 && o < 0x77) || o == 0x7f || o >= 0xd1)) return false;
    }
    Insn *i = d->i;
    modrm(d, imm);
    i->op = O_MMX; i->size = g; i->msize = n; i->esc = o; i->cond = map - 1; i->rep = pfx;
    i->d = d->reg; i->s = d->rm;
    if (d->mod != 3) i->sk = K_M;
    if (imm) i->imm = take(d, 1);
    return only != (d->mod == 3 ? MEM : REG);
}
static bool sse(D *d, int map, u8 opc, int pfx) {
    if (map == 1 && opc >= 0x71 && opc <= 0x73 && pfx == 1) return shift_imm(d, opc);
    int k = lookup[map - 1][pfx][opc];
    return k ? row(d, &rows[k - 1]) : mmx(d, map, opc, pfx);
}

// Lệnh VEX không nằm trong bảng: BMI, FMA, gather, VZEROUPPER, VLDMXCSR
static bool vex_other(D *d, int map, u8 o, int pfx) {
    Insn *i = d->i;
    int W = d->rex >> 3 & 1, g = W ? 8 : 4;
    if (map == 1 && o == 0x77 && !pfx) { i->op = d->L ? O_V_ZEROALL : O_V_ZEROUPPER; return !d->vv; }
    if (map == 1 && o == 0xae && !pfx) {
        modrm(d, 0);
        i->op = (d->reg & 7) == 2 ? O_LDMXCSR : O_STMXCSR; i->dk = K_M; i->msize = i->size = 4;
        return d->mod != 3 && !d->L && !d->vv && (d->reg & 6) == 2;
    }
    if (map == 2 && pfx == 1 && o >= 0x90 && o < 0x94) {
        modrm(d, 0);
        i->op = O_V_GATHER; i->size = d->L ? 32 : 16; i->msize = g; i->cond = o & 1 ? 8 : 4;
        i->dk = K_X; i->d = d->reg; i->v = d->vv; i->sk = K_M;
        if (d->mod == 3 || d->rm != 4) return false;
        i->s = (d->sib >> 3 & 7) | (d->rex & 2) << 2; i->index = NOREG;
        return i->s != i->d && i->s != i->v && i->d != i->v;
    }
    if (map == 2 && pfx == 1 && o >= 0x96 && o < 0xc0 && (o & 15) >= 6) {
        static const u16 t[5] = { 0, O_V_FMADD, O_V_FMSUB, O_V_FNMADD, O_V_FNMSUB };
        int lo = o & 15, one = lo >= 8 && lo & 1;
        modrm(d, 0);
        i->op = lo == 6 ? O_V_FMADDSUB : lo == 7 ? O_V_FMSUBADD : t[(lo - 6) >> 1];
        i->cond = (o >> 4) - 9; i->esc = W | one << 1;
        i->size = one ? g : d->L ? 32 : 16; i->msize = i->size;
        i->dk = K_X; i->d = d->reg; i->v = d->vv; i->sk = d->mod == 3 ? K_X : K_M; i->s = d->rm;
        return true;
    }
    if (d->L) return false; // từ đây là BMI
    if (d->m32) g = 4;
    i->size = g;
    if (map == 3 && o == 0xf0 && pfx == 3) { modrm(d, 1); i->op = O_RORX; dst_g(d, g); src_e(d, g); i->imm = take(d, 1); return !d->vv; }
    if (map != 2) return false;
    u16 op = 0;
    switch (o) {
    case 0xf2: op = pfx ? 0 : O_ANDN; break;
    case 0xf3: if (pfx) return false; op = O_BLSR; break;
    case 0xf5: { static const u16 t[4] = { O_BZHI, 0, O_PEXT, O_PDEP }; op = t[pfx]; break; }
    case 0xf6: op = pfx == 3 ? O_MULX : 0; break;
    case 0xf7: { static const u16 t[4] = { O_BEXTR, O_SHLX, O_SARX, O_SHRX }; op = t[pfx]; break; }
    }
    if (!op) return false;
    modrm(d, 0);
    i->op = op; src_e(d, g);
    if (o == 0xf3) {
        static const u16 t[8] = { 0, O_BLSR, O_BLSMSK, O_BLSI };
        i->op = t[d->reg & 7]; i->dk = K_R; i->d = d->vv;
        return i->op;
    }
    dst_g(d, g); i->v = d->vv;
    return true;
}
static bool vex(D *d, u8 first) { // C4, C5
    int map = 1, pfx;
    u8 a = take(d, 1);
    d->rex = 0x40 | (a & 0x80 ? 0 : 4);
    if (first == 0xc4) {
        map = a & 31;
        d->rex |= (a & 0x40 ? 0 : 2) | (a & 0x20 ? 0 : 1);
        a = take(d, 1);
        d->rex |= a >> 7 << 3;
    }
    d->vex = d->i->vex = 1;
    d->vv = ~a >> 3 & (d->m32 ? 7 : 15); d->L = a >> 2 & 1; pfx = a & 3; // pfx cùng cách đánh số với tiền tố cũ: 66, F3, F2
    u8 o = take(d, 1);
    if (map < 1 || map > 3) return false;
    if (map == 1 && o >= 0x71 && o <= 0x73 && pfx == 1) return shift_imm(d, o);
    int k = vex_lookup[map - 1][pfx][o];
    if (k) return row(d, &vex_rows[k - 1]);
    k = lookup[map - 1][pfx][o];
    if (k) return row(d, &rows[k - 1]);
    return vex_other(d, map, o, pfx);
}

static bool trap(D *d, int kind) { d->i->op = O_UD2; d->i->cond = kind; return true; }
static bool selector(D *d, int reg, int os) {
    static const u8 sel32[6] = { 0x2b, 0x23, 0x2b, 0x2b, 0x53, 0x2b }; // MOV r/m, <thanh ghi đoạn>: giá trị cố định của Windows x64
    static const u8 sel[6] = { 0x2b, 0x33, 0x2b, 0x2b, 0x53, 0x2b };
    Insn *i = d->i;
    if (reg > 5) return false;
    i->op = O_MOV; i->sk = K_I; i->imm = d->m32 ? sel32[reg] : sel[reg];
    i->size = d->mod == 3 ? os : 2;
    dst_e(d, i->size);
    return true;
}

static bool two_byte(D *d, int pfx, int os) { // sau 0F
    Insn *i = d->i;
    u8 o = take(d, 1);
    i->size = os;
    if (o >= 0x40 && o < 0x50) { modrm(d, 0); i->op = O_CMOV; i->cond = o & 15; dst_g(d, os); src_e(d, os); return true; }
    if (o >= 0x80 && o < 0x90) { i->op = O_JCC; i->cond = o & 15; i->imm = takes(d, 4); i->imm += d->rip + (d->p - d->start); if (d->m32) i->imm = (u32)i->imm; return true; }
    if (o >= 0x90 && o < 0xa0) { modrm(d, 0); i->op = O_SETCC; i->cond = o & 15; i->size = 1; dst_e(d, 1); return true; }
    if (o >= 0xc8 && o < 0xd0) { i->op = O_BSWAP; i->dk = K_R; i->d = (o & 7) | (d->rex & 1) << 3; return true; }
    switch (o) {
    case 0x00:
        modrm(d, 0);
        switch (d->reg & 7) {
        case 0: case 1: i->op = O_MOV; i->size = d->mod == 3 ? os : 2; dst_e(d, i->size); i->sk = K_I; i->imm = d->reg & 7 ? 0x40 : 0; return true; // SLDT, STR
        case 2: case 3: return trap(d, T_PRIV);
        case 4: case 5: i->op = O_LAR; i->cond = (d->reg & 7) - 2; i->size = 2; src_e(d, 2); return true;
        }
        return false;
    case 0x02: case 0x03: modrm(d, 0); i->op = O_LAR; i->cond = o - 2; dst_g(d, os); src_e(d, 2); return true;
    case 0x05: return trap(d, T_SYSCALL);
    case 0x06: case 0x07: case 0x08: case 0x09: case 0x30: case 0x32: case 0x33: case 0x35: return trap(d, T_PRIV); // CLTS SYSRET INVD WBINVD WRMSR RDMSR RDPMC SYSEXIT
    case 0x20: case 0x21: case 0x22: case 0x23: { int r = take(d, 1) >> 3 & 7; return !(o & 1) && (r == 1 || r > 4) ? false : trap(d, T_PRIV); } // MOV CR, DR
    case 0x0b: return trap(d, T_ILLEGAL);
    case 0xb9: case 0xff: modrm(d, 0); i->base = i->index = NOREG; return trap(d, T_ILLEGAL); // UD1, UD0
    case 0xa0: case 0xa8: i->op = O_PUSH; i->size = d->st; i->dk = K_I; i->imm = o == 0xa0 ? 0x53 : 0x2b; return true;
    case 0xa1: case 0xa9: i->op = O_LEA; i->disp = d->st; i->size = d->m32 ? 4 : 8; i->dk = K_R; i->d = RSP; i->sk = K_M; i->base = RSP; return true;
    case 0x77: i->op = O_EMMS; return !pfx;
    case 0x0d: case 0x18: case 0x19: case 0x1a: case 0x1b: case 0x1c: case 0x1d: case 0x1e: case 0x1f: modrm(d, 0); i->op = O_NOP; i->base = i->index = NOREG; return true;
    case 0x01: {
        u8 m = *d->p;
        if (m == 0xd0) { d->p++; i->op = O_XGETBV; return !pfx; }
        if (m == 0xf9) { d->p++; i->op = O_RDTSCP; return true; }
        if (m == 0xd1 || m == 0xf8) { d->p++; return trap(d, T_PRIV); } // XSETBV, SWAPGS
        modrm(d, 0);
        int r = d->reg & 7;
        if (r == 4) { i->op = O_MOV; i->size = d->mod == 3 ? os : 2; dst_e(d, i->size); i->sk = K_I; i->imm = 0x80050033; return true; } // SMSW
        i->base = i->index = NOREG; i->disp = 0;
        return r == 6 || (d->mod != 3 && r != 5) ? trap(d, T_PRIV) : false; // LGDT, LIDT, LMSW, INVLPG; SGDT và SIDT bị UMIP chặn
    }
    case 0x31: i->op = O_RDTSC; return true;
    case 0xa2: i->op = O_CPUID; return true;
    case 0xa3: case 0xab: case 0xb3: case 0xbb: modrm(d, 0); i->op = O_BT + (o >> 3 & 3); dst_e(d, os); src_g(d, os); return true;
    case 0xba: modrm(d, 1); if ((d->reg & 7) < 4) return false; i->op = O_BT + (d->reg & 3); dst_e(d, os); i->sk = K_I; i->imm = take(d, 1) & (os * 8 - 1); return true;
    case 0xa4: case 0xac: modrm(d, 1); i->op = o == 0xa4 ? O_SHLD : O_SHRD; dst_e(d, os); src_g(d, os); i->imm = take(d, 1); return true;
    case 0xa5: case 0xad: modrm(d, 0); i->op = o == 0xa5 ? O_SHLD : O_SHRD; dst_e(d, os); src_g(d, os); i->cond = 1; return true; // cond 1: đếm bằng CL
    case 0xae: {
        modrm(d, 0);
        int r = d->reg & 7;
        if (d->mod == 3) { i->op = O_FENCE; return r >= 5 && !pfx; }
        i->dk = K_M; i->msize = 4;
        if (pfx == 1 && r >= 6) { i->op = O_NOP; i->dk = K_NONE; return true; } // CLWB, CLFLUSHOPT
        if (pfx) return false;
        switch (r) {
        case 0: i->op = O_FXSAVE; return true;
        case 1: i->op = O_FXRSTOR; return true;
        case 2: i->op = O_LDMXCSR; return true;
        case 3: i->op = O_STMXCSR; return true;
        case 4: i->op = O_XSAVE; return true;
        case 5: i->op = O_XRSTOR; return true;
        case 6: i->op = O_XSAVE; i->cond = 1; return true;
        }
        i->op = O_NOP; i->dk = K_NONE;
        return true;
    }
    case 0xaf: modrm(d, 0); i->op = O_IMUL2; dst_g(d, os); src_e(d, os); return true;
    case 0xb0: case 0xb1: case 0xc0: case 0xc1: i->size = o & 1 ? os : 1; modrm(d, 0); i->op = o < 0xc0 ? O_CMPXCHG : O_XADD; dst_e(d, i->size); src_g(d, i->size); return true;
    case 0xb6: case 0xb7: case 0xbe: case 0xbf: modrm(d, 0); i->op = o < 0xb8 ? O_MOVZX : O_MOVSX; dst_g(d, os == 1 ? 4 : os); src_e(d, o & 1 ? 2 : 1); i->msize = o & 1 ? 2 : 1; return true;
    case 0xb8: if (pfx != 2) return false; modrm(d, 0); i->op = O_POPCNT; dst_g(d, os); src_e(d, os); return true;
    case 0xbc: modrm(d, 0); i->op = pfx == 2 ? O_TZCNT : O_BSF; dst_g(d, os); src_e(d, os); return true;
    case 0xbd: modrm(d, 0); i->op = pfx == 2 ? O_LZCNT : O_BSR; dst_g(d, os); src_e(d, os); return true;
    case 0xc3: modrm(d, 0); i->op = O_MOV; dst_e(d, os); src_g(d, os); return i->dk == K_M && !pfx;
    case 0xc7:
        modrm(d, 0);
        if (d->mod == 3) {
            int r = d->reg & 7;
            if (r == 7 && pfx == 2) { i->op = O_MOV; dst_e(d, 8); i->size = 8; i->sk = K_I; return true; } // RDPID: luôn là 0, như RDTSCP
            i->op = r == 6 ? O_RDRAND : O_RDSEED; dst_e(d, os);
            return r >= 6 && pfx < 2;
        }
        if ((d->reg & 7) == 4 && !pfx) { i->op = O_XSAVE; i->cond = 2; i->dk = K_M; return true; }
        if ((d->reg & 7) == 3 || (d->reg & 7) == 5) { i->base = i->index = NOREG; return pfx ? false : trap(d, T_PRIV); } // XRSTORS, XSAVES
        if ((d->reg & 7) != 1) return false;
        i->op = O_CMPXCHG16; i->dk = K_M; i->size = d->rex & 8 ? 8 : 4; i->msize = 2 * i->size; return true;
    case 0x38:
        o = take(d, 1);
        if (o == 0xf0 || o == 0xf1) {
            modrm(d, 0);
            if (pfx == 3) { int z = o == 0xf0 ? 1 : os; i->op = O_CRC32; i->size = z; dst_g(d, 8); src_e(d, z); return true; }
            i->op = O_MOVBE; if (o == 0xf0) dst_g(d, os), src_e(d, os); else dst_e(d, os), src_g(d, os); return d->mod != 3 && pfx < 2;
        }
        if (o == 0xf6 && (pfx == 1 || pfx == 2)) { int z = d->rex & 8 ? 8 : 4; modrm(d, 0); i->op = pfx == 1 ? O_ADCX : O_ADOX; i->size = z; dst_g(d, z); src_e(d, z); return true; }
        return sse(d, 2, o, pfx);
    case 0x3a: o = take(d, 1); return sse(d, 3, o, pfx);
    }
    return sse(d, 1, o, pfx);
}

// Các cách viết x87 mà CPU coi là lệnh lạ
static bool x87_known(int esc, int m) {
    int g = m >> 3 & 7;
    if (m < 0xc0) return !((esc == 0xd9 && g == 1) || (esc == 0xdb && (g == 4 || g == 6)) || (esc == 0xdd && g == 5));
    if (esc == 0xd9) return m < 0xd1 || (m >= 0xd8 && m != 0xe2 && m != 0xe3 && m != 0xe6 && m != 0xe7 && m != 0xef);
    if (esc == 0xda) return m < 0xe0 || m == 0xe9;
    if (esc == 0xdb) return m < 0xe5 || (m >= 0xe8 && m < 0xf8);
    if (esc == 0xdd) return m < 0xf0;
    if (esc == 0xde) return m < 0xd8 || m == 0xd9 || m >= 0xe0;
    if (esc == 0xdf) return m < 0xe1 || (m >= 0xe8 && m < 0xf8);
    return true;
}
static bool can_lock(const Insn *i) {
    if (i->dk != K_M) return false;
    switch (i->op) {
    case O_ADD: case O_OR: case O_ADC: case O_SBB: case O_AND: case O_SUB: case O_XOR: case O_INC: case O_DEC: case O_NOT: case O_NEG:
    case O_XADD: case O_XCHG: case O_CMPXCHG: case O_CMPXCHG16: case O_BTS: case O_BTR: case O_BTC: return true;
    }
    return false;
}

// Lệnh chỉ có ở mã 32 bit. 0: không phải, 1: xong, -1: lệnh lạ
static int only32(D *d, u8 o, int os, int st) {
    static const u8 seg[4] = { 0x2b, 0x23, 0x2b, 0x2b };
    Insn *i = d->i;
    if (o < 0x20 && (o & 6) == 6 && o != 0x0f) { // PUSH, POP ES CS SS DS
        if (o & 1) { i->op = O_LEA; i->disp = st; i->size = 4; i->dk = K_R; i->d = RSP; i->sk = K_M; i->base = RSP; return 1; }
        i->op = O_PUSH; i->size = st; i->dk = K_I; i->imm = seg[o >> 3];
        return 1;
    }
    if (o >= 0x40 && o < 0x50) { i->op = o < 0x48 ? O_INC : O_DEC; i->size = os; i->dk = K_R; i->d = o & 7; return 1; }
    switch (o) {
    case 0x27: case 0x2f: case 0x37: case 0x3f: i->op = O_BCD; i->cond = o >> 3 & 3; return 1;
    case 0xd4: case 0xd5: i->op = O_BCD; i->cond = o & 1 ? 5 : 4; i->imm = take(d, 1); return 1;
    case 0xd6: i->op = O_BCD; i->cond = 6; return 1;
    case 0xce: i->op = O_INTO; return 1;
    case 0x60: case 0x61: i->op = o & 1 ? O_POPA : O_PUSHA; i->size = st; return 1;
    case 0x62: modrm(d, 0); i->op = O_BOUND; i->size = os; dst_g(d, os); i->sk = K_M; i->msize = 2 * os; return d->mod == 3 ? -1 : 1;
    case 0x63: modrm(d, 0); i->op = O_ARPL; i->size = 2; dst_e(d, 2); src_g(d, 2); return 1;
    case 0x82: modrm(d, 1); i->op = O_ADD + (d->reg & 7); i->size = 1; dst_e(d, 1); i->sk = K_I; i->imm = takes(d, 1); return 1;
    case 0xc4: case 0xc5: // LES, LDS: các thanh ghi đoạn không đổi được, chỉ lấy phần địa chỉ
        modrm(d, 0); i->op = O_MOV; i->size = os; dst_g(d, os); i->sk = K_M; i->msize = os; return d->mod == 3 ? -1 : 1;
    case 0x9a: case 0xea: { // gọi, nhảy xa: chỉ đoạn mã 32 bit
        u32 to = take(d, os); int cs = take(d, 2);
        if (cs != 0x23) return -1;
        i->sk = K_I; i->imm = to; i->size = 4;
        if (o == 0x9a) return -1;
        i->op = O_JMP;
        return 1;
    }
    }
    return 0;
}

static inline __attribute__((always_inline)) bool decode_any(const u8 *code, u64 rip, Insn *i, const bool m32) {
    *i = (Insn){ .base = NOREG, .index = NOREG, .v = NOREG, .a32 = m32 };
    D d = { .p = code, .start = code, .rip = rip, .i = i, .m32 = m32 };
    int rep = 0;
    bool lock = false;
    u8 o;
    for (;; ) {
        o = take(&d, 1);
        if (!m32 && o >> 4 == 4) { d.rex = o; if (d.p - code > 14) goto too_long; continue; }
        if (o == 0x66) d.o16 = 1;
        else if (o == 0x67) i->a32 = m32 ? 2 : 1;
        else if (o == 0xf0) lock = true;
        else if (o == 0xf2) rep = 3;
        else if (o == 0xf3) rep = 2;
        else if (o == 0x64) i->seg = SEG_FS;
        else if (o == 0x65) i->seg = SEG_GS;
        else if (o == 0x2e || o == 0x36 || o == 0x3e || o == 0x26) ;
        else break;
        d.rex = 0; // REX chỉ có nghĩa khi đứng ngay trước mã lệnh
        if (d.p - code > 14) goto too_long;
    }
    if ((o == 0xc4 || o == 0xc5) && (!m32 || *d.p >= 0xc0)) {
        if (d.rex || d.o16 || rep || lock || !vex(&d, o)) goto bad;
        goto ok;
    }
    int W = d.rex >> 3 & 1, os = W ? 8 : d.o16 ? 2 : 4, iz = os == 8 ? 4 : os; // iz: cỡ hằng số
    int sz = o & 1 ? os : 1, st = os == 2 ? 2 : m32 ? 4 : 8;                   // st: cỡ của PUSH, POP
    d.st = st;
    i->size = os;
    i->rep = rep;
    i->lock = lock;
    if (m32) { int k = only32(&d, o, os, st); if (k < 0) goto bad; if (k) goto ok; }
    if (o < 0x40 && (o & 7) < 6) {
        i->op = O_ADD + (o >> 3); i->size = sz;
        switch (o & 7) {
        case 0: case 1: modrm(&d, 0); dst_e(&d, sz); src_g(&d, sz); break;
        case 2: case 3: modrm(&d, 0); dst_g(&d, sz); src_e(&d, sz); break;
        default: i->dk = K_R; i->d = RAX; i->sk = K_I; i->imm = takes(&d, sz == 1 ? 1 : iz);
        }
        goto ok;
    }
    if (o >= 0x50 && o < 0x60) { i->op = o < 0x58 ? O_PUSH : O_POP; i->size = st; i->dk = K_R; i->d = (o & 7) | (d.rex & 1) << 3; goto ok; }
    if (o >= 0x70 && o < 0x80) { i->op = O_JCC; i->cond = o & 15; i->imm = takes(&d, 1); i->imm += rip + (d.p - code); goto ok; }
    if (o >= 0x91 && o < 0x98) { i->op = O_XCHG; i->dk = i->sk = K_R; i->d = RAX; i->s = (o & 7) | (d.rex & 1) << 3; goto ok; }
    if (o >= 0xb0 && o < 0xb8) { i->op = O_MOV; i->size = 1; set_g(&d, &i->dk, &i->d, (o & 7) | (d.rex & 1) << 3, 1); i->sk = K_I; i->imm = take(&d, 1); goto ok; }
    if (o >= 0xb8 && o < 0xc0) { i->op = O_MOV; i->dk = K_R; i->d = (o & 7) | (d.rex & 1) << 3; i->sk = K_I; i->imm = take(&d, os); goto ok; }
    if (o >= 0xd8 && o < 0xe0) { modrm(&d, 0); if (!x87_known(o, i->modrm)) goto bad; i->op = O_X87; i->esc = o; if (d.mod != 3) i->dk = K_M; goto ok; }
    switch (o) {
    case 0x0f: { int pfx = rep ? rep : d.o16; if (!two_byte(&d, pfx, os)) goto bad; break; }
    case 0x63: modrm(&d, 0); i->op = O_MOVSX; dst_g(&d, os); src_e(&d, os == 2 ? 2 : 4); i->msize = os == 2 ? 2 : 4; break;
    case 0x68: i->op = O_PUSH; i->size = st; i->dk = K_I; i->imm = takes(&d, st == 2 ? 2 : 4); break;
    case 0x6a: i->op = O_PUSH; i->size = st; i->dk = K_I; i->imm = takes(&d, 1); break;
    case 0x69: modrm(&d, iz); i->op = O_IMUL3; dst_g(&d, os); src_e(&d, os); i->imm = takes(&d, iz); break;
    case 0x6b: modrm(&d, 1); i->op = O_IMUL3; dst_g(&d, os); src_e(&d, os); i->imm = takes(&d, 1); break;
    case 0x80: case 0x81: case 0x83: { int n = o == 0x81 ? iz : 1; modrm(&d, n); i->op = O_ADD + (d.reg & 7); i->size = sz; dst_e(&d, sz); i->sk = K_I; i->imm = takes(&d, n); break; }
    case 0x84: case 0x85: modrm(&d, 0); i->op = O_TEST; i->size = sz; dst_e(&d, sz); src_g(&d, sz); break;
    case 0x86: case 0x87: modrm(&d, 0); i->op = O_XCHG; i->size = sz; dst_e(&d, sz); src_g(&d, sz); if (i->dk == K_M) i->lock = 1; break;
    case 0x88: case 0x89: modrm(&d, 0); i->op = O_MOV; i->size = sz; dst_e(&d, sz); src_g(&d, sz); break;
    case 0x8a: case 0x8b: modrm(&d, 0); i->op = O_MOV; i->size = sz; dst_g(&d, sz); src_e(&d, sz); break;
    case 0x8d: modrm(&d, 0); if (d.mod == 3) goto bad; i->op = O_LEA; dst_g(&d, os); i->sk = K_M; i->seg = 0; break;
    case 0x8c: modrm(&d, 0); if (!selector(&d, d.reg & 7, os)) goto bad; break;
    case 0x8e: // ghi thanh ghi đoạn: Windows chỉ có các giá trị phẳng, nên không có gì đổi
        modrm(&d, 0);
        if ((d.reg & 7) == 1 || (d.reg & 7) > 5) goto bad;
        i->op = O_NOP; i->base = i->index = NOREG; break;
    case 0x8f: modrm(&d, 0); if (d.reg & 7) goto bad; /* XOP */ i->op = O_POP; i->size = st; dst_e(&d, i->size); break;
    case 0x90: i->op = O_NOP; if (d.rex & 1) { i->op = O_XCHG; i->dk = i->sk = K_R; i->d = RAX; i->s = R8; } break;
    case 0x98: i->op = O_CBW; break;
    case 0x99: i->op = O_CWD; break;
    case 0x9b: i->op = O_NOP; i->cond = 1; break; // FWAIT: chỉ có việc khi x87 còn lỗi chưa che
    case 0x9c: i->op = O_PUSHF; i->size = st; break;
    case 0x9d: i->op = O_POPF; i->size = st; break;
    case 0x9e: i->op = O_SAHF; break;
    case 0x9f: i->op = O_LAHF; break;
    case 0xa0: case 0xa1: i->op = O_MOV; i->size = i->msize = sz; i->dk = K_R; i->d = RAX; i->sk = K_M; i->disp = take(&d, i->a32 == 2 ? 2 : i->a32 ? 4 : 8); break;
    case 0xa2: case 0xa3: i->op = O_MOV; i->size = i->msize = sz; i->sk = K_R; i->s = RAX; i->dk = K_M; i->disp = take(&d, i->a32 == 2 ? 2 : i->a32 ? 4 : 8); break;
    case 0xa4: case 0xa5: i->op = O_MOVS; i->size = sz; break;
    case 0xa6: case 0xa7: i->op = O_CMPS; i->size = sz; break;
    case 0xa8: case 0xa9: i->op = O_TEST; i->size = sz; i->dk = K_R; i->d = RAX; i->sk = K_I; i->imm = takes(&d, sz == 1 ? 1 : iz); break;
    case 0xaa: case 0xab: i->op = O_STOS; i->size = sz; break;
    case 0xac: case 0xad: i->op = O_LODS; i->size = sz; break;
    case 0xae: case 0xaf: i->op = O_SCAS; i->size = sz; break;
    case 0xc0: case 0xc1: modrm(&d, 1); i->op = O_ROL + (d.reg & 7); i->size = sz; dst_e(&d, sz); i->sk = K_I; i->imm = take(&d, 1); break;
    case 0xd0: case 0xd1: modrm(&d, 0); i->op = O_ROL + (d.reg & 7); i->size = sz; dst_e(&d, sz); i->sk = K_I; i->imm = 1; break;
    case 0xd2: case 0xd3: modrm(&d, 0); i->op = O_ROL + (d.reg & 7); i->size = sz; dst_e(&d, sz); i->sk = K_R; i->s = RCX; break;
    case 0xc2: i->op = O_RET; i->imm = take(&d, 2); break;
    case 0xc3: i->op = O_RET; break;
    case 0xc6: case 0xc7: modrm(&d, sz == 1 ? 1 : iz); if (d.reg & 7) goto bad; i->op = O_MOV; i->size = sz; dst_e(&d, sz); i->sk = K_I; i->imm = takes(&d, sz == 1 ? 1 : iz); break;
    case 0xc8: i->op = O_ENTER; i->size = st; i->imm = take(&d, 2); i->imm |= (take(&d, 1) & 31) << 16; break;
    case 0xc9: i->op = O_LEAVE; i->size = st; break;
    case 0xca: i->op = O_RETF; i->imm = take(&d, 2); break;
    case 0xcb: i->op = O_RETF; break;
    case 0xcf: i->op = O_RETF; i->cond = 1; break;
    case 0xcc: i->op = O_INT3; break;
    case 0xcd: trap(&d, T_INT); i->imm = take(&d, 1); break;
    case 0xd7: i->op = O_XLAT; break;
    case 0xe0: case 0xe1: case 0xe2: case 0xe3: i->op = o == 0xe3 ? O_JRCXZ : o == 0xe2 ? O_LOOP : o == 0xe1 ? O_LOOPE : O_LOOPNE; i->imm = takes(&d, 1); i->imm += rip + (d.p - code); break;
    case 0xe8: i->op = O_CALL; i->sk = K_I; i->size = m32 ? 4 : 8; i->imm = takes(&d, 4); i->imm += rip + (d.p - code); break;
    case 0xe9: i->op = O_JMP; i->sk = K_I; i->imm = takes(&d, 4); i->imm += rip + (d.p - code); break;
    case 0xeb: i->op = O_JMP; i->sk = K_I; i->imm = takes(&d, 1); i->imm += rip + (d.p - code); break;
    case 0xf4: // HLT. Trong vùng của run.c thì đây là cửa vào Windows API, theo sau là số thứ tự
        if (m32 ? (rip < wow_stub_low || rip >= wow_stub_high) && !(wow_door_at && wow_door_at(rip)) : rip < stub_low || rip >= stub_high) { trap(&d, T_PRIV); break; }
        i->op = O_NATIVE; i->imm = take(&d, 4); break;
    case 0xf1: trap(&d, T_ICEBP); break;
    case 0xe4: case 0xe5: case 0xe6: case 0xe7: take(&d, 1); trap(&d, T_PRIV); break; // IN, OUT
    case 0x6c: case 0x6d: case 0x6e: case 0x6f: case 0xec: case 0xed: case 0xee: case 0xef: case 0xfa: case 0xfb: trap(&d, T_PRIV); break; // INS, OUTS, IN, OUT, CLI, STI
    case 0xf5: i->op = O_CMC; break;
    case 0xf6: case 0xf7: {
        int g = *d.p >> 3 & 7;
        static const u16 t[8] = { O_TEST, O_TEST, O_NOT, O_NEG, O_MUL, O_IMUL, O_DIV, O_IDIV };
        modrm(&d, g < 2 ? sz == 1 ? 1 : iz : 0);
        i->op = t[g]; i->size = sz;
        dst_e(&d, sz);
        if (g < 2) { i->sk = K_I; i->imm = takes(&d, sz == 1 ? 1 : iz); }
        break;
    }
    case 0xf8: i->op = O_CLC; break;
    case 0xf9: i->op = O_STC; break;
    case 0xfc: i->op = O_CLD; break;
    case 0xfd: i->op = O_STD; break;
    case 0xfe: modrm(&d, 0); if ((d.reg & 7) > 1) goto bad; i->op = O_INC + (d.reg & 7); i->size = 1; dst_e(&d, 1); break;
    case 0xff: {
        modrm(&d, 0);
        int g = d.reg & 7;
        if (g < 2) { i->op = O_INC + g; dst_e(&d, os); break; }
        if (g == 2 || g == 4) { i->op = g == 2 ? O_CALL : O_JMP; i->size = m32 ? 4 : 8; src_e(&d, i->size); break; }
        if (g == 6) { i->op = O_PUSH; i->size = st; dst_e(&d, i->size); break; }
        goto bad;
    }
    default: goto bad;
    }
ok:
    if (m32) {
        if (i->op == O_JMP || i->op == O_CALL || i->op == O_JCC || (i->op >= O_JRCXZ && i->op <= O_LOOPNE)) {
            if (i->op != O_JRCXZ && i->op < O_JRCXZ && d.o16) goto bad; // đích 16 bit: không chương trình 32 bit nào dùng
            i->imm = (u32)i->imm;
        }
        if (i->op == O_RETF && d.o16) goto bad;
    }
    i->len = d.p - code;
    if (i->len > 15) goto too_long;
    // Chặn trước khi tạo block JIT. BMI cũng có tiền tố VEX nhưng không cần XSTATE.
    unsigned off = &vg_cpu_disable ? vg_cpu_disable : 0;
    if ((off & VG_NO_BMI1) && i->op == O_TZCNT) i->op = O_BSF;
    bool disabled = ((off & VG_NO_FMA) && i->op >= O_V_FMADD && i->op <= O_V_FMSUBADD) ||
                    ((off & VG_NO_F16C) && (i->op == O_V_CVTPH2PS || i->op == O_V_CVTPS2PH)) ||
                    ((off & VG_NO_BMI1) && i->op >= O_ANDN && i->op <= O_BLSR) ||
                    ((off & VG_NO_BMI2) && i->op >= O_BZHI && i->op <= O_SHRX);
    if (disabled || (&cpu_avx && !cpu_avx && ((i->vex && (op_is_vec(i->op) || i->op == O_LDMXCSR || i->op == O_STMXCSR)) ||
            i->op == O_XGETBV || i->op == O_XSAVE || i->op == O_XRSTOR))) {
        i->dk = i->sk = K_NONE;
        trap(&d, T_ILLEGAL);
    }
    if (lock && i->op != O_UD2 ? !can_lock(i) : lock && i->cond == T_PRIV) trap(&d, T_LOCK);
    return true;
too_long: // CPU báo #GP, không phải #UD
    trap(&d, T_LONG);
    i->len = 15;
    return true;
bad:
    i->op = O_BAD;
    i->len = d.p - code;
    return false;
}
static bool decode32(const u8 *code, u64 rip, Insn *i) { return decode_any(code, rip, i, true); }
bool decode(const u8 *code, u64 rip, Insn *i) { return __builtin_expect(wow_on, 0) ? decode32(code, rip, i) : decode_any(code, rip, i, false); }
