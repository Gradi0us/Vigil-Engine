// WDFLDR.SYS và khung KMDF 1.x cho driver thuần phần mềm (thiết bị điều khiển, hàng đợi, yêu cầu, bộ nhớ, khóa, hẹn giờ, registry).
// Dựng trên các hàm nhân của nt_driver_may.c và nt_driver_nhan.c. Số thứ tự hàm và cấu trúc theo tệp tiêu đề WDF công khai của Microsoft (giấy phép MIT).
// Chưa có: PnP, nguồn điện, bus, USB, DMA, ngắt, WMI, I/O target ngoài tiến trình. Gọi tới thì trả STATUS_NOT_SUPPORTED, hoặc dừng driver nếu hàm đó không trả mã lỗi được.
#include "nt_driver_may.h"
#include <unistd.h>

enum { NOT_SUPPORTED = 0xC00000BB, BAD_STATE = 0xC0000184, TOO_SMALL = 0xC0000023, NO_ENTRY = 0x8000001A, FUNCS = 458, COPY_MAX = 440 }; // tới bản 1.13 (440 hàm) driver giữ bản sao của bảng, sau đó chỉ giữ con trỏ
enum { O_DRIVER = 1, O_DEVICE, O_QUEUE, O_REQUEST, O_FILE, O_MEMORY, O_LOOKASIDE, O_SPIN, O_WAIT, O_TIMER, O_DPC, O_WORK, O_KEY, O_STRING, O_COLLECTION, O_GENERAL, O_TARGET };
typedef struct Ctx { struct Ctx *next; u64 type, cleanup, destroy; struct WObj *of; u64 size; u8 data[] __attribute__((aligned(16))); } Ctx;
typedef struct WObj {
    u32 magic; u16 kind; _Atomic bool dead; _Atomic int refs; struct WObj *parent, *child, *next; Ctx *ctx;
    u32 scope, level; pthread_mutex_t *sync;                       // khóa nối tiếp các hàm gọi lại (NULL: không)
} WObj;
typedef struct Device Device; typedef struct Queue Queue; typedef struct Req Req; typedef struct File_ FileObj;
struct Device { WObj o; u64 wdm, serial; Queue *def, *by[32]; Req *creating; FileObj *files; u64 on_create, on_close, on_cleanup, in_caller; u8 file_attr[0x38], req_attr[0x38]; bool has_file, has_req, named, allow_direct; pthread_mutex_t mu; Device *link; unsigned inbound; bool retire; };
struct Queue { WObj o; Device *dev; int type; bool zero, accept, dispatch, scheduled; u32 max, owned; u64 on[8], ready, ready_ctx, idle, idle_ctx; int want; Req *head, *tail; pthread_mutex_t mu; pthread_cond_t cv; };
struct Req { WObj o; u64 irp; Queue *q; Device *dev; Req *next; bool queued, done, owned; u64 cancel; FileObj *file; WObj *in, *out; u8 major; };
struct File_ { WObj o; u64 fo, serial; Device *dev; u64 name[2]; FileObj *link; };
typedef struct { WObj o; void *p; u64 size; bool mine; WObj *look; } Memory;
typedef struct { WObj o; u64 size; u8 attr[0x38]; bool has; } Look;
typedef struct { WObj o; u64 *k; u64 fn; u32 period; unsigned running; bool queued, serial; } Tick; // khóa, hẹn giờ, DPC, việc hoãn
typedef struct { WObj o; u64 h; } Key;
typedef struct { WObj o; Ustr u; } Str;
typedef struct { WObj o; WObj **v; u32 n, cap; } Coll;
typedef struct { WObj o; u64 unload, wdm; u16 *reg; } Driver;
typedef struct { u64 name; u32 type, chars; bool excl, direct; u32 io; bool io_direct; u8 file_cfg[0x28], file_attr[0x38], req_attr[0x38]; bool has_cfg, has_file, has_req; u64 in_caller; } Init;

static Driver *driver; static Device *devices; static u64 globals[8], table[FUNCS];
static pthread_mutex_t tree = PTHREAD_MUTEX_INITIALIZER, listmu = PTHREAD_MUTEX_INITIALIZER;

// ---- đối tượng ----
_Noreturn static void bad(const char *what, u64 v) { klog("WDF: %s (%llx)", what, (long long)v); bugcheck(0x10D, 5, v, 0, 0); } // WDF_VIOLATION
static WObj *obj(u64 h, int kind) { WObj *o = (WObj *)h; if (h < 0x10000 || (h & 15) || o->magic != 0x4F464457 || (kind && o->kind != kind)) bad("handle sai loại", h); return o; }
#define O(T, i, kind) ((T *)obj(arg(c, i), kind))
static u64 type_key(u64 t) { if (!t) return 0; if (M(u64, t, 0x20)) t = call(M(u64, t, 0x20), t); u64 u = M(u64, t, 0x18); return u ? u : t; }
static u32 ctx_add(WObj *o, u64 attr, Ctx **out) {
    u64 t = M(u64, attr, 0x30), key = type_key(t), size = M(u64, attr, 0x28); if (t && !size) size = M(u64, t, 0x10);
    for (Ctx *x = o->ctx; x; x = x->next) if (key && x->type == key) { if (out) *out = x; return 0x40000000; } // STATUS_OBJECT_NAME_EXISTS
    Ctx *x = pool(sizeof *x + size + 16); if (!x) return ST_NOMEM;
    memset(x, 0, sizeof *x + size + 16); x->type = key; x->cleanup = M(u64, attr, 8); x->destroy = M(u64, attr, 0x10); x->of = o; x->size = size;
    Ctx **p = &o->ctx; while (*p) p = &(*p)->next; *p = x; if (out) *out = x; return 0;
}
static void *obj_make(int kind, size_t size, WObj *parent, u64 attr, u32 *st) { // attr: WDF_OBJECT_ATTRIBUTES, 0 nếu không có
    *st = 0; if (attr && M(u32, attr, 0) != 0x38) { *st = 0xC0000004u; return NULL; }
    if (attr && M(u64, attr, 0x20)) { if (kind == O_REQUEST || kind == O_DRIVER || kind == O_FILE) { *st = 0xC0200213u; return NULL; } parent = obj(M(u64, attr, 0x20), 0); }
    WObj *o = pool(size); if (!o) { *st = ST_NOMEM; return NULL; }
    memset(o, 0, size); o->magic = 0x4F464457; o->kind = (u16)kind; o->refs = 1; o->scope = attr ? M(u32, attr, 0x1c) : 1; o->level = attr ? M(u32, attr, 0x18) : 1;
    if (o->scope < 2 && parent) o->scope = parent->scope;
    if (o->level < 2 && parent) o->level = parent->level;
    if (attr && (*st = ctx_add(o, attr, NULL))) { pool_free(o); return NULL; }
    if (parent) {
        pthread_mutex_lock(&tree);
        // A cleanup callback may attempt to attach after the final child sweep.
        // Never publish an object on a parent that has begun deletion.
        if (parent->dead) {
            pthread_mutex_unlock(&tree);
            for (Ctx *x = o->ctx, *n; x; x = n) { n = x->next; pool_free(x); }
            pool_free(o); *st = 0xC0000056u; return NULL;
        }
        o->parent = parent; o->next = parent->child; parent->child = o;
        if (!o->sync) o->sync = parent->sync;
        pthread_mutex_unlock(&tree);
    }
    return o;
}
static void obj_drop(WObj *o) {
    if (atomic_fetch_sub(&o->refs, 1) != 1) return;
    for (Ctx *x = o->ctx, *n; x; x = n) { n = x->next; if (x->destroy) call(x->destroy, (u64)o); }
    for (Ctx *x = o->ctx, *n; x; x = n) { n = x->next; pool_free(x); }
    switch (o->kind) {
    case O_DRIVER: pool_free(((Driver *)o)->reg); break;
    case O_MEMORY: { Memory *m = (Memory *)o; if (m->mine) pool_free(m->p); break; }
    case O_STRING: pool_free((void *)((Str *)o)->u.buf); break;
    case O_COLLECTION: free(((Coll *)o)->v); break;
    case O_SPIN: case O_WAIT: case O_TIMER: case O_DPC: case O_WORK: pool_free(((Tick *)o)->k); break;
    }
    o->magic = 0; pool_free(o);
}
static void queue_purge(Queue *q, FileObj *only);
// Chờ công việc, không chờ tham chiếu do driver giữ.
static pthread_mutex_t tick_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t tick_cv = PTHREAD_COND_INITIALIZER;
static _Thread_local Tick *current_tick;
static void tick_wait(Tick *t) {
    if (current_tick == t) return;
    pthread_mutex_lock(&tick_mu);
    while (t->queued || t->running) pthread_cond_wait(&tick_cv, &tick_mu);
    pthread_mutex_unlock(&tick_mu);
}
static void obj_finish_delete(WObj *o);
static void obj_delete(WObj *o) { // con trước, cha sau
    pthread_mutex_lock(&tree); if (o->dead) { pthread_mutex_unlock(&tree); return; }
    o->dead = true;
    if (o->parent) for (WObj **p = &o->parent->child; *p; p = &(*p)->next) if (*p == o) { *p = o->next; break; }
    pthread_mutex_unlock(&tree);
    // An existing local target may still be dispatching against this
    // device. Detach from the object tree now, retire children after the last
    // in-flight IRP. No lifecycle lock may be held across a guest callback.
    if (o->kind == O_DEVICE) {
        Device *d = (Device *)o;
        pthread_mutex_lock(&listmu);
        bool defer = d->inbound != 0;
        d->retire = defer;
        pthread_mutex_unlock(&listmu);
        if (defer) return;
    }
    obj_finish_delete(o);
}
static void obj_finish_delete(WObj *o) {
    if (o->kind == O_TIMER || o->kind == O_DPC) { Tick *t = (Tick *)o; if (o->kind == O_TIMER) K(KeCancelTimer, (u64)t->k); if (kt.irql < 2) dpc_flush(); }
    if (o->kind == O_WORK || (o->kind == O_TIMER && kt.irql < 2)) tick_wait((Tick *)o);
    if (o->kind == O_QUEUE) queue_purge((Queue *)o, NULL);
    for (;;) {
        pthread_mutex_lock(&tree);
        WObj *k = o->child;
        // Independent deletion may unlink and release the child after unlock.
        if (k) atomic_fetch_add(&k->refs, 1);
        pthread_mutex_unlock(&tree);
        if (!k) break;
        obj_delete(k);
        obj_drop(k);
    }
    for (Ctx *x = o->ctx; x; x = x->next) if (x->cleanup) call(x->cleanup, (u64)o);
    if (o->kind == O_DEVICE) { Device *d = (Device *)o; pthread_mutex_lock(&listmu); for (Device **p = &devices; *p; p = &(*p)->link) if (*p == d) { *p = d->link; break; } pthread_mutex_unlock(&listmu); K(IoDeleteDevice, d->wdm); }
    if (o->kind == O_KEY && ((Key *)o)->h) K(ZwClose, ((Key *)o)->h);
    if (o->kind == O_COLLECTION) { Coll *k = (Coll *)o; for (u32 i = 0; i < k->n; i++) obj_drop(k->v[i]); k->n = 0; }
    obj_drop(o);
}
static u64 out(Cpu *c, int i, void *o, u32 st) { if (P(u64, i)) *P(u64, i) = (u64)o; return st; }
#define OUT(i, make) ({ void *o_ = (make); out(c, i, o_, st); }) // make ghi st: phải tính xong trước
F(WdfObjectGetTypedContextWorker) { WObj *o = O(WObj, 1, 0); u64 key = type_key(arg(c, 2)); for (Ctx *x = o->ctx; x; x = x->next) if (x->type == key) return (u64)x->data; return 0; }
F(WdfObjectAllocateContext) { WObj *o = O(WObj, 1, 0); Ctx *x = NULL; if (o->dead) return 0xC0000056u; u32 st = ctx_add(o, arg(c, 2), &x); if (P(u64, 3)) *P(u64, 3) = x ? (u64)x->data : 0; return st; }
F(WdfObjectContextGetObject) { return (u64)((Ctx *)(arg(c, 1) - offsetof(Ctx, data)))->of; }
F(WdfObjectReferenceActual) { atomic_fetch_add(&O(WObj, 1, 0)->refs, 1); return 0; }
F(WdfObjectDereferenceActual) { obj_drop(O(WObj, 1, 0)); return 0; }
F(WdfObjectCreate) { u32 st; return OUT(2, obj_make(O_GENERAL, sizeof(WObj), driver ? &driver->o : NULL, arg(c, 1), &st)); }
F(WdfObjectDelete) { WObj *o = O(WObj, 1, 0); if (o->kind == O_REQUEST || o->kind == O_FILE || o->kind == O_DRIVER || (o->kind == O_QUEUE && ((Queue *)o)->dev->def == (Queue *)o)) bad("không được xóa đối tượng này", (u64)o); obj_delete(o); return 0; }
F(WdfObjectAcquireLock) { WObj *o = O(WObj, 1, 0); if (o->sync) pthread_mutex_lock(o->sync); return 0; }
F(WdfObjectReleaseLock) { WObj *o = O(WObj, 1, 0); if (o->sync) pthread_mutex_unlock(o->sync); return 0; }
static void locked(WObj *o, bool on) { if (o->sync) on ? pthread_mutex_lock(o->sync) : pthread_mutex_unlock(o->sync); }

