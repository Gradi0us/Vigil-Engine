// PathCch của kernelbase, và các tên của ntdll chỉ là lối vào khác của hàm đã có. Được nt_core.c chèn vào.

// ======== PathCch ========

static size_t cch_root(const char *s) { // số ký tự của phần gốc: "C:\", "C:", "\", "\\máy\chung\", "\\?\C:\"
    size_t n = 0; if (!strncasecmp(s, "\\\\?\\UNC\\", 8)) { n = 8; goto unc; } if (!strncmp(s, "\\\\?\\", 4)) { if (s[4] && s[5] == ':') return s[6] == '\\' ? 7 : 6; return 0; }
    if (s[0] == '\\' && s[1] == '\\') { n = 2; unc: for (int k = 0; k < 2; k++) { while (s[n] && s[n] != '\\') n++; if (s[n]) n++; } return n; }
    if (s[0] == '\\') return 1;
    return ((s[0] | 32) >= 'a' && (s[0] | 32) <= 'z') && s[1] == ':' ? s[2] == '\\' ? 3 : 2 : 0;
}
static void cch_canon(const char *in, char *o, size_t cap) {
    char b[PMAX * 2]; size_t n = 0; if (!strncasecmp(in, "\\\\?\\UNC\\", 8)) snprintf(b, sizeof b, "\\\\%s", in + 8); else snprintf(b, sizeof b, "%s", !strncmp(in, "\\\\?\\", 4) && in[4] && in[5] == ':' ? in + 4 : in);
    size_t r = cch_root(b), at = r; if (r >= cap) r = cap - 1; memcpy(o, b, r); n = r;
    size_t low = r; if (r > 2 && b[0] == '\\' && b[1] == '\\') { low = 2 + strcspn(b + 2, "\\"); low += b[low] != 0; if (low > r) low = r; } // ".." lùi qua được thư mục chia sẻ, không lùi qua tên máy
    while (b[at]) {
        size_t k = strcspn(b + at, "\\"); bool more = b[at + k] == '\\';
        if (k == 1 && b[at] == '.') {} else if (k == 2 && b[at] == '.' && b[at + 1] == '.') { if (n > low) { n--; while (n > low && o[n - 1] != '\\') n--; if (!n) o[n++] = '\\'; } } else if (n + k + 2 < cap) { memcpy(o + n, b + at, k); n += k; if (more) o[n++] = '\\'; }
        at += k + more;
    }
    if (n > r && o[n - 1] == '\\' && (at == 0 || b[at - 1] != '\\')) n--; // "a\.." không để lại dấu \ thừa
    if (!n) o[n++] = '\\';
    o[n] = 0; if (n == 2 && o[1] == ':') strcpy(o + 2, "\\"); size_t e = strlen(o); while (e > r && e > 1 && o[e - 1] == '.') o[--e] = 0; // Windows bỏ dấu chấm cuối
}
static u64 cch_out(Cpu *c, int i, u64 cap, const char *s) { u32 n = (u32)a2w(s, -1, NULL, 0); if (!cap || cap > 0x8000) return 0x80070057u; if (n + 1 > cap) { *P(u16, i) = 0; return 0x8007007Au; } u16 *t = a2w_dup(s); memcpy(P(void, i), t, 2 * (size_t)n + 2); free(t); return 0; } // t riêng vì vào và ra được trùng nhau
static void cch_join(const char *a, const char *b, char *o, size_t cap) {
    char t[PMAX * 2]; if (!a || !*a) snprintf(t, sizeof t, "%s", b ? b : ""); else if (!b || !*b) snprintf(t, sizeof t, "%s", a); else if (cch_root(b) && !(b[0] == '\\' && b[1] != '\\')) snprintf(t, sizeof t, "%s", b); else if (b[0] == '\\') { size_t r = cch_root(a); while (r && a[r - 1] == '\\') r--; snprintf(t, sizeof t, "%.*s%s", (int)r, a, b); } else snprintf(t, sizeof t, "%s%s%s", a, a[strlen(a) - 1] == '\\' ? "" : "\\", b);
    cch_canon(t, o, cap);
}
F(PathCchCanonicalizeEx) { bool w = true; STR(s, 2); char o[PMAX * 2]; cch_canon(s ? s : "", o, sizeof o); return cch_out(c, 0, arg(c, 1), o); }
#define f_PathCchCanonicalize f_PathCchCanonicalizeEx
F(PathCchCombineEx) { bool w = true; STR(a, 2); STR(b, 3); char o[PMAX * 2]; if (!a && !b) return 0x80070057u; cch_join(a, b, o, sizeof o); return cch_out(c, 0, arg(c, 1), o); }
#define f_PathCchCombine f_PathCchCombineEx
F(PathCchAppendEx) { bool w = true; STR(a, 0); STR(b, 2); char o[PMAX * 2]; if (!a) return 0x80070057u; if (b && b[0] == '\\' && b[1] != '\\') b++; cch_join(a, b, o, sizeof o); return cch_out(c, 0, arg(c, 1), o); }
#define f_PathCchAppend f_PathCchAppendEx
F(PathAllocCombine) { bool w = true; STR(a, 0); STR(b, 1); char o[PMAX * 2]; if (!P(u64, 3) || (!a && !b)) return 0x80070057u; cch_join(a, b, o, sizeof o); *P(u64, 3) = task_str(o, true); return 0; }
F(PathAllocCanonicalize) { bool w = true; STR(a, 0); char o[PMAX * 2]; if (!P(u64, 2) || !a) return 0x80070057u; cch_canon(a, o, sizeof o); *P(u64, 2) = task_str(o, true); return 0; }
static u16 *cch_skip(u16 *s) { char *t = w2a_dup(s, -1); size_t r = cch_root(t); free(t); for (size_t i = 0; i < r; i++) if (!s[i]) return s + i; return r ? s + r : NULL; } // phần gốc chỉ có ASCII, trừ tên máy: đếm lệch là chấp nhận được với tên ASCII
static u16 *cch_bare(u16 *s, u16 *r) { return r && r - s > 3 && r[-1] == '\\' && s[0] == '\\' && s[1] == '\\' && !(s[2] == '?' && r[-2] == ':') ? r - 1 : r; } // gốc UNC không kèm dấu \ cuối
F(PathCchSkipRoot) { u16 *e = arg(c, 0) ? cch_skip(P(u16, 0)) : NULL; if (!e || !P(u64, 1)) return 0x80070057u; *P(u64, 1) = (u64)e; return 0; }
F(PathCchRemoveFileSpec) { u16 *s = P(u16, 0), *r, *e; if (!s || !arg(c, 1)) return 0x80070057u; r = cch_skip(s); if (!r) r = s; e = s + wlen(s); if (e == r) return 1; r = cch_bare(s, r); u16 *q = e; while (q > r && q[-1] != '\\') q--; while (q > r && q[-1] == '\\') q--; *q = 0; return 0; }
F(PathCchIsRoot) { u16 *s = P(u16, 0), *r = s ? cch_skip(s) : NULL; return r && !*r && !(r - s == 2 && s[1] == ':'); }
F(PathCchStripToRoot) { u16 *s = P(u16, 0), *r = s ? cch_skip(s) : NULL; if (!s) return 0x80070057u; if (!r) { *s = 0; return 0x80070057u; } if (!*r) return 1; *cch_bare(s, r) = 0; return 0; }
F(PathCchAddBackslash) { u16 *s = P(u16, 0); size_t n = s ? wlen(s) : 0; if (!s || !arg(c, 1)) return 0x80070057u; if (!n || s[n - 1] == '\\') return 1; if (n + 2 > arg(c, 1)) return 0x8007007Au; s[n] = '\\'; s[n + 1] = 0; return 0; }
F(PathCchAddBackslashEx) { u64 r = f_PathCchAddBackslash(c); u16 *s = P(u16, 0); size_t n = s ? wlen(s) : 0; if (P(u64, 2)) *P(u64, 2) = (u64)(s + n); if (P(u64, 3)) *P(u64, 3) = arg(c, 1) - n; return r; }
F(PathCchRemoveBackslash) { u16 *s = P(u16, 0), *r; size_t n = s ? wlen(s) : 0; if (!s) return 0x80070057u; r = cch_skip(s); if (!n || s[n - 1] != '\\' || s + n == r) return 1; s[n - 1] = 0; return 0; }
F(PathCchRemoveBackslashEx) { u64 r = f_PathCchRemoveBackslash(c); u16 *s = P(u16, 0); size_t n = s ? wlen(s) : 0; if (P(u64, 2)) *P(u64, 2) = (u64)(s + n); if (P(u64, 3)) *P(u64, 3) = arg(c, 1) - n; return r; }
static u16 *cch_ext(u16 *s) { u16 *e = NULL, *p = s; for (; *p; p++) if (*p == '\\' || *p == ' ') e = NULL; else if (*p == '.') e = p; return e ? e : p; }
F(PathCchFindExtension) { if (!arg(c, 0) || !P(u64, 2)) return 0x80070057u; *P(u64, 2) = (u64)cch_ext(P(u16, 0)); return 0; }
F(PathCchRemoveExtension) { u16 *e = arg(c, 0) ? cch_ext(P(u16, 0)) : NULL; if (!e) return 0x80070057u; if (!*e) return 1; *e = 0; return 0; }
static u64 cch_put_ext(Cpu *c, bool add) { u16 *s = P(u16, 0), *e = s ? cch_ext(s) : NULL; const u16 *x = P(u16, 2); if (!e || !x) return 0x80070057u; if (add && *e) return 1; size_t n = wlen(x), dot = *x != '.' && n; if ((size_t)(e - s) + n + dot + 1 > arg(c, 1)) return 0x8007007Au; if (dot) *e++ = '.'; memcpy(e, x, 2 * n + 2); return 0; }
F(PathCchAddExtension) { return cch_put_ext(c, true); }
F(PathCchRenameExtension) { return cch_put_ext(c, false); }
F(PathCchStripPrefix) { bool w = true; STR(s, 0); char t[PMAX + 8]; if (!s) return 0x80070057u; if (!strncasecmp(s, "\\\\?\\UNC\\", 8)) snprintf(t, sizeof t, "\\\\%s", s + 8); else if (!strncmp(s, "\\\\?\\", 4) && s[4] && s[5] == ':') snprintf(t, sizeof t, "%s", s + 4); else return 1; return cch_out(c, 0, arg(c, 1), t); }
F(PathIsUNCEx) { const u16 *s = P(u16, 0); u64 at = 0; if (s) { char *t = w2a_dup(s, 8); if (!strncasecmp(t, "\\\\?\\UNC\\", 8)) at = (u64)(s + 8); else if (t[0] == '\\' && t[1] == '\\' && t[2] != '?') at = (u64)(s + 2); free(t); } if (P(u64, 1)) *P(u64, 1) = at; return at != 0; }

