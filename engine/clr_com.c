// VARIANT, SAFEARRAY và IDispatch của bộ chạy .NET: đổi object qua lại, gọi trễ vào đối tượng COM (Type.InvokeMember, dynamic) và cho mã Windows gọi trễ vào đối tượng .NET.
//
// Bộ nhớ VARIANT, SAFEARRAY, BSTR luôn cấp và trả qua oleaut32 của engine. RCW, CCW và đổi kiểu tham số thường ở clr_native.c.
#include "clr.h"
#include <strings.h>

extern void cls_ready(Class *c); extern Object *clr_box_at(ClrThread *t, Class *p, const void *v); extern void cls_guid(Class *c, u8 out[16]);
enum { VT_EMPTY, VT_NULL, VT_I2, VT_I4, VT_R4, VT_R8, VT_CY, VT_DATE, VT_BSTR, VT_DISPATCH, VT_ERROR, VT_BOOL, VT_VARIANT, VT_UNKNOWN, VT_DECIMAL, VT_I1 = 16, VT_UI1, VT_UI2, VT_UI4, VT_I8, VT_UI8, VT_INT, VT_UINT, VT_RECORD = 36, VT_ARRAY = 0x2000, VT_BYREF = 0x4000 };
typedef struct { u16 vt, r[3]; union { u64 q; i32 i4; void *p; u64 rec[2]; }; } Var;
typedef struct { u32 n; i32 low; } Bound;
typedef struct { u16 dims, features; u32 size, locks, pad; u8 *data; Bound b[]; } Sa; // b[0] là chiều cuối; chiều đầu chạy nhanh nhất
_Static_assert(sizeof(Var) == 24 && offsetof(Sa, data) == 16 && offsetof(Sa, b) == 24, "VARIANT, SAFEARRAY 64 bit");
#define E_PARAMNOTFOUND 0x80020004u
#define IS "System.Runtime.InteropServices"

static u32 vt_size(u32 vt) { switch (vt) { case VT_I1: case VT_UI1: return 1; case VT_I2: case VT_UI2: case VT_BOOL: return 2; case VT_I4: case VT_UI4: case VT_R4: case VT_ERROR: case VT_INT: case VT_UINT: return 4; case VT_VARIANT: return 24; case VT_DECIMAL: return 16; case VT_R8: case VT_CY: case VT_DATE: case VT_BSTR: case VT_DISPATCH: case VT_UNKNOWN: case VT_I8: case VT_UI8: return 8; } return vt & VT_ARRAY ? 8 : 0; }
static bool is_wrap(Class *c, const char *n) { return c->im == corlib && !strcmp(c->name, n) && !strcmp(c->ns, IS); }
static u32 vt_of(Class *c) { // 0: không có kiểu tương ứng
    if (c->is_enum) { cls_layout(c); c = c->elem; }
    switch (c->et) { case ET_BOOLEAN: return VT_BOOL; case ET_CHAR: case ET_U2: return VT_UI2; case ET_I1: return VT_I1; case ET_U1: return VT_UI1; case ET_I2: return VT_I2; case ET_I4: return VT_I4; case ET_U4: return VT_UI4; case ET_I8: return VT_I8; case ET_U8: return VT_UI8; case ET_R4: return VT_R4; case ET_R8: return VT_R8; case ET_I: return VT_INT; case ET_U: return VT_UINT; }
    if (c == K.string || is_wrap(c, "BStrWrapper")) return VT_BSTR; if (c == K.decimal) return VT_DECIMAL; if (c == K.datetime) return VT_DATE; if (is_wrap(c, "CurrencyWrapper")) return VT_CY; if (is_wrap(c, "ErrorWrapper")) return VT_ERROR; if (is_wrap(c, "DispatchWrapper")) return VT_DISPATCH; if (is_wrap(c, "UnknownWrapper")) return VT_UNKNOWN;
    return 0;
}
static Class *vt_class(u32 vt) { switch (vt) { case VT_I1: return K.i1; case VT_UI1: return K.u1; case VT_I2: return K.i2; case VT_UI2: return K.u2; case VT_I4: case VT_INT: case VT_ERROR: return K.i4; case VT_UI4: case VT_UINT: return K.u4; case VT_I8: return K.i8; case VT_UI8: return K.u8_; case VT_R4: return K.r4; case VT_R8: return K.r8; case VT_BOOL: return K.boolean; case VT_BSTR: return K.string; case VT_CY: case VT_DECIMAL: return K.decimal; case VT_DATE: return K.datetime; case VT_VARIANT: case VT_UNKNOWN: case VT_DISPATCH: return K.object; } return NULL; }
static u64 bstr(ClrThread *t, String *s) { return s ? WIN("oleaut32", SysAllocStringLen, (u64)s->ch, (u64)s->len) : 0; }
static String *str_bstr(ClrThread *t, u64 p) { return p ? str_u16(t, (u16 *)p, (i32)(*(u32 *)(p - 4) / 2)) : NULL; }
Class *disp_class(void) { static Class *c; if (!c) c = cls_get("Mono.Interop", "IDispatch"); return c; }
static u64 cur_out(ClrThread *t, const void *dec) { u64 r = 0; clr_invoke(t, cls_method(K.decimal, "ToOACurrency", 1), dec, &r); return r; }

// một giá trị .NET (m: chỗ cất kiểu c) thành ô kiểu vt
static bool elem_out(ClrThread *t, u32 vt, Class *c, const u8 *m, u8 *n) {
    Object *o = NULL; if (c->st == S_REF) { o = *(Object *const *)m; if (vt == VT_VARIANT) { var_out(t, o, n); return true; } if (!o) { memset(n, 0, vt_size(vt)); return true; } c = o->cls; if (c->is_vt) m = (const u8 *)(o + 1); }
    const u32 z = vt_size(vt), have = vt_of(c);
    if (o && !c->is_vt && have && c != K.string) { m = (u8 *)o + fld_off(c, have == VT_ERROR ? "m_ErrorCode" : "m_WrappedObject"); } // CurrencyWrapper...
    switch (vt) {
    case VT_VARIANT: { Object *b = clr_box_at(t, c, m); var_out(t, b, n); return true; }
    case VT_BOOL: if (have != VT_BOOL) return false; *(i16 *)n = *m ? -1 : 0; return true;
    case VT_BSTR: if (have != VT_BSTR) return false; *(u64 *)n = bstr(t, c == K.string ? (String *)o : *(String *const *)m); return true;
    case VT_DATE: { if (c != K.datetime) return false; static Method *f; if (!f) f = cls_method(K.datetime, "ToOADate", 0); double d = 0; clr_invoke(t, f, (u64[]){ (u64)m }, &d); memcpy(n, &d, 8); return true; }
    case VT_CY: if (have != VT_CY && c != K.decimal) return false; *(u64 *)n = cur_out(t, m); return true;
    case VT_DECIMAL: if (c != K.decimal) return false; memcpy(n, m, 16); return true; // Decimal của .NET và DECIMAL cùng bố cục
    case VT_UNKNOWN: case VT_DISPATCH: if (c->is_vt || c == K.string) return false; if (have == VT_DISPATCH || have == VT_UNKNOWN) { o = *(Object *const *)m; if (!o) { *(u64 *)n = 0; return true; } } *(u64 *)n = com_out(t, o, vt == VT_DISPATCH ? disp_class() : K.object, 0); return true;
    }
    if (vt & VT_ARRAY) { if (c->kind != K_SZARRAY && c->kind != K_MDARRAY) return false; *(u64 *)n = sa_from(t, (Array *)o, vt & 0xfff); return true; }
    if (!z || !have || (have == VT_ERROR ? vt != VT_ERROR && vt != VT_I4 && vt != VT_INT : !c->is_vt)) return false;
    if (vt_size(have) == z && (have == VT_R4 || have == VT_R8) == (vt == VT_R4 || vt == VT_R8)) { memcpy(n, m, z); return true; } return false;
}
static bool elem_in(ClrThread *t, u32 vt, const u8 *n, Class *c, u8 *m) { // ngược lại
    if (c->st == S_REF && c != K.string && !(vt & VT_ARRAY)) {
        Object *o = NULL; if (vt == VT_VARIANT) o = var_in(t, n); else if (vt == VT_UNKNOWN || vt == VT_DISPATCH) o = com_in(t, *(const u64 *)n); else { Class *e = vt_class(vt); if (!e) return false; if (e == K.string) o = (Object *)str_bstr(t, *(const u64 *)n); else { cls_ready(e); u64 b[2] = { 0 }; if (!elem_in(t, vt, n, e, (u8 *)b)) return false; o = obj_box(t, e, b); } }
        if (o && c != K.object && !cls_isinst(o->cls, c) && !(cls_is_com(o->cls) && com_has(t, o, c))) return false; *(Object **)m = o; return true; }
    switch (vt) {
    case VT_BOOL: if (c->et != ET_BOOLEAN) return false; *m = *(const i16 *)n != 0; return true;
    case VT_BSTR: { if (c != K.string) return false; String *s = str_bstr(t, *(const u64 *)n); *(String **)m = s; return true; }
    case VT_DATE: { if (c != K.datetime) return false; u64 r = 0; clr_invoke(t, cls_method(K.datetime, "FromOADate", 1), (const u64 *)n, &r); *(u64 *)m = r; return true; }
    case VT_CY: { if (c != K.decimal) return false; u64 r[2] = { 0 }; clr_invoke(t, cls_method(K.decimal, "FromOACurrency", 1), (const u64 *)n, r); memcpy(m, r, 16); return true; }
    case VT_DECIMAL: if (c != K.decimal) return false; memcpy(m, n, 16); *(u16 *)m = 0; return true; // hai byte đầu có thể là vt của VARIANT
    case VT_VARIANT: { Object *o = var_in(t, n); if (c == K.string && o && o->cls != K.string) return false; if (c->st == S_REF) { *(Object **)m = o; return true; } if (!o || o->cls != c) return false; memcpy(m, o + 1, c->vsize); return true; }
    }
    if (vt & VT_ARRAY) { Array *x = sa_to(t, *(const u64 *)n, c, vt & 0xfff); *(Array **)m = x; return true; }
    const u32 z = vt_size(vt); if (!z || !c->is_vt || !vt_of(c) || vt_size(vt_of(c)) != z || c == K.datetime) return false; memcpy(m, n, z); return true;
}

