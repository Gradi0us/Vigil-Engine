// Các DLL nhỏ mà game, bộ cài và trình khởi động hay nhập: dbghelp, imagehlp, wintrust, netapi32, msi, cabinet, urlmon, pdh, mpr, wer, rstrtmgr...
#include "nt_them_nhan2.h"
#include <fcntl.h>
#include <sys/statvfs.h>
#include <errno.h>

static u16 *wide(const char *s, u16 *b, size_t cap) { a2w(s, -1, b, cap); return b; }
static bool wild(const char *p, const char *s, bool ci) { // * và ?
    for (;; p++, s++) { if (*p == '*') { while (*p == '*') p++; if (!*p) return true; for (; *s; s++) if (wild(p, s, ci)) return true; return false; } if (!*s) return !*p; if (*p != '?' && (ci ? strncasecmp(p, s, 1) != 0 : *p != *s)) return false; } }

// ======== dbghelp ========
// @dll dbghelp
// tìm tệp trong cây thư mục; cb: hàm của chương trình trả khác 0 là dừng
static bool tree_find(Cpu *c, const char *root, const char *name, char *out, size_t cap, u64 cb, u64 ctx, bool w, int depth) {
    char pat[1100]; u16 wp[1100]; u8 fd[600]; if (depth > 24) return false; snprintf(pat, sizeof pat, "%s%s*", root, *root && root[strlen(root) - 1] == '\\' ? "" : "\\"); u64 h = K32("FindFirstFileW", (u64)wide(pat, wp, 1100), (u64)fd); if (h == ~0ull) return false; bool hit = false;
    do { char n[800], full[1100]; w2a((u16 *)(void *)(fd + 44), -1, n, sizeof n); if (!strcmp(n, ".") || !strcmp(n, "..")) continue; snprintf(full, sizeof full, "%.*s%s", (int)strlen(pat) - 1, pat, n);
        if (rd4(fd) & 16) hit = tree_find(c, full, name, out, cap, cb, ctx, w, depth + 1);
        else if (wild(name, n, true)) { snprintf(out, cap, "%s", full); hit = true; if (cb) { u16 t[1100]; hit = (u32)guest_call(c, cb, 2, (u64[]){ w ? (u64)wide(full, t, 1100) : (u64)full, ctx }) != 0; } }
    } while (!hit && (u32)K32("FindNextFileW", h, (u64)fd)); K32("FindClose", h); return hit; }
static u64 enum_tree(Cpu *c, bool w) { SARG(r, 1, 900); SARG(n, 2, 300); char o[1100]; if (!r || !n) return fail(c, 87); bool ok = tree_find(c, r, n, o, sizeof o, arg(c, 4), arg(c, 5), w, 0); if (ok && arg(c, 3)) str_put(arg(c, 3), 260, o, w); return ok ? 1 : fail(c, 2); }
F(EnumDirTree) { return enum_tree(c, false); } F(EnumDirTreeW) { return enum_tree(c, true); }
static u64 search_tree(Cpu *c, bool w) { SARG(r, 0, 900); SARG(n, 1, 300); char o[1100]; if (!r || !n) return fail(c, 87); if (!tree_find(c, r, n, o, sizeof o, 0, 0, w, 0)) return fail(c, 2); str_put(arg(c, 2), 260, o, w); return 1; }
F(SearchTreeForFile) { return search_tree(c, false); } F(SearchTreeForFileW) { return search_tree(c, true); }
static u64 find_path(Cpu *c, u64 name, u64 path, u64 out, bool w) { // tìm ở từng thư mục cách nhau bằng dấu chấm phẩy rồi mở để đọc
    char n[600], p[2000]; if (!str_in(name, w, n, sizeof n) || !str_in(path, w, p, sizeof p)) return fail(c, 87); for (char *s = p, *e; s && *s; s = e) { e = strchr(s, ';'); if (e) *e++ = 0; char f[1100]; u16 t[1100]; snprintf(f, sizeof f, "%s%s%s", s, s[strlen(s) - 1] == '\\' ? "" : "\\", n); u64 h = K32("CreateFileW", (u64)wide(f, t, 1100), 0x80000000u, 1, 0, 3, 0, 0); if (h != ~0ull) { str_put(out, 260, f, w); return h; } } return fail(c, 2); }
F(FindExecutableImage) { return find_path(c, arg(c, 0), arg(c, 1), arg(c, 2), false); } F(FindExecutableImageEx) { return find_path(c, arg(c, 0), arg(c, 1), arg(c, 2), false); } F(FindExecutableImageExW) { return find_path(c, arg(c, 0), arg(c, 1), arg(c, 2), true); }
F(FindDebugInfoFile) { return find_path(c, arg(c, 0), arg(c, 1), arg(c, 2), false); } F(FindDebugInfoFileEx) { return find_path(c, arg(c, 0), arg(c, 1), arg(c, 2), false); }
F(ExtensionApiVersion) { static const u16 v[4] = { 4, 0, 5, 0 }; return (u64)v; } F(WinDbgExtensionDllInit) { return 0; }
F(MiniDumpReadDumpStream) { u8 *b = P(u8, 0); if (!b || rd4(b) != 0x504d444d) return fail(c, 0x8007000Du); u32 n = rd4(b + 8), d = rd4(b + 12); for (u32 i = 0; i < n; i++) { u8 *e = b + d + 12 * i; if (rd4(e) != U32(1)) continue; if (P(u64, 2)) *P(u64, 2) = (u64)e; if (P(u64, 3)) *P(u64, 3) = (u64)(b + rd4(e + 8)); if (P(u32, 4)) *P(u32, 4) = rd4(e + 4); return 1; } return fail(c, 0x80070490u); }
// không có tệp ký hiệu (PDB) nên không có dòng nguồn, kiểu hay hàm nội tuyến: đúng câu trả lời của dbghelp khi thiếu PDB
FAILS(SymAddrIncludeInlineTrace, 0) FAILS(SymEnumSourceLines, 126) FAILS(SymEnumSourceLinesW, 126) FAILS(SymEnumTypesByName, 126) FAILS(SymEnumTypesByNameW, 126) FAILS(SymGetLineFromInlineContext, 487) FAILS(SymGetLineFromInlineContextW, 487) FAILS(SymGetLineFromName, 126) FAILS(SymGetLineFromName64, 126) FAILS(SymGetLineFromNameW64, 126)
FAILS(SymGetLineNext, 487) FAILS(SymGetLineNextW64, 487) FAILS(SymGetLinePrev, 487) FAILS(SymGetLinePrevW64, 487) FAILS(SymGetSourceFileToken, 126) FAILS(SymGetSourceFileTokenW, 126) FAILS(SymGetTypeFromName, 126) FAILS(SymQueryInlineTrace, 487)
FAILS(SymAddSymbolW, 50) FAILS(SymSetScopeFromIndex, 487) SAME(SymSetScopeFromInlineContext, "dbghelp", SymSetScopeFromAddr, 2) SAME(SymRegisterFunctionEntryCallback, "dbghelp", SymRegisterFunctionEntryCallback64, 3)
SAME(SymUnloadModule, "dbghelp", SymUnloadModule64, 2) SAME(SymGetModuleInfo, "dbghelp", SymGetModuleInfo64, 3) F(SymFromInlineContextW) { return CALL("dbghelp", "SymFromAddrW", arg(c, 0), arg(c, 1), arg(c, 3), arg(c, 4)); }
F(SymFromInlineContext) { return CALL("dbghelp", "SymFromAddr", arg(c, 0), arg(c, 1), arg(c, 3), arg(c, 4)); }
static u64 mod_info_w(Cpu *c) { u8 a[1700] = { 0 }; u32 n = rd4(P(u8, 2)); wr4(a, 1680); if (!(u32)CALL("dbghelp", "SymGetModuleInfo64", arg(c, 0), arg(c, 1), (u64)a)) return 0; u8 *o = P(u8, 2); memcpy(o + 4, a + 4, 28); u16 *w = (u16 *)(void *)(o + 32); a2w((char *)a + 32, -1, w, 32); if (n >= 32 + 64 + 1024) { a2w((char *)a + 64, -1, w + 32, 256); a2w((char *)a + 320, -1, w + 32 + 256, 256); } return 1; }
F(SymGetModuleInfoW64) { return mod_info_w(c); } F(SymGetModuleInfoW) { return mod_info_w(c); }
F(SymFromNameW) { char n[600]; u8 b[88 + 512] = { 0 }; if (!str_in(arg(c, 1), true, n, sizeof n)) return fail(c, 87); wr4(b, 88); wr4(b + 80, 512); u8 *o = P(u8, 2); if (!(u32)CALL("dbghelp", "SymFromName", arg(c, 0), (u64)n, (u64)b)) return 0; u32 cap = rd4(o + 80); memcpy(o + 4, b + 4, 76); wr4(o + 80, cap); if (cap) { a2w((char *)b + 84, -1, (u16 *)(void *)(o + 84), cap); } return 1; }
// hàm xuất theo thứ tự địa chỉ
typedef struct { u64 at; const char *name; } Exp;
static int by_at(const void *a, const void *b) { u64 x = ((const Exp *)a)->at, y = ((const Exp *)b)->at; return x < y ? -1 : x > y; }
static Exp *exports(Module *m, u32 *n) { u32 size; u8 *e = pe_dir(m, 0, &size); *n = 0; if (!e || size < 40) return NULL; u32 nn = rd4(e + 24), nm = rd4(e + 32); if ((u64)nm + 4ull * nn > m->size) return NULL; Exp *x = malloc(sizeof *x * (nn + 1ull)); for (u32 i = 0; x && i < nn; i++) { u32 r = rd4((u8 *)m->base + nm + 4 * i); if (r >= m->size) continue; const char *s = (char *)m->base + r; u64 at = module_proc(m, s, 0); if (at) x[(*n)++] = (Exp){ at, s }; } if (x) qsort(x, *n, sizeof *x, by_at); return x; }
F(SymFromIndex) { Module *m = module_at(arg(c, 1)); u32 n, i = U32(2); Exp *x = m ? exports(m, &n) : NULL; if (!x || i >= n) { free(x); return fail(c, 87); } u64 at = x[i].at; free(x); return CALL("dbghelp", "SymFromAddr", arg(c, 0), at, 0, arg(c, 3)); }
F(SymFromIndexW) { Module *m = module_at(arg(c, 1)); u32 n, i = U32(2); Exp *x = m ? exports(m, &n) : NULL; if (!x || i >= n) { free(x); return fail(c, 87); } u64 at = x[i].at; free(x); return CALL("dbghelp", "SymFromAddrW", arg(c, 0), at, 0, arg(c, 3)); }
static bool enum_syms(Cpu *c, u64 base, u64 fn, u64 ctx) { Module *m = module_at(base); u32 n; Exp *x = m ? exports(m, &n) : NULL; if (!x) return fail(c, 126); for (u32 i = 0; i < n; i++) if (!(u32)guest_call(c, fn, 4, (u64[]){ (u64)x[i].name, x[i].at, i + 1 < n ? (u32)(x[i + 1].at - x[i].at) : 0, ctx })) break; free(x); return true; }
F(SymEnumerateSymbols64) { return enum_syms(c, arg(c, 1), arg(c, 2), arg(c, 3)); } F(SymEnumerateSymbols) { return enum_syms(c, arg(c, 1), arg(c, 2), arg(c, 3)); }
F(SymEnumSymbolsW) { char pat[300] = ""; str_in(arg(c, 2), true, pat, sizeof pat); char *p = strchr(pat, '!'); p = p ? p + 1 : pat; Module *m = module_at(arg(c, 1)); u32 n; Exp *x = m ? exports(m, &n) : NULL; if (!x) return fail(c, 126);
    for (u32 i = 0; i < n; i++) { if (*p && !wild(p, x[i].name, true)) continue; u64 b[(88 + 1024) / 8] = { 0 }; wr4(b, 88); wr4((u8 *)b + 80, 512); if ((u32)CALL("dbghelp", "SymFromAddrW", arg(c, 0), x[i].at, 0, (u64)b) && !(u32)guest_call(c, arg(c, 3), 3, (u64[]){ (u64)b, 0, arg(c, 4) })) break; } free(x); return 1; }
static u64 sym_step(Cpu *c, int d) { u8 *o = P(u8, 1); u64 at = rd8(o + 8); Module *m = module_at(at); u32 n; Exp *x = m ? exports(m, &n) : NULL; u64 r = 0; for (u32 i = 0; x && i < n; i++) if (x[i].at == at) { i64 k = (i64)i + d; while (k >= 0 && k < n && x[k].at == at) k += d; if (k >= 0 && k < n) { wr8(o + 8, x[k].at); snprintf((char *)o + 28, rd4(o + 24), "%s", x[k].name); r = 1; } break; } free(x); return r ? 1 : fail(c, 487); }
F(SymGetSymNext64) { return sym_step(c, 1); } F(SymGetSymPrev64) { return sym_step(c, -1); } F(SymGetSymNext) { return sym_step(c, 1); } F(SymGetSymPrev) { return sym_step(c, -1); }
static u64 sym_name(Cpu *c) { u8 b[600] = { 0 }, *o = P(u8, 2); wr4(b, 88); wr4(b + 80, 500); if (!(u32)CALL("dbghelp", "SymFromName", arg(c, 0), arg(c, 1), (u64)b)) return 0; wr8(o + 8, rd8(b + 56)); wr4(o + 16, 0); wr4(o + 20, 0); snprintf((char *)o + 28, rd4(o + 24), "%s", (char *)b + 84); return 1; }
F(SymGetSymFromName64) { return sym_name(c); } F(SymGetSymFromName) { return sym_name(c); }
static bool file_match(const char *f, const char *m, size_t *fi, size_t *mi) { size_t a = strlen(f), b = strlen(m); while (a && b) { char p = f[a - 1], q = m[b - 1]; if (p == '/') p = '\\'; if (q == '/') q = '\\'; if (strncasecmp(&p, &q, 1)) break; a--; b--; } *fi = a; *mi = b; return !b; }
F(SymMatchFileName) { size_t a, b; bool ok = file_match(P(char, 0), P(char, 1), &a, &b); if (P(u64, 2)) *P(u64, 2) = arg(c, 0) + a - (ok && !a ? 0 : 1); if (P(u64, 3)) *P(u64, 3) = arg(c, 1) + b - 1; return ok; }
F(SymMatchFileNameW) { char f[1100], m[1100]; size_t a, b; str_in(arg(c, 0), true, f, sizeof f); str_in(arg(c, 1), true, m, sizeof m); bool ok = file_match(f, m, &a, &b); if (P(u64, 2)) *P(u64, 2) = arg(c, 0) + 2 * a - 2; if (P(u64, 3)) *P(u64, 3) = arg(c, 1) + 2 * b - 2; return ok; }
F(SymMatchString) { return wild(P(char, 1), P(char, 0), !(U32(2) & 0xff)); }
#define f_SymMatchStringA f_SymMatchString
F(SymMatchStringW) { char s[1100], e[1100]; str_in(arg(c, 0), true, s, sizeof s); str_in(arg(c, 1), true, e, sizeof e); return wild(e, s, !(U32(2) & 0xff)); }
F(SymSetHomeDirectory) { static char home[300]; if (P(char, 1)) snprintf(home, sizeof home, "%s", P(char, 1)); return (u64)home; }
F(SymUnDName64) { u8 *s = P(u8, 0); return CALL("dbghelp", "UnDecorateSymbolName", (u64)(s + 28), arg(c, 1), U32(2), 0) != 0; }
#define f_SymUnDName f_SymUnDName64
F(UnDecorateSymbolNameW) { char s[1100], o[1100]; str_in(arg(c, 0), true, s, sizeof s); if (!(u32)CALL("dbghelp", "UnDecorateSymbolName", (u64)s, (u64)o, sizeof o, U32(3))) return 0; a2w(o, -1, P(u16, 1), U32(2)); return wlen(P(u16, 1)); }
// ---- chỉ mục máy chủ ký hiệu: đọc dấu thời gian, cỡ ảnh và RSDS trong tệp PE ----
static u8 *slurp(const char *win, size_t *n) { char h[4096]; *n = 0; if (!path_host(win, h, sizeof h)) return NULL; int fd = open(h, O_RDONLY | O_CLOEXEC); struct stat st; if (fd < 0) return NULL; if (fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_size > 1ll << 31) { close(fd); return NULL; } u8 *b = malloc((size_t)st.st_size + 1); size_t k = 0; while (b && k < (size_t)st.st_size) { ssize_t r = pread(fd, b + k, (size_t)st.st_size - k, (off_t)k); if (r <= 0) break; k += (size_t)r; } close(fd); *n = k; return b; }
static u32 pe_head(const u8 *b, size_t n) { if (n < 0x40 || rd2(b) != 0x5A4D) return 0; u32 p = rd4(b + 0x3C); return p < n && n - p > 0x108 && rd4(b + p) == 0x4550 ? p : 0; }
static u32 rva_off(const u8 *b, size_t n, u32 pe, u32 rva) { u32 s = pe + 24 + rd2(b + pe + 20); for (u32 i = 0; i < rd2(b + pe + 6) && s + 40 <= n; i++, s += 40) { u32 va = rd4(b + s + 12), sz = rd4(b + s + 16), ra = rd4(b + s + 20); if (rva >= va && rva - va < sz) return rva - va + ra; } return 0; }
static u64 index_info(Cpu *c, bool w) { // SYMSRV_INDEX_INFO
    char f[1100]; size_t n; if (!str_in(arg(c, 0), w, f, sizeof f)) return fail(c, 87); u8 *b = slurp(f, &n), *o = P(u8, 1); if (!b) return fail(c, 2); u32 pe = pe_head(b, n), ch = w ? 2 : 1; if (!pe) { free(b); return fail(c, 193); } u32 size = rd4(o), file = 4, pdb = file + 261 * ch, dbg = pdb + 261 * ch; memset(o + 4, 0, size > 4 ? size - 4 : 0);
    char *bn = strrchr(f, '\\'); bn = bn ? bn + 1 : f; str_put((u64)(o + file), 261, bn, w); u32 tail = (dbg + 261 * ch + 3) & ~3u; if (tail + 40 > size) { free(b); return fail(c, 87); } wr4(o + tail + 4, rd4(b + pe + 8)); wr4(o + tail + 8, rd4(b + pe + 24 + 56));
    u32 dd = rd2(b + pe + 24) == 0x20b ? 112 : 96, d = rva_off(b, n, pe, rd4(b + pe + 24 + dd + 48)), dn = rd4(b + pe + 24 + dd + 52) / 28; bool rs = false; for (u32 i = 0; d && i < dn && d + 28 <= n; i++, d += 28) { u32 r = rd4(b + d + 24); if (rd4(b + d + 12) == 2 && r + 25 < n && rd4(b + r) == 0x53445352) { memcpy(o + tail + 12, b + r + 4, 16); wr4(o + tail + 32, rd4(b + r + 20)); char p[300]; snprintf(p, sizeof p, "%.*s", (int)(n - r - 24 < 299 ? n - r - 24 : 299), (char *)b + r + 24); str_put((u64)(o + pdb), 261, p, w); rs = true; } } wr4(o + tail, !rs); free(b); return 1; }
F(SymSrvGetFileIndexInfo) { return index_info(c, false); } F(SymSrvGetFileIndexInfoW) { return index_info(c, true); }
static u64 indexes(Cpu *c, bool w) { char f[1100]; size_t n; if (!str_in(arg(c, 0), w, f, sizeof f)) return fail(c, 87); u8 *b = slurp(f, &n); u32 pe = b ? pe_head(b, n) : 0; if (!pe) { free(b); return fail(c, b ? 193 : 2); } u32 g[4] = { rd4(b + pe + 8), 0, 0, 0 }; if (P(u8, 1)) memcpy(P(u8, 1), g, 16); if (P(u32, 2)) *P(u32, 2) = g[0]; if (P(u32, 3)) *P(u32, 3) = rd4(b + pe + 24 + 56); free(b); return 1; }
F(SymSrvGetFileIndexes) { return indexes(c, false); } F(SymSrvGetFileIndexesW) { return indexes(c, true); }