// ======== kernel32: tên dài của hàm đã có ========

AW(EnumResourceNamesEx) { return w ? WIN("EnumResourceNamesW", arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3)) : WIN("EnumResourceNamesA", arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3)); }
AW(EnumResourceTypesEx) { return w ? WIN("EnumResourceTypesW", arg(c, 0), arg(c, 1), arg(c, 2)) : WIN("EnumResourceTypesA", arg(c, 0), arg(c, 1), arg(c, 2)); }
AW(EnumResourceLanguagesEx) { return w ? WIN("EnumResourceLanguagesW", arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3), arg(c, 4)) : WIN("EnumResourceLanguagesA", arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3), arg(c, 4)); }
AW(CreateFileMappingNuma) { return w ? WIN("CreateFileMappingW", arg(c, 0), arg(c, 1), U32(2), U32(3), U32(4), arg(c, 5)) : WIN("CreateFileMappingA", arg(c, 0), arg(c, 1), U32(2), U32(3), U32(4), arg(c, 5)); }
F(QueryInterruptTimePrecise) { *P(u64, 0) = tick_100ns(); return 0; }
F(QueryUnbiasedInterruptTimePrecise) { *P(u64, 0) = mono_100ns(); return 0; }
F(SystemTimeToTzSpecificLocalTimeEx) { return st_shift(c, 1, true); }
F(TzSpecificLocalTimeToSystemTimeEx) { return st_shift(c, -1, true); }
F(GetMachineTypeAttributes) { *P(u32, 1) = U32(0) == 0x8664 ? 1 : 0; return 0; }
AW(SetEnvironmentStrings) { // khối "tên=trị\0...\0\0" thay toàn bộ môi trường
    char **v = NULL; int n = 0; const u8 *p = P(u8, 0); if (!p) return fail(c, E_PARAM); for (;;) { size_t k = glen(p, w); if (!k) break; v = realloc(v, (size_t)(n + 1) * sizeof *v); v[n++] = w ? w2a_dup((const u16 *)(const void *)p, -1) : strdup((const char *)p); p += (k + 1) * (w ? 2 : 1); } env_replace(v, n); return 1; }