// ---- SAFEARRAY ----
_Noreturn static void sa_bad(ClrThread *t) { clr_throw_new(t, IS, "SafeArrayTypeMismatchException", "Specified array was not of the expected type."); }
u32 sa_vt(Class *e) { // kiểu phần tử mặc định của mảng .NET
    if (e == K.object || is_wrap(e, "VariantWrapper")) return VT_VARIANT; if (e->et == ET_I) return VT_I8; if (e->et == ET_U) return VT_UI8; const u32 v = vt_of(e); if (v) return v;
    if (e->is_vt) clr_unsupported("SAFEARRAY của struct %s (VT_RECORD)", e->name); if (e->kind == K_SZARRAY || e->kind == K_MDARRAY) return VT_VARIANT; return e->is_iface && itf_base(e) != 3 ? VT_DISPATCH : VT_UNKNOWN;
}
static u8 *sa_elem(const Sa *s, u32 rank, const u32 *ix) { u64 at = 0, step = 1; for (u32 i = 0; i < rank; i++) { at += ix[i] * step; step *= s->b[rank - 1 - i].n; } return s->data + at * s->size; }
static bool next_ix(u32 *ix, const u32 *len, u32 rank) { for (u32 i = rank; i--;) { if (++ix[i] < len[i]) return true; ix[i] = 0; } return false; } // thứ tự của mảng .NET: chiều cuối chạy nhanh nhất
u64 sa_from(ClrThread *t, Array *a, u32 vt) { // SAFEARRAY mới; vt 0: theo kiểu của mảng
    if (!a) return 0; if (PTR32) clr_unsupported("SAFEARRAY ở chương trình .NET 32 bit"); Array *volatile keep = a; Class *e = a->o.cls->elem; cls_layout(e); if (!vt) vt = sa_vt(e); const u32 rank = a->bounds ? a->o.cls->rank : 1; Bound b[32]; u32 len[32], ix[32] = { 0 };
    for (u32 i = 0; i < rank; i++) { len[i] = b[i].n = (u32)(a->bounds ? a->bounds[i] : a->len); b[i].low = a->bounds ? a->bounds[rank + i] : 0; }
    Sa *s = (Sa *)WIN("oleaut32", SafeArrayCreate, vt, rank, (u64)b); if (!s) { if (!vt_size(vt)) sa_bad(t); clr_throw_new(t, "System", "OutOfMemoryException", NULL); }
    const u32 z = vt_size(vt); if (a->len && rank == 1 && e->is_vt && e->vsize == z && vt_of(e) && vt != VT_BOOL && vt != VT_DATE && vt != VT_CY && (vt_of(e) == VT_R4 || vt_of(e) == VT_R8) == (vt == VT_R4 || vt == VT_R8)) { memcpy(s->data, a->data, (u64)a->len * z); return (u64)s; }
    if (a->len) { u64 k = 0; do if (!elem_out(t, vt, e, keep->data + k++ * e->vsize, sa_elem(s, rank, ix))) { WIN("oleaut32", SafeArrayDestroy, (u64)s); sa_bad(t); } while (next_ix(ix, len, rank)); } return (u64)s;
}
static u32 sa_type(ClrThread *t, const Sa *s, u32 vt) { u16 v = 0; WIN("oleaut32", SafeArrayGetVartype, (u64)s, (u64)&v); return v ? v : vt; }
static void sa_read(ClrThread *t, const Sa *s, Array *volatile a, u32 vt) {
    Class *e = a->o.cls->elem; const u32 rank = s->dims; u32 len[32], ix[32] = { 0 }; u64 k = 0; for (u32 i = 0; i < rank; i++) len[i] = s->b[rank - 1 - i].n; if (!a->len) return;
    if (rank == 1 && e->is_vt && e->vsize == s->size && vt_of(e) && vt != VT_BOOL && vt != VT_DATE && vt != VT_CY && vt != VT_DECIMAL && (vt_of(e) == VT_R4 || vt_of(e) == VT_R8) == (vt == VT_R4 || vt == VT_R8)) { memcpy(a->data, s->data, (u64)a->len * s->size); return; }
    do if (!elem_in(t, vt, sa_elem(s, rank, ix), e, a->data + k++ * e->vsize)) sa_bad(t); while (next_ix(ix, len, rank));
}
Array *sa_to(ClrThread *t, u64 p, Class *want, u32 vt) { // want: lớp mảng cần có, NULL hay object: theo SAFEARRAY. Không nhận quyền giữ p
    const Sa *s = (const Sa *)p; if (!s) return NULL; if (PTR32) clr_unsupported("SAFEARRAY ở chương trình .NET 32 bit"); vt = sa_type(t, s, vt); if (s->dims > 32 || !s->dims) sa_bad(t); if (vt == VT_RECORD) clr_unsupported("SAFEARRAY của VT_RECORD"); const bool typed = want && (want->kind == K_SZARRAY || want->kind == K_MDARRAY);
    Class *e = typed ? want->elem : vt_class(vt); if (!e) sa_bad(t); const u32 rank = s->dims; i32 len[32], lo[32]; bool zero = true; i64 total = 1; for (u32 i = 0; i < rank; i++) { const Bound *b = &s->b[rank - 1 - i]; len[i] = (i32)b->n; lo[i] = b->low; total *= b->n; if (b->low) zero = false; }
    if (typed && (want->kind == K_SZARRAY ? 1 : want->rank) != rank) clr_throw_new(t, IS, "SafeArrayRankMismatchException", "Mismatch has occurred between the runtime rank of the array and the rank recorded in metadata."); cls_ready(e);
    Array *volatile a; if (rank == 1 && (typed ? want->kind == K_SZARRAY : zero)) a = arr_new(t, cls_array(e), total); else { Class *c = cls_mdarray(e, (int)rank); cls_ready(c); a = arr_new_md(t, c, len, lo); } sa_read(t, s, a, vt); return a;
}
void sa_back(ClrThread *t, u64 p, Array *a0, u32 vt) { // [Out] mảng truyền theo giá trị: chép về chỗ cũ, phần nào còn nằm trong cả hai
    const Sa *s = (const Sa *)p; Array *volatile a = a0; if (!s || !a || !a->len) return; vt = sa_type(t, s, vt); Class *e = a->o.cls->elem; const u32 rank = a->bounds ? a->o.cls->rank : 1; if (s->dims != rank) sa_bad(t); u32 len[32], ix[32] = { 0 }, sx[32]; u64 k = 0; for (u32 i = 0; i < rank; i++) len[i] = (u32)(a->bounds ? a->bounds[i] : a->len);
    do { bool in = true; for (u32 i = 0; i < rank; i++) { const Bound *b = &s->b[rank - 1 - i]; const i64 at = (i64)ix[i] + (a->bounds ? a->bounds[rank + i] : 0) - b->low; if (at < 0 || at >= b->n) in = false; else sx[i] = (u32)at; } if (in && !elem_in(t, vt, sa_elem(s, rank, sx), e, a->data + k * e->vsize)) sa_bad(t); k++; } while (next_ix(ix, len, rank));
}
void sa_free(ClrThread *t, u64 p) { if (p) WIN("oleaut32", SafeArrayDestroy, p); }

