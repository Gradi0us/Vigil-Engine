// SID, token, ACL, bộ mô tả bảo mật (SDDL) và phần dịch vụ, kho mật khẩu của advapi32. Được nt_core.c chèn vào.
// Engine chỉ có một người dùng, thuộc nhóm Administrators và đã nâng quyền, như Windows khi tắt UAC. Quyền thật của tệp vẫn do Linux giữ.

// ======== SID ========

typedef struct { u8 b[68]; } Sid;
static u32 sid_len(const void *s) { return 8u + 4u * ((const u8 *)s)[1]; }
static bool sid_ok(const void *s) { return s && ((const u8 *)s)[0] == 1 && ((const u8 *)s)[1] <= 15; }
static bool sid_same(const void *a, const void *b) { return sid_ok(a) && sid_ok(b) && sid_len(a) == sid_len(b) && !memcmp(a, b, sid_len(a)); }
static void sid_text(const void *sid, char *o, size_t cap) {
    const u8 *s = sid; u64 auth = 0; for (int i = 2; i < 8; i++) auth = auth << 8 | s[i];
    size_t n = (size_t)snprintf(o, cap, auth >> 32 ? "S-%u-0x%llx" : "S-%u-%llu", s[0], (unsigned long long)auth);
    for (int i = 0; i < s[1] && i < 15 && n < cap; i++) { u32 v; memcpy(&v, s + 8 + 4 * i, 4); n += (size_t)snprintf(o + n, cap - n, "-%u", v); }
}
// Tên hai chữ trong SDDL, số trong WELL_KNOWN_SID_TYPE, tên và miền để tra; -1: không có số
static const struct { const char *sid, *two; int known; const char *name, *domain; int use; } sid_names[] = {
    { "S-1-0-0", "", 0, "NULL SID", "", 5 }, { "S-1-1-0", "WD", 1, "Everyone", "", 5 }, { "S-1-2-0", "", 2, "LOCAL", "", 5 }, { "S-1-3-0", "CO", 3, "CREATOR OWNER", "", 5 }, { "S-1-3-1", "CG", 4, "CREATOR GROUP", "", 5 }, { "S-1-3-4", "OW", 71, "OWNER RIGHTS", "", 5 },
    { "S-1-5", "", 7, "NT Pseudo Domain", "", 3 }, { "S-1-5-1", "", 8, "DIALUP", "NT AUTHORITY", 5 }, { "S-1-5-2", "NU", 9, "NETWORK", "NT AUTHORITY", 5 }, { "S-1-5-3", "", 10, "BATCH", "NT AUTHORITY", 5 }, { "S-1-5-4", "IU", 11, "INTERACTIVE", "NT AUTHORITY", 5 }, { "S-1-5-6", "SU", 12, "SERVICE", "NT AUTHORITY", 5 },
    { "S-1-5-7", "AN", 13, "ANONYMOUS LOGON", "NT AUTHORITY", 5 }, { "S-1-5-10", "PS", 16, "SELF", "NT AUTHORITY", 5 }, { "S-1-5-11", "AU", 17, "Authenticated Users", "NT AUTHORITY", 5 }, { "S-1-5-12", "RC", 18, "RESTRICTED", "NT AUTHORITY", 5 }, { "S-1-5-15", "", 54, "This Organization", "NT AUTHORITY", 5 },
    { "S-1-5-18", "SY", 22, "SYSTEM", "NT AUTHORITY", 5 }, { "S-1-5-19", "LS", 23, "LOCAL SERVICE", "NT AUTHORITY", 5 }, { "S-1-5-20", "NS", 24, "NETWORK SERVICE", "NT AUTHORITY", 5 }, { "S-1-5-32", "", 25, "BUILTIN", "BUILTIN", 3 },
    { "S-1-5-32-544", "BA", 26, "Administrators", "BUILTIN", 4 }, { "S-1-5-32-545", "BU", 27, "Users", "BUILTIN", 4 }, { "S-1-5-32-546", "BG", 28, "Guests", "BUILTIN", 4 }, { "S-1-5-32-547", "PU", 29, "Power Users", "BUILTIN", 4 }, { "S-1-5-32-555", "RD", 36, "Remote Desktop Users", "BUILTIN", 4 },
    { "S-1-3-2", "", 5, "CREATOR OWNER SERVER", "", 5 }, { "S-1-3-3", "", 6, "CREATOR GROUP SERVER", "", 5 }, { "S-1-5-8", "", 14, "PROXY", "NT AUTHORITY", 5 }, { "S-1-5-9", "ED", 15, "ENTERPRISE DOMAIN CONTROLLERS", "NT AUTHORITY", 5 }, { "S-1-5-13", "", 19, "TERMINAL SERVER USER", "NT AUTHORITY", 5 }, { "S-1-5-14", "", 20, "REMOTE INTERACTIVE LOGON", "NT AUTHORITY", 5 },
    { "S-1-5-32-548", "AO", 30, "Account Operators", "BUILTIN", 4 }, { "S-1-5-32-549", "SO", 31, "Server Operators", "BUILTIN", 4 }, { "S-1-5-32-550", "PO", 32, "Print Operators", "BUILTIN", 4 }, { "S-1-5-32-551", "BO", 33, "Backup Operators", "BUILTIN", 4 }, { "S-1-5-32-552", "RE", 34, "Replicator", "BUILTIN", 4 }, { "S-1-5-32-554", "RU", 35, "Pre-Windows 2000 Compatible Access", "BUILTIN", 4 },
    { "S-1-5-32-556", "NO", 37, "Network Configuration Operators", "BUILTIN", 4 }, { "S-1-5-64-10", "", 51, "NTLM Authentication", "NT AUTHORITY", 5 }, { "S-1-5-64-21", "", 52, "Digest Authentication", "NT AUTHORITY", 5 }, { "S-1-5-64-14", "", 53, "SChannel Authentication", "NT AUTHORITY", 5 }, { "S-1-5-1000", "", 55, "Other Organization", "NT AUTHORITY", 5 }, { "S-1-5-32-557", "", 56, "Incoming Forest Trust Builders", "BUILTIN", 4 },
    { "S-1-5-32-558", "MU", 57, "Performance Monitor Users", "BUILTIN", 4 }, { "S-1-5-32-559", "LU", 58, "Performance Log Users", "BUILTIN", 4 }, { "S-1-5-32-560", "", 59, "Windows Authorization Access Group", "BUILTIN", 4 }, { "S-1-5-32-561", "", 60, "Terminal Server License Servers", "BUILTIN", 4 },
    { "S-1-16-0", "", 65, "Untrusted Mandatory Level", "Mandatory Label", 10 }, { "S-1-16-4096", "LW", 66, "Low Mandatory Level", "Mandatory Label", 10 }, { "S-1-16-8192", "ME", 67, "Medium Mandatory Level", "Mandatory Label", 10 }, { "S-1-16-12288", "HI", 68, "High Mandatory Level", "Mandatory Label", 10 }, { "S-1-16-16384", "SI", 69, "System Mandatory Level", "Mandatory Label", 10 },
    { "S-1-15-2-1", "AC", 84, "ALL APPLICATION PACKAGES", "APPLICATION PACKAGE AUTHORITY", 5 }, { USER_SID, "", -1, "vigil", "VIGIL", 1 }, { "S-1-5-21-0-1447642960-1-513", "", -1, "None", "VIGIL", 2 }, { "S-1-5-21-0-1447642960-1", "", -1, "VIGIL", "VIGIL", 3 }, { "S-1-5-5-0-1001", "", -1, "LogonSessionId_0_1001", "NT AUTHORITY", 11 },
};
enum { SID_NAMES = sizeof sid_names / sizeof *sid_names };
static const char *sid_parse(const char *s, Sid *o) { // trả chỗ dừng, NULL nếu sai
    memset(o, 0, sizeof *o);
    if ((*s | 32) == 's' && s[1] == '-') {
        char *e; unsigned long rev = strtoul(s + 2, &e, 10); if (rev != 1 || *e != '-') return NULL;
        unsigned long long auth = strtoull(e + 1, &e, 0); if (auth >> 48) return NULL;
        o->b[0] = 1; for (int i = 0; i < 6; i++) o->b[7 - i] = (u8)(auth >> 8 * i);
        while (*e == '-' && e[1] >= '0' && e[1] <= '9') { if (o->b[1] == 15) return NULL; u32 v = (u32)strtoul(e + 1, &e, 0); memcpy(o->b + 8 + 4 * o->b[1]++, &v, 4); }
        return e;
    }
    for (int i = 0; i < SID_NAMES; i++) if (sid_names[i].two[0] && !cmpin(s, sid_names[i].two, 2)) { sid_parse(sid_names[i].sid, o); return s + 2; }
    return NULL;
}
static Sid sid_make(const char *s) { Sid o; if (!sid_parse(s, &o)) die("SID sai trong mã nguồn: %s", s); return o; }
static const Sid *sid_user(void) { static Sid s; static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER; pthread_mutex_lock(&mu); if (!s.b[0]) s = sid_make(USER_SID); pthread_mutex_unlock(&mu); return &s; }
F(GetLengthSid) { return sid_len(P(void, 0)); }
F(IsValidSid) { return sid_ok(P(void, 0)); }
F(EqualSid) { return sid_same(P(void, 0), P(void, 1)); }
F(EqualPrefixSid) { const u8 *a = P(u8, 0), *b = P(u8, 1); return a[1] == b[1] && a[1] && !memcmp(a, b, sid_len(a) - 4); }
F(CopySid) { u32 n = sid_len(P(void, 2)); if (U32(0) < n) return fail(c, E_SMALLBUF); memcpy(P(void, 1), P(void, 2), n); return 1; }
F(AllocateAndInitializeSid) {
    u32 n = U32(1) & 0xff; if (n > 8) return fail(c, 1337);
    u8 *s = heap_alloc(&proc_heap, 8 + 4 * n, true); s[0] = 1; s[1] = (u8)n; memcpy(s + 2, P(void, 0), 6);
    for (u32 i = 0; i < n; i++) ((u32 *)s)[2 + i] = U32(2 + (int)i);
    *P(u64, 10) = (u64)s; return 1;
}
F(RtlAllocateAndInitializeSid) { return f_AllocateAndInitializeSid(c) ? 0 : 0xC0000078u; }
F(FreeSid) { heap_free(&proc_heap, P(void, 0)); return 0; }
F(InitializeSid) { u8 *s = P(u8, 0); if ((U32(2) & 0xff) > 15) return fail(c, E_PARAM); s[0] = 1; s[1] = (u8)U32(2); memcpy(s + 2, P(void, 1), 6); return 1; }
F(GetSidSubAuthority) { return arg(c, 0) + 8 + 4ull * (U32(1) & 0xff); }
F(GetSidSubAuthorityCount) { return arg(c, 0) + 1; }
F(GetSidIdentifierAuthority) { return arg(c, 0) + 2; }
F(GetSidLengthRequired) { return 8 + 4 * (U32(0) & 0xff); }
static u64 task_str(const char *s, bool w) { size_t n = w ? (a2w(s, -1, NULL, 0) + 1) * 2 : strlen(s) + 1; void *o = heap_alloc(&proc_heap, n, false); if (o) { if (w) a2w(s, -1, o, n / 2); else memcpy(o, s, n); } return (u64)o; }
AW(ConvertSidToStringSid) { char b[256]; if (!sid_ok(P(void, 0)) || !arg(c, 1)) return fail(c, 1337); sid_text(P(void, 0), b, sizeof b); *P(u64, 1) = task_str(b, w); return 1; }
AW(ConvertStringSidToSid) { STR(s, 0); Sid o; const char *e = s ? sid_parse(s, &o) : NULL; if (!e || *e || !P(u64, 1)) return fail(c, 1337); void *m = heap_alloc(&proc_heap, sid_len(&o), false); memcpy(m, &o, sid_len(&o)); *P(u64, 1) = (u64)m; return 1; }
F(RtlConvertSidToUnicodeString) { char b[256]; u16 *u = P(u16, 0); if (!sid_ok(P(void, 1))) return 0xC0000078u; sid_text(P(void, 1), b, sizeof b); u32 n = (u32)strlen(b) * 2; if (U32(2)) { *(u64 *)(u + 4) = task_str(b, true); u[1] = (u16)(n + 2); } else { if (u[1] < n) return 0x80000005u; size_t cap = u[1] / 2; a2w(b, -1, *(u16 **)(u + 4), cap); } u[0] = (u16)n; return 0; }
static const u16 sid_rids[] = { 500, 501, 502, 512, 513, 514, 515, 516, 517, 518, 519, 520, 553 }; // loại 38..50: tài khoản của một miền
F(CreateWellKnownSid) { // (loại, miền, ra, *cỡ)
    u32 *n = P(u32, 3); Sid o; if (!n) return fail(c, E_PARAM);
    int k = -1; for (int i = 0; i < SID_NAMES; i++) if (sid_names[i].known == I32(0)) k = i;
    if (k >= 0) sid_parse(sid_names[k].sid, &o);
    else if (U32(0) >= 38 && U32(0) <= 50) { const u16 *const rid = sid_rids; const u8 *d = P(u8, 1); o = d && sid_ok(d) ? *(const Sid *)(const void *)memcpy(&o, d, sid_len(d)) : sid_make("S-1-5-21-0-1447642960-1"); u32 v = rid[U32(0) - 38]; if (o.b[1] < 15) { memcpy(o.b + 8 + 4 * o.b[1], &v, 4); o.b[1]++; } }
    else return fail(c, E_PARAM);
    u32 cap = *n; *n = sid_len(&o); if (cap < *n || !P(void, 2)) return fail(c, E_SMALLBUF); memcpy(P(void, 2), &o, *n); return 1;
}
F(IsWellKnownSid) { char b[256]; if (!sid_ok(P(void, 0))) return 0; sid_text(P(void, 0), b, sizeof b); for (int i = 0; i < SID_NAMES; i++) if (sid_names[i].known == I32(1)) return !strcmp(b, sid_names[i].sid); if (U32(1) >= 38 && U32(1) <= 50) { const u8 *s = P(u8, 0); u32 first, last; if (s[1] != 5 || s[7] != 5) return 0; memcpy(&first, s + 8, 4); memcpy(&last, s + 24, 4); return first == 21 && last == sid_rids[U32(1) - 38]; } return 0; }
F(GetWindowsAccountDomainSid) { const u8 *s = P(u8, 0); u32 *n = P(u32, 2), first; Sid o; if (!sid_ok(s) || s[1] < 4) return fail(c, 1257); memcpy(&first, s + 8, 4); if (first != 21) return fail(c, 1257); memcpy(&o, s, 24); o.b[1] = 4; u32 cap = *n; *n = 24; if (cap < 24 || !P(void, 1)) return fail(c, E_SMALLBUF); memcpy(P(void, 1), &o, 24); return 1; }
F(EqualDomainSid) { const u8 *a = P(u8, 0), *b = P(u8, 1); *P(u32, 2) = a[1] >= 4 && b[1] >= 4 && !memcmp(a + 2, b + 2, 22); return 1; }
static u64 acct_put(void *o, u32 *cap, const char *s, bool w, bool *small) { u32 n = (u32)(w ? a2w(s, -1, NULL, 0) : strlen(s)); if (!o || *cap < n + 1) { *cap = n + 1; *small = true; return 0; } if (w) a2w(s, -1, o, n + 1); else memcpy(o, s, n + 1); *cap = n; return 1; }
AW(LookupAccountSid) { // (máy, sid, tên, *n, miền, *n, *loại)
    char b[256]; bool small = false; if (!sid_ok(P(void, 1))) return fail(c, 1337); sid_text(P(void, 1), b, sizeof b);
    for (int i = 0; i < SID_NAMES; i++) if (!strcmp(b, sid_names[i].sid)) { acct_put(P(void, 2), P(u32, 3), sid_names[i].name, w, &small); acct_put(P(void, 4), P(u32, 5), sid_names[i].domain, w, &small); if (small) return fail(c, E_SMALLBUF); *P(u32, 6) = (u32)sid_names[i].use; return 1; }
    return fail(c, 1332); // ERROR_NONE_MAPPED
}
AW(LookupAccountName) { // (máy, tên, sid, *n, miền, *n, *loại)
    STR(name, 1); if (!name) return fail(c, E_PARAM); const char *s = strrchr(name, '\\') ? strrchr(name, '\\') + 1 : name; u32 *n = P(u32, 3); Sid o; bool small = false;
    for (int i = 0; i < SID_NAMES; i++) if (!cmpi(s, sid_names[i].name)) { sid_parse(sid_names[i].sid, &o); u32 cap = *n; *n = sid_len(&o); if (cap < *n || !P(void, 2)) small = true; else memcpy(P(void, 2), &o, *n); acct_put(P(void, 4), P(u32, 5), sid_names[i].domain, w, &small); if (small) return fail(c, E_SMALLBUF); *P(u32, 6) = (u32)sid_names[i].use; return 1; }
    return fail(c, 1332);
}