F(Wow64GetThreadContext) { return fail(c, E_PARAM); }
F(Wow64SetThreadContext) { return fail(c, E_PARAM); }
F(Wow64SuspendThread) { return failv(c, E_PARAM, BAD32); }
F(SetProcessValidCallTargets) { return 1; }
F(SetFileIoOverlappedRange) { return 1; }
F(VirtualUnlockEx) { return 1; }
F(WerReportHang) { return 0x80004001u; }
F(IsUserCetAvailableInEnvironment) { return 0; }
AW(SetCalendarInfo) { (void)w; return fail(c, E_ACCESS); }
F(ReadThreadProfilingData) { return E_NOTSUPPORTED; }
F(EnableThreadProfiling) { return E_NOTSUPPORTED; }
F(DisableThreadProfiling) { return E_HANDLE; }
F(CreateEnclave) { return fail(c, E_NOTSUPPORTED); }
F(IsEnclaveTypeSupported) { return 0; }
AW(FindFirstVolumeMountPoint) { (void)w; return failv(c, E_NOMOREFILES, BAD_HANDLE); }
AW(FindNextVolumeMountPoint) { (void)w; return fail(c, E_NOMOREFILES); }
F(FindVolumeMountPointClose) { return fail(c, E_HANDLE); }
F(GetAppContainerNamedObjectPath) { return fail(c, E_PARAM); }
F(GetPackagePathByFullName) { if (P(u32, 1)) *P(u32, 1) = 0; return 1168; }

// ======== ntdll: lối vào khác ========