// ---- VARIANT ----
// Chương trình 32 bit: VARIANT 16 byte, con trỏ 4 byte nằm ở nửa thấp của ô 8 byte. SAFEARRAY và IDispatch gọi trễ chưa có ở bố cục đó.
static void var_out64(ClrThread *t, Object *o, u8 *n); static Object *var_in64(ClrThread *t, const u8 *n);
void var_out(ClrThread *t, Object *o, u8 *n) { if (!PTR32) { var_out64(t, o, n); return; } u64 v[3]; var_out64(t, o, (u8 *)v); memcpy(n, v, 16); }
Object *var_in(ClrThread *t, const u8 *n) {
    if (!PTR32) return var_in64(t, n); u64 v[3] = { 0 }; memcpy(v, n, 16); const u32 vt = *(u16 *)v, b = vt & 0xfff; const bool p = vt == VT_BSTR || vt == VT_UNKNOWN || vt == VT_DISPATCH || vt & (VT_ARRAY | VT_BYREF);
    if (vt & VT_BYREF && (b == VT_BSTR || b == VT_UNKNOWN || b == VT_DISPATCH || vt & VT_ARRAY)) clr_unsupported("VARIANT kiểu %#x ở chương trình .NET 32 bit", vt); if (p) v[1] = (u32)v[1]; return var_in64(t, (u8 *)v);
}
static void var_out64(ClrThread *t, Object *o, u8 *n) {
    Var *v = (Var *)n; memset(v, 0, sizeof *v); if (!o) return; Object *volatile keep = o; Class *c = o->cls; u32 vt = vt_of(c); u8 *const val = (u8 *)&v->q;
    if (c == K.dbnull) { v->vt = VT_NULL; return; } if (c == K.missing) { v->vt = VT_ERROR; v->i4 = (i32)E_PARAMNOTFOUND; return; }
    if (c->kind == K_SZARRAY || c->kind == K_MDARRAY) { vt = sa_vt(c->elem); v->q = sa_from(t, (Array *)o, vt); v->vt = (u16)(vt | VT_ARRAY); return; }
    if (vt == VT_DECIMAL) { memcpy(n, o + 1, 16); v->vt = VT_DECIMAL; return; }
    if (vt == VT_INT) { const i64 x = *(i64 *)(o + 1); if (x != (i32)x) clr_throw_new(t, "System", "OverflowException", NULL); v->vt = VT_INT; v->i4 = (i32)x; return; } if (vt == VT_UINT) { const u64 x = *(u64 *)(o + 1); if (x >> 32) clr_throw_new(t, "System", "OverflowException", NULL); v->vt = VT_UINT; v->q = x; return; }
    if (is_wrap(c, "VariantWrapper")) clr_unsupported("VariantWrapper trong VARIANT"); if (vt) { if (!elem_out(t, vt, K.object, (u8 *)&keep, val)) clr_unsupported("%s trong VARIANT", c->name); v->vt = (u16)vt; return; }
    if (c->is_vt) clr_unsupported("struct %s trong VARIANT (VT_RECORD)", c->name);
    if (cls_is_com(c) ? com_has(t, o, disp_class()) : disp_ok(o)) { v->q = com_out(t, o, disp_class(), 0); v->vt = VT_DISPATCH; } else { v->q = com_out(t, o, K.object, 0); v->vt = VT_UNKNOWN; }
}
static Object *var_in64(ClrThread *t, const u8 *n) {
    const Var *v = (const Var *)n; const u32 vt = v->vt; if (vt == VT_EMPTY) return NULL; if (vt == VT_NULL) { cls_ready(K.dbnull); return *(Object **)static_addr(t, cls_field(K.dbnull, "Value")); }
    if (vt & VT_BYREF) { if (!v->q) return NULL; const u32 b = vt & ~(u32)VT_BYREF; if (b == VT_VARIANT) return var_in(t, v->p); if (b & VT_ARRAY) return (Object *)sa_to(t, *(u64 *)v->p, NULL, b & 0xfff); Object *o = NULL; if (!elem_in(t, b, v->p, K.object, (u8 *)&o)) clr_unsupported("VARIANT kiểu %#x", vt); return o; }
    if (vt & VT_ARRAY) return (Object *)sa_to(t, v->q, NULL, vt & 0xfff); if (vt == VT_ERROR && (u32)v->i4 == E_PARAMNOTFOUND) { cls_ready(K.missing); return *(Object **)static_addr(t, cls_field(K.missing, "Value")); }
    Object *o = NULL; if (!elem_in(t, vt, vt == VT_DECIMAL ? n : (const u8 *)&v->q, K.object, (u8 *)&o)) clr_unsupported("VARIANT kiểu %#x", vt); return o;
}
static void var_clear(ClrThread *t, Var *v) { WIN("oleaut32", VariantClear, (u64)v); }
static void var_store(ClrThread *t, Var *v, Object *volatile o) { // ghi ra tham số VT_BYREF mà bên gọi đưa
    const u32 vt = v->vt & ~(u32)VT_BYREF; if (vt == VT_VARIANT) { var_clear(t, v->p); var_out(t, o, v->p); return; }
    Var x; var_out(t, o, (u8 *)&x); if (x.vt != vt && WIN("oleaut32", VariantChangeType, (u64)&x, (u64)&x, 0, vt) >> 31 & 1) { var_clear(t, &x); return; }
    if (vt == VT_DECIMAL) { memcpy(v->p, &x, 16); *(u16 *)v->p = 0; return; } Var old = { .vt = (u16)vt }; if (vt == VT_BSTR || vt == VT_UNKNOWN || vt == VT_DISPATCH || vt & VT_ARRAY) { old.q = *(u64 *)v->p; var_clear(t, &old); } memcpy(v->p, &x.q, vt_size(vt));
}
IC(vr_out) { u8 *p = A(u8 *, 1); if (!p) throw_argnull(t, "pDstNativeVariant"); Object *o = A(Object *, 0); if (o && o->cls->kind == K_INST) throw_argp(t, "obj", "The object must not be a generic instance."); var_out(t, o, p); }
IC(vr_in) { u8 *p = A(u8 *, 0); if (!p) throw_argnull(t, "pSrcNativeVariant"); RET(Object *, var_in(t, p)); }
IC(vr_safrom) { Array *a1 = A(Array *, 0); i32 *vt = A(i32 *, 1); *vt = (i32)sa_vt(a1->o.cls->elem); RET(u64, sa_from(t, a1, (u32)*vt)); } IC(vr_sato) { RET(Array *, sa_to(t, A(u64, 0), NULL, A(u32, 1) & 0xfff)); } IC(vr_safree) { sa_free(t, A(u64, 0)); }

