// Giải tên C++ của Visual C++ ("?foo@@YAHH@Z" -> "int __cdecl foo(int)"), viết theo cách UnDecorateSymbolName trình bày.
// Bộ báo sập, bộ ghi nhật ký và thư viện phản chiếu của game gọi nó; __unDName của CRT cũng dùng chung.
#define _GNU_SOURCE
#include "nt.h"
#include "nt_ten.h"
#include <stdarg.h>

typedef struct { char *s; size_t n, cap; } Str;
typedef struct {
    const char *p;
    u32 flags; bool bad;
    int depth;
    char *names[10]; int name_n;              // tên và kiểu đã gặp: chữ số 0..9 trỏ lại
    char *types[10]; int type_n;
    char *pool[512]; int pool_n;              // mọi chuỗi tạm, giải phóng một lần
} Dem;

static void add(Str *t, const char *s) {
    size_t n = strlen(s);
    if (t->n + n + 1 > t->cap) { size_t cap = (t->n + n + 1) * 2; char *more = realloc(t->s, cap); if (!more) return; t->s = more; t->cap = cap; }
    memcpy(t->s + t->n, s, n + 1); t->n += n;
}
static char *keep(Dem *d, char *s) { // nhận quyền giữ chuỗi
    if (s && d->pool_n < 512) { d->pool[d->pool_n++] = s; return s; }
    free(s); d->bad = true; return "";
}
__attribute__((format(printf, 2, 3))) static char *fmt(Dem *d, const char *f, ...) {
    va_list v; char *s = NULL;
    va_start(v, f); if (vasprintf(&s, f, v) < 0) s = NULL; va_end(v);
    return keep(d, s);
}
static char *fail(Dem *d) { d->bad = true; return ""; }
static bool eat(Dem *d, char c) { if (*d->p != c) return false; d->p++; return true; }
static const char *ms(const Dem *d, const char *word) { return d->flags & UND_NO_MS ? "" : word; } // __ptr64, __cdecl...

static char *type(Dem *d, const char *inner);
static char *function(Dem *d, const char *name, const char *before, const char *tail, bool plain);
static char *qualified(Dem *d, char *first);
static char *symbol(Dem *d);

