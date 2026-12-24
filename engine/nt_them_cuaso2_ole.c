// ole32: phần nhỏ còn thiếu. Docfile (tệp ghép OLE), moniker và đối tượng nhúng chưa có: các hàm đó trả lỗi đúng kiểu.
#define _GNU_SOURCE
#include "nt_them_cuaso2.h"
#define CLASSNOTREG 0x80040154u
FWD(ole32, CreateErrorInfo, "oleaut32", CreateErrorInfo, 1)
FWD(ole32, SetErrorInfo, "oleaut32", SetErrorInfo, 2)
FWD(ole32, GetErrorInfo, "oleaut32", GetErrorInfo, 2)
FWD(ole32, PropSysAllocString, "oleaut32", SysAllocString, 1)
FWD(ole32, PropSysFreeString, "oleaut32", SysFreeString, 1)
FWD(ole32, CoDosDateTimeToFileTime, "kernel32", DosDateTimeToFileTime, 3)
FWD(ole32, CoFileTimeToDosDateTime, "kernel32", FileTimeToDosDateTime, 3)
FWD(ole32, CoCreateInstanceFromApp, "ole32", CoCreateInstanceEx, 6)
VAL(ole32, CoBuildVersion, 23u << 16 | 639)
VAL(ole32, OleBuildVersion, 23u << 16 | 639)
W(ole32, CoGetCallerTID) { if (!P(u32, 0)) return E_INVALIDARG; *P(u32, 0) = self->id; return 0; }      // người gọi ở cùng tiến trình
W(ole32, CoGetCallState) { if (P(u32, 1)) *P(u32, 1) = 0; return 0; }
W(ole32, CoGetActivationState) { if (P(u32, 2)) *P(u32, 2) = 0; return E_NOTIMPL; }
static __thread void *co_state;
W(ole32, CoSetState) { void *n = P(void, 0); com_addref(n); com_release(co_state); co_state = n; return 0; }
W(ole32, CoGetState) { if (!P(void *, 0)) return E_INVALIDARG; *P(void *, 0) = com_addref(co_state); return co_state ? 0 : S_FALSE; }
W(ole32, CoIsOle1Class) { return 0; }
W(ole32, CoInitializeWOW) { return 0; }
W(ole32, OleInitializeWOW) { return 0; }
W(ole32, CoRegisterActivationFilter) { return arg(c, 0) ? 0 : E_INVALIDARG; }
W(ole32, CoRegisterChannelHook) { return 0; }
W(ole32, CoRegisterMallocSpy) { return arg(c, 0) ? E_NOTIMPL : E_INVALIDARG; }
W(ole32, CoRevokeMallocSpy) { return 0x800401FDu; }                                                   // CO_E_OBJNOTREG
W(ole32, CoRegisterSurrogateEx) { return E_NOTIMPL; }
W(ole32, CoGetInstanceFromIStorage) { return CLASSNOTREG; }
W(ole32, CoGetStandardMarshal) { if (P(u64, 5)) *P(u64, 5) = 0; return E_NOTIMPL; }
W(ole32, CoMarshalHresult) { u32 h = U32(1); const u64 a[3] = { (u64)&h, 4, 0 }; return arg(c, 0) ? com_call(P(void, 0), 4, 3, a) : E_INVALIDARG; }
W(ole32, CoUnmarshalHresult) { u32 got = 0; const u64 a[3] = { arg(c, 1), 4, (u64)&got }; if (!arg(c, 0) || !arg(c, 1)) return E_INVALIDARG; const u32 r = com_call(P(void, 0), 3, 3, a); return r ? r : got == 4 ? 0 : S_FALSE; }
W(ole32, RoGetAgileReference) { if (P(u64, 3)) *P(u64, 3) = 0; return E_NOTIMPL; }
W(ole32, IsValidInterface) { const u64 p = arg(c, 0); return p && module_at(p) == NULL && *(u64 *)p != 0; }
W(ole32, DllDebugObjectRPCHook) { return 0; }
W(ole32, Ole32DllGetClassObject) { if (P(u64, 2)) *P(u64, 2) = 0; return 0x80040111u; }
W(ole32, DestroyRunningObjectTable) { return 0; }
// ---- ILockBytes trên HGLOBAL ----
typedef struct { Ob o; u64 h; bool own; u64 n; pthread_mutex_t mu; } LockB;
static const Guid ID_LB = { 0x0A, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } };
static void lb_fin(void *p) { LockB *l = p; if (l->own) WIN("kernel32", "GlobalFree", l->h); }
#define LB LockB *l = P(LockB, 0)
static u32 lb_size(LockB *l, u64 n) { if (n > 0x7fffffff) return 0x80030008u; if (n > WIN("kernel32", "GlobalSize", l->h)) { const u64 h = WIN("kernel32", "GlobalReAlloc", l->h, n, 0x42); if (!h) return 0x80030008u; l->h = h; } l->n = n; return 0; } // STG_E_INSUFFICIENTMEMORY
M(lb, ReadAt) { LB; u32 n = 0; if (!P(void, 2)) return 0x80030009u; pthread_mutex_lock(&l->mu); if (arg(c, 1) < l->n) { n = (u32)MIN((u64)U32(3), l->n - arg(c, 1)); const u64 p = WIN("kernel32", "GlobalLock", l->h); memcpy(P(void, 2), (u8 *)p + arg(c, 1), n); WIN("kernel32", "GlobalUnlock", l->h); } pthread_mutex_unlock(&l->mu); if (P(u32, 4)) *P(u32, 4) = n; return 0; }
M(lb, WriteAt) { LB; const u64 at = arg(c, 1), end = at + U32(3); if (!P(void, 2)) return 0x80030009u; if (P(u32, 4)) *P(u32, 4) = 0; pthread_mutex_lock(&l->mu); const u32 e = end > l->n ? lb_size(l, end) : 0; if (!e) { const u64 p = WIN("kernel32", "GlobalLock", l->h); memcpy((u8 *)p + at, P(void, 2), U32(3)); WIN("kernel32", "GlobalUnlock", l->h); if (P(u32, 4)) *P(u32, 4) = U32(3); } pthread_mutex_unlock(&l->mu); return e; }
M(lb, Flush) { return 0; }
M(lb, SetSize) { LB; return lb_size(l, arg(c, 1)); }
M(lb, Region) { return 0x80030001u; }                                                                   // STG_E_INVALIDFUNCTION
M(lb, Stat) { LB; u8 *s = P(u8, 1); if (!s) return 0x80030009u; memset(s, 0, 80); *(u32 *)(void *)(s + 8) = 3; *(u64 *)(void *)(s + 16) = l->n; return 0; } // STGTY_LOCKBYTES
static const ApiFn vt_lb[] = { o_QueryInterface, o_AddRef, o_Release, lb_ReadAt, lb_WriteAt, lb_Flush, lb_SetSize, lb_Region, lb_Region, lb_Stat };
W(ole32, CreateILockBytesOnHGlobal) { OUT(2); u64 h = arg(c, 0); const u64 n = h ? WIN("kernel32", "GlobalSize", h) : 0; if (!h && !(h = WIN("kernel32", "GlobalAlloc", 0x42, 0))) return E_OUTOFMEMORY; LockB *l = ob_new(sizeof *l, VT(lb, "ILockBytes"), &ID_LB, 1, lb_fin); if (l) l->h = h, l->own = U32(1) != 0, l->n = n, pthread_mutex_init(&l->mu, NULL); GIVE(l); }
W(ole32, GetHGlobalFromILockBytes) { Ob *o = P(Ob, 0); if (!o || !P(u64, 1) || o->ids != &ID_LB) return E_INVALIDARG; *P(u64, 1) = ((LockB *)o)->h; return 0; }
W(ole32, StgIsStorageILockBytes) { u8 b[8] = { 0 }; u32 n = 0; static const u8 sig[8] = { 0xD0, 0xCF, 0x11, 0xE0, 0xA1, 0xB1, 0x1A, 0xE1 }; const u64 a[4] = { 0, (u64)b, 8, (u64)&n }; if (!arg(c, 0)) return E_INVALIDARG; return !com_call(P(void, 0), 3, 4, a) && n == 8 && !memcmp(b, sig, 8) ? 0 : S_FALSE; }
W(ole32, StgCreateDocfileOnILockBytes) { if (P(u64, 3)) *P(u64, 3) = 0; return E_NOTIMPL; }
W(ole32, StgOpenStorageOnILockBytes) { if (P(u64, 5)) *P(u64, 5) = 0; return E_NOTIMPL; }
W(ole32, StgSetTimes) { return P(u16, 0) && WIN("kernel32", "GetFileAttributesW", arg(c, 0)) != 0xffffffffu ? 0 : 0x80030002u; } // STG_E_FILENOTFOUND
W(ole32, StgCreatePropStg) { if (P(u64, 5)) *P(u64, 5) = 0; return E_NOTIMPL; }
W(ole32, StgOpenPropStg) { if (P(u64, 4)) *P(u64, 4) = 0; return E_NOTIMPL; }
W(ole32, StgCreatePropSetStg) { if (P(u64, 2)) *P(u64, 2) = 0; return E_NOTIMPL; }
// ---- lớp của một IStorage ----
W(ole32, WriteClassStg) { const u64 a[1] = { arg(c, 1) }; return arg(c, 0) ? com_call(P(void, 0), 15, 1, a) : E_INVALIDARG; }
W(ole32, ReadClassStg) { u8 s[80] = { 0 }; const u64 a[2] = { (u64)s, 1 }; if (!arg(c, 0) || !P(Guid, 1)) return E_INVALIDARG; const u32 r = com_call(P(void, 0), 17, 2, a); if (!r) memcpy(P(Guid, 1), s + 56, 16); return r; }
W(ole32, GetClassFile) { return 0x800401E6u; }                                                        // MK_E_INVALIDEXTENSION
W(ole32, WriteFmtUserTypeStg) { return arg(c, 0) ? E_NOTIMPL : E_INVALIDARG; }
W(ole32, ReadFmtUserTypeStg) { return arg(c, 0) ? E_NOTIMPL : E_INVALIDARG; }
W(ole32, GetConvertStg) { return S_FALSE; }
W(ole32, SetConvertStg) { return arg(c, 0) ? 0 : E_INVALIDARG; }
// ---- tên luồng của bộ thuộc tính: "\5" cộng GUID viết theo cơ số 32, MS-OLEPS ----
static const char b32[] = "abcdefghijklmnopqrstuvwxyz012345";
static const Guid FMT_SUM = { 0xF29F85E0, 0x4FF9, 0x1068, { 0xAB, 0x91, 0x08, 0x00, 0x2B, 0x27, 0xB3, 0xD9 } }, FMT_DOC = { 0xD5CDD502, 0x2E9C, 0x101B, { 0x93, 0x97, 0x08, 0x00, 0x2B, 0x2C, 0xF9, 0xAE } };
W(ole32, FmtIdToPropStgName) { const Guid *g = P(Guid, 0); u16 *o = P(u16, 1); if (!g || !o) return E_INVALIDARG; if (guid_eq(g, &FMT_SUM)) { a2w("\5SummaryInformation", -1, o, 28); return 0; } if (guid_eq(g, &FMT_DOC)) { a2w("\5DocumentSummaryInformation", -1, o, 28); return 0; } const u8 *b = (const u8 *)g; *o++ = 5; for (int i = 0; i < 26; i++) { u32 v = 0; for (int k = 0; k < 5; k++) { const int at = i * 5 + k; if (at < 128 && b[at / 8] >> (at % 8) & 1) v |= 1u << k; } u16 ch = (u16)b32[v]; if (i && v < 26 && (i * 5) % 8 > 3) ch = (u16)(ch - 32); *o++ = ch; } *o = 0; return 0; }
W(ole32, PropStgNameToFmtId) { const u16 *s = P(u16, 0); Guid *g = P(Guid, 1); if (!s || !g) return E_INVALIDARG; char *t = txt(s); if (!strcasecmp(t, "\5SummaryInformation")) { *g = FMT_SUM; free(t); return 0; } if (!strcasecmp(t, "\5DocumentSummaryInformation")) { *g = FMT_DOC; free(t); return 0; } bool ok = *t == 5 && strlen(t) == 27; u8 b[17] = { 0 }; for (int i = 0; ok && i < 26; i++) { const char ch = t[i + 1], *p = strchr(b32, ch >= 'A' && ch <= 'Z' ? ch + 32 : ch); if (!p || !ch) { ok = false; break; } const u32 v = (u32)(p - b32); for (int k = 0; k < 5; k++) { const int at = i * 5 + k; if (at < 128 && v >> k & 1) b[at / 8] |= (u8)(1u << (at % 8)); } } free(t); if (!ok) return 0x800300FCu; memcpy(g, b, 16); return 0; } // STG_E_INVALIDNAME
// ---- lưu và nạp đối tượng qua luồng ----
static const Guid ID_PSTM = { 0x109, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } };
W(ole32, OleSaveToStream) { Guid g = { 0 }; void *p = P(void, 0); if (!p || !arg(c, 1)) return E_INVALIDARG; const u64 a[1] = { (u64)&g }; u32 r = com_call(p, 3, 1, a); if (r) return r; if ((r = (u32)WIN("ole32", "WriteClassStm", arg(c, 1), (u64)&g))) return r; const u64 b[2] = { arg(c, 1), 1 }; return com_call(p, 6, 2, b); }
W(ole32, OleLoadFromStream) { Guid g; void *p = NULL; if (!P(void *, 2)) return E_INVALIDARG; *P(void *, 2) = NULL; u32 r = (u32)WIN("ole32", "ReadClassStm", arg(c, 0), (u64)&g); if (r) return r; if ((r = (u32)WIN("ole32", "CoCreateInstance", (u64)&g, 0, 0x17, (u64)&ID_PSTM, (u64)&p))) return r; const u64 a[1] = { arg(c, 0) }; if (!(r = com_call(p, 5, 1, a))) r = com_qi(p, P(Guid, 1), P(void *, 2)); com_release(p); return r; }
W(ole32, OleDraw) { static const Guid view = { 0x10D, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } }; void *v = NULL; if (!arg(c, 0)) return E_INVALIDARG; if (com_qi(P(void, 0), &view, &v)) return 0x80040069u; const Rect *r = P(Rect, 3); i32 rl[4] = { 0 }; if (r) memcpy(rl, r, 16); const u64 a[10] = { U32(1), ~0ull, 0, 0, 0, arg(c, 2), r ? (u64)rl : 0, 0, 0, 0 }; const u32 e = com_call(v, 3, 10, a); com_release(v); return e; } // DV_E_NOIVIEWOBJECT
W(ole32, OleSave) { return arg(c, 0) && arg(c, 1) ? E_NOTIMPL : E_INVALIDARG; }
W(ole32, OleLoad) { if (P(u64, 3)) *P(u64, 3) = 0; return CLASSNOTREG; }
W(ole32, OleLockRunning) { return 0; }
W(ole32, OleNoteObjectVisible) { return 0; }
// ---- đăng ký lớp OLE ----
static u32 cls_text(const Guid *g, const char *sub, char *o, u32 cap) { u16 id[40]; char *s, k[200]; if (!g) return E_INVALIDARG; WIN("ole32", "StringFromGUID2", (u64)g, (u64)id, 40); s = txt(id); snprintf(k, sizeof k, "CLSID\\%s%s%s", s, *sub ? "\\" : "", sub); free(s); u32 n = cap; return WIN("advapi32", "RegGetValueA", 0xffffffff80000000ull, (u64)k, 0, 2, 0, (u64)o, (u64)&n) ? CLASSNOTREG : 0; }
W(ole32, OleRegGetUserType) { char t[256] = "", k[24] = ""; if (!P(u64, 2)) return E_INVALIDARG; *P(u64, 2) = 0; if (U32(1) > 1) snprintf(k, sizeof k, "AuxUserType\\%u", U32(1)); const u32 e = cls_text(P(Guid, 0), k, t, sizeof t); if (!e) *P(u64, 2) = (u64)task_w(t); return e; }
W(ole32, OleRegGetMiscStatus) { char t[32] = "", k[32]; if (!P(u32, 2)) return E_INVALIDARG; *P(u32, 2) = 0; snprintf(k, sizeof k, "MiscStatus\\%u", U32(1)); if (cls_text(P(Guid, 0), "", (char[256]){ 0 }, 256)) return CLASSNOTREG; if (!cls_text(P(Guid, 0), k, t, sizeof t) || !cls_text(P(Guid, 0), "MiscStatus", t, sizeof t)) *P(u32, 2) = (u32)strtoul(t, NULL, 10); return 0; }
W(ole32, OleRegEnumVerbs) { if (P(u64, 1)) *P(u64, 1) = 0; return 0x80040180u; }                      // OLEOBJ_E_NOVERBS
W(ole32, OleRegEnumFormatEtc) { if (P(u64, 2)) *P(u64, 2) = 0; return CLASSNOTREG; }
W(ole32, OleGetAutoConvert) { char t[80]; if (!P(Guid, 0) || !P(Guid, 1)) return E_INVALIDARG; memset(P(Guid, 1), 0, 16); if (cls_text(P(Guid, 0), "", (char[256]){ 0 }, 256)) return CLASSNOTREG; if (cls_text(P(Guid, 0), "AutoConvertTo", t, sizeof t)) return 0x80040152u; u16 *w = task_w(t); const u32 r = (u32)WIN("ole32", "CLSIDFromString", (u64)w, arg(c, 1)); proc_free(w); return r; } // REGDB_E_KEYMISSING
W(ole32, OleSetAutoConvert) { return cls_text(P(Guid, 0), "", (char[256]){ 0 }, 256) ? CLASSNOTREG : 0; }
W(ole32, OleDoAutoConvert) { return CLASSNOTREG; }
W(ole32, OleGetIconOfClass) { return 0; }
W(ole32, OleGetIconOfFile) { return 0; }
W(ole32, OleMetafilePictFromIconAndLabel) { return 0; }
W(ole32, OleCreate) { if (P(u64, 6)) *P(u64, 6) = 0; return CLASSNOTREG; }
W(ole32, OleCreateDefaultHandler) { if (P(u64, 3)) *P(u64, 3) = 0; return CLASSNOTREG; }
W(ole32, OleCreateEmbeddingHelper) { if (P(u64, 5)) *P(u64, 5) = 0; return CLASSNOTREG; }
W(ole32, OleCreateFromFile) { if (P(u64, 7)) *P(u64, 7) = 0; return CLASSNOTREG; }
W(ole32, OleCreateLinkToFile) { if (P(u64, 6)) *P(u64, 6) = 0; return CLASSNOTREG; }
W(ole32, OleCreateLink) { if (P(u64, 6)) *P(u64, 6) = 0; return CLASSNOTREG; }
W(ole32, OleCreateFromData) { if (P(u64, 6)) *P(u64, 6) = 0; return 0x80040064u; }                    // DV_E_FORMATETC
W(ole32, OleCreateLinkFromData) { if (P(u64, 6)) *P(u64, 6) = 0; return 0x80040064u; }
W(ole32, OleCreateStaticFromData) { if (P(u64, 6)) *P(u64, 6) = 0; return 0x80040064u; }
W(ole32, OleQueryCreateFromData) { return S_FALSE; }
W(ole32, OleQueryLinkFromData) { return S_FALSE; }
W(ole32, CreateOleAdviseHolder) { if (P(u64, 0)) *P(u64, 0) = 0; return E_NOTIMPL; }
W(ole32, CreateDataAdviseHolder) { if (P(u64, 0)) *P(u64, 0) = 0; return E_NOTIMPL; }
W(ole32, CreateDataCache) { if (P(u64, 3)) *P(u64, 3) = 0; return E_NOTIMPL; }
W(ole32, OleTranslateAccelerator) { return arg(c, 0) && arg(c, 1) && arg(c, 2) ? S_FALSE : E_INVALIDARG; }
W(ole32, IsAccelerator) { u8 a[6 * 512]; const int n = MIN(I32(1), 512); const u32 *m = P(u32, 2); if (!m || n <= 0) return 0; const u32 msg = m[2], key = m[4]; if (msg != 0x100 && msg != 0x104 && msg != 0x102 && msg != 0x106) return 0; U32W("CopyAcceleratorTableW", arg(c, 0), (u64)a, (u64)n); for (int i = 0; i < n; i++) { const u8 f = a[6 * i] & 0x7f; const u16 k = (u16)(a[6 * i + 2] | a[6 * i + 3] << 8), cmd = (u16)(a[6 * i + 4] | a[6 * i + 5] << 8); if (k != key || (f & 1) != (msg == 0x100 || msg == 0x104)) continue; if (f & 1 && ((!!(f & 8)) != !!(U32W("GetKeyState", 0x11) & 0x8000) || (!!(f & 4)) != !!(U32W("GetKeyState", 0x10) & 0x8000) || (!!(f & 16)) != (msg == 0x104))) continue; if (P(u16, 3)) *P(u16, 3) = cmd; return 1; } return 0; }
W(ole32, OleCreateMenuDescriptor) { return arg(c, 0) ? WIN("kernel32", "GlobalAlloc", 0x42, 64) : 0; }
W(ole32, OleDestroyMenuDescriptor) { if (arg(c, 0)) WIN("kernel32", "GlobalFree", arg(c, 0)); return 0; }
W(ole32, OleSetMenuDescriptor) { return U32W("IsWindow", arg(c, 1)) ? 0 : E_INVALIDARG; }
W(ole32, OleConvertIStorageToOLESTREAM) { return 0x800401C1u; }                                       // CONVERT10_E_OLESTREAM_PUT
W(ole32, OleConvertIStorageToOLESTREAMEx) { return 0x800401C1u; }
W(ole32, OleConvertOLESTREAMToIStorage) { return 0x800401C0u; }
// ---- moniker: chưa có ----
W(ole32, BindMoniker) { void *m = P(void, 0), *b = NULL; if (!m || !P(void *, 3)) return E_INVALIDARG; *P(void *, 3) = NULL; u32 r = (u32)WIN("ole32", "CreateBindCtx", 0, (u64)&b); if (r) return r; const u64 a[4] = { (u64)b, 0, arg(c, 2), arg(c, 3) }; r = com_call(m, 8, 4, a); com_release(b); return r; }
W(ole32, CreateAntiMoniker) { if (P(u64, 0)) *P(u64, 0) = 0; return E_NOTIMPL; }
W(ole32, CreateClassMoniker) { if (P(u64, 1)) *P(u64, 1) = 0; return E_NOTIMPL; }
W(ole32, CreateGenericComposite) { if (P(u64, 2)) *P(u64, 2) = 0; return E_NOTIMPL; }
W(ole32, CreateObjrefMoniker) { if (P(u64, 1)) *P(u64, 1) = 0; return E_NOTIMPL; }
W(ole32, CreatePointerMoniker) { if (P(u64, 1)) *P(u64, 1) = 0; return E_NOTIMPL; }
W(ole32, MonikerCommonPrefixWith) { if (P(u64, 2)) *P(u64, 2) = 0; return 0x800401ECu; }              // MK_E_NOPREFIX
// ---- handle trên dây RPC, cùng tiến trình: {dấu, 4 byte giá trị}. Handle của user và gdi luôn vừa 32 bit ----
static u64 up4(u64 v) { return (v + 3) & ~3ull; }
static u64 wire_put(Cpu *c) { u8 *p = (u8 *)up4(arg(c, 1)); const u32 v[2] = { 0x48746457, (u32)*P(u64, 2) }; memcpy(p, v, 8); return (u64)p + 8; } // WDT_INPROC_CALL
static u64 wire_get(Cpu *c) { u8 *p = (u8 *)up4(arg(c, 1)); u32 v[2]; memcpy(v, p, 8); if (v[0] == 0x48746457) *P(u64, 2) = (u64)(i64)(i32)v[1]; return (u64)p + 8; }
#define WIRE(dll, t) W(dll, t##_UserSize) { return (u32)up4(U32(1)) + 8; } W(dll, t##_UserMarshal) { return wire_put(c); } W(dll, t##_UserUnmarshal) { return wire_get(c); } W(dll, t##_UserFree) { return 0; }
WIRE(ole32, HWND)
WIRE(ole32, HMENU)
WIRE(ole32, HACCEL)
WIRE(ole32, HICON)
WIRE(ole32, HDC)
WIRE(ole32, HBITMAP)
WIRE(ole32, HBRUSH)
WIRE(ole32, HPALETTE)
