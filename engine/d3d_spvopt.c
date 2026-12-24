// Rút gọn SPIR-V sau khi dịch, dùng chung cho mọi bộ dịch shader (công tắc gpu.shader).
// Ý chính: thanh ghi D3D là vec4 không kiểu, nên mã dịch thẳng toàn là nạp, tháo, ghép, đổi kiểu, cất. Ở đây mỗi thành phần của mỗi biến được theo dõi riêng
// bằng một "mẩu" (giá trị gốc, số thành phần), không phụ thuộc kiểu; chỉ khi một lệnh thật cần toán hạng mới ghép mẩu lại, và ghép theo cách rẻ nhất.
// Không đổi thứ tự hay cách tính của phép số thực, giữ NoContraction. Gặp thứ không hiểu thì trả module nguyên như cũ.
#define SPV_ENABLE_UTILITY_CODE
#include "d3d_spv.h"
#include "toi_uu.h"
#include <math.h>

extern inline void SpvHasResultAndType(SpvOp, bool *, bool *); // tệp đầu của Khronos chỉ khai inline, cần một bản thật
typedef struct { u32 *w; u32 n, cap; } Vec;
typedef struct { u32 d[4], id; u8 n, kind; } Val;   // kind 1: giữ nguyên một id. 2: từng thành phần, d = gốc << 3 | số thành phần
typedef struct { u32 id, base, slots, per, elem, init; bool ok; } Var; // per: số thành phần của một phần tử vec
typedef struct { u32 pred, id, d[4]; } PhiArg;
typedef struct { u32 id, elem, n, slot[4], orig, type; bool typed; PhiArg *a; u32 na, ca; } NPhi;
typedef struct { u32 label, merge, term; Vec ins, succ, pred, kids, df, phis, out; int idom, rpo; bool reach, gone; } Blk;
typedef struct { u32 id, def, end; Vec vars, params; Blk *b; u32 nb, cb, calls; bool dead; } Fn;
typedef struct { u32 off, next, hash, salt; } Ent;
typedef struct { u32 var, slot, n; } Ptr;           // var là số thứ tự + 1
typedef struct {
    u32 *p; u32 pn, pcap, bound, cap;               // kho từ: module gốc rồi tới lệnh mới. def[id] trỏ vào đây
    u32 *def; Val *val; u32 *dh, *map; Ptr *ptr; bool *live; // map: đổi id khi nhân bản phần đuôi
    Vec glob, fresh, dup; Fn *f; u32 nf; u32 entry, glsl; bool bad, folded;
    Vec gh; u32 gh_n;                               // bảng băm của kiểu và hằng
    Var *v; u32 nv, cv, slots; u32 *cur; Vec undo; Ent *e; u32 ne, ce; u32 *bucket; u32 epoch, epm, epf; u32 bi; Blk *cb;
    NPhi *ph; u32 nph, cph; u32 u32t;
} O;
#define W(o, off) ((o)->p + (off))
#define OPC(o, off) ((int)((o)->p[off] & 0xffff))
#define LEN(o, off) ((o)->p[off] >> 16)

static void vput(O *o, Vec *v, u32 x) { if (v->n == v->cap) { u32 c = v->cap ? v->cap * 2 : 8, *w = realloc(v->w, c * 4ul); if (!w) { o->bad = true; return; } v->w = w; v->cap = c; } v->w[v->n++] = x; }
static bool room(O *o, u32 n) { if (o->pn + n > o->pcap) { u32 c = (o->pn + n) * 2, *w = realloc(o->p, c * 4ul); if (!w) { o->bad = true; return false; } o->p = w; o->pcap = c; } return true; }
static u32 put_ins(O *o, const u32 *w, u32 n) { u32 at = o->pn; u32 tmp[64], *big = NULL; if (n <= 64) memcpy(tmp, w, n * 4ul); else { big = malloc(n * 4ul); if (!big) { o->bad = true; return 0; } memcpy(big, w, n * 4ul); } if (!room(o, n)) { free(big); return 0; } memcpy(o->p + at, big ? big : tmp, n * 4ul); free(big); o->pn += n; return at; }
static u32 new_id(O *o) { // các bảng theo id lớn cùng nhau
    if (o->bound == o->cap) {
        u32 c = o->cap * 2; u32 *a = realloc(o->def, c * sizeof *a); if (a) o->def = a;
        Val *b = realloc(o->val, c * sizeof *b); if (b) o->val = b;
        u32 *d = realloc(o->dh, c * sizeof *d); if (d) o->dh = d;
        u32 *g = realloc(o->map, c * sizeof *g); if (g) o->map = g;
        Ptr *q = realloc(o->ptr, c * sizeof *q); if (q) o->ptr = q;
        if (!a || !b || !d || !q || !g) { o->bad = true; return 1; }
        memset(o->def + o->cap, 0, (c - o->cap) * sizeof *a); memset(o->val + o->cap, 0, (c - o->cap) * sizeof *b); memset(o->dh + o->cap, 0, (c - o->cap) * sizeof *d); memset(o->ptr + o->cap, 0, (c - o->cap) * sizeof *q); memset(o->map + o->cap, 0, (c - o->cap) * sizeof *g); o->cap = c;
    }
    return o->bound++;
}

// ---- toán hạng nào là id ----
// Trả vị trí từ đầu tiên không phải id trong các toán hạng (sau kiểu và kết quả); *mask: vị trí của một từ mặt nạ mà sau nó lại là id. -1: lệnh lạ
static int id_words(const u32 *w, int op, int first, int len, int *mask) {
    *mask = -1;
    switch (op) {
        case SpvOpCompositeExtract: return first + 1;
        case SpvOpCompositeInsert: case SpvOpVectorShuffle: return first + 2;
        case SpvOpExtInst: *mask = first + 1; return first + 1;
        case SpvOpLoad: return len > first + 1 && w[first + 1] & ~7u ? -1 : first + 1;
        case SpvOpStore: return len > first + 2 && w[first + 2] & ~7u ? -1 : first + 2;
        case SpvOpImageSampleImplicitLod: case SpvOpImageSampleExplicitLod: case SpvOpImageFetch: case SpvOpImageRead: case SpvOpImageSparseSampleImplicitLod: case SpvOpImageSparseSampleExplicitLod: case SpvOpImageSparseFetch: case SpvOpImageSparseRead: *mask = first + 2; return first + 2;
        case SpvOpImageSampleDrefImplicitLod: case SpvOpImageSampleDrefExplicitLod: case SpvOpImageGather: case SpvOpImageDrefGather: case SpvOpImageWrite: *mask = first + 3; return first + 3;
        case SpvOpGroupNonUniformIAdd: case SpvOpGroupNonUniformFAdd: case SpvOpGroupNonUniformIMul: case SpvOpGroupNonUniformFMul: case SpvOpGroupNonUniformSMin: case SpvOpGroupNonUniformUMin: case SpvOpGroupNonUniformFMin: case SpvOpGroupNonUniformSMax: case SpvOpGroupNonUniformUMax: case SpvOpGroupNonUniformFMax:
        case SpvOpGroupNonUniformBitwiseAnd: case SpvOpGroupNonUniformBitwiseOr: case SpvOpGroupNonUniformBitwiseXor: case SpvOpGroupNonUniformLogicalAnd: case SpvOpGroupNonUniformLogicalOr: case SpvOpGroupNonUniformLogicalXor: case SpvOpGroupNonUniformBallotBitCount: *mask = first + 1; return first + 1;
        case SpvOpArrayLength: return first + 1;
        case SpvOpBranchConditional: return first + 1;
        case SpvOpSwitch: return first + 1;
        case SpvOpSelectionMerge: case SpvOpLoopMerge: case SpvOpBranch: case SpvOpLabel: case SpvOpKill: case SpvOpReturn: case SpvOpUnreachable: return first;
        case SpvOpAccessChain: case SpvOpInBoundsAccessChain: case SpvOpPtrAccessChain: case SpvOpCompositeConstruct: case SpvOpBitcast: case SpvOpSelect: case SpvOpSampledImage: case SpvOpImage: case SpvOpDot: case SpvOpVectorTimesScalar: case SpvOpVectorExtractDynamic: case SpvOpVectorInsertDynamic: case SpvOpCopyObject:
        case SpvOpFunctionCall: case SpvOpReturnValue: case SpvOpImageTexelPointer: case SpvOpUndef: case SpvOpNop: case SpvOpTranspose: case SpvOpMatrixTimesVector: case SpvOpVectorTimesMatrix: case SpvOpMatrixTimesMatrix: case SpvOpMatrixTimesScalar:
        case SpvOpEmitVertex: case SpvOpEndPrimitive: case SpvOpEmitStreamVertex: case SpvOpEndStreamPrimitive: case SpvOpControlBarrier: case SpvOpMemoryBarrier: case SpvOpDemoteToHelperInvocation: case SpvOpIsHelperInvocationEXT: case SpvOpBeginInvocationInterlockEXT: case SpvOpEndInvocationInterlockEXT: case SpvOpTerminateInvocation:
        case SpvOpEmitMeshTasksEXT: case SpvOpSetMeshOutputsEXT: case SpvOpGroupNonUniformElect: case SpvOpGroupNonUniformAll: case SpvOpGroupNonUniformAny: case SpvOpGroupNonUniformAllEqual: case SpvOpGroupNonUniformBroadcast: case SpvOpGroupNonUniformBroadcastFirst: case SpvOpGroupNonUniformBallot:
        case SpvOpGroupNonUniformInverseBallot: case SpvOpGroupNonUniformBallotBitExtract: case SpvOpGroupNonUniformBallotFindLSB: case SpvOpGroupNonUniformBallotFindMSB: case SpvOpGroupNonUniformShuffle: case SpvOpGroupNonUniformShuffleXor: case SpvOpGroupNonUniformShuffleUp: case SpvOpGroupNonUniformShuffleDown: case SpvOpGroupNonUniformQuadBroadcast: case SpvOpGroupNonUniformQuadSwap: case SpvOpGroupNonUniformPartitionNV: return len;
    }
    if (op >= SpvOpConvertFToU && op <= SpvOpBitcast) return len;
    if (op >= SpvOpSNegate && op <= SpvOpSMulExtended) return len;
    if (op >= SpvOpAny && op <= SpvOpFwidthCoarse) return len;                    // so sánh, bit, đạo hàm
    if (op >= SpvOpAtomicLoad && op <= SpvOpAtomicXor) return len;
    if (op >= SpvOpImageQuerySizeLod && op <= SpvOpImageQuerySamples) return op == SpvOpImageQueryFormat || op == SpvOpImageQueryOrder ? -1 : len;
    return -1;
}
enum { P_NO, P_KEEP, P_BLOCK, P_PURE };             // không bỏ được; bỏ được khi không ai dùng nhưng không gộp; gộp trong một khối; gộp mọi nơi
static int purity(int op) {
    if (op == SpvOpFunctionCall || op == SpvOpStore || op == SpvOpImageWrite || (op >= SpvOpAtomicLoad && op <= SpvOpAtomicXor)) return P_NO;
    if ((op >= SpvOpDPdx && op <= SpvOpFwidthCoarse) || op == SpvOpImageSampleImplicitLod || op == SpvOpImageSampleDrefImplicitLod || op == SpvOpImageGather || op == SpvOpImageDrefGather || op == SpvOpImageQueryLod || op == SpvOpSampledImage || op == SpvOpImageTexelPointer) return P_BLOCK;
    if ((op >= SpvOpGroupNonUniformElect && op <= SpvOpGroupNonUniformQuadSwap) || op == SpvOpImageRead || op == SpvOpIsHelperInvocationEXT || op == SpvOpLoad || op == SpvOpPhi || op == SpvOpGroupNonUniformPartitionNV) return P_KEEP;
    switch (op) {
        case SpvOpAccessChain: case SpvOpInBoundsAccessChain: case SpvOpCompositeConstruct: case SpvOpCompositeExtract: case SpvOpCompositeInsert: case SpvOpVectorShuffle: case SpvOpSelect: case SpvOpExtInst: case SpvOpImage: case SpvOpVectorExtractDynamic: case SpvOpVectorInsertDynamic: case SpvOpUndef: case SpvOpCopyObject:
        case SpvOpArrayLength: case SpvOpImageSampleExplicitLod: case SpvOpImageSampleDrefExplicitLod: case SpvOpImageFetch: case SpvOpImageQuerySize: case SpvOpImageQuerySizeLod: case SpvOpImageQueryLevels: case SpvOpImageQuerySamples: return P_PURE;
    }
    if ((op >= SpvOpConvertFToU && op <= SpvOpBitcast) || (op >= SpvOpSNegate && op <= SpvOpSMulExtended) || (op >= SpvOpAny && op <= SpvOpBitCount)) return P_PURE;
    return P_NO;
}
static int head(int op, bool *rt, bool *rid) { SpvHasResultAndType((SpvOp)op, rid, rt); return 1 + *rt + *rid; }
static void each_id(O *o, u32 off, void (*fn)(O *, u32 *)) { // mọi toán hạng là id (không kể kiểu, kết quả, nhãn). Cho OpPhi: chỉ các giá trị
    int op = OPC(o, off), len = (int)LEN(o, off), m; bool rt, rid; int first = head(op, &rt, &rid);
    if (op == SpvOpPhi) { for (int k = 3; k + 1 < len; k += 2) fn(o, W(o, off) + k); return; }
    int stop = id_words(W(o, off), op, first, len, &m); if (stop < 0) { o->bad = true; return; }
    for (int k = first; k < len; k++) if (k < stop || (m >= 0 && k > m)) fn(o, W(o, off) + k);
}

