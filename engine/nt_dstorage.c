// dstorage.dll, dstoragecore.dll (DirectStorage): tệp đi thẳng vào bộ nhớ GPU đọc được.
// Đường thường của game: ReadFile vào bộ đệm riêng, memcpy vào khối upload, rồi GPU chép sang tài nguyên (đĩa -> RAM hai lần, cộng một bản tạm của game).
// Ở đây: nhiều luồng pread thẳng vào khối upload đang ánh xạ, GPU chép một lần; tài nguyên đích mà CPU thấy được thì pread thẳng vào nó, không còn lần chép nào.
// Một luồng điều phối lo mọi hàng đợi (theo mức ưu tiên), nên cả tiến trình chỉ có một khối staging cho mỗi thiết bị. Direct3D 12 được gọi qua bảng hàm như chương trình bình thường gọi.
#define _GNU_SOURCE
#include "nt_ext.h"
#include "toi_uu.h"
#include "frame_log.h"
#include "bo_nho.h"
#include <pthread.h>
#include <fcntl.h>
#include <errno.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/uio.h>

#include "gdeflate.h"
#define UNUSED __attribute__((unused))
#define F(n) static u64 f_##n(Cpu *c UNUSED)
#define COUNT(a) ((int)(sizeof(a) / sizeof *(a)))
#define MIN(a, b) ((a) < (b) ? (a) : (b))
#define MAX(a, b) ((a) > (b) ? (a) : (b))
#define UP(v, a) (((v) + (a) - 1) & ~((u64)(a) - 1))
u64 kcall(const char *name, int n, ...); // nt_user.c
bool thread_start_host(void (*fn)(void *), void *arg);
enum { OK = 0 };
#define E_NOIFACE 0x80004002u
#define E_PTR 0x80004003u
#define E_FAIL_ 0x80004005u
#define E_MEM 0x8007000Eu
#define E_ARG 0x80070057u
#define E_NOTIMPL_ 0x80004001u
#define E_PENDING_ 0x8000000Au
#define DS_E(n) (0x89240000u | (n)) // dstorageerr.h
enum { X_RUNNING = 1, X_CAPACITY = 3, X_EOF = 7, X_ACCESS = 9, X_NOTOPEN = 0xb, X_RESERVED = 0xc, X_DSTSIZE = 0xf, X_CLOSED = 0x10, X_PRIORITY = 0x13, X_INDEX = 0x15, X_HANDLE = 0x17, X_SOURCE = 0x1b, X_SMALL = 0x21, X_FENCE = 0x22, X_STATUS = 0x23, X_MEMPRIO = 0x24, X_DECOMP = 0x30 };
enum { D_MEMORY, D_BUFFER, D_REGION, D_MULTI, D_TILES };
enum { C_REQUEST, C_STATUS, C_SIGNAL, C_EVENT };
enum { FMT_NONE, FMT_GDEFLATE, FMT_CUSTOM = 0x80 };

typedef struct { u32 l, t, f, r, b, k; } Box;
typedef struct { // DSTORAGE_REQUEST
    u8 fmt, zero[7]; u64 opt;                       // opt: bit 0 loại nguồn, bit 1..7 loại đích
    union { struct { u64 file, off; u32 size; } f; struct { u64 p; u32 size; } m; } s;
    union { struct { u64 p; u32 size; } m; struct { u64 res, off; u32 size; } b; struct { u64 res; u32 sub; Box box; } r; struct { u64 res; u32 first; } a; struct { u64 res; u32 at[4], n, box, w; u16 h, d; } t; u64 raw[5]; } d;
    u32 full; u64 tag; const char *name;
} Req;
_Static_assert(sizeof(Req) == 104, "DSTORAGE_REQUEST");
typedef struct { u64 type; u16 cap; i8 prio; const char *name; u64 device; } QDesc; // DSTORAGE_QUEUE_DESC
_Static_assert(sizeof(QDesc) == 32, "DSTORAGE_QUEUE_DESC");
typedef struct { u32 count, pad, hr, kind; union { struct { u16 file[260]; char name[64]; Req r; } q; struct { char name[64]; u32 index; } s; struct { u64 fence, value; } g; u64 event; } u; } ErrRec;
_Static_assert(sizeof(ErrRec) == 704, "DSTORAGE_ERROR_RECORD");
typedef struct { u32 fmt; u32 w, h, d, pitch; } Foot;
typedef struct { u64 off; Foot f; } Placed;
typedef struct { u64 res; u32 type; union { Placed p; u32 sub; } u; } TexLoc;
typedef struct { u32 dim; u64 align, w; u32 h; u16 layers, mips; u32 fmt, samples, quality, layout, flags; } ResDesc;
_Static_assert(sizeof(ResDesc) == 56 && sizeof(TexLoc) == 48, "D3D12_RESOURCE_DESC");

typedef struct { u64 vt; _Atomic u32 ref; int hold; bool closed; u64 h; int fd; u64 size; u16 path[260]; } DFile;      // hold: số lệnh đang giữ (khóa mu)
typedef struct { u64 vt; _Atomic u32 ref; int hold; u32 n; char name[64]; _Atomic u32 hr[]; } Stat;
typedef struct Batch Batch;
typedef struct Cmd { struct Cmd *next; Batch *b; u8 kind, dst; bool dead, direct; _Atomic u32 hr; Req r; DFile *file; Stat *st; u32 index; u64 obj, value; // obj: tài nguyên đích, hàng rào hay handle sự kiện
    u64 bytes, at; u8 *to; Placed *lay; u32 nlay; void *packed; u64 id; bool taken; } Cmd; // bytes: cỡ sau giải nén. at: chỗ trong staging. to: nơi dữ liệu tới. packed: bản nén
typedef struct Gpu { struct Gpu *next; u64 device, queue, fence, value, staging; u8 *map; u64 cap; int users; struct { u64 alloc, list; bool busy; } rec[8]; struct { u64 at, n; } live[64]; int nlive; } Gpu;
typedef struct Queue { u64 vt; _Atomic u32 ref; struct Queue *next; QDesc d; char name[64]; bool closed; Gpu *gpu; Cmd *wait, **wait_end, *sub, **sub_end; u32 used, nwait; Batch *first, **last; u64 event; ErrRec err; u32 agg; } Queue; // wait: chưa Submit. sub: đã Submit, chưa vào lô
struct Batch { Batch *next; Queue *q; Cmd *first, **last; int n; _Atomic int left; u8 state; int rec; bool live; u64 base, value; bool copies; };  // live: đang giữ một khoảng staging từ base
enum { B_READ, B_GPU };
typedef struct Job { struct Job *next; Batch *b; int fd; u64 off; const u8 *src; int n; struct iovec v[32]; Cmd *who[32]; } Job;

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER, job_mu = PTHREAD_MUTEX_INITIALIZER; static pthread_cond_t room = PTHREAD_COND_INITIALIZER, job_cv = PTHREAD_COND_INITIALIZER;
static struct { _Atomic u32 ref; bool made; u32 staging; i32 conf[8]; } fac = { .staging = 32u << 20 };
static Queue *queues; static Gpu *gpus; static Job *jobs, **jobs_end = &jobs; static u64 wake, custom_event; static bool running; static int workers;
static Cmd *custom[1024]; static int ncustom; static u64 next_id; // yêu cầu đang chờ chương trình tự giải nén
#define LOCK() pthread_mutex_lock(&mu)
#define UNLOCK() pthread_mutex_unlock(&mu)

