// InternalCall cho phản chiếu (reflection): Type, MethodInfo, FieldInfo, PropertyInfo, Assembly, thuộc tính tuỳ biến, vết ngăn xếp.
#include "clr.h"
#include <math.h>
#include <strings.h>

#define FO(c, n) ({ static u32 o_; if (unlikely(!o_)) o_ = fld_off(c, n); o_; })
extern void cls_ready(Class *c); extern bool val_from_obj(ClrThread *t, Class *c, Object *v, void *out); extern Class *type_arg(ClrThread *t, Object *o, const char *name); extern void clr_clear_type_error(void);
static void te(ClrThread *t) { if (clr_pending_type_error()) clr_throw_type_error(t); }

// ---- bảng (khoá, khoá) -> đối tượng phản chiếu, giữ sống mãi để so sánh tham chiếu đúng ----
typedef struct RNode { const void *a, *b; Object *o; struct RNode *next; } RNode; static RNode *rtab[4096];
static u32 rh(const void *a, const void *b) { return (u32)(((u64)a >> 4 ^ (u64)b >> 3) * 0x9e3779b1u) >> 20 & 4095; }
static Object *rget(const void *a, const void *b) { for (RNode *n = __atomic_load_n(&rtab[rh(a, b)], __ATOMIC_ACQUIRE); n; n = n->next) if (n->a == a && n->b == b) return n->o; return NULL; }
static Object *rput(const void *a, const void *b, Object *o) {
    LOCKED(); Object *had = rget(a, b);
    if (!had) { RNode *n = perm(sizeof *n); n->a = a; n->b = b; n->o = o; gc_root(&n->o); n->next = rtab[rh(a, b)]; __atomic_store_n(&rtab[rh(a, b)], n, __ATOMIC_RELEASE); had = o; }
    UNLOCK(); return had;
}
// ---- thuộc tính và sự kiện ----
typedef struct { Class *cls; Image *im; u32 row; u16 flags; const char *name; const u8 *sig; Method *get, *set, *raise; Class *type; } Prop; // sự kiện: get là add, set là remove
typedef struct { Prop *p; u32 np; Prop *e; u32 ne; } Props;
static Props *props(Class *c) {
    static struct PN { Class *c; Props *p; struct PN *next; } *tab[1024]; const u32 h = (u32)((u64)c >> 5) & 1023;
    for (struct PN *n = __atomic_load_n(&tab[h], __ATOMIC_ACQUIRE); n; n = n->next) if (n->c == c) return n->p;
    LOCKED(); Props *r = perm(sizeof *r);
    if (c->kind <= K_INST) {
        Image *im = c->im; cls_members(c); const u32 m0 = md(im, T_TYPEDEF, c->row, 5);
        for (int k = 0; k < 2; k++) {
            const int map = k ? T_EVENTMAP : T_PROPMAP, tb = k ? T_EVENT : T_PROPERTY; u32 mr = 0; for (u32 i = 1; i <= im->t[map].rows; i++) if (md(im, map, i, 0) == c->row) { mr = i; break; }
            if (!mr) continue;
            const u32 from = md(im, map, mr, 1), to = md_list_end(im, map, mr, 1, tb), n = to - from; Prop *v = perm((n + 1) * sizeof *v);
            for (u32 i = 0; i < n; i++) {
                Prop *p = &v[i]; p->cls = c; p->im = im; p->row = from + i; p->flags = (u16)md(im, tb, from + i, 0); p->name = md_name(im, tb, from + i, 1); if (!k) p->sig = md_blob(im, md(im, T_PROPERTY, from + i, 2), NULL);
                const u32 key = (from + i) << 1 | (k ? 0 : 1); for (u32 s = md_find(im, T_METHODSEM, 2, key); s && s <= im->t[T_METHODSEM].rows && md(im, T_METHODSEM, s, 2) == key; s++) { const u32 w = md(im, T_METHODSEM, s, 0); Method *m = &c->methods[md(im, T_METHODSEM, s, 1) - m0]; if (w == 2 || w == 8) p->get = m; else if (w == 1 || w == 0x10) p->set = m; else if (w == 0x20) p->raise = m; }
            }
            if (k) { r->e = v; r->ne = n; } else { r->p = v; r->np = n; }
        }
    }
    struct PN *n = perm(sizeof *n); n->c = c; n->p = r; n->next = tab[h]; __atomic_store_n(&tab[h], n, __ATOMIC_RELEASE); UNLOCK(); return r;
}

Object *method_object(ClrThread *t, Method *m, Class *refl) {
    if (!refl) refl = m->cls;
    Object *o = rget(m, refl); if (o) return o;
    Class *c = !strcmp(m->name, ".ctor") || !strcmp(m->name, ".cctor") ? K.rctor : K.rmethod; Object *rt = type_object(t, refl);
    Object *volatile n = obj_new(t, c); FLD(n, fld_off(c, "mhandle"), Method *) = m; FLD(n, fld_off(c, "reftype"), Object *) = rt; return rput(m, refl, n);
}
Object *field_object(ClrThread *t, Field *f, Class *refl) {
    if (!refl) refl = f->cls; Object *o = rget(f, refl); if (o) return o;
    Class *c = K.rfield; Object *volatile n = obj_new(t, c); FLD(n, FO(c, "klass"), Class *) = refl; FLD(n, FO(c, "fhandle"), Field *) = f; FLD(n, FO(c, "attrs"), u32) = f->flags; String *s = str_utf8(t, f->name); FLD(n, FO(c, "name"), String *) = s; if (!(f->type && f->type->kind == K_INST && f->type->im->dyn)) { Object *ty = type_object(t, f->type); FLD(n, FO(c, "type"), Object *) = ty; } return rput(f, refl, n); // kiểu của assembly động có thể chưa CreateType: fi_type xét lúc được hỏi
}
static Object *prop_object(ClrThread *t, Prop *p, Class *refl) { Object *o = rget(p, refl); if (o) return o; Object *n = obj_new(t, K.rprop); FLD(n, FO(K.rprop, "klass"), Class *) = refl; FLD(n, FO(K.rprop, "prop"), Prop *) = p; return rput(p, refl, n); }
static Object *event_object(ClrThread *t, Prop *p, Class *refl) { Object *o = rget(p, refl); if (o) return o; Object *n = obj_new(t, K.revent); FLD(n, FO(K.revent, "klass"), Class *) = refl; FLD(n, FO(K.revent, "handle"), Prop *) = p; return rput(p, refl, n); }
Object *assembly_object(ClrThread *t, Image *im) { if (im->manifest) im = im->manifest; if (im->asm_obj) return im->asm_obj; Object *o = obj_new(t, K.rassembly); FLD(o, FO(K.rassembly, "_mono_assembly"), Image *) = im; FLD(o, FO(K.rassembly, "fromByteArray"), u8) = im->from_bytes; LOCKED(); if (!im->asm_obj) { gc_root(&im->asm_obj); im->asm_obj = o; } UNLOCK(); return im->asm_obj; }
Object *module_object(ClrThread *t, Image *im) {
    if (im->mod_obj) return im->mod_obj; Object *as = assembly_object(t, im); Class *c = K.rmodule; Object *volatile o = obj_new(t, c); FLD(o, FO(c, "_impl"), Image *) = im; FLD(o, FO(c, "assembly"), Object *) = as; const char *nm = md_name(im, T_MODULE, 1, 1);
    char w[1200]; if (im->from_bytes) snprintf(w, sizeof w, "<Unknown>"); else path_win(im->path, w, sizeof w); String *s = str_utf8(t, w); FLD(o, FO(c, "fqname"), String *) = s; s = str_utf8(t, nm); FLD(o, FO(c, "scopename"), String *) = s; { const char *b = strrchr(im->path, '/'); if (!im->from_bytes && b) s = str_utf8(t, b + 1); } FLD(o, FO(c, "name"), String *) = s; /* Name là tên tệp, ScopeName là tên trong bảng Module */ FLD(o, FO(c, "token"), u32) = 1;
    LOCKED(); if (!im->mod_obj) { gc_root(&im->mod_obj); im->mod_obj = o; } UNLOCK(); return im->mod_obj;
}
typedef struct { void **data; i32 len; i32 cap; } PArr;
static PArr *pa_new(void) { return calloc(1, sizeof(PArr)); }
static void pa_add(PArr *p, void *x) { if (p->len == p->cap) { p->cap = p->cap * 2 + 8; p->data = realloc(p->data, (size_t)p->cap * sizeof(void *)); } p->data[p->len++] = x; }
static PArr *pa_done(PArr *p) { if (PTR32) for (i32 i = 0; i < p->len; i++) ((ALIAS(u32) *)p->data)[i] = (u32)(u64)p->data[i]; return p; } // mscorlib đọc mảng này bằng IntPtr*
IC(rh_same) { RET(u64, A(u64, 0)); }
IC(pa_free) { PArr *p = A(PArr *, 0); if (p) { free(p->data); free(p); } }
#define TY(i) type_arg(t, A(Object *, i), "type")
static Array *types_array(ClrThread *t, Class **v, u32 n, bool rt) { Array *volatile a = arr_new(t, rt ? cls_array(K.rtype) : K.a_type, n); for (u32 i = 0; i < n; i++) { Object *o = type_object(t, v[i]); ARR(a, Object *)[i] = o; } return a; }

