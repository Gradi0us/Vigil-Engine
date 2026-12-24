// shlwapi và propsys: khoá registry của người dùng, nhớ chung, chữ của vỏ, PROPVARIANT.
#define _GNU_SOURCE
#include "nt_them_cuaso2.h"
#include <stdarg.h>
#define ADV(fn, ...) adv(fn, (int)(sizeof((u64[]){ __VA_ARGS__ }) / 8), (u64[]){ __VA_ARGS__ })
static u32 adv(const char *fn, int n, const u64 *a) { return (u32)win("advapi32", fn, n, a); }
#define SHL(fn, ...) WIN("shlwapi", fn, __VA_ARGS__)
enum { HKCU = 1, HKLM = 2 };
static u64 hk(int i) { return i == HKCU ? 0x80000001ull | 0xffffffff00000000ull : 0x80000002ull | 0xffffffff00000000ull; }

// ======== SHReg*: một khoá là hai nhánh, người dùng trước, máy sau. Cờ SHREGSET, SHREGDEL, SHREGENUM theo shlwapi.h ========
typedef struct { u64 cu, lm; } UsKey;
static u64 us_open(const char *dll_fn, u64 root, const void *path, u32 access) { u64 k = 0; return ADV(dll_fn, root, (u64)path, 0, access, (u64)&k) ? 0 : k; }
static u32 us_get(Cpu *c, bool w, bool create) { // (đường, quyền, khoá cha, *ra, chỉ người dùng) hay Create(..., cờ)
    const char *fn = w ? "RegOpenKeyExW" : "RegOpenKeyExA", *mk = w ? "RegCreateKeyExW" : "RegCreateKeyExA"; const UsKey *p = P(UsKey, 2); const u32 acc = U32(1); u64 *o = P(u64, 3); if (!o) return 87; *o = 0; UsKey *k = calloc(1, sizeof *k); if (!k) return 8; const u32 fl = U32(4); u64 cu = p ? p->cu : hk(HKCU), lm = p ? p->lm : hk(HKLM);
    if (create) { u32 e = 0; if (fl & 3 && cu) e = ADV(mk, cu, arg(c, 0), 0, 0, 0, acc, 0, (u64)&k->cu, 0); if (fl & 12 && lm && !e) e = ADV(mk, lm, arg(c, 0), 0, 0, 0, acc, 0, (u64)&k->lm, 0); if (e) { free(k); return e; } }
    else { if (cu) k->cu = us_open(fn, cu, P(void, 0), acc); if (!fl && lm) k->lm = us_open(fn, lm, P(void, 0), acc); if (!k->cu && !k->lm) { free(k); return 2; } }
    *o = (u64)k; return 0; }
W(shlwapi, SHRegOpenUSKeyA) { return us_get(c, false, false); }
W(shlwapi, SHRegOpenUSKeyW) { return us_get(c, true, false); }
W(shlwapi, SHRegCreateUSKeyA) { return us_get(c, false, true); }
W(shlwapi, SHRegCreateUSKeyW) { return us_get(c, true, true); }
W(shlwapi, SHRegCloseUSKey) { UsKey *k = P(UsKey, 0); if (!k) return 87; if (k->cu) ADV("RegCloseKey", k->cu); if (k->lm) ADV("RegCloseKey", k->lm); free(k); return 0; }
static u32 us_query(Cpu *c, bool w) { // (khoá, tên, *loại, ra, *cỡ, bỏ HKCU, mặc định, cỡ mặc định)
    const UsKey *k = P(UsKey, 0); const char *fn = w ? "RegQueryValueExW" : "RegQueryValueExA"; u32 e = 2, had = P(u32, 4) ? *P(u32, 4) : 0; if (!k) return 6; if (k->cu && !U32(5)) e = ADV(fn, k->cu, arg(c, 1), 0, arg(c, 2), arg(c, 3), arg(c, 4)); if (e && e != 234 && k->lm) { if (P(u32, 4)) *P(u32, 4) = had; e = ADV(fn, k->lm, arg(c, 1), 0, arg(c, 2), arg(c, 3), arg(c, 4)); }
    if (e && e != 234 && P(void, 6) && P(void, 3) && had >= U32(7)) { memcpy(P(void, 3), P(void, 6), U32(7)); if (P(u32, 4)) *P(u32, 4) = U32(7); return 0; } return e; }
W(shlwapi, SHRegQueryUSValueA) { return us_query(c, false); }
W(shlwapi, SHRegQueryUSValueW) { return us_query(c, true); }
static u32 us_write(u64 cu, u64 lm, const char *set, const char *get, u64 name, u32 type, u64 data, u32 n, u32 fl) { u32 e = 0, t; // HKCU 1, bắt buộc HKCU 2, HKLM 4, bắt buộc HKLM 8
    if (cu && fl & 3 && (fl & 2 || ADV(get, cu, name, 0, (u64)&t, 0, 0))) e = ADV(set, cu, name, 0, type, data, n); if (lm && !e && fl & 12 && (fl & 8 || ADV(get, lm, name, 0, (u64)&t, 0, 0))) e = ADV(set, lm, name, 0, type, data, n); return e; }
