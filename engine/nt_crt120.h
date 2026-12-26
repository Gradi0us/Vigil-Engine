// MSVCR120 x64. Các lớp Concurrency có cùng chữ ký được nối sang concrt140 trong pe.c.
#include "nt_thieu.h"
FN(show_mode) {
    u8 startup[104] = {0};
    K32("GetStartupInfoW", (u64)startup);
    u32 flags; u16 show;
    memcpy(&flags, startup + 60, 4); memcpy(&show, startup + 64, 2);
    return flags & 1 ? show : 10;
}
FN(packaged) {
    u32 len = 0;
    return K32("GetCurrentPackageFullName", (u64)&len, 0) == 122;
}
FN(log2_int) { u64 n = arg(c, 0); return n ? 63 - __builtin_clzll(n) : 0; }
FN(trace_agents) { missing_event(c, "unsupported", "msvcr120.dll!_Trace_agents"); return 0; }
FN(cv_init) { *P(u64, 0) = 0; return arg(c, 0); }
FN(cv_wait_for) {
    // critical_section của concrt140 gồm SRWLOCK và mã luồng giữ khóa.
    _Atomic u32 *owner = (_Atomic u32 *)(arg(c, 1) + 8);
    atomic_store(owner, 0);
    u64 ok = K32("SleepConditionVariableSRW", arg(c, 0), arg(c, 1), U32(2), 0);
    atomic_store(owner, self->id);
    return ok;
}
FN(cv_wait) {
    u64 saved = c->r[R8]; c->r[R8] = 0xffffffff;
    u64 ok = crt_cv_wait_for(c); c->r[R8] = saved;
    return ok;
}
FN(wake_one) { return K32("WakeConditionVariable", arg(c, 0)); }
FN(wake_all) { return K32("WakeAllConditionVariable", arg(c, 0)); }
FN(spin_enter) {
    _Atomic u32 *p = P(_Atomic u32, 1);
    *P(u64, 0) = (u64)p;
    while (atomic_exchange(p, 1)) K32("SwitchToThread", 0);
    return arg(c, 0);
}
FN(spin_exit) { atomic_store(*P(_Atomic u32 *, 0), 0); return 0; }
typedef struct { u64 srw; _Atomic u32 owner; u32 depth; } PplLock;
static u64 scoped_enter(Cpu *c, bool recur) {
    PplLock *l = P(PplLock, 1);
    *P(PplLock *, 0) = l;
    if (recur && atomic_load(&l->owner) == self->id) { l->depth++; return arg(c, 0); }
    K32("AcquireSRWLockExclusive", (u64)l);
    if (recur) { l->depth = 1; atomic_store(&l->owner, self->id); }
    return arg(c, 0);
}
FN(ppl_enter) { return scoped_enter(c, false); }
FN(ppl_reenter) { return scoped_enter(c, true); }
FN(ppl_exit) { return K32("ReleaseSRWLockExclusive", *P(u64, 0)); }
FN(ppl_reexit) {
    PplLock *l = *P(PplLock *, 0);
    if (--l->depth) return 0;
    atomic_store(&l->owner, 0);
    return crt_ppl_exit(c);
}

typedef struct { u64 *vt; ExcData data; } OldException;
FN(old_what) { const char *s = P(OldException, 0)->data.what; return (u64)(s ? s : "Unknown exception"); }
FN(old_destroy) {
    ExcData *d = &P(OldException, 0)->data;
    if (d->dofree) free((void *)d->what);
    *d = (ExcData){0};
    return arg(c, 0);
}
FN(old_delete) {
    u64 obj = crt_old_destroy(c);
    if (U32(1) & 1) any_free((void *)obj);
    return obj;
}
static u64 old_new(Cpu *c, const char *s, bool copy) {
    static u64 vt[2];
    __atomic_store_n(&vt[0], api_address("msvcr120", "??_Gexception@std@@UEAAPEAXI@Z"), __ATOMIC_RELEASE);
    __atomic_store_n(&vt[1], api_address("msvcr120", "?what@exception@std@@UEBAPEBDXZ"), __ATOMIC_RELEASE);
    OldException *e = P(OldException, 0);
    e->vt = vt;
    e->data = (ExcData){ s && copy ? strdup(s) : s, copy && s };
    return (u64)e;
}
FN(old_default) { return old_new(c, NULL, false); }
FN(old_message) { return old_new(c, *P(const char *, 1), true); }
FN(old_borrow) { return old_new(c, *P(const char *, 1), false); }
FN(bad_cast_msg) { return old_new(c, P(const char, 1), true); }
FN(old_copy) { ExcData d = P(OldException, 1)->data; return old_new(c, d.what, d.dofree); }
FN(__crtCreateSymbolicLinkW) { return K32("CreateSymbolicLinkW", arg(c, 0), arg(c, 1), arg(c, 2)); }
FN(__crtFlsAlloc) { return K32("FlsAlloc", arg(c, 0)); }
FN(__crtFlsFree) { return K32("FlsFree", arg(c, 0)); }
FN(__crtFlsGetValue) { return K32("FlsGetValue", arg(c, 0)); }
FN(__crtFlsSetValue) { return K32("FlsSetValue", arg(c, 0), arg(c, 1)); }
FN(__crtGetFileInformationByHandleEx) { return K32("GetFileInformationByHandleEx", arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3)); }
FN(__crtGetLocaleInfoEx) { return K32("GetLocaleInfoEx", arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3)); }
FN(__crtInitializeCriticalSectionEx) { return K32("InitializeCriticalSectionEx", arg(c, 0), arg(c, 1), arg(c, 2)); }
FN(__crtSetFileInformationByHandle) { return K32("SetFileInformationByHandle", arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3)); }
FN(__crtSleep) { return K32("Sleep", arg(c, 0)); }