// ======== imagehlp: tên cũ của dbghelp, và vài hàm về tệp PE ========
// @dll imagehlp
#define IH(n, k) static u64 f_ih_##n(Cpu *c) { return pass(c, "dbghelp", #n, k); }
IH(ImageNtHeader, 1) IH(ImageDirectoryEntryToData, 4) IH(ImageDirectoryEntryToDataEx, 5) IH(ImageRvaToVa, 4) IH(ImageRvaToSection, 3) IH(MakeSureDirectoryPathExists, 1) IH(StackWalk64, 9) IH(StackWalk, 9) IH(SymInitialize, 3) IH(SymCleanup, 1) IH(SymGetOptions, 0) IH(SymSetOptions, 1) IH(SymFromAddr, 4) IH(SymFromName, 3) IH(SymGetModuleBase64, 2) IH(SymGetModuleBase, 2) IH(SymFunctionTableAccess64, 2) IH(SymFunctionTableAccess, 2) IH(SymGetModuleInfo64, 3) IH(SymGetModuleInfo, 3) IH(SymLoadModule64, 6) IH(SymLoadModule, 6) IH(SymUnloadModule64, 2) IH(SymGetLineFromAddr64, 4) IH(SymGetSymFromAddr64, 4) IH(SymGetSearchPath, 3) IH(SymSetSearchPath, 2) IH(SymEnumerateModules64, 3) IH(SymEnumerateSymbols64, 4) IH(SymRegisterCallback64, 3) IH(SymMatchFileName, 4) IH(UnDecorateSymbolName, 4) IH(EnumerateLoadedModules64, 3) IH(EnumerateLoadedModules, 3) IH(SearchTreeForFile, 3) IH(FindExecutableImage, 3) IH(FindDebugInfoFile, 3) IH(GetTimestampForLoadedLibrary, 1) IH(ImagehlpApiVersion, 0) IH(ImagehlpApiVersionEx, 1)
// @also imagehlp: ImageNtHeader=ih_ImageNtHeader ImageDirectoryEntryToData=ih_ImageDirectoryEntryToData ImageDirectoryEntryToDataEx=ih_ImageDirectoryEntryToDataEx ImageRvaToVa=ih_ImageRvaToVa ImageRvaToSection=ih_ImageRvaToSection MakeSureDirectoryPathExists=ih_MakeSureDirectoryPathExists StackWalk64=ih_StackWalk64 StackWalk=ih_StackWalk SymInitialize=ih_SymInitialize SymCleanup=ih_SymCleanup SymGetOptions=ih_SymGetOptions SymSetOptions=ih_SymSetOptions SymFromAddr=ih_SymFromAddr SymFromName=ih_SymFromName SymGetModuleBase64=ih_SymGetModuleBase64 SymGetModuleBase=ih_SymGetModuleBase SymFunctionTableAccess64=ih_SymFunctionTableAccess64 SymFunctionTableAccess=ih_SymFunctionTableAccess SymGetModuleInfo64=ih_SymGetModuleInfo64 SymGetModuleInfo=ih_SymGetModuleInfo SymLoadModule64=ih_SymLoadModule64 SymLoadModule=ih_SymLoadModule SymUnloadModule64=ih_SymUnloadModule64 SymGetLineFromAddr64=ih_SymGetLineFromAddr64 SymGetSymFromAddr64=ih_SymGetSymFromAddr64 SymGetSearchPath=ih_SymGetSearchPath SymSetSearchPath=ih_SymSetSearchPath SymEnumerateModules64=ih_SymEnumerateModules64 SymEnumerateSymbols64=ih_SymEnumerateSymbols64 SymRegisterCallback64=ih_SymRegisterCallback64 SymMatchFileName=ih_SymMatchFileName UnDecorateSymbolName=ih_UnDecorateSymbolName EnumerateLoadedModules64=ih_EnumerateLoadedModules64 EnumerateLoadedModules=ih_EnumerateLoadedModules SearchTreeForFile=ih_SearchTreeForFile FindExecutableImage=ih_FindExecutableImage FindDebugInfoFile=ih_FindDebugInfoFile GetTimestampForLoadedLibrary=ih_GetTimestampForLoadedLibrary ImagehlpApiVersion=ih_ImagehlpApiVersion ImagehlpApiVersionEx=ih_ImagehlpApiVersionEx
F(MapFileAndCheckSumA) { size_t n; u8 *b = slurp(P(char, 0), &n); if (!b) return 1; u32 pe = pe_head(b, n); if (pe) *P(u32, 1) = rd4(b + pe + 24 + 64); u64 s = 0; for (size_t i = 0; i + 1 < n; i += 2) { if (pe && (i == pe + 24 + 64 || i == pe + 24 + 66)) continue; s += rd2(b + i); s = (s & 0xffff) + (s >> 16); } if (n & 1) s += b[n - 1]; s = (s & 0xffff) + (s >> 16); s = (s & 0xffff) + (s >> 16); *P(u32, 2) = (u32)s + (u32)n; free(b); return 0; }
F(MapFileAndCheckSumW) { char f[1100]; str_in(arg(c, 0), true, f, sizeof f); u64 a = c->r[RCX]; c->r[RCX] = (u64)f; u64 r = f_MapFileAndCheckSumA(c); c->r[RCX] = a; return r; }
F(CheckSumMappedFile) { u8 *b = P(u8, 0); u32 n = U32(1); u32 pe = pe_head(b, n); if (!pe) return 0; *P(u32, 2) = rd4(b + pe + 24 + 64); u64 s = 0; for (u32 i = 0; i + 1 < n; i += 2) { if (i == pe + 24 + 64 || i == pe + 24 + 66) continue; s += rd2(b + i); s = (s & 0xffff) + (s >> 16); } if (n & 1) s += b[n - 1]; s = (s & 0xffff) + (s >> 16); s = (s & 0xffff) + (s >> 16); *P(u32, 3) = (u32)s + n; return (u64)(b + pe); }
F(ImageLoad) { return fail(c, 50); } F(ImageUnload) { return fail(c, 6); } F(BindImage) { return fail(c, 50); } F(BindImageEx) { return fail(c, 50); } F(ReBaseImage) { return fail(c, 50); } F(ReBaseImage64) { return fail(c, 50); } F(UpdateDebugInfoFile) { return fail(c, 50); }
static u8 *cert_table(u8 *b, size_t n, u32 *size) { u32 pe = pe_head(b, n); if (!pe) return NULL; u32 dd = rd2(b + pe + 24) == 0x20b ? 112 : 96, at = rd4(b + pe + 24 + dd + 32); *size = rd4(b + pe + 24 + dd + 36); return at && *size >= 8 && at < n && *size <= n - at ? b + at : NULL; }
static u8 *file_h(u64 h, size_t *n) { int fd = handle_fd(h); struct stat st; *n = 0; if (fd < 0 || fstat(fd, &st) || st.st_size > 1ll << 31) return NULL; u8 *b = malloc((size_t)st.st_size + 1); size_t k = 0; while (b && k < (size_t)st.st_size) { ssize_t r = pread(fd, b + k, (size_t)st.st_size - k, (off_t)k); if (r <= 0) break; k += (size_t)r; } *n = k; return b; }
static u8 *cert_nth(u8 *t, u32 size, u32 i) { u32 at = 0; while (at + 8 <= size) { u32 l = rd4(t + at); if (l < 8 || l > size - at) return NULL; if (!i--) return t + at; at += (l + 7) & ~7u; } return NULL; }
F(ImageEnumerateCertificates) { size_t n; u8 *b = file_h(arg(c, 0), &n); u32 sz = 0, k = 0, want = U32(1), idx = 0; if (!b) return fail(c, 6); u8 *t = cert_table(b, n, &sz), *e; for (u32 i = 0; t && (e = cert_nth(t, sz, i)); i++) if (want == 0xff || rd2(e + 6) == want) { if (P(u32, 3) && idx < U32(4)) P(u32, 3)[idx] = i; idx++; k++; } if (P(u32, 2)) *P(u32, 2) = k; free(b); return 1; }
static u64 cert_get(Cpu *c, bool head) { size_t n; u8 *b = file_h(arg(c, 0), &n); u32 sz = 0; if (!b) return fail(c, 6); u8 *t = cert_table(b, n, &sz), *e = t ? cert_nth(t, sz, U32(1)) : NULL; if (!e) { free(b); return fail(c, 87); } u8 *o = P(u8, 2); if (head) { memcpy(o, e, 8); free(b); return 1; } u32 l = rd4(e), cap = *P(u32, 3); *P(u32, 3) = l; bool ok = cap >= l && o; if (ok) memcpy(o, e, l); free(b); return ok ? 1 : fail(c, 122); }
F(ImageGetCertificateHeader) { return cert_get(c, true); } F(ImageGetCertificateData) { return cert_get(c, false); } F(ImageAddCertificate) { return fail(c, 5); } F(ImageRemoveCertificate) { return fail(c, 5); } F(ImageGetDigestStream) { return fail(c, 50); }

// ======== wintrust ========
// Không có kho gốc tin cậy đầy đủ, nên tệp có chữ ký chỉ được báo là chưa kiểm được chuỗi tin cậy, không bao giờ báo hợp lệ
// @dll wintrust
static u32 trust(u64 data) { // WINTRUST_DATA: +32 loại, +40 thông tin, +48 việc (2 là đóng)
    u8 *d = (u8 *)data; if (!d || rd4(d) < 48) return 0x80070057u; if (rd4(d + 48) == 2) return 0; if (rd4(d + 32) != 1) return 0x800B0004u; u8 *fi = (u8 *)rd8(d + 40); if (!fi) return 0x80070057u; char f[1100]; size_t n; u32 sz; u8 *b;
    if (rd8(fi + 16)) b = file_h(rd8(fi + 16), &n); else { if (!str_in(rd8(fi + 8), true, f, sizeof f)) return 0x80070057u; b = slurp(f, &n); } if (!b) return 0x80092003u; // CRYPT_E_FILE_ERROR
    u8 *t = cert_table(b, n, &sz), *e = t ? cert_nth(t, sz, 0) : NULL; bool pkcs = e && rd2(e + 6) == 2; bool pe = pe_head(b, n); free(b); return !pe ? 0x800B0003u : pkcs ? 0x800B010Au : 0x800B0100u; } // SUBJECT_FORM_UNKNOWN, CERT_E_CHAINING, TRUST_E_NOSIGNATURE
F(WinVerifyTrust) { u32 r = trust(arg(c, 2)); set_err(c, r); return r; } F(WinVerifyTrustEx) { return f_WinVerifyTrust(c); }
F(WintrustGetRegPolicyFlags) { *P(u32, 0) = 0x23C00; return 0; } E1(WintrustSetRegPolicyFlags, 0) E1(WintrustSetDefaultIncludePEPageHashes, 0) E1(WintrustAddDefaultForUsage, 0) F(WintrustLoadFunctionPointers) { return fail(c, 87); } FAILS(WintrustAddActionID, 5) FAILS(WintrustRemoveActionID, 5)
E1(WTHelperProvDataFromStateData, 0) E1(WTHelperGetProvSignerFromChain, 0) E1(WTHelperGetProvCertFromChain, 0) E1(WTHelperGetProvPrivateDataFromChain, 0) E1(WTHelperCertIsSelfSigned, 0)
// danh mục chữ ký (.cat): kho rỗng
F(CryptCATAdminAcquireContext) { *P(u64, 0) = 0x43415431; return 1; } F(CryptCATAdminAcquireContext2) { *P(u64, 0) = 0x43415431; return 1; } F(CryptCATAdminReleaseContext) { return arg(c, 0) == 0x43415431 ? 1 : fail(c, 87); }
FAILS(CryptCATAdminEnumCatalogFromHash, 1168) F(CryptCATAdminReleaseCatalogContext) { return 1; } FAILS(CryptCATAdminAddCatalog, 5) FAILS(CryptCATAdminRemoveCatalog, 5) FAILS(CryptCATCatalogInfoFromContext, 87) E1(CryptCATOpen, ~0ull) F(CryptCATClose) { return fail(c, 87); } E1(CryptCATEnumerateMember, 0) E1(CryptCATGetMemberInfo, 0) E1(CryptCATEnumerateAttr, 0) E1(CryptCATEnumerateCatAttr, 0) E1(CryptCATGetAttrInfo, 0)
static u64 cat_hash(Cpu *c, u64 h, u32 *len, u8 *out, const char *alg, u32 dl) { size_t n; u8 *b = file_h(h, &n); if (!b) return fail(c, 6); u32 cap = *len; *len = dl; if (!out || cap < dl) { free(b); return out ? fail(c, 122) : 1; } u32 pe = pe_head(b, n); // băm Authenticode: bỏ tổng kiểm, mục thư mục chữ ký và bảng chữ ký
    size_t m = n; if (pe) { u32 dd = rd2(b + pe + 24) == 0x20b ? 112 : 96, ck = pe + 24 + 64, sd = pe + 24 + dd + 32, at = rd4(b + sd); if (at && at < n) m = at; memmove(b + sd, b + sd + 8, m - sd - 8); m -= 8; memmove(b + ck, b + ck + 4, m - ck - 4); m -= 4; }
    u16 w[16]; u64 a = 0; CALL("bcrypt", "BCryptOpenAlgorithmProvider", (u64)&a, (u64)wide(alg, w, 16), 0, 0); u32 st = (u32)CALL("bcrypt", "BCryptHash", a, 0, 0, (u64)b, (u32)m, (u64)out, dl); CALL("bcrypt", "BCryptCloseAlgorithmProvider", a, 0); free(b); return st ? fail(c, 50) : 1; }
F(CryptCATAdminCalcHashFromFileHandle) { return cat_hash(c, arg(c, 0), P(u32, 1), P(u8, 2), "SHA1", 20); } F(CryptCATAdminCalcHashFromFileHandle2) { return cat_hash(c, arg(c, 1), P(u32, 2), P(u8, 3), "SHA256", 32); }
F(IsCatalogFile) { return 0; }

// ======== netapi32: một máy, một người dùng, không thuộc miền nào ========
// @dll netapi32
F(NetApiBufferAllocate) { u64 p = (u64)proc_alloc(U32(0), true); *P(u64, 1) = p; return p ? 0 : 8; } F(NetApiBufferFree) { if (arg(c, 0)) proc_free(P(void, 0)); return 0; } F(NetApiBufferReallocate) { u64 p = (u64)proc_realloc(P(void, 0), U32(1)); *P(u64, 2) = p; return p ? 0 : 8; } F(NetApiBufferSize) { u64 n = proc_size(P(void, 0)); if (n == ~0ull) return 87; *P(u32, 1) = (u32)n; return 0; }
typedef struct { u8 *b; u32 n; u16 *t; } Rec; // khối NetApi: phần cố định rồi tới chữ
static Rec rec(u32 fixed) { Rec r = { proc_alloc(fixed + 4096, true), fixed, NULL }; r.t = (u16 *)(void *)(r.b + ((fixed + 7) & ~7u)); return r; }
static void rec_s(Rec *r, u32 at, const char *s) { wr8(r->b + at, (u64)r->t); r->t += a2w(s, -1, r->t, 600) + 1; }
static void who(Cpu *c, char *user, char *host) { u16 t[260]; u32 n = 260; *user = *host = 0; if ((u32)ADV("GetUserNameW", (u64)t, (u64)&n)) w2a(t, -1, user, 260); n = 260; if ((u32)K32("GetComputerNameW", (u64)t, (u64)&n)) w2a(t, -1, host, 260); }
static bool local_srv(Cpu *c, int i) { char s[260], u[260], h[260]; if (!str_in(arg(c, i), true, s, sizeof s) || !*s) return true; who(c, u, h); char *p = s; while (*p == '\\') p++; return !strcasecmp(p, h) || !strcasecmp(p, "localhost") || !strcmp(p, ".") || !strcmp(p, "127.0.0.1"); }
F(NetWkstaGetInfo) { u32 lv = U32(1); if (lv != 100 && lv != 101 && lv != 102) return 124; if (!local_srv(c, 0)) return 53; char u[260], h[260]; who(c, u, h); Rec r = rec(56); wr4(r.b, 500); rec_s(&r, 8, h); rec_s(&r, 16, "WORKGROUP"); wr4(r.b + 24, 10); wr4(r.b + 28, 0); if (lv > 100) rec_s(&r, 32, ""); if (lv > 101) wr4(r.b + 40, 1); *P(u64, 2) = (u64)r.b; return 0; }
F(NetWkstaUserGetInfo) { u32 lv = U32(1); if (lv != 0 && lv != 1 && lv != 1101) return 124; char u[260], h[260]; who(c, u, h); Rec r = rec(32); if (lv == 1101) rec_s(&r, 0, ""); else { rec_s(&r, 0, u); if (lv) { rec_s(&r, 8, h); rec_s(&r, 16, ""); rec_s(&r, 24, h); } } *P(u64, 2) = (u64)r.b; return 0; }
F(NetWkstaUserEnum) { u32 lv = U32(1); if (lv > 1) return 124; char u[260], h[260]; who(c, u, h); Rec r = rec(32); rec_s(&r, 0, u); if (lv) { rec_s(&r, 8, h); rec_s(&r, 16, ""); rec_s(&r, 24, h); } *P(u64, 2) = (u64)r.b; *P(u32, 4) = *P(u32, 5) = 1; return 0; }
F(NetServerGetInfo) { u32 lv = U32(1); if (lv != 100 && lv != 101) return 124; if (!local_srv(c, 0)) return 53; char u[260], h[260]; who(c, u, h); Rec r = rec(40); wr4(r.b, 500); rec_s(&r, 8, h); if (lv > 100) { wr4(r.b + 16, 10); wr4(r.b + 20, 0); wr4(r.b + 24, 0x1003); rec_s(&r, 32, ""); } *P(u64, 2) = (u64)r.b; return 0; }
static u8 *user_rec(Cpu *c, const char *u, u32 lv) { Rec r = rec(200); (void)c; rec_s(&r, 0, u); char home[400]; snprintf(home, sizeof home, "C:\\users\\%s", u);
    if (lv == 1 || lv == 2 || lv == 3 || lv == 4) { wr4(r.b + 20, 2); rec_s(&r, 24, home); rec_s(&r, 32, ""); wr4(r.b + 40, 0x10201); rec_s(&r, 48, ""); if (lv >= 2) { rec_s(&r, 64, u); rec_s(&r, 72, ""); rec_s(&r, 80, ""); rec_s(&r, 88, ""); wr4(r.b + 100, 0); wr4(r.b + 104, ~0u); wr4(r.b + 108, ~0u); rec_s(&r, 136, ""); } }
    else if (lv == 10 || lv == 11) { rec_s(&r, 8, ""); rec_s(&r, 16, ""); rec_s(&r, 24, u); if (lv == 11) wr4(r.b + 32, 2); } else if (lv == 23) { rec_s(&r, 8, u); rec_s(&r, 16, ""); wr4(r.b + 24, 0x10201); } else if (lv == 20) { rec_s(&r, 8, u); rec_s(&r, 16, ""); wr4(r.b + 24, 0x10201); wr4(r.b + 28, 1001); }
    return r.b; }
static bool user_lv(u32 lv) { return lv <= 4 || lv == 10 || lv == 11 || lv == 20 || lv == 23; }
F(NetUserGetInfo) { char n[260], u[260], h[260]; if (!user_lv(U32(2)) || U32(2) == 23) { if (U32(2) != 23) return 124; } if (!local_srv(c, 0)) return 53; str_in(arg(c, 1), true, n, sizeof n); who(c, u, h); if (strcasecmp(n, u)) return 2221; *P(u64, 3) = (u64)user_rec(c, u, U32(2)); return 0; }
F(NetUserEnum) { char u[260], h[260]; u32 lv = U32(1); if (!user_lv(lv)) return 124; if (!local_srv(c, 0)) return 53; who(c, u, h); *P(u64, 3) = (u64)user_rec(c, u, lv); *P(u32, 5) = *P(u32, 6) = 1; if (P(u32, 7)) *P(u32, 7) = 0; return 0; }
static u64 groups(Cpu *c, u64 name, u64 out, u64 rd, u64 tot, const char *g) { char n[260], u[260], h[260]; str_in(name, true, n, sizeof n); who(c, u, h); char *s = strrchr(n, '\\'); if (strcasecmp(s ? s + 1 : n, u)) return 2221; Rec r = rec(16); rec_s(&r, 0, g); *(u64 *)out = (u64)r.b; *(u32 *)rd = *(u32 *)tot = 1; return 0; }
F(NetUserGetLocalGroups) { return U32(2) ? 124 : groups(c, arg(c, 1), arg(c, 4), arg(c, 6), arg(c, 7), "Users"); } F(NetUserGetGroups) { return U32(2) > 1 ? 124 : groups(c, arg(c, 1), arg(c, 3), arg(c, 5), arg(c, 6), "None"); }
F(NetUserModalsGet) { if (U32(1)) return 124; Rec r = rec(24); wr4(r.b + 4, 42 * 86400); wr4(r.b + 12, ~0u); *P(u64, 2) = (u64)r.b; return 0; }
F(NetGetJoinInformation) { *P(u64, 1) = str_heap("WORKGROUP", true); *P(u32, 2) = 2; return 0; } F(NetGetDCName) { *P(u64, 2) = 0; return 2453; } F(NetGetAnyDCName) { *P(u64, 2) = 0; return 1355; } E2(DsGetDcName, 1355) E1(DsRoleFreeMemory, 0)
F(DsRoleGetPrimaryDomainInformation) { if (U32(1) != 1) return 87; Rec r = rec(48); rec_s(&r, 8, "WORKGROUP"); *P(u64, 2) = (u64)r.b; return 0; } F(NetGetAadJoinInformation) { *P(u64, 1) = 0; return 0; } E1(NetFreeAadJoinInformation, 0)
F(NetShareEnum) { *P(u64, 2) = 0; *P(u32, 4) = *P(u32, 5) = 0; return 0; } E1(NetShareGetInfo, 2310) E1(NetShareAdd, 5) E1(NetShareDel, 2310) E1(NetShareCheck, 2311) E1(NetUserAdd, 5) E1(NetUserDel, 5) E1(NetUserSetInfo, 5) E1(NetUserChangePassword, 5) E1(NetLocalGroupAdd, 5) E1(NetLocalGroupDel, 5) E1(NetLocalGroupAddMembers, 5) E1(NetLocalGroupDelMembers, 5)
F(NetLocalGroupEnum) { if (U32(1)) return 124; Rec r = rec(16); rec_s(&r, 0, "Administrators"); rec_s(&r, 8, "Users"); *P(u64, 2) = (u64)r.b; *P(u32, 4) = *P(u32, 5) = 2; return 0; } E1(NetLocalGroupGetInfo, 2220) E1(NetLocalGroupGetMembers, 2220) E1(NetGroupEnum, 2220) E1(NetGroupGetInfo, 2220) E1(NetGroupGetUsers, 2220)
F(NetServerEnum) { *P(u64, 2) = 0; *P(u32, 4) = *P(u32, 5) = 0; return 6118; } F(NetSessionEnum) { *P(u64, 4) = 0; return 5; } E1(NetScheduleJobEnum, 50) E1(NetScheduleJobAdd, 50) E1(NetStatisticsGet, 2114) E1(NetUseAdd, 53) E1(NetUseDel, 2250) E1(NetUseEnum, 2250) E1(NetUseGetInfo, 2250) E1(NetRemoteTOD, 53)
F(NetQueryDisplayInformation) { *P(u32, 5) = 0; *P(u64, 6) = 0; return 0; } E1(NetValidateName, 0) E1(NetRenameMachineInDomain, 5) E1(NetJoinDomain, 5) E1(NetUnjoinDomain, 2692)
F(Netbios) { u8 *n = P(u8, 0); if (!n) return 0x15; if (n[0] == 0x37) { u8 *b = (u8 *)rd8(n + 8); if (b && rd2(n + 16)) b[0] = 0; n[1] = 0; return 0; } n[1] = 0x23; return 0x23; } // NCBENUM: không có bộ NetBIOS nào

