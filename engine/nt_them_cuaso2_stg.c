// Tệp ghép OLE (docfile): đọc cả cây vào bộ nhớ, ghi lại cả tệp khi Commit hoặc khi đóng gốc. Theo tài liệu MS-CFB, bản 3, khu 512 byte.
#define _GNU_SOURCE
#include "nt_them_cuaso2.h"
enum { STG_NOFILE = (int)0x80030002, STG_DENIED = (int)0x80030005, STG_EXISTS = (int)0x80030050, STG_HEADER = (int)0x800300FB, STG_NAME = (int)0x800300FC, STG_PARAM = (int)0x80030057, STG_POINTER = (int)0x80030009, STG_NOTDOC = (int)0x80030050, FREE = -1, END = -2 };
typedef struct Node { struct Node *next, *kid; _Atomic int ref; u16 name[32]; u8 type; Guid cls; u32 state; u8 *d; u64 n, cap; u32 id, start; } Node; // type: 1 kho, 2 luồng, 5 gốc
typedef struct { _Atomic int ref; char *path; bool write, trans, temp; Node *root; pthread_mutex_t mu; } Doc;
typedef struct { Ob o; Doc *f; Node *n; u32 mode; } Stg;
typedef struct { Ob o; Doc *f; Node *n; u64 at; u32 mode; } Stm;
static const Guid ID_STG = { 0x0B, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } }, ID_STM[] = { { 0x0C, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } }, { 0x0C733A30, 0x2A1C, 0x11CE, { 0xAD, 0xE5, 0x00, 0xAA, 0x00, 0x44, 0x77, 0x3D } } }, ID_ENS = { 0x0D, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } };
static void node_put(Node *n) { if (!n || atomic_fetch_sub(&n->ref, 1) > 1) return; for (Node *k = n->kid, *x; k; k = x) x = k->next, node_put(k); free(n->d); free(n); }
static Node *node_new(const u16 *name, u8 type) { Node *n = calloc(1, sizeof *n); if (!n) return NULL; atomic_init(&n->ref, 1); n->type = type; for (int i = 0; i < 31 && name && name[i]; i++) n->name[i] = name[i]; return n; }
static int name_cmp(const u16 *a, const u16 *b) { const size_t x = wlen(a), y = wlen(b); if (x != y) return x < y ? -1 : 1; for (size_t i = 0; i < x; i++) { const u16 p = upper16(a[i]), q = upper16(b[i]); if (p != q) return p < q ? -1 : 1; } return 0; }
static Node **node_find(Node *p, const u16 *name) { Node **q = &p->kid; while (*q && name_cmp((*q)->name, name)) q = &(*q)->next; return q; }
static u32 r32(const u8 *p) { u32 v; memcpy(&v, p, 4); return v; }
static void w32(u8 *p, u32 v) { memcpy(p, &v, 4); }
static void w16(u8 *p, u16 v) { memcpy(p, &v, 2); }

// ---- đọc ----
typedef struct { const u8 *b; u64 n; u32 shift; u32 *fat, nf; } Cfb;
static u8 *chain(const Cfb *c, u32 s, u64 want, u64 *got) { // nối các khu; want ~0: tới hết chuỗi. Chuỗi vòng thì dừng ở số khu của tệp
    u8 *o = NULL; u64 n = 0, cap = 0; const u64 z = 1ull << c->shift; for (u32 steps = 0; s < c->nf && n < want && steps <= c->nf; steps++, s = c->fat[s]) { const u64 at = (s + 1ull) << c->shift; if (at >= c->n) break; if (n + z > cap) { u8 *q = realloc(o, cap = cap ? cap * 2 : z * 8); if (!q) break; o = q; } const u64 k = MIN(z, c->n - at); memcpy(o + n, c->b + at, k); if (k < z) memset(o + n + k, 0, z - k); n += z; } if (want != ~0ull && n > want) n = want; *got = n; return o; }
