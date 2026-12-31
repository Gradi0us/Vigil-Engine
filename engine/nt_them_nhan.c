// Hàm hệ thống thêm cho kernel32, ntdll, advapi32 và các DLL nhỏ quanh chúng. Bảng api_nhan đứng sau bảng chính, nên chỉ có hiệu lực với tên chưa ai viết.
// Phần lớn là biến thể của hàm đã có (A/W, Ex, Transacted, bản Rtl/Nt của hàm Win32): đổi tham số rồi gọi hàm gốc qua đúng cửa mà chương trình gọi.
#define _GNU_SOURCE
#include "nt_ext.h"
#include <pthread.h>
#include <time.h>
#include <unistd.h>
#include <sys/stat.h>
#include <arpa/inet.h>
#include <net/if.h>

#define UNUSED __attribute__((unused))
#define F(n) static u64 f_##n(Cpu *c UNUSED)
enum { S_PARAM = 0xC000000Du, S_NOTIMPL = 0xC0000002u, S_SMALL = 0xC0000023u, S_NOMEM = 0xC0000017u, S_NONAME = 0xC0000034u, S_HANDLE = 0xC0000008u, S_NOTSUP = 0xC00000BBu, S_OVERFLOW = 0x80000005u };
static u64 call(Cpu *c, const char *dll, const char *name, int n, const u64 *a) { u64 f = api_address(dll, name); if (!f) { set_err(c, 127); return 0; } return guest_call(c, f, n, a); }
#define CALL(dll, name, ...) call(c, dll, name, (int)(sizeof((u64[]){ __VA_ARGS__ }) / 8), (u64[]){ __VA_ARGS__ })
#define K32(name, ...) CALL("kernel32", name, __VA_ARGS__)
static u64 pass(Cpu *c, const char *dll, const char *name, int n) { u64 a[12]; for (int i = 0; i < n; i++) a[i] = arg(c, i); return call(c, dll, name, n, a); }
static u64 fail(Cpu *c, u32 e) { set_err(c, e); return 0; }
static u32 status_of(u32 e) {
    switch (e) { case 0: case 1: return 0xC0000001u; case 2: return S_NONAME; case 3: return 0xC000003Au; case 5: return 0xC0000022u; case 6: return S_HANDLE; case 8: return S_NOMEM; case 87: return S_PARAM; case 122: return S_SMALL; case 234: return S_OVERFLOW;
        case 183: return 0xC0000035u; case 1336: return 0xC0000077u; case 1337: return 0xC0000078u; case 1338: return 0xC0000079u; case 1344: return 0xC0000099u; case 1314: return 0xC0000061u; case 259: return 0x8000001Au; }
    return 0xC0000001u;
}
static u64 nts(Cpu *c, u64 ok) { return ok ? 0 : status_of(get_err(c)); }
#define SAME(from, dll, to, n) F(from) { return pass(c, dll, #to, n); }               // cùng tham số, bỏ bớt phần đuôi
#define SAME2(from, dll, to, n) SAME(from##A, dll, to##A, n) SAME(from##W, dll, to##W, n)
#define NTS(from, dll, to, n) F(from) { set_err(c, 0); return nts(c, (u32)pass(c, dll, #to, n)); } // bản Win32 trả BOOL, bản nhân trả NTSTATUS
#define ERRS(name, v) F(name) { return v; }

typedef struct { u16 len, max; u32 pad; u64 buf; } UStr;
#define US(i) ((UStr *)arg(c, i))
#define UW(u) ((u16 *)(u)->buf)
static i64 now100(int clock) { struct timespec t; clock_gettime(clock, &t); return (i64)t.tv_sec * 10000000 + t.tv_nsec / 100; }
static u64 filetime(void) { return (u64)now100(CLOCK_REALTIME) + 116444736000000000ull; }

// ======== kernel32: giao dịch. Hệ tệp ở đây không có giao dịch, nên việc làm ngay và Commit luôn được ========
SAME2(CopyFileTransacted, "kernel32", CopyFileEx, 6) SAME2(CreateDirectoryTransacted, "kernel32", CreateDirectoryEx, 3) SAME2(CreateFileTransacted, "kernel32", CreateFile, 7)
SAME2(CreateHardLinkTransacted, "kernel32", CreateHardLink, 3) SAME2(CreateSymbolicLinkTransacted, "kernel32", CreateSymbolicLink, 3) SAME2(DeleteFileTransacted, "kernel32", DeleteFile, 1)
SAME2(FindFirstFileTransacted, "kernel32", FindFirstFileEx, 6) SAME2(GetCompressedFileSizeTransacted, "kernel32", GetCompressedFileSize, 2) SAME2(GetFileAttributesTransacted, "kernel32", GetFileAttributesEx, 3)
SAME2(GetFullPathNameTransacted, "kernel32", GetFullPathName, 4) SAME2(GetLongPathNameTransacted, "kernel32", GetLongPathName, 3) SAME2(MoveFileTransacted, "kernel32", MoveFileWithProgress, 5)
SAME2(RemoveDirectoryTransacted, "kernel32", RemoveDirectory, 1) SAME2(SetFileAttributesTransacted, "kernel32", SetFileAttributes, 2)
SAME(FindFirstFileNameTransactedW, "kernel32", FindFirstFileNameW, 4) SAME(FindFirstStreamTransactedW, "kernel32", FindFirstStreamW, 4)
// ngữ cảnh kích hoạt: tên có đuôi Worker là lối vào cũ của cùng hàm
SAME(ActivateActCtxWorker, "kernel32", ActivateActCtx, 2) SAME(AddRefActCtxWorker, "kernel32", AddRefActCtx, 1) SAME(CreateActCtxWWorker, "kernel32", CreateActCtxW, 1) SAME(DeactivateActCtxWorker, "kernel32", DeactivateActCtx, 2)
SAME(FindActCtxSectionStringWWorker, "kernel32", FindActCtxSectionStringW, 5) SAME(GetCurrentActCtxWorker, "kernel32", GetCurrentActCtx, 1) SAME(QueryActCtxWWorker, "kernel32", QueryActCtxW, 7) SAME(ReleaseActCtxWorker, "kernel32", ReleaseActCtx, 1)
F(FindActCtxSectionGuid) { return fail(c, 14007); } // ERROR_SXS_KEY_NOT_FOUND: không manifest nào khai COM theo GUID
#define f_FindActCtxSectionGuidWorker f_FindActCtxSectionGuid
F(QueryActCtxSettingsW) { return act_query_setting(c); }
F(ZombifyActCtx) { return 1; }
SAME(GetApplicationRestartSettingsWorker, "kernel32", GetApplicationRestartSettings, 4) SAME(WerSetFlagsWorker, "kernel32", WerSetFlags, 1) SAME(WerGetFlagsWorker, "kernel32", WerGetFlags, 2)
SAME(WerRegisterFileWorker, "kernel32", WerRegisterFile, 3) SAME(WerRegisterMemoryBlockWorker, "kernel32", WerRegisterMemoryBlock, 2) SAME(WerRegisterRuntimeExceptionModuleWorker, "kernel32", WerRegisterRuntimeExceptionModule, 2)
SAME(WerUnregisterFileWorker, "kernel32", WerUnregisterFile, 1) SAME(WerUnregisterMemoryBlockWorker, "kernel32", WerUnregisterMemoryBlock, 1) SAME(WerUnregisterRuntimeExceptionModuleWorker, "kernel32", WerUnregisterRuntimeExceptionModule, 2)
SAME(uaw_lstrcmpW, "kernel32", lstrcmpW, 2) SAME(uaw_lstrcmpiW, "kernel32", lstrcmpiW, 2) SAME(uaw_lstrlenW, "kernel32", lstrlenW, 1) SAME(uaw_wcschr, "crt", wcschr, 2) SAME(uaw_wcscpy, "crt", wcscpy, 2)
SAME(uaw_wcsicmp, "crt", _wcsicmp, 2) SAME(uaw_wcslen, "crt", wcslen, 1) SAME(uaw_wcsrchr, "crt", wcsrchr, 2)
SAME(GetDateFormatAWorker, "kernel32", GetDateFormatA, 6) SAME(GetDateFormatWWorker, "kernel32", GetDateFormatW, 6) SAME(GetTimeFormatAWorker, "kernel32", GetTimeFormatA, 6) SAME(GetTimeFormatWWorker, "kernel32", GetTimeFormatW, 6)
SAME(CancelTimerQueueTimer, "kernel32", DeleteTimerQueueTimer, 2) SAME2(SetFirmwareEnvironmentVariableEx, "kernel32", SetFirmwareEnvironmentVariable, 4)
SAME(SetVolumeMountPointWStub, "kernel32", SetVolumeMountPointW, 2) SAME(PrivCopyFileExW, "kernel32", CopyFileExW, 6) SAME(PrivMoveFileIdentityW, "kernel32", MoveFileExW, 3) SAME(CopyLZFile, "kernel32", LZCopy, 2) SAME(LZCloseFile, "kernel32", LZClose, 1)
F(ReadConsoleInputExA) { return pass(c, "kernel32", U32(4) & 1 ? "PeekConsoleInputA" : "ReadConsoleInputA", 4); }
F(ReadConsoleInputExW) { return pass(c, "kernel32", U32(4) & 1 ? "PeekConsoleInputW" : "ReadConsoleInputW", 4); }
F(RegisterWaitForSingleObjectEx) { u64 h = 0; return K32("RegisterWaitForSingleObject", (u64)&h, arg(c, 0), arg(c, 1), arg(c, 2), U32(3), U32(4)) ? h : 0; }
F(SetTimerQueueTimer) { u64 h = 0; return K32("CreateTimerQueueTimer", (u64)&h, arg(c, 0), arg(c, 1), arg(c, 2), U32(3), U32(4), U32(5) ? 0x20 : 0) ? h : 0; }
F(LoadModule) { // trên 31 là chạy được
    u8 *b = P(u8, 1); u64 si[13] = { 104 }, pi[3]; if (!b) return fail(c, 87);
    char line[1024], tail[260] = ""; u8 *t = *(u8 **)(b + 8); if (t) snprintf(tail, sizeof tail, "%.*s", t[0], t + 1);
    snprintf(line, sizeof line, "\"%s\" %s", P(char, 0), tail);
    if (!K32("CreateProcessA", 0, (u64)line, 0, 0, 0, 0, 0, 0, (u64)si, (u64)pi)) return get_err(c);
    K32("CloseHandle", pi[0]); K32("CloseHandle", pi[1]); return 33;
}
F(SetStdHandleEx) { if (P(u64, 2)) *P(u64, 2) = K32("GetStdHandle", U32(0)); return K32("SetStdHandle", U32(0), arg(c, 1)); }
F(DuplicateConsoleHandle) { u64 h = 0; return K32("DuplicateHandle", ~0ull, arg(c, 0), ~0ull, (u64)&h, U32(1), U32(2), U32(3)) ? h : ~0ull; }
SAME(CloseConsoleHandle, "kernel32", CloseHandle, 1)
F(VerifyConsoleIoHandle) { u32 m; return K32("GetConsoleMode", arg(c, 0), (u64)&m) != 0; }
F(GetConsoleInputWaitHandle) { return K32("GetStdHandle", 0xfffffff6u); }
F(ShowConsoleCursor) { u32 i[2] = { 25, U32(1) }; K32("SetConsoleCursorInfo", arg(c, 0), (u64)i); return U32(1) ? 0 : ~0u; }
static u64 zero_ok(Cpu *c UNUSED) { return 1; }
#define YES(n) static u64 f_##n(Cpu *c) { return zero_ok(c); }
F(GetConsoleKeyboardLayoutNameA) { strcpy(P(char, 0), "00000409"); return 1; }
F(GetConsoleKeyboardLayoutNameW) { a2w("00000409", -1, P(u16, 0), 9); return 1; }
F(GetConsoleAliasExesLengthA) { return 0; }
F(GetConsoleAliasExesA) { if (U32(1)) *P(u8, 0) = 0; return 0; }
F(GetConsoleAliasExesW) { if (U32(1) > 1) *P(u16, 0) = 0; return 0; }
F(GetConsoleCommandHistoryLengthA) { return 0; }
F(ExpungeConsoleCommandHistoryA) { return 0; }
F(GetNumberOfConsoleFonts) { return 1; }
F(GetConsoleFontInfo) { if (!U32(2)) return 0; u32 *o = P(u32, 3); o[0] = 0; o[1] = 16u << 16 | 8; return 1; }
YES(SetConsoleFont) YES(SetConsoleIcon) YES(SetConsoleMenuClose) YES(SetConsoleKeyShortcuts) YES(SetConsoleNumberOfCommandsA) YES(SetLastConsoleEventActive) YES(SetTermsrvAppInstallMode)
#define f_SetConsoleNumberOfCommandsW f_SetConsoleNumberOfCommandsA
F(TermsrvAppInstallMode) { return 0; }
F(GetExpandedNameA) { snprintf(P(char, 1), 260, "%s", P(char, 0)); return 1; } // LZEXPAND: tệp không nén theo kiểu cũ thì tên giữ nguyên
F(GetExpandedNameW) { u16 *s = P(u16, 0), *d = P(u16, 1); int i = 0; for (; i < 259 && s[i]; i++) d[i] = s[i]; d[i] = 0; return 1; }
F(LZStart) { return 1; } F(LZDone) { return 0; }
F(LocalFileTimeToLocalSystemTime) { return K32("FileTimeToSystemTime", arg(c, 1), arg(c, 2)); }
F(LocalSystemTimeToLocalFileTime) { return K32("SystemTimeToFileTime", arg(c, 1), arg(c, 2)); }
static u64 enum_cal(Cpu *c, bool w, int style) { // tên lịch, năm hai chữ số...: hỏi GetCalendarInfoW rồi gọi lại
    u16 t[128]; char a[256]; u32 lcid = U32(1), cal = U32(2), type = U32(3); u64 fn = arg(c, 0); if (cal == ~0u) cal = 1;
    if (style == 2) { lcid = 0x409; type = U32(4); }
    if (!K32("GetCalendarInfoW", lcid, cal, type, (u64)t, 128, 0)) return 0;
    if (!w) w2a(t, -1, a, sizeof a);
    guest_call(c, fn, style == 2 ? 4 : 2, (u64[]){ w ? (u64)t : (u64)a, cal, 0, style == 2 ? arg(c, 5) : 0 }); return 1;
}
F(EnumCalendarInfoA) { return enum_cal(c, false, 0); } F(EnumCalendarInfoW) { return enum_cal(c, true, 0); }
F(EnumCalendarInfoExA) { return enum_cal(c, false, 1); } F(EnumCalendarInfoExW) { return enum_cal(c, true, 1); }
F(EnumCalendarInfoExEx) { return enum_cal(c, true, 2); }
static u64 lang_groups(Cpu *c, bool w) { static const struct { u32 id; const char *n; } g[] = { { 1, "Western Europe and United States" }, { 2, "Central Europe" }, { 5, "Cyrillic" }, { 14, "Vietnamese" } };
    for (int i = 0; i < 4; i++) { char id[8]; u16 a[8], b[64]; snprintf(id, sizeof id, "%x", g[i].id); a2w(id, -1, a, 8); a2w(g[i].n, -1, b, 64); if (!guest_call(c, arg(c, 0), 5, (u64[]){ g[i].id, w ? (u64)a : (u64)id, w ? (u64)b : (u64)g[i].n, 1, arg(c, 2) })) break; } return 1; }
F(EnumSystemLanguageGroupsA) { return lang_groups(c, false); } F(EnumSystemLanguageGroupsW) { return lang_groups(c, true); }
F(EnumLanguageGroupLocalesW) { u16 t[16]; a2w("00000409", -1, t, 16); guest_call(c, arg(c, 0), 4, (u64[]){ U32(1), 0x409, (u64)t, arg(c, 3) }); return 1; }
F(EnumLanguageGroupLocalesA) { guest_call(c, arg(c, 0), 4, (u64[]){ U32(1), 0x409, (u64)"00000409", arg(c, 3) }); return 1; }
F(IdnToNameprepUnicode) { return K32("LCMapStringEx", 0, 0x100, arg(c, 1), U32(2), arg(c, 3), U32(4), 0, 0, 0); }
F(DnsHostnameToComputerNameW) { u16 *s = P(u16, 0), *d = P(u16, 1); u32 *n = P(u32, 2), k = 0; while (s[k] && s[k] != '.' && k < 15) k++; if (*n < k + 1) { *n = k + 1; return fail(c, 234); } for (u32 i = 0; i < k; i++) d[i] = upper16(s[i]); d[k] = 0; *n = k; return 1; }
F(DnsHostnameToComputerNameA) { char *s = P(char, 0), *d = P(char, 1); u32 *n = P(u32, 2), k = 0; while (s[k] && s[k] != '.' && k < 15) k++; if (*n < k + 1) { *n = k + 1; return fail(c, 234); } for (u32 i = 0; i < k; i++) d[i] = (char)upper16((u8)s[i]); d[k] = 0; *n = k; return 1; }
SAME(DnsHostnameToComputerNameExW, "kernel32", DnsHostnameToComputerNameW, 3)
F(EnumerateLocalComputerNamesW) { return K32("GetComputerNameExW", 0, arg(c, 2), arg(c, 3)) ? 0 : get_err(c); }
F(EnumerateLocalComputerNamesA) { return K32("GetComputerNameExA", 0, arg(c, 2), arg(c, 3)) ? 0 : get_err(c); }
F(GetNamedPipeClientComputerNameA) { return K32("GetComputerNameA", arg(c, 1), (u64)&(u32){ U32(2) }); }
F(GetNamedPipeClientComputerNameW) { return K32("GetComputerNameW", arg(c, 1), (u64)&(u32){ U32(2) / 2 }); }
F(GetDiskSpaceInformationW) { u32 v[4]; u64 r = K32("GetDiskFreeSpaceW", arg(c, 0), (u64)v, (u64)(v + 1), (u64)(v + 2), (u64)(v + 3)); if (!r) return 0x80070000u | get_err(c); u64 *o = P(u64, 1); memset(o, 0, 96); o[0] = o[3] = v[3]; o[2] = o[5] = v[2]; o[1] = 0; o[6] = v[3] - v[2]; ((u32 *)o)[22] = v[0]; ((u32 *)o)[23] = v[1]; return 0; }
F(GetProcessorSystemCycleTime) { u32 *n = P(u32, 2); long k = sysconf(_SC_NPROCESSORS_ONLN); if (*n < k * 8) { *n = (u32)k * 8; return fail(c, 122); } for (long i = 0; i < k; i++) P(u64, 1)[i] = (u64)now100(CLOCK_PROCESS_CPUTIME_ID) * 200; *n = (u32)k * 8; return 1; }
F(QueryIdleProcessorCycleTimeEx) { return K32("QueryIdleProcessorCycleTime", arg(c, 1), arg(c, 2)); }
F(QueryProcessAffinityUpdateMode) { if (P(u32, 1)) *P(u32, 1) = 0; return 1; } YES(SetProcessAffinityUpdateMode)
F(QueryThreadProfiling) { *P(u8, 1) = 0; return 0; }
F(GetMemoryErrorHandlingCapabilities) { *P(u32, 0) = 0; return 1; }
F(RegisterBadMemoryNotification) { return fail(c, 50); } F(UnregisterBadMemoryNotification) { return fail(c, 6); }
F(AddSecureMemoryCacheCallback) { return arg(c, 0) != 0; } F(RemoveSecureMemoryCacheCallback) { return arg(c, 0) != 0; }
F(GetFileBandwidthReservation) { return fail(c, 50); } F(SetFileBandwidthReservation) { return fail(c, 50); }
F(InterlockedPushListSList) { u64 last = arg(c, 2), old = 0; u32 n = U32(3); for (u64 e = arg(c, 1); n--; ) { u64 next = *(u64 *)e; old = K32("InterlockedPushEntrySList", arg(c, 0), e); if (e == last) break; e = next; } return old; }
F(LoadStringBaseExW) { return CALL("user32", "LoadStringW", arg(c, 0), U32(1), arg(c, 2), U32(3)); } F(LoadStringBaseW) { return f_LoadStringBaseExW(c); }
F(OpenWaitableTimerA) { u16 w[260]; a2w(P(char, 2), -1, w, 260); return K32("OpenWaitableTimerW", U32(0), U32(1), (u64)w); }
SAME(BuildCommDCBAndTimeoutsA, "kernel32", BuildCommDCBA, 2) SAME(BuildCommDCBAndTimeoutsW, "kernel32", BuildCommDCBW, 2)
F(WriteProfileSectionA) { return K32("WritePrivateProfileSectionA", arg(c, 0), arg(c, 1), (u64)"C:\\Windows\\win.ini"); }
F(WriteProfileSectionW) { u16 f[32]; a2w("C:\\Windows\\win.ini", -1, f, 32); return K32("WritePrivateProfileSectionW", arg(c, 0), arg(c, 1), (u64)f); }
F(HeapSummary) { u64 *o = P(u64, 2); u32 *b = (u32 *)o; if (*b != 40) return fail(c, 87); u8 e[40] = { 0 }; u64 n = 0; const u32 was = get_err(c); while (n < 1000000 && K32("HeapWalk", arg(c, 0), (u64)e)) n += *(u32 *)(e + 8); o[1] = o[2] = n; o[3] = 1ull << 40; o[4] = n; set_err(c, was); return 1; }
F(GetEnabledExtendedFeatures) { return arg(c, 0) & 7; }
F(GetThreadSelectedCpuSets) { *P(u32, 3) = 0; return 1; }
F(GetBinaryType) { return pass(c, "kernel32", "GetBinaryTypeW", 2); }
F(GetComPlusPackageInstallStatus) { return 0; } F(IsTimeZoneRedirectionEnabled) { return 0; } F(IsNativeVhdBoot) { *P(u32, 0) = 0; return 1; }
F(OOBEComplete) { *P(u32, 0) = 1; return 1; } F(CeipIsOptedIn) { return 0; } F(CheckElevationEnabled) { *P(u32, 0) = 0; return 0; }
F(CheckTokenCapability) { *P(u32, 2) = 0; return 1; }
F(PackageFamilyNameFromFullName) { // Tên_Phiênbản_Kiến trúc_Tài nguyên_Mã nhà phát hành -> Tên_Mã
    char s[256]; w2a(P(u16, 0), -1, s, sizeof s); char *u = strchr(s, '_'), *v = strrchr(s, '_'); u32 *n = P(u32, 1); if (!u || u == v) return 87;
    memmove(u + 1, v + 1, strlen(v)); u32 k = (u32)strlen(s) + 1, cap = *n; *n = k; if (cap < k) return 122; a2w(s, -1, P(u16, 2), cap); return 0; }
F(IsCalendarLeapYear) { u32 y = U32(1); return !(y % 4) && (y % 100 || !(y % 400)); } F(IsCalendarLeapDay) { return f_IsCalendarLeapYear(c) && U32(2) == 2 && U32(3) == 29; } F(IsCalendarLeapMonth) { return 0; }
F(GetCalendarMonthsInYear) { *P(u32, 3) = 12; return 1; } F(GetCalendarDaysInMonth) { static const u8 d[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 }; u32 m = U32(2); if (m - 1 > 11) return fail(c, 87); *P(u32, 4) = d[m - 1] + (m == 2 && f_IsCalendarLeapYear(c)); return 1; }
F(ValidateLocale) { return K32("IsValidLocale", U32(0), 2); }

