// ======== cmd.exe nhỏ: đủ cho "cmd /c ..." và tệp .bat của bộ cài và trình khởi chạy ========
// Đọc một dòng (hoặc cả khối ngoặc) -> thay %biến% -> dựng cây lệnh -> chạy cây.
// Có: ngoặc nhiều dòng, &, &&, ||, ống, chuyển hướng, if/else, for (danh sách, /L, /F, /D, /R), call :nhãn, goto, set (/a, cắt và thay chuỗi, !biến!), ký tự đại diện.
// Chưa có: set /p có lời nhắc từ console riêng, đọc thư mục bằng dir đầy đủ.
#include <ctype.h>
#include <fnmatch.h>
extern bool name_like(const char *pattern, const char *name); // nt_core.c

typedef struct Batch { char **line; int n, at; char *arg[64]; int argc; struct Batch *up; char *env_was[4096]; int env_n; bool saved, delay_was; } Batch;
static u32 cmd_level; static bool cmd_same, cmd_quit, cmd_echo = true, cmd_jump, cmd_delay;
static struct { char name; const char *value; } for_var[32]; static int for_n;
static void say(const char *f, ...) { va_list a; va_start(a, f); vdprintf(1, f, a); va_end(a); }
static void say_err(const char *f, ...) { va_list a; va_start(a, f); vdprintf(2, f, a); va_end(a); }

typedef struct { char *s; size_t n, cap; } Str;
static void add(Str *t, const char *s, size_t n) {
    if (t->n + n + 1 > t->cap) { t->cap = (t->n + n + 1) * 2 + 64; if (!(t->s = realloc(t->s, t->cap))) die("hết bộ nhớ"); }
    memcpy(t->s + t->n, s, n); t->n += n; t->s[t->n] = 0;
}
static void unquote(char *v) { size_t n = strlen(v); if (n && v[0] == '"') { memmove(v, v + 1, n--); if (n && v[n - 1] == '"') v[n - 1] = 0; } }
// %~dpnxsa1: phần đường dẫn của một tham số
static const char *path_part(Str *o, const char *p, const char *end, const char *value) { // p: ngay sau dấu ~, end: chữ tên tham số
    bool d = false, dir = false, name = false, ext = false, full = false, size = false; char v[PATH_MAX], t[PATH_MAX];
    for (; p < end; p++) switch (*p | 32) { case 'd': d = true; break; case 'p': dir = true; break; case 'n': name = true; break; case 'x': ext = true; break; case 'f': full = true; break; case 'z': size = true; break; }
    snprintf(v, sizeof v, "%s", value); unquote(v);
    if (size) { char h[PATH_MAX]; struct stat s; if (path_host(v, h, sizeof h) && !stat(h, &s)) { snprintf(t, sizeof t, "%lld", (long long)s.st_size); add(o, t, strlen(t)); } }
    else if (!(d || dir || name || ext || full) || !path_full(v, t, sizeof t)) add(o, v, strlen(v));
    else if (full) add(o, t, strlen(t));
    else {
        char *k = strrchr(t, '\\'), *leaf = k ? k + 1 : t, *dot = strrchr(leaf, '.'); if (!dot) dot = leaf + strlen(leaf);
        if (d) add(o, t, 2);
        if (dir) add(o, t + 2, (size_t)(leaf - t) - 2);
        if (name) add(o, leaf, (size_t)(dot - leaf));
        if (ext) add(o, dot, strlen(dot));
    }
    return end + 1;
}
static char *cmd_var(const char *name) { // người gọi free; NULL: không có
    char t[PATH_MAX], *v = env_dup(name); if (v) return v;
    if (!strcasecmp(name, "errorlevel")) snprintf(t, sizeof t, "%d", (i32)cmd_level);
    else if (!strcasecmp(name, "cd")) cwd_get(t, sizeof t);
    else if (!strcasecmp(name, "random")) snprintf(t, sizeof t, "%u", (u32)(now_ns() / 1000 * 2654435761u) >> 17);
    else if (!strcasecmp(name, "date") || !strcasecmp(name, "time")) { time_t now = time(NULL); struct tm m; localtime_r(&now, &m); strftime(t, sizeof t, (name[0] | 32) == 'd' ? "%a %m/%d/%Y" : "%H:%M:%S.00", &m); }
    else return NULL;
    return strdup(t);
}
static bool var_text(Str *o, const char *s, size_t n) { // ruột của %...%: tên, tên:a=b, tên:~vị trí,dài. false: không có biến đó
    char name[512]; const char *mod = memchr(s, ':', n); size_t k = mod ? (size_t)(mod - s) : n; if (k >= sizeof name) return false;
    memcpy(name, s, k); name[k] = 0; char *v = cmd_var(name); if (!v) return false;
    if (!mod || mod + 1 == s + n) add(o, v, strlen(v));
    else if (mod[1] == '~') {
        long len = (long)strlen(v), from = strtol(mod + 2, NULL, 10), count = len; const char *c = memchr(mod, ',', n - k); if (c) count = strtol(c + 1, NULL, 10);
        if (from < 0) from += len;
        if (from < 0) from = 0;
        if (from > len) from = len;
        if (count < 0) count += len - from;
        if (count > len - from) count = len - from;
        if (count > 0) add(o, v + from, (size_t)count);
    } else {
        const char *eq = memchr(mod + 1, '=', n - k - 1), *end = s + n, *from = mod + 1; bool head = *from == '*'; if (head) from++;
        size_t fl = eq ? (size_t)(eq - from) : 0;
        if (!eq || !fl) add(o, v, strlen(v));
        else for (const char *p = v; *p;) {
            if (!strncasecmp(p, from, fl)) { add(o, eq + 1, (size_t)(end - eq - 1)); p += fl; if (head) { add(o, p, strlen(p)); break; } }
            else if (head) { const char *q = strcasestr(p, from); (void)q; bool any = false; for (const char *z = p; *z; z++) if (!strncasecmp(z, from, fl)) { p = z; any = true; break; } if (!any) { add(o, p, strlen(p)); break; } }
            else add(o, p++, 1);
        }
    }
    free(v); return true;
}
static char *expand_line(const char *s, const Batch *b) { // thay %biến% và tham số. Ngoài tệp .bat, biến không có thì giữ nguyên chữ
    Str o = { 0 }; add(&o, "", 0);
    while (*s) {
        if (*s != '%') { const char *e = strchrnul(s, '%'); add(&o, s, (size_t)(e - s)); s = e; continue; }
        if (b && s[1] == '%') { add(&o, "%", 1); s += 2; continue; }
        if (b && s[1] == '*') { for (int i = 1; i < b->argc; i++) { if (i > 1) add(&o, " ", 1); add(&o, b->arg[i], strlen(b->arg[i])); } s += 2; continue; }
        if (b && s[1] >= '0' && s[1] <= '9') { int i = s[1] - '0'; if (i < b->argc) add(&o, b->arg[i], strlen(b->arg[i])); s += 2; continue; }
        if (b && s[1] == '~') { const char *p = s + 2; while (isalpha((u8)*p)) p++; if (*p >= '0' && *p <= '9') { int i = *p - '0'; s = path_part(&o, s + 2, p, i < b->argc ? b->arg[i] : ""); continue; } }
        const char *e = strchr(s + 1, '%'), *nl = strchr(s, '\n');
        if (e && e > s + 1 && (!nl || e < nl)) { if (var_text(&o, s + 1, (size_t)(e - s - 1)) || b) { s = e + 1; continue; } }
        if (!b) add(&o, "%", 1);
        s++;
    }
    return o.s;
}
static char *expand_late(const char *s) { // lúc chạy: %i của for, rồi !biến! nếu đang bật
    Str o = { 0 }; add(&o, "", 0);
    while (*s) {
        if (*s == '%' && for_n) {
            const char *p = s + 1; if (*p == '~') { p++; while (isalpha((u8)*p) && isalpha((u8)p[1])) p++; }
            int i = for_n; while (i-- && for_var[i].name != *p) {}
            if (*p && i >= 0) { if (s[1] == '~') s = path_part(&o, s + 2, p, for_var[i].value); else { add(&o, for_var[i].value, strlen(for_var[i].value)); s = p + 1; } continue; }
        } else if (*s == '!' && cmd_delay) { const char *e = strchr(s + 1, '!'); if (e) { if (e > s + 1) var_text(&o, s + 1, (size_t)(e - s - 1)); s = e + 1; continue; } s++; continue; }
        add(&o, s++, 1);
    }
    return o.s;
}
static char *word(char **p) { // tách một từ, giữ nguyên dấu nháy bên trong trừ cặp bao ngoài; sửa ngay trên chuỗi
    char *s = *p; while (*s == ' ' || *s == '\t' || *s == ',' || *s == ';' || *s == '=') s++;
    if (!*s) { *p = s; return NULL; }
    char *r = s; bool q = false;
    for (; *s && (q || (*s != ' ' && *s != '\t')); s++) if (*s == '"') q = !q;
    if (*s) *s++ = 0;
    *p = s;
    size_t n = strlen(r); if (n > 1 && r[0] == '"' && r[n - 1] == '"') { r[n - 1] = 0; r++; }
    return r;
}