W(shlwapi, SHRegWriteUSValueA) { const UsKey *k = P(UsKey, 0); return k ? us_write(k->cu, k->lm, "RegSetValueExA", "RegQueryValueExA", arg(c, 1), U32(2), arg(c, 3), U32(4), U32(5)) : 6; }
W(shlwapi, SHRegWriteUSValueW) { const UsKey *k = P(UsKey, 0); return k ? us_write(k->cu, k->lm, "RegSetValueExW", "RegQueryValueExW", arg(c, 1), U32(2), arg(c, 3), U32(4), U32(5)) : 6; }
static u32 us_set(Cpu *c, bool w) { u64 k = 0; const u32 e = (u32)SHL(w ? "SHRegCreateUSKeyW" : "SHRegCreateUSKeyA", arg(c, 0), 0x20006 | 1, 0, (u64)&k, U32(5)); if (e) return e; const u32 r = (u32)SHL(w ? "SHRegWriteUSValueW" : "SHRegWriteUSValueA", k, arg(c, 1), U32(2), arg(c, 3), U32(4), U32(5)); SHL("SHRegCloseUSKey", k); return r; }
W(shlwapi, SHRegSetUSValueA) { return us_set(c, false); }
W(shlwapi, SHRegSetUSValueW) { return us_set(c, true); }
static u32 us_del(Cpu *c, const char *fn) { const UsKey *k = P(UsKey, 0); if (!k) return 6; const u32 f = U32(2); u32 e = 2; if (k->cu && (f == 0 || f & 0x11)) e = ADV(fn, k->cu, arg(c, 1)); if (k->lm && (f & 0x12 || (f == 0 && e))) { const u32 g = ADV(fn, k->lm, arg(c, 1)); if (e) e = g; } return e; } // SHREGDEL_DEFAULT 0, HKCU 1, HKLM 2, BOTH 0x11
W(shlwapi, SHRegDeleteUSValueA) { return us_del(c, "RegDeleteValueA"); }
W(shlwapi, SHRegDeleteUSValueW) { return us_del(c, "RegDeleteValueW"); }
W(shlwapi, SHRegDeleteEmptyUSKeyA) { return us_del(c, "RegDeleteKeyA"); }
W(shlwapi, SHRegDeleteEmptyUSKeyW) { return us_del(c, "RegDeleteKeyW"); }
static u64 us_side(const UsKey *k, u32 fl) { return fl == 1 ? k->lm : fl == 0x10 ? 0 : k->cu ? k->cu : k->lm; } // SHREGENUM_DEFAULT 0, HKCU 1? : bản đầu có thật
W(shlwapi, SHRegEnumUSKeyA) { const UsKey *k = P(UsKey, 0); return k ? ADV("RegEnumKeyExA", U32(4) == 1 ? k->cu : us_side(k, U32(4) == 2), U32(1), arg(c, 2), arg(c, 3), 0, 0, 0, 0) : 6; }
W(shlwapi, SHRegEnumUSKeyW) { const UsKey *k = P(UsKey, 0); return k ? ADV("RegEnumKeyExW", U32(4) == 1 ? k->cu : us_side(k, U32(4) == 2), U32(1), arg(c, 2), arg(c, 3), 0, 0, 0, 0) : 6; }
W(shlwapi, SHRegEnumUSValueA) { const UsKey *k = P(UsKey, 0); return k ? ADV("RegEnumValueA", U32(7) == 1 ? k->cu : us_side(k, U32(7) == 2), U32(1), arg(c, 2), arg(c, 3), 0, arg(c, 4), arg(c, 5), arg(c, 6)) : 6; }
W(shlwapi, SHRegEnumUSValueW) { const UsKey *k = P(UsKey, 0); return k ? ADV("RegEnumValueW", U32(7) == 1 ? k->cu : us_side(k, U32(7) == 2), U32(1), arg(c, 2), arg(c, 3), 0, arg(c, 4), arg(c, 5), arg(c, 6)) : 6; }
W(shlwapi, SHRegQueryInfoUSKeyA) { const UsKey *k = P(UsKey, 0); return k ? ADV("RegQueryInfoKeyA", U32(5) == 1 ? k->cu : us_side(k, U32(5) == 2), 0, 0, 0, arg(c, 1), arg(c, 2), 0, arg(c, 3), arg(c, 4), 0, 0, 0) : 6; }
W(shlwapi, SHRegQueryInfoUSKeyW) { const UsKey *k = P(UsKey, 0); return k ? ADV("RegQueryInfoKeyW", U32(5) == 1 ? k->cu : us_side(k, U32(5) == 2), 0, 0, 0, arg(c, 1), arg(c, 2), 0, arg(c, 3), arg(c, 4), 0, 0, 0) : 6; }
static u32 orphan(Cpu *c, bool w) { u64 k = 0; u32 e = ADV(w ? "RegOpenKeyExW" : "RegOpenKeyExA", arg(c, 0), arg(c, 1), 0, 0x20019, (u64)&k), sub = 0, val = 0; if (e) return e; ADV("RegQueryInfoKeyW", k, 0, 0, 0, (u64)&sub, 0, 0, (u64)&val, 0, 0, 0, 0); ADV("RegCloseKey", k); return sub ? 5u : ADV(w ? "RegDeleteKeyW" : "RegDeleteKeyA", arg(c, 0), arg(c, 1)); }
W(shlwapi, SHDeleteOrphanKeyA) { return orphan(c, false); }
W(shlwapi, SHDeleteOrphanKeyW) { return orphan(c, true); }

// ---- luồng dữ liệu trên một giá trị registry: đọc sẵn vào bộ nhớ, ghi lại thì chưa ----
static u64 reg_stream(Cpu *c, bool w) { u64 k = 0; u32 n = 0; const char *op = w ? "RegOpenKeyExW" : "RegOpenKeyExA", *q = w ? "RegQueryValueExW" : "RegQueryValueExA"; u8 *b = NULL; if (!ADV(op, arg(c, 0), arg(c, 1), 0, 0x20019, (u64)&k)) { if (!ADV(q, k, arg(c, 2), 0, 0, 0, (u64)&n) && n && (b = malloc(n))) ADV(q, k, arg(c, 2), 0, 0, (u64)b, (u64)&n); ADV("RegCloseKey", k); } else if ((U32(3) & 3) == 0) return 0; const u64 s = SHL("SHCreateMemStream", (u64)b, b ? n : 0); free(b); return s; }
W(shlwapi, SHOpenRegStream2A) { return reg_stream(c, false); }
W(shlwapi, SHOpenRegStream2W) { return reg_stream(c, true); }
W(shlwapi, SHOpenRegStreamA) { const u64 s = reg_stream(c, false); return s ? s : SHL("SHCreateMemStream", 0, 0); }
W(shlwapi, SHOpenRegStreamW) { const u64 s = reg_stream(c, true); return s ? s : SHL("SHCreateMemStream", 0, 0); }

// ======== nhớ chung giữa các tiến trình: handle là ánh xạ tệp, đầu khối giữ cỡ ========
W(shlwapi, SHAllocShared) { const u32 n = U32(1); const u64 h = WIN("kernel32", "CreateFileMappingW", ~0ull, 0, 4, 0, n + 16, 0); if (!h) return 0; u8 *p = (u8 *)WIN("kernel32", "MapViewOfFile", h, 6, 0, 0, 0); if (!p) { WIN("kernel32", "CloseHandle", h); return 0; } *(u32 *)(void *)p = n; if (P(void, 0)) memcpy(p + 16, P(void, 0), n); WIN("kernel32", "UnmapViewOfFile", (u64)p); return h; }
W(shlwapi, SHLockShared) { const u64 p = WIN("kernel32", "MapViewOfFile", arg(c, 0), 6, 0, 0, 0); return p ? p + 16 : 0; }
W(shlwapi, SHUnlockShared) { return arg(c, 0) ? WIN("kernel32", "UnmapViewOfFile", arg(c, 0) - 16) : 0; }
W(shlwapi, SHFreeShared) { return arg(c, 0) ? WIN("kernel32", "CloseHandle", arg(c, 0)) : 1; }

