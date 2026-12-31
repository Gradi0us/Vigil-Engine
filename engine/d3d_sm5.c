// Dịch shader DXBC (SHDR, SHEX, mức 4.0 tới 5.1) sang SPIR-V 1.6 cho Vulkan 1.3. Định dạng token: d3d11TokenizedProgramFormat.hpp và đặc tả D3D11.3 của Microsoft.
// Thanh ghi D3D không có kiểu, nên mọi thanh ghi ở đây là uvec4 và chỉ đổi kiểu ngay tại lệnh dùng nó: không lệnh nào đụng tới bit của NaN.
// Mỗi shader thành một hàm thân (HS: mỗi pha một hàm), main chỉ chép đầu vào, gọi thân, rồi chép đầu ra.
#include "d3d_spv.h"
#include <stdarg.h>

enum { // mã lệnh
    OP_ADD, OP_AND, OP_BREAK, OP_BREAKC, OP_CALL, OP_CALLC, OP_CASE, OP_CONTINUE, OP_CONTINUEC, OP_CUT, OP_DEFAULT, OP_DERIV_RTX, OP_DERIV_RTY, OP_DISCARD, OP_DIV, OP_DP2, OP_DP3, OP_DP4, OP_ELSE, OP_EMIT, OP_EMITTHENCUT,
    OP_ENDIF, OP_ENDLOOP, OP_ENDSWITCH, OP_EQ, OP_EXP, OP_FRC, OP_FTOI, OP_FTOU, OP_GE, OP_IADD, OP_IF, OP_IEQ, OP_IGE, OP_ILT, OP_IMAD, OP_IMAX, OP_IMIN, OP_IMUL, OP_INE, OP_INEG, OP_ISHL, OP_ISHR, OP_ITOF, OP_LABEL, OP_LD, OP_LD_MS,
    OP_LOG, OP_LOOP, OP_LT, OP_MAD, OP_MIN, OP_MAX, OP_CUSTOMDATA, OP_MOV, OP_MOVC, OP_MUL, OP_NE, OP_NOP, OP_NOT, OP_OR, OP_RESINFO, OP_RET, OP_RETC, OP_ROUND_NE, OP_ROUND_NI, OP_ROUND_PI, OP_ROUND_Z, OP_RSQ,
    OP_SAMPLE, OP_SAMPLE_C, OP_SAMPLE_C_LZ, OP_SAMPLE_L, OP_SAMPLE_D, OP_SAMPLE_B, OP_SQRT, OP_SWITCH, OP_SINCOS, OP_UDIV, OP_ULT, OP_UGE, OP_UMUL, OP_UMAD, OP_UMAX, OP_UMIN, OP_USHR, OP_UTOF, OP_XOR,
    OP_DCL_RESOURCE, OP_DCL_CB, OP_DCL_SAMPLER, OP_DCL_INDEX_RANGE, OP_DCL_GS_TOPO, OP_DCL_GS_PRIM, OP_DCL_GS_MAX, OP_DCL_INPUT, OP_DCL_INPUT_SGV, OP_DCL_INPUT_SIV, OP_DCL_INPUT_PS, OP_DCL_INPUT_PS_SGV, OP_DCL_INPUT_PS_SIV,
    OP_DCL_OUTPUT, OP_DCL_OUTPUT_SGV, OP_DCL_OUTPUT_SIV, OP_DCL_TEMPS, OP_DCL_XTEMP, OP_DCL_FLAGS, OP_RES0, OP_LOD, OP_GATHER4, OP_SAMPLE_POS, OP_SAMPLE_INFO, OP_RES1,
    OP_HS_DECLS, OP_HS_CP, OP_HS_FORK, OP_HS_JOIN, OP_EMIT_S, OP_CUT_S, OP_EMITTHENCUT_S, OP_FCALL, OP_BUFINFO, OP_DDX_COARSE, OP_DDX_FINE, OP_DDY_COARSE, OP_DDY_FINE, OP_GATHER4_C, OP_GATHER4_PO, OP_GATHER4_PO_C,
    OP_RCP, OP_F32TOF16, OP_F16TOF32, OP_UADDC, OP_USUBB, OP_COUNTBITS, OP_FIRSTBIT_HI, OP_FIRSTBIT_LO, OP_FIRSTBIT_SHI, OP_UBFE, OP_IBFE, OP_BFI, OP_BFREV, OP_SWAPC,
    OP_DCL_STREAM, OP_DCL_FBODY, OP_DCL_FTABLE, OP_DCL_IFACE, OP_DCL_CP_IN, OP_DCL_CP_OUT, OP_DCL_DOMAIN, OP_DCL_PART, OP_DCL_TESS_PRIM, OP_DCL_MAXTESS, OP_DCL_FORK_N, OP_DCL_JOIN_N, OP_DCL_GROUP,
    OP_DCL_UAV_TYPED, OP_DCL_UAV_RAW, OP_DCL_UAV_STRUCT, OP_DCL_TGSM_RAW, OP_DCL_TGSM_STRUCT, OP_DCL_RES_RAW, OP_DCL_RES_STRUCT, OP_LD_UAV, OP_STORE_UAV, OP_LD_RAW, OP_STORE_RAW, OP_LD_STRUCT, OP_STORE_STRUCT,
    OP_A_AND, OP_A_OR, OP_A_XOR, OP_A_CMP, OP_A_IADD, OP_A_IMAX, OP_A_IMIN, OP_A_UMAX, OP_A_UMIN, OP_ALLOC, OP_CONSUME, OP_I_IADD, OP_I_AND, OP_I_OR, OP_I_XOR, OP_I_EXCH, OP_I_CMP, OP_I_IMAX, OP_I_IMIN, OP_I_UMAX, OP_I_UMIN, OP_SYNC,
    OP_DADD, OP_DMAX, OP_DMIN, OP_DMUL, OP_DEQ, OP_DGE, OP_DLT, OP_DNE, OP_DMOV, OP_DMOVC, OP_DTOF, OP_FTOD, OP_EVAL_SNAPPED, OP_EVAL_SAMPLE, OP_EVAL_CENTROID, OP_DCL_GS_INST, OP_ABORT, OP_DEBUG_BREAK, OP_RES2,
    OP_DDIV, OP_DFMA, OP_DRCP, OP_MSAD, OP_DTOI, OP_DTOU, OP_ITOD, OP_UTOD, OP_RES3, OP_GATHER4_F, OP_GATHER4_C_F, OP_GATHER4_PO_F, OP_GATHER4_PO_C_F, OP_LD_F, OP_LD_MS_F, OP_LD_UAV_F, OP_LD_RAW_F, OP_LD_STRUCT_F,
    OP_SAMPLE_L_F, OP_SAMPLE_C_LZ_F, OP_SAMPLE_F, OP_SAMPLE_B_F, OP_SAMPLE_D_F, OP_SAMPLE_C_F, OP_MAPPED, OP_COUNT
};
_Static_assert(OP_MOV == 54 && OP_XOR == 87 && OP_DCL_TEMPS == 104 && OP_HS_DECLS == 113 && OP_SWAPC == 142 && OP_STORE_UAV == 164 && OP_SYNC == 190 && OP_DCL_GS_INST == 206 && OP_DDIV == 210 && OP_MAPPED == 234, "bảng mã lệnh lệch");
enum { // kiểu toán hạng
    R_TEMP, R_INPUT, R_OUTPUT, R_XTEMP, R_IMM32, R_IMM64, R_SAMPLER, R_RESOURCE, R_CB, R_ICB, R_LABEL, R_PRIMID, R_ODEPTH, R_NULL, R_RAST, R_OMASK, R_STREAM, R_FBODY, R_FTABLE, R_IFACE, R_FIN, R_FOUT,
    R_CPID, R_FORKID, R_JOINID, R_ICP, R_OCP, R_PATCH, R_DOMAIN, R_THIS, R_UAV, R_TGSM, R_TID, R_GID, R_TIDG, R_COVERAGE, R_TIDX, R_GSINST, R_ODEPTH_GE, R_ODEPTH_LE, R_CYCLE, R_OSTENCIL, R_INNERCOV
};
enum { F_, I_, U_, B_ };                            // kiểu của giá trị
enum { V_POS = 1, V_CLIP, V_CULL, V_LAYER, V_VPORT, V_VERTEX, V_PRIM, V_INST, V_FRONT, V_SAMPLE, V_QU0, V_QV0, V_QU1, V_QV1, V_QIU, V_QIV, V_TU, V_TV, V_TW, V_TI, V_DETAIL, V_DENSITY }; // D3D_SIV
enum { XO_DEPTH = 40, XO_MASK, XO_STENCIL, XO_N };  // chỗ riêng trong bộ thanh ghi ra cho oDepth, oMask, oStencilRef

typedef struct { u8 type, comps, mode, mask, swz[4], mod, dim; bool nonuni; struct { u32 imm; int rel; } ix[3]; u32 val[4]; } Opnd; // rel: số thứ tự toán hạng chỉ số, -1 nếu không có
typedef struct { u16 op; u8 n; u32 ctl; int first; u32 tail, ntail, method; i8 off[3]; } Ins; // tail: các từ nằm sau toán hạng của lệnh khai báo
typedef struct { ShRes r; ShLoc loc, cloc, oloc, coloc; u32 id, var, obj, cvar, ovar, covar; bool glc, atomic, off, coff; } Res; // obj: kiểu đối tượng trong descriptor. oloc, coloc: chỗ để số byte lệch của buffer và của bộ đếm, khi off, coff
typedef struct { int n, st; bool arr; u32 var, *one; } RF; // bộ thanh ghi: mỗi thanh ghi một biến, hoặc một mảng khi có chỉ số động
typedef struct { int kind, from, to; u32 temps, inst, fn; } Phase;
typedef struct { u8 reg, mask, siv, stream; } OutDecl;
typedef struct { u32 id, stride, count, var; bool st; } Tgsm;

typedef struct C {
    Spv m; const ShOpts *o; Shader *out; const u32 *tok; u32 ntok; bool bad, sm51, nc, dead;
    Ins *ins; int nins, cins; Opnd *op; int nop, cop;
    u32 so_base, so_n, so_cut;
    int stage; Res *res; int nres; Phase ph[64]; int nph; bool has_label;
    RF r, v, vo, pc, x[64]; u8 xdef[64]; bool ldef[256]; Tgsm g[64]; u32 g_n;
    u32 *icb, nicb, icbvar; u32 *iface; int niface, ciface; u32 bi[64][2]; int nbi;
    u32 invar[32], in_mode[32], in_mask[32]; u8 in_siv[32][4]; u32 nvert; u32 ovar[4][32], out_mask[4][32]; OutDecl od[128]; int nod; u32 patch_var[32], patch_mask; u8 psiv[32][4];
    bool v_dyn, o_dyn, pc_dyn, va_dyn, in_cp; u32 va; u32 clipn, culln, clipv, cullv, posv, layerv, vportv, ptv, sprim;
    u32 t_sbuf, t_cbuf, pcv, main_fn, phinst, maxtess, streams; bool uav_sync, refactor, ps_depth, ps_mask, ps_stencil; int depth_kind;
    u32 label[256], has[2], gs_inst; u8 intype[32], outtype[8]; struct { u8 stream, reg, start, count; u32 var; } xo[128]; int nxo;
} C;

bool spv_done(u32 **code, size_t *words, const ShOpts *o); // d3d_spvopt.c
static bool fail(C *c, const char *fmt, ...) {
    if (!c->bad) { va_list a; va_start(a, fmt); vsnprintf(c->out->err, sizeof c->out->err, fmt, a); va_end(a); }
    c->bad = true; return false;
}

// ---- hộp DXBC và chữ ký ----
static u32 rd32(const u8 *p) { u32 v; memcpy(&v, p, 4); return v; }
const u8 *dxbc_chunk(const void *blob, size_t size, const char *tag, u32 *len) {
    const u8 *b = blob; if (len) *len = 0;
    if (!b || size < 32 || memcmp(b, "DXBC", 4)) return NULL;
    u32 total = rd32(b + 24), n = rd32(b + 28); if (total < size && total >= 32) size = total;
    if (n > (size - 32) / 4) return NULL;
    for (u32 k = 0; k < n; k++) {
        u32 at = rd32(b + 32 + 4 * k); if (at > size || size - at < 8 || memcmp(b + at, tag, 4)) continue;
        u32 l = rd32(b + at + 4); if (l > size - at - 8) return NULL;
        if (len) *len = l;
        return b + at + 8;
    }
    return NULL;
}
int dxbc_signature(const u8 *p, u32 len, const char *tag, ShElem *out, int max) {
    if (!p || len < 8) return -1;
    u32 n = rd32(p), step = tag[3] == '1' ? 32 : tag[3] == '5' ? 28 : 24, at = 8, skip = step == 24 ? 0 : 4;
    if (rd32(p + 4) >= 8 && rd32(p + 4) < len) at = rd32(p + 4);
    if (n > (len - at) / step) return -1;
    if ((int)n > max) n = (u32)max;
    for (u32 k = 0; k < n; k++) {
        const u8 *e = p + at + k * step + skip; ShElem *o = &out[k]; memset(o, 0, sizeof *o);
        u32 name = rd32(e); if (name >= len) return -1;
        size_t l = strnlen((const char *)p + name, len - name); if (l == len - name) return -1;
        if (l >= sizeof o->name) l = sizeof o->name - 1;
        memcpy(o->name, p + name, l);
        if (skip) o->stream = (u8)rd32(e - 4);
        u32 t = rd32(e + 12), reg = rd32(e + 16); o->index = (u8)rd32(e + 4); o->sysval = (u8)rd32(e + 8); o->reg = reg > 255 ? 255 : (u8)reg; o->mask = e[20] & 15; o->used = e[21] & 15;
        o->type = (u8)(t >= 4 && t <= 6 ? t - 3 : t);                          // 16 bit nằm trong thanh ghi 32 bit ở DXBC
        if (!o->sysval) { // trình dịch cũ để trống số của PS
            if (!strcasecmp(o->name, "SV_Target")) o->sysval = 64; else if (!strcasecmp(o->name, "SV_Depth")) o->sysval = 65; else if (!strcasecmp(o->name, "SV_Coverage")) o->sysval = 66;
            else if (!strcasecmp(o->name, "SV_DepthGreaterEqual")) o->sysval = 67; else if (!strcasecmp(o->name, "SV_DepthLessEqual")) o->sysval = 68; else if (!strcasecmp(o->name, "SV_StencilRef")) o->sysval = 69;
        }
    }
    return (int)n;
}
void shader_free(Shader *s) { if (!s) return; free(s->code); free(s->res); memset(s, 0, sizeof *s); }

// Chỉ ghép VS trực tiếp với PS. Giữ nội suy Vulkan khi cần đánh giá lại tại điểm khác.
u32 dxbc_linear_mask(const void *blob, size_t size) {
    u32 bytes, mask = 0, other = 0;
    if (!blob || dxbc_chunk(blob, size, "DXIL", &bytes)) return 0;
    const u8 *p = dxbc_chunk(blob, size, "SHEX", &bytes);
    if (!p) p = dxbc_chunk(blob, size, "SHDR", &bytes);
    if (!p || bytes < 8 || rd32(p) >> 16 || rd32(p+4) != bytes/4) return 0;
    for (u32 i = 2; i < bytes/4;) {
        const u8 *a = p + 4*i;
        u32 t = rd32(a), op = t & 2047, n = t >> 24 & 127;
        if (op == OP_CUSTOMDATA && i+1 < bytes/4) n = rd32(a+4);
        if (!n || n > bytes/4-i || op == OP_EVAL_SNAPPED || op == OP_EVAL_SAMPLE || op == OP_EVAL_CENTROID) return 0;
        if (op >= OP_DCL_INPUT_PS && op <= OP_DCL_INPUT_PS_SIV) {
            if (n < 3 || t >> 31 || (rd32(a+4) & 0xfffff000u) != 0x00101000 || rd32(a+8) >= 32) return 0;
            u32 bit = 1u << rd32(a+8);
            if (op == OP_DCL_INPUT_PS && (t >> 11 & 15) == 4) mask |= bit;
            else other |= bit;
        }
        i += n;
    }
    return mask & ~other;
}

// Chỉ đổi cả thanh ghi nếu VS ghi đúng kênh float mà PS đọc.
bool dxbc_linear_pair(const void *vs, size_t nv, const void *ps, size_t np, u32 mask) {
    if (!mask || dxbc_chunk(vs,nv,"DXIL",NULL)) return false;
    ShElem out[64], in[32];
    const char *tags[] = {"OSG1","OSG5","OSGN","ISG1","ISGN"};
    int no = -1, ni = -1;
    for (int i = 0; i < 5; i++) {
        bool vertex = i < 3;
        int *count = vertex ? &no : &ni;
        if (*count >= 0) continue;
        u32 len;
        const u8 *p = dxbc_chunk(vertex ? vs : ps,vertex ? nv : np,tags[i],&len);
        if (!p) continue;
        int limit = vertex ? 64 : 32;
        if (len < 8 || rd32(p) > (u32)limit) return false;
        *count = dxbc_signature(p,len,tags[i],vertex ? out : in,limit);
        if (*count < 0) return false;
    }
    bool position = false;
    u32 matched = 0;
    for (int j = 0; j < no; j++) {
        const ShElem *v = &out[j];
        if (v->sysval == V_POS && v->mask == 15 && !v->stream) position = true;
    }
    for (int i = 0; i < ni; i++) {
        const ShElem *p = &in[i];
        if (p->reg >= 32 || !(mask >> p->reg & 1)) continue;
        if (p->sysval || p->type != 3 || !p->mask) return false;
        int j = 0;
        for (; j < no; j++) {
            const ShElem *v = &out[j];
            if (!v->stream && !v->sysval && v->type == 3 && v->reg == p->reg &&
                v->index == p->index && !strcasecmp(v->name,p->name) &&
                (v->mask & p->mask) == p->mask && !(v->used & p->used)) break;
        }
        if (j == no) return false;
        matched |= 1u << p->reg;
    }
    return position && matched == mask;
}

bool dxbc_asks_samples(const void *blob, size_t size);
bool dxbc_asks_samples(const void *blob, size_t size) { // PS có hỏi số mẫu hay chỗ đặt mẫu của đích vẽ không
    u32 len = 0; const u8 *p = dxbc_chunk(blob, size, "SHEX", &len); if (!p) p = dxbc_chunk(blob, size, "SHDR", &len);
    for (u32 at = 8; p && at + 4 <= len;) {
        u32 t = rd32(p + at), op = t & 0x7ff, n = t >> 24 & 127; if (op == OP_CUSTOMDATA) n = at + 8 <= len ? rd32(p + at + 4) : 0;
        if (!n || n > (len - at) / 4) return false;
        if (op == OP_SAMPLE_INFO || op == OP_SAMPLE_POS) for (u32 k = 1; k < n; k++) { u32 o = rd32(p + at + 4 * k); if ((o >> 12 & 255) == R_RAST && !(o >> 20 & 3)) return true; }
        at += n * 4;
    }
    return false;
}

// ---- giải mã token ----
static int new_op(C *c) {
    if (c->nop == c->cop) { int cap = c->cop ? c->cop * 2 : 512; Opnd *n = realloc(c->op, (size_t)cap * sizeof *n); if (!n) { fail(c, "hết bộ nhớ"); return -1; } c->op = n; c->cop = cap; }
    memset(&c->op[c->nop], 0, sizeof *c->op); return c->nop++;
}
static bool rd_op(C *c, Opnd *o, u32 *at, u32 end, int depth) { // toán hạng con (chỉ số động) đi vào kho c->op
#define NEXT(v) do { if (*at >= end) return fail(c, "toán hạng cụt"); v = c->tok[(*at)++]; } while (0)
    u32 t; memset(o, 0, sizeof *o); for (int k = 0; k < 3; k++) o->ix[k].rel = -1;
    NEXT(t); if (depth > 3) return fail(c, "chỉ số lồng quá sâu");
    o->type = t >> 12 & 255; o->comps = t & 3; o->mode = t >> 2 & 3; o->dim = t >> 20 & 3; o->mask = 15;
    for (int k = 0; k < 4; k++) o->swz[k] = o->comps == 1 ? 0 : (u8)k;
    if (o->comps == 1) o->mask = 1;
    if (o->comps == 2) {
        if (o->mode == 0) o->mask = t >> 4 & 15;
        else if (o->mode == 1) for (int k = 0; k < 4; k++) o->swz[k] = t >> (4 + 2 * k) & 3;
        else for (int k = 0; k < 4; k++) o->swz[k] = t >> 4 & 3;
    } else if (o->comps == 3) return fail(c, "toán hạng có số thành phần lạ");
    for (u32 e = t; e >> 31;) { NEXT(e); if ((e & 63) == 1) { o->mod = e >> 6 & 3; o->nonuni = e >> 17 & 1; } }
    for (int d = 0; d < o->dim; d++) {
        u32 rep = t >> (22 + 3 * d) & 7;
        if (rep == 1 || rep == 4) { u32 hi; NEXT(hi); if (hi) return fail(c, "chỉ số 64 bit"); }
        if (rep == 0 || rep == 1 || rep == 3 || rep == 4) NEXT(o->ix[d].imm);
        if (rep > 4) return fail(c, "kiểu chỉ số lạ");
        if (rep >= 2) { Opnd sub; if (!rd_op(c, &sub, at, end, depth + 1)) return false; int k = new_op(c); if (k < 0) return false; c->op[k] = sub; o->ix[d].rel = k; }
    }
    if (o->type == R_IMM32) { int n = o->comps == 2 ? 4 : 1; for (int k = 0; k < n; k++) NEXT(o->val[k]); if (n == 1) o->val[1] = o->val[2] = o->val[3] = o->val[0]; }
    if (o->type == R_IMM64) { int n = o->comps == 2 ? 4 : 2; for (int k = 0; k < n; k++) NEXT(o->val[k]); if (n == 2) { o->val[2] = o->val[0]; o->val[3] = o->val[1]; } }
    return true;
#undef NEXT
}
static int dcl_ops(u32 op) { // số toán hạng của lệnh khai báo, -1 nếu là lệnh thường
    switch (op) {
        case OP_DCL_RESOURCE: case OP_DCL_CB: case OP_DCL_SAMPLER: case OP_DCL_INDEX_RANGE: case OP_DCL_INPUT: case OP_DCL_INPUT_SGV: case OP_DCL_INPUT_SIV: case OP_DCL_INPUT_PS: case OP_DCL_INPUT_PS_SGV: case OP_DCL_INPUT_PS_SIV:
        case OP_DCL_OUTPUT: case OP_DCL_OUTPUT_SGV: case OP_DCL_OUTPUT_SIV: case OP_DCL_STREAM: case OP_DCL_UAV_TYPED: case OP_DCL_UAV_RAW: case OP_DCL_UAV_STRUCT: case OP_DCL_TGSM_RAW: case OP_DCL_TGSM_STRUCT: case OP_DCL_RES_RAW: case OP_DCL_RES_STRUCT: return 1;
        case OP_DCL_GS_TOPO: case OP_DCL_GS_PRIM: case OP_DCL_GS_MAX: case OP_DCL_TEMPS: case OP_DCL_XTEMP: case OP_DCL_FLAGS: case OP_HS_DECLS: case OP_HS_CP: case OP_HS_FORK: case OP_HS_JOIN: case OP_DCL_FBODY: case OP_DCL_FTABLE: case OP_DCL_IFACE:
        case OP_DCL_CP_IN: case OP_DCL_CP_OUT: case OP_DCL_DOMAIN: case OP_DCL_PART: case OP_DCL_TESS_PRIM: case OP_DCL_MAXTESS: case OP_DCL_FORK_N: case OP_DCL_JOIN_N: case OP_DCL_GROUP: case OP_DCL_GS_INST: return 0;
    }
    return -1;
}
static bool parse(C *c) {
    u32 at = 2;
    while (at < c->ntok) {
        u32 t = c->tok[at], op = t & 0x7ff, len = t >> 24 & 127, p = at + 1;
        if (op == OP_CUSTOMDATA) {
            if (at + 1 >= c->ntok) return fail(c, "đoạn dữ liệu cụt");
            len = c->tok[at + 1]; if (len < 2 || len > c->ntok - at) return fail(c, "đoạn dữ liệu sai cỡ");
            if (t >> 11 == 3 && !c->icb) { c->nicb = (len - 2) / 4; c->icb = malloc(c->nicb * 16ul + 16); if (!c->icb) return fail(c, "hết bộ nhớ"); memcpy(c->icb, c->tok + at + 2, c->nicb * 16ul); }
            at += len; continue;
        }
        if (!len || len > c->ntok - at) return fail(c, "lệnh %u sai độ dài", op);
        if (op >= OP_COUNT) return fail(c, "mã lệnh lạ %u", op);
        if (c->nins == c->cins) { int cap = c->cins ? c->cins * 2 : 512; Ins *n = realloc(c->ins, (size_t)cap * sizeof *n); if (!n) return fail(c, "hết bộ nhớ"); c->ins = n; c->cins = cap; }
        Ins *i = &c->ins[c->nins]; memset(i, 0, sizeof *i); i->op = (u16)op; i->ctl = t;
        for (u32 e = t; e >> 31;) {
            if (p >= at + len) return fail(c, "lệnh mở rộng cụt");
            e = c->tok[p++]; if ((e & 63) == 1) for (int k = 0; k < 3; k++) i->off[k] = (i8)((i32)(e << (19 - 4 * k)) >> 28);
        }
        Opnd tmp[12]; int n = 0, want = dcl_ops(op); u32 end = at + len;
        if (op==OP_FCALL) { if (p==end) return fail(c,"thiếu số hàm"); i->method=c->tok[p++]; }
        while (p < end && (want < 0 || n < want)) { if (n == 12) return fail(c, "quá nhiều toán hạng"); if (!rd_op(c, &tmp[n], &p, end, 0)) return false; n++; }
        if (want > n) return fail(c, "khai báo thiếu toán hạng");
        i->first = c->nop; i->n = (u8)n; i->tail = p; i->ntail = end - p;
        for (int k = 0; k < n; k++) { int j = new_op(c); if (j < 0) return false; c->op[j] = tmp[k]; }
        c->nins++; at += len;
    }
    return true;
}

// ---- kiểu, hằng, phép chung ----
static u32 ty(C *c, int t, int n) { Spv *m = &c->m; return spv_vec(m, t == F_ ? spv_float(m, 32) : t == I_ ? spv_int(m, 32, true) : t == U_ ? spv_int(m, 32, false) : spv_bool(m), n); }
static u32 nul(C *c, u32 type) { return spv_unique(&c->m, SpvOpConstantNull, true, 1, &type); }
static u32 kvec(C *c, int t, int n, const u32 *bits) { // hằng vec theo bit
    u32 a[5]; a[0] = ty(c, t, n); for (int k = 0; k < n; k++) a[1 + k] = spv_const(&c->m, ty(c, t, 1), bits[k]);
    return n == 1 ? a[1] : spv_unique(&c->m, SpvOpConstantComposite, true, n + 1, a);
}
static u32 ku(C *c, int t, int n, u32 v) { return kvec(c, t, n, (u32[]){ v, v, v, v }); }
static u32 kf(C *c, int n, float f) { u32 b; memcpy(&b, &f, 4); return ku(c, F_, n, b); }
static u32 cast(C *c, u32 id, int from, int to, int n) { return from == to ? id : SPV_VAL(&c->m, SpvOpBitcast, ty(c, to, n), id); }
static u32 splat(C *c, u32 id, int t, int n) { return n == 1 ? id : spv_val(&c->m, SpvOpCompositeConstruct, ty(c, t, n), n, (u32[]){ id, id, id, id }); }
static u32 join(C *c, int t, int n, const u32 *a) { return n == 1 ? a[0] : spv_val(&c->m, SpvOpCompositeConstruct, ty(c, t, n), n, a); }
static u32 elem(C *c, u32 v, int t, int n, u32 k) { return n == 1 ? v : SPV_VAL(&c->m, SpvOpCompositeExtract, ty(c, t, 1), v, k); }
static u32 op2(C *c, int op, int t, int n, u32 a, u32 b) { return SPV_VAL(&c->m, op, ty(c, t, n), a, b); }
static u32 fop(C *c, int op, int n, u32 a, u32 b) { u32 v = op2(c, op, F_, n, a, b); if (c->nc) SPV_DECO(&c->m, v, SpvDecorationNoContraction); return v; }
static u32 sel(C *c, int t, int n, u32 cond, u32 a, u32 b) { return SPV_VAL(&c->m, SpvOpSelect, ty(c, t, n), cond, a, b); }
static u32 load(C *c, u32 type, u32 ptr) { return SPV_VAL(&c->m, SpvOpLoad, type, ptr); }
static void store(C *c, u32 ptr, u32 v) { SPV_OP(&c->m, SPV_CODE, SpvOpStore, ptr, v); }
static void label(C *c, u32 id) { SPV_OP(&c->m, SPV_CODE, SpvOpLabel, id); }
static void jump(C *c, u32 id) { SPV_OP(&c->m, SPV_CODE, SpvOpBranch, id); }
static u32 pick(C *c, u32 v, int t, int n, const u8 *s) { // v là vec4
    if (n == 1) return elem(c, v, t, 4, s[0]);
    if (n == 4 && s[0] == 0 && s[1] == 1 && s[2] == 2 && s[3] == 3) return v;
    u32 a[6] = { v, v }; for (int k = 0; k < n; k++) a[2 + k] = s[k];
    return spv_val(&c->m, SpvOpVectorShuffle, ty(c, t, n), n + 2, a);
}
static void iface(C *c, u32 id) {
    if (c->niface == c->ciface) { int cap = c->ciface ? c->ciface * 2 : 64; u32 *n = realloc(c->iface, (size_t)cap * 4); if (!n) { fail(c, "hết bộ nhớ"); return; } c->iface = n; c->ciface = cap; }
    c->iface[c->niface++] = id;
}
static u32 gvar(C *c, int st, u32 type) { u32 v = spv_var(&c->m, st, type); iface(c, v); return v; }
static u32 pvar(C *c, u32 type) { // biến Private, khởi đầu bằng 0
    u32 z = nul(c, type), p = spv_ptr(&c->m, SpvStorageClassPrivate, type), id = spv_id(&c->m); SPV_OP(&c->m, SPV_GLOBALS, SpvOpVariable, p, id, SpvStorageClassPrivate, z); iface(c, id); return id;
}
static u32 tarr(C *c, u32 e, u32 n) { return SPV_TYPE(&c->m, SpvOpTypeArray, e, spv_u(&c->m, n)); }
static int bits4(u32 m) { return __builtin_popcount(m & 15); }

