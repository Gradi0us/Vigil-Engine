// P/Invoke, đổi dữ liệu giữa .NET và mã Windows, delegate thành con trỏ hàm, và InternalCall của Marshal.
//
// Heap không dời đối tượng, nên mảng và struct "thẳng" (blittable) đưa địa chỉ thật. Gọi ra bằng guest_call; quanh đó luồng ở trạng thái native.
#include "clr.h"
#include <strings.h>

extern u64 wow_call_words(Cpu *c, u32 fn, int n, const u32 *v, bool thisc, double *st0); extern u32 wow_library(const char *name, u32 *err), wow_proc(u32 module, const char *name, u32 ordinal), wow_stub_named(const char *dll, const char *name, u64 at64); // nt_wow.h
extern void cls_ready(Class *c);
enum { NT_BOOL = 2, NT_I1, NT_U1, NT_I2, NT_U2, NT_I4, NT_U4, NT_I8, NT_U8, NT_R4, NT_R8, NT_CURRENCY = 0xf, NT_BSTR = 0x13, NT_LPSTR, NT_LPWSTR, NT_LPTSTR, NT_BYVALTSTR, NT_IUNKNOWN = 0x19, NT_IDISPATCH, NT_STRUCT, NT_INTERFACE, NT_SAFEARRAY, NT_BYVALARRAY, NT_SYSINT, NT_SYSUINT,
       NT_VARBOOL = 0x25, NT_FUNC, NT_ASANY = 0x28, NT_LPARRAY = 0x2a, NT_LPSTRUCT, NT_CUSTOM, NT_ERROR, NT_UTF8 = 0x30 };
enum { MK_RAW, MK_F4, MK_F8, MK_BOOL4, MK_BOOL1, MK_VARBOOL, MK_CHAR1, MK_CHAR2, MK_STR, MK_BSTR, MK_SB, MK_ARR, MK_VT, MK_REF, MK_DLG, MK_HANDLE, MK_CLASS, MK_VOID, MK_INLSTR, MK_INLARR, MK_UNK, MK_NONE, MK_DATE, MK_CUSTOM, MK_NEST, MK_VARIANT, MK_SAFE, MK_CURR };
typedef struct { char *type, *cookie; Image *im; Object *inst; } Custom; // ICustomMarshaler
static __thread Image *kind_im;
#define WC(k) (u8)((k)->wide | (k)->com << 1) // bit 0: chữ 16 bit, bit 1: quy tắc mặc định của COM
typedef struct { u8 com; u8 k, wide, nt, ent, sizeidx, hasidx; u32 size, align, n; Class *c; u32 moff, noff; bool in, out; Custom *cm; } MKind; // wide: chữ 16 bit

u64 call_native(ClrThread *t, u64 fn, int n, const u64 *a, bool keep_err) {
    Cpu *c = t->cpu; gc_leave(t); const u64 v = guest_call(c, fn, n, a); if (keep_err) t->last_err = get_err(c); gc_enter(t); return v;
}
// ---- chương trình 32 bit: hàm Windows là mã x86 với khung 4 byte một ô ----
#define PSZ (PTR32 ? 4u : 8u)
static inline u64 pr(const void *n) { return PTR32 ? *(const ALIAS(u32) *)n : *(const ALIAS(u64) *)n; }     // đọc, ghi một con trỏ trong bộ nhớ của mã Windows
static inline void pw(void *n, u64 v) { if (PTR32) *(ALIAS(u32) *)n = (u32)v; else *(ALIAS(u64) *)n = v; }
static u64 call32(ClrThread *t, u64 fn, int n, const u32 *w, bool thisc, double *st0, bool keep_err) {
    Cpu *c = t->cpu; gc_leave(t); const u64 v = wow_call_words(c, (u32)fn, n, w, thisc, st0); if (keep_err) t->last_err = get_err(c); gc_enter(t); return v;
}
static u64 win32v(ClrThread *t, const char *dll, const char *fn, int n, const u32 *w) { // qua cửa 32 bit: dùng khi tham số có đối tượng COM hay struct theo bố cục 32 bit
    u32 err = 0; gc_leave(t); const u32 m = wow_library(dll, &err), at = m ? wow_proc(m, fn, 0) : 0; gc_enter(t); if (!at) clr_unsupported("API 32 bit %s!%s", dll, fn);
    return call32(t, at, n, w, false, NULL, true);
}
#define WIN32(dll, fn, ...) win32v(t, dll, #fn, (int)(sizeof((u32[]){ __VA_ARGS__ }) / 4), (u32[]){ __VA_ARGS__ })
static void var_clear(ClrThread *t, void *v) { if (PTR32) WIN32("oleaut32.dll", VariantClear, (u32)(u64)v); else WIN("oleaut32", VariantClear, (u64)v); }
u64 win(ClrThread *t, const char *dll, const char *fn, int n, const u64 *a) {
    static struct { const char *n; u64 at; } cache[256]; const u32 h = (u32)((u64)fn >> 2 ^ (u64)fn >> 10) & 255; u64 at = 0;
    if (__atomic_load_n(&cache[h].n, __ATOMIC_ACQUIRE) == fn) at = cache[h].at;
    if (!at) { at = api_address(dll, fn); if (!at) clr_unsupported("API %s!%s", dll, fn); if (!cache[h].n) { cache[h].at = at; __atomic_store_n(&cache[h].n, fn, __ATOMIC_RELEASE); } }
    set_err(t->cpu, 0); return call_native(t, at, n, a, true);
}

// ---- loại dữ liệu ----
static u32 field_marsh(Image *im, u32 coded, const u8 **p) { const u32 r = im->t[T_FIELDMARSHAL].rows ? md_find(im, T_FIELDMARSHAL, 0, coded) : 0; if (!r) return 0; u32 n; *p = md_blob(im, md(im, T_FIELDMARSHAL, r, 1), &n); return n; }
static MKind kind_of(Class *c, const u8 *ms, u32 mn, u8 wc, bool field) {
    const bool wide = wc & 1, com = wc >> 1 & 1; MKind k = { .c = c, .wide = wide, .com = com, .size = PSZ, .align = PSZ }; const u8 *e = ms + mn; k.nt = mn ? *ms++ : 0; cls_layout(c);
    if (k.nt == NT_LPSTR || k.nt == NT_UTF8 || k.nt == NT_BYVALTSTR) k.wide = k.nt == NT_BYVALTSTR ? wide : 0; else if (k.nt == NT_LPWSTR) k.wide = 1; else if (k.nt == NT_LPTSTR) k.wide = 1;
    if (k.nt == NT_CUSTOM) { // guid, tên kiểu native, tên lớp chuyển đổi, cookie
        char *v[4]; for (int i = 0; i < 4; i++) { const u32 n = ms < e ? sig_u(&ms) : 0; v[i] = perm(n + 1); memcpy(v[i], ms, n); ms += n; } k.k = c->kind == K_BYREF ? MK_REF : MK_CUSTOM; k.cm = perm(sizeof *k.cm); *k.cm = (Custom){ v[2], v[3], kind_im, NULL }; return k;
    }
#define SZ(s) (k.size = k.align = (s))
    if (c == K.string) { if (k.nt == NT_BYVALTSTR) { k.k = MK_INLSTR; k.n = ms < e ? sig_u(&ms) : 1; k.size = k.n * (k.wide ? 2 : 1); k.align = k.wide ? 2 : 1; } else k.k = k.nt == NT_BSTR || (com && !k.nt) ? MK_BSTR : MK_STR; return k; }
    if (c == K.stringbuilder) { k.k = MK_SB; return k; }
    if (c->kind == K_SZARRAY || (c->kind == K_MDARRAY && !field)) { // mảng nhiều chiều cũng nằm liền một khối
        if (field && k.nt == NT_BYVALARRAY) { k.k = MK_INLARR; k.n = ms < e ? sig_u(&ms) : 1; k.ent = ms < e ? *ms : 0; const u8 en = k.ent; MKind q = kind_of(c->elem, &en, en ? 1 : 0, wide, true); k.size = q.size * k.n; k.align = q.align; return k; }
        if (k.nt == NT_SAFEARRAY || (com && !k.nt)) { k.k = MK_SAFE; k.ent = k.nt && ms < e ? *ms : 0; return k; } k.k = MK_ARR; if (k.nt == NT_LPARRAY) { k.ent = ms < e ? *ms++ : 0; if (k.ent == 0x50) k.ent = 0; /* 0x50: không ghi */ if (ms < e) { k.sizeidx = (u8)sig_u(&ms); k.hasidx = 1; if (ms < e) k.n = sig_u(&ms); if (ms < e && !sig_u(&ms)) k.hasidx = 0; /* cờ 0: chỉ có SizeConst */ } } if (!k.ent && c->elem == K.object) k.ent = NT_STRUCT; return k; // object[]: mảng VARIANT
    }
    if (c->kind == K_MDARRAY && (k.nt == NT_SAFEARRAY || (com && !k.nt))) { k.k = MK_SAFE; k.ent = k.nt && ms < e ? *ms : 0; return k; } if (c == cls_get("System", "Array") && k.nt == NT_SAFEARRAY) { k.k = MK_SAFE; k.ent = ms < e ? *ms : 0; return k; }
    if (c->kind == K_BYREF) { k.k = MK_REF; if (k.nt == NT_SAFEARRAY) k.ent = ms < e ? *ms : 0; else if (k.nt == NT_LPARRAY) { k.ent = ms < e ? *ms++ : 0; if (k.ent == 0x50) k.ent = 0; if (ms < e) { k.sizeidx = (u8)sig_u(&ms); k.hasidx = 1; if (ms < e) k.n = sig_u(&ms); if (ms < e && !sig_u(&ms)) k.hasidx = 0; /* cờ 0: chỉ có SizeConst */ } } return k; }
    if (c->kind == K_PTR || c->kind == K_FNPTR) { k.k = MK_RAW; return k; }
    if (c->is_dlg || c == K.delegate || c == K.mdelegate) { k.k = MK_DLG; return k; }
    if (cls_is(c, K.safehandle) || cls_is(c, K.criticalhandle)) { k.k = MK_HANDLE; return k; }
    if (c == K.handleref) { k.k = MK_HANDLE; return k; }
    switch (c->is_enum ? c->elem->et : c->et) {
    case ET_VOID: k.k = MK_VOID; k.size = 0; return k;
    case ET_BOOLEAN: if (k.nt == NT_I1 || k.nt == NT_U1) { k.k = MK_BOOL1; SZ(1); } else if (k.nt == NT_VARBOOL || (com && !k.nt)) { k.k = MK_VARBOOL; SZ(2); } else { k.k = MK_BOOL4; SZ(4); } return k;
    case ET_CHAR: if (k.nt == NT_U2 || k.nt == NT_I2 || (k.wide && k.nt != NT_U1 && k.nt != NT_I1)) { k.k = MK_CHAR2; SZ(2); } else { k.k = MK_CHAR1; SZ(1); } return k;
    case ET_R4: k.k = MK_F4; SZ(4); return k; case ET_R8: k.k = MK_F8; SZ(8); return k;
    case ET_I1: case ET_U1: SZ(1); return k; case ET_I2: case ET_U2: SZ(2); return k; case ET_I4: case ET_U4: SZ(4); return k; case ET_I8: case ET_U8: SZ(8); return k; case ET_I: case ET_U: SZ(PSZ); return k;
    }
    if (c == K.datetime) { k.k = MK_DATE; SZ(8); return k; } if (c == K.decimal && k.nt == NT_CURRENCY) { k.k = MK_CURR; SZ(8); return k; }
    if (c->is_vt) { k.k = MK_VT; k.size = marsh_size(c, &k.align); return k; }
    if (c == K.object && k.nt == NT_ASANY) { k.k = MK_CLASS; return k; }
    if (c == K.object && (k.nt == NT_STRUCT || (!field && !k.nt))) { k.k = MK_VARIANT; k.size = PTR32 ? 16 : 24; k.align = 8; return k; }
    if (c->is_iface || c == K.object || k.nt == NT_IUNKNOWN || k.nt == NT_INTERFACE || k.nt == NT_IDISPATCH) { k.k = MK_UNK; return k; }
    if (field && k.nt != NT_LPSTRUCT && (c->flags & 0x18)) { k.k = MK_NEST; k.size = marsh_size(c, &k.align); return k; } // lớp có bố cục làm trường: nằm thẳng trong struct ngoài
    if (!field && !(c->flags & 0x18) && k.nt != NT_LPSTRUCT && c->kind <= K_INST) { k.k = MK_UNK; return k; } // lớp không khai bố cục: đưa ra như giao diện COM
    k.k = MK_CLASS; return k; // lớp có bố cục: con trỏ tới bản sao
#undef SZ
}
static Object *custom(ClrThread *t, Custom *m) {
    if (m->inst) return m->inst; Class *c = type_by_name(t, m->type, m->im, false, true); if (!c) { if (clr_pending_type_error()) clr_throw_type_error(t); clr_throw_new(t, "System", "TypeLoadException", "Could not load type '%s'.", m->type); } Method *g = cls_method_up(c, "GetInstance", 1); if (!g || !(g->flags & M_STATIC)) clr_throw_new(t, "System", "ApplicationException", "Custom marshaler '%s' does not implement a static GetInstance method that takes a single string parameter and returns an ICustomMarshaler.", m->type);
    String *s = str_utf8(t, m->cookie); Object *o = NULL; clr_invoke(t, g, (u64[]){ (u64)s }, &o); if (!o) clr_throw_new(t, "System", "ApplicationException", "A call to GetInstance() for custom marshaler '%s' returned null, which is not allowed.", m->type); LOCKED(); if (!m->inst) { gc_root(&m->inst); m->inst = o; } UNLOCK(); return m->inst;
}
static u64 custom_call(ClrThread *t, Custom *m, const char *fn, u64 arg) { Object *o = custom(t, m); static Class *ic; if (!ic) ic = cls_get("System.Runtime.InteropServices", "ICustomMarshaler"); Method *v = vt_find(o->cls, cls_method(ic, fn, 1)); u64 r = 0; clr_invoke(t, v, (u64[]){ (u64)o, arg }, &r); return r; }
static MKind ref_kind(const MKind *k) { const u8 b[2] = { k->nt, k->ent }; MKind e = kind_of(k->c->elem, b, !k->nt ? 0 : k->nt == NT_SAFEARRAY || (k->nt == NT_LPARRAY && k->ent) ? 2 : 1, WC(k), false); if (e.k == MK_ARR) { e.sizeidx = k->sizeidx; e.hasidx = k->hasidx; e.n = k->n; } return e; } // thứ mà tham số ref trỏ tới
typedef struct { u32 n, size, align; bool blit; MKind f[]; } Layout;
static Layout *layout(Class *c) {
    if (c->marsh) return c->marsh; LOCKED(); if (c->marsh) { UNLOCK(); return c->marsh; }
    cls_layout(c); u32 cnt = 0; for (Class *q = c; q && q != K.object && q != K.valuetype; q = q->parent) for (u32 i = 0; i < q->nfields; i++) if (!(q->fields[i].flags & F_STATIC)) cnt++;
    Layout *l = perm(sizeof *l + cnt * sizeof(MKind)); l->align = 1; l->blit = true; const bool wide = (c->flags & 0x30000) != 0, expl_ = (c->flags & 0x18) == 0x10; u32 pack = 0, fixed = 0, end = 0; const u32 cl = md_find(c->im, T_CLASSLAYOUT, 2, c->row); if (cl) { pack = md(c->im, T_CLASSLAYOUT, cl, 0); fixed = md(c->im, T_CLASSLAYOUT, cl, 1); }
    if (!pack) pack = 8;
    Class *chain[32]; int nc = 0; for (Class *q = c; q && q != K.object && q != K.valuetype && nc < 32; q = q->parent) chain[nc++] = q;
    while (nc--) { Class *q = chain[nc]; const u32 from = end; for (u32 i = 0; i < q->nfields; i++) { Field *f = &q->fields[i]; if (f->flags & F_STATIC) continue; const u8 *ms = NULL; const u32 mn = field_marsh(q->im, f->row << 1, &ms); kind_im = q->im; MKind k = kind_of(f->type, ms, mn, wide, true); k.moff = f->offset; const u32 al = k.align < pack ? k.align : pack;
        if (expl_) { const u32 r = md_find(q->im, T_FIELDLAYOUT, 1, f->row); k.noff = r ? md(q->im, T_FIELDLAYOUT, r, 0) : 0; } else k.noff = (end + al - 1) & ~(al - 1); if (k.noff + k.size > end) end = k.noff + k.size; if (al > l->align) l->align = al;
        if (!(k.k == MK_RAW || k.k == MK_F4 || k.k == MK_F8 || (k.k == MK_CHAR2) || (k.k == MK_VT && layout(f->type)->blit)) || k.moff != k.noff) l->blit = false; l->f[l->n++] = k; }
        if (nc && !expl_) { const u32 pc = md_find(q->im, T_CLASSLAYOUT, 2, q->row), ps = pc ? md(q->im, T_CLASSLAYOUT, pc, 1) : 0; if (ps && from + ps > end) end = from + ps; end = (end + l->align - 1) & ~(l->align - 1); } else if (!expl_ && fixed) fixed += from; } // lớp cha chiếm trọn cỡ của nó, kể cả StructLayout.Size
    if (fixed > end) end = fixed; if (!end) end = 1; l->size = expl_ && fixed ? fixed : (end + l->align - 1) & ~(l->align - 1); if (c->is_vt ? l->size != c->vsize : l->size > c->size - OBJ_HDR) l->blit = false; /* lớp có Size lớn hơn các trường: phải đưa bản sao */ c->native_size = l->size; c->native_align = l->align; c->marsh = l; UNLOCK(); return l;
}
u32 marsh_size(Class *c, u32 *al) {
    cls_layout(c); if (c->st != S_VT && c->is_vt) { const MKind k = kind_of(c, NULL, 0, false, true); if (al) *al = k.align; return k.size; }
    Layout *l = layout(c); if (al) *al = l->align; return l->size;
}

