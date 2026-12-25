#include "nt_msi.h"
#include <limits.h>

static void dispose(Obj *o) {
    MHandle *h = (MHandle *)o;
    if (h->parent)
        obj_put(&h->parent->obj);
    else if (h->pkg) {
        ms_finish(h->pkg);
        ms_clear(&h->pkg->mem);
        free(h->pkg);
    }
    free(h->sql);
    ms_clear(&h->arena);
    free(h);
}
MHandle *ms_new(int kind, MHandle *parent) {
    MHandle *h = calloc(1, sizeof *h);
    if (!h)
        return NULL;
    obj_init(&h->obj, OBJ_OTHER, dispose);
    h->kind = kind;
    if (parent) {
        obj_ref(&parent->obj);
        h->parent = parent;
        h->pkg = parent->pkg;
    }
    return h;
}
MHandle *ms_get(u32 id, int kind) {
    Obj *o = handle_get(id, OBJ_OTHER);
    if (!o)
        return NULL;
    MHandle *h = (MHandle *)o;
    if (o->destroy == dispose && (!kind || h->kind == kind))
        return h;
    obj_put(o);
    return NULL;
}
u32 ms_publish(MHandle *h, u32 *out) {
    if (!h)
        return 8;
    if (!out) {
        obj_put(&h->obj);
        return 87;
    }
    *out = handle_new(&h->obj);
    if (!*out) {
        obj_put(&h->obj);
        return 8;
    }
    return 0;
}
F(MsiCloseHandle) {
    if (!U32(0))
        return 0;
    GET(0);
    return handle_close(U32(0)) ? 0 : 6;
}
MBlob ms_file(MDatabase *db, const char *path) {
    char host[4096];
    MBlob b = {0};
    if (!path || !path_host(path, host, sizeof host))
        return b;
    FILE *f = fopen(host, "rb");
    if (!f)
        return b;
    if (!fseek(f, 0, SEEK_END)) {
        long n = ftell(f);
        if (n >= 0 && n <= 512L * 1024 * 1024 && !fseek(f, 0, SEEK_SET)) {
            b.data = ms_space(db, n);
            if (b.data && fread(b.data, 1, n, f) == (size_t)n)
                b.size = n;
            else
                b.data = NULL;
        }
    }
    fclose(f);
    return b;
}
u32 ms_open(const char *path, int kind, MHandle **out) {
    if (!path || !*path)
        return 87;
    MHandle *h = ms_new(kind, NULL);
    if (!h)
        return 8;
    Package *p = h->pkg = calloc(1, sizeof *p);
    if (!p) {
        obj_put(&h->obj);
        return 8;
    }
    MDatabase temp = {0};
    MBlob b = {0};
    if (path_full(path, p->path, sizeof p->path))
        b = ms_file(&temp, p->path);
    int err = !b.data ? 1619 : ms_parse(&p->mem, b.data, b.size) ? 0 : 1620;
    ms_clear(&temp);
    if (err)
        obj_put(&h->obj);
    else
        *out = h;
    return err;
}
u32 ms_output(const char *s, bool w, u64 dst, u32 *size) {
    if (!size)
        return 87;
    u32 cap = *size, n = str_put(dst, cap, NZ(s), w);
    *size = n - 1;
    return dst && n > cap ? 234 : 0;
}
AW(MsiOpenDatabase) {
    SARG(path, 0, 2048);
    MHandle *h = NULL;
    if (arg(c, 1) > 2) {
        log_api("MSI: chưa hỗ trợ tạo cơ sở dữ liệu");
        return 50;
    }
    u32 e = ms_open(path, DB, &h);
    if (e)
        return e == 1619 ? 110 : e;
    h->pkg->writable = arg(c, 1) != 0;
    return ms_publish(h, P(u32, 2));
}
F(MsiGetActiveDatabase) {
    HOLD(h, U32(0), SESSION);
    u32 id = 0;
    if (h)
        ms_publish(ms_new(DB, h), &id);
    return id;
}
AW(MsiGetSummaryInformation) {
    if (U32(2)) {
        log_api("MSI: chưa hỗ trợ ghi Summary");
        return 50;
    }
    HOLD(h, U32(0), DB);
    if (!U32(0)) {
        SARG(path, 1, 2048);
        u32 e = ms_open(path, DB, &h);
        if (e)
            return e;
    }
    return h ? ms_publish(ms_new(SUMMARY, h), P(u32, 3)) : 6;
}
F(MsiSummaryInfoGetPropertyCount) {
    GET(SUMMARY);
    if (!P(u32, 1))
        return 87;
    u32 n = 0;
    for (int i = 0; i < 32; i++)
        n += h->pkg->mem.summary[i].type != 0;
    *P(u32, 1) = n;
    return 0;
}
AW(MsiSummaryInfoGetProperty) {
    GET(SUMMARY);
    if (U32(1) >= 32 || !P(u32, 2))
        return 87;
    MSummary v = h->pkg->mem.summary[U32(1)];
    *P(u32, 2) = v.type;
    if (v.type == 30)
        return ms_output(v.text, w, arg(c, 5), P(u32, 6));
    if (v.type == 64 && arg(c, 4))
        wr8(P(void, 4), v.value);
    if ((v.type == 2 || v.type == 3) && arg(c, 3))
        *P(u32, 3) = v.value;
    return 0;
}
static MHandle *record(unsigned n) {
    if (n > 65535)
        return NULL;
    MHandle *h = ms_new(RECORD, NULL);
    if (!h)
        return NULL;
    h->rec.n = n;
    h->rec.f = ms_space(&h->arena, (n + 1) * sizeof(Field));
    if (!h->rec.f) {
        obj_put(&h->obj);
        return NULL;
    }
    return h;
}
F(MsiCreateRecord) {
    u32 id = 0;
    ms_publish(record(U32(0)), &id);
    return id;
}
F(MsiRecordGetFieldCount) {
    HOLD(h, U32(0), RECORD);
    return h ? (u32)h->rec.n : ~0u;
}
F(MsiRecordClearData) {
    GET(RECORD);
    memset(h->rec.f, 0, (1 + h->rec.n) * sizeof(Field));
    return 0;
}
#define FIELD                                                                                                        \
    GET(RECORD);                                                                                                     \
    if (U32(1) > (u32)h->rec.n)                                                                                      \
        return 87;                                                                                                   \
    Field *v = h->rec.f + U32(1)