static const Guid IID_Unk = { 0, 0, 0, { 0xc0, 0, 0, 0, 0, 0, 0, 0x46 } };
static const Guid IID_File = { 0x5de95e7b, 0x955a, 0x4868, { 0xa7, 0x3c, 0x24, 0x3b, 0x29, 0xf4, 0xb8, 0xda } }, IID_Factory = { 0x6924ea0c, 0xc3cd, 0x4826, { 0xb1, 0x0a, 0xf6, 0x4f, 0x4e, 0xd9, 0x27, 0xc1 } }, IID_Status = { 0x82397587, 0x7cd5, 0x453b, { 0xa0, 0x2e, 0x31, 0x37, 0x9b, 0xd6, 0x46, 0x56 } };
static const Guid IID_Queue = { 0xcfdbd83f, 0x9e06, 0x4fda, { 0x8e, 0xa5, 0x69, 0x04, 0x21, 0x37, 0xf4, 0x9b } }, IID_Queue1 = { 0xdd2f482c, 0x5eff, 0x41e8, { 0x9c, 0x9e, 0xd2, 0x37, 0x4b, 0x27, 0x81, 0x28 } }, IID_Queue2 = { 0xb1c9d643, 0x3a49, 0x44a2, { 0xb4, 0x6f, 0x65, 0x36, 0x49, 0x47, 0x0d, 0x18 } };
static const Guid IID_Custom = { 0x97179b2f, 0x2c21, 0x49ca, { 0x82, 0x91, 0x4e, 0x1b, 0xf4, 0xa1, 0x60, 0xdf } }, IID_Custom1 = { 0x0d47c6c9, 0xe61a, 0x4706, { 0x93, 0xb4, 0x68, 0xbf, 0xe3, 0xf4, 0xaa, 0x4a } };
static const Guid IID_CQueue = { 0x0ec870a6, 0x5d7e, 0x4c22, { 0x8c, 0xfc, 0x5b, 0xaa, 0xe0, 0x76, 0x16, 0xed } }, IID_CAlloc = { 0x6102dee4, 0xaf59, 0x4b09, { 0xb9, 0x99, 0xb4, 0x4d, 0x73, 0xf0, 0x9b, 0x24 } }, IID_CList = { 0x5b160d0f, 0xac1b, 0x4185, { 0x8b, 0xa8, 0xb3, 0xae, 0x42, 0xa5, 0xa4, 0x55 } };
static const Guid IID_CFence = { 0x0a753dcf, 0xc4d8, 0x4b91, { 0xad, 0xf6, 0xbe, 0x5a, 0x60, 0xd9, 0x5a, 0x76 } }, IID_CRes = { 0x696442be, 0xa72e, 0x4059, { 0xbc, 0x79, 0x5b, 0x5c, 0x98, 0x04, 0x0f, 0xad } };

// ======== gọi đối tượng Direct3D 12 qua bảng hàm ========
static u64 vcall(u64 o, int slot, int n, const u64 *a) { u64 v[12] = { o }; memcpy(v + 1, a, (size_t)n * 8); return guest_call(&self->cpu, (*(u64 **)o)[slot], n + 1, v); }
#define V(o, slot, ...) vcall(o, slot, (int)(sizeof((u64[]){ __VA_ARGS__ }) / 8), (u64[]){ __VA_ARGS__ })
#define V0(o, slot) vcall(o, slot, 0, NULL)
static void hold(u64 o) { if (o) V0(o, 1); }
static void drop(u64 o) { if (o) V0(o, 2); }
static bool bad(u64 hr) { return (u32)hr >> 31; }
static void poke(void) { if (wake) signal_handle(wake); }

static void copy_name(char *to, const char *s) { size_t k = 0; if (s) for (; k < 63 && s[k]; k++) to[k] = s[k]; to[k] = 0; }
// ghi lỗi vào hồ sơ của hàng đợi; giữ nguyên lỗi đầu tiên. Gọi khi đang giữ mu
static void fail(Queue *q, Cmd *k, u32 hr) {
    if (!q->err.count++) {
        ErrRec *e = &q->err; e->hr = hr; e->kind = k->kind; memset(&e->u, 0, sizeof e->u);
        if (k->kind == C_REQUEST) { if (k->file) memcpy(e->u.q.file, k->file->path, sizeof e->u.q.file); copy_name(e->u.q.name, k->r.name); e->u.q.r = k->r; }
        else if (k->kind == C_STATUS) { if (k->st) memcpy(e->u.s.name, k->st->name, 64); e->u.s.index = k->index; }
        else if (k->kind == C_SIGNAL) { e->u.g.fence = k->obj; e->u.g.value = k->value; } else e->u.event = k->obj;
    }
    if (q->event) signal_handle(q->event);
}
static void file_unhold(DFile *f) { if (!f || --f->hold) return; if (f->h && (f->closed || !f->ref)) { u64 h = f->h; f->h = 0; f->fd = -1; handle_close(h); } if (!f->ref) free(f); }
static void stat_unhold(Stat *s) { if (s && !--s->hold && !s->ref) free(s); }
static void cmd_free(Cmd *k) { file_unhold(k->file); stat_unhold(k->st); free(k->lay); free(k->packed); free(k); }