// ---- bộ nhớ và chữ ----
static u64 co_alloc(ClrThread *t, u64 n) { return WIN("ole32", CoTaskMemAlloc, n); }
static void co_free(ClrThread *t, u64 p) { if (p) WIN("ole32", CoTaskMemFree, p); }
static u64 str_native(ClrThread *t, String *s, bool wide) { // bản sao cấp bằng CoTaskMemAlloc
    if (!s) return 0;
    if (wide) { u16 *p = (u16 *)co_alloc(t, 2 * ((u64)s->len + 1)); memcpy(p, s->ch, 2 * (size_t)s->len); p[s->len] = 0; return (u64)p; }
    const size_t n = w2a(s->ch, s->len, NULL, 0); char *p = (char *)co_alloc(t, n + 1); w2a(s->ch, s->len, p, n + 1); p[n] = 0; return (u64)p;
}
static String *native_str(ClrThread *t, u64 p, bool wide) { if (!p) return NULL; return wide ? str_u16(t, (u16 *)p, (i32)wlen((u16 *)p)) : str_utf8(t, (char *)p); }
static void handle_get(Object *o, u64 *v) { *v = o ? FLD(o, fld_off(cls_is(o->cls, K.safehandle) ? K.safehandle : K.criticalhandle, "handle"), u64) : 0; if (PTR32) *v = (u64)(i64)(i32)*v; }

// ngày kiểu OLE (DATE, số thực tính từ 30-12-1899) và tiền (CY, số nguyên nhân 10000)
static u64 date_out(ClrThread *t, u64 v) { static Method *m; if (!m) m = cls_method(K.datetime, "TicksToOADate", 1); u64 r = 0; clr_invoke(t, m, (u64[]){ v & 0x3fffffffffffffffull }, &r); return r; }
static u64 date_in(ClrThread *t, u64 v) { static Method *m; if (!m) m = cls_method(K.datetime, "DoubleDateToTicks", 1); u64 r = 0; clr_invoke(t, m, (u64[]){ v }, &r); return r; }
static u64 curr_out(ClrThread *t, const void *v) { static Method *m; if (!m) m = cls_method(K.decimal, "ToOACurrency", 1); u64 a[2], r = 0; memcpy(a, v, 16); clr_invoke(t, m, a, &r); return r; }
static void curr_in(ClrThread *t, u64 v, void *o) { static Method *m; if (!m) m = cls_method(K.decimal, "FromOACurrency", 1); u64 r[2] = { 0 }; clr_invoke(t, m, (u64[]){ v }, r); memcpy(o, r, 16); }
// giá trị trong struct hay ô mảng: từ .NET sang mã Windows và ngược lại
static void one_out(ClrThread *t, const MKind *k, const u8 *m, u8 *n) {
    switch (k->k) {
    case MK_RAW: memcpy(n, m, k->size); break; case MK_F4: memcpy(n, m, 4); break; case MK_F8: memcpy(n, m, 8); break; case MK_BOOL4: *(i32 *)n = *m != 0; break; case MK_BOOL1: *n = *m != 0; break; case MK_VARBOOL: *(i16 *)n = *m ? -1 : 0; break; case MK_CHAR2: *(u16 *)n = *(u16 *)m; break; case MK_CHAR1: { const u16 c = *(u16 *)m; *n = c < 128 ? (u8)c : '?'; break; }
    case MK_STR: pw(n, str_native(t, *(String **)m, k->wide)); break; case MK_BSTR: { String *s = *(String **)m; pw(n, s ? WIN("oleaut32", SysAllocStringLen, (u64)s->ch, (u64)s->len) : 0); break; }
    case MK_INLSTR: { String *s = *(String **)m; memset(n, 0, k->size); if (!s) break; if (k->wide) { const u32 c = (u32)s->len < k->n - 1 ? (u32)s->len : k->n - 1; memcpy(n, s->ch, 2 * c); } else { char *q = str_c(s); strncpy((char *)n, q, k->n - 1); free(q); } break; }
    case MK_INLARR: { Array *a = *(Array **)m; memset(n, 0, k->size); if (!a) break; const MKind q = kind_of(a->o.cls->elem, &k->ent, k->ent ? 1 : 0, WC(k), true); for (u32 i = 0; i < k->n && i < (u32)a->len; i++) one_out(t, &q, a->data + (u64)i * a->o.cls->elem->vsize, n + i * q.size); break; }
    case MK_VT: marsh_to_native(t, k->c, m, n); break; case MK_DLG: pw(n, dlg_to_native(t, *(Object **)m)); break; case MK_HANDLE: { u64 h; if (k->c == K.handleref) h = *(u64 *)(m + cls_field(K.handleref, "_handle")->offset); else handle_get(*(Object **)m, &h); pw(n, h); break; }
    case MK_NEST: { Object *o = *(Object **)m; if (o) marsh_to_native(t, o->cls, (u8 *)(o + 1), n); else memset(n, 0, k->size); break; }
    case MK_CLASS: { Object *o = *(Object **)m; if (!o) { pw(n, 0); break; } u64 p = co_alloc(t, marsh_size(o->cls, NULL)); marsh_to_native(t, o->cls, (u8 *)(o + 1), (u8 *)p); pw(n, p); break; }
    case MK_UNK: pw(n, com_out(t, *(Object **)m, k->c, k->nt)); break; case MK_VARIANT: var_out(t, *(Object **)m, n); break; case MK_SAFE: pw(n, sa_from(t, *(Array **)m, k->ent)); break; case MK_DATE: *(u64 *)n = date_out(t, *(u64 *)m); break; case MK_CURR: *(u64 *)n = curr_out(t, m); break;
    default: clr_unsupported("trường kiểu %s trong struct đưa ra ngoài", k->c->name);
    }
}
static void one_in(ClrThread *t, const MKind *k, const u8 *n, u8 *m) {
    switch (k->k) {
    case MK_RAW: memcpy(m, n, k->size); break; case MK_F4: memcpy(m, n, 4); break; case MK_F8: memcpy(m, n, 8); break; case MK_BOOL4: *m = *(i32 *)n != 0; break; case MK_BOOL1: *m = *n != 0; break; case MK_VARBOOL: *m = *(i16 *)n != 0; break; case MK_CHAR2: *(u16 *)m = *(u16 *)n; break; case MK_CHAR1: *(u16 *)m = *n; break;
    case MK_STR: { String *s = native_str(t, pr(n), k->wide); *(String **)m = s; break; } case MK_BSTR: { const u64 p = pr(n); String *s = p ? str_u16(t, (u16 *)p, (i32)(*(u32 *)(p - 4) / 2)) : NULL; *(String **)m = s; break; }
    case MK_INLSTR: { String *s; if (k->wide) { u32 c = 0; while (c < k->n && ((u16 *)n)[c]) c++; s = str_u16(t, (u16 *)n, (i32)c); } else s = str_utf8n(t, (char *)n, (i64)strnlen((char *)n, k->n)); *(String **)m = s; break; }
    case MK_INLARR: { Array *volatile a = arr_new(t, k->c, k->n); *(Object **)m = (Object *)a; const MKind q = kind_of(a->o.cls->elem, &k->ent, k->ent ? 1 : 0, WC(k), true); for (u32 i = 0; i < k->n; i++) one_in(t, &q, n + i * q.size, a->data + (u64)i * a->o.cls->elem->vsize); break; }
    case MK_VT: marsh_from_native(t, k->c, n, m); break; case MK_DLG: { Object *o = pr(n) ? dlg_from_native(t, pr(n), k->c) : NULL; *(Object **)m = o; break; } case MK_HANDLE: break;
    case MK_NEST: { cls_ready(k->c); Object *o = obj_new(t, k->c); *(Object **)m = o; marsh_from_native(t, k->c, n, (u8 *)(o + 1)); break; }
    case MK_CLASS: { const u64 p = pr(n); if (!p) { *(Object **)m = NULL; break; } cls_ready(k->c); Object *volatile o = obj_new(t, k->c); *(Object **)m = o; marsh_from_native(t, k->c, (u8 *)p, (u8 *)(o + 1)); break; }
    case MK_UNK: { Object *o = com_in(t, pr(n)); *(Object **)m = o; break; } case MK_VARIANT: { Object *o = var_in(t, n); *(Object **)m = o; break; } case MK_SAFE: { Array *x = sa_to(t, pr(n), k->c, k->ent); *(Array **)m = x; break; } case MK_DATE: *(u64 *)m = date_in(t, *(u64 *)n); break; case MK_CURR: curr_in(t, *(u64 *)n, m); break;
    default: clr_unsupported("trường kiểu %s trong struct lấy vào", k->c->name);
    }
}
static void one_free(ClrThread *t, const MKind *k, u8 *n) { switch (k->k) { case MK_SAFE: sa_free(t, pr(n)); pw(n, 0); break; case MK_UNK: com_release(t, pr(n)); pw(n, 0); break; case MK_VARIANT: var_clear(t, n); break; case MK_STR: co_free(t, pr(n)); pw(n, 0); break; case MK_BSTR: if (pr(n)) WIN("oleaut32", SysFreeString, pr(n)); pw(n, 0); break; case MK_VT: case MK_NEST: marsh_free(t, k->c, n); break; case MK_CLASS: if (pr(n)) { marsh_free(t, k->c, (u8 *)pr(n)); co_free(t, pr(n)); } break; } }
void marsh_to_native(ClrThread *t, Class *c, const u8 *v, u8 *n) { if (c->is_vt && c->st != S_VT) { const MKind k = kind_of(c, NULL, 0, false, true); one_out(t, &k, v, n); return; } Layout *l = layout(c); if (l->blit) { memcpy(n, v, l->size); return; } memset(n, 0, l->size); for (u32 i = 0; i < l->n; i++) one_out(t, &l->f[i], v + l->f[i].moff, n + l->f[i].noff); }
void marsh_from_native(ClrThread *t, Class *c, const u8 *n, u8 *v) { if (c->is_vt && c->st != S_VT) { const MKind k = kind_of(c, NULL, 0, false, true); one_in(t, &k, n, v); return; } Layout *l = layout(c); if (l->blit) { memcpy(v, n, l->size); return; } for (u32 i = 0; i < l->n; i++) one_in(t, &l->f[i], n + l->f[i].noff, v + l->f[i].moff); }
void marsh_free(ClrThread *t, Class *c, u8 *n) { if (c->is_vt && c->st != S_VT) return; Layout *l = layout(c); if (l->blit) return; for (u32 i = 0; i < l->n; i++) one_free(t, &l->f[i], n + l->f[i].noff); }

