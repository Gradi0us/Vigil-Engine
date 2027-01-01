// Kiểu của .NET: tạo lớp từ metadata, thể hiện generic, bố cục trường, vtable, giao diện, tra phương thức và trường.
#include "clr.h"
#include <strings.h>

struct Known K;
pthread_mutex_t clr_lock;
__thread u32 clr_locks;
static Class *static_list; // mọi lớp có vùng tĩnh, cho GC
Class *clr_static_list(void); Class *clr_static_list(void) { return static_list; }
Class **clr_tls_classes; u32 clr_ntls;

void *perm(size_t n) {
    static pthread_mutex_t lk = PTHREAD_MUTEX_INITIALIZER; static u8 *cur, *end;
    n = (n + 15) & ~(size_t)15;
    if (n > 1 << 18) { void *p = mmap(NULL, n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0); if (p == MAP_FAILED) die("clr: hết bộ nhớ"); return p; }
    pthread_mutex_lock(&lk);
    if (cur + n > end) { cur = mmap(NULL, 4 << 20, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0); if (cur == MAP_FAILED) die("clr: hết bộ nhớ"); end = cur + (4 << 20); }
    u8 *p = cur; cur += n;
    pthread_mutex_unlock(&lk);
    return p;
}
const void *low_of(const void *p, size_t n) { return !PTR32 || !((u64)p >> 31) ? p : memcpy(perm(n), p, n); }
char *perm_str(const char *s) { const size_t n = strlen(s) + 1; return memcpy(perm(n), s, n); }

// ---- lỗi nạp kiểu: ghi lại, nơi gọi ném khi không còn giữ khoá ----
static __thread char te_ns[64], te_name[64], te_msg[1024];
void clr_type_error(const char *ns, const char *name, const char *fmt, ...) {
    if (te_name[0]) return;
    va_list v; va_start(v, fmt); vsnprintf(te_msg, sizeof te_msg, fmt, v); va_end(v);
    snprintf(te_ns, sizeof te_ns, "%s", ns); snprintf(te_name, sizeof te_name, "%s", name);
    if (clr_trace) fprintf(stderr, "vigil-clr: lỗi kiểu %s: %s\n", name, te_msg);
}
bool clr_pending_type_error(void) { return te_name[0] != 0; }
void clr_clear_type_error(void); void clr_clear_type_error(void) { te_name[0] = 0; }
void clr_throw_type_error(ClrThread *t) {
    char name[64], ns[64], msg[1024]; memcpy(name, te_name, 64); memcpy(ns, te_ns, 64); memcpy(msg, te_msg, 1024);
    te_name[0] = 0;
    const char *q = !strcmp(name, "TypeLoadException") && !strncmp(msg, "Could not load type '", 21) ? msg + 21 : NULL, *e = q ? strstr(q, "' from assembly '") : NULL;
    if (e) { Object *volatile o = clr_exc_new(t, ns, name, msg); String *s = str_utf8n(t, q, e - q); FLD(o, fld_off(o->cls, "ClassName"), String *) = s; clr_throw(t, o); } // TypeLoadException.TypeName
    clr_throw_new(t, ns, name, "%s", msg);
}

