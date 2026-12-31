// COM viết bằng C: bảng hàm mà mã Windows gọi được, lớp tích hợp, xưởng lớp, và ole32, oleaut32.
#define _GNU_SOURCE
#include "nt_ext.h"
#include "nt_thieu.h"
#include <errno.h>
#include <sys/socket.h>
#include <stddef.h>
#include <fcntl.h>
#include <math.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

u64 native_stub(const char *dll, const char *name, ApiFn fn); // run.c

#define UNUSED __attribute__((unused))
#define F(n) static u64 f_##n(Cpu *c UNUSED)
#define LOCK(m) pthread_mutex_lock(&(m))
#define UNLOCK(m) pthread_mutex_unlock(&(m))
static u32 rd32(const u8 *p) { u32 v; memcpy(&v, p, 4); return v; }
#define MUTEX(m) static pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER

enum { S_OK = 0, S_FALSE = 1 };
#define E_NOTIMPL 0x80004001u
#define E_NOINTERFACE 0x80004002u
#define E_POINTER 0x80004003u
#define E_FAIL 0x80004005u
#define E_UNEXPECTED 0x8000FFFFu
#define E_OUTOFMEMORY 0x8007000Eu
#define E_INVALIDARG 0x80070057u
#define CO_E_NOTINITIALIZED 0x800401F0u
#define CO_E_CLASSSTRING 0x800401F3u
#define REGDB_E_CLASSNOTREG 0x80040154u
#define CLASS_E_NOAGGREGATION 0x80040110u

static const Guid IID_IUnknown = { 0x00000000, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } };
static const Guid IID_IClassFactory = { 0x00000001, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } };

static void guid_text(const Guid *g, char *o);
static u32 missing_iid(const Guid *iid) {
    if (opt_on(OPT_MISSING) && iid) {
        char t[40]; guid_text(iid, t); missing_event(&self->cpu, "IID", t);
    }
    return E_NOINTERFACE;
}

// ======== bảng hàm ========

typedef struct VTable { struct VTable *next; const ApiFn *fn; int n; char iface[40]; u64 at[]; } VTable;
static VTable *vtables;
MUTEX(vt_mu);
// fn có thể nằm trong bảng static của người gọi: cùng bảng, cùng tên thì trả lại bảng cũ. Ô NULL là hàm trả E_NOTIMPL.
F(not_impl) { log_api("COM: E_NOTIMPL"); return E_NOTIMPL; }
u64 com_vtable(const char *iface, const ApiFn *fn, int n) {
    LOCK(vt_mu);
    for (VTable *v = vtables; v; v = v->next) if (v->fn == fn && v->n == n && !strcmp(v->iface, iface)) { UNLOCK(vt_mu); return (u64)v->at; }
    VTable *v = malloc(sizeof *v + 8 * (size_t)n);
    char *names = malloc(8 * (size_t)n);
    if (!v || !names) die("hết bộ nhớ cho bảng COM");
    v->fn = fn; v->n = n; snprintf(v->iface, sizeof v->iface, "%s", iface);
    for (int i = 0; i < n; i++) { snprintf(names + 8 * i, 8, "%u", (u32)i & 0xffff); v->at[i] = native_stub(v->iface, names + 8 * i, fn[i] ? fn[i] : f_not_impl); }
    v->next = vtables; vtables = v;
    UNLOCK(vt_mu);
    return (u64)v->at;
}

const char *com_vtable_name(u64 at); // tên giao diện của một bảng hàm do engine dựng, NULL nếu không phải
const char *com_vtable_name(u64 at) {
    const char *name = NULL;
    LOCK(vt_mu);
    for (VTable *v = vtables; v && !name; v = v->next) if ((u64)v->at == at) name = v->iface;
    UNLOCK(vt_mu);
    return name;
}

u32 com_call(void *object, int slot, int n, const u64 *arg) {
    u64 a[16] = { (u64)object };
    if (!object || !self || n > 15) return E_FAIL;
    if (n > 0) memcpy(a + 1, arg, (size_t)n * 8);
    return (u32)guest_call(&self->cpu, (*(u64 **)object)[slot], n + 1, a);
}
static u32 com_qi(void *o, const Guid *iid, void **out) { u64 a[2] = { (u64)iid, (u64)out }; return com_call(o, 0, 2, a); }
static u32 com_addref(void *o) { return o ? com_call(o, 1, 0, NULL) : 0; }
static u32 com_release(void *o) { return o ? com_call(o, 2, 0, NULL) : 0; }

// ======== lớp tích hợp và xưởng lớp ========

typedef struct { Guid id; ComCreate create; } ComClass;
static ComClass classes[256]; static int class_n;
MUTEX(class_mu);
void com_register(const Guid *clsid, ComCreate create) { // gọi được cả từ hàm constructor, trước main
    LOCK(class_mu);
    int i = 0; while (i < class_n && !guid_eq(&classes[i].id, clsid)) i++;
    if (i == (int)(sizeof classes / sizeof *classes)) die("quá nhiều lớp COM");
    classes[i] = (ComClass){ *clsid, create };
    if (i == class_n) class_n++;
    UNLOCK(class_mu);
}
static ComCreate class_find(const Guid *id) {
    ComCreate f = NULL;
    LOCK(class_mu); for (int i = 0; i < class_n; i++) if (guid_eq(&classes[i].id, id)) f = classes[i].create; UNLOCK(class_mu);
    return f;
}

typedef struct { u64 vt; _Atomic u32 ref; ComCreate create; } Factory;
F(fac_qi) {
    const Guid *g = P(Guid, 1); u64 *o = P(u64, 2);
    if (!o) return E_POINTER;
    if (!guid_eq(g, &IID_IUnknown) && !guid_eq(g, &IID_IClassFactory)) { *o = 0; return missing_iid(g); }
    atomic_fetch_add(&P(Factory, 0)->ref, 1); *o = arg(c, 0); return S_OK;
}
F(fac_addref) { return atomic_fetch_add(&P(Factory, 0)->ref, 1) + 1; }
F(fac_release) { Factory *f = P(Factory, 0); u32 n = atomic_fetch_sub(&f->ref, 1) - 1; if (!n) free(f); return n; }
F(fac_create) {
    u64 *o = P(u64, 3);
    if (!o) return E_POINTER;
    *o = 0;
    if (arg(c, 1)) return CLASS_E_NOAGGREGATION;
    u32 hr = P(Factory, 0)->create(P(Guid, 2), (void **)o);
    return hr == E_NOINTERFACE ? missing_iid(P(Guid, 2)) : hr;
}
F(fac_lock) { return S_OK; }
static u32 factory_new(ComCreate create, const Guid *iid, u64 *out) {
    static const ApiFn fn[] = { f_fac_qi, f_fac_addref, f_fac_release, f_fac_create, f_fac_lock };
    if (!guid_eq(iid, &IID_IUnknown) && !guid_eq(iid, &IID_IClassFactory)) return missing_iid(iid);
    Factory *f = calloc(1, sizeof *f);
    if (!f) return E_OUTOFMEMORY;
    f->vt = com_vtable("IClassFactory", fn, 5); atomic_init(&f->ref, 1); f->create = create;
    *out = (u64)f; return S_OK;
}

// Lớp do chính chương trình đăng ký bằng CoRegisterClassObject
typedef struct Reg { struct Reg *next; Guid id; void *factory; u32 cookie, flags,context; int fd; _Atomic u32 refs; } Reg;
static int endpoint(u32,const Guid *,bool);
static u32 local_server(const Guid *,const Guid *,u64 *);
static void reg_put(Reg *r) {
    if (atomic_fetch_sub(&r->refs,1)==1) { com_release(r->factory); free(r); }
}
static Reg *regs; static u32 next_cookie = 1;
F(CoRegisterClassObject) {
    if (!arg(c,0) || !arg(c, 1) || !arg(c, 4)) return E_INVALIDARG;
    Reg *r = calloc(1, sizeof *r); if (!r) return E_OUTOFMEMORY;
    r->id = *P(Guid, 0); r->factory = P(void, 1); r->flags = U32(3);
    atomic_init(&r->refs,1);
    r->context=U32(2) | ((U32(3)&1)?1:0);
    r->fd=-1;
    if ((r->context&4) && (r->fd=endpoint(0,&r->id,true))<0) { free(r); return 0x800401fbu; }
    com_addref(r->factory);
    LOCK(class_mu); r->cookie = next_cookie++; r->next = regs; regs = r; UNLOCK(class_mu);
    *P(u32, 4) = r->cookie; return S_OK;
}
F(CoRevokeClassObject) {
    Reg *hit = NULL;
    LOCK(class_mu); for (Reg **p = &regs; *p; p = &(*p)->next) if ((*p)->cookie == U32(0)) { hit = *p; *p = hit->next; break; } UNLOCK(class_mu);
    if (!hit) return U32(0) && U32(0) < next_cookie ? S_OK : E_INVALIDARG; // số đã thu hồi rồi thì Windows vẫn báo thành công
    if (hit->fd>=0) shutdown(hit->fd,SHUT_RDWR);
    reg_put(hit); return S_OK;
}
static void suspend_classes(bool pause) {
    LOCK(class_mu);
    for (Reg *r=regs;r;r=r->next) if (pause) r->flags|=4; else r->flags&=~4u;
    UNLOCK(class_mu);
}
F(CoResumeClassObjects) { suspend_classes(false); return S_OK; }
F(CoSuspendClassObjects) { suspend_classes(true); return S_OK; }

static _Atomic u32 com_security;                        // khác 0: mức bảo mật của tiến trình đã chốt
static u32 class_object(u32 ctx,const Guid *id, const Guid *iid, u64 *out) {
    *out = 0;
    ComCreate make = (ctx&3)?class_find(id):NULL;
    if (make) return factory_new(make, iid, out);
    Reg *f=NULL;
    LOCK(class_mu);
    for (Reg *r=regs;r && !f;r=r->next) if (!(r->flags&4) && (ctx&r->context) && guid_eq(&r->id,id)) {
        f=r; atomic_fetch_add(&f->refs,1);
    }
    UNLOCK(class_mu);
    if (f) { u32 hr=com_qi(f->factory,iid,(void **)out); reg_put(f); return hr; }
    char t[40], p[100]; guid_text(id, t); snprintf(p, sizeof(p), "0 CLSID\\%s\\InprocServer32", t);
    char *dll = (ctx&3)?reg_text(p, NULL):NULL; // DLL mà trình cài đặt đã ghi vào HKCR
    if (dll) {
        u64 a = (u64)dll, h = guest_call(&self->cpu, api_address("kernel32", "LoadLibraryA"), 1, &a); free(dll);
        u64 b[2] = { h, (u64)"DllGetClassObject" }, get = h ? guest_call(&self->cpu, api_address("kernel32", "GetProcAddress"), 2, b) : 0;
        if (!get) return 0x800401F8u; // CO_E_DLLNOTFOUND
        u64 k[3] = { (u64)id, (u64)iid, (u64)out }; return (u32)guest_call(&self->cpu, get, 3, k);
    }
    if (ctx & 0x14) atomic_fetch_or(&com_security, 1); // hỏi tới máy chủ ngoài tiến trình là COM tự chốt mức bảo mật mặc định
    if (ctx&4) return local_server(id,iid,out);
    if (opt_on(OPT_MISSING)) missing_event(&self->cpu, "CLSID", t);
    log_api("lớp COM %s chưa có", t);
    return REGDB_E_CLASSNOTREG;
}
static bool com_never(void);
static u32 create_instance(u32 ctx,const Guid *id, u64 outer, const Guid *iid, u64 *out) {
    if (!out) return E_INVALIDARG;
    *out = 0;
    if (com_never()) return CO_E_NOTINITIALIZED;
    ComCreate make = (ctx&3)?class_find(id):NULL;
    if (make) {
        u32 hr = outer ? CLASS_E_NOAGGREGATION : make(iid, (void **)out);
        return hr == E_NOINTERFACE ? missing_iid(iid) : hr;
    }
    u64 f; u32 r = class_object(ctx,id, &IID_IClassFactory, &f);
    if (r) return r;
    u64 a[3] = { outer, (u64)iid, (u64)out };
    r = com_call((void *)f, 3, 3, a);
    com_release((void *)f);
    return r;
}
F(CoCreateInstance) { return create_instance(U32(2),P(Guid, 0), arg(c, 1), P(Guid, 3), P(u64, 4)); }
F(CoGetClassObject) { return P(u64, 4) ? class_object(U32(1),P(Guid, 0), P(Guid, 3), P(u64, 4)) : E_POINTER; }
typedef struct { const Guid *iid; void *itf; u32 hr, pad; } MultiQi;
F(CoCreateInstanceEx) {
    u32 n = U32(4), good = 0; MultiQi *q = P(MultiQi, 5); u64 o;
    if (!n || !q) return E_INVALIDARG;
    u32 r = create_instance(U32(2),P(Guid, 0), arg(c, 1), &IID_IUnknown, &o);
    for (u32 i = 0; i < n; i++) { q[i].itf = NULL; q[i].hr = r ? r : com_qi((void *)o, q[i].iid, &q[i].itf); good += !q[i].hr; }
    if (r) return r;
    com_release((void *)o);
    return good == n ? S_OK : good ? 0x00080012u : E_NOINTERFACE;
}

// ======== khởi tạo, bộ nhớ ========

static __thread u32 com_init; static __thread bool com_mta; static _Atomic u32 mta_users;
// Lu?ng STA ??u ti?n l? MAINSTA. M?t MTA t?n t?i cho c? ti?n tr?nh.
static _Atomic u32 main_sta;
static __thread bool com_main; static __thread u32 ole_init;
static _Atomic bool com_ever; // đã có ai vào căn hộ nào chưa. Nhiều DLL của Windows tự mở MTA ngầm, nên chỉ chắc là chưa khởi tạo khi chưa ai gọi
static bool com_never(void) { return !atomic_load(&com_ever) && !atomic_load(&mta_users); }
void vigil_com_started(void); // hệ con tự mở MTA ngầm (Media Foundation) gọi hàm này
void vigil_com_started(void) { atomic_store(&com_ever, true); }
static u64 apartment_enter(bool mta) {
    atomic_store(&com_ever, true);
    if (com_init && mta != com_mta) return 0x80010106u;
    if (com_init++) return S_FALSE;
    com_mta = mta;
    if (mta) atomic_fetch_add(&mta_users, 1);
    else {
        u32 empty = 0;
        com_main = atomic_compare_exchange_strong(&main_sta, &empty, self->id);
    }
    return S_OK;
}
void vigil_com_thread_done(void);
void vigil_com_thread_done(void) {
    if (!com_init) return;
    if (com_mta) atomic_fetch_sub(&mta_users, 1);
    if (com_main) atomic_store(&main_sta, 0);
    com_main = com_mta = false;
    com_init = 0; ole_init = 0;
}
F(CoInitializeEx) { return arg(c, 0) ? E_INVALIDARG : apartment_enter(!(U32(1) & 2)); }
F(CoInitialize) { return arg(c, 0) ? E_INVALIDARG : apartment_enter(false); }
F(CoUninitialize) {
    if (com_init == 1) vigil_com_thread_done();
    else if (com_init) com_init--;
    return 0;
}
F(OleInitialize) { u32 e = (u32)f_CoInitialize(c); return (i32)e < 0 ? e : ole_init++ ? S_FALSE : S_OK; } // S_FALSE là OLE đã có, không phải COM đã có
F(OleUninitialize) { if (!ole_init) return 0; ole_init--; return f_CoUninitialize(c); }
F(CoInitializeSecurity) {
    if (com_security) return 0x80010119u; // RPC_E_TOO_LATE
    if (I32(1) < -1 || (I32(1) > 0 && !arg(c, 2)) || arg(c, 3) || arg(c, 8) ||
        U32(4) > 6 || U32(5) > 4) return E_INVALIDARG;
    if (arg(c, 0) || I32(1) > 0 || arg(c, 6) || U32(7)) return E_NOTIMPL;
    u32 empty = 0, flags = 1 | (U32(4) << 8) | (U32(5) << 16);
    return atomic_compare_exchange_strong(&com_security, &empty, flags) ? S_OK : 0x80010119u;
}
F(CoGetApartmentType) {
    if (!arg(c, 0) || !arg(c, 1)) return E_POINTER;
    if (!com_init && !atomic_load(&mta_users)) return CO_E_NOTINITIALIZED;
    *P(u32, 0) = !com_init || com_mta ? 1 : com_main ? 3 : 0;
    *P(u32, 1) = com_init ? 0 : 1;
    return S_OK;
}
F(CoTaskMemAlloc) { return (u64)proc_alloc(arg(c, 0), false); }
F(CoTaskMemFree) { proc_free(P(void, 0)); return 0; }
F(CoTaskMemRealloc) { if (!arg(c, 0)) return (u64)proc_alloc(arg(c, 1), false); if (!arg(c, 1)) { proc_free(P(void, 0)); return 0; } return (u64)proc_realloc(P(void, 0), arg(c, 1)); }


// ======== ole32: GUID, ProgID, tên ========

static void guid_text(const Guid *g, char *o) { sprintf(o, "{%08X-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X}", g->a, g->b, g->c, g->d[0], g->d[1], g->d[2], g->d[3], g->d[4], g->d[5], g->d[6], g->d[7]); }
static bool guid_parse(const char *s, Guid *g) { // có hay không có ngoặc nhọn
    unsigned a, b, d, e[8]; int n = 0;
    bool brace = *s == '{';
    if (sscanf(s + brace, "%8x-%4x-%4x-%2x%2x-%2x%2x%2x%2x%2x%2x%n", &a, &b, &d, e, e + 1, e + 2, e + 3, e + 4, e + 5, e + 6, e + 7, &n) != 11 || n != 36 || (brace ? s[37] != '}' || s[38] : s[36])) return false;
    g->a = a; g->b = (u16)b; g->c = (u16)d; for (int i = 0; i < 8; i++) g->d[i] = (u8)e[i];
    return true;
}
F(StringFromGUID2) { char t[40]; if (I32(2) < 39) return 0; guid_text(P(Guid, 0), t); a2w(t, -1, P(u16, 1), 39); return 39; }
static u16 *task_text(const char *s) { size_t n = a2w(s, -1, NULL, 0); u16 *o = proc_alloc((n + 1) * 2, false); if (o) a2w(s, -1, o, n + 1); return o; }
F(StringFromCLSID) { char t[40]; guid_text(P(Guid, 0), t); return (*P(u64, 1) = (u64)task_text(t)) ? S_OK : E_OUTOFMEMORY; }
#define f_StringFromIID f_StringFromCLSID
static const Guid xml_classes[] = {
    {0xf6d90f11,0x9c73,0x11d3,{0xb3,0x2e,0,0xc0,0x4f,0x99,0x0b,0xb4}},
    {0x2933bf90,0x7b36,0x11d2,{0xb2,0x0e,0,0xc0,0x4f,0x98,0x3e,0x60}}
};
static u32 clsid_from_progid(const char *s, Guid *g) {
    char p[600]; snprintf(p, sizeof(p), "0 %s\\CLSID", s);
    char *t = strlen(s) < 500 ? reg_text(p, NULL) : NULL; bool ok = t && guid_parse(t, g); free(t);
    if (!ok && (!strcasecmp(s,"Msxml2.DOMDocument") || !strcasecmp(s,"MSXML.DOMDocument"))) {
        *g = xml_classes[strcasecmp(s,"Msxml2.DOMDocument") != 0];
        return S_OK;
    }
    if (!ok) memset(g,0,sizeof *g);
    return ok ? S_OK : CO_E_CLASSSTRING;
}
F(CLSIDFromProgID) { char s[600]; if (!arg(c, 0) || !arg(c, 1)) return E_INVALIDARG; w2a(P(u16, 0), -1, s, sizeof(s)); return clsid_from_progid(s, P(Guid, 1)); }
#define f_CLSIDFromProgIDEx f_CLSIDFromProgID
static bool hex_run(const u16 **p, int n, u32 *v) { *v = 0; for (; n; n--, ++*p) { u32 h = **p, d = h - '0' < 10 ? h - '0' : (h | 32) - 'a' < 6 ? (h | 32) - 'a' + 10 : 16; if (d > 15) return false; *v = *v << 4 | d; } return true; }
static bool guid_fill(const u16 *p, Guid *g) { // "{...}": ghi dần từng phần như Windows, chữ sai giữa chừng vẫn để lại phần đã đọc
    static const u8 dash[8] = { 1, 0, 1 };
    u32 v; bool ok;
    p++;
    ok = hex_run(&p, 8, &v); g->a = ok ? v : 0; if (!ok || *p++ != '-') return false;
    if (!hex_run(&p, 4, &v)) return false;
    g->b = (u16)v; if (*p++ != '-' || !hex_run(&p, 4, &v)) return false;
    g->c = (u16)v;
    for (int i = 0; i < 8; i++) { if (dash[i] && *p++ != '-') return false; if (!hex_run(&p, 2, &v)) return false; g->d[i] = (u8)v; }
    return *p == '}' && !p[1];
}
F(CLSIDFromString) {
    char s[600]; Guid *g = P(Guid, 1); const u16 *w = P(u16, 0); if (!g) return E_INVALIDARG;
    if (!w) { memset(g, 0, 16); return S_OK; }
    if (!*w) return CO_E_CLASSSTRING;
    if (*w == '{') return guid_fill(w, g) ? S_OK : CO_E_CLASSSTRING;
    w2a(w, -1, s, sizeof(s)); return clsid_from_progid(s, g);
}
F(IIDFromString) { // sai độ dài là tham số sai, đúng độ dài mà sai chữ mới là CO_E_IIDSTRING
    Guid *g = P(Guid, 1); const u16 *w = P(u16, 0); if (!g) return E_INVALIDARG;
    if (!w) { memset(g, 0, 16); return S_OK; }
    if (wlen(w) != 38) return E_INVALIDARG;
    return *w == '{' && guid_fill(w, g) ? S_OK : 0x800401F4u;
}
F(ProgIDFromCLSID) { char t[40], p[100]; if (!arg(c, 1)) return E_INVALIDARG; guid_text(P(Guid, 0), t); snprintf(p, sizeof(p), "0 CLSID\\%s\\ProgID", t); char *s = reg_text(p, NULL); *P(u64, 1) = s ? (u64)task_text(s) : 0; free(s); return *P(u64, 1) ? S_OK : REGDB_E_CLASSNOTREG; }
F(IsEqualGUID) { return guid_eq(P(Guid, 0), P(Guid, 1)); }
static void guid_new(Guid *g) {
    FILE *f = fopen("/dev/urandom", "re"); if (!f || fread(g, 16, 1, f) != 1) { struct timespec t; clock_gettime(CLOCK_REALTIME, &t); static _Atomic u32 n; g->a = (u32)t.tv_nsec; g->b = (u16)t.tv_sec; memcpy(g->d, &t.tv_sec, 8); g->d[7] ^= (u8)atomic_fetch_add(&n, 1); }
    if (f) fclose(f);
    g->c = (u16)((g->c & 0xfff) | 0x4000); g->d[0] = (u8)((g->d[0] & 0x3f) | 0x80);
}
F(CoCreateGuid) { if (!arg(c, 0)) return E_INVALIDARG; guid_new(P(Guid, 0)); return S_OK; }