// ---- gọi ra ----
enum { CC_STD, CC_CDECL, CC_THIS };
typedef struct { u64 fn; bool set_err, hresult, simple; u8 np, cc; u16 pop; MKind ret; MKind p[]; } Plan;
static bool blit_elem(const MKind *k) { return k->k == MK_RAW || k->k == MK_F4 || k->k == MK_F8 || k->k == MK_CHAR2 || (k->k == MK_VT && layout(k->c)->blit); }
static Method *sb_m(const char *n, int np, Class *p0) { cls_members(K.stringbuilder); for (u32 i = 0; i < K.stringbuilder->nmethods; i++) { Method *m = &K.stringbuilder->methods[i]; if (strcmp(m->name, n)) continue; mth_sig(m); if (m->nparams == np && (!np || m->params[0] == p0)) return m; } die("clr: StringBuilder.%s", n); }
static u32 words_of(const MKind *k) { return k->nt == NT_LPSTRUCT ? 1 : k->k == MK_VT || k->k == MK_VARIANT || k->k == MK_F8 || k->k == MK_DATE || k->k == MK_CURR || (k->k == MK_RAW && k->size == 8) ? (k->size + 3) / 4 : 1; } // số ô 4 byte trong khung của hàm 32 bit
static int reg_kind(const MKind *k) { return k->k == MK_F4 ? 1 : k->k == MK_F8 || k->k == MK_DATE ? 2 : 0; }
static u32 arg_slot(const MKind *k) { return k->k == MK_VT || k->k == MK_CURR || (k->k == MK_HANDLE && k->c == K.handleref) || k->k == MK_DATE ? (k->c->vsize + 7) & ~7u : 8; }
static void pinvoke_go(ClrThread *t, Method *m, Plan *pl, u8 *a, void *r, u64 self_, u64 fn) { // self_: con trỏ COM đứng trước mọi tham số
    u64 v[66]; Cpu *c = t->cpu; int n = 0; u64 rbuf[32]; u8 *rb = NULL; u32 w[256]; int nw = 0; double st0 = 0;
    if (pl->simple && !self_ && !PTR32) { // mọi tham số nằm gọn trong thanh ghi hay một ô
        for (int i = 0; i < pl->np; i++) { const MKind *k = &pl->p[i]; const u64 raw = ((u64 *)a)[i]; v[i] = k->k == MK_RAW && k->size < 8 ? (k->c->st == S_I4 ? (u64)(i64)(i32)raw : raw & 0xffffffff) : raw; if (i < 4 && k->k != MK_RAW) { c->x[i].q[0] = raw; c->x[i].q[1] = 0; if (k->k == MK_F4) c->x[i].q[0] &= 0xffffffff; } }
        n = pl->np;
        if (pl->set_err) set_err(c, 0);
        const u64 x = call_native(t, fn, n, v, pl->set_err); if (pl->set_err) t->pinv_err = t->last_err;
        switch (pl->ret.k) { case MK_VOID: break; case MK_F4: RET(float, c->x[0].f[0]); break; case MK_F8: RET(double, c->x[0].g[0]); break; case MK_BOOL4: RET(i32, (u32)x != 0); break; default: RET(u64, x); }
        return;
    }
    struct { u8 *buf; u64 h; } tmp[64]; memset(tmp, 0, sizeof *tmp * pl->np); Object *volatile addref[64]; int nadd = 0; u8 *q = a;
    const bool retptr = pl->ret.k == MK_VT && !(pl->ret.size == 1 || pl->ret.size == 2 || pl->ret.size == 4 || pl->ret.size == 8);
    if (self_) { v[n++] = self_; w[nw++] = (u32)self_; }
    if (retptr) { rb = pl->ret.size > sizeof rbuf || PTR32 ? calloc(1, pl->ret.size) : (u8 *)rbuf; if (!pl->hresult) { v[n++] = (u64)rb; w[nw++] = (u32)(u64)rb; } }
    for (int i = 0; i < pl->np; i++) {
        const MKind *k = &pl->p[i]; u64 x = 0; const u32 slot = arg_slot(k);
        switch (k->k) {
        case MK_RAW: x = *(u64 *)q; if (k->size < 8) x = k->c->st == S_I4 || k->c->st == S_I1 || k->c->st == S_I2 ? (u64)(i64)(i32)x : x & 0xffffffff; break;
        case MK_F4: x = *(u32 *)q; break; case MK_F8: x = *(u64 *)q; break; case MK_BOOL4: case MK_BOOL1: x = *(u8 *)q != 0; break; case MK_VARBOOL: x = *(u8 *)q ? 0xffff : 0; break; case MK_CHAR2: x = *(u16 *)q; break; case MK_CHAR1: x = *(u16 *)q < 128 ? *(u16 *)q : '?'; break;
        case MK_STR: { String *s = *(String **)q; if (!s) break; if (k->wide) x = (u64)s->ch; else { tmp[i].buf = (u8 *)str_c(s); x = (u64)tmp[i].buf; } break; }
        case MK_BSTR: { String *s = *(String **)q; if (s) x = tmp[i].h = WIN("oleaut32", SysAllocStringLen, (u64)s->ch, (u64)s->len); break; }
        case MK_SB: { Object *volatile sb = *(Object **)q; if (!sb) break; u64 cap = 0, s = 0; clr_invoke(t, sb_m("get_Capacity", 0, NULL), (u64[]){ (u64)sb }, &cap); clr_invoke(t, sb_m("ToString", 0, NULL), (u64[]){ (u64)sb }, &s); String *sv = (String *)s; const u32 cn = (u32)cap; tmp[i].buf = calloc(cn + 4, k->wide ? 2 : 3); tmp[i].h = cn; if (k->wide) memcpy(tmp[i].buf, sv->ch, 2 * (size_t)sv->len); else w2a(sv->ch, sv->len, (char *)tmp[i].buf, 3 * (size_t)cn + 3); x = (u64)tmp[i].buf; break; }
        case MK_ARR: { Array *ar = *(Array **)q; if (!ar) break; const MKind e = kind_of(ar->o.cls->elem, &k->ent, k->ent ? 1 : 0, WC(k), true); if (blit_elem(&e)) { x = (u64)ar->data; break; } if (e.k == MK_CHAR1) { tmp[i].buf = calloc((size_t)ar->len + 1, 1); for (i32 z = 0; z < ar->len; z++) one_out(t, &e, ar->data + 2 * z, tmp[i].buf + z); } else { tmp[i].buf = calloc((size_t)ar->len + 1, e.size); for (i32 z = 0; z < ar->len; z++) one_out(t, &e, ar->data + (u64)z * ar->o.cls->elem->vsize, tmp[i].buf + (u64)z * e.size); } x = (u64)tmp[i].buf; break; }
        case MK_VT: { const u32 s = k->size; tmp[i].buf = calloc(1, s + 16); marsh_to_native(t, k->c, q, tmp[i].buf); if (k->nt != NT_LPSTRUCT && (s == 1 || s == 2 || s == 4 || s == 8)) memcpy(&x, tmp[i].buf, s); else x = (u64)tmp[i].buf; break; }
        case MK_REF: { u8 *p = *(u8 **)q; if (!p) break;
            if (k->cm) { tmp[i].buf = calloc(1, 16); if (k->in && *(Object **)p) pw(tmp[i].buf, tmp[i].h = custom_call(t, k->cm, "MarshalManagedToNative", *(u64 *)p)); x = (u64)tmp[i].buf; break; }
            const MKind ek = ref_kind(k); if (blit_elem(&ek)) { x = (u64)p; break; }
            if (ek.k == MK_HANDLE) { tmp[i].buf = calloc(1, 8); { u64 h; handle_get(*(Object **)p, &h); pw(tmp[i].buf, h); } x = (u64)tmp[i].buf; break; } if (ek.k == MK_ARR) { // bản sao cấp bằng CoTaskMemAlloc, mã Windows được phép thay bằng khối khác
                tmp[i].buf = calloc(1, 16); x = (u64)tmp[i].buf; Array *volatile ar = *(Array **)p; if (!ar || !k->in) break; const MKind z = kind_of(ek.c->elem, &ek.ent, ek.ent ? 1 : 0, WC(k), true); u8 *b = (u8 *)co_alloc(t, (u64)ar->len * z.size + 1); memset(b, 0, (u64)ar->len * z.size); for (i32 w = 0; w < ar->len; w++) one_out(t, &z, ar->data + (u64)w * ek.c->elem->vsize, b + (u64)w * z.size); pw(tmp[i].buf, tmp[i].h = (u64)b); break; }
            tmp[i].buf = calloc(1, ek.size + 16); if (k->in) one_out(t, &ek, p, tmp[i].buf); tmp[i].h = pr(tmp[i].buf); x = (u64)tmp[i].buf; break; }
        case MK_DLG: x = dlg_to_native(t, *(Object **)q); break; case MK_DATE: x = date_out(t, *(u64 *)q); break; case MK_CURR: x = curr_out(t, q); break;
        case MK_CUSTOM: { Object *o = *(Object **)q; if (o) x = tmp[i].h = custom_call(t, k->cm, "MarshalManagedToNative", (u64)o); break; }
        case MK_HANDLE: if (k->c == K.handleref) { x = *(u64 *)(q + cls_field(K.handleref, "_handle")->offset); break; } { Object *o = *(Object **)q; if (!o) throw_argnull(t, "handle"); handle_get(o, &x); addref[nadd++] = o; if (cls_is(o->cls, K.safehandle)) { u8 ok = 0; clr_invoke(t, cls_method(K.safehandle, "DangerousAddRef", 1), (u64[]){ (u64)o, (u64)&ok }, NULL); } } break;
        case MK_CLASS: { Object *o = *(Object **)q; if (!o) break; if (k->nt == NT_ASANY) { if (o->cls == K.string) { String *s = (String *)o; if (k->wide) x = (u64)s->ch; else { tmp[i].h = 1; tmp[i].buf = (u8 *)str_c(s); x = (u64)tmp[i].buf; } break; } if (o->cls->kind == K_SZARRAY) { x = (u64)((Array *)o)->data; break; } if (o->cls == K.stringbuilder) clr_unsupported("StringBuilder với UnmanagedType.AsAny"); } Layout *l = layout(o->cls); if (l->blit && !o->cls->is_vt) { x = (u64)(o + 1); break; } tmp[i].buf = calloc(1, l->size + 16); marsh_to_native(t, o->cls, (u8 *)(o + 1), tmp[i].buf); x = (u64)tmp[i].buf; break; }
        case MK_SAFE: x = tmp[i].h = sa_from(t, *(Array **)q, k->ent); break;
        case MK_VARIANT: tmp[i].buf = calloc(1, 24); var_out(t, *(Object **)q, tmp[i].buf); x = (u64)tmp[i].buf; break;
        case MK_UNK: { Object *o = *(Object **)q; if (!o) break; if (k->nt == NT_ASANY || o->cls->is_vt || o->cls == K.string || o->cls->kind == K_SZARRAY) { x = o->cls == K.string ? (u64)((String *)o)->ch : o->cls->kind == K_SZARRAY ? (u64)((Array *)o)->data : (u64)(o + 1); break; } x = tmp[i].h = com_out(t, o, k->c, k->nt); break; }
        default: clr_unsupported("tham số %d kiểu %s của %s", i + 1, k->c->name, m->name);
        }
        const int rk = reg_kind(k); if (n < 4 && rk) { c->x[n].q[0] = x; c->x[n].q[1] = 0; } v[n++] = x; q += slot;
        if (PTR32) { // ô 4 byte; số 8 byte và struct truyền theo giá trị nằm thẳng trong khung
            const u32 by = 4 * words_of(k); if (nw + (int)(by / 4) > 250) clr_unsupported("tham số P/Invoke dài quá 1000 byte");
            const void *from = (k->k == MK_VT && k->nt != NT_LPSTRUCT) || k->k == MK_VARIANT ? (const void *)tmp[i].buf : (const void *)&x; memcpy(&w[nw], from, by); nw += (int)by / 4;
        }
    }
    u64 hrv_ = 0, hvar_[3] = { 0 }, *cell = PTR32 && pl->hresult ? calloc(4, 8) : NULL, *const hrp = cell ? cell : &hrv_, *const hvar = cell ? cell + 1 : hvar_; if (pl->hresult && pl->ret.k != MK_VOID) { v[n++] = pl->ret.k == MK_VARIANT ? (u64)hvar : retptr ? (u64)rb : (u64)hrp; w[nw++] = (u32)v[n - 1]; } // PreserveSig = false: kết quả là tham số ra cuối cùng
    if (pl->set_err) set_err(c, 0);
    const bool fr = !pl->hresult && reg_kind(&pl->ret); const u64 x = PTR32 ? call32(t, fn, nw, w, pl->cc == CC_THIS, fr ? &st0 : NULL, pl->set_err) : call_native(t, fn, n, v, pl->set_err); V128 fx = c->x[0]; if (PTR32 && fr) { if (pl->ret.k == MK_F4) fx.f[0] = (float)st0; else fx.g[0] = st0; } const u32 keep = t->last_err; if (pl->set_err) t->pinv_err = keep; q = a;
    for (int i = 0; i < pl->np; i++) {
        const MKind *k = &pl->p[i]; const u32 slot = arg_slot(k);
        switch (k->k) {
        case MK_SB: if (tmp[i].buf) { Object *volatile sb = *(Object **)q; String *volatile s; if (k->wide) { u32 z = 0; while (z < tmp[i].h + 1 && ((u16 *)tmp[i].buf)[z]) z++; s = str_u16(t, (u16 *)tmp[i].buf, (i32)z); } else s = str_utf8(t, (char *)tmp[i].buf); clr_invoke(t, sb_m("set_Length", 1, K.i4), (u64[]){ (u64)sb, 0 }, NULL); u64 d; clr_invoke(t, sb_m("Append", 1, K.string), (u64[]){ (u64)sb, (u64)s }, &d); } break;
        case MK_ARR: if (tmp[i].buf) { Array *ar = *(Array **)q; const MKind e = kind_of(ar->o.cls->elem, &k->ent, k->ent ? 1 : 0, WC(k), true); if (k->out || !k->in) for (i32 z = 0; z < ar->len; z++) one_in(t, &e, tmp[i].buf + (u64)z * e.size, ar->data + (u64)z * ar->o.cls->elem->vsize); for (i32 z = 0; z < ar->len; z++) one_free(t, &e, tmp[i].buf + (u64)z * e.size); } break;
        case MK_REF: if (tmp[i].buf && k->cm) { const u64 nv = pr(tmp[i].buf); if (k->out) { const u64 o = nv ? custom_call(t, k->cm, "MarshalNativeToManaged", nv) : 0; **(u64 **)q = o; } if (nv) custom_call(t, k->cm, "CleanUpNativeData", nv); break; } if (tmp[i].buf) { u8 *p = *(u8 **)q; const MKind ek = ref_kind(k); if (ek.k == MK_ARR) {
                const MKind z = kind_of(ek.c->elem, &ek.ent, ek.ent ? 1 : 0, WC(k), true); u8 *b = (u8 *)pr(tmp[i].buf); i64 cnt = b == (u8 *)tmp[i].h && b && !k->out ? (*(Array **)p)->len : ek.n; if (k->out) { if (ek.hasidx && ek.sizeidx < pl->np) { const u8 *s = a; for (int w = 0; w < ek.sizeidx; w++) { const MKind *y = &pl->p[w]; s += arg_slot(y); } cnt += pl->p[ek.sizeidx].k == MK_REF ? **(i32 *const *)s : *(const i32 *)s; } else if (!cnt) cnt = 1; // như .NET: không cho biết cỡ thì là một phần tử
                    Array *volatile na = b ? arr_new(t, ek.c, cnt) : NULL; if (b) for (i64 w = 0; w < cnt; w++) one_in(t, &z, b + (u64)w * z.size, na->data + (u64)w * ek.c->elem->vsize); *(Array **)p = na; }
                if (b) { for (i64 w = 0; w < cnt; w++) one_free(t, &z, b + (u64)w * z.size); co_free(t, (u64)b); } break; }
            if (ek.k == MK_HANDLE) { Class *hc = k->c->elem; cls_ready(hc); if (hc->ctor0 && k->out) { Object *volatile o = obj_new(t, hc); clr_invoke(t, hc->ctor0, (u64[]){ (u64)o }, NULL); FLD(o, fld_off(hc, "handle"), u64) = pr(tmp[i].buf); *(Object **)p = o; } break; } if (k->out) { one_in(t, &ek, tmp[i].buf, p); } if (ek.k == MK_STR || ek.k == MK_BSTR || ek.k == MK_VT || ek.k == MK_UNK || ek.k == MK_VARIANT || ek.k == MK_SAFE) one_free(t, &ek, tmp[i].buf); } break;
        case MK_CLASS: if (tmp[i].buf) { Object *o = *(Object **)q; if (o->cls == K.string) break; if (k->out || !k->in) marsh_from_native(t, o->cls, tmp[i].buf, (u8 *)(o + 1)); marsh_free(t, o->cls, tmp[i].buf); } break;
        case MK_SAFE: if (tmp[i].h) { if (k->out) sa_back(t, tmp[i].h, *(Array **)q, k->ent); sa_free(t, tmp[i].h); } break;
        case MK_UNK: com_release(t, tmp[i].h); break; case MK_VARIANT: var_clear(t, tmp[i].buf); break;
        case MK_CUSTOM: if (tmp[i].h) { if (k->out) custom_call(t, k->cm, "MarshalNativeToManaged", tmp[i].h); custom_call(t, k->cm, "CleanUpNativeData", tmp[i].h); } break;
        case MK_VT: marsh_free(t, k->c, tmp[i].buf); break; case MK_BSTR: if (tmp[i].h) WIN("oleaut32", SysFreeString, tmp[i].h); break;
        }
        free(tmp[i].buf); q += slot;
    }
    while (nadd) { Object *o = addref[--nadd]; if (cls_is(o->cls, K.safehandle)) clr_invoke(t, cls_method(K.safehandle, "DangerousRelease", 0), (u64[]){ (u64)o }, NULL); }
    u64 rv = PTR32 && pl->ret.size != 8 ? (u64)(i64)(i32)x : x; if (pl->hresult) { if ((i32)x < 0) { Object *e = NULL; clr_invoke(t, cls_method(cls_get("System.Runtime.InteropServices", "Marshal"), "GetExceptionForHR", 1), (u64[]){ (u32)x }, &e); if (e) { free(cell); clr_throw(t, e); } } rv = *hrp; fx.q[0] = rv; }
    const MKind *k = &pl->ret;
    switch (k->k) {
    case MK_CUSTOM: { u64 o = rv ? custom_call(t, k->cm, "MarshalNativeToManaged", rv) : 0; Object *volatile keep_ = (Object *)o; if (rv) custom_call(t, k->cm, "CleanUpNativeData", rv); RET(Object *, keep_); break; }
    case MK_DATE: RET(u64, date_in(t, pl->hresult ? rv : fx.q[0])); break; case MK_CURR: { u64 d[2]; curr_in(t, rv, d); memcpy(r, d, 16); break; }
    case MK_VOID: break; case MK_F4: RET(float, pl->hresult ? *(float *)&rv : fx.f[0]); break; case MK_F8: RET(double, pl->hresult ? *(double *)&rv : fx.g[0]); break; case MK_BOOL4: RET(i32, (u32)rv != 0); break; case MK_BOOL1: RET(i32, (u8)rv != 0); break; case MK_VARBOOL: RET(i32, (u16)rv != 0); break; case MK_CHAR1: RET(i32, (u8)rv); break;
    case MK_STR: { String *s = native_str(t, rv, k->wide); co_free(t, rv); RET(String *, s); break; } case MK_BSTR: { String *s = rv ? str_u16(t, (u16 *)rv, (i32)(*(u32 *)(rv - 4) / 2)) : NULL; if (rv) WIN("oleaut32", SysFreeString, rv); RET(String *, s); break; }
    case MK_HANDLE: { cls_ready(k->c); Object *volatile o = obj_new(t, k->c); if (!k->c->ctor0) clr_throw_new(t, "System", "MissingMethodException", "No parameterless constructor defined for this object."); clr_invoke(t, k->c->ctor0, (u64[]){ (u64)o }, NULL); FLD(o, fld_off(k->c, "handle"), u64) = rv; RET(Object *, o); break; }
    case MK_VT: { u8 *s = retptr ? rb : (u8 *)&rv; u64 big[64]; u8 *d = k->c->vsize > sizeof big ? malloc(k->c->vsize) : (u8 *)big; memset(d, 0, k->c->vsize); marsh_from_native(t, k->c, s, d); memcpy(r, d, k->c->vsize); if (d != (u8 *)big) free(d); if (rb && rb != (u8 *)rbuf) free(rb); break; }
    case MK_DLG: { Object *o = rv ? dlg_from_native(t, rv, k->c) : NULL; RET(Object *, o); break; }
    case MK_CLASS: { if (!rv) { RET(u64, 0); break; } cls_ready(k->c); Object *volatile o = obj_new(t, k->c); marsh_from_native(t, k->c, (u8 *)rv, (u8 *)(o + 1)); RET(Object *, o); break; }
    case MK_SAFE: { Array *volatile o = sa_to(t, rv, k->c, k->ent); sa_free(t, rv); RET(Array *, o); break; }
    case MK_UNK: { Object *volatile o = com_in(t, rv); com_release(t, rv); RET(Object *, o); break; } case MK_VARIANT: { u8 *vp = pl->hresult ? (u8 *)hvar : (u8 *)rv; Object *volatile o = var_in(t, vp); var_clear(t, vp); RET(Object *, o); break; }
    default: RET(u64, rv);
    }
    if (cell) free(cell); t->last_err = keep;
}
static void pinvoke_ic(ClrThread *t, u8 *a, void *r) { Method *m = t->fr->m; pinvoke_go(t, m, m->native, a, r, 0, ((Plan *)m->native)->fn); }
static bool ret_by_ptr(const Plan *pl) { return pl->ret.k == MK_VT && !pl->hresult && !(pl->ret.size == 1 || pl->ret.size == 2 || pl->ret.size == 4 || pl->ret.size == 8); }
static Plan *plan(Method *m, u64 fn, u8 wide, bool preserve, bool set, int cc) { // chữ ký đã có
    Plan *p = perm(sizeof *p + m->nparams * sizeof(MKind)); p->fn = fn; p->np = (u8)m->nparams; p->set_err = set; p->hresult = !preserve; if (m->nparams > 60) clr_unsupported("P/Invoke quá 60 tham số");
    kind_im = m->im; const u8 *ms = NULL; u32 mn = 0; const u32 f = m->row ? md(m->im, T_METHOD, m->row, 5) : 0, e = m->row ? md_list_end(m->im, T_METHOD, m->row, 5, T_PARAM) : 0; bool simple = preserve;
    for (u32 i = 0; i <= m->nparams; i++) {
        u32 fl = 0; mn = 0; for (u32 k = f; k < e; k++) if (md(m->im, T_PARAM, k, 1) == i) { fl = md(m->im, T_PARAM, k, 0); mn = field_marsh(m->im, k << 1 | 1, &ms); }
        Class *c = i ? m->params[i - 1] : m->ret; MKind k = kind_of(c, ms, mn, wide, false); k.in = (fl & 1) || !(fl & 2); k.out = (fl & 2) || (c->kind == K_BYREF && !(fl & 1)); if (c->kind == K_BYREF && (fl & 3) == 3) k.in = k.out = true;
        if (i) { p->p[i - 1] = k; if (!(k.k == MK_RAW || k.k == MK_F4 || k.k == MK_F8)) simple = false; } else { p->ret = k; if (!(k.k == MK_RAW || k.k == MK_F4 || k.k == MK_F8 || k.k == MK_VOID || k.k == MK_BOOL4)) simple = false; }
    }
    p->simple = simple; p->cc = (u8)cc; u32 w = (u32)ret_by_ptr(p) + (p->hresult && p->ret.k != MK_VOID); for (int i = 0; i < p->np; i++) w += words_of(&p->p[i]); p->pop = (u16)(cc == CC_CDECL ? 0 : 4 * w); return p;
}
static Module *load_dll(const char *name, u32 *err) { // chương trình 32 bit: DLL x86, chỉ base có nghĩa
    if (!PTR32) return module_load(name, err); const u32 b = wow_library(name, err); if (!b) return NULL; static __thread Module m; m.base = b; return &m;
}
static u64 find_proc(Module *m, const char *n) { if (PTR32) return wow_proc((u32)m->base, *n == '#' ? NULL : n, *n == '#' ? (u32)atoi(n + 1) : 0); if (*n == '#') return module_proc(m, NULL, (u32)atoi(n + 1)); return module_proc(m, n, 0); }
void pinvoke_prepare(ClrThread *t, Method *m) {
    if (m->native) return; Image *im = m->im; const u32 r = md_find(im, T_IMPLMAP, 1, m->row << 1 | 1); if (!r) { clr_type_error("System", "EntryPointNotFoundException", "Entry point was not found."); return; }
    const u32 fl = md(im, T_IMPLMAP, r, 0); const char *fn = md_name(im, T_IMPLMAP, r, 2), *dll = md_name(im, T_MODULEREF, md(im, T_IMPLMAP, r, 3), 0); const u32 cs = fl & 6; const bool wide = cs == 4 || cs == 6; u32 err = 0; if (!*fn) fn = m->name;
    if (clr_trace) fprintf(stderr, "vigil-clr: P/Invoke %s!%s\n", dll, fn);
    gc_leave(t); Module *mod = NULL; char alt[1100];
    if (!strpbrk(dll, "/\\") && !im->corlib && main_module) { char *s; snprintf(alt, sizeof alt, "%s", main_module->path); if ((s = strrchr(alt, '\\'))) { snprintf(s + 1, sizeof alt - (size_t)(s + 1 - alt), "%s%s", dll, strrchr(dll, '.') ? "" : ".dll"); char h[4096]; if (path_host(alt, h, sizeof h)) { FILE *f = fopen(h, "rb"); if (f) { fclose(f); mod = load_dll(alt, &err); } } } }
    if (!mod) mod = load_dll(dll, &err); if (!mod && !strrchr(dll, '.')) { snprintf(alt, sizeof alt, "%s.dll", dll); mod = load_dll(alt, &err); }
    static const char *const own[] = { "lib\\x86_64\\", "bin\\", "lib\\x86\\" }; // thư viện đi kèm Mono: MonoPosixHelper...
    for (int i = PTR32 ? 1 : 0; i < (PTR32 ? 3 : 2) && !mod && !strpbrk(dll, "/\\"); i++) { snprintf(alt, sizeof alt, "C:\\windows\\mono\\mono-2.0\\%s%s%s", own[i], dll, strrchr(dll, '.') ? "" : ".dll"); mod = load_dll(alt, &err); }
    u64 at = 0; if (mod) { char x[300]; if (fl & 1) at = find_proc(mod, fn); else if (wide) { snprintf(x, sizeof x, "%sW", fn); at = find_proc(mod, x); if (!at) at = find_proc(mod, fn); } else { at = find_proc(mod, fn); if (!at) { snprintf(x, sizeof x, "%sA", fn); at = find_proc(mod, x); } } }
    gc_enter(t);
    if (!mod) { clr_type_error("System", "DllNotFoundException", "Unable to load DLL '%s': The specified module could not be found. (Exception from HRESULT: 0x8007007E)", dll); return; }
    if (!at) { clr_type_error("System", "EntryPointNotFoundException", "Unable to find an entry point named '%s' in DLL '%s'.", fn, dll); return; }
    const u32 cc = fl & 0x700; if (PTR32 && cc == 0x500) clr_unsupported("P/Invoke kiểu fastcall: %s", fn);
    m->native = plan(m, at, wide, (m->iflags & 0x80) != 0, (fl & 0x40) != 0, cc == 0x200 ? CC_CDECL : cc == 0x400 ? CC_THIS : CC_STD); m->icall = pinvoke_ic;
}
Method *native_method(ClrThread *t, Method *sig, u64 fn); // con trỏ hàm Windows -> Method gọi được (calli, delegate)
Method *native_method(ClrThread *t, Method *sig, u64 fn) {
    (void)t; static struct NM { u64 fn; Method *sig, *m; struct NM *next; } *tab[256]; const u32 h = (u32)(fn >> 4) & 255; for (struct NM *n = __atomic_load_n(&tab[h], __ATOMIC_ACQUIRE); n; n = n->next) if (n->fn == fn && n->sig == sig) return n->m;
    LOCKED(); Method *m = perm(sizeof *m); *m = *sig; m->ins = NULL; m->hasthis = 0; m->thisadj = 0; m->gdef = NULL; m->flags = M_STATIC; m->iflags = 0; m->is_pinvoke = true; m->is_icall = false; m->wrap = 0; m->argsize = sig->argsize - (sig->hasthis ? 8 : 0); bool wide = false, set = false; int cc = CC_STD; if (!sig->cls->is_dlg && sig->sig) { const u8 k = *sig->sig & 15; cc = k == 1 || k == 5 ? CC_CDECL : k == 3 ? CC_THIS : CC_STD; if (PTR32 && k == 4) clr_unsupported("con trỏ hàm kiểu fastcall"); }
    if (sig->cls->is_dlg) { const int k = cls_custom_attr(sig->cls->im, sig->cls->row << 5 | 3, "System.Runtime.InteropServices", "UnmanagedFunctionPointerAttribute"); if (k) { u32 n; const u8 *p = md_blob(sig->cls->im, md(sig->cls->im, T_CUSTOMATTR, (u32)k, 2), &n); if (n >= 6) { cc = p[2] == 2 ? CC_CDECL : p[2] == 4 ? CC_THIS : CC_STD; } // CharSet, SetLastError có tên
        for (u32 i = 0; i + 8 < n; i++) if (p[i] == 7 && i + 12 <= n && !memcmp(p + i + 1, "CharSet", 7)) wide = p[i + 8] >= 3; else if (p[i] == 12 && i + 13 < n && !memcmp(p + i + 1, "SetLastError", 12)) set = p[i + 13]; } } // tên trường có độ dài đứng trước, để không lẫn với tên kiểu CharSet
    m->native = plan(m, fn, wide, true, set, cc); m->icall = pinvoke_ic; struct NM *n = perm(sizeof *n); n->fn = fn; n->sig = sig; n->m = m; n->next = tab[h]; __atomic_store_n(&tab[h], n, __ATOMIC_RELEASE); UNLOCK(); return m;
}

