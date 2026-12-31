// Heap của tiến trình: HeapAlloc, LocalAlloc, CoTaskMemAlloc và malloc của CRT đều về đây. Chỉ nt_core.c gộp tệp này (và phép đo).
//
// mem.heap bật: khối tới 16 KB lấy từ phiến 256 KB, chia theo cỡ. Mỗi luồng có ngăn riêng nên cấp và thả không đụng khóa nào;
// luồng này cấp, luồng kia thả thì khối vào ngăn của luồng thả, đầy ngăn mới dồn một mớ về kho chung.
// Heap riêng (HeapCreate) có 16 ngăn khóa nhẹ thay cho ngăn theo luồng, để HeapDestroy trả hết được phiến.
// mem.heap tắt: mỗi khối là một malloc như trước.
//
// mem.tra bật: khối từ 1 MB xin thẳng bằng mmap (malloc của máy giữ khối tới 32 MB trong túi riêng sau khi thả), phiến cắt từ khoang 4 MB.
// Khối vừa thả nằm lại tối đa vài giây trong ngăn "giữ tạm" để vòng cấp rồi thả khỏi tốn lỗi trang, sau đó về máy.
// Luồng ngủ lâu thì luồng nền dồn ngăn của nó về kho; phiến nào mọi khối đều trống thì trả trang.

typedef struct Blk { u32 tag; u16 lock; u8 flags, cls; u64 size; } Blk; // 16 byte ngay trước phần giao cho chương trình
typedef struct Huge { struct Huge *prev, *next; struct Heap *heap; u64 room, maps, pad; Blk b; } Huge; // khối lớn, nối vào heap. maps: số byte đã mmap, 0 là lấy từ malloc
typedef struct Slab { struct Slab *next, *prev; struct Heap *heap; u8 *top; _Atomic u32 cut, busy; u32 idle, turn; bool mapped, dead; u8 pad[14]; } Slab; // top: hết chỗ đã chia, để HeapWalk biết chỗ dừng. cut: số khối đã cắt. busy: còn ngăn đang cắt dở
enum { HEAP_MAGIC = 0x50414548, BLK_SEED = 0x4B4C4256, SLAB = 256 << 10, CLS_N = 52, CLS_MAX = 16384, CLS_BIG = 255, LANES = 16 };
typedef struct Lane { _Atomic u32 busy, nap; u32 naps, seen; u8 *at, *end; Slab *slab; struct Lane *spare, *all; u64 hits; void *head[CLS_N]; u16 n[CLS_N]; } Lane;
typedef struct Heap {
    u32 magic, flags; pthread_mutex_t mu; Huge big; Slab *slabs; struct Heap *next, *prev;
    void *pool[CLS_N]; _Atomic u32 pooled[CLS_N];      // kho chung, giữ mu
    Lane *lane;                                       // heap riêng: LANES ngăn. NULL với heap của tiến trình
    u64 max; _Atomic u64 used;                        // heap cỡ cố định: trần và phần đã cấp. max 0: lớn tùy ý
    _Atomic u32 owner; u32 depth; pthread_mutex_t user; // HeapLock: luồng đang giữ
} Heap;
_Static_assert(sizeof(Blk) == 16 && sizeof(Huge) % 16 == 0 && sizeof(Slab) % 16 == 0, "Blk");
static Heap proc_heap = { .magic = HEAP_MAGIC, .mu = PTHREAD_MUTEX_INITIALIZER, .user = PTHREAD_MUTEX_INITIALIZER };

// Nhãn phụ thuộc địa chỉ: con trỏ lạ, khối đã thả hay khối bị chép đi nơi khác đều lộ ra
static inline u32 blk_tag(const Blk *b) { return BLK_SEED ^ (u32)((u64)b >> 4); }
static inline u32 cls_of(u64 n) { // 16 byte một nấc tới 512, rồi bốn nấc cho mỗi lần gấp đôi
    if (n <= 512) return n ? (u32)((n - 1) >> 4) : 0;
    u32 k = 63 - (u32)__builtin_clzll(n - 1);          // n - 1 nằm trong [2^k, 2^(k+1))
    return 32 + (k - 9) * 4 + (u32)((n - 1) >> (k - 2) & 3);
}
static inline u32 cls_cap(u32 k) { return k < 32 ? (k + 1) * 16 : (5 + (k & 3)) << ((k - 32) / 4 + 7); }
static inline u32 cls_keep(u32 k) { u32 m = 65536 / cls_cap(k); return m > 128 ? 128 : m < 4 ? 4 : m; } // giữ tối đa ngần này trong một ngăn
#define NEXT_FREE(p) (*(void **)(p))