// ======== luồng đọc đĩa ========
static void batch_step(Batch *b) { if (atomic_fetch_sub_explicit(&b->left, 1, memory_order_acq_rel) == 1) poke(); }
static void cmd_err(Cmd *k, u32 hr) { u32 none = 0; atomic_compare_exchange_strong(&k->hr, &none, hr); }
static void job_put(Job *j);
static u32 gd_submit(Cmd *k) {
    bool mem=k->r.opt&1;
    const u8 *p=mem?(const u8 *)k->r.s.m.p:k->packed;
    u64 n=mem?k->r.s.m.size:k->r.s.f.size;
    if (n<12 || p[0]!=4 || p[1]!=251) return DS_E(X_DECOMP);
    u32 count=gd_word(p)>>16, tail=gd_word(p+4);
    u32 head=8+4*count;
    if (!count || head>n || (tail&3)!=1 || tail>=262144 ||
        (count-1)*65536ull+(tail>>2?tail>>2:65536)!=k->bytes) return DS_E(X_DECOMP);
    u64 at=0;
    for (u32 i=0;i<count;i++) {
        u64 end=i+1<count?gd_word(p+12+4*i):at+gd_word(p+8);
        if (end>n-head || end<at+128 || (end&3)) return DS_E(X_DECOMP);
        if (!k->b) {
            if (!gd_tile(p+head+at,end-at,k->to+65536ull*i,MIN(65536ull,k->bytes-65536ull*i))) return DS_E(X_DECOMP);
            at=end; continue;
        }
        Job *j=calloc(1,sizeof *j); if (!j) return E_MEM;
        j->fd=-2; j->who[0]=k; j->b=k->b; j->src=p+head+at; j->off=end-at;
        j->v[0]=(struct iovec){k->to+65536ull*i,MIN(65536ull,k->bytes-65536ull*i)};
        job_put(j); at=end;
    }
    return OK;
}
static void custom_add(Cmd *k) { // dữ liệu nén đã tới: giao cho chương trình
    if (k->r.fmt==FMT_GDEFLATE && fac.conf[1]>=0) {
        u32 hr=gd_submit(k); if (hr) cmd_err(k,hr);
        batch_step(k->b); return;
    }
    LOCK(); bool ok = ncustom < COUNT(custom); if (ok) { k->id = ++next_id; custom[ncustom++] = k; } UNLOCK();
    if (!ok) { cmd_err(k, E_MEM); batch_step(k->b); } else if (custom_event) signal_handle(custom_event);
}
static void job_run(Job *j) {
    int i = 0; u64 off = j->off; struct iovec *v = j->v; bool poked = false;
    if (j->fd==-2) {
        if (!gd_tile(j->src,j->off,v->iov_base,v->iov_len)) cmd_err(j->who[0],DS_E(X_DECOMP));
    } else if (j->src) memcpy(v->iov_base, j->src, v->iov_len);
    else while (i < j->n) {
        ssize_t r = preadv(j->fd, v + i, j->n - i, (off_t)off);
        if (r < 0 && errno == EINTR) continue;
        if (r < 0 && errno == EFAULT && !poked) { // trang đang tạm khóa ghi (mem.odia, mem.tep, mã tự sửa): tự ghi một chữ mỗi trang để bộ bắt lỗi mở khóa rồi đọc lại
            poked = true; for (int k = i; k < j->n; k++) for (size_t o = 0; o < v[k].iov_len; o += 4096) ((volatile u8 *)v[k].iov_base)[o] = 0;
            continue;
        }
        if (r <= 0) { u32 hr = !r ? DS_E(X_EOF) : errno == EFAULT ? DS_E(X_ACCESS) : 0x80070000u | errno_to_win(errno); for (; i < j->n; i++) cmd_err(j->who[i], hr); break; }
        if (fl_on()) fl_add(CPU_FRAMELOG_READ, (u64)r);
        off += (u64)r; while (i < j->n && (size_t)r >= v[i].iov_len) r -= (ssize_t)v[i++].iov_len;
        if (r) { v[i].iov_base = (u8 *)v[i].iov_base + r; v[i].iov_len -= (size_t)r; }
    }
    for (i = 0; i < j->n; i++) if (j->who[i]->packed && !(j->who[i]->taken)) { j->who[i]->taken = true; if (atomic_load(&j->who[i]->hr)) batch_step(j->b); else custom_add(j->who[i]); }
    Batch *b = j->b; free(j); batch_step(b);
}
static void *job_main(void *p UNUSED) {
    extern void role_worker(void) __attribute__((weak)); if (role_worker) role_worker();
    for (;;) {
        pthread_mutex_lock(&job_mu); while (!jobs) pthread_cond_wait(&job_cv, &job_mu);
        Job *j = jobs; if (!(jobs = j->next)) jobs_end = &jobs; pthread_mutex_unlock(&job_mu); job_run(j);
    }
    return NULL;
}
static void job_put(Job *j) { // luồng đọc mở dần theo số việc đang chờ
    int limit=fac.conf[j->fd==-2?1:0];
    int most=limit>0?MIN(limit,16):6;
    atomic_fetch_add(&j->b->left, 1); j->next = NULL;
    pthread_mutex_lock(&job_mu); bool more = (jobs || !workers) && workers < most;
    if (more) { pthread_t t; pthread_attr_t a; pthread_attr_init(&a); pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED); pthread_attr_setstacksize(&a, 256 << 10); if (!pthread_create(&t, &a, job_main, NULL)) workers++; pthread_attr_destroy(&a); }
    if (!workers) { pthread_mutex_unlock(&job_mu); job_run(j); return; } // không mở được luồng nào: tự làm
    *jobs_end = j; jobs_end = &j->next; pthread_cond_signal(&job_cv); pthread_mutex_unlock(&job_mu);
}
static int by_place(const void *a, const void *b) { const Cmd *x = *(Cmd *const *)a, *y = *(Cmd *const *)b; if (x->file != y->file) return x->file < y->file ? -1 : 1; return (x->r.s.f.off > y->r.s.f.off) - (x->r.s.f.off < y->r.s.f.off); }
enum { CHUNK = 1 << 20 }; // lần đọc dài hơn mức này được chia cho nhiều luồng
static void read_all(Batch *b, Cmd **v, int n) {
    qsort(v, (size_t)n, sizeof *v, by_place); Job *j = NULL; u64 sum = 0, end = 0;
    for (int i = 0; i < n; i++) {
        Cmd *k = v[i]; u64 off = k->r.s.f.off, left = k->r.s.f.size; u8 *to = k->packed ? k->packed : k->to;
        if (j && (j->fd != k->file->fd || end != off || j->n == COUNT(j->v) || sum >= CHUNK || k->packed)) { job_put(j); j = NULL; }
        while (left) {
            if (!j) { if (!(j = malloc(sizeof *j))) { cmd_err(k, E_MEM); if (k->packed) batch_step(b); break; } j->b = b; j->fd = k->file->fd; j->off = off; j->src = NULL; j->n = 0; sum = 0; }
            u64 m = MIN(left, CHUNK - (sum < CHUNK ? sum : 0)); if (left - m < CHUNK / 4) m = left; if (k->packed) m = left; // bản nén đi một mạch để biết lúc nào đủ
            j->v[j->n] = (struct iovec){ to, m }; j->who[j->n++] = k; sum += m; to += m; off += m; left -= m; end = off;
            if (left || k->packed) { job_put(j); j = NULL; }
        }
    }
    if (j) job_put(j);
}

