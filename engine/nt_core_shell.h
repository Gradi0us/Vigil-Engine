// shlwapi, shell32, userenv, wtsapi32, powrprof, dbghelp và tệp đại diện của DLL hệ thống. Được nt_core.c chèn vào.

#define G(p, i) (w ? ((const u16 *)(p))[i] : ((const u8 *)(p))[i])
#define AT(p, i) ((u64)(p) + (u64)(i) * (w ? 2 : 1))
static size_t glen(const void *p, bool w) { return !p ? 0 : w ? wlen(p) : strlen(p); }
static u16 fold(u16 u) { return u < 128 ? (u16)(u >= 'A' && u <= 'Z' ? u + 32 : u) : lo16(u); }
static char *txt(Cpu *c, int i, bool w) { return !arg(c, i) ? NULL : w ? w2a_dup(P(u16, i), -1) : strdup(P(char, i)); }
static u64 hr_out(void *out, u32 *cap, const char *s, bool w) { // cỡ tính theo ký tự: thiếu thì E_POINTER và cỡ cần, đủ thì độ dài
    u32 n = (u32)(w ? a2w(s, -1, NULL, 0) : strlen(s)); if (!out || *cap < n + 1) { *cap = n + 1; return 0x80004003u; }
    if (w) a2w(s, -1, out, n + 1); else memcpy(out, s, n + 1); *cap = n; return 0;
}

// ======== shlwapi: chữ ========