// ---- kiểu và hằng ----
static u32 tdef(O *o, u32 t) { return t < o->bound ? o->def[t] : 0; }
static int comps(O *o, u32 t, u32 *elem) { // số thành phần nếu là số, bool, hay vec; 0 nếu khác
    u32 d = tdef(o, t); if (!d) return 0;
    int op = OPC(o, d); if (op == SpvOpTypeVector) { *elem = W(o, d)[2]; return (int)W(o, d)[3] <= 4 ? (int)W(o, d)[3] : 0; }
    if (op == SpvOpTypeInt || op == SpvOpTypeFloat || op == SpvOpTypeBool) { *elem = t; return 1; }
    return 0;
}
static u32 width(O *o, u32 elem) { u32 d = tdef(o, elem); return OPC(o, d) == SpvOpTypeBool ? 1 : W(o, d)[2]; }
static u32 type_of(O *o, u32 id) { u32 d = id < o->bound ? o->def[id] : 0; return d ? W(o, d)[1] : 0; }
static u32 ghash(const u32 *w, u32 n, u32 rid) { u32 h = w[0] * 2654435761u; for (u32 k = 1; k < n; k++) if (k != rid) h = (h ^ w[k]) * 16777619u, h ^= h >> 13; return h; }
static u32 gkey_rid(int op) { return op >= SpvOpTypeVoid && op <= SpvOpTypeForwardPointer ? 1 : 2; }
static void gh_add(O *o, u32 off) {
    if (o->gh_n * 2 + 2 > o->gh.cap) { Vec old = o->gh; u32 c = old.cap ? old.cap * 2 : 1024; o->gh.w = calloc(c, 4); o->gh.cap = c; if (!o->gh.w) { o->bad = true; o->gh = old; return; } for (u32 k = 0; k < old.cap; k++) if (old.w[k]) { u32 h = ghash(W(o, old.w[k]), LEN(o, old.w[k]), gkey_rid(OPC(o, old.w[k]))); while (o->gh.w[h & (c - 1)]) h++; o->gh.w[h & (c - 1)] = old.w[k]; } free(old.w); }
    u32 h = ghash(W(o, off), LEN(o, off), gkey_rid(OPC(o, off))); while (o->gh.w[h & (o->gh.cap - 1)]) h++;
    o->gh.w[h & (o->gh.cap - 1)] = off; o->gh_n++;
}
static u32 intern(O *o, int op, u32 n, const u32 *a) { // n toán hạng không kể id kết quả
    u32 w[12], rid = gkey_rid(op); w[0] = (n + 2) << 16 | (u32)op; for (u32 k = 0, j = 1; k <= n; k++, j++) { if (j == rid) { w[j] = 0; j++; } if (k < n) w[j] = a[k]; }
    if (o->gh.cap) for (u32 h = ghash(w, n + 2, rid); o->gh.w[h & (o->gh.cap - 1)]; h++) { u32 *q = W(o, o->gh.w[h & (o->gh.cap - 1)]); if (q[0] != w[0]) continue; bool same = true; for (u32 k = 1; same && k < n + 2; k++) same = k == rid || q[k] == w[k]; if (same) return q[rid]; }
    u32 id = new_id(o); w[rid] = id; u32 off = put_ins(o, w, n + 2); if (o->bad) return 1;
    o->def[id] = off; gh_add(o, off); vput(o, &o->fresh, off); return id;
}
static u32 k32(O *o, u32 t, u32 v) { return intern(o, SpvOpConstant, 2, (u32[]){ t, v }); }
static u32 kd(O *o, u32 v) { return k32(o, o->u32t, v) << 3; } // mẩu hằng 32 bit, luôn viết ở dạng uint
static bool is_const(O *o, u32 d) { u32 f = o->def[d >> 3]; int op = f ? OPC(o, f) : 0; return op == SpvOpConstant || op == SpvOpConstantTrue || op == SpvOpConstantFalse; }
static bool kbits(O *o, u32 d, u32 *v) { u32 f = o->def[d >> 3]; if (!f || OPC(o, f) != SpvOpConstant || LEN(o, f) != 4 || width(o, W(o, f)[1]) != 32) return false; *v = W(o, f)[3]; return true; }
static u32 zero_of(O *o, u32 elem) { u32 w = width(o, elem); if (w == 1) return intern(o, SpvOpConstantFalse, 1, &elem) << 3; if (w == 32) return kd(o, 0); return w == 64 ? intern(o, SpvOpConstant, 3, (u32[]){ elem, 0, 0 }) << 3 : k32(o, elem, 0) << 3; }
static Val *getv(O *o, u32 id) { // giá trị của một id, hằng thì tháo ra khi cần
    if (id >= o->bound) return &o->val[0];                                           // số 0 không bao giờ là id: luôn "chưa biết"
    Val *v = &o->val[id]; if (v->kind || !o->def[id]) return v;
    u32 f = o->def[id], el = 0; int op = OPC(o, f); if (op < SpvOpConstantTrue || op > SpvOpConstantNull) return v;
    u32 t = W(o, f)[1]; int n = comps(o, t, &el); if (!n) return v;
    Val r = { .n = (u8)n, .kind = 2 };
    if (op == SpvOpConstantNull) for (int k = 0; k < n; k++) r.d[k] = zero_of(o, el);
    else if (op == SpvOpConstantComposite) for (int k = 0; k < n; k++) { Val *c = getv(o, W(o, o->def[id])[3 + k]); if (c->kind != 2) return &o->val[id]; r.d[k] = c->d[0]; }
    else if (op == SpvOpConstant && LEN(o, f) == 4 && width(o, el) == 32) r.d[0] = kd(o, W(o, f)[3]);
    else r.d[0] = id << 3;
    o->val[id] = r; return &o->val[id];
}

// ---- phát lệnh, gộp lệnh trùng ----
static u32 emit_raw(O *o, const u32 *w, u32 n) { u32 off = put_ins(o, w, n); vput(o, &o->cb->out, off); return off; }
static u32 emit(O *o, u32 *w, u32 n, u32 salt, bool cse) { // w[2] là id kết quả, 0 thì xin id mới. Trả id (có thể là id cũ)
    u32 h = 0;
    if (cse) { h = ghash(w, n, 2) ^ salt * 0x9e3779b1u; for (u32 k = o->bucket[h & 4095]; k; k = o->e[k].next) if (o->e[k].hash == h && o->e[k].salt == salt) { const u32 *q = W(o, o->e[k].off); bool same = q[0] == w[0]; for (u32 j = 1; same && j < n; j++) same = j == 2 || q[j] == w[j]; if (same) return q[2]; } }
    if (!w[2]) w[2] = new_id(o);
    u32 id = w[2], off = emit_raw(o, w, n); o->def[id] = off; if (o->bad) return id;
    if (cse) { if (o->ne >= o->ce) { u32 c = o->ce ? o->ce * 2 : 1024; Ent *e = realloc(o->e, c * sizeof *e); if (!e) { o->bad = true; return id; } o->e = e; o->ce = c; } o->e[o->ne] = (Ent){ off, o->bucket[h & 4095], h, salt }; o->bucket[h & 4095] = o->ne++; }
    return id;
}
static u32 gen(O *o, int op, u32 type, u32 n, const u32 *a) { u32 w[16]; w[0] = (n + 3) << 16 | (u32)op; w[1] = type; w[2] = 0; memcpy(w + 3, a, n * 4ul); return emit(o, w, n + 3, 0, true); }
static u32 vec_t(O *o, u32 elem, u32 n) { return n == 1 ? elem : intern(o, SpvOpTypeVector, 2, (u32[]){ elem, n }); }
static u32 root_t(O *o, u32 d, u32 *elem, u32 *n) { u32 t = type_of(o, d >> 3); *n = (u32)comps(o, t, elem); return t; }
static u32 as_type(O *o, u32 id, u32 from, u32 to, u32 n) { return from == to ? id : gen(o, SpvOpBitcast, vec_t(o, to, n), 1, &id); }
static u32 mat1(O *o, u32 d, u32 elem) { // một thành phần, đúng kiểu
    u32 v, e, n; if (is_const(o, d)) { if (kbits(o, d, &v)) return k32(o, elem, v); root_t(o, d, &e, &n); return as_type(o, d >> 3, e, elem, 1); }
    root_t(o, d, &e, &n); u32 id = d >> 3; if (n > 1) id = gen(o, SpvOpCompositeExtract, e, 2, (u32[]){ id, d & 7 }); return as_type(o, id, e, elem, 1);
}
static u32 kvecd(O *o, const u32 *d, u32 n, u32 elem) { u32 a[5] = { vec_t(o, elem, n) }; for (u32 k = 0; k < n; k++) a[1 + k] = mat1(o, d[k], elem); return n == 1 ? a[1] : intern(o, SpvOpConstantComposite, n + 1, a); }
static u32 mat(O *o, const u32 *d, u32 n, u32 elem) { // ghép n mẩu thành một giá trị kiểu elem x n
    if (n == 1) return mat1(o, d[0], elem);
    u32 src[4], ns = 0, e, rn, kn = 0; bool scalar = false; for (u32 k = 0; k < n; k++) { if (is_const(o, d[k])) { kn++; continue; } u32 j = 0; while (j < ns && src[j] != d[k] >> 3) j++; if (j == ns) { src[ns++] = d[k] >> 3; root_t(o, d[k], &e, &rn); if (rn == 1) scalar = true; } }
    if (!ns) { if (width(o, elem) == 32 || width(o, elem) == 1) return kvecd(o, d, n, elem); scalar = true; }
    if (ns == 1 && !kn && !scalar) { // xoáy của đúng một vec
        root_t(o, d[0], &e, &rn); bool same = rn == n; for (u32 k = 0; same && k < n; k++) same = (d[k] & 7) == k;
        if (same) return as_type(o, src[0], e, elem, n);
        // đã có sẵn bản đổi kiểu hay phải đổi: đổi kiểu trước rồi xoáy khi vec gốc không lớn hơn, để các chỗ khác dùng lại được
        u32 id = as_type(o, src[0], e, elem, rn), a[6] = { id, id }; for (u32 k = 0; k < n; k++) a[2 + k] = d[k] & 7;
        return gen(o, SpvOpVectorShuffle, vec_t(o, elem, n), n + 2, a);
    }
    if (!scalar && ns + (kn > 0) == 2 && (width(o, elem) == 32 || !kn)) { // trộn hai nguồn
        u32 id[2], at[2], a[6]; for (u32 j = 0; j < ns; j++) { root_t(o, src[j] << 3, &e, &rn); id[j] = as_type(o, src[j], e, elem, rn); at[j] = rn; }
        if (kn) { u32 c[4], z = kd(o, 0); for (u32 k = 0; k < n; k++) c[k] = is_const(o, d[k]) ? d[k] : z; id[1] = kvecd(o, c, n, elem); }
        a[0] = id[0]; a[1] = id[1]; for (u32 k = 0; k < n; k++) a[2 + k] = is_const(o, d[k]) ? at[0] + k : (d[k] >> 3 == src[0] ? 0 : at[0]) + (d[k] & 7);
        return gen(o, SpvOpVectorShuffle, vec_t(o, elem, n), n + 2, a);
    }
    u32 a[4], c = 0; for (u32 k = 0; k < n;) { // ghép, dùng nguyên vec con khi được
        u32 r = 0; if (!is_const(o, d[k]) && !(d[k] & 7)) { root_t(o, d[k], &e, &rn); if (rn > 1 && rn <= n - k) { r = rn; for (u32 j = 1; j < rn; j++) if (d[k + j] != d[k] + j) r = 0; } }
        if (r) { a[c++] = as_type(o, d[k] >> 3, e, elem, r); k += r; } else a[c++] = mat1(o, d[k++], elem);
    }
    return gen(o, SpvOpCompositeConstruct, vec_t(o, elem, n), c, a);
}
static u32 use(O *o, u32 id) { // id để đặt vào toán hạng
    if (id >= o->bound) { o->bad = true; return id; }
    u32 t = type_of(o, id), e; Val v = *getv(o, id); if (v.kind == 1) return v.id; if (v.kind != 2) return id;
    if (o->def[id] && OPC(o, o->def[id]) >= SpvOpConstantTrue && OPC(o, o->def[id]) <= SpvOpConstantNull) return id;
    if (!comps(o, t, &e)) { o->bad = true; return id; }
    return mat(o, v.d, v.n, e);
}
static void set_id(O *o, u32 res, u32 type, u32 id) { u32 e; int n = comps(o, type, &e); Val v = { .n = (u8)n, .kind = n ? 2 : 1, .id = id }; for (int k = 0; k < n; k++) v.d[k] = id << 3 | (u32)k; o->val[res] = v; }