// ======== STRRET {loại, chữ rộng | chỗ trong PIDL | chữ hẹp 260} ========
static char *strret(u8 *r, const u8 *id) { if (!r) return NULL; const u32 k = *(u32 *)(void *)r; if (k == 0) { u16 *w = *(u16 **)(void *)(r + 8); char *t = txt(w); if (w) proc_free(w); *(u64 *)(void *)(r + 8) = 0; return t; } if (k == 1) return id ? strdup((const char *)id + *(u32 *)(void *)(r + 8)) : NULL; return k == 2 ? strndup((char *)r + 8, 259) : NULL; }
W(shlwapi, StrRetToStrW) { if (!P(u64, 2)) return E_INVALIDARG; char *t = strret(P(u8, 0), P(u8, 1)); *P(u64, 2) = t ? (u64)task_w(t) : 0; free(t); return t ? 0 : E_FAIL; }
W(shlwapi, StrRetToStrA) { if (!P(u64, 2)) return E_INVALIDARG; char *t = strret(P(u8, 0), P(u8, 1)); *P(u64, 2) = 0; if (!t) return E_FAIL; char *o = proc_alloc(strlen(t) + 1, false); if (o) strcpy(o, t); free(t); *P(u64, 2) = (u64)o; return o ? 0 : E_OUTOFMEMORY; }
W(shlwapi, StrRetToBufW) { char *t = strret(P(u8, 0), P(u8, 1)); if (P(u16, 2) && U32(3)) *P(u16, 2) = 0; if (!t) return E_FAIL; out_aw(P(void, 2), U32(3), t, true); free(t); return 0; }
W(shlwapi, StrRetToBufA) { char *t = strret(P(u8, 0), P(u8, 1)); if (P(u8, 2) && U32(3)) *P(u8, 2) = 0; if (!t) return E_FAIL; out_aw(P(void, 2), U32(3), t, false); free(t); return 0; }
W(shlwapi, StrRetToBSTR) { if (!P(u64, 2)) return E_INVALIDARG; char *t = strret(P(u8, 0), P(u8, 1)); *P(u64, 2) = t ? bstr8(t) : 0; free(t); return t ? 0 : E_FAIL; }

// ======== hộp thông báo, chữ, ngày giờ ========
static u64 msg_box(Cpu *c, bool w) { // (hinst, chủ, chữ hoặc số, đầu đề, kiểu, ...)
    u64 *va = arg_list(c, 5); u16 text[1024] = { 0 }, title[256] = { 0 }; u8 *body = P(u8, 2); u16 *tw = NULL, *cw = NULL;
    if (arg(c, 2) < 65536) U32W("LoadStringW", arg(c, 0), arg(c, 2), (u64)text, 1024), tw = task_dup(text); else tw = w ? task_dup((u16 *)(void *)body) : task_w((char *)body);
    if (arg(c, 3) < 65536 && arg(c, 3)) U32W("LoadStringW", arg(c, 0), arg(c, 3), (u64)title, 256); else if (!arg(c, 3)) U32W("GetWindowTextW", arg(c, 1), (u64)title, 256); else cw = w ? task_dup(P(u16, 3)) : task_w(P(char, 3));
    u64 out = 0, vap = (u64)va; if (!w) { char *t8 = txt(tw); u64 o8 = 0; WIN("kernel32", "FormatMessageA", 0x500, (u64)t8, 0, 0, (u64)&o8, 0, (u64)&vap); free(t8); if (o8) out = (u64)task_w((char *)o8), WIN("kernel32", "LocalFree", o8); } else WIN("kernel32", "FormatMessageW", 0x500, (u64)tw, 0, 0, (u64)&out, 0, (u64)&vap);
    const u64 r = U32W("MessageBoxW", arg(c, 1), out ? out : (u64)tw, cw ? (u64)cw : (u64)title, U32(4) | 0x10000); if (out) WIN("kernel32", "LocalFree", out); proc_free(tw); if (cw) proc_free(cw); return r; }
W(shlwapi, ShellMessageBoxW) { return msg_box(c, true); }
W(shlwapi, ShellMessageBoxA) { return msg_box(c, false); }
static const char dont[] = "Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\DontShowMeThisDialogAgain";
static u64 box_check(Cpu *c, bool w) { // (chủ, chữ, đầu đề, kiểu, trả về khi bỏ qua, khoá nhớ)
    char v[8]; u32 n = sizeof v; if (!ADV(w ? "RegGetValueW" : "RegGetValueA", hk(HKCU), w ? (u64)u"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\DontShowMeThisDialogAgain" : (u64)dont, arg(c, 5), 2, 0, (u64)v, (u64)&n)) return U32(4); return U32W(w ? "MessageBoxW" : "MessageBoxA", arg(c, 0), arg(c, 1), arg(c, 2), U32(3)); }
W(shlwapi, SHMessageBoxCheckW) { return box_check(c, true); }
W(shlwapi, SHMessageBoxCheckA) { return box_check(c, false); }
W(shlwapi, SHStripMneumonicW) { u16 *s = P(u16, 0), r = 0; if (!s) return 0; u32 o = 0; for (u32 i = 0; s[i]; i++) { if (s[i] == '&') { if (s[i + 1] == '&') i++; else { if (!r) r = s[i + 1]; continue; } } s[o++] = s[i]; } s[o] = 0; return r ? r : s[0]; }
W(shlwapi, SHStripMneumonicA) { char *s = P(char, 0), r = 0; if (!s) return 0; u32 o = 0; for (u32 i = 0; s[i]; i++) { if (s[i] == '&') { if (s[i + 1] == '&') i++; else { if (!r) r = s[i + 1]; continue; } } s[o++] = s[i]; } s[o] = 0; return (u8)(r ? r : s[0]); }
W(shlwapi, SHUnicodeToAnsiCP) { return WIN("kernel32", "WideCharToMultiByte", U32(0), 0, arg(c, 1), ~0ull, arg(c, 2), arg(c, 3), 0, 0); }
W(shlwapi, IntlStrEqWorkerW) { return WIN("shlwapi", U32(0) ? "StrCmpNW" : "StrCmpNIW", arg(c, 1), arg(c, 2), arg(c, 3)) == 0; }
W(shlwapi, IntlStrEqWorkerA) { return WIN("shlwapi", U32(0) ? "StrCmpNA" : "StrCmpNIA", arg(c, 1), arg(c, 2), arg(c, 3)) == 0; }
static u64 date_out(Cpu *c, bool w) { // FDTF_*: giờ ngắn 1, ngày ngắn 2, ngày dài 4, giờ dài 8
    u64 lt = 0; u16 st[8] = { 0 }, a[128] = { 0 }, b[128] = { 0 }; if (!P(u64, 0) || !P(void, 2)) return 0; const u32 f = P(u32, 1) ? *P(u32, 1) : 3; WIN("kernel32", "FileTimeToLocalFileTime", arg(c, 0), (u64)&lt); WIN("kernel32", "FileTimeToSystemTime", (u64)&lt, (u64)st);
    if (f & 6) WIN("kernel32", "GetDateFormatW", 0x400, f & 4 ? 2 : 1, (u64)st, 0, (u64)a, 128); if (f & 9) WIN("kernel32", "GetTimeFormatW", 0x400, f & 8 ? 0 : 2, (u64)st, 0, (u64)b, 128); char *x = txt(a), *y = txt(b), t[600]; snprintf(t, sizeof t, "%s%s%s", x, *x && *y ? (f & 4 ? ", " : " ") : "", y); free(x); free(y); out_aw(P(void, 2), U32(3), t, w); return MIN((u32)a2w(t, -1, NULL, 0) + 1, U32(3)); }