static u64 chr(const void *s, u16 ch, bool w, bool ci, bool back, size_t max) { u64 hit = 0; if (!s) return 0; if (ci) ch = fold(ch); for (size_t i = 0; i < max; i++) { u16 x = G(s, i); if ((ci ? fold(x) : x) == ch) { hit = AT(s, i); if (!back || !ch) return hit; } if (!x) break; } return hit; }
#define CH(i) ((u16)(w ? U32(i) & 0xffff : U32(i) & 0xff))
AW(StrChrI) { return chr(P(void, 0), CH(1), w, true, false, SIZE_MAX); }
F(StrChrNW) { return chr(P(void, 0), (u16)U32(1), true, false, false, U32(2)); }
F(StrChrNIW) { return chr(P(void, 0), (u16)U32(1), true, true, false, U32(2)); }
static u64 rchr(Cpu *c, bool w, bool ci) { u64 a = arg(c, 0), e = arg(c, 1); if (!a) return 0; return chr((void *)a, CH(2), w, ci, true, e ? (e - a) / (w ? 2 : 1) : SIZE_MAX); }
F(StrRChrA) { return rchr(c, false, false); }
AW(StrRChrI) { return rchr(c, w, true); }
static u64 span(Cpu *c, bool w, bool in, bool ci) { const void *s = P(void, 0), *set = P(void, 1); u32 n = 0; if (!s || !set) return 0; for (; G(s, n); n++) if ((chr(set, G(s, n), w, ci, false, glen(set, w)) != 0) != in) break; return n; }
AW(StrSpn) { return span(c, w, true, false); }
AW(StrCSpn) { return span(c, w, false, false); }
AW(StrCSpnI) { return span(c, w, false, true); }
AW(StrPBrk) { u32 n = (u32)span(c, w, false, false); return arg(c, 0) && G(P(void, 0), n) ? AT(arg(c, 0), n) : 0; }
static bool same_n(const void *a, const void *b, size_t n, bool w, bool ci) { for (size_t i = 0; i < n; i++) { u16 x = G(a, i), y = G(b, i); if (x != y && (!ci || fold(x) != fold(y))) return false; if (!x) return true; } return true; }
AW(StrRStrI) { const void *s = P(void, 0), *t = P(void, 2); size_t n = glen(s, w), m = glen(t, w), e = arg(c, 1) ? (arg(c, 1) - (u64)s) / (w ? 2 : 1) : n; if (!s || !m) return 0; for (size_t i = e < n ? e : n; i--;) if (i + m <= n && same_n((void *)AT(s, i), t, m, w, true)) return AT(s, i); return 0; }
static u64 str_n(Cpu *c, bool ci) { bool w = true; const u16 *s = P(u16, 0), *t = P(u16, 1); size_t m = wlen(t); if (!s || !m) return 0; for (size_t i = 0; i + m <= U32(2) && s[i]; i++) if (same_n(s + i, t, m, w, ci)) return (u64)(s + i); return 0; }
F(StrStrNW) { return str_n(c, false); }
F(StrStrNIW) { return str_n(c, true); }
static u64 cmp_c(Cpu *c, bool w, bool ci, size_t n) { const void *a = P(void, 0), *b = P(void, 1); for (size_t i = 0; i < n; i++) { u16 x = G(a, i), y = G(b, i); if (ci) { x = x < 128 ? fold(x) : x; y = y < 128 ? fold(y) : y; } if (x != y || !x) return (u32)((int)x - (int)y); } return 0; }
F(StrCmpCA) { return cmp_c(c, false, false, SIZE_MAX); }
F(StrCmpCW) { return cmp_c(c, true, false, SIZE_MAX); }
F(StrCmpICA) { return cmp_c(c, false, true, SIZE_MAX); }
F(StrCmpICW) { return cmp_c(c, true, true, SIZE_MAX); }
F(StrCmpNCA) { return cmp_c(c, false, false, U32(2)); }
F(StrCmpNCW) { return cmp_c(c, true, false, U32(2)); }
F(StrCmpNICA) { return cmp_c(c, false, true, U32(2)); }
F(StrCmpNICW) { return cmp_c(c, true, true, U32(2)); }
AW(StrIsIntlEqual) { return same_n(P(void, 1), P(void, 2), U32(3), w, !U32(0)); }
AW(ChrCmpI) { (void)w; return fold((u16)U32(0)) != fold((u16)U32(1)); }
AW(StrCatBuff) { size_t n = glen(P(void, 0), w), m = glen(P(void, 1), w), cap = U32(2), k = n + m < cap ? m : cap > n + 1 ? cap - n - 1 : 0; memcpy((void *)AT(arg(c, 0), n), P(void, 1), k * (w ? 2 : 1)); if (n < cap) { if (w) P(u16, 0)[n + k] = 0; else P(char, 0)[n + k] = 0; } return arg(c, 0); }
AW(StrNCat) { size_t n = glen(P(void, 0), w), m = glen(P(void, 1), w), k = m + 1 < U32(2) ? m : U32(2) ? U32(2) - 1 : 0; memcpy((void *)AT(arg(c, 0), n), P(void, 1), k * (w ? 2 : 1)); if (w) P(u16, 0)[n + k] = 0; else P(char, 0)[n + k] = 0; return arg(c, 0); }
F(StrCatChainW) { u32 cap = U32(1), at = U32(2); u16 *d = P(u16, 0); const u16 *s = P(u16, 3); if (at == ~0u) at = (u32)wnlen(d, cap); while (at + 1 < cap && *s) d[at++] = *s++; if (at < cap) d[at] = 0; return at; }
AW(StrToInt64Ex) { char *s = txt(c, 0, w), *e, *p = s; u64 v; if (!s) return 0; while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') p++; bool hex = U32(1) & 1 && p[0] == '0' && (p[1] | 32) == 'x'; v = hex ? strtoull(p, &e, 16) : (u64)strtoll(p, &e, 10); bool ok = e != p; if (ok) memcpy(P(void, 2), &v, 8); free(s); return ok; }
AW(StrFormatKBSize) { char b[64], o[80]; snprintf(b, sizeof b, "%llu", (unsigned long long)((arg(c, 0) + 1023) / 1024)); size_t n = strlen(b), k = 0; for (size_t i = 0; i < n; i++) { if (i && (n - i) % 3 == 0) o[k++] = ','; o[k++] = b[i]; } strcpy(o + k, " KB"); str_out(P(void, 1), U32(2), o, w); return arg(c, 1); }
F(StrFormatByteSizeEx) { byte_size(arg(c, 0), P(void, 2), U32(3), true); return 0; }
AW(StrFromTimeInterval) { char o[80]; u32 s = (U32(2) + 500) / 1000; int d = I32(3); u32 h = s / 3600, m = s / 60 % 60; s %= 60; int n = 0; o[0] = 0; if (h && d > 0) { n += sprintf(o + n, " %u hr", h); d -= h > 9 ? 2 : 1; } if ((m || h) && d > 0) { n += sprintf(o + n, " %u min", m); d -= m > 9 ? 2 : 1; } if (d > 0) n += sprintf(o + n, " %u sec", s); str_out(P(void, 0), U32(1), o, w); return (u64)n; }
AW(IsCharSpace) { u16 u = CH(0); (void)w; return u == ' ' || (u >= 9 && u <= 13) || u == 0xA0 || u == 0x3000; }
AW(SHStrDup) { char *s = txt(c, 0, w); if (!s) { *P(u64, 1) = 0; return 0x80070057u; } *P(u64, 1) = task_str(s, true); free(s); return 0; }
F(SHAnsiToUnicode) { if (I32(2) <= 0) return 0; str_out(P(void, 1), U32(2), P(char, 0), true); return wlen(P(u16, 1)) + 1; }
F(SHUnicodeToAnsi) { if (I32(2) <= 0) return 0; char *s = txt(c, 0, true); u32 n = (u32)snprintf(P(char, 1), U32(2), "%s", s ? s : ""); free(s); return n < U32(2) ? n + 1 : U32(2); }
F(SHUnicodeToUnicode) { char *s = txt(c, 0, true); str_out(P(void, 1), U32(2), s ? s : "", true); free(s); return wlen(P(u16, 1)) + 1; }
F(SHAnsiToAnsi) { u32 n = (u32)snprintf(P(char, 1), U32(2), "%s", P(char, 0)); return n < U32(2) ? n + 1 : U32(2); }
F(SHLoadIndirectString) { bool w = true; STR(s, 0); if (!s) return 0x80070057u; if (*s != '@') { str_out(P(void, 1), U32(2), s, true); return 0; } // "@tệp.dll,-số"
    char *t = strdup(s + 1), *k = strrchr(t, ','); u64 r = 0x80070002u; if (k) { *k++ = 0; char *x = env_expand(t); u64 m = WIN("LoadLibraryExA", (u64)x, 0, 2); free(x); if (m) { int n = (int)win_call(c, "user32", "LoadStringW", 4, (u64[]){ m, (u64)(u32)-atoi(k), arg(c, 1), U32(2) }); r = n > 0 ? 0 : 0x80070716u; WIN("FreeLibrary", m); } } free(t); return r; }
AW(wvnsprintf) { u64 a[4] = { arg(c, 0), U32(1), arg(c, 2), arg(c, 3) }; int n = (int)win_call(c, "crt", w ? "_vsnwprintf" : "_vsnprintf", 4, a); if (U32(1) && (n < 0 || (u32)n >= U32(1))) { if (w) P(u16, 0)[U32(1) - 1] = 0; else P(char, 0)[U32(1) - 1] = 0; return (u64)-1; } return (u64)n; }
AW(wnsprintf) { u64 a[4] = { arg(c, 0), U32(1), arg(c, 2), (u64)(arg_home(c) + 3) }; u32 cap = U32(1); void *o = P(void, 0); arg_home(c)[3] = c->r[R9]; int n = (int)win_call(c, "crt", w ? "_vsnwprintf" : "_vsnprintf", 4, a); if (cap && (n < 0 || (u32)n >= cap)) { if (w) ((u16 *)o)[cap - 1] = 0; else ((char *)o)[cap - 1] = 0; return (u64)-1; } return (u64)n; }

// ======== shlwapi: đường dẫn ========

AW(PathBuildRoot) { char b[4] = { (char)('A' + (U32(1) < 26 ? U32(1) : 0)), ':', '\\', 0 }; if (U32(1) < 26) str_out(P(void, 0), 4, b, w); return arg(c, 0); }
AW(PathCommonPrefix) { char *a = txt(c, 0, w), *b = txt(c, 1, w); size_t i = 0, last = 0; if (a && b) for (;; i++) { bool ea = !a[i] || a[i] == '\\', eb = !b[i] || b[i] == '\\'; if (ea && eb) last = i; if (!a[i] || !b[i] || (a[i] | 32) != (b[i] | 32)) break; } if (last == 2 && a[1] == ':' && a[2] == '\\') last = 3; if (P(void, 2)) { char t[260]; snprintf(t, sizeof t, "%.*s", (int)(last < 259 ? last : 259), a ? a : ""); str_out(P(void, 2), 260, t, w); } free(a); free(b); return last; }
AW(PathCompactPathEx) { char *s = txt(c, 1, w), t[PMAX]; u32 cap = U32(2); if (!s || !cap) { free(s); return 0; } size_t n = strlen(s); if (n < cap) strcpy(t, s); else { char *f = strrchr(s, '\\'); size_t m = f ? strlen(f) : 0; if (!f) snprintf(t, sizeof t, "%.*s", (int)cap > 4 ? (int)cap - 4 : 0, s), strcat(t, "..."); else if (m + 4 < cap) snprintf(t, sizeof t, "%.*s...%s", (int)(cap - 4 - m), s, f); else if (cap > 8) snprintf(t, sizeof t, "...%.*s...", (int)cap - 7, f); else snprintf(t, sizeof t, "%.*s", (int)cap - 1, "......."); } str_out(P(void, 0), cap, t, w); free(s); return 1; }
AW(PathFindNextComponent) { const void *s = P(void, 0); size_t i = 0; if (!s || !G(s, 0)) return 0; while (G(s, i) && G(s, i) != '\\') i++; if (G(s, i)) i++; if (G(s, i) == '\\') i++; return AT(s, i); }
AW(PathSkipRoot) { const void *s = P(void, 0); if (!s) return 0; if (G(s, 0) && G(s, 1) == ':' && G(s, 2) == '\\') return AT(s, 3); if (G(s, 0) == '\\' && G(s, 1) == '\\') { size_t i = 2; for (int k = 0; k < 2; k++) { while (G(s, i) && G(s, i) != '\\') i++; if (G(s, i)) i++; } return AT(s, i); } return G(s, 0) == '\\' ? AT(s, 1) : 0; }
AW(PathFindOnPath) { STR(n, 0); char *path = env_dup("PATH"), t[PMAX], h[PMAX]; bool ok = false; if (!n || !*n || strpbrk(n, "\\/:")) { free(path); return 0; } for (char *p = path; !ok && p && *p;) { char *e = p + strcspn(p, ";"); bool more = *e; *e = 0; snprintf(t, sizeof t, "%s\\%s", p, n); ok = path_host(t, h, sizeof h) && !access(h, F_OK); p = e + more; } free(path); if (ok) put_back(c, 0, t, w); return ok; }
AW(PathFindSuffixArray) { char *s = txt(c, 0, w); u64 *v = P(u64, 1), r = 0; size_t n = s ? strlen(s) : 0; for (u32 i = 0; s && i < U32(2) && !r; i++) { char *t = w ? w2a_dup((u16 *)v[i], -1) : strdup((char *)v[i]); size_t m = strlen(t); if (m <= n && !strcasecmp(s + n - m, t)) r = v[i]; free(t); } free(s); return r; }
AW(PathGetCharType) { (void)w; u32 u = U32(0) & 0xffff; if (u < 32 || strchr("\"*<>?|", (int)(u < 128 ? u : '|'))) return u >= 128 ? 1 : u == '*' || u == '?' ? 2 : 0; if (u == ':' || u == '\\' || u == '/') return 8; if (u == ';' || u == ',') return 1 | 4; return 1 | 4; }
AW(PathIsNetworkPath) { const void *s = P(void, 0); return s && G(s, 0) == '\\' && G(s, 1) == '\\' && G(s, 2) != '?' && G(s, 2) != '.'; }
AW(PathIsUNCServer) { const void *s = P(void, 0); if (!s || G(s, 0) != '\\' || G(s, 1) != '\\') return 0; for (size_t i = 2; G(s, i); i++) if (G(s, i) == '\\') return 0; return 1; }
AW(PathIsUNCServerShare) { const void *s = P(void, 0); int k = 0; if (!s || G(s, 0) != '\\' || G(s, 1) != '\\') return 0; for (size_t i = 2; G(s, i); i++) k += G(s, i) == '\\'; return k == 1; }
AW(PathIsLFNFileSpec) { const void *s = P(void, 0); size_t n = 0, e = 0; bool dot = false; for (size_t i = 0; s && G(s, i); i++) { if (G(s, i) == ' ') return 1; if (G(s, i) == '.') { if (dot) return 1; dot = true; } else if (dot) e++; else n++; } return n > 8 || e > 3; }
AW(PathIsPrefix) { char *a = txt(c, 0, w), *b = txt(c, 1, w); size_t n = a ? strlen(a) : 0; while (n && a[n - 1] == '\\') n--; bool r = a && b && !strncasecmp(a, b, n) && (!b[n] || b[n] == '\\'); free(a); free(b); return r; }
AW(PathIsSameRoot) { char *a = txt(c, 0, w), *b = txt(c, 1, w); bool r = a && b && a[0] && a[1] == ':' && b[1] == ':' && (a[0] | 32) == (b[0] | 32); free(a); free(b); return r; }
AW(PathIsSystemFolder) { (void)w; (void)c; return 0; } // không giữ thuộc tính SYSTEM
AW(PathMakeSystemFolder) { STR(p, 0); char h[PMAX]; return p && path_host(p, h, sizeof h) && !access(h, F_OK); }
#define f_PathUnmakeSystemFolderA f_PathMakeSystemFolderA
#define f_PathUnmakeSystemFolderW f_PathMakeSystemFolderW
AW(PathMakePretty) { char *s = txt(c, 0, w); if (!s) return 0; for (char *p = s; *p; p++) if (*p >= 'a' && *p <= 'z') { free(s); return 0; } for (char *p = s + (*s != 0); *p; p++) if (*p >= 'A' && *p <= 'Z') *p += 32; put_back(c, 0, s, w); free(s); return 1; }
static bool spec_match(const char *f, const char *spec, bool many) { char *t = strdup(spec); bool ok = false; for (char *p = t; !ok; ) { char *e = many ? p + strcspn(p, ";") : p + strlen(p); bool more = *e; *e = 0; while (*p == ' ') p++; ok = wild_match(p, f); if (!more) break; p = e + 1; } free(t); return ok; }
AW(PathMatchSpecEx) { char *f = txt(c, 0, w), *s = txt(c, 1, w); bool ok = f && s && spec_match(f, s, U32(2) & 1); free(f); free(s); return ok ? 0 : 1; }
AW(PathParseIconLocation) { char *s = txt(c, 0, w), *k = s ? strrchr(s, ',') : NULL; int i = 0; if (!s) return 0; if (k) { *k = 0; i = atoi(k + 1); } size_t n = strlen(s); if (n > 1 && *s == '"' && s[n - 1] == '"') { s[n - 1] = 0; memmove(s, s + 1, n - 1); } put_back(c, 0, s, w); free(s); return (u32)i; }
AW(PathRemoveArgs) { void *s = P(void, 0); bool q = false; size_t i = 0; if (!s) return 0; for (; G(s, i); i++) { if (G(s, i) == '"') q = !q; else if (G(s, i) == ' ' && !q) break; } if (w) ((u16 *)s)[i] = 0; else ((char *)s)[i] = 0; return 0; }
AW(PathSearchAndQualify) { char *s = txt(c, 0, w), f[PMAX]; bool ok = s && path_full(s, f, sizeof f); free(s); if (ok) str_out(P(void, 1), U32(2), f, w); return ok; }
AW(PathUndecorate) { char *s = txt(c, 0, w); if (!s) return 0; char *f = strrchr(s, '\\'); f = f ? f + 1 : s; char *x = strrchr(f, '.'), *e = x ? x : f + strlen(f); if (e > f && e[-1] == ']') { char *b = e - 2; while (b > f && *b >= '0' && *b <= '9') b--; if (b > f && *b == '[') { memmove(b, e, strlen(e) + 1); put_back(c, 0, s, w); } } free(s); return 0; }
AW(PathUnExpandEnvStrings) { static const char *const v[] = { "USERPROFILE", "ProgramFiles", "SystemRoot", "SystemDrive" }; char *s = txt(c, 0, w); bool ok = false; for (int i = 0; s && !ok && i < 4; i++) { char *e = env_dup(v[i]); size_t n = e ? strlen(e) : 0; if (n && !strncasecmp(s, e, n) && (!s[n] || s[n] == '\\')) { char t[PMAX]; snprintf(t, sizeof t, "%%%s%%%s", v[i], s + n); ok = strlen(t) < U32(2); if (ok) str_out(P(void, 1), U32(2), t, w); } free(e); } free(s); return ok; }
AW(PathIsContentType) { char *s = txt(c, 0, w), *t = txt(c, 1, w), k[300]; char *x = s ? strrchr(s, '.') : NULL; bool ok = false; if (x && t) { snprintf(k, sizeof k, "0 %.250s", x); char *v = reg_text(k, "Content Type"); ok = v && !strcasecmp(v, t); free(v); } free(s); free(t); return ok; }
F(PathFileExistsAndAttributesW) { u32 a = (u32)WIN("GetFileAttributesW", arg(c, 0)); if (P(u32, 1)) *P(u32, 1) = a; return a != ~0u; }

// ======== shlwapi: URL ========

typedef struct { const char *scheme; int id; } Scheme;
static const Scheme schemes[] = { { "ftp", 1 }, { "http", 2 }, { "gopher", 3 }, { "mailto", 4 }, { "news", 5 }, { "nntp", 6 }, { "telnet", 7 }, { "wais", 8 }, { "file", 9 }, { "mk", 10 }, { "https", 11 }, { "shell", 12 }, { "snews", 13 }, { "local", 14 }, { "javascript", 15 }, { "vbscript", 16 }, { "about", 17 }, { "res", 18 }, { "ms-shell-idlist", 24 }, { "search-ms", 25 } };
static size_t url_scheme(const char *s) { size_t n = 0; while ((s[n] | 32) >= 'a' && (s[n] | 32) <= 'z') n++; if (n) while (((s[n] | 32) >= 'a' && (s[n] | 32) <= 'z') || (s[n] >= '0' && s[n] <= '9') || s[n] == '+' || s[n] == '-' || s[n] == '.') n++; return n > 1 && s[n] == ':' ? n : 0; }
static int scheme_id(const char *s, size_t n) { for (size_t i = 0; i < sizeof schemes / sizeof *schemes; i++) if (strlen(schemes[i].scheme) == n && !strncasecmp(schemes[i].scheme, s, n)) return schemes[i].id; return 0; }
AW(PathIsURL) { char *s = txt(c, 0, w); bool r = s && url_scheme(s); free(s); return r; }
AW(UrlIs) { char *s = txt(c, 0, w); size_t n = s ? url_scheme(s) : 0, k = s ? strlen(s) : 0; int id = n ? scheme_id(s, n) : 0; u32 t = U32(1); bool opaque = n && s[n + 1] != '/' && id != 9, r = t == 0 ? n : t == 1 ? opaque : t == 2 ? opaque && id != 4 : t == 3 ? id == 9 : t == 5 ? n && k && s[k - 1] == '/' : t == 6 ? n && strchr(s, '?') : false; free(s); return r; }
AW(UrlIsOpaque) { char *s = txt(c, 0, w); size_t n = s ? url_scheme(s) : 0; bool r = n && s[n + 1] != '/' && scheme_id(s, n) != 9; free(s); return r; }
AW(UrlIsNoHistory) { char *s = txt(c, 0, w); size_t n = s ? url_scheme(s) : 0; bool r = n && s[n + 1] != '/' && scheme_id(s, n) != 9 && scheme_id(s, n) != 4; free(s); return r; }
AW(ParseURL) { u8 *o = P(u8, 1); char *s = txt(c, 0, w); size_t n = s ? url_scheme(s) : 0; int id = n ? scheme_id(s, n) : 0; free(s); if (*(u32 *)o != 40) return 0x80070057u; if (!n) return 0x80041001u; *(u64 *)(o + 8) = arg(c, 0); *(u32 *)(o + 16) = (u32)n; *(u64 *)(o + 24) = AT(arg(c, 0), n + 1); *(u32 *)(o + 32) = (u32)glen((void *)AT(arg(c, 0), n + 1), w); *(u32 *)(o + 36) = id ? (u32)id : 26; return 0; }
AW(UrlGetLocation) { const void *s = P(void, 0); for (size_t i = 0; s && G(s, i); i++) if (G(s, i) == '#') return AT(s, i); return 0; }
static int hex1(char x) { return x >= '0' && x <= '9' ? x - '0' : (x | 32) >= 'a' && (x | 32) <= 'f' ? (x | 32) - 87 : -1; }
static void url_unescape(char *s, bool only_path) { char *o = s; bool stop = false; for (; *s; s++) { if (only_path && (*s == '?' || *s == '#')) stop = true; if (*s == '%' && !stop && hex1(s[1]) >= 0 && hex1(s[2]) >= 0) { *o++ = (char)(hex1(s[1]) << 4 | hex1(s[2])); s += 2; } else *o++ = *s; } *o = 0; }
static char *url_escape(const char *s, u32 fl) { // trả bản mới. fl: 0x1000 chỉ khoảng trắng, 0x2000 cả đoạn kể cả / ? #, 0x80000 kể cả %
    size_t n = strlen(s), k = 0, from = fl & 0x2000 ? 0 : url_scheme(s); char *o = malloc(3 * n + 1); bool stop = false; if (!(fl & 0x2000) && from && s[from + 1] == '/' && s[from + 2] == '/') { from += 3; while (s[from] && s[from] != '/' && s[from] != '?') from++; }
    for (size_t i = 0; i < n; i++) { u8 x = (u8)s[i]; if (i < from) { o[k++] = (char)x; continue; } if (!(fl & 0x2000) && (x == '?' || x == '#') && fl & 0x2000000) stop = true; bool esc = fl & 0x1000 ? x == ' ' : x <= 32 || x >= 127 || strchr("<>\"{}|\\^[]`", x) || (x == '%' && fl & 0x81000) || (fl & 0x2000 && strchr("/?#;:@&=", x)); if (esc && !stop) k += (size_t)sprintf(o + k, "%%%02X", x); else o[k++] = (char)x; }
    o[k] = 0; return o;
}
AW(UrlEscape) { char *s = txt(c, 0, w); if (!s || !P(u32, 2)) { free(s); return 0x80070057u; } char *o = url_escape(s, U32(3)); u64 r = hr_out(P(void, 1), P(u32, 2), o, w); free(o); free(s); return r; }
AW(UrlUnescape) { char *s = txt(c, 0, w); if (!s) return 0x80070057u; url_unescape(s, U32(3) & 0x2000000); u64 r = 0; if (U32(3) & 0x100000) { if (w) a2w(s, -1, P(u16, 0), strlen(s) + 1); else strcpy(P(char, 0), s); } else r = hr_out(P(void, 1), P(u32, 2), s, w); free(s); return r; }
static void url_dots(char *p) { // bỏ "." và ".." trong phần đường dẫn, dừng ở ? hoặc #
    char *out = p, *start = p; while (*p && *p != '?' && *p != '#') { if (p[0] == '/' && p[1] == '.' && (p[2] == '/' || !p[2] || p[2] == '?' || p[2] == '#')) { p += 2; if (*p != '/') *out++ = '/'; } else if (p[0] == '/' && p[1] == '.' && p[2] == '.' && (p[3] == '/' || !p[3] || p[3] == '?' || p[3] == '#')) { p += 3; while (out > start && *--out != '/') {} if (*p != '/') *out++ = '/'; } else { *out++ = *p++; while (*p && *p != '/' && *p != '?' && *p != '#') *out++ = *p++; } } memmove(out, p, strlen(p) + 1);
}
static size_t url_path(const char *s) { size_t n = url_scheme(s); if (!n) return 0; n++; if (s[n] == '/' && s[n + 1] == '/') { n += 2; while (s[n] && s[n] != '/' && s[n] != '?' && s[n] != '#') n++; } return n; }
static char *url_canon(char *s, u32 fl) { // nhận quyền giữ s
    size_t n = url_scheme(s), p = url_path(s); if (n) for (size_t i = 0; i < p; i++) if (s[i] >= 'A' && s[i] <= 'Z') s[i] += 32;
    if (n && scheme_id(s, n) == 9) for (char *q = s; *q; q++) if (*q == '\\') *q = '/';
    if (n && s[n + 1] == '/' && s[n + 2] == '/' && !s[p]) { s = realloc(s, p + 2); strcpy(s + p, "/"); }
    if (!(fl & 0x4000000) && n) url_dots(s + p);
    if (fl & 0x10000000) url_unescape(s, true);
    if (fl & 0x24001000 || fl & 0x20000000) { char *t = url_escape(s, fl & 0x20000000 ? 0 : 0x1000); free(s); s = t; }
    return s;
}
AW(UrlCanonicalize) { char *s = txt(c, 0, w); if (!s || !P(u32, 2)) { free(s); return 0x80070057u; } s = url_canon(s, U32(3)); u64 r = hr_out(P(void, 1), P(u32, 2), s, w); free(s); return r; }
AW(UrlCombine) { // RFC 3986 mục 5
    char *b = txt(c, 0, w), *r = txt(c, 1, w), *o; if (!b || !r || !P(u32, 3)) { free(b); free(r); return 0x80070057u; } size_t bn = strlen(b), rn = strlen(r), p = url_path(b); o = malloc(bn + rn + 4);
    if (url_scheme(r)) strcpy(o, r); else if (r[0] == '/' && r[1] == '/') sprintf(o, "%.*s%s", (int)url_scheme(b) + 1, b, r); else if (r[0] == '/') sprintf(o, "%.*s%s", (int)p, b, r); else { size_t e = p + strcspn(b + p, "?#"), k = e; if (*r == '#') k = p + strcspn(b + p, "#"); else if (*r && *r != '?') while (k > p && b[k - 1] != '/') k--; sprintf(o, "%.*s%s%s", (int)k, b, k == p && *r && *r != '?' && *r != '#' ? "/" : "", r); if (!*r) strcpy(o, b); }
    o = url_canon(o, U32(4)); u64 h = hr_out(P(void, 2), P(u32, 3), o, w); free(b); free(r); free(o); return h;
}
AW(UrlCompare) { char *a = txt(c, 0, w), *b = txt(c, 1, w); if (!a || !b) { free(a); free(b); return 1; } a = url_canon(a, 0); b = url_canon(b, 0); size_t n = strlen(a), m = strlen(b); if (U32(2)) { if (n && a[n - 1] == '/') a[n - 1] = 0; if (m && b[m - 1] == '/') b[m - 1] = 0; } int r = strcmp(a, b); free(a); free(b); return (u32)r; }
AW(UrlCreateFromPath) { char *s = txt(c, 0, w), *t; if (!s || !P(u32, 2)) { free(s); return 0x80070057u; } bool is = url_scheme(s); t = malloc(strlen(s) + 16); if (is) strcpy(t, s); else sprintf(t, "%s%s", s[0] && s[1] == ':' ? "file:///" : s[0] == '\\' && s[1] == '\\' ? "file:" : "file:", s); if (!is) { for (char *p = t; *p; p++) if (*p == '\\') *p = '/'; char *e = url_escape(t, 0x80000); free(t); t = e; } u64 r = hr_out(P(void, 1), P(u32, 2), t, w); free(s); free(t); return r ? r : is; }
static bool path_from_url(char *s) { size_t n = url_scheme(s); if (!n || scheme_id(s, n) != 9) return false; char *p = s + n + 1; if (!strncmp(p, "//", 2)) { p += 2; if (!strncasecmp(p, "localhost/", 10)) p += 9; if (*p == '/' && p[1] && (p[2] == ':' || p[2] == '|')) p++; else if (*p != '/' && !(p[0] && p[1] == ':')) p -= 2; } else if (*p == '/' && p[1] && p[2] == ':') p++; url_unescape(p, false); for (char *q = p; *q; q++) if (*q == '/') *q = '\\'; if (p[0] && p[1] == '|') p[1] = ':'; memmove(s, p, strlen(p) + 1); return true; }
AW(PathCreateFromUrl) { char *s = txt(c, 0, w); if (!s || !P(u32, 2) || !path_from_url(s)) { free(s); return 0x80070057u; } u64 r = hr_out(P(void, 1), P(u32, 2), s, w); free(s); return r; }
F(PathCreateFromUrlAlloc) { char *s = txt(c, 0, true); if (!s || !path_from_url(s)) { free(s); return 0x80070057u; } *P(u64, 1) = task_str(s, true); free(s); return 0; }
AW(UrlGetPart) { // 1 scheme, 2 host, 3 user, 4 password, 5 port, 6 query
    char *s = txt(c, 0, w), *t; size_t n = s ? url_scheme(s) : 0; u32 part = U32(3); if (!n || !P(u32, 2)) { free(s); return 0x80070057u; } char *a = strndup(s + n + (s[n + 1] == '/' && s[n + 2] == '/' ? 3 : 1), url_path(s) > n + 3 ? url_path(s) - n - 3 : 0), *at = strrchr(a, '@'), *host = at ? at + 1 : a, *port = strchr(host[0] == '[' ? strchr(host, ']') ? strchr(host, ']') : host : host, ':');
    char b[2048] = ""; if (part == 1) snprintf(b, sizeof b, "%.*s", (int)n, s); else if (part == 2) snprintf(b, sizeof b, "%.*s", port ? (int)(port - host) : (int)strlen(host), host); else if (part == 5) snprintf(b, sizeof b, "%s", port ? port + 1 : ""); else if (part == 6) { t = strchr(s, '?'); snprintf(b, sizeof b, "%.*s", t ? (int)strcspn(t + 1, "#") : 0, t ? t + 1 : ""); } else if (at) { *at = 0; t = strchr(a, ':'); if (part == 3) snprintf(b, sizeof b, "%.*s", t ? (int)(t - a) : (int)strlen(a), a); else if (t) snprintf(b, sizeof b, "%s", t + 1); }
    if (U32(4) & 1 && part != 1 && *b) { char x[2300]; snprintf(x, sizeof x, "%.*s:%s", (int)n, s, b); snprintf(b, sizeof b, "%.2047s", x); } u64 r = *b ? hr_out(P(void, 1), P(u32, 2), b, w) : (P(void, 1) && *P(u32, 2) ? (w ? (void)(*P(u16, 1) = 0) : (void)(*P(char, 1) = 0), *P(u32, 2) = 0, 1) : 1); free(a); free(s); return r;
}
AW(UrlApplyScheme) { char *s = txt(c, 0, w), t[PMAX]; u32 fl = U32(3); if (!s || !P(u32, 2)) { free(s); return 0x80070057u; } if (url_scheme(s) && !(fl & 8)) { free(s); return 1; } const char *pre = !strncasecmp(s, "ftp.", 4) ? "ftp://" : s[0] && s[1] == ':' ? "file:///" : fl & 1 || (fl & 2 && strchr(s, '.')) ? "http://" : NULL; if (!pre) { free(s); return 1; } snprintf(t, sizeof t, "%s%s", pre, s); free(s); return hr_out(P(void, 1), P(u32, 2), t, w); }
static void hash_bytes(const u8 *s, u32 n, u8 *o, u32 m) { for (u32 i = 0; i < m; i++) o[i] = (u8)i; for (u32 k = 0; k < n; k++) for (u32 i = 0; i < m; i++) { u8 x = (u8)(s[k] ^ o[i]); o[i] = (u8)(x * 167 + 13 + i); } }
F(HashData) { if (!arg(c, 0) || !arg(c, 2)) return 0x80070057u; hash_bytes(P(u8, 0), U32(1), P(u8, 2), U32(3)); return 0; }
AW(UrlHash) { char *s = txt(c, 0, w); if (!s || !P(void, 1)) { free(s); return 0x80070057u; } hash_bytes((u8 *)s, (u32)strlen(s), P(u8, 1), U32(2)); free(s); return 0; }

// ======== shlwapi: registry, luồng, màu, COM ========

#define ADV(name, ...) win_call(c, "advapi32", name, (int)(sizeof((u64[]){ __VA_ARGS__ }) / 8), (u64[]){ __VA_ARGS__ })
AW(SHRegGetValue) { return w ? ADV("RegGetValueW", arg(c, 0), arg(c, 1), arg(c, 2), U32(3), arg(c, 4), arg(c, 5), arg(c, 6)) : ADV("RegGetValueA", arg(c, 0), arg(c, 1), arg(c, 2), U32(3), arg(c, 4), arg(c, 5), arg(c, 6)); }
AW(SHRegGetPath) { u32 n = w ? 520 : 260; return w ? ADV("RegGetValueW", arg(c, 0), arg(c, 1), arg(c, 2), 6, 0, arg(c, 3), (u64)&n) : ADV("RegGetValueA", arg(c, 0), arg(c, 1), arg(c, 2), 6, 0, arg(c, 3), (u64)&n); }
AW(SHRegSetPath) { u32 n = (u32)(glen(P(void, 3), w) + 1) * (w ? 2 : 1); return win_call(c, "shlwapi", w ? "SHSetValueW" : "SHSetValueA", 6, (u64[]){ arg(c, 0), arg(c, 1), arg(c, 2), 2, arg(c, 3), n }); }
AW(SHRegGetUSValue) { // (khóa, giá trị, *kiểu, ra, *n, bỏ HKCU, mặc định, n): HKCU rồi HKLM
    u32 *n = P(u32, 4), cap = n ? *n : 0; u64 r = 2; const char *fn = w ? "RegGetValueW" : "RegGetValueA"; if (!U32(5)) r = ADV(fn, 0x80000001u, arg(c, 0), arg(c, 1), 0x1000ffff, arg(c, 2), arg(c, 3), (u64)n); if (r) { if (n) *n = cap; r = ADV(fn, 0x80000002u, arg(c, 0), arg(c, 1), 0x1000ffff, arg(c, 2), arg(c, 3), (u64)n); }
    if (r && arg(c, 6) && U32(7) && U32(7) <= cap) { memcpy(P(void, 3), P(void, 6), U32(7)); *n = U32(7); r = 0; } return r;
}
AW(SHRegGetBoolUSValue) { char t[32]; u32 n = sizeof t, type = 0; const char *fn = w ? "RegGetValueW" : "RegGetValueA"; u64 r = 2; if (!U32(2)) r = ADV(fn, 0x80000001u, arg(c, 0), arg(c, 1), 0xffff, (u64)&type, (u64)t, (u64)&n); if (r) { n = sizeof t; r = ADV(fn, 0x80000002u, arg(c, 0), arg(c, 1), 0xffff, (u64)&type, (u64)t, (u64)&n); } if (r) return U32(3); if (type == 4 || type == 3) return *(u32 *)(void *)t != 0; u16 ch = w ? *(u16 *)(void *)t : (u8)*t; ch = fold(ch); return ch == 'y' || ch == 't' || ch == '1' ? 1 : ch == 'n' || ch == 'f' || ch == '0' ? 0 : U32(3); }
AW(SHEnumKeyEx) { return w ? ADV("RegEnumKeyExW", arg(c, 0), U32(1), arg(c, 2), arg(c, 3), 0, 0, 0, 0) : ADV("RegEnumKeyExA", arg(c, 0), U32(1), arg(c, 2), arg(c, 3), 0, 0, 0, 0); }
AW(SHEnumValue) { return w ? ADV("RegEnumValueW", arg(c, 0), U32(1), arg(c, 2), arg(c, 3), 0, arg(c, 4), arg(c, 5), arg(c, 6)) : ADV("RegEnumValueA", arg(c, 0), U32(1), arg(c, 2), arg(c, 3), 0, arg(c, 4), arg(c, 5), arg(c, 6)); }
AW(SHQueryInfoKey) { (void)w; return ADV("RegQueryInfoKeyW", arg(c, 0), 0, 0, 0, arg(c, 1), arg(c, 2), 0, arg(c, 3), arg(c, 4), 0, 0, 0); }
AW(SHCopyKey) { u64 k = 0, r; r = w ? ADV("RegOpenKeyExW", arg(c, 0), arg(c, 1), 0, 0x20019, (u64)&k) : ADV("RegOpenKeyExA", arg(c, 0), arg(c, 1), 0, 0x20019, (u64)&k); if (r) return r; r = ADV("RegCopyTreeW", k, 0, arg(c, 2)); ADV("RegCloseKey", k); return r; }
F(SHRegDuplicateHKey) { u64 k = 0; ADV("RegOpenKeyExW", arg(c, 0), 0, 0, 0xF003F, (u64)&k); return k; }
F(SHRegGetIntW) { u16 t[32] = { 0 }; char b[64]; u32 n = 62; if (ADV("RegGetValueW", arg(c, 0), 0, arg(c, 1), 2, 0, (u64)t, (u64)&n)) return U32(2); w2a(t, -1, b, sizeof b); return (u32)atoi(b); }
static __thread u64 thread_ref;
F(SHSetThreadRef) { thread_ref = arg(c, 0); return 0; }
F(SHGetThreadRef) { *P(u64, 0) = thread_ref; if (!thread_ref) return 0x80004002u; guest_call(c, (*(u64 **)thread_ref)[1], 1, &thread_ref); return 0; }
F(SHCreateThread) { u64 h = WIN("CreateThread", 0, 0, arg(c, 0), arg(c, 1), 0, 0); if (!h) return 0; handle_close(h); return 1; }
F(SHCreateThreadWithHandle) { u64 h = WIN("CreateThread", 0, 0, arg(c, 0), arg(c, 1), 0, 0); if (!h) return 0; if (P(u64, 4)) *P(u64, 4) = h; else handle_close(h); return 1; }
F(IsOS) { u32 k = U32(0); return k <= 3 || k == 5 || k == 7 || k == 8 || k == 13 || k == 14 || k == 18 || k == 19; } // Windows và NT nói chung, bản máy trạm
F(SHIsLowMemoryMachine) { return 0; }
F(GUIDFromStringW) { UStr u = { 0 }; if (!arg(c, 0)) return 0; u.len = (u16)(wlen(P(u16, 0)) * 2); u.buf = arg(c, 0); return !win_call(c, "ntdll", "RtlGUIDFromString", 2, (u64[]){ (u64)&u, arg(c, 1) }); }
F(QISearch) { // (this, bảng {iid, lệch}, riid, *ra)
    struct { const u8 *iid; i32 off, pad; } *t = P(void, 1); static const u8 unk[16] = { [8] = 0xC0, [15] = 0x46 }; u64 *o = P(u64, 3), p = 0; if (!o) return 0x80004003u; *o = 0; for (int i = 0; t[i].iid; i++) if (!memcmp(t[i].iid, P(void, 2), 16)) { p = arg(c, 0) + (u64)(i64)t[i].off; break; } if (!p && !memcmp(P(void, 2), unk, 16) && t[0].iid) p = arg(c, 0) + (u64)(i64)t[0].off; if (!p) return 0x80004002u; guest_call(c, (*(u64 **)p)[1], 1, &p); *o = p; return 0;
}
F(IUnknown_AtomicRelease) { u64 *p = P(u64, 0); u64 o = p ? __atomic_exchange_n(p, 0, __ATOMIC_SEQ_CST) : 0; if (o) guest_call(c, (*(u64 **)o)[2], 1, &o); return 0; }
F(IUnknown_Set) { u64 *p = P(u64, 0), o = *p, n = arg(c, 1); if (n) guest_call(c, (*(u64 **)n)[1], 1, &n); *p = n; if (o) guest_call(c, (*(u64 **)o)[2], 1, &o); return 0; }
F(IUnknown_GetSite) { if (P(u64, 2)) *P(u64, 2) = 0; return 0x80004002u; }
F(IUnknown_SetSite) { return 0x80004002u; }
F(IUnknown_QueryService) { if (P(u64, 3)) *P(u64, 3) = 0; return 0x80004002u; }
F(ConnectToConnectionPoint) { if (P(u64, 4)) *P(u64, 4) = 0; return 0x80004002u; }
F(ColorHLSToRGB) { double h = (U32(0) & 0xffff) / 240.0, l = (U32(1) & 0xffff) / 240.0, s = (U32(2) & 0xffff) / 240.0, q = l <= 0.5 ? l * (1 + s) : l + s - l * s, p = 2 * l - q; u32 v = 0; for (int i = 0; i < 3; i++) { double t = h + (1 - i) / 3.0; t -= floor(t); double x = s == 0 ? l : t < 1 / 6.0 ? p + (q - p) * 6 * t : t < 0.5 ? q : t < 2 / 3.0 ? p + (q - p) * (2 / 3.0 - t) * 6 : p; v |= (u32)(x * 255 + 0.5) << (8 * i); } return v; }
F(ColorRGBToHLS) { u32 v = U32(0); double r = (v & 255) / 255.0, g = (v >> 8 & 255) / 255.0, b = (v >> 16 & 255) / 255.0, mx = fmax(r, fmax(g, b)), mn = fmin(r, fmin(g, b)), l = (mx + mn) / 2, s = 0, h = 2 / 3.0, d = mx - mn; if (d > 0) { s = l <= 0.5 ? d / (mx + mn) : d / (2 - mx - mn); h = mx == r ? (g - b) / d : mx == g ? 2 + (b - r) / d : 4 + (r - g) / d; h /= 6; if (h < 0) h += 1; } *P(u16, 1) = (u16)(h * 240 + 0.5); *P(u16, 2) = (u16)(l * 240 + 0.5); *P(u16, 3) = (u16)(s * 240 + 0.5); return 0; }
F(DllGetVersion) { u32 *v = P(u32, 0); if (v[0] < 20) return 0x80070057u; v[1] = 10; v[2] = 0; v[3] = WIN_FILE_BUILD; v[4] = 2; return 0; }
static u64 assoc_text(Cpu *c, u32 what, const char *a, void *out, u32 *n, bool w) { // 1 lệnh, 2 tệp chạy, 3 tên loại, 4 tên thân thiện
    char k[600], id[300]; snprintf(k, sizeof k, "0 %.250s", a); char *cls = a[0] == '.' ? reg_text(k, NULL) : NULL, *v = NULL; snprintf(id, sizeof id, "%s", cls ? cls : a); free(cls);
    if (what == 1 || what == 2) { snprintf(k, sizeof k, "0 %s\\shell\\open\\command", id); v = reg_text(k, NULL); if (v && what == 2) { char *t = v; if (*t == '"') { t++; t[strcspn(t, "\"")] = 0; } else t[strcspn(t, " ")] = 0; memmove(v, t, strlen(t) + 1); } } else if (what == 3) { snprintf(k, sizeof k, "0 %s", id); v = reg_text(k, NULL); }
    (void)c; if (!v) return 0x80070483u; u64 r = hr_out(out, n, v, w); free(v); return r == 0x80004003u && !out ? 1 : r;
}
AW(AssocQueryString) { STR(a, 2); return a && P(u32, 5) ? assoc_text(c, U32(1), a, P(void, 4), P(u32, 5), w) : 0x80070057u; }
F(AssocIsDangerous) { bool w = true; STR(a, 0); static const char *const bad[] = { ".exe", ".bat", ".cmd", ".com", ".scr", ".msi", ".vbs", ".js", ".lnk", ".reg", ".ps1" }; for (int i = 0; a && i < 11; i++) if (!cmpi(a, bad[i])) return 1; return 0; }

// ======== shell32 ========

// Danh sách định danh của riêng engine: một mục chứa nguyên đường dẫn UTF-16, rồi mục rỗng
static u64 pidl_new(const char *path) { char f[PMAX]; if (!path_full(path, f, sizeof f)) return 0; u32 n = (u32)a2w(f, -1, NULL, 0) * 2 + 2; u8 *p = heap_alloc(&proc_heap, n + 8, true); u16 cb = (u16)(n + 6); memcpy(p, &cb, 2); memcpy(p + 2, "VGPD", 4); u16 *t = a2w_dup(f); memcpy(p + 6, t, n); free(t); return (u64)p; }
static bool pidl_path(const u8 *p, char *o, size_t cap) { u16 cb; if (!p) return false; memcpy(&cb, p, 2); if (!cb) { snprintf(o, cap, "C:\\Users\\vigil\\Desktop"); return true; } for (u16 nb; cb >= 2; p += cb, cb = nb) { memcpy(&nb, p + cb, 2); if (!nb) break; } /* mục cuối mang đường dẫn đầy đủ */ if (cb < 8 || memcmp(p + 2, "VGPD", 4)) return false; u16 *t = malloc(cb); memcpy(t, p + 6, cb - 6u); t[(cb - 6) / 2 - 1] = 0; w2a(t, -1, o, cap); free(t); return true; }
static u32 pidl_size(const u8 *p) { u32 n = 0; u16 cb; if (!p) return 0; while (memcpy(&cb, p + n, 2), cb) n += cb; return n + 2; }
AW(ILCreateFromPath) { STR(p, 0); return p ? pidl_new(p) : 0; }
F(SHSimpleIDListFromPath) { bool w = true; STR(p, 0); return p ? pidl_new(p) : 0; }
F(ILFree) { if (arg(c, 0)) heap_free(&proc_heap, P(void, 0)); return 0; }
F(ILGetSize) { return pidl_size(P(u8, 0)); }
F(ILClone) { u32 n = pidl_size(P(u8, 0)); if (!n) return 0; void *o = heap_alloc(&proc_heap, n, false); memcpy(o, P(void, 0), n); return (u64)o; }
F(ILIsEqual) { u32 n = pidl_size(P(u8, 0)); return n == pidl_size(P(u8, 1)) && !memcmp(P(void, 0), P(void, 1), n); }
F(ILFindLastID) { u8 *p = P(u8, 0), *last = p; u16 cb; if (!p) return 0; while (memcpy(&cb, p, 2), cb) { last = p; p += cb; } return (u64)last; }
F(ILGetNext) { u8 *p = P(u8, 0); u16 cb; if (!p) return 0; memcpy(&cb, p, 2); return cb ? (u64)p + cb : 0; }
F(SHAlloc) { return (u64)heap_alloc(&proc_heap, arg(c, 0), false); }
F(SHFree) { if (arg(c, 0)) heap_free(&proc_heap, P(void, 0)); return 0; }
AW(SHGetPathFromIDList) { char t[PMAX]; if (!pidl_path(P(u8, 0), t, sizeof t)) return 0; put_back(c, 1, t, w); return 1; }
F(SHGetPathFromIDListEx) { char t[PMAX]; if (!pidl_path(P(u8, 0), t, sizeof t)) return 0; str_out(P(void, 1), U32(2), t, true); return 1; }
F(SHGetSpecialFolderLocation) { int i = folder_csidl(U32(1)); char t[PMAX]; if (!P(u64, 2)) return 0x80070057u; *P(u64, 2) = 0; if (i < 0) return 0x80070057u; folder_path(i, t, sizeof t); *P(u64, 2) = pidl_new(t); return 0; }
F(SHGetFolderLocation) { int i = folder_csidl(U32(1)); char t[PMAX]; if (!P(u64, 4)) return 0x80070057u; *P(u64, 4) = 0; if (i < 0) return 0x80070057u; folder_path(i, t, sizeof t); *P(u64, 4) = pidl_new(t); return 0; }
static int folder_id(const u32 *g) { for (size_t i = 0; i < sizeof folders / sizeof *folders; i++) if (folders[i].id == g[0]) return (int)i; return -1; }
F(SHGetKnownFolderIDList) { int i = folder_id(P(u32, 0)); char t[PMAX]; *P(u64, 3) = 0; if (i < 0) return 0x80070002u; folder_path(i, t, sizeof t); *P(u64, 3) = pidl_new(t); return 0; }
F(SHGetFolderPathEx) { int i = folder_id(P(u32, 0)); char t[PMAX]; if (i < 0) return 0x80070002u; folder_path(i, t, sizeof t); str_out(P(void, 3), U32(4), t, true); return 0; }
F(SHParseDisplayName) { bool w = true; STR(p, 0); char h[PMAX]; if (!P(u64, 2)) return 0x80070057u; *P(u64, 2) = 0; if (!p || !path_host(p, h, sizeof h) || access(h, F_OK)) return 0x80070002u; *P(u64, 2) = pidl_new(p); if (P(u32, 4)) *P(u32, 4) = 0; return 0; }
AW(SHGetFolderPathAndSubDir) { int i = folder_csidl(U32(1)); char t[PMAX], f[PMAX * 2], h[PMAX]; STR(sub, 4); struct stat st; if (i < 0) return 0x80070057u; folder_path(i, t, sizeof t); snprintf(f, sizeof f, "%s%s%s", t, sub && *sub ? "\\" : "", sub ? sub : ""); if (!path_host(f, h, sizeof h)) return 0x80070003u; if (stat(h, &st)) { if (!(U32(1) & 0x8000)) return 0x80070003u; mkdirs(h); } put_back(c, 5, f, w); return 0; }
// Mở tệp: chạy được EXE, .bat, .cmd và lối tắt .lnk trỏ tới chúng. Kiểu tài liệu và URL thì báo không có chương trình nhận
static u32 shell_run(Cpu *c, const char *file, const char *args, const char *dir, int show, u64 *process) {
    char f[PMAX], h[PMAX], line[8192], *t = env_expand(file), *key = NULL; struct stat st; size_t n = strlen(t); bool found = false; if (process) *process = 0;
    if (n > 1 && *t == '"' && t[n - 1] == '"') { t[n - 1] = 0; memmove(t, t + 1, n - 1); }
    if (url_scheme(t) && scheme_id(t, url_scheme(t)) != 9) { free(t); return 1155; }
    if (url_scheme(t)) path_from_url(t);
    if (dir && *dir && !strpbrk(t, ":") && *t != '\\') { snprintf(f, sizeof f, "%s\\%s", dir, t); found = path_host(f, h, sizeof h) && !stat(h, &st); }
    if (!found) { snprintf(f, sizeof f, "%s", t); found = path_host(f, h, sizeof h) && !stat(h, &st); }
    if (!found && !strrchr(t, '.')) { snprintf(f, sizeof f, "%s.exe", t); found = path_host(f, h, sizeof h) && !stat(h, &st); }
    if (!found && !strpbrk(t, "\\/:")) { char k[600]; snprintf(k, sizeof k, "2 SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\App Paths\\%.300s%s", t, strrchr(t, '.') ? "" : ".exe"); if ((key = reg_text(k, NULL))) { snprintf(f, sizeof f, "%s", key); found = path_host(f, h, sizeof h) && !stat(h, &st); } free(key); }
    bool bare = !found && !strpbrk(t, "\\/:"); free(t);
    if (!found && !bare) return 2;
    if (found && S_ISDIR(st.st_mode)) return 1155;
    const char *x = strrchr(f, '.'); if (found && x && !cmpi(x, ".lnk")) { // đọc lối tắt bằng chính IShellLink
        u32 clsid[4] = { 0x21401, 0, 0xC0, 0x46000000 }, iid[4] = { 0x10B, 0, 0xC0, 0x46000000 }, iw[4] = { 0x214F9, 0, 0xC0, 0x46000000 }; u64 pf = 0, lk = 0; u16 *wf = a2w_dup(f), b[2048], a2[2048], d[2048]; u32 e = 1155;
        if (!win_call(c, "ole32", "CoCreateInstance", 5, (u64[]){ (u64)clsid, 0, 1, (u64)iid, (u64)&pf }) && !(u32)guest_call(c, (*(u64 **)pf)[5], 3, (u64[]){ pf, (u64)wf, 0 }) && !(u32)guest_call(c, (*(u64 **)pf)[0], 3, (u64[]){ pf, (u64)iw, (u64)&lk })) { guest_call(c, (*(u64 **)lk)[3], 5, (u64[]){ lk, (u64)b, 2048, 0, 0 }); guest_call(c, (*(u64 **)lk)[10], 3, (u64[]){ lk, (u64)a2, 2048 }); guest_call(c, (*(u64 **)lk)[8], 3, (u64[]){ lk, (u64)d, 2048 }); char *tp = w2a_dup(b, -1), *ta = w2a_dup(a2, -1), *td = w2a_dup(d, -1), all[8192]; snprintf(all, sizeof all, "%s%s%s", ta, args && *args ? " " : "", args ? args : ""); const char *tx = strrchr(tp, '.'); e = tx && !cmpi(tx, ".lnk") ? 1155 : shell_run(c, tp, all, *td ? td : dir, show, process); free(tp); free(ta); free(td); }
        if (lk) guest_call(c, (*(u64 **)lk)[2], 1, &lk);
        if (pf) guest_call(c, (*(u64 **)pf)[2], 1, &pf);
        free(wf); return e;
    }
    if (found && x && !cmpi(x, ".msi")) {
        if (snprintf(line, sizeof line, "msiexec /i \"%s\" %s", f, args ? args : "") >= (int)sizeof line) return 206;
        return proc_run(NULL, line, dir && *dir ? dir : NULL, show, false, NULL, process);
    }
    if (found && x && cmpi(x, ".exe") && cmpi(x, ".bat") && cmpi(x, ".cmd") && cmpi(x, ".com") && cmpi(x, ".scr")) return 1155;
    snprintf(line, sizeof line, "\"%s\"%s%s", f, args && *args ? " " : "", args ? args : ""); return proc_run(NULL, line, dir && *dir ? dir : NULL, show, false, NULL, process);
}
static u64 se_code(u32 e) { return !e ? 42 : e == 2 || e == 3 || e == 5 || e == 8 || e == 11 ? e : e == 1155 ? 31 : e == 193 || e == 216 ? 11 : 5; }
AW(ShellExecute) { char *f = txt(c, 2, w), *a = txt(c, 3, w), *d = txt(c, 4, w); u32 e = f ? shell_run(c, f, a, d, I32(5), NULL) : 2; if (e) { log_api("ShellExecute %s: lỗi %u", f ? f : "", e); set_err(c, e); } free(f); free(a); free(d); return se_code(e); }
AW(ShellExecuteEx) {
    u8 *i = P(u8, 0); u64 *q = (u64 *)i, h = 0; if (!i || *(u32 *)i < 112) return fail(c, 87); u32 fl = *(u32 *)(i + 4); char *f = q[3] ? w ? w2a_dup((u16 *)q[3], -1) : strdup((char *)q[3]) : NULL, *a = q[4] ? w ? w2a_dup((u16 *)q[4], -1) : strdup((char *)q[4]) : NULL, *d = q[5] ? w ? w2a_dup((u16 *)q[5], -1) : strdup((char *)q[5]) : NULL;
    if (!f && fl & 4 && q[8]) { char t[PMAX]; if (pidl_path((u8 *)q[8], t, sizeof t)) f = strdup(t); }
    u32 e = f ? shell_run(c, f, a, d, *(i32 *)(i + 48), &h) : 2; q[7] = se_code(e); q[13] = 0; if (e) log_api("ShellExecuteEx %s: lỗi %u", f ? f : "", e); else if (fl & 0x40) q[13] = h; else if (h) handle_close(h); free(f); free(a); free(d); return e ? fail(c, e) : 1;
}
static u64 sh_file_info(Cpu *c, bool w) { // SHFILEINFO: hIcon, iIcon, thuộc tính, tên 260, loại 80
    u32 fl = U32(4), cap = U32(3); u8 *o = P(u8, 2); char p[PMAX], h[PMAX]; struct stat st; bool have = false, dir; if (fl & 8) { if (!pidl_path(P(u8, 0), p, sizeof p)) return 0; } else { char *t = txt(c, 0, w); if (!t) return 0; snprintf(p, sizeof p, "%s", t); free(t); }
    if (fl & 0x10) dir = U32(1) & 0x10; else { have = path_host(p, h, sizeof h) && !stat(h, &st); if (!have) return 0; dir = S_ISDIR(st.st_mode); }
    if (fl & 0x2000) { u32 sub = 0; return !dir && have && !pe_probe(h, &sub) ? sub == 3 ? 0x4550 : 0x0A00u << 16 | 0x4550 : 0; } // SHGFI_EXETYPE
    if (!o || cap < (w ? 696u : 360u)) return fl & ~0x4010u ? 0 : 1;
    memset(o, 0, w ? 696 : 360); size_t n = strlen(p); while (n > 3 && p[n - 1] == '\\') p[--n] = 0; const char *name = strrchr(p, '\\'); name = name && name[1] ? name + 1 : p; const char *x = strrchr(name, '.');
    if (fl & 0x800) *(u32 *)(o + 12) = dir ? 0x70000177u | 0x20000000u : 0x40400177u;
    if (fl & 0x200) str_out(o + 16, 260, name, w);
    if (fl & 0x400) { char t[80]; if (dir) strcpy(t, "File folder"); else if (x && !cmpi(x, ".exe")) strcpy(t, "Application"); else if (x && x[1]) { snprintf(t, sizeof t, "%.60s File", x + 1); for (char *q = t; *q && *q != ' '; q++) if (*q >= 'a' && *q <= 'z') *q -= 32; } else strcpy(t, "File"); str_out(o + 16 + 260 * (w ? 2 : 1), 80, t, w); }
    return fl & 0x5100 && !(fl & 0xE00) ? 0 : 1; // không có biểu tượng để đưa
}
AW(SHGetFileInfo) { return sh_file_info(c, w); }
static u32 sh_op_one(u32 op, const char *from, const char *to, u32 fl) { char h[PMAX]; struct stat st; if (op == 3) { if (!path_host(from, h, sizeof h) || lstat(h, &st)) return 2; return fs_delete(from, S_ISDIR(st.st_mode), S_ISDIR(st.st_mode)); } return op == 2 ? fs_copy_tree(from, to) : fs_move(from, to, op == 4 || fl & 1); }
AW(SHFileOperation) { // {hwnd, việc, từ, tới, cờ, bị hủy, ánh xạ, tiêu đề}
    u8 *s = P(u8, 0); u32 op = *(u32 *)(s + 8), fl = *(u16 *)(s + 32), e = 0; u64 a, b; memcpy(&a, s + 16, 8); memcpy(&b, s + 24, 8); *(u32 *)(s + 36) = 0; if (op < 1 || op > 4 || !a || (op != 3 && !b)) return 0x7C; bool multi = fl & 1; char *to = b ? w ? w2a_dup((u16 *)b, -1) : strdup((char *)b) : NULL;
    for (; G(a, 0) && !e; a = AT(a, glen((void *)a, w) + 1)) {
        char *f = w ? w2a_dup((u16 *)a, -1) : strdup((char *)a), *sl = strrchr(f, '\\'), *pat = sl ? sl + 1 : f;
        if (strpbrk(pat, "*?")) { char d[PMAX], h[PMAX], p[PMAX * 2]; int n = 0; snprintf(d, sizeof d, "%.*s", sl ? (int)(sl - f) : 1, sl ? f : "."); if (!path_host(d, h, sizeof h)) e = 3; char **v = e ? NULL : dir_list(h, pat, false, &n); for (int i = 0; i < n && !e; i++) { snprintf(p, sizeof p, "%s\\%s", d, v[i]); e = sh_op_one(op, p, to, fl); } if (v) names_free(v, n); }
        else e = sh_op_one(op, f, to, fl);
        free(f); if (multi && b) { b = AT(b, glen((void *)b, w) + 1); if (G(b, 0)) { free(to); to = w ? w2a_dup((u16 *)b, -1) : strdup((char *)b); } }
    }
    free(to); return e;
}
AW(SHEmptyRecycleBin) { (void)w; (void)c; return 0x8000FFFFu; } // thùng rác luôn trống
AW(SHQueryRecycleBin) { (void)w; u8 *o = P(u8, 1); if (!o || *(u32 *)o < 24) return 0x80070057u; memset(o + 8, 0, 16); return 0; }
AW(SHGetDiskFreeSpaceEx) { return w ? WIN("GetDiskFreeSpaceExW", arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3)) : WIN("GetDiskFreeSpaceExA", arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3)); }
F(SHAddToRecentDocs) { return 0; }
F(SHQueryUserNotificationState) { *P(u32, 0) = 5; return 0; }
F(SHTestTokenMembership) { u32 rid = U32(1); return rid == 544 || rid == 545; }
F(SHGetSetSettings) { return 0; }
F(SHGetSettings) { return 0; }
F(SHRestricted) { return 0; }
F(SHSetLocalizedName) { return 0x80004001u; }
static u16 app_model[130];
F(SetCurrentProcessExplicitAppUserModelID) { if (!arg(c, 0) || wlen(P(u16, 0)) > 128) return 0x80070057u; memcpy(app_model, P(void, 0), (wlen(P(u16, 0)) + 1) * 2); return 0; }
F(GetCurrentProcessExplicitAppUserModelID) { if (!app_model[0]) { *P(u64, 0) = 0; return 0x80004005u; } size_t n = (wlen(app_model) + 1) * 2; void *p = heap_alloc(&proc_heap, n, false); memcpy(p, app_model, n); *P(u64, 0) = (u64)p; return 0; }
AW(FindExecutable) { char *f = txt(c, 0, w), h[PMAX]; const char *x = f ? strrchr(f, '.') : NULL; u64 r = 2; if (f && path_host(f, h, sizeof h) && !access(h, F_OK)) { r = 31; if (x && !cmpi(x, ".exe")) { char p[PMAX]; path_full(f, p, sizeof p); put_back(c, 2, p, w); r = 33; } } free(f); return r; }
AW(DoEnvironmentSubst) { char *s = txt(c, 0, w), *e = env_expand(s ? s : ""); u32 cap = U32(1), n = (u32)strlen(e) + 1; bool ok = n <= cap; if (ok) str_out(P(void, 0), cap, e, w); free(s); free(e); return ok ? 1u << 16 | n : cap; }