// ======== token ========

static const char *const priv_names[] = { [2] = "SeCreateTokenPrivilege", "SeAssignPrimaryTokenPrivilege", "SeLockMemoryPrivilege", "SeIncreaseQuotaPrivilege", "SeMachineAccountPrivilege", "SeTcbPrivilege", "SeSecurityPrivilege", "SeTakeOwnershipPrivilege", "SeLoadDriverPrivilege", "SeSystemProfilePrivilege", "SeSystemtimePrivilege",
    "SeProfileSingleProcessPrivilege", "SeIncreaseBasePriorityPrivilege", "SeCreatePagefilePrivilege", "SeCreatePermanentPrivilege", "SeBackupPrivilege", "SeRestorePrivilege", "SeShutdownPrivilege", "SeDebugPrivilege", "SeAuditPrivilege", "SeSystemEnvironmentPrivilege", "SeChangeNotifyPrivilege", "SeRemoteShutdownPrivilege",
    "SeUndockPrivilege", "SeSyncAgentPrivilege", "SeEnableDelegationPrivilege", "SeManageVolumePrivilege", "SeImpersonatePrivilege", "SeCreateGlobalPrivilege", "SeTrustedCredManAccessPrivilege", "SeRelabelPrivilege", "SeIncreaseWorkingSetPrivilege", "SeTimeZonePrivilege", "SeCreateSymbolicLinkPrivilege", "SeDelegateSessionUserImpersonatePrivilege" };
