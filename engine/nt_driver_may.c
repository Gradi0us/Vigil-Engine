// Máy chủ driver: một tiến trình riêng nạp đúng một tệp .sys, gọi DriverEntry, rồi biến mỗi yêu cầu của chương trình thành IRP.
// Driver hỏng thì chỉ tiến trình này chết: SCM thấy dịch vụ dừng, chương trình thấy ERROR_DEVICE_REMOVED. Viết theo tài liệu WDK.
#define _GNU_SOURCE
#include "nt_driver_may.h"
#include "toi_uu.h"
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>
#ifndef F_OFD_SETLK
#define F_OFD_SETLK 37
#endif
bool thread_start_host(void (*)(void *), void *);

__thread Kthread kt;
u8 *drv_obj; Module *drv_mod;
static char drv_name[1100];
static pthread_mutex_t iomu = PTHREAD_MUTEX_INITIALIZER; // tên, thiết bị, IRP. Không giữ khi gọi mã driver

void klog(const char *fmt, ...) {
    char b[1024]; va_list a; va_start(a, fmt); vsnprintf(b, sizeof b, fmt, a); va_end(a);
    fprintf(stderr, "vigil: driver %s: %s\n", drv_name, b);
}
_Noreturn void bugcheck(u32 code, u64 a, u64 b, u64 d, u64 e) { // màn hình xanh của riêng tiến trình này
    klog("dừng vì lỗi %08X (%llx, %llx, %llx, %llx)", code, (long long)a, (long long)b, (long long)d, (long long)e);
    _exit(1);
}
u64 call_(u64 fn, int n, ...) { u64 a[12]; va_list v; va_start(v, n); for (int i = 0; i < n; i++) a[i] = va_arg(v, u64); va_end(v); return guest_call(&self->cpu, fn, n, a); }
u64 api(const char *dll, const char *name, int n, ...) {
    u64 a[12], fn = api_address(dll, name); va_list v; va_start(v, n); for (int i = 0; i < n; i++) a[i] = va_arg(v, u64); va_end(v);
    return fn ? guest_call(&self->cpu, fn, n, a) : 0;
}
char *ustr(const void *p) { const Ustr *u = p; size_t k = u && u->buf ? w2a((u16 *)u->buf, u->len / 2, NULL, 0) : 0; char *s = calloc(1, k + 1); if (s && k) w2a((u16 *)u->buf, u->len / 2, s, k + 1); return s; }
static i64 now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (i64)t.tv_sec * 1000 + t.tv_nsec / 1000000; }

// ======== thiết bị và tên ========

typedef struct DevPin { struct DevPin *next; struct Dev *target; } DevPin;
typedef struct Dev { struct Dev *next; DevPin *pins; unsigned borrowed; char *name; bool excl, gone, named; int opens; _Alignas(16) u8 obj[]; } Dev;
typedef struct Name { struct Name *next; char *key, *target; Dev *dev; int fd; } Name; // target khác NULL: symlink
static Dev *devs; static Name *names; static int opens; static bool stopping;
static Dev *dev_of(u64 obj) { for (Dev *d = devs; d; d = d->next) if ((u64)d->obj == obj) return d; return NULL; }

static u32 publish(const char *name, const char *target, Dev *dev) { // đang giữ iomu
    char key[1024], path[4096], pid[16]; drv_key(name, key, sizeof key);
    if (key[0] != '\\' || !key[1]) return 0xC0000033u;
    for (Name *n = names; n; n = n->next) if (!strcmp(n->key, key)) return 0xC0000035u;
    if (!run_name(path, sizeof path, key, "@d")) return 0xC0000001u;
    int fd = -1;
    for (int i = 0; i < 8; i++) { // tệp có thể vừa bị chủ cũ xóa: khóa xong phải còn đúng là nó
        struct stat a, b; struct flock l = { .l_type = F_WRLCK, .l_len = 1 };
        fd = open(path, O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600); if (fd < 0) return 0xC0000001u;
        if (fcntl(fd, F_OFD_SETLK, &l)) { close(fd); return 0xC0000035u; }
        if (!fstat(fd, &a) && !stat(path, &b) && a.st_ino == b.st_ino) break;
        close(fd); fd = -1;
    }
    if (fd < 0) return 0xC0000001u;
    int k = snprintf(pid, sizeof pid, "%d", getpid());
    Name *n = calloc(1, sizeof *n);
    if (!n || ftruncate(fd, 0) || pwrite(fd, pid, (size_t)k, 0) != k) { free(n); unlink(path); close(fd); return ST_NOMEM; }
    *n = (Name){ names, strdup(key), target ? strdup(target) : NULL, dev, fd }; names = n;
    return 0;
}
static bool unpublish(const char *key, Dev *dev) { // key NULL: mọi tên của dev
    bool any = false;
    for (Name **p = &names, *n; (n = *p);) {
        if (key ? strcmp(n->key, key) || !n->target : n->dev != dev) { p = &n->next; continue; }
        char path[4096]; if (run_name(path, sizeof path, n->key, "@d")) unlink(path);
        close(n->fd); *p = n->next; free(n->key); free(n->target); free(n); any = true;
    }
    return any;
}
static size_t under(const char *key, const char *full) { size_t n = strlen(key); return !strncasecmp(full, key, n) && (!full[n] || full[n] == '\\') ? n : 0; } // full là key hoặc nằm dưới key
static Dev *resolve(const char *full, char *rest, size_t cap) { // tên NT -> thiết bị, phần còn lại là tên tệp. Đang giữ iomu
    char t[2048], k[2048]; const char *p = full;
    if (!strncmp(p, "\\\\.\\", 4) || !strncmp(p, "\\\\?\\", 4)) { p += 4; if (!strncasecmp(p, "GLOBALROOT\\", 11)) p += 10, snprintf(t, sizeof t, "%s", p); else snprintf(t, sizeof t, "\\??\\%s", p); }
    else snprintf(t, sizeof t, "%s", p);
    for (int depth = 0; depth < 8; depth++) {
        Name *best = NULL; size_t n = 0, m;
        for (Name *x = names; x; x = x->next) if ((m = under(x->key, t)) > n) { n = m; best = x; }
        if (!best) return NULL;
        if (best->dev) { snprintf(rest, cap, "%s", t + n); return best->dev; }
        snprintf(k, sizeof k, "%s", t + n); // symlink: thay phần đầu
        if ((size_t)snprintf(t, sizeof t, "%s%s", best->target, k) >= sizeof t) return NULL;
        if (!strncasecmp(t, "\\DosDevices\\", 12)) { snprintf(k, sizeof k, "\\??\\%s", t + 12); strcpy(t, k); }
    }
    return NULL;
}
static u8 *top_of(u8 *dev) { while (M(u8 *, dev, DEV_ATTACHED)) dev = M(u8 *, dev, DEV_ATTACHED); return dev; }

