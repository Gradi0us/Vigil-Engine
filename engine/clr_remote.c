// Transparent proxy của .NET Remoting và của RealProxy tự viết; ContextBoundObject.
//
// Mỗi kiểu T được bọc có một lớp proxy P: P mang chuỗi cha, giao diện của T (hay MarshalByRefObject nếu T là giao diện) nên ép kiểu như thường, còn đối tượng P
// chỉ có trường _rp. Mọi ô vtable của P là một phương thức bọc: gói tham số thành MonoMethodMessage, gọi RealProxy.PrivateInvoke rồi trả kết quả.
// Lời gọi không ảo vào phương thức của lớp MarshalByRefObject thì đi qua OP_PXCK ở đầu phương thức. Kiểm tra đó chỉ được dịch khi px_mode bật,
// tức khi có assembly nhắc tới remoting; chương trình thường không tốn gì.
#include "clr.h"

extern void cls_ready(Class *c); extern bool val_from_obj(ClrThread *t, Class *c, Object *v, void *out); extern Object *clr_box_at(ClrThread *t, Class *p, const void *v);
bool px_mode;
static Class *mbr, *cbo, *tpc; static u32 off_rp, off_custom;
static void te(ClrThread *t) { if (clr_pending_type_error()) clr_throw_type_error(t); }
bool px_mbr(Class *c) { if (!px_mode || c->is_vt || c->is_iface) return false; if (!mbr) mbr = cls_get("System", "MarshalByRefObject"); cls_layout(c); return cls_is(c, mbr); }
void px_scan(Image *im) { // assembly mới nạp có dùng tới remoting không
    static const char *const ty[] = { "RealProxy", "ContextBoundObject", "ProxyAttribute", "SynchronizationAttribute", "RemotingServices", "RemotingConfiguration", "ChannelServices" }; if (px_mode) return;
    for (u32 i = 1; i <= im->t[T_TYPEREF].rows; i++) { const char *n = md_name(im, T_TYPEREF, i, 1); for (u32 k = 0; k < sizeof ty / sizeof *ty; k++) if (!strcmp(n, ty[k])) { px_mode = true; return; } }
    for (u32 i = 1; i <= im->t[T_MEMBERREF].rows; i++) if (!strcmp(md_name(im, T_MEMBERREF, i, 1), "CreateDomain")) { px_mode = true; return; }
}