// ---- cây lệnh ----
enum { N_CMD, N_SEQ, N_AND, N_OR, N_PIPE, N_IF, N_FOR };
typedef struct Redir { struct Redir *next; int fd, dup; bool append, input; char *file; } Redir; // dup >= 0: trỏ theo fd đó
typedef struct Node { int type; struct Node *a, *b; char *text, *set, var; Redir *redir; } Node; // text: lệnh, điều kiện if, hoặc tùy chọn for
typedef struct { const char *p; int depth; bool bad; } Parse;
static Node *node(int type, Node *a, Node *b) { Node *n = calloc(1, sizeof *n); if (!n) die("hết bộ nhớ"); n->type = type; n->a = a; n->b = b; return n; }
static void node_free(Node *n) { if (!n) return; node_free(n->a); node_free(n->b); for (Redir *r = n->redir, *k; r; r = k) { k = r->next; free(r->file); free(r); } free(n->text); free(n->set); free(n); }
static void blanks(Parse *q, bool lines) { while (*q->p == ' ' || *q->p == '\t' || *q->p == ',' || *q->p == ';' || (lines && *q->p == '\n')) q->p++; }
static Node *parse_seq(Parse *q, bool lines);
static bool take_word(Parse *q, const char *w) { size_t n = strlen(w); if (strncasecmp(q->p, w, n) || isalnum((u8)q->p[n]) || q->p[n] == '_') return false; q->p += n; return true; }
static bool parse_redir(Parse *q, Node *n) { // đứng ngay ở >, <, hoặc chữ số đứng trước chúng
    const char *p = q->p; int fd = -1; if (isdigit((u8)*p) && (p[1] == '>' || p[1] == '<')) fd = *p++ - '0';
    if (*p != '>' && *p != '<') return false;
    Redir *r = calloc(1, sizeof *r), **e = &n->redir; if (!r) die("hết bộ nhớ");
    r->input = *p == '<'; r->fd = fd >= 0 ? fd : !r->input; r->dup = -1; p++;
    if (*p == '>') { r->append = true; p++; }
    if (*p == '&' && isdigit((u8)p[1])) { r->dup = p[1] - '0'; p += 2; }
    else { while (*p == ' ' || *p == '\t') p++; Str t = { 0 }; bool quote = false; add(&t, "", 0); for (; *p && (quote || !strchr(" \t\n&|<>()", *p)); p++) { if (*p == '"') { quote = !quote; continue; } if (*p == '^' && !quote && p[1]) p++; add(&t, p, 1); } r->file = t.s; if (!t.n) q->bad = true; }
    while (*e) e = &(*e)->next;
    *e = r; q->p = p; return true;
}
static char *parse_token(Parse *q) { // toán hạng của if
    Str t = { 0 }; bool quote = false; add(&t, "", 0); blanks(q, false);
    for (; *q->p && (quote || (!strchr(" \t\n", *q->p) && strncmp(q->p, "==", 2))); q->p++) { if (*q->p == '"') quote = !quote; if (*q->p == '^' && !quote && q->p[1]) q->p++; add(&t, q->p, 1); }
    return t.s;
}
static Node *parse_if(Parse *q) { // text: các phần của điều kiện nối bằng byte 1
    Node *n = node(N_IF, NULL, NULL); Str t = { 0 }; add(&t, "", 0); bool no = false, ci = false;
    for (;;) { blanks(q, false); if (take_word(q, "not")) no = !no; else if (!strncasecmp(q->p, "/i", 2)) { ci = true; q->p += 2; } else break; }
    add(&t, no ? "!" : "=", 1); add(&t, ci ? "i" : "c", 1);
    if (take_word(q, "exist") || take_word(q, "defined") || take_word(q, "errorlevel")) { char k = (char)(q->p[-1] | 32); char *v = parse_token(q); add(&t, k == 't' ? "x" : k == 'd' ? "d" : "e", 1); add(&t, v, strlen(v)); free(v); }
    else {
        char *x = parse_token(q), *y, op[4] = "equ"; blanks(q, false);
        if (!strncmp(q->p, "==", 2)) q->p += 2; else { char *o = parse_token(q); snprintf(op, sizeof op, "%s", o); if (strlen(o) != 3) q->bad = true; free(o); }
        y = parse_token(q); add(&t, "=", 1); add(&t, op, 3); add(&t, x, strlen(x)); add(&t, "\1", 1); add(&t, y, strlen(y)); free(x); free(y);
    }
    n->text = t.s; blanks(q, false);
    bool block = *q->p == '('; n->a = parse_seq(q, false);
    if (block) { const char *was = q->p; blanks(q, false); if (take_word(q, "else")) { blanks(q, false); n->b = parse_seq(q, false); } else q->p = was; }
    return n;
}
static Node *parse_for(Parse *q) { // set: danh sách trong ngoặc
    Node *n = node(N_FOR, NULL, NULL); Str t = { 0 }, s = { 0 }; add(&t, "", 0); add(&s, "", 0); blanks(q, false);
    while (*q->p && *q->p != '%' && *q->p != '\n') { bool quote = false; for (; *q->p && (quote || !strchr(" \t\n", *q->p)); q->p++) { if (*q->p == '"') quote = !quote; add(&t, q->p, 1); } add(&t, " ", 1); blanks(q, false); }
    if (*q->p == '%') { n->var = q->p[1]; q->p += n->var ? 2 : 1; } else q->bad = true;
    blanks(q, false); if (!take_word(q, "in")) q->bad = true;
    blanks(q, false); if (*q->p != '(') q->bad = true; else q->p++;
    int depth = 1; bool quote = false;
    for (; *q->p; q->p++) { if (*q->p == '"' || *q->p == '\'') quote = !quote; if (!quote && *q->p == '(') depth++; if (!quote && *q->p == ')' && !--depth) break; add(&s, *q->p == '\n' ? " " : q->p, 1); }
    if (*q->p) q->p++; else q->bad = true;
    blanks(q, false); if (!take_word(q, "do")) q->bad = true;
    n->text = t.s; n->set = s.s; blanks(q, false); n->a = parse_seq(q, false); return n;
}
static Node *parse_cmd(Parse *q) {
    blanks(q, false); while (*q->p == '@') { q->p++; blanks(q, false); }
    if (*q->p == '(') {
        q->p++; q->depth++; Node *n = node(N_SEQ, parse_seq(q, true), NULL); q->depth--; blanks(q, true);
        if (*q->p == ')') q->p++; else q->bad = true;
        for (;;) { const char *was = q->p; blanks(q, false); if (!parse_redir(q, n)) { q->p = was; break; } }
        return n;
    }
    if (take_word(q, "if")) return parse_if(q);
    if (!strncasecmp(q->p, "for ", 4) || !strncasecmp(q->p, "for\t", 4)) { q->p += 3; return parse_for(q); }
    Node *n = node(N_CMD, NULL, NULL); Str t = { 0 }; add(&t, "", 0); bool quote = false;
    if (take_word(q, "rem")) { q->p = strchrnul(q->p, '\n'); n->text = t.s; return n; }
    for (; *q->p && *q->p != '\n'; ) {
        char ch = *q->p;
        if (ch == '"') quote = !quote;
        if (!quote) {
            if (ch == '^' && q->p[1]) { q->p++; if (*q->p == '\n') q->p++; if (*q->p) add(&t, q->p++, 1); continue; }
            if (ch == '&' || ch == '|' || (ch == ')' && q->depth)) break;
            if (ch == '>' || ch == '<' || (isdigit((u8)ch) && (q->p[1] == '>' || q->p[1] == '<') && (!t.n || t.s[t.n - 1] == ' '))) { if (parse_redir(q, n)) continue; }
        }
        add(&t, q->p++, 1);
    }
    n->text = t.s; return n;
}
static Node *parse_pipe(Parse *q) { Node *a = parse_cmd(q); while (*q->p == '|' && q->p[1] != '|') { q->p++; a = node(N_PIPE, a, parse_cmd(q)); } return a; }
static Node *parse_and(Parse *q) { Node *a = parse_pipe(q); while (blanks(q, false), !strncmp(q->p, "&&", 2)) { q->p += 2; a = node(N_AND, a, parse_pipe(q)); } return a; }
static Node *parse_or(Parse *q) { Node *a = parse_and(q); while (blanks(q, false), !strncmp(q->p, "||", 2)) { q->p += 2; a = node(N_OR, a, parse_and(q)); } return a; }
static Node *parse_seq(Parse *q, bool lines) { // lines: trong ngoặc, xuống dòng cũng là hết một lệnh
    Node *a = NULL;
    for (;;) {
        blanks(q, lines); if (!*q->p || (*q->p == ')' && q->depth) || q->bad) break;
        Node *b = parse_or(q); a = a ? node(N_SEQ, a, b) : b;
        blanks(q, false); if (*q->p == '&') q->p++; else if (!lines || *q->p != '\n') break;
    }
    return a;
}