static void bad_class(Class *c) { clr_type_error("System", "TypeLoadException", "%s", c->bad); }
static void set_bad(Class *c, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void set_bad(Class *c, const char *fmt, ...) { char b[1024]; va_list v; va_start(v, fmt); vsnprintf(b, sizeof b, fmt, v); va_end(v); if (!c->bad) c->bad = perm_str(b); bad_class(c); }
static Class *cls_new(int kind) { Class *c = perm(sizeof *c); c->kind = (u8)kind; c->sc = 0xff; return c; }
static void set_supers(Class *c) {
    const u32 d = c->parent ? c->parent->depth : 0;
    c->supers = perm((d + 1) * sizeof(void *));
    if (d) memcpy(c->supers, c->parent->supers, d * sizeof(void *));
    c->supers[d] = c; c->depth = (u16)(d + 1);
}
static u8 st_of(u8 et) {
    static const u8 st[0x20] = { [ET_VOID] = S_VOID, [ET_BOOLEAN] = S_U1, [ET_CHAR] = S_U2, [ET_I1] = S_I1, [ET_U1] = S_U1, [ET_I2] = S_I2, [ET_U2] = S_U2, [ET_I4] = S_I4, [ET_U4] = S_U4, [ET_I8] = S_I8, [ET_U8] = S_I8,
        [ET_R4] = S_R4, [ET_R8] = S_R8, [ET_STRING] = S_REF, [ET_PTR] = S_I8, [ET_BYREF] = S_I8, [ET_VALUETYPE] = S_VT, [ET_CLASS] = S_REF, [ET_VAR] = S_REF, [ET_ARRAY] = S_REF, [ET_TYPEDBYREF] = S_VT,
        [ET_I] = S_I8, [ET_U] = S_I8, [ET_FNPTR] = S_I8, [ET_OBJECT] = S_REF, [ET_SZARRAY] = S_REF, [ET_MVAR] = S_REF };
    return PTR32 && (et == ET_I || et == ET_U || et == ET_PTR || et == ET_FNPTR) ? S_IP : st[et];
}
static const u8 st_size[] = { [S_I1] = 1, [S_U1] = 1, [S_I2] = 2, [S_U2] = 2, [S_IP] = 4, [S_I4] = 4, [S_U4] = 4, [S_I8] = 8, [S_R4] = 4, [S_R8] = 8, [S_REF] = 8, [S_VT] = 0, [S_VOID] = 0 };

void cls_reparent(Class *c, Class *p); void cls_reparent(Class *c, Class *p) { // TypeBuilder.SetParent sau khi vỏ đã dựng
    c->parent = p; c->is_vt = c->is_enum = c->is_dlg = 0; c->et = ET_CLASS;
    if (p && p->im->corlib && !strcmp(p->ns, "System")) { if (p == K.enum_) c->is_vt = c->is_enum = 1; else if (p == K.valuetype) c->is_vt = 1; else if (p == K.mdelegate) c->is_dlg = 1; }
    if (c->is_vt) c->et = ET_VALUETYPE; c->st = st_of(c->et); set_supers(c);
}
u32 gparam_rows(Image *im, u32 owner, u32 *first) {
    const u32 r = md_find(im, T_GENPARAM, 2, owner); u32 n = 0;
    if (!r) return 0;
    *first = r;
    while (r + n <= im->t[T_GENPARAM].rows && md(im, T_GENPARAM, r + n, 2) == owner) n++;
    return n;
}
static Class **make_gparams(Image *im, u32 owner, u32 *pn, int kind, void *own) {
    u32 first = 0; const u32 n = gparam_rows(im, owner, &first);
    *pn = n; if (!n) return NULL;
    Class **g = perm(n * sizeof *g);
    for (u32 i = 0; i < n; i++) {
        Class *c = g[i] = cls_new(kind);
        c->et = kind == K_VAR ? ET_VAR : ET_MVAR; c->st = S_REF; c->vsize = 8; c->align = 8; c->size = OBJ_HDR; c->is_open = 1; c->im = im; c->name = md_name(im, T_GENPARAM, first + i, 3); c->ns = "";
        c->gpar_index = i; c->gpar_flags = md(im, T_GENPARAM, first + i, 1); c->gpar_owner = own; c->gpar_row = first + i; c->lv_layout = 2; c->init = 2; c->parent = K.object;
        if (K.object) set_supers(c);
    }
    return g;
}
Class **gpar_constraints(Class *c); // kiểu ràng buộc của một tham số generic
Class **gpar_constraints(Class *c) {
    if (c->gcons_ok) return c->gcons;
    LOCKED();
    if (!c->gcons_ok) {
        Image *im = c->im; u32 r = md_find(im, T_GENPARAMCON, 0, c->gpar_row), n = 0;
        if (r) while (r + n <= im->t[T_GENPARAMCON].rows && md(im, T_GENPARAMCON, r + n, 0) == c->gpar_row) n++;
        Class **v = n ? perm(n * sizeof *v) : NULL; u32 k = 0;
        const GCtx g = c->kind == K_VAR ? cls_ctx(c->gpar_owner) : mth_ctx(c->gpar_owner);
        for (u32 i = 0; i < n; i++) if ((v[k] = cls_token(im, tok_typedefref(md(im, T_GENPARAMCON, r + i, 1)), &g))) k++;
        c->gcons = v; c->ngcons = k; c->gcons_ok = true;
    }
    UNLOCK();
    return c->gcons;
}
GCtx cls_ctx(Class *c) { return (GCtx){ c->gargs, c->ngargs, NULL, 0 }; }
GCtx mth_ctx(Method *m) { return (GCtx){ m->cls->gargs, m->cls->ngargs, m->gargs, m->ngargs }; }

static u8 prim_et(const char *n) {
    static const struct { const char *n; u8 et; } t[] = { { "Void", ET_VOID }, { "Boolean", ET_BOOLEAN }, { "Char", ET_CHAR }, { "SByte", ET_I1 }, { "Byte", ET_U1 }, { "Int16", ET_I2 }, { "UInt16", ET_U2 }, { "Int32", ET_I4 }, { "UInt32", ET_U4 },
        { "Int64", ET_I8 }, { "UInt64", ET_U8 }, { "Single", ET_R4 }, { "Double", ET_R8 }, { "IntPtr", ET_I }, { "UIntPtr", ET_U }, { "String", ET_STRING }, { "Object", ET_OBJECT }, { "TypedReference", ET_TYPEDBYREF } };
    for (size_t i = 0; i < sizeof t / sizeof *t; i++) if (!strcmp(n, t[i].n)) return t[i].et;
    return 0;
}
Class *cls_typedef(Image *im, u32 row) {
    if (row - 1 >= im->t[T_TYPEDEF].rows) return NULL;
    Class *c = __atomic_load_n(&im->typedefs[row], __ATOMIC_ACQUIRE);
    if (c && __atomic_load_n(&c->made, __ATOMIC_ACQUIRE)) return c; // chưa made: luồng khác còn đang dựng, phải đợi ở khoá
    LOCKED();
    if ((c = im->typedefs[row])) { UNLOCK(); return c; }
    c = cls_new(K_DEF);
    c->im = im; c->row = row; c->flags = md(im, T_TYPEDEF, row, 0); c->name = md_name(im, T_TYPEDEF, row, 1); c->ns = md_name(im, T_TYPEDEF, row, 2);
    c->is_iface = (c->flags & 0x20) != 0; c->is_abstract = (c->flags & 0x80) != 0; c->before_field_init = (c->flags & 0x100000) != 0;
    c->et = ET_CLASS; c->st = S_REF;
    im->typedefs[row] = c;
    if (im->nest_of[row]) c->nest = cls_typedef(im, im->nest_of[row]);
    c->gargs = make_gparams(im, row << 1, &c->ngargs, K_VAR, c);
    if (c->ngargs) c->is_gdef = c->is_open = 1;
    if (im->corlib && !strcmp(c->ns, "System") && !c->nest) { const u8 e = prim_et(c->name); if (e) c->et = e; }
    const u32 ext = tok_typedefref(md(im, T_TYPEDEF, row, 3));
    if (ext) {
        const GCtx g = cls_ctx(c);
        c->parent = cls_token(im, ext, &g);
        if (!c->parent) { clr_type_error("System", "TypeLoadException", "Could not load type '%s.%s' from assembly '%s'.", c->ns, c->name, im->name); c->parent = K.object; }
        Class *p = c->parent;
        if (p && (p->is_enum || (p->im && p->im->corlib && !strcmp(p->ns, "System") && (!strcmp(p->name, "Enum") || (!strcmp(p->name, "ValueType") && strcmp(c->name, "Enum")))))) {
            if (!strcmp(p->name, "Enum")) c->is_enum = 1;
            c->is_vt = 1; if (c->et == ET_CLASS) c->et = ET_VALUETYPE;
        }
        if ((c->flags & 0x1000) && p == K.object && !c->is_iface) c->parent = cls_get("System", "__ComObject"); // lớp COM nhập
        if (p && im->corlib && !strcmp(p->name, "Delegate") && !strcmp(c->name, "MulticastDelegate")) c->is_dlg = 0;
        else if (p && p->im && p->im->corlib && !strcmp(p->name, "MulticastDelegate")) c->is_dlg = 1;
    } else if (c->is_iface) c->parent = NULL;
    c->st = st_of(c->et);
    set_supers(c);
    if (c->is_vt && im->t[T_CUSTOMATTR].rows) c->is_byreflike = cls_custom_attr(im, row << 5 | 3, "System.Runtime.CompilerServices", "IsByRefLikeAttribute") != 0;
    __atomic_store_n(&c->made, 1, __ATOMIC_RELEASE);
    UNLOCK();
    return c;
}

// ---- thể hiện generic ----
static Class **inst_hash; static u32 inst_cap, inst_n;
static u32 args_hash(const void *d, Class **a, u32 n) { u64 h = (u64)d >> 4; for (u32 i = 0; i < n; i++) h = (h ^ (u64)a[i] >> 4) * 0x9e3779b97f4a7c15ull; return (u32)(h >> 32 ^ h); }
static bool bad_garg(const Class *c) { return c->et == ET_VOID || c->kind == K_BYREF || c->is_byreflike || c->et == ET_TYPEDBYREF; } // không thể làm tham số generic
Class *cls_inst(Class *def, Class **args, u32 n) {
    if (!def || !def->is_gdef || n != def->ngargs) { clr_type_error("System", "TypeLoadException", "Bad generic instantiation of '%s'.", def ? def->name : "?"); return NULL; }
    if (!memcmp(def->gargs, args, n * sizeof *args)) return def;
    for (u32 i = 0; i < n; i++) if (bad_garg(args[i])) { char b[600]; clr_type_error("System", "TypeLoadException", "The generic type '%s' was used with an invalid instantiation in assembly '%s'.", cls_fullname(def, b, sizeof b, 0), def->im->name); return NULL; }
    const u32 h = args_hash(def, args, n);
    LOCKED();
    if (inst_n * 2 >= inst_cap) {
        const u32 nc = inst_cap ? inst_cap * 2 : 1024; Class **v = perm(nc * sizeof *v);
        for (u32 i = 0; i < inst_cap; i++) for (Class *c = inst_hash[i], *x; c; c = x) { x = c->next_hash; const u32 k = args_hash(c->gdef, c->gargs, c->ngargs) & (nc - 1); c->next_hash = v[k]; v[k] = c; }
        inst_hash = v; inst_cap = nc;
    }
    Class *c = inst_hash[h & (inst_cap - 1)];
    for (; c; c = c->next_hash) if (c->gdef == def && !memcmp(c->gargs, args, n * sizeof *args)) { UNLOCK(); return c; }
    c = cls_new(K_INST);
    c->gdef = def; c->im = def->im; c->row = def->row; c->flags = def->flags; c->name = def->name; c->ns = def->ns; c->nest = def->nest; c->et = def->et; c->st = def->st;
    c->is_vt = def->is_vt; c->is_enum = def->is_enum; c->is_iface = def->is_iface; c->is_dlg = def->is_dlg; c->is_abstract = def->is_abstract; c->before_field_init = def->before_field_init; c->is_byreflike = def->is_byreflike;
    c->ngargs = n; c->gargs = perm(n * sizeof *args); memcpy(c->gargs, args, n * sizeof *args);
    for (u32 i = 0; i < n; i++) if (args[i]->is_open) c->is_open = 1;
    c->next_hash = inst_hash[h & (inst_cap - 1)]; inst_hash[h & (inst_cap - 1)] = c; inst_n++;
    if (def->parent) {
        static u32 deep; const GCtx g = cls_ctx(c); // kiểu cha nở ra vô hạn thì từ chối như Windows
        if (deep > 200) { clr_type_error("System", "TypeLoadException", "Could not load type '%s' from assembly '%s'.", def->name, def->im->name); c->parent = K.object; } else { deep++; c->parent = cls_inflate(def->parent, &g); deep--; if (!c->parent) c->parent = K.object; }
    }
    set_supers(c);
    UNLOCK();
    return c;
}
Class *cls_array(Class *e) {
    if (!e) return NULL;
    Class *c = __atomic_load_n(&e->a_sz, __ATOMIC_ACQUIRE); if (c) return c;
    LOCKED();
    if (!(c = e->a_sz)) {
        c = cls_new(K_SZARRAY); c->et = ET_SZARRAY; c->st = S_REF; c->elem = e; c->rank = 1; c->parent = K.array; c->im = e->im; c->name = "[]"; c->ns = e->ns; c->flags = 0x2101; c->is_open = e->is_open; c->init = 2;
        set_supers(c); __atomic_store_n(&e->a_sz, c, __ATOMIC_RELEASE);
    }
    UNLOCK(); return c;
}
Class *cls_mdarray(Class *e, int rank) {
    if (!e) return NULL;
    LOCKED(); Class *c = e->a_md;
    for (; c; c = c->next_md) if (c->rank == rank) break;
    if (!c) {
        c = cls_new(K_MDARRAY); c->et = ET_ARRAY; c->st = S_REF; c->elem = e; c->rank = (u8)rank; c->parent = K.array; c->im = e->im; c->name = "[,]"; c->ns = e->ns; c->flags = 0x2101; c->is_open = e->is_open; c->init = 2;
        set_supers(c); c->next_md = e->a_md; e->a_md = c;
    }
    UNLOCK(); return c;
}
static Class *derived(Class *e, Class **slot, int kind, u8 et, const char *name) {
    LOCKED(); Class *c = *slot;
    if (!c) {
        c = cls_new(kind); c->et = et; c->st = PTR32 && et == ET_PTR ? S_IP : S_I8; c->elem = e; c->im = e->im; c->name = name; c->ns = e->ns; c->is_open = e->is_open; c->vsize = c->align = c->st == S_IP ? 4 : 8; c->size = 24; c->init = 2; c->lv_layout = 2;
        set_supers(c); *slot = c;
    }
    UNLOCK(); return c;
}
Class *cls_ptr(Class *e) { return e ? derived(e, &e->a_ptr, K_PTR, ET_PTR, "*") : NULL; }
Class *cls_byref(Class *e) { return e ? derived(e, &e->a_ref, K_BYREF, ET_BYREF, "&") : NULL; }
bool gctx_open(const GCtx *g) { for (u32 i = 0; i < g->nc; i++) if (g->c[i]->is_open) return true; for (u32 i = 0; i < g->nm; i++) if (g->m[i]->is_open) return true; return false; }
Class *cls_inflate(Class *c, const GCtx *g) {
    if (!c || !c->is_open) return c;
    switch (c->kind) {
    case K_VAR: return c->gpar_index < g->nc ? g->c[c->gpar_index] : c;
    case K_MVAR: return c->gpar_index < g->nm ? g->m[c->gpar_index] : c;
    case K_SZARRAY: return cls_array(cls_inflate(c->elem, g));
    case K_MDARRAY: return cls_mdarray(cls_inflate(c->elem, g), c->rank);
    case K_PTR: return cls_ptr(cls_inflate(c->elem, g));
    case K_BYREF: return cls_byref(cls_inflate(c->elem, g));
    case K_DEF: case K_INST: {
        Class *a[32]; if (c->ngargs > 32) return c;
        for (u32 i = 0; i < c->ngargs; i++) if (!(a[i] = cls_inflate(c->gargs[i], g))) return NULL;
        return cls_inst(c->kind == K_DEF ? c : c->gdef, a, c->ngargs);
    }
    }
    return c;
}

// ---- từ token và chữ ký ----
static Class *no_type(Image *im, const char *ns, const char *name, const char *from) {
    (void)im; clr_type_error("System", "TypeLoadException", "Could not load type '%s%s%s' from assembly '%s'.", ns, *ns ? "." : "", name, from); return NULL;
}
static Class *typeref(Image *im, u32 row) {
    if (row - 1 >= im->t[T_TYPEREF].rows) return NULL;
    { Class *const x = __atomic_load_n(&im->typerefs[row], __ATOMIC_ACQUIRE); if (x && (x->kind != K_DEF || !x->row || __atomic_load_n(&x->made, __ATOMIC_ACQUIRE))) return x; }
    const u32 scope = md(im, T_TYPEREF, row, 0); const char *name = md_name(im, T_TYPEREF, row, 1), *ns = md_name(im, T_TYPEREF, row, 2); Class *c = NULL;
    switch (scope & 3) {
    case 0: c = image_find(im, ns, name); break;
    case 1: { // module khác của cùng assembly
        const char *mn = md_name(im, T_MODULEREF, scope >> 2, 0); Image *top = im->manifest ? im->manifest : im, *to = !strcmp(md_name(top, T_MODULE, 1, 1), mn) ? top : NULL; for (u32 i = 1; i <= top->t[T_FILE].rows && !to; i++) if (!strcasecmp(md_name(top, T_FILE, i, 1), mn)) to = image_module(top, i);
        if (!to) { clr_type_error("System.IO", "FileNotFoundException", "Could not load file or assembly '%s' or one of its dependencies. The system cannot find the file specified.", mn); return NULL; } if (!(c = image_find(to, ns, name))) return no_type(im, ns, name, top->name); break;
    }
    case 2: {
        Image *to = image_asmref(im, scope >> 2);
        if (!to) {
            const u32 r = scope >> 2; char tok[17] = "null"; u32 n; const u8 *k = md_blob(im, md(im, T_ASMREF, r, 5), &n); u8 tk[8];
            if (n) { if (n == 8) memcpy(tk, k, 8); else public_key_token(k, n, tk); for (int i = 0; i < 8; i++) sprintf(tok + 2 * i, "%02x", tk[i]); }
            clr_type_error("System.IO", "FileNotFoundException", "Could not load file or assembly '%s, Version=%u.%u.%u.%u, Culture=neutral, PublicKeyToken=%s' or one of its dependencies. The system cannot find the file specified.",
                md_name(im, T_ASMREF, r, 6), md(im, T_ASMREF, r, 0), md(im, T_ASMREF, r, 1), md(im, T_ASMREF, r, 2), md(im, T_ASMREF, r, 3), tok);
            return NULL;
        }
        if (!(c = image_find(to, ns, name))) return no_type(im, ns, name, to->name);
        break;
    }
    case 3: {
        Class *out = typeref(im, scope >> 2);
        if (!out) return NULL;
        for (u32 i = 1; i <= out->im->t[T_NESTED].rows; i++) if (md(out->im, T_NESTED, i, 1) == out->row) { const u32 in = md(out->im, T_NESTED, i, 0); if (!strcmp(md_name(out->im, T_TYPEDEF, in, 1), name)) { c = cls_typedef(out->im, in); break; } }
        if (!c) return no_type(im, out->name, name, out->im->name);
    }
    }
    if (!c) return no_type(im, ns, name, im->name);
    __atomic_store_n(&im->typerefs[row], c, __ATOMIC_RELEASE); return c;
}
Class *cls_token(Image *im, u32 tok, const GCtx *g) {
    const u32 row = tok & 0xffffff; Class *c; if (unlikely(im->dyn != NULL) && dyn_owns(im, tok)) return dyn_class(im, tok, g);
    switch (tok >> 24) {
    case T_TYPEDEF: return cls_typedef(im, row);
    case T_TYPEREF: LOCKED(); c = typeref(im, row); UNLOCK(); return c;
    case T_TYPESPEC: { const u8 *p = md_blob(im, md(im, T_TYPESPEC, row, 0), NULL); return cls_sig(im, &p, g); }
    }
    clr_type_error("System", "BadImageFormatException", "Bad type token 0x%08x.", tok);
    return NULL;
}
void sig_skip1(const u8 **p) { // bỏ qua đúng một kiểu mà không nạp nó
    for (int need = 1; need;) { const u8 e = *(*p)++; need--; switch (e) {
        case ET_PTR: case ET_BYREF: case ET_SZARRAY: case ET_PINNED: case ET_SENTINEL: need++; break; case ET_CMOD_REQD: case ET_CMOD_OPT: sig_u(p); need++; break;
        case ET_VALUETYPE: case ET_CLASS: case ET_VAR: case ET_MVAR: sig_u(p); break; case ET_GENERICINST: if (*(*p)++ == ET_INTERNAL) *p += 8; else sig_u(p); need += (int)sig_u(p); break;
        case ET_ARRAY: { sig_skip1(p); sig_u(p); for (int k = 0; k < 2; k++) { u32 z = sig_u(p); while (z--) sig_u(p); } break; }
        case ET_FNPTR: { const u32 cc = *(*p)++; if (cc & 0x10) sig_u(p); need += (int)sig_u(p) + 1; break; } case ET_INTERNAL: *p += 8; break; default: break; } }
}
static void skip_sig(Image *im, const u8 **p) { GCtx g = { 0 }; (void)g;
    u32 cc = *(*p)++, n; if (cc & 0x10) sig_u(p); n = sig_u(p);
    for (u32 i = 0; i <= n; i++) { // bỏ qua một kiểu mà không nạp nó
        int need = 1;
        while (need) { const u8 e = *(*p)++; need--;
            switch (e) {
            case ET_PTR: case ET_BYREF: case ET_SZARRAY: case ET_PINNED: case ET_SENTINEL: need++; break;
            case ET_CMOD_REQD: case ET_CMOD_OPT: sig_u(p); need++; break;
            case ET_VALUETYPE: case ET_CLASS: case ET_VAR: case ET_MVAR: sig_u(p); break;
            case ET_GENERICINST: (*p)++; sig_u(p); need += (int)sig_u(p); break;
            case ET_ARRAY: { // kiểu, rank, cỡ, cận
                const u8 *q = *p; Class *x = cls_sig(im, &q, &g); (void)x; clr_clear_type_error(); *p = q; sig_u(p); u32 k = sig_u(p); while (k--) sig_u(p); k = sig_u(p); while (k--) sig_i(p); break; }
            case ET_FNPTR: skip_sig(im, p); break; case ET_INTERNAL: *p += 8; break;
            }
        }
    }
}
Class *cls_sig(Image *im, const u8 **p, const GCtx *g) {
    for (;;) {
        const u8 e = *(*p)++;
        switch (e) {
        case ET_VOID: return K.void_; case ET_BOOLEAN: return K.boolean; case ET_CHAR: return K.char_; case ET_I1: return K.i1; case ET_U1: return K.u1; case ET_I2: return K.i2; case ET_U2: return K.u2;
        case ET_I4: return K.i4; case ET_U4: return K.u4; case ET_I8: return K.i8; case ET_U8: return K.u8_; case ET_R4: return K.r4; case ET_R8: return K.r8; case ET_STRING: return K.string; case ET_OBJECT: return K.object;
        case ET_I: return K.i; case ET_U: return K.u; case ET_TYPEDBYREF: return K.typedref;
        case ET_PTR: return cls_ptr(cls_sig(im, p, g));
        case ET_BYREF: return cls_byref(cls_sig(im, p, g));
        case ET_SZARRAY: return cls_array(cls_sig(im, p, g));
        case ET_VALUETYPE: case ET_CLASS: return cls_token(im, tok_typedefref(sig_u(p)), g);
        case ET_VAR: { const u32 i = sig_u(p); if (g && i < g->nc) return g->c[i]; clr_type_error("System", "BadImageFormatException", "Bad type variable %u.", i); return NULL; }
        case ET_MVAR: { const u32 i = sig_u(p); if (g && i < g->nm) return g->m[i]; clr_type_error("System", "BadImageFormatException", "Bad method type variable %u.", i); return NULL; }
        case ET_ARRAY: {
            Class *el = cls_sig(im, p, g); const u32 rank = sig_u(p); u32 n = sig_u(p); while (n--) sig_u(p); n = sig_u(p); while (n--) sig_i(p);
            return cls_mdarray(el, (int)rank);
        }
        case ET_GENERICINST: {
            Class *def; if (**p == ET_INTERNAL) { memcpy(&def, *p + 1, 8); *p += 9; } else { (*p)++; def = cls_token(im, tok_typedefref(sig_u(p)), g); } const u32 n = sig_u(p); Class *a[32];
            if (n > 32) { clr_type_error("System", "TypeLoadException", "Too many generic arguments."); return NULL; }
            for (u32 i = 0; i < n; i++) if (!(a[i] = cls_sig(im, p, g))) return NULL;
            return def ? cls_inst(def, a, n) : NULL;
        }
        case ET_FNPTR: {
            const u8 *at = *p; skip_sig(im, p); static Class *fn;
            LOCKED(); if (!fn) { fn = cls_new(K_FNPTR); fn->et = ET_FNPTR; fn->st = PTR32 ? S_IP : S_I8; fn->vsize = fn->align = PTR32 ? 4 : 8; fn->size = 24; fn->init = 2; fn->lv_layout = 2; fn->name = "fnptr"; fn->ns = ""; fn->im = corlib; fn->fnsig = at; set_supers(fn); } UNLOCK();
            return fn;
        }
        case ET_CMOD_REQD: case ET_CMOD_OPT: sig_u(p); break;
        case ET_PINNED: case ET_SENTINEL: break;
        case ET_INTERNAL: { Class *c; memcpy(&c, *p, 8); *p += 8; return g && c->is_open ? cls_inflate(c, g) : c; } // chỉ có trong chữ ký do Reflection.Emit dựng
        default: clr_type_error("System", "BadImageFormatException", "Bad element type 0x%02x in signature.", e); return NULL;
        }
    }
}
// Kiểu của các tham số sau dấu "..." ở nơi gọi vararg; trả về số lượng, ~0u nếu lỗi
u32 sig_extra(Image *im, u32 tok, const GCtx *g, Class **out, u32 max) {
    const u8 *p; if (im->dyn) p = dyn_vasig(im, tok); else if (tok >> 24 == T_MEMBERREF) p = md_blob(im, md(im, T_MEMBERREF, tok & 0xffffff, 2), NULL); else return 0; // MethodDef: không có gì thêm
    if (!p) return 0; const u8 cc = *p++; if (cc & 0x10) sig_u(&p); const u32 n = sig_u(&p); u32 k = 0; bool more = false; if (!im->dyn) sig_skip1(&p);
    for (u32 i = 0; i < n; i++) { if (*p == ET_SENTINEL) { p++; more = true; } if (!more) { sig_skip1(&p); continue; } if (k == max || !(out[k++] = cls_sig(im, &p, g))) return ~0u; } return k;
}
Class *cls_get(const char *ns, const char *name) {
    char buf[128]; snprintf(buf, sizeof buf, "%s", name); char *in = strchr(buf, '/'); if (in) *in++ = 0;
    Class *c = image_find(corlib, ns, buf);
    if (c && in) { Class *o = c; c = NULL; for (u32 i = 1; i <= corlib->t[T_NESTED].rows; i++) if (md(corlib, T_NESTED, i, 1) == o->row && !strcmp(md_name(corlib, T_TYPEDEF, md(corlib, T_NESTED, i, 0), 1), in)) c = cls_typedef(corlib, md(corlib, T_NESTED, i, 0)); }
    if (!c) die("clr: mscorlib không có %s.%s", ns, name);
    return c;
}

// ---- trường và bố cục ----
static void load_fields(Class *c) {
    if (c->fields || c->kind > K_INST) return;
    const u32 from = md(c->im, T_TYPEDEF, c->row, 4), to = md_list_end(c->im, T_TYPEDEF, c->row, 4, T_FIELD), n = to > from ? to - from : 0;
    Field *f = perm((n + 1) * sizeof *f);
    if (c->kind == K_INST) { cls_layout(c->gdef); memcpy(f, c->gdef->fields, n * sizeof *f); const GCtx g = cls_ctx(c); for (u32 i = 0; i < n; i++) { f[i].cls = c; f[i].def = &c->gdef->fields[i]; f[i].type = cls_inflate(f[i].type, &g); f[i].offset = 0; } }
    else {
        const GCtx g = cls_ctx(c);
        for (u32 i = 0; i < n; i++) {
            f[i].cls = c; f[i].row = from + i; f[i].flags = (u16)md(c->im, T_FIELD, from + i, 0); f[i].name = md_name(c->im, T_FIELD, from + i, 1);
            const u8 *p = md_blob(c->im, md(c->im, T_FIELD, from + i, 2), NULL); p++;
            f[i].type = cls_sig(c->im, &p, &g);
            if (!f[i].type) f[i].type = K.object; // lỗi đã ghi lại, nơi gọi ném
            f[i].has_rva = (f[i].flags & 0x100) != 0;
            if ((f[i].flags & (F_STATIC | F_LITERAL)) == F_STATIC && c->im->t[T_CUSTOMATTR].rows) f[i].tls = cls_custom_attr(c->im, (from + i) << 5 | 1, "System", "ThreadStaticAttribute") ? 1 : cls_custom_attr(c->im, (from + i) << 5 | 1, "System", "ContextStaticAttribute") ? 2 : 0;
        }
    }
    c->nfields = n; __atomic_store_n(&c->fields, f, __ATOMIC_RELEASE);
}
static void add_refs(u32 **v, u32 *n, u32 *cap, Class *ty, u32 at) {
    if (ty->st == S_REF || ty->st == S_VT) {
        const u32 k = ty->st == S_REF ? 1 : ty->nrefs;
        if (*n + k > *cap) { *cap = (*n + k) * 2 + 4; *v = realloc(*v, *cap * 4); }
        if (ty->st == S_REF) (*v)[(*n)++] = at; else for (u32 i = 0; i < k; i++) (*v)[(*n)++] = at + ty->refs[i];
    }
}
static u32 *keep_refs(u32 *v, u32 n) { u32 *r = NULL; if (n) { r = perm(n * 4); memcpy(r, v, n * 4); } free(v); return r; }
static bool wide_ptr(const Class *c, const Class *ty) { // xem Image.pad. Struct trong lớp Interop của corefx đưa thẳng cho Windows bằng con trỏ nên phải đúng bố cục 32 bit
    if (ty->st != S_IP || ty->is_enum || !c->im->pad || c == K.i || c == K.u) return false;
    while (c->nest) c = c->nest; return strcmp(c->name, "Interop") != 0;
}
void cls_layout(Class *c) {
    if (__atomic_load_n(&c->lv_layout, __ATOMIC_ACQUIRE) == 2) { if (unlikely(c->bad != NULL)) bad_class(c); return; }
    LOCKED();
    if (unlikely(c->im && c->im->dyn) && c->kind <= K_INST && dyn_unmade(c->im, c->row)) { clr_type_error("System", "TypeLoadException", "Could not load type '%s' from assembly '%s'.", c->name, c->im->name); UNLOCK(); return; }
    if (c->lv_layout) { // 1: đang làm, tức là kiểu giá trị chứa chính nó
        if (c->lv_layout == 1 && c->is_vt && c->st == S_VT) clr_type_error("System", "TypeLoadException", "Could not load type '%s.%s' from assembly '%s' because it contains itself.", c->ns, c->name, c->im->name);
        UNLOCK(); return;
    }
    c->lv_layout = 1;
    if (c->st != S_VT) { c->vsize = st_size[c->st]; c->align = (u8)(c->vsize ? c->vsize : 1); }
    if (c->kind == K_SZARRAY || c->kind == K_MDARRAY) { cls_layout(c->elem); c->size = ARR_DATA; c->has_refs = c->elem->st == S_REF || c->elem->has_refs; }
    else {
        if (c->parent) cls_layout(c->parent);
        load_fields(c);
        Class *p = c->parent; u32 base = c->is_vt || !p ? 0 : p->size - OBJ_HDR, end = base, maxal = 1, cap = 0, nr = 0; u32 *refs = NULL;
        if (!c->is_vt && p) for (u32 i = 0; i < p->nrefs; i++) { if (nr == cap) { cap = cap * 2 + 8; refs = realloc(refs, cap * 4); } refs[nr++] = p->refs[i]; }
        const u32 kind = c->flags & 0x18; u32 pack = 0, fixed = 0; const u32 cl = c->im->t[T_CLASSLAYOUT].rows ? md_find(c->im, T_CLASSLAYOUT, 2, c->row) : 0;
        if (cl) { pack = md(c->im, T_CLASSLAYOUT, cl, 0); fixed = md(c->im, T_CLASSLAYOUT, cl, 1); }
        for (u32 i = 0; i < c->nfields; i++) if (!(c->fields[i].flags & F_STATIC)) {
            Class *ty = c->fields[i].type;
            if (c->is_enum && !c->elem) { c->elem = ty; c->st = ty->st; }
            if (ty->is_vt) cls_layout(ty); else { ty->vsize = st_size[ty->st]; ty->align = (u8)(ty->vsize ? ty->vsize : 1); } // kiểu tham chiếu: chưa cần xếp ruột, nhờ vậy vòng qua lớp không thành lỗi
        }
        if (c->is_enum && !c->elem && c->kind <= K_INST) { char n[400]; c->elem = K.i4; c->st = K.i4->st; set_bad(c, "Could not load type '%s' from assembly '%s' because it is an enum without an underlying value field.", cls_fullname(c, n, sizeof n, 0), c->im->name); }
        if (c->is_enum && c->elem) { c->vsize = c->elem->vsize; c->align = c->elem->align; end = c->vsize; maxal = c->align; }
        else if (kind == 0x10) { // chỉ rõ từng trường
            for (u32 i = 0; i < c->nfields; i++) { Field *f = &c->fields[i]; if (f->flags & F_STATIC) continue;
                const u32 r = md_find(c->im, T_FIELDLAYOUT, 1, f->row); const u32 at = base + (r ? md(c->im, T_FIELDLAYOUT, r, 0) : 0);
                if (at % 8 && (f->type->st == S_REF || f->type->has_refs)) set_bad(c, "Could not load type '%s%s%s' from assembly '%s' because it contains an object field at offset %u that is incorrectly aligned or overlapped by a non-object field.", c->ns, *c->ns ? "." : "", c->name, c->im->name, at - base);
                f->offset = at; if (at + f->type->vsize > end) end = at + f->type->vsize;
                if (!(at % f->type->align) && f->type->align > maxal) maxal = f->type->align;
                if (at % 8 == 0) add_refs(&refs, &nr, &cap, f->type, at); }
            if (pack && maxal > pack) maxal = pack;
        } else if (c->is_vt || kind == 8) { // struct, hoặc lớp ghi Sequential: đúng thứ tự khai báo, vì mã quản lý ghim đối tượng rồi ghi theo Marshal.OffsetOf
            for (u32 i = 0; i < c->nfields; i++) { Field *f = &c->fields[i]; if (f->flags & F_STATIC) continue;
                const bool wp = wide_ptr(c, f->type); u32 al = wp ? 8 : f->type->align ? f->type->align : 1; if (pack && al > pack && !f->type->has_refs && f->type->st != S_REF) al = pack;
                if (al > maxal) maxal = al;
                f->offset = end = (end + al - 1) & ~(al - 1); end += wp ? 8 : f->type->vsize; add_refs(&refs, &nr, &cap, f->type, f->offset); }
        } else { // lớp: xếp lớn trước để không hở chỗ
            for (int al = 8; al; al >>= 1) for (u32 i = 0; i < c->nfields; i++) { Field *f = &c->fields[i]; if (f->flags & F_STATIC) continue; const bool wp = wide_ptr(c, f->type); if ((wp ? 8 : f->type->align) != al) continue;
                f->offset = end = (end + (u32)al - 1) & ~((u32)al - 1); end += wp ? 8 : f->type->vsize; add_refs(&refs, &nr, &cap, f->type, f->offset); }
        }
        if (fixed && c->is_vt && base + fixed > end) end = base + fixed;
        if (c->is_vt && c->st == S_VT) { if (!end) end = 1; c->vsize = fixed ? end : (end + maxal - 1) & ~(maxal - 1); // có Size thì không làm tròn
            c->align = (u8)maxal; end = c->vsize; }
        else if (c->is_vt) end = c->vsize;
        c->size = OBJ_HDR + end; c->nrefs = nr; c->refs = keep_refs(refs, nr); c->has_refs = nr != 0;
        if (c->is_vt && c->kind <= K_INST && c->st == S_VT && !strcmp(c->name, "Vector`1") && !strcmp(c->ns, "System.Numerics")) c->weird = 1;
    }
    __atomic_store_n(&c->lv_layout, 2, __ATOMIC_RELEASE);
    UNLOCK();
}
void static_link(Class *c); void static_link(Class *c) { c->next_static = static_list; __atomic_store_n(&static_list, c, __ATOMIC_RELEASE); } // giữ clr_lock
void cls_statics(Class *c) {
    if (__atomic_load_n(&c->lv_members, __ATOMIC_ACQUIRE) & 2) return;
    cls_layout(c);
    LOCKED();
    if (!(c->lv_members & 2) && c->kind <= K_INST) {
        u32 end = 0, tend = 0, nr = 0, cap = 0, tn = 0, tcap = 0; u32 *refs = NULL, *trefs = NULL;
        for (u32 i = 0; i < c->nfields; i++) { Field *f = &c->fields[i]; if (!(f->flags & F_STATIC) || (f->flags & F_LITERAL) || f->has_rva) continue;
            cls_layout(f->type); const u32 al = f->type->align > 8 || !f->type->align ? 8 : f->type->align;
            if (f->tls) { f->offset = tend = (tend + al - 1) & ~(al - 1); tend += f->type->vsize; add_refs(&trefs, &tn, &tcap, f->type, f->offset); }
            else { f->offset = end = (end + al - 1) & ~(al - 1); end += f->type->vsize; add_refs(&refs, &nr, &cap, f->type, f->offset); } }
        c->nsrefs = nr; c->srefs = keep_refs(refs, nr); c->ntrefs = tn; c->trefs = keep_refs(trefs, tn); c->statics_size = end; c->tls_size = tend;
        if (end) { c->statics = perm(end); c->next_static = static_list; __atomic_store_n(&static_list, c, __ATOMIC_RELEASE); }
        if (tend) {
            if (clr_ntls % 256 == 0) { Class **v = perm((clr_ntls + 256) * sizeof *v); if (clr_ntls) memcpy(v, clr_tls_classes, clr_ntls * sizeof *v); __atomic_store_n(&clr_tls_classes, v, __ATOMIC_RELEASE); }
            clr_tls_classes[clr_ntls] = c; c->tls_id = clr_ntls; __atomic_store_n(&clr_ntls, clr_ntls + 1, __ATOMIC_RELEASE);
        }
        __atomic_or_fetch(&c->lv_members, 2, __ATOMIC_RELEASE);
    }
    UNLOCK();
}
void *static_addr(ClrThread *t, Field *f) {
    Class *c = f->cls; cls_statics(c);
    if (f->has_rva) { const u32 r = md_find(c->im, T_FIELDRVA, 1, f->row); return (void *)image_rva(c->im, md(c->im, T_FIELDRVA, r, 0)); }
    if (!f->tls) return dom_here(t, c)->statics + f->offset;
    if (f->tls == 2 && t->context) { // ContextStatic ngoài Context mặc định: mỗi (Context, lớp) một vùng, giữ tới hết tiến trình vì chương trình chỉ tạo vài Context
        static struct Cs { struct Cs *next; Object *cx; Class *c; u8 *p; } *list; LOCKED(); struct Cs *q = list; while (q && (q->cx != t->context || q->c != c)) q = q->next;
        if (!q) { q = calloc(1, sizeof *q); q->cx = t->context; q->c = c; q->p = calloc(1, (c->tls_size + 7) & ~7u); gc_root(&q->cx); for (u32 i = 0; i < c->ntrefs; i++) gc_root((Object **)(q->p + c->trefs[i])); q->next = list; list = q; }
        UNLOCK(); return q->p + f->offset;
    }
    if (t->ntls <= c->tls_id) { const u32 n = (c->tls_id | 63) + 1; u8 **v = calloc(n, sizeof *v); if (t->tls) memcpy(v, t->tls, t->ntls * sizeof *v); u8 **old = t->tls; __atomic_store_n(&t->tls, v, __ATOMIC_RELEASE); t->ntls = n; free(old); }
    if (!t->tls[c->tls_id]) t->tls[c->tls_id] = calloc(1, (c->tls_size + 7) & ~7u);
    return t->tls[c->tls_id] + f->offset;
}
Field *cls_field(Class *c, const char *name) {
    for (; c; c = c->parent) { cls_layout(c); for (u32 i = 0; i < c->nfields; i++) if (!strcmp(c->fields[i].name, name)) return &c->fields[i]; }
    return NULL;
}
u32 fld_off(Class *c, const char *name) { Field *f = cls_field(c, name); if (!f) die("clr: %s không có trường %s", c->name, name); return OBJ_HDR + f->offset; }

// ---- phương thức ----
void cls_members(Class *c) {
    if (__atomic_load_n(&c->lv_members, __ATOMIC_ACQUIRE) & 1) { if (unlikely(c->bad != NULL)) bad_class(c); return; }
    LOCKED();
    if (!(c->lv_members & 1)) {
        if (c->kind <= K_INST && unlikely(c->im->dyn != NULL) && dyn_unmade(c->im, c->row)) { clr_type_error("System", "TypeLoadException", "Could not load type '%s' from assembly '%s'.", c->name, c->im->name); UNLOCK(); return; }
        if (c->kind <= K_INST) {
            const u32 from = md(c->im, T_TYPEDEF, c->row, 5), to = md_list_end(c->im, T_TYPEDEF, c->row, 5, T_METHOD), n = to > from ? to - from : 0;
            Method *v = perm((n + 1) * sizeof *v);
            if (c->kind == K_INST) cls_members(c->gdef);
            for (u32 i = 0; i < n; i++) {
                Method *m = &v[i]; Image *im = c->im; const u32 r = from + i;
                if (c->kind == K_INST) { Method *d = &c->gdef->methods[i]; m->iflags = d->iflags; m->flags = d->flags; m->name = d->name; m->sig = d->sig; m->gdef = NULL; m->is_icall = d->is_icall; m->is_pinvoke = d->is_pinvoke; }
                else { m->iflags = (u16)md(im, T_METHOD, r, 1); m->flags = (u16)md(im, T_METHOD, r, 2); m->name = md_name(im, T_METHOD, r, 3); m->sig = md_blob(im, md(im, T_METHOD, r, 4), NULL);
                    m->is_icall = (m->iflags & MI_ICALL) != 0; m->is_pinvoke = (m->flags & M_PINVOKE) != 0; }
                m->im = im; m->row = r; m->cls = c; m->slot = -1; m->hasthis = !(m->flags & M_STATIC); m->thisadj = c->is_vt && m->hasthis ? OBJ_HDR : 0; m->is_open = c->is_open;
                if (c->is_vt && (m->iflags & MI_SYNC) && m->hasthis) set_bad(c, "Could not load type '%s%s%s' from assembly '%s' because the method '%s' is synchronized, which a value type does not allow.", c->ns, *c->ns ? "." : "", c->name, im->name, m->name);
                if (m->sig[0] & 0x10) { m->gargs = make_gparams(im, r << 1 | 1, &m->ngargs, K_MVAR, m); m->is_open = true; }
                if ((m->flags & (M_SPECIAL | M_STATIC)) == (M_SPECIAL | M_STATIC) && !strcmp(m->name, ".cctor")) c->cctor = m;
                if (c->is_dlg && !strcmp(m->name, "Invoke")) c->invoke = m;
                else if (c->is_dlg && (m->iflags & MI_RUNTIME) && !strcmp(m->name, "BeginInvoke")) m->wrap = 20; else if (c->is_dlg && (m->iflags & MI_RUNTIME) && !strcmp(m->name, "EndInvoke")) m->wrap = 21;
                if (m->hasthis && !strcmp(m->name, ".ctor") && m->sig[1] == 0) c->ctor0 = m;
            }
            c->methods = v; c->nmethods = n; c->has_cctor = c->cctor != NULL;
            if (c->kind == K_DEF && K.a_i4 && (c->im->corlib || (c->im->name && (!strcmp(c->im->name, "System") || !strcmp(c->im->name, "WineMono.Security"))))) { extern void clr_overrides(Class *); __atomic_or_fetch(&c->lv_members, 1, __ATOMIC_RELEASE); clr_overrides(c); }
        } else if (c->kind == K_MDARRAY || c->kind == K_SZARRAY) { // Get, Set, Address, .ctor(độ dài), .ctor(cận dưới, độ dài)
            static const char *const nm[] = { "Get", "Set", "Address", ".ctor", ".ctor" };
            u32 jag = 0; if (c->kind == K_SZARRAY) for (Class *e = c->elem; e->kind == K_SZARRAY; e = e->elem) jag++; // mảng lồng: thêm .ctor tạo sẵn các mảng con
            const int nm_ = c->kind == K_SZARRAY ? 4 + (int)jag : 5; Method *v = perm((size_t)nm_ * sizeof *v); const u32 rk = c->rank;
            for (int i = 0; i < nm_; i++) {
                Method *m = &v[i]; m->cls = c; m->im = c->im; m->name = nm[i > 4 ? 4 : i]; m->flags = i > 2 ? M_SPECIAL | 6 : 6; m->slot = -1; m->hasthis = 1; m->resolved = 1; m->wrap = (u8)(i > 4 ? 14 : 10 + i); m->is_open = c->is_open;
                m->nparams = (u16)(i == 1 ? rk + 1 : i < 4 ? rk : c->kind == K_SZARRAY ? (u32)i - 2 : rk * 2); m->params = perm((m->nparams + 1) * sizeof(void *));
                for (u32 k = 0; k < m->nparams; k++) m->params[k] = K.i4;
                if (i == 1) m->params[rk] = c->elem;
                m->ret = i == 0 ? c->elem : i == 2 ? cls_byref(c->elem) : K.void_; cls_layout(c->elem);
                m->argsize = 8 + 8 * (i == 1 ? rk : m->nparams) + (i == 1 ? (c->elem->vsize + 7) & ~7u : 0); m->rsize = i == 0 ? (c->elem->vsize + 7) & ~7u : i == 2 ? 8 : 0;
            }
            c->methods = v; c->nmethods = (u32)nm_;
        }
        __atomic_or_fetch(&c->lv_members, 1, __ATOMIC_RELEASE);
    }
    UNLOCK();
}
static bool sig_types(Image *im, const u8 *p, const GCtx *g, Class **ret, Class **par, u32 max, u32 *np, bool *vararg) {
    const u8 cc = *p++; if (cc & 0x10) sig_u(&p);
    const u32 n = sig_u(&p); if (n > max) return false;
    if (!(*ret = cls_sig(im, &p, g))) return false;
    *vararg = (cc & 0xf) == 5; u32 k = 0;
    for (u32 i = 0; i < n; i++) { if (*p == ET_SENTINEL) break; if (!(par[k++] = cls_sig(im, &p, g))) return false; }
    *np = k; return true;
}
void mth_sig(Method *m) {
    if (__atomic_load_n(&m->resolved, __ATOMIC_ACQUIRE)) return;
    LOCKED();
    if (!m->resolved) {
        const GCtx g = mth_ctx(m); const u8 *p = m->sig; const u8 cc = *p++; if (cc & 0x10) sig_u(&p);
        const u32 n = sig_u(&p); Class **par = perm((n + 1) * sizeof *par); u32 np = 0; bool va = false; Class *ret = NULL;
        if (!sig_types(m->im, m->sig, &g, &ret, par, n, &np, &va)) { clr_type_error("System", "TypeLoadException", "Bad signature of %s.%s.", m->cls->name, m->name); ret = ret ? ret : K.void_; for (u32 i = 0; i < n; i++) if (!par[i]) par[i] = K.object; np = n; }
        m->ret = ret; m->params = par; m->nparams = (u16)np; m->vararg = va;
        u32 a = m->hasthis ? 8 : 0;
        for (u32 i = 0; i < np; i++) { cls_layout(par[i]); a += (par[i]->vsize + 7) & ~7u; }
        if (va) a += 8; // vararg: tham số ẩn cuối cùng, xem va_pack trong clr_trans.c
        cls_layout(ret); m->argsize = a; m->rsize = (ret->vsize + 7) & ~7u;
        __atomic_store_n(&m->resolved, 1, __ATOMIC_RELEASE);
    }
    UNLOCK();
}
bool type_same(Class *a, Class *b) {
    if (a == b) return true;
    if (!a || !b || a->kind != b->kind) { // định nghĩa với thể hiện mở trên chính tham số của nó đã là một
        if (!(a && b && a->kind <= K_INST && b->kind <= K_INST && a->is_open && b->is_open)) return false;
    }
    if (!a->is_open || !b->is_open) return false;
    switch (a->kind) {
    case K_VAR: case K_MVAR: return a->gpar_index == b->gpar_index && (a->kind == K_MVAR || a->gpar_owner == b->gpar_owner);
    case K_MDARRAY: return a->rank == b->rank && type_same(a->elem, b->elem);
    case K_SZARRAY: case K_PTR: case K_BYREF: return type_same(a->elem, b->elem);
    case K_DEF: case K_INST:
        if ((a->gdef ? a->gdef : a) != (b->gdef ? b->gdef : b)) return false;
        for (u32 i = 0; i < a->ngargs; i++) if (!type_same(a->gargs[i], b->gargs[i])) return false;
        return true;
    }
    return false;
}
bool sig_same(Method *a, Method *b) {
    if (a->ngargs != b->ngargs || a->hasthis != b->hasthis) return false;
    mth_sig(a); mth_sig(b);
    if (a->nparams != b->nparams || !type_same(a->ret, b->ret)) return false;
    for (u32 i = 0; i < a->nparams; i++) if (!type_same(a->params[i], b->params[i])) return false;
    return true;
}
Method *mth_on(Class *inst, Method *def) { if (inst == def->cls) return def; cls_members(inst); return &inst->methods[def - def->cls->methods]; }
static Method **minst_hash; static u32 minst_cap, minst_n;
Method *mth_inst(Method *def, Class **args, u32 n) {
    if (def->gdef) def = def->gdef;
    if (n != def->ngargs) { clr_type_error("System", "InvalidOperationException", "Bad generic method instantiation of '%s'.", def->name); return NULL; }
    if (!memcmp(def->gargs, args, n * sizeof *args)) return def;
    for (u32 i = 0; i < n; i++) if (bad_garg(args[i])) { clr_type_error("System", "BadImageFormatException", "The generic method '%s' was used with an invalid instantiation.", def->name); return NULL; }
    const u32 h = args_hash(def, args, n);
    LOCKED();
    if (minst_n * 2 >= minst_cap) {
        const u32 nc = minst_cap ? minst_cap * 2 : 1024; Method **v = perm(nc * sizeof *v);
        for (u32 i = 0; i < minst_cap; i++) for (Method *m = minst_hash[i], *x; m; m = x) { x = m->next_hash; const u32 k = args_hash(m->gdef, m->gargs, m->ngargs) & (nc - 1); m->next_hash = v[k]; v[k] = m; }
        minst_hash = v; minst_cap = nc;
    }
    Method *m = minst_hash[h & (minst_cap - 1)];
    for (; m; m = m->next_hash) if (m->gdef == def && !memcmp(m->gargs, args, n * sizeof *args)) { UNLOCK(); return m; }
    m = perm(sizeof *m);
    m->flags = def->flags; m->iflags = def->iflags; m->slot = def->slot; m->cls = def->cls; m->name = def->name; m->im = def->im; m->row = def->row; m->sig = def->sig; m->hasthis = def->hasthis; m->thisadj = def->thisadj; m->is_icall = def->is_icall; m->is_pinvoke = def->is_pinvoke;
    m->gdef = def; m->ngargs = n; m->gargs = perm(n * sizeof *args); memcpy(m->gargs, args, n * sizeof *args); m->is_open = def->cls->is_open;
    for (u32 i = 0; i < n; i++) if (args[i]->is_open) m->is_open = true;
    m->next_hash = minst_hash[h & (minst_cap - 1)]; minst_hash[h & (minst_cap - 1)] = m; minst_n++;
    UNLOCK();
    return m;
}
static Method *mth_inflate(Method *m, const GCtx *g) { return m && m->cls->is_open ? mth_on(cls_inflate(m->cls, g), m) : m; }

// ---- giao diện và vtable ----
Class **cls_ditfs(Class *c, u32 *n) {
    if (!__atomic_load_n(&c->ditf_ok, __ATOMIC_ACQUIRE)) {
        LOCKED();
        if (!c->ditf_ok) {
            Class **v = NULL; u32 k = 0;
            if (c->kind == K_INST) { u32 dn; Class **d = cls_ditfs(c->gdef, &dn); const GCtx g = cls_ctx(c); v = perm((dn + 1) * sizeof *v); for (u32 i = 0; i < dn; i++) if ((v[k] = cls_inflate(d[i], &g))) k++; }
            else if (c->kind == K_DEF) {
                const u32 r = md_find(c->im, T_IFACEIMPL, 0, c->row); u32 cnt = 0; const GCtx g = cls_ctx(c);
                if (r) while (r + cnt <= c->im->t[T_IFACEIMPL].rows && md(c->im, T_IFACEIMPL, r + cnt, 0) == c->row) cnt++;
                v = perm((cnt + 1) * sizeof *v);
                for (u32 i = 0; i < cnt; i++) if ((v[k] = cls_token(c->im, tok_typedefref(md(c->im, T_IFACEIMPL, r + i, 1)), &g))) k++;
            }
            c->ditfs = v; c->nditf = k; __atomic_store_n(&c->ditf_ok, true, __ATOMIC_RELEASE);
        }
        UNLOCK();
    }
    *n = c->nditf; return c->ditfs;
}
typedef struct { Class **v; u32 n, cap; } CVec;
static bool cvec_add(CVec *s, Class *c) { for (u32 i = 0; i < s->n; i++) if (s->v[i] == c) return false; if (s->n == s->cap) { s->cap = s->cap * 2 + 8; s->v = realloc(s->v, s->cap * sizeof *s->v); } s->v[s->n++] = c; return true; }
static void collect_itf(CVec *s, Class *i) { if (!cvec_add(s, i)) return; u32 n; Class **d = cls_ditfs(i, &n); for (u32 k = 0; k < n; k++) collect_itf(s, d[k]); }
static Method *dim_find(Class *k, Class *it, Method *base, u32 *cnt);

// ---- custom modifier: hai chữ ký chỉ khác nhau ở modreq/modopt là hai chữ ký khác nhau ----
typedef struct ModCtx { Image *im; const struct ModCtx *up; u32 n; const u8 *arg[32]; } ModCtx; // đối số generic viết ở mệnh đề extends, vì chúng cũng mang modifier
typedef struct { u32 n; struct { Class *c; u32 at; } v[24]; } Mods; // at: tham số << 8 | số lớp con trỏ, mảng bọc ngoài << 1 | modreq
static void mods_type(Image *im, const u8 **p, const ModCtx *g, Mods *o, u32 at) {
    for (;;) {
        const u8 e = **p; if (e == ET_FNPTR) { sig_skip1(p); return; } ++*p;
        switch (e) {
        case ET_CMOD_REQD: case ET_CMOD_OPT: { const bool had = clr_pending_type_error(); Class *c = cls_token(im, tok_typedefref(sig_u(p)), NULL); if (!c && !had) clr_clear_type_error(); if (o->n < 24) { o->v[o->n].c = c; o->v[o->n++].at = at | (e == ET_CMOD_REQD); } continue; }
        case ET_PTR: case ET_BYREF: case ET_SZARRAY: at += 2; continue; case ET_PINNED: case ET_SENTINEL: continue;
        case ET_VALUETYPE: case ET_CLASS: case ET_MVAR: sig_u(p); return; case ET_INTERNAL: *p += 8; return;
        case ET_VAR: { const u32 i = sig_u(p); if (g && i < g->n) { const u8 *q = g->arg[i]; mods_type(g->im, &q, g->up, o, at); } return; }
        case ET_GENERICINST: { if (**p == ET_INTERNAL) *p += 9; else { ++*p; sig_u(p); } u32 n = sig_u(p); while (n--) mods_type(im, p, g, o, at); return; }
        case ET_ARRAY: { mods_type(im, p, g, o, at + 2); sig_u(p); for (int k = 0; k < 2; k++) { u32 z = sig_u(p); while (z--) sig_u(p); } return; }
        default: return;
        }
    }
}
static void mods_sig(Image *im, const u8 *p, const ModCtx *g, Mods *o) { const u8 cc = *p++; if (cc & 0x10) sig_u(&p); const u32 n = sig_u(&p); for (u32 i = 0; i <= n; i++) mods_type(im, &p, g, o, i << 8); }
static bool mods_eq(Image *ia, const u8 *a, const ModCtx *ga, Image *ib, const u8 *b, const ModCtx *gb) {
    Mods x, y; x.n = y.n = 0; mods_sig(ia, a, ga, &x); mods_sig(ib, b, gb, &y);
    if (x.n != y.n) return false; for (u32 i = 0; i < x.n; i++) if (x.v[i].c != y.v[i].c || x.v[i].at != y.v[i].at) return false; return true;
}
static bool mods_override(Class *c, Method *m, Class *q, Method *o) { // m của c có đúng modifier của o, phương thức của lớp cha q
    if (!m->sig || !o->sig) return true;
    ModCtx s[24]; u32 k = 0; const ModCtx *g = NULL;
    for (Class *x = c; x != q && x && k < 24; x = x->parent) {
        const ModCtx *up = g; g = NULL; if (!x->parent || x->parent->kind != K_INST || x->kind > K_INST) continue; const u32 tok = tok_typedefref(md(x->im, T_TYPEDEF, x->row, 3));
        if (tok >> 24 != T_TYPESPEC || (x->im->dyn && dyn_owns(x->im, tok))) continue;
        const u8 *p = md_blob(x->im, md(x->im, T_TYPESPEC, tok & 0xffffff, 0), NULL); if (*p++ != ET_GENERICINST || *p == ET_INTERNAL) continue; p++; sig_u(&p);
        ModCtx *n = &s[k++]; n->im = x->im; n->up = up; n->n = sig_u(&p); if (n->n > 32) continue; for (u32 i = 0; i < n->n; i++) { n->arg[i] = p; sig_skip1(&p); } g = n;
    }
    return mods_eq(m->im, m->sig, NULL, o->im, o->sig, g);
}
static Method *find_virtual(Class *c, Method *like, bool pub) {
    Method *loose = NULL; // đúng kiểu nhưng khác modifier: chỉ dùng khi không có bản khớp hẳn
    for (; c; c = c->parent) {
        cls_members(c);
        for (u32 i = 0; i < c->nmethods; i++) { Method *m = &c->methods[i]; if ((m->flags & M_VIRTUAL) && (!pub || (m->flags & 7) == 6) && !strcmp(m->name, like->name) && sig_same(m, like)) { if (!m->sig || !like->sig || mods_eq(m->im, m->sig, NULL, like->im, like->sig, NULL)) return m; if (!loose) loose = m; } }
    }
    return loose;
}
void cls_vtable(Class *c) {
    if (__atomic_load_n(&c->lv_vt, __ATOMIC_ACQUIRE) == 2) { if (unlikely(c->bad != NULL)) bad_class(c); return; }
    LOCKED();
    if (c->lv_vt) { UNLOCK(); return; }
    c->lv_vt = 1;
    if (c->kind == K_VAR || c->kind == K_MVAR || c->kind == K_PTR || c->kind == K_BYREF || c->kind == K_FNPTR) { if (K.object && c->parent) { cls_vtable(K.object); c->vt = K.object->vt; c->nvt = K.object->nvt; } goto done; }
    cls_members(c);
    if (c->is_iface) { // ô = thứ tự khai báo
        if (c->kind == K_INST) cls_vtable(c->gdef);
        u32 k = 0; for (u32 i = 0; i < c->nmethods; i++) if (c->methods[i].flags & M_VIRTUAL) c->methods[i].slot = (i32)k++;
        c->nvt = k;
        CVec s = { 0 }; u32 n; Class **d = cls_ditfs(c, &n); for (u32 i = 0; i < n; i++) collect_itf(&s, d[i]);
        c->itfs = perm((s.n + 1) * sizeof(void *)); if (s.n) memcpy(c->itfs, s.v, s.n * sizeof(void *)); c->nitf = s.n; free(s.v);
        goto done;
    }
    if (c->kind == K_INST) { // như định nghĩa, thay tham số
        Class *d = c->gdef; cls_vtable(d); if (c->parent) cls_vtable(c->parent);
        const GCtx g = cls_ctx(c);
        c->nvt = d->nvt; c->nitf = d->nitf; c->itf_off = d->itf_off; u32 total = d->nvt; for (u32 i = 0; i < d->nitf; i++) total += d->itfs[i]->nvt;
        c->vt = perm((total + 1) * sizeof(void *)); c->itfs = perm((d->nitf + 1) * sizeof(void *));
        for (u32 i = 0; i < c->nmethods; i++) c->methods[i].slot = d->methods[i].slot;
        for (u32 i = 0; i < d->nitf; i++) { c->itfs[i] = cls_inflate(d->itfs[i], &g); cls_vtable(c->itfs[i]); }
        for (u32 i = 0; i < total; i++) c->vt[i] = mth_inflate(d->vt[i], &g);
        if (d->bad) c->bad = d->bad;
        goto done;
    }
    {
        Class *p = c->parent; if (p) cls_vtable(p);
        u32 cap = (p ? p->nvt : 0) + c->nmethods + 1, n = p ? p->nvt : 0; Method **vt = calloc(cap, sizeof *vt);
        if (n) memcpy(vt, p->vt, n * sizeof *vt);
        for (u32 i = 0; i < c->nmethods; i++) {
            Method *m = &c->methods[i];
            if (!(m->flags & M_VIRTUAL)) continue;
            if (!(m->flags & M_NEWSLOT) && p) { // ghi đè: tìm từ dưới lên trong các lớp cha
                for (Class *q = p; q && m->slot < 0; q = q->parent) { cls_members(q); for (u32 k = 0; k < q->nmethods; k++) { Method *o = &q->methods[k];
                    if ((o->flags & M_VIRTUAL) && !strcmp(o->name, m->name) && ((o->flags & 7) != 1 || q->im == c->im) && sig_same(o, m) && mods_override(c, m, q, o)) { m->slot = o->slot; break; } } }
            }
            if (m->slot < 0) m->slot = (i32)n++;
            vt[m->slot] = m;
        }
        // MethodImpl trên phương thức của lớp cha
        u32 mi = c->im->t[T_METHODIMPL].rows ? md_find(c->im, T_METHODIMPL, 0, c->row) : 0, nmi = 0; const GCtx g = cls_ctx(c);
        if (mi) while (mi + nmi <= c->im->t[T_METHODIMPL].rows && md(c->im, T_METHODIMPL, mi + nmi, 0) == c->row) nmi++;
        struct { Method *decl, *body; } *impl = calloc(nmi + 1, sizeof *impl);
        for (u32 i = 0; i < nmi; i++) {
            const u32 b = md(c->im, T_METHODIMPL, mi + i, 1), d = md(c->im, T_METHODIMPL, mi + i, 2);
            impl[i].body = mth_token(c->im, (b & 1 ? T_MEMBERREF : T_METHOD) << 24 | b >> 1, &g, NULL); impl[i].decl = mth_token(c->im, (d & 1 ? T_MEMBERREF : T_METHOD) << 24 | d >> 1, &g, NULL);
            if (impl[i].decl && impl[i].body && !impl[i].decl->cls->is_iface && impl[i].decl->slot >= 0) vt[impl[i].decl->slot] = impl[i].body;
        }
        CVec s = { 0 }; const u32 np = p ? p->nitf : 0;
        for (u32 i = 0; i < np; i++) cvec_add(&s, p->itfs[i]);
        CVec mine = { 0 }; u32 dn; Class **di = cls_ditfs(c, &dn); for (u32 i = 0; i < dn; i++) collect_itf(&mine, di[i]);
        for (u32 i = 0; i < mine.n; i++) cvec_add(&s, mine.v[i]);
        c->nitf = s.n; c->itfs = perm((s.n + 1) * sizeof(void *)); c->itf_off = perm((s.n + 1) * 4); if (s.n) memcpy(c->itfs, s.v, s.n * sizeof(void *));
        u32 total = n; for (u32 i = 0; i < s.n; i++) { cls_vtable(s.v[i]); c->itf_off[i] = total; total += s.v[i]->nvt; }
        c->nvt = n; c->vt = perm((total + 1) * sizeof(void *)); memcpy(c->vt, vt, n * sizeof *vt); free(vt);
        // ghi đè của lớp cha áp cho cả ô kế thừa
        for (u32 i = 0; i < s.n; i++) {
            Class *it = s.v[i]; const bool declared = ({ bool y = false; for (u32 k = 0; k < mine.n; k++) if (mine.v[k] == it) y = true; y; });
            for (u32 k = 0; k < it->nmethods; k++) {
                Method *im = &it->methods[k], *got = NULL; if (im->slot < 0) continue;
                for (u32 q = 0; q < nmi; q++) if (impl[q].decl == im) got = impl[q].body;
                Method *up = NULL; for (u32 q = np; q-- > 0;) if (p->itfs[q] == it) { up = p->vt[p->itf_off[q] + (u32)im->slot]; break; } // tên trùng ở lớp cha chỉ tính tới lớp đang cài giao diện này
                if (!got && declared) { got = find_virtual(c, im, true); if (got && up && (got->cls == up->cls || !cls_is(got->cls, up->cls))) got = NULL; }
                if (!got && up) { got = up; if (got && got->slot >= 0 && !got->cls->is_iface && (u32)got->slot < n && cls_is(c, got->cls)) { Method *v2 = c->vt[got->slot]; if (v2) got = v2; } }
                c->vt[c->itf_off[i] + (u32)im->slot] = got; u32 cnt = 0; // thân mặc định trong giao diện, kể cả bản bị trừu tượng lại, thì không tính là thiếu
                if (!got && (im->flags & (M_ABSTRACT | M_FINAL)) == M_ABSTRACT && !c->lack && !dim_find(c, it, im, &cnt) && !cnt) c->lack = im;
            }
        }
        for (u32 i = 0; i < n && !c->lack; i++) if (c->vt[i] && (c->vt[i]->flags & M_ABSTRACT)) c->lack = c->vt[i];
        if (c->is_abstract || (c->flags & 0x1000) || c->is_dlg) c->lack = NULL; free(impl); free(s.v); free(mine.v);
    }
done:
    __atomic_store_n(&c->lv_vt, 2, __ATOMIC_RELEASE);
    UNLOCK();
}

// ---- luật truy cập ----
static bool friend_of(Image *im, Image *who) { // [assembly: InternalsVisibleTo("who")]
    static struct { Image *a, *b; bool ok; } memo[256]; const u32 h = (u32)(((u64)im >> 5 ^ (u64)who >> 9) & 255); LOCKED();
    if (memo[h].a == im && memo[h].b == who) { const bool ok = memo[h].ok; UNLOCK(); return ok; }
    bool ok = false; const u32 par = 1 << 5 | 14; u32 r = im->t[T_CUSTOMATTR].rows ? md_find(im, T_CUSTOMATTR, 0, par) : 0;
    for (; r && !ok && r <= im->t[T_CUSTOMATTR].rows && md(im, T_CUSTOMATTR, r, 0) == par; r++) {
        const char *ns, *n = mth_ctor_class(im, md(im, T_CUSTOMATTR, r, 1), &ns); if (strcmp(n, "InternalsVisibleToAttribute")) continue;
        u32 len; const u8 *p = md_blob(im, md(im, T_CUSTOMATTR, r, 2), &len); if (len < 4 || p[2] == 0xff) continue; p += 2; u32 k = sig_u(&p), e = 0; while (e < k && p[e] != ',') e++; while (e && p[e - 1] == ' ') e--;
        ok = strlen(who->name) == e && !strncasecmp((const char *)p, who->name, e);
    }
    memo[h].a = im; memo[h].b = who; memo[h].ok = ok; UNLOCK(); return ok;
}
static bool same_def(const Class *a, const Class *b) { return a->im == b->im && a->row == b->row; }
static bool same_asm(Class *from, Class *c) { return from->im == c->im || (from->im->dyn && c->im->dyn && from->im->asm_obj == c->im->asm_obj) || friend_of(c->im, from->im); }
static bool family(Class *from, Class *owner) {
    for (Class *k = from; k; k = k->nest) { for (Class *q = k; q; q = q->parent) if (same_def(q, owner)) return true; if (owner->is_iface) { cls_vtable(k); for (u32 i = 0; i < k->nitf; i++) if (same_def(k->itfs[i], owner)) return true; } }
    return false;
}
static bool acc_level(Class *from, Class *owner, u32 vis) { // 1 private, 2 fam và asm, 3 asm, 4 fam, 5 fam hoặc asm, 6 public
    switch (vis) {
    case 6: return true; case 5: return same_asm(from, owner) || family(from, owner); case 4: return family(from, owner); case 3: return same_asm(from, owner); case 2: return same_asm(from, owner) && family(from, owner);
    case 1: for (Class *k = from; k; k = k->nest) if (same_def(k, owner)) return true; return false;
    }
    return from->im == owner->im; // không có tên để gọi từ ngoài
}
bool acc_class(Class *from, Class *c) {
    while (c->kind >= K_SZARRAY && c->kind <= K_BYREF) c = c->elem;
    if (c->kind > K_INST) return true;
    static const u8 lv[8] = { 0, 0, 6, 1, 4, 3, 2, 5 }; const u32 v = c->flags & 7; // TypeAttributes: nested public, private, family, assembly, famandassem, famorassem
    if (!c->nest) return v == 1 || same_asm(from, c);
    return acc_level(from, c->nest, lv[v]) && acc_class(from, c->nest);
}
bool acc_member(Class *from, Class *owner, u32 vis) { return owner->kind > K_INST || (acc_level(from, owner, vis) && acc_class(from, owner)); }

// ---- quan hệ kiểu ----
static Class *arr_reduce(Class *e) { // kiểu ô mảng thu gọn: enum -> kiểu nền, không dấu -> có dấu
    if (e->is_enum) { cls_layout(e); e = e->elem; }
    switch (e->et) { case ET_U1: return K.i1; case ET_U2: return K.i2; case ET_U4: return K.i4; case ET_U: case ET_I: if (PTR32) return K.i4; return K.i8; case ET_U8: return K.i8; }
    return e;
}
static bool variant_ok(Class *to, Class *from) { // hai thể hiện của cùng giao diện hay delegate
    if (!to->gdef || to->gdef != from->gdef) return false;
    for (u32 i = 0; i < to->ngargs; i++) {
        Class *a = to->gargs[i], *b = from->gargs[i]; if (a == b) continue;
        const u32 v = to->gdef->gargs[i]->gpar_flags & 3;
        if (!v || a->st != S_REF || b->st != S_REF || a->is_vt || b->is_vt) return false;
        if (v == 1 ? !cls_assignable(a, b) : !cls_assignable(b, a)) return false;
    }
    return true;
}
static bool arr_itf(Class *d) { return d == K.ilist || d == K.icollection || d == K.ienumerable || d == K.rolist || d == K.rocollection; }
static bool var_ref(Class *c) { // tham số generic chắc chắn là kiểu tham chiếu: có ràng buộc class, hoặc ràng buộc bằng một lớp hay một tham số như vậy
    if (c->gpar_flags & 4) return true; if (c->gpar_flags & 8) return false; extern Class **gpar_constraints(Class *); Class **g = gpar_constraints(c);
    for (u32 i = 0; i < c->ngcons; i++) { Class *k = g[i]; if (k->kind == K_VAR || k->kind == K_MVAR ? k != c && var_ref(k) : !k->is_iface && k != K.object && k != K.valuetype && k != K.enum_) return true; } return false;
}
static bool elem_ok(Class *to, Class *from) { if (to != from && (from->kind == K_VAR || from->kind == K_MVAR) && !var_ref(from)) return false; return to == from || (from->st == S_REF && !from->is_vt ? to->st == S_REF && !to->is_vt && cls_assignable(to, from) : to->is_vt && arr_reduce(to) == arr_reduce(from)); }
bool cls_isinst_slow(Class *c, Class *to) {
    if (unlikely(c->proxy_of != NULL) && c->proxy_of->is_iface && (to == c->proxy_of || cls_isinst_slow(c->proxy_of, to))) return true;
    if (to->is_iface) {
        cls_vtable(c);
        for (u32 i = 0; i < c->nitf; i++) if (c->itfs[i] == to) return true;
        if (c->kind == K_SZARRAY) {
            if (to->gdef && arr_itf(to->gdef)) return elem_ok(to->gargs[0], c->elem);
            cls_vtable(K.array); for (u32 i = 0; i < K.array->nitf; i++) if (K.array->itfs[i] == to) return true;
        }
        if (to->gdef) { if (c->is_iface && variant_ok(to, c)) return true; for (u32 i = 0; i < c->nitf; i++) if (variant_ok(to, c->itfs[i])) return true; }
        return false;
    }
    if (to->kind == K_SZARRAY) return c->kind == K_SZARRAY && elem_ok(to->elem, c->elem);
    if (to->kind == K_MDARRAY) return c->kind == K_MDARRAY && c->rank == to->rank && elem_ok(to->elem, c->elem);
    if (to->is_dlg && to->gdef && c->is_dlg) return variant_ok(to, c);
    return false;
}
bool cls_assignable(Class *to, Class *from) {
    if (to == from) return true;
    if (from->kind == K_VAR || from->kind == K_MVAR) {
        if (to == K.object) return true;
        extern Class **gpar_constraints(Class *); Class **g = gpar_constraints(from);
        for (u32 i = 0; i < from->ngcons; i++) if (cls_assignable(to, g[i])) return true;
        return to == K.valuetype && (from->gpar_flags & 8);
    }
    if (from->is_iface) return to == K.object || cls_isinst_slow(from, to);
    if (from->kind == K_BYREF && to->kind == K_BYREF && from->elem->is_vt && to->elem->is_vt) { cls_layout(from->elem); cls_layout(to->elem); return arr_reduce(from->elem) == arr_reduce(to->elem); }
    if (from->kind == K_BYREF && to->kind == K_BYREF && !from->elem->is_vt && !to->elem->is_vt && from->elem->kind < K_VAR && to->elem->kind < K_VAR) return cls_assignable(to->elem, from->elem);
    if (from->kind == K_SZARRAY && to->is_gdef && to->is_iface && (from->elem == to->gargs[0] || from->elem == K.ilist->gargs[0]) && arr_itf(to)) return true;
    if (from->kind == K_PTR || from->kind == K_BYREF || to->kind == K_PTR || to->kind == K_BYREF || to->kind == K_VAR || to->kind == K_MVAR) return false;
    Class *n = cls_nullable_arg(to); if (n && n == from) return true;
    return cls_isinst(from, to);
}
Class *cls_nullable_arg(Class *c) { return c->kind == K_INST && c->gdef == K.nullable ? c->gargs[0] : NULL; }

static Method *arr_method(Class *arr, Method *decl) { // giao diện generic của mảng: Array.InternalArray__...<T>
    static const char *const pre[] = { "InternalArray__", "InternalArray__ICollection_", "InternalArray__IEnumerable_", "InternalArray__", "InternalArray__IReadOnlyCollection_" };
    Class *d = decl->cls->gdef; const int k = d == K.ilist ? 0 : d == K.icollection ? 1 : d == K.ienumerable ? 2 : d == K.rolist ? 3 : 4; char n[128]; (void)arr;
    Method *m = NULL; cls_members(K.array);
    snprintf(n, sizeof n, "%s%s", pre[k], decl->name);
    if (k == 3) snprintf(n, sizeof n, "InternalArray__IReadOnlyList_%s", decl->name);
    for (u32 i = 0; i < K.array->nmethods && !m; i++) if (!strcmp(K.array->methods[i].name, n)) m = &K.array->methods[i];
    if (!m) { snprintf(n, sizeof n, "InternalArray__%s", decl->name); for (u32 i = 0; i < K.array->nmethods && !m; i++) if (!strcmp(K.array->methods[i].name, n)) m = &K.array->methods[i]; }
    return m && m->ngargs ? mth_inst(m, decl->cls->gargs, 1) : m;
}
static Method *dim_find(Class *k, Class *it, Method *base, u32 *cnt) { // thân mặc định trong giao diện: lấy bản của giao diện cụ thể nhất. cnt: số bản thấy được
    Method *m[32]; Class *w[32]; u32 n = 0;
    for (u32 i = 0; i < k->nitf && n < 32; i++) {
        Class *j = k->itfs[i]; Method *b = NULL; if (!j->im) continue; cls_members(j);
        if (j == it && !(base->flags & M_ABSTRACT)) b = base;
        const u32 row = j->row; u32 mi = j->im->t[T_METHODIMPL].rows ? md_find(j->im, T_METHODIMPL, 0, row) : 0; const GCtx g = cls_ctx(j);
        for (; mi && mi <= j->im->t[T_METHODIMPL].rows && md(j->im, T_METHODIMPL, mi, 0) == row; mi++) {
            const u32 bt = md(j->im, T_METHODIMPL, mi, 1), dt = md(j->im, T_METHODIMPL, mi, 2); Method *d = mth_token(j->im, (dt & 1 ? T_MEMBERREF : T_METHOD) << 24 | dt >> 1, &g, NULL);
            if (d == base) b = mth_token(j->im, (bt & 1 ? T_MEMBERREF : T_METHOD) << 24 | bt >> 1, &g, NULL);
        }
        if (b) { m[n] = b; w[n++] = j; }
    }
    if (cnt) *cnt = n;
    for (u32 i = 0; i < n; i++) { bool best = true; for (u32 q = 0; q < n && best; q++) if (q != i && !cls_isinst(w[i], w[q])) best = false; if (best) return m[i]->flags & M_ABSTRACT ? NULL : m[i]; }
    return NULL;
}
Method *itf_find(Class *c, Method *decl) {
    Class *it = decl->cls; Method *base = decl->gdef ? decl->gdef : decl, *m = NULL;
    cls_vtable(c); cls_vtable(it); const u32 slot = (u32)base->slot; Class *k = c;
    if (c->kind == K_SZARRAY || c->kind == K_MDARRAY) { if (c->kind == K_SZARRAY && it->gdef && arr_itf(it->gdef)) return arr_method(c, decl); k = K.array; cls_vtable(k); }
    for (u32 i = k->nitf; i-- > 0;) if (k->itfs[i] == it) { m = k->vt[k->itf_off[i] + slot]; break; }
    u32 cnt = 0; if (!m) m = dim_find(k, it, base, &cnt); // lượt một: đúng giao diện này
    if (!m && !cnt && it->gdef) for (u32 i = 0; i < k->nitf && !m && !cnt; i++) if (k->itfs[i] != it && variant_ok(it, k->itfs[i])) { m = k->vt[k->itf_off[i] + slot]; if (!m) m = dim_find(k, k->itfs[i], &k->itfs[i]->methods[base - it->methods], &cnt); } // lượt hai: giao diện hiệp biến đầu tiên theo thứ tự khai báo
    if (m && decl->gdef) { const bool px = c->proxy_of && m->native && m->is_icall; m = mth_inst(px ? m->native : m, decl->gargs, decl->ngargs); if (px && m) m = px_method(m); } // proxy: khởi tạo phương thức gốc rồi mới bọc
    if (!m && c->proxy_of) return px_method(decl);
    if (!m && cls_is_com(c) && !decl->gdef) return com_method(decl);
    return m;
}
Method *vt_find(Class *c, Method *decl) {
    if (decl->cls->is_iface) return itf_find(c, decl);
    Method *b = decl->gdef ? decl->gdef : decl;
    if (!(b->flags & M_VIRTUAL)) return decl;
    cls_vtable(b->cls); cls_vtable(c);
    if (c->kind == K_SZARRAY || c->kind == K_MDARRAY) { cls_vtable(K.array); c = K.array; }
    if (b->slot < 0) return decl;
    Method *m = c->vt[b->slot];
    if (m && decl->gdef) { const bool px = c->proxy_of && m->native && m->is_icall; m = mth_inst(px ? m->native : m, decl->gargs, decl->ngargs); if (px && m) m = px_method(m); } // proxy: khởi tạo phương thức gốc rồi mới bọc
    return m;
}

// ---- tra theo tên, theo token ----
Method *cls_method(Class *c, const char *name, int np) { cls_members(c); for (u32 i = 0; i < c->nmethods; i++) { Method *m = &c->methods[i]; if (!strcmp(m->name, name)) { if (np < 0) return m; mth_sig(m); if (m->nparams == np) return m; } } return NULL; }
Method *cls_method_up(Class *c, const char *name, int np) { for (; c; c = c->parent) { Method *m = cls_method(c, name, np); if (m) return m; } return NULL; }
static u32 owner_row(Image *im, int col, u32 member) { // typedef chứa dòng phương thức hay trường
    u32 lo = 1, hi = im->t[T_TYPEDEF].rows + 1;
    while (hi - lo > 1) { const u32 mid = (lo + hi) / 2; if (md(im, T_TYPEDEF, mid, col) <= member) lo = mid; else hi = mid; }
    return lo;
}
static Class *memberref_parent(Image *im, u32 row, const GCtx *g) {
    static const u8 t[8] = { T_TYPEDEF, T_TYPEREF, T_MODULEREF, T_METHOD, T_TYPESPEC }; const u32 v = md(im, T_MEMBERREF, row, 0);
    if (t[v & 7] == T_METHOD) { const u32 o = owner_row(im, 5, v >> 3); return cls_typedef(im, o); }
    if (t[v & 7] == T_MODULEREF) return cls_typedef(im, 1);
    return cls_token(im, (u32)t[v & 7] << 24 | v >> 3, g);
}
static Class *own_inst(Class *c, const GCtx *g) { return c && c->is_gdef && g && g->nc == c->ngargs ? cls_inst(c, g->c, g->nc) : c; }
Method *mth_token(Image *im, u32 tok, const GCtx *g, Class **constr) {
    (void)constr; const u32 row = tok & 0xffffff; if (unlikely(im->dyn != NULL) && dyn_owns(im, tok)) return dyn_method(im, tok, g);
    switch (tok >> 24) {
    case T_METHOD: {
        if (row - 1 >= im->t[T_METHOD].rows) break;
        Class *c = own_inst(cls_typedef(im, owner_row(im, 5, row)), g); if (!c) return NULL;
        cls_members(c); return &c->methods[row - md(im, T_TYPEDEF, c->row, 5)];
    }
    case T_MEMBERREF: {
        Class *c = memberref_parent(im, row, g); if (!c) return NULL;
        const char *name = md_name(im, T_MEMBERREF, row, 1); const u8 *sig = md_blob(im, md(im, T_MEMBERREF, row, 2), NULL);
        const u8 *q = sig; const u8 cc = *q++; const u32 ng = cc & 0x10 ? sig_u(&q) : 0, np = sig_u(&q);
        Method *loose = NULL; // khớp kiểu nhưng khác modifier
        for (Class *k = c; k; k = k->parent) {
            cls_members(k);
            for (u32 i = 0; i < k->nmethods; i++) {
                Method *m = &k->methods[i];
                if (strcmp(m->name, name) || m->ngargs != ng) continue;
                if (m->wrap && m->wrap < 20) { if (m->nparams == np) return m; continue; }
                const u8 *mq = m->sig; const u8 mcc = *mq++; if (mcc & 0x10) sig_u(&mq); const u32 mnp = sig_u(&mq);
                if ((mcc & 0x20) != (cc & 0x20) || (mnp != np && (cc & 0xf) != 5)) continue;
                Class *par[64], *ret = NULL; u32 n = 0; bool va; const GCtx mg = { c->gargs, c->ngargs, m->gargs, m->ngargs };
                Class **pv = np > 64 ? malloc(np * sizeof *pv) : par; bool ok = sig_types(im, sig, &mg, &ret, pv, np, &n, &va); mth_sig(m);
                if (ok) { ok = n == m->nparams && type_same(ret, m->ret); for (u32 x = 0; ok && x < n; x++) ok = type_same(pv[x], m->params[x]); }
                if (pv != par) free(pv);
                if (ok && mods_eq(im, sig, NULL, m->im, m->sig, NULL)) return m;
                if (ok && !loose) loose = m;
            }
        }
        if (loose) return loose;
        if (c->is_iface) { cls_vtable(c); for (u32 i = 0; i < K.object->nmethods; i++) if (!strcmp(K.object->methods[i].name, name)) return &K.object->methods[i]; }
        if (!clr_pending_type_error()) { char b[512]; clr_type_error("System", "MissingMethodException", "Method not found: '%s.%s'.", cls_fullname(c, b, sizeof b, 0), name); }
        return NULL;
    }
    case T_METHODSPEC: {
        const u32 d = md(im, T_METHODSPEC, row, 0); Method *m = mth_token(im, (d & 1 ? T_MEMBERREF : T_METHOD) << 24 | d >> 1, g, NULL); if (!m) return NULL;
        const u8 *p = md_blob(im, md(im, T_METHODSPEC, row, 1), NULL); p++; const u32 n = sig_u(&p); Class *a[32]; if (n > 32) break;
        for (u32 i = 0; i < n; i++) if (!(a[i] = cls_sig(im, &p, g))) return NULL;
        return mth_inst(m, a, n);
    }
    }
    clr_type_error("System", "BadImageFormatException", "Bad method token 0x%08x.", tok);
    return NULL;
}
Field *fld_token(Image *im, u32 tok, const GCtx *g) {
    const u32 row = tok & 0xffffff; if (unlikely(im->dyn != NULL) && dyn_owns(im, tok)) return dyn_field(im, tok, g);
    if (tok >> 24 == T_FIELD && row - 1 < im->t[T_FIELD].rows) { Class *c = own_inst(cls_typedef(im, owner_row(im, 4, row)), g); if (!c) return NULL; cls_layout(c); return &c->fields[row - md(im, T_TYPEDEF, c->row, 4)]; }
    if (tok >> 24 == T_MEMBERREF) {
        Class *c = memberref_parent(im, row, g); if (!c) return NULL;
        const char *fname = md_name(im, T_MEMBERREF, row, 1); Field *f = cls_field(c, fname);
        if (f) { // tên trùng nhau, khác kiểu (hay gặp ở mã đã làm rối)
            Class *k = f->cls; bool dup = false; for (u32 i = 0; i < k->nfields; i++) if (&k->fields[i] != f && !strcmp(k->fields[i].name, fname)) dup = true;
            if (dup) { const u8 *p = md_blob(im, md(im, T_MEMBERREF, row, 2), NULL) + 1; const GCtx kg = cls_ctx(k); Class *ft = cls_sig(im, &p, &kg); for (u32 i = 0; ft && i < k->nfields; i++) if (!strcmp(k->fields[i].name, fname) && type_same(ft, k->fields[i].type)) return &k->fields[i]; }
            return f;
        }
        char b[512]; clr_type_error("System", "MissingFieldException", "Field not found: '%s.%s'.", cls_fullname(c, b, sizeof b, 0), md_name(im, T_MEMBERREF, row, 1)); return NULL;
    }
    clr_type_error("System", "BadImageFormatException", "Bad field token 0x%08x.", tok);
    return NULL;
}
const char *mth_ctor_class(Image *im, u32 coded, const char **ns) {
    const u32 row = coded >> 3; if (unlikely(im->dyn != NULL)) return dyn_attr_class(im, row, ns);
    if ((coded & 7) == 2) { const u32 o = owner_row(im, 5, row); *ns = md_name(im, T_TYPEDEF, o, 2); return md_name(im, T_TYPEDEF, o, 1); }
    if ((coded & 7) == 3) { const u32 p = md(im, T_MEMBERREF, row, 0);
        if ((p & 7) == 1) { *ns = md_name(im, T_TYPEREF, p >> 3, 2); return md_name(im, T_TYPEREF, p >> 3, 1); }
        if ((p & 7) == 0) { *ns = md_name(im, T_TYPEDEF, p >> 3, 2); return md_name(im, T_TYPEDEF, p >> 3, 1); } }
    *ns = ""; return "";
}
int cls_custom_attr(Image *im, u32 parent, const char *ns, const char *name) {
    u32 r = md_find(im, T_CUSTOMATTR, 0, parent); if (!r) return 0;
    for (; r <= im->t[T_CUSTOMATTR].rows && md(im, T_CUSTOMATTR, r, 0) == parent; r++) { const char *s, *n = mth_ctor_class(im, md(im, T_CUSTOMATTR, r, 1), &s); if (!strcmp(n, name) && !strcmp(s, ns)) return (int)r; }
    return 0;
}

// ---- tên ----
static size_t put(char *o, size_t cap, size_t at, const char *s) { const size_t n = strlen(s); if (at + n + 1 <= cap) memcpy(o + at, s, n + 1); else if (at < cap) { memcpy(o + at, s, cap - at - 1); o[cap - 1] = 0; } return at + n < cap ? at + n : cap - 1; }
static size_t put_esc(char *o, size_t cap, size_t at, const char *s) { if (!s[strcspn(s, ",+*&[]\\")]) return put(o, cap, at, s); for (char b[3]; *s; s++) { b[0] = '\\'; b[1] = *s; b[2] = 0; at = put(o, cap, at, strchr(",+*&[]\\", *s) ? b : b + 1); } return at; }
static size_t fullname(Class *c, char *o, size_t cap, size_t at, int style) {
    char b[1024];
    switch (c->kind) {
    case K_SZARRAY: at = fullname(c->elem, o, cap, at, style); return put(o, cap, at, "[]");
    case K_MDARRAY: at = fullname(c->elem, o, cap, at, style); at = put(o, cap, at, "["); for (int i = 1; i < c->rank; i++) at = put(o, cap, at, ","); if (c->rank == 1) at = put(o, cap, at, "*"); return put(o, cap, at, "]");
    case K_PTR: at = fullname(c->elem, o, cap, at, style); return put(o, cap, at, "*");
    case K_BYREF: at = fullname(c->elem, o, cap, at, style); return put(o, cap, at, "&");
    case K_VAR: case K_MVAR: case K_FNPTR: return put(o, cap, at, c->name);
    }
    const bool esc = style != 2 && style != 4; // tên có dấu lạ (C++/CLI, mã làm rối): thêm \\ như .NET
    if (c->nest) { at = fullname(c->nest, o, cap, at, esc ? 3 : 5); at = put(o, cap, at, style == 2 || style == 5 ? "." : "+"); }
    else if (*c->ns && style != 4) { at = (esc ? put_esc : put)(o, cap, at, c->ns); at = put(o, cap, at, "."); }
    at = (esc ? put_esc : put)(o, cap, at, c->name);
    if (c->ngargs && style < 3 && (c->kind == K_INST || style != 1)) {
        at = put(o, cap, at, "[");
        for (u32 i = 0; i < c->ngargs; i++) {
            if (i) at = put(o, cap, at, ",");
            if (style == 1) { at = put(o, cap, at, "["); at = fullname(c->gargs[i], o, cap, at, 1); at = put(o, cap, at, ", "); asm_fullname(c->gargs[i]->im, b, sizeof b); at = put(o, cap, at, b); at = put(o, cap, at, "]"); }
            else at = fullname(c->gargs[i], o, cap, at, style);
        }
        at = put(o, cap, at, "]");
    }
    return at;
}
char *cls_fullname(Class *c, char *o, size_t cap, int style) { o[0] = 0; fullname(c, o, cap, 0, style); return o; }
