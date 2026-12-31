// System.Reflection.Emit: AssemblyBuilder, ModuleBuilder, TypeBuilder, DynamicMethod.
//
// Mỗi ModuleBuilder có một Image dựng trong bộ nhớ: bảng metadata cột 4 byte, chỉ ghi thêm, nằm trong vùng địa chỉ giữ sẵn nên con trỏ không đổi.
// Nhờ vậy phần còn lại của bộ chạy (kiểu, dịch IL, phản chiếu) đọc nó như đọc tệp thật. Hai điểm khác tệp thật:
//   - token có số dòng >= 0x800000 là "token động": tra trong im->dyn ra đối tượng .NET (TypeBuilder, MethodInfo, chuỗi...)
//   - bảng không xếp thứ tự, nên md_find dò thẳng; danh sách trường và phương thức của kiểu có cột đếm riêng
// DynamicMethod có Image nhỏ của riêng nó; token là vị trí (từ 1) trong mảng refs.
#include "clr.h"
#include <sys/mman.h>

extern void cls_ready(Class *c); extern void clr_clear_type_error(void);
#define DYN 0x800000u
enum { DT = 1, DM, DF, DS, DSTR }; // loại đã biết sẵn: kiểu, phương thức, trường, chữ ký, chuỗi
typedef struct { u32 tok; u8 k; void *res; u64 gc; } Ent;
struct Dyn {
    bool dm; Ent *e; u32 n, cap; i32 *hash; u32 mask; u32 next;      // bảng token động
    u32 strings_n, blob_n, body_n; u8 *body;                          // chỗ đã dùng của các heap
    u32 *nf, *nm; u8 *made;                                           // theo dòng TypeDef: số trường, số phương thức, đã CreateType
    u64 refs; const u8 *locals; Class *owner;                         // DynamicMethod
};
static void *reserve(size_t n) { void *p = mmap(NULL, n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0); if (p == MAP_FAILED) die("clr: hết vùng địa chỉ cho assembly động"); return p; }
enum { MB = 1 << 20, STR_CAP = 16 * MB, BLOB_CAP = 32 * MB, BODY_CAP = 64 * MB, TYPE_ROWS = 65536 };

// ---- heap và bảng ----
static u32 h_str(Image *im, const char *s) { struct Dyn *d = im->dyn; const size_t n = strlen(s) + 1; if (!s[0]) return 0; if (d->strings_n + n > STR_CAP) die("clr: assembly động quá lớn"); const u32 at = d->strings_n; memcpy((u8 *)im->strings + at, s, n); d->strings_n += (u32)n; im->strings_n = d->strings_n; return at; }
static u32 h_strn(Image *im, String *s) { if (!s) return 0; char *c = str_c(s); const u32 at = h_str(im, c); free(c); return at; }
static u32 h_blob(Image *im, const u8 *p, u32 n) {
    struct Dyn *d = im->dyn; if (d->blob_n + n + 4ull > BLOB_CAP) die("clr: assembly động quá lớn"); const u32 at = d->blob_n; u8 *o = (u8 *)im->blob + at;
    if (n < 0x80) *o++ = (u8)n; else if (n < 0x4000) { *o++ = (u8)(0x80 | n >> 8); *o++ = (u8)n; } else { *o++ = (u8)(0xc0 | n >> 24); *o++ = (u8)(n >> 16); *o++ = (u8)(n >> 8); *o++ = (u8)n; }
    if (n) memcpy(o, p, n); d->blob_n = (u32)(o + n - im->blob); im->blob_n = d->blob_n; return at;
}
static u32 row_add(Image *im, int tb, const u32 *v) { // trả về số dòng
    Table *t = &im->t[tb]; if (!t->data) t->data = reserve(tb == T_FIELD || tb == T_METHOD || tb == T_PARAM || tb == T_CUSTOMATTR || tb == T_TYPEDEF ? 16 * MB : 2 * MB);
    if ((size_t)(t->rows + 1) * t->size > (size_t)(tb == T_FIELD || tb == T_METHOD || tb == T_PARAM || tb == T_CUSTOMATTR || tb == T_TYPEDEF ? 16 * MB : 2 * MB)) die("clr: assembly động quá lớn");
    memcpy((u8 *)t->data + (size_t)t->rows * t->size, v, t->size); __atomic_store_n(&t->rows, t->rows + 1, __ATOMIC_RELEASE); return t->rows;
}
static void row_set(Image *im, int tb, u32 row, int col, u32 v) { Table *t = &im->t[tb]; memcpy((u8 *)t->data + (size_t)(row - 1) * t->size + t->off[col], &v, 4); }
#define ROW(tb, ...) row_add(im, tb, (u32[9]){ __VA_ARGS__ })
static Image *dyn_image(const char *name) {
    extern const u8 *md_columns(int table); Image *im = perm(sizeof *im); struct Dyn *d = perm(sizeof *d); im->dyn = d; im->name = perm_str(name); im->from_bytes = true; im->culture = ""; im->runtime_ver = "v4.0.30319"; im->pe64 = true; im->cli_flags = 1;
    im->strings = reserve(STR_CAP); im->blob = reserve(BLOB_CAP); im->us = im->guid = (const u8 *)""; d->body = reserve(BODY_CAP); d->strings_n = im->strings_n = d->blob_n = im->blob_n = 1; d->body_n = 16;
    for (int i = 0; i <= T_GENPARAMCON; i++) { const u8 *s = md_columns(i); Table *t = &im->t[i]; int c = 0; for (; c < 9 && s[c]; c++) { t->off[c] = (u8)(4 * c); t->w[c] = 4; } t->ncol = (u8)c; t->size = (u16)(4 * c); }
    im->typedefs = reserve((TYPE_ROWS + 1) * 8); im->nest_of = reserve((TYPE_ROWS + 1) * 4); d->nf = reserve((TYPE_ROWS + 1) * 4); d->nm = reserve((TYPE_ROWS + 1) * 4); d->made = reserve(TYPE_ROWS + 1);
    im->names = reserve((TYPE_ROWS + 1) * sizeof *im->names); im->name_mask = 1023; im->name_hash = perm(1024 * 4); memset(im->name_hash, 0xff, 1024 * 4);
    ROW(T_MODULE, 0, h_str(im, name)); ROW(T_TYPEDEF, 0, h_str(im, "<Module>"), 0, 0, 1, 1); d->made[1] = 1; return im;
}