static __thread Lane *my_lane;
static Lane *lane_spare, *lane_all; static pthread_mutex_t lane_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_key_t lane_key; static pthread_once_t lane_once = PTHREAD_ONCE_INIT;
static void lane_leave(void *p) { // luồng đóng: để ngăn lại cho luồng sau, khối trong ngăn vẫn dùng được
    Lane *l = p; opt_count(OPT_MEM_HEAP, l->hits); l->hits = 0; my_lane = NULL;
    l->naps++; atomic_store_explicit(&l->nap, 1, memory_order_release);
    pthread_mutex_lock(&lane_mu); l->spare = lane_spare; lane_spare = l; pthread_mutex_unlock(&lane_mu);
}
// Ngăn của luồng đang ngủ: nap 0 là chủ đang dùng, 1 là chủ ngủ, 2 là luồng nền đang dọn. Chủ chỉ tốn hai lệnh nguyên tử mỗi lượt ngủ
static void lane_take(Lane *l) { for (u32 e = 1; !atomic_compare_exchange_weak_explicit(&l->nap, &e, 0, memory_order_acquire, memory_order_relaxed) && e; e = 1) sched_yield(); }
void heap_park(void) { Lane *l = my_lane; if (l) { l->naps++; atomic_store_explicit(&l->nap, 1, memory_order_release); } }
void heap_unpark(void) { Lane *l = my_lane; if (l) lane_take(l); }
static void lane_init(void) { pthread_key_create(&lane_key, lane_leave); opt_unit(OPT_MEM_HEAP, "lượt cấp không khóa"); }
static Lane *lane_new(void) {
    pthread_once(&lane_once, lane_init);
    pthread_mutex_lock(&lane_mu); Lane *l = lane_spare; if (l) lane_spare = l->spare; pthread_mutex_unlock(&lane_mu);
    if (l) lane_take(l);
    else { if (!(l = calloc(1, sizeof *l))) return NULL; pthread_mutex_lock(&lane_mu); l->all = lane_all; lane_all = l; pthread_mutex_unlock(&lane_mu); }
    pthread_setspecific(lane_key, l);
    return my_lane = l;
}
static inline Lane *lane_in(Heap *h) {
    if (!h->lane) return my_lane ? my_lane : lane_new();
    static _Atomic u32 seq; static __thread u32 mine; if (!mine) mine = 1 + atomic_fetch_add(&seq, 1) % LANES;
    Lane *l = &h->lane[mine - 1];
    u64 start = 0;
    for (u32 spin = 0; atomic_exchange_explicit(&l->busy, 1, memory_order_acquire); spin++) {
        if (!spin && fl_detail()) start = fl_now();
        if (spin > 50) { fl_spin(start); start = 0; sched_yield(); }
    }
    fl_spin(start);
    return l;
}
static inline void lane_out(Heap *h, Lane *l) { if (h->lane) atomic_store_explicit(&l->busy, 0, memory_order_release); }