enum { PRIVS = sizeof priv_names / sizeof *priv_names };
#define PRIV_HELD (1ull << 5 | 0xffull << 8 | 0x3ull << 17 | 1ull << 19 | 1ull << 20 | 0xfull << 22 | 0x7ull << 28 | 0x7ull << 33) // quyền mà tài khoản quản trị có
#define PRIV_ON (1ull << 23 | 1ull << 29 | 1ull << 30)
typedef struct { Obj o; u32 type, level, integrity, access; _Atomic u64 on; bool restricted; } Token; // type 1 chính, 2 mạo danh
static void token_free(Obj *o) { free(o); }
static Token *token_make(const Token *from, u32 type, u32 level) { Token *t = calloc(1, sizeof *t); if (!t) die("hết bộ nhớ"); if (from) { *t = *from; t->on = atomic_load(&from->on); } else { t->integrity = 12288; t->on = PRIV_ON; } obj_init(&t->o, OBJ_OTHER, token_free); t->type = type; t->level = level; return t; }
static Token *process_token(void) { static Token *t; static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER; pthread_mutex_lock(&mu); if (!t) { t = token_make(NULL, 1, 0); process_obj_keep(&t->o); } pthread_mutex_unlock(&mu); return t; }
static __thread Token *thread_token;
static u64 token_handle(Token *t) { obj_ref(&t->o); return handle_new(&t->o); }
static Token *token_get(Cpu *c, u64 h) { // -4, -5, -6: token hiện tại, không cần mở
    if (h == (u64)-4 || h == (u64)-6 || h == (u64)-5) { Token *t = h == (u64)-4 || !thread_token ? process_token() : thread_token; obj_ref(&t->o); return t; }
    Token *t = (Token *)handle_get(h, OBJ_OTHER); if (t && t->o.destroy != token_free) { obj_put(&t->o); set_err(c, E_HANDLE); return NULL; } return t;
}
F(OpenProcessToken) { if (!P(u64, 2)) return fail(c, E_PARAM); *P(u64, 2) = token_handle(process_token()); return 1; } // tiến trình khác cũng cùng một người dùng
F(OpenThreadToken) { if (!thread_token) return fail(c, 1008); *P(u64, 3) = token_handle(thread_token); return 1; }
static u32 token_info(Token *t, u32 cls, u64 at, u32 cap, u32 *ret) { // NTSTATUS
    u8 b[1600] = { 0 }; u32 n = 4; const Sid *user = sid_user();
    #define PUT_SID(s) do { Sid s_ = (s); memcpy(b + n, &s_, sid_len(&s_)); n += sid_len(&s_); } while (0)
    #define PTR(off) (*(u64 *)(void *)(b + (off)) = at + n)
    if (cls == 1) { n = 16; PTR(0); PUT_SID(*user); }
    else if (cls == 4) { n = 8; PTR(0); PUT_SID(sid_make("BA")); }
    else if (cls == 5) { n = 8; PTR(0); PUT_SID(sid_make("S-1-5-21-0-1447642960-1-513")); }
    else if (cls == 2 || cls == 28) { // nhóm
        static const struct { const char *s; u32 a; } g[] = { { "S-1-5-21-0-1447642960-1-513", 7 }, { "S-1-1-0", 7 }, { "S-1-5-32-544", 15 }, { "S-1-5-32-545", 7 }, { "S-1-5-4", 7 }, { "S-1-5-11", 7 }, { "S-1-5-15", 7 }, { "S-1-2-0", 7 }, { "S-1-5-5-0-1001", 0xC0000007 }, { "S-1-16-12288", 0x60 } };
        u32 from = cls == 28 ? 8 : 0, to = cls == 28 ? 9 : 10; *(u32 *)(void *)b = to - from; n = 8 + 16 * (to - from); for (u32 i = from; i < to; i++) { PTR(8 + 16 * (i - from)); *(u32 *)(void *)(b + 16 + 16 * (i - from)) = g[i].a; if (i == 9) { char l[32]; snprintf(l, sizeof l, "S-1-16-%u", t->integrity); PUT_SID(sid_make(l)); } else PUT_SID(sid_make(g[i].s)); }
    }
    else if (cls == 3) { u32 k = 0; for (u32 i = 2; i < PRIVS; i++) if (PRIV_HELD >> i & 1) { u32 e[3] = { i, 0, (atomic_load(&t->on) >> i & 1 ? 2 : 0) | (PRIV_ON >> i & 1) }; memcpy(b + 4 + 12 * k++, e, 12); } *(u32 *)(void *)b = k; n = 4 + 12 * k; }
    else if (cls == 6) { n = 8; PTR(0); u8 *acl = b + n; u32 z = 8; static const char *const who[] = { "S-1-5-18", "S-1-5-32-544" }; for (int i = 0; i < 2; i++) { Sid s = sid_make(who[i]); u32 e = 8 + sid_len(&s), m = 0x10000000; acl[z + 2] = (u8)e; memcpy(acl + z + 4, &m, 4); memcpy(acl + z + 8, &s, sid_len(&s)); z += e; } acl[0] = 2; acl[2] = (u8)z; acl[4] = 2; n += z; }
    else if (cls == 7) { n = 16; memcpy(b, "User32 ", 7); *(u32 *)(void *)(b + 8) = 1000; }
    else if (cls == 8) *(u32 *)(void *)b = t->type;
    else if (cls == 9) { if (t->type != 2) return 0xC0000003u; *(u32 *)(void *)b = t->level; }
    else if (cls == 10) { n = 56; *(u32 *)(void *)b = (u32)(u64)t; *(u32 *)(void *)(b + 8) = 1001; *(u64 *)(void *)(b + 16) = ~0ull >> 1; *(u32 *)(void *)(b + 24) = t->type; *(u32 *)(void *)(b + 28) = t->level; *(u32 *)(void *)(b + 40) = 10; *(u32 *)(void *)(b + 44) = 20; *(u32 *)(void *)(b + 48) = 1; }
    else if (cls == 11 || cls == 30) { n = 8; }
    else if (cls == 12) *(u32 *)(void *)b = 1;
    else if (cls == 17) { n = 8; *(u32 *)(void *)b = 999; }
    else if (cls == 18) *(u32 *)(void *)b = 1; // TokenElevationTypeDefault
    else if (cls == 19) return 0xC000005Fu; // không có token đi kèm
    else if (cls == 20) {
        // TokenElevation requires an exact ULONG length, even for oversized buffers.
        if (cap != sizeof(u32)) {
            if (ret) *ret = sizeof(u32);
            return 0xC0000004u; // STATUS_INFO_LENGTH_MISMATCH
        }
        *(u32 *)(void *)b = 1;
    }
    else if (cls == 21) *(u32 *)(void *)b = t->restricted;
    else if (cls == 23 || cls == 24 || cls == 26 || cls == 29 || cls == 15 || cls == 32 || cls == 40 || cls == 42) *(u32 *)(void *)b = 0;
    else if (cls == 25) { char l[32]; n = 16; PTR(0); *(u32 *)(void *)(b + 8) = 0x60; snprintf(l, sizeof l, "S-1-16-%u", t->integrity); PUT_SID(sid_make(l)); }
    else if (cls == 27) *(u32 *)(void *)b = 1;
    else if (cls == 31) { n = 8; }
    else return NTS_PARAM;
    if (ret) *ret = n;
    if (cap < n || !at) return NTS_SMALL;
    memcpy((void *)at, b, n); return 0;
}
F(GetTokenInformation) { Token *t = token_get(c, arg(c, 0)); if (!t) return 0; u32 e = token_info(t, U32(1), arg(c, 2), U32(3), P(u32, 4)); obj_put(&t->o); return e ? fail(c, nt_to_win(e)) : 1; }
F(NtQueryInformationToken) { Token *t = token_get(c, arg(c, 0)); if (!t) return NTS_HANDLE; u32 e = token_info(t, U32(1), arg(c, 2), U32(3), P(u32, 4)); obj_put(&t->o); return e; }
F(NtOpenProcessToken) { *P(u64, 2) = token_handle(process_token()); return 0; }
F(NtOpenProcessTokenEx) { *P(u64, 3) = token_handle(process_token()); return 0; }
F(NtOpenThreadToken) { if (!thread_token) return 0xC000007Cu; *P(u64, 3) = token_handle(thread_token); return 0; }
F(NtOpenThreadTokenEx) { if (!thread_token) return 0xC000007Cu; *P(u64, 4) = token_handle(thread_token); return 0; }
F(SetTokenInformation) { Token *t = token_get(c, arg(c, 0)); if (!t) return 0; u32 cls = U32(1); u64 r = 1; if (cls == 25) { const u8 *s = *P(u8 *, 2); if (sid_ok(s) && s[1] == 1) { u32 v; memcpy(&v, s + 8, 4); if (v <= t->integrity) t->integrity = v; else r = fail(c, 1314); } else r = fail(c, 1337); } else if (cls != 12 && cls != 4 && cls != 5 && cls != 6 && cls != 23 && cls != 24 && cls != 26) r = fail(c, E_PARAM); obj_put(&t->o); return r; }
static int priv_find(const char *s) { for (int i = 2; s && i < PRIVS; i++) if (!cmpi(s, priv_names[i])) return i; return 0; }
AW(LookupPrivilegeValue) { STR(s, 1); int i = priv_find(s); if (!i) return fail(c, 1313); *P(u64, 2) = (u64)i; return 1; }
AW(LookupPrivilegeName) { u32 i = *P(u32, 1); bool small = false; if (i < 2 || i >= PRIVS || P(u32, 1)[1]) return fail(c, 1313); acct_put(P(void, 2), P(u32, 3), priv_names[i], w, &small); return small ? fail(c, E_SMALLBUF) : 1; }
AW(LookupPrivilegeDisplayName) { STR(s, 1); int i = priv_find(s); bool small = false; if (!i) return fail(c, 1313); acct_put(P(void, 2), P(u32, 3), priv_names[i], w, &small); if (P(u32, 4)) *P(u32, 4) = 0x409; return small ? fail(c, E_SMALLBUF) : 1; }
static bool priv_adjust(Token *t, bool all_off, const u32 *want, u32 *prev, u32 *plen, bool *missing, u32 cap) { // false: chỗ cho trạng thái cũ quá nhỏ
    u64 on = atomic_load(&t->on), old = on; u32 k = 0; *missing = false; u32 changed[PRIVS * 3];
    if (all_off) on = 0; else for (u32 i = 0; want && i < want[0]; i++) { const u32 *e = want + 1 + 3 * i; if (e[1] || e[0] >= PRIVS || !(PRIV_HELD >> e[0] & 1)) { *missing = true; continue; } on = e[2] & 2 ? on | 1ull << e[0] : on & ~(1ull << e[0]); }
    for (u32 i = 0; i < PRIVS; i++) if ((on ^ old) >> i & 1) { changed[3 * k] = i; changed[3 * k + 1] = 0; changed[3 * k + 2] = old >> i & 1 ? 2 : 0; k++; }
    if (plen) *plen = 4 + 12 * k;
    if (prev) { if (cap < 4 + 12 * k) return false; prev[0] = k; memcpy(prev + 1, changed, 12 * k); }
    atomic_store(&t->on, on); return true;
}
F(AdjustTokenPrivileges) { Token *t = token_get(c, arg(c, 0)); bool miss; if (!t) return 0; bool ok = priv_adjust(t, U32(1), P(u32, 2), P(u32, 4), P(u32, 5), &miss, U32(3)); obj_put(&t->o); if (!ok) return fail(c, E_SMALLBUF); set_err(c, miss ? 1300 : 0); return 1; }
F(NtAdjustPrivilegesToken) { Token *t = token_get(c, arg(c, 0)); bool miss; if (!t) return NTS_HANDLE; bool ok = priv_adjust(t, U32(1), P(u32, 2), P(u32, 4), P(u32, 5), &miss, U32(3)); obj_put(&t->o); return !ok ? NTS_SMALL : miss ? 0x106 : 0; }
F(RtlAdjustPrivilege) { // (quyền, bật, luồng, *cũ)
    u32 want[4] = { 1, U32(0), 0, U32(1) & 0xff ? 2 : 0 }; Token *t = U32(2) & 0xff && thread_token ? thread_token : process_token(); u8 was = atomic_load(&t->on) >> (U32(0) & 63) & 1; bool miss; priv_adjust(t, false, want, NULL, NULL, &miss, 0); if (miss) return 0xC0000061u; if (P(u8, 3)) *P(u8, 3) = was; return 0;
}
F(PrivilegeCheck) { Token *t = token_get(c, arg(c, 0)); u32 *s = P(u32, 1), have = 0; if (!t) return 0; for (u32 i = 0; i < s[0]; i++) { u32 *e = s + 2 + 3 * i; if (!e[1] && e[0] < PRIVS && atomic_load(&t->on) >> e[0] & 1) { have++; e[2] |= 0x80000000u; } } *P(u32, 2) = s[1] & 1 ? have == s[0] : have > 0; obj_put(&t->o); return 1; }
static bool token_member(const void *sid) { static const char *const in[] = { USER_SID, "S-1-5-21-0-1447642960-1-513", "S-1-1-0", "S-1-5-32-544", "S-1-5-32-545", "S-1-5-4", "S-1-5-11", "S-1-5-15", "S-1-2-0", "S-1-5-5-0-1001" }; char b[256]; if (!sid_ok(sid)) return false; sid_text(sid, b, sizeof b); for (size_t i = 0; i < sizeof in / sizeof *in; i++) if (!strcmp(b, in[i])) return true; return false; }
F(CheckTokenMembership) { if (!sid_ok(P(void, 1))) return fail(c, 1337); *P(u32, 2) = token_member(P(void, 1)); return 1; }
F(CheckTokenMembershipEx) { if (!sid_ok(P(void, 1))) return fail(c, 1337); *P(u32, 3) = token_member(P(void, 1)); return 1; }
F(DuplicateToken) { Token *t = token_get(c, arg(c, 0)); if (!t) return 0; *P(u64, 2) = handle_new(&token_make(t, 2, U32(1))->o); obj_put(&t->o); return 1; }
F(DuplicateTokenEx) { Token *t = token_get(c, arg(c, 0)); if (!t) return 0; if (U32(4) != 1 && U32(4) != 2) { obj_put(&t->o); return fail(c, E_PARAM); } *P(u64, 5) = handle_new(&token_make(t, U32(4), U32(3))->o); obj_put(&t->o); return 1; }
F(CreateRestrictedToken) { Token *t = token_get(c, arg(c, 0)), *n; if (!t) return 0; n = token_make(t, 1, 0); n->restricted = U32(6) > 0; if (U32(1) & 1) n->on &= 1ull << 23; *P(u64, 8) = handle_new(&n->o); obj_put(&t->o); return 1; }
F(IsTokenRestricted) { Token *t = token_get(c, arg(c, 0)); if (!t) return 0; bool r = t->restricted; obj_put(&t->o); return r; }
static void impersonate(Token *t) { if (t) obj_ref(&t->o); if (thread_token) obj_put(&thread_token->o); thread_token = t; }
F(ImpersonateSelf) { Token *t = token_make(process_token(), 2, U32(0)); impersonate(t); obj_put(&t->o); return 1; }
F(ImpersonateLoggedOnUser) { Token *t = token_get(c, arg(c, 0)); if (!t) return 0; impersonate(t); obj_put(&t->o); return 1; }
F(ImpersonateAnonymousToken) { return fail(c, E_ACCESS); }
F(RevertToSelf) { impersonate(NULL); return 1; }
F(SetThreadToken) { if (arg(c, 0)) return fail(c, E_NOTSUPPORTED); if (!arg(c, 1)) { impersonate(NULL); return 1; } return f_ImpersonateLoggedOnUser((c->r[RCX] = arg(c, 1), c)); }
AW(LogonUser) { (void)w; return fail(c, 1326); } // ERROR_LOGON_FAILURE: không có mật khẩu nào để so
F(IsUserAnAdmin) { return 1; }