static i64 number(Dem *d) { // [?] rồi chữ số 0..9 (là 1..10) hoặc các chữ A..P kết thúc bằng @
    bool neg = eat(d, '?'); i64 v = 0;
    if (*d->p >= '0' && *d->p <= '9') v = *d->p++ - '0' + 1;
    else { while (*d->p >= 'A' && *d->p <= 'P') v = v * 16 + (*d->p++ - 'A'); if (!eat(d, '@')) d->bad = true; }
    return neg ? -v : v;
}
static void remember(Dem *d, char *s) {
    if (d->name_n >= 10) return;
    for (int i = 0; i < d->name_n; i++) if (!strcmp(d->names[i], s)) return;
    d->names[d->name_n++] = s;
}
static char *plain_name(Dem *d) { // chữ tới dấu @
    const char *e = strchr(d->p, '@');
    if (!e || e == d->p) return fail(d);
    char *s = fmt(d, "%.*s", (int)(e - d->p), d->p);
    d->p = e + 1;
    remember(d, s);
    return s;
}
static char *arguments(Dem *d) { // danh sách kiểu tham số, tới '@' hoặc 'Z'
    Str t = { 0 };
    if (eat(d, 'X')) return "void";
    while (!d->bad && *d->p && *d->p != '@' && *d->p != 'Z') {
        char *one;
        if (*d->p >= '0' && *d->p <= '9') { int k = *d->p++ - '0'; one = k < d->type_n ? d->types[k] : fail(d); }
        else { const char *from = d->p; one = type(d, ""); if (d->p - from > 1 && d->type_n < 10) d->types[d->type_n++] = one; }
        if (t.n) add(&t, ",");
        add(&t, one);
    }
    if (eat(d, 'Z')) add(&t, t.n ? ",..." : "..."); else if (!eat(d, '@')) d->bad = true;
    return keep(d, t.s ? t.s : strdup(""));
}
static char *template_name(Dem *d) { // sau "?$": tên@ rồi các đối số tới @
    char *names[10], *types[10]; int nn = d->name_n, tn = d->type_n; // bên trong có bảng trỏ lại riêng
    memcpy(names, d->names, sizeof names); memcpy(types, d->types, sizeof types);
    d->name_n = d->type_n = 0;
    char *name = *d->p == '?' ? (d->p++, symbol(d)) : plain_name(d);
    Str t = { 0 };
    add(&t, name); add(&t, "<");
    bool first = true;
    while (!d->bad && *d->p && *d->p != '@') {
        char *one = NULL;
        if (!strncmp(d->p, "$$V", 3) || !strncmp(d->p, "$$Z", 3)) { d->p += 3; continue; } // gói rỗng
        if (!strncmp(d->p, "$$$V", 4)) { d->p += 4; continue; }
        if (d->p[0] == '$' && d->p[1] == '0') { d->p += 2; one = fmt(d, "%lld", (long long)number(d)); }
        else if (d->p[0] == '$' && (d->p[1] == '1' || d->p[1] == 'E')) { bool ref = d->p[1] == 'E'; d->p += 2; one = eat(d, '@') ? "0" : eat(d, '?') ? fmt(d, "%s%s", ref ? "" : "&", symbol(d)) : fail(d); }
        else if (d->p[0] == '$' && d->p[1] == 'D') { d->p += 2; one = fmt(d, "`template-parameter%lld'", (long long)number(d)); }
        else if (*d->p >= '0' && *d->p <= '9') { int k = *d->p++ - '0'; one = k < d->type_n ? d->types[k] : fail(d); }
        else { const char *from = d->p; one = type(d, ""); if (d->p - from > 1 && d->type_n < 10) d->types[d->type_n++] = one; }
        if (!first) add(&t, ",");
        add(&t, one); first = false;
    }
    if (!eat(d, '@')) d->bad = true;
    if (t.n && t.s[t.n - 1] == '>') add(&t, " ");
    add(&t, ">");
    memcpy(d->names, names, sizeof names); memcpy(d->types, types, sizeof types);
    d->name_n = nn; d->type_n = tn;
    return keep(d, t.s ? t.s : strdup(""));
}
static char *scope(Dem *d) { // một mảnh tên bao ngoài
    if (*d->p >= '0' && *d->p <= '9') { int k = *d->p++ - '0'; return k < d->name_n ? d->names[k] : fail(d); }
    if (*d->p != '?') return plain_name(d);
    d->p++;
    if (eat(d, '$')) { char *s = template_name(d); remember(d, s); return s; }
    if (eat(d, 'A')) { const char *e = strchr(d->p, '@'); if (!e) return fail(d); d->p = e + 1; char *s = "`anonymous namespace'"; remember(d, s); return s; }
    if (*d->p == '?') { d->p++; Dem in = *d; in.pool_n = 0; char *s = symbol(&in); d->p = in.p; d->bad |= in.bad; s = fmt(d, "`%s'", s); for (int i = 0; i < in.pool_n; i++) free(in.pool[i]); eat(d, '@'); return s; }
    return fmt(d, "`%lld'", (long long)number(d)); // khối trong thân hàm
}
static char *qualified(Dem *d, char *first) { // first đã có hoặc NULL; ghép các mảnh bao ngoài, ngoài cùng đứng trước
    char *all = first ? first : scope(d);
    while (!d->bad && *d->p && *d->p != '@') all = fmt(d, "%s::%s", scope(d), all);
    if (!eat(d, '@')) d->bad = true;
    return all;
}
static const char *const cv_text[4] = { "", "const", "volatile", "const volatile" };
static char *join(Dem *d, const char *a, const char *b) { return !*a ? fmt(d, "%s", b) : !*b ? fmt(d, "%s", a) : fmt(d, "%s %s", a, b); }

