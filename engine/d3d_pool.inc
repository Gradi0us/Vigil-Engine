static int bin_of(u64 size) { int b = 63 - __builtin_clzll(size | 1); return b > 39 ? 39 : b; }
static void bin_in(Pool *p, Chunk *k) { Chunk **h = &p->bin[bin_of(k->size)]; k->free = true; k->bprev = NULL; k->bnext = *h; if (*h) (*h)->bprev = k; *h = k; }
static void bin_out(Pool *p, Chunk *k) { if (k->bprev) k->bprev->bnext = k->bnext; else p->bin[bin_of(k->size)] = k->bnext; if (k->bnext) k->bnext->bprev = k->bprev; k->free = false; }
static bool cut(Pool *p, Chunk *k, u64 size, u64 align, Chunk **out) { // lấy size byte trong mảnh trống k
    const u64 at = (k->off + align - 1) & ~(align - 1), lead = at - k->off;
    if (lead + size > k->size) return false;
    Chunk *a = NULL, *b = NULL;
    if (lead && !(a = calloc(1, sizeof(*a)))) return false;
    if (k->size - lead - size && !(b = calloc(1, sizeof(*b)))) { free(a); return false; }
    bin_out(p, k);
    if (a) { a->block = k->block; a->off = k->off; a->size = lead; a->prev = k->prev; a->next = k; if (a->prev) a->prev->next = a; k->prev = a; bin_in(p, a); }
    if (b) { b->block = k->block; b->off = at + size; b->size = k->size - lead - size; b->next = k->next; b->prev = k; if (b->next) b->next->prev = b; k->next = b; bin_in(p, b); }
    k->off = at; k->size = size;
    *out = k;
    return true;
}
static Chunk *pool_find(Pool *p, u64 size, u64 align, bool tight) {
    Chunk *o = NULL;
    for (int b = bin_of(size); b < 40; b++) {
        int left = tight ? 256 : 64; Chunk *best = NULL;
        for (Chunk *k = p->bin[b]; k && left--; k = k->bnext) {
            if (k->size < size) continue;
            if (!tight) { if (cut(p, k, size, align, &o)) return o; continue; }
            if (((k->off + align - 1) & ~(align - 1)) - k->off + size > k->size) continue;
            if (!best || (best->block->used == 0 && k->block->used) || (k->size < best->size && (k->block->used || !best->block->used))) best = k; // khối đang trống để dành, may ra trả được
        }
        if (best && cut(p, best, size, align, &o)) return o;
    }
    return NULL;
}
// Chỉ tìm sâu khi đường nhanh đã trượt. Khối riêng không được chia.
static Chunk *pool_rescue(Pool *p, u64 size, u64 align, bool dedicated, bool large, bool tight) {
    if (dedicated || p->total < size) return NULL;
    for (int b = bin_of(size); b < 40; b++) {
        int skip = large ? 0 : tight ? 256 : 64;
        for (Chunk *k = p->bin[b]; k; k = k->bnext) {
            if (skip) { skip--; continue; }
            Chunk *out = NULL;
            if (cut(p, k, size, align, &out)) return out;
        }
    }
    return NULL;
}

static bool pool_release(bool empty, bool release, int empties, u64 size) {
    if (!empty) return false;
    if (release || empties >= 1) return true;
    if (!opt_on(OPT_MEM_VK_DROP)) return false;
    opt_count(OPT_MEM_VK_DROP, size);
    return true;
}