// ---- bộ thanh ghi ----
static bool rf_make(C *c, RF *f, int n, bool arr, int st) { // st Function: phải gọi ở đầu hàm
    u32 u4 = ty(c, U_, 4); f->n = n; f->arr = arr; f->st = st; f->var = 0; free(f->one); f->one = NULL; if (n <= 0) return true;
    if (arr) {
        u32 t = tarr(c, u4, (u32)n); if (st == SpvStorageClassPrivate) { f->var = pvar(c, t); return true; }
        u32 z = nul(c, t), p = spv_ptr(&c->m, st, t); f->var = spv_id(&c->m); SPV_OP(&c->m, SPV_CODE, SpvOpVariable, p, f->var, (u32)st, z); return true;
    }
    f->one = calloc((size_t)n, 4); if (!f->one) return fail(c, "hết bộ nhớ");
    if (st == SpvStorageClassFunction) { u32 z = nul(c, u4), p = spv_ptr(&c->m, st, u4); for (int k = 0; k < n; k++) { f->one[k] = spv_id(&c->m); SPV_OP(&c->m, SPV_CODE, SpvOpVariable, p, f->one[k], (u32)st, z); } }
    return true;
}
static u32 rf_ptr(C *c, RF *f, u32 imm, u32 rel) { // rel: id của phần động, 0 nếu không có
    if ((!rel && imm >= (u32)f->n) || f->n <= 0) { fail(c, "thanh ghi %u ngoài biên", imm); return 1; }
    u32 p = spv_ptr(&c->m, f->st, ty(c, U_, 4));
    if (!f->arr) { if (rel) { fail(c, "chỉ số động vào thanh ghi rời"); return 1; } if (!f->one[imm]) f->one[imm] = pvar(c, ty(c, U_, 4)); return f->one[imm]; }
    u32 i = spv_u(&c->m, imm); if (rel) { i = op2(c, SpvOpIAdd, U_, 1, rel, i); i = SPV_GLSL(&c->m, ty(c, U_, 1), GLSLstd450UMin, i, spv_u(&c->m, (u32)f->n - 1)); }
    return SPV_VAL(&c->m, SpvOpAccessChain, p, f->var, i);
}
static u32 builtin(C *c, int st, int bi, u32 type) { // biến BuiltIn, khai một lần
    for (int k = 0; k < c->nbi; k++) if (c->bi[k][0] == ((u32)bi | (u32)st << 16)) return c->bi[k][1];
    if (c->nbi == 64) { fail(c, "quá nhiều giá trị hệ thống"); return 1; }
    u32 v = gvar(c, st, type); SPV_DECO(&c->m, v, SpvDecorationBuiltIn, (u32)bi); c->bi[c->nbi][0] = (u32)bi | (u32)st << 16; c->bi[c->nbi++][1] = v;
    return v;
}
static u32 bi_flat(C *c, int st, int bi, u32 type) { int had = c->nbi; u32 v = builtin(c, st, bi, type); if (c->nbi != had && c->stage == SH_PS) SPV_DECO(&c->m, v, SpvDecorationFlat); return v; } // số nguyên vào PS phải là Flat
static u32 bi_in(C *c, int bi, int t, int n) { u32 T = ty(c, t, n), v = t == F_ ? builtin(c, SpvStorageClassInput, bi, T) : bi_flat(c, SpvStorageClassInput, bi, T); return cast(c, load(c, T, v), t, U_, n); }
static u32 pad4(C *c, u32 v, int n) { // uvecN -> uvec4
    if (n == 4) return v;
    if (n == 1) return splat(c, v, U_, 4);
    u32 z = ku(c, U_, 1, 0), a[4] = { v, z, z, z }; return spv_val(&c->m, SpvOpCompositeConstruct, ty(c, U_, 4), 5 - n, a);
}
static u32 so_ptr(C *c, u32 index) {
    Spv *m = &c->m;
    return SPV_VAL(m, SpvOpAccessChain, spv_ptr(m, SpvStorageClassStorageBuffer, ty(c, U_, 1)),
                   c->res[c->nres - 1].var, spv_u(m, 0), index);
}
static u32 so_at(C *c, u32 offset) {
    u32 u = ty(c, U_, 1);
    return so_ptr(c, op2(c, SpvOpIAdd, U_, 1, load(c, u, c->so_base), spv_u(&c->m, offset)));
}
static u32 push_ptr(C *c, u32 word);
static u32 vs_compute_vertex(C *c, u32 id) {
    // The last SRV contains packed index data. Non-indexed draws bind a
    // null descriptor and stride 0, so their only speculative read is word 0.
    Spv *m = &c->m;
    u32 u = ty(c, U_, 1);
    u32 off = load(c, u, push_ptr(c, spv_u(m, 0)));
    // Bit 0 requests strip-cut expansion. The index width itself is 0, 2 or 4.
    u32 stride = op2(c, SpvOpBitwiseAnd, U_, 1, load(c,u,push_ptr(c,spv_u(m,1))), spv_u(m,6));
    // Direct draws bind the null SRV here; indirect draws read StartIndexLocation
    // from the fourth word of the GPU-generated dispatch record.
    u32 ptr = SPV_VAL(m, SpvOpAccessChain, spv_ptr(m, SpvStorageClassStorageBuffer, u),
                      c->res[c->nres-2].var, spv_u(m, 0), spv_u(m, 3));
    id = op2(c, SpvOpIAdd, U_, 1, id, load(c, u, ptr));
    u32 at = op2(c, SpvOpIAdd, U_, 1, off, op2(c, SpvOpIMul, U_, 1, id, stride));
    u32 word = load(c, u, so_ptr(c, op2(c, SpvOpShiftRightLogical, U_, 1, at, spv_u(m, 2))));
    u32 shift = op2(c, SpvOpShiftLeftLogical, U_, 1, op2(c, SpvOpBitwiseAnd, U_, 1, at, spv_u(m, 2)), spv_u(m, 3));
    u32 half = op2(c, SpvOpBitwiseAnd, U_, 1, op2(c, SpvOpShiftRightLogical, U_, 1, word, shift), spv_u(m, 65535));
    u32 ix = sel(c, U_, 1, op2(c, SpvOpIEqual, B_, 1, stride, spv_u(m, 2)), half, word);
    return sel(c, U_, 1, op2(c, SpvOpIEqual, B_, 1, stride, spv_u(m, 0)), id, ix);
}
static u32 vs_instance(C *c) {
    u32 id=bi_in(c,SpvBuiltInGlobalInvocationId,U_,3);
    u32 groups=bi_in(c,SpvBuiltInNumWorkgroups,U_,3);
    u32 row=op2(c,SpvOpIMul,U_,1,elem(c,id,U_,3,2),elem(c,groups,U_,3,1));
    return op2(c,SpvOpIAdd,U_,1,row,elem(c,id,U_,3,1));
}
static u32 sysval(C *c, int siv) { // giá trị hệ thống một thành phần, uint
    Spv *m = &c->m;
    if (c->out->vs_uav_compute && (siv == V_VERTEX || siv == V_INST)) {
        if (siv==V_INST) return vs_instance(c);
        return vs_compute_vertex(c,elem(c,bi_in(c,SpvBuiltInGlobalInvocationId,U_,3),U_,3,0));
    }
    if (c->o->so_compute && (siv == V_PRIM || siv == V_VERTEX || siv == V_INST))
        return load(c, ty(c, U_, 1), so_at(c, siv == V_INST ? 1 : siv == V_PRIM ? 3 : 0));
    switch (siv) {
        case V_VERTEX: spv_cap(m, SpvCapabilityDrawParameters); return op2(c, SpvOpISub, U_, 1, bi_in(c, SpvBuiltInVertexIndex, I_, 1), bi_in(c, SpvBuiltInBaseVertex, I_, 1));
        case V_INST: spv_cap(m, SpvCapabilityDrawParameters); return op2(c, SpvOpISub, U_, 1, bi_in(c, SpvBuiltInInstanceIndex, I_, 1), bi_in(c, SpvBuiltInBaseInstance, I_, 1));
        case V_PRIM: if (c->stage == SH_VS || c->stage == SH_CS) break; if (c->stage == SH_PS) spv_cap(m, SpvCapabilityGeometry); return bi_in(c, SpvBuiltInPrimitiveId, I_, 1);
        case V_FRONT: return sel(c, U_, 1, load(c, spv_bool(m), builtin(c, SpvStorageClassInput, SpvBuiltInFrontFacing, spv_bool(m))), ku(c, U_, 1, ~0u), ku(c, U_, 1, 0));
        case V_SAMPLE: spv_cap(m, SpvCapabilitySampleRateShading); c->out->sample_rate = true; return bi_in(c, SpvBuiltInSampleId, I_, 1);
        case V_LAYER: spv_cap(m, SpvCapabilityShaderLayer); return bi_in(c, SpvBuiltInLayer, I_, 1);
        case V_VPORT: spv_cap(m, SpvCapabilityShaderViewportIndex); return bi_in(c, SpvBuiltInViewportIndex, I_, 1);
    }
    fail(c, "giá trị hệ thống %d ở đầu vào", siv); return ku(c, U_, 1, 0);
}

// ---- đọc toán hạng ----
static u32 src(C *c, const Opnd *o, int mask, int t);
static u32 rel_id(C *c, const Opnd *o, int d) { return o->ix[d].rel < 0 ? 0 : src(c, &c->op[o->ix[d].rel], 1, U_); }
static u32 idx_id(C *c, const Opnd *o, int d) { u32 r = rel_id(c, o, d), i = spv_u(&c->m, o->ix[d].imm); return !r ? i : o->ix[d].imm ? op2(c, SpvOpIAdd, U_, 1, r, i) : r; }
static u32 uadd(C *c, u32 a, u32 k) { return k ? op2(c, SpvOpIAdd, U_, 1, a, spv_u(&c->m, k)) : a; }
static Res *find_res(C *c, int cls, const Opnd *o) { for (int k = 0; k < c->nres; k++) if (c->res[k].r.cls == cls && c->res[k].id == o->ix[0].imm) return &c->res[k]; fail(c, "tài nguyên chưa khai báo (%d, %u)", cls, o->ix[0].imm); return NULL; }

static u32 push_ptr(C *c, u32 word) { // con trỏ tới một u32 trong push constant
    Spv *m = &c->m;
    if (!c->pcv) {
        u32 u = ty(c, U_, 1), a = spv_id(m), s = spv_id(m), n = c->out->vs_uav_compute ? (c->out->fetch_n ? 4u+(c->out->fetch_n<=VS_FETCH_INLINE ? 4u*c->out->fetch_n : 0u) : 2) : c->o->push_size / 4; if (!n) { fail(c, "không có push constant"); return 1; }
        SPV_OP(m, SPV_GLOBALS, SpvOpTypeArray, a, u, spv_u(m, n)); SPV_DECO(m, a, SpvDecorationArrayStride, 4);
        SPV_OP(m, SPV_GLOBALS, SpvOpTypeStruct, s, a); SPV_DECO(m, s, SpvDecorationBlock); SPV_DECO_M(m, s, 0, SpvDecorationOffset, 0); c->pcv = gvar(c, SpvStorageClassPushConstant, s);
    }
    return SPV_VAL(m, SpvOpAccessChain, spv_ptr(m, SpvStorageClassPushConstant, ty(c, U_, 1)), c->pcv, spv_u(m, 0), word);
}
static u32 push_u32(C *c, u32 off) { if (off / 4 >= c->o->push_size / 4) { fail(c, "ngoài push constant"); return 1; } return load(c, ty(c, U_, 1), push_ptr(c, spv_u(&c->m, off / 4))); }
static void nonuni(C *c, u32 id) { spv_cap(&c->m, SpvCapabilityShaderNonUniform); SPV_DECO(&c->m, id, SpvDecorationNonUniform); }
static u32 desc_ptr(C *c, const ShLoc *l, u32 var, u32 T, int st, const Opnd *o, u32 lower, int n, const u32 *more, u32 Tend) { // con trỏ tới descriptor (rồi đi tiếp n chỉ số more tới kiểu Tend)
    Spv *m = &c->m; u32 a[6]; int k = 0; a[k++] = var; bool nu = false;
    if (l->array) {
        u32 i = 0, k0 = l->index; if (c->sm51 && o) { k0 += o->ix[1].imm - lower; i = rel_id(c, o, 1); }
        if (l->offset >> 31) { u32 b = push_u32(c, l->offset & 0x7fffffff); i = i ? op2(c, SpvOpIAdd, U_, 1, i, b) : b; }
        i = i ? uadd(c, i, k0) : spv_u(m, k0);
        nu = o && (o->nonuni || (o->ix[1].rel >= 0 && c->op[o->ix[1].rel].nonuni)); if (nu) nonuni(c, i);
        a[k++] = i;
    } else if (c->sm51 && o && (o->ix[1].rel >= 0 || o->ix[1].imm != lower)) { fail(c, "mảng tài nguyên không có chỗ đặt dạng mảng"); return 1; }
    for (int j = 0; j < n; j++) a[k++] = more[j];
    if (k == 1) return var;
    u32 p = spv_val(m, SpvOpAccessChain, spv_ptr(m, st, n ? Tend : T), k, a); if (nu) nonuni(c, p);
    return p;
}
static u32 off_val(C *c, const Res *r, bool ctr, const Opnd *o) { // số từ phải cộng vào đầu buffer vì descriptor bị kéo xuống lề của driver; 0: không có. Chỉ số trong bảng tính y như chỉ số descriptor
    Spv *m = &c->m; const ShLoc *l = ctr ? &r->coloc : &r->oloc; u32 v; if (!(ctr ? r->coff : r->off)) return 0;
    if (l->how == LOC_PUSH) v = push_u32(c, l->offset);
    else {
        u32 i = 0, k0 = l->index; if (c->sm51 && o) { k0 += o->ix[1].imm - r->r.reg; i = rel_id(c, o, 1); }
        if (l->offset >> 31) { u32 b = push_u32(c, l->offset & 0x7fffffff); i = i ? op2(c, SpvOpIAdd, U_, 1, i, b) : b; }
        u32 u = ty(c, U_, 1); v = load(c, u, SPV_VAL(m, SpvOpAccessChain, spv_ptr(m, SpvStorageClassStorageBuffer, u), ctr ? r->covar : r->ovar, spv_u(m, 0), i ? uadd(c, i, k0) : spv_u(m, k0)));
    }
    return op2(c, SpvOpShiftRightLogical, U_, 1, v, spv_u(m, 2));
}
static u32 texel_at(C *c, const Res *r, const Opnd *o, u32 ix) { // buffer có định dạng: bảng độ lệch ghi số phần tử nhân 4. Chặn trước khi cộng để chỉ số ngoài biên không quay vòng về vùng đứng trước
    u32 v = r->r.dim == DIM_TBUF ? off_val(c, r, false, o) : 0; if (!v) return ix;
    return op2(c, SpvOpIAdd, I_, 1, SPV_VAL(&c->m, SpvOpBitcast, ty(c, I_, 1), SPV_GLSL(&c->m, ty(c, U_, 1), GLSLstd450UMin, SPV_VAL(&c->m, SpvOpBitcast, ty(c, U_, 1), ix), spv_u(&c->m, 0x3fffffff))), SPV_VAL(&c->m, SpvOpBitcast, ty(c, I_, 1), v));
}
static u32 desc_type(C *c, const ShLoc *l, const ShRes *r, u32 T) { // bọc T thành mảng descriptor nếu cần
    if (!l->array) return T;
    if (l->offset >> 31 || !r->count) { spv_cap(&c->m, SpvCapabilityRuntimeDescriptorArray); return SPV_TYPE(&c->m, SpvOpTypeRuntimeArray, T); }
    return tarr(c, T, l->index + r->count);
}
static u32 desc_var(C *c, const ShLoc *l, const ShRes *r, u32 T, int st) { u32 v = gvar(c, st, desc_type(c, l, r, T)); SPV_DECO(&c->m, v, SpvDecorationDescriptorSet, l->set); SPV_DECO(&c->m, v, SpvDecorationBinding, l->binding); return v; }
static u32 block_of(C *c, u32 e, u32 n, u32 stride) { // struct { e a[n] }, n = 0: không giới hạn
    Spv *m = &c->m; u32 a = spv_id(m), s = spv_id(m);
    if (n) SPV_OP(m, SPV_GLOBALS, SpvOpTypeArray, a, e, spv_u(m, n)); else SPV_OP(m, SPV_GLOBALS, SpvOpTypeRuntimeArray, a, e);
    SPV_DECO(m, a, SpvDecorationArrayStride, stride); SPV_OP(m, SPV_GLOBALS, SpvOpTypeStruct, s, a); SPV_DECO(m, s, SpvDecorationBlock); SPV_DECO_M(m, s, 0, SpvDecorationOffset, 0); return s;
}
static u32 addr_ptr(C *c, const ShLoc *l, u32 blk) { // địa chỉ GPU trong push constant -> con trỏ
    Spv *m = &c->m; spv_cap(m, SpvCapabilityPhysicalStorageBufferAddresses);
    if (!m->s[SPV_MODEL].n) SPV_OP(m, SPV_MODEL, SpvOpMemoryModel, SpvAddressingModelPhysicalStorageBuffer64, SpvMemoryModelGLSL450);
    u32 a = join(c, U_, 2, (u32[]){ push_u32(c, l->offset), push_u32(c, l->offset + 4) });
    return SPV_VAL(m, SpvOpBitcast, spv_ptr(m, SpvStorageClassPhysicalStorageBuffer, blk), a);
}
static u32 clamp_ix(C *c, u32 i, u32 n) { return SPV_GLSL(&c->m, ty(c, U_, 1), GLSLstd450UMin, i, spv_u(&c->m, n - 1)); }

static u32 load_cb(C *c, const Opnd *o) {
    Spv *m = &c->m; Res *r = find_res(c, RES_CBV, o); if (!r) return 1;
    int d = c->sm51 ? 2 : 1; u32 u4 = ty(c, U_, 4); if (o->dim != d + 1) { fail(c, "cbuffer sai số chiều"); return 1; }
    u32 n = r->r.size ? r->r.size : 4096; if (o->ix[d].rel < 0 && o->ix[d].imm >= n) return nul(c, u4);
    if (r->loc.how == LOC_PUSH) {
        u32 a[4], base = r->loc.offset / 4, lim = c->o->push_size / 4; if (o->ix[d].rel < 0) { for (u32 k = 0; k < 4; k++) { u32 w = base + 4 * o->ix[d].imm + k; a[k] = w < lim ? push_u32(c, w * 4) : ku(c, U_, 1, 0); } return join(c, U_, 4, a); }
        u32 i = op2(c, SpvOpIMul, U_, 1, idx_id(c, o, d), spv_u(m, 4)); for (u32 k = 0; k < 4; k++) { u32 w = uadd(c, i, base + k); a[k] = sel(c, U_, 1, op2(c, SpvOpULessThan, B_, 1, w, spv_u(m, lim)), load(c, ty(c, U_, 1), push_ptr(c, clamp_ix(c, w, lim ? lim : 1))), ku(c, U_, 1, 0)); }
        return join(c, U_, 4, a);
    }
    u32 i = idx_id(c, o, d);
    if (r->loc.how == LOC_ADDR) {
        if (!c->t_cbuf) c->t_cbuf = block_of(c, u4, 0, 16);
        u32 p = SPV_VAL(m, SpvOpAccessChain, spv_ptr(m, SpvStorageClassPhysicalStorageBuffer, u4), addr_ptr(c, &r->loc, c->t_cbuf), spv_u(m, 0), i); return SPV_VAL(m, SpvOpLoad, u4, p, SpvMemoryAccessAlignedMask, 16);
    }
    int st = n > 4096 ? SpvStorageClassStorageBuffer : SpvStorageClassUniform;
    if (o->ix[d].rel >= 0 && n <= 4096) i = clamp_ix(c, i, n);
    return load(c, u4, desc_ptr(c, &r->loc, r->var, r->obj, st, o, r->r.reg, 2, (u32[]){ spv_u(m, 0), i }, u4));
}
static u32 arr_in(C *c, const Opnd *o) { // v[đỉnh][thanh ghi] của GS, HS, DS
    Spv *m = &c->m; if (o->dim != 2) { fail(c, "đầu vào theo đỉnh phải có hai chỉ số"); return 1; }
    if (c->o->so_compute) return load(c, ty(c, U_, 4), rf_ptr(c, &c->v, o->ix[1].imm, rel_id(c, o, 1)));
    u32 vtx = o->ix[0].rel < 0 ? spv_u(m, o->ix[0].imm) : clamp_ix(c, idx_id(c, o, 0), c->nvert);
    if (o->ix[0].rel < 0 && o->ix[0].imm >= c->nvert) return nul(c, ty(c, U_, 4));
    if (o->ix[1].rel >= 0) return load(c, ty(c, U_, 4), SPV_VAL(m, SpvOpAccessChain, spv_ptr(m, SpvStorageClassPrivate, ty(c, U_, 4)), c->va, vtx, clamp_ix(c, idx_id(c, o, 1), 32)));
    u32 reg = o->ix[1].imm; if (reg >= 32 || !c->invar[reg]) { fail(c, "đầu vào v[][%u] chưa khai báo", reg); return 1; }
    return cast(c, load(c, ty(c, F_, 4), SPV_VAL(m, SpvOpAccessChain, spv_ptr(m, SpvStorageClassInput, ty(c, F_, 4)), c->invar[reg], vtx)), F_, U_, 4);
}
static u32 load_reg(C *c, const Opnd *o) { // cả thanh ghi, uvec4
    Spv *m = &c->m; u32 u4 = ty(c, U_, 4);
    switch (o->type) {
        case R_TEMP: return load(c, u4, rf_ptr(c, &c->r, o->ix[0].imm, rel_id(c, o, 0)));
        case R_XTEMP: if (o->ix[0].imm >= 64 || !c->xdef[o->ix[0].imm]) { fail(c, "x%u chưa khai báo", o->ix[0].imm); return 1; } return load(c, u4, rf_ptr(c, &c->x[o->ix[0].imm], o->ix[1].imm, rel_id(c, o, 1)));
        case R_INPUT: if (c->stage == SH_GS || c->stage == SH_HS) return arr_in(c, o); return load(c, u4, rf_ptr(c, &c->v, o->ix[0].imm, rel_id(c, o, 0)));
        case R_ICP: return arr_in(c, o);
        case R_OCP: {
            u32 reg = o->ix[1].imm; if (o->dim != 2 || reg >= 32 || !c->ovar[0][reg] || c->stage != SH_HS || o->ix[1].rel >= 0) { fail(c, "điểm điều khiển ra không hợp lệ"); return 1; }
            u32 n = c->out->cp_out ? c->out->cp_out : 1; return cast(c, load(c, ty(c, F_, 4), SPV_VAL(m, SpvOpAccessChain, spv_ptr(m, SpvStorageClassOutput, ty(c, F_, 4)), c->ovar[0][reg], clamp_ix(c, idx_id(c, o, 0), n))), F_, U_, 4);
        }
        case R_PATCH: return load(c, u4, rf_ptr(c, &c->pc, o->ix[0].imm, rel_id(c, o, 0)));
        case R_OUTPUT: { RF *f = c->stage == SH_HS && !c->in_cp ? &c->pc : &c->vo; return load(c, u4, rf_ptr(c, f, o->ix[0].imm, rel_id(c, o, 0))); }
        case R_CB: return load_cb(c, o);
        case R_ICB: {
            if (!c->nicb) { fail(c, "không có bảng hằng"); return 1; }
            if (o->ix[0].rel < 0) return o->ix[0].imm < c->nicb ? kvec(c, U_, 4, c->icb + 4 * o->ix[0].imm) : nul(c, u4);
            if (!c->icbvar) {
                u32 T = tarr(c, u4, c->nicb), *a = malloc((c->nicb + 1) * 4ul); if (!a) { fail(c, "hết bộ nhớ"); return 1; }
                for (u32 k = 0; k < c->nicb; k++) a[k + 1] = kvec(c, U_, 4, c->icb + 4 * k);
                u32 id = spv_id(m); spv_put(m, SPV_GLOBALS, (c->nicb + 3) << 16 | SpvOpConstantComposite); spv_put(m, SPV_GLOBALS, T); spv_put(m, SPV_GLOBALS, id); for (u32 k = 0; k < c->nicb; k++) spv_put(m, SPV_GLOBALS, a[k + 1]);
                free(a); u32 p = spv_ptr(m, SpvStorageClassPrivate, T); c->icbvar = spv_id(m); SPV_OP(m, SPV_GLOBALS, SpvOpVariable, p, c->icbvar, SpvStorageClassPrivate, id); iface(c, c->icbvar);
            }
            u32 i = idx_id(c, o, 0), v = load(c, u4, SPV_VAL(m, SpvOpAccessChain, spv_ptr(m, SpvStorageClassPrivate, u4), c->icbvar, clamp_ix(c, i, c->nicb)));
            return sel(c, U_, 4, splat(c, op2(c, SpvOpULessThan, B_, 1, i, spv_u(m, c->nicb)), B_, 4), v, nul(c, u4));
        }
        case R_PRIMID: return pad4(c, sysval(c, V_PRIM), 1);
        case R_CPID: return pad4(c, bi_in(c, SpvBuiltInInvocationId, I_, 1), 1);
        case R_GSINST: if (c->o->so_compute) return nul(c, u4); return pad4(c, bi_in(c, SpvBuiltInInvocationId, I_, 1), 1);
        case R_FORKID: case R_JOINID: if (!c->phinst) { fail(c, "số pha ngoài HS"); return 1; } return pad4(c, load(c, ty(c, U_, 1), c->phinst), 1);
        case R_DOMAIN: return pad4(c, bi_in(c, SpvBuiltInTessCoord, F_, 3), 3);
        case R_TID: return pad4(c, bi_in(c, SpvBuiltInGlobalInvocationId, U_, 3), 3);
        case R_GID: return pad4(c, bi_in(c, SpvBuiltInWorkgroupId, U_, 3), 3);
        case R_TIDG: return pad4(c, bi_in(c, SpvBuiltInLocalInvocationId, U_, 3), 3);
        case R_TIDX: return pad4(c, bi_in(c, SpvBuiltInLocalInvocationIndex, U_, 1), 1);
        case R_COVERAGE: case R_INNERCOV: {
            u32 T = tarr(c, ty(c, I_, 1), 1), v = bi_flat(c, SpvStorageClassInput, SpvBuiltInSampleMask, T);
            u32 x = load(c, ty(c, I_, 1), SPV_VAL(m, SpvOpAccessChain, spv_ptr(m, SpvStorageClassInput, ty(c, I_, 1)), v, spv_u(m, 0))); return pad4(c, cast(c, x, I_, U_, 1), 1);
        }
        case R_CYCLE: return nul(c, u4);
        case R_IMM32: case R_IMM64: return kvec(c, U_, 4, o->val);
    }
    fail(c, "không đọc được toán hạng kiểu %u", o->type); return 1;
}
static u32 src(C *c, const Opnd *o, int mask, int t) { // các thành phần trong mask, đã xoáy, đúng kiểu, đã áp dấu
    u8 s[4]; int n = 0; for (int k = 0; k < 4; k++) if (mask >> k & 1) s[n++] = o->swz[k];
    if (!n) { fail(c, "mặt nạ rỗng"); return 1; }
    u32 v;
    if (o->type == R_IMM32) { u32 b[4]; for (int k = 0; k < n; k++) b[k] = o->val[s[k]]; v = kvec(c, t, n, b); }
    else v = cast(c, pick(c, load_reg(c, o), U_, n, s), U_, t, n);
    if (o->mod & 2) v = SPV_GLSL(&c->m, ty(c, t, n), t == F_ ? GLSLstd450FAbs : GLSLstd450SAbs, v);
    if (o->mod & 1) v = SPV_VAL(&c->m, t == F_ ? SpvOpFNegate : SpvOpSNegate, ty(c, t, n), v);
    return v;
}
static u32 src_raw(C *c, const Opnd *o, int mask) { return o->mod ? cast(c, src(c, o, mask, F_), F_, U_, bits4((u32)mask)) : src(c, o, mask, U_); } // mov, movc: dấu là của số thực