// ---- chạy ----
static u32 run_node(Node *n, Batch *b);
static u32 run_text(const char *s, Batch *b) { // s đã thay %biến%
    Parse q = { .p = s }; Node *n; u32 r = cmd_level;
    while (*q.p && !cmd_quit && !cmd_jump) {
        n = parse_seq(&q, false); if (*q.p == '\n') q.p++; else if (*q.p && !q.bad) q.bad = true;
        if (q.bad) { say_err("The syntax of the command is incorrect.\r\n"); node_free(n); if (b) b->at = b->n; return cmd_level = 255; }
        r = run_node(n, b); node_free(n);
    }
    return r;
}
static int paren_open(const char *s) { // số ngoặc còn mở sau dòng này, để biết còn phải đọc tiếp
    int d = 0; bool q = false; const char *t = s; while (*t == ' ' || *t == '\t' || *t == '@') t++;
    if (!strncasecmp(t, "rem ", 4) || t[0] == ':' || (!strncasecmp(t, "echo", 4) && !strchr(s, '&'))) return 0;
    for (; *s; s++) { if (*s == '"') q = !q; else if (q) continue; else if (*s == '^' && s[1]) s++; else if (*s == '(') d++; else if (*s == ')' && d) d--; }
    return d;
}
static void batch_go(Batch *b) { // chạy từ dòng b->at tới hết
    while (b->at < b->n && !cmd_quit) {
        const char *l = b->line[b->at++]; while (*l == ' ' || *l == '\t') l++;
        if (*l == ':' || !*l) continue;
        bool quiet = *l == '@'; Str t = { 0 }; add(&t, l + quiet, strlen(l + quiet));
        while (b->at < b->n && (paren_open(t.s) > 0 || (t.n && t.s[t.n - 1] == '^' && (t.n < 2 || t.s[t.n - 2] != '^')))) { if (t.s[t.n - 1] == '^') t.s[--t.n] = 0; else add(&t, "\n", 1); add(&t, b->line[b->at], strlen(b->line[b->at])); b->at++; }
        char *e = expand_line(t.s, b), dir[4096]; free(t.s);
        if (cmd_echo && !quiet) { cwd_get(dir, sizeof dir); say("\r\n%s>%s\r\n", dir, e); }
        run_text(e, b); cmd_jump = false; free(e);
    }
}
static void env_restore(Batch *b) {
    if (!b->saved) return;
    env_replace(b->env_was, b->env_n); for (int i = 0; i < b->env_n; i++) free(b->env_was[i]);
    b->saved = false; cmd_delay = b->delay_was;
}
static bool goto_label(Batch *b, const char *a) {
    if (*a == ':') a++;
    size_t n = strcspn(a, " \t:+"); cmd_jump = true;
    if (n == 3 && !strncasecmp(a, "eof", 3)) { b->at = b->n; return true; }
    for (int i = 0; i < b->n; i++) { const char *l = b->line[i]; while (*l == ' ' || *l == '\t') l++; if (*l != ':') continue; l++; while (*l == ' ') l++; if (strcspn(l, " \t:+") == n && !strncasecmp(l, a, n)) { b->at = i + 1; return true; } }
    say_err("The system cannot find the batch label specified - %.*s\r\n", (int)n, a); b->at = b->n; return false;
}
static int split_args(char *p, char **out, int max) { // tham số giữ nguyên dấu nháy
    int n = 0;
    while (n < max) {
        while (*p == ' ' || *p == '\t' || *p == ',' || *p == ';' || *p == '=') p++;
        if (!*p) break;
        out[n++] = p; bool q = false;
        while (*p && (q || !strchr(" \t,;=", *p))) if (*p++ == '"') q = !q;
        if (*p) *p++ = 0;
    }
    return n;
}
static u32 run_batch(const char *line) { // chạy tệp .bat đứng đầu dòng lệnh
    char *copy = strdup(line), host[PATH_MAX], name[PATH_MAX], full[PATH_MAX]; Batch *b = calloc(1, sizeof *b); if (!b || !copy) die("hết bộ nhớ");
    b->argc = split_args(copy, b->arg, 64); snprintf(name, sizeof name, "%s", b->argc ? b->arg[0] : ""); unquote(name);
    if (!b->argc || (!is_file(name, host, sizeof host) && !search_exe(name, host, sizeof host))) { say_err("'%s' is not recognized as an internal or external command,\r\noperable program or batch file.\r\n", name); free(copy); free(b); return 1; }
    path_win(host, full, sizeof full); if (tail_of(name) == name) b->arg[0] = full;
    FILE *f = fopen(host, "r"); char *l = NULL; size_t cap = 0; ssize_t k; bool first = true;
    while (f && (k = getline(&l, &cap, f)) >= 0) { l[strcspn(l, "\r\n")] = 0; char **m = realloc(b->line, ((size_t)b->n + 1) * sizeof *m); if (!m) break; b->line = m; b->line[b->n++] = strdup(first && !strncmp(l, "\xef\xbb\xbf", 3) ? l + 3 : l); first = false; }
    if (f) fclose(f);
    free(l); batch_go(b); env_restore(b); cmd_jump = false;
    for (int i = 0; i < b->n; i++) free(b->line[i]);
    free(b->line); free(copy); free(b);
    return cmd_level;
}
static u32 run_program(char *s, bool wait, const char *cwd, int show) {
    u32 code = 0; char name[1024], host[PATH_MAX], *t = strdup(s), *p = t, *w = word(&p); snprintf(name, sizeof(name), "%s", w ? w : ""); free(t);
    bool found = search_exe(name, host, sizeof(host)); // cho phép tên không đuôi trỏ vào .bat, .cmd
    for (int k = 0; !found && k < 2; k++) { char n[1100]; snprintf(n, sizeof(n), "%s%s", name, k ? ".cmd" : ".bat"); found = search_exe(n, host, sizeof(host)); if (found && wait) { char l[8192]; const char *rest = strstr(s, name); rest = rest ? rest + strlen(name) : ""; if (*rest == '"') rest++; snprintf(l, sizeof(l), "\"%s\" %s", n, rest); return run_batch(l); } }
    if (found && is_script(host) && wait) return run_batch(s);
    u32 e = proc_run(NULL, s, cwd, show, wait, &code, NULL);
    if (e == E_NOFILE) { say_err("'%s' is not recognized as an internal or external command,\r\noperable program or batch file.\r\n", name); return 9009; }
    if (e) { say_err("%s: error %u\r\n", name, e); return 1; }
    return code;
}
static u32 report_fs(u32 e) { if (e) say_err(e == E_NOFILE || e == E_NOPATH ? "The system cannot find the file specified.\r\n" : e == E_EXISTS ? "A subdirectory or file already exists.\r\n" : "Access is denied.\r\n"); return e != 0; }
// Các đường dẫn Windows khớp mẫu có * hoặc ?. Trả số mục; mẫu không có ký tự đại diện thì trả đúng nó
static int glob_paths(const char *pat, char ***out, bool dirs, bool files) {
    const char *leaf = tail_of(pat); char **v = NULL, h[PATH_MAX], d[PATH_MAX]; int n = 0;
    if (!strpbrk(leaf, "*?")) { v = malloc(sizeof *v); v[n++] = strdup(pat); *out = v; return n; }
    snprintf(d, sizeof d, "%.*s", (int)(leaf - pat), pat); DIR *dir = path_host(*d ? d : ".", h, sizeof h) ? opendir(h) : NULL;
    if (!strcmp(leaf, "*.*")) leaf = "*";
    for (struct dirent *e; dir && (e = readdir(dir));) {
        struct stat s; if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..") || !name_like(leaf, e->d_name) || fstatat(dirfd(dir), e->d_name, &s, 0) || !(S_ISDIR(s.st_mode) ? dirs : files)) continue;
        char **m = realloc(v, ((size_t)n + 1) * sizeof *v); if (!m) break; v = m; if (asprintf(&v[n], "%s%s", d, e->d_name) < 0) break;
        for (int i = n++; i && strcasecmp(v[i - 1], v[i]) > 0; i--) { char *t = v[i]; v[i] = v[i - 1]; v[i - 1] = t; }
    }
    if (dir) closedir(dir);
    *out = v; return n;
}
static void glob_free(char **v, int n) { while (n) free(v[--n]); free(v); }

