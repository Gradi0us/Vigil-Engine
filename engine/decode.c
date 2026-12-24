// Đọc lệnh x86-64. Chỉ chế độ 64 bit, không có AVX và MMX (CPUID của engine cũng không khai hai thứ đó).
#include "vg.h"

#define X(n) #n,
const char *const op_name[] = { OPS(X) };
#undef X

// Dạng toán hạng của lệnh SSE. Chữ đầu là đích, chữ sau là nguồn; E là chỗ có thể nằm ở bộ nhớ.
enum { F_XE = 1, F_EX, F_XG, F_GX, F_MX, F_I = 16 };
enum { NP = 1, P66 = 2, PF3 = 4, PF2 = 8 };
typedef struct { u8 map, pfx, opc; u16 op; u8 form, msize; } Row;
static const Row rows[] = {
    {1,NP|P66,0x10,O_V_MOV,F_XE,16},{1,PF3,0x10,O_V_MOVSS,F_XE,4},{1,PF2,0x10,O_V_MOVSD,F_XE,8},
    {1,NP|P66,0x11,O_V_MOV,F_EX,16},{1,PF3,0x11,O_V_MOVSS,F_EX,4},{1,PF2,0x11,O_V_MOVSD,F_EX,8},
    {1,NP|P66,0x12,O_V_LOADL,F_XE,8},{1,PF3,0x12,O_V_MOVSLDUP,F_XE,16},{1,PF2,0x12,O_V_MOVDDUP,F_XE,8},{1,NP|P66,0x13,O_V_STOREL,F_EX,8},
    {1,NP,0x14,O_V_UNPCKLPS,F_XE,16},{1,P66,0x14,O_V_UNPCKLQ,F_XE,16},{1,NP,0x15,O_V_UNPCKHPS,F_XE,16},{1,P66,0x15,O_V_UNPCKHQ,F_XE,16},
    {1,NP|P66,0x16,O_V_LOADH,F_XE,8},{1,PF3,0x16,O_V_MOVSHDUP,F_XE,16},{1,NP|P66,0x17,O_V_STOREH,F_EX,8},
    {1,NP|P66,0x28,O_V_MOV,F_XE,16},{1,NP|P66,0x29,O_V_MOV,F_EX,16},{1,PF3,0x2a,O_V_SI2SS,F_XG,0},{1,PF2,0x2a,O_V_SI2SD,F_XG,0},{1,NP|P66,0x2b,O_V_MOV,F_EX,16},
    {1,PF3,0x2c,O_V_TSS2SI,F_GX,4},{1,PF2,0x2c,O_V_TSD2SI,F_GX,8},{1,PF3,0x2d,O_V_SS2SI,F_GX,4},{1,PF2,0x2d,O_V_SD2SI,F_GX,8},
    {1,NP,0x2e,O_V_COMISS,F_XE,4},{1,P66,0x2e,O_V_COMISD,F_XE,8},{1,NP,0x2f,O_V_COMISS,F_XE,4},{1,P66,0x2f,O_V_COMISD,F_XE,8},
    {1,NP,0x50,O_V_MOVMSKPS,F_GX,16},{1,P66,0x50,O_V_MOVMSKPD,F_GX,16},
    {1,NP,0x51,O_V_SQRTPS,F_XE,16},{1,P66,0x51,O_V_SQRTPD,F_XE,16},{1,PF3,0x51,O_V_SQRTSS,F_XE,4},{1,PF2,0x51,O_V_SQRTSD,F_XE,8},
    {1,NP,0x52,O_V_RSQRTPS,F_XE,16},{1,PF3,0x52,O_V_RSQRTSS,F_XE,4},{1,NP,0x53,O_V_RCPPS,F_XE,16},{1,PF3,0x53,O_V_RCPSS,F_XE,4},
    {1,NP|P66,0x54,O_V_AND,F_XE,16},{1,NP|P66,0x55,O_V_ANDN,F_XE,16},{1,NP|P66,0x56,O_V_OR,F_XE,16},{1,NP|P66,0x57,O_V_XOR,F_XE,16},
#define FP4(o, n) {1,NP,o,O_V_##n##PS,F_XE,16},{1,P66,o,O_V_##n##PD,F_XE,16},{1,PF3,o,O_V_##n##SS,F_XE,4},{1,PF2,o,O_V_##n##SD,F_XE,8}
    FP4(0x58,ADD),FP4(0x59,MUL),FP4(0x5c,SUB),FP4(0x5d,MIN),FP4(0x5e,DIV),FP4(0x5f,MAX),
    {1,NP,0x5a,O_V_PS2PD,F_XE,8},{1,P66,0x5a,O_V_PD2PS,F_XE,16},{1,PF3,0x5a,O_V_SS2SD,F_XE,4},{1,PF2,0x5a,O_V_SD2SS,F_XE,8},
    {1,NP,0x5b,O_V_DQ2PS,F_XE,16},{1,P66,0x5b,O_V_PS2DQ,F_XE,16},{1,PF3,0x5b,O_V_TPS2DQ,F_XE,16},
#define P(o, n) {1,P66,o,O_V_##n,F_XE,16}
    P(0x60,PUNPCKLBW),P(0x61,PUNPCKLWD),P(0x62,UNPCKLPS),P(0x63,PACKSSWB),P(0x64,PCMPGTB),P(0x65,PCMPGTW),P(0x66,PCMPGTD),P(0x67,PACKUSWB),
    P(0x68,PUNPCKHBW),P(0x69,PUNPCKHWD),P(0x6a,UNPCKHPS),P(0x6b,PACKSSDW),P(0x6c,UNPCKLQ),P(0x6d,UNPCKHQ),
    {1,P66,0x6e,O_V_MOVD,F_XG,0},{1,P66|PF3,0x6f,O_V_MOV,F_XE,16},
    {1,P66,0x70,O_V_PSHUFD,F_XE|F_I,16},{1,PF3,0x70,O_V_PSHUFHW,F_XE|F_I,16},{1,PF2,0x70,O_V_PSHUFLW,F_XE|F_I,16},
    P(0x74,PCMPEQB),P(0x75,PCMPEQW),P(0x76,PCMPEQD),{1,P66,0x7c,O_V_HADDPD,F_XE,16},{1,PF2,0x7c,O_V_HADDPS,F_XE,16},{1,P66,0x7d,O_V_HSUBPD,F_XE,16},{1,PF2,0x7d,O_V_HSUBPS,F_XE,16},
    {1,P66,0x7e,O_V_MOVD,F_MX,0},{1,PF3,0x7e,O_V_MOVQ,F_XE,8},{1,P66|PF3,0x7f,O_V_MOV,F_EX,16},
    {1,NP,0xc2,O_V_CMPPS,F_XE|F_I,16},{1,P66,0xc2,O_V_CMPPD,F_XE|F_I,16},{1,PF3,0xc2,O_V_CMPSS,F_XE|F_I,4},{1,PF2,0xc2,O_V_CMPSD,F_XE|F_I,8},
    {1,P66,0xc4,O_V_PINSRW,F_XG|F_I,2},{1,P66,0xc5,O_V_PEXTRW,F_GX|F_I,16},{1,NP,0xc6,O_V_SHUFPS,F_XE|F_I,16},{1,P66,0xc6,O_V_SHUFPD,F_XE|F_I,16},
    {1,P66,0xd0,O_V_ADDSUBPD,F_XE,16},{1,PF2,0xd0,O_V_ADDSUBPS,F_XE,16},P(0xd1,PSRLW),P(0xd2,PSRLD),P(0xd3,PSRLQ),P(0xd4,PADDQ),P(0xd5,PMULLW),{1,P66,0xd6,O_V_MOVQ,F_EX,8},{1,P66,0xd7,O_V_PMOVMSKB,F_GX,16},
    P(0xd8,PSUBUSB),P(0xd9,PSUBUSW),P(0xda,PMINUB),P(0xdb,AND),P(0xdc,PADDUSB),P(0xdd,PADDUSW),P(0xde,PMAXUB),P(0xdf,ANDN),
    P(0xe0,PAVGB),P(0xe1,PSRAW),P(0xe2,PSRAD),P(0xe3,PAVGW),P(0xe4,PMULHUW),P(0xe5,PMULHW),{1,P66,0xe6,O_V_TPD2DQ,F_XE,16},{1,PF3,0xe6,O_V_DQ2PD,F_XE,8},{1,PF2,0xe6,O_V_PD2DQ,F_XE,16},{1,P66,0xe7,O_V_MOV,F_EX,16},
    P(0xe8,PSUBSB),P(0xe9,PSUBSW),P(0xea,PMINSW),P(0xeb,OR),P(0xec,PADDSB),P(0xed,PADDSW),P(0xee,PMAXSW),P(0xef,XOR),
    {1,PF2,0xf0,O_V_MOV,F_XE,16},P(0xf1,PSLLW),P(0xf2,PSLLD),P(0xf3,PSLLQ),P(0xf4,PMULUDQ),P(0xf5,PMADDWD),P(0xf6,PSADBW),P(0xf7,MASKMOV),
    P(0xf8,PSUBB),P(0xf9,PSUBW),P(0xfa,PSUBD),P(0xfb,PSUBQ),P(0xfc,PADDB),P(0xfd,PADDW),P(0xfe,PADDD),
#define Q(o, n, m) {2,P66,o,O_V_##n,F_XE,m}
    Q(0x00,PSHUFB,16),Q(0x01,PHADDW,16),Q(0x02,PHADDD,16),Q(0x03,PHADDSW,16),Q(0x04,PMADDUBSW,16),Q(0x05,PHSUBW,16),Q(0x06,PHSUBD,16),Q(0x07,PHSUBSW,16),Q(0x08,PSIGNB,16),Q(0x09,PSIGNW,16),Q(0x0a,PSIGND,16),Q(0x0b,PMULHRSW,16),
    Q(0x10,PBLENDVB,16),Q(0x14,BLENDVPS,16),Q(0x15,BLENDVPD,16),Q(0x17,PTEST,16),Q(0x1c,PABSB,16),Q(0x1d,PABSW,16),Q(0x1e,PABSD,16),
    Q(0x20,PMOVSXBW,8),Q(0x21,PMOVSXBD,4),Q(0x22,PMOVSXBQ,2),Q(0x23,PMOVSXWD,8),Q(0x24,PMOVSXWQ,4),Q(0x25,PMOVSXDQ,8),Q(0x28,PMULDQ,16),Q(0x29,PCMPEQQ,16),Q(0x2a,MOV,16),Q(0x2b,PACKUSDW,16),
    Q(0x30,PMOVZXBW,8),Q(0x31,PMOVZXBD,4),Q(0x32,PMOVZXBQ,2),Q(0x33,PMOVZXWD,8),Q(0x34,PMOVZXWQ,4),Q(0x35,PMOVZXDQ,8),Q(0x37,PCMPGTQ,16),
    Q(0x38,PMINSB,16),Q(0x39,PMINSD,16),Q(0x3a,PMINUW,16),Q(0x3b,PMINUD,16),Q(0x3c,PMAXSB,16),Q(0x3d,PMAXSD,16),Q(0x3e,PMAXUW,16),Q(0x3f,PMAXUD,16),Q(0x40,PMULLD,16),Q(0x41,PHMINPOSUW,16),
#define T(o, n, f, m) {3,P66,o,O_V_##n,f|F_I,m}
    T(0x08,ROUNDPS,F_XE,16),T(0x09,ROUNDPD,F_XE,16),T(0x0a,ROUNDSS,F_XE,4),T(0x0b,ROUNDSD,F_XE,8),T(0x0c,BLENDPS,F_XE,16),T(0x0d,BLENDPD,F_XE,16),T(0x0e,PBLENDW,F_XE,16),T(0x0f,PALIGNR,F_XE,16),
    T(0x14,PEXTRB,F_MX,1),T(0x15,PEXTRW,F_MX,2),T(0x16,PEXTRD,F_MX,0),T(0x17,EXTRACTPS,F_MX,4),T(0x20,PINSRB,F_XG,1),T(0x21,INSERTPS,F_XE,4),T(0x22,PINSRD,F_XG,0),T(0x40,DPPS,F_XE,16),T(0x41,DPPD,F_XE,16),T(0x42,MPSADBW,F_XE,16),
    T(0x60,PCMPESTRM,F_XE,16),T(0x61,PCMPESTRI,F_XE,16),T(0x62,PCMPISTRM,F_XE,16),T(0x63,PCMPISTRI,F_XE,16),
};
static u16 lookup[3][4][256]; // chỉ số + 1 trong rows