// ---- delegate thành con trỏ hàm: mẩu mã Windows nạp số hiệu vào r11 rồi nhảy vào cửa chung ----
typedef struct Thunk { u8 code[32]; ApiFn raw; int nraw; Method *com; u64 h; Class *c; Plan *pl; struct Thunk *next; Object *key; } Thunk;
static Thunk *th_tab[1024]; static u8 *th_mem, *th_end;
static u64 hr_of(ClrThread *t, Object *x) { (void)t; return cls_is(x->cls, K.exception) ? FLD(x, K.x_hr, u32) : 0x80131500u; }
static u8 *thunk_room(ClrThread *t); static void thunk_code(Thunk *k);
static u64 word_arg(const MKind *p, const u32 *w, int *i) { const u32 *at = w + *i; const u32 n = words_of(p); *i += (int)n; if ((p->k == MK_VT && p->nt != NT_LPSTRUCT) || p->k == MK_VARIANT) return (u64)at; if (n == 2) { u64 x; memcpy(&x, at, 8); return x; } return (u64)(i64)(i32)*at; }
static u64 enter_common(Cpu *c, Thunk *k, const u32 *wa) { // delegate, hoặc phương thức của giao diện COM do lớp .NET cài đặt (k->com). wa: khung tham số 32 bit, NULL ở chương trình 64 bit
    bool fresh = clr_self == NULL; ClrThread *t = clr_attach(c); if (!fresh) gc_enter(t); const int me = k->com != NULL; Object *volatile d = me ? ccw_object(wa ? wa[0] : arg(c, 0)) : gch_get(k->h); Plan *pl = k->pl; if (!d) { fprintf(stderr, "vigil-clr: gọi %s đã bị thu hồi\n", me ? "đối tượng COM" : "delegate"); process_exit(0xC0000005u); }
    Method *inv = me ? itf_find(d->cls, k->com) : k->c->invoke; u64 av[128]; u8 *q = (u8 *)av; *(u64 *)q = (u64)d + inv->thisadj; q += 8; mth_sig(inv);
    const bool retptr = pl->ret.k == MK_VT && !pl->hresult && !(pl->ret.size == 1 || pl->ret.size == 2 || pl->ret.size == 4 || pl->ret.size == 8); int n = me + retptr, wi = n; struct { u8 *nat; Object *box; } rf[64]; Array *volatile keep = arr_new(t, K.a_object, pl->np); u64 rp = wa ? wa[me] : arg(c, me);
    for (int i = 0; i < pl->np; i++, n++) {
        const MKind *p = &pl->p[i]; const u64 x = wa ? word_arg(p, wa, &wi) : n < 4 && reg_kind(p) ? c->x[n].q[0] : arg(c, n); rf[i].nat = NULL; u32 sz = 8; *(u64 *)q = 0;
        switch (p->k) {
        case MK_RAW: switch (p->c->st) { case S_I1: *(i32 *)q = (i8)x; break; case S_U1: *(i32 *)q = (u8)x; break; case S_I2: *(i32 *)q = (i16)x; break; case S_U2: *(i32 *)q = (u16)x; break; default: *(u64 *)q = x; } break;
        case MK_F4: *(u32 *)q = (u32)x; break; case MK_F8: *(u64 *)q = x; break; case MK_BOOL4: *(i32 *)q = (u32)x != 0; break; case MK_BOOL1: *(i32 *)q = (u8)x != 0; break; case MK_VARBOOL: *(i32 *)q = (u16)x != 0; break; case MK_CHAR2: *(i32 *)q = (u16)x; break; case MK_CHAR1: *(i32 *)q = (u8)x; break;
        case MK_VT: { sz = (p->c->vsize + 7) & ~7u; memset(q, 0, sz); marsh_from_native(t, p->c, !wa && p->nt != NT_LPSTRUCT && (p->size == 1 || p->size == 2 || p->size == 4 || p->size == 8) ? (const u8 *)&x : (const u8 *)x, q); break; }
        case MK_REF: { Class *e = p->c->elem; const MKind ek = ref_kind(p); if (!x || blit_elem(&ek)) { *(u64 *)q = x; break; } cls_ready(e); if (e->st == S_REF) { Array *b = arr_new(t, K.a_object, 1); ARR(keep, Object *)[i] = &b->o; if (p->in) one_in(t, &ek, (u8 *)x, b->data); *(u64 *)q = (u64)b->data; } else { Object *b = obj_new(t, e); ARR(keep, Object *)[i] = b; if (p->in) one_in(t, &ek, (u8 *)x, (u8 *)(b + 1)); *(u64 *)q = (u64)(b + 1); } rf[i].nat = (u8 *)x; break; }
        case MK_ARR: { // số phần tử: SizeConst cộng tham số SizeParamIndex
            if (!x) break; u32 cnt = p->n; if (p->hasidx && p->sizeidx < pl->np) { int at = me + retptr; if (wa) for (int j = 0; j < p->sizeidx; j++) at += (int)words_of(&pl->p[j]); const u64 sv = wa ? wa[at] : arg(c, (int)p->sizeidx + me + retptr); /* sau con trỏ this của COM và chỗ nhận struct */ cnt += pl->p[p->sizeidx].k == MK_REF ? sv ? *(u32 *)sv : 0 : (u32)sv; } if (!cnt) cnt = p->hasidx ? 0 : 1; Array *b = arr_new(t, p->c, cnt); ARR(keep, Object *)[i] = &b->o; *(u64 *)q = (u64)b; rf[i].nat = (u8 *)x; const MKind e = kind_of(p->c->elem, &p->ent, p->ent ? 1 : 0, WC(p), true); if (p->in || !p->out) for (u32 z = 0; z < cnt; z++) one_in(t, &e, (u8 *)x + (u64)z * e.size, b->data + (u64)z * p->c->elem->vsize); break;
        }
        case MK_VARIANT: { Object *o = var_in(t, (u8 *)x); ARR(keep, Object *)[i] = o; *(Object **)q = o; break; }
        case MK_CURR: sz = 16; curr_in(t, x, q); break; case MK_DATE: *(u64 *)q = date_in(t, x); break;
        case MK_SB: clr_unsupported("StringBuilder trong callback");
        default: { u64 raw = x, out = 0; MKind z = *p; if (z.k == MK_CLASS && x) { cls_ready(z.c); rf[i].nat = (u8 *)x; } if (z.k == MK_CLASS && x && !p->in) out = (u64)obj_new(t, z.c); else one_in(t, &z, (u8 *)&raw, (u8 *)&out); ARR(keep, u64)[i] = out; *(u64 *)q = out; }
        }
        q += sz;
    }
    u64 rbuf[64] = { 0 }; if (me) { Object *x = clr_invoke_catch(t, inv, av, rbuf); if (x) { const u64 hr = hr_of(t, x); if (clr_trace) fprintf(stderr, "vigil-clr: %s ném %s ra COM\n", inv->name, x->cls->name); gc_leave(t); return hr; } } else clr_invoke(t, inv, av, rbuf);
    for (int i = 0; i < pl->np; i++) if (rf[i].nat && pl->p[i].out) { const MKind *p = &pl->p[i]; if (p->k == MK_CLASS) { Object *b = ARR(keep, Object *)[i]; marsh_to_native(t, b->cls, (u8 *)(b + 1), rf[i].nat); continue; } if (p->k == MK_ARR) { Array *b = (Array *)ARR(keep, Object *)[i]; const MKind e = kind_of(p->c->elem, &p->ent, p->ent ? 1 : 0, WC(p), true); for (i32 z = 0; z < b->len; z++) one_out(t, &e, b->data + (u64)z * p->c->elem->vsize, rf[i].nat + (u64)z * e.size); continue; } const MKind ek = ref_kind(p); if (me && p->in && (ek.k == MK_BSTR || ek.k == MK_VARIANT || ek.k == MK_SAFE)) one_free(t, &ek, rf[i].nat); Object *b = ARR(keep, Object *)[i]; one_out(t, &ek, p->c->elem->st == S_REF ? ((Array *)b)->data : (u8 *)(b + 1), rf[i].nat); }
    u64 rv = rbuf[0]; const MKind *p = &pl->ret; V128 fx = { 0 }; if (pl->hresult) { if (p->k != MK_VOID) { u8 *o = (u8 *)(wa ? wa[wi] : arg(c, n)); if (o) one_out(t, p, (u8 *)rbuf, o); } gc_leave(t); return 0; }
    switch (p->k) { case MK_VOID: rv = 0; break; case MK_F4: fx.d[0] = (u32)rv; break; case MK_F8: fx.q[0] = rv; break; case MK_DATE: fx.q[0] = date_out(t, rv); break; case MK_BOOL4: case MK_BOOL1: rv = (u8)rv != 0; break; case MK_VARBOOL: rv = (u8)rv ? 0xffff : 0; break; case MK_VT: { u64 o = 0; if (retptr) { marsh_to_native(t, p->c, (u8 *)rbuf, (u8 *)rp); rv = rp; } else { marsh_to_native(t, p->c, (u8 *)rbuf, (u8 *)&o); rv = o; } break; } case MK_RAW: case MK_CHAR2: case MK_CHAR1: break; default: { u64 o = 0; one_out(t, p, (u8 *)rbuf, (u8 *)&o); rv = o; } }
    gc_leave(t); if (reg_kind(p)) c->x[0] = fx; return rv;
}
static u64 enter_kept(Cpu *c, Thunk *th, const u32 *wa) { // lời gọi lồng nhau ghi đè regs, host_sp của lần rời mã .NET bên ngoài: trả lại, không thì con trỏ mà bên ngoài chỉ giữ trong thanh ghi bị quét sót
    ClrThread *const t = clr_self; u64 keep[12]; void *sp = NULL; if (t) { memcpy(keep, t->regs, sizeof keep); sp = t->host_sp; }
    const u64 v = enter_common(c, th, wa);
    if (t && atomic_load(&t->native)) { memcpy(t->regs, keep, sizeof keep); atomic_signal_fence(memory_order_seq_cst); t->host_sp = sp; }
    return v;
}
static u64 enter_managed(Cpu *c) { return enter_kept(c, (Thunk *)c->r[R11], NULL); }
extern __thread bool wow_moved;
bool clr_door32(Cpu *c, u32 *a, u64 *out); // cửa chung của mẩu mã 32 bit: eax trỏ tới Thunk, mỗi hàm tự dọn khung theo quy ước gọi của nó
bool clr_door32(Cpu *c, u32 *a, u64 *out) {
    Thunk *k = (Thunk *)(u64)(u32)c->r[RAX]; const u32 sp = (u32)c->r[RSP], back = a[-1]; u64 v; u32 pop; int rk = 0; *out = 0;
    if (k->raw) { u64 was[3] = { c->r[RCX], c->r[RDX], c->r[R8] }; c->r[RCX] = a[0]; if (k->nraw > 1) c->r[RDX] = a[1]; if (k->nraw > 2) c->r[R8] = a[2]; v = k->raw(c); c->r[RCX] = was[0]; c->r[RDX] = was[1]; c->r[R8] = was[2]; pop = 4 * (u32)k->nraw; }
    else {
        const Plan *pl = k->pl; const u32 *w = a; u32 own[256]; pop = pl->pop + (k->com ? 4 : 0); if (pl->cc == CC_THIS) { own[0] = (u32)c->r[RCX]; memcpy(own + 1, a, pop > 4 ? pop - 4 : 0); w = own; pop -= pop ? 4 : 0; }
        v = enter_kept(c, k, w); if (!pl->hresult) rk = reg_kind(&pl->ret);
    }
    if (rk) { c->ftop = (c->ftop - 1) & 7; c->st[c->ftop] = rk == 1 ? (long double)c->x[0].f[0] : (long double)c->x[0].g[0]; c->ftag |= 1u << c->ftop; }
    c->r[RAX] = (u32)v; c->r[RDX] = v >> 32; c->r[RCX] = 0; c->r[RSP] = sp + 4 + pop; c->rip = back; wow_moved = true; return true;
}
u64 dlg_to_native(ClrThread *t, Object *d) {
    if (!d) return 0; Method *m = FLD(d, K.d_method, Method *); if (m && m->is_pinvoke && m->native && !FLD(d, K.d_list, Object *) && m->cls->is_dlg) return ((Plan *)m->native)->fn; // vốn đã là hàm Windows
    const u32 h = (u32)((u64)d >> 5) & 1023; for (Thunk *k = __atomic_load_n(&th_tab[h], __ATOMIC_ACQUIRE); k; k = k->next) if (k->key == d && gch_get(k->h) == d) return (u64)k->code;
    Class *c = d->cls; cls_members(c); mth_sig(c->invoke); if (clr_pending_type_error()) clr_throw_type_error(t); Method *nm = native_method(t, c->invoke, 1); // chỉ để lấy kế hoạch đổi kiểu
    const u64 gh = gch_new(d, 0); LOCKED(); Thunk *k = (Thunk *)thunk_room(t); k->raw = NULL; k->com = NULL; k->h = gh; k->c = c; k->pl = nm->native; k->key = d; thunk_code(k);
    k->next = th_tab[h]; __atomic_store_n(&th_tab[h], k, __ATOMIC_RELEASE); UNLOCK(); return (u64)k->code;
}
Object *dlg_from_native(ClrThread *t, u64 fn, Class *c) {
    if (!fn) return NULL; if (th_mem) for (int i = 0; i < 1024; i++) for (Thunk *k = th_tab[i]; k; k = k->next) if ((u64)k->code == fn) { Object *o = gch_get(k->h); if (o && cls_isinst(o->cls, c)) return o; }
    cls_members(c); cls_ready(c); if (!c->invoke) throw_arg(t, "Type must derive from Delegate."); mth_sig(c->invoke); return dlg_new(t, c, NULL, native_method(t, c->invoke, fn));
}

