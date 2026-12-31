// Tên tệp và số dòng trong vết ngăn xếp: đọc PDB portable (tệp rời hoặc nhúng trong exe), PDB cổ điển của Windows (MSF 7.00, chỉ phần dòng) và MDB của mcs.
//
// Tệp ký hiệu là dữ liệu ngoài, có thể hỏng: mọi lần đọc đi qua Rd, đọc quá biên thì đặt bad và trả 0. Tệp không khớp mã nhận dạng của assembly thì bỏ qua, như Windows.
#include "clr.h"
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
extern bool path_host(const char *win, char *out, size_t cap);
extern u8 *gui_inflate(const u8 *src, u64 n, u64 limit, u64 *out_n); // DEFLATE trần, screen.c

typedef struct { const u8 *p; size_t n, i; bool bad; } Rd;
static u64 rd(Rd *r, u32 w) { if (r->i > r->n || r->n - r->i < w) { r->bad = true; return 0; } u64 v = 0; memcpy(&v, r->p + r->i, w); r->i += w; return v; }
static u32 rd_u(Rd *r) { const u8 b = (u8)rd(r, 1); if (!(b & 0x80)) return b; if (!(b & 0x40)) return (u32)(b & 0x3f) << 8 | (u32)rd(r, 1); u32 v = b & 0x1f; for (int k = 0; k < 3; k++) v = v << 8 | (u32)rd(r, 1); return v; } // số nén của metadata
static i32 rd_s(Rd *r) { const u8 b = r->i < r->n ? r->p[r->i] : 0; const u32 v = rd_u(r); return !(v & 1) ? (i32)(v >> 1) : (i32)(v >> 1) - (!(b & 0x80) ? 0x40 : !(b & 0x40) ? 0x2000 : 0x10000000); }
static i32 rd_leb(Rd *r) { u32 v = 0; for (u32 s = 0; s < 35 && !r->bad; s += 7) { const u8 b = (u8)rd(r, 1); v |= s < 32 ? (u32)(b & 0x7f) << s : 0; if (!(b & 0x80)) break; } return (i32)v; } // MyBinaryWriter.WriteLeb128: không mở rộng dấu
static Rd sub(const Rd *r, u64 at, u64 n) { if (at > r->n || n > r->n - at) return (Rd){ .p = r->p, .bad = true }; return (Rd){ r->p + at, (size_t)n, 0, false }; }

typedef struct { u32 tok, seg, off, len; Rd lines, files; } Proc; // PDB cổ điển: một phương thức và phần dòng của mô-đun chứa nó
typedef struct Sym { enum { SY_PORTABLE = 1, SY_MSF, SY_MDB } kind; Rd f, tab, blob, names; u32 docs, meths, docw, methw, blobw; Proc *pr; u32 npr; } Sym;
typedef struct { const char *file; u32 line, col; } Hit;

static char *str_n(const u8 *p, size_t n) { char *s = perm(n + 1); memcpy(s, p, n); return s; }