// ======== ntdll: bảo mật, đi qua bản advapi32 ========
NTS(RtlCopySid, "advapi32", CopySid, 3) NTS(RtlCreateAcl, "advapi32", InitializeAcl, 3) NTS(RtlAddAccessAllowedAce, "advapi32", AddAccessAllowedAce, 4) NTS(RtlAddAccessAllowedAceEx, "advapi32", AddAccessAllowedAceEx, 5)
NTS(RtlAddAccessDeniedAce, "advapi32", AddAccessDeniedAce, 4) NTS(RtlAddAccessDeniedAceEx, "advapi32", AddAccessDeniedAceEx, 5) NTS(RtlAddAce, "advapi32", AddAce, 5) NTS(RtlDeleteAce, "advapi32", DeleteAce, 2) NTS(RtlGetAce, "advapi32", GetAce, 3)
NTS(RtlAddAuditAccessAce, "advapi32", AddAuditAccessAce, 6) NTS(RtlAddMandatoryAce, "advapi32", AddMandatoryAce, 5) NTS(RtlCreateSecurityDescriptor, "advapi32", InitializeSecurityDescriptor, 2) NTS(RtlSetDaclSecurityDescriptor, "advapi32", SetSecurityDescriptorDacl, 4)
NTS(RtlGetDaclSecurityDescriptor, "advapi32", GetSecurityDescriptorDacl, 4) NTS(RtlSetSaclSecurityDescriptor, "advapi32", SetSecurityDescriptorSacl, 4) NTS(RtlGetSaclSecurityDescriptor, "advapi32", GetSecurityDescriptorSacl, 4)
NTS(RtlSetOwnerSecurityDescriptor, "advapi32", SetSecurityDescriptorOwner, 3) NTS(RtlGetOwnerSecurityDescriptor, "advapi32", GetSecurityDescriptorOwner, 3) NTS(RtlSetGroupSecurityDescriptor, "advapi32", SetSecurityDescriptorGroup, 3)
NTS(RtlGetGroupSecurityDescriptor, "advapi32", GetSecurityDescriptorGroup, 3) NTS(RtlAbsoluteToSelfRelativeSD, "advapi32", MakeSelfRelativeSD, 3) NTS(RtlSelfRelativeToAbsoluteSD, "advapi32", MakeAbsoluteSD, 11)
NTS(RtlQueryInformationAcl, "advapi32", GetAclInformation, 4) NTS(RtlSetInformationAcl, "advapi32", SetAclInformation, 4) NTS(RtlInitializeSid, "advapi32", InitializeSid, 3) NTS(RtlGetControlSecurityDescriptor, "advapi32", GetSecurityDescriptorControl, 3)
NTS(RtlSetControlSecurityDescriptor, "advapi32", SetSecurityDescriptorControl, 3) NTS(NtAccessCheck, "advapi32", AccessCheck, 8) NTS(NtPrivilegeCheck, "advapi32", PrivilegeCheck, 3)
NTS(RtlCheckTokenMembership, "advapi32", CheckTokenMembership, 3) SAME(RtlEqualPrefixSid, "advapi32", EqualPrefixSid, 2) SAME(RtlIdentifierAuthoritySid, "advapi32", GetSidIdentifierAuthority, 1)
#define f_RtlMakeSelfRelativeSD f_RtlAbsoluteToSelfRelativeSD
F(RtlFirstFreeAce) { *P(u64, 1) = 0; return CALL("advapi32", "FindFirstFreeAce", arg(c, 0), arg(c, 1)) & 1; }
F(RtlCheckTokenMembershipEx) { set_err(c, 0); return nts(c, CALL("advapi32", "CheckTokenMembership", arg(c, 0), arg(c, 1), arg(c, 3))); }
F(NtDuplicateToken) { set_err(c, 0); return nts(c, CALL("advapi32", "DuplicateTokenEx", arg(c, 0), U32(1), 0, 2, U32(4), arg(c, 5))); }
F(RtlAreAllAccessesGranted) { return (U32(0) & U32(1)) == U32(1); } F(RtlAreAnyAccessesGranted) { return (U32(0) & U32(1)) != 0; }
F(RtlCopyLuid) { *P(u64, 0) = *P(u64, 1); return 0; } F(RtlEqualLuid) { return *P(u64, 0) == *P(u64, 1); }
F(RtlCopyLuidAndAttributesArray) { memcpy(P(void, 2), P(void, 1), U32(0) * 12ull); return 0; }
F(RtlCopySecurityDescriptor) { u32 n = (u32)CALL("advapi32", "GetSecurityDescriptorLength", arg(c, 0)); void *p = proc_alloc(n, false); if (!p) return S_NOMEM; memcpy(p, P(void, 0), n); *P(u64, 1) = (u64)p; return 0; }
F(RtlFindAceByType) { u8 *acl = P(u8, 0), *a = acl + 8; if (P(u32, 2)) *P(u32, 2) = ~0u; if (!acl) return 0; for (u32 i = 0; i < *(u16 *)(acl + 4); i++, a += *(u16 *)(a + 2)) if (a[0] == (u8)U32(1)) { if (P(u32, 2)) *P(u32, 2) = i; return (u64)a; } return 0; }
F(RtlGetSecurityDescriptorRMControl) { u8 *s = P(u8, 0); if (!(*(u16 *)(s + 2) & 0x4000)) { *P(u8, 1) = 0; return S_NONAME; } *P(u8, 1) = s[1]; return 0; }
F(RtlSetSecurityDescriptorRMControl) { u8 *s = P(u8, 0); if (P(u8, 1)) { s[1] = *P(u8, 1); *(u16 *)(s + 2) |= 0x4000; } else { s[1] = 0; *(u16 *)(s + 2) &= (u16)~0x4000; } return 0; }
F(SetSecurityDescriptorRMControl) { f_RtlSetSecurityDescriptorRMControl(c); return 0; } F(GetSecurityDescriptorRMControl) { return f_RtlGetSecurityDescriptorRMControl(c) ? 1168 : 0; }
F(RtlLengthSidAsUnicodeString) { u64 s = 0; if (!CALL("advapi32", "ConvertSidToStringSidW", arg(c, 0), (u64)&s)) return S_PARAM; *P(u32, 1) = (u32)wlen((u16 *)s) * 2; proc_free((void *)s); return 0; }
F(RtlIsCapabilitySid) { u8 *s = P(u8, 0); return s && s[1] && s[7] == 15 && *(u32 *)(s + 8) == 3; } F(RtlIsPackageSid) { u8 *s = P(u8, 0); return s && s[1] && s[7] == 15 && *(u32 *)(s + 8) == 2; }
static u32 sid_level(u64 s) { return s ? *(u32 *)(s + 8 + 4 * (((u8 *)s)[1] - 1)) : 0; }
F(RtlSidDominates) { *P(u8, 2) = sid_level(arg(c, 0)) >= sid_level(arg(c, 1)); return 0; } F(RtlSidEqualLevel) { *P(u8, 2) = sid_level(arg(c, 0)) == sid_level(arg(c, 1)); return 0; } F(RtlSidIsHigherLevel) { *P(u8, 2) = sid_level(arg(c, 0)) > sid_level(arg(c, 1)); return 0; }

// ======== ntdll: bản đồ bit 64 bit { cỡ, con trỏ } ========
typedef struct { u64 n; u64 *b; } Bits;
#define BM(i) ((Bits *)arg(c, i))
static inline bool bget(const Bits *m, u64 i) { return m->b[i >> 6] >> (i & 63) & 1; }
static inline void bput(Bits *m, u64 i, bool v) { if (v) m->b[i >> 6] |= 1ull << (i & 63); else m->b[i >> 6] &= ~(1ull << (i & 63)); }
static u64 bfind(Bits *m, u64 want, u64 hint, bool set) { // dãy bit liền nhau đầu tiên từ hint, rồi quay lại từ đầu
    if (!want) return hint & ~63ull; 
    if (hint >= m->n) hint = 0;
    for (int pass_ = 0; pass_ < 2; pass_++) { u64 run = 0, end = m->n; for (u64 i = pass_ ? 0 : hint; i < end; i++) { run = bget(m, i) == set ? run + 1 : 0; if (run == want) return i + 1 - want; } if (!hint) break; }
    return ~0ull;
}
static u64 bcount(const Bits *m, u64 at, u64 n) { u64 k = 0; for (u64 i = at; i < at + n && i < m->n; ) { if (!(i & 63) && i + 64 <= at + n && i + 64 <= m->n) { k += (u64)__builtin_popcountll(m->b[i >> 6]); i += 64; } else k += bget(m, i++); } return k; }
F(RtlInitializeBitMapEx) { *BM(0) = (Bits){ arg(c, 2), P(u64, 1) }; return 0; }
F(RtlClearAllBitsEx) { memset(BM(0)->b, 0, (BM(0)->n + 63) / 64 * 8); return 0; } F(RtlSetAllBitsEx) { memset(BM(0)->b, 255, (BM(0)->n + 63) / 64 * 8); return 0; }
F(RtlSetBitEx) { bput(BM(0), arg(c, 1), true); return 0; } F(RtlClearBitEx) { bput(BM(0), arg(c, 1), false); return 0; } F(RtlTestBitEx) { return arg(c, 1) < BM(0)->n && bget(BM(0), arg(c, 1)); }
F(RtlSetBitsEx) { for (u64 i = 0; i < arg(c, 2); i++) bput(BM(0), arg(c, 1) + i, true); return 0; } F(RtlClearBitsEx) { for (u64 i = 0; i < arg(c, 2); i++) bput(BM(0), arg(c, 1) + i, false); return 0; }
F(RtlAreBitsClearEx) { u64 a = arg(c, 1), n = arg(c, 2); return n && a + n <= BM(0)->n && !bcount(BM(0), a, n); }
F(RtlFindClearBitsEx) { return bfind(BM(0), arg(c, 1), arg(c, 2), false); } F(RtlFindSetBitsEx) { return bfind(BM(0), arg(c, 1), arg(c, 2), true); }
F(RtlFindClearBitsAndSetEx) { u64 r = bfind(BM(0), arg(c, 1), arg(c, 2), false); if (r != ~0ull) for (u64 i = 0; i < arg(c, 1); i++) bput(BM(0), r + i, true); return r; }
F(RtlFindSetBitsAndClearEx) { u64 r = bfind(BM(0), arg(c, 1), arg(c, 2), true); if (r != ~0ull) for (u64 i = 0; i < arg(c, 1); i++) bput(BM(0), r + i, false); return r; }
F(RtlNumberOfSetBitsEx) { return bcount(BM(0), 0, BM(0)->n); } F(RtlNumberOfClearBitsEx) { return BM(0)->n - bcount(BM(0), 0, BM(0)->n); } F(RtlNumberOfSetBitsUlongPtr) { return (u64)__builtin_popcountll(arg(c, 0)); }
static Bits bm32(u64 p) { return (Bits){ *(u32 *)p, *(u64 **)(p + 8) }; } // RTL_BITMAP: cỡ 32 bit, vùng thẳng hàng 4 byte
static bool b32(u64 p, u32 i) { return (*(u32 **)(p + 8))[i >> 5] >> (i & 31) & 1; }
F(RtlNumberOfSetBitsInRange) { u32 k = 0, a = U32(1), n = U32(2); for (u32 i = 0; i < n && a + i < bm32(arg(c, 0)).n; i++) k += b32(arg(c, 0), a + i); return k; } F(RtlNumberOfClearBitsInRange) { return U32(2) - (u32)f_RtlNumberOfSetBitsInRange(c); }
F(RtlCopyBitMap) { u64 s = arg(c, 0), d = arg(c, 1); u32 at = U32(2), n = *(u32 *)s, m = *(u32 *)d; u32 *o = *(u32 **)(d + 8); for (u32 i = 0; i < n && at + i < m; i++) { u32 k = at + i; if (b32(s, i)) o[k >> 5] |= 1u << (k & 31); else o[k >> 5] &= ~(1u << (k & 31)); } return 0; }
F(RtlExtractBitMap) { u64 s = arg(c, 0), d = arg(c, 1); u32 at = U32(2), n = U32(3); u32 *o = *(u32 **)(d + 8); for (u32 i = 0; i < n && at + i < *(u32 *)s; i++) { if (b32(s, at + i)) o[i >> 5] |= 1u << (i & 31); else o[i >> 5] &= ~(1u << (i & 31)); } return 0; }
static u32 runs(u64 m, u32 from, u32 *at) { u32 n = *(u32 *)m, i = from, k = 0; while (i < n && b32(m, i)) i++; *at = i; while (i < n && !b32(m, i)) i++, k++; return k; }
F(RtlFindNextForwardRunClear) { u32 at, k = runs(arg(c, 0), U32(1), &at); *P(u32, 2) = at; return k; }
F(RtlFindLongestRunClear) { u32 best = 0, where = 0, at = 0, k; for (u32 i = 0; (k = runs(arg(c, 0), i, &at)); i = at + k) if (k > best) { best = k; where = at; } if (P(u32, 1)) *P(u32, 1) = where; return best; }
F(RtlFindClearRuns) { u32 *o = P(u32, 1), max = U32(2), n = 0, at, k; for (u32 i = 0; (k = runs(arg(c, 0), i, &at)); i = at + k) { if (n < max) { o[2 * n] = at; o[2 * n++ + 1] = k; } else { if (!(U32(3) & 0xff)) break; u32 s = 0; for (u32 j = 1; j < max; j++) if (o[2 * j + 1] < o[2 * s + 1]) s = j; if (max && k > o[2 * s + 1]) { o[2 * s] = at; o[2 * s + 1] = k; } } } return n; }
F(RtlFindLastBackwardRunClear) { u64 m = arg(c, 0); u32 i = U32(1); if (i >= *(u32 *)m) i = *(u32 *)m - 1; while ((i32)i >= 0 && b32(m, i)) i--; u32 e = i; while ((i32)i >= 0 && !b32(m, i)) i--; *P(u32, 2) = i + 1; return e - i; }
F(RtlInterlockedSetBitRun) { u32 *o = *(u32 **)(arg(c, 0) + 8); for (u32 i = 0; i < U32(2); i++) __atomic_fetch_or(&o[(U32(1) + i) >> 5], 1u << ((U32(1) + i) & 31), __ATOMIC_SEQ_CST); return 0; }
F(RtlInterlockedClearBitRun) { u32 *o = *(u32 **)(arg(c, 0) + 8); for (u32 i = 0; i < U32(2); i++) __atomic_fetch_and(&o[(U32(1) + i) >> 5], ~(1u << ((U32(1) + i) & 31)), __ATOMIC_SEQ_CST); return 0; }

// ======== ntdll: chữ ========
static int cmp8(const UStr *a, const UStr *b, bool ci) { const u8 *x = (u8 *)a->buf, *y = (u8 *)b->buf; u32 n = a->len < b->len ? a->len : b->len; for (u32 i = 0; i < n; i++) { int p = x[i], q = y[i]; if (ci) p = p >= 'a' && p <= 'z' ? p - 32 : p, q = q >= 'a' && q <= 'z' ? q - 32 : q; if (p != q) return p - q; } return a->len - b->len; }
F(RtlCompareString) { return (u64)(i64)cmp8(US(0), US(1), U32(2) & 0xff); }
F(RtlPrefixString) { UStr b = *US(1); if (b.len < US(0)->len) return 0; b.len = US(0)->len; return !cmp8(US(0), &b, U32(2) & 0xff); }
F(RtlUpperChar) { u8 a = (u8)U32(0); return a >= 'a' && a <= 'z' ? a - 32u : a; }
F(RtlUpperString) { UStr *d = US(0), *s = US(1); u32 n = s->len < d->max ? s->len : d->max; for (u32 i = 0; i < n; i++) { u8 a = ((u8 *)s->buf)[i]; ((u8 *)d->buf)[i] = a >= 'a' && a <= 'z' ? a - 32 : a; } d->len = (u16)n; return 0; }
static u32 append8(UStr *d, const void *s, u32 n) { if (d->len + n > d->max) return S_SMALL; memcpy((u8 *)d->buf + d->len, s, n); d->len = (u16)(d->len + n); if (d->len < d->max) ((u8 *)d->buf)[d->len] = 0; return 0; }
F(RtlAppendAsciizToString) { return P(char, 1) ? append8(US(0), P(char, 1), (u32)strlen(P(char, 1))) : 0; } F(RtlAppendStringToString) { return append8(US(0), (void *)US(1)->buf, US(1)->len); }
F(RtlCompareUnicodeStrings) { u16 *a = P(u16, 0), *b = P(u16, 2); u64 n = arg(c, 1), m = arg(c, 3); for (u64 i = 0; i < n && i < m; i++) { int p = a[i], q = b[i]; if (U32(4) & 0xff) p = upper16((u16)p), q = upper16((u16)q); if (p != q) return (u64)(i64)(p - q); } return n - m; }
F(RtlUpcaseUnicodeToMultiByteN) { u32 n = U32(4) / 2; u16 *t = malloc(n * 2ull + 2); for (u32 i = 0; i < n; i++) t[i] = upper16(P(u16, 3)[i]); size_t k = w2a(t, n, NULL, 0); char *s = malloc(k + 1); w2a(t, n, s, k + 1); u32 w = k < U32(1) ? (u32)k : U32(1); memcpy(P(void, 0), s, w); if (P(u32, 2)) *P(u32, 2) = w; free(t); free(s); return k > U32(1) ? S_OVERFLOW : 0; }
#define f_RtlUpcaseUnicodeToOemN f_RtlUpcaseUnicodeToMultiByteN
static u64 to_ansi(Cpu *c, bool up, bool nul) { UStr *d = US(0), *s = US(1); u32 n = s->len / 2u; u16 *t = malloc(n * 2ull + 2); for (u32 i = 0; i < n; i++) t[i] = up ? upper16(UW(s)[i]) : UW(s)[i]; size_t k = w2a(t, n, NULL, 0); u64 r = 0;
    if (U32(2) & 0xff) { d->buf = (u64)proc_alloc(k + 1, false); d->max = (u16)(k + nul); } if (!d->buf) r = S_NOMEM; else if (d->max < k + nul) r = S_OVERFLOW; else { char *b = malloc(k + 1); w2a(t, n, b, k + 1); memcpy((void *)d->buf, b, k + nul); free(b); d->len = (u16)k; } free(t); return r; }
F(RtlUpcaseUnicodeStringToAnsiString) { return to_ansi(c, true, true); } F(RtlUpcaseUnicodeStringToCountedOemString) { return to_ansi(c, true, false); } F(RtlUnicodeStringToCountedOemString) { return to_ansi(c, false, false); }
#define f_RtlUpcaseUnicodeStringToOemString f_RtlUpcaseUnicodeStringToAnsiString
F(RtlxUnicodeStringToOemSize) { return w2a(UW(US(0)), US(0)->len / 2, NULL, 0) + 1; } F(RtlxOemStringToUnicodeSize) { return (a2w((char *)US(0)->buf, US(0)->len, NULL, 0) + 1) * 2; }
#define f_RtlUnicodeStringToOemSize f_RtlxUnicodeStringToOemSize
#define f_RtlOemStringToUnicodeSize f_RtlxOemStringToUnicodeSize
F(RtlValidateUnicodeString) { UStr *u = US(1); if (U32(0) || !u || u->len & 1 || u->max & 1 || u->len > u->max || (u->max && !u->buf)) return S_PARAM; return 0; }
F(RtlEraseUnicodeString) { UStr *u = US(0); if (u->buf && u->max) memset((void *)u->buf, 0, u->max); u->len = 0; return 0; }
F(RtlFindUnicodeSubstring) { UStr *a = US(0), *b = US(1); bool ci = U32(2) & 0xff; for (u32 i = 0; i + b->len <= a->len; i += 2) { u32 k = 0; for (; k < b->len / 2u; k++) { u16 p = UW(a)[i / 2 + k], q = UW(b)[k]; if (ci ? upper16(p) != upper16(q) : p != q) break; } if (k == b->len / 2u) return (u64)(UW(a) + i / 2); } return 0; }
F(RtlAnsiCharToUnicodeChar) { u8 **p = P(u8 *, 0); return *(*p)++; }
F(RtlDoesNameContainWildCards) { UStr *u = US(0); for (u32 i = 0; i < u->len / 2u; i++) if (UW(u)[i] < 128 && strchr("*?<>\"", UW(u)[i]) && UW(u)[i]) return 1; return 0; }
static bool expr(const u16 *p, u32 pn, const u16 *s, u32 sn, bool ci) { for (;;) { if (!pn) return !sn; u16 a = *p; if (a == '*' || a == '<') { do p++, pn--; while (pn && (*p == '*' || *p == '<')); if (!pn) return true; for (u32 i = 0; i <= sn; i++) if (expr(p, pn, s + i, sn - i, ci)) return true; return false; }
        if (a == '"' && (!sn || *s == '.')) { p++; pn--; if (sn) s++, sn--; continue; } if (a == '>' && (!sn || *s == '.')) { p++; pn--; continue; } if (!sn) return false; if (a != '?' && a != '>' && a != *s && (!ci || upper16(a) != upper16(*s))) return false; p++; pn--; s++; sn--; } }
F(RtlIsNameInExpression) { return expr(UW(US(0)), US(0)->len / 2, UW(US(1)), US(1)->len / 2, U32(2) & 0xff); }
#define f_RtlIsNameInUnUpcasedExpression f_RtlIsNameInExpression
SAME(RtlIsTextUnicode, "advapi32", IsTextUnicode, 3)
F(RtlEqualComputerName) { UStr *a = US(0), *b = US(1); if (a->len != b->len) return 0; for (u32 i = 0; i < a->len / 2u; i++) if (upper16(UW(a)[i]) != upper16(UW(b)[i])) return 0; return 1; }
#define f_RtlEqualDomainName f_RtlEqualComputerName
F(RtlLcidToLocaleName) { u16 t[90]; UStr *u = US(1); u32 k = (u32)K32("LCIDToLocaleName", U32(0), (u64)t, 90, 0); if (!k) return S_PARAM; if (U32(3) & 0xff) { u->buf = (u64)proc_alloc(k * 2, false); u->max = (u16)(k * 2); } if (u->max < k * 2) return S_SMALL; memcpy(UW(u), t, k * 2); u->len = (u16)(k * 2 - 2); return 0; }
F(RtlLocaleNameToLcid) { u32 v = (u32)K32("LocaleNameToLCID", arg(c, 0), 0); if (!v) return S_PARAM; *P(u32, 2) = v; return 0; }
F(RtlCultureNameToLCID) { u16 t[90]; UStr *u = US(0); u32 n = u->len / 2u; if (n > 88) return 0; memcpy(t, UW(u), n * 2); t[n] = 0; return (*P(u32, 1) = (u32)K32("LocaleNameToLCID", (u64)t, 0)) != 0; }
F(RtlLCIDToCultureName) { u16 t[90]; UStr *u = US(1); u32 k = (u32)K32("LCIDToLocaleName", U32(0), (u64)t, 90, 0); if (!k || u->max < k * 2) return 0; memcpy(UW(u), t, k * 2); u->len = (u16)(k * 2 - 2); return 1; }
F(RtlConvertLCIDToString) { char f[16], t[32]; snprintf(f, sizeof f, "%%0%dx", (int)(U32(2) & 15)); snprintf(t, sizeof t, U32(1) == 10 ? "%u" : f, U32(0)); if (a2w(t, -1, NULL, 0) + 1 > U32(4)) return S_SMALL; a2w(t, -1, P(u16, 3), U32(4)); return 0; }
SAME(RtlIsValidLocaleName, "kernel32", IsValidLocaleName, 1)
F(RtlNormalizeString) { i32 k = (i32)K32("NormalizeString", U32(0), arg(c, 1), U32(2), arg(c, 3), *P(u32, 4)); if (k <= 0) return get_err(c) == 122 ? S_SMALL : 0xC0000161u; *P(u32, 4) = (u32)k; return 0; }
F(RtlIsNormalizedString) { *P(u8, 3) = K32("IsNormalizedString", U32(0), arg(c, 1), U32(2)) != 0; return 0; }
static u64 idn(Cpu *c, const char *f) { i32 k = (i32)K32(f, U32(0), arg(c, 1), U32(2), arg(c, 3), *P(u32, 4)); if (k <= 0) return get_err(c) == 122 ? S_SMALL : 0xC0000716u; *P(u32, 4) = (u32)k; return 0; }
F(RtlIdnToAscii) { return idn(c, "IdnToAscii"); } F(RtlIdnToUnicode) { return idn(c, "IdnToUnicode"); }