// ---- ghi toán hạng ----
static void dst(C *c, const Opnd *o, u32 v, int t, bool sat) { // v: vecN, N = số thành phần của mặt nạ
    if (o->type == R_NULL || !o->mask) return;
    Spv *m = &c->m; int n = bits4(o->mask); u32 u4 = ty(c, U_, 4), p = 0;
    if (sat) v = SPV_GLSL(m, ty(c, F_, n), GLSLstd450NClamp, cast(c, v, t, F_, n), kf(c, n, 0), kf(c, n, 1)), t = F_;
    v = cast(c, v, t, U_, n);
    switch (o->type) {
        case R_TEMP: p = rf_ptr(c, &c->r, o->ix[0].imm, rel_id(c, o, 0)); break;
        case R_XTEMP: if (o->ix[0].imm >= 64 || !c->xdef[o->ix[0].imm]) { fail(c, "x%u chưa khai báo", o->ix[0].imm); return; } p = rf_ptr(c, &c->x[o->ix[0].imm], o->ix[1].imm, rel_id(c, o, 1)); break;
        case R_OUTPUT: { RF *f = c->stage == SH_HS && !c->in_cp ? &c->pc : &c->vo; if (f->n > 32 && o->ix[0].imm >= 32) { fail(c, "đầu ra o%u ngoài biên", o->ix[0].imm); return; } p = rf_ptr(c, f, o->ix[0].imm, rel_id(c, o, 0)); break; }
        case R_ODEPTH: case R_ODEPTH_GE: case R_ODEPTH_LE: p = rf_ptr(c, &c->vo, XO_DEPTH, 0); break;
        case R_OMASK: p = rf_ptr(c, &c->vo, XO_MASK, 0); break;
        case R_OSTENCIL: p = rf_ptr(c, &c->vo, XO_STENCIL, 0); break;
        default: fail(c, "không ghi được vào toán hạng kiểu %u", o->type); return;
    }
    if (n < 4) {
        u32 old = load(c, u4, p), a[6] = { old, v }; if (n == 1) { store(c, p, SPV_VAL(m, SpvOpCompositeInsert, u4, v, old, (u32)__builtin_ctz(o->mask))); return; }
        for (u32 k = 0, j = 4; k < 4; k++) a[2 + k] = o->mask >> k & 1 ? j++ : k;
        v = spv_val(m, SpvOpVectorShuffle, u4, 6, a);
    }
    store(c, p, v);
}

// ---- ảnh, buffer ----
typedef struct { int nd, dim; bool arr, ms, buf; } Shape;
static Shape shape(int d) {
    switch (d) {
        case DIM_TBUF: return (Shape){ 1, SpvDimBuffer, false, false, true };
        case DIM_1D: return (Shape){ 1, SpvDim1D, false, false, false }; case DIM_1DA: return (Shape){ 1, SpvDim1D, true, false, false };
        case DIM_2D: return (Shape){ 2, SpvDim2D, false, false, false }; case DIM_2DA: return (Shape){ 2, SpvDim2D, true, false, false };
        case DIM_2DMS: return (Shape){ 2, SpvDim2D, false, true, false }; case DIM_2DMSA: return (Shape){ 2, SpvDim2D, true, true, false };
        case DIM_3D: return (Shape){ 3, SpvDim3D, false, false, false }; case DIM_CUBE: return (Shape){ 3, SpvDimCube, false, false, false }; case DIM_CUBEA: return (Shape){ 3, SpvDimCube, true, false, false };
    }
    return (Shape){ 0, 0, false, false, false };
}
static int dim_of(u32 d) { static const u8 t[13] = { 0, DIM_TBUF, DIM_1D, DIM_2D, DIM_2DMS, DIM_3D, DIM_CUBE, DIM_1DA, DIM_2DA, DIM_2DMSA, DIM_CUBEA, DIM_RAW, DIM_STRUCT }; return d < 13 ? t[d] : 0; }
static bool is_nu(C *c, const Opnd *o) { return c->sm51 && (o->nonuni || (o->ix[1].rel >= 0 && c->op[o->ix[1].rel].nonuni)); }
static int comp_t(const Res *r) { return r->r.comp == 1 ? I_ : r->r.comp == 2 ? U_ : F_; }
static u32 img_ptr(C *c, Res *r, const Opnd *o) { return desc_ptr(c, &r->loc, r->var, r->obj, SpvStorageClassUniformConstant, o, r->r.reg, 0, NULL, 0); }
static u32 img_of(C *c, Res *r, const Opnd *o) { u32 v = load(c, r->obj, img_ptr(c, r, o)); if (is_nu(c, o)) nonuni(c, v); return v; }
static Res *tex_res(C *c, const Opnd *o) {
    if (o->type != R_RESOURCE && o->type != R_UAV) { fail(c, "toán hạng không phải ảnh"); return NULL; }
    Res *r = find_res(c, o->type == R_UAV ? RES_UAV : RES_SRV, o); if (r && !shape(r->r.dim).nd) { fail(c, "tài nguyên không phải ảnh"); return NULL; }
    return r;
}
static void put_res(C *c, const Opnd *d, const Opnd *res, u32 v, int t) { // v là vec4; xoáy theo toán hạng tài nguyên rồi ghi
    u8 s[4]; int n = 0; for (int k = 0; k < 4; k++) if (d->mask >> k & 1) s[n++] = res->comps == 2 ? res->swz[k] : (u8)k;
    if (n && d->type != R_NULL) dst(c, d, pick(c, v, t, n, s), t, false);
}
static u32 kof(C *c, const Ins *i, int n) { u32 a[3]; for (int k = 0; k < 3; k++) a[k] = (u32)(i32)i->off[k]; return kvec(c, I_, n, a); }

static void do_sample(C *c, const Ins *i, int op, Opnd **a, int n) {
    Spv *m = &c->m; bool po = op == OP_GATHER4_PO || op == OP_GATHER4_PO_C, gather = po || op == OP_GATHER4 || op == OP_GATHER4_C, cmp = op == OP_SAMPLE_C || op == OP_SAMPLE_C_LZ || op == OP_GATHER4_C || op == OP_GATHER4_PO_C;
    int k = po ? 3 : 2, need = k + 2 + (op == OP_SAMPLE_D ? 2 : op == OP_SAMPLE || op == OP_LOD || op == OP_GATHER4 || op == OP_GATHER4_PO ? 0 : 1); if (n < need) { fail(c, "lệnh lấy mẫu thiếu toán hạng"); return; }
    Res *r = tex_res(c, a[k]), *s = a[k + 1]->type == R_SAMPLER ? find_res(c, RES_SAMPLER, a[k + 1]) : NULL; if (!r || !s) { fail(c, "thiếu bộ lấy mẫu"); return; }
    Shape sh = shape(r->r.dim); if (sh.ms || sh.buf || r->r.cls != RES_SRV) { fail(c, "không lấy mẫu được loại ảnh này"); return; }
    u32 img = img_of(c, r, a[k]), sm = load(c, s->obj, desc_ptr(c, &s->loc, s->var, s->obj, SpvStorageClassUniformConstant, a[k + 1], s->r.reg, 0, NULL, 0)); bool nu = is_nu(c, a[k]) || is_nu(c, a[k + 1]);
    if (is_nu(c, a[k + 1])) nonuni(c, sm);
    u32 si = SPV_VAL(m, SpvOpSampledImage, SPV_TYPE(m, SpvOpTypeSampledImage, r->obj), img, sm); if (nu) nonuni(c, si);
    int nc = op == OP_LOD ? sh.nd : sh.nd + sh.arr, rt = comp_t(r); u32 co = src(c, a[1], (1 << nc) - 1, F_), dref = cmp ? src(c, a[k + 2], 1, F_) : 0;
    bool impl = c->stage == SH_PS;
    if (op == OP_LOD) { // x: mức đã kẹp, y: mức chưa kẹp
        u32 v = ku(c, F_, 2, 0); if (impl) { spv_cap(m, SpvCapabilityImageQuery); v = SPV_VAL(m, SpvOpImageQueryLod, ty(c, F_, 2), si, co); }
        put_res(c, a[0], a[k], pad4(c, cast(c, v, F_, U_, 2), 2), U_); return;
    }
    u32 w[16]; int q = 0; w[q++] = si; w[q++] = co;
    if (cmp) w[q++] = dref; else if (gather) w[q++] = spv_i(m, a[k + 1]->swz[0]);
    int at = q++; u32 bits = 0; int o;
    if (gather) o = cmp ? SpvOpImageDrefGather : SpvOpImageGather;
    else {
        bool lod = op == OP_SAMPLE_L || op == OP_SAMPLE_C_LZ || op == OP_SAMPLE_D || !impl;
        o = cmp ? (lod ? SpvOpImageSampleDrefExplicitLod : SpvOpImageSampleDrefImplicitLod) : lod ? SpvOpImageSampleExplicitLod : SpvOpImageSampleImplicitLod;
        if (op == OP_SAMPLE_D) { bits |= SpvImageOperandsGradMask; w[q++] = src(c, a[k + 2], (1 << sh.nd) - 1, F_); w[q++] = src(c, a[k + 3], (1 << sh.nd) - 1, F_); }
        else if (lod) { bits |= SpvImageOperandsLodMask; w[q++] = op == OP_SAMPLE_L ? src(c, a[k + 2], 1, F_) : spv_f(m, 0); }
        else if (op == OP_SAMPLE_B) { bits |= SpvImageOperandsBiasMask; w[q++] = src(c, a[k + 2], 1, F_); }
    }
    if (po) { // chỉ 6 bit thấp của độ dời có nghĩa
        spv_cap(m, SpvCapabilityImageGatherExtended); bits |= SpvImageOperandsOffsetMask; w[q++] = SPV_VAL(m, SpvOpBitFieldSExtract, ty(c, I_, 2), src(c, a[2], 3, I_), spv_u(m, 0), spv_u(m, 6));
    } else if ((i->off[0] || i->off[1] || i->off[2]) && sh.dim != SpvDimCube) { bits |= SpvImageOperandsConstOffsetMask; w[q++] = kof(c, i, sh.nd); }
    if (bits) w[at] = bits; else q = at;
    u32 v = spv_val(m, o, ty(c, cmp && !gather ? F_ : rt, cmp && !gather ? 1 : 4), q, w); if (cmp && !gather) { v = splat(c, v, F_, 4); rt = F_; }
    put_res(c, a[0], a[k], v, rt);
}
static void do_fetch(C *c, const Ins *i, int op, Opnd **a, int n) { // ld, ld_ms, ld_uav_typed
    Spv *m = &c->m; if (n < 3 + (op == OP_LD_MS)) { fail(c, "lệnh ld thiếu toán hạng"); return; }
    Res *r = tex_res(c, a[2]); if (!r) return;
    Shape sh = shape(r->r.dim); int nc = sh.nd + sh.arr, q = 0, rt = comp_t(r); u32 w[8], bits = 0; w[q++] = img_of(c, r, a[2]); w[q++] = texel_at(c, r, a[2], src(c, a[1], (1 << nc) - 1, I_));
    if (r->r.cls == RES_UAV) { put_res(c, a[0], a[2], SPV_VAL(m, SpvOpImageRead, ty(c, rt, 4), w[0], w[1]), rt); return; }
    int at = q++; if (sh.dim == SpvDimCube) { fail(c, "ld trên cube"); return; }
    if (!sh.buf && !sh.ms) { bits |= SpvImageOperandsLodMask; w[q++] = src(c, a[1], 8, I_); }
    if (!sh.buf && (i->off[0] || i->off[1] || i->off[2])) { bits |= SpvImageOperandsConstOffsetMask; w[q++] = kof(c, i, sh.nd); }
    if (sh.ms) { bits |= SpvImageOperandsSampleMask; w[q++] = op == OP_LD_MS ? src(c, a[3], 1, I_) : spv_i(m, 0); }
    if (bits) w[at] = bits; else q = at;
    put_res(c, a[0], a[2], spv_val(m, SpvOpImageFetch, ty(c, rt, 4), q, w), rt);
}
static void do_resinfo(C *c, const Ins *i, Opnd **a, int n) {
    Spv *m = &c->m; if (n < 3) { fail(c, "resinfo thiếu toán hạng"); return; }
    Res *r = tex_res(c, a[2]); if (!r) return;
    spv_cap(m, SpvCapabilityImageQuery); Shape sh = shape(r->r.dim); int nc = (sh.dim == SpvDimCube ? 2 : sh.nd) + sh.arr, nd = sh.dim == SpvDimCube ? 2 : sh.nd; u32 img = img_of(c, r, a[2]), sz, lev = spv_u(m, 1), e[4], z = spv_u(m, 0);
    if (r->r.cls == RES_UAV || sh.ms || sh.buf) sz = SPV_VAL(m, SpvOpImageQuerySize, ty(c, U_, nc), img);
    else {
        u32 l = src(c, a[1], 1, U_), ok; lev = SPV_VAL(m, SpvOpImageQueryLevels, ty(c, U_, 1), img); ok = op2(c, SpvOpULessThan, B_, 1, l, lev);
        sz = SPV_VAL(m, SpvOpImageQuerySizeLod, ty(c, U_, nc), img, sel(c, U_, 1, ok, l, z));
        for (int k = 0; k < nc; k++) { e[k] = elem(c, sz, U_, nc, (u32)k); if (k < nd) e[k] = sel(c, U_, 1, ok, e[k], z); }
        sz = join(c, U_, nc, e);
    }
    for (int k = 0; k < 4; k++) e[k] = k == 3 ? lev : k < nc ? elem(c, sz, U_, nc, (u32)k) : z;
    int how = i->ctl >> 11 & 3; if (how == 2) { put_res(c, a[0], a[2], join(c, U_, 4, e), U_); return; }
    for (int k = 0; k < 4; k++) { e[k] = SPV_VAL(m, SpvOpConvertUToF, ty(c, F_, 1), e[k]); if (how == 1 && k < nd) e[k] = op2(c, SpvOpFDiv, F_, 1, spv_f(m, 1), e[k]); }
    put_res(c, a[0], a[2], join(c, F_, 4, e), F_);
}
typedef struct { u32 base, words; int st; bool addr, nu; u32 stride, off; } Mem; // vùng nhớ u32[]: buffer raw, buffer structured, tgsm
static bool mem_of(C *c, const Opnd *o, Mem *x) {
    memset(x, 0, sizeof *x);
    if (o->type == R_TGSM) { u32 k = o->ix[0].imm; for (u32 j = 0; j < c->g_n; j++) if (c->g[j].id == k) { Tgsm *g = &c->g[j]; x->base = g->var; x->words = g->stride / 4 * g->count; x->st = SpvStorageClassWorkgroup; x->stride = g->st ? g->stride : 0; return true; } return fail(c, "g%u chưa khai báo", k); }
    if (o->type != R_RESOURCE && o->type != R_UAV) return fail(c, "toán hạng không phải buffer");
    Res *r = find_res(c, o->type == R_UAV ? RES_UAV : RES_SRV, o); if (!r) return false;
    if (r->r.dim != DIM_RAW && r->r.dim != DIM_STRUCT) return fail(c, "tài nguyên không phải buffer thô");
    x->stride = r->r.dim == DIM_STRUCT ? r->r.size : 0;
    if (r->loc.how == LOC_ADDR) { x->base = addr_ptr(c, &r->loc, c->t_sbuf); x->addr = true; x->st = SpvStorageClassPhysicalStorageBuffer; return true; }
    if (r->loc.how != LOC_SET) return fail(c, "buffer không nằm trong push constant được");
    x->base = desc_ptr(c, &r->loc, r->var, r->obj, SpvStorageClassStorageBuffer, o, r->r.reg, 0, NULL, 0); x->st = SpvStorageClassStorageBuffer; x->nu = is_nu(c, o); x->off = off_val(c, r, false, o); return true;
}
static u32 mem_ptr(C *c, const Mem *x, u32 word) {
    Spv *m = &c->m; u32 P = spv_ptr(m, x->st, ty(c, U_, 1)), p;
    if (x->st == SpvStorageClassWorkgroup) return SPV_VAL(m, SpvOpAccessChain, P, x->base, clamp_ix(c, word, x->words));
    if (x->off) word = op2(c, SpvOpIAdd, U_, 1, word, x->off);
    p = SPV_VAL(m, SpvOpAccessChain, P, x->base, spv_u(m, 0), word); if (x->nu) nonuni(c, p);
    return p;
}
static u32 shr2(C *c, u32 v) { return op2(c, SpvOpShiftRightLogical, U_, 1, v, spv_u(&c->m, 2)); }
static u32 word_at(C *c, const Mem *x, const Opnd *ix, const Opnd *off) { // vị trí từ đầu tiên. ix NULL: địa chỉ byte thẳng
    u32 o = off->type == R_IMM32 && !off->mod ? spv_u(&c->m, off->val[off->swz[0]] >> 2) : shr2(c, src(c, off, 1, U_)); if (!ix) return o;
    u32 b = op2(c, SpvOpIMul, U_, 1, src(c, ix, 1, U_), spv_u(&c->m, x->stride / 4)); return op2(c, SpvOpIAdd, U_, 1, b, o);
}
static void do_mem_load(C *c, Opnd **a, int n, bool st) { // ld_raw: dst, byte, src. ld_structured: dst, chỉ số, byte, src
    if (n < 3 + st) { fail(c, "lệnh đọc buffer thiếu toán hạng"); return; }
    Mem x; const Opnd *r = a[2 + st], *d = a[0]; if (!mem_of(c, r, &x)) return;
    u32 w = word_at(c, &x, st ? a[1] : NULL, a[1 + st]), e[4], got[4] = { 0 }; int q = 0;
    for (int k = 0; k < 4; k++) if (d->mask >> k & 1) {
        int s = r->comps == 2 ? r->swz[k] : k; if (!got[s]) { u32 p = mem_ptr(c, &x, uadd(c, w, (u32)s)); got[s] = x.addr ? SPV_VAL(&c->m, SpvOpLoad, ty(c, U_, 1), p, SpvMemoryAccessAlignedMask, 4) : load(c, ty(c, U_, 1), p); }
        e[q++] = got[s];
    }
    if (q) dst(c, d, join(c, U_, q, e), U_, false);
}
static void do_mem_store(C *c, Opnd **a, int n, bool st) { // store_raw: dst, byte, giá trị
    if (n < 3 + st) { fail(c, "lệnh ghi buffer thiếu toán hạng"); return; }
    Mem x; const Opnd *d = a[0]; if (!mem_of(c, d, &x) || !d->mask) return;
    u32 w = word_at(c, &x, st ? a[1] : NULL, a[1 + st]), v = src_raw(c, a[2 + st], d->mask); int cnt = bits4(d->mask), q = 0;
    for (int k = 0; k < 4; k++) if (d->mask >> k & 1) {
        u32 p = mem_ptr(c, &x, uadd(c, w, (u32)k)), e = elem(c, v, U_, cnt, (u32)q++);
        if (x.addr) SPV_OP(&c->m, SPV_CODE, SpvOpStore, p, e, SpvMemoryAccessAlignedMask, 4); else store(c, p, e);
    }
}
static void do_atomic(C *c, int op, Opnd **a, int n) {
    static const u16 so[] = { SpvOpAtomicAnd, SpvOpAtomicOr, SpvOpAtomicXor, SpvOpAtomicCompareExchange, SpvOpAtomicIAdd, SpvOpAtomicSMax, SpvOpAtomicSMin, SpvOpAtomicUMax, SpvOpAtomicUMin };
    static const u16 si[] = { SpvOpAtomicIAdd, SpvOpAtomicAnd, SpvOpAtomicOr, SpvOpAtomicXor, SpvOpAtomicExchange, SpvOpAtomicCompareExchange, SpvOpAtomicSMax, SpvOpAtomicSMin, SpvOpAtomicUMax, SpvOpAtomicUMin };
    Spv *m = &c->m; bool imm = op >= OP_I_IADD; int k = imm, o = imm ? si[op - OP_I_IADD] : so[op - OP_A_AND], t = U_; bool cas = o == SpvOpAtomicCompareExchange;
    if (n < k + 3 + cas) { fail(c, "lệnh nguyên tử thiếu toán hạng"); return; }
    u32 p, scope = spv_u(m, SpvScopeDevice), none = spv_u(m, 0); Res *r = a[k]->type == R_UAV ? find_res(c, RES_UAV, a[k]) : NULL; if (c->bad) return;
    if (r && shape(r->r.dim).nd) {
        Shape sh = shape(r->r.dim); t = comp_t(r); if (sh.ms || (t == F_ && o != SpvOpAtomicExchange)) { fail(c, "lệnh nguyên tử trên ảnh kiểu thực"); return; }
        u32 co = texel_at(c, r, a[k], src(c, a[k + 1], (1 << (sh.nd + sh.arr)) - 1, I_)); p = SPV_VAL(m, SpvOpImageTexelPointer, spv_ptr(m, SpvStorageClassImage, ty(c, t, 1)), img_ptr(c, r, a[k]), co, none); if (is_nu(c, a[k])) nonuni(c, p);
    } else {
        Mem x; if (!mem_of(c, a[k], &x)) return;
        const Opnd *ad = a[k + 1]; Opnd y = *ad; for (int j = 0; j < 4; j++) y.swz[j] = ad->swz[1]; // structured: (chỉ số, byte)
        p = mem_ptr(c, &x, x.stride ? word_at(c, &x, ad, &y) : word_at(c, &x, NULL, ad)); if (x.st == SpvStorageClassWorkgroup) scope = spv_u(m, SpvScopeWorkgroup);
    }
    u32 v = src(c, a[k + 2 + cas], 1, t), old = cas ? SPV_VAL(m, o, ty(c, t, 1), p, scope, none, none, v, src(c, a[k + 2], 1, t)) : SPV_VAL(m, o, ty(c, t, 1), p, scope, none, v);
    if (imm && a[0]->type != R_NULL && a[0]->mask) dst(c, a[0], splat(c, old, t, bits4(a[0]->mask)), t, false);
}
static u32 dbl(C *c) { spv_cap(&c->m, SpvCapabilityFloat64); return spv_float(&c->m, 64); }
static u32 dsrc(C *c, const Opnd *o, int p) { // số double thứ p (0: xy, 1: zw)
    Spv *m = &c->m; u32 full = load_reg(c, o), D = dbl(c), v = SPV_VAL(m, SpvOpBitcast, D, pick(c, full, U_, 2, o->swz + 2 * p));
    if (o->mod & 2) v = SPV_GLSL(m, D, GLSLstd450FAbs, v);
    if (o->mod & 1) v = SPV_VAL(m, SpvOpFNegate, D, v);
    return v;
}
static void ddst(C *c, const Opnd *o, const u32 *v, bool sat) { // v[0], v[1]: double cho từng cặp thành phần có trong mặt nạ
    Spv *m = &c->m; if (o->type == R_NULL) return;
    for (int p = 0, q = 0; p < 2; p++) if (o->mask >> 2 * p & 3) {
        Opnd d = *o; d.mask = (u8)(3 << 2 * p); u32 x = v[q++], D = dbl(c);
        if (sat) { u32 z = nul(c, D), one = spv_unique(m, SpvOpConstant, true, 3, (u32[]){ D, 0, 0x3ff00000 }); x = SPV_GLSL(m, D, GLSLstd450NClamp, x, z, one); }
        dst(c, &d, SPV_VAL(m, SpvOpBitcast, ty(c, U_, 2), x), U_, false);
    }
}
static u32 f2i(C *c, u32 x, int n, bool sign) { // kẹp vào miền số nguyên, NaN thành 0
    Spv *m = &c->m; u32 bn = ty(c, B_, n);
    u32 lo = kf(c, n, sign ? -2147483648.0f : 0), hi = kf(c, n, sign ? 2147483520.0f : 4294967040.0f), v = SPV_VAL(m, sign ? SpvOpConvertFToS : SpvOpConvertFToU, ty(c, U_, n), SPV_GLSL(m, ty(c, F_, n), GLSLstd450NClamp, x, lo, hi));
    v = sel(c, U_, n, SPV_VAL(m, SpvOpFOrdGreaterThan, bn, x, hi), ku(c, U_, n, sign ? 0x7fffffff : ~0u), v);
    return sign ? sel(c, U_, n, SPV_VAL(m, SpvOpFUnordNotEqual, bn, x, x), ku(c, U_, n, 0), v) : v;
}
static u32 d2i(C *c, u32 x, bool sign) {
    Spv *m = &c->m; u32 D = dbl(c), lo = sign ? spv_unique(m, SpvOpConstant, true, 3, (u32[]){ D, 0, 0xc1e00000 }) : nul(c, D), hi = sign ? spv_unique(m, SpvOpConstant, true, 3, (u32[]){ D, 0xffc00000, 0x41dfffff }) : spv_unique(m, SpvOpConstant, true, 3, (u32[]){ D, 0xffe00000, 0x41efffff });
    u32 v = SPV_VAL(m, sign ? SpvOpConvertFToS : SpvOpConvertFToU, ty(c, U_, 1), SPV_GLSL(m, D, GLSLstd450NClamp, x, lo, hi));
    return sel(c, U_, 1, SPV_VAL(m, SpvOpFUnordNotEqual, spv_bool(m), x, x), spv_u(m, 0), v);
}
static u32 mask_of(C *c, u32 b, int n) { return sel(c, U_, n, b, ku(c, U_, n, ~0u), ku(c, U_, n, 0)); }
static u32 nz(C *c, const Opnd *o, int mask) { int n = bits4((u32)mask); return SPV_VAL(&c->m, SpvOpINotEqual, ty(c, B_, n), src(c, o, mask, U_), ku(c, U_, n, 0)); }
static u32 test(C *c, const Ins *i, const Opnd *o) { return SPV_VAL(&c->m, i->ctl >> 18 & 1 ? SpvOpINotEqual : SpvOpIEqual, spv_bool(&c->m), src(c, o, 1, U_), spv_u(&c->m, 0)); }
static const i8 sample_xy[31][2] = { { 0, 0 }, { 4, 4 }, { -4, -4 }, { -2, -6 }, { 6, -2 }, { -6, 2 }, { 2, 6 }, { 1, -3 }, { -1, 3 }, { 5, 1 }, { -3, -5 }, { -5, 5 }, { -7, -1 }, { 3, 7 }, { 7, -7 },
    { 1, 1 }, { -1, -3 }, { -3, 2 }, { 4, -1 }, { -5, -2 }, { 2, 5 }, { 5, 3 }, { 3, -5 }, { -2, 6 }, { 0, -7 }, { -4, -6 }, { -6, 4 }, { -8, 0 }, { 7, -4 }, { 6, 7 }, { -7, -8 } }; // mẫu chuẩn của D3D, phần 16, xếp theo 1, 2, 4, 8, 16 mẫu