// ---- RuntimeType, RuntimeTypeHandle ----
IC(ty_fromhandle) { Class *c = A(Class *, 0); RET(Object *, c ? type_object(t, c) : NULL); }
IC(ty_md) { Class *c = TY(0); const i32 rk = A(i32, 1); if (c == K.typedref || c->is_byreflike) clr_throw_new(t, "System", "TypeLoadException", "Could not create an array of a ByRef-like type."); if (rk > 32) clr_throw_new(t, "System", "TypeLoadException", "Array rank %d is too large.", rk); if (c->kind == K_BYREF) clr_throw_new(t, "System", "TypeLoadException", "Could not create an array of a ByRef type."); RET(Object *, type_object(t, rk ? cls_mdarray(c, rk) : cls_array(c))); }
static void no_derived(ClrThread *t, Class *c, bool arr) { if (c == K.typedref || (arr && c->is_byreflike)) { char b[500]; clr_throw_new(t, "System", "TypeLoadException", "Could not create a type derived from '%s'.", cls_fullname(c, b, sizeof b, 0)); } }
IC(ty_ref) { no_derived(t, TY(0), false); RET(Object *, type_object(t, cls_byref(TY(0)))); } IC(ty_ptr) { no_derived(t, TY(0), false); RET(Object *, type_object(t, cls_ptr(TY(0)))); }
static bool con_ok(ClrThread *t, Class *g, Class **args, u32 n, Class *gp) { // ràng buộc của tham số generic
    (void)n; extern Class **gpar_constraints(Class *); cls_layout(g);
    if ((gp->gpar_flags & 4) && (g->is_vt || (g->kind == K_VAR && !(g->gpar_flags & 4)))) return false;
    if ((gp->gpar_flags & 8) && (!g->is_vt || cls_nullable_arg(g))) { if (!(g->kind >= K_VAR && (g->gpar_flags & 8))) return false; }
    if ((gp->gpar_flags & 16) && !g->is_vt && g->kind < K_VAR) { cls_members(g); if (g->is_abstract || !g->ctor0 || (g->ctor0->flags & 7) != 6) return false; }
    Class **cs = gpar_constraints(gp); const GCtx x = { args, n, args, n }; for (u32 i = 0; i < gp->ngcons; i++) { Class *k = cls_inflate(cs[i], &x); if (k && k != K.valuetype && !k->is_open && !g->is_open && !cls_assignable(k, g)) return false; } te(t); return true;
}
static void ck_args(ClrThread *t, Class **gp, Class **a, u32 n, const char *what) { for (u32 i = 0; i < n; i++) if (!con_ok(t, a[i], a, n, gp[i])) { char b[500]; clr_throw_new(t, "System", "ArgumentException", "GenericArguments[%u], '%s', on '%s' violates the constraint of type '%s'.", i, cls_fullname(a[i], b, sizeof b, 0), what, gp[i]->name); } }
IC(ty_inst) { Class *d = TY(0); Array *v = A(Array *, 1); if (d->kind == K_INST) d = d->gdef; Class *g[32]; if (v->len > 32) throw_arg(t, "Too many type arguments."); for (i32 i = 0; i < v->len; i++) g[i] = type_arg(t, ARR(v, Object *)[i], "types"); char b[500]; ck_args(t, d->gargs, g, (u32)v->len, cls_fullname(d, b, sizeof b, 0)); Class *c = cls_inst(d, g, (u32)v->len); te(t); cls_layout(c); te(t); RET(Object *, type_object(t, c)); }
enum { BF_IGNORECASE = 1, BF_DECLARED = 2, BF_INSTANCE = 4, BF_STATIC = 8, BF_PUBLIC = 16, BF_NONPUBLIC = 32, BF_FLATTEN = 64 };
static bool m_match(u32 flags, u32 bf, bool own) { const u32 ac = flags & 7; if (ac == 6 ? !(bf & BF_PUBLIC) : !((bf & BF_NONPUBLIC) && (own || ac != 1))) return false; return flags & M_STATIC ? (bf & BF_STATIC) && ((bf & BF_FLATTEN) || own) : (bf & BF_INSTANCE) != 0; }
static int cmp_name(const char *a, const char *b, bool ci) { return ci ? strcasecmp(a, b) : strcmp(a, b); }
IC(ty_methods) {
    Class *c = TY(0), *own = c; const char *nm = A(char *, 1); const u32 bf = A(u32, 2), lt = A(u32, 3); PArr *p = pa_new(); const bool ci = (bf & 1) || lt == 2;
    if (c->kind == K_BYREF) { RET(PArr *, pa_done(p)); return; } if (c->kind >= K_VAR) { c = K.object; own = NULL; }
    if (c->is_dlg && nm && !strcmp(nm, "Invoke") && bf == (BF_PUBLIC | BF_STATIC | BF_INSTANCE)) { cls_members(c); if (c->invoke) pa_add(p, c->invoke); RET(PArr *, pa_done(p)); return; }
    cls_vtable(c); te(t); u8 *seen = calloc(1, c->nvt / 8 + 64 + (c->is_iface ? c->nmethods : 0)); const u32 cap = (c->nvt / 8 + 64) * 8;
    for (; c; c = c->parent) {
        cls_members(c); cls_vtable(c);
        for (u32 i = 0; i < c->nmethods; i++) { Method *m = &c->methods[i]; if (m->slot >= 0 && (u32)m->slot < cap) { if (seen[m->slot >> 3] >> (m->slot & 7) & 1) continue; if (!(m->flags & M_NEWSLOT)) seen[m->slot >> 3] |= (u8)(1 << (m->slot & 7)); }
            if (m->name[0] == '.' && (!strcmp(m->name, ".ctor") || !strcmp(m->name, ".cctor"))) continue; if (!m_match(m->flags, bf, c == own)) continue; if (lt && nm && cmp_name(nm, m->name, ci)) continue; pa_add(p, m); }
        if (bf & BF_DECLARED) break;
    }
    free(seen); te(t); RET(PArr *, pa_done(p));
}
static void statics_ok(ClrThread *t, Class *c) { // module động: trường tĩnh kiểu giá trị chưa CreateType thì chính kiểu chứa nó không nạp được
    if (likely(!c->im || !c->im->dyn) || c->kind > K_INST) return; for (u32 i = 0; i < c->nfields; i++) { Class *f = c->fields[i].type; if (!(c->fields[i].flags & F_STATIC) || !f || !f->is_vt) continue; cls_layout(f); if (clr_pending_type_error()) { clr_clear_type_error(); clr_type_error("System", "TypeLoadException", "Could not load type '%s' from assembly '%s'.", c->name, c->im->name); te(t); } }
}
IC(ty_ctors) { Class *c = TY(0); const u32 bf = A(u32, 1); PArr *p = pa_new(); if (c->kind <= K_MDARRAY) { cls_members(c); te(t); if (c->kind <= K_INST && !c->is_abstract) { cls_vtable(c); te(t); if ((c->gdef ? c->gdef : c)->lack) { cls_ready(c); te(t); } } statics_ok(t, c); for (u32 i = 0; i < c->nmethods; i++) { Method *m = &c->methods[i]; if (!strcmp(m->name, ".ctor") || !strcmp(m->name, ".cctor")) { const u32 ac = m->flags & 7; if (ac == 6 ? !(bf & BF_PUBLIC) : !(bf & BF_NONPUBLIC)) continue; if (m->flags & M_STATIC ? !(bf & BF_STATIC) : !(bf & BF_INSTANCE)) continue; pa_add(p, m); } } } RET(PArr *, pa_done(p)); }
IC(ty_fields) {
    Class *c = TY(0), *own = c; const char *nm = A(char *, 1); const u32 bf = A(u32, 2), lt = A(u32, 3); PArr *p = pa_new(); const bool ci = (bf & 1) || lt == 2;
    if (c->kind <= K_INST) for (; c; c = c->parent) { cls_layout(c); for (u32 i = 0; i < c->nfields; i++) { Field *f = &c->fields[i]; if (!m_match(f->flags, bf, c == own) || (lt && nm && cmp_name(nm, f->name, ci))) continue; pa_add(p, f); } if (bf & BF_DECLARED) break; }
    te(t); RET(PArr *, pa_done(p));
}
static bool acc_same(Method *a, Method *b) { if (a->slot >= 0 && a->slot == b->slot) return true; if (a->cls->gdef && b->cls->gdef && a->cls->gdef == b->cls->gdef) { a = &a->cls->gdef->methods[a - a->cls->methods]; b = &b->cls->gdef->methods[b - b->cls->methods]; } return sig_same(a, b); }
IC(ty_props) {
    Class *c = TY(0), *own = c; const char *nm = A(char *, 1); const u32 bf = A(u32, 2), lt = A(u32, 3); PArr *p = pa_new(); const bool ci = (bf & 1) || lt == 2;
    if (c->kind <= K_MDARRAY) for (; c; c = c->parent) { Props *q = props(c); cls_vtable(c);
        for (u32 i = 0; i < q->np; i++) { Prop *x = &q->p[i]; const bool self_ = c == own; u32 fl = x->get ? x->get->flags : x->set ? x->set->flags : 0;
            const bool pub = (x->get && (x->get->flags & 7) == 6) || (x->set && (x->set->flags & 7) == 6); if (pub ? !(bf & BF_PUBLIC) : !((bf & BF_NONPUBLIC) && ((x->get && (self_ || (x->get->flags & 7) != 1)) || (x->set && (self_ || (x->set->flags & 7) != 1))))) continue;
            if (fl & M_STATIC ? !((bf & BF_STATIC) && ((bf & BF_FLATTEN) || self_)) : !(bf & BF_INSTANCE)) continue; if (lt && nm && cmp_name(nm, x->name, ci)) continue;
            bool dup = false; for (i32 k = 0; k < p->len && !dup; k++) { Prop *y = p->data[k]; if (y->cls != c && !strcmp(y->name, x->name) && !(x->get && y->get && !acc_same(x->get, y->get)) && !(x->set && y->set && !acc_same(x->set, y->set))) dup = true; } if (!dup) pa_add(p, x); }
        if (bf & BF_DECLARED) break; }
    te(t); RET(PArr *, pa_done(p));
}
IC(ty_events) { Class *c = TY(0); const char *nm = A(char *, 1); const u32 lt = A(u32, 2); PArr *p = pa_new(); Class *own = c; if (c->kind <= K_INST) for (; c; c = c->parent) { Props *q = props(c); const i32 before = p->len; for (u32 i = 0; i < q->ne; i++) { if (c != own) { const Method *m = q->e[i].get ? q->e[i].get : q->e[i].set ? q->e[i].set : q->e[i].raise; if (!m || (m->flags & 7) == 1) continue; bool dup = false; for (i32 k = 0; k < before && !dup; k++) if (!strcmp(((Prop *)p->data[k])->name, q->e[i].name)) dup = true; if (dup) continue; } if (lt && nm && cmp_name(nm, q->e[i].name, lt == 2)) continue; pa_add(p, &q->e[i]); } } RET(PArr *, pa_done(p)); }
IC(ty_nested) { Class *c = TY(0); const char *nm = A(char *, 1); const u32 bf = A(u32, 2), lt = A(u32, 3); PArr *p = pa_new(); if (c->kind <= K_INST) for (u32 i = 1; i <= c->im->t[T_NESTED].rows; i++) if (md(c->im, T_NESTED, i, 1) == c->row) { Class *n = cls_typedef(c->im, md(c->im, T_NESTED, i, 0)); if ((n->flags & 7) == 2 ? !(bf & BF_PUBLIC) : !(bf & BF_NONPUBLIC)) continue; if (lt && nm && cmp_name(nm, n->name, lt == 2 || (bf & 1))) continue; pa_add(p, n); } te(t); RET(PArr *, pa_done(p)); }
IC(ty_ifmap) {
    Class *c = TY(0), *i = TY(1); Object **ot = A(Object **, 2), **om = A(Object **, 3); cls_vtable(c); cls_vtable(i); *ot = *om = NULL; if (!cls_isinst(c, i)) return; Class *ac = cls_array(cls_get("System.Reflection", "MethodInfo")); Array *volatile x = arr_new(t, ac, i->nmethods), *volatile y = arr_new(t, ac, i->nmethods);
    for (u32 k = 0; k < i->nmethods; k++) { Method *m = itf_find(c, &i->methods[k]); Object *o = method_object(t, &i->methods[k], NULL); ARR(y, Object *)[k] = o; o = m ? method_object(t, m, NULL) : NULL; ARR(x, Object *)[k] = o; } *ot = &x->o; *om = &y->o;
}
// ---- GUID của kiểu không có GuidAttribute: MD5 như Marshal.GenerateGuidForType, để mã đăng ký COM khớp với .NET ----
typedef struct { u32 h[4]; u64 n; u8 b[64]; } Md5;
static void md5_init(Md5 *m) { *m = (Md5){ .h = { 0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476 } }; }
static void md5_blk(u32 *h, const u8 *p) {
    static const u8 r[16] = { 7, 12, 17, 22, 5, 9, 14, 20, 4, 11, 16, 23, 6, 10, 15, 21 }; static u32 k[64]; static _Atomic bool ready; if (!ready) { for (int i = 0; i < 64; i++) k[i] = (u32)(i64)floor(fabs(sin(i + 1)) * 4294967296.0); ready = true; }
    u32 a = h[0], b = h[1], c = h[2], d = h[3], w[16]; memcpy(w, p, 64);
    for (int i = 0; i < 64; i++) { u32 f; int g; if (i < 16) { f = (b & c) | (~b & d); g = i; } else if (i < 32) { f = (d & b) | (~d & c); g = (5 * i + 1) & 15; } else if (i < 48) { f = b ^ c ^ d; g = (3 * i + 5) & 15; } else { f = c ^ (b | ~d); g = (7 * i) & 15; } const u32 t = d, x = a + f + k[i] + w[g]; const int s = r[(i / 16) * 4 + (i & 3)]; d = c; c = b; b += x << s | x >> (32 - s); a = t; }
    h[0] += a; h[1] += b; h[2] += c; h[3] += d;
}
static void md5_add(Md5 *m, const void *v, size_t n) { for (const u8 *p = v; n--;) { m->b[m->n++ & 63] = *p++; if (!(m->n & 63)) md5_blk(m->h, m->b); } }
static void md5_end(Md5 *m, u8 *o) { const u64 bits = m->n * 8; const u8 x = 0x80, z = 0; md5_add(m, &x, 1); while ((m->n & 63) != 56) md5_add(m, &z, 1); md5_add(m, &bits, 8); memcpy(o, m->h, 16); }
static void md5_utf16(Md5 *m, const char *s, bool asmname) { while (*s) { u32 c = (u8)*s++; if (c >= 0xc0) { int n = c >= 0xf0 ? 3 : c >= 0xe0 ? 2 : 1; c &= 0x3f >> n; while (n-- && *s) c = c << 6 | ((u8)*s++ & 0x3f); } if (asmname) c = c == '.' || c == ' ' ? '_' : c >= 'A' && c <= 'Z' ? c + 32 : c; u16 w[2] = { (u16)c, 0 }; int k = 1; if (c > 0xffff) { c -= 0x10000; w[0] = (u16)(0xd800 | c >> 10); w[1] = (u16)(0xdc00 | (c & 0x3ff)); k = 2; } md5_add(m, w, 2ul * (size_t)k); } }
static void guid_cat(char *b, size_t n, const char *s) { strncat(b, s, n - strlen(b) - 1); }
static void guid_name(Class *c, char *b, size_t n) { if (c->nest) { guid_name(c->nest, b, n); guid_cat(b, n, "+"); } else if (*c->ns) { guid_cat(b, n, c->ns); guid_cat(b, n, "."); } guid_cat(b, n, c->name); }
static void guid_type(Class *c, char *b, size_t n) {
    static const char *const nm[] = { [ET_VOID] = "void", [ET_BOOLEAN] = "bool", [ET_CHAR] = "wchar", [ET_I1] = "int8", [ET_U1] = "unsigned int8", [ET_I2] = "int16", [ET_U2] = "unsigned int16", [ET_I4] = "int32", [ET_U4] = "unsigned int32", [ET_I8] = "int64", [ET_U8] = "unsigned int64", [ET_R4] = "float32", [ET_R8] = "float64", [ET_STRING] = "class System.String", [ET_TYPEDBYREF] = "refany", [ET_I] = "int", [ET_U] = "unsigned int", [ET_OBJECT] = "class System.Object" }; char x[24];
    switch (c->kind) {
    case K_SZARRAY: guid_type(c->elem, b, n); guid_cat(b, n, "[]"); return; case K_PTR: guid_type(c->elem, b, n); guid_cat(b, n, "*"); return; case K_BYREF: guid_type(c->elem, b, n); guid_cat(b, n, "&"); return;
    case K_MDARRAY: guid_type(c->elem, b, n); guid_cat(b, n, "["); for (int i = 1; i < c->rank; i++) guid_cat(b, n, ","); guid_cat(b, n, "]"); return;
    case K_VAR: case K_MVAR: snprintf(x, sizeof x, "%s%u", c->kind == K_VAR ? "!" : "!!", c->gpar_index); guid_cat(b, n, x); return; case K_FNPTR: guid_cat(b, n, "fnptr "); return;
    case K_INST: guid_type(c->gdef, b, n); guid_cat(b, n, "<"); for (u32 i = 0; i < c->ngargs; i++) { if (i) guid_cat(b, n, ","); guid_type(c->gargs[i], b, n); } guid_cat(b, n, ">"); return;
    }
    if (!c->is_enum && c->et < sizeof nm / sizeof *nm && nm[c->et]) { guid_cat(b, n, nm[c->et]); return; } guid_cat(b, n, c->is_vt ? "value class " : "class "); guid_name(c, b, n);
}
static u32 param_row(Method *m, u32 seq);
void cls_guid(Class *c, u8 *o); void cls_guid(Class *c, u8 *o) { // GuidAttribute hoặc băm của tên
    if (c->kind > K_INST) { memset(o, 0, 16); return; } const int k = c->kind <= K_INST ? cls_custom_attr(c->im, c->row << 5 | 3, "System.Runtime.InteropServices", "GuidAttribute") : 0;
    if (k) { const u8 *p = md_blob(c->im, md(c->im, T_CUSTOMATTR, (u32)k, 2), NULL) + 2; const u32 n = sig_u(&p); char s[40] = { 0 }; memcpy(s, p, n < 39 ? n : 39); u32 v[11]; if (sscanf(s, "%8x-%4x-%4x-%2x%2x-%2x%2x%2x%2x%2x%2x", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &v[6], &v[7], &v[8], &v[9], &v[10]) == 11) { memcpy(o, &v[0], 4); o[4] = (u8)v[1]; o[5] = (u8)(v[1] >> 8); o[6] = (u8)v[2]; o[7] = (u8)(v[2] >> 8); for (int i = 0; i < 8; i++) o[8 + i] = (u8)v[3 + i]; return; } }
    static const u8 space[16] = { 0x69, 0xf9, 0xcb, 0xc9, 0xda, 5, 0x11, 0xd1, 0x94, 8, 0, 0, 0xf8, 8, 0x34, 0x60 }; Md5 m; md5_init(&m); md5_add(&m, space, 16); Class *d = c->kind == K_INST ? c->gdef : c; char b[2048]; b[0] = 0; guid_name(d, b, sizeof b); md5_utf16(&m, b, false);
    if (d->is_iface) { // giao diện: thêm chữ ký từng phương thức
        cls_members(c); for (u32 i = 0; i < c->nmethods; i++) {
            Method *x = &c->methods[i]; const int v = cls_custom_attr(d->im, x->row << 5, "System.Runtime.InteropServices", "ComVisibleAttribute"); if (v) { const u8 *p = md_blob(d->im, md(d->im, T_CUSTOMATTR, (u32)v, 2), NULL); if (!p[2]) continue; }
            mth_sig(x); if (!x->ret) continue; b[0] = 0; if (x->hasthis) guid_cat(b, sizeof b, "instance "); if (x->ngargs) guid_cat(b, sizeof b, "generic "); if (x->vararg) guid_cat(b, sizeof b, "vararg "); guid_type(x->ret, b, sizeof b); guid_cat(b, sizeof b, "("); u32 fl[256]; const u32 np = x->nparams < 256 ? x->nparams : 256; for (u32 k = 0; k < np; k++) { const u32 r = param_row(x, k + 1); fl[k] = r ? md(x->im, T_PARAM, r, 0) : 0; }
            for (u32 k = 0, q = 0; k < np && q < np; k++, q++) { if (k) guid_cat(b, sizeof b, ","); if (fl[q] & 1) { guid_cat(b, sizeof b, "required_modifier System.Runtime.InteropServices.InAttribute"); if (++k == np) break; guid_cat(b, sizeof b, ","); } guid_type(x->params[q], b, sizeof b); } // .NET cũng đẩy lệch chữ ký tham số như vậy
            guid_cat(b, sizeof b, ")"); md5_add(&m, b, strlen(b)); for (u32 k = 0; k < np; k++) { const u8 f = (u8)fl[k]; md5_add(&m, &f, 1); }
        }
    } else { // lớp: thêm tên assembly, "TypeLib", phiên bản, khoá
        md5_utf16(&m, c->im->name, true); md5_add(&m, "TypeLib", 7); u16 v[4] = { c->im->ver[0], c->im->ver[0], c->im->ver[2], c->im->ver[3] }, mn = c->im->ver[1]; const int q = c->im->dyn ? 0 : cls_custom_attr(c->im, 1 << 5 | 14, "System.Runtime.InteropServices", "ComCompatibleVersionAttribute");
        if (q) { u32 n, w[4]; const u8 *p = md_blob(c->im, md(c->im, T_CUSTOMATTR, (u32)q, 2), &n); if (n >= 18) { memcpy(w, p + 2, 16); v[0] = v[1] = (u16)w[0]; mn = (u16)w[1]; v[2] = (u16)w[2]; v[3] = (u16)w[3]; } } md5_add(&m, v, 8); if (mn) md5_add(&m, &mn, 2); if (c->im->pubkey_len) md5_add(&m, c->im->pubkey, c->im->pubkey_len);
    }
    if (m.n & 1) md5_add(&m, "", 1); u8 r[16]; md5_end(&m, r); r[6] = (u8)((r[6] & 15) | 0x30); r[8] = (u8)((r[8] & 0x3f) | 0x80); for (int i = 0; i < 4; i++) o[i] = r[3 - i]; o[4] = r[5]; o[5] = r[4]; o[6] = r[7]; o[7] = r[6]; memcpy(o + 8, r + 8, 8);
}
IC(ty_guid) { cls_guid(TY(0), A(Array *, 1)->data); }
IC(ty_packing) { Class *c = TY(0); i32 *p = A(i32 *, 1), *s = A(i32 *, 2); const u32 k = c->kind <= K_INST ? md_find(c->im, T_CLASSLAYOUT, 2, c->row) : 0; *p = k ? (i32)md(c->im, T_CLASSLAYOUT, k, 0) : 8; *s = k ? (i32)md(c->im, T_CLASSLAYOUT, k, 1) : 0; if (!*p) *p = 8; }
IC(ty_code) { Class *c = TY(0); i32 v = 1; Class *b = c; if (c->kind != K_BYREF) { if (c->is_enum) { cls_layout(c); b = c->elem; } static const u8 m[] = { [ET_BOOLEAN] = 3, [ET_CHAR] = 4, [ET_I1] = 5, [ET_U1] = 6, [ET_I2] = 7, [ET_U2] = 8, [ET_I4] = 9, [ET_U4] = 10, [ET_I8] = 11, [ET_U8] = 12, [ET_R4] = 13, [ET_R8] = 14, [ET_STRING] = 18 }; if (b->et <= ET_STRING && m[b->et]) v = m[b->et]; else if (b == K.decimal) v = 15; else if (b == K.datetime) v = 16; else if (b == K.dbnull) v = 2; } RET(i32, v); }

static bool ref_only(ClrThread *t, Image *im, Object **exc);
static void runnable(ClrThread *t, Class *c) { // assembly động chỉ để ghi ra tệp thì không chạy được
    if (unlikely(c->im && c->im->dyn != NULL) && dyn_norun(c->im)) clr_throw_new(t, "System", "NotSupportedException", "Cannot execute code in a dynamic assembly without run access.");
}
IC(ty_create) { Class *c = TY(0); if (cls_nullable_arg(c)) { RET(u64, 0); return; } { Object *x = NULL; if (ref_only(t, c->im, &x)) clr_throw(t, x); } runnable(t, c); if (c->is_abstract || c->is_iface) clr_throw_new(t, "System", "MissingMethodException", "Cannot create an abstract class."); cls_ready(c); te(t); statics_ok(t, c); cls_init(t, c); RET(Object *, obj_new(t, c)); }
IC(ty_uninit) { // FormatterServices.GetUninitializedObject: thứ tự kiểm và loại ngoại lệ theo .NET Framework
    Class *c = TY(0); if (c->kind > K_INST) throw_arg(t, "Value does not fall within the expected range."); if (c == K.string) throw_arg(t, "Uninitialized Strings cannot be created.");
    if (c->is_abstract || c->is_iface) clr_throw_new(t, "System", "MemberAccessException", "Cannot create an abstract class."); if (c->is_open || c->is_gdef) clr_throw_new(t, "System", "MemberAccessException", "Cannot create a type for which Type.ContainsGenericParameters is true.");
    Class *n = cls_nullable_arg(c); if (n) c = n; if (cls_is_com(c)) clr_throw_new(t, "System", "NotSupportedException", "Specified method is not supported.");
    { Object *x = NULL; if (ref_only(t, c->im, &x)) clr_throw(t, x); } runnable(t, c); cls_ready(c); te(t); statics_ok(t, c); cls_init(t, c); RET(Object *, obj_new(t, c));
}
IC(ty_declmethod) { Class *c = TY(0); if (c->kind != K_VAR && c->kind != K_MVAR) clr_throw_new(t, "System", "InvalidOperationException", "Method may only be called on a Type for which Type.IsGenericParameter is true."); RET(Object *, c->kind == K_MVAR ? method_object(t, c->gpar_owner, NULL) : NULL); }
IC(ty_decltype) { Class *c = TY(0); Class *d = c->kind == K_VAR ? c->gpar_owner : c->kind == K_MVAR ? ((Method *)c->gpar_owner)->cls : c->kind <= K_INST ? c->nest : NULL; RET(Object *, d ? type_object(t, d) : NULL); }
IC(ty_fullname) {
    Class *c = TY(0); const bool full = A(u8, 1), asmq = A(u8, 2); if (full && (c->kind == K_VAR || c->kind == K_MVAR)) { RET(u64, 0); return; } const size_t cap = 16384; char *b = malloc(cap); cls_fullname(c, b, cap, full ? 1 : 0);
    if (full && asmq) { size_t n = strlen(b); n += (size_t)snprintf(b + n, cap - n, ", "); Class *e = c; while (e->kind >= K_SZARRAY && e->kind <= K_BYREF) e = e->elem; asm_fullname(e->im, b + n, cap - n); } String *s = str_utf8(t, b); free(b); RET(String *, s);
}
static void short_name(Class *c, char *b, size_t n) { switch (c->kind) { case K_SZARRAY: case K_PTR: case K_BYREF: short_name(c->elem, b, n); strncat(b, c->kind == K_SZARRAY ? "[]" : c->kind == K_PTR ? "*" : "&", n - strlen(b) - 1); break; case K_MDARRAY: short_name(c->elem, b, n); strncat(b, c->rank == 1 ? "[*" : "[", n - strlen(b) - 1); for (int i = 1; i < c->rank; i++) strncat(b, ",", n - strlen(b) - 1); strncat(b, "]", n - strlen(b) - 1); break; default: snprintf(b, n, "%s", c->name); } }
IC(ty_name) { char b[1024]; short_name(TY(0), b, sizeof b); RET(String *, str_utf8(t, b)); }
IC(ty_ns) { Class *c = TY(0); while (c->kind >= K_SZARRAY && c->kind <= K_BYREF) c = c->elem; if (c->kind == K_VAR) c = c->gpar_owner; else if (c->kind == K_MVAR) c = ((Method *)c->gpar_owner)->cls; while (c->nest) c = c->nest; RET(String *, *c->ns ? str_utf8(t, c->ns) : NULL); }
IC(ty_gargs) { Class *c = TY(0); const bool rt = A(u8, 1); RET(Array *, types_array(t, c->gargs, c->kind <= K_INST ? c->ngargs : 0, rt)); }
IC(ty_gpos) { Class *c = TY(0); RET(i32, c->kind == K_VAR || c->kind == K_MVAR ? (i32)c->gpar_index : -1); }
IC(ty_itfs) {
    Class *c = TY(0); Class *v[8]; u32 n = 0; if (c->kind >= K_VAR) { extern Class **gpar_constraints(Class *); Class **g = gpar_constraints(c); Class **w = malloc((c->ngcons + 1) * sizeof *w); for (u32 i = 0; i < c->ngcons; i++) if (g[i]->is_iface) w[n++] = g[i]; Array *x = types_array(t, w, n, false); free(w); RET(Array *, x); return; }
    cls_vtable(c); te(t); if (c->kind == K_SZARRAY && !c->elem->is_byreflike && c->elem->kind != K_PTR) { Class *d[] = { K.ilist, K.icollection, K.ienumerable, K.rolist, K.rocollection }; for (int i = 0; i < 5; i++) v[n++] = cls_inst(d[i], &c->elem, 1); }
    Class **all = malloc((c->nitf + n + 1) * sizeof *all); if (c->nitf) memcpy(all, c->itfs, c->nitf * sizeof *all); memcpy(all + c->nitf, v, n * sizeof *all); Array *x = types_array(t, all, c->nitf + n, false); free(all); RET(Array *, x);
}
static u32 ty_flags(Class *c) { return c->kind <= K_INST ? c->flags : c->kind <= K_MDARRAY ? 0x2101 : c->kind >= K_VAR ? 1 : 1; }
IC(rh_attrs) { RET(i32, (i32)ty_flags(TY(0))); }
IC(rh_token) { Class *c = TY(0); RET(u32, c->kind <= K_INST ? 0x02000000u | c->row : c->kind >= K_VAR ? 0x2a000000u | c->gpar_row : 0x02000000u); }
IC(rh_gdef) { Class *c = TY(0); RET(Object *, c->is_gdef ? type_object(t, c) : c->kind == K_INST ? type_object(t, c->gdef) : NULL); }
IC(rh_et) { Class *c = TY(0); RET(i32, c->kind == K_INST ? ET_GENERICINST : c->et == ET_TYPEDBYREF ? ET_VALUETYPE : c->et); }
IC(rh_hasinst) { Class *c = TY(0); RET(i32, c->kind <= K_INST && c->ngargs != 0); } IC(rh_isgdef) { RET(i32, TY(0)->is_gdef); } IC(rh_isvar) { Class *c = TY(0); RET(i32, c->kind == K_VAR || c->kind == K_MVAR); }
IC(rh_isinst) { Class *c = TY(0); Object *o = A(Object *, 1); Class *n = cls_nullable_arg(c); if (n) c = n; RET(i32, o && (cls_isinst(o->cls, c) || (cls_is_com(o->cls) && com_has(t, o, c)))); } // đối tượng COM: hỏi QueryInterface
IC(rh_hasrefs) { Class *c = TY(0); cls_layout(c); RET(i32, c->st == S_REF || c->has_refs); }
IC(rh_rank) { RET(i32, TY(0)->rank); }
IC(rh_asm) { RET(Object *, assembly_object(t, TY(0)->im)); } IC(rh_mod) { RET(Object *, module_object(t, TY(0)->im)); }
IC(rh_elem) { Class *c = TY(0); RET(Object *, c->kind >= K_SZARRAY && c->kind <= K_BYREF ? type_object(t, c->elem) : NULL); }
IC(rh_base) { Class *c = TY(0); if (c->kind == K_VAR || c->kind == K_MVAR) { extern Class **gpar_constraints(Class *); Class **g = gpar_constraints(c), *b = c->gpar_flags & 8 ? K.valuetype : K.object; for (u32 i = 0; i < c->ngcons; i++) if (!g[i]->is_iface) b = g[i]; RET(Object *, type_object(t, b)); return; } Class *p = c->kind == K_PTR || c->kind == K_BYREF || c->kind == K_FNPTR || c->is_iface ? NULL : c->parent; RET(Object *, p ? type_object(t, p) : NULL); }
IC(rh_assign) { Class *x = TY(0), *y = TY(1); if (x->kind <= K_INST) cls_layout(x); if (y->kind <= K_INST) cls_layout(y); RET(i32, cls_assignable(x, y)); }
IC(rh_subclass) { Class *c = A(Class *, 0), *b = A(Class *, 1); bool y = false; if (!b->is_iface) for (Class *p = c->parent; p; p = p->parent) if (p == b) y = true; if ((c->is_iface || c->kind == K_BYREF) && b == K.object) y = true; RET(i32, y); }
IC(rh_reflike) { RET(i32, TY(0)->is_byreflike); }
typedef struct { Class *k; const char *name; u16 flags; u32 token; Class **cons; } GPInfo;
IC(rh_gpinfo) { Class *c = TY(0); extern Class **gpar_constraints(Class *); Class **g = gpar_constraints(c); GPInfo *p = perm(sizeof *p); p->k = c; p->name = c->name; p->flags = (u16)c->gpar_flags; p->token = 0x2a000000u | c->gpar_row; if (c->ngcons) { p->cons = perm((c->ngcons + 1) * sizeof *p->cons); memcpy(p->cons, g, c->ngcons * sizeof *g); } RET(GPInfo *, p); }