// ======== ntdll: ngữ cảnh kích hoạt, nguyên tử, môi trường, registry, giờ ========
F(RtlReleaseActivationContext) { K32("ReleaseActCtx", arg(c, 0)); return 0; } F(RtlAddRefActivationContext) { K32("AddRefActCtx", arg(c, 0)); return 0; }
F(RtlActivateActivationContext) { set_err(c, 0); return nts(c, K32("ActivateActCtx", arg(c, 1), arg(c, 2))); } F(RtlDeactivateActivationContext) { K32("DeactivateActCtx", U32(0), arg(c, 1)); return 0; } NTS(RtlGetActiveActivationContext, "kernel32", GetCurrentActCtx, 1)
F(RtlFindActivationContextSectionString) { return 0xC0150008u; } F(RtlFindActivationContextSectionGuid) { return 0xC0150008u; } F(RtlZombifyActivationContext) { return 0; } F(RtlIsActivationContextActive) { return act_is_active(arg(c, 0)); }
F(RtlFreeThreadActivationContextStack) { return 0; }
F(NtAddAtom) { u16 t[256]; u32 n = U32(1) / 2; if (n > 255 || !n) return S_PARAM; memcpy(t, P(void, 0), n * 2); t[n] = 0; u32 a = (u16)K32("GlobalAddAtomW", (u64)t); if (!a) return S_PARAM; if (P(u16, 2)) *P(u16, 2) = (u16)a; return 0; }
F(NtFindAtom) { u16 t[256]; u32 n = U32(1) / 2; if (n > 255 || !n) return S_PARAM; memcpy(t, P(void, 0), n * 2); t[n] = 0; u32 a = (u16)K32("GlobalFindAtomW", (u64)t); if (!a) return S_NONAME; if (P(u16, 2)) *P(u16, 2) = (u16)a; return 0; }
F(NtDeleteAtom) { K32("GlobalDeleteAtom", U32(0) & 0xffff); return 0; } F(NtAddAtomEx) { return f_NtAddAtom(c); }
F(NtQueryInformationAtom) { u16 t[256]; u8 *o = P(u8, 2); u32 k = (u32)K32("GlobalGetAtomNameW", U32(0) & 0xffff, (u64)t, 256); if (!k) return S_HANDLE; if (P(u32, 4)) *P(u32, 4) = 8 + k * 2; if (U32(3) < 8 + k * 2) return 0xC0000004u; ((u16 *)o)[0] = 1; ((u16 *)o)[1] = 0; ((u16 *)o)[2] = (u16)(k * 2); memcpy(o + 6, t, k * 2 + (U32(3) >= 8 + k * 2 ? 2 : 0)); return 0; }
F(RtlExpandEnvironmentStrings) { u32 n = (u32)arg(c, 2); u16 *s = malloc(n * 2ull + 2); memcpy(s, P(void, 1), n * 2ull); s[n] = 0; u32 k = (u32)K32("ExpandEnvironmentStringsW", (u64)s, arg(c, 3), (u32)arg(c, 4)); free(s); if (P(u64, 5)) *P(u64, 5) = k; return k > arg(c, 4) ? S_SMALL : 0; }
F(RtlExpandEnvironmentStrings_U) { UStr *s = US(1), *d = US(2); u32 n = s->len / 2u; u16 *t = malloc(n * 2ull + 2); memcpy(t, UW(s), n * 2ull); t[n] = 0; u32 k = (u32)K32("ExpandEnvironmentStringsW", (u64)t, d->buf, d->max / 2u); free(t); if (P(u32, 3)) *P(u32, 3) = k * 2; if (k * 2 > d->max) return S_SMALL; d->len = (u16)(k * 2 - 2); return 0; }
F(RtlSetEnvironmentVar) { u32 n = (u32)arg(c, 2), m = (u32)arg(c, 4); u16 *a = malloc(n * 2ull + 2), *b = malloc(m * 2ull + 2); memcpy(a, P(void, 1), n * 2ull); a[n] = 0; if (P(void, 3)) memcpy(b, P(void, 3), m * 2ull); b[m] = 0; u64 r = K32("SetEnvironmentVariableW", (u64)a, P(void, 3) ? (u64)b : 0); free(a); free(b); return nts(c, r); }
static u64 env_size(const u16 *e) { const u16 *p = e; while (*p) p += wlen(p) + 1; return (u64)(p - e + 1) * 2; }
F(RtlCreateEnvironment) { u64 e = U32(0) & 0xff ? K32("GetEnvironmentStringsW", 0) : 0, n = e ? env_size((u16 *)e) : 4; void *p = proc_alloc(n, true); if (!p) return S_NOMEM; if (e) { memcpy(p, (void *)e, n); K32("FreeEnvironmentStringsW", e); } *P(u64, 1) = (u64)p; return 0; }
F(RtlDestroyEnvironment) { proc_free(P(void, 0)); return 0; } NTS(RtlSetEnvironmentStrings, "kernel32", SetEnvironmentStringsW, 1)
static u64 reg_open(Cpu *c, u32 rel, u64 path, bool make) { // RelativeTo: 0 tuyệt đối, 1 Services, 2 Control, 3 Windows NT, 4 DeviceMap, 5 người dùng; 0x40000000: path là handle sẵn có
    static const char *const base[] = { "", "SYSTEM\\CurrentControlSet\\Services\\", "SYSTEM\\CurrentControlSet\\Control\\", "SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\", "HARDWARE\\DEVICEMAP\\", "" };
    if (rel & 0x40000000) return path;
    char p[1024], s[1200]; u16 w[1200]; u64 h = 0; rel &= 0xff; if (rel > 5) return 0;
    w2a((u16 *)path, -1, p, sizeof p); const char *q = p; u64 root = rel == 5 ? 0xffffffff80000001ull : 0xffffffff80000002ull;
    if (!rel) { if (!strncasecmp(p, "\\Registry\\Machine\\", 18)) q += 18; else if (!strncasecmp(p, "\\Registry\\User\\", 15)) { root = 0xffffffff80000003ull; q += 15; } else return 0; }
    snprintf(s, sizeof s, "%s%s", base[rel], q); a2w(s, -1, w, 1200);
    u32 e = make ? (u32)CALL("advapi32", "RegCreateKeyExW", root, (u64)w, 0, 0, 0, 0xF003F, 0, (u64)&h, 0) : (u32)CALL("advapi32", "RegOpenKeyExW", root, (u64)w, 0, 0xF003F, (u64)&h); return e ? 0 : h; }
static void reg_shut(Cpu *c, u32 rel, u64 h) { if (!(rel & 0x40000000) && h) CALL("advapi32", "RegCloseKey", h); }
F(RtlCreateRegistryKey) { u64 h = reg_open(c, U32(0), arg(c, 1), true); reg_shut(c, U32(0), h); return h ? 0 : S_NONAME; }
F(RtlWriteRegistryValue) { u64 h = reg_open(c, U32(0), arg(c, 1), true); if (!h) return S_NONAME; u32 e = (u32)CALL("advapi32", "RegSetValueExW", h, arg(c, 2), 0, U32(3), arg(c, 4), U32(5)); reg_shut(c, U32(0), h); return e ? status_of(e) : 0; }
F(RtlDeleteRegistryValue) { u64 h = reg_open(c, U32(0), arg(c, 1), false); if (!h) return S_NONAME; u32 e = (u32)CALL("advapi32", "RegDeleteValueW", h, arg(c, 2)); reg_shut(c, U32(0), h); return e ? status_of(e) : 0; }
F(RtlTimeToElapsedTimeFields) { i64 t = *P(i64, 0) / 10000; u16 *o = P(u16, 1); memset(o, 0, 16); o[2] = (u16)(t / 86400000); o[3] = (u16)(t / 3600000 % 24); o[4] = (u16)(t / 60000 % 60); o[5] = (u16)(t / 1000 % 60); o[6] = (u16)(t % 1000); return 0; }
F(RtlQueryTimeZoneInformation) { K32("GetTimeZoneInformation", arg(c, 0)); return 0; } F(RtlQueryDynamicTimeZoneInformation) { K32("GetDynamicTimeZoneInformation", arg(c, 0)); return 0; }
F(RtlSetTimeZoneInformation) { return 0xC0000061u; } F(RtlSetDynamicTimeZoneInformation) { return 0xC0000061u; }
F(RtlGetInterruptTimePrecise) { u64 t = (u64)now100(CLOCK_BOOTTIME); if (P(u64, 0)) *P(u64, 0) = (u64)now100(CLOCK_MONOTONIC); return t; }
F(RtlGetSystemTimeAndBias) { *P(u64, 0) = filetime(); if (P(u64, 1)) *P(u64, 1) = 0; if (P(u64, 2)) *P(u64, 2) = 0; return 0; }

// ======== ntdll: heap, vùng nhớ, việc lặt vặt ========
NTS(RtlWalkHeap, "kernel32", HeapWalk, 2) NTS(RtlQueryHeapInformation, "kernel32", HeapQueryInformation, 5)
F(RtlEnumProcessHeaps) { return (u32)guest_call(c, arg(c, 0), 2, (u64[]){ K32("GetProcessHeap", 0), arg(c, 1) }); } F(RtlFlushHeaps) { return 0; } F(RtlValidateProcessHeaps) { return 1; } F(RtlZeroHeap) { return 0; } F(RtlProtectHeap) { return 0; }
F(RtlMultipleAllocateHeap) { u32 n = U32(3), i = 0; for (; i < n; i++) if (!(P(u64, 4)[i] = K32("HeapAlloc", arg(c, 0), U32(1), arg(c, 2)))) break; return i; }
F(RtlMultipleFreeHeap) { u32 n = U32(2), i = 0; for (; i < n; i++) if (!K32("HeapFree", arg(c, 0), U32(1), P(u64, 3)[i])) break; return i; }
F(RtlGetUserInfoHeap) { if (P(u64, 3)) *P(u64, 3) = 0; if (P(u32, 4)) *P(u32, 4) = 0; return 1; }
typedef struct Zone { pthread_mutex_t mu; struct Part { struct Part *next; u64 used, size; u8 data[]; } *parts; u64 step; } Zone; // vùng nhớ chỉ cấp, trả một lần
static struct Part *zone_part(u64 n) { struct Part *p = malloc(sizeof *p + n + 16); if (p) *p = (struct Part){ .size = n }; return p; }
F(RtlCreateMemoryZone) { Zone *z = calloc(1, sizeof *z); u64 n = arg(c, 1) < 4096 ? 4096 : arg(c, 1); if (!z || !(z->parts = zone_part(n))) { free(z); return S_NOMEM; } pthread_mutex_init(&z->mu, NULL); z->step = n; *P(u64, 0) = (u64)z; return 0; }
F(RtlAllocateMemoryZone) { Zone *z = P(Zone, 0); u64 n = (arg(c, 1) + 15) & ~15ull; if (n < arg(c, 1)) return S_NOMEM; pthread_mutex_lock(&z->mu); struct Part *p = z->parts; if (p->used + n > p->size) { struct Part *q = zone_part(n > z->step ? n : z->step); if (q) { q->next = p; z->parts = q; } p = q; } u64 r = 0; if (p) { r = ((u64)p->data + 15) & ~15ull; r += p->used; p->used += n; } pthread_mutex_unlock(&z->mu); if (!r) return S_NOMEM; *P(u64, 2) = r; return 0; }
F(RtlExtendMemoryZone) { Zone *z = P(Zone, 0); struct Part *q = zone_part(arg(c, 1)); if (!q) return S_NOMEM; pthread_mutex_lock(&z->mu); q->next = z->parts; z->parts = q; pthread_mutex_unlock(&z->mu); return 0; }
F(RtlResetMemoryZone) { Zone *z = P(Zone, 0); pthread_mutex_lock(&z->mu); while (z->parts->next) { struct Part *p = z->parts; z->parts = p->next; free(p); } z->parts->used = 0; pthread_mutex_unlock(&z->mu); return 0; }
F(RtlDestroyMemoryZone) { Zone *z = P(Zone, 0); f_RtlResetMemoryZone(c); free(z->parts); pthread_mutex_destroy(&z->mu); free(z); return 0; } F(RtlLockMemoryZone) { return 0; } F(RtlUnlockMemoryZone) { return 0; }
F(RtlCreateMemoryBlockLookaside) { u64 h = K32("HeapCreate", 0, 0, 0); if (!h) return S_NOMEM; *P(u64, 0) = h; return 0; } F(RtlDestroyMemoryBlockLookaside) { K32("HeapDestroy", arg(c, 0)); return 0; } // heap riêng đã có ngăn theo cỡ sẵn
F(RtlAllocateMemoryBlockLookaside) { u64 p = K32("HeapAlloc", arg(c, 0), 0, U32(1)); if (!p) return S_NOMEM; *P(u64, 2) = p; return 0; } F(RtlFreeMemoryBlockLookaside) { return K32("HeapFree", arg(c, 0), 0, arg(c, 1)) ? 0 : S_PARAM; }
F(RtlExtendMemoryBlockLookaside) { return 0; } F(RtlLockMemoryBlockLookaside) { return 0; } F(RtlUnlockMemoryBlockLookaside) { return 0; }
#define FRAME (*(u64 *)(c->gs + 0x17c0)) // TEB.ActiveFrame
F(RtlPushFrame) { P(u64, 0)[1] = FRAME; FRAME = arg(c, 0); return 0; } F(RtlPopFrame) { FRAME = P(u64, 0)[1]; return 0; } F(RtlGetFrame) { return FRAME; }
F(RtlCrc64) { u64 crc = ~arg(c, 2); const u8 *p = P(u8, 0); for (u64 n = arg(c, 1); n--;) { crc ^= *p++; for (int k = 0; k < 8; k++) crc = crc >> 1 ^ (crc & 1 ? 0x9A6C9329AC4BC9B5ull : 0); } return ~crc; }
SAME(RtlIsProcessorFeaturePresent, "kernel32", IsProcessorFeaturePresent, 1) SAME(RtlGetActiveConsoleId, "kernel32", WTSGetActiveConsoleSessionId, 1)
F(RtlGetCurrentServiceSessionId) { return 0; } F(RtlIsMultiSessionSku) { return 0; } F(RtlIsMultiUsersInSessionSku) { return 0; } F(RtlIsStateSeparationEnabled) { return 0; }
F(RtlGetCriticalSectionRecursionCount) { u8 *s = P(u8, 0); return *(u64 *)(s + 16) == *(u32 *)(c->gs + TEB_TID) ? *(u32 *)(s + 12) : 0; } F(RtlIsCriticalSectionLocked) { return *(u32 *)(P(u8, 0) + 12) != 0; } F(RtlQueryCriticalSectionOwner) { return *(u64 *)(P(u8, 0) + 16); }
F(RtlCheckForOrphanedCriticalSections) { return 0; } F(RtlEnableEarlyCriticalSectionEventCreation) { return 0; }
F(RtlImageNtHeaderEx) { u8 *b = P(u8, 1); u64 size = arg(c, 2); *P(u64, 3) = 0; if (!b || *(u16 *)b != 0x5a4d) return 0xC000012Fu; u32 at = *(u32 *)(b + 60); if (!(U32(0) & 1) && at + 264ull > size) return 0xC000012Fu; if (*(u32 *)(b + at) != 0x4550) return 0xC000012Fu; *P(u64, 3) = (u64)(b + at); return 0; }
F(RtlAddressInSectionTable) { u64 s = CALL("ntdll", "RtlImageRvaToSection", arg(c, 0), arg(c, 1), U32(2)); return s ? arg(c, 1) + U32(2) - *(u32 *)(s + 12) + *(u32 *)(s + 20) : 0; }
F(RtlGetCallersAddress) { u64 s = *(u64 *)c->r[RSP]; if (P(u64, 0)) *P(u64, 0) = s; if (P(u64, 1)) *P(u64, 1) = 0; return 0; }
F(RtlCreateUserStack) { u64 com = arg(c, 0) ? arg(c, 0) : 65536, res = arg(c, 1) ? arg(c, 1) : 1 << 20; u64 *o = P(u64, 5); if (com > res) res = com; u8 *p = vg_alloc(0, res, 3); if (!p) return S_NOMEM; memset(o, 0, 40); o[2] = (u64)p + res; o[3] = o[4] = (u64)p; return 0; } F(RtlFreeUserStack) { K32("VirtualFree", arg(c, 0), 0, 0x8000); return 0; }
F(RtlGetExePath) { u16 *t = proc_alloc(65536, false); if (!t) return S_NOMEM; K32("GetEnvironmentVariableW", (u64)u"PATH", (u64)t, 32768); *P(u64, 1) = (u64)t; return 0; } F(RtlReleasePath) { proc_free(P(void, 0)); return 0; }
F(RtlGetSearchPath) { return f_RtlGetExePath(&(Cpu){ .r = { [RDX] = arg(c, 0) }, .gs = c->gs }); }
F(RtlWow64GetCurrentMachine) { return 0x8664; } F(RtlWow64IsWowGuestMachineSupported) { *P(u8, 1) = U32(0) == 0x14c || U32(0) == 0x8664; return 0; } F(RtlWow64GetProcessMachines) { *P(u16, 1) = 0; if (P(u16, 2)) *P(u16, 2) = 0x8664; return 0; }
F(RtlGetIntegerAtom) { u64 v = arg(c, 0); if (v >> 16) return 0; if (P(u16, 1)) *P(u16, 1) = (u16)v; return 1; }
F(RtlQueryPackageIdentity) { return 0xC0000225u; } F(RtlQueryPackageIdentityEx) { return 0xC0000225u; } F(RtlQueryPackageClaims) { return 0xC0000225u; } F(RtlQueryElevationFlags) { *P(u32, 0) = 0; return 0; }
F(RtlQueryAllFeatureConfigurations) { if (P(u64, 1)) *P(u64, 1) = 1; *P(u64, 3) = 0; return 0; } F(RtlQueryFeatureConfiguration) { return S_NONAME; } F(RtlQueryFeatureConfigurationChangeStamp) { return 1; } F(RtlRegisterFeatureConfigurationChangeNotification) { *P(u64, 3) = 1; return 0; } F(RtlUnregisterFeatureConfigurationChangeNotification) { return 0; } F(RtlNotifyFeatureUsage) { return 0; }
F(RtlSubscribeWnfStateChangeNotification) { *P(u64, 0) = 1; return 0; } F(RtlUnsubscribeWnfStateChangeNotification) { return 0; } F(RtlPublishWnfStateData) { return 0; } F(RtlQueryWnfStateData) { return S_NONAME; }
F(RtlRaiseNoncontinuableException) { *(u32 *)(arg(c, 0) + 4) |= 1; return CALL("ntdll", "RtlRaiseException", arg(c, 0)); }
SAME(RtlUnhandledExceptionFilter, "kernel32", UnhandledExceptionFilter, 1) SAME(RtlWakeAddressAllNoFence, "ntdll", RtlWakeAddressAll, 1) SAME(RtlWakeAddressSingleNoFence, "ntdll", RtlWakeAddressSingle, 1)
F(RtlAcquirePrivilege) { *P(u64, 3) = 1; return 0; } F(RtlReleasePrivilege) { return 0; } F(RtlRemovePrivileges) { return 0; }
F(RtlDeleteSecurityObject) { proc_free((void *)*P(u64, 0)); *P(u64, 0) = 0; return 0; }
F(RtlGetProcessPreferredUILanguages) { set_err(c, 0); return nts(c, K32("GetProcessPreferredUILanguages", U32(0), arg(c, 1), arg(c, 2), arg(c, 3))); } NTS(RtlSetProcessPreferredUILanguages, "kernel32", SetProcessPreferredUILanguages, 3) NTS(RtlSetThreadPreferredUILanguages, "kernel32", SetThreadPreferredUILanguages, 3)
NTS(RtlGetThreadPreferredUILanguages, "kernel32", GetThreadPreferredUILanguages, 4) F(RtlGetUserPreferredUILanguages) { set_err(c, 0); return nts(c, K32("GetUserPreferredUILanguages", U32(0), arg(c, 2), arg(c, 3), arg(c, 4))); } F(RtlGetSystemPreferredUILanguages) { set_err(c, 0); return nts(c, K32("GetSystemPreferredUILanguages", U32(0), arg(c, 2), arg(c, 3), arg(c, 4))); }
F(RtlDosSearchPath_U) { u32 k = (u32)K32("SearchPathW", arg(c, 0), arg(c, 1), arg(c, 2), U32(3) / 2, arg(c, 4), arg(c, 5)); return k * 2; }

// Khóa RTL_RESOURCE: nhiều người đọc hoặc một người ghi, cùng luồng vào lại được
typedef struct { pthread_mutex_t mu; pthread_cond_t cv; int state; u32 owner; } Res;
static Res *res_of(u64 p) { return *(Res **)p; }
static u64 res_enter(Cpu *c, bool excl) { Res *r = res_of(arg(c, 0)); u32 me = *(u32 *)(c->gs + TEB_TID); u64 ok = 1; pthread_mutex_lock(&r->mu); if (r->state < 0 && r->owner == me) r->state--; else { while (excl ? r->state != 0 : r->state < 0) { if (!(U32(1) & 0xff)) { ok = 0; break; } pthread_cond_wait(&r->cv, &r->mu); } if (ok) { if (excl) { r->state = -1; r->owner = me; } else r->state++; } } pthread_mutex_unlock(&r->mu); return ok; }
F(RtlInitializeResource) { Res *r = calloc(1, sizeof *r); pthread_mutex_init(&r->mu, NULL); pthread_cond_init(&r->cv, NULL); memset(P(void, 0), 0, 0x60); *P(u64, 0) = (u64)r; return 0; } F(RtlDeleteResource) { Res *r = res_of(arg(c, 0)); if (r) { pthread_mutex_destroy(&r->mu); pthread_cond_destroy(&r->cv); free(r); *P(u64, 0) = 0; } return 0; }
F(RtlAcquireResourceExclusive) { return res_enter(c, true); } F(RtlAcquireResourceShared) { return res_enter(c, false); }
F(RtlReleaseResource) { Res *r = res_of(arg(c, 0)); pthread_mutex_lock(&r->mu); if (r->state < 0) r->state++; else if (r->state) r->state--; if (!r->state) pthread_cond_broadcast(&r->cv); pthread_mutex_unlock(&r->mu); return 0; }
F(RtlConvertExclusiveToShared) { Res *r = res_of(arg(c, 0)); pthread_mutex_lock(&r->mu); if (r->state < 0) r->state = -r->state; pthread_cond_broadcast(&r->cv); pthread_mutex_unlock(&r->mu); return 0; }
F(RtlConvertSharedToExclusive) { Res *r = res_of(arg(c, 0)); pthread_mutex_lock(&r->mu); r->state--; if (!r->state) pthread_cond_broadcast(&r->cv); while (r->state) pthread_cond_wait(&r->cv, &r->mu); r->state = -1; r->owner = *(u32 *)(c->gs + TEB_TID); pthread_mutex_unlock(&r->mu); return 0; }

// Bảng chung (cây tìm kiếm): RTL_GENERIC_TABLE { gốc, danh sách theo thứ tự thêm, con trỏ thứ tự, ..., số phần tử, so sánh, cấp, thả, ngữ cảnh }
typedef struct GNode { struct GNode *up, *l, *r; u64 fl, bl; u8 data[]; } GNode; // RTL_SPLAY_LINKS rồi LIST_ENTRY
typedef struct { GNode *root; u64 fl, bl, at; u32 which, n; u64 cmp, alloc, dealloc, ctx; } GTab;
static int gcmp(Cpu *c, GTab *t, u64 a, u64 b) { u32 r = (u32)guest_call(c, t->cmp, 3, (u64[]){ (u64)t, a, b }); return r == 0 ? -1 : r == 1 ? 1 : 0; }
static GNode *gfind(Cpu *c, GTab *t, u64 key, GNode **up, int *side) { GNode *n = t->root, *p = NULL; int s = 0; while (n) { int r = gcmp(c, t, key, (u64)n->data); if (!r) break; p = n; s = r; n = r < 0 ? n->l : n->r; } if (up) { *up = p; *side = s; } return n; }
static void gturn(GTab *t, GNode *x) { GNode *p = x->up, *g = p->up == p ? NULL : p->up; if (p->l == x) { p->l = x->r; if (x->r) x->r->up = p; x->r = p; } else { p->r = x->l; if (x->l) x->l->up = p; x->l = p; } p->up = x; x->up = g ? g : x; if (!g) t->root = x; else if (g->l == p) g->l = x; else g->r = x; }
static void gsplay(GTab *t, GNode *x) { while (x->up != x) { GNode *p = x->up, *g = p->up; if (g != p) gturn(t, (g->l == p) == (p->l == x) ? p : x); gturn(t, x); } }
F(RtlInitializeGenericTable) { GTab *t = P(GTab, 0); *t = (GTab){ .cmp = arg(c, 1), .alloc = arg(c, 2), .dealloc = arg(c, 3), .ctx = arg(c, 4) }; t->fl = t->bl = t->at = (u64)&t->fl; return 0; }
F(RtlInsertElementGenericTable) { GTab *t = P(GTab, 0); GNode *up; int side; GNode *n = gfind(c, t, arg(c, 1), &up, &side); bool made = !n; if (made) { n = (GNode *)guest_call(c, t->alloc, 2, (u64[]){ (u64)t, U32(2) + 40u }); if (!n) { if (P(u8, 3)) *P(u8, 3) = 0; return 0; } n->l = n->r = NULL; n->up = up ? up : n; if (!up) t->root = n; else if (side < 0) up->l = n; else up->r = n; n->fl = (u64)&t->fl; n->bl = t->bl; *(u64 *)t->bl = (u64)&n->fl; t->bl = (u64)&n->fl; t->n++; memcpy(n->data, P(void, 1), U32(2)); } gsplay(t, n); if (P(u8, 3)) *P(u8, 3) = made; return (u64)n->data; }
F(RtlLookupElementGenericTable) { GTab *t = P(GTab, 0); GNode *n = gfind(c, t, arg(c, 1), NULL, NULL); if (n) gsplay(t, n); return n ? (u64)n->data : 0; }
F(RtlDeleteElementGenericTable) { GTab *t = P(GTab, 0); GNode *n = gfind(c, t, arg(c, 1), NULL, NULL); if (!n) return 0; gsplay(t, n); GNode *l = n->l, *r = n->r; if (l) l->up = l; if (r) r->up = r; if (!l) t->root = r; else { GNode *m = l; while (m->r) m = m->r; t->root = l; gsplay(t, m); m->r = r; if (r) r->up = m; } ((u64 *)n->fl)[1] = n->bl; *(u64 *)n->bl = n->fl; t->n--; t->which = 0; t->at = (u64)&t->fl; guest_call(c, t->dealloc, 2, (u64[]){ (u64)t, (u64)n }); return 1; }
F(RtlNumberGenericTableElements) { return P(GTab, 0)->n; } F(RtlIsGenericTableEmpty) { return !P(GTab, 0)->n; }
F(RtlGetElementGenericTable) { GTab *t = P(GTab, 0); u32 i = U32(1); if (i >= t->n) return 0; u64 e = t->fl; while (i--) e = *(u64 *)e; return e + 16; }
static GNode *gnext(GNode *n) { if (n->r) { n = n->r; while (n->l) n = n->l; return n; } while (n->up != n && n->up->r == n) n = n->up; return n->up == n ? NULL : n->up; }
F(RtlEnumerateGenericTableWithoutSplaying) { GTab *t = P(GTab, 0); GNode *n = (GNode *)*P(u64, 1); if (n) n = gnext(n); else if ((n = t->root)) while (n->l) n = n->l; if (!n) return 0; *P(u64, 1) = (u64)n; return (u64)n->data; }
static __thread u64 gwalk; F(RtlEnumerateGenericTable) { GTab *t = P(GTab, 0); if (U32(1) & 0xff) gwalk = 0; return f_RtlEnumerateGenericTableWithoutSplaying(&(Cpu){ .r = { [RCX] = (u64)t, [RDX] = (u64)&gwalk }, .gs = c->gs }); }

// ======== ntdll: lối vào nhân ========
SAME(NtReadVirtualMemoryEx, "ntdll", NtReadVirtualMemory, 5) SAME(NtCreateSectionEx, "ntdll", NtCreateSection, 7)
F(NtFlushBuffersFileEx) { return CALL("ntdll", "NtFlushBuffersFile", arg(c, 0), arg(c, 4)); }
F(NtMapViewOfSectionEx) { return CALL("ntdll", "NtMapViewOfSection", arg(c, 0), arg(c, 1), arg(c, 2), 0, 0, arg(c, 3), arg(c, 4), 2, U32(5), U32(6)); }
F(NtQueryDirectoryFileEx) { return CALL("ntdll", "NtQueryDirectoryFile", arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3), arg(c, 4), arg(c, 5), U32(6), U32(7), U32(8) >> 1 & 1, arg(c, 9), U32(8) & 1); }
F(NtGetCurrentProcessorNumberEx) { u32 k = (u32)K32("GetCurrentProcessorNumber", 0); if (P(u32, 0)) *P(u32, 0) = k << 16; return k; }
F(NtIsSystemResumeAutomatic) { return 0; } F(NtGetDevicePowerState) { *P(u32, 1) = 1; return 0; }
F(NtCommitTransaction) { return 0; } F(NtRollbackTransaction) { return S_NOTSUP; } F(NtOpenTransaction) { return S_NONAME; } F(NtFreezeTransactions) { return 0; } F(NtThawTransactions) { return 0; }
F(NtAlertThread) { return CALL("ntdll", "NtQueueApcThread", arg(c, 0), api_address("ntdll", "RtlGetCurrentPeb"), 0, 0, 0); } F(NtAlertResumeThread) { f_NtAlertThread(c); return CALL("ntdll", "NtResumeThread", arg(c, 0), arg(c, 1)); }
F(NtQueueApcThreadEx) { return CALL("ntdll", "NtQueueApcThread", arg(c, 0), arg(c, 2), arg(c, 3), arg(c, 4), arg(c, 5)); } F(NtQueueApcThreadEx2) { return CALL("ntdll", "NtQueueApcThread", arg(c, 0), arg(c, 3), arg(c, 4), arg(c, 5), arg(c, 6)); }
F(NtDisplayString) { char *s; UStr *u = US(0); size_t n = w2a(UW(u), u->len / 2, NULL, 0); s = malloc(n + 1); w2a(UW(u), u->len / 2, s, n + 1); fprintf(stderr, "%s", s); free(s); return 0; }
F(NtRaiseException) { return CALL("ntdll", "RtlRaiseException", arg(c, 0)); } F(NtFlushWriteBuffer) { atomic_thread_fence(memory_order_seq_cst); return 0; }
F(NtGetWriteWatch) { return S_PARAM; } F(NtResetWriteWatch) { return S_PARAM; } F(NtRenameKey) { return S_NOTSUP; } F(NtMakeTemporaryObject) { return 0; } F(NtMakePermanentObject) { return 0xC0000061u; }
F(NtInitiatePowerAction) { return 0xC0000061u; } F(NtCreateToken) { return 0xC0000061u; }
F(NtLoadKey) { return 0xC0000061u; } F(NtUnloadKey) { return 0xC0000061u; } F(NtSaveKey) { return 0xC0000061u; } F(NtRestoreKey) { return 0xC0000061u; } F(NtLoadKeyEx) { return 0xC0000061u; } F(NtSaveKeyEx) { return 0xC0000061u; }
F(NtQueryEaFile) { return 0xC0000052u; } F(NtSetEaFile) { return 0xC000004Fu; } F(NtQueryQuotaInformationFile) { return 0xC0000010u; } F(NtSetSystemTime) { return 0xC0000061u; } F(NtSetSystemEnvironmentValue) { return 0xC0000100u; } F(NtQuerySystemEnvironmentValue) { return 0xC0000100u; } F(NtQuerySystemEnvironmentValueEx) { return 0xC0000100u; }
F(NtAlpcCreatePort) { return S_NOTSUP; } F(NtAlpcConnectPort) { return S_NONAME; } F(NtConnectPort) { return S_NONAME; } F(NtSecureConnectPort) { return S_NONAME; } F(NtCreatePort) { return S_NOTSUP; } F(NtAlpcSendWaitReceivePort) { return S_HANDLE; } F(NtAlpcDisconnectPort) { return S_HANDLE; } F(NtRequestWaitReplyPort) { return S_HANDLE; } F(NtRequestPort) { return S_HANDLE; }
// sự kiện có khóa: người thả và người chờ gặp nhau theo từng khóa
static pthread_mutex_t key_mu = PTHREAD_MUTEX_INITIALIZER; static pthread_cond_t key_cv = PTHREAD_COND_INITIALIZER; static struct KeyWait { struct KeyWait *next; u64 h, key; bool wake, met; } *key_list;
static u64 keyed(Cpu *c, bool wake) { struct KeyWait me = { .h = arg(c, 0), .key = arg(c, 1), .wake = wake }; const i64 *lim = P(i64, 3); u64 r = 0; if (me.key & 1) return S_PARAM; pthread_mutex_lock(&key_mu); for (struct KeyWait *k = key_list; k; k = k->next) if (k->key == me.key && k->h == me.h && k->wake != wake && !k->met) { k->met = true; pthread_cond_broadcast(&key_cv); pthread_mutex_unlock(&key_mu); return 0; }
    me.next = key_list; key_list = &me; struct timespec t; if (lim) { i64 e = *lim < 0 ? now100(CLOCK_REALTIME) - *lim : *lim - 116444736000000000ll; if (e < 0) e = 0; t.tv_sec = e / 10000000; t.tv_nsec = e % 10000000 * 100; }
    while (!me.met) if (!lim) pthread_cond_wait(&key_cv, &key_mu); else if (pthread_cond_timedwait(&key_cv, &key_mu, &t) && !me.met) { r = 0x102; break; }
    for (struct KeyWait **k = &key_list; *k; k = &(*k)->next) if (*k == &me) { *k = me.next; break; }
    pthread_mutex_unlock(&key_mu); return r; }