// Con trỏ và tham chiếu. mark: "*", "&", "&&"; own: const, volatile của chính con trỏ
static char *pointer(Dem *d, const char *mark, const char *own, const char *inner) {
    bool wide = false, unaligned = false, restricted = false;
    for (;; d->p++) { if (*d->p == 'E') wide = true; else if (*d->p == 'F') unaligned = true; else if (*d->p == 'I') restricted = true; else break; }
    char *self = fmt(d, "%s", mark);
    if (wide && *ms(d, "x")) self = fmt(d, "%s __ptr64", self);
    if (restricted && *ms(d, "x")) self = fmt(d, "%s __restrict", self);
    if (*own) self = fmt(d, "%s %s", self, own);
    if (*inner) self = *inner == '*' || *inner == '&' || *inner == '(' ? fmt(d, "%s %s", self, inner) : join(d, self, inner);
    char k = *d->p;
    if (!k) return fail(d);
    d->p++;
    if (k >= '6' && k <= '9') { // con trỏ hàm
        char *owner = NULL; const char *this_cv = "";
        if (k >= '8') {
            owner = qualified(d, NULL);
            bool p64 = false; while (*d->p == 'E' || *d->p == 'F' || *d->p == 'I') p64 |= *d->p++ == 'E';
            if (*d->p < 'A' || *d->p > 'D') return fail(d);
            this_cv = cv_text[*d->p++ - 'A'];
            if (p64 && *ms(d, "x")) this_cv = join(d, this_cv, "__ptr64");
        }
        return function(d, owner ? fmt(d, "%s::%s", owner, self) : self, "(", this_cv, true);
    }
    const char *cv = ""; char *owner = NULL;
    if (k >= 'A' && k <= 'D') cv = cv_text[k - 'A'];
    else if (k >= 'Q' && k <= 'T') { cv = cv_text[k - 'Q']; owner = qualified(d, NULL); } // con trỏ tới biến thành viên
    else return fail(d);
    if (owner) self = fmt(d, "%s::%s", owner, self);
    if (*d->p == 'Y') { char *in = fmt(d, "(%s)", self); char *t = type(d, in); return *cv ? fmt(d, "%s %s", cv, t) : t; }
    if (unaligned && *ms(d, "x")) self = fmt(d, "__unaligned %s", self);
    char *mid = join(d, cv, self);
    return type(d, mid);
}
static char *with(Dem *d, const char *base, const char *inner) { return join(d, base, inner); }
static char *type(Dem *d, const char *inner) { // inner: phần đứng sau tên kiểu (dấu sao, tên biến)
    static const char *const basic[26] = { ['C' - 'A'] = "signed char", ['D' - 'A'] = "char", ['E' - 'A'] = "unsigned char", ['F' - 'A'] = "short", ['G' - 'A'] = "unsigned short", ['H' - 'A'] = "int", ['I' - 'A'] = "unsigned int", ['J' - 'A'] = "long", ['K' - 'A'] = "unsigned long", ['M' - 'A'] = "float", ['N' - 'A'] = "double", ['O' - 'A'] = "long double", ['X' - 'A'] = "void", ['Z' - 'A'] = "..." };
    static const char *const more[26] = { ['D' - 'A'] = "__int8", ['E' - 'A'] = "unsigned __int8", ['F' - 'A'] = "__int16", ['G' - 'A'] = "unsigned __int16", ['H' - 'A'] = "__int32", ['I' - 'A'] = "unsigned __int32", ['J' - 'A'] = "__int64", ['K' - 'A'] = "unsigned __int64", ['L' - 'A'] = "__int128", ['M' - 'A'] = "unsigned __int128", ['N' - 'A'] = "bool", ['P' - 'A'] = "auto", ['Q' - 'A'] = "char8_t", ['S' - 'A'] = "char16_t", ['T' - 'A'] = "decltype(auto)", ['U' - 'A'] = "char32_t", ['W' - 'A'] = "wchar_t" };
    if (++d->depth > 200) { d->depth--; return fail(d); }
    char *r = NULL; char k = *d->p ? *d->p++ : 0;
    switch (k) {
    case 'P': r = pointer(d, "*", "", inner); break;
    case 'Q': r = pointer(d, "*", "const", inner); break;
    case 'R': r = pointer(d, "*", "volatile", inner); break;
    case 'S': r = pointer(d, "*", "const volatile", inner); break;
    case 'A': r = pointer(d, "&", "", inner); break;
    case 'B': r = pointer(d, "&", "volatile", inner); break;
    case 'T': r = with(d, fmt(d, "%s%s", d->flags & UND_NO_ECSU ? "" : "union ", qualified(d, NULL)), inner); break;
    case 'U': r = with(d, fmt(d, "%s%s", d->flags & UND_NO_ECSU ? "" : "struct ", qualified(d, NULL)), inner); break;
    case 'V': r = with(d, fmt(d, "%s%s", d->flags & UND_NO_ECSU ? "" : "class ", qualified(d, NULL)), inner); break;
    case 'W': {
        static const char *const under[8] = { "char ", "unsigned char ", "short ", "unsigned short ", "", "unsigned int ", "long ", "unsigned long " };
        int z = *d->p ? *d->p++ - '0' : -1;
        if (z < 0 || z > 7) { r = fail(d); break; }
        r = with(d, fmt(d, "%s%s%s", d->flags & UND_NO_ECSU ? "" : "enum ", under[z], qualified(d, NULL)), inner);
        break;
    }
    case 'Y': {
        i64 dims = number(d); Str t = { 0 };
        for (i64 i = 0; i < dims && !d->bad && i < 32; i++) { char b[32]; snprintf(b, sizeof b, "[%lld]", (long long)number(d)); add(&t, b); }
        char *b = keep(d, t.s ? t.s : strdup(""));
        r = type(d, fmt(d, "%s%s", inner, b));
        break;
    }
    case '?': { // kiểu trả về hoặc biến có const, volatile
        char q = *d->p ? *d->p++ : 0;
        if (q < 'A' || q > 'D') { r = fail(d); break; }
        r = type(d, join(d, cv_text[q - 'A'], inner));
        break;
    }
    case '_': { char z = *d->p ? *d->p++ : 0; const char *b = z >= 'A' && z <= 'Z' ? more[z - 'A'] : NULL; r = b ? with(d, b, inner) : fail(d); break; }
    case '$':
        if (!eat(d, '$')) { r = fail(d); break; }
        switch (*d->p ? *d->p++ : 0) {
        case 'Q': r = pointer(d, "&&", "", inner); break;
        case 'R': r = pointer(d, "&&", "volatile", inner); break;
        case 'T': r = with(d, "std::nullptr_t", inner); break;
        case 'B': r = type(d, inner); break;
        case 'A': if (*d->p == '6' || *d->p == '8') { d->p++; r = function(d, inner, "", "", true); } else r = fail(d); break;
        case 'C': { char q = *d->p ? *d->p++ : 0; if (q < 'A' || q > 'D') { r = fail(d); break; } r = type(d, join(d, cv_text[q - 'A'], inner)); break; }
        default: r = fail(d);
        }
        break;
    default: r = k >= 'A' && k <= 'Z' && basic[k - 'A'] ? with(d, basic[k - 'A'], inner) : fail(d);
    }
    d->depth--;
    return r;
}
static const char *convention(Dem *d) {
    static const char *const t[] = { "__cdecl", "__pascal", "__thiscall", "__stdcall", "__fastcall", "", "__clrcall", "__eabi", "__vectorcall" };
    char k = *d->p ? *d->p++ : 0;
    if (k < 'A' || k > 'R') { d->bad = true; return ""; }
    return ms(d, t[(k - 'A') / 2]);
}
// Phần sau của một hàm: quy ước gọi, kiểu trả về, tham số. plain: hàm nằm trong một kiểu (con trỏ hàm), before là "(" khi phải bọc
static char *function(Dem *d, const char *name, const char *before, const char *tail, bool plain) {
    const char *conv = convention(d);
    if (d->flags & UND_NO_CONVENTION && !plain) conv = "";
    char *head = *before ? fmt(d, "(%s%s)", conv, name) : join(d, conv, name);
    if (eat(d, '@')) { // hàm dựng, hàm hủy: không có kiểu trả về
        char *args = arguments(d);
        if (!eat(d, 'Z') && !(d->p[0] == '_' && d->p[1] == 'E')) d->bad = true;
        return d->flags & UND_NO_ARGS && !plain ? head : fmt(d, "%s(%s)%s", head, args, tail);
    }
    // Kiểu trả về được viết trước trong mã nhưng bọc quanh phần còn lại, nên phải đọc rồi mới ghép
    const char *from = d->p;
    char *ret = type(d, "");
    const char *after = d->p; int tn = d->type_n, nn = d->name_n;
    char *args = arguments(d);
    if (eat(d, 'Z')) {} else if (d->p[0] == '_' && d->p[1] == 'E') d->p += 2; else d->bad = true;
    char *body = d->flags & UND_NO_ARGS && !plain ? head : fmt(d, "%s(%s)%s", head, args, tail);
    if (d->flags & UND_NO_RETURNS && !plain) return body;
    if (strstr(ret, "(") && (from[0] == 'P' || from[0] == 'A' || from[0] == 'Q')) { // trả về con trỏ hàm: thân nằm bên trong
        const char *end = d->p; d->p = from; d->type_n = tn; d->name_n = nn;
        char *r = type(d, body);
        if (d->p != after) d->bad = true;
        d->p = end;
        return r;
    }
    return fmt(d, "%s %s", ret, body);
}