// ======== userenv ========

static u64 profile_out(Cpu *c, int i, const char *s, bool w) { u32 *n = P(u32, i + 1), need = (u32)strlen(s) + 1, cap; if (!n) return fail(c, E_PARAM); cap = *n; *n = need; if (!arg(c, i) || cap < need) return fail(c, E_SMALLBUF); str_out(P(void, i), cap, s, w); return 1; }
AW(GetUserProfileDirectory) { return profile_out(c, 1, "C:\\Users\\vigil", w); }
AW(GetProfilesDirectory) { return profile_out(c, 0, "C:\\Users", w); }
AW(GetAllUsersProfileDirectory) { return profile_out(c, 0, "C:\\ProgramData", w); }
AW(GetDefaultUserProfileDirectory) { return profile_out(c, 0, "C:\\Users\\Default", w); }
F(GetProfileType) { *P(u32, 0) = 0; return 1; }
AW(LoadUserProfile) { (void)w; u8 *p = P(u8, 1); if (!p) return fail(c, E_PARAM); *(u64 *)(p + 48) = 0x80000001u; return 1; }
F(UnloadUserProfile) { return 1; }
F(CreateEnvironmentBlock) { u64 e = WIN("GetEnvironmentStringsW", 0); if (!e || !P(u64, 0)) return 0; *P(u64, 0) = e; return 1; }
F(DestroyEnvironmentBlock) { return WIN("FreeEnvironmentStringsW", arg(c, 0)); }
AW(ExpandEnvironmentStringsForUser) { u32 n = (u32)(w ? WIN("ExpandEnvironmentStringsW", arg(c, 1), arg(c, 2), U32(3)) : WIN("ExpandEnvironmentStringsA", arg(c, 1), arg(c, 2), U32(3))); return n && n <= U32(3) ? 1 : fail(c, E_SMALLBUF); }
F(CreateAppContainerProfile) { if (P(u64, 5)) *P(u64, 5) = 0; return 0x80004001u; }
F(DeriveAppContainerSidFromAppContainerName) { if (P(u64, 1)) *P(u64, 1) = 0; return 0x80004001u; }
F(DeleteAppContainerProfile) { return 0x80004001u; }