F(NtCreateKeyedEvent) { u64 h = K32("CreateEventW", 0, 0, 0, 0); if (!h) return S_NOMEM; *P(u64, 0) = h; return 0; } F(NtOpenKeyedEvent) { return S_NONAME; } F(NtWaitForKeyedEvent) { return keyed(c, false); } F(NtReleaseKeyedEvent) { return keyed(c, true); }

// ======== ETW: không ai nghe, nên ghi nhật ký luôn thành công mà không tốn gì. Mở và điều khiển phiên thì cần quyền quản trị ========
#define NIL(n) F(n) { return 0; }
#define DENY(n) F(n) { return 5; }
NIL(EtwEventWriteEx) NIL(EtwEventWriteFull) NIL(EtwEventWriteNoRegistration) NIL(EtwEventWriteString) NIL(EtwEventWriteStartScenario) NIL(EtwEventWriteEndScenario) NIL(EtwLogTraceEvent) NIL(EtwTraceEvent) NIL(EtwTraceEventInstance) NIL(EtwTraceMessageVa) NIL(EtwWriteUMSecurityEvent) NIL(EtwSetMark) NIL(EtwRegisterSecurityProvider) NIL(EtwDeliverDataBlock) NIL(EtwSendNotification) NIL(EtwReplyNotification) NIL(EtwNotificationUnregister)
NIL(EventWriteStartScenario) NIL(EventWriteEndScenario) NIL(TraceEventInstance) NIL(TraceMessageVa) NIL(CveEventWrite)
F(EtwNotificationRegister) { if (P(u64, 4)) *P(u64, 4) = 1; return 0; } F(CreateTraceInstanceId) { u32 *o = P(u32, 1); static _Atomic u32 id; if (o) { *(u64 *)o = arg(c, 0); o[2] = atomic_fetch_add(&id, 1) + 1; } return 0; }
#define f_EtwCreateTraceInstanceId f_CreateTraceInstanceId
F(TraceQueryInformation) { if (P(u32, 4)) *P(u32, 4) = 0; return 50; } F(TraceSetInformation) { return 50; } F(EnumerateTraceGuids) { *P(u32, 2) = 0; return 0; } F(EnumerateTraceGuidsEx) { if (P(u32, 5)) *P(u32, 5) = 0; return 0; } F(QueryAllTracesW) { *P(u32, 2) = 0; return 0; }
#define f_QueryAllTracesA f_QueryAllTracesW
#define f_EtwQueryAllTracesA f_QueryAllTracesW
#define f_EtwQueryAllTracesW f_QueryAllTracesW
F(StopTraceW) { return 4201; } // ERROR_WMI_INSTANCE_NOT_FOUND: không có phiên nào đang mở
#define f_StopTraceA f_StopTraceW
#define f_QueryTraceA f_StopTraceW
#define f_QueryTraceW f_StopTraceW
#define f_UpdateTraceA f_StopTraceW
#define f_UpdateTraceW f_StopTraceW
#define f_FlushTraceA f_StopTraceW
#define f_FlushTraceW f_StopTraceW
#define f_EtwStopTraceA f_StopTraceW
#define f_EtwStopTraceW f_StopTraceW
#define f_EtwQueryTraceA f_StopTraceW
#define f_EtwQueryTraceW f_StopTraceW
#define f_EtwUpdateTraceA f_StopTraceW
#define f_EtwUpdateTraceW f_StopTraceW
#define f_EtwFlushTraceA f_StopTraceW
#define f_EtwFlushTraceW f_StopTraceW
#define f_EtwControlTraceA f_StopTraceW
#define f_EtwControlTraceW f_StopTraceW
DENY(EtwStartTraceW) DENY(EtwEnableTrace) DENY(EventAccessControl) DENY(EventAccessQuery) DENY(EventAccessRemove)
#define f_EtwStartTraceA f_EtwStartTraceW

// ======== MD4, SHA-1, RC4: vài trình khởi chạy lấy thẳng từ advapi32 và ntdll ========
static u32 rol(u32 v, int n) { return v << n | v >> (32 - n); }
typedef struct { u32 s[4], n[2]; u8 b[64], digest[16]; } Md4;
static void md4_block(u32 *s, const u8 *p) { u32 x[16], a = s[0], b = s[1], d = s[3], e = s[2]; memcpy(x, p, 64); static const u8 k3[4] = { 0, 2, 1, 3 };
    for (int r = 0; r < 3; r++) for (int i = 0; i < 16; i++) { static const u8 sh[3][4] = { { 3, 7, 11, 19 }, { 3, 5, 9, 13 }, { 3, 9, 11, 15 } }; u32 f = r == 0 ? (b & e) | (~b & d) : r == 1 ? (b & e) | (b & d) | (e & d) : b ^ e ^ d; int k = r == 0 ? i : r == 1 ? (i >> 2) + (i & 3) * 4 : k3[i >> 2] + k3[i & 3] * 4; u32 t = rol(a + f + x[k] + (r == 0 ? 0 : r == 1 ? 0x5a827999 : 0x6ed9eba1), sh[r][i & 3]); a = d; d = e; e = b; b = t; }
    s[0] += a; s[1] += b; s[2] += e; s[3] += d; }
static void md4_add(Md4 *m, const u8 *p, u32 n) { u32 at = m->n[0] >> 3 & 63; u64 t = ((u64)m->n[1] << 32 | m->n[0]) + ((u64)n << 3); m->n[0] = (u32)t; m->n[1] = (u32)(t >> 32); while (n) { u32 k = 64 - at < n ? 64 - at : n; memcpy(m->b + at, p, k); at += k; p += k; n -= k; if (at == 64) { md4_block(m->s, m->b); at = 0; } } }
F(MD4Init) { *P(Md4, 0) = (Md4){ .s = { 0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476 } }; return 0; } F(MD4Update) { md4_add(P(Md4, 0), P(u8, 1), U32(2)); return 0; }
static void md4_end(Md4 *m) { u32 n[2] = { m->n[0], m->n[1] }; static const u8 pad[64] = { 0x80 }; u32 at = n[0] >> 3 & 63; md4_add(m, pad, at < 56 ? 56 - at : 120 - at); md4_add(m, (u8 *)n, 8); memcpy(m->digest, m->s, 16); } F(MD4Final) { md4_end(P(Md4, 0)); return 0; }
F(SystemFunction007) { UStr *u = US(0); Md4 m = { .s = { 0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476 } }; md4_add(&m, (u8 *)u->buf, u->len); md4_end(&m); memcpy(P(void, 1), m.digest, 16); return 0; } // băm NT: MD4 của mật khẩu UTF-16
typedef struct { u32 ctl[6]; u32 s[5], n[2]; u8 b[64]; } Sha; // SHA_CTX của Windows
static void sha_block(u32 *s, const u8 *p) { u32 w[80], a = s[0], b = s[1], e = s[2], d = s[3], f = s[4]; for (int i = 0; i < 16; i++) w[i] = (u32)p[4 * i] << 24 | (u32)p[4 * i + 1] << 16 | (u32)p[4 * i + 2] << 8 | p[4 * i + 3]; for (int i = 16; i < 80; i++) w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
    for (int i = 0; i < 80; i++) { u32 g = i < 20 ? (b & e) | (~b & d) : i >= 40 && i < 60 ? (b & e) | (b & d) | (e & d) : b ^ e ^ d; static const u32 k[4] = { 0x5a827999, 0x6ed9eba1, 0x8f1bbcdc, 0xca62c1d6 }; u32 t = rol(a, 5) + g + f + k[i / 20] + w[i]; f = d; d = e; e = rol(b, 30); b = a; a = t; } s[0] += a; s[1] += b; s[2] += e; s[3] += d; s[4] += f; }
static void sha_add(Sha *m, const u8 *p, u32 n) { u32 at = m->n[1] >> 3 & 63; u64 t = ((u64)m->n[0] << 32 | m->n[1]) + ((u64)n << 3); m->n[1] = (u32)t; m->n[0] = (u32)(t >> 32); while (n) { u32 k = 64 - at < n ? 64 - at : n; memcpy(m->b + at, p, k); at += k; p += k; n -= k; if (at == 64) { sha_block(m->s, m->b); at = 0; } } }
F(A_SHAInit) { *P(Sha, 0) = (Sha){ .s = { 0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476, 0xc3d2e1f0 } }; return 0; } F(A_SHAUpdate) { sha_add(P(Sha, 0), P(u8, 1), U32(2)); return 0; }
F(A_SHAFinal) { Sha *m = P(Sha, 0); u8 len[8]; u64 t = (u64)m->n[0] << 32 | m->n[1]; for (int i = 0; i < 8; i++) len[i] = (u8)(t >> (56 - 8 * i)); static const u8 pad[64] = { 0x80 }; u32 at = m->n[1] >> 3 & 63; sha_add(m, pad, at < 56 ? 56 - at : 120 - at); sha_add(m, len, 8); for (int i = 0; i < 20; i++) P(u8, 1)[i] = (u8)(m->s[i / 4] >> (24 - 8 * (i & 3))); f_A_SHAInit(c); return 0; }
F(SystemFunction032) { u32 *d = P(u32, 0), *k = P(u32, 1); u8 s[256], *p = *(u8 **)(d + 2), *q = *(u8 **)(k + 2); if (!k[0]) return 0; for (int i = 0; i < 256; i++) s[i] = (u8)i; for (u32 i = 0, j = 0; i < 256; i++) { j = (j + s[i] + q[i % k[0]]) & 255; u8 t = s[i]; s[i] = s[j]; s[j] = t; } for (u32 n = 0, i = 0, j = 0; n < d[0]; n++) { i = (i + 1) & 255; j = (j + s[i]) & 255; u8 t = s[i]; s[i] = s[j]; s[j] = t; p[n] ^= s[(s[i] + s[j]) & 255]; } return 0; } // RC4
#define f_SystemFunction033 f_SystemFunction032
F(SystemFunction040) { if (U32(1) & 7) return S_PARAM; static u64 key[2]; if (!key[0]) CALL("bcrypt", "BCryptGenRandom", 0, (u64)key, 16, 2); u64 *p = P(u64, 0); for (u32 i = 0; i < U32(1) / 8; i++) p[i] ^= key[i & 1] * (2 * i + 1); return 0; } // che dữ liệu trong bộ nhớ của chính tiến trình; gọi lần nữa là mở
#define f_SystemFunction041 f_SystemFunction040

// ======== advapi32 ========
SAME2(RegConnectRegistryEx, "advapi32", RegConnectRegistry, 3) SAME(MakeAbsoluteSD2, "advapi32", MakeAbsoluteSD, 1)
F(AccessCheckByType) { return CALL("advapi32", "AccessCheck", arg(c, 0), arg(c, 2), U32(3), arg(c, 6), arg(c, 7), arg(c, 8), arg(c, 9), arg(c, 10)); }
F(RegLoadMUIStringW) { // "@tệp.dll,-số": lấy chuỗi trong tài nguyên
    u16 v[1024]; u32 n = sizeof v - 2, type = 0; memset(v, 0, sizeof v); u32 e = (u32)CALL("advapi32", "RegQueryValueExW", arg(c, 0), arg(c, 1), 0, (u64)&type, (u64)v, (u64)&n); if (e) return e; if (type != 1 && type != 2) return 1812; u16 out[1024];
    if (v[0] == '@' && api_address("shlwapi", "SHLoadIndirectString")) { if ((u32)CALL("shlwapi", "SHLoadIndirectString", (u64)v, (u64)out, 1024, 0)) return 2; } else memcpy(out, v, sizeof out);
    u32 need = ((u32)wlen(out) + 1) * 2; if (P(u32, 4)) *P(u32, 4) = need; if (!P(void, 2) || U32(3) < need) return 234; memcpy(P(void, 2), out, need); return 0; }
F(RegLoadMUIStringA) { return 120; } // Windows cũng trả ERROR_CALL_NOT_IMPLEMENTED
F(OpenBackupEventLogW) { return fail(c, 2); } F(ClearEventLogW) { return 1; } F(BackupEventLogW) { return 1; } F(GetNumberOfEventLogRecords) { *P(u32, 1) = 0; return 1; } F(GetOldestEventLogRecord) { *P(u32, 1) = 0; return 1; } F(ReadEventLogW) { *P(u32, 5) = 0; *P(u32, 6) = 0; return fail(c, 38); } F(NotifyChangeEventLog) { return 1; } F(GetEventLogInformation) { *P(u32, 4) = 4; if (U32(3) < 4) return fail(c, 122); *P(u32, 2) = 0; return 1; }
#define f_OpenBackupEventLogA f_OpenBackupEventLogW
#define f_ClearEventLogA f_ClearEventLogW
#define f_BackupEventLogA f_BackupEventLogW
#define f_ReadEventLogA f_ReadEventLogW
typedef struct { u64 multi; u32 op, form, type; u64 name; } Trustee; // TRUSTEE: 32 byte
F(GetTrusteeNameW) { return P(Trustee, 0)->name; } F(GetTrusteeFormW) { return P(Trustee, 0)->form; } F(GetTrusteeTypeW) { return P(Trustee, 0)->type; } F(GetMultipleTrusteeW) { return P(Trustee, 0)->multi; } F(GetMultipleTrusteeOperationW) { return P(Trustee, 0)->op; }
#define f_GetTrusteeNameA f_GetTrusteeNameW
#define f_GetTrusteeFormA f_GetTrusteeFormW
#define f_GetTrusteeTypeA f_GetTrusteeTypeW
#define f_GetMultipleTrusteeA f_GetMultipleTrusteeW
#define f_GetMultipleTrusteeOperationA f_GetMultipleTrusteeOperationW
F(BuildImpersonateTrusteeW) { P(Trustee, 0)->multi = arg(c, 1); P(Trustee, 0)->op = 1; return 0; }
#define f_BuildImpersonateTrusteeA f_BuildImpersonateTrusteeW
F(BuildTrusteeWithObjectsAndSidW) { u8 *o = P(u8, 1); memset(o, 0, 48); u32 fl = 0; if (P(void, 2)) { memcpy(o + 4, P(void, 2), 16); fl |= 1; } if (P(void, 3)) { memcpy(o + 20, P(void, 3), 16); fl |= 2; } *(u32 *)o = fl; *(u64 *)(o + 40) = arg(c, 4); *P(Trustee, 0) = (Trustee){ 0, 0, 3, 0, (u64)o }; return 0; }
#define f_BuildTrusteeWithObjectsAndSidA f_BuildTrusteeWithObjectsAndSidW
F(GetEffectiveRightsFromAclW) { u8 *a = P(u8, 0); Trustee *t = P(Trustee, 1); u32 on = 0, off = 0; if (!a) { *P(u32, 2) = 0x1F01FF; return 0; } if (t->form) return 1332; u8 *e = a + 8; for (u32 i = 0; i < *(u16 *)(a + 4); i++, e += *(u16 *)(e + 2)) if (e[0] < 2 && CALL("advapi32", "EqualSid", (u64)(e + 8), t->name) & 1) { if (e[0]) off |= *(u32 *)(e + 4) & ~on; else on |= *(u32 *)(e + 4) & ~off; } *P(u32, 2) = on; return 0; }
#define f_GetEffectiveRightsFromAclA f_GetEffectiveRightsFromAclW
F(DestroyPrivateObjectSecurity) { proc_free((void *)*P(u64, 0)); *P(u64, 0) = 0; return 1; }
F(GetPrivateObjectSecurity) { u32 n = (u32)CALL("advapi32", "GetSecurityDescriptorLength", arg(c, 0)); *P(u32, 4) = n; if (U32(3) < n) return fail(c, 122); memcpy(P(void, 2), P(void, 0), n); return 1; }
F(CreatePrivateObjectSecurity) { u64 s = arg(c, 1) ? arg(c, 1) : arg(c, 0); if (!s) return fail(c, 87); u32 n = 0; CALL("advapi32", "MakeSelfRelativeSD", s, 0, (u64)&n); if (!n) n = (u32)CALL("advapi32", "GetSecurityDescriptorLength", s); void *p = proc_alloc(n, true); if (!CALL("advapi32", "MakeSelfRelativeSD", s, (u64)p, (u64)&n)) memcpy(p, (void *)s, n); *P(u64, 2) = (u64)p; return 1; }
F(CreatePrivateObjectSecurityEx) { return f_CreatePrivateObjectSecurity(c); }
F(FileEncryptionStatusW) { if (!~(u32)K32("GetFileAttributesW", arg(c, 0))) return 0; *P(u32, 1) = 5; return 1; } F(FileEncryptionStatusA) { if (!~(u32)K32("GetFileAttributesA", arg(c, 0))) return 0; *P(u32, 1) = 5; return 1; } // 5: hệ tệp không có EFS
F(EncryptFileW) { return fail(c, 6010); } F(DecryptFileW) { return ~(u32)K32("GetFileAttributesW", arg(c, 0)) != 0; } F(DecryptFileA) { return ~(u32)K32("GetFileAttributesA", arg(c, 0)) != 0; } F(EncryptionDisable) { return 1; }
#define f_EncryptFileA f_EncryptFileW
F(EnumDependentServicesW) { *P(u32, 4) = 0; *P(u32, 5) = 0; return 1; }
#define f_EnumDependentServicesA f_EnumDependentServicesW
extern u64 svc_db_lock(Cpu *), svc_db_unlock(Cpu *), svc_db_status(Cpu *);
F(LockServiceDatabase) { return svc_db_lock(c); }
F(UnlockServiceDatabase) { return svc_db_unlock(c); }
F(QueryServiceLockStatusW) { return svc_db_status(c); }
F(NotifyServiceStatusChange) { return 1072; } F(SetServiceBits) { return 1; } F(NotifyBootConfigStatus) { return fail(c, 1074); }
#define f_QueryServiceLockStatusA f_QueryServiceLockStatusW
F(CredIsMarshaledCredentialW) { u16 *s = P(u16, 0); return s && s[0] == '@' && s[1] == '@'; } F(CredIsMarshaledCredentialA) { char *s = P(char, 0); return s && s[0] == '@' && s[1] == '@'; } F(CredFindBestCredentialW) { return fail(c, 1168); } F(CredGetSessionTypes) { for (u32 i = 0; i < U32(0); i++) P(u32, 1)[i] = 3; return 1; } F(CredReadDomainCredentialsW) { return fail(c, 1168); } F(CredGetTargetInfoW) { return fail(c, 1168); } F(CredUnmarshalCredentialW) { return fail(c, 87); }
#define f_CredFindBestCredentialA f_CredFindBestCredentialW
#define f_CredReadDomainCredentialsA f_CredReadDomainCredentialsW
#define f_CredGetTargetInfoA f_CredGetTargetInfoW
#define f_CredUnmarshalCredentialA f_CredUnmarshalCredentialW
F(LogonUserExW) { return fail(c, 1326); } F(CreateProcessWithLogonW) { return fail(c, 1326); }
#define f_LogonUserExA f_LogonUserExW
// chính sách hạn chế phần mềm: không có chính sách nào, mọi thứ đều ở mức "không hạn chế"
F(SaferCreateLevel) { if (U32(1) != 0x40000 && U32(1) != 0x20000 && U32(1)) return fail(c, 87); *P(u64, 3) = U32(1) | 1; return 1; } F(SaferCloseLevel) { return 1; } F(SaferIdentifyLevel) { *P(u64, 2) = 0x40001; return 1; } F(SaferComputeTokenFromLevel) { if (P(u64, 2)) return (u32)CALL("advapi32", "OpenProcessToken", ~0ull, 0xF01FF, arg(c, 2)); return 1; } F(SaferGetPolicyInformation) { if (P(u32, 4)) *P(u32, 4) = 4; if (U32(2) < 4) return fail(c, 122); *P(u32, 3) = U32(1) == 2 ? 0x40000 : 0; return 1; } F(SaferGetLevelInformation) { if (P(u32, 4)) *P(u32, 4) = 4; if (U32(3) < 4) return fail(c, 122); *P(u32, 2) = U32(1) == 1 ? U32(0) & ~1u : 0; return 1; } F(SaferRecordEventLogEntry) { return 1; } F(SaferiIsExecutableFileType) { char s[1024]; w2a(P(u16, 0), -1, s, sizeof s); char *e = strrchr(s, '.'); static const char *const x[] = { ".exe", ".com", ".bat", ".cmd", ".scr", ".msi", ".msp", ".lnk", ".pif", ".hta", ".reg" }; for (int i = 0; e && i < 11; i++) if (!strcasecmp(e, x[i])) return 1; return 0; }
F(CryptEnumProviderTypesW) { static const struct { u32 t; const char *n; } v[] = { { 1, "RSA Full (Signature and Key Exchange)" }, { 24, "RSA Full and AES" } }; u32 i = U32(0); if (i > 1) return fail(c, 259); u32 k = ((u32)strlen(v[i].n) + 1) * 2, cap = *P(u32, 5); *P(u32, 3) = v[i].t; *P(u32, 5) = k; if (P(void, 4)) { if (cap < k) return fail(c, 234); a2w(v[i].n, -1, P(u16, 4), k / 2); } return 1; }
F(CryptGetDefaultProviderW) { static const char n[] = "Microsoft Enhanced RSA and AES Cryptographic Provider"; u32 cap = *P(u32, 4), k = sizeof n * 2; *P(u32, 4) = k; if (P(void, 3)) { if (cap < k) return fail(c, 234); a2w(n, -1, P(u16, 3), k / 2); } return 1; } F(CryptGetDefaultProviderA) { static const char n[] = "Microsoft Enhanced RSA and AES Cryptographic Provider"; u32 cap = *P(u32, 4), k = sizeof n; *P(u32, 4) = k; if (P(void, 3)) { if (cap < k) return fail(c, 234); memcpy(P(void, 3), n, k); } return 1; }
F(PerfStartProvider) { *P(u64, 2) = (u64)proc_alloc(16, true); return 0; } F(PerfStartProviderEx) { return f_PerfStartProvider(c); } F(PerfStopProvider) { proc_free(P(void, 0)); return 0; } F(PerfSetCounterSetInfo) { return 0; } F(PerfSetCounterRefValue) { return 0; } F(PerfSetULongCounterValue) { return 0; } F(PerfSetULongLongCounterValue) { return 0; } F(PerfIncrementULongCounterValue) { return 0; } F(PerfIncrementULongLongCounterValue) { return 0; } F(PerfDecrementULongCounterValue) { return 0; } F(PerfDecrementULongLongCounterValue) { return 0; } F(PerfDeleteInstance) { proc_free(P(void, 1)); return 0; }
F(PerfCreateInstance) { u8 *p = proc_alloc(32 + 4096, true); if (!p) return fail(c, 14); memcpy(p, P(void, 1), 16); *(u32 *)(p + 16) = 32; *(u32 *)(p + 20) = U32(3); return (u64)p; }
F(GetDynamicTimeZoneInformationEffectiveYears) { return 2; } F(OperationStart) { return 1; } F(OperationEnd) { return 1; } F(CloseThreadWaitChainSession) { return 0; } F(OpenThreadWaitChainSession) { return fail(c, 50); } F(ProcessIdleTasks) { return 0; } F(IsTokenUntrusted) { return 0; } F(CheckForHiberboot) { *P(u8, 0) = 0; return 0; }
F(LsaEnumerateAccountRights) { *P(u64, 2) = 0; *P(u32, 3) = 0; return S_NONAME; } F(LsaQueryInformationPolicy) { return 0xC0000022u; } F(LsaRetrievePrivateData) { return S_NONAME; } F(LsaStorePrivateData) { return 0xC0000022u; } F(LsaAddAccountRights) { return 0xC0000022u; }

