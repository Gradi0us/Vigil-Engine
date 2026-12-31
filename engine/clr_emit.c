// System.Reflection.Emit: AssemblyBuilder, ModuleBuilder, TypeBuilder, DynamicMethod.
//
// Mỗi ModuleBuilder có một Image dựng trong bộ nhớ: bảng metadata cột 4 byte, chỉ ghi thêm, nằm trong vùng địa chỉ giữ sẵn nên con trỏ không đổi.
// Nhờ vậy phần còn lại của bộ chạy (kiểu, dịch IL, phản chiếu) đọc nó như đọc tệp thật. Hai điểm khác tệp thật:
//   - token có số dòng >= 0x800000 là "token động": tra trong im->dyn ra đối tượng .NET (TypeBuilder, MethodInfo, chuỗi...)
//   - bảng không xếp thứ tự, nên md_find dò thẳng; danh sách trường và phương thức của kiểu có cột đếm riêng
// DynamicMethod có Image nhỏ của riêng nó; token là vị trí (từ 1) trong mảng refs.
#include "clr.h"
#include <sys/mman.h>
#include <time.h>
#define K32(fn, ...) WIN("kernel32", fn, __VA_ARGS__)

extern void cls_ready(Class *c); extern void clr_clear_type_error(void);
#define DYN 0x800000u
enum { DT = 1, DM, DF, DS, DSTR }; // loại đã biết sẵn: kiểu, phương thức, trường, chữ ký, chuỗi
typedef struct { u32 tok; u8 k; void *res; u64 gc; const u8 *va; } Ent; // va: lời gọi vararg, chữ ký chỉ gồm các tham số sau "..."
struct Dyn {
    bool dm, norun; Ent *e; u32 n, cap; i32 *hash; u32 mask; u32 next[T_COUNT * 2]; // bảng token động; norun: AssemblyBuilderAccess không có Run
    Image *home; u32 *mrow, *mtok, mcap; u64 *kk; u32 *kv, kn, kmask;  // DynamicMethod: module chứa nó. Số table_idx của MethodBuilder <-> dòng. Đối tượng đã cấp token
    u32 strings_n, blob_n, body_n; u8 *body;                          // chỗ đã dùng của các heap
    u32 *nf, *nm; u8 *made;                                           // theo dòng TypeDef: số trường, số phương thức, đã CreateType
    u32 na, nma; u8 *pe; u32 pe_n; u64 refs; const u8 *locals; Class *owner;                         // DynamicMethod
};
static void *reserve(size_t n) { void *p = (mmap)(NULL, n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0); if (p == MAP_FAILED) die("clr: hết vùng địa chỉ cho assembly động"); return p; } // (mmap): chỉ mã C đọc, chương trình 32 bit không phải trả 2 GB địa chỉ thấp cho nó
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
    if (d->n == d->cap) { d->cap = d->cap * 2 + 32; d->e = realloc(d->e, d->cap * sizeof *d->e); } d->e[d->n] = (Ent){ tok, k, res, o ? gch_new(o, 2) : 0, NULL }; d->hash[x] = (i32)d->n++;
}
static Ent *ent_get(Image *im, u32 tok) { struct Dyn *d = im->dyn; if (!d->mask) return NULL; for (u32 x = tok * 2654435761u >> 7 & d->mask; d->hash[x] >= 0; x = (x + 1) & d->mask) if (d->e[d->hash[x]].tok == tok) return &d->e[d->hash[x]]; return NULL; }
static bool tok_ref(u32 tok) { const u32 tb = tok >> 24; return tb == T_TYPEREF || tb == T_MEMBERREF || tb == T_TYPESPEC || tb == T_METHODSPEC; } // các bảng này không có dòng thật: đánh số từ 1 như tệp do Mono, .NET dựng
static u32 tok_new(Image *im, u32 table, u8 k, void *res, Object *o) { const u32 tok = table << 24 | (!im->dyn->dm && tok_ref(table << 24) ? 0 : DYN) | ++im->dyn->next[table]; ent_put(im, tok, k, res, o); return tok; }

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
    Class *c = cls_is(o->cls, K.type) && o->cls->im == corlib && !is_a(o, "TypeDelegator") ? type_class(o) : NULL;
    if (!c) { // lớp con của Type do chương trình viết, TypeDelegator: dùng kiểu nằm dưới
        Object *u = NULL, *x = clr_invoke_catch(t, vt_find(o->cls, cls_method(K.type, "get_UnderlyingSystemType", 0)), (u64[]){ (u64)o }, &u); if (!x && u && u != o && u->cls->im == corlib && !is_a(u, "TypeDelegator")) { enc_type(t, b, u); return; }
        clr_type_error("System", "NotSupportedException", "User defined subclasses of System.Type are not yet supported"); c = K.object;
    } enc_class(b, c);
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
        { const u32 want = OF(tb, "table_idx", u32); if (want >= TYPE_ROWS) die("clr: assembly động quá nhiều kiểu"); while (im->t[T_TYPEDEF].rows < want) ROW(T_TYPEDEF, 0, 0, 0, 0, 1, 1); row = want; } // số dòng phải bằng table_idx: token của TypeBuilder tính từ đó
        row_set(im, T_TYPEDEF, row, 0, OF(tb, "attrs", u32)); row_set(im, T_TYPEDEF, row, 1, h_strn(im, n)); row_set(im, T_TYPEDEF, row, 2, h_strn(im, ns)); if (out && out->im == im) { ROW(T_NESTED, row, out->row); im->nest_of[row] = out->row; }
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
    if (is_a(o, "DynamicMethod")) return OF(o, "mhandle", Method *);
    if (o->cls == K.rmethod || o->cls == K.rctor) { // thành viên đã dựng xong, trên thể hiện mở: vẫn phải thế tham số của nơi gọi
        Method *m = OF(o, "mhandle", Method *); if (raw || !m || !g || !m->is_open || im->dyn->dm) return m; Class *c = m->cls->is_open ? cls_inflate(m->cls, g) : m->cls; if (!c) return NULL; Method *d = m->gdef ? m->gdef : m, *n = c == m->cls ? d : mth_on(c, d); if (!m->gdef || !n) return m->ngargs ? m : n;
        Class *v[32]; if (m->ngargs > 32) return NULL; for (u32 i = 0; i < m->ngargs; i++) if (!(v[i] = cls_inflate(m->gargs[i], g))) return NULL; return mth_inst(n, v, m->ngargs);
    }
    clr_unsupported("Reflection.Emit với phương thức %s", o->cls->name);
}
static Field *obj_field(ClrThread *t, Image *im, Object *o, const GCtx *g, bool raw) {
    if (is_a(o, "FieldBuilder")) { Field *f = OF(o, "handle", Field *); if (!f) { not_made(OF(o, "typeb", Object *)); return NULL; } if (!raw && f->cls->is_gdef && g && g->nc == f->cls->ngargs) { Class *c = cls_inst(f->cls, g->c, g->nc); cls_layout(c); return &c->fields[f - f->cls->fields]; } return f; }
    if (is_a(o, "FieldOnTypeBuilderInst")) { Class *c = obj_class(t, im, OF(o, "instantiation", Object *), g); if (!c) return NULL; Field *f = obj_field(t, im, OF(o, "fb", Object *), g, true); if (!f || c == f->cls) return f; if (f->def) f = f->def; cls_layout(c); return &c->fields[f - f->cls->fields]; }
    if (o->cls == K.rfield) { Field *f = OF(o, "fhandle", Field *); if (raw || !f || !g || !f->cls->is_open || im->dyn->dm) return f; Class *c = cls_inflate(f->cls, g); if (!c || c == f->cls) return f; cls_layout(c); return &c->fields[f - f->cls->fields]; }
    clr_unsupported("Reflection.Emit với trường %s", o->cls->name);
}