// ---- tìm kiểu theo tên: "A.B+C`1[[X, asm],[Y]][,]&, assembly" ----
static Class *find_nested(Class *o, const char *nm, bool ci) { for (u32 i = 1; i <= o->im->t[T_NESTED].rows; i++) if (md(o->im, T_NESTED, i, 1) == o->row) { const u32 in = md(o->im, T_NESTED, i, 0); if (!cmp_name(md_name(o->im, T_TYPEDEF, in, 1), nm, ci)) return cls_typedef(o->im, in); } return NULL; }
static char *tn_plus(char *s) { for (; *s; s++) if (*s == '\\' && s[1]) s++; else if (*s == '+') return s; return NULL; } // dấu '+' không bị '\' che
static char *tn_unesc(const char *s, char *o) { char *q = o; for (; *s; s++) { if (*s == '\\' && s[1]) s++; *q++ = *s; } *q = 0; return o; }
static Class *find_in(Image *im, char *nm, bool ci) { // nm: phần tên tới trước '[' (có '+')
    char raw[1024]; char *in = tn_plus(nm); if (in) *in++ = 0; if (strchr(nm, '\\')) nm = tn_unesc(nm, raw);
    char *dot = strrchr(nm, '.'); const char *ns = ""; const char *base = nm; if (dot && dot > nm) { *dot = 0; ns = nm; base = dot + 1; }
    Class *c = image_find(im, ns, base); if (!c && ci) for (u32 i = 1; i <= im->t[T_TYPEDEF].rows && !c; i++) if (!im->nest_of[i] && !strcasecmp(md_name(im, T_TYPEDEF, i, 1), base) && !strcasecmp(md_name(im, T_TYPEDEF, i, 2), ns)) c = cls_typedef(im, i);
    if (dot && dot > nm) *dot = '.';
    while (c && in) { char *nx = tn_plus(in), w[1024]; if (nx) *nx = 0; c = find_nested(c, tn_unesc(in, w), ci); if (nx) *nx++ = '+'; in = nx; }
    return c;
}
Image *asm_by_fullname(ClrThread *t, const char *full, Image *asker); // NULL nếu không thấy
Image *asm_by_fullname(ClrThread *t, const char *full, Image *asker) {
    (void)t; char n[300]; while (*full == ' ') full++; snprintf(n, sizeof n, "%s", full); char *c = strchr(n, ','); if (c) *c = 0; size_t k = strlen(n); while (k && n[k - 1] == ' ') n[--k] = 0;
    if (!strcasecmp(n, "mscorlib.dll")) return corlib; return *n ? image_by_name(n, asker) : NULL;
}
static Class *parse_type(ClrThread *t, const char **ps, Image *asker, bool ci, bool in_br) {
    const char *s = *ps; while (*s == ' ') s++; const char *e = s; while (*e && *e != ',' && *e != '[' && *e != ']' && *e != '*' && *e != '&') { if (*e == '\\' && e[1]) e++; e++; }
    char nm[1024]; size_t n = (size_t)(e - s); if (!n || n >= sizeof nm) return NULL; memcpy(nm, s, n); nm[n] = 0; while (n && nm[n - 1] == ' ') nm[--n] = 0;
    Class *ga[32]; u32 ng = 0; s = e; const char *mods = NULL;
    if (*s == '[' && s[1] != ']' && s[1] != ',' && s[1] != '*') { s++; for (;;) { while (*s == ' ') s++; const bool br = *s == '['; if (br) s++; if (ng == 32) return NULL; Class *a = parse_type(t, &s, asker, ci, br); if (!a) return NULL; ga[ng++] = a; if (br) { if (*s != ']') return NULL; s++; } while (*s == ' ') s++; if (*s == ',') { s++; continue; } if (*s != ']') return NULL; s++; break; } }
    mods = s; while (*s == '[' || *s == '*' || *s == '&') { if (*s == '[') { s++; while (*s == ',' || *s == '*' || *s == ' ') s++; if (*s != ']') return NULL; } s++; }
    Class *c = NULL; while (*s == ' ') s++;
    if (*s == ',' && (in_br || !*ps || true)) { // tên assembly đi kèm
        const char *a = s + 1, *q = a; while (*q && *q != ']') q++;
        if (in_br || !*q) { char an[600]; size_t k = (size_t)(q - a); if (k >= sizeof an) return NULL; memcpy(an, a, k); an[k] = 0; Image *im = asm_by_fullname(t, an, asker); s = q; if (im) c = find_in(im, nm, ci); *ps = s; if (!im) return NULL; goto got; }
    }
    if (asker) c = find_in(asker, nm, ci); if (!c) c = find_in(corlib, nm, ci);
    *ps = s;
got:
    if (!c) return NULL; if (ng) { if (!c->is_gdef) return NULL; if (c->ngargs != ng) throw_arg(t, "The number of generic arguments provided doesn't equal the arity of the generic type definition."); c = cls_inst(c, ga, ng); }
    for (const char *m = mods; c && (*m == '[' || *m == '*' || *m == '&');) { if (*m == '*') { c = cls_ptr(c); m++; } else if (*m == '&') { c = cls_byref(c); m++; } else { int rk = 1; bool star = false; m++; while (*m && *m != ']') { if (*m == ',') rk++; if (*m == '*') star = true; m++; } if (*m) m++; c = rk == 1 && !star ? cls_array(c) : cls_mdarray(c, rk); } }
    return c;
}
Class *type_by_name(ClrThread *t, const char *name, Image *asker, bool ci, bool loads) { (void)loads; const char *s = name; Class *c = parse_type(t, &s, asker, ci, false); while (*s == ' ') s++; if (c && *s) return NULL; return c; }
static Image *caller_image(ClrThread *t) { for (Frame *f = t->fr; f > t->frames; f--) if (f->m->cls && !f->m->im->corlib) return f->m->im; return main_module && clr_images ? clr_images->next : corlib; }
static Image *obj_image(Object *as) { return as ? FLD(as, as->cls == K.rassembly ? FO(K.rassembly, "_mono_assembly") : fld_off(as->cls, "_mono_assembly"), Image *) : NULL; }
Object *clr_type_resolve(ClrThread *t, const char *name) { // sự kiện AppDomain.TypeResolve; NULL nếu không ai nghe
    Object *ad = dom_ad(t); if (!ad || !FLD(ad, fld_off(ad->cls, "TypeResolve"), Object *)) return NULL; String *s = str_utf8(t, name); u64 v = 0; clr_invoke(t, cls_method(ad->cls, "DoTypeResolve", 1), (u64[]){ (u64)ad, (u64)s }, &v); return (Object *)v;
}
IC(rh_byname) {
    char *n = str_c(A(String *, 0)); Object *ca = A(Object *, 2); const bool thr = A(u8, 3), ci = A(u8, 4); Image *im = ca ? obj_image(ca) : caller_image(t); clr_clear_type_error(); /* lỗi cũ còn sót của luồng không được tính cho lần tìm này */ Class *c = n ? type_by_name(t, n, im, ci, true) : NULL;
    if (!c && n && !strchr(n, ',')) { Object *as = clr_type_resolve(t, n); if (as) c = type_by_name(t, n, obj_image(as), ci, true); }
    if (c) { free(n); clr_clear_type_error(); RET(Object *, type_object(t, c)); return; }
    if (thr) { char b[700]; snprintf(b, sizeof b, "%s", n ? n : ""); free(n); if (clr_pending_type_error()) clr_throw_type_error(t); char a1[400]; asm_fullname(im, a1, sizeof a1); const char *comma = strchr(b, ','); if (comma && !strchr(b, '[')) { const char *an = comma + 1; while (*an == ' ') an++; Image *x = asm_by_fullname(t, an, im); if (!x) clr_throw_new(t, "System.IO", "FileNotFoundException", "Could not load file or assembly '%s' or one of its dependencies. The system cannot find the file specified.", an); char z[400]; asm_fullname(x, z, sizeof z); clr_throw_new(t, "System", "TypeLoadException", "Could not load type '%.*s' from assembly '%s'.", (int)(comma - b), b, z); } clr_throw_new(t, "System", "TypeLoadException", "Could not load type '%s' from assembly '%s'.", b, a1); }
    clr_clear_type_error(); free(n); RET(u64, 0);
}