// ======== version, powrprof, wtsapi32, userenv, secur32 ========
static u64 ver_find(Cpu *c, bool w) { // thư mục đang có tệp và thư mục nên đặt: tệp dùng chung thì vào System32
    char file[260] = "", app[1024] = "", cur[1024] = "", dst[1024], t[1400]; if (w) { if (P(u16, 1)) w2a(P(u16, 1), -1, file, 260); if (P(u16, 3)) w2a(P(u16, 3), -1, app, 1024); } else { if (P(char, 1)) snprintf(file, 260, "%s", P(char, 1)); if (P(char, 3)) snprintf(app, 1024, "%s", P(char, 3)); }
    snprintf(dst, sizeof dst, "%s", U32(0) & 1 ? "C:\\Windows\\System32" : app); u32 r = 0; const char *at[2] = { dst, app }; struct stat st; for (int i = 0; i < 2 && !*cur; i++) { char h[4200]; snprintf(t, sizeof t, "%s\\%s", at[i], file); if (*at[i] && path_host(t, h, sizeof h) && !stat(h, &st)) snprintf(cur, sizeof cur, "%s", at[i]); } if (*file && strcasecmp(cur, dst)) r |= 1;
    for (int i = 0; i < 2; i++) { const char *s = i ? dst : cur; u32 *n = P(u32, 5 + 2 * i), k = (u32)(w ? a2w(s, -1, NULL, 0) : strlen(s)) + 1; if (!n) continue; if (*n < k) r |= 4; else if (arg(c, 4 + 2 * i)) { if (w) a2w(s, -1, P(u16, 4 + 2 * i), *n); else strcpy(P(char, 4 + 2 * i), s); } *n = k; } return r; }
F(VerFindFileA) { return ver_find(c, false); } F(VerFindFileW) { return ver_find(c, true); }
static u64 ver_install(Cpu *c, bool w) { char v[6][1024] = { "" }, a[2100], b[2100], ha[4200], hb[4200]; for (int i = 1; i < 6; i++) if (arg(c, i)) { if (w) w2a(P(u16, i), -1, v[i], 1024); else snprintf(v[i], 1024, "%s", P(char, i)); } snprintf(a, sizeof a, "%s\\%s", v[3], v[1]); snprintf(b, sizeof b, "%s\\%s", v[4], v[2]); if (P(u32, 7)) *P(u32, 7) = 0; if (!path_host(a, ha, sizeof ha) || access(ha, R_OK)) return 0x10000; if (!path_host(b, hb, sizeof hb)) return 0x2000; return fs_copy(a, b) ? 0x2000 : 0; } // VIFF_CANNOTREADSRC, VIFF_CANNOTCREATE
F(VerInstallFileA) { return ver_install(c, false); } F(VerInstallFileW) { return ver_install(c, true); }
F(DevicePowerOpen) { return 1; } F(DevicePowerClose) { return 1; } F(DevicePowerEnumDevices) { return 0; } F(IsAdminOverrideActive) { return 0; } F(GetPwrDiskSpindownRange) { *P(u32, 0) = 1; *P(u32, 1) = ~0u; return 1; } F(CanUserWritePwrScheme) { return 0; } F(PowerCanRestoreIndividualDefaultPowerScheme) { return 5; } F(PowerIsSettingRangeDefined) { return 0; } F(PowerSettingAccessCheck) { return 5; } F(PowerSettingAccessCheckEx) { return 5; } F(PowerReadSettingAttributes) { return 2; } F(PowerDeleteScheme) { return 5; } F(PowerDuplicateScheme) { return 5; } F(PowerRestoreDefaultPowerSchemes) { return 5; } F(PowerWriteFriendlyName) { return 5; } F(PowerWriteDescription) { return 5; }
static const u8 overlay[16]; F(PowerGetEffectiveOverlayScheme) { memcpy(P(void, 0), overlay, 16); return 0; } F(PowerGetActualOverlayScheme) { memcpy(P(void, 0), overlay, 16); return 0; } F(PowerSetActiveOverlayScheme) { return 0; } F(PowerReapplyActiveScheme) { return 0; }
F(WTSEnumerateSessionsExW) { u64 *p = proc_alloc(64 + 256, true); if (!p) return fail(c, 8); u16 *t = (u16 *)(p + 8); ((u32 *)p)[0] = 1; ((u32 *)p)[1] = 0; ((u32 *)p)[2] = 1; a2w("Console", -1, t, 16); a2w("VIGIL", -1, t + 16, 16); u32 k = 60; K32("GetUserNameW", 0, 0); if (api_address("advapi32", "GetUserNameW")) CALL("advapi32", "GetUserNameW", (u64)(t + 32), (u64)&k); p[2] = (u64)t; p[3] = (u64)(t + 16); p[4] = (u64)(t + 32); p[5] = (u64)(t + 16); *P(u64, 3) = (u64)p; *P(u32, 4) = 1; return 1; }
F(WTSFreeMemoryExW) { proc_free(P(void, 1)); return 1; } F(WTSOpenServerExW) { return 0; } F(WTSEnumerateServersW) { *P(u64, 3) = 0; *P(u32, 4) = 0; return 1; } F(WTSSendMessageW) { u64 r = CALL("user32", "MessageBoxW", 0, arg(c, 4), arg(c, 2), U32(6)); if (P(u32, 8)) *P(u32, 8) = (u32)r; return 1; } F(WTSSendMessageA) { u64 r = CALL("user32", "MessageBoxA", 0, arg(c, 4), arg(c, 2), U32(6)); if (P(u32, 8)) *P(u32, 8) = (u32)r; return 1; }
#define f_WTSFreeMemoryExA f_WTSFreeMemoryExW
#define f_WTSOpenServerExA f_WTSOpenServerExW
#define f_WTSEnumerateServersA f_WTSEnumerateServersW
F(WTSVirtualChannelOpen) { return fail(c, 1); } F(WTSVirtualChannelOpenEx) { return fail(c, 1); } F(WTSVirtualChannelClose) { return fail(c, 6); } F(WTSVirtualChannelRead) { return fail(c, 6); } F(WTSVirtualChannelWrite) { return fail(c, 6); } F(WTSVirtualChannelQuery) { return fail(c, 6); } F(WTSShutdownSystem) { return fail(c, 1314); } F(WTSIsChildSessionsEnabled) { *P(u32, 0) = 0; return 1; } F(WTSGetChildSessionId) { return fail(c, 1168); } F(WTSSetRenderHint) { return 0; } F(QueryUserToken) { return fail(c, 1314); } F(WTSConnectSessionW) { return fail(c, 1314); }
F(EnterCriticalPolicySection) { return 1; } F(LeaveCriticalPolicySection) { return 1; } F(RefreshPolicy) { return 1; } F(RefreshPolicyEx) { return 1; } F(RegisterGPNotification) { return 1; } F(UnregisterGPNotification) { return 1; } F(GetGPOListW) { *P(u64, 5) = 0; return 1; } F(FreeGPOListW) { return 1; } F(GetAppliedGPOListW) { *P(u64, 4) = 0; return 0; } F(WaitForUserPolicyForegroundProcessing) { return 1; } F(WaitForMachinePolicyForegroundProcessing) { return 1; } F(GetAppContainerFolderPath) { return 0x80070490u; }
#define f_GetGPOListA f_GetGPOListW
#define f_FreeGPOListA f_FreeGPOListW
#define f_GetAppliedGPOListA f_GetAppliedGPOListW
// SSPI: engine chưa có gói bảo mật nào (Schannel, NTLM, Kerberos), nên danh sách rỗng và xin gói nào cũng bị từ chối đúng mã
enum { SEC_NOPKG = 0x80090305u, SEC_BADHANDLE = 0x80090301u };
F(EnumerateSecurityPackagesW) { *P(u32, 0) = 0; *P(u64, 1) = (u64)proc_alloc(8, true); return 0; } F(QuerySecurityPackageInfoW) { return SEC_NOPKG; } F(AcquireCredentialsHandleW) { return SEC_NOPKG; } F(InitializeSecurityContextW) { return SEC_BADHANDLE; } F(FreeContextBuffer) { proc_free(P(void, 0)); return 0; }
#define f_EnumerateSecurityPackagesA f_EnumerateSecurityPackagesW
#define f_QuerySecurityPackageInfoA f_QuerySecurityPackageInfoW
#define f_AcquireCredentialsHandleA f_AcquireCredentialsHandleW
#define f_InitializeSecurityContextA f_InitializeSecurityContextW
#define BADH(n) F(n) { return SEC_BADHANDLE; }
BADH(FreeCredentialsHandle) BADH(DeleteSecurityContext) BADH(AcceptSecurityContext) BADH(ApplyControlToken) BADH(CompleteAuthToken) BADH(DecryptMessage) BADH(EncryptMessage) BADH(MakeSignature) BADH(VerifySignature) BADH(ImpersonateSecurityContext) BADH(RevertSecurityContext) BADH(QuerySecurityContextToken) BADH(QueryContextAttributesW) BADH(QueryCredentialsAttributesW) BADH(ExportSecurityContext)
#define f_QueryContextAttributesA f_QueryContextAttributesW
#define f_QueryCredentialsAttributesA f_QueryCredentialsAttributesW
#define f_SealMessage f_EncryptMessage
#define f_UnsealMessage f_DecryptMessage
static u64 sec_table(bool w) { static u64 t[2][28]; static const char *const n[] = { "EnumerateSecurityPackages*", "QueryCredentialsAttributes*", "AcquireCredentialsHandle*", "FreeCredentialsHandle", NULL, "InitializeSecurityContext*", "AcceptSecurityContext", "CompleteAuthToken", "DeleteSecurityContext", "ApplyControlToken", "QueryContextAttributes*", "ImpersonateSecurityContext", "RevertSecurityContext", "MakeSignature", "VerifySignature", "FreeContextBuffer", "QuerySecurityPackageInfo*", NULL, NULL, "ExportSecurityContext", NULL, NULL, NULL, "QuerySecurityContextToken", "EncryptMessage", "DecryptMessage" };
    u64 *o = t[w]; if (!o[0]) { for (int i = 0; i < 26; i++) if (n[i]) { char b[64]; snprintf(b, sizeof b, "%s", n[i]); size_t k = strlen(b); if (b[k - 1] == '*') b[k - 1] = w ? 'W' : 'A'; o[i + 1] = api_address("secur32", b); } o[0] = 4; } return (u64)o; } // dwVersion rồi các con trỏ hàm
F(InitSecurityInterfaceA) { return sec_table(false); } F(InitSecurityInterfaceW) { return sec_table(true); }
F(LsaConnectUntrusted) { *P(u64, 0) = 0x5EC; return 0; } F(LsaDeregisterLogonProcess) { return 0; } F(LsaLookupAuthenticationPackage) { return 0xC00000FEu; } F(LsaFreeReturnBuffer) { proc_free(P(void, 0)); return 0; } F(LsaEnumerateLogonSessions) { u64 *p = proc_alloc(8, true); *p = 0x3e7; *P(u32, 0) = 1; *P(u64, 1) = (u64)p; return 0; }

// ======== iphlpapi: đổi qua lại giữa số, tên và GUID của card mạng ========
static u32 luid_index(const u64 *l) { return (u32)(*l >> 24 & 0xffffff); } static u64 make_luid(u32 i) { char n[IF_NAMESIZE] = ""; if_indextoname(i, n); return (u64)(!strncmp(n, "lo", 2) ? 24 : !strncmp(n, "wl", 2) ? 71 : 6) << 48 | (u64)i << 24; }
F(ConvertIpv4MaskToLength) { u32 m = ntohl(U32(0)); u32 k = m ? (u32)__builtin_clz(~m | (m == ~0u)) : 0; if (m == ~0u) k = 32; if (k < 32 && m << k) return 87; *P(u8, 1) = (u8)k; return 0; } F(ConvertLengthToIpv4Mask) { u32 k = U32(0); if (k > 32) return 87; *P(u32, 1) = htonl(k ? ~0u << (32 - k) : 0); return 0; }
F(ConvertInterfaceLuidToNameA) { char n[IF_NAMESIZE]; if (!if_indextoname(luid_index(P(u64, 0)), n)) return 87; if (arg(c, 2) <= strlen(n)) return 122; strcpy(P(char, 1), n); return 0; } F(ConvertInterfaceLuidToNameW) { char n[IF_NAMESIZE]; if (!if_indextoname(luid_index(P(u64, 0)), n)) return 87; if (arg(c, 2) <= strlen(n)) return 122; a2w(n, -1, P(u16, 1), arg(c, 2)); return 0; } F(ConvertInterfaceLuidToAlias) { return f_ConvertInterfaceLuidToNameW(c); }
F(ConvertInterfaceNameToLuidA) { u32 i = if_nametoindex(P(char, 0)); if (!i) return 123; *P(u64, 1) = make_luid(i); return 0; } F(ConvertInterfaceNameToLuidW) { char n[256]; w2a(P(u16, 0), -1, n, sizeof n); u32 i = if_nametoindex(n); if (!i) return 123; *P(u64, 1) = make_luid(i); return 0; } F(ConvertInterfaceAliasToLuid) { return f_ConvertInterfaceNameToLuidW(c); }
F(ConvertInterfaceLuidToGuid) { u32 i = luid_index(P(u64, 0)); char n[IF_NAMESIZE]; if (!if_indextoname(i, n)) return 87; *P(Guid, 1) = (Guid){ 0x56494700 + i, 0x4e45, 0x4943, { 0x80, 0, 0, 0, 0, 0, 0, (u8)i } }; return 0; } F(ConvertInterfaceGuidToLuid) { u32 i = P(Guid, 0)->a - 0x56494700; char n[IF_NAMESIZE]; if (!if_indextoname(i, n)) return 87; *P(u64, 1) = make_luid(i); return 0; }
F(ConvertGuidToStringA) { Guid *g = P(Guid, 0); if (U32(2) < 39) return 122; sprintf(P(char, 1), "{%08X-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X}", g->a, g->b, g->c, g->d[0], g->d[1], g->d[2], g->d[3], g->d[4], g->d[5], g->d[6], g->d[7]); return 0; } F(ConvertGuidToStringW) { char t[40]; if (U32(2) < 39) return 122; f_ConvertGuidToStringA(&(Cpu){ .r = { [RCX] = arg(c, 0), [RDX] = (u64)t, [R8] = 40 } }); a2w(t, -1, P(u16, 1), 39); return 0; }
static u64 guid_in(const char *s, Guid *g) { u32 v[11]; if (sscanf(s, "{%8x-%4x-%4x-%2x%2x-%2x%2x%2x%2x%2x%2x}", v, v + 1, v + 2, v + 3, v + 4, v + 5, v + 6, v + 7, v + 8, v + 9, v + 10) != 11) return 87; *g = (Guid){ v[0], (u16)v[1], (u16)v[2], { 0 } }; for (int i = 0; i < 8; i++) g->d[i] = (u8)v[3 + i]; return 0; } F(ConvertStringToGuidA) { return guid_in(P(char, 0), P(Guid, 1)); } F(ConvertStringToGuidW) { char t[64]; w2a(P(u16, 0), -1, t, sizeof t); return guid_in(t, P(Guid, 1)); }
F(GetAdapterIndex) { char n[256]; w2a(P(u16, 0), -1, n, sizeof n); char *s = strrchr(n, '_'); u32 i = if_nametoindex(s ? s + 1 : n); if (!i) return 1168; *P(u32, 1) = i; return 0; } F(GetFriendlyIfIndex) { return U32(0) & 0xffffff; } F(FreeMibTable) { proc_free(P(void, 0)); return 0; }
F(InitializeUnicastIpAddressEntry) { u8 *o = P(u8, 0); memset(o, 0, 80); *(u32 *)(o + 44) = *(u32 *)(o + 48) = ~0u; o[60 - 8] = 255; return 0; } F(InitializeIpForwardEntry) { memset(P(void, 0), 0, 104); return 0; } F(InitializeIpInterfaceEntry) { memset(P(void, 0), 0, 168); return 0; }
F(GetDefaultCompartmentId) { return 1; } F(GetCurrentThreadCompartmentId) { return 1; } F(GetSessionCompartmentId) { return 1; } F(SetCurrentThreadCompartmentId) { return U32(0) == 1 ? 0 : 87; } F(GetTeredoPort) { return 1168; } F(GetNetworkConnectivityHint) { u32 *o = P(u32, 0); o[0] = 3; o[1] = 1; o[2] = 0; return 0; } // có mạng, không tính tiền
F(CreatePersistentTcpPortReservation) { return 5; } F(CreateUnicastIpAddressEntry) { return 5; } F(DeleteUnicastIpAddressEntry) { return 5; } F(CreateIpForwardEntry2) { return 5; } F(DeleteIpForwardEntry2) { return 5; } F(AddIPAddress) { return 5; } F(DeleteIPAddress) { return 5; } F(EnableRouter) { return 5; } F(FlushIpNetTable) { return 5; } F(GetPerTcpConnectionEStats) { return 50; } F(SetPerTcpConnectionEStats) { return 5; }
F(GetIpErrorString) { static const char s[] = "General failure."; u32 *n = P(u32, 2), k = sizeof s; if (*n < k * 2) { *n = k * 2; return 122; } a2w(s, -1, P(u16, 1), k); *n = k * 2; return 0; }