// ---- driver ----
F(WdfUnload) { if (driver) { if (driver->unload) call(driver->unload, (u64)driver); obj_delete(&driver->o); driver = NULL; } return 0; }
static u64 f_WdfDispatch(Cpu *c);
F(WdfDriverCreate) { // (DRIVER_OBJECT, đường registry, thuộc tính, cấu hình, *ra)
    u64 cfg = arg(c, 4); u32 st; if (driver) return 0xC0200206u;
    if (M(u32, cfg, 0) != 0x20) return 0xC0000004u;
    Driver *d = obj_make(O_DRIVER, sizeof *d, NULL, arg(c, 3), &st); if (!d) return out(c, 5, NULL, st);
    if (d->o.scope < 2) d->o.scope = 4;
    if (d->o.level < 2) d->o.level = 3;
    d->wdm = arg(c, 1); d->unload = M(u64, cfg, 0x10); Ustr *u = P(Ustr, 2); d->reg = pool(u->len + 2u); memcpy(d->reg, (void *)u->buf, u->len); d->reg[u->len / 2] = 0;
    driver = d; globals[0] = (u64)d; ((u32 *)globals)[2] = M(u32, cfg, 0x18);
    u64 go = native_stub("wdf01000", "WdfDispatch", f_WdfDispatch); for (int i = 0; i < IRP_COUNT; i++) M(u64, d->wdm, DRV_MAJOR + 8 * i) = go;
    bool pnp = !(M(u32, cfg, 0x18) & 1); if (pnp && M(u64, cfg, 8)) klog("WDF: driver PnP; engine chưa có thiết bị PnP nên EvtDriverDeviceAdd không được gọi");
    if (pnp || d->unload) M(u64, d->wdm, DRV_UNLOAD) = native_stub("wdf01000", "WdfUnload", f_WdfUnload);
    return out(c, 5, d, 0);
}
F(WdfDriverGetRegistryPath) { return (u64)O(Driver, 1, O_DRIVER)->reg; }
F(WdfDriverWdmGetDriverObject) { return O(Driver, 1, O_DRIVER)->wdm; }
F(WdfWdmDriverGetWdfDriverHandle) { return (u64)driver; }
F(WdfDriverIsVersionAvailable) { return P(u32, 2)[1] == 1 && P(u32, 2)[2] <= 33; }
static bool str_set(Str *s, const void *from, u32 bytes) { u16 *w = pool(bytes + 2u); if (!w) return false; memcpy(w, from, bytes); w[bytes / 2] = 0; pool_free((void *)s->u.buf); s->u = (Ustr){ (u16)bytes, (u16)(bytes + 2), 0, (u64)w }; return true; }
F(WdfDriverRetrieveVersionString) { static const u16 v[] = u"1.33"; return str_set(O(Str, 2, O_STRING), v, 8) ? 0 : ST_NOMEM; }

// ---- khóa, hẹn giờ, DPC, việc hoãn ----
static Tick *tick(int kind, size_t size, WObj *parent, u64 attr, u64 fn, u32 *st) { Tick *t = obj_make(kind, sizeof *t, parent, attr, st); if (t) { t->k = pool(size); memset(t->k, 0, size); t->fn = fn; } return t; }
static WObj *drv(void) { return driver ? &driver->o : NULL; }
F(WdfSpinLockCreate) { u32 st; return OUT(2, tick(O_SPIN, 16, drv(), arg(c, 1), 0, &st)); }
F(WdfSpinLockAcquire) { u64 *k = O(Tick, 1, O_SPIN)->k; u64 o = K(KeAcquireSpinLockRaiseToDpc, (u64)k); k[1] = o & 0xff; return 0; }
F(WdfSpinLockRelease) { u64 *k = O(Tick, 1, O_SPIN)->k; K(KeReleaseSpinLock, (u64)k, k[1]); return 0; }
F(WdfWaitLockCreate) { u32 st; Tick *t = tick(O_WAIT, 0x18, drv(), arg(c, 1), 0, &st); if (t) event_init(t->k, T_SYNC, 1); return out(c, 2, t, st); }
F(WdfWaitLockAcquire) { return K(KeWaitForSingleObject, (u64)O(Tick, 1, O_WAIT)->k, 0ull, 0ull, 0ull, arg(c, 2)); }
F(WdfWaitLockRelease) { event_signal(O(Tick, 1, O_WAIT)->k, 1); return 0; }
static void tick_run(Tick *t) { WObj *p = t->serial ? t->o.parent : NULL; if (p) locked(p, true); call(t->fn, (u64)t); if (p) locked(p, false); }
static void tick_job(void *a) {
    Tick *t = a, *prev = current_tick;
    pthread_mutex_lock(&tick_mu);
    t->queued = false;
    t->running++;
    pthread_mutex_unlock(&tick_mu);
    current_tick = t;
    tick_run(t);
    current_tick = prev;
    pthread_mutex_lock(&tick_mu);
    if (!--t->running && !t->queued) pthread_cond_broadcast(&tick_cv);
    pthread_mutex_unlock(&tick_mu);
    obj_drop(&t->o);
}
static void tick_enqueue(Tick *t) {
    pthread_mutex_lock(&tick_mu);
    bool enqueue = !t->queued && !t->o.dead;
    if (enqueue) { t->queued = true; atomic_fetch_add(&t->o.refs, 1); }
    pthread_mutex_unlock(&tick_mu);
    if (enqueue) job(tick_job, t);
}
F(WdfTickDpc) { Tick *t = P(Tick, 1); if (t->o.dead) return 0; if (t->o.level == 2) tick_enqueue(t); else tick_run(t); return 0; }
static u64 tick_dpc(void) { static u64 at; if (!at) at = native_stub("wdf01000", "WdfTickDpc", f_WdfTickDpc); return at; }
F(WdfTimerCreate) { // (cấu hình, thuộc tính, *ra)
    u64 cfg = arg(c, 1), attr = arg(c, 2); u32 st; if (M(u32, cfg, 0) < 0x18) return 0xC0000004u;
    if (!attr || !M(u64, attr, 0x20)) return 0xC0200213u; // STATUS_WDF_PARENT_NOT_SPECIFIED
    Tick *t = tick(O_TIMER, 0x80, NULL, attr, M(u64, cfg, 8), &st); if (!t) return out(c, 3, t, st);
    t->period = M(u32, cfg, 0x10); t->serial = M(u8, cfg, 0x14); K(KeInitializeTimerEx, (u64)t->k, 1ull); K(KeInitializeDpc, (u64)t->k + 0x40, tick_dpc(), (u64)t);
    return out(c, 3, t, 0);
}
F(WdfTimerStart) { Tick *t = O(Tick, 1, O_TIMER); return K(KeSetTimerEx, (u64)t->k, arg(c, 2), (u64)t->period, (u64)t->k + 0x40) & 0xff; }
F(WdfTimerStop) { Tick *t = O(Tick, 1, O_TIMER); u64 r = K(KeCancelTimer, (u64)t->k); if (U32(2) & 0xff) { dpc_flush(); tick_wait(t); } return r & 0xff; }
F(WdfTickGetParentObject) { return (u64)O(WObj, 1, 0)->parent; }
F(WdfDpcCreate) { u64 cfg = arg(c, 1), attr = arg(c, 2); u32 st; if (!attr || !M(u64, attr, 0x20)) return 0xC0200213u; Tick *t = tick(O_DPC, 0x40, NULL, attr, M(u64, cfg, 8), &st); if (t) { t->o.level = 3; t->serial = M(u8, cfg, 0x10); K(KeInitializeDpc, (u64)t->k, tick_dpc(), (u64)t); } return out(c, 3, t, st); }
F(WdfDpcEnqueue) { return K(KeInsertQueueDpc, (u64)O(Tick, 1, O_DPC)->k, 0ull, 0ull) & 0xff; }
F(WdfDpcCancel) { u64 r = K(KeRemoveQueueDpc, (u64)O(Tick, 1, O_DPC)->k); if (U32(2) & 0xff) dpc_flush(); return r & 0xff; }
F(WdfDpcWdmGetDpc) { return (u64)O(Tick, 1, O_DPC)->k; }
F(WdfWorkItemCreate) { u64 cfg = arg(c, 1), attr = arg(c, 2); u32 st; if (!attr || !M(u64, attr, 0x20)) return 0xC0200213u; Tick *t = tick(O_WORK, 16, NULL, attr, M(u64, cfg, 8), &st); if (t) t->serial = M(u8, cfg, 0x10); return out(c, 3, t, st); }
F(WdfWorkItemEnqueue) { tick_enqueue(O(Tick, 1, O_WORK)); return 0; }
F(WdfWorkItemFlush) { tick_wait(O(Tick, 1, O_WORK)); return 0; }