// ---- token động ----
static void ent_put(Image *im, u32 tok, u8 k, void *res, Object *o) {
    struct Dyn *d = im->dyn; if (d->n * 2 >= d->mask) { const u32 m = d->mask ? d->mask * 2 + 1 : 63; i32 *h = malloc((m + 1) * 4ul); memset(h, 0xff, (m + 1) * 4ul); for (u32 i = 0; i < d->n; i++) { u32 x = d->e[i].tok * 2654435761u >> 7 & m; while (h[x] >= 0) x = (x + 1) & m; h[x] = (i32)i; } free(d->hash); d->hash = h; d->mask = m; }
    u32 x = tok * 2654435761u >> 7 & d->mask; while (d->hash[x] >= 0) { if (d->e[d->hash[x]].tok == tok) { Ent *q = &d->e[d->hash[x]]; q->k = k; q->res = res; if (o) gch_set(q->gc, o); return; } x = (x + 1) & d->mask; }
    if (d->n == d->cap) { d->cap = d->cap * 2 + 32; d->e = realloc(d->e, d->cap * sizeof *d->e); } d->e[d->n] = (Ent){ tok, k, res, o ? gch_new(o, 2) : 0 }; d->hash[x] = (i32)d->n++;
}
static Ent *ent_get(Image *im, u32 tok) { struct Dyn *d = im->dyn; if (!d->mask) return NULL; for (u32 x = tok * 2654435761u >> 7 & d->mask; d->hash[x] >= 0; x = (x + 1) & d->mask) if (d->e[d->hash[x]].tok == tok) return &d->e[d->hash[x]]; return NULL; }
static u32 tok_new(Image *im, u32 table, u8 k, void *res, Object *o) { const u32 tok = table << 24 | DYN | ++im->dyn->next; ent_put(im, tok, k, res, o); return tok; }

// ---- đối tượng Type của Emit -> chữ ký ----
typedef struct { u8 *p; u32 n, cap; } Buf;
static void b1(Buf *b, u32 v) { if (b->n == b->cap) { b->cap = b->cap * 2 + 64; b->p = realloc(b->p, b->cap); } b->p[b->n++] = (u8)v; }
static void bn(Buf *b, const void *p, u32 n) { for (u32 i = 0; i < n; i++) b1(b, ((const u8 *)p)[i]); }
static void bu(Buf *b, u32 v) { if (v < 0x80) b1(b, v); else if (v < 0x4000) { b1(b, 0x80 | v >> 8); b1(b, v); } else { b1(b, 0xc0 | v >> 24); b1(b, v >> 16); b1(b, v >> 8); b1(b, v); } }
#define OF(o, n, T) FLD(o, fld_off(((Object *)(o))->cls, n), T)
static bool is_a(Object *o, const char *n) { return !strcmp(o->cls->name, n); }
static Class *shell(ClrThread *t, Object *tb);
static void enc_class(Buf *b, Class *c) { b1(b, ET_INTERNAL); bn(b, &c, 8); }
static void enc_type(ClrThread *t, Buf *b, Object *o) {
    if (!o) { b1(b, ET_VOID); return; }
    if (is_a(o, "TypeBuilder")) { enc_class(b, shell(t, o)); return; } if (is_a(o, "EnumBuilder")) { enc_class(b, shell(t, OF(o, "_tb", Object *))); return; }
    if (is_a(o, "TypeBuilderInstantiation")) { Array *a = OF(o, "type_arguments", Array *); b1(b, ET_GENERICINST); enc_type(t, b, OF(o, "generic_type", Object *)); bu(b, (u32)a->len); for (i32 i = 0; i < a->len; i++) enc_type(t, b, ARR(a, Object *)[i]); return; }
    if (is_a(o, "GenericTypeParameterBuilder")) { b1(b, OF(o, "mbuilder", Object *) ? ET_MVAR : ET_VAR); bu(b, OF(o, "index", u32)); return; }
    if (is_a(o, "ArrayType")) { const i32 r = OF(o, "rank", i32); b1(b, r ? ET_ARRAY : ET_SZARRAY); enc_type(t, b, OF(o, "m_baseType", Object *)); if (r) { bu(b, (u32)r); bu(b, 0); bu(b, 0); } return; }
    if (is_a(o, "ByRefType")) { b1(b, ET_BYREF); enc_type(t, b, OF(o, "m_baseType", Object *)); return; } if (is_a(o, "PointerType")) { b1(b, ET_PTR); enc_type(t, b, OF(o, "m_baseType", Object *)); return; }
    Class *c = cls_is(o->cls, K.type) ? type_class(o) : NULL; if (!c) clr_unsupported("Reflection.Emit với kiểu %s", o->cls->name); enc_class(b, c);
}
static u32 type_coded(ClrThread *t, Image *im, Object *o) { (void)t; return o ? (tok_new(im, T_TYPESPEC, DT, NULL, o) & 0xffffff) << 2 | 2 : 0; } // TypeDefOrRef
static Class *obj_class(ClrThread *t, Image *im, Object *o, const GCtx *g) { Buf b = { 0 }; enc_type(t, &b, o); const u8 *p = b.p; Class *c = cls_sig(im, &p, g); free(b.p); return c; }

// ---- vỏ của TypeBuilder: đủ để kiểu khác nhắc tới trước khi CreateType ----
static Image *mod_image(Object *mb) { return OF(mb, "_impl", Image *); }
static void name_add(Image *im, u32 row, const char *ns, const char *name) { extern u32 image_name_hash(const char *, const char *); const u32 h = image_name_hash(ns, name) & im->name_mask; im->names[row].row = row; im->names[row].next = im->name_hash[h]; __atomic_store_n(&im->name_hash[h], (i32)row, __ATOMIC_RELEASE); }
static void gparams(ClrThread *t, Image *im, Array *v, u32 owner) { (void)t; if (v) for (i32 i = 0; i < v->len; i++) { Object *g = ARR(v, Object *)[i]; ROW(T_GENPARAM, (u32)i, OF(g, "attrs", u32), owner, h_strn(im, OF(g, "name", String *))); } }
static Class *shell(ClrThread *t, Object *tb) {
    Class *c = type_class(tb); if (c) return c;
    LOCKED(); if ((c = type_class(tb))) { UNLOCK(); return c; }
    Image *im = mod_image(OF(tb, "pmodule", Object *)); u64 *mine = &OF(tb, "generic_container", u64); if (*mine) { c = cls_typedef(im, (u32)*mine); UNLOCK(); return c; } // đang dựng dở: class A : B<A>
    Object *nest = OF(tb, "nesting_type", Object *); Class *out = nest ? obj_class(t, im, nest, NULL) : NULL; u32 row;
    if (OF(tb, "table_idx", i32) == 1) row = 1;
    else {
        if (im->t[T_TYPEDEF].rows >= TYPE_ROWS) die("clr: assembly động quá nhiều kiểu"); String *n = OF(tb, "tname", String *), *ns = OF(tb, "nspace", String *);
        row = ROW(T_TYPEDEF, OF(tb, "attrs", u32), h_strn(im, n), h_strn(im, ns), 0, 1, 1); if (out && out->im == im) { ROW(T_NESTED, row, out->row); im->nest_of[row] = out->row; }
        gparams(t, im, OF(tb, "generic_params", Array *), row << 1); Object *p = OF(tb, "parent", Object *);
        if (p) { row_set(im, T_TYPEDEF, row, 3, type_coded(t, im, p)); } if (!out) name_add(im, row, md_name(im, T_TYPEDEF, row, 2), md_name(im, T_TYPEDEF, row, 1));
    }
    *mine = row; c = cls_typedef(im, row); FLD(tb, K.t_impl, Class *) = c; UNLOCK(); return c;
}