// ---- cửa cho phần dịch IL: token động -> kiểu, phương thức, trường ----
static Object *dyn_obj(Image *im, u32 tok, Ent **pe) { // NULL nếu không phải token động
    struct Dyn *d = im->dyn; *pe = NULL; if (tok & DYN || (!d->dm && tok_ref(tok))) { Ent *e = ent_get(im, tok); *pe = e; return e && e->gc ? gch_get(e->gc) : NULL; }
    if (d->dm) { Array *v = (Array *)gch_get(d->refs); return v && tok - 1 < (u32)v->len ? ARR(v, Object *)[tok - 1] : NULL; } return NULL;
}
bool dyn_owns(Image *im, u32 tok); bool dyn_owns(Image *im, u32 tok) { return im->dyn && ((tok & DYN) || tok_ref(tok) || im->dyn->dm); }
static void args_made(Class *c) { bool dyn_unmade(Image *, u32); if (c && c->kind == K_INST) for (u32 i = 0; i < c->ngargs; i++) { Class *a = c->gargs[i]; if (a->kind <= K_INST && a->im->dyn) dyn_unmade(a->im, a->row); else args_made(a); } } // nạp thể hiện generic là nạp cả tham số: kiểu chưa CreateType thì báo AppDomain.TypeResolve
Class *dyn_class(Image *im, u32 tok, const GCtx *g); Class *dyn_class(Image *im, u32 tok, const GCtx *g) {
    Ent *e; ClrThread *t = clr_self; Object *o = dyn_obj(im, tok, &e); if (e && e->res) return cls_inflate(e->res, g ? g : none_ctx()); if (!o) { clr_type_error("System", "BadImageFormatException", "Bad type token 0x%08x.", tok); return NULL; }
    Class *c = obj_class(t, im, o, g); return c && c->is_open && g && (tok >> 24 != T_TYPEREF || im->dyn->dm) ? cls_inflate(c, g) : c; // TypeRef: ldtoken List<> giữ nguyên định nghĩa trần
}
Method *dyn_method(Image *im, u32 tok, const GCtx *g); Method *dyn_method(Image *im, u32 tok, const GCtx *g) { Ent *e; Object *o = dyn_obj(im, tok, &e); if (!o) { clr_type_error("System", "BadImageFormatException", "Bad method token 0x%08x.", tok); return NULL; } Method *m = obj_method(clr_self, im, o, g, false); if (m) args_made(m->cls); return m; }
Field *dyn_field(Image *im, u32 tok, const GCtx *g); Field *dyn_field(Image *im, u32 tok, const GCtx *g) { Ent *e; Object *o = dyn_obj(im, tok, &e); if (!o) { clr_type_error("System", "BadImageFormatException", "Bad field token 0x%08x.", tok); return NULL; } Field *f = obj_field(clr_self, im, o, g, false); if (f) args_made(f->cls); return f; }
String *dyn_string(Image *im, u32 tok); String *dyn_string(Image *im, u32 tok) { Ent *e; Object *o = dyn_obj(im, tok, &e); return o && o->cls == K.string ? (String *)o : NULL; }
int dyn_kind(Image *im, u32 tok); int dyn_kind(Image *im, u32 tok) { Ent *e; Object *o = dyn_obj(im, tok, &e); if (e && e->res) return DT; if (!o) return 0; if (cls_is(o->cls, K.type)) return DT; static Class *f; if (!f) f = cls_get("System.Reflection", "FieldInfo"); return cls_is(o->cls, f) ? DF : DM; }
static void mods(ClrThread *t, Image *im, Buf *b, Array *req, Array *opt); static Array *jag(Array *v, i32 i);
static void sig_blob(ClrThread *t, Buf *b, Object *h) { // SignatureHelper
    Array *const rq = OF(h, "modreqs", Array *), *const op = OF(h, "modopts", Array *); Object *const mb = OF(h, "module", Object *);
    const i32 k = OF(h, "type", i32); Array *a = OF(h, "arguments", Array *); const u32 n = a ? (u32)a->len : 0; if (k == 1) { b1(b, 7); bu(b, n); } else if (k == 0) b1(b, 6); else { const u32 cc = OF(h, "callConv", u32), un = OF(h, "unmanagedCallConv", u32); b1(b, (cc & 0x20 ? 0x20 : 0) | (cc & 0x40 ? 0x40 : 0) | (un ? un - 1 ? un : 1 : (cc & 3) == 2 ? 5 : 0)); bu(b, n); enc_type(t, b, OF(h, "returnType", Object *)); }
    for (u32 i = 0; i < n; i++) { if (rq || op) { if (!mb) clr_unsupported("SignatureHelper có modreq/modopt mà không gắn với module"); mods(t, mod_image(mb), b, jag(rq, (i32)i), jag(op, (i32)i)); } enc_type(t, b, ARR(a, Object *)[i]); }
}
const u8 *dyn_sig(Image *im, u32 tok); const u8 *dyn_sig(Image *im, u32 tok) { // chữ ký của calli
    Ent *e; Object *o = dyn_obj(im, tok, &e); if (!o) return NULL; Buf b = { 0 }; if (o->cls == K.a_u1) { Array *v = (Array *)o; bn(&b, v->data, (u32)v->len); } else sig_blob(clr_self, &b, o); u8 *p = perm(b.n + 1); memcpy(p, b.p, b.n); free(b.p); return p;
}
const u8 *dyn_locals(Image *im); const u8 *dyn_locals(Image *im) { return im->dyn->locals; }
// MethodBuilder.GetToken trả số thứ tự lúc khai báo; dòng thật trong bảng chỉ có khi CreateType và nằm liền nhau theo kiểu
static void mrow_set(Image *im, u32 idx, u32 row) { struct Dyn *d = im->dyn; const u32 top = idx > row ? idx : row; if (top >= d->mcap) { const u32 n = top * 2 + 64; u32 *a = calloc(n, 4), *b = calloc(n, 4); if (d->mcap) { memcpy(a, d->mrow, d->mcap * 4ul); memcpy(b, d->mtok, d->mcap * 4ul); } d->mrow = a; d->mtok = b; d->mcap = n; } d->mrow[idx] = row; d->mtok[row] = idx; } // bảng cũ bỏ lại: luồng khác có thể đang đọc
u32 dyn_mtok(Image *im, u32 row) { struct Dyn *d = im->dyn; return !d->dm && row < d->mcap && d->mtok[row] ? d->mtok[row] : row; }
u32 dyn_utok(Image *im, u32 tok) { struct Dyn *d = im->dyn; if (d->dm || tok >> 24 != T_METHOD || tok & DYN) return tok; const u32 i = tok & 0xffffff; return i < d->mcap && d->mrow[i] ? 0x06000000u | d->mrow[i] : 0x06fffffeu; } // token người dùng đưa vào -> token theo dòng
bool dyn_norun(Image *im) { return im->dyn && im->dyn->norun; }
Image *dyn_home(Image *im) { return im->dyn && im->dyn->dm ? im->dyn->home : im; }
bool dyn_unmade(Image *im, u32 row); bool dyn_unmade(Image *im, u32 row) { // chưa CreateType: cho chương trình cơ hội tạo nó qua AppDomain.TypeResolve
    if (im->dyn->dm || im->dyn->made[row]) return false; ClrThread *t = clr_self; if (!t || !t->fr) return true;
    char b[800]; clr_type_resolve(t, cls_fullname(cls_typedef(im, row), b, sizeof b, 0)); return !im->dyn->made[row];
}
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
static bool attr_vis(Image *im, Object *cab) { // như Mono: thuộc tính mà kiểu không nhìn thấy được từ module này thì bỏ
    Object *k = OF(cab, "ctor", Object *); if (k->cls != K.rctor) return true; Class *c = OF(k, "mhandle", Method *)->cls; if (c->kind == K_INST) c = c->gdef; const u32 v = c->flags & 7; return c->im == im || v == 1 || v == 2;
}
static void attrs_add(Image *im, u32 parent, Array *v) { // CustomAttributeBuilder[]
    if (v) for (i32 i = 0; i < v->len; i++) { Object *c = ARR(v, Object *)[i]; if (!c || !attr_vis(im, c)) continue; Array *d = OF(c, "data", Array *); ROW(T_CUSTOMATTR, parent, (tok_new(im, T_MEMBERREF, DM, NULL, OF(c, "ctor", Object *)) & 0xffffff) << 3 | 3, h_blob(im, d->data, (u32)d->len)); }
}
static void attrs_sync(Image *im, u32 parent, Array *v, u32 *done) { // AssemblyBuilder, ModuleBuilder: thuộc tính thêm lúc nào cũng được
    LOCKED(); if (v && (u32)v->len > *done) { const u32 r0 = im->t[T_CUSTOMATTR].rows; (void)r0; for (u32 i = *done; i < (u32)v->len; i++) { Object *c = ARR(v, Object *)[i]; if (!c || !attr_vis(im, c)) continue; Array *d = OF(c, "data", Array *); ROW(T_CUSTOMATTR, parent, (tok_new(im, T_MEMBERREF, DM, NULL, OF(c, "ctor", Object *)) & 0xffffff) << 3 | 3, h_blob(im, d->data, (u32)d->len)); } *done = (u32)v->len; } UNLOCK();
}
bool dyn_attr_parent(Object *o, Image **im, u32 *coded); bool dyn_attr_parent(Object *o, Image **im, u32 *coded) {
    if (is_a(o, "AssemblyBuilder")) { *im = OF(o, "_mono_assembly", Image *); *coded = 1 << 5 | 14; attrs_sync(*im, *coded, OF(o, "cattrs", Array *), &(*im)->dyn->na); return true; }
    if (is_a(o, "ModuleBuilder")) { *im = mod_image(o); *coded = 1 << 5 | 7; attrs_sync(*im, *coded, OF(o, "cattrs", Array *), &(*im)->dyn->nma); return true; }
    if (is_a(o, "MethodBuilder") || is_a(o, "ConstructorBuilder")) { Method *m = OF(o, "mhandle", Method *); if (!m) return false; *im = m->im; *coded = m->row << 5; return true; }
    if (is_a(o, "TypeBuilder") || is_a(o, "EnumBuilder")) { Class *c = shell(clr_self, is_a(o, "EnumBuilder") ? OF(o, "_tb", Object *) : o); *im = c->im; *coded = c->row << 5 | 3; return true; }
    if (is_a(o, "FieldBuilder")) { Field *f = OF(o, "handle", Field *); if (!f) return false; *im = f->cls->im; *coded = f->row << 5 | 1; return true; }
    return false;
}
static void const_add(Image *im, u32 parent, Object *v) {
    if (!v) return; u8 et = ET_CLASS; u32 z = 0; const u8 *p = (u8 *)&z; u32 n = 4; Class *c = v->cls; if (c == K.string) { et = ET_STRING; p = (u8 *)((String *)v)->ch; n = 2 * (u32)((String *)v)->len; } else if (c->is_vt) { if (c->is_enum) c = c->elem; et = c->et; p = (u8 *)(v + 1); n = c->vsize; } ROW(T_CONSTANT, et, parent, h_blob(im, p, n));
}
static void marsh_add(Image *im, u32 parent, Object *m) {
    if (!m) return; Buf b = { 0 }; const u32 k = OF(m, "t", u32); b1(&b, k); if (k == 0x17 || k == 0x1e) { bu(&b, OF(m, "count", u32)); if (k == 0x1e && OF(m, "tbase", u32) < 0x50) b1(&b, OF(m, "tbase", u32)); } else if (k == 0x2a) { b1(&b, OF(m, "tbase", u32)); if (OF(m, "has_size", u8)) { bu(&b, OF(m, "param_num", u32) == ~0u ? 0 : OF(m, "param_num", u32)); bu(&b, OF(m, "count", u32)); } } ROW(T_FIELDMARSHAL, parent, h_blob(im, b.p, b.n)); free(b.p);
}
// như SignatureHelper của .NET: modopt trước, modreq sau, theo đúng thứ tự đưa vào; bên đọc (mods_of) liệt kê ngược lại
static void mods(ClrThread *t, Image *im, Buf *b, Array *req, Array *opt) { for (int k = 2; k--;) { Array *v = k ? opt : req; if (v) for (i32 i = 0; i < v->len; i++) { b1(b, k ? ET_CMOD_OPT : ET_CMOD_REQD); bu(b, type_coded(t, im, ARR(v, Object *)[i])); } } }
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
    Object *volatile tb = A(Object *, 0); if (OF(tb, "table_idx", u32) == 0xffffff) { RET(Object *, type_object(t, K.object)); return; } Class *c = shell(t, tb); Image *im = c->im; struct Dyn *d = im->dyn; const u32 row = c->row; LOCKED(); if (d->made[row] && row != 1) { UNLOCK(); RET(Object *, type_object(t, c)); return; }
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
        const u32 r_ = ROW(T_FIELD, at, h_strn(im, OF(f, "name", String *)), h_blob(im, b.p, b.n)); free(b.p); const_add(im, r_ << 2, dv); marsh_add(im, r_ << 1, mi); attrs_add(im, r_ << 5 | 1, OF(f, "cattrs", Array *)); if (OF(f, "offset", i32) >= 0) ROW(T_FIELDLAYOUT, OF(f, "offset", u32), r_); if (rv) { u32 rva; u8 *q = body_room(im, (u32)rv->len + 8, &rva); memcpy(q, &rv->len, 4); memcpy(q + 8, rv->data, (size_t)rv->len); ROW(T_FIELDRVA, rva + 8, r_); }
    }
    d->nf[row] = nf; for (u32 i = 0; i < nc; i++) mrow_set(im, OF(ARR(cs, Object *)[i], "table_idx", u32), add_method(t, im, ARR(cs, Object *)[i], true)); for (u32 i = 0; i < nm; i++) mrow_set(im, OF(ARR(ms, Object *)[i], "table_idx", u32), add_method(t, im, ARR(ms, Object *)[i], false)); d->nm[row] = nc + nm;
    for (u32 i = 0; i < nm; i++) { Object *m = ARR(ms, Object *)[i]; Array *ov = OF(m, "override_methods", Array *); if (ov) for (i32 k = 0; k < ov->len; k++) ROW(T_METHODIMPL, row, (m0 + nc + i) << 1, (tok_new(im, T_MEMBERREF, DM, NULL, ARR(ov, Object *)[k]) & 0xffffff) << 1 | 1); }
    Array *ps = OF(tb, "properties", Array *), *es = OF(tb, "events", Array *);