#define CRT120_TABLE \
    { "msvcr120", "??0_Condition_variable@details@Concurrency@@QEAA@XZ", crt_cv_init, NULL }, \
    { "msvcr120", "??0_Scoped_lock@_NonReentrantPPLLock@details@Concurrency@@QEAA@AEAV123@@Z", crt_ppl_enter, NULL }, \
    { "msvcr120", "??0_Scoped_lock@_ReentrantPPLLock@details@Concurrency@@QEAA@AEAV123@@Z", crt_ppl_reenter, NULL }, \
    { "msvcr120", "??0_SpinLock@details@Concurrency@@QEAA@AECJ@Z", crt_spin_enter, NULL }, \
    { "msvcr120", "??0bad_cast@std@@QEAA@AEBV01@@Z", crt_old_copy, NULL }, \
    { "msvcr120", "??0bad_cast@std@@QEAA@PEBD@Z", crt_bad_cast_msg, NULL }, \
    { "msvcr120", "??0exception@std@@QEAA@AEBQEBD@Z", crt_old_message, NULL }, \
    { "msvcr120", "??0exception@std@@QEAA@AEBQEBDH@Z", crt_old_borrow, NULL }, \
    { "msvcr120", "??0exception@std@@QEAA@AEBV01@@Z", crt_old_copy, NULL }, \
    { "msvcr120", "??0exception@std@@QEAA@XZ", crt_old_default, NULL }, \
    { "msvcr120", "??1_Condition_variable@details@Concurrency@@QEAA@XZ", crt_cv_init, NULL }, \
    { "msvcr120", "??1_Scoped_lock@_NonReentrantPPLLock@details@Concurrency@@QEAA@XZ", crt_ppl_exit, NULL }, \
    { "msvcr120", "??1_Scoped_lock@_ReentrantPPLLock@details@Concurrency@@QEAA@XZ", crt_ppl_reexit, NULL }, \
    { "msvcr120", "??1_SpinLock@details@Concurrency@@QEAA@XZ", crt_spin_exit, NULL }, \
    { "msvcr120", "??1bad_cast@std@@UEAA@XZ", crt_old_destroy, NULL }, \
    { "msvcr120", "??1exception@std@@UEAA@XZ", crt_old_destroy, NULL }, \
    { "msvcr120", "??_Gexception@std@@UEAAPEAXI@Z", crt_old_delete, NULL }, \
    { "msvcr120", "?Log2@details@Concurrency@@YAK_K@Z", crt_log2_int, NULL }, \
    { "msvcr120", "?_Trace_agents@Concurrency@@YAXW4Agents_EventType@1@_JZZ", crt_trace_agents, NULL }, \
    { "msvcr120", "?notify_all@_Condition_variable@details@Concurrency@@QEAAXXZ", crt_wake_all, NULL }, \
    { "msvcr120", "?notify_one@_Condition_variable@details@Concurrency@@QEAAXXZ", crt_wake_one, NULL }, \
    { "msvcr120", "?wait@_Condition_variable@details@Concurrency@@QEAAXAEAVcritical_section@3@@Z", crt_cv_wait, NULL }, \
    { "msvcr120", "?wait_for@_Condition_variable@details@Concurrency@@QEAA_NAEAVcritical_section@3@I@Z", crt_cv_wait_for, NULL }, \
    { "msvcr120", "?what@exception@std@@UEBAPEBDXZ", crt_old_what, NULL }, \
    { "msvcr120", "__crtCreateSymbolicLinkW", crt___crtCreateSymbolicLinkW, NULL }, \
    { "msvcr120", "__crtFlsAlloc", crt___crtFlsAlloc, NULL }, \
    { "msvcr120", "__crtFlsFree", crt___crtFlsFree, NULL }, \
    { "msvcr120", "__crtFlsGetValue", crt___crtFlsGetValue, NULL }, \
    { "msvcr120", "__crtFlsSetValue", crt___crtFlsSetValue, NULL }, \
    { "msvcr120", "__crtGetFileInformationByHandleEx", crt___crtGetFileInformationByHandleEx, NULL }, \
    { "msvcr120", "__crtGetLocaleInfoEx", crt___crtGetLocaleInfoEx, NULL }, \
    { "msvcr120", "__crtGetShowWindowMode", crt_show_mode, NULL }, \
    { "msvcr120", "__crtInitializeCriticalSectionEx", crt___crtInitializeCriticalSectionEx, NULL }, \
    { "msvcr120", "__crtIsPackagedApp", crt_packaged, NULL }, \
    { "msvcr120", "__crtSetFileInformationByHandle", crt___crtSetFileInformationByHandle, NULL }, \
    { "msvcr120", "__crtSleep", crt___crtSleep, NULL }, \
    { "msvcr120", "_realloc_crt", crt_realloc, NULL },