// ======== wldap32: không có máy chủ thư mục ========
// @dll wldap32
E1(LdapGetLastError, 81) E1(LdapMapErrorToWin32, 58) E1(ldap_startup, 0) E1(ldap_cleanup, 0)
// @also wldap32: ldap_init=ld_none ldap_initA=ld_none ldap_initW=ld_none ldap_open=ld_none ldap_openA=ld_none ldap_openW=ld_none ldap_sslinit=ld_none ldap_sslinitA=ld_none ldap_sslinitW=ld_none cldap_open=ld_none cldap_openA=ld_none cldap_openW=ld_none
// @also wldap32: ldap_connect=ld_down ldap_bind_s=ld_down ldap_bind_sA=ld_down ldap_bind_sW=ld_down ldap_simple_bind_s=ld_down ldap_simple_bind_sA=ld_down ldap_simple_bind_sW=ld_down ldap_search_s=ld_down ldap_search_sA=ld_down ldap_search_sW=ld_down ldap_search_ext_s=ld_down ldap_search_ext_sA=ld_down ldap_search_ext_sW=ld_down ldap_search_st=ld_down ldap_result2error=ld_down
// @also wldap32: ldap_unbind=ld_param ldap_unbind_s=ld_param ldap_set_option=ld_param ldap_set_optionW=ld_param ldap_get_option=ld_param ldap_get_optionW=ld_param ldap_count_entries=ld_zero ldap_first_entry=ld_zero ldap_next_entry=ld_zero ldap_get_dn=ld_zero ldap_get_dnA=ld_zero ldap_get_dnW=ld_zero ldap_get_values=ld_zero ldap_get_valuesA=ld_zero ldap_get_valuesW=ld_zero ldap_get_values_len=ld_zero ldap_get_values_lenA=ld_zero ldap_get_values_lenW=ld_zero ldap_first_attribute=ld_zero ldap_first_attributeA=ld_zero ldap_first_attributeW=ld_zero ldap_next_attribute=ld_zero ldap_next_attributeA=ld_zero ldap_next_attributeW=ld_zero
// @also wldap32: ldap_msgfree=ld_zero ldap_memfree=ld_zero ldap_memfreeA=ld_zero ldap_memfreeW=ld_zero ldap_value_free=ld_zero ldap_value_freeA=ld_zero ldap_value_freeW=ld_zero ldap_value_free_len=ld_zero ber_free=ld_zero ber_bvfree=ld_zero ldap_err2string=ld_text ldap_err2stringA=ld_text ldap_err2stringW=ld_textw
// @also wldap32: LdapUTF8ToUnicode=ld_zero LdapUnicodeToUTF8=ld_zero ber_alloc_t=ld_zero ber_bvdup=ld_zero ber_bvecfree=ld_zero ber_first_element=ld_fail ber_flatten=ld_fail ber_init=ld_zero ber_next_element=ld_fail ber_peek_tag=ld_fail ber_printf=ld_fail ber_scanf=ld_fail ber_skip_tag=ld_fail ldap_abandon=ld_down ldap_add=ld_fail ldap_addA=ld_fail ldap_addW=ld_fail ldap_add_ext=ld_down ldap_add_extA=ld_down ldap_add_extW=ld_down ldap_add_ext_s=ld_down ldap_add_ext_sA=ld_down ldap_add_ext_sW=ld_down ldap_add_s=ld_down ldap_add_sA=ld_down ldap_add_sW=ld_down ldap_bind=ld_fail ldap_bindA=ld_fail ldap_bindW=ld_fail ldap_check_filterA=ld_param ldap_check_filterW=ld_param ldap_close_extended_op=ld_down ldap_compare=ld_fail ldap_compareA=ld_fail ldap_compareW=ld_fail ldap_compare_ext=ld_down ldap_compare_extA=ld_down ldap_compare_extW=ld_down ldap_compare_ext_s=ld_down ldap_compare_ext_sA=ld_down ldap_compare_ext_sW=ld_down ldap_compare_s=ld_down ldap_compare_sA=ld_down ldap_compare_sW=ld_down ldap_conn_from_msg=ld_zero ldap_control_free=ld_param ldap_control_freeA=ld_param ldap_control_freeW=ld_param ldap_controls_free=ld_param ldap_controls_freeA=ld_param ldap_controls_freeW=ld_param ldap_count_references=ld_zero ldap_count_values=ld_zero ldap_count_valuesA=ld_zero ldap_count_valuesW=ld_zero ldap_count_values_len=ld_zero ldap_create_page_control=ld_down ldap_create_page_controlA=ld_down ldap_create_page_controlW=ld_down ldap_create_sort_control=ld_down ldap_create_sort_controlA=ld_down ldap_create_sort_controlW=ld_down ldap_create_vlv_controlA=ld_down ldap_create_vlv_controlW=ld_down ldap_delete=ld_fail ldap_deleteA=ld_fail ldap_deleteW=ld_fail ldap_delete_ext=ld_down ldap_delete_extA=ld_down ldap_delete_extW=ld_down ldap_delete_ext_s=ld_down ldap_delete_ext_sA=ld_down ldap_delete_ext_sW=ld_down ldap_delete_s=ld_down ldap_delete_sA=ld_down ldap_delete_sW=ld_down ldap_dn2ufn=ld_zero ldap_dn2ufnA=ld_zero ldap_dn2ufnW=ld_zero ldap_encode_sort_controlA=ld_down ldap_encode_sort_controlW=ld_down ldap_escape_filter_element=ld_param ldap_escape_filter_elementA=ld_param ldap_escape_filter_elementW=ld_param ldap_explode_dn=ld_zero ldap_explode_dnA=ld_zero ldap_explode_dnW=ld_zero ldap_extended_operation=ld_down ldap_extended_operationA=ld_down ldap_extended_operationW=ld_down ldap_extended_operation_sA=ld_down ldap_extended_operation_sW=ld_down ldap_first_reference=ld_zero ldap_free_controls=ld_param ldap_free_controlsA=ld_param ldap_free_controlsW=ld_param ldap_get_next_page=ld_down ldap_get_next_page_s=ld_down ldap_get_optionA=ld_param ldap_get_paged_count=ld_down ldap_modify=ld_fail ldap_modifyA=ld_fail ldap_modifyW=ld_fail ldap_modify_ext=ld_down ldap_modify_extA=ld_down ldap_modify_extW=ld_down ldap_modify_ext_s=ld_down ldap_modify_ext_sA=ld_down ldap_modify_ext_sW=ld_down ldap_modify_s=ld_down ldap_modify_sA=ld_down ldap_modify_sW=ld_down ldap_modrdn=ld_fail ldap_modrdn2=ld_fail ldap_modrdn2A=ld_fail ldap_modrdn2W=ld_fail ldap_modrdn2_s=ld_down ldap_modrdn2_sA=ld_down ldap_modrdn2_sW=ld_down ldap_modrdnA=ld_fail ldap_modrdnW=ld_fail ldap_modrdn_s=ld_down ldap_modrdn_sA=ld_down ldap_modrdn_sW=ld_down ldap_next_reference=ld_zero ldap_parse_extended_resultA=ld_param ldap_parse_extended_resultW=ld_param ldap_parse_page_control=ld_param ldap_parse_page_controlA=ld_param ldap_parse_page_controlW=ld_param ldap_parse_reference=ld_param ldap_parse_referenceA=ld_param ldap_parse_referenceW=ld_param ldap_parse_result=ld_param ldap_parse_resultA=ld_param ldap_parse_resultW=ld_param ldap_parse_sort_control=ld_param ldap_parse_sort_controlA=ld_param ldap_parse_sort_controlW=ld_param ldap_parse_vlv_controlA=ld_param ldap_parse_vlv_controlW=ld_param ldap_perror=ld_zero ldap_rename_ext=ld_down ldap_rename_extA=ld_down ldap_rename_extW=ld_down ldap_rename_ext_s=ld_down ldap_rename_ext_sA=ld_down ldap_rename_ext_sW=ld_down ldap_result=ld_fail ldap_sasl_bindA=ld_down ldap_sasl_bindW=ld_down ldap_sasl_bind_sA=ld_down ldap_sasl_bind_sW=ld_down ldap_search=ld_fail ldap_searchA=ld_fail ldap_searchW=ld_fail ldap_search_abandon_page=ld_down ldap_search_ext=ld_down ldap_search_extA=ld_down ldap_search_extW=ld_down ldap_search_init_page=ld_zero ldap_search_init_pageA=ld_zero ldap_search_init_pageW=ld_zero ldap_search_stA=ld_down ldap_search_stW=ld_down ldap_set_dbg_flags=ld_zero ldap_set_dbg_routine=ld_zero ldap_set_optionA=ld_param ldap_simple_bind=ld_fail ldap_simple_bindA=ld_fail ldap_simple_bindW=ld_fail ldap_start_tls_sA=ld_down ldap_start_tls_sW=ld_down ldap_stop_tls_s=ld_zero ldap_ufn2dn=ld_param ldap_ufn2dnA=ld_param ldap_ufn2dnW=ld_param
static u64 f_ld_fail(Cpu *c UNUSED) { return 0xffffffffu; }
static u64 f_ld_none(Cpu *c) { set_err(c, 1355); return 0; } static u64 f_ld_down(Cpu *c UNUSED) { return 81; } static u64 f_ld_param(Cpu *c UNUSED) { return 89; } static u64 f_ld_zero(Cpu *c UNUSED) { return 0; } static u64 f_ld_text(Cpu *c UNUSED) { return (u64)(U32(0) ? "Server Down" : "Success"); } static u64 f_ld_textw(Cpu *c UNUSED) { static u16 t[2][16]; if (!t[0][0]) { a2w("Success", -1, t[0], 16); a2w("Server Down", -1, t[1], 16); } return (u64)t[U32(0) != 0]; }

// ======== winspool.drv: không có máy in ========
// @dll winspool.drv
static u64 no_printers(Cpu *c) { if (P(u32, 5)) *P(u32, 5) = 0; if (P(u32, 6)) *P(u32, 6) = 0; return 1; }
F(EnumPrintersA) { return no_printers(c); } F(EnumPrintersW) { return no_printers(c); } F(EnumPortsA) { return no_printers(c); } F(EnumPortsW) { return no_printers(c); } F(EnumMonitorsA) { return no_printers(c); } F(EnumMonitorsW) { return no_printers(c); }
F(GetDefaultPrinterA) { return fail(c, 2); } F(GetDefaultPrinterW) { return fail(c, 2); } FAILS2(SetDefaultPrinter, 1801) FAILS2(OpenPrinter, 1801) FAILS2(OpenPrinter2, 1801) FAILS2(AddPrinter, 5) FAILS2(AddPrinterDriver, 5) FAILS2(AddJob, 6) FAILS2(EnumJobs, 6) FAILS2(GetJob, 6) FAILS2(SetJob, 6) FAILS2(GetPrinter, 6) FAILS2(SetPrinter, 6) FAILS2(GetPrinterDriver, 6)
FAILS2(GetPrinterData, 6) FAILS2(EnumPrinterDrivers, 1801) FAILS2(GetForm, 6) FAILS2(EnumForms, 6) FAILS2(StartDocPrinter, 6) FAILS(ClosePrinter, 6) FAILS(StartPagePrinter, 6) FAILS(EndPagePrinter, 6) FAILS(EndDocPrinter, 6) FAILS(AbortPrinter, 6) FAILS(WritePrinter, 6) FAILS(ReadPrinter, 6) FAILS(FlushPrinter, 6) FAILS(ScheduleJob, 6) FAILS(DeletePrinter, 6)
E2(DocumentProperties, ~0u) E2(AdvancedDocumentProperties, 0) E2(DeviceCapabilities, ~0u) FAILS(PrinterProperties, 6) FAILS2(ConnectToPrinterDlg, 1801) FAILS(FindFirstPrinterChangeNotification, 6) FAILS(FindNextPrinterChangeNotification, 6) FAILS(FindClosePrinterChangeNotification, 6)
F(GetPrintProcessorDirectoryA) { const char *s = "C:\\Windows\\system32\\spool\\PRTPROCS\\x64"; *P(u32, 5) = (u32)strlen(s) + 1; if (U32(4) < strlen(s) + 1) return fail(c, 122); strcpy(P(char, 3), s); return 1; } F(GetPrinterDriverDirectoryA) { const char *s = "C:\\Windows\\system32\\spool\\DRIVERS\\x64"; *P(u32, 5) = (u32)strlen(s) + 1; if (U32(4) < strlen(s) + 1) return fail(c, 122); strcpy(P(char, 3), s); return 1; }
FAILS2(ConfigurePort, 50)

// ======== cabinet: đọc tệp .cab, kiểu không nén, MSZIP và LZX ========
typedef struct { const u8 *p, *e; u64 bits; int n; } Bz; // deflate: bit thấp trước
static u32 bz(Bz *b, int k) { while (b->n < k) { b->bits |= (u64)(b->p < b->e ? *b->p : 0) << b->n; if (b->p <= b->e) b->p++; b->n += 8; } u32 v = (u32)(b->bits & ((1ull << k) - 1)); b->bits >>= k; b->n -= k; return v; }
typedef struct { u16 cnt[16], sym[288]; } Hf;
static bool hf_make(Hf *h, const u8 *len, int n) { u16 off[16]; memset(h->cnt, 0, sizeof h->cnt); for (int i = 0; i < n; i++) h->cnt[len[i]]++; h->cnt[0] = 0; int left = 1; for (int i = 1; i < 16; i++) { left = left * 2 - h->cnt[i]; if (left < 0) return false; } off[1] = 0; for (int i = 1; i < 15; i++) off[i + 1] = (u16)(off[i] + h->cnt[i]); for (int i = 0; i < n; i++) if (len[i]) h->sym[off[len[i]]++] = (u16)i; return true; }
static int hf_get(Bz *b, const Hf *h) { int code = 0, first = 0, at = 0; for (int i = 1; i < 16; i++) { code |= (int)bz(b, 1); int k = h->cnt[i]; if (code - k < first) return h->sym[at + code - first]; at += k; first = (first + k) << 1; code <<= 1; } return -1; }
static bool inflate_block(const u8 *in, u32 n, u8 *base, u8 *out, u32 want) { // base..out là 32 KB đã giải trước đó
    static const u16 lb[] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 }, db[] = { 1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577 };
    static const u8 lx[] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 }, ord[] = { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 }; Bz b = { in, in + n, 0, 0 }; u8 *o = out, *end = out + want; Hf l, d;
    for (;;) { u32 last = bz(&b, 1), type = bz(&b, 2); u8 len[320] = { 0 }; if (type == 3) return false;
        if (!type) { bz(&b, b.n & 7); u32 k = bz(&b, 16), nk = bz(&b, 16); if ((k ^ 0xffff) != nk || k > (u32)(end - o)) return false; while (k--) *o++ = (u8)bz(&b, 8); }
        else { if (type == 1) { for (int i = 0; i < 288; i++) len[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8; hf_make(&l, len, 288); memset(len, 5, 30); hf_make(&d, len, 30); }
            else { int nl = (int)bz(&b, 5) + 257, nd = (int)bz(&b, 5) + 1, nc = (int)bz(&b, 4) + 4, i = 0; if (nl > 286 || nd > 30) return false; for (; i < nc; i++) len[ord[i]] = (u8)bz(&b, 3); if (!hf_make(&l, len, 19)) return false; u8 t[320]; for (i = 0; i < nl + nd;) { int s = hf_get(&b, &l); if (s < 0) return false; if (s < 16) t[i++] = (u8)s; else { int rep, v = 0; if (s == 16) { if (!i) return false; v = t[i - 1]; rep = 3 + (int)bz(&b, 2); } else rep = s == 17 ? 3 + (int)bz(&b, 3) : 11 + (int)bz(&b, 7); if (i + rep > nl + nd) return false; while (rep--) t[i++] = (u8)v; } } if (!hf_make(&l, t, nl) || !hf_make(&d, t + nl, nd)) return false; }
            for (;;) { int s = hf_get(&b, &l); if (s < 0 || b.p > b.e + 8) return false; if (s < 256) { if (o >= end) return false; *o++ = (u8)s; continue; } if (s == 256) break; s -= 257; if (s > 28) return false; u32 k = lb[s] + bz(&b, lx[s]); int q = hf_get(&b, &d); if (q < 0 || q > 29) return false; u32 far = db[q] + bz(&b, q < 2 ? 0 : q / 2 - 1); if (far > (u32)(o - base) || k > (u32)(end - o)) return false; while (k--) { *o = *(o - far); o++; } } }
        if (last) return o == end; } }
// LZX của cabinet: cửa sổ 2^15..2^21, bit cao trước theo từng từ 16 bit
typedef struct { u8 *win; u32 size, pos; u32 r[3]; int slots; bool head, e8; u32 e8size, left, type; u8 ml[656], ll[249], al[8]; i32 done; } Lzx;
typedef struct { const u8 *p, *e; u32 bits; int n; } Bx;
static void bx_fill(Bx *b, int k) { while (b->n < k) { u32 v = b->p + 1 < b->e ? rd2(b->p) : 0; b->p += 2; b->bits |= v << (16 - b->n); b->n += 16; } }
static u32 bx(Bx *b, int k) { if (!k) return 0; if (k > 16) { u32 h = bx(b, k - 16); return h << 16 | bx(b, 16); } bx_fill(b, k); u32 v = b->bits >> (32 - k); b->bits <<= k; b->n -= k; return v; }
typedef struct { u16 cnt[17], sym[656]; } Hx;
static bool hx_make(Hx *h, const u8 *len, int n) { u32 off[18]; memset(h->cnt, 0, sizeof h->cnt); for (int i = 0; i < n; i++) h->cnt[len[i]]++; h->cnt[0] = 0; off[1] = 0; for (int i = 1; i < 17; i++) off[i + 1] = off[i] + h->cnt[i]; for (int i = 0; i < n; i++) if (len[i]) h->sym[off[len[i]]++] = (u16)i; int left = 1; for (int i = 1; i < 17; i++) { left = left * 2 - h->cnt[i]; if (left < 0) return false; } return true; }
static int hx_get(Bx *b, const Hx *h) { int code = 0, first = 0, at = 0; for (int i = 1; i < 17; i++) { code |= (int)bx(b, 1); int k = h->cnt[i]; if (code - k < first) return h->sym[at + code - first]; at += k; first = (first + k) << 1; code <<= 1; } return -1; }
static bool lzx_lens(Bx *b, u8 *len, int from, int to) { u8 pl[20]; Hx h; for (int i = 0; i < 20; i++) pl[i] = (u8)bx(b, 4); if (!hx_make(&h, pl, 20)) return false; for (int i = from; i < to;) { int s = hx_get(b, &h), rep = 1, v; if (s < 0) return false; if (s == 17) { rep = 4 + (int)bx(b, 4); v = 0; } else if (s == 18) { rep = 20 + (int)bx(b, 5); v = 0; } else if (s == 19) { rep = 4 + (int)bx(b, 1); s = hx_get(b, &h); if (s < 0 || s > 16) return false; v = (len[i] - s + 17) % 17; } else v = (len[i] - s + 17) % 17; if (i + rep > to) return false; while (rep--) len[i++] = (u8)v; } return true; }
static bool lzx_frame(Lzx *z, const u8 *in, u32 n, u8 *out, u32 want) {
    Bx b = { in, in + n, 0, 0 }; u32 start = z->pos, got = 0, mask = z->size - 1; Hx *m = malloc(3 * sizeof *m), *l = m + 1, *a = m + 2; if (!m) return false; bool ok = false;
    if (!z->head) { z->head = true; if (bx(&b, 1)) { z->e8 = true; z->e8size = bx(&b, 16) << 16; z->e8size |= bx(&b, 16); } }
    if (z->left) { hx_make(m, z->ml, 256 + 8 * z->slots); hx_make(l, z->ll, 249); hx_make(a, z->al, 8); }
    while (got < want) {
        if (!z->left) { z->type = bx(&b, 3); z->left = bx(&b, 24); if (z->type < 1 || z->type > 3) goto out;
            if (z->type == 2) for (int i = 0; i < 8; i++) z->al[i] = (u8)bx(&b, 3);
            if (z->type != 3) { if (!lzx_lens(&b, z->ml, 0, 256) || !lzx_lens(&b, z->ml, 256, 256 + 8 * z->slots) || !lzx_lens(&b, z->ll, 0, 249)) goto out; hx_make(m, z->ml, 256 + 8 * z->slots); hx_make(l, z->ll, 249); hx_make(a, z->al, 8); }
            else { if (b.n >= 16) b.p -= 2 * (b.n / 16); if (b.n % 16 == 0 && b.n < 16) { b.p += 2; } b.bits = 0; b.n = 0; if (b.e - b.p < 12) goto out; for (int i = 0; i < 3; i++, b.p += 4) z->r[i] = rd4(b.p); } }
        if (z->type == 3) { u32 k = z->left < want - got ? z->left : want - got; if ((u64)(b.e - b.p) < k) goto out; for (u32 i = 0; i < k; i++) z->win[(z->pos + i) & mask] = b.p[i]; b.p += k; z->pos += k; got += k; z->left -= k; if (!z->left && k & 1) b.p++; continue; }
        int s = hx_get(&b, m); if (s < 0 || b.p > b.e + 8) goto out; if (s < 256) { z->win[z->pos++ & mask] = (u8)s; got++; z->left--; continue; }
        s -= 256; u32 k = s & 7, slot = (u32)s >> 3, far; if (k == 7) { int q = hx_get(&b, l); if (q < 0) goto out; k += (u32)q; } k += 2;
        if (slot < 3) { far = z->r[slot]; z->r[slot] = z->r[0]; z->r[0] = far; }
        else { u32 ex = slot < 4 ? 0 : slot >= 36 ? 17 : slot / 2 - 1, base = 0; for (u32 i = 0; i < slot; i++) base += 1u << (i < 4 ? 0 : i >= 36 ? 17 : i / 2 - 1); u32 v; if (z->type == 2 && ex >= 3) { v = bx(&b, (int)ex - 3) << 3; int q = hx_get(&b, a); if (q < 0) goto out; v += (u32)q; } else v = bx(&b, (int)ex); far = base + v - 2; z->r[2] = z->r[1]; z->r[1] = z->r[0]; z->r[0] = far; }
        if (k > want - got || k > z->left || far > z->size || !far) goto out; for (u32 i = 0; i < k; i++, z->pos++) z->win[z->pos & mask] = z->win[(z->pos - far) & mask]; got += k; z->left -= k; }
    for (u32 i = 0; i < want; i++) out[i] = z->win[(start + i) & mask];
    if (z->e8 && z->e8size && z->done < 0x40000000 && want > 10) for (u32 i = 0; i < want - 10; i++) if (out[i] == 0xE8) { i32 at = z->done + (i32)i, v = (i32)rd4(out + i + 1); if (v >= -at && v < (i32)z->e8size) wr4(out + i + 1, (u32)(v >= 0 ? v - at : v + (i32)z->e8size)); i += 4; }
    z->done += (i32)want; ok = true;
out: free(m); return ok; }
// mỗi lần giải một thư mục nén (folder) trọn vẹn ra bộ nhớ
static u8 *cab_folder(const u8 *b, size_t n, u32 f, u32 *out_n) {
    u32 at = 36, fl = rd2(b + 30), hr = 0, fr = 0, dr = 0; if (fl & 4) { hr = rd2(b + 36); fr = b[38]; dr = b[39]; at = 40 + hr; } for (int i = 0; i < ((fl & 1 ? 2 : 0) + (fl & 2 ? 2 : 0)); i++) { while (at < n && b[at]) at++; at++; }
    at += f * (8 + fr); if (at + 8 > n) return NULL; u32 d = rd4(b + at), blocks = rd2(b + at + 4), comp = rd2(b + at + 6); u8 *o = malloc(32768ull + blocks * 32768ull + 1); u32 k = 0; if (!o) return NULL; Lzx *z = NULL; bool ok = (comp & 15) < 2 || (comp & 15) == 3;
    if ((comp & 15) == 3) { u32 wb = comp >> 8 & 31; if (wb < 15 || wb > 21) ok = false; else { z = calloc(1, sizeof *z); z->size = 1u << wb; z->win = calloc(1, z->size); z->r[0] = z->r[1] = z->r[2] = 1; static const u8 sl[] = { 30, 32, 34, 36, 38, 42, 50 }; z->slots = sl[wb - 15]; } }
    for (u32 i = 0; ok && i < blocks; i++) { if (d + 8 > n) { ok = false; break; } u32 c = rd2(b + d + 4), u = rd2(b + d + 6); d += 8 + dr; if (d + c > n || u > 32768) { ok = false; break; } u8 *w = o + k; if (!(comp & 15)) { if (c < u) ok = false; else memcpy(w, b + d, u); } else if (z) ok = lzx_frame(z, b + d, c, w, u); else ok = c > 2 && b[d] == 'C' && b[d + 1] == 'K' && inflate_block(b + d + 2, c - 2, k > 32768 ? w - 32768 : o, w, u); d += c; k += u; }
    if (z) { free(z->win); free(z); } if (!ok) { free(o); return NULL; } *out_n = k; return o; }