// ---- bộ nhớ, chuỗi, tập hợp ----
static Memory *mem_make(WObj *parent, u64 attr, void *p, u64 size, u32 *st) { Memory *m = obj_make(O_MEMORY, sizeof *m, parent, attr, st); if (!m) return NULL; m->p = p; m->size = size; if (!p) { m->p = pool(size); m->mine = true; if (!m->p) { obj_delete(&m->o); *st = ST_NOMEM; return NULL; } } return m; }
F(WdfMemoryCreate) { u32 st; if (!arg(c, 4)) return 0xC000000Du; Memory *m = mem_make(drv(), arg(c, 1), NULL, arg(c, 4), &st); if (m && P(u64, 6)) *P(u64, 6) = (u64)m->p; return out(c, 5, m, st); }
F(WdfMemoryCreatePreallocated) { u32 st; if (!arg(c, 2) || !arg(c, 3)) return 0xC000000Du; return OUT(4, mem_make(drv(), arg(c, 1), P(void, 2), arg(c, 3), &st)); }
F(WdfMemoryGetBuffer) { Memory *m = O(Memory, 1, O_MEMORY); if (P(u64, 2)) *P(u64, 2) = m->size; return (u64)m->p; }
F(WdfMemoryAssignBuffer) {
    Memory *m = O(Memory, 1, O_MEMORY);
    if (m->mine || !arg(c, 2) || !arg(c, 3)) return 0xC000000Du;
    m->p = P(void, 2);
    m->size = arg(c, 3);
    return 0;
}
static u64 memory_copy(Cpu *c, bool write) {
    Memory *m = O(Memory, 1, O_MEMORY);
    u64 at = arg(c, 2), n = arg(c, 4);
    if (!arg(c, 3) || !n) return 0xC000000Du;
    if (at >= m->size) return write ? 0xC0000206u : TOO_SMALL;
    if (n > m->size - at) return TOO_SMALL;
    u8 *p = (u8 *)m->p + at;
    if (write) memcpy(p, P(void, 3), n);
    else memcpy(P(void, 3), p, n);
    return 0;
}
F(WdfMemoryCopyToBuffer) { return memory_copy(c, false); }
F(WdfMemoryCopyFromBuffer) { return memory_copy(c, true); }
F(WdfLookasideListCreate) { u32 st; Look *l = obj_make(O_LOOKASIDE, sizeof *l, drv(), arg(c, 1), &st); if (l) { l->size = arg(c, 2); if (P(u8, 4)) { memcpy(l->attr, P(u8, 4), 0x38); l->has = true; } } return out(c, 6, l, st); }
F(WdfMemoryCreateFromLookaside) { u32 st; Look *l = O(Look, 1, O_LOOKASIDE); return OUT(2, mem_make(&l->o, l->has ? (u64)l->attr : 0, NULL, l->size, &st)); }
static Str *string_make(u64 attr, const void *src, u32 bytes, u32 *st) {
    if (bytes > 65532 || (bytes & 1) || (!src && bytes)) { *st = 0xC000000Du; return NULL; }
    Str *s = obj_make(O_STRING, sizeof *s, drv(), attr, st);
    if (s && !str_set(s, src ? src : u"", bytes)) { obj_delete(&s->o); *st = ST_NOMEM; return NULL; }
    return s;
}
F(WdfStringCreate) { u32 st; Ustr *u = P(Ustr, 1); return OUT(3, string_make(arg(c, 2), u ? (void *)u->buf : NULL, u ? u->len : 0, &st)); }
F(WdfStringGetUnicodeString) { *P(Ustr, 2) = O(Str, 1, O_STRING)->u; return 0; }
F(WdfCollectionCreate) { u32 st; return OUT(2, obj_make(O_COLLECTION, sizeof(Coll), drv(), arg(c, 1), &st)); }
F(WdfCollectionGetCount) { return O(Coll, 1, O_COLLECTION)->n; }
static u32 coll_add(Coll *k, WObj *o) {
    if (k->n == k->cap) {
        if (k->cap > (UINT32_MAX - 8) / 2) return ST_NOMEM;
        u32 cap = k->cap * 2 + 8;
        WObj **v = realloc(k->v, sizeof *v * cap); if (!v) return ST_NOMEM;
        k->v = v; k->cap = cap;
    }
    atomic_fetch_add(&o->refs, 1); k->v[k->n++] = o; return 0;
}
F(WdfCollectionAdd) { return coll_add(O(Coll, 1, O_COLLECTION), O(WObj, 2, 0)); }
static void coll_out(Coll *k, u32 i) { if (i >= k->n) bad("chỉ số ngoài tập hợp", i); WObj *o = k->v[i]; memmove(k->v + i, k->v + i + 1, 8ull * (--k->n - i)); obj_drop(o); }
F(WdfCollectionRemove) { Coll *k = O(Coll, 1, O_COLLECTION); for (u32 i = 0; i < k->n; i++) if ((u64)k->v[i] == arg(c, 2)) { coll_out(k, i); break; } return 0; }
F(WdfCollectionRemoveItem) { coll_out(O(Coll, 1, O_COLLECTION), U32(2)); return 0; }
F(WdfCollectionGetItem) { Coll *k = O(Coll, 1, O_COLLECTION); return U32(2) < k->n ? (u64)k->v[U32(2)] : 0; }
F(WdfCollectionGetFirstItem) { Coll *k = O(Coll, 1, O_COLLECTION); return k->n ? (u64)k->v[0] : 0; }
F(WdfCollectionGetLastItem) { Coll *k = O(Coll, 1, O_COLLECTION); return k->n ? (u64)k->v[k->n - 1] : 0; }

// ---- registry ----
static u64 key_make(Cpu *c, u64 parent, void *name, u32 access, bool create, u32 opt, u32 *disp, u64 attr, int at) {
    u64 h = 0, oa[6] = { 48, parent, (u64)name, 0x240 }; u32 st = (u32)(create ? K(ZwCreateKey, (u64)&h, (u64)access, (u64)oa, 0ull, 0ull, (u64)opt, (u64)disp) : K(ZwOpenKey, (u64)&h, (u64)access, (u64)oa));
    if (st >> 31) return out(c, at, NULL, st);
    Key *k = obj_make(O_KEY, sizeof *k, drv(), attr, &st); if (k) k->h = h; else K(ZwClose, h);
    return out(c, at, k, st);
}
static u64 key_of(u64 h) { return h ? ((Key *)obj(h, O_KEY))->h : 0; }
F(WdfDriverOpenParametersRegistryKey) { static u16 tail[] = u"\\Parameters"; Driver *d = O(Driver, 1, O_DRIVER); size_t n = wlen(d->reg) * 2; u16 *w = pool(n + sizeof tail); memcpy(w, d->reg, n); memcpy((u8 *)w + n, tail, sizeof tail); Ustr u = { (u16)(n + sizeof tail - 2), (u16)(n + sizeof tail), 0, (u64)w }; u64 r = key_make(c, 0, &u, U32(2), true, 0, NULL, arg(c, 3), 4); pool_free(w); return r; }
F(WdfRegistryOpenKey) { return key_make(c, key_of(arg(c, 1)), P(void, 2), U32(3), false, 0, NULL, arg(c, 4), 5); }
F(WdfRegistryCreateKey) { return key_make(c, key_of(arg(c, 1)), P(void, 2), U32(3), true, U32(4), P(u32, 5), arg(c, 6), 7); }
F(WdfRegistryClose) { obj_delete(O(WObj, 1, O_KEY)); return 0; }
F(WdfRegistryWdmGetHandle) { return O(Key, 1, O_KEY)->h; }
F(WdfRegistryRemoveKey) { Key *k = O(Key, 1, O_KEY); u32 st = (u32)K(ZwDeleteKey, k->h); if (!(st >> 31)) obj_delete(&k->o); return st; }
F(WdfRegistryRemoveValue) { return K(ZwDeleteValueKey, O(Key, 1, O_KEY)->h, arg(c, 2)); }
static u32 value_get(u64 h, u64 name, u32 **info) { // KEY_VALUE_PARTIAL_INFORMATION {0, loại, cỡ, dữ liệu}, người gọi free
    u32 n = 0, st = (u32)K(ZwQueryValueKey, h, name, 2ull, 0ull, 0ull, (u64)&n); *info = NULL; if (st != 0x80000005u && st != TOO_SMALL) return st >> 31 ? st : 0xC0000001u;
    if (!(*info = pool(n + 16u))) return ST_NOMEM;
    memset(*info, 0, n + 16u); st = (u32)K(ZwQueryValueKey, h, name, 2ull, (u64)*info, (u64)n, (u64)&n); if (st >> 31) { pool_free(*info); *info = NULL; } return st;
}
F(WdfRegistryQueryValue) { u32 *v, st = value_get(O(Key, 1, O_KEY)->h, arg(c, 2), &v); if (st >> 31) return st; if (P(u32, 5)) *P(u32, 5) = v[2]; if (P(u32, 6)) *P(u32, 6) = v[1]; if (!P(void, 4) && U32(3)) st = 0xC000000Du; else if (P(void, 4) && U32(3) < v[2]) st = 0x80000005u; else if (P(void, 4)) memcpy(P(void, 4), v + 3, v[2]); pool_free(v); return st; }
F(WdfRegistryQueryMemory) { u32 *v, st = value_get(O(Key, 1, O_KEY)->h, arg(c, 2), &v); if (st >> 31) return st; if (P(u32, 6)) *P(u32, 6) = v[1]; Memory *m = mem_make(drv(), arg(c, 4), NULL, v[2] ? v[2] : 1, &st); if (m) { memcpy(m->p, v + 3, v[2]); m->size = v[2]; } pool_free(v); return out(c, 5, m, st); }
F(WdfRegistryQueryULong) { u32 *v, st = value_get(O(Key, 1, O_KEY)->h, arg(c, 2), &v); if (st >> 31) return st; if (v[1] != 4) st = 0xC0000024u; else *P(u32, 3) = v[3]; pool_free(v); return st; }
static u32 text_get(Cpu *c, u32 **v, u32 *n) { u32 st = value_get(O(Key, 1, O_KEY)->h, arg(c, 2), v); if (st >> 31) return st; if ((*v)[1] != 1 && (*v)[1] != 2) { pool_free(*v); return 0xC0000024u; } *n = (*v)[2] & ~1u; const u16 *w = (u16 *)(*v + 3); while (*n && !w[*n / 2 - 1]) *n -= 2; return 0; }
F(WdfRegistryQueryUnicodeString) { u32 *v, n, st = text_get(c, &v, &n); if (st) return st; if (P(u16, 3)) *P(u16, 3) = (u16)(n + 2); Ustr *u = P(Ustr, 4); if (u) { if (u->cap < n) st = 0x80000005u; else { memcpy((void *)u->buf, v + 3, n); u->len = (u16)n; if (u->cap >= n + 2) ((u16 *)u->buf)[n / 2] = 0; } } pool_free(v); return st; }
F(WdfRegistryQueryString) { u32 *v, n, st = text_get(c, &v, &n); if (st) return st; st = str_set(O(Str, 3, O_STRING), v + 3, n) ? 0 : ST_NOMEM; pool_free(v); return st; }
#define SET(type, data, n) K(ZwSetValueKey, O(Key, 1, O_KEY)->h, arg(c, 2), 0ull, (u64)(type), (u64)(data), (u64)(n))
F(WdfRegistryAssignValue) { return SET(U32(3), arg(c, 5), U32(4)); }
F(WdfRegistryAssignMemory) { Memory *m = O(Memory, 4, O_MEMORY); u64 at = P(u64, 5) ? P(u64, 5)[0] : 0, n = P(u64, 5) && P(u64, 5)[1] ? P(u64, 5)[1] : m->size - at; if (at > m->size || n > m->size - at) return 0xC0000206u; return SET(U32(3), (u8 *)m->p + at, n); }
F(WdfRegistryAssignULong) { u32 v = U32(3); return SET(4, &v, 4); }
static u32 text_set(Cpu *c, const Ustr *u) { u16 *w = pool(u->len + 2u); memcpy(w, (void *)u->buf, u->len); w[u->len / 2] = 0; u32 st = (u32)SET(1, w, u->len + 2u); pool_free(w); return st; }
F(WdfRegistryAssignUnicodeString) { return text_set(c, P(Ustr, 3)); }
F(WdfRegistryAssignString) { return text_set(c, &O(Str, 3, O_STRING)->u); }