// ---- tính sẵn, đơn giản hóa ----
static bool normal(float f) { return f == 0 || isnormal(f); }
static bool fold1(int op, const u32 *a, u32 *r) { // một thành phần 32 bit. Số thực: chỉ khi kết quả đúng tuyệt đối nên GPU nào cũng ra như vậy
    u32 x = a[0], y = a[1]; float f, g; memcpy(&f, &x, 4); memcpy(&g, &y, 4); double d;
    switch (op) {
        case SpvOpIAdd: *r = x + y; return true; case SpvOpISub: *r = x - y; return true; case SpvOpIMul: *r = x * y; return true; case SpvOpSNegate: *r = 0 - x; return true; case SpvOpNot: *r = ~x; return true;
        case SpvOpBitwiseAnd: *r = x & y; return true; case SpvOpBitwiseOr: *r = x | y; return true; case SpvOpBitwiseXor: *r = x ^ y; return true;
        case SpvOpShiftLeftLogical: if (y > 31) return false; *r = x << y; return true; case SpvOpShiftRightLogical: if (y > 31) return false; *r = x >> y; return true; case SpvOpShiftRightArithmetic: if (y > 31) return false; *r = (u32)((i32)x >> y); return true;
        case SpvOpUDiv: if (!y) return false; *r = x / y; return true; case SpvOpUMod: if (!y) return false; *r = x % y; return true;
        case SpvOpConvertSToF: if ((i32)x > 1 << 24 || (i32)x < -(1 << 24)) return false; f = (float)(i32)x; break; case SpvOpConvertUToF: if (x > 1 << 24) return false; f = (float)x; break;
        case SpvOpConvertFToS: if (!(fabsf(f) < 2e9f)) return false; *r = (u32)(i32)f; return true; case SpvOpConvertFToU: if (!(f >= 0 && f < 4e9f)) return false; *r = (u32)f; return true;
        case SpvOpFNegate: if (isnan(f)) return false; *r = x ^ 1u << 31; return true;
        case SpvOpFAdd: case SpvOpFSub: case SpvOpFMul: if (!normal(f) || !normal(g)) return false; d = op == SpvOpFAdd ? (double)f + g : op == SpvOpFSub ? (double)f - g : (double)f * g; if ((double)(float)d != d || d == 0 || !normal((float)d)) return false; f = (float)d; break;
        default: return false;
    }
    memcpy(r, &f, 4); return true;
}
static int fcmp(int op, u32 x, u32 y) { // -1: không tính
    float f, g; memcpy(&f, &x, 4); memcpy(&g, &y, 4);
    switch (op) {
        case SpvOpIEqual: return x == y; case SpvOpINotEqual: return x != y; case SpvOpULessThan: return x < y; case SpvOpULessThanEqual: return x <= y; case SpvOpUGreaterThan: return x > y; case SpvOpUGreaterThanEqual: return x >= y;
        case SpvOpSLessThan: return (i32)x < (i32)y; case SpvOpSLessThanEqual: return (i32)x <= (i32)y; case SpvOpSGreaterThan: return (i32)x > (i32)y; case SpvOpSGreaterThanEqual: return (i32)x >= (i32)y;
    }
    if (!normal(f) || !normal(g)) return -1;
    switch (op) { case SpvOpFOrdEqual: return f == g; case SpvOpFUnordNotEqual: return f != g; case SpvOpFOrdLessThan: return f < g; case SpvOpFOrdGreaterThan: return f > g; case SpvOpFOrdLessThanEqual: return f <= g; case SpvOpFOrdGreaterThanEqual: return f >= g; }
    return -1;
}
static u32 kbool(O *o, bool b) { u32 t = intern(o, SpvOpTypeBool, 0, NULL); return intern(o, b ? SpvOpConstantTrue : SpvOpConstantFalse, 1, &t) << 3; }
static u32 bool_of(O *o, u32 d, int depth) { // mẩu bool tương đương "mặt nạ này khác 0", 0 nếu không biết. Mặt nạ: ~0 hoặc 0
    u32 v; if (kbits(o, d, &v)) return v == 0 || v == ~0u ? kbool(o, v != 0) : 0;
    u32 f = o->def[d >> 3]; if (!f || depth > 6) return 0;
    int op = OPC(o, f); u32 a = W(o, f)[3], b = LEN(o, f) > 4 ? W(o, f)[4] : 0, c = LEN(o, f) > 5 ? W(o, f)[5] : 0, k = d & 7, B = intern(o, SpvOpTypeBool, 0, NULL);
    if (op == SpvOpSelect) { u32 x, y; Val p = *getv(o, b), q = *getv(o, c); if (p.kind != 2 || q.kind != 2 || !kbits(o, p.d[k], &x) || !kbits(o, q.d[k], &y) || x != ~0u || y) return 0; u32 e, n; if (!(n = (u32)comps(o, type_of(o, a), &e))) return 0; return a << 3 | (n > 1 ? k : 0); }
    if (op != SpvOpBitwiseAnd && op != SpvOpBitwiseOr && op != SpvOpNot) return 0;
    u32 e, n; n = (u32)comps(o, type_of(o, a), &e); if (n != 1) return 0;
    Val p = *getv(o, a); u32 x = bool_of(o, p.kind == 2 ? p.d[0] : a << 3, depth + 1); if (!x) return 0;
    if (op == SpvOpNot) return gen(o, SpvOpLogicalNot, B, 1, (u32[]){ mat1(o, x, B) }) << 3;
    Val q = *getv(o, b); u32 y = bool_of(o, q.kind == 2 ? q.d[0] : b << 3, depth + 1); if (!y) return 0;
    return gen(o, op == SpvOpBitwiseAnd ? SpvOpLogicalAnd : SpvOpLogicalOr, B, 2, (u32[]){ mat1(o, x, B), mat1(o, y, B) }) << 3;
}
static bool all_eq(O *o, const Val *v, u32 want) { for (u32 k = 0; k < v->n; k++) { u32 x; if (!kbits(o, v->d[k], &x) || x != want) return false; } return true; }
static bool simplify(O *o, int op, const u32 *w, u32 len, Val *r) { // true: kết quả đã nằm trong r, khỏi phát lệnh
    u32 e, te; int n = comps(o, w[1], &te); if (!n || len < 4) return false;
    memset(r, 0, sizeof *r); r->n = (u8)n; r->kind = 2;
    if (op != SpvOpSelect && !(op >= SpvOpConvertFToU && op <= SpvOpBitcast) && !(op >= SpvOpSNegate && op <= SpvOpSMulExtended) && !(op >= SpvOpAny && op <= SpvOpBitCount)) return false; // lệnh khác có toán hạng là số thường, không phải id
    Val a = *getv(o, w[3]), b = { 0 }, c = { 0 }; if (a.kind != 2) return false;
    if (len > 4) { b = *getv(o, w[4]); if (b.kind != 2) return false; }
    if (len > 5) { c = *getv(o, w[5]); if (c.kind != 2) return false; }
    if (op == SpvOpSelect) {
        u32 T = kbool(o, true); bool same = b.n == c.n && !memcmp(b.d, c.d, b.n * 4ul); if (same) { *r = b; return true; }
        for (int k = 0; k < n; k++) { u32 q = a.d[a.n > 1 ? k : 0]; if (!is_const(o, q)) return false; r->d[k] = q == T ? b.d[k] : c.d[k]; }
        return true;
    }
    if (a.n != n || (len > 4 && b.n != n)) return false;
    if (len == 5 && (op == SpvOpINotEqual || op == SpvOpIEqual) && all_eq(o, &b, 0) && (comps(o, type_of(o, w[3]), &e) && width(o, e) == 32)) {
        bool ok = true; for (int k = 0; ok && k < n; k++) { if (n > 1) { u32 f = o->def[a.d[k] >> 3]; if (f && OPC(o, f) != SpvOpSelect && !is_const(o, a.d[k])) { ok = false; break; } } r->d[k] = bool_of(o, a.d[k], 0); ok = r->d[k]; }
        if (ok) { if (op == SpvOpIEqual) { u32 x = mat(o, r->d, (u32)n, te); u32 id = gen(o, SpvOpLogicalNot, w[1], 1, &x); for (int k = 0; k < n; k++) r->d[k] = id << 3 | (u32)k; } return true; }
    }
    if (len > 4 && comps(o, type_of(o, w[4]), &e) && width(o, e) == 32 && width(o, te) == 32) {
        if (((op == SpvOpIAdd || op == SpvOpISub || op == SpvOpBitwiseOr || op == SpvOpBitwiseXor || op == SpvOpShiftLeftLogical || op == SpvOpShiftRightLogical || op == SpvOpShiftRightArithmetic) && all_eq(o, &b, 0)) || (op == SpvOpBitwiseAnd && all_eq(o, &b, ~0u)) || ((op == SpvOpIMul || op == SpvOpUDiv) && all_eq(o, &b, 1))) { *r = a; return true; }
        if (((op == SpvOpIAdd || op == SpvOpBitwiseOr || op == SpvOpBitwiseXor) && all_eq(o, &a, 0)) || (op == SpvOpBitwiseAnd && all_eq(o, &a, ~0u)) || (op == SpvOpIMul && all_eq(o, &a, 1))) { *r = b; return true; }
        if ((op == SpvOpBitwiseAnd || op == SpvOpIMul) && all_eq(o, &b, 0)) { *r = b; return true; }
        if ((op == SpvOpBitwiseAnd || op == SpvOpIMul) && all_eq(o, &a, 0)) { *r = a; return true; }
        if ((op == SpvOpBitwiseAnd || op == SpvOpBitwiseOr) && !memcmp(a.d, b.d, (size_t)n * 4)) { *r = a; return true; }
    }
    bool cmp = op >= SpvOpIEqual && op <= SpvOpFUnordGreaterThanEqual; if (!cmp && width(o, te) != 32) return false;
    for (int k = 0; k < n; k++) {
        u32 v[2] = { 0, 0 }, x; if (!kbits(o, a.d[k], &v[0]) || (len > 4 && !kbits(o, b.d[k], &v[1]))) return false;
        if (cmp) { int z = fcmp(op, v[0], v[1]); if (z < 0) return false; r->d[k] = kbool(o, z); } else { if (!fold1(op, v, &x)) return false; r->d[k] = kd(o, x); }
    }
    return true;
}

// ---- đọc module ----
static bool terminator(int op) { return op == SpvOpBranch || op == SpvOpBranchConditional || op == SpvOpSwitch || op == SpvOpKill || op == SpvOpReturn || op == SpvOpReturnValue || op == SpvOpUnreachable || op == SpvOpTerminateInvocation || op == SpvOpEmitMeshTasksEXT; }
static void drop_blk(Blk *b) { free(b->ins.w); free(b->succ.w); free(b->pred.w); free(b->kids.w); free(b->df.w); free(b->phis.w); free(b->out.w); }
static Blk *add_blk(O *o, Fn *f, u32 at) { // chèn một khối trống ở vị trí at
    if (f->nb == f->cb) { u32 c = f->cb ? f->cb * 2 : 16; Blk *b = realloc(f->b, c * sizeof *b); if (!b) { o->bad = true; return NULL; } f->b = b; f->cb = c; }
    memmove(f->b + at + 1, f->b + at, (f->nb - at) * sizeof *f->b); memset(&f->b[at], 0, sizeof *f->b); f->nb++; return &f->b[at];
}
static bool parse(O *o, u32 words) {
    Fn *f = NULL; Blk *b = NULL; u32 cf = 0;
    for (u32 at = 5; at < words;) {
        u32 len = LEN(o, at); int op = OPC(o, at); if (!len || len > words - at) return false;
        bool rt, rid; int first = head(op, &rt, &rid); if (len < (u32)first) return false;
        if (rid) { u32 id = W(o, at)[rt ? 2 : 1]; if (!id || id >= o->bound || o->def[id]) return false; o->def[id] = at; }
        if (rt && W(o, at)[1] >= o->bound) return false;
        if (op == SpvOpFunction) { if (f) return false; if (o->nf == cf) { cf = cf ? cf * 2 : 8; Fn *n = realloc(o->f, cf * sizeof *n); if (!n) return false; o->f = n; } f = &o->f[o->nf++]; memset(f, 0, sizeof *f); f->def = at; f->id = W(o, at)[2]; }
        else if (!f) {
            vput(o, &o->glob, at);
            if ((op >= SpvOpTypeVoid && op <= SpvOpTypeFunction) || (op >= SpvOpConstantTrue && op <= SpvOpConstantNull)) gh_add(o, at);
            if (op == SpvOpExtInstImport) o->glsl = W(o, at)[1];
            if (op == SpvOpEntryPoint) { if (o->entry) return false; o->entry = W(o, at)[2]; }
            if (op == SpvOpDecorate) { u32 id = W(o, at)[1]; if (id >= o->bound) return false; o->dh[id] += ghash(W(o, at) + 1, len - 1, 0) | 1; }
            if (op == SpvOpGroupDecorate || op == SpvOpDecorationGroup || op == SpvOpDecorateId) return false;
        } else if (op == SpvOpFunctionEnd) { if (b || !f->nb) return false; f->end = at; f = NULL; }
        else if (op == SpvOpFunctionParameter) vput(o, &f->params, at);
        else if (op == SpvOpLabel) { if (b) return false; b = add_blk(o, f, f->nb); if (!b) return false; b->label = W(o, at)[1]; }
        else if (!b) return false;
        else if (op == SpvOpVariable) vput(o, &f->vars, at);
        else if (op == SpvOpSelectionMerge || op == SpvOpLoopMerge) b->merge = at;
        else if (terminator(op)) { b->term = at; b = NULL; }
        else { int m; if (op != SpvOpPhi && op != SpvOpLine && op != SpvOpNoLine && id_words(W(o, at), op, first, (int)len, &m) < 0) return false; if (op != SpvOpLine && op != SpvOpNoLine && op != SpvOpNop) vput(o, &b->ins, at); }
        for (u32 k = 1; k < len && f && op != SpvOpFunction; k++) if (op == SpvOpFunctionCall && k == 3) { if (W(o, at)[3] >= o->bound) return false; }
        at += len;
    }
    for (u32 k = 0; k < o->nf; k++) for (u32 j = 0; j < o->f[k].nb; j++) for (u32 i = 0; i < o->f[k].b[j].ins.n; i++) { u32 a = o->f[k].b[j].ins.w[i]; if (OPC(o, a) == SpvOpFunctionCall) for (u32 q = 0; q < o->nf; q++) o->f[q].calls += o->f[q].id == W(o, a)[3]; }
    return !f && o->entry && !o->bad;
}