// ---- COM ----
// CCW: lớp .NET nhìn từ phía Windows. Mỗi giao diện một ô { bảng hàm, chủ }; bảng hàm chung cho mọi đối tượng cùng giao diện.
// RCW: đối tượng COM nhìn từ phía .NET là một __ComObject giữ IUnknown và các giao diện đã hỏi; gọi phương thức giao diện thì vào com_call.
typedef struct CcwItf { u64 *vt; struct Ccw *o; Class *itf; } CcwItf;
typedef struct Ccw { _Atomic i32 ref; u64 strong, weak; Object *key; struct Ccw *next; int n; CcwItf itf[24]; } Ccw;
typedef struct Rcw { u64 unk; int n; struct { Class *c; u64 p; } itf[16]; u64 weak; struct Rcw *next; i32 uses; } Rcw;
static Ccw *ccw_tab[1024]; static Rcw *rcw_tab[1024]; static u64 *vt_unk; static pthread_mutex_t com_m = PTHREAD_MUTEX_INITIALIZER;
static const u8 IID_UNK[16] = { 0, 0, 0, 0, 0, 0, 0, 0, 0xc0, 0, 0, 0, 0, 0, 0, 0x46 };
extern void cls_guid(Class *c, u8 out[16]);
static Class *com_class(void) { static Class *c; if (!c) c = cls_get("System", "__ComObject"); return c; }
bool cls_is_com(Class *c) { return cls_is(c, com_class()); }
static bool is_import(Class *c) { return (c->flags & 0x1000) != 0; }
static u64 vslot(u64 p, u64 i) { return pr((u8 *)pr((void *)p) + i * PSZ); } // hàm thứ i của đối tượng COM p
u64 vcall(ClrThread *t, u64 p, int slot, int n, const u64 *a) { u64 v[12] = { p }; for (int i = 0; i < n; i++) v[1 + i] = a[i]; if (PTR32) { u32 w[16]; for (int i = 0; i <= n; i++) w[i] = (u32)v[i]; return call32(t, vslot(p, slot), n + 1, w, false, NULL, false); } return call_native(t, vslot(p, slot), n + 1, v, false); }
static i32 com_query(ClrThread *t, u64 p, const u8 *iid, u64 *out) { // QueryInterface; chương trình 32 bit: iid và ô kết quả phải ở vùng thấp
    *out = 0; if (!PTR32) return (i32)vcall(t, p, 0, 2, (u64[]){ (u64)iid, (u64)out }); u8 *b = calloc(1, 32); memcpy(b, iid, 16); const i32 hr = (i32)vcall(t, p, 0, 2, (u64[]){ (u64)b, (u64)(b + 16) }); *out = pr(b + 16); free(b); return hr;
}
void com_release(ClrThread *t, u64 p) { if (p) vcall(t, p, 2, 0, NULL); }
static CcwItf *ccw_of(u64 p) { return p && vt_unk && vslot(p, 1) == pr((u8 *)vt_unk + PSZ) ? (CcwItf *)p : NULL; } // AddRef của mình: đây là CCW
Object *ccw_object(u64 p) { CcwItf *i = ccw_of(p); if (!i) return NULL; Object *o = i->o->strong ? gch_get(i->o->strong) : NULL; return o ? o : gch_get(i->o->weak); }
u32 itf_base(Class *c) { // số ô của giao diện gốc: IUnknown 3, IDispatch 7
    const int k = cls_custom_attr(c->im, c->row << 5 | 3, "System.Runtime.InteropServices", "InterfaceTypeAttribute"); u32 v = 0; if (k) { const u8 *p = md_blob(c->im, md(c->im, T_CUSTOMATTR, (u32)k, 2), NULL); v = p[2]; return v == 1 ? 3 : v == 3 ? 6 : 7; } return is_import(c) ? 7 : 7;
}
static u32 itf_slot(Class *c, Method *m) { u32 at = itf_base(c); for (u32 i = 0; i < c->nmethods; i++) { Method *q = &c->methods[i]; int gap; if (!strncmp(q->name, "_VtblGap", 8)) { const char *u = strchr(q->name + 8, '_'); at += u && (gap = atoi(u + 1)) > 0 ? (u32)gap : 1; continue; } if (q == m) return at; if (!(q->flags & M_STATIC)) at++; } die("clr: %s không thuộc giao diện %s", m->name, c->name); }
static u64 ccw_query(Cpu *c); static u64 ccw_addref(Cpu *c) { Ccw *w = ((CcwItf *)arg(c, 0))->o; const i32 n = atomic_fetch_add(&w->ref, 1) + 1; if (n == 1) { ClrThread *t = clr_attach(c); gc_enter(t); pthread_mutex_lock(&com_m); if (!w->strong) w->strong = gch_new(gch_get(w->weak), 2); pthread_mutex_unlock(&com_m); gc_leave(t); } return (u32)n; }
static u64 ccw_release(Cpu *c) { Ccw *w = ((CcwItf *)arg(c, 0))->o; const i32 n = atomic_fetch_sub(&w->ref, 1) - 1; if (n == 0) { pthread_mutex_lock(&com_m); if (atomic_load(&w->ref) == 0 && w->strong) { gch_free(w->strong); w->strong = 0; } pthread_mutex_unlock(&com_m); } return (u32)(n < 0 ? 0 : n); }
static u64 ccw_notimpl(Cpu *c) { (void)c; return 0x80004001; }
static u8 *thunk_room(ClrThread *t) { if (th_mem + sizeof(Thunk) > th_end) { th_mem = (u8 *)WIN("kernel32", VirtualAlloc, 0, 65536, 0x3000, 0x40); th_end = th_mem + 65536; } u8 *p = th_mem; th_mem += (sizeof(Thunk) + 15) & ~15ul; return p; }
static u64 thunk_door(void) { static u64 door; if (!door) door = native_stub("clr", "delegate", enter_managed); return door; }
static void thunk_code(Thunk *k) {
    if (PTR32) { static u32 d; if (!d) d = wow_stub_named("clr", "vigil_clr_delegate", 0); u8 *o = k->code; const u32 at = (u32)(u64)k; *o++ = 0xb8; memcpy(o, &at, 4); o += 4; *o++ = 0x68; memcpy(o, &d, 4); o += 4; *o = 0xc3; code_changed((u64)k->code, 32); return; } // mov eax, k; push cửa; ret
    const u64 door = thunk_door(); u8 *o = k->code; *o++ = 0x49; *o++ = 0xbb; memcpy(o, &k, 8); o += 8; *o++ = 0x48; *o++ = 0xb8; memcpy(o, &door, 8); o += 8; *o++ = 0xff; *o++ = 0xe0; code_changed((u64)k->code, 32); }
