// Chụp sổ dưới khóa ngắn. Sắp xếp, hợp vùng alias và in sau khi thả khóa.
typedef struct {
    u32 serial;
    i64 last_table;
    uintptr_t heap;
    u64 off, req, payload, allocated;
    u32 type, fmt, w, h, layers, mips, samples, dim, rt, mode, touch;
} RamRow;
typedef struct RamItem {
    struct RamItem *next, **link;
    struct RamItem *bucket;
    RamRow row;
    _Atomic u32 touch;
    _Atomic u64 allocated;
} RamItem;
static pthread_mutex_t detail_mu = PTHREAD_MUTEX_INITIALIZER;
static RamItem *details;
static size_t detail_count;
static RamItem *images[4096];
// Descriptor có thể sống lâu hơn ảnh. Tra số hiệu, không đọc qua con trỏ Res cũ.
static void detail_table(DHeap *h, u32 ix, const RootDesc *root, const RsParam *param) {
    i64 now = now_ns();
    LOCK(detail_mu);
    for (u32 k = 0; k < param->nr; k++) {
        const RsRange *g = root->r + param->r0 + k;
        u64 start = (u64)ix + g->off, end = MIN(start + g->n, h->d.n);
        if (g->type > 1) continue;
        for (u64 j = start; j < end; j++) {
            u32 id = atomic_load_explicit(&h->image_ids[j], memory_order_relaxed);
            if (!id) continue;
            for (RamItem *a = images[id % 4096]; a; a = a->bucket)
                if (a->row.serial == id) { a->row.last_table = now; break; }
        }
    }
    UNLOCK(detail_mu);
}
static RamItem *detail_add(RamRow row) {
    RamItem *p = calloc(1, sizeof *p);
    if (!p) return NULL;
    p->row = row;
    LOCK(detail_mu);
    if (row.serial) {
        p->row.last_table = now_ns();
        p->bucket = images[row.serial % 4096];
        images[row.serial % 4096] = p;
    }
    p->link = &details;
    p->next = details;
    if (details) details->link = &p->next;
    details = p;
    detail_count++;
    UNLOCK(detail_mu);
    return p;
}
static void detail_drop(RamItem *p) {
    if (!p) return;
    LOCK(detail_mu);
    if (p->row.serial) {
        RamItem **q = &images[p->row.serial % 4096];
        while (*q != p) q = &(*q)->bucket;
        *q = p->bucket;
    }
    *p->link = p->next;
    if (p->next) p->next->link = p->link;
    detail_count--;
    UNLOCK(detail_mu);
    free(p);
}
static void detail_heap(MemHeap *h) {
    if (atomic_load(&ram_stats))
        h->detail = detail_add((RamRow){.heap=(uintptr_t)h, .type=h->d.p.type, .req=h->need.size});
}
static void detail_res(Res *r, u64 req) {
    if (!atomic_load(&ram_stats)) return;
    ResDesc d = r->d;
    RamRow a = {.heap=(uintptr_t)r->heap, .off=r->heap_off, .req=req, .type=r->hp.type,
        .dim=d.dim, .mode=r->heap ? 1 : r->tiles ? 2 : 0};
    if (r->buf) {
        a.payload = d.w;
        a.w = d.w <= 65536 ? 0 : d.w <= 1048576 ? 1 : d.w <= 16777216 ? 2 : 3;
    } else {
        if (opt_on(OPT_MEM_STALE)) a.serial = r->serial;
        a.fmt=d.fmt; a.w=(u32)d.w; a.h=d.h; a.layers=d.layers;
        a.mips=d.mips; a.samples=d.samples; a.rt=d.flags & 3;
        if (!r->o.dev->d->bc && bc_is(r->fmt)) a.payload=bc_payload(r->img);
        if (!a.payload) for (u32 m=0; m<d.mips; m++) {
            u32 z = d.dim == 4 ? MAX(1u, (u32)d.layers >> m) : d.layers;
            a.payload += dx_slice_size(r->f, MAX(1u,a.w>>m), MAX(1u,a.h>>m))*z*d.samples;
        }
    }
    r->detail = detail_add(a);
}
// 1 nhận dữ liệu, 2 làm nguồn hoặc đích vẽ, 4 có view shader (chưa chắc shader đã đọc).
static void detail_touch(Res *r, u32 bit) {
    if (r && r->detail && !(atomic_load_explicit(&r->detail->touch, memory_order_relaxed) & bit))
        atomic_fetch_or_explicit(&r->detail->touch, bit, memory_order_relaxed);
}
#define RAM_CMP(k) if (a->k != b->k) return a->k < b->k ? -1 : 1
static int heap_order(const void *x, const void *y) {
    const RamRow *a=x, *b=y;
    RAM_CMP(heap);
    if ((a->dim == 0) != (b->dim == 0)) return a->dim ? 1 : -1;
    RAM_CMP(off);
    return 0;
}
static int group_order(const void *x, const void *y) {
    const RamRow *a=x, *b=y;
    RAM_CMP(dim); RAM_CMP(type); RAM_CMP(mode); RAM_CMP(fmt); RAM_CMP(rt);
    RAM_CMP(w); RAM_CMP(h); RAM_CMP(layers); RAM_CMP(mips); RAM_CMP(samples);
    return 0;
}
#undef RAM_CMP
static const char *heap_name(u32 type) {
    return type==1 ? "DEFAULT" : type==2 ? "UPLOAD" : type==3 ? "READBACK" : "CUSTOM";
}
#define RAM_U(x) ((unsigned long long)(x))
void d12_detail(FILE *out) {
    if (pthread_mutex_trylock(&detail_mu)) return;
    size_t n=detail_count;
    RamRow *v = n ? calloc(n, sizeof *v) : NULL;
    size_t k=0;
    if (v) for (RamItem *p=details; p; p=p->next) {
        v[k]=p->row;
        v[k].allocated=atomic_load(&p->allocated);
        v[k++].touch=atomic_load(&p->touch);
    }
    UNLOCK(detail_mu);
    if (!v) return;
    if (opt_on(OPT_MEM_STALE)) {
        i64 now = now_ns();
        for (size_t i=0; i<n; i++) {
            RamRow *a=v+i;
            if (a->serial && now - a->last_table >= 60000000000ll)
                fprintf(out,"RAM D12 cold60 id=%u rt=%u fmt=%u size=%ux%u req=%llu no_table_s=%llu\n",
                    a->serial,a->rt,a->fmt,a->w,a->h,RAM_U(a->req),RAM_U((now-a->last_table)/1000000000));
        }
    }
    qsort(v,n,sizeof *v,heap_order);
    for (size_t i=0; i<n; i++) {
        RamRow *a=v+i;
        if (a->dim) continue;
        u64 used=0, end=0;
        while (i+1<n && v[i+1].heap==a->heap) {
            RamRow *b=&v[++i];
            u64 hi=b->off+b->req;
            if (hi>end) { used+=hi-MAX(end,b->off); end=hi; }
        }
        fprintf(out,"RAM D12 heap=%s capacity=%llu allocated=%llu placed_union=%llu used_pct=%.2f\n",
            heap_name(a->type),RAM_U(a->req),RAM_U(a->allocated),RAM_U(used),100.*used/a->req);
    }
    qsort(v,n,sizeof *v,group_order);
    for (size_t i=0,j; i<n; i=j) {
        RamRow *a=v+i;
        u64 req=0, payload=0, empty=0, unused=0, no_view=0, untouched=0;
        for (j=i; j<n && !group_order(a,v+j); j++) {
            req+=v[j].req; payload+=v[j].payload;
            if (!v[j].touch) untouched+=v[j].req;
            if (!(v[j].touch&1)) empty+=v[j].req;
            if (!(v[j].touch&2)) unused+=v[j].req;
            if (!(v[j].touch&6)) no_view+=v[j].req;
        }
        if (!a->dim) continue;
        const char *mode = a->mode==1 ? "placed" : a->mode==2 ? "reserved" : "committed";
        if (a->dim==1) {
            const char *sizes[]={"<=64KiB","64KiB-1MiB","1-16MiB",">16MiB"};
            fprintf(out,"RAM D12 buffer=%s mode=%s size=%s n=%zu req=%llu payload=%llu\n",
                heap_name(a->type),mode,sizes[a->w],j-i,RAM_U(req),RAM_U(payload));
        } else {
            fprintf(out,"RAM D12 image=%u mode=%s dim=%u size=%ux%ux%u mip=%u samples=%u rt=%u n=%zu req=%llu payload=%llu delta=%lld no_copy=%llu no_read_rt=%llu no_view_or_read_rt=%llu untouched=%llu\n",
                a->fmt,mode,a->dim,a->w,a->h,a->layers,a->mips,a->samples,a->rt,j-i,
                RAM_U(req),RAM_U(payload),(long long)req-(long long)payload,RAM_U(empty),RAM_U(unused),RAM_U(no_view),RAM_U(untouched));
        }
    }
    free(v);
}
#undef RAM_U