W(shlwapi, SHFormatDateTimeW) { return date_out(c, true); }
W(shlwapi, SHFormatDateTimeA) { return date_out(c, false); }
static u64 compact_px(Cpu *c, bool w) { // cắt giữa đường dẫn cho vừa bề rộng, giữ tên tệp
    char *t = txt_aw(P(void, 1), w); if (!t) return 0; const int want = (int)U32(2); u64 dc = arg(c, 0), own = 0; if (!dc) dc = own = WIN("gdi32", "CreateCompatibleDC", 0); const size_t n = strlen(t); char *b = malloc(n + 8); const char *tail = strrchr(t, '\\'); if (!tail) tail = t; size_t keep = (size_t)(tail - t); snprintf(b, n + 8, "%s", t); bool cut = false;
    for (;;) { u16 *q = task_w(b); Pt s = { 0, 0 }; WIN("gdi32", "GetTextExtentPoint32W", dc, (u64)q, wlen(q), (u64)&s); proc_free(q); if (s.x <= want) break; cut = true; if (keep) { keep--; snprintf(b, n + 8, "%.*s...%s", (int)keep, t, tail); } else { if (strlen(tail) < 2) { b[0] = 0; break; } tail++; snprintf(b, n + 8, "...%s", tail); if (strlen(tail) <= 1) break; } }
    if (own) WIN("gdi32", "DeleteDC", own); if (cut) out_aw(P(void, 1), 260, b, w); free(b); free(t); return 1; }
W(shlwapi, PathCompactPathW) { return compact_px(c, true); }
W(shlwapi, PathCompactPathA) { return compact_px(c, false); }
static u64 dlg_path(Cpu *c, bool w) { char *t = txt_aw(P(void, 2), w); const u64 h = U32W("GetDlgItem", arg(c, 0), U32(1)); if (!t) return 0; u16 b[4096] = { 0 }; a2w(t, -1, b, 4096); Rect r = { 0 }; if (h) U32W("GetClientRect", h, (u64)&r), SHL("PathCompactPathW", 0, (u64)b, (u64)(r.r - r.l)); U32W("SetDlgItemTextW", arg(c, 0), U32(1), (u64)b); free(t); return 0; }
W(shlwapi, PathSetDlgItemPathW) { return dlg_path(c, true); }
W(shlwapi, PathSetDlgItemPathA) { return dlg_path(c, false); }

// ======== liên kết loại tệp ========
W(shlwapi, AssocCreate) { if (P(void *, 2)) *P(void *, 2) = NULL; return P(void *, 2) ? 0x80040154u : E_INVALIDARG; } // đối tượng IQueryAssociations chưa có, AssocQueryString thì có
static u32 assoc_key(Cpu *c, bool w) { // (cờ, khoá nào, "đuôi hoặc ProgID", phụ, *khoá). ASSOCKEY_SHELLEXECCLASS 1, APP 2, CLASS 3, BASECLASS 4
    char *a = txt_aw(P(void, 2), w), id[256] = ""; u64 k = 0; if (!P(u64, 4)) { free(a); return E_INVALIDARG; } *P(u64, 4) = 0; if (!a) return E_INVALIDARG; if (*a == '.') { u32 n = sizeof id; if (ADV("RegGetValueA", 0xffffffff80000000ull, (u64)a, 0, 2, 0, (u64)id, (u64)&n) || !*id) snprintf(id, sizeof id, "%s", a); } else snprintf(id, sizeof id, "%s", a); free(a); if (U32(1) == 0 || U32(1) > 4) return E_INVALIDARG; if (ADV("RegOpenKeyExA", 0xffffffff80000000ull, (u64)id, 0, 0x20019, (u64)&k)) return 0x80070483u; *P(u64, 4) = k; return 0; } // ERROR_NO_ASSOCIATION
W(shlwapi, AssocQueryKeyW) { return assoc_key(c, true); }
W(shlwapi, AssocQueryKeyA) { return assoc_key(c, false); }
static u32 assoc_by_key(Cpu *c, bool w) { // (cờ, chữ gì, khoá, phụ, ra, *cỡ): lệnh shell\open\command, tệp chạy, tên thân thiện
    char v[1024] = "", sub[256] = "shell\\open\\command"; u32 n = sizeof v; if (!P(u32, 5)) return E_INVALIDARG; if (P(void, 3)) { char *x = txt_aw(P(void, 3), w); snprintf(sub, sizeof sub, "shell\\%s\\command", x); free(x); } const u32 k = U32(1); if (k == 3 || k == 4) sub[0] = 0; else if (k != 1 && k != 2) return 0x80070483u; if (ADV("RegGetValueA", arg(c, 2), (u64)(sub[0] ? sub : NULL), 0, 6, 0, (u64)v, (u64)&n) || !*v) return 0x80070483u;
    if (k == 2) { char *s = v, *e; if (*s == '"') { s++; e = strchr(s, '"'); } else e = strchr(s, ' '); if (e) *e = 0; memmove(v, s, strlen(s) + 1); } const u32 need = (u32)(w ? a2w(v, -1, NULL, 0) : strlen(v)) + 1, cap = *P(u32, 5); *P(u32, 5) = need; if (!P(void, 4)) return S_FALSE; if (cap < need) { if (U32(0) & 0x20) return E_POINTER; } out_aw(P(void, 4), cap, v, w); return 0; }