// ---- gọi trễ vào đối tượng COM ----
static Object *msg_exc(ClrThread *t, u32 hr, String *msg) {
    static const struct { u32 hr; const char *m, *n; } tab[] = { { 0x80020003, "Member not found.", "DISP_E_MEMBERNOTFOUND" }, { 0x80020004, "Parameter not found.", "DISP_E_PARAMNOTFOUND" }, { 0x80020005, "Type mismatch.", "DISP_E_TYPEMISMATCH" }, { 0x80020006, "Unknown name.", "DISP_E_UNKNOWNNAME" }, { 0x80020007, "No named arguments.", "DISP_E_NONAMEDARGS" }, { 0x80020008, "Bad variable type.", "DISP_E_BADVARTYPE" }, { 0x80020009, "Exception occurred.", "DISP_E_EXCEPTION" }, { 0x8002000a, "Out of present range.", "DISP_E_OVERFLOW" }, { 0x8002000b, "Invalid index.", "DISP_E_BADINDEX" }, { 0x8002000e, "Invalid number of parameters.", "DISP_E_BADPARAMCOUNT" }, { 0x8002000f, "Parameter not optional.", "DISP_E_PARAMNOTOPTIONAL" } };
    Class *c = cls_get(IS, "COMException"); String *volatile s = msg; if (!s) for (size_t i = 0; i < sizeof tab / sizeof *tab; i++) if (tab[i].hr == hr) { char b[200]; snprintf(b, sizeof b, "%s (Exception from HRESULT: 0x%08X (%s))", tab[i].m, hr, tab[i].n); s = str_utf8(t, b); }
    if (!msg) { if (!s) { Object *x = NULL; clr_invoke(t, cls_method(cls_get(IS, "Marshal"), "GetExceptionForHR", 1), (u64[]){ hr }, &x); if (x && x->cls != c) return x; char b[80]; snprintf(b, sizeof b, "Exception from HRESULT: 0x%08X", hr); s = str_utf8(t, b); } }
    else { Object *x = NULL; clr_invoke(t, cls_method(cls_get(IS, "Marshal"), "GetExceptionForHR", 1), (u64[]){ hr }, &x); if (x && x->cls != c) { FLD(x, K.x_msg, String *) = msg; FLD(x, K.x_hr, u32) = hr; return x; } } // mã lỗi có lớp riêng như 80131509: lớp đó, lời của EXCEPINFO
    cls_ready(c); cls_members(c); Object *volatile o = obj_new(t, c); for (u32 i = 0; i < c->nmethods; i++) { Method *m = &c->methods[i]; mth_sig(m); if (!strcmp(m->name, ".ctor") && m->nparams == 2 && m->params[0] == K.string && m->params[1] == K.i4) { clr_invoke(t, m, (u64[]){ (u64)o, (u64)s, hr }, NULL); return o; } } die("clr: COMException");
}
typedef struct { u16 code, r; u64 source, desc, help; u32 ctx; u64 pv, deferred; u32 scode; } Exc; _Static_assert(sizeof(Exc) == 64, "EXCEPINFO");
typedef struct { Var *v; i32 *named; u32 n, nn; } Params;
enum { BF_INVOKE = 0x100, BF_GETPROP = 0x1000, BF_SETPROP = 0x2000, BF_PUT = 0x4000, BF_PUTREF = 0x8000, BF_NOWRAP = 0x02000000 };
static Object *com_late(ClrThread *t, Object *volatile o, String *name, u32 bf, Array *volatile args, Array *mods, Array *names) {
    if (PTR32) clr_unsupported("gọi trễ qua IDispatch ở chương trình .NET 32 bit");
    const u64 p = rcw_itf(t, o, disp_class()); if (!p) clr_throw_new(t, "System", "NotSupportedException", "The COM object does not support IDispatch, which late bound access requires."); static const u8 none[16];
    if (!(bf & (BF_INVOKE | BF_GETPROP | BF_SETPROP | BF_PUT | BF_PUTREF))) throw_argp(t, "bindingFlags", "Must specify property Set or Get or method call for a COM Object.");
    if (bf & (BF_INVOKE | BF_GETPROP) && bf & (BF_SETPROP | BF_PUT | BF_PUTREF)) throw_argp(t, "bindingFlags", bf & BF_INVOKE ? "Cannot specify Set property and Invoke a method." : "Cannot specify both Get and Set on a property.");
    const u32 n = args ? (u32)args->len : 0, nn = names ? (u32)names->len : 0; if (n > 255 || nn > 60 || nn > n) throw_argp(t, "namedParams", "Named parameter array cannot be bigger than argument array.");
    i32 id = 0, ids[64] = { 0 }; char *nm = str_c(name); int at = 0;
    if (nm[0] && !(sscanf(nm, "[DISPID=%d]%n", &id, &at) == 1 && at && !nm[at])) { u64 v[64] = { (u64)name->ch }; for (u32 i = 0; i < nn; i++) v[1 + i] = (u64)ARR(names, String *)[i]->ch; const u32 hr = (u32)vcall(t, p, 5, 5, (u64[]){ (u64)none, (u64)v, 1 + nn, 0x400, (u64)ids }); if ((i32)hr < 0) { free(nm); if (hr == 0x80020006 && bf & BF_NOWRAP) { Image *im = image_by_name("Microsoft.CSharp", NULL); Class *c = im ? image_find(im, "Microsoft.CSharp.RuntimeBinder", "RuntimeBinderException") : NULL; if (c) { char *q = str_c(name); char b[600]; snprintf(b, sizeof b, "'System.__ComObject' does not contain a definition for '%s'", q); free(q); cls_ready(c); Object *volatile x = obj_new(t, c); String *s = str_utf8(t, b); clr_invoke(t, cls_method(c, ".ctor", 1), (u64[]){ (u64)x, (u64)s }, NULL); clr_throw(t, x); } } clr_throw(t, msg_exc(t, hr, NULL)); } id = ids[0]; } else if (nn) { free(nm); clr_unsupported("tham số có tên cùng [DISPID=n]"); }
    free(nm); const bool put = bf & (BF_SETPROP | BF_PUT | BF_PUTREF); u16 fl = (u16)((bf & BF_INVOKE ? 1 : 0) | (bf & BF_GETPROP ? 2 : 0) | (bf & BF_PUT ? 4 : 0) | (bf & BF_PUTREF ? 8 : 0) | (bf & BF_SETPROP ? 4 : 0));
    // rgvarg xếp ngược: đối số có tên đứng trước (.NET: names[i] ứng với args[i]), rồi đối số vị trí từ cuối về đầu. Giá trị của phép gán là đối số có tên DISPID_PROPERTYPUT, luôn ở ô 0
    Var v[256], cell[256]; i32 nid[64]; u32 map[256], k = 0, c = 0; if (put) { if (!n) clr_throw(t, msg_exc(t, 0x8002000e, NULL)); nid[c++] = -3; map[k++] = n - 1; } for (u32 i = 0; i < nn && !(put && i == n - 1); i++) { nid[c++] = ids[1 + i]; map[k++] = i; } for (u32 i = n - (put ? 1 : 0); i-- > nn;) map[k++] = i;
    Array *isref = NULL; if (mods && mods->len) { Class *mc = mods->o.cls->elem; cls_layout(mc); isref = *(Array **)(mods->data + cls_field(mc, "_byRef")->offset); }
    for (u32 i = 0; i < k; i++) { Object *x = ARR(args, Object *)[map[i]]; const bool ref = isref && map[i] < (u32)isref->len && isref->data[map[i]]; var_out(t, x, (u8 *)(ref ? &cell[i] : &v[i])); if (ref) v[i] = (Var){ .vt = VT_VARIANT | VT_BYREF, .p = &cell[i] }; else if (put && !i && v[i].vt == VT_DISPATCH && bf & BF_SETPROP) fl |= 8; }
    Params dp = { v, c ? nid : NULL, k, c }; Exc ex = { 0 }; Var res = { 0 }; u32 bad = 0; const u32 hr = (u32)vcall(t, p, 6, 8, (u64[]){ (u64)(u32)id, (u64)none, 0x400, fl, (u64)&dp, put ? 0 : (u64)&res, (u64)&ex, (u64)&bad });
    for (u32 i = 0; i < k; i++) if (v[i].vt == (VT_VARIANT | VT_BYREF)) { if ((i32)hr >= 0) { Object *x = var_in(t, (u8 *)&cell[i]); ARR(args, Object *)[map[i]] = x; } var_clear(t, &cell[i]); } else var_clear(t, &v[i]);
    if (clr_trace) fprintf(stderr, "vigil-clr: IDispatch.Invoke %d cờ %#x, %u đối số: %08x\n", id, fl, k, hr);
    if ((i32)hr >= 0) { Object *volatile r = var_in(t, (u8 *)&res); var_clear(t, &res); return r; } if (hr != 0x80020009) clr_throw(t, msg_exc(t, hr, NULL));
    if (ex.deferred) call_native(t, ex.deferred, 1, (u64[]){ (u64)&ex }, false); String *volatile ms = str_bstr(t, ex.desc), *volatile src = str_bstr(t, ex.source); const u64 bs[3] = { ex.source, ex.desc, ex.help }; for (int i = 0; i < 3; i++) if (bs[i]) WIN("oleaut32", SysFreeString, bs[i]);
    Object *volatile e = msg_exc(t, ex.scode ? ex.scode : ex.code ? 0x80040200u + ex.code : hr, ms); if (src) { Method *q = cls_method_up(e->cls, "set_Source", 1); if (q) clr_invoke(t, vt_find(e->cls, q), (u64[]){ (u64)e, (u64)src }, NULL); } if (bf & BF_NOWRAP) clr_throw(t, e);
    Class *tc = cls_get("System.Reflection", "TargetInvocationException"); cls_ready(tc); Object *volatile w = obj_new(t, tc); cls_members(tc); for (u32 i = 0; i < tc->nmethods; i++) { Method *m = &tc->methods[i]; mth_sig(m); if (!strcmp(m->name, ".ctor") && m->nparams == 1 && m->params[0] == K.exception) clr_invoke(t, m, (u64[]){ (u64)w, (u64)e }, NULL); } clr_throw(t, w);
}