// rpcrt4: phần UUID mà rất nhiều chương trình nhập
F(UuidCreate) { guid_new(P(Guid, 0)); return 0; }
#define f_UuidCreateSequential f_UuidCreate
F(UuidCreateNil) { memset(P(void, 0), 0, 16); return 0; }
F(UuidIsNil) { static const Guid z; if (P(u32, 1)) *P(u32, 1) = 0; return !arg(c, 0) || guid_eq(P(Guid, 0), &z); }
F(UuidEqual) { static const Guid z; const Guid *a = arg(c, 0) ? P(Guid, 0) : &z, *b = arg(c, 1) ? P(Guid, 1) : &z; if (P(u32, 2)) *P(u32, 2) = 0; return guid_eq(a, b); }
F(UuidCompare) { static const Guid z; const Guid *a = arg(c, 0) ? P(Guid, 0) : &z, *b = arg(c, 1) ? P(Guid, 1) : &z; if (P(u32, 2)) *P(u32, 2) = 0; int r = a->a != b->a ? a->a < b->a ? -1 : 1 : a->b != b->b ? a->b < b->b ? -1 : 1 : a->c != b->c ? a->c < b->c ? -1 : 1 : memcmp(a->d, b->d, 8); return (u32)(r < 0 ? -1 : r > 0); }
F(UuidHash) { const u16 *p = P(u16, 0); u32 h = 0; for (int i = 0; p && i < 8; i++) h = h * 31 + p[i]; if (P(u32, 1)) *P(u32, 1) = 0; return h & 0xffff; }
static void uuid_text(const Guid *g, char *o) { char t[40]; guid_text(g, t); for (int i = 0; i < 36; i++) o[i] = (char)(t[i + 1] >= 'A' && t[i + 1] <= 'F' ? t[i + 1] + 32 : t[i + 1]); o[36] = 0; }
F(UuidToStringA) { static const Guid z; char t[40], *o = proc_alloc(37, false); uuid_text(arg(c, 0) ? P(Guid, 0) : &z, t); if (!o) return 14; strcpy(o, t); *P(u64, 1) = (u64)o; return 0; }
F(UuidToStringW) { static const Guid z; char t[40]; uuid_text(arg(c, 0) ? P(Guid, 0) : &z, t); return (*P(u64, 1) = (u64)task_text(t)) ? 0 : 14; }
F(UuidFromStringA) { if (!arg(c, 0)) { memset(P(void, 1), 0, 16); return 0; } return *P(char, 0) != '{' && guid_parse(P(char, 0), P(Guid, 1)) ? 0 : 1705; }
F(UuidFromStringW) { char s[64]; if (!arg(c, 0)) { memset(P(void, 1), 0, 16); return 0; } w2a(P(u16, 0), -1, s, sizeof(s)); return *s != '{' && guid_parse(s, P(Guid, 1)) ? 0 : 1705; }
F(RpcStringFreeA) { if (P(u64, 0)) { proc_free(*P(void *, 0)); *P(u64, 0) = 0; } return 0; }
#define f_RpcStringFreeW f_RpcStringFreeA
F(I_RpcMapWin32Status) { return U32(0); }

// ======== IMalloc ========

static u64 malloc_vt;
F(mal_qi) { const Guid *g = P(Guid, 1); static const Guid imalloc = { 2, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } }; bool ok = guid_eq(g, &IID_IUnknown) || guid_eq(g, &imalloc); *P(u64, 2) = ok ? arg(c, 0) : 0; return ok ? S_OK : missing_iid(g); }
F(mal_one) { return 1; }
F(mal_alloc) { return (u64)proc_alloc(arg(c, 1), false); }
F(mal_realloc) { return !arg(c, 1) ? (u64)proc_alloc(arg(c, 2), false) : !arg(c, 2) ? (proc_free(P(void, 1)), 0) : (u64)proc_realloc(P(void, 1), arg(c, 2)); }
F(mal_free) { proc_free(P(void, 1)); return 0; }
F(mal_size) { return arg(c, 1) ? proc_size(P(void, 1)) : ~0ull; }
F(mal_mine) { return !arg(c, 1) ? ~0ull : proc_size(P(void, 1)) != ~0ull; }
F(mal_min) { return 0; }
F(CoGetMalloc) { static const ApiFn fn[] = { f_mal_qi, f_mal_one, f_mal_one, f_mal_alloc, f_mal_realloc, f_mal_free, f_mal_size, f_mal_mine, f_mal_min }; malloc_vt = com_vtable("IMalloc", fn, 9); if (!arg(c, 1)) return E_INVALIDARG; *P(u64, 1) = 0; if (U32(0) != 1) return E_INVALIDARG; *P(u64, 1) = (u64)&malloc_vt; return S_OK; }
F(CoGetMallocOnly) { c->r[RDX] = arg(c, 0); c->r[RCX] = 1; return f_CoGetMalloc(c); }

// ======== IStream: trên HGLOBAL hoặc trên tệp ========

static u64 k32(const char *fn, int n, const u64 *a) { return guest_call(&self->cpu, api_address("kernel32", fn), n, a); }
extern void *hglobal_ptr(u64 h); extern u64 hglobal_size(u64 h); // nt_core.c
typedef struct { _Atomic u32 ref; u8 *mem; u64 size; bool own; pthread_mutex_t mu; u64 h; } Glob; // h: HGLOBAL người gọi thấy; dữ liệu có thể dời chỗ nên hỏi lại mem mỗi lần          // khối nhớ mà nhiều IStream bản sao cùng dùng
typedef struct { u64 vt; _Atomic u32 ref; u32 mode; Glob *g; int fd; u64 pos; char name[260]; } Stream; // fd >= 0: tệp
static const Guid IID_IStream = { 0x0c, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } }, IID_ISequentialStream = { 0x0c733a30, 0x2a1c, 0x11ce, { 0xad, 0xe5, 0, 0xaa, 0, 0x44, 0x77, 0x3d } };
static Stream *stream_new(Glob *g, int fd);
F(st_qi) {
    const Guid *g = P(Guid, 1); u64 *o = P(u64, 2);
    if (!o) return E_POINTER;
    if (!guid_eq(g, &IID_IUnknown) && !guid_eq(g, &IID_IStream) && !guid_eq(g, &IID_ISequentialStream)) { *o = 0; return missing_iid(g); }
    atomic_fetch_add(&P(Stream, 0)->ref, 1); *o = arg(c, 0); return S_OK;
}
F(st_addref) { return atomic_fetch_add(&P(Stream, 0)->ref, 1) + 1; }
F(st_release) {
    Stream *s = P(Stream, 0); u32 n = atomic_fetch_sub(&s->ref, 1) - 1;
    if (n) return n;
    if (s->fd >= 0) close(s->fd);
    if (s->g && atomic_fetch_sub(&s->g->ref, 1) == 1) { if (s->g->own) { if (s->g->h) k32("GlobalFree", 1, &s->g->h); else proc_free(s->g->mem); } pthread_mutex_destroy(&s->g->mu); free(s->g); }
    free(s); return 0;
}
static u32 st_read(Stream *s, void *buf, u32 n, u32 *got) {
    ssize_t r = 0;
    if (s->fd >= 0) { u32 k = 0; while (k < n && (r = pread(s->fd, (u8 *)buf + k, n - k, (off_t)(s->pos + k))) > 0) k += (u32)r; n = k; }
    else { LOCK(s->g->mu); if (s->g->h) s->g->mem = hglobal_ptr(s->g->h); u64 left = s->pos < s->g->size ? s->g->size - s->pos : 0; if (n > left) n = (u32)left; if (n) memcpy(buf, s->g->mem + s->pos, n); UNLOCK(s->g->mu); }
    s->pos += n; *got = n;
    return r < 0 ? 0x8003001Eu : S_OK; // STG_E_READFAULT
}
static bool glob_size(Glob *g, u64 n) { // đang giữ mu
    if (g->h) {
        if (n > hglobal_size(g->h) && k32("GlobalReAlloc", 3, (u64[]){ g->h, n < 64 ? 64 : n + n / 2, 0x42 }) != g->h) return false;
        g->mem = hglobal_ptr(g->h); if (n > g->size && g->mem) memset(g->mem + g->size, 0, n - g->size);
        g->size = n; return true;
    }
    if (n > proc_size(g->mem) || proc_size(g->mem) == ~0ull) { u8 *m = proc_realloc(g->mem, n < 64 ? 64 : n + n / 2); if (!m) return false; memset(m + g->size, 0, proc_size(m) - g->size); g->mem = m; }
    if (n > g->size) memset(g->mem + g->size, 0, n - g->size);
    g->size = n; return true;
}
static u32 st_write(Stream *s, const void *buf, u32 n, u32 *put) {
    *put = 0;
    if (s->fd >= 0) { if (!(s->mode & 3)) return 0x80030005u; ssize_t r = pwrite(s->fd, buf, n, (off_t)s->pos); if (r < 0) return 0x8003001Du; n = (u32)r; }
    else { LOCK(s->g->mu); if (s->g->h) s->g->mem = hglobal_ptr(s->g->h); bool ok = s->pos + n <= s->g->size || glob_size(s->g, s->pos + n); if (ok && n) memcpy(s->g->mem + s->pos, buf, n); UNLOCK(s->g->mu); if (!ok) return 0x80030070u; }
    s->pos += n; *put = n; return S_OK;
}
F(st_read_) { u32 n; if (!arg(c, 1)) return P(Stream, 0)->fd < 0 ? E_INVALIDARG : 0x80030009u; u32 r = st_read(P(Stream, 0), P(void, 1), U32(2), &n); if (P(u32, 3)) *P(u32, 3) = n; return r ? r : S_OK; }
F(st_write_) { u32 n; if (!arg(c, 1)) return 0x80030009u; u32 r = st_write(P(Stream, 0), P(void, 1), U32(2), &n); if (P(u32, 3)) *P(u32, 3) = n; return r; }
static u64 st_len(Stream *s) { struct stat t; return s->fd < 0 ? s->g->size : fstat(s->fd, &t) ? 0 : (u64)t.st_size; }
F(st_seek) {
    Stream *s = P(Stream, 0); i64 d = (i64)arg(c, 1); u32 how = U32(2); if (how > 2) return 0x80030019u;
    i64 to = how == 0 ? d : how == 1 ? (i64)s->pos + d : (i64)st_len(s) + d; if (to < 0) return 0x80030019u; // STG_E_SEEKERROR
    s->pos = (u64)to; if (P(u64, 3)) *P(u64, 3) = s->pos;
    return S_OK;
}
F(st_setsize) { Stream *s = P(Stream, 0); u64 n = arg(c, 1); if (s->fd >= 0) return ftruncate(s->fd, (off_t)n) ? 0x80030005u : S_OK; if (n > 1ull << 31) return 0x80030070u; LOCK(s->g->mu); bool ok = glob_size(s->g, n); UNLOCK(s->g->mu); return ok ? S_OK : E_OUTOFMEMORY; }
F(st_copyto) {
    Stream *s = P(Stream, 0); void *to = P(void, 1); u64 n = arg(c, 2), rd = 0, wr = 0, *a = P(u64, 3), *b = P(u64, 4); u32 e = S_OK, got, put; u8 *t = malloc(65536);
    if (!t) return E_OUTOFMEMORY;
    if (!to) { free(t); return 0x80030009u; }
    while (n && !(e = st_read(s, t, n < 65536 ? (u32)n : 65536, &got)) && got) { u64 x[3] = { (u64)t, got, (u64)&put }; rd += got; n -= got; put = 0; e = com_call(to, 4, 3, x); wr += put; if (e || put != got) break; }
    if (a) *a = rd;
    if (b) *b = wr;
    free(t); return e;
}
F(st_ok) { return S_OK; }
F(st_nolock) { return 0x80030001u; }
F(st_stat) {
    Stream *s = P(Stream, 0); u8 *o = P(u8, 1); if (!o) return 0x80030009u; // STATSTG 80 byte
    memset(o, 0, 80); if (!(U32(2) & 1) && s->name[0]) *(u64 *)o = (u64)task_text(s->name);
    *(u32 *)(o + 8) = 2; *(u64 *)(o + 16) = st_len(s); *(u32 *)(o + 48) = s->fd >= 0 ? s->mode : 0; return S_OK;
}
F(st_clone) { Stream *s = P(Stream, 0), *n; if (!arg(c, 1)) return 0x80030009u; int fd = s->fd >= 0 ? fcntl(s->fd, F_DUPFD_CLOEXEC, 3) : -1; if (s->g) atomic_fetch_add(&s->g->ref, 1); n = stream_new(s->g, fd); n->pos = s->pos; n->mode = s->mode; strcpy(n->name, s->name); *P(u64, 1) = (u64)n; return S_OK; }
static Stream *stream_new(Glob *g, int fd) {
    static const ApiFn fn[] = { f_st_qi, f_st_addref, f_st_release, f_st_read_, f_st_write_, f_st_seek, f_st_setsize, f_st_copyto, f_st_ok, f_st_ok, f_st_nolock, f_st_nolock, f_st_stat, f_st_clone };
    Stream *s = calloc(1, sizeof(*s)); if (!s) die("hết bộ nhớ");
    s->vt = com_vtable("IStream", fn, 14); atomic_init(&s->ref, 1); s->g = g; s->fd = fd; s->mode = 2;
    return s;
}
static Stream *stream_mem(void *mem, u64 size, bool own) { Glob *g = calloc(1, sizeof(*g)); if (!g) die("hết bộ nhớ"); atomic_init(&g->ref, 1); g->mem = mem; g->size = size; g->own = own; pthread_mutex_init(&g->mu, NULL); return stream_new(g, -1); }
F(CreateStreamOnHGlobal) { u64 h = arg(c, 0); if (!arg(c, 2)) return E_INVALIDARG; if (!h) h = k32("GlobalAlloc", 2, (u64[]){ 0x42, 0 }); u64 n = hglobal_size(h); if (n == ~0ull) return E_INVALIDARG; Stream *s = stream_mem(hglobal_ptr(h), n, U32(1)); s->g->h = h; *P(u64, 2) = (u64)s; return S_OK; }
F(GetHGlobalFromStream) { Stream *s = P(Stream, 0); if (!s || !s->g || !arg(c, 1)) return E_INVALIDARG; *P(u64, 1) = s->g->h ? s->g->h : (u64)s->g->mem; return S_OK; }
F(SHCreateMemStream) { u32 n = arg(c, 0) ? U32(1) : 0; void *m = proc_alloc(n, true); if (!m) return 0; if (n) memcpy(m, P(void, 0), n); return (u64)stream_mem(m, n, true); }
static u32 stream_file(const char *name, u32 mode, bool create, u64 *out) {
    char h[4096]; *out = 0;
    if (!name || !path_host(name, h, sizeof(h))) return 0x80070003u;
    int fd = open(h, (mode & 3 ? O_RDWR : O_RDONLY) | O_CLOEXEC | (mode & 0x1000 ? O_CREAT | O_TRUNC : create ? O_CREAT : 0), 0666);
    if (fd < 0) return 0x80070000u | errno_to_win(errno);
    Stream *s = stream_new(NULL, fd); s->mode = mode; snprintf(s->name, sizeof(s->name), "%.259s", name); *out = (u64)s;
    return S_OK;
}
F(SHCreateStreamOnFileA) { return stream_file(P(char, 0), U32(1), false, P(u64, 2)); }
F(SHCreateStreamOnFileW) { char n[4096]; w2a(P(u16, 0), -1, n, sizeof(n)); return stream_file(n, U32(1), false, P(u64, 2)); }
F(SHCreateStreamOnFileEx) { char n[4096]; w2a(P(u16, 0), -1, n, sizeof(n)); return stream_file(n, U32(1), U32(3), P(u64, 5)); }
F(WriteClassStm) { u32 n; u64 a[3] = { arg(c, 1), 16, (u64)&n }; return com_call(P(void, 0), 4, 3, a); }
F(ReadClassStm) { u32 n = 0; u64 a[3] = { arg(c, 1), 16, (u64)&n }; u32 e = com_call(P(void, 0), 3, 3, a); return e ? e : n == 16 ? S_OK : 0x8003001Eu; }
static u32 istream_all(void *s, void *b, u32 n, bool wr) { u32 k = 0, got; while (k < n) { got = 0; u64 a[3] = { (u64)b + k, n - k, (u64)&got }; u32 e = com_call(s, wr ? 4 : 3, 3, a); if ((e && e != S_FALSE) || !got) return E_FAIL; k += got; } return S_OK; }
F(IStream_Read) { return istream_all(P(void, 0), P(void, 1), U32(2), false); }
F(IStream_Write) { return istream_all(P(void, 0), P(void, 1), U32(2), true); }
F(IStream_Reset) { u64 a[3] = { 0, 0, 0 }; return com_call(P(void, 0), 5, 3, a); }
F(IStream_Size) { u64 st[10]; u64 a[2] = { (u64)st, 1 }; u32 e = com_call(P(void, 0), 12, 2, a); if (!e) *P(u64, 1) = st[2]; return e; }

// ======== chuyển con trỏ giữa các luồng. Mọi luồng cùng một không gian nhớ nên chỉ cần giữ lượt ========

static const Guid IID_IMarshal = { 3, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } }, CLSID_InProcFreeMarshaler = { 0x0000033a, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } };
typedef struct { u32 magic,flags,pid,pad; u64 token; Guid iid; } Moved;
static u32 export_ref(void *,const Guid *,u32,Moved *);
static u32 import_ref(const Moved *,const Guid *,void **);
static u32 drop_ref(const Moved *);
enum { MOVED = 0x4d455247 };
static u32 marshal_to(void *stream, const Guid *iid, void *unk, u32 flags) {
    Moved m={0}; void *itf; u32 e = com_qi(unk, iid, &itf);
    if (e) return e;
    e=export_ref(itf,iid,flags,&m);
    if (e) { com_release(itf); return e; }
    e=istream_all(stream,&m,sizeof m,true);
    if (e) drop_ref(&m);
    return e;
}
static u32 marshal_from(void *stream, const Guid *iid, void **out) {
    Moved m; *out = NULL; u32 e = istream_all(stream, &m, sizeof(m), false);
    if (e || m.magic != MOVED) return 0x8003001Eu;
    e=import_ref(&m,iid,out); // MSHLFLAGS_TABLESTRONG: còn lấy ra nhiều lần
    return e;
}
F(CoMarshalInterface) { return marshal_to(P(void, 0), P(Guid, 1), P(void, 2), U32(5)); }
F(CoUnmarshalInterface) { return P(void *, 2) ? marshal_from(P(void, 0), P(Guid, 1), P(void *, 2)) : E_INVALIDARG; }
F(CoReleaseMarshalData) { Moved m; if (istream_all(P(void, 0), &m, sizeof(m), false) || m.magic != MOVED) return 0x8003001Eu; return drop_ref(&m); }
F(CoGetMarshalSizeMax) { *P(u32, 0) = sizeof(Moved); return S_OK; }
F(CoMarshalInterThreadInterfaceInStream) {
    if (!arg(c, 2)) return E_INVALIDARG;
    Stream *s = stream_mem(proc_alloc(0, true), 0, true); u32 e = marshal_to(s, P(Guid, 0), P(void, 1), 0); s->pos = 0;
    if (e) { com_release(s); s = NULL; }
    *P(u64, 2) = (u64)s; return e;
}
F(CoGetInterfaceAndReleaseStream) { u32 e = marshal_from(P(void, 0), P(Guid, 1), P(void *, 2)); com_release(P(void, 0)); return e; }

typedef struct { u64 vt, vt2; _Atomic u32 ref; void *outer; } Ftm; // vt: IUnknown trong, vt2: IMarshal. Đối tượng gộp vào outer
#define FTM2(p) ((Ftm *)((u64)(p) - 8))
F(ftm_qi) { Ftm *f = P(Ftm, 0); const Guid *g = P(Guid, 1); u64 *o = P(u64, 2); if (guid_eq(g, &IID_IUnknown)) { atomic_fetch_add(&f->ref, 1); *o = (u64)f; return S_OK; } if (guid_eq(g, &IID_IMarshal)) { com_addref(f->outer); *o = (u64)&f->vt2; return S_OK; } *o = 0; return missing_iid(g); }
F(ftm_addref) { return atomic_fetch_add(&P(Ftm, 0)->ref, 1) + 1; }
F(ftm_release) { Ftm *f = P(Ftm, 0); u32 n = atomic_fetch_sub(&f->ref, 1) - 1; if (!n) free(f); return n; }
F(ftm2_qi) { return com_qi(FTM2(arg(c, 0))->outer, P(Guid, 1), P(void *, 2)); }
F(ftm2_addref) { return com_addref(FTM2(arg(c, 0))->outer); }
F(ftm2_release) { return com_release(FTM2(arg(c, 0))->outer); }
F(ftm2_class) { *P(Guid, 6) = CLSID_InProcFreeMarshaler; return S_OK; }
F(ftm2_size) { *P(u32, 6) = sizeof(Moved); return S_OK; }
F(ftm2_marshal) { return marshal_to(P(void, 1), P(Guid, 2), P(void, 3), U32(6)); }
F(ftm2_unmarshal) { return marshal_from(P(void, 1), P(Guid, 2), P(void *, 3)); }
F(CoCreateFreeThreadedMarshaler) {
    static const ApiFn a[] = { f_ftm_qi, f_ftm_addref, f_ftm_release }, b[] = { f_ftm2_qi, f_ftm2_addref, f_ftm2_release, f_ftm2_class, f_ftm2_size, f_ftm2_marshal, f_ftm2_unmarshal, f_st_ok, f_st_ok };
    if (!arg(c, 1)) return E_INVALIDARG;
    Ftm *f = calloc(1, sizeof(*f)); if (!f) return E_OUTOFMEMORY;
    f->vt = com_vtable("FTM", a, 3); f->vt2 = com_vtable("IMarshal", b, 9); atomic_init(&f->ref, 1); f->outer = arg(c, 0) ? P(void, 0) : f;
    *P(u64, 1) = (u64)f; return S_OK;
}