// ======== winhttp, wininet ========
static u64 http_time(Cpu *c, u32 room, bool w) { static const char *const d[] = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" }, *const m[] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" }; u16 *t = P(u16, 0); char b[64]; if (t[1] - 1u > 11 || t[2] > 6) return fail(c, 87); snprintf(b, sizeof b, "%s, %02u %s %u %02u:%02u:%02u GMT", d[t[2]], t[3], m[t[1] - 1], t[0], t[4], t[5], t[6]); u64 out = room ? arg(c, 2) : arg(c, 1); if (room && room < 30 * (w ? 2u : 1u)) return fail(c, 122); if (w) a2w(b, -1, (u16 *)out, 31); else strcpy((char *)out, b); return 1; }
static u64 http_parse(Cpu *c, const char *s) { static const char m[] = "JanFebMarAprMayJunJulAugSepOctNovDec"; char mon[4] = "", wd[16] = ""; u32 v[5] = { 0 }; u16 *o = P(u16, 1); if (sscanf(s, "%15[A-Za-z], %u%*1[ -]%3s%*1[ -]%u %u:%u:%u", wd, v, mon, v + 1, v + 2, v + 3, v + 4) < 7) return fail(c, 87); const char *p = strstr(m, mon); if (!p || strlen(mon) != 3) return fail(c, 87); if (v[1] < 100) v[1] += v[1] < 70 ? 2000 : 1900; u64 ft; u16 t[8] = { (u16)v[1], (u16)((p - m) / 3 + 1), 0, (u16)v[0], (u16)v[2], (u16)v[3], (u16)v[4], 0 }; if (!K32("SystemTimeToFileTime", (u64)t, (u64)&ft)) return 0; K32("FileTimeToSystemTime", (u64)&ft, (u64)o); return 1; }
F(WinHttpTimeFromSystemTime) { return http_time(c, 0, true); } F(InternetTimeFromSystemTimeW) { return http_time(c, U32(3), true); } F(InternetTimeFromSystemTimeA) { return http_time(c, U32(3), false); } F(InternetTimeToSystemTimeA) { return http_parse(c, P(char, 0)); } F(InternetTimeToSystemTimeW) { char t[96]; w2a(P(u16, 0), -1, t, sizeof t); return http_parse(c, t); }
#define f_WinHttpTimeToSystemTime f_InternetTimeToSystemTimeW
#define f_InternetTimeFromSystemTime f_InternetTimeFromSystemTimeA
#define f_InternetTimeToSystemTime f_InternetTimeToSystemTimeA
F(WinHttpGetProxyForUrlEx) { return 12180; } F(WinHttpGetProxyResult) { return 12180; } F(WinHttpFreeProxyResult) { return 0; } F(WinHttpResetAutoProxy) { return 0; } F(WinHttpWebSocketSend) { return 6; } F(WinHttpWebSocketReceive) { return 6; } F(WinHttpWebSocketShutdown) { return 6; } F(WinHttpWebSocketClose) { return 6; } F(WinHttpWebSocketQueryCloseStatus) { return 6; } // chưa có WebSocket: không có handle nào hợp lệ
F(InternetCombineUrlW) { u32 r = (u32)CALL("shlwapi", "UrlCombineW", arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3), U32(4)); return r ? fail(c, r == 0x80004003u ? 122 : 12005) : 1; } F(InternetCombineUrlA) { u32 r = (u32)CALL("shlwapi", "UrlCombineA", arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3), U32(4)); return r ? fail(c, r == 0x80004003u ? 122 : 12005) : 1; }
SAME(InternetCreateUrlW, "winhttp", WinHttpCreateUrl, 4) SAME2(InternetGetCookieEx, "wininet", InternetGetCookie, 4) SAME2(InternetSetOptionEx, "wininet", InternetSetOption, 4) F(InternetSetCookieExW) { return CALL("wininet", "InternetSetCookieW", arg(c, 0), arg(c, 1), arg(c, 2)) ? 5 : 0; } F(InternetSetCookieExA) { return CALL("wininet", "InternetSetCookieA", arg(c, 0), arg(c, 1), arg(c, 2)) ? 5 : 0; }
F(InternetConfirmZoneCrossing) { return 0; } F(InternetAutodial) { return 1; } F(InternetAutodialHangup) { return 1; } F(InternetGoOnline) { return 1; } F(InternetGoOnlineA) { return 1; } F(InternetGoOnlineW) { return 1; } F(InternetSetFilePointer) { fail(c, 12150); return ~0u; } F(InternetGetPerSiteCookieDecisionW) { return 0; } F(InternetSetPerSiteCookieDecisionW) { return 1; } F(InternetLockRequestFile) { return fail(c, 6); } F(InternetUnlockRequestFile) { return fail(c, 6); } F(InternetGetSecurityInfoByURLW) { return fail(c, 12175); }
#define f_InternetConfirmZoneCrossingA f_InternetConfirmZoneCrossing
#define f_InternetConfirmZoneCrossingW f_InternetConfirmZoneCrossing
#define NOCACHE(n) F(n) { return fail(c, 2); } // kho tạm của wininet luôn rỗng: không tệp nào được cất
NOCACHE(GetUrlCacheEntryInfoExW) NOCACHE(RetrieveUrlCacheEntryFileW) NOCACHE(RetrieveUrlCacheEntryStreamW) NOCACHE(SetUrlCacheEntryInfoW) NOCACHE(SetUrlCacheEntryGroupW) NOCACHE(UnlockUrlCacheEntryFileW) NOCACHE(ReadUrlCacheEntryStream) NOCACHE(UnlockUrlCacheEntryStream) NOCACHE(FindFirstUrlCacheGroup) NOCACHE(FindFirstUrlCacheEntryExW) NOCACHE(CreateUrlCacheEntryW) NOCACHE(CommitUrlCacheEntryW) NOCACHE(GetUrlCacheGroupAttributeW) NOCACHE(DeleteUrlCacheGroup)
#define f_GetUrlCacheEntryInfoExA f_GetUrlCacheEntryInfoExW
#define f_RetrieveUrlCacheEntryFileA f_RetrieveUrlCacheEntryFileW
#define f_RetrieveUrlCacheEntryStreamA f_RetrieveUrlCacheEntryStreamW
#define f_SetUrlCacheEntryInfoA f_SetUrlCacheEntryInfoW
#define f_UnlockUrlCacheEntryFileA f_UnlockUrlCacheEntryFileW
#define f_UnlockUrlCacheEntryFile f_UnlockUrlCacheEntryFileW
#define f_FindFirstUrlCacheEntryExA f_FindFirstUrlCacheEntryExW
#define f_CreateUrlCacheEntryA f_CreateUrlCacheEntryW
#define f_CommitUrlCacheEntryA f_CommitUrlCacheEntryW
F(IsUrlCacheEntryExpiredW) { return 1; } F(CreateUrlCacheGroup) { return 0; } F(FreeUrlCacheSpaceW) { return 1; }
#define f_IsUrlCacheEntryExpiredA f_IsUrlCacheEntryExpiredW
#define f_FreeUrlCacheSpaceA f_FreeUrlCacheSpaceW
#define FTP(n) F(n##W) { return fail(c, 12018); } // INCORRECT_HANDLE_TYPE: engine không mở phiên FTP nên không handle nào thuộc loại đó
FTP(FtpCreateDirectory) FTP(FtpDeleteFile) FTP(FtpFindFirstFile) FTP(FtpGetCurrentDirectory) FTP(FtpRemoveDirectory) FTP(FtpRenameFile) FTP(FtpSetCurrentDirectory) FTP(FtpCommand) FTP(InternetFindNextFile)
#define f_FtpCreateDirectoryA f_FtpCreateDirectoryW
#define f_FtpDeleteFileA f_FtpDeleteFileW
#define f_FtpFindFirstFileA f_FtpFindFirstFileW
#define f_FtpGetCurrentDirectoryA f_FtpGetCurrentDirectoryW
#define f_FtpRemoveDirectoryA f_FtpRemoveDirectoryW
#define f_FtpRenameFileA f_FtpRenameFileW
#define f_FtpSetCurrentDirectoryA f_FtpSetCurrentDirectoryW
#define f_FtpCommandA f_FtpCommandW
#define f_InternetFindNextFileA f_InternetFindNextFileW

// ======== crypt32, ncrypt ========
typedef struct { u32 n, pad; u8 *p; } Blob;
static bool blob_eq(const Blob *a, const Blob *b) { return a->n == b->n && !memcmp(a->p, b->p, a->n); }
F(CryptMemAlloc) { return (u64)proc_alloc(U32(0), false); } F(CryptMemRealloc) { return (u64)(arg(c, 0) ? proc_realloc(P(void, 0), U32(1)) : proc_alloc(U32(1), false)); } F(CryptMemFree) { proc_free(P(void, 0)); return 0; }
F(CertCompareCertificateName) { return blob_eq(P(Blob, 1), P(Blob, 2)); } F(CertCompareIntegerBlob) { Blob *a = P(Blob, 0), *b = P(Blob, 1); u32 n = a->n, m = b->n; while (n > 1 && !a->p[n - 1] && a->p[n - 2] < 128) n--; while (m > 1 && !b->p[m - 1] && b->p[m - 2] < 128) m--; return n == m && !memcmp(a->p, b->p, n); } // số nguyên nhỏ trước, bỏ byte đệm ở cuối
typedef struct { u32 ver, p0; Blob serial; u64 alg; Blob algp, issuer; u64 from, to; Blob subject; u64 kalg; Blob kparam; Blob key; u32 unused, p1; } CertInfo; // CERT_INFO, tới hết khóa công khai
F(CertCompareCertificate) { CertInfo *a = P(CertInfo, 1), *b = P(CertInfo, 2); return blob_eq(&a->issuer, &b->issuer) && blob_eq(&a->serial, &b->serial); } F(CertComparePublicKeyInfo) { u8 *a = P(u8, 1), *b = P(u8, 2); return !strcmp(*(char **)a, *(char **)b) && blob_eq((Blob *)(a + 24), (Blob *)(b + 24)); }
F(CertFindExtension) { u8 *e = P(u8, 2); for (u32 i = 0; i < U32(1); i++, e += 32) if (!strcmp(*(char **)e, P(char, 0))) return (u64)e; return 0; } F(CertFindAttribute) { u8 *e = P(u8, 2); for (u32 i = 0; i < U32(1); i++, e += 24) if (!strcmp(*(char **)e, P(char, 0))) return (u64)e; return 0; } F(CertFindRDNAttr) { u64 *n = P(u64, 1); u8 *r = (u8 *)n[1]; for (u32 i = 0; i < (u32)n[0]; i++, r += 16) { u8 *a = *(u8 **)(r + 8); for (u32 k = 0; k < *(u32 *)r; k++, a += 32) if (!strcmp(*(char **)a, P(char, 0))) return (u64)a; } return 0; }
F(CertVerifyTimeValidity) { u64 t = P(u64, 0) ? *P(u64, 0) : filetime(); CertInfo *i = P(CertInfo, 1); return t < i->from ? ~0u : t > i->to ? 1 : 0; } F(CertVerifyValidityNesting) { CertInfo *a = P(CertInfo, 0), *b = P(CertInfo, 1); return a->from >= b->from && a->to <= b->to; }
F(CertCreateCertificateChainEngine) { *P(u64, 1) = (u64)proc_alloc(16, true); return 1; } F(CertFreeCertificateChainEngine) { if (arg(c, 0) > 2) proc_free(P(void, 0)); return 0; } F(CertResyncCertificateChainEngine) { return 1; } F(CertEnumSystemStoreLocation) { return 1; } F(CertIsWeakHash) { return 0; }
static const struct { u32 id; const char *oid, *name; u32 group; } oids[] = { { 0x8003, "1.2.840.113549.2.5", "md5", 1 }, { 0x8004, "1.3.14.3.2.26", "sha1", 1 }, { 0x800c, "2.16.840.1.101.3.4.2.1", "sha256", 1 }, { 0x800d, "2.16.840.1.101.3.4.2.2", "sha384", 1 }, { 0x800e, "2.16.840.1.101.3.4.2.3", "sha512", 1 }, { 0xa400, "1.2.840.113549.1.1.1", "RSA", 3 }, { 0x2400, "1.2.840.113549.1.1.1", "RSA_SIGN", 3 }, { 0x2203, "1.2.840.10045.4.1", "sha1ECDSA", 4 }, { 0x6610, "2.16.840.1.101.3.4.1.42", "aes256", 2 }, { 0x660e, "2.16.840.1.101.3.4.1.2", "aes128", 2 }, { 0x660f, "2.16.840.1.101.3.4.1.22", "aes192", 2 }, { 0x6603, "1.2.840.113549.3.7", "3des", 2 }, { 0x8004, "1.2.840.113549.1.1.5", "sha1RSA", 4 }, { 0x800c, "1.2.840.113549.1.1.11", "sha256RSA", 4 },
    { 0x8004, "1.3.14.3.2.29", "sha1RSA", 4 }, { 0x8003, "1.2.840.113549.1.1.4", "md5RSA", 4 }, { 0x8001, "1.2.840.113549.1.1.2", "md2RSA", 4 }, { 0x800d, "1.2.840.113549.1.1.12", "sha384RSA", 4 }, { 0x800e, "1.2.840.113549.1.1.13", "sha512RSA", 4 }, { 0x2200, "1.2.840.10040.4.1", "DSA", 3 }, { 0x2200, "1.2.840.10040.4.3", "sha1DSA", 4 }, { 0xffffffff, "1.2.840.10045.2.1", "ECC", 3 }, { 0xffffffff, "1.2.840.10045.4.3.2", "sha256ECDSA", 4 }, { 0xffffffff, "1.2.840.10045.4.3.3", "sha384ECDSA", 4 }, { 0xffffffff, "1.2.840.10045.4.3.4", "sha512ECDSA", 4 }, { 0x6601, "1.3.14.3.2.7", "des", 2 }, { 0x6602, "1.2.840.113549.3.2", "rc2", 2 }, { 0x6801, "1.2.840.113549.3.4", "rc4", 2 }, { 0xffffffff, "2.5.4.3", "CN", 5 }, { 0xffffffff, "2.5.4.4", "SN", 5 }, { 0xffffffff, "2.5.4.5", "SERIALNUMBER", 5 }, { 0xffffffff, "2.5.4.6", "C", 5 }, { 0xffffffff, "2.5.4.7", "L", 5 }, { 0xffffffff, "2.5.4.8", "S", 5 }, { 0xffffffff, "2.5.4.9", "STREET", 5 }, { 0xffffffff, "2.5.4.10", "O", 5 }, { 0xffffffff, "2.5.4.11", "OU", 5 }, { 0xffffffff, "2.5.4.12", "T", 5 }, { 0xffffffff, "2.5.4.42", "G", 5 }, { 0xffffffff, "2.5.4.43", "I", 5 }, { 0xffffffff, "1.2.840.113549.1.9.1", "E", 5 }, { 0xffffffff, "0.9.2342.19200300.100.1.25", "DC", 5 }, { 0xffffffff, "2.5.29.14", "Subject Key Identifier", 6 }, { 0xffffffff, "2.5.29.15", "Key Usage", 6 }, { 0xffffffff, "2.5.29.17", "Subject Alternative Name", 6 }, { 0xffffffff, "2.5.29.18", "Issuer Alternative Name", 6 }, { 0xffffffff, "2.5.29.19", "Basic Constraints", 6 }, { 0xffffffff, "2.5.29.31", "CRL Distribution Points", 6 }, { 0xffffffff, "2.5.29.32", "Certificate Policies", 6 }, { 0xffffffff, "2.5.29.35", "Authority Key Identifier", 6 }, { 0xffffffff, "2.5.29.37", "Enhanced Key Usage", 6 }, { 0xffffffff, "1.3.6.1.5.5.7.1.1", "Authority Information Access", 6 }, { 0xffffffff, "2.16.840.1.113730.1.1", "Netscape Cert Type", 6 }, { 0xffffffff, "1.3.6.1.5.5.7.3.1", "Server Authentication", 7 }, { 0xffffffff, "1.3.6.1.5.5.7.3.2", "Client Authentication", 7 }, { 0xffffffff, "1.3.6.1.5.5.7.3.3", "Code Signing", 7 }, { 0xffffffff, "1.3.6.1.5.5.7.3.4", "Secure Email", 7 }, { 0xffffffff, "1.3.6.1.5.5.7.3.8", "Time Stamping", 7 } }; // 0xffffffff: không có ALG_ID
enum { OIDS = sizeof oids / sizeof *oids };
F(CertAlgIdToOID) { for (int i = 0; i < OIDS; i++) if (oids[i].id == U32(0) && U32(0) != ~0u) return (u64)oids[i].oid; return 0; } F(CertOIDToAlgId) { for (int i = 0; i < OIDS && P(char, 0); i++) if (!strcmp(oids[i].oid, P(char, 0))) return oids[i].id == ~0u ? 0 : oids[i].id; return 0; }
F(CryptFindOIDInfo) { static u8 out[OIDS][56]; static u16 names[OIDS][32]; for (int i = 0; i < OIDS; i++) { char t[64] = ""; if (U32(0) == 2) w2a(P(u16, 1), -1, t, sizeof t); bool hit = U32(0) == 1 ? !strcmp(P(char, 1), oids[i].oid) : U32(0) == 2 ? !strcasecmp(t, oids[i].name) : U32(0) == 3 && *P(u32, 1) == oids[i].id; if (!hit || (U32(2) & 0xffff && (U32(2) & 0xffff) != oids[i].group)) continue; a2w(oids[i].name, -1, names[i], 32); *(u32 *)out[i] = 56; *(u64 *)(out[i] + 8) = (u64)oids[i].oid; *(u64 *)(out[i] + 16) = (u64)names[i]; *(u32 *)(out[i] + 24) = oids[i].group; *(u32 *)(out[i] + 28) = oids[i].id == ~0u ? 0 : oids[i].id; return (u64)out[i]; } return 0; }
F(CertGetPublicKeyLength) { Blob *k = (Blob *)(P(u8, 1) + 24); u8 *p = k->p; if (k->n < 9 || p[0] != 0x30) return k->n > 1 && p[0] == 4 ? (k->n - 1) / 2 * 8 : 0; u32 at = p[1] & 0x80 ? 2 + (p[1] & 127) : 2; if (at + 4 > k->n || p[at] != 2) return 0; u32 n = p[at + 1]; if (n & 0x80) { u32 m = n & 127; n = 0; if (at + 2 + m > k->n) return 0; for (u32 i = 0; i < m; i++) n = n << 8 | p[at + 2 + i]; at += m; } if (at + 2 < k->n && !p[at + 2]) n--; return n * 8; } // DER: SEQUENCE { INTEGER n, INTEGER e }
// Process-local OID callbacks belong to the guest, never call them as host functions.
typedef struct OidEntry {
    struct OidEntry *next;
    u64 id, fn;
    u32 encoding, refs;
} OidEntry;
typedef struct OidSet {
    struct OidSet *next;
    OidEntry *entries;
    char name[];
} OidSet;
static pthread_mutex_t oid_lock = PTHREAD_MUTEX_INITIALIZER;
static OidSet *oid_sets;
static OidSet *oid_set(const char *name) {
    for (OidSet *s = oid_sets; s; s = s->next)
        if (!strcasecmp(s->name, name)) return s;
    OidSet *s = calloc(1, sizeof(*s) + strlen(name) + 1);
    if (s) { strcpy(s->name, name); s->next = oid_sets; oid_sets = s; }
    return s;
}
F(CryptInitOIDFunctionSet) {
    const char *name = (const char *)arg(c, 0);
    if (!name || !*name) return fail(c, 87);
    pthread_mutex_lock(&oid_lock);
    OidSet *s = oid_set(name);
    pthread_mutex_unlock(&oid_lock);
    return s ? (u64)s : fail(c, 8);
}
F(CryptInstallOIDFunctionAddress) {
    const char *name = (const char *)arg(c, 2);
    const u64 *pairs = (const u64 *)arg(c, 4);
    u32 n = (u32)arg(c, 3), flags = (u32)arg(c, 5);
    if (!name || !*name || !pairs || !n || n > 4096 || flags > 1) return fail(c, 87);
    for (u32 i = 0; i < n; i++) if (!pairs[i*2] || !pairs[i*2+1]) return fail(c, 87);
    OidEntry *list = calloc(n, sizeof(*list));
    if (!list) return fail(c, 8);
    u32 i = 0;
    for (; i < n; i++) {
        u64 key = pairs[i*2];
        list[i].id = key <= 65535 ? key : (u64)strdup((const char *)key);
        if (!list[i].id) break;
        list[i].fn = pairs[i*2+1];
        list[i].encoding = (u32)arg(c, 1);
        if (i) list[i-1].next = list+i;
    }
    pthread_mutex_lock(&oid_lock);
    OidSet *s = i == n ? oid_set(name) : NULL;
    if (s) {
        OidEntry **at = &s->entries;
        if (!flags) while (*at) at = &(*at)->next;
        list[n-1].next = *at;
        *at = list;
    }
    pthread_mutex_unlock(&oid_lock);
    if (s) return 1;
    while (i) { i--; if (list[i].id > 65535) free((void *)list[i].id); }
    free(list);
    return fail(c, 8);
}
F(CryptGetOIDFunctionAddress) {
    u64 key = arg(c, 2), *fn = (u64 *)arg(c, 4), *ref = (u64 *)arg(c, 5);
    if (!key || !fn || !ref) return fail(c, 87);
    *fn = *ref = 0;
    pthread_mutex_lock(&oid_lock);
    OidSet *s = oid_sets;
    while (s && (u64)s != arg(c, 0)) s = s->next;
    for (OidEntry *e = s ? s->entries : NULL; e; e = e->next) {
        if (e->encoding != (u32)arg(c, 1)) continue;
        if (key == e->id || (key > 65535 && e->id > 65535 && !strcmp((char *)key, (char *)e->id))) {
            *fn = e->fn; *ref = (u64)e; e->refs++; break;
        }
    }
    pthread_mutex_unlock(&oid_lock);
    return *fn ? 1 : fail(c, s ? 2 : 6);
}
F(CryptFreeOIDFunctionAddress) {
    pthread_mutex_lock(&oid_lock);
    for (OidSet *s = oid_sets; s; s = s->next)
        for (OidEntry *e = s->entries; e; e = e->next)
            if ((u64)e == arg(c, 0) && e->refs) {
                e->refs--; pthread_mutex_unlock(&oid_lock); return 1;
            }
    pthread_mutex_unlock(&oid_lock);
    return fail(c, 6);
}
F(CryptRegisterOIDFunction) { return 1; } F(CryptUnregisterOIDFunction) { return 1; } F(CryptEnumOIDInfo) { return 1; } F(CertFindCTLInStore) { return fail(c, 0x80092004u); } F(CertEnumCTLsInStore) { return fail(c, 0x80092004u); } F(CertFindCRLInStore) { return fail(c, 0x80092004u); } F(CertFreeCRLContext) { return 1; } F(CertFreeCTLContext) { return 1; }
enum { NTE_NOPROV = 0x80090030u, NTE_NOKEY = 0x80090016u, NTE_BADH = 0x80090026u, NTE_NOSUP = 0x80090029u };
F(NCryptOpenStorageProvider) { char n[128] = "Microsoft Software Key Storage Provider"; if (P(u16, 1)) w2a(P(u16, 1), -1, n, sizeof n); if (strcmp(n, "Microsoft Software Key Storage Provider")) return NTE_NOPROV; u32 *p = proc_alloc(16, true); p[0] = 0x4E435256; *P(u64, 0) = (u64)p; return 0; } // không có TPM, không có thẻ thông minh
F(NCryptFreeObject) { u32 *p = P(u32, 0); if (!p || p[0] != 0x4E435256) return NTE_BADH; p[0] = 0; proc_free(p); return 0; } F(NCryptOpenKey) { return NTE_NOKEY; } F(NCryptCreatePersistedKey) { return NTE_NOSUP; } F(NCryptIsKeyHandle) { return 0; } F(NCryptFreeBuffer) { proc_free(P(void, 0)); return 0; } F(NCryptIsAlgSupported) { return NTE_NOSUP; } F(NCryptEnumKeys) { return 0x8009002Au; } F(NCryptImportKey) { return NTE_NOSUP; } F(NCryptGetProperty) { return NTE_NOSUP; } F(NCryptSetProperty) { return NTE_NOSUP; } F(NCryptDeleteKey) { return NTE_BADH; } F(NCryptFinalizeKey) { return NTE_BADH; } F(NCryptSignHash) { return NTE_BADH; } F(NCryptVerifySignature) { return NTE_BADH; } F(NCryptExportKey) { return NTE_BADH; } F(NCryptEncrypt) { return NTE_BADH; } F(NCryptDecrypt) { return NTE_BADH; } F(NCryptSecretAgreement) { return NTE_BADH; } F(NCryptDeriveKey) { return NTE_BADH; }
F(NCryptEnumStorageProviders) { u8 *p = proc_alloc(200, true); u16 *n = (u16 *)(p + 16); a2w("Microsoft Software Key Storage Provider", -1, n, 60); *(u64 *)p = (u64)n; *(u64 *)(p + 8) = (u64)(n + 60); *P(u32, 0) = 1; *P(u64, 1) = (u64)p; return 0; }