// Local device stack. iomu serializes topology, deletion and borrowed WDF
// pointers. A filter can keep a returned pointer until its own deletion,
// including through detach. Only the first query per pair allocates a pin.
static Dev *below_locked(Dev *upper) {
    for (Dev *d=devs; d; d=d->next)
        if (!d->gone && M(u64,d->obj,DEV_ATTACHED)==(u64)upper->obj) return d;
    return NULL;
}
static void reap_locked(Dev *d) {
    if (!d->gone || d->opens || d->borrowed) return;
    for (Dev **p=&devs; *p; p=&(*p)->next) if (*p==d) {
        *p=d->next;
        free(d->name);
        free(d);
        return;
    }
}
u64 wdf_attached_lower(u64 device) {
    pthread_mutex_lock(&iomu);
    Dev *upper=dev_of(device);
    Dev *lower=upper && !upper->gone ? below_locked(upper) : NULL;
    if (lower) {
        DevPin *pin=upper->pins;
        while (pin && pin->target!=lower) pin=pin->next;
        if (!pin) {
            pin=malloc(sizeof *pin);
            if (!pin) lower=NULL;
            else {
                *pin=(DevPin){ upper->pins, lower };
                upper->pins=pin;
                lower->borrowed++;
            }
        }
    }
    u64 result=lower ? (u64)lower->obj : 0;
    pthread_mutex_unlock(&iomu);
    return result;
}
static void retire_stack_locked(Dev *d) {
    Dev *lower=below_locked(d);
    if (lower) M(u64,lower->obj,DEV_ATTACHED)=M(u64,d->obj,DEV_ATTACHED);
    M(u64,d->obj,DEV_ATTACHED)=0;
    while (d->pins) {
        DevPin *p=d->pins;
        d->pins=p->next;
        p->target->borrowed--;
        reap_locked(p->target);
        free(p);
    }
    reap_locked(d);
}

F(IoCreateDevice) { // (driver, cỡ phần thêm, tên, loại, đặc tính, độc quyền, *ra)
    u32 ext = U32(1), flags = 0x80, e = 0; Ustr *u = P(Ustr, 2); *P(u64, 6) = 0;
    Dev *d = calloc(1, sizeof *d + DEV_SIZE + ext + 16); if (!d) return ST_NOMEM;
    u8 *o = d->obj; d->excl = U32(5) & 0xff;
    pthread_mutex_lock(&iomu);
    bool any = !(u && u->len) && U32(4) & 0x80; // FILE_AUTOGENERATED_DEVICE_NAME
    if ((u && u->len) || any) { static u32 serial; char auto_[32]; snprintf(auto_, sizeof auto_, "\\Device\\%08x", (serial++ << 20) + (u32)getpid()); d->name = any ? strdup(auto_) : ustr(u); e = publish(d->name, NULL, d); d->named = true; flags |= 0x40; }
    if (e) { pthread_mutex_unlock(&iomu); free(d->name); free(d); return e; }
    M(u16, o, 0) = 3; M(u16, o, 2) = (u16)(DEV_SIZE + ext); M(u64, o, DEV_DRV) = arg(c, 0); M(u32, o, DEV_FLAGS) = flags | (d->excl ? 8 : 0); M(u32, o, DEV_CHARS) = U32(4); M(u32, o, DEV_TYPE) = U32(3); o[DEV_STACK] = 1; dev_set_alignment((u64)o,63); // x64 guest cache-line mask
    if (ext) M(u64, o, DEV_EXT) = (u64)o + DEV_SIZE;
    M(u64, o, 0x138) = (u64)o; // DeviceObjectExtension: không để NULL
    event_init(o + DEV_LOCK, T_SYNC, 1);
    M(u64, o, DEV_NEXT) = M(u64, arg(c, 0), DRV_DEVS); M(u64, arg(c, 0), DRV_DEVS) = (u64)o;
    d->next = devs; devs = d;
    pthread_mutex_unlock(&iomu);
    *P(u64, 6) = (u64)o; return 0;
}
F(IoDeleteDevice) {
    pthread_mutex_lock(&iomu); Dev *d = dev_of(arg(c, 0));
    if (d) {
        unpublish(NULL, d); d->gone = true;
        for (u64 *p = &M(u64, M(u64, d->obj, DEV_DRV), DRV_DEVS); *p; p = &M(u64, *p, DEV_NEXT)) if (*p == (u64)d->obj) { *p = M(u64, d->obj, DEV_NEXT); break; }
        retire_stack_locked(d);
    }
    pthread_mutex_unlock(&iomu); return 0;
}
F(ObQueryNameString) { // (đối tượng, OBJECT_NAME_INFORMATION, cỡ, *cần): thiết bị, tệp (thiết bị + phần sau) và DRIVER_OBJECT
    char *a = NULL, *b = NULL, t[2048]; u64 o = arg(c, 0); Ustr *u = P(Ustr, 1);
    pthread_mutex_lock(&iomu); u64 dev = o; Dev *d = dev_of(o); if (!d && o != (u64)drv_obj && M(u16, o, 0) == 5) { dev = M(u64, o, FO_DEV); d = dev_of(dev); b = ustr((u8 *)o + FO_NAME); } if (d && d->name) a = strdup(d->name); pthread_mutex_unlock(&iomu);
    if (o == (u64)drv_obj) a = ustr(drv_obj + DRV_NAME);
    snprintf(t, sizeof t, "%s%s", a ? a : "", b ? b : ""); free(a); free(b);
    u32 n = (u32)a2w(t, -1, NULL, 0), need = n ? 16 + 2 * n + 2 : 16; if (P(u32, 3)) *P(u32, 3) = need;
    if (U32(2) < need) return 0xC0000004u;
    *u = (Ustr){ 0 }; if (n) { u16 *w = (u16 *)(u + 1); a2w(t, -1, w, n + 1); w[n] = 0; *u = (Ustr){ (u16)(2 * n), (u16)(2 * n + 2), 0, (u64)w }; }
    return 0;
}
F(IoCreateSymbolicLink) { char *a = ustr(P(void, 0)), *b = ustr(P(void, 1)); pthread_mutex_lock(&iomu); u32 e = publish(a, b, NULL); pthread_mutex_unlock(&iomu); free(a); free(b); return e; }
F(IoDeleteSymbolicLink) { char *a = ustr(P(void, 0)), key[1024]; drv_key(a, key, sizeof key); pthread_mutex_lock(&iomu); bool ok = unpublish(key, NULL); pthread_mutex_unlock(&iomu); free(a); return ok ? 0 : ST_NAME_GONE; }
static u8 *attach_local(Cpu *c, u64 *lower) {
    pthread_mutex_lock(&iomu);
    Dev *src=dev_of(arg(c,0)), *dst=dev_of(arg(c,1));
    u8 *link=src && dst && !src->gone && !dst->gone && !below_locked(src)
        ? dev_attach(src->obj,dst->obj,lower) : NULL;
    pthread_mutex_unlock(&iomu);
    return link;
}
F(IoAttachDeviceToDeviceStack) { return (u64)attach_local(c,NULL); }
F(IoAttachDeviceToDeviceStackSafe) {
    u64 *out=P(u64,2);
    if (!out) return 0xc000000du;
    return attach_local(c,out) ? 0 : 0xc000000eu;
}
static void detach_locked(Dev *lower) {
    if (!lower || lower->gone) return;
    Dev *filter=dev_of(M(u64,lower->obj,DEV_ATTACHED));
    if (!filter) return;
    M(u64,lower->obj,DEV_ATTACHED)=M(u64,filter->obj,DEV_ATTACHED);
    M(u64,filter->obj,DEV_ATTACHED)=0;
}
F(IoDetachDevice) {
    pthread_mutex_lock(&iomu);
    detach_locked(dev_of(arg(c,0)));
    pthread_mutex_unlock(&iomu);
    return 0;
}
F(IoGetAttachedDevice) { pthread_mutex_lock(&iomu); u8 *d=top_of(P(u8,0)); pthread_mutex_unlock(&iomu); return (u64)d; }
F(IoGetRelatedDeviceObject) { pthread_mutex_lock(&iomu); u8 *d=top_of(M(u8 *,arg(c,0),FO_DEV)); pthread_mutex_unlock(&iomu); return (u64)d; }
F(IoGetDeviceObjectPointer) { // chỉ thấy thiết bị của chính driver này: mỗi driver ở một tiến trình
    char *n = ustr(P(void, 0)), rest[2048]; pthread_mutex_lock(&iomu); Dev *d = resolve(n, rest, sizeof rest); pthread_mutex_unlock(&iomu);
    if (!d) { klog("tìm thiết bị %s của driver khác: không có", n); free(n); return ST_NAME_GONE; }
    free(n); u8 *f = pool(FO_SIZE); if (!f) return ST_NOMEM; M(u16, f, 0) = 5; M(u16, f, 2) = FO_SIZE; M(u64, f, FO_DEV) = (u64)d->obj;
    *P(u64, 2) = (u64)f; *P(u64, 3) = (u64)top_of(d->obj); return 0;
}
typedef struct Extra { struct Extra *next; u64 id; _Alignas(16) u8 data[]; } Extra;
static Extra *extras;
F(IoGetDriverObjectExtension) { for (Extra *e = extras; e; e = e->next) if (e->id == arg(c, 1)) return (u64)e->data; return 0; }
F(IoAllocateDriverObjectExtension) { *P(u64, 3) = 0; if (f_IoGetDriverObjectExtension(c)) return 0xC0000035u; Extra *e = calloc(1, sizeof *e + U32(2)); if (!e) return ST_NOMEM; e->id = arg(c, 1); e->next = extras; extras = e; *P(u64, 3) = (u64)e->data; return 0; }