// ---- phương thức, trường, thuộc tính ----
#define MTH(o) FLD(o, fld_off((o)->cls, "mhandle"), Method *)
IC(mi_info) {
    Method *m = A(Method *, 0); u8 *o = A(u8 *, 1); mth_sig(m); te(t); static Class *c; if (!c) c = cls_get("System.Reflection", "MonoMethodInfo"); cls_layout(c); Object *p = type_object(t, m->cls), *q = type_object(t, m->ret);
    FLD(o, FO(c, "parent") - OBJ_HDR, Object *) = p; FLD(o, FO(c, "ret") - OBJ_HDR, Object *) = q; FLD(o, FO(c, "attrs") - OBJ_HDR, u32) = m->flags; FLD(o, FO(c, "iattrs") - OBJ_HDR, u32) = m->iflags; FLD(o, FO(c, "callconv") - OBJ_HDR, u32) = (m->vararg ? 2 : 1) | (m->hasthis ? 0x20 : 0);
}
IC(mi_attrs) { RET(i32, A(Method *, 0)->flags); }
static Object *marshal_attr(ClrThread *t, Image *im, u32 coded);
static u32 param_row(Method *m, u32 seq) { if ((m->wrap && m->wrap < 20) || !m->row) return 0; Image *im = m->im; const u32 f = md(im, T_METHOD, m->row, 5), e = md_list_end(im, T_METHOD, m->row, 5, T_PARAM); for (u32 i = f; i < e; i++) if (md(im, T_PARAM, i, 1) == seq) return i; return 0; }
IC(mi_params) {
    Method *m = A(Method *, 0); Object *volatile mem = A(Object *, 1); mth_sig(m); te(t); static Class *ac; if (!ac) ac = cls_array(cls_get("System.Reflection", "ParameterInfo")); Array *volatile v = arr_new(t, ac, m->nparams); Class *c = K.rparam;
    for (u32 i = 0; i < m->nparams; i++) {
        Object *volatile o = obj_new(t, c); ARR(v, Object *)[i] = o; const u32 row = param_row(m, i + 1); const u32 fl = row ? md(m->im, T_PARAM, row, 0) : 0;
        FLD(o, FO(c, "AttrsImpl"), u32) = fl; Object *x = type_object(t, m->params[i]); FLD(o, FO(c, "ClassImpl"), Object *) = x; FLD(o, FO(c, "MemberImpl"), Object *) = mem; FLD(o, FO(c, "PositionImpl"), i32) = (i32)i; if (row) { String *s = str_utf8(t, md_name(m->im, T_PARAM, row, 2)); FLD(o, FO(c, "NameImpl"), String *) = s; }
        Object *d = NULL; if (fl & 0x1000) { Class *pt = m->params[i]; if (pt->kind == K_BYREF) pt = pt->elem; d = const_box(t, m->im, row << 2 | 1, cls_nullable_arg(pt) ? NULL : pt); }
        if (!d && row && !(fl & 0x1000)) { const int k = cls_custom_attr(m->im, row << 5 | 4, "System.Runtime.CompilerServices", "DecimalConstantAttribute"); if (k) { const u8 *p = md_blob(m->im, md(m->im, T_CUSTOMATTR, (u32)k, 2), NULL) + 2; u32 q[4]; u8 y[16]; memcpy(y, p, 14); i32 hi, mid, lo; memcpy(&hi, y + 2, 4); memcpy(&mid, y + 6, 4); memcpy(&lo, y + 10, 4); q[0] = (u32)y[0] << 16 | (y[1] ? 0x80000000u : 0); q[1] = (u32)hi; q[2] = (u32)lo; q[3] = (u32)mid; cls_ready(K.decimal); d = obj_box(t, K.decimal, q); } }
        if (!d && !(fl & 0x1000)) { static Object *dbn; if (!dbn) { cls_init(t, K.dbnull); dbn = *(Object **)static_addr(t, cls_field(K.dbnull, "Value")); gc_root(&dbn); } static Object *mis; if (!mis) { cls_init(t, K.missing); mis = *(Object **)static_addr(t, cls_field(K.missing, "Value")); gc_root(&mis); } d = fl & 0x10 ? mis : dbn; }
        FLD(o, FO(c, "DefaultValueImpl"), Object *) = d; if (fl & 0x2000) { Object *q = marshal_attr(t, m->im, row << 1 | 1); FLD(o, FO(c, "marshalAs"), Object *) = q; }
    }
    RET(Array *, v);
}
IC(mi_fromhandle) { // c: lớp khai báo cụ thể khi phương thức thuộc lớp generic
    Method *m = A(Method *, 0); Class *c = A(Class *, 1); const bool ck = A(u8, 2);
    if (c && ck && c != m->cls && c->kind <= K_INST) {
        Class *dc = c->gdef ? c->gdef : c, *dm = m->cls->gdef ? m->cls->gdef : m->cls; if (dc != dm) { Class *p = c; while (p && (p->gdef ? p->gdef : p) != dm) p = p->parent; if (!p) { RET(u64, 0); return; } if (!dm->is_gdef) p = m->cls; dc = p->gdef ? p->gdef : p; c = p; }
        if (dm->is_gdef) { Method *b = m->gdef ? m->gdef : m; cls_members(dc); cls_members(b->cls); b = &dc->methods[b - b->cls->methods]; if (c != dc) b = mth_on(c, b); m = m->gdef ? mth_inst(b, m->gargs, m->ngargs) : b; te(t); }
    }
    RET(Object *, m ? method_object(t, m, c) : NULL);
}
IC(mi_name) { RET(String *, str_utf8(t, MTH(A(Object *, 0))->name)); }
IC(mi_token) { Object *o = A(Object *, 0); const Method *m = MTH(o); RET(u32, 0x06000000u | (m->im->dyn ? dyn_mtok(m->im, m->row) : m->row)); }
IC(mi_base) {
    Object *o = A(Object *, 0); const bool def = A(u8, 1); Method *m = MTH(o); if (m->gdef) m = m->gdef; cls_vtable(m->cls); if (!(m->flags & M_VIRTUAL) || m->slot < 0 || m->cls->is_iface || (m->flags & M_NEWSLOT)) { RET(Object *, def && !m->ngargs ? method_object(t, m, NULL) : o); return; }
    Method *b = m; for (Class *p = m->cls->parent; p; p = p->parent) { cls_vtable(p); if ((u32)m->slot >= p->nvt) break; for (u32 i = 0; i < p->nmethods; i++) if (p->methods[i].slot == m->slot && (p->methods[i].flags & M_VIRTUAL)) { b = &p->methods[i]; break; } if (!def && b != m) break; } RET(Object *, method_object(t, b, NULL));
}
IC(mi_pinvoke) { Method *m = MTH(A(Object *, 0)); u32 *f = A(u32 *, 1); Object **e = A(Object **, 2), **d = A(Object **, 3); const u32 r1 = md_find(m->im, T_IMPLMAP, 1, m->row << 1 | 1); *f = md(m->im, T_IMPLMAP, r1, 0); String *s = str_utf8(t, md_name(m->im, T_IMPLMAP, r1, 2)); *e = &s->o; s = str_utf8(t, md_name(m->im, T_MODULEREF, md(m->im, T_IMPLMAP, r1, 3), 0)); *d = &s->o; }
IC(mi_make) { Object *o = A(Object *, 0); Array *v = A(Array *, 1); Method *m = MTH(o); if (m->gdef) m = m->gdef; Class *g[32]; if (v->len > 32 || (u32)v->len != m->ngargs) throw_arg(t, "Incorrect length"); for (i32 i = 0; i < v->len; i++) g[i] = type_arg(t, ARR(v, Object *)[i], "typeArguments"); ck_args(t, m->gargs, g, m->ngargs, m->name); Method *n = mth_inst(m, g, (u32)v->len); te(t); RET(Object *, method_object(t, n, NULL)); }
IC(mi_gargs) { Method *m = MTH(A(Object *, 0)); RET(Array *, types_array(t, m->gargs, m->ngargs, false)); }
IC(mi_gdef) { Object *o = A(Object *, 0); Method *m = MTH(o); RET(Object *, !m->ngargs ? NULL : m->gdef ? method_object(t, m->gdef, NULL) : o); }
IC(mi_isgdef) { Method *m = MTH(A(Object *, 0)); RET(i32, m->ngargs && !m->gdef); } IC(mi_isgen) { RET(i32, MTH(A(Object *, 0))->ngargs != 0); }
Object *clr_invoke_obj(ClrThread *t, Method *m, Object *self_, Object **argv, int n, Object **exc) { // tham số đã đóng hộp
    (void)exc; mth_sig(m); te(t); if (n != m->nparams) clr_throw_new(t, "System.Reflection", "TargetParameterCountException", "Parameter count mismatch.");
    Object *volatile me = self_; if (m->hasthis && (m->flags & M_VIRTUAL) && me) { Method *v = vt_find(me->cls, m); if (v) { m = v; mth_sig(m); } } else if (me && me->cls->proxy_of && m->cls == K.object && m->is_icall) m = px_method(m); // GetType và bạn bè: hỏi RealProxy; phương thức của lớp MarshalByRefObject tự kiểm ở đầu
    Array *volatile keep = arr_new(t, K.a_object, n); u64 *buf = calloc(1, m->argsize + 16), *q = buf; Object *err = NULL; if (m->hasthis) *q++ = (u64)me + m->thisadj;
    for (int i = 0; i < n && !err; i++) {
        Class *p = m->params[i]; Object *v = argv[i]; cls_layout(p);
        if (p->kind == K_BYREF) { Class *e = p->elem; cls_layout(e); if (e->st == S_REF) { if (v && !cls_isinst(v->cls, e) && !(cls_is_com(v->cls) && com_has(t, v, e))) goto bad; ARR(keep, Object *)[i] = v; *q++ = (u64)&ARR(keep, Object *)[i]; } else { cls_ready(e); Object *b = obj_new(t, e); if (!val_from_obj(t, e, v, b + 1)) goto bad; ARR(keep, Object *)[i] = b; *q++ = (u64)(b + 1); } }
        else { if (p->st == S_REF && v && cls_is_com(v->cls) && com_has(t, v, p)) *(Object **)q = v; else if (!val_from_obj(t, p, v, q)) goto bad; if (p->st == S_IP) *(i64 *)q = *(i32 *)q; else if (p->st < S_I4) *(i32 *)q = p->st == S_I1 ? *(i8 *)q : p->st == S_U1 ? *(u8 *)q : p->st == S_I2 ? *(i16 *)q : *(u16 *)q; q = (u64 *)((u8 *)q + ((p->vsize + 7) & ~7u)); }
        continue;
    bad: { free(buf); char x[500], y[500]; clr_throw_new(t, "System", "ArgumentException", "Object of type '%s' cannot be converted to type '%s'.", v ? cls_fullname(v->cls, x, sizeof x, 0) : "null", cls_fullname(p, y, sizeof y, 0)); }
    }
    // buf nằm ngoài vùng GC thấy, nhưng clr_invoke chép ngay vào ngăn xếp .NET; cho tới đó argv và keep giữ mọi đối tượng
    u64 *out = calloc(1, m->rsize + 16); extern void clr_invoke_buf(ClrThread *, Method *, u64 *, u64 *); clr_invoke(t, m, buf, out); free(buf);
    for (int i = 0; i < n; i++) if (m->params[i]->kind == K_BYREF) { Object *b = ARR(keep, Object *)[i]; if (cls_nullable_arg(m->params[i]->elem)) b = obj_box(t, m->params[i]->elem, b + 1); argv[i] = b; }
    Object *r = NULL; Class *rt = m->ret; if (rt->st == S_REF) r = *(Object **)out; else if (rt->kind == K_BYREF) { r = rt->elem->st == S_REF ? **(Object ***)out : obj_box(t, rt->elem, *(void **)out); } else if (rt->kind == K_PTR) { cls_ready(K.i); r = obj_box(t, K.i, out); } else if (rt->st != S_VOID) { cls_ready(rt); r = obj_box(t, rt, out); }
    free(out); return r;
}
// BeginInvoke, EndInvoke của delegate: AsyncResult.object_data giữ { tham số, kết quả, ngoại lệ }
#define AR(o, n, T) FLD(o, fld_off((o)->cls, n), T)
Object *clr_box_at(ClrThread *t, Class *p, const void *v); static Object *box_at(ClrThread *t, Class *p, const void *v) { cls_layout(p); if (p->kind == K_BYREF) { p = p->elem; cls_layout(p); v = *(void *const *)v; } if (p->st == S_REF) return *(Object *const *)v; if (p->kind == K_PTR || p->kind == K_FNPTR) p = K.i; cls_ready(p); return obj_box(t, p, v); }
Object *clr_box_at(ClrThread *t, Class *p, const void *v) { return box_at(t, p, v); }
static u32 arg_size(Class *p) { cls_layout(p); return p->st == S_VT ? (p->vsize + 7) & ~7u : 8; }
void dlg_begin(ClrThread *t, Method *m, u8 *a, u8 *r); void dlg_begin(ClrThread *t, Method *m, u8 *a, u8 *r) {
    const int n = m->nparams - 2; Array *volatile v = arr_new(t, K.a_object, n), *volatile data = arr_new(t, K.a_object, 3); ARR(data, Object *)[0] = &v->o; u8 *q = a + 8;
    for (int i = 0; i < n; i++) { ARR(v, Object *)[i] = box_at(t, m->params[i], q); q += arg_size(m->params[i]); }
    static Class *c; static Method *queue; if (!c) { c = cls_get("System.Runtime.Remoting.Messaging", "AsyncResult"); cls_ready(c); queue = cls_method(cls_get("System.Threading", "ThreadPool"), "UnsafeQueueCustomWorkItem", 2); }
    Object *volatile o = obj_new(t, c); AR(o, "async_delegate", Object *) = *(Object **)a; AR(o, "async_callback", Object *) = ((Object **)q)[0]; AR(o, "async_state", Object *) = ((Object **)q)[1]; AR(o, "object_data", Object *) = &data->o;
    clr_invoke(t, queue, (u64[]){ (u64)o, 0 }, NULL); *(Object **)r = o;
}
IC(dlg_boxed) { Object *d = A(Object *, 0); Array *v = A(Array *, 1); RET(Object *, clr_invoke_obj(t, d->cls->invoke, d, ARR(v, Object *), v->len, NULL)); }
IC(ar_invoke) {
    Object *volatile o = A(Object *, 0); static Method *call; if (!call) { Method *x = perm(sizeof *x); *x = (Method){ .cls = K.object, .name = "Invoke", .im = K.object->im, .is_icall = true, .icall = dlg_boxed, .argsize = 16, .rsize = 8, .resolved = 1, .slot = -1, .flags = M_STATIC, .ret = K.object, .nparams = 0 }; call = x; }
    Array *volatile data = AR(o, "object_data", Array *); Object *res = NULL; Object *volatile x = clr_invoke_catch(t, call, (u64[]){ (u64)AR(o, "async_delegate", Object *), (u64)ARR(data, Object *)[0] }, &res);
    if (x) ARR(data, Object *)[2] = x; else ARR(data, Object *)[1] = res;
    clr_invoke(t, cls_method(o->cls, "SyncProcessMessage", 1), (u64[]){ (u64)o, 0 }, (u64[2]){ 0 }); RET(Object *, res);
}
void dlg_end(ClrThread *t, Method *m, u8 *a, u8 *r); void dlg_end(ClrThread *t, Method *m, u8 *a, u8 *r) {
    const int n = m->nparams - 1; Object *volatile o = *(Object **)(a + 8 + 8 * n); if (!o) throw_argnull(t, "result");
    if (strcmp(o->cls->name, "AsyncResult") || AR(o, "async_delegate", Object *) != *(Object **)a) clr_throw_new(t, "System", "InvalidOperationException", "The IAsyncResult object provided does not match this delegate.");
    if (AR(o, "endinvoke_called", u8)) clr_throw_new(t, "System", "InvalidOperationException", "EndInvoke can only be called once for each asynchronous operation."); AR(o, "endinvoke_called", u8) = 1;
    clr_invoke(t, cls_method(o->cls, "EndInvoke", 0), (u64[]){ (u64)o }, (u64[2]){ 0 }); Array *data = AR(o, "object_data", Array *); extern _Noreturn void clr_rethrow(ClrThread *, Object *);
    if (ARR(data, Object *)[2]) clr_rethrow(t, ARR(data, Object *)[2]);
    Method *inv = m->cls->invoke; mth_sig(inv); Array *v = (Array *)ARR(data, Object *)[0]; int k = 0;
    for (int i = 0; i < inv->nparams && k < n; i++) if (inv->params[i]->kind == K_BYREF) { Class *e = inv->params[i]->elem; void *at = *(void **)(a + 8 + 8 * k++); Object *x = ARR(v, Object *)[i]; cls_layout(e); if (e->st == S_REF) *(Object **)at = x; else val_from_obj(t, e, x, at); }
    if (m->ret->st == S_VOID) return;
    Object *x = ARR(data, Object *)[1]; if (m->ret->st == S_REF) { *(Object **)r = x; return; } u64 *z = calloc(1, m->rsize + 8); val_from_obj(t, m->ret, x, z);
    if (m->ret->st == S_IP) *z = (u64)(i64)*(i32 *)z; else if (m->ret->st < S_I4) *z = (u64)(m->ret->st == S_I1 ? *(i8 *)z : m->ret->st == S_U1 ? *(u8 *)z : m->ret->st == S_I2 ? *(i16 *)z : *(u16 *)z); memcpy(r, z, m->rsize); free(z);
}
static Array *arr_jagged(ClrThread *t, Class *c, const i32 *d, u32 n) { // new T[d0][] rồi tạo luôn các mảng con
    if (d[0] < 0) clr_throw_new(t, "System", "OverflowException", "Arithmetic operation resulted in an overflow."); Array *volatile a = arr_new(t, c, d[0]); if (n > 1) for (i32 i = 0; i < d[0]; i++) { Array *e = arr_jagged(t, c->elem, d + 1, n - 1); ARR(a, Object *)[i] = &e->o; } return a;
}
static bool ref_only(ClrThread *t, Image *im, Object **exc) { if (!im || !im->refonly) return false; *exc = clr_exc_new(t, "System", "InvalidOperationException", "The requested operation is invalid in the ReflectionOnly context."); return true; }
IC(mi_invoke) {
    Object *mi = A(Object *, 0), *volatile o = A(Object *, 1); Array *volatile p = A(Array *, 2); Object **exc = A(Object **, 3); *exc = NULL; Method *m = MTH(mi); mth_sig(m); te(t); const bool ctor = mi->cls == K.rctor; Object *made = NULL; if (ref_only(t, m->im, exc)) { RET(u64, 0); return; }
    if (unlikely(m->cls->im && m->cls->im->dyn != NULL) && dyn_norun(m->cls->im)) { *exc = clr_exc_new(t, "System", "NotSupportedException", "Cannot invoke a method in a dynamic assembly without run access."); RET(u64, 0); return; }
    if (m->is_open) clr_throw_new(t, "System", "InvalidOperationException", "Late bound operations cannot be performed on types or methods for which ContainsGenericParameters is true.");
    if (!ctor && m->hasthis) { if (!o) { *exc = clr_exc_new(t, "System.Reflection", "TargetException", "Non-static method requires a target."); RET(u64, 0); return; } { Class *n = cls_nullable_arg(m->cls); if (n && o->cls == n) { cls_ready(m->cls); Object *volatile w = obj_new(t, m->cls); val_from_obj(t, m->cls, o, w + 1); o = w; } } if (!cls_isinst(o->cls, m->cls)) { *exc = clr_exc_new(t, "System.Reflection", "TargetException", "Object does not match target type."); RET(u64, 0); return; } }
    if (m->ret && m->ret->kind == K_BYREF) { *exc = clr_exc_new(t, "System", "NotSupportedException", "ByRef return value not supported in reflection invocation."); RET(u64, 0); return; }
    if ((m->flags & M_ABSTRACT) && !m->hasthis) clr_throw_new(t, "System", "InvalidOperationException", "Cannot invoke abstract method.");
    if (m->vararg) { *exc = clr_exc_new(t, "System", "NotSupportedException", "Vararg calling convention not supported."); RET(u64, 0); return; }
    if ((p ? p->len : 0) != m->nparams) { *exc = clr_exc_new(t, "System.Reflection", "TargetParameterCountException", "Parameter count mismatch."); RET(u64, 0); return; }
    if (ctor && !o && !(m->flags & M_STATIC)) {
        Class *c = m->cls; if (c->kind == K_SZARRAY || c->kind == K_MDARRAY) { i32 d[64], lo[32]; for (u32 i = 0; i < m->nparams; i++) if (!val_from_obj(t, K.i4, ARR(p, Object *)[i], &d[i])) throw_arg(t, "Object cannot be converted to type 'System.Int32'.");
            if (c->kind == K_SZARRAY) { RET(Array *, arr_jagged(t, c, d, m->nparams)); return; } const bool low = m->nparams == 2u * c->rank; if (low) for (u32 i = 0; i < c->rank; i++) { lo[i] = d[2 * i]; d[i] = d[2 * i + 1]; } RET(Array *, arr_new_md(t, c, d, low ? lo : NULL)); return; }
        if (c->is_abstract) { *exc = clr_exc_new(t, "System", "MemberAccessException", "Cannot create an abstract class."); RET(u64, 0); return; }
        cls_ready(c); te(t); cls_init(t, c);
        if (c == K.string) { u64 b[8] = { 0 }; for (u32 i = 0; i < m->nparams; i++) val_from_obj(t, m->params[i], ARR(p, Object *)[i], &b[i]); if (!m->icall) m->icall = icall_find(m); Object *s = NULL; m->icall(t, (u8 *)b, &s); RET(Object *, s); return; }
        made = o = px_mbr(c) ? px_new(t, c) : obj_new(t, c); // ContextBoundObject tạo qua reflection cũng phải có Context đúng
    }
    Object *volatile keep = made; Object *res = clr_invoke_obj(t, m, o, p ? ARR(p, Object *) : NULL, p ? p->len : 0, exc); if (keep && cls_nullable_arg(m->cls)) { RET(Object *, obj_box(t, m->cls, keep + 1)); return; } RET(Object *, keep ? keep : res);
}
#define FH(o) FLD(o, FO(K.rfield, "fhandle"), Field *)
IC(fi_parent) { Object *o = A(Object *, 0); RET(Object *, type_object(t, A(u8, 1) ? FH(o)->cls : FLD(o, FO(K.rfield, "klass"), Class *))); }
IC(fi_type) { { Class *c = FH(A(Object *, 0))->type; if (c && c->kind == K_INST && unlikely(c->im->dyn != NULL)) { cls_layout(c); te(t); } } RET(Object *, type_object(t, FH(A(Object *, 0))->type)); }
IC(fi_offset) { RET(i32, (i32)FH(A(Object *, 0))->offset); }
IC(fi_token) { RET(u32, 0x04000000u | FH(A(Object *, 0))->row); }
IC(fi_fromhandle) { Field *f = A(Field *, 0); Class *c = A(Class *, 1); if (!f) { RET(u64, 0); return; } if (c && c != f->cls && c->kind == K_INST && f->cls == c->gdef) { cls_layout(c); f = &c->fields[f - f->cls->fields]; } else if (c) { Class *k = c; while (k && k != f->cls) k = k->parent; if (!k) { RET(u64, 0); return; } } RET(Object *, field_object(t, f, c)); }
static void *field_place(ClrThread *t, Field *f, Object *o) { if (f->flags & F_STATIC) { cls_init(t, f->cls); return static_addr(t, f); } if (!o) throw_nre(t); return (u8 *)o + OBJ_HDR + f->offset; }
IC(fi_get) { Object *fi = A(Object *, 0), *volatile o = A(Object *, 1); Field *f = FH(fi); { Object *x = NULL; if (ref_only(t, f->cls->im, &x)) clr_throw(t, x); } if (f->flags & F_LITERAL) { RET(Object *, const_box(t, f->cls->im, f->row << 2, f->type)); return; } if (f->cls->is_open) clr_throw_new(t, "System", "InvalidOperationException", "Late bound operations cannot be performed on fields with types for which Type.ContainsGenericParameters is true."); if (o && ((Object *)o)->cls->proxy_of && !(f->flags & F_STATIC)) o = px_load(t, o, f, true); void *p = field_place(t, f, o); if (f->type->st == S_REF) { RET(Object *, *(Object **)p); return; } if (f->type->kind == K_PTR) { static Method *bx; if (!bx) bx = cls_method(cls_get("System.Reflection", "Pointer"), "Box", 2); Object *q = NULL; clr_invoke(t, bx, (u64[]){ *(u64 *)p, (u64)type_object(t, f->type) }, &q); RET(Object *, q); return; } cls_ready(f->type); RET(Object *, obj_box(t, f->type, p)); }
// TypedReference {type, Value, Type}: cùng bố cục với OP_MKREF
static void tr_get(void *p, Class **c, u8 **at) { cls_layout(K.typedref); *c = *(Class **)((u8 *)p + cls_field(K.typedref, "type")->offset); *at = *(u8 **)((u8 *)p + cls_field(K.typedref, "Value")->offset); }
IC(tr_obj) { Class *c; u8 *at; tr_get(A(void *, 0), &c, &at); if (!c) { RET(Object *, NULL); return; } RET(Object *, clr_box_at(t, c, at)); }
// ArgIterator { sig, args, next_arg, num_args }: args trỏ mảng do va_pack dựng; ô ẩn trong khung của hàm vararg giữ nó sống
static Class *ai_cls(void) { static Class *c; if (!c) c = cls_get("System", "ArgIterator"); return c; }
#define AI(p, n, T) (*(ALIAS(T) *)((u8 *)(p) + cls_field(ai_cls(), n)->offset))
IC(ai_setup) { u8 *it = A(u8 *, 0); Array *v = A(Array *, 1); cls_layout(ai_cls()); AI(it, "args", Array *) = v; AI(it, "next_arg", i32) = 0; AI(it, "num_args", i32) = v->len / 2; }
static void ai_ref(u8 *it, u8 *res, Class *as) { Array *v = AI(it, "args", Array *); const i32 i = AI(it, "next_arg", i32)++; Object **q = &ARR(v, Object *)[2 * i]; Class *c = type_class(q[0]); u8 *at = c->st == S_REF ? (u8 *)&q[1] : (u8 *)(q[1] + 1); if (as) c = as; cls_layout(K.typedref); *(Class **)(res + cls_field(K.typedref, "type")->offset) = c; *(u8 **)(res + cls_field(K.typedref, "Value")->offset) = at; *(Class **)(res + cls_field(K.typedref, "Type")->offset) = c; }
IC(ai_next) { ai_ref(A(u8 *, 0), A(u8 *, 1), NULL); } 
IC(ai_nextas) { // tham số kế tiếp có đúng kiểu đó, bỏ qua các tham số kiểu khác; hết thì TypedReference rỗng
    u8 *it = A(u8 *, 0); Array *v = AI(it, "args", Array *); i32 i = AI(it, "next_arg", i32); while (2 * i < v->len && type_class(ARR(v, Object *)[2 * i]) != A(Class *, 2)) i++; AI(it, "next_arg", i32) = i;
    if (2 * i >= v->len) { memset(A(u8 *, 1), 0, K.typedref->vsize); return; } ai_ref(it, A(u8 *, 1), A(Class *, 2)); }