// set /a: số nguyên 32 bit, ưu tiên như C
static const char *ca; static bool ca_bad;
static i32 calc(int level);
static i32 calc_div(i32 a, i32 b) { return b == -1 ? (i32)(0u - (u32)a) : a / b; } // INT_MIN / -1 làm x86 bẫy lỗi
static i32 calc_mod(i32 a, i32 b) { return b == -1 ? 0 : a % b; }
static void calc_space(void) { while (*ca == ' ' || *ca == '\t') ca++; }
static i32 calc_atom(void) {
    calc_space();
    if (*ca == '(') { ca++; i32 v = calc(0); calc_space(); if (*ca == ')') ca++; else ca_bad = true; return v; }
    if (*ca == '-') { ca++; return (i32)(0u - (u32)calc_atom()); }
    if (*ca == '+') { ca++; return calc_atom(); }
    if (*ca == '~') { ca++; return ~calc_atom(); }
    if (*ca == '!') { ca++; return !calc_atom(); }
    if (isdigit((u8)*ca)) { char *e; i32 v = (i32)strtoul(ca, &e, 0); ca = e; return v; }
    char name[128]; size_t n = 0; while (*ca && !strchr(" \t()+-*/%&|^<>=,!~\"", *ca) && n < sizeof name - 1) name[n++] = *ca++;
    name[n] = 0; if (!n) { ca_bad = true; if (*ca) ca++; return 0; }
    const char *was = ca; calc_space(); // tên = biểu thức, tên += biểu thức
    static const char *const as[] = { "=", "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^=", "<<=", ">>=" }; char *old = env_dup(name); i32 v = old ? (i32)strtol(old, NULL, 0) : 0; free(old);
    for (int i = 0; i < 11; i++) if (!strncmp(ca, as[i], strlen(as[i])) && (i || ca[1] != '=')) {
        ca += strlen(as[i]); i32 r = calc(0); char t[16];
        if ((i == 4 || i == 5) && !r) { ca_bad = true; r = 1; }
        v = i == 0 ? r : i == 1 ? (i32)((u32)v + (u32)r) : i == 2 ? (i32)((u32)v - (u32)r) : i == 3 ? (i32)((u32)v * (u32)r) : i == 4 ? calc_div(v, r) : i == 5 ? calc_mod(v, r) : i == 6 ? v & r : i == 7 ? v | r : i == 8 ? v ^ r : i == 9 ? (i32)((u32)v << (r & 31)) : v >> (r & 31);
        snprintf(t, sizeof t, "%d", v); env_set(name, t); return v;
    }
    ca = was; return v;
}
static i32 calc(int level) { // 0 |, 1 ^, 2 &, 3 << >>, 4 + -, 5 * / %
    if (level == 6) return calc_atom();
    i32 v = calc(level + 1);
    for (;;) {
        calc_space(); char o = *ca;
        if (!o || !strchr((const char *const[]){ "|", "^", "&", "<>", "+-", "*/%" }[level], o)) return v;
        if (level == 3) { if (ca[1] != o) { ca_bad = true; return v; } ca++; }
        ca++; i32 r = calc(level + 1); if ((o == '/' || o == '%') && !r) { say_err("Divide by zero error.\r\n"); ca_bad = true; return 0; }
        v = o == '|' ? v | r : o == '^' ? v ^ r : o == '&' ? v & r : o == '<' ? (i32)((u32)v << (r & 31)) : o == '>' ? v >> (r & 31) : o == '+' ? (i32)((u32)v + (u32)r) : o == '-' ? (i32)((u32)v - (u32)r) : o == '*' ? (i32)((u32)v * (u32)r) : o == '/' ? calc_div(v, r) : calc_mod(v, r);
    }
}
static u32 cmd_set(char *a, Batch *b) {
    if (!strncasecmp(a, "/a", 2)) {
        char *t = strdup(a + 2), *w = t; for (char *r = t; *r; r++) if (*r != '"') *w++ = *r;
        *w = 0; ca = t; ca_bad = false; i32 v = 0; do { v = calc(0); calc_space(); } while (*ca == ',' && ca++);
        if (*ca) ca_bad = true;
        free(t); if (ca_bad) { say_err("Missing operand.\r\n"); return 1073750988; }
        if (!b) say("%d", v);
        return 0;
    }
    if (!strncasecmp(a, "/p", 2)) {
        a += 2; while (*a == ' ') a++;
        if (*a == '"') { a++; char *q = strrchr(a, '"'); if (q) *q = 0; }
        char *e = strchr(a, '='), t[1024]; size_t n = 0; if (!e) return 1;
        *e = 0; say("%s", e + 1); while (n < sizeof t - 1 && read(0, t + n, 1) == 1 && t[n] != '\n') n++;
        while (n && t[n - 1] == '\r') n--;
        t[n] = 0; if (n) env_set(a, t);
        return n == 0;
    }
    if (*a == '"') { a++; char *q = strrchr(a, '"'); if (q) *q = 0; }
    char *e = strchr(a, '='); if (e) { *e = 0; env_set(a, e[1] ? e + 1 : NULL); return 0; }
    int n; char **v = env_copy(&n); u32 r = *a != 0;
    for (int i = 0; i < n; i++) if (v[i][0] != '=' && !strncasecmp(v[i], a, strlen(a))) { say("%s\r\n", v[i]); r = 0; }
    env_free(v, n); if (r) say_err("Environment variable %s not defined\r\n", a);
    return r;
}
// find và findstr: tìm chữ trong tệp hoặc đầu vào chuẩn
static u32 cmd_find(char *a, bool str) {
    bool ci = false, inv = false, count = false, number = false, whole = false, begin = false, literal = !str; char *pat[32]; int np = 0; bool have = false; char *file[64]; int nf = 0;
    for (char *w; ;) {
        while (*a == ' ') a++;
        if (*a == '/' && (a[1] | 32) == 'c' && a[2] == ':') { a += 3; char *q = a; w = word(&q); a = q; if (w && np < 32) { pat[np++] = w; have = literal = true; } continue; }
        bool quoted = *a == '"'; if (!(w = word(&a))) break;
        if (*w == '/' && !quoted) { for (char *p = w + 1; *p; p++) switch (*p | 32) { case 'i': ci = true; break; case 'v': inv = true; break; case 'c': count = true; break; case 'n': number = true; break; case 'x': whole = true; break; case 'b': begin = true; break; case 'l': literal = true; break; case 'r': break; } }
        else if (!have) { have = true; if (!str) pat[np++] = w; else for (char *p = strtok(w, " "); p && np < 32; p = strtok(NULL, " ")) pat[np++] = p; }
        else if (nf < 64) file[nf++] = w;
    }
    u32 hits = 0; char *l = NULL; size_t cap = 0;
    for (int i = 0; i < (nf ? nf : 1); i++) {
        char h[PATH_MAX]; FILE *f = nf ? path_host(file[i], h, sizeof h) ? fopen(h, "r") : NULL : fdopen(dup(0), "r"); u32 line = 0, here = 0; if (!f) { say_err("File not found - %s\r\n", nf ? file[i] : ""); continue; }
        if (nf && !str) say("\r\n---------- %s\r\n", file[i]);
        while (getline(&l, &cap, f) >= 0) {
            l[strcspn(l, "\r\n")] = 0; line++; bool ok = false;
            for (int k = 0; k < np && !ok; k++) { char *p = literal || !strpbrk(pat[k], ".*[^$") ? (ci ? strcasestr(l, pat[k]) : strstr(l, pat[k])) : NULL; ok = p && (!whole || strlen(l) == strlen(pat[k])) && (!begin || p == l); if (!ok && !literal) { char g[1024]; snprintf(g, sizeof g, "%s%s%s", *pat[k] == '^' ? "" : "*", pat[k] + (*pat[k] == '^'), "*"); size_t w = 0; for (char *z = g; *z; z++) { if (*z == '.' && z[1] == '*') continue; g[w++] = *z == '.' ? '?' : *z; } g[w] = 0; ok = !fnmatch(g, l, ci ? FNM_CASEFOLD : 0); } }
            if (ok == inv) continue;
            here++; if (!count) { if (number) say(str ? "%u:" : "[%u]", line); say("%s\r\n", l); }
        }
        if (count) say("%u\r\n", here);
        hits += here; fclose(f);
    }
    free(l); return !hits;
}
static u32 cmd_tasklist(char *a) { // chỉ lọc theo tên EXE và PID
    char want[256] = ""; bool head = true; for (char *w; (w = word(&a));) { if (!strcasecmp(w, "/nh")) head = false; if (!strncasecmp(w, "imagename eq ", 13)) snprintf(want, sizeof want, "%s", w + 13); }
    WinProc *p = malloc(128 * sizeof *p); int n = p ? proc_list(p, 128) : 0; u32 hits = 0;
    for (int i = 0; i < n; i++) { const char *t = tail_of(p[i].path); if (*want && strcasecmp(t, want)) continue; if (!hits++ && head) say("\r\nImage Name                     PID Session Name        Session#    Mem Usage\r\n========================= ======== ================ =========== ============\r\n"); say("%-25.25s %8u Console                    1     10,000 K\r\n", t, p[i].pid); }
    free(p); if (!hits) say("INFO: No tasks are running which match the specified criteria.\r\n");
    return 0;
}
static u32 cmd_taskkill(char *a) {
    char name[256] = ""; u32 pid = 0, hits = 0; for (char *w; (w = word(&a));) { if (!strcasecmp(w, "/im") && (w = word(&a))) snprintf(name, sizeof name, "%s", w); else if (w && !strcasecmp(w, "/pid") && (w = word(&a))) pid = (u32)atoi(w); if (!w) break; }
    WinProc *p = malloc(128 * sizeof *p); int n = p ? proc_list(p, 128) : 0;
    for (int i = 0; i < n; i++) {
        if (p[i].pid == (u32)getpid() || (pid ? p[i].pid != pid : !*name || !name_like(name, tail_of(p[i].path)))) continue;
        int fd = rec_open(p[i].pid); Rec *r = fd >= 0 && rec_alive(fd) ? rec_map(fd) : NULL; if (r) { rec_finish(r, 1); kill((pid_t)p[i].pid, SIGKILL); munmap(r, REC_SIZE); hits++; say("SUCCESS: The process \"%s\" with PID %u has been terminated.\r\n", tail_of(p[i].path), p[i].pid); } if (fd >= 0) close(fd);
    }
    free(p); if (!hits) say_err("ERROR: The process \"%s\" not found.\r\n", *name ? name : "");
    return hits ? 0 : 128;
}
static bool if_true(const char *s) {
    char *t = expand_late(s + 3); const bool no = s[0] == '!', ci = s[1] == 'i'; const char k_ = s[2]; bool ok = false; char *v = t; // ba chữ đầu là cờ, không được thay như !biến!
    if (k_ == 'x') { unquote(v); size_t n = strlen(v); if (n > 4 && !strcasecmp(v + n - 4, "\\nul")) v[n - 4] = 0; char **g; int k = glob_paths(v, &g, true, true); char h[PATH_MAX]; struct stat st; ok = k && path_host_read(g[0], h, sizeof h) && !stat(h, &st); glob_free(g, k); }
    else if (k_ == 'd') { char *e = cmd_var(v); ok = e != NULL; free(e); }
    else if (k_ == 'e') ok = (i32)cmd_level >= atoi(v);
    else {
        char op[4]; snprintf(op, sizeof op, "%.3s", v); char *x = v + 3, *y = strchr(x, 1), *xe, *ye; if (!y) { free(t); return false; }
        *y++ = 0; long p = strtol(x, &xe, 0), q = strtol(y, &ye, 0); int d = *x && *y && !*xe && !*ye ? (p > q) - (p < q) : ci ? strcasecmp(x, y) : strcmp(x, y);
        ok = !strcasecmp(op, "equ") ? !(ci ? strcasecmp(x, y) : strcmp(x, y)) || (!d && *x) : !strcasecmp(op, "neq") ? d != 0 : !strcasecmp(op, "lss") ? d < 0 : !strcasecmp(op, "leq") ? d <= 0 : !strcasecmp(op, "gtr") ? d > 0 : d >= 0;
    }
    free(t); return ok != no;
}
static u32 for_each(Node *n, Batch *b, const char *value) { if (for_n == 32) return 1; for_var[for_n].name = n->var; for_var[for_n++].value = value; u32 r = run_node(n->a, b); for_n--; return r; }
static void for_line(Node *n, Batch *b, char *l, const char *opts) { // /F: tách một dòng theo tokens= và delims=
    char delims[64] = " \t", eol = ';'; bool want[33] = { [1] = true }, rest = false; const char *p; int last = 1;
    if ((p = strcasestr(opts, "delims="))) { size_t k = 0; for (p += 7; *p && *p != '"' && k < 63 && !(*p == ' ' && (strcasestr(p, "tokens=") == p + 1 || strcasestr(p, "eol=") == p + 1 || strcasestr(p, "usebackq") == p + 1)); p++) delims[k++] = *p; delims[k] = 0; }
    if ((p = strcasestr(opts, "eol="))) eol = p[4];
    if ((p = strcasestr(opts, "tokens="))) { want[1] = false; for (p += 7, last = 0; isdigit((u8)*p) || *p == ',' || *p == '-' || *p == '*';) { if (*p == '*') { rest = true; p++; continue; } if (!isdigit((u8)*p)) { p++; continue; } char *e; int x = (int)strtol(p, &e, 10), y = x; if (*e == '-') y = (int)strtol(e + 1, &e, 10); for (int i = x; i <= y && i < 33; i++) if (i > 0) { want[i] = true; if (i > last) last = i; } p = e; } }
    if (*l == eol && eol) return;
    int base = for_n, k = 0; char var = n->var; char *s = l;
    for (int i = 1; ; i++) {
        s += strspn(s, delims); if (i > last) { if (rest && for_n < 32) { for_var[for_n].name = var; for_var[for_n++].value = s; } break; }
        size_t len = strcspn(s, delims); char *e = s + len; bool end = !*e; if (want[i] && for_n < 32) { if (!len && !k) { for_n = base; return; } for_var[for_n].name = var++; for_var[for_n++].value = s; k++; }
        if (end) { s = e; if (i <= last) for (int j = i + 1; j <= last && for_n < 32; j++) if (want[j]) { for_var[for_n].name = var++; for_var[for_n++].value = ""; } if (rest && for_n < 32) { for_var[for_n].name = var; for_var[for_n++].value = ""; } break; }
        *e = 0; s = e + 1;
    }
    run_node(n->a, b); for_n = base;
}
static u32 run_for(Node *n, Batch *b) {
    char *set = expand_late(n->set), *p = set; const char *o = n->text; u32 r = cmd_level;
    if (!strncasecmp(o, "/l", 2)) { i32 v[3] = { 0 }; char *x[3]; int k = split_args(p, x, 3); for (int i = 0; i < k; i++) v[i] = (i32)strtol(x[i], NULL, 0); for (i32 i = v[0]; (v[1] >= 0 ? i <= v[2] : i >= v[2]) && !cmd_quit && !cmd_jump; i += v[1]) { char t[16]; snprintf(t, sizeof t, "%d", i); r = for_each(n, b, t); } }
    else if (!strncasecmp(o, "/f", 2)) {
        while (*p == ' ') p++;
        size_t len = strlen(p); while (len && p[len - 1] == ' ') p[--len] = 0;
        bool back = strcasestr(o, "usebackq"); char q = *p; FILE *f = NULL; char *l = NULL; size_t cap = 0;
        if (len > 1 && p[len - 1] == q && (back ? q == '\'' : q == '"')) { p[len - 1] = 0; l = strdup(p + 1); for_line(n, b, l, o); free(l); free(set); return cmd_level; } // chính chuỗi đó
        if (len > 1 && p[len - 1] == q && (back ? q == '`' : q == '\'')) { // đầu ra của một lệnh
            p[len - 1] = 0; int fd = (int)syscall(SYS_memfd_create, "cmd-for", 1u), was = fcntl(1, F_DUPFD_CLOEXEC, 10); dup2(fd, 1); run_text(p + 1, b); dup2(was, 1); close(was); lseek(fd, 0, SEEK_SET); f = fdopen(fd, "r");
        } else { char h[PATH_MAX]; unquote(p); if (path_host(p, h, sizeof h)) f = fopen(h, "r"); if (!f) say_err("The system cannot find the file %s.\r\n", p); }
        int skip = 0; const char *sk = strcasestr(o, "skip="); if (sk) skip = atoi(sk + 5);
        while (f && !cmd_quit && !cmd_jump && getline(&l, &cap, f) >= 0) { l[strcspn(l, "\r\n")] = 0; if (skip-- > 0 || !*l) continue; char *t = strdup(l); for_line(n, b, t, o); free(t); }
        free(l); if (f) fclose(f);
        r = cmd_level;
    } else {
        bool dirs = !strncasecmp(o, "/d", 2); for (char *w; !cmd_quit && !cmd_jump && (w = (p += strspn(p, " \t,;="), *p ? p : NULL));) {
            bool q = false; while (*p && (q || !strchr(" \t,;=", *p))) if (*p++ == '"') q = !q;
            if (*p) *p++ = 0;
            char **g; char *plain = strdup(w); if (strpbrk(w, "*?")) unquote(plain);
            int k = glob_paths(plain, &g, dirs, !dirs); for (int i = 0; i < k && !cmd_quit && !cmd_jump; i++) r = for_each(n, b, g[i]);
            glob_free(g, k); free(plain);
        }
    }
    free(set); return r;
}
static u32 run_simple(char *s, Batch *b) {
    while (*s == ' ' || *s == '\t' || *s == '@') s++;
    for (size_t n = strlen(s); n && (s[n - 1] == '\t' || (s[n - 1] == ' ' && strncasecmp(s, "echo", 4) && strncasecmp(s, "set", 3)));) s[--n] = 0;
    if (!*s) return cmd_level;
    size_t k = strcspn(s, " \t/.:=\\\"(,;+"); char *rest = s + k, name[32]; snprintf(name, sizeof(name), "%.*s", (int)(k < 31 ? k : 31), s);
    #define IS(n) (!strcasecmp(name, n))
    if (*rest == '\\' || (*rest == ':' && !IS("echo")) || (*rest == '.' && !IS("echo") && !IS("cd"))) { // "a.exe", "C:\x"
        if (k == 1 && !strcmp(rest, ":")) return report_fs(cwd_set(s)); // đổi ổ đĩa
        if (strncasecmp(rest, ".exe", 4) || (rest[4] && rest[4] != ' ')) return run_program(s, true, NULL, 1);
        if (search_exe(name, (char[PATH_MAX]){ 0 }, PATH_MAX)) return run_program(s, true, NULL, 1);
        rest += 4;                                               // find.exe, tasklist.exe...
    }
    char *a = rest; while (*a == ' ' || *a == '\t') a++;
    if (IS("echo")) { if (!strcasecmp(a, "off")) cmd_echo = false; else if (!strcasecmp(a, "on")) cmd_echo = true; else if (!*a && (!*rest || *rest == ' ')) say("ECHO is %s.\r\n", cmd_echo ? "on" : "off"); else say("%s\r\n", rest + 1); cmd_same = true; return 0; } // thành công nhưng không đụng %errorlevel%
    if (IS("rem") || IS("title") || IS("cls") || IS("color") || IS("chcp") || IS("verify") || IS("break") || IS("pause") || IS("prompt") || IS("mode")) return 0;
    if (IS("setlocal")) {
        if (b && !b->saved) { int n; char **v = env_copy(&n); b->env_n = n < 4096 ? n : 4096; memcpy(b->env_was, v, (size_t)b->env_n * sizeof *v); free(v); b->saved = true; b->delay_was = cmd_delay; }
        if (strcasestr(a, "enabledelayedexpansion")) cmd_delay = true;
        if (strcasestr(a, "disabledelayedexpansion")) cmd_delay = false;
        return 0;
    }
    if (IS("endlocal")) { if (b) env_restore(b); return cmd_level; }
    if (IS("exit")) { bool local = !strncasecmp(a, "/b", 2); if (local) a += 2; if (local && b) { b->at = b->n; cmd_jump = true; } else cmd_quit = true; while (*a == ' ') a++; return *a ? (u32)strtoll(a, NULL, 0) : cmd_level; }
    if (IS("ver")) { say("\r\nMicrosoft Windows [Version 10.0." WIN_STR(WIN_BUILD) "." WIN_STR(WIN_UBR) "]\r\n"); return 0; }
    if (IS("set")) return cmd_set(a, b);
    if (IS("shift")) { if (b && b->argc > 1) { memmove(b->arg + 1, b->arg + 2, (size_t)(b->argc - 2) * sizeof *b->arg); b->argc--; } return 0; }
    static char *stack[32]; static int depth;
    if (IS("pushd")) { char t[4096]; cwd_get(t, sizeof t); char *w = word(&a); u32 e = w ? cwd_set(w) : 0; if (!e && depth < 32) stack[depth++] = strdup(t); return report_fs(e); }
    if (IS("popd")) { if (!depth) return 1; u32 e = cwd_set(stack[--depth]); free(stack[depth]); return e != 0; }
    if (IS("cd") || IS("chdir")) { if (!strncasecmp(a, "/d", 2)) { a += 2; while (*a == ' ') a++; } if (*a == '"') { a++; char *q = strchr(a, '"'); if (q) *q = 0; } if (!*a) { char t[4096]; cwd_get(t, sizeof(t)); say("%s\r\n", t); return 0; } u32 e = cwd_set(a); if (e) say_err("The system cannot find the path specified.\r\n"); return e != 0; }
    if (IS("goto")) return b ? goto_label(b, a) ? cmd_level : 1 : 1;
    if (IS("call")) {
        if (*a == ':') {
            if (!b) { say_err("Invalid attempt to call batch label outside of batch script.\r\n"); return 1; }
            Batch *n = calloc(1, sizeof *n); char *copy = strdup(a); if (!n || !copy) die("hết bộ nhớ");
            n->line = b->line; n->n = b->n; n->up = b; n->argc = split_args(copy, n->arg, 64); if (b->argc) { copy[0] = ':'; }
            bool ok = goto_label(n, a); cmd_jump = false; if (n->argc && b->argc) n->arg[0] = b->arg[0]; // %0 vẫn là tệp đang chạy
            if (ok) { batch_go(n); env_restore(n); } else cmd_level = 1;
            cmd_jump = false; free(copy); free(n); return cmd_level;
        }
        char *e = expand_line(a, NULL); u32 r = run_text(e, b); free(e); return r;
    }
    if (IS("start")) {
        bool wait = false; char cwd[1024] = ""; int show = 1;
        if (*a == '"') { char *q = strchr(a + 1, '"'); if (q) { a = q + 1; while (*a == ' ') a++; } } // tiêu đề cửa sổ
        while (*a == '/') { char *n = a + strcspn(a, " "); if (!strncasecmp(a, "/w", 2)) wait = true; if (!strncasecmp(a, "/min", 4)) show = 7; if (!strncasecmp(a, "/d", 2)) { char *p = a[2] == ' ' ? n : a + 2, *w = word(&p); if (w) snprintf(cwd, sizeof(cwd), "%s", w); n = p; } a = n; while (*a == ' ') a++; }
        return *a ? run_program(a, wait, cwd[0] ? cwd : NULL, show) : 0;
    }
    if (IS("md") || IS("mkdir")) { char *w = word(&a); return w ? report_fs(fs_mkdir(w)) : 1; }
    if (IS("rd") || IS("rmdir")) { bool all = false; char *w; while ((w = word(&a)) && *w == '/') all |= !strcasecmp(w, "/s"); return w ? report_fs(fs_delete(w, true, all)) : 1; }
    if (IS("del") || IS("erase")) { for (char *w; (w = word(&a));) if (*w != '/') { char **g; int n = glob_paths(w, &g, false, true); u32 r = !n; for (int i = 0; i < n; i++) r |= fs_delete(g[i], false, false); glob_free(g, n); if (r) say_err("Could Not Find %s\r\n", w); } return 0; }
    if (IS("copy") || IS("move") || IS("ren") || IS("rename")) {
        char *w, *v[2] = { 0 }, **g; int n = 0; while ((w = word(&a))) if (*w != '/' && n < 2) v[n++] = w;
        if (!n) return report_fs(E_NOFILE);
        const bool ren = IS("ren") || IS("rename"); int m = glob_paths(v[0], &g, !IS("copy"), true); u32 e = m ? 0 : E_NOFILE;
        for (int i = 0; i < m && !e; i++) e = IS("copy") ? fs_copy(g[i], n > 1 ? v[1] : ".") : fs_move(g[i], n > 1 ? v[1] : ".", ren);
        glob_free(g, m); if (!e && !ren) say("        %d file(s) %s.\r\n", m, IS("copy") ? "copied" : "moved");
        return report_fs(e);
    }
    if (IS("type")) { char *w = word(&a), h[PATH_MAX], t[4096]; int fd = w && path_host(w, h, sizeof(h)) ? open(h, O_RDONLY | O_CLOEXEC) : -1; ssize_t n; if (fd < 0) return report_fs(E_NOFILE); while ((n = read(fd, t, sizeof(t))) > 0) if (write(1, t, (size_t)n) < 0) break; close(fd); return 0; }
    if (IS("dir")) { bool bare_names = false, dirs = true, files = true; char *w, *pat = NULL; while ((w = word(&a))) if (*w == '/') { if (!strcasecmp(w, "/b")) bare_names = true; if (!strcasecmp(w, "/ad")) files = false; if (!strcasecmp(w, "/a-d")) dirs = false; } else pat = w; char p[PATH_MAX], h[PATH_MAX], **g; struct stat st; snprintf(p, sizeof p, "%s", pat ? pat : "."); if (path_host(p, h, sizeof h) && !stat(h, &st) && S_ISDIR(st.st_mode)) strncat(p, "\\*", sizeof p - strlen(p) - 1); int n = glob_paths(p, &g, dirs, files); if (!n) say_err("File Not Found\r\n"); for (int i = 0; i < n; i++) { bool d = path_host(g[i], h, sizeof h) && !stat(h, &st) && S_ISDIR(st.st_mode); if (bare_names) say("%s\r\n", tail_of(g[i])); else say("%s %14lld %s\r\n", d ? "<DIR>" : "     ", d ? 0ll : (long long)st.st_size, tail_of(g[i])); } glob_free(g, n); return !n; }
    char host[PATH_MAX]; if (search_exe(name, host, sizeof host)) return run_program(s, true, NULL, 1); // chương trình thật cùng tên được ưu tiên
    if (IS("find") || IS("findstr")) return cmd_find(a, IS("findstr"));
    if (IS("where")) { u32 r = 1; for (char *w; (w = word(&a));) { if (*w == '/') continue; if (is_cmd(w)) { say("C:\\Windows\\System32\\cmd.exe\r\n"); r = 0; } else if (search_exe(w, host, sizeof host)) { char t[PATH_MAX]; path_win(host, t, sizeof t); say("%s\r\n", t); r = 0; } } if (r) say_err("INFO: Could not find files for the given pattern(s).\r\n"); return r; }
    if (IS("tasklist")) return cmd_tasklist(a);
    if (IS("taskkill")) return cmd_taskkill(a);
    if (IS("timeout")) {
        struct stat st; int secs = 1; bool forced = false; for (char *w; (w = word(&a));) if (isdigit((u8)*w)) secs = atoi(w); else if (!strcasecmp(w, "/nobreak")) forced = true;
        (void)forced; if (!fstat(0, &st) && !S_ISCHR(st.st_mode)) { say_err("ERROR: Input redirection is not supported, exiting the process immediately.\r\n"); return 1; }
        nap(secs * 1000000000ll); return 0;
    }
    if (IS("ping")) { int n = 4; for (char *w; (w = word(&a));) if (!strcasecmp(w, "-n") && (w = word(&a))) n = atoi(w); nap((n > 1 ? n - 1 : 0) * 1000000000ll); return 0; } // hay dùng làm đồng hồ chờ
    return run_program(s, true, NULL, 1);
}
static bool redirect(Redir *r, int save[10]) {
    for (; r; r = r->next) {
        if (r->fd > 9) continue;
        int fd; char h[PATH_MAX];
        if (r->dup >= 0) fd = fcntl(r->dup, F_DUPFD_CLOEXEC, 10);
        else { char *f = expand_late(r->file); if (!strcasecmp(f, "nul")) strcpy(h, "/dev/null"); else if (!path_host(f, h, sizeof h)) h[0] = 0; free(f); fd = !strncmp(h, "/proc/self/fd/", 14) ? fcntl(atoi(h + 14), F_DUPFD_CLOEXEC, 10) /* CON: không cắt cụt tệp mà người dùng chuyển hướng vào */ : *h ? open(h, r->input ? O_RDONLY | O_CLOEXEC : O_WRONLY | O_CREAT | O_CLOEXEC | (r->append ? O_APPEND : O_TRUNC), 0666) : -1; }
        if (fd < 0) return false;
        if (save[r->fd] < 0) save[r->fd] = fcntl(r->fd, F_DUPFD_CLOEXEC, 10);
        dup2(fd, r->fd); close(fd);
    }
    return true;
}
static u32 run_node(Node *n, Batch *b) {
    if (!n || cmd_quit || cmd_jump) return cmd_level;
    int save[10]; for (int i = 0; i < 10; i++) save[i] = -1;
    u32 r = cmd_level;
    if (n->redir && !redirect(n->redir, save)) { say_err("The system cannot find the path specified.\r\n"); r = cmd_level = 1; }
    else switch (n->type) {
    case N_CMD: { char *t = expand_late(n->text); cmd_same = false; r = run_simple(t, b); free(t); if (!cmd_same) cmd_level = r; break; }
    case N_SEQ: r = run_node(n->a, b); if (n->b) r = run_node(n->b, b); break;
    case N_AND: r = run_node(n->a, b); if (!r) r = run_node(n->b, b); break;
    case N_OR: r = run_node(n->a, b); if (r) r = run_node(n->b, b); break;
    case N_PIPE: { // vế trái chạy xong rồi vế phải mới đọc: đủ cho find, findstr, more
        int fd = (int)syscall(SYS_memfd_create, "cmd-pipe", 1u), out = fcntl(1, F_DUPFD_CLOEXEC, 10), in = fcntl(0, F_DUPFD_CLOEXEC, 10);
        dup2(fd, 1); run_node(n->a, b); dup2(out, 1); close(out);
        lseek(fd, 0, SEEK_SET); dup2(fd, 0); close(fd); r = run_node(n->b, b); if (in >= 0) { dup2(in, 0); close(in); } else close(0);
        break;
    }
    case N_IF: r = if_true(n->text) ? run_node(n->a, b) : run_node(n->b, b); break;
    case N_FOR: r = run_for(n, b); break;
    }
    for (int i = 0; i < 10; i++) if (save[i] >= 0) { dup2(save[i], i); close(save[i]); } else if (n->redir) for (Redir *k = n->redir; k; k = k->next) if (k->fd == i && i > 2) close(i);
    return r;
}
// args: phần sau "cmd.exe" trong dòng lệnh. Trả về mã thoát
u32 cmd_main(const char *args) {
    char line[8192]; const char *p = args; bool strict = false;
    for (;;) {
        while (*p == ' ') p++;
        if (*p != '/') break;
        char k = (char)(p[1] | 32); p += 2; if (k == 's') strict = true;
        if (k == 'v' && !strncasecmp(p, ":on", 3)) cmd_delay = true;
        if (k == 'c' || k == 'k' || k == 'r') {
            while (*p == ' ') p++;
            snprintf(line, sizeof(line), "%s", p); size_t n = strlen(line);
            int quotes = 0; for (size_t i = 0; i < n; i++) quotes += line[i] == '"';
            char *last = strrchr(line, '"');
            if (line[0] == '"' && (strict || quotes > 2 || strpbrk(line, "&<>()@^|") || !last || last[1])) { if (quotes > 2 || strict || (last && !last[1])) { if (last > line) memmove(last, last + 1, strlen(last)); memmove(line, line + 1, strlen(line)); } } // luật bỏ dấu nháy ngoài của cmd /?
            char *e = expand_line(line, NULL); u32 r = run_text(e, NULL); free(e);
            return r == 9009 ? 1 : r;                            // không tìm thấy lệnh: %errorlevel% là 9009 nhưng cmd /c trả 1
        }
        while (*p && *p != ' ' && *p != '/') p++;
    }
    while (!cmd_quit && fgets(line, sizeof(line), stdin)) { line[strcspn(line, "\r\n")] = 0; char *e = expand_line(line, NULL); run_text(e, NULL); free(e); }
    return cmd_level;
}
#undef IS