typedef struct { const u8 *dir; u32 nd; const u8 *mini; u64 nmini; const u8 *mf; u32 nmf, cut; } Dirs;
static void grow_tree(const Cfb *c, const Dirs *d, u32 id, Node *par, u8 *seen, int deep) { // duyệt cây anh em, bỏ mục đã gặp
    while (id < d->nd && !seen[id] && deep < 512) { seen[id] = 1; const u8 *e = d->dir + 128ull * id; grow_tree(c, d, r32(e + 68), par, seen, deep + 1); if (e[66] == 1 || e[66] == 2) { u16 nm[33] = { 0 }; memcpy(nm, e, 62); Node *n = node_new(nm, e[66]); if (n) { memcpy(&n->cls, e + 80, 16); n->state = r32(e + 96); Node **q = &par->kid; while (*q) q = &(*q)->next; *q = n;
                if (e[66] == 2) { const u64 sz = r32(e + 120); u32 s = r32(e + 116); if (sz >= d->cut) n->d = chain(c, s, sz, &n->n); else if (sz && (n->d = malloc(sz))) { for (u32 st = 0; n->n < sz && s < d->nmf && st <= d->nmf && (s + 1ull) * 64 <= d->nmini; st++, s = r32(d->mf + 4ull * s)) { const u64 k = MIN(64ull, sz - n->n); memcpy(n->d + n->n, d->mini + s * 64ull, k); n->n += k; } } n->cap = n->n; } else grow_tree(c, d, r32(e + 76), n, seen, deep + 1); } } id = r32(e + 72); } }
static Node *cfb_load(const u8 *b, u64 n) {
    static const u8 sig[8] = { 0xD0, 0xCF, 0x11, 0xE0, 0xA1, 0xB1, 0x1A, 0xE1 }; if (n < 512 || memcmp(b, sig, 8)) return NULL; Cfb c = { .b = b, .n = n, .shift = b[30] | b[31] << 8 }; if (c.shift != 9 && c.shift != 12) return NULL; const u32 per = 1u << (c.shift - 2), max = (u32)MIN(n >> c.shift, 0xfffffffull); c.nf = 0; c.fat = malloc(((u64)max + per + 1) * 4); if (!c.fat) return NULL;
    u32 ds = r32(b + 68), di = 0; const u8 *dif = b + 76; u32 dn = 109; for (u32 loop = 0; loop <= max; loop++) { for (di = 0; di < dn; di++) { const u32 s = r32(dif + 4 * di); if (s >= max) continue; const u64 at = (s + 1ull) << c.shift; if (at + (1ull << c.shift) > n || c.nf >= max) continue; memcpy(c.fat + c.nf, b + at, (size_t)per * 4); c.nf += per; } if (ds >= max || ((ds + 2ull) << c.shift) > n) break; dif = b + ((ds + 1ull) << c.shift); dn = per - 1; ds = r32(dif + 4 * dn); } if (c.nf > max) c.nf = max;
    u64 nd = 0, nm = 0, nmf = 0; u8 *dir = chain(&c, r32(b + 48), ~0ull, &nd), *mf = chain(&c, r32(b + 60), ~0ull, &nmf), *mini = NULL; Node *root = NULL; if (dir && nd >= 128) { mini = chain(&c, r32(dir + 116), r32(dir + 120), &nm); const Dirs d = { dir, (u32)(nd / 128), mini, nm, mf, (u32)(nmf / 4), r32(b + 56) }; root = node_new(NULL, 5); u8 *seen = calloc(d.nd, 1); if (root && seen) { memcpy(&root->cls, dir + 80, 16); root->state = r32(dir + 96); seen[0] = 1; grow_tree(&c, &d, r32(dir + 76), root, seen, 0); } free(seen); }
    free(dir); free(mf); free(mini); free(c.fat); return root; }