// ---- móc vào đầu vài phương thức của thư viện: thư viện của Mono bỏ phần COM của Type.InvokeMember và của dynamic ----
static bool hk_invoke(ClrThread *t, u8 *a, void *r) { // (this, name, flags, binder, target, args, modifiers, culture, namedParameters)
    Object *o = A(Object *, 4); if (!o || !cls_is_com(o->cls) || A(u32, 2) & 0x200) return false; if (!A(String *, 1)) throw_argnull(t, "name"); RET(Object *, com_late(t, o, A(String *, 1), A(u32, 2), A(Array *, 5), A(Array *, 6), A(Array *, 8))); return true;
}
static Method *sig_m(Class *c, const char *want) { char b[1024]; cls_members(c); for (u32 i = 0; i < c->nmethods; i++) { mth_signame(&c->methods[i], b, sizeof b); const char *q = strstr(b, "::"); if (q && !strcmp(q + 2, want)) return &c->methods[i]; } die("clr: %s không có %s", c->name, want); }
static u64 call(ClrThread *t, Method *m, const u64 *v) { u64 r[2] = { 0 }; if (m->hasthis && m->flags & M_VIRTUAL) m = vt_find(((Object *)v[0])->cls, m); clr_invoke(t, m, v, r); return r[0]; }
#define CALL(m, ...) call(t, m, (u64[]){ __VA_ARGS__ })
#define XE "System.Linq.Expressions."
#define DYN "System.Dynamic."
typedef struct { Class *expr, *dmo, *br, *name, *aexpr; Method *val, *has, *ex, *restr, *call, *konst, *konst2, *conv, *newarr, *merge, *type, *mk, *block, *im; } Dlr;
static Dlr *dlr(Object *target) {
    static Dlr *D; if (D) return D; Dlr *d = perm(sizeof *d); Class *c = target->cls; while (strcmp(c->name, "DynamicMetaObject")) c = c->parent; Image *im = c->im; d->dmo = c; d->expr = image_find(im, "System.Linq.Expressions", "Expression"); d->br = image_find(im, "System.Dynamic", "BindingRestrictions"); d->aexpr = cls_array(d->expr); cls_ready(d->aexpr);
    d->val = cls_method(c, "get_Value", 0); d->has = cls_method(c, "get_HasValue", 0); d->ex = cls_method(c, "get_Expression", 0); d->restr = cls_method(c, "get_Restrictions", 0); d->mk = sig_m(c, ".ctor(" XE "Expression," DYN "BindingRestrictions)");
    d->call = sig_m(d->expr, "Call(" XE "Expression,System.Reflection.MethodInfo," XE "Expression[])"); d->konst = sig_m(d->expr, "Constant(System.Object)"); d->konst2 = sig_m(d->expr, "Constant(System.Object,System.Type)"); d->conv = sig_m(d->expr, "Convert(" XE "Expression,System.Type)"); d->newarr = sig_m(d->expr, "NewArrayInit(System.Type," XE "Expression[])"); d->block = sig_m(d->expr, "Block(" XE "Expression," XE "Expression)");
    d->merge = cls_method(d->br, "Merge", 1); d->type = cls_method(d->br, "GetTypeRestriction", 2); cls_vtable(K.rtype); d->im = cls_method(K.type, "InvokeMember", 8); return D = d;
}
static Object *dy_value(ClrThread *t, Object *target) { Dlr *d = dlr(target); if (!(CALL(d->has, (u64)target) & 0xff)) return NULL; Object *o = (Object *)CALL(d->val, (u64)target); return o && cls_is_com(o->cls) ? o : NULL; }
static Object *dy_bind(ClrThread *t, Object *volatile target, String *volatile name, u32 bf, Array *volatile args, Object *volatile extra, Object *binder) { // DynamicMetaObject gọi typeof(__ComObject).InvokeMember(name, ...)
    Dlr *const d = dlr(target); Object *volatile obj = type_object(t, K.object), *volatile com = (Object *)CALL(d->val, (u64)target); const u32 n = args ? (u32)args->len : 0, nx = n + (extra != NULL); if (n && !strcmp(args->o.cls->elem->name, "Expression")) die("clr: dynamic");
    Object *volatile restr = (Object *)CALL(d->restr, (u64)target), *volatile te = (Object *)CALL(d->ex, (u64)target); { Object *ty = type_object(t, com->cls); Object *q = (Object *)CALL(d->type, (u64)te, (u64)ty); restr = (Object *)CALL(d->merge, (u64)restr, (u64)q); }
    u32 nn = 0; Array *volatile names = NULL; if (binder) { Method *ci = cls_method_up(binder->cls, "get_CallInfo", 0); if (ci) { Object *volatile info = (Object *)CALL(ci, (u64)binder); Object *volatile l = (Object *)CALL(cls_method(info->cls, "get_ArgumentNames", 0), (u64)info); u64 cnt = CALL(cls_method_up(l->cls, "get_Count", 0), (u64)l) & 0xffffffff; nn = (u32)cnt; if (nn) { names = arr_new(t, K.a_string, nn); for (u32 i = 0; i < nn; i++) { Object *s = (Object *)CALL(cls_method_up(l->cls, "get_Item", 1), (u64)l, i); ARR(names, Object *)[i] = s; } } } }
    Array *volatile av = arr_new(t, d->aexpr, nx); Object *volatile val = NULL;
    for (u32 i = 0; i < nx; i++) { Object *volatile q = i < n ? ARR(args, Object *)[i] : extra; Object *volatile e = (Object *)CALL(d->ex, (u64)q); if (!strcmp(e->cls->name, "ByRefParameterExpression")) clr_unsupported("tham số ref/out khi gọi đối tượng COM qua dynamic"); Object *rs = (Object *)CALL(d->restr, (u64)q); restr = (Object *)CALL(d->merge, (u64)restr, (u64)rs); e = (Object *)CALL(d->conv, (u64)e, (u64)obj, 0); if (i >= n) val = e; ARR(av, Object *)[i >= n ? i : i < n - nn ? i + nn : i - (n - nn)] = e; } // InvokeMember để đối số có tên ở đầu
    Array *volatile p8 = arr_new(t, d->aexpr, 8); Object *q; Class *const bfc = cls_get("System.Reflection", "BindingFlags"); cls_ready(bfc); Object *volatile box;
#define PUT(i, x) (q = (Object *)(x), ARR(p8, Object *)[i] = q)
    PUT(0, CALL(d->konst, (u64)name)); box = obj_box(t, bfc, &bf); PUT(1, CALL(d->konst, (u64)box)); static const char *const nt[] = { "Binder", "ParameterModifier", "CultureInfo" }; { Object *ty = type_object(t, cls_get("System.Reflection", nt[0])); PUT(2, CALL(d->konst2, 0, (u64)ty)); } PUT(3, CALL(d->conv, (u64)te, (u64)obj, 0)); PUT(4, CALL(d->newarr, (u64)obj, (u64)av));
    { Object *ty = type_object(t, cls_array(cls_get("System.Reflection", nt[1]))); PUT(5, CALL(d->konst2, 0, (u64)ty)); } { Object *ty = type_object(t, cls_get("System.Globalization", nt[2])); PUT(6, CALL(d->konst2, 0, (u64)ty)); } { Object *ty = type_object(t, K.a_string); PUT(7, CALL(d->konst2, (u64)names, (u64)ty)); }
    Object *volatile self_, *volatile mi; { Object *ty = type_object(t, com->cls), *tt = type_object(t, K.type); self_ = (Object *)CALL(d->konst2, (u64)ty, (u64)tt); } mi = method_object(t, d->im, NULL); Object *volatile e = (Object *)CALL(d->call, (u64)self_, (u64)mi, (u64)p8);
    if (val) e = (Object *)CALL(d->block, (u64)e, (u64)val); cls_ready(d->dmo); Object *volatile res = obj_new(t, d->dmo); CALL(d->mk, (u64)res, (u64)e, (u64)restr); return res;
}
static String *binder_name(ClrThread *t, Object *b) { return (String *)CALL(cls_method_up(b->cls, "get_Name", 0), (u64)b); }
static bool hk_member(ClrThread *t, u8 *a, void *r) { Object *g = A(Object *, 1); if (!g || !dy_value(t, g)) return false; String *n = binder_name(t, A(Object *, 0)); RET(Object *, dy_bind(t, g, n, BF_INVOKE | BF_GETPROP | BF_NOWRAP, A(Array *, 2), NULL, A(Object *, 0))); return true; }
static bool hk_get(ClrThread *t, u8 *a, void *r) { Object *g = A(Object *, 1); if (!g || !dy_value(t, g)) return false; String *n = binder_name(t, A(Object *, 0)); RET(Object *, dy_bind(t, g, n, BF_GETPROP | BF_NOWRAP, NULL, NULL, NULL)); return true; }
static bool hk_set(ClrThread *t, u8 *a, void *r) { Object *g = A(Object *, 1); if (!g || !dy_value(t, g)) return false; String *n = binder_name(t, A(Object *, 0)); RET(Object *, dy_bind(t, g, n, BF_SETPROP | BF_NOWRAP, NULL, A(Object *, 2), NULL)); return true; }
static bool hk_index(ClrThread *t, u8 *a, void *r) { Object *g = A(Object *, 1); if (!g || !dy_value(t, g)) return false; String *n = str_utf8(t, "[DISPID=0]"); RET(Object *, dy_bind(t, g, n, BF_INVOKE | BF_GETPROP | BF_NOWRAP, A(Array *, 2), NULL, A(Object *, 0))); return true; } // cả d[i] lẫn d(i)
static bool hk_setindex(ClrThread *t, u8 *a, void *r) { Object *g = A(Object *, 1); if (!g || !dy_value(t, g)) return false; String *n = str_utf8(t, "[DISPID=0]"); RET(Object *, dy_bind(t, g, n, BF_SETPROP | BF_NOWRAP, A(Array *, 2), A(Object *, 3), A(Object *, 0))); return true; }
static bool hk_convert(ClrThread *t, u8 *a, void *r) { // sang giao diện: ép kiểu như thường, để QueryInterface trả lời
    Object *volatile g = A(Object *, 1); Object *volatile o; if (!g || !(o = dy_value(t, g))) return false; Object *volatile ty = (Object *)CALL(cls_method_up(A(Object *, 0)->cls, "get_ReturnType", 0), (u64)A(Object *, 0)); if (!type_class(ty)->is_iface) return false; Dlr *d = dlr(g);
    Object *volatile e = (Object *)CALL(d->ex, (u64)g), *volatile rs = (Object *)CALL(d->restr, (u64)g); { Object *ct = type_object(t, o->cls); Object *q = (Object *)CALL(d->type, (u64)e, (u64)ct); rs = (Object *)CALL(d->merge, (u64)rs, (u64)q); } e = (Object *)CALL(d->conv, (u64)e, (u64)ty, 0); cls_ready(d->dmo); Object *volatile res = obj_new(t, d->dmo); CALL(d->mk, (u64)res, (u64)e, (u64)rs); RET(Object *, res); return true;
}
ClrHook com_hook(const Method *m) {
    static const struct { const char *c, *m; ClrHook f; } tab[] = { { "CSharpInvokeMemberBinder", "FallbackInvokeMember", hk_member }, { "CSharpGetMemberBinder", "FallbackGetMember", hk_get }, { "CSharpSetMemberBinder", "FallbackSetMember", hk_set }, { "CSharpGetIndexBinder", "FallbackGetIndex", hk_index }, { "CSharpSetIndexBinder", "FallbackSetIndex", hk_setindex }, { "CSharpInvokeBinder", "FallbackInvoke", hk_index }, { "CSharpConvertBinder", "FallbackConvert", hk_convert } };
    if (*m->name == 'I') return m->cls == K.rtype && !strcmp(m->name, "InvokeMember") ? hk_invoke : NULL; if (*m->name != 'F' || strncmp(m->name, "Fallback", 8) || strcmp(m->cls->im->name, "Microsoft.CSharp")) return NULL;
    for (size_t i = 0; i < sizeof tab / sizeof *tab; i++) if (!strcmp(m->name, tab[i].m) && !strcmp(m->cls->name, tab[i].c)) return tab[i].f; return NULL;
}