// ---- phương thức và trường ----
static const GCtx *none_ctx(void) { static const GCtx g; return &g; }
static Method *on_class(Class *c, Method *m) { return !m || c == m->cls ? m : mth_on(c, m->gdef ? m->gdef : m); }
static void not_made(Object *tb) { char *n = str_c(OF(tb, "tname", String *)); clr_type_error("System", "TypeLoadException", "Could not load type '%s': CreateType has not been called.", n); free(n); }
static Method *obj_method(ClrThread *t, Image *im, Object *o, const GCtx *g, bool raw) { // raw: không thế tham số của kiểu đang chứa
    if (is_a(o, "MethodBuilder") || is_a(o, "ConstructorBuilder")) {
        Method *m = OF(o, "mhandle", Method *); if (!m) { not_made(OF(o, "type", Object *)); return NULL; } if (raw) return m;
        if (m->cls->is_gdef && g && g->nc == m->cls->ngargs) m = on_class(cls_inst(m->cls, g->c, g->nc), m); if (m && m->ngargs && !m->gdef && g && g->nm == m->ngargs) m = mth_inst(m, g->m, g->nm); return m;
    }
    if (is_a(o, "MethodOnTypeBuilderInst")) {
        Class *c = obj_class(t, im, OF(o, "instantiation", Object *), g); if (!c) return NULL; if (c->is_gdef && g && g->nc == c->ngargs) c = cls_inst(c, g->c, g->nc); Method *m = obj_method(t, im, OF(o, "base_method", Object *), g, true); if (!m) return NULL; m = on_class(c, m); Array *a = OF(o, "method_arguments", Array *);
        if (a && m) { Class *v[32]; if (a->len > 32) return NULL; for (i32 i = 0; i < a->len; i++) if (!(v[i] = obj_class(t, im, ARR(a, Object *)[i], g))) return NULL; m = mth_inst(m, v, (u32)a->len); } return m;
    }
    if (is_a(o, "ConstructorOnTypeBuilderInst")) { Class *c = obj_class(t, im, OF(o, "instantiation", Object *), g); if (!c) return NULL; Method *m = obj_method(t, im, OF(o, "cb", Object *), g, true); return m ? on_class(c, m) : NULL; }
    if (is_a(o, "MonoArrayMethod")) { Class *c = obj_class(t, im, OF(o, "parent", Object *), g); char *n = str_c(OF(o, "name", String *)); if (c) cls_members(c); Method *m = c ? cls_method(c, n, -1) : NULL; free(n); return m; }
    if (o->cls == K.rmethod || o->cls == K.rctor || is_a(o, "DynamicMethod")) return OF(o, "mhandle", Method *);
    clr_unsupported("Reflection.Emit với phương thức %s", o->cls->name);
}
static Field *obj_field(ClrThread *t, Image *im, Object *o, const GCtx *g, bool raw) {
    if (is_a(o, "FieldBuilder")) { Field *f = OF(o, "handle", Field *); if (!f) { not_made(OF(o, "typeb", Object *)); return NULL; } if (!raw && f->cls->is_gdef && g && g->nc == f->cls->ngargs) { Class *c = cls_inst(f->cls, g->c, g->nc); cls_layout(c); return &c->fields[f - f->cls->fields]; } return f; }
    if (is_a(o, "FieldOnTypeBuilderInst")) { Class *c = obj_class(t, im, OF(o, "instantiation", Object *), g); if (!c) return NULL; Field *f = obj_field(t, im, OF(o, "fb", Object *), g, true); if (!f || c == f->cls) return f; if (f->def) f = f->def; cls_layout(c); return &c->fields[f - f->cls->fields]; }
    if (o->cls == K.rfield) return OF(o, "fhandle", Field *);
    clr_unsupported("Reflection.Emit với trường %s", o->cls->name);
}