// ---- ghi ----
typedef struct { u8 *b; u64 n, cap; } Buf;
static bool buf_add(Buf *b, const void *p, u64 n, u32 pad) { const u64 z = (n + pad - 1) / pad * pad; if (b->n + z > b->cap) { u8 *q = realloc(b->b, b->cap = (b->n + z) * 2 + 4096); if (!q) return false; b->b = q; } if (n) memcpy(b->b + b->n, p, n); memset(b->b + b->n + n, 0, z - n); b->n += z; return true; }
typedef struct { Buf body, mini; u32 *fat, *mf, nfat, nmf, cf, cm; Node **all; u32 na, ca; } Out;
static void link_run(u32 **t, u32 *n, u32 *cap, u32 k) { if (*n + k + 1 > *cap) *t = realloc(*t, (*cap = (*n + k) * 2 + 64) * 4ull); for (u32 i = 0; i < k; i++) (*t)[*n + i] = i + 1 < k ? *n + i + 1 : (u32)END; *n += k; }
static u32 put_run(Out *o, const void *p, u64 n) { if (!n) return (u32)END; const u32 s = o->nfat; buf_add(&o->body, p, n, 512); link_run(&o->fat, &o->nfat, &o->cf, (u32)((n + 511) / 512)); return s; }
static void collect(Out *o, Node *n) { if (o->na == o->ca) o->all = realloc(o->all, (o->ca = o->ca ? o->ca * 2 : 64) * sizeof *o->all); n->id = o->na; o->all[o->na++] = n; if (n->type == 2) { if (n->n >= 4096) n->start = put_run(o, n->d, n->n); else if (n->n) { n->start = o->nmf; buf_add(&o->mini, n->d, n->n, 64); link_run(&o->mf, &o->nmf, &o->cm, (u32)((n->n + 63) / 64)); } else n->start = (u32)END; } for (Node *k = n->kid; k; k = k->next) collect(o, k); }
static int node_order(const void *a, const void *b) { return name_cmp((*(Node *const *)a)->name, (*(Node *const *)b)->name); }
static u32 balance(u8 *dir, Node **v, int lo, int hi) { if (lo >= hi) return (u32)FREE; const int m = (lo + hi) / 2; u8 *e = dir + 128ull * v[m]->id; w32(e + 68, balance(dir, v, lo, m)); w32(e + 72, balance(dir, v, m + 1, hi)); return v[m]->id; }
static u32 cfb_save(Doc *f) {
    if (f->temp || !f->path) return 0; Out o = { 0 }; collect(&o, f->root); const u32 mstart = put_run(&o, o.mini.b, o.mini.n), mfs = o.nmf ? o.nfat : (u32)END, nmfs = (o.nmf * 4 + 511) / 512; { const u32 full = nmfs * 128; if (o.nmf) { o.mf = realloc(o.mf, full * 4ull); for (u32 i = o.nmf; i < full; i++) o.mf[i] = (u32)FREE; put_run(&o, o.mf, full * 4ull); } }
    const u32 nd = (o.na + 3) / 4 * 4; u8 *dir = calloc(nd, 128); for (u32 i = 0; i < nd; i++) w32(dir + 128 * i + 68, (u32)FREE), w32(dir + 128 * i + 72, (u32)FREE), w32(dir + 128 * i + 76, (u32)FREE);
    for (u32 i = 0; i < o.na; i++) { Node *n = o.all[i]; u8 *e = dir + 128ull * i; static const u16 rn[] = u"Root Entry"; const u16 *nm = i ? n->name : rn; const size_t k = wlen(nm); memcpy(e, nm, k * 2); w16(e + 64, (u16)(k * 2 + 2)); e[66] = n->type; e[67] = 1; memcpy(e + 80, &n->cls, 16); w32(e + 96, n->state); if (n->type == 2) w32(e + 116, n->start), w32(e + 120, (u32)n->n); else if (!i) w32(e + 116, mstart), w32(e + 120, (u32)o.mini.n); }
    for (u32 i = 0; i < o.na; i++) if (o.all[i]->type != 2) { int k = 0; for (Node *x = o.all[i]->kid; x; x = x->next) k++; if (!k) continue; Node **v = malloc(sizeof *v * (size_t)k); k = 0; for (Node *x = o.all[i]->kid; x; x = x->next) v[k++] = x; qsort(v, (size_t)k, sizeof *v, node_order); w32(dir + 128ull * i + 76, balance(dir, v, 0, k)); free(v); }
    const u32 ds = put_run(&o, dir, nd * 128ull), base = o.nfat; u32 nf = 0, nx = 0; for (;;) { const u32 total = base + nf + nx, want = (total + 127) / 128, wx = want > 109 ? (want - 109 + 126) / 127 : 0; if (want == nf && wx == nx) break; nf = want; nx = wx; } u32 *fat = malloc(nf * 512ull); for (u32 i = 0; i < nf * 128; i++) fat[i] = i < base ? o.fat[i] : i < base + nf ? (u32)-3 : i < base + nf + nx ? (u32)-4 : (u32)FREE; buf_add(&o.body, fat, nf * 512ull, 512);
    for (u32 x = 0; x < nx; x++) { u32 t[128]; for (u32 i = 0; i < 127; i++) { const u32 k = 109 + x * 127 + i; t[i] = k < nf ? base + k : (u32)FREE; } t[127] = x + 1 < nx ? base + nf + x + 1 : (u32)END; buf_add(&o.body, t, 512, 512); }
    u8 h[512] = { 0xD0, 0xCF, 0x11, 0xE0, 0xA1, 0xB1, 0x1A, 0xE1 }; w16(h + 24, 0x3e); w16(h + 26, 3); w16(h + 28, 0xfffe); w16(h + 30, 9); w16(h + 32, 6); w32(h + 44, nf); w32(h + 48, ds); w32(h + 56, 4096); w32(h + 60, mfs); w32(h + 64, nmfs); w32(h + 68, nx ? base + nf : (u32)END); w32(h + 72, nx); for (u32 i = 0; i < 109; i++) w32(h + 76 + 4 * i, i < nf ? base + i : (u32)FREE);
    char host[4096]; u32 e = 0; FILE *fp = path_host(f->path, host, sizeof host) ? fopen(host, "wb") : NULL; if (!fp) e = (u32)STG_DENIED; else { if (fwrite(h, 1, 512, fp) != 512 || fwrite(o.body.b, 1, o.body.n, fp) != o.body.n) e = 0x80030070u; if (fclose(fp)) e = 0x80030070u; } free(o.body.b); free(o.mini.b); free(o.fat); free(o.mf); free(o.all); free(fat); free(dir); return e; } // STG_E_MEDIUMFULL