// Bảng con trỏ chung: CLSID_StdGlobalInterfaceTable
static struct { void *itf; u32 cookie; } git[1024]; static u32 git_next = 0x100;
MUTEX(git_mu);
static u64 git_vt;
F(git_qi) { static const Guid igit = { 0x146, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } }; bool ok = guid_eq(P(Guid, 1), &IID_IUnknown) || guid_eq(P(Guid, 1), &igit); *P(u64, 2) = ok ? arg(c, 0) : 0; return ok ? S_OK : missing_iid(P(Guid, 1)); }
F(git_register) { void *itf; u32 e = com_qi(P(void, 1), P(Guid, 2), &itf); if (e) return e; LOCK(git_mu); int i = 0; while (i < 1024 && git[i].itf) i++; if (i < 1024) { git[i].itf = itf; *P(u32, 3) = git[i].cookie = git_next++; } UNLOCK(git_mu); if (i == 1024) { com_release(itf); return E_OUTOFMEMORY; } return S_OK; }
F(git_revoke) { void *itf = NULL; LOCK(git_mu); for (int i = 0; i < 1024; i++) if (git[i].itf && git[i].cookie == U32(1)) { itf = git[i].itf; git[i].itf = NULL; } UNLOCK(git_mu); com_release(itf); return itf ? S_OK : E_INVALIDARG; }
F(git_get) { void *itf = NULL; LOCK(git_mu); for (int i = 0; i < 1024; i++) if (git[i].itf && git[i].cookie == U32(1)) itf = git[i].itf; UNLOCK(git_mu); return itf ? com_qi(itf, P(Guid, 2), P(void *, 3)) : E_INVALIDARG; }
static u32 git_create(const Guid *iid, void **out) { static const ApiFn fn[] = { f_git_qi, f_mal_one, f_mal_one, f_git_register, f_git_revoke, f_git_get }; git_vt = com_vtable("IGlobalInterfaceTable", fn, 6); return com_qi(&git_vt, iid, out); }

// ======== ole32: những hàm còn lại ========

F(CoFreeUnusedLibraries) { return 0; }
#define f_CoFreeUnusedLibrariesEx f_CoFreeUnusedLibraries
F(CoLoadLibrary) { char n[2048]; w2a(P(u16, 0), -1, n, sizeof(n)); Module *m = module_load(n, NULL); return m ? m->base : 0; }
F(CoFreeLibrary) { u64 f = api_address("kernel32", "FreeLibrary"), h = arg(c, 0); return guest_call(c, f, 1, &h); }
F(CoFreeAllLibraries) { return 0; }
F(CoAddRefServerProcess) { static _Atomic u32 n; return atomic_fetch_add(&n, 1) + 1; }
F(CoReleaseServerProcess) { return 0; }
F(CoAllowSetForegroundWindow) { return S_OK; }
F(CoIsHandlerConnected) { return 1; }
F(CoLockObjectExternal) { return 0; }
static u32 disconnect_exports(void *obj);
F(CoDisconnectObject) {
    if (!arg(c, 0) || U32(1)) return E_INVALIDARG;
    return disconnect_exports(P(void, 0));
}
F(CoDisconnectContext) { return 0; }
static u32 client_security_call(Cpu *c, int slot, int count) {
    static const Guid client = { 0x13D, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } };
    if (!arg(c, 0)) return E_INVALIDARG;
    void *security = NULL;
    u32 hr = com_qi(P(void, 0), &client, &security);
    if (hr) return hr;
    u64 args[8];
    for (int i = 0; i < count; i++) args[i] = arg(c, i);
    hr = com_call(security, slot, count, args);
    com_release(security);
    return hr;
}
F(CoQueryProxyBlanket) { return client_security_call(c, 3, 8); }
F(CoSetProxyBlanket) { return client_security_call(c, 4, 8); }
F(CoCopyProxy) {
    if (!arg(c, 1)) return E_INVALIDARG;
    *P(u64, 1) = 0;
    return client_security_call(c, 5, 2);
}
F(CoGetCallContext) { if (P(u64, 1)) *P(u64, 1) = 0; return 0x80010117u; } // RPC_E_CALL_COMPLETE
F(CoSwitchCallContext) { if (P(u64, 1)) *P(u64, 1) = 0; return S_OK; }
F(CoImpersonateClient) { return 0x80010117u; }
F(CoRevertToSelf) { return S_OK; }
F(CoQueryClientBlanket) { return 0x80010117u; }
F(CoRegisterMessageFilter) { if (P(u64, 1)) *P(u64, 1) = 0; return 0; }
F(CoRegisterInitializeSpy) { *P(u64, 1) = 1; return S_OK; }
F(CoRevokeInitializeSpy) { return S_OK; }
F(CoRegisterSurrogate) { return E_NOTIMPL; }
F(CoGetCurrentProcess) { return self->id; }
F(CoGetCurrentLogicalThreadId) { memset(P(void, 0), 0, 16); P(u32, 0)[0] = self->id; P(u32, 0)[3] = 0x5647; return S_OK; }
F(CoGetTreatAsClass) { *P(Guid, 1) = *P(Guid, 0); return S_FALSE; }
F(CoTreatAsClass) { return S_OK; }
F(CoGetPSClsid) { return REGDB_E_CLASSNOTREG; }
F(CoRegisterPSClsid) { return S_OK; }
// Ngữ cảnh COM hiện hành: mỗi STA một đối tượng, MTA dùng chung một đối tượng. Giá trị của CoGetContextToken chính là con trỏ IUnknown
// của nó (không thêm lượt giữ); CoreCLR gọi QueryInterface thẳng trên giá trị đó để nhớ căn hộ của mỗi đối tượng.
typedef struct { u64 vt[2]; bool mta; } ComCtx; // IComThreadingInfo, IContextCallback
static const Guid IID_ComThreadingInfo = { 0x1CE, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } }, IID_ContextCallback = { 0x1DA, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } };
static __thread ComCtx *sta_ctx; static ComCtx mta_ctx;
static u32 ctx_find(ComCtx *x, const Guid *g, u64 *out) {
    if (!out) return E_POINTER;
    *out = guid_eq(g, &IID_IUnknown) || guid_eq(g, &IID_ComThreadingInfo) ? (u64)&x->vt[0] : guid_eq(g, &IID_ContextCallback) ? (u64)&x->vt[1] : 0;
    return *out ? S_OK : missing_iid(g);
}
F(ctx_qi0) { return ctx_find(P(ComCtx, 0), P(Guid, 1), P(u64, 2)); }
F(ctx_qi1) { return ctx_find((ComCtx *)(arg(c, 0) - 8), P(Guid, 1), P(u64, 2)); }
F(ctx_one) { return 1; } // sống bằng tiến trình
F(ctx_apartment) { if (!arg(c, 1)) return E_POINTER; const ComCtx *x = P(ComCtx, 0); *P(u32, 1) = x->mta ? 1 : com_main ? 3 : 0; return S_OK; } // APTTYPE_MTA, MAINSTA, STA
F(ctx_kind) { if (!arg(c, 1)) return E_POINTER; *P(u32, 1) = com_init && !com_mta ? 1 : 0; return S_OK; } // THDTYPE_PROCESSMESSAGES
F(ctx_thread) { if (!arg(c, 1)) return E_POINTER; memset(P(void, 1), 0, 16); P(u32, 1)[0] = self->id; P(u32, 1)[3] = 0x5647; return S_OK; }
F(ctx_set_thread) { return S_OK; }
F(ctx_call) { u64 v = arg(c, 2); return arg(c, 1) ? guest_call(c, arg(c, 1), 1, &v) : E_INVALIDARG; } // (hàm, ComCallData *, iid, số hàm, unk): đối tượng của engine không gắn với luồng nên gọi tại chỗ
static ComCtx *ctx_now(void) { // NULL nếu luồng chưa vào căn hộ nào
    static const ApiFn info[] = { f_ctx_qi0, f_ctx_one, f_ctx_one, f_ctx_apartment, f_ctx_kind, f_ctx_thread, f_ctx_set_thread }, call[] = { f_ctx_qi1, f_ctx_one, f_ctx_one, f_ctx_call };
    const bool sta = com_init && !com_mta;
    if (!com_init && !mta_users) return NULL;
    if (sta && !sta_ctx && !(sta_ctx = calloc(1, sizeof *sta_ctx))) die("hết bộ nhớ");
    ComCtx *x = sta ? sta_ctx : &mta_ctx;
    if (!x->vt[1]) { x->mta = !sta; x->vt[1] = com_vtable("IContextCallback", call, 4); x->vt[0] = com_vtable("IComThreadingInfo", info, 7); }
    return x;
}
F(CoGetContextToken) { ComCtx *x = ctx_now(); if (!P(u64, 0)) return E_POINTER; if (!x) return CO_E_NOTINITIALIZED; *P(u64, 0) = wow_on ? x->mta ? 0x4D54 : self->id : (u64)x; return S_OK; }
F(CoGetObjectContext) { ComCtx *x = ctx_now(); if (!arg(c, 1)) return E_POINTER; *P(u64, 1) = 0; return x ? ctx_find(x, P(Guid, 0), P(u64, 1)) : CO_E_NOTINITIALIZED; }
F(CoGetDefaultContext) { if (P(u64, 2)) *P(u64, 2) = 0; return E_NOINTERFACE; }
typedef struct MtaLease { struct MtaLease *next; u64 id; } MtaLease;
static pthread_mutex_t lease_mu = PTHREAD_MUTEX_INITIALIZER;
static MtaLease *leases;
static u64 lease_id;
F(CoIncrementMTAUsage) {
    if (!arg(c, 0)) return E_POINTER;
    MtaLease *l = malloc(sizeof *l);
    if (!l) return E_OUTOFMEMORY;
    pthread_mutex_lock(&lease_mu);
    l->next = leases; leases = l; l->id = ++lease_id;
    atomic_fetch_add(&mta_users, 1);
    *P(u64, 0) = l->id;
    pthread_mutex_unlock(&lease_mu);
    return S_OK;
}
F(CoDecrementMTAUsage) {
    u64 id = arg(c, 0);
    pthread_mutex_lock(&lease_mu);
    MtaLease **slot = &leases;
    while (*slot && (*slot)->id != id) slot = &(*slot)->next;
    MtaLease *l = *slot;
    if (l) { *slot = l->next; atomic_fetch_sub(&mta_users, 1); }
    pthread_mutex_unlock(&lease_mu);
    if (!l) return 0x80070057u;
    free(l);
    return S_OK;
}
F(CoEnableCallCancellation) { return S_OK; }
F(CoDisableCallCancellation) { return S_OK; }
F(CoCancelCall) { return E_NOINTERFACE; }
F(CoTestCancel) { return 0x80010117u; }
F(CoFileTimeNow) { struct timespec t; clock_gettime(CLOCK_REALTIME, &t); u64 v = (u64)t.tv_sec * 10000000 + (u64)t.tv_nsec / 100 + 116444736000000000ull; memcpy(P(void, 0), &v, 8); return S_OK; }
F(CoWaitForMultipleHandles) { // (cờ, ms, số, mảng, *chỉ số)
    u64 fn = api_address("kernel32", "WaitForMultipleObjectsEx"), a[5] = { U32(2), arg(c, 3), U32(0) & 1, U32(1), U32(0) >> 1 & 1 }; if (!U32(2) || !arg(c, 3)) return E_INVALIDARG;
    u32 r = (u32)guest_call(c, fn, 5, a);
    if (r == 258) return 0x80010115u; // RPC_S_CALLPENDING
    if (r == ~0u) return 0x80070000u | get_err(c);
    if (P(u32, 4)) *P(u32, 4) = r;
    return S_OK;
}
F(CoWaitForMultipleObjects) { return f_CoWaitForMultipleHandles(c); }
#include "nt_com_moniker.h"
F(CoGetInstanceFromFile) { return E_NOTIMPL; }
F(StgIsStorageFile) { char n[2048], h[4096]; u8 b[8] = { 0 }; w2a(P(u16, 0), -1, n, sizeof(n)); FILE *f = path_host(n, h, sizeof(h)) ? fopen(h, "re") : NULL; if (!f) return 0x80030002u; size_t k = fread(b, 1, 8, f); fclose(f); return k == 8 && !memcmp(b, "\xd0\xcf\x11\xe0\xa1\xb1\x1a\xe1", 8) ? S_OK : S_FALSE; }
F(OleRun) { return S_OK; }
F(OleIsRunning) { return 1; }
F(OleSetContainedObject) { return S_OK; }
F(OleDuplicateData) { u64 n = proc_size(P(void, 0)); if (n == ~0ull) return 0; void *m = proc_alloc(n, false); if (m) memcpy(m, P(void, 0), n); return (u64)m; }
F(ReleaseStgMedium) { // {tymed, con trỏ, pUnkForRelease}
    u32 *m = P(u32, 0); void *p; if (!m) return 0;
    memcpy(&p, m + 2, 8); void *unk; memcpy(&unk, m + 4, 8);
    if (unk) com_release(unk); else if (m[0] == 1) proc_free(p); else if (m[0] == 2) proc_free(p); else if (m[0] == 4 || m[0] == 8) com_release(p);
    memset(m, 0, 24); return 0;
}
// Cửa sổ nhận kéo thả: giữ lượt của IDropTarget tới khi gỡ, đúng cách OLE làm
typedef struct Drop { struct Drop *next; u64 hwnd; void *target; } Drop;
static Drop *drops;
MUTEX(drop_mu);
static bool is_window(Cpu *c, u64 h) { u64 fn = h ? api_address("user32", "IsWindow") : 0; return fn && guest_call(c, fn, 1, &h); }
F(RegisterDragDrop) {
    u64 h = arg(c, 0); void *t = P(void, 1);
    if (!t) return E_INVALIDARG;
    if (!is_window(c, h)) return 0x80040102u; // DRAGDROP_E_INVALIDHWND
    Drop *n = malloc(sizeof *n); if (!n) return E_OUTOFMEMORY;
    LOCK(drop_mu);
    Drop *d = drops; while (d && d->hwnd != h) d = d->next;
    if (!d) { n->hwnd = h; n->target = t; n->next = drops; drops = n; }
    UNLOCK(drop_mu);
    if (d) { free(n); return 0x80040101u; } // DRAGDROP_E_ALREADYREGISTERED
    com_addref(t); return S_OK;
}
F(RevokeDragDrop) {
    u64 h = arg(c, 0); Drop *hit = NULL;
    LOCK(drop_mu); for (Drop **p = &drops; *p; p = &(*p)->next) if ((*p)->hwnd == h) { hit = *p; *p = hit->next; break; } UNLOCK(drop_mu);
    if (!hit) return is_window(c, h) ? 0x80040100u : 0x80040102u;
    com_release(hit->target); free(hit); return S_OK;
}
F(DoDragDrop) { if (P(u32, 3)) *P(u32, 3) = 0; return 0x00040101u; } // DRAGDROP_S_CANCEL
// IDataObject nhìn vào bộ nhớ tạm của user32: mọi dữ liệu trao bằng HGLOBAL, người gọi giữ bản sao
typedef struct { u16 cf, pad[3]; u64 ptd; u32 aspect; i32 index; u32 tymed, pad2; } FormatEtc;
typedef struct { u32 tymed, pad; u64 h, unk; } StgMedium;
static u64 u32fn(const char *fn, int n, const u64 *a) { return guest_call(&self->cpu, api_address("user32", fn), n, a); }
typedef struct { u64 vt; _Atomic u32 ref; u32 n, at; u16 fmt[]; } ClipObj; // cùng khuôn cho đối tượng dữ liệu và bộ đếm dạng
static bool clip_iid(const Guid *g, u32 a) { Guid id = IID_IUnknown; if (g && guid_eq(g, &id)) return true; id.a = a; return g && guid_eq(g, &id); }
static u64 clip_query(Cpu *c, u32 a) { if (!arg(c, 2)) return E_POINTER; bool ok = clip_iid(P(Guid, 1), a); *P(u64, 2) = ok ? arg(c, 0) : 0; if (ok) atomic_fetch_add(&P(ClipObj, 0)->ref, 1); return ok ? S_OK : missing_iid(P(Guid, 1)); }
F(cb_qi) { return clip_query(c, 0x10e); }
F(cb_add) { return atomic_fetch_add(&P(ClipObj, 0)->ref, 1) + 1; }
F(cb_release) { ClipObj *o = P(ClipObj, 0); u32 n = atomic_fetch_sub(&o->ref, 1) - 1; if (!n) free(o); return n; }
static u32 cb_check(const FormatEtc *f) {
    if (!f) return E_INVALIDARG;
    if (f->index != -1 && f->index) return 0x80040068u; // DV_E_LINDEX
    if (f->aspect != 1) return 0x8004006Bu;             // DV_E_DVASPECT
    if (!u32fn("IsClipboardFormatAvailable", 1, (u64[]){ f->cf })) return 0x80040064u; // DV_E_FORMATETC
    return f->tymed & (f->cf == 2 ? 16 : 1) ? S_OK : 0x80040069u; // DV_E_TYMED
}
F(cb_get) {
    const FormatEtc *f = P(FormatEtc, 1); StgMedium *m = P(StgMedium, 2); if (!m) return E_INVALIDARG;
    memset(m, 0, sizeof *m);
    u32 e = cb_check(f); if (e) return e;
    if (!u32fn("OpenClipboard", 1, (u64[]){ 0 })) return 0x800401D0u; // CLIPBRD_E_CANT_OPEN
    if (f->cf == 2) { // ảnh trao bằng HBITMAP, người gọi giữ bản sao
        const u64 b = u32fn("GetClipboardData", 1, (u64[]){ 2 }), k = b ? u32fn("CopyImage", 5, (u64[]){ b, 0, 0, 0, 0 }) : 0; u32fn("CloseClipboard", 0, NULL);
        if (!k) return b ? 0x80030008u : 0x80040064u;
        m->tymed = 16; m->h = k; return S_OK;
    }
    u64 h = u32fn("GetClipboardData", 1, (u64[]){ f->cf }), n = h ? hglobal_size(h) : ~0ull; void *from = n != ~0ull ? hglobal_ptr(h) : NULL;
    u64 copy = from ? k32("GlobalAlloc", 2, (u64[]){ 0x2002, n }) : 0;
    if (copy) memcpy(hglobal_ptr(copy), from, n);
    u32fn("CloseClipboard", 0, NULL);
    if (!copy) return from ? 0x80030008u : 0x80040064u;
    m->tymed = 1; m->h = copy; return S_OK;
}
F(cb_ask) { return cb_check(P(FormatEtc, 1)); }
F(cb_canon) { if (!arg(c, 1) || !arg(c, 2)) return E_INVALIDARG; *P(FormatEtc, 2) = *P(FormatEtc, 1); P(FormatEtc, 2)->ptd = 0; return 0x00040130u; } // DATA_S_SAMEFORMATETC
F(cb_noadvise) { return 0x80040003u; }                  // OLE_E_ADVISENOTSUPPORTED
F(fe_qi) { return clip_query(c, 0x103); }
F(fe_next) {
    ClipObj *o = P(ClipObj, 0); FormatEtc *f = P(FormatEtc, 2); u32 n = 0; if (!f || (U32(1) != 1 && !arg(c, 3))) return E_INVALIDARG;
    for (; n < U32(1) && o->at < o->n; n++) f[n] = (FormatEtc){ .cf = o->fmt[o->at], .aspect = 1, .index = -1, .tymed = o->fmt[o->at] == 2 ? 16 : 1 }, o->at++;
    if (arg(c, 3)) *P(u32, 3) = n;
    return n == U32(1) ? S_OK : S_FALSE;
}
F(fe_skip) { ClipObj *o = P(ClipObj, 0); u32 left = o->n - o->at, n = U32(1); o->at += n < left ? n : left; return n <= left ? S_OK : S_FALSE; }
F(fe_reset) { P(ClipObj, 0)->at = 0; return S_OK; }
static ClipObj *formats_new(u32 n) {
    static const ApiFn fn[] = { f_fe_qi, f_cb_add, f_cb_release, f_fe_next, f_fe_skip, f_fe_reset, NULL };
    ClipObj *o = calloc(1, sizeof *o + n * 2); if (!o) return NULL;
    o->vt = com_vtable("IEnumFORMATETC", fn, 7); atomic_init(&o->ref, 1); return o;
}
F(cb_enum) {
    if (!arg(c, 2)) return E_POINTER;
    *P(u64, 2) = 0; if (U32(1) != 1) return E_NOTIMPL;
    ClipObj *o = formats_new(64); if (!o) return E_OUTOFMEMORY;
    if (u32fn("OpenClipboard", 1, (u64[]){ 0 })) {
        for (u64 f = 0; o->n < 64 && (f = (u32)u32fn("EnumClipboardFormats", 1, (u64[]){ f })); ) if (f != 3 && f != 9 && f != 14) o->fmt[o->n++] = (u16)f; // bỏ các dạng không nằm trong HGLOBAL
        u32fn("CloseClipboard", 0, NULL);
    }
    *P(void *, 2) = o; return S_OK;
}
F(OleGetClipboard) {
    static const ApiFn fn[] = { f_cb_qi, f_cb_add, f_cb_release, f_cb_get, NULL, f_cb_ask, f_cb_canon, NULL, f_cb_enum, f_cb_noadvise, f_cb_noadvise, f_cb_noadvise };
    if (!arg(c, 0)) return E_INVALIDARG;
    *P(u64, 0) = 0; if (!ole_init) return CO_E_NOTINITIALIZED;
    ClipObj *o = calloc(1, sizeof *o); if (!o) return E_OUTOFMEMORY;
    o->vt = com_vtable("IDataObject", fn, 12); atomic_init(&o->ref, 1);
    *P(void *, 0) = o; return S_OK;
}
// Đặt đối tượng dữ liệu: lấy hết các dạng ngay lúc này rồi trao cho bộ nhớ tạm của user32 (OLE thật hoãn tới khi có người dán, kết quả dán như nhau).
MUTEX(clip_mu);
static void *clip_obj; static u32 clip_seq;
static void clip_keep(void *o, u32 seq) { LOCK(clip_mu); void *old = clip_obj; clip_obj = o; clip_seq = seq; UNLOCK(clip_mu); if (old) com_release(old); }
static u64 clip_render(void *o, FormatEtc f) { // HGLOBAL hay HBITMAP thuộc về ta; 0 là không lấy được
    const u32 want = f.cf == 2 ? 16 : f.cf == 14 ? 64 : 1; if (!(f.tymed & want)) return 0;
    f.tymed = want; StgMedium m = { 0 }; if (com_call(o, 3, 2, (u64[]){ (u64)&f, (u64)&m }) || !m.h) return 0;
    if (m.tymed == want && !m.unk) return m.h;
    u64 k = 0; // bên cho giữ quyền sở hữu: chép
    if (m.tymed == 1 && want == 1) { const u64 n = hglobal_size(m.h); void *from = n != ~0ull ? hglobal_ptr(m.h) : NULL; if (from && (k = k32("GlobalAlloc", 2, (u64[]){ 0x2002, n }))) memcpy(hglobal_ptr(k), from, n); }
    else if (m.tymed == 16 && want == 16) k = u32fn("CopyImage", 5, (u64[]){ m.h, 0, 0, 0, 0 });
    if (m.unk) com_release((void *)m.unk);
    return k;
}
F(OleSetClipboard) {
    void *o = P(void, 0), *e = NULL; if (wow_on && o) return E_NOTIMPL;
    if (o && !ole_init) return CO_E_NOTINITIALIZED;
    struct { u16 cf; u64 h; } got[64]; u32 n = 0;
    if (o) {
        const u32 r = com_call(o, 8, 2, (u64[]){ 1, (u64)&e }); if ((i32)r < 0 || !e) return (i32)r < 0 ? r : E_FAIL;
        for (FormatEtc f; n < 64; ) {
            u32 k = 0; memset(&f, 0, sizeof f); if (com_call(e, 3, 3, (u64[]){ 1, (u64)&f, (u64)&k })) break;
            const u64 ptd = f.ptd; bool seen = f.aspect != 1; for (u32 i = 0; i < n; i++) seen |= got[i].cf == f.cf;
            const u64 h = seen ? 0 : clip_render(o, f); if (ptd) proc_free((void *)ptd);
            if (h) { got[n].cf = f.cf; got[n++].h = h; }
        }
        com_release(e);
    }
    if (!u32fn("OpenClipboard", 1, (u64[]){ 0 })) return 0x800401D0u; // CLIPBRD_E_CANT_OPEN
    u32fn("EmptyClipboard", 0, NULL);
    for (u32 i = 0; i < n; i++) u32fn("SetClipboardData", 2, (u64[]){ got[i].cf, got[i].h });
    u32fn("CloseClipboard", 0, NULL);
    if (o) com_addref(o);
    clip_keep(o, (u32)u32fn("GetClipboardSequenceNumber", 0, NULL));
    return S_OK;
}
F(OleFlushClipboard) { clip_keep(NULL, 0); return S_OK; } // dữ liệu đã nằm sẵn trong bộ nhớ tạm, chỉ còn việc nhả đối tượng
F(OleIsCurrentClipboard) { const u32 now = (u32)u32fn("GetClipboardSequenceNumber", 0, NULL); LOCK(clip_mu); const bool mine = arg(c, 0) && clip_obj == P(void, 0) && clip_seq == now; UNLOCK(clip_mu); return mine ? S_OK : S_FALSE; }
F(OleTranslateColor) { u32 v = U32(0); if (v >> 24 == 0x80) { u64 f = api_address("user32", "GetSysColor"), a = v & 0xff; v = f ? (u32)guest_call(c, f, 1, &a) : 0; } if (P(u32, 2)) *P(u32, 2) = v & 0xffffff; return S_OK; }