static Slab *slab_new(void); static void slab_free(Slab *s);
static void *lane_refill(Heap *h, Lane *l, u32 k) { // ngăn hết khối cỡ này: lấy một mớ từ kho chung, không có thì cắt từ phiến
    if (atomic_load_explicit(&h->pooled[k], memory_order_relaxed)) {
        u32 want = cls_keep(k) / 2; void *p = NULL;
        pthread_mutex_lock(&h->mu);
        for (u32 i = 0; i < want && h->pool[k]; i++) {
            void *q = h->pool[k]; h->pool[k] = NEXT_FREE(q); atomic_fetch_sub_explicit(&h->pooled[k], 1, memory_order_relaxed);
            if (!p) p = q; else { NEXT_FREE(q) = l->head[k]; l->head[k] = q; l->n[k]++; }
        }
        pthread_mutex_unlock(&h->mu);
        if (p) return p;
    }
    u64 need = cls_cap(k) + sizeof(Blk);
    if ((u64)(l->end - l->at) < need) {
        Slab *s = slab_new();
        if (!s) return NULL;
        bool mapped = s->mapped; memset(s, 0, sizeof *s); s->mapped = mapped; s->heap = h; s->top = (u8 *)(s + 1); s->busy = 1;
        pthread_mutex_lock(&h->mu); s->next = h->slabs; if (s->next) s->next->prev = s; h->slabs = s; pthread_mutex_unlock(&h->mu);
        if (l->slab) atomic_store_explicit(&l->slab->busy, 0, memory_order_release);
        l->slab = s; l->at = s->top; l->end = (u8 *)s + SLAB;
    }
    Blk *b = (Blk *)l->at; l->at += need;
    *b = (Blk){ 0, 0, 0, (u8)k, 0 };
    atomic_store_explicit(&l->slab->cut, l->slab->cut + 1, memory_order_relaxed);
    __atomic_store_n(&l->slab->top, l->at, __ATOMIC_RELEASE);
    return b + 1;
}
static void lane_spill(Heap *h, Lane *l, u32 k) { // ngăn đầy: dồn một nửa về kho chung
    u32 n = l->n[k] / 2; void *p = l->head[k], *q = p;
    for (u32 i = 1; i < n; i++) q = NEXT_FREE(q);
    l->head[k] = NEXT_FREE(q); l->n[k] = (u16)(l->n[k] - n);
    pthread_mutex_lock(&h->mu); NEXT_FREE(q) = h->pool[k]; h->pool[k] = p; atomic_fetch_add_explicit(&h->pooled[k], n, memory_order_relaxed); pthread_mutex_unlock(&h->mu);
}

