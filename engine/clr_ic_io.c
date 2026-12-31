// InternalCall về tệp, console và ngôn ngữ: chuyển sang API Windows của engine, nên mã lỗi và quy tắc giống Windows.
#include "clr.h"
extern void cls_ready(Class *c);
#include <strings.h>

#define K32(fn, ...) WIN("kernel32", fn, __VA_ARGS__)
static void err(ClrThread *t, i32 *e, bool ok) { if (e) *e = ok ? 0 : (i32)t->last_err; }
#define BOOLIC(name, ei, call) IC(name) { i32 *e = A(i32 *, ei); const bool ok = (u32)(call) != 0; err(t, e, ok); RET(i32, ok); }

// ---- MonoIO ----
BOOLIC(io_mkdir, 1, K32(CreateDirectoryW, A(u64, 0), 0)) BOOLIC(io_rmdir, 1, K32(RemoveDirectoryW, A(u64, 0))) BOOLIC(io_chdir, 1, K32(SetCurrentDirectoryW, A(u64, 0)))
BOOLIC(io_move, 2, K32(MoveFileW, A(u64, 0), A(u64, 1))) BOOLIC(io_copy, 3, K32(CopyFileW, A(u64, 0), A(u64, 1), !A(u8, 2))) BOOLIC(io_del, 1, K32(DeleteFileW, A(u64, 0))) BOOLIC(io_repl, 4, K32(ReplaceFileW, A(u64, 1), A(u64, 0), A(u64, 2), A(u8, 3) ? 2 : 0, 0, 0))
BOOLIC(io_setattr, 2, K32(SetFileAttributesW, A(u64, 0), A(u32, 1))) BOOLIC(io_close, 1, K32(CloseHandle, A(u64, 0))) BOOLIC(io_flush, 1, K32(FlushFileBuffers, A(u64, 0))) BOOLIC(io_cancel, 1, K32(CancelIoEx, A(u64, 0), 0))
IC(io_cwd) { i32 *e = A(i32 *, 0); u16 b[4096]; const u32 n = (u32)K32(GetCurrentDirectoryW, 4096, (u64)b); if (n >= 4096) t->last_err = 206; err(t, e, n && n < 4096); RET(String *, n && n < 4096 ? str_u16(t, b, (i32)n) : NULL); }
IC(io_getattr) { i32 *e = A(i32 *, 1); const u32 v = (u32)K32(GetFileAttributesW, A(u64, 0)); err(t, e, v != 0xffffffff); RET(u32, v); }
IC(io_type) { i32 *e = A(i32 *, 1); const u32 v = (u32)K32(GetFileType, A(u64, 0)); err(t, e, v || !t->last_err); RET(u32, v); }
IC(io_open) {
    i32 *e = A(i32 *, 5); u32 mode = A(u32, 1); const u32 acc = A(u32, 2), sh = A(u32, 3), opt = A(u32, 4); static const u8 disp[] = { 3, 1, 2, 3, 4, 5, 4 }; if (mode > 6) mode = 3;
    u32 flags = 0; if (opt & 0x80000000) flags |= 0x80000000; if (opt & 0x10000000) flags |= 0x10000000; if (opt & 0x08000000) flags |= 0x08000000; if (opt & 0x04000000) flags |= 0x04000000; if (opt & 0x4000) flags |= 0x4000; if (!flags) flags = 0x80;
    const u64 h = K32(CreateFileW, A(u64, 0), (acc & 1 ? 0x80000000u : 0) | (acc & 2 ? 0x40000000u : 0), sh & 7, 0, disp[mode], flags, 0); if (h == ~0ull && t->last_err == 3 && 0) t->last_err = 2; err(t, e, h != ~0ull); RET(u64, h);
}
IC(io_read) { i32 *e = A(i32 *, 4); Array *b = A(Array *, 1); const i32 off = A(i32, 2), n = A(i32, 3); u32 got = 0; const bool ok = (u32)K32(ReadFile, A(u64, 0), (u64)(b->data + off), (u64)(u32)n, (u64)&got, 0) != 0; if (!ok && t->last_err == 109) { *e = 0; RET(i32, 0); return; } err(t, e, ok); RET(i32, ok ? (i32)got : -1); }
IC(io_write) { i32 *e = A(i32 *, 4); Array *b = A(Array *, 1); const i32 off = A(i32, 2), n = A(i32, 3); u32 put = 0; const bool ok = (u32)K32(WriteFile, A(u64, 0), (u64)(b->data + off), (u64)(u32)n, (u64)&put, 0) != 0; err(t, e, ok); RET(i32, ok ? (i32)put : -1); }
IC(io_seek) { i32 *e = A(i32 *, 3); i64 at = 0; const bool ok = (u32)K32(SetFilePointerEx, A(u64, 0), A(u64, 1), (u64)&at, A(u32, 2)) != 0; err(t, e, ok); RET(i64, ok ? at : -1); }
IC(io_len) { i32 *e = A(i32 *, 1); i64 n = 0; const bool ok = (u32)K32(GetFileSizeEx, A(u64, 0), (u64)&n) != 0; err(t, e, ok); RET(i64, ok ? n : -1); }
IC(io_setlen) { i32 *e = A(i32 *, 2); const u64 h = A(u64, 0); const i64 n = A(i64, 1); i64 at = 0; bool ok = (u32)K32(SetFilePointerEx, h, 0, (u64)&at, 1) && (u32)K32(SetFilePointerEx, h, (u64)n, 0, 0) && (u32)K32(SetEndOfFile, h); err(t, e, ok); const u32 k = t->last_err; if (ok) K32(SetFilePointerEx, h, (u64)(at < n ? at : n), 0, 0); t->last_err = k; RET(i32, ok); }
IC(io_settime) { i32 *e = A(i32 *, 4); const i64 *v = &A(i64, 1); const bool ok = (u32)K32(SetFileTime, A(u64, 0), v[0] < 0 ? 0 : (u64)&v[0], v[1] < 0 ? 0 : (u64)&v[1], v[2] < 0 ? 0 : (u64)&v[2]) != 0; err(t, e, ok); RET(i32, ok); }
IC(io_lock) { i32 *e = A(i32 *, 3); const u64 p = A(u64, 1), n = A(u64, 2); err(t, e, (u32)K32(LockFile, A(u64, 0), (u32)p, p >> 32, (u32)n, n >> 32) != 0); } IC(io_unlock) { i32 *e = A(i32 *, 3); const u64 p = A(u64, 1), n = A(u64, 2); err(t, e, (u32)K32(UnlockFile, A(u64, 0), (u32)p, p >> 32, (u32)n, n >> 32) != 0); }
IC(io_stat) { u8 *s = A(u8 *, 1); i32 *e = A(i32 *, 2); u32 d[9] = { 0 }; const bool ok = (u32)K32(GetFileAttributesExW, A(u64, 0), 0, (u64)d) != 0; err(t, e, ok); if (ok) { *(u32 *)s = d[0]; *(u64 *)(s + 8) = (u64)d[7] << 32 | d[8]; memcpy(s + 16, d + 1, 8); memcpy(s + 24, d + 3, 8); memcpy(s + 32, d + 5, 8); } RET(i32, ok); }
static void find_out(ClrThread *t, const u8 *d, Object **n, i32 *at) { const u16 *w = (const u16 *)(d + 44); String *s = str_u16(t, w, (i32)wlen(w)); *n = &s->o; *at = *(const i32 *)d; }
IC(io_first) { Object **n = A(Object **, 1); i32 *at = A(i32 *, 2), *e = A(i32 *, 3); u64 d[80]; const u64 h = K32(FindFirstFileW, A(u64, 0), (u64)d); err(t, e, h != ~0ull); if (h != ~0ull) find_out(t, (u8 *)d, n, at); else *n = NULL, *at = 0; RET(u64, h); }
IC(io_next) { Object **n = A(Object **, 1); i32 *at = A(i32 *, 2), *e = A(i32 *, 3); u64 d[80]; const bool ok = (u32)K32(FindNextFileW, A(u64, 0), (u64)d) != 0; err(t, e, ok); if (ok) find_out(t, (u8 *)d, n, at); else *n = NULL, *at = 0; RET(i32, ok); } IC(io_fclose) { RET(i32, (u32)K32(FindClose, A(u64, 0)) != 0); }
IC(io_out) { RET(u64, K32(GetStdHandle, (u32)-11)); } IC(io_in) { RET(u64, K32(GetStdHandle, (u32)-10)); } IC(io_errh) { RET(u64, K32(GetStdHandle, (u32)-12)); }
IC(io_pipe) { i32 *e = A(i32 *, 2); u32 sa[6] = { 24, 0, 0, 0, 1, 0 }; err(t, e, (u32)K32(CreatePipe, A(u64, 0), A(u64, 1), (u64)sa, 0) != 0); RET(i32, !*e); }
IC(io_dup) { i32 *e = A(i32 *, 7); const bool ok = (u32)K32(DuplicateHandle, A(u64, 0), A(u64, 1), A(u64, 2), A(u64, 3), A(u32, 4), A(u32, 5), A(u32, 6)) != 0; err(t, e, ok); RET(i32, ok); }
IC(io_colon) { RET(i32, ':'); } IC(io_bs) { RET(i32, '\\'); } IC(io_sl) { RET(i32, '/'); } IC(io_semi) { RET(i32, ';'); } IC(io_nop) {}
IC(pa_temp) { u16 b[1024]; const u32 n = (u32)K32(GetTempPathW, 1024, (u64)b); RET(String *, str_u16(t, b, (i32)n)); }
IC(cd_tty) { u32 m; RET(i32, (u32)K32(GetConsoleMode, A(u64, 0), (u64)&m) != 0); } IC(cd_false) { RET(i32, 0); }
IC(di_free) { i32 *e = A(i32 *, 5); const bool ok = (u32)K32(GetDiskFreeSpaceExW, A(u64, 0), A(u64, 2), A(u64, 3), A(u64, 4)) != 0; err(t, e, ok); RET(i32, ok); } IC(di_type) { RET(u32, (u32)K32(GetDriveTypeW, A(u64, 0))); }
IC(di_fmt) { u16 b[64] = { 0 }; RET(String *, (u32)K32(GetVolumeInformationW, A(u64, 0), 0, 0, 0, 0, 0, (u64)b, 64) ? str_u16(t, b, (i32)wlen(b)) : NULL); }
IC(enc_cp) { i32 *cp = A(i32 *, 0); (void)t; *cp = (i32)K32(GetACP, 0); RET(u64, 0); }