// ======== khối staging và lệnh chép ========
static bool gpu_open(Gpu *g) {
    if (g->queue) return true;
    u32 qd[4] = { 3 /* COPY */, 0, 0, 0 };
    if (bad(V(g->device, 8, (u64)qd, (u64)&IID_CQueue, (u64)&g->queue)) || bad(V(g->device, 36, 0, 0, (u64)&IID_CFence, (u64)&g->fence))) { drop(g->queue); g->queue = 0; return false; }
    return true;
}
static void staging_free(Gpu *g) { if (g->staging) { V(g->staging, 9, 0, 0); drop(g->staging); g->staging = 0; g->map = NULL; g->cap = 0; } }
static bool staging_grow(Gpu *g, u64 need) { // khối nhỏ trước, chỉ lớn lên khi có yêu cầu cần, và chỉ khi không ai đang dùng
    u64 n = MIN(MAX(need * 3, 8u << 20), (u64)fac.staging); if (n < need) n = need;
    if (g->nlive) return false;
    staging_free(g); u32 hp[5] = { 2 /* UPLOAD */, 0, 0, 1, 1 }; ResDesc d = { .dim = 1, .w = n, .h = 1, .layers = 1, .mips = 1, .samples = 1, .layout = 1 };
    if (bad(V(g->device, 27, (u64)hp, 0x1000 /* không cần xóa trắng */, (u64)&d, 0xac3 /* GENERIC_READ */, 0, (u64)&IID_CRes, (u64)&g->staging))) { g->staging = 0; return false; }
    if (bad(V(g->staging, 8, 0, (u64)(u32[4]){ 0 }, (u64)&g->map)) || !g->map) { drop(g->staging); g->staging = 0; return false; }
    g->cap = n; return true;
}
static int staging_take(Gpu *g, u64 n, u64 *at) { // chỗ trống đầu tiên đủ lớn. live xếp theo at
    if (g->nlive == COUNT(g->live)) return -1;
    u64 from = 0; int i = 0; for (; i < g->nlive; i++) { if (g->live[i].at - from >= n) break; from = UP(g->live[i].at + g->live[i].n, 65536); }
    if (from + n > g->cap) return -1;
    memmove(g->live + i + 1, g->live + i, (size_t)(g->nlive - i) * sizeof *g->live); g->live[i].at = from; g->live[i].n = n; g->nlive++; *at = from; return i;
}
static void staging_give(Gpu *g, u64 at) { for (int i = 0; i < g->nlive; i++) if (g->live[i].at == at) { g->nlive--; memmove(g->live + i, g->live + i + 1, (size_t)(g->nlive - i) * sizeof *g->live); return; } }
static int rec_take(Gpu *g) {
    for (int i = 0; i < COUNT(g->rec); i++) if (!g->rec[i].busy) {
        if (!g->rec[i].alloc) { if (bad(V(g->device, 9, 3, (u64)&IID_CAlloc, (u64)&g->rec[i].alloc))) { g->rec[i].alloc = 0; return -1; } if (bad(V(g->device, 12, 0, 3, g->rec[i].alloc, 0, (u64)&IID_CList, (u64)&g->rec[i].list))) { drop(g->rec[i].alloc); g->rec[i].alloc = 0; return -1; } }
        else { V0(g->rec[i].alloc, 8); if (bad(V(g->rec[i].list, 10, g->rec[i].alloc, 0))) return -1; }
        g->rec[i].busy = true; return i;
    }
    return -1;
}
static void record(Gpu *g, u64 list, Cmd *k) {
    if (k->dst == D_BUFFER) { V(list, 15, k->obj, k->r.d.b.off, g->staging, k->at, k->bytes); return; }
    if (k->dst == D_TILES) { V(list, 18, k->obj, (u64)k->r.d.t.at, (u64)&k->r.d.t.n, g->staging, k->at, 3 /* NO_HAZARD | LINEAR_BUFFER_TO_SWIZZLED */); return; }
    for (u32 i = 0; i < k->nlay; i++) {
        TexLoc d = { .res = k->obj, .type = 0, .u.sub = k->r.d.a.first + i }, s = { .res = g->staging, .type = 1, .u.p = k->lay[i] }; s.u.p.off += k->at; Box *b = &k->r.d.r.box; bool one = k->dst == D_REGION;
        V(list, 16, (u64)&d, one ? b->l : 0, one ? b->t : 0, one ? b->f : 0, (u64)&s, 0);
    }
}

// ======== kiểm một yêu cầu, tính cỡ ========
void *d3d12_direct(void *resource, u64 *size) __attribute__((weak)); // nt_d3d12.c, nếu có: chỗ CPU ghi thẳng được của một buffer nằm ở bộ nhớ chung
static u32 cmd_check(Queue *q, Cmd *k) {
    Req *r = &k->r; u32 src = r->opt & 1, dst = r->opt >> 1 & 127; k->dst = (u8)dst;
    if (r->opt >> 8 || memcmp(r->zero, (u8[7]){ 0 }, 7)) return DS_E(X_RESERVED);
    if (src != q->d.type) return DS_E(X_SOURCE);
    if (dst > D_TILES) return E_ARG;
    if (r->fmt>FMT_GDEFLATE && r->fmt<FMT_CUSTOM) return DS_E(X_DECOMP);
    u64 size = src ? r->s.m.size : r->s.f.size;
    if (!src) { DFile *f = k->file; if (!f) return DS_E(X_HANDLE); if (f->closed || f->fd < 0) return DS_E(X_NOTOPEN); if (r->s.f.off > f->size || size > f->size - r->s.f.off) return DS_E(X_EOF); } else if (!r->s.m.p && size) return E_PTR;
    if (dst == D_MEMORY) { k->bytes = r->d.m.size; if (!r->d.m.p && k->bytes) return DS_E(X_ACCESS); }
    else {
        k->obj = r->d.b.res; if (!k->obj || !q->gpu) return E_ARG;
        ResDesc d; V(k->obj, 10, (u64)&d);
        if (dst == D_BUFFER) { k->bytes = r->d.b.size; if (d.dim != 1 || r->d.b.off > d.w || k->bytes > d.w - r->d.b.off) return E_ARG; }
        else if (dst == D_TILES) k->bytes = r->d.t.n * 65536ull;
        else {
            if (d.dim == 1) return E_ARG;
            u32 first = r->d.a.first, n = 1; if (dst == D_MULTI) { u32 all = d.mips * (d.dim == 4 ? 1u : d.layers); if (first >= all) return E_ARG; n = all - first; }
            if (n > 1 << 16 || !(k->lay = calloc(n, sizeof *k->lay))) return E_MEM;
            u64 total = 0;
            if (dst == D_REGION) { Box *b = &r->d.r.box; if (b->r <= b->l || b->b <= b->t || b->k <= b->f) return E_ARG; ResDesc e = d; e.w = b->r - b->l; e.h = b->b - b->t; e.layers = d.dim == 4 ? (u16)(b->k - b->f) : 1; e.mips = 1; e.flags = 0; e.layout = 0; e.samples = 1; e.align = 0; V(q->gpu->device, 38, (u64)&e, 0, 1, 0, (u64)k->lay, 0, 0, (u64)&total); }
            else V(q->gpu->device, 38, (u64)&d, first, n, 0, (u64)k->lay, 0, 0, (u64)&total);
            if (!total || total == ~0ull) return E_ARG;
            k->nlay = n; k->bytes = total; if (!r->fmt && size > total && size <= UP(total, 256)) size = total; // có nơi tính cả phần đệm của hàng cuối
        }
    }
    if (r->fmt ? r->full != k->bytes : size != k->bytes) return DS_E(X_DSTSIZE);
    if (k->bytes > fac.staging && dst != D_MEMORY) return DS_E(X_SMALL);
    return OK;
}
static u8 *direct_at(Cmd *k) { // buffer đích mà CPU ghi được: khối upload, readback của chương trình, hay bộ nhớ chung
    if (k->dst != D_BUFFER || !opt_on(OPT_MEM_TOGPU)) return NULL;
    u64 size = 0; u8 *p = d3d12_direct ? d3d12_direct((void *)k->obj, &size) : NULL; if (p && k->r.d.b.off + k->bytes <= size) return p + k->r.d.b.off;
    p = NULL; return bad(V(k->obj, 8, 0, 0, (u64)&p)) || !p ? NULL : p + k->r.d.b.off;
}