W(shlwapi, AssocQueryStringByKeyW) { return assoc_by_key(c, true); }
W(shlwapi, AssocQueryStringByKeyA) { return assoc_by_key(c, false); }
W(shlwapi, AssocGetPerceivedType) { // PERCEIVED: chữ 1, hình 2, tiếng 3, phim 4, nén 5, tài liệu 6, chương trình 8
    static const struct { const char *ext; i32 k; const char *n; } t[] = { { ".txt .log .ini .xml .c .cpp .h .json", 1, "text" }, { ".png .jpg .jpeg .bmp .gif .tif .tiff .ico .webp", 2, "image" }, { ".wav .mp3 .wma .flac .aac .m4a .ogg", 3, "audio" }, { ".mp4 .avi .wmv .mkv .mov .mpg .mpeg .webm", 4, "video" }, { ".zip .cab .rar .7z .gz .tar", 5, "compressed" }, { ".pdf .doc .docx .xls .xlsx .rtf .htm .html", 6, "document" }, { ".exe .com .bat .cmd .msi", 8, "application" } };
    char *e = txt(P(u16, 0)); if (!e || !P(i32, 1)) { free(e); return E_INVALIDARG; } *P(i32, 1) = -3; if (P(u32, 2)) *P(u32, 2) = 0; if (P(u64, 3)) *P(u64, 3) = 0; const size_t n = strlen(e); for (size_t i = 0; n > 1 && i < sizeof t / sizeof *t; i++) for (const char *p = t[i].ext; (p = strcasestr(p, e)); p++) if (p[n] == 0 || p[n] == ' ') { *P(i32, 1) = t[i].k; if (P(u32, 2)) *P(u32, 2) = 1 | 2; if (P(u64, 3)) *P(u64, 3) = (u64)task_w(t[i].n); free(e); return 0; } free(e); return 0x80070002u; } // PERCEIVED_TYPE_UNSPECIFIED

// ======== phần còn lại ========
W(shlwapi, GetAcceptLanguagesW) { char v[] = "en-US"; if (!P(u16, 0) || !P(u32, 1)) return E_FAIL; if (*P(u32, 1) < 6) return 0x8007007Au; a2w(v, -1, P(u16, 0), *P(u32, 1)); *P(u32, 1) = 5; return 0; }
W(shlwapi, GetAcceptLanguagesA) { if (!P(char, 0) || !P(u32, 1)) return E_FAIL; if (*P(u32, 1) < 6) return 0x8007007Au; strcpy(P(char, 0), "en-US"); *P(u32, 1) = 5; return 0; }
W(shlwapi, SHAutoComplete) { return U32W("IsWindow", arg(c, 0)) ? 0 : E_FAIL; }
W(shlwapi, SHSendMessageBroadcastW) { u64 r = 0; return U32W("SendMessageTimeoutW", 0xffff, U32(0), arg(c, 1), arg(c, 2), 2, 2000, (u64)&r); }
W(shlwapi, SHSendMessageBroadcastA) { u64 r = 0; return U32W("SendMessageTimeoutA", 0xffff, U32(0), arg(c, 1), arg(c, 2), 2, 2000, (u64)&r); }
W(shlwapi, IUnknown_GetWindow) { // IOleWindow, IInternetSecurityMgrSite
    static const Guid olew = { 0x114, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } }; void *w = NULL; if (!arg(c, 0)) return E_FAIL; if (com_qi(P(void, 0), &olew, &w) || !w) return E_NOINTERFACE; const u64 a[1] = { arg(c, 1) }; const u32 r = com_call(w, 3, 1, a); com_release(w); return r; }