static void doc_put(Doc *f) { if (atomic_fetch_sub(&f->ref, 1) > 1) return; node_put(f->root); free(f->path); free(f); }

// ---- IStream ----
#define STM Stm *s = P(Stm, 0)
static void stm_fin(void *p) { Stm *s = p; node_put(s->n); doc_put(s->f); }
static Stm *stm_new(Doc *f, Node *n, u32 mode);
static u32 node_size(Node *n, u64 z) { if (z > 0x7fffffff) return 0x80030070u; if (z > n->cap) { u8 *q = realloc(n->d, n->cap = z + z / 2 + 64); if (!q) return 0x80030008u; n->d = q; } if (z > n->n) memset(n->d + n->n, 0, z - n->n); n->n = z; return 0; }
M(sm, Read) { STM; if (!P(void, 1)) return (u32)STG_POINTER; pthread_mutex_lock(&s->f->mu); const u32 k = s->at < s->n->n ? (u32)MIN((u64)U32(2), s->n->n - s->at) : 0; if (k) memcpy(P(void, 1), s->n->d + s->at, k); s->at += k; pthread_mutex_unlock(&s->f->mu); if (P(u32, 3)) *P(u32, 3) = k; return k == U32(2) ? 0 : S_FALSE; }
M(sm, Write) { STM; if (P(u32, 3)) *P(u32, 3) = 0; if (!(s->mode & 3)) return (u32)STG_DENIED; if (!P(void, 1)) return (u32)STG_POINTER; pthread_mutex_lock(&s->f->mu); const u32 e = s->at + U32(2) > s->n->n ? node_size(s->n, s->at + U32(2)) : 0; if (!e) { if (U32(2)) memcpy(s->n->d + s->at, P(void, 1), U32(2)); s->at += U32(2); if (P(u32, 3)) *P(u32, 3) = U32(2); } pthread_mutex_unlock(&s->f->mu); return e; }
M(sm, Seek) { STM; const i64 to = (i64)arg(c, 1) + (U32(2) == 1 ? (i64)s->at : U32(2) == 2 ? (i64)s->n->n : 0); if (U32(2) > 2 || to < 0) return 0x80030001u; s->at = (u64)to; if (P(u64, 3)) *P(u64, 3) = s->at; return 0; }
M(sm, SetSize) { STM; if (!(s->mode & 3)) return (u32)STG_DENIED; pthread_mutex_lock(&s->f->mu); const u32 e = node_size(s->n, arg(c, 1)); pthread_mutex_unlock(&s->f->mu); return e; }
M(sm, CopyTo) { STM; u64 left = MIN(arg(c, 2), s->at < s->n->n ? s->n->n - s->at : 0), done = 0; if (!arg(c, 1)) return (u32)STG_POINTER; u32 e = 0; while (left && !e) { const u32 k = (u32)MIN(left, 1ull << 20); const u64 a[3] = { (u64)(s->n->d + s->at), k, 0 }; e = com_call(P(void, 1), 4, 3, a); if (!e) s->at += k, left -= k, done += k; } if (P(u64, 3)) *P(u64, 3) = done; if (P(u64, 4)) *P(u64, 4) = done; return e; }
M(sm, ok) { return 0; }
M(sm, lock) { return 0x80030001u; }
static void stat_put(u8 *o, const Node *n, u32 flag, u32 mode) { memset(o, 0, 80); if (!(flag & 1)) *(u64 *)(void *)o = (u64)task_dup(n->name); *(u32 *)(void *)(o + 8) = n->type == 2 ? 2 : 1; *(u64 *)(void *)(o + 16) = n->type == 2 ? n->n : 0; *(u32 *)(void *)(o + 48) = mode; memcpy(o + 56, &n->cls, 16); *(u32 *)(void *)(o + 72) = n->state; }
M(sm, Stat) { STM; if (!P(u8, 1)) return (u32)STG_POINTER; stat_put(P(u8, 1), s->n, U32(2), s->mode); return 0; }
M(sm, Clone) { STM; if (!P(void *, 1)) return (u32)STG_POINTER; Stm *n = stm_new(s->f, s->n, s->mode); if (n) n->at = s->at; *P(void *, 1) = n; return n ? 0 : E_OUTOFMEMORY; }
static const ApiFn vt_sm[] = { o_QueryInterface, o_AddRef, o_Release, sm_Read, sm_Write, sm_Seek, sm_SetSize, sm_CopyTo, sm_ok, sm_ok, sm_lock, sm_lock, sm_Stat, sm_Clone };
static Stm *stm_new(Doc *f, Node *n, u32 mode) { Stm *s = ob_new(sizeof *s, VT(sm, "IStream"), ID_STM, 2, stm_fin); if (s) { atomic_fetch_add(&f->ref, 1); atomic_fetch_add(&n->ref, 1); s->f = f; s->n = n; s->mode = mode; } return s; }