// ======== dbghelp ========
F(ImageRvaToSection) { return CALL("ntdll", "RtlImageRvaToSection", arg(c, 0), arg(c, 1), U32(2)); } F(ImageRvaToVa) { u64 s = CALL("ntdll", "RtlImageRvaToSection", arg(c, 0), arg(c, 1), U32(2)); return s ? arg(c, 1) + U32(2) - *(u32 *)(s + 12) + *(u32 *)(s + 20) : 0; }
F(GetTimestampForLoadedLibrary) { u8 *b = P(u8, 0); return *(u32 *)(b + *(u32 *)(b + 60) + 8); } F(ImagehlpApiVersion) { static const u16 v[4] = { 4, 0, 12, 0 }; return (u64)v; } F(ImagehlpApiVersionEx) { return f_ImagehlpApiVersion(c); }
static u64 each_module(Cpu *c, bool w, bool size) { for (Module *m = modules; m; m = m->next) { u16 t[1024]; a2w(size ? m->path : m->name, -1, t, 1024); u64 n = w ? (u64)t : (u64)(size ? m->path : m->name); u64 fn = arg(c, 1), ctx = arg(c, 2); if (!(u32)(size ? guest_call(c, fn, 4, (u64[]){ n, m->base, (u32)m->size, ctx }) : guest_call(c, fn, 3, (u64[]){ n, m->base, ctx }))) break; } return 1; }
F(EnumerateLoadedModules) { return each_module(c, false, true); } F(EnumerateLoadedModulesEx) { return each_module(c, false, true); } F(EnumerateLoadedModulesExW) { return each_module(c, true, true); } F(EnumerateLoadedModulesW64) { return each_module(c, true, true); } F(SymEnumerateModules64) { return each_module(c, false, false); } F(SymEnumerateModulesW64) { return each_module(c, true, false); }
#define f_SymEnumerateModules f_SymEnumerateModules64
SAME(StackWalk, "dbghelp", StackWalk64, 9) SAME(StackWalkEx, "dbghelp", StackWalk64, 9) SAME(SymFunctionTableAccess, "dbghelp", SymFunctionTableAccess64, 2) SAME(SymGetModuleBase, "dbghelp", SymGetModuleBase64, 2) SAME(SymGetSymFromAddr, "dbghelp", SymGetSymFromAddr64, 4) SAME(SymGetLineFromAddr, "dbghelp", SymGetLineFromAddr64, 4) SAME(SymLoadModule, "dbghelp", SymLoadModule64, 6) SAME(SymEnumSymbolsEx, "dbghelp", SymEnumSymbols, 5)
F(SymRegisterCallback64) { return 1; } F(SymRegisterFunctionEntryCallback64) { return 1; } F(SymSetContext) { return 1; } F(SymSetParentWindow) { return 1; } F(SymSetScopeFromAddr) { return 1; } F(SymSetHomeDirectoryW) { return 0; } F(SymGetSearchPathW) { if (U32(2)) *P(u16, 1) = 0; return 1; } F(SymGetSearchPath) { if (U32(2)) *P(u8, 1) = 0; return 1; } F(SymAddSymbol) { return fail(c, 50); } F(SymGetTypeInfo) { return fail(c, 1168); } F(SymEnumTypes) { return 1; } F(SymEnumLines) { return 1; } F(SymEnumSourceFiles) { return 1; } F(SymSearch) { return 1; } F(SymGetLineNext64) { return 0; } F(SymGetLinePrev64) { return 0; } F(SymFindFileInPath) { return fail(c, 2); } F(SymFindFileInPathW) { return fail(c, 2); }
#define f_SymRegisterCallbackW64 f_SymRegisterCallback64
#define f_SymRegisterCallback f_SymRegisterCallback64
#define f_SymEnumTypesW f_SymEnumTypes
#define f_SymEnumLinesW f_SymEnumLines
#define f_SymEnumSourceFilesW f_SymEnumSourceFiles
#define f_SymSearchW f_SymSearch