// ======== WinRT: chuỗi và phần tối thiểu ========

// Bố cục HSTRING_HEADER là phần C++/WinRT đọc thẳng và tự dựng: cờ (1 = tham chiếu), độ dài, 8 byte đệm, con trỏ chữ.
// Chuỗi trên heap có thêm bộ đếm và chữ ngay sau, và phải nằm trong heap của tiến trình vì C++/WinRT tự HeapFree.
typedef struct { u32 flags, len, pad[2]; u64 text; _Atomic u32 ref; u16 buf[]; } HStr;       // 24 byte đầu là HSTRING_HEADER
typedef struct { u32 flags, len, pad[2]; u32 text; _Atomic u32 ref; u16 buf[]; } HStr32;
_Static_assert(offsetof(HStr, text) == 16 && offsetof(HStr, ref) == 24 && offsetof(HStr32, ref) == 20, "HSTRING_HEADER");
static _Atomic u32 *hs_ref(u64 h) { return wow_on ? &((HStr32 *)h)->ref : &((HStr *)h)->ref; }
static u16 *hs_buf(u64 h) { return wow_on ? (u16 *)(u64)((HStr32 *)h)->text : (u16 *)((HStr *)h)->text; }
static const u16 *hs_text(u64 h, u32 *n) { static const u16 z[1]; if (!h) { *n = 0; return z; } *n = ((HStr *)h)->len; return hs_buf(h); }
static u64 hs_new(const u16 *t, u32 n) {
    if (!n) return 0;
    size_t head = wow_on ? offsetof(HStr32, buf) : offsetof(HStr, buf);
    u8 *s = proc_alloc(head + 2 * (size_t)n + 2, false);
    if (!s) return 0;
    memset(s, 0, head);
    ((HStr *)s)->len = n;
    if (wow_on) ((HStr32 *)s)->text = (u32)(u64)(s + head); else ((HStr *)s)->text = (u64)(s + head);
    atomic_init(hs_ref((u64)s), 1);
    u16 *b = hs_buf((u64)s);
    if (t) memcpy(b, t, 2 * (size_t)n);
    b[n] = 0; return (u64)s;
}
u64 hstring_new(const char *s) { u32 n = (u32)a2w(s, -1, NULL, 0); u64 h = hs_new(NULL, n); if (h) a2w(s, -1, hs_buf(h), n + 1); return h; }
void hstring_text(u64 h, char *out, int cap) { u32 n; const u16 *t = hs_text(h, &n); w2a(t, (int)n, out, cap); }
static u64 hs_result(u64 *out, const u16 *text, u32 n) {
    if (!out) return E_INVALIDARG;
    *out = hs_new(text, n);
    return n && !*out ? E_OUTOFMEMORY : S_OK;
}
F(WindowsCreateString) {
    if (!arg(c, 0) && U32(1)) return E_INVALIDARG;
    return hs_result(P(u64, 2), P(u16, 0), U32(1));
}
static u64 hs_trim(Cpu *c, bool end) {
    u32 n, count;
    const u16 *s = hs_text(arg(c, 0), &n), *set = hs_text(arg(c, 1), &count);
    if (!count || !arg(c, 2)) return E_INVALIDARG;
    while (n) {
        u16 ch = s[end ? n-1 : 0];
        u32 i = 0;
        while (i < count && set[i] != ch) i++;
        if (i == count) break;
        if (!end) s++;
        n--;
    }
    return hs_result(P(u64, 2), s, n);
}
F(WindowsTrimStringStart) { return hs_trim(c, false); }
F(WindowsTrimStringEnd) { return hs_trim(c, true); }
F(WindowsReplaceString) {
    u32 n, a, b;
    const u16 *s = hs_text(arg(c, 0), &n), *from = hs_text(arg(c, 1), &a);
    const u16 *to = hs_text(arg(c, 2), &b);
    u64 *out = P(u64, 3);
    if (!out || !a) return E_INVALIDARG;
    u64 size = n;
    for (u32 i = 0; a <= n-i;) {
        if (memcmp(s+i, from, 2ull*a)) { i++; continue; }
        size = size - a + b;
        if (size > 0xffffffffu) return E_INVALIDARG;
        i += a;
    }
    u64 hr = hs_result(out, NULL, (u32)size);
    if (hr || !size) return hr;
    u16 *p = hs_buf(*out);
    for (u32 i = 0; i < n;) {
        if (a <= n-i && !memcmp(s+i, from, 2ull*a)) {
            memcpy(p, to, 2ull*b);
            p += b;
            i += a;
        } else *p++ = s[i++];
    }
    return S_OK;
}
F(WindowsCreateStringReference) { typedef struct { u32 flags, len, pad[2]; u64 text; } HStrRef; HStrRef *r = P(HStrRef, 2); if (!r || !arg(c, 3) || (!arg(c, 0) && U32(1))) return E_INVALIDARG; if (U32(1) && P(u16, 0)[U32(1)]) return E_INVALIDARG; *r = (HStrRef){ 1, U32(1), { 0, 0 }, arg(c, 0) }; *P(u64, 3) = U32(1) ? (u64)r : 0; return S_OK; }
F(WindowsDeleteString) { HStr *s = P(HStr, 0); if (s && !(s->flags & 1) && atomic_fetch_sub(hs_ref((u64)s), 1) == 1) proc_free(s); return S_OK; }
F(WindowsDuplicateString) { u32 n; if (!arg(c, 1)) return E_INVALIDARG; HStr *s = P(HStr, 0); if (!s) *P(u64, 1) = 0; else if (!(s->flags & 1)) { atomic_fetch_add(hs_ref((u64)s), 1); *P(u64, 1) = (u64)s; } else { const u16 *t = hs_text((u64)s, &n); return hs_result(P(u64, 1), t, n); } return S_OK; }
F(WindowsGetStringLen) { u32 n; hs_text(arg(c, 0), &n); return n; }
F(WindowsGetStringRawBuffer) { u32 n; const u16 *t = hs_text(arg(c, 0), &n); if (P(u32, 1)) *P(u32, 1) = n; return (u64)t; }
F(WindowsIsStringEmpty) { u32 n; hs_text(arg(c, 0), &n); return !n; }
F(WindowsStringHasEmbeddedNull) { u32 n, i = 0; const u16 *t = hs_text(arg(c, 0), &n); while (i < n && t[i]) i++; *P(u32, 1) = i < n; return S_OK; }
F(WindowsCompareStringOrdinal) { u32 a, b, i = 0; const u16 *x = hs_text(arg(c, 0), &a), *y = hs_text(arg(c, 1), &b); while (i < a && i < b && x[i] == y[i]) i++; *P(i32, 2) = i < a && i < b ? x[i] < y[i] ? -1 : 1 : a == b ? 0 : a < b ? -1 : 1; return S_OK; }
F(WindowsConcatString) { u32 a, b; const u16 *x = hs_text(arg(c, 0), &a), *y = hs_text(arg(c, 1), &b); if (!arg(c, 2) || a + b < a) return E_INVALIDARG; u64 h = hs_new(NULL, a + b); if (!h && a + b) return E_OUTOFMEMORY; if (h) { memcpy(hs_buf(h), x, 2 * (size_t)a); memcpy(hs_buf(h) + a, y, 2 * (size_t)b); } *P(u64, 2) = h; return S_OK; }
F(WindowsSubstring) { u32 n, i = U32(1); const u16 *t = hs_text(arg(c, 0), &n); if (i > n) return 0x8000000Bu; return hs_result(P(u64, 2), t + i, n - i); }
F(WindowsSubstringWithSpecifiedLength) { u32 n, i = U32(1), k = U32(2); const u16 *t = hs_text(arg(c, 0), &n); if (i > n || k > n - i) return 0x8000000Bu; return hs_result(P(u64, 3), t + i, k); }
F(WindowsPreallocateStringBuffer) { u32 n = U32(0); if (!n) { *P(u64, 1) = (u64)u""; *P(u64, 2) = 0; return S_OK; } HStr *s = (HStr *)hs_new(NULL, n); if (!s) return E_OUTOFMEMORY; *P(u64, 1) = (u64)hs_buf((u64)s); *P(u64, 2) = (u64)s; return S_OK; }
F(WindowsPromoteStringBuffer) { *P(u64, 1) = arg(c, 0); return S_OK; }
F(WindowsDeleteStringBuffer) { return f_WindowsDeleteString(c); }
F(RoInitialize) { return apartment_enter(U32(0) == 1); }
#define f_RoUninitialize f_CoUninitialize
u32 winrt_factory(const char *name, const Guid *iid, void **out); // nt_them_winrt.c
F(RoGetActivationFactory) {
    char n[256];
    if (!arg(c, 1) || !arg(c, 2)) return E_INVALIDARG;
    *P(u64, 2) = 0;
    hstring_text(arg(c, 0), n, sizeof n);
    u32 hr = wow_on ? REGDB_E_CLASSNOTREG : winrt_factory(n, P(Guid, 1), P(void *, 2)); // chưa có chữ ký giao diện WinRT cho mã 32 bit
    if (hr == REGDB_E_CLASSNOTREG) log_api("lớp WinRT %s chưa có", n);
    return hr;
}
F(RoActivateInstance) {
    static const Guid activation = { 0x35, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } };
    char n[256]; void *f = NULL;
    if (!arg(c, 1)) return E_INVALIDARG;
    *P(u64, 1) = 0;
    hstring_text(arg(c, 0), n, sizeof n);
    u32 hr = wow_on ? REGDB_E_CLASSNOTREG : winrt_factory(n, &activation, &f);
    if (hr) return hr;
    hr = com_call(f, 6, 1, &c->r[RDX]);
    com_release(f);
    return hr;
}
F(RoGetBufferMarshaler) {
    static const Guid marshal = { 0x3, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } };
    u64 make = api_address("ole32", "CoCreateFreeThreadedMarshaler");
    if (!arg(c, 0)) return E_POINTER;
    *P(u64, 0) = 0;
    void *ftm = NULL;
    u32 hr = make ? (u32)guest_call(c, make, 2, (u64[]){ 0, (u64)&ftm }) : E_FAIL;
    if (hr) return hr;
    hr = com_qi(ftm, &marshal, P(void *, 0)); com_release(ftm); return hr;
}
F(RoRegisterForApartmentShutdown) {
    if (P(u64, 1)) *P(u64, 1) = 0;
    if (P(u64, 2)) *P(u64, 2) = 0;
    log_api("WinRT: chưa hỗ trợ RoRegisterForApartmentShutdown");
    return E_NOTIMPL;
}
F(RoUnregisterForApartmentShutdown) { log_api("WinRT: chưa hỗ trợ RoUnregisterForApartmentShutdown"); return E_NOTIMPL; }
F(RoGetApartmentIdentifier) { *P(u64, 0) = com_mta ? 1 : self->id; return S_OK; }
F(RoOriginateError) { return 1; }
#define f_RoOriginateErrorW f_RoOriginateError
#define f_RoOriginateLanguageException f_RoOriginateError
F(RoTransformError) { return 1; }
#define f_RoTransformErrorW f_RoTransformError
F(RoGetErrorReportingFlags) { *P(u32, 0) = 0; return S_OK; }
F(RoSetErrorReportingFlags) { return S_OK; }
F(RoCaptureErrorContext) { return S_OK; }
F(RoClearError) { return 0; }
F(SetRestrictedErrorInfo) { return S_OK; }
F(GetRestrictedErrorInfo) { *P(u64, 0) = 0; return S_FALSE; }

// ======== oleaut32: BSTR ========

static u64 bstr_new(const void *s, u32 bytes) { u8 *p = proc_alloc(bytes + 20ull, false); if (!p) return 0; p += 16; ((u32 *)p)[-1] = bytes; if (s) memcpy(p, s, bytes); else memset(p, 0, bytes); p[bytes] = p[bytes + 1] = 0; return (u64)p; } // độ dài nằm ngay trước chữ
static void bstr_free(u64 s) { if (s) proc_free((u8 *)s - 16); }
static u32 bstr_bytes(u64 s) { return s ? ((u32 *)s)[-1] : 0; }
static u64 bstr_text(const char *s) { size_t n = a2w(s, -1, NULL, 0); u16 *t = malloc(2 * n + 2); if (!t) return 0; a2w(s, -1, t, n + 1); u64 b = bstr_new(t, (u32)n * 2); free(t); return b; }
F(SysAllocString) { return arg(c, 0) ? bstr_new(P(void, 0), (u32)wlen(P(u16, 0)) * 2) : 0; }
F(SysAllocStringLen) { return U32(1) > 0x3ffffff0u ? 0 : bstr_new(P(void, 0), U32(1) * 2); }
F(SysAllocStringByteLen) { return bstr_new(P(void, 0), U32(1)); }
F(SysFreeString) { bstr_free(arg(c, 0)); return 0; }
F(SysStringLen) { return bstr_bytes(arg(c, 0)) / 2; }
F(SysStringByteLen) { return bstr_bytes(arg(c, 0)); }
F(SysReAllocString) { u64 n = arg(c, 1) ? bstr_new(P(void, 1), (u32)wlen(P(u16, 1)) * 2) : 0; bstr_free(*P(u64, 0)); *P(u64, 0) = n; return 1; }
F(SysReAllocStringLen) { u32 n = U32(2) * 2, old = bstr_bytes(*P(u64, 0)); u64 b = bstr_new(P(void, 1), n); if (!b) return 0; if (!arg(c, 1) && *P(u64, 0)) memcpy((void *)b, *P(void *, 0), old < n ? old : n); bstr_free(*P(u64, 0)); *P(u64, 0) = b; return 1; }
F(SysAddRefString) { return S_OK; }
F(SysReleaseString) { return 0; }

// ======== oleaut32: SAFEARRAY ========