// ---- nối thân hàm vào chỗ gọi ----
static void map_id(O *o, u32 *w) { if (*w < o->bound && o->map[*w]) *w = o->map[*w]; }
static u32 clone(O *o, u32 off, Vec *undo) {
    bool rt, rid; int op = OPC(o, off), first = head(op, &rt, &rid); u32 at = put_ins(o, W(o, off), LEN(o, off)); if (o->bad) return at;
    each_id(o, at, map_id);
    if (rid) { u32 old = W(o, off)[first - 1], id = new_id(o); if (o->bad) return at; W(o, at)[first - 1] = id; o->def[id] = at; o->dh[id] = o->dh[old]; o->map[old] = id; vput(o, undo, old); if (o->dh[old]) { vput(o, &o->dup, old); vput(o, &o->dup, id); } }
    return at;
}
static void inline_calls(O *o, Fn *e) {
    for (u32 bi = 0; bi < e->nb && !o->bad; bi++) for (u32 j = 0; j < e->b[bi].ins.n; j++) {
        u32 at = e->b[bi].ins.w[j]; if (OPC(o, at) != SpvOpFunctionCall) continue;
        Fn *f = NULL; for (u32 k = 0; k < o->nf; k++) if (o->f[k].id == W(o, at)[3]) f = &o->f[k];
        if (!f || f == e || f->calls != 1 || f->params.n || LEN(o, at) != 4 || OPC(o, tdef(o, W(o, at)[1])) != SpvOpTypeVoid) continue;
        Blk *b = &e->b[bi]; if (b->merge && OPC(o, b->merge) == SpvOpLoopMerge) continue;
        u32 rets = 0; for (u32 k = 0; k < f->nb; k++) rets += OPC(o, f->b[k].term) == SpvOpReturn;
        bool tail = rets == 1 && OPC(o, f->b[f->nb - 1].term) == SpvOpReturn; u32 post = b->ins.n - j - 1;
        if (!tail && (b->merge || OPC(o, b->term) != SpvOpReturn || rets > 24 || post * rets > 3000)) continue;
        u32 merge = b->merge, term = b->term, label = b->label, *pw = malloc((post + 1) * 4ul), nf = f->nb; if (!pw) { o->bad = true; return; }
        memcpy(pw, b->ins.w + j + 1, post * 4ul); b->ins.n = j;
        for (u32 k = 0; k < f->vars.n; k++) { // biến có giá trị đầu: đặt lại mỗi lần gọi
            u32 v = f->vars.w[k]; if (LEN(o, v) == 5) { u32 w[4]; memcpy(w, W(o, v), 16); u32 s = put_ins(o, (u32[]){ 3u << 16 | SpvOpStore, w[2], W(o, v)[4] }, 3); vput(o, &b->ins, s); w[0] = 4u << 16 | SpvOpVariable; v = put_ins(o, w, 4); o->def[w[2]] = v; }
            vput(o, &e->vars, v);
        }
        b->merge = 0; b->term = put_ins(o, (u32[]){ 2u << 16 | SpvOpBranch, f->b[0].label }, 2);
        for (u32 k = 0; k < nf; k++) { Blk *n = add_blk(o, e, bi + 1 + k); if (!n) { free(pw); return; } *n = f->b[k]; }
        free(f->b); f->b = NULL; f->nb = f->cb = 0; f->dead = true;
        Vec undo = { 0 }; bool first = true;
        for (u32 k = bi + 1; k <= bi + nf && !o->bad; k++) if (OPC(o, e->b[k].term) == SpvOpReturn) {
            b = &e->b[k];
            for (u32 i = 0; i < post; i++) { u32 x = first ? pw[i] : clone(o, pw[i], &undo); vput(o, &b->ins, x); }
            for (u32 i = 0; i < undo.n; i++) o->map[undo.w[i]] = 0;
            undo.n = 0; first = false; b->merge = merge; b->term = term;
            if (tail) for (u32 q = 0; q < e->nb; q++) for (u32 i = 0; i < e->b[q].ins.n; i++) { u32 a = e->b[q].ins.w[i]; if (OPC(o, a) != SpvOpPhi) break; for (u32 z = 4; z < LEN(o, a); z += 2) if (W(o, a)[z] == label) W(o, a)[z] = b->label; }
        }
        free(undo.w); free(pw); break;                                           // phần còn lại của khối này nằm ở khối khác, vòng ngoài sẽ tới
    }
}

// ---- đồ thị khối ----
static void succs(O *o, Blk *b, u32 *lab, u32 *n, u32 max) {
    const u32 *w = W(o, b->term); u32 len = LEN(o, b->term); *n = 0;
    if (OPC(o, b->term) == SpvOpBranch) lab[(*n)++] = w[1];
    else if (OPC(o, b->term) == SpvOpBranchConditional) { lab[(*n)++] = w[2]; lab[(*n)++] = w[3]; }
    else if (OPC(o, b->term) == SpvOpSwitch) { lab[(*n)++] = w[2]; for (u32 k = 4; k < len; k += 2) { if (*n == max) { o->bad = true; return; } lab[(*n)++] = w[k]; } }
}
static bool vhas(const Vec *v, u32 x) { for (u32 k = 0; k < v->n; k++) if (v->w[k] == x) return true; return false; }
static bool flow(O *o, Fn *f, Vec *order) { // nhánh hằng, cạnh, khối tới được, cây trội
    u32 *of = calloc(o->bound, 4), *lab = malloc(4096 * 4), *st = malloc((f->nb + 1) * 8ul); bool *seen = calloc(f->nb + 1, 1); if (!of || !lab || !st || !seen) { free(of); free(lab); free(st); free(seen); return false; }
    for (u32 k = 0; k < f->nb; k++) of[f->b[k].label] = k + 1;
    for (u32 k = 0; k < f->nb; k++) {
        Blk *b = &f->b[k]; b->succ.n = b->pred.n = b->kids.n = b->df.n = b->phis.n = b->out.n = 0; b->reach = false; b->idom = -1;
        if (OPC(o, b->term) == SpvOpBranchConditional) {
            u32 c = W(o, b->term)[1], d = c < o->bound ? o->def[c] : 0, to = 0; if (d && OPC(o, d) == SpvOpConstantTrue) to = W(o, b->term)[2]; else if (d && OPC(o, d) == SpvOpConstantFalse) to = W(o, b->term)[3]; else if (W(o, b->term)[2] == W(o, b->term)[3] && !b->merge) to = W(o, b->term)[2];
            if (to) { b->term = put_ins(o, (u32[]){ 2u << 16 | SpvOpBranch, to }, 2); if (b->merge && OPC(o, b->merge) == SpvOpSelectionMerge) b->merge = 0; }
        }
    }
    for (u32 k = 0; k < f->nb; k++) { u32 n; succs(o, &f->b[k], lab, &n, 4096); for (u32 j = 0; j < n; j++) { u32 t = lab[j] < o->bound ? of[lab[j]] : 0; if (!t) { o->bad = true; break; } if (!vhas(&f->b[k].succ, t - 1)) vput(o, &f->b[k].succ, t - 1); } }
    u32 sp = 0; order->n = 0; st[sp++] = 0; st[sp++] = 0; seen[0] = true; // hậu thứ tự
    while (sp && !o->bad) { u32 i = st[sp - 1], b = st[sp - 2]; if (i < f->b[b].succ.n) { st[sp - 1]++; u32 t = f->b[b].succ.w[i]; if (!seen[t]) { seen[t] = true; st[sp++] = t; st[sp++] = 0; } } else { vput(o, order, b); sp -= 2; } }
    for (u32 k = 0; k < order->n; k++) { Blk *b = &f->b[order->w[k]]; b->rpo = (int)(order->n - 1 - k); b->reach = true; for (u32 j = 0; j < b->succ.n; j++) vput(o, &f->b[b->succ.w[j]].pred, order->w[k]); }
    if (!o->bad) {
        f->b[0].idom = 0;
        for (bool more = true; more;) { more = false; for (u32 k = order->n - 1; k-- > 0;) { Blk *b = &f->b[order->w[k]]; int d = -1; for (u32 j = 0; j < b->pred.n; j++) { int p = (int)b->pred.w[j]; if (f->b[p].idom < 0) continue; if (d < 0) { d = p; continue; } int q = d; while (p != q) { while (f->b[p].rpo > f->b[q].rpo) p = f->b[p].idom; while (f->b[q].rpo > f->b[p].rpo) q = f->b[q].idom; } d = p; } if (d != b->idom) { b->idom = d; more = true; } } }
        for (u32 k = 1; k < f->nb; k++) if (f->b[k].reach) vput(o, &f->b[f->b[k].idom].kids, k);
        for (u32 k = 0; k < f->nb; k++) if (f->b[k].reach && f->b[k].pred.n > 1) for (u32 j = 0; j < f->b[k].pred.n; j++) for (int r = (int)f->b[k].pred.w[j]; r != f->b[k].idom; r = f->b[r].idom) { if (!vhas(&f->b[r].df, k)) vput(o, &f->b[r].df, k); if (!r) break; }
        // vòng lặp về chính khối đầu hàm là không hợp lệ nên không cần xét
    }
    free(of); free(lab); free(st); free(seen); return !o->bad;
}
static bool fuse(O *o, Fn *f) { // nối khối B vào A khi A chỉ đi tới B và B chỉ có A đi tới
    u32 *ref = calloc(o->bound, 4), *of = calloc(o->bound, 4); if (!ref || !of) { free(ref); free(of); o->bad = true; return false; }
    for (u32 k = 0; k < f->nb; k++) { Blk *b = &f->b[k]; of[b->label] = k + 1; if (!b->reach) continue; if (b->merge) { ref[W(o, b->merge)[1]] += 2; if (OPC(o, b->merge) == SpvOpLoopMerge) ref[W(o, b->merge)[2]] += 2; } }
    bool any = false;
    for (u32 k = 0; k < f->nb; k++) {
        Blk *a = &f->b[k]; if (!a->reach || a->gone) continue;
        while (!a->merge && OPC(o, a->term) == SpvOpBranch) {
            u32 l = W(o, a->term)[1], t = of[l]; if (!t || t - 1 == k) break;
            Blk *b = &f->b[t - 1]; if (b->pred.n != 1 || ref[l] || b->gone || (b->ins.n && OPC(o, b->ins.w[0]) == SpvOpPhi)) break;
            if (b->merge && OPC(o, b->merge) == SpvOpLoopMerge) break;
            for (u32 i = 0; i < b->ins.n; i++) vput(o, &a->ins, b->ins.w[i]);
            a->merge = b->merge; a->term = b->term; b->gone = true; any = true; u32 old = b->label;
            for (u32 q = 0; q < f->nb; q++) for (u32 i = 0; i < f->b[q].ins.n; i++) { u32 x = f->b[q].ins.w[i]; if (OPC(o, x) != SpvOpPhi) break; for (u32 z = 4; z < LEN(o, x); z += 2) if (W(o, x)[z] == old) W(o, x)[z] = a->label; }
        }
    }
    if (any) { u32 n = 0; for (u32 k = 0; k < f->nb; k++) if (f->b[k].gone) drop_blk(&f->b[k]); else f->b[n++] = f->b[k]; f->nb = n; }
    free(ref); free(of); return any;
}