// ---- PDB portable ----
static bool pp_open(Sym *s, const u8 *guid) {
    Rd r = s->f; if (rd(&r, 4) != 0x424a5342) return false; r.i = 12; const u32 vl = (u32)rd(&r, 4); r.i += vl; rd(&r, 2); const u32 ns = (u32)rd(&r, 2); bool ok = false; u8 heaps = 0;
    for (u32 i = 0; i < ns && !r.bad; i++) {
        const u32 off = (u32)rd(&r, 4), sz = (u32)rd(&r, 4); char n[33]; u32 k = 0; for (; k < 32 && (n[k] = (char)rd(&r, 1)); k++); n[32] = 0; r.i = (r.i + 3) & ~(size_t)3; Rd h = sub(&s->f, off, sz); if (h.bad) return false;
        if (!strcmp(n, "#Pdb")) { if (guid && (sz < 20 || memcmp(h.p, guid, 16))) return false; ok = true; } else if (!strcmp(n, "#Blob")) s->blob = h; else if (!strcmp(n, "#~")) s->tab = h;
    }
    if (!ok || r.bad || !s->tab.p) return false;
    Rd t = s->tab; t.i = 6; heaps = (u8)rd(&t, 1); t.i = 8; const u64 valid = rd(&t, 8); t.i = 24; if (valid & ((1ull << 0x30) - 1)) return false; // bảng của PDB rời bắt đầu ngay từ Document
    for (int i = 0x30; i < 64; i++) if (valid >> i & 1) { const u32 n = (u32)rd(&t, 4); if (i == 0x30) s->docs = n; if (i == 0x31) s->meths = n; }
    const u32 b = heaps & 4 ? 4 : 2, g = heaps & 2 ? 4 : 2; s->blobw = b; s->docw = b + g + b + g; s->methw = (s->docs < 0x10000 ? 2 : 4) + b;
    s->tab = sub(&s->tab, t.i, (u64)s->docs * s->docw + (u64)s->meths * s->methw); return !t.bad && !s->tab.bad;
}
static Rd pp_blob(Sym *s, u32 at) { Rd r = s->blob; r.i = at; const u32 n = rd_u(&r); return r.bad ? r : sub(&r, r.i, n); }
static const char *pp_doc(Sym *s, u32 row) { // tên tệp: ký tự ngăn cách rồi từng đoạn trong #Blob
    if (row - 1 >= s->docs) return NULL;
    Rd t = s->tab; t.i = (size_t)(row - 1) * s->docw; Rd r = pp_blob(s, (u32)rd(&t, s->blobw)); char b[4096]; size_t n = 0; const char sep = (char)rd(&r, 1);
    for (bool first = true; r.i < r.n && !r.bad; first = false) { const Rd q = pp_blob(s, rd_u(&r)); if (q.bad || n + q.n + 2 > sizeof b) return NULL; if (!first && sep) b[n++] = sep; memcpy(b + n, q.p, q.n); n += q.n; }
    return r.bad || !n ? NULL : str_n((u8 *)b, n);
}
static bool pp_find(Sym *s, u32 tok, u32 il, Hit *h) {
    const u32 row = tok & 0xffffff; if (row - 1 >= s->meths) return false;
    Rd t = s->tab; t.i = (size_t)s->docs * s->docw + (size_t)(row - 1) * s->methw; u32 doc = (u32)rd(&t, s->docs < 0x10000 ? 2 : 4); const u32 bl = (u32)rd(&t, s->blobw); if (!bl) return false;
    Rd r = pp_blob(s, bl); rd_u(&r); if (!doc) doc = rd_u(&r); u32 at = 0, hit = 0; i32 line = 0, col = 0; bool first = true, any = false;
    while (r.i < r.n && !r.bad) {
        const u32 d = rd_u(&r); if (!first && !d) { doc = rd_u(&r); continue; }
        at += d; first = false; if (at > il) break;
        const u32 dl = rd_u(&r); const i32 dc = dl ? rd_s(&r) : (i32)rd_u(&r); if (!dl && !dc) continue; // điểm ẩn: giữ dòng nhìn thấy trước đó
        if (!any) { line = (i32)rd_u(&r); col = (i32)rd_u(&r); any = true; } else { line += rd_s(&r); col += rd_s(&r); }
        if (r.bad) break;
        hit = doc; h->line = (u32)line; h->col = (u32)col;
    }
    return hit && (h->file = pp_doc(s, hit)) != NULL;
}