// REG_MULTI_SZ: mỗi chuỗi kết thúc bằng WCHAR 0 và thêm một WCHAR 0 hết danh sách.
F(WdfRegistryAssignMultiString) {
    if (kt.irql) return ST_INVALID;
    Coll *k = O(Coll, 3, O_COLLECTION);
    if (!arg(c, 2) || !k->n) return 0xC000000Du;
    u64 bytes = 2;
    for (u32 i = 0; i < k->n; i++) {
        if (k->v[i]->kind != O_STRING) return 0xC000000Du;
        Ustr *u = &((Str *)k->v[i])->u;
        if (!u->len || (u->len & 1)) return 0xC000000Du;
        bytes += u->len + 2u;
    }
    if (bytes > UINT32_MAX) return 0xC000000Du;
    u16 *w = pool(bytes); if (!w) return ST_NOMEM;
    u32 pos = 0;
    for (u32 i = 0; i < k->n; i++) {
        Ustr *u = &((Str *)k->v[i])->u;
        const u16 *p = (const u16 *)u->buf;
        for (u32 j = 0; j < u->len / 2u; j++) {
            if (!p[j]) { pool_free(w); return 0xC000000Du; }
            w[pos++] = p[j];
        }
        w[pos++] = 0;
    }
    w[pos] = 0;
    u32 st = (u32)SET(7, w, bytes);
    pool_free(w); return st;
}
F(WdfRegistryQueryMultiString) {
    if (kt.irql) return ST_INVALID;
    if (!arg(c, 2)) return 0xC000000Du;
    Coll *k = O(Coll, 4, O_COLLECTION);
    u32 *v, st = value_get(O(Key, 1, O_KEY)->h, arg(c, 2), &v);
    if (st >> 31) return st;
    const u16 *w = (const u16 *)(v + 3);
    u32 n = v[2] / 2, initial = k->n;
    if (v[1] != 7) st = 0xC0000024u;
    else if (v[2] & 1) st = 0xC000000Du;
    else if (!n || !w[0]) st = 0xC0000089u; // STATUS_RESOURCE_DATA_NOT_FOUND
    else if (n < 3 || w[n-1] || w[n-2]) st = 0xC000000Du;
    else for (u32 i = 0; i < n-1;) {
        u32 begin = i;
        while (i < n && w[i]) i++;
        if (begin == i) { st = 0xC000000Du; break; }
        Str *s = string_make(arg(c, 3), w + begin, (i - begin) * 2, &st);
        if (!s) break;
        st = coll_add(k, &s->o);
        if (st) { obj_delete(&s->o); break; }
        i++;
    }
    // Không xóa các đối tượng có sẵn của caller khi lỗi giữa chừng.
    if (st) while (k->n > initial) {
        WObj *o = k->v[k->n - 1];
        coll_out(k, k->n - 1); obj_delete(o);
    }
    pool_free(v); return st;
}

// ---- thiết bị ----
F(WdfControlDeviceInitAllocate) { obj(arg(c, 1), O_DRIVER); Init *i = pool(sizeof *i); if (i) { memset(i, 0, sizeof *i); i->type = 0x22; i->chars = 0x100; } return (u64)i; } // FILE_DEVICE_UNKNOWN, FILE_DEVICE_SECURE_OPEN. Chuỗi quyền SDDL không xét: mọi chương trình trong engine cùng một người dùng
F(WdfDeviceInitFree) { Init *i = P(Init, 1); pool_free((void *)i->name); pool_free(i); return 0; }
F(WdfDeviceInitSetIoType) { P(Init, 1)->io = U32(2); return 0; }
F(WdfDeviceInitSetIoTypeEx) { Init *i = P(Init, 1); u32 *v = P(u32, 2); i->io = v[1]; i->io_direct = v[2] >= 3; return 0; }
F(WdfDeviceInitSetExclusive) { P(Init, 1)->excl = U32(2) & 0xff; return 0; }
F(WdfDeviceInitSetDeviceType) { P(Init, 1)->type = U32(2); return 0; }
F(WdfDeviceInitAssignName) { Init *i = P(Init, 1); Ustr *u = P(Ustr, 2); pool_free((void *)i->name); i->name = 0; if (u) { Ustr *n = pool(sizeof *n + u->len + 2u); if (!n) return ST_NOMEM; *n = (Ustr){ u->len, (u16)(u->len + 2), 0, (u64)(n + 1) }; memcpy(n + 1, (void *)u->buf, u->len); ((u16 *)(n + 1))[u->len / 2] = 0; i->name = (u64)n; } return 0; }
F(WdfDeviceInitNothing) { return 0; } // quyền truy cập, lớp thiết bị, phân trang: không có nghĩa ở đây
F(WdfDeviceInitSetCharacteristics) { Init *i = P(Init, 1); i->chars = U32(3) & 0xff ? i->chars | U32(2) : U32(2); return 0; }
F(WdfDeviceInitSetFileObjectConfig) { Init *i = P(Init, 1); memcpy(i->file_cfg, P(u8, 2), 0x28); i->has_cfg = true; if (P(u8, 3)) { memcpy(i->file_attr, P(u8, 3), 0x38); i->has_file = true; } return 0; }
F(WdfDeviceInitSetRequestAttributes) { Init *i = P(Init, 1); memcpy(i->req_attr, P(u8, 2), 0x38); i->has_req = true; return 0; }
F(WdfDeviceInitSetIoInCallerContextCallback) { P(Init, 1)->in_caller = arg(c, 2); return 0; }
static pthread_mutex_t *sync_new(void) { pthread_mutex_t *m = pool(sizeof *m); pthread_mutexattr_t a; pthread_mutexattr_init(&a); pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE); pthread_mutex_init(m, &a); return m; } // sống tới hết tiến trình
F(WdfDeviceCreate) { // (*init, thuộc tính, *ra)
    u64 *pi = P(u64, 1); Init *i = (Init *)*pi; u32 st; u64 wdm = 0; if (P(u64, 3)) *P(u64, 3) = 0;
    if ((st = (u32)K(IoCreateDevice, driver->wdm, 0ull, i->name, (u64)i->type, (u64)i->chars, (u64)i->excl, (u64)&wdm)) >> 31) return st;
    Device *d = obj_make(O_DEVICE, sizeof *d, &driver->o, arg(c, 2), &st); if (!d) { K(IoDeleteDevice, wdm); return st; }
    M(u32, wdm, DEV_FLAGS) |= i->io == 3 ? 0x10 : i->io == 1 ? 0 : 4; // DO_DIRECT_IO, DO_BUFFERED_IO
    d->wdm = wdm; d->named = i->name; pthread_mutex_init(&d->mu, NULL); d->o.sync = d->o.scope == 2 ? sync_new() : NULL;
    if (i->has_cfg) { d->on_create = M(u64, i->file_cfg, 8); d->on_close = M(u64, i->file_cfg, 0x10); d->on_cleanup = M(u64, i->file_cfg, 0x18); }
    d->has_file = i->has_file; d->has_req = i->has_req; memcpy(d->file_attr, i->file_attr, 0x38); memcpy(d->req_attr, i->req_attr, 0x38); d->in_caller = i->in_caller;
    pool_free((void *)i->name); pool_free(i); *pi = 0; pthread_mutex_lock(&listmu); static u64 serial; d->serial = ++serial; d->link = devices; devices = d; pthread_mutex_unlock(&listmu);
    return out(c, 3, d, 0);
}
F(WdfDeviceCreateSymbolicLink) { // chỉ thiết bị có tên; hỏi lại tên từ nhân để khỏi giữ hai bản
    Device *d = O(Device, 1, O_DEVICE); if (!d->named) return BAD_STATE;
    u16 w[512]; u32 n = 0; Ustr u = { 0, 0, 0, (u64)w }; u32 st = (u32)K(ObQueryNameString, d->wdm, (u64)w, (u64)sizeof w, (u64)&n); if (st >> 31) return st; u = *(Ustr *)w;
    return K(IoCreateSymbolicLink, arg(c, 2), (u64)&u);
}
F(WdfControlFinishInitializing) { M(u32, O(Device, 1, O_DEVICE)->wdm, DEV_FLAGS) &= ~0x80u; return 0; }
F(WdfDeviceWdmGetAttachedDevice) { return wdf_attached_lower(O(Device, 1, O_DEVICE)->wdm); }
F(WdfDeviceWdmGetDeviceObject) { return O(Device, 1, O_DEVICE)->wdm; }
// listmu + serial: khong mo lai thiet bi khac neu dia chi duoc tai su dung.
static Device *local_device(u64 wdm) {
    for (Device *d = devices; d; d = d->link) if (d->wdm == wdm && !d->o.dead) return d;
    return NULL;
}
F(WdfWdmDeviceGetWdfDeviceHandle) {
    pthread_mutex_lock(&listmu); Device *d = local_device(arg(c, 1)); pthread_mutex_unlock(&listmu);
    return (u64)d;
}
typedef struct PeerIo PeerIo;
typedef struct { WObj o; u64 wdm, serial, file, file_serial; u32 state; PeerIo *pending; } Target;
enum { T_RUNNING = 1, T_STOPPED, T_QUERY, T_CLOSED, T_PURGED = 6 };
F(WdfIoTargetCreate) {
    Device *d = O(Device, 1, O_DEVICE);
    u64 attr = arg(c, 2);
    if (!arg(c, 3)) return 0xC000000Du;
    if (attr && M(u64, attr, 32) && M(u64, attr, 32) != (u64)d) return out(c, 3, NULL, NOT_SUPPORTED);
    u32 st = 0;
    Target *t = obj_make(O_TARGET, sizeof *t, &d->o, attr, &st);
    if (t) t->state = T_CLOSED;
    return out(c, 3, t, st);
}
// listmu protects the device/file lists. File identity is a generation,
// not just an address which the pool can reuse after IRP_MJ_CLOSE.
static FileObj *local_file(Device *d, u64 file) {
    for (FileObj *f = d->files; f; f = f->link)
        if (f->fo == file && !f->o.dead) return f;
    return NULL;
}
static void target_clear(Target *t) {
    t->wdm = t->serial = t->file = t->file_serial = 0;
    t->state = T_CLOSED;
}
static u32 target_state(Target *t) {
    if (t->wdm) {
        Device *d = local_device(t->wdm);
        if (!d || d->serial != t->serial) target_clear(t);
        else if (t->file) {
            FileObj *f = local_file(d, t->file);
            if (!f || f->serial != t->file_serial) target_clear(t);
        }
    }
    return t->state;
}
static u32 target_open(Target *t, u64 p) {
    if (!p || M(u32, p, 0) < 48) return 0xC0000004u;
    u32 type = M(u32, p, 4), st = BAD_STATE;
    if ((type != 1 && type != 3) || M(u64,p,8) || M(u64,p,16) || M(u64,p,24)) return NOT_SUPPORTED;
    pthread_mutex_lock(&listmu);
    u32 state = target_state(t);
    if (type == 3 && state == T_QUERY) { t->state = T_RUNNING; st = 0; }
    if (type == 1 && state == T_CLOSED) {
        Device *d = local_device(M(u64,p,32));
        u64 file = M(u64,p,40);
        FileObj *f = file && d ? local_file(d, file) : NULL;
        // Accept only file objects registered by a local WDF create request.
        // The caller-supplied pointer is never dereferenced.
        if (!d || (file && !f)) st = NOT_SUPPORTED;
        else {
            t->wdm = d->wdm; t->serial = d->serial;
            t->file = file; t->file_serial = f ? f->serial : 0;
            t->state = T_RUNNING; st = 0;
        }
    }
    pthread_mutex_unlock(&listmu);
    return st;
}
F(WdfIoTargetOpen) { return target_open(O(Target, 1, O_TARGET), arg(c, 2)); }
static u32 target_change(Target *t, u32 next) {
    pthread_mutex_lock(&listmu);
    u32 state = target_state(t), st = 0;
    if (next == T_CLOSED) target_clear(t);
    else if (state == T_CLOSED || state == T_QUERY) st = BAD_STATE;
    else t->state = next;
    pthread_mutex_unlock(&listmu);
    return st;
}
static void target_quiesce(Target *t, bool cancel, bool wait);
F(WdfIoTargetCloseForQueryRemove) { Target *t = O(Target,1,O_TARGET); u32 st = target_change(t, T_QUERY); if (!st) target_quiesce(t, true, true); return st; }
F(WdfIoTargetClose) { Target *t = O(Target,1,O_TARGET); target_change(t, T_CLOSED); target_quiesce(t, true, true); return 0; }
F(WdfIoTargetStart) { return target_change(O(Target,1,O_TARGET), T_RUNNING); }
F(WdfIoTargetStop) { Target *t = O(Target,1,O_TARGET); u32 st = target_change(t, T_STOPPED); if (!st && U32(2) != 3) target_quiesce(t, U32(2) == 1, true); return st; }
F(WdfIoTargetPurge) { Target *t = O(Target,1,O_TARGET); u32 st = target_change(t, T_PURGED); if (!st) target_quiesce(t, true, U32(2) == 1); return st; }
F(WdfIoTargetGetState) {
    Target *t = O(Target,1,O_TARGET);
    pthread_mutex_lock(&listmu); u32 state = target_state(t); pthread_mutex_unlock(&listmu);
    return state;
}
F(WdfIoTargetGetDevice) { return (u64)O(Target,1,O_TARGET)->o.parent; }
static u64 target_wdm(Target *t, bool file) {
    pthread_mutex_lock(&listmu);
    u64 value = target_state(t) == T_QUERY ? 0 : (file ? t->file : t->wdm);
    pthread_mutex_unlock(&listmu);
    return value;
}
F(WdfIoTargetWdmGetTargetDeviceObject) { return target_wdm(O(Target,1,O_TARGET), false); }
F(WdfIoTargetWdmGetTargetFileObject) { return target_wdm(O(Target,1,O_TARGET), true); }
#include "wdf_peer.inc"
F(WdfDeviceGetDriver) { return (u64)driver; }
F(WdfDeviceGetDefaultQueue) { return (u64)O(Device, 1, O_DEVICE)->def; }
F(WdfDeviceRetrieveDeviceName) { Device *d = O(Device, 1, O_DEVICE); u16 w[512]; u32 n = 0, st = (u32)K(ObQueryNameString, d->wdm, (u64)w, (u64)sizeof w, (u64)&n); if (st >> 31) return st; Ustr u = *(Ustr *)w; return str_set(O(Str, 2, O_STRING), (void *)u.buf, u.len) ? 0 : ST_NOMEM; }
F(WdfDeviceGetCharacteristics) { return M(u32, O(Device, 1, O_DEVICE)->wdm, DEV_CHARS); }
F(WdfDeviceSetCharacteristics) { M(u32, O(Device, 1, O_DEVICE)->wdm, DEV_CHARS) = U32(2); return 0; }
F(WdfDeviceGetAlignmentRequirement) { return dev_alignment(O(Device,1,O_DEVICE)->wdm); }
F(WdfDeviceSetAlignmentRequirement) { dev_set_alignment(O(Device,1,O_DEVICE)->wdm,U32(2)); return 0; }
static FileObj *file_of(Device *d, u64 fo) { pthread_mutex_lock(&listmu); FileObj *f = d->files; while (f && f->fo != fo) f = f->link; pthread_mutex_unlock(&listmu); return f; }
F(WdfDeviceGetFileObject) { return (u64)file_of(O(Device, 1, O_DEVICE), arg(c, 2)); }
F(WdfFileObjectGetFileName) { FileObj *f = O(FileObj, 1, O_FILE); return f->fo ? f->fo + FO_NAME : 0; }
F(WdfFileObjectGetFlags) { return M(u32, O(FileObj, 1, O_FILE)->fo, FO_FLAGS); }
F(WdfFileObjectGetDevice) { return (u64)O(FileObj, 1, O_FILE)->dev; }
F(WdfFileObjectWdmGetFileObject) { return O(FileObj, 1, O_FILE)->fo; }