static bool cab_ok(const u8 *b, size_t n) { return n >= 36 && rd4(b) == 0x4643534D && b[25] == 1; }
// @dll cabinet
typedef struct { u32 magic; u64 alloc, free_, open, read, write, close, seek, erf; } Fdi; enum { FDI_MAGIC = 0x49444656 };
F(FDICreate) { Fdi *f = calloc(1, sizeof *f); *f = (Fdi){ FDI_MAGIC, arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3), arg(c, 4), arg(c, 5), arg(c, 6), arg(c, 8) }; if (P(u32, 8)) memset(P(u32, 8), 0, 12); return (u64)f; }
F(FDIDestroy) { Fdi *f = P(Fdi, 0); if (!f || f->magic != FDI_MAGIC) return fail(c, 6); f->magic = 0; free(f); return 1; } F(FDITruncateCabinet) { return 0; }
static bool fdi_err(Fdi *f, u32 e, u32 os) { if (f->erf) { u32 *p = (u32 *)f->erf; p[0] = e; p[1] = os; p[2] = 1; } return false; }
F(FDIIsCabinet) { Fdi *f = P(Fdi, 0); u8 *h = proc_alloc(40, true); u64 fh = arg(c, 1); u32 at = (u32)guest_call(c, f->seek, 3, (u64[]){ fh, 0, 1 }); u32 n = (u32)guest_call(c, f->read, 3, (u64[]){ fh, (u64)h, 36 }); guest_call(c, f->seek, 3, (u64[]){ fh, at, 0 }); bool ok = n == 36 && cab_ok(h, 36); u32 *o = P(u32, 2); if (ok && o) { o[0] = rd4(h + 8); wr2(o + 1, rd2(h + 26)); wr2((u8 *)o + 6, rd2(h + 28)); wr2(o + 2, rd2(h + 32)); wr2((u8 *)o + 10, rd2(h + 34)); o[3] = rd2(h + 30) >> 2 & 1; o[4] = rd2(h + 30) & 1; o[5] = rd2(h + 30) >> 1 & 1; } proc_free(h); return ok; }
F(FDICopy) { // (h, tên cab, thư mục, cờ, báo, giải mã, dữ liệu)
    Fdi *f = P(Fdi, 0); if (!f || f->magic != FDI_MAGIC) return fail(c, 6); u64 cb = arg(c, 4), pv = arg(c, 6); char *path = proc_alloc(1100, true); snprintf(path, 1100, "%s%s", P(char, 2) ? P(char, 2) : "", P(char, 1)); u64 h = guest_call(c, f->open, 3, (u64[]){ (u64)path, 0x8000, 0x180 }); if ((i64)h == -1 || (u32)h == ~0u) { proc_free(path); return fdi_err(f, 1, 2); } // FDIERROR_CABINET_NOT_FOUND
    size_t n = 0, cap = 1 << 16; u8 *b = proc_alloc(cap, false); for (;;) { if (cap - n < 32768) b = proc_realloc(b, cap *= 2); u32 r = (u32)guest_call(c, f->read, 3, (u64[]){ h, (u64)(b + n), 32768 }); if (!r || r == ~0u) break; n += r; } guest_call(c, f->close, 1, &h);
    bool ok = cab_ok(b, n); u32 err = ok ? 0 : 2; u8 *fd = proc_alloc(64, true); if (ok) { wr8(fd + 32, pv); wr2(fd + 48, rd2(b + 34)); wr2(fd + 46, rd2(b + 32)); wr8(fd + 8, (u64)""); wr8(fd + 16, (u64)""); wr8(fd + 24, arg(c, 2) ? arg(c, 2) : (u64)""); wr2(fd + 50, 0); if ((u32)guest_call(c, cb, 2, (u64[]){ 0, (u64)fd }) == ~0u) ok = false, err = 11; }
    u32 at = ok ? rd4(b + 16) : 0, nf = ok ? rd2(b + 28) : 0, cur = ~0u, fn = 0; u8 *data = NULL;
    for (u32 i = 0; ok && i < nf; i++) { if (at + 17 > n) { ok = false; err = 4; break; } u8 *e = b + at; u32 sz = rd4(e), off = rd4(e + 4), fo = rd2(e + 8); size_t nl = strnlen((char *)e + 16, n - at - 16); if (at + 16 + nl >= n) { ok = false; err = 4; break; } at += 16 + (u32)nl + 1; if (fo >= 0xFFFD) { memset(fd, 0, 64); wr8(fd + 8, (u64)(e + 16)); wr8(fd + 32, pv); guest_call(c, cb, 2, (u64[]){ 1, (u64)fd }); continue; } // tệp nối sang cab khác
        memset(fd, 0, 64); wr4(fd, sz); wr8(fd + 8, (u64)(e + 16)); wr8(fd + 32, pv); wr2(fd + 48, rd2(e + 10)); wr2(fd + 50, rd2(e + 12)); wr2(fd + 52, rd2(e + 14)); wr2(fd + 56, (u16)fo); u64 o = guest_call(c, cb, 2, (u64[]){ 2, (u64)fd }); if (!o) continue; if ((i64)o == -1 || (u32)o == ~0u) { ok = false; err = 11; break; }
        if (fo != cur) { free(data); data = cab_folder(b, n, fo, &fn); cur = fo; } if (!data || off > fn || sz > fn - off) { guest_call(c, f->close, 1, &o); ok = false; err = 7; break; }
        u8 *t = proc_alloc(sz + 1ull, false); memcpy(t, data + off, sz); u32 w = 0; while (w < sz) { u32 k = sz - w < 32768 ? sz - w : 32768, r = (u32)guest_call(c, f->write, 3, (u64[]){ o, (u64)(t + w), k }); if (r != k) break; w += k; } proc_free(t); if (w < sz) { guest_call(c, f->close, 1, &o); ok = false; err = 8; break; }
        wr8(fd + 40, o); wr4(fd, (rd2(e + 14) & 0x40) != 0); if (!(u32)guest_call(c, cb, 2, (u64[]){ 3, (u64)fd })) { ok = false; err = 11; } }
    free(data); proc_free(fd); proc_free(b); proc_free(path); return ok ? (fdi_err(f, 0, 0), 1) : fdi_err(f, err, 0); }
FAILS(FCICreate, 50) FAILS(FCIAddFile, 50) FAILS(FCIFlushCabinet, 50) FAILS(FCIFlushFolder, 50) FAILS(FCIDestroy, 50) F(DllGetVersion) { u32 *o = P(u32, 0); o[1] = 5; o[2] = 0; o[3] = 19041; o[4] = 2; return 0; } F(GetDllVersion) { return (u64)"5.00.19041.1"; }
FAILS(CreateCompressor, 50) FAILS(CreateDecompressor, 50) FAILS(Compress, 6) FAILS(Decompress, 6) FAILS(CloseCompressor, 6) FAILS(CloseDecompressor, 6) FAILS(ResetCompressor, 6) FAILS(ResetDecompressor, 6)
static bool mk_parent(Cpu *c, const char *f) { char d[1200]; u16 t[1200]; snprintf(d, sizeof d, "%s", f); char *e = strrchr(d, '\\'); if (!e) return true; e[1] = 0; (void)t; return (u32)CALL("dbghelp", "MakeSureDirectoryPathExists", (u64)d) != 0; }
static bool spit(const char *win, const u8 *p, u32 n) { char h[4096]; if (!path_host(win, h, sizeof h)) return false; int fd = open(h, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644); if (fd < 0) return false; u32 k = 0; while (k < n) { ssize_t r = write(fd, p + k, n - k); if (r <= 0) break; k += (u32)r; } close(fd); return k == n; }
F(Extract) { // Extract(EXTRACTDEST *, tên cab): bộ cài cũ dùng. EXTRACTDEST: cỡ, *lỗi*..., +0x60 thư mục đích
    return 0x80004001u; }

// ---- SetupIterateCabinet của setupapi, chung bộ giải nén ----
// @dll setupapi
static u64 iterate(Cpu *c, bool w) { // báo mã 0x11 cho từng tệp: 1 bỏ qua, 2 giải ra đích
    char f[1100]; size_t n; if (!str_in(arg(c, 0), w, f, sizeof f)) return fail(c, 87); u8 *b = slurp(f, &n); u64 cb = arg(c, 2), ctx = arg(c, 3); if (!b) return fail(c, 2); if (!cab_ok(b, n)) { free(b); return fail(c, 13); }
    u32 at = rd4(b + 16), nf = rd2(b + 28), cur = ~0u, fn = 0, err = 0; u8 *data = NULL, *fi = proc_alloc(600, true); u64 cabn = str_heap(f, w); // FILE_IN_CABINET_INFO { tên, cỡ, lỗi, ngày, giờ, thuộc tính, đích[260] }
    for (u32 i = 0; !err && i < nf && at + 17 <= n; i++) { u8 *e = b + at; u32 sz = rd4(e), off = rd4(e + 4), fo = rd2(e + 8); size_t nl = strnlen((char *)e + 16, n - at - 16); at += 16 + (u32)nl + 1; if (at > n) { err = 13; break; } memset(fi, 0, 600); u64 nm = str_heap((char *)e + 16, w); wr8(fi, nm); wr4(fi + 8, sz); wr2(fi + 16, rd2(e + 10)); wr2(fi + 18, rd2(e + 12)); wr2(fi + 20, rd2(e + 14)); u32 r = (u32)guest_call(c, cb, 4, (u64[]){ ctx, 0x11, (u64)fi, cabn });
        if (r == 0) err = 995; else if (r == 2) { char d[1100]; str_in((u64)(fi + 22), w, d, sizeof d); if (fo != cur) { free(data); data = cab_folder(b, n, fo, &fn); cur = fo; } if (!data || off > fn || sz > fn - off) err = 13; else if (!mk_parent(c, d) || !spit(d, data + off, sz)) err = 5; else { u8 *fp = proc_alloc(32, true); u64 dn = str_heap(d, w); wr8(fp, cabn); wr8(fp + 8, dn); err = (u32)guest_call(c, cb, 4, (u64[]){ ctx, 0x13, (u64)fp, 0 }); proc_free((void *)dn); proc_free(fp); } } else if (r != 1) err = r; proc_free((void *)nm); }
    free(data); free(b); proc_free(fi); proc_free((void *)cabn); return err ? fail(c, err) : 1; }
F(SetupIterateCabinetA) { return iterate(c, false); } F(SetupIterateCabinetW) { return iterate(c, true); }

// ======== lz32 ========
#define LZ(n, k) static u64 f_lz_##n(Cpu *c) { return pass(c, "kernel32", #n, k); }
LZ(LZOpenFileA, 3) LZ(LZOpenFileW, 3) LZ(LZRead, 3) LZ(LZSeek, 3) LZ(LZClose, 1) LZ(LZCopy, 2) LZ(LZInit, 1) LZ(LZStart, 0) LZ(LZDone, 0) LZ(CopyLZFile, 2) LZ(GetExpandedNameA, 2) LZ(GetExpandedNameW, 2)
// @also lz32: LZOpenFileA=lz_LZOpenFileA LZOpenFileW=lz_LZOpenFileW LZRead=lz_LZRead LZSeek=lz_LZSeek LZClose=lz_LZClose LZCopy=lz_LZCopy LZInit=lz_LZInit LZStart=lz_LZStart LZDone=lz_LZDone CopyLZFile=lz_CopyLZFile GetExpandedNameA=lz_GetExpandedNameA GetExpandedNameW=lz_GetExpandedNameW

// ======== msi: chưa sản phẩm nào được cài qua Windows Installer ========
// @dll msi
E2(MsiInstallProduct, 1619) E2(MsiOpenPackage, 1619) E2(MsiOpenPackageEx, 1619) E2(MsiVerifyPackage, 1619) E2(MsiOpenProduct, 1605) E2(MsiConfigureProduct, 1605) E2(MsiConfigureProductEx, 1605) E2(MsiReinstallProduct, 1605) E2(MsiReinstallFeature, 1605) E2(MsiConfigureFeature, 1605) E2(MsiGetProductInfo, 1605) E2(MsiGetProductInfoEx, 1605)
E2(MsiGetProductProperty, 6) E2(MsiIsProductElevated, 1605) E2(MsiApplyPatch, 1635) E2(MsiGetPatchInfo, 1647) E2(MsiGetFeatureUsage, 1605) E2(MsiGetUserInfo, ~0u) E2(MsiCollectUserInfo, 1605) E2(MsiSourceListAddSource, 1605) E2(MsiSourceListForceResolution, 1605) E2(MsiDetermineApplicablePatches, 1619) E2(MsiAdvertiseProduct, 1619)
static u64 msi_guid(Cpu *c, bool w, u32 miss) { char s[64]; if (!str_in(arg(c, 0), w, s, sizeof s) || strlen(s) != 38 || s[0] != '{' || s[37] != '}') return (u64)(i64)-2; return miss; }
F(MsiQueryProductStateA) { return (u64)(i64)(i32)msi_guid(c, false, ~0u); } F(MsiQueryProductStateW) { return (u64)(i64)(i32)msi_guid(c, true, ~0u); } E2(MsiQueryFeatureState, ~0ull) E2(MsiUseFeature, ~0ull) E2(MsiUseFeatureEx, ~0ull) E2(MsiGetComponentPath, ~0ull) E2(MsiLocateComponent, ~0ull) E2(MsiProvideComponent, 1605) E2(MsiProvideQualifiedComponent, 1607) E2(MsiGetShortcutTarget, 1627)
E2(MsiEnumProducts, 259) E2(MsiEnumProductsEx, 259) E2(MsiEnumRelatedProducts, 259) E2(MsiEnumFeatures, 1605) E2(MsiEnumComponents, 259) E2(MsiEnumClients, 1607) E2(MsiEnumPatches, 259) E2(MsiEnumPatchesEx, 259) E2(MsiEnumComponentQualifiers, 1607) E2(MsiGetProductCode, 1607)
static _Atomic u32 msi_ui = 5; F(MsiSetInternalUI) { u32 v = U32(0) & 0xff; return atomic_exchange(&msi_ui, v ? v : atomic_load(&msi_ui)); } static _Atomic u64 msi_cb; F(MsiSetExternalUIA) { return atomic_exchange(&msi_cb, arg(c, 0)); } F(MsiSetExternalUIW) { return atomic_exchange(&msi_cb, arg(c, 0)); } F(MsiSetExternalUIRecord) { if (P(u64, 3)) *P(u64, 3) = 0; return 0; }
E2(MsiEnableLog, 0) F(MsiCloseHandle) { return arg(c, 0) ? 6 : 0; } E1(MsiCloseAllHandles, 0) E1(MsiGetLastErrorRecord, 0) E1(MsiViewClose, 6) E1(MsiViewFetch, 6) E1(MsiViewExecute, 6) E1(MsiDatabaseCommit, 6) E1(MsiGetActiveDatabase, 0) E1(MsiCreateRecord, 0) E1(MsiRecordGetInteger, 0x80000000u) E1(MsiGetLanguage, 0) E1(MsiGetMode, 0) E1(MsiProcessMessage, ~0ull) E1(MsiSetMode, 6)
F(MsiOpenDatabaseA) { char f[1100]; size_t n; if (!str_in(arg(c, 0), false, f, sizeof f)) return 87; u8 *b = slurp(f, &n); free(b); return b ? 50 : 110; } F(MsiOpenDatabaseW) { char f[1100]; size_t n; if (!str_in(arg(c, 0), true, f, sizeof f)) return 87; u8 *b = slurp(f, &n); free(b); return b ? 50 : 110; }
E2(MsiDatabaseOpenView, 6) E2(MsiGetProperty, 6) E2(MsiSetProperty, 6) E2(MsiDoAction, 1601) E2(MsiEvaluateCondition, 3) E2(MsiGetTargetPath, 6) E2(MsiSetTargetPath, 6) E2(MsiGetSourcePath, 6) E2(MsiRecordGetString, 6) E2(MsiRecordSetString, 6) E2(MsiGetSummaryInformation, 6) E2(MsiFormatRecord, 6) E1(MsiRecordSetInteger, 6) E1(MsiRecordReadStream, 6) E1(MsiRecordDataSize, 0) E1(MsiRecordIsNull, 0) E1(MsiRecordGetFieldCount, ~0u)
static u64 msi_hash(Cpu *c, bool w) { u32 *o = P(u32, 2); char f[1100]; size_t n; if (!o || o[0] != 20 || !str_in(arg(c, 0), w, f, sizeof f)) return 87; if (U32(1)) return 87; u8 *b = slurp(f, &n); if (!b) return 2; u8 x[104]; ADV("MD5Init", (u64)x); ADV("MD5Update", (u64)x, (u64)b, n); ADV("MD5Final", (u64)x); memcpy(o + 1, x + 88, 16); if (!n) memset(o + 1, 0, 16); free(b); return 0; }
F(MsiGetFileHashA) { return msi_hash(c, false); } F(MsiGetFileHashW) { return msi_hash(c, true); }
static u64 msi_ver(Cpu *c, bool w) { char f[1100]; u16 t[1100]; if (!str_in(arg(c, 0), w, f, sizeof f)) return 87; u32 z = 0, n = (u32)CALL("version", "GetFileVersionInfoSizeW", (u64)wide(f, t, 1100), (u64)&z); if (!n) return 1006 + 0 * z; u8 *b = proc_alloc(n + 16ull, true); u64 p = 0; u32 pl = 0; u16 root[2] = { '\\', 0 }; char v[64] = ""; if ((u32)CALL("version", "GetFileVersionInfoW", (u64)t, 0, n, (u64)b) && (u32)CALL("version", "VerQueryValueW", (u64)b, (u64)root, (u64)&p, (u64)&pl) && p) { u32 *x = (u32 *)p; snprintf(v, sizeof v, "%u.%u.%u.%u", x[2] >> 16, x[2] & 0xffff, x[3] >> 16, x[3] & 0xffff); } proc_free(b);
    u32 r = 0; for (int i = 0; i < 2; i++) { u64 o = arg(c, 1 + 2 * i); u32 *k = P(u32, 2 + 2 * i); if (!k) continue; const char *s = i ? "1033" : v; u32 need = str_put(o, *k, s, w); if (o && need > *k) r = 234; *k = need - 1; } return r; }
F(MsiGetFileVersionA) { return msi_ver(c, false); } F(MsiGetFileVersionW) { return msi_ver(c, true); }

// ======== mpr: không có mạng chia sẻ của Windows ========
// @dll mpr
E2(WNetAddConnection, 67) E2(WNetAddConnection2, 67) E2(WNetAddConnection3, 67) E2(WNetUseConnection, 67) E2(WNetCancelConnection, 2250) E2(WNetCancelConnection2, 2250) E2(WNetGetConnection, 2250) E2(WNetOpenEnum, 1222) E2(WNetEnumResource, 6) E1(WNetCloseEnum, 6) E2(WNetGetUniversalName, 2250) E2(WNetGetNetworkInformation, 1222) E2(WNetGetProviderName, 1222) E2(WNetGetResourceInformation, 1222) E2(WNetGetResourceParent, 1222) E1(WNetConnectionDialog, 1222) E1(WNetDisconnectDialog, 1222) E2(WNetConnectionDialog1, 1222) E2(WNetDisconnectDialog1, 1222) E2(WNetRestoreConnection, 0)
static u64 wn_user(Cpu *c, bool w) { char n[300], u[260], h[260]; if (str_in(arg(c, 0), w, n, sizeof n) && *n) return 2250; who(c, u, h); u32 *k = P(u32, 2), cap = *k, need = str_put(arg(c, 1), cap, u, w); if (need > cap) { *k = need; return 234; } return 0; } F(WNetGetUserA) { return wn_user(c, false); } F(WNetGetUserW) { return wn_user(c, true); }
static u64 wn_err(Cpu *c, bool w) { *P(u32, 0) = 0; if (U32(2)) str_put(arg(c, 1), U32(2), "", w); if (U32(4)) str_put(arg(c, 3), U32(4), "", w); return 0; } F(WNetGetLastErrorA) { return wn_err(c, false); } F(WNetGetLastErrorW) { return wn_err(c, true); } F(MultinetGetConnectionPerformanceA) { return 2250; } F(MultinetGetConnectionPerformanceW) { return 2250; }

// ======== wevtapi: dịch vụ nhật ký sự kiện không chạy ========
// @dll wevtapi
FAILS(EvtQuery, 1722) FAILS(EvtSubscribe, 1722) FAILS(EvtOpenLog, 1722) FAILS(EvtOpenSession, 1722) FAILS(EvtOpenChannelEnum, 1722) FAILS(EvtOpenPublisherEnum, 1722) FAILS(EvtOpenPublisherMetadata, 1722) FAILS(EvtOpenChannelConfig, 1722) FAILS(EvtCreateBookmark, 1722) FAILS(EvtCreateRenderContext, 1722) FAILS(EvtClearLog, 1722) FAILS(EvtExportLog, 1722) FAILS(EvtArchiveExportedLog, 1722)
FAILS(EvtNext, 6) FAILS(EvtSeek, 6) FAILS(EvtRender, 6) FAILS(EvtClose, 6) FAILS(EvtCancel, 6) FAILS(EvtUpdateBookmark, 6) FAILS(EvtFormatMessage, 6) FAILS(EvtGetEventInfo, 6) FAILS(EvtGetLogInfo, 6) FAILS(EvtGetQueryInfo, 6) FAILS(EvtNextChannelPath, 6) FAILS(EvtNextPublisherId, 6) FAILS(EvtNextEventMetadata, 6) FAILS(EvtOpenEventMetadataEnum, 6) FAILS(EvtGetPublisherMetadataProperty, 6) FAILS(EvtGetEventMetadataProperty, 6) FAILS(EvtGetChannelConfigProperty, 6) FAILS(EvtSetChannelConfigProperty, 6) FAILS(EvtSaveChannelConfig, 6) FAILS(EvtGetObjectArrayProperty, 6) FAILS(EvtGetObjectArraySize, 6) F(EvtGetExtendedStatus) { if (P(u32, 2)) *P(u32, 2) = 0; return 1168; }