// ======== wtsapi32: một phiên, đang ở màn hình chính ========

AW(WTSEnumerateSessions) { const char *nm = "Console"; size_t z = (strlen(nm) + 1) * (w ? 2 : 1); u8 *b = heap_alloc(&proc_heap, 24 + z, true); *(u32 *)b = 1; *(u64 *)(void *)(b + 8) = (u64)b + 24; if (w) a2w(nm, -1, (u16 *)(void *)(b + 24), 8); else strcpy((char *)b + 24, nm); *P(u64, 3) = (u64)b; *P(u32, 4) = 1; return 1; }
AW(WTSQuerySessionInformation) { // (máy, phiên, loại, *ra, *n)
    u32 cls = U32(2); const char *s = cls == 5 ? "vigil" : cls == 7 ? "VIGIL" : cls == 6 ? "Console" : cls == 1 || cls == 2 || cls == 10 || cls == 11 || cls == 0 ? "" : NULL; if (U32(1) != 1 && U32(1) != ~0u) return fail(c, 7022);
    if (s) { *P(u64, 3) = task_str(s, w); *P(u32, 4) = (u32)(strlen(s) + 1) * (w ? 2 : 1); return 1; }
    u32 v = cls == 4 ? 1 : 0, n = cls == 16 ? 2 : 4; if (cls != 4 && cls != 8 && cls != 16 && cls != 28 && cls != 29) return fail(c, E_NOTSUPPORTED); u8 *b = heap_alloc(&proc_heap, 8, true); memcpy(b, &v, 4); *P(u64, 3) = (u64)b; *P(u32, 4) = n; return 1;
}
F(WTSFreeMemory) { if (arg(c, 0)) heap_free(&proc_heap, P(void, 0)); return 0; }
F(WTSRegisterSessionNotification) { return 1; }
F(WTSRegisterSessionNotificationEx) { return 1; }
F(WTSUnRegisterSessionNotification) { return 1; }
F(WTSUnRegisterSessionNotificationEx) { return 1; }
F(WTSQueryUserToken) { return fail(c, 1314); }
AW(WTSOpenServer) { (void)w; return 0; }
F(WTSCloseServer) { return 0; }
F(WTSDisconnectSession) { return fail(c, E_ACCESS); }
F(WTSLogoffSession) { return fail(c, E_ACCESS); }
F(WTSTerminateProcess) { u64 h = WIN("OpenProcess", 1, 0, U32(1)); if (!h) return 0; u64 r = WIN("TerminateProcess", h, U32(2)); handle_close(h); return r; }
AW(WTSEnumerateProcesses) { WinProc *v = malloc(256 * sizeof *v); int n = proc_list(v, 256); size_t z = 0; for (int i = 0; i < n; i++) z += strlen(v[i].path) + 1; u8 *b = heap_alloc(&proc_heap, 24 * (u64)n + 2 * z + 2, true), *t = b + 24 * n; for (int i = 0; i < n; i++) { const char *s = strrchr(v[i].path, '\\'); s = s ? s + 1 : v[i].path; u32 *e = (u32 *)(void *)(b + 24 * i); e[0] = 1; e[1] = v[i].pid; *(u64 *)(void *)(e + 2) = (u64)t; size_t k = w ? a2w(s, -1, (u16 *)(void *)t, strlen(s) + 1) + 1 : strlen(s) + 1; if (!w) strcpy((char *)t, s); t += k * (w ? 2 : 1); } free(v); *P(u64, 3) = (u64)b; *P(u32, 4) = (u32)n; return 1; }