static void px_call(ClrThread *t, u8 *a, void *r) {
    Method *const m = t->fr->m->native; Object *volatile self_ = *(Object **)a; if (!self_) throw_nre(t); Object *volatile rp = FLD(self_, off_rp, Object *);
    static Class *mc; static Method *init, *inv; if (!inv) { mc = cls_get("System.Runtime.Remoting.Messaging", "MonoMethodMessage"); cls_ready(mc); init = cls_method(mc, "InitMessage", 2); inv = cls_method(cls_get("System.Runtime.Remoting.Proxies", "RealProxy"), "PrivateInvoke", 4); }
    Object *mo = method_object(t, m, NULL); Object *volatile msg = obj_new(t, mc); clr_invoke(t, init, (u64[]){ (u64)msg, (u64)mo, 0 }, NULL); Array *volatile v = FLD(msg, cls_field(mc, "args")->offset + OBJ_HDR, Array *);
    const u8 *p = a + 8; for (int i = 0; i < m->nparams; i++) { Class *c = m->params[i]; Object *x = clr_box_at(t, c, p); ARR(v, Object *)[i] = x; p += c->kind == K_BYREF || c->st == S_REF ? 8 : (c->vsize + 7) & ~7u; }
    Object *volatile exc = NULL, *volatile outs = NULL, *volatile res = NULL; clr_invoke(t, inv, (u64[]){ (u64)rp, (u64)msg, (u64)&exc, (u64)&outs }, (void *)&res); if (exc) clr_throw(t, exc);
    p = a + 8; i32 k = 0; for (int i = 0; i < m->nparams; i++) {
        Class *c = m->params[i]; if (c->kind == K_BYREF) { Class *e = c->elem; cls_layout(e); void *at = *(void *const *)p; Object *x = outs && k < ((Array *)outs)->len ? ARR((Array *)outs, Object *)[k] : NULL; k++; if (e->st == S_REF) *(Object **)at = x; else if (!x) memset(at, 0, e->vsize); else if (!val_from_obj(t, e, x, at)) throw_cast(t, x->cls, e); }
        p += c->kind == K_BYREF || c->st == S_REF ? 8 : (c->vsize + 7) & ~7u; }
    Class *c = m->ret; if (c->st == S_VOID) return; if (c->st == S_REF) { if (res && !cls_isinst(((Object *)res)->cls, c)) throw_cast(t, ((Object *)res)->cls, c); *(Object **)r = res; return; }
    if (!res) memset(r, 0, c->vsize); else if (!val_from_obj(t, c, res, r)) throw_cast(t, ((Object *)res)->cls, c);
}
Method *px_method(Method *g) { // phương thức bọc của g
    static struct { Method *k, *w; } *tab; static u32 n, mask; LOCKED();
    if (n * 2 >= mask) { const u32 q = mask ? mask * 2 + 1 : 255; void *nw = calloc(q + 1, sizeof *tab); struct { Method *k, *w; } *z = nw; for (u32 i = 0; mask && i <= mask; i++) if (tab[i].k) { u32 x = (u32)((u64)tab[i].k >> 4) * 0x9e3779b1u & q; while (z[x].k) x = (x + 1) & q; z[x].k = tab[i].k; z[x].w = tab[i].w; } free(tab); tab = nw; mask = q; }
    u32 x = (u32)((u64)g >> 4) * 0x9e3779b1u & mask; while (tab[x].k && tab[x].k != g) x = (x + 1) & mask; if (tab[x].k) { Method *w = tab[x].w; UNLOCK(); return w; }
    mth_sig(g); Method *w = perm(sizeof *w); *w = (Method){ .argsize = g->argsize, .rsize = g->rsize, .flags = (u16)(g->flags & ~(M_ABSTRACT | M_VIRTUAL | M_PINVOKE)), .iflags = (u16)((g->iflags & ~MI_SYNC) | MI_ICALL), .slot = -1, .cls = g->cls, .name = g->name, .im = g->im, .row = g->row, .sig = g->sig, .ret = g->ret, .params = g->params, .nparams = g->nparams, .hasthis = 1, .resolved = 1, .is_icall = true, .no_inline = true, .icall = px_call, .native = g };
    tab[x].k = g; tab[x].w = w; n++; UNLOCK(); return w;
}
Class *px_class(ClrThread *t, Class *T) {
    if (T->px) return T->px; if (!tpc) { Class *c = cls_get("System.Runtime.Remoting.Proxies", "TransparentProxy"); cls_ready(c); cls_vtable(c); te(t); off_rp = cls_field(c, "_rp")->offset + OBJ_HDR; off_custom = cls_field(c, "_custom_type_info")->offset + OBJ_HDR; tpc = c; } if (!mbr) mbr = cls_get("System", "MarshalByRefObject");
    Class *B = T->is_iface ? mbr : T; cls_vtable(T); cls_vtable(B); cls_ready(B); te(t); Object *to = type_object(t, T);
    if (!T->is_iface) for (Class *c = T; c && c != K.object; c = c->parent) { cls_members(c); for (u32 i = 0; i < c->nmethods; i++) if (c->methods[i].noprox && c->methods[i].hasthis && !strcmp(c->methods[i].name, ".ctor") == 0) { char b[400]; clr_unsupported("proxy cho kiểu %s: mã của nó đã dịch trước khi remoting được dùng", cls_fullname(c, b, sizeof b, 0)); } }
    LOCKED(); if (!T->px) {
        Class *p = perm(sizeof *p); *p = *tpc; p->supers = B->supers; p->depth = B->depth; p->kind = B->kind; p->parent = B->parent; p->gdef = B->gdef; p->gargs = B->gargs; p->ngargs = B->ngargs; p->im = B->im; p->row = B->row; p->flags = B->flags & ~0x80u; p->name = B->name; p->ns = B->ns; p->nest = B->nest;
        p->itfs = B->itfs; p->nitf = B->nitf; p->itf_off = B->itf_off; p->ditfs = NULL; p->nditf = 0; p->ditf_ok = true; p->methods = NULL; p->nmethods = 0; p->fields = NULL; p->nfields = 0; p->statics = NULL; p->nsrefs = 0; p->a_sz = p->a_ptr = p->a_ref = p->a_md = p->next_md = p->next_hash = p->next_static = NULL; p->cctor = NULL; p->has_cctor = 0; p->init = 2; p->type_obj = to; p->proxy_of = T; p->px = NULL;
        u32 n = B->nvt; for (u32 i = 0; i < B->nitf; i++) if (B->itf_off[i] + B->itfs[i]->nvt > n) n = B->itf_off[i] + B->itfs[i]->nvt; p->nvt = B->nvt; p->vt = perm((n + 1) * sizeof(void *)); for (u32 i = 0; i < n; i++) if (B->vt[i]) p->vt[i] = px_method(B->vt[i]);
        gc_root(&p->type_obj); __atomic_store_n(&T->px, p, __ATOMIC_RELEASE);
    } UNLOCK(); return T->px;
}
bool px_has(ClrThread *t, Object *o, Class *to) { // ép kiểu proxy không thành theo lớp: hỏi IRemotingTypeInfo
    if (to == tpc) return true; if (!FLD(o, off_custom, u8)) return false; Object *volatile rp = FLD(o, off_rp, Object *); static Class *ti; static Method *can; if (!can) { ti = cls_get("System.Runtime.Remoting", "IRemotingTypeInfo"); cls_vtable(ti); can = cls_method(ti, "CanCastTo", 2); }
    if (!cls_isinst(((Object *)rp)->cls, ti)) return false; Object *ty = type_object(t, to); i32 ok = 0; clr_invoke(t, vt_find(((Object *)rp)->cls, can), (u64[]){ (u64)rp, (u64)ty, (u64)o }, &ok); return (ok & 0xff) != 0;
}
Object *px_new(ClrThread *t, Class *c) { // new trên lớp MarshalByRefObject: ContextBoundObject và kiểu đăng ký từ xa thì qua ActivationServices
    if (!cbo) cbo = cls_get("System", "ContextBoundObject"); if (cls_is(c, cbo) || c->px_act) {
        static Method *mk; if (!mk) mk = cls_method(cls_get("System.Runtime.Remoting.Activation", "ActivationServices"), "CreateProxyForType", 1); Object *ty = type_object(t, c), *res = NULL; clr_invoke(t, mk, (u64[]){ (u64)ty }, &res); if (res) return res;
    }
    return obj_new(t, c);
}