static const Guid ID_CMD = { 0xb722bccb, 0x4e68, 0x101b, { 0xa2, 0xbc, 0x00, 0xaa, 0x00, 0x40, 0x47, 0x70 } };
W(shlwapi, IUnknown_QueryStatus) { void *t = NULL; if (!arg(c, 0) || com_qi(P(void, 0), &ID_CMD, &t) || !t) return 0x80040100u; const u64 a[4] = { arg(c, 1), U32(2), arg(c, 3), arg(c, 4) }; const u32 r = com_call(t, 3, 4, a); com_release(t); return r; }
W(shlwapi, IUnknown_Exec) { void *t = NULL; if (!arg(c, 0) || com_qi(P(void, 0), &ID_CMD, &t) || !t) return 0x80040100u; const u64 a[5] = { arg(c, 1), U32(2), U32(3), arg(c, 4), arg(c, 5) }; const u32 r = com_call(t, 4, 5, a); com_release(t); return r; }
W(shlwapi, SHIsChildOrSelf) { return arg(c, 0) && arg(c, 1) && (arg(c, 0) == arg(c, 1) || U32W("IsChild", arg(c, 0), arg(c, 1))) ? 0 : S_FALSE; }
W(shlwapi, GetMenuPosFromID) { const int n = (int)U32W("GetMenuItemCount", arg(c, 0)); for (int i = 0; i < n; i++) if ((u32)U32W("GetMenuItemID", arg(c, 0), (u64)i) == U32(1)) return (u64)i; return ~0u; }
W(shlwapi, IsInternetESCEnabled) { return 0; }
W(shlwapi, WhichPlatform) { return 2; }                                                            // PLATFORM_INTEGRATED
W(shlwapi, MLLoadLibraryW) { return WIN("kernel32", "LoadLibraryW", arg(c, 0)); }
W(shlwapi, MLLoadLibraryA) { return WIN("kernel32", "LoadLibraryA", arg(c, 0)); }
W(shlwapi, MLFreeLibrary) { return WIN("kernel32", "FreeLibrary", arg(c, 0)); }
W(shlwapi, SHPinDllOfCLSID) { return E_NOTFOUND; }
W(shlwapi, SHGetInverseCMAP) { if (!P(u8, 0) || U32(1) != 4) return E_INVALIDARG; return 0; }
W(shlwapi, SHCreateShellPalette) { return WIN("gdi32", "CreateHalftonePalette", arg(c, 0)); }
W(shlwapi, SHSkipJunction) { return 0; }
W(shlwapi, SHRegisterValidateTemplate) { return 0; }
W(shlwapi, SHGetViewStatePropertyBag) { if (P(void *, 4)) *P(void *, 4) = NULL; return E_NOTIMPL; }
W(shlwapi, SHCreateStreamWrapper) { if (P(void *, 3)) *P(void *, 3) = NULL; return E_NOTIMPL; }
W(shlwapi, DelayLoadFailureHook) { set_err(c, 127); return 0; }
W(shlwapi, UrlFixupW) { const u16 *s = P(u16, 0); u16 *o = P(u16, 1); if (!s) return E_INVALIDARG; const u32 n = (u32)wlen(s); if (o && U32(2) <= n) return E_FAIL; if (o) { memcpy(o, s, n * 2 + 2); char *t = txt(s); if (!strncasecmp(t, "http:\\\\", 7) || !strncasecmp(t, "https:\\\\", 8)) for (u32 i = 0; i < 8 && o[i]; i++) if (o[i] == '\\') o[i] = '/'; free(t); } return 0; }
typedef struct { u64 vt; _Atomic u32 ref; u32 pad; i32 *count; u32 tid; } TRef;
M(tr, qi) { if (!P(void *, 2)) return E_POINTER; static const Guid unk = { 0, 0, 0, { 0xc0, 0, 0, 0, 0, 0, 0, 0x46 } }; *P(void *, 2) = NULL; if (!guid_eq(P(Guid, 1), &unk)) return E_NOINTERFACE; atomic_fetch_add(&P(TRef, 0)->ref, 1); __atomic_add_fetch(P(TRef, 0)->count, 1, __ATOMIC_SEQ_CST); *P(void *, 2) = P(void, 0); return 0; }
M(tr, add) { atomic_fetch_add(&P(TRef, 0)->ref, 1); return (u32)__atomic_add_fetch(P(TRef, 0)->count, 1, __ATOMIC_SEQ_CST); }
M(tr, rel) { TRef *t = P(TRef, 0); const u32 r = (u32)__atomic_sub_fetch(t->count, 1, __ATOMIC_SEQ_CST); if (atomic_fetch_sub(&t->ref, 1) == 1) { if (!r) U32W("PostThreadMessageW", t->tid, 0, 0, 0); free(t); } return r; }
static const ApiFn vt_tr[] = { tr_qi, tr_add, tr_rel };
W(shlwapi, SHCreateThreadRef) { if (!P(i32, 0) || !P(void *, 1)) return E_INVALIDARG; TRef *t = calloc(1, sizeof *t); if (!t) return E_OUTOFMEMORY; t->vt = VT(tr, "IUnknown"); atomic_init(&t->ref, 1); t->count = P(i32, 0); *t->count = 1; t->tid = self->id; *P(void *, 1) = t; return 0; }
W(shlwapi, SHReleaseThreadRef) { return S_FALSE; }
W(shlwapi, SHCreateWorkerWindowW) { const u64 h = U32W("CreateWindowExW", U32(2), (u64)u"Static", 0, U32(3), 0, 0, 0, 0, arg(c, 1), arg(c, 4), 0, 0); if (h && arg(c, 0)) U32W("SetWindowLongPtrW", h, (u64)-4, arg(c, 0)); if (h && arg(c, 5)) U32W("SetWindowLongPtrW", h, (u64)-21, arg(c, 5)); return h; }
W(shlwapi, SHPackDispParamsV) { // (DISPPARAMS*, VARIANT*, số, va_list): cặp (vt, giá trị), xếp ngược
    u8 *d = P(u8, 0); Var *v = P(Var, 1); const u32 n = U32(2); u64 *a = P(u64, 3); if (!d) return E_INVALIDARG; *(u64 *)(void *)d = (u64)v; *(u64 *)(void *)(d + 8) = 0; *(u32 *)(void *)(d + 16) = n; *(u32 *)(void *)(d + 20) = 0; for (u32 i = n; i-- && a; ) { memset(v + i, 0, 24); v[i].vt = (u16)*a++; if (v[i].vt == 11) v[i].i2 = *(i32 *)(void *)a++ ? -1 : 0; else v[i].q = *a++; } return 0; }
W(shlwapi, ColorAdjustLuma) { // n tính bằng phần nghìn của thang sáng 0..240
    u16 h = 0, l = 0, s = 0; const u32 rgb = U32(0); const int n = I32(1); if (!n) return rgb; WIN("shlwapi", "ColorRGBToHLS", rgb & 0xffffff, (u64)&h, (u64)&l, (u64)&s); int v; if (U32(2)) v = n > 0 ? (l * (1000 - n) + 241 * n) / 1000 : l * (n + 1000) / 1000; else v = l + n * 240 / 1000; v = MAX(0, MIN(240, v)); return WIN("shlwapi", "ColorHLSToRGB", h, (u64)v, s) | (rgb & 0xff000000u); }