static u32 samples_of(C *c, const Opnd *o) { // số mẫu của ảnh. rasterizer: Vulkan không cho shader biết, nơi gọi phải nói qua spec[3]
    if (o->type == R_RAST) return spv_u(&c->m, c->o->spec[3] ? c->o->spec[3] : 1); // spec[3]: nơi gọi dựng bản riêng cho từng số mẫu
    Res *r = tex_res(c, o); if (!r) return 1;
    if (!shape(r->r.dim).ms) return spv_u(&c->m, 1);
    spv_cap(&c->m, SpvCapabilityImageQuery); return SPV_VAL(&c->m, SpvOpImageQuerySamples, ty(c, U_, 1), img_of(c, r, o));
}

static void store_outputs(C *c, u32 stream);
static void so_emit(C *c, u32 stream) {
    Spv *m = &c->m;
    u32 u = ty(c, U_, 1), base = load(c, u, c->so_base);
    if (c->stage == SH_GS) {
        u32 n = load(c, u, c->so_n);
        u32 at = op2(c, SpvOpIMul, U_, 1, clamp_ix(c, n, c->out->gs_max), spv_u(m, SO_WORDS));
        base = op2(c, SpvOpIAdd, U_, 1, base, uadd(c, at, SO_WORDS));
        store(c, so_ptr(c, base), uadd(c, load(c, u, c->so_cut), stream));
        store(c, c->so_cut, spv_u(m, 0));
        store(c, c->so_n, uadd(c, n, 1));
    }
    for (u32 r = 0; r < 32; r++) if (c->out_mask[stream][r]) {
        u32 v = load(c, ty(c, U_, 4), rf_ptr(c, &c->vo, r, 0));
        for (u32 j = 0; j < 4; j++) if (c->out_mask[stream][r] & (1u << j))
            store(c, so_ptr(c, uadd(c, base, 4 + 4*r + j)), elem(c, v, U_, 4, j));
    }
}
static void emit_vertex(C *c, u32 s) {
    if (c->o->so_compute) { so_emit(c, s); return; }
    store_outputs(c, s);
    if (c->streams > 1 || s) SPV_OP(&c->m, SPV_CODE, SpvOpEmitStreamVertex, spv_u(&c->m, s)); else spv_op(&c->m, SPV_CODE, SpvOpEmitVertex, 0, NULL);
}
static void cut_strip(C *c, u32 s) {
    if (c->o->so_compute) { store(c, c->so_cut, spv_u(&c->m, 4)); return; }
    if (c->streams > 1 || s) SPV_OP(&c->m, SPV_CODE, SpvOpEndStreamPrimitive, spv_u(&c->m, s)); else spv_op(&c->m, SPV_CODE, SpvOpEndPrimitive, 0, NULL); }

// ---- lệnh thường (không rẽ nhánh) ----
static void alu(C *c, const Ins *i) {
    Spv *m = &c->m; Opnd *a[12]; int n = i->n, op = i->op; for (int k = 0; k < n; k++) a[k] = &c->op[i->first + k];
    bool sat = i->ctl >> 13 & 1; c->nc = !c->refactor || (i->ctl >> 19 & 15);
    if (op >= OP_GATHER4_F && op <= OP_SAMPLE_C_F) { // bản có phản hồi: mọi trang coi như có mặt
        static const u8 base[] = { OP_GATHER4, OP_GATHER4_C, OP_GATHER4_PO, OP_GATHER4_PO_C, OP_LD, OP_LD_MS, OP_LD_UAV, OP_LD_RAW, OP_LD_STRUCT, OP_SAMPLE_L, OP_SAMPLE_C_LZ, OP_SAMPLE, OP_SAMPLE_B, OP_SAMPLE_D, OP_SAMPLE_C };
        if (n < 2) { fail(c, "lệnh có phản hồi thiếu toán hạng"); return; }
        if (a[1]->type != R_NULL && a[1]->mask) dst(c, a[1], ku(c, U_, bits4(a[1]->mask), 1), U_, false);
        for (int k = 1; k + 1 < n; k++) a[k] = a[k + 1];
        n--; op = base[op - OP_GATHER4_F];
    }
#define NEED(k) if (n < (k)) { fail(c, "lệnh %d thiếu toán hạng", op); return; }
    int M = n ? a[0]->mask : 0, N = bits4((u32)M); if (n && a[0]->type == R_NULL && op != OP_UDIV && op != OP_IMUL && op != OP_UMUL && op != OP_SINCOS && op != OP_SWAPC && op != OP_UADDC && op != OP_USUBB && op < OP_A_AND) return;
    int fn = 0, sp = 0, t = F_;
    switch (op) {
        case OP_NOP: case OP_DEBUG_BREAK: case OP_ABORT: return;
        case OP_MOV: { NEED(2); u32 v = sat ? src(c, a[1], M, F_) : src_raw(c, a[1], M); dst(c, a[0], v, sat ? F_ : U_, sat); return; }
        case OP_MOVC: { NEED(4); u32 k = nz(c, a[1], M), x = src_raw(c, a[2], M), y = src_raw(c, a[3], M); dst(c, a[0], sel(c, U_, N, k, x, y), U_, sat); return; }
        case OP_SWAPC: {
            NEED(5); int A = a[0]->type == R_NULL ? 0 : a[0]->mask, B = a[1]->type == R_NULL ? 0 : a[1]->mask; u32 x = 0, y = 0;
            if (A) x = sel(c, U_, bits4((u32)A), nz(c, a[2], A), src_raw(c, a[4], A), src_raw(c, a[3], A));
            if (B) y = sel(c, U_, bits4((u32)B), nz(c, a[2], B), src_raw(c, a[3], B), src_raw(c, a[4], B));
            if (A) dst(c, a[0], x, U_, sat);
            if (B) dst(c, a[1], y, U_, sat);
            return;
        }
        case OP_ADD: sp = SpvOpFAdd; goto fbin; case OP_MUL: sp = SpvOpFMul; goto fbin; case OP_DIV: sp = SpvOpFDiv; goto fbin;
        fbin: { NEED(3); u32 x = src(c, a[1], M, F_), y = src(c, a[2], M, F_); dst(c, a[0], fop(c, sp, N, x, y), F_, sat); return; }
        case OP_MAD: { NEED(4); u32 x = src(c, a[1], M, F_), y = src(c, a[2], M, F_), z = src(c, a[3], M, F_); dst(c, a[0], fop(c, SpvOpFAdd, N, fop(c, SpvOpFMul, N, x, y), z), F_, sat); return; }
        case OP_MIN: fn = GLSLstd450NMin; goto fbin2; case OP_MAX: fn = GLSLstd450NMax; goto fbin2;
        fbin2: { NEED(3); u32 x = src(c, a[1], M, F_), y = src(c, a[2], M, F_); dst(c, a[0], SPV_GLSL(m, ty(c, F_, N), (u32)fn, x, y), F_, sat); return; }
        case OP_DP2: case OP_DP3: case OP_DP4: {
            NEED(3); int k = op - OP_DP2 + 2; u32 p = fop(c, SpvOpFMul, k, src(c, a[1], (1 << k) - 1, F_), src(c, a[2], (1 << k) - 1, F_)), s = elem(c, p, F_, k, 0);
            for (int j = 1; j < k; j++) s = fop(c, SpvOpFAdd, 1, s, elem(c, p, F_, k, (u32)j));
            dst(c, a[0], splat(c, s, F_, N), F_, sat); return;
        }
        case OP_EXP: fn = GLSLstd450Exp2; goto fun; case OP_LOG: fn = GLSLstd450Log2; goto fun; case OP_FRC: fn = GLSLstd450Fract; goto fun; case OP_RSQ: fn = GLSLstd450InverseSqrt; goto fun; case OP_SQRT: fn = GLSLstd450Sqrt; goto fun;
        case OP_ROUND_NE: fn = GLSLstd450RoundEven; goto fun; case OP_ROUND_NI: fn = GLSLstd450Floor; goto fun; case OP_ROUND_PI: fn = GLSLstd450Ceil; goto fun; case OP_ROUND_Z: fn = GLSLstd450Trunc; goto fun;
        fun: NEED(2); dst(c, a[0], SPV_GLSL(m, ty(c, F_, N), (u32)fn, src(c, a[1], M, F_)), F_, sat); return;
        case OP_RCP: NEED(2); dst(c, a[0], fop(c, SpvOpFDiv, N, kf(c, N, 1), src(c, a[1], M, F_)), F_, sat); return;
        case OP_SINCOS: {
            NEED(3); int A = a[0]->type == R_NULL ? 0 : a[0]->mask, B = a[1]->type == R_NULL ? 0 : a[1]->mask; u32 x = 0, y = 0;
            if (A) x = SPV_GLSL(m, ty(c, F_, bits4((u32)A)), GLSLstd450Sin, src(c, a[2], A, F_));
            if (B) y = SPV_GLSL(m, ty(c, F_, bits4((u32)B)), GLSLstd450Cos, src(c, a[2], B, F_));
            if (A) dst(c, a[0], x, F_, sat);
            if (B) dst(c, a[1], y, F_, sat);
            return;
        }
        case OP_DERIV_RTX: sp = SpvOpDPdx; goto deriv; case OP_DERIV_RTY: sp = SpvOpDPdy; goto deriv;
        case OP_DDX_COARSE: sp = SpvOpDPdxCoarse; goto dctl; case OP_DDX_FINE: sp = SpvOpDPdxFine; goto dctl; case OP_DDY_COARSE: sp = SpvOpDPdyCoarse; goto dctl; case OP_DDY_FINE: sp = SpvOpDPdyFine; goto dctl;
        dctl: spv_cap(m, SpvCapabilityDerivativeControl); /* fallthrough */
        deriv: NEED(2); dst(c, a[0], c->stage == SH_PS ? SPV_VAL(m, sp, ty(c, F_, N), src(c, a[1], M, F_)) : ku(c, F_, N, 0), F_, sat); return;

        case OP_LT: sp = SpvOpFOrdLessThan; goto cmp; case OP_GE: sp = SpvOpFOrdGreaterThanEqual; goto cmp; case OP_EQ: sp = SpvOpFOrdEqual; goto cmp; case OP_NE: sp = SpvOpFUnordNotEqual; goto cmp;
        case OP_ILT: sp = SpvOpSLessThan; t = I_; goto cmp; case OP_IGE: sp = SpvOpSGreaterThanEqual; t = I_; goto cmp; case OP_IEQ: sp = SpvOpIEqual; t = I_; goto cmp; case OP_INE: sp = SpvOpINotEqual; t = I_; goto cmp;
        case OP_ULT: sp = SpvOpULessThan; t = U_; goto cmp; case OP_UGE: sp = SpvOpUGreaterThanEqual; t = U_; goto cmp;
        cmp: { NEED(3); u32 x = src(c, a[1], M, t), y = src(c, a[2], M, t); dst(c, a[0], mask_of(c, SPV_VAL(m, sp, ty(c, B_, N), x, y), N), U_, false); return; }

        case OP_IADD: sp = SpvOpIAdd; t = I_; goto ibin; case OP_AND: sp = SpvOpBitwiseAnd; t = U_; goto ibin; case OP_OR: sp = SpvOpBitwiseOr; t = U_; goto ibin; case OP_XOR: sp = SpvOpBitwiseXor; t = U_; goto ibin;
        ibin: { NEED(3); u32 x = src(c, a[1], M, t), y = src(c, a[2], M, t); dst(c, a[0], op2(c, sp, t, N, x, y), t, false); return; }
        case OP_IMAX: fn = GLSLstd450SMax; t = I_; goto imm; case OP_IMIN: fn = GLSLstd450SMin; t = I_; goto imm; case OP_UMAX: fn = GLSLstd450UMax; t = U_; goto imm; case OP_UMIN: fn = GLSLstd450UMin; t = U_; goto imm;
        imm: { NEED(3); u32 x = src(c, a[1], M, t), y = src(c, a[2], M, t); dst(c, a[0], SPV_GLSL(m, ty(c, t, N), (u32)fn, x, y), t, false); return; }
        case OP_ISHL: sp = SpvOpShiftLeftLogical; goto shift; case OP_ISHR: sp = SpvOpShiftRightArithmetic; goto shift; case OP_USHR: sp = SpvOpShiftRightLogical; goto shift;
        shift: { NEED(3); u32 x = src(c, a[1], M, U_), y = op2(c, SpvOpBitwiseAnd, U_, N, src(c, a[2], M, U_), ku(c, U_, N, 31)); dst(c, a[0], op2(c, sp, U_, N, x, y), U_, false); return; }
        case OP_IMAD: case OP_UMAD: { NEED(4); u32 x = src(c, a[1], M, I_), y = src(c, a[2], M, I_), z = src(c, a[3], M, I_); dst(c, a[0], op2(c, SpvOpIAdd, I_, N, op2(c, SpvOpIMul, I_, N, x, y), z), I_, false); return; }
        case OP_INEG: NEED(2); dst(c, a[0], SPV_VAL(m, SpvOpSNegate, ty(c, I_, N), src(c, a[1], M, I_)), I_, false); return;
        case OP_NOT: NEED(2); dst(c, a[0], SPV_VAL(m, SpvOpNot, ty(c, U_, N), src(c, a[1], M, U_)), U_, false); return;
        case OP_IMUL: case OP_UMUL: { // cao, thấp
            NEED(4); int A = a[0]->type == R_NULL ? 0 : a[0]->mask, B = a[1]->type == R_NULL ? 0 : a[1]->mask, k = op == OP_IMUL ? I_ : U_; u32 hi = 0, lo = 0;
            if (A) { int q = bits4((u32)A); u32 T = ty(c, k, q), st = SPV_TYPE(m, SpvOpTypeStruct, T, T), p = SPV_VAL(m, k == I_ ? SpvOpSMulExtended : SpvOpUMulExtended, st, src(c, a[2], A, k), src(c, a[3], A, k)); hi = SPV_VAL(m, SpvOpCompositeExtract, T, p, 1); }
            if (B) lo = op2(c, SpvOpIMul, k, bits4((u32)B), src(c, a[2], B, k), src(c, a[3], B, k));
            if (A) dst(c, a[0], hi, k, false);
            if (B) dst(c, a[1], lo, k, false);
            return;
        }
        case OP_UDIV: { // thương, dư; chia cho 0 ra toàn bit 1
            NEED(4); u32 r[2] = { 0, 0 };
            for (int k = 0; k < 2; k++) {
                int A = a[k]->type == R_NULL ? 0 : a[k]->mask, q = bits4((u32)A); if (!q) continue;
                u32 x = src(c, a[2], A, U_), y = src(c, a[3], A, U_), z = SPV_VAL(m, SpvOpIEqual, ty(c, B_, q), y, ku(c, U_, q, 0)); y = sel(c, U_, q, z, ku(c, U_, q, 1), y);
                r[k] = sel(c, U_, q, z, ku(c, U_, q, ~0u), op2(c, k ? SpvOpUMod : SpvOpUDiv, U_, q, x, y));
            }
            for (int k = 0; k < 2; k++) if (r[k]) dst(c, a[k], r[k], U_, false);
            return;
        }
        case OP_UADDC: case OP_USUBB: { // kết quả, nhớ
            NEED(4); u32 r[2] = { 0, 0 };
            for (int k = 0; k < 2; k++) {
                int A = a[k]->type == R_NULL ? 0 : a[k]->mask, q = bits4((u32)A); if (!q) continue;
                u32 T = ty(c, U_, q), st = SPV_TYPE(m, SpvOpTypeStruct, T, T), p = SPV_VAL(m, op == OP_UADDC ? SpvOpIAddCarry : SpvOpISubBorrow, st, src(c, a[2], A, U_), src(c, a[3], A, U_)); r[k] = SPV_VAL(m, SpvOpCompositeExtract, T, p, (u32)k);
            }
            for (int k = 0; k < 2; k++) if (r[k]) dst(c, a[k], r[k], U_, false);
            return;
        }
        case OP_FTOI: case OP_FTOU: NEED(2); dst(c, a[0], f2i(c, src(c, a[1], M, F_), N, op == OP_FTOI), U_, false); return;
        case OP_ITOF: NEED(2); dst(c, a[0], SPV_VAL(m, SpvOpConvertSToF, ty(c, F_, N), src(c, a[1], M, I_)), F_, sat); return;
        case OP_UTOF: NEED(2); dst(c, a[0], SPV_VAL(m, SpvOpConvertUToF, ty(c, F_, N), src(c, a[1], M, U_)), F_, sat); return;
        case OP_F16TOF32: case OP_F32TOF16: {
            NEED(2); u32 r[4], x = src(c, a[1], M, op == OP_F16TOF32 ? U_ : F_);
            for (int k = 0; k < N; k++) {
                u32 e = elem(c, x, op == OP_F16TOF32 ? U_ : F_, N, (u32)k);
                if (op == OP_F16TOF32) r[k] = SPV_VAL(m, SpvOpCompositeExtract, ty(c, F_, 1), SPV_GLSL(m, ty(c, F_, 2), GLSLstd450UnpackHalf2x16, e), 0);
                else { // D3D cắt về phía 0: số quá lớn thành 65504 chứ không thành vô cực
                    u32 F1 = ty(c, F_, 1), B1 = ty(c, B_, 1), ab = SPV_GLSL(m, F1, GLSLstd450FAbs, e), big = SPV_VAL(m, SpvOpLogicalAnd, B1, SPV_VAL(m, SpvOpFOrdGreaterThan, B1, ab, spv_f(m, 65504)), SPV_VAL(m, SpvOpFOrdLessThanEqual, B1, ab, spv_f(m, 3.402823466e38f)));
                    e = sel(c, F_, 1, big, SPV_VAL(m, SpvOpFMul, F1, SPV_GLSL(m, F1, GLSLstd450FSign, e), spv_f(m, 65504)), e);
                }
                if (op == OP_F32TOF16) r[k] = SPV_GLSL(m, ty(c, U_, 1), GLSLstd450PackHalf2x16, SPV_VAL(m, SpvOpCompositeConstruct, ty(c, F_, 2), e, spv_f(m, 0)));
            }
            t = op == OP_F16TOF32 ? F_ : U_; dst(c, a[0], join(c, t, N, r), t, false); return;
        }
        case OP_COUNTBITS: NEED(2); dst(c, a[0], SPV_VAL(m, SpvOpBitCount, ty(c, U_, N), src(c, a[1], M, U_)), U_, false); return;
        case OP_BFREV: NEED(2); dst(c, a[0], SPV_VAL(m, SpvOpBitReverse, ty(c, U_, N), src(c, a[1], M, U_)), U_, false); return;
        case OP_FIRSTBIT_LO: NEED(2); dst(c, a[0], SPV_GLSL(m, ty(c, I_, N), GLSLstd450FindILsb, src(c, a[1], M, I_)), I_, false); return;
        case OP_FIRSTBIT_HI: case OP_FIRSTBIT_SHI: { // đếm từ bit cao xuống
            NEED(2); t = op == OP_FIRSTBIT_HI ? U_ : I_; u32 v = cast(c, SPV_GLSL(m, ty(c, t, N), t == U_ ? GLSLstd450FindUMsb : GLSLstd450FindSMsb, src(c, a[1], M, t)), t, U_, N), none = SPV_VAL(m, SpvOpIEqual, ty(c, B_, N), v, ku(c, U_, N, ~0u));
            dst(c, a[0], sel(c, U_, N, none, v, op2(c, SpvOpISub, U_, N, ku(c, U_, N, 31), v)), U_, false); return;
        }
        case OP_UBFE: case OP_IBFE: { // width, offset, giá trị
            NEED(4); u32 k31 = ku(c, U_, N, 31), k32 = ku(c, U_, N, 32), w = op2(c, SpvOpBitwiseAnd, U_, N, src(c, a[1], M, U_), k31), o = op2(c, SpvOpBitwiseAnd, U_, N, src(c, a[2], M, U_), k31), x = src(c, a[3], M, U_), sum = op2(c, SpvOpIAdd, U_, N, w, o);
            int sr = op == OP_UBFE ? SpvOpShiftRightLogical : SpvOpShiftRightArithmetic; u32 bn = ty(c, B_, N), zero = ku(c, U_, N, 0), is0 = SPV_VAL(m, SpvOpIEqual, bn, w, zero), in = SPV_VAL(m, SpvOpULessThan, bn, sum, k32);
            u32 l = sel(c, U_, N, in, op2(c, SpvOpISub, U_, N, k32, sum), zero), r = op2(c, SpvOpBitwiseAnd, U_, N, op2(c, SpvOpISub, U_, N, k32, w), k31); l = op2(c, SpvOpBitwiseAnd, U_, N, l, k31);
            u32 v = sel(c, U_, N, in, op2(c, sr, U_, N, op2(c, SpvOpShiftLeftLogical, U_, N, x, l), r), op2(c, sr, U_, N, x, o)); dst(c, a[0], sel(c, U_, N, is0, zero, v), U_, false); return;
        }
        case OP_BFI: { // width, offset, nguồn, nền
            NEED(5); u32 k31 = ku(c, U_, N, 31), one = ku(c, U_, N, 1), w = op2(c, SpvOpBitwiseAnd, U_, N, src(c, a[1], M, U_), k31), o = op2(c, SpvOpBitwiseAnd, U_, N, src(c, a[2], M, U_), k31), x = src(c, a[3], M, U_), y = src(c, a[4], M, U_);
            u32 mk = op2(c, SpvOpShiftLeftLogical, U_, N, op2(c, SpvOpISub, U_, N, op2(c, SpvOpShiftLeftLogical, U_, N, one, w), one), o);
            dst(c, a[0], op2(c, SpvOpBitwiseOr, U_, N, op2(c, SpvOpBitwiseAnd, U_, N, op2(c, SpvOpShiftLeftLogical, U_, N, x, o), mk), op2(c, SpvOpBitwiseAnd, U_, N, y, SPV_VAL(m, SpvOpNot, ty(c, U_, N), mk))), U_, false); return;
        }
        case OP_MSAD: { // tổng |ref - src| từng byte, bỏ byte ref = 0, cộng dồn
            NEED(4); u32 x = src(c, a[1], M, U_), y = src(c, a[2], M, U_), s = src(c, a[3], M, U_), ff = ku(c, U_, N, 255), zero = ku(c, U_, N, 0);
            for (u32 k = 0; k < 32; k += 8) {
                u32 p = op2(c, SpvOpBitwiseAnd, U_, N, op2(c, SpvOpShiftRightLogical, U_, N, x, ku(c, U_, N, k)), ff), q = op2(c, SpvOpBitwiseAnd, U_, N, op2(c, SpvOpShiftRightLogical, U_, N, y, ku(c, U_, N, k)), ff);
                u32 d = SPV_GLSL(m, ty(c, I_, N), GLSLstd450SAbs, op2(c, SpvOpISub, I_, N, p, q)); s = op2(c, SpvOpIAdd, U_, N, s, sel(c, U_, N, SPV_VAL(m, SpvOpIEqual, ty(c, B_, N), p, zero), zero, cast(c, d, I_, U_, N)));
            }
            dst(c, a[0], s, U_, false); return;
        }
        case OP_DADD: case OP_DMUL: case OP_DDIV: case OP_DMAX: case OP_DMIN: case OP_DFMA: case OP_DRCP: case OP_DMOV: case OP_DMOVC: {
            NEED(op == OP_DFMA || op == OP_DMOVC ? 4 : op == OP_DRCP || op == OP_DMOV ? 2 : 3); u32 v[2], D = dbl(c); int q = 0;
            for (int p = 0; p < 2; p++) if (M >> 2 * p & 3) {
                u32 x = 0, y = 0, z = 0; if (op == OP_DMOVC) { y = dsrc(c, a[2], p); z = dsrc(c, a[3], p); Opnd s = *a[1]; s.swz[0] = a[1]->swz[p]; x = nz(c, &s, 1); }
                else { x = dsrc(c, a[1], p); if (op != OP_DRCP && op != OP_DMOV) y = dsrc(c, a[2], p); if (op == OP_DFMA) z = dsrc(c, a[3], p); }
                switch (op) {
                    case OP_DADD: v[q] = SPV_VAL(m, SpvOpFAdd, D, x, y); break; case OP_DMUL: v[q] = SPV_VAL(m, SpvOpFMul, D, x, y); break; case OP_DDIV: v[q] = SPV_VAL(m, SpvOpFDiv, D, x, y); break;
                    case OP_DMAX: v[q] = SPV_GLSL(m, D, GLSLstd450NMax, x, y); break; case OP_DMIN: v[q] = SPV_GLSL(m, D, GLSLstd450NMin, x, y); break; case OP_DFMA: v[q] = SPV_GLSL(m, D, GLSLstd450Fma, x, y, z); break;
                    case OP_DRCP: v[q] = SPV_VAL(m, SpvOpFDiv, D, spv_unique(m, SpvOpConstant, true, 3, (u32[]){ D, 0, 0x3ff00000 }), x); break; case OP_DMOV: v[q] = x; break;
                    default: v[q] = SPV_VAL(m, SpvOpSelect, D, x, y, z);
                }
                if (c->nc && (op == OP_DADD || op == OP_DMUL || op == OP_DDIV)) SPV_DECO(m, v[q], SpvDecorationNoContraction);
                q++;
            }
            ddst(c, a[0], v, sat); return;
        }
        case OP_DEQ: case OP_DGE: case OP_DLT: case OP_DNE: case OP_DTOF: case OP_DTOI: case OP_DTOU: {
            bool one = op == OP_DTOF || op == OP_DTOI || op == OP_DTOU; NEED(one ? 2 : 3); u32 r[4]; if (N > 2) { fail(c, "lệnh double ghi quá hai thành phần"); return; }
            for (int k = 0; k < N; k++) {
                u32 x = dsrc(c, a[1], k), y = one ? 0 : dsrc(c, a[2], k), b = spv_bool(m);
                if (op == OP_DTOF) r[k] = SPV_VAL(m, SpvOpFConvert, ty(c, F_, 1), x); else if (one) r[k] = d2i(c, x, op == OP_DTOI);
                else r[k] = mask_of(c, SPV_VAL(m, op == OP_DEQ ? SpvOpFOrdEqual : op == OP_DGE ? SpvOpFOrdGreaterThanEqual : op == OP_DLT ? SpvOpFOrdLessThan : SpvOpFUnordNotEqual, b, x, y), 1);
            }
            t = op == OP_DTOF ? F_ : U_; dst(c, a[0], join(c, t, N, r), t, sat && op == OP_DTOF); return;
        }
        case OP_FTOD: case OP_ITOD: case OP_UTOD: {
            NEED(2); u32 v[2], D = dbl(c); int q = 0;
            for (int p = 0; p < 2; p++) if (M >> 2 * p & 3) { t = op == OP_FTOD ? F_ : op == OP_ITOD ? I_ : U_; v[q++] = SPV_VAL(m, op == OP_FTOD ? SpvOpFConvert : op == OP_ITOD ? SpvOpConvertSToF : SpvOpConvertUToF, D, src(c, a[1], 1 << p, t)); }
            ddst(c, a[0], v, false); return;
        }
        case OP_SAMPLE: case OP_SAMPLE_B: case OP_SAMPLE_L: case OP_SAMPLE_D: case OP_SAMPLE_C: case OP_SAMPLE_C_LZ: case OP_LOD: case OP_GATHER4: case OP_GATHER4_C: case OP_GATHER4_PO: case OP_GATHER4_PO_C: do_sample(c, i, op, a, n); return;
        case OP_LD: case OP_LD_MS: case OP_LD_UAV: do_fetch(c, i, op, a, n); return;
        case OP_RESINFO: do_resinfo(c, i, a, n); return;
        case OP_BUFINFO: {
            NEED(2); if (a[1]->type != R_RESOURCE && a[1]->type != R_UAV) { fail(c, "bufinfo trên toán hạng lạ"); return; }
            Res *r = find_res(c, a[1]->type == R_UAV ? RES_UAV : RES_SRV, a[1]); if (!r) return;
            u32 v, st = spv_u(m, 0);
            if (r->r.dim == DIM_TBUF) { spv_cap(m, SpvCapabilityImageQuery); v = SPV_VAL(m, SpvOpImageQuerySize, ty(c, U_, 1), img_of(c, r, a[1])); u32 off = off_val(c, r, false, a[1]); if (off) v = op2(c, SpvOpISub, U_, 1, SPV_GLSL(m, ty(c, U_, 1), GLSLstd450UMax, v, off), off); }
            else {
                Mem x; if (!mem_of(c, a[1], &x)) return;
                v = x.addr ? spv_u(m, 0) : SPV_VAL(m, SpvOpArrayLength, ty(c, U_, 1), x.base, 0); if (x.off) { v = SPV_GLSL(m, ty(c, U_, 1), GLSLstd450UMax, v, x.off); v = op2(c, SpvOpISub, U_, 1, v, x.off); } if (x.stride) { v = op2(c, SpvOpUDiv, U_, 1, v, spv_u(m, x.stride / 4)); st = spv_u(m, x.stride); } else v = op2(c, SpvOpIMul, U_, 1, v, spv_u(m, 4));
            }
            put_res(c, a[0], a[1], join(c, U_, 4, (u32[]){ v, st, spv_u(m, 0), spv_u(m, 0) }), U_); return;
        }
        case OP_SAMPLE_INFO: { NEED(2); u32 v = samples_of(c, a[1]); if (!(i->ctl >> 11 & 1)) v = cast(c, SPV_VAL(m, SpvOpConvertUToF, ty(c, F_, 1), v), F_, U_, 1); put_res(c, a[0], a[1], pad4(c, v, 1), U_); return; }
        case OP_SAMPLE_POS: {
            NEED(3); if (!c->has[1]) {
                u32 F2 = ty(c, F_, 4), e[32], T = tarr(c, F2, 31); e[0] = T; for (int k = 0; k < 31; k++) { float f[4] = { (float)sample_xy[k][0] / 16, (float)sample_xy[k][1] / 16, 0, 0 }; u32 b[4]; memcpy(b, f, 16); e[1 + k] = kvec(c, F_, 4, b); }
                u32 id = spv_unique(m, SpvOpConstantComposite, true, 32, e), p = spv_ptr(m, SpvStorageClassPrivate, T); c->has[1] = spv_id(m); SPV_OP(m, SPV_GLOBALS, SpvOpVariable, p, c->has[1], SpvStorageClassPrivate, id); iface(c, c->has[1]);
            }
            u32 cnt = samples_of(c, a[1]), s = src(c, a[2], 1, U_), ok = SPV_VAL(m, SpvOpULessThan, spv_bool(m), s, cnt), ix = clamp_ix(c, op2(c, SpvOpIAdd, U_, 1, op2(c, SpvOpISub, U_, 1, cnt, spv_u(m, 1)), s), 31);
            u32 v = load(c, ty(c, F_, 4), SPV_VAL(m, SpvOpAccessChain, spv_ptr(m, SpvStorageClassPrivate, ty(c, F_, 4)), c->has[1], ix)); put_res(c, a[0], a[1], sel(c, F_, 4, splat(c, ok, B_, 4), v, ku(c, F_, 4, 0)), F_); return;
        }
        case OP_EVAL_SNAPPED: case OP_EVAL_SAMPLE: case OP_EVAL_CENTROID: {
            NEED(op == OP_EVAL_CENTROID ? 2 : 3); u32 reg = a[1]->ix[0].imm; if (c->stage != SH_PS || a[1]->type != R_INPUT || a[1]->ix[0].rel >= 0 || reg >= 32 || !c->invar[reg]) { fail(c, "eval trên toán hạng không phải đầu vào"); return; }
            u32 T = ty(c, F_, 4), v; if (c->in_mode[reg] == 1) { dst(c, a[0], src_raw(c, a[1], M), U_, sat); return; }
            spv_cap(m, SpvCapabilityInterpolationFunction);
            if (op == OP_EVAL_CENTROID) v = SPV_GLSL(m, T, GLSLstd450InterpolateAtCentroid, c->invar[reg]); else if (op == OP_EVAL_SAMPLE) v = SPV_GLSL(m, T, GLSLstd450InterpolateAtSample, c->invar[reg], src(c, a[2], 1, I_));
            else v = SPV_GLSL(m, T, GLSLstd450InterpolateAtOffset, c->invar[reg], op2(c, SpvOpFMul, F_, 2, SPV_VAL(m, SpvOpConvertSToF, ty(c, F_, 2), src(c, a[2], 3, I_)), kf(c, 2, 1.0f / 16)));
            u8 s[4]; int q = 0; for (int k = 0; k < 4; k++) if (M >> k & 1) s[q++] = a[1]->swz[k];
            v = pick(c, v, F_, N, s); if (a[1]->mod & 2) v = SPV_GLSL(m, ty(c, F_, N), GLSLstd450FAbs, v);
            if (a[1]->mod & 1) v = SPV_VAL(m, SpvOpFNegate, ty(c, F_, N), v);
            dst(c, a[0], v, F_, sat); return;
        }
        case OP_LD_RAW: do_mem_load(c, a, n, false); return; case OP_LD_STRUCT: do_mem_load(c, a, n, true); return;
        case OP_STORE_RAW: do_mem_store(c, a, n, false); return; case OP_STORE_STRUCT: do_mem_store(c, a, n, true); return;
        case OP_STORE_UAV: {
            NEED(3); Res *r = tex_res(c, a[0]); if (!r || r->r.cls != RES_UAV) { fail(c, "store_uav_typed vào tài nguyên lạ"); return; }
            Shape sh = shape(r->r.dim); u32 co = texel_at(c, r, a[0], src(c, a[1], (1 << (sh.nd + sh.arr)) - 1, I_)), v = a[2]->mod ? cast(c, src(c, a[2], 15, F_), F_, comp_t(r), 4) : src(c, a[2], 15, comp_t(r)); SPV_OP(m, SPV_CODE, SpvOpImageWrite, img_of(c, r, a[0]), co, v); return;
        }
        case OP_ALLOC: case OP_CONSUME: { // bộ đếm ẩn của UAV
            NEED(2); Res *r = find_res(c, RES_UAV, a[1]); if (!r || !r->cvar) { fail(c, "UAV không có bộ đếm"); return; }
            u32 p, z = spv_u(m, 0), u = ty(c, U_, 1), one = spv_u(m, 1), v;
            if (r->cloc.how == LOC_ADDR) p = SPV_VAL(m, SpvOpAccessChain, spv_ptr(m, SpvStorageClassPhysicalStorageBuffer, u), addr_ptr(c, &r->cloc, c->t_sbuf), z, z);
            else p = desc_ptr(c, &r->cloc, r->cvar, c->t_sbuf, SpvStorageClassStorageBuffer, a[1], r->r.reg, 2, (u32[]){ z, r->coff ? off_val(c, r, true, a[1]) : z }, u);
            v = SPV_VAL(m, op == OP_ALLOC ? SpvOpAtomicIAdd : SpvOpAtomicISub, u, p, spv_u(m, SpvScopeDevice), z, one); if (op == OP_CONSUME) v = op2(c, SpvOpISub, U_, 1, v, one);
            if (a[0]->type != R_NULL && N) dst(c, a[0], splat(c, v, U_, N), U_, false);
            return;
        }
        case OP_SYNC: {
            u32 f = i->ctl >> 11 & 15, sem = SpvMemorySemanticsAcquireReleaseMask; if (f & 2) sem |= SpvMemorySemanticsWorkgroupMemoryMask;
            if (f & 12) sem |= SpvMemorySemanticsUniformMemoryMask | SpvMemorySemanticsImageMemoryMask;
            if (sem == SpvMemorySemanticsAcquireReleaseMask) sem = 0;
            u32 sc = spv_u(m, f & 8 ? SpvScopeDevice : SpvScopeWorkgroup); if (c->stage != SH_CS) { f &= ~1u; sc = spv_u(m, SpvScopeDevice); }
            if (f & 1) SPV_OP(m, SPV_CODE, SpvOpControlBarrier, spv_u(m, SpvScopeWorkgroup), sc, spv_u(m, sem)); else if (sem) SPV_OP(m, SPV_CODE, SpvOpMemoryBarrier, sc, spv_u(m, sem));
            return;
        }
        case OP_MAPPED: NEED(2); dst(c, a[0], ku(c, U_, N, ~0u), U_, false); return;
        case OP_EMIT: case OP_CUT: case OP_EMITTHENCUT: case OP_EMIT_S: case OP_CUT_S: case OP_EMITTHENCUT_S: {
            u32 s = op >= OP_EMIT_S && n ? a[0]->ix[0].imm : 0; if (c->stage != SH_GS || s > 3) { fail(c, "emit ngoài geometry shader"); return; }
            if (op != OP_CUT && op != OP_CUT_S) emit_vertex(c, s);
            if (op != OP_EMIT && op != OP_EMIT_S) cut_strip(c, s);
            return;
        }
        case OP_FCALL: fail(c, "chưa hỗ trợ class linkage"); return;
    }
    if (op >= OP_A_AND && op <= OP_I_UMIN) { do_atomic(c, op, a, n); return; }
    fail(c, "chưa hỗ trợ lệnh %d", op);
}

