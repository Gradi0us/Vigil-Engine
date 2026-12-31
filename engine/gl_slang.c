// GLSL -> SPIR-V. Một lượt đọc, vừa phân tích vừa sinh mã; không dựng cây cú pháp.
// Trục y: ảnh nằm trong bộ nhớ đúng kiểu OpenGL (hàng 0 là đáy), nên chỉ cần đổi dấu y của gl_Position một lần; gl_FragCoord, dFdy, texture đều tự đúng.
#include "gl_slang.h"
#include <setjmp.h>
#include <stdarg.h>
#include <ctype.h>
#include <math.h>
#pragma GCC diagnostic ignored "-Wmisleading-indentation" // nhiều câu trên một dòng là cố ý

enum { TK_END, TK_ID, TK_INT, TK_UINT, TK_FLOAT, TK_OP };
typedef struct { u8 k; bool nl; int line; const char *s; union { u32 u; float f; } v; } Tok; // s: chuỗi đã gộp, so bằng con trỏ. nl: đứng đầu dòng
typedef struct { Tok *t; int n, cap; } TokV;
typedef struct Macro { struct Macro *next; const char *name; bool fn, busy, on; int np; const char *par[32]; TokV body; } Macro;
typedef struct Atom { struct Atom *next; char s[]; } Atom;
typedef struct Sym Sym; typedef struct Blk Blk;
typedef union { float f; i32 i; u32 u; } Num;
typedef struct {
    GTy *t; u32 id, id2; bool k, lv, bad_idx; u8 lay, ns, sw[4], nidx; int sc; u32 base, idx[12]; Num c[16]; // k: hằng biết giá trị; id có thể chưa sinh
    Blk *blk; const char *path; bool kid;           // blk: đang trỏ vào khối in/out (idx[0] là chỉ số mảng). path: tên đầy đủ của uniform có sampler bên trong. kid: id là hằng
} Val;
struct Blk { const char *name, *inst; Sym *m; int nm; bool arr; };
enum { Y_VAR, Y_CONST, Y_FUNC, Y_TYPE, Y_UNI, Y_BMEM, Y_BLOCK, Y_IBLK, Y_SAMP };
typedef struct Fn { struct Fn *next; GTy *ret; GTy *p[24]; u8 dir[24]; int np; u32 id; bool def; } Fn;
struct Sym { const char *name; int kind, sc, member, lay; GTy *t; u32 id, id2; Val cv; Blk *blk; Fn *fn; int gv; bool ro; const char *out; };
typedef struct { u32 mrg, cont; bool loop; } Jump;
typedef struct {
    GMem *mem; jmp_buf jb; GUnit *u; const GLink *ln; Spv m; int stage, ver; bool compat;
    Atom *atoms[512]; Macro *mac[256]; Tok *t; int nt, at; TokV out;
    Sym *sy; int ns, cs; int scope[128]; int nsc; Fn *cur; GTy *types; // sy: bảng ký hiệu, khối trong cùng nằm cuối
    SpvBuf loc; bool dead; u32 label; Jump jump[64]; int nj; u32 *gl; int ngl, cgl; // loc: OpVariable của hàm đang dịch
    struct { u32 var; int at, end; GTy *t; } *init; int ninit, cinit;                // biến toàn cục có giá trị đầu, tính trong hàm main bọc ngoài
    u32 ubo, *mt, *mo; int *mrow; GTy **mty; int nm, cm;                            // khối uniform thường: kiểu, chỗ, của từng thành viên
    u32 pos, clip, tex, colour[4]; int clip_n, tex_n; bool pos_w, clip_out; GTy *vec4;
    int gs_in, gs_out, gs_max, wg[3]; bool early, depth_w, uses_kill, layer, demote; int depth_mode; u32 psize; int color_n; u32 alpha_ref; u32 main_id; int prelude, depth, dyn; ShOpts o;
    struct { const char *name; u32 id, id2; } samp[32]; int nsamp; struct { u32 id, var; } spill[64]; int nspill; bool points_w;
} C;