typedef struct { u32 n; i32 low; } Bound;
typedef struct { u16 dims, features; u32 size, locks, pad; u8 *data; Bound b[]; } Sa; // b xếp ngược: chiều cuối đứng đầu. 16 byte ngay trước Sa cất kiểu phần tử
enum { FA_BSTR = 0x100, FA_UNKNOWN = 0x200, FA_DISPATCH = 0x400, FA_VARIANT = 0x800, FA_VARTYPE = 0x80, FA_STATIC = 2, FA_FIXED = 0x10 };
#define DISP_E_BADINDEX 0x8002000Bu
#define DISP_E_TYPEMISMATCH 0x80020005u
#define DISP_E_OVERFLOW 0x8002000Au
#define DISP_E_BADVARTYPE 0x80020008u
typedef struct { u16 vt, r[3]; union { u64 q; i64 i8; i32 i4; u32 u4; i16 i2; u16 u2; i8 i1; u8 u1; float r4; double r8; void *p; u64 rec[2]; }; } Var;
_Static_assert(sizeof(Var) == 24, "VARIANT");
static u32 var_clear(Var *v); static u32 var_copy(Var *to, const Var *from);
static u32 vt_size(u16 vt) { switch (vt) { case 16: case 17: return 1; case 2: case 18: case 11: return 2; case 3: case 4: case 10: case 19: case 22: case 23: return 4; case 5: case 6: case 7: case 8: case 9: case 13: case 20: case 21: return 8; case 12: return 24; case 14: return 16; default: return 0; } }
static u32 *sa_vt(Sa *a) { return (u32 *)a - 1; }
static u64 sa_count(const Sa *a) { u64 n = 1; for (int i = 0; i < a->dims; i++) n *= a->b[i].n; return n; }
static Sa *sa_desc(u32 dims) { if (!dims || dims > 65535) return NULL; u8 *p = proc_alloc(16 + sizeof(Sa) + sizeof(Bound) * (size_t)dims, true); if (!p) return NULL; Sa *a = (Sa *)(p + 16); a->dims = (u16)dims; return a; }
static void sa_free_desc(Sa *a) { if (a) proc_free((u8 *)a - 16); }
static u32 sa_wipe(Sa *a) { // giải phóng thứ nằm trong từng phần tử
    u64 n = sa_count(a);
    if (!a->data) return S_OK;
    if (a->features & FA_BSTR) for (u64 i = 0; i < n; i++) { bstr_free(((u64 *)a->data)[i]); ((u64 *)a->data)[i] = 0; }
    else if (a->features & (FA_UNKNOWN | FA_DISPATCH)) for (u64 i = 0; i < n; i++) { com_release(((void **)a->data)[i]); ((u64 *)a->data)[i] = 0; }
    else if (a->features & FA_VARIANT) for (u64 i = 0; i < n; i++) var_clear((Var *)a->data + i);
    return S_OK;
}
static u32 sa_destroy(Sa *a) { if (!a) return S_OK; if (a->locks) return 0x8002000Du; sa_wipe(a); if (a->data && !(a->features & FA_STATIC)) proc_free(a->data); sa_free_desc(a); return S_OK; }
static Sa *sa_new(u16 vt, u32 dims, const Bound *b) {
    u32 size = vt_size(vt); Sa *a = size ? sa_desc(dims) : NULL; if (!a) return NULL;
    a->size = size; a->features = (u16)(FA_VARTYPE | (vt == 8 ? FA_BSTR : vt == 13 ? FA_UNKNOWN : vt == 9 ? FA_DISPATCH : vt == 12 ? FA_VARIANT : 0)); *sa_vt(a) = vt;
    for (u32 i = 0; i < dims; i++) a->b[dims - 1 - i] = b[i];
    if (sa_count(a) * size > 1ull << 40 || !(a->data = proc_alloc(sa_count(a) * size, true))) { sa_free_desc(a); return NULL; }
    return a;
}
static u8 *sa_at(Sa *a, const i32 *ix) { // ix[0] là chiều đầu tiên
    u64 at = 0, step = 1; if (!a || !ix) return NULL;
    for (int i = 0; i < a->dims; i++) { const Bound *b = &a->b[a->dims - 1 - i]; u32 k = (u32)(ix[i] - b->low); if (ix[i] < b->low || k >= b->n) return NULL; at += k * step; step *= b->n; }
    return a->data + at * a->size;
}
static u32 sa_copy_items(Sa *to, const Sa *from) { u64 n = sa_count(from); if (from->features & FA_BSTR) for (u64 i = 0; i < n; i++) { u64 s = ((u64 *)from->data)[i]; ((u64 *)to->data)[i] = s ? bstr_new((void *)s, bstr_bytes(s)) : 0; } else if (from->features & FA_VARIANT) for (u64 i = 0; i < n; i++) var_copy((Var *)to->data + i, (Var *)from->data + i); else { memcpy(to->data, from->data, n * from->size); if (from->features & (FA_UNKNOWN | FA_DISPATCH)) for (u64 i = 0; i < n; i++) com_addref(((void **)to->data)[i]); } return S_OK; }
static Sa *sa_dup(const Sa *a) { Sa *n = sa_desc(a->dims); if (!n) return NULL; memcpy((u8 *)n - 16, (const u8 *)a - 16, 16 + sizeof(Sa) + sizeof(Bound) * a->dims); n->locks = 0; n->features &= (u16)~(FA_STATIC | FA_FIXED | 1); n->data = proc_alloc(sa_count(a) * a->size, true); if (!n->data) { sa_free_desc(n); return NULL; } sa_copy_items(n, a); return n; }
F(SafeArrayCreate) { return (u64)sa_new((u16)U32(0), U32(1), P(Bound, 2)); }
#define f_SafeArrayCreateEx f_SafeArrayCreate
F(SafeArrayCreateVector) { Bound b = { U32(2), I32(1) }; Sa *a = sa_new((u16)U32(0), 1, &b); if (a && !wow_on) a->features |= 0x2000; return (u64)a; } // FADF_CREATEVECTOR chỉ có ở bản 64 bit
#define f_SafeArrayCreateVectorEx f_SafeArrayCreateVector
F(SafeArrayAllocDescriptor) { if (!arg(c, 1)) return E_POINTER; Sa *a = sa_desc(U32(0)); *P(u64, 1) = (u64)a; return a ? S_OK : E_INVALIDARG; }
F(SafeArrayAllocDescriptorEx) { Sa *a = sa_desc(U32(1)); *P(u64, 2) = (u64)a; if (!a) return E_INVALIDARG; u16 vt = (u16)U32(0); *sa_vt(a) = vt; a->size = vt_size(vt); a->features = (u16)(FA_VARTYPE | (vt == 8 ? FA_BSTR : vt == 13 ? FA_UNKNOWN : vt == 9 ? FA_DISPATCH : vt == 12 ? FA_VARIANT : 0)); return S_OK; }
F(SafeArrayAllocData) { Sa *a = P(Sa, 0); if (!a) return E_INVALIDARG; a->data = proc_alloc(sa_count(a) * a->size, true); return a->data ? S_OK : E_OUTOFMEMORY; }
F(SafeArrayDestroy) { return sa_destroy(P(Sa, 0)); }
F(SafeArrayDestroyData) { Sa *a = P(Sa, 0); if (!a) return E_INVALIDARG; if (a->locks) return 0x8002000Du; sa_wipe(a); if (a->data && !(a->features & FA_STATIC)) { proc_free(a->data); a->data = NULL; } return S_OK; }
F(SafeArrayDestroyDescriptor) { sa_free_desc(P(Sa, 0)); return S_OK; }
F(SafeArrayGetDim) { return arg(c, 0) ? P(Sa, 0)->dims : 0; }
F(SafeArrayGetElemsize) { return arg(c, 0) ? P(Sa, 0)->size : 0; }
static u64 sa_bound(Cpu *c, bool up) { Sa *a = P(Sa, 0); u32 d = U32(1); if (!a || !arg(c, 2)) return E_INVALIDARG; if (!d || d > a->dims) return DISP_E_BADINDEX; const Bound *b = &a->b[a->dims - d]; *P(i32, 2) = up ? b->low + (i32)b->n - 1 : b->low; return S_OK; }
F(SafeArrayGetUBound) { return sa_bound(c, true); }
F(SafeArrayGetLBound) { return sa_bound(c, false); }
F(SafeArrayLock) { Sa *a = P(Sa, 0); if (!a) return E_INVALIDARG; a->locks++; return S_OK; }
F(SafeArrayUnlock) { Sa *a = P(Sa, 0); if (!a) return E_INVALIDARG; if (!a->locks) return E_UNEXPECTED; a->locks--; return S_OK; }
F(SafeArrayAccessData) { Sa *a = P(Sa, 0); if (!a || !arg(c, 1)) return E_INVALIDARG; a->locks++; *P(u64, 1) = (u64)a->data; return S_OK; }
F(SafeArrayUnaccessData) { return f_SafeArrayUnlock(c); }
F(SafeArrayPtrOfIndex) { u8 *p = sa_at(P(Sa, 0), P(i32, 1)); *P(u64, 2) = (u64)p; return p ? S_OK : DISP_E_BADINDEX; }
F(SafeArrayGetElement) { Sa *a = P(Sa, 0); u8 *p = sa_at(a, P(i32, 1)); if (!p) return DISP_E_BADINDEX; if (a->features & FA_BSTR) { u64 s = *(u64 *)p; *P(u64, 2) = s ? bstr_new((void *)s, bstr_bytes(s)) : 0; } else if (a->features & FA_VARIANT) { P(Var, 2)->vt = 0; return var_copy(P(Var, 2), (Var *)p); } else { memcpy(P(void, 2), p, a->size); if (a->features & (FA_UNKNOWN | FA_DISPATCH)) com_addref(*(void **)p); } return S_OK; }
F(SafeArrayPutElement) { Sa *a = P(Sa, 0); u8 *p = sa_at(a, P(i32, 1)); if (!p) return DISP_E_BADINDEX; if (a->features & FA_BSTR) { bstr_free(*(u64 *)p); u64 s = arg(c, 2); *(u64 *)p = s ? bstr_new((void *)s, bstr_bytes(s)) : 0; } else if (a->features & FA_VARIANT) return var_copy((Var *)p, P(Var, 2)); else if (a->features & (FA_UNKNOWN | FA_DISPATCH)) { com_addref(P(void, 2)); com_release(*(void **)p); *(u64 *)p = arg(c, 2); } else memcpy(p, P(void, 2), a->size); return S_OK; }
F(SafeArrayCopy) { if (!arg(c, 1)) return E_INVALIDARG; if (!arg(c, 0)) { *P(u64, 1) = 0; return S_OK; } return (*P(u64, 1) = (u64)sa_dup(P(Sa, 0))) ? S_OK : E_OUTOFMEMORY; }
F(SafeArrayCopyData) { Sa *a = P(Sa, 0), *b = P(Sa, 1); if (!a || !b || a->size != b->size || sa_count(a) != sa_count(b)) return E_INVALIDARG; sa_wipe(b); return sa_copy_items(b, a); }
F(SafeArrayRedim) { // chỉ đổi được chiều cuối
    Sa *a = P(Sa, 0); Bound *b = P(Bound, 1); if (!a || !b) return E_INVALIDARG;
    if (a->locks) return 0x8002000Du;
    u64 old = sa_count(a), per = a->b[0].n ? old / a->b[0].n : 1, now = per * b->n;
    if (now < old) { Sa t = *a; (void)t; if (a->features & FA_BSTR) for (u64 i = now; i < old; i++) bstr_free(((u64 *)a->data)[i]); if (a->features & FA_VARIANT) for (u64 i = now; i < old; i++) var_clear((Var *)a->data + i); if (a->features & (FA_UNKNOWN | FA_DISPATCH)) for (u64 i = now; i < old; i++) com_release(((void **)a->data)[i]); }
    u8 *d = proc_realloc(a->data, now * a->size); if (!d) return E_OUTOFMEMORY;
    if (now > old) memset(d + old * a->size, 0, (now - old) * a->size);
    a->data = d; a->b[0] = *b; return S_OK;
}
F(SafeArrayGetVartype) { Sa *a = P(Sa, 0); if (!a || !arg(c, 1)) return E_INVALIDARG; *P(u16, 1) = a->features & FA_VARTYPE ? (u16)*sa_vt(a) : a->features & FA_BSTR ? 8 : a->features & FA_UNKNOWN ? 13 : a->features & FA_VARIANT ? 12 : 0; return S_OK; }
F(SafeArraySetIID) { return S_OK; }
F(SafeArrayGetIID) { memset(P(void, 1), 0, 16); return E_INVALIDARG; }

// ======== oleaut32: VARIANT ========

enum { VT_EMPTY, VT_NULL, VT_I2, VT_I4, VT_R4, VT_R8, VT_CY, VT_DATE, VT_BSTR, VT_DISPATCH, VT_ERROR, VT_BOOL, VT_VARIANT, VT_UNKNOWN, VT_DECIMAL, VT_I1 = 16, VT_UI1, VT_UI2, VT_UI4, VT_I8, VT_UI8, VT_INT, VT_UINT, VT_RECORD = 36, VT_ARRAY = 0x2000, VT_BYREF = 0x4000 };
static bool vt_ok(u16 vt) { u16 b = vt & 0xfff; return !(vt & 0x9000) && (b <= VT_DECIMAL || (b >= VT_I1 && b <= VT_UINT) || b == VT_RECORD) && !(vt & VT_BYREF && b <= VT_NULL && !(vt & VT_ARRAY)); }
static u32 var_clear(Var *v) {
    if (!v) return E_INVALIDARG;
    if (!vt_ok(v->vt)) return DISP_E_BADVARTYPE;
    if (!(v->vt & VT_BYREF)) {
        if (v->vt & VT_ARRAY) { u32 e = sa_destroy(v->p); if (e) return e; }
        else if (v->vt == VT_BSTR) bstr_free(v->q); else if (v->vt == VT_DISPATCH || v->vt == VT_UNKNOWN) com_release(v->p);
    }
    v->vt = VT_EMPTY; return S_OK;
}
static u32 var_copy(Var *to, const Var *from) {
    Var t = *from; if (to == from) return S_OK;
    if (!vt_ok(from->vt)) return DISP_E_BADVARTYPE;
    if (!(t.vt & VT_BYREF)) {
        if (t.vt & VT_ARRAY) { if (t.p && !(t.p = sa_dup(t.p))) return E_OUTOFMEMORY; }
        else if (t.vt == VT_BSTR) { if (t.q) t.q = bstr_new(t.p, bstr_bytes(t.q)); } else if (t.vt == VT_DISPATCH || t.vt == VT_UNKNOWN) com_addref(t.p);
    }
    u32 e = var_clear(to); if (e) return e;
    *to = t; return S_OK;
}
static u32 var_deref(Var *o, const Var *v) { // bản không BYREF, mượn dữ liệu
    *o = *v; if (!(v->vt & VT_BYREF)) return S_OK;
    if (!v->p) return E_INVALIDARG;
    if (v->vt == (VT_BYREF | VT_VARIANT)) { *o = *(Var *)v->p; return o->vt & VT_BYREF ? E_INVALIDARG : S_OK; }
    o->vt = v->vt & ~VT_BYREF; u32 n = o->vt & VT_ARRAY ? 8 : vt_size(o->vt); o->q = 0;
    if (o->vt == VT_DECIMAL) { u16 vt = o->vt; memcpy(o, v->p, 16); o->vt = vt; } else memcpy(&o->q, v->p, n);
    return S_OK;
}
// Ngày kiểu Windows: số ngày từ 30-12-1899, phần lẻ là giờ
static i64 days_civil(i64 y, u32 m, u32 d) { y -= m <= 2; i64 era = (y >= 0 ? y : y - 399) / 400; u32 yoe = (u32)(y - era * 400), doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1, doe = yoe * 365 + yoe / 4 - yoe / 100 + doy; return era * 146097 + (i64)doe - 719468; }
static void civil_days(i64 z, i32 *y, u32 *m, u32 *d) { z += 719468; i64 era = (z >= 0 ? z : z - 146096) / 146097; u32 doe = (u32)(z - era * 146097), yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365, doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153; *d = doy - (153 * mp + 2) / 5 + 1; *m = mp < 10 ? mp + 3 : mp - 9; *y = (i32)(yoe + era * 400 + (*m <= 2)); }
enum { OLE_EPOCH = -25569 }; // 30-12-1899 tính từ 1970
typedef struct { u16 y, m, wd, d, h, mi, s, ms; } SysTime;
static bool date_to_st(double v, SysTime *t) {
    if (v < -657434.0 || v >= 2958466.0) return false;
    double day = trunc(v), frac = fabs(v - day); i64 ms = (i64)(frac * 86400000.0 + 0.5); i64 z = (i64)day; if (ms >= 86400000) { ms -= 86400000; z++; }
    i32 y; u32 m, d; civil_days(z + OLE_EPOCH, &y, &m, &d); *t = (SysTime){ (u16)y, (u16)m, (u16)(((z + 6) % 7 + 7) % 7), (u16)d, (u16)(ms / 3600000), (u16)(ms / 60000 % 60), (u16)(ms / 1000 % 60), 0 }; return true;
}
static double st_to_date(const SysTime *t) { i64 z = days_civil(t->y, t->m, t->d) - OLE_EPOCH; double f = (t->h * 3600 + t->mi * 60 + t->s) / 86400.0; return z < 0 ? (double)z - f : (double)z + f; }
F(VariantTimeToSystemTime) { return date_to_st(argd(c, 0), P(SysTime, 1)); }
F(SystemTimeToVariantTime) { const SysTime *t = P(SysTime, 0); if (!t->m || t->m > 12 || !t->d || t->d > 31 || t->h > 23 || t->mi > 59 || t->s > 59) return 0; double v = st_to_date(t); memcpy(P(void, 1), &v, 8); return 1; }
F(DosDateTimeToVariantTime) { u32 d = U32(0), t = U32(1); SysTime s = { (u16)(1980 + (d >> 9 & 127)), (u16)(d >> 5 & 15), 0, (u16)(d & 31), (u16)(t >> 11 & 31), (u16)(t >> 5 & 63), (u16)((t & 31) * 2), 0 }; if (!s.m || s.m > 12 || !s.d) return 0; double v = st_to_date(&s); memcpy(P(void, 2), &v, 8); return 1; }
F(VariantTimeToDosDateTime) { SysTime s; if (!date_to_st(argd(c, 0), &s) || s.y < 1980 || s.y > 2107) return 0; *P(u16, 1) = (u16)((s.y - 1980) << 9 | s.m << 5 | s.d); *P(u16, 2) = (u16)(s.h << 11 | s.mi << 5 | s.s / 2); return 1; }
static bool parse_date(const char *s, double *v) { int a, b, y, h = 0, m = 0, sec = 0; char ap[4] = ""; SysTime t = { 0 }; if (sscanf(s, "%d-%d-%d%*[ T]%d:%d:%d", &y, &a, &b, &h, &m, &sec) >= 3 && y > 31) {} else if (sscanf(s, "%d/%d/%d %d:%d:%d %3s", &a, &b, &y, &h, &m, &sec, ap) < 3) return false; if (y < 100) y += y < 30 ? 2000 : 1900; if ((ap[0] | 32) == 'p' && h < 12) h += 12; if ((ap[0] | 32) == 'a' && h == 12) h = 0; if (a < 1 || a > 12 || b < 1 || b > 31 || h > 23 || m > 59 || sec > 59) return false; t = (SysTime){ (u16)y, (u16)a, 0, (u16)b, (u16)h, (u16)m, (u16)sec, 0 }; *v = st_to_date(&t); return true; }

static bool money_text(char *p, char *o) { // "$1,234.5", "(5)", " -1,000 ": bỏ dấu tiền, dấu hàng nghìn và ngoặc âm. o ít nhất dài bằng p
    size_t n = strlen(p); bool neg = false, cash = false, dot = false, digit = false; char *w = o;
    if (n > 1 && p[0] == '(' && p[n - 1] == ')') { neg = true; p[n - 1] = 0; p++; }
    for (; *p; p++) {
        if (*p == '$' && !cash && !digit && !dot) cash = true;
        else if ((*p == '-' || *p == '+') && !digit && !dot && w == o && !neg) *w++ = *p;
        else if (*p == ' ' && !digit && !dot) {}
        else if (*p == ',' && digit && !dot) {}
        else if (*p == '.' && !dot) { dot = true; *w++ = *p; }
        else if (*p >= '0' && *p <= '9') { digit = true; *w++ = *p; }
        else if ((*p | 32) == 'e' && digit) { while (*p) *w++ = *p++; break; }
        else return false;
    }
    *w = 0; if (!digit) return false;
    if (neg) { memmove(o + 1, o, strlen(o) + 1); *o = '-'; }
    return true;
}
static bool num_text(const u16 *w, u32 n, double *d, i64 *i, bool *whole) { // số trong chữ; bỏ khoảng trắng hai đầu
    char t[400], *p = t, *e; w2a(w, n, t, sizeof(t)); while (*p == ' ' || *p == '\t') p++;
    size_t k = strlen(p); while (k && (p[k - 1] == ' ' || p[k - 1] == '\t')) p[--k] = 0;
    if (!*p) return false;
    if (p[0] == '&' && (p[1] | 32) == 'h') { *i = (i64)strtoull(p + 2, &e, 16); *d = (double)*i; *whole = true; return !*e; }
    char plain[402]; if (*p != '&' && strpbrk(p, "$,(")) { if (!money_text(p, plain)) return false; p = plain; }
    if ((*p | 32) == 'i' || (*p | 32) == 'n' || strchr(p, 'x') || strchr(p, 'X')) return false;
    *d = strtod(p, &e); if (*e) return false;
    *whole = !strpbrk(p, ".eE"); *i = *whole ? (i64)strtoll(p, NULL, 10) : 0; return true;
}
u32 var_dec_change(void *out, u16 to, const void *in, u16 from) __attribute__((weak)); // nt_them_cuaso2_var.c: DECIMAL
static i64 round_even(double v) { return (i64)nearbyint(v); } // Windows làm tròn về số chẵn
static u32 var_change_ex(Var *out, const Var *src, u16 flags, u16 vt) {
    Var v, r = { .vt = vt }; u32 e = var_deref(&v, src); double d = 0; i64 i = 0; u64 u = 0; bool real = false, big = false;
    if (e) return e;
    if (v.vt == vt) { Var t = { 0 }; if ((e = var_copy(&t, &v))) return e; if (out == src || out->vt) var_clear(out); *out = t; return S_OK; }
    if ((v.vt | vt) & VT_ARRAY || !vt_ok(vt)) return DISP_E_TYPEMISMATCH;
    if ((v.vt == VT_DECIMAL || vt == VT_DECIMAL) && v.vt != VT_NULL && var_dec_change) { Var t = { 0 }; if ((e = var_dec_change(vt == VT_DECIMAL ? (void *)&t : (void *)&t.q, vt, v.vt == VT_DECIMAL ? (const void *)&v : (const void *)&v.q, v.vt))) return e; t.vt = vt; if (out != src || !(src->vt & VT_BYREF)) var_clear(out); *out = t; return S_OK; }
    switch (v.vt) {
    case VT_EMPTY: break;
    case VT_NULL: return DISP_E_TYPEMISMATCH;
    case VT_I2: i = v.i2; break; case VT_I4: case VT_INT: i = v.i4; break; case VT_ERROR: if (vt != VT_BSTR) return DISP_E_TYPEMISMATCH; i = v.i4; break; case VT_I1: i = v.i1; break; case VT_UI1: i = v.u1; break; case VT_UI2: i = v.u2; break; case VT_UI4: case VT_UINT: i = v.u4; break; case VT_I8: i = v.i8; break;
    case VT_UI8: u = v.q; i = (i64)u; big = u >> 63; break;
    case VT_BOOL: i = v.i2 ? -1 : 0; break;
    case VT_R4: d = v.r4; real = true; break; case VT_R8: case VT_DATE: d = v.r8; real = true; break; case VT_CY: d = (double)v.i8 / 10000.0; real = true; break;
    case VT_BSTR: {
        bool whole = false; u32 n = bstr_bytes(v.q) / 2; char t[128]; w2a(v.p, n < 127 ? n : 127, t, sizeof(t));
        if (vt == VT_BOOL) { if (!strcasecmp(t, "true") || !strcasecmp(t, "#TRUE#")) { r.i2 = -1; goto done; } if (!strcasecmp(t, "false") || !strcasecmp(t, "#FALSE#")) { r.i2 = 0; goto done; } }
        if (vt == VT_DATE) { if (parse_date(t, &r.r8)) goto done; return DISP_E_TYPEMISMATCH; } // chữ chỉ có số không phải ngày
        if (!num_text(v.p, n, &d, &i, &whole)) return DISP_E_TYPEMISMATCH;
        real = !whole; break; }
    case VT_UNKNOWN: if (vt == VT_DISPATCH) { static const Guid disp = { 0x20400, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } }; if (!v.p || com_qi(v.p, &disp, &r.p)) return DISP_E_TYPEMISMATCH; goto done; } return DISP_E_TYPEMISMATCH;
    case VT_DISPATCH: if (vt == VT_UNKNOWN) { r.p = v.p; com_addref(r.p); goto done; } return DISP_E_TYPEMISMATCH;
    default: return DISP_E_TYPEMISMATCH;
    }
    if (real && (vt == VT_I1 || vt == VT_I2 || vt == VT_I4 || vt == VT_INT || vt == VT_I8 || vt == VT_UI1 || vt == VT_UI2 || vt == VT_UI4 || vt == VT_UINT || vt == VT_UI8)) { if (!(d > -9.3e18 && d < (vt == VT_UI8 ? 1.85e19 : 9.3e18))) return DISP_E_OVERFLOW; if (vt == VT_UI8 && d >= 9.2e18) { r.q = (u64)d; goto done; } i = round_even(d); }
    if (v.vt == VT_BOOL && i && vt >= VT_UI1 && vt <= VT_UINT && vt != VT_INT && vt != VT_I8) { r.q = vt == VT_UI1 ? 0xff : vt == VT_UI2 ? 0xffff : vt == VT_UI8 ? ~0ull : 0xffffffffu; goto done; } // VARIANT_TRUE là -1 theo bit
    if ((v.vt == VT_I4 || v.vt == VT_INT) && (vt == VT_UI4 || vt == VT_UINT)) { r.u4 = (u32)v.i4; goto done; } // cùng cỡ thì giữ nguyên bit
    #define FIT(lo, hi) do { if (big || i < (lo) || i > (hi)) return DISP_E_OVERFLOW; } while (0)
    switch (vt) {
    case VT_EMPTY: case VT_NULL: break;
    case VT_I1: FIT(-128, 127); r.i1 = (i8)i; break; case VT_UI1: FIT(0, 255); r.u1 = (u8)i; break; case VT_I2: FIT(-32768, 32767); r.i2 = (i16)i; break; case VT_UI2: FIT(0, 65535); r.u2 = (u16)i; break;
    case VT_I4: case VT_INT: FIT(INT32_MIN, INT32_MAX); r.i4 = (i32)i; break; case VT_UI4: case VT_UINT: FIT(0, 0xffffffffll); r.u4 = (u32)i; break; case VT_I8: if (big) return DISP_E_OVERFLOW; r.i8 = i; break; case VT_UI8: if (!big && i < 0) return DISP_E_OVERFLOW; r.q = (u64)i; break;
    case VT_BOOL: r.i2 = (real ? d != 0 : i != 0) ? -1 : 0; break;
    case VT_R4: d = real ? d : (double)i; if (fabs(d) > 3.4028234664e38) return DISP_E_OVERFLOW; r.r4 = (float)d; break;
    case VT_R8: r.r8 = real ? d : big ? (double)u : (double)i; break;
    case VT_DATE: r.r8 = real ? d : (double)i; if (r.r8 < -657434.0 || r.r8 >= 2958466.0) return DISP_E_OVERFLOW; break;
    case VT_CY: d = real ? d : (double)i; if (fabs(d) > 9.2e14) return DISP_E_OVERFLOW; r.i8 = round_even(d * 10000.0); break;
    case VT_BSTR: {
        char t[64];
        if (v.vt == VT_EMPTY) strcpy(t, ""); else if (v.vt == VT_BOOL) { if (flags & 2) strcpy(t, v.i2 ? "True" : "False"); else snprintf(t, sizeof t, "%d", v.i2); } // VARIANT_ALPHABOOL else if (v.vt == VT_UI8) snprintf(t, sizeof(t), "%llu", (unsigned long long)u); else if (v.vt == VT_ERROR) return DISP_E_TYPEMISMATCH;
        else if (v.vt == VT_DATE) { SysTime s; if (!date_to_st(d, &s)) return DISP_E_OVERFLOW; u32 h = s.h % 12 ? s.h % 12 : 12; bool time = d != trunc(d), day = trunc(d) != 0 || !time; size_t n = 0; t[0] = 0; if (day) n = (size_t)snprintf(t, sizeof(t), "%u/%u/%u", s.m, s.d, s.y); if (time) snprintf(t + n, sizeof(t) - n, "%s%u:%02u:%02u %s", day ? " " : "", h, s.mi, s.s, s.h < 12 ? "AM" : "PM"); }
        else if (real) { int top = v.vt == VT_R4 ? 7 : 15; snprintf(t, sizeof(t), "%.*G", top, d); char *x = strstr(t, "E-"); if (x) { int digits = 0; for (char *q = t; q < x; q++) digits += *q >= '0' && *q <= '9'; int after = atoi(x + 2) + digits - 1; if (after <= top) snprintf(t, sizeof(t), "%.*f", after, d); } } else snprintf(t, sizeof(t), "%lld", (long long)i);
        if (!(r.q = bstr_text(t))) return E_OUTOFMEMORY;
        break; }
    default: return DISP_E_TYPEMISMATCH;
    }