#define IO(n) "System.IO.MonoIO::" n
const IcEnt ic_io[] = {
    { IO("CreateDirectory"), io_mkdir }, { IO("RemoveDirectory"), io_rmdir }, { IO("GetCurrentDirectory"), io_cwd }, { IO("SetCurrentDirectory"), io_chdir }, { IO("MoveFile"), io_move }, { IO("CopyFile"), io_copy }, { IO("DeleteFile"), io_del }, { IO("ReplaceFile"), io_repl }, { IO("GetFileAttributes"), io_getattr }, { IO("SetFileAttributes"), io_setattr }, { IO("GetFileType"), io_type }, { IO("FindFirstFile"), io_first }, { IO("FindNextFile"), io_next }, { IO("FindCloseFile"), io_fclose }, { IO("GetFileStat"), io_stat }, { IO("Open"), io_open }, { IO("Cancel_internal"), io_cancel }, { IO("Close"), io_close }, { IO("Read"), io_read }, { IO("Write"), io_write }, { IO("Seek"), io_seek }, { IO("Flush"), io_flush }, { IO("GetLength"), io_len }, { IO("SetLength"), io_setlen }, { IO("SetFileTime"), io_settime }, { IO("Lock"), io_lock }, { IO("Unlock"), io_unlock },
    { IO("get_ConsoleOutput"), io_out }, { IO("get_ConsoleInput"), io_in }, { IO("get_ConsoleError"), io_errh }, { IO("CreatePipe"), io_pipe }, { IO("DuplicateHandle"), io_dup }, { IO("get_VolumeSeparatorChar"), io_colon }, { IO("get_DirectorySeparatorChar"), io_bs }, { IO("get_AltDirectorySeparatorChar"), io_sl }, { IO("get_PathSeparator"), io_semi }, { IO("DumpHandles"), io_nop },
    { "System.IO.Path::get_temp_path", pa_temp }, { "System.ConsoleDriver::Isatty", cd_tty }, { "System.ConsoleDriver::InternalKeyAvailable", cd_false }, { "System.ConsoleDriver::TtySetup", cd_false }, { "System.ConsoleDriver::SetEcho", cd_false }, { "System.ConsoleDriver::SetBreak", cd_false }, { "System.IO.DriveInfo::GetDiskFreeSpaceInternal", di_free }, { "System.IO.DriveInfo::GetDriveTypeInternal", di_type }, { "System.IO.DriveInfo::GetDriveFormatInternal", di_fmt }, { "System.Text.EncodingHelper::InternalCodePage", enc_cp },
    { NULL, NULL } };