// ---- cửa cho phần dịch IL: token động -> kiểu, phương thức, trường ----
static Object *dyn_obj(Image *im, u32 tok, Ent **pe) { // NULL nếu không phải token động
    struct Dyn *d = im->dyn; *pe = NULL; if (tok & DYN) { Ent *e = ent_get(im, tok); *pe = e; return e && e->gc ? gch_get(e->gc) : NULL; }
    if (d->dm) { Array *v = (Array *)gch_get(d->refs); return v && tok - 1 < (u32)v->len ? ARR(v, Object *)[tok - 1] : NULL; } return NULL;
}
bool dyn_owns(Image *im, u32 tok); bool dyn_owns(Image *im, u32 tok) { return im->dyn && ((tok & DYN) || im->dyn->dm); }
Class *dyn_class(Image *im, u32 tok, const GCtx *g); Class *dyn_class(Image *im, u32 tok, const GCtx *g) {
    Ent *e; ClrThread *t = clr_self; Object *o = dyn_obj(im, tok, &e); if (e && e->res) return cls_inflate(e->res, g ? g : none_ctx()); if (!o) { clr_type_error("System", "BadImageFormatException", "Bad type token 0x%08x.", tok); return NULL; }
    Class *c = obj_class(t, im, o, g); return c && c->is_open && g ? cls_inflate(c, g) : c;
}
Method *dyn_method(Image *im, u32 tok, const GCtx *g); Method *dyn_method(Image *im, u32 tok, const GCtx *g) { Ent *e; Object *o = dyn_obj(im, tok, &e); if (!o) { clr_type_error("System", "BadImageFormatException", "Bad method token 0x%08x.", tok); return NULL; } return obj_method(clr_self, im, o, g, false); }
Field *dyn_field(Image *im, u32 tok, const GCtx *g); Field *dyn_field(Image *im, u32 tok, const GCtx *g) { Ent *e; Object *o = dyn_obj(im, tok, &e); if (!o) { clr_type_error("System", "BadImageFormatException", "Bad field token 0x%08x.", tok); return NULL; } return obj_field(clr_self, im, o, g, false); }
String *dyn_string(Image *im, u32 tok); String *dyn_string(Image *im, u32 tok) { Ent *e; Object *o = dyn_obj(im, tok, &e); return o && o->cls == K.string ? (String *)o : NULL; }
int dyn_kind(Image *im, u32 tok); int dyn_kind(Image *im, u32 tok) { Ent *e; Object *o = dyn_obj(im, tok, &e); if (e && e->res) return DT; if (!o) return 0; if (cls_is(o->cls, K.type)) return DT; static Class *f; if (!f) f = cls_get("System.Reflection", "FieldInfo"); return cls_is(o->cls, f) ? DF : DM; }
static void sig_blob(ClrThread *t, Buf *b, Object *h) { // SignatureHelper
    const i32 k = OF(h, "type", i32); Array *a = OF(h, "arguments", Array *); const u32 n = a ? (u32)a->len : 0; if (k == 1) { b1(b, 7); bu(b, n); } else if (k == 0) b1(b, 6); else { const u32 cc = OF(h, "callConv", u32), un = OF(h, "unmanagedCallConv", u32); b1(b, (cc & 0x20 ? 0x20 : 0) | (cc & 0x40 ? 0x40 : 0) | (un ? un - 1 ? un : 1 : (cc & 3) == 2 ? 5 : 0)); bu(b, n); enc_type(t, b, OF(h, "returnType", Object *)); }
    for (u32 i = 0; i < n; i++) enc_type(t, b, ARR(a, Object *)[i]);
}
const u8 *dyn_sig(Image *im, u32 tok); const u8 *dyn_sig(Image *im, u32 tok) { // chữ ký của calli
    Ent *e; Object *o = dyn_obj(im, tok, &e); if (!o) return NULL; Buf b = { 0 }; if (o->cls == K.a_u1) { Array *v = (Array *)o; bn(&b, v->data, (u32)v->len); } else sig_blob(clr_self, &b, o); u8 *p = perm(b.n + 1); memcpy(p, b.p, b.n); free(b.p); return p;
}
const u8 *dyn_locals(Image *im); const u8 *dyn_locals(Image *im) { return im->dyn->locals; }
bool dyn_unmade(Image *im, u32 row); bool dyn_unmade(Image *im, u32 row) { return !im->dyn->dm && !im->dyn->made[row]; }
u32 dyn_list_end(Image *im, u32 row, int col); u32 dyn_list_end(Image *im, u32 row, int col) { return md(im, T_TYPEDEF, row, col) + (col == 4 ? im->dyn->nf : im->dyn->nm)[row]; }
const u8 *dyn_rva(Image *im, u32 rva); const u8 *dyn_rva(Image *im, u32 rva) { return im->dyn->body + rva; }
const char *dyn_attr_class(Image *im, u32 row, const char **ns); const char *dyn_attr_class(Image *im, u32 row, const char **ns) { Ent *e; Object *o = dyn_obj(im, T_MEMBERREF << 24 | row, &e); Class *c = NULL; if (o) { if (is_a(o, "ConstructorBuilder")) c = shell(clr_self, OF(o, "type", Object *)); else { Method *m = obj_method(clr_self, im, o, NULL, true); c = m ? m->cls : NULL; } } if (!c) { *ns = ""; return ""; } *ns = c->ns; return c->name; }