// ---- điều khiển luồng và thân hàm ----
typedef struct { int kind; u32 merge, cont, other, head; bool in_else; } Flow; // kind: OP_IF, OP_LOOP, OP_SWITCH
static void fn_begin(C *c, u32 id) { Spv *m = &c->m; u32 v = spv_void(m), t = spv_unique(m, SpvOpTypeFunction, false, 1, &v); SPV_OP(m, SPV_CODE, SpvOpFunction, v, id, SpvFunctionControlMaskNone, t); label(c, spv_id(m)); }
static void fn_end(C *c) { spv_op(&c->m, SPV_CODE, SpvOpFunctionEnd, 0, NULL); }
static void fn_ret(C *c) { spv_op(&c->m, SPV_CODE, SpvOpReturn, 0, NULL); }
static void call(C *c, u32 fn) { Spv *m = &c->m; u32 id = spv_id(m); SPV_OP(m, SPV_CODE, SpvOpFunctionCall, spv_void(m), id, fn); }
static u32 split(C *c, u32 cond, u32 yes) { Spv *m = &c->m; u32 next = spv_id(m); SPV_OP(m, SPV_CODE, SpvOpSelectionMerge, next, 0); SPV_OP(m, SPV_CODE, SpvOpBranchConditional, cond, yes, next); return next; } // nhảy tới yes nếu cond, không thì đi tiếp ở nhãn trả về
static u32 fn_label(C *c, const Opnd *o) { if (o->type != R_LABEL || o->ix[0].imm >= 256) { fail(c, "nhãn hàm lạ"); return 1; } u32 *l = &c->label[o->ix[0].imm]; if (!*l) *l = spv_id(&c->m); return *l; }

static void run_phase(C *c, Phase *ph) {
    Spv *m = &c->m; enum { DEEP = 256 }; static _Thread_local Flow fl[DEEP]; int d = 0, skip = 0; u32 *lab = calloc((size_t)(ph->to - ph->from) + 1, 4); if (!lab) { fail(c, "hết bộ nhớ"); return; }
    ph->fn = spv_id(m); fn_begin(c, ph->fn); c->in_cp = c->stage == SH_HS && ph->kind == OP_HS_CP; c->dead = false; memset(c->xdef, 0, sizeof c->xdef);
    int st = c->has_label ? SpvStorageClassPrivate : SpvStorageClassFunction; u32 temps = 0;
    for (int k = ph->from; k < ph->to; k++) if (c->ins[k].op == OP_DCL_TEMPS && c->ins[k].ntail && c->tok[c->ins[k].tail] > temps) temps = c->tok[c->ins[k].tail];
    if (temps > 4096) { fail(c, "quá nhiều thanh ghi tạm"); goto out; }
    rf_make(c, &c->r, (int)temps, false, st);
    for (int k = ph->from; k < ph->to; k++) if (c->ins[k].op == OP_DCL_XTEMP) { // x#[n]
        if (c->ins[k].ntail < 2) { fail(c, "khai báo x# cụt"); goto out; }
        u32 id = c->tok[c->ins[k].tail], n = c->tok[c->ins[k].tail + 1]; if (id >= 64 || !n || n > 4096 || c->xdef[id]) { fail(c, "khai báo x# sai"); goto out; }
        c->xdef[id] = 1; rf_make(c, &c->x[id], (int)n, true, st);
    }
    for (int k = ph->from; k < ph->to && !c->bad; k++) {
        const Ins *i = &c->ins[k]; int op = i->op; const Opnd *a = i->n ? &c->op[i->first] : NULL; if (dcl_ops((u32)op) >= 0) continue;
        if (c->dead) { // mã sau break, ret...: bỏ tới chỗ nối của khối đang mở
            if (op == OP_IF || op == OP_LOOP || op == OP_SWITCH) { skip++; continue; }
            if (skip) { if (op == OP_ENDIF || op == OP_ENDLOOP || op == OP_ENDSWITCH) skip--; continue; }
            if (op != OP_ELSE && op != OP_ENDIF && op != OP_ENDLOOP && op != OP_ENDSWITCH && op != OP_CASE && op != OP_DEFAULT && op != OP_LABEL) continue;
        }
        Flow *f = d ? &fl[d - 1] : NULL;
        switch (op) {
            case OP_IF: case OP_LOOP: case OP_SWITCH: {
                if (d == DEEP) { fail(c, "lồng quá sâu"); break; }
                f = &fl[d++]; memset(f, 0, sizeof *f); f->kind = op; f->merge = spv_id(m); if (op != OP_LOOP && !a) { fail(c, "lệnh rẽ nhánh thiếu toán hạng"); break; }
                if (op == OP_IF) { u32 cond = test(c, i, a), yes = spv_id(m); f->other = spv_id(m); SPV_OP(m, SPV_CODE, SpvOpSelectionMerge, f->merge, 0); SPV_OP(m, SPV_CODE, SpvOpBranchConditional, cond, yes, f->other); label(c, yes); }
                else if (op == OP_LOOP) { u32 body = spv_id(m); f->head = spv_id(m); f->cont = spv_id(m); jump(c, f->head); label(c, f->head); SPV_OP(m, SPV_CODE, SpvOpLoopMerge, f->merge, f->cont, 0); jump(c, body); label(c, body); }
                else {
                    u32 v = src(c, a, 1, U_), def = f->merge, n = 0, cap = 0, *w = NULL; int deep = 0; bool group = false; u32 cur = 0;
                    for (int j = k + 1; j < ph->to; j++) {
                        int q = c->ins[j].op; if (!deep && (q == OP_CASE || q == OP_DEFAULT)) {
                            if (!group) { cur = spv_id(m); lab[j - ph->from] = cur; group = true; }
                            if (q == OP_DEFAULT) { def = cur; continue; }
                            u32 val = c->ins[j].n ? c->op[c->ins[j].first].val[0] : 0; bool dup = false; for (u32 z = 0; z < n; z += 2) dup |= w[z] == val;
                            if (dup) continue;
                            if (n + 2 > cap) { cap = cap ? cap * 2 : 32; u32 *nw = cap < 65536 ? realloc(w, cap * 4ul) : NULL; if (!nw) { fail(c, "switch quá lớn"); break; } w = nw; }
                            w[n++] = val; w[n++] = cur; continue;
                        }
                        group = false;
                        if (q == OP_IF || q == OP_LOOP || q == OP_SWITCH) deep++; else if (q == OP_ENDIF || q == OP_ENDLOOP || q == OP_ENDSWITCH) { if (!deep) break; deep--; }
                    }
                    SPV_OP(m, SPV_CODE, SpvOpSelectionMerge, f->merge, 0); spv_put(m, SPV_CODE, (n + 3) << 16 | SpvOpSwitch); spv_put(m, SPV_CODE, v); spv_put(m, SPV_CODE, def); for (u32 z = 0; z < n; z++) spv_put(m, SPV_CODE, w[z]);
                    free(w); c->dead = true;
                }
                break;
            }
            case OP_ELSE: if (!f || f->kind != OP_IF || f->in_else) { fail(c, "else lạc chỗ"); break; } if (!c->dead) jump(c, f->merge); label(c, f->other); f->in_else = true; c->dead = false; break;
            case OP_ENDIF: if (!f || f->kind != OP_IF) { fail(c, "endif lạc chỗ"); break; } if (!c->dead) jump(c, f->merge); if (!f->in_else) { label(c, f->other); jump(c, f->merge); } label(c, f->merge); c->dead = false; d--; break;
            case OP_ENDLOOP: if (!f || f->kind != OP_LOOP) { fail(c, "endloop lạc chỗ"); break; } if (!c->dead) jump(c, f->cont); label(c, f->cont); jump(c, f->head); label(c, f->merge); c->dead = false; d--; break;
            case OP_CASE: case OP_DEFAULT: if (!f || f->kind != OP_SWITCH) { fail(c, "case lạc chỗ"); break; } if (lab[k - ph->from]) { if (!c->dead) jump(c, lab[k - ph->from]); label(c, lab[k - ph->from]); c->dead = false; } break;
            case OP_ENDSWITCH: if (!f || f->kind != OP_SWITCH) { fail(c, "endswitch lạc chỗ"); break; } if (!c->dead) jump(c, f->merge); label(c, f->merge); c->dead = false; d--; break;
            case OP_BREAK: case OP_BREAKC: case OP_CONTINUE: case OP_CONTINUEC: {
                bool brk = op == OP_BREAK || op == OP_BREAKC; u32 to = 0; for (int j = d; j-- && !to;) if (fl[j].kind == OP_LOOP || (brk && fl[j].kind == OP_SWITCH)) to = brk ? fl[j].merge : fl[j].cont;
                if (!to) { fail(c, "break hoặc continue ngoài vòng lặp"); break; }
                if (op == OP_BREAK || op == OP_CONTINUE) { jump(c, to); c->dead = true; } else if (!a) fail(c, "breakc thiếu toán hạng"); else label(c, split(c, test(c, i, a), to));
                break;
            }
            case OP_RET: fn_ret(c); c->dead = true; break;
            case OP_RETC: { if (!a) { fail(c, "retc thiếu toán hạng"); break; } u32 yes = spv_id(m), next = split(c, test(c, i, a), yes); label(c, yes); fn_ret(c); label(c, next); break; }
            case OP_DISCARD: {
                if (!a || c->stage != SH_PS) { fail(c, "discard sai chỗ"); break; }
                u32 yes = spv_id(m), next = split(c, test(c, i, a), yes); label(c, yes);
                if (c->o->demote) { if (!c->has[0]) { c->has[0] = 1; spv_cap(m, SpvCapabilityDemoteToHelperInvocation); spv_ext(m, "SPV_EXT_demote_to_helper_invocation"); } spv_op(m, SPV_CODE, SpvOpDemoteToHelperInvocation, 0, NULL); jump(c, next); } else spv_op(m, SPV_CODE, SpvOpKill, 0, NULL);
                label(c, next); break;
            }
            case OP_CALL: if (!a) fail(c, "call thiếu nhãn"); else call(c, fn_label(c, a)); break;
            case OP_CALLC: { if (i->n < 2) { fail(c, "callc thiếu toán hạng"); break; } u32 yes = spv_id(m), next = split(c, test(c, i, a), yes); label(c, yes); call(c, fn_label(c, a + 1)); jump(c, next); label(c, next); break; }
            case OP_LABEL: if (d || !a) { fail(c, "label lạc chỗ"); break; } if (!c->dead) fn_ret(c); fn_end(c); if (a->ix[0].imm >= 256 || c->ldef[a->ix[0].imm]) { fail(c, "nhãn hàm lạ hoặc trùng"); break; } c->ldef[a->ix[0].imm] = true; fn_begin(c, fn_label(c, a)); c->dead = false; break;
            default: alu(c, i);
        }
    }
    if (d) fail(c, "khối lệnh chưa đóng");
    if (!c->dead) fn_ret(c);
    fn_end(c);
out: free(lab);
}

// ---- khai báo ----
static Res *add_res(C *c, int cls, const Opnd *o, const Ins *i, int extra) { // extra: số từ của lệnh đứng trước số space (5.1)
    if (o->dim < 1 || (c->sm51 && o->dim != 3)) { fail(c, "khai báo tài nguyên sai số chiều"); return NULL; }
    for (int k = 0; k < c->nres; k++) if (c->res[k].r.cls == cls && c->res[k].id == o->ix[0].imm) { fail(c, "khai báo tài nguyên hai lần"); return NULL; }
    if (c->nres % 32 == 0) { if (c->nres >= 4096) { fail(c, "quá nhiều tài nguyên"); return NULL; } Res *n = realloc(c->res, (size_t)(c->nres + 32) * sizeof *n); if (!n) { fail(c, "hết bộ nhớ"); return NULL; } c->res = n; }
    Res *r = &c->res[c->nres++]; memset(r, 0, sizeof *r); r->r.cls = (u8)cls; r->id = r->r.reg = o->ix[0].imm; r->r.count = 1;
    if (c->sm51) {
        u32 lo = o->ix[1].imm, hi = o->ix[2].imm; if (hi < lo) { fail(c, "dải thanh ghi ngược"); return NULL; }
        r->r.reg = lo; r->r.count = hi == ~0u ? 0 : hi - lo + 1; if (i->ntail > (u32)extra) r->r.space = c->tok[i->tail + (u32)extra];
    }
    return r;
}
static u8 ret_comp(u32 t) { t &= 15; return t == 3 ? 1 : t == 4 ? 2 : 0; }
// Chọn thân hàm khi gắn class instance, rồi dùng CALL.
static bool scan(C *c) {
    const u32 *iface[256]={0}, *tables[256]={0};
    for (int j=0;j<c->nins;j++) {
        Ins *i=c->ins+j; const u32 *t=c->tok+i->tail;
        if (i->op==OP_DCL_IFACE) {
            if (i->ntail<4 || t[0]>=256 || (t[2]&65535)!=i->ntail-3 || iface[t[0]]) return fail(c,"bảng interface sai");
            iface[t[0]]=t;
        } else if (i->op==OP_DCL_FTABLE) {
            if (i->ntail<3 || t[0]>=256 || t[1]!=i->ntail-2 || tables[t[0]]) return fail(c,"bảng hàm sai");
            tables[t[0]]=t;
        } else if (i->op==OP_DCL_FBODY && (i->ntail!=1 || t[0]>=256)) return fail(c,"thân hàm sai");
    }
    for (int j=0;j<c->nins;j++) {
        Ins *i=c->ins+j;
        if (i->op==OP_LABEL && i->n && c->op[i->first].type==R_FBODY) c->op[i->first].type=R_LABEL;
        if (i->op!=OP_FCALL) continue;
        if (i->n!=1) return fail(c,"lệnh gọi interface sai");
        Opnd *a=c->op+i->first;
        if (a->type!=R_IFACE || a->dim!=2 || a->ix[0].rel>=0 || a->ix[1].rel>=0 || a->ix[0].imm>=256)
            return fail(c,"chưa hỗ trợ chỉ số interface tương đối");
        const u32 *t=iface[a->ix[0].imm];
        if (!t || a->ix[1].imm>=(t[2]>>16) || i->method>=t[1]) return fail(c,"interface ngoài biên");
        u32 slot=t[0]+a->ix[1].imm, id=t[3];
        if (c->o->class_tables) {
            if (slot>=c->o->class_count) return fail(c,"thiếu class instance");
            id=c->o->class_tables[slot];
            u32 k=0; while (k<(t[2]&65535) && t[3+k]!=id) k++;
            if (k==(t[2]&65535)) return fail(c,"class không khớp interface");
        }
        if (id>=256 || !tables[id] || tables[id][1]!=t[1] || tables[id][2+i->method]>=256) return fail(c,"sai bảng hàm");
        a->type=R_LABEL; a->dim=1; a->ix[0].imm=tables[id][2+i->method]; i->op=OP_CALL;
    }
    // đọc hết khai báo, và những gì cần biết trước khi sinh mã
    Shader *s = c->out; int stream = 0; c->ph[0] = (Phase){ 0, 0, c->nins, 0, 1, 0 }; c->nph = 1; bool hs = c->stage == SH_HS;
    if (hs) c->nph = 0;
    for (int k = 0; k < c->nins && !c->bad; k++) {
        const Ins *i = &c->ins[k]; const Opnd *o = i->n ? &c->op[i->first] : NULL; const u32 *t = c->tok + i->tail; u32 nt = i->ntail; Res *r;
#define TAIL(n) if (nt < (n)) return fail(c, "khai báo %d cụt", i->op)
        switch (i->op) {
            case OP_HS_DECLS: break;
            case OP_HS_CP: case OP_HS_FORK: case OP_HS_JOIN: if (!hs || c->nph == 64) return fail(c, "pha HS lạ"); if (c->nph) c->ph[c->nph - 1].to = k; c->ph[c->nph++] = (Phase){ i->op, k, c->nins, 0, 1, 0 }; break;
            case OP_DCL_FORK_N: case OP_DCL_JOIN_N: TAIL(1); if (!c->nph || t[0] > 1024) return fail(c, "số lần chạy pha lạ"); c->ph[c->nph - 1].inst = t[0]; break;
            case OP_DCL_FLAGS: c->refactor = i->ctl >> 11 & 1; s->early_z = i->ctl >> 13 & 1; break;
            case OP_DCL_CB: if (!(r = add_res(c, RES_CBV, o, i, 1))) return false; if (c->sm51) { TAIL(1); r->r.size = t[0]; } else r->r.size = o->dim > 1 ? o->ix[1].imm : 0; r->r.read = 1; break;
            case OP_DCL_SAMPLER: if (!(r = add_res(c, RES_SAMPLER, o, i, 0))) return false; r->r.compare = (i->ctl >> 11 & 15) == 1; break;
            case OP_DCL_RESOURCE: case OP_DCL_UAV_TYPED: TAIL(1); if (!(r = add_res(c, i->op == OP_DCL_RESOURCE ? RES_SRV : RES_UAV, o, i, 1))) return false; r->r.dim = (u8)dim_of(i->ctl >> 11 & 31); r->r.comp = ret_comp(t[0]); if (!shape(r->r.dim).nd) return fail(c, "chiều tài nguyên lạ"); goto uav;
            case OP_DCL_RES_RAW: case OP_DCL_UAV_RAW: if (!(r = add_res(c, i->op == OP_DCL_RES_RAW ? RES_SRV : RES_UAV, o, i, 0))) return false; r->r.dim = DIM_RAW; r->r.comp = 2; goto uav;
            case OP_DCL_RES_STRUCT: case OP_DCL_UAV_STRUCT: TAIL(1); if (!(r = add_res(c, i->op == OP_DCL_RES_STRUCT ? RES_SRV : RES_UAV, o, i, 1))) return false; r->r.dim = DIM_STRUCT; r->r.comp = 2; r->r.size = t[0]; if (!t[0] || t[0] % 4 || t[0] > 2048) return fail(c, "cỡ phần tử %u lạ", t[0]);
            uav: if (r->r.cls == RES_UAV) r->glc = i->ctl >> 16 & 1; else r->r.read = 1; break;
            case OP_DCL_TGSM_RAW: case OP_DCL_TGSM_STRUCT: {
                bool st = i->op == OP_DCL_TGSM_STRUCT; TAIL(1u + st); if (c->g_n == 64) return fail(c, "quá nhiều tgsm");
                Tgsm *g = &c->g[c->g_n++]; g->id = o->ix[0].imm; g->st = st; g->stride = t[0]; g->count = st ? t[1] : 1; if (!g->stride || g->stride % 4 || !g->count || (u64)g->stride * g->count > 1 << 20) return fail(c, "cỡ tgsm lạ"); break;
            }
            case OP_DCL_GROUP: TAIL(3); for (int j = 0; j < 3; j++) { s->local[j] = t[j]; if (!t[j] || t[j] > 4096) return fail(c, "cỡ nhóm luồng lạ"); } break;
            case OP_DCL_GS_PRIM: s->gs_in = i->ctl >> 11 & 63; break; case OP_DCL_GS_TOPO: s->gs_out = i->ctl >> 11 & 127; break; case OP_DCL_GS_MAX: TAIL(1); s->gs_max = t[0]; break; case OP_DCL_GS_INST: TAIL(1); c->gs_inst = t[0]; break;
            case OP_DCL_STREAM: if (o->ix[0].imm > 3 || c->stage != SH_GS) return fail(c, "luồng ra lạ"); stream = (int)o->ix[0].imm; if ((u32)stream + 1 > c->streams) c->streams = (u32)stream + 1; break;
            case OP_DCL_CP_IN: s->cp_in = i->ctl >> 11 & 63; break; case OP_DCL_CP_OUT: s->cp_out = i->ctl >> 11 & 63; break; case OP_DCL_DOMAIN: s->domain = i->ctl >> 11 & 3; break; case OP_DCL_PART: s->partition = i->ctl >> 11 & 7; break; case OP_DCL_TESS_PRIM: s->out_prim = i->ctl >> 11 & 7; break; case OP_DCL_MAXTESS: TAIL(1); c->maxtess = t[0]; break;
            case OP_DCL_INPUT: case OP_DCL_INPUT_SGV: case OP_DCL_INPUT_SIV: case OP_DCL_INPUT_PS: case OP_DCL_INPUT_PS_SGV: case OP_DCL_INPUT_PS_SIV: {
                u32 siv = 0, reg; if (i->op != OP_DCL_INPUT && i->op != OP_DCL_INPUT_PS) { TAIL(1); siv = t[0]; }
                if (o->type == R_PATCH) { reg = o->ix[0].imm; if (reg >= 32) return fail(c, "vpc%u ngoài biên", reg); c->patch_mask |= 1u << reg; break; }
                if (o->type != R_INPUT && o->type != R_ICP) break;                       // vThreadID, vPrim...: đọc thẳng khi dùng
                if (!o->dim) return fail(c, "đầu vào không có số");
                reg = o->ix[o->dim - 1].imm; if (reg >= 32) return fail(c, "v%u ngoài biên", reg);
                c->in_mask[reg] |= o->mask; if (c->stage == SH_PS && i->op != OP_DCL_INPUT) { u32 mode = i->ctl >> 11 & 15; if (mode || !c->in_mode[reg]) c->in_mode[reg] = mode ? mode : siv && siv != V_POS && siv != V_CLIP && siv != V_CULL ? 1 : 2; }
                for (int j = 0; j < 4; j++) if (siv && siv < 24 && (o->mask >> j & 1)) c->in_siv[reg][j] = (u8)siv;
                break;
            }
            case OP_DCL_OUTPUT: case OP_DCL_OUTPUT_SIV: case OP_DCL_OUTPUT_SGV: {
                u32 siv = 0, reg = o->dim ? o->ix[o->dim - 1].imm : 0; if (i->op != OP_DCL_OUTPUT) { TAIL(1); siv = t[0]; }
                if (o->type == R_ODEPTH || o->type == R_ODEPTH_GE || o->type == R_ODEPTH_LE) { c->ps_depth = s->writes_depth = true; c->depth_kind = o->type; break; }
                if (o->type == R_OMASK) { c->ps_mask = s->writes_coverage = true; break; }
                if (o->type == R_OSTENCIL) { c->ps_stencil = true; break; }
                if (o->type != R_OUTPUT) break;
                if (reg >= 32) return fail(c, "o%u ngoài biên", reg);
                if (hs && c->nph && c->ph[c->nph - 1].kind != OP_HS_CP) { c->patch_mask |= 1u << reg; for (int j = 0; j < 4; j++) if (siv && (o->mask >> j & 1)) c->psiv[reg][j] = (u8)siv; break; }
                c->out_mask[stream][reg] |= o->mask; if (c->nod == 128) return fail(c, "quá nhiều đầu ra");
                c->od[c->nod++] = (OutDecl){ (u8)reg, o->mask, (u8)(siv < 24 ? siv : 0), (u8)stream }; break;
            }
            case OP_DCL_IFACE: case OP_DCL_FTABLE: case OP_DCL_FBODY: break;
            case OP_LABEL: c->has_label = true; break;
        }
#undef TAIL
    }
    if (c->bad) return false;
    for (int k = 0; k < c->nop; k++) { // chỉ số động buộc cả bộ thành mảng (toán hạng khai báo không có chỉ số động)
        const Opnd *o = &c->op[k]; bool d0 = o->dim && o->ix[0].rel >= 0, d1 = o->dim > 1 && o->ix[1].rel >= 0;
        if (o->type == R_INPUT) { if (o->dim == 1) c->v_dyn |= d0; else c->va_dyn |= d1; } else if (o->type == R_ICP) c->va_dyn |= d1; else if (o->type == R_OUTPUT) { c->o_dyn |= d0; c->pc_dyn |= d0; } else if (o->type == R_PATCH) c->pc_dyn |= d0;
    }
    for (int k = 0; k < c->nins && !c->bad; k++) { // cách dùng UAV
        const Ins *i = &c->ins[k]; int op = i->op; if (dcl_ops((u32)op) >= 0) continue;
        if (op == OP_SYNC && (i->ctl >> 13 & 3)) c->uav_sync = true;
        for (int j = 0; j < i->n; j++) {
            const Opnd *o = &c->op[i->first + j]; if (o->type != R_UAV) continue;
            Res *r = find_res(c, RES_UAV, o); if (!r) return false;
            if (op == OP_ALLOC || op == OP_CONSUME) r->r.counter = 1; else if (op >= OP_A_AND && op <= OP_I_UMIN) r->r.read = r->r.written = 1, r->atomic = true; else if (op == OP_STORE_UAV || op == OP_STORE_RAW || op == OP_STORE_STRUCT) r->r.written = 1; else if (op != OP_RESINFO && op != OP_BUFINFO) r->r.read = 1;
        }
    }
    return !c->bad;
}