static const char *const ops[36] = { // sau '?': 0..9, A..Z
    NULL, NULL, "operator new", "operator delete", "operator=", "operator>>", "operator<<", "operator!", "operator==", "operator!=",
    "operator[]", NULL, "operator->", "operator*", "operator++", "operator--", "operator-", "operator+", "operator&", "operator->*", "operator/", "operator%", "operator<", "operator<=", "operator>", "operator>=", "operator,", "operator()", "operator~", "operator^", "operator|", "operator&&", "operator||", "operator*=", "operator+=", "operator-=" };
static const char *const ops2[36] = { // sau "?_"
    "operator/=", "operator%=", "operator>>=", "operator<<=", "operator&=", "operator|=", "operator^=", "`vftable'", "`vbtable'", "`vcall'",
    "`typeof'", "`local static guard'", NULL, "`vbase destructor'", "`vector deleting destructor'", "`default constructor closure'", "`scalar deleting destructor'", "`vector constructor iterator'", "`vector destructor iterator'", "`vector vbase constructor iterator'", "`virtual displacement map'", "`eh vector constructor iterator'", "`eh vector destructor iterator'", "`eh vector vbase constructor iterator'", "`copy constructor closure'",
    NULL, NULL, NULL, "`local vftable'", "`local vftable constructor closure'", "operator new[]", "operator delete[]", NULL, "`placement delete closure'", "`placement delete[] closure'", NULL };