// ======== propsys: PROPVARIANT và VARIANT ========
static u32 pv_new(Var *o, u16 vt) { if (!o) return E_INVALIDARG; memset(o, 0, 24); o->vt = vt; return 0; }
static u32 pv_vec(Var *o, u16 vt, const void *p, u32 n, u32 size) { if (pv_new(o, (u16)(vt | 0x1000))) return E_INVALIDARG; void *q = proc_alloc((u64)n * size + 1, false); if (!q) { o->vt = 0; return E_OUTOFMEMORY; } if (n) memcpy(q, p, (size_t)n * size); o->u4 = n; o->rec[1] = (u64)q; return 0; }
W(propsys, InitPropVariantFromBuffer) { return pv_vec(P(Var, 2), 17, P(void, 0), U32(1), 1); }
W(propsys, InitPropVariantFromStringVector) { Var *o = P(Var, 2); u64 *s = P(u64, 0); const u32 r = pv_vec(o, 31, s, U32(1), 8); if (!r) for (u32 i = 0; i < o->u4; i++) ((u64 *)o->rec[1])[i] = (u64)task_dup((u16 *)s[i]); return r; }
W(propsys, InitPropVariantFromCLSID) { Var *o = P(Var, 1); if (!P(Guid, 0) || pv_new(o, 72)) return E_INVALIDARG; Guid *g = proc_alloc(16, false); if (!g) return E_OUTOFMEMORY; *g = *P(Guid, 0); o->p = g; return 0; }
static u16 *guid_w(const Guid *g) { u16 b[40]; WIN("ole32", "StringFromGUID2", (u64)g, (u64)b, 40); return task_dup(b); }
W(propsys, InitPropVariantFromGUIDAsString) { Var *o = P(Var, 1); if (!P(Guid, 0) || pv_new(o, 31)) return E_INVALIDARG; o->p = guid_w(P(Guid, 0)); return 0; }
W(propsys, InitVariantFromGUIDAsString) { Var *o = P(Var, 1); if (!P(Guid, 0) || pv_new(o, 8)) return E_INVALIDARG; u16 *g = guid_w(P(Guid, 0)); o->q = bstr16(g); proc_free(g); return 0; }
W(propsys, InitVariantFromBuffer) { Var *o = P(Var, 2); if (pv_new(o, 0x2011)) return E_INVALIDARG; const u64 a = WIN("oleaut32", "SafeArrayCreateVector", 17, 0, U32(1)); u64 d = 0; if (!a) { o->vt = 0; return E_OUTOFMEMORY; } WIN("oleaut32", "SafeArrayAccessData", a, (u64)&d); if (U32(1)) memcpy((void *)d, P(void, 0), U32(1)); WIN("oleaut32", "SafeArrayUnaccessData", a); o->q = a; return 0; }
W(propsys, InitVariantFromFileTime) { Var *o = P(Var, 1); if (!P(u64, 0) || pv_new(o, 7)) return E_INVALIDARG; o->r8 = (double)*P(i64, 0) / 864e9 - 109205.0; return 0; } // 1601 -> 1899-12-30
W(propsys, PropVariantToFileTime) { const Var *v = P(Var, 0); if (!v || !P(u64, 2)) return E_INVALIDARG; if (v->vt == 64) { *P(u64, 2) = v->q; if (U32(1) == 1) WIN("kernel32", "FileTimeToLocalFileTime", (u64)&v->q, arg(c, 2)); return 0; } if (v->vt == 7) { *P(u64, 2) = (u64)llrint((v->r8 + 109205.0) * 864e9); return 0; } return DISP_E_TYPEMISMATCH; }
static char *pv_text(const Var *v) { // chữ của một giá trị, NULL nếu không đổi được
    char t[64]; if (!v) return NULL; switch (v->vt) { case 0: case 1: return strdup(""); case 31: return v->p ? txt(v->p) : strdup(""); case 30: return strdup(v->p ? v->p : ""); case 8: return v->p ? txt(v->p) : strdup(""); case 72: { u16 *g = guid_w(v->p); char *r = txt(g); proc_free(g); return r; } case 11: return strdup(v->i2 ? "True" : "False");
        case 16: snprintf(t, sizeof t, "%d", v->i1); break; case 17: snprintf(t, sizeof t, "%u", v->u1); break; case 2: snprintf(t, sizeof t, "%d", v->i2); break; case 18: snprintf(t, sizeof t, "%u", v->u2); break; case 3: case 22: snprintf(t, sizeof t, "%d", v->i4); break; case 19: case 23: snprintf(t, sizeof t, "%u", v->u4); break; case 20: snprintf(t, sizeof t, "%lld", (long long)v->i8); break; case 21: snprintf(t, sizeof t, "%llu", (unsigned long long)v->q); break;
        case 4: snprintf(t, sizeof t, "%.7g", v->r4); break; case 5: snprintf(t, sizeof t, "%.15g", v->r8); break;
        case 0x101f: case 0x1008: case 0x101e: { char *r = strdup(""); for (u32 i = 0; i < v->u4 && r; i++) { char *s = v->vt == 0x101e ? strdup(((char **)v->rec[1])[i]) : txt(((u16 **)v->rec[1])[i]), *n = s ? malloc(strlen(r) + strlen(s) + 3) : NULL; if (n) { sprintf(n, "%s%s%s", r, i ? "; " : "", s); free(r); r = n; } free(s); } return r; }
        default: return NULL; } return strdup(t); }