// ---- biến nào tách được ----
static u32 const_u(O *o, u32 id, bool *ok) { u32 v = 0, d = id < o->bound ? o->def[id] : 0; if (!d || (OPC(o, d) != SpvOpConstant && OPC(o, d) != SpvOpConstantNull) || (OPC(o, d) == SpvOpConstant && LEN(o, d) != 4)) { *ok = false; return 0; } if (OPC(o, d) == SpvOpConstant) v = W(o, d)[3]; return v; }
static u32 leafs(O *o, u32 t, u32 *per, u32 *elem) { // số thành phần của kiểu, 0 nếu không tách
    int n = comps(o, t, elem); if (n) { *per = (u32)n; return (u32)n; }
    u32 d = tdef(o, t); if (!d || OPC(o, d) != SpvOpTypeArray) return 0;
    bool ok = true; u32 c = const_u(o, W(o, d)[3], &ok), e = leafs(o, W(o, d)[2], per, elem); return ok && e && c && c <= 1024 && c * e <= 1024 ? c * e : 0;
}
static void add_var(O *o, u32 off) {
    if (o->nv == o->cv) { u32 c = o->cv ? o->cv * 2 : 64; Var *v = realloc(o->v, c * sizeof *v); if (!v) { o->bad = true; return; } o->v = v; o->cv = c; }
    Var *v = &o->v[o->nv]; memset(v, 0, sizeof *v); v->id = W(o, off)[2]; v->init = LEN(o, off) > 4 ? W(o, off)[4] : 0; u32 p = tdef(o, W(o, off)[1]); if (!p) return;
    v->slots = leafs(o, W(o, p)[3], &v->per, &v->elem); if (!v->slots) return;
    if (v->init) { u32 i = o->def[v->init]; if (!i || (v->slots != v->per && OPC(o, i) != SpvOpConstantNull)) return; }
    v->ok = true; o->nv++; o->ptr[v->id] = (Ptr){ o->nv, 0, v->slots };
}
static void touch(O *o, u32 *w) { if (*w < o->bound && o->ptr[*w].var) o->v[o->ptr[*w].var - 1].ok = false; }
static void pick_vars(O *o, Fn *f, bool entry) {
    o->nv = o->slots = 0; for (u32 k = 0; k < f->vars.n; k++) add_var(o, f->vars.w[k]);
    if (entry) for (u32 k = 0; k < o->glob.n; k++) if (OPC(o, o->glob.w[k]) == SpvOpVariable && W(o, o->glob.w[k])[3] == SpvStorageClassPrivate) add_var(o, o->glob.w[k]);
    for (u32 q = 0; q < o->nf; q++) { // biến Private mà hàm khác cũng đụng tới thì thôi
        Fn *g = &o->f[q]; if (g->dead) continue;
        for (u32 k = 0; k < g->nb; k++) for (u32 i = 0; i < g->b[k].ins.n; i++) {
            u32 at = g->b[k].ins.w[i], len = LEN(o, at); int op = OPC(o, at);
            if (g != f) { each_id(o, at, touch); continue; }
            if (op == SpvOpLoad && len == 4) { if (W(o, at)[3] >= o->bound) continue; Ptr p = o->ptr[W(o, at)[3]]; if (p.var && p.n > o->v[p.var - 1].per) touch(o, W(o, at) + 3); continue; }
            if (op == SpvOpStore && len == 3) { Ptr p = o->ptr[W(o, at)[1]]; if (p.var && p.n > o->v[p.var - 1].per) { u32 d = o->def[W(o, at)[2]]; if (!d || OPC(o, d) != SpvOpConstantNull) touch(o, W(o, at) + 1); } touch(o, W(o, at) + 2); continue; }
            if ((op == SpvOpAccessChain || op == SpvOpInBoundsAccessChain) && o->ptr[W(o, at)[3]].var) {
                Ptr p = o->ptr[W(o, at)[3]]; Var *v = &o->v[p.var - 1]; bool ok = true;
                u32 pt = tdef(o, type_of(o, W(o, at)[3])), t = pt ? W(o, pt)[3] : 0;
                for (u32 k2 = 4; k2 < len && ok; k2++) { u32 x = const_u(o, W(o, at)[k2], &ok), d = tdef(o, t), per, el; if (!ok || !d || (OPC(o, d) != SpvOpTypeArray && OPC(o, d) != SpvOpTypeVector)) { ok = false; break; } t = W(o, d)[2]; u32 n = leafs(o, t, &per, &el); if (!n || x >= p.n / n) { ok = false; break; } p.slot += x * n; p.n = n; }
                if (ok) o->ptr[W(o, at)[2]] = p; else v->ok = false;
                continue;
            }
            each_id(o, at, touch);
        }
        if (g == f) for (u32 k = 0; k < g->nb; k++) if (OPC(o, g->b[k].term) == SpvOpReturnValue) touch(o, W(o, g->b[k].term) + 1);
    }
    for (u32 k = 0; k < o->nv; k++) if (o->v[k].ok) { if (o->slots + o->v[k].slots > 16384) { o->v[k].ok = false; continue; } o->v[k].base = o->slots; o->slots += o->v[k].slots; }
}
static Ptr var_ptr(O *o, u32 id) { Ptr p = o->ptr[id]; if (p.var && !o->v[p.var - 1].ok) p.var = 0; return p; }