static u64 raw_door(ClrThread *t, const char *name, ApiFn fn, int n) { if (!PTR32) return native_stub("clr", name, fn); Thunk *k = (Thunk *)thunk_room(t); k->raw = fn; k->nraw = n; thunk_code(k); return (u64)k->code; }
static u64 *itf_table(ClrThread *t, Class *c) { // gọi khi đã khoá clr_lock
    if (!vt_unk) { /* ba ô chung của mọi giao diện */ u8 *v = perm(3 * 8); pw(v, raw_door(t, "QueryInterface", ccw_query, 3)); pw(v + PSZ, raw_door(t, "AddRef", ccw_addref, 1)); pw(v + 2 * PSZ, raw_door(t, "Release", ccw_release, 1)); vt_unk = (u64 *)v; }
    if (!c) return vt_unk; static struct { Class *c; u64 *vt; } *known_; static int n, cap; for (int i = 0; i < n; i++) if (known_[i].c == c) return known_[i].vt;
    cls_members(c); u32 at = itf_base(c); u64 *v = perm((at + c->nmethods * 2 + 200) * 8); memcpy(v, vt_unk, 3 * PSZ); static u64 nope; if (!nope) nope = raw_door(t, "không viết", ccw_notimpl, 1); if (PTR32 && at == 7) { static const u8 n[4] = { 2, 4, 6, 9 }; for (u32 i = 3; i < at; i++) pw((u8 *)v + i * PSZ, raw_door(t, "không viết", ccw_notimpl, n[i - 3])); } else for (u32 i = 3; i < at; i++) pw((u8 *)v + i * PSZ, nope); // GetTypeInfoCount, GetTypeInfo, GetIDsOfNames, Invoke if (at == 7) disp_table(v + 3); if (c == disp_class()) goto done; // giao diện IDispatch: bốn ô này là tất cả
    for (u32 i = 0; i < c->nmethods; i++) { Method *m = &c->methods[i]; if (m->flags & M_STATIC || !strncmp(m->name, "_VtblGap", 8)) continue; mth_sig(m); if (clr_pending_type_error()) return NULL; Thunk *k = (Thunk *)thunk_room(t); k->raw = NULL; k->com = m; k->c = c; k->pl = plan(m, 1, 3, (m->iflags & 0x80) != 0, false, CC_STD); thunk_code(k); pw((u8 *)v + itf_slot(c, m) * PSZ, (u64)k->code); }
done:
    if (n == cap) { cap = cap * 2 + 16; known_ = realloc(known_, (size_t)cap * sizeof *known_); } known_[n].c = c; known_[n++].vt = v; return v;
}
Class *def_itf(Class *c) { // giao diện mặc định của lớp: ComDefaultInterface, hoặc giao diện đầu tiên khi ClassInterface(None), không thì IDispatch; NULL: IUnknown
    if (c->kind != K_DEF || c->im->dyn) return NULL; int k = cls_custom_attr(c->im, c->row << 5 | 3, "System.Runtime.InteropServices", "ComDefaultInterfaceAttribute");
    if (k) { const u8 *p = md_blob(c->im, md(c->im, T_CUSTOMATTR, (u32)k, 2), NULL) + 2; const u32 n = sig_u(&p); char b[600]; snprintf(b, sizeof b, "%.*s", (int)n, p); Class *d = type_by_name(clr_self, b, c->im, false, true); if (d && d->is_iface) return d; }
    k = cls_custom_attr(c->im, c->row << 5 | 3, "System.Runtime.InteropServices", "ClassInterfaceAttribute"); if (k && md_blob(c->im, md(c->im, T_CUSTOMATTR, (u32)k, 2), NULL)[2] == 0) { u32 n; Class **d = cls_ditfs(c, &n); if (n) return d[0]; return NULL; } return cls_vis(c) ? disp_class() : NULL;
}
static u64 ccw_get(ClrThread *t, Object *o, Class *itf) { // con trỏ COM của giao diện itf (NULL: IUnknown), đã AddRef. IUnknown và IDispatch là một con trỏ khi đối tượng có IDispatch
    if (itf == disp_class()) itf = NULL;
    const u32 h = (u32)((u64)o >> 4 ^ (u64)o >> 14) & 1023; LOCKED(); Ccw *w = ccw_tab[h]; for (; w; w = w->next) if (w->key == o && gch_get(w->weak) == o) break;
    if (!w) { w = perm(sizeof *w); w->key = o; w->weak = gch_new(o, 1); w->itf[w->n++] = (CcwItf){ itf_table(t, disp_ok(o) ? disp_class() : NULL), w, NULL }; w->next = ccw_tab[h]; ccw_tab[h] = w; }
    CcwItf *i = NULL; for (int k = 0; k < w->n; k++) if (w->itf[k].itf == itf) i = &w->itf[k];
    if (!i) { if (w->n == 24) clr_unsupported("đối tượng .NET có hơn 23 giao diện COM"); u64 *v = itf_table(t, itf); if (!v) { UNLOCK(); clr_throw_type_error(t); } i = &w->itf[w->n]; *i = (CcwItf){ v, w, itf }; w->n++; }
    if (atomic_fetch_add(&w->ref, 1) == 0 && !w->strong) w->strong = gch_new(o, 2); UNLOCK(); return (u64)i;
}
static u64 ccw_query(Cpu *c) {
    CcwItf *me = (CcwItf *)arg(c, 0); const u8 *iid = (u8 *)arg(c, 1); u64 *out = (u64 *)arg(c, 2); if (!out) return 0x80004003; pw(out, 0); ClrThread *t = clr_attach(c); gc_enter(t); Object *volatile o = ccw_object((u64)me); u64 p = 0;
    static const u8 IID_DISP[16] = { 0, 4, 2, 0, 0, 0, 0, 0, 0xc0, 0, 0, 0, 0, 0, 0, 0x46 };
    if (!memcmp(iid, IID_UNK, 16)) p = ccw_get(t, o, NULL); else if (!memcmp(iid, IID_DISP, 16)) { if (disp_ok(o)) p = ccw_get(t, o, disp_class()); } else { cls_vtable(o->cls); for (u32 i = 0; i < o->cls->nitf && !p; i++) { Class *q = o->cls->itfs[i]; u8 g[16]; if (q->gdef || q->is_open) continue; if (!cls_custom_attr(q->im, q->row << 5 | 3, "System.Runtime.InteropServices", "GuidAttribute")) continue; cls_guid(q, g); if (!memcmp(g, iid, 16)) p = ccw_get(t, o, q); } }
    if (clr_trace) fprintf(stderr, "vigil-clr: QueryInterface %08x lên %s: %s\n", *(const u32 *)iid, o->cls->name, p ? "có" : "không"); gc_leave(t); pw(out, p); return p ? 0 : 0x80004002;
}
// phía .NET
static u32 off_unk, off_tab; static Rcw *rcw(Object *o) { if (!off_unk) { off_unk = fld_off(com_class(), "iunknown"); off_tab = fld_off(com_class(), "hash_table"); } return FLD(o, off_tab, Rcw *); }
static Object *rcw_bind(ClrThread *t, Object *volatile o, u64 unk) { (void)t; (void)rcw(o); Rcw *w = calloc(1, sizeof *w); w->unk = unk; w->uses = 1; w->weak = gch_new(o, 0); FLD(o, off_unk, u64) = unk; FLD(o, off_tab, Rcw *) = w; const u32 h = (u32)(unk >> 4 ^ unk >> 14) & 1023; pthread_mutex_lock(&com_m); w->next = rcw_tab[h]; rcw_tab[h] = w; pthread_mutex_unlock(&com_m); return o; } // nhận quyền giữ unk
Object *com_in(ClrThread *t, u64 p) { // không nhận quyền giữ p
    if (!p) return NULL; Object *mine = ccw_object(p); if (mine) return mine; u64 unk = 0; if (com_query(t, p, IID_UNK, &unk) < 0 || !unk) return NULL;
    const u32 h = (u32)(unk >> 4 ^ unk >> 14) & 1023; Object *o = NULL; pthread_mutex_lock(&com_m); for (Rcw *w = rcw_tab[h]; w; w = w->next) if (w->unk == unk && (o = gch_get(w->weak))) { w->uses++; break; } pthread_mutex_unlock(&com_m); if (o) { com_release(t, unk); return o; }
    Class *c = com_class(); cls_ready(c); return rcw_bind(t, obj_new(t, c), unk);
}
static void rcw_drop(ClrThread *t, Object *o) { Rcw *w = rcw(o); if (!w) return; FLD(o, off_tab, Rcw *) = NULL; FLD(o, off_unk, u64) = 0; pthread_mutex_lock(&com_m); Rcw **q = &rcw_tab[(u32)(w->unk >> 4 ^ w->unk >> 14) & 1023]; while (*q && *q != w) q = &(*q)->next; if (*q) *q = w->next; pthread_mutex_unlock(&com_m); for (int i = 0; i < w->n; i++) com_release(t, w->itf[i].p); com_release(t, w->unk); gch_free(w->weak); free(w); }
u64 rcw_itf(ClrThread *t, Object *o, Class *itf) { // không AddRef thêm; 0 nếu đối tượng không có giao diện
    Rcw *w = rcw(o); if (!w) clr_throw_new(t, "System.Runtime.InteropServices", "InvalidComObjectException", "COM object that has been separated from its underlying RCW cannot be used."); if (!itf) return w->unk; for (int i = 0; i < w->n; i++) if (w->itf[i].c == itf) return w->itf[i].p;
    u8 g[16]; cls_guid(itf, g); u64 p = 0; if (com_query(t, w->unk, g, &p) < 0 || !p) return 0; pthread_mutex_lock(&com_m); if (w->n < 16) { w->itf[w->n].p = p; w->itf[w->n].c = itf; __atomic_thread_fence(__ATOMIC_RELEASE); w->n++; } pthread_mutex_unlock(&com_m); return p;
}
bool com_has(ClrThread *t, Object *o, Class *itf) { return itf->is_iface && itf->kind == K_DEF && rcw_itf(t, o, itf) != 0; }
u64 com_out(ClrThread *t, Object *o, Class *itf, u8 nt) { // đã AddRef
    if (!o) return 0; if (nt == NT_IDISPATCH) { itf = disp_class(); if (!cls_is_com(o->cls) && !disp_ok(o)) no_disp(t); } if (!itf->is_iface || itf->kind != K_DEF) itf = itf != K.object && nt != NT_IUNKNOWN && !cls_is_com(o->cls) ? def_itf(o->cls) : NULL; /* kiểu lớp: giao diện mặc định của lớp là IDispatch, không phải chính IUnknown */ if (cls_is_com(o->cls)) { const u64 p = rcw_itf(t, o, itf); if (!p) throw_cast(t, o->cls, itf); vcall(t, p, 1, 0, NULL); return p; } return ccw_get(t, o, itf);
}
static void com_call_on(ClrThread *t, Method *m, u8 *a, void *r) { Object *volatile o = *(Object **)a; if (!o) throw_nre(t); const u64 p = rcw_itf(t, o, m->cls); if (!p) throw_cast(t, o->cls, m->cls); Plan *pl = m->native; pinvoke_go(t, m, pl, a + 8, r, p, vslot(p, pl->fn)); __asm__ volatile("" : : "r"(o)); }
static void com_call(ClrThread *t, u8 *a, void *r) { com_call_on(t, t->fr->m, a, r); }
void com_cls_call(ClrThread *t, u8 *a, void *r) { // phương thức khai trên chính lớp [ComImport]: gọi qua giao diện mà nó cài
    Method *m = t->fr->m, *d = __atomic_load_n((Method **)&m->native, __ATOMIC_ACQUIRE); if (!d) { Class *c = m->cls; cls_vtable(c); for (u32 i = 0; i < c->nitf && !d; i++) { Class *q = c->itfs[i]; cls_members(q); for (u32 k = 0; k < q->nmethods && !d; k++) if (!strcmp(q->methods[k].name, m->name) && sig_same(&q->methods[k], m)) d = &q->methods[k]; } if (!d) clr_throw_new(t, "System", "InvalidOperationException", "Method '%s.%s' of a ComImport class has no corresponding interface method.", c->name, m->name); d = com_method(d); __atomic_store_n(&m->native, (void *)d, __ATOMIC_RELEASE); }
    com_call_on(t, d, a, r);
}
Method *com_method(Method *decl) { // phương thức giao diện gọi trên đối tượng COM
    Method *m = __atomic_load_n((Method **)&decl->native, __ATOMIC_ACQUIRE); if (m) return m; LOCKED(); if (!(m = decl->native)) { mth_sig(decl); cls_members(decl->cls); m = perm(sizeof *m); *m = *decl; m->ins = NULL; m->flags &= (u16)~(M_ABSTRACT | M_VIRTUAL); m->iflags |= MI_ICALL; m->is_icall = true; m->icall = com_call; m->slot = -1; m->native = plan(decl, itf_slot(decl->cls, decl), 3, (decl->iflags & 0x80) != 0, false, CC_STD); __atomic_store_n(&decl->native, (void *)m, __ATOMIC_RELEASE); } UNLOCK(); return m;
}
void com_ctor(ClrThread *t, u8 *a, void *r) { // new của lớp [ComImport]
    (void)r; Object *volatile o = *(Object **)a; Class *c = o->cls; while (c && !is_import(c)) c = c->parent; if (!c) c = o->cls; u8 g[16]; cls_guid(c, g); u64 unk = 0;
    { Method *f = cls_method(cls_get("System.Runtime.InteropServices", "ExtensibleClassFactory"), "GetObjectCreationCallback", 1); cls_init(t, o->cls); Object *cb = NULL, *ty = type_object(t, o->cls); clr_invoke(t, f, (u64[]){ (u64)ty }, &cb); if (cb) { clr_invoke(t, cb->cls->invoke, (u64[]){ (u64)cb, 0 }, &unk); if (!unk) clr_throw_new(t, "System.Runtime.InteropServices", "COMException", "ObjectCreationDelegate for type %s failed to return a valid COM object", o->cls->name); rcw_bind(t, o, unk); return; } } // ExtensibleClassFactory.RegisterObjectCreationCallback
    u32 hr; if (PTR32) { u8 *b = calloc(1, 48); memcpy(b, g, 16); memcpy(b + 16, IID_UNK, 16); const u32 at = (u32)(u64)b; hr = (u32)WIN32("ole32.dll", CoCreateInstance, at, 0, 0x17, at + 16, at + 32); unk = pr(b + 32); free(b); } else hr = (u32)WIN("ole32", CoCreateInstance, (u64)g, 0, 0x17, (u64)IID_UNK, (u64)&unk);
    if ((i32)hr < 0 || !unk) { char b[500]; clr_throw_new(t, "System.Runtime.InteropServices", "COMException", "Creating an instance of the COM component with CLSID {%08x-%04x-%04x-%02x%02x-%02x%02x%02x%02x%02x%02x} from the IClassFactory failed due to the following error: %08x. (%s)", *(u32 *)g, *(u16 *)(g + 4), *(u16 *)(g + 6), g[8], g[9], g[10], g[11], g[12], g[13], g[14], g[15], hr, cls_fullname(c, b, sizeof b, 0)); } rcw_bind(t, o, unk);
}
IC(cm_is) { Object *o = A(Object *, 0); if (!o) throw_argnull(t, "o"); RET(i32, cls_is_com(o->cls)); } IC(cm_istype) { RET(i32, cls_is_com(type_class(A(Object *, 0)))); }
IC(cm_unk) { Object *o = A(Object *, 0); if (!o) throw_argnull(t, "o"); RET(u64, com_out(t, o, K.object, 0)); } IC(cm_itf) { Object *o = A(Object *, 0); if (!o) throw_argnull(t, "o"); RET(u64, com_out(t, o, type_class(A(Object *, 1)), 0)); }
IC(cm_from) { const u64 p = A(u64, 0); if (!p) throw_argnull(t, "pUnk"); RET(Object *, com_in(t, p)); }
IC(cm_rel) { Object *o = A(Object *, 0); if (!o || !cls_is_com(o->cls)) throw_arg(t, "The object's type must be __ComObject or derived from __ComObject."); Rcw *w = rcw(o); i32 n = 0; if (w) { pthread_mutex_lock(&com_m); n = --w->uses; pthread_mutex_unlock(&com_m); if (n <= 0) rcw_drop(t, o); } RET(i32, n < 0 ? 0 : n); }
IC(cm_final) { Object *o = A(Object *, 0); if (!o || !cls_is_com(o->cls)) throw_arg(t, "The object's type must be __ComObject or derived from __ComObject."); rcw_drop(t, o); RET(i32, 0); }
IC(cm_drop) { rcw_drop(t, A(Object *, 0)); } IC(cm_rcw) { Class *c = type_class(A(Object *, 0)); cls_ready(c); Object *volatile o = obj_new(t, c); u64 a1[1] = { (u64)o }; com_ctor(t, (u8 *)a1, NULL); RET(Object *, o); }