// ---- tài nguyên ----
static u32 off_var(C *c, const ShLoc *l, int n) { // bảng độ lệch: nhiều tài nguyên thường chung một bảng
    if (l->how == LOC_PUSH) return 1;
    if (l->how != LOC_SET || l->array) { fail(c, "bảng độ lệch phải là một buffer thường"); return 1; }
    for (int k = 0; k <= n; k++) for (int j = 0; j < 2; j++) { const Res *r = &c->res[k]; const ShLoc *q = j ? &r->coloc : &r->oloc; u32 v = j ? r->covar : r->ovar; if (v && q->how == LOC_SET && q->set == l->set && q->binding == l->binding) return v; }
    u32 v = gvar(c, SpvStorageClassStorageBuffer, c->t_sbuf); SPV_DECO(&c->m, v, SpvDecorationDescriptorSet, l->set); SPV_DECO(&c->m, v, SpvDecorationBinding, l->binding); SPV_DECO(&c->m, v, SpvDecorationNonWritable); return v;
}
static bool setup_res(C *c) {
    Spv *m = &c->m; c->t_sbuf = block_of(c, ty(c, U_, 1), 0, 4);
    for (int k = 0; k < c->nres; k++) {
        Res *r = &c->res[k]; r->loc = (ShLoc){ 0 }; if (!c->o->locate || !c->o->locate(c->o->who, c->stage, &r->r, &r->loc)) return fail(c, "không có chỗ cho tài nguyên loại %d thanh ghi %u space %u", r->r.cls, r->r.reg, r->r.space);
        if (r->r.counter) {
            ShRes q = r->r; q.dim = DIM_NONE; if (!c->o->locate(c->o->who, c->stage, &q, &r->cloc)) return fail(c, "không có chỗ cho bộ đếm u%u", r->r.reg);
            if (r->cloc.how == LOC_SET) r->cvar = desc_var(c, &r->cloc, &r->r, c->t_sbuf, SpvStorageClassStorageBuffer); else r->cvar = 1;
        }
        if (c->o->spec[2] && (r->r.cls == RES_SRV || r->r.cls == RES_UAV) && (r->r.dim == DIM_RAW || r->r.dim == DIM_STRUCT || (r->r.dim == DIM_TBUF && c->o->spec[2] & 2))) { // spec[2]: nơi gọi có descriptor không tròn lề. Bit 1: cả buffer có định dạng
            ShRes q = r->r; q.dim = DIM_NONE; q.counter = 2; if (r->loc.how == LOC_SET && c->o->locate(c->o->who, c->stage, &q, &r->oloc)) { r->off = true; r->ovar = off_var(c, &r->oloc, k); }
            q.counter = 3; if (r->r.counter && r->cloc.how == LOC_SET && c->o->locate(c->o->who, c->stage, &q, &r->coloc)) { r->coff = true; r->covar = off_var(c, &r->coloc, k); }
        }
        Shape sh = shape(r->r.dim);
        if (r->r.cls == RES_SAMPLER) { if (r->loc.how != LOC_SET) return fail(c, "sampler phải nằm trong descriptor"); r->obj = spv_unique(m, SpvOpTypeSampler, false, 0, NULL); r->var = desc_var(c, &r->loc, &r->r, r->obj, SpvStorageClassUniformConstant); }
        else if (r->r.cls == RES_CBV) {
            if (r->loc.how != LOC_SET) continue;
            u32 n = r->r.size ? r->r.size : 4096; r->obj = block_of(c, ty(c, U_, 4), n > 4096 ? 0 : n, 16); r->var = desc_var(c, &r->loc, &r->r, r->obj, n > 4096 ? SpvStorageClassStorageBuffer : SpvStorageClassUniform); if (n > 4096) SPV_DECO(m, r->var, SpvDecorationNonWritable);
        } else if (!sh.nd) {
            r->obj = c->t_sbuf; if (r->loc.how != LOC_SET) continue;
            r->var = desc_var(c, &r->loc, &r->r, r->obj, SpvStorageClassStorageBuffer);
        } else {
            if (r->loc.how != LOC_SET) return fail(c, "ảnh phải nằm trong descriptor");
            bool uav = r->r.cls == RES_UAV; int t = comp_t(r), fmt = SpvImageFormatUnknown; if (uav && (r->atomic || (r->r.read && c->o->spec[1] == 1))) fmt = t == F_ ? SpvImageFormatR32f : t == I_ ? SpvImageFormatR32i : SpvImageFormatR32ui;
            if (sh.dim == SpvDim1D) spv_cap(m, uav ? SpvCapabilityImage1D : SpvCapabilitySampled1D);
            if (sh.dim == SpvDimBuffer) spv_cap(m, uav ? SpvCapabilityImageBuffer : SpvCapabilitySampledBuffer);
            if (sh.dim == SpvDimCube && sh.arr) spv_cap(m, uav ? SpvCapabilityImageCubeArray : SpvCapabilitySampledCubeArray);
            if (sh.ms && uav) { spv_cap(m, SpvCapabilityStorageImageMultisample); if (sh.arr) spv_cap(m, SpvCapabilityImageMSArray); }
            if (uav && fmt == SpvImageFormatUnknown) { if (r->r.read) spv_cap(m, SpvCapabilityStorageImageReadWithoutFormat); if (r->r.written) spv_cap(m, SpvCapabilityStorageImageWriteWithoutFormat); }
            r->obj = SPV_TYPE(m, SpvOpTypeImage, ty(c, t, 1), (u32)sh.dim, 0, sh.arr, sh.ms, uav ? 2 : 1, (u32)fmt); r->var = desc_var(c, &r->loc, &r->r, r->obj, SpvStorageClassUniformConstant);
        }
        if (r->r.cls == RES_VS_BUFFER) {
            if (r->r.written) SPV_DECO(m, r->var, SpvDecorationNonReadable);
            else SPV_DECO(m, r->var, SpvDecorationNonWritable);
        }
        if (r->r.cls == RES_SRV && !sh.nd) SPV_DECO(m, r->var, SpvDecorationNonWritable);
        if (r->r.cls == RES_UAV) { if (!r->r.written) SPV_DECO(m, r->var, SpvDecorationNonWritable); if (!r->r.read) SPV_DECO(m, r->var, SpvDecorationNonReadable); if ((r->glc || c->uav_sync) && r->r.read) SPV_DECO(m, r->var, SpvDecorationCoherent); }
        if (r->loc.array) { // chỉ số động vào mảng descriptor
            bool buf = sh.dim == SpvDimBuffer; bool uav = r->r.cls == RES_UAV; if (sh.nd) spv_cap(m, buf ? (uav ? SpvCapabilityStorageTexelBufferArrayDynamicIndexing : SpvCapabilityUniformTexelBufferArrayDynamicIndexing) : uav ? SpvCapabilityStorageImageArrayDynamicIndexing : SpvCapabilitySampledImageArrayDynamicIndexing);
            else spv_cap(m, r->r.cls == RES_CBV && (r->r.size ? r->r.size : 4096) <= 4096 ? SpvCapabilityUniformBufferArrayDynamicIndexing : r->r.cls == RES_SAMPLER ? SpvCapabilitySampledImageArrayDynamicIndexing : SpvCapabilityStorageBufferArrayDynamicIndexing);
            bool nu = false; for (int j = 0; j < c->nop && !nu; j++) { const Opnd *o = &c->op[j]; int cls = o->type == R_CB ? RES_CBV : o->type == R_RESOURCE ? RES_SRV : o->type == R_UAV ? RES_UAV : o->type == R_SAMPLER ? RES_SAMPLER : -1; nu = cls == r->r.cls && o->ix[0].imm == r->id && is_nu(c, o); }
            if (nu) spv_cap(m, sh.nd ? (buf ? (uav ? SpvCapabilityStorageTexelBufferArrayNonUniformIndexing : SpvCapabilityUniformTexelBufferArrayNonUniformIndexing) : uav ? SpvCapabilityStorageImageArrayNonUniformIndexing : SpvCapabilitySampledImageArrayNonUniformIndexing) : r->r.cls == RES_CBV ? SpvCapabilityUniformBufferArrayNonUniformIndexing : r->r.cls == RES_SAMPLER ? SpvCapabilitySampledImageArrayNonUniformIndexing : SpvCapabilityStorageBufferArrayNonUniformIndexing);
        }
    }
    for (u32 k = 0; k < c->g_n; k++) c->g[k].var = gvar(c, SpvStorageClassWorkgroup, tarr(c, ty(c, U_, 1), c->g[k].stride / 4 * c->g[k].count));
    return !c->bad;
}

// ---- đầu vào, đầu ra ----
static const ShElem *elem_of(const ShElem *e, int n, u32 reg, u32 mask, int stream) { for (int k = 0; k < n; k++) if (e[k].reg == reg && (e[k].mask & mask) && (stream < 0 || e[k].stream == stream)) return &e[k]; return NULL; }
static int sm5_sig_t(const ShElem *e) { return !e || e->type == 3 ? F_ : e->type == 2 ? I_ : U_; }
static bool setup_io(C *c) {
    Spv *m = &c->m; Shader *s = c->out; int st = c->stage; u32 f4 = ty(c, F_, 4);
    if (s->vs_uav_compute)
        return rf_make(c, &c->v, 32, c->v_dyn, SpvStorageClassPrivate) &&
               rf_make(c, &c->vo, 32, c->o_dyn, SpvStorageClassPrivate);
    if (c->o->so_compute) {
        c->so_base = pvar(c, ty(c, U_, 1));
        c->so_n = pvar(c, ty(c, U_, 1));
        c->so_cut = pvar(c, ty(c, U_, 1));
        return rf_make(c, &c->v, 32, c->v_dyn, SpvStorageClassPrivate) &&
               rf_make(c, &c->vo, 32, c->o_dyn, SpvStorageClassPrivate);
    }
    bool arrayed = st == SH_GS || st == SH_HS || st == SH_DS, pass = st == SH_HS && (!c->nph || c->ph[0].kind != OP_HS_CP);
    if (st == SH_GS) { static const u8 nv[8] = { 0, 1, 2, 3, 0, 0, 4, 6 }; if (s->gs_in >= 8 || !nv[s->gs_in]) return fail(c, "GS nhận patch %u điểm: chưa hỗ trợ", s->gs_in); c->nvert = nv[s->gs_in]; }
    if (st == SH_HS || st == SH_DS) { c->nvert = s->cp_in; if (c->nvert > 32) return fail(c, "quá 32 điểm điều khiển"); if (!c->nvert) c->nvert = 1; }
    if (pass) { if (!s->cp_out) s->cp_out = s->cp_in; for (int k = 0; k < s->out_n; k++) if (s->out[k].reg < 32) { c->out_mask[0][s->out[k].reg] |= s->out[k].mask; c->in_mask[s->out[k].reg] |= s->out[k].mask; } }
    for (u32 r = 0; r < 32; r++) {
        u32 user = 0; for (int k = 0; k < 4; k++) if (c->in_mask[r] >> k & 1) { int v = c->in_siv[r][k]; if (arrayed || !v || (st == SH_PS && (v == V_CLIP || v == V_CULL))) user |= 1u << k; }
        if (!user || st == SH_CS) continue;
        if (arrayed) { c->invar[r] = gvar(c, SpvStorageClassInput, tarr(c, f4, c->nvert)); SPV_DECO(m, c->invar[r], SpvDecorationLocation, r); continue; }
        const ShElem *e = elem_of(s->in, s->in_n, r, user, -1); c->intype[r] = (u8)(st == SH_VS ? sm5_sig_t(e) : F_);
        c->invar[r] = gvar(c, SpvStorageClassInput, ty(c, c->intype[r], 4)); SPV_DECO(m, c->invar[r], SpvDecorationLocation, r);
        if (st != SH_PS) continue;
        u32 mode = c->in_mode[r]; if (sm5_sig_t(e) != F_) c->in_mode[r] = mode = 1;
        if ((c->o->spec[6] >> r) & 1) {
            if (mode != 4) return fail(c, "chế độ nội suy không khớp");
        } else spv_interpolation(m, s, c->invar[r], mode);
    }
    // hằng patch đếm Location từ 31 xuống (giống d3d_dxil.c) để không đè lên đầu ra theo đỉnh
    for (u32 r = 0; r < 32 && (st == SH_HS || st == SH_DS); r++) if (c->patch_mask >> r & 1) { c->patch_var[r] = gvar(c, st == SH_HS ? SpvStorageClassOutput : SpvStorageClassInput, f4); SPV_DECO(m, c->patch_var[r], SpvDecorationLocation, 31 - r); spv_op(m, SPV_DECOS, SpvOpDecorate, 2, (u32[]){ c->patch_var[r], SpvDecorationPatch }); }
    if (arrayed && c->va_dyn) c->va = pvar(c, tarr(c, tarr(c, ty(c, U_, 4), 32), c->nvert));
    rf_make(c, &c->v, 32, c->v_dyn, SpvStorageClassPrivate); rf_make(c, &c->vo, st == SH_PS ? XO_N : 32, c->o_dyn, SpvStorageClassPrivate); rf_make(c, &c->pc, 32, c->pc_dyn, SpvStorageClassPrivate);
    if (st == SH_CS) return !c->bad;

    if (st == SH_PS) {
        for (u32 r = 0; r < 8; r++) if (c->out_mask[0][r]) {
            const ShElem *e = elem_of(s->out, s->out_n, r, 15, -1); int t = sm5_sig_t(e); c->outtype[r] = (u8)t; c->ovar[0][r] = gvar(c, SpvStorageClassOutput, ty(c, t, 4));
            if (c->o->spec[0] == 1 && r == 1) { SPV_DECO(m, c->ovar[0][r], SpvDecorationLocation, 0); SPV_DECO(m, c->ovar[0][r], SpvDecorationIndex, 1); } else { SPV_DECO(m, c->ovar[0][r], SpvDecorationLocation, r); if (c->o->spec[0] == 1 && !r) SPV_DECO(m, c->ovar[0][r], SpvDecorationIndex, 0); }
        }
        return !c->bad;
    }
    if (c->nod && c->streams > 1) spv_cap(m, SpvCapabilityGeometryStreams);
    bool xfb = c->o->xfb && c->o->so_decl && st != SH_HS; int raster = xfb ? c->o->so_raster : 0; u32 used = 0;
    if (raster >= 0 && raster < 4) for (u32 r = 0; r < 32; r++) if (c->out_mask[raster][r]) {
        c->ovar[raster][r] = gvar(c, SpvStorageClassOutput, st == SH_HS ? tarr(c, f4, s->cp_out ? s->cp_out : 1) : f4); SPV_DECO(m, c->ovar[raster][r], SpvDecorationLocation, r); used |= 1u << r; if (c->streams > 1) SPV_DECO(m, c->ovar[raster][r], SpvDecorationStream, (u32)raster);
    }
    if (st == SH_HS) return !c->bad;
    for (int k = 0; k < c->nod; k++) { const OutDecl *d = &c->od[k]; if (d->stream != raster) continue; if (d->siv == V_CLIP) c->clipn += (u32)bits4(d->mask); else if (d->siv == V_CULL) c->culln += (u32)bits4(d->mask); }
    if (c->clipn > 8 || c->culln > 8) return fail(c, "quá 8 khoảng cắt");
#define OUTBI(var, bi, type) do { if (!c->var) { c->var = builtin(c, SpvStorageClassOutput, bi, type); if (c->streams > 1) SPV_DECO(m, c->var, SpvDecorationStream, (u32)raster); } } while (0)
    for (int k = 0; k < c->nod; k++) {
        const OutDecl *d = &c->od[k]; if (d->stream != raster) continue;
        switch (d->siv) {
            case V_POS: if (!c->posv) { OUTBI(posv, SpvBuiltInPosition, f4); spv_op(m, SPV_DECOS, SpvOpDecorate, 2, (u32[]){ c->posv, SpvDecorationInvariant }); } break;
            case V_CLIP: spv_cap(m, SpvCapabilityClipDistance); OUTBI(clipv, SpvBuiltInClipDistance, tarr(c, ty(c, F_, 1), c->clipn)); break;
            case V_CULL: spv_cap(m, SpvCapabilityCullDistance); OUTBI(cullv, SpvBuiltInCullDistance, tarr(c, ty(c, F_, 1), c->culln)); break;
            case V_LAYER: if (st != SH_GS) spv_cap(m, SpvCapabilityShaderLayer); OUTBI(layerv, SpvBuiltInLayer, ty(c, I_, 1)); break;
            case V_VPORT: spv_cap(m, st == SH_GS ? SpvCapabilityMultiViewport : SpvCapabilityShaderViewportIndex); OUTBI(vportv, SpvBuiltInViewportIndex, ty(c, I_, 1)); break;
            case V_PRIM: if (st == SH_GS) OUTBI(sprim, SpvBuiltInPrimitiveId, ty(c, I_, 1)); break;
        }
    }
    if (c->o->point_size && raster >= 0) { if (st == SH_GS) spv_cap(m, SpvCapabilityGeometryPointSize); if (st == SH_DS) spv_cap(m, SpvCapabilityTessellationPointSize); OUTBI(ptv, SpvBuiltInPointSize, ty(c, F_, 1)); }
    if (xfb) { // stream output: mỗi khai báo một biến riêng, đặt ở Location còn trống
        const SoField *d = c->o->so_decl; u32 off[4] = { 0 }, stride[4] = { 0 }, room[32]; for (int r = 0; r < 32; r++) room[r] = used >> r & 1 ? 0 : 4;
        spv_cap(m, SpvCapabilityTransformFeedback);
        for (u32 k = 0; k < c->o->so_count; k++) { if (d[k].slot > 3 || d[k].count > 4 || d[k].start > 3) return fail(c, "khai báo stream output %u hỏng", k); stride[d[k].slot] += d[k].count * 4u; }
        for (int k = 0; k < 4; k++) if (c->o->so_stride[k]) stride[k] = c->o->so_stride[k];
        for (u32 k = 0; k < c->o->so_count; k++) {
            u32 slot = d[k].slot, at = off[slot], n = d[k].count; off[slot] += n * 4; if (!d[k].name || !n) continue;     // chỗ trống
            const ShElem *e = NULL; for (int j = 0; j < s->out_n; j++) if (!strcasecmp(s->out[j].name, d[k].name) && s->out[j].index == d[k].index && s->out[j].stream == d[k].stream) e = &s->out[j];
            if (!e || !e->mask || e->reg >= 32) return fail(c, "stream output cần %s%u mà shader không ghi", d[k].name, d[k].index);
            u32 first = (u32)__builtin_ctz(e->mask) + d[k].start; if (first + n > 4) return fail(c, "stream output quá thành phần");
            int r = 31; while (r >= 0 && room[r] < n) r--;
            if (r < 0 || c->nxo == 128) return fail(c, "stream output cần nhiều chỗ hơn Vulkan cho");
            u32 v = gvar(c, SpvStorageClassOutput, ty(c, F_, (int)n)); SPV_DECO(m, v, SpvDecorationLocation, (u32)r); if (room[r] < 4) SPV_DECO(m, v, SpvDecorationComponent, 4 - room[r]);
            room[r] -= n; SPV_DECO(m, v, SpvDecorationXfbBuffer, slot); SPV_DECO(m, v, SpvDecorationXfbStride, stride[slot]); SPV_DECO(m, v, SpvDecorationOffset, at); if (c->streams > 1) SPV_DECO(m, v, SpvDecorationStream, d[k].stream);
            c->xo[c->nxo].stream = (u8)d[k].stream; c->xo[c->nxo].reg = e->reg; c->xo[c->nxo].start = (u8)first; c->xo[c->nxo].count = (u8)n; c->xo[c->nxo++].var = v;
        }
    }
    return !c->bad;
}
static u32 vo_load(C *c, u32 reg) { return load(c, ty(c, U_, 4), rf_ptr(c, &c->vo, reg, 0)); }
static void store_outputs(C *c, u32 stream) { // chép thanh ghi ra sang biến Output (VS, DS, và mỗi lần emit của GS)
    Spv *m = &c->m; if (stream > 3) return;
    int raster = c->o->xfb && c->o->so_decl ? c->o->so_raster : 0; u32 clip = 0, cull = 0; u32 pf = spv_ptr(m, SpvStorageClassOutput, ty(c, F_, 1));
    // Qua phép cắt trong không gian clip, u*w vẫn tuyến tính. PS nhân lại với 1/w.
    u32 mask = c->stage == SH_VS ? c->o->spec[6] : 0, w = 0;
    if (mask) {
        for (int k = 0; k < c->nod; k++) if (c->od[k].siv == V_POS && c->od[k].mask == 15)
            w = elem(c, cast(c, vo_load(c, c->od[k].reg), U_, F_, 4), F_, 4, 3);
        if (!w) { fail(c, "thiếu w để nội suy"); return; }
    }
    for (u32 r = 0; r < 32; r++) if (c->ovar[stream][r]) {
        u32 v = cast(c, vo_load(c, r), U_, F_, 4);
        if (mask >> r & 1) v = SPV_VAL(m, SpvOpVectorTimesScalar, ty(c, F_, 4), v, w);
        store(c, c->ovar[stream][r], v);
    }
    if ((int)stream == raster) {
        for (int k = 0; k < c->nod; k++) {
            const OutDecl *d = &c->od[k]; if (d->stream != stream || !d->siv || !d->mask) continue;
            u32 x = 0; if (d->siv != V_POS && d->siv != V_CLIP && d->siv != V_CULL) x = cast(c, elem(c, vo_load(c, d->reg), U_, 4, (u32)__builtin_ctz(d->mask)), U_, I_, 1);
            switch (d->siv) {
                case V_POS: store(c, c->posv, cast(c, vo_load(c, d->reg), U_, F_, 4)); break;
                case V_CLIP: case V_CULL: { u32 v = cast(c, vo_load(c, d->reg), U_, F_, 4); for (u32 j = 0; j < 4; j++) if (d->mask >> j & 1) store(c, SPV_VAL(m, SpvOpAccessChain, pf, d->siv == V_CLIP ? c->clipv : c->cullv, spv_u(m, d->siv == V_CLIP ? clip++ : cull++)), elem(c, v, F_, 4, j)); break; }
                case V_LAYER: store(c, c->layerv, x); break; case V_VPORT: store(c, c->vportv, x); break; case V_PRIM: if (c->sprim) store(c, c->sprim, x); break;
            }
        }
        if (c->ptv) store(c, c->ptv, spv_f(m, 1));
    }
    for (int k = 0; k < c->nxo; k++) if (c->xo[k].stream == stream) { u8 s[4]; for (int j = 0; j < c->xo[k].count; j++) s[j] = (u8)(c->xo[k].start + j); int n = c->xo[k].count; store(c, c->xo[k].var, cast(c, pick(c, vo_load(c, c->xo[k].reg), U_, n, s), U_, F_, n)); }
}
// Read aligned R32 vectors. Push constants are word offset, stride,
// instance divisor (UINT_MAX for per-vertex), and packed count/width.
static u32 fetch_vertex(C *c,int f,u32 vertex,u32 instance_id,u32 first_instance) {
    Spv *m=&c->m;
    u32 u=ty(c,U_,1), zero=spv_u(m,0), one=spv_u(m,1), p[4], v[4];
    u32 ptr=spv_ptr(m,SpvStorageClassStorageBuffer,u);
    int resource=c->nres-2-!!c->out->out_n-c->out->fetch_n+f;
    if (c->out->fetch_n>VS_FETCH_INLINE) {
        // The metadata SRV immediately precedes the contiguous fetch SRVs.
        u32 meta=c->res[resource-f-1].var;
        for (int j=0;j<4;j++) {
            u32 at=SPV_VAL(m,SpvOpAccessChain,ptr,meta,zero,spv_u(m,4*f+j));
            p[j]=load(c,u,at);
        }
    } else {
        for (int j=0;j<4;j++) p[j]=load(c,u,push_ptr(c,spv_u(m,4+4*f+j)));
    }
    u32 pack=op2(c,SpvOpShiftRightLogical,U_,1,p[1],spv_u(m,29));
    p[1]=op2(c,SpvOpBitwiseAnd,U_,1,p[1],spv_u(m,0x1fffffffu));
    u32 fixed=op2(c,SpvOpIEqual,B_,1,p[2],zero);
    u32 step=sel(c,U_,1,fixed,one,p[2]);
    u32 inst=op2(c,SpvOpUDiv,U_,1,instance_id,step);
    inst=op2(c,SpvOpIAdd,U_,1,first_instance,sel(c,U_,1,fixed,zero,inst));
    u32 ix=sel(c,U_,1,op2(c,SpvOpIEqual,B_,1,p[2],spv_u(m,~0u)),vertex,inst);
    ix=sel(c,U_,1,op2(c,SpvOpIEqual,B_,1,p[1],zero),zero,ix);
    u32 count=op2(c,SpvOpBitwiseAnd,U_,1,p[3],spv_u(m,0x3fffffffu));
    u32 width=op2(c,SpvOpShiftRightLogical,U_,1,p[3],spv_u(m,30));
    u32 valid=op2(c,SpvOpULessThan,B_,1,ix,count);
    u32 start=op2(c,SpvOpIAdd,U_,1,p[0],op2(c,SpvOpIMul,U_,1,ix,p[1]));
    for (int j=0;j<4;j++) {
        u32 has=op2(c,SpvOpUGreaterThanEqual,B_,1,width,spv_u(m,j));
        u32 safe=sel(c,U_,1,valid,sel(c,U_,1,has,uadd(c,start,j),zero),zero);
        u32 addr=SPV_VAL(m,SpvOpAccessChain,ptr,c->res[resource].var,zero,safe);
        u32 fallback=j==3?spv_u(m,c->out->fetch_type[f]==3?0x3f800000u:1u):zero;
        v[j]=sel(c,U_,1,valid,sel(c,U_,1,has,load(c,u,addr),fallback),zero);
    }
    u32 raw=join(c,U_,4,v);
    if (c->out->fetch_type[f]!=3) return raw;
    u32 half0=SPV_GLSL(m,ty(c,F_,2),GLSLstd450UnpackHalf2x16,v[0]);
    u32 half1=SPV_GLSL(m,ty(c,F_,2),GLSLstd450UnpackHalf2x16,v[1]);
    u32 four=SPV_VAL(m,SpvOpCompositeConstruct,ty(c,F_,4),half0,half1);
    u32 two=SPV_VAL(m,SpvOpCompositeConstruct,ty(c,F_,4),half0,spv_f(m,0),spv_f(m,1));
    u32 unpacked[]={two,four,
        SPV_GLSL(m,ty(c,F_,4),GLSLstd450UnpackUnorm4x8,v[0]),
        SPV_GLSL(m,ty(c,F_,4),GLSLstd450UnpackSnorm4x8,v[0])};
    for (int i=0;i<4;i++) {
        u32 match=op2(c,SpvOpIEqual,B_,1,pack,spv_u(m,i+1));
        raw=sel(c,U_,4,splat(c,match,B_,4),cast(c,unpacked[i],F_,U_,4),raw);
    }
    return sel(c,U_,4,splat(c,valid,B_,4),raw,nul(c,ty(c,U_,4)));
}
static void load_inputs(C *c,u32 vertex_id,u32 instance_id) {
    Spv *m = &c->m; int st = c->stage; u32 u4 = ty(c, U_, 4);
    if (c->o->so_compute) {
        u32 id = elem(c, bi_in(c, SpvBuiltInGlobalInvocationId, U_, 3), U_, 3, 0);
        u32 stride = load(c, ty(c, U_, 1), so_ptr(c, spv_u(m, 0)));
        store(c, c->so_base, uadd(c, op2(c, SpvOpIMul, U_, 1, id, stride), 1));
        for (u32 r = 0; r < 32; r++) if (c->in_mask[r]) {
            u32 a[4];
            for (u32 j = 0; j < 4; j++) {
                int sv = st == SH_VS ? c->in_siv[r][j] : 0;
                a[j] = sv ? sysval(c, sv) : load(c, ty(c, U_, 1), so_at(c, 4 + 4*r + j));
            }
            store(c, rf_ptr(c, &c->v, r, 0), spv_val(m, SpvOpCompositeConstruct, u4, 4, a));
        }
        return;
    }
    if (st == SH_DS) for (u32 r = 0; r < 32; r++) if (c->patch_var[r]) store(c, rf_ptr(c, &c->pc, r, 0), cast(c, load(c, ty(c, F_, 4), c->patch_var[r]), F_, U_, 4));
    if (c->va) for (u32 r = 0; r < 32; r++) if (c->invar[r]) for (u32 k = 0; k < c->nvert; k++)
        store(c, SPV_VAL(m, SpvOpAccessChain, spv_ptr(m, SpvStorageClassPrivate, u4), c->va, spv_u(m, k), spv_u(m, r)), cast(c, load(c, ty(c, F_, 4), SPV_VAL(m, SpvOpAccessChain, spv_ptr(m, SpvStorageClassInput, ty(c, F_, 4)), c->invar[r], spv_u(m, k))), F_, U_, 4));
    if (st != SH_VS && st != SH_PS) return;
    // All fetches in a replay lane share the index and the indirect bases.
    // Keep SV_VertexID relative to the draw even for negative BaseVertex.
    u32 vertex=0,first_instance=0;
    if (c->out->fetch_n) {
        u32 u=ty(c,U_,1), ptr=spv_ptr(m,SpvStorageClassStorageBuffer,u), bases[2];
        for (int j=0;j<2;j++) {
            u32 at=SPV_VAL(m,SpvOpAccessChain,ptr,c->res[c->nres-2].var,spv_u(m,0),spv_u(m,8+j));
            bases[j]=op2(c,SpvOpIAdd,U_,1,load(c,u,push_ptr(c,spv_u(m,2+j))),load(c,u,at));
        }
        vertex=op2(c,SpvOpIAdd,U_,1,vertex_id,bases[0]);
        first_instance=bases[1];
    }
    for (u32 r = 0; r < 32 && !c->bad; r++) if (c->in_mask[r]) {
        u32 v = c->invar[r] ? cast(c, load(c, ty(c, c->intype[r], 4), c->invar[r]), c->intype[r], U_, 4) : nul(c, u4);
        for (int f=0;f<c->out->fetch_n;f++)
            if (r==c->out->fetch_reg[f]) v=fetch_vertex(c,f,vertex,instance_id,first_instance);
        if (st == SH_PS && (c->o->spec[6] >> r & 1)) {
            u32 f4 = ty(c, F_, 4);
            u32 coord = load(c, f4, builtin(c, SpvStorageClassInput, SpvBuiltInFragCoord, f4));
            u32 inv = elem(c, coord, F_, 4, 3);
            v = cast(c, SPV_VAL(m, SpvOpVectorTimesScalar, f4, cast(c, v, U_, F_, 4), inv), F_, U_, 4);
        }
        // dcl_input_ps_siv chỉ khai các kênh được đọc, có thể chỉ có z.
        u32 frag = 0;
        for (u32 k = 0; k < 4; k++) {
            int q = c->in_siv[r][k];
            if (!q || (st == SH_PS && (q == V_CLIP || q == V_CULL))) continue;
            u32 x;
            if (q == V_POS && st == SH_PS) {
                if (!frag) frag = load(c, ty(c, F_, 4), builtin(c, SpvStorageClassInput, SpvBuiltInFragCoord, ty(c, F_, 4)));
                x = elem(c, frag, F_, 4, k);
                if (k == 3) x = op2(c, SpvOpFDiv, F_, 1, spv_f(m, 1), x);
                x = cast(c, x, F_, U_, 1);
            } else if (q == V_POS) { fail(c, "SV_Position ở đầu vào VS"); break; }
            else if (vertex_id && q==V_VERTEX) x=vertex_id;
            else if (instance_id && q==V_INST) x=instance_id;
            else x = sysval(c, q);
            v = SPV_VAL(m, SpvOpCompositeInsert, u4, x, v, k);
        }
        store(c, rf_ptr(c, &c->v, r, 0), v);
    }
}