static u64 wide_name(u64 oa, u16 **own) { char b[512]; const char *n = oa_name(oa, b, sizeof b); *own = n ? a2w_dup(n) : NULL; return (u64)*own; }
F(NtOpenEvent) { u16 *n; wide_name(arg(c, 2), &n); if (!n) return NTS_PARAM; u64 h = WIN("OpenEventW", U32(1), 0, (u64)n); free(n); if (!h) return 0xC0000034u; *P(u64, 0) = h; return 0; }
// Có tên thì đi qua đường của kernel32: tên đó thấy được từ mọi tiến trình
static u64 nt_named(Cpu *c, u64 h) { if (!h) return to_status(get_err(c)); *P(u64, 0) = h; return get_err(c) == E_EXISTS ? 0x40000000u : 0; }
F(NtCreateEvent) { u16 *n; wide_name(arg(c, 2), &n); u32 manual = !U32(3), on = U32(4) & 0xff; set_err(c, 0); u64 h = WIN("CreateEventW", 0, manual, on, (u64)n); free(n); return nt_named(c, h); }
F(NtCreateMutant) { u16 *n; wide_name(arg(c, 2), &n); u32 own = U32(3) & 0xff; set_err(c, 0); u64 h = WIN("CreateMutexW", 0, own, (u64)n); free(n); return nt_named(c, h); }
F(NtCreateSemaphore) { u16 *n; i32 a = I32(3), b = I32(4); if (b <= 0 || a < 0 || a > b) return NTS_PARAM; wide_name(arg(c, 2), &n); set_err(c, 0); u64 h = WIN("CreateSemaphoreW", 0, (u32)a, (u32)b, (u64)n); free(n); return nt_named(c, h); }
F(NtOpenMutant) { u16 *n; wide_name(arg(c, 2), &n); if (!n) return NTS_PARAM; u64 h = WIN("OpenMutexW", U32(1), 0, (u64)n); free(n); if (!h) return 0xC0000034u; *P(u64, 0) = h; return 0; }
F(NtOpenSemaphore) { u16 *n; wide_name(arg(c, 2), &n); if (!n) return NTS_PARAM; u64 h = WIN("OpenSemaphoreW", U32(1), 0, (u64)n); free(n); if (!h) return 0xC0000034u; *P(u64, 0) = h; return 0; }
F(NtCreateTimer) { u16 *n; wide_name(arg(c, 2), &n); u64 h = WIN("CreateWaitableTimerW", 0, U32(3) == 0, (u64)n); free(n); if (!h) return to_status(get_err(c)); *P(u64, 0) = h; return 0; } // 0: NotificationTimer, bật rồi giữ nguyên
extern u64 vg_timer_change(Cpu *, bool);
F(NtSetTimer) { return vg_timer_change(c,false) ? 0 : to_status(get_err(c)); }
F(NtCancelTimer) { return vg_timer_change(c,true) ? 0 : to_status(get_err(c)); }
F(NtGetContextThread) { return WIN("GetThreadContext", arg(c, 0), arg(c, 1)) ? 0 : to_status(get_err(c)); }
F(NtSetContextThread) { return WIN("SetThreadContext", arg(c, 0), arg(c, 1)) ? 0 : to_status(get_err(c)); }
F(NtSignalAndWaitForSingleObject) { const i64 *t = P(i64, 3); u32 ms = !t ? ~0u : *t >= 0 ? 0 : (u32)((-*t + 9999) / 10000), r = (u32)WIN("SignalObjectAndWait", arg(c, 0), arg(c, 1), ms, U32(2) & 0xff); return r == ~0u ? to_status(get_err(c)) : r == 258 ? 0x102 : r; }
F(NtNotifyChangeKey) { u64 *io = P(u64, 4); u64 r = ADV("RegNotifyChangeKeyValue", arg(c, 0), U32(6) & 0xff, U32(5), arg(c, 1), U32(9) & 0xff); if (io && !r) io[0] = io[1] = 0; return r ? to_status((u32)r) : U32(9) & 0xff ? 0x103 : 0; }
F(NtCreateJobObject) { u16 *n; wide_name(arg(c, 2), &n); u64 h = WIN("CreateJobObjectW", 0, (u64)n); free(n); if (!h) return to_status(get_err(c)); *P(u64, 0) = h; return 0; }
F(NtAssignProcessToJobObject) { return WIN("AssignProcessToJobObject", arg(c, 0), arg(c, 1)) ? 0 : to_status(get_err(c)); }
F(NtSetInformationJobObject) { return WIN("SetInformationJobObject", arg(c, 0), U32(1), arg(c, 2), U32(3)) ? 0 : to_status(get_err(c)); }
F(NtQueryInformationJobObject) { return WIN("QueryInformationJobObject", arg(c, 0), U32(1), arg(c, 2), U32(3), arg(c, 4)) ? 0 : to_status(get_err(c)); }
F(NtTerminateJobObject) { return WIN("TerminateJobObject", arg(c, 0), U32(1)) ? 0 : to_status(get_err(c)); }
F(NtSetInformationVirtualMemory) { return 0; } // PrefetchVirtualMemory, bảng đích cho CFG
F(NtQueryWnfStateData) { return 0xC0000034u; }
F(NtTraceEvent) { return NTS_HANDLE; }
F(NtCreateTransaction) { return NTS_NOTSUP; }
F(NtSuspendProcess) { return 0xC0000022u; }
F(NtResumeProcess) { return 0xC0000022u; }
F(NtGetNextThread) { return 0x8000001Au; }
F(NtGetNextProcess) { return 0x8000001Au; }
F(NtQuerySystemInformationEx) { // (lớp, vào, cỡ, ra, cỡ, *cần): 107 là GetLogicalProcessorInformationEx, còn lại như hàm thường
    u32 n = U32(4), old = get_err(c); if (U32(0) != 107) { u64 a[4] = { arg(c, 0), arg(c, 3), arg(c, 4), arg(c, 5) }; return guest_call(c, api_address("ntdll", "NtQuerySystemInformation"), 4, a); }
    if (U32(2) < 4 || !P(u32, 1)) return ST_PARAM;
    u32 r = WIN("GetLogicalProcessorInformationEx", *P(u32, 1), arg(c, 3), (u64)&n) ? 0 : get_err(c) == E_SMALLBUF ? 0xC0000004u : to_status(get_err(c)); set_err(c, old); if (P(u32, 5)) *P(u32, 5) = n; return r;
}
F(RtlQueueWorkItem) { return WIN("QueueUserWorkItem", arg(c, 0), arg(c, 1), U32(2)) ? 0 : to_status(get_err(c)); }
F(RtlCreateTimerQueue) { u64 h = WIN("CreateTimerQueue", 0); if (!h) return 0xC0000017u; *P(u64, 0) = h; return 0; }
F(RtlDeleteTimerQueue) { return WIN("DeleteTimerQueueEx", arg(c, 0), 0) ? 0 : to_status(get_err(c)); }
F(RtlDeleteTimerQueueEx) { return WIN("DeleteTimerQueueEx", arg(c, 0), arg(c, 1)) ? 0 : to_status(get_err(c)); }
F(RtlCreateTimer) { return WIN("CreateTimerQueueTimer", arg(c, 1), arg(c, 0), arg(c, 2), arg(c, 3), U32(4), U32(5), U32(6)) ? 0 : to_status(get_err(c)); }
F(RtlDeleteTimer) { return WIN("DeleteTimerQueueTimer", arg(c, 0), arg(c, 1), arg(c, 2)) ? 0 : to_status(get_err(c)); }
F(RtlUpdateTimer) { return WIN("ChangeTimerQueueTimer", arg(c, 0), arg(c, 1), U32(2), U32(3)) ? 0 : to_status(get_err(c)); }
F(RtlRegisterWait) { return WIN("RegisterWaitForSingleObject", arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3), U32(4), U32(5)) ? 0 : to_status(get_err(c)); }
F(RtlDeregisterWait) { return WIN("UnregisterWait", arg(c, 0)) ? 0 : to_status(get_err(c)); }
F(RtlDeregisterWaitEx) { return WIN("UnregisterWaitEx", arg(c, 0), arg(c, 1)) ? 0 : to_status(get_err(c)); }
F(RtlDelayExecution) { return win_call(c, "ntdll", "NtDelayExecution", 2, (u64[]){ U32(0) & 0xff, arg(c, 1) }); }
F(RtlWalkFrameChain) { return WIN("RtlCaptureStackBackTrace", (U32(2) >> 8) & 0xff, U32(1), arg(c, 0), 0); }
F(RtlFlsAlloc) { u32 i = (u32)WIN("FlsAlloc", arg(c, 0)); if (i == ~0u) return 0xC0000017u; *P(u32, 1) = i; return 0; }
F(RtlFlsFree) { return WIN("FlsFree", U32(0)) ? 0 : NTS_PARAM; }
F(RtlFlsSetValue) { return WIN("FlsSetValue", U32(0), arg(c, 1)) ? 0 : NTS_PARAM; }
F(RtlFlsGetValue) { if (!P(u64, 1)) return NTS_PARAM; *P(u64, 1) = WIN("FlsGetValue", U32(0)); return 0; }
F(RtlWow64EnableFsRedirection) { if (WOW_ON) wow_fs_disabled = !(u8)arg(c, 0); return 0; }
F(RtlWow64EnableFsRedirectionEx) {
    if (!WOW_ON) { if (P(u64, 1)) *P(u64, 1) = 0; return 0; }
    // Chữ ký sppp truyền thẳng địa chỉ ô 32 bit của khách.
    if (!P(u32, 1)) return 0xc000000d;
    *P(u32, 1) = (u32)wow_fs_disabled;
    wow_fs_disabled = U32(0);
    return 0;
}
F(RtlGetUnloadEventTrace) { static u8 t[64 * 96]; return (u64)t; }
F(RtlGetUnloadEventTraceEx) { static u32 size = 96, count = 64; static u8 t[64 * 96]; static u8 *at = t; *P(u64, 0) = (u64)&size; *P(u64, 1) = (u64)&count; *P(u64, 2) = (u64)&at; return 0; }
F(RtlGetDeviceFamilyInfoEnum) { if (P(u64, 0)) *P(u64, 0) = 10ull << 48 | (u64)WIN_BUILD << 16 | WIN_UBR; if (P(u32, 1)) *P(u32, 1) = 3; if (P(u32, 2)) *P(u32, 2) = 0; return 0; }
F(RtlOpenCurrentUser) { u64 k = 0, r = ADV("RegOpenCurrentUser", U32(0), (u64)&k); if (r) return to_status((u32)r); *P(u64, 1) = k; return 0; }
F(RtlCheckRegistryKey) { return 0xC0000034u; }
F(RtlQueryRegistryValues) { return 0xC0000034u; }
F(RtlImageRvaToSection) { u8 *nt = P(u8, 0); u32 rva = U32(2); if (!nt) return 0; u16 n, o; memcpy(&n, nt + 6, 2); memcpy(&o, nt + 20, 2); for (u8 *s = nt + 24 + o; n--; s += 40) { u32 va, sz; memcpy(&va, s + 12, 4); memcpy(&sz, s + 16, 4); if (rva >= va && rva - va < sz) return (u64)s; } return 0; }
F(RtlNtPathNameToDosPathName) { // (cờ, bộ đệm {UStr, dài}, *kiểu, *tên): sửa tại chỗ
    UStr *u = USTR(1); u16 *s = (u16 *)u->buf; if (P(u32, 2)) *P(u32, 2) = 1; if (u->len >= 8 && s[0] == '\\' && s[1] == '?' && s[2] == '?' && s[3] == '\\') { memmove(s, s + 4, u->len - 8u); u->len -= 8; if (u->len + 2 <= u->max) s[u->len / 2] = 0; if (P(u32, 2)) *P(u32, 2) = 2; } return 0; }