// ======== IRP ========

enum { FROM_APP, ALLOCATED, BUILT };
typedef struct Conn Conn;
typedef struct Rec { // đứng ngay trước IRP mà máy chủ cấp
    struct Rec *next, *all; int kind, pins; Conn *k; u32 id, nin, nout, tid; u16 major; bool wow, queued, done, returned, cancel, whole;
    u32 status; u64 info; u8 *in, *out, *sys, *mdl; u32 method; _Alignas(16) u8 irp[];
} Rec;
struct Conn { pthread_mutex_t mu; pthread_cond_t cv; int fd; u32 pid, hold, held, held_ok; pthread_t reader; Rec *list; u8 *file; Dev *dev; };
static Rec *all_irps;

static Rec *rec_new(int kind, int stacks) {
    Rec *r = calloc(1, sizeof *r + IRP_SIZE + (size_t)stacks * SL_SIZE); if (!r) return NULL;
    u8 *i = r->irp; r->kind = kind; M(u16, i, 0) = 6; M(u16, i, 2) = (u16)(IRP_SIZE + stacks * SL_SIZE); i[IRP_STACKS] = (u8)stacks; i[IRP_LOC] = (u8)(stacks + 1);
    M(u64, i, IRP_CUR) = (u64)i + IRP_SIZE + (u64)stacks * SL_SIZE; M(u64, i, 0x20) = M(u64, i, 0x28) = (u64)i + 0x20;
    pthread_mutex_lock(&iomu); r->all = all_irps; all_irps = r; pthread_mutex_unlock(&iomu);
    return r;
}
static Rec *rec_of(u64 irp) { pthread_mutex_lock(&iomu); Rec *r = all_irps; while (r && (u64)r->irp != irp) r = r->all; pthread_mutex_unlock(&iomu); return r; }
static void rec_free(Rec *r) {
    pthread_mutex_lock(&iomu); for (Rec **p = &all_irps; *p; p = &(*p)->all) if (*p == r) { *p = r->all; break; } pthread_mutex_unlock(&iomu);
    pool_free(r->sys); if (r->kind == FROM_APP) { pool_free(r->in); pool_free(r->out); } pool_free(r->mdl); free(r);
}
static void settle(Rec *r) { // đang giữ k->mu: gỡ và bỏ khi không còn ai cần
    if (!r->done || !r->returned || r->pins) return;
    for (Rec **p = &r->k->list; *p; p = &(*p)->next) if (*p == r) { *p = r->next; break; }
    pthread_cond_broadcast(&r->k->cv); rec_free(r);
}
static u8 *mdl_new(u64 va, u32 n, u16 flags) {
    u64 pages = ((va & 0xfff) + n + 0xfff) >> 12; u8 *m = pool(MDL_SIZE + pages * 8); if (!m) return NULL;
    M(u16, m, 8) = (u16)(MDL_SIZE + pages * 8); M(u16, m, MDL_FLAGS) = flags; M(u64, m, MDL_VA) = va; M(u64, m, MDL_START) = va & ~0xfffull; M(u32, m, MDL_COUNT) = n; M(u32, m, MDL_OFFSET) = va & 0xfff; return m;
}
static u64 call_driver(u8 *dev, u8 *irp) {
    if ((i8)--irp[IRP_LOC] <= 0) bugcheck(0x35, (u64)irp, 0, 0, 0); // NO_MORE_IRP_STACK_LOCATIONS
    u8 *s = M(u8 *, irp, IRP_CUR) -= SL_SIZE; M(u64, s, SL_DEV) = (u64)dev;
    u64 drv = M(u64, dev, DEV_DRV), fn = s[0] < IRP_COUNT ? M(u64, drv, DRV_MAJOR + 8 * s[0]) : 0;
    return call(fn, (u64)dev, (u64)irp);
}
F(IofCallDriver) { return call_driver(P(u8, 0), P(u8, 1)); }

static void finish(Rec *r) { // IRP đã qua mọi tầng
    u8 *i = r->irp; u32 st = M(u32, i, IRP_STATUS); u64 info = M(u64, i, IRP_INFO);
    if (r->kind == BUILT) {
        if (r->sys && r->out && st >> 30 != 3 && info) memcpy(r->out, r->sys, info < r->nout ? info : r->nout);
        u64 *sb = M(u64 *, i, IRP_IOSB); if (sb) { sb[1] = info; __atomic_store_n(&sb[0], st, __ATOMIC_RELEASE); }
        if (M(u64, i, IRP_EVENT)) event_signal(M(void *, i, IRP_EVENT), 1);
        rec_free(r); return;
    }
    if (r->kind == ALLOCATED) { klog("IRP tự cấp đã xong mà không ai giữ lại"); return; }
    Conn *k = r->k; pthread_mutex_lock(&k->mu);
    if (r->done) { pthread_mutex_unlock(&k->mu); bugcheck(0x44, (u64)i, 0, 0, 0); } // MULTIPLE_IRP_COMPLETE_REQUESTS
    r->done = true; r->status = st; r->info = info;
    if (r->id) {
        u32 n = r->whole ? r->nout : st >> 30 == 3 ? 0 : info < r->nout ? (u32)info : r->nout; const u8 *from = r->sys && !r->whole ? r->sys : r->out;
        if (r->major == IRP_WRITE || r->major == IRP_FLUSH || !from) n = 0;
        DrvRes a = { r->id, st, info, n, 0 }; if (io_all(k->fd, &a, sizeof a, true) && n) io_all(k->fd, (void *)from, n, true);
    }
    pthread_cond_broadcast(&k->cv); settle(r); pthread_mutex_unlock(&k->mu);
}
F(IofCompleteRequest) {
    u8 *i = P(u8, 0), *s; int n = i[IRP_STACKS], loc; Rec *r = rec_of((u64)i);
    if (M(u32, i, IRP_STATUS) == ST_PENDING) bugcheck(0x44, (u64)i, 0x103, 0, 0);
    while ((loc = i[IRP_LOC]) <= n) {
        s = M(u8 *, i, IRP_CUR); u8 ctl = s[SL_CONTROL]; u64 fn = M(u64, s, SL_DONE), ctx = M(u64, s, SL_CTX);
        i[IRP_PENDING] = ctl & 1; i[IRP_LOC]++; M(u64, i, IRP_CUR) += SL_SIZE; u8 *up = s + SL_SIZE; bool more = loc < n;
        bool good = M(i32, i, IRP_STATUS) >= 0;
        if (fn && ((good && ctl & 0x40) || (!good && ctl & 0x80) || (i[IRP_CANCEL] && ctl & 0x20))) {
            s[SL_CONTROL] = 0; if ((u32)call(fn, more ? M(u64, up, SL_DEV) : 0ull, (u64)i, ctx) == (u32)ST_MORE) return 0;
        } else if (ctl & 1 && more) up[SL_CONTROL] |= 1;
    }
    if (r) finish(r);
    return 0;
}
F(IopInvalidDeviceRequest) { u8 *i = P(u8, 1); M(u32, i, IRP_STATUS) = ST_INVALID; M(u64, i, IRP_INFO) = 0; c->r[RCX] = (u64)i; f_IofCompleteRequest(c); return ST_INVALID; }

