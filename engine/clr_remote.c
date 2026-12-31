// Transparent proxy của .NET Remoting và của RealProxy tự viết; ContextBoundObject.
//
// Mỗi kiểu T được bọc có một lớp proxy P: P mang chuỗi cha, giao diện của T (hay MarshalByRefObject nếu T là giao diện) nên ép kiểu như thường, còn đối tượng P
// chỉ có trường _rp. Mọi ô vtable của P là một phương thức bọc: gói tham số thành MonoMethodMessage, gọi RealProxy.PrivateInvoke rồi trả kết quả.
// Lời gọi không ảo vào phương thức của lớp MarshalByRefObject thì đi qua OP_PXCK ở đầu phương thức. Kiểm tra đó chỉ được dịch khi px_mode bật,
// tức khi có assembly nhắc tới remoting; chương trình thường không tốn gì.
#include "clr.h"
#include <dirent.h>
#include <strings.h>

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

bool px_cbo(Class *c) { if (!cbo) cbo = cls_get("System", "ContextBoundObject"); return cls_is(c, cbo); } // this của lớp này có thể là proxy
// ContextBoundObject được gọi ngay trong Context của nó: khỏi qua chuỗi sink; this vẫn là proxy như .NET, trường thì đọc thẳng ở đối tượng thật
static Object *px_near(ClrThread *t, Object *o) {
    if (!cbo) cbo = cls_get("System", "ContextBoundObject"); if (!cls_is(o->cls->proxy_of, cbo)) return NULL; Object *rp = FLD(o, off_rp, Object *); static u32 oc, os; if (!os) { oc = fld_off(rp->cls, "_targetContext"); os = fld_off(rp->cls, "_server"); }
    Object *cx = FLD(rp, oc, Object *); static Method *cur; if (!cx) return NULL; if (!t->context) { static u64 none; if (!cur) cur = cls_method(cls_get("System.Runtime.Remoting.Contexts", "Context"), "get_DefaultContext", 0); Object *d = NULL; clr_invoke(t, cur, &none, &d); if (d != cx) return NULL; } else if (t->context != cx) return NULL;
    return FLD(rp, os, Object *);
}
static void px_call(ClrThread *t, u8 *a, void *r) {
    Method *const m = t->fr->m->native; Object *volatile self_ = *(Object **)a; if (!self_) throw_nre(t); Object *volatile rp = FLD(self_, off_rp, Object *);
    { Object *near = px_near(t, self_); if (near) { u64 v[260]; u32 n = m->argsize / 8; if (n > 260) clr_unsupported("quá nhiều tham số qua proxy"); memcpy(v, a, n * 8); Method *k = m->slot >= 0 ? vt_find(near->cls, m) : m; if (px_mbr(k->cls)) t->px_skip = k; clr_invoke(t, k, v, r); t->px_skip = NULL; return; } }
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
typedef struct Rc { u64 q[6]; struct Rc *from, *kids, *sib; Class *add; } Rc; // ô _class của proxy: q[2] là lớp; mỗi lần CanCastTo nhận một kiểu nữa thì proxy chuyển sang nút con, nên lần sau khỏi hỏi lại
static bool rc_has(Rc *k, Class *to) { for (; k; k = k->from) if (k->add == to) return true; return false; }
static void rc_add(Object *o, Class *to) {
    Rc **const at = &FLD(o, fld_off(tpc, "_class"), Rc *); LOCKED(); Rc *k = *at, *n = k->kids; while (n && n->add != to) n = n->sib;
    if (!n) { n = perm(sizeof *n); memcpy(n->q, k->q, sizeof n->q); n->from = k; n->add = to; n->sib = k->kids; k->kids = n; } *at = n; UNLOCK();
}
bool px_has(ClrThread *t, Object *o, Class *to) { // ép kiểu proxy không thành theo lớp: hỏi IRemotingTypeInfo
    if (to == tpc || rc_has(FLD(o, fld_off(tpc, "_class"), Rc *), to)) return true; if (!FLD(o, off_custom, u8)) return false; Object *volatile rp = FLD(o, off_rp, Object *); static Class *ti; static Method *can; if (!can) { ti = cls_get("System.Runtime.Remoting", "IRemotingTypeInfo"); cls_vtable(ti); can = cls_method(ti, "CanCastTo", 2); }
    if (!cls_isinst(((Object *)rp)->cls, ti)) return false; Object *volatile keep = o; Object *ty = type_object(t, to); i32 ok = 0; clr_invoke(t, vt_find(((Object *)rp)->cls, can), (u64[]){ (u64)rp, (u64)ty, (u64)keep }, &ok); if (!(ok & 0xff)) return false; if (to->is_iface) rc_add(keep, to); return true;
}
Object *px_new(ClrThread *t, Class *c) { // new trên lớp MarshalByRefObject: ContextBoundObject và kiểu đăng ký từ xa thì qua ActivationServices
    if (!cbo) cbo = cls_get("System", "ContextBoundObject"); if (cls_is(c, cbo) || c->px_act) {
        static Method *mk; if (!mk) mk = cls_method(cls_get("System.Runtime.Remoting.Activation", "ActivationServices"), "CreateProxyForType", 1); Object *ty = type_object(t, c), *res = NULL; clr_invoke(t, mk, (u64[]){ (u64)ty }, &res); if (res) return res;
    }
    return obj_new(t, c);
}

// trường của đối tượng ở xa: qua TransparentProxy.LoadRemoteFieldNew và StoreRemoteField. tmp là đối tượng thường của đúng lớp, chỉ dùng để chở giá trị
Object *px_load(ClrThread *t, Object *o, Field *f, bool get) {
    { Object *near = px_near(t, o); if (near) return near; }
    Object *volatile p = o; cls_ready(f->cls); te(t); Object *volatile x = gc_alloc_slow(t, f->cls, f->cls->size); if (!get) return x;
    Object *v = NULL; clr_invoke(t, cls_method(tpc, "LoadRemoteFieldNew", 2), (u64[]){ (u64)p, (u64)f->cls, (u64)f }, &v); u8 *at = (u8 *)(Object *)x + OBJ_HDR + f->offset; if (f->type->st == S_REF) *(Object **)at = v; else if (v && !val_from_obj(t, f->type, v, at)) throw_cast(t, v->cls, f->type); return x;
}
void px_store(ClrThread *t, Object *o, Field *f, Object *tmp) { if (tmp == px_near(t, o)) return; Object *volatile p = o, *volatile v = clr_box_at(t, f->type, (u8 *)tmp + OBJ_HDR + f->offset); clr_invoke(t, cls_method(tpc, "StoreRemoteField", 3), (u64[]){ (u64)p, (u64)f->cls, (u64)f, (u64)v }, NULL); }
IC(px_get) { // RealProxy.InternalGetTransparentProxy(className)
    Object *volatile rp = A(Object *, 0); Object *ty = FLD(rp, fld_off(((Object *)rp)->cls, "class_to_proxy"), Object *); Class *T = ty ? type_class(ty) : NULL; if (!T) throw_argnull(t, "classToProxy"); cls_layout(T); px_mode = true;
    Class *p = px_class(t, T); Object *volatile o = obj_new(t, p); FLD(o, off_rp, Object *) = rp; if (!T->px_rc) { u64 *q = perm(sizeof(Rc)); q[2] = (u64)(T->is_iface ? mbr : T); T->px_rc = q; } FLD(o, fld_off(tpc, "_class"), u64 *) = T->px_rc; Class *ti = cls_get("System.Runtime.Remoting", "IRemotingTypeInfo"); FLD(o, off_custom, u8) = cls_isinst(((Object *)rp)->cls, ti); RET(Object *, o);
}
IC(px_type) { Object *o = A(Object *, 0); RET(Object *, o ? type_object(t, o->cls->proxy_of ? o->cls->proxy_of : o->cls) : NULL); }
IC(px_is) { Object *o = A(Object *, 0); RET(i32, o && o->cls->proxy_of); }
IC(px_exec) { // RemotingServices.InternalExecute(method, obj, params, out out_args): chạy trên đối tượng thật
    static u32 off_m; Object *mo = A(Object *, 0), *volatile o = A(Object *, 1); Array *volatile v = A(Array *, 2); Object **out = A(Object **, 3); if (!off_m) off_m = fld_off(mo->cls, "mhandle"); Method *m = FLD(mo, off_m, Method *); mth_sig(m); te(t); *out = NULL;
    if (m->cls == K.object && (!strcmp(m->name, "FieldGetter") || !strcmp(m->name, "FieldSetter"))) { // đọc, ghi trường từ xa: (tên kiểu, tên trường, giá trị)
        const bool get = m->name[5] == 'G'; if (((Object *)o)->cls->proxy_of) { Object *n = px_near(t, o); if (n) o = n; } char *fn = str_c((String *)ARR(v, Object *)[1]); Field *f = cls_field(((Object *)o)->cls, fn); free(fn); if (!f) clr_throw_new(t, "System", "MissingFieldException", "Field not found."); u8 *at = (u8 *)(Object *)o + OBJ_HDR + f->offset; Array *volatile z = arr_new(t, K.a_object, 1);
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

// ---- AppDomain ----
// mscorlib dùng chung cho mọi domain nhưng trường tĩnh thì riêng: domain phụ có bản sao của Class chỉ để giữ vùng tĩnh và trạng thái cctor (dom_class). Các assembly khác
// được nạp lại thành Image mới cho từng domain nên tự tách nhau. Mã đã dịch chỉ biết đường này khi px_dom bật từ đầu: xem px_startup.
bool px_dom; static Dom *doms; static int ndom; static pthread_mutex_t dom_m = PTHREAD_MUTEX_INITIALIZER; static Object *ad0;
bool dom_neutral(Class *c) {
    if (!px_dom) return false; if (c->neu) return c->neu == 1; bool y = c->im && c->im->corlib && c->kind <= K_INST; if (y && c->kind == K_INST) for (u32 i = 0; i < c->ngargs && y; i++) { Class *e = c->gargs[i]; while (e->kind >= K_SZARRAY && e->kind <= K_BYREF) e = e->elem; y = e->kind <= K_INST && dom_neutral(e); } c->neu = y ? 1 : 2; return y;
}
Class *dom_class(Dom *d, Class *c) {
    LOCKED(); if (d->n * 2 >= d->mask) { const u32 q = d->mask ? d->mask * 2 + 1 : 255; Class **k = calloc(q + 1, 8), **v = calloc(q + 1, 8); for (u32 i = 0; d->mask && i <= d->mask; i++) if (d->k[i]) { u32 x = (u32)((u64)d->k[i] >> 4) * 0x9e3779b1u & q; while (k[x]) x = (x + 1) & q; k[x] = d->k[i]; v[x] = d->v[i]; } d->k = k; d->v = v; d->mask = q; } // bảng cũ bỏ lại: đọc luôn giữ khoá nên cũng không ai cần
    u32 x = (u32)((u64)c >> 4) * 0x9e3779b1u & d->mask; while (d->k[x] && d->k[x] != c) x = (x + 1) & d->mask;
    if (!d->k[x]) {
        cls_members(c); cls_statics(c); Class *n = perm(sizeof *n); *n = *c; n->init = n->has_cctor ? 0 : 2; n->init_owner = 0; n->init_exc = NULL; n->shadow = true; n->next_static = NULL; extern void static_link(Class *);
        if (c->statics_size) { n->statics = perm(c->statics_size); if (c == K.string) memcpy(n->statics, c->statics, c->statics_size); static_link(n); } d->v[x] = n; d->k[x] = c; d->n++;
    }
    Class *r = d->v[x]; UNLOCK(); return r;
}
int dom_cur(void) { return clr_self && clr_self->dom ? clr_self->dom->id : 0; }
Dom *clr_doms(void); Dom *clr_doms(void) { return doms; }
static Dom *dom_id(int id) { for (Dom *d = doms; d; d = d->next) if (d->id == id) return d; return NULL; }
static Dom *dom_of(ClrThread *t, Object *ad) { if (!ad) return t->dom; Dom *d = FLD(ad, fld_off(K.appdomain, "_mono_app_domain"), Dom *); return d; }
void dom_boot(Object *ad); void dom_boot(Object *ad) { ad0 = ad; gc_root(&ad0); }
Object *dom_ad(ClrThread *t); Object *dom_ad(ClrThread *t) { return t->dom ? t->dom->ad : ad0; }
static _Noreturn void unloaded(ClrThread *t) { clr_throw_new(t, "System", "AppDomainUnloadedException", "Attempted to access an unloaded AppDomain."); }
static void enter(ClrThread *t, Dom *d, void *r) { if (d && d->dead) unloaded(t); Object *old = dom_ad(t); t->dom = d; RET(Object *, old); }
extern const char *image_app_dir(void); extern Image *image_peek(const char *path);
void px_startup(Image *im); void px_startup(Image *im) { // gọi trước khi chạy dòng mã .NET đầu tiên: chương trình hay thư viện cạnh nó có tạo AppDomain không
    const char *e = getenv("VIGIL_CLR_DOMAINS"); if (e) px_mode = *e == '1'; (void)im;
    if (!px_mode && !e) { const char *dir = image_app_dir(); DIR *g = *dir ? opendir(dir) : NULL; int left = 200; if (g) { for (struct dirent *f; !px_mode && left && (f = readdir(g));) { const char *x = strrchr(f->d_name, '.'); if (!x || strcasecmp(x, ".dll")) continue; left--; char p[2048]; snprintf(p, sizeof p, "%s/%s", dir, f->d_name); image_peek(p); } closedir(g); } }
    px_dom = px_mode;
}
IC(dm_create) {
    String *volatile name = A(String *, 0); Object *volatile info = A(Object *, 1); if (!px_dom) clr_unsupported("AppDomain.CreateDomain gọi từ thư viện nạp muộn");
    Dom *d = perm(sizeof *d); Object *volatile ad = obj_new(t, K.appdomain); FLD(ad, fld_off(K.appdomain, "_mono_app_domain"), Dom *) = d; d->ad = ad; d->setup = info; d->name = str_c(name); gc_root(&d->ad); gc_root(&d->setup); gc_root(&d->data);
    char *base = NULL, *bin = NULL; if (info) { Class *c = ((Object *)info)->cls; base = str_c(FLD(info, fld_off(c, "application_base"), String *)); bin = str_c(FLD(info, fld_off(c, "private_bin_path"), String *)); }
    if (base) { char h[4096]; if (!strncasecmp(base, "file:///", 8)) memmove(base, base + 8, strlen(base) - 7); if (path_host(base, h, sizeof h)) { size_t n = strlen(h); while (n > 1 && h[n - 1] == '/') h[--n] = 0; d->dirs[d->ndirs++] = perm_str(h); } if (bin) for (char *q = bin, *e; *q && d->ndirs < 8; q = *e ? e + 1 : e) { for (e = q; *e && *e != ';'; e++); char w[2048]; snprintf(w, sizeof w, (*q && q[1] == ':') ? "%.0s%.*s" : "%s\\%.*s", base, (int)(e - q), q); if (e > q && path_host(w, h, sizeof h)) d->dirs[d->ndirs++] = perm_str(h); } } free(base); free(bin);
    pthread_mutex_lock(&dom_m); d->id = ++ndom + 1; Dom **p = &doms; while (*p) p = &(*p)->next; __atomic_store_n(p, d, __ATOMIC_RELEASE); pthread_mutex_unlock(&dom_m); RET(Object *, ad);
}
IC(dm_cur) { RET(Object *, dom_ad(t)); } IC(dm_root) { RET(Object *, ad0); }
IC(dm_set) { Object *o = A(Object *, 0); enter(t, dom_of(t, o), r); }
IC(dm_setid) { const i32 id = A(i32, 0); Dom *d = dom_id(id); if (id > 1 && !d) unloaded(t); enter(t, d, r); }
IC(dm_push) { Object *o = A(Object *, 0); Dom *d = dom_of(t, o); if (d && d->dead) unloaded(t); } IC(dm_pushid) { const i32 id = A(i32, 0); Dom *d = dom_id(id); if (id > 1 && (!d || d->dead)) unloaded(t); } IC(dm_pop) { (void)a; }
IC(dm_id) { RET(i32, t->dom ? t->dom->id : 1); }
IC(dm_fin) { Dom *d = dom_id(A(i32, 0)); RET(i32, d && (d->dead || d->unloading)); }
IC(dm_guid) { static Object *g; LOCKED(); if (!g) { g = A(Object *, 0); gc_root(&g); } UNLOCK(); RET(Object *, g); }
IC(dm_unload) {
    const i32 id = A(i32, 0); Dom *d = dom_id(id); if (!d) clr_throw_new(t, "System", "CannotUnloadAppDomainException", "The default appdomain can not be unloaded."); if (d->dead || d->unloading) unloaded(t); d->unloading = true;
    Dom *const back = t->dom; t->dom = d; Object *e = clr_invoke_catch(t, cls_method(K.appdomain, "DoDomainUnload", 0), (u64[]){ (u64)d->ad }, NULL); t->dom = back; (void)e;
    extern void clr_abort_domain(ClrThread *t, Dom *d); clr_abort_domain(t, d);
    d->dead = true; extern Class *clr_static_list(void); LOCKED(); for (Class *c = clr_static_list(); c; c = c->next_static) if (c->im && !c->im->corlib && c->im->dom == d->id) c->nsrefs = 0; for (u32 i = 0; d->mask && i <= d->mask; i++) if (d->k[i]) d->v[i]->nsrefs = 0; UNLOCK(); d->data = NULL; if (back == d) unloaded(t);
}
IC(dm_name) { Dom *d = dom_of(t, A(Object *, 0)); extern void ad_name0(ClrThread *, u8 *, void *); if (!d) { ad_name0(t, a, r); return; } RET(String *, str_utf8(t, d->name)); }
#define AD(n) "System.AppDomain::" n
static Class *cad_type(ClrThread *t, Object *s) { char *n = s ? str_c((String *)s) : NULL; Class *c = n ? type_by_name(t, n, NULL, false, true) : NULL; if (!c) { te(t); char b[600]; snprintf(b, sizeof b, "%s", n ? n : ""); free(n); clr_throw_new(t, "System", "TypeLoadException", "Could not load type '%s'.", b); } free(n); return c; }
IC(cad_resolve) { // CADMethodRef.Resolve của mscorlib tìm theo tên và tham số nên nhầm M() với M<T>(); .NET gửi đúng phương thức
    Object *o = A(Object *, 0); Class *k = o->cls; Array *pn = FLD(o, fld_off(k, "param_names"), Array *), *gn = FLD(o, fld_off(k, "generic_arg_names"), Array *); const bool ctor = FLD(o, fld_off(k, "ctor"), u8);
    Class *c = cad_type(t, FLD(o, fld_off(k, "typeName"), Object *)), *pt[64], *gt[32]; const u32 np = pn ? (u32)pn->len : 0, ng = gn ? (u32)gn->len : 0; if (np > 64 || ng > 32) clr_unsupported("quá nhiều tham số qua AppDomain");
    for (u32 i = 0; i < np; i++) pt[i] = cad_type(t, ARR(pn, Object *)[i]); for (u32 i = 0; i < ng; i++) gt[i] = cad_type(t, ARR(gn, Object *)[i]);
    char *n = ctor ? strdup(".ctor") : str_c(FLD(o, fld_off(k, "methodName"), String *)); Method *got = NULL;
    for (Class *q = c; q && !got; q = ctor ? NULL : q->parent) { cls_members(q); for (u32 i = 0; i < q->nmethods && !got; i++) { Method *m = &q->methods[i]; if (!m->hasthis || m->ngargs != ng || strcmp(m->name, n)) continue; if (ng) m = mth_inst(m, gt, ng); if (!m) continue; mth_sig(m); bool ok = m->nparams == np; for (u32 x = 0; ok && x < np; x++) ok = type_same(m->params[x], pt[x]); if (ok) got = m; } }
    if (!got) { char b[300], e[500]; snprintf(b, sizeof b, "%s", n); free(n); te(t); clr_throw_new(t, "System.Runtime.Remoting", "RemotingException", "Method '%s' not found in type '%s'", b, cls_fullname(c, e, sizeof e, 0)); }
    free(n); te(t); RET(Object *, method_object(t, got, NULL));
}
const IcEnt ic_domain[] = {
    { "+System.Runtime.Remoting.Messaging.CADMethodRef::Resolve()", cad_resolve },
    { "System.Runtime.Remoting.Contexts.Context::RegisterContext", dm_pop }, { "System.Runtime.Remoting.Contexts.Context::ReleaseContext", dm_pop },
    { AD("createDomain"), dm_create }, { AD("getCurDomain"), dm_cur }, { AD("getRootDomain"), dm_root }, { AD("InternalSetDomain"), dm_set }, { AD("InternalSetDomainByID"), dm_setid }, { AD("InternalPushDomainRef"), dm_push }, { AD("InternalPushDomainRefByID"), dm_pushid }, { AD("InternalPopDomainRef"), dm_pop },
    { AD("InternalIsFinalizingForUnload"), dm_fin }, { AD("InternalGetProcessGuid"), dm_guid }, { AD("InternalUnload"), dm_unload }, { AD("getFriendlyName"), dm_name }, { "System.Threading.Thread::GetDomainID", dm_id },
    { NULL, NULL } };
bool px_same(ClrThread *t, Object *o, Object *x) { return px_near(t, o) == x; }