F(MsiRecordSetInteger) {
    FIELD;
    char buf[20];
    snprintf(buf, sizeof buf, "%d", I32(2));
    *v = (Field){.number = true};
    if (U32(2) == 0x80000000)
        return 0;
    v->s = ms_copy(&h->arena, buf);
    return v->s ? 0 : 8;
}
static bool integer(const char *s, long *n) {
    if (!s || !*s)
        return false;
    char *end;
    *n = strtol(s, &end, 10);
    return !*end && *n >= INT_MIN && *n <= INT_MAX;
}
F(MsiRecordGetInteger) {
    HOLD(h, U32(0), RECORD);
    long n;
    return h && U32(1) <= (u32)h->rec.n && integer(h->rec.f[U32(1)].s, &n) ? (u32)n : 0x80000000u;
}
AW(MsiRecordSetString) {
    FIELD;
    const char *s = P(char, 2);
    *v = (Field){0};
    if (!s)
        return 0;
    size_t n = w ? w2a((u16 *)s, -1, NULL, 0) : strlen(s);
    if (!n)
        return 0;
    v->s = ms_space(&h->arena, n + 1);
    if (!v->s)
        return 8;
    if (w)
        w2a((u16 *)s, -1, v->s, n + 1);
    else
        memcpy(v->s, s, n + 1);
    return 0;
}
AW(MsiRecordGetString) {
    FIELD;
    return ms_output(v->s, w, arg(c, 2), P(u32, 3));
}
F(MsiRecordIsNull) {
    HOLD(h, U32(0), RECORD);
    return !h || U32(1) > (u32)h->rec.n || (!h->rec.f[U32(1)].s && !h->rec.f[U32(1)].blob.data);
}
F(MsiRecordDataSize) {
    HOLD(h, U32(0), RECORD);
    if (!h || U32(1) > (u32)h->rec.n)
        return 0;
    Field v = h->rec.f[U32(1)];
    return v.s ? v.number ? 4 : a2w(v.s, -1, NULL, 0) : v.blob.size;
}
AW(MsiRecordSetStream) {
    FIELD;
    SARG(path, 2, 2048);
    if (!path) {
        v->pos = 0;
        return 0;
    }
    *v = (Field){.blob = ms_file(&h->arena, path)};
    return v->blob.data ? 0 : 110;
}
F(MsiRecordReadStream) {
    FIELD;
    if (!P(u32, 3))
        return 87;
    if (!v->blob.data)
        return 1629;
    size_t n = v->blob.size - v->pos;
    if (arg(c, 2)) {
        if (n > *P(u32, 3))
            n = *P(u32, 3);
        memcpy(P(void, 2), v->blob.data + v->pos, n);
        v->pos += n;
    }
    *P(u32, 3) = n;
    return 0;
}