// ---- PDB cổ điển ----
static Rd msf_stream(const Rd *f, u32 bs, Rd *dir, u32 want) { // ghép các khối của một luồng
    Rd d = *dir; d.i = 0; const u32 n = (u32)rd(&d, 4); if (want >= n || n > d.n / 4) return (Rd){ .bad = true };
    u64 skip = 0; u32 size = 0; for (u32 i = 0; i <= want; i++) { const u32 z = (u32)rd(&d, 4); size = z == ~0u ? 0 : z; if (i < want) skip += (size + (u64)bs - 1) / bs; }
    if (size > f->n) return (Rd){ .bad = true };
    d.i = 4 + 4 * (size_t)n + 4 * skip; u8 *b = perm(size + 8);
    for (u32 at = 0; at < size; at += bs) { const u64 blk = rd(&d, 4); const u32 k = size - at < bs ? size - at : bs; const Rd q = sub(f, blk * bs, k); if (d.bad || q.bad) return (Rd){ .bad = true }; memcpy(b + at, q.p, k); }
    return (Rd){ b, size, 0, false };
}
static int pr_cmp(const void *a, const void *b) { const u32 x = ((const Proc *)a)->tok, y = ((const Proc *)b)->tok; return x < y ? -1 : x > y; }
static bool ms_open(Sym *s, const u8 *guid, u32 age) {
    Rd r = s->f; if (r.n < 56 || memcmp(r.p, "Microsoft C/C++ MSF 7.00\r\n\032DS\0\0", 32)) return false;
    r.i = 32; const u32 bs = (u32)rd(&r, 4); r.i = 44; const u32 dn = (u32)rd(&r, 4); r.i = 52; const u32 map = (u32)rd(&r, 4); if (!bs || bs & (bs - 1) || bs > 65536 || dn > r.n) return false;
    u8 *db = malloc(dn + 1); Rd dir = { db, dn, 0, false }; bool ok = true; Rd mp = sub(&s->f, (u64)map * bs, 4 * (((u64)dn + bs - 1) / bs));
    for (u32 at = 0; at < dn && ok; at += bs) { const u32 k = dn - at < bs ? dn - at : bs; const Rd q = sub(&s->f, rd(&mp, 4) * bs, k); ok = !mp.bad && !q.bad; if (ok) memcpy(db + at, q.p, k); }
    if (!ok) { free(db); return false; }
    Rd info = msf_stream(&s->f, bs, &dir, 1); (void)age; if (info.bad || info.n < 32 || (guid && memcmp(info.p + 12, guid, 16))) { free(db); return false; }
    // bảng tên luồng: chuỗi, rồi bảng băm (độ lệch tên, số luồng); cần "/names"
    info.i = 28; const u32 sl = (u32)rd(&info, 4); const Rd ss = sub(&info, info.i, sl); info.i += sl; const u32 cnt = (u32)rd(&info, 4); rd(&info, 4); for (int k = 0; k < 2; k++) { const u32 w = (u32)rd(&info, 4); info.i += 4 * (size_t)w; }
    u32 names = ~0u; for (u32 i = 0; i < cnt && !info.bad && !ss.bad; i++) { const u32 o = (u32)rd(&info, 4), st = (u32)rd(&info, 4); if (o < ss.n && ss.n - o >= 7 && !memcmp(ss.p + o, "/names", 7)) names = st; }
    Rd nm = msf_stream(&s->f, bs, &dir, names); if (!nm.bad && nm.n >= 12) { nm.i = 8; const u32 z = (u32)rd(&nm, 4); s->names = sub(&nm, 12, z); if (s->names.bad) s->names = sub(&nm, 12, nm.n - 12); }
    Rd dbi = msf_stream(&s->f, bs, &dir, 3); dbi.i = 24; const u32 ml = (u32)rd(&dbi, 4); Rd mods = sub(&dbi, 64, ml); u32 cap = 0;
    while (!dbi.bad && !mods.bad && mods.n - mods.i > 64) {
        const size_t at = mods.i; mods.i = at + 34; const u32 st = (u32)rd(&mods, 2), sy = (u32)rd(&mods, 4), c11 = (u32)rd(&mods, 4), c13 = (u32)rd(&mods, 4); mods.i = at + 64;
        for (int k = 0; k < 2; k++) while (!mods.bad && rd(&mods, 1)); mods.i = (mods.i + 3) & ~(size_t)3; if (mods.i > mods.n) mods.i = mods.n; if (st == 0xffff || !sy || !c13) continue;
        Rd m = msf_stream(&s->f, bs, &dir, st); if (m.bad) continue; const Rd li = sub(&m, (u64)sy + c11, c13); if (li.bad || sy > m.n) continue; Rd files = { 0 };
        for (Rd q = li; q.i + 8 <= q.n;) { const u32 ty = (u32)rd(&q, 4), n = (u32)rd(&q, 4); if (ty == 0xf4) files = sub(&li, q.i, n); q.i += ((size_t)n + 3) & ~(size_t)3; }
        for (Rd q = { m.p, sy, 4, false }; q.i + 4 <= q.n;) { const u32 n = (u32)rd(&q, 2); const size_t b = q.i; const u32 ty = (u32)rd(&q, 2); if (n < 2) break;
            if ((ty == 0x112a || ty == 0x112b) && n >= 36) { if (s->npr == cap) { cap = cap * 2 + 64; s->pr = realloc(s->pr, cap * sizeof *s->pr); } Proc *p = &s->pr[s->npr++]; *p = (Proc){ .lines = li, .files = files }; q.i = b + 14; p->len = (u32)rd(&q, 4); q.i = b + 26; p->tok = (u32)rd(&q, 4); p->off = (u32)rd(&q, 4); p->seg = (u32)rd(&q, 2); if (q.bad) { s->npr--; break; } }
            q.i = b + n; }
    }
    free(db); if (s->npr) qsort(s->pr, s->npr, sizeof *s->pr, pr_cmp); return s->npr != 0;
}
static bool ms_find(Sym *s, u32 tok, u32 il, Hit *h) {
    u32 lo = 0, hi = s->npr; while (lo < hi) { const u32 m = (lo + hi) / 2; if (s->pr[m].tok < tok) lo = m + 1; else hi = m; } if (lo == s->npr || s->pr[lo].tok != tok) return false;
    const Proc *p = &s->pr[lo]; u32 best = 0, fid = ~0u; bool any = false;
    for (Rd q = p->lines; q.i + 8 <= q.n;) {
        const u32 ty = (u32)rd(&q, 4), n = (u32)rd(&q, 4); Rd r = sub(&p->lines, q.i, n); q.i += ((size_t)n + 3) & ~(size_t)3; if (ty != 0xf2 || r.bad) continue;
        const u32 off = (u32)rd(&r, 4), seg = (u32)rd(&r, 2), fl = (u32)rd(&r, 2); rd(&r, 4); if (seg != p->seg || off < p->off || off - p->off >= (p->len ? p->len : 1)) continue;
        while (r.i + 12 <= r.n) {
            const size_t b = r.i; const u32 file = (u32)rd(&r, 4), nl = (u32)rd(&r, 4), sz = (u32)rd(&r, 4); if (sz < 12 || nl > (sz - 12) / 8) break;
            for (u32 i = 0; i < nl; i++) { const u32 o = (u32)rd(&r, 4) + off - p->off, ln = (u32)rd(&r, 4) & 0xffffff; if (r.bad || o > il || ln == 0xfeefee || ln == 0xf00f00 || (any && o < best)) continue;
                best = o; any = true; fid = file; h->line = ln; h->col = 0; if (fl & 1) { Rd c = r; c.i = b + 12 + 8 * (size_t)nl + 4 * (size_t)i; h->col = (u32)rd(&c, 2); } }
            r.i = b + sz;
        }
    }
    if (!any) return false; Rd c = p->files; c.i = fid; const u32 no = (u32)rd(&c, 4); if (c.bad || no >= s->names.n) return false;
    const u8 *z = s->names.p + no, *e = memchr(z, 0, s->names.n - no); if (!e) return false; h->file = str_n(z, (size_t)(e - z)); return true;
}