// ======== powrprof ========

static u32 cpu_mhz(void) { return VG_CPU_MHZ; }
F(CallNtPowerInformation) { // (mức, vào, n, ra, n)
    u32 l = U32(0), cap = U32(4); u8 *o = P(u8, 3), b[80] = { 0 }; u32 n;
    if (l == 11) { u32 k = (u32)cpu_count(); if (!o || cap < 24 * k) return NTS_SMALL; for (u32 i = 0; i < k; i++) { u32 mhz = cpu_mhz(), e[6] = { i, mhz, mhz, mhz, 1, 1 }; memcpy(o + 24 * i, e, 24); } return 0; }
    if (l == 4) { n = 76; b[18] = 0; } else if (l == 5) { n = 32; b[0] = 1; } else if (l == 14 || l == 15) { n = 8; } else if (l == 16) { n = 4; } else return 0xC00000BBu;
    if (!o || cap < n) return NTS_SMALL;
    memcpy(o, b, n); return 0;
}
F(GetPwrCapabilities) { memset(P(void, 0), 0, 76); return 1; }
static const u8 active_scheme[16] = {
    0x22,0x42,0x1b,0x38,0x94,0xf6,0xf0,0x41,0x96,0x85,0xff,0x5b,0xb2,0x60,0xdf,0x2e
};
F(PowerGetActiveScheme) {
    if (!arg(c,1)) return E_PARAM;
    u8 *p = heap_alloc(&proc_heap, sizeof active_scheme, false);
    if (!p) return E_MEMORY;
    memcpy(p, active_scheme, sizeof active_scheme);
    *P(u64,1) = (u64)p;
    return 0;
}
F(PowerSetActiveScheme) { return E_ACCESS; }
// Android provides a single screen inactivity setting for both power
// sources. Only expose an actual value, never invent a desktop power plan.
static u32 power_setting(Cpu *c, bool index) {
    static const u8 display[16] = {
        0x5f,0xb9,0x16,0x75,0x76,0xf7,0x64,0x44,0x8c,0x53,0x06,0x16,0x7f,0x40,0xcc,0x99
    };
    static const u8 idle[16] = {
        0x21,0xc0,0x0b,0x3c,0xa8,0xc8,0x07,0x4e,0xa9,0x73,0x6b,0x14,0xcb,0xcb,0x2b,0x7e
    };
    if (!arg(c,1) || !arg(c,3) || !arg(c,index ? 4 : 6)) return E_PARAM;
    if (arg(c,0) || memcmp(P(u8,1), active_scheme, 16) ||
        (arg(c,2) && memcmp(P(u8,2), display, 16)) || memcmp(P(u8,3), idle, 16))
        return E_NOFILE;
    const char *s = getenv("VIGIL_DISPLAY_IDLE_S");
    if (!s || !*s || strspn(s, "0123456789") != strlen(s)) return E_NOFILE;
    u64 v = strtoull(s, NULL, 10);
    if (v > UINT32_MAX) return E_NOFILE;
    u32 seconds = (u32)v;
    if (index) {
        memcpy(P(void,4), &seconds, sizeof seconds);
        return 0;
    }
    u32 supplied = *P(u32,6);
    *P(u32,6) = sizeof seconds;
    if (arg(c,4)) *P(u32,4) = 4; // REG_DWORD
    if (!arg(c,5)) return 0;
    if (supplied < sizeof seconds) return E_MOREDATA;
    memcpy(P(void,5), &seconds, sizeof seconds);
    return 0;
}
F(PowerReadACValueIndex) { return power_setting(c, true); }
F(PowerReadDCValueIndex) { return power_setting(c, true); }
F(PowerReadACValue) { return power_setting(c, false); }
F(PowerReadDCValue) { return power_setting(c, false); }
F(PowerWriteACValueIndex) { return 5; }
F(PowerWriteDCValueIndex) { return 5; }
F(PowerEnumerate) { return 259; }
F(PowerReadFriendlyName) { return 2; }
F(PowerSettingRegisterNotification) { *P(u64, 3) = 0x5057; return 0; }
F(PowerSettingUnregisterNotification) { return 0; }
F(PowerRegisterSuspendResumeNotification) { *P(u64, 2) = 0x5057; return 0; }
F(PowerUnregisterSuspendResumeNotification) { return 0; }
F(PowerRegisterForEffectivePowerModeNotifications) { return 0x80004001u; }
F(PowerUnregisterFromEffectivePowerModeNotifications) { return 0x80070006u; }
F(PowerDeterminePlatformRole) { return 1; }
F(PowerDeterminePlatformRoleEx) { return 1; }
F(GetActivePwrScheme) { *P(u32, 0) = 0; return 1; }
F(IsPwrHibernateAllowed) { return 0; }
F(IsPwrSuspendAllowed) { return 0; }
F(IsPwrShutdownAllowed) { return 0; }
F(SetSuspendState) { return fail(c, 1314); }