void decode_init(void) {
    for (size_t k = 0; k < sizeof(rows) / sizeof(*rows); k++)
        for (int p = 0; p < 4; p++) if (rows[k].pfx >> p & 1) lookup[rows[k].map - 1][p][rows[k].opc] = k + 1;
}

typedef struct { const u8 *p; u64 rip; Insn *i; int rex, o16, mod, reg, rm; const u8 *start; } D;
static u64 take(D *d, int n) { u64 v = 0; memcpy(&v, d->p, n); d->p += n; return v; }
static i64 takes(D *d, int n) { u64 v = take(d, n); int s = 64 - 8 * n; return (i64)(v << s) >> s; }

// ModRM. Trả về số byte hằng số còn đứng sau, vì địa chỉ RIP tính từ cuối lệnh.
static void modrm(D *d, int tail) {
    Insn *i = d->i;
    u8 m = take(d, 1);
    i->modrm = m;
    d->mod = m >> 6; d->reg = (m >> 3 & 7) | (d->rex & 4) << 1; d->rm = m & 7;
    if (d->mod == 3) { d->rm |= (d->rex & 1) << 3; return; }
    if (d->rm == 4) {
        u8 s = take(d, 1);
        int idx = (s >> 3 & 7) | (d->rex & 2) << 2;
        i->index = idx == 4 ? NOREG : idx;
        i->scale = s >> 6;
        i->base = (s & 7) == 5 && !d->mod ? NOREG : (s & 7) | (d->rex & 1) << 3;
        if ((s & 7) == 5 && !d->mod) i->disp = takes(d, 4);
    } else if (d->rm == 5 && !d->mod) {
        i->disp = takes(d, 4);
        i->disp += d->rip + (d->p - d->start) + tail;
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

static bool sse(D *d, int map, u8 opc, int pfx) {
    Insn *i = d->i;
    if (map == 1 && opc >= 0x71 && opc <= 0x73 && pfx == 1) { // dịch bit với hằng số
        static const u16 t[3][8] = { {0,0,O_V_PSRLW,0,O_V_PSRAW,0,O_V_PSLLW,0}, {0,0,O_V_PSRLD,0,O_V_PSRAD,0,O_V_PSLLD,0}, {0,0,O_V_PSRLQ,O_V_PSRLDQ,0,0,O_V_PSLLQ,O_V_PSLLDQ} };
        modrm(d, 1);
        i->op = t[opc - 0x71][d->reg & 7];
        i->dk = K_X; i->d = d->rm; i->sk = K_I; i->imm = take(d, 1);
        return i->op && d->mod == 3;
    }
    int k = lookup[map - 1][pfx][opc];
    if (!k) return false;
    const Row *r = &rows[k - 1];
    int W = d->rex >> 3 & 1, f = r->form & 15, g = W ? 8 : 4;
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
    return true;
}

static bool two_byte(D *d, int pfx, int os) { // sau 0F
    Insn *i = d->i;
    u8 o = take(d, 1);
    i->size = os;
    if (o >= 0x40 && o < 0x50) { modrm(d, 0); i->op = O_CMOV; i->cond = o & 15; dst_g(d, os); src_e(d, os); return true; }
    if (o >= 0x80 && o < 0x90) { i->op = O_JCC; i->cond = o & 15; i->imm = takes(d, 4); i->imm += d->rip + (d->p - d->start); return true; }
    if (o >= 0x90 && o < 0xa0) { modrm(d, 0); i->op = O_SETCC; i->cond = o & 15; i->size = 1; dst_e(d, 1); return true; }
    if (o >= 0xc8 && o < 0xd0) { i->op = O_BSWAP; i->dk = K_R; i->d = (o & 7) | (d->rex & 1) << 3; return true; }
    switch (o) {
    case 0x05: case 0x34: return false;
    case 0x0b: i->op = O_UD2; return true;
    case 0x0d: case 0x18: case 0x19: case 0x1a: case 0x1b: case 0x1c: case 0x1d: case 0x1e: case 0x1f: modrm(d, 0); i->op = O_NOP; i->base = i->index = NOREG; return true;
    case 0x01: { u8 m = *d->p; if (m == 0xd0) { d->p++; i->op = O_XGETBV; return true; } if (m == 0xf9) { d->p++; i->op = O_RDTSCP; return true; } return false; }
    case 0x31: i->op = O_RDTSC; return true;
    case 0xa2: i->op = O_CPUID; return true;
    case 0xa3: case 0xab: case 0xb3: case 0xbb: modrm(d, 0); i->op = O_BT + (o >> 3 & 3); dst_e(d, os); src_g(d, os); return true;
    case 0xba: modrm(d, 1); if ((d->reg & 7) < 4) return false; i->op = O_BT + (d->reg & 3); dst_e(d, os); i->sk = K_I; i->imm = take(d, 1) & (os * 8 - 1); return true;
    case 0xa4: case 0xac: modrm(d, 1); i->op = o == 0xa4 ? O_SHLD : O_SHRD; dst_e(d, os); src_g(d, os); i->imm = take(d, 1); return true;
    case 0xa5: case 0xad: modrm(d, 0); i->op = o == 0xa5 ? O_SHLD : O_SHRD; dst_e(d, os); src_g(d, os); i->cond = 1; return true; // cond 1: đếm bằng CL
    case 0xae:
        modrm(d, 0);
        if (d->mod == 3) { i->op = O_FENCE; return d->reg >= 5; }
        i->dk = K_M; i->msize = 4;
        switch (d->reg & 7) { case 0: i->op = O_FXSAVE; return true; case 1: i->op = O_FXRSTOR; return true; case 2: i->op = O_LDMXCSR; return true; case 3: i->op = O_STMXCSR; return true; case 7: i->op = O_NOP; i->dk = K_NONE; return true; }
        return false;
    case 0xaf: modrm(d, 0); i->op = O_IMUL2; dst_g(d, os); src_e(d, os); return true;
    case 0xb0: case 0xb1: case 0xc0: case 0xc1: i->size = o & 1 ? os : 1; modrm(d, 0); i->op = o < 0xc0 ? O_CMPXCHG : O_XADD; dst_e(d, i->size); src_g(d, i->size); return true;
    case 0xb6: case 0xb7: case 0xbe: case 0xbf: modrm(d, 0); i->op = o < 0xb8 ? O_MOVZX : O_MOVSX; dst_g(d, os == 1 ? 4 : os); src_e(d, o & 1 ? 2 : 1); i->msize = o & 1 ? 2 : 1; return true;
    case 0xb8: if (pfx != 2) return false; modrm(d, 0); i->op = O_POPCNT; dst_g(d, os); src_e(d, os); return true;
    case 0xbc: modrm(d, 0); i->op = pfx == 2 ? O_TZCNT : O_BSF; dst_g(d, os); src_e(d, os); return true;
    case 0xbd: modrm(d, 0); i->op = pfx == 2 ? O_LZCNT : O_BSR; dst_g(d, os); src_e(d, os); return true;
    case 0xc3: modrm(d, 0); i->op = O_MOV; dst_e(d, os); src_g(d, os); return i->dk == K_M;
    case 0xc7: modrm(d, 0); if ((d->reg & 7) != 1 || d->mod == 3) return false; i->op = O_CMPXCHG16; i->dk = K_M; i->size = d->rex & 8 ? 8 : 4; i->msize = 2 * i->size; return true;
    case 0x38:
        o = take(d, 1);
        if (o == 0xf0 || o == 0xf1) {
            modrm(d, 0);
            if (pfx == 3) { int z = o == 0xf0 ? 1 : os; i->op = O_CRC32; i->size = z; dst_g(d, 8); src_e(d, z); return true; }
            i->op = O_MOVBE; if (o == 0xf0) dst_g(d, os), src_e(d, os); else dst_e(d, os), src_g(d, os); return d->mod != 3;
        }
        return sse(d, 2, o, pfx);
    case 0x3a: o = take(d, 1); return sse(d, 3, o, pfx);
    }
    return sse(d, 1, o, pfx);
}

bool decode(const u8 *code, u64 rip, Insn *i) {
    *i = (Insn){ .base = NOREG, .index = NOREG };
    D d = { .p = code, .start = code, .rip = rip, .i = i };
    int rep = 0;
    u8 o;
    for (;; ) {
        o = take(&d, 1);
        if (o == 0x66) d.o16 = 1;
        else if (o == 0x67) i->a32 = 1;
        else if (o == 0xf0) i->lock = 1;
        else if (o == 0xf2) rep = 3;
        else if (o == 0xf3) rep = 2;
        else if (o == 0x64) i->seg = SEG_FS;
        else if (o == 0x65) i->seg = SEG_GS;
        else if (o == 0x2e || o == 0x36 || o == 0x3e || o == 0x26) ;
        else break;
        if (d.p - code > 14) goto bad;
    }
    if (o >> 4 == 4) { d.rex = o | 0x40; o = take(&d, 1); }
    int W = d.rex >> 3 & 1, os = W ? 8 : d.o16 ? 2 : 4, iz = os == 8 ? 4 : os; // iz: cỡ hằng số
    int sz = o & 1 ? os : 1;
    i->size = os;
    i->rep = rep;
    if (o < 0x40 && (o & 7) < 6) {
        i->op = O_ADD + (o >> 3); i->size = sz;
        switch (o & 7) {
        case 0: case 1: modrm(&d, 0); dst_e(&d, sz); src_g(&d, sz); break;
        case 2: case 3: modrm(&d, 0); dst_g(&d, sz); src_e(&d, sz); break;
        default: i->dk = K_R; i->d = RAX; i->sk = K_I; i->imm = takes(&d, sz == 1 ? 1 : iz);
        }
        goto ok;
    }
    if (o >= 0x50 && o < 0x60) { i->op = o < 0x58 ? O_PUSH : O_POP; i->size = d.o16 ? 2 : 8; i->dk = K_R; i->d = (o & 7) | (d.rex & 1) << 3; goto ok; }
    if (o >= 0x70 && o < 0x80) { i->op = O_JCC; i->cond = o & 15; i->imm = takes(&d, 1); i->imm += rip + (d.p - code); goto ok; }
    if (o >= 0x91 && o < 0x98) { i->op = O_XCHG; i->dk = i->sk = K_R; i->d = RAX; i->s = (o & 7) | (d.rex & 1) << 3; goto ok; }
    if (o >= 0xb0 && o < 0xb8) { i->op = O_MOV; i->size = 1; set_g(&d, &i->dk, &i->d, (o & 7) | (d.rex & 1) << 3, 1); i->sk = K_I; i->imm = take(&d, 1); goto ok; }
    if (o >= 0xb8 && o < 0xc0) { i->op = O_MOV; i->dk = K_R; i->d = (o & 7) | (d.rex & 1) << 3; i->sk = K_I; i->imm = take(&d, os); goto ok; }
    if (o >= 0xd8 && o < 0xe0) { modrm(&d, 0); i->op = O_X87; i->esc = o; if (d.mod != 3) i->dk = K_M; goto ok; }
    switch (o) {
    case 0x0f: { int pfx = rep ? rep : d.o16; if (!two_byte(&d, pfx, os)) goto bad; break; }
    case 0x63: modrm(&d, 0); i->op = O_MOVSX; dst_g(&d, os); src_e(&d, 4); break;
    case 0x68: i->op = O_PUSH; i->size = d.o16 ? 2 : 8; i->dk = K_I; i->imm = takes(&d, d.o16 ? 2 : 4); break;
    case 0x6a: i->op = O_PUSH; i->size = d.o16 ? 2 : 8; i->dk = K_I; i->imm = takes(&d, 1); break;
    case 0x69: modrm(&d, iz); i->op = O_IMUL3; dst_g(&d, os); src_e(&d, os); i->imm = takes(&d, iz); break;
    case 0x6b: modrm(&d, 1); i->op = O_IMUL3; dst_g(&d, os); src_e(&d, os); i->imm = takes(&d, 1); break;
    case 0x80: case 0x81: case 0x83: { int n = o == 0x81 ? iz : 1; modrm(&d, n); i->op = O_ADD + (d.reg & 7); i->size = sz; dst_e(&d, sz); i->sk = K_I; i->imm = takes(&d, n); break; }
    case 0x84: case 0x85: modrm(&d, 0); i->op = O_TEST; i->size = sz; dst_e(&d, sz); src_g(&d, sz); break;
    case 0x86: case 0x87: modrm(&d, 0); i->op = O_XCHG; i->size = sz; dst_e(&d, sz); src_g(&d, sz); if (i->dk == K_M) i->lock = 1; break;
    case 0x88: case 0x89: modrm(&d, 0); i->op = O_MOV; i->size = sz; dst_e(&d, sz); src_g(&d, sz); break;
    case 0x8a: case 0x8b: modrm(&d, 0); i->op = O_MOV; i->size = sz; dst_g(&d, sz); src_e(&d, sz); break;
    case 0x8d: modrm(&d, 0); if (d.mod == 3) goto bad; i->op = O_LEA; dst_g(&d, os); i->sk = K_M; i->seg = 0; break;
    case 0x8f: modrm(&d, 0); i->op = O_POP; i->size = d.o16 ? 2 : 8; dst_e(&d, i->size); break;
    case 0x90: i->op = O_NOP; if (d.rex & 1) { i->op = O_XCHG; i->dk = i->sk = K_R; i->d = RAX; i->s = R8; } break;
    case 0x98: i->op = O_CBW; break;
    case 0x99: i->op = O_CWD; break;
    case 0x9b: i->op = O_NOP; break;
    case 0x9c: i->op = O_PUSHF; i->size = 8; break;
    case 0x9d: i->op = O_POPF; i->size = 8; break;
    case 0x9e: i->op = O_SAHF; break;
    case 0x9f: i->op = O_LAHF; break;
    case 0xa0: case 0xa1: i->op = O_MOV; i->size = i->msize = sz; i->dk = K_R; i->d = RAX; i->sk = K_M; i->disp = take(&d, i->a32 ? 4 : 8); break;
    case 0xa2: case 0xa3: i->op = O_MOV; i->size = i->msize = sz; i->sk = K_R; i->s = RAX; i->dk = K_M; i->disp = take(&d, i->a32 ? 4 : 8); break;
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
    case 0xc9: i->op = O_LEAVE; break;
    case 0xcc: i->op = O_INT3; break;
    case 0xcd: i->op = O_UD2; i->imm = take(&d, 1); break;
    case 0xd7: i->op = O_XLAT; break;
    case 0xe0: case 0xe1: case 0xe2: case 0xe3: i->op = o == 0xe3 ? O_JRCXZ : o == 0xe2 ? O_LOOP : o == 0xe1 ? O_LOOPE : O_LOOPNE; i->imm = takes(&d, 1); i->imm += rip + (d.p - code); break;
    case 0xe8: i->op = O_CALL; i->sk = K_I; i->size = 8; i->imm = takes(&d, 4); i->imm += rip + (d.p - code); break;
    case 0xe9: i->op = O_JMP; i->sk = K_I; i->imm = takes(&d, 4); i->imm += rip + (d.p - code); break;
    case 0xeb: i->op = O_JMP; i->sk = K_I; i->imm = takes(&d, 1); i->imm += rip + (d.p - code); break;
    case 0xf4: i->op = O_NATIVE; i->imm = take(&d, 4); break; // HLT cộng số thứ tự: cửa vào Windows API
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
        if (g == 2 || g == 4) { i->op = g == 2 ? O_CALL : O_JMP; i->size = 8; src_e(&d, 8); break; }
        if (g == 6) { i->op = O_PUSH; i->size = d.o16 ? 2 : 8; dst_e(&d, i->size); break; }
        goto bad;
    }
    default: goto bad;
    }
ok:
    i->len = d.p - code;
    return true;
bad:
    i->op = O_BAD;
    i->len = d.p - code;
    return false;
}