done:
    if (out != src || !(src->vt & VT_BYREF)) var_clear(out);
    *out = r; return S_OK;
}
static u32 var_change(Var *out, const Var *src, u16 vt) { return var_change_ex(out, src, 2, vt); }
F(VariantInit) { P(Var, 0)->vt = VT_EMPTY; return 0; }
F(VariantClear) { return var_clear(P(Var, 0)); }
F(VariantCopy) { return arg(c, 0) && arg(c, 1) ? var_copy(P(Var, 0), P(Var, 1)) : E_INVALIDARG; }
F(VariantCopyInd) { Var t; u32 e = var_deref(&t, P(Var, 1)); return e ? e : var_copy(P(Var, 0), &t); }
F(VariantChangeType) { return arg(c, 0) && arg(c, 1) ? var_change_ex(P(Var, 0), P(Var, 1), (u16)U32(2), (u16)U32(3)) : E_INVALIDARG; }
F(VariantChangeTypeEx) { return arg(c, 0) && arg(c, 1) ? var_change_ex(P(Var, 0), P(Var, 1), (u16)U32(3), (u16)U32(4)) : E_INVALIDARG; }
// VarXFromStr, VarBstrFromX: đi qua var_change
static u32 from_text(Cpu *c, u16 vt, u32 n) { Var s = { .vt = VT_BSTR }, o = { 0 }; s.q = bstr_new(P(void, 0), (u32)wlen(P(u16, 0)) * 2); u32 e = var_change(&o, &s, vt); bstr_free(s.q); if (!e) memcpy(P(void, 3), &o.q, n); return e; }
#define FROM(T, vt, n) F(Var##T##FromStr) { return from_text(c, vt, n); }
FROM(I1, VT_I1, 1) FROM(UI1, VT_UI1, 1) FROM(I2, VT_I2, 2) FROM(UI2, VT_UI2, 2) FROM(I4, VT_I4, 4) FROM(UI4, VT_UI4, 4) FROM(I8, VT_I8, 8) FROM(UI8, VT_UI8, 8) FROM(R4, VT_R4, 4) FROM(R8, VT_R8, 8) FROM(Date, VT_DATE, 8) FROM(Bool, VT_BOOL, 2) FROM(Cy, VT_CY, 8)
static u32 to_text(Cpu *c, u16 vt) { Var s = { .vt = vt }, o = { 0 }; if (vt == VT_R8 || vt == VT_DATE) s.r8 = argd(c, 0); else if (vt == VT_R4) s.r4 = argf(c, 0); else s.q = arg(c, 0); u32 e = var_change(&o, &s, VT_BSTR); *P(u64, 3) = e ? 0 : o.q; return e; }
#define TO(T, vt) F(VarBstrFrom##T) { return to_text(c, vt); }
TO(I1, VT_I1) TO(UI1, VT_UI1) TO(I2, VT_I2) TO(UI2, VT_UI2) TO(I4, VT_I4) TO(UI4, VT_UI4) TO(I8, VT_I8) TO(UI8, VT_UI8) TO(R4, VT_R4) TO(R8, VT_R8) TO(Date, VT_DATE) TO(Bool, VT_BOOL) TO(Cy, VT_CY)
F(VarBstrCat) { u32 a = bstr_bytes(arg(c, 0)), b = bstr_bytes(arg(c, 1)); u64 r = bstr_new(NULL, a + b); if (!r) return E_OUTOFMEMORY; if (a) memcpy((void *)r, P(void, 0), a); if (b) memcpy((u8 *)r + a, P(void, 1), b); *P(u64, 2) = r; return S_OK; }
F(VarBstrCmp) { // 0 nhỏ hơn, 1 bằng, 2 lớn hơn
    u32 a = bstr_bytes(arg(c, 0)) / 2, b = bstr_bytes(arg(c, 1)) / 2, i = 0; const u16 *x = P(u16, 0), *y = P(u16, 1); bool ci = U32(3) & 1; if (!a || !b) return a == b ? 1 : a ? 2 : 0;
    for (; i < a && i < b; i++) { u16 p = ci ? upper16(x[i]) : x[i], q = ci ? upper16(y[i]) : y[i]; if (p != q) return p < q ? 0 : 2; }
    return a == b ? 1 : a < b ? 0 : 2;
}
F(VarCmp) { Var a, b, x = { 0 }, y = { 0 }; u32 e; if ((e = var_deref(&a, P(Var, 0))) || (e = var_deref(&b, P(Var, 1)))) return e; if (a.vt == VT_NULL || b.vt == VT_NULL) return 3; if (a.vt == VT_BSTR && b.vt == VT_BSTR) { c->r[RCX] = a.q; c->r[RDX] = b.q; c->r[R9] = c->r[R9]; return f_VarBstrCmp(c); } if (var_change(&x, &a, VT_R8) || var_change(&y, &b, VT_R8)) return DISP_E_TYPEMISMATCH; return x.r8 < y.r8 ? 0 : x.r8 == y.r8 ? 1 : 2; }
F(LHashValOfNameSysA) { u32 h = 0x0DEADBEE; for (const char *s = P(char, 2); s && *s; s++) h = h * 37 + (u32)(*s >= 'a' && *s <= 'z' ? *s - 32 : *s); return (u32)U32(0) << 24 | (h % 65599); }
F(LHashValOfNameSys) { u32 h = 0x0DEADBEE; for (const u16 *s = P(u16, 2); s && *s; s++) h = h * 37 + upper16(*s); return (u32)U32(0) << 24 | (h % 65599); }
F(OaBuildVersion) { return 0x23A00000u | 0x0FA8; }
#include "nt_com_rpc.h"
#include "nt_com_typelib.h"
F(CreateStdDispatch) { if (P(u64, 3)) *P(u64, 3) = 0; return E_NOTIMPL; }
F(CreateDispTypeInfo) { if (P(u64, 2)) *P(u64, 2) = 0; return E_NOTIMPL; }
F(DispGetParam) { // (DISPPARAMS, vị trí, kiểu, out, *lỗi)
    struct { Var *a; i32 *named; u32 n, named_n; } *d = P(void, 0); u32 i = U32(1); for (u32 k = 0; k < d->named_n; k++) if (d->named[k] == (i32)i) { return var_change(P(Var, 3), &d->a[k], (u16)U32(2)); }
    if (i >= d->n - d->named_n) return 0x80020004u;
    u32 e = var_change(P(Var, 3), &d->a[d->n - 1 - i], (u16)U32(2)); if (e && P(u32, 4)) *P(u32, 4) = d->n - 1 - i; return e;
}
F(DispCallFunc) { // (đối tượng, lệch vtbl, quy ước, kiểu trả, số, kiểu[], tham số[], kết quả)
    u32 n = U32(4), k = 0; u16 *vt = P(u16, 5), ret = (u16)U32(3); Var **v = P(Var *, 6), *out = P(Var, 7); u64 a[32]; if (n > 30) return E_INVALIDARG;
    if (arg(c, 0)) a[k++] = arg(c, 0);
    for (u32 i = 0; i < n; i++, k++) { a[k] = vt[i] == VT_VARIANT || vt[i] == VT_DECIMAL ? (u64)v[i] : v[i]->q; if (k < 4 && (vt[i] == VT_R8 || vt[i] == VT_DATE || vt[i] == VT_R4)) c->x[k].q[0] = v[i]->q; }
    u64 fn = arg(c, 0) ? *(u64 *)(*(u64 *)arg(c, 0) + arg(c, 1)) : arg(c, 1), r = guest_call(c, fn, (int)k, a);
    if (out) { out->vt = ret; out->q = ret == VT_R8 || ret == VT_DATE ? c->x[0].q[0] : ret == VT_R4 ? c->x[0].d[0] : r; if (ret == 24) out->vt = 0; }
    return S_OK;
}

// ---- IErrorInfo ----
static const Guid IID_IErrorInfo = { 0x1CF2B120, 0x547D, 0x101B, { 0x8E, 0x65, 0x08, 0, 0x2B, 0x2B, 0xD1, 0x19 } }, IID_ICreateErrorInfo = { 0x22F03340, 0x547D, 0x101B, { 0x8E, 0x65, 0x08, 0, 0x2B, 0x2B, 0xD1, 0x19 } };
typedef struct { u64 vt, vt2; _Atomic u32 ref; Guid guid; u64 text[3]; u32 context; } ErrInfo; // text: nguồn, mô tả, tệp giúp
#define EI2(p) ((ErrInfo *)((u64)(p) - 8))
static u32 ei_query(ErrInfo *e, const Guid *g, u64 *o) { if (guid_eq(g, &IID_IUnknown) || guid_eq(g, &IID_IErrorInfo)) *o = (u64)e; else if (guid_eq(g, &IID_ICreateErrorInfo)) *o = (u64)&e->vt2; else { *o = 0; return missing_iid(g); } atomic_fetch_add(&e->ref, 1); return S_OK; }
static u32 ei_drop(ErrInfo *e) { u32 n = atomic_fetch_sub(&e->ref, 1) - 1; if (!n) { for (int i = 0; i < 3; i++) bstr_free(e->text[i]); free(e); } return n; }
F(ei_qi) { return ei_query(P(ErrInfo, 0), P(Guid, 1), P(u64, 2)); }
F(ei_addref) { return atomic_fetch_add(&P(ErrInfo, 0)->ref, 1) + 1; }
F(ei_release) { return ei_drop(P(ErrInfo, 0)); }
F(ei_guid) { *P(Guid, 1) = P(ErrInfo, 0)->guid; return S_OK; }
static u64 ei_text(Cpu *c, int i) { u64 s = P(ErrInfo, 0)->text[i]; *P(u64, 1) = s ? bstr_new((void *)s, bstr_bytes(s)) : 0; return S_OK; }
F(ei_source) { return ei_text(c, 0); }
F(ei_desc) { return ei_text(c, 1); }
F(ei_help) { return ei_text(c, 2); }
F(ei_context) { *P(u32, 1) = P(ErrInfo, 0)->context; return S_OK; }
F(ei2_qi) { return ei_query(EI2(arg(c, 0)), P(Guid, 1), P(u64, 2)); }
F(ei2_addref) { return atomic_fetch_add(&EI2(arg(c, 0))->ref, 1) + 1; }
F(ei2_release) { return ei_drop(EI2(arg(c, 0))); }
F(ei2_guid) { EI2(arg(c, 0))->guid = *P(Guid, 1); return S_OK; }
static u64 ei2_text(Cpu *c, int i) { ErrInfo *e = EI2(arg(c, 0)); bstr_free(e->text[i]); e->text[i] = arg(c, 1) ? bstr_new(P(void, 1), (u32)wlen(P(u16, 1)) * 2) : 0; return S_OK; }
F(ei2_source) { return ei2_text(c, 0); }
F(ei2_desc) { return ei2_text(c, 1); }
F(ei2_help) { return ei2_text(c, 2); }
F(ei2_context) { EI2(arg(c, 0))->context = U32(1); return S_OK; }
F(CreateErrorInfo) {
    static const ApiFn a[] = { f_ei_qi, f_ei_addref, f_ei_release, f_ei_guid, f_ei_source, f_ei_desc, f_ei_help, f_ei_context }, b[] = { f_ei2_qi, f_ei2_addref, f_ei2_release, f_ei2_guid, f_ei2_source, f_ei2_desc, f_ei2_help, f_ei2_context };
    ErrInfo *e = calloc(1, sizeof(*e)); if (!e || !arg(c, 0)) { free(e); return E_INVALIDARG; }
    e->vt = com_vtable("IErrorInfo", a, 8); e->vt2 = com_vtable("ICreateErrorInfo", b, 8); atomic_init(&e->ref, 1); *P(u64, 0) = (u64)&e->vt2; return S_OK;
}
static __thread void *thread_error;
F(SetErrorInfo) { void *n = P(void, 1); com_addref(n); com_release(thread_error); thread_error = n; return S_OK; }
F(GetErrorInfo) { if (!arg(c, 1)) return E_INVALIDARG; *P(u64, 1) = (u64)thread_error; thread_error = NULL; return *P(u64, 1) ? S_OK : S_FALSE; }

F(RegisterActiveObject) { if (P(u32, 3)) *P(u32, 3) = 1; return S_OK; }
F(RevokeActiveObject) { return S_OK; }
F(GetActiveObject) { if (P(u64, 2)) *P(u64, 2) = 0; return 0x800401E3u; } // MK_E_UNAVAILABLE
F(OleLoadPicture) { if (P(u64, 4)) *P(u64, 4) = 0; return E_NOTIMPL; }
F(OleLoadPicturePath) { if (P(u64, 5)) *P(u64, 5) = 0; return E_NOTIMPL; }
F(OleCreatePictureIndirect) { if (P(u64, 3)) *P(u64, 3) = 0; return E_NOTIMPL; }
F(OleCreateFontIndirect) { if (P(u64, 2)) *P(u64, 2) = 0; return E_NOTIMPL; }

// PROPVARIANT cùng khuôn với VARIANT, thêm vài kiểu
static void prop_clear(Var *v) { if (!v) return; u16 t = v->vt; if (t == 30 || t == 31 || t == 72 || t == 71) proc_free(v->p); else if (t == 65 || t == 70) proc_free((void *)v->rec[1]); else if (t & 0x1000) { if ((t & 0xfff) == 30 || (t & 0xfff) == 31) for (u32 i = 0; i < v->u4; i++) proc_free(((void **)v->rec[1])[i]); proc_free((void *)v->rec[1]); } else if (t >= 66 && t <= 69) com_release(v->p); else if (vt_ok(t)) var_clear(v); memset(v, 0, 24); }
static bool prop_ok(u16 vt) { // các kiểu PROPVARIANT được phép mang
    u16 t = vt & 0xfff; if (vt & 0x8000 || (vt & 0x1000 && vt & 0x6000)) return false;
    return t <= VT_DECIMAL ? t != 15 : (t >= VT_I1 && t <= VT_UINT) || t == 30 || t == 31 || (t >= 64 && t <= 73);
}
F(PropVariantClear) { Var *v = P(Var, 0); if (!v) return S_OK; if (!prop_ok(v->vt)) return 0x80030057u; prop_clear(v); return S_OK; } // STG_E_INVALIDPARAMETER
F(FreePropVariantArray) { for (u32 i = 0; i < U32(0); i++) prop_clear(P(Var, 1) + i); return S_OK; }
F(PropVariantCopy) {
    Var *o = P(Var, 0); const Var *v = P(Var, 1); u16 t = v->vt; *o = *v;
    if (t == 30 || t == 31) { size_t n = t == 30 ? strlen(v->p) + 1 : (wlen(v->p) + 1) * 2; o->p = proc_alloc(n, false); if (!o->p) return E_OUTOFMEMORY; memcpy(o->p, v->p, n); }
    else if (t == 72) { o->p = proc_alloc(16, false); if (!o->p) return E_OUTOFMEMORY; memcpy(o->p, v->p, 16); }
    else if (t == 65 || t == 70 || (t & 0x1000 && vt_size(t & 0xfff) && (t & 0xfff) != 8 && (t & 0xfff) != 12)) { u64 n = v->u4 * (u64)(t & 0x1000 ? vt_size(t & 0xfff) : 1); void *p = proc_alloc(n, false); if (!p) return E_OUTOFMEMORY; memcpy(p, (void *)v->rec[1], n); o->rec[1] = (u64)p; }
    else if (t >= 66 && t <= 69) com_addref(v->p); else if (vt_ok(t)) { o->vt = 0; return var_copy(o, v); } else return DISP_E_BADVARTYPE;
    return S_OK;
}

// Var<đích>From<nguồn>: đổi giữa hai kiểu số, đi qua var_change
static u32 num_to_num(Cpu *c, u16 from, u16 to, u32 n) { Var s = { .vt = from }, o = { 0 }; if (!arg(c, 1)) return E_INVALIDARG; if (from == VT_R8 || from == VT_DATE) s.r8 = argd(c, 0); else if (from == VT_R4) s.r4 = argf(c, 0); else s.q = arg(c, 0); u32 e = var_change(&o, &s, to); if (!e) memcpy(P(void, 1), &o.q, n); return e; }
#define NUM(D, S, d, s, n) F(Var##D##From##S) { return num_to_num(c, s, d, n); }
NUM(UI1, I2, VT_UI1, VT_I2, 1) NUM(UI1, I4, VT_UI1, VT_I4, 1) NUM(UI1, I8, VT_UI1, VT_I8, 1) NUM(UI1, R4, VT_UI1, VT_R4, 1) NUM(UI1, R8, VT_UI1, VT_R8, 1) NUM(UI1, Cy, VT_UI1, VT_CY, 1) NUM(UI1, Date, VT_UI1, VT_DATE, 1) NUM(UI1, Bool, VT_UI1, VT_BOOL, 1) NUM(UI1, I1, VT_UI1, VT_I1, 1) NUM(UI1, UI2, VT_UI1, VT_UI2, 1) NUM(UI1, UI4, VT_UI1, VT_UI4, 1) NUM(UI1, UI8, VT_UI1, VT_UI8, 1)
NUM(I2, UI1, VT_I2, VT_UI1, 2) NUM(I2, I4, VT_I2, VT_I4, 2) NUM(I2, I8, VT_I2, VT_I8, 2) NUM(I2, R4, VT_I2, VT_R4, 2) NUM(I2, R8, VT_I2, VT_R8, 2) NUM(I2, Cy, VT_I2, VT_CY, 2) NUM(I2, Date, VT_I2, VT_DATE, 2) NUM(I2, Bool, VT_I2, VT_BOOL, 2) NUM(I2, I1, VT_I2, VT_I1, 2) NUM(I2, UI2, VT_I2, VT_UI2, 2) NUM(I2, UI4, VT_I2, VT_UI4, 2) NUM(I2, UI8, VT_I2, VT_UI8, 2)
NUM(I4, UI1, VT_I4, VT_UI1, 4) NUM(I4, I2, VT_I4, VT_I2, 4) NUM(I4, I8, VT_I4, VT_I8, 4) NUM(I4, R4, VT_I4, VT_R4, 4) NUM(I4, R8, VT_I4, VT_R8, 4) NUM(I4, Cy, VT_I4, VT_CY, 4) NUM(I4, Date, VT_I4, VT_DATE, 4) NUM(I4, Bool, VT_I4, VT_BOOL, 4) NUM(I4, I1, VT_I4, VT_I1, 4) NUM(I4, UI2, VT_I4, VT_UI2, 4) NUM(I4, UI4, VT_I4, VT_UI4, 4) NUM(I4, UI8, VT_I4, VT_UI8, 4)
NUM(I8, UI1, VT_I8, VT_UI1, 8) NUM(I8, I2, VT_I8, VT_I2, 8) NUM(I8, I4, VT_I8, VT_I4, 8) NUM(I8, R4, VT_I8, VT_R4, 8) NUM(I8, R8, VT_I8, VT_R8, 8) NUM(I8, Cy, VT_I8, VT_CY, 8) NUM(I8, Date, VT_I8, VT_DATE, 8) NUM(I8, Bool, VT_I8, VT_BOOL, 8) NUM(I8, I1, VT_I8, VT_I1, 8) NUM(I8, UI2, VT_I8, VT_UI2, 8) NUM(I8, UI4, VT_I8, VT_UI4, 8) NUM(I8, UI8, VT_I8, VT_UI8, 8)
NUM(R4, UI1, VT_R4, VT_UI1, 4) NUM(R4, I2, VT_R4, VT_I2, 4) NUM(R4, I4, VT_R4, VT_I4, 4) NUM(R4, I8, VT_R4, VT_I8, 4) NUM(R4, R8, VT_R4, VT_R8, 4) NUM(R4, Cy, VT_R4, VT_CY, 4) NUM(R4, Date, VT_R4, VT_DATE, 4) NUM(R4, Bool, VT_R4, VT_BOOL, 4) NUM(R4, I1, VT_R4, VT_I1, 4) NUM(R4, UI2, VT_R4, VT_UI2, 4) NUM(R4, UI4, VT_R4, VT_UI4, 4) NUM(R4, UI8, VT_R4, VT_UI8, 4)
NUM(R8, UI1, VT_R8, VT_UI1, 8) NUM(R8, I2, VT_R8, VT_I2, 8) NUM(R8, I4, VT_R8, VT_I4, 8) NUM(R8, I8, VT_R8, VT_I8, 8) NUM(R8, R4, VT_R8, VT_R4, 8) NUM(R8, Cy, VT_R8, VT_CY, 8) NUM(R8, Date, VT_R8, VT_DATE, 8) NUM(R8, Bool, VT_R8, VT_BOOL, 8) NUM(R8, I1, VT_R8, VT_I1, 8) NUM(R8, UI2, VT_R8, VT_UI2, 8) NUM(R8, UI4, VT_R8, VT_UI4, 8) NUM(R8, UI8, VT_R8, VT_UI8, 8)
NUM(Cy, UI1, VT_CY, VT_UI1, 8) NUM(Cy, I2, VT_CY, VT_I2, 8) NUM(Cy, I4, VT_CY, VT_I4, 8) NUM(Cy, I8, VT_CY, VT_I8, 8) NUM(Cy, R4, VT_CY, VT_R4, 8) NUM(Cy, R8, VT_CY, VT_R8, 8) NUM(Cy, Date, VT_CY, VT_DATE, 8) NUM(Cy, Bool, VT_CY, VT_BOOL, 8) NUM(Cy, I1, VT_CY, VT_I1, 8) NUM(Cy, UI2, VT_CY, VT_UI2, 8) NUM(Cy, UI4, VT_CY, VT_UI4, 8) NUM(Cy, UI8, VT_CY, VT_UI8, 8)
NUM(Date, UI1, VT_DATE, VT_UI1, 8) NUM(Date, I2, VT_DATE, VT_I2, 8) NUM(Date, I4, VT_DATE, VT_I4, 8) NUM(Date, I8, VT_DATE, VT_I8, 8) NUM(Date, R4, VT_DATE, VT_R4, 8) NUM(Date, R8, VT_DATE, VT_R8, 8) NUM(Date, Cy, VT_DATE, VT_CY, 8) NUM(Date, Bool, VT_DATE, VT_BOOL, 8) NUM(Date, I1, VT_DATE, VT_I1, 8) NUM(Date, UI2, VT_DATE, VT_UI2, 8) NUM(Date, UI4, VT_DATE, VT_UI4, 8) NUM(Date, UI8, VT_DATE, VT_UI8, 8)
NUM(Bool, UI1, VT_BOOL, VT_UI1, 2) NUM(Bool, I2, VT_BOOL, VT_I2, 2) NUM(Bool, I4, VT_BOOL, VT_I4, 2) NUM(Bool, I8, VT_BOOL, VT_I8, 2) NUM(Bool, R4, VT_BOOL, VT_R4, 2) NUM(Bool, R8, VT_BOOL, VT_R8, 2) NUM(Bool, Cy, VT_BOOL, VT_CY, 2) NUM(Bool, Date, VT_BOOL, VT_DATE, 2) NUM(Bool, I1, VT_BOOL, VT_I1, 2) NUM(Bool, UI2, VT_BOOL, VT_UI2, 2) NUM(Bool, UI4, VT_BOOL, VT_UI4, 2) NUM(Bool, UI8, VT_BOOL, VT_UI8, 2)
NUM(I1, UI1, VT_I1, VT_UI1, 1) NUM(I1, I2, VT_I1, VT_I2, 1) NUM(I1, I4, VT_I1, VT_I4, 1) NUM(I1, I8, VT_I1, VT_I8, 1) NUM(I1, R4, VT_I1, VT_R4, 1) NUM(I1, R8, VT_I1, VT_R8, 1) NUM(I1, Cy, VT_I1, VT_CY, 1) NUM(I1, Date, VT_I1, VT_DATE, 1) NUM(I1, Bool, VT_I1, VT_BOOL, 1) NUM(I1, UI2, VT_I1, VT_UI2, 1) NUM(I1, UI4, VT_I1, VT_UI4, 1) NUM(I1, UI8, VT_I1, VT_UI8, 1)
NUM(UI2, UI1, VT_UI2, VT_UI1, 2) NUM(UI2, I2, VT_UI2, VT_I2, 2) NUM(UI2, I4, VT_UI2, VT_I4, 2) NUM(UI2, I8, VT_UI2, VT_I8, 2) NUM(UI2, R4, VT_UI2, VT_R4, 2) NUM(UI2, R8, VT_UI2, VT_R8, 2) NUM(UI2, Cy, VT_UI2, VT_CY, 2) NUM(UI2, Date, VT_UI2, VT_DATE, 2) NUM(UI2, Bool, VT_UI2, VT_BOOL, 2) NUM(UI2, I1, VT_UI2, VT_I1, 2) NUM(UI2, UI4, VT_UI2, VT_UI4, 2) NUM(UI2, UI8, VT_UI2, VT_UI8, 2)
NUM(UI4, UI1, VT_UI4, VT_UI1, 4) NUM(UI4, I2, VT_UI4, VT_I2, 4) NUM(UI4, I4, VT_UI4, VT_I4, 4) NUM(UI4, I8, VT_UI4, VT_I8, 4) NUM(UI4, R4, VT_UI4, VT_R4, 4) NUM(UI4, R8, VT_UI4, VT_R8, 4) NUM(UI4, Cy, VT_UI4, VT_CY, 4) NUM(UI4, Date, VT_UI4, VT_DATE, 4) NUM(UI4, Bool, VT_UI4, VT_BOOL, 4) NUM(UI4, I1, VT_UI4, VT_I1, 4) NUM(UI4, UI2, VT_UI4, VT_UI2, 4) NUM(UI4, UI8, VT_UI4, VT_UI8, 4)
NUM(UI8, UI1, VT_UI8, VT_UI1, 8) NUM(UI8, I2, VT_UI8, VT_I2, 8) NUM(UI8, I4, VT_UI8, VT_I4, 8) NUM(UI8, I8, VT_UI8, VT_I8, 8) NUM(UI8, R4, VT_UI8, VT_R4, 8) NUM(UI8, R8, VT_UI8, VT_R8, 8) NUM(UI8, Cy, VT_UI8, VT_CY, 8) NUM(UI8, Date, VT_UI8, VT_DATE, 8) NUM(UI8, Bool, VT_UI8, VT_BOOL, 8) NUM(UI8, I1, VT_UI8, VT_I1, 8) NUM(UI8, UI2, VT_UI8, VT_UI2, 8) NUM(UI8, UI4, VT_UI8, VT_UI4, 8)