IC(px_get) { // RealProxy.InternalGetTransparentProxy(className)
    Object *volatile rp = A(Object *, 0); Object *ty = FLD(rp, fld_off(((Object *)rp)->cls, "class_to_proxy"), Object *); Class *T = ty ? type_class(ty) : NULL; if (!T) throw_argnull(t, "classToProxy"); cls_layout(T); px_mode = true;
    Class *p = px_class(t, T); Object *volatile o = obj_new(t, p); FLD(o, off_rp, Object *) = rp; Class *ti = cls_get("System.Runtime.Remoting", "IRemotingTypeInfo"); FLD(o, off_custom, u8) = cls_isinst(((Object *)rp)->cls, ti); RET(Object *, o);
}
IC(px_type) { Object *o = A(Object *, 0); RET(Object *, o ? type_object(t, o->cls->proxy_of ? o->cls->proxy_of : o->cls) : NULL); }
IC(px_is) { Object *o = A(Object *, 0); RET(i32, o && o->cls->proxy_of); }
IC(px_exec) { // RemotingServices.InternalExecute(method, obj, params, out out_args): chạy trên đối tượng thật
    static u32 off_m; Object *mo = A(Object *, 0), *volatile o = A(Object *, 1); Array *volatile v = A(Array *, 2); Object **out = A(Object **, 3); if (!off_m) off_m = fld_off(mo->cls, "mhandle"); Method *m = FLD(mo, off_m, Method *); mth_sig(m); te(t); *out = NULL;
    if (m->cls == K.object && (!strcmp(m->name, "FieldGetter") || !strcmp(m->name, "FieldSetter"))) { // đọc, ghi trường từ xa: (tên kiểu, tên trường, giá trị)
        const bool get = m->name[5] == 'G'; char *fn = str_c((String *)ARR(v, Object *)[1]); Field *f = cls_field(((Object *)o)->cls, fn); free(fn); if (!f) clr_throw_new(t, "System", "MissingFieldException", "Field not found."); u8 *at = (u8 *)(Object *)o + OBJ_HDR + f->offset; Array *volatile z = arr_new(t, K.a_object, 1);
        if (get) { Object *x = clr_box_at(t, f->type, at); ARR(z, Object *)[0] = x; } else if (f->type->st == S_REF) *(Object **)at = ARR(v, Object *)[2]; else val_from_obj(t, f->type, ARR(v, Object *)[2], at); if (get) *out = (Object *)z; RET(u64, 0); return;
    }
    Object *res = clr_invoke_obj(t, m, o, v ? ARR(v, Object *) : NULL, v ? v->len : 0, NULL); Object *volatile keep = res; i32 k = 0; for (int i = 0; i < m->nparams; i++) k += m->params[i]->kind == K_BYREF; Array *z = arr_new(t, K.a_object, k); k = 0; for (int i = 0; i < m->nparams; i++) if (m->params[i]->kind == K_BYREF) ARR(z, Object *)[k++] = ARR(v, Object *)[i]; *out = (Object *)z; RET(Object *, keep);
}
IC(px_virt) { Object *ty = A(Object *, 0), *mo = A(Object *, 1); if (!mo) throw_argnull(t, "method"); Method *m = FLD(mo, fld_off(mo->cls, "mhandle"), Method *); Class *c = type_class(ty); cls_vtable(c); Method *k = m->hasthis ? vt_find(c, m) : m; te(t); RET(Object *, k ? method_object(t, k, NULL) : NULL); }
IC(px_enable) { Object *ty = A(Object *, 0); Class *c = type_class(ty); c->px_act = A(u8, 1); px_mode = true; }
#define RM(n) "System.Runtime.Remoting.RemotingServices::" n
const IcEnt ic_remote[] = {
    { "System.Runtime.Remoting.Proxies.RealProxy::InternalGetTransparentProxy", px_get }, { "System.Runtime.Remoting.Proxies.RealProxy::InternalGetProxyType", px_type }, { RM("IsTransparentProxy"), px_is }, { RM("InternalExecute"), px_exec }, { RM("GetVirtualMethod"), px_virt },
    { "System.Runtime.Remoting.Activation.ActivationServices::EnableProxyActivation", px_enable },
    { NULL, NULL } };