static _Atomic u64 cancel_lock;
static u8 cancel_take(void) { u8 o = irql_raise(2); i64 end = now_ms() + 10000; while (atomic_exchange(&cancel_lock, 1)) { sched_yield(); if (now_ms() > end) bugcheck(0x133, 1, (u64)&cancel_lock, 0, 0); } return o; }
F(IoAcquireCancelSpinLock) { *P(u8, 0) = cancel_take(); return 0; }
F(IoReleaseCancelSpinLock) { atomic_store(&cancel_lock, 0); irql_lower((u8)U32(0)); return 0; }
static bool irp_cancel(u8 *i) {
    u8 old = cancel_take(); i[IRP_CANCEL] = 1; u64 fn = atomic_exchange((_Atomic u64 *)&M(u64, i, IRP_CANCEL_FN), 0);
    if (fn && i[IRP_LOC] <= i[IRP_STACKS]) { i[IRP_CANCEL_IRQL] = old; call(fn, M(u64, M(u8 *, i, IRP_CUR), SL_DEV), (u64)i); return true; } // hàm hủy tự nhả khóa
    atomic_store(&cancel_lock, 0); irql_lower(old); return false;
}
F(IoCancelIrp) { return irp_cancel(P(u8, 0)); }
F(IoAllocateIrp) { Rec *r = rec_new(ALLOCATED, U32(0) & 0xff); return r ? (u64)r->irp : 0; }
F(IoFreeIrp) { Rec *r = rec_of(arg(c, 0)); if (r) rec_free(r); return 0; }
F(IoInitializeIrp) { u8 *i = P(u8, 0); int n = (int)(U32(2) & 0xff); memset(i, 0, U32(1) & 0xffff); M(u16, i, 0) = 6; M(u16, i, 2) = (u16)U32(1); i[IRP_STACKS] = (u8)n; i[IRP_LOC] = (u8)(n + 1); M(u64, i, IRP_CUR) = (u64)i + IRP_SIZE + (u64)n * SL_SIZE; M(u64, i, 0x20) = M(u64, i, 0x28) = (u64)i + 0x20; return 0; }
F(IoReuseIrp) { u8 *i = P(u8, 0); u32 st = U32(1); u16 size = M(u16, i, 2); int n = i[IRP_STACKS]; c->r[RDX] = size; c->r[R8] = (u64)n; f_IoInitializeIrp(c); M(u32, i, IRP_STATUS) = st; return 0; }
static void put_control(u8 *s, u32 nout, u32 nin, u32 code, u64 type3) { M(u32, s, SL_PARAM) = nout; M(u32, s, SL_PARAM + 8) = nin; M(u32, s, SL_PARAM + 16) = code; M(u64, s, SL_PARAM + 24) = type3; }
static u8 *next_sl(u8 *i) { return M(u8 *, i, IRP_CUR) - SL_SIZE; }
F(IoBuildDeviceIoControlRequest) { // (mã, thiết bị, vào, cỡ, ra, cỡ, nội bộ, event, iosb)
    u32 code = U32(0), nin = U32(3), nout = U32(5), cap = nin > nout ? nin : nout; u8 *dev = P(u8, 1); Rec *r = rec_new(BUILT, dev[DEV_STACK]); if (!r) return 0;
    u8 *i = r->irp, *s = next_sl(i); s[0] = U32(6) & 0xff ? 15 : IRP_IOCTL; r->out = P(u8, 4); r->nout = nout; M(u64, i, IRP_IOSB) = arg(c, 8); M(u64, i, IRP_EVENT) = arg(c, 7); M(u64, i, IRP_USER) = arg(c, 4);
    if (!(code & 3)) { if (cap) { r->sys = pool(cap); if (nin) memcpy(r->sys, P(void, 2), nin); } } else if ((code & 3) != 3) { if (nin) { r->sys = pool(nin); memcpy(r->sys, P(void, 2), nin); } r->out = NULL; if (nout) M(u64, i, IRP_MDL) = (u64)(r->mdl = mdl_new(arg(c, 4), nout, 3)); } else r->out = NULL;
    M(u64, i, IRP_SYS) = (u64)r->sys; put_control(s, nout, nin, code, (code & 3) == 3 ? arg(c, 2) : 0); return (u64)i;
}
static u64 build_fsd(Cpu *c, u64 event, u64 iosb) { // (major, thiết bị, vùng, cỡ, *vị trí, ...)
    u8 *dev = P(u8, 1); u32 n = U32(3), major = U32(0), fl = M(u32, dev, DEV_FLAGS); Rec *r = rec_new(BUILT, dev[DEV_STACK]); if (!r) return 0;
    u8 *i = r->irp, *s = next_sl(i); s[0] = (u8)major; M(u64, i, IRP_IOSB) = iosb; M(u64, i, IRP_EVENT) = event;
    if (major == IRP_READ || major == IRP_WRITE) {
        M(u32, s, SL_PARAM) = n; if (P(i64, 4)) M(i64, s, SL_PARAM + 16) = *P(i64, 4);
        if (fl & 4 && n) { r->sys = pool(n); if (major == IRP_WRITE) memcpy(r->sys, P(void, 2), n); else { r->out = P(u8, 2); r->nout = n; } } else if (fl & 16 && n) M(u64, i, IRP_MDL) = (u64)(r->mdl = mdl_new(arg(c, 2), n, 3)); else M(u64, i, IRP_USER) = arg(c, 2);
        M(u64, i, IRP_SYS) = (u64)r->sys;
    }
    return (u64)i;
}
F(IoBuildSynchronousFsdRequest) { return build_fsd(c, arg(c, 5), arg(c, 6)); }
F(IoBuildAsynchronousFsdRequest) { return build_fsd(c, 0, arg(c, 5)); }
F(IoGetRequestorProcessId) { Rec *r = rec_of(arg(c, 0)); return r && r->k ? r->k->pid : 4; }
F(IoIs32bitProcess) { Rec *r = P(void, 0) ? rec_of(arg(c, 0)) : NULL; return r ? r->wow : kt.wow; }