F(LdrGetDllDirectory) { UStr *u = USTR(0); u16 t[1024]; u32 n = (u32)WIN("GetDllDirectoryW", 1024, (u64)t); u->len = (u16)(2 * n); if (u->max < 2 * n + 2) { u->len += 2; return NTS_SMALL; } memcpy((void *)u->buf, t, 2 * n + 2); return 0; }
F(LdrSetDllDirectory) { UStr *u = USTR(0); return WIN("SetDllDirectoryW", u ? u->buf : 0) ? 0 : to_status(get_err(c)); }
static u64 ldr_list(Cpu *c) { u64 peb = *(u64 *)(c->gs + TEB_PEB); return *(u64 *)(peb + 0x18) + 0x10; } // InLoadOrderModuleList
F(LdrEnumerateLoadedModules) { u64 h = ldr_list(c); for (u64 l = *(u64 *)h, n; l != h; l = n) { n = *(u64 *)l; u8 stop[8] = { 0 }; guest_call(c, arg(c, 1), 3, (u64[]){ l, arg(c, 2), (u64)stop }); if (stop[0]) break; } return 0; }
F(LdrFindEntryForAddress) { u64 h = ldr_list(c); for (u64 l = *(u64 *)h; l != h; l = *(u64 *)l) { u64 base = *(u64 *)(l + 0x30); if (arg(c, 0) - base < *(u32 *)(l + 0x40)) { *P(u64, 1) = l; return 0; } } return 0xC0000135u; }
F(LdrQueryImageFileExecutionOptions) { return 0xC0000034u; }
F(LdrQueryImageFileExecutionOptionsEx) { return 0xC0000034u; }
F(LdrOpenImageFileOptionsKey) { return 0xC0000034u; }
F(EtwTraceMessage) { return 0; }
F(WinSqmAddToStream) { return 0; }
F(RtlBarrier) { return WIN("EnterSynchronizationBarrier", arg(c, 0), U32(1)); }
F(RtlInitBarrier) { return WIN("InitializeSynchronizationBarrier", arg(c, 0), U32(1), U32(2)) ? 0 : NTS_PARAM; }
F(RtlDeleteBarrier) { WIN("DeleteSynchronizationBarrier", arg(c, 0)); return 0; }