// Bộ tách từ dùng chung cho SQL và điều kiện MSI.
typedef struct {
    char *v;
    char quote;
} Token;
typedef struct {
    Token tok[512];
    int n, k, param, depth;
    bool bad;
    MTable *t[2];
    int row[2];
    Record *args;
    MResolve resolve;
    void *ctx;
} Query;
static bool tokenize(Query *q, char *s) {
    while (*s) {
        if (isspace((unsigned char)*s)) {
            s++;
            continue;
        }
        if (q->n >= 510)
            return false;
        Token *t = &q->tok[q->n++];
        if (*s == '\'' || *s == '"' || *s == 96) {
            t->quote = *s++;
            t->v = s;
            char *p = s;
            while (*s) {
                if (*s == t->quote) {
                    s++;
                    if (*s != t->quote)
                        break;
                }
                *p++ = *s++;
            }
            if (s == t->v || s[-1] != t->quote)
                return false;
            *p = 0;
        } else {
            size_t n = strcspn(s, " \t\r\n(),*=<>?~;.");
            if (!n) {
                n = 1;
                if (*s == '~' && s[1])
                    n++;
                if (strchr("<>", s[n - 1]) && s[n] && strchr("=<>", s[n]))
                    n++;
            }
            t->v = strndup(s, n);
            if (!t->v)
                return false;
            s += n;
        }
    }
    return true;
}
static void tokens_free(Query *q) {
    for (int i = 0; i < q->n; i++)
        if (!q->tok[i].quote)
            free(q->tok[i].v);
}
static bool eat(Query *q, const char *s) {
    if (q->k >= q->n || q->tok[q->k].quote || !EQ(q->tok[q->k].v, s))
        return false;
    q->k++;
    return true;
}
static char *take(Query *q) {
    if (q->k >= q->n) {
        q->bad = true;
        return "";
    }
    return q->tok[q->k++].v;
}
static int column(Query *q) {
    char *name = take(q), *table = NULL;
    if (eat(q, ".")) {
        table = name;
        name = take(q);
    }
    for (int i = 0; i < 2 && q->t[i]; i++)
        if (!table || EQ(q->t[i]->name, table))
            for (int j = 0; j < q->t[i]->count; j++)
                if (EQ(name, q->t[i]->cols[j].name))
                    return i * 64 + j;
    q->bad = true;
    return 0;
}
static Field field(Query *q, int id) {
    int i = id / 64, j = id % 64;
    MTable *t = q->t[i];
    if (!t || j >= t->count || q->row[i] >= t->rows)
        return (Field){0};
    return (Field){.s = t->row[q->row[i]][j], .number = !(t->cols[j].type & 0x800)};
}
static Field value(Query *q) {
    Token t = q->tok[q->k];
    long n;
    if (!t.v) {
        q->bad = true;
        return (Field){0};
    }
    if (t.quote == '\'' || t.quote == '"')
        return (Field){.s = take(q)};
    if (!t.quote && integer(t.v, &n))
        return (Field){.s = take(q), .number = true};
    if (q->resolve)
        return (Field){.s = (char *)q->resolve(q->ctx, take(q))};
    if (eat(q, "?")) {
        if (!q->args || ++q->param > q->args->n) {
            q->bad = true;
            return (Field){0};
        }
        return q->args->f[q->param];
    }
    if (eat(q, "NULL"))
        return (Field){0};
    return field(q, column(q));
}
static int compare(Field a, Field b, bool ci) {
    long x, y;
    if ((a.number || b.number) && integer(a.s, &x) && integer(b.s, &y))
        return (x > y) - (x < y);
    return ci ? strcasecmp(NZ(a.s), NZ(b.s)) : strcmp(NZ(a.s), NZ(b.s));
}
static bool expression(Query *q, int level) {
    if (++q->depth > 64) {
        q->bad = true;
        q->depth--;
        return false;
    }
    bool r = false;
    if (level < 2) {
        r = expression(q, level + 1);
        while (!q->bad && eat(q, level ? "AND" : "OR")) {
            bool v = expression(q, level + 1);
            r = level ? r && v : r || v;
        }
    } else if (eat(q, "NOT"))
        r = !expression(q, 2);
    else if (eat(q, "(")) {
        r = expression(q, 0);
        if (!eat(q, ")"))
            q->bad = true;
    } else {
        Field a = value(q);
        r = a.s && *a.s && (!a.number || atoi(a.s));
        if (eat(q, "IS")) {
            bool inv = eat(q, "NOT");
            if (!eat(q, "NULL"))
                q->bad = true;
            r = inv ? !!a.s : !a.s;
        } else if (q->k < q->n && strchr("~<>=", q->tok[q->k].v[0])) {
            char *op = take(q);
            bool ci = *op == '~';
            if (ci)
                op++;
            Field b = value(q);
            int d = compare(a, b, ci);
            const char *x = NZ(a.s), *y = NZ(b.s);
            if (EQ(op, "="))
                r = !d;
            else if (EQ(op, "<>"))
                r = d != 0;
            else if (EQ(op, ">"))
                r = d > 0;
            else if (EQ(op, "<"))
                r = d < 0;
            else if (EQ(op, ">="))
                r = d >= 0;
            else if (EQ(op, "<="))
                r = d <= 0;
            else if (EQ(op, "><"))
                r = a.number && b.number ? (atoi(x) & atoi(y)) != 0 : (ci ? strcasestr(x, y) : strstr(x, y)) != NULL;
            else if (EQ(op, "<<") || EQ(op, ">>")) {
                size_t n = strlen(y);
                if (*op == '>' && strlen(x) >= n)
                    x += strlen(x) - n;
                r = !(ci ? strncasecmp(x, y, n) : strncmp(x, y, n));
            } else
                q->bad = true;
        }
    }
    q->depth--;
    return r;
}
int ms_condition(const char *s, MResolve resolve, void *ctx) {
    if (!s || !*s)
        return 2;
    Query q = {.resolve = resolve, .ctx = ctx};
    char *copy = strdup(s);
    int r = copy && tokenize(&q, copy) ? (int)expression(&q, 0) : 3;
    tokens_free(&q);
    free(copy);
    return q.bad || q.k != q.n ? 3 : r;
}