// ---- hàng đợi ----
static void queue_go(void *a);
static void queue_look(Queue *q) {
    pthread_mutex_lock(&q->mu);
    bool ready = q->head && q->dispatch && q->type != 3 && (q->type == 2 ? q->owned < q->max : !q->owned);
    bool notify = q->want && !q->owned && (q->want == 1 || !q->head);
    bool submit = !q->scheduled && !q->o.dead && (ready || notify);
    if (submit) { q->scheduled = true; atomic_fetch_add(&q->o.refs, 1); }
    pthread_mutex_unlock(&q->mu);
    if (submit) job(queue_go, q);
}
static bool cancel_off(Req *r) { return M(_Atomic u64, r->irp, IRP_CANCEL_FN) && atomic_exchange(&M(_Atomic u64, r->irp, IRP_CANCEL_FN), 0); }
F(WdfCancel);
static bool cancel_on(Req *r) { // false: yêu cầu đã bị hủy từ trước
    static u64 fn; if (!fn) fn = native_stub("wdf01000", "WdfCancel", f_WdfCancel);
    atomic_store(&M(_Atomic u64, r->irp, IRP_CANCEL_FN), fn);
    if (!M(u8, r->irp, IRP_CANCEL)) return true;
    return !cancel_off(r); // bị lấy rồi thì hàm hủy đang chạy
}
static void complete(Req *r, u32 st) {
    if (r->done) bad("yêu cầu hoàn thành hai lần", (u64)r);
    r->done = true; Queue *q = r->owned ? r->q : NULL; u64 irp = r->irp; M(u32, irp, IRP_STATUS) = st;
    if (r->major == IRP_CREATE && st >> 31 && r->file) { FileObj *f = r->file; pthread_mutex_lock(&listmu); for (FileObj **p = &r->dev->files; *p; p = &(*p)->link) if (*p == f) { *p = f->link; break; } pthread_mutex_unlock(&listmu); obj_delete(&f->o); }
    if (q) atomic_fetch_add(&q->o.refs, 1);
    obj_delete(&r->o); K(IofCompleteRequest, irp, 0ull);
    if (q) { pthread_mutex_lock(&q->mu); q->owned--; pthread_mutex_unlock(&q->mu); queue_look(q); obj_drop(&q->o); }
}
static u32 length_of(Req *r) { u8 *s = M(u8 *, r->irp, IRP_CUR); return M(u32, s, SL_PARAM); }
static void present(Queue *q, Req *r) { // không giữ khóa nào
    u8 *s = M(u8 *, r->irp, IRP_CUR); u32 n = length_of(r); int k = r->major == IRP_READ ? 1 : r->major == IRP_WRITE ? 2 : r->major == IRP_IOCTL ? 3 : r->major == 15 ? 4 : 0;
    if ((k == 1 || k == 2) && !n && !q->zero) { complete(r, 0); return; }
    u64 fn = q->on[k] ? q->on[k] : q->on[0]; if (!fn) { complete(r, ST_INVALID); return; }
    locked(&q->o, true);
    if (fn == q->on[0]) call(fn, (u64)q, (u64)r); else if (k < 3) call(fn, (u64)q, (u64)r, (u64)n); else call(fn, (u64)q, (u64)r, (u64)n, (u64)M(u32, s, SL_PARAM + 8), (u64)M(u32, s, SL_PARAM + 16));
    locked(&q->o, false);
}
static Req *queue_take(Queue *q, FileObj *f, Req *only) { // đang giữ q->mu
    for (Req **p = &q->head, *last = NULL; *p;) {
        Req *r = *p; if ((f && r->file != f) || (only && r != only)) { last = r; p = &r->next; continue; }
        if (!cancel_off(r)) { if (only) return NULL; last = r; p = &r->next; continue; } // hàm hủy đang lo
        *p = r->next; if (q->tail == r) q->tail = last;
        r->next = NULL; r->queued = false; r->owned = true; q->owned++; return r;
    }
    return NULL;
}
static void queue_state(Queue *q) { // báo cho người chờ dừng, xả hay dọn xong
    pthread_mutex_lock(&q->mu); u64 fn = 0, ctx = 0;
    if (q->want && !q->owned && (q->want == 1 || !q->head)) { q->want = 0; fn = q->idle; ctx = q->idle_ctx; q->idle = 0; pthread_cond_broadcast(&q->cv); }
    pthread_mutex_unlock(&q->mu); if (fn) call(fn, (u64)q, ctx);
}
static void queue_pump(Queue *q) {
    for (;;) {
        pthread_mutex_lock(&q->mu); Req *r = NULL;
        if (q->dispatch && !q->o.dead && q->type != 3 && (q->type == 2 ? q->owned < q->max : !q->owned)) r = queue_take(q, NULL, NULL);
        pthread_mutex_unlock(&q->mu); if (!r) break;
        present(q, r);
    }
    queue_state(q);
}
static void queue_go(void *a) {
    Queue *q = a;
    pthread_mutex_lock(&q->mu);
    q->scheduled = false;
    pthread_mutex_unlock(&q->mu);
    if (!q->o.dead) queue_pump(q);
    obj_drop(&q->o);
}
// Publish a forward atomically. A concurrent drain must never see an empty
// source on a failed transfer. Lock both queues in address order, including
// opposing forwards. Guest callbacks must run only after releasing both locks.
enum { WDF_BUSY = 0xc0200204u };
typedef struct { u64 fn, ctx; bool cancelled; } QueueNotice;
static QueueNotice ready_notice(Queue *q) {
    return (QueueNotice){ .fn = q->dispatch && q->type == 3 && q->head ? q->ready : 0, .ctx = q->ready_ctx };
}
static u32 queue_publish(Queue *q, Req *r, bool front, QueueNotice *notice, bool (*arm)(Req *)) {
    Queue *old = r->owned ? r->q : NULL;
    if (q->dev != r->dev || r->queued || r->done || r->cancel) return ST_INVALID;
    Queue *first = q, *second = old == q ? NULL : old;
    if (second && (uintptr_t)second < (uintptr_t)first) { first = old; second = q; }
    pthread_mutex_lock(&first->mu);
    if (second) pthread_mutex_lock(&second->mu);
    u32 st = 0;
    if (q->o.dead || !q->accept) st = old ? WDF_BUSY : BAD_STATE;
    else if (old && !old->owned) st = ST_INVALID;
    else {
        bool empty = !q->head;
        if (old) old->owned--;
        r->q = q; r->owned = false; r->queued = true; r->next = NULL;
        // A racing cancel callback must take q->mu before inspecting the list.
        if (!arm(r)) {
            r->queued = false;
            r->owned = true;
            q->owned++;
            notice->cancelled = true;
        } else {
            if (front) { r->next = q->head; q->head = r; }
            else if (q->tail) q->tail->next = r;
            else q->head = r;
            if (!front || !q->tail) q->tail = r;
            if (empty) *notice = ready_notice(q);
        }
    }
    if (second) pthread_mutex_unlock(&second->mu);
    pthread_mutex_unlock(&first->mu);
    return st;
}
static u32 queue_add(Queue *q, Req *r, bool front) {
    QueueNotice notice = {0};
    u32 status = queue_publish(q, r, front, &notice, cancel_on);
    if (notice.cancelled) complete(r, ST_CANCELLED);
    else if (notice.fn) call(notice.fn, (u64)q, notice.ctx);
    return status;
}
static void queue_drop(Queue *q, Req *r) { // yêu cầu còn nằm trong hàng bị hủy
    if (q->on[7]) { locked(&q->o, true); call(q->on[7], (u64)q, (u64)r); locked(&q->o, false); } else complete(r, ST_CANCELLED);
}
F(WdfCancel) { // (thiết bị, irp): đang giữ khóa hủy của nhân
    u64 irp = arg(c, 1); K(IoReleaseCancelSpinLock, (u64)M(u8, irp, IRP_CANCEL_IRQL)); Req *r = M(Req *, irp, IRP_CONTEXT); Queue *q = r->q; bool in = false;
    if (q) { pthread_mutex_lock(&q->mu); for (Req **p = &q->head, *last = NULL; *p; last = *p, p = &(*p)->next) if (*p == r) { *p = r->next; if (q->tail == r) q->tail = last; in = true; r->queued = false; r->owned = true; q->owned++; break; } pthread_mutex_unlock(&q->mu); }
    if (in) queue_drop(q, r);
    else if (r->cancel) { WObj *o = q ? &q->o : &r->dev->o; locked(o, true); call(r->cancel, (u64)r); locked(o, false); }
    return 0;
}
static void queue_purge(Queue *q, FileObj *only) {
    for (;;) { pthread_mutex_lock(&q->mu); Req *r = queue_take(q, only, NULL); pthread_mutex_unlock(&q->mu); if (!r) break; queue_drop(q, r); }
}
F(WdfIoQueueCreate) { // (thiết bị, cấu hình, thuộc tính, *ra)
    Device *d = O(Device, 1, O_DEVICE); u64 cfg = arg(c, 2); u32 st, size = M(u32, cfg, 0); if (size < 0x50) return 0xC0000004u;
    int type = M(i32, cfg, 4); if (type < 1 || type > 3) return 0xC000000Du;
    if (M(u8, cfg, 0xd) && d->def) return 0xC0000001u;
    Queue *q = obj_make(O_QUEUE, sizeof *q, &d->o, arg(c, 3), &st); if (!q) return out(c, 4, NULL, st);
    q->dev = d; q->type = type; q->zero = M(u8, cfg, 0xc); for (int i = 0; i < 8; i++) q->on[i] = M(u64, cfg, 0x10 + 8 * i); // 0 chung, 1 đọc, 2 ghi, 3 ioctl, 4 ioctl nội bộ, 5 dừng, 6 tiếp, 7 bị hủy trong hàng
    q->max = size >= 0x58 && type == 2 ? M(u32, cfg, 0x50) : 0xffffffffu; if (!q->max) q->max = 0xffffffffu;
    q->accept = q->dispatch = true; pthread_mutex_init(&q->mu, NULL); pthread_cond_init(&q->cv, NULL); q->o.sync = q->o.scope == 3 ? sync_new() : q->o.scope == 2 ? d->o.sync ? d->o.sync : (d->o.sync = sync_new()) : NULL;
    if (M(u8, cfg, 0xd)) d->def = q;
    return out(c, 4, q, 0);
}
#define Q(i) O(Queue, i, O_QUEUE)
F(WdfDeviceConfigureRequestDispatching) { Device *d = O(Device, 1, O_DEVICE); u32 k = U32(3); if (k > 31) return 0xC000000Du; if (d->by[k]) return BAD_STATE; d->by[k] = Q(2); return 0; }
F(WdfIoQueueGetDevice) { return (u64)Q(1)->dev; }
F(WdfIoQueueGetState) { Queue *q = Q(1); pthread_mutex_lock(&q->mu); u32 n = 0, own = q->owned; for (Req *r = q->head; r; r = r->next) n++; u32 s = (q->accept ? 1 : 0) | (q->dispatch ? 2 : 0) | (n ? 0 : 4) | (own ? 0 : 8); pthread_mutex_unlock(&q->mu); if (P(u32, 2)) *P(u32, 2) = n; if (P(u32, 3)) *P(u32, 3) = own; return s; }
F(WdfIoQueueStart) { Queue *q = Q(1); pthread_mutex_lock(&q->mu); q->accept = q->dispatch = true; QueueNotice n = ready_notice(q); pthread_mutex_unlock(&q->mu); if (n.fn) call(n.fn, (u64)q, n.ctx); queue_look(q); return 0; }
static u64 halt(Cpu *c, bool accept, bool dispatch, bool purge, int want, bool wait) { // want 1: hết phần driver đang giữ, 2: hết cả hàng
    Queue *q = Q(1); pthread_mutex_lock(&q->mu); q->accept = accept; q->dispatch = dispatch; q->want = want; q->idle = wait ? 0 : arg(c, 2); q->idle_ctx = wait ? 0 : arg(c, 3); pthread_mutex_unlock(&q->mu);
    if (purge) queue_purge(q, NULL);
    if (!wait) { queue_look(q); return 0; }
    if (dispatch && !purge) queue_pump(q); else queue_state(q);
    pthread_mutex_lock(&q->mu); while (q->want) { struct timespec t; clock_gettime(CLOCK_REALTIME, &t); t.tv_sec++; pthread_cond_timedwait(&q->cv, &q->mu, &t); if (q->want && !q->owned && (want == 1 || !q->head)) q->want = 0; } pthread_mutex_unlock(&q->mu);
    return 0;
}
F(WdfIoQueueStop) { return halt(c, true, false, false, 1, false); }
F(WdfIoQueueStopSynchronously) { return halt(c, true, false, false, 1, true); }
F(WdfIoQueueDrain) { return halt(c, false, true, false, 2, false); }
F(WdfIoQueueDrainSynchronously) { return halt(c, false, true, false, 2, true); }
F(WdfIoQueuePurge) { return halt(c, false, false, true, 2, false); }
F(WdfIoQueuePurgeSynchronously) { return halt(c, false, false, true, 2, true); }
F(WdfIoQueueStopAndPurge) { return halt(c, true, false, true, 2, false); }
F(WdfIoQueueStopAndPurgeSynchronously) { return halt(c, true, false, true, 2, true); }
static u64 take(Cpu *c, FileObj *f, Req *only, int at) { Queue *q = Q(1); *P(u64, at) = 0; if (q->type == 2) return ST_INVALID; pthread_mutex_lock(&q->mu); u32 st = !q->dispatch ? 0x80000025u : NO_ENTRY; Req *r = q->dispatch ? queue_take(q, f, only) : NULL; pthread_mutex_unlock(&q->mu); if (!r) return only && st == NO_ENTRY ? 0xC0000225u : st; *P(u64, at) = (u64)r; return 0; } // STATUS_WDF_PAUSED
F(WdfIoQueueRetrieveNextRequest) { return take(c, NULL, NULL, 2); }
F(WdfIoQueueRetrieveRequestByFileObject) { return take(c, O(FileObj, 2, O_FILE), NULL, 3); }
F(WdfIoQueueRetrieveFoundRequest) { Req *r = O(Req, 2, O_REQUEST); return take(c, NULL, r, 3); }
static void params(Req *r, u8 *p) { u8 *s = M(u8 *, r->irp, IRP_CUR); memset(p + 2, 0, 0x26); p[2] = s[1]; M(u32, p, 4) = r->major; if (r->major == IRP_IOCTL || r->major == 15) { M(u64, p, 8) = M(u32, s, SL_PARAM); M(u64, p, 0x10) = M(u32, s, SL_PARAM + 8); M(u32, p, 0x18) = M(u32, s, SL_PARAM + 16); M(u64, p, 0x20) = M(u64, s, SL_PARAM + 24); } else memcpy(p + 8, s + SL_PARAM, 32); if (r->major == IRP_READ || r->major == IRP_WRITE) { M(u64, p, 8) = M(u32, s, SL_PARAM); M(u64, p, 0x10) = M(u32, s, SL_PARAM + 8); M(u64, p, 0x18) = M(u64, s, SL_PARAM + 16); } }
F(WdfIoQueueFindRequest) { // (hàng, sau yêu cầu này, tệp, *tham số, *ra): chỉ xem, giữ thêm một lượt đếm
    Queue *q = Q(1); u64 after = arg(c, 2), f = arg(c, 3); *P(u64, 5) = 0; pthread_mutex_lock(&q->mu); Req *r = q->head;
    if (after) { while (r && (u64)r != after) r = r->next; if (!r) { pthread_mutex_unlock(&q->mu); return 0xC0000225u; } r = r->next; }
    while (r && f && (u64)r->file != f) r = r->next;
    if (r) { atomic_fetch_add(&r->o.refs, 1); if (P(u8, 4)) params(r, P(u8, 4)); *P(u64, 5) = (u64)r; }
    pthread_mutex_unlock(&q->mu); return r ? 0 : NO_ENTRY;
}
F(WdfIoQueueReadyNotify) { Queue *q = Q(1); if (q->type != 3) return ST_INVALID; pthread_mutex_lock(&q->mu); u32 st = 0; if (arg(c, 2) && q->ready) st = ST_INVALID; else if (!arg(c, 2) && q->dispatch) st = ST_INVALID; else { q->ready = arg(c, 2); q->ready_ctx = arg(c, 3); } QueueNotice n = ready_notice(q); pthread_mutex_unlock(&q->mu); if (!st && n.fn) call(n.fn, (u64)q, n.ctx); return st; }