// Hàng đợi IRP hủy an toàn (IO_CSQ): 08 chèn, 10 gỡ, 18 xem tiếp, 20 khóa, 28 nhả, 30 xong phần bị hủy. IRP trỏ về CSQ qua DriverContext[3]
F(IoCsqInitialize) { u64 *q = P(u64, 0); q[0] = 1; for (int i = 1; i < 7; i++) q[i] = arg(c, i); q[7] = 0; return 0; }
F(IoCsqInitializeEx) { f_IoCsqInitialize(c); *P(u32, 0) = 3; return 0; }
static u8 csq_lock(u64 *q) { u8 o = 0; call(q[4], (u64)q, (u64)&o); return o; }
static void csq_unlock(u64 *q, u8 o) { call(q[5], (u64)q, (u64)o); }
#define CANCEL_FN(i) ((_Atomic u64 *)&M(u64, i, IRP_CANCEL_FN))
F(CsqCancel) { // hàm hủy đặt vào IRP
    u8 *i = P(u8, 1); u64 *q = NULL, *x = M(u64 *, i, IRP_CONTEXT + 24); atomic_store(&cancel_lock, 0); irql_lower(i[IRP_CANCEL_IRQL]);
    if (x && (u32)x[0] == 2) { q = (u64 *)x[2]; x[1] = 0; } else q = x; // 2: IO_CSQ_IRP_CONTEXT { kiểu, irp, csq }
    u8 o = csq_lock(q); call(q[2], (u64)q, (u64)i); csq_unlock(q, o); call(q[6], (u64)q, (u64)i); return 0;
}
static u64 csq_cancel_fn;
static u64 csq_insert(u64 *q, u8 *i, u64 *x, u64 ctx, bool ex) {
    if (x) { *(u32 *)x = 2; x[1] = (u64)i; x[2] = (u64)q; M(u64, i, IRP_CONTEXT + 24) = (u64)x; } else M(u64, i, IRP_CONTEXT + 24) = (u64)q;
    u8 o = csq_lock(q); M(u8 *, i, IRP_CUR)[SL_CONTROL] |= 1; u32 st = ex ? (u32)call(q[1], (u64)q, (u64)i, ctx) : (call(q[1], (u64)q, (u64)i), 0);
    if (st >> 31) { csq_unlock(q, o); return st; }
    atomic_store(CANCEL_FN(i), csq_cancel_fn);
    if (i[IRP_CANCEL] && atomic_exchange(CANCEL_FN(i), 0)) { call(q[2], (u64)q, (u64)i); csq_unlock(q, o); call(q[6], (u64)q, (u64)i); return 0; } // đã bị hủy trước khi vào hàng
    csq_unlock(q, o); return 0;
}
F(IoCsqInsertIrp) { return csq_insert(P(u64, 0), P(u8, 1), P(u64, 2), 0, *P(u32, 0) == 3); }
F(IoCsqInsertIrpEx) { return csq_insert(P(u64, 0), P(u8, 1), P(u64, 2), arg(c, 3), true); }
static u64 csq_out(u64 *q, u64 i) { if (!atomic_exchange(CANCEL_FN(i), 0)) return 0; call(q[2], (u64)q, i); u64 x = M(u64, i, IRP_CONTEXT + 24); if (x && *(u32 *)x == 2) ((u64 *)x)[1] = 0; M(u64, i, IRP_CONTEXT + 24) = 0; return i; }
F(IoCsqRemoveNextIrp) { u64 *q = P(u64, 0), ctx = arg(c, 1), i = 0; u8 o = csq_lock(q); while ((i = call(q[3], (u64)q, i, ctx)) && !csq_out(q, i)) {} csq_unlock(q, o); return i; }
F(IoCsqRemoveIrp) { u64 *q = P(u64, 0), *x = P(u64, 1); u8 o = csq_lock(q); u64 i = x[1] ? csq_out(q, x[1]) : 0; csq_unlock(q, o); return i; }

// ======== kết nối: mỗi handle của chương trình một luồng đọc ========