// ---- main ----
#define MODE(...) SPV_OP(m, SPV_MODES, SpvOpExecutionMode, c->main_fn, __VA_ARGS__)
static void main_hs(C *c) {
    Spv *m = &c->m; Shader *s = c->out; u32 P = spv_ptr(m, SpvStorageClassOutput, ty(c, F_, 4)), id = bi_in(c, SpvBuiltInInvocationId, I_, 1); int k = 0;
    if (c->nph && c->ph[0].kind == OP_HS_CP) { call(c, c->ph[0].fn); k = 1; for (u32 r = 0; r < 32; r++) if (c->ovar[0][r]) store(c, SPV_VAL(m, SpvOpAccessChain, P, c->ovar[0][r], id), cast(c, vo_load(c, r), U_, F_, 4)); }
    else for (u32 r = 0; r < 32; r++) if (c->ovar[0][r] && c->invar[r]) store(c, SPV_VAL(m, SpvOpAccessChain, P, c->ovar[0][r], id), load(c, ty(c, F_, 4), SPV_VAL(m, SpvOpAccessChain, spv_ptr(m, SpvStorageClassInput, ty(c, F_, 4)), c->invar[r], clamp_ix(c, id, c->nvert))));
    SPV_OP(m, SPV_CODE, SpvOpControlBarrier, spv_u(m, SpvScopeWorkgroup), spv_u(m, SpvScopeInvocation), spv_u(m, 0));
    u32 yes = spv_id(m), next = split(c, SPV_VAL(m, SpvOpIEqual, spv_bool(m), id, spv_u(m, 0)), yes); label(c, yes);
    for (; k < c->nph; k++) for (u32 j = 0; j < c->ph[k].inst; j++) { store(c, c->phinst, spv_u(m, j)); call(c, c->ph[k].fn); }
    u32 outer = 0, inner = 0, pf = spv_ptr(m, SpvStorageClassOutput, ty(c, F_, 1));
    for (u32 r = 0; r < 32; r++) if (c->patch_var[r]) {
        u32 v = cast(c, load(c, ty(c, U_, 4), rf_ptr(c, &c->pc, r, 0)), U_, F_, 4); store(c, c->patch_var[r], v);
        for (u32 j = 0; j < 4; j++) {
            int q = c->psiv[r][j], o = -1, in = -1; if (q >= V_QU0 && q <= V_QV1) o = q - V_QU0; else if (q == V_QIU || q == V_QIV) in = q - V_QIU; else if (q >= V_TU && q <= V_TW) o = q - V_TU; else if (q == V_TI) in = 0; else if (q == V_DENSITY) o = 0; else if (q == V_DETAIL) o = 1;
            if (o < 0 && in < 0) continue;
            if (o >= 0 && !outer) { outer = builtin(c, SpvStorageClassOutput, SpvBuiltInTessLevelOuter, tarr(c, ty(c, F_, 1), 4)); spv_op(m, SPV_DECOS, SpvOpDecorate, 2, (u32[]){ outer, SpvDecorationPatch }); }
            if (in >= 0 && !inner) { inner = builtin(c, SpvStorageClassOutput, SpvBuiltInTessLevelInner, tarr(c, ty(c, F_, 1), 2)); spv_op(m, SPV_DECOS, SpvOpDecorate, 2, (u32[]){ inner, SpvDecorationPatch }); }
            u32 e = elem(c, v, F_, 4, j); if (c->maxtess) e = sel(c, F_, 1, SPV_VAL(m, SpvOpFOrdGreaterThan, spv_bool(m), e, spv_const(m, ty(c, F_, 1), c->maxtess)), spv_const(m, ty(c, F_, 1), c->maxtess), e); // giữ nguyên NaN để patch bị bỏ
            store(c, SPV_VAL(m, SpvOpAccessChain, pf, o >= 0 ? outer : inner, spv_u(m, (u32)(o >= 0 ? o : in))), e);
        }
    }
    jump(c, next); label(c, next); MODE(SpvExecutionModeOutputVertices, s->cp_out ? s->cp_out : 1);
    MODE(s->partition == 3 ? SpvExecutionModeSpacingFractionalOdd : s->partition == 4 ? SpvExecutionModeSpacingFractionalEven : SpvExecutionModeSpacingEqual);
    if (s->out_prim == 1) MODE(SpvExecutionModePointMode); else MODE(s->out_prim == 4 ? SpvExecutionModeVertexOrderCcw : SpvExecutionModeVertexOrderCw);
}
static void main_ps(C *c) {
    Spv *m = &c->m; for (u32 r = 0; r < 8; r++) if (c->ovar[0][r]) store(c, c->ovar[0][r], cast(c, vo_load(c, r), U_, c->outtype[r], 4));
    if (c->ps_depth) { u32 v = builtin(c, SpvStorageClassOutput, SpvBuiltInFragDepth, ty(c, F_, 1)); store(c, v, cast(c, elem(c, vo_load(c, XO_DEPTH), U_, 4, 0), U_, F_, 1)); MODE(SpvExecutionModeDepthReplacing); if (c->depth_kind != R_ODEPTH) MODE(c->depth_kind == R_ODEPTH_GE ? SpvExecutionModeDepthGreater : SpvExecutionModeDepthLess); }
    if (c->ps_mask) { u32 v = builtin(c, SpvStorageClassOutput, SpvBuiltInSampleMask, tarr(c, ty(c, I_, 1), 1)); store(c, SPV_VAL(m, SpvOpAccessChain, spv_ptr(m, SpvStorageClassOutput, ty(c, I_, 1)), v, spv_u(m, 0)), cast(c, elem(c, vo_load(c, XO_MASK), U_, 4, 0), U_, I_, 1)); }
    if (c->ps_stencil) { spv_cap(m, SpvCapabilityStencilExportEXT); spv_ext(m, "SPV_EXT_shader_stencil_export"); u32 v = builtin(c, SpvStorageClassOutput, SpvBuiltInFragStencilRefEXT, ty(c, I_, 1)); store(c, v, cast(c, elem(c, vo_load(c, XO_STENCIL), U_, 4, 0), U_, I_, 1)); MODE(SpvExecutionModeStencilRefReplacingEXT); }
    MODE(SpvExecutionModeOriginUpperLeft); if (c->out->early_z) MODE(SpvExecutionModeEarlyFragmentTests);
}
// Keep the original raster descriptors. Only the one independent buffer
// UAV operation is dispatched separately. A second UAV can introduce
// aliasing or observe the counter, so never detach it here.
static const u8 split_kind[] = {3,4,5,0,1,6,7,8,9}; // OP_A_AND .. OP_A_UMIN
static int split_buffer_slot(const C *c) {
    if (c->sm51 || c->o->xfb || c->uav_sync) return -1;
    int raw=-1;
    for (int j=0;j<c->nres;j++) {
        const ShRes *r=&c->res[j].r;
        if (r->cls==RES_CBV || r->cls==RES_SRV || r->cls==RES_SAMPLER) continue;
        if (raw>=0 || r->cls!=RES_UAV || (r->dim!=DIM_RAW && r->dim!=DIM_STRUCT) ||
            r->count!=1 || r->counter) return -1;
        raw=j;
    }
    return raw;
}
// Match do_atomic()/word_at(). A structured address is (element, byte within
// element), whereas a raw address is in bytes. Both descriptors expose uint[].
// Keep offsets relative to the view; gs_sum_prepare adds its alignment bias.
static bool split_word(const ShRes *res,const Opnd *addr,u32 *word) {
    if (addr->type!=R_IMM32 || addr->dim || addr->mod ||
        (addr->comps!=1 && addr->comps!=2)) return false;
    u64 byte=addr->val[addr->swz[0]];
    if (res->dim==DIM_STRUCT) {
        u32 offset=addr->val[addr->swz[1]];
        if (addr->comps!=2 || offset>=res->size) return false;
        byte=byte*res->size+offset;
    }
    if ((byte&3) || byte>0xffffffffu) return false;
    *word=(u32)(byte>>2);
    return true;
}
static void split_detach(C *c,int raw,int instruction) {
    c->ins[instruction].op=OP_NOP;
    c->ins[instruction].n=0;
    --c->nres;
    if (raw<c->nres)
        memmove(&c->res[raw],&c->res[raw+1],(c->nres-raw)*sizeof *c->res);
}
static bool split_math(const C *c,const Ins *i);
// Reduce one unconditional, unobserved atomic per patch. CP and fork
// multiplicity come from HS declarations, never from rasterized vertices.
static bool split_hull(C *c,int uav) {
    Shader *s = c->out;
    if (!s->cp_in || s->cp_in > 32 || !s->cp_out || s->cp_out > 32) return false;
    int atomic = -1;
    for (int j=0; j<c->nph; ++j) {
        const Phase *p=&c->ph[j];
        bool cp=p->kind==OP_HS_CP, ended=false;
        u32 repeats=cp?s->cp_out:p->inst;
        for (int k=p->from; k<p->to; ++k) {
            Ins *i=&c->ins[k];
            if (dcl_ops(i->op)>=0) continue;
            if (ended) return false;
            if (i->op==OP_RET) { ended=true; continue; }
            if (split_math(c,i)) continue;
            if (i->op<OP_A_AND || i->op>OP_A_UMIN || i->op==OP_A_CMP ||
                atomic>=0 || !repeats || i->n!=3) return false;
            const Opnd *a=&c->op[i->first];
            if (a[0].type!=R_UAV || a[0].dim!=1 || a[0].ix[0].rel>=0 ||
                a[0].ix[0].imm!=c->res[uav].r.reg || a[2].mod ||
                !split_word(&c->res[uav].r,a+1,&s->gs_sum_word)) return false;
            u32 value;
            if (a[2].type==R_IMM32) {
                value=a[2].val[a[2].swz[0]];
                if (i->op==OP_A_IADD) value*=repeats;
                if (i->op==OP_A_XOR && !(repeats&1)) value=0;
            } else {
                if (!cp || i->op!=OP_A_OR || a[2].type!=R_TEMP ||
                    k==p->from || a[2].dim!=1 || a[2].ix[0].rel>=0) return false;
                const Ins *prev=&c->ins[k-1];
                if (prev->op!=OP_ISHL || prev->n!=3) return false;
                const Opnd *b=&c->op[prev->first];
                if (b[0].type!=R_TEMP || b[0].dim!=1 || b[0].ix[0].rel>=0 ||
                    b[0].ix[0].imm!=a[2].ix[0].imm || b[0].mask!=1 || a[2].swz[0] ||
                    b[1].type!=R_IMM32 || b[1].mod || b[2].type!=R_CPID || b[2].mod) return false;
                value=0;
                for (u32 id=0;id<repeats;id++) value|=b[1].val[b[1].swz[0]]<<id;
            }
            s->gs_sum_value=value;
            s->gs_sum_kind=split_kind[i->op-OP_A_AND];
            s->gs_sum_slot=c->res[uav].r.reg;
            atomic=k;
        }
    }
    if (atomic<0) return false;
    split_detach(c,uav,atomic);
    return true;
}
// Prove the three outer factors of a triangular patch only for straight-line
// constant stores. Reject aliases, computed values and conditional writes.
// Recognize outer factors loaded from components of cb[PrimitiveID]. Track
// individual temp lanes because DXBC packs the fork and patch indices.
static u8 dynamic_hull_activity(C *c) {
    bool quad=c->out->domain==3;
    if (c->sm51 || (!quad && c->out->domain!=2)) return 0;
    int base=quad?V_QU0:V_TU, edges=quad?4:3;
    int slot=-1;
    unsigned seen=0, lanes=0, map=0, inner=0;
    for (int j=0;j<c->nph;j++) {
        const Phase *p=&c->ph[j];
        if (p->kind==OP_HS_CP) continue;
        int source[32][4]={{0}};
        bool ended=false;
        for (int k=p->from;k<p->to;k++) {
            const Ins *i=&c->ins[k];
            if (dcl_ops(i->op)>=0 || i->op==OP_NOP) continue;
            if (ended) return 0;
            if (i->op==OP_RET) { ended=true; continue; }
            if (i->op!=OP_MOV || i->n!=2) return 0;
            const Opnd *a=&c->op[i->first];
            u32 reg=a->ix[0].imm;
            if (a->dim!=1 || reg>=32 || a[1].mod || !a->mask) return 0;
            if (a->type==R_TEMP) {
                if (a->ix[0].rel>=0 || (a[1].type!=R_PRIMID && a[1].type!=R_FORKID)) return 0;
                for (int m=0;m<4;m++) if (a->mask&(1<<m)) source[reg][m]=a[1].type;
                continue;
            }
            if (a->type!=R_OUTPUT || a->mask!=1 || a[1].type!=R_CB || a[1].dim!=2 ||
                a[1].ix[0].rel>=0 || a[1].ix[0].imm>=14 || a[1].ix[1].imm ||
                a[1].ix[1].rel<0 || a[1].swz[0]>=4) return 0;
            int cb=(int)a[1].ix[0].imm;
            if (slot!=-1 && cb!=slot) return 0;
            slot=cb;
            int rel[]={a[1].ix[1].rel,a->ix[0].rel};
            for (int r=0;r<2;r++) if (rel[r]>=0) {
                const Opnd *v=&c->op[rel[r]];
                if (v->type!=R_TEMP || v->dim!=1 || v->ix[0].rel>=0 ||
                    v->ix[0].imm>=32 || v->mod || v->swz[0]>=4 ||
                    source[v->ix[0].imm][v->swz[0]]!=(r?R_FORKID:R_PRIMID)) return 0;
            }
            if (rel[1]>=0 && p->kind!=OP_HS_FORK) return 0;
            u32 count=rel[1]>=0?p->inst:1;
            if (!count || count>32-reg) return 0;
            for (u32 t=reg;t<reg+count;t++) {
                int q=c->psiv[t][0]-base;
                if (q<0 || q>=edges+(quad?2:1) || (seen&(1u<<q))) return 0;
                seen|=1u<<q;
                if (q<edges) lanes|=1u<<a[1].swz[0];
                else inner++;
                map|=a[1].swz[0]<<(2*q);
            }
        }
    }
    unsigned outer=(1u<<edges)-1;
    if ((seen&outer)!=outer || slot<0 || !lanes) return 0;
    if (inner==(quad?2u:1u) && c->out->partition==1 && (c->out->out_prim==3 || c->out->out_prim==4)
        && (!c->maxtess || c->maxtess==0x42800000)) {
        c->out->tess_triangles=c->out->tess_vertices=0xffff;
        c->out->tess_factor_map=(u16)(map|(quad?4096u:0u));
    }
    c->out->tess_lanes=(u8)lanes;
    return (u8)(3+slot);
}
static u8 hull_activity(C *c) {
    bool exact=c->out->partition==1 && (c->out->out_prim==3 || c->out->out_prim==4);
    u32 boundary=0, inner=0, inner_v=0;
    bool quad=c->out->domain==3;
    if (!quad && c->out->domain!=2) return 0;
    int base=quad?V_QU0:V_TU, edges=quad?4:3;
    u32 seen=0, positive=0;
    for (int j=0;j<c->nph;++j) {
        const Phase *p=&c->ph[j];
        if (p->kind==OP_HS_CP) continue;
        int fork_reg=-1;
        bool ended=false;
        for (int k=p->from;k<p->to;++k) {
            const Ins *i=&c->ins[k];
            if (dcl_ops(i->op)>=0 || i->op==OP_NOP) continue;
            if (ended) return 0;
            if (i->op==OP_RET) { ended=true; continue; }
            if (i->op!=OP_MOV || i->n!=2) return 0;
            const Opnd *a=&c->op[i->first];
            if (a[0].dim!=1 || a[0].mask!=1 || a[1].mod || a[0].ix[0].imm>=32) return 0;
            if (a[0].type==R_TEMP && a[1].type==R_FORKID && a[0].ix[0].rel<0) {
                fork_reg=(int)a[0].ix[0].imm;
                continue;
            }
            if (a[0].type!=R_OUTPUT || (a[1].type!=R_IMM32 && a[1].type!=R_ICB)) return 0;
            u32 n=1, start=a[0].ix[0].imm;
            if (a[0].ix[0].rel>=0) {
                const Opnd *r=&c->op[a[0].ix[0].rel];
                if (p->kind!=OP_HS_FORK || fork_reg<0 || r->type!=R_TEMP || r->dim!=1 ||
                    r->ix[0].rel>=0 || r->ix[0].imm!=(u32)fork_reg || r->swz[0] || r->mod) return 0;
                n=p->inst;
            }
            if (!n || n>32-start) return 0;
            // FXC packs nonuniform constant factors in an immediate buffer
            // indexed by the same fork lane as the patch output array.
            bool icb=a[1].type==R_ICB;
            if (icb) {
                if (a[1].dim!=1 || a[1].ix[0].imm>=c->nicb) return 0;
                if (a[1].ix[0].rel>=0) {
                    const Opnd *r=&c->op[a[1].ix[0].rel];
                    if (a[0].ix[0].rel<0 || r->type!=R_TEMP || r->dim!=1 ||
                        r->ix[0].rel>=0 || r->ix[0].imm!=(u32)fork_reg || r->swz[0] || r->mod ||
                        n>c->nicb-a[1].ix[0].imm) return 0;
                }
            }
            for (u32 t=start;t<start+n;t++) {
                int q=c->psiv[t][0]-base;
                if (q<0 || q>=edges+(quad?2:1) || (seen&(1u<<q))) return 0;
                seen|=1u<<q;
                u32 v=a[1].val[a[1].swz[0]], segments=0;
                if (icb) {
                    u32 idx=a[1].ix[0].imm+(a[1].ix[0].rel<0?0:t-start);
                    v=c->icb[4*idx+a[1].swz[0]];
                }
                if (v>0 && v<=0x7f800000) {
                    if (c->maxtess && v>c->maxtess) v=c->maxtess;
                    if (v>=0x42800000) segments=64;
                    else if (v<=0x3f800000) segments=1;
                    else {
                        float factor;
                        memcpy(&factor,&v,sizeof factor);
                        segments=(u32)factor;
                        if ((float)segments<factor) ++segments;
                    }
                } else if (q<edges) continue; // zero, negative or NaN culls the patch
                else segments=1;
                if (q==edges) { inner=segments; continue; }
                if (q==edges+1) { inner_v=segments; continue; }
                boundary+=segments;
                positive|=1u<<q;
            }
        }
    }
    u32 outer=(1u<<edges)-1;
    if ((seen&outer)!=outer) return 0;
    if (positive!=outer) return 1;
    if (exact && inner && (!quad || inner_v)) {
        // Keep in sync with DYNAMIC_PATCH. Nontrivial patches need a
        // first interior ring even when the supplied inner factor is one.
        u32 interior;
        if (quad) {
            if (boundary>4 || inner>1 || inner_v>1) {
                if (inner==1) inner=2;
                if (inner_v==1) inner_v=2;
            }
            interior=(inner-1)*(inner_v-1);
        } else {
            if (boundary>3 && inner==1) inner=2;
            u32 h=inner>>1;
            interior=(inner&1)?3*h*h:1+3*h*(h-1);
        }
        c->out->tess_vertices=(u16)(boundary+interior);
        c->out->tess_triangles=(u16)(boundary+2*interior-2);
    }
    return 2;
}
// A compiler may schedule independent raster math before a constant atomic.
// Keep that math in place. Never step across a branch, return or memory access.
static bool split_math(const C *c,const Ins *i) {
    switch(i->op) {
    case OP_NOP: return true;
    case OP_MOV: case OP_MOVC: case OP_MUL: case OP_ADD: case OP_MAD:
    case OP_IADD: case OP_IMAD: case OP_ISHL: case OP_ISHR: case OP_USHR:
    case OP_DP2: case OP_DP3: case OP_DP4: case OP_MIN: case OP_MAX:
    case OP_AND: case OP_OR: case OP_XOR: case OP_ITOF: case OP_UTOF:
        for (int j=0;j<i->n;j++) if (c->op[i->first+j].type==R_UAV) return false;
        return true;
    default: return false;
    }
}
// Adjacent reductions on the same word form a single associative reduction.
// Do this before scaling by GS instances or HS lanes. Never move a result
// across control flow, phase boundaries, observations or a different address.
static void fold_split_atomics(C *c,int raw) {
    const ShRes *res=&c->res[raw].r;
    Ins *head=NULL;
    u32 word=0;
    for (int k=0;k<c->nins;k++) {
        Ins *i=c->ins+k;
        if (split_math(c,i)) continue;
        if (i->op<OP_A_AND || i->op>OP_A_UMIN || i->op==OP_A_CMP || i->n!=3) {
            head=NULL;
            continue;
        }
        Opnd *a=&c->op[i->first];
        u32 at;
        if (a[0].type!=R_UAV || a[0].dim!=1 || a[0].ix[0].rel>=0 ||
            a[0].ix[0].imm!=res->reg || a[2].type!=R_IMM32 || a[2].mod ||
            !split_word(res,a+1,&at)) {
            head=NULL;
            continue;
        }
        if (!head || head->op!=i->op || word!=at) {
            head=i;
            word=at;
            continue;
        }
        Opnd *dst=c->op+head->first+2;
        u32 *x=&dst->val[dst->swz[0]], y=a[2].val[a[2].swz[0]];
        switch (i->op) {
        case OP_A_AND: *x&=y; break;
        case OP_A_OR: *x|=y; break;
        case OP_A_XOR: *x^=y; break;
        case OP_A_IADD: *x+=y; break;
        case OP_A_IMAX: if ((*x^0x80000000u)<(y^0x80000000u)) *x=y; break;
        case OP_A_IMIN: if ((*x^0x80000000u)>(y^0x80000000u)) *x=y; break;
        case OP_A_UMAX: if (*x<y) *x=y; break;
        case OP_A_UMIN: if (*x>y) *x=y; break;
        default: continue;
        }
        i->op=OP_NOP;
        i->n=0;
    }
}
static bool split_basic(C *c,int raw) {
    u32 slot=c->res[raw].r.reg;
    if (c->stage==SH_DS) {
        if (c->out->domain!=2 && c->out->domain!=3) return false;
        // AND, OR and min/max are idempotent. Only add needs a vertex count.
        for (int k=0;k<c->nins;k++) {
            Ins *i=&c->ins[k];
            if (dcl_ops(i->op)>=0 || split_math(c,i)) continue;
            if (i->op<OP_A_AND || i->op>OP_A_UMIN || i->op==OP_A_XOR ||
                i->op==OP_A_CMP || i->n!=3) return false;
            const Opnd *a=&c->op[i->first];
            if (a[0].type!=R_UAV || a[0].dim!=1 || a[0].ix[0].rel>=0 ||
                a[2].type!=R_IMM32 || a[2].mod || a[0].ix[0].imm!=slot ||
                !split_word(&c->res[raw].r,a+1,&c->out->gs_sum_word)) return false;
            for (int t=k+1;t<c->nins;t++) {
                Ins *next=&c->ins[t];
                if (next->op==OP_SYNC || next->op==OP_CALL || next->op==OP_CALLC ||
                    next->op==OP_FCALL || next->op==OP_LABEL || next->op==OP_ABORT) return false;
                for (int b=0;b<next->n;b++)
                    if (c->op[next->first+b].type==R_UAV) return false;
            }
            c->out->gs_sum_kind=split_kind[i->op-OP_A_AND];
            c->out->gs_sum_slot=slot;
            c->out->gs_sum_value=a[2].val[a[2].swz[0]];
            split_detach(c,raw,k);
            return true;
        }
        return false;
    }
    if (c->stage==SH_HS) return split_hull(c,raw);
    u32 copies=c->gs_inst ? c->gs_inst : 1;
    u32 input=c->out->gs_in;
    if (c->stage != SH_GS || copies > 32 ||
        !((input>=1 && input<=3) || input==6 || input==7) || c->nph != 1)
        return false;
    int atomic = -1;
    bool returned = false;
    for (int k = 0; k < c->nins; ++k) {
        Ins *i = &c->ins[k];
        if (dcl_ops(i->op) >= 0) continue;
        if (returned) return false;
        // Sau phép ghi vô điều kiện, raster có thể chọn đỉnh theo từng lượt GS.
        // Không tách nếu còn truy cập UAV, đồng bộ, hoặc có thể gọi lại hàm.
        if (atomic >= 0 && i->op != OP_RET) {
            if (i->op==OP_SYNC || i->op==OP_CALL || i->op==OP_CALLC ||
                i->op==OP_FCALL || i->op==OP_LABEL || i->op==OP_ABORT) return false;
            for (int j=0;j<i->n;j++) if (c->op[i->first+j].type==R_UAV) return false;
            continue;
        }
        if (split_math(c,i)) continue;
        switch (i->op) {
        case OP_EMIT: case OP_CUT: case OP_EMITTHENCUT:
        case OP_EMIT_S: case OP_CUT_S: case OP_EMITTHENCUT_S: break;
        case OP_RET: returned = true; break;
        case OP_A_OR: case OP_A_AND: case OP_A_XOR: case OP_A_IADD:
        case OP_A_IMAX: case OP_A_IMIN: case OP_A_UMAX: case OP_A_UMIN: {
            const Opnd *a = &c->op[i->first];
            if (i->n != 3 || a[0].type != R_UAV ||
                a[0].dim != 1 || a[0].ix[0].rel >= 0 ||
                a[2].mod || a[0].ix[0].imm != slot ||
                !split_word(&c->res[raw].r,a+1,&c->out->gs_sum_word) ||
                (a[2].type != R_IMM32 && !(i->op==OP_A_IADD &&
                    (a[2].type==R_PRIMID || a[2].type==R_GSINST)))) return false;
            // Gộp các lượt GS cùng primitive. AND, OR và min/max lặp không đổi.
            u32 value=a[2].val[a[2].swz[0]];
            if (a[2].type==R_PRIMID) value=copies;
            else if (a[2].type==R_GSINST) value=copies*(copies-1)/2;
            else if (i->op==OP_A_IADD) value*=copies;
            else if (i->op==OP_A_XOR && !(copies&1)) value=0;
            c->out->gs_sum_kind = a[2].type == R_PRIMID ? 2 : split_kind[i->op-OP_A_AND];
            c->out->gs_sum_slot = slot;
            c->out->gs_sum_value = value;
            atomic = k;
            break;
        }
        default: return false;
        }
    }
    if (atomic < 0 || !returned) return false;
    split_detach(c,raw,atomic);
    return true;
}
// Recognize only a closed, unconditional dataflow: old=add(counter,step);
// or(bits,1 << (old+bias)). The raster program must not observe old.
static bool ticket_temp(const Opnd *a, u32 reg, bool dest) {
    return a->type==R_TEMP && a->dim==1 && a->ix[0].rel<0 && a->ix[0].imm==reg &&
           !a->mod && (dest ? a->mask==1 : a->swz[0]==0);
}
static bool split_geometry(C *c) {
    if (c->stage!=SH_HS && c->stage!=SH_DS && c->stage!=SH_GS) return false;
    int k=0;
    while (k<c->nins && (dcl_ops(c->ins[k].op)>=0 || split_math(c,c->ins+k))) ++k;
    int raw=split_buffer_slot(c);
    if (raw<0) return false;
    if (k==c->nins || c->ins[k].op!=OP_I_IADD) {
        fold_split_atomics(c,raw);
        return split_basic(c,raw);
    }
    if (k+3>=c->nins) return false;
    Ins *i=c->ins+k;
    int shift=i[1].op==OP_IADD ? 2 : 1, len=shift+2;
    if (k+len>=c->nins || i[0].n!=4 || i[1].n!=3 ||
        i[shift].op!=OP_ISHL || i[shift].n!=3 ||
        i[shift+1].op!=OP_A_OR || i[shift+1].n!=3) return false;
    const Opnd *a=c->op+i[0].first,*d=c->op+i[shift].first,*e=c->op+i[shift+1].first;
    u32 r=a->ix[0].imm;
    u32 bias=0;
    if (shift==2) {
        const Opnd *b=c->op+i[1].first;
        int imm=b[1].type==R_IMM32 ? 1 : 2;
        if (!ticket_temp(b,r,true) || !ticket_temp(b+3-imm,r,false) ||
            b[imm].type!=R_IMM32 || b[imm].mod) return false;
        bias=b[imm].val[b[imm].swz[0]]&31;
    }
    if (!ticket_temp(a,r,true) ||
        !ticket_temp(d,r,true) || !ticket_temp(d+2,r,false) || !ticket_temp(e+2,r,false)) return false;
    const Opnd *imm[]={a+2,a+3,d+1,e+1};
    for(int j=0;j<4;j++) if(imm[j]->type!=R_IMM32 || imm[j]->mod) return false;
    if (d[1].val[d[1].swz[0]]!=1) return false;
    for(int j=0;j<2;j++){
        const Opnd *u=j?e:a+1;
        if(u->type!=R_UAV || u->dim!=1 || u->ix[0].rel>=0 || u->ix[0].imm!=c->res[raw].r.reg) return false;
    }
    u32 src,dst;
    if (!split_word(&c->res[raw].r,a+2,&src) ||
        !split_word(&c->res[raw].r,e+1,&dst) || src==dst) return false;
    // A return or overwrite inside a branch cannot kill the value for all
    // invocations. Keep tracking through the merge and reject indirect uses.
    int nesting=0;
    for(int t=k+len;t<c->nins;t++){
        const Ins *q=c->ins+t;
        if(q->op==OP_RET && !nesting) break;
        switch (q->op) {
        case OP_IF: case OP_SWITCH: case OP_LOOP: ++nesting; break;
        case OP_ENDIF: case OP_ENDSWITCH: case OP_ENDLOOP:
            if (!nesting) return false;
            --nesting; break;
        default: break;
        }
        const Opnd *v=c->op+q->first;
        bool kill=(q->op==OP_MOV || q->op==OP_MUL ||
                  (c->stage==SH_DS && (q->op==OP_ADD || q->op==OP_MAD))) &&
                  q->n && v->type==R_TEMP &&
                  v->ix[0].imm==r && (v->mask&1);
        for(int j=0;j<q->n;j++){
            for(int h=0;h<v[j].dim;h++) if(v[j].ix[h].rel>=0) return false;
            if(v[j].type==R_TEMP && v[j].ix[0].imm==r && (j || !kill)) return false;
        }
        if(kill && !nesting) break;
    }
    // Reuse stage validation and removal of the sole buffer UAV.
    i->op=c->stage==SH_DS ? OP_A_OR : OP_A_IADD;
    // Normalize the synthetic add to count invocations, not bytes/step.
    // Its immediate belongs exclusively to this instruction, erased below.
    u32 step=a[3].val[a[3].swz[0]];
    c->op[i->first+3].val[a[3].swz[0]]=1;
    ++i->first; --i->n;
    for(int j=1;j<len;j++){i[j].op=OP_NOP;i[j].n=0;}
    if(!split_basic(c,raw)) return false;
    Shader *s=c->out;
    s->gs_sum_kind=10;
    // The draw planner selects DS point/triangle multiplicity from the bound HS and GS.
    if(c->stage==SH_DS) s->gs_sum_value=1;
    s->ticket_word=dst;
    s->ticket_bias=bias;
    s->ticket_step=step;
    return true;
}
static bool build(C *c) {
    if (c->o->gs_split && !split_geometry(c)) return fail(c, "unsupported pre-raster atomic dependency");
    if (c->stage==SH_HS) {
        c->out->tess_activity=hull_activity(c);
        if (!c->out->tess_activity) c->out->tess_activity=dynamic_hull_activity(c);
    }
    Spv *m = &c->m; Shader *s = c->out; int st = c->stage; static const u8 model[SH_CS + 1] = { SpvExecutionModelVertex, SpvExecutionModelTessellationControl, SpvExecutionModelTessellationEvaluation, SpvExecutionModelGeometry, SpvExecutionModelFragment, SpvExecutionModelGLCompute };
    spv_begin(m); c->main_fn = spv_id(m); spv_name(m, c->main_fn, "main");
    // Only terminal, UAV-only VS programs have no inter-stage outputs to replay.
    // D3D nonindexed vertex and instance IDs are relative to the draw.
    if (st == SH_VS && c->o->vs_uav_compute && !c->o->so_compute && !c->o->xfb) {
        for (int i = 0; i < c->nres; i++) {
            const ShRes *r = &c->res[i].r;
            if (r->cls == RES_UAV && (r->written || r->counter)) s->vs_uav_compute = true;
        }
    }
    if (s->vs_uav_compute) {
        if (s->local[0] || !!s->out_n != !!c->nod)
            return fail(c, "VS UAV replay invalid output declarations");
        if (s->out_n) {
            // Kiểm tra từng kênh, vị trí có thể ở bất kỳ thanh ghi nào.
            u8 declared[32]={0}, signature[32]={0}, system[32][4]={0};
            unsigned positions=0, distances=0;
            for (int k=0;k<c->nod;k++) {
                const OutDecl *d=&c->od[k];
                if (d->reg>=32 || d->stream || !d->mask || (declared[d->reg]&d->mask) ||
                    d->siv>V_CULL || (d->siv==V_POS && d->mask!=15))
                    return fail(c,"VS UAV replay invalid register declaration");
                if (d->siv==V_POS) positions++;
                if (d->siv==V_CLIP || d->siv==V_CULL) distances+=bits4(d->mask);
                for (int j=0;j<4;j++) if (d->mask&(1u<<j)) system[d->reg][j]=d->siv;
                declared[d->reg]|=d->mask;
            }
            for (int k=0;k<s->out_n;k++) {
                const ShElem *e=&s->out[k];
                if (e->reg>=32 || e->stream || !e->mask || (signature[e->reg]&e->mask) ||
                    e->type<1 || e->type>3 || (e->sysval && e->type!=3))
                    return fail(c,"VS UAV replay invalid signature");
                for (int j=0;j<4;j++) if ((e->mask&(1u<<j)) && system[e->reg][j]!=e->sysval)
                    return fail(c,"VS UAV replay system semantic mismatch");
                signature[e->reg]|=e->mask;
            }
            if (positions!=1 || distances>8 || memcmp(declared,signature,sizeof declared) || c->o->spec[6])
                return fail(c,"VS UAV replay invalid raster interface");
            s->replay_regs=0;
            for (int r=0;r<32;r++) if (declared[r]) ++s->replay_regs;
        }
        for (int r=0;r<32;r++) {
            u32 mask=0;
            for (int j=0;j<4;j++) if ((c->in_mask[r]>>j)&1) {
                int q=c->in_siv[r][j];
                if (q==V_VERTEX || q==V_INST) continue;
                if (q) return fail(c,"unsupported VS system input");
                mask|=1u<<j;
            }
            if (!mask) continue;
            const ShElem *e=elem_of(s->in,s->in_n,r,mask,-1);
            if (!e || s->fetch_n>=VS_FETCH_MAX || e->type<1 || e->type>3 || (mask & ~e->mask))
                return fail(c,"unsupported VS input signature");
            int f=s->fetch_n++;
            s->fetch_reg[f]=(u8)r;
            s->fetch_type[f]=e->type;
        }
        // Explicit internal descriptors keep the whole D3D register file available.
        // Preserve the suffix order consumed by the generated loads and stores.
        Res *p = realloc(c->res, (c->nres + (s->fetch_n>VS_FETCH_INLINE) + s->fetch_n + 2 + !!s->out_n) * sizeof *p);
        if (!p) return fail(c, "VS index resource allocation failed");
        c->res = p;
        if (s->fetch_n>VS_FETCH_INLINE)
            p[c->nres++]=(Res){.id=~(3u+VS_FETCH_MAX),.r={.cls=RES_VS_BUFFER,.reg=VS_BUF_META,.dim=DIM_RAW,.count=1,.read=1}};
        for (int f=0;f<s->fetch_n;f++)
            p[c->nres++]=(Res){.id=~(3u+f),.r={.cls=RES_VS_BUFFER,.reg=VS_BUF_FETCH+f,.dim=DIM_RAW,.count=1,.read=1}};
        if (s->out_n) p[c->nres++] = (Res){ .id = ~2u, .r = { .cls = RES_VS_BUFFER, .reg = VS_BUF_OUT, .dim = DIM_RAW, .count = 1, .written = 1 } };
        p[c->nres++] = (Res){ .id = ~1u, .r = { .cls = RES_VS_BUFFER, .reg = VS_BUF_ARGS, .dim = DIM_RAW, .count = 1, .read = 1 } };
        p[c->nres++] = (Res){ .id = ~0u, .r = { .cls = RES_VS_BUFFER, .reg = VS_BUF_IB, .dim = DIM_RAW, .count = 1, .read = 1 } };
        c->stage = SH_CS;
        if (!setup_res(c)) return false;
        c->stage = st;
    } else if (c->o->so_compute) {
        if (st != SH_VS && (st != SH_GS || s->gs_in != 1 || !s->gs_max || s->gs_max > 1024 || c->gs_inst > 1))
            return fail(c, "compute SO cần GS nhận điểm hoặc VS");
        Res *p = realloc(c->res, (c->nres + 1) * sizeof *p);
        if (!p) return fail(c, "hết bộ nhớ");
        c->res = p;
        for (int i = 0; i < c->nres; i++) if (p[i].r.cls == RES_UAV) return fail(c, "SO chưa hỗ trợ UAV riêng");
        p[c->nres++] = (Res){ .r = { .cls = RES_UAV, .dim = DIM_RAW, .count = 1, .written = 1, .read = 1 } };
        c->stage = SH_CS;
        if (!setup_res(c)) return false;
        c->stage = st;
    } else if (!setup_res(c)) return false;
    if (!setup_io(c)) return false;
    if (st == SH_HS) c->phinst = pvar(c, ty(c, U_, 1));
    for (int k = 0; k < c->nph && !c->bad; k++) run_phase(c, &c->ph[k]);
    for (int k = 0; k < 256 && !c->bad; k++) if (c->label[k] && !c->ldef[k]) fail(c, "gọi hàm l%d không có", k);
    if (c->bad) return false;
    fn_begin(c, c->main_fn);
    u32 vertices=0, vertex_id=0, instance_id=0, input_id=0;
    if (s->vs_uav_compute) {
        // Suppress padded invocations before fetching inputs or writing UAVs.
        // Direct draws supply metadata via pc[1]; indirect draws use the SRV.
        u32 u=ty(c,U_,1), pc=load(c,u,push_ptr(c,spv_u(m,1)));
        u32 ptr=spv_ptr(m,SpvStorageClassStorageBuffer,u), buf=c->res[c->nres-2].var;
        u32 zero=spv_u(m,0);
        u32 count=load(c,u,SPV_VAL(m,SpvOpAccessChain,ptr,buf,zero,zero));
        u32 extra=load(c,u,SPV_VAL(m,SpvOpAccessChain,ptr,buf,zero,spv_u(m,2)));
        u32 direct=op2(c,SpvOpShiftRightLogical,U_,1,pc,spv_u(m,3));
        vertices=op2(c,SpvOpBitwiseOr,U_,1,count,op2(c,SpvOpBitwiseAnd,U_,1,direct,spv_u(m,0x3fffff)));
        u32 pad=op2(c,SpvOpBitwiseOr,U_,1,extra,op2(c,SpvOpShiftRightLogical,U_,1,pc,spv_u(m,25)));
        u32 groups=bi_in(c,SpvBuiltInNumWorkgroups,U_,3);
        u32 yz=op2(c,SpvOpIMul,U_,1,elem(c,groups,U_,3,1),elem(c,groups,U_,3,2));
        u32 instances=op2(c,SpvOpISub,U_,1,yz,pad);
        vertex_id=elem(c,bi_in(c,SpvBuiltInGlobalInvocationId,U_,3),U_,3,0);
        instance_id=vs_instance(c);
        u32 end_x=op2(c,SpvOpUGreaterThanEqual,B_,1,vertex_id,vertices);
        u32 end_y=op2(c,SpvOpUGreaterThanEqual,B_,1,instance_id,instances);
        u32 quit=spv_id(m), valid=split(c,op2(c,SpvOpLogicalOr,B_,1,end_x,end_y),quit);
        label(c,quit); fn_ret(c); label(c,valid);
        bool need_index=!!s->fetch_n;
        for (int r=0;!need_index && r<32;r++)
            for (int j=0;j<4;j++)
                if (c->in_siv[r][j]==V_VERTEX) need_index=true;
        if (need_index) input_id=vs_compute_vertex(c,vertex_id);
        if (s->out_n) {
            // Keep the expanded position rows and a single uint32 index stream
            // in one allocation. A cut must not run application code (UAVs).
            u32 bit=op2(c,SpvOpBitwiseAnd,U_,1,pc,spv_u(m,1));
            u32 strip=spv_id(m), resume=split(c,op2(c,SpvOpINotEqual,B_,1,bit,zero),strip);
            label(c,strip);
            u32 width=op2(c,SpvOpBitwiseAnd,U_,1,pc,spv_u(m,6));
            u32 narrow=op2(c,SpvOpIEqual,B_,1,width,spv_u(m,2));
            u32 marker=sel(c,U_,1,narrow,spv_u(m,65535),spv_u(m,~0u));
            u32 cut=op2(c,SpvOpIEqual,B_,1,input_id?input_id:vs_compute_vertex(c,vertex_id),marker);
            // All instances use identical indices. Only row 0 may write them.
            u32 write=spv_id(m), done=split(c,op2(c,SpvOpIEqual,B_,1,instance_id,zero),write);
            label(c,write);
            u32 rows=op2(c,SpvOpIMul,U_,1,vertices,instances);
            u32 words=op2(c,SpvOpIMul,U_,1,rows,spv_u(m,4*s->replay_regs));
            // For indirect draws the host reserves the maximum position area.
            u32 start=sel(c,U_,1,op2(c,SpvOpIEqual,B_,1,count,zero),words,spv_u(m,1u<<22));
            u32 ix=op2(c,SpvOpIAdd,U_,1,start,vertex_id);
            u32 where=SPV_VAL(m,SpvOpAccessChain,ptr,c->res[c->nres-3].var,zero,ix);
            store(c,where,sel(c,U_,1,cut,spv_u(m,~0u),vertex_id));
            SPV_OP(m,SPV_CODE,SpvOpBranch,done);
            label(c,done);
            u32 stop=spv_id(m), keep=split(c,cut,stop);
            label(c,stop); fn_ret(c); label(c,keep);
            SPV_OP(m,SPV_CODE,SpvOpBranch,resume);
            label(c,resume);
        }
    }
    load_inputs(c,input_id,instance_id);
    if (st == SH_HS) main_hs(c); else call(c, c->ph[0].fn);
    if (s->vs_uav_compute && s->out_n) {
        u32 row = op2(c, SpvOpIMul, U_, 1, instance_id, vertices);
        u32 ix = op2(c, SpvOpIAdd, U_, 1, row, vertex_id);
        u32 base = op2(c, SpvOpIMul, U_, 1, ix, spv_u(m, 4 * s->replay_regs));
        u32 ptr = spv_ptr(m, SpvStorageClassStorageBuffer, ty(c, U_, 1));
        u32 k=0;
        for (u32 reg=0;reg<32;reg++) if (c->out_mask[0][reg]) {
            u32 value = vo_load(c, reg);
            for (u32 j = 0; j < 4; ++j) {
                u32 at = SPV_VAL(m, SpvOpAccessChain, ptr, c->res[c->nres - 3].var, spv_u(m, 0), uadd(c, base, k*4+j));
                store(c, at, elem(c, value, U_, 4, j));
            }
            ++k;
        }
    }
    if (s->vs_uav_compute) st = SH_CS;
    if (c->o->so_compute) {
        if (st == SH_VS) so_emit(c, 0);
        else store(c, so_at(c, 2), load(c, ty(c, U_, 1), c->so_n));
        st = SH_CS;
    }
    if (st == SH_VS || st == SH_DS) store_outputs(c, c->o->xfb && c->o->so_decl && c->o->so_raster > 0 ? (u32)c->o->so_raster : 0);
    if (st == SH_PS) main_ps(c);
    fn_ret(c); fn_end(c);
    if (st == SH_CS) MODE(SpvExecutionModeLocalSize, s->vs_uav_compute ? 64 : s->local[0] ? s->local[0] : 1, s->local[1] ? s->local[1] : 1, s->local[2] ? s->local[2] : 1);
    if (st == SH_HS || st == SH_DS) { spv_cap(m, SpvCapabilityTessellation); MODE(s->domain == 1 ? SpvExecutionModeIsolines : s->domain == 3 ? SpvExecutionModeQuads : SpvExecutionModeTriangles); }
    if (st == SH_GS) {
        static const u8 in[8] = { 0, SpvExecutionModeInputPoints, SpvExecutionModeInputLines, SpvExecutionModeTriangles, 0, 0, SpvExecutionModeInputLinesAdjacency, SpvExecutionModeInputTrianglesAdjacency };
        spv_cap(m, SpvCapabilityGeometry); MODE(in[s->gs_in & 7]); MODE(SpvExecutionModeInvocations, c->gs_inst ? c->gs_inst : 1); MODE(SpvExecutionModeOutputVertices, s->gs_max); MODE(s->gs_out == 1 ? SpvExecutionModeOutputPoints : s->gs_out == 3 ? SpvExecutionModeOutputLineStrip : SpvExecutionModeOutputTriangleStrip);
    }
    if (c->nxo) MODE(SpvExecutionModeXfb);
    if (c->o->float_controls) { spv_cap(m, SpvCapabilitySignedZeroInfNanPreserve); MODE(SpvExecutionModeSignedZeroInfNanPreserve, 32); }
    u32 head[4] = { model[st], c->main_fn, 0x6e69616d, 0 }; spv_put(m, SPV_ENTRY, (u32)(5 + c->niface) << 16 | SpvOpEntryPoint); for (int k = 0; k < 4; k++) spv_put(m, SPV_ENTRY, head[k]); // "main"
    for (int k = 0; k < c->niface; k++) spv_put(m, SPV_ENTRY, c->iface[k]);
    return !c->bad;
}