// ======== ACL ========

typedef struct { u8 rev, z0; u16 size, count, z1; } Acl;
static u32 acl_used(const Acl *a) { u32 at = 8; for (u32 i = 0; i < a->count && at + 4 <= a->size; i++) { u16 n; memcpy(&n, (const u8 *)a + at + 2, 2); if (n < 4 || at + n > a->size) return 0; at += n; } return at; }
static u8 *acl_at(Acl *a, u32 i) { u32 at = 8; for (; i < a->count && at + 4 <= a->size; i--) { u16 n; if (!i) return (u8 *)a + at; memcpy(&n, (u8 *)a + at + 2, 2); if (n < 4) return NULL; at += n; } return NULL; }
F(InitializeAcl) { Acl *a = P(Acl, 0); if (U32(1) < 8) return fail(c, E_SMALLBUF); if (U32(1) > 0xffff || (U32(2) != 2 && U32(2) != 4)) return fail(c, E_PARAM); *a = (Acl){ (u8)U32(2), 0, (u16)U32(1), 0, 0 }; return 1; }
F(IsValidAcl) { Acl *a = P(Acl, 0); return a && a->rev >= 2 && a->rev <= 4 && a->size >= 8 && acl_used(a); }
static u64 ace_add(Cpu *c, Acl *a, u8 type, u32 flags, u32 mask, const void *sid) {
    if (!sid_ok(sid)) return fail(c, 1337);
    u32 at = a ? acl_used(a) : 0, n = 8 + sid_len(sid); if (!at) return fail(c, 1336); // ERROR_INVALID_ACL
    if (at + n > a->size) return fail(c, 1344); // ERROR_ALLOTTED_SPACE_EXCEEDED
    u8 *p = (u8 *)a + at; p[0] = type; p[1] = (u8)flags; p[2] = (u8)n; p[3] = (u8)(n >> 8); memcpy(p + 4, &mask, 4); memcpy(p + 8, sid, sid_len(sid)); a->count++; return 1;
}
F(AddAccessAllowedAce) { return ace_add(c, P(Acl, 0), 0, 0, U32(2), P(void, 3)); }
F(AddAccessAllowedAceEx) { return ace_add(c, P(Acl, 0), 0, U32(2), U32(3), P(void, 4)); }
F(AddAccessDeniedAce) { return ace_add(c, P(Acl, 0), 1, 0, U32(2), P(void, 3)); }
F(AddAccessDeniedAceEx) { return ace_add(c, P(Acl, 0), 1, U32(2), U32(3), P(void, 4)); }
F(AddMandatoryAce) { return ace_add(c, P(Acl, 0), 0x11, U32(2), U32(3), P(void, 4)); }
F(AddAuditAccessAce) { return ace_add(c, P(Acl, 0), 2, (U32(4) ? 0x40 : 0) | (U32(5) ? 0x80 : 0), U32(2), P(void, 3)); }
F(AddAce) { // (acl, bản, chỗ chèn, danh sách, cỡ)
    Acl *a = P(Acl, 0); u32 at = acl_used(a), n = U32(4), k = 0, to = at; const u8 *s = P(u8, 3); if (!at) return fail(c, 1336);
    for (u32 i = 0; i + 4 <= n;) { u16 z; memcpy(&z, s + i + 2, 2); if (z < 4 || i + z > n) return fail(c, E_PARAM); i += z; k++; }
    if (at + n > a->size) return fail(c, 1344);
    u8 *q = U32(2) == ~0u ? NULL : acl_at(a, U32(2)); if (q) to = (u32)(q - (u8 *)a);
    memmove((u8 *)a + to + n, (u8 *)a + to, at - to); memcpy((u8 *)a + to, s, n); a->count = (u16)(a->count + k); return 1;
}
F(GetAce) { u8 *p = arg(c, 0) ? acl_at(P(Acl, 0), U32(1)) : NULL; if (!p) return fail(c, E_PARAM); *P(u64, 2) = (u64)p; return 1; }
F(DeleteAce) { Acl *a = P(Acl, 0); u8 *p = acl_at(a, U32(1)); u16 n; if (!p) return fail(c, E_PARAM); memcpy(&n, p + 2, 2); u32 at = acl_used(a); memmove(p, p + n, at - (u32)(p - (u8 *)a) - n); a->count--; return 1; }
F(FindFirstFreeAce) { Acl *a = P(Acl, 0); u32 at = acl_used(a); *P(u64, 1) = at && at + 4 <= a->size ? (u64)a + at : 0; return at ? 1 : fail(c, 1336); }
F(GetAclInformation) { Acl *a = P(Acl, 0); u32 at = a ? acl_used(a) : 0, cap = U32(2), *o = P(u32, 1); if (!at) return fail(c, 1336); if (U32(3) == 1) { if (cap < 4) return fail(c, E_SMALLBUF); o[0] = a->rev; return 1; } if (U32(3) != 2) return fail(c, E_PARAM); if (cap < 12) return fail(c, E_SMALLBUF); o[0] = a->count; o[1] = at; o[2] = a->size - at; return 1; }
F(SetAclInformation) { return 1; }

// ======== bộ mô tả bảo mật ========

// Dạng tuyệt đối 40 byte có con trỏ, dạng gói có độ lệch 32 bit; bit 0x8000 của control phân biệt
enum { SD_OWNER, SD_GROUP, SD_SACL, SD_DACL };
static u16 sd_ctl(const u8 *s) { u16 v; memcpy(&v, s + 2, 2); return v; }
static void *sd_part(const u8 *s, int i) { if (sd_ctl(s) & 0x8000) { u32 o; memcpy(&o, s + 4 + 4 * i, 4); return o ? (u8 *)(u64)s + o : NULL; } u64 p; memcpy(&p, s + 8 + 8 * i, 8); return (void *)p; }
static u32 part_len(const void *p, int i) { return !p ? 0 : i < SD_SACL ? sid_len(p) : ((const Acl *)p)->size; }
static u32 sd_size(const u8 *s) { u32 n = sd_ctl(s) & 0x8000 ? 20 : 40; if (n == 20) for (int i = 0; i < 4; i++) n += (part_len(sd_part(s, i), i) + 3) & ~3u; return n; }
static u32 sd_pack(void *const part[4], u16 ctl, u8 *o, u32 cap) { // trả cỡ cần; chỉ ghi khi đủ chỗ
    u32 n = 20, at[4]; for (int i = 0; i < 4; i++) { at[i] = part[i] ? n : 0; n += (part_len(part[i], i) + 3) & ~3u; }
    if (cap < n || !o) return n;
    memset(o, 0, n); o[0] = 1; ctl |= 0x8000; memcpy(o + 2, &ctl, 2); memcpy(o + 4, at, 16); for (int i = 0; i < 4; i++) if (part[i]) memcpy(o + at[i], part[i], part_len(part[i], i)); return n;
}
F(InitializeSecurityDescriptor) { memset(P(void, 0), 0, 40); P(u8, 0)[0] = 1; return 1; }
static u64 sd_set(Cpu *c, int i, u16 present, u16 deflt, bool on, u64 v, bool def) { u8 *s = P(u8, 0); u16 k = sd_ctl(s); if (k & 0x8000) return fail(c, 1338); k = (u16)((k & ~(present | deflt)) | (on ? present : 0) | (def ? deflt : 0)); memcpy(s + 2, &k, 2); if (!on) v = 0; memcpy(s + 8 + 8 * i, &v, 8); return 1; }
F(SetSecurityDescriptorDacl) { return sd_set(c, SD_DACL, 4, 8, U32(1), arg(c, 2), U32(3)); }
F(SetSecurityDescriptorSacl) { return sd_set(c, SD_SACL, 0x10, 0x20, U32(1), arg(c, 2), U32(3)); }
F(SetSecurityDescriptorOwner) { return sd_set(c, SD_OWNER, 0, 1, true, arg(c, 1), U32(2)); }
F(SetSecurityDescriptorGroup) { return sd_set(c, SD_GROUP, 0, 2, true, arg(c, 1), U32(2)); }
F(SetSecurityDescriptorControl) { u8 *s = P(u8, 0); u16 k = sd_ctl(s), m = (u16)U32(1); if (m & ~0x3f00) return fail(c, E_PARAM); k = (u16)((k & ~m) | (U32(2) & m)); memcpy(s + 2, &k, 2); return 1; }
static u64 sd_get_acl(Cpu *c, int i, u16 present, u16 deflt) { const u8 *s = P(u8, 0); u16 k = sd_ctl(s); if (!s) return fail(c, 1338); *P(u32, 1) = !!(k & present); if (k & present) { *P(u64, 2) = (u64)sd_part(s, i); *P(u32, 3) = !!(k & deflt); } return 1; }
F(GetSecurityDescriptorDacl) { return sd_get_acl(c, SD_DACL, 4, 8); }
F(GetSecurityDescriptorSacl) { return sd_get_acl(c, SD_SACL, 0x10, 0x20); }
F(GetSecurityDescriptorOwner) { const u8 *s = P(u8, 0); *P(u64, 1) = (u64)sd_part(s, SD_OWNER); if (P(u32, 2)) *P(u32, 2) = sd_ctl(s) & 1; return 1; }
F(GetSecurityDescriptorGroup) { const u8 *s = P(u8, 0); *P(u64, 1) = (u64)sd_part(s, SD_GROUP); if (P(u32, 2)) *P(u32, 2) = !!(sd_ctl(s) & 2); return 1; }
F(GetSecurityDescriptorControl) { *P(u16, 1) = sd_ctl(P(u8, 0)); *P(u32, 2) = P(u8, 0)[0]; return 1; }
F(GetSecurityDescriptorLength) { return sd_size(P(u8, 0)); }
F(IsValidSecurityDescriptor) { return P(u8, 0) && P(u8, 0)[0] == 1; }
F(MakeSelfRelativeSD) { const u8 *s = P(u8, 0); u32 *n = P(u32, 2), cap = *n; if (sd_ctl(s) & 0x8000) return fail(c, 1338); void *p[4]; for (int i = 0; i < 4; i++) p[i] = sd_part(s, i); *n = sd_pack(p, sd_ctl(s), P(u8, 1), cap); return cap >= *n && P(u8, 1) ? 1 : fail(c, E_SMALLBUF); }
F(MakeAbsoluteSD) { // (gói, sd, *n, dacl, *n, sacl, *n, chủ, *n, nhóm, *n)
    const u8 *s = P(u8, 0); static const int order[4] = { SD_DACL, SD_SACL, SD_OWNER, SD_GROUP }; bool small = !P(void, 1) || *P(u32, 2) < 40; *P(u32, 2) = 40; if (!(sd_ctl(s) & 0x8000)) return fail(c, 1338);
    for (int i = 0; i < 4; i++) { u32 need = part_len(sd_part(s, order[i]), order[i]), *n = P(u32, 4 + 2 * i); if (*n < need || (need && !arg(c, 3 + 2 * i))) small = true; *n = need; }
    if (small) return fail(c, E_SMALLBUF);
    u8 *o = P(u8, 1); u16 k = sd_ctl(s) & 0x7fff; memset(o, 0, 40); o[0] = 1; memcpy(o + 2, &k, 2); for (int i = 0; i < 4; i++) { void *p = sd_part(s, order[i]); if (p) { u64 q = arg(c, 3 + 2 * i); memcpy((void *)q, p, part_len(p, order[i])); memcpy(o + 8 + 8 * order[i], &q, 8); } } return 1;
}
static const struct { const char *two; u32 mask; } sd_rights[] = { { "GA", 0x10000000 }, { "GR", 0x80000000 }, { "GW", 0x40000000 }, { "GX", 0x20000000 }, { "RC", 0x20000 }, { "SD", 0x10000 }, { "WD", 0x40000 }, { "WO", 0x80000 }, { "FA", 0x1F01FF }, { "FR", 0x120089 }, { "FW", 0x120116 }, { "FX", 0x1200A0 }, { "KA", 0xF003F }, { "KR", 0x20019 }, { "KW", 0x20006 }, { "KX", 0x20019 }, { "NR", 2 }, { "NW", 1 }, { "NX", 4 },
    { "CC", 1 }, { "DC", 2 }, { "LC", 4 }, { "SW", 8 }, { "RP", 0x10 }, { "WP", 0x20 }, { "DT", 0x40 }, { "LO", 0x80 }, { "CR", 0x100 } };
