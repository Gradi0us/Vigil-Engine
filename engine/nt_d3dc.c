// d3dcompiler_47.dll của engine: HLSL -> DXBC mức 4.0 tới 5.1, cùng phần đọc lại (reflection) và các hàm làm việc với blob.
// Đường đi: chữ -> tiền xử lý -> chuỗi từ -> cây cú pháp đã kiểm kiểu -> lệnh SM5 trên thanh ghi ảo (inline mọi hàm, tính sẵn hằng) -> dọn -> cấp thanh ghi -> token -> hộp DXBC.
#include "d3d.h"
#include "toi_uu.h"
extern _Atomic u8 vg_opt[OPT_COUNT] __attribute__((weak)); extern _Atomic u64 vg_opt_hits[OPT_COUNT] __attribute__((weak)), vg_opt_gain[OPT_COUNT] __attribute__((weak)); // vài phép thử dùng riêng tệp này
#pragma GCC diagnostic ignored "-Wmisleading-indentation" // nhiều câu ngắn chung dòng
#include <ctype.h>
#include <math.h>
#include <setjmp.h>
#include <stdarg.h>
#include <strings.h>

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))

// ======== vùng nhớ và lỗi ========
typedef struct Blk { struct Blk *next; size_t used, cap; } Blk;
typedef struct { char *s; size_t n, cap; } Buf;
static void buf_put(Buf *b, const void *p, size_t n) {
    if (b->n + n + 1 > b->cap) { size_t cap = (b->cap + n + 64) * 2; char *s = realloc(b->s, cap); if (!s) return; b->s = s; b->cap = cap; }
    if (p) memcpy(b->s + b->n, p, n); else memset(b->s + b->n, 0, n);
    b->n += n; b->s[b->n] = 0;
}
static void buf_u32(Buf *b, u32 v) { buf_put(b, &v, 4); }
static void buf_str(Buf *b, const char *s) { buf_put(b, s, strlen(s)); }
static void buf_fmt(Buf *b, const char *f, ...) { char t[1024]; va_list a; va_start(a, f); int n = vsnprintf(t, sizeof t, f, a); va_end(a); if (n > 0) buf_put(b, t, (size_t)n < sizeof t ? (size_t)n : sizeof t - 1); }

enum { TK_EOF, TK_NL, TK_ID, TK_INT, TK_UINT, TK_FLOAT, TK_STR, TK_P, TK_BAD };
typedef struct { u8 k; bool sp, bol, noexp; int n; const char *s, *file; int line, col; u32 u; } Tok; // u: số (float thì là bit), hoặc mã dấu
#define P2(a, b) ((u32)(a) | (u32)(b) << 8)
#define P3(a, b, c) ((u32)(a) | (u32)(b) << 8 | (u32)(c) << 16)
typedef struct Macro { struct Macro *next; const char *name; int np; const char **par; Tok *body; int nb; int off; bool gone; } Macro; // np = -1: không có ngoặc
typedef struct Src { struct Src *up; const char *p, *end, *ls, *file, *dir; int line; bool bol; int conds; void *guest; } Src;
typedef struct List { struct List *up; Tok *t; int i, n; Macro *m; bool barrier; } List;
typedef struct { bool on, was, els; } Cond;

typedef struct Type Type; typedef struct Var Var; typedef struct Func Func; typedef struct Expr Expr; typedef struct Stmt Stmt; typedef struct Sym Sym;
typedef struct Ins Ins; typedef struct Slot Slot; typedef struct Sig Sig;
typedef struct Cc {
    jmp_buf jb; Blk *mem; Buf msg; int errors, depth, warns; u32 flags, hr; // hr: mã lỗi riêng, 0 là E_FAIL
    const char *space; Type *owner; Var *self;                 // namespace và lớp đang đọc
    // tiền xử lý
    Macro *mac[256]; Src *src; List *list; Cond cond[64]; int nc; bool skip; int incs; void *inc; const char *main_file; bool rowm;
    Tok *tok; int nt, ct, at;
    // tên và cây
    Sym *sym[256]; int scope; Var **glob; int ng, cg; Func **funcs; int nf, cf; struct Cb *cbs[64]; int ncb; Func *cur; int loops, switches;
    int kind, major, minor; bool compat, doubles;           // kind: SH_VS...
    // sinh mã
    Slot *slot; int ns, cs; Ins *ins; int ni, ci; struct Log *log; int nl, cl; int *bpar, nb, cb, blk; struct Frame *frame; bool fail; u32 *icb; int nicb; bool dead;
    Sig *in, *out, *pc; int nin, nout, npc; const Tok *where; struct Inl *inl; int nest; int steps;
    u32 group[3]; bool early, used_deriv; u32 gs_max, gs_prim, gs_top, gs_inst; const char *domain, *part, *topo, *pcf; u32 cps, icps; float maxtess; int nxt;
    int phase; int phase_at[8]; u8 phase_kind[8]; bool nonuni; struct Fx *fx; // fx: đang biên dịch tệp hiệu ứng
   
} Cc;
static __thread Cc *cc;

static void *al(size_t n) {
    n = (n + 15) & ~(size_t)15; Blk *b = cc->mem;
    if (!b || b->used + n > b->cap) { size_t cap = n > 262144 ? n : 262144; b = calloc(1, sizeof(Blk) + 16 + cap); if (!b) longjmp(cc->jb, 2); b->cap = cap; b->next = cc->mem; cc->mem = b; }
    void *p = (char *)(((uintptr_t)(b + 1) + 15) & ~(uintptr_t)15) + b->used; b->used += n; return p;
}
#define NEW(T) ((T *)al(sizeof(T)))
static char *dupn(const char *s, size_t n) { char *p = al(n + 1); memcpy(p, s, n); return p; }
static char *fmts(const char *f, ...) { char t[512]; va_list a; va_start(a, f); int n = vsnprintf(t, sizeof t, f, a); va_end(a); return dupn(t, n < 0 ? 0 : (size_t)n < sizeof t ? (size_t)n : sizeof t - 1); }
// Mảng tự lớn trong vùng nhớ (bản cũ bỏ lại, cả vùng được giải phóng một lần)
static void *grow(void *p, int n, int *cap, size_t each) { if (n < *cap) return p; int c = *cap ? *cap * 2 : 32; void *q = al((size_t)c * each); if (n) memcpy(q, p, (size_t)n * each); *cap = c; return q; }

static void report(const Tok *t, const char *kind, int code, const char *f, va_list a) {
    char m[600]; vsnprintf(m, sizeof m, f, a);
    if (t && t->file) { if (t->n > 1) buf_fmt(&cc->msg, "%s(%d,%d-%d): ", t->file, t->line, t->col, t->col + t->n - 1); else buf_fmt(&cc->msg, "%s(%d,%d): ", t->file, t->line, t->col); }
    buf_fmt(&cc->msg, "%s X%04d: %s\n", kind, code, m);
}
static _Noreturn void err(const Tok *t, int code, const char *f, ...) { va_list a; va_start(a, f); report(t, "error", code, f, a); va_end(a); cc->errors++; longjmp(cc->jb, 1); }
#define err_hr(h, ...) do { cc->hr = (h); err(__VA_ARGS__); } while (0)
#define E_NOTIMPL_ 0x80004001u  // phép tính không có trong tập lệnh của đích
#define INVALID_CALL 0x8876086cu
#define INVALID_DATA 0x88760b59u
static void warn(const Tok *t, int code, const char *f, ...) { cc->warns++; if (cc->flags & 2 || cc->msg.n > 100000) return; va_list a; va_start(a, f); report(t, "warning", code, f, a); va_end(a); }

// ======== tách từ ========
static bool idc(int c) { return isalnum(c) || c == '_'; }
static Tok lex(Src *s) {
    Tok t = { .file = s->file, .bol = s->bol };
again:
    while (s->p < s->end && (*s->p == ' ' || *s->p == '\t' || *s->p == '\f' || *s->p == '\v' || *s->p == '\r')) { s->p++; t.sp = true; }
    if (s->p + 1 < s->end && s->p[0] == '/' && s->p[1] == '/') { while (s->p < s->end && *s->p != '\n') s->p++; }
    if (s->p + 1 < s->end && s->p[0] == '/' && s->p[1] == '*') {
        s->p += 2; while (s->p + 1 < s->end && !(s->p[0] == '*' && s->p[1] == '/')) { if (*s->p == '\n') { s->line++; s->ls = s->p + 1; } s->p++; }
        s->p = s->p + 2 < s->end ? s->p + 2 : s->end; t.sp = true; goto again;
    }
    t.s = s->p; t.line = s->line; t.col = (int)(s->p - s->ls) + 1;
    if (s->p >= s->end || !*s->p) { t.k = TK_EOF; return t; }
    const char *p = s->p; int c = (u8)*p; s->bol = false;
    if (c == '\n') { s->p++; s->line++; s->ls = s->p; s->bol = true; t.k = TK_NL; t.n = 1; return t; }
    if (isalpha(c) || c == '_') { while (p < s->end && idc((u8)*p)) p++; t.k = TK_ID; }
    else if (isdigit(c) || (c == '.' && p + 1 < s->end && isdigit((u8)p[1]))) {
        char num[128]; int n = 0; bool fl = false; t.k = TK_INT; u64 v = 0;
        if (c == '0' && p + 1 < s->end && (p[1] | 32) == 'x') { p += 2; while (p < s->end && isxdigit((u8)*p)) { v = v << 4 | (u32)(isdigit((u8)*p) ? *p - '0' : (*p | 32) - 'a' + 10); p++; } }
        else {
            while (p < s->end && n < 120 && (isdigit((u8)*p) || (*p == '.' && !fl) || ((*p | 32) == 'e' && p + 1 < s->end && (isdigit((u8)p[1]) || p[1] == '+' || p[1] == '-')))) {
                if (*p == '.') fl = true;
                if ((*p | 32) == 'e') { fl = true; num[n++] = *p++; if (p < s->end && (*p == '+' || *p == '-')) num[n++] = *p++; continue; }
                num[n++] = *p++;
            }
            num[n] = 0;
            if (p + 1 < s->end && p[0] == '#' && !strncmp(p, "#INF", 4 < s->end - p ? 4 : (size_t)(s->end - p))) { fl = true; strcpy(num, "inf"); p += 4; }
            if (!fl && p < s->end && ((*p | 32) == 'f' || (*p | 32) == 'h')) fl = true;
            if (!fl) v = strtoull(num, NULL, n > 1 && num[0] == '0' ? 8 : 10);
        }
        if (fl) { float f = strtof(num, NULL); memcpy(&t.u, &f, 4); t.k = TK_FLOAT; if (p < s->end && strchr("fFhHlL", *p)) p++; }
        else { t.u = (u32)v; while (p < s->end && (strchr("uUlL", *p) && *p)) { if ((*p | 32) == 'u') t.k = TK_UINT; p++; } if (v > 0x7fffffff && t.k == TK_INT) t.k = TK_UINT; }
        if (p < s->end && idc((u8)*p)) { while (p < s->end && idc((u8)*p)) p++; t.k = TK_BAD; }
    }
    else if (c == '"' || c == '\'') { p++; while (p < s->end && *p != c && *p != '\n') p += *p == '\\' && p + 1 < s->end ? 2 : 1; if (p < s->end && *p == c) p++; t.k = TK_STR; }
    else {
        static const char two[][3] = { "==", "!=", "<=", ">=", "&&", "||", "++", "--", "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^=", "<<", ">>", "::", "##" };
        t.k = TK_P; t.u = (u32)c; int n = 1; size_t left = (size_t)(s->end - p);
        if (left > 2 && (!strncmp(p, "<<=", 3) || !strncmp(p, ">>=", 3))) { t.u = P3(p[0], p[1], p[2]); n = 3; }
        else if (left > 1) for (size_t k = 0; k < COUNT(two); k++) if (p[0] == two[k][0] && p[1] == two[k][1]) { t.u = P2(p[0], p[1]); n = 2; break; }
        p += n;
    }
    t.n = (int)(p - s->p); s->p = p; return t;
}
static bool is(const Tok *t, const char *s) { return (size_t)t->n == strlen(s) && !memcmp(t->s, s, (size_t)t->n); }
static bool isp(const Tok *t, u32 p) { return t->k == TK_P && t->u == p; }
static u32 hash(const char *s, size_t n) { u32 h = 5381; while (n--) h = h * 33 ^ (u8)*s++; return h; }

// ======== tiền xử lý ========
static Macro *mac_find(const char *s, size_t n) { for (Macro *m = cc->mac[hash(s, n) & 255]; m; m = m->next) if (!m->gone && strlen(m->name) == n && !memcmp(m->name, s, n)) return m; return NULL; }
static Macro *mac_new(const char *s, size_t n) {
    Macro *o = mac_find(s, n); if (o) o->gone = true;
    Macro *m = NEW(Macro); m->name = dupn(s, n); m->np = -1; Macro **h = &cc->mac[hash(s, n) & 255]; m->next = *h; *h = m; return m;
}
static void src_push(const char *text, size_t n, const char *file, const char *dir, void *guest) {
    if (++cc->incs > 60) err(NULL, 1505, "include depth exceeds limit");
    Src *s = NEW(Src); char *o = al(n + 2); size_t w = 0; int hold = 0; // nối dòng bằng dấu \, giữ số dòng đúng
    if (n >= 3 && !memcmp(text, "\xef\xbb\xbf", 3)) { text += 3; n -= 3; }
    for (size_t i = 0; i < n; i++) {
        char c = text[i]; if (!c) break;
        if (c == '\\' && i + 1 < n && text[i + 1] == '\n') { i++; hold++; continue; }
        if (c == '\\' && i + 2 < n && text[i + 1] == '\r' && text[i + 2] == '\n') { i += 2; hold++; continue; }
        if (c == '\r') { if (i + 1 < n && text[i + 1] == '\n') continue; c = '\n'; }
        o[w++] = c; if (c == '\n' && hold) { char *q = al((size_t)hold + n + 2); memcpy(q, o, w); while (hold) { q[w++] = '\n'; hold--; } o = q; }
    }
    s->p = s->ls = o; s->end = o + w; s->file = file; s->dir = dir; s->line = 1; s->bol = true; s->conds = cc->nc; s->guest = guest; s->up = cc->src; cc->src = s;
}
static void list_push(Tok *t, int n, Macro *m, bool barrier) { List *l = NEW(List); l->t = t; l->n = n; l->m = m; l->barrier = barrier; l->up = cc->list; cc->list = l; if (m) m->off++; }
static void directive(Src *s);
static void include_close(Src *s) { if (s->guest && cc->inc) { u64 a[1] = { (u64)s->guest }; com_call(cc->inc, 1, 1, a); } }
static Tok pull(void) { // từ kế tiếp chưa mở macro
    for (;;) {
        List *l = cc->list;
        if (l) { if (l->i < l->n) return l->t[l->i++]; if (l->barrier) return (Tok){ .k = TK_EOF }; if (l->m) l->m->off--; cc->list = l->up; continue; }
        Src *s = cc->src; if (!s) return (Tok){ .k = TK_EOF };
        Tok t = lex(s);
        if (t.k == TK_NL) continue;
        if (t.k == TK_EOF) { if (cc->nc > s->conds) err_hr(INVALID_DATA, &t, 1507, "unexpected end of file, missing #endif"); if (!s->up) return t; include_close(s); cc->src = s->up; cc->incs--; continue; }
        if (t.bol && isp(&t, '#')) { directive(s); continue; }
        if (cc->skip) { while (s->p < s->end && *s->p != '\n' && !(s->p + 1 < s->end && s->p[0] == '/' && s->p[1] == '*')) s->p++; continue; }
        return t;
    }
}
static Tok expand(void);
static Tok *expand_list(Tok *in, int n, int *out) {
    list_push(in, n, NULL, true); List *mine = cc->list; Tok *o = NULL; int c = 0, k = 0;
    for (;;) { Tok t = expand(); if (t.k == TK_EOF) break; o = grow(o, k, &c, sizeof(Tok)); o[k++] = t; }
    cc->list = mine->up; *out = k; return o;
}
static Tok expand(void) { // từ kế tiếp đã mở macro
    for (;;) {
        Tok t = pull(); if (t.k != TK_ID || t.noexp) return t;
        if (++cc->steps > 20000000) err(&t, 1509, "macro expansion too large");
        Macro *m = mac_find(t.s, (size_t)t.n); if (!m) { if (is(&t, "__LINE__")) { t.k = TK_INT; t.u = (u32)t.line; t.s = fmts("%d", t.line); t.n = (int)strlen(t.s); } else if (is(&t, "__FILE__")) { t.k = TK_STR; t.s = fmts("\"%s\"", t.file); t.n = (int)strlen(t.s); } return t; }
        if (m->off) { t.noexp = true; return t; }
        Tok *body = m->body; int nb = m->nb;
        if (m->np >= 0) {
            Tok p = pull(); if (!isp(&p, '(')) { if (p.k != TK_EOF) { Tok *b = NEW(Tok); *b = p; list_push(b, 1, NULL, false); } t.noexp = true; return t; }
            Tok *arg[128]; int an[128], na = 0, depth = 0, cap = 0; arg[0] = NULL; an[0] = 0;
            for (;;) {
                Tok a = pull(); if (a.k == TK_EOF) err(&t, 1500, "unexpected end of file in macro expansion of '%s'", m->name);
                if (isp(&a, '(') || isp(&a, '[')) depth++;
                if (isp(&a, ')') && !depth) break;
                if (isp(&a, ')') || isp(&a, ']')) depth--;
                if (isp(&a, ',') && !depth) { if (++na >= 127) err(&t, 1502, "too many macro arguments"); arg[na] = NULL; an[na] = 0; cap = 0; continue; }
                arg[na] = grow(arg[na], an[na], &cap, sizeof(Tok)); arg[na][an[na]++] = a;
            }
            na++; if (m->np == 0 && na == 1 && !an[0]) na = 0;
            if (na != m->np) { if (na < m->np) err(&t, 1516, "not enough actual parameters for macro '%s'", m->name); else err(&t, 1502, "too many actual parameters for macro '%s'", m->name); }
            Tok *ex[128] = { 0 }; int en[128]; Tok *o = NULL; int n = 0, c = 0;
            for (int i = 0; i < nb; i++) {
                Tok b = m->body[i]; int pi = -1; bool str = isp(&b, '#') && i + 1 < nb; const Tok *q = str ? &m->body[i + 1] : &b;
                if (q->k == TK_ID) for (int k = 0; k < m->np; k++) if (is(q, m->par[k])) pi = k;
                if (str && pi >= 0) { Buf s = { 0 }; buf_str(&s, "\""); for (int k = 0; k < an[pi]; k++) { if (k && arg[pi][k].sp) buf_str(&s, " "); buf_put(&s, arg[pi][k].s, (size_t)arg[pi][k].n); } buf_str(&s, "\""); b.k = TK_STR; b.s = dupn(s.s, s.n); b.n = (int)s.n; free(s.s); o = grow(o, n, &c, sizeof(Tok)); o[n++] = b; i++; continue; }
                if (pi < 0) { o = grow(o, n, &c, sizeof(Tok)); o[n++] = b; continue; }
                bool paste = (i + 1 < nb && isp(&m->body[i + 1], P2('#', '#'))) || (i && isp(&m->body[i - 1], P2('#', '#')));
                if (!paste && !ex[pi]) ex[pi] = expand_list(arg[pi], an[pi], &en[pi]);
                const Tok *f = paste ? arg[pi] : ex[pi]; int fn = paste ? an[pi] : en[pi];
                if (!fn && paste) { o = grow(o, n, &c, sizeof(Tok)); o[n++] = (Tok){ .k = TK_NL }; } // chỗ trống để dán ## vẫn đúng
                for (int k = 0; k < fn; k++) { o = grow(o, n, &c, sizeof(Tok)); o[n] = f[k]; if (!k) o[n].sp = b.sp; n++; }
            }
            body = o; nb = n;
        }
        Tok *o = al(sizeof(Tok) * (size_t)(nb + 1)); int n = 0;
        for (int i = 0; i < nb; i++) {
            if (isp(&body[i], P2('#', '#')) && n && i + 1 < nb) {
                Tok *l = &o[n - 1], r = body[++i]; if (r.k == TK_NL) continue;
                if (l->k == TK_NL) { *l = r; continue; }
                char *s = al((size_t)(l->n + r.n) + 1); memcpy(s, l->s, (size_t)l->n); memcpy(s + l->n, r.s, (size_t)r.n);
                Src tmp = { .p = s, .end = s + l->n + r.n, .ls = s, .file = l->file, .line = l->line }; Tok j = lex(&tmp); j.sp = l->sp; *l = j; continue;
            }
            o[n] = body[i]; n++;
        }
        int w = 0; for (int i = 0; i < n; i++) if (o[i].k != TK_NL) { o[w] = o[i]; o[w].line = t.line; o[w].col = t.col; o[w].file = t.file; w++; } // báo lỗi ở chỗ dùng macro
        if (w) o[0].sp = t.sp;
        list_push(o, w, m, false);
    }
}
typedef struct { Tok *t; int i, n; const Tok *at; } If;
static i64 if_expr(If *x, int lv) {
    static const struct { u32 p; int lv; } ops[] = { { P2('|', '|'), 1 }, { P2('&', '&'), 2 }, { '|', 3 }, { '^', 4 }, { '&', 5 }, { P2('=', '='), 6 }, { P2('!', '='), 6 }, { '<', 7 }, { '>', 7 }, { P2('<', '='), 7 }, { P2('>', '='), 7 }, { P2('<', '<'), 8 }, { P2('>', '>'), 8 }, { '+', 9 }, { '-', 9 }, { '*', 10 }, { '/', 10 }, { '%', 10 } };
    if (x->i >= x->n || ++cc->depth > 200) err(x->at, 1517, "invalid preprocessor expression");
    Tok t = x->t[x->i++]; i64 v = 0;
    if (t.k == TK_INT || t.k == TK_UINT) v = t.k == TK_INT ? (i32)t.u : (i64)t.u; else if (t.k == TK_FLOAT) { float f; memcpy(&f, &t.u, 4); v = (i64)f; } else if (t.k == TK_ID) v = is(&t, "true");
    else if (isp(&t, '(')) { v = if_expr(x, 0); if (x->i >= x->n || !isp(&x->t[x->i], ')')) err(x->at, 1517, "missing ')' in preprocessor expression"); x->i++; }
    else if (isp(&t, '!')) v = !if_expr(x, 20); else if (isp(&t, '-')) v = -if_expr(x, 20); else if (isp(&t, '+')) v = if_expr(x, 20); else if (isp(&t, '~')) v = ~if_expr(x, 20); else err(x->at, 1517, "invalid preprocessor expression");
    for (;;) {
        if (x->i >= x->n || x->t[x->i].k != TK_P) break;
        u32 p = x->t[x->i].u; int l = 0; for (size_t k = 0; k < COUNT(ops); k++) if (ops[k].p == p) l = ops[k].lv;
        if (p == '?' && lv < 1) { x->i++; i64 a = if_expr(x, 0); if (x->i >= x->n || !isp(&x->t[x->i], ':')) err(x->at, 1517, "missing ':'"); x->i++; i64 b = if_expr(x, 0); v = v ? a : b; continue; }
        if (!l || l <= lv) break;
        x->i++; i64 r = if_expr(x, l);
        switch (p) {
        case P2('|', '|'): v = v || r; break; case P2('&', '&'): v = v && r; break; case '|': v |= r; break; case '^': v ^= r; break; case '&': v &= r; break; case P2('=', '='): v = v == r; break; case P2('!', '='): v = v != r; break;
        case '<': v = v < r; break; case '>': v = v > r; break; case P2('<', '='): v = v <= r; break; case P2('>', '='): v = v >= r; break; case P2('<', '<'): v = (i64)((u64)v << (r & 63)); break; case P2('>', '>'): v >>= r & 63; break;
        case '+': v += r; break; case '-': v -= r; break; case '*': v = (i64)((u64)v * (u64)r); break; default: if (!r) err(x->at, 1517, "divide by zero in preprocessor expression"); v = r == -1 ? (p == '/' ? -v : 0) : p == '/' ? v / r : v % r;
        }
    }
    cc->depth--; return v;
}
static void path_dir(const char *f, char *out, size_t cap) { const char *a = strrchr(f, '\\'), *b = strrchr(f, '/'); if (b > a) a = b; size_t n = a ? (size_t)(a - f) + 1 : 0; if (n >= cap) n = cap - 1; memcpy(out, f, n); out[n] = 0; }
static char *file_read(const char *win, size_t *n) {
    char h[2048]; if (!path_host(win, h, sizeof h)) return NULL;
    FILE *f = fopen(h, "rb"); if (!f) return NULL;
    Buf b = { 0 }; char t[8192]; size_t k; while ((k = fread(t, 1, sizeof t, f)) > 0) buf_put(&b, t, k); fclose(f);
    if (!b.s) b.s = calloc(1, 1);
    *n = b.n; return b.s;
}
static void include(const Tok *at, const char *name, bool sys) {
    if (!cc->inc) err(at, 1507, "failed to open source file: '%s'", name);
    if (cc->inc == (void *)1) { // D3D_COMPILE_STANDARD_FILE_INCLUDE: tìm theo thư mục của tệp đang đọc
        char p[2048], d[1024]; for (Src *s = cc->src; s; s = s->up) {
            path_dir(s->dir ? s->dir : "", d, sizeof d); snprintf(p, sizeof p, "%s%s", name[1] == ':' ? "" : d, name); size_t n; char *t = file_read(p, &n);
            if (t) { char *f = dupn(p, strlen(p)); src_push(t, n, f, f, NULL); free(t); return; }
        }
        err(at, 1507, "failed to open source file: '%s'", name);
    }
    const void *data = NULL; u32 bytes = 0; void *parent = NULL; for (Src *s = cc->src; s && !parent; s = s->up) parent = s->guest;
    u64 a[5] = { sys, (u64)name, (u64)parent, (u64)&data, (u64)&bytes }; u32 r = com_call(cc->inc, 0, 5, a);
    if ((i32)r < 0 || (!data && bytes)) err(at, 1507, "failed to open source file: '%s'", name);
    src_push(data ? data : "", bytes, name, name, (void *)data);
}
static void directive(Src *s) {
    Tok *t = NULL; int n = 0, c = 0; Tok at = { 0 };
    for (;;) { Tok x = lex(s); if (x.k == TK_NL || x.k == TK_EOF) break; t = grow(t, n, &c, sizeof(Tok)); t[n++] = x; }
    if (!n) return;
    at = t[0]; if (t[0].k != TK_ID) { if (!cc->skip && t[0].k != TK_INT) err(&at, 1500, "invalid preprocessor command"); return; }
    #define UPD() do { cc->skip = false; for (int i_ = 0; i_ < cc->nc; i_++) if (!cc->cond[i_].on) cc->skip = true; } while (0)
    bool ifd = is(&at, "ifdef"), ifn = is(&at, "ifndef"), iff = is(&at, "if"), elif = is(&at, "elif");
    if (ifd || ifn || iff) {
        if (cc->nc >= 63) err(&at, 1500, "too many nested conditionals");
        Cond k = { 0 };
        if (!cc->skip) {
            if (iff) goto eval;
            if (n < 2) err(&at, 1506, "expected identifier"); k.on = !!mac_find(t[1].s, (size_t)t[1].n) == ifd;
        } else k.was = true;
        k.was |= k.on; cc->cond[cc->nc++] = k; UPD(); return;
    }
    if (elif) { if (cc->nc <= s->conds) err(&at, 1512, "unexpected #elif"); Cond *k = &cc->cond[cc->nc - 1]; if (k->was) { k->on = false; UPD(); return; } goto eval; }
    if (is(&at, "else")) { if (cc->nc <= s->conds) err(&at, 1513, "unexpected #else"); Cond *k = &cc->cond[cc->nc - 1]; k->on = !k->was; k->was = true; UPD(); return; }
    if (is(&at, "endif")) { if (cc->nc <= s->conds) err(&at, 1514, "unexpected #endif"); cc->nc--; UPD(); return; }
    if (cc->skip) return;
    if (is(&at, "define")) {
        if (n < 2 || t[1].k != TK_ID) err(&at, 1506, "expected identifier after #define");
        Macro *m = mac_new(t[1].s, (size_t)t[1].n); int b = 2;
        if (n > 2 && isp(&t[2], '(') && !t[2].sp) { m->np = 0; m->par = al(sizeof(char *) * (size_t)n); b = 3; while (b < n && !isp(&t[b], ')')) { if (t[b].k == TK_ID && m->np < 126) m->par[m->np++] = dupn(t[b].s, (size_t)t[b].n); else if (!isp(&t[b], ',')) err(&t[b], 1500, "invalid macro parameter"); b++; } b++; }
        m->body = t + b; m->nb = n > b ? n - b : 0; return;
    }
    if (is(&at, "undef")) { Macro *m = n > 1 ? mac_find(t[1].s, (size_t)t[1].n) : NULL; if (m) m->gone = true; return; }
    if (is(&at, "include")) {
        Tok *x = t + 1; int xn = n - 1; if (xn && x->k == TK_ID) x = expand_list(x, xn, &xn);
        if (!xn) err(&at, 1507, "#include expects a file name");
        if (x->k == TK_STR && x->n >= 2) { include(&at, dupn(x->s + 1, (size_t)x->n - 2), false); return; }
        if (isp(x, '<')) { const char *e = x->s + 1; while (*e && *e != '>' && *e != '\n') e++; include(&at, dupn(x->s + 1, (size_t)(e - x->s - 1)), true); return; }
        err(&at, 1507, "#include expects a file name");
    }
    if (is(&at, "error")) { const char *b = at.s + at.n; while (*b == ' ') b++; int l = (int)strcspn(b, "\n"); err(&at, 1520, "%.*s", l > 400 ? 400 : l, b); }
    if (is(&at, "line")) { if (n > 1 && t[1].k == TK_INT) { s->line = (int)t[1].u; if (n > 2 && t[2].k == TK_STR && t[2].n >= 2) s->file = dupn(t[2].s + 1, (size_t)t[2].n - 2); } return; }
    if (is(&at, "pragma")) { if (n > 3 && is(&t[1], "pack_matrix")) { Tok k = { .k = TK_P, .u = '#', .s = is(&t[3], "row_major") ? "\1R" : "\1C", .n = 2, .file = at.file, .line = at.line, .col = 1, .noexp = true }; Tok *b = NEW(Tok); *b = k; list_push(b, 1, NULL, false); } return; }
    if (is(&at, "warning")) return;
    err(&at, 1500, "invalid preprocessor command '%.*s'", at.n, at.s);
eval:;
    Tok *x = al(sizeof(Tok) * (size_t)n); int m = 0;
    for (int i = 1; i < n; i++) {
        if (t[i].k == TK_ID && is(&t[i], "defined")) { bool p = i + 1 < n && isp(&t[i + 1], '('); int q = i + 1 + p; if (q >= n) err(&at, 1506, "expected identifier after 'defined'"); x[m] = t[i]; x[m].k = TK_INT; x[m++].u = !!mac_find(t[q].s, (size_t)t[q].n); i = q + p; }
        else x[m++] = t[i];
    }
    int xn; Tok *y = expand_list(x, m, &xn); If f = { y, 0, xn, &at }; int d0 = cc->depth; bool v = if_expr(&f, 0) != 0; cc->depth = d0;
    if (iff) { cc->cond[cc->nc++] = (Cond){ v, v, false }; } else { cc->cond[cc->nc - 1].on = v; cc->cond[cc->nc - 1].was |= v; }
    UPD();
}
static void preprocess(void) { for (;;) { Tok t = expand(); cc->tok = grow(cc->tok, cc->nt, &cc->ct, sizeof(Tok)); cc->tok[cc->nt++] = t; if (t.k == TK_EOF) { if (!t.file) cc->tok[cc->nt - 1].file = cc->main_file; break; } if (cc->nt > 4000000) err(&t, 1509, "shader too large"); } }

// ======== kiểu ========
enum { B_BOOL, B_INT, B_UINT, B_FLOAT, B_DOUBLE };
enum { K_VOID, K_NUM, K_ARR, K_STRUCT, K_OBJ };
enum { O_NONE, O_1D, O_1DA, O_2D, O_2DA, O_2DMS, O_2DMSA, O_3D, O_CUBE, O_CUBEA, O_BUFFER, O_STRUCT, O_BYTE, O_APPEND, O_CONSUME, O_SAMPLER, O_SAMPCMP, O_LEGACY, O_CBUF, O_POINTS, O_LINES, O_TRIS, O_INPATCH, O_OUTPATCH };
typedef struct Field { const char *name, *sem; Type *t; int interp; } Field;
struct Type { u8 k, base, sh, r, c, ob, samples, ret; bool rowm, rw, iface; int count; Type *el, *up; Field *f; int nf; const char *name; }; // sh: 0 vô hướng, 1 vector (c), 2 ma trận r x c. ret: 1 unorm, 2 snorm khi Texture<unorm float4>
enum { IN_CONST = 1, IN_LINEAR = 2, IN_CENTROID = 4, IN_NOPERSP = 8, IN_SAMPLE = 16 };
typedef struct Cb { const char *name; Var **v; int n, cap, reg, size; u32 space, range; bool tb, used, single; } Cb;
struct Var { const char *name, *sem; Type *t; const Tok *at; bool is_static, is_const, shared, in, out, global, used, counter, comparison, load_only, coherent; int interp; Expr *init; Cb *cb; int off, reg, count; u32 space, range; int slot; bool col, live; int vreg0; int icb; int rid; int prim; u8 swiz_ret; Var *pair; Expr *alias; int epoch; bool user, dynres; u8 cdir; u8 *hit; struct FxVal *ann; }; // user: có register(). hit: phần tử nào của mảng tài nguyên được dùng, dynres: chỉ số động

struct Func { const char *name, *sem; Type *ret; Var **p; int n; Stmt *body; Func *next; const Tok *at; bool active, exported; u8 wrap; int numthreads; };
enum { E_CONST, E_VAR, E_MEMBER, E_SWZ, E_MSWZ, E_INDEX, E_UN, E_BIN, E_ASSIGN, E_COND, E_CAST, E_INIT, E_CALL, E_INTRIN, E_METHOD, E_COMMA, E_INCDEC };
struct Expr { u8 k; bool pre, mips; u8 nsw, sw[4], mr[4], mc[4]; int op; Type *t; const Tok *at; Expr *a, *b, *c, *stat, *clamp, **arg; int n; // stat, clamp: tham số trạng thái và giới hạn mip của tài nguyên lát
    Var *v; Func *fn; u32 *im; int fld; };
enum { S_EXPR, S_DECL, S_IF, S_FOR, S_WHILE, S_DO, S_SWITCH, S_BREAK, S_CONTINUE, S_RETURN, S_DISCARD, S_BLOCK, S_CASE };
struct Stmt { u8 k; bool unroll, loop, flatten, branch, is_default; int count; const Tok *at; Expr *e, *step; Stmt *init, *a, *b, *next; Var *v; i32 val; };
enum { SY_VAR, SY_TYPE, SY_FUNC, SY_FIELD };
struct Sym { Sym *next; const char *name; int kind, scope; void *p; };

static Type t_void = { .k = K_VOID, .name = "void" };
static const Tok *tk(void);
static bool sm51(void) { return cc->major==5 && cc->minor==1; }
static Type *tnum(int base, int sh, int r, int c, bool rowm) {
    // Một double chiếm cặp xy của thanh ghi SM5.
    if (base==B_DOUBLE) {
        static Type d={.k=K_NUM,.base=B_DOUBLE,.r=1,.c=2,.name="double"};
        if (cc->major!=5 || sh) err(tk(),3017,"only scalar double in shader model 5 is supported");
        cc->doubles=true; return &d;
    }
    static Type tab[4][3][4][4][2]; static _Atomic bool ready;
    if (!ready) {
        static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER; pthread_mutex_lock(&mu);
        if (!ready) { static char names[4][3][4][4][12]; static const char *bn[4] = { "bool", "int", "uint", "float" };
            for (int b = 0; b < 4; b++) for (int s = 0; s < 3; s++) for (int y = 0; y < 4; y++) for (int x = 0; x < 4; x++) { char *nm = names[b][s][y][x]; if (!s) snprintf(nm, 12, "%s", bn[b]); else if (s == 1) snprintf(nm, 12, "%s%d", bn[b], x + 1); else snprintf(nm, 12, "%s%dx%d", bn[b], y + 1, x + 1);
                for (int m = 0; m < 2; m++) tab[b][s][y][x][m] = (Type){ .k = K_NUM, .base = (u8)b, .sh = (u8)s, .r = (u8)(s == 2 ? y + 1 : 1), .c = (u8)(s ? x + 1 : 1), .rowm = m, .name = nm }; }
            ready = true; }
        pthread_mutex_unlock(&mu);
    }
    return &tab[base][sh][sh == 2 ? r - 1 : 0][sh ? c - 1 : 0][sh == 2 && rowm];
}
#define T_F1 tnum(B_FLOAT, 0, 1, 1, false)
#define T_I1 tnum(B_INT, 0, 1, 1, false)
#define T_U1 tnum(B_UINT, 0, 1, 1, false)
#define T_B1 tnum(B_BOOL, 0, 1, 1, false)
static Type *tvec(int base, int n) { return tnum(base, n > 1, 1, n, false); }
static Type *tbase(const Type *t, int base) { return tnum(base, t->sh, t->r, t->c, t->rowm); }
static int comps(const Type *t) {
    if (t->k == K_NUM) return t->r * t->c;
    if (t->k == K_ARR) { i64 n = (i64)t->count * comps(t->el); return n > 1 << 20 ? 1 << 20 : (int)n; }
    if (t->k == K_STRUCT) { int n = 0; for (int i = 0; i < t->nf; i++) n += comps(t->f[i].t); return n; }
    return 0;
}
static bool same(const Type *a, const Type *b) {
    if (a == b) return true;
    if (a->k != b->k) return false;
    if (a->k == K_NUM) return a->base == b->base && a->sh == b->sh && a->r == b->r && a->c == b->c;
    if (a->k == K_ARR) return a->count == b->count && same(a->el, b->el);
    if (a->k == K_OBJ) return a->ob == b->ob && a->rw == b->rw;
    return a->k == K_VOID;
}
static const char *tname(const Type *t) {
    if (t->k == K_ARR) return fmts("%s[%d]", tname(t->el), t->count);
    return t->name ? t->name : "<unnamed>";
}
static Type *tarr(Type *el, int n) { Type *t = NEW(Type); t->k = K_ARR; t->el = el; t->count = n; return t; }

// ======== tên ========
static void sym_add(const char *name, int kind, void *p) { Sym *s = NEW(Sym); Sym **h = &cc->sym[hash(name, strlen(name)) & 255]; s->name = name; s->kind = kind; s->p = p; s->scope = cc->scope; s->next = *h; *h = s; }
static Sym *sym_find(const char *name, size_t n) { for (Sym *s = cc->sym[hash(name, n) & 255]; s; s = s->next) if (strlen(s->name) == n && !memcmp(s->name, name, n)) return s; return NULL; }
static Sym *sym_get(const char *name, size_t n) { // trong namespace: tìm từ trong ra ngoài, tên cục bộ thắng
    Sym *s = sym_find(name, n); if (!cc->space || (s && s->scope > 0)) return s;
    for (size_t l = strlen(cc->space); l; ) {
        char *q = al(l + n + 3); memcpy(q, cc->space, l); memcpy(q + l, "::", 2); memcpy(q + l + 2, name, n); Sym *x = sym_find(q, l + n + 2); if (x) return x;
        while (l && cc->space[l - 1] != ':') l--;
        l = l > 2 ? l - 2 : 0;
    }
    return s;
}
static char *in_space(char *nm) { return cc->space && !cc->scope ? fmts("%s::%s", cc->space, nm) : nm; }
static void scope_pop(void) { for (int i = 0; i < 256; i++) while (cc->sym[i] && cc->sym[i]->scope >= cc->scope) cc->sym[i] = cc->sym[i]->next; cc->scope--; }

// ======== đọc từ ========
static const Tok *tk(void) {
    const Tok *t = &cc->tok[cc->at];
    while (t->k == TK_P && t->u == '#' && t->s[0] == 1) { cc->rowm = t->s[1] == 'R'; t = &cc->tok[++cc->at]; }
    return t;
}
static const Tok *adv(void) { const Tok *t = tk(); if (t->k != TK_EOF) cc->at++; return t; }
static bool eat(u32 p) { if (!isp(tk(), p)) return false; cc->at++; return true; }
static bool eatw(const char *w) { if (tk()->k != TK_ID || !is(tk(), w)) return false; cc->at++; return true; }
static _Noreturn void unexpected(void) { const Tok *t = tk(); if (t->k == TK_EOF) err(t, 3000, "syntax error: unexpected end of file"); err(t, 3000, "syntax error: unexpected token '%.*s'", t->n, t->s); }
static void need(u32 p) { if (!eat(p)) unexpected(); }
static char *ident(void) { const Tok *t = tk(); if (t->k != TK_ID) unexpected(); cc->at++; return dupn(t->s, (size_t)t->n); }
static char *path_ident(void) { char *n = ident(); while (isp(tk(), P2(':', ':')) && tk()[1].k == TK_ID) { cc->at++; n = fmts("%s::%s", n, ident()); } return n; }
static void deeper(void) { if (++cc->depth > 400) err(tk(), 3000, "syntax error: nesting too deep"); }

static Expr *expr(void); static Expr *assign_expr(void); static Expr *binary(int lv); static Type *type_try(bool in_expr); static Expr *mk_cast(Expr *e, Type *t, bool explicit_);
static Expr *ex(int k, Type *t, const Tok *at) { Expr *e = NEW(Expr); e->k = (u8)k; e->t = t; e->at = at; return e; }
static Expr *mk_int(const Tok *at, int base, u32 v) { Expr *e = ex(E_CONST, tvec(base, 1), at); e->im = al(4); e->im[0] = v; return e; }
static bool fold_expr(Expr *e, u32 *out, int *base); // tính hằng lúc đọc: cỡ mảng, case, thuộc tính
static i32 const_of(Expr *e) { u32 v[16]; int b; if (e->t->k != K_NUM || !fold_expr(e, v, &b)) err(e->at, 3058, "literal scalar expression expected"); if (b == B_FLOAT) { float f; memcpy(&f, v, 4); return (i32)f; } return (i32)v[0]; }
static i32 const_int(void) { return const_of(assign_expr()); }

static const struct { const char *n; u8 ob; bool rw; u8 par; } objs[] = { // par: 0 không có <>, 1 kiểu phần tử tùy chọn, 2 bắt buộc, 3 kiểu và số
    { "Texture1D", O_1D, 0, 1 }, { "Texture1DArray", O_1DA, 0, 1 }, { "Texture2D", O_2D, 0, 1 }, { "Texture2DArray", O_2DA, 0, 1 }, { "Texture2DMS", O_2DMS, 0, 3 }, { "Texture2DMSArray", O_2DMSA, 0, 3 }, { "Texture3D", O_3D, 0, 1 }, { "TextureCube", O_CUBE, 0, 1 }, { "TextureCubeArray", O_CUBEA, 0, 1 },
    { "RWTexture1D", O_1D, 1, 1 }, { "RWTexture1DArray", O_1DA, 1, 1 }, { "RWTexture2D", O_2D, 1, 1 }, { "RWTexture2DArray", O_2DA, 1, 1 }, { "RWTexture3D", O_3D, 1, 1 }, { "Buffer", O_BUFFER, 0, 1 }, { "RWBuffer", O_BUFFER, 1, 1 }, { "StructuredBuffer", O_STRUCT, 0, 2 }, { "RWStructuredBuffer", O_STRUCT, 1, 2 },
    { "ByteAddressBuffer", O_BYTE, 0, 0 }, { "RWByteAddressBuffer", O_BYTE, 1, 0 }, { "AppendStructuredBuffer", O_APPEND, 1, 2 }, { "ConsumeStructuredBuffer", O_CONSUME, 1, 2 }, { "SamplerState", O_SAMPLER, 0, 0 }, { "SamplerComparisonState", O_SAMPCMP, 0, 0 }, { "sampler_state", O_SAMPLER, 0, 0 },
    { "sampler", O_LEGACY, 0, 0 }, { "sampler1D", O_LEGACY, 0, 0 }, { "sampler2D", O_LEGACY, 0, 0 }, { "sampler3D", O_LEGACY, 0, 0 }, { "samplerCUBE", O_LEGACY, 0, 0 }, { "texture", O_2D, 0, 0 }, { "Texture", O_2D, 0, 0 }, { "ConstantBuffer", O_CBUF, 0, 2 },
    { "PointStream", O_POINTS, 0, 2 }, { "LineStream", O_LINES, 0, 2 }, { "TriangleStream", O_TRIS, 0, 2 }, { "InputPatch", O_INPATCH, 0, 3 }, { "OutputPatch", O_OUTPATCH, 0, 3 },
    { "RasterizerOrderedBuffer", O_BUFFER, 1, 1 }, { "RasterizerOrderedTexture2D", O_2D, 1, 1 }, { "RasterizerOrderedStructuredBuffer", O_STRUCT, 1, 2 }, { "RasterizerOrderedByteAddressBuffer", O_BYTE, 1, 0 },
};
static void close_angle(void) { Tok *t = &cc->tok[tk() - cc->tok]; if (isp(t, P2('>', '>'))) { t->u = '>'; t->n = 1; return; } need('>'); }
static Type *num_type(const char *s, size_t n) { // floatNxM và các kiểu cùng nghĩa; NULL nếu không phải
    static const struct { const char *n; u8 b; } bs[] = { { "bool", B_BOOL }, { "int", B_INT }, { "uint", B_UINT }, { "dword", B_UINT }, { "float", B_FLOAT }, { "half", B_FLOAT }, { "min16float", B_FLOAT }, { "min10float", B_FLOAT }, { "min16int", B_INT }, { "min12int", B_INT }, { "min16uint", B_UINT } };
    for (size_t i = 0; i < COUNT(bs); i++) {
        size_t l = strlen(bs[i].n); if (n < l || memcmp(s, bs[i].n, l)) continue;
        #define DG(x) ((x) >= '1' && (x) <= '4')
        if (n == l) return tvec(bs[i].b, 1);
        if (n == l + 1 && DG(s[l])) return tnum(bs[i].b, 1, 1, s[l] - '0', false);
        if (n == l + 3 && DG(s[l]) && s[l + 1] == 'x' && DG(s[l + 2])) return tnum(bs[i].b, 2, s[l] - '0', s[l + 2] - '0', cc->rowm);
    }
    return NULL;
}
typedef struct { bool exp, st, con, shared, uni, in, out, row, col, ext, any, coherent; int interp, ret; int prim; } Mods;
static bool mods(Mods *m) {
    static const struct { const char *n; int v; } prims[] = { { "point", 1 }, { "line", 2 }, { "triangle", 3 }, { "lineadj", 6 }, { "triangleadj", 7 } };
    bool any = false;
    for (;;) {
        if (tk()->k != TK_ID) break;
        if (eatw("static")) m->st = true; else if (eatw("const")) m->con = true; else if (eatw("groupshared")) m->shared = true; else if (eatw("uniform")) m->uni = true; else if (eatw("extern")) m->ext = true;
        else if (eatw("inout")) m->in = m->out = true; else if (eatw("in")) m->in = true; else if (eatw("out")) m->out = true; else if (eatw("row_major")) m->row = true; else if (eatw("column_major")) m->col = true;
        else if (eatw("nointerpolation")) m->interp |= IN_CONST; else if (eatw("linear")) m->interp |= IN_LINEAR; else if (eatw("centroid")) m->interp |= IN_CENTROID; else if (eatw("noperspective")) m->interp |= IN_NOPERSP; 
        else if (is(tk(), "sample") && tk()[1].k == TK_ID) { cc->at++; m->interp |= IN_SAMPLE; }
        else if (eatw("globallycoherent")) m->coherent = true; else if (eatw("precise") || eatw("volatile") || eatw("shared") || eatw("inline")) {} else if (eatw("export")) m->exp = true; else if (eatw("unorm")) m->ret = 1; else if (eatw("snorm")) m->ret = 2;
        else { bool hit = false; for (size_t i = 0; i < COUNT(prims); i++) if (is(tk(), prims[i].n) && tk()[1].k == TK_ID) { m->prim = prims[i].v; cc->at++; hit = true; break; } if (!hit) break; }
        any = true;
    }
    m->any |= any; return any;
}
static void struct_body(Type *t);
static Type *with_major(Type *t, const Mods *m) { if (!m->row && !m->col) return t; if (t->k == K_NUM && t->sh == 2) return tnum(t->base, 2, t->r, t->c, m->row); if (t->k == K_ARR) return tarr(with_major(t->el, m), t->count); return t; }
static Type *type_try(bool in_expr) { // NULL nếu từ hiện tại không mở đầu một kiểu
    const Tok *t = tk(); if (t->k != TK_ID) return NULL;
    if (isp(&t[1], P2(':', ':'))) { int save = cc->at; char *q = path_ident(); Sym *y = sym_get(q, strlen(q)); if (y && y->kind == SY_TYPE && !isp(tk(), P2(':', ':'))) return y->p; cc->at = save; return NULL; }
    Sym *s = sym_get(t->s, (size_t)t->n); if (s) { if (s->kind != SY_TYPE) return NULL; cc->at++; return s->p; }
    if (is(t, "void")) { cc->at++; return &t_void; }
    if (is(t, "unsigned")) { cc->at++; if (tk()->k == TK_ID && is(tk(), "int")) cc->at++; return T_U1; }
    if (t->n >= 7 && !memcmp(t->s,"double",6) && isdigit((u8)t->s[6])) err(t,3511,"double vectors and matrices are not supported");
    if (is(t,"double")) { cc->at++; return tvec(B_DOUBLE,1); }
    Type *n = num_type(t->s, (size_t)t->n); if (n) { cc->at++; return n; }
    if (is(t, "vector") || is(t, "matrix")) {
        bool v = t->s[0] == 'v'; cc->at++; if (!eat('<')) return v ? tvec(B_FLOAT, 4) : tnum(B_FLOAT, 2, 4, 4, cc->rowm);
        Type *b = type_try(false); if (!b || b->k != K_NUM || b->sh) unexpected();
        need(','); int r = 1, c; if (!v) { Expr *e = NULL; (void)e; r = (int)adv()->u; need(','); } c = (int)adv()->u; if (r < 1 || r > 4 || c < 1 || c > 4) err(t, 3053, "vector dimension must be between 1 and 4");
        close_angle(); return v ? tnum(b->base, 1, 1, c, false) : tnum(b->base, 2, r, c, cc->rowm);
    }
    if ((is(t, "struct") || is(t, "class") || is(t, "interface")) && !in_expr) {
        cc->at++; Type *o = NEW(Type); o->k = K_STRUCT; o->name = "<unnamed>"; o->iface = is(t, "interface");
        if (tk()->k == TK_ID) { o->name = ident(); if (!isp(tk(), '{') && !isp(tk(), ':')) { Sym *y = sym_get(o->name, strlen(o->name)); if (y && y->kind == SY_TYPE) return y->p; } sym_add(in_space((char *)o->name), SY_TYPE, o); }
        if (eat(':')) do { // một lớp cha, thêm bao nhiêu interface cũng được
            Type *b = type_try(false); if (!b || b->k != K_STRUCT) unexpected();
            if (!b->iface) { if (o->up) err(t, 3000, "multiple inheritance is not supported"); o->up = b; o->f = b->f; o->nf = b->nf; }
        } while (eat(','));
        struct_body(o); return o;
    }
    for (size_t i = 0; i < COUNT(objs); i++) if (is(t, objs[i].n)) {
        cc->at++; Type *o = NEW(Type); o->k = K_OBJ; o->ob = objs[i].ob; o->rw = objs[i].rw; o->name = objs[i].n; o->el = tvec(B_FLOAT, 4);
        if (objs[i].par && isp(tk(), '<')) {
            cc->at++; Mods m = { 0 }; mods(&m); o->el = type_try(false); if (!o->el) unexpected();
            o->ret = (u8)m.ret; if (eat(',')) { int k = const_of(binary(8)); if (objs[i].ob == O_INPATCH || objs[i].ob == O_OUTPATCH) o->count = k; else o->samples = (u8)k; } close_angle();
            if (o->ob < O_STRUCT && (o->el->k != K_NUM || o->el->sh == 2)) err(t, 3124, "object element type must be a scalar or vector");
        } else if (objs[i].par >= 2 && objs[i].ob != O_2DMS && objs[i].ob != O_2DMSA) unexpected();
        return o;
    }
    return NULL;
}
static Type *dims(Type *t, bool open_ok) { // các ngoặc vuông sau tên
    int d[16], n = 0; const Tok *at = tk();
    while (eat('[')) { if (n == 16) unexpected(); if (eat(']')) { if (n || !open_ok) err(at, 3074, "array dimensions must be explicit"); d[n++] = 0; continue; } d[n] = const_int(); if (d[n] < 1 || d[n] > 65536) err(at, 3059, "array dimension must be between 1 and 65536"); n++; need(']'); }
    while (n) t = tarr(t, d[--n]);
    if (t->k == K_ARR && comps(t) >= 1 << 20) err(at, 3059, "array too large");
    return t;
}
static const char *semantic(void) { return ident(); }
static void function(Type *ret, char *nm, const Tok *at, const Mods *m, Type *owner);
static char *method_name(Type *t, const char *name) {
    if (strlen(name)>450) unexpected();
    return fmts("$%p.%s",(void *)t,name);
}
static void struct_body(Type *t) {
    need('{'); int cap = 0; Field *old = t->f; int no = t->nf; t->f = NULL; t->nf = 0; for (int i = 0; i < no; i++) { t->f = grow(t->f, t->nf, &cap, sizeof(Field)); t->f[t->nf++] = old[i]; }
    while (!eat('}')) {
        Mods m = { 0 }; mods(&m); Type *b = type_try(false); if (!b) unexpected(); mods(&m); b = with_major(b, &m);
        do {
            Field f = { .interp = m.interp }; const Tok *at = tk(); f.name = ident(); f.t = dims(b, false);
            if (eat('(')) {
                Func *saved=cc->cur;
                function(b,method_name(t,f.name),at,&m,t);
                cc->cur=saved;
                goto next_member;
            }
            if (eat(':')) f.sem = semantic();
            for (int i = 0; i < t->nf; i++) if (!strcmp(t->f[i].name, f.name)) err(at, 3003, "redefinition of '%s'", f.name);
            t->f = grow(t->f, t->nf, &cap, sizeof(Field)); t->f[t->nf++] = f;
        } while (eat(','));
        need(';');
    next_member: ;
    }
}

// ======== đổi kiểu, toán tử ========
static int conv_cost(const Type *a, const Type *b) { // -1: không đổi ngầm được
    if (same(a, b)) return 0;
    if (a->k == K_NUM && b->k == K_NUM) {
        int c = a->base == b->base ? 0 : a->base == B_BOOL ? 2 : b->base == B_BOOL ? 4 : a->base != B_FLOAT && b->base != B_FLOAT ? 1 : b->base == B_FLOAT ? 2 : 3;
        if (a->base==B_DOUBLE || b->base==B_DOUBLE) return a->sh || b->sh ? -1 : c;
        int na = a->r * a->c, nb = b->r * b->c;
        if (a->sh == b->sh && a->r == b->r && a->c == b->c) return c;
        if (na == 1) return c + (nb == 1 ? 1 : 8);                                 // nhân ra
        if (a->sh == b->sh ? a->r >= b->r && a->c >= b->c : nb == 1) return c + 32;  // cắt bớt
        if (na == nb) return c + 16;                                              // vector4 <-> 2x2
        if (a->sh == 2 && b->sh == 1 && (a->r == 1 || a->c == 1) && na >= nb) return c + 32;
        if (a->sh == 1 && b->sh == 2 && (b->r == 1 || b->c == 1) && na >= nb) return c + 32;
        return -1;
    }
    if (a->k == K_ARR && b->k == K_ARR && a->count == b->count) return conv_cost(a->el, b->el);
    if ((a->k == K_STRUCT || a->k == K_ARR) && (b->k == K_NUM || b->k == K_ARR || b->k == K_STRUCT) && comps(a) == comps(b) && comps(a)) return 64;
    return -1;
}
static Expr *mk_cast(Expr *e, Type *t, bool explicit_) {
    if (same(e->t, t)) return e;
    int c = conv_cost(e->t, t);
    if (c < 0 && explicit_ && t->k != K_OBJ && t->k != K_VOID && e->t->k != K_OBJ && comps(e->t) >= 1 && (comps(e->t) == 1 || comps(e->t) >= comps(t))) c = 0;
    if (c < 0 || (c >= 64 && !explicit_ && e->k != E_INIT)) err(e->at, 3017, "cannot %sconvert from '%s' to '%s'", explicit_ ? "" : "implicitly ", tname(e->t), tname(t));
    if (!explicit_ && c >= 32 && c < 64) warn(e->at, 3206, "implicit truncation of vector type");
    Expr *o = ex(E_CAST, t, e->at); o->a = e; return o;
}
static Type *common(Expr **a, int n, int base, const Tok *at) { // hình chung của phép tính theo từng thành phần; base < 0: lấy kiểu số cao nhất
    Type *s = NULL; int b = 0; bool one = false;
    for (int i = 0; i < n; i++) {
        Type *t = a[i]->t; if (t->k != K_NUM) err(at, 3022, "scalar, vector, or matrix expected");
        if (t->base > b) b = t->base;
        if (t->r * t->c == 1 && !t->sh) { one = true; continue; }
        if (!s) { s = t; continue; }
        if (s->sh != t->sh) { if (t->r * t->c == 1) continue; if (s->r * s->c == 1) { s = t; continue; } if (s->r * s->c == t->r * t->c) { if (t->sh == 1) s = t; continue; } err(at, 3020, "type mismatch"); }
        if (s->c == 1 && s->sh == 1) { s = t; continue; }
        if (t->c == 1 && t->sh == 1) continue;
        if (s->sh == 1) { if (t->c < s->c) s = t; } else if (t->r != s->r || t->c != s->c) { if (t->r <= s->r && t->c <= s->c) s = t; else if (!(s->r <= t->r && s->c <= t->c)) err(at, 3020, "type mismatch"); }
    }
    (void)one; if (base >= 0) b = base; if (!s) return tvec(b, 1);
    return tbase(s, b);
}
static bool lvalue(const Expr *e) {
    for (;;) switch (e->k) { case E_VAR: return true; case E_MEMBER: case E_MSWZ: e = e->a; break; case E_SWZ: for (int i = 0; i < e->nsw; i++) for (int j = 0; j < i; j++) if (e->sw[i] == e->sw[j]) return false; e = e->a; break; case E_INDEX: if (e->a->t->k == K_OBJ) return e->a->t->rw || e->a->t->ob == O_INPATCH; e = e->a; break; default: return false; }
}
static Var *root_var(const Expr *e) { while (e) { if (e->k == E_VAR) return e->v; if (e->k == E_MEMBER || e->k == E_SWZ || e->k == E_MSWZ || e->k == E_INDEX || e->k == E_CAST) e = e->a; else return NULL; } return NULL; }
static void need_lvalue(const Expr *e) { Var *v = lvalue(e) ? root_var(e) : NULL; if (v && cc->cur && cc->cur->n && cc->cur->p[0]==v && !strcmp(v->name,"this")) v->out=true; if (!v || (v->is_const && v->t->k != K_OBJ) || (v->cb && !v->is_static)) err(e->at, 3025, v ? "l-value specifies const object" : "l-value required"); }
static Expr *mk_bin(const Tok *at, u32 op, Expr *a, Expr *b) {
    Expr *l[2] = { a, b }; Expr *e = ex(E_BIN, NULL, at); e->op = (int)op; Type *t = common(l, 2, -1, at); bool cmp = false;
    if (op == P2('&', '&') || op == P2('|', '|')) t = tbase(t, B_BOOL);
    else if (op == '<' || op == '>' || op == P2('<', '=') || op == P2('>', '=') || op == P2('=', '=') || op == P2('!', '=')) { cmp = true; if (t->base == B_BOOL) t = tbase(t, B_INT); }
    else if (op == '&' || op == '|' || op == '^') { if (t->base == B_FLOAT) err(at, 3535, "bitwise operations not supported on floating-point types"); }
    else if (op == P2('<', '<') || op == P2('>', '>')) { if (t->base == B_FLOAT) err(at, 3535, "bitwise operations not supported on floating-point types"); t = tbase(t, a->t->base == B_BOOL ? B_INT : a->t->base); }
    else if (t->base == B_BOOL) t = tbase(t, B_INT);
    e->a = mk_cast(a, t, false); e->b = mk_cast(b, t, false); e->t = cmp ? tbase(t, B_BOOL) : t; return e;
}
static Expr *mk_assign(const Tok *at, u32 op, Expr *l, Expr *r) { need_lvalue(l); Expr *e = ex(E_ASSIGN, l->t, at); e->a = l; e->op = (int)op; if (op) { r = mk_bin(at, op, l, r); r->a = l; if (!same(r->t, l->t) || !same(r->b->t, l->t)) r = mk_bin(at, op, l, r->b); } e->b = mk_cast(r, l->t, false); return e; }

// ======== hàm có sẵn ========
#define INTRINS(X) X(acos, 'f', 1) X(asin, 'f', 1) X(atan, 'f', 1) X(atan2, 'f', 2) X(ceil, 'f', 1) X(cos, 'f', 1) X(cosh, 'f', 1) X(degrees, 'f', 1) X(radians, 'f', 1) X(ddx, 'f', 1) X(ddy, 'f', 1) X(ddx_coarse, 'f', 1) X(ddx_fine, 'f', 1) X(ddy_coarse, 'f', 1) X(ddy_fine, 'f', 1) \
    X(exp, 'f', 1) X(exp2, 'f', 1) X(floor, 'f', 1) X(fmod, 'f', 2) X(frac, 'f', 1) X(fwidth, 'f', 1) X(ldexp, 'f', 2) X(lerp, 'f', 3) X(log, 'f', 1) X(log10, 'f', 1) X(log2, 'f', 1) X(pow, 'f', 2) X(rcp, 'f', 1) X(round, 'f', 1) X(rsqrt, 'f', 1) X(saturate, 'f', 1) \
    X(sin, 'f', 1) X(sinh, 'f', 1) X(smoothstep, 'f', 3) X(sqrt, 'f', 1) X(step, 'f', 2) X(tan, 'f', 1) X(tanh, 'f', 1) X(trunc, 'f', 1) X(isnan, 'b', 1) X(isinf, 'b', 1) X(isfinite, 'b', 1) X(abs, 'n', 1) X(clamp, 'n', 3) X(max, 'n', 2) X(min, 'n', 2) X(mad, 'n', 3) X(sign, 'n', 1) \
    X(countbits, 'u', 1) X(reversebits, 'u', 1) X(firstbithigh, 'n', 1) X(firstbitlow, 'u', 1) X(f16tof32, 's', 1) X(f32tof16, 's', 1) X(all, 's', 1) X(any, 's', 1) X(asfloat, 's', 1) X(asint, 's', 1) X(asuint, 's', 1) X(clip, 's', 1) X(cross, 's', 2) X(determinant, 's', 1) X(distance, 's', 2) X(dot, 's', 2) \
    X(faceforward, 's', 3) X(length, 's', 1) X(lit, 's', 3) X(mul, 's', 2) X(normalize, 's', 1) X(reflect, 's', 2) X(refract, 's', 3) X(sincos, 's', 3) X(modf, 's', 2) X(frexp, 's', 2) X(transpose, 's', 1) X(D3DCOLORtoUBYTE4, 's', 1) X(dst, 's', 2) \
    X(AllMemoryBarrier, 'm', 0) X(AllMemoryBarrierWithGroupSync, 'm', 0) X(DeviceMemoryBarrier, 'm', 0) X(DeviceMemoryBarrierWithGroupSync, 'm', 0) X(GroupMemoryBarrier, 'm', 0) X(GroupMemoryBarrierWithGroupSync, 'm', 0) \
    X(InterlockedAdd, 'a', 2) X(InterlockedAnd, 'a', 2) X(InterlockedOr, 'a', 2) X(InterlockedXor, 'a', 2) X(InterlockedMin, 'a', 2) X(InterlockedMax, 'a', 2) X(InterlockedExchange, 'a', 3) X(InterlockedCompareExchange, 'a', 4) X(InterlockedCompareStore, 'a', 3) \
    X(tex1D, 't', 2) X(tex2D, 't', 2) X(tex3D, 't', 2) X(texCUBE, 't', 2) X(tex1Dlod, 't', 2) X(tex2Dlod, 't', 2) X(tex3Dlod, 't', 2) X(texCUBElod, 't', 2) X(tex1Dbias, 't', 2) X(tex2Dbias, 't', 2) X(tex3Dbias, 't', 2) X(texCUBEbias, 't', 2) X(tex2Dproj, 't', 2) X(tex2Dgrad, 't', 4) X(texCUBEgrad, 't', 4) \
    X(EvaluateAttributeAtSample, 'e', 2) X(EvaluateAttributeCentroid, 'e', 1) X(EvaluateAttributeSnapped, 'e', 2) X(GetRenderTargetSampleCount, 's', 0) X(GetRenderTargetSamplePosition, 's', 1) X(abort, 's', 0) X(CheckAccessFullyMapped, 's', 1) X(NonUniformResourceIndex, 's', 1) X(fma, 's', 3) X(msad4, 's', 3) X(asdouble, 's', 2)
enum {
#define X(n, c, k) I_##n,
    INTRINS(X)
#undef X
    I_COUNT };
static const struct { const char *n; char cat; u8 args; } intr[] = {
#define X(n, c, k) { #n, c, k },
    INTRINS(X)
#undef X
};
#define METHODS(X) X(Sample) X(SampleLevel) X(SampleBias) X(SampleGrad) X(SampleCmp) X(SampleCmpLevelZero) X(Gather) X(GatherRed) X(GatherGreen) X(GatherBlue) X(GatherAlpha) X(GatherCmp) X(GatherCmpRed) X(GatherCmpGreen) X(GatherCmpBlue) X(GatherCmpAlpha) X(CalculateLevelOfDetail) X(CalculateLevelOfDetailUnclamped) \
    X(Load) X(Load2) X(Load3) X(Load4) X(Store) X(Store2) X(Store3) X(Store4) X(GetDimensions) X(GetSamplePosition) X(Append) X(Consume) X(IncrementCounter) X(DecrementCounter) X(RestartStrip) \
    X(InterlockedAdd) X(InterlockedAnd) X(InterlockedOr) X(InterlockedXor) X(InterlockedMin) X(InterlockedMax) X(InterlockedExchange) X(InterlockedCompareExchange) X(InterlockedCompareStore)
enum {
#define X(n) M_##n,
    METHODS(X)
#undef X
    M_COUNT };
static const char *const meth[] = {
#define X(n) #n,
    METHODS(X)
#undef X
};
static int coord_n(const Type *o) { static const u8 n[] = { [O_1D] = 1, [O_1DA] = 2, [O_2D] = 2, [O_2DA] = 3, [O_2DMS] = 2, [O_2DMSA] = 3, [O_3D] = 3, [O_CUBE] = 3, [O_CUBEA] = 4, [O_BUFFER] = 1 }; return o->ob < COUNT(n) ? n[o->ob] : 1; }
static int offset_n(const Type *o) { return o->ob == O_1D || o->ob == O_1DA ? 1 : o->ob == O_3D ? 3 : o->ob == O_CUBE || o->ob == O_CUBEA ? 0 : 2; }
static void args_n(const Tok *at, int n, int lo, int hi, const char *what) { if (n < lo || n > hi) err(at, 3013, "'%s': no matching %d parameter %s", what, n, "function"); }
static Expr *mk_intrin(const Tok *at, int id, Expr **a, int n) {
    int cat = intr[id].cat, want = intr[id].args; const char *nm = intr[id].n; Expr *e = ex(E_INTRIN, NULL, at); e->op = id; e->arg = a; e->n = n;
    #define CAST(i, ty) a[i] = mk_cast(a[i], ty, false)
    int lo = want, hi = want; if (id == I_asuint) hi = 3; if (cat == 'a' && id <= I_InterlockedMax) hi = 3; if (id == I_tex2D || id == I_texCUBE || id == I_tex3D || id == I_tex1D) hi = 4; args_n(at, n, lo, hi, nm);
    if (cat != 'a' && cat != 't' && id != I_sincos) for (int i = 0; i < n; i++) if (a[i]->t->k != K_NUM) err(at, 3013, "'%s': invalid argument type '%s'", nm, tname(a[i]->t));
    if (cat == 'f' || cat == 'b' || cat == 'n' || cat == 'u') {
        Type *t = common(a, n, cat == 'f' || cat == 'b' ? B_FLOAT : cat == 'u' ? B_UINT : -1, at); if (t->base == B_BOOL) t = tbase(t, B_INT);
        for (int i = 0; i < n; i++) CAST(i, t);
        e->t = cat == 'b' ? tbase(t, B_BOOL) : id == I_sign ? tbase(t, B_INT) : id == I_firstbithigh ? tbase(t, B_UINT) : t; return e;
    }
    if (cat == 'm') { e->t = &t_void; return e; }
    if (cat == 'e') { CAST(0, tbase(a[0]->t, B_FLOAT)); if (n > 1) CAST(1, id == I_EvaluateAttributeAtSample ? T_U1 : tvec(B_INT, 2)); e->t = a[0]->t; return e; }
    if (cat == 'a') { need_lvalue(a[0]); Type *t = a[0]->t; if (t->k != K_NUM || t->sh > 1 || t->c != 1 || t->base == B_FLOAT) err(at, 3013, "'%s': destination must be a scalar int or uint", nm); int out = id <= I_InterlockedMax ? 2 : id == I_InterlockedExchange ? 2 : 3; for (int i = 1; i < n; i++) if (i < out) CAST(i, t); else need_lvalue(a[i]); e->t = &t_void; return e; }
    if (cat == 't') { if (cc->major >= 5 && !cc->compat) err(at, 3523, "DX9-style intrinsics are disabled when not in dx9 compatibility mode"); if (a[0]->t->k != K_OBJ || a[0]->t->ob != O_LEGACY) err(at, 3013, "'%s': sampler expected", nm); int d = nm[3] == '1' ? 1 : nm[3] == '2' ? 2 : 3, tail = nm[3] == 'C' ? 7 : 5; bool four = nm[tail] && strcmp(nm + tail, "grad"); CAST(1, tvec(B_FLOAT, four ? 4 : d)); if (n == 4) { CAST(2, tvec(B_FLOAT, d)); CAST(3, tvec(B_FLOAT, d)); } e->t = tvec(B_FLOAT, 4); return e; }
    #define VEC2() do { Type *t_ = common(a, 2, id == I_dot || id == I_mul ? -1 : B_FLOAT, at); if (t_->base == B_BOOL) t_ = tbase(t_, B_INT); if (t_->sh == 2) t_ = tvec(t_->base, comps(t_) > 4 ? 4 : comps(t_)); CAST(0, t_); CAST(1, t_); } while (0)
    switch (id) {
    case I_all: case I_any: e->t = T_B1; break;
    case I_asfloat: e->t = tbase(a[0]->t, B_FLOAT); break; case I_asint: e->t = tbase(a[0]->t, B_INT); break;
    case I_abort: e->t = &t_void; break; case I_GetRenderTargetSamplePosition: CAST(0, T_I1); e->t = tvec(B_FLOAT, 2); break;
    case I_msad4: CAST(0, T_U1); CAST(1, tvec(B_UINT, 2)); CAST(2, tvec(B_UINT, 4)); e->t = tvec(B_UINT, 4); break;
    case I_CheckAccessFullyMapped: CAST(0, T_U1); e->t = T_B1; break; case I_NonUniformResourceIndex: CAST(0, tbase(a[0]->t, B_UINT)); e->t = a[0]->t; break;
    case I_fma: for (int i = 0; i < 3; i++) CAST(i, tvec(B_DOUBLE, 1)); e->t = a[0]->t; break; case I_asdouble: CAST(0, T_U1); CAST(1, T_U1); e->t = tvec(B_DOUBLE, 1); break;
    case I_asuint: if (n == 2) args_n(at, n, 1, 1, nm); if (n == 3) { CAST(0, tvec(B_DOUBLE, 1)); need_lvalue(a[1]); need_lvalue(a[2]); e->t = &t_void; break; } e->t = tbase(a[0]->t, B_UINT); break;
    case I_f16tof32: CAST(0, tbase(a[0]->t, B_UINT)); e->t = tbase(a[0]->t, B_FLOAT); break; case I_f32tof16: CAST(0, tbase(a[0]->t, B_FLOAT)); e->t = tbase(a[0]->t, B_UINT); break;
    case I_clip: CAST(0, tbase(a[0]->t, B_FLOAT)); e->t = &t_void; break;
    case I_cross: CAST(0, tvec(B_FLOAT, 3)); CAST(1, tvec(B_FLOAT, 3)); e->t = tvec(B_FLOAT, 3); break;
    case I_determinant: if (a[0]->t->r != a[0]->t->c) err(at, 3013, "'determinant': square matrix expected"); CAST(0, tbase(a[0]->t, B_FLOAT)); e->t = T_F1; break;
    case I_transpose: e->t = a[0]->t->sh == 2 ? tnum(a[0]->t->base, 2, a[0]->t->c, a[0]->t->r, a[0]->t->rowm) : a[0]->t; break;
    case I_distance: VEC2(); e->t = T_F1; break; case I_dot: VEC2(); e->t = tvec(a[0]->t->base, 1); break;
    case I_length: CAST(0, tbase(a[0]->t, B_FLOAT)); e->t = T_F1; break; case I_normalize: CAST(0, tbase(a[0]->t, B_FLOAT)); e->t = a[0]->t; break;
    case I_reflect: VEC2(); e->t = a[0]->t; break; case I_refract: VEC2(); CAST(2, T_F1); e->t = a[0]->t; break;
    case I_faceforward: { Type *t = common(a, 3, B_FLOAT, at); CAST(0, t); CAST(1, t); CAST(2, t); e->t = t; break; }
    case I_lit: CAST(0, T_F1); CAST(1, T_F1); CAST(2, T_F1); e->t = tvec(B_FLOAT, 4); break; case I_dst: CAST(0, tvec(B_FLOAT, 4)); CAST(1, tvec(B_FLOAT, 4)); e->t = tvec(B_FLOAT, 4); break;
    case I_D3DCOLORtoUBYTE4: CAST(0, tvec(B_FLOAT, 4)); e->t = tvec(B_INT, 4); break; case I_GetRenderTargetSampleCount: e->t = T_U1; break;
    case I_sincos: CAST(0, tbase(a[0]->t, B_FLOAT)); need_lvalue(a[1]); need_lvalue(a[2]); e->t = &t_void; break;
    case I_modf: case I_frexp: CAST(0, tbase(a[0]->t, B_FLOAT)); need_lvalue(a[1]); e->t = a[0]->t; break;
    case I_mul: {
        Type *x = a[0]->t, *y = a[1]->t; int b = x->base > y->base ? x->base : y->base; if (b == B_BOOL) b = B_INT;
        if (!x->sh || !y->sh) { Type *t = common(a, 2, b, at); CAST(0, t); CAST(1, t); e->t = t; e->k = E_BIN; e->op = '*'; e->a = a[0]; e->b = a[1]; break; }
        if (x->sh == 1 && y->sh == 1) { VEC2(); e->op = I_dot; e->t = tvec(b, 1); break; }
        int k = x->sh == 1 ? (x->c < y->r ? x->c : y->r) : y->sh == 1 ? (x->c < y->c ? x->c : y->c) : x->c < y->r ? x->c : y->r; // cỡ chung, bên dài bị cắt
        CAST(0, x->sh == 1 ? tnum(b, 1, 1, k, 0) : tnum(b, 2, x->r, k, x->rowm)); CAST(1, y->sh == 1 ? tnum(b, 1, 1, k, 0) : tnum(b, 2, k, y->c, y->rowm));
        e->t = x->sh == 1 ? tnum(b, 1, 1, y->c, 0) : y->sh == 1 ? tnum(b, 1, 1, x->r, 0) : tnum(b, 2, x->r, y->c, x->rowm); break;
    }
    default: err(at, 3004, "intrinsic '%s' is not supported", nm);
    }
    return e;
}
static Type *tex_ret(const Type *o) { return o->el; }
static Expr *mk_method(const Tok *at, Expr *o, const char *nm, Expr **a, int n) {
    Type *t = o->t; int id = 0; while (id < M_COUNT && strcmp(meth[id], nm)) id++;
    int ob = t->ob, cn = coord_n(t), on = offset_n(t); bool tex = ob >= O_1D && ob <= O_CUBEA; Expr *e = ex(E_METHOD, NULL, at); e->op = id; e->a = o; e->arg = a; e->n = n;
    #define BAD() err(at, 3018, "invalid subscript or method '%s' on '%s'", nm, tname(t))
    if (id >= M_COUNT) BAD();
    if (id <= M_CalculateLevelOfDetailUnclamped) {
        if (!tex || t->rw || ob == O_2DMS || ob == O_2DMSA) BAD();
        bool lod = id >= M_CalculateLevelOfDetail; int lodc = ob == O_1D || ob == O_1DA ? 1 : ob == O_2D || ob == O_2DA ? 2 : 3;
        int k = id == M_SampleGrad ? 4 : id == M_SampleLevel || id == M_SampleBias || id == M_SampleCmp || id == M_SampleCmpLevelZero || (id >= M_GatherCmp && id <= M_GatherCmpAlpha) ? 3 : 2;
        bool four = id == M_GatherRed || id == M_GatherGreen || id == M_GatherBlue || id == M_GatherAlpha || (id > M_GatherCmp && id <= M_GatherCmpAlpha);
        if (!lod && n > k) { // sau độ lệch: giới hạn mip (nếu có), rồi trạng thái ánh xạ
            bool cl = id == M_Sample || id == M_SampleBias || id == M_SampleGrad || id == M_SampleCmp; int p = k + (!on ? 0 : four && n - k >= 4 ? 4 : 1), q = p; if (p < n && a[p]->t->k == K_NUM && cl) { CAST(p, T_F1); e->clamp = a[p++]; }
            if (p < n) { need_lvalue(a[p]); e->stat = a[p++]; }
            if (p == n) e->n = n = q < n ? q : n;
        }
        args_n(at, n, k, k + (four ? 5 : 2), nm); if (a[0]->t->k != K_OBJ || (a[0]->t->ob != O_SAMPLER && a[0]->t->ob != O_SAMPCMP && a[0]->t->ob != O_LEGACY)) err(at, 3013, "'%s': sampler expected", nm);
        CAST(1, tvec(B_FLOAT, lod ? lodc : cn));
        if (id == M_SampleGrad) { CAST(2, tvec(B_FLOAT, lodc)); CAST(3, tvec(B_FLOAT, lodc)); } else if (k == 3) CAST(2, T_F1);
        if (n > k) { if (four && n >= k + 4) { for (int i = k; i < k + 4; i++) CAST(i, tvec(B_INT, on)); } else if (!on || lod) args_n(at, n, k, k, nm); else CAST(k, tvec(B_INT, on)); }
        e->t = lod || id == M_SampleCmp || id == M_SampleCmpLevelZero ? T_F1 : id >= M_Gather ? tvec(t->el->base, 4) : tex_ret(t); return e;
    }
    if (id == M_GetDimensions) { if (!n || !(tex || ob == O_BUFFER || ob == O_STRUCT || ob == O_BYTE || ob == O_APPEND || ob == O_CONSUME)) BAD(); for (int i = 0; i < n; i++) if (i || !lvalue(a[0])) { if (i) need_lvalue(a[i]); else CAST(0, T_U1); } e->t = &t_void; return e; }
    if (id == M_GetSamplePosition) { args_n(at, n, 1, 1, nm); CAST(0, T_I1); e->t = tvec(B_FLOAT, 2); return e; }
    if (id == M_Load && ob == O_BYTE) { args_n(at, n, 1, 2, nm); CAST(0, T_U1); e->t = T_U1; return e; }
    if (id == M_Load) {
        if (ob == O_STRUCT || ob == O_BUFFER) { args_n(at, n, 1, 2, nm); CAST(0, T_I1); e->t = t->el; return e; }
        if (!tex) BAD();
        if (ob == O_2DMS || ob == O_2DMSA) { args_n(at, n, 2, 4, nm); CAST(0, tvec(B_INT, cn)); CAST(1, T_I1); if (n > 2) CAST(2, tvec(B_INT, 2)); } else { args_n(at, n, 1, 3, nm); CAST(0, tvec(B_INT, t->rw ? cn : cn + 1)); if (n > 1) CAST(1, tvec(B_INT, on)); }
        e->t = t->el; return e;
    }
    if (ob == O_BYTE && id >= M_Load2 && id <= M_Load4) { args_n(at, n, 1, 2, nm); CAST(0, T_U1); e->t = tvec(B_UINT, id - M_Load + 1); return e; }
    if (ob == O_BYTE && t->rw && id >= M_Store && id <= M_Store4) { args_n(at, n, 2, 2, nm); CAST(0, T_U1); CAST(1, tvec(B_UINT, id - M_Store + 1)); e->t = &t_void; return e; }
    if (ob == O_BYTE && t->rw && id >= M_InterlockedAdd) { int out = id <= M_InterlockedMax ? 2 : id == M_InterlockedExchange ? 2 : 3; args_n(at, n, out, id == M_InterlockedCompareStore ? 3 : out + 1, nm); for (int i = 0; i < n; i++) if (i < out) CAST(i, i ? (a[i]->t->base == B_INT ? T_I1 : T_U1) : T_U1); else need_lvalue(a[i]); e->t = &t_void; return e; }
    if (id == M_Append && (ob == O_APPEND || (ob >= O_POINTS && ob <= O_TRIS))) { args_n(at, n, 1, 1, nm); CAST(0, t->el); e->t = &t_void; return e; }
    if (id == M_Consume && ob == O_CONSUME) { args_n(at, n, 0, 0, nm); e->t = t->el; return e; }
    if ((id == M_IncrementCounter || id == M_DecrementCounter) && ob == O_STRUCT && t->rw) { args_n(at, n, 0, 0, nm); e->t = T_U1; return e; }
    if (id == M_RestartStrip && ob >= O_POINTS && ob <= O_TRIS) { e->t = &t_void; return e; }
    BAD();
}

// ======== biểu thức ========
static Expr *mk_index(const Tok *at, Expr *a, Expr *i) {
    Type *t = a->t; Expr *e = ex(E_INDEX, NULL, at); e->a = a;
    if (t->k == K_ARR) e->t = t->el;
    else if (t->k == K_NUM && t->sh == 2) e->t = tvec(t->base, t->c); 
    else if (t->k == K_NUM && t->sh == 1) e->t = tvec(t->base, 1);
    else if (t->k == K_OBJ && (t->ob <= O_STRUCT || t->ob == O_INPATCH || t->ob == O_OUTPATCH) && t->ob != O_2DMS && t->ob != O_2DMSA) { e->t = t->el; i = mk_cast(i, tvec(B_UINT, t->ob <= O_BUFFER ? coord_n(t) : 1), false); e->b = i; return e; }
    else err(at, 3121, "array, matrix, vector, or indexable object type expected in index expression");
    e->b = mk_cast(i, i->t->base == B_UINT ? T_U1 : T_I1, false); return e;
}
static Expr *mk_swizzle(const Tok *at, Expr *a, const Tok *nm) {
    static const char *set[2] = { "xyzw", "rgba" }; Type *t = a->t;
    if (t->sh == 2) { // _m00 hay _11
        Expr *e = ex(E_MSWZ, NULL, at); e->a = a; int i = 0, k = 0; const char *s = nm->s;
        while (i < nm->n) { bool m = i + 1 < nm->n && s[i + 1] == 'm'; if (s[i] != '_' || k == 4 || i + 2 + m >= nm->n) goto bad; int r = s[i + 1 + m] - (m ? '0' : '1'), c = s[i + 2 + m] - (m ? '0' : '1'); if (r < 0 || r >= t->r || c < 0 || c >= t->c) goto bad; e->mr[k] = (u8)r; e->mc[k++] = (u8)c; i += 3 + m; }
        e->nsw = (u8)k; e->t = tvec(t->base, k); return e;
    }
    if (nm->n > 4) goto bad;
    for (int s = 0; s < 2; s++) { Expr *e = ex(E_SWZ, tvec(t->base, nm->n), at); e->a = a; e->nsw = (u8)nm->n; int i; for (i = 0; i < nm->n; i++) { const char *p = strchr(set[s], nm->s[i]); if (!p || p - set[s] >= t->c) break; e->sw[i] = (u8)(p - set[s]); } if (i == nm->n) return e; }
bad: err(nm, 3018, "invalid subscript '%.*s'", nm->n, nm->s);
}
static Expr *mk_init(const Tok *at, Type *t, Expr **a, int n) { // gom mọi thành phần của a vào t theo thứ tự
    if (t->base==B_DOUBLE) {
        if (n!=1) err(at,3014,"double requires one argument");
        return mk_cast(a[0],t,true);
    }
    int have = 0; for (int i = 0; i < n; i++) { int k = comps(a[i]->t); if (!k) err(a[i]->at, 3037, "constructors only defined for numeric base types"); have += k; }
    if (t->k == K_ARR && !t->count) { int k = comps(t->el); if (!k || have % k) err(at, 3037, "initializer does not match type"); t->count = have / k; }
    int want = comps(t); if (have != want) { if (have == 1 && n == 1 && t->k == K_NUM) return mk_cast(a[0], t, true); if (t->k == K_NUM && n) err(at, 3014, "incorrect number of arguments to numeric-type constructor"); err(at, 3037, "initializer does not match type '%s': expected %d components, got %d", tname(t), want, have); }
    Expr *e = ex(E_INIT, t, at); e->arg = a; e->n = n; return e;
}
static void init_list(Expr ***a, int *n, int *cap) { need('{'); deeper(); while (!eat('}')) { if (isp(tk(), '{')) init_list(a, n, cap); else { *a = grow(*a, *n, cap, sizeof(Expr *)); (*a)[(*n)++] = assign_expr(); } if (!eat(',')) { need('}'); break; } } cc->depth--; }
static Expr **call_args(int *n) { Expr **a = NULL; int c = 0; *n = 0; if (eat(')')) return al(sizeof(Expr *) * 8); do { a = grow(a, *n, &c, sizeof(Expr *)); a[(*n)++] = assign_expr(); } while (eat(',')); need(')'); return a; }
static Expr *mk_call(const Tok *at, const char *nm, Expr **a, int n) {
    Sym *s = sym_get(nm, strlen(nm)); if (s && s->kind != SY_FUNC) err(at, 3005, "'%s': identifier represents a variable, not a function", nm);
    Func *best = NULL; int bc = 1 << 30; bool amb = false;
    for (Func *f = s ? s->p : NULL; f; f = f->next) {
        int cost = 0; if (n > f->n) continue;
        for (int i = 0; i < f->n && cost >= 0; i++) { if (i >= n) { if (!f->p[i]->init) cost = -1; continue; } int c = f->p[i]->t->k == K_OBJ ? (same(f->p[i]->t, a[i]->t) || (a[i]->t->k == K_OBJ && a[i]->t->ob == O_LEGACY && f->p[i]->t->ob == O_SAMPLER) ? 0 : -1) : conv_cost(a[i]->t, f->p[i]->t); cost = c < 0 ? -1 : cost + c; }
        if (cost < 0) continue;
        if (cost < bc) { bc = cost; best = f; amb = false; } else if (cost == bc) amb = true;
    }
    int id = -1; for (int i = 0; i < I_COUNT; i++) if (!strcmp(intr[i].n, nm)) id = i;
    if (!best) { if (id >= 0) return mk_intrin(at, id, a, n); if (s) err(at, 3013, "'%s': no matching %d parameter function", nm, n); if (!strcmp(nm, "noise")) err_hr(E_NOTIMPL_, at, 4532, "cannot map expression to this instruction set"); err(at, 3004, "undeclared identifier '%s'", nm); }
    if (amb && bc) err(at, 3067, "'%s': ambiguous function call", nm);
    Expr *e = ex(E_CALL, best->ret, at); e->fn = best; e->n = best->n; e->arg = al(sizeof(Expr *) * (size_t)(best->n + 1));
    for (int i = 0; i < best->n; i++) { Var *p = best->p[i]; if (i >= n) { e->arg[i] = p->init; continue; } if (p->out) need_lvalue(a[i]); e->arg[i] = p->out || p->t->k == K_OBJ ? a[i] : mk_cast(a[i], p->t, false); }
    return e;
}
static Type *method_home(Type *t, const char *nm) { for (; t; t = t->up) { char *q = method_name(t, nm); if (sym_get(q, strlen(q))) return t; } return NULL; }
static Expr *mk_member(const Tok *at, Expr *self, const char *nm) { // sau dấu ( : gọi phương thức của lớp hoặc của lớp cha
    int n; Expr **args = call_args(&n), **all = al((size_t)(n + 1) * sizeof *all); Type *h = method_home(self->t, nm); if (!h) h = self->t;
    for (Type *t = self->t; t != h; t = t->up) { Expr *m = ex(E_MEMBER, t->up, at); m->a = self; self = m; } // phần của lớp cha nằm ở đầu
    all[0] = self; memcpy(all + 1, args, (size_t)n * sizeof *args); return mk_call(at, method_name(h, nm), all, n + 1);
}
static Expr *var_ref(Var *v, const Tok *at) { Expr *e = ex(E_VAR, v->t, at); e->v = v; return e; }
static Expr *primary(void) {
    const Tok *t = tk();
    if (t->k==TK_FLOAT && t->n>=2 && (t->s[t->n-1]=='L' || t->s[t->n-1]=='l')) {
        double d=strtod(dupn(t->s,t->n),NULL);
        Expr *e=ex(E_CONST,tvec(B_DOUBLE,1),t); e->im=al(8); memcpy(e->im,&d,8);
        cc->at++; return e;
    }
    if (t->k == TK_INT || t->k == TK_UINT || t->k == TK_FLOAT) { cc->at++; return mk_int(t, t->k == TK_INT ? B_INT : t->k == TK_UINT ? B_UINT : B_FLOAT, t->u); }
    if (eat('(')) { Expr *e = expr(); need(')'); return e; }
    if (t->k != TK_ID) unexpected();
    if (is(t, "true") || is(t, "false")) { cc->at++; return mk_int(t, B_BOOL, t->s[0] == 't' ? ~0u : 0); }
    Type *ty = type_try(true);
    if (ty) { need('('); int n; Expr **a = call_args(&n); if (ty->k != K_NUM) err(t, 3037, "constructors only defined for numeric base types"); return mk_init(t, ty, a, n); }
    if ((is(t, "printf") || is(t, "errorf")) && isp(&t[1], '(') && !sym_get(t->s, (size_t)t->n)) { // chỉ để gỡ lỗi: không có lớp gỡ lỗi thì không làm gì
        cc->at += 2; if (tk()->k != TK_STR) unexpected(); do { if (tk()->k == TK_STR) cc->at++; else assign_expr(); } while (eat(',')); need(')'); Expr *e = ex(E_INTRIN, &t_void, t); e->op = I_abort; return e;
    }
    char *nm = path_ident();
    if (eat('(')) { if (cc->owner && method_home(cc->owner, nm)) return mk_member(t, var_ref(cc->self, t), nm); int n; Expr **a = call_args(&n); return mk_call(t, nm, a, n); }
    Sym *s = sym_get(nm, strlen(nm));
    if (s && s->kind==SY_FIELD) { Expr *e=NEW(Expr); *e=*(Expr *)s->p; e->at=t; return e; }
    if (!s || s->kind != SY_VAR) err(t, 3004, "undeclared identifier '%s'", nm);
    return var_ref(s->p, t);
}
static Expr *postfix(void) {
    Expr *e = primary();
    for (;;) {
        const Tok *t = tk();
        if (eat('[')) {
            if (e->k == E_METHOD && e->op == -1) { Expr *mip = expr(); need(']'); need('['); Expr *c = expr(); need(']'); Type *o = e->a->t; Expr *x = ex(E_METHOD, o->el, t); x->op = M_Load; x->a = e->a; x->mips = true; x->n = 2; x->arg = al(sizeof(Expr *) * 2); x->arg[0] = mk_cast(c, tvec(B_INT, coord_n(o)), false); x->arg[1] = mk_cast(mip, T_I1, false); e = x; continue; }
            Expr *i = expr(); need(']'); e = mk_index(t, e, i); continue;
        }
        if (eat('.')) {
            const Tok *nt = tk(); char *nm = ident(); Type *ty = e->t;
            if (ty->k==K_STRUCT && eat('(')) { e=mk_member(nt,e,nm); continue; }
            if (ty->k == K_STRUCT) { int i = 0; while (i < ty->nf && strcmp(ty->f[i].name, nm)) i++; if (i == ty->nf) err(nt, 3018, "invalid subscript '%s'", nm); Expr *m = ex(E_MEMBER, ty->f[i].t, nt); m->a = e; m->fld = i; e = m; continue; }
            if (ty->k == K_OBJ) { if (!strcmp(nm, "mips") && !ty->rw) { Expr *m = ex(E_METHOD, ty, nt); m->op = -1; m->a = e; e = m; continue; } if (!eat('(')) err(nt, 3018, "invalid subscript '%s'", nm); int n; Expr **a = call_args(&n); e = mk_method(nt, e, nm, a, n); continue; }
            if (ty->k != K_NUM) err(nt, 3018, "invalid subscript '%s'", nm);
            e = mk_swizzle(nt, e, nt); continue;
        }
        if (isp(t, P2('+', '+')) || isp(t, P2('-', '-'))) { cc->at++; need_lvalue(e); Expr *x = ex(E_INCDEC, e->t, t); x->a = e; x->op = t->u == P2('+', '+') ? 1 : -1; e = x; continue; }
        return e;
    }
}
static Expr *unary(void) {
    const Tok *t = tk(); deeper(); Expr *r;
    if (eat('-') || eat('~') || eat('!')) { Expr *a = unary(); if (a->t->k != K_NUM) err(t, 3022, "scalar, vector, or matrix expected"); if (t->u == '~' && a->t->base == B_FLOAT) err(t, 3535, "bitwise operations not supported on floating-point types"); Type *ty = t->u == '!' ? tbase(a->t, B_BOOL) : a->t->base == B_BOOL ? tbase(a->t, B_INT) : a->t; r = ex(E_UN, ty, t); r->op = (int)t->u; r->a = mk_cast(a, ty, false); }
    else if (eat('+')) r = unary();
    else if (isp(t, P2('+', '+')) || isp(t, P2('-', '-'))) { cc->at++; Expr *a = unary(); need_lvalue(a); r = ex(E_INCDEC, a->t, t); r->a = a; r->pre = true; r->op = t->u == P2('+', '+') ? 1 : -1; }
    else if (isp(t, '(') && t[1].k == TK_ID) {
        int save = cc->at; cc->at++; Mods m = { 0 }; mods(&m); Type *ty = type_try(true);
        if (ty) { ty = isp(tk(), '[') ? dims(ty, false) : ty; if (eat(')')) { Expr *a = unary(); r = mk_cast(a, ty, true); cc->depth--; return r; } }
        cc->at = save; r = postfix();
    } else r = postfix();
    cc->depth--; return r;
}
static int prec(u32 p) {
    switch (p) { case P2('|', '|'): return 1; case P2('&', '&'): return 2; case '|': return 3; case '^': return 4; case '&': return 5; case P2('=', '='): case P2('!', '='): return 6; case '<': case '>': case P2('<', '='): case P2('>', '='): return 7; case P2('<', '<'): case P2('>', '>'): return 8; case '+': case '-': return 9; case '*': case '/': case '%': return 10; default: return 0; }
}
static Expr *binary(int lv) { Expr *a = unary(); for (;;) { const Tok *t = tk(); int p = t->k == TK_P ? prec(t->u) : 0; if (!p || p <= lv) return a; cc->at++; Expr *b = binary(p); a = mk_bin(t, t->u, a, b); } }
static Expr *assign_expr(void) {
    deeper(); Expr *a = binary(0); const Tok *t = tk(); Expr *r = a;
    if (eat('?')) {
        Expr *b = assign_expr(); need(':'); Expr *c = assign_expr(); Expr *l[3] = { b, c, a }; r = ex(E_COND, NULL, t);
        if (b->t->k == K_NUM && c->t->k == K_NUM) { Type *ty = common(l, 2, -1, t); if (a->t->sh == 1 && a->t->c > 1 && !ty->sh) ty = tvec(ty->base, a->t->c); r->b = mk_cast(b, ty, false); r->c = mk_cast(c, ty, false); r->t = ty; r->a = mk_cast(a, a->t->r * a->t->c == 1 ? T_B1 : tbase(ty, B_BOOL), false); }
        else { if (!same(b->t, c->t)) err(t, 3020, "type mismatch between conditional values"); r->t = b->t; r->b = b; r->c = c; r->a = mk_cast(a, T_B1, false); }
    } else if (t->k == TK_P) switch (t->u) {
        case '=': cc->at++; r = mk_assign(t, 0, a, assign_expr()); break;
        case P2('+', '='): case P2('-', '='): case P2('*', '='): case P2('/', '='): case P2('%', '='): case P2('&', '='): case P2('|', '='): case P2('^', '='): cc->at++; r = mk_assign(t, t->u & 255, a, assign_expr()); break;
        case P3('<', '<', '='): case P3('>', '>', '='): cc->at++; r = mk_assign(t, t->u & 0xffff, a, assign_expr()); break;
        default: break;
    }
    cc->depth--; return r;
}
static Expr *expr(void) { Expr *a = assign_expr(); while (isp(tk(), ',')) { const Tok *t = adv(); Expr *b = assign_expr(); Expr *e = ex(E_COMMA, b->t, t); e->a = a; e->b = b; a = e; } return a; }

// ======== khai báo và câu lệnh ========
static Expr *initializer(Type **t) { // sau dấu =
    if (isp(tk(), '{')) { const Tok *at = tk(); Expr **a = NULL; int n = 0, c = 0; init_list(&a, &n, &c); if ((*t)->k == K_ARR && !(*t)->count) *t = tarr((*t)->el, 0); return mk_init(at, *t, a, n); }
    Expr *e = assign_expr(); if ((*t)->k == K_ARR && !(*t)->count && e->t->k == K_ARR) *t = e->t; return mk_cast(e, *t, false);
}
static void skip_block(void) { int d = 0; do { if (isp(tk(), '{')) d++; else if (isp(tk(), '}')) d--; if (tk()->k == TK_EOF) unexpected(); cc->at++; } while (d); }
static Stmt *st(int k, const Tok *at) { Stmt *s = NEW(Stmt); s->k = (u8)k; s->at = at; return s; }
static Stmt *statement(void);
static Var *var_new(const char *nm, Type *t, const Tok *at) { Var *v = NEW(Var); v->name = nm; v->t = t; v->at = at; v->reg = v->slot = v->icb = v->rid = -1; v->count = 1; return v; }
static Stmt *local_decl(const Mods *m, Type *b) {
    Stmt *first = NULL, **tail = &first; b = with_major(b, m);
    do {
        const Tok *at = tk(); char *nm = ident(); Type *t = dims(b, true); if (t->k == K_VOID) err(at, 3038, "'%s': cannot declare a variable of type void", nm);
        Var *v = var_new(nm, t, at); v->is_static = m->st; v->is_const = m->con; if (eat(':')) semantic();
        Expr *i = NULL; if (eat('=')) { i = initializer(&t); v->t = t; } else if (t->k == K_ARR && !t->count) err(at, 3074, "'%s': implicit array missing initial value", nm);
        sym_add(nm, SY_VAR, v); v->init = i;
        if (m->st) { cc->glob = grow(cc->glob, cc->ng, &cc->cg, sizeof(Var *)); cc->glob[cc->ng++] = v; continue; } // static cục bộ: khởi tạo một lần ở đầu
        Stmt *s = st(S_DECL, at); s->v = v; s->e = i; *tail = s; tail = &s->next;
    } while (eat(','));
    need(';'); Stmt *g = st(S_BLOCK, tk()); g->a = first; return g;
}
static Stmt *block(void) { need('{'); cc->scope++; Stmt *g = st(S_BLOCK, tk()), **tail = &g->a; while (!eat('}')) { Stmt *s = statement(); *tail = s; while (*tail) tail = &(*tail)->next; } scope_pop(); return g; }
static Expr *cond_expr(void) { Expr *e = expr(); if (e->t->k != K_NUM || e->t->r * e->t->c != 1) err(e->at, 3019, "if statement conditional expressions must evaluate to a scalar"); return mk_cast(e, T_B1, false); }
static int rflow(const Stmt *s);
static bool ends(const Stmt *s) { // danh sách câu chắc chắn rời khỏi nhánh case
    for (; s; s = s->next) {
        if (s->k == S_BREAK || s->k == S_CONTINUE || s->k == S_RETURN || s->k == S_DISCARD) return true;
        if (s->k == S_BLOCK && ends(s->a)) return true;
        if (s->k == S_IF && s->b && ends(s->a) && ends(s->b)) return true;
        if ((s->k == S_SWITCH || s->k == S_FOR || s->k == S_WHILE || s->k == S_DO) && rflow(s->a) & 1) return true;
    }
    return false;
}
static bool leaves(const Stmt *s, bool brk) { // có đường ra khỏi vòng lặp; brk: break còn thuộc về vòng đang xét
    for (; s; s = s->next) {
        if (s->k == S_RETURN || s->k == S_DISCARD || (s->k == S_BREAK && brk)) return true;
        bool in = brk && s->k != S_SWITCH && s->k != S_FOR && s->k != S_WHILE && s->k != S_DO;
        if (leaves(s->a, in) || leaves(s->b, in)) return true;
    }
    return false;
}
static void loop_check(const Stmt *s) { u32 v = 1; int b; if ((!s->e || (fold_expr(s->e, &v, &b) && v)) && !leaves(s->a, true)) err(s->at, 3696, "infinite loop detected - loop never exits"); }
static Stmt *statement(void) {
    deeper(); const Tok *t = tk(); Stmt a = { 0 }, *s;
    while (isp(tk(), '[')) { cc->at++; const Tok *w = tk(); ident(); if (is(w, "unroll")) { a.unroll = true; if (eat('(')) { a.count = const_int(); need(')'); } } else if (is(w, "loop")) a.loop = true; else if (is(w, "flatten")) a.flatten = true; else if (is(w, "branch")) a.branch = true; else if (eat('(')) { while (!eat(')')) { if (tk()->k == TK_EOF) unexpected(); cc->at++; } } need(']'); }
    t = tk();
    if (isp(t, '{')) { s = block(); goto done; }
    if (eat(';')) { s = st(S_BLOCK, t); goto done; }
    if (eatw("if")) { s = st(S_IF, t); need('('); s->e = cond_expr(); need(')'); cc->scope++; s->a = statement(); scope_pop(); if (eatw("else")) { cc->scope++; s->b = statement(); scope_pop(); } }
    else if (eatw("for")) {
        s = st(S_FOR, t); need('('); cc->scope++; if (!eat(';')) { Mods m = { 0 }; mods(&m); int save = cc->at; Type *ty = type_try(true); if (ty && tk()->k == TK_ID) s->init = local_decl(&m, ty); else { cc->at = save; s->init = st(S_EXPR, t); s->init->e = expr(); need(';'); } }
        if (!isp(tk(), ';')) s->e = cond_expr(); need(';'); if (!isp(tk(), ')')) s->step = expr(); need(')'); cc->loops++; s->a = statement(); cc->loops--;
        // fxc để biến đếm sống tiếp sau vòng for: chỗ gọi khai lại vẫn hợp lệ vì tra tên lấy cái mới nhất
        Sym *keep[8]; int nk = 0; for (Stmt *d = s->init && s->init->k == S_BLOCK ? s->init->a : NULL; d && nk < 8; d = d->next) if (d->v) keep[nk++] = sym_get(d->v->name, strlen(d->v->name));
        scope_pop(); for (int i = 0; i < nk; i++) if (keep[i] && !sym_get(keep[i]->name, strlen(keep[i]->name))) sym_add(keep[i]->name, SY_VAR, keep[i]->p);
    }
    else if (eatw("while")) { s = st(S_WHILE, t); need('('); s->e = cond_expr(); need(')'); cc->loops++; cc->scope++; s->a = statement(); scope_pop(); cc->loops--; }
    else if (eatw("do")) { s = st(S_DO, t); cc->loops++; cc->scope++; s->a = statement(); scope_pop(); cc->loops--; if (!eatw("while")) unexpected(); need('('); s->e = cond_expr(); need(')'); need(';'); }
    else if (eatw("switch")) {
        s = st(S_SWITCH, t); need('('); s->e = expr(); if (s->e->t->k != K_NUM) err(t, 3022, "scalar expected"); s->e = mk_cast(s->e, s->e->t->base == B_UINT ? T_U1 : T_I1, false); need(')'); need('{'); cc->scope++; cc->switches++; Stmt **tail = &s->a;
        while (!eat('}')) { Stmt *c; const Tok *at = tk(); if (eatw("case")) { c = st(S_CASE, at); c->val = const_int(); need(':'); } else if (eatw("default")) { c = st(S_CASE, at); c->is_default = true; need(':'); } else c = statement(); *tail = c; while (*tail) tail = &(*tail)->next; }
        cc->switches--; scope_pop();
        for (Stmt *c = s->a; c; ) { // nhánh có lệnh thì phải tự kết thúc
            while (c && c->k == S_CASE) c = c->next;
            Stmt *from = c, *last = NULL; while (c && c->k != S_CASE) { last = c; c = c->next; }
            if (!from || !c) break; /* nhánh cuối: rơi ra khỏi switch, nhận */
            Stmt *cut = last->next; last->next = NULL; bool ok = ends(from); last->next = cut; if (!ok) err(from->at, 3533, "non-empty case statements must have break or return");
        }
    }
    else if (eatw("break")) { if (!cc->loops && !cc->switches) err(t, 3518, "break must be inside loop or switch"); s = st(S_BREAK, t); need(';'); } else if (eatw("continue")) { if (!cc->loops) err(t, 3519, "continue must be inside loop"); s = st(S_CONTINUE, t); need(';'); } else if (eatw("discard")) { s = st(S_DISCARD, t); need(';'); }
    else if (eatw("return")) { s = st(S_RETURN, t); if (!isp(tk(), ';')) { s->e = expr(); if (cc->cur->ret->k == K_VOID) { if (s->e->t->k != K_VOID) err(t, 3079, "'%s': void functions cannot return a value", cc->cur->name); } else s->e = mk_cast(s->e, cc->cur->ret, false); } else if (cc->cur->ret->k != K_VOID) err(t, 3080, "'%s': function must return a value", cc->cur->name); need(';'); }
    else if (is(t, "typedef")) { cc->at++; Mods m = { 0 }; mods(&m); Type *b = type_try(false); if (!b) unexpected(); char *nm = ident(); sym_add(nm, SY_TYPE, with_major(dims(b, false), &m)); need(';'); s = st(S_BLOCK, t); }
    else {
        Mods m = { 0 }; bool mod = mods(&m); int save = cc->at; Type *ty = type_try(false);
        if (ty && (tk()->k == TK_ID || (isp(tk(), ';') && ty->k == K_STRUCT))) { mods(&m); if (eat(';')) s = st(S_BLOCK, t); else s = local_decl(&m, ty); }
        else { if (mod) unexpected(); cc->at = save; s = st(S_EXPR, t); s->e = expr(); need(';'); }
    }
done: if (s->k == S_FOR || s->k == S_WHILE || s->k == S_DO) loop_check(s);
    s->unroll |= a.unroll; s->loop |= a.loop; s->flatten |= a.flatten; s->branch |= a.branch; if (a.count) s->count = a.count; cc->depth--; return s;
}
static int cb_size(const Type *t); 
static int cb_place(int off, const Type *t) { int z = cb_size(t); bool big = t->k == K_ARR || t->k == K_STRUCT || (t->k == K_NUM && t->sh == 2 && (t->rowm ? t->r : t->c) > 1); return big || cc->major < 4 || (off & 15) + z > 16 ? (off + 15) & ~15 : off; }
static int cb_size(const Type *t) {
    if (t->k == K_NUM) return t->sh < 2 ? t->c * 4 : t->rowm ? (t->r - 1) * 16 + t->c * 4 : (t->c - 1) * 16 + t->r * 4;
    if (t->k == K_ARR) { int e = cb_size(t->el); return (t->count - 1) * ((e + 15) & ~15) + e; }
    if (t->k == K_STRUCT) { int o = 0; for (int i = 0; i < t->nf; i++) { o = cb_place(o, t->f[i].t); o += cb_size(t->f[i].t); } return o; }
    return 0;
}
static int cb_field(const Type *t, int k) { int o = 0; for (int i = 0; ; i++) { o = cb_place(o, t->f[i].t); if (i == k) return o; o += cb_size(t->f[i].t); } }
static int sb_field(const Type *t, int k) { int o = 0; for (int i = 0; i < k; i++) o += comps(t->f[i].t) * 4; return o; }
static bool has_obj(const Type *t) { if (t->k == K_OBJ) return true; if (t->k == K_ARR) return has_obj(t->el); if (t->k == K_STRUCT) for (int i = 0; i < t->nf; i++) if (has_obj(t->f[i].t)) return true; return false; }
static Cb *cb_new(const char *nm) { if (cc->ncb >= 60) err(tk(), 3059, "too many constant buffers"); Cb *b = NEW(Cb); b->name = nm; b->reg = -1; b->range=cc->ncb; cc->cbs[cc->ncb++] = b; return b; }
static void cb_add(Cb *b, Var *v, int pack) { v->cb = b; v->off = pack >= 0 ? pack : cb_place(b->size, v->t); int e = v->off + cb_size(v->t); if (e > b->size) b->size = e; if (b->size > 65536) err(v->at, 3059, "constant buffer too large"); b->v = grow(b->v, b->n, &b->cap, sizeof(Var *)); b->v[b->n++] = v; }
static struct FxVal *fx_annot(void); static void fx_technique(void); static void fx_state_decl(const Tok *t); static bool fx_global(Var *v, Type *el);
static void suffixes(Var *v, char *cls, int *pack) { // : SEMANTIC, : register(..), : packoffset(..)
    while (eat(':')) {
        if (eatw("register")) {
            need('('); const Tok *t=tk(); char *r=ident();
            if (eat(',')) {
                const Tok *at=tk(); char *spec=ident();
                if (strncmp(spec,"space",5)) { r=spec; spec=eat(',')?ident():NULL; }
                if (spec) {
                    if (!sm51() || strncmp(spec,"space",5) || !isdigit((u8)spec[5]))
                        err(at,3000,"expected spaceN in shader model 5.1");
                    char *end; unsigned long long space=strtoull(spec+5,&end,10);
                    if (*end || space>=UINT32_MAX) err(at,3591,"invalid register space");
                    v->space=(u32)space;
                }
            }
            char c = (char)tolower((u8)r[0]); if (!isdigit((u8)r[1]) && r[1]) err(t, 3000, "invalid register specification"); *cls = c; v->reg = atoi(r + 1); v->user = true; if (v->reg > 65535) err(t, 3591, "incorrect register number"); if (eat('[')) { v->reg += const_int(); need(']'); } need(')');
        } else if (eatw("packoffset")) { need('('); const Tok *t = tk(); char *r = ident(); int c = 0; if (eat('.')) { char *m = ident(); const char *p = strchr("xyzw", m[0]), *q = strchr("rgba", m[0]); c = p && *p ? (int)(p - "xyzw") : q && *q ? (int)(q - "rgba") : 0; if (p && *p) c = m[0] == 'x' ? 0 : m[0] == 'y' ? 1 : m[0] == 'z' ? 2 : 3; else c = m[0] == 'r' ? 0 : m[0] == 'g' ? 1 : m[0] == 'b' ? 2 : 3; } if (r[0] != 'c') err(t, 3000, "invalid packoffset"); *pack = atoi(r + 1) * 16 + c * 4; if (*pack < 0 || *pack > 65535) err(t, 3000, "invalid packoffset"); need(')'); }
        else v->sem = semantic();
    }
    if (cc->fx) { if (isp(tk(), '<')) v->ann = fx_annot(); }
    else if (isp(tk(), '<')) { while (!eat('>')) { if (tk()->k == TK_EOF) unexpected(); cc->at++; } } // chú giải của effect
}
static void glob_add(Var *v) { v->global = true; char *q = in_space((char *)v->name); { Sym *o = sym_find(q, strlen(q)); if (o && !o->scope && o->kind == SY_VAR) err(v->at, 3003, "redefinition of '%s'", v->name); } cc->glob = grow(cc->glob, cc->ng, &cc->cg, sizeof(Var *)); cc->glob[cc->ng++] = v; sym_add(q, SY_VAR, v); }
static void cbuffer_decl(bool tb) {
    char *nm = tk()->k == TK_ID ? ident() : "cb"; Cb *b = cb_new(nm); b->tb = tb; Var tmp = { .reg = -1 }; char cls = 0; int pack = -1; suffixes(&tmp, &cls, &pack); b->reg = tmp.reg; b->space=tmp.space; need('{');
    while (!eat('}')) {
        Mods m = { 0 }; mods(&m); Type *ty = type_try(false); if (!ty) unexpected(); mods(&m); ty = with_major(ty, &m); if (eat(';')) continue;
        do { const Tok *at = tk(); char *v = ident(); Var *x = var_new(v, dims(ty, false), at); int pk = -1; char c = 0; suffixes(x, &c, &pk); x->reg = -1; if (eat('=')) { Type *it = x->t; x->init = initializer(&it); } if (has_obj(x->t)) { glob_add(x); continue; } cb_add(b, x, pk); glob_add(x); } while (eat(','));
        need(';');
    }
    eat(';');
}
static Cb *globals_cb(void) { for (int i = 0; i < cc->ncb; i++) if (!strcmp(cc->cbs[i]->name, "$Globals")) return cc->cbs[i]; return cb_new("$Globals"); }
static void function(Type *ret, char *nm, const Tok *at, const Mods *m, Type *owner) {
    Func *f = NEW(Func); f->name = nm; f->ret = with_major(ret, m); f->at = at; f->exported = m->exp; int cap = 0; cc->scope++;
    if (owner) {
        Var *self=var_new("this",owner,at);
        self->in=true;
        f->p=grow(NULL,0,&cap,sizeof(Var *)); f->p[f->n++]=self;
        sym_add("this",SY_VAR,self); cc->owner = owner; cc->self = self;
        for (int i=0;i<owner->nf;i++) {
            Expr *field=ex(E_MEMBER,owner->f[i].t,at);
            field->a=var_ref(self,at); field->fld=i;
            sym_add(owner->f[i].name,SY_FIELD,field);
        }
    }
    if (!eat(')')) { do {
        Mods pm = { 0 }; mods(&pm); Type *ty = type_try(false); if (!ty) unexpected(); mods(&pm); if (ty->k == K_VOID && isp(tk(), ')')) break;
        const Tok *pt = tk(); char *pn = tk()->k == TK_ID ? ident() : fmts("$p%d", f->n); Var *v = var_new(pn, dims(with_major(ty, &pm), true), pt); v->in = pm.in || !pm.out; v->out = pm.out; v->interp = pm.interp; v->is_const = pm.con; v->prim = pm.prim; v->is_static = pm.uni && !pm.in && !pm.out; char c = 0; int pk = -1; suffixes(v, &c, &pk);
        if (eat('=')) { Type *it = v->t; v->init = initializer(&it); }
        f->p = grow(f->p, f->n, &cap, sizeof(Var *)); f->p[f->n++] = v; sym_add(pn, SY_VAR, v);
    } while (eat(',')); need(')'); }
    Var tmp = { 0 }; char c = 0; int pk = -1; suffixes(&tmp, &c, &pk); f->sem = tmp.sem;
    // gộp với khai báo trước cùng tham số, hoặc thêm bản nạp chồng
    int sc = cc->scope; Sym *s = sym_get(nm, strlen(nm)); Func *old = NULL;
    for (Func *o = s && s->kind == SY_FUNC ? s->p : NULL; o; o = o->next) { if (o->n != f->n) continue; bool eq = true; for (int i = 0; i < f->n; i++) if (!same(o->p[i]->t, f->p[i]->t) || o->p[i]->out != f->p[i]->out) eq = false; if (eq) old = o; }
    if (old) { if (isp(tk(), '{')) { if (old->body) err(at, 3003, "redefinition of '%s'", nm); old->p = f->p; old->ret = f->ret; if (f->sem) old->sem = f->sem; } f = old; }
    else if (s && s->kind == SY_FUNC) { f->next = s->p; s->p = f; } else { cc->scope = 0; Sym *n = NEW(Sym), **h = &cc->sym[hash(nm, strlen(nm)) & 255]; n->name = nm; n->kind = SY_FUNC; n->p = f; Sym **q = h; while (*q && (*q)->scope > 0) q = &(*q)->next; n->next = *q; *q = n; cc->scope = sc; }
    if (isp(tk(), '{')) { cc->cur = f; f->body = block(); } else need(';');
    cc->owner = NULL; cc->self = NULL; scope_pop();
}
typedef struct { Func *f; u32 group[3]; bool early; u32 maxv, inst; const char *domain, *part, *topo, *pcf; u32 cps; float maxtess; } Attr;
static bool state_decl(void) { // string và các đối tượng trạng thái của effect: trình dịch shader chỉ đọc qua
    static const char *const ks[] = { "string", "String", "BlendState", "DepthStencilState", "RasterizerState", "RenderTargetView", "DepthStencilView", "VertexShader", "PixelShader", "GeometryShader", "HullShader", "DomainShader", "ComputeShader", "vertexshader", "pixelshader", "stateblock" };
    int k = cc->at; while (is(&cc->tok[k], "static") || is(&cc->tok[k], "const") || is(&cc->tok[k], "uniform")) k++;
    const Tok *t = &cc->tok[k]; if (t->k != TK_ID || t[1].k != TK_ID || sym_get(t->s, (size_t)t->n)) return false;
    bool hit = false; for (size_t i = 0; i < COUNT(ks); i++) if (is(t, ks[i])) hit = true;
    if (!hit) return false;
    if (cc->fx) { cc->at = k + 1; fx_state_decl(t); return true; }
    cc->at = k + 2; for (int d = 0; ; cc->at++) { const Tok *x = tk(); if (x->k == TK_EOF) unexpected(); if (isp(x, '{') || isp(x, '(')) d++; else if (isp(x, '}') || isp(x, ')')) d--; else if (isp(x, ';') && !d) break; }
    cc->at++; return true;
}
static void global_decl(Attr *at0) {
    const Tok *t = tk(); Mods m = { 0 };
    while (isp(tk(), '[')) { // thuộc tính của hàm
        cc->at++; const Tok *w = tk(); ident(); Expr *a[3] = { 0 }; const char *str = NULL; int n = 0;
        if (eat('(')) { do { if (tk()->k == TK_STR) { str = dupn(tk()->s + 1, tk()->n >= 2 ? (size_t)tk()->n - 2 : 0); cc->at++; } else if (n < 3) a[n++] = assign_expr(); } while (eat(',')); need(')'); }
        need(']'); u32 v[16]; int b; i32 iv[3] = { 0 }; float fv = 0; for (int i = 0; i < n; i++) { if (!fold_expr(a[i], v, &b)) err(w, 3084, "attribute value must be a literal"); if (b == B_FLOAT) { memcpy(&fv, v, 4); iv[i] = (i32)fv; } else { iv[i] = (i32)v[0]; fv = (float)iv[i]; } }
        if (is(w, "numthreads")) { if (n != 3 || iv[0] < 1 || iv[1] < 1 || iv[2] < 1 || (i64)iv[0] * iv[1] * iv[2] > 1024) err(w, 3660, "numthreads: invalid thread group size"); for (int i = 0; i < 3; i++) at0->group[i] = (u32)iv[i]; }
        else if (is(w, "earlydepthstencil")) at0->early = true; else if (is(w, "maxvertexcount")) at0->maxv = (u32)iv[0]; else if (is(w, "instance")) at0->inst = (u32)iv[0]; else if (is(w, "domain")) at0->domain = str; else if (is(w, "partitioning")) at0->part = str; else if (is(w, "outputtopology")) at0->topo = str; else if (is(w, "patchconstantfunc")) at0->pcf = str; else if (is(w, "outputcontrolpoints")) at0->cps = (u32)iv[0]; else if (is(w, "maxtessfactor")) at0->maxtess = fv;
    }
    if (eat(';')) return;
    if (is(t, "namespace") && t[1].k == TK_ID) {
        cc->at++; const char *old = cc->space; char *nm = ident(); cc->space = old ? fmts("%s::%s", old, nm) : nm; need('{');
        while (!eat('}')) { if (tk()->k == TK_EOF) unexpected(); Attr a = { 0 }; global_decl(&a); }
        cc->space = old; return;
    }
    if (state_decl()) return;
    if (eatw("cbuffer")) { cbuffer_decl(false); return; } if (eatw("tbuffer")) { cbuffer_decl(true); return; }
    if (eatw("typedef")) { mods(&m); Type *b = type_try(false); if (!b) unexpected(); do { char *nm = ident(); sym_add(in_space(nm), SY_TYPE, with_major(dims(b, false), &m)); } while (eat(',')); need(';'); return; }
    if (is(t, "technique") || is(t, "technique10") || is(t, "technique11") || is(t, "fxgroup")) {
        if (cc->fx && is(t, "technique10")) { fx_technique(); return; }
        while (!isp(tk(), '{')) { if (tk()->k == TK_EOF) unexpected(); cc->at++; } skip_block(); return; }
    mods(&m); Type *b = type_try(false); if (!b) unexpected(); mods(&m); b = with_major(b, &m);
    if (eat(';')) return;
    do {
        const Tok *at = tk(); char *nm = ident();
        if (isp(tk(), P2(':', ':'))) { // định nghĩa phương thức ở ngoài lớp
            Sym *o = sym_get(nm, strlen(nm)); if (!o || o->kind != SY_TYPE || ((Type *)o->p)->k != K_STRUCT) unexpected();
            cc->at++; char *mn = ident(); need('('); at0->f = NULL; function(b, method_name(o->p, mn), at, &m, o->p); return;
        }
        if (isp(tk(), '(')) nm = in_space(nm);
        if (eat('(')) { if (cc->nf >= 100000) unexpected(); at0->f = NULL; int n0 = cc->nf; function(b, nm, at, &m, NULL); Sym *s = sym_get(nm, strlen(nm)); at0->f = s->p; cc->funcs = grow(cc->funcs, n0, &cc->cf, sizeof(Func *)); cc->funcs[n0] = s->p; cc->nf = n0 + 1; return; }
        Var *v = var_new(nm, dims(b, true), at); char cls = 0; int pack = -1; suffixes(v, &cls, &pack); v->is_static = m.st; { Type *o = v->t; while (o->k == K_ARR) o = o->el; if (cls && o->k == K_OBJ && cc->major >= 4 && !cc->compat) { bool ok = o->ob == O_CBUF ? cls == 'b' : o->ob == O_LEGACY ? cls == 's' || cls == 't' : cls == (o->ob == O_SAMPLER || o->ob == O_SAMPCMP ? 's' : o->rw ? 'u' : 't'); if (!ok) err(at, 3591, "'%s': invalid register type for this resource", nm); } } v->is_const = m.con; v->shared = m.shared; v->coherent = m.coherent;
        Type *el = v->t; v->count = 1; while (el->k == K_ARR) { v->count *= el->count; el = el->el; } if (v->count > 4096 && el->k == K_OBJ) err(at, 3059, "array too large");
        if (el->k == K_VOID) err(at, 3038, "'%s': cannot declare a variable of type void", nm);
        if (cc->fx && fx_global(v, el)) continue;
        if (isp(tk(), '{') && el->k == K_OBJ) skip_block(); // khối trạng thái của sampler: runtime không đọc
        if (eat('=')) { if (el->k == K_OBJ) { if (eatw("sampler_state")) skip_block(); else unexpected(); } else { v->init = initializer(&v->t); } } else if (v->t->k == K_ARR && !v->t->count) err(at, 3074, "'%s': implicit array missing initial value", nm);
        if (el->k == K_OBJ && el->ob == O_CBUF) { if (v->t->k == K_ARR) err(at, 3000, "arrays of ConstantBuffer need shader model 5.1"); Cb *cb = cb_new(nm); cb->reg = v->reg; cb->space=v->space; cb->single = true; v->t = el->el; v->reg = -1; cb_add(cb, v, 0); glob_add(v); continue; }
        if (el->k != K_OBJ && !m.st && !m.shared) { cb_add(globals_cb(), v, cls == 'c' && v->reg >= 0 ? v->reg * 16 : pack); v->is_const = true; }
        glob_add(v);
    } while (eat(','));
    need(';');
}

// ======== lệnh và thanh ghi ảo ========
enum { F_NONE, F_TEMP, F_IMM, F_CB, F_ICB, F_IN, F_OUT, F_SPEC, F_RES, F_SAMP, F_UAV, F_TGSM, F_NULL, F_STREAM };
typedef struct { u8 f, mask, sw[4]; bool neg, abs, one, nu; int i, j, rel, relc, vrel, vrelc; u32 im[4]; } Op; // F_TEMP: i = ô. F_CB: i = cbuffer, j = thanh ghi. F_IN/F_OUT: i = dòng trong chữ ký, j = đỉnh. Tài nguyên: i = rid, j = phần tử. one: mã hoá một thành phần
struct Ins { u16 op; bool sat, off, dead; u8 nd, ns; i8 of[3]; u32 ctl; int blk; Op d[2], s[6]; const Tok *at; };
struct Slot { u8 n, known; bool var, dyn; int root, len; u32 v[4]; };
struct Log { int slot; u8 known; u32 v[4]; };
typedef struct Log Log;
struct Sig { const char *name; int idx, sys, reg, stream; u8 type, start, mask, used, interp; int spec, rows; }; // rows: số hàng của mảng bắt đầu ở đây, 0 nếu là hàng tiếp theo;  // spec: loại toán hạng khi không nằm trong v#/o#
typedef struct { Type *t; bool col; int n; Op *o; } Val;
typedef struct Inl { struct Inl *up; Func *f; int ret, nret, flag; bool wrap; struct Frame *base; } Inl;
typedef struct Frame { struct Frame *up; u8 k; Stmt *s; int blk; bool broken, dyn_break, dyn_cont; } Frame; // k: 0 vòng thật, 1 switch, 2 vòng đã trải, 3 khung của hàm có return giữa chừng
static Var **res_list(void);

enum { ADD = 0, AND = 1, BREAK = 2, BREAKC = 3, CASE = 6, CONTINUE = 7, CUT = 9, DEFAULT = 10, DERIV_RTX = 11, DERIV_RTY = 12, DISCARD = 13, DIV = 14, DP2 = 15, ELSE = 18, EMIT = 19, ENDIF = 21, ENDLOOP = 22, ENDSWITCH = 23, EQ = 24, EXP = 25, FRC = 26, FTOI = 27, FTOU = 28, GE = 29, IADD = 30, IF_ = 31, IEQ = 32, IGE = 33, ILT = 34, IMAD = 35, IMAX = 36, IMIN = 37, IMUL = 38, INE = 39, INEG = 40, ISHL = 41, ISHR = 42, ITOF = 43, LD = 45, LD_MS = 46, LOG = 47, LOOP = 48, LT = 49, MAD = 50, MIN = 51, MAX = 52, MOV = 54, MOVC = 55, MUL = 56, NE = 57, NOT = 59, OR = 60, RESINFO = 61, RET = 62, ROUND_NE = 64, ROUND_NI, ROUND_PI, ROUND_Z, RSQ = 68, SAMPLE = 69, SAMPLE_C, SAMPLE_C_LZ, SAMPLE_L, SAMPLE_D, SAMPLE_B, SQRT = 75, SWITCH = 76, SINCOS = 77, UDIV = 78, ULT = 79, UGE = 80, UMAX = 83, UMIN = 84, USHR = 85, UTOF = 86, XOR = 87,
    LOD = 108, GATHER4 = 109, SAMPLE_POS = 110, SAMPLE_INFO = 111, EMIT_STREAM = 117, CUT_STREAM = 118, BUFINFO = 121, DERIV_XC = 122, DERIV_XF, DERIV_YC, DERIV_YF, GATHER4_C = 126, GATHER4_PO = 127, GATHER4_PO_C = 128, RCP = 129, F32TOF16 = 130, F16TOF32 = 131, COUNTBITS = 134, FIRSTBIT_HI = 135, FIRSTBIT_LO = 136, FIRSTBIT_SHI = 137, BFREV = 141,
    LD_UAV_TYPED = 163, STORE_UAV_TYPED = 164, LD_RAW = 165, STORE_RAW = 166, LD_STRUCTURED = 167, STORE_STRUCTURED = 168, ATOMIC_AND = 169, ATOMIC_CMP_STORE = 172, IMM_ATOMIC_ALLOC = 178, IMM_ATOMIC_CONSUME = 179, IMM_ATOMIC_IADD = 180, IMM_ATOMIC_EXCH = 184, IMM_ATOMIC_CMP_EXCH = 185, SYNC = 190, EVAL_SNAPPED = 203, EVAL_SAMPLE_INDEX = 204, EVAL_CENTROID = 205, FB_GATHER4 = 219, FB_LD = 223, FB_LD_MS, FB_LD_UAV, FB_LD_RAW, FB_LD_STRUCT, FB_SAMPLE_L, FB_SAMPLE_C_LZ, FB_SAMPLE, FB_SAMPLE_B, FB_SAMPLE_D, FB_SAMPLE_C, FULLY_MAPPED };
#define SAT_BIT (1u << 13)
#define NZ_BIT (1u << 18)

static float uf(u32 u) { float f; memcpy(&f, &u, 4); return f; }
static u32 fu(float f) { u32 u; memcpy(&u, &f, 4); return u; }
static Op opn(int f, int i) { return (Op){ .f = (u8)f, .i = i, .j = 0, .rel = -1, .vrel = -1, .sw = { 0, 1, 2, 3 } }; }
static Op imm4(u32 a, u32 b, u32 c, u32 d) { Op o = opn(F_IMM, 0); o.im[0] = a; o.im[1] = b; o.im[2] = c; o.im[3] = d; return o; }
static Op immu(u32 v) { return imm4(v, v, v, v); }
static Op immf(float v) { return immu(fu(v)); }
static Op pick(Op o, int c) { for (int k = 0; k < 4; k++) if (k != c) { o.sw[k] = o.sw[c]; o.im[k] = o.im[c]; } return o; }
static Op fill(Op o, int n) { for (int k = n; k < 4; k++) { o.sw[k] = o.sw[n - 1]; o.im[k] = o.im[n - 1]; } return o; }
static Op swiz(Op o, const u8 *s, int n) { Op r = o; for (int k = 0; k < n; k++) { r.sw[k] = o.sw[s[k]]; r.im[k] = o.im[s[k]]; } return fill(r, n); }
static int slots_new(int n, int c, bool var) {
    if (cc->ns + n > 400000) err(cc->where, 4510, "shader uses too many variables");
    int base = cc->ns; for (int i = 0; i < n; i++) { cc->slot = grow(cc->slot, cc->ns, &cc->cs, sizeof(Slot)); cc->slot[cc->ns++] = (Slot){ .n = (u8)c, .var = var, .root = base, .len = n }; } return base;
}
static Op tmp(int slot, int n) { return fill(opn(F_TEMP, slot), n); }
static void known_log(int s) { cc->log = grow(cc->log, cc->nl, &cc->cl, sizeof(Log)); Log *l = &cc->log[cc->nl++]; l->slot = s; l->known = cc->slot[s].known; memcpy(l->v, cc->slot[s].v, 16); }
static void note(int s, int mask) { Slot *x = &cc->slot[s]; if (!x->var) return; known_log(s); cc->slot[s].known &= (u8)~mask; }
static void forget_since(int at) { for (int n = cc->nl, i = at; i < n; i++) { int s = cc->log[i].slot; if (cc->slot[s].known) note(s, 15); } }
static Ins *emit(int op, int nd, int ns) {
    if (cc->ni > 150000) err(cc->where, 3511, "unable to compile: shader expands to too many instructions");
    cc->ins = grow(cc->ins, cc->ni, &cc->ci, sizeof(Ins)); Ins *i = &cc->ins[cc->ni++]; memset(i, 0, sizeof *i); i->op = (u16)op; i->nd = (u8)nd; i->ns = (u8)ns; i->blk = cc->blk; i->at = cc->where; for (int k = 0; k < 2; k++) i->d[k].rel = i->d[k].vrel = -1; return i;
}
static void block_in(void) { cc->bpar = grow(cc->bpar, cc->nb, &cc->cb, sizeof(int)); cc->bpar[cc->nb] = cc->blk; cc->blk = cc->nb++; }
static void block_out(void) { cc->blk = cc->bpar[cc->blk]; }
static Op dmask(Op d, int mask) { d.mask = (u8)mask; return d; }

static u32 h2f(u32 h) { u32 s = (h & 0x8000) << 16, e = h >> 10 & 31, m = h & 1023; if (!e) { float f = (float)m * 0x1p-24f; return fu(f) | s; } return s | (e == 31 ? 0x7f800000 : (e + 112) << 23) | m << 13; }
static u32 f2h(float f) { u32 u = fu(f), s = u >> 16 & 0x8000, e = u >> 23 & 255, m = u & 0x7fffff; if (e == 255) return s | 0x7c00 | (m ? 0x200 : 0); int x = (int)e - 112; if (x >= 31) return s | 0x7bff; if (x <= 0) { if (x < -10) return s; m |= 0x800000; return s | m >> (14 - x); } return s | (u32)x << 10 | m >> 13; }
static bool fold1(int op, const u32 *s, u32 *o) { // một thành phần
    float a = uf(s[0]), b = uf(s[1]), c = uf(s[2]); u32 x = s[0], y = s[1], z = s[2]; float f;
    #define B(e) do { *o = (e) ? ~0u : 0; return true; } while (0)
    #define U(e) do { *o = (u32)(e); return true; } while (0)
    switch (op) {
    case MOV: U(x); case ADD: f = a + b; break; case MUL: f = a * b; break; case DIV: f = a / b; break; case MAD: f = a * b; f = f + c; break; case MIN: f = fminf(a, b); break; case MAX: f = fmaxf(a, b); break;
    case SQRT: f = sqrtf(a); break; case RSQ: f = 1 / sqrtf(a); break; case EXP: f = exp2f(a); break; case LOG: f = log2f(a); break; case FRC: f = a - floorf(a); break; case RCP: f = 1 / a; break;
    case ROUND_NE: f = nearbyintf(a); break; case ROUND_NI: f = floorf(a); break; case ROUND_PI: f = ceilf(a); break; case ROUND_Z: f = truncf(a); break;
    case LT: B(a < b); case GE: B(a >= b); case EQ: B(a == b); case NE: B(a != b); case ILT: B((i32)x < (i32)y); case IGE: B((i32)x >= (i32)y); case IEQ: B(x == y); case INE: B(x != y); case ULT: B(x < y); case UGE: B(x >= y);
    case AND: U(x & y); case OR: U(x | y); case XOR: U(x ^ y); case NOT: U(~x); case IADD: U(x + y); case INEG: U(0 - x); case IMUL: U(x * y); case IMAD: U(x * y + z); case ISHL: U(x << (y & 31)); case ISHR: U((i32)x >> (y & 31)); case USHR: U(x >> (y & 31));
    case IMAX: U((i32)x > (i32)y ? x : y); case IMIN: U((i32)x < (i32)y ? x : y); case UMAX: U(x > y ? x : y); case UMIN: U(x < y ? x : y); case MOVC: U(x ? y : z);
    case ITOF: f = (float)(i32)x; break; case UTOF: f = (float)x; break; case FTOI: U(a != a ? 0 : a >= 2147483648.f ? 0x7fffffff : a <= -2147483648.f ? 0x80000000u : (u32)(i32)a); case FTOU: U(a != a || a <= 0 ? 0 : a >= 4294967296.f ? ~0u : (u32)a);
    case COUNTBITS: U(__builtin_popcount(x)); case FIRSTBIT_LO: U(x ? __builtin_ctz(x) : -1); case FIRSTBIT_HI: U(x ? __builtin_clz(x) : -1); case BFREV: { u32 r = 0; for (int i = 0; i < 32; i++) r |= (x >> i & 1) << (31 - i); U(r); }
    case F16TOF32: U(h2f(x & 0xffff)); case F32TOF16: U(f2h(a)); default: return false;
    }
    *o = fu(f); return true;
}
static bool fold(int op, int n, const Op *s, int ns, Op *out) {
    for (int i = 0; i < ns; i++) if (s[i].f != F_IMM) return false;
    if (op >= DP2 && op <= DP2 + 2) { float v = 0; for (int k = 0; k < op - DP2 + 2; k++) v += uf(s[0].im[k]) * uf(s[1].im[k]); *out = immf(v); return true; }
    Op r = opn(F_IMM, 0); for (int k = 0; k < n; k++) { u32 x[3] = { 0 }; for (int i = 0; i < ns; i++) x[i] = s[i].im[k]; if (!fold1(op, x, &r.im[k])) return false; }
    *out = fill(r, n); return true;
}
static void put(Op d, int mask, int op, const Op *s, int ns) { // ghi thẳng vào d; nguồn đã xếp đúng cột của mặt nạ
    Ins *i = emit(op, 1, ns); i->d[0] = dmask(d, mask); for (int k = 0; k < ns; k++) i->s[k] = s[k];
    if (d.f == F_TEMP) { if (d.rel >= 0) { int r = cc->slot[d.i].root; cc->slot[r].dyn = true; for (int k = 0; k < cc->slot[r].len; k++) if (cc->slot[r + k].known) note(r + k, 15); } else note(d.i, mask); }
}
static Op opv(int op, int n, const Op *s, int ns) { Op r; if (fold(op, n, s, ns, &r)) return r; int t = slots_new(1, n, false); put(opn(F_TEMP, t), (1 << n) - 1, op, s, ns); return tmp(t, n); }
#define OP(op, n, ...) opv(op, n, (Op[]){ __VA_ARGS__ }, (int)(sizeof((Op[]){ __VA_ARGS__ }) / sizeof(Op)))
static bool isf(Op o, float f) { return o.f == F_IMM && uf(o.im[0]) == f && uf(o.im[1]) == f && uf(o.im[2]) == f && uf(o.im[3]) == f; }
static bool isu(Op o, u32 f) { return o.f == F_IMM && o.im[0] == f && o.im[1] == f && o.im[2] == f && o.im[3] == f; }
static Op fneg(Op o) { if (o.f == F_IMM) { for (int k = 0; k < 4; k++) o.im[k] ^= 0x80000000u; return o; } o.neg = !o.neg; return o; }
static Op fabs_(Op o) { if (o.f == F_IMM) { for (int k = 0; k < 4; k++) o.im[k] &= 0x7fffffff; return o; } o.neg = false; o.abs = true; return o; }
static Op plain(Op o, int n) { return o.neg || o.abs ? OP(MOV, n, o) : o; }                 // gỡ dấu trừ, trị tuyệt đối trước khi dùng như số nguyên
static Op add(int n, Op a, Op b) { if (isf(a, 0)) return b; if (isf(b, 0)) return a; return OP(ADD, n, a, b); }
static Op mul(int n, Op a, Op b) { if (isf(a, 1)) return b; if (isf(b, 1)) return a; return OP(MUL, n, a, b); }
static Op mad(int n, Op a, Op b, Op c) { if (isf(a, 1)) return add(n, b, c); if (isf(b, 1)) return add(n, a, c); if (isf(c, 0)) return mul(n, a, b); return OP(MAD, n, a, b, c); }
static Op iadd(int n, Op a, Op b) { if (isu(a, 0)) return b; if (isu(b, 0)) return a; return OP(IADD, n, a, b); }
static Op imul(int n, Op a, Op b) {
    if (isu(a, 1)) return b;
    if (isu(b, 1)) return a;
    if (a.f == F_IMM && b.f != F_IMM) { Op t = a; a = b; b = t; }
    if (b.f == F_IMM && isu(b, b.im[0]) && b.im[0] && !(b.im[0] & (b.im[0] - 1))) return OP(ISHL, n, a, immu((u32)__builtin_ctz(b.im[0])));
    Op r; if (fold(IMUL, n, (Op[]){ a, b }, 2, &r)) return r;
    int t = slots_new(1, n, false); Ins *i = emit(IMUL, 2, 2); i->d[0] = opn(F_NULL, 0); i->d[1] = dmask(opn(F_TEMP, t), (1 << n) - 1); i->s[0] = a; i->s[1] = b; return tmp(t, n);
}
static void udivmod(int n, Op a, Op b, Op *q, Op *r) {
    if (a.f == F_IMM && b.f == F_IMM) { Op x = opn(F_IMM, 0), y = x; for (int k = 0; k < 4; k++) { x.im[k] = b.im[k] ? a.im[k] / b.im[k] : ~0u; y.im[k] = b.im[k] ? a.im[k] % b.im[k] : ~0u; } if (q) *q = x; if (r) *r = y; return; }
    if (b.f == F_IMM && isu(b, b.im[0]) && b.im[0] && !(b.im[0] & (b.im[0] - 1))) { if (q) *q = b.im[0] == 1 ? a : OP(USHR, n, a, immu((u32)__builtin_ctz(b.im[0]))); if (r) *r = OP(AND, n, a, immu(b.im[0] - 1)); return; }
    int t = slots_new(1, n, false); Ins *i = emit(UDIV, 2, 2); i->d[0] = opn(F_NULL, 0); i->d[1] = opn(F_NULL, 0); i->d[q ? 0 : 1] = dmask(opn(F_TEMP, t), (1 << n) - 1); i->s[0] = a; i->s[1] = b; if (q) *q = tmp(t, n); else *r = tmp(t, n);
}
static Op sat(int n, Op o) {
    if (o.f == F_IMM) { for (int k = 0; k < 4; k++) { float f = uf(o.im[k]); o.im[k] = fu(f > 0 ? f < 1 ? f : 1 : 0); } return o; }
    Ins *l = cc->ni ? &cc->ins[cc->ni - 1] : NULL; static const u8 fl[] = { ADD, MUL, MAD, DIV, DP2, DP2 + 1, DP2 + 2, MIN, MAX, EXP, SQRT, RSQ }; bool ok = false;
    if (l && l->nd == 1 && o.f == F_TEMP && !o.neg && !o.abs && o.rel < 0 && l->d[0].f == F_TEMP && l->d[0].i == o.i && !cc->slot[o.i].var && l->blk == cc->blk) for (size_t k = 0; k < COUNT(fl); k++) if (l->op == fl[k]) ok = true;
    if (ok) { l->sat = true; return o; }
    int t = slots_new(1, n, false); put(opn(F_TEMP, t), (1 << n) - 1, MOV, &o, 1); cc->ins[cc->ni - 1].sat = true; return tmp(t, n);
}
static bool same_reg(const Op *a, const Op *b) { return a->f == b->f && a->i == b->i && a->j == b->j && a->rel == b->rel && a->relc == b->relc && a->vrel == b->vrel && a->vrelc == b->vrelc && a->neg == b->neg && a->abs == b->abs; }
static Op gather(const Op *s, int n) { // ghép n toán hạng vô hướng thành một vector
    bool one = true; for (int k = 1; k < n; k++) if (!same_reg(&s[0], &s[k])) one = false;
    if (one) { Op r = s[0]; for (int k = 0; k < n; k++) { r.sw[k] = s[k].sw[0]; r.im[k] = s[k].im[0]; } return fill(r, n); }
    int t = slots_new(1, n, false), done = 0;
    for (int k = 0; k < n; k++) { if (done >> k & 1) continue; Op r = s[k]; int m = 0; for (int q = k; q < n; q++) if (!(done >> q & 1) && same_reg(&s[k], &s[q])) { m |= 1 << q; r.sw[q] = s[q].sw[0]; r.im[q] = s[q].im[0]; } done |= m; put(opn(F_TEMP, t), m, MOV, &r, 1); }
    return tmp(t, n);
}
static Op conv(Op o, int n, int from, int to) {
    if (from == to || (from == B_INT && to == B_UINT) || (from == B_UINT && to == B_INT)) return o;
    if (to == B_FLOAT) return from == B_BOOL ? OP(AND, n, o, immf(1)) : OP(from == B_INT ? ITOF : UTOF, n, o);
    if (to == B_BOOL) return OP(from == B_FLOAT ? NE : INE, n, o, immu(0));
    if (from == B_BOOL) return OP(AND, n, o, immu(1));
    if (o.f == F_TEMP && !o.neg && !o.abs && o.rel < 0 && !cc->slot[o.i].var) for (int i = cc->ni; i-- > 0 && i > cc->ni - 16; ) { // (uint)(float)u là u
        const Ins *w = &cc->ins[i]; if (w->nd != 1 || w->d[0].f != F_TEMP || w->d[0].i != o.i) continue;
        const Op *s = &w->s[0]; if (w->op != (to == B_INT ? ITOF : UTOF) || (s->f == F_TEMP && cc->slot[s->i].var) || s->rel >= 0 || s->neg || s->abs) break;
        Op r = *s; for (int k = 0; k < 4; k++) { r.sw[k] = s->sw[o.sw[k]]; r.im[k] = s->im[o.sw[k]]; } return r;
    }
    return OP(to == B_INT ? FTOI : FTOU, n, o);
}

// ---- giá trị cả khối ----
static int slots_of(const Type *t) {
    if (t->k == K_NUM) return t->sh == 2 ? t->r : 1;
    if (t->k == K_ARR) return t->count * slots_of(t->el);
    if (t->k == K_STRUCT) { int n = 0; for (int i = 0; i < t->nf; i++) n += slots_of(t->f[i].t); return n; }
    return 0;
}
static Type *slot_type(Type *t, int k) { // kiểu vector của ô thứ k (ma trận theo hàng)
    for (;;) {
        if (t->k == K_NUM) return t->sh == 2 ? tvec(t->base, t->c) : t;
        if (t->k == K_ARR) { k %= slots_of(t->el); t = t->el; continue; }
        int i = 0; while (k >= slots_of(t->f[i].t)) k -= slots_of(t->f[i++].t);
        t = t->f[i].t;
    }
}
static Val vnew(Type *t, int n) { Val v = { .t = t, .n = n }; v.o = al(sizeof(Op) * (size_t)(n ? n : 1)); return v; }
static Val vone(Type *t, Op o) { Val v = vnew(t, 1); v.o[0] = o; return v; }
static Op elem(const Val *v, int r, int c) { return v->col ? pick(v->o[c], r) : pick(v->o[r], c); }
static Val turn(Val v, bool col) { // đổi cách xếp ma trận
    if (v.t->k != K_NUM || v.t->sh != 2 || v.col == col) return v;
    Val o = vnew(v.t, col ? v.t->c : v.t->r); o.col = col;
    for (int i = 0; i < o.n; i++) { Op s[4]; int m = col ? v.t->r : v.t->c; for (int k = 0; k < m; k++) s[k] = col ? elem(&v, k, i) : elem(&v, i, k); o.o[i] = gather(s, m); }
    return o;
}
static int scalars(Val v, Op *out, u8 *base) { // trải ra từng thành phần theo thứ tự hàng
    v = turn(v, false); int n = 0; for (int i = 0; i < v.n; i++) { Type *t = slot_type(v.t, i); for (int k = 0; k < t->c; k++) { out[n] = pick(v.o[i], k); base[n++] = t->base; } } return n;
}
static Val build(Type *t, const Op *s, const u8 *b, int n) { // n = 1: nhân ra mọi chỗ
    Val v = vnew(t, slots_of(t)); int at = 0;
    for (int i = 0; i < v.n; i++) {
        Type *e = slot_type(t, i); Op x[4]; bool eq = true; for (int k = 0; k < e->c; k++) { int q = n == 1 ? 0 : at + k; x[k] = s[q]; if (b[q] != b[n == 1 ? 0 : at]) eq = false; }
        if (eq) v.o[i] = conv(gather(x, e->c), e->c, b[n == 1 ? 0 : at], e->base); else { for (int k = 0; k < e->c; k++) x[k] = conv(x[k], 1, b[at + k], e->base); v.o[i] = gather(x, e->c); }
        at += e->c;
    }
    return v;
}
enum { D_ADD=191, D_MUL=194, D_EQ=195, D_GE, D_LT, D_NE, D_TO_F=201, F_TO_D, D_DIV=210,
       D_FMA, MSAD=213, D_TO_I=214, D_TO_U, I_TO_D, U_TO_D };
static Op dneg(Op x) { return OP(XOR,2,x,imm4(0,0x80000000u,0,0)); }
static Val vconv(Val v, Type *t) {
    Type *f = v.t; if (same(f, t)) { v.t = t; return v; }
    if (f->k == K_NUM && t->k == K_NUM) {
        if (f->base==B_DOUBLE || t->base==B_DOUBLE) {
            if (f->sh || t->sh || f->base==B_BOOL || t->base==B_BOOL)
                err(cc->where,3017,"unsupported double conversion");
            if (f->base==B_DOUBLE)
                return vone(t,OP(t->base==B_FLOAT?D_TO_F:t->base==B_UINT?D_TO_U:D_TO_I,1,v.o[0]));
            return vone(t,OP(f->base==B_FLOAT?F_TO_D:f->base==B_UINT?U_TO_D:I_TO_D,2,v.o[0]));
        }
        int nf = f->r * f->c;
        if (nf == 1) { Op o = conv(pick(v.o[0], 0), 1, f->base, t->base); o = pick(o, 0); Val r = vnew(t, slots_of(t)); for (int i = 0; i < r.n; i++) r.o[i] = o; return r; }
        if (f->sh == 2 && t->sh == 2 && f->r >= t->r && f->c >= t->c) { Val r = vnew(t, v.col ? t->c : t->r); r.col = v.col; int m = v.col ? t->r : t->c; for (int i = 0; i < r.n; i++) r.o[i] = conv(fill(v.o[i], m), m, f->base, t->base); return r; }
        if (f->sh < 2 && t->sh < 2) return vone(t, conv(fill(v.o[0], t->c), t->c, f->base, t->base));
    }
    int n = comps(f), want = comps(t); Op *s = al(sizeof(Op) * (size_t)(n + 1)); u8 *b = al((size_t)n + 1); n = scalars(v, s, b); if (n != 1 && n < want) err(cc->where, 3017, "cannot convert from '%s' to '%s'", tname(f), tname(t)); return build(t, s, b, n);
}
static Val freeze(Val v) { for (int i = 0; i < v.n; i++) if (v.o[i].f == F_TEMP && (cc->slot[v.o[i].i].var || v.o[i].rel >= 0)) { int m = v.t->k == K_NUM ? (v.col ? v.t->r : v.t->c) : slot_type(v.t, i)->c; v.o[i] = OP(MOV, m, v.o[i]); } return v; }

// ---- chỗ chứa ----
static __thread u8 *icb_ty; // kiểu của từng ô trong bảng hằng, SM3 cần
enum { R_SLOT, R_CB, R_ICB, R_BUF, R_TEX, R_OBJ, R_VAL };
typedef struct { u8 k, nsw, sw[4]; bool col, xr, dc, nu; Type *t; int slot, rel, relc, off; Var *v; Op addr, dyn, ri; Val val; } Ref; // xr: một hàng của ma trận xếp cột (ri: số hàng); dc: thành phần động (ri)
static Val gen(Expr *e); static Ref gen_ref(Expr *e); static void store(Ref r, Val v); static Val load(Ref r);
static Op scalar(Expr *e) { return pick(gen(e).o[0], 0); }
static Op dyn_comp(Op v, int n, Op i) { // v[i] với i động
    if (cc->major < 4) { Op r = pick(v, 0); for (int k = 1; k < n; k++) r = OP(MOVC, 1, OP(IEQ, 1, i, immu((u32)k)), pick(v, k), r); return pick(r, 0); }
    Op m = OP(IEQ, n, i, imm4(0, 1, 2, 3)); Op a = OP(AND, n, plain(v, n), m); if (n == 1) return a;
    Op x = OP(OR, 1, pick(a, 0), pick(a, 1)); if (n == 2) return x;
    Op y = n == 3 ? pick(a, 2) : OP(OR, 1, pick(a, 2), pick(a, 3)); return OP(OR, 1, x, y);
}
static Op buf_op(Ref *r) { Type *t = r->v->t; while (t->k == K_ARR) t = t->el; Op o = opn(r->v->shared ? F_TGSM : t->rw ? F_UAV : F_RES, r->v->rid); o.j = r->k == R_BUF && r->v->shared ? 0 : r->slot; if (!r->v->shared) { o.rel = r->rel; o.relc = r->relc; o.nu = r->nu; } return o; }
static Op buf_off(Ref *r, int more) { Op o = immu((u32)(r->off + more)); return r->dyn.f ? iadd(1, r->dyn, o) : o; }
static void use_res(Var *v) { if (v->rid < 0) { Type *o = v->t; while (o->k == K_ARR) o = o->el; if (o->k == K_OBJ && o->rw && cc->major < 5 && !v->shared && (cc->kind != SH_CS || (o->ob != O_STRUCT && o->ob != O_BYTE))) err(cc->where, 3662, "unordered access view '%s' is not supported on this target", v->name); Var **l = res_list(); int i = 0; while (l[i]) i++; if (i >= 250) err(cc->where, 4500, "too many resources"); l[i] = v; v->rid = i; } }
static Op buf_load(Ref *r, int off, int n, int base) {
    int t = slots_new(1, n, false); Op a = buf_off(r, off); Ins *i; Type *o = r->v->t; while (o->k == K_ARR && !r->v->shared) o = o->el;
    if (!r->v->shared && o->ob == O_BYTE) { i = emit(LD_RAW, 1, 2); i->s[0] = a; i->s[1] = buf_op(r); } else { i = emit(LD_STRUCTURED, 1, 3); i->s[0] = r->addr; i->s[1] = a; i->s[2] = buf_op(r); }
    i->d[0] = dmask(opn(F_TEMP, t), (1 << n) - 1); Op v = tmp(t, n); return base == B_BOOL ? OP(INE, n, v, immu(0)) : v;
}
static Val mem_load(Ref *r, Type *t, int off, bool sub) { // đọc một kiểu từ cbuffer hoặc buffer có cấu trúc. sub: nằm trong struct, ma trận phải theo hàng
    if (t->k == K_NUM) {
        if (r->k == R_CB) {
            bool col = t->sh == 2 && !t->rowm; int m = col ? t->r : t->c; Val v = vnew(t, t->sh == 2 ? (col ? t->c : t->r) : 1); v.col = col;
            for (int i = 0; i < v.n; i++) { int at = off + i * 16; Op o = opn(F_CB, r->slot); o.j = at >> 4; o.rel = r->rel; o.relc = r->relc; for (int k = 0; k < 4; k++) o.sw[k] = (u8)(((at & 15) / 4 + (k < m ? k : m - 1)) & 3); v.o[i] = t->base == B_BOOL ? OP(INE, m, o, immu(0)) : o; }
            return sub ? turn(v, false) : v;
        }
        bool col = t->sh == 2 && !t->rowm; int m = col ? t->r : t->c; Val v = vnew(t, t->sh == 2 ? (col ? t->c : t->r) : 1); v.col = col; for (int i = 0; i < v.n; i++) v.o[i] = buf_load(r, off + i * m * 4, m, t->base); return sub ? turn(v, false) : v;
    }
    Val v = vnew(t, slots_of(t)); int at = 0, n = t->k == K_ARR ? t->count : t->nf; int stride = t->k == K_ARR ? (r->k == R_CB ? (cb_size(t->el) + 15) & ~15 : comps(t->el) * 4) : 0;
    for (int i = 0; i < n; i++) { Type *e = t->k == K_ARR ? t->el : t->f[i].t; int o = t->k == K_ARR ? i * stride : r->k == R_CB ? cb_field(t, i) : sb_field(t, i); Val x = mem_load(r, e, off + o, true); memcpy(v.o + at, x.o, sizeof(Op) * (size_t)x.n); at += x.n; }
    return v;
}
static Val load(Ref r) {
    Val v; int n = 0;
    if (r.k != R_VAL && !r.xr) { if (r.dc && r.val.t) r.t = r.val.t; else if (r.nsw) { int m = 0; for (int k = 0; k < r.nsw; k++) if (r.sw[k] >= m) m = r.sw[k] + 1; r.t = tvec(r.t->base, m); } } // đọc cả vector rồi mới chọn thành phần
    if (r.k == R_VAL) v = r.val;
    else if (r.k == R_CB) v = mem_load(&r, r.xr ? r.val.t : r.t, r.off, false);
    else if (r.k == R_BUF) v = mem_load(&r, r.xr ? r.val.t : r.t, 0, false); // buf_off tự cộng r.off
    else if (r.k == R_ICB || r.k == R_SLOT) {
        Type *t = r.xr ? r.val.t : r.t; v = vnew(t, r.col ? t->c : slots_of(t)); v.col = r.col;
        for (int i = 0; i < v.n; i++) {
            int m = r.col ? t->r : slot_type(t, i)->c; if (r.k == R_ICB) { Op o = opn(F_ICB, 0); o.j = r.slot + i; o.rel = r.rel; o.relc = r.relc; v.o[i] = OP(MOV, m, fill(o, m)); continue; }
            Slot *s = &cc->slot[r.slot + i]; int need = (1 << m) - 1;
            if (r.rel >= 0) { cc->slot[s->root].dyn = true; Op o = tmp(r.slot + i, m); o.rel = r.rel; o.relc = r.relc; v.o[i] = OP(MOV, m, o); }
            else if ((s->known & need) == need) v.o[i] = fill(imm4(s->v[0], s->v[1], s->v[2], s->v[3]), m); 
            else if (r.nsw && !r.xr) { bool all = true; for (int k = 0; k < r.nsw; k++) if (!(s->known >> r.sw[k] & 1)) all = false; v.o[i] = all ? imm4(s->v[0], s->v[1], s->v[2], s->v[3]) : tmp(r.slot + i, m); }
            else v.o[i] = tmp(r.slot + i, m);
        }
    } else if (r.k == R_TEX) {
        Type *o = r.v->t; while (o->k == K_ARR) o = o->el; n = r.t->c; int t = slots_new(1, n, false); Ins *i = emit(o->rw ? LD_UAV_TYPED : LD, 1, 2); i->d[0] = dmask(opn(F_TEMP, t), (1 << n) - 1); i->s[0] = r.addr; i->s[1] = buf_op(&r); v = vone(r.t, tmp(t, n)); if (r.t->base == B_BOOL) v.o[0] = OP(INE, n, v.o[0], immu(0));
    } else err(cc->where, 3017, "object cannot be used as a value here");
    if (r.xr) { // hàng ri của ma trận xếp cột
        Op s[4]; for (int c = 0; c < v.t->c; c++) s[c] = r.ri.f == F_IMM ? elem(&v, (int)(r.ri.im[0] & 3) < v.t->r ? (int)(r.ri.im[0] & 3) : 0, c) : dyn_comp(v.o[c], v.t->r, r.ri);
        if (!v.col) { v = turn(v, true); for (int c = 0; c < v.t->c; c++) s[c] = r.ri.f == F_IMM ? elem(&v, (int)(r.ri.im[0] & 3) < v.t->r ? (int)(r.ri.im[0] & 3) : 0, c) : dyn_comp(v.o[c], v.t->r, r.ri); }
        v = vone(tvec(v.t->base, v.t->c), gather(s, v.t->c));
    }
    if (r.dc) return vone(tvec(v.t->base, 1), pick(dyn_comp(v.o[0], v.t->c, r.ri), 0));
    if (r.nsw) return vone(tvec(v.t->base, r.nsw), swiz(v.o[0], r.sw, r.nsw));
    return v;
}
static void slot_put(int slot, int rel, int relc, const u8 *to, int n, Op o) { // ô.to = o.xyzw
    Op s = o; int m = 0; for (int k = 0; k < n; k++) { m |= 1 << to[k]; s.sw[to[k]] = o.sw[k]; s.im[to[k]] = o.im[k]; }
    Op d = opn(F_TEMP, slot); d.rel = rel; d.relc = relc; put(d, m, MOV, &s, 1);
    if (rel < 0 && o.f == F_IMM) { Slot *x = &cc->slot[slot]; for (int k = 0; k < 4; k++) if (m >> k & 1) x->v[k] = s.im[k]; x->known |= (u8)m; }
}
static const u8 idsw[4] = { 0, 1, 2, 3 };
static void buf_store(Ref *r, int off, int n, int first, Op o) {
    o = plain(o, n); Op a = buf_off(r, off + first * 4); Type *t = r->v->t; while (t->k == K_ARR && !r->v->shared) t = t->el; Ins *i;
    if (!r->v->shared && t->ob == O_BYTE) { i = emit(STORE_RAW, 1, 2); i->s[0] = a; i->s[1] = o; } else { i = emit(STORE_STRUCTURED, 1, 3); i->s[0] = r->addr; i->s[1] = a; i->s[2] = o; }
    i->d[0] = dmask(buf_op(r), (1 << n) - 1);
}
static void mem_store(Ref *r, Type *t, int off, const Val *v, int *at) {
    if (t->k == K_NUM) {
        Val x = { .t = t, .col = v->col && t->sh == 2, .n = 0, .o = v->o + *at }; x.n = x.col ? t->c : slots_of(t); *at += x.n; x = turn(x, t->sh == 2 && !t->rowm); int m = x.col ? t->r : t->c;
        for (int i = 0; i < x.n; i++) buf_store(r, off + i * m * 4, m, 0, x.o[i]);
        return;
    }
    int n = t->k == K_ARR ? t->count : t->nf; for (int i = 0; i < n; i++) mem_store(r, t->k == K_ARR ? t->el : t->f[i].t, off + (t->k == K_ARR ? i * comps(t->el) * 4 : sb_field(t, i)), v, at);
}
static void store(Ref r, Val v) {
    if (r.dc) { // thành phần động: đọc cả vector, chọn rồi ghi lại
        Ref q = r; q.dc = false; q.nsw = 0; Type *full = tvec(r.t->base, r.val.t ? r.val.t->c : 4); if (!r.xr) q.t = full; Val old = load(q); int n = old.t->c; Op m = OP(IEQ, n, r.ri, imm4(0, 1, 2, 3)); store(q, vone(old.t, OP(MOVC, n, m, pick(v.o[0], 0), old.o[0]))); return;
    }
    if (r.xr) {
        Type *m = r.val.t;
        for (int c = 0; c < m->c; c++) {
            int to = r.nsw ? -1 : c; for (int k = 0; k < r.nsw; k++) if (r.sw[k] == c) to = k;
            if (to < 0) continue;
            Op s = pick(v.o[0], to);
            if (r.ri.f == F_IMM) { u8 row = (u8)(r.ri.im[0] & 3); if (r.k == R_SLOT) slot_put(r.slot + c, r.rel, r.relc, &row, 1, s); else if (r.k == R_BUF) buf_store(&r, (c * m->r + row) * 4, 1, 0, s); else err(cc->where, 3025, "l-value required"); }
            else if (r.k == R_SLOT) { Op i = OP(IEQ, m->r, r.ri, imm4(0, 1, 2, 3)); Op old = tmp(r.slot + c, m->r); old.rel = r.rel; old.relc = r.relc; if (r.rel >= 0) old = OP(MOV, m->r, old); slot_put(r.slot + c, r.rel, r.relc, idsw, m->r, OP(MOVC, m->r, i, s, old)); }
            else err(cc->where, 3025, "dynamic index into a column of this matrix is not supported");
        }
        return;
    }
    if (r.k == R_SLOT) {
        if (r.nsw) { slot_put(r.slot, r.rel, r.relc, r.sw, r.nsw, v.o[0]); return; }
        if (r.t->k == K_NUM && r.t->sh < 2) { slot_put(r.slot, r.rel, r.relc, idsw, r.t->c, v.o[0]); return; }
        v = turn(v, r.col); if (v.n > 1) v = freeze(v); // a = transpose(a), hay trường trong cùng một struct
        for (int i = 0; i < v.n; i++) slot_put(r.slot + i, r.rel, r.relc, idsw, r.t->k == K_NUM ? (r.col ? r.t->r : r.t->c) : slot_type(r.t, i)->c, v.o[i]);
        return;
    }
    if (r.k == R_BUF) {
        Type *o = r.v->t; while (o->k == K_ARR && !r.v->shared) o = o->el; if (!r.v->shared && !o->rw) err(cc->where, 3025, "l-value specifies const object");
        if (r.nsw) { bool run = true; for (int k = 1; k < r.nsw; k++) if (r.sw[k] != r.sw[0] + k) run = false; if (run) buf_store(&r, 0, r.nsw, r.sw[0], v.o[0]); else for (int k = 0; k < r.nsw; k++) buf_store(&r, 0, 1, r.sw[k], pick(v.o[0], k)); return; }
        int at = 0; mem_store(&r, r.t, 0, &v, &at); return;
    }
    if (r.k == R_TEX) { Type *o = r.v->t; while (o->k == K_ARR) o = o->el; if (!o->rw) err(cc->where, 3025, "l-value specifies const object"); if (r.nsw && r.nsw != o->el->c) err(cc->where, 3025, "typed UAV stores must write all declared components"); Ins *i; Op s = plain(fill(v.o[0], v.t->c), v.t->c); i = emit(STORE_UAV_TYPED, 1, 2); i->d[0] = dmask(buf_op(&r), 15); i->s[0] = r.addr; i->s[1] = s; return; }
    err(cc->where, 3025, "l-value required");
}
static void var_slots(Var *v, bool col) { v->col = col; v->slot = slots_new(col ? v->t->c : slots_of(v->t), v->t->k == K_NUM ? (col ? v->t->r : v->t->c) : 4, true); }
static Ref spill(Val v) { int s = slots_new(v.n, 4, true); Ref r = { .k = R_SLOT, .t = v.t, .slot = s, .rel = -1, .col = v.col }; store(r, v); return r; }
static void res_dyn(int from, const Ref *r) { // gắn chỉ số động của mảng tài nguyên vào các lệnh vừa sinh
    if (r->rel >= 0) for (int i = from; i < cc->ni; i++) for (int k = 0; k < cc->ins[i].ns; k++) { Op *o = &cc->ins[i].s[k]; if ((o->f == F_RES || o->f == F_SAMP) && o->i == r->v->rid) { o->rel = r->rel; o->relc = r->relc; o->nu = r->nu; } }
}
static void add_dyn(Ref *r, Op i, int stride) { // cộng i * stride vào phần chỉ số động
    if (r->k == R_BUF) { Op o = imul(1, i, immu((u32)stride)); r->dyn = r->dyn.f ? iadd(1, r->dyn, o) : OP(MOV, 1, o); return; }
    Op o = imul(1, i, immu((u32)stride)); if (r->rel >= 0) o = iadd(1, pick(tmp(r->rel, 4), r->relc), o);
    if (o.f != F_TEMP || o.rel >= 0 || cc->slot[o.i].var) o = OP(MOV, 1, o);
    if (o.f == F_IMM) { int t = slots_new(1, 1, false); put(opn(F_TEMP, t), 1, MOV, &o, 1); o = tmp(t, 1); }
    r->rel = o.i; r->relc = o.sw[0];
}
static Ref gen_ref(Expr *e) {
    cc->where = e->at ? e->at : cc->where; Ref r = { .t = e->t, .rel = -1 };
    switch (e->k) {
    case E_VAR: {
        Var *v = e->v; while (v->alias) { if (v->alias->k != E_VAR) return gen_ref(v->alias); v = v->alias->v; }
        r.v = v; Type *el = v->t; while (el->k == K_ARR) el = el->el;
        if (el->k == K_OBJ && el->ob != O_INPATCH && el->ob != O_OUTPATCH) { r.k = R_OBJ; return r; }
        if (v->shared) { use_res(v); r.k = R_BUF; r.addr = immu(0); return r; }
        if (v->cb) { r.k = R_CB; r.slot = -1; for (int i = 0; i < cc->ncb; i++) if (cc->cbs[i] == v->cb) r.slot = i; r.off = v->off; return r; }
        if (v->slot < 0) var_slots(v, false);
        r.k = R_SLOT; r.slot = v->slot; r.col = v->col; return r;
    }
    case E_MEMBER: { r = gen_ref(e->a); Type *s = r.t; r.t = e->t; int k = 0; for (int i = 0; i < e->fld; i++) k += slots_of(s->f[i].t); if (r.k == R_SLOT || r.k == R_ICB) r.slot += k; else if (r.k == R_CB) r.off += cb_field(s, e->fld); else if (r.k == R_BUF) r.off += sb_field(s, e->fld); else if (r.k == R_VAL) { r.val.t = e->t; r.val.o += k; r.val.n = slots_of(e->t); } return r; }
    case E_SWZ: { r = gen_ref(e->a); if (r.dc) { Val v = load(r); r = (Ref){ .k = R_VAL, .rel = -1, .val = v }; } u8 s[4]; for (int i = 0; i < e->nsw; i++) s[i] = r.nsw ? r.sw[e->sw[i]] : e->sw[i]; memcpy(r.sw, s, 4); r.nsw = e->nsw; r.t = e->t; return r; }
    case E_INDEX: {
        Type *b = e->a->t;
        if (b->k == K_OBJ && b->ob != O_INPATCH && b->ob != O_OUTPATCH) {
            r = gen_ref(e->a); if (r.k != R_OBJ) err(e->at, 3000, "invalid object"); use_res(r.v); r.t = e->t; Val i = gen(e->b);
            if (b->ob <= O_BUFFER) { r.k = R_TEX; int n = i.t->c; Op a = plain(i.o[0], n); if (!b->rw && b->ob != O_BUFFER) { Op s[4]; for (int k = 0; k < 3; k++) s[k] = k < n ? pick(a, k) : immu(0); s[3] = immu(0); a = gather(s, 4); } else a = OP(MOV, n, a); r.addr = a; }
            else { r.k = R_BUF; r.addr = pick(OP(MOV, 1, plain(i.o[0], 1)), 0); r.off = 0; }
            return r;
        }
        if (b->k == K_OBJ) { Expr *a = e->a; while (a->k == E_VAR && a->v->alias) a = a->v->alias; r = gen_ref(a); r.t = tarr(b->el, slots_of(b->el) ? (int)(cc->slot[r.slot].len / slots_of(b->el)) : 1); b = r.t; } else r = gen_ref(e->a);
        bool nu0 = cc->nonuni; cc->nonuni = false; Op i = scalar(e->b); bool imm = i.f == F_IMM, nu = cc->nonuni; cc->nonuni = nu0; i32 iv = (i32)i.im[0];
        if (b->k == K_ARR) {
            if (imm && (iv < 0 || iv >= b->count)) err(e->at, 3504, "array index out of bounds");
            Type *el = b; int sub = 1; r.t = b->el;
            if (r.k == R_OBJ) { el = b->el; while (el->k == K_ARR) { sub *= el->count; el = el->el; } if (!imm && sm51()) { add_dyn(&r, i, sub); r.nu |= nu; return r; } if (!imm) err(e->at, 3512, "sampler and texture array index must be a literal expression"); r.slot += iv * sub; return r; }
            if (r.k == R_BUF && r.v->shared && b == r.v->t) { r.addr = pick(OP(MOV, 1, plain(i, 1)), 0); return r; }
            int st = r.k == R_CB ? (cb_size(b->el) + 15) & ~15 : r.k == R_BUF ? comps(b->el) * 4 : slots_of(b->el);
            if (imm) { if (r.k == R_CB || r.k == R_BUF) r.off += iv * st; else if (r.k == R_VAL) { r.val.t = b->el; r.val.o += iv * st; r.val.n = st; } else r.slot += iv * st; return r; }
            if (r.k == R_VAL) { r.val.t = b; Type *t = r.t; r = spill(r.val); r.t = t; }
            if (r.k == R_SLOT && r.rel < 0) { // mảng hằng đã biết hết: để vào bảng hằng của shader
                Var *rv = root_var(e->a); if (rv && rv->is_const && !rv->alias && !rv->in) {
                    int base = cc->slot[r.slot].root, len = cc->slot[base].len; bool all = len + cc->nicb <= 4096; for (int k = 0; k < len && all; k++) { int nc = slot_type(rv->t, k)->c; if ((cc->slot[base + k].known & ((1 << nc) - 1)) != (1 << nc) - 1) all = false; }
                    if (all && rv->slot == base && !rv->col) { if (rv->icb < 0 || rv->epoch != base + 1) { if (!cc->icb) cc->icb = al(4096 * 16); rv->icb = cc->nicb; rv->epoch = base + 1; for (int k = 0; k < len; k++) for (int c = 0; c < 4; c++) cc->icb[(cc->nicb + k) * 4 + c] = cc->slot[base + k].known >> c & 1 ? cc->slot[base + k].v[c] : 0; if (cc->major < 4) { if (!cc->nicb) icb_ty = al(4096); for (int k = 0; k < len; k++) icb_ty[cc->nicb + k] = slot_type(rv->t, k)->base; } cc->nicb += len; } r.k = R_ICB; r.slot = rv->icb + r.slot - base; }
                }
            }
            add_dyn(&r, i, r.k == R_CB ? st / 16 : st); return r;
        }
        if (b->sh == 2) {
            if (imm && (iv < 0 || iv >= b->r)) err(e->at, 3504, "matrix index out of bounds");
            Type *vt = tvec(b->base, b->c); bool byrow = r.k == R_SLOT || r.k == R_ICB ? !r.col : r.k == R_CB || r.k == R_BUF ? b->rowm : false;
            if (byrow) { r.t = vt; int st = r.k == R_CB ? 16 : r.k == R_BUF ? b->c * 4 : 1; if (imm) { if (r.k == R_CB || r.k == R_BUF) r.off += iv * st; else r.slot += iv; } else add_dyn(&r, i, r.k == R_CB ? 1 : st); return r; }
            if (r.k == R_VAL) { if (r.val.col || !imm) { Val m = turn(r.val, !imm || r.val.col); r.val = m; } else { r.val = vone(vt, r.val.o[iv]); r.t = vt; return r; } }
            r.xr = true; r.ri = imm ? i : pick(OP(MOV, 1, i), 0); if (r.k != R_VAL) r.val = (Val){ .t = b }; r.t = vt; return r;
        }
        { // thành phần của vector
            int n = r.nsw ? r.nsw : b->c; if (imm) { if (iv < 0 || iv >= n) err(e->at, 3504, "vector index out of bounds"); r.sw[0] = r.nsw ? r.sw[iv] : (u8)iv; r.nsw = 1; r.t = e->t; return r; }
            if (r.nsw || r.dc) { Val v = load(r); r = (Ref){ .k = R_VAL, .rel = -1, .val = v }; }
            r.dc = true; if (r.xr) { Val v = load((Ref){ .k = r.k, .col = r.col, .xr = true, .t = r.t, .slot = r.slot, .rel = r.rel, .relc = r.relc, .off = r.off, .v = r.v, .addr = r.addr, .dyn = r.dyn, .ri = r.ri, .val = r.val }); r = (Ref){ .k = R_VAL, .rel = -1, .val = v, .dc = true }; }
            if (r.k != R_VAL) r.val = (Val){ .t = b }; r.ri = pick(OP(MOV, 1, i), 0); r.t = e->t; return r;
        }
    }
    default: r.k = R_VAL; r.val = gen(e); r.t = e->t; return r;
    }
}

// ======== biểu thức -> lệnh ========
static bool has_fx(const Expr *e) {
    if (!e) return false;
    if (e->k == E_ASSIGN || e->k == E_INCDEC || e->k == E_CALL || e->stat) return true;
    if (has_fx(e->a) || has_fx(e->b) || has_fx(e->c)) return true;
    for (int i = 0; i < e->n; i++) if (has_fx(e->arg[i])) return true;
    return false;
}
static Op dotn(int n, Op a, Op b, int base) {
    if (base != B_FLOAT) { Op r = imul(1, pick(a, 0), pick(b, 0)); for (int k = 1; k < n; k++) { if (r.f != F_IMM) r = OP(IMAD, 1, pick(a, k), pick(b, k), r); else r = iadd(1, r, imul(1, pick(a, k), pick(b, k))); } return r; }
    if (n == 1) return mul(1, pick(a, 0), pick(b, 0));
    Op s[2] = { a, b }, r; if (fold(DP2 + n - 2, 1, s, 2, &r)) return r;
    int t = slots_new(1, 1, false); put(opn(F_TEMP, t), 1, DP2 + n - 2, s, 2); return tmp(t, 1);
}
static Op mulb(int n, Op a, Op b, int base) { return base == B_FLOAT ? mul(n, a, b) : imul(n, a, b); }
static Op madb(int n, Op a, Op b, Op c, int base) { return base == B_FLOAT ? mad(n, a, b, c) : isu(c, 0) ? imul(n, a, b) : OP(IMAD, n, a, b, c); }
static Val gen_mul(Expr *e) {
    Val a = gen(e->arg[0]); if (has_fx(e->arg[1])) a = freeze(a);
    Val b = gen(e->arg[1]); int bs = e->t->base; Type *x = a.t, *y = b.t;
    if (x->sh == 1) { // v * M
        int k = y->r, c = y->c; Op s[4];
        if (b.col) { for (int j = 0; j < c; j++) s[j] = dotn(k, a.o[0], b.o[j], bs); return vone(e->t, gather(s, c)); }
        Op r = mulb(c, pick(a.o[0], 0), b.o[0], bs); for (int i = 1; i < k; i++) r = madb(c, pick(a.o[0], i), b.o[i], r, bs); return vone(e->t, r);
    }
    if (y->sh == 1) { // M * v
        int k = x->c, n = x->r; Op s[4];
        if (!a.col) { for (int i = 0; i < n; i++) s[i] = dotn(k, a.o[i], b.o[0], bs); return vone(e->t, gather(s, n)); }
        Op r = mulb(n, a.o[0], pick(b.o[0], 0), bs); for (int j = 1; j < k; j++) r = madb(n, a.o[j], pick(b.o[0], j), r, bs); return vone(e->t, r);
    }
    int R = x->r, K = x->c, C = y->c; Val v = vnew(e->t, b.col ? C : R); v.col = b.col;
    for (int i = 0; i < v.n; i++) {
        if (b.col && !a.col) { Op s[4]; for (int r = 0; r < R; r++) s[r] = dotn(K, a.o[r], b.o[i], bs); v.o[i] = gather(s, R); }
        else if (b.col) { Op r = mulb(R, a.o[0], elem(&b, 0, i), bs); for (int k = 1; k < K; k++) r = madb(R, a.o[k], elem(&b, k, i), r, bs); v.o[i] = r; }
        else { Op r = mulb(C, elem(&a, i, 0), b.o[0], bs); for (int k = 1; k < K; k++) r = madb(C, elem(&a, i, k), b.o[k], r, bs); v.o[i] = r; }
    }
    return v;
}
static Op binop(u32 op, int n, Op a, Op b, int base) {
    if (base==B_DOUBLE) {
        switch (op) {
        case '+': return OP(D_ADD,2,a,b);
        case '-': return OP(D_ADD,2,a,dneg(b));
        case '*': return OP(D_MUL,2,a,b);
        case '/': return OP(D_DIV,2,a,b);
        case '<': return OP(D_LT,1,a,b);
        case '>': return OP(D_LT,1,b,a);
        case P2('>','='): return OP(D_GE,1,a,b);
        case P2('<','='): return OP(D_GE,1,b,a);
        case P2('=','='): return OP(D_EQ,1,a,b);
        case P2('!','='): return OP(D_NE,1,a,b);
        default: err(cc->where,3017,"unsupported double operator");
        }
    }
    bool f = base == B_FLOAT, u = base == B_UINT || base == B_BOOL;
    if (!f) { a = plain(a, n); b = plain(b, n); }
    switch (op) {
    case '+': return f ? add(n, a, b) : iadd(n, a, b);
    case '-': return f ? add(n, a, fneg(b)) : iadd(n, a, OP(INEG, n, b));
    case '*': return f ? mul(n, a, b) : imul(n, a, b);
    case '/': case '%': {
        if (f && op == '/' && a.f != F_IMM && !(cc->flags & 1u << 13) && same_reg(&a, &b)) { bool eq = true; for (int k = 0; k < n; k++) if (a.sw[k] != b.sw[k]) eq = false; if (eq) return immf(1); } // fxc rút x/x thành 1 khi không đòi đúng IEEE
        if (f) { if (op == '/') return b.f == F_IMM && b.im[0] && b.im[1] && b.im[2] && b.im[3] ? mul(n, a, OP(DIV, n, immf(1), b)) : OP(DIV, n, a, b); Op q = OP(ROUND_Z, n, OP(DIV, n, a, b)); return mad(n, fneg(q), b, a); }
        if (cc->major < 4 && !(a.f == F_IMM && b.f == F_IMM) && !(u && b.f == F_IMM && isu(b, b.im[0]) && b.im[0] && !(b.im[0] & (b.im[0] - 1)) && op == '/')) { Op t = OP(FTOI, n, mul(n, OP(DIV, n, OP(ITOF, n, a), OP(ITOF, n, b)), immf(1.0000005f))); return op == '/' ? t : iadd(n, a, OP(INEG, n, imul(n, t, b))); } // SM3 chỉ có số thực; nhích lên một chút để thương nguyên không bị hụt
        if (b.f == F_IMM) for (int k = 0; k < n; k++) if (!b.im[k]) err(cc->where, 4010, "integer divide by zero");
        Op q, r; if (u) { udivmod(n, a, b, op == '/' ? &q : NULL, op == '%' ? &r : NULL); return op == '/' ? q : r; }
        Op ua = OP(IMAX, n, a, OP(INEG, n, a)), ub = OP(IMAX, n, b, OP(INEG, n, b)); udivmod(n, ua, ub, op == '/' ? &q : NULL, op == '%' ? &r : NULL);
        Op sg = OP(ILT, n, op == '/' ? OP(XOR, n, a, b) : a, immu(0)), x = op == '/' ? q : r; return OP(MOVC, n, sg, OP(INEG, n, x), x);
    }
    case '&': return OP(AND, n, a, b); case '|': return OP(OR, n, a, b); case '^': return OP(XOR, n, a, b);
    case P2('<', '<'): return OP(ISHL, n, a, b); case P2('>', '>'): return OP(u ? USHR : ISHR, n, a, b);
    case '<': return OP(f ? LT : u ? ULT : ILT, n, a, b); case '>': return OP(f ? LT : u ? ULT : ILT, n, b, a);
    case P2('<', '='): return OP(f ? GE : u ? UGE : IGE, n, b, a); case P2('>', '='): return OP(f ? GE : u ? UGE : IGE, n, a, b);
    case P2('=', '='): return OP(f ? EQ : IEQ, n, a, b); case P2('!', '='): return OP(f ? NE : INE, n, a, b);
    default: err(cc->where, 3000, "unknown operator");
    }
}
static int lanes(const Val *v, int i) { return v->t->k == K_NUM ? (v->t->sh == 2 && v->col ? v->t->r : v->t->c) : slot_type(v->t, i)->c; }
static Val intrin(Expr *e); static Val method(Expr *e); static Val call(Expr *e);
static Val gen(Expr *e) {
    if (++cc->steps > 6000000) err(e->at, 3511, "unable to compile: too many operations after expanding loops");
    if (e->at) cc->where = e->at;
    switch (e->k) {
    case E_CONST: { Op o = opn(F_IMM, 0); int n = comps(e->t); if (n > 4) err(e->at, 3000, "bad constant"); for (int k = 0; k < n; k++) o.im[k] = e->im[k]; return vone(e->t, fill(o, n)); }
    case E_VAR: case E_MEMBER: case E_SWZ: case E_INDEX: return load(gen_ref(e));
    case E_MSWZ: { Val m = gen(e->a); Op s[4]; for (int k = 0; k < e->nsw; k++) s[k] = elem(&m, e->mr[k], e->mc[k]); return vone(e->t, gather(s, e->nsw)); }
    case E_CAST: { Val v = gen(e->a); cc->where = e->at; return vconv(v, e->t); }
    case E_COMMA: gen(e->a); return gen(e->b);
    case E_UN: { Val v = gen(e->a), r = vnew(e->t, v.n); r.col = v.col; for (int i = 0; i < v.n; i++) { int n = lanes(&v, i); r.o[i] = e->op == '!' ? OP(NOT, n, v.o[i]) : e->op == '~' ? OP(NOT, n, v.o[i]) : e->t->base==B_DOUBLE ? dneg(v.o[i]) : e->t->base == B_FLOAT ? fneg(v.o[i]) : OP(INEG, n, v.o[i]); } return r; }
    case E_BIN: {
        Val a = gen(e->a); bool logic = e->op == (int)P2('&', '&') || e->op == (int)P2('|', '|');
        if (logic && !a.t->sh && a.o[0].f == F_IMM) { bool t = a.o[0].im[0] != 0; if (t == (e->op == (int)P2('|', '|'))) return vone(e->t, immu(t ? ~0u : 0)); return gen(e->b); }
        if (has_fx(e->b)) a = freeze(a);
        Val b = gen(e->b); cc->where = e->at; if (a.col != b.col) b = turn(b, a.col);
        Val r = vnew(e->t, a.n); r.col = a.col; for (int i = 0; i < a.n; i++) { int n = lanes(&a, i); r.o[i] = logic ? OP(e->op == (int)P2('&', '&') ? AND : OR, n, a.o[i], b.o[i]) : binop((u32)e->op, n, a.o[i], b.o[i], a.t->base); } return r;
    }
    case E_COND: {
        Val c = gen(e->a); if (!c.t->sh && c.o[0].f == F_IMM) return gen(c.o[0].im[0] ? e->b : e->c);
        c = freeze(c); Val a = gen(e->b); if (has_fx(e->c)) a = freeze(a); Val b = gen(e->c); if (a.t->k == K_OBJ) err(e->at, 3000, "objects cannot be selected dynamically"); if (a.col != b.col) b = turn(b, a.col); if (c.t->sh == 2) c = turn(c, a.col);
        Val r = vnew(e->t, a.n); r.col = a.col; for (int i = 0; i < a.n; i++) { Op k = c.t->sh == 2 ? c.o[i] : c.t->sh ? c.o[0] : pick(c.o[0], 0); r.o[i] = OP(MOVC, lanes(&a, i), k, a.o[i], b.o[i]); } return r;
    }
    case E_ASSIGN: {
        Val v = gen(e->b); if (e->a->k == E_MSWZ) { Ref m = gen_ref(e->a->a); Val o = turn(load(m), false); Type *t = o.t; Op *s = al(sizeof(Op) * 16); u8 b[16]; scalars(o, s, b); for (int k = 0; k < e->a->nsw; k++) s[e->a->mr[k] * t->c + e->a->mc[k]] = pick(v.o[0], k); store(m, build(t, s, b, comps(t))); return v; }
        Ref r = gen_ref(e->a); cc->where = e->at; store(r, v); return v;
    }
    case E_INCDEC: { Ref r = gen_ref(e->a); Val o = freeze(load(r)), n = vnew(o.t, o.n); n.col = o.col; for (int i = 0; i < o.n; i++) n.o[i] = binop('+', lanes(&o, i), o.o[i], o.t->base == B_FLOAT ? immf((float)e->op) : immu((u32)e->op), o.t->base); store(r, n); return e->pre ? n : o; }
    case E_INIT: {
        int cap = 0; for (int i = 0; i < e->n; i++) cap += comps(e->arg[i]->t);
        Op *s = al(sizeof(Op) * (size_t)(cap + 1)); u8 *b = al((size_t)cap + 1); int n = 0;
        if (e->t->k == K_NUM && e->t->sh == 2) { bool rows = e->n == e->t->r; for (int i = 0; i < e->n; i++) if (e->arg[i]->t->sh != 1 || e->arg[i]->t->c != e->t->c) rows = false; if (rows) { Val v = vnew(e->t, e->n); for (int i = 0; i < e->n; i++) { Val x = gen(e->arg[i]); bool fx = false; for (int j = i + 1; j < e->n; j++) fx |= has_fx(e->arg[j]); if (fx) x = freeze(x); v.o[i] = conv(x.o[0], e->t->c, x.t->base, e->t->base); } return v; } }
        for (int i = 0; i < e->n; i++) { Val x = gen(e->arg[i]); bool fx = false; for (int j = i + 1; j < e->n && !fx; j++) fx = has_fx(e->arg[j]); if (fx) x = freeze(x); n += scalars(x, s + n, b + n); }
        cc->where = e->at; return build(e->t, s, b, n);
    }
    case E_CALL: return call(e);
    case E_INTRIN: return intrin(e);
    case E_METHOD: return method(e);
    }
    err(e->at, 3000, "bad expression");
}
static bool fold_expr(Expr *e, u32 *o, int *base) { // chỉ vô hướng
    if (e->t->k != K_NUM || comps(e->t) != 1) return false;
    *base = e->t->base; u32 a[3]; int b;
    switch (e->k) {
    case E_CONST: o[0] = e->im[0]; return true;
    case E_VAR: return e->v->is_const && e->v->init && !e->v->cb && fold_expr(e->v->init, o, base);
    case E_CAST: { if (!fold_expr(e->a, a, &b)) return false; int t = e->t->base; if (b == t || (b != B_FLOAT && t != B_FLOAT && b != B_BOOL && t != B_BOOL)) o[0] = a[0]; else if (t == B_BOOL) o[0] = (b == B_FLOAT ? uf(a[0]) != 0 : a[0] != 0) ? ~0u : 0; else if (t == B_FLOAT) o[0] = fu(b == B_BOOL ? (a[0] ? 1.f : 0.f) : b == B_INT ? (float)(i32)a[0] : (float)a[0]); else if (b == B_BOOL) o[0] = a[0] != 0; else fold1(t == B_INT ? FTOI : FTOU, a, o); return true; }
    case E_UN: if (!fold_expr(e->a, a, &b)) return false; o[0] = e->op == '-' ? (b == B_FLOAT ? a[0] ^ 0x80000000u : 0 - a[0]) : ~a[0]; return true;
    case E_COND: if (!fold_expr(e->a, a, &b)) return false; return fold_expr(a[0] ? e->b : e->c, o, base);
    case E_BIN: {
        if (!fold_expr(e->a, a, &b) || !fold_expr(e->b, a + 1, &b)) return false;
        bool f = b == B_FLOAT, u = b == B_UINT; u32 t; a[2] = 0;
        switch ((u32)e->op) {
        case '+': return fold1(f ? ADD : IADD, a, o); case '-': a[1] = f ? a[1] ^ 0x80000000u : 0 - a[1]; return fold1(f ? ADD : IADD, a, o); case '*': return fold1(f ? MUL : IMUL, a, o);
        case '/': if (f) return fold1(DIV, a, o); if (!a[1]) return false; o[0] = u ? a[0] / a[1] : a[1] == ~0u ? 0 - a[0] : (u32)((i32)a[0] / (i32)a[1]); return true;
        case '%': if (f) { o[0] = fu(fmodf(uf(a[0]), uf(a[1]))); return true; } if (!a[1]) return false; o[0] = u ? a[0] % a[1] : a[1] == ~0u ? 0 : (u32)((i32)a[0] % (i32)a[1]); return true;
        case '&': case P2('&', '&'): return fold1(AND, a, o); case '|': case P2('|', '|'): return fold1(OR, a, o); case '^': return fold1(XOR, a, o); case P2('<', '<'): return fold1(ISHL, a, o); case P2('>', '>'): return fold1(u ? USHR : ISHR, a, o);
        case '>': t = a[0]; a[0] = a[1]; a[1] = t; return fold1(f ? LT : u ? ULT : ILT, a, o); case '<': return fold1(f ? LT : u ? ULT : ILT, a, o);
        case P2('<', '='): t = a[0]; a[0] = a[1]; a[1] = t; return fold1(f ? GE : u ? UGE : IGE, a, o); case P2('>', '='): return fold1(f ? GE : u ? UGE : IGE, a, o);
        case P2('=', '='): return fold1(f ? EQ : IEQ, a, o); case P2('!', '='): return fold1(f ? NE : INE, a, o); default: return false;
        }
    }
    default: return false;
    }
}
static Op length2(Op v, int n) { return dotn(n, v, v, B_FLOAT); }
static Op poly(int n, Op x, const float *c, int k) { Op r = immf(c[0]); for (int i = 1; i < k; i++) r = mad(n, r, x, immf(c[i])); return r; }
static Op acos_(int n, Op x) {
    static const float c[] = { -0.0187292993f, 0.0742610022f, -0.212114394f, 1.57072878f }; Op a = fabs_(x), p = poly(n, a, c, 4), s = OP(SQRT, n, add(n, immf(1), fneg(a)));
    Op r = mul(n, p, s); return OP(MOVC, n, OP(LT, n, x, immf(0)), add(n, immf(3.14159274f), fneg(r)), r);
}
static Op atan01(int n, Op x) { static const float c[] = { 0.0208350997f, -0.0851330012f, 0.180141002f, -0.330299497f, 0.999866009f }; return mul(n, x, poly(n, mul(n, x, x), c, 5)); }
static Op atan2_(int n, Op y, Op x) {
    Op ax = fabs_(x), ay = fabs_(y), lo = OP(MIN, n, ax, ay), hi = OP(MAX, n, ax, ay), r = atan01(n, OP(DIV, n, lo, hi));
    r = OP(MOVC, n, OP(LT, n, ax, ay), add(n, immf(1.57079637f), fneg(r)), r); r = OP(MOVC, n, OP(LT, n, x, immf(0)), add(n, immf(3.14159274f), fneg(r)), r);
    r = OP(MOVC, n, OP(EQ, n, hi, immf(0)), immf(0), r); return OP(MOVC, n, OP(LT, n, y, immf(0)), fneg(r), r);
}
static Op ln2exp(int n, Op x) { return OP(EXP, n, mul(n, x, immf(1.44269502f))); }
static void sincos_(int n, Op x, Op *s, Op *c) {
    if (x.f == F_IMM) { Op a = x, b = x; for (int k = 0; k < 4; k++) { a.im[k] = fu(sinf(uf(x.im[k]))); b.im[k] = fu(cosf(uf(x.im[k]))); } if (s) *s = a; if (c) *c = b; return; }
    Ins *i; int t = slots_new(1, n, false), u = slots_new(1, n, false); i = emit(SINCOS, 2, 1); i->d[0] = s ? dmask(opn(F_TEMP, t), (1 << n) - 1) : opn(F_NULL, 0); i->d[1] = c ? dmask(opn(F_TEMP, u), (1 << n) - 1) : opn(F_NULL, 0); i->s[0] = x; if (s) *s = tmp(t, n); if (c) *c = tmp(u, n);
}
static Op deriv(int n, bool y, int fine, Op a) { if (cc->kind != SH_PS) err_hr(E_NOTIMPL_, cc->where, 4532, "gradient instructions are only allowed in pixel shaders"); if (a.f == F_IMM) return immf(0); a = OP(cc->major < 5 ? (y ? DERIV_RTY : DERIV_RTX) : (y ? DERIV_YC : DERIV_XC) + fine, n, a); return a; }
static Op pow_(int n, Op x, Op y) {
    if (y.f == F_IMM && y.im[0] == y.im[1] && y.im[0] == y.im[2] && y.im[0] == y.im[3]) { float p = uf(y.im[0]); if (p == 1) return x; if (p == 2) return mul(n, x, x); if (p == 3) return mul(n, mul(n, x, x), x); if (p == 4) { Op q = mul(n, x, x); return mul(n, q, q); } if (p == 5) { Op q = mul(n, x, x); return mul(n, mul(n, q, q), x); } if (p == 0.5f) return OP(SQRT, n, x); }
    return OP(EXP, n, mul(n, OP(LOG, n, x), y));
}
static Op cwise(int id, int n, Op a, Op b, Op c, int base) {
    bool f = base == B_FLOAT;
    switch (id) {
    case I_abs: return f ? fabs_(a) : OP(IMAX, n, a, OP(INEG, n, a)); case I_acos: return acos_(n, a); case I_asin: return add(n, immf(1.57079637f), fneg(acos_(n, a)));
    case I_atan: { Op x = fabs_(a), big = OP(LT, n, immf(1), x), r = atan01(n, OP(MOVC, n, big, OP(DIV, n, immf(1), x), x)); r = OP(MOVC, n, big, add(n, immf(1.57079637f), fneg(r)), r); return OP(MOVC, n, OP(LT, n, a, immf(0)), fneg(r), r); }
    case I_atan2: return atan2_(n, a, b); case I_ceil: return OP(ROUND_PI, n, a); case I_floor: return OP(ROUND_NI, n, a); case I_round: return OP(ROUND_NE, n, a); case I_trunc: return OP(ROUND_Z, n, a); case I_frac: return OP(FRC, n, a);
    case I_cos: { Op r; sincos_(n, a, NULL, &r); return r; } case I_sin: { Op r; sincos_(n, a, &r, NULL); return r; } case I_tan: { Op s, k; sincos_(n, a, &s, &k); return OP(DIV, n, s, k); }
    case I_cosh: { Op e = ln2exp(n, a), i = ln2exp(n, fneg(a)); return mul(n, add(n, e, i), immf(0.5f)); } case I_sinh: { Op e = ln2exp(n, a), i = ln2exp(n, fneg(a)); return mul(n, add(n, e, fneg(i)), immf(0.5f)); } case I_tanh: { Op e = ln2exp(n, a), i = ln2exp(n, fneg(a)); return OP(DIV, n, add(n, e, fneg(i)), add(n, e, i)); }
    case I_degrees: return mul(n, a, immf(57.2957802f)); case I_radians: return mul(n, a, immf(0.0174532924f));
    case I_ddx: case I_ddx_coarse: return deriv(n, false, 0, a); case I_ddx_fine: return deriv(n, false, 1, a); case I_ddy: case I_ddy_coarse: return deriv(n, true, 0, a); case I_ddy_fine: return deriv(n, true, 1, a); case I_fwidth: return add(n, fabs_(deriv(n, false, 0, a)), fabs_(deriv(n, true, 0, a)));
    case I_exp: return ln2exp(n, a); case I_exp2: return OP(EXP, n, a); case I_log2: return OP(LOG, n, a); case I_log: return mul(n, OP(LOG, n, a), immf(0.693147182f)); case I_log10: return mul(n, OP(LOG, n, a), immf(0.301030010f));
    case I_fmod: return binop('%', n, a, b, B_FLOAT); case I_ldexp: return mul(n, a, OP(EXP, n, b)); case I_lerp: return mad(n, c, add(n, b, fneg(a)), a); case I_pow: return pow_(n, a, b);
    case I_rcp: return cc->major >= 5 ? OP(RCP, n, a) : OP(DIV, n, immf(1), a); case I_rsqrt: return OP(RSQ, n, a); case I_sqrt: return OP(SQRT, n, a); case I_saturate: return sat(n, a);
    case I_smoothstep: { Op t = sat(n, OP(DIV, n, add(n, c, fneg(a)), add(n, b, fneg(a)))); return mul(n, mul(n, t, t), mad(n, t, immf(-2), immf(3))); } case I_step: return OP(AND, n, OP(GE, n, b, a), immf(1));
    case I_isnan: return OP(NE, n, a, a); case I_isinf: return OP(IEQ, n, OP(AND, n, plain(a, n), immu(0x7fffffff)), immu(0x7f800000)); case I_isfinite: return OP(ULT, n, OP(AND, n, plain(a, n), immu(0x7fffffff)), immu(0x7f800000));
    case I_max: return OP(f ? MAX : base == B_UINT ? UMAX : IMAX, n, a, b); case I_min: return OP(f ? MIN : base == B_UINT ? UMIN : IMIN, n, a, b); case I_clamp: return cwise(I_min, n, cwise(I_max, n, a, b, c, base), c, c, base);
    case I_mad: return madb(n, a, b, c, base);
    case I_sign: { Op z = immu(0); if (f) return OP(IADD, n, OP(LT, n, a, z), OP(INEG, n, OP(LT, n, z, a))); return OP(IADD, n, OP(ILT, n, a, z), OP(INEG, n, OP(ILT, n, z, a))); }
    case I_countbits: return OP(COUNTBITS, n, a); case I_reversebits: return OP(BFREV, n, a); case I_firstbitlow: return OP(FIRSTBIT_LO, n, a);
    case I_firstbithigh: { Op r = base == B_UINT ? OP(FIRSTBIT_HI, n, a) : OP(FIRSTBIT_HI, n, OP(XOR, n, a, OP(ISHR, n, a, immu(31)))); return OP(MOVC, n, OP(IEQ, n, r, immu(~0u)), immu(~0u), OP(IADD, n, immu(31), OP(INEG, n, r))); }
    }
    err(cc->where, 3004, "intrinsic '%s' is not supported here", intr[id].n);
}
static Op det(const Val *m, int n, int row, int cols) { // khai triển theo hàng
    int c[4], k = 0; for (int i = 0; i < 4; i++) if (cols >> i & 1) c[k++] = i;
    (void)n; if (k == 1) return elem(m, row, c[0]);
    if (k == 2) return mad(1, elem(m, row, c[0]), elem(m, row + 1, c[1]), fneg(mul(1, elem(m, row, c[1]), elem(m, row + 1, c[0]))));
    Op r = immf(0); for (int i = 0; i < k; i++) { Op d = det(m, n, row + 1, cols & ~(1 << c[i])); r = mad(1, i & 1 ? fneg(elem(m, row, c[i])) : elem(m, row, c[i]), d, r); } return r;
}
static void to_ref(Expr *dst, Op v, int base) { Ref r = gen_ref(dst); Type *t = tvec(base, dst->t->r * dst->t->c); store(r, vconv(vone(t, v), dst->t)); }
// Đích của phép nguyên tử: trả toán hạng u#/g#, địa chỉ vào *a
static Op atom_at(Ref *r, Op *a) {
    if (r->k == R_TEX) { *a = r->addr; return buf_op(r); }
    if (r->k != R_BUF) err(cc->where, 3013, "atomic operations need a groupshared variable or an unordered access view");
    int c = r->nsw ? r->sw[0] : 0; Type *o = r->v->t; while (o->k == K_ARR && !r->v->shared) o = o->el; if (!r->v->shared && !o->rw) err(cc->where, 3013, "atomic operations need an unordered access view");
    Op off = buf_off(r, c * 4); if (!r->v->shared && o->ob == O_BYTE) *a = off; else { Op s[2] = { r->addr, off }; *a = gather(s, 2); }
    return buf_op(r);
}
static void atomic(int id, Ref r, Expr **a, int n, int base) { // id: I_Interlocked*; a: các tham số sau đích
    static const u8 off[] = { 4, 0, 1, 2, 6, 5 }; // atomic_iadd, and, or, xor, imin/imax
    Op v = plain(pick(vconv(gen(a[0]), tvec(base, 1)).o[0], 0), 1), w = v; int cmp = id == I_InterlockedCompareExchange || id == I_InterlockedCompareStore; if (cmp) { v = OP(MOV, 1, v); w = plain(pick(vconv(gen(a[1]), tvec(base, 1)).o[0], 0), 1); }
    int oi = 1 + cmp; Expr *old = n > oi ? a[oi] : NULL; if (id == I_InterlockedCompareStore) old = NULL;
    Op at, u = atom_at(&r, &at); Ins *i; int k = id - I_InterlockedAdd; int o = k < 6 ? off[k] : 0; if (id == I_InterlockedMin) o = base == B_UINT ? 8 : 6; if (id == I_InterlockedMax) o = base == B_UINT ? 7 : 5; // iadd 173, imax 174, imin 175, umax 176, umin 177
    if (!old && k < 6) { int op = id == I_InterlockedAnd ? 169 : id == I_InterlockedOr ? 170 : id == I_InterlockedXor ? 171 : id == I_InterlockedAdd ? 173 : 169 + o; i = emit(op, 1, 2); i->d[0] = u; i->s[0] = at; i->s[1] = v; return; }
    if (id == I_InterlockedCompareStore) { i = emit(ATOMIC_CMP_STORE, 1, 3); i->d[0] = u; i->s[0] = at; i->s[1] = v; i->s[2] = w; return; }
    int t = slots_new(1, 1, false); Op d = dmask(opn(F_TEMP, t), 1);
    if (cmp) { i = emit(IMM_ATOMIC_CMP_EXCH, 2, 3); i->s[1] = v; i->s[2] = w; } else { int op = id == I_InterlockedExchange ? IMM_ATOMIC_EXCH : id == I_InterlockedAdd ? 180 : id == I_InterlockedAnd ? 181 : id == I_InterlockedOr ? 182 : id == I_InterlockedXor ? 183 : id == I_InterlockedMax ? (base == B_UINT ? 188 : 186) : base == B_UINT ? 189 : 187; i = emit(op, 2, 2); i->s[1] = v; }
    i->d[0] = d; i->d[1] = u; i->s[0] = at; if (old) to_ref(old, tmp(t, 1), base);
}
static Val sample(int op, Var *tv, int tj, Var *sv, int sj, Op uv, int nx, const Op *x, Type *ret, const Op *off, int comp) { // off: hằng, hoặc NULL
    use_res(tv); use_res(sv); int n = ret->c, t = slots_new(1, n, false); bool g = op == GATHER4 || op == GATHER4_C; bool po = false; Op o2 = immu(0);
    if (off) { if (off->f != F_IMM) { if (!g) err(cc->where, 3515, "texture offset must be a literal expression"); po = true; } else for (int k = 0; k < 3; k++) if ((i32)off->im[k] < -8 || (i32)off->im[k] > 7) { if (g) po = true; else err(cc->where, 3515, "texture offset out of range"); } if (po) o2 = *off; }
    if (op == SAMPLE_C || op == SAMPLE_C_LZ || op == GATHER4_C) sv->comparison = true;
    Ins *i = emit(po ? op + (op == GATHER4 ? 18 : 2) : op, 1, 3 + nx + po); int k = 0; i->d[0] = dmask(opn(F_TEMP, t), (1 << n) - 1); i->s[k++] = uv; if (po) i->s[k++] = o2;
    i->s[k] = opn(F_RES, tv->rid); i->s[k++].j = tj; Op s = opn(F_SAMP, sv->rid); s.j = sj; if (g) { s.one = true; s = pick(s, 0); s.sw[0] = (u8)comp; } i->s[k++] = s; for (int q = 0; q < nx; q++) i->s[k++] = x[q];
    if (off && !po) for (int q = 0; q < 3; q++) if (off->im[q]) { i->off = true; i->of[q] = (i8)off->im[q]; }
    return vone(ret, tmp(t, n));
}
static Val intrin(Expr *e) {
    int id = e->op, cat = intr[id].cat; Val a[4] = { 0 };
    if (cat == 'f' || cat == 'b' || cat == 'n' || cat == 'u') {
        for (int i = 0; i < e->n; i++) { a[i] = gen(e->arg[i]); for (int j = i + 1; j < e->n; j++) if (has_fx(e->arg[j])) { a[i] = freeze(a[i]); break; } if (i && a[i].col != a[0].col) a[i] = turn(a[i], a[0].col); }
        cc->where = e->at; Val r = vnew(e->t, a[0].n); r.col = a[0].col; for (int i = 0; i < r.n; i++) r.o[i] = cwise(id, lanes(&a[0], i), a[0].o[i], e->n > 1 ? a[1].o[i] : immu(0), e->n > 2 ? a[2].o[i] : immu(0), a[0].t->base); return r;
    }
    if (cat == 'm') { static const u32 f[] = { [0] = 2 + 8, 2 + 8 + 1, 8, 8 + 1, 2, 2 + 1 }; Ins *i = emit(SYNC, 0, 0); i->ctl = f[id - I_AllMemoryBarrier] << 11; return (Val){ .t = &t_void }; }
    if (cat == 'a') { Ref r = gen_ref(e->arg[0]); atomic(id, r, e->arg + 1, e->n - 1, e->arg[0]->t->base); return (Val){ .t = &t_void }; }
    if (cat == 'e') { Val v = gen(e->arg[0]); Op o = v.o[0]; if (o.f == F_TEMP && cc->slot[o.i].var) { for (int k = cc->ni; k-- > 0; ) { Ins *i = &cc->ins[k]; if (i->op == MOV && i->d[0].f == F_TEMP && i->d[0].i == o.i && i->s[0].f == F_IN) { Op s = i->s[0]; for (int q = 0; q < 4; q++) s.sw[q] = i->s[0].sw[o.sw[q]]; o = s; break; } } } if (o.f != F_IN) err(e->at, 3013, "attribute evaluation needs a shader input"); int n = v.t->c; if (id == I_EvaluateAttributeCentroid) return vone(e->t, OP(EVAL_CENTROID, n, o)); Op x = gen(e->arg[1]).o[0]; return vone(e->t, OP(id == I_EvaluateAttributeAtSample ? EVAL_SAMPLE_INDEX : EVAL_SNAPPED, n, o, x)); }
    if (cat == 't') {
        Ref r = gen_ref(e->arg[0]); Var *s = r.v; if (!s->pair) { Var *t = NEW(Var); *t = *s; t->t = NEW(Type); t->t->k = K_OBJ; t->t->ob = intr[id].n[3] == '1' ? O_1D : intr[id].n[3] == '2' ? O_2D : intr[id].n[3] == '3' ? O_3D : O_CUBE; t->t->el = tvec(B_FLOAT, 4); t->t->name = "texture"; t->rid = -1; s->pair = t; }
        Op uv = gen(e->arg[1]).o[0]; const char *nm = intr[id].n; int l = (int)strlen(nm); Op x[2]; if (e->n == 4) { x[0] = gen(e->arg[2]).o[0]; x[1] = gen(e->arg[3]).o[0]; return sample(SAMPLE_D, s->pair, r.slot, s, r.slot, uv, 2, x, e->t, NULL, 0); }
        x[0] = pick(uv, 3); if (!strcmp(nm + l - 3, "lod")) return sample(SAMPLE_L, s->pair, r.slot, s, r.slot, uv, 1, x, e->t, NULL, 0); if (!strcmp(nm + l - 4, "bias")) return sample(SAMPLE_B, s->pair, r.slot, s, r.slot, uv, 1, x, e->t, NULL, 0);
        if (!strcmp(nm + l - 4, "proj")) uv = OP(DIV, 2, uv, x[0]);
        return cc->kind == SH_PS ? sample(SAMPLE, s->pair, r.slot, s, r.slot, uv, 0, x, e->t, NULL, 0) : (x[0] = immf(0), sample(SAMPLE_L, s->pair, r.slot, s, r.slot, uv, 1, x, e->t, NULL, 0));
    }
    if (id == I_mul) return gen_mul(e);
    if (id == I_GetRenderTargetSampleCount) { int t = slots_new(1, 1, false); Ins *i = emit(SAMPLE_INFO, 1, 1); i->ctl = 1 << 11; i->d[0] = dmask(opn(F_TEMP, t), 1); i->s[0] = opn(F_SPEC, 14); return vone(e->t, tmp(t, 1)); }
    if (id == I_abort) return (Val){ .t = &t_void };
    if (id == I_GetRenderTargetSamplePosition) { Op k = scalar(e->arg[0]); int t = slots_new(1, 2, false); Ins *i = emit(SAMPLE_POS, 1, 2); i->d[0] = dmask(opn(F_TEMP, t), 3); i->s[0] = opn(F_SPEC, 14); i->s[1] = k; return vone(e->t, tmp(t, 2)); }
    int na = id == I_sincos || (id == I_asuint && e->n > 1) ? 1 : id == I_modf || id == I_frexp ? 1 : e->n; for (int i = 0; i < na; i++) { a[i] = gen(e->arg[i]); if (i + 1 < na && has_fx(e->arg[i + 1])) a[i] = freeze(a[i]); }
    cc->where = e->at; Op x = a[0].o[0], y = na > 1 ? a[1].o[0] : x, z = na > 2 ? a[2].o[0] : x; int n = a[0].t->c;
    switch (id) {
    case I_all: case I_any: { Val v = vconv(a[0], tbase(a[0].t, B_BOOL)); Op s[16]; u8 b[16]; int k = scalars(v, s, b); Op r = s[0]; for (int i = 1; i < k; i++) r = OP(id == I_all ? AND : OR, 1, r, s[i]); return vone(e->t, pick(r, 0)); }
    case I_CheckAccessFullyMapped: return vone(e->t, OP(FULLY_MAPPED, 1, x)); case I_NonUniformResourceIndex: cc->nonuni = true; return a[0];
    case I_msad4: { // bốn cửa sổ lệch nhau một byte trên 8 byte của nguồn
        y = plain(y, 2); Op s[4] = { pick(y, 0) }; for (u32 k = 1; k < 4; k++) s[k] = OP(OR, 1, OP(USHR, 1, pick(y, 0), immu(8 * k)), OP(ISHL, 1, pick(y, 1), immu(32 - 8 * k)));
        return vone(e->t, OP(MSAD, 4, pick(plain(x, 1), 0), gather(s, 4), plain(z, 4)));
    }
    case I_fma: return vone(e->t, OP(D_FMA, 2, x, y, z)); case I_asdouble: { Op s[2] = { pick(plain(x, 1), 0), pick(plain(y, 1), 0) }; return vone(e->t, gather(s, 2)); }
    case I_asfloat: case I_asint: case I_asuint: { if (e->n > 1) { x = OP(MOV, 2, x); to_ref(e->arg[1], pick(x, 0), B_UINT); to_ref(e->arg[2], pick(x, 1), B_UINT); return (Val){ .t = &t_void }; } Val v = a[0]; if (v.t->base == B_BOOL) v = vconv(v, tbase(v.t, B_INT)); for (int i = 0; i < v.n; i++) v.o[i] = plain(v.o[i], lanes(&v, i)); v.t = e->t; return v; }
    case I_f16tof32: case I_f32tof16: return vone(e->t, OP(id == I_f16tof32 ? F16TOF32 : F32TOF16, n, x));
    case I_clip: { Op s[16]; u8 b[16]; int k = scalars(a[0], s, b); Op r = OP(LT, 1, s[0], immf(0)); for (int i = 1; i < k; i++) r = OP(OR, 1, r, OP(LT, 1, s[i], immf(0))); if (!(r.f == F_IMM && !r.im[0])) { Ins *i = emit(DISCARD, 0, 1); i->ctl = NZ_BIT; i->s[0] = pick(r, 0); } return (Val){ .t = &t_void }; }
    case I_cross: { static const u8 p[] = { 1, 2, 0 }, q[] = { 2, 0, 1 }; return vone(e->t, mad(3, swiz(x, p, 3), swiz(y, q, 3), fneg(mul(3, swiz(x, q, 3), swiz(y, p, 3))))); }
    case I_determinant: return vone(e->t, det(&a[0], a[0].t->r, 0, (1 << a[0].t->r) - 1));
    case I_transpose: { Val v = a[0]; if (v.t->sh == 2) { v.col = !v.col; } v.t = e->t; return v; }
    case I_dot: return vone(e->t, dotn(n, x, y, a[0].t->base));
    case I_distance: { Op d = add(n, x, fneg(y)); return vone(e->t, n == 1 ? fabs_(d) : OP(SQRT, 1, length2(d, n))); } case I_length: return vone(e->t, n == 1 ? fabs_(x) : OP(SQRT, 1, length2(x, n)));
    case I_normalize: return vone(e->t, mul(n, pick(OP(RSQ, 1, length2(x, n)), 0), x));
    case I_reflect: { Op d = dotn(n, x, y, B_FLOAT); return vone(e->t, mad(n, pick(mul(1, d, immf(-2)), 0), y, x)); }
    case I_refract: { Op d = dotn(n, y, x, B_FLOAT), k = mad(1, fneg(mul(1, z, z)), mad(1, fneg(d), d, immf(1)), immf(1)); Op r = add(n, mul(n, pick(z, 0), x), fneg(mul(n, pick(mad(1, z, d, OP(SQRT, 1, k)), 0), y))); return vone(e->t, OP(MOVC, n, pick(OP(LT, 1, k, immf(0)), 0), immf(0), r)); }
    case I_faceforward: return vone(e->t, OP(MOVC, n, pick(OP(LT, 1, dotn(n, y, z, B_FLOAT), immf(0)), 0), x, fneg(x)));
    case I_lit: { Op nl = OP(MAX, 1, x, immf(0)), ok = OP(AND, 1, OP(LT, 1, immf(0), x), OP(LT, 1, immf(0), y)), s[4] = { immf(1), nl, OP(AND, 1, ok, pow_(1, OP(MAX, 1, y, immf(0)), z)), immf(1) }; return vone(e->t, gather(s, 4)); }
    case I_dst: { Op s[4] = { immf(1), mul(1, pick(x, 1), pick(y, 1)), pick(x, 2), pick(y, 3) }; return vone(e->t, gather(s, 4)); }
    case I_D3DCOLORtoUBYTE4: { static const u8 p[] = { 2, 1, 0, 3 }; return vone(e->t, OP(FTOI, 4, mul(4, swiz(x, p, 4), immf(255.001953f)))); }
    case I_sincos: { Op s, c; sincos_(n, x, &s, &c); to_ref(e->arg[1], s, B_FLOAT); to_ref(e->arg[2], c, B_FLOAT); return (Val){ .t = &t_void }; }
    case I_modf: { Op i = OP(ROUND_Z, n, x); Op fr = add(n, x, fneg(i)); fr = OP(MOV, n, fr); to_ref(e->arg[1], i, B_FLOAT); return vone(e->t, fr); }
    case I_frexp: { Op u = OP(AND, n, plain(x, n), immu(0x7f800000)), nz = OP(INE, n, u, immu(0)); Op ex_ = OP(IADD, n, OP(USHR, n, u, immu(23)), immu((u32)-126)); Op m = OP(OR, n, OP(AND, n, plain(x, n), immu(0x807fffff)), immu(0x3f000000)); m = OP(AND, n, m, nz); to_ref(e->arg[1], OP(ITOF, n, OP(AND, n, ex_, nz)), B_FLOAT); return vone(e->t, m); }
    }
    err(e->at, 3004, "intrinsic '%s' is not supported", intr[id].n);
}
static void emit_vertex(Var *stream, Val v); static void cut_strip(Var *stream); static Val method_(Expr *e);
static Val method(Expr *e) { // đổi lệnh đọc cuối cùng thành bản có phản hồi khi chương trình hỏi trạng thái
    Op cl = immf(0); if (e->clamp) { cl = scalar(e->clamp); if (cl.f != F_IMM) cl = pick(OP(MOV, 1, cl), 0); }
    Val v = method_(e); if (!e->stat && !e->clamp) return v;
    static const u8 to[][2] = { { SAMPLE, FB_SAMPLE }, { SAMPLE_B, FB_SAMPLE_B }, { SAMPLE_D, FB_SAMPLE_D }, { SAMPLE_C, FB_SAMPLE_C }, { SAMPLE_L, FB_SAMPLE_L }, { SAMPLE_C_LZ, FB_SAMPLE_C_LZ }, { GATHER4, FB_GATHER4 }, { GATHER4_C, FB_GATHER4 + 1 }, { GATHER4_PO, FB_GATHER4 + 2 }, { GATHER4_PO_C, FB_GATHER4 + 3 },
        { LD, FB_LD }, { LD_MS, FB_LD_MS }, { LD_UAV_TYPED, FB_LD_UAV }, { LD_RAW, FB_LD_RAW }, { LD_STRUCTURED, FB_LD_STRUCT } };
    for (int i = cc->ni; i-- > 0; ) for (size_t k = 0; k < COUNT(to); k++) if (cc->ins[i].op == to[k][0]) {
        Ins *x = &cc->ins[i]; x->op = to[k][1]; x->nd = 2; x->d[1] = opn(F_NULL, 0); if (x->op >= FB_SAMPLE && x->op <= FB_SAMPLE_C) x->s[x->ns++] = cl;
        if (e->stat) { int t = slots_new(1, 1, false); x->d[1] = dmask(opn(F_TEMP, t), 1); to_ref(e->stat, tmp(t, 1), B_UINT); }
        return v;
    }
    return v;
}
static Val method_(Expr *e) {
    int id = e->op; Expr **a = e->arg; Ref r = gen_ref(e->a); Var *v = r.v; if (r.k != R_OBJ) err(e->at, 3000, "invalid object");
    Type *t = e->a->t; int ob = t->ob, cn = coord_n(t); Val none = { .t = &t_void }; Op x[3];
    if (id == M_Append && ob >= O_POINTS && ob <= O_TRIS) { emit_vertex(v, gen(a[0])); return none; }
    if (id == M_RestartStrip) { cut_strip(v); return none; }
    use_res(v);
    if (id <= M_CalculateLevelOfDetailUnclamped) {
        Ref s = gen_ref(a[0]); Op uv = OP(MOV, a[1]->t->c, gen(a[1]).o[0]); cc->where = e->at; int from = cc->ni;
        #define DYN(x) ({ Val v_ = (x); res_dyn(from, &r); res_dyn(from, &s); v_; })
        if (id >= M_CalculateLevelOfDetail) { use_res(s.v); int q = slots_new(1, 2, false); Ins *i = emit(LOD, 1, 3); i->d[0] = dmask(opn(F_TEMP, q), 3); i->s[0] = uv; i->s[1] = opn(F_RES, v->rid); i->s[1].j = r.slot; i->s[2] = opn(F_SAMP, s.v->rid); i->s[2].j = s.slot; return DYN(vone(e->t, pick(tmp(q, 2), id != M_CalculateLevelOfDetail))); }
        int op = SAMPLE, k = 2, nx = 0, comp = 0; bool g = id >= M_Gather;
        if (id == M_SampleLevel) op = SAMPLE_L; else if (id == M_SampleBias) op = SAMPLE_B; else if (id == M_SampleGrad) op = SAMPLE_D; else if (id == M_SampleCmp) op = SAMPLE_C; else if (id == M_SampleCmpLevelZero) op = SAMPLE_C_LZ; else if (id >= M_GatherCmp) { op = GATHER4_C; comp = id > M_GatherCmp ? id - M_GatherCmpRed : 0; } else if (g) { op = GATHER4; comp = id > M_Gather ? id - M_GatherRed : 0; }
        if (op == SAMPLE_D) { x[0] = gen(a[2]).o[0]; x[1] = gen(a[3]).o[0]; nx = 2; k = 4; } else if (op != SAMPLE && op != GATHER4) { x[0] = scalar(a[2]); nx = 1; k = 3; }
        if (op == SAMPLE && cc->kind != SH_PS) { if (cc->kind == SH_CS || cc->kind == SH_VS) err_hr(E_NOTIMPL_, e->at, 4532, "gradient instructions are only allowed in pixel shaders; use SampleLevel or SampleGrad"); op = SAMPLE_L; x[0] = immf(0); nx = 1; }
        if (g && e->n >= k + 4) { Op o[4]; for (int q = 0; q < 4; q++) { Op of = gen(a[k + q]).o[0]; o[q] = pick(sample(op, v, r.slot, s.v, s.slot, uv, nx, x, e->t, &of, comp).o[0], 3); } return DYN(vone(e->t, gather(o, 4))); }
        Op of = immu(0); bool hof = e->n > k && offset_n(t); if (hof) { of = fill(gen(a[k]).o[0], offset_n(t)); if (of.f == F_IMM) for (int q = offset_n(t); q < 4; q++) of.im[q] = 0; }
        return DYN(sample(op, v, r.slot, s.v, s.slot, uv, nx, x, e->t, hof ? &of : NULL, comp));
    }
    if (id == M_GetDimensions) {
        if (ob == O_STRUCT || ob == O_BYTE || ob == O_BUFFER || ob == O_APPEND || ob == O_CONSUME) { int q = slots_new(1, 1, false); Ins *i = emit(BUFINFO, 1, 1); i->d[0] = dmask(opn(F_TEMP, q), 1); r.k = R_OBJ; i->s[0] = buf_op(&r); to_ref(a[0], tmp(q, 1), B_UINT); if (e->n > 1) to_ref(a[1], immu((u32)comps(t->el) * 4), B_UINT); return none; }
        bool ms = ob == O_2DMS || ob == O_2DMSA; int nd = ob == O_CUBE ? 2 : ob == O_CUBEA ? 3 : cn; bool mip = !ms && e->n > nd; Op lv = mip ? scalar(a[0]) : immu(0); if (mip && a[0]->t->base == B_FLOAT) lv = conv(lv, 1, B_FLOAT, B_UINT); int q = slots_new(1, 4, false); r.k = R_OBJ; Op o = buf_op(&r); Ins *i = emit(RESINFO, 1, 2); i->ctl = 2 << 11; i->d[0] = dmask(opn(F_TEMP, q), 15); i->s[0] = lv; i->s[1] = o; Op d = tmp(q, 4);
        for (int k = 0; k < nd; k++) to_ref(a[k + mip], pick(d, k), B_UINT);
        if (mip && e->n > nd + 1) to_ref(a[nd + 1], pick(d, 3), B_UINT);
        if (ms && e->n > nd) { int s = slots_new(1, 1, false); i = emit(SAMPLE_INFO, 1, 1); i->ctl = 1 << 11; i->d[0] = dmask(opn(F_TEMP, s), 1); i->s[0] = o; to_ref(a[nd], tmp(s, 1), B_UINT); }
        return none;
    }
    if (id == M_GetSamplePosition) { Op s = scalar(a[0]); int q = slots_new(1, 2, false); r.k = R_OBJ; Ins *i = emit(SAMPLE_POS, 1, 2); i->d[0] = dmask(opn(F_TEMP, q), 3); i->s[0] = buf_op(&r); i->s[1] = s; return vone(e->t, tmp(q, 2)); }
    if (ob == O_BYTE) {
        if (id >= M_InterlockedAdd) { r.k = R_BUF; Op ad = scalar(a[0]); r.dyn = OP(MOV, 1, ad); atomic(id - M_InterlockedAdd + I_InterlockedAdd, r, a + 1, e->n - 1, a[1]->t->base == B_INT ? B_INT : B_UINT); return none; }
        r.k = R_BUF; Op ad = pick(OP(MOV, 1, plain(scalar(a[0]), 1)), 0); if (ad.f == F_IMM) r.off = (int)ad.im[0]; else r.dyn = ad;
        if (id <= M_Load4) return vone(e->t, buf_load(&r, 0, e->t->c, B_UINT));
        Op val = gen(a[1]).o[0]; buf_store(&r, 0, a[1]->t->c, 0, val); return none;
    }
    if (id == M_Load && ob <= O_BUFFER) {
        Val c = gen(a[0]); Op s[4], p = plain(c.o[0], c.t->c); for (int k = 0; k < 4; k++) s[k] = immu(0); for (int k = 0; k < cn && k < 4; k++) s[k] = pick(p, k);
        bool ms = ob == O_2DMS || ob == O_2DMSA; if (!ms && ob != O_BUFFER && !t->rw) s[3] = e->mips ? scalar(a[1]) : pick(p, cn);
        Op si = ms ? scalar(a[1]) : immu(0), at = ob == O_BUFFER ? OP(MOV, 1, s[0]) : gather(s, 4); int n = e->t->c, q; Op of = immu(0); int oi = ms ? 2 : 1; bool hof = !e->mips && e->n > oi && offset_n(t); if (hof) { of = gen(a[oi]).o[0]; if (of.f != F_IMM) err(e->at, 3515, "texture offset must be a literal expression"); for (int k = offset_n(t); k < 4; k++) of.im[k] = 0; }
        q = slots_new(1, n, false); r.k = R_OBJ; Op o = buf_op(&r); Ins *i = emit(t->rw ? LD_UAV_TYPED : ms ? LD_MS : LD, 1, ms ? 3 : 2); i->d[0] = dmask(opn(F_TEMP, q), (1 << n) - 1); i->s[0] = at; i->s[1] = o; if (ms) i->s[2] = si; if (hof) for (int k = 0; k < 3; k++) if (of.im[k]) { i->off = true; i->of[k] = (i8)of.im[k]; }
        return vone(e->t, tmp(q, n));
    }
    if (id == M_Load) { r.k = R_BUF; r.t = e->t; r.addr = pick(OP(MOV, 1, plain(scalar(a[0]), 1)), 0); return load(r); }
    if (id == M_Append || id == M_Consume || id == M_IncrementCounter || id == M_DecrementCounter) {
        v->counter = true; Val w = { 0 }; if (id >= M_IncrementCounter) { v->cdir |= id == M_IncrementCounter ? 1 : 2; if (v->cdir == 3) err(e->at, 4711, "'%s': the counter of a UAV cannot be both incremented and decremented", v->name); } if (id == M_Append) w = gen(a[0]); bool al_ = id == M_Append || id == M_IncrementCounter; int q = slots_new(1, 1, false); r.k = R_OBJ; Op u = buf_op(&r); Ins *i = emit(al_ ? IMM_ATOMIC_ALLOC : IMM_ATOMIC_CONSUME, 2, 0); i->d[0] = dmask(opn(F_TEMP, q), 1); i->d[1] = u;
        if (id >= M_IncrementCounter) return vone(e->t, tmp(q, 1));
        r.k = R_BUF; r.addr = tmp(q, 1); r.t = t->el; r.off = 0; if (id == M_Consume) return load(r); store(r, w); return none;
    }
    err(e->at, 3018, "method '%s' is not supported on this object", meth[id]);
}

// ======== câu lệnh, inline hàm ========
typedef struct { Func *f; int *rmap, *pmap[64], *omap[64], *smap[4]; Var *stream[4]; int ns; bool pcf; } Entry;
static __thread Entry en;
static void entry_return(const Val *v);
static int rflow(const Stmt *s) { // bit 0: có thể return, bit 1: chắc chắn return (tính cả các câu sau nó)
    int may = 0; for (; s; s = s->next) {
        int f = 0; if (s->k == S_RETURN) f = 3; else if (s->k == S_BLOCK) f = rflow(s->a); else if (s->k == S_IF) { int a = rflow(s->a), b = rflow(s->b); f = ((a | b) & 1) | (a & b & 2); } else if (s->k == S_FOR || s->k == S_WHILE || s->k == S_DO || s->k == S_SWITCH) f = rflow(s->a) & 1;
        may |= f & 1; if (f & 2) return 3;
    }
    return may;
}
static bool tail_ok(const Stmt *s) {
    for (; s; s = s->next) {
        if (s->k == S_RETURN) return true;
        int f = s->k == S_IF ? (rflow(s->a) | rflow(s->b)) & 1 : s->k == S_BLOCK || s->k == S_FOR || s->k == S_WHILE || s->k == S_DO || s->k == S_SWITCH ? rflow(s->a) & 1 : 0;
        if (!f) continue;
        if (s->k == S_BLOCK) return (!s->next || rflow(s->a) & 2) && tail_ok(s->a);
        if (s->k != S_IF || !tail_ok(s->a) || !tail_ok(s->b)) return false;
        if (!s->next) return true;
        int a = rflow(s->a), b = rflow(s->b); if ((a & 2) && (b & 2)) return true;
        if (((a & 2) && !(b & 1)) || ((b & 2) && !(a & 1))) return tail_ok(s->next);
        return false;
    }
    return true;
}
static int gen_list(Stmt *s);
static void forget_var(Var *v) { while (v && v->alias) v = root_var(v->alias); if (v && v->slot >= 0) for (int k = 0; k < cc->slot[v->slot].len; k++) if (cc->slot[v->slot + k].known) note(v->slot + k, 15); }
static void forget_expr(const Expr *e) { // mọi biến mà e có thể ghi
    if (!e) return;
    if (e->k == E_ASSIGN || e->k == E_INCDEC) forget_var(root_var(e->a));
    if (e->k == E_CALL) for (int i = 0; i < cc->ng; i++) if (cc->glob[i]->is_static && !cc->glob[i]->is_const) forget_var(cc->glob[i]);
    if (e->k == E_CALL || e->k == E_INTRIN || e->k == E_METHOD) for (int i = 0; i < e->n; i++) if (e->arg[i] && e->arg[i]->t->k != K_OBJ && (e->k != E_CALL || e->fn->p[i]->out)) forget_var(root_var(e->arg[i]));
    if (e->stat) forget_var(root_var(e->stat));
    forget_expr(e->a); forget_expr(e->b); forget_expr(e->c); for (int i = 0; i < e->n; i++) forget_expr(e->arg[i]);
}
static void forget_stmt(const Stmt *s) { for (; s; s = s->next) { forget_expr(s->e); forget_expr(s->step); forget_stmt(s->init); forget_stmt(s->a); forget_stmt(s->b); } }
static void frame_push(Frame *f, int k, Stmt *s) { *f = (Frame){ .up = cc->frame, .k = (u8)k, .s = s, .blk = cc->blk }; cc->frame = f; }
static void brk_if(Op c) { Ins *i = emit(BREAKC, 0, 1); i->ctl = NZ_BIT; i->s[0] = c; }
static int after_loop(const Stmt *s) { // sau một vòng hay switch có return bên trong: chuyển tiếp ra ngoài
    Inl *in = cc->inl; if (!in || !in->wrap || in->flag < 0 || !(rflow(s->a) & 1)) return 0;
    Slot *f = &cc->slot[in->flag]; if (f->known & 1) { if (!f->v[0]) return 0; emit(BREAK, 0, 0); if (cc->frame) cc->frame->dyn_break = true; return 2; }
    brk_if(tmp(in->flag, 1)); if (cc->frame) cc->frame->dyn_break = true; return 0;
}
static void kill_ins(int i) { cc->ins[i].dead = true; }
static bool try_unroll(Stmt *s, int *code) {
    int ni = cc->ni, nl = cc->nl, blk = cc->blk; int cap = s->unroll ? (s->count ? s->count : 1024) : cc->major < 4 ? 1024 : 64, room = s->unroll || cc->major < 3 ? 120000 : cc->major < 4 ? 6000 : 2500; int i0 = cc->nicb; (void)i0;
    int p = cc->ni; emit(LOOP, 0, 0); block_in(); Frame f; frame_push(&f, 2, s); int log0 = cc->nl; bool ok = true, stop = false; *code = 0; bool any_cont = false;
    for (int it = 0; !stop; it++) {
        if (s->k != S_DO || it) { if (s->e) { Op c = scalar(s->e); if (c.f != F_IMM) { ok = false; break; } if (!c.im[0]) break; } else if (!s->unroll) { ok = false; break; } }
        if (it >= cap) { if (s->unroll && s->count) break; ok = false; break; }
        int q = cc->ni; emit(LOOP, 0, 0); block_in(); f.blk = cc->blk; f.dyn_cont = false; bool cont = false; int lg = cc->nl; f.broken = false; cc->fail = false;
        int c = gen_list(s->a); if (c == 3) { cont = true; c = 0; } // 3: continue chắc chắn
        block_out(); if (f.dyn_cont) { any_cont = true; emit(BREAK, 0, 0); emit(ENDLOOP, 0, 0); forget_since(lg); c = 0; } else kill_ins(q);
        (void)cont; if (cc->fail || (f.dyn_break && any_cont) || cc->ni - ni > room) { ok = false; break; }
        if (f.broken) break;
        if (c) { *code = c == 1 ? 0 : c; stop = true; break; }
        if (s->step) gen(s->step);
    }
    cc->frame = f.up; cc->blk = blk;
    if (!ok) { while (cc->nl > nl) { Log *l = &cc->log[--cc->nl]; cc->slot[l->slot].known = l->known; memcpy(cc->slot[l->slot].v, l->v, 16); } cc->ni = ni; cc->fail = false; return false; }
    if (f.dyn_break) { emit(BREAK, 0, 0); emit(ENDLOOP, 0, 0); forget_since(log0); *code = 0; } else kill_ins(p);
    return true;
}
static int gen_loop(Stmt *s) {
    int code; if (s->init) gen_list(s->init);
    if (!s->loop && (s->unroll || s->k == S_FOR || s->k == S_WHILE)) { if (try_unroll(s, &code)) { int a = after_loop(s); return a ? a : code; } if (s->unroll && !s->count) warn(s->at, 3511, "unable to unroll loop, it is compiled as a real loop"); }
    int log0 = cc->nl; forget_stmt(s->a); forget_expr(s->e); forget_expr(s->step); emit(LOOP, 0, 0); block_in(); Frame f; frame_push(&f, 0, s);
    if (s->k != S_DO && s->e) { Op c = scalar(s->e); if (c.f != F_IMM) { Ins *i = emit(BREAKC, 0, 1); i->s[0] = c; } else if (!c.im[0]) emit(BREAK, 0, 0); }
    int c = gen_list(s->a);
    if (!c) { if (s->step) gen(s->step); if (s->k == S_DO) { Op k = scalar(s->e); if (k.f != F_IMM) { Ins *i = emit(BREAKC, 0, 1); i->s[0] = k; } else if (!k.im[0]) emit(BREAK, 0, 0); } }
    cc->frame = f.up; block_out(); emit(ENDLOOP, 0, 0); forget_since(log0); return after_loop(s);
}
static int gen_switch(Stmt *s) {
    Op v = scalar(s->e); int log0 = cc->nl; Frame f;
    if (v.f == F_IMM) { // biết trước nhánh nào
        Stmt *c = NULL, *d = NULL; for (Stmt *x = s->a; x; x = x->next) if (x->k == S_CASE) { if (x->is_default) d = x; else if ((u32)x->val == v.im[0] && !c) c = x; }
        if (!c) c = d;
        if (!c) return 0;
        int p = cc->ni; emit(LOOP, 0, 0); block_in(); frame_push(&f, 4, s); int code = gen_list(c); cc->frame = f.up; block_out();
        if (f.dyn_break) { emit(BREAK, 0, 0); emit(ENDLOOP, 0, 0); forget_since(log0); code = 0; } else kill_ins(p);
        if (code == 1) code = 0;
        int a = after_loop(s); return a ? a : code;
    }
    if (cc->major < 4) { // không có switch: mỗi nhóm nhãn thành một if
        v = pick(OP(MOV, 1, v), 0); Op none = immu(~0u); for (Stmt *x = s->a; x; x = x->next) if (x->k == S_CASE && !x->is_default) none = OP(AND, 1, none, OP(INE, 1, v, immu((u32)x->val)));
        for (Stmt *x = s->a, *prev = NULL; x; prev = x, x = x->next) {
            if (x->k != S_CASE || (prev && prev->k == S_CASE)) continue;
            Op k = immu(0); for (Stmt *y = x; y && y->k == S_CASE; y = y->next) k = OP(OR, 1, k, y->is_default ? none : OP(IEQ, 1, v, immu((u32)y->val)));
            Ins *q = emit(IF_, 0, 1); q->ctl = NZ_BIT; q->s[0] = k; block_in(); int p = cc->ni, l1 = cc->nl; emit(LOOP, 0, 0); block_in(); frame_push(&f, 4, s); gen_list(x); cc->frame = f.up; block_out();
            if (f.dyn_break) { emit(BREAK, 0, 0); emit(ENDLOOP, 0, 0); forget_since(l1); } else kill_ins(p);
            block_out(); emit(ENDIF, 0, 0); forget_since(log0);
        }
        return after_loop(s);
    }
    Ins *i = emit(SWITCH, 0, 1); i->s[0] = v; frame_push(&f, 1, s); bool open = false, has = false; int c = 0;
    for (Stmt *x = s->a; x; x = x->next) {
        if (x->k == S_CASE) { if (open && !c && has) {} if (!open || has) { if (open) block_out(); forget_since(log0); block_in(); open = true; has = false; } i = emit(x->is_default ? DEFAULT : CASE, 0, x->is_default ? 0 : 1); if (!x->is_default) i->s[0] = immu((u32)x->val); c = 0; continue; }
        if (!open) continue;
        has = true; if (c) continue;
        Stmt one = *x; one.next = NULL; c = gen_list(&one);
        bool last = true; for (Stmt *y = x->next; y; y = y->next) last = false;
        if (last && !c) emit(BREAK, 0, 0);
    }
    if (open) block_out();
    cc->frame = f.up; emit(ENDSWITCH, 0, 0); forget_since(log0); return after_loop(s);
}
static int gen_if(Stmt *s, Stmt *rest, bool tail) { // tail: phần còn lại của danh sách dời vào nhánh không return
    Op c = scalar(s->e); int ra = tail ? rflow(s->a) : 0, rb = tail ? rflow(s->b) : 0;
    if (c.f == F_IMM) { int k = gen_list(c.im[0] ? s->a : s->b); return k ? k : tail ? gen_list(rest) : 0; }
    int log0 = cc->nl; Ins *i = emit(IF_, 0, 1); i->ctl = NZ_BIT; i->s[0] = c;
    block_in(); int ka = gen_list(s->a); if (tail && !ka && !(ra & 2)) ka = gen_list(rest); block_out();
    int kb = 0; if (s->b || (tail && !(rb & 2) && rest)) { emit(ELSE, 0, 0); forget_since(log0); block_in(); kb = gen_list(s->b); if (tail && !kb && !(rb & 2)) kb = gen_list(rest); block_out(); }
    emit(ENDIF, 0, 0); forget_since(log0); if (ka == 3) ka = 1; if (kb == 3) kb = 1; return ka && kb ? (ka > kb ? ka : kb) : 0;
}
// 0: chạy tiếp; 1: đã break/continue; 2: đã return; 3: continue không điều kiện trong vòng đang trải
static int gen_list(Stmt *s) {
    for (; s; s = s->next) {
        cc->where = s->at; int c = 0;
        switch (s->k) {
        case S_EXPR: gen(s->e); break;
        case S_DECL: {
            Var *v = s->v; if (s->e) { Val x = gen(s->e); var_slots(v, x.col); store((Ref){ .k = R_SLOT, .t = v->t, .slot = v->slot, .rel = -1, .col = v->col }, x); }
            else var_slots(v, false);
            break;
        }
        case S_BLOCK: c = gen_list(s->a); break;
        case S_IF: { bool tail = cc->inl && !cc->inl->wrap && ((rflow(s->a) | rflow(s->b)) & 1) && s->next; c = gen_if(s, s->next, tail); if (tail) return c; break; }
        case S_FOR: case S_WHILE: case S_DO: c = gen_loop(s); break;
        case S_SWITCH: c = gen_switch(s); break;
        case S_DISCARD: if (cc->kind != SH_PS) err_hr(E_NOTIMPL_, s->at, 4532, "discard is only allowed in pixel shaders"); { Ins *i = emit(DISCARD, 0, 1); i->ctl = NZ_BIT; i->s[0] = immu(~0u); break; }
        case S_CASE: break;
        case S_BREAK: { Frame *f = cc->frame; if (!f) return 1; if ((f->k == 2 || f->k == 4) && cc->blk == f->blk) { f->broken = true; return 1; } f->dyn_break = true; emit(BREAK, 0, 0); return 1; }
        case S_CONTINUE: {
            Frame *f = cc->frame; bool sw = false; while (f && (f->k == 1 || f->k == 4)) { sw = true; f = f->up; } if (!f) return 1;
            if (f->k == 2) { if (sw) { cc->fail = true; return 1; } if (cc->blk == f->blk) return 3; f->dyn_cont = true; emit(BREAK, 0, 0); return 1; }
            if (sw && cc->frame->k == 4) err(s->at, 3500, "continue inside a constant switch is not supported"); 
            if (f->s->step) gen(f->s->step);
            if (f->s->k == S_DO) { Op k = scalar(f->s->e); Ins *i = emit(BREAKC, 0, 1); i->s[0] = k; }
            emit(CONTINUE, 0, 0); return 1;
        }
        case S_RETURN: {
            Inl *in = cc->inl; if (!in) { Val v = { .t = &t_void }; if (s->e) v = gen(s->e); entry_return(&v); return 2; }
            if (s->e) { Val v = gen(s->e); if (in->ret < 0) { in->nret = v.col; in->ret = slots_new(v.col ? v.t->c : slots_of(v.t), 4, true); } store((Ref){ .k = R_SLOT, .t = in->f->ret, .slot = in->ret, .rel = -1, .col = in->nret }, v); }
            if (!in->wrap) return 2;
            if (cc->frame == in->base) { if (cc->blk != in->base->blk) { in->base->dyn_break = true; emit(BREAK, 0, 0); } return 2; }
            u8 z = 0; if (in->flag < 0) err(s->at, 3000, "return flag"); slot_put(in->flag, -1, 0, &z, 1, immu(~0u)); for (Frame *f = cc->frame; f && f != in->base; f = f->up) if (f->k == 2 && f->dyn_cont) cc->fail = true;
            cc->frame->dyn_break = true; emit(BREAK, 0, 0); return 2;
        }
        }
        if (c) return c;
    }
    return 0;
}
static bool loop_ret(const Stmt *s) { for (; s; s = s->next) { if (s->k == S_FOR || s->k == S_WHILE || s->k == S_DO || s->k == S_SWITCH) { if (rflow(s->a) & 1) return true; } else if (loop_ret(s->a) || loop_ret(s->b)) return true; } return false; }
static Val call(Expr *e) {
    Func *f = e->fn; if (!f->body) err(e->at, 3521, "function '%s' is missing its implementation", f->name);
    if (f->active) err_hr(E_NOTIMPL_, e->at, 3500, "'%s': recursive functions not allowed", f->name);
    if (++cc->nest > 200) err(e->at, 3500, "function calls nested too deeply");
    Val *a = al(sizeof(Val) * (size_t)(f->n + 1)); Ref *o = al(sizeof(Ref) * (size_t)(f->n + 1));
    for (int i = 0; i < f->n; i++) {
        Var *p = f->p[i]; if (p->t->k == K_OBJ || has_obj(p->t)) continue;
        if (p->out) { o[i] = gen_ref(e->arg[i]); if (p->in) a[i] = freeze(vconv(load(o[i]), p->t)); } else { a[i] = gen(e->arg[i]); for (int j = i + 1; j < f->n; j++) if (has_fx(e->arg[j])) { a[i] = freeze(a[i]); break; } }
    }
    for (int i = 0; i < f->n; i++) {
        Var *p = f->p[i]; if (p->t->k == K_OBJ || has_obj(p->t)) { p->alias = e->arg[i]; continue; }
        var_slots(p, p->in && !p->out && a[i].col); if (p->in) store((Ref){ .k = R_SLOT, .t = p->t, .slot = p->slot, .rel = -1, .col = p->col }, a[i]);
    }
    Inl in = { .up = cc->inl, .f = f, .ret = -1, .flag = -1 }; if (!f->wrap) f->wrap = tail_ok(f->body) ? 1 : 2; in.wrap = f->wrap == 2; f->active = true; Frame *keep = cc->frame, fr; int log0 = 0, at = 0;
    if (in.wrap) { if (loop_ret(f->body)) { in.flag = slots_new(1, 1, true); u8 z = 0; slot_put(in.flag, -1, 0, &z, 1, immu(0)); } at = cc->ni; log0 = cc->nl; emit(LOOP, 0, 0); block_in(); frame_push(&fr, 3, NULL); in.base = &fr; }
    cc->inl = &in; int c = gen_list(f->body); (void)c; cc->inl = in.up; f->active = false;
    if (in.wrap) { block_out(); if (fr.dyn_break) { emit(BREAK, 0, 0); emit(ENDLOOP, 0, 0); forget_since(log0); } else kill_ins(at); }
    cc->frame = keep; cc->nest--; cc->where = e->at;
    for (int i = 0; i < f->n; i++) { Var *p = f->p[i]; if (!p->out || p->t->k == K_OBJ || has_obj(p->t)) continue; Val v = load((Ref){ .k = R_SLOT, .t = p->t, .slot = p->slot, .rel = -1, .col = p->col }); if (f->n > 1) v = freeze(v); store(o[i], vconv(v, o[i].t)); }
    if (f->ret->k == K_VOID) return (Val){ .t = &t_void };
    if (in.ret < 0) { Val z = vnew(f->ret, slots_of(f->ret)); for (int i = 0; i < z.n; i++) z.o[i] = immu(0); return z; }
    return load((Ref){ .k = R_SLOT, .t = f->ret, .slot = in.ret, .rel = -1, .col = in.nret });
}

// ======== vào ra của tầng shader ========
static const struct { const char *n; int sys; } sysn[] = { { "SV_Position", 1 }, { "SV_ClipDistance", 2 }, { "SV_CullDistance", 3 }, { "SV_RenderTargetArrayIndex", 4 }, { "SV_ViewportArrayIndex", 5 }, { "SV_VertexID", 6 }, { "SV_PrimitiveID", 7 }, { "SV_InstanceID", 8 }, { "SV_IsFrontFace", 9 }, { "SV_SampleIndex", 10 }, { "SV_TessFactor", 11 }, { "SV_InsideTessFactor", 12 }, { "SV_Target", 64 }, { "SV_Depth", 65 }, { "SV_Coverage", 66 }, { "SV_DepthGreaterEqual", 67 }, { "SV_DepthLessEqual", 68 }, { "SV_StencilRef", 69 }, { "SV_InnerCoverage", 70 },
    { "SV_DispatchThreadID", 132 }, { "SV_GroupID", 133 }, { "SV_GroupThreadID", 134 }, { "SV_GroupIndex", 136 }, { "SV_GSInstanceID", 137 }, { "SV_OutputControlPointID", 122 }, { "SV_DomainLocation", 128 } }; // trên 100: thanh ghi riêng, số trừ 100 là loại toán hạng
static bool ieq(const char *a, const char *b, size_t n) { for (size_t i = 0; i < n; i++) if (tolower((u8)a[i]) != tolower((u8)b[i])) return false; return true; }
static int imode(int f, bool integer) { if (f & IN_CONST) return 1; if (f & IN_NOPERSP) return f & IN_SAMPLE ? 7 : f & IN_CENTROID ? 5 : 4; if (f & IN_SAMPLE) return 6; if (f & IN_CENTROID) return 3; return integer && !(f & IN_LINEAR) ? 1 : 2; }
enum { IO_IN, IO_OUT, IO_PCOUT, IO_PCIN };
static int sig_add(int dir, const char *sem, int idx, const Type *t, int interp, int stream) {
    Sig **arr = dir == IO_IN ? &cc->in : dir == IO_OUT ? &cc->out : &cc->pc; int *n = dir == IO_IN ? &cc->nin : dir == IO_OUT ? &cc->nout : &cc->npc;
    if (!*arr) *arr = al(sizeof(Sig) * 256);
    if (*n >= 250) err(cc->where, 4502, "too many shader inputs or outputs");
    size_t l = strlen(sem), k = l; while (k && isdigit((u8)sem[k - 1])) k--;
    int num = k < l ? atoi(sem + k) : 0; Sig s = { .name = dupn(sem, k), .idx = num + idx, .type = t->base == B_FLOAT ? 3 : t->base == B_INT ? 2 : 1, .mask = (u8)((1 << t->c) - 1), .spec = -1, .reg = -1, .stream = stream, .rows = 1 };
    if (cc->major < 4) { // tên semantic của Direct3D 9
        #define NM(x) (k == strlen(x) && ieq(sem, x, k))
        bool ps = cc->kind == SH_PS; if (NM("SV_Position")) { if (ps) s.sys = 201; else { s.name = "POSITION"; } }
        if (ps && dir == IO_IN && (NM("VPOS") || s.sys == 201)) s.sys = 201; else if (ps && dir == IO_IN && (NM("VFACE") || NM("SV_IsFrontFace"))) s.sys = 202;
        if (ps && dir == IO_OUT) { if (NM("COLOR") || NM("SV_Target")) s.sys = 64, s.name = "COLOR"; else if (NM("DEPTH") || NM("SV_Depth")) s.sys = 65, s.name = "DEPTH", s.spec = 12; else err(cc->where, 4502, "invalid ps output semantic '%s'", sem); }
        s.interp = 2; for (int i = 0; i < *n; i++) if ((*arr)[i].idx == s.idx && !strcasecmp((*arr)[i].name, s.name)) { if (dir == IO_IN) return i; err(cc->where, 4504, "duplicate semantic '%s%d'", s.name, s.idx); }
        (*arr)[*n] = s; return (*n)++;
    }
    for (size_t i = 0; i < COUNT(sysn); i++) if (strlen(sysn[i].n) == k && ieq(sem, sysn[i].n, k)) { s.sys = sysn[i].sys; }
    if (!s.sys && k > 3 && ieq(sem, "SV_", 3)) err(cc->where, 4502, "invalid system value semantic '%s'", sem);
    if (cc->compat && !s.sys) { if (dir == IO_OUT && cc->kind != SH_PS && k == 8 && ieq(sem, "POSITION", 8) && !s.idx) s.sys = 1, s.name = "SV_Position"; if (dir == IO_OUT && cc->kind == SH_PS && k == 5 && ieq(sem, "COLOR", 5)) s.sys = 64, s.name = "SV_Target"; if (dir == IO_OUT && cc->kind == SH_PS && k == 5 && ieq(sem, "DEPTH", 5)) s.sys = 65, s.name = "SV_Depth"; }
    if (s.sys == 11 || s.sys == 12) { const char *d = cc->domain ? cc->domain : ""; s.sys += d[0] == 't' ? 2 : d[0] == 'i' ? 4 : 0; if (d[0] == 'i') s.sys = s.idx ? 15 : 16; }
    if (cc->kind == SH_VS && dir == IO_IN && s.sys != 6 && s.sys != 8) s.sys = 0;
    if (dir == IO_OUT && cc->kind == SH_PS && s.sys == 64 && s.idx > 7) err(cc->where, 4502, "invalid ps output semantic '%s'", sem);
    if (dir == IO_OUT && cc->kind == SH_PS && s.sys < 64) err(cc->where, 4502, "invalid ps output semantic '%s'", sem);
    if (s.sys > 100) { if (dir != IO_IN) err(cc->where, 4502, "invalid output semantic '%s'", sem); s.spec = s.sys - 100; s.sys = 0; } else if (dir == IO_OUT && s.sys >= 65) s.spec = s.sys == 65 ? 12 : s.sys == 66 ? 15 : s.sys == 67 ? 38 : s.sys == 68 ? 39 : 41; else if (dir == IO_IN && s.sys == 66) s.spec = 35; else if (dir == IO_IN && s.sys == 70) s.spec = 42;
    else if (dir == IO_IN && s.sys == 7 && (cc->kind == SH_GS || cc->kind == SH_HS || cc->kind == SH_DS)) s.spec = 11;
    if (cc->kind == SH_CS && dir == IO_IN && s.spec < 0) err(cc->where, 4502, "invalid cs input semantic '%s'", sem);
    s.interp = (u8)(s.sys == 1 ? (cc->kind == SH_PS && interp & (IN_CENTROID | IN_SAMPLE) ? imode(interp | IN_NOPERSP, false) : 4) : s.sys >= 4 && s.sys <= 10 ? 1 : imode(interp, t->base != B_FLOAT));
    for (int i = 0; i < *n; i++) if ((*arr)[i].idx == s.idx && (*arr)[i].stream == stream && !strcmp((*arr)[i].name, s.name)) { if (dir == IO_IN && (s.spec >= 0 || en.pcf)) return i; if (dir == IO_PCIN) return i; err(cc->where, 4504, "duplicate semantic '%s%d'", s.name, s.idx); }
    (*arr)[*n] = s; return (*n)++;
}
static void group_rows(int dir, const int *map, int from, int to) { // các hàng của một mảng phải thẳng cột ở các thanh ghi liền nhau
    Sig *a = dir == IO_IN ? cc->in : dir == IO_OUT ? cc->out : cc->pc; if (to - from < 2) return;
    for (int i = from + 1; i < to; i++) if (map[i] != map[from] + i - from || a[map[i]].spec >= 0) return;
    for (int i = from; i < to; i++) a[map[i]].rows = i == from ? to - from : 0;
}
static void io_walk(Type *t, const char *sem, int *idx, int interp, int dir, int stream, int *map, int *n) {
    if (t->k == K_STRUCT) { for (int i = 0; i < t->nf; i++) { int k = 0; Field *f = &t->f[i]; if (f->sem) io_walk(f->t, f->sem, &k, interp | f->interp, dir, stream, map, n); else { if (!sem && f->t->k != K_STRUCT) err(cc->where, dir == IO_IN ? 3502 : 3503, "'%s': %s parameter missing semantics", f->name, dir == IO_IN ? "input" : "output"); io_walk(f->t, sem, idx, interp | f->interp, dir, stream, map, n); } } return; }
    if (t->k == K_ARR) { int a = *n; for (int i = 0; i < t->count; i++) io_walk(t->el, sem, idx, interp, dir, stream, map, n); if (t->el->k == K_NUM) group_rows(dir, map, a, *n); return; }
    if (t->k != K_NUM) err(cc->where, 3502, "objects cannot be shader inputs or outputs");
    if (!sem) err(cc->where, dir == IO_IN ? 3502 : 3503, "%s parameter missing semantics", dir == IO_IN ? "input" : "output");
    bool col = t->sh == 2 && !t->rowm; int k = t->sh == 2 ? (col ? t->c : t->r) : 1; Type *e = tvec(t->base, col ? t->r : t->c); int from = *n;
    for (int i = 0; i < k; i++) { int s = sig_add(dir, sem, (*idx)++, e, interp, stream); if (*n >= 1000) err(cc->where, 4502, "too many shader inputs or outputs"); map[(*n)++] = s; }
    group_rows(dir, map, from, *n);
}
static void sig_pack(Sig *s, int n, int mode) { // 0: mỗi phần tử một thanh ghi; 1: gói như fxc; 2: theo số SV_Target
    u8 used[256] = { 0 }, im[256] = { 0 }; int top = 0;
    for (int pass = 0; pass < 2; pass++) for (int i = 0; i < n; i++) {
        bool late = mode == 1 && cc->kind == SH_PS && s[i].sys >= 7 && s[i].sys <= 10 && s[i].sys != 8; if (late != pass || s[i].spec >= 0) continue;
        int c = s[i].mask == 15 ? 4 : s[i].mask == 7 ? 3 : s[i].mask == 3 ? 2 : 1;
        if (mode == 2) { s[i].reg = s[i].idx; continue; }
        if (mode == 0 || late) { s[i].reg = top++; used[s[i].reg] = 15; continue; }
        if (!s[i].rows) continue;
        int r = 0, h = s[i].rows; bool alone = s[i].sys == 2 || s[i].sys == 3; // SV_ClipDistance không chung với phần tử thường
        u8 kind = (u8)(s[i].interp | (alone ? 64 : 0) | s[i].stream << 5);
        for (; r + h < 250; r++) { int st = 0; bool ok = true; for (int q = r; q < r + h; q++) { if (used[q] && im[q] != kind) ok = false; int e = used[q] ? 32 - __builtin_clz(used[q]) : 0; if (e > st) st = e; } if (!ok || st + c > 4) continue; for (int q = 0; q < h; q++) { Sig *x = &s[i + q]; x->reg = r + q; x->start = (u8)st; x->mask = (u8)(((1 << c) - 1) << st); used[r + q] |= x->mask; im[r + q] = kind; } break; }
        r += h - 1;
        if (r + 1 > top) top = r + 1;
    }
}
static Val in_val(Type *t, const int *map, int *at, int vertex, bool sub, int dir) {
    if (t->k == K_NUM) {
        bool col = t->sh == 2 && !t->rowm; Val v = vnew(t, t->sh == 2 ? (col ? t->c : t->r) : 1); v.col = col; int m = col ? t->r : t->c;
        for (int i = 0; i < v.n; i++) { int q = map[(*at)++]; Sig *s = dir == IO_IN ? &cc->in[q] : dir == IO_OUT ? &cc->out[q] : &cc->pc[q]; Op o = opn(s->spec >= 0 ? F_SPEC : F_IN, s->spec >= 0 ? s->spec : q); o.j = vertex; o.vrelc = dir; for (int k = 0; k < 4; k++) o.sw[k] = (u8)(s->start + (k < m ? k : m - 1)); if (s->spec == 36 || s->spec == 11 || s->spec == 37 || s->spec == 22 || s->spec == 35 || s->spec == 42) o = pick(o, 0); v.o[i] = t->base == B_BOOL && s->sys != 9 ? OP(INE, m, o, immu(0)) : o; }
        return sub ? turn(v, false) : v;
    }
    Val v = vnew(t, slots_of(t)); int k = 0, n = t->k == K_ARR ? t->count : t->nf; for (int i = 0; i < n; i++) { Val x = in_val(t->k == K_ARR ? t->el : t->f[i].t, map, at, vertex, true, dir); memcpy(v.o + k, x.o, sizeof(Op) * (size_t)x.n); k += x.n; } return v;
}
static void out_put(Type *t, const int *map, int *at, const Val *v, int *slot, int dir) {
    if (t->k == K_NUM) {
        Val x = { .t = t, .col = v->col && t->sh == 2, .o = v->o + *slot }; x.n = x.col ? t->c : slots_of(t); *slot += x.n; x = turn(x, t->sh == 2 && !t->rowm); int m = x.col ? t->r : t->c;
        for (int i = 0; i < x.n; i++) { int q = map[(*at)++]; Sig *s = dir == IO_OUT ? &cc->out[q] : &cc->pc[q]; Op o = x.o[i], w = o; for (int k = 0; k < m; k++) { w.sw[k + s->start] = o.sw[k]; w.im[k + s->start] = o.im[k]; } Op d = opn(s->spec >= 0 ? F_SPEC : F_OUT, s->spec >= 0 ? s->spec : q); d.vrelc = dir; s->used |= (u8)(((1 << m) - 1) << s->start); put(d, ((1 << m) - 1) << s->start, MOV, &w, 1); }
        return;
    }
    int n = t->k == K_ARR ? t->count : t->nf; for (int i = 0; i < n; i++) out_put(t->k == K_ARR ? t->el : t->f[i].t, map, at, v, slot, dir);
}
static void entry_return(const Val *v) {
    int dir = en.pcf ? IO_PCOUT : IO_OUT;
    if (en.rmap && v->t->k != K_VOID) { int at = 0, sl = 0; out_put(en.f->ret, en.rmap, &at, v, &sl, dir); }
    for (int i = 0; i < en.f->n; i++) if (en.pmap[i] && en.f->p[i]->out) { Var *p = en.f->p[i]; Val x = load((Ref){ .k = R_SLOT, .t = p->t, .slot = p->slot, .rel = -1, .col = p->col }); int at = 0, sl = 0; x = turn(x, false); out_put(p->t, en.omap[i] ? en.omap[i] : en.pmap[i], &at, &x, &sl, dir); }
    emit(RET, 0, 0);
}
static int stream_of(Var *v) { while (v->alias) v = root_var(v->alias); for (int i = 0; i < en.ns; i++) if (en.stream[i] == v) return i; err(cc->where, 3000, "invalid stream object"); }
static void emit_vertex(Var *sv, Val v) { int k = stream_of(sv), at = 0, sl = 0; out_put(v.t, en.smap[k], &at, &v, &sl, IO_OUT); Ins *i = emit(cc->major >= 5 ? EMIT_STREAM : EMIT, 0, cc->major >= 5); if (i->ns) i->s[0] = opn(F_STREAM, k); }
static void cut_strip(Var *sv) { int k = stream_of(sv); Ins *i = emit(cc->major >= 5 ? CUT_STREAM : CUT, 0, cc->major >= 5); if (i->ns) i->s[0] = opn(F_STREAM, k); }
static void statics(void) { for (int i = 0; i < cc->ng; i++) { Var *v = cc->glob[i]; if (!v->is_static || has_obj(v->t)) continue; var_slots(v, false); Val x; if (v->init) x = gen(v->init); else { x = vnew(v->t, slots_of(v->t)); for (int k = 0; k < x.n; k++) x.o[k] = immu(0); } store((Ref){ .k = R_SLOT, .t = v->t, .slot = v->slot, .rel = -1 }, x); } }
#define PCDIR(p) (cc->kind == SH_DS && !((p)->sem && ((p)->sem[0] | 32) == 's' && (ieq((p)->sem, "SV_DomainLocation", 18) || ieq((p)->sem, "SV_PrimitiveID", 15))) ? IO_PCIN : IO_IN)
static __thread int *hs_map;
static void patch_in(Var *p, Type *el, const int *map, int count, int dir) { // InputPatch, OutputPatch: chép mọi đỉnh ra ô, phần không dùng tự mất
    int per = slots_of(el); Type *t = tarr(el, count); Val v = vnew(t, per * count); for (int k = 0; k < count; k++) { int at = 0; Val x = in_val(el, map, &at, k, true, dir); memcpy(v.o + k * per, x.o, sizeof(Op) * (size_t)per); }
    p->slot = slots_new(per * count, 4, true); store((Ref){ .k = R_SLOT, .t = t, .slot = p->slot, .rel = -1 }, v);
}
static void gen_entry(Func *f, bool pcf) {
    memset(&en, 0, sizeof en); en.f = f; en.pcf = pcf; bool hs = cc->kind == SH_HS, ds = cc->kind == SH_DS; cc->inl = NULL; cc->frame = NULL; cc->where = f->at; bool ps = cc->kind == SH_PS; if (f->n > 60) err(f->at, 4502, "too many parameters");
    if (f->ret->k != K_VOID) { en.rmap = al(4 * 1024); int n = 0, k = 0; io_walk(f->ret, f->sem, &k, 0, pcf ? IO_PCOUT : IO_OUT, 0, en.rmap, &n); if (hs && !pcf) hs_map = en.rmap; }
    for (int i = 0; i < f->n; i++) {
        Var *p = f->p[i]; cc->where = p->at; p->alias = NULL; int n = 0, k = 0;
        if (p->t->k == K_OBJ) { if (p->t->ob >= O_POINTS && p->t->ob <= O_TRIS && cc->kind == SH_GS) { if (en.ns >= 4) err(p->at, 4502, "too many streams"); en.stream[en.ns] = p; en.smap[en.ns] = al(4 * 1024); io_walk(p->t->el, NULL, &k, 0, IO_OUT, en.ns, en.smap[en.ns], &n); cc->gs_top = p->t->ob == O_POINTS ? 1 : p->t->ob == O_LINES ? 3 : 5; en.ns++; continue; } if ((hs || ds) && (p->t->ob == O_INPATCH || p->t->ob == O_OUTPATCH)) { en.pmap[i] = al(4 * 1024); if (hs && p->t->ob == O_OUTPATCH) { en.pmap[i] = hs_map; continue; } cc->icps = (u32)p->t->count; if (pcf && cc->nin) { static __thread int *im; (void)im; } io_walk(p->t->el, NULL, &k, 0, IO_IN, 0, en.pmap[i], &n); continue; } err(p->at, 3502, "'%s': this object cannot be an entry point parameter", p->name); }
        en.pmap[i] = al(4 * 1024); if (p->is_static) { en.pmap[i] = NULL; if (p->counter) continue; if (!p->cb) cb_add(globals_cb(), p, -1); continue; } // uniform ở hàm chính
        Type *t = p->t; if (cc->kind == SH_GS && t->k == K_ARR && p->prim) { cc->gs_prim = (u32)p->prim; cc->icps = (u32)t->count; t = t->el; } else if (cc->kind == SH_GS && t->k == K_ARR) { cc->gs_prim = t->count == 1 ? 1 : t->count == 2 ? 2 : t->count == 3 ? 3 : t->count == 4 ? 6 : 7; cc->icps = (u32)t->count; t = t->el; }
        if (p->in && p->out) { io_walk(t, p->sem, &k, p->interp, PCDIR(p), 0, en.pmap[i], &n); en.omap[i] = al(4 * 1024); n = k = 0; io_walk(t, p->sem, &k, p->interp, pcf ? IO_PCOUT : IO_OUT, 0, en.omap[i], &n); continue; }
        io_walk(t, p->sem, &k, p->interp, p->out ? (pcf ? IO_PCOUT : IO_OUT) : PCDIR(p), 0, en.pmap[i], &n);
    }
    if (ps && !pcf && cc->major >= 5) for (int i = 0; i < cc->nout; i++) if (cc->out[i].spec == 38 || cc->out[i].spec == 39) for (int k = 0; k < cc->nin; k++) if (cc->in[k].sys == 1 && cc->in[k].interp != 5 && cc->in[k].interp != 7) err(f->at, 4571, "conservative depth needs SV_Position declared linear noperspective centroid or sample");
    if (hs || ds) sig_pack(cc->pc, cc->npc, 1);
    if (!pcf) sig_pack(cc->in, cc->nin, cc->kind == SH_VS || cc->major < 4 ? 0 : 1), sig_pack(cc->out, cc->nout, ps ? 2 : cc->major < 4 ? 0 : 1);
    statics();
    for (int i = 0; i < f->n; i++) if (f->p[i]->counter) { Var *p = f->p[i]; Val v = gen(p->init); var_slots(p, v.col); store((Ref){ .k = R_SLOT, .t = p->t, .slot = p->slot, .rel = -1, .col = p->col }, v); } // tham số uniform đã cho giá trị (compile vs_3_0 VS(1, true))
    for (int i = 0; i < f->n; i++) {
        Var *p = f->p[i]; if (!en.pmap[i]) continue; cc->where = p->at; if (p->t->k == K_OBJ) { patch_in(p, p->t->el, en.pmap[i], p->t->count, hs && p->t->ob == O_OUTPATCH ? IO_OUT : IO_IN); continue; }
        if (p->out && !p->in) { var_slots(p, false); continue; }
        Val v; if (cc->kind == SH_GS && p->t->k == K_ARR) { int per = slots_of(p->t->el), at; v = vnew(p->t, slots_of(p->t)); for (int k = 0; k < p->t->count; k++) { at = 0; Val x = in_val(p->t->el, en.pmap[i], &at, k, true, IO_IN); memcpy(v.o + k * per, x.o, sizeof(Op) * (size_t)per); } } else { int at = 0; v = in_val(p->t, en.pmap[i], &at, -1, false, PCDIR(p)); }
        var_slots(p, v.col); store((Ref){ .k = R_SLOT, .t = p->t, .slot = p->slot, .rel = -1, .col = p->col }, v);
    }
    if (cc->major < 4) { // SM3 không có ret giữa chừng: chạy thân hàm như một hàm được gọi rồi mới ghi ngõ ra
        Inl in = { .f = f, .ret = -1, .flag = -1 }; Frame fr; int at = 0, log0 = 0; in.wrap = !tail_ok(f->body);
        if (in.wrap) { if (loop_ret(f->body)) { in.flag = slots_new(1, 1, true); u8 z = 0; slot_put(in.flag, -1, 0, &z, 1, immu(0)); } at = cc->ni; log0 = cc->nl; emit(LOOP, 0, 0); block_in(); frame_push(&fr, 3, NULL); in.base = &fr; }
        cc->inl = &in; gen_list(f->body); cc->inl = NULL; if (in.wrap) { block_out(); if (fr.dyn_break) { emit(BREAK, 0, 0); emit(ENDLOOP, 0, 0); forget_since(log0); } else kill_ins(at); }
        cc->frame = NULL; Val v = { .t = &t_void }; if (f->ret->k != K_VOID) { if (in.ret < 0) err(f->at, 3507, "'%s': Not all control paths return a value", f->name); v = load((Ref){ .k = R_SLOT, .t = f->ret, .slot = in.ret, .rel = -1, .col = in.nret }); } entry_return(&v); return;
    }
    int c = gen_list(f->body); if (!c) { Val z = { .t = &t_void }; if (f->ret->k != K_VOID) err(f->at, 3507, "'%s': Not all control paths return a value", f->name); entry_return(&z); }
}

// ======== dọn lệnh ========
static __thread Var *res_tab[256];
static Var **res_list(void) { return res_tab; }
static bool lanewise(int op) { return (op <= AND) || op == DIV || (op >= EQ && op <= GE) || op == IADD || (op >= IEQ && op <= ITOF) || op == LOG || (op >= LT && op <= MAX) || (op >= MOV && op <= NE) || op == NOT || op == OR || (op >= ROUND_NE && op <= RSQ) || op == SQRT || (op >= SINCOS && op <= UGE) || (op >= UMAX && op <= XOR) || (op >= DERIV_RTX && op <= DERIV_RTY) || (op >= DERIV_XC && op <= DERIV_YF) || (op >= RCP && op <= F16TOF32) || (op >= COUNTBITS && op <= BFREV) || op == EVAL_CENTROID; }
static bool float_src(int op, int k) { return op == ADD || op == DIV || (op >= DP2 && op <= DP2 + 2) || (op >= EQ && op <= GE) || (op >= LOG && op <= MAX && op != LOOP) || op == MOV || (op == MOVC && k) || op == MUL || op == NE || (op >= ROUND_NE && op <= RSQ) || op == SQRT || op == SINCOS || (op >= DERIV_RTX && op <= DERIV_RTY) || (op >= DERIV_XC && op <= DERIV_YF) || op == RCP || op == F32TOF16; }
static bool scalar_src(int op, int k) {
    switch (op) { case IF_: case BREAKC: case DISCARD: case SWITCH: case CASE: case LD_RAW: case RESINFO: case STORE_RAW: return k == 0; case SAMPLE_L: case SAMPLE_B: case SAMPLE_C: case SAMPLE_C_LZ: case GATHER4_C: return k == 3; case GATHER4_PO_C: return k == 4; case LD_MS: return k == 2;
        case FB_SAMPLE_L: case FB_SAMPLE_C_LZ: case FB_GATHER4 + 1: case FB_SAMPLE: return k == 3; case FB_SAMPLE_B: case FB_SAMPLE_C: return k >= 3; case FB_GATHER4 + 3: return k == 4; case FB_SAMPLE_D: return k == 5; case FB_LD_MS: return k == 2; case FB_LD_RAW: case FULLY_MAPPED: return k == 0; case FB_LD_STRUCT: return k < 2;
        case LD_STRUCTURED: case STORE_STRUCTURED: return k < 2; case SAMPLE_POS: case EVAL_SAMPLE_INDEX: return k == 1; default: return (op >= ATOMIC_AND && op <= 177 && k >= 1) || (op >= IMM_ATOMIC_IADD && op <= 189 && k >= 1); }
}
static int s3_need(const Ins *i, int k);
static int need_mask(const Ins *i, int k) { // các cột mà lệnh thật sự đọc ở nguồn k
    if (i->op==F_TO_D || i->op==I_TO_D || i->op==U_TO_D) return 1;
    if ((i->op>=D_ADD && i->op<=D_TO_F) || i->op==D_DIV || i->op==D_FMA || i->op==D_TO_I || i->op==D_TO_U) return 3;
    if (i->op >= 512) return s3_need(i, k);
    if (scalar_src(i->op, k)) return 1;
    if (lanewise(i->op)) return i->nd == 2 ? (i->d[0].f == F_TEMP ? i->d[0].mask : 0) | (i->d[1].f == F_TEMP ? i->d[1].mask : 0) : i->d[0].mask;
    if (i->op >= DP2 && i->op <= DP2 + 2) return (1 << (i->op - DP2 + 2)) - 1;
    if (i->op == STORE_RAW && k == 1) return i->d[0].mask;
    if (i->op == STORE_STRUCTURED && k == 2) return i->d[0].mask;
    return 15;
}
static bool anc(int a, int b) { while (b > a) b = cc->bpar[b]; return a == b; }
static bool is_dyn(int slot) { return cc->slot[cc->slot[slot].root].dyn; }
static bool s3_takes(const Ins *i, int k, const Op *r) { // nguồn này có nhận được toán hạng r không (texld, texkill đòi thanh ghi trần)
    if (i->op == 512 + 65 || r->f == F_SPEC || r->f == F_ICB) return false;
    if (i->op == 512 + 66 || i->op == 512 + 93 || i->op == 512 + 95) return k && i->op != 512 + 93 ? false : cc->major >= 3 && (r->f == F_TEMP || r->f == F_IN) && !r->neg && !r->abs && !i->s[k].neg && !i->s[k].abs;
    return true;
}
static bool lane3(int op) { return op == 513 || op == 514 || op == 515 || op == 516 || op == 517 || (op >= 522 && op <= 525) || op == 531 || op == 512 + 35 || op == 512 + 88 || op == 512 + 91 || op == 512 + 92; }
static bool repl(int op) { return (op >= DP2 && op <= DP2 + 2) || (op >= 518 && op <= 521) || op == 526 || op == 527 || op == 512 + 90; } // một số ra mọi cột
static bool flow_op(int op) { return op == IF_ || op == ELSE || op == ENDIF || op == LOOP || op == ENDLOOP || op == BREAK || op == BREAKC || op == CONTINUE || op == SWITCH || op == CASE || op == DEFAULT || op == ENDSWITCH || op == RET || op == EMIT || op == CUT || op == EMIT_STREAM || op == CUT_STREAM || op == SYNC || (op >= 512 + 38 && op <= 512 + 45); }
static int coalesced;
// Gộp mul + add thành mad, và cho lệnh ghi thẳng vào đích thay vì qua một thanh ghi trung gian rồi mov. Giá trị tính ra không đổi.
static void tighten(int lo, int hi) {
    int ns = cc->ns, *use = al(sizeof(int) * (size_t)ns), *cnt = al(sizeof(int) * (size_t)ns), *def = al(sizeof(int) * (size_t)ns); 
    for (int i = lo; i < hi; i++) { Ins *x = &cc->ins[i]; if (x->dead) continue; for (int k = 0; k < x->ns; k++) { Op *o = &x->s[k]; if (o->f == F_TEMP) use[o->i]++; if (o->rel >= 0) use[o->rel] += 2; if (o->vrel >= 0) use[o->vrel] += 2; } for (int d = 0; d < x->nd; d++) { if (x->d[d].f == F_TEMP) { cnt[x->d[d].i]++; def[x->d[d].i] = i; } if (x->d[d].rel >= 0) use[x->d[d].rel] += 2; } }
    #define ONE(o) ((o)->f == F_TEMP && (o)->rel < 0 && !is_dyn((o)->i) && use[(o)->i] == 1 && cnt[(o)->i] == 1)
    for (int i = lo; i < hi; i++) {
        Ins *x = &cc->ins[i]; if (x->dead || x->nd != 1) continue; int M = x->op >= 512 ? 517 : MUL, m = x->d[0].mask;
        if (x->op == ADD || x->op == 514) for (int k = 0; k < 2; k++) {
            Op *t = &x->s[k]; if (!ONE(t) || t->abs) continue; Ins *w = &cc->ins[def[t->i]]; if (w->op != M || w->sat || w->blk != x->blk || def[t->i] >= i) continue;
            bool ok = true; int nm = 0; for (int q = 0; q < 4; q++) if (m >> q & 1) nm |= 1 << t->sw[q]; for (int c = 0; c < 2 && ok; c++) { Op *o = &w->s[c]; if (o->f == F_TEMP && (o->rel >= 0 || is_dyn(o->i) || (cc->slot[o->i].var && i - def[t->i] > 1))) ok = false; if (o->rel >= 0) ok = false; } // nguồn của mul không được đổi giữa chừng
            if (ok && nm != w->d[0].mask) { if (nm & ~w->d[0].mask) ok = false; }
            if (!ok) continue;
            Op a = w->s[0], b = w->s[1], c = x->s[1 - k]; for (int q = 0; q < 4; q++) { int z = m >> q & 1 ? t->sw[q] : t->sw[__builtin_ctz((u32)m)]; a.sw[q] = w->s[0].sw[z]; a.im[q] = w->s[0].im[z]; b.sw[q] = w->s[1].sw[z]; b.im[q] = w->s[1].im[z]; }
            if (t->neg) a = fneg(a);
            for (int c2 = 0; c2 < 2; c2++) if (w->s[c2].f == F_TEMP) { cnt[w->s[c2].i] += 0; } 
            w->dead = true; x->op = x->op >= 512 ? 516 : MAD; x->ns = 3; x->s[0] = a; x->s[1] = b; x->s[2] = c; coalesced++; break;
        }
        if ((x->op == MOV || x->op == 513) && ONE(&x->s[0]) && !x->s[0].neg && !x->s[0].abs && x->d[0].rel < 0 && (x->d[0].f == F_TEMP || x->d[0].f == F_OUT) && !(x->d[0].f == F_TEMP && is_dyn(x->d[0].i))) {
            Op t = x->s[0], d = x->d[0]; int at = def[t.i]; if (at >= i || at < lo || i - at > 200) continue; Ins *w = &cc->ins[at]; if (w->dead || w->blk != x->blk || w->nd != 1) continue;
            bool lane = (w->op < 512 && lanewise(w->op) && w->op != SINCOS) || lane3(w->op), rp = repl(w->op), id = true; for (int q = 0; q < 4; q++) if (m >> q & 1 && t.sw[q] != q) id = false;
            bool other = w->op >= 512 ? w->op == 512 + 66 || w->op == 512 + 93 || w->op == 512 + 95 : w->op == SAMPLE || w->op == SAMPLE_L || w->op == SAMPLE_B || w->op == SAMPLE_D || w->op == LD || w->op == LD_RAW || w->op == LD_STRUCTURED;
            if (!lane && !rp && !(other && id)) continue;
            if (d.f == F_OUT && (cc->major < 4 || x->op == 513)) { if (w->op >= 512 && (other || (cc->kind == SH_PS && m != 15))) continue; }
            if (x->sat && (w->op >= 512 ? other : !(w->op == ADD || w->op == MUL || w->op == MAD || w->op == DIV || rp || w->op == MIN || w->op == MAX || w->op == EXP || w->op == SQRT || w->op == RSQ))) continue;
            int have = 0; for (int q = 0; q < 4; q++) if (m >> q & 1) have |= 1 << t.sw[q]; if (have & ~w->d[0].mask) continue; if (other && have != w->d[0].mask && cc->major < 3) continue;
            bool ok = true; for (int j = at + 1; j < i && ok; j++) { Ins *y = &cc->ins[j]; if (y->dead) continue; if (flow_op(y->op) || y->blk != x->blk) { ok = false; break; } for (int k = 0; k < y->ns + y->nd; k++) { Op *o = k < y->ns ? &y->s[k] : &y->d[k - y->ns]; if (o->f == d.f && o->i == d.i && (d.f != F_OUT || o->vrelc == d.vrelc)) { if (k >= y->ns && !(o->mask & m)) continue; if (k < y->ns) { int nm = need_mask(y, k), rd = 0; for (int q = 0; q < 4; q++) if (nm >> q & 1) rd |= 1 << o->sw[q]; if (!(rd & m)) continue; } ok = false; } if (o->rel >= 0 && d.f == F_TEMP && o->rel == d.i) ok = false; } }
            if (!ok) continue;
            if (lane) { Ins o = *w; for (int k = 0; k < w->ns; k++) { if (scalar_src(w->op, k)) continue; for (int q = 0; q < 4; q++) { int z = m >> q & 1 ? t.sw[q] : t.sw[__builtin_ctz((u32)m)]; w->s[k].sw[q] = o.s[k].sw[z]; w->s[k].im[q] = o.s[k].im[z]; } } }
            w->d[0] = d; w->sat |= x->sat; x->dead = true; if (d.f == F_TEMP) { def[d.i] = at; } use[t.i] = 0; coalesced++;
        }
    }
}
static void optimize(int lo, int hi) {
    int ns = cc->ns; int *def = al(sizeof(int) * (size_t)ns * 4), *cnt = al(sizeof(int) * (size_t)ns * 4); // def: chỗ ghi duy nhất của từng thành phần
    for (int i = lo; i < hi; i++) { Ins *x = &cc->ins[i]; if (x->dead) continue; for (int d = 0; d < x->nd; d++) if (x->d[d].f == F_TEMP) for (int c = 0; c < 4; c++) if (x->d[d].mask >> c & 1) { cnt[x->d[d].i * 4 + c]++; def[x->d[d].i * 4 + c] = i; } }
    for (int round = 0; round < 3; round++) for (int i = lo; i < hi; i++) {
        Ins *x = &cc->ins[i]; if (x->dead) continue;
        for (int k = 0; k < x->ns; k++) for (int hop = 0; hop < 8; hop++) {
            Op *s = &x->s[k]; if (s->f != F_TEMP || s->rel >= 0 || is_dyn(s->i)) break;
            int m = need_mask(x, k); if (!m) break;
            Op r = { 0 }; bool ok = true, first = true;
            for (int q = 0; q < 4 && ok; q++) {
                if (!(m >> q & 1)) continue;
                int c = s->i * 4 + s->sw[q]; if (cnt[c] != 1 || def[c] >= i) { ok = false; break; }
                Ins *w = &cc->ins[def[c]]; if ((w->op != MOV && w->op != 513) || w->sat || !anc(w->blk, x->blk)) { ok = false; break; }
                Op t = w->s[0]; int tc = t.sw[s->sw[q]]; u32 im = t.im[s->sw[q]];
                if (t.f == F_CB || t.f == F_ICB) { if (t.rel >= 0) ok = false; } else if (t.f == F_TEMP) { if (t.rel >= 0 || is_dyn(t.i) || cnt[t.i * 4 + tc] != 1 || def[t.i * 4 + tc] >= def[c]) ok = false; } else if (t.f != F_IMM && t.f != F_IN && t.f != F_SPEC) ok = false;
                if (first) { r = t; first = false; } else if (!same_reg(&r, &t)) ok = false;
                if (ok) { r.sw[q] = (u8)tc; r.im[q] = im; }
            }
            if (!ok || (x->op >= 512 && !s3_takes(x, k, &r))) break;
            for (int q = 0; q < 4; q++) if (!(m >> q & 1)) { int f = __builtin_ctz((u32)m); r.sw[q] = r.sw[f]; r.im[q] = r.im[f]; }
            if ((s->neg || s->abs) && r.f == F_IMM) { if (s->abs) for (int q = 0; q < 4; q++) r.im[q] &= 0x7fffffff; if (s->neg) for (int q = 0; q < 4; q++) r.im[q] ^= 0x80000000u; r.neg = r.abs = false; }
            else { if ((r.neg || r.abs) && x->op < 512 && !float_src(x->op, k)) break; if (s->abs) { r.abs = true; r.neg = s->neg; } else r.neg ^= s->neg; }
            *s = r;
        }
    }
    u8 *used = al((size_t)ns); 
    for (int round = 0; round < 64; round++) { // bỏ lệnh không ai dùng kết quả
        bool change = false; if (!round && !(cc->flags & 4) && (!vg_opt || opt_on(OPT_GPU_SPV))) { int c0 = coalesced; tighten(lo, hi); tighten(lo, hi); if (vg_opt && coalesced != c0) opt_count(OPT_GPU_SPV, (u64)(coalesced - c0)); } memset(used, 0, (size_t)ns);
        #define USE(o, m) do { if ((o)->f == F_TEMP) { for (int q_ = 0; q_ < 4; q_++) if ((m) >> q_ & 1) used[(o)->i] |= (u8)(1 << (o)->sw[q_]); if (is_dyn((o)->i)) used[cc->slot[(o)->i].root] = 15; } if ((o)->rel >= 0) used[(o)->rel] |= (u8)(1 << (o)->relc); if ((o)->vrel >= 0) used[(o)->vrel] |= (u8)(1 << (o)->vrelc); } while (0)
        for (int i = hi; i-- > lo; ) {
            Ins *x = &cc->ins[i]; if (x->dead) continue;
            for (int k = 0; k < x->ns; k++) USE(&x->s[k], need_mask(x, k));
            for (int d = 0; d < x->nd; d++) if (x->d[d].rel >= 0) used[x->d[d].rel] |= (u8)(1 << x->d[d].relc);
        }
        for (int i = lo; i < hi; i++) {
            Ins *x = &cc->ins[i]; if (x->dead || !x->nd || (x->op >= IMM_ATOMIC_ALLOC && x->op <= 189)) continue; bool live = false, all_t = true;
            for (int d = 0; d < x->nd; d++) { Op *o = &x->d[d]; if (o->f == F_NULL) continue; if (o->f != F_TEMP) { live = true; all_t = false; continue; } int u = is_dyn(o->i) ? (used[cc->slot[o->i].root] ? 15 : 0) : used[o->i]; int m = o->mask & u; if (m != o->mask) { change = true; if (m) o->mask = (u8)m; else if (x->nd == 2) *o = opn(F_NULL, 0); } if (m) live = true; }
            if (!live && all_t) { x->dead = true; change = true; }
        }
        if (!change) break;
    }
    // if rỗng, vòng rỗng do dọn: bỏ cặp IF/ENDIF không còn gì ở giữa
    for (int round = 0; round < 8; round++) { int last = -1; bool ch = false; for (int i = lo; i < hi; i++) { Ins *x = &cc->ins[i]; if (x->dead) continue; if (last >= 0) { Ins *p = &cc->ins[last]; if (p->op == IF_ && x->op == ENDIF) { p->dead = x->dead = true; ch = true; last = -1; continue; } if (p->op == ELSE && x->op == ENDIF) { p->dead = true; ch = true; } } last = i; } if (!ch) break; }
}
typedef struct { int first, last; bool carried; } Live;
static int alloc_regs(int lo, int hi, int *reg, int *xid, int *nx) { // ô -> r#; mảng chỉ số động -> x#
    int ns = cc->ns; Live *l = al(sizeof(Live) * (size_t)ns); int *wb = al(sizeof(int) * (size_t)ns * 4); for (int i = 0; i < ns; i++) l[i].first = -1, reg[i] = -1; for (int i = 0; i < ns * 4; i++) wb[i] = -1;
    int (*loop)[2] = NULL, nl = 0, cl = 0, st[256], sp = 0; *nx = 0;
    #define TOUCH(s) do { if (l[s].first < 0) l[s].first = i; l[s].last = i; } while (0)
    #define READ(s, c) do { TOUCH(s); if (wb[(s) * 4 + (c)] < 0 || !anc(wb[(s) * 4 + (c)], x->blk)) l[s].carried = true; } while (0)
    for (int i = lo; i < hi; i++) {
        Ins *x = &cc->ins[i]; if (x->dead) continue;
        if ((x->op == LOOP || x->op == 512 + 38) && sp < 255) { loop = grow(loop, nl, &cl, sizeof *loop); loop[nl][0] = i; loop[nl][1] = hi; st[sp++] = nl++; } else if ((x->op == ENDLOOP || x->op == 512 + 39) && sp) loop[st[--sp]][1] = i;
        for (int k = 0; k < x->ns; k++) { Op *o = &x->s[k]; if (o->f == F_TEMP) { if (is_dyn(o->i)) { int r = cc->slot[o->i].root; if (xid[r] < 0) xid[r] = (*nx)++; } else { int m = need_mask(x, k); for (int q = 0; q < 4; q++) if (m >> q & 1) READ(o->i, o->sw[q]); } } if (o->rel >= 0) READ(o->rel, o->relc); if (o->vrel >= 0) READ(o->vrel, o->vrelc); }
        for (int k = 0; k < x->nd; k++) { Op *o = &x->d[k]; if (o->rel >= 0) READ(o->rel, o->relc); if (o->f != F_TEMP) continue; if (is_dyn(o->i)) { int r = cc->slot[o->i].root; if (xid[r] < 0) xid[r] = (*nx)++; continue; } TOUCH(o->i); for (int c = 0; c < 4; c++) if (o->mask >> c & 1) { int *w = &wb[o->i * 4 + c]; if (*w < 0 || !anc(*w, x->blk)) *w = x->blk; } }
    }
    int *order = al(sizeof(int) * (size_t)(ns + 1)), n = 0; int *head = al(sizeof(int) * (size_t)(hi - lo + 1)), *next = al(sizeof(int) * (size_t)(ns + 1)); for (int i = 0; i <= hi - lo; i++) head[i] = -1;
    for (int s = 0; s < ns; s++) {
        if (l[s].first < 0) continue;
        for (int q = nl; q-- > 0; ) { int a = loop[q][0], b = loop[q][1]; if (l[s].first > b || l[s].last < a) continue; bool in = l[s].first >= a && l[s].last <= b; if (in && !l[s].carried) continue; if (l[s].first > a) l[s].first = a; if (l[s].last < b) l[s].last = b; }
        int f = l[s].first - lo; next[s] = head[f]; head[f] = s;
    }
    for (int i = 0; i < hi - lo; i++) for (int s = head[i]; s >= 0; s = next[s]) order[n++] = s;
    int *end = al(sizeof(int) * (size_t)(n + 1)), top = 0, hint = 0;
    for (int i = 0; i < n; i++) { int s = order[i], r; (void)hint; for (r = 0; r < top; r++) if (end[r] <= l[s].first) break; if (r == top) top++; end[r] = l[s].last > l[s].first ? l[s].last : l[s].first + 1; reg[s] = r; }
    return top;
}

// ======== token ========
typedef struct { u32 *w; int n, cap; int count; int stat[40]; } Tb;
static void w32(Tb *t, u32 v) { t->w = grow(t->w, t->n, &t->cap, 4); t->w[t->n++] = v; }
typedef struct { int *reg, *xid; } Ra;
static Var *res_of(const Op *o) { return res_tab[o->i]; }
static void put_rel(Tb *t, const Ra *ra, int slot, int comp) { w32(t, 0x0010000a | (u32)comp << 4); w32(t, (u32)(ra->reg[slot] < 0 ? 0 : ra->reg[slot])); }
static void put_op(Tb *t, const Ra *ra, const Op *o, int dst, bool scalar, int need) { // dst: 1 đích, 2 đích của phép nguyên tử (không có thành phần)
    if (o->f == F_IMM) { if (scalar) { w32(t, 0x00004001); w32(t, o->im[0]); } else { int f = need ? __builtin_ctz((u32)need) : 0; w32(t, 0x00004002); for (int k = 0; k < 4; k++) w32(t, o->im[need >> k & 1 ? k : f]); } return; }
    if (o->f == F_NULL) { w32(t, 0x0000d000); return; }
    u32 type = 0, a = 0, b = 0; int dim = 1; bool rel0 = false, rel1 = false, zero = false, one = false;
    switch (o->f) {
    case F_TEMP: { int r = cc->slot[o->i].root; if (is_dyn(o->i)) { type = 3; dim = 2; a = (u32)ra->xid[r]; b = (u32)(o->i - r); rel1 = o->rel >= 0; } else { type = 0; a = (u32)(ra->reg[o->i] < 0 ? 0 : ra->reg[o->i]); } break; }
    case F_CB: type = 8; dim = 2; a = (u32)cc->cbs[o->i]->reg; b = (u32)o->j; rel1 = o->rel >= 0; break;
    case F_ICB: type = 9; a = (u32)o->j; rel0 = o->rel >= 0; break;
    case F_IN: { Sig *s = o->vrelc == IO_IN ? &cc->in[o->i] : o->vrelc == IO_OUT ? &cc->out[o->i] : &cc->pc[o->i]; type = o->vrelc == IO_PCOUT || o->vrelc == IO_PCIN ? 27 : cc->kind == SH_DS ? 25 : o->vrelc == IO_OUT ? 26 : cc->kind == SH_HS && cc->phase ? 25 : 1; if (o->j >= 0) { dim = 2; a = (u32)o->j; b = (u32)s->reg; } else a = (u32)s->reg; break; }
    case F_OUT: { Sig *s = o->vrelc == IO_OUT ? &cc->out[o->i] : &cc->pc[o->i]; type = 2; a = (u32)s->reg; break; }
    case F_SPEC: type = (u32)o->i; dim = 0; one = type == 12 || type == 15 || type == 11 || type == 35 || type == 36 || type == 37 || type == 22 || type == 38 || type == 39 || type == 23 || type == 41 || type == 42; break;
    case F_RES: type = 7; rel0 = o->rel >= 0; a = (u32)(res_of(o)->reg + o->j); break; case F_UAV: type = 30; rel0 = o->rel >= 0; a = (u32)(res_of(o)->reg + o->j); zero = dst == 2; break; case F_TGSM: type = 31; a = (u32)res_of(o)->reg; zero = dst == 2; break;
    case F_SAMP: type = 6; rel0 = o->rel >= 0; a = (u32)(res_of(o)->reg + o->j); zero = !o->one; scalar = o->one; break; case F_STREAM: type = 16; a = (u32)o->i; zero = true; break;
    default: break;
    }
    bool mod = (!dst && (o->neg || o->abs)) || o->nu; u32 v = type << 12 | (u32)dim << 20 | (rel0 ? 3u << 22 : 0) | (rel1 ? 3u << 25 : 0) | (mod ? 1u << 31 : 0);
    if (zero) {} else if (one) v |= 1; else if (dst) v |= 2 | (u32)o->mask << 4; else if (scalar) v |= 2 | 2 << 2 | (u32)o->sw[0] << 4; else { int f = need ? __builtin_ctz((u32)need) : 0; u32 s = 0; for (int k = 0; k < 4; k++) s |= (u32)o->sw[need >> k & 1 ? k : f] << (2 * k); v |= 2 | 1 << 2 | s << 4; }
    // SM5.1 đặt mã dải trước chỉ số thanh ghi, tách các space trùng số thanh ghi.
    bool range=sm51() && (type==8 || type==7 || type==6 || type==30);
    if (range) v=((v&0x3fffff)+(1u<<20)) | ((v&0x0fc00000)<<3) | (v&0x80000000);
    w32(t, v); if (mod) w32(t, 1 | (u32)((o->neg ? 1 : 0) | (o->abs ? 2 : 0)) << 6 | (o->nu ? 1u << 17 : 0));
    if (range) w32(t,type==8?cc->cbs[o->i]->range:res_of(o)->range);
    if (dim) { w32(t, a); if (rel0) put_rel(t, ra, o->rel, o->relc); } if (dim == 2) { w32(t, b); if (rel1) put_rel(t, ra, o->rel, o->relc); }
}
static void count_stat(Tb *t, int op) {
    int *s = t->stat; s[0]++; if (op == MOV) s[19]++; else if (op == MOVC) s[20]++; else if (op == FTOI || op == FTOU || op == ITOF || op == UTOF) s[21]++;
    if (op == IF_ || op == LOOP || op == SWITCH || op == BREAKC) s[8]++; if (op == SAMPLE || op == SAMPLE_L || op == GATHER4) s[14]++; if (op == LD || op == LD_MS || op == LD_STRUCTURED || op == LD_RAW || op == LD_UAV_TYPED) s[15]++; if (op == SAMPLE_C || op == SAMPLE_C_LZ || op == GATHER4_C) s[16]++; if (op == SAMPLE_B) s[17]++; if (op == SAMPLE_D) s[18]++;
    if (op == EMIT || op == EMIT_STREAM) s[13]++; if (op == CUT || op == CUT_STREAM) s[12]++; if (op == SYNC) s[34]++; if (op >= ATOMIC_AND && op <= 189) s[35]++; if (op == STORE_UAV_TYPED || op == STORE_RAW || op == STORE_STRUCTURED) s[36]++;
    if ((op >= ADD && op <= ADD) || op == DIV || (op >= DP2 && op <= DP2 + 2) || (op >= EQ && op <= FRC) || op == LT || op == MAD || op == MIN || op == MAX || op == MUL || op == NE || (op >= ROUND_NE && op <= RSQ) || op == SQRT || op == SINCOS) s[4]++; else if ((op >= IADD && op <= INEG) && op != IF_) s[5]++; else if ((op >= UDIV && op <= USHR) || op == AND || op == OR || op == XOR || op == NOT || op == ISHL || op == ISHR) s[6]++;
}
static void encode(Tb *t, int lo, int hi, const Ra *ra) {
    for (int i = lo; i < hi; i++) {
        Ins *x = &cc->ins[i]; if (x->dead) continue; count_stat(t, x->op);
        int at = t->n; w32(t, (u32)x->op | x->ctl | (x->sat ? SAT_BIT : 0) | (x->off ? 1u << 31 : 0)); if (x->off) w32(t, 1 | (u32)(x->of[0] & 15) << 9 | (u32)(x->of[1] & 15) << 13 | (u32)(x->of[2] & 15) << 17);
        bool at_ = x->op >= ATOMIC_AND && x->op <= 189; for (int d = 0; d < x->nd; d++) { Op o = x->d[d]; put_op(t, ra, &o, at_ && o.f != F_TEMP && o.f != F_NULL ? 2 : 1, false, 15); }
        for (int k = 0; k < x->ns; k++) { bool sc = scalar_src(x->op, k); if ((x->op >= ATOMIC_AND && x->op <= 177 && k == 0) || (x->op >= IMM_ATOMIC_IADD && x->op <= 189 && k == 0)) { const Op *u = x->op < 178 ? &x->d[0] : &x->d[1]; Type *ty = res_of(u)->t; while (ty->k == K_ARR) ty = ty->el; if (u->f == F_UAV && ty->ob == O_BYTE) sc = true; } put_op(t, ra, &x->s[k], 0, sc, x->s[k].f == F_RES || x->s[k].f == F_UAV || x->s[k].f == F_TGSM ? 15 : need_mask(x, k)); }
        if (t->n - at > 127) err(x->at, 3000, "instruction too long"); t->w[at] |= (u32)(t->n - at) << 24;
    }
}
#define DCL(op_, ...) do { u32 v_[] = { __VA_ARGS__ }; w32(t, (u32)(op_) | (u32)(1 + sizeof v_ / 4) << 24); for (size_t q_ = 0; q_ < sizeof v_ / 4; q_++) w32(t, v_[q_]); t->stat[3]++; } while (0)
static int ret_code(const Type *o) { int b = o->el ? o->el->base : B_FLOAT; return o->ret ? o->ret : b == B_INT ? 3 : b == B_UINT ? 4 : 5; }
static const u8 sm_dim[] = { [O_1D] = 2, [O_2D] = 3, [O_2DMS] = 4, [O_3D] = 5, [O_CUBE] = 6, [O_1DA] = 7, [O_2DA] = 8, [O_2DMSA] = 9, [O_CUBEA] = 10, [O_BUFFER] = 1 };
static Type *obj_of(const Var *v) { Type *t = v->t; while (t->k == K_ARR) t = t->el; return t; }
static int res_class(const Var *v) { Type *t = obj_of(v); return v->shared ? 3 : t->ob == O_SAMPLER || t->ob == O_SAMPCMP || t->ob == O_LEGACY ? 2 : t->rw ? 1 : 0; } // 0 t, 1 u, 2 s, 3 g
static void bind_slots(void) { // tài nguyên không ghi register(): lấy chỗ trống nhỏ nhất, theo thứ tự khai báo
    u8 busy[4][16384 / 8] = { 0 }; Var *list[512]; int n = 0;
    #define BUSY(c, r) (busy[c][(r) >> 3] >> ((r) & 7) & 1)
    #define TAKE(c, r) (busy[c][(r) >> 3] |= (u8)(1 << ((r) & 7)))
    for (int i = 0; i < cc->ng && n < 500; i++) { Var *v = cc->glob[i]; if (v->used && (v->shared || has_obj(v->t))) list[n++] = v; /* biến số nằm trong vùng hằng, không chiếm chỗ tài nguyên */ if (v->pair && v->pair->used) list[n++] = v->pair; }
    u32 next[4]={0};
    static const int lim[4] = { 128, 64, 16, 4096 };
    for (int pass = 0; pass < 2; pass++) for (int i = 0; i < n; i++) {
        Var *v = list[i]; int c = res_class(v), k = c == 3 ? 1 : v->count; if ((v->reg >= 0) == !!pass) continue;
        v->range=next[c]++;
        if (k > lim[c]) err(v->at, 4500, "'%s' needs too many registers", v->name);
        if (v->reg < 0) { int r = 0; for (;; r++) { bool ok = true; for (int q = 0; q < k && ok; q++) if (BUSY(c, r + q)) ok = false; if (ok) break; if (r > 8192) err(v->at, 4500, "out of registers"); } v->reg = r; }
        if (v->reg + k > lim[c]) err(v->at, 4509, "register index of '%s' is out of range", v->name);
        if (!pass && c < 3 && !cc->compat && cc->major >= 4 && !sm51() && obj_of(v)->ob != O_LEGACY) for (int q = 0; q < k; q++) if ((k == 1 || !v->hit || v->hit[q]) && BUSY(c, v->reg + q)) { bool clash = false; for (int j = 0; j < i; j++) { Var *w = list[j]; if (w->user && res_class(w) == c && obj_of(w)->ob != O_LEGACY && v->reg + q >= w->reg && v->reg + q < w->reg + w->count && (w->count == 1 || !w->hit || w->hit[v->reg + q - w->reg])) clash = true; } if (clash) err(v->at, 4500, "overlapping register semantics: '%s'", v->name); }
        for (int q = 0; q < k; q++) TAKE(c, v->reg + q);
    }
    u32 b = 0; for (int i = 0; i < cc->ncb; i++) if (cc->cbs[i]->used && cc->cbs[i]->reg >= 0) { if (cc->cbs[i]->reg > 13) err(cc->where, 4509, "constant buffer register out of range"); b |= 1u << cc->cbs[i]->reg; }
    for (int i = 0; i < cc->ncb; i++) if (cc->cbs[i]->used && cc->cbs[i]->reg < 0) { int r = 0; while (b >> r & 1) r++; if (r > 13) err(cc->where, 4509, "too many constant buffers"); cc->cbs[i]->reg = r; b |= 1u << r; }
}
static int cb_top[64]; static __thread int cb_max[64]; static __thread bool cb_dyn[64];
static __thread u8 *hs_track; // phần chữ ký ra mà hàm hằng patch đọc lại
static void mark_used(int lo, int hi) {
    (void)cb_top; for (int i = lo; i < hi; i++) {
        Ins *x = &cc->ins[i]; if (x->dead) continue;
        for (int k = 0; k < x->nd + x->ns; k++) {
            Op *o = k < x->nd ? &x->d[k] : &x->s[k - x->nd]; if (o->f == F_RES || o->f == F_SAMP || o->f == F_UAV || o->f == F_TGSM) { Var *v = res_tab[o->i]; v->used = true; if (o->rel >= 0) v->dynres = true; if (v->count > 1 && !v->shared) { if (!v->hit) v->hit = al((size_t)v->count); if (o->j < v->count) v->hit[o->j] = 1; } }
            if (o->f == F_IN && o->vrelc == IO_OUT && hs_track) { int m = need_mask(x, k - x->nd); for (int q = 0; q < 4; q++) if (m >> q & 1) hs_track[o->i] |= (u8)(1 << o->sw[q]); }
            if (o->f == F_IN) { Sig *s = o->vrelc == IO_IN ? &cc->in[o->i] : o->vrelc == IO_OUT ? &cc->out[o->i] : &cc->pc[o->i]; int m = need_mask(x, k - x->nd); if (o->vrelc != IO_OUT || !hs_track) for (int q = 0; q < 4; q++) if (m >> q & 1) s->used |= (u8)(1 << o->sw[q]); }
            if (o->f == F_SPEC && k >= x->nd) for (int q = 0; q < cc->nin; q++) if (cc->in[q].spec == o->i) { int m = need_mask(x, k - x->nd); for (int z = 0; z < 4; z++) if (m >> z & 1) cc->in[q].used |= (u8)(1 << o->sw[z]); }
            if (o->f == F_CB) { Cb *b = cc->cbs[o->i]; b->used = true; if (o->j + 1 > cb_max[o->i]) cb_max[o->i] = o->j + 1; if (o->rel >= 0) cb_dyn[o->i] = true; int m = need_mask(x, k - x->nd), a = 16, z = 0; for (int q = 0; q < 4; q++) if (m >> q & 1) { if (o->sw[q] * 4 < a) a = o->sw[q] * 4; if (o->sw[q] * 4 + 4 > z) z = o->sw[q] * 4 + 4; }
                for (int q = 0; q < b->n; q++) { Var *v = b->v[q]; int s = v->off, e = s + cb_size(v->t); if (o->rel >= 0 ? o->j * 16 + a < e && o->j * 16 + a >= (s & ~15) : o->j * 16 + a < e && o->j * 16 + z > s) v->used = true; } }
        }
    }
}
static void dcl_sig(Tb *t, Sig *s, int n, bool out, int verts, int file) {
    for (int i = 0; i < n; i++) {
        Sig *e = &s[i]; bool ps = cc->kind == SH_PS; if (!out && !e->used) continue;
        if (e->spec >= 0) { bool dup = false; for (int q = 0; q < i; q++) if (s[q].spec == e->spec && (out || s[q].used)) dup = true; if (dup) continue; bool one = e->spec != 32 && e->spec != 33 && e->spec != 34 && e->spec != 28; DCL(out ? 101 : 95, one ? 1u | (u32)e->spec << 12 : 2u | (u32)(out ? e->mask : e->used) << 4 | (u32)e->spec << 12); continue; }
        int sysv = e->sys; bool sgv = sysv >= 6 && sysv <= 10; u32 mask = out ? e->mask : e->used; u32 op = 2 | mask << 4 | (u32)file << 12 | (verts ? 2u : 1u) << 20; int code; u32 ctl = 0;
        if (sysv >= 64) sysv = 0;
        if (sysv >= 11) sysv = sysv == 11 ? 11 + e->idx : sysv == 12 ? 15 + e->idx : sysv == 13 ? 17 + e->idx : sysv == 14 ? 20 : sysv == 15 ? 21 : 22;
        if (out) code = !sysv ? 101 : sgv ? 102 : 103; else if (ps) { code = !sysv ? 98 : sgv ? 99 : 100; ctl = (u32)e->interp << 11; } else code = !sysv ? 95 : sgv ? 96 : 97;
        if (verts) { if (code == 95) DCL(code | ctl, op, (u32)verts, (u32)e->reg); else DCL(code | ctl, op, (u32)verts, (u32)e->reg, (u32)sysv); } else if (code == 95 || code == 101 || code == 98) DCL(code | ctl, op, (u32)e->reg); else DCL(code | ctl, op, (u32)e->reg, (u32)sysv);
    }
}
static __thread u32 dcl_last; // SM5.1: thanh ghi cuối của dải
static void dcl_binding(Tb *t,u32 op,u32 operand,u32 reg,u32 id,u32 space,bool extra,u32 value) {
    if (sm51()) {
        operand=(operand&0xfffff) | (3u<<20);
        if (extra) DCL(op,operand,id,reg,dcl_last,value,space);
        else DCL(op,operand,id,reg,dcl_last,space);
    } else if (extra) DCL(op,operand,reg,value);
    else DCL(op,operand,reg);
}
static void dcl_common(Tb *t) {
    u32 g = 1u << 11; if (cc->doubles) g |= 1u<<12; if (cc->early) g |= 1u << 13; if (cc->kind == SH_CS && cc->major == 4) g |= 1u << 14; w32(t, 106 | g | 1u << 24); t->stat[3]++;
    if (cc->nicb) { w32(t, 53 | 3u << 11); w32(t, (u32)cc->nicb * 4 + 2); for (int i = 0; i < cc->nicb * 4; i++) w32(t, cc->icb[i]); }
    for (int i = 0; i < cc->ncb; i++) if (cc->cbs[i]->used) { Cb *b = cc->cbs[i]; int z = cb_dyn[i] ? (b->size + 15) / 16 : cb_max[i]; if (z > 4096) z = 4096; dcl_last = (u32)b->reg; dcl_binding(t,89 | (cb_dyn[i] ? 1u << 11 : 0),0x00208e46,b->reg,b->range,b->space,true,z); }
    for (int c = 0; c < 4; c++) { static const u8 od[4] = { 2, 0, 1, 3 }; int want = od[c]; for (int i = 0; i < 256 && res_tab[i]; i++) {
        Var *v = res_tab[i]; if (!v->used || res_class(v) != want) continue; Type *o = obj_of(v);
        for (int q = 0; q < (want == 3 || sm51() ? 1 : v->count); q++) {
            if (v->hit && !sm51() && want != 3 && !v->hit[q]) continue;
            u32 r = (u32)(v->reg + q); dcl_last = r + (u32)(sm51() ? v->count - 1 : 0);
            if (want == 2) { dcl_binding(t,90 | (v->comparison || o->ob == O_SAMPCMP ? 1u << 11 : 0),0x00106000,r,v->range+q,v->space,false,0); continue; }
            if (want == 3) { bool a = v->t->k == K_ARR; DCL(160, 0x0011f000, r, (u32)comps(a ? v->t->el : v->t) * 4, a ? (u32)v->t->count : 1u); continue; }
            u32 opd = want ? 0x0011e000 : 0x00107000, co = v->coherent ? 1u << 16 : 0, rc = (u32)ret_code(o) * 0x1111u;
            if (o->ob == O_BYTE) dcl_binding(t,(want ? 157 : 161) | co, opd, r, v->range+q,v->space,false, 0); else if (o->ob == O_STRUCT || o->ob == O_APPEND || o->ob == O_CONSUME) dcl_binding(t,(want ? 158 : 162) | co | (v->counter ? 1u << 23 : 0), opd, r, v->range+q,v->space,true, (u32)comps(o->el) * 4); else dcl_binding(t,(want ? 156 : 88) | co | (u32)sm_dim[o->ob] << 11 | (want ? 0 : (u32)o->samples << 16), opd, r, v->range+q,v->space,true, rc);
        }
    } }
}
static int *g_xlen; 
static void dcl_temps(Tb *t, int nr, const Ra *ra, int nx) { (void)g_xlen; if (nr) DCL(104, (u32)nr); if (nr > t->stat[1]) t->stat[1] = nr; for (int x = 0; x < nx; x++) for (int s = 0; s < cc->ns; s++) if (ra->xid[s] == x) DCL(105, (u32)x, (u32)cc->slot[s].len, 4); t->stat[10] += nx; }

// ======== hộp DXBC ========
static u32 rol(u32 x, int n) { return x << n | x >> (32 - n); }
static void md5_block(u32 *h, const u8 *p) {
    static const u8 r[16] = { 7, 12, 17, 22, 5, 9, 14, 20, 4, 11, 16, 23, 6, 10, 15, 21 }; static u32 K[64]; static _Atomic bool ready; if (!ready) { for (int i = 0; i < 64; i++) K[i] = (u32)(i64)floor(fabs(sin(i + 1)) * 4294967296.0); ready = true; }
    u32 a = h[0], b = h[1], c = h[2], d = h[3], w[16]; memcpy(w, p, 64);
    for (int i = 0; i < 64; i++) { u32 f; int g; if (i < 16) { f = (b & c) | (~b & d); g = i; } else if (i < 32) { f = (d & b) | (~d & c); g = (5 * i + 1) & 15; } else if (i < 48) { f = b ^ c ^ d; g = (3 * i + 5) & 15; } else { f = c ^ (b | ~d); g = (7 * i) & 15; } u32 t = d; d = c; c = b; b = b + rol(a + f + K[i] + w[g], r[(i / 16) * 4 + (i & 3)]); a = t; }
    h[0] += a; h[1] += b; h[2] += c; h[3] += d;
}
static void dxbc_sum(const u8 *blob, size_t size, u32 *h) { // MD5 với cách đệm khối cuối riêng của DXBC, tính từ byte 20
    h[0] = 0x67452301; h[1] = 0xefcdab89; h[2] = 0x98badcfe; h[3] = 0x10325476; const u8 *p = blob + 20; size_t n = size - 20; u32 bits = (u32)n * 8, last = bits >> 2 | 1; u8 b[64];
    while (n >= 64) { md5_block(h, p); p += 64; n -= 64; }
    if (n >= 56) { memset(b, 0, 64); memcpy(b, p, n); b[n] = 0x80; md5_block(h, b); memset(b, 0, 64); memcpy(b, &bits, 4); memcpy(b + 60, &last, 4); md5_block(h, b); }
    else { memset(b, 0, 64); memcpy(b, &bits, 4); memcpy(b + 4, p, n); b[4 + n] = 0x80; memcpy(b + 60, &last, 4); md5_block(h, b); }
}
bool dxbc_intact(const void *blob, size_t size);
bool dxbc_intact(const void *blob, size_t size) { // hộp còn nguyên: đúng độ dài ghi trong đầu và đúng tổng kiểm. Tổng để trống (0) là shader ghép tay, vẫn nhận
    const u8 *p = blob; u32 v[8], h[4]; if (!p || size < 32) return false;
    memcpy(v, p, 32); if (memcmp(p, "DXBC", 4) || v[6] < 32 || v[6] > size) return false;
    if (!(v[1] | v[2] | v[3] | v[4])) return true;
    dxbc_sum(p, v[6], h); return !memcmp(h, v + 1, 16);
}
typedef struct { char tag[5]; Buf b; } Chunk;
static void *box(Chunk *c, int n, size_t *size) { // ghép các đoạn thành hộp, ký tổng kiểm; malloc
    size_t total = 32 + 4 * (size_t)n; for (int i = 0; i < n; i++) total += 8 + c[i].b.n;
    u8 *o = calloc(1, total); if (!o) return NULL; memcpy(o, "DXBC", 4); u32 v[3] = { 1, (u32)total, (u32)n }; memcpy(o + 20, v, 12); u32 at = 32 + 4 * (u32)n;
    for (int i = 0; i < n; i++) { memcpy(o + 32 + 4 * i, &at, 4); memcpy(o + at, c[i].tag, 4); u32 l = (u32)c[i].b.n; memcpy(o + at + 4, &l, 4); if (l) memcpy(o + at + 8, c[i].b.s, l); at += 8 + l; }
    u32 h[4]; dxbc_sum(o, total, h); memcpy(o + 4, h, 16); *size = total; return o;
}
void dxbc_digest(const u8 *blob, size_t size, u32 *h); void dxbc_digest(const u8 *blob, size_t size, u32 *h) { dxbc_sum(blob, size, h); } // nt_d3d12.c ký và soát hộp DXBC
static void align4(Buf *b) { while (b->n & 3) buf_put(b, "\xab", 1); }
static void sig_chunk(Buf *b, Sig *s, int n, bool out, bool streams) {
    int k = 0; Sig **o = al(sizeof(Sig *) * (size_t)(n + 1)); for (int i = 0; i < n; i++) { if (s[i].spec >= 0 && !(out || s[i].spec == 35 || s[i].spec == 42 || s[i].spec == 11)) continue; if (!out && cc->kind == SH_CS) continue; o[k++] = &s[i]; }
    u32 each = streams ? 28 : 24; buf_u32(b, (u32)k); buf_u32(b, 8); Buf names = { 0 }; u32 base = 8 + each * (u32)k;
    for (int i = 0; i < k; i++) {
        u32 at = ~0u; for (int j = 0; j < i; j++) if (!strcmp(o[j]->name, o[i]->name)) { memcpy(&at, b->s + 8 + each * (size_t)j + (streams ? 4 : 0), 4); break; }
        if (at == ~0u) { at = base + (u32)names.n; buf_put(&names, o[i]->name, strlen(o[i]->name) + 1); }
        int sys = o[i]->sys >= 64 ? 0 : o[i]->sys; if (streams) buf_u32(b, (u32)o[i]->stream);
        buf_u32(b, at); buf_u32(b, (u32)o[i]->idx); buf_u32(b, (u32)sys); buf_u32(b, o[i]->type); buf_u32(b, (u32)o[i]->reg); buf_u32(b, o[i]->mask | (u32)(out ? 15 & ~o[i]->used : o[i]->used & o[i]->mask) << 8);
    }
    buf_put(b, names.s, names.n); free(names.s); align4(b);
}
// Bảng kiểu trong RDEF
typedef struct { Buf b; struct { const Type *t; int base; u32 at; } seen[512]; int n; } Rd;
static u32 rd_str(Rd *r, const char *s) { u32 at = (u32)r->b.n; buf_put(&r->b, s, strlen(s) + 1); return at; }
static u32 rd_type(Rd *r, const Type *t, bool sb, int deep) {
    for (int i = 0; i < r->n; i++) if (r->seen[i].t == t && r->seen[i].base == sb) return r->seen[i].at;
    int el = 0; const Type *e = t; while (e->k == K_ARR) { el = el ? el * e->count : e->count; e = e->el; } if (deep > 30) err(cc->where, 3000, "type nested too deeply");
    u32 members = 0; int nf = 0;
    if (e->k == K_STRUCT) {
        nf = e->nf; u32 *m = al(12 * (size_t)(nf + 1)); for (int i = 0; i < nf; i++) { m[i * 3] = rd_str(r, e->f[i].name); align4(&r->b); m[i * 3 + 1] = rd_type(r, e->f[i].t, sb, deep + 1); m[i * 3 + 2] = (u32)(sb ? sb_field(e, i) : cb_field(e, i)); }
        align4(&r->b); members = (u32)r->b.n; buf_put(&r->b, m, 12 * (size_t)nf);
    }
    static const u8 vt[] = { 1, 2, 19, 3, 39 }; u32 cls = e->k == K_STRUCT ? 5 : e->sh == 0 ? 0 : e->sh == 1 ? 1 : e->rowm ? 2 : 3, ty = e->k == K_STRUCT ? 0 : vt[e->base]; int rows = e->k == K_STRUCT ? 1 : e->r, cols = e->k == K_STRUCT ? comps(e) : e->base==B_DOUBLE ? 1 : e->c;
    u32 nm = cc->major >= 5 ? rd_str(r, tname(e)) : 0; align4(&r->b); u32 at = (u32)r->b.n; buf_u32(&r->b, cls | ty << 16); buf_u32(&r->b, (u32)rows | (u32)cols << 16); buf_u32(&r->b, (u32)el | (u32)nf << 16); buf_u32(&r->b, members); if (cc->major >= 5) { for (int k = 0; k < 4; k++) buf_u32(&r->b, 0); buf_u32(&r->b, nm); }
    if (r->n < 512) { r->seen[r->n].t = t; r->seen[r->n].base = sb; r->seen[r->n++].at = at; } return at;
}
static void cb_default(u8 *out, int size, const Type *t, int off, const Expr *init) { // giá trị đầu của biến toàn cục, chỉ khi là hằng
    if (init->k == E_CAST && init->a && init->t->k == K_NUM && comps(init->a->t) == 1) { u32 v; int b; if (!fold_expr((Expr *)init->a, &v, &b)) return; if (b != t->base && t->k == K_NUM) { Expr c = *init; Expr one = c; one.t = tvec(t->base, 1); if (!fold_expr(&one, &v, &b)) return; } for (int i = 0; t->k == K_NUM && t->sh < 2 && i < t->c; i++) if (off + i * 4 + 4 <= size) memcpy(out + off + i * 4, &v, 4); return; }
    if (init->k == E_INIT) {
        int at = 0; for (int i = 0; i < init->n; i++) { Expr *a = init->arg[i]; int n = comps(a->t); if (t->k == K_NUM && n == 1) { Expr c = { .k = E_CAST, .t = tvec(t->base, 1), .a = a, .at = a->at }; u32 v; int b; if (!fold_expr(&c, &v, &b)) return; int r = at / t->c, k = at % t->c, o = t->sh < 2 ? at * 4 : t->rowm ? r * 16 + k * 4 : k * 16 + r * 4; if (off + o + 4 <= size) memcpy(out + off + o, &v, 4); } else if (t->k == K_ARR && comps(t->el) && at % comps(t->el) == 0 && n == comps(t->el)) { int st = (cb_size(t->el) + 15) & ~15; cb_default(out, size, t->el, off + at / n * st, a); } at += n; }
        return;
    }
    u32 v; int b; Expr one = { .k = E_CAST, .t = t->k == K_NUM ? tvec(t->base, 1) : T_F1, .a = (Expr *)init, .at = init->at };
    if (t->k == K_NUM && comps(t) == 1 && fold_expr(&one, &v, &b) && off + 4 <= size) memcpy(out + off, &v, 4);
}
static void rdef(Buf *out) {
    Rd r = { 0 }; int vz = cc->major >= 5 ? 40 : 24, hz = cc->major >= 5 ? 60 : 28; Var *order[512]; int no = 0;
    static const u8 cls[] = { 2, 0, 1 }; for (int c = 0; c < 3; c++) for (int i = 0; i < 256 && res_tab[i]; i++) if (res_tab[i]->used && res_class(res_tab[i]) == cls[c] && no < 500) order[no++] = res_tab[i];
    for (int i = 1; i < no; i++) for (int j = i; j > 0 && res_class(order[j]) == res_class(order[j - 1]) && order[j]->reg < order[j - 1]->reg; j--) { Var *t = order[j]; order[j] = order[j - 1]; order[j - 1] = t; }
    int ncb = 0; Cb *cb[64]; for (int s = 0; s < 14; s++) for (int i = 0; i < cc->ncb; i++) if (cc->cbs[i]->used && cc->cbs[i]->reg == s) cb[ncb++] = cc->cbs[i];
    int nst = 0, nres = ncb; for (int i = 0; i < no; i++) { Type *o = obj_of(order[i]); for (int k = 0; k < (sm51() ? 1 : order[i]->count); k++) nres += sm51() || !order[i]->hit || order[i]->hit[k]; if (o->ob == O_STRUCT || o->ob == O_APPEND || o->ob == O_CONSUME) nst++; }
    // phần đầu, ghi lại sau
    size_t stride=sm51()?40:32, resat = (size_t)hz, cbat = resat + stride * (size_t)nres, need = cbat + 24 * (size_t)(ncb + nst); buf_put(&r.b, NULL, need); u32 *tab = al(need + 64);
    u32 *h = tab, *rb = tab + resat / 4, *cd = tab + cbat / 4; int q = 0;
    static const u8 srvd[] = { [O_1D] = 2, [O_1DA] = 3, [O_2D] = 4, [O_2DA] = 5, [O_2DMS] = 6, [O_2DMSA] = 7, [O_3D] = 8, [O_CUBE] = 9, [O_CUBEA] = 10, [O_BUFFER] = 1 };
    for (int i = 0; i < no; i++) {
        Var *v = order[i]; Type *o = obj_of(v); int c = res_class(v), sit = c == 2 ? 3 : 2, ret = 0, dim = 0, ns = 0, fl = 0;
        if (c < 2) {
            if (o->ob == O_BYTE) { sit = o->rw ? 8 : 7; ret = 6; dim = 1; } else if (o->ob == O_STRUCT) { sit = o->rw ? (v->counter ? 11 : 6) : 5; ret = 6; dim = 1; ns = comps(o->el) * 4; } else if (o->ob == O_APPEND) { sit = 9; ret = 6; dim = 1; ns = comps(o->el) * 4; } else if (o->ob == O_CONSUME) { sit = 10; ret = 6; dim = 1; ns = comps(o->el) * 4; }
            else { sit = o->rw ? 4 : 2; ret = ret_code(o); dim = srvd[o->ob]; ns = o->ob == O_2DMS || o->ob == O_2DMSA ? o->samples : -1; fl = (o->el->c - 1) << 2; }
        } else if (v->comparison || o->ob == O_SAMPCMP) fl |= 2;
        if (v->user) fl |= 1;
        for (int k = 0; k < (sm51() ? 1 : v->count); k++) { if (v->hit && !sm51() && !v->hit[k]) continue; u32 nm = rd_str(&r, v->count > 1 && !sm51() ? fmts("%s[%d]", v->name, k) : v->name); u32 x[8] = { nm, (u32)sit, (u32)ret, (u32)dim, (u32)ns, (u32)(v->reg + k), sm51() ? (u32)v->count : 1u, (u32)fl }; memcpy(rb+stride/4*q,x,32); if (sm51()) { rb[10*q+8]=v->space; rb[10*q+9]=v->range; } q++; }
    }
    for (int i = 0; i < ncb; i++) { u32 x[8] = { rd_str(&r, cb[i]->name), cb[i]->tb ? 1 : 0, 0, 0, 0, (u32)cb[i]->reg, 1, cb[i]->single ? 0 : 1 }; if (cb[i]->name[0] == '$') x[7] = 0; memcpy(rb+stride/4*q,x,32); if (sm51()) { rb[10*q+8]=cb[i]->space; rb[10*q+9]=cb[i]->range; } q++; cd[i * 6] = x[0]; }
    align4(&r.b); int c = 0;
    for (int i = 0; i < ncb; i++, c++) {
        Cb *b = cb[i]; u32 *vars = al((size_t)vz * (size_t)(b->n + 1));
        const Type *whole = b->single && b->v[0]->t->k == K_STRUCT ? b->v[0]->t : NULL; int nv = b->n; if (whole) { nv = whole->nf; vars = al((size_t)vz * (size_t)(nv + 1)); }
        for (int k = 0; k < nv; k++) { Var *v = whole ? b->v[0] : b->v[k]; const Type *ty = whole ? whole->f[k].t : v->t; u32 *w = (u32 *)((u8 *)vars + k * vz); w[0] = rd_str(&r, whole ? whole->f[k].name : v->name); align4(&r.b); w[1] = (u32)(whole ? cb_field(whole, k) : v->off); w[2] = (u32)cb_size(ty); w[3] = v->used ? 2 : 0; w[4] = rd_type(&r, ty, false, 0); if (v->init && !whole) { u8 *d = al((size_t)w[2] + 4); cb_default(d, (int)w[2], ty, 0, v->init); w[5] = (u32)r.b.n; buf_put(&r.b, d, w[2]); align4(&r.b); } if (vz == 40) { w[6] = ~0u; w[8] = ~0u; } }
        align4(&r.b); u32 x[6] = { cd[i * 6], (u32)nv, (u32)r.b.n, (u32)((b->size + 15) & ~15), 0, b->tb ? 1 : 0 }; memcpy(cd + c * 6, x, 24); buf_put(&r.b, vars, (size_t)vz * (size_t)nv);
    }
    for (int i = 0; i < no; i++) { Type *o = obj_of(order[i]); if (o->ob != O_STRUCT && o->ob != O_APPEND && o->ob != O_CONSUME) continue; u32 w[10] = { rd_str(&r, "$Element"), 0, (u32)comps(o->el) * 4, 2 }; u32 nm = rd_str(&r, order[i]->name); align4(&r.b); w[4] = rd_type(&r, o->el, true, 0); w[6] = w[8] = ~0u; align4(&r.b); u32 x[6] = { nm, 1, (u32)r.b.n, w[2], 0, 3 }; memcpy(cd + c++ * 6, x, 24); buf_put(&r.b, w, (size_t)vz); }
    static const u32 kinds[] = { [SH_VS] = 0xfffe, [SH_PS] = 0xffff, [SH_GS] = 0x4753, [SH_HS] = 0x4853, [SH_DS] = 0x4453, [SH_CS] = 0x4353 };
    h[0] = (u32)(ncb + nst); h[1] = (u32)cbat; h[2] = (u32)nres; h[3] = (u32)resat; h[4] = kinds[cc->kind] << 16 | (u32)cc->major << 8 | (u32)cc->minor; h[5] = cc->flags & 0xffffff; h[6] = rd_str(&r, "Vigil HLSL Shader Compiler 1.0"); align4(&r.b);
    if (cc->major >= 5) { u32 x[8] = { 0x31314452, 60, 24, (u32)stride, 40, 36, 12, 0 }; memcpy(h + 7, x, 32); }
    memcpy(r.b.s, tab, need); *out = r.b;
}

// ======== Shader Model 2 và 3 ========
// Hạ mã SM5 (đã dọn) xuống lệnh SM3 trên cùng loại thanh ghi ảo. SM3 chỉ có số thực: số nguyên giữ bằng số thực cùng giá trị, đúng/sai là 1/0.
enum { N_MOV = 512 + 1, N_ADD, N_SUB, N_MAD, N_MUL, N_RCP, N_RSQ, N_DP3, N_DP4, N_MIN, N_MAX, N_SLT, N_SGE, N_EXP, N_LOG, N_FRC = 512 + 19, N_ABS = 512 + 35, N_SINCOS = 512 + 37, N_REP = 512 + 38, N_ENDREP, N_IFC = 512 + 41, N_ELSE, N_ENDIF, N_BREAK, N_BREAKC, N_MOVA, N_TEXKILL = 512 + 65, N_TEX, N_CMP = 512 + 88, N_DP2ADD = 512 + 90, N_DSX, N_DSY, N_TEXLDD, N_TEXLDL = 512 + 95 };
enum { C_GT = 1, C_EQ, C_GE, C_LT, C_NE, C_LE };
typedef struct { u8 kind; bool broke; int slot, inv; } S3Lv; // kind 0: if đã trải phẳng, 1: vòng chạy đúng một lần đã trải phẳng, 2: vòng thật, 3: if thật, 4: vòng một lần thật
typedef struct { u8 *ty; int nty; int *fblk, *def, *cnt; S3Lv lv[96]; int n, eff, neff; int rel, relc, relblk; int lo, hi; bool vs, icb, rep1, rep; int icb_at; } S3;
static __thread S3 *s3;
static int s3_need(const Ins *i, int k) {
    switch (i->op) {
    case N_RCP: case N_RSQ: case N_EXP: case N_LOG: case N_IFC: case N_BREAKC: case N_MOVA: return 1; case N_SINCOS: return k ? 15 : 1;
    case N_DP3: return 7; case N_DP4: return 15; case N_DP2ADD: return k == 2 ? 1 : 3; case N_TEXKILL: return 7;
    case N_TEX: case N_TEXLDL: case N_TEXLDD: return k == 1 ? 15 : i->of[0]; default: return i->d[0].mask;
    }
}
static Op s3_t(int n) { return opn(F_TEMP, slots_new(1, n, false)); }
static Ins *s3_e(int op, Op d, int mask, int ns, const Op *s) { Ins *i = emit(op, d.f != F_NONE, ns); if (d.f != F_NONE) i->d[0] = dmask(d, mask); for (int k = 0; k < ns; k++) i->s[k] = s[k]; return i; }
#define E3(op, d, mask, ...) s3_e(op, d, mask, (int)(sizeof((Op[]){ __VA_ARGS__ }) / sizeof(Op)), (Op[]){ __VA_ARGS__ })
static Op l3(int op, int mask, int ns, const Op *s) { Op t = s3_t(4); s3_e(op, t, mask, ns, s); return t; }
#define L3(op, mask, ...) l3(op, mask, (int)(sizeof((Op[]){ __VA_ARGS__ }) / sizeof(Op)), (Op[]){ __VA_ARGS__ })
static Op n3(Op o) { return fneg(o); }
static Op abs3(Op o, int m) { if (o.f == F_IMM) return fabs_(o); if (cc->major >= 3) { o.neg = false; o.abs = true; return o; } return L3(N_ABS, m, o); }
static int want_ty(int op, int k) { // 1 thực, 2 nguyên, 3 đúng/sai, 0 tuỳ
    if (op == MOVC) return k ? 0 : 3;
    if (op == MOV || op == AND || op == OR || op == XOR || op == NOT || op == IEQ || op == INE) return 0;
    if (op == IF_ || op == BREAKC || op == DISCARD) return 3;
    return (op >= IADD && op <= ITOF) || op == UTOF || op == UDIV || op == ULT || op == UGE || (op >= UMAX && op <= USHR) || op == SWITCH ? 2 : 1;
}
static int made_ty(int op) {
    if (op == MOV || op == MOVC || op == AND || op == OR || op == XOR || op == NOT) return 0;
    if (op == LT || op == GE || op == EQ || op == NE || op == IEQ || op == IGE || op == ILT || op == INE || op == ULT || op == UGE) return 3;
    return op == FTOI || op == FTOU || (op >= IADD && op <= ISHR) || op == UDIV || (op >= UMAX && op <= USHR) ? 2 : 1;
}
static int s3_ty(const Op *o, int q) { return o->f == F_TEMP ? s3->ty[o->i * 4 + o->sw[q]] : o->f == F_ICB ? 0 : 0; }
static int s3_ty_of(const Op *o, int m) { for (int q = 0; q < 4; q++) if (m >> q & 1) { int t = s3_ty(o, q); if (t) return t; } return 0; }
static int imm_kind(const Op *o, int m) { for (int q = 0; q < 4; q++) if (m >> q & 1 && o->im[q] && o->im[q] != ~0u) return o->im[q] > 0xffffff && o->im[q] < 0xff000000u ? 1 : 2; return 0; }
static void s3_types(int lo, int hi) {
    for (int round = 0; round < 24; round++) {
        bool ch = false;
        #define SETT(o, q, t) do { if ((o)->f == F_TEMP && (t)) { u8 *p_ = &s3->ty[(o)->i * 4 + (q)]; if (!*p_) { *p_ = (u8)(t); ch = true; } } } while (0)
        for (int i = lo; i < hi; i++) {
            Ins *x = &cc->ins[i]; if (x->dead) continue; int mt = made_ty(x->op);
            if (mt) for (int d = 0; d < x->nd; d++) for (int q = 0; q < 4; q++) if (x->d[d].mask >> q & 1) SETT(&x->d[d], q, mt);
            for (int k = 0; k < x->ns; k++) { int w = want_ty(x->op, k), m = need_mask(x, k); if (w) for (int q = 0; q < 4; q++) if (m >> q & 1) SETT(&x->s[k], x->s[k].sw[q], w); if (x->s[k].rel >= 0) { u8 *p = &s3->ty[x->s[k].rel * 4 + x->s[k].relc]; if (!*p) *p = 2, ch = true; } }
            if (x->op == MOV || x->op == MOVC) for (int q = 0; q < 4; q++) { if (!(x->d[0].mask >> q & 1)) continue; int t = x->d[0].f == F_TEMP ? s3->ty[x->d[0].i * 4 + q] : 1; for (int k = x->op == MOVC; k < x->ns; k++) if (!t) t = s3_ty(&x->s[k], q); SETT(&x->d[0], q, t); for (int k = x->op == MOVC; k < x->ns; k++) SETT(&x->s[k], x->s[k].sw[q], t); }
            if (x->op == AND || x->op == OR || x->op == XOR || x->op == NOT) { int m = x->d[0].mask, a = s3_ty_of(&x->s[0], m), b = x->ns > 1 ? s3_ty_of(&x->s[1], m) : a, t = 0; if (x->ns > 1 && x->s[1].f == F_IMM && !(b = imm_kind(&x->s[1], m))) b = 3; if (x->ns > 1 && x->s[0].f == F_IMM && !(a = imm_kind(&x->s[0], m))) a = 3; if (x->op == AND) t = a == 3 ? (b ? b : 3) : b == 3 ? a : a; else t = a ? a : b; for (int q = 0; q < 4; q++) if (m >> q & 1) SETT(&x->d[0], q, t); }
        }
        if (!ch) break;
    }
}
static Op s3_lit(Op o, int t) { for (int q = 0; q < 4; q++) o.im[q] = t == 3 ? fu(o.im[q] ? 1.f : 0.f) : t == 2 ? fu((float)(i32)o.im[q]) : o.im[q]; return o; }
static int cb_extent(const Op *o) { Cb *b = cc->cbs[o->i]; int end = o->j + 1; for (int i = 0; i < b->n; i++) if (o->j * 16 >= (b->v[i]->off & ~15) && o->j * 16 < b->v[i]->off + cb_size(b->v[i]->t)) end = (b->v[i]->off + cb_size(b->v[i]->t) + 15) / 16; return end - o->j; }
static Op s3_chain(Op o, int m, int n, Op (*at)(const Op *o, int k)) { // chỉ số động ở nơi SM3 không có: so với từng chỉ số
    Op ix = pick(opn(F_TEMP, o.rel), o.relc), r = s3_t(4); cc->slot[r.i].var = true; if (n > 256) err(cc->where, 3511, "dynamic index range is too large for this target"); E3(N_MOV, r, m, immf(0));
    for (int k = 0; k < n; k++) {
        Op e = at(&o, k); e.rel = -1; e.neg = o.neg; e.abs = o.abs; for (int q = 0; q < 4; q++) e.sw[q] = o.sw[q]; if (e.f == F_IMM) { Op z = e; for (int q = 0; q < 4; q++) z.im[q] = e.im[o.sw[q]]; e = z; if (o.neg) e = fneg(e); e.neg = e.abs = false; } else if (e.abs) e = abs3(e, m);
        if (s3->vs) { Op g = L3(N_MUL, 1, L3(N_SGE, 1, ix, immf((float)k)), L3(N_SGE, 1, immf((float)k), ix)); E3(N_MAD, r, m, pick(g, 0), e, r); }
        else E3(N_CMP, r, m, n3(pick(abs3(L3(N_ADD, 1, ix, immf((float)-k)), 1), 0)), e, r);
    }
    r.neg = r.abs = false; return r;
}
static Op at_slot(const Op *o, int k) { return opn(F_TEMP, cc->slot[o->i].root + k); }
static Op at_cb(const Op *o, int k) { Op r = opn(F_CB, o->i); r.j = o->j + k; return r; }
static Op icb_imm(int j) { Op r = opn(F_IMM, 0); bool ok = j >= 0 && j < cc->nicb; int t = ok && icb_ty ? icb_ty[j] : B_FLOAT; for (int q = 0; q < 4; q++) r.im[q] = ok ? cc->icb[j * 4 + q] : 0; return s3_lit(r, t == B_FLOAT ? 1 : t == B_BOOL ? 3 : 2); }
static Op at_icb(const Op *o, int k) { return icb_imm(o->j + k); }
static void s3_a0(const Op *o) { if (s3->rel == o->rel && s3->relc == o->relc && s3->relblk == cc->blk) return; Op a = opn(F_SPEC, 100); E3(N_MOVA, a, 1, pick(opn(F_TEMP, o->rel), o->relc)); s3->rel = o->rel; s3->relc = o->relc; s3->relblk = cc->blk; }
static Op s3_src(Op o, int m, int t) { // một nguồn đã đúng kiểu, dùng được trong SM3
    if (o.f == F_IMM) { o = s3_lit(o, t); if (o.abs) for (int q = 0; q < 4; q++) o.im[q] &= 0x7fffffff; if (o.neg) o = (o.neg = false, fneg(o)); o.abs = false; return o; }
    if (o.f == F_TEMP && t == 2 && s3_ty_of(&o, m) == 3) o.neg = !o.neg; // mặt nạ ~0 đọc như số nguyên là -1
    if (o.rel >= 0) {
        if (o.f == F_TEMP) return s3_chain(o, m, cc->slot[cc->slot[o.i].root].len - (o.i - cc->slot[o.i].root) > 0 ? cc->slot[cc->slot[o.i].root].len : 1, at_slot);
        if (o.f == F_ICB) { if (!s3->vs) return s3_chain(o, m, cc->nicb - o.j < 64 ? cc->nicb - o.j : 64, at_icb); s3->icb = true; }
        else if (o.f == F_CB && !s3->vs) return s3_chain(o, m, cb_extent(&o), at_cb);
        s3_a0(&o); Op v = L3(N_MOV, m, o); return v;
    }
    if (o.f == F_ICB) { Op r = icb_imm(o.j), z = r; for (int q = 0; q < 4; q++) z.im[q] = r.im[o.sw[q]]; return o.neg ? fneg(z) : z; }
    if (o.abs && cc->major < 3) { bool g = o.neg; o.neg = false; o.abs = false; o = L3(N_ABS, m, o); o.neg = g; }
    return o;
}
static bool s3_stable(const Op *o, int m) { if (o->rel >= 0) return false; if (o->f == F_IMM || o->f == F_CB || o->f == F_IN) return true; if (o->f != F_TEMP) return false; for (int q = 0; q < 4; q++) if (m >> q & 1 && s3->cnt[o->i * 4 + o->sw[q]] != 1) return false; return true; }
// Điều kiện sinh ra từ đúng một phép so sánh: lấy lại hai vế để gộp vào lệnh dùng nó
static Ins *s3_cmp_of(const Op *c, int m, Op *a, Op *b, int at) {
    if (c->f != F_TEMP || c->neg || c->abs || c->rel >= 0) return NULL;
    int d = -1; for (int q = 0; q < 4; q++) if (m >> q & 1) { int z = c->i * 4 + c->sw[q]; if (z >= s3->nty * 4 || s3->cnt[z] != 1 || (d >= 0 && s3->def[z] != d)) return NULL; d = s3->def[z]; }
    if (d < 0 || d >= at) return NULL;
    Ins *w = &cc->ins[d]; if (made_ty(w->op) != 3 || !anc(w->blk, cc->blk)) return NULL;
    *a = w->s[0]; *b = w->s[1]; int need = 0; for (int q = 0; q < 4; q++) if (m >> q & 1) need |= 1 << c->sw[q];
    if (!s3_stable(a, need) || !s3_stable(b, need)) return NULL;
    int t = w->op == LT || w->op == GE || w->op == EQ || w->op == NE ? 1 : 2; if (w->op == IEQ || w->op == INE) { if (s3_ty_of(a, need) == 3 || s3_ty_of(b, need) == 3) t = 3; }
    Op x = *a, y = *b; for (int q = 0; q < 4; q++) { x.sw[q] = a->sw[c->sw[q]]; x.im[q] = a->im[c->sw[q]]; y.sw[q] = b->sw[c->sw[q]]; y.im[q] = b->im[c->sw[q]]; }
    *a = s3_src(x, m, t); *b = s3_src(y, m, t); return w;
}
static bool zero3(const Op *o, int m) { if (o->f != F_IMM) return false; for (int q = 0; q < 4; q++) if (m >> q & 1 && uf(o->im[q]) != 0) return false; return true; }
static Op diff3(Op a, Op b, int m) { return zero3(&b, m) ? a : zero3(&a, m) ? n3(b) : L3(N_ADD, m, a, n3(b)); }
static Op sel3_ps(int op, Op a, Op b, Op x, Op y, int m) { // ps: (a op b) ? x : y
    Op d = diff3(a, b, m); if (op == EQ || op == IEQ || op == NE || op == INE) { d = n3(abs3(d, m)); if (op == NE || op == INE) { Op t = x; x = y; y = t; } } else if (op == LT || op == ILT || op == ULT) { Op t = x; x = y; y = t; }
    return L3(N_CMP, m, d, x, y);
}
static Op test3(int op, Op a, Op b, int m) { // 1 hoặc 0
    if (!s3->vs) return sel3_ps(op, a, b, immf(1), immf(0), m);
    if (op == LT || op == ILT || op == ULT) return L3(N_SLT, m, a, b);
    if (op == GE || op == IGE || op == UGE) return L3(N_SGE, m, a, b);
    if (op == EQ || op == IEQ) return L3(N_MUL, m, L3(N_SGE, m, a, b), L3(N_SGE, m, b, a));
    return L3(N_ADD, m, L3(N_SLT, m, a, b), L3(N_SLT, m, b, a));
}
static Op sel3(Op c, Op x, Op y, int m) { // c là 1 hoặc 0
    if (!s3->vs) return L3(N_CMP, m, n3(c), y, x);
    if (zero3(&y, m)) return L3(N_MUL, m, c, x);
    return L3(N_MAD, m, L3(N_ADD, m, immf(1), n3(c)), y, L3(N_MUL, m, c, x));
}
static int s3_eff(void) { // điều kiện chung của các tầng đã trải phẳng; -1 là luôn chạy
    if (s3->eff != -2) return s3->eff;
    int s = -1; for (int i = 0; i < s3->n; i++) { S3Lv *l = &s3->lv[i]; if (l->kind > 1 || (l->kind == 1 && !l->broke)) continue; if (s < 0) { if (l->kind == 1) { Op t = s3_t(1); E3(N_MOV, t, 1, pick(opn(F_TEMP, l->slot), 0)); s = t.i; } else s = l->slot; } else { Op t = s3_t(1); E3(N_MUL, t, 1, pick(opn(F_TEMP, s), 0), pick(opn(F_TEMP, l->slot), 0)); s = t.i; } }
    return s3->eff = s;
}
static void s3_put(const Op *d, int m, bool sat, Op v, int op, int ns, const Op *s) { // ghi kết quả của lệnh; op 0: v là giá trị có sẵn
    Op mv[1] = { v }; if (!op) { op = N_MOV; ns = 1; s = mv; }
    if (sat && s3->vs && cc->major < 3) { Op t = l3(op, m, ns, s); t = L3(N_MAX, m, t, immf(0)); mv[0] = L3(N_MIN, m, t, immf(1)); op = N_MOV; ns = 1; s = mv; sat = false; }
    if (d->f == F_TEMP && d->rel >= 0) { // ghi vào mảng bằng chỉ số động
        Op t = s3_t(4); s3_e(op, t, m, ns, s)->sat = sat; int r = cc->slot[d->i].root, n = cc->slot[r].len, off = d->i - r; Op ix = pick(opn(F_TEMP, d->rel), d->relc); int e = s3_eff(); (void)off; if (n > 256) err(cc->where, 3511, "dynamic index range is too large for this target");
        for (int k = 0; off + k < n; k++) { Op g = test3(IEQ, ix, immf((float)k), 1); if (e >= 0) g = L3(N_MUL, 1, pick(g, 0), pick(opn(F_TEMP, e), 0)); Op q = opn(F_TEMP, d->i + k); E3(N_MOV, q, m, sel3(pick(g, 0), t, q, m)); }
        return;
    }
    int e = d->f == F_TEMP && d->i < s3->nty && cc->slot[d->i].var ? s3_eff() : -1;
    if (e >= 0) { bool br = false, first = true; for (int i = 0; i < s3->n; i++) if (s3->lv[i].kind == 1 && s3->lv[i].broke) br = true; for (int q = 0; q < 4; q++) if (m >> q & 1 && s3->fblk[d->i * 4 + q] != cc->blk) first = false; if (first && !br && !is_dyn(d->i)) e = -1; }
    if (e < 0) { s3_e(op, *d, m, ns, s)->sat = sat; return; }
    Op t = s3_t(4); s3_e(op, t, m, ns, s)->sat = sat; Op p = pick(opn(F_TEMP, e), 0), old = opn(F_TEMP, d->i);
    if (!s3->vs) E3(N_CMP, *d, m, n3(p), old, t); else { if (s3->neff < 0) { Op z = L3(N_ADD, 1, immf(1), n3(p)); s3->neff = z.i; } Op u = L3(N_MUL, m, t, p); E3(N_MAD, *d, m, pick(opn(F_TEMP, s3->neff), 0), old, u); }
}
static void s3_dirty(void) { s3->eff = -2; s3->neff = -1; }
static bool s3_once(int at, int end) { // vòng chỉ chạy một lượt: BREAK đứng ngay trước ENDLOOP
    int q = end - 1; while (q > at && cc->ins[q].dead) q--;
    return q > at && cc->ins[q].op == BREAK && cc->ins[q].blk == cc->ins[end].blk + 0 ? true : q > at && cc->ins[q].op == BREAK && cc->bpar[cc->ins[q].blk] == cc->ins[at].blk;
}
static int s3_end(int at, int hi) { int d = 0, op = cc->ins[at].op, e = op == IF_ ? ENDIF : ENDLOOP; for (int i = at; i < hi; i++) { if (cc->ins[i].dead) continue; if (cc->ins[i].op == op) d++; else if (cc->ins[i].op == e && !--d) return i; } return hi; }
static void s3_tex(Ins *x, int op) {
    Var *v = res_of(&x->s[2]); Var *tv = res_of(&x->s[1]); Type *o = obj_of(tv); int cm = o->ob == O_1D ? 1 : o->ob == O_2D ? 3 : 7, m = x->d[0].mask; (void)v; if (o->ob != O_1D && o->ob != O_2D && o->ob != O_3D && o->ob != O_CUBE) err(x->at, 3000, "this texture type needs shader model 4");
    if (x->off) err(x->at, 3515, "texture offsets need shader model 4"); if (cc->kind == SH_VS && cc->major < 3) err(x->at, 3570, "texture reads in vertex shaders need vs_3_0");
    Op uv = s3_src(x->s[0], cm, 1), dx = immf(0), dy = immf(0); int need = cm, ctl = 0, code = N_TEX;
    if (op == SAMPLE_L || op == SAMPLE_B) { Op w = s3_src(x->s[3], 1, 1); need = cm | 8; if (same_reg(&uv, &w) && uv.f != F_IMM && !uv.neg && !uv.abs) uv.sw[3] = w.sw[0]; else { Op t = s3_t(4); E3(N_MOV, t, 8, pick(w, 0)); E3(N_MOV, t, cm, uv); uv = t; } if (op == SAMPLE_L) { code = N_TEXLDL; if (cc->major < 3) err(x->at, 3570, "tex2Dlod needs shader model 3"); } else ctl = 2; }
    if (op == SAMPLE_D) { dx = s3_src(x->s[3], cm, 1); dy = s3_src(x->s[4], cm, 1); code = N_TEXLDD; if (cc->major < 3 && !cc->minor) err(x->at, 3570, "tex2Dgrad needs ps_2_a or shader model 3"); }
    for (int q = 0; q < 4; q++) if (!(need >> q & 1)) uv.sw[q] = cc->major < 3 ? (u8)q : uv.sw[0];
    bool idt = true; for (int q = 0; q < 4; q++) if (uv.sw[q] != q && need >> q & 1) idt = false;
    if (uv.f == F_IMM || uv.neg || uv.abs || (cc->major < 3 && (!idt || uv.f == F_CB)) || uv.f == F_CB) { Op t = s3_t(4); E3(N_MOV, t, need, uv); uv = t; }
    bool full = cc->major < 3 && m != 15; Op s[4] = { uv, x->s[2], dx, dy }, t = s3_t(4); Ins *i;
    int e = x->d[0].f == F_TEMP && cc->slot[x->d[0].i].var ? s3_eff() : -1;
    if (full || e >= 0) { i = s3_e(code, t, 15, code == N_TEXLDD ? 4 : 2, s); i->ctl = (u32)ctl; i->of[0] = (i8)need; s3_put(&x->d[0], m, x->sat, t, 0, 0, NULL); }
    else { i = s3_e(code, x->d[0], m, code == N_TEXLDD ? 4 : 2, s); i->ctl = (u32)ctl; i->of[0] = (i8)need; i->sat = x->sat; }
}
static Op s3_floor(Op a, int m) { return L3(N_ADD, m, a, n3(L3(N_FRC, m, a))); }
static void s3_each(const Ins *x, int code, Op a, int m, Op *res) { *res = s3_t(4); (void)x; for (int q = 0; q < 4; q++) if (m >> q & 1) { bool dup = false; for (int p = 0; p < q; p++) if (m >> p & 1 && a.f != F_IMM && a.sw[p] == a.sw[q]) dup = true; (void)dup; E3(code, *res, 1 << q, pick(a, q)); } }
static Op s3_cond(Ins *x, int k, int at) { // điều kiện của IF, BREAKC, DISCARD dưới dạng 1/0
    bool z = !(x->ctl & NZ_BIT); Op a, b; Ins *w = s3_cmp_of(&x->s[k], 1, &a, &b, at); if (w && !s3->vs) return pick(sel3_ps(w->op, a, b, immf(z ? 0 : 1), immf(z ? 1 : 0), 1), 0);
    int t = s3_ty_of(&x->s[k], 1); Op c = s3_src(x->s[k], 1, 3); if ((t == 3 || c.f == F_IMM) && !z) return pick(c, 0); return pick(test3(z ? EQ : NE, c, immf(0), 1), 0);
}
static void s3_branch(int code, Ins *x, int at) { // if_xx, break_xx
    static const u8 rev[] = { 0, C_LE, C_NE, C_LT, C_GE, C_EQ, C_GT }; bool z = !(x->ctl & NZ_BIT); Op a, b; Ins *w = s3_cmp_of(&x->s[0], 1, &a, &b, at); int c = C_NE;
    if (w) { switch (w->op) { case LT: case ILT: case ULT: c = C_LT; break; case GE: case IGE: case UGE: c = C_GE; break; case EQ: case IEQ: c = C_EQ; break; default: c = C_NE; } }
    else { a = s3_cond(x, 0, at); z = false; if (a.f == F_IMM) b = immf(0); else b = fneg(a); }
    Op none = { 0 }; none.rel = none.vrel = -1; Ins *i = s3_e(code, none, 0, 2, (Op[]){ pick(a, 0), pick(b, 0) }); i->ctl = (u32)(z ? rev[c] : c);
}
static void s3_lower(int lo, int hi) {
    s3->lo = lo; s3->hi = hi; s3->nty = cc->ns; size_t z = (size_t)cc->ns * 4 + 4; s3->ty = al(z); s3->fblk = al(z * 4); s3->def = al(z * 4); s3->cnt = al(z * 4); s3_dirty(); s3->rel = -1; s3->relblk = -1; for (size_t i = 0; i < z; i++) s3->fblk[i] = -1;
    for (int i = lo; i < hi; i++) { Ins *x = &cc->ins[i]; if (x->dead) continue; for (int d = 0; d < x->nd; d++) if (x->d[d].f == F_TEMP) for (int q = 0; q < 4; q++) if (x->d[d].mask >> q & 1) { int c = x->d[d].i * 4 + q; s3->cnt[c]++; s3->def[c] = i; if (s3->fblk[c] < 0) s3->fblk[c] = x->blk; } }
    s3_types(lo, hi);
    for (int i = lo; i < hi; i++) {
        if (cc->ins[i].dead) continue; Ins y = cc->ins[i], *x = &y; cc->blk = x->blk; cc->where = x->at; Op none = { 0 }; none.rel = none.vrel = -1; int op = x->op, m = x->nd ? x->d[0].mask : 0; Op *d = &x->d[0]; Op a = none, b = none, c = none, r;
        #define A(t) a = s3_src(x->s[0], need_mask(x, 0), t)
        #define B2(t) b = s3_src(x->s[1], need_mask(x, 1), t)
        #define C3(t) c = s3_src(x->s[2], need_mask(x, 2), t)
        #define OUT(code, ...) s3_put(d, m, x->sat, none, code, (int)(sizeof((Op[]){ __VA_ARGS__ }) / sizeof(Op)), (Op[]){ __VA_ARGS__ })
        #define VAL(v) s3_put(d, m, x->sat, v, 0, 0, NULL)
        switch (op) {
        case MOV: { int t = d->f == F_TEMP ? s3->ty[d->i * 4 + __builtin_ctz((u32)m)] : 1; if (!t && x->s[0].f == F_IMM) t = imm_kind(&x->s[0], m); if (x->s[0].f == F_IMM && d->f == F_TEMP) { Op k = x->s[0]; for (int q = 0; q < 4; q++) if (m >> q & 1) { Op one = s3_lit(x->s[0], s3->ty[d->i * 4 + q] ? s3->ty[d->i * 4 + q] : t); k.im[q] = one.im[q]; } a = s3_src(k, m, 1); } else A(t == 2 && s3_ty_of(&x->s[0], m) == 3 ? 1 : t); if (a.f == F_TEMP && a.i >= s3->nty) { VAL(a); break; } OUT(N_MOV, a); break; }
        case ADD: A(1); B2(1); OUT(N_ADD, a, b); break; case IADD: A(2); B2(2); OUT(N_ADD, a, b); break;
        case MUL: A(1); B2(1); OUT(N_MUL, a, b); break; case MAD: A(1); B2(1); C3(1); OUT(N_MAD, a, b, c); break; case IMAD: A(2); B2(2); C3(2); OUT(N_MAD, a, b, c); break;
        case IMUL: { d = &x->d[1]; m = d->mask; if (d->f == F_NULL) break; a = s3_src(x->s[0], m, 2); b = s3_src(x->s[1], m, 2); OUT(N_MUL, a, b); break; }
        case INEG: A(2); VAL(n3(a)); break;
        case DIV: { B2(1); s3_each(x, N_RCP, b, m, &r); if (isf(x->s[0], 1)) { VAL(r); break; } A(1); OUT(N_MUL, a, r); break; }
        case RCP: case RSQ: case EXP: case LOG: A(1); s3_each(x, op == RCP ? N_RCP : op == RSQ ? N_RSQ : op == EXP ? N_EXP : N_LOG, a, m, &r); VAL(r); break;
        case SQRT: { A(1); s3_each(x, N_RSQ, a, m, &r); Op u; s3_each(x, N_RCP, r, m, &u); VAL(u); break; }
        case MIN: case MAX: case IMIN: case IMAX: case UMIN: case UMAX: { int t = op == MIN || op == MAX ? 1 : 2; A(t); B2(t); OUT(op == MIN || op == IMIN || op == UMIN ? N_MIN : N_MAX, a, b); break; }
        case FRC: A(1); OUT(N_FRC, a); break; case ROUND_NI: A(1); VAL(s3_floor(a, m)); break; case ROUND_PI: A(1); OUT(N_ADD, a, L3(N_FRC, m, n3(a))); break; case ROUND_NE: A(1); VAL(s3_floor(L3(N_ADD, m, a, immf(.5f)), m)); break;
        case ROUND_Z: case FTOI: case FTOU: { A(1); Op p = L3(N_MOV, m, abs3(a, m)), f = s3_floor(p, m); if (!s3->vs) OUT(N_CMP, a, f, n3(f)); else { Op g = L3(N_SGE, m, a, immf(0)); OUT(N_MUL, f, L3(N_MAD, m, g, immf(2), immf(-1))); } break; }
        case ITOF: case UTOF: A(2); VAL(a); break;
        case ISHL: { if (x->s[1].f != F_IMM) err(x->at, 3535, "variable bit shifts are not supported on this target"); A(2); b = x->s[1]; for (int q = 0; q < 4; q++) b.im[q] = fu(ldexpf(1, (int)(b.im[q] & 31))); OUT(N_MUL, a, b); break; }
        case ISHR: case USHR: { if (x->s[1].f != F_IMM) err(x->at, 3535, "variable bit shifts are not supported on this target"); A(2); b = x->s[1]; for (int q = 0; q < 4; q++) b.im[q] = fu(ldexpf(1, -(int)(b.im[q] & 31))); VAL(s3_floor(L3(N_MUL, m, a, b), m)); break; }
        case DP2: { A(1); B2(1); if (!s3->vs) { OUT(N_DP2ADD, a, b, immf(0)); break; } r = L3(N_MUL, 3, a, b); OUT(N_ADD, pick(r, 0), pick(r, 1)); break; }
        case DP2 + 1: A(1); B2(1); OUT(N_DP3, a, b); break; case DP2 + 2: A(1); B2(1); OUT(N_DP4, a, b); break;
        case LT: case GE: case EQ: case NE: A(1); B2(1); VAL(test3(op, a, b, m)); break;
        case ILT: case IGE: case ULT: case UGE: A(2); B2(2); VAL(test3(op, a, b, m)); break;
        case IEQ: case INE: { int t = s3_ty_of(&x->s[0], m) == 3 || s3_ty_of(&x->s[1], m) == 3 ? 3 : 2; A(t); B2(t); if (t == 3 && op == INE && zero3(&b, m)) { VAL(a); break; } VAL(test3(op, a, b, m)); break; }
        case NOT: if (s3_ty_of(&x->s[0], m) != 3) err(x->at, 3535, "bitwise operations are not supported on this target"); A(3); OUT(N_ADD, immf(1), n3(a)); break;
        case AND: case OR: case XOR: {
            int ta = s3_ty_of(&x->s[0], m), tb = s3_ty_of(&x->s[1], m); if (x->s[0].f == F_IMM) { ta = imm_kind(&x->s[0], m); if (!ta) ta = 3; } if (x->s[1].f == F_IMM) { tb = imm_kind(&x->s[1], m); if (!tb) tb = 3; }
            if (op == AND && ta != 3 && tb == 3) { A(ta ? ta : 1); B2(3); VAL(sel3(b, a, immf(0), m)); break; } if (op == AND && ta == 3 && tb != 3) { A(3); B2(tb ? tb : 1); if (isf(b, 1)) { VAL(a); break; } VAL(sel3(a, b, immf(0), m)); break; }
            if (ta != 3 || tb != 3) err(x->at, 3535, "bitwise operations are not supported on this target");
            A(3); B2(3); if (op == AND) OUT(N_MUL, a, b); else if (op == OR) OUT(N_MAX, a, b); else VAL(test3(NE, a, b, m)); break;
        }
        case MOVC: {
            int t = d->f == F_TEMP ? s3->ty[d->i * 4 + __builtin_ctz((u32)m)] : 1; if (!t) t = 1; Op p, q; Ins *w = s3->vs ? NULL : s3_cmp_of(&x->s[0], m, &p, &q, i); B2(t); C3(t);
            if (w) { VAL(sel3_ps(w->op, p, q, b, c, m)); break; }
            bool bl = s3_ty_of(&x->s[0], m) == 3; A(3); if (!bl) a = test3(NE, a, immf(0), m); VAL(sel3(a, b, c, m)); break;
        }
        case SINCOS: {
            int mm = (x->d[0].f == F_NULL ? 0 : x->d[0].mask) | (x->d[1].f == F_NULL ? 0 : x->d[1].mask); a = s3_src(x->s[0], mm, 1); a = L3(N_MAD, mm, a, immf(0.159154943f), immf(.5f)); a = L3(N_FRC, mm, a); a = L3(N_MAD, mm, a, immf(6.28318548f), immf(-3.14159274f));
            Op sn = s3_t(4), cs = s3_t(4); for (int q = 0; q < 4; q++) if (mm >> q & 1) { Op u = s3_t(4); Op k[3] = { pick(a, q), imm4(fu(-1.5500992e-006f), fu(-2.1701389e-005f), fu(0.0026041667f), fu(0.00026041668f)), imm4(fu(-0.020833334f), fu(-0.125f), fu(1.0f), fu(0.5f)) }; s3_e(N_SINCOS, u, 3, cc->major < 3 ? 3 : 1, k); E3(N_MOV, cs, 1 << q, pick(u, 0)); E3(N_MOV, sn, 1 << q, pick(u, 1)); }
            if (x->d[0].f != F_NULL) s3_put(&x->d[0], x->d[0].mask, false, sn, 0, 0, NULL);
            if (x->d[1].f != F_NULL) s3_put(&x->d[1], x->d[1].mask, false, cs, 0, 0, NULL);
            break;
        }
        case DERIV_RTX: case DERIV_RTY: if (cc->major < 3 && !cc->minor) err(x->at, 3570, "ddx and ddy need ps_2_a or ps_3_0"); A(1); OUT(op == DERIV_RTX ? N_DSX : N_DSY, a); break;
        case SAMPLE: case SAMPLE_L: case SAMPLE_B: case SAMPLE_D: s3_tex(x, op); break;
        case DISCARD: { a = s3_cond(x, 0, i); int e = s3_eff(); if (e >= 0) a = pick(L3(N_MUL, 1, a, pick(opn(F_TEMP, e), 0)), 0); r = L3(N_MOV, 15, n3(a)); E3(N_TEXKILL, none, 0, r); break; }
        case IF_: {
            int end = s3_end(i, hi), n = 0; bool loop = false, tex = false, brk = false; for (int k = i + 1; k < end; k++) if (!cc->ins[k].dead) { n++; if (cc->ins[k].op == LOOP && !s3_once(k, s3_end(k, hi))) loop = true; if (cc->ins[k].op == SAMPLE || cc->ins[k].op == SAMPLE_B || cc->ins[k].op == DERIV_RTX || cc->ins[k].op == DERIV_RTY) tex = true; if (cc->ins[k].op == BREAK || cc->ins[k].op == BREAKC) brk = true; } (void)brk;
            if (s3->n >= 90) err(x->at, 3511, "nesting too deep");
            if (cc->major < 3 || (!loop && (n <= 16 || tex))) { a = s3_cond(x, 0, i); Op t = s3_t(1); E3(N_MOV, t, 1, a); s3->lv[s3->n++] = (S3Lv){ .kind = 0, .slot = t.i }; s3_dirty(); }
            else { int e = s3_eff(); if (e >= 0) { a = pick(L3(N_MUL, 1, s3_cond(x, 0, i), pick(opn(F_TEMP, e), 0)), 0); s3_e(N_IFC, none, 0, 2, (Op[]){ a, fneg(a) })->ctl = C_NE; } else s3_branch(N_IFC, x, i); s3->lv[s3->n++] = (S3Lv){ .kind = 3, .slot = e }; }
            break;
        }
        case ELSE: { S3Lv *l = &s3->lv[s3->n - 1]; if (l->kind == 3) { if (l->slot >= 0) err(x->at, 3511, "unable to flatten this branch on this target"); E3(N_ELSE, none, 0, none)->ns = 0; s3->rel = -1; break; } cc->blk = cc->bpar[x->blk]; Op t = s3_t(1); E3(N_ADD, t, 1, immf(1), n3(pick(opn(F_TEMP, l->slot), 0))); l->slot = t.i; s3_dirty(); break; }
        case ENDIF: { S3Lv *l = &s3->lv[--s3->n]; if (l->kind == 3) E3(N_ENDIF, none, 0, none)->ns = 0; s3_dirty(); break; }
        case LOOP: {
            int end = s3_end(i, hi); if (s3->n >= 90) err(x->at, 3511, "nesting too deep");
            if (s3_once(i, end)) { Op t = s3_t(1); cc->slot[t.i].var = true; E3(N_MOV, t, 1, immf(1)); s3->lv[s3->n++] = (S3Lv){ .kind = 1, .slot = t.i }; break; }
            if (cc->major < 3) err(x->at, 3511, "unable to unroll loop, which is required on this target"); if (s3_eff() >= 0) err(x->at, 3511, "loop inside a flattened branch is not supported on this target");
            s3->rep = true; E3(N_REP, none, 0, none)->ns = 0; s3->lv[s3->n++] = (S3Lv){ .kind = 2 }; break;
        }
        case ENDLOOP: { S3Lv *l = &s3->lv[--s3->n]; if (l->kind == 2) E3(N_ENDREP, none, 0, none)->ns = 0; s3_dirty(); break; }
        case BREAK: case BREAKC: {
            int k = s3->n - 1; while (k >= 0 && s3->lv[k].kind != 1 && s3->lv[k].kind != 2) k--; if (k < 0) break; int e = s3_eff();
            if (s3->lv[k].kind == 2) { if (op == BREAKC && e < 0) { s3_branch(N_BREAKC, x, i); break; } if (op == BREAK && e < 0) { E3(N_BREAK, none, 0, none)->ns = 0; break; } a = op == BREAKC ? s3_cond(x, 0, i) : immf(1); a = pick(L3(N_MUL, 1, a, pick(opn(F_TEMP, e), 0)), 0); s3_e(N_BREAKC, none, 0, 2, (Op[]){ a, fneg(a) })->ctl = C_NE; break; }
            int nx = i + 1; while (nx < hi && cc->ins[nx].dead) nx++; if (op == BREAK && nx < hi && cc->ins[nx].op == ENDLOOP) break;
            a = op == BREAKC ? s3_cond(x, 0, i) : immf(1); if (e >= 0) a = L3(N_MUL, 1, pick(a, 0), pick(opn(F_TEMP, e), 0)); Op al_ = opn(F_TEMP, s3->lv[k].slot); E3(N_MUL, al_, 1, pick(al_, 0), L3(N_ADD, 1, immf(1), n3(pick(a, 0)))); s3->lv[k].broke = true; s3_dirty(); break;
        }
        case CONTINUE: err(x->at, 3511, "'continue' in a loop that cannot be unrolled is not supported on this target");
        case RET: break;
        default: err(x->at, 3000, "this operation (%d) needs shader model 4 or later", op);
        }
        if (op == IF_ || op == ELSE || op == ENDIF || op == LOOP || op == ENDLOOP) s3->rel = -1;
    }
}
// ---- token SM2/SM3 ----
typedef struct { Buf b; float lit[256][4]; u8 have[256]; int nlit, base; u16 regof[64][256]; int creg[512]; } S3Out;
static int usage_of(const char *n) { static const char *const u[] = { "POSITION", "BLENDWEIGHT", "BLENDINDICES", "NORMAL", "PSIZE", "TEXCOORD", "TANGENT", "BINORMAL", "TESSFACTOR", "POSITIONT", "COLOR", "FOG", "DEPTH", "SAMPLE" }; for (size_t i = 0; i < COUNT(u); i++) if (strlen(n) == strlen(u[i]) && ieq(n, u[i], strlen(n))) return (int)i; return -1; }
static u32 rtok(u32 type, u32 num) { return 1u << 31 | (type & 7) << 28 | (type >> 3 & 3) << 11 | (num & 0x7ff); }
static void in_reg(const Sig *s, u32 *type, u32 *num) {
    if (s->sys == 201 || s->sys == 202) { *type = 17; *num = s->sys == 202; return; }
    *type = 1; *num = (u32)s->reg; if (cc->kind == SH_PS && cc->major < 3) { int u = usage_of(s->name); *num = (u32)s->idx; *type = u == 5 ? 3 : 1; }
}
static void out_reg(const Op *o, u32 *type, u32 *num) {
    if (o->f == F_SPEC) { if (o->i == 100) { *type = 3; *num = 0; return; } *type = 9; *num = 0; return; }
    Sig *s = &cc->out[o->i]; if (cc->kind == SH_PS) { *type = 8; *num = (u32)s->idx; return; }
    if (cc->major >= 3) { *type = 6; *num = (u32)s->reg; return; }
    int u = usage_of(s->name); *num = (u32)s->idx; if (u == 0) { *type = 4; *num = 0; } else if (u == 11) { *type = 4; *num = 1; } else if (u == 4) { *type = 4; *num = 2; } else if (u == 10) *type = 5; else if (u == 5) *type = 6; else err(cc->where, 4502, "output semantic '%s' needs vs_3_0", s->name);
}
static int s3_litreg(S3Out *t, Op *o, int need) { // tìm hoặc thêm hằng số; đổi swizzle của o cho đúng
    for (int g = 0; g < 2; g++) for (int r = 0; r < 256; r++) {
        if (r >= t->nlit) { if (!g) break; if (r >= 224) err(cc->where, 4510, "too many literal constants"); t->nlit = r + 1; }
        u8 have = t->have[r]; float v[4]; memcpy(v, t->lit[r], 16); u8 sw[4] = { 0 }; bool ok = true;
        for (int q = 0; q < 4 && ok; q++) { if (!(need >> q & 1)) continue; int hit = -1; for (int k = 0; k < 4; k++) if (have >> k & 1 && !memcmp(&v[k], &o->im[q], 4)) hit = k; if (hit < 0 && g) for (int k = 0; k < 4 && hit < 0; k++) if (!(have >> k & 1)) { have |= (u8)(1 << k); memcpy(&v[k], &o->im[q], 4); hit = k; } if (hit < 0) ok = false; else sw[q] = (u8)hit; }
        if (!ok) continue; memcpy(t->lit[r], v, 16); t->have[r] = have; memcpy(o->sw, sw, 4); return r;
    }
    return 0;
}
static int s3_const(S3Out *t, const Op *o) { Cb *b = cc->cbs[o->i]; for (int i = 0; i < b->n; i++) { Var *v = b->v[i]; int s = v->off / 16, e = (v->off + cb_size(v->t) + 15) / 16; if (o->j >= s && o->j < e) return t->regof[o->i][i < 256 ? i : 255] + o->j - s; } return 0; }
static void s3_src_tok(S3Out *t, const int *reg, Op o, int need, bool scalar) {
    u32 type = 0, num = 0; bool rel = false; int f = need ? __builtin_ctz((u32)need) : 0; if (scalar) need = 1, f = 0;
    if (o.f == F_IMM) { bool nz = false; Op w = o; for (int q = 0; q < 4; q++) if (!(need >> q & 1)) w.im[q] = w.im[f]; (void)nz; for (int q = 0; q < 4; q++) if (w.im[q] == 0x80000000u) w.im[q] = 0; num = (u32)(t->base + s3_litreg(t, &w, need)); type = 2; o = w; o.neg = o.abs = false; }
    else if (o.f == F_TEMP) num = (u32)(reg[o.i] < 0 ? 0 : reg[o.i]); else if (o.f == F_CB) { type = 2; num = (u32)s3_const(t, &o); rel = o.rel >= 0; } else if (o.f == F_ICB) { type = 2; num = (u32)(s3->icb_at + o.j); rel = o.rel >= 0; }
    else if (o.f == F_IN) in_reg(&cc->in[o.i], &type, &num); else if (o.f == F_SAMP) { type = 10; num = (u32)(res_of(&o)->reg + o.j); need = 15; }
    u32 sw = 0; for (int q = 0; q < 4; q++) sw |= (u32)o.sw[need >> q & 1 ? q : f] << (2 * q); if (o.f == F_SAMP) sw = 0xe4;
    buf_u32(&t->b, rtok(type, num) | sw << 16 | (u32)(o.abs ? (o.neg ? 12 : 11) : o.neg ? 1 : 0) << 24 | (rel ? 1u << 13 : 0)); if (rel) buf_u32(&t->b, rtok(3, 0));
}
static void s3_encode(S3Out *t, const int *reg, int lo, int hi) {
    for (int i = lo; i < hi; i++) {
        Ins *x = &cc->ins[i]; if (x->dead) continue; cc->where = x->at; size_t at = t->b.n; int op = x->op - 512; if (op < 0 || op > 95) err(x->at, 3000, "internal opcode"); buf_u32(&t->b, 0);
        if (x->op == N_REP) buf_u32(&t->b, rtok(7, 0) | 0xe4u << 16);
        if (x->nd) { Op *d = &x->d[0]; u32 ty = 0, n = 0; if (d->f == F_TEMP) n = (u32)(reg[d->i] < 0 ? 0 : reg[d->i]); else out_reg(d, &ty, &n); buf_u32(&t->b, rtok(ty, n) | (u32)d->mask << 16 | (x->sat ? 1u << 20 : 0)); }
        if (x->op == N_TEXKILL) { buf_u32(&t->b, rtok(0, (u32)(reg[x->s[0].i] < 0 ? 0 : reg[x->s[0].i])) | 15u << 16); }
        else for (int k = 0; k < x->ns; k++) { int nm = s3_need(x, k); bool sc = nm == 1 && (x->op == N_RCP || x->op == N_RSQ || x->op == N_EXP || x->op == N_LOG || x->op == N_IFC || x->op == N_BREAKC || x->op == N_MOVA || x->op == N_SINCOS || x->op == N_DP2ADD); s3_src_tok(t, reg, x->s[k], nm, sc); }
        u32 h = (u32)op | x->ctl << 16 | (u32)((t->b.n - at) / 4 - 1) << 24; memcpy(t->b.s + at, &h, 4);
    }
}
static u32 ct_type(Rd *r, const Type *t) {
    int el = 1; const Type *e = t; while (e->k == K_ARR) { el *= e->count; e = e->el; } u32 mem = 0; int nf = 0;
    if (e->k == K_STRUCT) { nf = e->nf; u32 *m = al(8 * (size_t)(nf + 1)); for (int i = 0; i < nf; i++) { m[i * 2] = rd_str(r, e->f[i].name); align4(&r->b); m[i * 2 + 1] = ct_type(r, e->f[i].t); } align4(&r->b); mem = (u32)r->b.n; buf_put(&r->b, m, 8 * (size_t)nf); }
    static const u8 vt[] = { 1, 2, 2, 3 }; u32 cls, ty; int rows = 1, cols = 1;
    if (e->k == K_STRUCT) { cls = 5; ty = 0; cols = comps(e); } else if (e->k == K_OBJ) { cls = 4; ty = 10; } else { cls = e->sh == 0 ? 0 : e->sh == 1 ? 1 : e->rowm ? 2 : 3; ty = vt[e->base]; rows = e->r; cols = e->c; }
    align4(&r->b); u32 at = (u32)r->b.n; buf_u32(&r->b, cls | ty << 16); buf_u32(&r->b, (u32)rows | (u32)cols << 16); buf_u32(&r->b, (u32)el | (u32)nf << 16); buf_u32(&r->b, mem); return at;
}
static void s3_ctab(Buf *out, S3Out *t, const char *target) {
    typedef struct { const char *name; u32 set, reg, cnt; const Type *t; Var *v; } Row; Row *row = al(sizeof(Row) * 1100); int n = 0;
    for (int b = 0; b < cc->ncb; b++) for (int i = 0; i < cc->cbs[b]->n && i < 256; i++) { Var *v = cc->cbs[b]->v[i]; if (v->used && n < 1000) row[n++] = (Row){ v->name, 2, t->regof[b][i], (u32)(cb_size(v->t) + 15) / 16, v->t, v }; }
    for (int i = 0; i < 256 && res_tab[i]; i++) { Var *v = res_tab[i]; if (v->used && res_class(v) == 2) row[n++] = (Row){ v->name, 3, (u32)v->reg, (u32)v->count, v->t, v }; }
    for (int i = 1; i < n; i++) for (int j = i; j > 0 && strcmp(row[j].name, row[j - 1].name) < 0; j--) { Row x = row[j]; row[j] = row[j - 1]; row[j - 1] = x; }
    Rd *r = al(sizeof(Rd)); buf_put(&r->b, NULL, 28 + 20 * (size_t)n); u32 *inf = al(20 * (size_t)n + 4);
    for (int i = 0; i < n; i++) {
        inf[i * 5] = rd_str(r, row[i].name); inf[i * 5 + 1] = row[i].set | row[i].reg << 16; inf[i * 5 + 2] = row[i].cnt; inf[i * 5 + 3] = ct_type(r, row[i].t); 
        if (row[i].set == 3) { Type *o = obj_of(row[i].v->pair ? row[i].v->pair : row[i].v); u16 ty = o->ob == O_1D ? 11 : o->ob == O_3D ? 13 : o->ob == O_CUBE ? 14 : 12; memcpy(r->b.s + inf[i * 5 + 3] + 2, &ty, 2); }
        else if (row[i].v->init) { u32 z = row[i].cnt * 16; u8 *d = al(z + 16); cb_default(d, (int)z, row[i].t, 0, row[i].v->init); const Type *e = row[i].t; while (e->k == K_ARR) e = e->el; if (e->k == K_NUM && e->base != B_FLOAT) for (u32 q = 0; q < z / 4; q++) { u32 u; memcpy(&u, d + q * 4, 4); float f = e->base == B_BOOL ? (u ? 1.f : 0.f) : (float)(i32)u; memcpy(d + q * 4, &f, 4); } align4(&r->b); inf[i * 5 + 4] = (u32)r->b.n; buf_put(&r->b, d, z); }
    }
    u32 cr = rd_str(r, "Vigil HLSL Shader Compiler 1.0"), tg = rd_str(r, target); align4(&r->b); u32 h[7] = { 28, cr, (cc->kind == SH_VS ? 0xfffe0000u : 0xffff0000u) | (u32)cc->major << 8 | (u32)cc->minor, (u32)n, 28, cc->flags & 0xffff, tg }; memcpy(r->b.s, h, 28); memcpy(r->b.s + 28, inf, 20 * (size_t)n);
    if (r->b.n / 4 + 1 < 0x8000) { buf_u32(out, 0xfffe | (u32)(r->b.n / 4 + 1) << 16); buf_put(out, "CTAB", 4); buf_put(out, r->b.s, r->b.n); } free(r->b.s);
}
static __thread u32 s3_instr;
static void s3_body(Func *f, const char *target, Buf *out) {
    s3 = al(sizeof(S3)); s3->vs = cc->kind == SH_VS; gen_entry(f, false); int hi = cc->ni; optimize(0, hi); s3_lower(0, hi); int end = cc->ni; for (int i = 0; i < cc->ns; i++) cc->slot[i].dyn = false; 
    for (int i = 0; i < cc->nin; i++) cc->in[i].used = 0;
    optimize(hi, end); mark_used(hi, end); bind_slots();
    S3Out *t = al(sizeof(S3Out)); int lim = cc->kind == SH_VS ? 256 : cc->major < 3 ? 32 : 224; u8 busy[2048] = { 0 }; int top = 0;
    for (int pass = 0; pass < 2; pass++) for (int b = 0; b < cc->ncb; b++) for (int i = 0; i < cc->cbs[b]->n; i++) { // register(c#) trước, còn lại lấy chỗ trống
        Cb *cb = cc->cbs[b]; Var *v = cb->v[i]; if (!v->used) continue; if (i >= 256) err(v->at, 4510, "too many constants"); int n = (cb_size(v->t) + 15) / 16; bool fix = v->reg >= 0; if (fix == !!pass) continue; int r = fix ? v->reg : 0;
        if (!fix) for (;; r++) { int k = 0; while (k < n && r + k < 2048 && !busy[r + k]) k++; if (k == n || r + n > 1024) break; }
        if (r + n > 1024) err(v->at, 4510, "maximum constant register index exceeded"); for (int k = 0; k < n; k++) busy[r + k] = 1; if (r + n > top) top = r + n; t->regof[b][i] = (u16)r;
    }
    int *reg = al(sizeof(int) * (size_t)(cc->ns + 1)), *xid = al(sizeof(int) * (size_t)(cc->ns + 1)), nx; for (int i = 0; i < cc->ns; i++) xid[i] = -1; int nr = alloc_regs(hi, end, reg, xid, &nx); if (nr > 32) err(f->at, 4505, "maximum temp register index exceeded");
    int gap = 0; if (s3->icb) { s3->icb_at = top; top += cc->nicb; gap = cc->nicb; } t->base = top; s3_encode(t, reg, hi, end); if (top + t->nlit > (lim > 224 ? 256 : lim > 32 ? 224 : 64)) err(f->at, 4510, "maximum constant register index exceeded");
    buf_u32(out, (cc->kind == SH_VS ? 0xfffe0000u : 0xffff0000u) | (u32)cc->major << 8 | (u32)cc->minor); s3_ctab(out, t, target);
    for (int i = 0; i < gap; i++) { Op v = icb_imm(i); buf_u32(out, 81 | 5u << 24); buf_u32(out, rtok(2, (u32)(s3->icb_at + i)) | 15u << 16); buf_put(out, v.im, 16); }
    for (int i = 0; i < t->nlit; i++) { buf_u32(out, 81 | 5u << 24); buf_u32(out, rtok(2, (u32)(t->base + i)) | 15u << 16); buf_put(out, t->lit[i], 16); }
    if (s3->rep) { static const i32 v[4] = { 255, 0, 0, 0 }; buf_u32(out, 48 | 5u << 24); buf_u32(out, rtok(7, 0) | 15u << 16); buf_put(out, v, 16); }
    for (int i = 0; i < cc->nin; i++) { Sig *s = &cc->in[i]; if (!s->used) continue; u32 ty, n; in_reg(s, &ty, &n); bool misc = ty == 17; int u = misc ? 0 : usage_of(s->name); if (u < 0) err(f->at, 4502, "input semantic '%s' is not supported on this target", s->name); bool two = cc->kind == SH_PS && cc->major < 3; if (two && u != 5 && u != 10) err(f->at, 4502, "input semantic '%s' needs ps_3_0", s->name); buf_u32(out, 31 | 2u << 24); buf_u32(out, 1u << 31 | (misc || two ? 0 : (u32)u | (u32)s->idx << 16)); buf_u32(out, rtok(ty, n) | (u32)(two ? s->used : cc->kind == SH_VS ? 15 : s->used) << 16); }
    if (cc->kind == SH_VS && cc->major >= 3) for (int i = 0; i < cc->nout; i++) { Sig *s = &cc->out[i]; int u = usage_of(s->name); if (u < 0) err(f->at, 4502, "output semantic '%s' is not supported on this target", s->name); buf_u32(out, 31 | 2u << 24); buf_u32(out, 1u << 31 | (u32)u | (u32)s->idx << 16); buf_u32(out, rtok(6, (u32)s->reg) | (u32)s->mask << 16); }
    for (int i = 0; i < 256 && res_tab[i]; i++) { Var *v = res_tab[i]; if (!v->used || res_class(v) != 2) continue; Type *o = obj_of(v->pair ? v->pair : v); u32 ty = o->ob == O_3D ? 4 : o->ob == O_CUBE ? 3 : 2; for (int k = 0; k < v->count; k++) { buf_u32(out, 31 | 2u << 24); buf_u32(out, 1u << 31 | ty << 27); buf_u32(out, rtok(10, (u32)(v->reg + k)) | 15u << 16); } }
    s3_instr = 0; for (int i = hi; i < end; i++) if (!cc->ins[i].dead) s3_instr++;
    buf_put(out, t->b.s, t->b.n); free(t->b.s); buf_u32(out, 0xffff);
}

// ======== biên dịch ========
static void globals_reset(void) { memset(res_tab, 0, sizeof res_tab); memset(cb_max, 0, sizeof cb_max); memset(cb_dyn, 0, sizeof cb_dyn); }
static bool parse_target(const char *t) {
    static const struct { const char *n; int k; } ks[] = { { "vs", SH_VS }, { "ps", SH_PS }, { "cs", SH_CS }, { "gs", SH_GS }, { "hs", SH_HS }, { "ds", SH_DS } }; int hit = 0;
    if (!t || strlen(t) < 6 || t[2] != '_') return false;
    for (size_t i = 0; i < COUNT(ks); i++) if (!strncmp(t, ks[i].n, 2)) { cc->kind = ks[i].k; hit = 1; }
    cc->major = t[3] - '0'; cc->minor = t[5] - '0'; if (t[4] != '_' || !hit) return false;
    if (cc->major < 4) { if (cc->major < 1 || (cc->kind != SH_VS && cc->kind != SH_PS)) return false; if (cc->major == 1) { cc->major = 2; cc->minor = 0; } if (t[5] == 'a' || t[5] == 'b' || t[5] == 'x') cc->minor = 1; else if (t[5] == 's') cc->minor = 0; return cc->minor == 0 || (cc->major == 2 && cc->minor == 1); } /* đời 1.x dịch ra 2.0 */ if (strstr(t, "level_9")) cc->compat = true; if (cc->flags & 1u << 12) cc->compat = true;
    if (cc->major == 4 && cc->minor > 1) return false; if (cc->major == 5 && cc->minor > 1) return false;
    if (cc->major == 5 && (cc->minor < 0 || t[6])) return false;
    return cc->major >= 2 && cc->major <= 5;
}
static void shader_body(Tb *t, Func *f, const Attr *a);
static __thread const char *uargs; // giá trị cho các tham số uniform của hàm chính, dạng chữ
static void compile(const char *src, size_t len, const char *file, const char *entry, const char *target, Buf *shex, Tb *t) {
    cc->main_file = file; src_push(src, len, file, file, NULL); preprocess(); (void)target;
    for (int i = 0; i < 1; i++) cc->rowm = !!(cc->flags & 8);
    cc->blk = 0; cc->bpar = NULL; block_in(); Attr hit = { 0 }; cc->at = 0; cc->scope = 0;
    while (tk()->k != TK_EOF) { Attr a = { 0 }; global_decl(&a); if (a.f && a.f->body && !strcmp(a.f->name, entry)) { if (hit.f == a.f && !a.group[0]) continue; hit = a; } }
    if (!hit.f) { cc->where = NULL; Tok z = { .file = NULL }; err(&z, 3501, "'%s': entrypoint not found", entry); }
    if (uargs && *uargs) { cc->tok = NULL; cc->nt = cc->ct = cc->at = 0; src_push(uargs, strlen(uargs), file, file, NULL); preprocess(); for (int k = 0; tk()->k != TK_EOF; k++) { Expr *e = assign_expr(); while (k < hit.f->n && !hit.f->p[k]->is_static) k++; if (k < hit.f->n) { hit.f->p[k]->init = mk_cast(e, hit.f->p[k]->t, false); hit.f->p[k]->counter = true; } if (!eat(',')) break; } }
    if (cc->major < 4) { s3_body(hit.f, target, shex); return; }
    memcpy(cc->group, hit.group, 12); cc->early = hit.early; cc->gs_max = hit.maxv; cc->gs_inst = hit.inst; if (cc->kind == SH_CS && !cc->group[0]) err(hit.f->at, 3659, "'%s': compute shaders must have the numthreads attribute", entry);
    shader_body(t, hit.f, &hit); static const u8 vk[] = { [SH_PS] = 0, [SH_VS] = 1, [SH_GS] = 2, [SH_HS] = 3, [SH_DS] = 4, [SH_CS] = 5 };
    buf_u32(shex, (u32)vk[cc->kind] << 16 | (u32)cc->major << 4 | (u32)cc->minor); buf_u32(shex, (u32)t->n + 2); buf_put(shex, t->w, (size_t)t->n * 4);
}
static int phase_code(Tb *t, int lo, int hi, Ra *ra, int *nx) { (void)t; for (int i = 0; i < cc->ns; i++) ra->xid[i] = -1; int nr = alloc_regs(lo, hi, ra->reg, ra->xid, nx); if (nr > 4096) err(cc->where, 4510, "maximum temp register index exceeded"); return nr; }
static int pick_name(const Tok *at, const char *what, const char *v, const char *const *l, int n) { for (int i = 0; i < n; i++) if (v && !strcmp(v, l[i])) return i + 1; err(at, 3000, "attribute '%s' is missing or has an invalid value", what); }
static void hull_body(Tb *t, Func *f, const Attr *a) {
    static const char *const dom[] = { "isoline", "tri", "quad" }, *const par[] = { "integer", "pow2", "fractional_odd", "fractional_even" }, *const top[] = { "point", "line", "triangle_cw", "triangle_ccw" };
    int d = pick_name(f->at, "domain", a->domain, dom, 3), p = pick_name(f->at, "partitioning", a->part, par, 4), o = pick_name(f->at, "outputtopology", a->topo, top, 4); Func *pf = NULL;
    for (Sym *s = a->pcf ? sym_get(a->pcf, strlen(a->pcf)) : NULL; s && s->kind == SY_FUNC; s = NULL) for (Func *q = s->p; q; q = q->next) if (q->body) pf = q;
    if (!pf) err(f->at, 3000, "patch constant function '%s' not found", a->pcf ? a->pcf : ""); if (a->cps > 32) err(f->at, 3000, "outputcontrolpoints must be at most 32");
    gen_entry(f, false); int h1 = cc->ni; optimize(0, h1); mark_used(0, h1); u8 *u1 = al((size_t)cc->nin + 1); for (int i = 0; i < cc->nin; i++) { u1[i] = cc->in[i].used; cc->in[i].used = 0; }
    gen_entry(pf, true); int h2 = cc->ni; optimize(h1, h2); hs_track = al((size_t)cc->nout + 1); mark_used(h1, h2); u8 *tr = hs_track; hs_track = NULL; bind_slots(); u8 *u2 = al((size_t)cc->nin + 1); for (int i = 0; i < cc->nin; i++) u2[i] = cc->in[i].used;
    w32(t, 113 | 1u << 24); w32(t, 147 | cc->icps << 11 | 1u << 24); w32(t, 148 | a->cps << 11 | 1u << 24); w32(t, 149 | (u32)d << 11 | 1u << 24); w32(t, 150 | (u32)p << 11 | 1u << 24); w32(t, 151 | (u32)o << 11 | 1u << 24); if (a->maxtess > 0) DCL(152, fu(a->maxtess)); dcl_common(t);
    Ra ra = { al(sizeof(int) * (size_t)(cc->ns + 1)), al(sizeof(int) * (size_t)(cc->ns + 1)) }; int nx, nr = phase_code(t, 0, h1, &ra, &nx);
    cc->phase = 0; w32(t, 114 | 1u << 24); for (int i = 0; i < cc->nin; i++) cc->in[i].used = u1[i]; dcl_sig(t, cc->in, cc->nin, false, (int)cc->icps, 1); dcl_sig(t, cc->out, cc->nout, true, 0, 2); dcl_temps(t, nr, &ra, nx); encode(t, 0, h1, &ra);
    nr = phase_code(t, h1, h2, &ra, &nx); cc->phase = 1; w32(t, 115 | 1u << 24); for (int i = 0; i < cc->nin; i++) cc->in[i].used = u2[i]; dcl_sig(t, cc->in, cc->nin, false, (int)cc->icps, 25);
    for (int i = 0; i < cc->nout; i++) if (tr[i]) DCL(95, 2u | (u32)tr[i] << 4 | 26u << 12 | 2u << 20, a->cps, (u32)cc->out[i].reg);
    dcl_sig(t, cc->pc, cc->npc, true, 0, 2); dcl_temps(t, nr, &ra, nx); encode(t, h1, h2, &ra); for (int i = 0; i < cc->nin; i++) cc->in[i].used |= u1[i];
    t->stat[30] = (int)a->cps; t->stat[31] = o; t->stat[32] = p; t->stat[33] = d;
}
static void shader_body(Tb *t, Func *f, const Attr *a) {
    cc->domain = a->domain; if (cc->kind == SH_HS) { hull_body(t, f, a); return; }
    gen_entry(f, false); int hi = cc->ni; optimize(0, hi); mark_used(0, hi); bind_slots();
    Ra ra = { al(sizeof(int) * (size_t)(cc->ns + 1)), al(sizeof(int) * (size_t)(cc->ns + 1)) }; for (int i = 0; i < cc->ns; i++) ra.xid[i] = -1; int nx, nr = alloc_regs(0, hi, ra.reg, ra.xid, &nx); if (nr > 4096) err(f->at, 4510, "maximum temp register index exceeded");
    if (cc->kind == SH_DS) { static const char *const dom[] = { "isoline", "tri", "quad" }; int d = pick_name(f->at, "domain", a->domain, dom, 3); w32(t, 147 | cc->icps << 11 | 1u << 24); w32(t, 149 | (u32)d << 11 | 1u << 24); t->stat[33] = d; t->stat[30] = (int)cc->icps; }
    dcl_common(t); if (cc->kind == SH_DS) { for (int i = 0; i < cc->npc; i++) if (cc->pc[i].used) DCL(95, 2u | (u32)cc->pc[i].used << 4 | 27u << 12 | 1u << 20, (u32)cc->pc[i].reg); }
    dcl_sig(t, cc->in, cc->nin, false, cc->kind == SH_GS || cc->kind == SH_DS ? (int)cc->icps : 0, cc->kind == SH_DS ? 25 : 1);
    if (cc->kind == SH_GS) { if (!cc->gs_max || !en.ns) err(f->at, 3514, "'%s': geometry shader needs maxvertexcount and an output stream", f->name); dcl_temps(t, nr, &ra, nx); w32(t, 93 | cc->gs_prim << 11 | 1u << 24); for (int s = 0; s < en.ns; s++) { if (cc->major >= 5) DCL(143, 0x00110000, (u32)s); w32(t, 92 | cc->gs_top << 11 | 1u << 24); Sig *o = al(sizeof(Sig) * (size_t)(cc->nout + 1)); int n = 0; for (int i = 0; i < cc->nout; i++) if (cc->out[i].stream == s) o[n++] = cc->out[i]; dcl_sig(t, o, n, true, 0, 2); } if (cc->gs_inst > 1) DCL(206, cc->gs_inst); DCL(94, cc->gs_max); }
    else { dcl_sig(t, cc->out, cc->nout, true, 0, 2); dcl_temps(t, nr, &ra, nx); }
    if (cc->kind == SH_CS) DCL(155, cc->group[0], cc->group[1], cc->group[2]);
    encode(t, 0, hi, &ra); if (nr > t->stat[1]) t->stat[1] = nr;
}
typedef struct { const char *name, *def; } MacroIn; // D3D_SHADER_MACRO
static void lib_chunk(Buf *out);
static u32 run(const char *src, size_t len, const char *file0, const MacroIn *defs, void *inc, const char *entry, const char *target, u32 flags, bool only_pp, void **blob, size_t *size, char **msg) {
    if (blob) *blob = NULL; if (size) *size = 0; if (msg) *msg = NULL;
    Cc *old = cc, *me = calloc(1, sizeof(Cc)); if (!me) return E_OUTOFMEMORY;
    cc = me; cc->flags = flags; cc->inc = inc; volatile u32 hr = 0; globals_reset(); static __thread Chunk ch[8]; memset(ch, 0, sizeof ch); static __thread Buf text; memset(&text, 0, sizeof text);
    const char *volatile fv = file0 && *file0 ? file0 : "Shader@0x0"; int j = setjmp(cc->jb);
    if (!j) {
        const char *file = dupn(fv, strlen(fv)); static const char *const fixed[][2] = { { "__HLSL_VERSION", "2018" } }; (void)fixed;
        for (const MacroIn *d = defs; d && d->name; d++) { const char *v = d->def ? d->def : ""; Src s = { .p = dupn(v, strlen(v)), .file = file, .line = 1 }; s.end = s.p + strlen(v); s.ls = s.p; Macro *m = mac_new(d->name, strlen(d->name)); int cap = 0; for (;;) { Tok t = lex(&s); if (t.k == TK_EOF) break; if (t.k == TK_NL) continue; m->body = grow(m->body, m->nb, &cap, sizeof(Tok)); m->body[m->nb++] = t; } }
        if (only_pp) {
            cc->main_file = file; src_push(src, len, file, file, NULL); preprocess(); int line = 0; const char *f = NULL; buf_put(&text, "", 0);
            for (int i = 0; i < cc->nt; i++) { Tok *t = &cc->tok[i]; if (t->k == TK_EOF) break; if (t->s[0] == 1) { buf_fmt(&text, "\n#pragma pack_matrix(%s)\n", t->s[1] == 'R' ? "row_major" : "column_major"); line = -1; f = NULL; continue; } if (t->file != f || t->line < line || t->line > line + 8) { buf_fmt(&text, "%s#line %d \"%s\"\n", i ? "\n" : "", t->line, t->file); f = t->file; line = t->line; } else if (t->line > line) { while (line < t->line) { buf_str(&text, "\n"); line++; } } else if (i) buf_str(&text, " "); buf_put(&text, t->s, (size_t)t->n); }
            buf_str(&text, "\n"); *blob = text.s; *size = text.n + 1; text.s = NULL;
        } else {
            if (target && !strncmp(target, "lib_", 4)) { // thư viện: đọc và kiểm mọi hàm, ghi danh sách hàm xuất
                if (strcmp(target + 4, "5_0") && strcmp(target + 4, "4_0") && strcmp(target + 4, "4_1") && strncmp(target + 4, "4_0_level_9_", 12)) { Tok z = { 0 }; err_hr(INVALID_CALL, &z, 3506, "unrecognized compiler target '%s'", target); }
                cc->kind = SH_PS; cc->major = target[4] - '0'; cc->minor = target[6] - '0'; cc->rowm = !!(flags & 8); cc->main_file = file; src_push(src, len, file, file, NULL); preprocess(); cc->blk = 0; block_in(); while (tk()->k != TK_EOF) { Attr a = { 0 }; global_decl(&a); }
                strcpy(ch[0].tag, "LIBH"); lib_chunk(&ch[0].b); if (blob) { *blob = box(ch, 1, size); if (!*blob) hr = E_OUTOFMEMORY; } goto out;
            }
            if (!parse_target(target)) { Tok z = { 0 }; err_hr(INVALID_CALL, &z, 3506, "unrecognized compiler target '%s'", target ? target : ""); }
            Tb t = { 0 }; strcpy(ch[5].tag, "STAT"); compile(src, len, file, entry, target, &ch[4].b, &t); int n = 5; if (cc->major < 4) { if (blob) { *blob = ch[4].b.s; *size = ch[4].b.n; ch[4].b.s = NULL; } goto out; } strcpy(ch[4].tag, cc->major >= 5 ? "SHEX" : "SHDR");
            strcpy(ch[0].tag, "RDEF"); rdef(&ch[0].b); strcpy(ch[1].tag, "ISGN"); sig_chunk(&ch[1].b, cc->in, cc->nin, false, false); bool st = cc->kind == SH_GS && cc->major >= 5; strcpy(ch[2].tag, st ? "OSG5" : "OSGN"); sig_chunk(&ch[2].b, cc->out, cc->nout, true, st);
            if (cc->kind == SH_HS || cc->kind == SH_DS) { strcpy(ch[3].tag, "PCSG"); sig_chunk(&ch[3].b, cc->pc, cc->npc, cc->kind == SH_HS, false); n = 6; } else { ch[3] = ch[4]; ch[4] = ch[5]; memset(&ch[5], 0, sizeof ch[5]); }
            t.stat[23] = (int)cc->gs_prim; t.stat[24] = (int)cc->gs_top; t.stat[25] = (int)cc->gs_max; t.stat[29] = (int)(cc->gs_inst ? cc->gs_inst : cc->kind == SH_GS); buf_put(&ch[n - 1].b, t.stat, cc->major >= 5 ? 148 : 116);
            if (blob) { *blob = box(ch, n, size); if (!*blob) hr = E_OUTOFMEMORY; }
            out:;
        }
    } else hr = j == 2 ? E_OUTOFMEMORY : me->hr ? me->hr : E_FAIL;
    if (!hr && flags & 1u << 18 && me->warns) { hr = INVALID_DATA; if (blob) { free(*blob); *blob = NULL; *size = 0; } } // cảnh báo tính là lỗi
    for (int i = 0; i < 8; i++) free(ch[i].b.s);
    free(text.s); if (hr && inc && inc != (void *)1) for (Src *s = cc->src; s; s = s->up) include_close(s);
    if (msg && me->msg.n) { *msg = me->msg.s; me->msg.s = NULL; } free(me->msg.s);
    for (Blk *b = me->mem; b; ) { Blk *x = b->next; free(b); b = x; } free(me); cc = old; return hr;
}
// Cho nt_d3dx.c: defs là mảng D3D_SHADER_MACRO, inc là ID3DInclude của chương trình (NULL, hoặc 1 là đọc tệp cạnh nguồn), args là giá trị cho tham số uniform
u32 hlsl_compile9(const char *src, size_t len, const char *file, const void *defs, void *inc, const char *entry, const char *target, u32 flags, const char *args, void **out, size_t *size, char **msg);
u32 hlsl_compile9(const char *src, size_t len, const char *file, const void *defs, void *inc, const char *entry, const char *target, u32 flags, const char *args, void **out, size_t *size, char **msg) { uargs = args; u32 r = run(src, len, file, defs, inc, entry ? entry : "main", target, flags, false, out, size, msg); uargs = NULL; return r; }
u32 hlsl_preprocess(const char *src, size_t len, const char *file, const void *defs, void *inc, void **out, size_t *size, char **msg);
u32 hlsl_preprocess(const char *src, size_t len, const char *file, const void *defs, void *inc, void **out, size_t *size, char **msg) { return run(src, len, file, defs, inc, NULL, NULL, 0, true, out, size, msg); }
u32 hlsl_compile(const char *src, size_t len, const char *file, const char *entry, const char *target, u32 flags, void **blob, size_t *size, char **messages) { return run(src, len, file, NULL, NULL, entry ? entry : "main", target, flags, false, blob, size, messages); }

// ======== đọc hộp DXBC, in mã ========
static bool dx_ok(const u8 *b, size_t n) { u32 k, t; if (!b || n < 32 || memcmp(b, "DXBC", 4)) return false; memcpy(&t, b + 24, 4); memcpy(&k, b + 28, 4); return t <= n && k <= 64 && 32 + 4 * (u64)k <= t; }
static const u8 *part_at(const u8 *b, size_t n, u32 i, u32 *len) { u32 t, o; memcpy(&t, b + 24, 4); (void)n; memcpy(&o, b + 32 + 4 * i, 4); if (o < 32 || o > t - 8 || t < 8) return NULL; memcpy(len, b + o + 4, 4); return *len <= t - o - 8 ? b + o : NULL; }
static u32 part_n(const u8 *b) { u32 k; memcpy(&k, b + 28, 4); return k; }
static const u8 *part(const u8 *b, size_t n, const char *tags, u32 *len) { // tags: nhiều thẻ 4 chữ liền nhau
    if (!dx_ok(b, n)) return NULL;
    for (; *tags; tags += 4) for (u32 i = 0; i < part_n(b); i++) { const u8 *p = part_at(b, n, i, len); if (p && !memcmp(p, tags, 4)) return p + 8; }
    return NULL;
}
static const char *const opname[] = { "add", "and", "break", "breakc", "call", "callc", "case", "continue", "continuec", "cut", "default", "deriv_rtx", "deriv_rty", "discard", "div", "dp2", "dp3", "dp4", "else", "emit", "emit_then_cut", "endif", "endloop", "endswitch", "eq", "exp", "frc", "ftoi", "ftou", "ge", "iadd", "if", "ieq", "ige", "ilt", "imad", "imax", "imin", "imul", "ine", "ineg", "ishl", "ishr", "itof", "label", "ld", "ldms", "log", "loop", "lt", "mad", "min", "max", "customdata", "mov", "movc", "mul", "ne", "nop", "not", "or", "resinfo", "ret", "retc", "round_ne", "round_ni", "round_pi", "round_z", "rsq", "sample", "sample_c", "sample_c_lz", "sample_l", "sample_d", "sample_b", "sqrt", "switch", "sincos", "udiv", "ult", "uge", "umul", "umad", "umax", "umin", "ushr", "utof", "xor",
    "dcl_resource", "dcl_constantbuffer", "dcl_sampler", "dcl_indexRange", "dcl_outputtopology", "dcl_inputprimitive", "dcl_maxout", "dcl_input", "dcl_input_sgv", "dcl_input_siv", "dcl_input_ps", "dcl_input_ps_sgv", "dcl_input_ps_siv", "dcl_output", "dcl_output_sgv", "dcl_output_siv", "dcl_temps", "dcl_indexableTemp", "dcl_globalFlags", "reserved", "lod", "gather4", "samplepos", "sampleinfo", "reserved", "hs_decls", "hs_control_point_phase", "hs_fork_phase", "hs_join_phase", "emit_stream", "cut_stream", "emit_then_cut_stream", "fcall", "bufinfo", "deriv_rtx_coarse", "deriv_rtx_fine", "deriv_rty_coarse", "deriv_rty_fine", "gather4_c", "gather4_po", "gather4_po_c", "rcp", "f32tof16", "f16tof32", "uaddc", "usubb", "countbits", "firstbit_hi", "firstbit_lo", "firstbit_shi", "ubfe", "ibfe", "bfi", "bfrev", "swapc", "dcl_stream", "dcl_function_body", "dcl_function_table", "dcl_interface", "dcl_input_control_point_count", "dcl_output_control_point_count", "dcl_tessellator_domain", "dcl_tessellator_partitioning", "dcl_tessellator_output_primitive", "dcl_hs_max_tessfactor", "dcl_hs_fork_phase_instance_count", "dcl_hs_join_phase_instance_count", "dcl_thread_group",
    "dcl_uav_typed", "dcl_uav_raw", "dcl_uav_structured", "dcl_tgsm_raw", "dcl_tgsm_structured", "dcl_resource_raw", "dcl_resource_structured", "ld_uav_typed", "store_uav_typed", "ld_raw", "store_raw", "ld_structured", "store_structured", "atomic_and", "atomic_or", "atomic_xor", "atomic_cmp_store", "atomic_iadd", "atomic_imax", "atomic_imin", "atomic_umax", "atomic_umin", "imm_atomic_alloc", "imm_atomic_consume", "imm_atomic_iadd", "imm_atomic_and", "imm_atomic_or", "imm_atomic_xor", "imm_atomic_exch", "imm_atomic_cmp_exch", "imm_atomic_imax", "imm_atomic_imin", "imm_atomic_umax", "imm_atomic_umin", "sync", "dadd", "dmax", "dmin", "dmul", "deq", "dge", "dlt", "dne", "dmov", "dmovc", "dtof", "ftod", "eval_snapped", "eval_sample_index", "eval_centroid", "dcl_gsinstances", "abort", "debug_break", "reserved", "ddiv", "dfma", "drcp", "msad", "dtoi", "dtou", "itod", "utod", "reserved", "gather4_s", "gather4_c_s", "gather4_po_s", "gather4_po_c_s", "ld_s", "ldms_s", "ld_uav_typed_s", "ld_raw_s", "ld_structured_s", "sample_l_s", "sample_c_lz_s", "sample_cl_s", "sample_b_cl_s", "sample_d_cl_s", "sample_c_cl_s", "check_access_fully_mapped" };
static const char *const regname[] = { "r", "v", "o", "x", "l", "d", "s", "t", "cb", "icb", "label", "vPrim", "oDepth", "null", "rasterizer", "oMask", "m", "fb", "ft", "fp", "fi", "fo", "vOutputControlPointID", "vForkInstanceID", "vJoinInstanceID", "vicp", "vocp", "vpc", "vDomain", "this", "u", "g", "vThreadID", "vThreadGroupID", "vThreadIDInGroup", "vCoverage", "vThreadIDInGroupFlattened", "vGSInstanceID", "oDepthGE", "oDepthLE", "vCycleCounter", "oStencilRef", "vInnerCoverage" };
static int dis_operand(Buf *b, const u32 *w, int n, int deep) { // số từ đã đọc, 0 nếu hỏng
    if (n < 1 || deep > 3) return 0;
    u32 t = w[0]; int at = 1, ty = t >> 12 & 255, nc = t & 3, dim = t >> 20 & 3; bool neg = false, ab = false;
    if (t >> 31) { u32 e; do { if (at >= n) return 0; e = w[at++]; if ((e & 63) == 1) { neg = e >> 6 & 1; ab = e >> 7 & 1; } } while (e >> 31); }
    if (ty == 4) { int k = nc == 1 ? 1 : 4; if (at + k > n) return 0; buf_str(b, "l("); for (int i = 0; i < k; i++) { float f = uf(w[at + i]); u32 u = w[at + i]; int e = u >> 23 & 255; if (i) buf_str(b, ", "); if (u && (e < 64 || e > 190)) buf_fmt(b, "%d", (i32)u); else buf_fmt(b, "%f", f); } buf_str(b, ")"); return at + k; }
    if (neg) buf_str(b, "-");
    if (ab) buf_str(b, "|");
    buf_str(b, ty < (int)COUNT(regname) ? regname[ty] : "?");
    for (int d = 0; d < dim; d++) { int rep = t >> (22 + 3 * d) & 7; bool br = d || ty == 9 || rep; if (br) buf_str(b, "["); if (rep >= 2) { if (rep == 3) { if (at >= n) return 0; at++; } int k = dis_operand(b, w + at, n - at, deep + 1); if (!k) return 0; buf_fmt(b, " + %u", rep == 3 ? w[at - 1] : 0); at += k; } else { if (at >= n) return 0; buf_fmt(b, "%u", w[at]); at += rep == 1 ? 2 : 1; } if (br) buf_str(b, "]"); }
    if (nc == 2) { int m = t >> 2 & 3; buf_str(b, "."); if (m == 0) { for (int i = 0; i < 4; i++) if (t >> (4 + i) & 1) buf_put(b, &"xyzw"[i], 1); } else if (m == 1) for (int i = 0; i < 4; i++) buf_put(b, &"xyzw"[t >> (4 + 2 * i) & 3], 1); else buf_put(b, &"xyzw"[t >> 4 & 3], 1); }
    if (ab) buf_str(b, "|");
    return at > n ? 0 : at;
}
static void dis_dcl(Buf *b, const u32 *w, int k, const char *op, bool sm51_) { // dòng khai báo theo cách viết của fxc
    static const char *const dim[] = { "unknown", "buffer", "texture1d", "texture2d", "texture2dms", "texture3d", "texturecube", "texture1darray", "texture2darray", "texture2dmsarray", "texturecubearray" };
    static const char *const ret[] = { "?", "unorm", "snorm", "sint", "uint", "float", "mixed", "double" };
    static const char *const interp[] = { "", "constant", "linear", "linear centroid", "linear noperspective", "linear noperspective centroid", "linear sample", "linear noperspective sample" };
    static const char *const sv[] = { "", "position", "clip_distance", "cull_distance", "rendertarget_array_index", "viewport_array_index", "vertex_id", "primitive_id", "instance_id", "is_front_face", "sampleIndex" };
    u32 t = w[0]; int o = (int)(t & 2047), at = 1; const char *co = t >> 16 & 1 ? "_glc" : "";
    if (o == 106) { static const char *const f[] = { "refactoringAllowed", "enableDoublePrecisionFloatOps", "forceEarlyDepthStencil", "enableRawAndStructuredBuffers" }; buf_str(b, "dcl_globalFlags"); bool any = false; for (int i = 0; i < 4; i++) if (t >> (11 + i) & 1) { buf_fmt(b, "%s %s", any ? " |" : "", f[i]); any = true; } return; }
    if (o == 88 || o == 156) buf_fmt(b, "%s%s_%s%s ", op, co, dim[(t >> 11 & 31) < COUNT(dim) ? t >> 11 & 31 : 0], ""); else if (o >= 98 && o <= 100) buf_fmt(b, "%s %s ", op, interp[t >> 11 & 7]); else buf_fmt(b, "%s%s ", op, co);
    if ((o == 88 || o == 156) && k >= 4) { u32 r = w[sm51_ ? k - 2 : 3]; buf_str(b, "("); for (int i = 0; i < 4; i++) buf_fmt(b, "%s%s", i ? "," : "", ret[(r >> (4 * i) & 15) < COUNT(ret) ? r >> (4 * i) & 15 : 0]); buf_str(b, ") "); }
    if (o == 89 && k >= 4 && !sm51_) { buf_fmt(b, "CB%u[%u], %s", w[2], w[3], t >> 11 & 1 ? "dynamicIndexed" : "immediateIndexed"); return; }
    int z = dis_operand(b, w + at, k - at, 0); if (!z) { buf_str(b, "?"); return; }
    at += z; if (sm51_ && (o == 88 || o == 156 || o == 89)) at = k - 2;
    if (o == 90) { static const char *const m[] = { "mode_default", "mode_comparison", "mode_mono" }; buf_fmt(b, ", %s", m[(t >> 11 & 15) < 3 ? t >> 11 & 15 : 0]); return; }
    if (o == 88 || o == 156) return;
    if ((o == 96 || o == 97 || o == 99 || o == 100 || o == 102 || o == 103) && at < k) { buf_fmt(b, ", %s", w[at] < COUNT(sv) ? sv[w[at]] : "tess_factor"); return; }
    for (; at < k; at++) buf_fmt(b, ", %u", w[at]);
}
static void dis_head(Buf *b, const u8 *blob, size_t size) { // bảng tài nguyên và chữ ký ở đầu bản in
    u32 l; const u8 *p = part(blob, size, "RDEF", &l); static const char *const ty[] = { "cbuffer", "tbuffer", "texture", "sampler", "UAV", "texture", "UAV", "texture", "UAV", "UAV", "UAV", "UAV" }; static const char *const fm[] = { "NA", "unorm", "snorm", "sint", "uint", "float", "struct", "double" };
    static const char *const dm[] = { "NA", "buf", "1d", "1darray", "2d", "2darray", "2dMS", "2dMSarray", "3d", "cube", "cubearray" };
    #define W(at_) ({ u32 v_ = 0; if ((u64)(at_) + 4 <= l) memcpy(&v_, p + (at_), 4); v_; })
    if (p && l >= 28 && W(8)) {
        buf_str(b, "//\n// Resource Bindings:\n//\n// Name                                 Type  Format         Dim      HLSL Bind  Count\n// ------------------------------ ---------- ------- ----------- -------------- ------\n");
        u32 st = l >= 44 && W(28) == 0x31314452 && W(40) == 40 ? 40 : 32; for (u32 i = 0; i < W(8) && i < 1024; i++) {
            u32 a = W(12) + st * i, t = W(a + 4), n = W(a); if (n >= l || !memchr(p + n, 0, l - n)) break;
            char where[24]; snprintf(where, sizeof where, "%s%u", t == 0 ? "cb" : t == 3 ? "s" : t == 4 || t == 6 || t >= 8 ? "u" : "t", W(a + 20)); buf_fmt(b, "// %-30s %10s %7s %11s %14s %6u\n", (const char *)p + n, t < COUNT(ty) ? ty[t] : "?", t == 7 || t == 8 ? "byte" : W(a + 8) < COUNT(fm) ? fm[W(a + 8)] : "?", t == 7 || t == 5 ? "r/o" : t == 6 || t >= 8 ? "r/w" : W(a + 12) < COUNT(dm) ? dm[W(a + 12)] : "?", where, W(a + 24));
        }
        buf_str(b, "//\n");
    }
    #undef W
    ShElem *e = calloc(128, sizeof *e); if (!e) return;
    static const struct { const char *t; const char *h; } sg[] = { { "ISGN", "Input" }, { "ISG1", "Input" }, { "PCSG", "Patch Constant" }, { "OSGN", "Output" }, { "OSG5", "Output" }, { "OSG1", "Output" } };
    for (size_t k = 0; k < COUNT(sg); k++) {
        p = part(blob, size, sg[k].t, &l); int n = p ? dxbc_signature(p, l, sg[k].t, e, 128) : -1; if (n < 0) continue;
        buf_fmt(b, "//\n// %s signature:\n//\n// Name                 Index   Mask Register SysValue  Format   Used\n// -------------------- ----- ------ -------- -------- ------- ------\n", sg[k].h);
        if (!n) buf_fmt(b, "// no %s\n", sg[k].h);
        for (int i = 0; i < n; i++) { char m[5], u[5]; for (int q = 0; q < 4; q++) { m[q] = e[i].mask >> q & 1 ? "xyzw"[q] : ' '; u[q] = e[i].used >> q & 1 ? "xyzw"[q] : ' '; } m[4] = u[4] = 0; static const char *const f[] = { "unknown", "uint", "int", "float" }; char rg[12]; snprintf(rg, sizeof rg, e[i].reg == 255 ? "N/A" : "%d", (int)e[i].reg); static const char *const sv[] = { "NONE", "POS", "CLIPDST", "CULLDST", "RTINDEX", "VPINDEX", "VERTID", "PRIMID", "INSTID", "FFACE", "SAMPLE" }; buf_fmt(b, "// %-20s %5u   %s %8s %8s %7s   %s\n", e[i].name, e[i].index, m, rg, e[i].sysval < COUNT(sv) ? sv[e[i].sysval] : e[i].sysval == 64 ? "TARGET" : "NONE", f[e[i].type & 3], u); }
    }
    free(e);
}
static bool disassemble_at(const u8 *blob, size_t size, Buf *b, size_t from, size_t count, size_t *end) { // from, end: byte tính từ đầu blob; from = 0 là in cả shader
    u32 len; const u8 *p = part(blob, size, "SHEXSHDR", &len); if (!p || len < 8) return false;
    int n = (int)(len / 4), at = 2; const size_t base = (size_t)(p - blob); int ind = 0, line = 0; u32 *w = malloc(len); if (!w) return false; memcpy(w, p, (size_t)n * 4); if (w[1] < (u32)n) n = (int)w[1];
    static const char *const ks[] = { "ps", "vs", "gs", "hs", "ds", "cs" }; if (from >= base + 8) at = (int)((from - base) / 4); else { buf_str(b, "//\n// Generated by Vigil HLSL Shader Compiler\n//\n"); dis_head(b, blob, size); } if (!from) buf_fmt(b, "%s_%u_%u\n", (w[0] >> 16) < 6 ? ks[w[0] >> 16] : "??", w[0] >> 4 & 15, w[0] & 15);
    while (at < n && count--) {
        u32 t = w[at]; int op = t & 2047, k = op == 53 ? (at + 1 < n ? (int)w[at + 1] : 0) : (int)(t >> 24 & 127); if (k < 1 || k > n - at) { buf_str(b, "// bad token\n"); break; }
        if ((op >= 88 && op <= 103) || op == 106 || op == 156) { dis_dcl(b, w + at, k, opname[op], (w[0] & 0xff) == 0x51); buf_str(b, "\n"); at += k; continue; }
        if (op == ENDIF || op == ENDLOOP || op == ENDSWITCH || op == ELSE) ind -= ind > 0; buf_fmt(b, "%4d: %*s", line++, ind * 2, ""); buf_str(b, op < (int)COUNT(opname) ? opname[op] : "?"); if (t & SAT_BIT && op < 88 && op != SYNC) buf_str(b, "_sat");
        if (op == IF_ || op == BREAKC || op == DISCARD || op == 5 || op == 8 || op == 63) buf_str(b, t & NZ_BIT ? "_nz" : "_z"); if (op == SYNC) { if (t >> 14 & 1) buf_str(b, "_uglobal"); if (t >> 12 & 1) buf_str(b, "_g"); if (t >> 11 & 1) buf_str(b, "_t"); }
        int q = at + 1; if (t >> 31 && op != 53) { while (q < at + k && w[q++] >> 31) {} }
        bool dcl = (op >= 88 && op <= 106) || (op >= 143 && op <= 162) || op == 206; bool plain_dcl = op == 104 || op == 105 || op == 106 || op == 155 || op == 206 || op == 94 || op == 92 || op == 93 || (op >= 147 && op <= 154);
        if (op == 53) { buf_str(b, " { "); for (int i = 2; i + 3 < k; i += 4) buf_fmt(b, "%s{ %f, %f, %f, %f }", i > 2 ? ", " : "", uf(w[at + i]), uf(w[at + i + 1]), uf(w[at + i + 2]), uf(w[at + i + 3])); buf_str(b, " }"); }
        else { bool first = true; while (q < at + k) { buf_str(b, first ? " " : ", "); if (plain_dcl || (dcl && !first)) { buf_fmt(b, "%u", w[q++]); first = false; continue; } first = false; int z = dis_operand(b, w + q, at + k - q, 0); if (!z) { buf_str(b, "?"); break; } q += z; } }
        buf_str(b, "\n"); if (op == IF_ || op == LOOP || op == SWITCH || op == ELSE) ind++; at += k;
    }
    if (end) *end = base + (size_t)at * 4;
    free(w); return true;
}
static bool disassemble(const u8 *blob, size_t size, Buf *b) { return disassemble_at(blob, size, b, 0, SIZE_MAX, NULL); }

// ======== API ========
#define F(n) static u64 n(Cpu *c)
#define S_OK 0u
typedef struct { u64 vt; _Atomic int ref; u32 pad; void *p; u64 n; } Blob;
static const Guid iid_unk = { 0, 0, 0, { 0xc0, 0, 0, 0, 0, 0, 0, 0x46 } }, iid_blob = { 0x8ba5fb08, 0x5195, 0x40e2, { 0xac, 0x58, 0x0d, 0x98, 0x9c, 0x3a, 0x01, 0x02 } };
F(b_qi) { Blob *b = P(Blob, 0); void **o = P(void *, 2); if (!o) return E_POINTER; if (guid_eq(P(Guid, 1), &iid_unk) || guid_eq(P(Guid, 1), &iid_blob)) { b->ref++; *o = b; return S_OK; } *o = NULL; return E_NOINTERFACE; }
F(b_add) { return (u32)++P(Blob, 0)->ref; }
F(b_rel) { Blob *b = P(Blob, 0); int r = --b->ref; if (!r) { free(b->p); free(b); } return (u32)r; }
F(b_ptr) { return (u64)P(Blob, 0)->p; }
F(b_len) { return P(Blob, 0)->n; }
static u64 blob_vt;
static Blob *blob_of(void *p, size_t n) { static const ApiFn fn[] = { b_qi, b_add, b_rel, b_ptr, b_len }; Blob *b = calloc(1, sizeof *b); if (!b) { free(p); return NULL; } b->vt = blob_vt = com_vtable("ID3DBlob", fn, 5); b->ref = 1; b->p = p; b->n = n; return b; }
void *d3dc_blob(void *p, size_t n);
void *d3dc_blob(void *p, size_t n) { return blob_of(p, n); }
static u32 blob_dup(const void *p, size_t n, void **out) { if (!out) return E_INVALIDARG; void *q = calloc(1, n + 1); if (!q) return E_OUTOFMEMORY; if (n && p) memcpy(q, p, n); *out = blob_of(q, n); return *out ? S_OK : E_OUTOFMEMORY; }
static u32 do_compile(const char *src, size_t n, const char *name, const MacroIn *d, void *inc, const char *entry, const char *target, u32 flags, bool pp, void **code, void **msgs) {
    if (msgs) *msgs = NULL;
    if (code) *code = NULL;
    if (!src || (!pp && !target)) return E_INVALIDARG;
    if (!pp && !entry && strncmp(target, "lib_", 4) && strncmp(target, "fx_", 3)) return INVALID_CALL;
    void *b; size_t z; char *m; u32 r = run(src, n, name, d, inc, entry && *entry ? entry : "main", target, flags, pp, &b, &z, &m);
    if (m) { log_api("d3dcompiler: %s", m); if (msgs) *msgs = blob_of(m, strlen(m) + 1); else free(m); }
    if (b) { if (code) *code = blob_of(b, z); else free(b); }
    return r;
}
F(a_compile) { return do_compile(P(char, 0), arg(c, 1), P(char, 2), P(MacroIn, 3), P(void, 4), P(char, 5), P(char, 6), U32(7), false, P(void *, 9), P(void *, 10)); }
F(a_compile2) { return do_compile(P(char, 0), arg(c, 1), P(char, 2), P(MacroIn, 3), P(void, 4), P(char, 5), P(char, 6), U32(7), false, P(void *, 12), P(void *, 13)); }
F(a_compile_file) {
    char f[2048]; if (!P(u16, 0)) return E_INVALIDARG; w2a(P(u16, 0), -1, f, sizeof f); size_t n; char *s = file_read(f, &n); if (P(void *, 7)) *P(void *, 7) = NULL; if (P(void *, 8)) *P(void *, 8) = NULL;
    if (!s) return 0x80070002u; u32 r = do_compile(s, n, f, P(MacroIn, 1), P(void, 2), P(char, 3), P(char, 4), U32(5), false, P(void *, 7), P(void *, 8)); free(s); return r;
}
F(a_preprocess) { return do_compile(P(char, 0), arg(c, 1), P(char, 2), P(MacroIn, 3), P(void, 4), NULL, NULL, 0, true, P(void *, 5), P(void *, 6)); }
F(a_create_blob) { if (arg(c, 0) > 1u << 30) return E_OUTOFMEMORY; return blob_dup(NULL, arg(c, 0), P(void *, 1)); }
F(a_read) { char f[2048]; if (!P(u16, 0) || !P(void *, 1)) return E_INVALIDARG; *P(void *, 1) = NULL; w2a(P(u16, 0), -1, f, sizeof f); size_t n; char *s = file_read(f, &n); if (!s) return 0x80070002u; *P(void *, 1) = blob_of(s, n); return S_OK; }
F(a_write) {
    Blob *b = P(Blob, 0); char f[2048], h[2048]; if (!b || !P(u16, 1)) return E_INVALIDARG; w2a(P(u16, 1), -1, f, sizeof f); 
    if (b->vt != blob_vt) return E_INVALIDARG; // blob của DLL khác: con trỏ 64 bit không lấy được qua com_call
    path_host(f, h, sizeof h); FILE *o = fopen(h, U32(2) ? "wb" : "wbx"); if (!o) return U32(2) ? 0x80070005u : 0x80070050u; bool ok = fwrite(b->p, 1, b->n, o) == b->n; ok &= !fclose(o); return ok ? S_OK : E_FAIL;
}
static u32 repack(const u8 *b, size_t n, bool (*keep)(const char *tag, u32 how), u32 how, const char *extra, const void *data, size_t dn, void **out) {
    if (!out) return E_INVALIDARG; *out = NULL; if (!dx_ok(b, n)) return INVALID_CALL; Chunk *ch = calloc(66, sizeof(Chunk)); if (!ch) return E_OUTOFMEMORY; int k = 0;
    for (u32 i = 0; i < part_n(b); i++) { u32 l; const u8 *p = part_at(b, n, i, &l); char tag[5] = { 0 }; if (!p) continue; memcpy(tag, p, 4); if (!keep(tag, how)) continue; memcpy(ch[k].tag, tag, 5); buf_put(&ch[k++].b, p + 8, l); }
    if (extra) { memcpy(ch[k].tag, extra, 5); buf_put(&ch[k++].b, data, dn); }
    size_t z; void *o = k ? box(ch, k, &z) : NULL; for (int i = 0; i < k; i++) free(ch[i].b.s); free(ch); if (!o) return E_FAIL; *out = blob_of(o, z); return S_OK;
}
static bool in_tags(const char *t, const char *l) { for (; *l; l += 4) if (!memcmp(t, l, 4)) return true; return false; }
static bool keep_part(const char *t, u32 p) { switch (p) { case 0: return in_tags(t, "ISGNISG1"); case 1: return in_tags(t, "OSGNOSG1OSG5"); case 2: return in_tags(t, "ISGNISG1OSGNOSG1OSG5"); case 3: return in_tags(t, "PCSGPSG1"); case 4: return in_tags(t, "ISGNISG1OSGNOSG1OSG5PCSGPSG1"); case 5: return in_tags(t, "SDBGSPDBILDB"); case 11: return in_tags(t, "RTS0"); case 10: return in_tags(t, "PRIV"); case 12: return in_tags(t, "ILDN"); default: return false; } }
static bool keep_strip(const char *t, u32 f) { return !((f & 1 && in_tags(t, "RDEFSTAT")) || (f & 2 && in_tags(t, "SDBGSPDBILDBILDN")) || (f & 8 && in_tags(t, "PRIV")) || (f & 16 && in_tags(t, "RTS0"))); }
F(a_part) { u32 l; const u8 *b = P(u8, 0); if (U32(2) == 10) { const u8 *p = part(b, arg(c, 1), "PRIV", &l); return p ? blob_dup(p, l, P(void *, 4)) : E_FAIL; } if (U32(3)) return INVALID_CALL; return repack(b, arg(c, 1), keep_part, U32(2), NULL, NULL, 0, P(void *, 4)); }
static bool keep_not(const char *t, u32 p) { return !keep_part(t, p); }
F(a_set_part) { u32 k = U32(2); if ((k != 10 && k != 11) || U32(3) || !P(void, 4)) return E_INVALIDARG; if (k == 11) { u32 l; const u8 *r = part(P(u8, 4), arg(c, 5), "RTS0", &l); if (!r) return E_INVALIDARG; return repack(P(u8, 0), arg(c, 1), keep_not, 11, "RTS0", r, l, P(void *, 6)); } return repack(P(u8, 0), arg(c, 1), keep_not, 10, "PRIV", P(void, 4), arg(c, 5), P(void *, 6)); }
F(a_in_sig) { return repack(P(u8, 0), arg(c, 1), keep_part, 0, NULL, NULL, 0, P(void *, 2)); }
F(a_out_sig) { return repack(P(u8, 0), arg(c, 1), keep_part, 1, NULL, NULL, 0, P(void *, 2)); }
F(a_io_sig) { return repack(P(u8, 0), arg(c, 1), keep_part, 2, NULL, NULL, 0, P(void *, 2)); }
F(a_debug) { return repack(P(u8, 0), arg(c, 1), keep_part, 5, NULL, NULL, 0, P(void *, 2)); }
F(a_strip) { return repack(P(u8, 0), arg(c, 1), keep_strip, U32(2), NULL, NULL, 0, P(void *, 3)); }
F(a_disasm) { Buf b = { 0 }; void **o = P(void *, 4); if (!o) return E_INVALIDARG; *o = NULL; if (!disassemble(P(u8, 0), arg(c, 1), &b)) { free(b.s); return E_INVALIDARG; } *o = blob_of(b.s, b.n + 1); return S_OK; }

// ---- reflection ----
typedef struct Rf Rf;
typedef struct { u64 vt; Rf *r; u32 at, cb; bool ok; } RNode; // at: chỗ mô tả trong RDEF
struct Rf { u64 vt; _Atomic int ref; bool v12; u8 *blob; size_t size; const u8 *rd; u32 rl; int vz, tz; RNode *node; int nn; u32 ncb, cbo, nres, reso; ShElem *sig[3]; int nsig[3]; RNode none_cb, none_var, none_ty; u32 stat[37]; u32 ver, group[3], gflags; };
static u32 rd32(const Rf *r, u64 at) { u32 v = 0; if (at + 4 <= r->rl) memcpy(&v, r->rd + at, 4); return v; }
static const char *rdstr(const Rf *r, u32 at) { return at < r->rl && memchr(r->rd + at, 0, r->rl - at) ? (const char *)r->rd + at : ""; }
static u64 vt_cb, vt_var, vt_ty;
static RNode *node(Rf *r, u64 vt, u32 at, u32 cb) {
    if (vt==vt_cb) vt=r->none_cb.vt;
    else if (vt==vt_var) vt=r->none_var.vt;
    else if (vt==vt_ty) vt=r->none_ty.vt; // mọi nút sống tới khi reflection bị hủy
    static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER; pthread_mutex_lock(&mu); RNode *n = NULL; for (int i = 0; i < r->nn; i++) if (r->node[i].vt == vt && r->node[i].at == at && r->node[i].cb == cb) n = &r->node[i];
    if (!n && r->nn < 65536 / 4) { n = &r->node[r->nn++]; *n = (RNode){ vt, r, at, cb, true }; } pthread_mutex_unlock(&mu); return n ? n : &r->none_ty;
}
static u32 cb_at(Rf *r, u32 i) { return r->cbo + 24 * i; }
static RNode *var_find(Rf *r, u32 cb, const char *nm) { if (nm) for (u32 i = 0, n = rd32(r, cb_at(r, cb) + 4); i < n && i < 65536; i++) { u32 at = rd32(r, cb_at(r, cb) + 8) + i * (u32)r->vz; if (at + 24 > r->rl) break; if (!strcmp(rdstr(r, rd32(r, at)), nm)) return node(r, vt_var, at, cb); } return NULL; }
F(rf_qi) { Rf *r = P(Rf, 0); static const Guid a11 = { 0x8d536ca1, 0x0cca, 0x4956, { 0xa8, 0x37, 0x78, 0x69, 0x63, 0x75, 0x55, 0x84 } }, a12 = { 0x5a58797d, 0xa72c, 0x478d, { 0x8b, 0xa2, 0xef, 0xc6, 0xb0, 0xef, 0xe8, 0x8e } }; void **o = P(void *, 2); if (!o) return E_POINTER; if (guid_eq(P(Guid, 1), &iid_unk) || guid_eq(P(Guid, 1), r->v12 ? &a12 : &a11)) { r->ref++; *o = r; return S_OK; } *o = NULL; return E_NOINTERFACE; }
F(rf_add) { return (u32)++P(Rf, 0)->ref; }
F(rf_rel) { Rf *r = P(Rf, 0); int k = --r->ref; if (!k) { free(r->blob); free(r->node); for (int i = 0; i < 3; i++) free(r->sig[i]); free(r); } return (u32)k; }
F(rf_desc) {
    Rf *r = P(Rf, 0); struct { u32 ver; const char *creator; u32 v[36]; } *d = P(void, 1); if (!d) return E_INVALIDARG; u32 *s = r->stat;
    d->ver = r->ver; d->creator = rdstr(r, rd32(r, 24)); u32 v[36] = { rd32(r, 20), r->ncb, r->nres, (u32)r->nsig[0], (u32)r->nsig[1], s[0], s[1], s[10], s[2], s[3], s[14], s[15], s[16], s[17], s[18], s[4], s[5], s[6], s[7], s[8], s[9], s[11], s[12], s[13], s[24], s[25], s[23], (u32)r->nsig[2], s[29], s[30], s[31], s[32], s[33], s[34], s[35], s[36] }; memcpy(d->v, v, sizeof v); return S_OK;
}
F(rf_cb_i) { Rf *r = P(Rf, 0); return (u64)(U32(1) < r->ncb ? node(r, vt_cb, cb_at(r, U32(1)), U32(1)) : &r->none_cb); }
F(rf_cb_n) { Rf *r = P(Rf, 0); if (P(char, 1)) for (u32 i = 0; i < r->ncb; i++) if (!strcmp(rdstr(r, rd32(r, cb_at(r, i))), P(char, 1))) return (u64)node(r, vt_cb, cb_at(r, i), i); return (u64)&r->none_cb; }
static u32 bind_desc(Rf *r, u32 i, void *out) { if (!out || i >= r->nres) return E_INVALIDARG; u32 a = r->reso + (rd32(r, 28) == 0x31314452 && rd32(r, 40) == 40 ? 40 : 32) * i; struct { const char *n; u32 v[9]; } *d = out; d->n = rdstr(r, rd32(r, a)); u32 v[9] = { rd32(r, a + 4), rd32(r, a + 20), rd32(r, a + 24), rd32(r, a + 28), rd32(r, a + 8), rd32(r, a + 12), rd32(r, a + 16), rd32(r, 40) == 40 ? rd32(r, a + 32) : 0, rd32(r, 40) == 40 ? rd32(r, a + 36) : 0 }; memcpy(d->v, v, r->v12 ? 36 : 28); return S_OK; }
F(rf_bind) { return bind_desc(P(Rf, 0), U32(1), P(void, 2)); }
F(rf_bind_n) { Rf *r = P(Rf, 0); if (P(char, 1)) for (u32 i = 0; i < r->nres; i++) if (!strcmp(rdstr(r, rd32(r, r->reso + (rd32(r, 40) == 40 ? 40 : 32) * i)), P(char, 1))) return bind_desc(r, i, P(void, 2)); return E_INVALIDARG; }
static u32 sig_desc(Rf *r, int k, u32 i, void *out) {
    if (!out || i >= (u32)r->nsig[k]) return E_INVALIDARG; ShElem *e = &r->sig[k][i]; struct { const char *n; u32 idx, reg, sys, type; u8 mask, rw; u32 stream, prec; } *d = out; memset(d, 0, sizeof *d); u32 sys = e->sysval;
    if (k == 1 && !(r->ver >> 16)) { static const struct { const char *n; u32 v; } m[] = { { "SV_Target", 64 }, { "SV_Depth", 65 }, { "SV_Coverage", 66 }, { "SV_DepthGreaterEqual", 67 }, { "SV_DepthLessEqual", 68 }, { "SV_StencilRef", 69 } }; for (size_t q = 0; q < COUNT(m); q++) if (strlen(e->name) == strlen(m[q].n) && ieq(e->name, m[q].n, strlen(e->name))) sys = m[q].v; }
    d->n = e->name; d->idx = e->index; d->reg = e->reg == 255 ? ~0u : e->reg; d->sys = sys; d->type = e->type; d->mask = e->mask; d->rw = e->used; d->stream = e->stream; return S_OK;
}
F(rf_in) { return sig_desc(P(Rf, 0), 0, U32(1), P(void, 2)); }
F(rf_out) { return sig_desc(P(Rf, 0), 1, U32(1), P(void, 2)); }
F(rf_pc) { return sig_desc(P(Rf, 0), 2, U32(1), P(void, 2)); }
F(rf_var) { Rf *r = P(Rf, 0); for (u32 i = 0; i < r->ncb; i++) { RNode *n = var_find(r, i, P(char, 1)); if (n) return (u64)n; } return (u64)&r->none_var; }
F(rf_mov) { return P(Rf, 0)->stat[19]; }
F(rf_movc) { return P(Rf, 0)->stat[20]; }
F(rf_conv) { return P(Rf, 0)->stat[21]; }
F(rf_bit) { (void)c; return 0; }
F(rf_prim) { return P(Rf, 0)->stat[23]; }
F(rf_freq) { return P(Rf, 0)->stat[28] != 0; }
F(rf_level) { Rf *r = P(Rf, 0); if (!P(u32, 1)) return E_INVALIDARG; u32 m = r->ver >> 4 & 15; *P(u32, 1) = m >= 5 ? 0xb000 : r->ver & 15 ? 0xa100 : 0xa000; return S_OK; }
F(rf_group) { Rf *r = P(Rf, 0); for (int i = 0; i < 3; i++) if (P(u32, 1 + i)) *P(u32, 1 + i) = r->group[i]; return r->group[0] * r->group[1] * r->group[2]; }
F(rf_req) { Rf *r = P(Rf, 0); return (r->gflags >> 12 & 1) | (r->gflags >> 13 & 1) << 1 | (r->gflags >> 14 & 1) << 2; }
F(cb_desc) { RNode *n = P(RNode, 0); struct { const char *n; u32 v[4]; } *d = P(void, 1); if (!n->ok || !d) return E_FAIL; Rf *r = n->r; d->n = rdstr(r, rd32(r, n->at)); d->v[0] = rd32(r, n->at + 20); d->v[1] = rd32(r, n->at + 4); d->v[2] = rd32(r, n->at + 12); d->v[3] = rd32(r, n->at + 16); return S_OK; }
F(cb_var_i) { RNode *n = P(RNode, 0); if (!n->ok || U32(1) >= rd32(n->r, n->at + 4)) return (u64)&n->r->none_var; return (u64)node(n->r, vt_var, rd32(n->r, n->at + 8) + U32(1) * (u32)n->r->vz, n->cb); }
F(cb_var_n) { RNode *n = P(RNode, 0), *v = n->ok ? var_find(n->r, n->cb, P(char, 1)) : NULL; return (u64)(v ? v : &n->r->none_var); }
F(var_desc) { RNode *n = P(RNode, 0); struct { const char *n; u32 off, size, fl; const void *def; u32 v[4]; } *d = P(void, 1); if (!n->ok || !d) return E_FAIL; Rf *r = n->r; d->n = rdstr(r, rd32(r, n->at)); d->off = rd32(r, n->at + 4); d->size = rd32(r, n->at + 8); d->fl = rd32(r, n->at + 12); u32 f = rd32(r, n->at + 20); d->def = f && (u64)f + d->size <= r->rl ? r->rd + f : NULL; for (int i = 0; i < 4; i++) d->v[i] = r->vz == 40 ? rd32(r, n->at + 24 + 4 * (u32)i) : i & 1 ? 0 : ~0u; return S_OK; }
F(var_type) { RNode *n = P(RNode, 0); return (u64)(n->ok ? node(n->r, vt_ty, rd32(n->r, n->at + 16), 0) : &n->r->none_ty); }
F(var_buf) { RNode *n = P(RNode, 0); return (u64)(n->ok ? node(n->r, vt_cb, cb_at(n->r, n->cb), n->cb) : &n->r->none_cb); }
F(var_slot) { (void)c; return ~0u; }
F(ty_desc) { RNode *n = P(RNode, 0); struct { u32 v[7]; const char *n; } *d = P(void, 1); if (!n->ok || !d) return E_FAIL; Rf *r = n->r; u32 a = rd32(r, n->at), b = rd32(r, n->at + 4), e = rd32(r, n->at + 8); d->v[0] = a & 0xffff; d->v[1] = a >> 16; d->v[2] = b & 0xffff; d->v[3] = b >> 16; d->v[4] = e & 0xffff; d->v[5] = e >> 16; d->v[6] = n->cb; d->n = r->tz == 36 ? rdstr(r, rd32(r, n->at + 32)) : NULL; return S_OK; }
static u32 ty_members(RNode *n) { return n->ok ? rd32(n->r, n->at + 8) >> 16 : 0; }
F(ty_mem_i) { RNode *n = P(RNode, 0); if (U32(1) >= ty_members(n)) return (u64)&n->r->none_ty; u32 m = rd32(n->r, n->at + 12) + 12 * U32(1); return (u64)node(n->r, vt_ty, rd32(n->r, m + 4), rd32(n->r, m + 8)); }
F(ty_mem_n) { RNode *n = P(RNode, 0); for (u32 i = 0; P(char, 1) && i < ty_members(n); i++) { u32 m = rd32(n->r, n->at + 12) + 12 * i; if (!strcmp(rdstr(n->r, rd32(n->r, m)), P(char, 1))) return (u64)node(n->r, vt_ty, rd32(n->r, m + 4), rd32(n->r, m + 8)); } return (u64)&n->r->none_ty; }
F(ty_mem_nm) { RNode *n = P(RNode, 0); if (U32(1) >= ty_members(n)) return 0; return (u64)rdstr(n->r, rd32(n->r, rd32(n->r, n->at + 12) + 12 * U32(1))); }
F(ty_eq) { RNode *a = P(RNode, 0), *b = P(RNode, 1); if (!a->ok || !b || !b->ok) return E_FAIL; return a->r == b->r && a->at == b->at ? S_OK : D3D_FALSE; }
F(ty_null) { (void)c; return 0; }
F(ty_false) { (void)c; return D3D_FALSE; }
F(a_reflect) {
    const u8 *b = P(u8, 0); size_t n = arg(c, 1); void **out = P(void *, 3); if (!out) return E_INVALIDARG; *out = NULL; u32 sl; if (!dx_ok(b, n)) return INVALID_CALL; if (!P(Guid, 2)) return E_INVALIDARG; u32 d1 = P(Guid, 2)->a; if (d1 != 0x8d536ca1 && d1 != 0x0a233719 && d1 != 0x17f27486 && d1 != 0x5a58797d && d1 != 0) return E_INVALIDARG;
    Rf *r = calloc(1, sizeof *r); if (!r) return E_OUTOFMEMORY; r->node = calloc(65536 / 4, sizeof(RNode)); r->blob = malloc(n); if (!r->blob || !r->node) { free(r->blob); free(r->node); free(r); return E_OUTOFMEMORY; } memcpy(r->blob, b, n); r->size = n; r->rd = part(r->blob, n, "RDEF", &r->rl); if (!r->rd) r->rl = 0; r->v12 = d1 == 0x5a58797d;
    static const ApiFn f[] = { rf_qi, rf_add, rf_rel, rf_desc, rf_cb_i, rf_cb_n, rf_bind, rf_in, rf_out, rf_pc, rf_var, rf_bind_n, rf_mov, rf_movc, rf_conv, rf_bit, rf_prim, rf_freq, rf_bit, rf_level, rf_group, rf_req }; static const ApiFn fc[] = { cb_desc, cb_var_i, cb_var_n }, fv[] = { var_desc, var_type, var_buf, var_slot }, ft[] = { ty_desc, ty_mem_i, ty_mem_n, ty_mem_nm, ty_eq, ty_null, ty_null, ty_null, ty_null, ty_false, ty_false };
    r->vt = com_vtable("ID3D11ShaderReflection", f, COUNT(f)); vt_cb = com_vtable("ID3D11ShaderReflectionConstantBuffer", fc, 3); vt_var = com_vtable("ID3D11ShaderReflectionVariable", fv, 4); vt_ty = com_vtable("ID3D11ShaderReflectionType", ft, 11); r->ref = 1;
    r->none_cb = (RNode){ .vt = vt_cb, .r = r }; r->none_var = (RNode){ .vt = vt_var, .r = r }; r->none_ty = (RNode){ .vt = vt_ty, .r = r };
    r->ncb = rd32(r, 0); r->cbo = rd32(r, 4); r->nres = rd32(r, 8); r->reso = rd32(r, 12); bool v5 = rd32(r, 28) == 0x31314452; r->vz = v5 ? 40 : 24; r->tz = v5 ? 36 : 16; if ((u64)r->cbo + 24ull * r->ncb > r->rl) r->ncb = 0; if ((u64)r->reso + 32ull * r->nres > r->rl) r->nres = 0;
    static const char *const tg[3][5] = { { "ISGN", "ISG1" }, { "OSGN", "OSG5", "OSG1" }, { "PCSG", "PSG1" } }; for (int k = 0; k < 3; k++) for (int q = 0; tg[k][q] && !r->sig[k]; q++) { const u8 *p = part(r->blob, n, tg[k][q], &sl); if (!p) continue; r->sig[k] = calloc(128, sizeof(ShElem)); int m = r->sig[k] ? dxbc_signature(p, sl, tg[k][q], r->sig[k], 128) : 0; r->nsig[k] = m > 0 ? m : 0; }
    const u8 *p = part(r->blob, n, "STAT", &sl); if (p) memcpy(r->stat, p, sl < 148 ? sl : 148);
    p = part(r->blob, n, "SHEXSHDR", &sl); if (p && sl >= 8) { memcpy(&r->ver, p, 4); u32 k = sl / 4, at = 2; while (at < k) { u32 t; memcpy(&t, p + 4 * at, 4); u32 len = t >> 24 & 127; if ((t & 2047) == 53) { if (at + 1 >= k) break; memcpy(&len, p + 4 * at + 4, 4); } if (!len || len > k - at) break; if ((t & 2047) == 106) r->gflags = t; if ((t & 2047) == 155 && len >= 4) memcpy(r->group, p + 4 * at + 4, 12); at += len; } }
    *out = r; return S_OK;
}
#define ROWS(d) { d, "D3DCompile", a_compile, NULL }, { d, "D3DCompile2", a_compile2, NULL }, { d, "D3DCompileFromFile", a_compile_file, NULL }, { d, "D3DPreprocess", a_preprocess, NULL }, { d, "D3DCreateBlob", a_create_blob, NULL }, { d, "D3DReadFileToBlob", a_read, NULL }, { d, "D3DWriteBlobToFile", a_write, NULL }, \
    { d, "D3DGetBlobPart", a_part, NULL }, { d, "D3DSetBlobPart", a_set_part, NULL }, { d, "D3DStripShader", a_strip, NULL }, { d, "D3DReflect", a_reflect, NULL }, { d, "D3DDisassemble", a_disasm, NULL }, { d, "D3DGetInputSignatureBlob", a_in_sig, NULL }, { d, "D3DGetOutputSignatureBlob", a_out_sig, NULL }, { d, "D3DGetInputAndOutputSignatureBlob", a_io_sig, NULL }, { d, "D3DGetDebugInfo", a_debug, NULL }
#include "nt_shader10.h"
#include "nt_shaderlib.h"
#include "nt_fx10.h"
const Api api_d3dc[] = { SHADER10("d3d10"), SHADER10("d3d10_1"), ROWS("d3dcompiler_47"), SHADERLIB("d3dcompiler_47"), ROWS("d3dcompiler_46"), ROWS("d3dcompiler_43"), { 0 } };