// LZNT1 theo MS-XCA: từng khối 4 KB, hai byte đầu là cỡ và cờ nén
static u32 lznt1(const u8 *s, u32 n, u8 *o, u32 cap, u32 *out) {
    u32 at = 0, k = 0; while (at + 2 <= n) {
        u32 h = s[at] | (u32)s[at + 1] << 8, len = (h & 0xfff) + 1, start = k; at += 2; if (!h) break; if (len > n - at) return 0xC0000242u;
        if (!(h & 0x8000)) { u32 m = len < cap - k ? len : cap - k; memcpy(o + k, s + at, m); k += m; at += len; if (m < len) break; continue; }
        for (u32 e = at + len; at < e && k < cap;) { u8 f = s[at++]; for (int b = 0; b < 8 && at < e && k < cap; b++) { if (!(f >> b & 1)) { o[k++] = s[at++]; continue; } if (at + 2 > e) return 0xC0000242u; u32 v = s[at] | (u32)s[at + 1] << 8, pos = k - start, sh = 12; at += 2; while (sh > 4 && pos > (1u << (16 - sh))) sh--; u32 off = (v >> sh) + 1, m = (v & ((1u << sh) - 1)) + 3; if (off > pos) return 0xC0000242u; while (m-- && k < cap) { o[k] = o[k - off]; k++; } } }
        if (k - start < 4096 && k < cap && at + 2 <= n && (s[at] | s[at + 1])) { u32 z = 4096 - (k - start); if (z > cap - k) z = cap - k; memset(o + k, 0, z); k += z; } // khối giữa thiếu thì đệm số 0
    }
    *out = k; return 0;
}
F(RtlDecompressBuffer) { return (U32(0) & 0xff) == 2 ? lznt1(P(u8, 3), U32(4), P(u8, 1), U32(2), P(u32, 5)) : 0xC000025Fu; }
#define f_RtlDecompressBufferEx f_RtlDecompressBuffer
F(RtlGetCompressionWorkSpaceSize) { if ((U32(0) & 0xff) != 2) return 0xC000025Fu; *P(u32, 1) = 65536; *P(u32, 2) = 4096; return 0; }
F(RtlCompressBuffer) { // (kiểu, vào, n, ra, cỡ, khúc, *cỡ thật, vùng làm việc): ghi khối không nén, vẫn đúng định dạng
    if ((U32(0) & 0xff) != 2) return 0xC000025Fu;
    const u8 *s = P(u8, 1); u8 *o = P(u8, 3); u32 n = U32(2), cap = U32(4), k = 0; for (u32 i = 0; i < n; i += 4096) { u32 m = n - i < 4096 ? n - i : 4096, h = 0x3000 | (m - 1); if (k + m + 2 > cap) return NTS_SMALL; o[k] = (u8)h; o[k + 1] = (u8)(h >> 8); memcpy(o + k + 2, s + i, m); k += m + 2; } *P(u32, 6) = k; return 0; }

// Bảng tổng quát AVL: chương trình đưa hàm so, hàm cấp và hàm giải phóng. Bên trong giữ dãy đã xếp thứ tự, nút ở nguyên địa chỉ
typedef struct { u8 links[32]; u64 ordered; u32 which, count, depth, p0; u64 restart; u32 del, p1; u64 cmp, alloc, dealloc, ctx; } Avl; // RTL_AVL_TABLE 104 byte
_Static_assert(sizeof(Avl) == 104, "RTL_AVL_TABLE");
typedef struct { u32 n, cap; u64 *v; } AvlKeys;
static u64 avl_node(Cpu *c, Avl *t, const void *key, bool *hit, u32 *pos) { AvlKeys *k = (AvlKeys *)t->ordered; u32 lo = 0, hi = k ? k->n : 0; *hit = false; while (lo < hi) { u32 mid = (lo + hi) / 2, r = (u32)guest_call(c, t->cmp, 3, (u64[]){ (u64)t, (u64)key, k->v[mid] + 32 }); if (r == 2) { *hit = true; *pos = mid; return k->v[mid]; } if (r == 0) hi = mid; else lo = mid + 1; } *pos = lo; return 0; }
F(RtlInitializeGenericTableAvl) { Avl *t = P(Avl, 0); memset(t, 0, 104); t->cmp = arg(c, 1); t->alloc = arg(c, 2); t->dealloc = arg(c, 3); t->ctx = arg(c, 4); return 0; }
F(RtlInsertElementGenericTableAvl) { Avl *t = P(Avl, 0); bool hit; u32 at, n = U32(2); u64 e = avl_node(c, t, P(void, 1), &hit, &at); if (P(u8, 3)) *P(u8, 3) = !hit; if (hit) return e + 32; e = guest_call(c, t->alloc, 2, (u64[]){ (u64)t, n + 32ull }); if (!e) { if (P(u8, 3)) *P(u8, 3) = 0; return 0; } memset((void *)e, 0, 32); memcpy((void *)(e + 32), P(void, 1), n); AvlKeys *k = (AvlKeys *)t->ordered; if (!k) t->ordered = (u64)(k = calloc(1, sizeof *k)); if (k->n == k->cap) k->v = realloc(k->v, (k->cap = k->cap ? 2 * k->cap : 16) * sizeof *k->v); memmove(k->v + at + 1, k->v + at, (k->n - at) * sizeof *k->v); k->v[at] = e; t->count = ++k->n; return e + 32; }
F(RtlLookupElementGenericTableAvl) { bool hit; u32 at; u64 e = avl_node(c, P(Avl, 0), P(void, 1), &hit, &at); return hit ? e + 32 : 0; }
F(RtlDeleteElementGenericTableAvl) { Avl *t = P(Avl, 0); bool hit; u32 at; u64 e = avl_node(c, t, P(void, 1), &hit, &at); if (!hit) return 0; AvlKeys *k = (AvlKeys *)t->ordered; memmove(k->v + at, k->v + at + 1, (k->n - at - 1) * sizeof *k->v); t->count = --k->n; t->del++; if (t->which > at) t->which--; guest_call(c, t->dealloc, 2, (u64[]){ (u64)t, e }); if (!k->n) { free(k->v); free(k); t->ordered = 0; } return 1; }
F(RtlEnumerateGenericTableAvl) { Avl *t = P(Avl, 0); AvlKeys *k = (AvlKeys *)t->ordered; if (U32(1) & 0xff) t->which = 0; return k && t->which < k->n ? k->v[t->which++] + 32 : 0; }
F(RtlGetElementGenericTableAvl) { AvlKeys *k = (AvlKeys *)P(Avl, 0)->ordered; return k && U32(1) < k->n ? k->v[U32(1)] + 32 : 0; }
F(RtlNumberGenericTableElementsAvl) { return P(Avl, 0)->count; }
F(RtlIsGenericTableEmptyAvl) { return !P(Avl, 0)->count; }

