// Giải tên kiểu của Visual C++ (chuỗi trong RTTI, dạng ".?AV..."), in như type_info::name(). Viết theo quy tắc mã hóa tên công khai của Microsoft C++.
#pragma once
#include <stdio.h>
#include <string.h>

enum { UN_MAX = 4096 };
typedef struct { const char *p; bool bad; int depth, n_name, n_arg; char *name[10], *arg[10]; char *pool; size_t used, cap; } Un;

static char *un_keep(Un *u, const char *a, const char *b, const char *c) { // nối vào vùng nhớ chung, sống tới khi giải xong
    size_t x = strlen(a), y = b ? strlen(b) : 0, z = c ? strlen(c) : 0;
    if (x + y + z >= UN_MAX || u->used + x + y + z + 1 > u->cap) { u->bad = true; return u->pool; }
    char *s = u->pool + u->used;
    memcpy(s, a, x); if (y) memcpy(s + x, b, y); if (z) memcpy(s + x + y, c, z);
    s[x + y + z] = 0; u->used += x + y + z + 1;
    return s;
}
static char *un_type(Un *u, const char *inner);
static char *un_symbol(Un *u);
static bool un_number(Un *u, char *out, size_t cap) { // 0..9 là 1..10, còn lại là hệ 16 bằng chữ A..P, kết bằng @
    bool neg = *u->p == '?'; unsigned long long v = 0;
    if (neg) u->p++;
    if (*u->p >= '0' && *u->p <= '9') v = (unsigned long long)(*u->p++ - '0') + 1;
    else { while (*u->p >= 'A' && *u->p <= 'P') v = v << 4 | (unsigned)(*u->p++ - 'A'); if (*u->p++ != '@') { u->p--; u->bad = true; return false; } }
    snprintf(out, cap, "%s%llu", neg ? "-" : "", v);
    return true;
}
static char *un_args(Un *u, bool is_template) { // danh sách kiểu, kết bằng @ (hoặc Z cho ...)
    char *s = un_keep(u, "", NULL, NULL); bool first = true;
    if (!is_template && *u->p == 'X') { u->p++; return un_keep(u, "void", NULL, NULL); }
    while (!u->bad) {
        char *one = NULL;
        if (*u->p == '@') { u->p++; break; }
        if (!*u->p) { u->bad = true; break; }
        if (!is_template && *u->p == 'Z') { u->p++; one = "..."; s = un_keep(u, s, first ? "" : ",", one); break; }
        if (*u->p >= '0' && *u->p <= '9') { int k = *u->p++ - '0'; if (k >= u->n_arg) { u->bad = true; break; } one = u->arg[k]; }
        else if (is_template && u->p[0] == '$' && u->p[1] != '$') {
            char t[40]; u->p += 2;
            switch (u->p[-1]) {
            case '0': if (!un_number(u, t, sizeof t)) return s; one = un_keep(u, t, NULL, NULL); break;
            case '1': if (*u->p++ != '?') { u->bad = true; return s; } one = un_keep(u, "&", un_symbol(u), NULL); break;
            case 'S': continue;                                      // gói rỗng
            case 'M': un_type(u, ""); if (*u->p == '0') { u->p++; if (!un_number(u, t, sizeof t)) return s; one = un_keep(u, t, NULL, NULL); break; } // fall through
            default: u->bad = true; return s;
            }
        }
        else if (is_template && !strncmp(u->p, "$$V", 3)) { u->p += 3; continue; }
        else if (is_template && !strncmp(u->p, "$$Z", 3)) { u->p += 3; continue; }
        else { const char *at = u->p; one = un_type(u, ""); if (u->p - at > 1 && u->n_arg < 10) u->arg[u->n_arg++] = one; }
        if (u->bad) break;
        s = un_keep(u, s, first ? "" : ",", one); first = false;
    }
    return s;
}
static char *un_piece(Un *u) { // một mẩu của tên có ::
    if (*u->p >= '0' && *u->p <= '9') { int k = *u->p++ - '0'; if (k >= u->n_name) { u->bad = true; return u->pool; } return u->name[k]; }
    if (u->p[0] == '?' && u->p[1] == '$') {
        Un in = *u; in.n_name = in.n_arg = 0; in.p += 2;            // tên mẫu có bảng nhớ riêng
        char *base = un_piece(&in), *args = un_args(&in, true); size_t n = strlen(args);
        u->p = in.p; u->used = in.used; u->bad = in.bad;
        char *full = un_keep(u, un_keep(u, base, "<", args), n && args[n - 1] == '>' ? " >" : ">", NULL);
        if (u->n_name < 10) u->name[u->n_name++] = full;
        return full;
    }
    if (u->p[0] == '?' && u->p[1] == 'A') { // không gian tên vô danh: ?A0x<số băm>@
        const char *e = strchr(u->p, '@'); if (!e) { u->bad = true; return u->pool; }
        u->p = e + 1; char *s = un_keep(u, "`anonymous namespace'", NULL, NULL);
        if (u->n_name < 10) u->name[u->n_name++] = s;
        return s;
    }
    if (u->p[0] == '?' && u->p[1] == '?') { u->p += 2; char *s = un_symbol(u); return un_keep(u, "`", s, "'"); } // tên nằm trong một hàm
    if (u->p[0] == '?') { char t[40]; u->p++; if (!un_number(u, t, sizeof t)) return u->pool; return un_keep(u, "`", t, "'"); }
    const char *e = strchr(u->p, '@');
    if (!e || e == u->p || e - u->p >= UN_MAX) { u->bad = true; return u->pool; }
    char *s = un_keep(u, u->p, NULL, NULL);
    if (u->bad) return s;
    s[e - u->p] = 0; u->used = (size_t)(s - u->pool) + (size_t)(e - u->p) + 1; u->p = e + 1;
    if (u->n_name < 10) u->name[u->n_name++] = s;
    return s;
}
static char *un_name(Un *u) { // tên đầy đủ, mẩu trong cùng đứng trước
    if (++u->depth > 40) { u->bad = true; return u->pool; }
    char *s = un_piece(u);
    while (!u->bad && *u->p != '@') { if (!*u->p) { u->bad = true; break; } char *up = un_piece(u); s = un_keep(u, up, "::", s); }
    if (!u->bad) u->p++;
    u->depth--;
    return s;
}
static const char *un_call(Un *u) {
    static const char *const cc[] = { "__cdecl", "__pascal", "__thiscall", "__stdcall", "__fastcall", "", "__clrcall", "__eabi", "__vectorcall" };
    int k = (*u->p - 'A') / 2;
    if (u->bad || *u->p < 'A' || k > 8) { u->bad = true; return ""; }
    u->p++;
    return cc[k];
}
static char *un_function(Un *u, const char *inner, const char *tail) { // sau quy ước gọi: kiểu trả về, tham số, Z. inner đã gồm quy ước gọi
    if (u->bad) return u->pool;
    char *ret = *u->p == '@' ? (u->p++, un_keep(u, "", NULL, NULL)) : NULL; const char *cut = u->p;
    if (!ret) { if (*u->p == '?') u->p += 2; un_type(u, ""); }      // đọc qua để tới tham số, rồi đọc lại khi đã biết phần giữa
    char *args = un_args(u, false); const char *flag = "";
    if (u->p[0] == '_' && u->p[1] == 'E') { u->p += 2; flag = " noexcept"; } else if (*u->p == 'Z') u->p++; else u->bad = true;
    if (u->bad) return u->pool;
    char *mid = un_keep(u, un_keep(u, inner, "(", args), ")", un_keep(u, tail, flag, NULL));
    if (ret) return mid;
    const char *end = u->p; u->p = *cut == '?' ? cut + 2 : cut; char *s = un_type(u, mid); u->p = end;
    return s;
}
static char *un_symbol(Un *u) { // hàm hay biến: tên rồi loại
    char *name = un_name(u);
    if (u->bad) return name;
    char k = *u->p++;
    if (k == 'Y' || k == 'Z') { const char *cc = un_call(u); return un_function(u, un_keep(u, cc, " ", name), ""); }
    if (k >= 'A' && k <= 'V') {
        static const char *const who[] = { "private: ", "protected: ", "public: " }; int kind = (k - 'A') % 8 / 2; char *pre = un_keep(u, who[(k - 'A') / 8], kind == 1 ? "static " : kind == 2 ? "virtual " : "", NULL), *tail = un_keep(u, "", NULL, NULL);
        if (kind != 1) { if (*u->p == 'E') u->p++, tail = " __ptr64"; char q = *u->p++; if (q == 'B') tail = un_keep(u, "const", tail, NULL); else if (q != 'A') u->bad = true; }
        const char *cc = un_call(u); return un_keep(u, pre, un_function(u, un_keep(u, cc, " ", name), tail), NULL);
    }
    if (k >= '0' && k <= '4') { char *s = un_type(u, name); if (*u->p) u->p++; return s; }
    u->bad = true;
    return name;
}
static char *un_join(Un *u, const char *type, const char *inner) { return *inner ? un_keep(u, type, " ", inner) : un_keep(u, type, NULL, NULL); }
static const char *un_cv(char q) { return q == 'B' ? " const" : q == 'C' ? " volatile" : q == 'D' ? " const volatile" : ""; }
static char *un_pointer(Un *u, const char *star, const char *own, const char *inner) {
    if (*u->p == '6') { u->p++; const char *cc = un_call(u); return un_function(u, un_keep(u, un_keep(u, "(", cc, star), own, un_keep(u, *inner && *own ? " " : "", inner, ")")), ""); }
    const char *wide = "";
    if (*u->p == '8') { // con trỏ hàm thành viên
        u->p++; char *cls = un_name(u), *tail = un_keep(u, "", NULL, NULL);
        if (*u->p == 'E') u->p++, tail = " __ptr64";
        char q = *u->p++; if (q == 'B') tail = un_keep(u, "const", tail, NULL); else if (q != 'A') u->bad = true;
        const char *cc = un_call(u); return un_function(u, un_keep(u, un_keep(u, "(", cc, " "), un_keep(u, cls, "::", star), un_keep(u, own, inner, ")")), tail);
    }
    for (;; u->p++) if (*u->p == 'E') wide = " __ptr64"; else if (*u->p != 'F' && *u->p != 'I') break;
    char q = *u->p++, *cls = NULL;
    if (q >= 'Q' && q <= 'T') { cls = un_name(u); q = (char)(q - 'Q' + 'A'); }
    if (q < 'A' || q > 'D') { u->bad = true; return u->pool; }
    char *mid = un_keep(u, un_keep(u, cls ? cls : "", cls ? "::" : "", star), wide, own);
    if (*inner) mid = un_keep(u, mid, " ", inner);
    if (*u->p == 'Y') return un_type(u, un_keep(u, "(", mid, ")"));
    if (strchr("PQRS", *u->p)) q = 'A';                              // const của một con trỏ đã nằm ở chữ Q
    return un_type(u, *un_cv(q) ? un_keep(u, un_cv(q) + 1, " ", mid) : mid);
}
static char *un_type(Un *u, const char *inner) {
    static const char *const one[26] = { ['C' - 'A'] = "signed char", ['D' - 'A'] = "char", ['E' - 'A'] = "unsigned char", ['F' - 'A'] = "short", ['G' - 'A'] = "unsigned short", ['H' - 'A'] = "int", ['I' - 'A'] = "unsigned int",
        ['J' - 'A'] = "long", ['K' - 'A'] = "unsigned long", ['M' - 'A'] = "float", ['N' - 'A'] = "double", ['O' - 'A'] = "long double", ['X' - 'A'] = "void" };
    static const char *const two[26] = { ['D' - 'A'] = "__int8", ['E' - 'A'] = "unsigned __int8", ['F' - 'A'] = "__int16", ['G' - 'A'] = "unsigned __int16", ['H' - 'A'] = "__int32", ['I' - 'A'] = "unsigned __int32", ['J' - 'A'] = "__int64", ['K' - 'A'] = "unsigned __int64",
        ['L' - 'A'] = "__int128", ['N' - 'A'] = "bool", ['Q' - 'A'] = "char8_t", ['S' - 'A'] = "char16_t", ['U' - 'A'] = "char32_t", ['W' - 'A'] = "wchar_t" };
    if (u->bad || ++u->depth > 40) { u->bad = true; return u->pool; }
    char ch = *u->p, *s = u->pool; const char *t = NULL;
    if (ch) u->p++;
    if (ch == '?') { char q = *u->p++; if (q < 'A' || q > 'D') u->bad = true; else s = un_type(u, *un_cv(q) ? un_join(u, un_cv(q) + 1, inner) : inner); }
    else if (ch == '_') { ch = *u->p++; t = ch >= 'A' && ch <= 'Z' ? two[ch - 'A'] : NULL; if (t) s = un_join(u, t, inner); else u->bad = true; }
    else if (ch == 'T' || ch == 'U' || ch == 'V') s = un_join(u, un_keep(u, ch == 'T' ? "union " : ch == 'U' ? "struct " : "class ", un_name(u), NULL), inner);
    else if (ch == 'W') { if (*u->p < '0' || *u->p++ > '7') u->bad = true; else s = un_join(u, un_keep(u, "enum ", un_name(u), NULL), inner); }
    else if (ch >= 'P' && ch <= 'S') s = un_pointer(u, "*", un_cv((char)(ch - 'P' + 'A')), inner);
    else if (ch == 'A' || ch == 'B') s = un_pointer(u, "&", ch == 'B' ? " volatile" : "", inner);
    else if (ch == 'Y') { // mảng
        char n[40], *dims; if (!un_number(u, n, sizeof n)) return s;
        dims = un_keep(u, inner, NULL, NULL);
        for (int k = atoi(n); k > 0 && !u->bad; k--) if (un_number(u, n, sizeof n)) dims = un_keep(u, un_keep(u, dims, "[", n), "]", NULL);
        if (!strncmp(u->p, "$$C", 3)) { char q = u->p[3]; u->p += 4; if (*un_cv(q)) dims = un_join(u, un_cv(q) + 1, dims); }
        s = un_type(u, dims);
    }
    else if (ch == '$' && *u->p == '$') {
        char k = u->p[1]; u->p += 2;
        if (k == 'T') s = un_join(u, "std::nullptr_t", inner);
        else if (k == 'Q') s = un_pointer(u, "&&", "", inner);
        else if (k == 'B') s = un_type(u, inner);
        else if (k == 'C') { char q = *u->p++; if (q < 'A' || q > 'D') u->bad = true; else s = un_type(u, *un_cv(q) ? un_join(u, un_cv(q) + 1, inner) : inner); }
        else if (k == 'A' && *u->p == '6') { u->p++; const char *cc = un_call(u); s = un_function(u, un_keep(u, cc, inner, NULL), ""); }
        else u->bad = true;
    }
    else if (ch >= 'A' && ch <= 'Z' && (t = one[ch - 'A'])) s = un_join(u, t, inner);
    else u->bad = true;
    u->depth--;
    return s;
}
static char *un_decorated_type(const char *d) { // malloc; tên không hiểu thì trả lại nguyên dạng
    Un u = { .p = *d == '.' ? d + 1 : d, .cap = 64 << 10 };
    if (!(u.pool = malloc(u.cap))) return NULL;
    u.pool[u.used++] = 0;
    const char *s = un_type(&u, "");
    char *out = strdup(u.bad || *u.p ? *d == '.' ? d + 1 : d : s);
    free(u.pool);
    return out;
}