// ======== bảng ========
#define T(dll, n) { dll, #n, f_##n, NULL },
const Api api_nhan[] = {
        T("kernel32", ActivateActCtxWorker) T("kernel32", AddRefActCtxWorker) T("kernel32", AddSecureMemoryCacheCallback) T("kernel32", BuildCommDCBAndTimeoutsA) T("kernel32", BuildCommDCBAndTimeoutsW)
    T("kernel32", CancelTimerQueueTimer) T("kernel32", CeipIsOptedIn) T("kernel32", CheckElevationEnabled) T("kernel32", CheckTokenCapability) T("kernel32", CloseConsoleHandle)
    T("kernel32", CopyFileTransactedA) T("kernel32", CopyFileTransactedW) T("kernel32", CopyLZFile) T("kernel32", CreateActCtxWWorker) T("kernel32", CreateDirectoryTransactedA)
    T("kernel32", CreateDirectoryTransactedW) T("kernel32", CreateFileTransactedA) T("kernel32", CreateFileTransactedW) T("kernel32", CreateHardLinkTransactedA)
    T("kernel32", CreateHardLinkTransactedW) T("kernel32", CreateSymbolicLinkTransactedA) T("kernel32", CreateSymbolicLinkTransactedW) T("kernel32", DeactivateActCtxWorker)
    T("kernel32", DeleteFileTransactedA) T("kernel32", DeleteFileTransactedW) T("kernel32", DnsHostnameToComputerNameA) T("kernel32", DnsHostnameToComputerNameExW)
    T("kernel32", DnsHostnameToComputerNameW) T("kernel32", DuplicateConsoleHandle) T("kernel32", EnumCalendarInfoA) T("kernel32", EnumCalendarInfoExA) T("kernel32", EnumCalendarInfoExEx)
    T("kernel32", EnumCalendarInfoExW) T("kernel32", EnumCalendarInfoW) T("kernel32", EnumLanguageGroupLocalesA) T("kernel32", EnumLanguageGroupLocalesW) T("kernel32", EnumSystemLanguageGroupsA)
    T("kernel32", EnumSystemLanguageGroupsW) T("kernel32", EnumerateLocalComputerNamesA) T("kernel32", EnumerateLocalComputerNamesW) T("kernel32", ExpungeConsoleCommandHistoryA)
    T("kernel32", FindActCtxSectionGuid) T("kernel32", FindActCtxSectionGuidWorker) T("kernel32", FindActCtxSectionStringWWorker) T("kernel32", FindFirstFileNameTransactedW)
    T("kernel32", FindFirstFileTransactedA) T("kernel32", FindFirstFileTransactedW) T("kernel32", FindFirstStreamTransactedW) T("kernel32", GetApplicationRestartSettingsWorker)
    T("kernel32", GetBinaryType) T("kernel32", GetCalendarDaysInMonth) T("kernel32", GetCalendarMonthsInYear) T("kernel32", GetComPlusPackageInstallStatus)
    T("kernel32", GetCompressedFileSizeTransactedA) T("kernel32", GetCompressedFileSizeTransactedW) T("kernel32", GetConsoleAliasExesA) T("kernel32", GetConsoleAliasExesLengthA)
    T("kernel32", GetConsoleAliasExesW) T("kernel32", GetConsoleCommandHistoryLengthA) T("kernel32", GetConsoleFontInfo) T("kernel32", GetConsoleInputWaitHandle)
    T("kernel32", GetConsoleKeyboardLayoutNameA) T("kernel32", GetConsoleKeyboardLayoutNameW) T("kernel32", GetCurrentActCtxWorker) T("kernel32", GetDateFormatAWorker)
    T("kernel32", GetDateFormatWWorker) T("kernel32", GetDiskSpaceInformationW) T("kernel32", GetEnabledExtendedFeatures) T("kernel32", GetExpandedNameA) T("kernel32", GetExpandedNameW)
    T("kernel32", GetFileAttributesTransactedA) T("kernel32", GetFileAttributesTransactedW) T("kernel32", GetFileBandwidthReservation) T("kernel32", GetFullPathNameTransactedA)
    T("kernel32", GetFullPathNameTransactedW) T("kernel32", GetLongPathNameTransactedA) T("kernel32", GetLongPathNameTransactedW) T("kernel32", GetMemoryErrorHandlingCapabilities)
    T("kernel32", GetNamedPipeClientComputerNameA) T("kernel32", GetNamedPipeClientComputerNameW) T("kernel32", GetNumberOfConsoleFonts) T("kernel32", GetProcessorSystemCycleTime)
    T("kernel32", GetThreadSelectedCpuSets) T("kernel32", GetTimeFormatAWorker) T("kernel32", GetTimeFormatWWorker) T("kernel32", HeapSummary) T("kernel32", IdnToNameprepUnicode)
    T("kernel32", InterlockedPushListSList) T("kernel32", IsCalendarLeapDay) T("kernel32", IsCalendarLeapMonth) T("kernel32", IsCalendarLeapYear) T("kernel32", IsNativeVhdBoot)
    T("kernel32", IsTimeZoneRedirectionEnabled) T("kernel32", LZCloseFile) T("kernel32", LZDone) T("kernel32", LZStart) T("kernel32", LoadModule) T("kernel32", LoadStringBaseExW)
    T("kernel32", LoadStringBaseW) T("kernel32", LocalFileTimeToLocalSystemTime) T("kernel32", LocalSystemTimeToLocalFileTime) T("kernel32", MoveFileTransactedA) T("kernel32", MoveFileTransactedW)
    T("kernel32", OOBEComplete) T("kernel32", OpenWaitableTimerA) T("kernel32", PackageFamilyNameFromFullName) T("kernel32", PrivCopyFileExW) T("kernel32", PrivMoveFileIdentityW)
    T("kernel32", QueryActCtxSettingsW) T("kernel32", QueryActCtxWWorker) T("kernel32", QueryIdleProcessorCycleTimeEx) T("kernel32", QueryProcessAffinityUpdateMode) T("kernel32", QueryThreadProfiling)
    T("kernel32", ReadConsoleInputExA) T("kernel32", ReadConsoleInputExW) T("kernel32", RegisterBadMemoryNotification)
    T("kernel32", RegisterWaitForSingleObjectEx) T("kernel32", ReleaseActCtxWorker) T("kernel32", RemoveDirectoryTransactedA) T("kernel32", RemoveDirectoryTransactedW)
    T("kernel32", RemoveSecureMemoryCacheCallback) T("kernel32", SetConsoleFont) T("kernel32", SetConsoleIcon) T("kernel32", SetConsoleKeyShortcuts) T("kernel32", SetConsoleMenuClose)
    T("kernel32", SetConsoleNumberOfCommandsA) T("kernel32", SetConsoleNumberOfCommandsW) T("kernel32", SetFileAttributesTransactedA) T("kernel32", SetFileAttributesTransactedW)
    T("kernel32", SetFileBandwidthReservation) T("kernel32", SetFirmwareEnvironmentVariableExA) T("kernel32", SetFirmwareEnvironmentVariableExW) T("kernel32", SetLastConsoleEventActive)
    T("kernel32", SetProcessAffinityUpdateMode) T("kernel32", SetStdHandleEx) T("kernel32", SetTermsrvAppInstallMode) T("kernel32", SetTimerQueueTimer)
    T("kernel32", SetVolumeMountPointWStub) T("kernel32", ShowConsoleCursor) T("kernel32", TermsrvAppInstallMode) T("kernel32", UnregisterBadMemoryNotification) T("kernel32", ValidateLocale)
    T("kernel32", VerifyConsoleIoHandle) T("kernel32", WerGetFlagsWorker) T("kernel32", WerRegisterFileWorker) T("kernel32", WerRegisterMemoryBlockWorker)
    T("kernel32", WerRegisterRuntimeExceptionModuleWorker) T("kernel32", WerSetFlagsWorker) T("kernel32", WerUnregisterFileWorker) T("kernel32", WerUnregisterMemoryBlockWorker)
    T("kernel32", WerUnregisterRuntimeExceptionModuleWorker) T("kernel32", WriteProfileSectionA) T("kernel32", WriteProfileSectionW) T("kernel32", ZombifyActCtx) T("kernel32", uaw_lstrcmpW)
    T("kernel32", uaw_lstrcmpiW) T("kernel32", uaw_lstrlenW) T("kernel32", uaw_wcschr) T("kernel32", uaw_wcscpy) T("kernel32", uaw_wcsicmp) T("kernel32", uaw_wcslen) T("kernel32", uaw_wcsrchr)
    T("ntdll", A_SHAFinal) T("ntdll", A_SHAInit) T("ntdll", A_SHAUpdate) T("ntdll", EtwControlTraceA) T("ntdll", EtwControlTraceW) T("ntdll", EtwCreateTraceInstanceId) T("ntdll", EtwDeliverDataBlock)
    T("ntdll", EtwEnableTrace) T("ntdll", EtwEventWriteEndScenario) T("ntdll", EtwEventWriteEx) T("ntdll", EtwEventWriteFull) T("ntdll", EtwEventWriteNoRegistration)
    T("ntdll", EtwEventWriteStartScenario) T("ntdll", EtwEventWriteString) T("ntdll", EtwFlushTraceA) T("ntdll", EtwFlushTraceW) T("ntdll", EtwLogTraceEvent) T("ntdll", EtwNotificationRegister)
    T("ntdll", EtwNotificationUnregister) T("ntdll", EtwQueryAllTracesA) T("ntdll", EtwQueryAllTracesW) T("ntdll", EtwQueryTraceA) T("ntdll", EtwQueryTraceW) T("ntdll", EtwRegisterSecurityProvider)
    T("ntdll", EtwReplyNotification) T("ntdll", EtwSendNotification) T("ntdll", EtwSetMark) T("ntdll", EtwStartTraceA) T("ntdll", EtwStartTraceW) T("ntdll", EtwStopTraceA) T("ntdll", EtwStopTraceW)
    T("ntdll", EtwTraceEvent) T("ntdll", EtwTraceEventInstance) T("ntdll", EtwTraceMessageVa) T("ntdll", EtwUpdateTraceA) T("ntdll", EtwUpdateTraceW) T("ntdll", EtwWriteUMSecurityEvent)
    T("ntdll", MD4Final) T("ntdll", MD4Init) T("ntdll", MD4Update) T("ntdll", NtAccessCheck) T("ntdll", NtAddAtom) T("ntdll", NtAddAtomEx) T("ntdll", NtAlertResumeThread) T("ntdll", NtAlertThread)
    T("ntdll", NtAlpcConnectPort) T("ntdll", NtAlpcCreatePort) T("ntdll", NtAlpcDisconnectPort) T("ntdll", NtAlpcSendWaitReceivePort) T("ntdll", NtCommitTransaction) T("ntdll", NtConnectPort)
    T("ntdll", NtCreateKeyedEvent) T("ntdll", NtCreatePort) T("ntdll", NtCreateSectionEx) T("ntdll", NtCreateToken) T("ntdll", NtDeleteAtom) T("ntdll", NtDisplayString) T("ntdll", NtDuplicateToken)
    T("ntdll", NtFindAtom) T("ntdll", NtFlushBuffersFileEx) T("ntdll", NtFlushWriteBuffer) T("ntdll", NtFreezeTransactions) T("ntdll", NtGetCurrentProcessorNumberEx) T("ntdll", NtGetDevicePowerState)
    T("ntdll", NtGetWriteWatch) T("ntdll", NtInitiatePowerAction) T("ntdll", NtIsSystemResumeAutomatic) T("ntdll", NtLoadKey) T("ntdll", NtLoadKeyEx) T("ntdll", NtMakePermanentObject)
    T("ntdll", NtMakeTemporaryObject) T("ntdll", NtMapViewOfSectionEx) T("ntdll", NtOpenKeyedEvent) T("ntdll", NtOpenTransaction) T("ntdll", NtPrivilegeCheck) T("ntdll", NtQueryDirectoryFileEx)
    T("ntdll", NtQueryEaFile) T("ntdll", NtQueryInformationAtom) T("ntdll", NtQueryQuotaInformationFile) T("ntdll", NtQuerySystemEnvironmentValue) T("ntdll", NtQuerySystemEnvironmentValueEx)
    T("ntdll", NtQueueApcThreadEx) T("ntdll", NtQueueApcThreadEx2) T("ntdll", NtRaiseException) T("ntdll", NtReadVirtualMemoryEx) T("ntdll", NtReleaseKeyedEvent) T("ntdll", NtRenameKey)
    T("ntdll", NtRequestPort) T("ntdll", NtRequestWaitReplyPort) T("ntdll", NtResetWriteWatch) T("ntdll", NtRestoreKey) T("ntdll", NtRollbackTransaction) T("ntdll", NtSaveKey) T("ntdll", NtSaveKeyEx)
    T("ntdll", NtSecureConnectPort) T("ntdll", NtSetEaFile) T("ntdll", NtSetSystemEnvironmentValue) T("ntdll", NtSetSystemTime) T("ntdll", NtThawTransactions) T("ntdll", NtUnloadKey)
    T("ntdll", NtWaitForKeyedEvent) T("ntdll", RtlAbsoluteToSelfRelativeSD) T("ntdll", RtlAcquirePrivilege) T("ntdll", RtlAcquireResourceExclusive) T("ntdll", RtlAcquireResourceShared)
    T("ntdll", RtlActivateActivationContext) T("ntdll", RtlAddAccessAllowedAce) T("ntdll", RtlAddAccessAllowedAceEx) T("ntdll", RtlAddAccessDeniedAce) T("ntdll", RtlAddAccessDeniedAceEx)
    T("ntdll", RtlAddAce) T("ntdll", RtlAddAuditAccessAce) T("ntdll", RtlAddMandatoryAce) T("ntdll", RtlAddRefActivationContext) T("ntdll", RtlAddressInSectionTable)
    T("ntdll", RtlAllocateMemoryBlockLookaside) T("ntdll", RtlAllocateMemoryZone) T("ntdll", RtlAnsiCharToUnicodeChar) T("ntdll", RtlAppendAsciizToString) T("ntdll", RtlAppendStringToString)
    T("ntdll", RtlAreAllAccessesGranted) T("ntdll", RtlAreAnyAccessesGranted) T("ntdll", RtlAreBitsClearEx) T("ntdll", RtlCheckForOrphanedCriticalSections) T("ntdll", RtlCheckTokenMembership)
    T("ntdll", RtlCheckTokenMembershipEx) T("ntdll", RtlClearAllBitsEx) T("ntdll", RtlClearBitEx) T("ntdll", RtlClearBitsEx) T("ntdll", RtlCompareString) T("ntdll", RtlCompareUnicodeStrings)
    T("ntdll", RtlConvertExclusiveToShared) T("ntdll", RtlConvertLCIDToString) T("ntdll", RtlConvertSharedToExclusive) T("ntdll", RtlCopyBitMap) T("ntdll", RtlCopyLuid)
    T("ntdll", RtlCopyLuidAndAttributesArray) T("ntdll", RtlCopySecurityDescriptor) T("ntdll", RtlCopySid) T("ntdll", RtlCrc64) T("ntdll", RtlCreateAcl) T("ntdll", RtlCreateEnvironment)
    T("ntdll", RtlCreateMemoryBlockLookaside) T("ntdll", RtlCreateMemoryZone) T("ntdll", RtlCreateRegistryKey) T("ntdll", RtlCreateSecurityDescriptor) T("ntdll", RtlCreateUserStack)
    T("ntdll", RtlCultureNameToLCID) T("ntdll", RtlDeactivateActivationContext) T("ntdll", RtlDeleteAce) T("ntdll", RtlDeleteElementGenericTable) T("ntdll", RtlDeleteRegistryValue)
    T("ntdll", RtlDeleteResource) T("ntdll", RtlDeleteSecurityObject) T("ntdll", RtlDestroyEnvironment) T("ntdll", RtlDestroyMemoryBlockLookaside) T("ntdll", RtlDestroyMemoryZone)
    T("ntdll", RtlDoesNameContainWildCards) T("ntdll", RtlDosSearchPath_U) T("ntdll", RtlEnableEarlyCriticalSectionEventCreation) T("ntdll", RtlEnumProcessHeaps) T("ntdll", RtlEnumerateGenericTable)
    T("ntdll", RtlEnumerateGenericTableWithoutSplaying) T("ntdll", RtlEqualComputerName) T("ntdll", RtlEqualDomainName) T("ntdll", RtlEqualLuid) T("ntdll", RtlEqualPrefixSid)
    T("ntdll", RtlEraseUnicodeString) T("ntdll", RtlExpandEnvironmentStrings) T("ntdll", RtlExpandEnvironmentStrings_U) T("ntdll", RtlExtendMemoryBlockLookaside) T("ntdll", RtlExtendMemoryZone)
    T("ntdll", RtlExtractBitMap) T("ntdll", RtlFindAceByType) T("ntdll", RtlFindActivationContextSectionGuid) T("ntdll", RtlFindActivationContextSectionString) T("ntdll", RtlFindClearBitsAndSetEx)
    T("ntdll", RtlFindClearBitsEx) T("ntdll", RtlFindClearRuns) T("ntdll", RtlFindLastBackwardRunClear) T("ntdll", RtlFindLongestRunClear) T("ntdll", RtlFindNextForwardRunClear)
    T("ntdll", RtlFindSetBitsAndClearEx) T("ntdll", RtlFindSetBitsEx) T("ntdll", RtlFindUnicodeSubstring) T("ntdll", RtlFirstFreeAce) T("ntdll", RtlFlushHeaps) T("ntdll", RtlFreeMemoryBlockLookaside)
    T("ntdll", RtlFreeThreadActivationContextStack) T("ntdll", RtlFreeUserStack) T("ntdll", RtlGetAce) T("ntdll", RtlGetActiveActivationContext) T("ntdll", RtlGetActiveConsoleId)
    T("ntdll", RtlGetCallersAddress) T("ntdll", RtlGetControlSecurityDescriptor) T("ntdll", RtlGetCriticalSectionRecursionCount) T("ntdll", RtlGetCurrentServiceSessionId)
    T("ntdll", RtlGetDaclSecurityDescriptor) T("ntdll", RtlGetElementGenericTable) T("ntdll", RtlGetExePath) T("ntdll", RtlGetFrame) T("ntdll", RtlGetGroupSecurityDescriptor)
    T("ntdll", RtlGetIntegerAtom) T("ntdll", RtlGetInterruptTimePrecise) T("ntdll", RtlGetOwnerSecurityDescriptor) T("ntdll", RtlGetProcessPreferredUILanguages)
    T("ntdll", RtlGetSaclSecurityDescriptor) T("ntdll", RtlGetSearchPath) T("ntdll", RtlGetSecurityDescriptorRMControl) T("ntdll", RtlGetSystemPreferredUILanguages) T("ntdll", RtlGetSystemTimeAndBias)
    T("ntdll", RtlGetThreadPreferredUILanguages) T("ntdll", RtlGetUserInfoHeap) T("ntdll", RtlGetUserPreferredUILanguages) T("ntdll", RtlIdentifierAuthoritySid) T("ntdll", RtlIdnToAscii)
    T("ntdll", RtlIdnToUnicode) T("ntdll", RtlImageNtHeaderEx) T("ntdll", RtlInitializeBitMapEx) T("ntdll", RtlInitializeGenericTable) T("ntdll", RtlInitializeResource) T("ntdll", RtlInitializeSid)
    T("ntdll", RtlInsertElementGenericTable) T("ntdll", RtlInterlockedClearBitRun) T("ntdll", RtlInterlockedSetBitRun) T("ntdll", RtlIsActivationContextActive) T("ntdll", RtlIsCapabilitySid)
    T("ntdll", RtlIsCriticalSectionLocked) T("ntdll", RtlIsGenericTableEmpty) T("ntdll", RtlIsMultiSessionSku) T("ntdll", RtlIsMultiUsersInSessionSku) T("ntdll", RtlIsNameInExpression)
    T("ntdll", RtlIsNameInUnUpcasedExpression) T("ntdll", RtlIsNormalizedString) T("ntdll", RtlIsPackageSid) T("ntdll", RtlIsProcessorFeaturePresent) T("ntdll", RtlIsStateSeparationEnabled)
    T("ntdll", RtlIsTextUnicode) T("ntdll", RtlIsValidLocaleName) T("ntdll", RtlLCIDToCultureName) T("ntdll", RtlLcidToLocaleName) T("ntdll", RtlLengthSidAsUnicodeString)
    T("ntdll", RtlLocaleNameToLcid) T("ntdll", RtlLockMemoryBlockLookaside) T("ntdll", RtlLockMemoryZone) T("ntdll", RtlLookupElementGenericTable) T("ntdll", RtlMakeSelfRelativeSD)
    T("ntdll", RtlMultipleAllocateHeap) T("ntdll", RtlMultipleFreeHeap) T("ntdll", RtlNormalizeString) T("ntdll", RtlNotifyFeatureUsage) T("ntdll", RtlNumberGenericTableElements)
    T("ntdll", RtlNumberOfClearBitsEx) T("ntdll", RtlNumberOfClearBitsInRange) T("ntdll", RtlNumberOfSetBitsEx) T("ntdll", RtlNumberOfSetBitsInRange) T("ntdll", RtlNumberOfSetBitsUlongPtr)
    T("ntdll", RtlOemStringToUnicodeSize) T("ntdll", RtlPopFrame) T("ntdll", RtlPrefixString) T("ntdll", RtlProtectHeap) T("ntdll", RtlPublishWnfStateData) T("ntdll", RtlPushFrame)
    T("ntdll", RtlQueryAllFeatureConfigurations) T("ntdll", RtlQueryCriticalSectionOwner) T("ntdll", RtlQueryDynamicTimeZoneInformation) T("ntdll", RtlQueryElevationFlags)
    T("ntdll", RtlQueryFeatureConfiguration) T("ntdll", RtlQueryFeatureConfigurationChangeStamp) T("ntdll", RtlQueryHeapInformation) T("ntdll", RtlQueryInformationAcl)
    T("ntdll", RtlQueryPackageClaims) T("ntdll", RtlQueryPackageIdentity) T("ntdll", RtlQueryPackageIdentityEx) T("ntdll", RtlQueryTimeZoneInformation) T("ntdll", RtlQueryWnfStateData)
    T("ntdll", RtlRaiseNoncontinuableException) T("ntdll", RtlRegisterFeatureConfigurationChangeNotification) T("ntdll", RtlReleaseActivationContext) T("ntdll", RtlReleasePath)
    T("ntdll", RtlReleasePrivilege) T("ntdll", RtlReleaseResource) T("ntdll", RtlRemovePrivileges) T("ntdll", RtlResetMemoryZone) T("ntdll", RtlSelfRelativeToAbsoluteSD) T("ntdll", RtlSetAllBitsEx)
    T("ntdll", RtlSetBitEx) T("ntdll", RtlSetBitsEx) T("ntdll", RtlSetControlSecurityDescriptor) T("ntdll", RtlSetDaclSecurityDescriptor) T("ntdll", RtlSetDynamicTimeZoneInformation)
    T("ntdll", RtlSetEnvironmentStrings) T("ntdll", RtlSetEnvironmentVar) T("ntdll", RtlSetGroupSecurityDescriptor) T("ntdll", RtlSetInformationAcl) T("ntdll", RtlSetOwnerSecurityDescriptor)
    T("ntdll", RtlSetProcessPreferredUILanguages) T("ntdll", RtlSetSaclSecurityDescriptor) T("ntdll", RtlSetSecurityDescriptorRMControl) T("ntdll", RtlSetThreadPreferredUILanguages)
    T("ntdll", RtlSetTimeZoneInformation) T("ntdll", RtlSidDominates) T("ntdll", RtlSidEqualLevel) T("ntdll", RtlSidIsHigherLevel) T("ntdll", RtlSubscribeWnfStateChangeNotification)
    T("ntdll", RtlTestBitEx) T("ntdll", RtlTimeToElapsedTimeFields) T("ntdll", RtlUnhandledExceptionFilter) T("ntdll", RtlUnicodeStringToCountedOemString) T("ntdll", RtlUnicodeStringToOemSize)
    T("ntdll", RtlUnlockMemoryBlockLookaside) T("ntdll", RtlUnlockMemoryZone) T("ntdll", RtlUnregisterFeatureConfigurationChangeNotification) T("ntdll", RtlUnsubscribeWnfStateChangeNotification)
    T("ntdll", RtlUpcaseUnicodeStringToAnsiString) T("ntdll", RtlUpcaseUnicodeStringToCountedOemString) T("ntdll", RtlUpcaseUnicodeStringToOemString) T("ntdll", RtlUpcaseUnicodeToMultiByteN)
    T("ntdll", RtlUpcaseUnicodeToOemN) T("ntdll", RtlUpperChar) T("ntdll", RtlUpperString) T("ntdll", RtlValidateProcessHeaps) T("ntdll", RtlValidateUnicodeString) T("ntdll", RtlWakeAddressAllNoFence)
    T("ntdll", RtlWakeAddressSingleNoFence) T("ntdll", RtlWalkHeap) T("ntdll", RtlWow64GetCurrentMachine) T("ntdll", RtlWow64GetProcessMachines) T("ntdll", RtlWow64IsWowGuestMachineSupported)
    T("ntdll", RtlWriteRegistryValue) T("ntdll", RtlZeroHeap) T("ntdll", RtlZombifyActivationContext) T("ntdll", RtlxOemStringToUnicodeSize) T("ntdll", RtlxUnicodeStringToOemSize)
    T("advapi32", A_SHAFinal) T("advapi32", A_SHAInit) T("advapi32", A_SHAUpdate) T("advapi32", AccessCheckByType) T("advapi32", BackupEventLogA) T("advapi32", BackupEventLogW)
    T("advapi32", BuildImpersonateTrusteeA) T("advapi32", BuildImpersonateTrusteeW) T("advapi32", BuildTrusteeWithObjectsAndSidA) T("advapi32", BuildTrusteeWithObjectsAndSidW)
    T("advapi32", CheckForHiberboot) T("advapi32", ClearEventLogA) T("advapi32", ClearEventLogW) T("advapi32", CloseThreadWaitChainSession) T("advapi32", CreatePrivateObjectSecurity)
    T("advapi32", CreatePrivateObjectSecurityEx) T("advapi32", CreateProcessWithLogonW) T("advapi32", CreateTraceInstanceId) T("advapi32", CredFindBestCredentialA)
    T("advapi32", CredFindBestCredentialW) T("advapi32", CredGetSessionTypes) T("advapi32", CredGetTargetInfoA) T("advapi32", CredGetTargetInfoW) T("advapi32", CredIsMarshaledCredentialA)
    T("advapi32", CredIsMarshaledCredentialW) T("advapi32", CredReadDomainCredentialsA) T("advapi32", CredReadDomainCredentialsW) T("advapi32", CredUnmarshalCredentialA)
    T("advapi32", CredUnmarshalCredentialW) T("advapi32", CryptEnumProviderTypesW) T("advapi32", CryptGetDefaultProviderA) T("advapi32", CryptGetDefaultProviderW) T("advapi32", CveEventWrite)
    T("advapi32", DecryptFileA) T("advapi32", DecryptFileW) T("advapi32", DestroyPrivateObjectSecurity) T("advapi32", EncryptFileA) T("advapi32", EncryptFileW) T("advapi32", EncryptionDisable)
    T("advapi32", EnumDependentServicesA) T("advapi32", EnumDependentServicesW) T("advapi32", EnumerateTraceGuids) T("advapi32", EnumerateTraceGuidsEx)
    T("advapi32", EventAccessControl) T("advapi32", EventAccessQuery) T("advapi32", EventAccessRemove) T("advapi32", EventWriteEndScenario) T("advapi32", EventWriteStartScenario)
    T("advapi32", FileEncryptionStatusA) T("advapi32", FileEncryptionStatusW) T("advapi32", FlushTraceA) T("advapi32", FlushTraceW) T("advapi32", GetDynamicTimeZoneInformationEffectiveYears)
    T("advapi32", GetEffectiveRightsFromAclA) T("advapi32", GetEffectiveRightsFromAclW) T("advapi32", GetEventLogInformation) T("advapi32", GetMultipleTrusteeA)
    T("advapi32", GetMultipleTrusteeOperationA) T("advapi32", GetMultipleTrusteeOperationW) T("advapi32", GetMultipleTrusteeW) T("advapi32", GetNumberOfEventLogRecords)
    T("advapi32", GetOldestEventLogRecord) T("advapi32", GetPrivateObjectSecurity) T("advapi32", GetSecurityDescriptorRMControl) T("advapi32", GetTrusteeFormA) T("advapi32", GetTrusteeFormW)
    T("advapi32", GetTrusteeNameA) T("advapi32", GetTrusteeNameW) T("advapi32", GetTrusteeTypeA) T("advapi32", GetTrusteeTypeW) T("advapi32", IsTokenUntrusted) T("advapi32", LockServiceDatabase)
    T("advapi32", LogonUserExA) T("advapi32", LogonUserExW) T("advapi32", LsaAddAccountRights) T("advapi32", LsaEnumerateAccountRights) T("advapi32", LsaQueryInformationPolicy)
    T("advapi32", LsaRetrievePrivateData) T("advapi32", LsaStorePrivateData) T("advapi32", MD4Final) T("advapi32", MD4Init) T("advapi32", MD4Update) T("advapi32", MakeAbsoluteSD2)
    T("advapi32", NotifyBootConfigStatus) T("advapi32", NotifyChangeEventLog) T("advapi32", NotifyServiceStatusChange) T("advapi32", OpenBackupEventLogA) T("advapi32", OpenBackupEventLogW)
    T("advapi32", OpenThreadWaitChainSession) T("advapi32", OperationEnd) T("advapi32", OperationStart) T("advapi32", PerfCreateInstance) T("advapi32", PerfDecrementULongCounterValue)
    T("advapi32", PerfDecrementULongLongCounterValue) T("advapi32", PerfDeleteInstance) T("advapi32", PerfIncrementULongCounterValue) T("advapi32", PerfIncrementULongLongCounterValue)
    T("advapi32", PerfSetCounterRefValue) T("advapi32", PerfSetCounterSetInfo) T("advapi32", PerfSetULongCounterValue) T("advapi32", PerfSetULongLongCounterValue) T("advapi32", PerfStartProvider)
    T("advapi32", PerfStartProviderEx) T("advapi32", PerfStopProvider) T("advapi32", ProcessIdleTasks) T("advapi32", QueryAllTracesA) T("advapi32", QueryAllTracesW)
    T("advapi32", QueryServiceLockStatusA) T("advapi32", QueryServiceLockStatusW) T("advapi32", QueryTraceA) T("advapi32", QueryTraceW) T("advapi32", ReadEventLogA) T("advapi32", ReadEventLogW)
    T("advapi32", RegConnectRegistryExA) T("advapi32", RegConnectRegistryExW) T("advapi32", RegLoadMUIStringA) T("advapi32", RegLoadMUIStringW) T("advapi32", SaferCloseLevel)
    T("advapi32", SaferComputeTokenFromLevel) T("advapi32", SaferCreateLevel) T("advapi32", SaferGetLevelInformation) T("advapi32", SaferGetPolicyInformation) T("advapi32", SaferIdentifyLevel)
    T("advapi32", SaferRecordEventLogEntry) T("advapi32", SaferiIsExecutableFileType) T("advapi32", SetSecurityDescriptorRMControl) T("advapi32", SetServiceBits) T("advapi32", StopTraceA)
    T("advapi32", StopTraceW) T("advapi32", SystemFunction007) T("advapi32", SystemFunction032) T("advapi32", SystemFunction033) T("advapi32", SystemFunction040) T("advapi32", SystemFunction041)
    T("advapi32", TraceEventInstance) T("advapi32", TraceMessageVa) T("advapi32", TraceQueryInformation) T("advapi32", TraceSetInformation) T("advapi32", UnlockServiceDatabase)
    T("advapi32", UpdateTraceA) T("advapi32", UpdateTraceW) T("version", VerFindFileA) T("version", VerFindFileW) T("version", VerInstallFileA) T("version", VerInstallFileW)
    T("powrprof", CanUserWritePwrScheme) T("powrprof", DevicePowerClose) T("powrprof", DevicePowerEnumDevices) T("powrprof", DevicePowerOpen) T("powrprof", GetPwrDiskSpindownRange)
    T("powrprof", IsAdminOverrideActive) T("powrprof", PowerCanRestoreIndividualDefaultPowerScheme) T("powrprof", PowerDeleteScheme) T("powrprof", PowerDuplicateScheme)
    T("powrprof", PowerGetActualOverlayScheme) T("powrprof", PowerGetEffectiveOverlayScheme) T("powrprof", PowerIsSettingRangeDefined) T("powrprof", PowerReadSettingAttributes)
    T("powrprof", PowerReapplyActiveScheme) T("powrprof", PowerRestoreDefaultPowerSchemes) T("powrprof", PowerSetActiveOverlayScheme) T("powrprof", PowerSettingAccessCheck)
    T("powrprof", PowerSettingAccessCheckEx) T("powrprof", PowerWriteDescription) T("powrprof", PowerWriteFriendlyName) T("wtsapi32", QueryUserToken) T("wtsapi32", WTSConnectSessionW)
    T("wtsapi32", WTSEnumerateServersA) T("wtsapi32", WTSEnumerateServersW) T("wtsapi32", WTSEnumerateSessionsExW) T("wtsapi32", WTSFreeMemoryExA) T("wtsapi32", WTSFreeMemoryExW)
    T("wtsapi32", WTSGetChildSessionId) T("wtsapi32", WTSIsChildSessionsEnabled) T("wtsapi32", WTSOpenServerExA) T("wtsapi32", WTSOpenServerExW) T("wtsapi32", WTSSendMessageA)
    T("wtsapi32", WTSSendMessageW) T("wtsapi32", WTSSetRenderHint) T("wtsapi32", WTSShutdownSystem) T("wtsapi32", WTSVirtualChannelClose) T("wtsapi32", WTSVirtualChannelOpen)
    T("wtsapi32", WTSVirtualChannelOpenEx) T("wtsapi32", WTSVirtualChannelQuery) T("wtsapi32", WTSVirtualChannelRead) T("wtsapi32", WTSVirtualChannelWrite) T("userenv", EnterCriticalPolicySection)
    T("userenv", FreeGPOListA) T("userenv", FreeGPOListW) T("userenv", GetAppContainerFolderPath) T("userenv", GetAppliedGPOListA) T("userenv", GetAppliedGPOListW) T("userenv", GetGPOListA)
    T("userenv", GetGPOListW) T("userenv", LeaveCriticalPolicySection) T("userenv", RefreshPolicy) T("userenv", RefreshPolicyEx) T("userenv", RegisterGPNotification)
    T("userenv", UnregisterGPNotification) T("userenv", WaitForMachinePolicyForegroundProcessing) T("userenv", WaitForUserPolicyForegroundProcessing) T("secur32", AcceptSecurityContext)
    T("secur32", AcquireCredentialsHandleA) T("secur32", AcquireCredentialsHandleW) T("secur32", ApplyControlToken) T("secur32", CompleteAuthToken) T("secur32", DecryptMessage)
    T("secur32", DeleteSecurityContext) T("secur32", EncryptMessage) T("secur32", EnumerateSecurityPackagesA) T("secur32", EnumerateSecurityPackagesW) T("secur32", ExportSecurityContext)
    T("secur32", FreeContextBuffer) T("secur32", FreeCredentialsHandle) T("secur32", ImpersonateSecurityContext) T("secur32", InitSecurityInterfaceA) T("secur32", InitSecurityInterfaceW)
    T("secur32", InitializeSecurityContextA) T("secur32", InitializeSecurityContextW) T("secur32", LsaConnectUntrusted) T("secur32", LsaDeregisterLogonProcess) T("secur32", LsaEnumerateLogonSessions)
    T("secur32", LsaFreeReturnBuffer) T("secur32", LsaLookupAuthenticationPackage) T("secur32", MakeSignature) T("secur32", QueryContextAttributesA) T("secur32", QueryContextAttributesW)
    T("secur32", QueryCredentialsAttributesA) T("secur32", QueryCredentialsAttributesW) T("secur32", QuerySecurityContextToken) T("secur32", QuerySecurityPackageInfoA)
    T("secur32", QuerySecurityPackageInfoW) T("secur32", RevertSecurityContext) T("secur32", SealMessage) T("secur32", UnsealMessage) T("secur32", VerifySignature) T("iphlpapi", AddIPAddress)
    T("iphlpapi", ConvertGuidToStringA) T("iphlpapi", ConvertGuidToStringW) T("iphlpapi", ConvertInterfaceAliasToLuid) T("iphlpapi", ConvertInterfaceGuidToLuid)
    T("iphlpapi", ConvertInterfaceLuidToAlias) T("iphlpapi", ConvertInterfaceLuidToGuid) T("iphlpapi", ConvertInterfaceLuidToNameA) T("iphlpapi", ConvertInterfaceLuidToNameW)
    T("iphlpapi", ConvertInterfaceNameToLuidA) T("iphlpapi", ConvertInterfaceNameToLuidW) T("iphlpapi", ConvertIpv4MaskToLength) T("iphlpapi", ConvertLengthToIpv4Mask)
    T("iphlpapi", ConvertStringToGuidA) T("iphlpapi", ConvertStringToGuidW) T("iphlpapi", CreateIpForwardEntry2) T("iphlpapi", CreatePersistentTcpPortReservation)
    T("iphlpapi", CreateUnicastIpAddressEntry) T("iphlpapi", DeleteIPAddress) T("iphlpapi", DeleteIpForwardEntry2) T("iphlpapi", DeleteUnicastIpAddressEntry) T("iphlpapi", EnableRouter)
    T("iphlpapi", FlushIpNetTable) T("iphlpapi", FreeMibTable) T("iphlpapi", GetAdapterIndex) T("iphlpapi", GetCurrentThreadCompartmentId) T("iphlpapi", GetDefaultCompartmentId)
    T("iphlpapi", GetFriendlyIfIndex) T("iphlpapi", GetIpErrorString) T("iphlpapi", GetNetworkConnectivityHint) T("iphlpapi", GetPerTcpConnectionEStats) T("iphlpapi", GetSessionCompartmentId)
    T("iphlpapi", GetTeredoPort) T("iphlpapi", InitializeIpForwardEntry) T("iphlpapi", InitializeIpInterfaceEntry) T("iphlpapi", InitializeUnicastIpAddressEntry)
    T("iphlpapi", SetCurrentThreadCompartmentId) T("iphlpapi", SetPerTcpConnectionEStats) T("winhttp", WinHttpFreeProxyResult) T("winhttp", WinHttpGetProxyForUrlEx) T("winhttp", WinHttpGetProxyResult)
    T("winhttp", WinHttpResetAutoProxy) T("winhttp", WinHttpTimeFromSystemTime) T("winhttp", WinHttpTimeToSystemTime) T("winhttp", WinHttpWebSocketClose) T("winhttp", WinHttpWebSocketQueryCloseStatus)
    T("winhttp", WinHttpWebSocketReceive) T("winhttp", WinHttpWebSocketSend) T("winhttp", WinHttpWebSocketShutdown) T("wininet", CommitUrlCacheEntryA) T("wininet", CommitUrlCacheEntryW)
    T("wininet", CreateUrlCacheEntryA) T("wininet", CreateUrlCacheEntryW) T("wininet", CreateUrlCacheGroup) T("wininet", DeleteUrlCacheGroup) T("wininet", FindFirstUrlCacheEntryExA)
    T("wininet", FindFirstUrlCacheEntryExW) T("wininet", FindFirstUrlCacheGroup) T("wininet", FreeUrlCacheSpaceA) T("wininet", FreeUrlCacheSpaceW) T("wininet", FtpCommandA) T("wininet", FtpCommandW)
    T("wininet", FtpCreateDirectoryA) T("wininet", FtpCreateDirectoryW) T("wininet", FtpDeleteFileA) T("wininet", FtpDeleteFileW) T("wininet", FtpFindFirstFileA) T("wininet", FtpFindFirstFileW)
    T("wininet", FtpGetCurrentDirectoryA) T("wininet", FtpGetCurrentDirectoryW) T("wininet", FtpRemoveDirectoryA) T("wininet", FtpRemoveDirectoryW) T("wininet", FtpRenameFileA)
    T("wininet", FtpRenameFileW) T("wininet", FtpSetCurrentDirectoryA) T("wininet", FtpSetCurrentDirectoryW) T("wininet", GetUrlCacheEntryInfoExA) T("wininet", GetUrlCacheEntryInfoExW)
    T("wininet", GetUrlCacheGroupAttributeW) T("wininet", InternetAutodial) T("wininet", InternetAutodialHangup) T("wininet", InternetCombineUrlA) T("wininet", InternetCombineUrlW)
    T("wininet", InternetConfirmZoneCrossing) T("wininet", InternetConfirmZoneCrossingA) T("wininet", InternetConfirmZoneCrossingW) T("wininet", InternetCreateUrlW) T("wininet", InternetFindNextFileA)
    T("wininet", InternetFindNextFileW) T("wininet", InternetGetCookieExA) T("wininet", InternetGetCookieExW) T("wininet", InternetGetPerSiteCookieDecisionW)
    T("wininet", InternetGetSecurityInfoByURLW) T("wininet", InternetGoOnline) T("wininet", InternetGoOnlineA) T("wininet", InternetGoOnlineW) T("wininet", InternetLockRequestFile)
    T("wininet", InternetSetCookieExA) T("wininet", InternetSetCookieExW) T("wininet", InternetSetFilePointer) T("wininet", InternetSetOptionExA) T("wininet", InternetSetOptionExW)
    T("wininet", InternetSetPerSiteCookieDecisionW) T("wininet", InternetTimeFromSystemTime) T("wininet", InternetTimeFromSystemTimeA) T("wininet", InternetTimeFromSystemTimeW)
    T("wininet", InternetTimeToSystemTime) T("wininet", InternetTimeToSystemTimeA) T("wininet", InternetTimeToSystemTimeW) T("wininet", InternetUnlockRequestFile) T("wininet", IsUrlCacheEntryExpiredA)
    T("wininet", IsUrlCacheEntryExpiredW) T("wininet", ReadUrlCacheEntryStream) T("wininet", RetrieveUrlCacheEntryFileA) T("wininet", RetrieveUrlCacheEntryFileW)
    T("wininet", RetrieveUrlCacheEntryStreamA) T("wininet", RetrieveUrlCacheEntryStreamW) T("wininet", SetUrlCacheEntryGroupW) T("wininet", SetUrlCacheEntryInfoA) T("wininet", SetUrlCacheEntryInfoW)
    T("wininet", UnlockUrlCacheEntryFile) T("wininet", UnlockUrlCacheEntryFileA) T("wininet", UnlockUrlCacheEntryFileW) T("wininet", UnlockUrlCacheEntryStream) T("crypt32", CertAlgIdToOID)
    T("crypt32", CertCompareCertificate) T("crypt32", CertCompareCertificateName) T("crypt32", CertCompareIntegerBlob) T("crypt32", CertComparePublicKeyInfo)
    T("crypt32", CertCreateCertificateChainEngine) T("crypt32", CertEnumCTLsInStore) T("crypt32", CertEnumSystemStoreLocation) T("crypt32", CertFindAttribute) T("crypt32", CertFindCRLInStore)
    T("crypt32", CertFindCTLInStore) T("crypt32", CertFindExtension) T("crypt32", CertFindRDNAttr) T("crypt32", CertFreeCRLContext) T("crypt32", CertFreeCTLContext)
    T("crypt32", CertFreeCertificateChainEngine) T("crypt32", CertGetPublicKeyLength) T("crypt32", CertIsWeakHash) T("crypt32", CertOIDToAlgId) T("crypt32", CertResyncCertificateChainEngine)
    T("crypt32", CertVerifyTimeValidity) T("crypt32", CertVerifyValidityNesting) T("crypt32", CryptEnumOIDInfo) T("crypt32", CryptFindOIDInfo) T("crypt32", CryptFreeOIDFunctionAddress)
    T("crypt32", CryptGetDefaultProviderA) T("crypt32", CryptGetDefaultProviderW) T("crypt32", CryptGetOIDFunctionAddress) T("crypt32", CryptInstallOIDFunctionAddress) T("crypt32", CryptInitOIDFunctionSet) T("crypt32", CryptMemAlloc)
    T("crypt32", CryptMemFree) T("crypt32", CryptMemRealloc) T("crypt32", CryptRegisterOIDFunction) T("crypt32", CryptUnregisterOIDFunction) T("ncrypt", NCryptCreatePersistedKey)
    T("ncrypt", NCryptDecrypt) T("ncrypt", NCryptDeleteKey) T("ncrypt", NCryptDeriveKey) T("ncrypt", NCryptEncrypt) T("ncrypt", NCryptEnumKeys) T("ncrypt", NCryptEnumStorageProviders)
    T("ncrypt", NCryptExportKey) T("ncrypt", NCryptFinalizeKey) T("ncrypt", NCryptFreeBuffer) T("ncrypt", NCryptFreeObject) T("ncrypt", NCryptGetProperty) T("ncrypt", NCryptImportKey)
    T("ncrypt", NCryptIsAlgSupported) T("ncrypt", NCryptIsKeyHandle) T("ncrypt", NCryptOpenKey) T("ncrypt", NCryptOpenStorageProvider) T("ncrypt", NCryptSecretAgreement) T("ncrypt", NCryptSetProperty)
    T("ncrypt", NCryptSignHash) T("ncrypt", NCryptVerifySignature) T("dbghelp", EnumerateLoadedModules) T("dbghelp", EnumerateLoadedModulesEx) T("dbghelp", EnumerateLoadedModulesExW)
    T("dbghelp", EnumerateLoadedModulesW64) T("dbghelp", GetTimestampForLoadedLibrary) T("dbghelp", ImageRvaToSection) T("dbghelp", ImageRvaToVa) T("dbghelp", ImagehlpApiVersion)
    T("dbghelp", ImagehlpApiVersionEx) T("dbghelp", StackWalk) T("dbghelp", StackWalkEx) T("dbghelp", SymAddSymbol) T("dbghelp", SymEnumLines) T("dbghelp", SymEnumLinesW)
    T("dbghelp", SymEnumSourceFiles) T("dbghelp", SymEnumSourceFilesW) T("dbghelp", SymEnumSymbolsEx) T("dbghelp", SymEnumTypes) T("dbghelp", SymEnumTypesW) T("dbghelp", SymEnumerateModules)
    T("dbghelp", SymEnumerateModules64) T("dbghelp", SymEnumerateModulesW64) T("dbghelp", SymFindFileInPath) T("dbghelp", SymFindFileInPathW) T("dbghelp", SymFunctionTableAccess)
    T("dbghelp", SymGetLineFromAddr) T("dbghelp", SymGetLineNext64) T("dbghelp", SymGetLinePrev64) T("dbghelp", SymGetModuleBase) T("dbghelp", SymGetSearchPath) T("dbghelp", SymGetSearchPathW)
    T("dbghelp", SymGetSymFromAddr) T("dbghelp", SymGetTypeInfo) T("dbghelp", SymLoadModule) T("dbghelp", SymRegisterCallback) T("dbghelp", SymRegisterCallback64) T("dbghelp", SymRegisterCallbackW64)
    T("dbghelp", SymRegisterFunctionEntryCallback64) T("dbghelp", SymSearch) T("dbghelp", SymSearchW) T("dbghelp", SymSetContext) T("dbghelp", SymSetHomeDirectoryW) T("dbghelp", SymSetParentWindow)
    T("dbghelp", SymSetScopeFromAddr)
    { NULL, NULL, NULL, NULL }
};