#define MROW(m) ({ Object *q_ = (m); u32 z_ = 0; for (u32 y_ = 0; q_ && y_ < nm; y_++) if (ARR(ms, Object *)[y_] == q_) z_ = m0 + nc + y_; z_; })
    if (ps && ps->len) { ROW(T_PROPMAP, row, im->t[T_PROPERTY].rows + 1); for (i32 i = 0; i < ps->len; i++) { Object *q = ARR(ps, Object *)[i]; Array *pp = OF(q, "parameters", Array *); Object *gm = OF(q, "get_method", Object *), *sm = OF(q, "set_method", Object *), *any = gm ? gm : sm; Buf b = { 0 }; b1(&b, 8 | (any && !(OF(any, "attrs", u32) & M_STATIC) ? 0x20 : 0)); bu(&b, pp ? (u32)pp->len : 0); enc_type(t, &b, OF(q, "type", Object *)); if (pp) for (i32 k = 0; k < pp->len; k++) enc_type(t, &b, ARR(pp, Object *)[k]); Object *dv = OF(q, "def_value", Object *);
        const u32 r_ = ROW(T_PROPERTY, OF(q, "attrs", u32) | (dv ? 0x1000 : 0), h_strn(im, OF(q, "name", String *)), h_blob(im, b.p, b.n)); free(b.p); const_add(im, r_ << 2 | 2, dv); attrs_add(im, r_ << 5 | 9, OF(q, "cattrs", Array *)); u32 mr; if ((mr = MROW(gm))) ROW(T_METHODSEM, 2, mr, r_ << 1 | 1); if ((mr = MROW(sm))) ROW(T_METHODSEM, 1, mr, r_ << 1 | 1); } }
    if (es && es->len) { ROW(T_EVENTMAP, row, im->t[T_EVENT].rows + 1); for (i32 i = 0; i < es->len; i++) { Object *q = ARR(es, Object *)[i]; const u32 r_ = ROW(T_EVENT, OF(q, "attrs", u32), h_strn(im, OF(q, "name", String *)), type_coded(t, im, OF(q, "type", Object *))); attrs_add(im, r_ << 5 | 10, OF(q, "cattrs", Array *)); u32 mr; if ((mr = MROW(OF(q, "add_method", Object *)))) ROW(T_METHODSEM, 8, mr, r_ << 1); if ((mr = MROW(OF(q, "remove_method", Object *)))) ROW(T_METHODSEM, 0x10, mr, r_ << 1); if ((mr = MROW(OF(q, "raise_method", Object *)))) ROW(T_METHODSEM, 0x20, mr, r_ << 1); } }
    d->made[row] = 1; cls_members(c); for (u32 i = 0; i < nc; i++) OF(ARR(cs, Object *)[i], "mhandle", Method *) = &c->methods[i]; for (u32 i = 0; i < nm; i++) OF(ARR(ms, Object *)[i], "mhandle", Method *) = &c->methods[nc + i];
    for (u32 i = 0; i < nm; i++) { Array *g = OF(ARR(ms, Object *)[i], "generic_params", Array *); Method *m = &c->methods[nc + i]; if (g) for (i32 k = 0; k < g->len; k++) { Object *x = ARR(g, Object *)[k]; Class *v = m->gargs[k]; v->gpar_flags = OF(x, "attrs", u32); Object *bt = OF(x, "base_type", Object *); Array *ic = OF(x, "iface_constraints", Array *); if (bt) ROW(T_GENPARAMCON, v->gpar_row, type_coded(t, im, bt)); if (ic) for (i32 q = 0; q < ic->len; q++) ROW(T_GENPARAMCON, v->gpar_row, type_coded(t, im, ARR(ic, Object *)[q])); } }
    cls_layout(c);
    if (c->parent == K.enum_) { u32 k = 0; Field *v = NULL; for (u32 i = 0; i < c->nfields; i++) if (!(c->fields[i].flags & F_STATIC)) k++, v = &c->fields[i]; const char *e = NULL; if (k != 1) e = "an enum must have exactly one instance field"; else if ((c->flags & 0x18) != 0) e = "an enum must have automatic layout"; else if (v->type && !(v->type->im == corlib && v->type->et >= ET_BOOLEAN && v->type->et <= ET_U8) && !(v->type->et == ET_I || v->type->et == ET_U) && !v->type->is_enum) e = "an enum must have an integral underlying type"; if (e) { d->made[row] = 0; UNLOCK(); clr_throw_new(t, "System", "TypeLoadException", "Could not load type '%s': %s.", c->name, e); } }
    for (u32 i = 0; i < nf && i < c->nfields; i++) OF(ARR(fs, Object *)[i], "handle", Field *) = &c->fields[i]; UNLOCK(); if (clr_pending_type_error()) clr_throw_type_error(t);
    cls_vtable(c); if (clr_pending_type_error()) clr_throw_type_error(t); RET(Object *, type_object(t, c));
}

// ---- assembly và module ----
IC(em_asm) {
    Object *ab = A(Object *, 0); char *n = str_c(OF(ab, "name", String *)); Image *im = dyn_image(n); free(n); String *v = OF(ab, "version", String *); if (v) { char *s = str_c(v); unsigned x[4] = { 0 }; sscanf(s, "%u.%u.%u.%u", x, x + 1, x + 2, x + 3); for (int i = 0; i < 4; i++) im->ver[i] = (u16)x[i]; free(s); }
    if (OF(ab, "culture", String *)) { char *q = str_c(OF(ab, "culture", String *)); im->culture = perm_str(q); free(q); } { Array *k = OF(ab, "public_key", Array *); if (k && k->len > 16) { public_key_token(k->data, (u32)k->len, im->token); im->has_token = true; } }
    { const u32 ac = OF(ab, "access", u32); im->dyn->norun = !(ac & 1); im->refonly = ac == 6; }
    OF(ab, "_mono_assembly", Image *) = im; gc_root(&im->asm_obj); im->asm_obj = ab; im->dom = dom_cur(); extern void image_link(Image *); LOCKED(); image_link(im); UNLOCK();
}
IC(em_mod) { Object *mb = A(Object *, 0), *ab = OF(mb, "assemblyb", Object *); Image *im = OF(ab, "_mono_assembly", Image *); LOCKED(); if (im->mod_obj) { Image *n = dyn_image(im->name); n->dyn->norun = im->dyn->norun; n->refonly = im->refonly; n->dom = im->dom; n->asm_obj = im->asm_obj; gc_root(&n->asm_obj); memcpy(n->ver, im->ver, sizeof n->ver); im = n; } gc_root(&im->mod_obj); im->mod_obj = mb; UNLOCK(); OF(mb, "_impl", Image *) = im; }
IC(em_nop) {}
IC(em_str) { Object *mb = A(Object *, 0), *s = A(Object *, 1); LOCKED(); const u32 k = tok_new(mod_image(mb), 0x70, DSTR, NULL, s); UNLOCK(); RET(u32, k); }
static u32 obj_token(Object *mb, Object *o, bool open) { // open: kiểu generic trần là thể hiện trên chính tham số của nó (mọi lệnh trừ ldtoken)
    Image *im = mod_image(mb); u32 tb = T_MEMBERREF; struct Dyn *d = im->dyn; const void *key = NULL; if (o->cls == K.rtype) { Class *c = type_class(o); key = c; const bool def = c->kind == K_DEF && !(open && c->is_gdef); if (def && c->im == im) return 0x02000000u | c->row; tb = def ? T_TYPEREF : T_TYPESPEC; } else if (cls_is(o->cls, K.type)) tb = T_TYPESPEC; else if (o->cls == K.rmethod || o->cls == K.rctor) key = OF(o, "mhandle", void *); else if (o->cls == K.rfield) key = OF(o, "fhandle", void *);
    if (tb != T_MEMBERREF) ; else if (is_a(o, "SignatureHelper")) tb = T_SIGNATURE; else if (o->cls == K.rmethod && OF(o, "mhandle", Method *)->ngargs) tb = T_METHODSPEC; LOCKED(); u32 k = 0, x = 0; const u64 kk = (u64)key << 1 | (tb == T_TYPESPEC); // cùng một thành viên thì cùng một token
    if (key) { if (d->kn * 2 >= d->kmask) { const u32 m = d->kmask ? d->kmask * 2 + 1 : 63; u64 *a = calloc(m + 1ul, 8); u32 *b = calloc(m + 1ul, 4); for (u32 i = 0; d->kmask && i <= d->kmask; i++) if (d->kk[i]) { u32 y = (u32)(d->kk[i] * 0x9e3779b97f4a7c15ull >> 32) & m; while (a[y]) y = (y + 1) & m; a[y] = d->kk[i]; b[y] = d->kv[i]; } free(d->kk); free(d->kv); d->kk = a; d->kv = b; d->kmask = m; }
        x = (u32)(kk * 0x9e3779b97f4a7c15ull >> 32) & d->kmask; while (d->kk[x] && d->kk[x] != kk) x = (x + 1) & d->kmask; if (d->kk[x]) k = d->kv[x]; }
    if (!k) { k = tok_new(im, tb, 0, NULL, o); if (key) { d->kk[x] = kk; d->kv[x] = k; d->kn++; } } UNLOCK(); return k;
}
IC(em_token) { if (!A(Object *, 1)) throw_argnull(t, "obj"); RET(u32, obj_token(A(Object *, 0), A(Object *, 1), A(u8, 2))); }
const u8 *dyn_vasig(Image *im, u32 tok) { Ent *e = ent_get(im, tok); return e ? e->va : NULL; }
IC(em_mtoken) {
    Array *v = A(Array *, 2); Object *o = A(Object *, 1); if (!o) throw_argnull(t, "method");
    if (v && v->len) { // EmitCall kèm kiểu của các tham số thêm: mỗi nơi gọi một token
        Image *im = mod_image(A(Object *, 0)); Buf b = { 0 }; b1(&b, 5); bu(&b, (u32)v->len); b1(&b, ET_SENTINEL); LOCKED(); for (i32 i = 0; i < v->len; i++) enc_type(t, &b, ARR(v, Object *)[i]); u8 *s = perm(b.n + 1); memcpy(s, b.p, b.n); free(b.p); const u32 k = tok_new(im, T_MEMBERREF, 0, NULL, o); ent_get(im, k)->va = s; UNLOCK(); if (clr_pending_type_error()) clr_throw_type_error(t); RET(u32, k); return;
    }
 RET(u32, obj_token(A(Object *, 0), A(Object *, 1), true)); }