// ---- IDispatch của đối tượng .NET ----
typedef struct { char *name; i32 id; u8 kind; Method *m; } DispEnt; // kind: 0 phương thức, 1 thuộc tính, 2 trường
typedef struct DispTab { Class *c; struct DispTab *next; u32 n; DispEnt e[]; } DispTab;
static const char *marker(Image *im, u32 parent, const char *ns, const char *n, const u8 **p) { const int k = cls_custom_attr(im, parent, ns, n); if (!k) return NULL; *p = md_blob(im, md(im, T_CUSTOMATTR, (u32)k, 2), NULL) + 2; return n; }
static int visible(Image *im, u32 parent) { const u8 *p; return marker(im, parent, IS, "ComVisibleAttribute", &p) ? *p : -1; }
static bool com_vis(Class *c) { // kiểu có hiện ra với COM không: ComVisible của kiểu, rồi của assembly
    if (c->kind == K_SZARRAY || c->kind == K_MDARRAY || c->kind == K_PTR || c->kind == K_BYREF) return com_vis(c->elem); if (c == K.object || c == K.string || (c->im == corlib && c->et < ET_STRING)) return true; if (c->kind == K_INST || c->kind > K_INST || cls_is(c, K.delegate) || (c->flags & 7) == 0 || c->im->dyn) return false; for (Class *q = c; q; q = q->nest) { const int v = visible(q->im, q->row << 5 | 3); if (v >= 0) return v; } return visible(c->im, 1 << 5 | 14) != 0;
}
bool cls_vis(Class *c) { return c->kind == K_DEF && com_vis(c); }
bool disp_ok(Object *o) { return o->cls->kind == K_DEF && com_vis(o->cls); }
static bool acc(Class *c, const char *pre, const char *n) { char b[400]; snprintf(b, sizeof b, "%s%s", pre, n); for (u32 i = 0; i < c->nmethods; i++) if (!strcmp(c->methods[i].name, b) && (c->methods[i].flags & 7) == 6 && !(c->methods[i].flags & M_STATIC)) return true; return false; }
static int itf_shows(Class *c, const char *n) { u32 k; Class **d = cls_ditfs(c, &k); for (u32 i = 0; i < k; i++) { cls_members(d[i]); for (u32 j = 0; j < d[i]->nmethods; j++) if (!strcmp(d[i]->methods[j].name, n) && cls_custom_attr(d[i]->im, d[i]->row << 5 | 3, IS, "ComImportAttribute") == 0) return visible(d[i]->im, d[i]->methods[j].row << 5 | 0) != 0; } return -1; } // phương thức của giao diện: ComVisible ghi ở giao diện quyết định, không phải ở lớp. -1: không thuộc giao diện nào
static DispTab *disp_tab(Class *c) {
    static DispTab *all; for (DispTab *q = __atomic_load_n(&all, __ATOMIC_ACQUIRE); q; q = q->next) if (q->c == c) return q; LOCKED(); u32 cap = 0; for (Class *q = c; q; q = q->parent) { cls_members(q); cls_layout(q); cap += q->nmethods * 2 + q->nfields; }
    DispTab *d = perm(sizeof *d + cap * sizeof(DispEnt)); d->c = c; bool zero = false; const char *dm = NULL; const u8 *p; static const i32 unset = (i32)0x80000000; int shown = -1;
#define ADD(nm, k, par) do { const char *nm_ = nm; bool dup = false; for (u32 z = 0; z < d->n; z++) if (!strcasecmp(d->e[z].name, nm_)) dup = true; if (!dup && (shown == 1 || visible(q->im, par) != 0)) { DispEnt *e = &d->e[d->n++]; e->name = perm_str(nm_); e->kind = k; e->id = unset; if (marker(q->im, par, IS, "DispIdAttribute", &p)) { memcpy(&e->id, p, 4); if (!e->id) zero = true; } } } while (0)
    for (Class *q = c; q; q = q->parent) {
        if (!dm && marker(q->im, q->row << 5 | 3, "System.Reflection", "DefaultMemberAttribute", &p)) { const u32 n = sig_u(&p); char *s = perm(n + 1); memcpy(s, p, n); dm = s; }
        u32 pr = 0; for (u32 i = 1; i <= q->im->t[T_PROPMAP].rows; i++) if (md(q->im, T_PROPMAP, i, 0) == q->row) pr = i;
        if (pr) for (u32 i = md(q->im, T_PROPMAP, pr, 1), e = md_list_end(q->im, T_PROPMAP, pr, 1, T_PROPERTY); i < e; i++) { const char *n = md_name(q->im, T_PROPERTY, i, 1); if (acc(q, "get_", n) || acc(q, "set_", n)) ADD(n, 1, i << 5 | 9); }
        for (u32 i = 0; i < q->nmethods; i++) { Method *m = &q->methods[i]; if ((m->flags & 7) == 6 && !(m->flags & (M_STATIC | M_SPECIAL)) && !m->ngargs) { shown = itf_shows(q, m->name); if (shown) ADD(m->name, 0, m->row << 5 | 0); shown = -1; } }
        for (u32 i = 0; i < q->nfields; i++) { Field *f = &q->fields[i]; if ((f->flags & 7) == 6 && !(f->flags & F_STATIC)) ADD(f->name, 2, f->row << 5 | 1); }
    }
#undef ADD
    for (u32 i = 0; i < d->n; i++) if (d->e[i].id == unset) { if (!zero && !strcmp(d->e[i].name, dm ? dm : "ToString")) { d->e[i].id = 0; zero = true; } else d->e[i].id = (i32)(0x60020000 + i); }
    d->next = all; __atomic_store_n(&all, d, __ATOMIC_RELEASE); UNLOCK(); return d;
}
static Method *only(Class *c, const char *n, u32 np) { Method *f = NULL; for (; c; c = c->parent) { cls_members(c); for (u32 i = 0; i < c->nmethods; i++) { Method *m = &c->methods[i]; if (strcmp(m->name, n) || (m->flags & 7) != 6 || m->flags & M_STATIC) continue; mth_sig(m); if (m->nparams != np && np != ~0u) continue; if (f && f->slot != m->slot) return NULL; if (!f) f = m; } } return f; }
static ClrThread *come(Cpu *c) { const bool fresh = clr_self == NULL; ClrThread *t = clr_attach(c); if (!fresh) gc_enter(t); return t; } // vào mã .NET từ mã Windows
static u64 di_count(Cpu *c) { u32 *n = (u32 *)arg(c, 1); if (!n) return 0x80004003; *n = 0; return 0; } static u64 di_info(Cpu *c) { u64 *p = (u64 *)arg(c, 3); if (p) *p = 0; return 0x80004001; }
static u64 di_names(Cpu *c) { // (this, riid, tên[], số tên, lcid, dispid[])
    ClrThread *t = come(c); const u16 *const *nm = (const u16 *const *)arg(c, 2); const u32 n = (u32)arg(c, 3); i32 *id = (i32 *)arg(c, 5); if (!nm || !id || !n) { gc_leave(t); return 0x80070057; } Object *volatile o = ccw_object(arg(c, 0)); DispTab *d = disp_tab(o->cls); u32 hr = 0; char b[600]; const DispEnt *f = NULL;
    size_t k = w2a(nm[0], (i32)wlen(nm[0]), b, sizeof b - 1); b[k < sizeof b ? k : sizeof b - 1] = 0; for (u32 i = 0; i < d->n && !f; i++) if (!strcasecmp(d->e[i].name, b)) f = &d->e[i]; id[0] = f ? f->id : -1; if (!f) hr = 0x80020006;
    for (u32 j = 1; j < n; j++) { id[j] = -1; k = w2a(nm[j], (i32)wlen(nm[j]), b, sizeof b - 1); b[k < sizeof b ? k : sizeof b - 1] = 0; Method *m = f && !f->kind ? only(o->cls, f->name, ~0u) : NULL; if (m) for (u32 r = md(m->im, T_METHOD, m->row, 5), e = md_list_end(m->im, T_METHOD, m->row, 5, T_PARAM); r < e; r++) if (md(m->im, T_PARAM, r, 1) && !strcasecmp(md_name(m->im, T_PARAM, r, 2), b)) id[j] = (i32)md(m->im, T_PARAM, r, 1) - 1; if (id[j] < 0) hr = 0x80020006; }
    gc_leave(t); return hr;
}
static Object *fit(ClrThread *t, Object *volatile o, Class *to, bool *bad) { // chỉ một hàm hợp tên và số tham số: đổi kiểu đối số như VARIANT vẫn cho phép
    if (to->kind == K_BYREF) to = to->elem; if (!o || o->cls == to || o->cls == K.missing || cls_isinst(o->cls, to) || cls_nullable_arg(to) || (!vt_of(to) && to != K.decimal)) return o; static Method *m; if (!m) m = sig_m(cls_get("System", "Convert"), "ChangeType(System.Object,System.Type,System.IFormatProvider)"); Object *fp = (Object *)CALL(cls_method(cls_get("System.Globalization", "CultureInfo"), "get_InvariantCulture", 0), 0); Object *ty = type_object(t, to->is_enum ? to->elem : to), *r = NULL;
    if (clr_invoke_catch(t, m, (u64[]){ (u64)o, (u64)ty, (u64)fp }, &r)) { *bad = true; return o; } return r;
}
static u64 di_invoke(Cpu *c) { // (this, dispid, riid, lcid, cờ, DISPPARAMS, kết quả, EXCEPINFO, đối số sai)
    ClrThread *t = come(c); const i32 id = (i32)arg(c, 1); const u32 fl = (u32)arg(c, 4) & 0xffff; const Params *dp = (const Params *)arg(c, 5); Var *res = (Var *)arg(c, 6); Exc *ex = (Exc *)arg(c, 7); u32 *ae = (u32 *)arg(c, 8); if (!dp || dp->n > 255) { gc_leave(t); return 0x80070057; } if (res) memset(res, 0, sizeof *res);
    Object *volatile o = ccw_object(arg(c, 0)); DispTab *d = disp_tab(o->cls); const DispEnt *f = NULL; for (u32 i = 0; i < d->n && !f; i++) if (d->e[i].id == id) f = &d->e[i]; const bool put = fl & 12; if (!f || (put && !f->kind) || (!put && f->kind && !(fl & 2))) { gc_leave(t); return 0x80020003; }
    const u32 nn = dp->nn, ns = put && nn && dp->named[0] == -3 ? 1 : 0; u32 n = dp->n; for (u32 i = ns; i < nn; i++) { if (dp->named[i] < 0 || dp->named[i] > 250) { gc_leave(t); return 0x80020004; } if ((u32)dp->named[i] + 1 + ns > n) n = (u32)dp->named[i] + 1 + ns; }
    Array *volatile args = arr_new(t, K.a_object, n), *volatile keep = NULL; cls_ready(K.missing); for (u32 i = 0; i < n; i++) ARR(args, Object *)[i] = *(Object **)static_addr(t, cls_field(K.missing, "Value")); u32 at[256]; for (u32 i = 0; i < dp->n; i++) { at[i] = i < nn ? (i < ns ? n - 1 : (u32)dp->named[i]) : dp->n - 1 - i; Object *x = var_in(t, (u8 *)&dp->v[i]); ARR(args, Object *)[at[i]] = x; } (void)keep;
    char acc_[600]; snprintf(acc_, sizeof acc_, "%s%s", !f->kind ? "" : put ? "set_" : "get_", f->name); Method *m = f->kind == 2 ? NULL : only(o->cls, acc_, n); if (m) for (u32 i = 0; i < n; i++) { bool bad = false; Object *x = fit(t, ARR(args, Object *)[i], m->params[i], &bad); if (bad) { if (ae) for (u32 z = 0; z < dp->n; z++) if (at[z] == i) *ae = z; gc_leave(t); return 0x80020005; } ARR(args, Object *)[i] = x; }
    static Method *im; if (!im) im = cls_method(K.type, "InvokeMember", 5); const u32 bf = 0x40000 | 0x14 | (!f->kind ? 0x100 : f->kind == 1 ? (put ? 0x2000 : 0x1000) : put ? 0x800 : 0x400); String *volatile nm = str_utf8(t, f->name); Object *ty = type_object(t, o->cls), *volatile rv = NULL; Object *volatile e = clr_invoke_catch(t, im, (u64[]){ (u64)ty, (u64)nm, bf, 0, (u64)o, (u64)args }, (void *)&rv); u32 hr = 0;
    if (e) {
        static Class *tie; if (!tie) tie = cls_get("System.Reflection", "TargetInvocationException"); const bool inner = e->cls == tie; if (inner) { Object *x = FLD(e, K.x_inner, Object *); if (x) e = x; } hr = FLD(e, K.x_hr, u32); if (clr_trace) fprintf(stderr, "vigil-clr: %s.%s gọi qua IDispatch ném %s\n", o->cls->name, f->name, e->cls->name);
        if (!inner) hr = !strcmp(e->cls->name, "MissingMethodException") || !strcmp(e->cls->name, "TargetParameterCountException") ? 0x8002000e : !strncmp(e->cls->name, "Missing", 7) ? 0x80020003 : 0x80020005;
        else if (ex) { memset(ex, 0, sizeof *ex); ex->scode = hr; String *s = NULL; if (!clr_invoke_catch(t, vt_find(e->cls, cls_method(K.exception, "get_Message", 0)), (u64[]){ (u64)e }, &s)) ex->desc = bstr(t, s); s = NULL; if (!clr_invoke_catch(t, vt_find(e->cls, cls_method(K.exception, "get_Source", 0)), (u64[]){ (u64)e }, &s)) ex->source = bstr(t, s); hr = 0x80020009; } }
    else { if (res) var_out(t, rv, (u8 *)res); for (u32 i = 0; i < dp->n; i++) if (dp->v[i].vt & VT_BYREF && m && m->params[at[i]]->kind == K_BYREF) var_store(t, &dp->v[i], ARR(args, Object *)[at[i]]); }
    gc_leave(t); return hr;
}
void disp_table(u64 *v) { if (PTR32) return; static u64 s[4]; if (!s[3]) { s[0] = native_stub("clr", "GetTypeInfoCount", di_count); s[1] = native_stub("clr", "GetTypeInfo", di_info); s[2] = native_stub("clr", "GetIDsOfNames", di_names); s[3] = native_stub("clr", "Invoke", di_invoke); } memcpy(v, s, sizeof s); } // bốn ô sau IUnknown
_Noreturn void no_disp(ClrThread *t) { clr_throw_new(t, "System", "InvalidCastException", "Specified cast is not valid."); }
IC(cm_disp) { // không AddRef: Marshal.GetIDispatchForObject tự làm
    Object *volatile o = A(Object *, 0); if (!o) throw_argnull(t, "o"); if (cls_is_com(o->cls) ? !com_has(t, o, disp_class()) : !disp_ok(o)) no_disp(t); const u64 p = com_out(t, o, disp_class(), 0); com_release(t, p); RET(u64, p); __asm__ volatile("" : : "r"(o)); }