// ---- yêu cầu ----
#define R(i) O(Req, i, O_REQUEST)
F(WdfRequestComplete) { complete(R(1), U32(2)); return 0; }
F(WdfRequestCompleteWithInformation) { Req *r = R(1); M(u64, r->irp, IRP_INFO) = arg(c, 3); complete(r, U32(2)); return 0; }
F(WdfRequestSetInformation) { M(u64, R(1)->irp, IRP_INFO) = arg(c, 2); return 0; }
F(WdfRequestGetInformation) { return M(u64, R(1)->irp, IRP_INFO); }
F(WdfRequestGetStatus) { return M(u32, R(1)->irp, IRP_STATUS); }
F(WdfRequestGetParameters) { params(R(1), P(u8, 2)); return 0; }
F(WdfRequestGetFileObject) { return (u64)R(1)->file; }
F(WdfRequestGetIoQueue) { return (u64)R(1)->q; }
F(WdfRequestGetRequestorMode) { return M(u8, R(1)->irp, IRP_MODE); }
F(WdfRequestIsFrom32BitProcess) { return K(IoIs32bitProcess, R(1)->irp) & 0xff; }
F(WdfRequestGetRequestorProcessId) { return K(IoGetRequestorProcessId, R(1)->irp); }
F(WdfRequestWdmGetIrp) { return R(1)->irp; }
F(WdfRequestIsReserved) { return 0; }
F(WdfRequestStopAcknowledge) { return 0; }
F(WdfRequestIsCanceled) { return M(u8, R(1)->irp, IRP_CANCEL) != 0; }
static u64 mark(Req *r, u64 fn, bool ex) { r->cancel = fn; if (cancel_on(r)) return 0; r->cancel = 0; if (ex) return ST_CANCELLED; call(fn, (u64)r); return 0; }
F(WdfRequestMarkCancelable) { mark(R(1), arg(c, 2), false); return 0; }
F(WdfRequestMarkCancelableEx) { return mark(R(1), arg(c, 2), true); }
F(WdfRequestUnmarkCancelable) { Req *r = R(1); if (!cancel_off(r)) return ST_CANCELLED; r->cancel = 0; return 0; }
static u32 buffer(Req *r, bool want_out, void **p, u64 *n) {
    u8 *s = M(u8 *, r->irp, IRP_CUR); u32 code = M(u32, s, SL_PARAM + 16), how = code & 3, nout = M(u32, s, SL_PARAM), nin = M(u32, s, SL_PARAM + 8); u64 mdl = M(u64, r->irp, IRP_MDL); *p = NULL; *n = 0;
    if (r->major == IRP_IOCTL || r->major == 15) {
        if (how == 3) return ST_INVALID;
        *n = want_out ? nout : nin; if (!*n) return TOO_SMALL;
        *p = want_out && how ? mdl ? M(void *, mdl, MDL_VA) : NULL : M(void *, r->irp, IRP_SYS);
    } else if (r->major == (want_out ? IRP_READ : IRP_WRITE)) {
        u32 fl = M(u32, r->dev->wdm, DEV_FLAGS); *n = nout; if (!*n) return TOO_SMALL;
        if (!(fl & 0x14)) return ST_INVALID;
        *p = fl & 0x10 ? mdl ? M(void *, mdl, MDL_VA) : NULL : M(void *, r->irp, IRP_SYS);
    } else return ST_INVALID;
    return *p ? 0 : ST_NOMEM;
}
static u64 retrieve(Cpu *c, bool o) { void *p; u64 n; u32 st = buffer(R(1), o, &p, &n); if (!st && n < arg(c, 2)) st = TOO_SMALL; *P(u64, 3) = st ? 0 : (u64)p; if (P(u64, 4)) *P(u64, 4) = st ? 0 : n; return st; }
F(WdfRequestRetrieveInputBuffer) { return retrieve(c, false); }
F(WdfRequestRetrieveOutputBuffer) { return retrieve(c, true); }
static u64 retrieve_mem(Cpu *c, bool o) { Req *r = R(1); WObj **m = o ? &r->out : &r->in; void *p; u64 n; u32 st = 0; if (!*m) { st = buffer(r, o, &p, &n); if (!st) *m = (WObj *)mem_make(&r->o, 0, p, n, &st); } return out(c, 2, st ? NULL : *m, st); }
F(WdfRequestRetrieveInputMemory) { return retrieve_mem(c, false); }
F(WdfRequestRetrieveOutputMemory) { return retrieve_mem(c, true); }
static u64 retrieve_mdl(Cpu *c, bool o) { Req *r = R(1); void *p; u64 n, m = 0; u32 st = buffer(r, o, &p, &n); if (!st) { m = M(u64, r->irp, IRP_MDL); if (!m) { m = K(IoAllocateMdl, (u64)p, n, 0ull, 0ull, r->irp); if (m) K(MmBuildMdlForNonPagedPool, m); else st = ST_NOMEM; } } *P(u64, 2) = m; return st; }
F(WdfRequestRetrieveInputWdmMdl) { return retrieve_mdl(c, false); }
F(WdfRequestRetrieveOutputWdmMdl) { return retrieve_mdl(c, true); }
static u64 unsafe(Cpu *c, bool o) {
    Req *r = R(1); u8 *s = M(u8 *, r->irp, IRP_CUR); bool ctl = r->major == IRP_IOCTL; u64 n = ctl && !o ? M(u32, s, SL_PARAM + 8) : M(u32, s, SL_PARAM), p = ctl && !o ? M(u64, s, SL_PARAM + 24) : M(u64, r->irp, IRP_USER);
    u32 st = ctl ? (M(u32, s, SL_PARAM + 16) & 3) == 3 ? 0 : ST_INVALID : r->major == (o ? IRP_READ : IRP_WRITE) && !(M(u32, r->dev->wdm, DEV_FLAGS) & 0x14) ? 0 : ST_INVALID; if (!st && (!n || n < arg(c, 2))) st = TOO_SMALL;
    *P(u64, 3) = st ? 0 : p; if (P(u64, 4)) *P(u64, 4) = st ? 0 : n; return st;
}
F(WdfRequestRetrieveUnsafeUserInputBuffer) { return unsafe(c, false); }
F(WdfRequestRetrieveUnsafeUserOutputBuffer) { return unsafe(c, true); }
F(WdfRequestProbeAndLockUserBuffer) { u32 st; if (!arg(c, 2) || !arg(c, 3)) return 0xC0000206u; return OUT(4, mem_make(&R(1)->o, 0, P(void, 2), arg(c, 3), &st)); }
static u64 forward(Req *r, Queue *q, bool front) {
    Queue *old = r->owned ? r->q : NULL; u32 st;
    st = queue_add(q, r, front);
    if (st) return st;
    if (old && old != q) queue_look(old);
    queue_look(q); return st;
}
F(WdfRequestForwardToIoQueue) { Req *r = R(1); Queue *q = Q(2); if (!r->owned || !r->q || r->q == q) return ST_INVALID; return forward(r, q, false); }
F(WdfRequestRequeue) { Req *r = R(1); if (!r->owned || !r->q || r->q->type != 3) return ST_INVALID; return forward(r, r->q, true); }
F(WdfDeviceEnqueueRequest) { Device *d = O(Device, 1, O_DEVICE); Req *r = R(2); Queue *q = d->by[r->major & 31] ? d->by[r->major & 31] : d->def; if (!q) return ST_INVALID; return forward(r, q, false); }

