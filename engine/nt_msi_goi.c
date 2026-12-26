// CFB và bảng MSI. Mọi vùng cấp phát thuộc về cơ sở dữ liệu.
#include "nt_msi_goi.h"
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#ifdef _WIN32
#define strcasecmp _stricmp
#else
#include <strings.h>
#endif
typedef unsigned char Byte;
typedef uint32_t Word;
#define CHECK(x)                                                                                                     \
    do {                                                                                                             \
        if (!(x))                                                                                                    \
            return false;                                                                                            \
    } while (0)
#define LIMIT (512u << 20)
struct MBlock {
    struct MBlock *next;
    size_t left;
    Byte data[];
};
void *ms_space(MDatabase *db, size_t size) {
    if (size > LIMIT)
        return NULL;
    size = (size + 8) & ~(size_t)7;
    struct MBlock *b = db->blocks;
    if (!b || b->left < size) {
        size_t n = size < 16384 ? 16384 : size;
        if (n > LIMIT - db->used)
            return NULL;
        b = calloc(1, sizeof(*b) + n);
        if (!b)
            return NULL;
        db->used += n;
        b->next = db->blocks;
        db->blocks = b;
        b->left = n;
    }
    b->left -= size;
    return b->data + b->left;
}
char *ms_copy(MDatabase *db, const char *s) {
    if (!s)
        return NULL;
    size_t n = strlen(s) + 1;
    char *p = ms_space(db, n);
    return p ? memcpy(p, s, n) : NULL;
}
void ms_clear(MDatabase *db) {
    while (db->blocks) {
        struct MBlock *b = db->blocks;
        db->blocks = b->next;
        free(b);
    }
    memset(db, 0, sizeof *db);
}
static Word two(const Byte *p) { return p[0] + 256u * p[1]; }
static Word four(const Byte *p) { return two(p) | (two(p + 2) << 16); }
static void put(Byte *p, Word v) {
    for (int i = 0; i < 4; i++)
        p[i] = (Byte)(v >> (8 * i));
}
#define END 0xfffffffeu
typedef struct {
    const Byte *data, *fat;
    size_t n, unit;
    Byte *seen;
} Chain;
// Đánh dấu chung cả tệp để bắt vòng và sector dùng chồng nhau.
static bool chain(MDatabase *db, Chain *c, Word start, size_t size, MBlob *out) {
    size_t count = 0;
    Word id = start;
    while (id != END) {
        CHECK(id < c->n && !c->seen[id]);
        c->seen[id] = 1;
        id = four(c->fat + 4ull * id);
        count++;
    }
    if (size == SIZE_MAX)
        size = count * c->unit;
    CHECK(count == (size + c->unit - 1) / c->unit);
    out->data = ms_space(db, size);
    out->size = size;
    CHECK(out->data);
    for (size_t pos = 0; pos < size; pos += c->unit) {
        size_t k = size - pos;
        memcpy(out->data + pos, c->data + start * c->unit, k < c->unit ? k : c->unit);
        start = four(c->fat + 4ull * start);
    }
    return true;
}
static char *utf(char *p, Word v) {
    if (v < 128)
        *p++ = (char)v;
    else {
        if (v < 2048)
            *p++ = (char)(192 | (v >> 6));
        else {
            *p++ = (char)(224 | (v >> 12));
            *p++ = (char)(128 | ((v >> 6) & 63));
        }
        *p++ = (char)(128 | (v & 63));
    }
    return p;
}
static bool compound(MDatabase *db, const Byte *b, size_t n) {
    CHECK(b && n >= 512 && n <= LIMIT && !memcmp(b, "\xd0\xcf\x11\xe0\xa1\xb1\x1a\xe1", 8));
    Word ver = two(b + 26), shift = two(b + 30);
    CHECK(((ver == 3 && shift == 9) || (ver == 4 && shift == 12)) && two(b + 28) == 65534 && two(b + 32) == 6 &&
          four(b + 56) == 4096);
    size_t unit = 1u << shift;
    CHECK(n >= unit * 3 && n % unit == 0);
    size_t sectors = n / unit - 1, nf = four(b + 44), nd = four(b + 72), nm = four(b + 64);
    CHECK(nf <= sectors && nf * unit / 4 >= sectors && nd <= sectors && nm <= sectors);
    Byte *fat = ms_space(db, nf * unit);
    Chain c = {b + unit, fat, sectors, unit, ms_space(db, sectors)};
    CHECK(c.seen && fat);
    Word next = four(b + 68);
    size_t used = 0;
    for (size_t k = 0; k <= nd; k++) {
        const Byte *list = b + 76;
        size_t entries = 109;
        if (k) {
            CHECK(next < sectors && !c.seen[next]);
            c.seen[next] = 2;
            list = c.data + next * unit;
            entries = unit / 4 - 1;
            next = four(list + unit - 4);
        }
        for (size_t j = 0; j < entries && used < nf; j++) {
            Word id = four(list + 4 * j);
            CHECK(id < sectors && !c.seen[id]);
            c.seen[id] = 3;
            memcpy(fat + used++ * unit, c.data + id * unit, unit);
        }
    }
    CHECK(used == nf && (!nd || next == END));
    for (size_t i = 0; i < sectors; i++) {
        if (c.seen[i] == 3)
            CHECK(four(fat + 4 * i) == 0xfffffffdu);
        if (c.seen[i] == 2)
            CHECK(four(fat + 4 * i) == 0xfffffffcu);
    }
    MBlob dir, mini, mfat;
    CHECK(chain(db, &c, four(b + 48), ver == 3 ? SIZE_MAX : four(b + 40) * unit, &dir) && dir.size >= 128 &&
          dir.data[66] == 5);
    CHECK(chain(db, &c, four(b + 60), nm * unit, &mfat));
    CHECK((ver == 3 || !four(dir.data + 124)) && chain(db, &c, four(dir.data + 116), four(dir.data + 120), &mini));
    CHECK(mini.size % 64 == 0 && mini.size / 64 <= mfat.size / 4);
    Chain small = {mini.data, mfat.data, mini.size / 64, 64, ms_space(db, mini.size / 64)};
    CHECK(small.seen && dir.size / 128 <= 65536);
    db->streams = ms_space(db, dir.size / 128 * sizeof(MStream));
    CHECK(db->streams);
    static const char alphabet[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz._";
    // Ch? l?y c?c lu?ng ngay d??i g?c. Duy?t b?ng h?ng ??i ?? gi?i h?n ?? s?u.
    size_t entries = dir.size / 128;
    Word *queue = ms_space(db, entries * sizeof(Word));
    Byte *seen = ms_space(db, entries);
    CHECK(queue && seen);
    size_t count = 1;
    queue[0] = 0;
    seen[0] = 1;
    for (size_t i = 0; i < count; i++) {
        const Byte *p = dir.data + 128 * queue[i];
        for (int j = i ? 68 : 76; j <= (i ? 72 : 76); j += 4) {
            Word id = four(p + j);
            if (id == 0xffffffffu)
                continue;
            CHECK(id < entries && !seen[id] && count < entries);
            seen[id] = 1;
            queue[count++] = id;
        }
        if (!i || p[66] == 1)
            continue;
        Word len = two(p + 64);
        CHECK(p[66] == 2 && len >= 4 && len <= 64 && !(len & 1) && !two(p + len - 2) && (ver == 3 || !four(p + 124)));
        MStream *s = &db->streams[db->ns++];
        s->table = two(p) == 0x4840;
        char *out = s->name = ms_space(db, 96);
        CHECK(out);
        for (Word j = s->table ? 2 : 0; j < len - 2; j += 2) {
            Word v = two(p + j);
            CHECK(v);
            if (v >= 0x3800 && v < 0x4800) {
                *out++ = alphabet[v & 63];
                *out++ = alphabet[(v - 0x3800) >> 6];
            } else if (v >= 0x4800 && v < 0x4840)
                *out++ = alphabet[v & 63];
            else
                out = utf(out, v);
        }
        Word size = four(p + 120);
        CHECK(chain(db, size < 4096 ? &small : &c, four(p + 116), size, &s->blob));
    }
    return true;
}
MBlob ms_stream(MDatabase *db, const char *name, bool table) {
    for (int i = 0; i < db->ns; i++)
        if (db->streams[i].table == table && !strcmp(name, db->streams[i].name))
            return db->streams[i].blob;
    return (MBlob){0};
}
MTable *ms_table(MDatabase *db, const char *name) {
    for (int i = 0; i < db->nt; i++)
        if (!strcasecmp(db->tables[i].name, name))
            return &db->tables[i];
    return NULL;
}
static char *decode(MDatabase *db, const Byte *data, size_t n, unsigned cp) {
    static const unsigned short special[] = {8364, 129,  8218, 402,  8222, 8230, 8224, 8225, 710,  8240, 352,
                                             8249, 338,  141,  381,  143,  144,  8216, 8217, 8220, 8221, 8226,
                                             8211, 8212, 732,  8482, 353,  8250, 339,  157,  382,  376};
    char *s = ms_space(db, n * 3 + 1), *p = s;
    if (!s)
        return NULL;
    if (cp == 65001)
        return memcpy(s, data, n);
    for (size_t i = 0; i < n; i++) {
        unsigned x = data[i];
        if (x >= 128 && x < 160)
            x = special[x - 128];
        p = utf(p, x);
    }
    return s;
}
static bool strings(MDatabase *db) {
    MBlob pool = ms_stream(db, "_StringPool", true), data = ms_stream(db, "_StringData", true);
    CHECK(pool.size >= 4 && pool.size % 4 == 0 && data.data);
    db->width = pool.data[3] & 128 ? 3 : 2;
    db->strings = ms_space(db, pool.size / 4 * sizeof(char *));
    CHECK(db->strings);
    db->nstrings = 1;
    size_t off = 0;
    for (size_t i = 4; i < pool.size; i += 4) {
        size_t n = two(pool.data + i), refs = two(pool.data + i + 2);
        if (!n && refs) {
            i += 4;
            CHECK(i < pool.size);
            n = refs * 65536 + two(pool.data + i);
        }
        CHECK(n <= data.size - off);
        if (n) {
            char *v = decode(db, data.data + off, n, four(pool.data) & 0x7fffffff);
            CHECK(v);
            db->strings[db->nstrings] = v;
        }
        off += n;
        db->nstrings++;
    }
    return off == data.size;
}
static bool summary(MDatabase *db) {
    MBlob s = ms_stream(db, "\005SummaryInformation", false);
    if (!s.data)
        return true;
    CHECK(s.size >= 48 && two(s.data) == 65534);
    size_t pos = four(s.data + 44);
    CHECK(pos <= s.size - 8);
    Byte *b = s.data + pos;
    size_t n = four(b), count = four(b + 4);
    CHECK(n >= 8 && n <= s.size - pos && count <= (n - 8) / 8);
    for (size_t i = 0; i < count; i++) {
        Word id = four(b + 8 + i * 8), at = four(b + 12 + i * 8);
        CHECK(at <= n - 8);
        if (id >= 32)
            continue;
        MSummary *v = &db->summary[id];
        Byte *p = b + at;
        v->type = four(p);
        v->value = four(p + 4);
        if (v->type == 2)
            v->value = two(p + 4);
        if (v->type == 64) {
            CHECK(n - at >= 12);
            v->value |= (uint64_t)four(p + 8) << 32;
        }
        if (v->type == 30) {
            CHECK(v->value <= n - at - 8);
            v->text = decode(db, p + 8, v->value, db->summary[1].value);
            CHECK(v->text);
        }
    }
    return true;
}
static bool rows(MDatabase *db, MTable *t) {
    MBlob s = ms_stream(db, t->name, true);
    size_t width = 0;
    int sizes[64];
    CHECK(t->count > 0 && t->count <= 64);
    for (int j = 0; j < t->count; j++) {
        unsigned type = t->cols[j].type;
        CHECK(t->cols[j].name);
        sizes[j] = (type & 0xfff) == 0x900 ? 2 : type & 0x800 ? db->width : (type & 255) == 4 ? 4 : 2;
        width += sizes[j];
    }
    CHECK(!(s.size % width) && s.size / width <= 1000000);
    t->rows = (int)(s.size / width);
    t->row = ms_space(db, sizeof(char **) * t->rows);
    CHECK(t->row);
    for (int i = 0; i < t->rows; i++) {
        t->row[i] = ms_space(db, sizeof(char *) * t->count);
        CHECK(t->row[i]);
    }
    Byte *p = s.data;
    for (int j = 0; j < t->count; j++)
        for (int i = 0; i < t->rows; i++) {
            int k = sizes[j];
            Word raw = k == 4 ? four(p) : two(p) + (k == 3 ? p[2] * 65536u : 0);
            p += k;
            if (!raw)
                continue;
            char **v = &t->row[i][j];
            if (t->cols[j].type & 0x800) {
                if ((t->cols[j].type & 0xfff) == 0x900) {
                    *v = t->row[i][0];
                    continue;
                }
                CHECK(raw < db->nstrings && db->strings[raw]);
                *v = db->strings[raw];
            } else {
                *v = ms_space(db, 16);
                CHECK(*v);
                snprintf(*v, 16, "%d", k == 4 ? (int32_t)(raw ^ 0x80000000u) : (int)raw - 32768);
            }
        }
    return true;
}
bool ms_parse(MDatabase *db, const Byte *b, size_t n) {
    CHECK(compound(db, b, n) && strings(db) && summary(db));
    MColumn tables[] = {{"Name", 0x2d40}},
            columns[] = {{"Table", 0x2d40}, {"Number", 0x2502}, {"Name", 0xd40}, {"Type", 0x502}};
    MTable a = {.name = "_Tables", .count = 1, .cols = tables}, d = {.name = "_Columns", .count = 4, .cols = columns};
    CHECK(ms_stream(db, a.name, true).data && ms_stream(db, d.name, true).data && rows(db, &a) && rows(db, &d) &&
          a.rows <= 2048 && d.rows <= 64 * a.rows);
    db->tables = ms_space(db, (a.rows + 3) * sizeof(MTable));
    CHECK(db->tables);
    a.cols = ms_space(db, sizeof tables);
    d.cols = ms_space(db, sizeof columns);
    CHECK(a.cols && d.cols);
    memcpy(a.cols, tables, sizeof tables);
    memcpy(d.cols, columns, sizeof columns);
    db->tables[db->nt++] = a;
    db->tables[db->nt++] = d;
    for (int i = 0; i < a.rows; i++) {
        char *name = a.row[i][0];
        CHECK(name && *name && strlen(name) <= 128 && !ms_table(db, name));
        MTable *t = &db->tables[db->nt++];
        t->name = name;
        t->cols = ms_space(db, 64 * sizeof(MColumn));
        CHECK(t->cols);
    }
    for (int i = 0; i < d.rows; i++) {
        char **r = d.row[i];
        CHECK(r[0] && r[1] && r[2] && r[3]);
        MTable *t = ms_table(db, r[0]);
        int j = atoi(r[1]);
        CHECK(t && t >= db->tables + 2 && j >= 1 && j <= 64 && !t->cols[j - 1].name);
        t->cols[j - 1] = (MColumn){r[2], (unsigned short)atoi(r[3])};
        if (j > t->count)
            t->count = j;
    }
    for (int i = 2; i < db->nt; i++)
        CHECK(rows(db, &db->tables[i]));
    MTable *t = &db->tables[db->nt++];
    t->name = "_Streams";
    t->count = 2;
    t->cols = ms_space(db, 2 * sizeof(MColumn));
    t->row = ms_space(db, db->ns * sizeof(char **));
    CHECK(t->cols && t->row);
    t->cols[0] = (MColumn){"Name", 0x2d3e};
    t->cols[1] = (MColumn){"Data", 0x900};
    for (int i = 0; i < db->ns; i++)
        if (!db->streams[i].table) {
            char **r = ms_space(db, 2 * sizeof(char *));
            CHECK(r);
            r[0] = r[1] = db->streams[i].name;
            t->row[t->rows++] = r;
        }
    return true;
}

// Ghép các mảnh CFDATA trước khi đưa vào bộ giải nén chung.
extern Byte *ms_cab_folder(const Byte *, size_t, Word, Word *);
static const char *cab_name(MBlob b, size_t *at) {
    if (*at >= b.size)
        return NULL;
    Byte *p = b.data + *at, *end = memchr(p, 0, b.size - *at);
    if (!end)
        return NULL;
    *at = (size_t)(end - b.data) + 1;
    return (char *)p;
}
static Word checksum(const Byte *p, size_t n) {
    Word v = 0, tail = 0;
    while (n >= 4) {
        v ^= four(p);
        p += 4;
        n -= 4;
    }
    while (n--)
        tail = (tail << 8) | *p++;
    return v ^ tail;
}
static bool extract(MDatabase *db, MBlob b, const char *name, MCabNext next, void *ctx, MBlob *out, Byte **buffer) {
    size_t len = 44, cap = 0, part = 0, total = 0, offset = 0, size = 0;
    Word set = 0, index = 0, comp = 0, blocks = 0;
    bool started = false;
    for (int volume = 0; volume < 128; volume++) {
        Byte *p = b.data;
        CHECK(p && b.size >= 36 && !memcmp(p, "MSCF", 4) && four(p + 8) <= b.size && four(p + 8) >= 36);
        b.size = four(p + 8);
        if (!volume) {
            set = two(p + 32);
            index = two(p + 34);
        }
        CHECK(set == two(p + 32) && index++ == two(p + 34));
        Word flags = two(p + 30), folders = two(p + 26), files = two(p + 28);
        size_t at = 36, fr = 0, dr = 0, fp = four(p + 16);
        if (flags & 4) {
            CHECK(b.size >= 40);
            at = 40 + two(p + 36);
            fr = p[38];
            dr = p[39];
        }
        if (flags & 1) {
            CHECK(cab_name(b, &at) && cab_name(b, &at));
        }
        const char *more = NULL;
        if (flags & 2) {
            more = cab_name(b, &at);
            CHECK(more && cab_name(b, &at) && !strpbrk(more, "\\/:") && strcmp(more, ".."));
        }
        CHECK(folders && at + folders * (8 + fr) <= fp && fp <= b.size);
        int folder = -1;
        bool split = false;
        for (Word i = 0; i < files; i++) {
            CHECK(b.size - fp >= 16);
            Byte *entry = p + fp;
            fp += 16;
            const char *s = cab_name(b, &fp);
            CHECK(s);
            if (strcasecmp(s, name))
                continue;
            Word f = two(entry + 8);
            if (!started) {
                CHECK(f != 0xfffd && f != 0xffff);
                offset = four(entry + 4);
                size = four(entry);
                started = true;
            }
            split = f == 0xfffe || f == 0xffff;
            folder = f == 0xfffe ? folders - 1 : f >= 0xfffd ? 0 : f;
            CHECK((unsigned)folder < folders);
            break;
        }
        if (folder >= 0) {
            Byte *q = p + at + folder * (8 + fr);
            size_t pos = four(q);
            if (len == 44)
                comp = two(q + 6);
            CHECK(comp == two(q + 6) && pos <= b.size);
            for (Word i = 0; i < two(q + 4); i++) {
                CHECK(b.size - pos >= 8 + dr);
                size_t bytes = two(p + pos + 4), raw = two(p + pos + 6);
                Word sum = four(p + pos);
                pos += 8 + dr;
                CHECK(bytes <= b.size - pos && raw <= 32768 && part + bytes <= 65535 && len + bytes + 8 <= LIMIT &&
                      total + raw <= LIMIT);
                CHECK(!sum || sum == checksum(p + pos - dr - 4, bytes + dr + 4));
                if (len + bytes + 8 > cap) {
                    cap = (len + bytes + 8) * 3 / 2;
                    Byte *tmp = realloc(*buffer, cap);
                    CHECK(tmp);
                    *buffer = tmp;
                }
                if (!part) {
                    memset(*buffer + len, 0, 8);
                    len += 8;
                }
                memcpy(*buffer + len, p + pos, bytes);
                pos += bytes;
                len += bytes;
                part += bytes;
                if (raw) {
                    put(*buffer + len - part - 4, (Word)(part | (raw << 16)));
                    part = 0;
                    total += raw;
                    blocks++;
                    CHECK(blocks <= 16384);
                }
            }
            if (!split) {
                CHECK(!part && blocks && offset <= total && size <= total - offset);
                Byte *buf = *buffer;
                memset(buf, 0, 44);
                put(buf + 36, 44);
                put(buf + 40, blocks | (comp << 16));
                Word got = 0;
                Byte *data = ms_cab_folder(buf, len, 0, &got);
                CHECK(data);
                if (got == total) {
                    out->data = ms_space(db, size);
                    if (out->data)
                        memcpy(out->data, data + offset, size);
                    out->size = size;
                }
                free(data);
                return out->data != NULL;
            }
        } else if (started)
            return false;
        CHECK(more && next);
        b = next(ctx, more);
    }
    return false;
}
bool ms_cab(MDatabase *db, MBlob b, const char *name, MCabNext next, void *ctx, MBlob *out) {
    Byte *buf = NULL;
    *out = (MBlob){0};
    bool ok = extract(db, b, name, next, ctx, out, &buf);
    free(buf);
    return ok;
}

typedef Byte u8;
typedef uint16_t u16;
typedef Word u32;
typedef uint64_t u64;
typedef int32_t i32;
#define rd2 two
#define rd4 four
#define wr4 put
typedef struct {
    const u8 *p, *e;
    u64 bits;
    int n;
    bool bad;
} Bz; // deflate: bit thấp trước
static u32 bz(Bz *b, int k) {
    while (b->n < k) {
        b->bits |= (u64)(b->p < b->e ? *b->p : 0) << b->n;
        if (b->p < b->e)
            b->p++;
        else
            b->bad = true;
        b->n += 8;
    }
    u32 v = (u32)(b->bits & ((1ull << k) - 1));
    b->bits >>= k;
    b->n -= k;
    return v;
}
typedef struct {
    u16 cnt[16], sym[288];
} Hf;
static bool hf_make(Hf *h, const u8 *len, int n) {
    u16 off[16];
    memset(h->cnt, 0, sizeof h->cnt);
    for (int i = 0; i < n; i++)
        h->cnt[len[i]]++;
    h->cnt[0] = 0;
    int left = 1;
    for (int i = 1; i < 16; i++) {
        left = left * 2 - h->cnt[i];
        if (left < 0)
            return false;
    }
    off[1] = 0;
    for (int i = 1; i < 15; i++)
        off[i + 1] = (u16)(off[i] + h->cnt[i]);
    for (int i = 0; i < n; i++)
        if (len[i])
            h->sym[off[len[i]]++] = (u16)i;
    return true;
}
static int hf_get(Bz *b, const Hf *h) {
    int code = 0, first = 0, at = 0;
    for (int i = 1; i < 16; i++) {
        code |= (int)bz(b, 1);
        int k = h->cnt[i];
        if (code - k < first)
            return h->sym[at + code - first];
        at += k;
        first = (first + k) << 1;
        code <<= 1;
    }
    return -1;
}
static bool inflate_block(const u8 *in, u32 n, u8 *base, u8 *out, u32 want) { // base..out là 32 KB đã giải trước đó
    static const u16 lb[] = {3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
                             31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258},
                     db[] = {1,   2,   3,   4,   5,   7,    9,    13,   17,   25,   33,   49,   65,    97,    129,
                             193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
    static const u8 lx[] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0},
                    ord[] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
    Bz b = {in, in + n, 0, 0, false};
    u8 *o = out, *end = out + want;
    Hf l, d;
    for (;;) {
        u32 last = bz(&b, 1), type = bz(&b, 2);
        u8 len[320] = {0};
        if (type == 3)
            return false;
        if (!type) {
            bz(&b, b.n & 7);
            u32 k = bz(&b, 16), nk = bz(&b, 16);
            if ((k ^ 0xffff) != nk || k > (u32)(end - o))
                return false;
            while (k--)
                *o++ = (u8)bz(&b, 8);
        } else {
            if (type == 1) {
                for (int i = 0; i < 288; i++)
                    len[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
                hf_make(&l, len, 288);
                memset(len, 5, 30);
                hf_make(&d, len, 30);
            } else {
                int nl = (int)bz(&b, 5) + 257, nd = (int)bz(&b, 5) + 1, nc = (int)bz(&b, 4) + 4, i = 0;
                if (nl > 286 || nd > 30)
                    return false;
                for (; i < nc; i++)
                    len[ord[i]] = (u8)bz(&b, 3);
                if (!hf_make(&l, len, 19))
                    return false;
                u8 t[320];
                for (i = 0; i < nl + nd;) {
                    int s = hf_get(&b, &l);
                    if (s < 0)
                        return false;
                    if (s < 16)
                        t[i++] = (u8)s;
                    else {
                        int rep, v = 0;
                        if (s == 16) {
                            if (!i)
                                return false;
                            v = t[i - 1];
                            rep = 3 + (int)bz(&b, 2);
                        } else
                            rep = s == 17 ? 3 + (int)bz(&b, 3) : 11 + (int)bz(&b, 7);
                        if (i + rep > nl + nd)
                            return false;
                        while (rep--)
                            t[i++] = (u8)v;
                    }
                }
                if (!hf_make(&l, t, nl) || !hf_make(&d, t + nl, nd))
                    return false;
            }
            for (;;) {
                int s = hf_get(&b, &l);
                if (s < 0 || b.bad)
                    return false;
                if (s < 256) {
                    if (o >= end)
                        return false;
                    *o++ = (u8)s;
                    continue;
                }
                if (s == 256)
                    break;
                s -= 257;
                if (s > 28)
                    return false;
                u32 k = lb[s] + bz(&b, lx[s]);
                int q = hf_get(&b, &d);
                if (q < 0 || q > 29)
                    return false;
                u32 far = db[q] + bz(&b, q < 2 ? 0 : q / 2 - 1);
                if (far > (u32)(o - base) || k > (u32)(end - o))
                    return false;
                while (k--) {
                    *o = *(o - far);
                    o++;
                }
            }
        }
        if (b.bad)
            return false;
        if (last)
            return o == end;
    }
}
// LZX của cabinet: cửa sổ 2^15..2^21, bit cao trước theo từng từ 16 bit
typedef struct {
    u8 *win;
    u32 size, pos;
    u32 r[3];
    int slots;
    bool head, e8;
    u32 e8size, left, type;
    u8 ml[656], ll[249], al[8];
    i32 done;
} Lzx;
typedef struct {
    const u8 *p, *e;
    u32 bits;
    int n;
    bool bad;
} Bx;
static void bx_fill(Bx *b, int k) {
    while (b->n < k) {
        u32 v = b->e - b->p >= 2 ? rd2(b->p) : 0;
        if (b->e - b->p >= 2)
            b->p += 2;
        else
            b->bad = true;
        b->bits |= v << (16 - b->n);
        b->n += 16;
    }
}
static u32 bx(Bx *b, int k) {
    if (!k)
        return 0;
    if (k > 16) {
        u32 h = bx(b, k - 16);
        return h << 16 | bx(b, 16);
    }
    bx_fill(b, k);
    u32 v = b->bits >> (32 - k);
    b->bits <<= k;
    b->n -= k;
    return v;
}
typedef struct {
    u16 cnt[17], sym[656];
} Hx;
static bool hx_make(Hx *h, const u8 *len, int n) {
    u32 off[18];
    memset(h->cnt, 0, sizeof h->cnt);
    for (int i = 0; i < n; i++)
        h->cnt[len[i]]++;
    h->cnt[0] = 0;
    off[1] = 0;
    for (int i = 1; i < 17; i++)
        off[i + 1] = off[i] + h->cnt[i];
    for (int i = 0; i < n; i++)
        if (len[i])
            h->sym[off[len[i]]++] = (u16)i;
    int left = 1;
    for (int i = 1; i < 17; i++) {
        left = left * 2 - h->cnt[i];
        if (left < 0)
            return false;
    }
    return true;
}
static int hx_get(Bx *b, const Hx *h) {
    int code = 0, first = 0, at = 0;
    for (int i = 1; i < 17; i++) {
        code |= (int)bx(b, 1);
        int k = h->cnt[i];
        if (code - k < first)
            return h->sym[at + code - first];
        at += k;
        first = (first + k) << 1;
        code <<= 1;
    }
    return -1;
}
static bool lzx_lens(Bx *b, u8 *len, int from, int to) {
    u8 pl[20];
    Hx h;
    for (int i = 0; i < 20; i++)
        pl[i] = (u8)bx(b, 4);
    if (!hx_make(&h, pl, 20))
        return false;
    for (int i = from; i < to;) {
        int s = hx_get(b, &h), rep = 1, v;
        if (s < 0)
            return false;
        if (s == 17) {
            rep = 4 + (int)bx(b, 4);
            v = 0;
        } else if (s == 18) {
            rep = 20 + (int)bx(b, 5);
            v = 0;
        } else if (s == 19) {
            rep = 4 + (int)bx(b, 1);
            s = hx_get(b, &h);
            if (s < 0 || s > 16)
                return false;
            v = (len[i] - s + 17) % 17;
        } else
            v = (len[i] - s + 17) % 17;
        if (i + rep > to)
            return false;
        while (rep--)
            len[i++] = (u8)v;
    }
    return true;
}
static bool lzx_frame(Lzx *z, const u8 *in, u32 n, u8 *out, u32 want) {
    Bx b = {in, in + n, 0, 0, false};
    u32 start = z->pos, got = 0, mask = z->size - 1;
    Hx mem[3], *m = mem, *l = mem + 1, *a = mem + 2;
    bool ok = false;
    if (!z->head) {
        z->head = true;
        if (bx(&b, 1)) {
            z->e8 = true;
            z->e8size = bx(&b, 16) << 16;
            z->e8size |= bx(&b, 16);
        }
    }
    if (z->left) {
        if (!hx_make(m, z->ml, 256 + 8 * z->slots) || !hx_make(l, z->ll, 249) || !hx_make(a, z->al, 8))
            goto out;
    }
    while (got < want) {
        if (!z->left) {
            z->type = bx(&b, 3);
            z->left = bx(&b, 24);
            if (b.bad || !z->left || z->type < 1 || z->type > 3)
                goto out;
            if (z->type == 2)
                for (int i = 0; i < 8; i++)
                    z->al[i] = (u8)bx(&b, 3);
            if (z->type != 3) {
                if (!lzx_lens(&b, z->ml, 0, 256) || !lzx_lens(&b, z->ml, 256, 256 + 8 * z->slots) ||
                    !lzx_lens(&b, z->ll, 0, 249))
                    goto out;
                if (!hx_make(m, z->ml, 256 + 8 * z->slots) || !hx_make(l, z->ll, 249) || !hx_make(a, z->al, 8))
                    goto out;
            } else {
                if (b.n >= 16)
                    b.p -= 2 * (b.n / 16);
                if (b.n % 16 == 0 && b.n < 16) {
                    if (b.e - b.p < 2)
                        goto out;
                    b.p += 2;
                }
                b.bits = 0;
                b.n = 0;
                if (b.e - b.p < 12)
                    goto out;
                for (int i = 0; i < 3; i++, b.p += 4)
                    z->r[i] = rd4(b.p);
            }
        }
        if (z->type == 3) {
            u32 k = z->left < want - got ? z->left : want - got;
            if ((u64)(b.e - b.p) < k)
                goto out;
            for (u32 i = 0; i < k; i++)
                z->win[(z->pos + i) & mask] = b.p[i];
            b.p += k;
            z->pos += k;
            got += k;
            z->left -= k;
            if (!z->left && (k & 1) && b.p < b.e)
                b.p++;
            continue;
        }
        int s = hx_get(&b, m);
        if (s < 0 || b.bad)
            goto out;
        if (s < 256) {
            z->win[z->pos++ & mask] = (u8)s;
            got++;
            z->left--;
            continue;
        }
        s -= 256;
        u32 k = s & 7, slot = (u32)s >> 3, far;
        if (k == 7) {
            int q = hx_get(&b, l);
            if (q < 0)
                goto out;
            k += (u32)q;
        }
        k += 2;
        if (slot < 3) {
            far = z->r[slot];
            z->r[slot] = z->r[0];
            z->r[0] = far;
        } else {
            u32 ex = slot < 4 ? 0 : slot >= 36 ? 17 : slot / 2 - 1, base = 0;
            for (u32 i = 0; i < slot; i++)
                base += 1u << (i < 4 ? 0 : i >= 36 ? 17 : i / 2 - 1);
            u32 v;
            if (z->type == 2 && ex >= 3) {
                v = bx(&b, (int)ex - 3) << 3;
                int q = hx_get(&b, a);
                if (q < 0)
                    goto out;
                v += (u32)q;
            } else
                v = bx(&b, (int)ex);
            far = base + v - 2;
            z->r[2] = z->r[1];
            z->r[1] = z->r[0];
            z->r[0] = far;
        }
        if (k > want - got || k > z->left || far > z->size || !far)
            goto out;
        for (u32 i = 0; i < k; i++, z->pos++)
            z->win[z->pos & mask] = z->win[(z->pos - far) & mask];
        got += k;
        z->left -= k;
    }
    for (u32 i = 0; i < want; i++)
        out[i] = z->win[(start + i) & mask];
    if (z->e8 && z->e8size && z->done < 0x40000000 && want > 10)
        for (u32 i = 0; i < want - 10; i++)
            if (out[i] == 0xE8) {
                i32 at = z->done + (i32)i, v = (i32)rd4(out + i + 1);
                if (v >= -at && v < (i32)z->e8size)
                    wr4(out + i + 1, (u32)(v >= 0 ? (u32)v - at : (u32)v + z->e8size));
                i += 4;
            }
    z->done += (i32)want;
    ok = true;
out:
    return ok && !b.bad;
}
// mỗi lần giải một thư mục nén (folder) trọn vẹn ra bộ nhớ
u8 *ms_cab_folder(const u8 *b, size_t n, u32 f, u32 *out_n) {
    if (n < 36 || n > LIMIT || f > 65535)
        return NULL;
    size_t at = 36, fl = rd2(b + 30), hr = 0, fr = 0, dr = 0;
    if (fl & 4) {
        if (n < 40)
            return NULL;
        hr = rd2(b + 36);
        fr = b[38];
        dr = b[39];
        at = 40 + hr;
    }
    for (int i = 0; i < ((fl & 1 ? 2 : 0) + (fl & 2 ? 2 : 0)); i++) {
        while (at < n && b[at])
            at++;
        at++;
    }
    at += f * (8 + fr);
    if (at + 8 > n)
        return NULL;
    size_t d = rd4(b + at), blocks = rd2(b + at + 4), comp = rd2(b + at + 6);
    u8 *o = malloc(32768ull + blocks * 32768ull + 1);
    u32 k = 0;
    if (!o)
        return NULL;
    Lzx *z = NULL;
    bool ok = (comp & 15) < 2 || (comp & 15) == 3;
    if ((comp & 15) == 3) {
        u32 wb = comp >> 8 & 31;
        if (wb < 15 || wb > 21)
            ok = false;
        else {
            z = calloc(1, sizeof *z);
            if (!z) {
                free(o);
                return NULL;
            }
            z->size = 1u << wb;
            z->win = calloc(1, z->size);
            if (!z->win)
                ok = false;
            z->r[0] = z->r[1] = z->r[2] = 1;
            static const u8 sl[] = {30, 32, 34, 36, 38, 42, 50};
            z->slots = sl[wb - 15];
        }
    }
    for (u32 i = 0; ok && i < blocks; i++) {
        if (d + 8 > n) {
            ok = false;
            break;
        }
        u32 c = rd2(b + d + 4), u = rd2(b + d + 6);
        d += 8 + dr;
        if (d + c > n || u > 32768) {
            ok = false;
            break;
        }
        u8 *w = o + k;
        if (!(comp & 15)) {
            if (c != u)
                ok = false;
            else
                memcpy(w, b + d, u);
        } else if (z)
            ok = lzx_frame(z, b + d, c, w, u);
        else
            ok = c > 2 && b[d] == 'C' && b[d + 1] == 'K' &&
                 inflate_block(b + d + 2, c - 2, k > 32768 ? w - 32768 : o, w, u);
        d += c;
        k += u;
    }
    if (z) {
        if (z->left)
            ok = false;
        free(z->win);
        free(z);
    }
    if (!ok) {
        free(o);
        return NULL;
    }
    *out_n = k;
    return o;
}

// MST l?u t?ng b?n ghi theo h?ng. Ch? c?ng b? b?ng m?i khi ??c xong to?n b?.
static bool transform_rows(MDatabase *db, MDatabase *mst, MTable *t, MBlob b, unsigned flags) {
    size_t pos = 0, cap = t->rows;
    char ***rows = ms_space(db, cap * sizeof *rows);
    CHECK(rows && t->count > 0 && t->count <= 64);
    memcpy(rows, t->row, cap * sizeof *rows);
    t->row = rows;
    while (pos < b.size) {
        CHECK(b.size - pos >= 2);
        unsigned mask = two(b.data + pos), count = mask >> 8;
        pos += 2;
        bool full = mask & 1, keys = false;
        CHECK(full ? count && count <= (unsigned)t->count : (t->count >= 16 || !(mask >> t->count)));
        char **row = ms_space(db, t->count * sizeof *row);
        CHECK(row);
        bool present[64] = {0};
        for (int j = 0; j < t->count; j++) {
            unsigned type = t->cols[j].type;
            bool key = type & 0x2000;
            keys |= key;
            if (!(present[j] = full ? (unsigned)j < count : key || (j < 16 && (mask & (1u << j))))) {
                CHECK(!key);
                continue;
            }
            CHECK((type & 0xfff) != 0x900);
            unsigned n = type & 0x800 ? mst->width : (type & 255) == 4 ? 4 : 2;
            CHECK(n >= 2 && n <= b.size - pos);
            Byte *p = b.data + pos;
            Word raw = n == 4 ? four(p) : two(p) + (n == 3 ? p[2] * 65536u : 0);
            pos += n;
            if (!raw) {
                CHECK(!key);
                continue;
            }
            if (type & 0x800) {
                CHECK(raw < mst->nstrings && mst->strings[raw]);
                row[j] = ms_copy(db, mst->strings[raw]);
            } else {
                row[j] = ms_space(db, 16);
                CHECK(row[j]);
                snprintf(row[j], 16, "%d", n == 4 ? (int32_t)(raw ^ 0x80000000u) : (int)raw - 32768);
            }
            CHECK(row[j]);
        }
        CHECK(keys);
        int i = 0;
        for (; i < t->rows; i++) {
            int j = 0;
            for (; j < t->count; j++)
                if ((t->cols[j].type & 0x2000) && (!rows[i][j] || strcmp(row[j], rows[i][j])))
                    break;
            if (j == t->count) break;
        }
        if (!mask) {
            if (i == t->rows) { CHECK(flags & 2); continue; }
            --t->rows;
            memmove(rows+i, rows+i+1, (t->rows-i)*sizeof *rows);
        } else if (i < t->rows) {
            CHECK(!full || (flags & 1));
            for (int j = 0; j < t->count; j++)
                if (!present[j]) row[j] = rows[i][j];
            rows[i] = row;
        } else {
            CHECK(full || (flags & 16));
            if ((size_t)i == cap) {
                CHECK(cap < 1000000);
                cap = 2 * cap + 1;
                t->row = ms_space(db, cap * sizeof *rows);
                CHECK(t->row);
                memcpy(t->row, rows, i * sizeof *rows);
                rows = t->row;
            }
            rows[t->rows++] = row;
        }
    }
    return true;
}
static bool transform_apply(MDatabase *db, MDatabase *mst, unsigned flags) {
    MDatabase copy = *db;
    copy.tables = ms_space(db, db->nt * sizeof(MTable));
    CHECK(copy.tables);
    memcpy(copy.tables, db->tables, db->nt * sizeof(MTable));
    for (int i = 0; i < mst->ns; i++) {
        MStream *s = mst->streams+i;
        if (!s->blob.size || !strcmp(s->name, "_StringPool") || !strcmp(s->name, "_StringData") ||
            !strcmp(s->name, "\005SummaryInformation")) continue;
        MTable *t = ms_table(&copy, s->name);
        CHECK(s->table && t && t >= copy.tables+2 && strcmp(s->name, "_Streams"));
        CHECK(transform_rows(db, mst, t, s->blob, flags));
    }
    memcpy(db->tables, copy.tables, db->nt * sizeof(MTable));
    return true;
}
bool ms_transform(MDatabase *db, MBlob b, unsigned flags) {
    MDatabase mst = {0};
    bool ok = compound(&mst, b.data, b.size) && strings(&mst) && transform_apply(db, &mst, flags);
    ms_clear(&mst);
    return ok;
}