// Ống vô danh kiểu Nt: CreatePipe của Windows và bộ thư viện chuẩn của Rust mở "\Device\NamedPipe\", tạo ống không tên trong đó rồi mở đầu kia theo handle của ống
static struct { u64 h; char *name; } nt_pipes[256]; static pthread_mutex_t nt_pipe_mu = PTHREAD_MUTEX_INITIALIZER; static _Atomic u32 nt_pipe_n;
static const char *nt_pipe_find(u64 h) { const char *s = NULL; LOCK(nt_pipe_mu); for (int i = 0; i < 256; i++) if (nt_pipes[i].name && nt_pipes[i].h == h) s = nt_pipes[i].name; UNLOCK(nt_pipe_mu); return s; }
static bool nt_pipe_open(Cpu *c, u64 *out, u32 access, u32 opt, u64 *r) { // NtOpenFile, NtCreateFile gọi trước; true: đã lo xong
    const u64 *oa = P(u64, 2); const UStr *n = (const UStr *)oa[2]; char b[600] = ""; if (n && n->buf) w2a((u16 *)n->buf, n->len / 2, b, sizeof b);
    if (!oa[1] && (!strcasecmp(b, "\\Device\\NamedPipe\\") || !strcasecmp(b, "\\Device\\NamedPipe") || !strcasecmp(b, "\\??\\pipe\\"))) { *out = bare_object(); *r = 0; return true; }
    const char *p = oa[1] && !*b ? nt_pipe_find(oa[1]) : !oa[1] && !strncasecmp(b, "\\Device\\NamedPipe\\", 18) ? b + 18 : NULL; if (!p) return false;
    u32 old = get_err(c); u64 h = pipe_open(c, p, access, opt & 0x30 ? 0 : 0x40000000); *r = h == BAD_HANDLE ? to_status(get_err(c)) : 0; set_err(c, old); if (!*r) *out = h; return true;
}
F(NtCreateNamedPipeFile) { // (*h, quyền, oa, *io, chia sẻ, cách, tùy chọn, kiểu, cách đọc, chờ, số, cỡ vào, cỡ ra, *hạn)
    const u64 *oa = P(u64, 2); const UStr *n = (const UStr *)oa[2]; char b[600] = "", full[700]; u64 *io = P(u64, 3); if (n && n->buf) w2a((u16 *)n->buf, n->len / 2, b, sizeof b); char *p = strncasecmp(b, "\\Device\\NamedPipe\\", 18) ? strncasecmp(b, "\\??\\pipe\\", 9) ? b : b + 9 : b + 18;
    if (!*p) snprintf(p, 100, "vigil-an.%d.%u", (int)getpid(), atomic_fetch_add(&nt_pipe_n, 1));
    snprintf(full, sizeof full, "\\\\.\\pipe\\%s", p); u32 share = U32(4), opt = U32(6), mode = share == 2 ? 1 : share == 1 ? 2 : 3, old = get_err(c); u16 *fw = a2w_dup(full); // chia sẻ ghi: khách ghi, chủ chỉ đọc vào
    if (!(opt & 0x30)) mode |= 0x40000000;
    const i64 *t = P(i64, 13); u64 h = WIN("CreateNamedPipeW", (u64)fw, mode | 0x80000, (U32(7) ? 4u : 0) | (U32(8) ? 2u : 0) | (U32(9) ? 1u : 0), U32(10) > 255 ? 255 : U32(10), U32(12), U32(11), t && *t < 0 ? (u32)(-*t / 10000) : 0, 0); free(fw);
    if (h == BAD_HANDLE) { u32 e = get_err(c); set_err(c, old); return to_status(e); } LOCK(nt_pipe_mu); int i = 0; while (i < 256 && nt_pipes[i].name && nt_pipes[i].h != h) i++; if (i == 256) { i = (int)(h / 4 % 256); } free(nt_pipes[i].name); nt_pipes[i].h = h; nt_pipes[i].name = strdup(p); UNLOCK(nt_pipe_mu); *P(u64, 0) = h; if (io) { io[0] = 0; io[1] = 2; } set_err(c, old); return 0;
}