F(WdfDispatch) { // hàm IRP_MJ_* của mọi thiết bị
    u64 wdm = arg(c, 0), irp = arg(c, 1); u8 *s = M(u8 *, irp, IRP_CUR); u8 major = s[0]; u64 fo = M(u64, s, SL_FILE); u32 st = 0;
    Device *d = devices; while (d && d->wdm != wdm) d = d->link;
    if (!d) { st = ST_INVALID; goto done; }
    FileObj *f = fo ? file_of(d, fo) : NULL;
    if (major == IRP_CREATE) {
        f = obj_make(O_FILE, sizeof *f, &d->o, d->has_file ? (u64)d->file_attr : 0, &st); if (!f) goto done;
        f->fo = fo; f->dev = d;
        pthread_mutex_lock(&listmu);
        static u64 file_serial;
        f->serial = ++file_serial;
        f->link = d->files; d->files = f;
        pthread_mutex_unlock(&listmu);
        if (!d->on_create && !d->by[0]) goto done;
    } else if (major == IRP_CLEANUP) {
        if (d->on_cleanup && f) { locked(&d->o, true); call(d->on_cleanup, (u64)f); locked(&d->o, false); }
        for (;;) { Queue *q = NULL; pthread_mutex_lock(&tree); for (WObj *o = d->o.child; o && !q; o = o->next) if (o->kind == O_QUEUE) { Queue *t = (Queue *)o; pthread_mutex_lock(&t->mu); for (Req *r = t->head; r; r = r->next) if (r->file == f && M(u64, r->irp, IRP_CANCEL_FN)) q = t; pthread_mutex_unlock(&t->mu); } pthread_mutex_unlock(&tree); if (!q) break; queue_purge(q, f); }
        goto done;
    } else if (major == IRP_CLOSE) {
        if (f) { if (d->on_close) { locked(&d->o, true); call(d->on_close, (u64)f); locked(&d->o, false); } pthread_mutex_lock(&listmu); for (FileObj **p = &d->files; *p; p = &(*p)->link) if (*p == f) { *p = f->link; break; } pthread_mutex_unlock(&listmu); obj_delete(&f->o); }
        goto done;
    } else if (major == 0x12 || major == IRP_SHUTDOWN || major == IRP_FLUSH) goto done; else if (major != IRP_READ && major != IRP_WRITE && major != IRP_IOCTL && major != 15 && !d->by[major & 31]) { st = ST_INVALID; goto done; }
    Req *r = obj_make(O_REQUEST, sizeof *r, &d->o, d->has_req ? (u64)d->req_attr : 0, &st); if (!r) goto done;
    r->irp = irp; r->dev = d; r->major = major; r->file = f; M(u64, irp, IRP_CONTEXT) = (u64)r; M(u64, irp, IRP_INFO) = 0; M(u32, irp, IRP_STATUS) = 0; s[SL_CONTROL] |= 1; // IoMarkIrpPending: KMDF luôn trả PENDING
    if (major == IRP_CREATE && d->on_create) { locked(&d->o, true); call(d->on_create, (u64)d, (u64)r, (u64)f); locked(&d->o, false); return ST_PENDING; }
    if (d->in_caller && major != IRP_CREATE) { call(d->in_caller, (u64)d, (u64)r); return ST_PENDING; }
    Queue *q = d->by[major & 31] ? d->by[major & 31] : d->def;
    if (!q) { complete(r, ST_INVALID); return ST_PENDING; }
    st = queue_add(q, r, false); if (st) complete(r, st); else queue_pump(q);
    return ST_PENDING;
done:
    M(u32, irp, IRP_STATUS) = st; M(u64, irp, IRP_INFO) = 0; K(IofCompleteRequest, irp, 0ull); return st;
}