typedef struct {
    Record rec;
    Field key[8];
    int order[8];
} Result;
static int result_cmp(const void *x, const void *y) {
    const Result *a = x, *b = y;
    for (int i = 0; i < 8 && a->order[i]; i++) {
        int d = compare(a->key[i], b->key[i], false);
        if (d)
            return a->order[i] * (d > 0 ? 1 : -1);
    }
    return 0;
}
static int execute_query(MHandle *h, Query *q) {
    MDatabase *db = &h->pkg->mem, *mem = &h->arena;
    bool select = eat(q, "SELECT"), insert = false, update = false;
    int cols[128], order[8], dir[8], nc = 0, no = 0, from = 0;
    char *set[64] = {0};
    if (select) {
        while (q->k < q->n && !eat(q, "FROM"))
            q->k++;
        from = q->k;
    } else {
        if (!h->pkg->writable)
            return 1627;
        if ((insert = eat(q, "INSERT"))) {
            if (!eat(q, "INTO"))
                return 1615;
        } else if (!(update = eat(q, "UPDATE")) && !(eat(q, "DELETE") && eat(q, "FROM")))
            return 1615;
    }
    MTable *t = q->t[0] = ms_table(db, take(q));
    if (!t)
        return 1615;
    if (select) {
        if (eat(q, ",") && !(q->t[1] = ms_table(db, take(q))))
            return 1615;
        int after = q->k;
        q->k = 1;
        if (eat(q, "*")) {
            for (int i = 0; i < 2 && q->t[i]; i++)
                for (int j = 0; j < q->t[i]->count; j++)
                    cols[nc++] = i * 64 + j;
        } else
            do {
                if (nc == 128)
                    return 1615;
                cols[nc++] = column(q);
            } while (eat(q, ","));
        if (q->k != from - 1)
            return 1615;
        q->k = after;
    } else if (insert || update) {
        if (!eat(q, insert ? "(" : "SET"))
            return 1615;
        do {
            if (nc == 64)
                return 1615;
            cols[nc] = column(q);
            if (update) {
                if (!eat(q, "="))
                    return 1615;
                set[nc] = value(q).s;
            }
            nc++;
        } while (eat(q, ","));
        if (insert) {
            if (!eat(q, ")") || !eat(q, "VALUES") || !eat(q, "("))
                return 1615;
            for (int j = 0; j < nc; j++) {
                if (j && !eat(q, ","))
                    return 1615;
                set[j] = value(q).s;
            }
            if (!eat(q, ")"))
                return 1615;
        }
        for (int j = 0; j < nc; j++)
            if (set[j] && !(set[j] = ms_copy(db, set[j])))
                return 8;
    }
    bool where = !insert && eat(q, "WHERE");
    int start = q->k, param = q->param;
    if (where)
        expression(q, 0);
    int end = q->k;
    if (select && eat(q, "ORDER")) {
        if (!eat(q, "BY"))
            return 1615;
        do {
            if (no == 8)
                return 1615;
            order[no] = column(q);
            dir[no++] = eat(q, "DESC") ? -1 : 1;
            eat(q, "ASC");
        } while (eat(q, ","));
    }
    eat(q, ";");
    if (q->bad || q->k != q->n)
        return 1615;
    if (insert) {
        char ***rows = ms_space(db, (t->rows + 1) * sizeof(char **)), **r = ms_space(db, t->count * sizeof(char *));
        if (!rows || !r)
            return 8;
        for (int j = 0; j < nc; j++)
            r[cols[j]] = set[j];
        for (int i = 0; i < t->rows; i++) {
            bool same = true;
            for (int j = 0; j < t->count; j++)
                if ((t->cols[j].type & 0x2000) && strcmp(NZ(r[j]), cell(t, i, j)))
                    same = false;
            if (same)
                return 1627;
        }
        memcpy(rows, t->row, t->rows * sizeof(char **));
        rows[t->rows++] = r;
        t->row = rows;
        return 0;
    }
    int right = q->t[1] ? q->t[1]->rows : 1, kept = 0, cap = 0;
    if ((u64)t->rows * right > 16000000)
        return 8;
    Result *list = NULL;
    for (int i = 0; i < t->rows; i++)
        for (int k = 0; k < right; k++) {
            q->row[0] = i;
            q->row[1] = k;
            q->k = start;
            q->param = param;
            bool match = !where || expression(q, 0);
            if (q->bad || q->k != end)
                return 1615;
            if (!select) {
                if (update) {
                    if (match)
                        for (int j = 0; j < nc; j++)
                            t->row[i][cols[j]] = set[j];
                } else if (!match)
                    t->row[kept++] = t->row[i];
                continue;
            }
            if (!match)
                continue;
            if (cap == h->count) {
                cap = cap ? cap * 2 : 16;
                Result *more = ms_space(mem, sizeof(Result) * cap);
                if (!more)
                    return 8;
                if (list)
                    memcpy(more, list, h->count * sizeof(Result));
                list = more;
            }
            Result *r = list + h->count++;
            r->rec.n = nc;
            r->rec.f = ms_space(mem, (nc + 1) * sizeof(Field));
            if (!r->rec.f)
                return 8;
            for (int j = 0; j < no; j++) {
                r->key[j] = field(q, order[j]);
                r->order[j] = dir[j];
            }
            for (int j = 0; j < nc; j++) {
                int id = cols[j], side = id / 64;
                MTable *src = q->t[side];
                Field v = field(q, id);
                if ((src->cols[id % 64].type & 0xfff) == 0x900 && v.s) {
                    char key[512];
                    if (EQ(src->name, "_Streams"))
                        snprintf(key, sizeof key, "%s", v.s);
                    else
                        snprintf(key, sizeof key, "%s.%s", src->name, cell(src, q->row[side], 0));
                    v.blob = ms_stream(db, key, false);
                    v.s = NULL;
                }
                r->rec.f[j + 1] = v;
            }
        }
    if (!select) {
        if (!update)
            t->rows = kept;
        return 0;
    }
    if (no && h->count)
        qsort(list, h->count, sizeof(Result), result_cmp);
    h->results = ms_space(mem, h->count * sizeof(Record));
    if (!h->results)
        return 8;
    for (int j = 0; j < h->count; j++)
        h->results[j] = list[j].rec;
    return 0;
}
AW(MsiDatabaseOpenView) {
    GET(DB);
    SARG(sql, 1, 16384);
    if (!sql || !*sql)
        return 1615;
    MHandle *v = ms_new(VIEW, h);
    if (!v)
        return 8;
    v->sql = strdup(sql);
    if (!v->sql) {
        obj_put(&v->obj);
        return 8;
    }
    return ms_publish(v, P(u32, 2));
}
static void reset_view(MHandle *h) {
    ms_clear(&h->arena);
    h->pos = h->count = 0;
    h->results = NULL;
}
F(MsiViewClose) {
    GET(VIEW);
    reset_view(h);
    return 0;
}
F(MsiViewExecute) {
    GET(VIEW);
    HOLD(args, U32(1), RECORD);
    if (U32(1) && !args)
        return 6;
    reset_view(h);
    Query q = {.args = args ? &args->rec : NULL};
    char *s = ms_copy(&h->arena, h->sql);
    int e = s && tokenize(&q, s) ? execute_query(h, &q) : 1615;
    tokens_free(&q);
    if (e)
        reset_view(h);
    return e;
}
F(MsiViewFetch) {
    GET(VIEW);
    if (!P(u32, 1))
        return 87;
    *P(u32, 1) = 0;
    if (h->pos >= h->count)
        return 259;
    Record r = h->results[h->pos];
    MHandle *v = record(r.n);
    if (!v)
        return 8;
    v->parent = (MHandle *)obj_ref(&h->parent->obj);
    memcpy(v->rec.f, r.f, (1 + r.n) * sizeof(Field));
    u32 e = ms_publish(v, P(u32, 1));
    if (!e)
        h->pos++;
    return e;
}
static const Api sql_api[] = {
    MS(MsiCloseHandle) MS2(MsiOpenDatabase) MS(MsiGetActiveDatabase) MS2(MsiGetSummaryInformation)
        MS(MsiSummaryInfoGetPropertyCount) MS2(MsiSummaryInfoGetProperty) MS2(MsiDatabaseOpenView) MS(MsiViewExecute)
            MS(MsiViewClose) MS(MsiViewFetch) MS(MsiCreateRecord) MS(MsiRecordClearData) MS(MsiRecordGetFieldCount)
                MS(MsiRecordGetInteger) MS(MsiRecordSetInteger) MS2(MsiRecordGetString) MS2(MsiRecordSetString)
                    MS(MsiRecordDataSize) MS(MsiRecordIsNull) MS(MsiRecordReadStream) MS2(MsiRecordSetStream){0}};
JOIN(sql_api)