#define KB(n) R("kernelbase", n)
#define MORE_TABLE \
    KB(PathCchCanonicalize) KB(PathCchCanonicalizeEx) KB(PathCchCombine) KB(PathCchCombineEx) KB(PathCchAppend) KB(PathCchAppendEx) KB(PathAllocCombine) KB(PathAllocCanonicalize) KB(PathCchSkipRoot) KB(PathCchRemoveFileSpec) KB(PathCchIsRoot) KB(PathCchStripToRoot) KB(PathCchAddBackslash) KB(PathCchAddBackslashEx) \
    KB(PathCchRemoveBackslash) KB(PathCchRemoveBackslashEx) KB(PathCchFindExtension) KB(PathCchRemoveExtension) KB(PathCchAddExtension) KB(PathCchRenameExtension) KB(PathCchStripPrefix) KB(PathIsUNCEx) KB(QueryInterruptTimePrecise) KB(QueryUnbiasedInterruptTimePrecise) KB(SetProcessValidCallTargets) KB(VirtualUnlockEx) KB(IsUserCetAvailableInEnvironment) \
    K2(EnumResourceNamesEx) K2(EnumResourceTypesEx) K2(EnumResourceLanguagesEx) K2(CreateFileMappingNuma) K(SystemTimeToTzSpecificLocalTimeEx) K(TzSpecificLocalTimeToSystemTimeEx) K(GetMachineTypeAttributes) K2(SetEnvironmentStrings) K(Wow64GetThreadContext) K(Wow64SetThreadContext) K(Wow64SuspendThread) K(SetFileIoOverlappedRange) K(WerReportHang) \
    K2(SetCalendarInfo) K(ReadThreadProfilingData) K(EnableThreadProfiling) K(DisableThreadProfiling) K(CreateEnclave) K(IsEnclaveTypeSupported) K2(FindFirstVolumeMountPoint) K2(FindNextVolumeMountPoint) K(FindVolumeMountPointClose) K(GetAppContainerNamedObjectPath) K(GetPackagePathByFullName) \
    NZ(OpenEvent) NZ(CreateEvent) NZ(CreateMutant) NZ(CreateSemaphore) NZ(OpenMutant) NZ(OpenSemaphore) NZ(CreateTimer) NZ(SetTimer) NZ(CancelTimer) NZ(GetContextThread) NZ(SetContextThread) NZ(SignalAndWaitForSingleObject) NZ(NotifyChangeKey) NZ(CreateJobObject) NZ(AssignProcessToJobObject) NZ(SetInformationJobObject) NZ(QueryInformationJobObject) NZ(TerminateJobObject) \
    NZ(SetInformationVirtualMemory) NZ(QueryWnfStateData) NZ(TraceEvent) NZ(CreateTransaction) NZ(SuspendProcess) NZ(ResumeProcess) NZ(GetNextThread) NZ(GetNextProcess) NZ(QuerySystemInformationEx) NZ(CreateNamedPipeFile) N(RtlQueueWorkItem) N(RtlCreateTimerQueue) N(RtlDeleteTimerQueue) N(RtlDeleteTimerQueueEx) N(RtlCreateTimer) \
    N(RtlDeleteTimer) N(RtlUpdateTimer) N(RtlRegisterWait) N(RtlDeregisterWait) N(RtlDeregisterWaitEx) N(RtlDelayExecution) N(RtlWalkFrameChain) N(RtlFlsAlloc) N(RtlFlsFree) N(RtlFlsSetValue) N(RtlFlsGetValue) N(RtlWow64EnableFsRedirection) N(RtlWow64EnableFsRedirectionEx) N(RtlGetUnloadEventTrace) N(RtlGetUnloadEventTraceEx) \
    N(RtlGetDeviceFamilyInfoEnum) N(RtlOpenCurrentUser) N(RtlCheckRegistryKey) N(RtlQueryRegistryValues) N(RtlImageRvaToSection) N(RtlNtPathNameToDosPathName) N(LdrGetDllDirectory) N(LdrSetDllDirectory) N(LdrEnumerateLoadedModules) N(LdrFindEntryForAddress) N(LdrQueryImageFileExecutionOptions) N(LdrQueryImageFileExecutionOptionsEx) \
    N(LdrOpenImageFileOptionsKey) N(EtwTraceMessage) N(WinSqmAddToStream) N(RtlBarrier) N(RtlInitBarrier) N(RtlDeleteBarrier) N(RtlDecompressBuffer) N(RtlDecompressBufferEx) N(RtlGetCompressionWorkSpaceSize) N(RtlCompressBuffer) N(RtlInitializeGenericTableAvl) N(RtlInsertElementGenericTableAvl) N(RtlLookupElementGenericTableAvl) \
    N(RtlDeleteElementGenericTableAvl) N(RtlEnumerateGenericTableAvl) N(RtlGetElementGenericTableAvl) N(RtlNumberGenericTableElementsAvl) N(RtlIsGenericTableEmptyAvl) \
    NN(EtwEventRegister, EventRegister) NN(EtwEventUnregister, EventUnregister) NN(EtwEventWrite, EventWrite) NN(EtwEventWriteTransfer, EventWriteTransfer) NN(EtwEventEnabled, EventEnabled) NN(EtwEventProviderEnabled, EventProviderEnabled) NN(EtwEventSetInformation, EventSetInformation) NN(EtwEventActivityIdControl, EventActivityIdControl) \
    NN(EtwRegisterTraceGuidsW, RegisterTraceGuidsW) NN(EtwUnregisterTraceGuids, UnregisterTraceGuids) NN(EtwGetTraceLoggerHandle, GetTraceLoggerHandle) NN(EtwGetTraceEnableLevel, GetTraceEnableLevel) NN(EtwGetTraceEnableFlags, GetTraceEnableFlags)