// ---- IEnumSTATSTG ----
typedef struct { Ob o; Stg *g; u32 at; } Ens;
static void ens_fin(void *p) { ob_put(((Ens *)p)->g); }
M(es, Next) { Ens *e = P(Ens, 0); u32 n = 0; if (!P(u8, 2)) return (u32)STG_POINTER; Node *k = e->g->n->kid; for (u32 i = 0; k && i < e->at; i++) k = k->next; for (; k && n < U32(1); k = k->next, n++, e->at++) stat_put(P(u8, 2) + 80ull * n, k, 0, 0); if (P(u32, 3)) *P(u32, 3) = n; return n == U32(1) ? 0 : S_FALSE; }
M(es, Skip) { P(Ens, 0)->at += U32(1); return 0; }
M(es, Reset) { P(Ens, 0)->at = 0; return 0; }
static const ApiFn vt_es[] = { o_QueryInterface, o_AddRef, o_Release, es_Next, es_Skip, es_Reset, NULL };

// ---- IStorage ----
#define STG Stg *g = P(Stg, 0)
static const ApiFn vt_sg[18];
static void stg_fin(void *p) { Stg *g = p; if (g->n->type == 5 && g->f->write && !g->f->trans) cfb_save(g->f); node_put(g->n); if (g->f->temp && g->n->type == 5 && g->f->path) fs_delete(g->f->path, false, false); doc_put(g->f); }
static Stg *stg_new(Doc *f, Node *n, u32 mode) { Stg *g = ob_new(sizeof *g, VT(sg, "IStorage"), &ID_STG, 1, stg_fin); if (g) { atomic_fetch_add(&f->ref, 1); atomic_fetch_add(&n->ref, 1); g->f = f; g->n = n; g->mode = mode; } return g; }
static u32 child(Stg *g, const u16 *name, u32 mode, u8 type, bool create, Node **o) { if (!name || !*name) return (u32)STG_NAME; if (wlen(name) > 31) return (u32)STG_NAME; pthread_mutex_lock(&g->f->mu); Node **q = node_find(g->n, name); u32 e = 0; if (!create) { if (!*q || (*q)->type != type) e = (u32)STG_NOFILE; else *o = *q; } else if (!(g->mode & 3)) e = (u32)STG_DENIED; else if (*q && !(mode & 0x1000)) e = (u32)STG_EXISTS; else { if (*q) { Node *old = *q; *q = old->next; node_put(old); q = &g->n->kid; while (*q) q = &(*q)->next; } if (!(*o = *q = node_new(name, type))) e = E_OUTOFMEMORY; } pthread_mutex_unlock(&g->f->mu); return e; }
M(sg, CreateStream) { STG; Node *n = NULL; if (!P(void *, 5)) return (u32)STG_POINTER; *P(void *, 5) = NULL; const u32 e = child(g, P(u16, 1), U32(2), 2, true, &n); return e ? e : (*P(void *, 5) = stm_new(g->f, n, U32(2) | 1)) ? 0 : E_OUTOFMEMORY; }
M(sg, OpenStream) { STG; Node *n = NULL; if (!P(void *, 5)) return (u32)STG_POINTER; *P(void *, 5) = NULL; const u32 e = child(g, P(u16, 1), 0, 2, false, &n); if (!e && U32(3) & 3 && !(g->mode & 3)) return (u32)STG_DENIED; return e ? e : (*P(void *, 5) = stm_new(g->f, n, U32(3))) ? 0 : E_OUTOFMEMORY; }
M(sg, CreateStorage) { STG; Node *n = NULL; if (!P(void *, 5)) return (u32)STG_POINTER; *P(void *, 5) = NULL; const u32 e = child(g, P(u16, 1), U32(2), 1, true, &n); return e ? e : (*P(void *, 5) = stg_new(g->f, n, U32(2) | 1)) ? 0 : E_OUTOFMEMORY; }
M(sg, OpenStorage) { STG; Node *n = NULL; if (!P(void *, 6)) return (u32)STG_POINTER; *P(void *, 6) = NULL; const u32 e = child(g, P(u16, 1), 0, 1, false, &n); if (!e && U32(3) & 3 && !(g->mode & 3)) return (u32)STG_DENIED; return e ? e : (*P(void *, 6) = stg_new(g->f, n, U32(3))) ? 0 : E_OUTOFMEMORY; }
static u32 copy_node(const Node *n, void *to) { // vào một IStorage bất kỳ
    for (const Node *k = n->kid; k; k = k->next) { void *x = NULL; const u64 a[5] = { (u64)k->name, 0x1012, 0, 0, (u64)&x }; u32 e = com_call(to, k->type == 2 ? 3 : 5, 5, a); if (e) return e; if (k->type == 2) { const u64 b[3] = { (u64)k->d, k->n, 0 }; if (k->n) e = com_call(x, 4, 3, b); } else { const u64 b[1] = { (u64)&k->cls }; com_call(x, 15, 1, b); e = copy_node(k, x); } com_release(x); if (e) return e; } return 0; }