// ---- thân phương thức ----
static u8 *body_room(Image *im, u32 n, u32 *rva) { struct Dyn *d = im->dyn; if (d->dm) { *rva = 0; return perm(n + 8); } d->body_n = (d->body_n + 7) & ~7u; if (d->body_n + (u64)n > BODY_CAP) die("clr: assembly động quá lớn"); *rva = d->body_n; d->body_n += n; return d->body + *rva; }
static u8 *put_body(ClrThread *t, Image *im, Object *ilg, Array *raw, bool init, u32 *rva) { // đầu "fat", mã, bảng ngoại lệ
    Array *code = ilg ? OF(ilg, "code", Array *) : raw; const u32 n = ilg ? OF(ilg, "code_len", u32) : (u32)raw->len; Array *lo = ilg ? OF(ilg, "locals", Array *) : NULL, *ex = ilg ? OF(ilg, "ex_handlers", Array *) : NULL; u32 lsig = 0, nex = 0;
    if (lo && lo->len) { Buf b = { 0 }; b1(&b, 7); bu(&b, (u32)lo->len); for (i32 i = 0; i < lo->len; i++) { Object *l = ARR(lo, Object *)[i]; if (OF(l, "is_pinned", u8)) b1(&b, ET_PINNED); enc_type(t, &b, OF(l, "type", Object *)); } if (im->dyn->dm) { u8 *p = perm(b.n); memcpy(p, b.p, b.n); im->dyn->locals = p; lsig = 0x11000001; } else lsig = 0x11000000 | ROW(T_SIGNATURE, h_blob(im, b.p, b.n)); free(b.p); }
    if (ex) for (i32 i = 0; i < ex->len; i++) { static Class *ic; if (!ic) { ic = cls_get("System.Reflection.Emit", "ILExceptionInfo"); cls_layout(ic); } Array *h = *(Array **)(ex->data + (u64)i * ic->vsize + cls_field(ic, "handlers")->offset); if (h) nex += (u32)h->len; }
    const u32 cn = (n + 3) & ~3u; u8 *p = body_room(im, 12 + cn + (nex ? 4 + 24 * nex : 0), rva); const u32 ms = ilg ? OF(ilg, "max_stack", u32) : 8; const u16 fl = (u16)(0x3003 | (init ? 0x10 : 0) | (nex ? 8 : 0)), st = (u16)(ms + 8); memcpy(p, &fl, 2); memcpy(p + 2, &st, 2); memcpy(p + 4, &n, 4); memcpy(p + 8, &lsig, 4); memcpy(p + 12, code->data, n);
    if (nex) {
        static Class *ic, *bc; if (!bc) { ic = cls_get("System.Reflection.Emit", "ILExceptionInfo"); bc = cls_get("System.Reflection.Emit", "ILExceptionBlock"); cls_layout(ic); cls_layout(bc); } u8 *q = p + 12 + cn; const u32 hd = 0x41 | (4 + 24 * nex) << 8; memcpy(q, &hd, 4); q += 4;
#define EI(n) (*(u32 *)(e + cls_field(ic, n)->offset))
#define EB(n) (*(u32 *)(k + cls_field(bc, n)->offset))
        for (i32 i = 0; i < ex->len; i++) { u8 *e = ex->data + (u64)i * ic->vsize; Array *h = *(Array **)(e + cls_field(ic, "handlers")->offset); if (!h) continue; const u32 from = EI("start"), len = EI("len"); u32 end = from + len; // finally, fault phủ cả các catch đứng trước nó
            for (i32 j = 0; j < h->len; j++) { u8 *k = h->data + (u64)j * bc->vsize; const u32 ty = EB("type"); u32 v[6] = { ty, from, ty == 2 || ty == 4 ? end - from : len, EB("start"), EB("len"), 0 }; Object *xt = *(Object **)(k + cls_field(bc, "extype")->offset);
                if (ty == 1) v[5] = EB("filter_offset"); else if (ty == 0) v[5] = tok_new(im, T_TYPESPEC, DT, xt ? NULL : K.object, xt); end = v[3] + v[4]; memcpy(q, v, 24); q += 24; } }
    }
    return p;
}
static void attrs_add(Image *im, u32 parent, Array *v) { // CustomAttributeBuilder[]
    if (v) for (i32 i = 0; i < v->len; i++) { Object *c = ARR(v, Object *)[i]; if (!c) continue; Array *d = OF(c, "data", Array *); ROW(T_CUSTOMATTR, parent, (tok_new(im, T_MEMBERREF, DM, NULL, OF(c, "ctor", Object *)) & 0xffffff) << 3 | 3, h_blob(im, d->data, (u32)d->len)); }
}
static void const_add(Image *im, u32 parent, Object *v) {
    if (!v) return; u8 et = ET_CLASS; u32 z = 0; const u8 *p = (u8 *)&z; u32 n = 4; Class *c = v->cls; if (c == K.string) { et = ET_STRING; p = (u8 *)((String *)v)->ch; n = 2 * (u32)((String *)v)->len; } else if (c->is_vt) { if (c->is_enum) c = c->elem; et = c->et; p = (u8 *)(v + 1); n = c->vsize; } ROW(T_CONSTANT, et, parent, h_blob(im, p, n));
}
static void marsh_add(Image *im, u32 parent, Object *m) {
    if (!m) return; Buf b = { 0 }; const u32 k = OF(m, "t", u32); b1(&b, k); if (k == 0x17 || k == 0x1e) { bu(&b, OF(m, "count", u32)); if (k == 0x1e && OF(m, "tbase", u32) < 0x50) b1(&b, OF(m, "tbase", u32)); } else if (k == 0x2a) { b1(&b, OF(m, "tbase", u32)); if (OF(m, "has_size", u8)) { bu(&b, OF(m, "param_num", u32) == ~0u ? 0 : OF(m, "param_num", u32)); bu(&b, OF(m, "count", u32)); } } ROW(T_FIELDMARSHAL, parent, h_blob(im, b.p, b.n)); free(b.p);
}
static void mods(ClrThread *t, Image *im, Buf *b, Array *req, Array *opt) { for (int k = 0; k < 2; k++) { Array *v = k ? opt : req; if (v) for (i32 i = v->len; i-- > 0;) { b1(b, k ? ET_CMOD_OPT : ET_CMOD_REQD); bu(b, type_coded(t, im, ARR(v, Object *)[i])); } } }
static Array *jag(Array *v, i32 i) { return v && i < v->len ? ARR(v, Array *)[i] : NULL; }
static u32 add_method(ClrThread *t, Image *im, Object *mb, bool ctor) {
    Array *pa = OF(mb, "parameters", Array *), *gp = ctor ? NULL : OF(mb, "generic_params", Array *); const u32 at = OF(mb, "attrs", u32), ia = OF(mb, "iattrs", u32), cc = OF(mb, "call_conv", u32); Buf b = { 0 };
    b1(&b, (at & M_STATIC ? 0 : 0x20) | (cc & 0x40 ? 0x40 : 0) | ((cc & 3) == 2 ? 5 : 0) | (gp ? 0x10 : 0)); if (gp) bu(&b, (u32)gp->len); bu(&b, pa ? (u32)pa->len : 0);
    if (ctor) b1(&b, ET_VOID); else { mods(t, im, &b, OF(mb, "returnModReq", Array *), OF(mb, "returnModOpt", Array *)); enc_type(t, &b, OF(mb, "rtype", Object *)); }
    if (pa) for (i32 i = 0; i < pa->len; i++) { mods(t, im, &b, jag(OF(mb, "paramModReq", Array *), i), jag(OF(mb, "paramModOpt", Array *), i)); enc_type(t, &b, ARR(pa, Object *)[i]); }
    Object *ilg = OF(mb, "ilgen", Object *); Array *raw = ctor ? NULL : OF(mb, "code", Array *); u32 rva = 0; if ((ilg && OF(ilg, "code_len", i32)) || raw) put_body(t, im, ilg, raw, OF(mb, "init_locals", u8), &rva);
    else if (!(at & (M_ABSTRACT | M_PINVOKE)) && !(ia & (MI_RUNTIME | MI_ICALL))) { char *n = ctor ? strdup(".ctor") : str_c(OF(mb, "name", String *)); Object *tb = OF(mb, "type", Object *); char *c = str_c(OF(tb, "tname", String *)); char m[700]; snprintf(m, sizeof m, "Method '%s' does not have a method body.", n); free(n); free(c); UNLOCK(); clr_throw_new(t, "System", "InvalidOperationException", "%s", m); }
    const u32 row = ROW(T_METHOD, rva, ia, at, ctor ? h_str(im, at & M_STATIC ? ".cctor" : ".ctor") : h_strn(im, OF(mb, "name", String *)), h_blob(im, b.p, b.n), im->t[T_PARAM].rows + 1); free(b.p); gparams(t, im, gp, row << 1 | 1);
    Array *pi = OF(mb, "pinfo", Array *); if (pi) for (i32 i = 0; i < pi->len; i++) { Object *p = ARR(pi, Object *)[i]; if (!p) continue; Object *ms = OF(p, "marshal_info", Object *), *dv = OF(p, "def_value", Object *); const u32 pa_ = OF(p, "attrs", u32); const u32 r = ROW(T_PARAM, pa_ | (ms ? 0x2000 : 0), (u32)i, h_strn(im, OF(p, "name", String *))); marsh_add(im, r << 1 | 1, ms); if (dv || pa_ & 0x1000) { if (dv) const_add(im, r << 2 | 1, dv); else ROW(T_CONSTANT, ET_CLASS, r << 2 | 1, h_blob(im, (u8 *)&(u32){ 0 }, 4)); } attrs_add(im, r << 5 | 4, OF(p, "cattrs", Array *)); }
    attrs_add(im, row << 5, OF(mb, "cattrs", Array *));
    if (!ctor && (at & M_PINVOKE)) { String *dll = OF(mb, "pi_dll", String *), *en = OF(mb, "pi_entry", String *); const u32 cs = OF(mb, "charset", u32), mr = ROW(T_MODULEREF, h_strn(im, dll)); ROW(T_IMPLMAP, OF(mb, "native_cc", u32) << 8 | (cs ? (cs - 1) * 2 : 0) | OF(mb, "extra_flags", u32), row << 1 | 1, h_strn(im, en && en->len ? en : OF(mb, "name", String *)), mr); }
    return row;
}
IC(em_create) { // TypeBuilder.create_runtime_class
    Object *volatile tb = A(Object *, 0); Class *c = shell(t, tb); Image *im = c->im; struct Dyn *d = im->dyn; const u32 row = c->row; LOCKED(); if (d->made[row] && row != 1) { UNLOCK(); RET(Object *, type_object(t, c)); return; }
    if (row == 1 && c->lv_members) { UNLOCK(); RET(Object *, type_object(t, c)); return; } // <Module> không có gì mới
    Array *fs = OF(tb, "fields", Array *), *ms = OF(tb, "methods", Array *), *cs = OF(tb, "ctors", Array *), *is = OF(tb, "interfaces", Array *); const u32 nf = fs ? OF(tb, "num_fields", u32) : 0, nm = ms ? OF(tb, "num_methods", u32) : 0, nc = cs ? (u32)cs->len : 0; Object *p = OF(tb, "parent", Object *);
    row_set(im, T_TYPEDEF, row, 0, OF(tb, "attrs", u32)); c->flags = OF(tb, "attrs", u32); c->is_abstract = (c->flags & 0x80) != 0; c->before_field_init = (c->flags & 0x100000) != 0; { extern void cls_reparent(Class *, Class *); const GCtx g = cls_ctx(c); Class *np = p ? obj_class(t, im, p, &g) : NULL; if (np != c->parent) { row_set(im, T_TYPEDEF, row, 3, type_coded(t, im, p)); cls_reparent(c, np); } }
    if (is) for (i32 i = 0; i < is->len; i++) ROW(T_IFACEIMPL, row, type_coded(t, im, ARR(is, Object *)[i]));
    const i32 sz = OF(tb, "class_size", i32); const u32 pk = OF(tb, "packing_size", u32); if (sz || pk) ROW(T_CLASSLAYOUT, pk, sz > 0 ? (u32)sz : 0, row);
    Array *gp = OF(tb, "generic_params", Array *);
    for (int k = 0; k < 1 && gp; k++) for (i32 i = 0; i < gp->len; i++) { Object *g = ARR(gp, Object *)[i]; Class *v = c->gargs[i]; v->gpar_flags = OF(g, "attrs", u32); row_set(im, T_GENPARAM, v->gpar_row, 1, v->gpar_flags); Object *bt = OF(g, "base_type", Object *); Array *ic = OF(g, "iface_constraints", Array *); if (bt) ROW(T_GENPARAMCON, v->gpar_row, type_coded(t, im, bt)); if (ic) for (i32 q = 0; q < ic->len; q++) ROW(T_GENPARAMCON, v->gpar_row, type_coded(t, im, ARR(ic, Object *)[q])); attrs_add(im, v->gpar_row << 5 | 19, OF(g, "cattrs", Array *)); }
    attrs_add(im, row << 5 | 3, OF(tb, "cattrs", Array *));
    const u32 f0 = im->t[T_FIELD].rows + 1, m0 = im->t[T_METHOD].rows + 1; row_set(im, T_TYPEDEF, row, 4, f0); row_set(im, T_TYPEDEF, row, 5, m0);
    for (u32 i = 0; i < nf; i++) {
        Object *f = ARR(fs, Object *)[i]; Buf b = { 0 }; b1(&b, 6); mods(t, im, &b, OF(f, "modReq", Array *), OF(f, "modOpt", Array *)); enc_type(t, &b, OF(f, "type", Object *)); Array *rv = OF(f, "rva_data", Array *); Object *dv = OF(f, "def_value", Object *), *mi = OF(f, "marshal_info", Object *); u32 at = OF(f, "attrs", u32) & 0xffff; if (mi) at |= 0x1000; if (dv) at |= 0x8000; if (rv) at |= 0x100;
        const u32 r_ = ROW(T_FIELD, at, h_strn(im, OF(f, "name", String *)), h_blob(im, b.p, b.n)); free(b.p); const_add(im, r_ << 2, dv); marsh_add(im, r_ << 1, mi); attrs_add(im, r_ << 5 | 1, OF(f, "cattrs", Array *)); if (OF(f, "offset", i32) >= 0) ROW(T_FIELDLAYOUT, OF(f, "offset", u32), r_); if (rv) { u32 rva; memcpy(body_room(im, (u32)rv->len, &rva), rv->data, (size_t)rv->len); ROW(T_FIELDRVA, rva, r_); }
    }
    d->nf[row] = nf; for (u32 i = 0; i < nc; i++) add_method(t, im, ARR(cs, Object *)[i], true); for (u32 i = 0; i < nm; i++) add_method(t, im, ARR(ms, Object *)[i], false); d->nm[row] = nc + nm;
    for (u32 i = 0; i < nm; i++) { Object *m = ARR(ms, Object *)[i]; Array *ov = OF(m, "override_methods", Array *); if (ov) for (i32 k = 0; k < ov->len; k++) ROW(T_METHODIMPL, row, (m0 + nc + i) << 1, (tok_new(im, T_MEMBERREF, DM, NULL, ARR(ov, Object *)[k]) & 0xffffff) << 1 | 1); }
    Array *ps = OF(tb, "properties", Array *), *es = OF(tb, "events", Array *);
#define MROW(m) ({ Object *q_ = (m); u32 z_ = 0; for (u32 y_ = 0; q_ && y_ < nm; y_++) if (ARR(ms, Object *)[y_] == q_) z_ = m0 + nc + y_; z_; })
    if (ps && ps->len) { ROW(T_PROPMAP, row, im->t[T_PROPERTY].rows + 1); for (i32 i = 0; i < ps->len; i++) { Object *q = ARR(ps, Object *)[i]; Array *pp = OF(q, "parameters", Array *); Object *gm = OF(q, "get_method", Object *), *sm = OF(q, "set_method", Object *), *any = gm ? gm : sm; Buf b = { 0 }; b1(&b, 8 | (any && !(OF(any, "attrs", u32) & M_STATIC) ? 0x20 : 0)); bu(&b, pp ? (u32)pp->len : 0); enc_type(t, &b, OF(q, "type", Object *)); if (pp) for (i32 k = 0; k < pp->len; k++) enc_type(t, &b, ARR(pp, Object *)[k]); Object *dv = OF(q, "def_value", Object *);
        const u32 r_ = ROW(T_PROPERTY, OF(q, "attrs", u32) | (dv ? 0x1000 : 0), h_strn(im, OF(q, "name", String *)), h_blob(im, b.p, b.n)); free(b.p); const_add(im, r_ << 2 | 2, dv); attrs_add(im, r_ << 5 | 9, OF(q, "cattrs", Array *)); u32 mr; if ((mr = MROW(gm))) ROW(T_METHODSEM, 2, mr, r_ << 1 | 1); if ((mr = MROW(sm))) ROW(T_METHODSEM, 1, mr, r_ << 1 | 1); } }
    if (es && es->len) { ROW(T_EVENTMAP, row, im->t[T_EVENT].rows + 1); for (i32 i = 0; i < es->len; i++) { Object *q = ARR(es, Object *)[i]; const u32 r_ = ROW(T_EVENT, OF(q, "attrs", u32), h_strn(im, OF(q, "name", String *)), type_coded(t, im, OF(q, "type", Object *))); attrs_add(im, r_ << 5 | 10, OF(q, "cattrs", Array *)); u32 mr; if ((mr = MROW(OF(q, "add_method", Object *)))) ROW(T_METHODSEM, 8, mr, r_ << 1); if ((mr = MROW(OF(q, "remove_method", Object *)))) ROW(T_METHODSEM, 0x10, mr, r_ << 1); if ((mr = MROW(OF(q, "raise_method", Object *)))) ROW(T_METHODSEM, 0x20, mr, r_ << 1); } }
    d->made[row] = 1; cls_members(c); for (u32 i = 0; i < nc; i++) OF(ARR(cs, Object *)[i], "mhandle", Method *) = &c->methods[i]; for (u32 i = 0; i < nm; i++) OF(ARR(ms, Object *)[i], "mhandle", Method *) = &c->methods[nc + i];
    for (u32 i = 0; i < nm; i++) { Array *g = OF(ARR(ms, Object *)[i], "generic_params", Array *); Method *m = &c->methods[nc + i]; if (g) for (i32 k = 0; k < g->len; k++) { Object *x = ARR(g, Object *)[k]; Class *v = m->gargs[k]; v->gpar_flags = OF(x, "attrs", u32); Object *bt = OF(x, "base_type", Object *); Array *ic = OF(x, "iface_constraints", Array *); if (bt) ROW(T_GENPARAMCON, v->gpar_row, type_coded(t, im, bt)); if (ic) for (i32 q = 0; q < ic->len; q++) ROW(T_GENPARAMCON, v->gpar_row, type_coded(t, im, ARR(ic, Object *)[q])); } }
    cls_layout(c); for (u32 i = 0; i < nf && i < c->nfields; i++) OF(ARR(fs, Object *)[i], "handle", Field *) = &c->fields[i]; UNLOCK(); if (clr_pending_type_error()) clr_throw_type_error(t);
    cls_vtable(c); if (clr_pending_type_error()) clr_throw_type_error(t); RET(Object *, type_object(t, c));
}