static _Noreturn void fail(C *c, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void say(GUnit *u, const char *s) { size_t n = strlen(s); char *t = realloc(u->log, u->log_n + n + 1); if (!t) return; u->log = t; memcpy(t + u->log_n, s, n + 1); u->log_n += n; }
static _Noreturn void fail(C *c, const char *fmt, ...) {
    char b[400], o[460]; va_list a; va_start(a, fmt); vsnprintf(b, sizeof b, fmt, a); va_end(a);
    int line = c->t && c->at < c->nt ? c->t[c->at].line : c->depth; snprintf(o, sizeof o, "ERROR: 0:%d: %s\n", line, b); say(c->u, o); longjmp(c->jb, 1);
}
static void *mem(C *c, size_t n) {
    n = (n + 15) & ~(size_t)15; GMem *m = c->mem;
    if (!m || m->n + n > m->cap) { size_t cap = n > 65536 ? n : 65536; m = calloc(1, sizeof *m + 16 + cap); if (!m) fail(c, "out of memory"); m->next = c->mem; m->cap = cap; c->mem = m; }
    void *p = (u8 *)m + ((sizeof *m + 15) & ~(size_t)15) + m->n; m->n += n; return p;
}
static const char *atom_n(C *c, const char *s, size_t n) {
    u32 h = 2166136261u; for (size_t k = 0; k < n; k++) h = (h ^ (u8)s[k]) * 16777619u;
    Atom **b = &c->atoms[(h ^ h >> 13) & 511]; for (Atom *a = *b; a; a = a->next) if (!strncmp(a->s, s, n) && !a->s[n]) return a->s;
    Atom *a = mem(c, sizeof *a + n + 1); memcpy(a->s, s, n); a->s[n] = 0; a->next = *b; *b = a; return a->s;
}
static const char *atom(C *c, const char *s) { return atom_n(c, s, strlen(s)); }
static const char *atomf(C *c, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static const char *atomf(C *c, const char *fmt, ...) { char b[300]; va_list a; va_start(a, fmt); vsnprintf(b, sizeof b, fmt, a); va_end(a); return atom(c, b); }

// ======== tiền xử lý ========
static void push(C *c, TokV *v, Tok t) { if (v->n == v->cap) { int cap = v->cap ? v->cap * 2 : 32; Tok *n = mem(c, (size_t)cap * sizeof *n); if (v->n) memcpy(n, v->t, (size_t)v->n * sizeof *n); v->t = n; v->cap = cap; } v->t[v->n++] = t; }
static Macro *mac_find(C *c, const char *s) { for (Macro *m = c->mac[((uintptr_t)s >> 4) & 255]; m; m = m->next) if (m->name == s) return m->on ? m : NULL; return NULL; }
static Macro *mac_new(C *c, const char *s) { Macro **b = &c->mac[((uintptr_t)s >> 4) & 255]; for (Macro *m = *b; m; m = m->next) if (m->name == s) { Macro *n = m->next; memset(m, 0, sizeof *m); m->next = n; m->name = s; m->on = true; return m; } Macro *m = mem(c, sizeof *m); m->name = s; m->on = true; m->next = *b; *b = m; return m; }
static void mac_num(C *c, const char *s, u32 v) { Macro *m = mac_new(c, atom(c, s)); push(c, &m->body, (Tok){ .k = TK_INT, .s = atomf(c, "%u", v), .v.u = v }); }
static void lex(C *c, const char *s, size_t n, TokV *o) { // cả tệp thành từ; '#' đầu dòng để nguyên cho bước sau
    size_t k = 0; int line = 1; bool nl = true;
    while (k < n && s[k]) {
        char ch = s[k];
        if (ch == '\n') { line++; nl = true; k++; continue; }
        if (ch == '\\' && k + 1 < n && (s[k + 1] == '\n' || (s[k + 1] == '\r' && k + 2 < n && s[k + 2] == '\n'))) { k += s[k + 1] == '\r' ? 3 : 2; line++; continue; }
        if (isspace((u8)ch)) { k++; continue; }
        if (ch == '/' && k + 1 < n && s[k + 1] == '/') { while (k < n && s[k] != '\n') { if (s[k] == '\\' && k + 1 < n && s[k + 1] == '\n') { line++; k++; } k++; } continue; }
        if (ch == '/' && k + 1 < n && s[k + 1] == '*') { k += 2; while (k + 1 < n && !(s[k] == '*' && s[k + 1] == '/')) { if (s[k] == '\n') { line++; nl = true; } k++; } k += 2; continue; }
        Tok t = { .line = line, .nl = nl }; nl = false; size_t b = k;
        if (isalpha((u8)ch) || ch == '_') { while (k < n && (isalnum((u8)s[k]) || s[k] == '_')) k++; t.k = TK_ID; t.s = atom_n(c, s + b, k - b); }
        else if (isdigit((u8)ch) || (ch == '.' && k + 1 < n && isdigit((u8)s[k + 1]))) {
            bool fl = false, hex = ch == '0' && k + 1 < n && (s[k + 1] | 32) == 'x';
            if (hex) { k += 2; while (k < n && isxdigit((u8)s[k])) k++; }
            else while (k < n && (isdigit((u8)s[k]) || s[k] == '.' || (s[k] | 32) == 'e' || ((s[k] == '+' || s[k] == '-') && (s[k - 1] | 32) == 'e'))) { fl |= !isdigit((u8)s[k]); k++; }
            char num[80]; size_t z = k - b < 79 ? k - b : 79; memcpy(num, s + b, z); num[z] = 0;
            if (fl) { t.k = TK_FLOAT; t.v.f = strtof(num, NULL); if (k < n && (s[k] | 32) == 'l') k++; if (k < n && (s[k] | 32) == 'f') k++; }
            else if (!hex && k < n && (s[k] | 32) == 'f') { t.k = TK_FLOAT; t.v.f = strtof(num, NULL); k++; }
            else { t.k = TK_INT; t.v.u = (u32)strtoull(num, NULL, 0); if (k < n && (s[k] | 32) == 'u') { t.k = TK_UINT; k++; } }
            t.s = atom_n(c, s + b, k - b);
        } else {
            static const char *const ops[] = { "<<=", ">>=", "##", "++", "--", "<<", ">>", "<=", ">=", "==", "!=", "&&", "||", "^^", "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^=" };
            size_t z = 1; for (size_t j = 0; j < sizeof ops / sizeof *ops; j++) { size_t q = strlen(ops[j]); if (k + q <= n && !memcmp(s + k, ops[j], q)) { z = q; break; } }
            t.k = TK_OP; t.s = atom_n(c, s + k, z); k += z;
        }
        push(c, o, t);
    }
}
static void expand(C *c, const Tok *t, int n, TokV *o, int deep) {
    if (deep > 60) fail(c, "macro nested too deep");
    for (int k = 0; k < n; k++) {
        if (t[k].k != TK_ID) { push(c, o, t[k]); continue; }
        if (t[k].s[0] == '_' && !strcmp(t[k].s, "__LINE__")) { push(c, o, (Tok){ .k = TK_INT, .line = t[k].line, .s = "0", .v.u = (u32)t[k].line }); continue; }
        Macro *m = mac_find(c, t[k].s); if (!m || m->busy) { push(c, o, t[k]); continue; }
        TokV r = { 0 }; int line = t[k].line;
        if (m->fn) {
            if (k + 1 >= n || t[k + 1].s[0] != '(' || t[k + 1].k != TK_OP) { push(c, o, t[k]); continue; }
            TokV a[32]; memset(a, 0, sizeof a); int na = 0, d = 0, j = k + 1; bool any = false;
            for (;; j++) {
                if (j >= n) { c->depth = line; fail(c, "unterminated macro call '%s'", m->name); }
                char ch = t[j].k == TK_OP && !t[j].s[1] ? t[j].s[0] : 0;
                if (ch == '(' && d++ == 0) continue;
                if (ch == ')' && --d == 0) break;
                if (ch == ',' && d == 1) { if (++na >= 32) fail(c, "too many macro arguments"); continue; }
                any = true; push(c, &a[na], t[j]);
            }
            na += any || na; if (na != m->np && !(m->np == 1 && na == 0)) { c->depth = line; fail(c, "macro '%s' expects %d arguments", m->name, m->np); }
            TokV x[32]; memset(x, 0, sizeof x); for (int q = 0; q < na; q++) expand(c, a[q].t, a[q].n, &x[q], deep + 1);
            for (int q = 0; q < m->body.n; q++) {
                const Tok *b = &m->body.t[q]; int p = -1; if (b->k == TK_ID) for (int z = 0; z < m->np; z++) if (m->par[z] == b->s) p = z;
                bool paste = (q + 1 < m->body.n && !strcmp(m->body.t[q + 1].s, "##")) || (q && !strcmp(m->body.t[q - 1].s, "##"));
                if (p < 0) push(c, &r, *b); else { const TokV *s = paste ? &a[p] : &x[p]; for (int z = 0; z < s->n; z++) push(c, &r, s->t[z]); }
            }
            k = j;
        } else for (int q = 0; q < m->body.n; q++) push(c, &r, m->body.t[q]);
        TokV g = { 0 };
        for (int q = 0; q < r.n; q++) if (r.t[q].k == TK_OP && !strcmp(r.t[q].s, "##") && g.n && q + 1 < r.n) { const char *s = atomf(c, "%s%s", g.t[g.n - 1].s, r.t[q + 1].s); TokV one = { 0 }; lex(c, s, strlen(s), &one); g.n--; for (int z = 0; z < one.n; z++) push(c, &g, one.t[z]); q++; } else push(c, &g, r.t[q]);
        for (int q = 0; q < g.n; q++) { g.t[q].line = line; g.t[q].nl = false; }
        m->busy = true; expand(c, g.t, g.n, o, deep + 1); m->busy = false;
    }
}
typedef struct { const Tok *t; int n, at; } PP;
static i64 pp_expr(C *c, PP *p, int lv) {
    i64 a; const Tok *t = p->at < p->n ? &p->t[p->at] : NULL; if (!t) fail(c, "bad #if expression"); p->at++;
    if (t->k == TK_INT || t->k == TK_UINT) a = t->v.u; else if (t->k == TK_ID) a = 0;
    else if (t->s[0] == '(') { a = pp_expr(c, p, 0); if (p->at >= p->n || p->t[p->at].s[0] != ')') fail(c, "missing ')' in #if"); p->at++; }
    else if (t->s[0] == '!' && !t->s[1]) a = !pp_expr(c, p, 20); else if (t->s[0] == '-') a = -pp_expr(c, p, 20); else if (t->s[0] == '+') a = pp_expr(c, p, 20); else if (t->s[0] == '~') a = ~pp_expr(c, p, 20);
    else fail(c, "unexpected '%s' in #if", t->s);
    static const struct { const char *s; int p; } ops[] = { { "||", 1 }, { "&&", 2 }, { "|", 3 }, { "^", 4 }, { "&", 5 }, { "==", 6 }, { "!=", 6 }, { "<", 7 }, { ">", 7 }, { "<=", 7 }, { ">=", 7 }, { "<<", 8 }, { ">>", 8 }, { "+", 9 }, { "-", 9 }, { "*", 10 }, { "/", 10 }, { "%", 10 } };
    for (;;) {
        int j = -1; if (p->at < p->n && p->t[p->at].k == TK_OP) for (int q = 0; q < 18; q++) if (!strcmp(ops[q].s, p->t[p->at].s)) j = q;
        if (j < 0 || ops[j].p <= lv) return a;
        p->at++; i64 b = pp_expr(c, p, ops[j].p);
        switch (j) { case 0: a = a || b; break; case 1: a = a && b; break; case 2: a |= b; break; case 3: a ^= b; break; case 4: a &= b; break; case 5: a = a == b; break; case 6: a = a != b; break; case 7: a = a < b; break; case 8: a = a > b; break; case 9: a = a <= b; break;
            case 10: a = a >= b; break; case 11: a = (i64)((u64)a << (b & 63)); break; case 12: a >>= b & 63; break; case 13: a += b; break; case 14: a -= b; break; case 15: a = (i64)((u64)a * (u64)b); break; default: if (!b) fail(c, "division by zero in #if"); a = j == 16 ? a / b : a % b; }
    }
}
static void preprocess(C *c, const char *src, size_t n) {
    TokV v = { 0 }; lex(c, src, n, &v); struct { bool on, done, up; } st[64]; int d = 0; bool on = true; c->ver = 110; c->compat = true;
    static const char *const exts[] = { "GL_ARB_shader_texture_lod", "GL_ARB_texture_rectangle", "GL_ARB_uniform_buffer_object", "GL_ARB_explicit_attrib_location", "GL_ARB_shading_language_420pack", "GL_ARB_draw_buffers", "GL_EXT_gpu_shader4", "GL_ARB_shader_bit_encoding", "GL_ARB_texture_gather",
        "GL_ARB_explicit_uniform_location", "GL_ARB_texture_query_lod", "GL_ARB_texture_query_levels", "GL_ARB_shading_language_packing", "GL_ARB_gpu_shader5", "GL_ARB_separate_shader_objects", "GL_EXT_texture_array", "GL_ARB_fragment_coord_conventions", "GL_ARB_conservative_depth", "GL_ARB_texture_cube_map_array", "GL_ARB_texture_multisample", "GL_ARB_shader_storage_buffer_object" };
    for (size_t k = 0; k < sizeof exts / sizeof *exts; k++) mac_num(c, exts[k], 1);
    for (int k = 0; k < v.n;) {
        int e = k + 1; while (e < v.n && !v.t[e].nl) e++;
        c->depth = v.t[k].line;
        if (v.t[k].k != TK_OP || v.t[k].s[0] != '#') { // gom các dòng thường liền nhau để lời gọi macro nhiều dòng vẫn đúng
            while (e < v.n && !(v.t[e].nl && v.t[e].s[0] == '#')) e++;
            if (on) expand(c, v.t + k, e - k, &c->out, 0);
            k = e; continue;
        }
        const Tok *t = v.t + k + 1; int m = e - k - 1; k = e; if (!m) continue;
        const char *w = t->s;
        if (!strncmp(w, "if", 2) || !strcmp(w, "elif")) {
            bool r = false, elif = w[0] == 'e', live = elif ? d && st[d - 1].up && !st[d - 1].done : on;
            if (elif && !d) fail(c, "#elif without #if");
            if (live) {
                if (!strcmp(w, "ifdef") || !strcmp(w, "ifndef")) { if (m < 2) fail(c, "#ifdef needs a name"); r = (mac_find(c, t[1].s) != NULL) == (w[2] == 'd'); }
                else {
                    TokV a = { 0 }, b = { 0 };
                    for (int j = 1; j < m; j++) if (t[j].k == TK_ID && !strcmp(t[j].s, "defined")) { int q = j + 1; bool p = q < m && t[q].s[0] == '('; q += p; if (q >= m) fail(c, "bad defined()"); push(c, &a, (Tok){ .k = TK_INT, .s = "0", .v.u = mac_find(c, t[q].s) != NULL }); j = q + p; } else push(c, &a, t[j]);
                    expand(c, a.t, a.n, &b, 0); PP p = { b.t, b.n, 0 }; r = pp_expr(c, &p, 0) != 0;
                }
            }
            if (!elif) { if (d == 64) fail(c, "#if nested too deep"); st[d].up = on; st[d].done = r; st[d++].on = r; on = on && r; } else { if (r) st[d - 1].done = true; on = st[d - 1].up && r; }
        } else if (!strcmp(w, "else")) { if (!d) fail(c, "#else without #if"); on = st[d - 1].up && !st[d - 1].done; st[d - 1].done = true; }
        else if (!strcmp(w, "endif")) { if (!d) fail(c, "#endif without #if"); on = st[--d].up; }
        else if (!on) continue;
        else if (!strcmp(w, "define")) {
            if (m < 2 || t[1].k != TK_ID) fail(c, "#define needs a name");
            Macro *q = mac_new(c, t[1].s); int j = 2; const char *raw = NULL; (void)raw;
            // "NAME(" chỉ là macro có tham số khi dấu ngoặc dính liền tên: tìm lại trong nguồn
            bool glued = false; if (m > 2 && t[2].s[0] == '(' && !t[2].s[1]) { const char *l = src; for (int z = 1; z < t[1].line && l; z++) { l = memchr(l, '\n', (size_t)(src + n - l)); l = l ? l + 1 : NULL; } size_t z = strlen(t[1].s); const char *f = l; while (f && (f = strstr(f, t[1].s)) && (f > src && (isalnum((u8)f[-1]) || f[-1] == '_'))) f += z; glued = f && f[z] == '('; }
            if (glued) { q->fn = true; for (j = 3; j < m && t[j].s[0] != ')'; j++) if (t[j].k == TK_ID) { if (q->np >= 32) fail(c, "too many macro parameters"); q->par[q->np++] = t[j].s; } j++; }
            for (; j < m; j++) push(c, &q->body, t[j]);
        } else if (!strcmp(w, "undef")) { Macro *q = m > 1 ? mac_find(c, t[1].s) : NULL; if (q) q->on = false; }
        else if (!strcmp(w, "error")) { char b[256] = ""; for (int j = 1; j < m; j++) { size_t l = strlen(b); snprintf(b + l, sizeof b - l, "%s ", t[j].s); } fail(c, "#error %s", b); }
        else if (!strcmp(w, "version")) {
            if (m < 2) fail(c, "#version needs a number"); c->ver = (int)t[1].v.u; const char *p = m > 2 ? t[2].s : ""; if (c->ver < 100 || c->ver > 460) fail(c, "version '%d' is not supported", c->ver);
            bool es = !strcmp(p, "es") || c->ver == 100; c->compat = c->ver < 140 || !strcmp(p, "compatibility"); mac_num(c, "__VERSION__", (u32)c->ver); if (es) mac_num(c, "GL_ES", 1);
            if (c->ver >= 150) mac_num(c, c->compat ? "GL_compatibility_profile" : "GL_core_profile", 1);
        }
        // #extension, #pragma, #line: không cần làm gì
    }
    if (d) fail(c, "missing #endif");
    if (!mac_find(c, atom(c, "__VERSION__"))) mac_num(c, "__VERSION__", 110);
}

// ======== kiểu ========
static GTy *ty_new(C *c, u8 b, int r, int cols) { GTy *t = mem(c, sizeof *t); t->b = b; t->r = (u8)r; t->c = (u8)cols; t->next = c->types; c->types = t; return t; }
static GTy *ty(C *c, int b, int r, int cols) { for (GTy *t = c->types; t; t = t->next) if (t->b == b && t->r == r && t->c == cols && b < GB_SAMPLER) return t; return ty_new(c, (u8)b, r, cols); }
static GTy *ty_arr(C *c, GTy *el, int len) { for (GTy *t = c->types; t; t = t->next) if (t->b == GB_ARRAY && t->el == el && t->len == len) return t; GTy *t = ty_new(c, GB_ARRAY, 1, 1); t->el = el; t->len = len; return t; }
static bool is_num(const GTy *t) { return t->b >= GB_BOOL && t->b <= GB_FLOAT; }
static bool is_mat(const GTy *t) { return t->c > 1; }
static int comps(const GTy *t) { return t->r * t->c; }
static bool same(const GTy *a, const GTy *b) { return a == b || (a->b == GB_ARRAY && b->b == GB_ARRAY && same(a->el, b->el) && (a->len == b->len || !a->len || !b->len)); }
static const char *ty_name(C *c, const GTy *t) {
    static const char *const v[] = { "void", "bool", "int", "uint", "float" }, *const p[] = { "", "bvec", "ivec", "uvec", "vec" };
    if (t->b == GB_ARRAY) return atomf(c, "%s[%d]", ty_name(c, t->el), t->len);
    if (t->b == GB_STRUCT) return t->name ? t->name : "struct"; if (t->b == GB_SAMPLER) return "sampler";
    if (t->c > 1) return atomf(c, "mat%dx%d", t->c, t->r); return t->r > 1 ? atomf(c, "%s%d", p[t->b], t->r) : v[t->b];
}
u32 gsl_align(const GTy *t, bool s4, bool row) {
    if (t->b == GB_ARRAY) { u32 a = gsl_align(t->el, s4, row); return s4 || a > 16 ? a : 16; }
    if (t->b == GB_STRUCT) { u32 a = 4; for (int k = 0; k < t->nf; k++) { u32 b = gsl_align(t->f[k].t, s4, t->f[k].row); if (b > a) a = b; } return s4 || a > 16 ? a : 16; }
    if (t->b == GB_SAMPLER) return 4;
    int n = t->c > 1 && row ? t->c : t->r; u32 a = n == 1 ? 4 : n == 2 ? 8 : 16; return t->c > 1 && !s4 ? 16 : a;
}
u32 gsl_size(const GTy *t, bool s4, bool row) {
    if (t->b == GB_ARRAY) return gsl_stride(t, s4, row) * (u32)(t->len ? t->len : 0);
    if (t->b == GB_STRUCT) { u32 n = 0, a = gsl_align(t, s4, row); for (int k = 0; k < t->nf; k++) { u32 b = gsl_align(t->f[k].t, s4, t->f[k].row); n = (n + b - 1) / b * b + gsl_size(t->f[k].t, s4, t->f[k].row); } return (n + a - 1) / a * a; }
    if (t->b == GB_SAMPLER) return 4;
    return t->c > 1 ? gsl_align(t, s4, row) * (row ? t->r : t->c) : t->r * 4u;
}
u32 gsl_stride(const GTy *t, bool s4, bool row) { u32 a = gsl_align(t, s4, row), n = gsl_size(t->el, s4, row); return (n + a - 1) / a * a; }
int gsl_slots(const GTy *t) { if (t->b == GB_ARRAY) return gsl_slots(t->el) * (t->len ? t->len : 1); if (t->b == GB_STRUCT) { int n = 0; for (int k = 0; k < t->nf; k++) n += gsl_slots(t->f[k].t); return n; } return t->c; }

static u32 tyid(C *c, GTy *t, int lay) { // lay 0: biến thường; 1: std140; 2: std430
    Spv *m = &c->m; if (t->b < GB_SAMPLER) {
        if (t->b == GB_VOID) return spv_void(m);
        u32 e = t->b == GB_FLOAT ? spv_float(m, 32) : t->b == GB_BOOL && !lay ? spv_bool(m) : spv_int(m, 32, t->b == GB_INT); e = spv_vec(m, e, t->r);
        return t->c > 1 ? SPV_TYPE(m, SpvOpTypeMatrix, e, t->c) : e;
    }
    if (t->b == GB_SAMPLER) return spv_int(m, 32, false);
    if (t->id[lay]) return t->id[lay];
    u32 id;
    if (t->b == GB_ARRAY) {
        if (!t->len && lay != 2) fail(c, "array size must be given");
        u32 e = tyid(c, t->el, lay), n = t->len ? spv_u(m, (u32)t->len) : 0; id = spv_id(m);
        if (n) SPV_OP(m, SPV_GLOBALS, SpvOpTypeArray, id, e, n); else SPV_OP(m, SPV_GLOBALS, SpvOpTypeRuntimeArray, id, e);
        if (lay) SPV_DECO(m, id, SpvDecorationArrayStride, gsl_stride(t, lay == 2, false));
    } else {
        u32 e[256]; int n = t->nf < 256 ? t->nf : 256; if (!n) fail(c, "empty struct"); for (int k = 0; k < n; k++) e[k + 1 < 256 ? k + 1 : 255] = tyid(c, t->f[k].t, lay);
        id = e[0] = spv_id(m); spv_op(m, SPV_GLOBALS, SpvOpTypeStruct, n + 1, e);
        if (lay) { u32 at = 0; for (int k = 0; k < n; k++) { GTy *f = t->f[k].t; u32 a = gsl_align(f, lay == 2, t->f[k].row); at = (at + a - 1) / a * a; if (t->f[k].off != ~0u) at = t->f[k].off; SPV_DECO_M(m, id, (u32)k, SpvDecorationOffset, at); at += gsl_size(f, lay == 2, t->f[k].row);
            while (f->b == GB_ARRAY) f = f->el;
            if (f->c > 1) { SPV_DECO_M(m, id, (u32)k, SpvDecorationMatrixStride, gsl_align(f, lay == 2, t->f[k].row)); SPV_DECO_M(m, id, (u32)k, t->f[k].row ? SpvDecorationRowMajor : SpvDecorationColMajor); } } }
    }
    t->id[lay] = id; return id;
}

// ======== giá trị ========
static void global(C *c, u32 id) { if (c->ngl == c->cgl) { int cap = c->cgl ? c->cgl * 2 : 64; u32 *n = mem(c, (size_t)cap * 4); if (c->ngl) memcpy(n, c->gl, (size_t)c->ngl * 4); c->gl = n; c->cgl = cap; } c->gl[c->ngl++] = id; }
static u32 gvar(C *c, int sc, u32 type) { u32 id = spv_var(&c->m, sc, type); global(c, id); return id; }
static u32 local(C *c, u32 type) { // biến trong hàm: gom lại, chèn vào khối đầu khi hàm xong
    u32 id = spv_id(&c->m), w[4] = { 4u << 16 | SpvOpVariable, spv_ptr(&c->m, SpvStorageClassFunction, type), id, SpvStorageClassFunction }; SpvBuf *b = &c->loc;
    if (b->n + 4 > b->cap) { size_t cap = b->cap ? b->cap * 2 : 256; u32 *n = realloc(b->w, cap * 4); if (!n) fail(c, "out of memory"); b->w = n; b->cap = cap; }
    memcpy(b->w + b->n, w, 16); b->n += 4; return id;
}
static void label(C *c, u32 id) { SPV_OP(&c->m, SPV_CODE, SpvOpLabel, id); c->label = id; c->dead = false; }
static void branch(C *c, u32 to) { if (!c->dead) SPV_OP(&c->m, SPV_CODE, SpvOpBranch, to); c->dead = true; }
static void wake(C *c) { if (c->dead) label(c, spv_id(&c->m)); }
static u32 num_id(C *c, int b, Num v) { return b == GB_BOOL ? spv_unique(&c->m, v.u ? SpvOpConstantTrue : SpvOpConstantFalse, true, 1, (u32[]){ spv_bool(&c->m) }) : b == GB_FLOAT ? spv_f(&c->m, v.f) : b == GB_INT ? spv_i(&c->m, v.i) : spv_u(&c->m, v.u); }
static u32 const_id(C *c, const GTy *t, const Num *v) {
    if (t->r == 1) return num_id(c, t->b, v[0]);
    if (t->c > 1) { u32 a[5]; a[0] = tyid(c, (GTy *)t, 0); GTy *col = ty(c, t->b, t->r, 1); for (int k = 0; k < t->c; k++) a[k + 1] = const_id(c, col, v + k * t->r); return spv_unique(&c->m, SpvOpConstantComposite, true, t->c + 1, a); }
    u32 a[5]; a[0] = tyid(c, (GTy *)t, 0); for (int k = 0; k < t->r; k++) a[k + 1] = num_id(c, t->b, v[k]); return spv_unique(&c->m, SpvOpConstantComposite, true, t->r + 1, a);
}
static u32 load_at(C *c, GTy *t, int sc, int lay, u32 base, u32 *idx, int n) { // đọc cả một giá trị; khối uniform thì đọc từng phần vì kiểu hai bên khác nhau
    Spv *m = &c->m;
    if (lay && (t->b == GB_ARRAY || t->b == GB_STRUCT)) {
        int k, z = t->b == GB_ARRAY ? t->len : t->nf; if (n > 14 || z > 1024 || !z) fail(c, "value too large to load from a block");
        u32 *e = mem(c, (size_t)z * 4 + 4), up[16]; memcpy(up, idx, (size_t)n * 4);
        for (k = 0; k < z; k++) { up[n] = t->b == GB_ARRAY ? spv_i(m, k) : spv_u(m, (u32)k); e[k] = load_at(c, t->b == GB_ARRAY ? t->el : t->f[k].t, sc, lay, base, up, n + 1); }
        return spv_val(m, SpvOpCompositeConstruct, tyid(c, t, 0), z, e);
    }
    u32 p = base, a[18]; if (n) { a[0] = base; memcpy(a + 1, idx, (size_t)n * 4); p = spv_val(m, SpvOpAccessChain, spv_ptr(m, sc, tyid(c, t, lay)), n + 1, a); }
    u32 v = SPV_VAL(m, SpvOpLoad, tyid(c, t, lay), p); if (!lay || t->b != GB_BOOL) return v;
    Num z[16] = { { 0 } }; GTy *u = ty(c, GB_UINT, t->r, 1); return SPV_VAL(m, SpvOpINotEqual, tyid(c, t, 0), v, const_id(c, u, z));
}
static u32 rv(C *c, Val *v) { // số của giá trị, đọc từ biến nếu cần
    if (v->id) return v->id;
    Spv *m = &c->m; if (v->k) return v->id = const_id(c, v->t, v->c);
    if (v->t->b == GB_SAMPLER) fail(c, "sampler cannot be used as a value"); if (v->blk) fail(c, "interface block '%s' cannot be used as a value", v->blk->name);
    if (!v->lv) fail(c, "expression has no value");
    GTy *t = v->t; // luôn là kiểu sau swizzle
    if (!v->ns) return v->id = load_at(c, t, v->sc, v->lay, v->base, v->idx, v->nidx);
    // swizzle: idx trỏ tới vector gốc, kiểu gốc cất ở c[0].u (số thành phần)
    GTy *src = ty(c, t->b, (int)v->c[0].u, 1); u32 x = load_at(c, src, v->sc, v->lay, v->base, v->idx, v->nidx);
    if (v->ns == 1) return v->id = SPV_VAL(m, SpvOpCompositeExtract, tyid(c, t, 0), x, v->sw[0]);
    u32 a[6] = { x, x }; for (int k = 0; k < v->ns; k++) a[2 + k] = v->sw[k]; return v->id = spv_val(m, SpvOpVectorShuffle, tyid(c, t, 0), 2 + v->ns, a);
}
static Val vid(GTy *t, u32 id) { return (Val){ .t = t, .id = id }; }
static Val vnum(C *c, int b, u32 u) { return (Val){ .t = ty(c, b, 1, 1), .k = true, .c[0].u = u }; }
static Val vint(C *c, i32 i) { return vnum(c, GB_INT, (u32)i); }
static Val vflt(C *c, float f) { Num n = { .f = f }; return vnum(c, GB_FLOAT, n.u); }
static Val vlv(GTy *t, int sc, u32 base) { return (Val){ .t = t, .lv = true, .sc = sc, .base = base }; }
static void store(C *c, Val *d, u32 v) {
    if (!d->lv || d->bad_idx || d->sc == SpvStorageClassInput || d->sc == SpvStorageClassUniform) fail(c, "left side of assignment cannot be written");
    Spv *m = &c->m; u32 a[14]; a[0] = d->base; memcpy(a + 1, d->idx, sizeof d->idx);
    if (d->sc == SpvStorageClassOutput && d->base == c->pos) c->pos_w = true;
    if (!d->ns) { u32 p = d->nidx ? spv_val(m, SpvOpAccessChain, spv_ptr(m, d->sc, tyid(c, d->t, d->lay)), d->nidx + 1, a) : d->base; if (d->lay && d->t->b == GB_BOOL) { Num z[4] = { { 0 } }, o[4] = { { .u = 1 }, { .u = 1 }, { .u = 1 }, { .u = 1 } }; GTy *u = ty(c, GB_UINT, d->t->r, 1); v = SPV_VAL(m, SpvOpSelect, tyid(c, u, 0), v, const_id(c, u, o), const_id(c, u, z)); } SPV_OP(m, SPV_CODE, SpvOpStore, p, v); return; }
    GTy *one = ty(c, d->t->b, 1, 1);
    for (int k = 0; k < d->ns; k++) { a[1 + d->nidx] = spv_u(m, d->sw[k]); u32 p = spv_val(m, SpvOpAccessChain, spv_ptr(m, d->sc, tyid(c, one, d->lay)), d->nidx + 2, a); SPV_OP(m, SPV_CODE, SpvOpStore, p, d->ns == 1 ? v : SPV_VAL(m, SpvOpCompositeExtract, tyid(c, one, 0), v, (u32)k)); }
}
static Num num_conv(Num v, int from, int to) {
    if (from == to) return v;
    Num r = { 0 }; if (to == GB_BOOL) r.u = from == GB_FLOAT ? v.f != 0 : v.u != 0;
    else if (to == GB_FLOAT) r.f = from == GB_INT ? (float)v.i : from == GB_BOOL ? (float)(v.u != 0) : (float)v.u;
    else if (from == GB_FLOAT) { double d = v.f; r.u = to == GB_INT ? (u32)(i32)(d > 2147483647.0 ? 2147483647.0 : d < -2147483648.0 ? -2147483648.0 : d != d ? 0 : d) : d < 0 ? (u32)(i32)(d < -2147483648.0 ? -2147483648.0 : d) : d > 4294967295.0 ? ~0u : (u32)d; }
    else r.u = from == GB_BOOL ? v.u != 0 : v.u;
    return r;
}
static Val conv(C *c, Val v, int b) { // đổi kiểu từng thành phần, giữ hình dạng
    if (v.t->b == b) return v;
    if (!is_num(v.t)) fail(c, "cannot convert '%s'", ty_name(c, v.t));
    GTy *t = ty(c, b, v.t->r, v.t->c); if (v.k) { Val r = { .t = t, .k = true }; for (int k = 0; k < comps(t); k++) r.c[k] = num_conv(v.c[k], v.t->b, b); return r; }
    Spv *m = &c->m; u32 x = rv(c, &v), T = tyid(c, t, 0); int f = v.t->b; Num z[16] = { { 0 } }, o[16];
    if (is_mat(t)) fail(c, "cannot convert matrix");
    if (b == GB_BOOL) return vid(t, f == GB_FLOAT ? SPV_VAL(m, SpvOpFUnordNotEqual, T, x, const_id(c, v.t, z)) : SPV_VAL(m, SpvOpINotEqual, T, x, const_id(c, v.t, z)));
    if (f == GB_BOOL) { for (int k = 0; k < 16; k++) if (b == GB_FLOAT) o[k].f = 1; else o[k].u = 1; return vid(t, SPV_VAL(m, SpvOpSelect, T, x, const_id(c, t, o), const_id(c, t, z))); }
    int op = b == GB_FLOAT ? f == GB_INT ? SpvOpConvertSToF : SpvOpConvertUToF : f == GB_FLOAT ? b == GB_INT ? SpvOpConvertFToS : SpvOpConvertFToU : SpvOpBitcast; return vid(t, SPV_VAL(m, op, T, x));
}
static Val coerce(C *c, Val v, GTy *t) { // đổi ngầm khi gán, truyền tham số
    if (same(v.t, t)) return v;
    if (is_num(v.t) && is_num(t) && v.t->r == t->r && v.t->c == t->c && v.t->b != GB_BOOL && t->b != GB_BOOL && t->b >= v.t->b) return conv(c, v, t->b);
    fail(c, "cannot convert from '%s' to '%s'", ty_name(c, v.t), ty_name(c, t));
}
static Val swz(C *c, Val v, const u8 *s, int n) {
    GTy *t = ty(c, v.t->b, n, 1);
    if (v.k) { Val r = { .t = t, .k = true }; for (int k = 0; k < n; k++) r.c[k] = v.c[s[k]]; return r; }
    if (v.lv && !v.id) { Val r = v; if (!r.ns) r.c[0].u = v.t->r; bool dup = false; for (int k = 0; k < n; k++) { r.sw[k] = v.ns ? v.sw[s[k]] : s[k]; for (int j = 0; j < k; j++) dup |= r.sw[j] == r.sw[k]; } r.ns = (u8)n; r.t = t; r.bad_idx |= dup; if (v.t->r == 1 && !v.ns) { r = v; if (n > 1) { u32 x = rv(c, &v), a[4] = { x, x, x, x }; return vid(t, spv_val(&c->m, SpvOpCompositeConstruct, tyid(c, t, 0), n, a)); } } return r; }
    u32 x = rv(c, &v); if (v.t->r == 1) { if (n == 1) return v; u32 a[4] = { x, x, x, x }; return vid(t, spv_val(&c->m, SpvOpCompositeConstruct, tyid(c, t, 0), n, a)); }
    if (n == 1) return vid(t, SPV_VAL(&c->m, SpvOpCompositeExtract, tyid(c, t, 0), x, s[0]));
    u32 a[6] = { x, x }; for (int k = 0; k < n; k++) a[2 + k] = s[k]; return vid(t, spv_val(&c->m, SpvOpVectorShuffle, tyid(c, t, 0), 2 + n, a));
}
static Val comp(C *c, Val *v, int k) { // thành phần thứ k theo thứ tự cột
    if (v->k) return (Val){ .t = ty(c, v->t->b, 1, 1), .k = true, .c[0] = v->c[k] };
    if (v->t->r == 1 && v->t->c == 1) return *v;
    u32 x = rv(c, v); GTy *t = ty(c, v->t->b, 1, 1); if (v->t->c > 1) return vid(t, SPV_VAL(&c->m, SpvOpCompositeExtract, tyid(c, t, 0), x, (u32)(k / v->t->r), (u32)(k % v->t->r)));
    return vid(t, SPV_VAL(&c->m, SpvOpCompositeExtract, tyid(c, t, 0), x, (u32)k));
}
static Val splat(C *c, Val v, int n) { static const u8 z[4]; return n == 1 || v.t->r > 1 ? v : swz(c, v, z, n); }

// ======== đọc từ ========
static const Tok *pk(C *c) { return &c->t[c->at]; }
static bool is(C *c, const char *s) { const Tok *t = pk(c); return (t->k == TK_OP || t->k == TK_ID) && !strcmp(t->s, s); }
static bool eat(C *c, const char *s) { if (!is(c, s)) return false; c->at++; return true; }
static void need(C *c, const char *s) { if (!eat(c, s)) fail(c, "syntax error, unexpected '%s', expecting '%s'", pk(c)->k == TK_END ? "end of file" : pk(c)->s, s); }
static const char *ident(C *c) { if (pk(c)->k != TK_ID) fail(c, "syntax error, unexpected '%s', expecting a name", pk(c)->k == TK_END ? "end of file" : pk(c)->s); return c->t[c->at++].s; }

static Sym *sym_find(C *c, const char *s) { for (int k = c->ns; k-- > 0;) if (c->sy[k].name == s) return &c->sy[k]; return NULL; }
static Sym *sym_add(C *c, const char *s, int kind, GTy *t) {
    if (c->ns == c->cs) { int cap = c->cs ? c->cs * 2 : 256; Sym *n = mem(c, (size_t)cap * sizeof *n); if (c->ns) memcpy(n, c->sy, (size_t)c->ns * sizeof *n); c->sy = n; c->cs = cap; }
    Sym *y = &c->sy[c->ns++]; memset(y, 0, sizeof *y); y->name = s; y->kind = kind; y->t = t; y->gv = -1; return y;
}
static GVar *gv_add(C *c, int kind, const char *name, GTy *t) {
    GUnit *u = c->u; for (int k = 0; k < u->nv; k++) if (u->v[k].kind == kind && !strcmp(u->v[k].name, name)) return &u->v[k];
    if (u->nv == u->cv) { int cap = u->cv ? u->cv * 2 : 32; GVar *n = mem(c, (size_t)cap * sizeof *n); if (u->nv) memcpy(n, u->v, (size_t)u->nv * sizeof *n); u->v = n; u->cv = cap; }
    GVar *v = &u->v[u->nv++]; *v = (GVar){ .name = name, .t = t, .kind = kind, .loc = -1, .binding = -1, .index = -1 }; return v;
}
static int place(C *c, int kind, const char *name, int dflt) { return c->ln && c->ln->loc ? c->ln->loc(c->ln->who, kind, name) : dflt; }

static Val expr(C *c); static Val assign(C *c); static Val unary(C *c); static bool type_start(C *c); static GTy *type_spec(C *c); static void decl_global(C *c); static void statement(C *c);
static Val index_val(C *c, Val v, Val i);
static int const_int(C *c) { Val v = assign(c); if (!v.k || v.t->b == GB_FLOAT || comps(v.t) != 1) fail(c, "constant integer expression required"); return v.c[0].i; }

// ---- khối uniform thường ----
static Val uniform_ref(C *c, const char *name, GTy *t) {
    int j = -1; GUnit *u = c->u; for (int k = 0; k < c->nm; k++) if (c->mty[k] == t && !strcmp((const char *)u->v[c->mrow[k]].name, name)) j = k;
    if (j < 0) {
        if (c->nm == c->cm) { int cap = c->cm ? c->cm * 2 : 64; GTy **a = mem(c, (size_t)cap * sizeof *a); u32 *b = mem(c, (size_t)cap * 4); int *d = mem(c, (size_t)cap * 4); if (c->nm) { memcpy(a, c->mty, (size_t)c->nm * sizeof *a); memcpy(b, c->mo, (size_t)c->nm * 4); memcpy(d, c->mrow, (size_t)c->nm * 4); } c->mty = a; c->mo = b; c->mrow = d; c->cm = cap; }
        gv_add(c, GV_UNIFORM, name, t); int g = 0; while (strcmp(u->v[g].name, name) || u->v[g].kind != GV_UNIFORM) g++;
        j = c->nm++; c->mty[j] = t; c->mrow[j] = g; int o = place(c, GV_UNIFORM, name, -1); if (o < 0) { u32 at = 0; if (j) { at = c->mo[j - 1] + gsl_size(c->mty[j - 1], false, false); } o = (int)((at + 15) & ~15u); } c->mo[j] = (u32)o;
        if (!c->ubo) { c->ubo = spv_id(&c->m); global(c, c->ubo); }
    }
    Val v = vlv(t, SpvStorageClassUniform, c->ubo); v.lay = 1; v.idx[v.nidx++] = spv_u(&c->m, (u32)j); return v;
}
static bool has_sampler(const GTy *t) { if (t->b == GB_ARRAY) return has_sampler(t->el); if (t->b == GB_STRUCT) for (int k = 0; k < t->nf; k++) if (has_sampler(t->f[k].t)) return true; return t->b == GB_SAMPLER; }
static u32 img_type(C *c, const GTy *t) {
    Spv *m = &c->m; u32 f = t->comp == 0 ? spv_float(m, 32) : spv_int(m, 32, t->comp == 1); static const u8 dim[] = { [DIM_TBUF] = SpvDimBuffer, [DIM_1D] = SpvDim1D, [DIM_1DA] = SpvDim1D, [DIM_2D] = SpvDim2D, [DIM_2DA] = SpvDim2D, [DIM_2DMS] = SpvDim2D, [DIM_2DMSA] = SpvDim2D, [DIM_3D] = SpvDim3D, [DIM_CUBE] = SpvDimCube, [DIM_CUBEA] = SpvDimCube };
    bool arr = t->dim == DIM_1DA || t->dim == DIM_2DA || t->dim == DIM_2DMSA || t->dim == DIM_CUBEA, ms = t->dim == DIM_2DMS || t->dim == DIM_2DMSA;
    if (t->dim == DIM_TBUF) spv_cap(m, SpvCapabilitySampledBuffer); if (t->dim == DIM_1D || t->dim == DIM_1DA) spv_cap(m, SpvCapabilitySampled1D); if (t->dim == DIM_CUBEA) spv_cap(m, SpvCapabilitySampledCubeArray);
    return SPV_TYPE(m, SpvOpTypeImage, f, dim[t->dim], 0, arr, ms, 1, SpvImageFormatUnknown);
}
static Val sampler_ref(C *c, const char *name, GTy *t) { // t: sampler hoặc mảng sampler. Mỗi tên một thanh ghi t và s cùng số
    for (int k = 0; k < c->nsamp; k++) if (c->samp[k].name == name) return (Val){ .t = t, .base = c->samp[k].id, .id2 = c->samp[k].id2 };
    GTy *e = t; int n = 1; while (e->b == GB_ARRAY) { n *= e->len ? e->len : 1; e = e->el; }
    GVar *g = gv_add(c, GV_SAMPLER, name, t); int nres = c->u->sh.res_n, reg = place(c, GV_SAMPLER, name, -1); if (reg < 0) { reg = 0; for (int k = 0; k < nres; k++) if (c->u->sh.res[k].cls == RES_SRV) reg += (int)(c->u->sh.res[k].count ? c->u->sh.res[k].count : 1); }
    if (reg + n > 16) fail(c, "too many samplers in one shader (limit 16)");
    g->reg = reg; Spv *m = &c->m; u32 it = img_type(c, e), T = it, S = spv_unique(m, SpvOpTypeSampler, false, 0, NULL);
    if (n > 1) { u32 len = spv_u(m, (u32)n); T = SPV_TYPE(m, SpvOpTypeArray, it, len); S = SPV_TYPE(m, SpvOpTypeArray, S, len); }
    ShRes r[2] = { { .cls = RES_SRV, .dim = e->dim, .comp = e->comp, .compare = e->shadow, .reg = (u32)reg, .count = (u32)n, .read = 1 }, { .cls = RES_SAMPLER, .reg = (u32)reg, .count = (u32)n, .compare = e->shadow } }; int nr = e->dim == DIM_TBUF || e->dim == DIM_2DMS || e->dim == DIM_2DMSA ? 1 : 2;
    ShRes *a = realloc(c->u->sh.res, (size_t)(nres + 2) * sizeof *a); if (!a) fail(c, "out of memory"); c->u->sh.res = a; u32 id[2] = { 0, 0 };
    for (int k = 0; k < nr; k++) { ShLoc l; if (!c->o.locate(c->o.who, c->stage, &r[k], &l)) fail(c, "no room for sampler '%s'", name); id[k] = gvar(c, SpvStorageClassUniformConstant, k ? S : T); SPV_DECO(m, id[k], SpvDecorationDescriptorSet, l.set); SPV_DECO(m, id[k], SpvDecorationBinding, l.binding); a[c->u->sh.res_n++] = r[k]; }
    if (c->nsamp < 32) { c->samp[c->nsamp].name = name; c->samp[c->nsamp].id = id[0]; c->samp[c->nsamp++].id2 = id[1]; }
    return (Val){ .t = t, .base = id[0], .id2 = id[1] };
}

// ======== biểu thức ========
static void insert(C *c, size_t at, const u32 *w, int n) { SpvBuf *b = &c->m.s[SPV_CODE]; for (int k = 0; k < n; k++) spv_put(&c->m, SPV_CODE, 0); if (c->m.oom) fail(c, "out of memory"); memmove(b->w + at + n, b->w + at, (b->n - at - (size_t)n) * 4); memcpy(b->w + at, w, (size_t)n * 4); }
static bool pure(C *c, size_t from) { // đoạn mã vừa sinh có thể chạy thừa mà không ai biết
    SpvBuf *b = &c->m.s[SPV_CODE]; if (b->n - from > 160) return false;
    for (size_t k = from; k < b->n; k += b->w[k] >> 16) { u32 op = b->w[k] & 0xffff; if (op == SpvOpStore || op == SpvOpFunctionCall || op == SpvOpLabel || op == SpvOpImageWrite || (op >= SpvOpAtomicLoad && op <= SpvOpAtomicXor) || op == SpvOpTerminateInvocation || op == SpvOpDemoteToHelperInvocation || op == SpvOpEmitVertex) return false; if (!(b->w[k] >> 16)) return false; }
    return true;
}
static int unify(C *c, Val *a, Val *b) { // cùng kiểu số
    if (!is_num(a->t) || !is_num(b->t)) fail(c, "wrong operand types '%s' and '%s'", ty_name(c, a->t), ty_name(c, b->t));
    int k = a->t->b > b->t->b ? a->t->b : b->t->b; if ((a->t->b == GB_BOOL) != (b->t->b == GB_BOOL)) fail(c, "wrong operand types '%s' and '%s'", ty_name(c, a->t), ty_name(c, b->t));
    *a = conv(c, *a, k); *b = conv(c, *b, k); return k;
}
static Val vnot(C *c, Val v) { if (v.k) { v.c[0].u = !v.c[0].u; v.id = 0; return v; } return vid(v.t, SPV_VAL(&c->m, SpvOpLogicalNot, tyid(c, v.t, 0), rv(c, &v))); }
static Val rebuild(C *c, GTy *t, u32 *e, int n) { return vid(t, spv_val(&c->m, SpvOpCompositeConstruct, tyid(c, t, 0), n, e)); }
static Val member(C *c, Val v, int k) { // trường của struct
    GTy *s = v.t, *t = s->f[k].t; const char *path = v.path ? atomf(c, "%s.%s", v.path, s->f[k].name) : NULL;
    if (path && t->b == GB_SAMPLER) return sampler_ref(c, path, t);
    if (path && t->b == GB_ARRAY && has_sampler(t)) { GTy *e = t; while (e->b == GB_ARRAY) e = e->el; if (e->b == GB_SAMPLER) return sampler_ref(c, path, t); }
    if (v.lv && !v.id) { if (v.nidx >= 12) fail(c, "expression too deep"); v.idx[v.nidx++] = spv_u(&c->m, (u32)k); v.t = t; v.path = path && has_sampler(t) ? path : NULL; return v; }
    Val r = vid(t, SPV_VAL(&c->m, SpvOpCompositeExtract, tyid(c, t, 0), rv(c, &v), (u32)k)); return r;
}
static Val index_val(C *c, Val v, Val i) {
    Spv *m = &c->m; if (i.t->b == GB_FLOAT || i.t->b == GB_BOOL || comps(i.t) != 1) fail(c, "array index must be an integer");
    if (!i.k) c->dyn++;
    if (v.blk) { if (!v.blk->arr || v.nidx) fail(c, "'%s' is not an array", v.blk->inst); v.idx[v.nidx++] = rv(c, &i); return v; }
    GTy *t = v.t; int len = t->b == GB_ARRAY ? t->len : is_mat(t) ? t->c : is_num(t) && t->r > 1 ? t->r : -1; if (len < 0) fail(c, "'%s' cannot be indexed", ty_name(c, t));
    if (i.k && len && (i.c[0].i < 0 || i.c[0].i >= len)) fail(c, "index %d out of range (size %d)", i.c[0].i, len);
    GTy *e = t->b == GB_ARRAY ? t->el : is_mat(t) ? ty(c, t->b, t->r, 1) : ty(c, t->b, 1, 1);
    GTy *leaf = t; while (leaf->b == GB_ARRAY) leaf = leaf->el;
    if (leaf->b == GB_SAMPLER) { if (v.nidx) { Val n = vint(c, len); Val w = vid(i.t, 0); (void)n; (void)w; fail(c, "arrays of arrays of samplers are not supported"); } if (!i.k) spv_cap(m, SpvCapabilitySampledImageArrayDynamicIndexing); v.idx[v.nidx++] = rv(c, &i); v.t = e; return v; }
    if (v.path) { if (i.k) v.path = atomf(c, "%s[%d]", v.path, i.c[0].i); else v.path = NULL; }
    if (is_num(t) && v.k) { int n = comps(e); if (i.k) { Val r = { .t = e, .k = true }; memcpy(r.c, v.c + i.c[0].i * n, (size_t)n * sizeof(Num)); return r; } rv(c, &v); v.k = false; v.kid = true; }
    if (is_num(t) && !is_mat(t)) {
        if (i.k) { u8 s = (u8)i.c[0].i; if (!v.lv || v.id || v.ns) return swz(c, v, &s, 1); }
        else if (!v.lv || v.id || v.ns) return vid(e, SPV_VAL(m, SpvOpVectorExtractDynamic, tyid(c, e, 0), rv(c, &v), rv(c, &i)));
    }
    if (v.lv && !v.id) { if (v.nidx >= 12) fail(c, "expression too deep"); v.idx[v.nidx++] = rv(c, &i); v.t = e; return v; }
    u32 x = rv(c, &v); if (i.k) { Val r = vid(e, SPV_VAL(m, SpvOpCompositeExtract, tyid(c, e, 0), x, (u32)i.c[0].i)); return r; }
    u32 var = 0; int sc = SpvStorageClassFunction; if (v.kid || v.k) { for (int k = 0; k < c->nspill; k++) if (c->spill[k].id == x) var = c->spill[k].var; sc = SpvStorageClassPrivate;
        if (!var) { var = spv_id(m); SPV_OP(m, SPV_GLOBALS, SpvOpVariable, spv_ptr(m, sc, tyid(c, t, 0)), var, (u32)sc, x); global(c, var); if (c->nspill < 64) { c->spill[c->nspill].id = x; c->spill[c->nspill++].var = var; } } }
    else { var = local(c, tyid(c, t, 0)); SPV_OP(m, SPV_CODE, SpvOpStore, var, x); }
    Val r = vlv(t, sc, var); r.bad_idx = true; r.idx[r.nidx++] = rv(c, &i); r.t = e; return r;
}
static Val equal(C *c, Val a, Val b, bool ne) {
    Spv *m = &c->m; GTy *bt = ty(c, GB_BOOL, 1, 1);
    if (a.t->b == GB_ARRAY || a.t->b == GB_STRUCT) {
        if (!same(a.t, b.t)) fail(c, "cannot compare '%s' with '%s'", ty_name(c, a.t), ty_name(c, b.t));
        int n = a.t->b == GB_ARRAY ? a.t->len : a.t->nf; u32 r = 0; Val x = vid(a.t, rv(c, &a)), y = vid(b.t, rv(c, &b));
        for (int k = 0; k < n; k++) { GTy *e = a.t->b == GB_ARRAY ? a.t->el : a.t->f[k].t; Val p = vid(e, SPV_VAL(m, SpvOpCompositeExtract, tyid(c, e, 0), x.id, (u32)k)), q = vid(e, SPV_VAL(m, SpvOpCompositeExtract, tyid(c, e, 0), y.id, (u32)k)), z = equal(c, p, q, false); u32 w = rv(c, &z); r = r ? SPV_VAL(m, SpvOpLogicalAnd, spv_bool(m), r, w) : w; }
        Val v = vid(bt, r); return ne ? vnot(c, v) : v;
    }
    int k = unify(c, &a, &b); if (a.t != b.t) fail(c, "cannot compare '%s' with '%s'", ty_name(c, a.t), ty_name(c, b.t));
    if (a.k && b.k) { bool eq = true; for (int j = 0; j < comps(a.t); j++) eq &= k == GB_FLOAT ? a.c[j].f == b.c[j].f : a.c[j].u == b.c[j].u; return vnum(c, GB_BOOL, eq != ne); }
    if (is_mat(a.t)) { u32 r = 0; for (int j = 0; j < a.t->c; j++) { Val z = equal(c, index_val(c, vid(a.t, rv(c, &a)), vint(c, j)), index_val(c, vid(b.t, rv(c, &b)), vint(c, j)), false); r = r ? SPV_VAL(m, SpvOpLogicalAnd, spv_bool(m), r, rv(c, &z)) : rv(c, &z); } Val v = vid(bt, r); return ne ? vnot(c, v) : v; }
    GTy *vt = ty(c, GB_BOOL, a.t->r, 1); int op = k == GB_FLOAT ? ne ? SpvOpFUnordNotEqual : SpvOpFOrdEqual : k == GB_BOOL ? ne ? SpvOpLogicalNotEqual : SpvOpLogicalEqual : ne ? SpvOpINotEqual : SpvOpIEqual;
    u32 r = SPV_VAL(m, op, tyid(c, vt, 0), rv(c, &a), rv(c, &b)); if (a.t->r > 1) r = SPV_VAL(m, ne ? SpvOpAny : SpvOpAll, spv_bool(m), r); return vid(bt, r);
}
static Val bin(C *c, const char *op, Val a, Val b) {
    Spv *m = &c->m; char o = op[0], o2 = op[1];
    if ((o == '=' || o == '!') && o2 == '=') return equal(c, a, b, o == '!');
    if (o == '^' && o2 == '^') { if (a.t->b != GB_BOOL || b.t->b != GB_BOOL) fail(c, "'^^' needs bool"); return equal(c, a, b, true); }
    bool shift = (o == '<' || o == '>') && o2 == o;
    if (!is_num(a.t) || !is_num(b.t) || a.t->b == GB_BOOL || b.t->b == GB_BOOL) fail(c, "wrong operand types for '%s': '%s' and '%s'", op, ty_name(c, a.t), ty_name(c, b.t));
    int k = shift ? a.t->b : unify(c, &a, &b); if (shift) b = conv(c, b, a.t->b);
    if (k == GB_FLOAT && (shift || strchr("%&|^", o))) fail(c, "'%s' does not operate on float", op);
    if ((o == '<' || o == '>') && !shift) {
        if (comps(a.t) != 1 || comps(b.t) != 1) fail(c, "'%s' needs scalars", op); GTy *t = ty(c, GB_BOOL, 1, 1); bool lt = o == '<', eq = o2 == '=';
        if (a.k && b.k) { bool r = k == GB_FLOAT ? lt ? eq ? a.c[0].f <= b.c[0].f : a.c[0].f < b.c[0].f : eq ? a.c[0].f >= b.c[0].f : a.c[0].f > b.c[0].f : k == GB_INT ? lt ? eq ? a.c[0].i <= b.c[0].i : a.c[0].i < b.c[0].i : eq ? a.c[0].i >= b.c[0].i : a.c[0].i > b.c[0].i : lt ? eq ? a.c[0].u <= b.c[0].u : a.c[0].u < b.c[0].u : eq ? a.c[0].u >= b.c[0].u : a.c[0].u > b.c[0].u; return vnum(c, GB_BOOL, r); }
        int q = k == GB_FLOAT ? lt ? eq ? SpvOpFOrdLessThanEqual : SpvOpFOrdLessThan : eq ? SpvOpFOrdGreaterThanEqual : SpvOpFOrdGreaterThan : k == GB_INT ? lt ? eq ? SpvOpSLessThanEqual : SpvOpSLessThan : eq ? SpvOpSGreaterThanEqual : SpvOpSGreaterThan : lt ? eq ? SpvOpULessThanEqual : SpvOpULessThan : eq ? SpvOpUGreaterThanEqual : SpvOpUGreaterThan;
        return vid(t, SPV_VAL(m, q, tyid(c, t, 0), rv(c, &a), rv(c, &b)));
    }
    bool sa = comps(a.t) == 1, sb = comps(b.t) == 1;
    if (o == '*' && (is_mat(a.t) || is_mat(b.t)) && !sa && !sb) {
        GTy *t; int q; if (is_mat(a.t) && is_mat(b.t)) { if (a.t->c != b.t->r) goto bad; t = ty(c, GB_FLOAT, a.t->r, b.t->c); q = SpvOpMatrixTimesMatrix; } else if (is_mat(a.t)) { if (a.t->c != b.t->r) goto bad; t = ty(c, GB_FLOAT, a.t->r, 1); q = SpvOpMatrixTimesVector; } else { if (a.t->r != b.t->r) goto bad; t = ty(c, GB_FLOAT, b.t->c, 1); q = SpvOpVectorTimesMatrix; }
        return vid(t, SPV_VAL(m, q, tyid(c, t, 0), rv(c, &a), rv(c, &b)));
    }
    GTy *t = sa ? b.t : a.t; if (!sa && !sb && a.t != b.t) goto bad; if (shift && sa && !sb) goto bad;
    if (a.k && b.k) {
        Val r = { .t = t, .k = true };
        for (int j = 0; j < comps(t); j++) { Num x = a.c[sa ? 0 : j], y = b.c[sb ? 0 : j], z = { 0 };
            if (k == GB_FLOAT) z.f = o == '+' ? x.f + y.f : o == '-' ? x.f - y.f : o == '*' ? x.f * y.f : x.f / y.f;
            else switch (o) { case '+': z.u = x.u + y.u; break; case '-': z.u = x.u - y.u; break; case '*': z.u = x.u * y.u; break; case '&': z.u = x.u & y.u; break; case '|': z.u = x.u | y.u; break; case '^': z.u = x.u ^ y.u; break; case '<': z.u = x.u << (y.u & 31); break;
                case '>': if (k == GB_INT) z.i = x.i >> (y.u & 31); else z.u = x.u >> (y.u & 31); break; default: if (!y.u) z.u = 0; else if (k == GB_INT) z.i = y.i == -1 ? o == '/' ? (i32)(0u - x.u) : 0 : o == '/' ? x.i / y.i : x.i % y.i; else z.u = o == '/' ? x.u / y.u : x.u % y.u; }
            r.c[j] = z; }
        return r;
    }
    u32 T = tyid(c, t, 0);
    if (k == GB_FLOAT && o == '*' && sa != sb && !is_mat(t)) { Val *v = sa ? &b : &a, *s = sa ? &a : &b; return vid(t, SPV_VAL(m, SpvOpVectorTimesScalar, T, rv(c, v), rv(c, s))); }
    if (is_mat(t)) {
        if (o == '*' && sa != sb) return vid(t, SPV_VAL(m, SpvOpMatrixTimesScalar, T, rv(c, sa ? &b : &a), rv(c, sa ? &a : &b)));
        u32 e[4]; u32 ia = rv(c, &a), ib = rv(c, &b); GTy *col = ty(c, GB_FLOAT, t->r, 1);
        for (int j = 0; j < t->c; j++) { Val x = sa ? a : index_val(c, vid(t, ia), vint(c, j)), y = sb ? b : index_val(c, vid(t, ib), vint(c, j)); Val z = bin(c, op, x.t == col ? x : splat(c, x, t->r), y.t == col ? y : splat(c, y, t->r)); e[j] = rv(c, &z); }
        return rebuild(c, t, e, t->c);
    }
    a = splat(c, a, t->r); b = splat(c, b, t->r); int q;
    switch (o) { case '+': q = k == GB_FLOAT ? SpvOpFAdd : SpvOpIAdd; break; case '-': q = k == GB_FLOAT ? SpvOpFSub : SpvOpISub; break; case '*': q = k == GB_FLOAT ? SpvOpFMul : SpvOpIMul; break; case '/': q = k == GB_FLOAT ? SpvOpFDiv : k == GB_INT ? SpvOpSDiv : SpvOpUDiv; break;
        case '%': q = k == GB_INT ? SpvOpSRem : SpvOpUMod; break; case '&': q = SpvOpBitwiseAnd; break; case '|': q = SpvOpBitwiseOr; break; case '^': q = SpvOpBitwiseXor; break; case '<': q = SpvOpShiftLeftLogical; break; default: q = k == GB_INT ? SpvOpShiftRightArithmetic : SpvOpShiftRightLogical; }
    return vid(t, SPV_VAL(m, q, T, rv(c, &a), rv(c, &b)));
bad: fail(c, "wrong operand types for '%s': '%s' and '%s'", op, ty_name(c, a.t), ty_name(c, b.t));
}

// ---- hàm dựng ----
static Val construct(C *c, GTy *t, Val *a, int n) {
    Spv *m = &c->m;
    if (t->b == GB_ARRAY || t->b == GB_STRUCT) {
        int want = t->b == GB_ARRAY ? t->len ? t->len : n : t->nf; if (n != want || n > 1000) fail(c, "constructor of '%s' needs %d values", ty_name(c, t), want); if (t->b == GB_ARRAY && !t->len) t = ty_arr(c, t->el, n);
        u32 *e = mem(c, (size_t)(n + 2) * 4); bool k = true; for (int j = 0; j < n; j++) { a[j] = coerce(c, a[j], t->b == GB_ARRAY ? t->el : t->f[j].t); e[j + 1] = rv(c, &a[j]); k &= a[j].k || a[j].kid; }
        if (k) { e[0] = tyid(c, t, 0); u32 id = spv_id(m); spv_put(m, SPV_GLOBALS, (u32)(n + 3) << 16 | SpvOpConstantComposite); spv_put(m, SPV_GLOBALS, e[0]); spv_put(m, SPV_GLOBALS, id); for (int j = 0; j < n; j++) spv_put(m, SPV_GLOBALS, e[j + 1]); Val v = vid(t, id); v.kid = true; return v; }
        return rebuild(c, t, e + 1, n);
    }
    if (!is_num(t)) fail(c, "cannot construct '%s'", ty_name(c, t)); if (!n) fail(c, "constructor of '%s' needs values", ty_name(c, t));
    int need_n = comps(t); for (int j = 0; j < n; j++) if (!is_num(a[j].t)) fail(c, "cannot construct '%s' from '%s'", ty_name(c, t), ty_name(c, a[j].t));
    if (n == 1 && a[0].t->r == t->r && a[0].t->c == t->c) return conv(c, a[0], t->b);
    Val e[16]; int k = 0; Num zero = { 0 }, one = { .f = 1 };
    if (n == 1 && comps(a[0].t) == 1) { Val s = conv(c, a[0], t->b); if (!is_mat(t)) return splat(c, s, t->r); for (int j = 0; j < need_n; j++) e[k++] = j / t->r == j % t->r ? s : vflt(c, 0); }
    else if (n == 1 && is_mat(t) && is_mat(a[0].t)) { a[0].id = a[0].k ? 0 : rv(c, &a[0]); for (int j = 0; j < need_n; j++) { int x = j / t->r, y = j % t->r; e[k++] = x < a[0].t->c && y < a[0].t->r ? comp(c, &a[0], x * a[0].t->r + y) : (Val){ .t = ty(c, GB_FLOAT, 1, 1), .k = true, .c[0] = x == y ? one : zero }; } }
    else {
        if (!is_mat(t) && n > 0) { // đủ vector con thì ghép thẳng, khỏi tách từng số
            int sum = 0; bool ok = true, allk = true; for (int j = 0; j < n; j++) { sum += comps(a[j].t); ok &= !is_mat(a[j].t); allk &= a[j].k; }
            if (ok && !allk && sum == need_n) { u32 w[4]; for (int j = 0; j < n; j++) { Val v = conv(c, a[j], t->b); w[j] = rv(c, &v); } return rebuild(c, t, w, n); }
        }
        for (int j = 0; j < n && k < need_n; j++) { if (!a[j].k) rv(c, &a[j]); for (int q = 0; q < comps(a[j].t) && k < need_n; q++) e[k++] = conv(c, comp(c, &a[j], q), t->b); if (k == need_n && j + 1 < n) fail(c, "too many values in constructor of '%s'", ty_name(c, t)); }
        if (k < need_n) fail(c, "not enough values in constructor of '%s'", ty_name(c, t));
    }
    bool allk = true; for (int j = 0; j < need_n; j++) allk &= e[j].k;
    if (allk) { Val v = { .t = t, .k = true }; for (int j = 0; j < need_n; j++) v.c[j] = e[j].c[0]; return v; }
    u32 w[16]; for (int j = 0; j < need_n; j++) w[j] = rv(c, &e[j]); if (!is_mat(t)) return rebuild(c, t, w, need_n);
    u32 col[4]; GTy *ct = ty(c, GB_FLOAT, t->r, 1); for (int j = 0; j < t->c; j++) col[j] = rebuild(c, ct, w + j * t->r, t->r).id; return rebuild(c, t, col, t->c);
}

// ---- hàm có sẵn ----
enum { F_STD = 1, F_FSU, F_FIX }; // F_STD: GLSL.std.450 toàn số thực; F_FSU: ba bản theo kiểu số
static const struct { const char *n; u8 how, na; u16 f, s, u; } lib[] = {
#define F1(n, f) { n, F_STD, 1, GLSLstd450##f, 0, 0 },
    F1("radians", Radians) F1("degrees", Degrees) F1("sin", Sin) F1("cos", Cos) F1("tan", Tan) F1("asin", Asin) F1("acos", Acos) F1("sinh", Sinh) F1("cosh", Cosh) F1("tanh", Tanh) F1("asinh", Asinh) F1("acosh", Acosh) F1("atanh", Atanh)
    F1("exp", Exp) F1("log", Log) F1("exp2", Exp2) F1("log2", Log2) F1("sqrt", Sqrt) F1("inversesqrt", InverseSqrt) F1("floor", Floor) F1("trunc", Trunc) F1("round", RoundEven) F1("roundEven", RoundEven) F1("ceil", Ceil) F1("fract", Fract)
    { "pow", F_STD, 2, GLSLstd450Pow, 0, 0 }, { "step", F_STD, 2, GLSLstd450Step, 0, 0 }, { "smoothstep", F_STD, 3, GLSLstd450SmoothStep, 0, 0 }, { "reflect", F_STD, 2, GLSLstd450Reflect, 0, 0 }, { "cross", F_STD, 2, GLSLstd450Cross, 0, 0 }, { "normalize", F_STD, 1, GLSLstd450Normalize, 0, 0 },
    { "faceforward", F_STD, 3, GLSLstd450FaceForward, 0, 0 }, { "fma", F_STD, 3, GLSLstd450Fma, 0, 0 },
    { "abs", F_FSU, 1, GLSLstd450FAbs, GLSLstd450SAbs, 0 }, { "sign", F_FSU, 1, GLSLstd450FSign, GLSLstd450SSign, 0 }, { "min", F_FSU, 2, GLSLstd450FMin, GLSLstd450SMin, GLSLstd450UMin }, { "max", F_FSU, 2, GLSLstd450FMax, GLSLstd450SMax, GLSLstd450UMax }, { "clamp", F_FSU, 3, GLSLstd450FClamp, GLSLstd450SClamp, GLSLstd450UClamp } };
static void sampler_ids(C *c, Val *s, u32 *img, u32 *smp) {
    Spv *m = &c->m; if (s->id) { *img = s->id; *smp = s->id2; return; }
    u32 it = img_type(c, s->t), st = spv_unique(m, SpvOpTypeSampler, false, 0, NULL), p = s->base, q = s->id2;
    if (s->nidx) { p = SPV_VAL(m, SpvOpAccessChain, spv_ptr(m, SpvStorageClassUniformConstant, it), s->base, s->idx[0]); if (q) q = SPV_VAL(m, SpvOpAccessChain, spv_ptr(m, SpvStorageClassUniformConstant, st), s->id2, s->idx[0]); }
    *img = SPV_VAL(m, SpvOpLoad, it, p); *smp = q ? SPV_VAL(m, SpvOpLoad, st, q) : 0;
}
static Val texture(C *c, const char *name, Val *a, int n) {
    Spv *m = &c->m; if (n < 1 || a[0].t->b != GB_SAMPLER) fail(c, "'%s' needs a sampler as first argument", name);
    GTy *s = a[0].t; bool size = !strncmp(name, "textureSize", 11), fetch = !strncmp(name, "texelFetch", 10), gather = strstr(name, "Gather") != NULL, proj = strstr(name, "Proj") != NULL, lod = strstr(name, "Lod") != NULL && !strstr(name, "Query"), grad = strstr(name, "Grad") != NULL, off = strstr(name, "Offset") != NULL;
    u32 img, smp; sampler_ids(c, &a[0], &img, &smp); GTy *ft = ty(c, GB_FLOAT, 1, 1), *v4 = ty(c, s->comp == 1 ? GB_INT : s->comp == 2 ? GB_UINT : GB_FLOAT, 4, 1);
    static const u8 dims[] = { [DIM_TBUF] = 1, [DIM_1D] = 1, [DIM_1DA] = 2, [DIM_2D] = 2, [DIM_2DA] = 3, [DIM_2DMS] = 2, [DIM_2DMSA] = 3, [DIM_3D] = 3, [DIM_CUBE] = 3, [DIM_CUBEA] = 4 }; int d = dims[s->dim]; bool arr = s->dim == DIM_1DA || s->dim == DIM_2DA || s->dim == DIM_2DMSA || s->dim == DIM_CUBEA, ms = s->dim == DIM_2DMS || s->dim == DIM_2DMSA; int nd = d - arr;
    int sd = s->dim == DIM_CUBE ? 2 : s->dim == DIM_CUBEA ? 3 : d;
    if (size || strstr(name, "QueryLevels")) {
        spv_cap(m, SpvCapabilityImageQuery); if (!size) return vid(ty(c, GB_INT, 1, 1), SPV_VAL(m, SpvOpImageQueryLevels, spv_int(m, 32, true), img));
        GTy *t = ty(c, GB_INT, sd, 1); if (ms || s->dim == DIM_TBUF) return vid(t, SPV_VAL(m, SpvOpImageQuerySize, tyid(c, t, 0), img));
        Val l = n > 1 ? conv(c, a[1], GB_INT) : vint(c, 0); return vid(t, SPV_VAL(m, SpvOpImageQuerySizeLod, tyid(c, t, 0), img, rv(c, &l)));
    }
    if (n < 2) fail(c, "'%s' needs coordinates", name);
    int at = 2; u32 mask = 0, ops[8]; int no = 0; u32 x[16]; int nx = 0;
    if (fetch) {
        Val p = conv(c, a[1], GB_INT); if (p.t->r < d) fail(c, "wrong coordinate size for '%s'", name); static const u8 id4[] = { 0, 1, 2, 3 }; if (p.t->r > d) p = swz(c, p, id4, d);
        if (ms) { Val i = conv(c, n > 2 ? a[2] : vint(c, 0), GB_INT); mask |= SpvImageOperandsSampleMask; ops[no++] = rv(c, &i); at = 3; } else if (s->dim != DIM_TBUF) { Val l = conv(c, n > 2 && !s->rect ? a[2] : vint(c, 0), GB_INT); mask |= SpvImageOperandsLodMask; ops[no++] = rv(c, &l); at = s->rect ? 2 : 3; }
        if (off && at < n) { if (!a[at].k) fail(c, "texel offset must be constant"); mask |= SpvImageOperandsConstOffsetMask; ops[no++] = rv(c, &a[at]); }
        x[nx++] = img; x[nx++] = rv(c, &p); if (mask) { x[nx++] = mask; memcpy(x + nx, ops, (size_t)no * 4); nx += no; } return vid(v4, spv_val(m, SpvOpImageFetch, tyid(c, v4, 0), nx, x));
    }
    if (!smp) fail(c, "'%s' cannot be used with this sampler", name);
    Val p = conv(c, a[1], GB_FLOAT), dref = { 0 }; bool cmp = s->shadow; int have = p.t->r; static const u8 id4[] = { 0, 1, 2, 3 }; if (!p.k) rv(c, &p);
    if (have < d) fail(c, "wrong coordinate size for '%s'", name);
    if (cmp) { if (s->dim == DIM_CUBEA || gather) { if (n < 3) fail(c, "'%s' needs a reference value", name); dref = conv(c, a[2], GB_FLOAT); at = 3; } else { int z = d < 2 ? 2 : d; if (have <= z) fail(c, "wrong coordinate size for '%s'", name); dref = comp(c, &p, z); } }
    Val q = p.t->r > d ? swz(c, p, id4, d) : p;
    if (proj) { Val w = comp(c, &p, have - 1); q = bin(c, "/", q, w); if (cmp) dref = bin(c, "/", dref, w); }
    if (s->rect) { GTy *i2 = ty(c, GB_INT, 2, 1); spv_cap(m, SpvCapabilityImageQuery); Val z = conv(c, vid(i2, SPV_VAL(m, SpvOpImageQuerySizeLod, tyid(c, i2, 0), img, spv_i(m, 0))), GB_FLOAT); q = bin(c, "/", q, z); }
    u32 sit = SPV_TYPE(m, SpvOpTypeSampledImage, img_type(c, s));
    if (strstr(name, "QueryLod") || strstr(name, "QueryLOD")) { spv_cap(m, SpvCapabilityImageQuery); GTy *t = ty(c, GB_FLOAT, 2, 1); if (arr) q = swz(c, q, id4, nd); u32 qi = rv(c, &q), si = SPV_VAL(m, SpvOpSampledImage, sit, img, smp); return vid(t, SPV_VAL(m, SpvOpImageQueryLod, tyid(c, t, 0), si, qi)); }
    if (gather) {
        Val cp = vint(c, 0); if (off) { if (at >= n) fail(c, "missing offset"); if (a[at].t->b == GB_ARRAY) { mask |= SpvImageOperandsConstOffsetsMask; } else mask |= a[at].k ? SpvImageOperandsConstOffsetMask : SpvImageOperandsOffsetMask; spv_cap(m, SpvCapabilityImageGatherExtended); ops[no++] = rv(c, &a[at++]); }
        if (!cmp && at < n) cp = conv(c, a[at], GB_INT);
        u32 qi = rv(c, &q), di = cmp ? rv(c, &dref) : rv(c, &cp), si = SPV_VAL(m, SpvOpSampledImage, sit, img, smp); x[nx++] = si; x[nx++] = qi; x[nx++] = di; if (mask) { x[nx++] = mask; x[nx++] = ops[0]; }
        return vid(v4, spv_val(m, cmp ? SpvOpImageDrefGather : SpvOpImageGather, tyid(c, v4, 0), nx, x));
    }
    bool expl = lod || grad || (c->stage != SH_PS); u32 bias = 0, l0 = 0, g0 = 0, g1 = 0, of = 0;
    if (lod) { if (at >= n) fail(c, "'%s' needs a level", name); Val l = conv(c, a[at++], GB_FLOAT); l0 = rv(c, &l); } else if (grad) { if (at + 1 >= n) fail(c, "'%s' needs gradients", name); Val gx = conv(c, a[at], GB_FLOAT), gy = conv(c, a[at + 1], GB_FLOAT); at += 2; g0 = rv(c, &gx); g1 = rv(c, &gy); } else if (expl) l0 = spv_f(m, 0);
    if (off) { if (at >= n) fail(c, "missing offset"); if (!a[at].k) fail(c, "texel offset must be constant"); of = rv(c, &a[at++]); }
    if (at < n && !lod && !grad) { Val b = conv(c, a[at], GB_FLOAT); bias = rv(c, &b); }
    if (bias && !expl) { mask |= SpvImageOperandsBiasMask; ops[no++] = bias; } if (l0) { mask |= SpvImageOperandsLodMask; ops[no++] = l0; } if (g0) { mask |= SpvImageOperandsGradMask; ops[no++] = g0; ops[no++] = g1; } if (of) { mask |= SpvImageOperandsConstOffsetMask; ops[no++] = of; }
    u32 qi = rv(c, &q), di = cmp ? rv(c, &dref) : 0, si = SPV_VAL(m, SpvOpSampledImage, sit, img, smp); x[nx++] = si; x[nx++] = qi; if (cmp) x[nx++] = di; if (mask) { x[nx++] = mask; memcpy(x + nx, ops, (size_t)no * 4); nx += no; }
    int op = cmp ? expl ? SpvOpImageSampleDrefExplicitLod : SpvOpImageSampleDrefImplicitLod : expl ? SpvOpImageSampleExplicitLod : SpvOpImageSampleImplicitLod; GTy *rt = cmp ? ft : v4; Val r = vid(rt, spv_val(m, op, tyid(c, rt, 0), nx, x));
    if (cmp && !strncmp(name, "shadow", 6)) { Val e[4] = { r, r, r, vflt(c, 1) }; return construct(c, v4, e, 4); }
    return r;
}
static void kill_pixel(C *c) { if (c->demote) { spv_cap(&c->m, SpvCapabilityDemoteToHelperInvocation); spv_put(&c->m, SPV_CODE, 1u << 16 | SpvOpDemoteToHelperInvocation); } else { spv_put(&c->m, SPV_CODE, 1u << 16 | SpvOpTerminateInvocation); c->dead = true; } }
static void fix_position(C *c) { // hệ trục OpenGL -> Vulkan
    if (!c->pos || !c->ln || !c->ln->last) return;
    Spv *m = &c->m; u32 f = spv_float(m, 32), v4 = spv_vec(m, f, 4), p = SPV_VAL(m, SpvOpLoad, v4, c->pos), y = SPV_VAL(m, SpvOpCompositeExtract, f, p, 1), z = SPV_VAL(m, SpvOpCompositeExtract, f, p, 2), w = SPV_VAL(m, SpvOpCompositeExtract, f, p, 3);
    y = SPV_VAL(m, SpvOpFNegate, f, y); z = SPV_VAL(m, SpvOpFMul, f, SPV_VAL(m, SpvOpFAdd, f, z, w), spv_f(m, 0.5f)); if (c->tex) SPV_OP(m, SPV_CODE, SpvOpStore, c->tex, p);
    p = SPV_VAL(m, SpvOpCompositeInsert, v4, y, p, 1); p = SPV_VAL(m, SpvOpCompositeInsert, v4, z, p, 2); SPV_OP(m, SPV_CODE, SpvOpStore, c->pos, p);
}
static u32 io_var(C *c, Sym *y);
static bool builtin(C *c, const char *s, Val *a, int n, Val *r) {
    Spv *m = &c->m; GTy *bt = ty(c, GB_BOOL, 1, 1), *ft = ty(c, GB_FLOAT, 1, 1);
#define IS(x) (!strcmp(s, x))
#define ARGS(k) do { if (n != (k)) fail(c, "'%s' needs %d arguments", s, (int)(k)); } while (0)
    for (size_t j = 0; j < sizeof lib / sizeof *lib; j++) if (IS(lib[j].n)) {
        ARGS(lib[j].na); int b = GB_FLOAT, w = 1; if (lib[j].how == F_FSU) { b = GB_INT; for (int k = 0; k < n; k++) if (a[k].t->b > b) b = a[k].t->b; }
        for (int k = 0; k < n; k++) { if (!is_num(a[k].t) || a[k].t->b == GB_BOOL || is_mat(a[k].t)) fail(c, "'%s': wrong argument type '%s'", s, ty_name(c, a[k].t)); a[k] = conv(c, a[k], b); if (a[k].t->r > w) w = a[k].t->r; }
        int op = lib[j].how == F_STD || b == GB_FLOAT ? lib[j].f : b == GB_INT ? lib[j].s : lib[j].u; GTy *t = ty(c, b, w, 1); if (!op) { *r = a[0]; return true; }
        if (lib[j].na <= 3 && b == GB_FLOAT) { bool k = true; for (int q = 0; q < n; q++) k &= a[q].k; double (*fn)(double) = IS("sqrt") ? sqrt : IS("sin") ? sin : IS("cos") ? cos : IS("floor") ? floor : IS("radians") ? NULL : NULL; if (k && (fn || IS("radians"))) { Val v = { .t = t, .k = true }; for (int q = 0; q < w; q++) v.c[q].f = fn ? (float)fn(a[0].c[q].f) : a[0].c[q].f * 0.017453292519943295f; *r = v; return true; } }
        u32 e[3]; for (int k = 0; k < n; k++) { Val v = splat(c, a[k], w); if (v.t->r != w) fail(c, "'%s': argument sizes differ", s); e[k] = rv(c, &v); }
        *r = vid(t, spv_glsl(m, tyid(c, t, 0), (u32)op, n, e)); return true;
    }
    if (!strncmp(s, "texture", 7) || !strncmp(s, "shadow1D", 8) || !strncmp(s, "shadow2D", 8) || !strncmp(s, "texelFetch", 10)) { *r = texture(c, s, a, n); return true; }
    if (IS("dot") || IS("distance")) { ARGS(2); a[0] = conv(c, a[0], GB_FLOAT); a[1] = conv(c, a[1], GB_FLOAT); if (a[0].t != a[1].t) fail(c, "'%s': argument sizes differ", s); u32 x = rv(c, &a[0]), y = rv(c, &a[1]); *r = vid(ft, s[1] == 'i' ? SPV_GLSL(m, tyid(c, ft, 0), GLSLstd450Distance, x, y) : a[0].t->r == 1 ? SPV_VAL(m, SpvOpFMul, tyid(c, ft, 0), x, y) : SPV_VAL(m, SpvOpDot, tyid(c, ft, 0), x, y)); return true; }
    if (IS("length")) { ARGS(1); a[0] = conv(c, a[0], GB_FLOAT); *r = vid(ft, SPV_GLSL(m, tyid(c, ft, 0), GLSLstd450Length, rv(c, &a[0]))); return true; }
    if (IS("refract")) { ARGS(3); for (int k = 0; k < 3; k++) a[k] = conv(c, a[k], GB_FLOAT); *r = vid(a[0].t, SPV_GLSL(m, tyid(c, a[0].t, 0), GLSLstd450Refract, rv(c, &a[0]), rv(c, &a[1]), rv(c, &a[2]))); return true; }
    if (IS("atan")) { if (n != 1 && n != 2) ARGS(2); for (int k = 0; k < n; k++) a[k] = conv(c, a[k], GB_FLOAT); GTy *t = a[0].t; u32 x = rv(c, &a[0]); *r = vid(t, n == 2 ? SPV_GLSL(m, tyid(c, t, 0), GLSLstd450Atan2, x, rv(c, &a[1])) : SPV_GLSL(m, tyid(c, t, 0), GLSLstd450Atan, x)); return true; }
    if (IS("mod")) { ARGS(2); a[0] = conv(c, a[0], GB_FLOAT); a[1] = splat(c, conv(c, a[1], GB_FLOAT), a[0].t->r); a[0] = splat(c, a[0], a[1].t->r); u32 x = rv(c, &a[0]); *r = vid(a[0].t, SPV_VAL(m, SpvOpFMod, tyid(c, a[0].t, 0), x, rv(c, &a[1]))); return true; }
    if (IS("modf") || IS("frexp")) { ARGS(2); if (!a[1].lv) fail(c, "'%s' needs a variable", s); a[0] = conv(c, a[0], GB_FLOAT); u32 T = tyid(c, a[0].t, 0), x = rv(c, &a[0]), st = SPV_TYPE(m, SpvOpTypeStruct, T, tyid(c, a[1].t, 0)), q = SPV_GLSL(m, st, s[0] == 'm' ? GLSLstd450ModfStruct : GLSLstd450FrexpStruct, x); store(c, &a[1], SPV_VAL(m, SpvOpCompositeExtract, tyid(c, a[1].t, 0), q, 1)); *r = vid(a[0].t, SPV_VAL(m, SpvOpCompositeExtract, T, q, 0)); return true; }
    if (IS("ldexp")) { ARGS(2); *r = vid(a[0].t, SPV_GLSL(m, tyid(c, a[0].t, 0), GLSLstd450Ldexp, rv(c, &a[0]), rv(c, &a[1]))); return true; }
    if (IS("mix")) {
        ARGS(3); if (a[2].t->b == GB_BOOL) { unify(c, &a[0], &a[1]); u32 x = rv(c, &a[0]), y = rv(c, &a[1]); *r = vid(a[0].t, SPV_VAL(m, SpvOpSelect, tyid(c, a[0].t, 0), rv(c, &a[2]), y, x)); return true; }
        for (int k = 0; k < 3; k++) a[k] = conv(c, a[k], GB_FLOAT); a[2] = splat(c, a[2], a[0].t->r); if (a[0].t != a[1].t || a[2].t != a[0].t) fail(c, "'mix': argument sizes differ"); u32 x = rv(c, &a[0]), y = rv(c, &a[1]); *r = vid(a[0].t, SPV_GLSL(m, tyid(c, a[0].t, 0), GLSLstd450FMix, x, y, rv(c, &a[2]))); return true;
    }
    if (IS("isnan") || IS("isinf")) { ARGS(1); a[0] = conv(c, a[0], GB_FLOAT); GTy *t = ty(c, GB_BOOL, a[0].t->r, 1); *r = vid(t, SPV_VAL(m, s[2] == 'n' ? SpvOpIsNan : SpvOpIsInf, tyid(c, t, 0), rv(c, &a[0]))); return true; }
    if (IS("any") || IS("all")) { ARGS(1); if (a[0].t->b != GB_BOOL) fail(c, "'%s' needs bvec", s); if (a[0].t->r == 1) { *r = a[0]; return true; } *r = vid(bt, SPV_VAL(m, s[1] == 'n' ? SpvOpAny : SpvOpAll, tyid(c, bt, 0), rv(c, &a[0]))); return true; }
    if (IS("not")) { ARGS(1); if (a[0].k) { for (int k = 0; k < 4; k++) a[0].c[k].u = !a[0].c[k].u; a[0].id = 0; *r = a[0]; } else *r = vid(a[0].t, SPV_VAL(m, SpvOpLogicalNot, tyid(c, a[0].t, 0), rv(c, &a[0]))); return true; }
    static const struct { const char *n; u16 f, s, u, b; } rel[] = { { "lessThan", SpvOpFOrdLessThan, SpvOpSLessThan, SpvOpULessThan, 0 }, { "lessThanEqual", SpvOpFOrdLessThanEqual, SpvOpSLessThanEqual, SpvOpULessThanEqual, 0 }, { "greaterThan", SpvOpFOrdGreaterThan, SpvOpSGreaterThan, SpvOpUGreaterThan, 0 },
        { "greaterThanEqual", SpvOpFOrdGreaterThanEqual, SpvOpSGreaterThanEqual, SpvOpUGreaterThanEqual, 0 }, { "equal", SpvOpFOrdEqual, SpvOpIEqual, SpvOpIEqual, SpvOpLogicalEqual }, { "notEqual", SpvOpFUnordNotEqual, SpvOpINotEqual, SpvOpINotEqual, SpvOpLogicalNotEqual } };
    for (int j = 0; j < 6; j++) if (IS(rel[j].n)) { ARGS(2); int b = unify(c, &a[0], &a[1]); if (a[0].t != a[1].t) fail(c, "'%s': argument sizes differ", s); GTy *t = ty(c, GB_BOOL, a[0].t->r, 1); u32 x = rv(c, &a[0]); *r = vid(t, SPV_VAL(m, b == GB_FLOAT ? rel[j].f : b == GB_INT ? rel[j].s : b == GB_UINT ? rel[j].u : rel[j].b, tyid(c, t, 0), x, rv(c, &a[1]))); return true; }
    if (!strncmp(s, "dFd", 3) || !strncmp(s, "fwidth", 6)) { ARGS(1); a[0] = conv(c, a[0], GB_FLOAT); bool fi = strstr(s, "Fine"), co = strstr(s, "Coarse"); if (fi || co) spv_cap(m, SpvCapabilityDerivativeControl); int b = s[0] == 'f' ? SpvOpFwidth : s[3] == 'x' ? SpvOpDPdx : SpvOpDPdy; if (c->stage != SH_PS) fail(c, "'%s' only works in a fragment shader", s); *r = vid(a[0].t, SPV_VAL(m, b + (fi ? 3 : co ? 6 : 0), tyid(c, a[0].t, 0), rv(c, &a[0]))); return true; }
    if (IS("transpose")) { ARGS(1); if (!is_mat(a[0].t)) fail(c, "'transpose' needs a matrix"); GTy *t = ty(c, GB_FLOAT, a[0].t->c, a[0].t->r); *r = vid(t, SPV_VAL(m, SpvOpTranspose, tyid(c, t, 0), rv(c, &a[0]))); return true; }
    if (IS("determinant")) { ARGS(1); *r = vid(ft, SPV_GLSL(m, tyid(c, ft, 0), GLSLstd450Determinant, rv(c, &a[0]))); return true; }
    if (IS("inverse")) { ARGS(1); if (!is_mat(a[0].t) || a[0].t->r != a[0].t->c) fail(c, "'inverse' needs a square matrix"); *r = vid(a[0].t, SPV_GLSL(m, tyid(c, a[0].t, 0), GLSLstd450MatrixInverse, rv(c, &a[0]))); return true; }
    if (IS("outerProduct")) { ARGS(2); GTy *t = ty(c, GB_FLOAT, a[0].t->r, a[1].t->r); u32 x = rv(c, &a[0]); *r = vid(t, SPV_VAL(m, SpvOpOuterProduct, tyid(c, t, 0), x, rv(c, &a[1]))); return true; }
    if (IS("matrixCompMult")) { ARGS(2); if (!is_mat(a[0].t) || a[0].t != a[1].t) fail(c, "'%s': wrong argument types", s); u32 e[4], x = rv(c, &a[0]), y = rv(c, &a[1]); GTy *t = a[0].t; for (int k = 0; k < t->c; k++) { Val z = bin(c, "*", index_val(c, vid(t, x), vint(c, k)), index_val(c, vid(t, y), vint(c, k))); e[k] = rv(c, &z); } *r = rebuild(c, t, e, t->c); return true; }
    if (IS("ftransform")) { Sym *p = sym_find(c, atom(c, "gl_ModelViewProjectionMatrix")), *v = sym_find(c, atom(c, "gl_Vertex")); if (!p || !v) fail(c, "'ftransform' needs the compatibility profile"); Val q = uniform_ref(c, p->name, p->t), w = vlv(v->t, v->sc, v->id ? v->id : io_var(c, v)); *r = bin(c, "*", q, w); return true; }
    if (!strncmp(s, "floatBitsTo", 11) || IS("intBitsToFloat") || IS("uintBitsToFloat")) { ARGS(1); GTy *t = ty(c, s[0] == 'f' ? s[11] == 'U' ? GB_UINT : GB_INT : GB_FLOAT, a[0].t->r, 1); if (t == a[0].t) *r = a[0]; else *r = vid(t, SPV_VAL(m, SpvOpBitcast, tyid(c, t, 0), rv(c, &a[0]))); return true; }
    static const struct { const char *n; u8 op, in, inr, out, outr; } pk4[] = { { "packUnorm4x8", GLSLstd450PackUnorm4x8, GB_FLOAT, 4, GB_UINT, 1 }, { "packSnorm4x8", GLSLstd450PackSnorm4x8, GB_FLOAT, 4, GB_UINT, 1 }, { "packUnorm2x16", GLSLstd450PackUnorm2x16, GB_FLOAT, 2, GB_UINT, 1 }, { "packSnorm2x16", GLSLstd450PackSnorm2x16, GB_FLOAT, 2, GB_UINT, 1 }, { "packHalf2x16", GLSLstd450PackHalf2x16, GB_FLOAT, 2, GB_UINT, 1 },
        { "unpackUnorm4x8", GLSLstd450UnpackUnorm4x8, GB_UINT, 1, GB_FLOAT, 4 }, { "unpackSnorm4x8", GLSLstd450UnpackSnorm4x8, GB_UINT, 1, GB_FLOAT, 4 }, { "unpackUnorm2x16", GLSLstd450UnpackUnorm2x16, GB_UINT, 1, GB_FLOAT, 2 }, { "unpackSnorm2x16", GLSLstd450UnpackSnorm2x16, GB_UINT, 1, GB_FLOAT, 2 }, { "unpackHalf2x16", GLSLstd450UnpackHalf2x16, GB_UINT, 1, GB_FLOAT, 2 } };
    for (int j = 0; j < 10; j++) if (IS(pk4[j].n)) { ARGS(1); a[0] = coerce(c, a[0], ty(c, pk4[j].in, pk4[j].inr, 1)); GTy *t = ty(c, pk4[j].out, pk4[j].outr, 1); *r = vid(t, SPV_GLSL(m, tyid(c, t, 0), pk4[j].op, rv(c, &a[0]))); return true; }
    if (IS("bitCount") || IS("bitfieldReverse") || IS("findLSB") || IS("findMSB")) { ARGS(1); GTy *t = s[3] == 'f' ? a[0].t : ty(c, GB_INT, a[0].t->r, 1); u32 x = rv(c, &a[0]), T = tyid(c, t, 0); *r = vid(t, s[0] == 'b' ? SPV_VAL(m, s[3] == 'C' ? SpvOpBitCount : SpvOpBitReverse, T, x) : SPV_GLSL(m, T, s[4] == 'L' ? GLSLstd450FindILsb : a[0].t->b == GB_INT ? GLSLstd450FindSMsb : GLSLstd450FindUMsb, x)); return true; }
    if (IS("bitfieldExtract")) { ARGS(3); u32 x = rv(c, &a[0]), y = rv(c, &a[1]); *r = vid(a[0].t, SPV_VAL(m, a[0].t->b == GB_INT ? SpvOpBitFieldSExtract : SpvOpBitFieldUExtract, tyid(c, a[0].t, 0), x, y, rv(c, &a[2]))); return true; }
    if (IS("bitfieldInsert")) { ARGS(4); u32 x = rv(c, &a[0]), y = rv(c, &a[1]), z = rv(c, &a[2]); *r = vid(a[0].t, SPV_VAL(m, SpvOpBitFieldInsert, tyid(c, a[0].t, 0), x, y, z, rv(c, &a[3]))); return true; }
    if (IS("EmitVertex") || IS("EndPrimitive")) { ARGS(0); if (c->stage != SH_GS) fail(c, "'%s' only works in a geometry shader", s); if (s[1] == 'm') { fix_position(c); if (c->psize && !c->points_w) SPV_OP(m, SPV_CODE, SpvOpStore, c->psize, spv_f(m, 1)); } spv_put(m, SPV_CODE, 1u << 16 | (s[1] == 'm' ? SpvOpEmitVertex : SpvOpEndPrimitive)); *r = (Val){ .t = ty(c, GB_VOID, 1, 1) }; return true; }
    if (!strncmp(s, "noise", 5)) { *r = splat(c, vflt(c, 0), s[5] - '0'); return true; }
    return false;
}
static int fit(const GTy *from, const GTy *to) { if (same(from, to)) return 0; return is_num(from) && is_num(to) && from->r == to->r && from->c == to->c && from->b != GB_BOOL && to->b > from->b ? 1 : 1000; }
static Val call_user(C *c, Fn *list, const char *name, Val *a, int n) {
    Fn *best = NULL; int bs = 1000; for (Fn *f = list; f; f = f->next) { if (f->np != n) continue; int s = 0; for (int k = 0; k < n; k++) s += f->dir[k] == 2 ? fit(f->p[k], a[k].t) : fit(a[k].t, f->p[k]); if (s < bs) { bs = s; best = f; } }
    if (!best) { char b[200] = ""; for (int k = 0; k < n; k++) { size_t l = strlen(b); snprintf(b + l, sizeof b - l, "%s%s", k ? ", " : "", ty_name(c, a[k].t)); } fail(c, "no matching overloaded function found: %s(%s)", name, b); }
    Spv *m = &c->m; u32 e[64], tmp[24]; int k = 0; e[k++] = best->id;
    for (int j = 0; j < n; j++) {
        GTy *t = best->p[j]; if (t->b == GB_SAMPLER) { u32 i, s; if (a[j].t->b != GB_SAMPLER) fail(c, "argument %d of '%s' must be a sampler", j + 1, name); sampler_ids(c, &a[j], &i, &s); e[k++] = i; if (s) e[k++] = s; continue; }
        if (!best->dir[j]) { Val v = coerce(c, a[j], t); e[k++] = rv(c, &v); continue; }
        if (!a[j].lv || a[j].bad_idx) fail(c, "argument %d of '%s' must be a variable", j + 1, name);
        tmp[j] = local(c, tyid(c, t, 0)); if (best->dir[j] == 3) { Val v = a[j]; v = coerce(c, v, t); SPV_OP(m, SPV_CODE, SpvOpStore, tmp[j], rv(c, &v)); } e[k++] = tmp[j];
    }
    Val r = vid(best->ret, spv_val(m, SpvOpFunctionCall, tyid(c, best->ret, 0), k, e));
    for (int j = 0; j < n; j++) if (best->p[j]->b != GB_SAMPLER && best->dir[j]) { Val v = vid(best->p[j], SPV_VAL(m, SpvOpLoad, tyid(c, best->p[j], 0), tmp[j])); v = conv(c, v, a[j].t->b); store(c, &a[j], rv(c, &v)); }
    return r;
}
static u32 io_var(C *c, Sym *y) { // biến in/out: chỉ sinh khi thật sự được dùng
    if (y->id) return y->id;
    Spv *m = &c->m; bool in = y->sc == SpvStorageClassInput; const char *nm = y->out ? y->out : y->name; GVar *g = gv_add(c, in ? GV_IN : GV_OUT, nm, y->t); if (y->member >= 0) g->loc = y->member; g->index = y->lay >> 8; g->builtin = !strncmp(y->name, "gl_", 3);
    int loc = place(c, in ? GV_IN : GV_OUT, nm, -1); if (loc < 0) { loc = 0; for (int k = 0; k < c->u->nv; k++) if (&c->u->v[k] != g && c->u->v[k].kind == g->kind) loc += c->u->v[k].t ? gsl_slots(c->u->v[k].t) : 0; }
    u32 id = gvar(c, y->sc, tyid(c, y->t, 0)); spv_name(m, id, nm); SPV_DECO(m, id, SpvDecorationLocation, (u32)loc & 31); if (!in && c->stage == SH_PS && y->lay >> 8 > 0) SPV_DECO(m, id, SpvDecorationIndex, (u32)(y->lay >> 8));
    if ((c->stage == SH_PS && in) || (!in && c->stage != SH_PS)) { GTy *e = y->t; while (e->b == GB_ARRAY) e = e->el; int f = y->lay & 0xff; if (c->stage == SH_PS && is_num(e) && e->b != GB_FLOAT) f |= 1; if (c->stage == SH_PS && c->ln && c->ln->flat && (!strcmp(nm, "gl_Color") || !strcmp(nm, "gl_SecondaryColor") || !strcmp(nm, "gl_BackColor") || !strcmp(nm, "gl_BackSecondaryColor"))) f |= 1; if (f & 1) SPV_DECO(m, id, SpvDecorationFlat); else if (f & 2) SPV_DECO(m, id, SpvDecorationNoPerspective); if (f & 4) SPV_DECO(m, id, SpvDecorationCentroid); g->flat = f & 1; }
    u32 b, st; int o = !in && c->ln && c->ln->xfb && c->ln->last ? c->ln->xfb(c->ln->who, nm, &b, &st) : -1; if (o >= 0) { SPV_DECO(m, id, SpvDecorationOffset, (u32)o); SPV_DECO(m, id, SpvDecorationXfbBuffer, b); SPV_DECO(m, id, SpvDecorationXfbStride, st); }
    y->id = id; if (!in && c->stage == SH_PS && !loc && !(y->lay >> 8)) c->colour[0] = id; return id;
}
static Val var_ref(C *c, const char *name) {
    Sym *y = sym_find(c, name); if (!y) fail(c, "'%s' : undeclared identifier", name);
    switch (y->kind) {
    case Y_CONST: return y->cv;
    case Y_UNI: { GTy *e = y->t; while (e->b == GB_ARRAY) e = e->el; if (e->b == GB_SAMPLER) return sampler_ref(c, name, y->t); Val v = uniform_ref(c, name, y->t); v.bad_idx = true; if (has_sampler(y->t)) v.path = name; return v; }
    case Y_SAMP: { Val v = { .t = y->t, .id = y->id, .id2 = y->id2 }; return v; }
    case Y_IBLK: return (Val){ .t = ty(c, GB_VOID, 1, 1), .blk = y->blk };
    case Y_VAR: { if (!y->id) io_var(c, y); if (y->id == c->psize) c->points_w = true; Val v = vlv(y->t, y->sc, y->id); v.bad_idx = y->ro; if (y->id == c->pos && y->sc == SpvStorageClassOutput) c->pos_w = true; return v; }
    case Y_BMEM: case Y_BLOCK: { Val v = vlv(y->t, y->sc, y->id); v.lay = (u8)y->lay; v.bad_idx = y->ro; if (y->kind == Y_BMEM) v.idx[v.nidx++] = spv_u(&c->m, (u32)y->member); c->u->v[y->gv].builtin = true; return v; }
    default: fail(c, "'%s' cannot be used in an expression", name); }
}
static Val postfix(C *c) {
    Val v; const Tok *t = pk(c);
    if (t->k == TK_INT) { c->at++; v = vnum(c, GB_INT, t->v.u); } else if (t->k == TK_UINT) { c->at++; v = vnum(c, GB_UINT, t->v.u); } else if (t->k == TK_FLOAT) { c->at++; v = vflt(c, t->v.f); }
    else if (eat(c, "(")) { v = expr(c); need(c, ")"); }
    else if (t->k == TK_ID) {
        if (!strcmp(t->s, "true") || !strcmp(t->s, "false")) { c->at++; v = vnum(c, GB_BOOL, t->s[0] == 't'); }
        else {
            GTy *ct = NULL; bool call = c->at + 1 < c->nt && c->t[c->at + 1].k == TK_OP && c->t[c->at + 1].s[0] == '('; if (type_start(c)) ct = type_spec(c); else c->at++;
            if (ct || call) {
                need(c, "("); Val *a = mem(c, 64 * sizeof *a); int n = 0, cap = 64; if (is(c, "void")) c->at++;
                while (!eat(c, ")")) { if (n) need(c, ","); if (n == cap) { Val *b = mem(c, (size_t)cap * 2 * sizeof *b); memcpy(b, a, (size_t)cap * sizeof *b); a = b; cap *= 2; if (cap > 4096) fail(c, "too many arguments"); } a[n] = assign(c); if (ct && !a[n].k && a[n].t->b != GB_SAMPLER) { rv(c, &a[n]); } n++; }
                if (ct) v = construct(c, ct, a, n); else { Sym *f = sym_find(c, t->s); if (f && f->kind == Y_FUNC) { bool ok = false; for (Fn *q = f->fn; q; q = q->next) ok |= q->np == n; if (ok || !builtin(c, t->s, a, n, &v)) v = call_user(c, f->fn, t->s, a, n); } else if (!builtin(c, t->s, a, n, &v)) fail(c, "'%s' : no matching overloaded function found", t->s); }
            } else v = var_ref(c, t->s);
        }
    } else fail(c, "syntax error, unexpected '%s'", t->k == TK_END ? "end of file" : t->s);
    for (;;) {
        if (eat(c, "[")) { Val i = expr(c); need(c, "]"); v = index_val(c, v, i); }
        else if (eat(c, ".")) {
            const char *f = ident(c);
            if (!strcmp(f, "length") && eat(c, "(")) { need(c, ")"); if (v.blk) { v = vint(c, v.blk->m[0].t->len); continue; } int l = v.t->b == GB_ARRAY ? v.t->len : is_mat(v.t) ? v.t->c : v.t->r; if (!l && v.lv && v.nidx) { u32 p = v.base; if (v.nidx > 1) fail(c, "'length' is not supported here"); u32 id = SPV_VAL(&c->m, SpvOpArrayLength, spv_int(&c->m, 32, false), p, 0); (void)id; v = conv(c, vid(ty(c, GB_UINT, 1, 1), id), GB_INT); } else v = vint(c, l); continue; }
            if (v.blk) { Blk *b = v.blk; int k = 0; while (k < b->nm && b->m[k].name != f) k++; if (k == b->nm) fail(c, "'%s' : no such member in '%s'", f, b->name); if (b->arr && !v.nidx) fail(c, "'%s' must be indexed", b->inst); u32 id = b->m[k].id ? b->m[k].id : io_var(c, &b->m[k]); Val w = vlv(b->arr ? b->m[k].t->el : b->m[k].t, b->m[k].sc, id); w.nidx = v.nidx; memcpy(w.idx, v.idx, sizeof w.idx); w.bad_idx = b->m[k].ro; v = w; continue; }
            if (v.t->b == GB_STRUCT) { int k = 0; while (k < v.t->nf && v.t->f[k].name != f) k++; if (k == v.t->nf) fail(c, "'%s' : no such field in structure '%s'", f, ty_name(c, v.t)); v = member(c, v, k); continue; }
            if (!is_num(v.t) || is_mat(v.t)) fail(c, "'%s' : cannot select a field of '%s'", f, ty_name(c, v.t));
            u8 s[4]; int n = 0; for (; f[n]; n++) { const char *q = n < 4 ? strchr("xyzwrgbastpq", f[n]) : NULL; if (!q) fail(c, "'%s' : vector swizzle not valid", f); s[n] = (u8)((q - "xyzwrgbastpq") & 3); static const char sets[] = "xyzwrgbastpq"; s[n] = (u8)((strchr(sets, f[n]) - sets) & 3); if (s[n] >= v.t->r) fail(c, "'%s' : vector swizzle out of range", f); }
            v = swz(c, v, s, n);
        } else if (is(c, "++") || is(c, "--")) { const char *o = c->t[c->at++].s; Val old = v; u32 x = rv(c, &old); Val one = conv(c, vint(c, 1), v.t->b), nv = bin(c, o[0] == '+' ? "+" : "-", vid(v.t, x), one); store(c, &v, rv(c, &nv)); v = vid(v.t, x); }
        else return v;
    }
}
static Val unary(C *c) {
    if (is(c, "++") || is(c, "--")) { const char *o = c->t[c->at++].s; Val v = unary(c), old = v; u32 x = rv(c, &old); Val nv = bin(c, o[0] == '+' ? "+" : "-", vid(v.t, x), conv(c, vint(c, 1), v.t->b)); store(c, &v, rv(c, &nv)); return nv; }
    if (eat(c, "+")) return unary(c);
    if (eat(c, "-")) { Val v = unary(c); if (!is_num(v.t) || v.t->b == GB_BOOL) fail(c, "'-' : wrong operand type"); if (v.k) { v.id = 0; for (int k = 0; k < comps(v.t); k++) if (v.t->b == GB_FLOAT) v.c[k].f = -v.c[k].f; else v.c[k].u = 0u - v.c[k].u; return v; }
        if (is_mat(v.t)) return bin(c, "*", v, vflt(c, -1)); return vid(v.t, SPV_VAL(&c->m, v.t->b == GB_FLOAT ? SpvOpFNegate : SpvOpSNegate, tyid(c, v.t, 0), rv(c, &v))); }
    if (eat(c, "!")) { Val v = unary(c); if (v.t->b != GB_BOOL || v.t->r != 1) fail(c, "'!' needs bool"); return vnot(c, v); }
    if (eat(c, "~")) { Val v = unary(c); if (v.t->b != GB_INT && v.t->b != GB_UINT) fail(c, "'~' needs an integer"); if (v.k) { v.id = 0; for (int k = 0; k < 4; k++) v.c[k].u = ~v.c[k].u; return v; } return vid(v.t, SPV_VAL(&c->m, SpvOpNot, tyid(c, v.t, 0), rv(c, &v))); }
    return postfix(c);
}
static Val lazy(C *c, Val a, bool and, int lv); // && và ||
static int prec(const char *s) {
    static const struct { const char *s; int p; } t[] = { { "||", 1 }, { "^^", 2 }, { "&&", 3 }, { "|", 4 }, { "^", 5 }, { "&", 6 }, { "==", 7 }, { "!=", 7 }, { "<", 8 }, { ">", 8 }, { "<=", 8 }, { ">=", 8 }, { "<<", 9 }, { ">>", 9 }, { "+", 10 }, { "-", 10 }, { "*", 11 }, { "/", 11 }, { "%", 11 } };
    for (size_t k = 0; k < sizeof t / sizeof *t; k++) if (!strcmp(t[k].s, s)) return t[k].p; return 0;
}
static Val binary(C *c, int lv) {
    if (++c->depth > 400) fail(c, "expression too deep"); Val a = unary(c);
    for (;;) {
        int p = pk(c)->k == TK_OP ? prec(pk(c)->s) : 0; if (p <= lv) { c->depth--; return a; }
        const char *o = c->t[c->at++].s; if (p == 1 || p == 3) { a = lazy(c, a, p == 3, p); continue; }
        if (!a.k && !a.id && a.lv) rv(c, &a); // đọc vế trái trước khi vế phải có thể sửa nó
        Val b = binary(c, p); a = bin(c, o, a, b);
    }
}
static Val lazy(C *c, Val a, bool and, int lv) {
    Spv *m = &c->m; if (a.t->b != GB_BOOL || a.t->r != 1) fail(c, "'%s' needs bool", and ? "&&" : "||"); u32 x = a.k ? 0 : rv(c, &a), la = c->label; size_t p0 = m->s[SPV_CODE].n; int dyn = c->dyn; u32 lb0 = spv_id(m);
    c->label = lb0; Val b = binary(c, lv); if (b.t->b != GB_BOOL || b.t->r != 1) fail(c, "'%s' needs bool", and ? "&&" : "||"); u32 y = b.k ? 0 : rv(c, &b); GTy *t = a.t; bool ok = pure(c, p0) && dyn == c->dyn;
    if (a.k && (ok || (a.c[0].u != 0) == and)) { if (c->label == lb0) c->label = la; if (!ok) return b; return (a.c[0].u != 0) == and ? b : a; }
    x = rv(c, &a); y = rv(c, &b); if (ok) { c->label = la; return vid(t, SPV_VAL(m, and ? SpvOpLogicalAnd : SpvOpLogicalOr, spv_bool(m), x, y)); }
    u32 mg = spv_id(m), w[9] = { 3u << 16 | SpvOpSelectionMerge, mg, 0, 4u << 16 | SpvOpBranchConditional, x, and ? lb0 : mg, and ? mg : lb0, 2u << 16 | SpvOpLabel, lb0 }; insert(c, p0, w, 9); u32 lb = c->label; branch(c, mg); label(c, mg);
    u32 k = num_id(c, GB_BOOL, (Num){ .u = !and }); return vid(t, SPV_VAL(m, SpvOpPhi, spv_bool(m), k, la, y, lb));
}
static Val cond(C *c) {
    Val q = binary(c, 0); if (!eat(c, "?")) return q;
    Spv *m = &c->m; if (q.t->b != GB_BOOL || q.t->r != 1) fail(c, "'?:' needs bool"); u32 x = q.k ? 0 : rv(c, &q), l0 = c->label; size_t p0 = m->s[SPV_CODE].n; int dyn = c->dyn; u32 la = spv_id(m), lb = spv_id(m);
    c->label = la; Val a = expr(c); if (!a.k && a.t->b != GB_SAMPLER && a.t->b) rv(c, &a); u32 ea = c->label; size_t p1 = m->s[SPV_CODE].n; need(c, ":"); c->label = lb; Val b = assign(c); if (!b.k && b.t->b != GB_SAMPLER && b.t->b) rv(c, &b); u32 eb = c->label; bool ok = pure(c, p0) && dyn == c->dyn;
    if (q.k && ok) { c->label = l0; Val *r = q.c[0].u ? &a : &b, *o = q.c[0].u ? &b : &a; return is_num(r->t) && is_num(o->t) && o->t->b > r->t->b ? conv(c, *r, o->t->b) : *r; }
    if (!x) x = rv(c, &q);
    if (ok) { c->label = l0; if (is_num(a.t) && is_num(b.t) && a.t->b != b.t->b) unify(c, &a, &b); if (!same(a.t, b.t)) fail(c, "'?:' : types '%s' and '%s' do not match", ty_name(c, a.t), ty_name(c, b.t)); u32 i = rv(c, &a), j = rv(c, &b); return vid(a.t, SPV_VAL(m, SpvOpSelect, tyid(c, a.t, 0), x, i, j)); }
    if (is_num(a.t) && is_num(b.t) && a.t->b != b.t->b) {
        if (b.t->b < a.t->b) { b = conv(c, b, a.t->b); rv(c, &b); }
        else { size_t p2 = m->s[SPV_CODE].n; a = conv(c, a, b.t->b); rv(c, &a); size_t n = m->s[SPV_CODE].n - p2; if (n) { u32 *w = mem(c, n * 4); memcpy(w, m->s[SPV_CODE].w + p2, n * 4); m->s[SPV_CODE].n = p2; insert(c, p1, w, (int)n); p1 += n; } }
    }
    if (!same(a.t, b.t)) fail(c, "'?:' : types '%s' and '%s' do not match", ty_name(c, a.t), ty_name(c, b.t)); u32 mg = spv_id(m); bool none = a.t->b == GB_VOID; u32 i = none ? 0 : rv(c, &a), j = none ? 0 : rv(c, &b);
    u32 w1[4] = { 2u << 16 | SpvOpBranch, mg, 2u << 16 | SpvOpLabel, lb }, w0[9] = { 3u << 16 | SpvOpSelectionMerge, mg, 0, 4u << 16 | SpvOpBranchConditional, x, la, lb, 2u << 16 | SpvOpLabel, la }; insert(c, p1, w1, 4); insert(c, p0, w0, 9);
    c->label = eb; branch(c, mg); label(c, mg); return none ? a : vid(a.t, SPV_VAL(m, SpvOpPhi, tyid(c, a.t, 0), i, ea, j, eb));
}
static Val assign(C *c) {
    Val a = cond(c); if (pk(c)->k != TK_OP) return a; const char *o = pk(c)->s; size_t n = strlen(o); if (o[n - 1] != '=' || n > 3 || !strcmp(o, "==") || !strcmp(o, "!=") || !strcmp(o, "<=") || !strcmp(o, ">=")) return a;
    c->at++; if (!a.lv || a.bad_idx) fail(c, "'%s' : l-value required", o); if (n == 1) { Val b = coerce(c, assign(c), a.t); store(c, &a, rv(c, &b)); return b; }
    char op[3] = { o[0], n == 3 ? o[1] : 0, 0 }; Val b = assign(c), old = a; rv(c, &old); old.lv = false; Val r = coerce(c, bin(c, op, old, b), a.t); store(c, &a, rv(c, &r)); return r;
}
static Val expr(C *c) { Val v = assign(c); while (eat(c, ",")) v = assign(c); return v; }

// ======== khai báo ========
static GTy *type_name(C *c, const char *s) {
    static const struct { const char *n; u8 b; } sc[] = { { "void", GB_VOID }, { "bool", GB_BOOL }, { "int", GB_INT }, { "uint", GB_UINT }, { "float", GB_FLOAT }, { "double", GB_FLOAT } };
    for (int k = 0; k < 6; k++) if (!strcmp(s, sc[k].n)) return ty(c, sc[k].b, 1, 1);
    const char *p = s; int b = GB_FLOAT; if (*p == 'b' && p[1] == 'v') { b = GB_BOOL; p++; } else if (*p == 'i' && p[1] == 'v') { b = GB_INT; p++; } else if (*p == 'u' && p[1] == 'v') { b = GB_UINT; p++; } else if (*p == 'd' && (p[1] == 'v' || p[1] == 'm')) p++;
    if (!strncmp(p, "vec", 3) && p[3] >= '2' && p[3] <= '4' && !p[4]) return ty(c, b, p[3] - '0', 1);
    if (b == GB_FLOAT && !strncmp(p, "mat", 3) && p[3] >= '2' && p[3] <= '4') { if (!p[4]) return ty(c, b, p[3] - '0', p[3] - '0'); if (p[4] == 'x' && p[5] >= '2' && p[5] <= '4' && !p[6]) return ty(c, b, p[5] - '0', p[3] - '0'); }
    p = s; int cp = 0; if (*p == 'i') { cp = 1; p++; } else if (*p == 'u') { cp = 2; p++; }
    if (!strncmp(p, "sampler", 7)) {
        static const struct { const char *n; u8 d; bool sh, rect; } t[] = { { "1D", DIM_1D, 0, 0 }, { "2D", DIM_2D, 0, 0 }, { "3D", DIM_3D, 0, 0 }, { "Cube", DIM_CUBE, 0, 0 }, { "1DShadow", DIM_1D, 1, 0 }, { "2DShadow", DIM_2D, 1, 0 }, { "CubeShadow", DIM_CUBE, 1, 0 }, { "1DArray", DIM_1DA, 0, 0 }, { "2DArray", DIM_2DA, 0, 0 }, { "1DArrayShadow", DIM_1DA, 1, 0 }, { "2DArrayShadow", DIM_2DA, 1, 0 },
            { "2DRect", DIM_2D, 0, 1 }, { "2DRectShadow", DIM_2D, 1, 1 }, { "Buffer", DIM_TBUF, 0, 0 }, { "2DMS", DIM_2DMS, 0, 0 }, { "2DMSArray", DIM_2DMSA, 0, 0 }, { "CubeArray", DIM_CUBEA, 0, 0 }, { "CubeArrayShadow", DIM_CUBEA, 1, 0 } };
        for (size_t k = 0; k < sizeof t / sizeof *t; k++) if (!strcmp(p + 7, t[k].n)) { for (GTy *q = c->types; q; q = q->next) if (q->b == GB_SAMPLER && q->dim == t[k].d && q->shadow == t[k].sh && q->rect == t[k].rect && q->comp == cp) return q; GTy *q = ty_new(c, GB_SAMPLER, 1, 1); q->dim = t[k].d; q->shadow = t[k].sh; q->rect = t[k].rect; q->comp = (u8)cp; return q; }
    }
    return NULL;
}
static bool type_start(C *c) { const Tok *t = pk(c); if (t->k != TK_ID) return false; if (!strcmp(t->s, "struct") || type_name(c, t->s)) return true; Sym *y = sym_find(c, t->s); return y && y->kind == Y_TYPE; }
static GTy *dims(C *c, GTy *t) { // [a][b]...
    int d[8], n = 0; while (eat(c, "[")) { if (n == 8) fail(c, "too many array dimensions"); if (eat(c, "]")) { d[n++] = 0; continue; } d[n] = const_int(c); if (d[n] <= 0 || d[n] > 65536) fail(c, "array size must be a positive integer"); n++; need(c, "]"); }
    while (n) t = ty_arr(c, t, d[--n]); return t;
}
typedef struct { bool konst, in, out, uniform, buffer, flat, nopersp, centroid, any, row, std430, shared, packed; int loc, binding, index, offset, prim, maxv, inv, cs[3]; bool early; int depth; } Q;
static Q quals(C *c, const Q *base) {
    Q q = base ? *base : (Q){ .loc = -1, .binding = -1, .offset = -1, .prim = -1, .maxv = -1 };
    for (;;) {
        const Tok *t = pk(c); if (t->k != TK_ID) return q; const char *s = t->s;
        if (!strcmp(s, "layout")) {
            c->at++; need(c, "("); while (!eat(c, ")")) { const char *n = ident(c); int v = 0; bool has = eat(c, "="); if (has) v = const_int(c);
                if (!strcmp(n, "location")) q.loc = v; else if (!strcmp(n, "binding")) q.binding = v; else if (!strcmp(n, "index")) q.index = v; else if (!strcmp(n, "offset")) q.offset = v; else if (!strcmp(n, "row_major")) q.row = true; else if (!strcmp(n, "column_major")) q.row = false; else if (!strcmp(n, "std430")) q.std430 = true; else if (!strcmp(n, "std140")) q.std430 = false;
                else if (!strcmp(n, "points")) q.prim = 0; else if (!strcmp(n, "lines")) q.prim = 1; else if (!strcmp(n, "lines_adjacency")) q.prim = 2; else if (!strcmp(n, "triangles")) q.prim = 3; else if (!strcmp(n, "triangles_adjacency")) q.prim = 4; else if (!strcmp(n, "line_strip")) q.prim = 5; else if (!strcmp(n, "triangle_strip")) q.prim = 6; else if (!strcmp(n, "max_vertices")) q.maxv = v; else if (!strcmp(n, "invocations")) q.inv = v;
                else if (!strcmp(n, "local_size_x")) q.cs[0] = v; else if (!strcmp(n, "local_size_y")) q.cs[1] = v; else if (!strcmp(n, "local_size_z")) q.cs[2] = v; else if (!strcmp(n, "early_fragment_tests")) q.early = true; else if (!strcmp(n, "depth_greater")) q.depth = 1; else if (!strcmp(n, "depth_less")) q.depth = 2; else if (!strcmp(n, "depth_unchanged")) q.depth = 3;
                if (!eat(c, ",") && !is(c, ")")) need(c, ")"); }
            q.any = true; continue;
        }
        bool vs = c->stage == SH_VS;
        if (!strcmp(s, "const")) q.konst = true; else if (!strcmp(s, "in")) q.in = true; else if (!strcmp(s, "out")) q.out = true; else if (!strcmp(s, "inout")) q.in = q.out = true; else if (!strcmp(s, "uniform")) q.uniform = true; else if (!strcmp(s, "buffer")) q.buffer = true; else if (!strcmp(s, "shared")) q.shared = true;
        else if (!strcmp(s, "attribute")) { if (!vs) fail(c, "'attribute' only works in a vertex shader"); q.in = true; } else if (!strcmp(s, "varying")) { if (vs) q.out = true; else q.in = true; }
        else if (!strcmp(s, "flat")) q.flat = true; else if (!strcmp(s, "noperspective")) q.nopersp = true; else if (!strcmp(s, "centroid")) q.centroid = true; else if (strcmp(s, "smooth") && strcmp(s, "invariant") && strcmp(s, "precise") && strcmp(s, "highp") && strcmp(s, "mediump") && strcmp(s, "lowp") && strcmp(s, "sample") && strcmp(s, "readonly") && strcmp(s, "writeonly") && strcmp(s, "coherent") && strcmp(s, "volatile") && strcmp(s, "restrict") && strcmp(s, "patch")) return q;
        q.any = true; c->at++;
    }
}
static int fields(C *c, GField *f, int max, const Q *base) { // thân struct hoặc khối, đã qua '{'
    int n = 0; while (!eat(c, "}")) {
        Q q = quals(c, NULL); bool row = q.row || (base && base->row); GTy *t = type_spec(c);
        do { if (n == max) fail(c, "too many members"); const char *nm = ident(c); f[n++] = (GField){ nm, dims(c, t), q.offset >= 0 ? (u32)q.offset : ~0u, row }; } while (eat(c, ",")); need(c, ";");
    }
    return n;
}
static GTy *type_spec(C *c) {
    const Tok *t = pk(c); GTy *r = NULL;
    if (eat(c, "struct")) {
        const char *nm = is(c, "{") ? "struct" : ident(c); need(c, "{"); GField f[256]; int n = fields(c, f, 256, NULL); if (!n) fail(c, "empty struct"); r = ty_new(c, GB_STRUCT, 1, 1); r->nf = n; r->name = nm; r->f = mem(c, (size_t)n * sizeof *f); memcpy(r->f, f, (size_t)n * sizeof *f); if (strcmp(nm, "struct")) sym_add(c, nm, Y_TYPE, r);
        return dims(c, r);
    }
    if (t->k == TK_ID) { r = type_name(c, t->s); if (!r) { Sym *y = sym_find(c, t->s); if (y && y->kind == Y_TYPE) r = y->t; } }
    if (!r) fail(c, "syntax error, unexpected '%s', expecting a type", t->k == TK_END ? "end of file" : t->s);
    c->at++; return dims(c, r);
}
static void init_list(C *c, GTy *t, Val *out) { // { ... } của GLSL 4.20, hoặc biểu thức thường
    if (!eat(c, "{")) { *out = assign(c); return; }
    int n = 0, max = t->b == GB_ARRAY && t->len ? t->len : 256; Val *a = mem(c, (size_t)(max + 1) * sizeof *a); while (!eat(c, "}")) { if (n) { need(c, ","); if (eat(c, "}")) break; } if (n == max) fail(c, "too many initializers"); GTy *e = t->b == GB_ARRAY ? t->el : t->b == GB_STRUCT && n < t->nf ? t->f[n].t : is_mat(t) ? ty(c, t->b, t->r, 1) : ty(c, t->b, 1, 1); init_list(c, e, &a[n]); n++; }
    *out = construct(c, t, a, n);
}
static void var_local(C *c, const Q *q, GTy *base) {
    do {
        const char *nm = ident(c); GTy *t = dims(c, base); if (t->b == GB_VOID) fail(c, "'%s' : void variable", nm); Val v = { 0 }; bool init = eat(c, "=");
        if (init) { init_list(c, t, &v); if (t->b == GB_ARRAY && !t->len) t = v.t; v = coerce(c, v, t); }
        if (q->konst && init && (v.k || v.kid)) { sym_add(c, nm, Y_CONST, t)->cv = v; continue; }
        u32 x = init ? rv(c, &v) : 0, id = local(c, tyid(c, t, 0)); if (x) SPV_OP(&c->m, SPV_CODE, SpvOpStore, id, x); Sym *y = sym_add(c, nm, Y_VAR, t); y->sc = SpvStorageClassFunction; y->id = id; y->ro = q->konst; y->member = -1;
    } while (eat(c, ",")); need(c, ";");
}
static void finish_body(C *c, size_t at, const GTy *ret) { // đóng hàm: chèn biến vào đầu
    if (!c->dead) { if (ret->b == GB_VOID) spv_put(&c->m, SPV_CODE, 1u << 16 | SpvOpReturn); else { u32 T = tyid(c, (GTy *)ret, 0), u = SPV_VAL(&c->m, SpvOpUndef, T, 0); c->m.s[SPV_CODE].n--; c->m.s[SPV_CODE].w[c->m.s[SPV_CODE].n - 3] = 3u << 16 | SpvOpUndef; SPV_OP(&c->m, SPV_CODE, SpvOpReturnValue, u); } }
    spv_put(&c->m, SPV_CODE, 1u << 16 | SpvOpFunctionEnd); c->dead = true; if (c->loc.n) insert(c, at, c->loc.w, (int)c->loc.n); c->loc.n = 0;
}
static void function(C *c, GTy *ret, const char *name) {
    Fn f = { .ret = ret }; const char *pn[24]; bool pk_[24]; memset(pn, 0, sizeof pn); memset(pk_, 0, sizeof pk_);
    if (is(c, "void") && c->t[c->at + 1].s[0] == ')') c->at++;
    while (!eat(c, ")")) { if (f.np) need(c, ","); if (f.np == 24) fail(c, "too many parameters"); Q q = quals(c, NULL); GTy *t = type_spec(c); if (pk(c)->k == TK_ID) pn[f.np] = ident(c); t = dims(c, t); f.p[f.np] = t; pk_[f.np] = q.konst; f.dir[f.np++] = q.out ? q.in ? 3 : 2 : 0; }
    Sym *y = NULL; for (int k = c->ns; k-- > 0;) if (c->sy[k].name == name && c->sy[k].kind == Y_FUNC) y = &c->sy[k]; if (!y) y = sym_add(c, name, Y_FUNC, ret);
    Fn *g = y->fn; for (; g; g = g->next) { bool eq = g->np == f.np; for (int k = 0; eq && k < f.np; k++) eq = same(g->p[k], f.p[k]) && g->dir[k] == f.dir[k]; if (eq) break; }
    Spv *m = &c->m; if (!g) { g = mem(c, sizeof *g); *g = f; g->id = spv_id(m); g->next = y->fn; y->fn = g; } if (eat(c, ";")) return;
    need(c, "{"); if (g->def) fail(c, "function '%s' already has a body", name); g->def = true; if (!strcmp(name, "main")) c->main_id = g->id;
    u32 e[64], pid[64]; int n = 0; e[n++] = tyid(c, ret, 0); for (int k = 0; k < f.np; k++) { GTy *t = f.p[k]; if (t->b == GB_SAMPLER) { e[n++] = img_type(c, t); if (t->dim != DIM_TBUF && t->dim != DIM_2DMS && t->dim != DIM_2DMSA) e[n++] = spv_unique(m, SpvOpTypeSampler, false, 0, NULL); } else e[n++] = f.dir[k] ? spv_ptr(m, SpvStorageClassFunction, tyid(c, t, 0)) : tyid(c, t, 0); }
    u32 ft = spv_unique(m, SpvOpTypeFunction, false, n, e); SPV_OP(m, SPV_CODE, SpvOpFunction, e[0], g->id, 0, ft); for (int k = 1; k < n; k++) { pid[k] = spv_id(m); SPV_OP(m, SPV_CODE, SpvOpFunctionParameter, e[k], pid[k]); }
    label(c, spv_id(m)); size_t at = m->s[SPV_CODE].n; c->loc.n = 0; int ns = c->ns, j = 1; c->cur = g; c->nsc++;
    for (int k = 0; k < f.np; k++) {
        GTy *t = f.p[k]; const char *nm = pn[k] ? pn[k] : ""; if (t->b == GB_SAMPLER) { u32 i = pid[j++], s = t->dim != DIM_TBUF && t->dim != DIM_2DMS && t->dim != DIM_2DMSA ? pid[j++] : 0; Sym *p = sym_add(c, nm, Y_SAMP, t); p->id = i; p->id2 = s; continue; }
        u32 id = pid[j++]; if (!f.dir[k]) { u32 v = id; id = local(c, tyid(c, t, 0)); SPV_OP(m, SPV_CODE, SpvOpStore, id, v); } Sym *p = sym_add(c, nm, Y_VAR, t); p->sc = SpvStorageClassFunction; p->id = id; p->ro = pk_[k]; p->member = -1;
    }
    while (!eat(c, "}")) statement(c);
    finish_body(c, at, ret); c->ns = ns; c->nsc--; c->cur = NULL;
}
static void block(C *c, const Q *q) { // khối uniform, buffer, in, out
    const char *nm = ident(c); need(c, "{"); static const int prim_n[] = { 1, 2, 4, 3, 6 }; bool gs_in = c->stage == SH_GS && q->in; int skip_from = c->at;
    if (!strcmp(nm, "gl_PerVertex")) { while (!eat(c, "}")) { if (pk(c)->k == TK_END) fail(c, "unexpected end of file"); c->at++; } if (pk(c)->k == TK_ID) { c->at++; dims(c, ty(c, GB_INT, 1, 1)); } need(c, ";"); return; }
    (void)skip_from; GField *f = mem(c, 256 * sizeof *f); 
    if (q->in || q->out) {
        Blk *b = mem(c, sizeof *b); b->name = nm; b->m = mem(c, 64 * sizeof *b->m); int loc = q->loc;
        while (!eat(c, "}")) { Q w = quals(c, NULL); GTy *t = type_spec(c); do { if (b->nm == 64) fail(c, "too many members"); const char *mn = ident(c); GTy *mt = dims(c, t); if (gs_in) mt = ty_arr(c, mt, prim_n[c->gs_in]); int l = w.loc >= 0 ? w.loc : loc; if (loc >= 0) loc = l + gsl_slots(gs_in ? mt->el : mt); b->m[b->nm++] = (Sym){ .name = mn, .kind = Y_VAR, .sc = q->in ? SpvStorageClassInput : SpvStorageClassOutput, .t = mt, .member = l, .gv = -1, .ro = q->in, .lay = (w.flat || q->flat) | (w.nopersp || q->nopersp) << 1 | (w.centroid || q->centroid) << 2, .out = atomf(c, "%s.%s", nm, mn) }; } while (eat(c, ",")); need(c, ";"); }
        if (pk(c)->k == TK_ID) { b->inst = ident(c); b->arr = dims(c, ty(c, GB_INT, 1, 1))->b == GB_ARRAY; sym_add(c, b->inst, Y_IBLK, NULL)->blk = b; } else for (int k = 0; k < b->nm; k++) { Sym s = b->m[k]; *sym_add(c, s.name, Y_VAR, s.t) = s; }
        need(c, ";"); return;
    }
    int n = fields(c, f, 256, q); GTy *t = ty_new(c, GB_STRUCT, 1, 1); t->name = nm; t->f = f; t->nf = n; const char *inst = pk(c)->k == TK_ID ? ident(c) : NULL; GTy *vt = inst ? dims(c, t) : t; need(c, ";"); if (!n) fail(c, "empty block");
    int lay = q->std430 && q->buffer ? 2 : 1, kind = q->buffer ? GV_SSBO : GV_UBO, count = vt->b == GB_ARRAY ? vt->len : 1; u32 size = gsl_size(t, lay == 2, false); { u32 at = 0; for (int k = 0; k < n; k++) { u32 a = gsl_align(f[k].t, lay == 2, f[k].row); at = (at + a - 1) / a * a; if (f[k].off != ~0u) at = f[k].off; f[k].off = at; at += gsl_size(f[k].t, lay == 2, f[k].row); } if (at > size) size = (at + 15) & ~15u; } if (!size) size = 16;
    GVar *g = gv_add(c, kind, nm, vt); g->binding = q->binding; g->size = size; int gi = (int)(g - c->u->v), reg = place(c, kind, nm, -1); if (reg < 0) { reg = q->buffer ? 0 : 1; for (int k = 0; k < c->u->sh.res_n; k++) if (c->u->sh.res[k].cls == (q->buffer ? RES_UAV : RES_CBV)) reg += (int)c->u->sh.res[k].count; } g->reg = reg;
    ShRes r = { .cls = q->buffer ? RES_UAV : RES_CBV, .dim = q->buffer ? DIM_RAW : DIM_NONE, .reg = (u32)reg, .count = (u32)count, .size = q->buffer ? 0 : (size + 15) / 16, .read = 1, .written = q->buffer }; ShLoc l; if (!c->o.locate(c->o.who, c->stage, &r, &l)) fail(c, "too many uniform blocks");
    ShRes *a = realloc(c->u->sh.res, (size_t)(c->u->sh.res_n + 1) * sizeof *a); if (!a) fail(c, "out of memory"); c->u->sh.res = a; a[c->u->sh.res_n++] = r;
    Spv *m = &c->m; int sc = q->buffer || size > 65536 ? SpvStorageClassStorageBuffer : SpvStorageClassUniform; u32 st = tyid(c, t, lay), T = st; SPV_DECO(m, st, SpvDecorationBlock); if (count > 1) T = SPV_TYPE(m, SpvOpTypeArray, st, spv_u(m, (u32)count)); u32 id = gvar(c, sc, T); SPV_DECO(m, id, SpvDecorationDescriptorSet, l.set); SPV_DECO(m, id, SpvDecorationBinding, l.binding); spv_name(m, id, nm);
    if (inst) { Sym *y = sym_add(c, inst, Y_BLOCK, vt); y->id = id; y->sc = sc; y->lay = lay; y->ro = !q->buffer; y->gv = gi; }
    else for (int k = 0; k < n; k++) { Sym *y = sym_add(c, f[k].name, Y_BMEM, f[k].t); y->id = id; y->sc = sc; y->lay = lay; y->member = k; y->ro = !q->buffer; y->gv = gi; }
}
static void decl_global(C *c) {
    static const int prim_n[] = { 1, 2, 4, 3, 6 };
    if (eat(c, ";")) return;
    if (eat(c, "precision")) { while (!eat(c, ";")) { if (pk(c)->k == TK_END) fail(c, "unexpected end of file"); c->at++; } return; }
    Q q = quals(c, NULL);
    if (q.any && eat(c, ";")) { if (c->stage == SH_GS) { if (q.in && q.inv) c->u->gs_inv = q.inv; if (q.out) { if (q.prim >= 0) c->gs_out = q.prim; if (q.maxv >= 0) c->gs_max = q.maxv; } } if (q.early) c->early = true; for (int k = 0; k < 3; k++) if (q.cs[k]) c->wg[k] = q.cs[k]; return; }
    if (q.any && pk(c)->k == TK_ID && !type_start(c)) {
        if (c->t[c->at + 1].k == TK_OP && c->t[c->at + 1].s[0] == '{') { block(c, &q); return; }
        do ident(c); while (eat(c, ",")); need(c, ";"); return; // invariant gl_Position;
    }
    GTy *base = type_spec(c); if (eat(c, ";")) return;
    for (bool first = true;; first = false) {
        const char *nm = ident(c); if (first && eat(c, "(")) { function(c, base, nm); return; }
        GTy *t = dims(c, base), *e = t; while (e->b == GB_ARRAY) e = e->el; Sym *old = !strncmp(nm, "gl_", 3) ? sym_find(c, nm) : NULL; if (t->b == GB_VOID) fail(c, "'%s' : void variable", nm);
        if (!old && (q.uniform || q.in || q.out || q.buffer)) for (int k = c->ns; k-- > 0;) if (c->sy[k].name == nm && c->sy[k].t == t) old = &c->sy[k]; // khai lại y hệt
        if (old && c->at > c->prelude) { if (q.depth) c->depth_mode = q.depth; if (eat(c, "=")) assign(c); }
        else if (q.uniform) {
            Sym *y = sym_add(c, nm, Y_UNI, t); (void)y; if (e->b == GB_SAMPLER) { if (q.binding >= 0) { u32 *b = mem(c, 4); *b = (u32)q.binding; gv_add(c, GV_SAMPLER, nm, t)->binding = q.binding; c->u->v[c->u->nv - 1].reg = -1; } }
            if (q.loc >= 0 && e->b != GB_SAMPLER) { uniform_ref(c, nm, t); gv_add(c, GV_UNIFORM, nm, t)->loc = q.loc; }
            if (eat(c, "=")) { Val v; init_list(c, t, &v); v = coerce(c, v, t); if (v.k) { u32 *b = mem(c, 64); memcpy(b, v.c, 64); uniform_ref(c, nm, t); gv_add(c, GV_UNIFORM, nm, t)->init = b; } }
        } else if (q.in || q.out) {
            if (c->stage == SH_GS && q.in) { if (t->b != GB_ARRAY) fail(c, "'%s' : geometry shader inputs must be arrays", nm); if (!t->len) t = ty_arr(c, t->el, prim_n[c->gs_in]); }
            if (e->b == GB_BOOL) fail(c, "'%s' : cannot be bool", nm);
            Sym *y = sym_add(c, nm, Y_VAR, t); y->sc = q.in ? SpvStorageClassInput : SpvStorageClassOutput; y->ro = q.in; y->member = q.loc; y->lay = q.flat | q.nopersp << 1 | q.centroid << 2 | q.index << 8;
        } else {
            bool init = is(c, "="); Val v = { 0 };
            if (init) { // thử tính ngay; không phải hằng thì để hàm main bọc ngoài tính
                int at = ++c->at; size_t n = c->m.s[SPV_CODE].n, ln = c->loc.n; u32 lab = c->label; bool dead = c->dead; c->dead = false; init_list(c, t, &v); if (t->b == GB_ARRAY && !t->len) t = v.t; v = coerce(c, v, t); c->m.s[SPV_CODE].n = n; c->loc.n = ln; c->label = lab; c->dead = dead;
                if (q.konst && (v.k || v.kid)) { Sym *y = sym_add(c, nm, Y_CONST, t); y->cv = v; goto next; }
                if (c->ninit == c->cinit) { int cap = c->cinit ? c->cinit * 2 : 16; void *p = mem(c, (size_t)cap * sizeof *c->init); if (c->ninit) memcpy(p, c->init, (size_t)c->ninit * sizeof *c->init); c->init = p; c->cinit = cap; } c->init[c->ninit].at = at; c->init[c->ninit].t = t; c->init[c->ninit].end = c->ns;
            }
            Sym *y = sym_add(c, nm, Y_VAR, t); y->sc = q.shared ? SpvStorageClassWorkgroup : SpvStorageClassPrivate; y->member = -1; y->ro = q.konst; y->id = gvar(c, y->sc, tyid(c, t, 0)); if (init) c->init[c->ninit++].var = y->id;
        }
next:   if (!eat(c, ",")) break;
    }
    need(c, ";");
}

// ======== câu lệnh ========
static void scoped(C *c) { int ns = c->ns; statement(c); c->ns = ns; }
static u32 cond_id(C *c, Val v) { if (v.t->b != GB_BOOL || v.t->r != 1) fail(c, "condition must be bool"); return rv(c, &v); }
static void statement(C *c) {
    Spv *m = &c->m; if (++c->depth > 300) fail(c, "nested too deep"); wake(c);
    if (pk(c)->k == TK_END) fail(c, "syntax error, unexpected end of file");
    if (eat(c, "{")) { int ns = c->ns; while (!eat(c, "}")) statement(c); c->ns = ns; }
    else if (eat(c, ";")) {}
    else if (eat(c, "if")) {
        need(c, "("); u32 x = cond_id(c, expr(c)); need(c, ")"); u32 t = spv_id(m), f = spv_id(m), mg = spv_id(m); SPV_OP(m, SPV_CODE, SpvOpSelectionMerge, mg, 0); size_t at = m->s[SPV_CODE].n; SPV_OP(m, SPV_CODE, SpvOpBranchConditional, x, t, f);
        label(c, t); scoped(c); branch(c, mg); if (eat(c, "else")) { label(c, f); scoped(c); branch(c, mg); } else m->s[SPV_CODE].w[at + 3] = mg; label(c, mg);
    } else if (is(c, "for") || is(c, "while")) {
        bool fr = eat(c, "for"); if (!fr) c->at++; int ns = c->ns, inc = 0; need(c, "("); u32 h = spv_id(m), b = spv_id(m), ct = spv_id(m), mg = spv_id(m), ck = spv_id(m);
        if (fr) { if (!eat(c, ";")) { Q q = quals(c, NULL); if (q.any || (type_start(c) && c->t[c->at + 1].s[0] != '(')) var_local(c, &q, type_spec(c)); else { expr(c); need(c, ";"); } } }
        branch(c, h); label(c, h); SPV_OP(m, SPV_CODE, SpvOpLoopMerge, mg, ct, 0); branch(c, ck); label(c, ck); u32 x = 0;
        if (!is(c, ";") && !is(c, ")")) { if (type_start(c) && c->t[c->at + 1].k == TK_ID) { GTy *t = type_spec(c); const char *nm = ident(c); need(c, "="); Val v = coerce(c, assign(c), t); u32 i = rv(c, &v), id = local(c, tyid(c, t, 0)); SPV_OP(m, SPV_CODE, SpvOpStore, id, i); Sym *y = sym_add(c, nm, Y_VAR, t); y->sc = SpvStorageClassFunction; y->id = id; y->member = -1; x = cond_id(c, vid(t, i)); } else x = cond_id(c, expr(c)); }
        if (fr) { need(c, ";"); inc = c->at; int d = 0; while (d || !is(c, ")")) { if (pk(c)->k == TK_END) fail(c, "unexpected end of file"); if (is(c, "(")) d++; else if (is(c, ")")) d--; c->at++; } } need(c, ")");
        if (x) SPV_OP(m, SPV_CODE, SpvOpBranchConditional, x, b, mg); else SPV_OP(m, SPV_CODE, SpvOpBranch, b); c->dead = true; label(c, b);
        if (c->nj == 64) fail(c, "nested too deep"); c->jump[c->nj++] = (Jump){ mg, ct, true }; int ns2 = c->ns; statement(c); c->ns = ns2; c->nj--; branch(c, ct); label(c, ct); int end = c->at; if (fr) { c->at = inc; if (!is(c, ")")) expr(c); c->at = end; } branch(c, h); label(c, mg); c->ns = ns;
    } else if (eat(c, "do")) {
        u32 h = spv_id(m), b = spv_id(m), ct = spv_id(m), mg = spv_id(m); branch(c, h); label(c, h); SPV_OP(m, SPV_CODE, SpvOpLoopMerge, mg, ct, 0); branch(c, b); label(c, b); if (c->nj == 64) fail(c, "nested too deep"); c->jump[c->nj++] = (Jump){ mg, ct, true }; scoped(c); c->nj--; branch(c, ct); label(c, ct);
        if (!eat(c, "while")) need(c, "while"); need(c, "("); u32 x = cond_id(c, expr(c)); need(c, ")"); need(c, ";"); SPV_OP(m, SPV_CODE, SpvOpBranchConditional, x, h, mg); c->dead = true; label(c, mg);
    } else if (eat(c, "switch")) {
        need(c, "("); Val v = expr(c); need(c, ")"); need(c, "{"); if (v.t->b != GB_INT && v.t->b != GB_UINT) fail(c, "switch needs an integer"); u32 x = rv(c, &v), mg = spv_id(m); int ns = c->ns, at = c->at, d = 0, n = 0, cap = 0; u32 *w = NULL, *lb = NULL; i32 *lit = NULL; u32 def = 0; (void)w;
        for (; !(d == 0 && is(c, "}")); c->at++) { if (pk(c)->k == TK_END) fail(c, "unexpected end of file"); if (is(c, "{")) d++; else if (is(c, "}")) d--; else if (!d && (is(c, "case") || is(c, "default"))) { bool df = is(c, "default"); if (n == cap) { cap = cap ? cap * 2 : 32; u32 *l2 = mem(c, (size_t)cap * 4); i32 *i2 = mem(c, (size_t)cap * 4); if (n) { memcpy(l2, lb, (size_t)n * 4); memcpy(i2, lit, (size_t)n * 4); } lb = l2; lit = i2; } lb[n] = spv_id(m); lit[n] = 0; if (df) def = lb[n]; else { c->at++; lit[n] = const_int(c); c->at--; } n++; } }
        c->at = at; SPV_OP(m, SPV_CODE, SpvOpSelectionMerge, mg, 0); int k = 0, z = 0; for (int j = 0; j < n; j++) z += lb[j] != def; spv_put(m, SPV_CODE, (u32)(3 + 2 * z) << 16 | SpvOpSwitch); spv_put(m, SPV_CODE, x); spv_put(m, SPV_CODE, def ? def : mg); for (int j = 0; j < n; j++) if (lb[j] != def) { spv_put(m, SPV_CODE, (u32)lit[j]); spv_put(m, SPV_CODE, lb[j]); } c->dead = true;
        if (c->nj == 64) fail(c, "nested too deep"); Jump j = { mg, 0, false }; for (int q = c->nj; q-- > 0;) if (c->jump[q].loop) { j.cont = c->jump[q].cont; break; } c->jump[c->nj++] = j;
        while (!eat(c, "}")) { if (is(c, "case") || is(c, "default")) { bool df = is(c, "default"); c->at++; if (!df) { size_t cn = m->s[SPV_CODE].n; const_int(c); m->s[SPV_CODE].n = cn; } need(c, ":"); if (k < n) { branch(c, lb[k]); label(c, lb[k++]); } } else statement(c); }
        c->nj--; branch(c, mg); label(c, mg); c->ns = ns;
    } else if (eat(c, "break")) { need(c, ";"); if (!c->nj) fail(c, "'break' outside a loop or switch"); branch(c, c->jump[c->nj - 1].mrg); }
    else if (eat(c, "continue")) { need(c, ";"); if (!c->nj || !c->jump[c->nj - 1].cont) fail(c, "'continue' outside a loop"); branch(c, c->jump[c->nj - 1].cont); }
    else if (eat(c, "discard")) { need(c, ";"); if (c->stage != SH_PS) fail(c, "'discard' only works in a fragment shader"); kill_pixel(c); }
    else if (eat(c, "return")) {
        GTy *t = c->cur ? c->cur->ret : NULL; if (!t) fail(c, "'return' outside a function"); if (eat(c, ";")) { if (t->b != GB_VOID) fail(c, "'return' needs a value"); spv_put(m, SPV_CODE, 1u << 16 | SpvOpReturn); } else { Val v = expr(c); need(c, ";"); if (t->b == GB_VOID) { if (v.t->b != GB_VOID) fail(c, "void function cannot return a value"); spv_put(m, SPV_CODE, 1u << 16 | SpvOpReturn); } else { v = coerce(c, v, t); u32 x = rv(c, &v); SPV_OP(m, SPV_CODE, SpvOpReturnValue, x); } }
        c->dead = true;
    } else {
        int at = c->at; Q q = quals(c, NULL); bool ty_ = type_start(c);
        if (eat(c, "precision")) { while (!eat(c, ";")) c->at++; }
        else if (q.any || (ty_ && !(c->t[c->at + 1].k == TK_OP && c->t[c->at + 1].s[0] == '('))) {
            if (!q.any && c->t[c->at + 1].k == TK_OP && c->t[c->at + 1].s[0] == '[') { int j = c->at + 1, d = 0; do { if (c->t[j].k == TK_END) break; if (c->t[j].s[0] == '[') d++; else if (c->t[j].s[0] == ']') d--; j++; } while (d); if (c->t[j].k != TK_ID) { c->at = at; expr(c); need(c, ";"); c->depth--; return; } }
            GTy *t = type_spec(c); if (!eat(c, ";")) var_local(c, &q, t);
        } else { expr(c); need(c, ";"); }
    }
    c->depth--;
}

// ======== biến gl_* có sẵn ========
static bool mention(C *c, const char *s) { for (int k = c->at; k < c->nt; k++) if (c->t[k].k == TK_ID && c->t[k].s == s) return true; return false; }
static int max_index(C *c, const char *s, int all) { int n = 0; for (int k = c->at; k + 2 < c->nt; k++) if (c->t[k].k == TK_ID && c->t[k].s == s) { if (c->t[k + 1].s[0] != '[') return all; if (c->t[k + 2].k == TK_INT && c->t[k + 3].s && c->t[k + 3].s[0] == ']') { int v = (int)c->t[k + 2].v.u + 1; if (v > n && v <= all) n = v; } else return all; } return n ? n : all; }
static u32 bi_var(C *c, const char *name, GTy *t, int sc, int bi) { u32 id = gvar(c, sc, tyid(c, t, 0)); SPV_DECO(&c->m, id, SpvDecorationBuiltIn, (u32)bi); if (c->stage == SH_PS && sc == SpvStorageClassInput && (t->b == GB_INT || t->b == GB_UINT)) SPV_DECO(&c->m, id, SpvDecorationFlat); if (name) { Sym *y = sym_add(c, atom(c, name), Y_VAR, t); y->sc = sc; y->id = id; y->ro = sc == SpvStorageClassInput; y->member = -1; } return id; }
static void io_sym(C *c, const char *name, const char *out, GTy *t, bool in) { const char *n = atom(c, name); if (!mention(c, n)) return; Sym *y = sym_add(c, n, Y_VAR, t); y->sc = in ? SpvStorageClassInput : SpvStorageClassOutput; y->ro = in; y->out = out ? atom(c, out) : NULL; y->member = -1; }
static const char prelude_src[] =
    "uniform mat4 gl_ModelViewMatrix;uniform mat4 gl_ProjectionMatrix;uniform mat4 gl_ModelViewProjectionMatrix;uniform mat4 gl_TextureMatrix[8];uniform mat3 gl_NormalMatrix;uniform float gl_NormalScale;"
    "uniform mat4 gl_ModelViewMatrixInverse;uniform mat4 gl_ProjectionMatrixInverse;uniform mat4 gl_ModelViewProjectionMatrixInverse;uniform mat4 gl_TextureMatrixInverse[8];uniform mat4 gl_ModelViewMatrixTranspose;uniform mat4 gl_ProjectionMatrixTranspose;uniform mat4 gl_ModelViewProjectionMatrixTranspose;uniform mat4 gl_TextureMatrixTranspose[8];"
    "uniform mat4 gl_ModelViewMatrixInverseTranspose;uniform mat4 gl_ProjectionMatrixInverseTranspose;uniform mat4 gl_ModelViewProjectionMatrixInverseTranspose;uniform mat4 gl_TextureMatrixInverseTranspose[8];"
    "struct gl_DepthRangeParameters{float near;float far;float diff;};uniform gl_DepthRangeParameters gl_DepthRange;uniform vec4 gl_ClipPlane[8];"
    "struct gl_PointParameters{float size;float sizeMin;float sizeMax;float fadeThresholdSize;float distanceConstantAttenuation;float distanceLinearAttenuation;float distanceQuadraticAttenuation;};uniform gl_PointParameters gl_Point;"
    "struct gl_MaterialParameters{vec4 emission;vec4 ambient;vec4 diffuse;vec4 specular;float shininess;};uniform gl_MaterialParameters gl_FrontMaterial;uniform gl_MaterialParameters gl_BackMaterial;"
    "struct gl_LightSourceParameters{vec4 ambient;vec4 diffuse;vec4 specular;vec4 position;vec4 halfVector;vec3 spotDirection;float spotExponent;float spotCutoff;float spotCosCutoff;float constantAttenuation;float linearAttenuation;float quadraticAttenuation;};uniform gl_LightSourceParameters gl_LightSource[8];"
    "struct gl_LightModelParameters{vec4 ambient;};uniform gl_LightModelParameters gl_LightModel;struct gl_LightModelProducts{vec4 sceneColor;};uniform gl_LightModelProducts gl_FrontLightModelProduct;uniform gl_LightModelProducts gl_BackLightModelProduct;"
    "struct gl_LightProducts{vec4 ambient;vec4 diffuse;vec4 specular;};uniform gl_LightProducts gl_FrontLightProduct[8];uniform gl_LightProducts gl_BackLightProduct[8];uniform vec4 gl_TextureEnvColor[8];"
    "uniform vec4 gl_EyePlaneS[8];uniform vec4 gl_EyePlaneT[8];uniform vec4 gl_EyePlaneR[8];uniform vec4 gl_EyePlaneQ[8];uniform vec4 gl_ObjectPlaneS[8];uniform vec4 gl_ObjectPlaneT[8];uniform vec4 gl_ObjectPlaneR[8];uniform vec4 gl_ObjectPlaneQ[8];"
    "struct gl_FogParameters{vec4 color;float density;float start;float end;float scale;};uniform gl_FogParameters gl_Fog;uniform float gl_vgAlphaRef;"
    "const int gl_MaxLights=8;const int gl_MaxClipPlanes=8;const int gl_MaxTextureUnits=8;const int gl_MaxTextureCoords=8;const int gl_MaxVertexAttribs=16;const int gl_MaxVertexUniformComponents=4096;const int gl_MaxVaryingFloats=64;const int gl_MaxVertexTextureImageUnits=16;const int gl_MaxCombinedTextureImageUnits=48;const int gl_MaxTextureImageUnits=16;const int gl_MaxFragmentUniformComponents=4096;const int gl_MaxDrawBuffers=8;const int gl_MaxClipDistances=8;const int gl_MaxVaryingComponents=64;";
static void declare_gl(C *c) {
    GTy *v4 = ty(c, GB_FLOAT, 4, 1), *f1 = ty(c, GB_FLOAT, 1, 1), *i1 = ty(c, GB_INT, 1, 1); Spv *m = &c->m; const int I = SpvStorageClassInput, O = SpvStorageClassOutput; int st = c->stage;
#define HAS(n) mention(c, atom(c, n))
    if (st == SH_VS) {
        c->pos = bi_var(c, "gl_Position", v4, O, SpvBuiltInPosition); c->psize = bi_var(c, "gl_PointSize", f1, O, SpvBuiltInPointSize);
        if (HAS("gl_VertexID")) bi_var(c, "gl_VertexID", i1, I, SpvBuiltInVertexIndex); if (HAS("gl_InstanceID")) bi_var(c, "gl_InstanceID", i1, I, SpvBuiltInInstanceIndex);
        static const char *const at[] = { "gl_Vertex", "gl_Normal", "gl_Color", "gl_SecondaryColor", "gl_FogCoord" }; if (HAS("ftransform") && !HAS("gl_Vertex")) { Sym *y = sym_add(c, atom(c, "gl_Vertex"), Y_VAR, v4); y->sc = I; y->ro = true; y->member = -1; }
        for (int k = 0; k < 5; k++) io_sym(c, at[k], NULL, k == 1 ? ty(c, GB_FLOAT, 3, 1) : k == 4 ? f1 : v4, true); for (int k = 0; k < 8; k++) io_sym(c, atomf(c, "gl_MultiTexCoord%d", k), NULL, v4, true);
    }
    if (st == SH_VS || st == SH_GS) { io_sym(c, "gl_FrontColor", "gl_Color", v4, false); io_sym(c, "gl_FrontSecondaryColor", "gl_SecondaryColor", v4, false); io_sym(c, "gl_BackColor", "gl_BackColor", v4, false); io_sym(c, "gl_BackSecondaryColor", "gl_BackSecondaryColor", v4, false); io_sym(c, "gl_FogFragCoord", NULL, f1, false); if (HAS("gl_ClipVertex")) { Sym *y = sym_add(c, atom(c, "gl_ClipVertex"), Y_VAR, v4); y->sc = SpvStorageClassPrivate; y->member = -1; y->id = gvar(c, SpvStorageClassPrivate, tyid(c, v4, 0)); }
        if (HAS("gl_ClipDistance")) { spv_cap(m, SpvCapabilityClipDistance); bi_var(c, "gl_ClipDistance", ty_arr(c, f1, max_index(c, atom(c, "gl_ClipDistance"), 8)), O, SpvBuiltInClipDistance); } }
    if (st == SH_GS) {
        spv_cap(m, SpvCapabilityGeometry); c->pos = bi_var(c, "gl_Position", v4, O, SpvBuiltInPosition); static const int prim_n[] = { 1, 2, 4, 3, 6 }; int n = prim_n[c->gs_in];
        if (HAS("gl_PointSize") || c->gs_out == 0) { spv_cap(m, SpvCapabilityGeometryPointSize); c->psize = bi_var(c, "gl_PointSize", f1, O, SpvBuiltInPointSize); }
        if (HAS("gl_in")) { Blk *b = mem(c, sizeof *b); b->name = b->inst = atom(c, "gl_in"); b->arr = true; b->m = mem(c, 2 * sizeof *b->m); GTy *t = ty_arr(c, v4, n); b->m[b->nm++] = (Sym){ .name = atom(c, "gl_Position"), .kind = Y_VAR, .sc = I, .t = t, .ro = true, .member = -1, .id = bi_var(c, NULL, t, I, SpvBuiltInPosition) }; sym_add(c, b->inst, Y_IBLK, NULL)->blk = b; }
        if (HAS("gl_PrimitiveIDIn")) bi_var(c, "gl_PrimitiveIDIn", i1, I, SpvBuiltInPrimitiveId); if (HAS("gl_PrimitiveID")) bi_var(c, "gl_PrimitiveID", i1, O, SpvBuiltInPrimitiveId); if (HAS("gl_InvocationID")) bi_var(c, "gl_InvocationID", i1, I, SpvBuiltInInvocationId);
        if (HAS("gl_Layer")) bi_var(c, "gl_Layer", i1, O, SpvBuiltInLayer); if (HAS("gl_ViewportIndex")) { spv_cap(m, SpvCapabilityMultiViewport); bi_var(c, "gl_ViewportIndex", i1, O, SpvBuiltInViewportIndex); }
    }
    if (st == SH_PS) {
        if (HAS("gl_FragCoord")) bi_var(c, "gl_FragCoord", v4, I, SpvBuiltInFragCoord); if (HAS("gl_FrontFacing")) bi_var(c, "gl_FrontFacing", ty(c, GB_BOOL, 1, 1), I, SpvBuiltInFrontFacing); if (HAS("gl_PointCoord")) bi_var(c, "gl_PointCoord", ty(c, GB_FLOAT, 2, 1), I, SpvBuiltInPointCoord);
        if (HAS("gl_FragDepth")) { bi_var(c, "gl_FragDepth", f1, O, SpvBuiltInFragDepth); c->depth_w = true; } if (HAS("gl_PrimitiveID")) { spv_cap(m, SpvCapabilityGeometry); bi_var(c, "gl_PrimitiveID", i1, I, SpvBuiltInPrimitiveId); } if (HAS("gl_Layer")) { spv_cap(m, SpvCapabilityGeometry); bi_var(c, "gl_Layer", i1, I, SpvBuiltInLayer); }
        if (HAS("gl_SampleID")) { spv_cap(m, SpvCapabilitySampleRateShading); bi_var(c, "gl_SampleID", i1, I, SpvBuiltInSampleId); } if (HAS("gl_SamplePosition")) { spv_cap(m, SpvCapabilitySampleRateShading); bi_var(c, "gl_SamplePosition", ty(c, GB_FLOAT, 2, 1), I, SpvBuiltInSamplePosition); } if (HAS("gl_SampleMask")) bi_var(c, "gl_SampleMask", ty_arr(c, i1, 1), O, SpvBuiltInSampleMask);
        if (HAS("gl_FragColor")) c->u->frag_color = true; io_sym(c, "gl_FragColor", NULL, v4, false); if (HAS("gl_FragData")) io_sym(c, "gl_FragData", NULL, ty_arr(c, v4, max_index(c, atom(c, "gl_FragData"), 8)), false);
        io_sym(c, "gl_Color", NULL, v4, true); io_sym(c, "gl_SecondaryColor", NULL, v4, true); io_sym(c, "gl_FogFragCoord", NULL, f1, true);
        if (HAS("gl_BackColor")) io_sym(c, "gl_BackColor", NULL, v4, true); if (HAS("gl_BackSecondaryColor")) io_sym(c, "gl_BackSecondaryColor", NULL, v4, true); // chỉ mã do nt_gl.c sinh ra dùng, để chiếu sáng hai mặt
    }
    if (HAS("gl_TexCoord") && st != SH_CS) io_sym(c, "gl_TexCoord", NULL, ty_arr(c, v4, max_index(c, atom(c, "gl_TexCoord"), 8)), st == SH_PS);
    if (st == SH_CS) { GTy *u3 = ty(c, GB_UINT, 3, 1); static const struct { const char *n; int b; } cs[] = { { "gl_GlobalInvocationID", SpvBuiltInGlobalInvocationId }, { "gl_LocalInvocationID", SpvBuiltInLocalInvocationId }, { "gl_WorkGroupID", SpvBuiltInWorkgroupId }, { "gl_NumWorkGroups", SpvBuiltInNumWorkgroups } }; for (int k = 0; k < 4; k++) if (HAS(cs[k].n)) bi_var(c, cs[k].n, u3, I, cs[k].b); if (HAS("gl_LocalInvocationIndex")) bi_var(c, "gl_LocalInvocationIndex", ty(c, GB_UINT, 1, 1), I, SpvBuiltInLocalInvocationIndex); }
}
static void entry(C *c) { // hàm main bọc ngoài: giá trị đầu của biến toàn cục, main của shader, rồi phần sửa trục và alpha test
    Spv *m = &c->m; u32 id = spv_id(m), v = spv_void(m), ft = spv_unique(m, SpvOpTypeFunction, false, 1, &v); SPV_OP(m, SPV_CODE, SpvOpFunction, v, id, 0, ft); label(c, spv_id(m)); size_t at = m->s[SPV_CODE].n; c->loc.n = 0;
    for (int k = 0; k < c->ninit; k++) { int ns = c->ns, now = c->at; c->at = c->init[k].at; Val x; init_list(c, c->init[k].t, &x); x = coerce(c, x, c->init[k].t); SPV_OP(m, SPV_CODE, SpvOpStore, c->init[k].var, rv(c, &x)); c->at = now; c->ns = ns; }
    if (c->stage == SH_VS && !c->points_w) SPV_OP(m, SPV_CODE, SpvOpStore, c->psize, spv_f(m, 1));
    SPV_VAL(m, SpvOpFunctionCall, v, c->main_id); if (c->stage == SH_VS) fix_position(c);
    int af = c->stage == SH_PS && c->ln ? c->ln->alpha : 0;
    if (af && af != 0x207 && c->colour[0]) {
        GTy *f1 = ty(c, GB_FLOAT, 1, 1); u32 ref = 0, idx[2] = { spv_i(m, 0), spv_u(m, 3) }; Sym *y = NULL; for (int k = 0; k < c->ns; k++) if (c->sy[k].id == c->colour[0]) y = &c->sy[k];
        if (y && y->t->b == GB_ARRAY ? y->t->el->r == 4 : y && y->t->r == 4 && y->t->b == GB_FLOAT) {
            Val r = uniform_ref(c, atom(c, "gl_vgAlphaRef"), f1); ref = rv(c, &r); u32 p[3] = { c->colour[0], idx[0], idx[1] }; bool arr = y->t->b == GB_ARRAY; if (!arr) p[1] = idx[1]; u32 pt = spv_val(m, SpvOpAccessChain, spv_ptr(m, SpvStorageClassOutput, spv_float(m, 32)), arr ? 3 : 2, p), a = SPV_VAL(m, SpvOpLoad, spv_float(m, 32), pt);
            static const u16 op[] = { 0, SpvOpFOrdLessThan, SpvOpFOrdEqual, SpvOpFOrdLessThanEqual, SpvOpFOrdGreaterThan, SpvOpFOrdNotEqual, SpvOpFOrdGreaterThanEqual }; u32 ok = af == 0x200 ? num_id(c, GB_BOOL, (Num){ .u = 0 }) : SPV_VAL(m, op[(af - 0x200) % 7], spv_bool(m), a, ref), mg = spv_id(m), kl = spv_id(m); SPV_OP(m, SPV_CODE, SpvOpSelectionMerge, mg, 0); SPV_OP(m, SPV_CODE, SpvOpBranchConditional, ok, mg, kl); label(c, kl); spv_put(m, SPV_CODE, 1u << 16 | SpvOpTerminateInvocation); c->dead = true; label(c, mg);
        }
    }
    finish_body(c, at, ty(c, GB_VOID, 1, 1));
    if (c->ubo) { // giờ mới biết hết các thành viên của khối uniform thường
        u32 *e = mem(c, (size_t)(c->nm + 1) * 4), size = 16; for (int k = 0; k < c->nm; k++) e[k + 1] = tyid(c, c->mty[k], 1); u32 st = e[0] = spv_id(m); spv_op(m, SPV_GLOBALS, SpvOpTypeStruct, c->nm + 1, e); SPV_DECO(m, st, SpvDecorationBlock);
        for (int k = 0; k < c->nm; k++) { GTy *t = c->mty[k]; SPV_DECO_M(m, st, (u32)k, SpvDecorationOffset, c->mo[k]); u32 z = c->mo[k] + gsl_size(t, false, false); if (z > size) size = z; while (t->b == GB_ARRAY) t = t->el; if (t->c > 1) { SPV_DECO_M(m, st, (u32)k, SpvDecorationMatrixStride, 16); SPV_DECO_M(m, st, (u32)k, SpvDecorationColMajor); } }
        u32 p = spv_ptr(m, SpvStorageClassUniform, st); SPV_OP(m, SPV_GLOBALS, SpvOpVariable, p, c->ubo, SpvStorageClassUniform); ShRes r = { .cls = RES_CBV, .count = 1, .size = (size + 15) / 16, .read = 1 }; ShLoc l; c->o.locate(c->o.who, c->stage, &r, &l); SPV_DECO(m, c->ubo, SpvDecorationDescriptorSet, l.set); SPV_DECO(m, c->ubo, SpvDecorationBinding, l.binding); if (r.size > 4096) fail(c, "too many uniforms");
        ShRes *a = realloc(c->u->sh.res, (size_t)(c->u->sh.res_n + 1) * sizeof *a); if (!a) fail(c, "out of memory"); c->u->sh.res = a; a[c->u->sh.res_n++] = r;
    }
    static const u8 model[] = { [SH_VS] = SpvExecutionModelVertex, [SH_GS] = SpvExecutionModelGeometry, [SH_PS] = SpvExecutionModelFragment, [SH_CS] = SpvExecutionModelGLCompute }; u32 *e = mem(c, (size_t)(c->ngl + 5) * 4); e[0] = model[c->stage]; e[1] = id; e[2] = 0x6e69616d; e[3] = 0; memcpy(e + 4, c->gl, (size_t)c->ngl * 4); spv_op(m, SPV_ENTRY, SpvOpEntryPoint, 4 + c->ngl, e);
    if (c->stage == SH_PS) { SPV_OP(m, SPV_MODES, SpvOpExecutionMode, id, SpvExecutionModeOriginUpperLeft); if (c->depth_w) SPV_OP(m, SPV_MODES, SpvOpExecutionMode, id, SpvExecutionModeDepthReplacing); if (c->early) SPV_OP(m, SPV_MODES, SpvOpExecutionMode, id, SpvExecutionModeEarlyFragmentTests); }
    if (c->stage == SH_GS) { static const u8 in[] = { SpvExecutionModeInputPoints, SpvExecutionModeInputLines, SpvExecutionModeInputLinesAdjacency, SpvExecutionModeTriangles, SpvExecutionModeInputTrianglesAdjacency }; SPV_OP(m, SPV_MODES, SpvOpExecutionMode, id, in[c->gs_in]); SPV_OP(m, SPV_MODES, SpvOpExecutionMode, id, c->gs_out == 0 ? SpvExecutionModeOutputPoints : c->gs_out == 5 ? SpvExecutionModeOutputLineStrip : SpvExecutionModeOutputTriangleStrip); if (c->gs_max < 0) fail(c, "geometry shader needs layout(max_vertices)"); SPV_OP(m, SPV_MODES, SpvOpExecutionMode, id, SpvExecutionModeOutputVertices, (u32)c->gs_max); SPV_OP(m, SPV_MODES, SpvOpExecutionMode, id, SpvExecutionModeInvocations, (u32)(c->u->gs_inv ? c->u->gs_inv : 1)); }
    if (c->stage == SH_CS) SPV_OP(m, SPV_MODES, SpvOpExecutionMode, id, SpvExecutionModeLocalSize, (u32)(c->wg[0] ? c->wg[0] : 1), (u32)(c->wg[1] ? c->wg[1] : 1), (u32)(c->wg[2] ? c->wg[2] : 1));
    if (c->ln && c->ln->xfb && c->ln->last) { spv_cap(m, SpvCapabilityTransformFeedback); SPV_OP(m, SPV_MODES, SpvOpExecutionMode, id, SpvExecutionModeXfb); }
}
bool gsl_compile(const char *src, size_t n, int stage, const GLink *link, GUnit *u) {
    memset(u, 0, sizeof *u); C *c = calloc(1, sizeof *c); if (!c) return false;
    c->u = u; c->ln = link; c->stage = stage; c->gs_max = -1; c->gs_in = 3; c->gs_out = 6; Dev *d = dev_get(); if (d) gfx_opts(d, &c->o); c->demote = c->o.demote; spv_begin(&c->m); c->dead = true; u->sh.stage = stage;
    if (!setjmp(c->jb)) {
        if (!d) fail(c, "no Vulkan device"); preprocess(c, src, n); push(c, &c->out, (Tok){ .k = TK_END, .s = "", .line = c->out.n ? c->out.t[c->out.n - 1].line : 1 }); for (int k = 0; k < 4; k++) push(c, &c->out, c->out.t[c->out.n - 1]);
        c->t = c->out.t; c->nt = c->out.n; c->depth = 0;
        for (int k = 0; stage == SH_GS && k + 3 < c->nt; k++) if (!strcmp(c->t[k].s, "layout")) { int j = k + 2, pr = -1; for (; j + 1 < c->nt && c->t[j].s[0] != ')'; j++) { static const char *const nm[] = { "points", "lines", "lines_adjacency", "triangles", "triangles_adjacency", "line_strip", "triangle_strip" }; for (int z = 0; z < 7; z++) if (!strcmp(c->t[j].s, nm[z])) pr = z; } if (pr >= 0 && !strcmp(c->t[j + 1].s, "in") && pr < 5) c->gs_in = pr; else if (pr >= 0 && !strcmp(c->t[j + 1].s, "out")) c->gs_out = pr; }
        declare_gl(c); bool any = false; for (int k = 0; !any && k < c->nt; k++) any = c->t[k].k == TK_ID && c->t[k].s[0] == 'g' && c->t[k].s[1] == 'l' && c->t[k].s[2] == '_'; any |= mention(c, atom(c, "ftransform"));
        if (any) { TokV p = { 0 }; lex(c, prelude_src, sizeof prelude_src - 1, &p); int pn = p.n; for (int k = 0; k < pn; k++) p.t[k].line = 0; Tok *all = mem(c, (size_t)(pn + c->nt) * sizeof *all); memcpy(all, p.t, (size_t)pn * sizeof *all); memcpy(all + pn, c->t, (size_t)c->nt * sizeof *all); c->t = all; c->nt += pn; c->prelude = pn; }
        while (pk(c)->k != TK_END) { decl_global(c); c->depth = 0; }
        if (c->main_id || link) { if (!c->main_id) fail(c, "no 'main' function"); entry(c); u->ok = true; } else { u->ok = true; } // thiếu main chỉ là lỗi lúc nối
        if (c->m.oom) { u->ok = false; say(u, "ERROR: out of memory\n"); }
    }
    u->version = c->ver; u->core = !c->compat; u->gs_in = c->gs_in; u->gs_out = c->gs_out; u->gs_max = c->gs_max; u->sh.writes_depth = c->depth_w; free(c->loc.w);
    if (u->ok && c->main_id) { u->sh.code = spv_finish(&c->m, &u->sh.words); if (!u->sh.code) u->ok = false; } else spv_drop(&c->m);
    u->mem = c->mem; free(c); return u->ok;
}
void gsl_free(GUnit *u) { for (GMem *m = u->mem; m;) { GMem *n = m->next; free(m); m = n; } free(u->sh.code); free(u->sh.res); free(u->log); memset(u, 0, sizeof *u); }