static Rec *irp_make(Conn *k, u16 major, u8 *dev) { Rec *r = rec_new(FROM_APP, dev[DEV_STACK]); if (!r) return NULL; r->k = k; r->major = major; u8 *i = r->irp, *s = next_sl(i); i[IRP_MODE] = 1; s[0] = (u8)major; M(u64, s, SL_FILE) = M(u64, i, IRP_FILE) = (u64)k->file; return r; }
static void irp_run(Rec *r) { // trên luồng hiện tại
    Conn *k = r->k; kt.pid = k->pid; kt.conn = k; kt.user = true; kt.wow = r->wow; u8 *i = r->irp; M(u64, i, IRP_THREAD) = (u64)kt.thread;
    u8 *dev = top_of(k->dev->obj); if (r->cancel) i[IRP_CANCEL] = 1;
    u32 st = (u32)call_driver(dev, i);
    if (kt.irql) bugcheck(0x4A, (u64)drv_obj, kt.irql, 0, 0); // IRQL_GT_ZERO_AT_SYSTEM_SERVICE
    kt.conn = NULL; kt.user = false; kt.pid = 4;
    pthread_mutex_lock(&k->mu); r->returned = true;
    if (!r->done) {
        if (st == ST_PENDING) { if (r->id) { DrvRes a = { r->id, ST_PENDING, 0, 0, 0 }; io_all(k->fd, &a, sizeof a, true); } }
        else { klog("hàm xử lý IRP loại %u trả %08x mà không hoàn thành IRP", r->major, st); r->done = true; r->status = st; r->returned = false; if (r->id) { DrvRes a = { r->id, st, 0, 0, 0 }; io_all(k->fd, &a, sizeof a, true); } pthread_cond_broadcast(&k->cv); } // giữ lại IRP: driver có thể còn đụng tới
    }
}
static void irp_job(void *arg) {
    for (Rec *r = arg, *n; r; r = n) { // cùng một luồng của chương trình thì theo đúng thứ tự
        Conn *k = r->k; u32 tid = r->tid; irp_run(r); settle(r);
        for (n = k->list; n && !(n->queued && n->tid == tid); n = n->next) {}
        if (n) n->queued = false;
        pthread_mutex_unlock(&k->mu);
    }
}
static u32 irp_sync(Conn *k, u16 major, i64 limit, const DrvReq *q) { // CREATE, CLEANUP, CLOSE: chờ tại chỗ
    Rec *r = irp_make(k, major, top_of(k->dev->obj)); if (!r) return ST_NOMEM;
    u64 sec[4] = { 0 }; u8 *s = next_sl(r->irp);
    if (q) { M(u32, sec, 0x10) = q->access; M(u64, s, SL_PARAM) = (u64)sec; M(u32, s, SL_PARAM + 8) = 1u << 24 | 0x40; M(u16, s, SL_PARAM + 18) = (u16)q->share; r->wow = q->flags & DRV_WOW; }
    pthread_mutex_lock(&k->mu); r->pins = 1; r->next = k->list; k->list = r; pthread_mutex_unlock(&k->mu);
    irp_run(r);
    i64 end = now_ms() + limit; struct timespec t = { end / 1000, end % 1000 * 1000000 }; int e = 0;
    while (!r->done && !e) e = pthread_cond_timedwait(&k->cv, &k->mu, &t);
    u32 st = r->done ? r->status : 0xC00000B5u; if (!r->done) klog("IRP loại %u không xong sau %lld ms", major, (long long)limit);
    r->pins = 0; settle(r); pthread_mutex_unlock(&k->mu); return st;
}
static void cancel_pending(Conn *k, u32 id) { // id 0: tất cả
    for (;;) {
        pthread_mutex_lock(&k->mu); Rec *r = k->list; while (r && (r->done || r->cancel || (id && r->id != id))) r = r->next;
        if (!r) { pthread_mutex_unlock(&k->mu); return; }
        r->cancel = true; bool waiting = r->queued; r->pins++; pthread_mutex_unlock(&k->mu);
        if (!waiting) irp_cancel(r->irp);
        pthread_mutex_lock(&k->mu); r->pins--; settle(r); pthread_mutex_unlock(&k->mu);
        if (id) return;
    }
}
static bool conn_request(Conn *k, const DrvReq *q) { // yêu cầu thường. false: kết nối hỏng
    u32 more = q->flags & DRV_OUT ? q->nout : 0; bool ctl = q->major == IRP_IOCTL || q->major == IRP_FSCTL;
    if ((u64)q->nin + q->nout > DRV_MAX) return false;
    u8 *dev = top_of(k->dev->obj); Rec *r = irp_make(k, q->major, dev); if (!r) return false;
    u8 *i = r->irp, *s = next_sl(i); u32 fl = M(u32, dev, DEV_FLAGS), method = ctl ? q->code & 3 : fl & 4 ? 0 : fl & 16 ? 1 : 3;
    r->id = q->id; r->tid = q->tid; r->wow = q->flags & DRV_WOW; r->nin = q->nin; r->nout = q->nout;
    if (ctl ? !method : method == 0) { u32 cap = q->nin > q->nout ? q->nin : q->nout; if (cap && !(r->sys = pool(cap))) return false; if (q->nin && !io_all(k->fd, r->sys, q->nin, false)) return false; }
    else {
        if (q->nin && (!(r->in = pool(q->nin)) || !io_all(k->fd, r->in, q->nin, false))) return false;
        if (q->nout && (!(r->out = pool(q->nout)) || (more && !io_all(k->fd, r->out, more, false)))) return false;
    }
    if (ctl) {
        if (method == 1 || method == 2) { r->sys = r->in; r->in = NULL; if (q->nout) M(u64, i, IRP_MDL) = (u64)(r->mdl = mdl_new((u64)r->out, q->nout, 3)); }
        r->whole = method != 0; put_control(s, q->nout, q->nin, q->code, method == 3 ? (u64)r->in : 0); M(u64, i, IRP_USER) = (u64)r->out;
    } else {
        u32 n = q->major == IRP_READ ? q->nout : q->nin; u8 *b = q->major == IRP_READ ? r->out : r->in;
        M(u32, s, SL_PARAM) = n; M(u64, s, SL_PARAM + 16) = q->off;
        if (method == 1 && n) M(u64, i, IRP_MDL) = (u64)(r->mdl = mdl_new((u64)b, n, 3)); else if (method == 3) M(u64, i, IRP_USER) = (u64)b;
    }
    M(u64, i, IRP_SYS) = (u64)r->sys; M(u32, i, IRP_FLAGS) = method == 0 ? 0x10 : 0;
    pthread_mutex_lock(&k->mu); Rec **p = &k->list;
    for (; *p; p = &(*p)->next) if ((*p)->id && !(*p)->returned && !(*p)->done && (*p)->tid == r->tid) r->queued = true;
    *p = r; bool go = !r->queued; pthread_mutex_unlock(&k->mu);
    if (go) job(irp_job, r);
    return true;
}
static u32 conn_open(Conn *k, const DrvReq *q, const char *name) {
    char rest[2048]; u8 *f = pool(FO_SIZE); if (!f) return ST_NOMEM;
    pthread_mutex_lock(&iomu); Dev *d = resolve(name, rest, sizeof rest); u32 e = 0;
    if (!d) e = ST_NAME_GONE; else if (stopping || d->gone || M(u32, d->obj, DEV_FLAGS) & 0x80) e = 0xC000000Eu; else if (d->excl && d->opens) e = 0xC0000022u;
    if (!e) { d->opens++; opens++; M(i32, d->obj, DEV_REFS)++; k->dev = d; }
    pthread_mutex_unlock(&iomu); if (e) { pool_free(f); return e; }
    size_t n = a2w(rest, -1, NULL, 0); u16 *w = pool(n * 2 + 2); a2w(rest, -1, w, n + 1);
    k->file = f; k->pid = q->pid; M(u16, f, 0) = 5; M(u16, f, 2) = FO_SIZE; M(u64, f, FO_DEV) = (u64)d->obj; M(u32, f, FO_FLAGS) = 0x40000; M(Ustr, f, FO_NAME) = (Ustr){ (u16)(n * 2), (u16)(n * 2 + 2), 0, (u64)w };
    f[FO_RIGHTS] = q->access & 1; f[FO_RIGHTS + 1] = q->access >> 1 & 1; f[FO_RIGHTS + 3] = q->share & 1; f[FO_RIGHTS + 4] = q->share >> 1 & 1; f[FO_RIGHTS + 5] = q->share >> 2 & 1; event_init(f + 0x80, T_SYNC, 1); event_init(f + 0x98, T_EVENT, 0);
    return irp_sync(k, IRP_CREATE, 30000, q);
}
static void conn_drop(Conn *k) { pthread_mutex_lock(&iomu); k->dev->opens--; opens--; M(i32, k->dev->obj, DEV_REFS)--; pthread_mutex_unlock(&iomu); }
static void conn_run(void *arg) {
    Conn *k = arg; DrvReq q; char name[2048]; kthread_enter(4); bool opened = false, polite = false; k->reader = pthread_self();
    if (!io_all(k->fd, &q, sizeof q, false) || q.magic != DRV_MAGIC || q.major != IRP_CREATE || q.nin >= sizeof name || !io_all(k->fd, name, q.nin, false)) goto out;
    name[q.nin] = 0; u32 st = conn_open(k, &q, name); DrvRes a = { q.id, st, 0, 0, 0 };
    opened = !(st >> 31); if (!opened && k->dev) conn_drop(k);
    io_all(k->fd, &a, sizeof a, true); if (!opened) goto out;
    while (io_all(k->fd, &q, sizeof q, false) && q.magic == DRV_MAGIC) {
        if (q.major == IRP_CLOSE) { polite = true; break; }
        if (q.major == DRV_CANCEL) { cancel_pending(k, q.code); continue; }
        if (q.major == DRV_HELD) { pthread_mutex_lock(&k->mu); k->held = q.code; k->held_ok = q.nout; pthread_cond_broadcast(&k->cv); pthread_mutex_unlock(&k->mu); continue; }
        if (!conn_request(k, &q)) { klog("yêu cầu hỏng hoặc hết bộ nhớ: đóng kết nối"); break; }
    }
    if (!polite) cancel_pending(k, 0); // chương trình đã chết: như Windows hủy IRP của luồng thoát
    irp_sync(k, IRP_CLEANUP, 4000, NULL);
    cancel_pending(k, 0);
    pthread_mutex_lock(&k->mu); i64 end = now_ms() + 3000; struct timespec t = { end / 1000, end % 1000 * 1000000 }; int e = 0;
    while (k->list && !e) e = pthread_cond_timedwait(&k->cv, &k->mu, &t);
    if (k->list) klog("còn IRP chưa xong sau khi đóng handle");
    pthread_mutex_unlock(&k->mu);
    irp_sync(k, IRP_CLOSE, 4000, NULL); conn_drop(k);
out:
    pthread_mutex_lock(&k->mu); int fd = k->fd; k->fd = -1; pthread_mutex_unlock(&k->mu); close(fd); // vỏ Conn để lại: event và IRP kẹt còn trỏ tới
}

// Event của chương trình gọi: máy chủ chỉ cầm số, việc bật tắt gửi về cho chương trình tự làm
typedef struct { u8 type, pad[7]; Conn *k; u32 id; } Remote;
u32 remote_event(u64 handle, u64 *obj) {
    Conn *k = kt.conn; if (!k || pthread_equal(k->reader, pthread_self())) return 0xC0000008u;
    pthread_mutex_lock(&k->mu); u32 id = ++k->hold; DrvRes a = { id, 0, handle, 0, DRV_HOLD }; io_all(k->fd, &a, sizeof a, true);
    i64 end = now_ms() + 3000; struct timespec t = { end / 1000, end % 1000 * 1000000 }; int e = 0;
    while (k->held < id && !e && k->fd >= 0) e = pthread_cond_timedwait(&k->cv, &k->mu, &t);
    bool ok = k->held == id && k->held_ok; pthread_mutex_unlock(&k->mu);
    Remote *r = ok ? pool(sizeof *r) : NULL; if (!r) return 0xC0000008u;
    r->type = T_REMOTE; r->k = k; r->id = id; *obj = (u64)r; return 0;
}
void remote_signal(u64 obj, int kind) {
    Remote *r = (Remote *)obj; Conn *k = r->k; DrvRes a = { r->id, 0, 0, 0, (u32)kind };
    pthread_mutex_lock(&k->mu); if (k->fd >= 0) io_all(k->fd, &a, sizeof a, true); pthread_mutex_unlock(&k->mu);
    if (kind == DRV_DROP) pool_free(r);
}