// ---- MDB của mcs ----
static bool md_open(Sym *s, const u8 *mvid) { Rd r = s->f; return rd(&r, 8) == 0x45e82623fd7fa614ull && rd(&r, 4) == 50 && r.n > 116 && (!mvid || !memcmp(r.p + 16, mvid, 16)); }
static u32 md_hdr(Sym *s, int i) { Rd r = s->f; r.i = 32 + 4 * (size_t)i; return (u32)rd(&r, 4); }
static bool mdb_find(Sym *s, u32 tok, u32 il, Hit *h) {
    const u32 n = md_hdr(s, 9); Rd r = s->f; r.i = md_hdr(s, 10); u32 data = 0, lt = 0; for (u32 i = 0; i < n && !r.bad; i++) { const u32 k = (u32)rd(&r, 4), d = (u32)rd(&r, 4), l = (u32)rd(&r, 4); if (k == tok) { data = d; lt = l; break; } } if (!lt) return false;
    Rd q = s->f; q.i = data; for (int i = 0; i < 6; i++) rd_leb(&q); const i32 mf = rd_leb(&q); const i32 base = (i32)md_hdr(s, 16), range = (i32)md_hdr(s, 17), opb = (i32)md_hdr(s, 18); if (range <= 0 || opb <= 0 || opb > 255) return false; const i32 inc = (255 - opb) / range;
    r = s->f; r.i = lt; i32 line = 1, off = 0, file = 1, hf = 0, nth = -1; u32 k = 0; bool hidden = false, mod = false;
    for (bool end = false; !end && !r.bad;) {
        const i32 op = (i32)rd(&r, 1); bool add = false;
        if (!op) { const u32 z = (u32)rd(&r, 1); const size_t e = r.i + z; const u32 x = (u32)rd(&r, 1); if (x == 1) { end = true; add = mod; } else { if (x == 0x40) { hidden = !hidden; mod = true; } r.i = e; } }
        else if (op >= opb) { off += (op - opb) / range; line += base + (op - opb) % range; add = true; }
        else switch (op) { case 1: add = true; break; case 2: off += rd_leb(&r); mod = true; break; case 3: line += rd_leb(&r); mod = true; break; case 4: file = rd_leb(&r); mod = true; break; case 8: off += inc; mod = true; break; default: return false; }
        if (add) { mod = false; if ((u32)off <= il && !hidden && !r.bad) { hf = file; h->line = (u32)line; h->col = 0; nth = (i32)k; } k++; }
    }
    if (!hf || r.bad) return false; if (mf & 2) { for (i32 i = 0; i <= nth; i++) h->col = (u32)rd_leb(&r); }
    const u32 ns = md_hdr(s, 6); r = s->f; r.i = md_hdr(s, 7); for (u32 i = 0; i < ns && !r.bad; i++) { const i32 id = (i32)rd(&r, 4); const u32 d = (u32)rd(&r, 4); if (id != hf) continue; Rd z = s->f; z.i = d; const i32 l = rd_leb(&z); const Rd t = sub(&z, z.i, (u32)l); if (z.bad || t.bad) return false; h->file = str_n(t.p, t.n); return true; }
    return false;
}