M(sg, CopyTo) { STG; if (!arg(c, 4)) return (u32)STG_POINTER; const u64 a[1] = { (u64)&g->n->cls }; com_call(P(void, 4), 15, 1, a); return copy_node(g->n, P(void, 4)); }
M(sg, Move) { STG; Node **q = P(u16, 1) ? node_find(g->n, P(u16, 1)) : NULL; if (!q || !*q) return (u32)STG_NOFILE; Node one = { .kid = *q }, *save = (*q)->next; (*q)->next = NULL; u16 old[32]; memcpy(old, (*q)->name, 64); if (P(u16, 3)) { memset((*q)->name, 0, 64); for (int i = 0; i < 31 && P(u16, 3)[i]; i++) (*q)->name[i] = P(u16, 3)[i]; } const u32 e = copy_node(&one, P(void, 2)); memcpy((*q)->name, old, 64); (*q)->next = save; if (!e && !(U32(4) & 1)) { Node *n = *q; *q = n->next; node_put(n); } return e; }
M(sg, Commit) { STG; if (!g->f->write) return (u32)STG_DENIED; return g->n->type == 5 ? cfb_save(g->f) : 0; }
M(sg, Enum) { STG; if (!P(void *, 4)) return (u32)STG_POINTER; Ens *e = ob_new(sizeof *e, VT(es, "IEnumSTATSTG"), &ID_ENS, 1, ens_fin); if (e) e->g = ob_keep(g); *P(void *, 4) = e; return e ? 0 : E_OUTOFMEMORY; }
M(sg, Destroy) { STG; if (!(g->mode & 3)) return (u32)STG_DENIED; Node **q = P(u16, 1) ? node_find(g->n, P(u16, 1)) : NULL; if (!q || !*q) return (u32)STG_NOFILE; Node *n = *q; *q = n->next; n->next = NULL; node_put(n); return 0; }
M(sg, Rename) { STG; if (!P(u16, 1) || !P(u16, 2) || wlen(P(u16, 2)) > 31) return (u32)STG_NAME; Node *n = *node_find(g->n, P(u16, 1)); if (!n) return (u32)STG_NOFILE; Node *x = *node_find(g->n, P(u16, 2)); if (x && x != n) return (u32)STG_DENIED; memset(n->name, 0, 64); memcpy(n->name, P(u16, 2), wlen(P(u16, 2)) * 2); return 0; }
M(sg, SetClass) { STG; if (!P(Guid, 1)) return (u32)STG_POINTER; g->n->cls = *P(Guid, 1); return 0; }
M(sg, SetState) { STG; g->n->state = (g->n->state & ~U32(2)) | (U32(1) & U32(2)); return 0; }
M(sg, Stat) { STG; if (!P(u8, 1)) return (u32)STG_POINTER; stat_put(P(u8, 1), g->n, 1, g->mode); if (!(U32(2) & 1)) { u16 *w = task_dup(g->n->name); if (g->n->type == 5 && g->f->path) proc_free(w), w = task_w(g->f->path); *(u64 *)(void *)P(u8, 1) = (u64)w; } return 0; }
static const ApiFn vt_sg[18] = { o_QueryInterface, o_AddRef, o_Release, sg_CreateStream, sg_OpenStream, sg_CreateStorage, sg_OpenStorage, sg_CopyTo, sg_Move, sg_Commit, sm_ok, sg_Enum, sg_Destroy, sg_Rename, sm_ok, sg_SetClass, sg_SetState, sg_Stat };