// ======== luồng điều phối ========
static Batch *batch_make(Queue *q, bool *stuck) { // gọi khi đang giữ mu; nhả ra lúc gọi Direct3D
    Gpu *g = q->gpu; Batch *b = calloc(1, sizeof *b); if (!b) return NULL;
    b->q = q; b->last = &b->first; b->rec = -1; atomic_init(&b->left, 1); u64 used = 0, limit = MAX((u64)fac.staging / 4, 2u << 20);
    while (q->sub && b->n < 512) {
        Cmd *k = q->sub;
        if (k->kind == C_REQUEST && !k->dead && !k->b) { // lần đầu thấy: kiểm tham số
            k->b = b; UNLOCK(); u32 hr = cmd_check(q, k); if (!hr) k->to = k->dst == D_MEMORY ? (u8 *)k->r.d.m.p : direct_at(k); LOCK(); k->direct = k->to != NULL; if (hr) atomic_store(&k->hr, hr);
        }
        if (k->kind == C_REQUEST && !k->dead && !k->hr && !k->direct) {
            u64 at = UP(used, k->dst == D_BUFFER ? 16 : k->dst == D_TILES ? 65536 : 512), end = at + k->bytes;
            if (at && (end > limit || (g->cap && end > g->cap))) break; // lô này đủ rồi
            k->at = at; used = end;
        }
        if (!(q->sub = k->next)) q->sub_end = &q->sub;
        k->next = NULL; k->b = b; *b->last = k; b->last = &k->next; b->n++; q->used--;
    }
    if (used) {
        UNLOCK(); u64 base = 0; bool ok = gpu_open(g); int s = -1; if (ok) { if (used <= g->cap) s = staging_take(g, used, &base); else if (staging_grow(g, used)) s = staging_take(g, used, &base); else ok = g->nlive > 0; } LOCK();
        if (s < 0 && ok) { // chưa có chỗ: trả lệnh về đầu hàng, chờ lô trước xong
            if (!(*b->last = q->sub)) q->sub_end = b->last;
            q->sub = b->first; q->used += (u32)b->n; free(b); *stuck = true; return NULL;
        }
        if (!ok) { for (Cmd *k = b->first; k; k = k->next) if (k->kind == C_REQUEST && !k->direct) cmd_err(k, E_MEM); }
        else { b->live = true; b->base = base; for (Cmd *k = b->first; k; k = k->next) if (k->kind == C_REQUEST && !k->dead && !k->hr && !k->direct) { k->at += base; k->to = g->map + k->at; b->copies = true; } }
    }
    pthread_cond_broadcast(&room);
    if (!b->n) { free(b); return NULL; }
    *q->last = b; q->last = &b->next; return b;
}
static void batch_start(Batch *b) {
    Cmd *v[512]; int n = 0;
    for (Cmd *k = b->first; k; k = k->next) {
        if (k->kind != C_REQUEST || k->dead || k->hr) continue;
        bool mem = k->r.opt & 1; u64 size = mem ? k->r.s.m.size : k->r.s.f.size;
        if (opt_on(OPT_MEM_TOGPU) && k->dst != D_MEMORY) opt_count(OPT_MEM_TOGPU, k->direct ? 2 * k->bytes : k->bytes);
        if (k->r.fmt) { // chương trình tự giải nén. Nguồn trong bộ nhớ đưa thẳng, khỏi chép
            atomic_fetch_add(&b->left, 1); if (mem) { custom_add(k); continue; }
            if (!(k->packed = malloc(size + 1))) { cmd_err(k, E_MEM); batch_step(b); continue; } if (!size) { k->taken = true; custom_add(k); continue; }
        } else if (!size) continue;
        if (!mem) { v[n++] = k; continue; }
        const u8 *s = (const u8 *)k->r.s.m.p; if (size <= 256 << 10) { memcpy(k->to, s, size); continue; }
        for (u64 at = 0; at < size; at += CHUNK) { Job *j = malloc(sizeof *j); u64 m = MIN(size - at, (u64)CHUNK); if (!j) { memcpy(k->to + at, s + at, m); continue; } j->b = b; j->fd = -1; j->off = 0; j->src = s + at; j->n = 1; j->v[0] = (struct iovec){ k->to + at, m }; j->who[0] = k; job_put(j); }
    }
    read_all(b, v, n); batch_step(b); // lượt của chính lô
}
static bool batch_submit(Batch *b, bool cpu_signals) { // dữ liệu đã tới staging: ghi lỗi trước, rồi mới tới lệnh chép và hàng rào
    Queue *q = b->q; Gpu *g = q->gpu; bool copies = false; for (Cmd *k = b->first; k; k = k->next) copies |= k->kind == C_REQUEST && !k->dead && !k->hr && !k->direct && k->bytes;
    if (copies) {
        if ((b->rec = rec_take(g)) < 0) { bool wait = false; for (int i = 0; i < COUNT(g->rec); i++) wait |= g->rec[i].busy; if (wait) return false; for (Cmd *k = b->first; k; k = k->next) if (!k->direct) cmd_err(k, E_FAIL_); copies = false; }
        else { u64 list = g->rec[b->rec].list; for (Cmd *k = b->first; k; k = k->next) if (k->kind == C_REQUEST && !k->dead && !k->hr && !k->direct && k->bytes) record(g, list, k);
            if (bad(V0(list, 9))) { for (Cmd *k = b->first; k; k = k->next) if (!k->direct) cmd_err(k, E_FAIL_); copies = false; } else V(g->queue, 10, 1, (u64)&list); }
    }
    LOCK(); for (Cmd *k = b->first; k; k = k->next) if (k->kind == C_REQUEST && !k->dead && k->hr) fail(q, k, k->hr);
    for (Cmd *k = b->first; k; k = k->next) if (k->kind == C_REQUEST) { file_unhold(k->file); k->file = NULL; } // đọc xong: thả tệp trước khi báo hàng rào, vì chương trình có thể ghi đè tệp ngay sau đó
    UNLOCK();
    bool late = cpu_signals; for (Cmd *k = b->first; k; k = k->next) { if (k->kind == C_STATUS || k->kind == C_EVENT) late = true; if (k->kind == C_SIGNAL && !late && copies) { V(g->queue, 14, k->obj, k->value); k->dead = true; } } // sau một ô trạng thái thì hàng rào phải chờ ô đó được ghi
    b->copies = copies; b->state = B_GPU; b->value = 0; if (copies) { b->value = ++g->value; V(g->queue, 14, g->fence, b->value); V(g->fence, 9, b->value, wake); }
    if (b->live && !copies) { staging_give(g, b->base); b->live = false; }
    return true;
}
static void batch_end(Batch *b) {
    Queue *q = b->q; Gpu *g = q->gpu; if (b->rec >= 0) g->rec[b->rec].busy = false; if (b->live) staging_give(g, b->base);
    for (Cmd *k = b->first; k; k = k->next) { // đúng thứ tự chương trình đã xếp
        if (k->kind == C_REQUEST) { if (!k->dead && k->hr && !q->agg) q->agg = k->hr; }
        else if (k->kind == C_STATUS) { if (k->st && k->index < k->st->n) atomic_store_explicit(&k->st->hr[k->index], q->agg, memory_order_release); q->agg = 0; }
        else if (k->kind == C_EVENT) signal_handle(k->obj);
        else if (!k->dead) V(k->obj, 10, k->value);
        if (k->kind == C_SIGNAL) drop(k->obj); else if (k->kind == C_REQUEST && k->dst != D_MEMORY && k->r.d.b.res) drop(k->r.d.b.res);
    }
    LOCK(); for (Cmd *k = b->first, *n; k; k = n) { n = k->next; cmd_free(k); } if (!(q->first = b->next)) q->last = &q->first; UNLOCK(); free(b);
}
static void queue_kill(Queue *q) { for (Queue **p = &queues; *p; p = &(*p)->next) if (*p == q) { *p = q->next; break; } if (q->event) handle_close(q->event); if (q->gpu) q->gpu->users--; free(q); }
static void pump_main(void *p UNUSED) {
    for (;;) {
        bool moved = false, busy = false; LOCK();
        for (int prio = 2; prio >= -1; prio--) for (Queue *q = queues, *nq; q; q = nq) {
            nq = q->next; if (q->d.prio != prio) continue;
            for (;;) { // dựng lô mới khi còn chỗ
                int n = 0; for (Batch *b = q->first; b; b = b->next) n++;
                if (!q->sub || n >= 6) break;
                bool stuck = false; Batch *b = batch_make(q, &stuck); if (!b) break;
                UNLOCK(); batch_start(b); LOCK(); moved = true;
            }
            bool order = true, status = false; Batch *b = q->first; UNLOCK();
            for (Batch *n; b; b = n) {
                if (b->state == B_READ && order && !atomic_load_explicit(&b->left, memory_order_acquire)) moved |= batch_submit(b, status);
                status |= b->state == B_GPU && !b->copies; for (Cmd *k = b->first; k; k = k->next) status |= k->kind == C_STATUS || k->kind == C_EVENT; // còn việc phải làm từ CPU: hàng rào sau nó cũng phải do CPU báo, kẻo đi lùi
                bool done = b->state == B_GPU && (!b->copies || V0(q->gpu->fence, 8) >= b->value); if (b->state == B_READ) order = false;
                n = b->next; if (done && b == q->first) { batch_end(b); moved = true; }
            }
            LOCK(); busy |= q->first || q->sub; nq = q->next; if (!q->ref && !q->first && !q->sub) { for (Cmd *k = q->wait, *n; k; k = n) { n = k->next; cmd_free(k); } queue_kill(q); }
        }
        bool any = false; for (Gpu *g = gpus; g; g = g->next) any |= g->staging != 0 || !g->users; UNLOCK();
        if (moved) continue;
        if (kcall("WaitForSingleObject", 2, wake, (u64)(busy ? 1000 : any ? 3000 : 0xffffffffu)) == 258 && !busy) { // rảnh lâu: trả khối staging cho máy, và thôi giữ thiết bị khi không còn hàng đợi nào
            Gpu *gone = NULL; LOCK(); for (Gpu **g = &gpus, *n; (n = *g);) if (!n->users && !n->nlive) { *g = n->next; n->next = gone; gone = n; } else g = &n->next; UNLOCK();
            for (Gpu *g = gpus; g; g = g->next) if (!g->nlive) staging_free(g);
            for (Gpu *g = gone, *n; g; g = n) { n = g->next; staging_free(g); for (int i = 0; i < COUNT(g->rec); i++) { drop(g->rec[i].list); drop(g->rec[i].alloc); } drop(g->fence); drop(g->queue); drop(g->device); free(g); }
        }
    }
}
static bool pump_open(void) {
    LOCK(); if (!wake) { wake = kcall("CreateEventW", 4, 0ull, 0ull, 0ull, 0ull); custom_event = kcall("CreateEventW", 4, 0ull, 1ull, 0ull, 0ull); } if (!running) running = thread_start_host(pump_main, NULL); bool ok = running; UNLOCK(); return ok;
}