static const char ace_flags[] = "OICINPIOIDSAFA"; // thứ tự bit 1, 2, 4, 8, 0x10, 0x40, 0x80
static const struct { const char *t; u8 type; } ace_types[] = { { "A", 0 }, { "D", 1 }, { "AU", 2 }, { "ML", 0x11 } };
static const char *sddl_acl(const char *s, Acl **out, u16 *ctl, bool sacl) {
    u8 *b = calloc(1, 65536); u32 at = 8, n = 0; Acl *a = (Acl *)b;
    while (*s && *s != '(' && !(s[1] == ':')) { if (*s == 'P') { *ctl |= sacl ? 0x2000 : 0x1000; s++; } else if (!strncmp(s, "AI", 2)) { *ctl |= sacl ? 0x800 : 0x400; s += 2; } else if (!strncmp(s, "AR", 2)) { *ctl |= sacl ? 0x200 : 0x100; s += 2; } else if (!strncmp(s, "NO_ACCESS_CONTROL", 17)) { free(b); *out = NULL; return s + 17; } else goto bad; }
    while (*s == '(') {
        char f[6][200] = { "" }; int i = 0; size_t k = 0; for (s++; *s && *s != ')'; s++) { if (*s == ';') { if (++i > 5) goto bad; k = 0; } else if (k < 199) { f[i][k++] = *s; f[i][k] = 0; } } if (*s++ != ')' || i != 5) goto bad;
        int type = -1; for (size_t j = 0; j < 4; j++) if (!strcmp(f[0], ace_types[j].t)) type = ace_types[j].type; if (type < 0) goto bad;
        u8 fl = 0; for (char *p = f[1]; *p; p += 2) { int hit = -1; for (int j = 0; j < 7; j++) if (p[1] && !strncmp(p, ace_flags + 2 * j, 2)) hit = j; if (hit < 0) goto bad; fl |= (u8)(hit < 5 ? 1 << hit : 0x40 << (hit - 5)); }
        u32 mask = 0; if (f[2][0] >= '0' && f[2][0] <= '9') mask = (u32)strtoul(f[2], NULL, 0); else for (char *p = f[2]; *p; p += 2) { bool hit = false; for (size_t j = 0; j < sizeof sd_rights / sizeof *sd_rights && !hit; j++) if (p[1] && !strncmp(p, sd_rights[j].two, 2)) { mask |= sd_rights[j].mask; hit = true; } if (!hit) goto bad; }
        Sid sid; const char *e = sid_parse(f[5], &sid); if (!e || *e) goto bad; u32 z = 8 + sid_len(&sid); if (at + z > 65000) goto bad; b[at] = (u8)type; b[at + 1] = fl; b[at + 2] = (u8)z; memcpy(b + at + 4, &mask, 4); memcpy(b + at + 8, &sid, z - 8); at += z; n++;
    }
    *a = (Acl){ 2, 0, (u16)at, (u16)n, 0 }; *out = a; return s;
bad: free(b); return NULL;
}
AW(ConvertStringSecurityDescriptorToSecurityDescriptor) {
    char *s0; if (!arg(c, 0) || !P(u64, 2)) return fail(c, E_PARAM); s0 = w ? w2a_dup(P(u16, 0), -1) : strdup(P(char, 0)); const char *s = s0; Sid own, grp; void *part[4] = { 0 }; u16 ctl = 0;
    while (s && *s) {
        while (*s == ' ') s++;
        if (!*s) break;
        if (s[1] != ':') s = NULL; else if (*s == 'O') { s = sid_parse(s + 2, &own); part[SD_OWNER] = &own; } else if (*s == 'G') { s = sid_parse(s + 2, &grp); part[SD_GROUP] = &grp; } else if (*s == 'D') { s = sddl_acl(s + 2, (Acl **)&part[SD_DACL], &ctl, false); ctl |= 4; } else if (*s == 'S') { s = sddl_acl(s + 2, (Acl **)&part[SD_SACL], &ctl, true); ctl |= 0x10; } else s = NULL;
    }
    u64 r = 1; if (s) { u32 n = sd_pack(part, ctl, NULL, 0); u8 *o = heap_alloc(&proc_heap, n, false); sd_pack(part, ctl, o, n); *P(u64, 2) = (u64)o; if (P(u32, 3)) *P(u32, 3) = n; } else r = fail(c, 1336);
    free(part[SD_DACL]); free(part[SD_SACL]); free(s0); return r;
}
static void sid_short(const void *sid, char *o, size_t cap) { sid_text(sid, o, cap); for (int i = 0; i < SID_NAMES; i++) if (sid_names[i].two[0] && !strcmp(o, sid_names[i].sid)) snprintf(o, cap, "%s", sid_names[i].two); }
static size_t acl_text(Acl *a, u16 ctl, bool sacl, char *o, size_t cap) {
    size_t n = (size_t)snprintf(o, cap, "%c:%s%s%s", sacl ? 'S' : 'D', ctl & (sacl ? 0x2000 : 0x1000) ? "P" : "", ctl & (sacl ? 0x200 : 0x100) ? "AR" : "", ctl & (sacl ? 0x800 : 0x400) ? "AI" : ""); if (!a) return n + (size_t)snprintf(o + n, cap - n, "NO_ACCESS_CONTROL");
    for (u32 i = 0; i < a->count && n + 320 < cap; i++) {
        u8 *p = acl_at(a, i); u32 m; if (!p) break; const char *t = p[0] == 0 ? "A" : p[0] == 1 ? "D" : p[0] == 2 ? "AU" : p[0] == 0x11 ? "ML" : NULL; if (!t) continue; memcpy(&m, p + 4, 4);
        n += (size_t)snprintf(o + n, cap - n, "(%s;", t); for (int j = 0; j < 7; j++) if (p[1] >> (j < 5 ? j : j + 1) & 1) n += (size_t)snprintf(o + n, cap - n, "%.2s", ace_flags + 2 * j);
        const char *two = NULL; for (size_t j = 0; j < 19; j++) if (sd_rights[j].mask == m && (p[0] == 0x11) == (sd_rights[j].two[0] == 'N')) { two = sd_rights[j].two; break; }
        char s[256]; sid_short(p + 8, s, sizeof s); n += two ? (size_t)snprintf(o + n, cap - n, ";%s;;;%s)", two, s) : (size_t)snprintf(o + n, cap - n, ";0x%x;;;%s)", m, s);
    }
    return n;
}
AW(ConvertSecurityDescriptorToStringSecurityDescriptor) { // (sd, bản, phần, *chữ, *cỡ)
    const u8 *s = P(u8, 0); u32 what = U32(2); char *o = malloc(65536), t[256]; size_t n = 0; o[0] = 0; if (!s || !P(u64, 3)) { free(o); return fail(c, E_PARAM); }
    if (what & 1 && sd_part(s, SD_OWNER)) { sid_short(sd_part(s, SD_OWNER), t, sizeof t); n += (size_t)snprintf(o + n, 65536 - n, "O:%s", t); } if (what & 2 && sd_part(s, SD_GROUP)) { sid_short(sd_part(s, SD_GROUP), t, sizeof t); n += (size_t)snprintf(o + n, 65536 - n, "G:%s", t); }
    if (what & 4 && sd_ctl(s) & 4) n += acl_text(sd_part(s, SD_DACL), sd_ctl(s), false, o + n, 65536 - n);
    if (what & 0x18 && sd_ctl(s) & 0x10) n += acl_text(sd_part(s, SD_SACL), sd_ctl(s), true, o + n, 65536 - n);
    *P(u64, 3) = task_str(o, w); if (P(u32, 4)) *P(u32, 4) = (u32)n + 1; free(o); return 1;
}
// Đối tượng chưa ai đặt quyền thì đọc ra cùng một bộ mô tả: chủ là người dùng, ai trong máy cũng toàn quyền
static u8 *sd_with(u32 what, Acl *own_acl, u32 *size) { // người gọi free
    static const char *const who[] = { "S-1-5-18", "S-1-5-32-544", USER_SID }; u8 acl[256] = { 0 }; u32 at = 8; Sid own = *sid_user(), grp = sid_make("S-1-5-21-0-1447642960-1-513"); void *p[4] = { what & 1 ? &own : NULL, what & 2 ? &grp : NULL, NULL, what & 4 ? own_acl ? (void *)own_acl : acl : NULL };
    for (int i = 0; i < 3; i++) { Sid s = sid_make(who[i]); u32 m = 0x1F01FF, z = 8 + sid_len(&s); acl[at + 2] = (u8)z; memcpy(acl + at + 4, &m, 4); memcpy(acl + at + 8, &s, z - 8); at += z; }
    acl[0] = 2; acl[2] = (u8)at; acl[4] = 3; u32 n = sd_pack(p, what & 4 ? 4 : 0, NULL, 0); u8 *o = malloc(n); sd_pack(p, what & 4 ? 4 : 0, o, n); *size = n; return o;
}
static u8 *sd_default(u32 what, u32 *size) { return sd_with(what, NULL, size); }
// DACL chương trình đã đặt cho một đối tượng nhân (event, mutex, semaphore...): đọc lại thấy đúng bản đó, và mở lại theo tên thì phải qua nó.
// Bảng không giữ đối tượng: hàm huỷ của đối tượng được bọc để gỡ dòng của nó. Đối tượng dùng chung (nt_proc.c) nhận ra nhau qua ô của chúng; quyền chỉ có hiệu lực trong tiến trình đã đặt, tới khi handle dùng để đặt đóng lại.
extern const void *shared_slot(Obj *o);
static const void *sd_key(Obj *o) { return o->type == OBJ_SHARED ? shared_slot(o) : o; }
typedef struct ObjSd { struct ObjSd *next; Obj *o; const void *key; void (*destroy)(Obj *); Acl *acl; } ObjSd;
static ObjSd *obj_sds; static pthread_mutex_t obj_sd_mu = PTHREAD_MUTEX_INITIALIZER; static _Atomic int obj_sd_n;
static void obj_sd_gone(Obj *o) {
    void (*d)(Obj *) = NULL; pthread_mutex_lock(&obj_sd_mu); for (ObjSd **p = &obj_sds; *p; p = &(*p)->next) if ((*p)->o == o) { ObjSd *q = *p; *p = q->next; d = q->destroy; free(q->acl); free(q); atomic_fetch_sub(&obj_sd_n, 1); break; } pthread_mutex_unlock(&obj_sd_mu);
    if (d) d(o);
}
static Acl *key_acl(const void *key) { // bản sao, người gọi free; NULL: chưa ai đặt
    if (!atomic_load(&obj_sd_n)) return NULL; Acl *a = NULL; pthread_mutex_lock(&obj_sd_mu); for (ObjSd *q = obj_sds; q; q = q->next) if (q->key == key && q->acl) { a = malloc(q->acl->size); if (a) memcpy(a, q->acl, q->acl->size); break; } pthread_mutex_unlock(&obj_sd_mu); return a;
}
static Acl *obj_acl(Obj *o) { return key_acl(sd_key(o)); }
static void obj_acl_set(Obj *o, const Acl *a) { // NULL: ai cũng được
    Acl *k = a ? malloc(a->size) : NULL; if (k) memcpy(k, a, a->size); const void *key = sd_key(o); pthread_mutex_lock(&obj_sd_mu); ObjSd *q = obj_sds; while (q && q->key != key) q = q->next;
    if (!q && k) { q = calloc(1, sizeof *q); q->o = o; q->key = key; q->destroy = o->destroy; o->destroy = obj_sd_gone; q->next = obj_sds; obj_sds = q; atomic_fetch_add(&obj_sd_n, 1); }
    if (q) { free(q->acl); q->acl = k; } pthread_mutex_unlock(&obj_sd_mu);
}
static bool token_member(const void *sid);
bool obj_access_ok(const void *key, u32 want); bool obj_access_ok(const void *key, u32 want) { // luật của AccessCheck, chỉ với đối tượng đã đặt DACL. want ~0: toàn quyền trên event, mutex, semaphore
    Acl *a = key_acl(key); if (!a) return true; u32 got = 0x60000, deny = 0; if (want == ~0u || want & 0x10000000) want = 0x1F0003; if (want & 0x80000000) want |= 0x20000; if (want & 0x40000000) want |= 0x20002; if (want & 0x20000000) want |= 0x120000; const bool max = want & 0x02000000; want &= 0x1fffff;
    for (u32 i = 0; i < a->count; i++) { u8 *p = acl_at(a, i); u32 m; if (!p) break; if (p[1] & 8 || p[0] > 1 || !token_member(p + 8)) continue; memcpy(&m, p + 4, 4); if (m & 0x10000000) m |= 0x1fffff; if (p[0]) deny |= m & ~got; else got |= m & ~deny; }
    free(a); return max || (want & got) == want;
}
static u64 sd_copy(Cpu *c, u32 what, void *out, u32 cap, u32 *need) { u32 n; u8 *s = sd_default(what, &n); if (need) *need = n; bool ok = out && cap >= n; if (ok) memcpy(out, s, n); free(s); return ok ? 1 : fail(c, E_SMALLBUF); }
AW(GetFileSecurity) { STR(p, 0); char h[PMAX]; if (!host_of(c, p, h)) return 0; if (access(h, F_OK)) return fail(c, path_err(h)); return sd_copy(c, U32(1), P(void, 2), U32(3), P(u32, 4)); }
F(GetKernelObjectSecurity) {
    // Reflect the same guest token level as TokenIntegrityLevel. No host ACL changes.
    if (U32(1) == 0x10) {
        Token *t = token_get(c, arg(c, 0));
        if (t) {
            char label[32];
            snprintf(label, sizeof label, "S-1-16-%u", t->integrity);
            obj_put(&t->o);
            Sid sid = sid_make(label);
            // ACL revision 2, one SYSTEM_MANDATORY_LABEL_ACE with NO_WRITE_UP.
            u8 acl[28] = { 2,0,28,0,1,0,0,0, 0x11,0,20,0,1,0,0,0 };
            memcpy(acl + 16, &sid, 12);
            void *parts[4] = { [SD_SACL] = acl };
            u32 need = sd_pack(parts, 0x10, P(u8, 2), U32(3));
            if (P(u32, 4)) *P(u32, 4) = need;
            return P(u8, 2) && U32(3) >= need ? 1 : fail(c, E_SMALLBUF);
        }
    }
    if (U32(1) & 0x10) {
        if (P(u32, 4)) *P(u32, 4) = 0;
        return fail(c, 50); // ERROR_NOT_SUPPORTED
    }
    Obj *o = arg(c, 0) < ~0xffull ? handle_get(arg(c, 0), OBJ_ANY) : NULL; Acl *a = o ? obj_acl(o) : NULL; obj_put(o);
    if (a) { u32 n; u8 *s = sd_with(U32(1), a, &n); free(a); if (P(u32, 4)) *P(u32, 4) = n; const bool ok = P(void, 2) && U32(3) >= n; if (ok) memcpy(P(void, 2), s, n); free(s); return ok ? 1 : fail(c, E_SMALLBUF); }
    return sd_copy(c, U32(1), P(void, 2), U32(3), P(u32, 4));
}
F(GetUserObjectSecurity) { return sd_copy(c, *P(u32, 1), P(void, 2), U32(3), P(u32, 4)); }
F(NtQuerySecurityObject) { return sd_copy(c, U32(1), P(void, 2), U32(3), P(u32, 4)) ? 0 : NTS_SMALL; }
static u64 sd_info(Cpu *c, int first, Acl *acl) { // (…, phần, **chủ, **nhóm, **dacl, **sacl, **sd)
    static const int order[4] = { SD_OWNER, SD_GROUP, SD_DACL, SD_SACL }; u32 n; u8 *s = sd_with(U32(first), acl, &n), *o = heap_alloc(&proc_heap, n, false); memcpy(o, s, n); free(s); if (!P(u64, first + 5) && !P(u64, first + 1) && !P(u64, first + 2) && !P(u64, first + 3)) { heap_free(&proc_heap, o); return E_PARAM; }
    for (int i = 0; i < 4; i++) if (P(u64, first + 1 + i)) *P(u64, first + 1 + i) = (u64)sd_part(o, order[i]);
    if (P(u64, first + 5)) *P(u64, first + 5) = (u64)o;
    return 0;
}
AW(GetNamedSecurityInfo) { if (U32(1) == 1) { STR(p, 0); char h[PMAX]; if (!host_of(c, p, h)) return get_err(c); if (access(h, F_OK)) return path_err(h); } return sd_info(c, 2, NULL); }
F(GetSecurityInfo) { Obj *o = U32(1) == 6 ? handle_get(arg(c, 0), OBJ_ANY) : NULL; Acl *a = o ? obj_acl(o) : NULL; obj_put(o); const u64 e = sd_info(c, 2, a); free(a); return e; }
// Đặt quyền: nhận nhưng quyền thật vẫn là của Linux, nên chỉ báo lỗi khi tệp không có
AW(SetFileSecurity) { STR(p, 0); char h[PMAX]; if (!host_of(c, p, h)) return 0; return access(h, F_OK) ? fail(c, path_err(h)) : 1; }
AW(SetNamedSecurityInfo) { if (U32(1) == 1) { STR(p, 0); char h[PMAX]; if (!host_of(c, p, h)) return get_err(c); if (access(h, F_OK)) return path_err(h); } return 0; }
F(SetSecurityInfo) { // (handle, loại, phần, chủ, nhóm, dacl, sacl)
    if (U32(1) == 6 && U32(2) & 4) { Acl *a = P(Acl, 5); if (a && !acl_used(a)) return 1336; Obj *o = handle_get(arg(c, 0), OBJ_ANY); if (!o) return E_HANDLE; obj_acl_set(o, a); obj_put(o); }
    return 0;
}
F(SetKernelObjectSecurity) { // (handle, phần, sd)
    const u8 *d = P(u8, 2); if (!d) return fail(c, E_PARAM);
    if (U32(1) & 4) { Acl *a = sd_ctl(d) & 4 ? sd_part(d, SD_DACL) : NULL; if (a && !acl_used(a)) return fail(c, 1336); Obj *o = handle_get(arg(c, 0), OBJ_ANY); if (!o) return 0; obj_acl_set(o, a); obj_put(o); }
    return 1;
}
F(SetUserObjectSecurity) { return 1; }
F(NtSetSecurityObject) { return 0; }
typedef struct { u32 mask, mode, inherit, pad; u64 multi; u32 op, form, type, pad2; u64 name; } Explicit; // EXPLICIT_ACCESS 48 byte
static bool trustee_sid(const Explicit *e, bool w, Sid *o) { // form: 0 SID, 1 tên
    if (e->form == 0) { if (!sid_ok((void *)e->name)) return false; memset(o, 0, sizeof *o); memcpy(o, (void *)e->name, sid_len((void *)e->name)); return true; }
    if (e->form != 1 || !e->name) return false;
    char n[256]; if (w) w2a((u16 *)e->name, -1, n, sizeof n); else snprintf(n, sizeof n, "%s", (char *)e->name); const char *s = strrchr(n, '\\') ? strrchr(n, '\\') + 1 : n; if (!cmpi(s, "CURRENT_USER")) { *o = *sid_user(); return true; }
    for (int i = 0; i < SID_NAMES; i++) if (!cmpi(s, sid_names[i].name)) { sid_parse(sid_names[i].sid, o); return true; }
    const char *e2 = sid_parse(n, o); return e2 && !*e2;
}
AW(SetEntriesInAcl) { // (số, mục, acl cũ, **acl mới): cấm đứng trước, cho đứng sau, SET và REVOKE bỏ mục cũ của cùng người
    if (!arg(c, 3) || (U32(0) && !arg(c, 1))) return 87;
    if (U32(0) > 65536) return 1344;
    u32 n = U32(0); const Explicit *e = P(Explicit, 1); Acl *old = P(Acl, 2); u8 *b = calloc(1, 65536); u32 at = 8, cnt = 0; Sid *who = calloc(n + 1, sizeof *who); u32 err = 0;
    if (!b || !who) { free(b); free(who); return 8; }
    for (u32 i = 0; i < n && !err; i++) if (!trustee_sid(&e[i], w, &who[i])) err = 1332;
    for (int pass = 0; pass < 2 && !err; pass++) {
        for (u32 i = 0; i < n; i++) if ((e[i].mode == 3) == !pass && (e[i].mode == 1 || e[i].mode == 2 || e[i].mode == 3)) { u32 z = 8 + sid_len(&who[i]); if (at + z > 65000) { err = 1344; break; } b[at] = !pass; b[at + 1] = (u8)e[i].inherit; b[at + 2] = (u8)z; memcpy(b + at + 4, &e[i].mask, 4); memcpy(b + at + 8, &who[i], z - 8); at += z; cnt++; }
        for (u32 i = 0; old && i < old->count; i++) { u8 *p = acl_at(old, i); if (!p) break; if ((p[0] == 1) != !pass) continue; bool drop = false; for (u32 j = 0; j < n; j++) if ((e[j].mode == 2 || e[j].mode == 4) && sid_same(p + 8, &who[j])) drop = true; u16 z; memcpy(&z, p + 2, 2); if (drop || at + z > 65000) continue; memcpy(b + at, p, z); at += z; cnt++; }
    }
    if (!err) { u8 *o = heap_alloc(&proc_heap, at, false); *(Acl *)b = (Acl){ 2, 0, (u16)at, (u16)cnt, 0 }; memcpy(o, b, at); *P(u64, 3) = (u64)o; } free(b); free(who); return err;
}
static void trustee_put(u64 t, u32 form, u64 name) { memset((void *)t, 0, 32); *(u32 *)(t + 12) = form; *(u64 *)(t + 24) = name; }
F(BuildTrusteeWithSidW) { trustee_put(arg(c, 0), 0, arg(c, 1)); return 0; }
F(BuildTrusteeWithNameW) { trustee_put(arg(c, 0), 1, arg(c, 1)); return 0; }
#define f_BuildTrusteeWithSidA f_BuildTrusteeWithSidW
#define f_BuildTrusteeWithNameA f_BuildTrusteeWithNameW
F(BuildExplicitAccessWithNameW) { Explicit *e = P(Explicit, 0); *e = (Explicit){ .mask = U32(2), .mode = U32(3), .inherit = U32(4), .form = 1, .name = arg(c, 1) }; return 0; }
#define f_BuildExplicitAccessWithNameA f_BuildExplicitAccessWithNameW
F(MapGenericMask) { u32 *m = P(u32, 0), v = *m; const u32 *g = P(u32, 1); for (int i = 0; i < 4; i++) if (v >> (31 - i) & 1) v |= g[i]; *m = v & 0x0fffffff; return 0; }
F(AreAllAccessesGranted) { return (U32(0) & U32(1)) == U32(1); }
F(AreAnyAccessesGranted) { return !!(U32(0) & U32(1)); }
F(AccessCheck) { // (sd, token, quyền muốn, ánh xạ, bộ quyền, *cỡ, *được, *kết quả)
    const u8 *sd = P(u8, 0); u32 want = U32(2), got = 0, deny = 0; const u32 *g = P(u32, 3); bool max = want >> 25 & 1; if (P(u32, 5) && P(u32, 4)) { if (*P(u32, 5) < 8) { *P(u32, 5) = 20; return fail(c, E_SMALLBUF); } P(u32, 4)[0] = 0; P(u32, 4)[1] = 0; }
    Acl *a = sd_ctl(sd) & 4 ? sd_part(sd, SD_DACL) : NULL; if (!a) got = 0x1fffff | (g ? g[3] : 0); if (sd_part(sd, SD_OWNER) && token_member(sd_part(sd, SD_OWNER))) got |= 0x60000;
    for (u32 i = 0; a && i < a->count; i++) { u8 *p = acl_at(a, i); u32 m; if (!p) break; if (p[1] & 8 || p[0] > 1 || !token_member(p + 8)) continue; memcpy(&m, p + 4, 4); for (int k = 0; k < 4; k++) if (m >> (31 - k) & 1) m |= g[k]; if (p[0]) deny |= m & ~got; else got |= m & ~deny; }
    want &= 0x01ffffff; bool ok = max ? got != 0 : (want & got) == want; *P(u32, 6) = ok ? max ? got & 0x01ffffff : want : 0; *P(u32, 7) = ok; if (!ok) set_err(c, E_ACCESS); return 1;
}
F(IsValidRelativeSecurityDescriptor) { return P(u8, 0) && P(u8, 0)[0] == 1 && sd_ctl(P(u8, 0)) & 0x8000 && sd_size(P(u8, 0)) <= U32(1); }