bool shader_dxbc(const void *blob, size_t size, const ShOpts *o, Shader *out) {
    u32 len = 0; memset(out, 0, sizeof *out);
    if (dxbc_chunk(blob, size, "DXIL", &len)) {
        if (o->so_compute) { snprintf(out->err, sizeof out->err, "compute SO cần DXBC"); return false; }
        return shader_dxil(blob, size, o, out);
    }
    const u8 *p = dxbc_chunk(blob, size, "SHEX", &len); if (!p) p = dxbc_chunk(blob, size, "SHDR", &len);
    if (!p || len < 8) { snprintf(out->err, sizeof out->err, "không thấy mã shader trong hộp DXBC"); return false; }
    C *c = calloc(1, sizeof *c); u32 *tok = malloc(len); if (!c || !tok) { free(c); free(tok); snprintf(out->err, sizeof out->err, "hết bộ nhớ"); return false; }
    memcpy(tok, p, len); c->tok = tok; c->ntok = len / 4; if (tok[1] >= 2 && tok[1] < c->ntok) c->ntok = tok[1];
    c->o = o; c->out = out; c->streams = 1; static const i8 stage[6] = { SH_PS, SH_VS, SH_GS, SH_HS, SH_DS, SH_CS }; u32 kind = tok[0] >> 16, major = tok[0] >> 4 & 15, minor = tok[0] & 15; bool ok = false;
    if (kind > 5 || major < 4 || major > 5) fail(c, "phiên bản shader lạ %08x", tok[0]);
    else {
        out->stage = c->stage = stage[kind]; c->sm51 = major == 5 && minor == 1; const u8 *q;
        static const char *const it[] = { "ISG1", "ISGN" }, *const ot[] = { "OSG1", "OSG5", "OSGN" }, *const pt[] = { "PSG1", "PCSG" }; int r = 0;
        for (int k = 0; k < 2 && r >= 0; k++) if ((q = dxbc_chunk(blob, size, it[k], &len))) { r = out->in_n = dxbc_signature(q, len, it[k], out->in, 32); break; }
        for (int k = 0; k < 3 && r >= 0; k++) if ((q = dxbc_chunk(blob, size, ot[k], &len))) { r = out->out_n = dxbc_signature(q, len, ot[k], out->out, 64); break; }
        for (int k = 0; k < 2 && r >= 0; k++) if ((q = dxbc_chunk(blob, size, pt[k], &len))) { r = out->patch_n = dxbc_signature(q, len, pt[k], out->patch, 32); break; }
        if (r < 0) fail(c, "chữ ký hỏng"); else ok = parse(c) && scan(c) && build(c);
    }
    if (ok) { out->code = spv_finish(&c->m, &out->words); if (!out->code) ok = fail(c, "hết bộ nhớ"); else if (!spv_done(&out->code, &out->words, c->o)) ok = fail(c, "hết bộ nhớ"); }
    if (ok && c->nres) { out->res = malloc((size_t)c->nres * sizeof *out->res); if (out->res) { out->res_n = c->nres; for (int k = 0; k < c->nres; k++) out->res[k] = c->res[k].r; } else ok = fail(c, "hết bộ nhớ"); }
    if (!ok) { free(out->code); out->code = NULL; out->words = 0; if (out->in_n < 0) out->in_n = 0; if (out->out_n < 0) out->out_n = 0; if (out->patch_n < 0) out->patch_n = 0; spv_drop(&c->m); }
    free(c->ins); free(c->op); free(c->res); free(c->icb); free(c->iface); free(c->r.one); free(c->v.one); free(c->vo.one); free(c->pc.one); for (int k = 0; k < 64; k++) free(c->x[k].one);
    free(c); free(tok); return ok;
}