// ---- assembly và module ----
IC(em_asm) {
    Object *ab = A(Object *, 0); char *n = str_c(OF(ab, "name", String *)); Image *im = dyn_image(n); free(n); String *v = OF(ab, "version", String *); if (v) { char *s = str_c(v); unsigned x[4] = { 0 }; sscanf(s, "%u.%u.%u.%u", x, x + 1, x + 2, x + 3); for (int i = 0; i < 4; i++) im->ver[i] = (u16)x[i]; free(s); }
    OF(ab, "_mono_assembly", Image *) = im; gc_root(&im->asm_obj); im->asm_obj = ab; extern void image_link(Image *); LOCKED(); image_link(im); UNLOCK();
}
IC(em_mod) { Object *mb = A(Object *, 0), *ab = OF(mb, "assemblyb", Object *); Image *im = OF(ab, "_mono_assembly", Image *); LOCKED(); if (im->mod_obj) { Image *n = dyn_image(im->name); n->asm_obj = im->asm_obj; gc_root(&n->asm_obj); memcpy(n->ver, im->ver, sizeof n->ver); im = n; } gc_root(&im->mod_obj); im->mod_obj = mb; UNLOCK(); OF(mb, "_impl", Image *) = im; }
IC(em_nop) {}
IC(em_str) { Object *mb = A(Object *, 0), *s = A(Object *, 1); LOCKED(); const u32 k = tok_new(mod_image(mb), 0x70, DSTR, NULL, s); UNLOCK(); RET(u32, k); }
static u32 obj_token(Object *mb, Object *o) {
    Image *im = mod_image(mb); u32 tb = T_MEMBERREF; if (cls_is(o->cls, K.type)) tb = T_TYPESPEC; else if (is_a(o, "SignatureHelper")) tb = T_SIGNATURE; else if (o->cls == K.rmethod && OF(o, "mhandle", Method *)->ngargs) tb = T_METHODSPEC; LOCKED(); const u32 k = tok_new(im, tb, 0, NULL, o); UNLOCK(); return k;
}
IC(em_token) { if (!A(Object *, 1)) throw_argnull(t, "obj"); RET(u32, obj_token(A(Object *, 0), A(Object *, 1))); }
IC(em_mtoken) { Array *v = A(Array *, 2); if (v && v->len) clr_unsupported("gọi phương thức vararg trong Reflection.Emit"); if (!A(Object *, 1)) throw_argnull(t, "method"); RET(u32, obj_token(A(Object *, 0), A(Object *, 1))); }
IC(em_reg) { Object *mb = A(Object *, 0), *o = A(Object *, 1); const u32 k = A(u32, 2); LOCKED(); ent_put(mod_image(mb), k, 0, NULL, o); UNLOCK(); }
IC(em_getreg) { Ent *e = ent_get(mod_image(A(Object *, 0)), A(u32, 1)); RET(Object *, e && e->gc ? gch_get(e->gc) : NULL); }
IC(em_save) { (void)a; clr_unsupported("AssemblyBuilder.Save"); }
IC(em_enum) { Object *eb = A(Object *, 0), *ty = A(Object *, 1); (void)ty; Class *c = shell(t, OF(eb, "_tb", Object *)); FLD(eb, K.t_impl, Class *) = c; }
static Array *bytes_of(ClrThread *t, Buf *b) { Array *v = arr_new(t, K.a_u1, b->n); memcpy(v->data, b->p, b->n); free(b->p); return v; }
IC(em_sigloc) { Buf b = { 0 }; sig_blob(t, &b, A(Object *, 0)); RET(Array *, bytes_of(t, &b)); }