// ---- chung ----
static bool map_file(const char *path, Rd *f) { const int fd = open(path, O_RDONLY | O_CLOEXEC); struct stat st; if (fd < 0) return false; void *p = MAP_FAILED; if (!fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_size > 32) p = mmap(NULL, (size_t)st.st_size, PROT_READ, MAP_PRIVATE, fd, 0); close(fd); if (p == MAP_FAILED) return false; *f = (Rd){ p, (size_t)st.st_size, 0, false }; return true; }
static bool try_file(Sym *s, const char *path, const u8 *guid, const u8 *mvid, u32 age) {
    memset(s, 0, sizeof *s); if (!map_file(path, &s->f)) return false;
    if (md_open(s, mvid)) s->kind = SY_MDB; else if (pp_open(s, guid)) s->kind = SY_PORTABLE; else if (ms_open(s, guid, age)) s->kind = SY_MSF;
    if (s->kind) return true;
    if (clr_trace) fprintf(stderr, "vigil-clr: %s: tệp ký hiệu không khớp hoặc không đọc được, bỏ qua\n", path);
    munmap((void *)s->f.p, s->f.n); return false;
}
static Sym *sym_open(Image *im) {
    if (!im->file || im->dyn || im->corlib || im->sys) return NULL; // như Windows: thư viện hệ thống không có số dòng
    Sym *s = perm(sizeof *s); const Rd f = { im->file, im->file_size, 0, false }; Rd r = f; r.i = 0x3c; const u32 pe = (u32)rd(&r, 4); r.i = (size_t)pe + 24 + (im->pe64 ? 112 : 96) + 6 * 8; const u32 dva = (u32)rd(&r, 4), dn = (u32)rd(&r, 4);
    const u8 *guid = NULL, *mvid = NULL; u32 age = 0; char rec[1024] = ""; const u8 *d = dva && !r.bad ? image_rva(im, dva) : NULL; Rd emb = { 0 }; const u32 mg = md(im, T_MODULE, 1, 2); if (mg && 16 * (u64)mg <= im->guid_n) mvid = im->guid + 16 * (mg - 1);
    if (d) { Rd e = sub(&f, (u64)(d - im->file), dn); while (!e.bad && e.i + 28 <= e.n) { const size_t b = e.i; e.i = b + 12; const u32 ty = (u32)rd(&e, 4), sz = (u32)rd(&e, 4); e.i = b + 24; const u32 at = (u32)rd(&e, 4); const Rd q = sub(&f, at, sz); if (q.bad) continue;
        if (ty == 2 && sz > 24 && !memcmp(q.p, "RSDS", 4)) { guid = q.p + 4; memcpy(&age, q.p + 20, 4); snprintf(rec, sizeof rec, "%.*s", (int)(sz - 24), (const char *)q.p + 24); } else if (ty == 17 && sz > 8 && !memcmp(q.p, "MPDB", 4)) emb = q; } }
    if (emb.p) { u32 want; memcpy(&want, emb.p + 4, 4); u64 got = 0; u8 *b = gui_inflate(emb.p + 8, emb.n - 8, want, &got); if (b && got == want) { s->f = (Rd){ b, want, 0, false }; if (pp_open(s, guid)) { s->kind = SY_PORTABLE; return s; } } free(b); }
    if (im->from_bytes) return NULL;
    char p[1100]; snprintf(p, sizeof p, "%s", im->path); char *dot = strrchr(p, '.'), *sl = strrchr(p, '/'); if (!dot || (sl && dot < sl)) dot = p + strlen(p); snprintf(dot, sizeof p - (size_t)(dot - p), ".pdb"); if (guid && try_file(s, p, guid, NULL, age)) return s;
    const char *bn = strrchr(rec, '\\'); if (*rec && rec[1] == ':') { char h[4096]; if (path_host(rec, h, sizeof h) && try_file(s, h, guid, NULL, age)) return s; } // nơi trình dịch đã ghi ra
    if (bn || *rec) { const char *b = bn ? bn + 1 : strrchr(rec, '/') ? strrchr(rec, '/') + 1 : rec; if (sl) snprintf(p, sizeof p, "%.*s/%s", (int)(sl - p), im->path, b); if (guid && try_file(s, p, guid, NULL, age)) return s; }
    snprintf(p, sizeof p, "%s.mdb", im->path); return try_file(s, p, NULL, mvid, 0) ? s : NULL;
}
bool pdb_line(Method *m, u32 il, const char **file, u32 *line, u32 *col) {
    if (!m->im || !m->row || m->body) return false;
    Image *im = m->im; LOCKED(); if (!im->sym_known) { im->sym = sym_open(im); im->sym_known = true; } Sym *s = im->sym; Hit h = { 0 }; const u32 tok = (u32)T_METHOD << 24 | m->row;
    const bool ok = s && (s->kind == SY_PORTABLE ? pp_find(s, tok, il, &h) : s->kind == SY_MSF ? ms_find(s, tok, il, &h) : mdb_find(s, tok, il, &h)); UNLOCK();
    if (ok) { *file = h.file; *line = h.line; *col = h.col; } return ok;
}