IC(ai_type) { u8 *it = A(u8 *, 0); RET(Class *, type_class(ARR(AI(it, "args", Array *), Object *)[2 * AI(it, "next_arg", i32)])); }
IC(tr_make) {
    u8 *res = A(u8 *, 0); Object *o = A(Object *, 1); Array *fl = A(Array *, 2); Class *last = TY(3); u8 *at = (u8 *)o + OBJ_HDR; for (i32 i = 0; i < fl->len; i++) at += ARR(fl, Field *)[i]->offset;
    cls_layout(K.typedref); *(Class **)(res + cls_field(K.typedref, "type")->offset) = last; *(u8 **)(res + cls_field(K.typedref, "Value")->offset) = at; *(Class **)(res + cls_field(K.typedref, "Type")->offset) = last;
}
IC(fi_setdirect) {
    Field *f = FH(A(Object *, 0)); Class *c; u8 *at; tr_get(A(void *, 2), &c, &at); Object *v = A(Object *, 3); if (!c || !at) throw_nre(t); u8 *base = c->is_vt ? at : *(u8 **)at; if (!base) throw_nre(t);
    if (!cls_is(c->is_vt ? c : ((Object *)base)->cls, f->cls)) throw_arg(t, "The TypedReference does not match the declaring type of the field."); u8 *p = base + (c->is_vt ? 0 : OBJ_HDR) + f->offset;
    if (f->type->st == S_REF) { if (v && !cls_isinst(v->cls, f->type)) throw_arg(t, "Object cannot be converted to the type of the field."); *(Object **)p = v; } else if (!val_from_obj(t, f->type, v, p)) { if (v) throw_arg(t, "Object cannot be converted to the type of the field."); memset(p, 0, f->type->vsize); }
}
IC(fi_set) { Object *fi = A(Object *, 0), *volatile o = A(Object *, 1), *volatile v = A(Object *, 2); Field *f = FH(fi); Object *x_ = NULL; if (ref_only(t, f->cls->im, &x_)) clr_throw(t, x_); Object *volatile px = o && ((Object *)o)->cls->proxy_of && !(f->flags & F_STATIC) ? o : NULL; if (px) o = px_load(t, px, f, false); void *p = field_place(t, f, o); u64 tmp[128]; u8 *b = f->type->vsize > sizeof tmp ? malloc(f->type->vsize) : (u8 *)tmp; if (!val_from_obj(t, f->type, v, b)) { char x[500], y[500]; clr_throw_new(t, "System", "ArgumentException", "Object of type '%s' cannot be converted to type '%s'.", cls_fullname(v->cls, x, sizeof x, 0), cls_fullname(f->type, y, sizeof y, 0)); } memcpy(p, b, f->type->vsize); if (b != (u8 *)tmp) free(b); if (px) px_store(t, px, f, o); }
IC(fi_const) { Field *f = FH(A(Object *, 0)); if (!(f->flags & F_LITERAL)) clr_throw_new(t, "System", "InvalidOperationException", "Operation is not valid due to the current state of the object."); RET(Object *, const_box(t, f->cls->im, f->row << 2, NULL)); }
static Class *const_class(u8 et) { switch (et) { case ET_BOOLEAN: return K.boolean; case ET_CHAR: return K.char_; case ET_I1: return K.i1; case ET_U1: return K.u1; case ET_I2: return K.i2; case ET_U2: return K.u2; case ET_I4: return K.i4; case ET_U4: return K.u4; case ET_I8: return K.i8; case ET_U8: return K.u8_; case ET_R4: return K.r4; case ET_R8: return K.r8; } return NULL; }
Object *const_box(ClrThread *t, Image *im, u32 parent, Class *as) {
    const u32 k = md_find(im, T_CONSTANT, 1, parent); if (!k) return NULL; const u8 et = (u8)md(im, T_CONSTANT, k, 0); u32 n; const u8 *p = md_blob(im, md(im, T_CONSTANT, k, 2), &n);
    if (et == ET_STRING) return &str_u16(t, (const u16 *)p, (i32)(n / 2))->o; if (et == ET_CLASS) return NULL; Class *c = const_class(et); if (as && as->is_enum) c = as; if (!c) return NULL; cls_ready(c); u64 v = 0; memcpy(&v, p, n < 8 ? n : 8); return obj_box(t, c, &v);
}
#define PH(o) FLD(o, FO(K.rprop, "prop"), Prop *)
IC(pi_info) {
    Object *o = A(Object *, 0); u8 *i = A(u8 *, 1); const u32 rq = A(u32, 2); Prop *p = PH(o); static Class *c; if (!c) c = cls_get("System.Reflection", "MonoPropertyInfo"); Class *rc = FLD(o, FO(K.rprop, "klass"), Class *); Object *x;
#define PUT(n, v) (x = (v), FLD(i, FO(c, n) - OBJ_HDR, Object *) = x)
    if (rq & 1) FLD(i, FO(c, "attrs") - OBJ_HDR, u32) = p->flags; if (rq & 2) PUT("get_method", p->get && ((p->get->flags & 7) != 1 || rc == p->cls) ? method_object(t, p->get, rc) : NULL); if (rq & 4) PUT("set_method", p->set && ((p->set->flags & 7) != 1 || rc == p->cls) ? method_object(t, p->set, rc) : NULL);
    if (rq & 8) PUT("parent", type_object(t, rc)); if (rq & 16) PUT("declaring_type", type_object(t, p->cls)); if (rq & 32) PUT("name", &str_utf8(t, p->name)->o);
}
IC(pi_token) { RET(u32, 0x17000000u | PH(A(Object *, 0))->row); } IC(pi_default) { Prop *p = PH(A(Object *, 0)); if (!md_find(p->im, T_CONSTANT, 1, p->row << 2 | 2)) clr_throw_new(t, "System", "InvalidOperationException", "Literal value was not found."); RET(Object *, const_box(t, p->im, p->row << 2 | 2, NULL)); }
IC(pi_fromhandle) { Prop *p = A(Prop *, 0); Class *c = A(Class *, 1); RET(Object *, prop_object(t, p, c ? c : p->cls)); }
// modreq, modopt đứng đầu một kiểu trong chữ ký; .NET liệt kê từ trong ra ngoài
extern void sig_skip1(const u8 **p);
static Array *mods_of(ClrThread *t, Image *im, const u8 *s, const GCtx *g, bool opt) {
    Class *v[64]; u32 n = 0; for (;; ) { if (*s == ET_PINNED || *s == ET_BYREF) { s++; continue; } if (*s != ET_CMOD_REQD && *s != ET_CMOD_OPT) break; const bool o = *s++ == ET_CMOD_OPT; const u32 k = sig_u(&s); static const u8 tb[4] = { T_TYPEDEF, T_TYPEREF, T_TYPESPEC, 0 }; if (o != opt || n == 64) continue; Class *c = cls_token(im, (u32)tb[k & 3] << 24 | k >> 2, g); te(t); v[n++] = c; }
    for (u32 i = 0; i < n / 2; i++) { Class *x = v[i]; v[i] = v[n - 1 - i]; v[n - 1 - i] = x; } return types_array(t, v, n, false);
}
IC(fi_mods) { Field *f = FH(A(Object *, 0)); const bool opt = A(u8, 1); if (!f->row || f->cls->kind > K_INST) { RET(Array *, arr_new(t, K.a_type, 0)); return; } const GCtx g = cls_ctx(f->cls); RET(Array *, mods_of(t, f->cls->im, md_blob(f->cls->im, md(f->cls->im, T_FIELD, f->row, 2), NULL) + 1, &g, opt)); }
IC(pa_mods) { // (kiểu, thành viên, vị trí, tuỳ chọn)
    Object *mem = A(Object *, 1); const i32 pos = A(i32, 2); const bool opt = A(u8, 3); Image *im; const u8 *s; GCtx g; if (!mem) { RET(u64, 0); return; }
    if (mem->cls == K.rmethod || mem->cls == K.rctor) { Method *m = MTH(mem); if (!m->row || m->wrap || m->cls->kind > K_INST) { RET(u64, 0); return; } im = m->im; g = mth_ctx(m); s = md_blob(im, md(im, T_METHOD, m->row, 4), NULL); }
    else if (mem->cls == K.rprop) { Prop *p = PH(mem); im = p->im; g = cls_ctx(p->cls); s = md_blob(im, md(im, T_PROPERTY, p->row, 2), NULL); } else { RET(u64, 0); return; }
    if (*s++ & 0x10) sig_u(&s); sig_u(&s); for (i32 i = -1; i < pos; i++) sig_skip1(&s); RET(Array *, mods_of(t, im, s, &g, opt));
}
IC(pi_mods) { Prop *p = PH(A(Object *, 0)); const GCtx g = cls_ctx(p->cls); const u8 *s = md_blob(p->im, md(p->im, T_PROPERTY, p->row, 2), NULL) + 1; sig_u(&s); RET(Array *, mods_of(t, p->im, s, &g, A(u8, 1))); }
#define EH(o) FLD(o, FO(K.revent, "handle"), Prop *)
IC(ei_info) {
    Object *o = A(Object *, 0); u8 *i = A(u8 *, 1); Prop *p = EH(o); static Class *c; if (!c) c = cls_get("System.Reflection", "MonoEventInfo"); Class *rc = FLD(o, FO(K.revent, "klass"), Class *); Object *x; memset(i, 0, c->vsize);
    PUT("reflected_type", type_object(t, rc)); PUT("declaring_type", type_object(t, p->cls)); PUT("name", &str_utf8(t, p->name)->o); if (p->get) PUT("add_method", method_object(t, p->get, rc)); if (p->set) PUT("remove_method", method_object(t, p->set, rc)); if (p->raise) PUT("raise_method", method_object(t, p->raise, NULL)); FLD(i, FO(c, "attrs") - OBJ_HDR, u32) = p->flags; PUT("other_methods", &arr_new(t, cls_array(cls_get("System.Reflection", "MethodInfo")), 0)->o);
#undef PUT
}
IC(ei_token) { RET(u32, 0x14000000u | EH(A(Object *, 0))->row); } IC(ei_fromhandle) { Prop *p = A(Prop *, 0); Class *c = A(Class *, 1); RET(Object *, event_object(t, p, c ? c : p->cls)); }
static u32 parinfo_row(Object *o, Image **im) { Object *mem = FLD(o, FO(K.rparam, "MemberImpl"), Object *); if (!mem) return 0; Method *m = NULL; const i32 pos = FLD(o, FO(K.rparam, "PositionImpl"), i32); if (mem->cls == K.rmethod || mem->cls == K.rctor) m = MTH(mem); else if (mem->cls == K.rprop) { Prop *p = PH(mem); m = p->get ? p->get : p->set; } if (!m) return 0; *im = m->im; return param_row(m, (u32)(pos + 1)); }
IC(pa_token) { Image *im; const u32 k = parinfo_row(A(Object *, 0), &im); RET(u32, 0x08000000u | k); }
IC(mb_body) { // tham số generic của phương thức là của định nghĩa, dù lớp đã có đối số
    Method *m = A(Method *, 0); const u32 rva = m->wrap ? 0 : md(m->im, T_METHOD, m->row, 0); const u8 *p = rva ? image_rva(m->im, rva) : NULL; if (!p) { RET(u64, 0); return; } static Class *c, *lc; if (!c) { c = cls_get("System.Reflection", "MethodBody"); lc = cls_get("System.Reflection", "LocalVariableInfo"); }
    u32 size, max = 8, loc = 0; const u8 *il; bool ini = false; if ((*p & 3) == 2) { size = *p >> 2; il = p + 1; } else { u16 f; memcpy(&f, p, 2); u16 x; memcpy(&x, p + 2, 2); max = x; memcpy(&size, p + 4, 4); memcpy(&loc, p + 8, 4); il = p + 4 * (f >> 12); ini = (f & 0x10) != 0; }
    Object *volatile o = obj_new(t, c); Array *b = arr_new(t, K.a_u1, size); memcpy(b->data, il, size); FLD(o, FO(c, "il"), Array *) = b; FLD(o, FO(c, "max_stack"), i32) = (i32)max; FLD(o, FO(c, "init_locals"), u8) = ini; FLD(o, FO(c, "sig_token"), u32) = loc; const u8 *s = NULL; u32 n = 0; if (loc) { s = md_blob(m->im, md(m->im, T_SIGNATURE, loc & 0xffffff, 0), NULL) + 1; n = sig_u(&s); }
    Array *volatile l = arr_new(t, cls_array(lc), n); GCtx g = mth_ctx(m); if (m->cls->gdef && m->ngargs && !m->gdef) g.m = m->cls->gdef->methods[m - m->cls->methods].gargs; for (u32 i = 0; i < n; i++) { const bool pin = *s == ET_PINNED; Class *k = cls_sig(m->im, &s, &g); te(t); Object *volatile v = obj_new(t, lc); ARR(l, Object *)[i] = v; Object *ty = type_object(t, k); FLD(v, FO(lc, "type"), Object *) = ty; FLD(v, FO(lc, "is_pinned"), u8) = pin; FLD(v, FO(lc, "position"), u16) = (u16)i; } FLD(o, FO(c, "locals"), Array *) = l;
    static Class *xc; if (!xc) xc = cls_get("System.Reflection", "ExceptionHandlingClause"); const u8 *h = NULL; u32 ne = 0; bool fat = false; if ((*p & 3) == 3 && (*p & 8)) { h = (const u8 *)(((u64)(il + size) + 3) & ~3ull); fat = (*h & 0x40) != 0; ne = fat ? ((u32)h[1] | (u32)h[2] << 8 | (u32)h[3] << 16) / 24 : h[1] / 12u; h += 4; }
    Array *volatile e = arr_new(t, cls_array(xc), ne); for (u32 i = 0; i < ne; i++) { u32 w[6]; if (fat) memcpy(w, h + 24 * i, 24); else { const u8 *q = h + 12 * i; w[0] = q[0]; w[1] = q[2] | (u32)q[3] << 8; w[2] = q[4]; w[3] = q[5] | (u32)q[6] << 8; w[4] = q[7]; memcpy(&w[5], q + 8, 4); }
        Object *volatile x = obj_new(t, xc); ARR(e, Object *)[i] = x; FLD(x, FO(xc, "flags"), u32) = w[0]; FLD(x, FO(xc, "try_offset"), u32) = w[1]; FLD(x, FO(xc, "try_length"), u32) = w[2]; FLD(x, FO(xc, "handler_offset"), u32) = w[3]; FLD(x, FO(xc, "handler_length"), u32) = w[4]; if (w[0] == 1) FLD(x, FO(xc, "filter_offset"), u32) = w[5]; else if (!w[0]) { Class *k = cls_token(m->im, w[5], &g); te(t); Object *ty = type_object(t, k); FLD(x, FO(xc, "catch_type"), Object *) = ty; } }
    FLD(o, FO(c, "clauses"), Array *) = e; RET(Object *, o);
}