// ---- bảng hàm và WDFLDR ----
F(WdfVerifierDbgBreakPoint) { return 0; }
F(WdfVerifierKeBugCheck) { bugcheck(U32(1), arg(c, 2), arg(c, 3), arg(c, 4), arg(c, 5)); }
static const u16 answers[] = { 0, 2, 3, 7, 9, 10, 21, 34, 41, 46, 47, 48, 58, 59, 60, 73, 77, 79, 81, 82, 94, 98, 99, 100, 101, 119, 125, 126, 127, 131, 133, 141, 167, 168, 171, 175, 176, 177, 182, 183, 184, 185, 186, 187, 188, 189, 190, 191, 200, 209, 212, 213, 214, 215, 216, 218, 219, 222, 223, 224, 228, 237, 243, 247, 248, 249, 250, 251, 262, 322, 325, 326, 327, 328, 330, 331, 332, 333, 334, 335, 336, 337, 338, 339, 340, 346, 347, 348, 349, 350, 351, 352, 353, 354, 355, 356, 360, 369, 373, 374, 378, 383, 390, 391, 395, 397, 404, 405, 406, 407, 411, 421, 422, 423, 424, 425, 433, 434, 435, 436, 437, 438, 439, 443, 448, 449, 451 }; // những hàm trả NTSTATUS
F(WdfMissing) { u32 k = (u32)c->r[R11]; for (size_t i = 0; i < sizeof answers / sizeof *answers; i++) if (answers[i] == k) { klog("WDF: hàm số %u chưa có, trả STATUS_NOT_SUPPORTED", k); return NOT_SUPPORTED; } klog("WDF: hàm số %u chưa có và không báo lỗi được", k); bugcheck(0x10D, 6, k, 0, 0); }
#define E(k, n) { k, #n, f_##n },
static const struct { u16 k; const char *name; ApiFn fn; } have[] = {
    E(13, WdfCollectionCreate) E(14, WdfCollectionGetCount) E(15, WdfCollectionAdd) E(16, WdfCollectionRemove) E(17, WdfCollectionRemoveItem) E(18, WdfCollectionGetItem) E(19, WdfCollectionGetFirstItem) E(20, WdfCollectionGetLastItem)
    E(25, WdfControlDeviceInitAllocate) E(26, WdfDeviceInitNothing) E(27, WdfControlFinishInitializing) E(30, WdfWdmDeviceGetWdfDeviceHandle) E(31, WdfDeviceWdmGetDeviceObject) E(32, WdfDeviceWdmGetAttachedDevice) E(39, WdfDeviceGetDriver) E(40, WdfDeviceRetrieveDeviceName) E(50, WdfDeviceSetCharacteristics) E(51, WdfDeviceGetCharacteristics)
    E(52, WdfDeviceGetAlignmentRequirement) E(53, WdfDeviceSetAlignmentRequirement) E(54, WdfDeviceInitFree) E(61, WdfDeviceInitSetIoType) E(62, WdfDeviceInitSetExclusive) E(63, WdfDeviceInitNothing) E(64, WdfDeviceInitNothing) E(65, WdfDeviceInitNothing) E(66, WdfDeviceInitSetDeviceType)
    E(67, WdfDeviceInitAssignName) E(68, WdfDeviceInitNothing) E(69, WdfDeviceInitNothing) E(70, WdfDeviceInitSetCharacteristics) E(71, WdfDeviceInitSetFileObjectConfig) E(72, WdfDeviceInitSetRequestAttributes) E(74, WdfDeviceInitSetIoInCallerContextCallback) E(75, WdfDeviceCreate) E(80, WdfDeviceCreateSymbolicLink)
    E(90, WdfDeviceGetFileObject) E(91, WdfDeviceEnqueueRequest) E(92, WdfDeviceGetDefaultQueue) E(93, WdfDeviceConfigureRequestDispatching) E(111, WdfDpcCreate) E(112, WdfDpcEnqueue) E(113, WdfDpcCancel) E(114, WdfTickGetParentObject) E(115, WdfDpcWdmGetDpc)
    E(116, WdfDriverCreate) E(117, WdfDriverGetRegistryPath) E(118, WdfDriverWdmGetDriverObject) E(119, WdfDriverOpenParametersRegistryKey) E(120, WdfWdmDriverGetWdfDriverHandle) E(121, WdfVerifierDbgBreakPoint) E(122, WdfDriverRetrieveVersionString) E(123, WdfDriverIsVersionAvailable)
    E(137, WdfFileObjectGetFileName) E(138, WdfFileObjectGetFlags) E(139, WdfFileObjectGetDevice) E(140, WdfFileObjectWdmGetFileObject) E(152, WdfIoQueueCreate) E(153, WdfIoQueueGetState) E(154, WdfIoQueueStart) E(155, WdfIoQueueStop) E(156, WdfIoQueueStopSynchronously)
    E(167, WdfIoTargetCreate) E(168, WdfIoTargetOpen) E(169, WdfIoTargetCloseForQueryRemove) E(170, WdfIoTargetClose) E(171, WdfIoTargetStart) E(172, WdfIoTargetStop) E(173, WdfIoTargetGetState) E(174, WdfIoTargetGetDevice) E(178, WdfIoTargetWdmGetTargetDeviceObject) E(180, WdfIoTargetWdmGetTargetFileObject) E(420, WdfIoTargetPurge)
    E(182, WdfIoTargetSendReadSynchronously) E(184, WdfIoTargetSendWriteSynchronously)
    E(186, WdfIoTargetSendIoctlSynchronously) E(188, WdfIoTargetSendInternalIoctlSynchronously)
    E(157, WdfIoQueueGetDevice) E(158, WdfIoQueueRetrieveNextRequest) E(159, WdfIoQueueRetrieveRequestByFileObject) E(160, WdfIoQueueFindRequest) E(161, WdfIoQueueRetrieveFoundRequest) E(162, WdfIoQueueDrainSynchronously) E(163, WdfIoQueueDrain) E(164, WdfIoQueuePurgeSynchronously) E(165, WdfIoQueuePurge) E(166, WdfIoQueueReadyNotify)
    E(192, WdfMemoryCreate) E(193, WdfMemoryCreatePreallocated) E(194, WdfMemoryGetBuffer) E(195, WdfMemoryAssignBuffer) E(196, WdfMemoryCopyToBuffer) E(197, WdfMemoryCopyFromBuffer) E(198, WdfLookasideListCreate) E(199, WdfMemoryCreateFromLookaside)
    E(202, WdfObjectGetTypedContextWorker) E(203, WdfObjectAllocateContext) E(204, WdfObjectContextGetObject) E(205, WdfObjectReferenceActual) E(206, WdfObjectDereferenceActual) E(207, WdfObjectCreate) E(208, WdfObjectDelete)
    E(229, WdfRegistryOpenKey) E(230, WdfRegistryCreateKey) E(231, WdfRegistryClose) E(232, WdfRegistryWdmGetHandle) E(233, WdfRegistryRemoveKey) E(234, WdfRegistryRemoveValue) E(235, WdfRegistryQueryValue) E(236, WdfRegistryQueryMemory) E(238, WdfRegistryQueryUnicodeString) E(239, WdfRegistryQueryString) E(240, WdfRegistryQueryULong)
    E(237, WdfRegistryQueryMultiString)
    E(241, WdfRegistryAssignValue) E(242, WdfRegistryAssignMemory) E(243, WdfRegistryAssignMultiString) E(244, WdfRegistryAssignUnicodeString) E(245, WdfRegistryAssignString) E(246, WdfRegistryAssignULong)
    E(254, WdfRequestGetStatus) E(255, WdfRequestMarkCancelable) E(256, WdfRequestUnmarkCancelable) E(257, WdfRequestIsCanceled) E(259, WdfRequestIsFrom32BitProcess) E(263, WdfRequestComplete) E(264, WdfRequestComplete) E(265, WdfRequestCompleteWithInformation) E(266, WdfRequestGetParameters)
    E(267, WdfRequestRetrieveInputMemory) E(268, WdfRequestRetrieveOutputMemory) E(269, WdfRequestRetrieveInputBuffer) E(270, WdfRequestRetrieveOutputBuffer) E(271, WdfRequestRetrieveInputWdmMdl) E(272, WdfRequestRetrieveOutputWdmMdl) E(273, WdfRequestRetrieveUnsafeUserInputBuffer) E(274, WdfRequestRetrieveUnsafeUserOutputBuffer)
    E(275, WdfRequestSetInformation) E(276, WdfRequestGetInformation) E(277, WdfRequestGetFileObject) E(278, WdfRequestProbeAndLockUserBuffer) E(279, WdfRequestProbeAndLockUserBuffer) E(280, WdfRequestGetRequestorMode) E(281, WdfRequestForwardToIoQueue) E(282, WdfRequestGetIoQueue) E(283, WdfRequestRequeue) E(284, WdfRequestStopAcknowledge) E(285, WdfRequestWdmGetIrp)
    E(308, WdfStringCreate) E(309, WdfStringGetUnicodeString) E(310, WdfObjectAcquireLock) E(311, WdfObjectReleaseLock) E(312, WdfWaitLockCreate) E(313, WdfWaitLockAcquire) E(314, WdfWaitLockRelease) E(315, WdfSpinLockCreate) E(316, WdfSpinLockAcquire) E(317, WdfSpinLockRelease)
    E(318, WdfTimerCreate) E(319, WdfTimerStart) E(320, WdfTimerStop) E(321, WdfTickGetParentObject) E(367, WdfVerifierDbgBreakPoint) E(368, WdfVerifierKeBugCheck) E(379, WdfWorkItemCreate) E(380, WdfWorkItemEnqueue) E(381, WdfTickGetParentObject) E(382, WdfWorkItemFlush)
    E(393, WdfRequestMarkCancelableEx) E(394, WdfRequestIsReserved) E(418, WdfIoQueueStopAndPurge) E(419, WdfIoQueueStopAndPurgeSynchronously) E(432, WdfDeviceInitSetIoTypeEx) E(447, WdfRequestGetRequestorProcessId)
};
static bool table_make(void) {
    if (table[0]) return true;
    u8 *code = (u8 *)api("kernel32", "VirtualAlloc", 4, 0ull, (u64)FUNCS * 32, 0x3000ull, 0x40ull); if (!code) return false;
    u64 miss = native_stub("wdf01000", "WdfMissing", f_WdfMissing);
    for (u32 k = 0; k < FUNCS; k++) { u8 *p = code + 32 * k; p[0] = 0x41; p[1] = 0xBB; memcpy(p + 2, &k, 4); p[6] = 0x49; p[7] = 0xBA; memcpy(p + 8, &miss, 8); p[16] = 0x41; p[17] = 0xFF; p[18] = 0xE2; table[k] = (u64)p; } // mov r11d, k; mov r10, miss; jmp r10
    for (size_t i = 0; i < sizeof have / sizeof *have; i++) table[have[i].k] = native_stub("wdf01000", have[i].name, have[i].fn);
    return true;
}
F(WdfVersionBind) { // (DRIVER_OBJECT, đường registry, WDF_BIND_INFO, **globals)
    u64 b = arg(c, 2); char *name = NULL; const u16 *w = M(u16 *, b, 8); size_t n = w ? w2a(w, -1, NULL, 0) : 0; name = calloc(1, n + 2); if (n) w2a(w, -1, name, n + 1);
    u32 major = M(u32, b, 0x10), minor = M(u32, b, 0x14), count = M(u32, b, 0x1c); bool ok = !strcasecmp(name, "KmdfLibrary") && major == 1 && minor <= 33 && count && count <= FUNCS;
    if (!ok) klog("WDF: không có %s %u.%u (%u hàm)", name, major, minor, count);
    free(name); if (!ok) return 0xC0000059u; // STATUS_REVISION_MISMATCH
    if (!table_make()) return ST_NOMEM;
    if (count <= COPY_MAX) memcpy(M(void *, b, 0x20), table, 8ull * count); else *M(u64 *, b, 0x20) = (u64)table;
    memcpy((u8 *)globals + 12, "Vigi", 4); memcpy((u8 *)globals + 16, "driver", 7); *P(u64, 3) = (u64)globals; return 0;
}
F(WdfVersionUnbind) { if (driver) { obj_delete(&driver->o); driver = NULL; } return 0; }
F(WdfVersionBindClass) { klog("WDF: phần mở rộng lớp (class extension) chưa có"); return 0xC0000034u; }
F(WdfVersionUnbindClass) { return 0; }
// New WDK entry stubs query optional loader interfaces before binding.
// No interface is published by this host. Leave the caller's table untouched.
F(WdfLdrQueryInterface) { return arg(c, 0) ? 0xc00002b9u : 0xc000000du; } // STATUS_NOINTERFACE
#define L(n) { "wdfldr", #n, f_##n, NULL },
const Api kernel_wdf[] = { L(WdfLdrQueryInterface) L(WdfVersionBind) L(WdfVersionUnbind) L(WdfVersionBindClass) L(WdfVersionUnbindClass) { NULL, NULL, NULL, NULL } };