// ======== lệnh của nhân mà CPU ảo không có ========

bool driver_fault(Cpu *c) {
    if (!drv_mod || c->rip - drv_mod->base >= drv_mod->size) return false;
    const u8 *p = (const u8 *)c->rip; u8 rex = (*p & 0xf0) == 0x40 ? *p++ : 0;
    if (p[0] == 0x0f && (p[1] == 0x20 || p[1] == 0x22) && rex & 4 && !(p[2] >> 3 & 7)) { // MOV r, CR8 và MOV CR8, r
        int r = (p[2] & 7) | (rex & 1) << 3; if (p[1] == 0x20) c->r[r] = kt.irql; else kt.irql = c->r[r] & 15;
        c->rip = (u64)p + 3; return true;
    }
    Insn i; const u64 page = 0xFFFFF78000000000ull;
    if (!decode((const u8 *)c->rip, c->rip, &i) || i.sk != K_M || i.dk == K_M) return false;
    u64 at = (u64)i.disp + (i.base == NOREG ? 0 : c->r[i.base]) + (i.index == NOREG ? 0 : c->r[i.index] * i.scale);
    if (at - page >= 0x1000) return false;
    i.disp = (i64)(0x7FFE0000 + (at - page)); i.base = i.index = NOREG; i.seg = 0; // KUSER_SHARED_DATA: cùng nội dung với trang của chương trình
    execute(c, &i, c->rip + i.len); return true;
}

// ======== nạp và vòng đời ========

static const struct { const char *name, *dll, *to; } alias[] = {
    { "ExpInterlockedPushEntrySList", "kernel32", "InterlockedPushEntrySList" }, { "ExpInterlockedPopEntrySList", "kernel32", "InterlockedPopEntrySList" }, { "ExpInterlockedFlushSList", "kernel32", "InterlockedFlushSList" }, { "ExQueryDepthSList", "kernel32", "QueryDepthSList" },
    { "ExIsProcessorFeaturePresent", "kernel32", "IsProcessorFeaturePresent" }, { "InitializeSListHead", "kernel32", "InitializeSListHead" }, { "KeQueryPerformanceCounterRaw", "ntdll", "RtlQueryPerformanceCounter" },
};
static u64 made(const Api *a) { static struct { const Api *a; u64 at; } seen[1024]; static int n; for (int i = 0; i < n; i++) if (seen[i].a == a) return seen[i].at; u64 v = a->fn ? native_stub(a->dll, a->name, a->fn) : (u64)a->data; if (n < 1024) { seen[n].a = a; seen[n++].at = v; } return v; }
u64 routine(const char *dll, const char *name, u32 ordinal) {
    (void)ordinal; if (!name) return 0;
    bool wdf = !strcasecmp(dll, "WDFLDR.SYS"); if (!wdf && strcasecmp(dll, "ntoskrnl.exe") && strcasecmp(dll, "hal.dll")) return 0; // mỗi driver một tiến trình: không nối được sang driver khác
    const Api *const tab[] = { wdf ? kernel_wdf : kernel_io, wdf ? NULL : kernel_ke, wdf ? NULL : kernel_phu };
    for (int t = 0; t < 3; t++) for (const Api *a = tab[t]; a && a->name; a++) if (!strcmp(a->name, name)) return made(a);
    if (wdf) return 0;
    for (size_t i = 0; i < sizeof alias / sizeof *alias; i++) if (!strcmp(alias[i].name, name)) return api_address(alias[i].dll, alias[i].to);
    if (!strncmp(name, "Rtl", 3) || !strncmp(name, "Nt", 2) || !strncmp(name, "Dbg", 3)) return api_address("ntdll", name);
    if (!strncmp(name, "Zw", 2)) { u64 v = api_address("ntdll", name); if (v) return v; char t[128]; snprintf(t, sizeof t, "Nt%s", name + 2); return api_address("ntdll", t); }
    if (name[0] == '_' || (name[0] >= 'a' && name[0] <= 'z')) { u64 v; static const char *const lib[] = { "crt", "vcruntime140", "ntdll" }; for (int i = 0; i < 3; i++) if ((v = api_address(lib[i], name))) return v; }
    return 0;
}
F(MmGetSystemRoutineAddress) { char *n = ustr(P(void, 0)); u64 v = routine("ntoskrnl.exe", n, 0); if (!v) klog("hỏi hàm %s: chưa có", n); free(n); return v; }
F(DriverCrash) { u64 *ep = P(u64, 0), *rec = (u64 *)ep[0]; u32 code = (u32)rec[0]; if (code == 0xC0000096) klog("lệnh đặc quyền tại +%llx (MSR, CR, cổng, ngắt): driver đụng phần cứng, engine không làm thay", (long long)(rec[2] - drv_mod->base)); bugcheck(0x1E, code, rec[2] - (rec[2] - drv_mod->base < drv_mod->size ? drv_mod->base : 0), rec[4], rec[5]); }

static u64 shut[16]; static int shut_n;
F(IoRegisterShutdownNotification) { if (shut_n == 16) return ST_NOMEM; shut[shut_n++] = arg(c, 0); return 0; }
F(IoUnregisterShutdownNotification) { for (int i = 0; i < shut_n; i++) if (shut[i] == arg(c, 0)) shut[i--] = shut[--shut_n]; return 0; }
F(IoRegisterDriverReinitialization) { M(u64, drv_obj, DRV_SIZE) = arg(c, 1); M(u64, drv_obj, DRV_SIZE + 8) = arg(c, 2); return 0; }