// ---- thuộc tính tuỳ biến ----
static u32 attr_next(Image *im, u32 k, u32 cp) { for (k++; k <= im->t[T_CUSTOMATTR].rows; k++) { if (md(im, T_CUSTOMATTR, k, 0) == cp) return k; if (!im->dyn) break; } return 0; } // assembly động: các dòng có thể rời nhau
static bool attr_parent(Object *o, Image **im, u32 *coded) {
    Class *c = o->cls;
    if (c == K.rtype) { Class *k = type_class(o); *im = k->im; if (k->kind <= K_INST) *coded = k->row << 5 | 3; else if (k->kind >= K_VAR) *coded = k->gpar_row << 5 | 19; else return false; return true; }
    if (c == K.rmethod || c == K.rctor) { Method *m = MTH(o); if ((m->wrap && m->wrap < 20) || !m->row) return false; *im = m->im; *coded = m->row << 5; return true; }
    if (c == K.rfield) { Field *f = FH(o); *im = f->cls->im; *coded = f->row << 5 | 1; return true; }
    if (c == K.rprop) { Prop *p = PH(o); *im = p->im; *coded = p->row << 5 | 9; return true; } if (c == K.revent) { Prop *p = EH(o); *im = p->im; *coded = p->row << 5 | 10; return true; }
    if (c == K.rassembly) { *im = obj_image(o); *coded = 1 << 5 | 14; return true; } if (c == K.rmodule) { *im = FLD(o, FO(K.rmodule, "_impl"), Image *); *coded = 1 << 5 | 7; return true; }
    { extern bool dyn_attr_parent(Object *o, Image **im, u32 *coded); if (dyn_attr_parent(o, im, coded)) return true; }
    if (cls_isinst(c, K.rparam->parent)) { const u32 r = parinfo_row(o, im); *coded = r << 5 | 4; return r != 0; }
    return false;
}
static Method *attr_ctor(Image *im, u32 row) { const u32 v = md(im, T_CUSTOMATTR, row, 1); GCtx g = { 0 }; Method *m = mth_token(im, ((v & 7) == 2 ? T_METHOD : T_MEMBERREF) << 24 | v >> 3, &g, NULL); return m; }
static String *ser_string(ClrThread *t, const u8 **p) { if (**p == 0xff) { ++*p; return NULL; } const u32 n = sig_u(p); String *s = str_utf8n(t, (const char *)*p, n); *p += n; return s; }
static Class *ser_type(ClrThread *t, const u8 **p, Image *im) { if (**p == 0xff) { ++*p; return NULL; } const u32 n = sig_u(p); char *s = malloc(n + 1); memcpy(s, *p, n); s[n] = 0; *p += n; Class *c = type_by_name(t, s, im, false, true); if (!c) { char b[600]; snprintf(b, sizeof b, "%s", s); free(s); te(t); clr_throw_new(t, "System", "TypeLoadException", "Could not load type '%s'.", b); } free(s); return c; }
static Class *tag_type(ClrThread *t, const u8 **p, Image *im) { const u8 g = *(*p)++; if (g == 0x50) return K.type; if (g == 0x51) return K.object; if (g == 0x55) { Class *c = ser_type(t, p, im); if (c) cls_layout(c); return c; } if (g == ET_SZARRAY) return cls_array(tag_type(t, p, im)); if (g == ET_STRING) return K.string; Class *c = const_class(g); if (!c) clr_throw_new(t, "System", "BadImageFormatException", "Bad custom attribute."); return c; }
static Object *attr_value(ClrThread *t, const u8 **p, Class *c, Image *im) { // giá trị đã đóng hộp
    if (c == K.object) c = tag_type(t, p, im); if (c == K.string) { String *s = ser_string(t, p); return s ? &s->o : NULL; } if (c == K.type) { Class *k = ser_type(t, p, im); return k ? type_object(t, k) : NULL; }
    if (c->kind == K_SZARRAY) { u32 n; memcpy(&n, *p, 4); *p += 4; if (n == 0xffffffff) return NULL; cls_ready(c); Array *volatile a = arr_new(t, c, n); for (u32 i = 0; i < n; i++) { Object *v = attr_value(t, p, c->elem, im); val_from_obj(t, c->elem, v, a->data + (u64)i * c->elem->vsize); } return (Object *)a; }
    cls_layout(c); cls_ready(c); u64 v = 0; memcpy(&v, *p, c->vsize); *p += c->vsize; return obj_box(t, c, &v);
}
static Object *attr_make(ClrThread *t, Image *im, u32 row, Method *m) {
    mth_sig(m); te(t); u32 len; const u8 *p = md_blob(im, md(im, T_CUSTOMATTR, row, 2), &len); Class *c = m->cls; cls_ready(c); te(t); cls_init(t, c); Object *volatile o = obj_new(t, c); Array *volatile v = arr_new(t, K.a_object, m->nparams); if (len >= 2) p += 2;
    for (u32 i = 0; i < m->nparams && len; i++) { Object *x = attr_value(t, &p, m->params[i], im); ARR(v, Object *)[i] = x; }
    clr_invoke_obj(t, m, o, ARR(v, Object *), m->nparams, NULL); if (len < 4) return o;
    u16 n; memcpy(&n, p, 2); p += 2;
    for (u32 i = 0; i < n; i++) {
        const u8 k = *p++; Class *ty = tag_type(t, &p, im); const u32 nl = sig_u(&p); char nm[256]; snprintf(nm, sizeof nm, "%.*s", (int)nl, p); p += nl; Object *volatile x = attr_value(t, &p, ty, im);
        if (k == 0x53) { Field *f = cls_field(c, nm); if (!f) clr_throw_new(t, "System", "MissingFieldException", "Field not found: '%s'.", nm); val_from_obj(t, f->type, x, (u8 *)(Object *)o + OBJ_HDR + f->offset); }
        else { char sn[300]; snprintf(sn, sizeof sn, "set_%s", nm); Method *s = cls_method_up(c, sn, 1); if (!s) clr_throw_new(t, "System", "MissingMethodException", "Property set method not found: '%s'.", nm); Object *y = x; clr_invoke_obj(t, s, o, &y, 1, NULL); }
    }
    return o;
}
static Array *obj_list(ClrThread *t, Array *a, i32 n, Object *o, Class *ac) { if (n == a->len) { Object *volatile keep = o; Array *volatile old = a; Array *b = arr_new(t, ac, n * 2 + 4); memcpy(b->data, old->data, 8 * (size_t)n); a = b; o = keep; } ARR(a, Object *)[n] = o; return a; }
IC(ca_get) {
    Object *volatile o = A(Object *, 0); Object *fo = A(Object *, 1); Class *flt = fo ? type_class(fo) : NULL; Image *im; u32 cp; Class *ac = cls_array(K.attribute); Array *volatile v = arr_new(t, ac, 0); i32 n = 0;
    if (o && attr_parent(o, &im, &cp)) for (u32 k = md_find(im, T_CUSTOMATTR, 0, cp); k; k = attr_next(im, k, cp)) { Method *m = attr_ctor(im, k); if (!m) { if (clr_trace) fprintf(stderr, "vigil-clr: bỏ qua thuộc tính không nạp được\n"); clr_clear_type_error(); continue; } if (flt && !cls_assignable(flt, m->cls)) continue; Object *x = attr_make(t, im, k, m); v = obj_list(t, v, n++, x, ac); }
    if (n != v->len) { Array *w = arr_new(t, ac, n); memcpy(w->data, v->data, 8 * (size_t)n); v = w; } RET(Array *, v);
}
bool attrs_defined(Image *im, u32 cp, Class *flt) { for (u32 k = md_find(im, T_CUSTOMATTR, 0, cp); k; k = attr_next(im, k, cp)) { Method *m = attr_ctor(im, k); if (!m) { clr_clear_type_error(); continue; } if (!flt || cls_assignable(flt, m->cls)) return true; } return false; }
IC(ca_isdef) { Object *o = A(Object *, 0); Image *im; u32 cp; RET(i32, o && attr_parent(o, &im, &cp) && attrs_defined(im, cp, type_class(A(Object *, 1)))); }
IC(ca_data) {
    Object *o = A(Object *, 0); static Class *c; if (!c) c = cls_get("System.Reflection", "CustomAttributeData"); Class *ac = cls_array(c); Image *im; u32 cp; Array *volatile v = arr_new(t, ac, 0); i32 n = 0; Method *ct = cls_method(c, ".ctor", 4);
    if (o && attr_parent(o, &im, &cp)) for (u32 k = md_find(im, T_CUSTOMATTR, 0, cp); k; k = attr_next(im, k, cp)) { Method *m = attr_ctor(im, k); if (!m) { clr_clear_type_error(); continue; } u32 len; const u8 *p = md_blob(im, md(im, T_CUSTOMATTR, k, 2), &len); Object *mo = method_object(t, m, NULL), *as = assembly_object(t, im); Object *volatile x = obj_new(t, c); clr_invoke(t, ct, (u64[]){ (u64)x, (u64)mo, (u64)as, (u64)p, len }, NULL); v = obj_list(t, v, n++, x, ac); }
    if (n != v->len) { Array *w = arr_new(t, ac, n); memcpy(w->data, v->data, 8 * (size_t)n); v = w; } RET(Array *, v);
}
static Object *typed_arg(ClrThread *t, Class *ty, Object *v) { // CustomAttributeTypedArgument đã đóng hộp; mảng thành ReadOnlyCollection do phần quản lý lo
    static Class *c; if (!c) { c = cls_get("System.Reflection", "CustomAttributeTypedArgument"); cls_ready(c); } Object *volatile k = v; Method *m = NULL; cls_members(c); for (u32 i = 0; i < c->nmethods; i++) { mth_sig(&c->methods[i]); if (!strcmp(c->methods[i].name, ".ctor") && c->methods[i].nparams == 2) m = &c->methods[i]; }
    if (ty == K.object && v) ty = cls_isinst(v->cls, K.type) ? K.type : v->cls; Object *to = type_object(t, ty); Object *volatile b = obj_new(t, c); if (m) clr_invoke(t, m, (u64[]){ (u64)(b + 1), (u64)to, (u64)k }, NULL); return b;
}
IC(ca_resolve) {
    Method *m = MTH(A(Object *, 0)); Image *im = obj_image(A(Object *, 1)); const u8 *p = A(u8 *, 2); const u32 len = A(u32, 3); Object **oc = A(Object **, 4), **on = A(Object **, 5); *oc = *on = NULL; mth_sig(m); te(t); if (len < 2) return; p += 2;
    Array *volatile v = arr_new(t, K.a_object, m->nparams); for (u32 i = 0; i < m->nparams; i++) { Object *x = attr_value(t, &p, m->params[i], im); x = typed_arg(t, m->params[i], x); ARR(v, Object *)[i] = x; }
    u16 n = 0; if (len >= 4) { memcpy(&n, p, 2); p += 2; } Array *volatile w = arr_new(t, K.a_object, n); static Class *c; if (!c) { c = cls_get("System.Reflection", "CustomAttributeNamedArgument"); cls_ready(c); } Method *ct = NULL; cls_members(c); for (u32 i = 0; i < c->nmethods; i++) { mth_sig(&c->methods[i]); if (!strcmp(c->methods[i].name, ".ctor") && c->methods[i].nparams == 2) ct = &c->methods[i]; }
    for (u32 i = 0; i < n; i++) { const u8 k = *p++; Class *ty = tag_type(t, &p, im); const u32 nl = sig_u(&p); char nm[256]; snprintf(nm, sizeof nm, "%.*s", (int)nl, p); p += nl; Object *volatile x = attr_value(t, &p, ty, im); x = typed_arg(t, ty, x); Object *mem = NULL; if (k == 0x53) { Field *f = cls_field(m->cls, nm); if (f) mem = field_object(t, f, NULL); } else for (Class *q = m->cls; q && !mem; q = q->parent) { Props *ps = props(q); for (u32 z = 0; z < ps->np; z++) if (!strcmp(ps->p[z].name, nm)) mem = prop_object(t, &ps->p[z], q); }
        Object *volatile b = obj_new(t, c); if (ct && mem) { u64 av[8] = { (u64)(b + 1), (u64)mem }; memcpy(&av[2], x + 1, x->cls->vsize); clr_invoke(t, ct, av, NULL); } ARR(w, Object *)[i] = b; }
    *oc = (Object *)v; *on = (Object *)w;
}