// ======== wer: báo lỗi đang tắt ========
// @dll wer
enum { WER_MAGIC = 0x52455756 };
F(WerReportCreate) { if (!arg(c, 0) || !P(u64, 3) || !U32(1) || U32(1) > 5) return 0x80070057u; u32 *h = calloc(1, 8); *h = WER_MAGIC; *P(u64, 3) = (u64)h; return 0; } static u32 wer_h(u64 h) { return h && !(h & 3) && *(u32 *)h == WER_MAGIC ? 0 : 0x80070006u; }
F(WerReportSetParameter) { return U32(1) > 9 ? 0x80070057u : wer_h(arg(c, 0)); } F(WerReportSetUIOption) { return wer_h(arg(c, 0)); } F(WerReportAddFile) { return wer_h(arg(c, 0)); } F(WerReportAddDump) { return wer_h(arg(c, 0)); } F(WerReportSubmit) { u32 e = wer_h(arg(c, 0)); if (!e && P(u32, 3)) *P(u32, 3) = 5; return e; } // WerDisabled
F(WerReportCloseHandle) { u32 e = wer_h(arg(c, 0)); if (!e) { *P(u32, 0) = 0; free(P(void, 0)); } return e; } E1(WerAddExcludedApplication, 0) E1(WerRemoveExcludedApplication, 0) F(WerpIsDisabled) { return 1; } F(WerStoreOpen) { if (P(u64, 1)) *P(u64, 1) = 0; return 0x80070002u; } E1(WerStoreClose, 0) E1(WerFreeString, 0) E1(WerStoreGetFirstReportKey, 0x80070012u) E1(WerStoreGetNextReportKey, 0x80070012u)

// ======== rstrtmgr: không tiến trình nào khác giữ tệp ========
// @dll rstrtmgr
static _Atomic u32 rm_n; static bool rm_ok(u32 h) { return h && h <= atomic_load(&rm_n); }
F(RmStartSession) { if (!P(u32, 0) || !P(u16, 2) || U32(1)) return 87; if (atomic_load(&rm_n) >= 64) return 353; u32 h = atomic_fetch_add(&rm_n, 1) + 1; char k[40]; snprintf(k, sizeof k, "%08x%08x%08x%08x", h * 2654435761u, (u32)getpid(), (u32)time(NULL), h); a2w(k, -1, P(u16, 2), 33); *P(u32, 0) = h; return 0; } F(RmJoinSession) { return 87; }
F(RmEndSession) { return rm_ok(U32(0)) ? 0 : 6; } F(RmRegisterResources) { return rm_ok(U32(0)) ? 0 : 6; } F(RmGetList) { if (!rm_ok(U32(0))) return 6; if (!P(u32, 1) || !P(u32, 2)) return 87; *P(u32, 1) = *P(u32, 2) = 0; if (P(u32, 4)) *P(u32, 4) = 0; return 0; } F(RmShutdown) { return rm_ok(U32(0)) ? 0 : 6; } F(RmRestart) { return rm_ok(U32(0)) ? 0 : 6; } F(RmCancelCurrentTask) { return rm_ok(U32(0)) ? 0 : 6; } F(RmAddFilter) { return rm_ok(U32(0)) ? 0 : 6; } F(RmRemoveFilter) { return rm_ok(U32(0)) ? 1168 : 6; } F(RmGetFilterList) { if (!rm_ok(U32(0))) return 6; if (P(u32, 3)) *P(u32, 3) = 0; return 0; }