// ======== dbghelp: tìm tên theo bảng xuất, không có tệp PDB ========

static u32 sym_opts = 2;
F(SymInitializeW) { return 1; }
#define f_SymInitialize f_SymInitializeW
F(SymCleanup) { return 1; }
F(SymSetOptions) { return sym_opts = U32(0); }
F(SymGetOptions) { return sym_opts; }
F(SymSetSearchPathW) { return 1; }
#define f_SymSetSearchPath f_SymSetSearchPathW
F(SymRefreshModuleList) { return 1; }
F(SymLoadModuleExW) { return arg(c, 4); }
#define f_SymLoadModuleEx f_SymLoadModuleExW
#define f_SymLoadModule64 f_SymLoadModuleExW
F(SymUnloadModule64) { return 1; }
F(SymGetModuleBase64) { Module *m = module_at(arg(c, 1)); return m ? m->base : fail(c, 487); }
F(SymFunctionTableAccess64) { u64 base = 0; return WIN("RtlLookupFunctionEntry", arg(c, 1), (u64)&base, 0); }
F(SymGetModuleInfo64) { Module *m = module_at(arg(c, 1)); u32 *o = P(u32, 2); u32 size = o ? o[0] : 0; if (!m) return fail(c, 487); if (size < 584) return fail(c, E_PARAM); memset(o + 1, 0, size - 4); *(u64 *)(o + 2) = m->base; o[4] = (u32)m->size; o[7] = 0; o[8] = 6; char *t = (char *)(o + 9); snprintf(t, 32, "%.31s", m->name); snprintf(t + 32, 256, "%.255s", m->path); if (size > 36 + 32 + 512) snprintf(t + 288, 256, "%.255s", m->path); return 1; }
static const char *near_export(u64 at, u64 *base) { // hàm xuất đứng trước at gần nhất
    Module *m = module_at(at); u32 size = 0; u32 *e = m ? pe_dir(m, 0, &size) : NULL; if (!e || size < 40) return NULL; u32 names = e[6], fn = e[7], nm = e[8], od = e[9], rva = (u32)(at - m->base), best = 0; const char *hit = NULL; if ((u64)nm + 4ull * names > m->size || (u64)od + 2ull * names > m->size || (u64)fn + 4ull * e[5] > m->size) return NULL;
    const u8 *b = (const u8 *)m->base; for (u32 i = 0; i < names; i++) { u16 k; u32 f, n; memcpy(&k, b + od + 2 * i, 2); if (k >= e[5]) continue; memcpy(&f, b + fn + 4 * k, 4); memcpy(&n, b + nm + 4 * i, 4); if (f <= rva && f > best && n < m->size) { best = f; hit = (const char *)b + n; } } *base = m->base + best; return hit;
}
static u64 sym_put(Cpu *c, u64 at, u64 *disp, u8 *o, const char *n, u64 base, bool w) { (void)c; Module *m = module_at(at); size_t cap = *(u32 *)(o + 80), k = strlen(n); if (disp) *disp = at - base; *(u64 *)(o + 32) = m ? m->base : 0; *(u32 *)(o + 40) = 0x200; *(u64 *)(o + 56) = base; *(u32 *)(o + 72) = 5; *(u32 *)(o + 76) = (u32)k; if (cap) str_out(o + 84, (u32)cap, n, w); return 1; }
F(SymFromAddr) { u64 b; const char *n = near_export(arg(c, 1), &b); return n && P(u8, 3) ? sym_put(c, arg(c, 1), P(u64, 2), P(u8, 3), n, b, false) : fail(c, 487); }
F(SymFromAddrW) { u64 b; const char *n = near_export(arg(c, 1), &b); return n && P(u8, 3) ? sym_put(c, arg(c, 1), P(u64, 2), P(u8, 3), n, b, true) : fail(c, 487); }
F(SymGetSymFromAddr64) { u64 b; const char *n = near_export(arg(c, 1), &b); u8 *o = P(u8, 3); if (!n || !o) return fail(c, 487); if (P(u64, 2)) *P(u64, 2) = arg(c, 1) - b; *(u64 *)(o + 8) = b; snprintf((char *)o + 28, *(u32 *)(o + 24), "%s", n); return 1; }
F(SymGetLineFromAddr64) { return fail(c, 487); }
F(SymGetLineFromAddrW64) { return fail(c, 487); }
F(SymFromName) { // "module!tên" hoặc tên
    const char *q = P(char, 1), *bang = q ? strchr(q, '!') : NULL; char mod[64] = ""; if (!q || !P(u8, 2)) return fail(c, E_PARAM); if (bang) { snprintf(mod, sizeof mod, "%.*s", (int)(bang - q), q); q = bang + 1; }
    for (Module *m = modules; m; m = m->next) { size_t k = strlen(mod); if (k && (cmpin(m->name, mod, k) || (m->name[k] && m->name[k] != '.'))) continue; u64 at = module_proc(m, q, 0); if (at) return sym_put(c, at, NULL, P(u8, 2), q, at, false); }
    return fail(c, 126); }