// ======== propsys: đọc PROPVARIANT ========

typedef struct { Guid fmt; u32 pid; } PropKey;
static u32 pv_text(const Var *v, u64 *out) { // chữ do CoTaskMemAlloc cấp
    Var o = { 0 }; *out = 0; if (v->vt == 31) { size_t n = v->p ? 2 * wlen(v->p) + 2 : 2; u16 *t = proc_alloc(n, true); if (!t) return E_OUTOFMEMORY; if (v->p) memcpy(t, v->p, n); *out = (u64)t; return S_OK; }
    if (v->vt == 30) return (*out = (u64)task_text(v->p ? v->p : "")) ? S_OK : E_OUTOFMEMORY;
    if (v->vt == 72 && v->p) { char t[40]; guid_text(v->p, t); return (*out = (u64)task_text(t)) ? S_OK : E_OUTOFMEMORY; }
    if (v->vt == VT_EMPTY || v->vt == VT_NULL) return (*out = (u64)task_text("")) ? S_OK : E_OUTOFMEMORY;
    u32 e = var_change(&o, v, VT_BSTR); if (e) return e; size_t n = bstr_bytes(o.q) + 2; u16 *t = proc_alloc(n, true); if (t) memcpy(t, o.p, n - 2); bstr_free(o.q); *out = (u64)t; return t ? S_OK : E_OUTOFMEMORY;
}
static u32 pv_num(Cpu *c, u16 vt, u32 n) { Var o = { 0 }, s = *P(Var, 0); u64 b = 0; if (s.vt == 31) { if (!(b = bstr_new(s.p, (u32)wlen(s.p) * 2))) return E_OUTOFMEMORY; s.vt = VT_BSTR; s.q = b; } u32 e = var_change(&o, &s, vt); bstr_free(b); if (!e) memcpy(P(void, 1), &o.q, n); return e; }
F(PropVariantToStringAlloc) { return P(u64, 1) ? pv_text(P(Var, 0), P(u64, 1)) : E_INVALIDARG; }
F(PropVariantToString) { u64 t; u32 e = pv_text(P(Var, 0), &t), cap = U32(2); if (e) return e; size_t n = wlen((u16 *)t), k = n < cap ? n : cap ? cap - 1 : 0; if (cap) { memcpy(P(void, 1), (void *)t, 2 * k); P(u16, 1)[k] = 0; } proc_free((void *)t); return k < n ? 0x8007007Au : S_OK; }
F(PropVariantToUInt32) { return pv_num(c, VT_UI4, 4); }
F(PropVariantToInt32) { return pv_num(c, VT_I4, 4); }
F(PropVariantToUInt64) { return pv_num(c, VT_UI8, 8); }
F(PropVariantToInt64) { return pv_num(c, VT_I8, 8); }
F(PropVariantToDouble) { return pv_num(c, VT_R8, 8); }
F(PropVariantToBoolean) { u16 v = 0; Var o = { 0 }; u32 e = var_change(&o, P(Var, 0), VT_BOOL); v = o.u2; if (!e) *P(u32, 1) = v != 0; return e; }
F(PropVariantToUInt32WithDefault) { Var o = { 0 }; return var_change(&o, P(Var, 0), VT_UI4) ? U32(1) : o.u4; }
F(PropVariantToInt32WithDefault) { Var o = { 0 }; return var_change(&o, P(Var, 0), VT_I4) ? U32(1) : o.u4; }
F(PropVariantToBooleanWithDefault) { Var o = { 0 }; return var_change(&o, P(Var, 0), VT_BOOL) ? U32(1) : o.u2 != 0; }
F(PropVariantToGUID) { const Var *v = P(Var, 0); if (v->vt == 72 && v->p) { *P(Guid, 1) = *(Guid *)v->p; return S_OK; } return E_INVALIDARG; }
F(PSStringFromPropertyKey) { char t[60]; const PropKey *k = P(PropKey, 0); guid_text(&k->fmt, t); sprintf(t + 38, " %u", k->pid); if (strlen(t) + 1 > U32(2)) return 0x8007007Au; a2w(t, -1, P(u16, 1), U32(2)); return S_OK; }
F(PSPropertyKeyFromString) { char t[80]; w2a(P(u16, 0), -1, t, sizeof(t)); PropKey k; char *e; if (strlen(t) < 40) return E_INVALIDARG; char keep = t[38]; t[38] = 0; bool ok = guid_parse(t, &k.fmt); t[38] = keep; k.pid = (u32)strtoul(t + 38 + strspn(t + 38, " ,"), &e, 10); if (!ok || *e) return E_INVALIDARG; *P(PropKey, 1) = k; return S_OK; }
F(PSGetNameFromPropertyKey) { if (P(u64, 1)) *P(u64, 1) = 0; return 0x8002802Bu; } // TYPE_E_ELEMENTNOTFOUND
F(PSGetPropertyKeyFromName) { return 0x8002802Bu; }
F(PSGetPropertyDescription) { if (P(u64, 2)) *P(u64, 2) = 0; return 0x8002802Bu; }

// ======== cfgmgr32: cây thiết bị trống ========

enum { CR_NO_SUCH_DEVNODE = 13, CR_INVALID_NOTIFY = 0x1d };
F(CM_Register_Notification) { if (P(u64, 3)) *P(u64, 3) = 0x434D4E; return 0; } // không có thiết bị nào cắm vào rút ra để báo
F(CM_Unregister_Notification) { return arg(c, 0) == 0x434D4E ? 0 : CR_INVALID_NOTIFY; }
F(CM_MapCrToWin32Err) { return U32(0) ? U32(1) : 0; }

// ======== IShellLink và IPersistFile: ghi đọc tệp .lnk theo tài liệu MS-SHLLINK ========

enum { L_PATH, L_DESC, L_REL, L_DIR, L_ARGS, L_ICON, L_N };
typedef struct { u64 vt[3]; _Atomic u32 ref; i32 icon; u32 show, attr; char *s[L_N], *file; u16 hotkey; bool dirty; void *store; } Link; // vt: IShellLinkW, IShellLinkA, IPersistFile
static const Guid IID_LinkW = { 0x214F9, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } }, IID_LinkA = { 0x214EE, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } }, IID_IPersist = { 0x10C, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } },
    IID_IPersistFile = { 0x10B, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } }, CLSID_ShellLink = { 0x21401, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } };
// Mỗi hàm viết một lần: l là đối tượng, w cho biết bản W hay A
#define LINK(n) static u64 link_##n(Cpu *c UNUSED, Link *l UNUSED, bool w UNUSED); F(lw_##n) { return link_##n(c, P(Link, 0), true); } F(la_##n) { return link_##n(c, (Link *)(arg(c, 0) - 8), false); } static u64 link_##n(Cpu *c UNUSED, Link *l UNUSED, bool w UNUSED)
// Lối tắt còn là kho thuộc tính: bộ cài (Inno Setup) đặt AppUserModelID qua đó rồi mới ghi tệp
static u32 link_store(Link *l, u64 *o) {
    static const Guid st = { 0x886D8EEB, 0x8CF2, 0x4446, { 0x8D, 0x02, 0xCD, 0xBA, 0x1D, 0xBD, 0xCF, 0x99 } };
    if (!l->store) {
        u64 a[2] = { (u64)&st, (u64)&l->store };
        const u32 e = self ? (u32)guest_call(&self->cpu, api_address("propsys", "PSCreateMemoryPropertyStore"), 2, a) : E_UNEXPECTED;
        if (e) { *o = 0; return e; }
    }
    return com_qi(l->store, &st, (void **)o);
}
static u32 link_query(Link *l, const Guid *g, u64 *o) {
    if (!o) return E_POINTER;
    if (g->a == 0x886D8EEB && g->b == 0x8CF2 && g->c == 0x4446) return link_store(l, o);
    int k = guid_eq(g, &IID_IUnknown) || guid_eq(g, &IID_LinkW) ? 0 : guid_eq(g, &IID_LinkA) ? 1 : guid_eq(g, &IID_IPersistFile) || guid_eq(g, &IID_IPersist) ? 2 : -1;
    *o = k < 0 ? 0 : (u64)&l->vt[k]; if (k < 0) return E_NOINTERFACE;
    atomic_fetch_add(&l->ref, 1); return S_OK;
}
static u32 link_drop(Link *l) { u32 n = atomic_fetch_sub(&l->ref, 1) - 1; if (!n) { for (int i = 0; i < L_N; i++) free(l->s[i]); free(l->file); com_release(l->store); free(l); } return n; }
static void link_put(Link *l, int i, const void *s, bool w) { free(l->s[i]); l->s[i] = NULL; if (s) { size_t n = w ? w2a(s, -1, NULL, 0) : strlen(s); l->s[i] = malloc(n + 1); if (l->s[i]) { if (w) w2a(s, -1, l->s[i], n + 1); else strcpy(l->s[i], s); } } l->dirty = true; }
static u64 link_out(Link *l, int i, void *o, i32 cap, bool w) { const char *s = l->s[i] ? l->s[i] : ""; if (!o || cap < 1) return E_INVALIDARG; if (w) { a2w(s, -1, o, (size_t)cap); ((u16 *)o)[cap - 1] = 0; } else snprintf(o, (size_t)cap, "%s", s); return S_OK; }
LINK(qi) { u32 hr = link_query(l, P(Guid, 1), P(u64, 2)); return hr == E_NOINTERFACE ? missing_iid(P(Guid, 1)) : hr; }
LINK(addref) { return atomic_fetch_add(&l->ref, 1) + 1; }
LINK(release) { return link_drop(l); }
LINK(getpath) { if (P(void, 3)) memset(P(void, 3), 0, w ? 592 : 320); if (P(u32, 3)) *P(u32, 3) = l->attr; u64 r = link_out(l, L_PATH, P(void, 1), I32(2), w); return r ? r : l->s[L_PATH] ? S_OK : S_FALSE; }
// Keep one target for both IShellLink interfaces and IPersistFile. Shell32
// owns the PIDL format, and each caller gets its own task-allocated copy.
LINK(getid) {
    u64 *out = P(u64, 1);
    if (!out) return E_POINTER;
    *out = 0;
    if (!l->s[L_PATH] || !*l->s[L_PATH]) return S_FALSE;
    u16 *path = task_text(l->s[L_PATH]);
    if (!path) return E_OUTOFMEMORY;
    u64 a = (u64)path;
    *out = guest_call(c, api_address("shell32", "ILCreateFromPathW"), 1, &a);
    proc_free(path);
    return *out ? S_OK : E_FAIL;
}
LINK(setid) {
    u16 path[4096];
    if (!arg(c, 1)) return E_INVALIDARG;
    u64 a[] = { arg(c, 1), (u64)path, sizeof(path) / sizeof(*path), 0 };
    if (!guest_call(c, api_address("shell32", "SHGetPathFromIDListEx"), 4, a)) return E_INVALIDARG;
    size_t size = w2a(path, -1, NULL, 0) + 1;
    char *target = malloc(size);
    if (!target) return E_OUTOFMEMORY;
    w2a(path, -1, target, size);
    free(l->s[L_PATH]);
    l->s[L_PATH] = target;
    l->dirty = true;
    char h[4096]; struct stat st;
    l->attr = path_host(target, h, sizeof(h)) && !stat(h, &st) && S_ISDIR(st.st_mode) ? 0x10 : 0x20;
    return S_OK;
}
LINK(getdesc) { return link_out(l, L_DESC, P(void, 1), I32(2), w); }
LINK(setdesc) { link_put(l, L_DESC, P(void, 1), w); return S_OK; }
LINK(getdir) { return link_out(l, L_DIR, P(void, 1), I32(2), w); }
LINK(setdir) { link_put(l, L_DIR, P(void, 1), w); return S_OK; }
LINK(getargs) { return link_out(l, L_ARGS, P(void, 1), I32(2), w); }
LINK(setargs) { link_put(l, L_ARGS, P(void, 1), w); return S_OK; }
LINK(getkey) { *P(u16, 1) = l->hotkey; return S_OK; }
LINK(setkey) { l->hotkey = (u16)U32(1); l->dirty = true; return S_OK; }
LINK(getshow) { *P(u32, 1) = l->show; return S_OK; }
LINK(setshow) { l->show = U32(1); l->dirty = true; return S_OK; }
LINK(geticon) { *P(i32, 3) = l->icon; return link_out(l, L_ICON, P(void, 1), I32(2), w); }
LINK(seticon) { link_put(l, L_ICON, P(void, 1), w); l->icon = I32(2); return S_OK; }
LINK(setrel) { link_put(l, L_REL, P(void, 1), w); return S_OK; }
LINK(resolve) { char h[4096]; return l->s[L_PATH] && path_host(l->s[L_PATH], h, sizeof(h)) && !access(h, F_OK) ? S_OK : 0x80070002u; }
LINK(setpath) {
    char full[4096], h[4096]; struct stat st;
    link_put(l, L_PATH, P(void, 1), w);
    if (!l->s[L_PATH]) return S_OK;
    char *p = l->s[L_PATH]; size_t n = strlen(p); if (n > 1 && *p == '"' && p[n - 1] == '"') { memmove(p, p + 1, n - 2); p[n - 2] = 0; }
    if (*p && path_full(p, full, sizeof(full))) { free(p); l->s[L_PATH] = strdup(full); l->attr = path_host(full, h, sizeof(h)) && !stat(h, &st) && S_ISDIR(st.st_mode) ? 0x10 : 0x20; }
    return S_OK;
}
#define LP ((Link *)(arg(c, 0) - 16))
F(lp_qi) { u32 hr = link_query(LP, P(Guid, 1), P(u64, 2)); return hr == E_NOINTERFACE ? missing_iid(P(Guid, 1)) : hr; }
F(lp_addref) { return atomic_fetch_add(&LP->ref, 1) + 1; }
F(lp_release) { return link_drop(LP); }
F(lp_class) { *P(Guid, 1) = CLSID_ShellLink; return S_OK; }
F(lp_dirty) { return LP->dirty ? S_OK : S_FALSE; }
static u32 link_load(Link *l, const u8 *b, size_t n) { // mọi số đo trong tệp đều phải so với n
    if (n < 76 || rd32(b) != 76 || memcmp(b + 4, &CLSID_ShellLink, 16)) return E_FAIL;
    u32 fl = rd32(b + 20); size_t at = 76; l->attr = rd32(b + 24); l->icon = (i32)rd32(b + 56); l->show = rd32(b + 60); l->hotkey = (u16)(b[64] | b[65] << 8);
    for (int i = 0; i < L_N; i++) { free(l->s[i]); l->s[i] = NULL; }
    if (fl & 1) { if (at + 2 > n) return E_FAIL; at += 2u + (b[at] | b[at + 1] << 8); }
    if (fl & 2) {
        if (at + 28 > n) return E_FAIL;
        const u8 *i = b + at; u32 size = rd32(i), head = rd32(i + 4), off = rd32(i + 16); if (size < 28 || size > n - at) return E_FAIL;
        if (rd32(i + 8) & 1) {
            if (head >= 36 && size >= 36 && (off = rd32(i + 28)) && off < size) { u32 k = 0, max = (size - off) / 2; u16 *t = calloc(max + 1, 2); if (!t) return E_OUTOFMEMORY; memcpy(t, i + off, 2 * (size_t)max); while (t[k]) k++; link_put(l, L_PATH, t, true); free(t); }
            else if ((off = rd32(i + 16)) && off < size && memchr(i + off, 0, size - off)) link_put(l, L_PATH, i + off, false);
        }
        at += size;
    }
    for (int i = 1; i < L_N; i++) if (fl & 4u << (i - 1)) {
        if (at + 2 > n) return E_FAIL;
        u32 k = (u32)(b[at] | b[at + 1] << 8); size_t len = fl & 0x80 ? 2 * (size_t)k : k; at += 2; if (len > n - at) return E_FAIL;
        u8 *t = calloc(len + 2, 1); if (!t) return E_OUTOFMEMORY;
        memcpy(t, b + at, len); link_put(l, i, t, fl & 0x80); free(t); at += len;
    }
    l->dirty = false; return S_OK;
}
F(lp_load) {
    char n[4096], h[4096]; struct stat st; w2a(P(u16, 1), -1, n, sizeof(n)); int fd = path_host(n, h, sizeof(h)) ? open(h, O_RDONLY | O_CLOEXEC) : -1;
    if (fd < 0) return 0x80070002u;
    u32 e = E_FAIL; u8 *b = NULL; if (!fstat(fd, &st) && st.st_size < 1 << 20 && (b = malloc((size_t)st.st_size + 1)) && read(fd, b, (size_t)st.st_size) == st.st_size) e = link_load(LP, b, (size_t)st.st_size);
    close(fd); free(b); if (!e) { free(LP->file); LP->file = strdup(n); }
    return e;
}
static void w32(FILE *f, u32 v) { fwrite(&v, 4, 1, f); }
static void w16(FILE *f, u16 v) { fwrite(&v, 2, 1, f); }
extern bool host_device(const char *host); // nt_core_fsmeta.h
F(lp_save) {
    Link *l = LP; char n[4096], h[4096], tmp[4200]; if (P(u16, 1)) w2a(P(u16, 1), -1, n, sizeof(n)); else if (l->file) snprintf(n, sizeof(n), "%s", l->file); else return E_INVALIDARG;
    if (!path_host(n, h, sizeof(h))) return 0x80070003u;
    snprintf(tmp, sizeof(tmp), "%s.%d.tmp", h, (int)gettid()); FILE *f = fopen(tmp, "we"); if (!f) return 0x80070000u | errno_to_win(errno);
    u32 fl = 0x80 | (l->s[L_PATH] ? 2 : 0); for (int i = 1; i < L_N; i++) if (l->s[i]) fl |= 4u << (i - 1);
    w32(f, 76); fwrite(&CLSID_ShellLink, 16, 1, f); w32(f, fl); w32(f, l->attr); for (int i = 0; i < 7; i++) w32(f, 0);
    w32(f, (u32)l->icon); w32(f, l->show); w16(f, l->hotkey); w16(f, 0); w32(f, 0); w32(f, 0);
    if (l->s[L_PATH]) { // LinkInfo có cả chữ ANSI và UTF-16
        u16 t[4096]; size_t wn = a2w(l->s[L_PATH], -1, t, 4096); if (wn > 4095) wn = 4095;
        u32 an = (u32)strlen(l->s[L_PATH]) + 1, vol = 36, path = vol + 17, suffix = path + an, wide = (suffix + 2) & ~1u, wsuf = wide + 2 * (u32)wn + 2, total = wsuf + 2;
        w32(f, total); w32(f, 36); w32(f, 1); w32(f, vol); w32(f, path); w32(f, 0); w32(f, suffix); w32(f, wide); w32(f, wsuf);
        w32(f, 17); w32(f, 3); w32(f, 0); w32(f, 16); fputc(0, f); fwrite(l->s[L_PATH], 1, an, f); fputc(0, f); if (wide > suffix + 1) fputc(0, f);
        fwrite(t, 2, wn, f); w16(f, 0); w16(f, 0);
    }
    for (int i = 1; i < L_N; i++) if (l->s[i]) { u16 t[4096]; size_t k = a2w(l->s[i], -1, t, 4096); if (k > 4095) k = 4095; w16(f, (u16)k); fwrite(t, 2, k, f); }
    w32(f, 0);
    bool ok = !ferror(f); if (fclose(f) || !ok || host_device(h) || rename(tmp, h)) { unlink(tmp); return 0x8007001Du; }
    if (U32(2) || !l->file) { free(l->file); l->file = strdup(n); }
    l->dirty = false; return S_OK;
}
F(lp_done) { return S_OK; }
F(lp_cur) { Link *l = LP; *P(u64, 1) = (u64)task_text(l->file ? l->file : "*.lnk"); return l->file ? S_OK : S_FALSE; }
#define LINK_FN(x) { f_##x##_qi, f_##x##_addref, f_##x##_release, f_##x##_getpath, f_##x##_getid, f_##x##_setid, f_##x##_getdesc, f_##x##_setdesc, f_##x##_getdir, f_##x##_setdir, f_##x##_getargs, f_##x##_setargs, \
    f_##x##_getkey, f_##x##_setkey, f_##x##_getshow, f_##x##_setshow, f_##x##_geticon, f_##x##_seticon, f_##x##_setrel, f_##x##_resolve, f_##x##_setpath }
