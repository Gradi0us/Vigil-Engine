// BeginUpdateResource, UpdateResource, EndUpdateResource: trình cài đặt, công cụ vá và bộ đổi icon sửa tài nguyên của EXE, DLL trên đĩa.
// Dựng lại cả cây tài nguyên rồi ghi ra tệp tạm và đổi tên, nên hỏng giữa chừng vẫn còn tệp cũ.
typedef struct { u16 *type, *name; u32 type_id, name_id; u16 lang; u32 page; u8 *data; u32 size; } ResItem; // type, name khác NULL: theo chữ (đã viết hoa)
typedef struct { Obj o; pthread_mutex_t mu; char host[PMAX]; bool dead; ResItem *v; int n; } ResEdit;
static void res_item_free(ResItem *r) { free(r->type); free(r->name); free(r->data); }
static void res_edit_free(Obj *o) { ResEdit *e = (ResEdit *)o; for (int i = 0; i < e->n; i++) res_item_free(&e->v[i]); free(e->v); pthread_mutex_destroy(&e->mu); free(e); }
static u16 *res_key(u64 v, bool w, u32 *id) { // số, "#123" hoặc chữ
    *id = (u32)v & 0xffff;
    if (!(v >> 16)) return NULL;
    char *s = w ? w2a_dup((u16 *)v, -1) : strdup((char *)v);
    if (*s == '#') { *id = (u32)atoi(s + 1) & 0xffff; free(s); return NULL; }
    size_t n = a2w(s, -1, NULL, 0); u16 *t = malloc(2 * n + 2);
    if (t) { a2w(s, -1, t, n + 1); for (size_t i = 0; i < n; i++) t[i] = upper16(t[i]); }
    free(s);
    return t;
}
static int res_key_cmp(const u16 *a, u32 ai, const u16 *b, u32 bi) { // chữ đứng trước số
    if (!a || !b) return a ? -1 : b ? 1 : ai < bi ? -1 : ai > bi;
    while (*a && *a == *b) { a++; b++; }
    return *a < *b ? -1 : *a > *b;
}
static int res_item_cmp(const void *x, const void *y) {
    const ResItem *a = x, *b = y; int d = res_key_cmp(a->type, a->type_id, b->type, b->type_id);
    if (!d) d = res_key_cmp(a->name, a->name_id, b->name, b->name_id);
    return d ? d : a->lang < b->lang ? -1 : a->lang > b->lang;
}
static u32 g32(const u8 *p) { u32 v; memcpy(&v, p, 4); return v; }
static u16 g16(const u8 *p) { u16 v; memcpy(&v, p, 2); return v; }
static void p32(u8 *p, u32 v) { memcpy(p, &v, 4); }
static void p16(u8 *p, u16 v) { memcpy(p, &v, 2); }
typedef struct { u8 *b; size_t n; u8 *nt, *opt, *dir, *sec; u32 sections; } PeFile;
static bool pe_file_open(PeFile *f) { // b, n đã có
    if (f->n < 0x108 || g16(f->b) != 0x5a4d) return false;
    u32 at = g32(f->b + 60);
    if (at > f->n - 0x108 || g32(f->b + at) != 0x4550) return false;
    f->nt = f->b + at; f->opt = f->nt + 24; f->sections = g16(f->nt + 6);
    f->dir = f->opt + (g16(f->opt) == 0x20b ? 112 : 96);
    f->sec = f->opt + g16(f->nt + 20);
    return f->sections && f->sec + 40 * f->sections <= f->b + f->n && g32(f->dir - 4) > 2;
}
static u8 *pe_file_rva(const PeFile *f, u32 rva, u32 n) {
    for (u32 i = 0; i < f->sections; i++) {
        const u8 *s = f->sec + 40 * i; u32 off = rva - g32(s + 12);
        if (off < g32(s + 16) && n <= g32(s + 16) - off && (u64)g32(s + 20) + off + n <= f->n) return f->b + g32(s + 20) + off;
    }
    return NULL;
}
static bool res_load(ResEdit *e, const PeFile *f) { // chép mọi tài nguyên đang có
    u32 root_at = g32(f->dir + 16), root_n = g32(f->dir + 20); const u8 *root = root_at && root_n ? pe_file_rva(f, root_at, 16) : NULL;
    if (!root) return true;
    const u8 *end = f->b + f->n;
    #define ROW(d, i) (root + (d) + 16 + 8ull * (i))
    #define ROWS(d) (root + (d) + 16 <= end ? (u32)g16(root + (d) + 12) + g16(root + (d) + 14) : 0)
    #define KEY(v, text, id) do { text = NULL; id = (v); if ((v) >> 31) { const u8 *s_ = root + ((v) & 0x7fffffff); if (s_ + 2 > end || s_ + 2 + 2 * g16(s_) > end) return false; text = calloc(g16(s_) + 1u, 2); if (!text) return false; memcpy(text, s_ + 2, 2u * g16(s_)); } } while (0)
    for (u32 i = 0, a = ROWS(0); i < a && ROW(0, i) + 8 <= end; i++) {
        u32 t = g32(ROW(0, i)), td = g32(ROW(0, i) + 4) & 0x7fffffff;
        for (u32 j = 0, b = ROWS(td); j < b && ROW(td, j) + 8 <= end; j++) {
            u32 m = g32(ROW(td, j)), nd = g32(ROW(td, j) + 4) & 0x7fffffff;
            for (u32 k = 0, g = ROWS(nd); k < g && ROW(nd, k) + 8 <= end; k++) {
                const u8 *leaf = root + (g32(ROW(nd, k) + 4) & 0x7fffffff);
                if (leaf + 16 > end) return false;
                u32 n = g32(leaf + 4); const u8 *data = pe_file_rva(f, g32(leaf), n);
                ResItem r = { .lang = (u16)g32(ROW(nd, k)), .page = g32(leaf + 8), .size = n };
                KEY(t, r.type, r.type_id); KEY(m, r.name, r.name_id);
                r.data = malloc(n + 1u); ResItem *v = realloc(e->v, ((size_t)e->n + 1) * sizeof *v);
                if (v) e->v = v;
                if (!data || !r.data || !v) { res_item_free(&r); return false; }
                memcpy(r.data, data, n); e->v[e->n++] = r;
            }
        }
    }
    return true;
    #undef ROW
    #undef ROWS
    #undef KEY
}
static u8 *res_build(ResEdit *e, u32 rva, u32 *size) { // cây ba tầng, rồi mục dữ liệu, chữ, dữ liệu
    qsort(e->v, (size_t)e->n, sizeof *e->v, res_item_cmp);
    u32 types = 0, names = 0; u64 text = 0, body = 0;
    #define NEW_TYPE(i) (!(i) || res_key_cmp(e->v[(i) - 1].type, e->v[(i) - 1].type_id, e->v[i].type, e->v[i].type_id))
    #define NEW_NAME(i) (NEW_TYPE(i) || res_key_cmp(e->v[(i) - 1].name, e->v[(i) - 1].name_id, e->v[i].name, e->v[i].name_id))
    for (int i = 0; i < e->n; i++) {
        if (NEW_TYPE(i)) { types++; if (e->v[i].type) text += 2 + 2 * wlen(e->v[i].type); }
        if (NEW_NAME(i)) { names++; if (e->v[i].name) text += 2 + 2 * wlen(e->v[i].name); }
        body += ((u64)e->v[i].size + 7) & ~7ull;
    }
    u32 at_t = 16 + 8 * types, at_n = at_t + 16 * types + 8 * names, at_leaf = at_n + 16 * names + 8 * (u32)e->n, at_s = at_leaf + 16 * (u32)e->n;
    u64 at_d = (at_s + text + 7) & ~7ull;
    if (at_d + body > 1u << 30) return NULL;
    u8 *b = calloc(1, at_d + body + 8), *td = b, *nd = b;
    if (!b) return NULL;
    u32 tp = at_t, np = at_n, sp = at_s, dp = (u32)at_d;
    #define RES_COUNT(d, named) p16((d) + ((named) ? 12 : 14), (u16)(g16((d) + ((named) ? 12 : 14)) + 1))
    #define LAST(d) ((d) + 16 + 8 * (g16((d) + 12) + g16((d) + 14)))
    #define PUT_KEY(row, text_, id_) do { if (text_) { u32 n_ = (u32)wlen(text_); p32((row), 0x80000000u | sp); p16(b + sp, (u16)n_); memcpy(b + sp + 2, text_, 2 * n_); sp += 2 + 2 * n_; } else p32((row), id_); } while (0)
    for (int i = 0; i < e->n; i++) {
        const ResItem *r = &e->v[i];
        bool nt = NEW_TYPE(i), nn = NEW_NAME(i);
        if (nt) {
            u32 kids = 0; for (int k = i; k < e->n && (k == i || !NEW_TYPE(k)); k++) kids += k == i || NEW_NAME(k);
            u8 *row = LAST(b); PUT_KEY(row, r->type, r->type_id); p32(row + 4, 0x80000000u | tp); RES_COUNT(b, r->type); td = b + tp; tp += 16 + 8 * kids;
        }
        if (nn) {
            u32 kids = 0; for (int k = i; k < e->n && (k == i || !NEW_NAME(k)); k++) kids++;
            u8 *row = LAST(td); PUT_KEY(row, r->name, r->name_id); p32(row + 4, 0x80000000u | np); RES_COUNT(td, r->name); nd = b + np; np += 16 + 8 * kids;
        }
        u8 *row = LAST(nd), *leaf = b + at_leaf + 16 * i;
        p32(row, r->lang); p32(row + 4, at_leaf + 16 * (u32)i); RES_COUNT(nd, false);
        p32(leaf, rva + dp); p32(leaf + 4, r->size); p32(leaf + 8, r->page);
        memcpy(b + dp, r->data, r->size); dp += (r->size + 7) & ~7u;
    }
    #undef NEW_TYPE
    #undef NEW_NAME
    #undef COUNT
    #undef LAST
    #undef PUT_KEY
    *size = dp;
    return b;
}
static u32 res_save(ResEdit *e) { // mã lỗi Windows
    int fd = open(e->host, O_RDONLY | O_CLOEXEC); struct stat st; PeFile f = { 0 }; u32 err = 0;
    if (fd < 0 || fstat(fd, &st)) { if (fd >= 0) close(fd); return path_err(e->host); }
    f.n = (size_t)st.st_size; f.b = malloc(f.n + 0x200);
    for (size_t k = 0; f.b && k < f.n;) { ssize_t r = read(fd, f.b + k, f.n - k); if (r <= 0) { f.n = k; break; } k += (size_t)r; }
    close(fd);
    if (!f.b || !pe_file_open(&f)) { free(f.b); return f.b ? 193 : E_MEMORY; }
    u32 file_al = g32(f.opt + 36), sec_al = g32(f.opt + 32), old = g32(f.dir + 16); int at = -1;
    if (file_al > 0x10000 || sec_al > 0x1000000) { free(f.b); return 193; } // loader của Windows cũng không nhận
    if (file_al < 0x200) file_al = 0x200;
    if (sec_al < 0x1000) sec_al = 0x1000;
    #define UP(v, a) (((v) + (a) - 1) / (a) * (a))
    u32 top_va = 0; size_t top_raw = 0;
    for (u32 i = 0; i < f.sections; i++) {
        const u8 *s = f.sec + 40 * i; u32 va = g32(s + 12), vs = g32(s + 8) > g32(s + 16) ? g32(s + 8) : g32(s + 16);
        if (old && old - va < vs) at = (int)i;
        if (va + vs > top_va) top_va = va + vs;
        if (g32(s + 16) && (size_t)g32(s + 20) + g32(s + 16) > top_raw) top_raw = (size_t)g32(s + 20) + g32(s + 16);
    }
    if (top_raw > f.n) top_raw = f.n;
    // Chỉ nới được .rsrc khi sau nó không còn gì, hoặc chỉ còn .reloc. Không thì thêm một section mới ở cuối
    bool grow = at >= 0 && old == g32(f.sec + 40 * at + 12) && at + 2 >= (int)f.sections;
    u8 *next = grow && at + 1 < (int)f.sections ? f.sec + 40 * (at + 1) : NULL;
    if (next && g32(next + 12) != g32(f.dir + 40)) grow = false;
    u8 *s = grow ? f.sec + 40 * at : f.sec + 40 * f.sections; u32 rva = grow ? old : UP(top_va, sec_al), n = 0;
    if (!grow && s + 40 > f.b + g32(f.opt + 60)) { free(f.b); return E_NOTSUPPORTED; } // header hết chỗ
    u8 *tree = res_build(e, rva, &n);
    if (!tree) { free(f.b); return E_MEMORY; }
    u32 raw = UP(n, file_al), from = grow ? g32(s + 20) : (u32)UP(top_raw, file_al), next_raw = next ? g32(next + 16) : 0, next_from = next ? g32(next + 20) : 0;
    if ((size_t)(f.sec + 40 * (f.sections + !grow) - f.b) > from) { free(tree); free(f.b); return 193; } // dữ liệu không được đè lên bảng section
    size_t total = (size_t)from + raw + next_raw + (f.n - top_raw); u8 *out = calloc(1, total + 1);
    if (!out) err = E_MEMORY;
    else {
        memcpy(out, f.b, from < f.n ? from : f.n);
        memcpy(out + from, tree, n);
        if (next && (size_t)next_from + next_raw <= f.n) memcpy(out + from + raw, f.b + next_from, next_raw);
        memcpy(out + from + raw + next_raw, f.b + top_raw, f.n - top_raw); // phần gắn thêm sau tệp giữ nguyên
        #define O(p) (out + ((p) - f.b))
        if (!grow) { u8 *h = O(s); memset(h, 0, 40); memcpy(h, ".rsrc", 5); p32(h + 12, rva); p32(h + 20, from); p32(h + 36, 0x40000040); p16(O(f.nt) + 6, (u16)(f.sections + 1)); }
        p32(O(s) + 8, n); p32(O(s) + 16, raw);
        u32 end = rva + UP(n, sec_al);
        if (next) { p32(O(next) + 12, end); p32(O(next) + 20, from + raw); p32(O(f.dir) + 40, end); end += UP(g32(next + 8), sec_al); }
        p32(O(f.dir) + 16, rva); p32(O(f.dir) + 20, n);
        p32(O(f.opt) + 56, end); p32(O(f.opt) + 64, 0); // SizeOfImage; mã kiểm cũ không còn đúng
        if (g32(f.dir - 4) > 4) { p32(O(f.dir) + 32, 0); p32(O(f.dir) + 36, 0); } // chữ ký số cũng vậy
        #undef O
        char tmp[PMAX + 24]; snprintf(tmp, sizeof tmp, "%s.vigil-XXXXXX", e->host);
        int to = mkostemp(tmp, O_CLOEXEC); size_t k = 0;
        if (to < 0) err = errno_to_win(errno);
        else {
            while (k < total) { ssize_t r = write(to, out + k, total - k); if (r <= 0) { if (r < 0 && errno == EINTR) continue; err = r ? errno_to_win(errno) : E_DISKFULL; break; } k += (size_t)r; }
            fchmod(to, st.st_mode & 0777);
            if (close(to) && !err) err = errno_to_win(errno);
            if (!err && rename(tmp, e->host)) err = errno_to_win(errno);
            if (err) unlink(tmp);
        }
    }
    #undef UP
    free(out); free(tree); free(f.b);
    return err;
}
static u64 update_begin(Cpu *c, bool w) {
    STR(p, 0); char h[PMAX]; struct stat st; PeFile f = { 0 };
    if (!p || !path_host(p, h, sizeof h)) return fail(c, E_NOFILE);
    if (stat(h, &st)) return fail(c, path_err(h));
    LOCK(file_mu); bool ok = share_ok(&st, A_WRITE, 7); UNLOCK(file_mu);
    if (!ok) return fail(c, E_SHARING);
    if (!S_ISREG(st.st_mode) || access(h, W_OK)) return fail(c, E_ACCESS);
    ResEdit *e = calloc(1, sizeof *e); int fd = open(h, O_RDONLY | O_CLOEXEC);
    if (!e || fd < 0) { free(e); if (fd >= 0) close(fd); return fail(c, E_MEMORY); }
    f.n = (size_t)st.st_size; f.b = f.n ? mmap(NULL, f.n, PROT_READ, MAP_PRIVATE, fd, 0) : MAP_FAILED;
    close(fd);
    obj_init(&e->o, OBJ_OTHER, res_edit_free); pthread_mutex_init(&e->mu, NULL); strcpy(e->host, h);
    u32 err = f.b == MAP_FAILED || !pe_file_open(&f) ? 193 : !U32(1) && !res_load(e, &f) ? E_BADDATA : 0;
    if (f.b != MAP_FAILED) munmap(f.b, f.n);
    if (err) { obj_put(&e->o); return fail(c, err); }
    return handle_new(&e->o);
}
static ResEdit *update_get(Cpu *c) { Obj *o = handle_get(arg(c, 0), OBJ_OTHER); if (o && o->destroy != res_edit_free) { obj_put(o); o = NULL; } if (!o) set_err(c, E_HANDLE); return (ResEdit *)o; }
AW(BeginUpdateResource) { return update_begin(c, w); }
AW(UpdateResource) { // (handle, loại, tên, ngôn ngữ, dữ liệu, cỡ). Dữ liệu NULL: xóa
    ResEdit *e = update_get(c); u32 err = 0, n = U32(5);
    if (!e) return 0;
    ResItem r = { .lang = (u16)U32(3), .size = n };
    r.type = res_key(arg(c, 1), w, &r.type_id); r.name = res_key(arg(c, 2), w, &r.name_id);
    pthread_mutex_lock(&e->mu);
    int k = 0; while (k < e->n && res_item_cmp(&e->v[k], &r)) k++;
    if (!P(void, 4) || !n) { // xóa
        if (k == e->n) err = E_PARAM; else { res_item_free(&e->v[k]); e->v[k] = e->v[--e->n]; }
        res_item_free(&r);
    } else if (!(r.data = malloc(n))) { err = E_MEMORY; res_item_free(&r); }
    else {
        memcpy(r.data, P(void, 4), n);
        if (k < e->n) { res_item_free(&e->v[k]); e->v[k] = r; }
        else { ResItem *v = realloc(e->v, ((size_t)e->n + 1) * sizeof *v); if (!v) { err = E_MEMORY; res_item_free(&r); } else { e->v = v; v[e->n++] = r; } }
    }
    pthread_mutex_unlock(&e->mu);
    obj_put(&e->o);
    return err ? fail(c, err) : 1;
}
AW(EndUpdateResource) { // (handle, bỏ thay đổi)
    (void)w;
    ResEdit *e = update_get(c);
    if (!e) return 0;
    pthread_mutex_lock(&e->mu); u32 err = U32(1) ? 0 : res_save(e); pthread_mutex_unlock(&e->mu);
    obj_put(&e->o); handle_close(arg(c, 0));
    return err ? fail(c, err) : 1;
}