// ---- dựng SSA rồi viết lại từng khối theo cây trội ----
static void cur_set(O *o, u32 slot, u32 d) { if (o->cur[slot] == d) return; vput(o, &o->undo, slot); vput(o, &o->undo, o->cur[slot]); o->cur[slot] = d; }
static bool place_phis(O *o, Fn *f, const Vec *order) {
    u32 nw = (o->slots + 63) / 64; if ((u64)nw * f->nb > 1u << 21) return false;
    u64 *bits = calloc((size_t)nw * f->nb * 4 + 1, 8); if (!bits) return false;
    u64 *gen_ = bits, *kill = bits + (size_t)nw * f->nb, *live = kill + (size_t)nw * f->nb, *phi = live + (size_t)nw * f->nb;
#define SET(m, b, s) ((m)[(size_t)(b) * nw + (s) / 64] |= 1ull << ((s) & 63))
#define HAS(m, b, s) ((m)[(size_t)(b) * nw + (s) / 64] >> ((s) & 63) & 1)
    for (u32 k = 0; nw && k < f->nb; k++) if (f->b[k].reach) for (u32 i = 0; i < f->b[k].ins.n; i++) {
        u32 at = f->b[k].ins.w[i]; int op = OPC(o, at); if (op != SpvOpLoad && op != SpvOpStore) continue;
        Ptr p = var_ptr(o, W(o, at)[op == SpvOpLoad ? 3 : 1]); if (!p.var) continue;
        u32 s0 = o->v[p.var - 1].base + p.slot; for (u32 s = s0; s < s0 + p.n; s++) if (op == SpvOpStore) SET(kill, k, s); else if (!HAS(kill, k, s)) SET(gen_, k, s);
    }
    for (bool more = nw > 0; more;) { more = false; for (u32 i = 0; i < order->n; i++) { u32 b = order->w[i]; for (u32 j = 0; j < nw; j++) { u64 x = 0; for (u32 q = 0; q < f->b[b].succ.n; q++) x |= live[(size_t)f->b[b].succ.w[q] * nw + j]; x = gen_[(size_t)b * nw + j] | (x & ~kill[(size_t)b * nw + j]); if (x != live[(size_t)b * nw + j]) { live[(size_t)b * nw + j] = x; more = true; } } } }
    for (bool more = nw > 0; more;) { more = false; for (u32 i = order->n; i-- > 0;) { u32 b = order->w[i]; for (u32 q = 0; q < f->b[b].df.n; q++) { u32 y = f->b[b].df.w[q]; for (u32 j = 0; j < nw; j++) { u64 x = (kill[(size_t)b * nw + j] | phi[(size_t)b * nw + j]) & live[(size_t)y * nw + j] & ~phi[(size_t)y * nw + j]; if (x) { phi[(size_t)y * nw + j] |= x; more = true; } } } } }
    u32 np = o->nph; for (size_t j = 0; j < (size_t)nw * f->nb; j++) np += (u32)__builtin_popcountll(phi[j]);
    for (u32 k = 0; k < f->nb; k++) if (f->b[k].reach) for (u32 i = 0; i < f->b[k].ins.n && OPC(o, f->b[k].ins.w[i]) == SpvOpPhi; i++) np++;
    if (np > o->cph) { NPhi *q = realloc(o->ph, np * sizeof *q); if (!q) { free(bits); return false; } o->ph = q; o->cph = np; }
    for (u32 k = 0; k < f->nb; k++) if (f->b[k].reach) {
        for (u32 i = 0; i < f->b[k].ins.n && OPC(o, f->b[k].ins.w[i]) == SpvOpPhi; i++) { u32 at = f->b[k].ins.w[i]; NPhi *p = &o->ph[o->nph]; memset(p, 0, sizeof *p); p->orig = at; p->id = W(o, at)[2]; p->type = W(o, at)[1]; p->n = (u32)comps(o, p->type, &p->elem); p->typed = true; vput(o, &f->b[k].phis, o->nph++); }
        for (u32 v = 0; nw && v < o->nv; v++) if (o->v[v].ok) for (u32 s = 0; s < o->v[v].slots; s += o->v[v].per) {
            NPhi *p = NULL; for (u32 c = 0; c < o->v[v].per; c++) if (HAS(phi, k, o->v[v].base + s + c)) { if (!p) { p = &o->ph[o->nph]; memset(p, 0, sizeof *p); vput(o, &f->b[k].phis, o->nph++); p->elem = o->v[v].elem; } p->slot[p->n++] = o->v[v].base + s + c; }
        }
    }
    for (u32 k = 0; k < o->nph && !o->bad; k++) if (!o->ph[k].id) o->ph[k].id = new_id(o);
    free(bits); return !o->bad;
#undef SET
#undef HAS
}
static u32 storage_of(O *o, u32 ptr) { u32 d = tdef(o, type_of(o, ptr)); return d && OPC(o, d) == SpvOpTypePointer ? W(o, d)[2] : ~0u; }
static u32 base_var(O *o, u32 ptr) { for (int g = 0; g < 8; g++) { u32 d = o->def[ptr]; if (!d) return 0; int op = OPC(o, d); if (op == SpvOpVariable) return ptr; if (op != SpvOpAccessChain && op != SpvOpInBoundsAccessChain && op != SpvOpBitcast) return 0; ptr = W(o, d)[3]; } return 0; }
static u32 deco_find(O *o, u32 id, u32 deco, bool member) { for (u32 k = 0; k < o->glob.n; k++) { const u32 *w = W(o, o->glob.w[k]); int op = (int)(w[0] & 0xffff); if (member ? op == SpvOpMemberDecorate && w[1] == id && w[3] == deco : op == SpvOpDecorate && w[1] == id && w[2] == deco) return k + 1; } return 0; }
enum { M_FIXED = 1, M_PLAIN, M_WILD };              // không đổi suốt shader; đổi được khi có lệnh ghi; không được gộp
static u8 mem_kind(O *o, u32 ptr) {
    u32 st = storage_of(o, ptr); if (st == SpvStorageClassUniformConstant || st == SpvStorageClassPushConstant) return M_FIXED;
    u32 v = base_var(o, ptr); if (st == SpvStorageClassInput) { if (!v) return M_WILD; for (u32 k = 0; k < o->glob.n; k++) { const u32 *w = W(o, o->glob.w[k]); if ((w[0] & 0xffff) == SpvOpDecorate && w[1] == v && w[2] == SpvDecorationBuiltIn && w[3] == SpvBuiltInHelperInvocation) return M_WILD; } return M_FIXED; }
    if (st == SpvStorageClassFunction || st == SpvStorageClassPrivate || st == SpvStorageClassWorkgroup) return st == SpvStorageClassWorkgroup ? M_WILD : M_PLAIN;
    if (st != SpvStorageClassUniform && st != SpvStorageClassStorageBuffer && st != SpvStorageClassPhysicalStorageBuffer) return M_WILD;
    if (st == SpvStorageClassUniform) return M_FIXED;
    if (!v) { // địa chỉ GPU: tìm khối ở kiểu con trỏ đầu tiên
        u32 p = ptr; for (int g = 0; g < 8; g++) { u32 d = o->def[p]; if (!d || (OPC(o, d) != SpvOpAccessChain && OPC(o, d) != SpvOpInBoundsAccessChain)) break; p = W(o, d)[3]; }
        v = p;
    }
    u32 d = tdef(o, type_of(o, v)), s = d ? W(o, d)[3] : 0; while (s && tdef(o, s) && (OPC(o, tdef(o, s)) == SpvOpTypeArray || OPC(o, tdef(o, s)) == SpvOpTypeRuntimeArray)) s = W(o, tdef(o, s))[2];
    if (deco_find(o, v, SpvDecorationCoherent, false) || deco_find(o, v, SpvDecorationVolatile, false) || deco_find(o, s, SpvDecorationCoherent, true)) return M_WILD;
    return deco_find(o, v, SpvDecorationNonWritable, false) || deco_find(o, s, SpvDecorationNonWritable, true) ? M_FIXED : M_PLAIN;
}
static void use_id(O *o, u32 *w) { *w = use(o, *w); }
static void rewrite(O *o, u32 at) { // một lệnh thường
    int op = OPC(o, at); u32 len = LEN(o, at); bool rt, rid; int first = head(op, &rt, &rid);
    if (op == SpvOpPhi) return;
    if (op == SpvOpLoad) {
        u32 res = W(o, at)[2]; Ptr p = var_ptr(o, W(o, at)[3]);
        if (p.var) { Val v = { .n = (u8)p.n, .kind = 2 }; memcpy(v.d, o->cur + o->v[p.var - 1].base + p.slot, p.n * 4ul); o->val[res] = v; return; }
        u32 w[8]; if (len > 8) { o->bad = true; return; } memcpy(w, W(o, at), len * 4ul); w[3] = use(o, w[3]); u32 T = w[1];
        u32 st = storage_of(o, w[3]); u8 k = len > 4 && w[4] & 1 ? M_WILD : mem_kind(o, w[3]); u32 salt = o->dh[res] ^ (k == M_FIXED ? 0 : (st == SpvStorageClassFunction || st == SpvStorageClassPrivate ? o->epf * 2 + 1 : o->epm * 2) * 0x10001u + 7);
        u32 id = emit(o, w, len, salt, k != M_WILD); set_id(o, res, T, id); return;
    }
    if (op == SpvOpStore) {
        Ptr p = var_ptr(o, W(o, at)[1]);
        if (p.var) { u32 s0 = o->v[p.var - 1].base + p.slot; Val v = { 0 }; if (p.n <= o->v[p.var - 1].per) v = *getv(o, W(o, at)[2]); u32 z = v.kind == 2 ? 0 : zero_of(o, o->v[p.var - 1].elem); for (u32 k = 0; k < p.n && !o->bad; k++) cur_set(o, s0 + k, v.kind == 2 ? v.d[k] : z); return; }
        u32 st = storage_of(o, W(o, at)[1]); if (st == SpvStorageClassFunction || st == SpvStorageClassPrivate) o->epf++; else o->epm++;
    }
    if ((op == SpvOpAccessChain || op == SpvOpInBoundsAccessChain) && var_ptr(o, W(o, at)[3]).var) return;
    u32 res = rid ? W(o, at)[first - 1] : 0, T = rt ? W(o, at)[1] : 0, te = 0; int n = rt ? comps(o, T, &te) : 0;
    if (n) { // lệnh chỉ dời thành phần: không phát gì
        Val r = { .n = (u8)n, .kind = 2 }; const u32 *w = W(o, at); bool done = false;
        if (op == SpvOpCompositeExtract && len == 5) { Val v = *getv(o, w[3]); if (v.kind == 2 && w[4] < v.n) { r.d[0] = v.d[w[4]]; done = true; } }
        else if (op == SpvOpCopyObject) { Val v = *getv(o, w[3]); if (v.kind == 2) { r = v; done = true; } }
        else if (op == SpvOpBitcast) { Val v = *getv(o, w[3]); u32 e; if (v.kind == 2 && v.n == n && comps(o, type_of(o, w[3]), &e) && width(o, e) == width(o, te)) { r = v; done = true; } }
        else if (op == SpvOpCompositeConstruct) { u32 c = 0; done = true; for (u32 k = 3; k < len && done; k++) { Val v = *getv(o, W(o, at)[k]); if (v.kind != 2 || c + v.n > (u32)n) { done = false; break; } for (u32 j = 0; j < v.n; j++) r.d[c++] = v.d[j]; } done = done && c == (u32)n; }
        else if (op == SpvOpVectorShuffle) { Val a = *getv(o, w[3]), b = *getv(o, w[4]); done = a.kind == 2 && b.kind == 2; u32 z = zero_of(o, te); for (int k = 0; k < n && done; k++) { u32 x = W(o, at)[5 + k]; r.d[k] = x < a.n ? a.d[x] : x - a.n < b.n ? b.d[x - a.n] : z; } }
        else if (op == SpvOpCompositeInsert && len == 6) { Val a = *getv(o, w[3]), b = *getv(o, w[4]); if (a.kind == 2 && b.kind == 2 && b.n == n && a.n == 1 && w[5] < (u32)n) { r = b; r.d[w[5]] = a.d[0]; done = true; } }
        if (done && !o->bad) { o->val[res] = r; return; }
        if (purity(op) == P_PURE) { u32 cw[8]; if (len <= 8) { memcpy(cw, W(o, at), len * 4ul); if (simplify(o, op, cw, len, &r)) { o->val[res] = r; return; } } }
    }
    u32 small[40], *w = len <= 40 ? small : malloc(len * 4ul); if (!w) { o->bad = true; return; }
    memcpy(w, W(o, at), len * 4ul);
    int m, stop = id_words(w, op, first, (int)len, &m); if (stop < 0) o->bad = true;
    for (int k = first; k < (int)len && !o->bad; k++) if (k < stop || (m >= 0 && k > m)) use_id(o, &w[k]);
    if (o->bad) { if (w != small) free(w); return; }
    int pu = purity(op);
    if (op == SpvOpSelect && comps(o, type_of(o, w[3]), &te) == 1) { u32 f = o->def[w[3]]; if (f && OPC(o, f) == SpvOpLogicalNot) { u32 t = w[4]; w[3] = W(o, f)[3]; w[4] = w[5]; w[5] = t; } }
    if (!rid) emit_raw(o, w, len);
    else { u32 id = emit(o, w, len, o->dh[res] ^ (pu == P_BLOCK ? (o->bi + 1) * 0x20003u : 0), pu >= P_BLOCK); set_id(o, res, T, id); }
    if (pu == P_NO && op != SpvOpStore) { o->epm++; if (op == SpvOpFunctionCall) o->epf++; }
    if (w != small) free(w);
}
static void phi_out(O *o, Fn *f, u32 from) { // giá trị đi theo cạnh ra khỏi khối này
    for (u32 q = 0; q < f->b[from].succ.n; q++) { Blk *s = &f->b[f->b[from].succ.w[q]]; for (u32 k = 0; k < s->phis.n && !o->bad; k++) {
        NPhi *p = &o->ph[s->phis.w[k]]; PhiArg a = { .pred = from }; u32 src = 0;
        if (p->orig) { for (u32 z = 4; z < LEN(o, p->orig); z += 2) if (W(o, p->orig)[z] == f->b[from].label) src = W(o, p->orig)[z - 1]; if (!src) { o->bad = true; return; } }
        if (!p->n) a.id = use(o, src);
        else {
            if (src) { Val v = *getv(o, src); if (v.kind != 2 || v.n != p->n) { o->bad = true; return; } memcpy(a.d, v.d, sizeof a.d); } else for (u32 c = 0; c < p->n; c++) a.d[c] = o->cur[p->slot[c]];
            bool k_ = true; for (u32 c = 0; c < p->n; c++) if (!is_const(o, a.d[c])) { if (!p->typed) { u32 e, n; root_t(o, a.d[c], &e, &n); p->elem = e; p->typed = true; } k_ = false; }
            if (!k_) a.id = mat(o, a.d, p->n, p->elem);
        }
        if (p->na == p->ca) { u32 c = p->ca ? p->ca * 2 : 4; PhiArg *x = realloc(p->a, c * sizeof *x); if (!x) { o->bad = true; return; } p->a = x; p->ca = c; }
        p->a[p->na++] = a;
    } }
}
static void do_block(O *o, Fn *f, u32 bi) {
    Blk *b = &f->b[bi]; o->bi = bi; o->cb = b; o->epf++; o->epm++;
    for (u32 k = 0; k < b->phis.n; k++) {
        NPhi *p = &o->ph[b->phis.w[k]]; if (!p->orig) p->type = p->n == 1 ? p->elem : vec_t(o, p->elem, p->n);
        p->typed = true; u32 w[3] = { 3u << 16 | SpvOpPhi, p->type, p->id }, off = put_ins(o, w, 3); if (o->bad) return;
        o->def[p->id] = off; if (p->orig) set_id(o, p->id, p->type, p->id); else for (u32 c = 0; c < p->n; c++) cur_set(o, p->slot[c], p->id << 3 | c);
    }
    for (u32 i = 0; i < b->ins.n && !o->bad; i++) rewrite(o, b->ins.w[i]);
    phi_out(o, f, bi); if (o->bad) return;
    int op = OPC(o, b->term); u32 len = LEN(o, b->term);
    if (op == SpvOpBranchConditional) {
        u32 w[4]; memcpy(w, W(o, b->term), 16); w[0] = 4u << 16 | SpvOpBranchConditional; w[1] = use(o, w[1]); u32 d = o->def[w[1]];
        if (d && OPC(o, d) == SpvOpLogicalNot) { u32 t = w[2]; w[1] = W(o, d)[3]; w[2] = w[3]; w[3] = t; }
        if (d && (OPC(o, d) == SpvOpConstantTrue || OPC(o, d) == SpvOpConstantFalse)) o->folded = true;
        b->term = put_ins(o, w, 4);
    } else if (op == SpvOpEmitMeshTasksEXT) { u32 w[5]; if (len > 5) { o->bad = true; return; } memcpy(w, W(o, b->term), len * 4ul); for (u32 k = 1; k < len; k++) w[k] = use(o, w[k]); b->term = put_ins(o, w, len);
    } else if (op == SpvOpSwitch || op == SpvOpReturnValue) { u32 *w = malloc(len * 4ul); if (!w) { o->bad = true; return; } memcpy(w, W(o, b->term), len * 4ul); w[1] = use(o, w[1]); b->term = put_ins(o, w, len); free(w); }
}
static bool ssa(O *o, Fn *f, bool entry) {
    Vec order = { 0 }; bool ok = flow(o, f, &order); if (ok && fuse(o, f)) ok = flow(o, f, &order);
    if (ok) { memset(o->ptr, 0, o->bound * sizeof *o->ptr); pick_vars(o, f, entry); ok = !o->bad && place_phis(o, f, &order); }
    free(order.w); if (!ok) return false;
    free(o->cur); o->cur = calloc(o->slots + 1, 4); u32 *st = malloc((f->nb + 1) * 16ul); if (!o->cur || !st) { free(st); return false; }
    for (u32 k = 0; k < o->nv; k++) if (o->v[k].ok) { Var *v = &o->v[k]; Val i = { 0 }; if (v->init) i = *getv(o, v->init); u32 z = zero_of(o, v->elem); for (u32 s = 0; s < v->slots; s++) o->cur[v->base + s] = i.kind == 2 && v->slots <= 4 ? i.d[s] : z; }
    memset(o->bucket, 0, 4096 * 4); o->ne = 1; o->undo.n = 0; u32 sp = 0; // ngăn: khối, con kế tiếp, mốc undo, mốc bảng gộp
    st[0] = 0; st[1] = ~0u; sp = 1;
    while (sp && !o->bad) {
        u32 *s = st + (sp - 1) * 4;
        if (s[1] == ~0u) { s[1] = 0; s[2] = o->undo.n; s[3] = o->ne; do_block(o, f, s[0]); }
        if (o->bad) break;
        if (s[1] < f->b[s[0]].kids.n) { u32 c = f->b[s[0]].kids.w[s[1]++]; s[4] = c; s[5] = ~0u; sp++; continue; }
        while (o->undo.n > s[2]) { o->undo.n -= 2; o->cur[o->undo.w[o->undo.n]] = o->undo.w[o->undo.n + 1]; }
        while (o->ne > s[3]) { o->ne--; o->bucket[o->e[o->ne].hash & 4095] = o->e[o->ne].next; }
        sp--;
    }
    free(st); if (o->bad) return false;
    u32 n = 0; for (u32 k = 0; k < f->vars.n; k++) if (!var_ptr(o, W(o, f->vars.w[k])[2]).var) f->vars.w[n++] = f->vars.w[k]; // biến đã tách thì bỏ hẳn
    f->vars.n = n; return true;
}