// ======== dịch vụ (nt_dichvu.c) ========
// Không đưa con trỏ Key/Val ra ngoài khóa registry.
static Key *svc_key(const char *name, bool create) {
    Key *root = key_walk(&hive[2], "SYSTEM\\CurrentControlSet\\Services", create, NULL);
    return root && name ? key_walk(root, name, create, NULL) : root;
}
void *svc_read(const char *name, const char *field, u32 type, u32 *size) {
    reg_lock();
    Key *k = svc_key(name, false);
    Val *v = k ? val_find(k, field) : NULL;
    void *copy = NULL;
    if (v && (v->type == type || (type == REG_SZ && v->type == REG_EXPAND_SZ))) {
        copy = calloc(1, (size_t)v->size + 4);
        if (copy) { memcpy(copy, v->data, v->size); if (size) *size = v->size; }
    }
    UNLOCK(reg_mu);
    return copy;
}
void svc_write(const char *name, const char *field, u32 type, const void *data, u32 size) {
    reg_enter(true);
    Key *k = log_error ? NULL : svc_key(name, field != NULL);
    if (field) val_set(k, field, type, data, size);
    else if (k) key_kill(k);
    log_end();
    UNLOCK(reg_mu);
}
char *svc_names(void) {
    reg_lock();
    Key *root = svc_key(NULL, false), *first = root ? root->child : NULL;
    size_t n = 1;
    for (Key *k = first; k; k = k->next) n += strlen(k->name) + 1;
    char *names = calloc(n, 1), *p = names;
    if (p) for (Key *k = first; k; k = k->next)
        if (val_find(k, "Type")) { strcpy(p, k->name); p += strlen(p) + 1; }
    UNLOCK(reg_mu);
    return names;
}
int svc_compare(const char *a, const char *b) { return cmpi(a, b); }
extern u64 f_OpenSCManagerA(Cpu *);
extern u64 f_OpenSCManagerW(Cpu *);
extern u64 f_OpenServiceA(Cpu *);
extern u64 f_OpenServiceW(Cpu *);
extern u64 f_CreateServiceA(Cpu *);
extern u64 f_CreateServiceW(Cpu *);
extern u64 f_ControlServiceExA(Cpu *);
extern u64 f_ControlServiceExW(Cpu *);
extern u64 f_QueryServiceConfigA(Cpu *);
extern u64 f_QueryServiceConfigW(Cpu *);
extern u64 f_QueryServiceConfig2A(Cpu *);
extern u64 f_QueryServiceConfig2W(Cpu *);
extern u64 f_ChangeServiceConfigA(Cpu *);
extern u64 f_ChangeServiceConfigW(Cpu *);
extern u64 f_ChangeServiceConfig2A(Cpu *);
extern u64 f_ChangeServiceConfig2W(Cpu *);
extern u64 f_StartServiceA(Cpu *);
extern u64 f_StartServiceW(Cpu *);
extern u64 f_NotifyServiceStatusChangeA(Cpu *);
extern u64 f_NotifyServiceStatusChangeW(Cpu *);
extern u64 f_EnumDependentServicesA(Cpu *);
extern u64 f_EnumDependentServicesW(Cpu *);
extern u64 f_EnumServicesStatusA(Cpu *);
extern u64 f_EnumServicesStatusW(Cpu *);
extern u64 f_EnumServicesStatusExA(Cpu *);
extern u64 f_EnumServicesStatusExW(Cpu *);
extern u64 f_StartServiceCtrlDispatcherA(Cpu *);
extern u64 f_StartServiceCtrlDispatcherW(Cpu *);
extern u64 f_RegisterServiceCtrlHandlerA(Cpu *);
extern u64 f_RegisterServiceCtrlHandlerW(Cpu *);
extern u64 f_RegisterServiceCtrlHandlerExA(Cpu *);
extern u64 f_RegisterServiceCtrlHandlerExW(Cpu *);
extern u64 f_GetServiceDisplayNameA(Cpu *);
extern u64 f_GetServiceDisplayNameW(Cpu *);
extern u64 f_GetServiceKeyNameA(Cpu *);
extern u64 f_GetServiceKeyNameW(Cpu *);
extern u64 f_CloseServiceHandle(Cpu *);
extern u64 f_DeleteService(Cpu *);
extern u64 f_ControlService(Cpu *);
extern u64 f_QueryServiceStatus(Cpu *);
extern u64 f_QueryServiceStatusEx(Cpu *);
extern u64 f_QueryServiceObjectSecurity(Cpu *);
extern u64 f_SetServiceObjectSecurity(Cpu *);
extern u64 f_SetServiceStatus(Cpu *);