IC(em_reg) { Object *mb = A(Object *, 0), *o = A(Object *, 1); const u32 k = A(u32, 2); LOCKED(); ent_put(mod_image(mb), k, 0, NULL, o); UNLOCK(); }
IC(em_getreg) { Ent *e = ent_get(mod_image(A(Object *, 0)), A(u32, 1)); RET(Object *, e && e->gc ? gch_get(e->gc) : NULL); }
// ---- AssemblyBuilder.Save: đổi Image trong bộ nhớ thành tệp PE ----
// Dòng TypeDef giữ nguyên số; trường, phương thức, tham số, tham số generic được đánh số lại cho đúng thứ tự chuẩn.
// Token động và ET_INTERNAL trong chữ ký đổi thành TypeRef, MemberRef, TypeSpec... của tệp mới.
static void te(ClrThread *t) { if (clr_pending_type_error()) { UNLOCK(); clr_throw_type_error(t); } } // em_save đang giữ khoá đúng một lần
typedef struct { u32 *v; u32 n, cap; } Tab;
typedef struct { u64 *k; u32 *v; u32 n, mask; } Map;
typedef struct { ClrThread *t; Image *im; Tab tb[T_GENPARAMCON + 1]; Buf str, blob, us, guid, code, res; Map mstr, mblob, mptr, mus; u32 *fm, *mm, *pm, *gm; u32 base; bool main; } Sv;
static u32 *map_at(Map *m, u64 key) { // 0: chưa có
    if (m->n * 2 >= m->mask) { const u32 q = m->mask ? m->mask * 2 + 1 : 255; u64 *k = calloc(q + 1, 8); u32 *v = calloc(q + 1, 4); for (u32 i = 0; m->mask && i <= m->mask; i++) if (m->k[i]) { u32 x = (u32)(m->k[i] * 0x9e3779b97f4a7c15ull >> 32) & q; while (k[x]) x = (x + 1) & q; k[x] = m->k[i]; v[x] = m->v[i]; } free(m->k); free(m->v); m->k = k; m->v = v; m->mask = q; }
    u32 x = (u32)(key * 0x9e3779b97f4a7c15ull >> 32) & m->mask; while (m->k[x] && m->k[x] != key) x = (x + 1) & m->mask; if (!m->k[x]) { m->k[x] = key; m->n++; } return &m->v[x];
}
static u64 hash64(const u8 *p, size_t n) { u64 h = 0xcbf29ce484222325ull ^ n; for (size_t i = 0; i < n; i++) h = (h ^ p[i]) * 0x100000001b3ull; h ^= h >> 29; h *= 0xbf58476d1ce4e5b9ull; return h | 1; }
#define SROW(tbl, ...) sv_row(S, tbl, (u32[9]){ __VA_ARGS__ })
static u32 sv_row(Sv *S, int tb, const u32 *v) { Tab *q = &S->tb[tb]; if (q->n == q->cap) { q->cap = q->cap * 2 + 16; q->v = realloc(q->v, q->cap * 36ul); } memcpy(q->v + 9ul * q->n, v, 36); return ++q->n; }
static u32 sv_str(Sv *S, const char *s) { if (!*s) return 0; const size_t n = strlen(s) + 1; u64 h = hash64((const u8 *)s, n); for (;; h += 2) { u32 *at = map_at(&S->mstr, h); if (*at && !strcmp((char *)S->str.p + *at, s)) return *at; if (!*at) { *at = S->str.n; bn(&S->str, s, (u32)n); return *at; } } }
static u32 sv_sobj(Sv *S, String *s) { if (!s) return 0; char *c = str_c(s); const u32 k = sv_str(S, c); free(c); return k; }
static u32 sv_blob(Sv *S, const u8 *p, u32 n) { if (!n) return 0; Buf b = { 0 }; bu(&b, n); bn(&b, p, n); u64 h = hash64(b.p, b.n); for (;; h += 2) { u32 *at = map_at(&S->mblob, h); if (*at && *at + b.n <= S->blob.n && !memcmp(S->blob.p + *at, b.p, b.n)) { free(b.p); return *at; } if (!*at) { *at = S->blob.n; bn(&S->blob, b.p, b.n); free(b.p); return *at; } } }
static u32 sv_bufblob(Sv *S, Buf *b) { const u32 k = sv_blob(S, b->p, b->n); free(b->p); return k; }
static u32 sv_us(Sv *S, String *s) { const u32 n = (u32)s->len; u64 h = hash64((const u8 *)s->ch, 2ul * n); u32 *at = map_at(&S->mus, h); if (*at) { const u8 *q = S->us.p + *at; const u32 k = sig_u(&q); if (k == 2 * n + 1 && !memcmp(q, s->ch, 2ul * n)) return 0x70000000u | *at; } const u32 r = S->us.n; *at = r; bu(&S->us, 2 * n + 1); bn(&S->us, s->ch, 2 * n); u8 f = 0; for (u32 i = 0; i < n; i++) { const u16 c = s->ch[i]; if (c >> 8 || (c >= 1 && c <= 8) || (c >= 0xe && c <= 0x1f) || c == 0x27 || c == 0x2d || c == 0x7f) f = 1; } b1(&S->us, f); return 0x70000000u | r; }
static u32 sv_asmref(Sv *S, Image *im) { u32 *at = map_at(&S->mptr, (u64)im); if (*at) return *at; Buf b = { 0 }; if (im->has_token) bn(&b, im->token, 8); const u32 tk = b.n ? sv_bufblob(S, &b) : 0; const u32 r = SROW(T_ASMREF, im->ver[0], im->ver[1], im->ver[2], im->ver[3], 0, tk, sv_str(S, im->name), sv_str(S, im->culture ? im->culture : "")); *map_at(&S->mptr, (u64)im) = r; return r; }
static u32 sv_modref(Sv *S, const char *n) { for (u32 i = 0; i < S->tb[T_MODULEREF].n; i++) if (!strcmp((char *)S->str.p + S->tb[T_MODULEREF].v[9 * i], n)) return i + 1; return SROW(T_MODULEREF, sv_str(S, n)); }
static u32 sv_typeref(Sv *S, Class *c) {
    u32 *at = map_at(&S->mptr, (u64)c); if (*at) return *at; u32 scope; if (c->nest) scope = sv_typeref(S, c->nest) << 2 | 3; else if (c->im->dyn && c->im->asm_obj == S->im->asm_obj && c->im->mod_obj) { char *n = str_c(OF(c->im->mod_obj, "fqname", String *)); scope = sv_modref(S, n) << 2 | 1; free(n); } else scope = sv_asmref(S, c->im) << 2 | 2;
    const u32 r = SROW(T_TYPEREF, scope, sv_str(S, md_name(c->im, T_TYPEDEF, c->row, 1)), sv_str(S, md_name(c->im, T_TYPEDEF, c->row, 2))); *map_at(&S->mptr, (u64)c) = r; return r;
}
static void sv_type(Sv *S, Buf *b, Class *c);
static u32 sv_spec(Sv *S, Class *c) { u32 *at = map_at(&S->mptr, (u64)c ^ 1ull << 62); if (*at) return *at; Buf b = { 0 }; sv_type(S, &b, c); const u32 r = SROW(T_TYPESPEC, sv_bufblob(S, &b)); *map_at(&S->mptr, (u64)c ^ 1ull << 62) = r; return r; }
static u32 sv_coded(Sv *S, Class *c, bool open) { // TypeDefOrRef; open: kiểu generic trần, không thay bằng thể hiện trên chính tham số của nó
    if (c->kind == K_DEF && (open || !c->is_gdef)) return c->im == S->im ? c->row << 2 : sv_typeref(S, c) << 2 | 1; return sv_spec(S, c) << 2 | 2;
}
static void sv_type(Sv *S, Buf *b, Class *c) {
    switch (c->kind) {
        case K_SZARRAY: b1(b, ET_SZARRAY); sv_type(S, b, c->elem); return; case K_PTR: b1(b, ET_PTR); sv_type(S, b, c->elem); return; case K_BYREF: b1(b, ET_BYREF); sv_type(S, b, c->elem); return;
        case K_MDARRAY: b1(b, ET_ARRAY); sv_type(S, b, c->elem); bu(b, c->rank); bu(b, 0); bu(b, c->rank); for (int i = 0; i < c->rank; i++) bu(b, 0); return;
        case K_VAR: b1(b, ET_VAR); bu(b, c->gpar_index); return; case K_MVAR: b1(b, ET_MVAR); bu(b, c->gpar_index); return;
        case K_FNPTR: clr_unsupported("con trỏ hàm trong AssemblyBuilder.Save");
    }
    Class *d = c->kind == K_INST ? c->gdef : c; cls_layout(d); if (c->kind == K_INST || c->is_gdef) { b1(b, ET_GENERICINST); b1(b, d->is_vt ? ET_VALUETYPE : ET_CLASS); bu(b, sv_coded(S, d, true)); bu(b, c->ngargs); for (u32 i = 0; i < c->ngargs; i++) sv_type(S, b, c->gargs[i]); return; }
    if (d->im == corlib && d->et != ET_CLASS && d->et != ET_VALUETYPE && d->et && !d->is_enum && d->kind == K_DEF) { b1(b, d->et); return; } b1(b, d->is_vt ? ET_VALUETYPE : ET_CLASS); bu(b, sv_coded(S, d, true));
}
static void sv_msig(Sv *S, Buf *b, Image *si, const u8 **p);
static void sv_sig(Sv *S, Buf *b, Image *si, const u8 **p) { // một kiểu trong chữ ký của si
    const u8 e = *(*p)++; Class *c;
    switch (e) {
        case ET_INTERNAL: memcpy(&c, *p, 8); *p += 8; sv_type(S, b, c); return;
        case ET_CMOD_REQD: case ET_CMOD_OPT: c = cls_token(si, tok_typedefref(sig_u(p)), NULL); te(S->t); b1(b, e); bu(b, sv_coded(S, c, false)); sv_sig(S, b, si, p); return;
        case ET_PTR: case ET_BYREF: case ET_SZARRAY: case ET_PINNED: case ET_SENTINEL: b1(b, e); sv_sig(S, b, si, p); return;
        case ET_ARRAY: { b1(b, e); sv_sig(S, b, si, p); const u32 rk = sig_u(p), ns = sig_u(p); bu(b, rk); bu(b, ns); for (u32 i = 0; i < ns; i++) bu(b, sig_u(p)); const u32 nl = sig_u(p); bu(b, nl ? nl : rk); for (u32 i = 0; i < nl; i++) bu(b, sig_u(p)); if (!nl) for (u32 i = 0; i < rk; i++) bu(b, 0); return; }
        case ET_VAR: case ET_MVAR: b1(b, e); bu(b, sig_u(p)); return;
        case ET_CLASS: case ET_VALUETYPE: c = cls_token(si, tok_typedefref(sig_u(p)), NULL); te(S->t); b1(b, e); bu(b, sv_coded(S, c, true)); return;
        case ET_GENERICINST: { const u8 k = *(*p)++; if (k == ET_INTERNAL) { memcpy(&c, *p, 8); *p += 8; } else { c = cls_token(si, tok_typedefref(sig_u(p)), NULL); te(S->t); } cls_layout(c); b1(b, e); b1(b, c->is_vt ? ET_VALUETYPE : ET_CLASS); bu(b, sv_coded(S, c, true)); const u32 n = sig_u(p); bu(b, n); for (u32 i = 0; i < n; i++) sv_sig(S, b, si, p); return; }
        case ET_FNPTR: b1(b, e); sv_msig(S, b, si, p); return;
        default: b1(b, e);
    }
}
static void sv_msig(Sv *S, Buf *b, Image *si, const u8 **p) { // cả chữ ký trường, biến, thuộc tính
    const u8 cc = *(*p)++, k = cc & 15; b1(b, cc); if (k == 6) { sv_sig(S, b, si, p); return; } if (cc & 0x10 && k != 10) bu(b, sig_u(p)); u32 n = sig_u(p); bu(b, n); if (k != 7 && k != 10) n++; while (n--) sv_sig(S, b, si, p);
}
static u32 sv_sigblob(Sv *S, Image *si, const u8 *p) { Buf b = { 0 }; sv_msig(S, &b, si, &p); return sv_bufblob(S, &b); }
static u32 sv_parent(Sv *S, Class *c) { return c->kind == K_DEF && !c->is_gdef ? c->im == S->im ? c->row << 3 : sv_typeref(S, c) << 3 | 1 : sv_spec(S, c) << 3 | 4; } // MemberRefParent
static u32 sv_method(Sv *S, Method *m) { // token
    if (m->gdef) { u32 *at = map_at(&S->mptr, (u64)m ^ 1ull << 61); if (*at) return *at; const u32 k = sv_method(S, m->gdef); Buf b = { 0 }; b1(&b, 10); bu(&b, m->ngargs); for (u32 i = 0; i < m->ngargs; i++) sv_type(S, &b, m->gargs[i]); const u32 r = 0x2b000000u | SROW(T_METHODSPEC, (k & 0xffffff) << 1 | (k >> 24 == T_MEMBERREF), sv_bufblob(S, &b)); *map_at(&S->mptr, (u64)m ^ 1ull << 61) = r; return r; }
    Class *c = m->cls; if (c->kind == K_DEF && c->im == S->im && !c->is_gdef) return 0x06000000u | S->mm[m->row]; u32 *at = map_at(&S->mptr, (u64)m); if (*at) return *at; u32 sg;
    if (c->kind == K_SZARRAY || c->kind == K_MDARRAY) { mth_sig(m); Buf b = { 0 }; b1(&b, 0x20); bu(&b, m->nparams); if (m->ret->st == S_VOID) b1(&b, ET_VOID); else sv_type(S, &b, !strcmp(m->name, "Get") ? c->elem : m->ret); for (int i = 0; i < m->nparams; i++) sv_type(S, &b, m->params[i]); sg = sv_bufblob(S, &b); } else sg = sv_sigblob(S, m->im, m->sig ? m->sig : md_blob(m->im, md(m->im, T_METHOD, m->row, 4), NULL));
    const u32 par = sv_parent(S, c), r = 0x0a000000u | SROW(T_MEMBERREF, par, sv_str(S, m->name), sg); *map_at(&S->mptr, (u64)m) = r; return r;
}
static u32 sv_field(Sv *S, Field *f) { Class *c = f->cls; if (c->kind == K_DEF && c->im == S->im && !c->is_gdef) return 0x04000000u | S->fm[f->row]; u32 *at = map_at(&S->mptr, (u64)f); if (*at) return *at; Image *si = (c->kind == K_INST ? c->gdef : c)->im; const u32 sg = sv_sigblob(S, si, md_blob(si, md(si, T_FIELD, f->row, 2), NULL)), par = sv_parent(S, c), r = 0x0a000000u | SROW(T_MEMBERREF, par, sv_str(S, f->name), sg); *map_at(&S->mptr, (u64)f) = r; return r; }
static u32 sv_ctype(Sv *S, u32 v, bool open) { if (!v) return 0; Class *c = cls_token(S->im, tok_typedefref(v), NULL); te(S->t); return sv_coded(S, c, open); } // cột TypeDefOrRef cũ -> mới
static u32 sv_mtok(Sv *S, u32 tok) { if (tok >> 24 == T_METHOD && !(tok & DYN) && !ent_get(S->im, tok)) return 0x06000000u | S->mm[tok & 0xffffff]; Method *m = NULL; Ent *e; Object *o = dyn_obj(S->im, tok, &e); if (o) m = obj_method(S->t, S->im, o, NULL, true); te(S->t); if (!m) clr_throw_new(S->t, "System", "BadImageFormatException", "Bad method token 0x%08x.", tok);
    const u8 *va = tok & DYN || tok_ref(tok) ? dyn_vasig(S->im, tok) : NULL; if (!va) return sv_method(S, m);
    Buf a = { 0 }, b = { 0 }; const u8 *p = m->sig ? m->sig : md_blob(m->im, md(m->im, T_METHOD, m->row, 4), NULL); sv_msig(S, &a, m->im, &p); p = a.p; const u8 cc = *p++; const u32 n = sig_u(&p); va++; const u32 x = sig_u(&va); va++; // chữ ký ở nơi gọi: tham số cố định, dấu ngăn, tham số thêm
    b1(&b, cc); bu(&b, n + x); bn(&b, p, (u32)(a.n - (p - a.p))); b1(&b, ET_SENTINEL); for (u32 i = 0; i < x; i++) sv_sig(S, &b, S->im, &va); free(a.p); const u32 par = sv_parent(S, m->cls); return 0x0a000000u | SROW(T_MEMBERREF, par, sv_str(S, m->name), sv_bufblob(S, &b)); }