// ======== sfc, apphelp, mscms, bluetoothapis, wlanapi ========
// @dll sfc
F(SfcIsFileProtected) { char f[1100], h[4096]; struct stat st; if (!str_in(arg(c, 1), true, f, sizeof f)) return fail(c, 87); return !strncasecmp(f, "C:\\Windows\\system32\\", 20) && path_host(f, h, sizeof h) && !stat(h, &st) ? 1 : fail(c, 2); } FAILS(SfcGetNextProtectedFile, 259) FAILS(SfcIsKeyProtected, 2) E1(SfcConnectToServer, 0) E1(SfcClose, 0) F(SfpVerifyFile) { return 1; }
// @dll apphelp
F(ApphelpCheckShellObject) { if (P(u64, 2)) *P(u64, 2) = 0; return 1; } F(ApphelpCheckRunApp) { return 0; } F(ApphelpFixMsiPackage) { return 0; } F(ShimFlushCache) { return 1; } E1(SdbInitDatabase, 0) E1(SdbReleaseDatabase, 0) E1(SdbOpenDatabase, 0) E1(SdbCloseDatabase, 0) E1(SdbGetMatchingExe, 0) E1(SdbFindFirstTag, 0) E1(SdbFindNextTag, 0) E1(SdbCreateDatabase, 0) E1(SdbQueryFlagMask, 0) F(SdbGetPermLayerKeys) { return 0; } E1(SdbSetPermLayerKeys, 0) E1(SdbGrabMatchingInfo, 0)
// @dll mscms
static u64 color_dir(Cpu *c, bool w) { const char *s = "C:\\Windows\\system32\\spool\\drivers\\color"; u32 *n = P(u32, 2), k = w ? 2 : 1, cap = *n / k, need = str_put(arg(c, 1), cap, s, w); *n = need * k; return need <= cap && arg(c, 1) ? 1 : fail(c, 122); } F(GetColorDirectoryA) { return color_dir(c, false); } F(GetColorDirectoryW) { return color_dir(c, true); }
FAILS2(OpenColorProfile, 2) F(CloseColorProfile) { return fail(c, 2010); } FAILS2(GetStandardColorSpaceProfile, 2) FAILS2(EnumColorProfiles, 259) FAILS2(InstallColorProfile, 5) FAILS2(UninstallColorProfile, 2) FAILS2(AssociateColorProfileWithDevice, 2) FAILS2(DisassociateColorProfileFromDevice, 2) FAILS2(CreateColorTransform, 2010) FAILS(CreateMultiProfileTransform, 2010) FAILS(DeleteColorTransform, 2016) FAILS(TranslateColors, 2016) FAILS(TranslateBitmapBits, 2016) FAILS(CheckColors, 2016)
FAILS(IsColorProfileValid, 2010) FAILS(IsColorProfileTagPresent, 2010) FAILS(GetColorProfileHeader, 2010) FAILS(GetColorProfileElement, 2010) FAILS(GetColorProfileElementTag, 2010) FAILS(GetColorProfileFromHandle, 2010) FAILS(GetCountColorProfileElements, 2010) FAILS(WcsGetDefaultColorProfile, 2) FAILS(WcsGetDefaultColorProfileSize, 2) F(WcsGetUsePerUserProfiles) { *P(u32, 2) = 0; return 1; } FAILS(WcsOpenColorProfileW, 2) FAILS(WcsOpenColorProfileA, 2) F(WcsGetCalibrationManagementState) { *P(u32, 0) = 0; return 1; }
// @dll bluetoothapis
FAILS(BluetoothFindFirstRadio, 259) FAILS(BluetoothFindNextRadio, 6) FAILS(BluetoothFindRadioClose, 6) FAILS(BluetoothFindFirstDevice, 259) FAILS(BluetoothFindNextDevice, 6) FAILS(BluetoothFindDeviceClose, 6) E1(BluetoothGetRadioInfo, 6) E1(BluetoothGetDeviceInfo, 6) E1(BluetoothAuthenticateDevice, 1167) E1(BluetoothAuthenticateDeviceEx, 1167) E1(BluetoothRemoveDevice, 1168) E1(BluetoothSetServiceState, 1167) E1(BluetoothUpdateDeviceRecord, 87) E1(BluetoothEnumerateInstalledServices, 1167) E1(BluetoothIsConnectable, 0) E1(BluetoothIsDiscoverable, 0) E1(BluetoothEnableDiscovery, 0) E1(BluetoothEnableIncomingConnections, 0) FAILS(BluetoothRegisterForAuthenticationEx, 6) FAILS(BluetoothUnregisterAuthentication, 6) E1(BluetoothGATTGetServices, 0x80070006u) E1(BluetoothGATTGetCharacteristics, 0x80070006u)
// @dll wlanapi
F(WlanOpenHandle) { if (!P(u32, 2) || !P(u64, 3)) return 87; return 1062; } E1(WlanCloseHandle, 6) E1(WlanEnumInterfaces, 6) E1(WlanQueryInterface, 6) E1(WlanSetInterface, 6) E1(WlanScan, 6) E1(WlanGetAvailableNetworkList, 6) E1(WlanGetAvailableNetworkList2, 6) E1(WlanGetNetworkBssList, 6) E1(WlanConnect, 6) E1(WlanDisconnect, 6) E1(WlanGetProfile, 6) E1(WlanGetProfileList, 6) E1(WlanSetProfile, 6) E1(WlanDeleteProfile, 6) E1(WlanRegisterNotification, 6) E1(WlanGetInterfaceCapability, 6) E1(WlanQueryAutoConfigParameter, 6) E1(WlanHostedNetworkQueryStatus, 6) E1(WlanReasonCodeToString, 87)
F(WlanAllocateMemory) { return (u64)proc_alloc(U32(0), true); } F(WlanFreeMemory) { if (arg(c, 0)) proc_free(P(void, 0)); return 0; }
// ==== bảng ====
static const Api api_n2_dll[] = {
    { "dbghelp", "EnumDirTree", f_EnumDirTree, NULL }, { "dbghelp", "EnumDirTreeW", f_EnumDirTreeW, NULL }, { "dbghelp", "SearchTreeForFile", f_SearchTreeForFile, NULL },
    { "dbghelp", "SearchTreeForFileW", f_SearchTreeForFileW, NULL }, { "dbghelp", "FindExecutableImage", f_FindExecutableImage, NULL }, { "dbghelp", "FindExecutableImageEx", f_FindExecutableImageEx, NULL },
    { "dbghelp", "FindExecutableImageExW", f_FindExecutableImageExW, NULL }, { "dbghelp", "FindDebugInfoFile", f_FindDebugInfoFile, NULL }, { "dbghelp", "FindDebugInfoFileEx", f_FindDebugInfoFileEx, NULL },
    { "dbghelp", "ExtensionApiVersion", f_ExtensionApiVersion, NULL }, { "dbghelp", "WinDbgExtensionDllInit", f_WinDbgExtensionDllInit, NULL }, { "dbghelp", "MiniDumpReadDumpStream", f_MiniDumpReadDumpStream, NULL },
    { "dbghelp", "SymAddrIncludeInlineTrace", f_SymAddrIncludeInlineTrace, NULL }, { "dbghelp", "SymEnumSourceLines", f_SymEnumSourceLines, NULL }, { "dbghelp", "SymEnumSourceLinesW", f_SymEnumSourceLinesW, NULL },
    { "dbghelp", "SymEnumTypesByName", f_SymEnumTypesByName, NULL }, { "dbghelp", "SymEnumTypesByNameW", f_SymEnumTypesByNameW, NULL }, { "dbghelp", "SymGetLineFromInlineContext", f_SymGetLineFromInlineContext, NULL },
    { "dbghelp", "SymGetLineFromInlineContextW", f_SymGetLineFromInlineContextW, NULL }, { "dbghelp", "SymGetLineFromName", f_SymGetLineFromName, NULL }, { "dbghelp", "SymGetLineFromName64", f_SymGetLineFromName64, NULL },
    { "dbghelp", "SymGetLineFromNameW64", f_SymGetLineFromNameW64, NULL }, { "dbghelp", "SymGetLineNext", f_SymGetLineNext, NULL }, { "dbghelp", "SymGetLineNextW64", f_SymGetLineNextW64, NULL },
    { "dbghelp", "SymGetLinePrev", f_SymGetLinePrev, NULL }, { "dbghelp", "SymGetLinePrevW64", f_SymGetLinePrevW64, NULL }, { "dbghelp", "SymGetSourceFileToken", f_SymGetSourceFileToken, NULL },
    { "dbghelp", "SymGetSourceFileTokenW", f_SymGetSourceFileTokenW, NULL }, { "dbghelp", "SymGetTypeFromName", f_SymGetTypeFromName, NULL }, { "dbghelp", "SymQueryInlineTrace", f_SymQueryInlineTrace, NULL },
    { "dbghelp", "SymAddSymbolW", f_SymAddSymbolW, NULL }, { "dbghelp", "SymSetScopeFromIndex", f_SymSetScopeFromIndex, NULL }, { "dbghelp", "SymSetScopeFromInlineContext", f_SymSetScopeFromInlineContext, NULL },
    { "dbghelp", "SymRegisterFunctionEntryCallback", f_SymRegisterFunctionEntryCallback, NULL }, { "dbghelp", "SymUnloadModule", f_SymUnloadModule, NULL }, { "dbghelp", "SymGetModuleInfo", f_SymGetModuleInfo, NULL },
    { "dbghelp", "SymFromInlineContextW", f_SymFromInlineContextW, NULL }, { "dbghelp", "SymFromInlineContext", f_SymFromInlineContext, NULL }, { "dbghelp", "SymGetModuleInfoW64", f_SymGetModuleInfoW64, NULL },
    { "dbghelp", "SymGetModuleInfoW", f_SymGetModuleInfoW, NULL }, { "dbghelp", "SymFromNameW", f_SymFromNameW, NULL }, { "dbghelp", "SymFromIndex", f_SymFromIndex, NULL }, { "dbghelp", "SymFromIndexW", f_SymFromIndexW, NULL },
    { "dbghelp", "SymEnumerateSymbols64", f_SymEnumerateSymbols64, NULL }, { "dbghelp", "SymEnumerateSymbols", f_SymEnumerateSymbols, NULL }, { "dbghelp", "SymEnumSymbolsW", f_SymEnumSymbolsW, NULL },
    { "dbghelp", "SymGetSymNext64", f_SymGetSymNext64, NULL }, { "dbghelp", "SymGetSymPrev64", f_SymGetSymPrev64, NULL }, { "dbghelp", "SymGetSymNext", f_SymGetSymNext, NULL },
    { "dbghelp", "SymGetSymPrev", f_SymGetSymPrev, NULL }, { "dbghelp", "SymGetSymFromName64", f_SymGetSymFromName64, NULL }, { "dbghelp", "SymGetSymFromName", f_SymGetSymFromName, NULL },
    { "dbghelp", "SymMatchFileName", f_SymMatchFileName, NULL }, { "dbghelp", "SymMatchFileNameW", f_SymMatchFileNameW, NULL }, { "dbghelp", "SymMatchString", f_SymMatchString, NULL },
    { "dbghelp", "SymMatchStringA", f_SymMatchStringA, NULL }, { "dbghelp", "SymMatchStringW", f_SymMatchStringW, NULL }, { "dbghelp", "SymSetHomeDirectory", f_SymSetHomeDirectory, NULL },
    { "dbghelp", "SymUnDName64", f_SymUnDName64, NULL }, { "dbghelp", "SymUnDName", f_SymUnDName, NULL }, { "dbghelp", "UnDecorateSymbolNameW", f_UnDecorateSymbolNameW, NULL },
    { "dbghelp", "SymSrvGetFileIndexInfo", f_SymSrvGetFileIndexInfo, NULL }, { "dbghelp", "SymSrvGetFileIndexInfoW", f_SymSrvGetFileIndexInfoW, NULL }, { "dbghelp", "SymSrvGetFileIndexes", f_SymSrvGetFileIndexes, NULL },
    { "dbghelp", "SymSrvGetFileIndexesW", f_SymSrvGetFileIndexesW, NULL }, { "imagehlp", "ImageNtHeader", f_ih_ImageNtHeader, NULL }, { "imagehlp", "ImageDirectoryEntryToData", f_ih_ImageDirectoryEntryToData, NULL },
    { "imagehlp", "ImageDirectoryEntryToDataEx", f_ih_ImageDirectoryEntryToDataEx, NULL }, { "imagehlp", "ImageRvaToVa", f_ih_ImageRvaToVa, NULL }, { "imagehlp", "ImageRvaToSection", f_ih_ImageRvaToSection, NULL },
    { "imagehlp", "MakeSureDirectoryPathExists", f_ih_MakeSureDirectoryPathExists, NULL }, { "imagehlp", "StackWalk64", f_ih_StackWalk64, NULL }, { "imagehlp", "StackWalk", f_ih_StackWalk, NULL },
    { "imagehlp", "SymInitialize", f_ih_SymInitialize, NULL }, { "imagehlp", "SymCleanup", f_ih_SymCleanup, NULL }, { "imagehlp", "SymGetOptions", f_ih_SymGetOptions, NULL },
    { "imagehlp", "SymSetOptions", f_ih_SymSetOptions, NULL }, { "imagehlp", "SymFromAddr", f_ih_SymFromAddr, NULL }, { "imagehlp", "SymFromName", f_ih_SymFromName, NULL },
    { "imagehlp", "SymGetModuleBase64", f_ih_SymGetModuleBase64, NULL }, { "imagehlp", "SymGetModuleBase", f_ih_SymGetModuleBase, NULL }, { "imagehlp", "SymFunctionTableAccess64", f_ih_SymFunctionTableAccess64, NULL },
    { "imagehlp", "SymFunctionTableAccess", f_ih_SymFunctionTableAccess, NULL }, { "imagehlp", "SymGetModuleInfo64", f_ih_SymGetModuleInfo64, NULL }, { "imagehlp", "SymGetModuleInfo", f_ih_SymGetModuleInfo, NULL },
    { "imagehlp", "SymLoadModule64", f_ih_SymLoadModule64, NULL }, { "imagehlp", "SymLoadModule", f_ih_SymLoadModule, NULL }, { "imagehlp", "SymUnloadModule64", f_ih_SymUnloadModule64, NULL },
    { "imagehlp", "SymGetLineFromAddr64", f_ih_SymGetLineFromAddr64, NULL }, { "imagehlp", "SymGetSymFromAddr64", f_ih_SymGetSymFromAddr64, NULL }, { "imagehlp", "SymGetSearchPath", f_ih_SymGetSearchPath, NULL },
    { "imagehlp", "SymSetSearchPath", f_ih_SymSetSearchPath, NULL }, { "imagehlp", "SymEnumerateModules64", f_ih_SymEnumerateModules64, NULL }, { "imagehlp", "SymEnumerateSymbols64", f_ih_SymEnumerateSymbols64, NULL },
    { "imagehlp", "SymRegisterCallback64", f_ih_SymRegisterCallback64, NULL }, { "imagehlp", "SymMatchFileName", f_ih_SymMatchFileName, NULL }, { "imagehlp", "UnDecorateSymbolName", f_ih_UnDecorateSymbolName, NULL },
    { "imagehlp", "EnumerateLoadedModules64", f_ih_EnumerateLoadedModules64, NULL }, { "imagehlp", "EnumerateLoadedModules", f_ih_EnumerateLoadedModules, NULL }, { "imagehlp", "SearchTreeForFile", f_ih_SearchTreeForFile, NULL },
    { "imagehlp", "FindExecutableImage", f_ih_FindExecutableImage, NULL }, { "imagehlp", "FindDebugInfoFile", f_ih_FindDebugInfoFile, NULL }, { "imagehlp", "GetTimestampForLoadedLibrary", f_ih_GetTimestampForLoadedLibrary, NULL },
    { "imagehlp", "ImagehlpApiVersion", f_ih_ImagehlpApiVersion, NULL }, { "imagehlp", "ImagehlpApiVersionEx", f_ih_ImagehlpApiVersionEx, NULL }, { "imagehlp", "MapFileAndCheckSumA", f_MapFileAndCheckSumA, NULL },
    { "imagehlp", "MapFileAndCheckSumW", f_MapFileAndCheckSumW, NULL }, { "imagehlp", "CheckSumMappedFile", f_CheckSumMappedFile, NULL }, { "imagehlp", "ImageLoad", f_ImageLoad, NULL },
    { "imagehlp", "ImageUnload", f_ImageUnload, NULL }, { "imagehlp", "BindImage", f_BindImage, NULL }, { "imagehlp", "BindImageEx", f_BindImageEx, NULL }, { "imagehlp", "ReBaseImage", f_ReBaseImage, NULL },
    { "imagehlp", "ReBaseImage64", f_ReBaseImage64, NULL }, { "imagehlp", "UpdateDebugInfoFile", f_UpdateDebugInfoFile, NULL }, { "imagehlp", "ImageEnumerateCertificates", f_ImageEnumerateCertificates, NULL },
    { "imagehlp", "ImageGetCertificateHeader", f_ImageGetCertificateHeader, NULL }, { "imagehlp", "ImageGetCertificateData", f_ImageGetCertificateData, NULL }, { "imagehlp", "ImageAddCertificate", f_ImageAddCertificate, NULL },
    { "imagehlp", "ImageRemoveCertificate", f_ImageRemoveCertificate, NULL }, { "imagehlp", "ImageGetDigestStream", f_ImageGetDigestStream, NULL }, { "wintrust", "WinVerifyTrust", f_WinVerifyTrust, NULL },
    { "wintrust", "WinVerifyTrustEx", f_WinVerifyTrustEx, NULL }, { "wintrust", "WintrustGetRegPolicyFlags", f_WintrustGetRegPolicyFlags, NULL }, { "wintrust", "WintrustSetRegPolicyFlags", f_WintrustSetRegPolicyFlags, NULL },
    { "wintrust", "WintrustSetDefaultIncludePEPageHashes", f_WintrustSetDefaultIncludePEPageHashes, NULL }, { "wintrust", "WintrustAddDefaultForUsage", f_WintrustAddDefaultForUsage, NULL },
    { "wintrust", "WintrustLoadFunctionPointers", f_WintrustLoadFunctionPointers, NULL }, { "wintrust", "WintrustAddActionID", f_WintrustAddActionID, NULL },
    { "wintrust", "WintrustRemoveActionID", f_WintrustRemoveActionID, NULL }, { "wintrust", "WTHelperProvDataFromStateData", f_WTHelperProvDataFromStateData, NULL },
    { "wintrust", "WTHelperGetProvSignerFromChain", f_WTHelperGetProvSignerFromChain, NULL }, { "wintrust", "WTHelperGetProvCertFromChain", f_WTHelperGetProvCertFromChain, NULL },
    { "wintrust", "WTHelperGetProvPrivateDataFromChain", f_WTHelperGetProvPrivateDataFromChain, NULL }, { "wintrust", "WTHelperCertIsSelfSigned", f_WTHelperCertIsSelfSigned, NULL },
    { "wintrust", "CryptCATAdminAcquireContext", f_CryptCATAdminAcquireContext, NULL }, { "wintrust", "CryptCATAdminAcquireContext2", f_CryptCATAdminAcquireContext2, NULL },
    { "wintrust", "CryptCATAdminReleaseContext", f_CryptCATAdminReleaseContext, NULL }, { "wintrust", "CryptCATAdminEnumCatalogFromHash", f_CryptCATAdminEnumCatalogFromHash, NULL },
    { "wintrust", "CryptCATAdminReleaseCatalogContext", f_CryptCATAdminReleaseCatalogContext, NULL }, { "wintrust", "CryptCATAdminAddCatalog", f_CryptCATAdminAddCatalog, NULL },
    { "wintrust", "CryptCATAdminRemoveCatalog", f_CryptCATAdminRemoveCatalog, NULL }, { "wintrust", "CryptCATCatalogInfoFromContext", f_CryptCATCatalogInfoFromContext, NULL }, { "wintrust", "CryptCATOpen", f_CryptCATOpen, NULL },
    { "wintrust", "CryptCATClose", f_CryptCATClose, NULL }, { "wintrust", "CryptCATEnumerateMember", f_CryptCATEnumerateMember, NULL }, { "wintrust", "CryptCATGetMemberInfo", f_CryptCATGetMemberInfo, NULL },
    { "wintrust", "CryptCATEnumerateAttr", f_CryptCATEnumerateAttr, NULL }, { "wintrust", "CryptCATEnumerateCatAttr", f_CryptCATEnumerateCatAttr, NULL }, { "wintrust", "CryptCATGetAttrInfo", f_CryptCATGetAttrInfo, NULL },
    { "wintrust", "CryptCATAdminCalcHashFromFileHandle", f_CryptCATAdminCalcHashFromFileHandle, NULL }, { "wintrust", "CryptCATAdminCalcHashFromFileHandle2", f_CryptCATAdminCalcHashFromFileHandle2, NULL },
    { "wintrust", "IsCatalogFile", f_IsCatalogFile, NULL }, { "netapi32", "NetApiBufferAllocate", f_NetApiBufferAllocate, NULL }, { "netapi32", "NetApiBufferFree", f_NetApiBufferFree, NULL },
    { "netapi32", "NetApiBufferReallocate", f_NetApiBufferReallocate, NULL }, { "netapi32", "NetApiBufferSize", f_NetApiBufferSize, NULL }, { "netapi32", "NetWkstaGetInfo", f_NetWkstaGetInfo, NULL },
    { "netapi32", "NetWkstaUserGetInfo", f_NetWkstaUserGetInfo, NULL }, { "netapi32", "NetWkstaUserEnum", f_NetWkstaUserEnum, NULL }, { "netapi32", "NetServerGetInfo", f_NetServerGetInfo, NULL },
    { "netapi32", "NetUserGetInfo", f_NetUserGetInfo, NULL }, { "netapi32", "NetUserEnum", f_NetUserEnum, NULL }, { "netapi32", "NetUserGetLocalGroups", f_NetUserGetLocalGroups, NULL },
    { "netapi32", "NetUserGetGroups", f_NetUserGetGroups, NULL }, { "netapi32", "NetUserModalsGet", f_NetUserModalsGet, NULL }, { "netapi32", "NetGetJoinInformation", f_NetGetJoinInformation, NULL },
    { "netapi32", "NetGetDCName", f_NetGetDCName, NULL }, { "netapi32", "NetGetAnyDCName", f_NetGetAnyDCName, NULL }, { "netapi32", "DsGetDcNameA", f_DsGetDcNameA, NULL }, { "netapi32", "DsGetDcNameW", f_DsGetDcNameW, NULL },
    { "netapi32", "DsRoleFreeMemory", f_DsRoleFreeMemory, NULL }, { "netapi32", "DsRoleGetPrimaryDomainInformation", f_DsRoleGetPrimaryDomainInformation, NULL },
    { "netapi32", "NetGetAadJoinInformation", f_NetGetAadJoinInformation, NULL }, { "netapi32", "NetFreeAadJoinInformation", f_NetFreeAadJoinInformation, NULL }, { "netapi32", "NetShareEnum", f_NetShareEnum, NULL },
    { "netapi32", "NetShareGetInfo", f_NetShareGetInfo, NULL }, { "netapi32", "NetShareAdd", f_NetShareAdd, NULL }, { "netapi32", "NetShareDel", f_NetShareDel, NULL }, { "netapi32", "NetShareCheck", f_NetShareCheck, NULL },
    { "netapi32", "NetUserAdd", f_NetUserAdd, NULL }, { "netapi32", "NetUserDel", f_NetUserDel, NULL }, { "netapi32", "NetUserSetInfo", f_NetUserSetInfo, NULL },
    { "netapi32", "NetUserChangePassword", f_NetUserChangePassword, NULL }, { "netapi32", "NetLocalGroupAdd", f_NetLocalGroupAdd, NULL }, { "netapi32", "NetLocalGroupDel", f_NetLocalGroupDel, NULL },
    { "netapi32", "NetLocalGroupAddMembers", f_NetLocalGroupAddMembers, NULL }, { "netapi32", "NetLocalGroupDelMembers", f_NetLocalGroupDelMembers, NULL }, { "netapi32", "NetLocalGroupEnum", f_NetLocalGroupEnum, NULL },
    { "netapi32", "NetLocalGroupGetInfo", f_NetLocalGroupGetInfo, NULL }, { "netapi32", "NetLocalGroupGetMembers", f_NetLocalGroupGetMembers, NULL }, { "netapi32", "NetGroupEnum", f_NetGroupEnum, NULL },
    { "netapi32", "NetGroupGetInfo", f_NetGroupGetInfo, NULL }, { "netapi32", "NetGroupGetUsers", f_NetGroupGetUsers, NULL }, { "netapi32", "NetServerEnum", f_NetServerEnum, NULL },
    { "netapi32", "NetSessionEnum", f_NetSessionEnum, NULL }, { "netapi32", "NetScheduleJobEnum", f_NetScheduleJobEnum, NULL }, { "netapi32", "NetScheduleJobAdd", f_NetScheduleJobAdd, NULL },
    { "netapi32", "NetStatisticsGet", f_NetStatisticsGet, NULL }, { "netapi32", "NetUseAdd", f_NetUseAdd, NULL }, { "netapi32", "NetUseDel", f_NetUseDel, NULL }, { "netapi32", "NetUseEnum", f_NetUseEnum, NULL },
    { "netapi32", "NetUseGetInfo", f_NetUseGetInfo, NULL }, { "netapi32", "NetRemoteTOD", f_NetRemoteTOD, NULL }, { "netapi32", "NetQueryDisplayInformation", f_NetQueryDisplayInformation, NULL },
    { "netapi32", "NetValidateName", f_NetValidateName, NULL }, { "netapi32", "NetRenameMachineInDomain", f_NetRenameMachineInDomain, NULL }, { "netapi32", "NetJoinDomain", f_NetJoinDomain, NULL },
    { "netapi32", "NetUnjoinDomain", f_NetUnjoinDomain, NULL }, { "netapi32", "Netbios", f_Netbios, NULL }, { "wldap32", "LdapGetLastError", f_LdapGetLastError, NULL },
    { "wldap32", "LdapUTF8ToUnicode", f_ld_zero, NULL },
    { "wldap32", "LdapUnicodeToUTF8", f_ld_zero, NULL },
    { "wldap32", "ber_alloc_t", f_ld_zero, NULL },
    { "wldap32", "ber_bvdup", f_ld_zero, NULL },
    { "wldap32", "ber_bvecfree", f_ld_zero, NULL },
    { "wldap32", "ber_first_element", f_ld_fail, NULL },
    { "wldap32", "ber_flatten", f_ld_fail, NULL },
    { "wldap32", "ber_init", f_ld_zero, NULL },
    { "wldap32", "ber_next_element", f_ld_fail, NULL },
    { "wldap32", "ber_peek_tag", f_ld_fail, NULL },
    { "wldap32", "ber_printf", f_ld_fail, NULL },
    { "wldap32", "ber_scanf", f_ld_fail, NULL },
    { "wldap32", "ber_skip_tag", f_ld_fail, NULL },
    { "wldap32", "ldap_abandon", f_ld_down, NULL },
    { "wldap32", "ldap_add", f_ld_fail, NULL },
    { "wldap32", "ldap_addA", f_ld_fail, NULL },
    { "wldap32", "ldap_addW", f_ld_fail, NULL },
    { "wldap32", "ldap_add_ext", f_ld_down, NULL },
    { "wldap32", "ldap_add_extA", f_ld_down, NULL },
    { "wldap32", "ldap_add_extW", f_ld_down, NULL },
    { "wldap32", "ldap_add_ext_s", f_ld_down, NULL },
    { "wldap32", "ldap_add_ext_sA", f_ld_down, NULL },
    { "wldap32", "ldap_add_ext_sW", f_ld_down, NULL },
    { "wldap32", "ldap_add_s", f_ld_down, NULL },
    { "wldap32", "ldap_add_sA", f_ld_down, NULL },
    { "wldap32", "ldap_add_sW", f_ld_down, NULL },
    { "wldap32", "ldap_bind", f_ld_fail, NULL },
    { "wldap32", "ldap_bindA", f_ld_fail, NULL },
    { "wldap32", "ldap_bindW", f_ld_fail, NULL },
    { "wldap32", "ldap_check_filterA", f_ld_param, NULL },
    { "wldap32", "ldap_check_filterW", f_ld_param, NULL },
    { "wldap32", "ldap_close_extended_op", f_ld_down, NULL },
    { "wldap32", "ldap_compare", f_ld_fail, NULL },
    { "wldap32", "ldap_compareA", f_ld_fail, NULL },
    { "wldap32", "ldap_compareW", f_ld_fail, NULL },
    { "wldap32", "ldap_compare_ext", f_ld_down, NULL },
    { "wldap32", "ldap_compare_extA", f_ld_down, NULL },
    { "wldap32", "ldap_compare_extW", f_ld_down, NULL },
    { "wldap32", "ldap_compare_ext_s", f_ld_down, NULL },
    { "wldap32", "ldap_compare_ext_sA", f_ld_down, NULL },
    { "wldap32", "ldap_compare_ext_sW", f_ld_down, NULL },
    { "wldap32", "ldap_compare_s", f_ld_down, NULL },
    { "wldap32", "ldap_compare_sA", f_ld_down, NULL },
    { "wldap32", "ldap_compare_sW", f_ld_down, NULL },
    { "wldap32", "ldap_conn_from_msg", f_ld_zero, NULL },
    { "wldap32", "ldap_control_free", f_ld_param, NULL },
    { "wldap32", "ldap_control_freeA", f_ld_param, NULL },
    { "wldap32", "ldap_control_freeW", f_ld_param, NULL },
    { "wldap32", "ldap_controls_free", f_ld_param, NULL },
    { "wldap32", "ldap_controls_freeA", f_ld_param, NULL },
    { "wldap32", "ldap_controls_freeW", f_ld_param, NULL },
    { "wldap32", "ldap_count_references", f_ld_zero, NULL },
    { "wldap32", "ldap_count_values", f_ld_zero, NULL },
    { "wldap32", "ldap_count_valuesA", f_ld_zero, NULL },
    { "wldap32", "ldap_count_valuesW", f_ld_zero, NULL },
    { "wldap32", "ldap_count_values_len", f_ld_zero, NULL },
    { "wldap32", "ldap_create_page_control", f_ld_down, NULL },
    { "wldap32", "ldap_create_page_controlA", f_ld_down, NULL },
    { "wldap32", "ldap_create_page_controlW", f_ld_down, NULL },
    { "wldap32", "ldap_create_sort_control", f_ld_down, NULL },
    { "wldap32", "ldap_create_sort_controlA", f_ld_down, NULL },
    { "wldap32", "ldap_create_sort_controlW", f_ld_down, NULL },
    { "wldap32", "ldap_create_vlv_controlA", f_ld_down, NULL },
    { "wldap32", "ldap_create_vlv_controlW", f_ld_down, NULL },
    { "wldap32", "ldap_delete", f_ld_fail, NULL },
    { "wldap32", "ldap_deleteA", f_ld_fail, NULL },
    { "wldap32", "ldap_deleteW", f_ld_fail, NULL },
    { "wldap32", "ldap_delete_ext", f_ld_down, NULL },
    { "wldap32", "ldap_delete_extA", f_ld_down, NULL },
    { "wldap32", "ldap_delete_extW", f_ld_down, NULL },
    { "wldap32", "ldap_delete_ext_s", f_ld_down, NULL },
    { "wldap32", "ldap_delete_ext_sA", f_ld_down, NULL },
    { "wldap32", "ldap_delete_ext_sW", f_ld_down, NULL },
    { "wldap32", "ldap_delete_s", f_ld_down, NULL },
    { "wldap32", "ldap_delete_sA", f_ld_down, NULL },
    { "wldap32", "ldap_delete_sW", f_ld_down, NULL },
    { "wldap32", "ldap_dn2ufn", f_ld_zero, NULL },
    { "wldap32", "ldap_dn2ufnA", f_ld_zero, NULL },
    { "wldap32", "ldap_dn2ufnW", f_ld_zero, NULL },
    { "wldap32", "ldap_encode_sort_controlA", f_ld_down, NULL },
    { "wldap32", "ldap_encode_sort_controlW", f_ld_down, NULL },
    { "wldap32", "ldap_escape_filter_element", f_ld_param, NULL },
    { "wldap32", "ldap_escape_filter_elementA", f_ld_param, NULL },
    { "wldap32", "ldap_escape_filter_elementW", f_ld_param, NULL },
    { "wldap32", "ldap_explode_dn", f_ld_zero, NULL },
    { "wldap32", "ldap_explode_dnA", f_ld_zero, NULL },
    { "wldap32", "ldap_explode_dnW", f_ld_zero, NULL },
    { "wldap32", "ldap_extended_operation", f_ld_down, NULL },
    { "wldap32", "ldap_extended_operationA", f_ld_down, NULL },
    { "wldap32", "ldap_extended_operationW", f_ld_down, NULL },
    { "wldap32", "ldap_extended_operation_sA", f_ld_down, NULL },
    { "wldap32", "ldap_extended_operation_sW", f_ld_down, NULL },
    { "wldap32", "ldap_first_reference", f_ld_zero, NULL },
    { "wldap32", "ldap_free_controls", f_ld_param, NULL },
    { "wldap32", "ldap_free_controlsA", f_ld_param, NULL },
    { "wldap32", "ldap_free_controlsW", f_ld_param, NULL },
    { "wldap32", "ldap_get_next_page", f_ld_down, NULL },
    { "wldap32", "ldap_get_next_page_s", f_ld_down, NULL },
    { "wldap32", "ldap_get_optionA", f_ld_param, NULL },
    { "wldap32", "ldap_get_paged_count", f_ld_down, NULL },
    { "wldap32", "ldap_modify", f_ld_fail, NULL },
    { "wldap32", "ldap_modifyA", f_ld_fail, NULL },
    { "wldap32", "ldap_modifyW", f_ld_fail, NULL },
    { "wldap32", "ldap_modify_ext", f_ld_down, NULL },
    { "wldap32", "ldap_modify_extA", f_ld_down, NULL },
    { "wldap32", "ldap_modify_extW", f_ld_down, NULL },
    { "wldap32", "ldap_modify_ext_s", f_ld_down, NULL },
    { "wldap32", "ldap_modify_ext_sA", f_ld_down, NULL },
    { "wldap32", "ldap_modify_ext_sW", f_ld_down, NULL },
    { "wldap32", "ldap_modify_s", f_ld_down, NULL },
    { "wldap32", "ldap_modify_sA", f_ld_down, NULL },
    { "wldap32", "ldap_modify_sW", f_ld_down, NULL },
    { "wldap32", "ldap_modrdn", f_ld_fail, NULL },
    { "wldap32", "ldap_modrdn2", f_ld_fail, NULL },
    { "wldap32", "ldap_modrdn2A", f_ld_fail, NULL },
    { "wldap32", "ldap_modrdn2W", f_ld_fail, NULL },
    { "wldap32", "ldap_modrdn2_s", f_ld_down, NULL },
    { "wldap32", "ldap_modrdn2_sA", f_ld_down, NULL },
    { "wldap32", "ldap_modrdn2_sW", f_ld_down, NULL },
    { "wldap32", "ldap_modrdnA", f_ld_fail, NULL },
    { "wldap32", "ldap_modrdnW", f_ld_fail, NULL },
    { "wldap32", "ldap_modrdn_s", f_ld_down, NULL },
    { "wldap32", "ldap_modrdn_sA", f_ld_down, NULL },
    { "wldap32", "ldap_modrdn_sW", f_ld_down, NULL },
    { "wldap32", "ldap_next_reference", f_ld_zero, NULL },
    { "wldap32", "ldap_parse_extended_resultA", f_ld_param, NULL },
    { "wldap32", "ldap_parse_extended_resultW", f_ld_param, NULL },
    { "wldap32", "ldap_parse_page_control", f_ld_param, NULL },
    { "wldap32", "ldap_parse_page_controlA", f_ld_param, NULL },
    { "wldap32", "ldap_parse_page_controlW", f_ld_param, NULL },
    { "wldap32", "ldap_parse_reference", f_ld_param, NULL },
    { "wldap32", "ldap_parse_referenceA", f_ld_param, NULL },
    { "wldap32", "ldap_parse_referenceW", f_ld_param, NULL },
    { "wldap32", "ldap_parse_result", f_ld_param, NULL },
    { "wldap32", "ldap_parse_resultA", f_ld_param, NULL },
    { "wldap32", "ldap_parse_resultW", f_ld_param, NULL },
    { "wldap32", "ldap_parse_sort_control", f_ld_param, NULL },
    { "wldap32", "ldap_parse_sort_controlA", f_ld_param, NULL },
    { "wldap32", "ldap_parse_sort_controlW", f_ld_param, NULL },
    { "wldap32", "ldap_parse_vlv_controlA", f_ld_param, NULL },
    { "wldap32", "ldap_parse_vlv_controlW", f_ld_param, NULL },
    { "wldap32", "ldap_perror", f_ld_zero, NULL },
    { "wldap32", "ldap_rename_ext", f_ld_down, NULL },
    { "wldap32", "ldap_rename_extA", f_ld_down, NULL },
    { "wldap32", "ldap_rename_extW", f_ld_down, NULL },
    { "wldap32", "ldap_rename_ext_s", f_ld_down, NULL },
    { "wldap32", "ldap_rename_ext_sA", f_ld_down, NULL },
    { "wldap32", "ldap_rename_ext_sW", f_ld_down, NULL },
    { "wldap32", "ldap_result", f_ld_fail, NULL },
    { "wldap32", "ldap_sasl_bindA", f_ld_down, NULL },
    { "wldap32", "ldap_sasl_bindW", f_ld_down, NULL },
    { "wldap32", "ldap_sasl_bind_sA", f_ld_down, NULL },
    { "wldap32", "ldap_sasl_bind_sW", f_ld_down, NULL },
    { "wldap32", "ldap_search", f_ld_fail, NULL },
    { "wldap32", "ldap_searchA", f_ld_fail, NULL },
    { "wldap32", "ldap_searchW", f_ld_fail, NULL },
    { "wldap32", "ldap_search_abandon_page", f_ld_down, NULL },
    { "wldap32", "ldap_search_ext", f_ld_down, NULL },
    { "wldap32", "ldap_search_extA", f_ld_down, NULL },
    { "wldap32", "ldap_search_extW", f_ld_down, NULL },
    { "wldap32", "ldap_search_init_page", f_ld_zero, NULL },
    { "wldap32", "ldap_search_init_pageA", f_ld_zero, NULL },
    { "wldap32", "ldap_search_init_pageW", f_ld_zero, NULL },
    { "wldap32", "ldap_search_stA", f_ld_down, NULL },
    { "wldap32", "ldap_search_stW", f_ld_down, NULL },
    { "wldap32", "ldap_set_dbg_flags", f_ld_zero, NULL },
    { "wldap32", "ldap_set_dbg_routine", f_ld_zero, NULL },
    { "wldap32", "ldap_set_optionA", f_ld_param, NULL },
    { "wldap32", "ldap_simple_bind", f_ld_fail, NULL },
    { "wldap32", "ldap_simple_bindA", f_ld_fail, NULL },
    { "wldap32", "ldap_simple_bindW", f_ld_fail, NULL },
    { "wldap32", "ldap_start_tls_sA", f_ld_down, NULL },
    { "wldap32", "ldap_start_tls_sW", f_ld_down, NULL },
    { "wldap32", "ldap_stop_tls_s", f_ld_zero, NULL },
    { "wldap32", "ldap_ufn2dn", f_ld_param, NULL },
    { "wldap32", "ldap_ufn2dnA", f_ld_param, NULL },
    { "wldap32", "ldap_ufn2dnW", f_ld_param, NULL },
    { "wldap32", "LdapMapErrorToWin32", f_LdapMapErrorToWin32, NULL }, { "wldap32", "ldap_startup", f_ldap_startup, NULL }, { "wldap32", "ldap_cleanup", f_ldap_cleanup, NULL }, { "wldap32", "ldap_init", f_ld_none, NULL },
    { "wldap32", "ldap_initA", f_ld_none, NULL }, { "wldap32", "ldap_initW", f_ld_none, NULL }, { "wldap32", "ldap_open", f_ld_none, NULL }, { "wldap32", "ldap_openA", f_ld_none, NULL },
    { "wldap32", "ldap_openW", f_ld_none, NULL }, { "wldap32", "ldap_sslinit", f_ld_none, NULL }, { "wldap32", "ldap_sslinitA", f_ld_none, NULL }, { "wldap32", "ldap_sslinitW", f_ld_none, NULL },
    { "wldap32", "cldap_open", f_ld_none, NULL }, { "wldap32", "cldap_openA", f_ld_none, NULL }, { "wldap32", "cldap_openW", f_ld_none, NULL }, { "wldap32", "ldap_connect", f_ld_down, NULL },
    { "wldap32", "ldap_bind_s", f_ld_down, NULL }, { "wldap32", "ldap_bind_sA", f_ld_down, NULL }, { "wldap32", "ldap_bind_sW", f_ld_down, NULL }, { "wldap32", "ldap_simple_bind_s", f_ld_down, NULL },
    { "wldap32", "ldap_simple_bind_sA", f_ld_down, NULL }, { "wldap32", "ldap_simple_bind_sW", f_ld_down, NULL }, { "wldap32", "ldap_search_s", f_ld_down, NULL }, { "wldap32", "ldap_search_sA", f_ld_down, NULL },
    { "wldap32", "ldap_search_sW", f_ld_down, NULL }, { "wldap32", "ldap_search_ext_s", f_ld_down, NULL }, { "wldap32", "ldap_search_ext_sA", f_ld_down, NULL }, { "wldap32", "ldap_search_ext_sW", f_ld_down, NULL },
    { "wldap32", "ldap_search_st", f_ld_down, NULL }, { "wldap32", "ldap_result2error", f_ld_down, NULL }, { "wldap32", "ldap_unbind", f_ld_param, NULL }, { "wldap32", "ldap_unbind_s", f_ld_param, NULL },
    { "wldap32", "ldap_set_option", f_ld_param, NULL }, { "wldap32", "ldap_set_optionW", f_ld_param, NULL }, { "wldap32", "ldap_get_option", f_ld_param, NULL }, { "wldap32", "ldap_get_optionW", f_ld_param, NULL },
    { "wldap32", "ldap_count_entries", f_ld_zero, NULL }, { "wldap32", "ldap_first_entry", f_ld_zero, NULL }, { "wldap32", "ldap_next_entry", f_ld_zero, NULL }, { "wldap32", "ldap_get_dn", f_ld_zero, NULL },
    { "wldap32", "ldap_get_dnA", f_ld_zero, NULL }, { "wldap32", "ldap_get_dnW", f_ld_zero, NULL }, { "wldap32", "ldap_get_values", f_ld_zero, NULL }, { "wldap32", "ldap_get_valuesA", f_ld_zero, NULL },
    { "wldap32", "ldap_get_valuesW", f_ld_zero, NULL }, { "wldap32", "ldap_get_values_len", f_ld_zero, NULL }, { "wldap32", "ldap_get_values_lenA", f_ld_zero, NULL }, { "wldap32", "ldap_get_values_lenW", f_ld_zero, NULL },
    { "wldap32", "ldap_first_attribute", f_ld_zero, NULL }, { "wldap32", "ldap_first_attributeA", f_ld_zero, NULL }, { "wldap32", "ldap_first_attributeW", f_ld_zero, NULL }, { "wldap32", "ldap_next_attribute", f_ld_zero, NULL },
    { "wldap32", "ldap_next_attributeA", f_ld_zero, NULL }, { "wldap32", "ldap_next_attributeW", f_ld_zero, NULL }, { "wldap32", "ldap_msgfree", f_ld_zero, NULL }, { "wldap32", "ldap_memfree", f_ld_zero, NULL },
    { "wldap32", "ldap_memfreeA", f_ld_zero, NULL }, { "wldap32", "ldap_memfreeW", f_ld_zero, NULL }, { "wldap32", "ldap_value_free", f_ld_zero, NULL }, { "wldap32", "ldap_value_freeA", f_ld_zero, NULL },
    { "wldap32", "ldap_value_freeW", f_ld_zero, NULL }, { "wldap32", "ldap_value_free_len", f_ld_zero, NULL }, { "wldap32", "ber_free", f_ld_zero, NULL }, { "wldap32", "ber_bvfree", f_ld_zero, NULL },
    { "wldap32", "ldap_err2string", f_ld_text, NULL }, { "wldap32", "ldap_err2stringA", f_ld_text, NULL }, { "wldap32", "ldap_err2stringW", f_ld_textw, NULL }, { "winspool.drv", "EnumPrintersA", f_EnumPrintersA, NULL },
    { "winspool.drv", "EnumPrintersW", f_EnumPrintersW, NULL }, { "winspool.drv", "EnumPortsA", f_EnumPortsA, NULL }, { "winspool.drv", "EnumPortsW", f_EnumPortsW, NULL },
    { "winspool.drv", "EnumMonitorsA", f_EnumMonitorsA, NULL }, { "winspool.drv", "EnumMonitorsW", f_EnumMonitorsW, NULL }, { "winspool.drv", "GetDefaultPrinterA", f_GetDefaultPrinterA, NULL },
    { "winspool.drv", "GetDefaultPrinterW", f_GetDefaultPrinterW, NULL }, { "winspool.drv", "SetDefaultPrinterA", f_SetDefaultPrinterA, NULL }, { "winspool.drv", "SetDefaultPrinterW", f_SetDefaultPrinterW, NULL },
    { "winspool.drv", "OpenPrinterA", f_OpenPrinterA, NULL }, { "winspool.drv", "OpenPrinterW", f_OpenPrinterW, NULL }, { "winspool.drv", "OpenPrinter2A", f_OpenPrinter2A, NULL },
    { "winspool.drv", "OpenPrinter2W", f_OpenPrinter2W, NULL }, { "winspool.drv", "AddPrinterA", f_AddPrinterA, NULL }, { "winspool.drv", "AddPrinterW", f_AddPrinterW, NULL },
    { "winspool.drv", "AddPrinterDriverA", f_AddPrinterDriverA, NULL }, { "winspool.drv", "AddPrinterDriverW", f_AddPrinterDriverW, NULL }, { "winspool.drv", "AddJobA", f_AddJobA, NULL },
    { "winspool.drv", "AddJobW", f_AddJobW, NULL }, { "winspool.drv", "EnumJobsA", f_EnumJobsA, NULL }, { "winspool.drv", "EnumJobsW", f_EnumJobsW, NULL }, { "winspool.drv", "GetJobA", f_GetJobA, NULL },
    { "winspool.drv", "GetJobW", f_GetJobW, NULL }, { "winspool.drv", "SetJobA", f_SetJobA, NULL }, { "winspool.drv", "SetJobW", f_SetJobW, NULL }, { "winspool.drv", "GetPrinterA", f_GetPrinterA, NULL },
    { "winspool.drv", "GetPrinterW", f_GetPrinterW, NULL }, { "winspool.drv", "SetPrinterA", f_SetPrinterA, NULL }, { "winspool.drv", "SetPrinterW", f_SetPrinterW, NULL },
    { "winspool.drv", "GetPrinterDriverA", f_GetPrinterDriverA, NULL }, { "winspool.drv", "GetPrinterDriverW", f_GetPrinterDriverW, NULL }, { "winspool.drv", "GetPrinterDataA", f_GetPrinterDataA, NULL },
    { "winspool.drv", "GetPrinterDataW", f_GetPrinterDataW, NULL }, { "winspool.drv", "EnumPrinterDriversA", f_EnumPrinterDriversA, NULL }, { "winspool.drv", "EnumPrinterDriversW", f_EnumPrinterDriversW, NULL },
    { "winspool.drv", "GetFormA", f_GetFormA, NULL }, { "winspool.drv", "GetFormW", f_GetFormW, NULL }, { "winspool.drv", "EnumFormsA", f_EnumFormsA, NULL }, { "winspool.drv", "EnumFormsW", f_EnumFormsW, NULL },
    { "winspool.drv", "StartDocPrinterA", f_StartDocPrinterA, NULL }, { "winspool.drv", "StartDocPrinterW", f_StartDocPrinterW, NULL }, { "winspool.drv", "ClosePrinter", f_ClosePrinter, NULL },
    { "winspool.drv", "StartPagePrinter", f_StartPagePrinter, NULL }, { "winspool.drv", "EndPagePrinter", f_EndPagePrinter, NULL }, { "winspool.drv", "EndDocPrinter", f_EndDocPrinter, NULL },
    { "winspool.drv", "AbortPrinter", f_AbortPrinter, NULL }, { "winspool.drv", "WritePrinter", f_WritePrinter, NULL }, { "winspool.drv", "ReadPrinter", f_ReadPrinter, NULL },
    { "winspool.drv", "FlushPrinter", f_FlushPrinter, NULL }, { "winspool.drv", "ScheduleJob", f_ScheduleJob, NULL }, { "winspool.drv", "DeletePrinter", f_DeletePrinter, NULL },
    { "winspool.drv", "DocumentPropertiesA", f_DocumentPropertiesA, NULL }, { "winspool.drv", "DocumentPropertiesW", f_DocumentPropertiesW, NULL },
    { "winspool.drv", "AdvancedDocumentPropertiesA", f_AdvancedDocumentPropertiesA, NULL }, { "winspool.drv", "AdvancedDocumentPropertiesW", f_AdvancedDocumentPropertiesW, NULL },
    { "winspool.drv", "DeviceCapabilitiesA", f_DeviceCapabilitiesA, NULL }, { "winspool.drv", "DeviceCapabilitiesW", f_DeviceCapabilitiesW, NULL }, { "winspool.drv", "PrinterProperties", f_PrinterProperties, NULL },
    { "winspool.drv", "ConnectToPrinterDlgA", f_ConnectToPrinterDlgA, NULL }, { "winspool.drv", "ConnectToPrinterDlgW", f_ConnectToPrinterDlgW, NULL },
    { "winspool.drv", "FindFirstPrinterChangeNotification", f_FindFirstPrinterChangeNotification, NULL }, { "winspool.drv", "FindNextPrinterChangeNotification", f_FindNextPrinterChangeNotification, NULL },
    { "winspool.drv", "FindClosePrinterChangeNotification", f_FindClosePrinterChangeNotification, NULL }, { "winspool.drv", "GetPrintProcessorDirectoryA", f_GetPrintProcessorDirectoryA, NULL },
    { "winspool.drv", "GetPrinterDriverDirectoryA", f_GetPrinterDriverDirectoryA, NULL }, { "winspool.drv", "ConfigurePortA", f_ConfigurePortA, NULL }, { "winspool.drv", "ConfigurePortW", f_ConfigurePortW, NULL },
    { "cabinet", "FDICreate", f_FDICreate, NULL }, { "cabinet", "FDIDestroy", f_FDIDestroy, NULL }, { "cabinet", "FDITruncateCabinet", f_FDITruncateCabinet, NULL }, { "cabinet", "FDIIsCabinet", f_FDIIsCabinet, NULL },
    { "cabinet", "FDICopy", f_FDICopy, NULL }, { "cabinet", "FCICreate", f_FCICreate, NULL }, { "cabinet", "FCIAddFile", f_FCIAddFile, NULL }, { "cabinet", "FCIFlushCabinet", f_FCIFlushCabinet, NULL },
    { "cabinet", "FCIFlushFolder", f_FCIFlushFolder, NULL }, { "cabinet", "FCIDestroy", f_FCIDestroy, NULL }, { "cabinet", "DllGetVersion", f_DllGetVersion, NULL }, { "cabinet", "GetDllVersion", f_GetDllVersion, NULL },
    { "cabinet", "CreateCompressor", f_CreateCompressor, NULL }, { "cabinet", "CreateDecompressor", f_CreateDecompressor, NULL }, { "cabinet", "Compress", f_Compress, NULL }, { "cabinet", "Decompress", f_Decompress, NULL },
    { "cabinet", "CloseCompressor", f_CloseCompressor, NULL }, { "cabinet", "CloseDecompressor", f_CloseDecompressor, NULL }, { "cabinet", "ResetCompressor", f_ResetCompressor, NULL },
    { "cabinet", "ResetDecompressor", f_ResetDecompressor, NULL }, { "cabinet", "Extract", f_Extract, NULL }, { "setupapi", "SetupIterateCabinetA", f_SetupIterateCabinetA, NULL },
    { "setupapi", "SetupIterateCabinetW", f_SetupIterateCabinetW, NULL }, { "lz32", "LZOpenFileA", f_lz_LZOpenFileA, NULL }, { "lz32", "LZOpenFileW", f_lz_LZOpenFileW, NULL }, { "lz32", "LZRead", f_lz_LZRead, NULL },
    { "lz32", "LZSeek", f_lz_LZSeek, NULL }, { "lz32", "LZClose", f_lz_LZClose, NULL }, { "lz32", "LZCopy", f_lz_LZCopy, NULL }, { "lz32", "LZInit", f_lz_LZInit, NULL }, { "lz32", "LZStart", f_lz_LZStart, NULL },
    { "lz32", "LZDone", f_lz_LZDone, NULL }, { "lz32", "CopyLZFile", f_lz_CopyLZFile, NULL }, { "lz32", "GetExpandedNameA", f_lz_GetExpandedNameA, NULL }, { "lz32", "GetExpandedNameW", f_lz_GetExpandedNameW, NULL },
    { "msi", "MsiInstallProductA", f_MsiInstallProductA, NULL }, { "msi", "MsiInstallProductW", f_MsiInstallProductW, NULL }, { "msi", "MsiOpenPackageA", f_MsiOpenPackageA, NULL },
    { "msi", "MsiOpenPackageW", f_MsiOpenPackageW, NULL }, { "msi", "MsiOpenPackageExA", f_MsiOpenPackageExA, NULL }, { "msi", "MsiOpenPackageExW", f_MsiOpenPackageExW, NULL },
    { "msi", "MsiVerifyPackageA", f_MsiVerifyPackageA, NULL }, { "msi", "MsiVerifyPackageW", f_MsiVerifyPackageW, NULL }, { "msi", "MsiOpenProductA", f_MsiOpenProductA, NULL },
    { "msi", "MsiOpenProductW", f_MsiOpenProductW, NULL }, { "msi", "MsiConfigureProductA", f_MsiConfigureProductA, NULL }, { "msi", "MsiConfigureProductW", f_MsiConfigureProductW, NULL },
    { "msi", "MsiConfigureProductExA", f_MsiConfigureProductExA, NULL }, { "msi", "MsiConfigureProductExW", f_MsiConfigureProductExW, NULL }, { "msi", "MsiReinstallProductA", f_MsiReinstallProductA, NULL },
    { "msi", "MsiReinstallProductW", f_MsiReinstallProductW, NULL }, { "msi", "MsiReinstallFeatureA", f_MsiReinstallFeatureA, NULL }, { "msi", "MsiReinstallFeatureW", f_MsiReinstallFeatureW, NULL },
    { "msi", "MsiConfigureFeatureA", f_MsiConfigureFeatureA, NULL }, { "msi", "MsiConfigureFeatureW", f_MsiConfigureFeatureW, NULL }, { "msi", "MsiGetProductInfoA", f_MsiGetProductInfoA, NULL },
    { "msi", "MsiGetProductInfoW", f_MsiGetProductInfoW, NULL }, { "msi", "MsiGetProductInfoExA", f_MsiGetProductInfoExA, NULL }, { "msi", "MsiGetProductInfoExW", f_MsiGetProductInfoExW, NULL },
    { "msi", "MsiGetProductPropertyA", f_MsiGetProductPropertyA, NULL }, { "msi", "MsiGetProductPropertyW", f_MsiGetProductPropertyW, NULL }, { "msi", "MsiIsProductElevatedA", f_MsiIsProductElevatedA, NULL },
    { "msi", "MsiIsProductElevatedW", f_MsiIsProductElevatedW, NULL }, { "msi", "MsiApplyPatchA", f_MsiApplyPatchA, NULL }, { "msi", "MsiApplyPatchW", f_MsiApplyPatchW, NULL },
    { "msi", "MsiGetPatchInfoA", f_MsiGetPatchInfoA, NULL }, { "msi", "MsiGetPatchInfoW", f_MsiGetPatchInfoW, NULL }, { "msi", "MsiGetFeatureUsageA", f_MsiGetFeatureUsageA, NULL },
    { "msi", "MsiGetFeatureUsageW", f_MsiGetFeatureUsageW, NULL }, { "msi", "MsiGetUserInfoA", f_MsiGetUserInfoA, NULL }, { "msi", "MsiGetUserInfoW", f_MsiGetUserInfoW, NULL },
    { "msi", "MsiCollectUserInfoA", f_MsiCollectUserInfoA, NULL }, { "msi", "MsiCollectUserInfoW", f_MsiCollectUserInfoW, NULL }, { "msi", "MsiSourceListAddSourceA", f_MsiSourceListAddSourceA, NULL },
    { "msi", "MsiSourceListAddSourceW", f_MsiSourceListAddSourceW, NULL }, { "msi", "MsiSourceListForceResolutionA", f_MsiSourceListForceResolutionA, NULL },
    { "msi", "MsiSourceListForceResolutionW", f_MsiSourceListForceResolutionW, NULL }, { "msi", "MsiDetermineApplicablePatchesA", f_MsiDetermineApplicablePatchesA, NULL },
    { "msi", "MsiDetermineApplicablePatchesW", f_MsiDetermineApplicablePatchesW, NULL }, { "msi", "MsiAdvertiseProductA", f_MsiAdvertiseProductA, NULL }, { "msi", "MsiAdvertiseProductW", f_MsiAdvertiseProductW, NULL },
    { "msi", "MsiQueryProductStateA", f_MsiQueryProductStateA, NULL }, { "msi", "MsiQueryProductStateW", f_MsiQueryProductStateW, NULL }, { "msi", "MsiQueryFeatureStateA", f_MsiQueryFeatureStateA, NULL },
    { "msi", "MsiQueryFeatureStateW", f_MsiQueryFeatureStateW, NULL }, { "msi", "MsiUseFeatureA", f_MsiUseFeatureA, NULL }, { "msi", "MsiUseFeatureW", f_MsiUseFeatureW, NULL },
    { "msi", "MsiUseFeatureExA", f_MsiUseFeatureExA, NULL }, { "msi", "MsiUseFeatureExW", f_MsiUseFeatureExW, NULL }, { "msi", "MsiGetComponentPathA", f_MsiGetComponentPathA, NULL },
    { "msi", "MsiGetComponentPathW", f_MsiGetComponentPathW, NULL }, { "msi", "MsiLocateComponentA", f_MsiLocateComponentA, NULL }, { "msi", "MsiLocateComponentW", f_MsiLocateComponentW, NULL },
    { "msi", "MsiProvideComponentA", f_MsiProvideComponentA, NULL }, { "msi", "MsiProvideComponentW", f_MsiProvideComponentW, NULL }, { "msi", "MsiProvideQualifiedComponentA", f_MsiProvideQualifiedComponentA, NULL },
    { "msi", "MsiProvideQualifiedComponentW", f_MsiProvideQualifiedComponentW, NULL }, { "msi", "MsiGetShortcutTargetA", f_MsiGetShortcutTargetA, NULL }, { "msi", "MsiGetShortcutTargetW", f_MsiGetShortcutTargetW, NULL },
    { "msi", "MsiEnumProductsA", f_MsiEnumProductsA, NULL }, { "msi", "MsiEnumProductsW", f_MsiEnumProductsW, NULL }, { "msi", "MsiEnumProductsExA", f_MsiEnumProductsExA, NULL },
    { "msi", "MsiEnumProductsExW", f_MsiEnumProductsExW, NULL }, { "msi", "MsiEnumRelatedProductsA", f_MsiEnumRelatedProductsA, NULL }, { "msi", "MsiEnumRelatedProductsW", f_MsiEnumRelatedProductsW, NULL },
    { "msi", "MsiEnumFeaturesA", f_MsiEnumFeaturesA, NULL }, { "msi", "MsiEnumFeaturesW", f_MsiEnumFeaturesW, NULL }, { "msi", "MsiEnumComponentsA", f_MsiEnumComponentsA, NULL },
    { "msi", "MsiEnumComponentsW", f_MsiEnumComponentsW, NULL }, { "msi", "MsiEnumClientsA", f_MsiEnumClientsA, NULL }, { "msi", "MsiEnumClientsW", f_MsiEnumClientsW, NULL }, { "msi", "MsiEnumPatchesA", f_MsiEnumPatchesA, NULL },
    { "msi", "MsiEnumPatchesW", f_MsiEnumPatchesW, NULL }, { "msi", "MsiEnumPatchesExA", f_MsiEnumPatchesExA, NULL }, { "msi", "MsiEnumPatchesExW", f_MsiEnumPatchesExW, NULL },
    { "msi", "MsiEnumComponentQualifiersA", f_MsiEnumComponentQualifiersA, NULL }, { "msi", "MsiEnumComponentQualifiersW", f_MsiEnumComponentQualifiersW, NULL }, { "msi", "MsiGetProductCodeA", f_MsiGetProductCodeA, NULL },
    { "msi", "MsiGetProductCodeW", f_MsiGetProductCodeW, NULL }, { "msi", "MsiSetInternalUI", f_MsiSetInternalUI, NULL }, { "msi", "MsiSetExternalUIA", f_MsiSetExternalUIA, NULL },
    { "msi", "MsiSetExternalUIW", f_MsiSetExternalUIW, NULL }, { "msi", "MsiSetExternalUIRecord", f_MsiSetExternalUIRecord, NULL }, { "msi", "MsiEnableLogA", f_MsiEnableLogA, NULL },
    { "msi", "MsiEnableLogW", f_MsiEnableLogW, NULL }, { "msi", "MsiCloseHandle", f_MsiCloseHandle, NULL }, { "msi", "MsiCloseAllHandles", f_MsiCloseAllHandles, NULL },
    { "msi", "MsiGetLastErrorRecord", f_MsiGetLastErrorRecord, NULL }, { "msi", "MsiViewClose", f_MsiViewClose, NULL }, { "msi", "MsiViewFetch", f_MsiViewFetch, NULL }, { "msi", "MsiViewExecute", f_MsiViewExecute, NULL },
    { "msi", "MsiDatabaseCommit", f_MsiDatabaseCommit, NULL }, { "msi", "MsiGetActiveDatabase", f_MsiGetActiveDatabase, NULL }, { "msi", "MsiCreateRecord", f_MsiCreateRecord, NULL },
    { "msi", "MsiRecordGetInteger", f_MsiRecordGetInteger, NULL }, { "msi", "MsiGetLanguage", f_MsiGetLanguage, NULL }, { "msi", "MsiGetMode", f_MsiGetMode, NULL }, { "msi", "MsiProcessMessage", f_MsiProcessMessage, NULL },
    { "msi", "MsiSetMode", f_MsiSetMode, NULL }, { "msi", "MsiOpenDatabaseA", f_MsiOpenDatabaseA, NULL }, { "msi", "MsiOpenDatabaseW", f_MsiOpenDatabaseW, NULL }, { "msi", "MsiDatabaseOpenViewA", f_MsiDatabaseOpenViewA, NULL },
    { "msi", "MsiDatabaseOpenViewW", f_MsiDatabaseOpenViewW, NULL }, { "msi", "MsiGetPropertyA", f_MsiGetPropertyA, NULL }, { "msi", "MsiGetPropertyW", f_MsiGetPropertyW, NULL },
    { "msi", "MsiSetPropertyA", f_MsiSetPropertyA, NULL }, { "msi", "MsiSetPropertyW", f_MsiSetPropertyW, NULL }, { "msi", "MsiDoActionA", f_MsiDoActionA, NULL }, { "msi", "MsiDoActionW", f_MsiDoActionW, NULL },
    { "msi", "MsiEvaluateConditionA", f_MsiEvaluateConditionA, NULL }, { "msi", "MsiEvaluateConditionW", f_MsiEvaluateConditionW, NULL }, { "msi", "MsiGetTargetPathA", f_MsiGetTargetPathA, NULL },
    { "msi", "MsiGetTargetPathW", f_MsiGetTargetPathW, NULL }, { "msi", "MsiSetTargetPathA", f_MsiSetTargetPathA, NULL }, { "msi", "MsiSetTargetPathW", f_MsiSetTargetPathW, NULL },
    { "msi", "MsiGetSourcePathA", f_MsiGetSourcePathA, NULL }, { "msi", "MsiGetSourcePathW", f_MsiGetSourcePathW, NULL }, { "msi", "MsiRecordGetStringA", f_MsiRecordGetStringA, NULL },
    { "msi", "MsiRecordGetStringW", f_MsiRecordGetStringW, NULL }, { "msi", "MsiRecordSetStringA", f_MsiRecordSetStringA, NULL }, { "msi", "MsiRecordSetStringW", f_MsiRecordSetStringW, NULL },
    { "msi", "MsiGetSummaryInformationA", f_MsiGetSummaryInformationA, NULL }, { "msi", "MsiGetSummaryInformationW", f_MsiGetSummaryInformationW, NULL }, { "msi", "MsiFormatRecordA", f_MsiFormatRecordA, NULL },
    { "msi", "MsiFormatRecordW", f_MsiFormatRecordW, NULL }, { "msi", "MsiRecordSetInteger", f_MsiRecordSetInteger, NULL }, { "msi", "MsiRecordReadStream", f_MsiRecordReadStream, NULL },
    { "msi", "MsiRecordDataSize", f_MsiRecordDataSize, NULL }, { "msi", "MsiRecordIsNull", f_MsiRecordIsNull, NULL }, { "msi", "MsiRecordGetFieldCount", f_MsiRecordGetFieldCount, NULL },
    { "msi", "MsiGetFileHashA", f_MsiGetFileHashA, NULL }, { "msi", "MsiGetFileHashW", f_MsiGetFileHashW, NULL }, { "msi", "MsiGetFileVersionA", f_MsiGetFileVersionA, NULL },
    { "msi", "MsiGetFileVersionW", f_MsiGetFileVersionW, NULL }, { "mpr", "WNetAddConnectionA", f_WNetAddConnectionA, NULL }, { "mpr", "WNetAddConnectionW", f_WNetAddConnectionW, NULL },
    { "mpr", "WNetAddConnection2A", f_WNetAddConnection2A, NULL }, { "mpr", "WNetAddConnection2W", f_WNetAddConnection2W, NULL }, { "mpr", "WNetAddConnection3A", f_WNetAddConnection3A, NULL },
    { "mpr", "WNetAddConnection3W", f_WNetAddConnection3W, NULL }, { "mpr", "WNetUseConnectionA", f_WNetUseConnectionA, NULL }, { "mpr", "WNetUseConnectionW", f_WNetUseConnectionW, NULL },
    { "mpr", "WNetCancelConnectionA", f_WNetCancelConnectionA, NULL }, { "mpr", "WNetCancelConnectionW", f_WNetCancelConnectionW, NULL }, { "mpr", "WNetCancelConnection2A", f_WNetCancelConnection2A, NULL },
    { "mpr", "WNetCancelConnection2W", f_WNetCancelConnection2W, NULL }, { "mpr", "WNetGetConnectionA", f_WNetGetConnectionA, NULL }, { "mpr", "WNetGetConnectionW", f_WNetGetConnectionW, NULL },
    { "mpr", "WNetOpenEnumA", f_WNetOpenEnumA, NULL }, { "mpr", "WNetOpenEnumW", f_WNetOpenEnumW, NULL }, { "mpr", "WNetEnumResourceA", f_WNetEnumResourceA, NULL }, { "mpr", "WNetEnumResourceW", f_WNetEnumResourceW, NULL },
    { "mpr", "WNetCloseEnum", f_WNetCloseEnum, NULL }, { "mpr", "WNetGetUniversalNameA", f_WNetGetUniversalNameA, NULL }, { "mpr", "WNetGetUniversalNameW", f_WNetGetUniversalNameW, NULL },
    { "mpr", "WNetGetNetworkInformationA", f_WNetGetNetworkInformationA, NULL }, { "mpr", "WNetGetNetworkInformationW", f_WNetGetNetworkInformationW, NULL }, { "mpr", "WNetGetProviderNameA", f_WNetGetProviderNameA, NULL },
    { "mpr", "WNetGetProviderNameW", f_WNetGetProviderNameW, NULL }, { "mpr", "WNetGetResourceInformationA", f_WNetGetResourceInformationA, NULL }, { "mpr", "WNetGetResourceInformationW", f_WNetGetResourceInformationW, NULL },
    { "mpr", "WNetGetResourceParentA", f_WNetGetResourceParentA, NULL }, { "mpr", "WNetGetResourceParentW", f_WNetGetResourceParentW, NULL }, { "mpr", "WNetConnectionDialog", f_WNetConnectionDialog, NULL },
    { "mpr", "WNetDisconnectDialog", f_WNetDisconnectDialog, NULL }, { "mpr", "WNetConnectionDialog1A", f_WNetConnectionDialog1A, NULL }, { "mpr", "WNetConnectionDialog1W", f_WNetConnectionDialog1W, NULL },
    { "mpr", "WNetDisconnectDialog1A", f_WNetDisconnectDialog1A, NULL }, { "mpr", "WNetDisconnectDialog1W", f_WNetDisconnectDialog1W, NULL }, { "mpr", "WNetRestoreConnectionA", f_WNetRestoreConnectionA, NULL },
    { "mpr", "WNetRestoreConnectionW", f_WNetRestoreConnectionW, NULL }, { "mpr", "WNetGetUserA", f_WNetGetUserA, NULL }, { "mpr", "WNetGetUserW", f_WNetGetUserW, NULL }, { "mpr", "WNetGetLastErrorA", f_WNetGetLastErrorA, NULL },
    { "mpr", "WNetGetLastErrorW", f_WNetGetLastErrorW, NULL }, { "mpr", "MultinetGetConnectionPerformanceA", f_MultinetGetConnectionPerformanceA, NULL },
    { "mpr", "MultinetGetConnectionPerformanceW", f_MultinetGetConnectionPerformanceW, NULL }, { "wevtapi", "EvtQuery", f_EvtQuery, NULL }, { "wevtapi", "EvtSubscribe", f_EvtSubscribe, NULL },
    { "wevtapi", "EvtOpenLog", f_EvtOpenLog, NULL }, { "wevtapi", "EvtOpenSession", f_EvtOpenSession, NULL }, { "wevtapi", "EvtOpenChannelEnum", f_EvtOpenChannelEnum, NULL },
    { "wevtapi", "EvtOpenPublisherEnum", f_EvtOpenPublisherEnum, NULL }, { "wevtapi", "EvtOpenPublisherMetadata", f_EvtOpenPublisherMetadata, NULL }, { "wevtapi", "EvtOpenChannelConfig", f_EvtOpenChannelConfig, NULL },
    { "wevtapi", "EvtCreateBookmark", f_EvtCreateBookmark, NULL }, { "wevtapi", "EvtCreateRenderContext", f_EvtCreateRenderContext, NULL }, { "wevtapi", "EvtClearLog", f_EvtClearLog, NULL },
    { "wevtapi", "EvtExportLog", f_EvtExportLog, NULL }, { "wevtapi", "EvtArchiveExportedLog", f_EvtArchiveExportedLog, NULL }, { "wevtapi", "EvtNext", f_EvtNext, NULL }, { "wevtapi", "EvtSeek", f_EvtSeek, NULL },
    { "wevtapi", "EvtRender", f_EvtRender, NULL }, { "wevtapi", "EvtClose", f_EvtClose, NULL }, { "wevtapi", "EvtCancel", f_EvtCancel, NULL }, { "wevtapi", "EvtUpdateBookmark", f_EvtUpdateBookmark, NULL },
    { "wevtapi", "EvtFormatMessage", f_EvtFormatMessage, NULL }, { "wevtapi", "EvtGetEventInfo", f_EvtGetEventInfo, NULL }, { "wevtapi", "EvtGetLogInfo", f_EvtGetLogInfo, NULL },
    { "wevtapi", "EvtGetQueryInfo", f_EvtGetQueryInfo, NULL }, { "wevtapi", "EvtNextChannelPath", f_EvtNextChannelPath, NULL }, { "wevtapi", "EvtNextPublisherId", f_EvtNextPublisherId, NULL },
    { "wevtapi", "EvtNextEventMetadata", f_EvtNextEventMetadata, NULL }, { "wevtapi", "EvtOpenEventMetadataEnum", f_EvtOpenEventMetadataEnum, NULL },
    { "wevtapi", "EvtGetPublisherMetadataProperty", f_EvtGetPublisherMetadataProperty, NULL }, { "wevtapi", "EvtGetEventMetadataProperty", f_EvtGetEventMetadataProperty, NULL },
    { "wevtapi", "EvtGetChannelConfigProperty", f_EvtGetChannelConfigProperty, NULL }, { "wevtapi", "EvtSetChannelConfigProperty", f_EvtSetChannelConfigProperty, NULL },
    { "wevtapi", "EvtSaveChannelConfig", f_EvtSaveChannelConfig, NULL }, { "wevtapi", "EvtGetObjectArrayProperty", f_EvtGetObjectArrayProperty, NULL }, { "wevtapi", "EvtGetObjectArraySize", f_EvtGetObjectArraySize, NULL },
    { "wevtapi", "EvtGetExtendedStatus", f_EvtGetExtendedStatus, NULL }, { "wer", "WerReportCreate", f_WerReportCreate, NULL }, { "wer", "WerReportSetParameter", f_WerReportSetParameter, NULL },
    { "wer", "WerReportSetUIOption", f_WerReportSetUIOption, NULL }, { "wer", "WerReportAddFile", f_WerReportAddFile, NULL }, { "wer", "WerReportAddDump", f_WerReportAddDump, NULL },
    { "wer", "WerReportSubmit", f_WerReportSubmit, NULL }, { "wer", "WerReportCloseHandle", f_WerReportCloseHandle, NULL }, { "wer", "WerAddExcludedApplication", f_WerAddExcludedApplication, NULL },
    { "wer", "WerRemoveExcludedApplication", f_WerRemoveExcludedApplication, NULL }, { "wer", "WerpIsDisabled", f_WerpIsDisabled, NULL }, { "wer", "WerStoreOpen", f_WerStoreOpen, NULL },
    { "wer", "WerStoreClose", f_WerStoreClose, NULL }, { "wer", "WerFreeString", f_WerFreeString, NULL }, { "wer", "WerStoreGetFirstReportKey", f_WerStoreGetFirstReportKey, NULL },
    { "wer", "WerStoreGetNextReportKey", f_WerStoreGetNextReportKey, NULL }, { "rstrtmgr", "RmStartSession", f_RmStartSession, NULL }, { "rstrtmgr", "RmJoinSession", f_RmJoinSession, NULL },
    { "rstrtmgr", "RmEndSession", f_RmEndSession, NULL }, { "rstrtmgr", "RmRegisterResources", f_RmRegisterResources, NULL }, { "rstrtmgr", "RmGetList", f_RmGetList, NULL }, { "rstrtmgr", "RmShutdown", f_RmShutdown, NULL },
    { "rstrtmgr", "RmRestart", f_RmRestart, NULL }, { "rstrtmgr", "RmCancelCurrentTask", f_RmCancelCurrentTask, NULL }, { "rstrtmgr", "RmAddFilter", f_RmAddFilter, NULL }, { "rstrtmgr", "RmRemoveFilter", f_RmRemoveFilter, NULL },
    { "rstrtmgr", "RmGetFilterList", f_RmGetFilterList, NULL }, { "sfc", "SfcIsFileProtected", f_SfcIsFileProtected, NULL }, { "sfc", "SfcGetNextProtectedFile", f_SfcGetNextProtectedFile, NULL },
    { "sfc", "SfcIsKeyProtected", f_SfcIsKeyProtected, NULL }, { "sfc", "SfcConnectToServer", f_SfcConnectToServer, NULL }, { "sfc", "SfcClose", f_SfcClose, NULL }, { "sfc", "SfpVerifyFile", f_SfpVerifyFile, NULL },
    { "apphelp", "ApphelpCheckShellObject", f_ApphelpCheckShellObject, NULL }, { "apphelp", "ApphelpCheckRunApp", f_ApphelpCheckRunApp, NULL }, { "apphelp", "ApphelpFixMsiPackage", f_ApphelpFixMsiPackage, NULL },
    { "apphelp", "ShimFlushCache", f_ShimFlushCache, NULL }, { "apphelp", "SdbInitDatabase", f_SdbInitDatabase, NULL }, { "apphelp", "SdbReleaseDatabase", f_SdbReleaseDatabase, NULL },
    { "apphelp", "SdbOpenDatabase", f_SdbOpenDatabase, NULL }, { "apphelp", "SdbCloseDatabase", f_SdbCloseDatabase, NULL }, { "apphelp", "SdbGetMatchingExe", f_SdbGetMatchingExe, NULL },
    { "apphelp", "SdbFindFirstTag", f_SdbFindFirstTag, NULL }, { "apphelp", "SdbFindNextTag", f_SdbFindNextTag, NULL }, { "apphelp", "SdbCreateDatabase", f_SdbCreateDatabase, NULL },
    { "apphelp", "SdbQueryFlagMask", f_SdbQueryFlagMask, NULL }, { "apphelp", "SdbGetPermLayerKeys", f_SdbGetPermLayerKeys, NULL }, { "apphelp", "SdbSetPermLayerKeys", f_SdbSetPermLayerKeys, NULL },
    { "apphelp", "SdbGrabMatchingInfo", f_SdbGrabMatchingInfo, NULL }, { "mscms", "GetColorDirectoryA", f_GetColorDirectoryA, NULL }, { "mscms", "GetColorDirectoryW", f_GetColorDirectoryW, NULL },
    { "mscms", "OpenColorProfileA", f_OpenColorProfileA, NULL }, { "mscms", "OpenColorProfileW", f_OpenColorProfileW, NULL }, { "mscms", "CloseColorProfile", f_CloseColorProfile, NULL },
    { "mscms", "GetStandardColorSpaceProfileA", f_GetStandardColorSpaceProfileA, NULL }, { "mscms", "GetStandardColorSpaceProfileW", f_GetStandardColorSpaceProfileW, NULL },
    { "mscms", "EnumColorProfilesA", f_EnumColorProfilesA, NULL }, { "mscms", "EnumColorProfilesW", f_EnumColorProfilesW, NULL }, { "mscms", "InstallColorProfileA", f_InstallColorProfileA, NULL },
    { "mscms", "InstallColorProfileW", f_InstallColorProfileW, NULL }, { "mscms", "UninstallColorProfileA", f_UninstallColorProfileA, NULL }, { "mscms", "UninstallColorProfileW", f_UninstallColorProfileW, NULL },
    { "mscms", "AssociateColorProfileWithDeviceA", f_AssociateColorProfileWithDeviceA, NULL }, { "mscms", "AssociateColorProfileWithDeviceW", f_AssociateColorProfileWithDeviceW, NULL },
    { "mscms", "DisassociateColorProfileFromDeviceA", f_DisassociateColorProfileFromDeviceA, NULL }, { "mscms", "DisassociateColorProfileFromDeviceW", f_DisassociateColorProfileFromDeviceW, NULL },
    { "mscms", "CreateColorTransformA", f_CreateColorTransformA, NULL }, { "mscms", "CreateColorTransformW", f_CreateColorTransformW, NULL }, { "mscms", "CreateMultiProfileTransform", f_CreateMultiProfileTransform, NULL },
    { "mscms", "DeleteColorTransform", f_DeleteColorTransform, NULL }, { "mscms", "TranslateColors", f_TranslateColors, NULL }, { "mscms", "TranslateBitmapBits", f_TranslateBitmapBits, NULL },
    { "mscms", "CheckColors", f_CheckColors, NULL }, { "mscms", "IsColorProfileValid", f_IsColorProfileValid, NULL }, { "mscms", "IsColorProfileTagPresent", f_IsColorProfileTagPresent, NULL },
    { "mscms", "GetColorProfileHeader", f_GetColorProfileHeader, NULL }, { "mscms", "GetColorProfileElement", f_GetColorProfileElement, NULL }, { "mscms", "GetColorProfileElementTag", f_GetColorProfileElementTag, NULL },
    { "mscms", "GetColorProfileFromHandle", f_GetColorProfileFromHandle, NULL }, { "mscms", "GetCountColorProfileElements", f_GetCountColorProfileElements, NULL },
    { "mscms", "WcsGetDefaultColorProfile", f_WcsGetDefaultColorProfile, NULL }, { "mscms", "WcsGetDefaultColorProfileSize", f_WcsGetDefaultColorProfileSize, NULL },
    { "mscms", "WcsGetUsePerUserProfiles", f_WcsGetUsePerUserProfiles, NULL }, { "mscms", "WcsOpenColorProfileW", f_WcsOpenColorProfileW, NULL }, { "mscms", "WcsOpenColorProfileA", f_WcsOpenColorProfileA, NULL },
    { "mscms", "WcsGetCalibrationManagementState", f_WcsGetCalibrationManagementState, NULL }, { "bluetoothapis", "BluetoothFindFirstRadio", f_BluetoothFindFirstRadio, NULL },
    { "bluetoothapis", "BluetoothFindNextRadio", f_BluetoothFindNextRadio, NULL }, { "bluetoothapis", "BluetoothFindRadioClose", f_BluetoothFindRadioClose, NULL },
    { "bluetoothapis", "BluetoothFindFirstDevice", f_BluetoothFindFirstDevice, NULL }, { "bluetoothapis", "BluetoothFindNextDevice", f_BluetoothFindNextDevice, NULL },
    { "bluetoothapis", "BluetoothFindDeviceClose", f_BluetoothFindDeviceClose, NULL }, { "bluetoothapis", "BluetoothGetRadioInfo", f_BluetoothGetRadioInfo, NULL },
    { "bluetoothapis", "BluetoothGetDeviceInfo", f_BluetoothGetDeviceInfo, NULL }, { "bluetoothapis", "BluetoothAuthenticateDevice", f_BluetoothAuthenticateDevice, NULL },
    { "bluetoothapis", "BluetoothAuthenticateDeviceEx", f_BluetoothAuthenticateDeviceEx, NULL }, { "bluetoothapis", "BluetoothRemoveDevice", f_BluetoothRemoveDevice, NULL },
    { "bluetoothapis", "BluetoothSetServiceState", f_BluetoothSetServiceState, NULL }, { "bluetoothapis", "BluetoothUpdateDeviceRecord", f_BluetoothUpdateDeviceRecord, NULL },
    { "bluetoothapis", "BluetoothEnumerateInstalledServices", f_BluetoothEnumerateInstalledServices, NULL }, { "bluetoothapis", "BluetoothIsConnectable", f_BluetoothIsConnectable, NULL },
    { "bluetoothapis", "BluetoothIsDiscoverable", f_BluetoothIsDiscoverable, NULL }, { "bluetoothapis", "BluetoothEnableDiscovery", f_BluetoothEnableDiscovery, NULL },
    { "bluetoothapis", "BluetoothEnableIncomingConnections", f_BluetoothEnableIncomingConnections, NULL }, { "bluetoothapis", "BluetoothRegisterForAuthenticationEx", f_BluetoothRegisterForAuthenticationEx, NULL },
    { "bluetoothapis", "BluetoothUnregisterAuthentication", f_BluetoothUnregisterAuthentication, NULL }, { "bluetoothapis", "BluetoothGATTGetServices", f_BluetoothGATTGetServices, NULL },
    { "bluetoothapis", "BluetoothGATTGetCharacteristics", f_BluetoothGATTGetCharacteristics, NULL }, { "wlanapi", "WlanOpenHandle", f_WlanOpenHandle, NULL }, { "wlanapi", "WlanCloseHandle", f_WlanCloseHandle, NULL },
    { "wlanapi", "WlanEnumInterfaces", f_WlanEnumInterfaces, NULL }, { "wlanapi", "WlanQueryInterface", f_WlanQueryInterface, NULL }, { "wlanapi", "WlanSetInterface", f_WlanSetInterface, NULL },
    { "wlanapi", "WlanScan", f_WlanScan, NULL }, { "wlanapi", "WlanGetAvailableNetworkList", f_WlanGetAvailableNetworkList, NULL }, { "wlanapi", "WlanGetAvailableNetworkList2", f_WlanGetAvailableNetworkList2, NULL },
    { "wlanapi", "WlanGetNetworkBssList", f_WlanGetNetworkBssList, NULL }, { "wlanapi", "WlanConnect", f_WlanConnect, NULL }, { "wlanapi", "WlanDisconnect", f_WlanDisconnect, NULL },
    { "wlanapi", "WlanGetProfile", f_WlanGetProfile, NULL }, { "wlanapi", "WlanGetProfileList", f_WlanGetProfileList, NULL }, { "wlanapi", "WlanSetProfile", f_WlanSetProfile, NULL },
    { "wlanapi", "WlanDeleteProfile", f_WlanDeleteProfile, NULL }, { "wlanapi", "WlanRegisterNotification", f_WlanRegisterNotification, NULL }, { "wlanapi", "WlanGetInterfaceCapability", f_WlanGetInterfaceCapability, NULL },
    { "wlanapi", "WlanQueryAutoConfigParameter", f_WlanQueryAutoConfigParameter, NULL }, { "wlanapi", "WlanHostedNetworkQueryStatus", f_WlanHostedNetworkQueryStatus, NULL },
    { "wlanapi", "WlanReasonCodeToString", f_WlanReasonCodeToString, NULL }, { "wlanapi", "WlanAllocateMemory", f_WlanAllocateMemory, NULL }, { "wlanapi", "WlanFreeMemory", f_WlanFreeMemory, NULL },
    { NULL, NULL, NULL, NULL }
};
JOIN(api_n2_dll)