// ======== kho mật khẩu, nhật ký, LSA, phần lặt vặt ========

AW(CredRead) { (void)w; if (P(u64, 3)) *P(u64, 3) = 0; return fail(c, 1168); }
AW(CredWrite) { (void)w; return fail(c, 1312); } // không có phiên đăng nhập nào giữ hộ mật khẩu
AW(CredDelete) { (void)w; return fail(c, 1168); }
AW(CredEnumerate) { (void)w; if (P(u32, 2)) *P(u32, 2) = 0; if (P(u64, 3)) *P(u64, 3) = 0; return fail(c, 1168); }
F(CredFree) { if (arg(c, 0)) heap_free(&proc_heap, P(void, 0)); return 0; }
AW(InitiateSystemShutdown) { (void)w; return fail(c, 1314); }
AW(InitiateSystemShutdownEx) { (void)w; return fail(c, 1314); }
AW(InitiateShutdown) { (void)w; (void)c; return 1314; }
AW(AbortSystemShutdown) { (void)w; return fail(c, 1116); }
AW(GetCurrentHwProfile) { u8 *o = P(u8, 0); static const char g[] = "{846ee340-7039-11de-9d20-806e6f6e6963}", n[] = "Undocked Profile"; if (!o) return fail(c, E_PARAM); memset(o, 0, w ? 244 : 124); *(u32 *)o = 1; if (w) { a2w(g, -1, (u16 *)(o + 4), 39); a2w(n, -1, (u16 *)(o + 82), 80); } else { memcpy(o + 4, g, 39); memcpy(o + 43, n, sizeof n); } return 1; }
F(LsaNtStatusToWinError) { return nt_to_win(U32(0)); }
F(LsaOpenPolicy) { if (!P(u64, 3)) return 0xC000000Du; *P(u64, 3) = 0x4c534101; return 0; } // máy cục bộ; từng hàm ghi vẫn tự từ chối
F(LsaClose) { return arg(c, 0) == 0x4c534101 ? 0 : NTS_HANDLE; }
F(LsaFreeMemory) { heap_free(&proc_heap, P(void, 0)); return 0; }
F(IsTextUnicode) { // chỉ xét dấu BOM, độ dài và tỉ lệ byte 0
    const u8 *b = P(u8, 0); i32 n = I32(1), *t = P(i32, 2); u32 want = t ? (u32)*t : 0xffff, r = 0, z = 0; if (n < 2) return 0; if (b[0] == 0xff && b[1] == 0xfe) r |= 8; if (b[0] == 0xfe && b[1] == 0xff) r |= 0x80; if (n & 1) r |= 0x200;
    for (i32 i = 1; i < n; i += 2) z += !b[i];
    if (z == (u32)n / 2) r |= 1 | 2; else if (z > (u32)n / 4) r |= 2; if (z) r |= 0x1000; if (t) *t = (i32)(r & want); return (r & want & 0x100f) && !(r & 0x200);
}
// Nhật ký sự kiện: ReportEvent chỉ ghi ra nhật ký của engine, không giữ bản ghi, nên mở nhật ký nào của máy này cũng thấy rỗng. Máy khác: không có RPC
static u64 win_call(Cpu *c, const char *dll, const char *name, int n, const u64 *a); // nt_core_ext.h
static void evlog_gone(Obj *o) { free(o); }
AW(OpenEventLog) {
    STR(server, 0); STR(name, 1); if (!name || !*name) return fail(c, E_PARAM);
    if (server && *server) { const char *q = server; while (*q == '\\') q++; u16 me[64]; u32 n = 64; char h[200] = ""; if (win_call(c, "kernel32", "GetComputerNameW", 2, (u64[]){ (u64)me, (u64)&n })) w2a(me, -1, h, sizeof h); if (strcmp(q, ".") && strcasecmp(q, "localhost") && strcasecmp(q, h)) return fail(c, 1722); }
    if (!strcasecmp(name, "Security")) return fail(c, E_ACCESS);
    Obj *o = calloc(1, sizeof *o); if (!o) return fail(c, E_MEMORY); obj_init(o, OBJ_OTHER, evlog_gone); const u64 id = handle_new(o); if (!id) { obj_put(o); return fail(c, E_MEMORY); } return id;
}
F(CloseEventLog) { return handle_close(arg(c, 0)); }
AW(StartTrace) { (void)w; if (P(u64, 0)) *P(u64, 0) = 0; return E_ACCESS; }
AW(ControlTrace) { (void)w; (void)c; return 4201; } // ERROR_WMI_INSTANCE_NOT_FOUND
AW(OpenTrace) { (void)w; return failv(c, E_ACCESS, ~0ull); }
F(EnableTraceEx2) { return 4201; }
F(EnableTraceEx) { return 4201; }
F(EnableTrace) { return 4201; }
F(ProcessTrace) { return E_HANDLE; }
F(CloseTrace) { return E_HANDLE; }
F(RegisterTraceGuidsW) { if (P(u64, 7)) *P(u64, 7) = 0x455458; return 0; }
#define f_RegisterTraceGuidsA f_RegisterTraceGuidsW
F(UnregisterTraceGuids) { return 0; }
F(GetTraceLoggerHandle) { return failv(c, E_HANDLE, ~0ull); }
F(GetTraceEnableLevel) { return 0; }
F(GetTraceEnableFlags) { return 0; }
F(TraceEvent) { return E_HANDLE; }
F(TraceMessage) { return E_HANDLE; }
F(EventWriteString) { return 0; }
F(EventWriteEx) { return 0; }