// ---- Assembly, Module ----
#define IMG(i) obj_image(A(Object *, i))
IC(as_full) { char b[600]; asm_fullname(IMG(0), b, sizeof b); RET(String *, str_utf8(t, b)); }
IC(as_loc) { Image *im = IMG(0); char b[1200]; if (im->from_bytes) b[0] = 0; else path_win(im->path, b, sizeof b); RET(String *, str_utf8(t, b)); }
static Image *entry_image(void);
IC(as_codebase) { Image *im = IMG(0); char b[1300] = "file:///"; if (im->dyn && entry_image()) im = entry_image(); if (im->from_bytes) { RET(u64, 0); return; } path_win(im->path, b + 8, sizeof b - 8); for (char *p = b; *p; p++) if (*p == '\\') *p = '/'; RET(String *, str_utf8(t, b)); }
IC(as_rtver) { RET(String *, str_utf8(t, IMG(0)->runtime_ver)); }
IC(as_gac) { RET(i32, strstr(IMG(0)->path, "/mono-2.0/") || strstr(IMG(0)->path, "/lib/mono/") ? 1 : 0); }
IC(as_entry) { Image *im = IMG(0); if (!im->entry) { RET(u64, 0); return; } Method *m = mth_token(im, im->entry, NULL, NULL); RET(Object *, method_object(t, m, NULL)); }
IC(as_resinfo) { Image *im = IMG(0); char *n = str_c(A(String *, 1)); Object *o = A(Object *, 2); bool ok = false; for (u32 i = 1; i <= im->t[T_MANRES].rows; i++) if (!strcmp(md_name(im, T_MANRES, i, 2), n)) { ok = true; const u32 im_ = md(im, T_MANRES, i, 3); if (!im_) FLD(o, fld_off(o->cls, "<ResourceLocation>k__BackingField"), u32) = 5; else if ((im_ & 3) == 0) { String *fn = str_utf8(t, md_name(im, T_FILE, im_ >> 2, 1)); FLD(o, fld_off(o->cls, "<FileName>k__BackingField"), String *) = fn; } else if ((im_ & 3) == 1) { Image *to = image_asmref(im, im_ >> 2); Object *ao = to ? assembly_object(t, to) : NULL; FLD(o, fld_off(o->cls, "<ReferencedAssembly>k__BackingField"), Object *) = ao; FLD(o, fld_off(o->cls, "<ResourceLocation>k__BackingField"), u32) = 2; } } free(n); RET(i32, ok); }
IC(as_resnames) { Image *im = IMG(0); const u32 n = im->t[T_MANRES].rows; Array *volatile v = arr_new(t, K.a_string, n); for (u32 i = 0; i < n; i++) { String *s = str_utf8(t, md_name(im, T_MANRES, i + 1, 2)); ARR(v, String *)[i] = s; } RET(Array *, v); }
IC(as_res) { Image *im = IMG(0); char *n = str_c(A(String *, 1)); i32 *sz = A(i32 *, 2); Object **mo = A(Object **, 3); const u8 *p = NULL; u32 k = 0; const char *f = image_resource(im, n, &p, &k); free(n); *mo = module_object(t, im); *sz = (i32)k; RET(const u8 *, f ? p : NULL); }
IC(as_mod) { RET(Object *, module_object(t, IMG(0))); }
static void file_path(Image *im, const char *n, char *w, size_t cap) { char h[2048]; const char *s = strrchr(im->path, '/'); snprintf(h, sizeof h, "%.*s/%s", s ? (int)(s - im->path) : 0, im->path, n); path_win(h, w, cap); }
IC(as_mods) { // module chính, rồi các netmodule và tệp tài nguyên ghi trong bảng File
    Image *im = IMG(0); const u32 nf = im->t[T_FILE].rows; Object *m = module_object(t, im); Array *volatile v = arr_new(t, cls_array(cls_get("System.Reflection", "Module")), 1 + nf); ARR(v, Object *)[0] = m;
    for (u32 i = 1; i <= nf; i++) {
        const char *n = md_name(im, T_FILE, i, 1); if (md(im, T_FILE, i, 0) & 1) { // tệp tài nguyên
            Object *as = assembly_object(t, im); Class *c = K.rmodule; Object *volatile o = obj_new(t, c); char w[1300]; if (im->from_bytes) snprintf(w, sizeof w, "%s", n); else file_path(im, n, w, sizeof w); FLD(o, FO(c, "assembly"), Object *) = as; String *s = str_utf8(t, w); FLD(o, FO(c, "fqname"), String *) = s; s = str_utf8(t, n); FLD(o, FO(c, "name"), String *) = s; FLD(o, FO(c, "scopename"), String *) = s; FLD(o, FO(c, "is_resource"), u8) = 1; ARR(v, Object *)[i] = o; continue; }
        Image *x = image_module(im, i); if (!x) { char b[1000]; snprintf(b, sizeof b, "Could not load file or assembly '%s' or one of its dependencies. The system cannot find the file specified.", n); clr_throw_new(t, "System.IO", "FileNotFoundException", "%s", b); }
        m = module_object(t, x); ARR(v, Object *)[i] = m;
    } RET(Array *, v);
}
static Array *all_types(ClrThread *t, Image *im, bool exported) { const u32 n = im->t[T_TYPEDEF].rows; Class **v = malloc((n + 1) * sizeof *v); u32 k = 0; for (u32 i = 2; i <= n; i++) { if (exported) { u32 q = i; bool pub = true; while (im->nest_of[q]) { if ((md(im, T_TYPEDEF, q, 0) & 7) != 2) pub = false; q = im->nest_of[q]; } if ((md(im, T_TYPEDEF, q, 0) & 7) != 1) pub = false; if (!pub) continue; } v[k] = cls_typedef(im, i); if (clr_pending_type_error()) { free(v); clr_throw_type_error(t); } k++; } Array *a = types_array(t, v, k, false); free(v); return a; }
IC(as_types) {
    Image *im = IMG(0); const bool ex = A(u8, 1); Array *volatile v = all_types(t, im, ex); for (u32 i = 1; i <= im->t[T_FILE].rows; i++) { Image *x = image_module(im, i); if (!x) continue; Array *volatile y = all_types(t, x, ex); Array *w = arr_new(t, v->o.cls, v->len + y->len); memcpy(w->data, v->data, 8 * (size_t)v->len); memcpy(w->data + 8 * (size_t)v->len, y->data, 8 * (size_t)y->len); v = w; }
    RET(Array *, v);
}
static bool tn_bad(const char *n) { for (const char *q = n; *q; q++) if (*q == '\\' && q[1]) q++; else if ((*q == '&' || *q == '*') && q[1] == '[' && q[2] && q[2] != ']' && q[2] != ',' && q[2] != '*') return true;
    // tên kiểu sai cú pháp: '&' không phải dấu cuối, kiểu con trỏ hay tham chiếu làm tham số generic
    if (strchr("&*[", *n) || !*n) return true; for (const char *q = n; *q; q++) { if (*q == '\\' && q[1]) { q++; continue; } if (*q == '&' && q[1]) return true; if (*q == '*' && (q[1] == ']' || q[1] == ',') && q > n && q[-1] != '[' && q[-1] != ',') return true; } return false;
}
IC(as_gettype) { Image *im = IMG(0); char *n = str_c(A(String *, 2)); const bool thr = A(u8, 3), ci = A(u8, 4); Class *c = NULL; bool asmq = false; if (n) { int dp = 0; for (const char *q = n; *q; q++) { if (*q == '\\' && q[1]) q++; else if (*q == '[') dp++; else if (*q == ']') dp--; else if (*q == ',' && !dp) asmq = true; } } if (n && !asmq) { const char *s = n; c = parse_type(t, &s, im, ci, false); if (*s || (c && tn_bad(n))) c = NULL; if (c) { Class *e = c; while (e->kind >= K_SZARRAY && e->kind <= K_BYREF) e = e->elem; while (e->nest) e = e->nest; if (e->im != im) { bool fwd = false; for (u32 i = 1; i <= im->t[T_EXPTYPE].rows; i++) if (!strcmp(md_name(im, T_EXPTYPE, i, 2), e->name)) fwd = true; if (!fwd) c = NULL; } } } if (!c && thr) { char b[700], z[400]; snprintf(b, sizeof b, "%s", n); free(n); te(t); if (asmq) throw_arg(t, "Type names passed to Assembly.GetType() must not specify an assembly."); if (tn_bad(b)) throw_argp(t, "typeName", "The type name is invalid."); asm_fullname(im, z, sizeof z); clr_throw_new(t, "System", "TypeLoadException", "Could not load type '%s' from assembly '%s'.", b, z); } clr_clear_type_error(); free(n); RET(Object *, c ? type_object(t, c) : NULL); }
static Image *entry_image(void) { return main_module ? ({ Image *r = NULL; for (Image *i = clr_images; i; i = i->next) if (i->user == main_module) r = i; r; }) : NULL; }
IC(as_getentry) { Image *im = entry_image(); RET(Object *, im ? assembly_object(t, im) : NULL); }
static Frame *user_frame(ClrThread *t, int skip) { Frame *f = t->fr; for (; f > t->frames; f--) { Method *m = f->m; if (!m->cls || m->is_icall) continue; if (m->cls->im == corlib && (!strcmp(m->cls->name, "Assembly") || !strcmp(m->cls->name, "RuntimeAssembly") || (!strcmp(m->cls->ns, "System.Reflection") && !strcmp(m->name, "Invoke")))) continue; if (skip-- == 0) return f; } return NULL; }
IC(as_exec) { Frame *f = user_frame(t, 0); RET(Object *, assembly_object(t, f ? f->m->im : corlib)); }
IC(as_calling) { Frame *f = user_frame(t, 1); if (!f) f = user_frame(t, 0); RET(Object *, assembly_object(t, f ? f->m->im : corlib)); }
typedef struct { const char *name, *culture; const u8 *hash, *key; char token[17]; u32 halg, hlen, flags; u16 v[4], arch; } AName; _Static_assert(offsetof(AName, halg) == 52 && offsetof(AName, arch) == 72, "MonoAssemblyName");
static void aname_fill(Image *im, AName *n) { memset(n, 0, sizeof *n); n->name = im->name ? low_of(im->name, strlen(im->name) + 1) : NULL; n->culture = im->culture ? low_of(im->culture, strlen(im->culture) + 1) : NULL; n->key = im->pubkey_len ? im->blob + md(im, T_ASSEMBLY, 1, 6) : NULL; if (im->has_token) for (int i = 0; i < 8; i++) sprintf(n->token + 2 * i, "%02x", im->token[i]); n->halg = 0x8004; n->flags = im->asm_flags & ~1u; memcpy(n->v, im->ver, 8); n->arch = im->pe64 ? 4 : im->cli_flags & 2 ? 2 : 1; }
IC(an_native) { Image *im = A(Image *, 0); AName *n = perm(sizeof *n); aname_fill(im, n); RET(AName *, n); }
static bool an_hex(const char *q, char *o, size_t n) { if (strlen(q) != n) return false; for (size_t i = 0; i < n; i++) { const char c = (char)(q[i] | 0x20); if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false; o[i] = q[i] >= 'A' && q[i] <= 'F' ? c : q[i]; } o[n] = 0; return true; }
static bool an_do(const char *s, AName *n, u8 *vd, u8 *td) { // "Tên, Version=..., Culture=..., PublicKeyToken=..."
    memset(n, 0, sizeof *n); *vd = *td = 0; const char *ws = " \t\r\n"; s += strspn(s, ws); char nm[1024]; size_t k = 0; const char *c = s;
    if (*c == '"' || *c == '\'') { const char q = *c++; while (*c && *c != q) { if (*c == '\\' && c[1]) c++; if (k < sizeof nm - 1) nm[k++] = *c; c++; } if (*c != q) return false; c++; c += strspn(c, ws); if (*c && *c != ',') return false; }
    else { while (*c && *c != ',') { if (*c == '\\' && c[1]) c++; else if (*c == '=' || *c == '"') return false; if (k < sizeof nm - 1) nm[k++] = *c; c++; } while (k && strchr(ws, nm[k - 1])) k--; }
    nm[k] = 0; if (!k) return false; n->name = strdup(nm);
    while (*c == ',') {
        c++; const size_t l = strcspn(c, ","); char f[5000]; if (l >= sizeof f) return false; memcpy(f, c, l); f[l] = 0; c += l; char *a = f + strspn(f, ws), *q = strchr(a, '='); if (!q) return false; *q++ = 0;
        size_t z = strlen(a); while (z && strchr(ws, a[z - 1])) a[--z] = 0; if (!z) return false; q += strspn(q, ws); z = strlen(q); while (z && strchr(ws, q[z - 1])) q[--z] = 0; if (z > 1 && (*q == '"' || *q == '\'') && q[z - 1] == *q) { q[z - 1] = 0; q++; } if (!*q) return false;
        if (!strcasecmp(a, "Version")) { u32 v[4] = { 0 }; int used = 0; const int r = sscanf(q, "%u.%u.%u.%u%n", &v[0], &v[1], &v[2], &v[3], &used); if (r < 1 || (r == 4 && q[used])) return false; for (int i = 0; i < 4; i++) { if (v[i] > 65535) return false; n->v[i] = (u16)v[i]; } *vd = 1; }
        else if (!strcasecmp(a, "Culture") || !strcasecmp(a, "Language")) n->culture = strdup(strcasecmp(q, "neutral") ? q : "");
        else if (!strcasecmp(a, "PublicKeyToken")) { if (n->key) continue; *td = 1; if (strcasecmp(q, "null") && !an_hex(q, n->token, 16)) return false; }
        else if (!strcasecmp(a, "PublicKey")) { if (!strcasecmp(q, "null")) return false; if (!strcmp(q, "00000000000000000400000000000000")) { strcpy(n->token, "b77a5c561934e089"); *td = 1; continue; } const size_t h = strlen(q); char *t2 = malloc(h + 1); if (h < 32 || h & 1 || !an_hex(q, t2, h)) { free(t2); return false; } const u32 m = (u32)(h / 2); u8 *b = malloc(m + 4), *w = b; if (m < 128) *w++ = (u8)m; else { *w++ = (u8)(0x80 | m >> 8); *w++ = (u8)m; } for (u32 i = 0; i < m; i++) { unsigned x; sscanf(t2 + 2 * i, "%2x", &x); w[i] = (u8)x; } free(t2); u32 bl; if (m >= 12) memcpy(&bl, w + 8, 4); if (m < 12 || bl != m - 12) return false; /* độ dài khoá ghi trong phần đầu phải khớp */ n->key = b; n->flags |= 1; u8 tk[8]; public_key_token(w, m, tk); for (int i = 0; i < 8; i++) sprintf(n->token + 2 * i, "%02x", tk[i]); *td = 1; }
        else if (!strcasecmp(a, "Retargetable")) { if (!*vd || !*td || !n->culture) return false; // phải có đủ phiên bản, văn hoá và khoá đứng trước
            if (!strcasecmp(q, "yes")) n->flags |= 0x100; else if (strcasecmp(q, "no")) return false; }
        else if (!strcasecmp(a, "ProcessorArchitecture")) { static const char *const ar[] = { "none", "MSIL", "x86", "IA64", "AMD64", "ARM" }; int i = 5; while (i >= 0 && strcasecmp(q, ar[i])) i--; if (i <= 0) return false; n->arch = (u16)i; }
    }
    return !*c;
}
IC(an_parse) { AName *n = A(AName *, 1); u8 *vd = A(u8 *, 2), *td = A(u8 *, 3); RET(i32, an_do(A(const char *, 0), n, vd, td)); }
IC(an_token) { public_key_token(A(u8 *, 1), (u32)A(i32, 2), A(u8 *, 0)); }
IC(an_refs) { Image *im = IMG(0); PArr *p = pa_new(); for (u32 i = 1; i <= im->t[T_ASMREF].rows; i++) { AName *n = perm(sizeof *n); n->name = md_name(im, T_ASMREF, i, 6); n->culture = md_name(im, T_ASMREF, i, 7); for (int k = 0; k < 4; k++) n->v[k] = (u16)md(im, T_ASMREF, i, k); u32 l; const u8 *b = md_blob(im, md(im, T_ASMREF, i, 5), &l); u8 tk[8]; if (l) { if (l == 8) memcpy(tk, b, 8); else public_key_token(b, l, tk); for (int k = 0; k < 8; k++) sprintf(n->token + 2 * k, "%02x", tk[k]); } n->flags = md(im, T_ASMREF, i, 4) & ~1u; n->halg = 0x8004; pa_add(p, n); } RET(PArr *, pa_done(p)); }
static _Noreturn void bad_image(ClrThread *t, const char *f) { // có kèm FileName
    char m[1300]; snprintf(m, sizeof m, "Could not load file or assembly '%s' or one of its dependencies. An attempt was made to load a program with an incorrect format.", f); Object *volatile o = clr_exc_new(t, "System", "BadImageFormatException", m); Object *n = &str_utf8(t, f)->o; FLD(o, fld_off(((Object *)o)->cls, "_fileName"), Object *) = n; clr_throw(t, o);
}
IC(an_file) { char *f = str_c(A(String *, 0)); AName *n = A(AName *, 1); Object **cb = A(Object **, 2); char h[4096]; Image *im = path_host(f, h, sizeof h) ? image_open(h, true) : NULL; if (im && !im->t[T_ASSEMBLY].rows) im = NULL; if (!im) { char b[1000]; snprintf(b, sizeof b, "%s", f); free(f); FILE *q = fopen(h, "rb"); if (q) { fclose(q); bad_image(t, b); } clr_throw_new(t, "System.IO", "FileNotFoundException", "Could not load file or assembly '%s' or one of its dependencies. The system cannot find the file specified.", b); } free(f); aname_fill(im, n); char w[1300] = "file:///"; path_win(im->path, w + 8, sizeof w - 8); for (char *q = w; *q; q++) if (*q == '\\') *q = '/'; String *s = str_utf8(t, w); *cb = &s->o; }
static Image *resolve_event(ClrThread *t, const char *full, Image *asker) { // AppDomain.AssemblyResolve
    static __thread int nest; if (nest > 4) return NULL; const bool ro = image_refonly; Object *dom = NULL; dom = dom_ad(t); if (!dom || !(ro ? FLD(dom, fld_off(K.appdomain, "ReflectionOnlyAssemblyResolve"), Object *) : FLD(dom, FO(K.appdomain, "AssemblyResolve"), Object *))) return NULL;
    Object *volatile s = &str_utf8(t, full)->o; Object *as = asker ? assembly_object(t, asker) : NULL; u64 v = 0; nest++; image_refonly = false; Object *x = clr_invoke_catch(t, cls_method(K.appdomain, "DoAssemblyResolve", 3), (u64[]){ (u64)dom, (u64)s, (u64)as, ro }, &v); nest--; image_refonly = ro; if (x) return NULL; Image *im = v ? obj_image((Object *)v) : NULL; return im && im->refonly != ro ? NULL : im; // bản chỉ để đọc không dùng để chạy được
}
Image *clr_resolve_asm(const char *full, Image *asker); Image *clr_resolve_asm(const char *full, Image *asker) { return clr_self && K.appdomain && clr_self->fr ? resolve_event(clr_self, full, asker) : NULL; }
static _Noreturn void no_asm(ClrThread *t, const char *n) { clr_throw_new(t, "System.IO", "FileNotFoundException", "Could not load file or assembly '%s' or one of its dependencies. The system cannot find the file specified.", n); }
IC(ad_load) { char *n = str_c(A(String *, 1)); Image *as = caller_image(t); image_refonly = A(u8, 3); Image *im = asm_by_fullname(t, n, as); if (!im) im = resolve_event(t, n, as); image_refonly = false; if (!im) { char b[700]; snprintf(b, sizeof b, "%s", n); free(n); no_asm(t, b); } free(n); RET(Object *, assembly_object(t, im)); }
IC(ad_loadraw) { Array *b = A(Array *, 1); if (!b) throw_argnull(t, "rawAssembly"); image_refonly = A(u8, 4); Image *im = image_from_bytes(b->data, (size_t)b->len); image_refonly = false; if (!im) clr_throw_new(t, "System", "BadImageFormatException", "Could not load file or assembly '%d bytes loaded' or one of its dependencies. An attempt was made to load a program with an incorrect format.", b->len); RET(Object *, assembly_object(t, im)); }
static void load_from(ClrThread *t, u8 *a, void *r, bool ro) { char *n = str_c(A(String *, 0)); if (!n) throw_argnull(t, "assemblyFile"); char h[4096], b[1000]; snprintf(b, sizeof b, "%s", n); if (!strncasecmp(n, "file:///", 8)) memmove(n, n + 8, strlen(n) - 7); image_refonly = ro; Image *im = path_host(n, h, sizeof h) ? image_open(h, true) : NULL; image_refonly = false; free(n); if (im && !im->t[T_ASSEMBLY].rows) im = NULL; /* netmodule: có metadata mà không có manifest */ if (!im) { FILE *f = fopen(h, "rb"); if (f) { fclose(f); bad_image(t, b); } no_asm(t, b); } RET(Object *, assembly_object(t, im)); }
IC(as_loadfrom) { load_from(t, a, r, A(u8, 1)); }
IC(as_loadfile) { String *p = A(String *, 0); if (p && !(p->len > 1 && (p->ch[1] == ':' || ((p->ch[0] == '\\' || p->ch[0] == '/') && p->ch[1] == p->ch[0])))) throw_argp(t, "path", "Absolute path information is required."); load_from(t, a, r, false); }
IC(as_partial) { char *n = str_c(A(String *, 0)); Image *as = caller_image(t), *im = asm_by_fullname(t, n, as); if (!im) im = resolve_event(t, n, as); free(n); RET(Object *, im ? assembly_object(t, im) : NULL); }
IC(ad_asms) { const int dc = dom_cur(); const bool ro = A(u8, 1); i32 n = 0; for (Image *i = clr_images; i; i = i->next) n++; Array *volatile v = arr_new(t, cls_array(cls_get("System.Reflection", "Assembly")), n); n = 0; for (Image *i = clr_images; i && n < v->len; i = i->next) { if (i->refonly != ro || (i->corlib && ro)) continue; if (!i->corlib && i->dom != dc) continue; Object *o = assembly_object(t, i); ARR(v, Object *)[n++] = o; } if (n < v->len) { Array *w = arr_new(t, v->o.cls, n); memcpy(w->data, v->data, 8 * (size_t)n); v = w; } RET(Array *, v); }
IC(ad_execasm) { Object *as = A(Object *, 1); Array *av = A(Array *, 2); Image *im = obj_image(as); Method *m = im->entry ? mth_token(im, im->entry, NULL, NULL) : NULL; if (!m) clr_throw_new(t, "System", "MissingMethodException", "Entry point not found in assembly."); mth_sig(m); i32 v = 0; clr_invoke(t, m, (u64[]){ (u64)av }, &v); RET(i32, v); }
#define MODI(i) A(Image *, i)
IC(mo_types) { RET(Array *, all_types(t, MODI(0), false)); } IC(mo_guid) { Image *im = MODI(0); const u32 i = md(im, T_MODULE, 1, 2); Array *g = A(Array *, 1); if (i && g->len >= 16) memcpy(g->data, im->guid + 16 * (i - 1), 16); } IC(mo_global) { RET(Object *, type_object(t, cls_typedef(MODI(0), 1))); } IC(mo_mdver) { RET(i32, 0x20000); } IC(mo_token) { RET(i32, A(Object *, 0)->cls == K.rmodule); }
IC(mo_hinst) { Image *im = MODI(0); Module *m = im->user; RET(u64, m ? m->base : (u64)im->file); }
IC(mo_pekind) { Image *im = MODI(0); u32 *k = A(u32 *, 1), *mc = A(u32 *, 2); *k = (im->cli_flags & 1) | (im->cli_flags & 2 ? 2 : 0) | (im->pe64 ? 4 : 0); *mc = im->pe64 ? 0x8664 : 0x14c; }
static GCtx res_ctx(Array *c, Array *m) { GCtx g = { 0 }; if (c) { g.c = ARR(c, Class *); g.nc = (u32)c->len; } if (m) { g.m = ARR(m, Class *); g.nm = (u32)m->len; } return g; }
static Method *inflated(ClrThread *t, Object *self_, Object *g) { Class *c = type_class(self_); Method *m = MTH(g); (void)t; if (c->gdef && m->cls == c->gdef) return mth_on(c, m); return m; }
IC(rt_infm) { Object *g = A(Object *, 1); RET(Object *, method_object(t, inflated(t, A(Object *, 0), g), type_class(A(Object *, 0)))); }
static bool tok_ok(Image *im, u32 k) { return im && k >> 24 < T_COUNT && (k & 0xffffff) && (k & 0xffffff) <= im->t[k >> 24].rows; }
// Dòng định nghĩa (TypeDef, Field, Method) luôn cho định nghĩa trần, không thế tham số; module động: token theo số thứ tự khai báo
static void tok_fail(ClrThread *t, Image *im, u32 k, u32 *e) { if (tok_ok(im, k)) te(t); clr_clear_type_error(); *e = im->dyn ? 2 : 0; }
#define RES_ARGS() u32 *e = A(u32 *, 4); Image *im = MODI(0); u32 k = A(u32, 1); const u32 tb = k >> 24; const GCtx g_ = res_ctx(A(Array *, 2), A(Array *, 3)), *const g = tb == T_TYPEDEF || tb == T_FIELD || tb == T_METHOD ? NULL : &g_; if (im->dyn) k = dyn_utok(im, k)
IC(mo_rtype) { RES_ARGS(); if (!(tb == T_TYPEDEF || tb == T_TYPEREF || tb == T_TYPESPEC)) { *e = 1; RET(u64, 0); return; } Class *c = cls_token(im, k, g); if (!c) tok_fail(t, im, k, e); RET(Class *, c); }
IC(mo_rmethod) { RES_ARGS(); if (!(tb == T_METHOD || tb == T_MEMBERREF || tb == T_METHODSPEC)) { *e = 1; RET(u64, 0); return; } Method *c = mth_token(im, k, g, NULL); if (!c) tok_fail(t, im, k, e); RET(Method *, c); }
IC(mo_rfield) { RES_ARGS(); if (!(tb == T_FIELD || tb == T_MEMBERREF)) { *e = 1; RET(u64, 0); return; } Field *c = fld_token(im, k, g); if (!c) tok_fail(t, im, k, e); RET(Field *, c); }
IC(mo_rstring) { Image *im = MODI(0); const u32 k = A(u32, 1); u32 *e = A(u32 *, 2); if (k >> 24 != 0x70) { *e = 1; RET(u64, 0); return; } if (im->dyn) { String *s = dyn_string(im, k); if (!s) *e = 2; RET(String *, s); return; } const u8 *p = im->us + (k & 0xffffff); const u32 n = sig_u(&p) / 2; RET(String *, str_u16(t, (const u16 *)p, (i32)n)); }
IC(mo_rmember) {
    RES_ARGS(); Object *o = NULL; const bool mref = tb == T_MEMBERREF && !im->dyn && tok_ok(im, k);
    if (tb == T_TYPEDEF || tb == T_TYPEREF || tb == T_TYPESPEC) { Class *c = cls_token(im, k, g); if (c) o = type_object(t, c); }
    else if (tb == T_FIELD || (mref && *md_blob(im, md(im, T_MEMBERREF, k & 0xffffff, 2), NULL) == 6) || (tb == T_MEMBERREF && im->dyn && dyn_kind(im, k) == 3)) { Field *f = fld_token(im, k, g); if (f) o = field_object(t, f, NULL); }
    else if (tb != T_MEMBERREF || mref || im->dyn) { Method *m = mth_token(im, k, g, NULL); if (m) o = method_object(t, m, NULL); }
    if (!o) { clr_clear_type_error(); *e = im->dyn ? 2 : 0; } RET(Object *, o);
}
IC(mo_rsig) { Image *im = MODI(0); const u32 k = A(u32, 1); u32 *e = A(u32 *, 2); if (k >> 24 != T_SIGNATURE) { *e = 1; RET(u64, 0); return; } if (!tok_ok(im, k)) { *e = im->dyn ? 2 : 0; RET(u64, 0); return; } u32 n; const u8 *p = md_blob(im, md(im, T_SIGNATURE, k & 0xffffff, 0), &n); Array *v = arr_new(t, K.a_u1, n); memcpy(v->data, p, n); RET(Array *, v); }
IC(fh_getfp) { Method *m = A(Method *, 0); if (m) { mth_sig(m); te(t); } RET(Method *, m); } // cùng dạng con trỏ với ldftn: dùng cho calli và hàm tạo delegate