// ---- bỏ mã chết, viết ra ----
static void mark(O *o, u32 *w) { if (*w < o->bound && !o->live[*w]) { o->live[*w] = true; vput(o, &o->undo, *w); } }
static void words_of(O *o, Vec *r, u32 off) { u32 n = LEN(o, off); for (u32 k = 0; k < n; k++) vput(o, r, o->p[off + k]); }
static u32 null_of(O *o, u32 type) { return intern(o, SpvOpConstantNull, 1, &type); }
static bool side(O *o, u32 off) { return purity(OPC(o, off)) == P_NO; }
static bool glob_keep(O *o, u32 off) { // phần chung có cần không; cần thì đánh dấu thứ nó dùng
    int op = OPC(o, off); u32 *w = W(o, off), n = LEN(o, off), k = n;
    if ((op >= SpvOpSource && op <= SpvOpString) || op == SpvOpModuleProcessed || op == SpvOpSourceContinued || op == SpvOpDecorate || op == SpvOpMemberDecorate || op == SpvOpLine || op == SpvOpNoLine) return false;
    bool rt, rid; head(op, &rt, &rid); u32 id = rid ? w[rt ? 2 : 1] : 0;
    bool spec = op >= SpvOpSpecConstantTrue && op <= SpvOpSpecConstantOp;
    if (rid && !spec && op != SpvOpExtInstImport && !(op == SpvOpVariable && w[3] != SpvStorageClassPrivate) && !o->live[id]) return false;
    if (rid) o->live[id] = true;
    if (rt) mark(o, w + 1);
    switch (op) {
        case SpvOpTypeVector: case SpvOpTypeMatrix: case SpvOpTypeImage: case SpvOpTypeSampledImage: case SpvOpTypeRuntimeArray: mark(o, w + 2); break; case SpvOpTypeArray: mark(o, w + 2); mark(o, w + 3); break;
        case SpvOpTypeStruct: case SpvOpTypeFunction: k = 2; break; case SpvOpTypePointer: mark(o, w + 3); break; case SpvOpConstantComposite: case SpvOpSpecConstantComposite: case SpvOpExecutionModeId: k = 3; break; case SpvOpSpecConstantOp: case SpvOpVariable: k = 4; break;
    }
    for (; k < n; k++) mark(o, w + k);
    return true;
}
static u32 *write_out(O *o, size_t *words) {
    for (u32 q = 0; q < o->nf; q++) { Fn *f = &o->f[q]; if (f->dead) continue; for (u32 k = 0; k < f->nb; k++) if (f->b[k].reach && f->b[k].merge && OPC(o, f->b[k].merge) == SpvOpLoopMerge) { // khối continue không ai tới vẫn phải còn cạnh quay về đầu vòng
        u32 c = W(o, f->b[k].merge)[2]; for (u32 j = 0; j < f->nb; j++) if (f->b[j].label == c && !f->b[j].reach) for (u32 i = 0; i < f->b[k].phis.n; i++) { NPhi *p = &o->ph[f->b[k].phis.w[i]]; if (p->na == p->ca) { u32 cc = p->ca * 2 + 4; PhiArg *x = realloc(p->a, cc * sizeof *x); if (!x) return NULL; p->a = x; p->ca = cc; } p->a[p->na++] = (PhiArg){ .pred = j, .id = null_of(o, p->type) }; }
    } }
    for (u32 k = 0; k < o->nph; k++) for (u32 j = 0; j < o->ph[k].na; j++) if (!o->ph[k].a[j].id) o->ph[k].a[j].id = kvecd(o, o->ph[k].a[j].d, o->ph[k].n, o->ph[k].elem);
    u32 *phi_of = calloc(o->bound, 4); o->live = calloc(o->bound, 1); if (o->bad || !phi_of || !o->live) { free(phi_of); return NULL; }
    for (u32 k = 0; k < o->nph; k++) phi_of[o->ph[k].id] = k + 1;
    o->undo.n = 0;
    for (u32 q = 0; q < o->nf; q++) { Fn *f = &o->f[q]; if (f->dead) continue; mark(o, W(o, f->def) + 1); mark(o, W(o, f->def) + 4); o->live[f->id] = true; for (u32 k = 0; k < f->params.n; k++) mark(o, W(o, f->params.w[k]) + 1);
        for (u32 k = 0; k < f->nb; k++) if (f->b[k].reach) {
            Blk *b = &f->b[k]; for (u32 i = 0; i < b->out.n; i++) if (side(o, b->out.w[i])) { u32 at = b->out.w[i]; bool rt, rid; int h = head(OPC(o, at), &rt, &rid); each_id(o, at, mark); if (rt) mark(o, W(o, at) + 1); if (rid) o->live[W(o, at)[h - 1]] = true; }
            int op = OPC(o, b->term); if (op == SpvOpBranchConditional || op == SpvOpSwitch || op == SpvOpReturnValue) mark(o, W(o, b->term) + 1);
            if (op == SpvOpEmitMeshTasksEXT) each_id(o, b->term, mark);
        } }
    while (o->undo.n && !o->bad) { // lan ngược từ các lệnh có tác dụng phụ
        u32 id = o->undo.w[--o->undo.n], d = o->def[id]; if (phi_of[id]) { NPhi *p = &o->ph[phi_of[id] - 1]; mark(o, &p->type); for (u32 k = 0; k < p->na; k++) mark(o, &p->a[k].id); continue; }
        if (!d || (OPC(o, d) < SpvOpFunctionCall && OPC(o, d) != SpvOpExtInst)) { if (d && OPC(o, d) == SpvOpUndef) mark(o, W(o, d) + 1); continue; } // kiểu, hằng, biến: tính ở dưới
        bool rt, rid; head(OPC(o, d), &rt, &rid); if (OPC(o, d) == SpvOpVariable) { mark(o, W(o, d) + 1); if (LEN(o, d) > 4) mark(o, W(o, d) + 4); continue; }
        each_id(o, d, mark); if (rt) mark(o, W(o, d) + 1);
    }
    Vec keep = { 0 }, r = { 0 }; bool *need = calloc(o->bound, 1); if (!need) o->bad = true;
    for (int s = 1; s >= 0 && !o->bad; s--) { Vec *g = s ? &o->fresh : &o->glob; for (u32 k = g->n; k-- > 0;) if (glob_keep(o, g->w[k])) vput(o, &keep, g->w[k]); }
    for (u32 k = 0; k < 5; k++) vput(o, &r, o->p[k]);
    bool decos = false;
    for (u32 k = keep.n; k-- > 0 && !o->bad;) {
        u32 at = keep.w[k]; int op = OPC(o, at);
        if (!decos && ((op >= SpvOpTypeVoid && op <= SpvOpVariable) || op == SpvOpUndef)) { // đã hết phần đầu: tới lượt decoration
            decos = true; for (u32 j = 0; j < o->glob.n; j++) { u32 d = o->glob.w[j]; int x = OPC(o, d); if (x != SpvOpDecorate && x != SpvOpMemberDecorate) continue; if (o->live[W(o, d)[1]]) words_of(o, &r, d); if (x == SpvOpDecorate) for (u32 z = 0; z < o->dup.n; z += 2) if (o->dup.w[z] == W(o, d)[1] && o->live[o->dup.w[z + 1]]) { u32 h = r.n; words_of(o, &r, d); if (!o->bad) r.w[h + 1] = o->dup.w[z + 1]; } }
        }
        if (op != SpvOpEntryPoint) { words_of(o, &r, at); continue; }
        u32 h = r.n, n = LEN(o, at), j = 0; for (j = 0; j < 3; j++) vput(o, &r, W(o, at)[j]);
        for (; j < n; j++) { u32 w = W(o, at)[j]; vput(o, &r, w); if (!(w & 255) || !(w >> 8 & 255) || !(w >> 16 & 255) || !(w >> 24)) { j++; break; } }
        for (; j < n; j++) if (W(o, at)[j] < o->bound && o->live[W(o, at)[j]]) vput(o, &r, W(o, at)[j]);
        if (!o->bad) r.w[h] = (r.n - h) << 16 | SpvOpEntryPoint;
    }
    for (u32 q = 0; q < o->nf && !o->bad; q++) {
        Fn *f = &o->f[q]; if (f->dead) continue;
        words_of(o, &r, f->def); for (u32 k = 0; k < f->params.n; k++) words_of(o, &r, f->params.w[k]);
        for (u32 k = 0; k < f->nb; k++) if (f->b[k].reach && f->b[k].merge) { need[W(o, f->b[k].merge)[1]] = true; if (OPC(o, f->b[k].merge) == SpvOpLoopMerge) need[W(o, f->b[k].merge)[2]] = true; }
        for (u32 k = 0; k < f->nb; k++) {
            Blk *b = &f->b[k]; if (!b->reach && !need[b->label]) continue;
            vput(o, &r, 2u << 16 | SpvOpLabel); vput(o, &r, b->label);
            if (!b->reach) { u32 hd = 0; for (u32 j = 0; j < f->nb; j++) if (f->b[j].reach && f->b[j].merge && OPC(o, f->b[j].merge) == SpvOpLoopMerge && W(o, f->b[j].merge)[2] == b->label) hd = f->b[j].label; if (hd) { vput(o, &r, 2u << 16 | SpvOpBranch); vput(o, &r, hd); } else vput(o, &r, 1u << 16 | SpvOpUnreachable); continue; }
            if (!k) for (u32 i = 0; i < f->vars.n; i++) if (o->live[W(o, f->vars.w[i])[2]]) words_of(o, &r, f->vars.w[i]);
            for (u32 i = 0; i < b->phis.n; i++) { NPhi *p = &o->ph[b->phis.w[i]]; if (!o->live[p->id]) continue; vput(o, &r, (3 + 2 * p->na) << 16 | SpvOpPhi); vput(o, &r, p->type); vput(o, &r, p->id); for (u32 j = 0; j < p->na; j++) { vput(o, &r, p->a[j].id); vput(o, &r, f->b[p->a[j].pred].label); } }
            for (u32 i = 0; i < b->out.n; i++) { u32 at = b->out.w[i]; if (!side(o, at)) { bool rt, rid; int h = head(OPC(o, at), &rt, &rid); if (!rid || !o->live[W(o, at)[h - 1]]) continue; } words_of(o, &r, at); }
            if (b->merge) words_of(o, &r, b->merge);
            words_of(o, &r, b->term);
        }
        vput(o, &r, 1u << 16 | SpvOpFunctionEnd);
    }
    if (!o->bad) r.w[3] = o->bound;
    free(keep.w); free(need); free(phi_of); if (o->bad) { free(r.w); return NULL; }
    *words = r.n; return r.w;
}

bool spv_check(const u32 *code, size_t words);
static u32 *once(const u32 *code, size_t words, size_t *out, bool *again) {
    if (!spv_check(code, words)) return NULL;                                       // từ đây trở đi mọi id đều đã khai và đúng kiểu
    if (words < 6 || words > 1u << 22 || code[0] != SpvMagicNumber || code[3] > 1u << 22 || code[3] < 2) return NULL;
    O s, *o = &s; memset(o, 0, sizeof *o); u32 *r = NULL; o->bound = code[3]; o->cap = o->bound * 2; o->pcap = (u32)words * 3 + 1024;
    o->p = malloc(o->pcap * 4ul); o->def = calloc(o->cap, 4); o->val = calloc(o->cap, sizeof *o->val); o->dh = calloc(o->cap, 4); o->map = calloc(o->cap, 4); o->ptr = calloc(o->cap, sizeof *o->ptr); o->bucket = malloc(4096 * 4);
    if (o->p && o->def && o->val && o->dh && o->map && o->ptr && o->bucket) {
        memcpy(o->p, code, words * 4); o->pn = (u32)words;
        if (parse(o, (u32)words)) {
            o->u32t = intern(o, SpvOpTypeInt, 2, (u32[]){ 32, 0 }); Fn *e = NULL; bool ok = true;
            for (u32 k = 0; k < o->nf; k++) if (o->f[k].id == o->entry) e = &o->f[k];
            if (e) inline_calls(o, e); else ok = false;
            for (u32 k = 0; k < o->nf && ok && !o->bad; k++) if (!o->f[k].dead) { if (&o->f[k] != e && !o->f[k].calls) { o->f[k].dead = true; continue; } ok = ssa(o, &o->f[k], &o->f[k] == e && !e->calls); }
            if (ok && !o->bad) r = write_out(o, out);
        }
    }
    *again = o->folded;
    for (u32 k = 0; k < o->nf; k++) { Fn *f = &o->f[k]; for (u32 j = 0; j < f->nb; j++) drop_blk(&f->b[j]); free(f->b); free(f->vars.w); free(f->params.w); }
    for (u32 k = 0; k < o->nph; k++) free(o->ph[k].a);
    free(o->p); free(o->def); free(o->val); free(o->dh); free(o->map); free(o->ptr); free(o->live); free(o->glob.w); free(o->fresh.w); free(o->dup.w); free(o->f); free(o->gh.w); free(o->v); free(o->cur); free(o->undo.w); free(o->e); free(o->bucket); free(o->ph);
    return r;
}
bool spv_optimize(u32 **code, size_t *words) { // false: để nguyên module cũ
    if (!code || !*code) return false;
    size_t n = 0, before = *words; bool again = false, any = false;
    for (int k = 0; k < 3; k++) { u32 *r = once(*code, *words, &n, &again); if (!r) break; free(*code); *code = r; *words = n; any = true; if (!again) break; }
    if (any) opt_count(OPT_GPU_SPV, before > *words ? before - *words : 0);
    return any;
}

// ---- hạ phiên bản cho driver Vulkan 1.1 (SPIR-V 1.3) và 1.2 (SPIR-V 1.5) ----
// Bộ dịch luôn viết theo 1.6. Bản thấp hơn cần: danh sách biến của OpEntryPoint chỉ gồm vào và ra (trước 1.4), và tên phần mở rộng cho những khả năng về sau mới thành chuẩn.
bool spv_version(u32 **code, size_t *words, u32 ver) { // ver: 0x10300, 0x10500; 0 hoặc từ 0x10600 trở lên thì để nguyên
    if (!ver || ver >= 0x10600 || !code || !*code || *words < 5) return true;
    const u32 *w = *code; size_t n = *words; bool have[8] = { 0 }, want[8] = { 0 }; u32 bound = w[3];
    static const char *const ext[8] = { "SPV_KHR_float_controls", "SPV_EXT_descriptor_indexing", "SPV_KHR_physical_storage_buffer", "SPV_EXT_shader_viewport_index_layer", "SPV_EXT_demote_to_helper_invocation", "SPV_KHR_non_semantic_info", "SPV_KHR_vulkan_memory_model", "SPV_KHR_8bit_storage" };
    u8 *st = calloc(bound, 1); u32 *r = malloc((n + 64) * 4); if (!st || !r) { free(st); free(r); return false; }
    for (size_t k = 5; k < n && w[k] >> 16; k += w[k] >> 16) {
        int op = (int)(w[k] & 0xffff); u32 c = w[k + 1], len = w[k] >> 16;
        if (op == SpvOpVariable && w[k + 2] < bound) st[w[k + 2]] = w[k + 3] == SpvStorageClassInput || w[k + 3] == SpvStorageClassOutput ? 1 : 2;
        if (op == SpvOpExtension) for (int j = 0; j < 8; j++) if (!strncmp((const char *)(w + k + 1), ext[j], (len - 1) * 4ul)) have[j] = true;
        if (op != SpvOpCapability) continue;
        if (ver < 0x10400 && c >= SpvCapabilityDenormPreserve && c <= SpvCapabilityRoundingModeRTZ) want[0] = true;
        if (c == SpvCapabilityDemoteToHelperInvocation) want[4] = true;
        if (ver >= 0x10500) continue;
        if (c >= SpvCapabilityShaderNonUniform && c <= SpvCapabilityStorageTexelBufferArrayNonUniformIndexing) want[1] = true;
        if (c == SpvCapabilityPhysicalStorageBufferAddresses) want[2] = true;
        if (c == SpvCapabilityShaderLayer || c == SpvCapabilityShaderViewportIndex) want[3] = true;
        if (c == SpvCapabilityVulkanMemoryModel) want[6] = true;
        if (c == SpvCapabilityStorageBuffer8BitAccess) want[7] = true;
    }
    size_t q = 5; memcpy(r, w, 20); r[1] = ver; bool put = false, layer = false;
    for (size_t k = 5; k < n && w[k] >> 16; k += w[k] >> 16) {
        int op = (int)(w[k] & 0xffff); u32 len = w[k] >> 16;
        if (op == SpvOpCapability && want[3] && (w[k + 1] == SpvCapabilityShaderLayer || w[k + 1] == SpvCapabilityShaderViewportIndex)) { if (!layer) { r[q++] = 2u << 16 | SpvOpCapability; r[q++] = SpvCapabilityShaderViewportIndexLayerEXT; layer = true; } continue; }
        if (op != SpvOpCapability && !put) { put = true; for (int j = 0; j < 8; j++) if (want[j] && !have[j]) { u32 l = (u32)strlen(ext[j]) / 4 + 1; r[q++] = (l + 1) << 16 | SpvOpExtension; memset(r + q, 0, l * 4); memcpy(r + q, ext[j], strlen(ext[j])); q += l; } }
        if (op == SpvOpEntryPoint && ver < 0x10400) {
            size_t h = q; u32 j = 0; for (; j < 3; j++) r[q++] = w[k + j];
            for (; j < len; j++) { u32 x = w[k + j]; r[q++] = x; if (!(x & 255) || !(x >> 8 & 255) || !(x >> 16 & 255) || !(x >> 24)) { j++; break; } }
            for (; j < len; j++) if (w[k + j] < bound && st[w[k + j]] == 1) r[q++] = w[k + j];
            r[h] = (u32)(q - h) << 16 | SpvOpEntryPoint; continue;
        }
        memcpy(r + q, w + k, len * 4ul); q += len;
    }
    free(st); free(*code); *code = r; *words = q; return true;
}
// Bước cuối chung của các bộ dịch: rút gọn (nếu bật) rồi hạ phiên bản theo ShOpts.spec[7]
bool spv_done(u32 **code, size_t *words, const ShOpts *o) { if (opt_on(OPT_GPU_SPV)) spv_optimize(code, words); return spv_version(code, words, o ? o->spec[7] : 0); }