static int code36(char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'Z' ? c - 'A' + 10 : -1; }

enum { OP_NONE, OP_CTOR, OP_DTOR, OP_CAST };
static char *symbol(Dem *d) { // sau dấu '?' đầu tiên: trọn một tên có mã hóa
    char *name = NULL; int op = OP_NONE; bool rtti = false;
    if (++d->depth > 60) { d->depth--; return fail(d); }
    if (*d->p == '?' && d->p[1] == '$') { d->p += 2; name = template_name(d); }
    else if (eat(d, '?')) {
        char k = *d->p ? *d->p++ : 0;
        if (k == '0') op = OP_CTOR; else if (k == '1') op = OP_DTOR; else if (k == 'B') op = OP_CAST;
        else if (k == '_') {
            k = *d->p ? *d->p++ : 0;
            if (k == 'R') {
                char w = *d->p ? *d->p++ : 0; rtti = true;
                if (w == '0') { char *t = type(d, ""); name = fmt(d, "%s `RTTI Type Descriptor'", t); d->depth--; return name; }
                if (w == '1') { long long a = number(d), b = number(d), c = number(d), e = number(d); name = fmt(d, "`RTTI Base Class Descriptor at (%lld,%lld,%lld,%lld)'", a, b, c, e); }
                else name = w == '2' ? "`RTTI Base Class Array'" : w == '3' ? "`RTTI Class Hierarchy Descriptor'" : w == '4' ? "`RTTI Complete Object Locator'" : fail(d);
            } else if (k == 'C') { d->depth--; d->p += strlen(d->p); return "`string'"; }
            else if (k == '_') { k = *d->p ? *d->p++ : 0; name = k == 'L' ? "operator co_await" : k == 'M' ? "operator<=>" : k == 'K' ? fmt(d, "operator \"\" %s", plain_name(d)) : k == 'E' ? "`dynamic initializer'" : k == 'F' ? "`dynamic atexit destructor'" : fail(d); }
            else { int z = code36(k); name = z >= 0 && ops2[z] ? (char *)ops2[z] : fail(d); }
        } else { int z = code36(k); name = z >= 0 && ops[z] ? (char *)ops[z] : fail(d); }
    }
    char *full;
    if (op == OP_CTOR || op == OP_DTOR) {
        const char *from = d->p; int nn = d->name_n;
        char *owner = scope(d); // tên lớp trong cùng, không kèm phạm vi
        d->p = from; d->name_n = nn;
        full = qualified(d, fmt(d, "%s%s", op == OP_DTOR ? "~" : "", owner));
        // mảnh đầu vừa đọc lại là chính lớp: qualified đã ghép "Lớp::Lớp"
    } else if (op == OP_CAST) full = qualified(d, fmt(d, "%s", "operator"));
    else full = qualified(d, name);
    if (d->bad || d->flags & UND_NAME_ONLY) { d->depth--; return full; }
    char *r = full; char k = *d->p ? *d->p++ : 0;
    bool access = !(d->flags & UND_NO_ACCESS), member = !(d->flags & UND_NO_MEMBER);
    static const char *const who[3] = { "private: ", "protected: ", "public: " };
    if (!k) {}
    else if (k >= '0' && k <= '4') { // biến
        const char *before = k <= '2' ? who[k - '0'] : "";
        char *t = type(d, "");
        while (*d->p == 'E' || *d->p == 'F' || *d->p == 'I') d->p++;
        int q = *d->p >= 'A' && *d->p <= 'D' ? *d->p++ - 'A' : 0;
        if (strchr(t, '*') || strchr(t, '&')) { if (q && !strstr(t, cv_text[q])) t = join(d, t, cv_text[q]); } else if (q) t = join(d, t, cv_text[q]);
        r = d->flags & UND_NO_RETURNS ? full : fmt(d, "%s%s%s %s", access ? before : "", member && k <= '2' ? "static " : "", t, full);
    } else if (k == '6' || k == '7') { // bảng hàm ảo
        int q = *d->p >= 'A' && *d->p <= 'D' ? *d->p++ - 'A' : 0;
        Str t = { 0 };
        while (!d->bad && *d->p && *d->p != '@') { add(&t, t.n ? "s `" : "`"); add(&t, qualified(d, NULL)); add(&t, "'"); }
        eat(d, '@');
        r = fmt(d, "%s%s%s%s%s%s", cv_text[q], q ? " " : "", full, t.n ? "{for " : "", t.n ? t.s : "", t.n ? "}" : "");
        free(t.s);
    } else if (k == '8' || k == '9') { (void)rtti; }
    else if (k == '$' || (k >= 'A' && k <= 'Z')) {
        const char *before = "", *kind = ""; const char *this_cv = ""; bool has_this = false; char *adjust = NULL;
        if (k == '$') { // `vtordisp'
            char z = *d->p ? *d->p++ : 0;
            if (z < '0' || z > '5') { d->depth--; return fail(d); }
            before = who[(z - '0') / 2]; kind = "virtual "; has_this = true;
            long long a = number(d), b = number(d);
            adjust = fmt(d, "`vtordisp{%lld,%lld}' ", a, b);
        } else if (k < 'Y') {
            int z = k - 'A', sort = z % 8 / 2;
            before = who[z / 8]; kind = sort == 1 ? "static " : sort >= 2 ? "virtual " : ""; has_this = sort != 1;
            if (sort == 3) adjust = fmt(d, "`adjustor{%lld}' ", (long long)number(d));
        }
        if (has_this) {
            bool p64 = false; const char *ref = "";
            for (;; d->p++) { if (*d->p == 'E') p64 = true; else if (*d->p == 'G') ref = "&"; else if (*d->p == 'H') ref = "&&"; else if (*d->p != 'F' && *d->p != 'I') break; }
            if (*d->p < 'A' || *d->p > 'D') { d->depth--; return fail(d); }
            this_cv = cv_text[*d->p++ - 'A'];
            if (p64 && *ms(d, "x")) this_cv = *this_cv ? join(d, this_cv, "__ptr64") : " __ptr64";
            this_cv = fmt(d, "%s%s", this_cv, ref);
            if (d->flags & UND_NO_THIS) this_cv = "";
        }
        if (op == OP_CAST) { // toán tử ép kiểu: tên chính là kiểu trả về
            const char *from = d->p; convention(d); char *t = type(d, ""); d->p = from;
            full = fmt(d, "%s %s", full, t);
            u32 fl = d->flags; d->flags |= UND_NO_RETURNS; r = function(d, full, "", this_cv, false); d->flags = fl;
        } else r = function(d, adjust ? fmt(d, "%s%s", full, adjust) : full, "", this_cv, false);
        r = fmt(d, "%s%s%s%s", adjust ? "[thunk]:" : "", access ? before : "", member ? kind : "", r);
    } else r = fail(d);
    d->depth--;
    return r;
}
// Trả về chuỗi malloc, NULL nếu không giải được (người gọi in lại tên gốc)
char *undecorate_name(const char *text, u32 flags) {
    Dem d = { .p = text, .flags = flags };
    char *r = NULL, *out = NULL;
    if (*text == '.') { // tên RTTI ".?AVBaz@@"
        d.p += *text == '.';
        if (d.p[0] == '?' && d.p[1] == 'A') { d.p += 2; r = type(&d, ""); }
        else r = type(&d, "");
    } else if (*text == '?' && text[1] == '@') return strdup("CV: ?? :DC");
    else if (*text == '?') { d.p++; r = symbol(&d); }
    if (r && !d.bad) out = strdup(r);
    for (int i = 0; i < d.pool_n; i++) free(d.pool[i]);
    return out;
}