// ---- mở và tạo ----
static u32 doc_open(char *path, u32 mode, Node *root, void **o) { Doc *f = calloc(1, sizeof *f); if (!f) { free(path); node_put(root); return E_OUTOFMEMORY; } atomic_init(&f->ref, 1); f->path = path; f->write = mode & 3; f->trans = mode & 0x10000; f->temp = mode & 0x4000000; f->root = root; pthread_mutex_init(&f->mu, NULL); *o = stg_new(f, root, mode); doc_put(f); return *o ? 0 : E_OUTOFMEMORY; }
static u32 stg_create(const u16 *name, u32 mode, void **o) { if (!o) return (u32)STG_POINTER; *o = NULL; if (!(mode & 3)) return 0x80030001u; char *p = txt(name); if (!p) { u16 d[260], t[260]; WIN("kernel32", "GetTempPathW", 260, (u64)d); WIN("kernel32", "GetTempFileNameW", (u64)d, (u64)u"stg", 0, (u64)t); p = txt(t); } else { u16 *w = task_w(p); const bool there = WIN("kernel32", "GetFileAttributesW", (u64)w) != 0xffffffffu; const u64 h = there && !(mode & 0x1000) ? ~0ull : WIN("kernel32", "CreateFileW", (u64)w, 0x40000000u, 0, 0, 2, 0x80, 0); proc_free(w); if (h == ~0ull) { free(p); return there && !(mode & 0x1000) ? (u32)0x80030050u : get_err(&self->cpu) == 3 ? 0x80030003u : (u32)STG_DENIED; } WIN("kernel32", "CloseHandle", h); }
    char full[4096]; if (path_full(p, full, sizeof full)) { free(p); p = strdup(full); } const u32 r = doc_open(p, mode, node_new(NULL, 5), o); if (!r) { const u32 e = cfb_save(((Stg *)*o)->f); if (e) { ob_put(*o); *o = NULL; return e; } } return r; } // STGM_CREATE 0x1000