// ---- kiểm kiểu trước khi trả ----
// Shader hỏng (hoặc bị sửa) có thể khiến bộ dịch ghép ra lệnh sai kiểu; driver gặp thứ đó thì sập. Kiểm các luật hay vỡ nhất, sai thì coi như không dịch được.
static bool chk_int(O *o, u32 t, u32 *n, u32 *w) { u32 e; *n = (u32)comps(o, t, &e); if (!*n) return false; *w = width(o, e); return OPC(o, tdef(o, e)) == SpvOpTypeInt; }
static bool chk_flt(O *o, u32 t, u32 *n, u32 *w) { u32 e; *n = (u32)comps(o, t, &e); if (!*n) return false; *w = width(o, e); return OPC(o, tdef(o, e)) == SpvOpTypeFloat; }
static bool chk_bool(O *o, u32 t, u32 *n) { u32 e; *n = (u32)comps(o, t, &e); return *n && OPC(o, tdef(o, e)) == SpvOpTypeBool; }
static bool chk_ins(O *o, u32 at) {
    int op = OPC(o, at), m; u32 len = LEN(o, at), T = 0, n, w, a, b, c; const u32 *q = W(o, at); bool rt, rid; int first = head(op, &rt, &rid), stop = op == SpvOpPhi ? (int)len : id_words(q, op, first, (int)len, &m);
    if (op == SpvOpPhi) { if (len < 5 || !(len & 1) || !tdef(o, q[1])) return false; for (u32 k = 3; k < len; k += 2) if (q[k] >= o->bound || q[k + 1] >= o->bound || !o->def[q[k]] || type_of(o, q[k]) != q[1]) return false; return true; }
    if (stop < 0) return true;
    if (stop > (int)len) return false;
    for (int k = first; k < (int)len; k++) if (k < stop || (m >= 0 && k > m)) if (!q[k] || q[k] >= o->bound || !o->def[q[k]]) return false;
    if (rt) { T = q[1]; if (!tdef(o, T)) return false; }
    u32 t1 = (int)len > first ? type_of(o, q[first]) : 0, t2 = (int)len > first + 1 && stop > first + 1 ? type_of(o, q[first + 1]) : 0;
    switch (op) {
        case SpvOpFAdd: case SpvOpFSub: case SpvOpFMul: case SpvOpFDiv: case SpvOpFRem: case SpvOpFMod: return chk_flt(o, T, &n, &w) && t1 == T && t2 == T; case SpvOpFNegate: return chk_flt(o, T, &n, &w) && t1 == T;
        case SpvOpIAdd: case SpvOpISub: case SpvOpIMul: case SpvOpUDiv: case SpvOpSDiv: case SpvOpUMod: case SpvOpSRem: case SpvOpBitwiseAnd: case SpvOpBitwiseOr: case SpvOpBitwiseXor: return chk_int(o, T, &n, &w) && chk_int(o, t1, &a, &b) && a == n && b == w && chk_int(o, t2, &a, &b) && a == n && b == w;
        case SpvOpNot: case SpvOpSNegate: return chk_int(o, T, &n, &w) && chk_int(o, t1, &a, &b) && a == n && b == w; case SpvOpShiftLeftLogical: case SpvOpShiftRightLogical: case SpvOpShiftRightArithmetic: return chk_int(o, T, &n, &w) && chk_int(o, t1, &a, &b) && a == n && b == w && chk_int(o, t2, &a, &b) && a == n;
        case SpvOpLogicalAnd: case SpvOpLogicalOr: case SpvOpLogicalEqual: case SpvOpLogicalNotEqual: return chk_bool(o, T, &n) && t1 == T && t2 == T; case SpvOpLogicalNot: return chk_bool(o, T, &n) && t1 == T;
        case SpvOpIEqual: case SpvOpINotEqual: case SpvOpUGreaterThan: case SpvOpUGreaterThanEqual: case SpvOpULessThan: case SpvOpULessThanEqual: case SpvOpSGreaterThan: case SpvOpSGreaterThanEqual: case SpvOpSLessThan: case SpvOpSLessThanEqual: return chk_bool(o, T, &n) && chk_int(o, t1, &a, &w) && a == n && chk_int(o, t2, &a, &b) && a == n && b == w;
        case SpvOpFOrdEqual: case SpvOpFUnordEqual: case SpvOpFOrdNotEqual: case SpvOpFUnordNotEqual: case SpvOpFOrdLessThan: case SpvOpFUnordLessThan: case SpvOpFOrdGreaterThan: case SpvOpFUnordGreaterThan: case SpvOpFOrdLessThanEqual: case SpvOpFUnordLessThanEqual: case SpvOpFOrdGreaterThanEqual: case SpvOpFUnordGreaterThanEqual: return chk_bool(o, T, &n) && chk_flt(o, t1, &a, &w) && a == n && t2 == t1;
        case SpvOpIsNan: case SpvOpIsInf: return chk_bool(o, T, &n) && chk_flt(o, t1, &a, &w) && a == n;
        case SpvOpSelect: return chk_bool(o, t1, &n) && t2 == T && type_of(o, q[5]) == T; case SpvOpCopyObject: return t1 == T;
        case SpvOpBitcast: { u32 e; a = (u32)comps(o, T, &e); if (!a) return true; b = width(o, e) * a; c = (u32)comps(o, t1, &e); return c && b == width(o, e) * c && b % 8 == 0; }
        case SpvOpConvertFToU: case SpvOpConvertFToS: return chk_int(o, T, &n, &w) && chk_flt(o, t1, &a, &b) && a == n; case SpvOpConvertSToF: case SpvOpConvertUToF: return chk_flt(o, T, &n, &w) && chk_int(o, t1, &a, &b) && a == n;
        case SpvOpUConvert: case SpvOpSConvert: return chk_int(o, T, &n, &w) && chk_int(o, t1, &a, &b) && a == n && b != w; case SpvOpFConvert: return chk_flt(o, T, &n, &w) && chk_flt(o, t1, &a, &b) && a == n && b != w;
        case SpvOpLoad: { u32 d = tdef(o, t1); return d && OPC(o, d) == SpvOpTypePointer && W(o, d)[3] == T; } case SpvOpStore: { u32 d = tdef(o, t1); return d && OPC(o, d) == SpvOpTypePointer && W(o, d)[3] == t2; }
        case SpvOpBranchConditional: return chk_bool(o, t1, &n) && n == 1; case SpvOpSwitch: return chk_int(o, t1, &n, &w) && n == 1;
        case SpvOpCompositeConstruct: { u32 e, s = 0, x; n = (u32)comps(o, T, &e); if (!n) return true; for (u32 k = 3; k < len; k++) { a = (u32)comps(o, type_of(o, q[k]), &x); if (!a || x != e) return false; s += a; } return s == n; }
        case SpvOpExtInst: { u32 fn = q[4]; if (q[3] != o->glsl || len < 6) return true; T = q[1]; for (u32 k = 5; k < len; k++) { u32 x = type_of(o, q[k]); if ((fn >= GLSLstd450Round && fn <= GLSLstd450FSign && fn != GLSLstd450SAbs) || (fn >= GLSLstd450Sin && fn <= GLSLstd450InverseSqrt) || (fn >= GLSLstd450NMin && fn <= GLSLstd450NClamp)) { if (!chk_flt(o, T, &n, &w) || x != T) return false; } else if ((fn >= GLSLstd450UMin && fn <= GLSLstd450SMax && fn != GLSLstd450FMax) || fn == GLSLstd450UClamp || fn == GLSLstd450SClamp) { if (!chk_int(o, T, &n, &w) || !chk_int(o, x, &a, &b) || a != n || b != w) return false; } } return true; }
    }
    return true;
}
static bool chk_glob(O *o, u32 at) { // kiểu và hằng: chỉ dùng thứ đã khai trước, đủ độ dài
    int op = OPC(o, at); const u32 *q = W(o, at); u32 len = LEN(o, at), from = 0, to = len, e;
#define SEEN(x) ((x) < o->bound && o->def[x] && o->def[x] < at)
    switch (op) {
        case SpvOpTypeInt: return len == 4; case SpvOpTypeFloat: return len >= 3; case SpvOpTypeVector: case SpvOpTypeMatrix: if (len != 4) return false; from = 2; to = 3; break; case SpvOpTypeArray: if (len != 4) return false; from = 2; break; case SpvOpTypeRuntimeArray: case SpvOpTypeSampledImage: if (len != 3) return false; from = 2; break;
        case SpvOpTypeStruct: case SpvOpTypeFunction: from = 2; break; case SpvOpTypePointer: if (len != 4) return false; from = 3; break; case SpvOpTypeImage: if (len < 9) return false; from = 2; to = 3; break;
        case SpvOpConstant: if (len < 4 || !SEEN(q[1]) || !comps(o, q[1], &e) || len != 3 + (width(o, e) + 31) / 32) return false; return true; case SpvOpConstantTrue: case SpvOpConstantFalse: case SpvOpConstantNull: from = 1; to = 2; break;
        case SpvOpConstantComposite: { if (len < 4 || !SEEN(q[1])) return false; u32 n = (u32)comps(o, q[1], &e); if (n && len != 3 + n) return false; for (u32 k = 3; k < len; k++) if (!SEEN(q[k]) || (n && type_of(o, q[k]) != e)) return false; return true; }
        case SpvOpVariable: if (len < 4 || !SEEN(q[1]) || OPC(o, o->def[q[1]]) != SpvOpTypePointer) return false; return len == 4 || (SEEN(q[4]) && type_of(o, q[4]) == W(o, o->def[q[1]])[3]);
        default: return true;
    }
    for (u32 k = from; k < to; k++) if (!SEEN(q[k])) return false;
    return true;
#undef SEEN
}
bool spv_check(const u32 *code, size_t words) { // false: có lệnh sai kiểu hay dùng số chưa khai
    if (!code || words < 6 || code[3] < 2 || code[3] > 1u << 22) return false;
    O s, *o = &s; memset(o, 0, sizeof *o); o->bound = o->cap = code[3]; o->p = calloc(words + 16, 4); o->pn = o->pcap = (u32)words; o->def = calloc(o->cap, 4); bool ok = o->def && o->p; if (o->p) memcpy(o->p, code, words * 4); // chép ra để có phần đệm ở cuối: lệnh cụt không đọc ra ngoài
    for (u32 at = 5; ok && at < words; at += LEN(o, at)) { if (!LEN(o, at) || LEN(o, at) > words - at) { ok = false; break; } bool rt, rid; int h = head(OPC(o, at), &rt, &rid); if (rid) { u32 id = W(o, at)[h - 1]; if (!id || id >= o->bound || o->def[id]) { ok = false; break; } o->def[id] = at; if (OPC(o, at) == SpvOpExtInstImport) o->glsl = id; } }
    bool in = false; for (u32 at = 5; ok && at < words; at += LEN(o, at)) { int op = OPC(o, at); if (op == SpvOpFunction) { in = true; continue; } if (!in || op == SpvOpVariable) ok = chk_glob(o, at);
        if (op == SpvOpSelectionMerge || op == SpvOpLoopMerge) { for (u32 k = 1; ok && k < (op == SpvOpLoopMerge ? 3u : 2u); k++) { u32 l = W(o, at)[k]; ok = LEN(o, at) >= 3 && l < o->bound && o->def[l] && OPC(o, o->def[l]) == SpvOpLabel; } }
        if (in && op != SpvOpLabel && op != SpvOpVariable && op != SpvOpFunctionEnd && op != SpvOpFunctionParameter && op != SpvOpSelectionMerge && op != SpvOpLoopMerge && op != SpvOpBranch) ok = chk_ins(o, at); }
    free(o->def); free(o->p); return ok;
}