// Nơi khối lớn và phiến lấy bộ nhớ của máy. Tiến trình 32 bit phải xin bằng mmap, vì malloc của máy trả địa chỉ trên 4 GB.
#ifndef WOW_ON
#define WOW_ON 0
#endif
// Dưới WOW_MAP thì malloc của vg.h cắt từ khoang chung: mỗi khối một mmap vừa chậm vừa ăn 64 KB địa chỉ.
enum { WOW_MAP = 1 << 17 };
static void *raw_new(u64 n, bool zero) { if (!WOW_ON || n < WOW_MAP) return zero ? calloc(1, n) : malloc(n); void *p = mmap(NULL, n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0); return p == MAP_FAILED ? NULL : p; }
static void raw_free(void *p, u64 n) { if (!WOW_ON || n < WOW_MAP) free(p); else munmap(p, n); }
// Khoang phiến: 4 MB một lần xin, phiến trả lại thì bỏ trang nhưng giữ địa chỉ cho lần sau
static Slab *slab_bin[4096]; static u32 slab_bin_n; static pthread_mutex_t slab_mu = PTHREAD_MUTEX_INITIALIZER;
static Slab *slab_new(void) {
    ram_add(RAM_HEAP, SLAB);
    if (!WOW_ON && opt_on(OPT_MEM_BACK)) {
        Slab *s = NULL;
        pthread_mutex_lock(&slab_mu);
        if (!slab_bin_n) {
            enum { BAY = 4 << 20 };
            u8 *p = mmap(NULL, 2 * BAY, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
            if (p != MAP_FAILED) {
                u8 *q = (u8 *)(((u64)p + BAY - 1) & ~(u64)(BAY - 1));
                if (q > p) munmap(p, (size_t)(q - p));
                if (q < p + BAY) munmap(q + BAY, (size_t)(p + BAY - q));
                ram_huge(q, BAY);
                for (int i = BAY / SLAB; i--;) slab_bin[slab_bin_n++] = (Slab *)(q + i * SLAB);
            }
        }
        if (slab_bin_n) s = slab_bin[--slab_bin_n];
        pthread_mutex_unlock(&slab_mu);
        if (s) { s->mapped = true; return s; }
    }
    if (!WOW_ON) { Slab *s = aligned_alloc(SLAB, SLAB); if (s) s->mapped = false; else ram_add(RAM_HEAP, -SLAB); return s; }
    u8 *p = raw_new(2 * SLAB, false); if (!p) { ram_add(RAM_HEAP, -SLAB); return NULL; }
    u8 *s = (u8 *)(((u64)p + SLAB - 1) & ~(u64)(SLAB - 1)); if (s > p) munmap(p, (size_t)(s - p)); if (s < p + SLAB) munmap(s + SLAB, (size_t)(p + SLAB - s)); return (Slab *)s;
}
static void slab_free(Slab *s) {
    ram_add(RAM_HEAP, -SLAB);
    if (s->mapped) {
        ram_yield(); madvise(s, SLAB, MADV_DONTNEED);
        pthread_mutex_lock(&slab_mu); bool kept = slab_bin_n < 4096; if (kept) slab_bin[slab_bin_n++] = s; pthread_mutex_unlock(&slab_mu);
        if (!kept) munmap(s, SLAB);
    } else if (!WOW_ON) free(s); else munmap(s, SLAB);
}
// Khối lớn mmap riêng. Ngăn giữ tạm: tối đa 8 khối, 32 MB, mỗi khối nằm lại không quá hai lượt dọn
enum { BIG_MAP = 1 << 20, KEEP_N = 8, KEEP_MAX = 32 << 20 };
static struct { Huge *g; u64 n; u32 age; } keep[KEEP_N]; static _Atomic u64 keep_all; static pthread_mutex_t keep_mu = PTHREAD_MUTEX_INITIALIZER;
static inline u64 map_from(void) { return WOW_ON ? WOW_MAP : BIG_MAP; } // từ cỡ này thì khối mmap riêng và được giữ tạm
static Huge *big_new(u64 n, bool zero) {
    u64 len = (n + 4095) & ~4095ull; Huge *g = NULL; int at = -1;
    if (n < map_from() || !opt_on(OPT_MEM_BACK)) { if ((g = raw_new(n, zero))) { g->maps = 0; ram_add(RAM_HEAP, (i64)n); } return g; }
    len = (len + (u64)sysconf(_SC_PAGESIZE) - 1) & ~((u64)sysconf(_SC_PAGESIZE) - 1);
    if (keep_all) {
        pthread_mutex_lock(&keep_mu);
        for (int i = 0; i < KEEP_N; i++) if (keep[i].g && keep[i].n >= len && keep[i].n - len <= len / 4 && (at < 0 || keep[i].n < keep[at].n)) at = i;
        if (at >= 0) { g = keep[at].g; len = keep[at].n; keep[at].g = NULL; keep_all -= len; if (opt_on(OPT_MEM_DYNAMIC)) ram_sample(Z_HEAP, keep_all, 0); }
        pthread_mutex_unlock(&keep_mu);
        if (g && zero) memset(g, 0, n);
    }
    if (!g) { g = mmap(NULL, len, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0); if (g == MAP_FAILED) return NULL; if (len >= 4 << 20) ram_huge(g, len); }
    g->maps = len; ram_add(RAM_HEAP, (i64)len);
    return g;
}
static void big_free(Huge *g) {
    u64 n = g->maps ? g->maps : g->room + sizeof *g; Huge *out = NULL; u64 out_n = 0;
    ram_add(RAM_HEAP, -(i64)n);
    if (!g->maps) { raw_free(g, n); return; }
    u64 max_keep = opt_on(OPT_MEM_DYNAMIC) ? ram_max(Z_HEAP) : KEEP_MAX;
    if (n > max_keep / 2 || !opt_on(OPT_MEM_BACK)) { munmap(g, n); opt_count(OPT_MEM_BACK, n); return; }
    pthread_mutex_lock(&keep_mu);
    int at = 0; for (int i = 0; i < KEEP_N; i++) { if (!keep[i].g) { at = i; break; } if (keep[i].age > keep[at].age) at = i; }
    if (keep_all + n > max_keep && !keep[at].g) for (int i = 0; i < KEEP_N; i++) if (keep[i].g && (!keep[at].g || keep[i].n > keep[at].n)) at = i;
    if (keep[at].g) { out = keep[at].g; out_n = keep[at].n; keep_all -= out_n; }
    if (keep_all + n <= max_keep) { keep[at].g = g; keep[at].n = n; keep[at].age = 0; keep_all += n; } else { keep[at].g = NULL; munmap(g, n); opt_count(OPT_MEM_BACK, n); }
    if (opt_on(OPT_MEM_DYNAMIC)) { ram_sample(Z_HEAP, keep_all, 0); ram_touch(Z_HEAP); }
    pthread_mutex_unlock(&keep_mu);
    if (out) { munmap(out, out_n); opt_count(OPT_MEM_BACK, out_n); }
    if (keep_all > 8 << 20) ram_start(); // cần luồng nền để thứ giữ tạm không nằm lại mãi
}
static u64 keep_drop(u32 older) { // trả các khối đã nằm lại quá older lượt
    u64 got = 0, n[KEEP_N]; Huge *g[KEEP_N]; int k = 0;
    pthread_mutex_lock(&keep_mu);
    for (int i = 0; i < KEEP_N; i++) if (keep[i].g && keep[i].age++ >= older) { g[k] = keep[i].g; got += n[k++] = keep[i].n; keep_all -= keep[i].n; keep[i].g = NULL; }
    if (opt_on(OPT_MEM_DYNAMIC)) ram_sample(Z_HEAP, keep_all, 0);
    pthread_mutex_unlock(&keep_mu);
    while (k--) ram_free(g[k], n[k]); // ngoài khóa: trả 32 MB mất vài ms, HeapFree của game không được chờ chừng ấy
    return got;
}
void heap_give_back(void);
void heap_give_back(void) { keep_drop(0); } // nt_wow_mem.c gọi khi hết địa chỉ thấp
static bool big_linked(Heap *h) { return h != &proc_heap || opt_on(OPT_MEM_HEAP); } // bản không tối ưu: heap của tiến trình không nối khối, cho khỏi tốn khóa
static void big_link(Heap *h, Huge *g) {
    g->heap = h; g->prev = g->next = NULL;
    if (!big_linked(h)) return;
    pthread_mutex_lock(&h->mu); g->next = h->big.next; g->prev = &h->big; if (g->next) g->next->prev = g; h->big.next = g; pthread_mutex_unlock(&h->mu);
}
static void big_unlink(Huge *g) {
    if (!g->prev) return;
    Heap *h = g->heap; pthread_mutex_lock(&h->mu); g->prev->next = g->next; if (g->next) g->next->prev = g->prev; pthread_mutex_unlock(&h->mu);
}
__attribute__((no_sanitize_address)) static Blk *blk_of(const void *p) { if (!p || ((u64)p & 15)) return NULL; Blk *b = (Blk *)(u64)p - 1; return b->tag == blk_tag(b) ? b : NULL; }
static inline Huge *huge_of(Blk *b) { return (Huge *)((u8 *)b - offsetof(Huge, b)); }
static inline u64 blk_room(Blk *b) { return b->cls == CLS_BIG ? huge_of(b)->room : cls_cap(b->cls); }

static void *heap_alloc(Heap *h, u64 n, bool zero) {
    if (n <= CLS_MAX && (h->lane || (h == &proc_heap && opt_on(OPT_MEM_HEAP)))) {
        u32 k = cls_of(n); Lane *l = lane_in(h);
        if (l) {
            void *p = l->head[k];
            if (p) { l->head[k] = NEXT_FREE(p); l->n[k]--; l->hits++; } else p = lane_refill(h, l, k);
            lane_out(h, l);
            if (!p) return NULL;
            Blk *b = (Blk *)p - 1;
            b->size = n; b->lock = 0; b->flags = 0; b->tag = blk_tag(b);
            if (zero) memset(p, 0, n);
            return p;
        }
    }
    if (n > 1ull << 46) return NULL;
    Huge *g = big_new(n + sizeof *g, zero);
    if (!g) return NULL;
    g->room = n; g->b = (Blk){ blk_tag(&g->b), 0, 0, CLS_BIG, n };
    big_link(h, g);
    return g + 1;
}
static bool heap_free(Heap *h, void *p) {
    if (!p) return true;
    Blk *b = blk_of(p);
    if (!b) {
        if (terminate_on_corruption) abort();
        return false;
    }
    b->tag = 0;
    if (b->cls == CLS_BIG) { Huge *g = huge_of(b); big_unlink(g); big_free(g); return true; }
    h = ((Slab *)((u64)b & ~(u64)(SLAB - 1)))->heap; // khối về đúng heap đã sinh ra nó
    u32 k = b->cls; Lane *l = lane_in(h);
    if (!l) return true;
    NEXT_FREE(p) = l->head[k]; l->head[k] = p;
    if (++l->n[k] > cls_keep(k)) lane_spill(h, l, k);
    lane_out(h, l);
    return true;
}
static void *heap_realloc(Heap *h, void *p, u64 n, bool zero, bool in_place) {
    Blk *b = blk_of(p);
    if (!b || n > 1ull << 46) return NULL;
    u64 old = b->size, room = blk_room(b);
    if (n <= room && (in_place || b->cls != CLS_BIG || (WOW_ON && n >= room / 2))) b->size = n;
    else if (in_place) return NULL;
    else if (b->cls == CLS_BIG && !WOW_ON && (n > CLS_MAX || !opt_on(OPT_MEM_HEAP))) {
        Huge *g = huge_of(b); h = g->heap;
        u64 want = n + sizeof *g, had = g->maps ? g->maps : g->room + sizeof *g; Huge *q;
        if (!g->maps != (want < BIG_MAP || !opt_on(OPT_MEM_BACK)) && !(g->maps && want >= BIG_MAP)) goto copy; // đổi nơi ở: chép sang
        big_unlink(g); b->tag = 0;
        if (g->maps) { want = (want + 65535) & ~65535ull; q = mremap(g, had, want, MREMAP_MAYMOVE); if (q == MAP_FAILED) q = NULL; } // dời bảng trang, không chép
        else q = realloc(g, want);
        if (!q) { b->tag = blk_tag(b); big_link(h, g); return NULL; }
        if (q->maps) q->maps = want;
        ram_add(RAM_HEAP, (i64)want - (i64)had);
        q->room = q->b.size = n; q->b.tag = blk_tag(&q->b); big_link(h, q); p = q + 1;
    } else copy: {
        void *q = heap_alloc(h, n, false);
        if (!q) return NULL;
        ((Blk *)q - 1)->flags = b->flags; ((Blk *)q - 1)->lock = b->lock;
        memcpy(q, p, old < n ? old : n); heap_free(h, p); p = q;
    }
    if (zero && n > old) memset((u8 *)p + old, 0, n - old);
    return p;
}

// ---- trả RAM về máy (mem.tra) ----
static Heap *heap_list; static pthread_mutex_t tidy_mu = PTHREAD_MUTEX_INITIALIZER; // giữ danh sách heap, và heap không bị hủy giữa chừng. Luồng game cũng lấy, nên không bao giờ ngủ khi đang giữ
static pthread_mutex_t clean_mu = PTHREAD_MUTEX_INITIALIZER; // mỗi lúc một người dọn. Lấy trước tidy_mu
static bool lane_flush(Heap *h, Lane *l, u32 most) { // dồn khối trống trong ngăn về kho chung. Người gọi đang là chủ của ngăn. false: đã qua most khối mà chưa hết, vì chủ thật có thể đang đợi dậy
    for (u32 k = 0, seen = 0; k < CLS_N; k++) {
        void *p = l->head[k], *q = p; if (!p) continue;
        if (seen && seen + l->n[k] > most) return false;
        seen += l->n[k];
        while (NEXT_FREE(q)) q = NEXT_FREE(q);
        pthread_mutex_lock(&h->mu); NEXT_FREE(q) = h->pool[k]; h->pool[k] = p; atomic_fetch_add_explicit(&h->pooled[k], l->n[k], memory_order_relaxed); pthread_mutex_unlock(&h->mu);
        l->head[k] = NULL; l->n[k] = 0;
    }
    return true;
}
// Phiến nào mọi khối đều nằm trong kho thì trả. Cả kho được tháo ra trong một nhịp khóa ngắn rồi mới đếm, nên luồng khác không phải chờ: cùng lắm chúng cắt thêm phiến mới.
static u64 slabs_free(Slab *dead) { u64 got = 0; for (Slab *n; dead; dead = n) { n = dead->next; slab_free(dead); got += SLAB; } return got; }
static Slab *heap_release(Heap *h) { // đang giữ clean_mu; trả danh sách phiến đã gỡ, nơi gọi đưa cho slabs_free khi không còn giữ tidy_mu
    static u32 turn; void *list[CLS_N]; u32 left[CLS_N]; Slab *dead = NULL; turn++;
    pthread_mutex_lock(&h->mu);
    for (u32 k = 0; k < CLS_N; k++) { list[k] = h->pool[k]; h->pool[k] = NULL; atomic_store_explicit(&h->pooled[k], 0, memory_order_relaxed); }
    pthread_mutex_unlock(&h->mu);
    for (u32 k = 0; k < CLS_N; k++) for (void *p = list[k]; p; p = NEXT_FREE(p)) { Slab *s = (Slab *)((u64)p & ~(u64)(SLAB - 1)); if (s->turn != turn) { s->turn = turn; s->idle = 0; } s->idle++; }
    for (u32 k = 0; k < CLS_N; k++) {
        void *keep_head = NULL, *keep_tail = NULL; left[k] = 0;
        for (void *p = list[k], *n; p; p = n) {
            n = NEXT_FREE(p); Slab *s = (Slab *)((u64)p & ~(u64)(SLAB - 1));
            if (s->idle == atomic_load_explicit(&s->cut, memory_order_relaxed) && !atomic_load_explicit(&s->busy, memory_order_acquire)) { if (!s->dead) { s->dead = true; pthread_mutex_lock(&h->mu); *(s->prev ? &s->prev->next : &h->slabs) = s->next; if (s->next) s->next->prev = s->prev; pthread_mutex_unlock(&h->mu); s->next = dead; dead = s; } continue; }
            NEXT_FREE(p) = NULL; if (keep_tail) NEXT_FREE(keep_tail) = p; else keep_head = p; keep_tail = p; left[k]++;
        }
        if (!keep_head) continue;
        pthread_mutex_lock(&h->mu); NEXT_FREE(keep_tail) = h->pool[k]; h->pool[k] = keep_head; atomic_fetch_add_explicit(&h->pooled[k], left[k], memory_order_relaxed); pthread_mutex_unlock(&h->mu);
    }
    return dead;
}
static u64 pool_bytes(Heap *h) { u64 n = 0; for (u32 k = 0; k < CLS_N; k++) n += (u64)atomic_load_explicit(&h->pooled[k], memory_order_relaxed) * cls_cap(k); return n; }
static u64 heap_tidy(int level) { // luồng nền gọi. level 9: chương trình tự xin (HeapCompact)
    static u64 last[2]; u64 got = opt_on(OPT_MEM_DYNAMIC) && level != 9 ? 0 : keep_drop(level ? 0 : 1);
    pthread_mutex_lock(&clean_mu);
    pthread_mutex_lock(&lane_mu); Lane *l = lane_all; pthread_mutex_unlock(&lane_mu);
    for (; l; l = l->all) { // ngăn không bao giờ bị giải phóng nên đi danh sách không cần khóa
        for (bool done = false; !done;) {
            u32 e = 1; if (atomic_load_explicit(&l->nap, memory_order_relaxed) != 1) break;
            ram_yield(); if (!atomic_compare_exchange_strong(&l->nap, &e, 2)) break;
            done = true;
            if (l->seen == l->naps || level > 1) { if (lane_flush(&proc_heap, l, 512)) { if (l->seen == l->naps) l->seen--; } else done = false; } else l->seen = l->naps; // vẫn giấc ngủ của lượt trước: ngủ lâu rồi
            atomic_store_explicit(&l->nap, 1, memory_order_release);
        }
    }
    u64 now = pool_bytes(&proc_heap);
    if (now >= SLAB && (level || now > last[0] + last[0] / 8 || now + now / 8 < last[0])) { ram_yield(); got += slabs_free(heap_release(&proc_heap)); now = pool_bytes(&proc_heap); }
    last[0] = now;
    pthread_mutex_lock(&lane_mu); l = lane_all; pthread_mutex_unlock(&lane_mu);
    for (; l; l = l->all) { // phiến đang cắt dở của luồng ngủ mà không còn khối nào sống: buông ra, lượt sau trả
        u32 e = 1; Slab *s; if (atomic_load_explicit(&l->nap, memory_order_relaxed) != 1 || l->seen == l->naps || !atomic_compare_exchange_strong(&l->nap, &e, 2)) continue;
        if ((s = l->slab) && s->idle && s->idle == atomic_load(&s->cut)) { l->slab = NULL; l->at = l->end = NULL; atomic_store_explicit(&s->busy, 0, memory_order_release); last[0] = 0; }
        atomic_store_explicit(&l->nap, 1, memory_order_release);
    }
    for (u32 nth = 0;; nth++) { // từng heap một, thả khóa giữa hai heap: HeapCreate và HeapDestroy của game không phải chờ cả lượt dọn
        ram_yield(); pthread_mutex_lock(&tidy_mu);
        Heap *h = heap_list; for (u32 i = 0; h && i < nth; i++) h = h->next;
        if (!h) { pthread_mutex_unlock(&tidy_mu); break; }
        Slab *dead = NULL;
        if (h->lane) {
            if (level) for (int i = 0; i < LANES; i++) { u32 e = 0; if (atomic_compare_exchange_strong(&h->lane[i].busy, &e, 1)) { lane_flush(h, &h->lane[i], 512); atomic_store_explicit(&h->lane[i].busy, 0, memory_order_release); } }
            if (pool_bytes(h) >= (level ? SLAB : 1 << 20)) dead = heap_release(h);
        }
        pthread_mutex_unlock(&tidy_mu);
        got += slabs_free(dead);
    }
    pthread_mutex_unlock(&clean_mu);
    return got;
}
static void heap_shrink(int level) { (void)level; keep_drop(0); }
__attribute__((constructor)) static void heap_tidy_on(void) { ram_tidy(heap_tidy); atomic_store(&ram_zones[Z_HEAP].shrink, heap_shrink); }
static u64 heap_compact(void) { if (my_lane) lane_flush(&proc_heap, my_lane, ~0u); ram_hurry(1); u64 n = heap_tidy(9); ram_hurry(-1); if (n) opt_count(OPT_MEM_BACK, n); return n; }

static Heap *heap_new(u32 flags) {
    Heap *h = calloc(1, sizeof *h); if (!h) return NULL;
    h->magic = HEAP_MAGIC; h->flags = flags; pthread_mutex_init(&h->mu, NULL); pthread_mutex_init(&h->user, NULL);
    if (opt_on(OPT_MEM_HEAP)) h->lane = calloc(LANES, sizeof(Lane));
    pthread_mutex_lock(&tidy_mu); h->next = heap_list; if (h->next) h->next->prev = h; heap_list = h; pthread_mutex_unlock(&tidy_mu);
    return h;
}
static void heap_drop(Heap *h) {
    pthread_mutex_lock(&tidy_mu); *(h->prev ? &h->prev->next : &heap_list) = h->next; if (h->next) h->next->prev = h->prev; pthread_mutex_unlock(&tidy_mu);
    for (Huge *g = h->big.next, *n; g; g = n) { n = g->next; g->b.tag = 0; big_free(g); }
    for (Slab *s = h->slabs, *n; s; s = n) { n = s->next; slab_free(s); }
    h->magic = 0; pthread_mutex_destroy(&h->mu); pthread_mutex_destroy(&h->user); free(h->lane); free(h);
}
// Khối đang sống đứng sau p (NULL: khối đầu tiên). Thứ tự: hết các phiến rồi tới khối lớn. NULL là hết
static Blk *heap_next(Heap *h, const void *p) {
    Blk *b = p ? (Blk *)(u64)p - 1 : NULL, *r = NULL; Huge *g = NULL;
    pthread_mutex_lock(&h->mu);
    if (b && b->cls == CLS_BIG) g = huge_of(b)->next;
    else {
        Slab *s = b ? (Slab *)((u64)b & ~(u64)(SLAB - 1)) : h->slabs;
        u8 *at = b ? (u8 *)(b + 1) + cls_cap(b->cls) : s ? (u8 *)(s + 1) : NULL;
        while (s && !r) {
            for (u8 *top = __atomic_load_n(&s->top, __ATOMIC_ACQUIRE); at < top; at += sizeof(Blk) + cls_cap(((Blk *)at)->cls)) if (((Blk *)at)->tag == blk_tag((Blk *)at)) { r = (Blk *)at; break; }
            if (!r && (s = s->next)) at = (u8 *)(s + 1);
        }
        g = h->big.next;
    }
    if (!r && g) r = &g->b;
    pthread_mutex_unlock(&h->mu);
    return r;
}