// ======== IDStorageFile ========
static u32 give(u64 *vt, _Atomic u32 *ref, const Guid *id, const Guid *const *ok, int n, void **out) { if (!out) return E_PTR; *out = NULL; if (!id) return E_ARG; for (int i = 0; i < n; i++) if (guid_eq(id, ok[i])) { atomic_fetch_add(ref, 1); *out = vt; return OK; } return E_NOIFACE; }
#define FL P(DFile, 0)
static const Guid *const i_file[] = { &IID_Unk, &IID_File }, *const i_stat[] = { &IID_Unk, &IID_Status }, *const i_queue[] = { &IID_Unk, &IID_Queue, &IID_Queue1, &IID_Queue2 }, *const i_fac[] = { &IID_Unk, &IID_Factory }, *const i_cus[] = { &IID_Custom, &IID_Custom1 };
F(file_qi) { return give(&FL->vt, &FL->ref, P(Guid, 1), i_file, 2, P(void *, 2)); }
F(file_add) { return atomic_fetch_add(&FL->ref, 1) + 1; }
F(file_rel) { DFile *f = FL; LOCK(); u32 n = atomic_fetch_sub(&f->ref, 1) - 1; if (!n) { f->hold++; file_unhold(f); } UNLOCK(); return n; }
F(file_Close) { DFile *f = FL; LOCK(); f->closed = true; if (!f->hold && f->h) { handle_close(f->h); f->h = 0; f->fd = -1; } UNLOCK(); return 0; }
F(file_Info) { DFile *f = FL; if (!P(void, 1)) return E_PTR; if (f->closed || !f->h) return DS_E(X_NOTOPEN); return kcall("GetFileInformationByHandle", 2, f->h, arg(c, 1)) ? OK : 0x80070000u | get_err(c); }

// ======== IDStorageStatusArray ========
#define ST P(Stat, 0)
F(st_qi) { return give(&ST->vt, &ST->ref, P(Guid, 1), i_stat, 2, P(void *, 2)); }
F(st_add) { return atomic_fetch_add(&ST->ref, 1) + 1; }
F(st_rel) { Stat *s = ST; LOCK(); u32 n = atomic_fetch_sub(&s->ref, 1) - 1; if (!n) { s->hold++; stat_unhold(s); } UNLOCK(); return n; }
F(st_IsComplete) { return U32(1) < ST->n && atomic_load_explicit(&ST->hr[U32(1)], memory_order_acquire) != E_PENDING_; }
F(st_GetHResult) { return U32(1) < ST->n ? atomic_load_explicit(&ST->hr[U32(1)], memory_order_acquire) : DS_E(X_INDEX); }