static u32 sv_token(Sv *S, u32 tok, u32 op) {
    static const u8 tt[3] = { T_TYPEDEF, T_TYPEREF, T_TYPESPEC }; const u32 tb = tok >> 24; Image *im = S->im; if (tb == 0x70) { String *s = dyn_string(im, tok); return s ? sv_us(S, s) : tok; }
    if (op == 0x29 || ({ Ent *e; Object *o = dyn_obj(im, tok, &e); o && is_a(o, "SignatureHelper"); })) { const u8 *q = dyn_sig(im, tok); if (!q) return tok; return 0x11000000u | SROW(T_SIGNATURE, sv_sigblob(S, im, q)); }
    if (!(tok & DYN) && !ent_get(im, tok)) { if (tb == T_METHOD) return 0x06000000u | S->mm[tok & 0xffffff]; if (tb == T_FIELD) return 0x04000000u | S->fm[tok & 0xffffff]; return tok; }
    const int k = dyn_kind(im, tok); if (k == DT) { Class *c = dyn_class(im, tok, NULL); te(S->t); const u32 v = sv_coded(S, c, op == 0xd0); return (u32)tt[v & 3] << 24 | v >> 2; }
    if (k == DF) { Field *f = dyn_field(im, tok, NULL); te(S->t); return sv_field(S, f); }
    const u32 mk = sv_mtok(S, tok); if (op != 0x28 && op != 0x6f) return mk;
    { Ent *e; Object *o = dyn_obj(im, tok, &e); Method *m = o ? obj_method(S->t, im, o, NULL, true) : NULL; if (!m || !m->ngargs || m->gdef) return mk; // gọi định nghĩa generic: Windows ghi MethodSpec M<!!0,...>
      u32 *at = map_at(&S->mptr, (u64)m ^ 1ull << 60); if (!*at) { Buf b = { 0 }; b1(&b, 10); bu(&b, m->ngargs); for (u32 i = 0; i < m->ngargs; i++) { b1(&b, ET_MVAR); bu(&b, i); } const u32 r = 0x2b000000u | SROW(T_METHODSPEC, (mk & 0xffffff) << 1 | (mk >> 24 == T_MEMBERREF), sv_bufblob(S, &b)); *map_at(&S->mptr, (u64)m ^ 1ull << 60) = r; return r; } return *at; }
}
static void pad4(Buf *b, u32 n) { while (b->n % n) b1(b, 0); }
static u32 sv_body(Sv *S, const u8 *p) { // thân do put_body viết: luôn đầu 12 byte
    extern u32 il_length(const u8 *); u32 n, ls; memcpy(&n, p + 4, 4); memcpy(&ls, p + 8, 4); if (ls) ls = 0x11000000u | SROW(T_SIGNATURE, sv_sigblob(S, S->im, md_blob(S->im, md(S->im, T_SIGNATURE, ls & 0xffffff, 0), NULL))); u8 *c = malloc(n + 8); memcpy(c, p + 12, n); memset(c + n, 0, 8);
    for (u32 i = 0; i < n;) { const u32 op = c[i], k = il_length(c + i); const u32 o2 = op == 0xfe ? c[i + 1] | 0x100u : op; const bool tk = op == 0xfe ? o2 == 0x106 || o2 == 0x107 || o2 == 0x115 || o2 == 0x116 || o2 == 0x11c : (op >= 0x27 && op <= 0x29) || (op >= 0x6f && op <= 0x75) || op == 0x79 || (op >= 0x7b && op <= 0x81) || op == 0x8c || op == 0x8d || op == 0x8f || (op >= 0xa3 && op <= 0xa5) || op == 0xc2 || op == 0xc6 || op == 0xd0; if (tk && i + k <= n) { u32 v; u8 *q = c + i + (op == 0xfe ? 2 : 1); memcpy(&v, q, 4); v = sv_token(S, v, o2); memcpy(q, &v, 4); } i += k; }
    pad4(&S->code, 4); const u32 rva = S->base + S->code.n; bn(&S->code, p, 8); bn(&S->code, &ls, 4); bn(&S->code, c, n); free(c); if (!(p[0] & 8)) return rva; const u8 *x = p + 12 + ((n + 3) & ~3u); u32 hd; memcpy(&hd, x, 4); x += 4; pad4(&S->code, 4); bn(&S->code, &hd, 4); for (u32 i = 0; i < (hd >> 8) / 24; i++, x += 24) { u32 w[6]; memcpy(w, x, 24); if (!w[0]) w[5] = sv_token(S, w[5], 0x74); bn(&S->code, w, 24); } return rva;
}
static int sv_key, sv_key2; static int sv_cmp(const void *a, const void *b) { const u32 *x = a, *y = b; if (x[sv_key] != y[sv_key]) return x[sv_key] < y[sv_key] ? -1 : 1; if (sv_key2 >= 0 && x[sv_key2] != y[sv_key2]) return x[sv_key2] < y[sv_key2] ? -1 : 1; return x[8] < y[8] ? -1 : x[8] > y[8]; }
static void sv_sort(Sv *S, int tb, int k, int k2) { Tab *q = &S->tb[tb]; for (u32 i = 0; i < q->n; i++) q->v[9 * i + 8] = i; sv_key = k; sv_key2 = k2; if (q->n) qsort(q->v, q->n, 36, sv_cmp); for (u32 i = 0; i < q->n; i++) q->v[9 * i + 8] = 0; }
#define VT(arr, i, T, name) (*(T *)((arr)->data + (u64)(i) * (arr)->o.cls->elem->vsize + cls_field((arr)->o.cls->elem, name)->offset)) // trường của phần tử kiểu giá trị
static void sv_decl(Sv *S, u32 parent, Array *v) { if (v) for (i32 i = 0; i < v->len; i++) { String *s = VT(v, i, String *, "pset"); SROW(T_DECLSEC, VT(v, i, u32, "action"), parent, s ? sv_blob(S, (const u8 *)s->ch, 2 * (u32)s->len) : 0); } }
static void sv_resources(Sv *S, Array *v, u32 impl) {
    if (v) for (i32 i = 0; i < v->len; i++) {
        Array *d = VT(v, i, Array *, "data"); String *n = VT(v, i, String *, "name"), *fn = VT(v, i, String *, "filename"); const u32 at = VT(v, i, u32, "attrs"); if (impl) { SROW(T_MANRES, VT(v, i, u32, "offset"), at, sv_sobj(S, n), impl); continue; }
        if (fn) { // bảng File chỉ giữ tên tệp; băm lấy từ dữ liệu có sẵn, không thì từ chính tệp đó
            u8 h[20]; bool ok = d != NULL; char *full = str_c(fn), *base = full, hp[1200]; for (char *q = full; *q; q++) if (*q == '\\' || *q == '/') base = q + 1; if (d) sha1_buf(d->data, (size_t)d->len, h);
            else { FILE *f = path_host(full, hp, sizeof hp) ? fopen(hp, "rb") : NULL; if (f) { fseek(f, 0, SEEK_END); const long z = ftell(f); rewind(f); u8 *b = malloc((size_t)z + 1); ok = fread(b, 1, (size_t)z, f) == (size_t)z; if (ok) sha1_buf(b, (size_t)z, h); free(b); fclose(f); } }
            const u32 k = SROW(T_FILE, 1, sv_str(S, base), ok ? sv_blob(S, h, 20) : 0); free(full); SROW(T_MANRES, 0, at, sv_sobj(S, n), k << 2); continue; }
        pad4(&S->res, 8); const u32 off = S->res.n, len = d ? (u32)d->len : 0; bn(&S->res, &len, 4); if (d) bn(&S->res, d->data, len); VT(v, i, u32, "offset") = off; SROW(T_MANRES, off, at, sv_sobj(S, n), 0);
    }
}
static void sv_hashfile(Sv *S, ClrThread *t, Object *ab, String *fq, u8 out[20]) { // băm tệp module đã ghi
    (void)S; String *dir = OF(ab, "dir", String *); u16 w[1024]; u32 n = 0; if (dir && dir->len && dir->len < 700) { memcpy(w, dir->ch, 2ul * (u32)dir->len); n = (u32)dir->len; if (w[n - 1] != '\\' && w[n - 1] != '/') w[n++] = '\\'; } if (fq->len < 300) { memcpy(w + n, fq->ch, 2ul * (u32)fq->len); n += (u32)fq->len; } w[n] = 0;
    const u64 h = K32(CreateFileW, (u64)w, 0x80000000u, 7, 0, 3, 0x80, 0); if (h == ~0ull) { memset(out, 0, 20); return; } const u32 z = (u32)K32(GetFileSize, h, 0); u8 *b = malloc(z + 1ul); u32 got = 0; K32(ReadFile, h, (u64)b, z, (u64)&got, 0); K32(CloseHandle, h); sha1_buf(b, got, out); free(b);
}
static u32 rs_dir(Buf *b, u32 n) { const u32 at = b->n, z = 0; bn(b, &z, 4); bn(b, &z, 4); bn(b, &z, 4); const u32 k = n << 16; bn(b, &k, 4); for (u32 i = 0; i < 2 * n; i++) bn(b, &z, 4); return at; }
static void sv_win32(Buf *b, Array *v, u32 rva) { // .rsrc: kiểu -> số -> ngôn ngữ
    typedef struct { u32 ty, id, lang; Array *d; } R; const u32 n = (u32)v->len; R *r = calloc(n, sizeof *r); for (u32 i = 0; i < n; i++) { R x = { VT(v, i, u32, "res_type"), VT(v, i, u32, "res_id"), VT(v, i, u32, "lang_id"), VT(v, i, Array *, "data") }; u32 k = i; while (k && (r[k - 1].ty > x.ty || (r[k - 1].ty == x.ty && (r[k - 1].id > x.id || (r[k - 1].id == x.id && r[k - 1].lang > x.lang))))) { r[k] = r[k - 1]; k--; } r[k] = x; }
#define W32(at, val) do { const u32 v_ = (val); memcpy(b->p + (at), &v_, 4); } while (0)
    u32 nt = 0; for (u32 i = 0; i < n; i++) nt += !i || r[i].ty != r[i - 1].ty; const u32 top = rs_dir(b, nt); u32 a = 0, *leaf = calloc(n, 4);
    for (u32 i = 0; i < n;) { u32 e = i, ni = 0; while (e < n && r[e].ty == r[i].ty) { ni += e == i || r[e].id != r[e - 1].id; e++; } const u32 d2 = rs_dir(b, ni); W32(top + 16 + 8 * a, r[i].ty); W32(top + 20 + 8 * a, d2 | 0x80000000u); a++; u32 q = 0; while (i < e) { u32 f = i; while (f < e && r[f].id == r[i].id) f++; const u32 d3 = rs_dir(b, f - i); W32(d2 + 16 + 8 * q, r[i].id); W32(d2 + 20 + 8 * q, d3 | 0x80000000u); q++; for (u32 k = 0; i < f; i++, k++) { W32(d3 + 16 + 8 * k, r[i].lang); leaf[i] = d3 + 20 + 8 * k; } } }
    for (u32 i = 0; i < n; i++) { const u32 z[4] = { 0, r[i].d ? (u32)r[i].d->len : 0, 0, 0 }; W32(leaf[i], b->n); leaf[i] = b->n; bn(b, z, 16); } for (u32 i = 0; i < n; i++) { pad4(b, 8); W32(leaf[i], rva + b->n); if (r[i].d) bn(b, r[i].d->data, (u32)r[i].d->len); } free(leaf); free(r);
}
static void sv_metadata(Sv *S, Buf *o) {
    extern void md_widths(Table *, u8); extern const u8 *md_columns(int); pad4(&S->str, 4); pad4(&S->us, 4); pad4(&S->blob, 4); Table w[T_GENPARAMCON + 1] = { 0 }; u64 valid = 0; for (int i = 0; i <= T_GENPARAMCON; i++) if ((w[i].rows = S->tb[i].n)) valid |= 1ull << i; const u8 heaps = (u8)((S->str.n > 0xffff) | (S->blob.n > 0xffff) << 2); md_widths(w, heaps); Buf b = { 0 };
    { const u32 z = 0; bn(&b, &z, 4); b1(&b, 2); b1(&b, 0); b1(&b, heaps); b1(&b, 1); bn(&b, &valid, 8); const u64 sorted = 0x16003325fa00ull; bn(&b, &sorted, 8); for (int i = 0; i <= T_GENPARAMCON; i++) if (w[i].rows) bn(&b, &w[i].rows, 4); }
    for (int i = 0; i <= T_GENPARAMCON; i++) for (u32 r = 0; r < w[i].rows; r++) for (int c = 0; c < w[i].ncol; c++) bn(&b, &S->tb[i].v[9 * r + (u32)c], w[i].w[c]); pad4(&b, 4);
    const struct { const char *n; Buf *b; } st[5] = { { "#~", &b }, { "#Strings", &S->str }, { "#US", &S->us }, { "#GUID", &S->guid }, { "#Blob", &S->blob } }; const u32 h[4] = { 0x424a5342, 0x10001, 0, 12 }; bn(o, h, 16); bn(o, "v4.0.30319\0", 12); const u32 fs = 5u << 16; bn(o, &fs, 4); u32 at = 32; for (int i = 0; i < 5; i++) at += 8 + (((u32)strlen(st[i].n) + 4) & ~3u);
    for (int i = 0; i < 5; i++) { bn(o, &at, 4); bn(o, &st[i].b->n, 4); char nm[12] = { 0 }; strcpy(nm, st[i].n); bn(o, nm, ((u32)strlen(nm) + 4) & ~3u); at += st[i].b->n; } for (int i = 0; i < 5; i++) bn(o, st[i].b->p, st[i].b->n); free(b.p);
}
IC(em_save) { // ModuleBuilder.build_metadata
    Object *mb = A(Object *, 0), *ab = OF(mb, "assemblyb", Object *); Image *im = mod_image(mb); struct Dyn *d = im->dyn; Sv *S = calloc(1, sizeof *S); S->t = t; S->im = im; S->base = 0x2000 + 80; S->main = OF(mb, "is_main", u8); b1(&S->str, 0); b1(&S->blob, 0); b1(&S->us, 0); LOCKED();
    if (S->main) attrs_sync(im, 1 << 5 | 14, OF(ab, "cattrs", Array *), &d->na); attrs_sync(im, 1 << 5 | 7, OF(mb, "cattrs", Array *), &d->nma); if (OF(ab, "loaded_modules", Array *) && S->main) { UNLOCK(); clr_unsupported("AddModule trong AssemblyBuilder.Save"); }
    Array *gd = OF(mb, "guid", Array *); if (gd) bn(&S->guid, gd->data, (u32)gd->len); SROW(T_MODULE, 0, sv_sobj(S, OF(mb, S->main ? "fqname" : "name", String *)), gd ? 1 : 0, 0, 0);
    const u32 nt = im->t[T_TYPEDEF].rows, nf = im->t[T_FIELD].rows, nm = im->t[T_METHOD].rows, np = im->t[T_PARAM].rows, ng = im->t[T_GENPARAM].rows; S->fm = calloc(nf + 1, 4); S->mm = calloc(nm + 1, 4); S->pm = calloc(np + 1, 4); S->gm = calloc(ng + 1, 4); u32 *fo = calloc(nf + 1, 4), *mo = calloc(nm + 1, 4), *po = calloc(np + 1, 4), kf = 0, km = 0, kp = 0;
    // số mới của trường, phương thức, tham số
    for (u32 i = 1; i <= nt; i++) { const u32 f0 = md(im, T_TYPEDEF, i, 4), m0 = md(im, T_TYPEDEF, i, 5); for (u32 k = 0; k < d->nf[i]; k++) { S->fm[f0 + k] = ++kf; fo[kf] = f0 + k; } for (u32 k = 0; k < d->nm[i]; k++) { const u32 r0 = m0 + k; S->mm[r0] = ++km; mo[km] = r0; const u32 p0 = md(im, T_METHOD, r0, 5), pe = r0 < nm ? md(im, T_METHOD, r0 + 1, 5) : np + 1; for (u32 q = p0; q < pe; q++) { S->pm[q] = ++kp; po[kp] = q; } } }
    { u32 cf = 1, cm = 1; for (u32 i = 1; i <= nt; i++) { const u32 fl = md(im, T_TYPEDEF, i, 0); SROW(T_TYPEDEF, fl, sv_str(S, md_name(im, T_TYPEDEF, i, 1)), sv_str(S, md_name(im, T_TYPEDEF, i, 2)), fl & 0x20 ? 0 : sv_ctype(S, md(im, T_TYPEDEF, i, 3), false), cf, cm); cf += d->nf[i]; cm += d->nm[i]; } }
    for (u32 i = 1; i <= ng; i++) { const u32 o = md(im, T_GENPARAM, i, 2); SROW(T_GENPARAM, md(im, T_GENPARAM, i, 0), md(im, T_GENPARAM, i, 1), o & 1 ? S->mm[o >> 1] << 1 | 1 : o, sv_str(S, md_name(im, T_GENPARAM, i, 3)), i); } { Tab *q = &S->tb[T_GENPARAM]; sv_key = 2; sv_key2 = 0; if (q->n) { for (u32 i = 0; i < q->n; i++) q->v[9 * i + 8] = 0; qsort(q->v, q->n, 36, sv_cmp); } for (u32 i = 0; i < q->n; i++) { S->gm[q->v[9 * i + 4]] = i + 1; q->v[9 * i + 4] = 0; } }
    for (u32 i = 1; i <= kf; i++) { const u32 r0 = fo[i]; SROW(T_FIELD, md(im, T_FIELD, r0, 0), sv_str(S, md_name(im, T_FIELD, r0, 1)), sv_sigblob(S, im, md_blob(im, md(im, T_FIELD, r0, 2), NULL))); }
    for (u32 i = 1; i <= kp; i++) SROW(T_PARAM, md(im, T_PARAM, po[i], 0), md(im, T_PARAM, po[i], 1), sv_str(S, md_name(im, T_PARAM, po[i], 2)));
    { u32 cp = 1; for (u32 i = 1; i <= km; i++) { const u32 r0 = mo[i], rva = md(im, T_METHOD, r0, 0), p0 = md(im, T_METHOD, r0, 5), pe = r0 < nm ? md(im, T_METHOD, r0 + 1, 5) : np + 1; SROW(T_METHOD, rva ? sv_body(S, d->body + rva) : 0, md(im, T_METHOD, r0, 1), md(im, T_METHOD, r0, 2), sv_str(S, md_name(im, T_METHOD, r0, 3)), sv_sigblob(S, im, md_blob(im, md(im, T_METHOD, r0, 4), NULL)), cp); cp += pe - p0; } }
#define EACH(tb) for (u32 i = 1; i <= im->t[tb].rows; i++)
#define C(tb, k) md(im, tb, i, k)
#define BL(tb, k) ({ u32 n_; const u8 *p_ = md_blob(im, C(tb, k), &n_); sv_blob(S, p_, n_); })
    EACH(T_IFACEIMPL) SROW(T_IFACEIMPL, C(T_IFACEIMPL, 0), sv_ctype(S, C(T_IFACEIMPL, 1), false)); sv_sort(S, T_IFACEIMPL, 0, -1);
    EACH(T_CONSTANT) { const u32 v = C(T_CONSTANT, 1); SROW(T_CONSTANT, C(T_CONSTANT, 0), ((v & 3) == 0 ? S->fm[v >> 2] : (v & 3) == 1 ? S->pm[v >> 2] : v >> 2) << 2 | (v & 3), BL(T_CONSTANT, 2)); } sv_sort(S, T_CONSTANT, 1, -1);
    EACH(T_CUSTOMATTR) { u32 v = C(T_CUSTOMATTR, 0), k = v & 31, r_ = v >> 5; const u32 ct = C(T_CUSTOMATTR, 1); if (k == 14 && !S->main) continue; r_ = k == 0 ? S->mm[r_] : k == 1 ? S->fm[r_] : k == 4 ? S->pm[r_] : k == 19 ? S->gm[r_] : r_; const u32 m = sv_mtok(S, (u32)((ct & 7) == 2 ? T_METHOD : T_MEMBERREF) << 24 | ct >> 3); SROW(T_CUSTOMATTR, r_ << 5 | k, (m & 0xffffff) << 3 | (m >> 24 == T_METHOD ? 2 : 3), BL(T_CUSTOMATTR, 2)); } sv_sort(S, T_CUSTOMATTR, 0, -1);
    EACH(T_FIELDMARSHAL) { const u32 v = C(T_FIELDMARSHAL, 0); SROW(T_FIELDMARSHAL, (v & 1 ? S->pm[v >> 1] : S->fm[v >> 1]) << 1 | (v & 1), BL(T_FIELDMARSHAL, 1)); } sv_sort(S, T_FIELDMARSHAL, 0, -1);
    EACH(T_CLASSLAYOUT) SROW(T_CLASSLAYOUT, C(T_CLASSLAYOUT, 0), C(T_CLASSLAYOUT, 1), C(T_CLASSLAYOUT, 2)); sv_sort(S, T_CLASSLAYOUT, 2, -1); EACH(T_FIELDLAYOUT) SROW(T_FIELDLAYOUT, C(T_FIELDLAYOUT, 0), S->fm[C(T_FIELDLAYOUT, 1)]); sv_sort(S, T_FIELDLAYOUT, 1, -1);
    EACH(T_EVENTMAP) SROW(T_EVENTMAP, C(T_EVENTMAP, 0), C(T_EVENTMAP, 1)); EACH(T_EVENT) SROW(T_EVENT, C(T_EVENT, 0), sv_str(S, md_name(im, T_EVENT, i, 1)), sv_ctype(S, C(T_EVENT, 2), false)); EACH(T_PROPMAP) SROW(T_PROPMAP, C(T_PROPMAP, 0), C(T_PROPMAP, 1)); EACH(T_PROPERTY) SROW(T_PROPERTY, C(T_PROPERTY, 0), sv_str(S, md_name(im, T_PROPERTY, i, 1)), sv_sigblob(S, im, md_blob(im, C(T_PROPERTY, 2), NULL)));
    EACH(T_METHODSEM) SROW(T_METHODSEM, C(T_METHODSEM, 0), S->mm[C(T_METHODSEM, 1)], C(T_METHODSEM, 2)); sv_sort(S, T_METHODSEM, 2, -1);
#define MDR(v) ({ const u32 v_ = (v), k_ = v_ & 1 ? sv_mtok(S, 0x0a000000u | v_ >> 1) : 0x06000000u | S->mm[v_ >> 1]; (k_ & 0xffffff) << 1 | (k_ >> 24 == T_MEMBERREF); })
    EACH(T_METHODIMPL) SROW(T_METHODIMPL, C(T_METHODIMPL, 0), MDR(C(T_METHODIMPL, 1)), MDR(C(T_METHODIMPL, 2))); sv_sort(S, T_METHODIMPL, 0, -1);
    EACH(T_IMPLMAP) { const u32 v = C(T_IMPLMAP, 1); SROW(T_IMPLMAP, C(T_IMPLMAP, 0), S->mm[v >> 1] << 1 | 1, sv_str(S, md_name(im, T_IMPLMAP, i, 2)), sv_modref(S, md_name(im, T_MODULEREF, C(T_IMPLMAP, 3), 0))); } sv_sort(S, T_IMPLMAP, 1, -1);
    EACH(T_FIELDRVA) { pad4(&S->code, 8); const u32 f = C(T_FIELDRVA, 1); const u8 *q = d->body + C(T_FIELDRVA, 0); u32 z; memcpy(&z, q - 8, 4); SROW(T_FIELDRVA, S->base + S->code.n, S->fm[f]); bn(&S->code, q, z); } sv_sort(S, T_FIELDRVA, 1, -1);
    EACH(T_NESTED) SROW(T_NESTED, C(T_NESTED, 0), C(T_NESTED, 1)); sv_sort(S, T_NESTED, 0, -1); EACH(T_GENPARAMCON) SROW(T_GENPARAMCON, S->gm[C(T_GENPARAMCON, 0)], sv_ctype(S, C(T_GENPARAMCON, 1), false)); sv_sort(S, T_GENPARAMCON, 0, -1);
    Array *ts = OF(mb, "types", Array *); const u32 nts = ts ? OF(mb, "num_types", u32) : 0; for (u32 i = 0; i < nts; i++) { Object *tb = ARR(ts, Object *)[i]; Class *c = type_class(tb); if (!c) continue; sv_decl(S, c->row << 2, OF(tb, "permissions", Array *)); for (int k = 0; k < 2; k++) { Array *v = k ? OF(tb, "methods", Array *) : OF(tb, "ctors", Array *); const u32 n = !v ? 0 : k ? OF(tb, "num_methods", u32) : (u32)v->len; for (u32 q = 0; q < n; q++) { Object *m = ARR(v, Object *)[q]; Array *ps = OF(m, "permissions", Array *); if (ps) sv_decl(S, S->mm[OF(m, "mhandle", Method *)->row] << 2 | 1, ps); } } }
    u32 snz = 0;
    if (S->main) {
        String *ver = OF(ab, "version", String *), *cul = OF(ab, "culture", String *); u32 x[4] = { 0 }; if (ver) { char *s = str_c(ver); sscanf(s, "%u.%u.%u.%u", x, x + 1, x + 2, x + 3); free(s); } Array *pk = OF(ab, "public_key", Array *); const u32 alg = OF(ab, "algid", u32); if (pk && pk->len) snz = pk->len == 16 ? 128 : pk->len >= 32 + 48 ? (u32)pk->len - 32 : 128;
        SROW(T_ASSEMBLY, alg ? alg : 0x8004, x[0], x[1], x[2], x[3], OF(ab, "flags", u32) | (pk && pk->len ? 1 : 0), pk ? sv_blob(S, pk->data, (u32)pk->len) : 0, sv_sobj(S, OF(ab, "name", String *)), sv_sobj(S, cul));
        for (int k = 0; k < 3; k++) sv_decl(S, 1 << 2 | 2, k == 0 ? OF(ab, "permissions_minimum", Array *) : k == 1 ? OF(ab, "permissions_optional", Array *) : OF(ab, "permissions_refused", Array *));
        Array *ms = OF(ab, "modules", Array *), *fw = OF(ab, "type_forwarders", Array *);
        if (ms) for (i32 i = 0; i < ms->len; i++) { Object *o = ARR(ms, Object *)[i]; if (o == mb || OF(o, "transient", u8)) continue; String *fq = OF(o, "fqname", String *); u8 h[20]; sv_hashfile(S, t, ab, fq, h); const u32 k = SROW(T_FILE, 0, sv_sobj(S, fq), sv_blob(S, h, 20)); Array *v = OF(o, "types", Array *); const u32 n = v ? OF(o, "num_types", u32) : 0; for (u32 q = 0; q < n; q++) { Object *tb = ARR(v, Object *)[q]; Class *c = type_class(tb); if (!c || c->nest || (OF(tb, "attrs", u32) & 7) != 1) continue; SROW(T_EXPTYPE, OF(tb, "attrs", u32), 0x02000000u | c->row, sv_sobj(S, OF(tb, "tname", String *)), sv_sobj(S, OF(tb, "nspace", String *)), k << 2); } sv_resources(S, OF(o, "resources", Array *), k << 2); }
        if (fw) for (i32 i = 0; i < fw->len; i++) { Class *c = type_class(ARR(fw, Object *)[i]); if (!c) continue; SROW(T_EXPTYPE, 0x200000, 0, sv_str(S, md_name(c->im, T_TYPEDEF, c->row, 1)), sv_str(S, md_name(c->im, T_TYPEDEF, c->row, 2)), sv_asmref(S, c->im) << 2 | 1); }
        sv_resources(S, OF(ab, "resources", Array *), 0); sv_resources(S, OF(mb, "resources", Array *), 0);
    } else { Array *v = OF(mb, "resources", Array *); const Tab keep = S->tb[T_MANRES]; sv_resources(S, v, 0); S->tb[T_MANRES] = keep; }
    sv_sort(S, T_DECLSEC, 1, 0); u32 entry = 0; { Object *ep = OF(ab, "entry_point", Object *); if (ep && S->main) { Method *m = obj_method(t, im, ep, NULL, true); if (m && m->im == im) entry = 0x06000000u | S->mm[m->row]; } }
    // xếp tệp: .text = IAT, đầu CLI, mã, tài nguyên, metadata, chữ ký, bảng nhập, lời gọi mồi
    Buf tx = { 0 }, md_ = { 0 }, rs = { 0 }; for (int i = 0; i < 80; i++) b1(&tx, 0); bn(&tx, S->code.p, S->code.n); pad4(&tx, 8); const u32 rres = 0x2000 + tx.n; bn(&tx, S->res.p, S->res.n); pad4(&tx, 4); const u32 rmd = 0x2000 + tx.n; sv_metadata(S, &md_); bn(&tx, md_.p, md_.n); pad4(&tx, 4); const u32 rsn = 0x2000 + tx.n; for (u32 i = 0; i < snz; i++) b1(&tx, 0); pad4(&tx, 4);
    const u32 kind = OF(ab, "pekind", u32); const bool dll = !entry || kind == 1 || !S->main; const u32 imp = tx.n, hn = imp + 48, dn = hn + 14, stub = (dn + 12 + 3) & ~3u; for (u32 i = imp; i < stub + 8; i++) b1(&tx, 0); Buf *b = &tx;
    W32(0, 0x2000 + hn); W32(imp, 0x2000 + imp + 40); W32(imp + 12, 0x2000 + dn); W32(imp + 16, 0x2000); W32(imp + 40, 0x2000 + hn); memcpy(tx.p + hn + 2, dll ? "_CorDllMain" : "_CorExeMain", 12); memcpy(tx.p + dn, "mscoree.dll", 12); tx.p[stub + 2] = 0xff; tx.p[stub + 3] = 0x25; W32(stub + 4, 0x402000);
    const u32 pk_ = OF(ab, "peKind", u32); W32(8, 72); W32(12, 5u << 16 | 2); W32(16, rmd); W32(20, md_.n); W32(24, 1 | (pk_ & 2)); W32(28, entry); if (S->res.n) { W32(32, rres); W32(36, S->res.n); } if (snz) { W32(40, rsn); W32(44, snz); }
    const u32 tv = tx.n, traw = (tv + 0x1ff) & ~0x1ffu; Array *wr = S->main ? OF(ab, "win32_resources", Array *) : NULL; const u32 rrs = 0x2000 + ((tv + 0x1fff) & ~0x1fffu); if (wr && wr->len) sv_win32(&rs, wr, rrs); const u32 rsv = rs.n, rsraw = (rsv + 0x1ff) & ~0x1ffu, rrl = rrs + ((rsv + 0x1fff) & ~0x1fffu);
    Buf pe = { 0 }; b = &pe; for (int i = 0; i < 0x200; i++) b1(&pe, 0); u8 *h = pe.p; static const u8 dos[64] = { 'M', 'Z', 0x90, 0, 3, 0, 0, 0, 4, 0, 0, 0, 0xff, 0xff, 0, 0, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0x40, [60] = 0x80 }; static const u8 msg[] = "\x0e\x1f\xba\x0e\0\xb4\x09\xcd!\xb8\x01L\xcd!This program cannot be run in DOS mode.\r\r\n$"; memcpy(h, dos, 64); memcpy(h + 64, msg, sizeof msg);
    const u32 ns = rsv ? 3 : 2; W32(0x80, 0x4550); W32(0x84, 0x14c | ns << 16); W32(0x88, (u32)time(NULL)); W32(0x94, 0xe0 | (dll ? 0x210eu : 0x10eu) << 16); u32 o = 0x98; W32(o, 0x0008010b); W32(o + 4, traw); W32(o + 8, rsraw + 0x200); W32(o + 16, 0x2000 + stub + 2); W32(o + 20, 0x2000); W32(o + 24, rsv ? rrs : rrl); W32(o + 28, 0x400000); W32(o + 32, 0x2000); W32(o + 36, 0x200); W32(o + 40, 4); W32(o + 48, 4); W32(o + 56, rrl + 0x2000); W32(o + 60, 0x200); W32(o + 68, (kind == 3 ? 2u : 3u) | 0x8540u << 16); W32(o + 72, 0x100000); W32(o + 76, 0x1000); W32(o + 80, 0x100000); W32(o + 84, 0x1000); W32(o + 92, 16);
    o += 96; W32(o + 8, 0x2000 + imp); W32(o + 12, stub - imp); if (rsv) { W32(o + 16, rrs); W32(o + 20, rsv); } W32(o + 40, rrl); W32(o + 44, 12); W32(o + 96, 0x2000); W32(o + 100, 8); W32(o + 112, 0x2008); W32(o + 116, 72); o += 128;
#define SEC(nm_, vs, va, raw, at, fl) do { memcpy(h + o, nm_, sizeof nm_ - 1); W32(o + 8, vs); W32(o + 12, va); W32(o + 16, raw); W32(o + 20, at); W32(o + 36, fl); o += 40; } while (0)
    SEC(".text", tv, 0x2000, traw, 0x200, 0x60000020); if (rsv) SEC(".rsrc", rsv, rrs, rsraw, 0x200 + traw, 0x40000040); SEC(".reloc", 12, rrl, 0x200, 0x200 + traw + rsraw, 0x42000040);
    bn(&pe, tx.p, tv); pad4(&pe, 0x200); bn(&pe, rs.p, rsv); pad4(&pe, 0x200); { const u32 at = 0x2000 + stub + 4, v[3] = { at & ~0xfffu, 12, 0x3000 | (at & 0xfff) }; bn(&pe, v, 12); } pad4(&pe, 0x200); UNLOCK();
    free(d->pe); d->pe = pe.p; d->pe_n = pe.n; for (int i = 0; i <= T_GENPARAMCON; i++) free(S->tb[i].v); Buf *bs[] = { &S->str, &S->blob, &S->us, &S->guid, &S->code, &S->res, &tx, &md_, &rs }; for (int i = 0; i < 9; i++) free(bs[i]->p); Map *mp[] = { &S->mstr, &S->mblob, &S->mptr, &S->mus }; for (int i = 0; i < 4; i++) free(mp[i]->k), free(mp[i]->v); free(S->fm); free(S->mm); free(S->pm); free(S->gm); free(fo); free(mo); free(po); free(S);
}
IC(em_write) { struct Dyn *d = mod_image(A(Object *, 0))->dyn; const u64 h = A(u64, 1); for (u32 at = 0; at < d->pe_n;) { u32 n = 0; if (!(u32)K32(WriteFile, h, (u64)(d->pe + at), d->pe_n - at, (u64)&n, 0) || !n) clr_throw_new(t, "System.IO", "IOException", "Cannot write the assembly file."); at += n; } free(d->pe); d->pe = NULL; d->pe_n = 0; }
IC(em_enum) { Object *eb = A(Object *, 0), *ty = A(Object *, 1); (void)ty; Class *c = shell(t, OF(eb, "_tb", Object *)); FLD(eb, K.t_impl, Class *) = c; }
static Array *bytes_of(ClrThread *t, Buf *b) { Array *v = arr_new(t, K.a_u1, b->n); memcpy(v->data, b->p, b->n); free(b->p); return v; }
IC(em_sigloc) { Buf b = { 0 }; sig_blob(t, &b, A(Object *, 0)); if (clr_pending_type_error()) { free(b.p); clr_throw_type_error(t); } RET(Array *, bytes_of(t, &b)); }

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
    Image *im = perm(sizeof *im); struct Dyn *d = perm(sizeof *d); im->dyn = d; d->dm = true; Image *home = mo ? (is_a(mo, "ModuleBuilder") ? mod_image(mo) : OF(mo, "_impl", Image *)) : NULL; d->home = home; im->name = home ? home->name : "Anonymously Hosted DynamicMethods Assembly"; im->strings = im->us = im->blob = im->guid = (const u8 *)""; im->culture = ""; if (home) { im->asm_obj = assembly_object(t, home); im->mod_obj = mo; } else im->asm_obj = assembly_object(t, corlib); gc_root(&im->asm_obj); gc_root(&im->mod_obj);
    if (refs) d->refs = gch_new(&refs->o, 2); LOCKED(); Method *m = perm(sizeof *m); char *n = str_c(OF(dm, "name", String *)); m->name = perm_str(n); free(n); m->cls = own && type_class(own) ? type_class(own) : K.object; m->im = im; m->flags = M_STATIC | 6; m->slot = -1; m->no_inline = true;
    Buf b = { 0 }; b1(&b, 0); bu(&b, pa ? (u32)pa->len : 0); enc_type(t, &b, OF(dm, "returnType", Object *)); if (pa) for (i32 i = 0; i < pa->len; i++) enc_type(t, &b, ARR(pa, Object *)[i]); u8 *s = perm(b.n + 1); memcpy(s, b.p, b.n); free(b.p); m->sig = s; u32 rva; m->body = put_body(t, im, ilg, NULL, OF(dm, "init_locals", u8), &rva); UNLOCK();
    mth_sig(m); if (clr_pending_type_error()) clr_throw_type_error(t); OF(dm, "mhandle", Method *) = m;
}
#define EM(n) "System.Reflection.Emit." n
const IcEnt ic_emit[] = {
    { EM("AssemblyBuilder::basic_init"), em_asm }, { EM("AssemblyBuilder::UpdateNativeCustomAttributes"), em_nop }, { EM("CustomAttributeBuilder::GetBlob"), em_blob }, { EM("DynamicMethod::create_dynamic_method"), em_dm }, { EM("EnumBuilder::setup_enum_type"), em_enum }, { EM("ModuleBuilder::basic_init"), em_mod }, { EM("ModuleBuilder::set_wrappers_type"), em_nop }, { EM("ModuleBuilder::getUSIndex"), em_str }, { EM("ModuleBuilder::getToken"), em_token }, { EM("ModuleBuilder::getMethodToken"), em_mtoken },
    { EM("ModuleBuilder::RegisterToken"), em_reg }, { EM("ModuleBuilder::GetRegisteredToken"), em_getreg }, { EM("ModuleBuilder::build_metadata"), em_save }, { EM("ModuleBuilder::WriteToFile"), em_write }, { EM("SignatureHelper::get_signature_local"), em_sigloc }, { EM("SignatureHelper::get_signature_field"), em_sigloc }, { EM("TypeBuilder::create_runtime_class"), em_create },
    { NULL, NULL } };