// ---- CustomAttributeBuilder.GetBlob ----
static void ca_str(Buf *b, String *s) { if (!s) { b1(b, 0xff); return; } char *c = str_c(s); const u32 n = (u32)strlen(c); bu(b, n); bn(b, c, n); free(c); }
static void ca_tname(ClrThread *t, Buf *b, Object *ty) { Object *n = NULL; Method *m = vt_find(ty->cls, cls_method(K.type, "get_AssemblyQualifiedName", 0)); clr_invoke(t, m, (u64[]){ (u64)ty }, &n); ca_str(b, (String *)n); }
static void ca_type(ClrThread *t, Buf *b, Class *c) { // kiểu của tham số có tên và của giá trị cất trong object
    if (c == K.string) b1(b, 0x0e); else if (c == K.object) b1(b, 0x51); else if (cls_is(c, K.type)) b1(b, 0x50); else if (c->is_enum) { b1(b, 0x55); ca_tname(t, b, type_object(t, c)); } else if (c->kind == K_SZARRAY) { b1(b, 0x1d); ca_type(t, b, c->elem); } else b1(b, c->et);
}
static void ca_val(ClrThread *t, Buf *b, Class *c, const void *at) { // at: chỗ chứa giá trị kiểu c
    cls_layout(c); if (c == K.object) { Object *o = *(Object *const *)at; if (!o) { b1(b, 0x0e); b1(b, 0xff); return; } Class *k = cls_is(o->cls, K.type) ? K.type : o->cls; ca_type(t, b, k); ca_val(t, b, k, k->is_vt ? (void *)(o + 1) : at); return; }
    if (c == K.string) { ca_str(b, *(String *const *)at); return; } if (cls_is(c, K.type)) { Object *o = *(Object *const *)at; if (o) ca_tname(t, b, o); else b1(b, 0xff); return; }
    if (c->kind == K_SZARRAY) { Array *v = *(Array *const *)at; const u32 n = v ? (u32)v->len : ~0u; bn(b, &n, 4); if (v) for (u32 i = 0; i < n; i++) ca_val(t, b, c->elem, v->data + (u64)i * c->elem->vsize); return; } if (!c->is_vt) clr_unsupported("tham số thuộc tính kiểu %s", c->name); bn(b, at, c->vsize);
}
static void ca_arg(ClrThread *t, Buf *b, Class *c, Object **slot) { ca_val(t, b, c, c->is_vt ? (void *)(*slot + 1) : (void *)slot); }
IC(em_blob) { // asm, ctor, args, props, propvals, fields, fieldvals
    Object *ct = A(Object *, 1); Array *av = A(Array *, 2), *ps = A(Array *, 3), *pv = A(Array *, 4), *fs = A(Array *, 5), *fv = A(Array *, 6); Buf b = { 0 }; b1(&b, 1); b1(&b, 0); const i32 n = av ? av->len : 0; Array *pt = NULL; Method *m = NULL;
    if (is_a(ct, "ConstructorBuilder")) pt = OF(ct, "parameters", Array *); else if (is_a(ct, "ConstructorOnTypeBuilderInst")) clr_unsupported("thuộc tính generic của Reflection.Emit"); else { m = OF(ct, "mhandle", Method *); mth_sig(m); }
    for (i32 i = 0; i < n; i++) { Class *c = m ? m->params[i] : obj_class(t, K.object->im, ARR(pt, Object *)[i], NULL); ca_arg(t, &b, c, &ARR(av, Object *)[i]); }
    const u32 np = ps ? (u32)ps->len : 0, nf = fs ? (u32)fs->len : 0, k = np + nf; bn(&b, &k, 2);
    for (u32 i = 0; i < k; i++) {
        const bool pr = i < np; Object *o = pr ? ARR(ps, Object *)[i] : ARR(fs, Object *)[i - np], **v = pr ? &ARR(pv, Object *)[i] : &ARR(fv, Object *)[i - np]; Object *ty = NULL, *nm = NULL; b1(&b, pr ? 0x54 : 0x53); Method *gt = vt_find(o->cls, cls_method(cls_get("System.Reflection", pr ? "PropertyInfo" : "FieldInfo"), pr ? "get_PropertyType" : "get_FieldType", 0)), *gn = vt_find(o->cls, cls_method(cls_get("System.Reflection", "MemberInfo"), "get_Name", 0));
        clr_invoke(t, gt, (u64[]){ (u64)o }, &ty); clr_invoke(t, gn, (u64[]){ (u64)o }, &nm); Class *c = obj_class(t, K.object->im, ty, NULL); ca_type(t, &b, c); ca_str(&b, (String *)nm); ca_arg(t, &b, c, v);
    }
    RET(Array *, bytes_of(t, &b));
}