W(propsys, PropVariantToBSTR) { if (!P(u64, 1)) return E_INVALIDARG; *P(u64, 1) = 0; char *t = pv_text(P(Var, 0)); if (!t) return DISP_E_TYPEMISMATCH; *P(u64, 1) = bstr8(t); free(t); return 0; }
W(propsys, PropVariantToStringWithDefault) { const Var *v = P(Var, 0); return v && (v->vt == 31 || v->vt == 8) ? v->p ? (u64)v->p : (u64)u"" : arg(c, 1); }
W(propsys, VariantToStringWithDefault) { const Var *v = P(Var, 0); return v && v->vt == 8 ? v->p ? (u64)v->p : (u64)u"" : arg(c, 1); }
W(propsys, VariantToString) { char *t = pv_text(P(Var, 0)); if (P(u16, 1) && U32(2)) *P(u16, 1) = 0; if (!t) return DISP_E_TYPEMISMATCH; const bool fit = a2w(t, -1, NULL, 0) < U32(2); out_aw(P(void, 1), U32(2), t, true); free(t); return fit ? 0 : 0x8007007Au; }
W(propsys, PropVariantToBuffer) { const Var *v = P(Var, 0); const void *p = NULL; u32 n = 0; if (!v || !P(void, 1)) return E_INVALIDARG; if (v->vt == 0x1011 || v->vt == 65) n = v->u4, p = (void *)v->rec[1]; else if (v->vt == 0x2011 && v->p) { n = *(u32 *)((u8 *)v->p + 24); p = *(void **)((u8 *)v->p + 16); } else return E_INVALIDARG; if (n < U32(2)) return E_FAIL; memcpy(P(void, 1), p, U32(2)); return 0; }
static u32 pv_int(const Var *v, i64 lo, i64 hi, i64 *o) { Var t = { 0 }; if (!v) return E_INVALIDARG; char *s = NULL; if (v->vt == 31 || v->vt == 30) { s = pv_text(v); char *e; const double d = strtod(s, &e); const bool ok = e != s && !*e; free(s); if (!ok) return DISP_E_TYPEMISMATCH; *o = (i64)nearbyint(d); } else { const u32 r = (u32)WIN("oleaut32", "VariantChangeType", (u64)&t, (u64)v, 0, 20); if (r) return r; *o = t.i8; } return *o < lo || *o > hi ? 0x80070216u : 0; }
W(propsys, PropVariantToInt16) { i64 n; if (!P(i16, 1)) return E_INVALIDARG; *P(i16, 1) = 0; const u32 r = pv_int(P(Var, 0), -32768, 32767, &n); if (!r) *P(i16, 1) = (i16)n; return r; }
W(propsys, PropVariantToUInt16) { i64 n; if (!P(u16, 1)) return E_INVALIDARG; *P(u16, 1) = 0; const u32 r = pv_int(P(Var, 0), 0, 65535, &n); if (!r) *P(u16, 1) = (u16)n; return r; }
W(propsys, PropVariantToUInt32Vector) { const Var *v = P(Var, 0); u32 n = 0; if (P(u32, 3)) *P(u32, 3) = 0; if (!v || !P(u32, 1)) return E_INVALIDARG; if (v->vt == 0x1013 || v->vt == 0x1003) { if (v->u4 > U32(2)) return 0x8007007Au; memcpy(P(u32, 1), (void *)v->rec[1], v->u4 * 4ull); n = v->u4; } else { i64 k; const u32 r = pv_int(v, 0, 0xffffffffll, &k); if (r) return r; if (!U32(2)) return 0x8007007Au; *P(u32, 1) = (u32)k; n = 1; } if (P(u32, 3)) *P(u32, 3) = n; return 0; }
W(propsys, PropVariantGetStringElem) { const Var *v = P(Var, 0); if (!P(u64, 2)) return E_INVALIDARG; *P(u64, 2) = 0; if (!v) return E_INVALIDARG; const u16 *s; if (v->vt == 0x101f || v->vt == 0x1008) { if (U32(1) >= v->u4) return E_INVALIDARG; s = ((u16 **)v->rec[1])[U32(1)]; } else if ((v->vt == 31 || v->vt == 8) && !U32(1)) s = v->p; else return E_INVALIDARG; *P(u64, 2) = (u64)task_dup(s ? s : u""); return 0; }
W(propsys, PropVariantToVariant) { const Var *v = P(Var, 0); Var *o = P(Var, 1); if (!v || !o) return E_INVALIDARG; memset(o, 0, 24); if (v->vt == 31 || v->vt == 30 || v->vt == 72) { char *t = pv_text(v); o->vt = 8; o->q = bstr8(t); free(t); return 0; } if (v->vt == 64) { o->vt = 7; o->r8 = (double)v->i8 / 864e9 - 109205.0; return 0; } if (v->vt == 0x1011) { return (u32)WIN("propsys", "InitVariantFromBuffer", v->rec[1], v->u4, (u64)o); } if (v->vt & 0x1000) return DISP_E_TYPEMISMATCH; return (u32)WIN("oleaut32", "VariantCopy", (u64)o, (u64)v); }
W(propsys, VariantToPropVariant) { const Var *v = P(Var, 0); Var *o = P(Var, 1); if (!v || !o) return E_INVALIDARG; memset(o, 0, 24); if (v->vt == 8) { o->vt = 31; o->p = task_dup(v->p ? v->p : u""); return 0; } if (v->vt == 7) { o->vt = 64; o->i8 = llrint((v->r8 + 109205.0) * 864e9); return 0; } return (u32)WIN("oleaut32", "VariantCopy", (u64)o, (u64)v); }
W(propsys, PropVariantChangeType) { Var *o = P(Var, 0); const Var *v = P(Var, 1); const u16 t = (u16)U32(3); if (!o || !v) return E_INVALIDARG; Var r = { 0 }; u32 e = 0; if (v->vt == t) e = (u32)WIN("ole32", "PropVariantCopy", (u64)&r, (u64)v); else if (t == 31 || t == 30) { char *s = pv_text(v); if (!s) return DISP_E_TYPEMISMATCH; r.vt = t; if (t == 31) r.p = task_w(s); else { r.p = proc_alloc(strlen(s) + 1, false); if (r.p) strcpy(r.p, s); } free(s); } else { Var m = { 0 }; e = (u32)WIN("propsys", "PropVariantToVariant", (u64)v, (u64)&m); if (!e) { e = (u32)WIN("oleaut32", "VariantChangeType", (u64)&r, (u64)&m, 0, t); WIN("oleaut32", "VariantClear", (u64)&m); } } if (e) return e; if (o == v) WIN("ole32", "PropVariantClear", (u64)o); *o = r; return 0; }
W(propsys, PropVariantCompareEx) { // (a, b, đơn vị, cờ): rỗng đứng trước (sau nếu PVCF_TREATEMPTYASGREATERTHAN 1); PVCF_USESTRCMPI... so chữ
    const Var *a = P(Var, 0), *b = P(Var, 1); if (!a || !b) return 0; const bool ea = a->vt < 2, eb = b->vt < 2; if (ea || eb) { const int k = ea && eb ? 0 : ea ? -1 : 1; return (u32)(U32(3) & 1 ? -k : k); } const bool sa = a->vt == 31 || a->vt == 8 || a->vt == 30; int k; if (sa) { char *x = pv_text(a), *y = pv_text(b); if (!x || !y) { free(x); free(y); return 0xffffffffu; } k = U32(3) & 0x18 ? strcasecmp(x, y) : strcmp(x, y); free(x); free(y); } else { Var m = { 0 }, n = { 0 }; if (WIN("propsys", "PropVariantToVariant", (u64)a, (u64)&m) || WIN("propsys", "PropVariantToVariant", (u64)b, (u64)&n)) return 0xffffffffu; k = (int)WIN("oleaut32", "VarCmp", (u64)&m, (u64)&n, 0x409, 0) - 1; } return (u32)(k < 0 ? -1 : k > 0); }
W(propsys, VariantCompare) { return (u32)((i32)WIN("oleaut32", "VarCmp", arg(c, 0), arg(c, 1), 0x409, 0) - 1); }
W(propsys, VariantToGUID) { const Var *v = P(Var, 0); if (!v || !P(Guid, 1)) return E_INVALIDARG; if (v->vt != 8 || !v->p) return DISP_E_TYPEMISMATCH; return (u32)WIN("ole32", "CLSIDFromString", v->q, arg(c, 1)) ? E_FAIL : 0; }
W(propsys, PSCreatePropertyStoreFromObject) { static const Guid st = { 0x886D8EEB, 0x8CF2, 0x4446, { 0x8D, 0x02, 0xCD, 0xBA, 0x1D, 0xBD, 0xCF, 0x99 } }; if (!P(void *, 3)) return E_POINTER; *P(void *, 3) = NULL; void *s = NULL; if (!arg(c, 0) || com_qi(P(void, 0), &st, &s)) return E_NOINTERFACE; const u32 r = com_qi(s, P(Guid, 2), P(void *, 3)); com_release(s); return r; }
W(propsys, PSGetPropertyDescriptionListFromString) { if (P(void *, 2)) *P(void *, 2) = NULL; return E_NOTFOUND; }
W(propsys, PSGetPropertySystem) { if (P(void *, 1)) *P(void *, 1) = NULL; return E_NOINTERFACE; }
VAL(propsys, PSRefreshPropertySchema, 0)
W(propsys, PSRegisterPropertySchema) { return P(u16, 0) ? WIN("kernel32", "GetFileAttributesW", arg(c, 0)) == 0xffffffffu ? 0x80070002u : 0 : E_INVALIDARG; }
VAL(propsys, PSUnregisterPropertySchema, 0)
VAL(propsys, DllCanUnloadNow, S_FALSE)
VAL(propsys, DllGetClassObject, 0x80040111u)
VAL(propsys, DllRegisterServer, 0)
VAL(propsys, DllUnregisterServer, 0)
FWD(ole32, PropVariantChangeType, "propsys", PropVariantChangeType, 4)