static u32 link_create(const Guid *iid, void **out) {
    static const ApiFn w[] = LINK_FN(lw), a[] = LINK_FN(la), p[] = { f_lp_qi, f_lp_addref, f_lp_release, f_lp_class, f_lp_dirty, f_lp_load, f_lp_save, f_lp_done, f_lp_cur };
    Link *l = calloc(1, sizeof(*l)); if (!l) return E_OUTOFMEMORY;
    l->vt[0] = com_vtable("IShellLinkW", w, 21); l->vt[1] = com_vtable("IShellLinkA", a, 21); l->vt[2] = com_vtable("IPersistFile", p, 9); l->show = 1; atomic_init(&l->ref, 1);
    u32 e = link_query(l, iid, (u64 *)out); link_drop(l); return e;
}
static u32 ftm_create(const Guid *iid, void **out) { u64 u = api_address("ole32", "CoCreateFreeThreadedMarshaler"), p = 0, a[2] = { 0, (u64)&p }; u32 e = self ? (u32)guest_call(&self->cpu, u, 2, a) : E_UNEXPECTED; if (e) return e; e = com_qi((void *)p, iid, out); com_release((void *)p); return e; }
// netlistmgr.h: IDispatch, four enumeration slots, three connectivity getters.
extern u32 vigil_net_status(void);
static const Guid nlm_class={0xdcb00c01,0x570f,0x4a9b,{0x8d,0x69,0x19,0x9f,0xdb,0xa5,0x72,0x3b}};
static const Guid nlm_iid={0xdcb00000,0x570f,0x4a9b,{0x8d,0x69,0x19,0x9f,0xdb,0xa5,0x72,0x3b}};
typedef struct { u64 vt; _Atomic u32 refs; } Nlm;
static bool nlm_supports(const Guid *iid) {
    static const Guid dispatch={0x20400,0,0,{0xc0,0,0,0,0,0,0,0x46}};
    return guid_eq(iid,&IID_IUnknown)||guid_eq(iid,&nlm_iid)||guid_eq(iid,&dispatch);
}
F(nlm_add) { return atomic_fetch_add(&P(Nlm,0)->refs,1)+1; }
F(nlm_drop) {
    Nlm *p=P(Nlm,0); u32 left=atomic_fetch_sub(&p->refs,1)-1;
    if(!left) free(p);
    return left;
}
F(nlm_qi) {
    if(!arg(c,2)) return E_POINTER;
    *P(u64,2)=0;
    if(!arg(c,1)) return E_POINTER;
    if(!nlm_supports(P(Guid,1))) return E_NOINTERFACE;
    f_nlm_add(c); *P(u64,2)=arg(c,0); return S_OK;
}
F(nlm_info) { if(!arg(c,1)) return E_POINTER; *P(u32,1)=0; return S_OK; }
F(nlm_internet) { if(!arg(c,1)) return E_POINTER; *P(u16,1)=(vigil_net_status()&0x440)?0xffff:0; return S_OK; }
F(nlm_connected) { if(!arg(c,1)) return E_POINTER; *P(u16,1)=vigil_net_status()?0xffff:0; return S_OK; }
F(nlm_status) { if(!arg(c,1)) return E_POINTER; *P(u32,1)=vigil_net_status(); return S_OK; }
static u32 nlm_create(const Guid *iid,void **out) {
    static const ApiFn fn[16]={f_nlm_qi,f_nlm_add,f_nlm_drop,f_nlm_info,
        [11]=f_nlm_internet,[12]=f_nlm_connected,[13]=f_nlm_status};
    *out=NULL;
    if(!nlm_supports(iid)) return E_NOINTERFACE;
    Nlm *p=calloc(1,sizeof *p); if(!p) return E_OUTOFMEMORY;
    p->vt=com_vtable("INetworkListManager",fn,16);
    atomic_init(&p->refs,1); *out=p; return S_OK;
}
#include "nt_xml.inc"
__attribute__((constructor)) static void com_own_classes(void) {
    for (int i=0;i<2;i++) com_register(&xml_classes[i],xml_create);
    com_register(&nlm_class,nlm_create);
    static const Guid std_git = { 0x323, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } };
    com_register(&CLSID_ShellLink, link_create); com_register(&std_git, git_create); com_register(&CLSID_InProcFreeMarshaler, ftm_create);
}

#define O(n) { "ole32", #n, f_##n, NULL },
#define OA(n) { "oleaut32", #n, f_##n, NULL },
#define CB(n) { "combase", #n, f_##n, NULL },
#define PS(n) { "propsys", #n, f_##n, NULL },
#define CM(n, f) { "cfgmgr32", #n, f_##f, NULL },
#define RP(n) { "rpcrt4", #n, f_##n, NULL },
#define SW(n) { "shlwapi", #n, f_##n, NULL },
const Api api_com[] = {
    O(CoInitializeEx) O(CoInitialize) O(CoUninitialize) O(OleInitialize) O(OleUninitialize) O(CoInitializeSecurity) O(CoGetApartmentType) O(CoTaskMemAlloc) O(CoTaskMemFree)
    O(CoTaskMemRealloc) O(CoCreateInstance) O(CoCreateInstanceEx) O(CoGetClassObject) O(CoRegisterClassObject) O(CoRevokeClassObject) O(CoResumeClassObjects) O(CoSuspendClassObjects)
    O(StringFromGUID2) O(StringFromCLSID) O(StringFromIID) O(CLSIDFromProgID) O(CLSIDFromProgIDEx) O(CLSIDFromString) O(IIDFromString) O(ProgIDFromCLSID) O(IsEqualGUID) O(CoCreateGuid)
    O(CoGetMalloc) O(CreateStreamOnHGlobal) O(GetHGlobalFromStream) O(WriteClassStm) O(ReadClassStm) O(CoMarshalInterface) O(CoUnmarshalInterface) O(CoReleaseMarshalData)
    O(CoGetMarshalSizeMax) O(CoMarshalInterThreadInterfaceInStream) O(CoGetInterfaceAndReleaseStream) O(CoCreateFreeThreadedMarshaler) O(CoFreeUnusedLibraries) O(CoFreeUnusedLibrariesEx)
    O(CoLoadLibrary) O(CoFreeLibrary) O(CoFreeAllLibraries) O(CoAddRefServerProcess) O(CoReleaseServerProcess) O(CoAllowSetForegroundWindow) O(CoIsHandlerConnected) O(CoLockObjectExternal)
    O(CoDisconnectObject) O(CoDisconnectContext) O(CoSetProxyBlanket) O(CoQueryProxyBlanket) O(CoCopyProxy) O(CoGetCallContext) O(CoSwitchCallContext) O(CoImpersonateClient)
    O(CoRevertToSelf) O(CoQueryClientBlanket) O(CoRegisterMessageFilter) O(CoRegisterInitializeSpy) O(CoRevokeInitializeSpy) O(CoRegisterSurrogate) O(CoGetCurrentProcess)
    O(CoGetCurrentLogicalThreadId) O(CoGetTreatAsClass) O(CoTreatAsClass) O(CoGetPSClsid) O(CoRegisterPSClsid) O(CoGetContextToken) O(CoGetObjectContext) O(CoGetDefaultContext)
    O(CoIncrementMTAUsage) O(CoDecrementMTAUsage) O(CoEnableCallCancellation) O(CoDisableCallCancellation) O(CoCancelCall) O(CoTestCancel) O(CoFileTimeNow) O(CoWaitForMultipleHandles)
    O(CoWaitForMultipleObjects) O(CoGetInstanceFromFile) O(CoGetObject) O(GetRunningObjectTable) O(CreateBindCtx) O(MkParseDisplayName) O(CreateItemMoniker) O(CreateFileMoniker) O(CreateClassMoniker) O(BindMoniker)
    O(StgIsStorageFile) O(OleRun) O(OleIsRunning) O(OleSetContainedObject) O(OleDuplicateData)
    O(ReleaseStgMedium) O(RegisterDragDrop) O(RevokeDragDrop) O(DoDragDrop) O(OleFlushClipboard) O(OleSetClipboard) O(OleGetClipboard) O(OleIsCurrentClipboard) O(OleTranslateColor)
    O(PropVariantClear) O(FreePropVariantArray) O(PropVariantCopy)
    CB(WindowsCreateString) CB(WindowsCreateStringReference) CB(WindowsDeleteString) CB(WindowsDuplicateString) CB(WindowsGetStringLen) CB(WindowsGetStringRawBuffer) CB(WindowsIsStringEmpty)
    CB(WindowsStringHasEmbeddedNull) CB(WindowsCompareStringOrdinal) CB(WindowsTrimStringStart) CB(WindowsTrimStringEnd) CB(WindowsReplaceString) CB(WindowsConcatString) CB(WindowsSubstring) CB(WindowsSubstringWithSpecifiedLength) CB(WindowsPreallocateStringBuffer)
    CB(WindowsPromoteStringBuffer) CB(WindowsDeleteStringBuffer) CB(RoInitialize) CB(RoUninitialize) CB(RoGetActivationFactory) CB(RoActivateInstance) CB(RoGetBufferMarshaler) CB(RoRegisterForApartmentShutdown)
    CB(RoUnregisterForApartmentShutdown) CB(RoGetApartmentIdentifier) CB(RoOriginateError) CB(RoOriginateErrorW) CB(RoOriginateLanguageException) CB(RoTransformError) CB(RoTransformErrorW)
    CB(RoGetErrorReportingFlags) CB(RoSetErrorReportingFlags) CB(RoCaptureErrorContext) CB(RoClearError) CB(SetRestrictedErrorInfo) CB(GetRestrictedErrorInfo)
    OA(SysAllocString) OA(SysAllocStringLen) OA(SysAllocStringByteLen) OA(SysFreeString) OA(SysStringLen) OA(SysStringByteLen) OA(SysReAllocString) OA(SysReAllocStringLen)
    OA(SysAddRefString) OA(SysReleaseString) OA(SafeArrayCreate) OA(SafeArrayCreateEx) OA(SafeArrayCreateVector) OA(SafeArrayCreateVectorEx) OA(SafeArrayAllocDescriptor)
    OA(SafeArrayAllocDescriptorEx) OA(SafeArrayAllocData) OA(SafeArrayDestroy) OA(SafeArrayDestroyData) OA(SafeArrayDestroyDescriptor) OA(SafeArrayGetDim) OA(SafeArrayGetElemsize)
    OA(SafeArrayGetUBound) OA(SafeArrayGetLBound) OA(SafeArrayLock) OA(SafeArrayUnlock) OA(SafeArrayAccessData) OA(SafeArrayUnaccessData) OA(SafeArrayPtrOfIndex) OA(SafeArrayGetElement)
    OA(SafeArrayPutElement) OA(SafeArrayCopy) OA(SafeArrayCopyData) OA(SafeArrayRedim) OA(SafeArrayGetVartype) OA(SafeArraySetIID) OA(SafeArrayGetIID) OA(VariantTimeToSystemTime)
    OA(SystemTimeToVariantTime) OA(DosDateTimeToVariantTime) OA(VariantTimeToDosDateTime) OA(VariantInit) OA(VariantClear) OA(VariantCopy) OA(VariantCopyInd) OA(VariantChangeType)
    OA(VariantChangeTypeEx) OA(VarBstrCat) OA(VarBstrCmp) OA(VarCmp) OA(LHashValOfNameSysA) OA(LHashValOfNameSys) OA(OaBuildVersion) OA(LoadTypeLib) OA(LoadTypeLibEx) OA(LoadRegTypeLib)
    OA(QueryPathOfRegTypeLib) OA(RegisterTypeLib) OA(RegisterTypeLibForUser) OA(UnRegisterTypeLib) OA(DispGetIDsOfNames) OA(DispInvoke) OA(CreateStdDispatch) OA(CreateDispTypeInfo)
    OA(DispGetParam) OA(DispCallFunc) OA(CreateErrorInfo) OA(SetErrorInfo) OA(GetErrorInfo) OA(RegisterActiveObject) OA(RevokeActiveObject) OA(GetActiveObject) OA(OleLoadPicture)
    OA(OleLoadPicturePath) OA(OleCreatePictureIndirect) OA(OleCreateFontIndirect) OA(VarI1FromStr) OA(VarUI1FromStr) OA(VarI2FromStr) OA(VarUI2FromStr) OA(VarI4FromStr) OA(VarUI4FromStr)
    OA(VarI8FromStr) OA(VarUI8FromStr) OA(VarR4FromStr) OA(VarR8FromStr) OA(VarDateFromStr) OA(VarBoolFromStr) OA(VarCyFromStr) OA(VarBstrFromI1) OA(VarBstrFromUI1) OA(VarBstrFromI2)
    OA(VarBstrFromUI2) OA(VarBstrFromI4) OA(VarBstrFromUI4) OA(VarBstrFromI8) OA(VarBstrFromUI8) OA(VarBstrFromR4) OA(VarBstrFromR8) OA(VarBstrFromDate) OA(VarBstrFromBool) OA(VarBstrFromCy)
    RP(UuidCreate) RP(UuidCreateSequential) RP(UuidCreateNil) RP(UuidIsNil) RP(UuidEqual) RP(UuidCompare) RP(UuidHash) RP(UuidToStringA) RP(UuidToStringW) RP(UuidFromStringA)
    RP(UuidFromStringW) RP(RpcStringFreeA) RP(RpcStringFreeW) RP(I_RpcMapWin32Status)
    SW(SHCreateMemStream) SW(SHCreateStreamOnFileA) SW(SHCreateStreamOnFileW) SW(SHCreateStreamOnFileEx) SW(IStream_Read) SW(IStream_Write) SW(IStream_Reset) SW(IStream_Size)
    OA(VarUI1FromI2) OA(VarUI1FromI4) OA(VarUI1FromI8) OA(VarUI1FromR4) OA(VarUI1FromR8) OA(VarUI1FromCy) OA(VarUI1FromDate) OA(VarUI1FromBool) OA(VarUI1FromI1) OA(VarUI1FromUI2) OA(VarUI1FromUI4)
    OA(VarUI1FromUI8) OA(VarI2FromUI1) OA(VarI2FromI4) OA(VarI2FromI8) OA(VarI2FromR4) OA(VarI2FromR8) OA(VarI2FromCy) OA(VarI2FromDate) OA(VarI2FromBool) OA(VarI2FromI1) OA(VarI2FromUI2)
    OA(VarI2FromUI4) OA(VarI2FromUI8) OA(VarI4FromUI1) OA(VarI4FromI2) OA(VarI4FromI8) OA(VarI4FromR4) OA(VarI4FromR8) OA(VarI4FromCy) OA(VarI4FromDate) OA(VarI4FromBool) OA(VarI4FromI1)
    OA(VarI4FromUI2) OA(VarI4FromUI4) OA(VarI4FromUI8) OA(VarI8FromUI1) OA(VarI8FromI2) OA(VarI8FromI4) OA(VarI8FromR4) OA(VarI8FromR8) OA(VarI8FromCy) OA(VarI8FromDate) OA(VarI8FromBool)
    OA(VarI8FromI1) OA(VarI8FromUI2) OA(VarI8FromUI4) OA(VarI8FromUI8) OA(VarR4FromUI1) OA(VarR4FromI2) OA(VarR4FromI4) OA(VarR4FromI8) OA(VarR4FromR8) OA(VarR4FromCy) OA(VarR4FromDate)
    OA(VarR4FromBool) OA(VarR4FromI1) OA(VarR4FromUI2) OA(VarR4FromUI4) OA(VarR4FromUI8) OA(VarR8FromUI1) OA(VarR8FromI2) OA(VarR8FromI4) OA(VarR8FromI8) OA(VarR8FromR4) OA(VarR8FromCy)
    OA(VarR8FromDate) OA(VarR8FromBool) OA(VarR8FromI1) OA(VarR8FromUI2) OA(VarR8FromUI4) OA(VarR8FromUI8) OA(VarCyFromUI1) OA(VarCyFromI2) OA(VarCyFromI4) OA(VarCyFromI8) OA(VarCyFromR4)
    OA(VarCyFromR8) OA(VarCyFromDate) OA(VarCyFromBool) OA(VarCyFromI1) OA(VarCyFromUI2) OA(VarCyFromUI4) OA(VarCyFromUI8) OA(VarDateFromUI1) OA(VarDateFromI2) OA(VarDateFromI4) OA(VarDateFromI8)
    OA(VarDateFromR4) OA(VarDateFromR8) OA(VarDateFromCy) OA(VarDateFromBool) OA(VarDateFromI1) OA(VarDateFromUI2) OA(VarDateFromUI4) OA(VarDateFromUI8) OA(VarBoolFromUI1) OA(VarBoolFromI2)
    OA(VarBoolFromI4) OA(VarBoolFromI8) OA(VarBoolFromR4) OA(VarBoolFromR8) OA(VarBoolFromCy) OA(VarBoolFromDate) OA(VarBoolFromI1) OA(VarBoolFromUI2) OA(VarBoolFromUI4) OA(VarBoolFromUI8)
    OA(VarI1FromUI1) OA(VarI1FromI2) OA(VarI1FromI4) OA(VarI1FromI8) OA(VarI1FromR4) OA(VarI1FromR8) OA(VarI1FromCy) OA(VarI1FromDate) OA(VarI1FromBool) OA(VarI1FromUI2) OA(VarI1FromUI4)
    OA(VarI1FromUI8) OA(VarUI2FromUI1) OA(VarUI2FromI2) OA(VarUI2FromI4) OA(VarUI2FromI8) OA(VarUI2FromR4) OA(VarUI2FromR8) OA(VarUI2FromCy) OA(VarUI2FromDate) OA(VarUI2FromBool) OA(VarUI2FromI1)
    OA(VarUI2FromUI4) OA(VarUI2FromUI8) OA(VarUI4FromUI1) OA(VarUI4FromI2) OA(VarUI4FromI4) OA(VarUI4FromI8) OA(VarUI4FromR4) OA(VarUI4FromR8) OA(VarUI4FromCy) OA(VarUI4FromDate) OA(VarUI4FromBool)
    OA(VarUI4FromI1) OA(VarUI4FromUI2) OA(VarUI4FromUI8) OA(VarUI8FromUI1) OA(VarUI8FromI2) OA(VarUI8FromI4) OA(VarUI8FromI8) OA(VarUI8FromR4) OA(VarUI8FromR8) OA(VarUI8FromCy) OA(VarUI8FromDate)
    OA(VarUI8FromBool) OA(VarUI8FromI1) OA(VarUI8FromUI2) OA(VarUI8FromUI4)
    PS(PropVariantToStringAlloc) PS(PropVariantToString) PS(PropVariantToUInt32) PS(PropVariantToInt32) PS(PropVariantToUInt64) PS(PropVariantToInt64) PS(PropVariantToDouble) PS(PropVariantToBoolean)
    PS(PropVariantToUInt32WithDefault) PS(PropVariantToInt32WithDefault) PS(PropVariantToBooleanWithDefault) PS(PropVariantToGUID) PS(PSStringFromPropertyKey) PS(PSPropertyKeyFromString)
    PS(PSGetNameFromPropertyKey) PS(PSGetPropertyKeyFromName) PS(PSGetPropertyDescription)
       
    CM(CM_Register_Notification, CM_Register_Notification) CM(CM_Unregister_Notification, CM_Unregister_Notification) CM(CM_MapCrToWin32Err, CM_MapCrToWin32Err)
       
         
        
        
    { "shell32", "SHGetMalloc", f_CoGetMallocOnly, NULL },
    { NULL, NULL, NULL, NULL }
};