static bool image_path(char *host, size_t cap, char *win, size_t wcap) { // ImagePath của dịch vụ -> tệp thật
    void *v = svc_read(drv_name, "ImagePath", 1, NULL); char t[2048] = ""; if (v) w2a(v, -1, t, sizeof t); free(v);
    char *p = t; while (*p == ' ' || *p == '"') p++;
    size_t n = strlen(p); while (n && (p[n - 1] == '"' || p[n - 1] == ' ')) p[--n] = 0;
    static const char *const sys[] = { "\\SystemRoot\\", "%SystemRoot%\\", "\\Windows\\" };
    if (!strncmp(p, "\\??\\", 4)) p += 4;
    if (!*p) snprintf(win, wcap, "C:\\Windows\\System32\\drivers\\%s.sys", drv_name);
    else if (p[1] == ':') snprintf(win, wcap, "%s", p);
    else { for (int i = 0; i < 3; i++) if (!strncasecmp(p, sys[i], strlen(sys[i]))) { p += strlen(sys[i]); break; } snprintf(win, wcap, "C:\\Windows\\%s", p + (*p == '\\')); }
    return path_host(win, host, cap) && !access(host, R_OK);
}
static u64 wide(const char *s, Ustr *u) { size_t n = a2w(s, -1, NULL, 0); u16 *w = pool(n * 2 + 2); a2w(s, -1, w, n + 1); *u = (Ustr){ (u16)(n * 2), (u16)(n * 2 + 2), 0, (u64)w }; return (u64)u; }
static bool alone(void) { // không còn chương trình nào ngoài các máy chủ driver
    static WinProc p[256]; int n = proc_list(p, 256); for (int i = 0; i < n; i++) if (p[i].pid != (u32)getpid() && !strstr(p[i].path, "\\vigil-driver.exe")) return false; return true;
}
static u32 quit(u32 err) { svc_driver_step(1, 0, err, NULL, 0); char p[4096], pid[24]; snprintf(pid, sizeof pid, "%d", getpid()); if (run_name(p, sizeof p, pid, "@s")) unlink(p); proc_end(err); fflush(NULL); _exit((int)(err & 255)); }
u32 driver_main(Cpu *c);
u32 driver_main(Cpu *c) {
    const char *s = strchr(cmdline_utf8, ' '); char host[4096], win[2048], t[2300]; snprintf(drv_name, sizeof drv_name, "%s", s ? s + 1 : ""); u32 missing, e;
    if (svc_driver_step(0, 0, 0, NULL, 0) < 0) return 1063; // không phải do SCM mở
    if (!image_path(host, sizeof host, win, sizeof win)) { klog("không thấy tệp %s", win); quit(2); }
    if (!(drv_mod = pe_driver_load(host, routine, &missing, &e))) { klog("không nạp được %s (%u)", win, e); quit(e == 216 ? 193 : e ? e : 193); }
    if (missing) { klog("thiếu %u hàm của nhân, không chạy", missing); quit(127); }
    kthread_enter(4); csq_cancel_fn = native_stub("ntoskrnl", "CsqCancel", f_CsqCancel); u64 invalid = native_stub("ntoskrnl", "IopInvalidDeviceRequest", f_IopInvalidDeviceRequest);
    api("kernel32", "SetUnhandledExceptionFilter", 1, native_stub("ntoskrnl", "DriverCrash", f_DriverCrash));
    u8 *d = drv_obj = pool(DRV_SIZE + 0x80), *x = d + DRV_SIZE + 0x10; Ustr *reg = pool(sizeof *reg);
    M(u16, d, 0) = 4; M(u16, d, 2) = DRV_SIZE; M(u64, d, DRV_START) = drv_mod->base; M(u32, d, DRV_IMAGE) = (u32)drv_mod->size; M(u64, d, DRV_EXTENSION) = (u64)x; M(u64, d, DRV_INIT) = drv_mod->entry; M(u64, x, 0) = (u64)d;
    snprintf(t, sizeof t, "\\Driver\\%s", drv_name); wide(t, &M(Ustr, d, DRV_NAME)); wide(drv_name, &M(Ustr, x, 0x18)); snprintf(t, sizeof t, "\\Registry\\Machine\\System\\CurrentControlSet\\Services\\%s", drv_name); wide(t, reg);
    for (int i = 0; i < IRP_COUNT; i++) M(u64, d, DRV_MAJOR + 8 * i) = invalid;
    char path[4096], pid[24]; snprintf(pid, sizeof pid, "%d", getpid()); int door = run_name(path, sizeof path, pid, "@s") ? run_sock(path, true) : -1; if (door < 0) quit(31);
    e = (u32)call(drv_mod->entry, (u64)d, (u64)reg);
    if (e >> 31) { klog("DriverEntry trả %08x", e); e = nt_to_win(e); quit(e ? e : 31); }
    for (u64 o = M(u64, d, DRV_DEVS); o; o = M(u64, o, DEV_NEXT)) M(u32, o, DEV_FLAGS) &= ~0x80u; // DO_DEVICE_INITIALIZING: nhân tự bỏ cho thiết bị dựng trong DriverEntry
    if (M(u64, d, DRV_SIZE)) call(M(u64, d, DRV_SIZE), (u64)d, M(u64, d, DRV_SIZE + 8), 1ull);
    u64 unload = M(u64, d, DRV_UNLOAD); svc_driver_step(4, unload != 0, 0, win, (u32)drv_mod->size);
    i64 idle = 0, look = now_ms() + 10000; bool last = false;
    for (;;) {
        struct pollfd pf = { door, POLLIN, 0 };
        if (poll(&pf, 1, 50) > 0) {
            int fd = accept4(door, NULL, NULL, SOCK_CLOEXEC); Conn *k = fd >= 0 ? calloc(1, sizeof *k) : NULL;
            if (k) { pthread_condattr_t a; pthread_condattr_init(&a); pthread_condattr_setclock(&a, CLOCK_MONOTONIC); pthread_mutex_init(&k->mu, NULL); pthread_cond_init(&k->cv, &a); k->fd = fd; setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &(struct timeval){ 30, 0 }, sizeof(struct timeval)); if (!thread_start_host(conn_run, k)) { close(fd); free(k); } }
        }
        int cmd = svc_driver_step(0, 0, 0, NULL, 0); pthread_mutex_lock(&iomu); int busy = opens; pthread_mutex_unlock(&iomu);
        if (cmd < 0) quit(1); // SCM không còn nhận là của mình
        if (now_ms() > look) { look = now_ms() + 10000; if (!busy && alone()) { if (!idle) idle = now_ms(); last = now_ms() - idle > 30000; } else idle = 0; }
        if (cmd > 1) svc_driver_step(4, unload != 0, 0, NULL, 0); // INTERROGATE và mã riêng: driver không có hàm nhận
        if (cmd == 1 && busy) { stopping = true; svc_driver_step(3, 0, 0, NULL, 0); }
        if (last) for (int i = shut_n; i-- > 0;) { Rec *r = rec_new(BUILT, ((u8 *)shut[i])[DEV_STACK]); if (r) { next_sl(r->irp)[0] = IRP_SHUTDOWN; call_driver((u8 *)shut[i], r->irp); } }
        if ((cmd == 1 || stopping || last) && !busy) { stopping = true; if (unload) call(unload, (u64)d); dpc_flush(); quit(0); }
    }
    (void)c;
}

const Api kernel_io[] = {
    D(IoCreateDevice) D(IoDeleteDevice) D(IoCreateSymbolicLink) { "ntoskrnl", "IoCreateUnprotectedSymbolicLink", f_IoCreateSymbolicLink, NULL }, D(IoDeleteSymbolicLink) D(ObQueryNameString) D(IoAttachDeviceToDeviceStack) D(IoAttachDeviceToDeviceStackSafe) D(IoDetachDevice)
    D(IoGetAttachedDevice) { "ntoskrnl", "IoGetAttachedDeviceReference", f_IoGetAttachedDevice, NULL }, D(IoGetRelatedDeviceObject) D(IoGetDeviceObjectPointer) D(IoGetDriverObjectExtension) D(IoAllocateDriverObjectExtension)
    D(IofCallDriver) { "ntoskrnl", "IoCallDriver", f_IofCallDriver, NULL }, { "ntoskrnl", "PoCallDriver", f_IofCallDriver, NULL }, D(IofCompleteRequest) { "ntoskrnl", "IoCompleteRequest", f_IofCompleteRequest, NULL },
    D(IoAcquireCancelSpinLock) D(IoReleaseCancelSpinLock) D(IoCancelIrp) D(IoAllocateIrp) D(IoFreeIrp) D(IoInitializeIrp) D(IoReuseIrp) D(IoBuildDeviceIoControlRequest) D(IoBuildSynchronousFsdRequest) D(IoBuildAsynchronousFsdRequest)
    D(IoGetRequestorProcessId) D(IoIs32bitProcess) D(IoCsqInitialize) D(IoCsqInitializeEx) D(IoCsqInsertIrp) D(IoCsqInsertIrpEx) D(IoCsqRemoveNextIrp) D(IoCsqRemoveIrp) D(MmGetSystemRoutineAddress)
    D(IoRegisterShutdownNotification) D(IoUnregisterShutdownNotification) D(IoRegisterDriverReinitialization)
    { NULL, NULL, NULL, NULL }
};