// ---- DynamicMethod ----
IC(em_dm) {
    Object *volatile dm = A(Object *, 0); Object *ilg = OF(dm, "ilgen", Object *), *own = OF(dm, "owner", Object *), *mo = OF(dm, "module", Object *); Array *pa = OF(dm, "parameters", Array *), *refs = OF(dm, "refs", Array *); if (OF(dm, "mhandle", void *)) return;
    Image *im = perm(sizeof *im); struct Dyn *d = perm(sizeof *d); im->dyn = d; d->dm = true; Image *home = mo ? (is_a(mo, "ModuleBuilder") ? mod_image(mo) : OF(mo, "_impl", Image *)) : NULL; im->name = home ? home->name : "Anonymously Hosted DynamicMethods Assembly"; im->strings = im->us = im->blob = im->guid = (const u8 *)""; im->culture = ""; if (home) { im->asm_obj = assembly_object(t, home); im->mod_obj = mo; } else im->asm_obj = assembly_object(t, corlib); gc_root(&im->asm_obj); gc_root(&im->mod_obj);
    if (refs) d->refs = gch_new(&refs->o, 2); LOCKED(); Method *m = perm(sizeof *m); char *n = str_c(OF(dm, "name", String *)); m->name = perm_str(n); free(n); m->cls = own && type_class(own) ? type_class(own) : K.object; m->im = im; m->flags = M_STATIC | 6; m->slot = -1; m->no_inline = true;
    Buf b = { 0 }; b1(&b, 0); bu(&b, pa ? (u32)pa->len : 0); enc_type(t, &b, OF(dm, "returnType", Object *)); if (pa) for (i32 i = 0; i < pa->len; i++) enc_type(t, &b, ARR(pa, Object *)[i]); u8 *s = perm(b.n + 1); memcpy(s, b.p, b.n); free(b.p); m->sig = s; u32 rva; m->body = put_body(t, im, ilg, NULL, OF(dm, "init_locals", u8), &rva); UNLOCK();
    mth_sig(m); if (clr_pending_type_error()) clr_throw_type_error(t); OF(dm, "mhandle", Method *) = m;
}
#define EM(n) "System.Reflection.Emit." n
const IcEnt ic_emit[] = {
    { EM("AssemblyBuilder::basic_init"), em_asm }, { EM("AssemblyBuilder::UpdateNativeCustomAttributes"), em_nop }, { EM("CustomAttributeBuilder::GetBlob"), em_blob }, { EM("DynamicMethod::create_dynamic_method"), em_dm }, { EM("EnumBuilder::setup_enum_type"), em_enum }, { EM("ModuleBuilder::basic_init"), em_mod }, { EM("ModuleBuilder::set_wrappers_type"), em_nop }, { EM("ModuleBuilder::getUSIndex"), em_str }, { EM("ModuleBuilder::getToken"), em_token }, { EM("ModuleBuilder::getMethodToken"), em_mtoken },
    { EM("ModuleBuilder::RegisterToken"), em_reg }, { EM("ModuleBuilder::GetRegisteredToken"), em_getreg }, { EM("ModuleBuilder::build_metadata"), em_save }, { EM("ModuleBuilder::WriteToFile"), em_save }, { EM("SignatureHelper::get_signature_local"), em_sigloc }, { EM("SignatureHelper::get_signature_field"), em_sigloc }, { EM("TypeBuilder::create_runtime_class"), em_create },
    { NULL, NULL } };