// ---- System.Runtime.InteropServices.Marshal ----
extern Class *type_arg(ClrThread *t, Object *o, const char *name);
#define TY(i) type_arg(t, A(Object *, i), "t")
IC(ma_cota) { const i32 n = A(i32, 0); const u64 p = co_alloc(t, n < 0 ? ~0ull >> 1 : (u64)n); if (!p) clr_throw_new(t, "System", "OutOfMemoryException", NULL); RET(u64, p); } IC(ma_cotas) { RET(u64, co_alloc(t, A(u64, 0))); }
IC(ma_hg) { const u64 p = WIN("kernel32", LocalAlloc, 0, A(u64, 0)); if (!p) clr_throw_new(t, "System", "OutOfMemoryException", NULL); RET(u64, p); } IC(ma_hgfree) { if (A(u64, 0)) WIN("kernel32", LocalFree, A(u64, 0)); } IC(ma_cofree) { co_free(t, A(u64, 0)); }
IC(ma_rehg) { const u64 p = A(u64, 0) ? WIN("kernel32", LocalReAlloc, A(u64, 0), A(u64, 1), 2) : WIN("kernel32", LocalAlloc, 0, A(u64, 1)); if (!p) clr_throw_new(t, "System", "OutOfMemoryException", NULL); RET(u64, p); } IC(ma_reco) { RET(u64, WIN("ole32", CoTaskMemRealloc, A(u64, 0), (u64)A(i32, 1))); }
IC(ma_cpout) { Array *s = A(Array *, 0); const i32 i = A(i32, 1), n = A(i32, 3); u8 *d = A(u8 *, 2); if (!s) throw_argnull(t, "source"); if (!d) throw_argnull(t, "destination"); if (i < 0 || n < 0 || (i64)i + n > s->len) clr_throw_new(t, "System", "ArgumentOutOfRangeException", "Requested range extends past the end of the array."); const u32 z = s->o.cls->elem->vsize; memcpy(d, s->data + (u64)i * z, (u64)n * z); }
IC(ma_cpin) { u8 *s = A(u8 *, 0); const i32 i = A(i32, 1), n = A(i32, 3); Array *d = A(Array *, 2); if (!d) throw_argnull(t, "destination"); if (!s) throw_argnull(t, "source"); if (i < 0 || n < 0 || (i64)i + n > d->len) clr_throw_new(t, "System", "ArgumentOutOfRangeException", "Requested range extends past the end of the array."); const u32 z = d->o.cls->elem->vsize; memcpy(d->data + (u64)i * z, s, (u64)n * z); }
IC(ma_destroy) { marsh_free(t, TY(1), A(u8 *, 0)); } IC(ma_bstrfree) { if (A(u64, 0)) WIN("oleaut32", SysFreeString, A(u64, 0)); }
IC(ma_lasterr) { RET(u32, t->pinv_err); } IC(ma_setlast) { t->pinv_err = t->last_err = A(u32, 0); set_err(t->cpu, t->last_err); }
IC(ma_offset) { Class *c = TY(0); char *n = str_c(A(String *, 1)); Layout *l = layout(c); i64 at = -1; Class *ch[32]; int nc = 0; for (Class *q = c; q && q != K.object && q != K.valuetype && nc < 32; q = q->parent) ch[nc++] = q; u32 i = 0; while (nc--) for (u32 k = 0; k < ch[nc]->nfields; k++) { const Field *f = &ch[nc]->fields[k]; if (f->flags & F_STATIC) continue; if (!strcmp(f->name, n) && (!nc || (f->flags & 7) != 1)) at = l->f[i].noff; i++; } free(n); if (at < 0) { Object *volatile m = &str_utf8(t, "Field passed in is not a marshaled member of the type.")->o; Class *ac = cls_get("System", "ArgumentException"); Object *volatile e = obj_new(t, ac); Object *volatile p2 = &str_utf8(t, "fieldName")->o; cls_members(ac); for (u32 k = 0; k < ac->nmethods; k++) { Method *q = &ac->methods[k]; mth_sig(q); if (!strcmp(q->name, ".ctor") && q->nparams == 2 && q->params[0] == K.string && q->params[1] == K.string) clr_invoke(t, q, (u64[]){ (u64)e, (u64)m, (u64)p2 }, NULL); } clr_throw(t, e); } RET(i64, at); }
IC(ma_p2ansi) { const char *p = A(char *, 0); RET(String *, str_utf8(t, p)); } IC(ma_p2ansin) { const char *p = A(char *, 0); if (!p) throw_argnull(t, "ptr"); RET(String *, str_utf8n(t, p, A(i32, 1))); }
IC(ma_p2uni) { const u16 *p = A(u16 *, 0); RET(String *, p ? str_u16(t, p, (i32)wlen(p)) : NULL); } IC(ma_p2unin) { const u16 *p = A(u16 *, 0); if (!p) throw_argnull(t, "ptr"); RET(String *, str_u16(t, p, A(i32, 1))); } IC(ma_p2bstr) { const u64 p = A(u64, 0); if (!p) throw_argnull(t, "ptr"); RET(String *, str_u16(t, (u16 *)p, (i32)(*(u32 *)(p - 4) / 2))); }
IC(ma_p2s) { u8 *p = A(u8 *, 0); Object *volatile o = A(Object *, 1); if (!p) throw_argnull(t, "ptr"); if (!o) throw_argnull(t, "structure"); if (o->cls->is_vt) throw_arg(t, "The structure must not be a value class."); marsh_from_native(t, o->cls, p, (u8 *)(o + 1)); }
IC(ma_p2st) { u8 *p = A(u8 *, 0); Class *c = TY(1); if (!p) { RET(u64, 0); return; } cls_ready(c); Object *volatile o = obj_new(t, c); marsh_from_native(t, c, p, (u8 *)(o + 1)); RET(Object *, o); }
IC(ma_s2p) { Object *volatile o = A(Object *, 0); u8 *p = A(u8 *, 1); if (!o) throw_argnull(t, "structure"); if (!p) throw_argnull(t, "ptr"); if (A(u8, 2)) marsh_free(t, o->cls, p); marsh_to_native(t, o->cls, (u8 *)(o + 1), p); }
IC(ma_sizeof) { Class *c = TY(0); if (c->kind == K_PTR) { RET(i32, (i32)PSZ); return; } if (c == K.void_) { RET(i32, 1); return; } if (c->is_open || c->is_enum || (c->kind != K_DEF && c->kind != K_INST) || (!(c->flags & 0x18) && !(c->is_vt && c->st != S_VT)) || c->kind == K_INST) { char b[400]; clr_throw_new(t, "System", "ArgumentException", "Type '%s' cannot be marshaled as an unmanaged structure; no meaningful size or offset can be computed.", cls_fullname(c, b, sizeof b, 0)); } RET(i32, (i32)marsh_size(c, NULL)); }
IC(ma_s2hga) { const u16 *s = A(u16 *, 0); const i32 n = A(i32, 1); if (!s) { RET(u64, 0); return; } const size_t k = w2a(s, n, NULL, 0); char *p = (char *)WIN("kernel32", LocalAlloc, 0, k + 1); w2a(s, n, p, k + 1); p[k] = 0; RET(char *, p); }
IC(ma_s2hgu) { const u16 *s = A(u16 *, 0); const i32 n = A(i32, 1); if (!s) { RET(u64, 0); return; } u16 *p = (u16 *)WIN("kernel32", LocalAlloc, 0, 2 * ((u64)n + 1)); memcpy(p, s, 2 * (size_t)n); p[n] = 0; RET(u16 *, p); }
IC(ma_bstr) { RET(u64, WIN("oleaut32", SysAllocStringLen, A(u64, 0), (u64)A(i32, 1))); }
IC(ma_elem) { Array *x = A(Array *, 0); if (!x) throw_argnull(t, "arr"); RET(u8 *, x->data + (i64)A(i32, 1) * x->o.cls->elem->vsize); }
IC(ma_dlgfrom) { RET(Object *, dlg_from_native(t, A(u64, 0), TY(1))); } IC(ma_dlgto) { RET(u64, dlg_to_native(t, A(Object *, 0))); }
IC(ma_false) { RET(i32, 0); } IC(ma_nop) {} IC(ma_addref) { const u64 p = A(u64, 0); RET(i32, (i32)vcall(t, p, 1, 0, NULL)); } IC(ma_release) { const u64 p = A(u64, 0); RET(i32, (i32)vcall(t, p, 2, 0, NULL)); } IC(ma_qi) { const u64 p = A(u64, 0), g = A(u64, 1), o = A(u64, 2); RET(i32, (i32)vcall(t, p, 0, 2, (u64[]){ g, o })); }
IC(ss_utf8) { String *s = *A(String **, 0); if (!s) { RET(u64, 0); return; } RET(char *, str_c(s)); } IC(ss_free) { free(A(void *, 0)); }
IC(ma_slot) { Method *m = FLD(A(Object *, 0), fld_off(K.rmethod, "mhandle"), Method *); cls_members(m->cls); RET(i32, (i32)itf_slot(m->cls, m)); }
#define MA(n) "System.Runtime.InteropServices.Marshal::" n
IC(ma_hrexc) { // Marshal.ConvertHrToException: loại và câu theo .NET Framework
    static const struct { u32 hr; const char *ns, *n; } map[] = {
#define S_(h, n) { h, "System", #n "Exception" }
        S_(0x80131014, AppDomainUnloaded), S_(0x80131600, Application), S_(0x80070057, Argument), S_(0x80131502, ArgumentOutOfRange), S_(0x80070216, Arithmetic), S_(0x80131503, ArrayTypeMismatch), S_(0x8007000B, BadImageFormat), S_(11, BadImageFormat), S_(0x80131504, ContextMarshal),
        S_(0x80020012, DivideByZero), S_(0x80131529, DuplicateWaitObject), { 0x80131500, "System", "Exception" }, S_(0x80131506, ExecutionEngine), S_(0x80131507, FieldAccess), S_(0x80131537, Format), S_(0x80131508, IndexOutOfRange), S_(0x80004002, InvalidCast), S_(0x80131509, InvalidOperation),
        S_(0x8013151A, MemberAccess), S_(0x80131510, MethodAccess), S_(0x80131511, MissingField), S_(0x80131512, MissingMember), S_(0x80131513, MissingMethod), S_(0x80131514, MulticastNotSupported), S_(0x80131528, NotFiniteNumber), S_(0x80004001, NotImplemented), S_(0x80131515, NotSupported), S_(0x80004003, NullReference),
        S_(0x8007000E, OutOfMemory), S_(0x80131516, Overflow), S_(0x80131517, Rank), S_(0x800703E9, StackOverflow), S_(0x3E9, StackOverflow), { 0x80131501, "System", "SystemException" }, S_(0x80131522, TypeLoad), S_(0x80070005, UnauthorizedAccess), S_(0x80131505, Timeout),
#undef S_
        { 0x80070002, "System.IO", "FileNotFoundException" }, { 2, "System.IO", "FileNotFoundException" }, { 0x80070003, "System.IO", "DirectoryNotFoundException" }, { 3, "System.IO", "DirectoryNotFoundException" }, { 0x80070026, "System.IO", "EndOfStreamException" }, { 0x80131620, "System.IO", "IOException" }, { 0x800700CE, "System.IO", "PathTooLongException" }, { 0xCE, "System.IO", "PathTooLongException" },
        { 0x80131527, "System.Runtime.InteropServices", "InvalidComObjectException" }, { 0x80131531, "System.Runtime.InteropServices", "InvalidOleVariantTypeException" }, { 0x80131533, "System.Runtime.InteropServices", "SafeArrayTypeMismatchException" }, { 0x80131538, "System.Runtime.InteropServices", "SafeArrayRankMismatchException" }, { 0x80131535, "System.Runtime.InteropServices", "MarshalDirectiveException" },
        { 0x80131532, "System.Resources", "MissingManifestResourceException" }, { 0x80131601, "System.Reflection", "InvalidFilterCriteriaException" }, { 0x80131603, "System.Reflection", "TargetException" }, { 0x8002000E, "System.Reflection", "TargetParameterCountException" },
        { 0x8013150B, "System.Runtime.Remoting", "RemotingException" }, { 0x8013150A, "System.Security", "SecurityException" }, { 0x8013150D, "System.Security", "VerificationException" }, { 0x8013150C, "System.Runtime.Serialization", "SerializationException" }, { 0x80090020, "System.Security.Cryptography", "CryptographicException" },
        { 0x80131518, "System.Threading", "SynchronizationLockException" }, { 0x80131519, "System.Threading", "ThreadInterruptedException" }, { 0x80131520, "System.Threading", "ThreadStateException" },
    };
    static const struct { u32 hr; const char *n; } sym[] = { { 0x80004005, "E_FAIL" }, { 0x80070005, "E_ACCESSDENIED" }, { 0x80070057, "E_INVALIDARG" }, { 0x80070006, "E_HANDLE" }, { 0x8007000E, "E_OUTOFMEMORY" }, { 0x80004001, "E_NOTIMPL" }, { 0x80004002, "E_NOINTERFACE" }, { 0x80004003, "E_POINTER" }, { 0x80004004, "E_ABORT" }, { 0x8000FFFF, "E_UNEXPECTED" }, { 0x800401F3, "CO_E_CLASSSTRING" }, { 0x80040154, "REGDB_E_CLASSNOTREG" }, { 0x800401F0, "CO_E_NOTINITIALIZED" }, { 0x800401E3, "MK_E_UNAVAILABLE" }, { 0x80010106, "RPC_E_CHANGED_MODE" }, { 0x80010108, "RPC_E_DISCONNECTED" }, { 0x8001010E, "RPC_E_WRONG_THREAD" }, { 0x80020003, "DISP_E_MEMBERNOTFOUND" }, { 0x80020005, "DISP_E_TYPEMISMATCH" }, { 0x80020006, "DISP_E_UNKNOWNNAME" }, { 0x80020009, "DISP_E_EXCEPTION" }, { 0x80080005, "CO_E_SERVER_EXEC_FAILURE" } };
    const u32 hr = A(u32, 0); size_t k = 0; while (k < sizeof map / sizeof *map && map[k].hr != hr) k++; const bool known = k < sizeof map / sizeof *map; if (!known && !(hr >> 31)) { RET(Object *, NULL); return; }
    u16 w[512]; i32 n = (i32)WIN("kernel32", FormatMessageW, 0x3200, 0, (u64)hr, 0, (u64)w, 512, 0); while (n > 0 && w[n - 1] <= 32) n--; const char *nm = NULL; for (size_t i = 0; i < sizeof sym / sizeof *sym; i++) if (sym[i].hr == hr) nm = sym[i].n;
    char b[1700]; size_t at = 0; if (n > 0) { w2a(w, n, b, sizeof b); at = strlen(b); at += (size_t)snprintf(b + at, sizeof b - at, " ("); } at += (size_t)snprintf(b + at, sizeof b - at, "Exception from HRESULT: 0x%08X", hr); if (nm) at += (size_t)snprintf(b + at, sizeof b - at, " (%s)", nm); if (n > 0) snprintf(b + at, sizeof b - at, ")");
    Object *volatile o = clr_exc_new(t, known ? map[k].ns : "System.Runtime.InteropServices", known ? map[k].n : "COMException", n > 0 || !known ? b : NULL); FLD(o, K.x_hr, u32) = hr; RET(Object *, o);
}
IC(ma_hrlast) { const u32 e = t->pinv_err; RET(u32, e & 0x80000000u ? e : 0x80070000u | (e & 0xffff)); }
IC(env_ws) { u64 b[10] = { 80 }; WIN("kernel32", K32GetProcessMemoryInfo, ~0ull, (u64)b, 72); RET(i64, (i64)b[2]); } // Environment.WorkingSet: thư viện Mono luôn trả 0
const IcEnt ic_native[] = {
    { "+System.Environment::get_WorkingSet", env_ws },
    { "+System.Runtime.InteropServices.Marshal::GetHRForLastWin32Error", ma_hrlast }, { "+System.Runtime.InteropServices.Marshal::ConvertHrToException", ma_hrexc },
    { MA("GetComSlotForMethodInfoInternal"), ma_slot }, { MA("AllocCoTaskMem"), ma_cota }, { MA("AllocCoTaskMemSize"), ma_cotas }, { MA("AllocHGlobal"), ma_hg }, { MA("FreeHGlobal"), ma_hgfree }, { MA("FreeCoTaskMem"), ma_cofree }, { MA("ReAllocHGlobal"), ma_rehg }, { MA("ReAllocCoTaskMem"), ma_reco }, { MA("copy_to_unmanaged_fixed"), ma_cpout }, { MA("copy_from_unmanaged_fixed"), ma_cpin }, { MA("DestroyStructure"), ma_destroy }, { MA("FreeBSTR"), ma_bstrfree }, { MA("GetLastWin32Error"), ma_lasterr }, { MA("SetLastWin32Error"), ma_setlast }, { MA("OffsetOf"), ma_offset },
    { MA("PtrToStringAnsi(System.IntPtr)"), ma_p2ansi }, { MA("PtrToStringAnsi(System.IntPtr,System.Int32)"), ma_p2ansin }, { MA("PtrToStringUTF8(System.IntPtr)"), ma_p2ansi }, { MA("PtrToStringUTF8(System.IntPtr,System.Int32)"), ma_p2ansin }, { MA("PtrToStringUni(System.IntPtr)"), ma_p2uni }, { MA("PtrToStringUni(System.IntPtr,System.Int32)"), ma_p2unin }, { MA("PtrToStringBSTR"), ma_p2bstr }, { MA("PtrToStructure(System.IntPtr,System.Object)"), ma_p2s }, { MA("PtrToStructure(System.IntPtr,System.Type)"), ma_p2st }, { MA("StructureToPtr"), ma_s2p }, { MA("SizeOf"), ma_sizeof },
    { MA("StringToHGlobalAnsi"), ma_s2hga }, { MA("StringToHGlobalUni"), ma_s2hgu }, { MA("BufferToBSTR"), ma_bstr }, { MA("UnsafeAddrOfPinnedArrayElement"), ma_elem }, { MA("GetDelegateForFunctionPointerInternal"), ma_dlgfrom }, { MA("GetFunctionPointerForDelegateInternal"), ma_dlgto }, { MA("IsComObject"), cm_is }, { "+" MA("GetObjectForIUnknown"), cm_from }, { "+" MA("GetTypedObjectForIUnknown"), cm_from }, { "+" MA("GetUniqueObjectForIUnknown"), cm_from }, { "+" MA("GetIUnknownForObject(System.Object)"), cm_unk }, { "+" MA("GetComInterfaceForObject(System.Object,System.Type)"), cm_itf }, { "+" MA("ReleaseComObject"), cm_rel }, { "+" MA("FinalReleaseComObject"), cm_final }, { MA("GetIUnknownForObjectInternal"), cm_unk }, { MA("GetCCW"), cm_itf }, { MA("GetObjectForCCW"), cm_from }, { "System.__ComObject::ReleaseInterfaces", cm_drop }, { "System.__ComObject::CreateRCW", cm_rcw }, { MA("Prelink"), ma_nop }, { MA("PrelinkAll"), ma_nop }, { MA("AddRefInternal"), ma_addref }, { MA("ReleaseInternal"), ma_release }, { MA("QueryInterfaceInternal"), ma_qi },
    { "Mono.SafeStringMarshal::StringToUtf8_icall", ss_utf8 }, { "Mono.SafeStringMarshal::GFree", ss_free }, { "System.RuntimeTypeHandle::IsComObject", cm_istype },
    { NULL, NULL } };