// ======== IDStorageQueue2 ========
#define QU P(Queue, 0)
F(q_qi) { return give(&QU->vt, &QU->ref, P(Guid, 1), i_queue, 4, P(void *, 2)); }
F(q_add) { return atomic_fetch_add(&QU->ref, 1) + 1; }
F(q_rel) { Queue *q = QU; LOCK(); u32 n = atomic_fetch_sub(&q->ref, 1) - 1; UNLOCK(); if (!n) poke(); return n; }
static void submit(Queue *q) { if (q->wait) { *q->sub_end = q->wait; q->sub_end = q->wait_end; q->wait = NULL; q->wait_end = &q->wait; q->nwait = 0; } } // đang giữ mu
static void enqueue(Queue *q, Cmd *k) {
    LOCK();
    if (q->closed) { fail(q, k, DS_E(X_CLOSED)); cmd_free(k); UNLOCK(); return; }
    if (k->file) k->file->hold++;
    if (k->st) k->st->hold++;
    while (q->used >= q->d.cap) { submit(q); UNLOCK(); poke(); LOCK(); if (q->used >= q->d.cap) pthread_cond_wait(&room, &mu); }
    *q->wait_end = k; q->wait_end = &k->next; q->used++; q->nwait++;
    bool half = q->nwait >= q->d.cap / 2u; if (half) submit(q);
    UNLOCK(); if (half) poke();
}
F(q_EnqueueRequest) {
    Queue *q = QU; const Req *r = P(Req, 1); if (!r) return 0; Cmd *k = calloc(1, sizeof *k); if (!k) return 0; k->kind = C_REQUEST; k->r = *r; u32 dst = r->opt >> 1 & 127; k->dst = (u8)MIN(dst, 5u);
    if (!(r->opt & 1) && q->d.type == 0) k->file = (DFile *)r->s.f.file;
    if (dst == D_MEMORY) k->dst = D_MEMORY; else if (dst > D_TILES || !q->d.device || q->closed) k->r.d.b.res = 0;
    if (k->dst != D_MEMORY) hold(k->r.d.b.res);
    if (q->closed) { DFile *f = k->file; if (f) { LOCK(); f->hold++; UNLOCK(); } }
    enqueue(q, k); return 0;
}
F(q_EnqueueStatus) {
    Queue *q = QU; Stat *s = P(Stat, 1); Cmd *k = calloc(1, sizeof *k); if (!k) return 0; k->kind = C_STATUS; k->index = U32(2);
    if (!s || k->index >= s->n) { LOCK(); fail(q, k, DS_E(s ? X_INDEX : X_STATUS)); UNLOCK(); free(k); return 0; }
    atomic_store(&s->hr[k->index], E_PENDING_); k->st = s; if (q->closed) { LOCK(); s->hold++; UNLOCK(); } enqueue(q, k); return 0;
}
F(q_EnqueueSignal) { Queue *q = QU; Cmd *k = calloc(1, sizeof *k); if (!k) return 0; k->kind = C_SIGNAL; k->obj = arg(c, 1); k->value = arg(c, 2); if (!k->obj) { LOCK(); fail(q, k, DS_E(X_FENCE)); UNLOCK(); free(k); return 0; } if (!q->closed) hold(k->obj); enqueue(q, k); return 0; }
F(q_EnqueueSetEvent) { Queue *q = QU; Cmd *k = calloc(1, sizeof *k); if (!k) return 0; k->kind = C_EVENT; k->obj = arg(c, 1); enqueue(q, k); return 0; }
F(q_Submit) { LOCK(); submit(QU); UNLOCK(); poke(); return 0; }
F(q_Cancel) { Queue *q = QU; u64 m = arg(c, 1), v = arg(c, 2); LOCK(); for (int i = 0; i < 2; i++) for (Cmd *k = i ? q->sub : q->wait; k; k = k->next) if (k->kind == C_REQUEST && (k->r.tag & m) == v) k->dead = true; UNLOCK(); return 0; }
F(q_Close) { LOCK(); submit(QU); QU->closed = true; UNLOCK(); poke(); return 0; }
F(q_GetErrorEvent) { return QU->event; }
F(q_RetrieveErrorRecord) { Queue *q = QU; ErrRec *o = P(ErrRec, 1); if (!o) return 0; LOCK(); if (q->err.count) *o = q->err; else memset(o, 0, sizeof *o), o->kind = ~0u; memset(&q->err, 0, sizeof q->err); if (q->event) kcall("ResetEvent", 1, q->event); UNLOCK(); return 0; }
F(q_Query) { Queue *q = QU; struct { QDesc d; u16 empty, left; } *o = P(void, 1); if (!o) return 0; LOCK(); o->d = q->d; o->empty = (u16)(q->d.cap - q->used); u32 half = q->d.cap / 2u; o->left = (u16)(half - MIN(q->nwait, half)); UNLOCK(); return 0; }
F(q_Support) { return U32(1)==FMT_GDEFLATE && fac.conf[1]>=0?4:0; }
static const ApiFn v_queue[] = { f_q_qi, f_q_add, f_q_rel, f_q_EnqueueRequest, f_q_EnqueueStatus, f_q_EnqueueSignal, f_q_Submit, f_q_Cancel, f_q_Close, f_q_GetErrorEvent, f_q_RetrieveErrorRecord, f_q_Query, f_q_EnqueueSetEvent, f_q_Support };
static const ApiFn v_file[] = { f_file_qi, f_file_add, f_file_rel, f_file_Close, f_file_Info }, v_stat[] = { f_st_qi, f_st_add, f_st_rel, f_st_IsComplete, f_st_GetHResult };

// ======== IDStorageCustomDecompressionQueue1 ========
typedef struct { u64 id; u8 fmt, zero[3]; u32 flags; u64 size; const void *src; u64 full; void *dst; } CusReq;
_Static_assert(sizeof(CusReq) == 48, "DSTORAGE_CUSTOM_DECOMPRESSION_REQUEST");
F(fac_qi);
F(fac_add) { return atomic_fetch_add(&fac.ref, 1) + 1; }
F(fac_rel) { u32 n = atomic_load(&fac.ref); while (n && !atomic_compare_exchange_weak(&fac.ref, &n, n - 1)) { } return n ? n - 1 : 0; }
F(cus_GetEvent) { pump_open(); return custom_event; }
static u32 cus_get(u32 flags, u32 most, CusReq *o, u32 *got) {
    if (!o || !got) return E_PTR;
    if (!flags) flags = 3;
    u32 n = 0; bool rest = false; LOCK();
    for (int i = 0; i < ncustom; i++) { Cmd *k = custom[i]; if (k->value) continue; if (!(flags & (k->r.fmt >= FMT_CUSTOM ? 2u : 1u))) continue; if (n == most) { rest = true; break; }
        bool mem = k->r.opt & 1; k->value = 1; o[n++] = (CusReq){ .id = k->id, .fmt = k->r.fmt, .flags = k->dst != D_MEMORY, .size = mem ? k->r.s.m.size : k->r.s.f.size, .src = mem ? (void *)k->r.s.m.p : k->packed, .full = k->bytes, .dst = k->to }; } // value: đã giao
    if (!rest) kcall("ResetEvent", 1, custom_event);
    UNLOCK(); *got = n; return OK;
}
F(cus_GetRequests) { return cus_get(2, U32(1), P(CusReq, 2), P(u32, 3)); }
F(cus_GetRequests1) { return cus_get(U32(1), U32(2), P(CusReq, 3), P(u32, 4)); }
F(cus_SetResults) {
    struct { u64 id; u32 hr; } *r = P(void, 2); u32 n = U32(1); if (n && !r) return E_PTR; u32 e = OK;
    for (u32 i = 0; i < n; i++) { Cmd *k = NULL; LOCK(); for (int j = 0; j < ncustom; j++) if (custom[j]->id == r[i].id && custom[j]->value) { k = custom[j]; custom[j] = custom[--ncustom]; break; } UNLOCK(); if (!k) { e = E_ARG; continue; } free(k->packed); k->packed = NULL; if (bad(r[i].hr)) cmd_err(k, r[i].hr); batch_step(k->b); }
    return e;
}
static const ApiFn v_cus[] = { f_fac_qi, f_fac_add, f_fac_rel, f_cus_GetEvent, f_cus_GetRequests, f_cus_SetResults, f_cus_GetRequests1 };