// ---- ngôn ngữ: mọi số liệu lấy từ GetLocaleInfoEx ----
typedef struct { i32 ansi, ebcdic, mac, oem; u8 rtl, sep; } TextData;
typedef struct { u16 name[86]; TextData td; } Loc;
static Loc *locs[1024]; static i32 nlocs;
static i32 loc_index(const u16 *name) { LOCKED(); for (i32 i = 0; i < nlocs; i++) { const u16 *a = locs[i]->name, *b = name; while (*a && *a == *b) a++, b++; if (*a == *b) { UNLOCK(); return i; } } if (nlocs == 1024) { UNLOCK(); return 0; } Loc *l = perm(sizeof *l); size_t n = wlen(name); if (n > 85) n = 85; memcpy(l->name, name, 2 * n); locs[nlocs] = l; const i32 r = nlocs++; UNLOCK(); return r; }
static i32 li(ClrThread *t, const u16 *n, u32 id, u16 *b, i32 cap) { b[0] = 0; const i32 k = (i32)K32(GetLocaleInfoEx, (u64)n, id, (u64)b, (u64)cap); return k > 0 ? k - 1 : 0; }
static i32 ln(ClrThread *t, const u16 *n, u32 id) { u16 b[128]; li(t, n, id, b, 128); i32 v = 0; for (u16 *p = b; *p >= '0' && *p <= '9'; p++) v = v * 10 + (*p - '0'); return v; }
static String *ls(ClrThread *t, const u16 *n, u32 id) { u16 b[512]; const i32 k = li(t, n, id, b, 512); return str_u16(t, b, k); }
static __thread bool any_lcid; // đang dựng văn hoá cha, chấp nhận loại không có LCID riêng (0x1000)
static bool fill_culture(ClrThread *t, Object *volatile o, const u16 *name, i32 lcid) {
    Class *c = o->cls; while (strcmp(c->name, "CultureInfo")) c = c->parent; u16 b[512]; if (!(u32)K32(IsValidLocaleName, (u64)name)) return false; if (!lcid) lcid = (i32)K32(LocaleNameToLCID, (u64)name, 0x08000000); if (!lcid || (lcid == 0x1000 && !any_lcid)) return false;
#define SS(f, id) do { String *s_ = ls(t, name, id); FLD(o, fld_off(c, f), String *) = s_; } while (0)
    SS("m_name", 0x5c); SS("englishname", 0x72); SS("nativename", 0x73); SS("win3lang", 3); SS("iso3lang", 0x67); SS("iso2lang", 0x59); const bool neutral = ln(t, name, 0x71) != 0; if (!neutral) SS("territory", 0x5a);
    Array *volatile v = arr_new(t, K.a_string, 16); String *g = str_utf8(t, "Gregorian Calendar"); for (i32 i = 0; i < v->len; i++) ARR(v, String *)[i] = g; FLD(o, fld_off(c, "native_calendar_names"), Array *) = v;
    li(t, name, 0x6d, b, 512); i32 par = b[0] ? (i32)K32(LocaleNameToLCID, (u64)b, 0x08000000) : 0x7f; FLD(o, fld_off(c, "cultureID"), i32) = lcid; FLD(o, fld_off(c, "parent_lcid"), i32) = par; const i32 k = loc_index(name); if (par == 0x1000) { // phần quản lý tìm cha theo LCID; cha chỉ có tên thì đặt sẵn ở đây
        Object *volatile q = obj_new(t, c); Method *ct = NULL; cls_members(c); for (u32 i = 0; i < c->nmethods; i++) { Method *m = &c->methods[i]; mth_sig(m); if (!strcmp(m->name, ".ctor") && m->nparams == 1 && m->params[0] == K.string) ct = m; }
        String *pn = str_u16(t, b, (i32)wlen(b)); const bool was = any_lcid; any_lcid = true; Object *x = clr_invoke_catch(t, ct, (u64[]){ (u64)q, (u64)pn }, NULL); any_lcid = was; if (x) clr_throw(t, x); FLD(o, fld_off(c, "parent_culture"), Object *) = q;
    }
    FLD(o, fld_off(c, "datetime_index"), i32) = k; FLD(o, fld_off(c, "number_index"), i32) = k;
    i32 cal = ln(t, name, 0x1009); FLD(o, fld_off(c, "default_calendar_type"), i32) = cal == 7 ? 2 << 8 : cal == 23 ? 3 << 8 : cal == 6 ? 4 << 8 : 1 << 8 | (cal == 2 ? 2 : 1); /* Thái, UmAlQura, Hijri */ Loc *l = locs[k]; l->td.ansi = ln(t, name, 0x1004); l->td.oem = ln(t, name, 0xb); l->td.mac = ln(t, name, 0x1011); l->td.ebcdic = ln(t, name, 0x1012); l->td.rtl = ln(t, name, 0x70) == 1; li(t, name, 0xc, b, 512); l->td.sep = (u8)b[0]; if (l->td.ansi == 65001 || !l->td.ansi) l->td.ansi = lcid == 0x409 || lcid == 9 ? 1252 : l->td.ansi; FLD(o, fld_off(c, "textinfo_data"), TextData *) = &l->td;
    return true;
}
IC(cu_name) { String *s = A(String *, 1); u16 b[86]; if (!s || s->len > 85) { RET(i32, 0); return; } memcpy(b, s->ch, 2 * (size_t)s->len + 2); const bool old = s->len == 6 && (b[0] | 32) == 'z' && (b[1] | 32) == 'h' && b[2] == '-' && (b[3] | 32) == 'c' && (b[4] | 32) == 'h' && ((b[5] | 32) == 's' || (b[5] | 32) == 't'); if (old) a2w((b[5] | 32) == 's' ? "zh-Hans" : "zh-Hant", -1, b, 86); // tên cũ trước Windows Vista
    u16 r1[200]; if ((i32)K32(GetLocaleInfoEx, (u64)b, 0x5c, (u64)r1, 200) > 0 && wlen(r1) <= 85) memcpy(b, r1, 2 * wlen(r1) + 2); const bool ok = fill_culture(t, A(Object *, 0), b, 0); if (ok && old) { Object *o = A(Object *, 0); Class *c = o->cls; while (strcmp(c->name, "CultureInfo")) c = c->parent; FLD(o, fld_off(c, "m_name"), String *) = A(String *, 1); { String *e = str_utf8(t, b[6] == 's' ? "Chinese (Simplified) Legacy" : "Chinese (Traditional) Legacy"); FLD(o, fld_off(c, "englishname"), String *) = e; } FLD(o, fld_off(c, "parent_lcid"), i32) = FLD(o, fld_off(c, "cultureID"), i32); } RET(i32, ok); }
