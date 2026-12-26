#pragma once
#include "nt_them_nhan2.h"
#include "nt_msi_goi.h"
#include <ctype.h>
#define MS(n) {"msi", #n, f_##n, NULL},
#define MS2(n) MS(n##A) MS(n##W)
#define EQ(x, y) (!strcasecmp((x), (y)))
#define NZ(x) ((x) ? (x) : "")
typedef struct {
    char *s;
    MBlob blob;
    size_t pos;
    bool number;
} Field;
typedef struct {
    int n;
    Field *f;
} Record;
typedef struct {
    MDatabase mem;
    char path[2048];
    bool writable;
    void *session;
} Package;
enum { DB = 1, SESSION, VIEW, RECORD, SUMMARY };
typedef struct MHandle {
    Obj obj;
    int kind;
    struct MHandle *parent;
    Package *pkg;
    MDatabase arena;
    Record rec;
    char *sql;
    int count, pos;
    Record *results;
} MHandle;
MHandle *ms_new(int kind, MHandle *parent);
MHandle *ms_get(u32 h, int kind);
u32 ms_publish(MHandle *, u32 *);
u32 ms_open(const char *, int, MHandle **);
u32 ms_output(const char *, bool, u64, u32 *);
MBlob ms_file(MDatabase *, const char *);
void ms_finish(Package *);
static inline void ms_release(MHandle **h) {
    if (*h)
        obj_put(&(*h)->obj);
}
#define HOLD(v, h, k) MHandle *v __attribute__((cleanup(ms_release))) = ms_get(h, k)
#define GET(k)                                                                                                       \
    HOLD(h, U32(0), k);                                                                                              \
    if (!h)                                                                                                          \
    return 6
static inline const char *cell(MTable *t, int i, int j) {
    if (!t || i < 0 || i >= t->rows || j < 0 || j >= t->count)
        return "";
    return NZ(t->row[i][j]);
}
static inline int lookup(MTable *t, const char *s) {
    for (int i = 0; t && i < t->rows; i++)
        if (!strcmp(cell(t, i, 0), s))
            return i;
    return -1;
}
typedef const char *(*MResolve)(void *, const char *);
int ms_condition(const char *, MResolve, void *);