// ======== IDStorageFactory ========
F(fac_OpenFile) {
    void **out = P(void *, 3); if (!out) return E_PTR; *out = NULL; if (!P(u16, 1)) return E_ARG;
    u64 h = kcall("CreateFileW", 7, arg(c, 1), 0x80000000ull, 1ull, 0ull, 3ull, 0x80ull, 0ull); if (!h || h == ~0ull) return 0x80070000u | get_err(c);
    int fd = handle_fd(h); struct stat s; if (fd < 0 || fstat(fd, &s) || !S_ISREG(s.st_mode)) { handle_close(h); return DS_E(0xa); }
    DFile *f = calloc(1, sizeof *f); if (!f) { handle_close(h); return E_MEM; }
    f->vt = com_vtable("IDStorageFile", v_file, COUNT(v_file)); f->h = h; f->fd = fd; f->size = (u64)s.st_size; size_t n = MIN(wlen(P(u16, 1)), 259ul); memcpy(f->path, P(u16, 1), n * 2);
    u32 e = give(&f->vt, &f->ref, P(Guid, 2), i_file, 2, out); if (e) { handle_close(h); free(f); } return e;
}
F(fac_CreateQueue) {
    const QDesc *d = P(QDesc, 1); void **out = P(void *, 3); if (!out) return E_PTR; *out = NULL; if (!d) return E_ARG;
    if (d->cap < 0x80 || d->cap > 0x2000) return DS_E(X_CAPACITY);
    if (d->prio < -1 || d->prio > 2) return DS_E(X_PRIORITY);
    if (d->type > 1) return E_ARG;
    if (d->type == 1 && d->prio != 2) return DS_E(X_MEMPRIO);
    if (!pump_open()) return E_MEM;
    Queue *q = calloc(1, sizeof *q); if (!q) return E_MEM; q->vt = com_vtable("IDStorageQueue", v_queue, COUNT(v_queue)); q->d = *d; copy_name(q->name, d->name); q->d.name = d->name ? q->name : NULL; q->wait_end = &q->wait; q->sub_end = &q->sub; q->last = &q->first; q->event = kcall("CreateEventW", 4, 0ull, 1ull, 0ull, 0ull);
    u32 e = give(&q->vt, &q->ref, P(Guid, 2), i_queue, 4, out); if (e) { handle_close(q->event); free(q); return e; }
    LOCK();
    if (d->device) { Gpu *g = gpus; while (g && g->device != d->device) g = g->next; if (!g && (g = calloc(1, sizeof *g))) { g->device = d->device; UNLOCK(); hold(g->device); LOCK(); g->next = gpus; gpus = g; } if (g) g->users++; q->gpu = g; }
    q->next = queues; queues = q; UNLOCK(); return OK;
}
F(fac_CreateStatusArray) {
    u32 n = U32(1); void **out = P(void *, 4); if (!out) return E_PTR; *out = NULL; if (!n || n > 1u << 24) return E_ARG;
    Stat *s = calloc(1, sizeof *s + n * 4ul); if (!s) return E_MEM; s->vt = com_vtable("IDStorageStatusArray", v_stat, COUNT(v_stat)); s->n = n; copy_name(s->name, P(char, 2)); for (u32 i = 0; i < n; i++) atomic_init(&s->hr[i], E_PENDING_);
    u32 e = give(&s->vt, &s->ref, P(Guid, 3), i_stat, 2, out); if (e) free(s); return e;
}
F(fac_SetDebugFlags) { return 0; }
F(fac_SetStagingBufferSize) { u32 n = U32(1); if (n > 1u << 30) return DS_E(0x20); fac.staging = n; return OK; }
static const ApiFn v_fac[] = { f_fac_qi, f_fac_add, f_fac_rel, f_fac_CreateQueue, f_fac_OpenFile, f_fac_CreateStatusArray, f_fac_SetDebugFlags, f_fac_SetStagingBufferSize };
static u64 fac_vt[2]; // hai giao diện của cùng một đối tượng
F(fac_qi) {
    fac_vt[0] = com_vtable("IDStorageFactory", v_fac, COUNT(v_fac)); fac_vt[1] = com_vtable("IDStorageCustomDecompressionQueue", v_cus, COUNT(v_cus));
    void **out = P(void *, 2); u32 e = give(&fac_vt[0], &fac.ref, P(Guid, 1), i_fac, 2, out); return e == E_NOIFACE ? give(&fac_vt[1], &fac.ref, P(Guid, 1), i_cus, 2, out) : e;
}

// ======== hàm xuất ========
F(DStorageGetFactory) { fac_vt[0] = com_vtable("IDStorageFactory", v_fac, COUNT(v_fac)); opt_unit(OPT_MEM_TOGPU, "byte khỏi chép"); return give(&fac_vt[0], &fac.ref, P(Guid, 0), i_fac, 2, P(void *, 1)); }
static u32 configure(const i32 *v, int n) { if (!v) return E_ARG; if (n > 7 && v[7] && !v[3]) return DS_E(0x36); if (fac.ref || queues) return DS_E(X_RUNNING); memset(fac.conf, 0, sizeof fac.conf); memcpy(fac.conf, v, (size_t)n * 4); return OK; }
F(DStorageSetConfiguration) { return configure(P(i32, 0), 7); }
F(DStorageSetConfiguration1) { return configure(P(i32, 0), 8); }
static const Guid IID_Codec={0x84ef5121,0x9b43,0x4d03,{0xb5,0xc1,0xcc,0x34,0x60,0x6b,0x26,0x2d}};
static const Guid *const codec_ids[]={&IID_Unk,&IID_Codec};
typedef struct { u64 vt; _Atomic u32 ref; } Codec;
F(codec_qi) { Codec *d=P(Codec,0); return give(&d->vt,&d->ref,P(Guid,1),codec_ids,2,P(void *,2)); }
F(codec_add) { return ++P(Codec,0)->ref; }
F(codec_rel) { Codec *d=P(Codec,0); u32 n=--d->ref; if (!n) free(d); return n; }
F(codec_pack) { log_api("DirectStorage: chưa nén GDeflate"); return E_NOTIMPL_; }
F(codec_bound) { log_api("DirectStorage: chưa hỗ trợ CompressBufferBound"); return 0; }
F(codec_unpack) {
    const u8 *p=P(u8,1); size_t *written=P(size_t,5);
    if (written) *written=0;
    if (!p || !P(void,3)) return E_PTR;
    if (arg(c,2)<12 || arg(c,2)>UINT32_MAX) return E_ARG;
    u32 count=gd_word(p)>>16, tail=gd_word(p+4)>>2;
    if (!count || tail>=65536) return DS_E(X_DECOMP);
    Cmd k={.to=P(u8,3),.bytes=(count-1)*65536ull+(tail?tail:65536)};
    if (k.bytes>arg(c,4)) return DS_E(X_DSTSIZE);
    k.r.opt=1; k.r.s.m.p=arg(c,1); k.r.s.m.size=U32(2);
    u32 hr=gd_submit(&k); if (!hr && written) *written=k.bytes; return hr;
}
F(DStorageCreateCompressionCodec) {
    static const ApiFn vt[]={f_codec_qi,f_codec_add,f_codec_rel,f_codec_pack,f_codec_unpack,f_codec_bound};
    void **out=P(void *,3); if (!out) return E_PTR; *out=NULL;
    if (U32(0)!=FMT_GDEFLATE) return E_ARG;
    Codec *d=calloc(1,sizeof *d); if (!d) return E_MEM;
    d->vt=com_vtable("IDStorageCompressionCodec",vt,COUNT(vt));
    u32 hr=give(&d->vt,&d->ref,P(Guid,2),codec_ids,2,out); if (hr) free(d); return hr;
}

#define E(n) { "dstorage", #n, f_##n, NULL }
const Api api_dstorage[] = { E(DStorageGetFactory), E(DStorageSetConfiguration), E(DStorageSetConfiguration1), E(DStorageCreateCompressionCodec), { 0 } };