IC(cm_vis) { Class *c = type_class(A(Object *, 0)); if (!c) throw_argnull(t, "t"); RET(i32, com_vis(c)); }
IC(cm_slot) { // ô đầu tiên của người dùng trong bảng hàm; -1: kiểu không có giao diện để gọi sớm
    Class *c = type_class(A(Object *, 0)); if (!c) throw_argnull(t, "t"); if (!com_vis(c)) throw_argp(t, "t", "The type must be visible from COM."); if (c->is_iface) { RET(i32, (i32)itf_base(c)); return; } if (c == K.object) { RET(i32, 7); return; } if (c->kind != K_DEF || c->is_vt || c == K.string) { RET(i32, -1); return; }
    Class *d = def_itf(c); if (d && d != disp_class()) { RET(i32, (i32)itf_base(d)); return; } const int k = cls_custom_attr(c->im, c->row << 5 | 3, IS, "ClassInterfaceAttribute"); const int v = k ? md_blob(c->im, md(c->im, T_CUSTOMATTR, (u32)k, 2), NULL)[2] : 1; RET(i32, v == 1 ? -1 : 7); }

const IcEnt ic_com[] = {
    { "+" IS ".Marshal::GetNativeVariantForObject(System.Object,System.IntPtr)", vr_out }, { "+" IS ".Marshal::GetObjectForNativeVariant(System.IntPtr)", vr_in }, { "System.Variant::SafeArrayFromArrayInternal", vr_safrom }, { "System.Variant::SafeArrayToArrayInternal", vr_sato }, { "System.Variant::SafeArrayDestroyInternal", vr_safree },
    { IS ".Marshal::IsTypeVisibleFromCom", cm_vis }, { IS ".Marshal::GetIDispatchForObjectInternal", cm_disp }, { IS ".Marshal::GetStartComSlot", cm_slot }, { NULL, NULL } };