static u32 stg_open(const u16 *name, u32 mode, void **o) { if (!o) return (u32)STG_POINTER; *o = NULL; if (!name) return (u32)STG_NAME; char *p = txt(name), host[4096]; struct stat st; FILE *f = path_host(p, host, sizeof host) && !stat(host, &st) && S_ISREG(st.st_mode) ? fopen(host, "rb") : NULL; if (!f) { free(p); return (u32)STG_NOFILE; } u8 *b = malloc((size_t)st.st_size + 1); const size_t n = b ? fread(b, 1, (size_t)st.st_size, f) : 0; fclose(f); Node *root = b ? cfb_load(b, n) : NULL; free(b); if (!root) { free(p); return 0x80030050u; } char full[4096]; if (path_full(p, full, sizeof full)) { free(p); p = strdup(full); } return doc_open(p, mode & ~0x4000000u, root, o); } // không phải docfile: STG_E_FILEALREADYEXISTS, đúng như Windows
W(ole32, StgCreateDocfile) { return stg_create(P(u16, 0), U32(1), P(void *, 3)); }
W(ole32, StgOpenStorage) { return stg_open(P(u16, 0), U32(2), P(void *, 5)); }
W(ole32, StgCreateStorageEx) { if (P(void *, 7)) *P(void *, 7) = NULL; if (!guid_eq(P(Guid, 6), &ID_STG)) return E_NOINTERFACE; return stg_create(P(u16, 0), U32(1), P(void *, 7)); }
W(ole32, StgOpenStorageEx) { if (P(void *, 7)) *P(void *, 7) = NULL; if (!guid_eq(P(Guid, 6), &ID_STG)) return E_NOINTERFACE; return stg_open(P(u16, 0), U32(1), P(void *, 7)); }