F(SymEnumSymbols) { // (tiến trình, gốc module, mẫu, hàm gọi lại, tham số): mọi hàm xuất khớp mẫu
    Module *m = module_at(arg(c, 1)); u32 size = 0; u32 *e = m ? pe_dir(m, 0, &size) : NULL; if (!e || size < 40) return fail(c, 126); const char *pat = P(char, 2); u64 fn = arg(c, 3), ctx = arg(c, 4); u8 o[88 + 512]; if (pat && strchr(pat, '!')) pat = strchr(pat, '!') + 1;
    u32 count = e[6], nm = e[8]; if ((u64)nm + 4ull * count > m->size) return fail(c, E_BADDATA); const u8 *b = (const u8 *)m->base;
    for (u32 i = 0; i < count; i++) { u32 n; memcpy(&n, b + nm + 4 * i, 4); if (n >= m->size) continue; const char *t = (const char *)b + n; if (pat && *pat && !wild_match(pat, t)) continue; u64 at = module_proc(m, t, 0); if (!at) continue; memset(o, 0, sizeof o); *(u32 *)(void *)o = 88; *(u32 *)(void *)(o + 80) = 512; sym_put(c, at, NULL, o, t, at, false); if (!(u32)guest_call(c, fn, 3, (u64[]){ (u64)o, 0, ctx })) break; }
    return 1; }
F(StackWalk64) { // đi lùi một khung bằng bảng unwind
    u8 *s = P(u8, 3), *x = P(u8, 4); u64 pc, base = 0, fe, hd = 0, est = 0; if (U32(0) != 0x8664 || !s || !x) return fail(c, E_PARAM); u64 *f = (u64 *)(void *)s; u64 *rip = (u64 *)(void *)(x + 0xF8), *rsp = (u64 *)(void *)(x + 0x98), *rbp = (u64 *)(void *)(x + 0xA0);
    if (f[17]) { pc = *rip; if (!pc) return 0; fe = WIN("RtlLookupFunctionEntry", pc, (u64)&base, 0); if (fe) WIN("RtlVirtualUnwind", 0, base, pc, fe, (u64)x, (u64)&hd, (u64)&est, 0); else { if (bad_ptr(*rsp, 8, false)) return 0; *rip = *(u64 *)*rsp; *rsp += 8; } }
    pc = *rip; if (!pc || !module_at(pc)) return 0; f[17]++; f[0] = pc; ((u32 *)s)[3] = 3; f[4] = *rbp; ((u32 *)s)[11] = 3; f[6] = *rsp; ((u32 *)s)[15] = 3; fe = WIN("RtlLookupFunctionEntry", pc, (u64)&base, 0); f[10] = fe; u8 keep[1232] __attribute__((aligned(16))); memcpy(keep, x, sizeof keep); u64 t = 0; if (fe) { WIN("RtlVirtualUnwind", 0, base, pc, fe, (u64)keep, (u64)&hd, (u64)&est, 0); t = *(u64 *)(void *)(keep + 0xF8); } f[2] = t; ((u32 *)s)[7] = 3; return 1;
}
// Tệp MDMP tối thiểu mà WinDbg và breakpad đọc được: máy, danh sách module, luồng gây lỗi (thanh ghi và ngăn xếp), bản ghi ngoại lệ
typedef struct { u8 *b; size_t n, cap; } Dump;
static u32 dump_put(Dump *d, const void *p, size_t n) { size_t at = (d->n + 7) & ~(size_t)7; if (at + n > d->cap) d->b = realloc(d->b, d->cap = (at + n) * 2); memset(d->b + d->n, 0, at - d->n); if (p) memcpy(d->b + at, p, n); else memset(d->b + at, 0, n); d->n = at + n; return (u32)at; }
static u32 dump_name(Dump *d, const char *s) { u16 t[1024]; u32 n = (u32)a2w(s, -1, t + 2, 1000), bytes; if (n > 999) n = 999; bytes = n * 2; memcpy(t, &bytes, 4); return dump_put(d, t, 6 + n * 2); }
F(MiniDumpWriteDump) {
    int fd = handle_fd(arg(c, 2)); void *info = P(void, 4); if (fd < 0) return fail(c, 0x80070006u);
    enum { STREAMS = 5 }; Dump d = { 0 }; u32 dir = dump_put(&d, NULL, 32 + 12 * STREAMS) + 32, k = 0;
#define STREAM(type, at, len) do { u32 v_[3] = { type, len, at }; memcpy(d.b + dir + 12 * k++, v_, 12); } while (0)
    u8 sys[56] = { 9, 0, 6 }; sys[6] = (u8)cpu_count(); sys[7] = 1; { u32 v[5] = { 10, 0, WIN_BUILD, 2, 0 }; memcpy(sys + 8, v, 20); } u32 csd = dump_name(&d, ""); memcpy(sys + 24, &csd, 4); u32 at = dump_put(&d, sys, 56); STREAM(7, at, 56);
    u32 n = 0; for (Module *m = modules; m; m = m->next) n++;
    u32 list = dump_put(&d, NULL, 8 + 108 * (size_t)n), i = 0; memcpy(d.b + list + 4, &n, 4); // danh sách bắt đầu ở +4 để phần tử thẳng hàng 8
    for (Module *m = modules; m && i < n; m = m->next, i++) { u8 e[108] = { 0 }; const u8 *b = (const u8 *)m->base; u32 stamp, size = (u32)m->size, name = dump_name(&d, m->path); memcpy(&stamp, b + *(const u32 *)(const void *)(b + 60) + 8, 4); memcpy(e, &m->base, 8); memcpy(e + 8, &size, 4); memcpy(e + 16, &stamp, 4); memcpy(e + 20, &name, 4); memcpy(d.b + list + 8 + 108 * (size_t)i, e, 108); }
    STREAM(4, list + 4, 4 + 108 * n);
    u8 ctx[1232] __attribute__((aligned(16))) = { 0 }; u64 *ex = info ? *(u64 **)(void *)((u8 *)info + 4) : NULL; u32 tid = info ? *(u32 *)info : self->id; // MINIDUMP_EXCEPTION_INFORMATION gói sát 4 byte: luồng, EXCEPTION_POINTERS*, cờ
    if (ex) {
        memcpy(ctx, (void *)ex[1], 1232);
        u32 code; u64 pc;
        memcpy(&code, (void *)ex[0], sizeof code);
        memcpy(&pc, (void *)(ex[0]+16), sizeof pc);
        history_exception_site("dump", tid, code, pc);
    } else WIN("RtlCaptureContext", (u64)ctx);
    u32 cat = dump_put(&d, ctx, 1232); u64 sp = *(u64 *)(void *)(ctx + 0x98), top = self->stack_high; if (sp < self->stack_low || sp >= top) sp = c->r[RSP]; if (top - sp > 1 << 20) top = sp + (1 << 20);
    u32 sat = dump_put(&d, (void *)sp, top - sp), sn = (u32)(top - sp); u8 th[52] = { 1 }; u32 cn = 1232; memcpy(th + 4, &tid, 4); memcpy(th + 20, &c->gs, 8); memcpy(th + 28, &sp, 8); memcpy(th + 36, &sn, 4); memcpy(th + 40, &sat, 4); memcpy(th + 44, &cn, 4); memcpy(th + 48, &cat, 4); at = dump_put(&d, th, 52); STREAM(3, at, 52);
    u8 mem[20] = { 1 }; memcpy(mem + 4, &sp, 8); memcpy(mem + 12, &sn, 4); memcpy(mem + 16, &sat, 4); at = dump_put(&d, mem, 20); STREAM(5, at, 20);
    if (ex) { u8 x[168] = { 0 }; memcpy(x, &tid, 4); memcpy(x + 8, (void *)ex[0], 152); memcpy(x + 160, &cn, 4); memcpy(x + 164, &cat, 4); at = dump_put(&d, x, 168); STREAM(6, at, 168); }
#undef STREAM
    u32 head[8] = { 0x504d444d, 0xa793, k, dir, 0, (u32)time(NULL), 0, 0 }; memcpy(d.b, head, 32);
    size_t done = 0; while (done < d.n) { ssize_t r = write(fd, d.b + done, d.n - done); if (r <= 0) { if (r < 0 && errno == EINTR) continue; break; } done += (size_t)r; }
    bool ok = done == d.n; free(d.b); return ok ? 1 : fail(c, 0x80070070u); // hàm này báo lỗi bằng HRESULT
}
F(ImageNtHeader) { return win_call(c, "ntdll", "RtlImageNtHeader", 1, (u64[]){ arg(c, 0) }); }
F(ImageDirectoryEntryToData) { return win_call(c, "ntdll", "RtlImageDirectoryEntryToData", 4, (u64[]){ arg(c, 0), U32(1), U32(2), arg(c, 3) }); }
F(ImageDirectoryEntryToDataEx) { if (P(u64, 4)) *P(u64, 4) = 0; return win_call(c, "ntdll", "RtlImageDirectoryEntryToData", 4, (u64[]){ arg(c, 0), U32(1), U32(2), arg(c, 3) }); }
F(MakeSureDirectoryPathExists) { char *s = strdup(P(char, 0)), *e = strrchr(s, '\\'), h[PMAX]; if (e) *e = 0; bool ok = path_host(s, h, sizeof h); if (ok) { mkdirs(h); ok = !access(h, F_OK); } free(s); return ok ? 1 : fail(c, E_NOPATH); }
F(UnDecorateSymbolName) { u32 n = (u32)strlen(P(char, 0)), cap = U32(2); if (!cap) return 0; snprintf(P(char, 1), cap, "%s", P(char, 0)); return n < cap ? n : cap - 1; }
F(EnumerateLoadedModules64) { for (Module *m = modules, *n; m; m = n) { n = m->next; u64 a[4] = { (u64)m->path, m->base, m->size, arg(c, 2) }; if (!(u32)guest_call(c, arg(c, 1), 4, a)) break; } return 1; }

// ======== tệp đại diện của DLL hệ thống ========