#define US(n) R("user32", n)
#define SEC_TABLE \
    V(GetLengthSid) V(IsValidSid) V(EqualSid) V(EqualPrefixSid) V(CopySid) V(AllocateAndInitializeSid) V(FreeSid) V(InitializeSid) V(GetSidSubAuthority) V(GetSidSubAuthorityCount) V(GetSidIdentifierAuthority) V(GetSidLengthRequired) V2(ConvertSidToStringSid) V2(ConvertStringSidToSid) \
    V(CreateWellKnownSid) V(IsWellKnownSid) V(GetWindowsAccountDomainSid) V(EqualDomainSid) V2(LookupAccountSid) V2(LookupAccountName) V(OpenProcessToken) V(OpenThreadToken) V(GetTokenInformation) V(SetTokenInformation) V2(LookupPrivilegeValue) V2(LookupPrivilegeName) V2(LookupPrivilegeDisplayName) \
    V(AdjustTokenPrivileges) V(PrivilegeCheck) V(CheckTokenMembership) V(DuplicateToken) V(DuplicateTokenEx) V(CreateRestrictedToken) V(IsTokenRestricted) V(ImpersonateSelf) V(ImpersonateLoggedOnUser) V(ImpersonateAnonymousToken) V(RevertToSelf) V(SetThreadToken) V2(LogonUser) \
    V(InitializeAcl) V(IsValidAcl) V(AddAccessAllowedAce) V(AddAccessAllowedAceEx) V(AddAccessDeniedAce) V(AddAccessDeniedAceEx) V(AddMandatoryAce) V(AddAuditAccessAce) V(AddAce) V(GetAce) V(DeleteAce) V(FindFirstFreeAce) V(GetAclInformation) V(SetAclInformation) \
    V(InitializeSecurityDescriptor) V(SetSecurityDescriptorDacl) V(SetSecurityDescriptorSacl) V(SetSecurityDescriptorOwner) V(SetSecurityDescriptorGroup) V(SetSecurityDescriptorControl) V(GetSecurityDescriptorDacl) V(GetSecurityDescriptorSacl) V(GetSecurityDescriptorOwner) V(GetSecurityDescriptorGroup) \
    V(GetSecurityDescriptorControl) V(GetSecurityDescriptorLength) V(IsValidSecurityDescriptor) V(IsValidRelativeSecurityDescriptor) V(MakeSelfRelativeSD) V(MakeAbsoluteSD) V2(ConvertStringSecurityDescriptorToSecurityDescriptor) V2(ConvertSecurityDescriptorToStringSecurityDescriptor) \
    V2(GetFileSecurity) V(GetKernelObjectSecurity) V2(GetNamedSecurityInfo) V(GetSecurityInfo) V2(SetFileSecurity) V2(SetNamedSecurityInfo) V(SetSecurityInfo) V(SetKernelObjectSecurity) V2(SetEntriesInAcl) V(BuildTrusteeWithSidA) V(BuildTrusteeWithSidW) V(BuildTrusteeWithNameA) V(BuildTrusteeWithNameW) \
    V(BuildExplicitAccessWithNameA) V(BuildExplicitAccessWithNameW) V(MapGenericMask) V(AreAllAccessesGranted) V(AreAnyAccessesGranted) V(AccessCheck) US(GetUserObjectSecurity) US(SetUserObjectSecurity) K(CheckTokenMembershipEx) S(IsUserAnAdmin) \
    V2(OpenSCManager) V2(OpenService) V2(CreateService) V(CloseServiceHandle) V(DeleteService) V(ControlService) V2(ControlServiceEx) V(QueryServiceStatus) V(QueryServiceStatusEx) V2(QueryServiceConfig) V2(QueryServiceConfig2) V2(ChangeServiceConfig) V2(ChangeServiceConfig2) V2(StartService) V(QueryServiceObjectSecurity) \
    V(SetServiceObjectSecurity) V2(NotifyServiceStatusChange) V(SetServiceStatus) V2(EnumDependentServices) V2(EnumServicesStatus) V2(EnumServicesStatusEx) V2(StartServiceCtrlDispatcher) V2(RegisterServiceCtrlHandler) V2(RegisterServiceCtrlHandlerEx) V2(GetServiceDisplayName) V2(GetServiceKeyName) \
    V2(CredRead) V2(CredWrite) V2(CredDelete) V2(CredEnumerate) V(CredFree) V2(InitiateSystemShutdown) V2(InitiateSystemShutdownEx) V2(InitiateShutdown) V2(AbortSystemShutdown) V2(GetCurrentHwProfile) V(LsaNtStatusToWinError) V(LsaOpenPolicy) V(LsaClose) V(LsaFreeMemory) V(IsTextUnicode) \
    V2(OpenEventLog) V(CloseEventLog) V2(StartTrace) V2(ControlTrace) V2(OpenTrace) V(EnableTraceEx2) V(EnableTraceEx) V(EnableTrace) V(ProcessTrace) V(CloseTrace) V2(RegisterTraceGuids) V(UnregisterTraceGuids) V(GetTraceLoggerHandle) V(GetTraceEnableLevel) V(GetTraceEnableFlags) V(TraceEvent) V(TraceMessage) V(EventWriteString) V(EventWriteEx) \
    N(NtOpenProcessToken) N(NtOpenProcessTokenEx) N(NtOpenThreadToken) N(NtOpenThreadTokenEx) N(NtQueryInformationToken) N(NtAdjustPrivilegesToken) N(NtQuerySecurityObject) N(NtSetSecurityObject) N(RtlAdjustPrivilege) N(RtlConvertSidToUnicodeString) N(RtlAllocateAndInitializeSid) \
    { "ntdll", "RtlLengthSid", f_GetLengthSid, NULL }, { "ntdll", "RtlValidSid", f_IsValidSid, NULL }, { "ntdll", "RtlEqualSid", f_EqualSid, NULL }, { "ntdll", "RtlFreeSid", f_FreeSid, NULL }, { "ntdll", "RtlLengthRequiredSid", f_GetSidLengthRequired, NULL }, { "ntdll", "RtlSubAuthoritySid", f_GetSidSubAuthority, NULL }, { "ntdll", "RtlSubAuthorityCountSid", f_GetSidSubAuthorityCount, NULL }, \
    { "ntdll", "RtlMapGenericMask", f_MapGenericMask, NULL }, { "ntdll", "RtlValidAcl", f_IsValidAcl, NULL }, { "ntdll", "RtlLengthSecurityDescriptor", f_GetSecurityDescriptorLength, NULL }, { "ntdll", "RtlValidSecurityDescriptor", f_IsValidSecurityDescriptor, NULL },