IC(cu_lcid) { u16 b[90]; const i32 id = A(i32, 1); if ((i32)K32(LCIDToLocaleName, (u64)(u32)id, (u64)b, 85, 0x08000000) <= 0) { RET(i32, 0); return; } RET(i32, fill_culture(t, A(Object *, 0), b, id)); }
IC(w32_msg) { // như .NET Framework: bỏ dấu chấm và xuống dòng ở cuối câu của Windows
    const u32 e = A(u32, 0); u16 b[512]; i32 n = (i32)K32(FormatMessageW, 0x3200, 0, (u64)e, 0, (u64)b, 512, 0);
    if (n <= 0) { char u[40]; snprintf(u, sizeof u, "Unknown error (0x%x)", e); RET(String *, str_utf8(t, u)); return; }
    while (n > 0 && (b[n - 1] <= 32 || b[n - 1] == '.')) n--;
    RET(String *, str_u16(t, b, n));
}
IC(wm_exc) { // Win32Marshal.GetExceptionForWin32Error, câu và loại ngoại lệ theo __Error.WinIOError của .NET Framework
    const u32 e = A(u32, 0); String *ps = A(String *, 1); char *p = ps && ps->len ? str_c(ps) : NULL, m[2600]; const char *ns = "System.IO", *cls = "IOException"; bool file = false; m[0] = 0;
    switch (e) {
    case 2: cls = "FileNotFoundException"; file = true; if (p) snprintf(m, sizeof m, "Could not find file '%s'.", p); else snprintf(m, sizeof m, "Unable to find the specified file."); break;
    case 3: cls = "DirectoryNotFoundException"; if (p) snprintf(m, sizeof m, "Could not find a part of the path '%s'.", p); else snprintf(m, sizeof m, "Could not find a part of the path."); break;
    case 5: ns = "System"; cls = "UnauthorizedAccessException"; if (p) snprintf(m, sizeof m, "Access to the path '%s' is denied.", p); else snprintf(m, sizeof m, "Access to the path is denied."); break;
    case 206: cls = "PathTooLongException"; snprintf(m, sizeof m, "The specified path, file name, or both are too long. The fully qualified file name must be less than 260 characters, and the directory name must be less than 248 characters."); break;
    case 15: cls = "DriveNotFoundException"; snprintf(m, sizeof m, "Could not find the drive '%s'. The drive might not be ready or might not be mapped.", p ? p : ""); break;
    case 995: ns = "System"; cls = "OperationCanceledException"; snprintf(m, sizeof m, "The operation was canceled."); break;
    case 32: if (p) snprintf(m, sizeof m, "The process cannot access the file '%s' because it is being used by another process.", p); else snprintf(m, sizeof m, "The process cannot access the file because it is being used by another process."); break;
    case 80: if (p) snprintf(m, sizeof m, "The file '%s' already exists.", p); break;
    case 183: if (p) snprintf(m, sizeof m, "Cannot create \"%s\" because a file or directory with the same name already exists.", p); break;
    }
    if (!m[0]) { u16 b[512]; const i32 n = (i32)K32(FormatMessageW, 0x3200, 0, (u64)e, 0, (u64)b, 512, 0); if (n > 0) w2a(b, n, m, sizeof m); else snprintf(m, sizeof m, "Unknown error \"%d\".", (i32)e); }
    free(p); Object *volatile o = clr_exc_new(t, ns, cls, m); static u32 hr; if (!hr) hr = fld_off(o->cls, "_HResult"); if (!strcmp(cls, "IOException")) FLD(o, hr, i32) = (i32)(e & 0xffff0000u ? e : 0x80070000u | e);
    if (file && ps) FLD(o, fld_off(o->cls, "<FileName>k__BackingField"), String *) = A(String *, 1);
    RET(Object *, o);
}
IC(df_check) { // zlib báo lỗi: .NET ném InvalidDataException, Mono ném IOException
    Object *o = A(Object *, 0); const i32 e = A(i32, 1); if (e >= 0) return; Object **le = &FLD(o, fld_off(o->cls, "last_error"), Object *), *x = *le; *le = NULL; if (x) clr_throw(t, x);
    if (e == -3 || e == -5) { Class *c = image_find(o->cls->im, "System.IO", "InvalidDataException"); cls_ready(c); Object *volatile v = obj_new(t, c); Object *volatile m = &str_utf8(t, "Found invalid data while decoding.")->o; clr_invoke(t, cls_method(c, ".ctor", 1), (u64[]){ (u64)v, (u64)m }, NULL); clr_throw(t, v); }
    char *w = str_c(A(String *, 2)), b[200]; snprintf(b, sizeof b, "%s %s", e == -2 ? "Internal error" : e == -4 ? "Not enough memory" : e == -6 ? "Invalid version" : e == -10 ? "Invalid argument(s)" : e == -11 ? "IO error" : "Unknown error", w ? w : ""); free(w); clr_throw_new(t, "System.IO", "IOException", "%s", b);
}
IC(cu_current) { u16 b[90]; const i32 n = (i32)K32(GetUserDefaultLocaleName, (u64)b, 85); RET(String *, str_u16(t, b, n > 0 ? n - 1 : 0)); }
static Array *str_arr(ClrThread *t, const u16 *name, const u32 *ids, int n) { Array *volatile a = arr_new(t, K.a_string, n); for (int i = 0; i < n; i++) { String *s = ls(t, name, ids[i]); ARR(a, String *)[i] = s; } return a; }
static Array *formats(ClrThread *t, const u16 *n, u32 id, const char *const *more) { // mẫu mặc định đứng đầu
    int k = 0; while (more && more[k]) k++; Array *volatile a = arr_new(t, K.a_string, k + 1); String *s = ls(t, n, id); ARR(a, String *)[0] = s; for (int i = 0; i < k; i++) { s = str_utf8(t, more[i]); ARR(a, String *)[i + 1] = s; } return a;
}
IC(cd_fill) {
    Object *volatile o = A(Object *, 0); const i32 k = A(i32, 1); Class *c = o->cls; const u16 *name = locs[k]->name; const bool us = name[0] == 'e' && name[1] == 'n' && (!name[2] || (name[3] == 'U' && name[4] == 'S')); static const char *const usl[] = { "hh:mm:ss tt", "H:mm:ss", "HH:mm:ss", NULL }, *const uss[] = { "hh:mm tt", "H:mm", "HH:mm", NULL };
    SS("sAM1159", 0x28); SS("sPM2359", 0x29); SS("sTimeSeparator", 0x1e); Array *x = formats(t, name, 0x1003, us ? usl : NULL); FLD(o, fld_off(c, "saLongTimes"), Array *) = x; x = formats(t, name, 0x79, us ? uss : NULL); FLD(o, fld_off(c, "saShortTimes"), Array *) = x;
    const i32 fd = ln(t, name, 0x100c); FLD(o, fld_off(c, "iFirstDayOfWeek"), i32) = (fd + 1) % 7; FLD(o, fld_off(c, "iFirstWeekOfYear"), i32) = ln(t, name, 0x100d); // waCalendars để trống: phần quản lý tự suy từ ngôn ngữ
}
IC(cal_fill) {
    Object *volatile o = A(Object *, 0); String *nm = A(String *, 1); Class *c = o->cls; u16 name[90]; if (nm->len > 85) { RET(i32, 0); return; } memcpy(name, nm->ch, 2 * (size_t)nm->len + 2); const bool us = name[0] == 'e' && name[1] == 'n' && (!name[2] || (name[3] | 0x20) == 'u'); u32 id[13];
    static const char *const usd[] = { "M/d/yy", "MM/dd/yy", "MM/dd/yyyy", "yy/MM/dd", "yyyy-MM-dd", "dd-MMM-yy", NULL }, *const uslong[] = { "MMMM d, yyyy", "dddd, d MMMM, yyyy", "d MMMM, yyyy", NULL };
    { String *s = str_utf8(t, "Gregorian Calendar"); FLD(o, fld_off(c, "sNativeName"), String *) = s; } { // engine không có mẫu tháng-ngày riêng cho từng văn hoá: lấy đoạn từ ngày tới tháng trong mẫu ngày dài
        u16 lg[160], md_[90]; li(t, name, 0x20, lg, 160); li(t, name, 0x78, md_, 90); int d = -1, de = 0, m = -1, me = 0, sm = -1; bool q = false;
        for (int i = 0; lg[i]; i++) { if (lg[i] == '\'') { q = !q; continue; } if (q) continue; if (lg[i] == 'd') { int k = i; while (lg[k] == 'd') k++; if (k - i <= 2 && d < 0) d = i, de = k; i = k - 1; } else if (lg[i] == 'M') { int k = i; while (lg[k] == 'M') k++; if (k - i >= 4 && m < 0) m = i, me = k; if (k - i <= 2 && sm < 0) sm = i; i = k - 1; } }
        if (d >= 0 && m > d && md_[0] == 'M') { memmove(md_, lg + d, 2 * (size_t)(me - d)); md_[me - d] = 0; }
        else if (sm >= 0 && d > sm && md_[0] == 'M') { int k = de; if (lg[k] == '\'') { k++; while (lg[k] && lg[k] != '\'') k++; if (lg[k]) k++; } memmove(md_, lg + sm, 2 * (size_t)(k - sm)); md_[k - sm] = 0; } // Nhật, Trung, Hàn: M'月'd'日'
        String *s_ = str_u16(t, md_, (i32)wlen(md_)); FLD(o, fld_off(c, "sMonthDay"), String *) = s_; } Array *x;
#define SA(f, v) do { x = (v); FLD(o, fld_off(c, f), Array *) = x; } while (0)
    SA("saShortDates", formats(t, name, 0x1f, us ? usd : NULL)); SA("saLongDates", formats(t, name, 0x20, us ? uslong : NULL)); SA("saYearMonths", formats(t, name, 0x1006, NULL)); for (int i = 0; i < 7; i++) id[i] = 0x2a + (u32)(i + 6) % 7; SA("saDayNames", str_arr(t, name, id, 7)); for (int i = 0; i < 7; i++) id[i] = 0x31 + (u32)(i + 6) % 7; SA("saAbbrevDayNames", str_arr(t, name, id, 7)); for (int i = 0; i < 7; i++) id[i] = 0x60 + (u32)(i + 6) % 7; SA("saSuperShortDayNames", str_arr(t, name, id, 7));
    for (int g = 0; g < 2; g++) { Array *volatile a1 = arr_new(t, K.a_string, 13), *volatile a2 = arr_new(t, K.a_string, 13); for (u32 i = 0; i < 13; i++) { String *s = i < 12 ? ls(t, name, (0x38 + i) | (g ? 0x10000000u : 0)) : str_alloc(t, 0); ARR(a1, String *)[i] = s; s = i < 12 ? ls(t, name, (0x44 + i) | (g ? 0x10000000u : 0)) : str_alloc(t, 0); ARR(a2, String *)[i] = s; } FLD(o, fld_off(c, g ? "saMonthGenitiveNames" : "saMonthNames"), Array *) = a1; FLD(o, fld_off(c, g ? "saAbbrevMonthGenitiveNames" : "saAbbrevMonthNames"), Array *) = a2; }
    RET(i32, 1);
}
typedef struct { i32 v[23]; } Nfe; // thứ tự trường của NumberFormatEntryManaged
IC(num_fill) {
    const u16 *n = locs[A(i32, 0)]->name; Nfe *f = A(Nfe *, 1); char *p = calloc(1, 4096); i32 at = 1; u16 b[128];
#define TX(k, id) do { li(t, n, id, b, 128); f->v[k] = at; at += (i32)w2a(b, -1, p + at, (size_t)(4096 - at)) + 1; } while (0)
    f->v[0] = ln(t, n, 0x19); TX(1, 0x16); TX(2, 0x17); f->v[5] = ln(t, n, 0x1c); f->v[6] = ln(t, n, 0x1b); TX(7, 0x14); TX(8, 0x69); TX(9, 0x6b); TX(10, 0x51); f->v[11] = ln(t, n, 0x11); TX(12, 0xe); TX(13, 0xf); f->v[16] = ln(t, n, 0x1010); TX(17, 0x77); f->v[18] = ln(t, n, 0x74); f->v[19] = ln(t, n, 0x75); TX(20, 0x76); TX(21, 0x6a);
    li(t, n, 0x50, b, 128); if (!b[0]) { b[0] = '+'; b[1] = 0; } f->v[22] = at; at += (i32)w2a(b, -1, p + at, (size_t)(4096 - at)) + 1;
    for (int g = 0; g < 2; g++) { li(t, n, g ? 0x10 : 0x18, b, 128); i32 s0 = -1, s1 = -1; if (b[0] >= '0' && b[0] <= '9') s0 = b[0] - '0'; if (b[1] == ';' && b[2] >= '1' && b[2] <= '9') s1 = b[2] - '0'; f->v[g ? 14 : 3] = s0; f->v[g ? 15 : 4] = s1; }
    RET(char *, p);
}
IC(cu_list) { // engine không có hàm liệt kê tên: dò các LCID có sẵn
    const bool neu = A(u8, 0), spec = A(u8, 1); static Class *c; if (!c) c = cls_get("System.Globalization", "CultureInfo"); u16 b[90]; static u32 ids[1200]; static int n; if (!n) for (u32 sub = 0; sub < 0x20; sub++) for (u32 k = 1; k < 0x93; k++) { const u32 id = sub << 10 | k; if ((i32)K32(LCIDToLocaleName, id, (u64)b, 85, 0x08000000) > 1 && n < 1200) ids[n++] = id; }
    int m = 0; u32 *pick = malloc(sizeof ids); for (int i = 0; i < n; i++) { K32(LCIDToLocaleName, ids[i], (u64)b, 85, 0x08000000); const bool nt = ln(t, b, 0x71) != 0; if (nt ? neu : spec) pick[m++] = ids[i]; } Array *volatile a1 = arr_new(t, cls_array(c), m + (neu ? 1 : 0)); Method *ct = NULL; cls_members(c); for (u32 i = 0; i < c->nmethods; i++) { mth_sig(&c->methods[i]); if (!strcmp(c->methods[i].name, ".ctor") && c->methods[i].nparams == 1 && c->methods[i].params[0] == K.i4) ct = &c->methods[i]; }
    int z = neu ? 1 : 0; for (int i = 0; i < m; i++) { Object *volatile o = obj_new(t, c); if (clr_invoke_catch(t, ct, (u64[]){ (u64)o, pick[i] }, NULL)) continue; ARR(a1, Object *)[z++] = o; } free(pick); if (z < a1->len) { Array *a2 = arr_new(t, cls_array(c), z); memcpy(a2->data, a1->data, 8 * (size_t)z); a1 = a2; } RET(Array *, a1);
}
IC(rg_name) {
    Object *volatile o = A(Object *, 0); String *s = A(String *, 1); Class *c = o->cls; u16 name[90]; const u16 *q = s->ch; bool ok = false; if (s->len == 2) { for (u32 sub = 1; sub < 0x20 && !ok; sub++) for (u32 k = 1; k < 0x93 && !ok; k++) { u16 r2[16]; if ((i32)K32(LCIDToLocaleName, sub << 10 | k, (u64)name, 85, 0) <= 1) continue; if (li(t, name, 0x5a, r2, 16) == 2 && (r2[0] | 32) == (q[0] | 32) && (r2[1] | 32) == (q[1] | 32) && ln(t, name, 0x71) == 0) ok = true; } if ((q[0] | 32) == 'u' && (q[1] | 32) == 's') a2w("en-US", -1, name, 90); } else if (s->len < 86) { memcpy(name, s->ch, 2 * (size_t)s->len + 2); ok = (u32)K32(IsValidLocaleName, (u64)name) != 0 && ln(t, name, 0x71) == 0; }
    if (!ok) { RET(i32, 0); return; } SS("iso2Name", 0x5a); SS("iso3Name", 0x68); SS("win3Name", 7); SS("englishName", 0x1002); SS("nativeName", 8); SS("currencySymbol", 0x14); SS("isoCurrencySymbol", 0x15); SS("currencyEnglishName", 0x1007); SS("currencyNativeName", 0x1008); FLD(o, fld_off(c, "regionId"), i32) = ln(t, name, 0x5b); RET(i32, 1);
}
static u32 nls_flags(u32 o) { u32 f = 0x08000000; if (o & 1) f |= 1; if (o & 2) f |= 2; if (o & 4) f |= 4; if (o & 8) f |= 0x10000; if (o & 16) f |= 0x20000; if (o & 0x20000000) f |= 0x1000; return f; }
static const u16 *sort_name(Object *ci) { static u32 off; if (!off) off = fld_off(ci->cls, "_sortName"); String *s = FLD(ci, off, String *); return s ? s->ch : u""; }
static i32 ord(const u16 *a, i32 n, const u16 *b, i32 m, bool ci) { const i32 k = n < m ? n : m; for (i32 i = 0; i < k; i++) { u32 x = a[i], y = b[i]; if (ci) { if (x - 'a' < 26) x -= 32; if (y - 'a' < 26) y -= 32; } if (x != y) return x < y ? -1 : 1; } return n == m ? 0 : n < m ? -1 : 1; }
static bool plain(const u16 *p, i32 n) { for (i32 i = 0; i < n; i++) if (p[i] - 1u >= 0x7f) return false; return true; }
static Method *coll(const char *name, int np) { // bộ so chuỗi theo văn hoá viết bằng C# của thư viện: dùng cho chuỗi ngoài ASCII, bảng của engine chỉ đủ cho ASCII
    Class *c = cls_get("System.Globalization", "CompareInfo"); cls_ready(c); cls_members(c); for (u32 i = 0; i < c->nmethods; i++) if (!strcmp(c->methods[i].name, name)) { mth_sig(&c->methods[i]); if (c->methods[i].nparams == np && c->methods[i].params[3] == K.string) return &c->methods[i]; } return NULL;
}
IC(cmp_switch) { // this, str1, off1, len1, str2, off2, len2, options
    Object *ci = A(Object *, 0); String *x = A(String *, 1), *y = A(String *, 4); const i32 o1 = A(i32, 2), l1 = A(i32, 3), o2 = A(i32, 5), l2 = A(i32, 6); const u32 op = A(u32, 7); const u16 *p = x->ch + o1, *q = y->ch + o2;
    if (op == 0x40000000) { RET(i32, ord(p, l1, q, l2, false)); return; } if (l1 == l2 && !memcmp(p, q, 2 * (size_t)l1)) { RET(i32, 0); return; }
    if (!(op & 0x10000000) && !(plain(p, l1) && plain(q, l2))) { static Method *m; if (!m) m = coll("internal_compare_managed", 7); if (m) { i32 v = 0; clr_invoke(t, m, (u64 *)a, &v); RET(i32, v); return; } }
    const i32 v = (i32)K32(CompareStringEx, (u64)sort_name(ci), nls_flags(op), (u64)p, (u32)l1, (u64)q, (u32)l2, 0, 0, 0); RET(i32, v ? v - 2 : ord(p, l1, q, l2, false));
}
IC(idx_switch) { // this, s1, sindex, count, s2, opt, first
    Object *ci = A(Object *, 0); String *s = A(String *, 1), *f = A(String *, 4); const i32 si = A(i32, 2), n = A(i32, 3); const u32 op = A(u32, 5); const bool first = A(u8, 6); const i32 from = first ? si : si - n + 1; if (!f->len) { RET(i32, si); return; } if (n <= 0) { RET(i32, -1); return; } i32 at;
    if (!(op & 0x50000000) && !(plain(s->ch + from, n) && plain(f->ch, f->len))) { static Method *m; if (!m) m = coll("internal_index_managed", 6); if (m) { i32 v = 0; clr_invoke(t, m, (u64 *)a, &v); RET(i32, v); return; } }
    if (op & 0x50000000) { at = -1; const bool ic = (op & 0x10000000) != 0; for (i32 k = 0; k + f->len <= n; k++) { const i32 z = first ? from + k : from + n - f->len - k; if (!ord(s->ch + z, f->len, f->ch, f->len, ic)) { at = z - from; break; } } } else { i32 got = 0; at = (i32)K32(FindNLSStringEx, (u64)sort_name(ci), nls_flags(op) | (first ? 0x400000 : 0x800000), (u64)(s->ch + from), (u32)n, (u64)f->ch, (u32)f->len, (u64)&got, 0, 0, 0); }
    RET(i32, at < 0 ? -1 : at + from);
}
IC(cmp_icall) { const i32 v = (i32)K32(CompareStringEx, (u64)u"", nls_flags(A(u32, 4)), A(u64, 0), (u32)A(i32, 1), A(u64, 2), (u32)A(i32, 3), 0, 0, 0); RET(i32, v - 2); }
static void nf(ClrThread *t, String *s, u32 form, u8 *a, void *r) { (void)a; i32 n = (i32)K32(NormalizeString, form, (u64)s->ch, (u32)s->len, 0, 0); if (n <= 0) n = s->len * 3 + 16; u16 *b = malloc(2 * (size_t)n + 2); n = (i32)K32(NormalizeString, form, (u64)s->ch, (u32)s->len, (u64)b, (u32)n); String *o = n > 0 ? str_u16(t, b, n) : s; free(b); RET(String *, o); }
static u32 nform(i32 f) { return f == 0 ? 1 : f == 1 ? 2 : f == 2 ? 5 : f == 3 ? 6 : (u32)f; }
IC(nrm_do) { nf(t, A(String *, 0), A(u32, 1), a, r); } IC(nrm_doi) { nf(t, A(String *, 0), nform(A(i32, 1)), a, r); }
IC(nrm_is) { String *s = A(String *, 0); RET(i32, (u32)K32(IsNormalizedString, A(u32, 1), (u64)s->ch, (u32)s->len) != 0); } IC(nrm_isi) { String *s = A(String *, 0); RET(i32, (u32)K32(IsNormalizedString, nform(A(i32, 1)), (u64)s->ch, (u32)s->len) != 0); }
const IcEnt ic_globe[] = {
    { "System.Text.Normalization::load_normalization_resource", io_nop },
    { "System.Globalization.CultureInfo::construct_internal_locale_from_name", cu_name }, { "System.Globalization.CultureInfo::construct_internal_locale_from_lcid", cu_lcid }, { "System.Globalization.CultureInfo::get_current_locale_name", cu_current }, { "System.Globalization.CultureInfo::internal_get_cultures", cu_list }, { "System.Globalization.CultureData::fill_culture_data", cd_fill }, { "System.Globalization.CultureData::fill_number_data", num_fill }, { "System.Globalization.CalendarData::fill_calendar_data", cal_fill }, { "System.Globalization.RegionInfo::construct_internal_region_from_name", rg_name }, { "System.Globalization.CompareInfo::internal_compare_icall", cmp_icall },
    { "+System.ComponentModel.Win32Exception::GetErrorMessage", w32_msg }, { "+System.IO.Win32Marshal::GetExceptionForWin32Error(System.Int32,System.String)", wm_exc }, { "+System.IO.Compression.DeflateStreamNative::CheckResult", df_check }, { "+System.Globalization.CompareInfo::internal_compare_switch", cmp_switch }, { "+System.Globalization.CompareInfo::internal_index_switch", idx_switch }, { "+System.Text.Normalization::Normalize(System.String,System.Text.NormalizationForm)", nrm_do }, { "+System.Text.Normalization::IsNormalized(System.String,System.Text.NormalizationForm)", nrm_is }, { "+System.Text.Normalization::Normalize(System.String,System.Int32)", nrm_doi }, { "+System.Text.Normalization::IsNormalized(System.String,System.Int32)", nrm_isi },
    { NULL, NULL } };
const IcEnt ic_marshal[] = { { NULL, NULL } };