// Nhiều chương trình đọc phiên bản Windows từ kernel32.dll, hoặc dò xem d3d12.dll có trên đĩa không. Mỗi tệp là một DLL PE rỗng có tài nguyên phiên bản;
// nhãn ở 0x40 để bộ nạp biết mà bỏ qua, luôn dùng bản tích hợp.
#define STUB_MARK "Vigil builtin DLL"
bool pe_stub_file(const char *host) { char b[sizeof STUB_MARK]; int fd = open(host, O_RDONLY | O_CLOEXEC); if (fd < 0) return false; bool r = pread(fd, b, sizeof b, 0x40) == (ssize_t)sizeof b && !memcmp(b, STUB_MARK, sizeof b); close(fd); return r; }
static u32 ver_node(u8 *b, u32 at, const char *key, const void *val, u32 bytes, u16 vlen, u16 type, u32 *head) { u16 k[64]; u32 n = (u32)a2w(key, -1, k, 64) + 1; *head = at; memcpy(b + at + 2, &vlen, 2); memcpy(b + at + 4, &type, 2); memcpy(b + at + 6, k, 2 * n); at = (at + 6 + 2 * n + 3) & ~3u; if (bytes) memcpy(b + at, val, bytes); return at + bytes; }
static void ver_end(u8 *b, u32 head, u32 at) { u16 n = (u16)(at - head); memcpy(b + head, &n, 2); }
static u32 ver_blob(u8 *b, const char *file, const char *desc) { // VS_VERSIONINFO 10.0.26100.x, đúng kiểu DLL hệ thống
    static const u32 fixed[13] = { 0xFEEF04BD, 0x10000, 0x000A0000, ((u32)WIN_FILE_BUILD << 16) | WIN_UBR, 0x000A0000, ((u32)WIN_FILE_BUILD << 16) | WIN_UBR, 0x3F, 0, 0x40004, 2, 0, 0, 0 }; u32 root, sfi, tab, one, var, at = ver_node(b, 0, "VS_VERSION_INFO", fixed, 52, 52, 0, &root); at = ver_node(b, (at + 3) & ~3u, "StringFileInfo", NULL, 0, 0, 1, &sfi); at = ver_node(b, (at + 3) & ~3u, "040904B0", NULL, 0, 0, 1, &tab);
    const char *kv[][2] = { { "CompanyName", "Microsoft Corporation" }, { "FileDescription", desc }, { "FileVersion", WIN_FILE_VERSION " (WinBuild.160101.0800)" }, { "InternalName", file }, { "OriginalFilename", file }, { "ProductName", "Microsoft\xC2\xAE Windows\xC2\xAE Operating System" }, { "ProductVersion", WIN_FILE_VERSION } };
    for (int i = 0; i < 7; i++) { u16 t[128]; u32 n = (u32)a2w(kv[i][1], -1, t, 128) + 1; at = ver_node(b, (at + 3) & ~3u, kv[i][0], t, 2 * n, (u16)n, 1, &one); ver_end(b, one, at); } ver_end(b, tab, at); ver_end(b, sfi, at); u32 tr = 0x04B00409; at = ver_node(b, (at + 3) & ~3u, "VarFileInfo", NULL, 0, 0, 1, &var); at = ver_node(b, (at + 3) & ~3u, "Translation", &tr, 4, 4, 0, &one); ver_end(b, one, at); ver_end(b, var, at); ver_end(b, root, at); return at;
}
static bool stub_write(const char *dir, const char *file, bool x86) {
    char h[PMAX], tmp[PMAX + 16]; snprintf(h, sizeof h, "%s/%s", dir, file); if (!access(h, F_OK) && !pe_stub_file(h)) return true;
    u8 *b = calloc(1, 0x1000); if (!b) return false; u32 *d = (u32 *)(void *)b; memcpy(b, "MZ", 2); d[15] = 0x80; memcpy(b + 0x40, STUB_MARK, sizeof STUB_MARK); u32 n = ver_blob(b + 0x258, file, "Windows system module");
    d[32] = 0x4550; u16 coff[2] = { 0x8664, 1 }; memcpy(b + 0x84, coff, 4); u16 opt[2] = { 240, 0x2022 }; memcpy(b + 0x94, opt, 4); u8 *o = b + 0x98; u16 magic = 0x20B; memcpy(o, &magic, 2); u64 base = 0x180000000ull; memcpy(o + 24, &base, 8); u32 v[] = { 0x1000, 0x200 }; memcpy(o + 32, v, 8); u16 os[] = { 10, 0, 10, 0, 10, 0 }; memcpy(o + 40, os, 12); u32 z[] = { 0, 0x2000, 0x200, 0 }; memcpy(o + 52, z, 16); u16 sub[] = { 3, 0x160 }; memcpy(o + 68, sub, 4); u32 dirs = 16; memcpy(o + 108, &dirs, 4); u32 rs[] = { 0x1000, 0x58 + n }; memcpy(o + 112 + 16, rs, 8);
    if (x86) {
        // PE32 có ImageBase 32 bit và bảng thư mục sớm hơn 16 byte.
        coff[0] = 0x14c; opt[0] = 224; opt[1] = 0x2102; magic = 0x10b;
        memcpy(b + 0x84, coff, 4); memcpy(b + 0x94, opt, 4); memcpy(o, &magic, 2);
        u32 image[2] = {0x1000, 0x10000000};
        memcpy(o + 24, image, 8);
        memset(o + 92, 0, 48);
        memcpy(o + 92, &dirs, 4); memcpy(o + 112, rs, 8);
    }
    u8 *s = o + opt[0]; memcpy(s, ".rsrc", 5); u32 sec[] = { 0x58 + n, 0x1000, (0x58 + n + 0x1ff) & ~0x1ffu, 0x200 }; memcpy(s + 8, sec, 16); u32 ch = 0x40000040; memcpy(s + 36, &ch, 4);
    u32 *r = (u32 *)(void *)(b + 0x200); r[3] = 1u << 16; r[4] = 16; r[5] = 0x80000018; r[9] = 1u << 16; r[10] = 1; r[11] = 0x80000030; r[15] = 1u << 16; r[16] = 0x409; r[17] = 0x48; r[18] = 0x1058; r[19] = n;
    u32 all = 0x200 + sec[2]; snprintf(tmp, sizeof tmp, "%s.%d", h, (int)getpid()); int fd = open(tmp, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0644);
    bool ok = false;
    if (fd >= 0) {
        ok = write(fd, b, all) == (ssize_t)all;
        close(fd);
        if (ok) ok = !rename(tmp, h);
        if (!ok) unlink(tmp);
    }
    free(b);
    return ok;
}
int api_dlls(const char **out, int max); // pe.c
static void stubs_make(void) {
    const char *names[512];
    int count = api_dlls(names, 512);
    for (int x86 = 0; x86 <= (wow_load != NULL); x86++) {
        char dir[PMAX], mark[PMAX + 48];
        snprintf(dir, sizeof dir, "%s/Windows/%s", vg_root, x86 ? "SysWOW64" : "System32");
        u32 hash = 2166136261u;
        for (int i = 0; i < count; i++)
            for (const char *p = names[i]; *p; p++) hash = (hash ^ (u8)*p) * 16777619u;
        snprintf(mark, sizeof mark, "%s/vigil-" WIN_FILE_VERSION "-%08x.dau", dir, hash);
        if (!access(mark, F_OK)) continue;
        bool complete = true;
        for (int i = 0; i < count; i++) {
            const char *name = names[i];
            if (!strcmp(name, "crt") || strstr(name, "api-ms") || !strcmp(name, "vgcpp140")) continue;
            if (x86 && embedded_x64(name)) continue;
            char file[96];
            snprintf(file, sizeof file, "%.88s%s", name, strchr(name, '.') && strcmp(name, "windows.storage") ? "" : ".dll");
            if (!stub_write(dir, file, x86)) complete = false;
        }
        if (!complete) continue;
        int fd = open(mark, O_WRONLY | O_CREAT | O_CLOEXEC, 0644);
        if (fd >= 0) close(fd);
    }
}

#define UE(n) R("userenv", n)
#define UE2(n) UE(n##A) UE(n##W)
#define WT(n) R("wtsapi32", n)
#define WT2(n) WT(n##A) WT(n##W)
#define PW(n) R("powrprof", n)
#define DH(n) R("dbghelp", n)
#define SHELL_TABLE \
    L2(StrChrI) L(StrChrNW) L(StrChrNIW) L(StrRChrA) L2(StrRChrI) L2(StrSpn) L2(StrCSpn) L2(StrCSpnI) L2(StrPBrk) L2(StrRStrI) L(StrStrNW) L(StrStrNIW) L2(StrCmpC) L2(StrCmpIC) L2(StrCmpNC) L2(StrCmpNIC) L2(StrIsIntlEqual) L2(ChrCmpI) L2(StrCatBuff) L2(StrNCat) L(StrCatChainW) L2(StrToInt64Ex) L2(StrFormatKBSize) L(StrFormatByteSizeEx) \
    L2(StrFromTimeInterval) L2(IsCharSpace) L2(SHStrDup) L(SHAnsiToUnicode) L(SHUnicodeToAnsi) L(SHUnicodeToUnicode) L(SHAnsiToAnsi) L(SHLoadIndirectString) L2(wvnsprintf) L2(wnsprintf) L2(PathBuildRoot) L2(PathCommonPrefix) L2(PathCompactPathEx) L2(PathFindNextComponent) L2(PathSkipRoot) L2(PathFindOnPath) L2(PathFindSuffixArray) \
    L2(PathGetCharType) L2(PathIsNetworkPath) L2(PathIsUNCServer) L2(PathIsUNCServerShare) L2(PathIsLFNFileSpec) L2(PathIsPrefix) L2(PathIsSameRoot) L2(PathIsSystemFolder) L2(PathMakeSystemFolder) L2(PathUnmakeSystemFolder) L2(PathMakePretty) L2(PathMatchSpecEx) L2(PathParseIconLocation) L2(PathRemoveArgs) L2(PathSearchAndQualify) \
    L2(PathUndecorate) L2(PathUnExpandEnvStrings) L2(PathIsContentType) L(PathFileExistsAndAttributesW) L2(PathIsURL) L2(UrlIs) L2(UrlIsOpaque) L2(UrlIsNoHistory) L2(ParseURL) L2(UrlGetLocation) L2(UrlEscape) L2(UrlUnescape) L2(UrlCanonicalize) L2(UrlCombine) L2(UrlCompare) L2(UrlCreateFromPath) L2(PathCreateFromUrl) L(PathCreateFromUrlAlloc) \
    L2(UrlGetPart) L2(UrlApplyScheme) L(HashData) L2(UrlHash) L2(SHRegGetValue) L2(SHRegGetPath) L2(SHRegSetPath) L2(SHRegGetUSValue) L2(SHRegGetBoolUSValue) L2(SHEnumKeyEx) L2(SHEnumValue) L2(SHQueryInfoKey) L2(SHCopyKey) L(SHRegDuplicateHKey) L(SHRegGetIntW) L(SHSetThreadRef) L(SHGetThreadRef) L(SHCreateThread) L(SHCreateThreadWithHandle) \
    L(IsOS) L(SHIsLowMemoryMachine) L(GUIDFromStringW) L(QISearch) L(IUnknown_AtomicRelease) L(IUnknown_Set) L(IUnknown_GetSite) L(IUnknown_SetSite) L(IUnknown_QueryService) L(ConnectToConnectionPoint) L(ColorHLSToRGB) L(ColorRGBToHLS) L(DllGetVersion) S(DllGetVersion) L2(AssocQueryString) L(AssocIsDangerous) \
    S2(ILCreateFromPath) S(SHSimpleIDListFromPath) S(ILFree) S(ILGetSize) S(ILClone) S(ILIsEqual) S(ILFindLastID) S(ILGetNext) S(SHAlloc) S(SHFree) S2(SHGetPathFromIDList) S(SHGetPathFromIDListEx) S(SHGetSpecialFolderLocation) S(SHGetFolderLocation) S(SHGetKnownFolderIDList) S(SHGetFolderPathEx) S(SHParseDisplayName) S2(SHGetFolderPathAndSubDir) \
    S2(ShellExecute) S2(ShellExecuteEx) S2(SHGetFileInfo) S2(SHFileOperation) S2(SHEmptyRecycleBin) S2(SHQueryRecycleBin) S2(SHGetDiskFreeSpaceEx) S(SHAddToRecentDocs) S(SHQueryUserNotificationState) S(SHTestTokenMembership) S(SHGetSetSettings) S(SHGetSettings) S(SHRestricted) S(SHSetLocalizedName) \
    S(SetCurrentProcessExplicitAppUserModelID) S(GetCurrentProcessExplicitAppUserModelID) S2(FindExecutable) S2(DoEnvironmentSubst) UE2(GetUserProfileDirectory) UE2(GetProfilesDirectory) UE2(GetAllUsersProfileDirectory) UE2(GetDefaultUserProfileDirectory) UE(GetProfileType) UE2(LoadUserProfile) UE(UnloadUserProfile) UE(CreateEnvironmentBlock) \
    UE(DestroyEnvironmentBlock) UE2(ExpandEnvironmentStringsForUser) UE(CreateAppContainerProfile) UE(DeriveAppContainerSidFromAppContainerName) UE(DeleteAppContainerProfile) WT2(WTSEnumerateSessions) WT2(WTSQuerySessionInformation) WT(WTSFreeMemory) WT(WTSRegisterSessionNotification) WT(WTSRegisterSessionNotificationEx) \
    WT(WTSUnRegisterSessionNotification) WT(WTSUnRegisterSessionNotificationEx) WT(WTSQueryUserToken) WT2(WTSOpenServer) WT(WTSCloseServer) WT(WTSDisconnectSession) WT(WTSLogoffSession) WT(WTSTerminateProcess) WT2(WTSEnumerateProcesses) PW(CallNtPowerInformation) PW(GetPwrCapabilities) PW(PowerGetActiveScheme) PW(PowerSetActiveScheme) \
    PW(PowerReadACValue) PW(PowerReadDCValue) PW(PowerReadACValueIndex) PW(PowerReadDCValueIndex) PW(PowerWriteACValueIndex) PW(PowerWriteDCValueIndex) PW(PowerEnumerate) PW(PowerReadFriendlyName) PW(PowerSettingRegisterNotification) PW(PowerSettingUnregisterNotification) PW(PowerRegisterSuspendResumeNotification) PW(PowerUnregisterSuspendResumeNotification) \
    PW(PowerRegisterForEffectivePowerModeNotifications) PW(PowerUnregisterFromEffectivePowerModeNotifications) PW(PowerDeterminePlatformRole) PW(PowerDeterminePlatformRoleEx) PW(GetActivePwrScheme) PW(IsPwrHibernateAllowed) PW(IsPwrSuspendAllowed) PW(IsPwrShutdownAllowed) PW(SetSuspendState) \
    DH(SymInitialize) DH(SymInitializeW) DH(SymCleanup) DH(SymSetOptions) DH(SymGetOptions) DH(SymSetSearchPath) DH(SymSetSearchPathW) DH(SymRefreshModuleList) DH(SymLoadModuleEx) DH(SymLoadModuleExW) DH(SymLoadModule64) DH(SymUnloadModule64) DH(SymGetModuleBase64) DH(SymFunctionTableAccess64) DH(SymGetModuleInfo64) DH(SymFromAddr) \
    DH(SymFromAddrW) DH(SymGetSymFromAddr64) DH(SymGetLineFromAddr64) DH(SymGetLineFromAddrW64) DH(SymFromName) DH(SymEnumSymbols) DH(StackWalk64) DH(MiniDumpWriteDump) DH(ImageNtHeader) DH(ImageDirectoryEntryToData) DH(ImageDirectoryEntryToDataEx) DH(MakeSureDirectoryPathExists) DH(UnDecorateSymbolName) DH(EnumerateLoadedModules64)