// ---- vết ngăn xếp, theo cách viết của .NET Framework ----
size_t frame_text(Method *m, char *o, size_t cap);
size_t frame_text(Method *m, char *o, size_t cap) {
    char b[700]; Class *c = m->cls->gdef ? m->cls->gdef : m->cls; cls_fullname(c, b, sizeof b, 2); char *q = strchr(b, '['); if (q) *q = 0; for (char *p = b; *p; p++) if (*p == '+') *p = '.';
    size_t n = m->im->dyn && m->body ? (size_t)snprintf(o, cap, "   at %s", m->name) : (size_t)snprintf(o, cap, "   at %s.%s", b, m->name); Method *d = m->gdef ? m->gdef : m; if (d->ngargs) { n += (size_t)snprintf(o + n, cap - n, "["); for (u32 i = 0; i < d->ngargs; i++) n += (size_t)snprintf(o + n, cap - n, "%s%s", i ? "," : "", d->gargs[i]->name); n += (size_t)snprintf(o + n, cap - n, "]"); }
    Method *u = d; if (m->cls->gdef) { cls_members(m->cls->gdef); u = &m->cls->gdef->methods[d - m->cls->methods]; } mth_sig(u); n += (size_t)snprintf(o + n, cap - n, "("); for (u32 i = 0; i < u->nparams && n < cap - 300; i++) { short_name(u->params[i], b, sizeof b); const u32 r = param_row(u, i + 1); n += (size_t)snprintf(o + n, cap - n, "%s%s%s%s", i ? ", " : "", b, r ? " " : "", r ? md_name(u->im, T_PARAM, r, 2) : ""); } n += (size_t)snprintf(o + n, cap - n, ")"); return n;
}
static bool hidden(Method *m) { return !m->cls || (m->im->corlib && !strcmp(m->cls->name, "ExceptionDispatchInfo") && !strcmp(m->name, "Throw")) ; }
static Class *sf_class(void) { static Class *c; if (!c) c = cls_get("System.Diagnostics", "StackFrame"); return c; }
static void sf_fill(ClrThread *t, Object *volatile o, Method *m, u32 il, bool file) {
    Class *c = sf_class(); FLD(o, FO(c, "ilOffset"), i32) = (i32)il; FLD(o, FO(c, "nativeOffset"), i32) = (i32)il; FLD(o, FO(c, "methodAddress"), Method *) = m; Object *x = method_object(t, m, NULL); FLD(o, FO(c, "methodBase"), Object *) = x;
    const char *f; u32 ln, co; if (!file || !pdb_line(m, il, &f, &ln, &co)) return;
    String *s = str_utf8(t, f); FLD(o, FO(c, "fileName"), String *) = s; FLD(o, FO(c, "lineNumber"), i32) = (i32)ln; FLD(o, FO(c, "columnNumber"), i32) = (i32)co;
}
IC(st_trace) { Object *volatile e = A(Object *, 0); const i32 skip = A(i32, 1); const bool fi = A(i32, 2) & 0xff; Array *volatile v = FLD(e, K.x_trace, Array *); i32 n = 0; if (v && v->o.cls->kind == K_SZARRAY) while (2 * n < v->len && ARR(v, u64)[2 * n]) n++; const i32 k = n > skip ? n - skip : 0; Array *volatile r1 = arr_new(t, cls_array(sf_class()), k); for (i32 i = 0; i < k; i++) { Object *volatile o = obj_new(t, sf_class()); ARR(r1, Object *)[i] = o; sf_fill(t, o, ARR(v, Method *)[2 * (i + skip)], (u32)ARR(v, u64)[2 * (i + skip) + 1], fi); } RET(Array *, r1); }
typedef struct { ClrThread *t; Frame *f; u32 in; bool lead; } Walk; // đi từ khung trên cùng xuống; các khung của chính StackTrace, StackFrame ở đỉnh không kể
static bool walk_next(Walk *w, Method **m, u32 *il) {
    for (; w->f > w->t->frames; w->f--, w->in = ~0u) {
        Method *q = w->f->m; if (!q->cls || q->is_icall || q->cls->is_dlg) continue;
        while (frame_step(q, (u32)(w->f->ip - q->ins), &w->in, m, il)) { if (w->lead && (*m)->im->corlib && (!strcmp((*m)->cls->name, "StackTrace") || !strcmp((*m)->cls->name, "StackFrame"))) continue; w->lead = false; return true; }
    }
    return false;
}
IC(st_init) { // StackTrace.init_frames(skip, có tệp)
    Object *volatile st = A(Object *, 0); i32 skip = A(i32, 1); const bool fi = A(i32, 2) & 0xff; if (skip < 0) throw_range(t, "skipFrames", "< 0"); static Class *c; if (!c) c = cls_get("System.Diagnostics", "StackTrace");
    u32 n = 0, cap = 0, il; struct { Method *m; u32 il; } *v = NULL; Method *m; Walk w = { t, t->fr, ~0u, true }; bool first = true;
    while (walk_next(&w, &m, &il)) {
        if (n + 2 > cap) v = realloc(v, (cap = cap * 2 + 64) * sizeof *v);
        if (first && m->im->corlib && !strcmp(m->name, "get_StackTrace") && !strcmp(m->cls->name, "Environment")) { Method *g = cls_method(m->cls, "GetStackTrace", 2); if (g) { v[n].m = g; v[n++].il = 0; } } // .NET Framework đi qua hàm này
        first = false; if (skip-- > 0) continue; v[n].m = m; v[n++].il = il;
    }
    Array *volatile r1 = arr_new(t, cls_array(sf_class()), n); for (u32 i = 0; i < n; i++) { Object *volatile o = obj_new(t, sf_class()); ARR(r1, Object *)[i] = o; sf_fill(t, o, v[i].m, v[i].il, fi); }
    free(v); FLD((Object *)st, FO(c, "frames"), Array *) = r1; FLD((Object *)st, FO(c, "debug_info"), u8) = fi;
}
IC(st_frame) { // skip của người gọi cộng 2 (get_frame_info và hàm tạo)
    i32 skip = A(i32, 0) - 2; const bool fi = A(i32, 1) & 0xff; Object **mo = A(Object **, 2); i32 *il = A(i32 *, 3), *nat = A(i32 *, 4); Object **file = A(Object **, 5); i32 *line = A(i32 *, 6), *col = A(i32 *, 7); *mo = NULL; if (fi) { *file = NULL; *line = *col = 0; } // không xin thông tin tệp thì không đụng tới file, line, col: có hàm tạo đưa vào chính tham số của nó
    Walk w = { t, t->fr, ~0u, true }; Method *m; u32 at;
    while (walk_next(&w, &m, &at)) { if (skip-- > 0) continue; *il = *nat = (i32)at; const char *f; u32 ln, co; if (fi && pdb_line(m, at, &f, &ln, &co)) { String *s = str_utf8(t, f); *file = &s->o; *line = (i32)ln; *col = (i32)co; } Object *x = method_object(t, m, NULL); *mo = x; RET(i32, 1); return; }
    RET(i32, 0);
}
static String *trace_string(ClrThread *t, Object *st, bool nl) {
    size_t cap = 65536, n = 0; char *b = malloc(cap); b[0] = 0; static Class *c; if (!c) c = cls_get("System.Diagnostics", "StackTrace"); Array *cp = FLD(st, FO(c, "captured_traces"), Array *); bool any = false;
    for (i32 k = 0; k <= (cp ? cp->len : 0); k++) { Object *s = cp && k < cp->len ? ARR(cp, Object *)[k] : st; Array *fr = s ? FLD(s, FO(c, "frames"), Array *) : NULL;
        for (i32 i = 0; fr && i < fr->len; i++) { Method *m = FLD(ARR(fr, Object *)[i], FO(sf_class(), "methodAddress"), Method *); if (!m) { Object *mb = FLD(ARR(fr, Object *)[i], FO(sf_class(), "methodBase"), Object *); m = mb ? MTH(mb) : NULL; } if (!m || hidden(m)) continue; if (n + 4096 > cap) b = realloc(b, cap *= 2); if (any) n += (size_t)sprintf(b + n, "\r\n"); n += frame_text(m, b + n, cap - n); any = true; String *fs = FLD(ARR(fr, Object *)[i], FO(sf_class(), "fileName"), String *); if (fs) { char *fc = str_c(fs); const size_t l = strlen(fc); if (n + l + 64 > cap) b = realloc(b, cap = cap * 2 + l); n += (size_t)sprintf(b + n, " in %s:line %d", fc, FLD(ARR(fr, Object *)[i], FO(sf_class(), "lineNumber"), i32)); free(fc); } }
        if (cp && k < cp->len && any) { if (n + 200 > cap) b = realloc(b, cap *= 2); n += (size_t)sprintf(b + n, "\r\n--- End of stack trace from previous location where exception was thrown ---"); } }
    { Array *f0 = FLD(st, FO(c, "frames"), Array *); Method *m0 = f0 && f0->len ? FLD(ARR(f0, Object *)[0], FO(sf_class(), "methodAddress"), Method *) : NULL; if (m0 && m0->im->corlib && !strcmp(m0->name, "GetStackTrace") && !strcmp(m0->cls->name, "Environment")) nl = false; } // Environment.StackTrace không có dấu xuống dòng cuối
    if (nl && any) n += (size_t)sprintf(b + n, "\r\n"); String *s = str_utf8n(t, b, (i64)n); free(b); return s;
}
IC(st_tostring) { RET(String *, trace_string(t, A(Object *, 0), true)); } IC(st_tostring1) { RET(String *, trace_string(t, A(Object *, 0), A(i32, 1) == 1)); }
IC(th_traces) { *A(u64 *, 0) = 0; *A(u64 *, 1) = 0; clr_unsupported("Thread.GetStackTraces"); }

static Object *marshal_attr(ClrThread *t, Image *im, u32 coded) { // MarshalAsAttribute dựng lại từ bảng FieldMarshal
    const u32 r = im->t[T_FIELDMARSHAL].rows ? md_find(im, T_FIELDMARSHAL, 0, coded) : 0; if (!r) return NULL; u32 n; const u8 *p = md_blob(im, md(im, T_FIELDMARSHAL, r, 1), &n), *e = p + n; static Class *c; if (!c) { c = cls_get("System.Runtime.InteropServices", "MarshalAsAttribute"); cls_ready(c); }
    Object *o = obj_new(t, c); const u8 k = *p++; FLD(o, fld_off(c, "utype"), i32) = k; if (k == 0x17 || k == 0x1e) { if (p < e) FLD(o, fld_off(c, "SizeConst"), i32) = (i32)sig_u(&p); if (k == 0x1e && p < e) FLD(o, fld_off(c, "ArraySubType"), i32) = *p; } else if (k == 0x2a) { if (p < e) FLD(o, fld_off(c, "ArraySubType"), i32) = *p++; if (p < e) FLD(o, fld_off(c, "SizeParamIndex"), i16) = (i16)sig_u(&p); if (p < e) FLD(o, fld_off(c, "SizeConst"), i32) = (i32)sig_u(&p); }
    else if (k == 0x2c) { Object *volatile w = o; String *q[4] = { 0 }; for (int i = 0; i < 4 && p < e; i++) { const u32 l = sig_u(&p); char *z = strndup((const char *)p, l); p += l; if (l) q[i] = str_utf8(t, z); free(z); if (i == 2 && q[2]) FLD((Object *)w, fld_off(c, "MarshalType"), String *) = q[2]; if (i == 3 && q[3]) FLD((Object *)w, fld_off(c, "MarshalCookie"), String *) = q[3]; } o = w; }
    return o;
}
IC(fi_marsh) { Field *f = FH(A(Object *, 0)); RET(Object *, f->cls->kind <= K_INST ? marshal_attr(t, f->cls->im, f->row << 1) : NULL); }
IC(mi_retmarsh) { Method *m = A(Method *, 0); const u32 r_ = param_row(m, 0); RET(Object *, r_ ? marshal_attr(t, m->im, r_ << 1 | 1) : NULL); }
IC(as_false) { RET(i32, 0); }
IC(as_refonly) { RET(i32, IMG(0)->refonly); }
IC(as_files) { // các tệp ngoài tệp chính; có tên thì trả đường dẫn của đúng tệp đó
    Image *im = IMG(0); String *n = A(String *, 1); const bool all = A(u8, 2); const u32 nf = im->t[T_FILE].rows; char w[1300];
    if (n) { char *q = str_c(n); for (u32 i = 1; i <= nf; i++) if (!strcasecmp(md_name(im, T_FILE, i, 1), q)) { file_path(im, md_name(im, T_FILE, i, 1), w, sizeof w); free(q); RET(String *, str_utf8(t, w)); return; } free(q); if (im->from_bytes) { RET(Object *, NULL); return; } path_win(im->path, w, sizeof w); String *s = str_utf8(t, w); const char *b = strrchr(w, '\\'); q = str_c(n); const bool me = !strcasecmp(b ? b + 1 : w, q); free(q); RET(Object *, me ? &s->o : NULL); return; }
    u32 k = 0; for (u32 i = 1; i <= nf; i++) k += all || !(md(im, T_FILE, i, 0) & 1); Array *volatile v = arr_new(t, K.a_string, k); k = 0; for (u32 i = 1; i <= nf; i++) if (all || !(md(im, T_FILE, i, 0) & 1)) { file_path(im, md_name(im, T_FILE, i, 1), w, sizeof w); String *s = str_utf8(t, w); ARR(v, String *)[k++] = s; } RET(Array *, v);
}
const IcEnt ic_refl[] = {
    { "System.Reflection.RuntimeAssembly::get_ReflectionOnly", as_refonly }, { "System.Reflection.RuntimeAssembly::GetAotIdInternal", as_false }, { "System.Reflection.RuntimeAssembly::LoadPermissions", as_false }, { "System.Reflection.RuntimeAssembly::GetFilesInternal", as_files },
    { "System.Reflection.FieldInfo::get_marshal_info", fi_marsh }, { "System.Reflection.MonoMethodInfo::get_retval_marshal", mi_retmarsh },
    { "System.Runtime.Remoting.Activation.ActivationServices::AllocateUninitializedClassInstance", ty_uninit }, 
    { "System.Runtime.Remoting.Messaging.AsyncResult::Invoke", ar_invoke },
    { "Mono.RuntimeGPtrArrayHandle::GPtrArrayFree", pa_free }, { "Mono.RuntimeClassHandle::GetTypeFromClass", rh_same }, { "System.Type::internal_from_handle", ty_fromhandle },
#define RT(n) "System.RuntimeType::" n
    { "System.ArgIterator::Setup", ai_setup }, { "System.ArgIterator::IntGetNextArg", ai_next }, { "System.ArgIterator::IntGetNextArgWithType", ai_nextas }, { "System.ArgIterator::IntGetNextArgType", ai_type },
    { RT("GetCorrespondingInflatedMethod"), rt_infm }, { RT("GetCorrespondingInflatedConstructor"), rt_infm }, { RT("make_array_type"), ty_md }, { RT("make_byref_type"), ty_ref }, { RT("MakePointerType"), ty_ptr }, { RT("MakeGenericType"), ty_inst }, { RT("GetMethodsByName_native"), ty_methods }, { RT("GetPropertiesByName_native"), ty_props }, { RT("GetConstructors_native"), ty_ctors }, { RT("GetFields_native"), ty_fields }, { RT("GetEvents_native"), ty_events }, { RT("GetNestedTypes_native"), ty_nested }, { RT("GetInterfaceMapData"), ty_ifmap }, { RT("GetGUID"), ty_guid }, { RT("GetPacking"), ty_packing }, { RT("GetTypeCodeImplInternal"), ty_code }, { RT("CreateInstanceInternal"), ty_create }, { RT("get_DeclaringMethod"), ty_declmethod }, { RT("getFullName"), ty_fullname }, { RT("GetGenericArgumentsInternal"), ty_gargs }, { RT("GetGenericParameterPosition"), ty_gpos }, { RT("GetInterfaces"), ty_itfs }, { RT("get_DeclaringType"), ty_decltype }, { RT("get_Name"), ty_name }, { RT("get_Namespace"), ty_ns },
#define RH(n) "System.RuntimeTypeHandle::" n
    { RH("GetAttributes"), rh_attrs }, { RH("GetMetadataToken"), rh_token }, { RH("GetGenericTypeDefinition_impl"), rh_gdef }, { RH("GetCorElementType"), rh_et }, { RH("HasInstantiation"), rh_hasinst }, { RH("IsInstanceOfType"), rh_isinst }, { RH("HasReferences"), rh_hasrefs }, { RH("GetArrayRank"), rh_rank }, { RH("GetAssembly"), rh_asm }, { RH("GetElementType"), rh_elem }, { RH("GetModule"), rh_mod }, { RH("IsGenericVariable"), rh_isvar }, { RH("GetBaseType"), rh_base }, { RH("type_is_assignable_from"), rh_assign }, { RH("IsGenericTypeDefinition"), rh_isgdef }, { RH("GetGenericParameterInfo"), rh_gpinfo }, { RH("is_subclass_of"), rh_subclass }, { RH("IsByRefLike"), rh_reflike }, { RH("internal_from_name"), rh_byname },
#define MI(n) "System.Reflection.RuntimeMethodInfo::" n
    { "System.Reflection.MonoMethodInfo::get_method_info", mi_info }, { "System.Reflection.MonoMethodInfo::get_method_attributes", mi_attrs }, { "System.Reflection.MonoMethodInfo::get_parameter_info", mi_params }, { MI("GetMethodBodyInternal"), mb_body }, { MI("GetMethodFromHandleInternalType_native"), mi_fromhandle }, { MI("get_name"), mi_name }, { MI("get_base_method"), mi_base }, { MI("get_metadata_token"), mi_token }, { MI("InternalInvoke"), mi_invoke }, { MI("GetPInvoke"), mi_pinvoke }, { MI("MakeGenericMethod_impl"), mi_make }, { MI("GetGenericArguments"), mi_gargs }, { MI("GetGenericMethodDefinition_impl"), mi_gdef }, { MI("get_IsGenericMethodDefinition"), mi_isgdef }, { MI("get_IsGenericMethod"), mi_isgen }, { "System.Reflection.RuntimeConstructorInfo::InternalInvoke", mi_invoke }, { "System.Reflection.RuntimeConstructorInfo::get_metadata_token", mi_token }, { "System.RuntimeMethodHandle::GetFunctionPointer", fh_getfp },
#define FI(n) "System.Reflection.RuntimeFieldInfo::" n
    { FI("ResolveType"), fi_type }, { FI("GetParentType"), fi_parent }, { FI("GetFieldOffset"), fi_offset }, { FI("GetValueInternal"), fi_get }, { FI("UnsafeGetValue"), fi_get }, { FI("SetValueInternal"), fi_set }, { "System.RuntimeFieldHandle::SetValueInternal", fi_set }, { "System.RuntimeFieldHandle::SetValueDirect", fi_setdirect }, { "System.TypedReference::InternalMakeTypedReference", tr_make }, { "System.TypedReference::InternalToObject", tr_obj }, { FI("GetRawConstantValue"), fi_const }, { FI("get_metadata_token"), fi_token }, { FI("GetTypeModifiers"), fi_mods }, { "System.Reflection.FieldInfo::internal_from_handle_type", fi_fromhandle },
    { "System.Reflection.RuntimePropertyInfo::get_property_info", pi_info }, { "System.Reflection.RuntimePropertyInfo::GetTypeModifiers", pi_mods }, { "System.Reflection.RuntimePropertyInfo::get_default_value", pi_default }, { "System.Reflection.RuntimePropertyInfo::get_metadata_token", pi_token }, { "System.Reflection.RuntimePropertyInfo::internal_from_handle_type", pi_fromhandle }, { "System.Reflection.RuntimeEventInfo::get_event_info", ei_info }, { "System.Reflection.RuntimeEventInfo::get_metadata_token", ei_token }, { "System.Reflection.EventInfo::internal_from_handle_type", ei_fromhandle }, { "System.Reflection.RuntimeParameterInfo::GetMetadataToken", pa_token }, { "System.Reflection.RuntimeParameterInfo::GetTypeModifiers", pa_mods },
    { "System.MonoCustomAttrs::GetCustomAttributesInternal", ca_get }, { "System.MonoCustomAttrs::GetCustomAttributesDataInternal", ca_data }, { "System.MonoCustomAttrs::IsDefinedInternal", ca_isdef }, { "System.Reflection.CustomAttributeData::ResolveArgumentsInternal", ca_resolve },
#define RA(n) "System.Reflection.RuntimeAssembly::" n
#define AS(n) "System.Reflection.Assembly::" n
    { RA("get_fullname"), as_full }, { RA("get_location"), as_loc }, { RA("get_code_base"), as_codebase }, { RA("InternalImageRuntimeVersion"), as_rtver }, { RA("get_global_assembly_cache"), as_gac }, { RA("get_EntryPoint"), as_entry }, { RA("GetManifestResourceInfoInternal"), as_resinfo }, { RA("GetManifestResourceNames"), as_resnames }, { RA("GetManifestResourceInternal"), as_res }, { RA("GetManifestModuleInternal"), as_mod }, { RA("GetModulesInternal"), as_mods }, { AS("GetTypes"), as_types }, { AS("InternalGetType"), as_gettype }, { AS("GetEntryAssembly"), as_getentry }, { AS("GetExecutingAssembly"), as_exec }, { AS("GetCallingAssembly"), as_calling }, { AS("InternalGetReferencedAssemblies"), an_refs }, { AS("InternalGetAssemblyName"), an_file }, { AS("LoadFrom"), as_loadfrom }, { AS("LoadFile_internal"), as_loadfile }, { AS("load_with_partial_name"), as_partial },
    { "System.Reflection.AssemblyName::GetNativeName", an_native }, { "System.Reflection.AssemblyName::ParseAssemblyName", an_parse }, { "System.Reflection.AssemblyName::get_public_token", an_token }, { "System.AppDomain::LoadAssembly", ad_load }, { "System.AppDomain::LoadAssemblyRaw", ad_loadraw }, { "System.AppDomain::GetAssemblies", ad_asms }, { "System.AppDomain::ExecuteAssembly", ad_execasm },
#define RM(n) "System.Reflection.RuntimeModule::" n
    { RM("InternalGetTypes"), mo_types }, { RM("GetGuidInternal"), mo_guid }, { RM("GetGlobalType"), mo_global }, { RM("GetMDStreamVersion"), mo_mdver }, { RM("get_MetadataToken"), mo_token }, { RM("GetHINSTANCE"), mo_hinst }, { RM("GetPEKind"), mo_pekind }, { RM("ResolveTypeToken"), mo_rtype }, { RM("ResolveMethodToken"), mo_rmethod }, { RM("ResolveFieldToken"), mo_rfield }, { RM("ResolveStringToken"), mo_rstring }, { RM("ResolveMemberToken"), mo_rmember }, { RM("ResolveSignature"), mo_rsig },
    { "System.Diagnostics.StackTrace::get_trace", st_trace }, { "System.Diagnostics.StackFrame::get_frame_info", st_frame }, { "+System.Diagnostics.StackTrace::init_frames", st_init }, { "System.Threading.Thread::GetStackTraces", th_traces }, { "+System.Diagnostics.StackTrace::ToString()", st_tostring }, { "+System.Diagnostics.StackTrace::ToString(System.Diagnostics.StackTrace+TraceFormat)", st_tostring1 },
    { NULL, NULL } };
