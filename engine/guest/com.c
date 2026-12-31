// Tự kiểm COM: xưởng lớp, IStream, VARIANT, SAFEARRAY, BSTR, .lnk, HSTRING. Chạy: vigil-run com.exe
#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <objbase.h>
#include <oleauto.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <shobjidl.h>
#include <usp10.h>
#include <wbemcli.h>
#include <rpc.h>
#include <stdio.h>
#include <math.h>
#include <wchar.h>

// Một số bản shlwapi.h bỏ hai macro của objidl.h.
#ifndef IStream_Read
#define IStream_Read(s,p,n,r) ((s)->lpVtbl->Read((s),(p),(n),(r)))
#endif
#ifndef IStream_Write
#define IStream_Write(s,p,n,r) ((s)->lpVtbl->Write((s),(p),(n),(r)))
#endif

static int ran, bad;
static void check(const char *name, int ok) { ran++; if (!ok) { bad++; printf("SAI  %s (lỗi %lu)\n", name, GetLastError()); } }

// ---- một lớp do chương trình tự đăng ký ----
static const GUID CLSID_Counter = { 0x5b2a7f10, 0x1111, 0x4222, { 0x83, 0x33, 1, 2, 3, 4, 5, 6 } };
static const GUID CLSID_Git = { 0x323, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } }; // bảng con trỏ chung của Windows
static LONG live, locks;
typedef struct { const IUnknownVtbl *v; LONG ref; } Counter;
static HRESULT STDMETHODCALLTYPE c_qi(IUnknown *t, REFIID r, void **o) { if (IsEqualIID(r, &IID_IUnknown)) { *o = t; IUnknown_AddRef(t); return S_OK; } *o = NULL; return E_NOINTERFACE; }
static ULONG STDMETHODCALLTYPE c_add(IUnknown *t) { return InterlockedIncrement(&((Counter *)t)->ref); }
static ULONG STDMETHODCALLTYPE c_rel(IUnknown *t) { ULONG n = InterlockedDecrement(&((Counter *)t)->ref); if (!n) { CoTaskMemFree(t); InterlockedDecrement(&live); } return n; }
static const IUnknownVtbl counter_v = { c_qi, c_add, c_rel };
static HRESULT STDMETHODCALLTYPE f_qi(IClassFactory *t, REFIID r, void **o) { if (IsEqualIID(r, &IID_IUnknown) || IsEqualIID(r, &IID_IClassFactory)) { *o = t; InterlockedIncrement(&locks); return S_OK; } *o = NULL; return E_NOINTERFACE; }
static ULONG STDMETHODCALLTYPE f_add(IClassFactory *t) { (void)t; return (ULONG)InterlockedIncrement(&locks); }
static ULONG STDMETHODCALLTYPE f_rel(IClassFactory *t) { (void)t; return (ULONG)InterlockedDecrement(&locks); }
static HRESULT STDMETHODCALLTYPE f_new(IClassFactory *t, IUnknown *outer, REFIID r, void **o) { (void)t; if (outer) return CLASS_E_NOAGGREGATION; Counter *c = CoTaskMemAlloc(sizeof *c); c->v = &counter_v; c->ref = 1; InterlockedIncrement(&live); HRESULT h = c_qi((IUnknown *)c, r, o); c_rel((IUnknown *)c); return h; }
static HRESULT STDMETHODCALLTYPE f_lock(IClassFactory *t, BOOL on) { (void)t; (void)on; return S_OK; }
static IClassFactoryVtbl fac_v = { f_qi, f_add, f_rel, f_new, f_lock }; static IClassFactory fac = { &fac_v };

static void t_factory(void) {
    check("CoInitializeEx STA", CoInitializeEx(NULL, COINIT_APARTMENTTHREADED) == S_OK);
    check("CoInitializeSecurity", CoInitializeSecurity(NULL, -1, NULL, NULL, 0, 3, NULL, 0, NULL) == S_OK);
    check("CoInitializeSecurity lần hai", CoInitializeSecurity(NULL, -1, NULL, NULL, 0, 3, NULL, 0, NULL) == RPC_E_TOO_LATE);
    check("lần hai là S_FALSE", CoInitializeEx(NULL, COINIT_APARTMENTTHREADED) == S_FALSE);
    check("đổi kiểu bị từ chối", CoInitializeEx(NULL, COINIT_MULTITHREADED) == RPC_E_CHANGED_MODE);
    CoUninitialize();
    IUnknown *u = (void *)1; DWORD ck = 0;
    check("lớp chưa đăng ký", CoCreateInstance(&CLSID_Counter, NULL, CLSCTX_INPROC_SERVER, &IID_IUnknown, (void **)&u) == REGDB_E_CLASSNOTREG && !u);
    check("CoRegisterClassObject", CoRegisterClassObject(&CLSID_Counter, (IUnknown *)&fac, CLSCTX_INPROC_SERVER, REGCLS_MULTIPLEUSE, &ck) == S_OK && ck);
    check("CoCreateInstance", CoCreateInstance(&CLSID_Counter, NULL, CLSCTX_INPROC_SERVER, &IID_IUnknown, (void **)&u) == S_OK && u && live == 1);
    check("CoSetProxyBlanket thiếu IClientSecurity", CoSetProxyBlanket(u, 0, 0, NULL, 0, 3, NULL, 0) == E_NOINTERFACE);
    IStream *none; check("QueryInterface sai", IUnknown_QueryInterface(u, &IID_IStream, (void **)&none) == E_NOINTERFACE && !none);
    IStream *m = NULL; IUnknown *back = NULL;
    check("CoMarshalInterThreadInterfaceInStream", CoMarshalInterThreadInterfaceInStream(&IID_IUnknown, u, &m) == S_OK && m && ((Counter *)u)->ref == 2);
    check("CoGetInterfaceAndReleaseStream", CoGetInterfaceAndReleaseStream(m, &IID_IUnknown, (void **)&back) == S_OK && back == u && ((Counter *)u)->ref == 2);
    IUnknown_Release(back);
    IGlobalInterfaceTable *git = NULL; DWORD g = 0; back = NULL;
    check("bảng con trỏ chung", CoCreateInstance(&CLSID_Git, NULL, CLSCTX_INPROC_SERVER, &IID_IGlobalInterfaceTable, (void **)&git) == S_OK && git);
    check("RegisterInterfaceInGlobal", git && IGlobalInterfaceTable_RegisterInterfaceInGlobal(git, u, &IID_IUnknown, &g) == S_OK && g);
    check("GetInterfaceFromGlobal", git && IGlobalInterfaceTable_GetInterfaceFromGlobal(git, g, &IID_IUnknown, (void **)&back) == S_OK && back == u);
    if (back) IUnknown_Release(back);
    check("RevokeInterfaceFromGlobal", git && IGlobalInterfaceTable_RevokeInterfaceFromGlobal(git, g) == S_OK && IGlobalInterfaceTable_RevokeInterfaceFromGlobal(git, g) != S_OK);
    check("đếm lượt giữ về đúng", ((Counter *)u)->ref == 1);
    IUnknown_Release(u); check("đối tượng đã hủy", live == 0);
    check("CoRevokeClassObject", CoRevokeClassObject(ck) == S_OK && locks == 0);
    check("hết đăng ký", CoCreateInstance(&CLSID_Counter, NULL, CLSCTX_INPROC_SERVER, &IID_IUnknown, (void **)&u) == REGDB_E_CLASSNOTREG);
    IMalloc *ma = NULL; void *p;
    check("CoGetMalloc", CoGetMalloc(1, &ma) == S_OK && (p = IMalloc_Alloc(ma, 100)) && IMalloc_GetSize(ma, p) == 100 && IMalloc_DidAlloc(ma, p) == 1 && (p = IMalloc_Realloc(ma, p, 200)) && IMalloc_GetSize(ma, p) == 200 && (IMalloc_Free(ma, p), 1));
}

static void t_guid(void) {
    GUID a, b; WCHAR w[64]; LPOLESTR s = NULL;
    check("CoCreateGuid", CoCreateGuid(&a) == S_OK && CoCreateGuid(&b) == S_OK && !IsEqualGUID(&a, &b) && (a.Data3 >> 12) == 4);
    check("StringFromGUID2 thiếu chỗ", StringFromGUID2(&a, w, 38) == 0);
    check("chữ và GUID", StringFromGUID2(&a, w, 64) == 39 && CLSIDFromString(w, &b) == S_OK && IsEqualGUID(&a, &b));
    check("StringFromCLSID", StringFromCLSID(&a, &s) == S_OK && !lstrcmpW(s, w)); CoTaskMemFree(s);
    check("CLSIDFromString sai", CLSIDFromString(L"{sai}", &b) == CO_E_CLASSSTRING && IIDFromString(L"abc", &b) == E_INVALIDARG + 0 ? 1 : IIDFromString(L"abc", &b) != S_OK);
    RPC_WSTR r = NULL; RPC_STATUS st;
    check("UuidToString", UuidToStringW(&a, &r) == RPC_S_OK && lstrlenW((WCHAR *)r) == 36 && UuidFromStringW(r, &b) == RPC_S_OK && UuidEqual(&a, &b, &st) && RpcStringFreeW(&r) == RPC_S_OK && !r);
    HKEY k; const WCHAR id[] = L"{5B2A7F10-1111-4222-8333-010203040506}"; WCHAR *pid = NULL;
    RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\Classes\\Vigil.Dem\\CLSID", 0, NULL, 0, KEY_ALL_ACCESS, NULL, &k, NULL); RegSetValueExW(k, NULL, 0, REG_SZ, (BYTE *)id, sizeof id); RegCloseKey(k);
    RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\Classes\\CLSID\\{5B2A7F10-1111-4222-8333-010203040506}\\ProgID", 0, NULL, 0, KEY_ALL_ACCESS, NULL, &k, NULL); RegSetValueExW(k, NULL, 0, REG_SZ, (BYTE *)L"Vigil.Dem", 20); RegCloseKey(k);
    check("CLSIDFromProgID", CLSIDFromProgID(L"Vigil.Dem", &b) == S_OK && IsEqualGUID(&b, &CLSID_Counter) && CLSIDFromProgID(L"Khong.Co", &b) == CO_E_CLASSSTRING);
    check("ProgIDFromCLSID", ProgIDFromCLSID(&CLSID_Counter, &pid) == S_OK && !lstrcmpW(pid, L"Vigil.Dem")); CoTaskMemFree(pid);
}

static void t_stream(void) {
    IStream *s = NULL, *d = NULL, *cl = NULL; ULONG n; char b[64]; LARGE_INTEGER z = { 0 }, o; ULARGE_INTEGER at; STATSTG st; HGLOBAL h;
    check("CreateStreamOnHGlobal", CreateStreamOnHGlobal(NULL, TRUE, &s) == S_OK && s);
    check("Write", IStream_Write(s, "xin chao vigil", 14, &n) == S_OK && n == 14);
    check("Seek đầu", IStream_Seek(s, z, STREAM_SEEK_SET, &at) == S_OK && at.QuadPart == 0);
    memset(b, 0, sizeof b); check("Read quá cuối", SUCCEEDED(IStream_Read(s, b, 64, &n)) && n == 14 && !strcmp(b, "xin chao vigil"));
    o.QuadPart = -5; check("Seek từ cuối", IStream_Seek(s, o, STREAM_SEEK_END, &at) == S_OK && at.QuadPart == 9);
    o.QuadPart = -100; check("Seek âm bị từ chối", FAILED(IStream_Seek(s, o, STREAM_SEEK_CUR, NULL)));
    check("Stat", IStream_Stat(s, &st, STATFLAG_NONAME) == S_OK && st.cbSize.QuadPart == 14 && st.type == STGTY_STREAM);
    check("GetHGlobalFromStream", GetHGlobalFromStream(s, &h) == S_OK && GlobalSize(h) >= 14 && !memcmp(GlobalLock(h), "xin chao", 8)); GlobalUnlock(h);
    check("Clone chung dữ liệu", IStream_Clone(s, &cl) == S_OK && IStream_Seek(cl, z, STREAM_SEEK_CUR, &at) == S_OK && at.QuadPart == 9);
    IStream_Write(cl, "VIGIL", 5, NULL); IStream_Seek(s, z, STREAM_SEEK_SET, NULL); IStream_Read(s, b, 14, &n); check("ghi qua bản sao", !memcmp(b, "xin chao VIGIL", 14));
    check("SHCreateMemStream", (d = SHCreateMemStream((const BYTE *)"abc", 3)) != NULL);
    ULARGE_INTEGER all = { .QuadPart = ~0ull }, r, w; o.QuadPart = 0; IStream_Seek(d, o, STREAM_SEEK_END, NULL); IStream_Seek(s, z, STREAM_SEEK_SET, NULL);
    check("CopyTo", IStream_CopyTo(s, d, all, &r, &w) == S_OK && r.QuadPart == 14 && w.QuadPart == 14); IStream_Stat(d, &st, STATFLAG_NONAME); check("cỡ sau CopyTo", st.cbSize.QuadPart == 17);
    ULARGE_INTEGER sz = { .QuadPart = 100000 }; check("SetSize", IStream_SetSize(d, sz) == S_OK && IStream_Stat(d, &st, STATFLAG_NONAME) == S_OK && st.cbSize.QuadPart == 100000);
    IStream_Release(cl); check("Release cuối", IStream_Release(d) == 0 && IStream_Release(s) == 0);
    WCHAR p[MAX_PATH]; GetTempPathW(MAX_PATH, p); lstrcatW(p, L"vigil-dong.bin");
    check("SHCreateStreamOnFileEx ghi", SHCreateStreamOnFileEx(p, STGM_CREATE | STGM_READWRITE, 0, TRUE, NULL, &s) == S_OK && IStream_Write(s, "tep", 3, &n) == S_OK && n == 3 && IStream_Release(s) == 0);
    check("SHCreateStreamOnFile đọc", SHCreateStreamOnFileW(p, STGM_READ, &s) == S_OK && IStream_Read(s, b, 3, &n) == S_OK && !memcmp(b, "tep", 3)); IStream_Release(s); DeleteFileW(p);
}

static BOOL text_is(BSTR s, const WCHAR *w) { return SysStringLen(s) == (UINT)lstrlenW(w) && !lstrcmpW(s, w); }
static BOOL to_text(VARIANT v, const WCHAR *w) { VARIANT o; VariantInit(&o); HRESULT h = VariantChangeType(&o, &v, 0, VT_BSTR); BOOL ok = h == S_OK && text_is(V_BSTR(&o), w); if (!ok) printf("     được \"%ls\" (%lx), cần \"%ls\"\n", h == S_OK ? V_BSTR(&o) : L"", h, w); VariantClear(&o); return ok; }
static void t_variant(void) {
    BSTR a = SysAllocString(L"vigil"), b = SysAllocStringLen(NULL, 4), k = NULL; VARIANT v, o; VariantInit(&v); VariantInit(&o);
    check("BSTR", SysStringLen(a) == 5 && SysStringByteLen(a) == 10 && SysStringLen(b) == 4 && SysStringLen(NULL) == 0 && !SysAllocString(NULL));
    BSTR half = SysAllocStringByteLen("abc", 3); check("SysAllocStringByteLen lẻ", SysStringByteLen(half) == 3 && ((char *)half)[3] == 0); SysFreeString(half);
    check("SysReAllocStringLen", SysReAllocStringLen(&b, L"xy", 2) && text_is(b, L"xy"));
    check("VarBstrCat", VarBstrCat(a, b, &k) == S_OK && text_is(k, L"vigilxy")); SysFreeString(k);
    check("VarBstrCmp", VarBstrCmp(a, b, 0, 0) == VARCMP_LT && VarBstrCmp(a, a, 0, 0) == VARCMP_EQ);
    V_VT(&v) = VT_BSTR; V_BSTR(&v) = a; check("VariantCopy chép chữ", VariantCopy(&o, &v) == S_OK && V_BSTR(&o) != a && text_is(V_BSTR(&o), L"vigil")); VariantClear(&o); check("VariantClear", V_VT(&o) == VT_EMPTY);
    SysFreeString(a); SysFreeString(b);
    V_VT(&v) = VT_I4; V_I4(&v) = -1234; check("I4 ra chữ", to_text(v, L"-1234"));
    check("I4 ra UI2 tràn", VariantChangeType(&o, &v, 0, VT_UI2) == DISP_E_OVERFLOW); check("I4 ra R8", VariantChangeType(&o, &v, 0, VT_R8) == S_OK && V_R8(&o) == -1234.0);
    V_VT(&v) = VT_R8; V_R8(&v) = 2.5; check("R8 ra chữ", to_text(v, L"2.5")); check("làm tròn về số chẵn", VariantChangeType(&o, &v, 0, VT_I4) == S_OK && V_I4(&o) == 2); V_R8(&v) = 3.5; check("làm tròn 3.5", VariantChangeType(&o, &v, 0, VT_I4) == S_OK && V_I4(&o) == 4);
    V_R8(&v) = 1e20; check("R8 tràn I8", VariantChangeType(&o, &v, 0, VT_I8) == DISP_E_OVERFLOW);
    V_VT(&v) = VT_BOOL; V_BOOL(&v) = VARIANT_TRUE; check("BOOL ra I4", VariantChangeType(&o, &v, 0, VT_I4) == S_OK && V_I4(&o) == -1);
    V_VT(&v) = VT_BSTR; V_BSTR(&v) = SysAllocString(L" 42 "); check("chữ ra I4", VariantChangeType(&o, &v, 0, VT_I4) == S_OK && V_I4(&o) == 42);
    check("đổi tại chỗ", VariantChangeType(&v, &v, 0, VT_I2) == S_OK && V_VT(&v) == VT_I2 && V_I2(&v) == 42);
    V_VT(&v) = VT_BSTR; V_BSTR(&v) = SysAllocString(L"mèo"); check("chữ không phải số", VariantChangeType(&o, &v, 0, VT_I4) == DISP_E_TYPEMISMATCH); VariantClear(&v);
    LONG n = 77; V_VT(&v) = VT_I4 | VT_BYREF; V_I4REF(&v) = &n; check("VariantCopyInd", VariantCopyInd(&o, &v) == S_OK && V_VT(&o) == VT_I4 && V_I4(&o) == 77);
    V_VT(&v) = VT_NULL; check("NULL không đổi được", VariantChangeType(&o, &v, 0, VT_I4) == DISP_E_TYPEMISMATCH);
    double d = 0; LONG l = 0; BSTR t = NULL; VARIANT_BOOL yes = 0;
    check("VarR8FromStr", VarR8FromStr(L"-1.25e2", 0x409, 0, &d) == S_OK && d == -125.0); check("VarI4FromStr", VarI4FromStr(L"99", 0x409, 0, &l) == S_OK && l == 99);
    check("VarBstrFromI4", VarBstrFromI4(-7, 0x409, 0, &t) == S_OK && text_is(t, L"-7")); SysFreeString(t); check("VarBstrFromR8", VarBstrFromR8(0.1, 0x409, 0, &t) == S_OK && text_is(t, L"0.1")); SysFreeString(t);
    check("VarBoolFromStr", VarBoolFromStr(L"True", 0x409, 0, &yes) == S_OK && yes == VARIANT_TRUE);
    SYSTEMTIME s = { 2026, 12, 4, 24, 18, 30, 15, 0 }, q; check("SystemTimeToVariantTime", SystemTimeToVariantTime(&s, &d) && fabs(d - 46380.771006944) < 1e-6); check("VariantTimeToSystemTime", VariantTimeToSystemTime(d, &q) && !memcmp(&s, &q, sizeof s));
    check("ngày trước 1899", VariantTimeToSystemTime(-1.75, &q) && q.wYear == 1899 && q.wMonth == 12 && q.wDay == 29 && q.wHour == 18);
    V_VT(&v) = VT_DATE; V_DATE(&v) = d; check("DATE ra chữ", to_text(v, L"12/24/2026 6:30:15 PM"));
}

static void t_number(void) {
    BYTE u1 = 0; SHORT i2 = 0; LONG i4 = 0; double d = 0; CY cy; VARIANT_BOOL b = 0; float f = 0; ULONG64 u8 = 0;
    check("VarUI1FromI4", VarUI1FromI4(200, &u1) == S_OK && u1 == 200 && VarUI1FromI4(300, &u1) == DISP_E_OVERFLOW); check("VarI2FromR8", VarI2FromR8(-7.6, &i2) == S_OK && i2 == -8); check("VarI4FromR4", VarI4FromR4(2.5f, &i4) == S_OK && i4 == 2); check("VarCyFromR8 đi rồi về", VarCyFromR8(12.3456, &cy) == S_OK && cy.int64 == 123456 && VarR8FromCy(cy, &d) == S_OK && fabs(d - 12.3456) < 1e-9); check("VarBoolFromI4", VarBoolFromI4(5, &b) == S_OK && b == VARIANT_TRUE); check("VarR4FromI8", VarR4FromI8(-3, &f) == S_OK && f == -3.0f); check("VarUI8FromR8", VarUI8FromR8(1e19, &u8) == S_OK && u8 == 10000000000000000000ull);
    HMODULE m = LoadLibraryA("propsys.dll"); HRESULT (WINAPI *ta)(const PROPVARIANT *, PWSTR *) = (void *)GetProcAddress(m, "PropVariantToStringAlloc"); ULONG (WINAPI *tu)(const PROPVARIANT *, ULONG) = (void *)GetProcAddress(m, "PropVariantToUInt32WithDefault"); PROPVARIANT p; PropVariantInit(&p); p.vt = VT_UI4; p.ulVal = 77; PWSTR s = NULL; check("propsys", ta && ta(&p, &s) == S_OK && !lstrcmpW(s, L"77") && tu(&p, 1) == 77); CoTaskMemFree(s); p.vt = VT_EMPTY; p.vt = VT_CLSID; p.puuid = NULL; check("giá trị mặc định", tu(&p, 5) == 5);
}
static void t_array(void) {
    SAFEARRAYBOUND b[2] = { { 3, 0 }, { 4, 10 } }; SAFEARRAY *a = SafeArrayCreate(VT_I4, 2, b); LONG lo = -1, hi = -1, ix[2], x, *p; VARTYPE vt = 0;
    check("SafeArrayCreate", a && SafeArrayGetDim(a) == 2 && SafeArrayGetElemsize(a) == 4 && a->cDims == 2);
    check("giới hạn chiều 1", SafeArrayGetLBound(a, 1, &lo) == S_OK && lo == 0 && SafeArrayGetUBound(a, 1, &hi) == S_OK && hi == 2); check("giới hạn chiều 2", SafeArrayGetLBound(a, 2, &lo) == S_OK && lo == 10 && SafeArrayGetUBound(a, 2, &hi) == S_OK && hi == 13); check("chiều 3 không có", SafeArrayGetUBound(a, 3, &hi) == DISP_E_BADINDEX);
    check("kiểu phần tử", SafeArrayGetVartype(a, &vt) == S_OK && vt == VT_I4);
    ix[0] = 2; ix[1] = 11; x = 555; check("PutElement", SafeArrayPutElement(a, ix, &x) == S_OK); x = 0; check("GetElement", SafeArrayGetElement(a, ix, &x) == S_OK && x == 555);
    check("thứ tự nằm trong bộ nhớ", SafeArrayAccessData(a, (void **)&p) == S_OK && p[2 + 3 * 1] == 555); check("đang khóa thì không hủy", SafeArrayDestroy(a) == DISP_E_ARRAYISLOCKED); SafeArrayUnaccessData(a);
    ix[1] = 14; check("chỉ số ngoài", SafeArrayGetElement(a, ix, &x) == DISP_E_BADINDEX); check("SafeArrayDestroy", SafeArrayDestroy(a) == S_OK);
    SAFEARRAY *s = SafeArrayCreateVector(VT_BSTR, 1, 2), *d = NULL; BSTR t = SysAllocString(L"một"), g = NULL; LONG i = 1; check("PutElement BSTR chép", SafeArrayPutElement(s, &i, t) == S_OK && SafeArrayGetElement(s, &i, &g) == S_OK && g != t && text_is(g, L"một")); SysFreeString(g);
    check("SafeArrayCopy", SafeArrayCopy(s, &d) == S_OK && d != s && SafeArrayGetElement(d, &i, &g) == S_OK && text_is(g, L"một")); SysFreeString(g); SafeArrayDestroy(d);
    SAFEARRAYBOUND nb = { 5, 1 }; check("SafeArrayRedim", SafeArrayRedim(s, &nb) == S_OK && SafeArrayGetUBound(s, 1, &hi) == S_OK && hi == 5); i = 5; g = (void *)1; check("ô mới rỗng", SafeArrayGetElement(s, &i, &g) == S_OK && !SysStringLen(g)); SysFreeString(g);
    VARIANT v, o; VariantInit(&o); V_VT(&v) = VT_ARRAY | VT_BSTR; V_ARRAY(&v) = s; check("VARIANT chứa mảng", VariantCopy(&o, &v) == S_OK && V_ARRAY(&o) != s && SafeArrayGetElemsize(V_ARRAY(&o)) == 8); VariantClear(&o); VariantClear(&v); SysFreeString(t);
}

static void t_link(void) {
    IShellLinkW *l = NULL; IPersistFile *f = NULL; WCHAR p[MAX_PATH], w[MAX_PATH], exe[MAX_PATH]; int icon = 0, show = 0; WORD key = 0; char a[MAX_PATH];
    GetTempPathW(MAX_PATH, p); lstrcatW(p, L"trò chơi.lnk"); GetModuleFileNameW(NULL, exe, MAX_PATH);
    check("tạo IShellLinkW", CoCreateInstance(&CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, &IID_IShellLinkW, (void **)&l) == S_OK && l); if (!l) return;
    check("đặt thuộc tính", IShellLinkW_SetPath(l, exe) == S_OK && IShellLinkW_SetArguments(l, L"-cửa sổ") == S_OK && IShellLinkW_SetDescription(l, L"mô tả") == S_OK && IShellLinkW_SetIconLocation(l, exe, 3) == S_OK && IShellLinkW_SetShowCmd(l, SW_SHOWMAXIMIZED) == S_OK && IShellLinkW_SetHotkey(l, 0x241) == S_OK);
    check("IPersistFile Save", IShellLinkW_QueryInterface(l, &IID_IPersistFile, (void **)&f) == S_OK && IPersistFile_IsDirty(f) == S_OK && IPersistFile_Save(f, p, TRUE) == S_OK && IPersistFile_IsDirty(f) == S_FALSE); IPersistFile_Release(f); check("Release hết", IShellLinkW_Release(l) == 0);
    CoCreateInstance(&CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, &IID_IPersistFile, (void **)&f); check("Load", IPersistFile_Load(f, p, STGM_READ) == S_OK && IPersistFile_QueryInterface(f, &IID_IShellLinkW, (void **)&l) == S_OK);
    check("GetPath", IShellLinkW_GetPath(l, w, MAX_PATH, NULL, 0) == S_OK && !lstrcmpiW(w, exe)); check("GetArguments", IShellLinkW_GetArguments(l, w, MAX_PATH) == S_OK && !lstrcmpW(w, L"-cửa sổ")); check("GetDescription", IShellLinkW_GetDescription(l, w, MAX_PATH) == S_OK && !lstrcmpW(w, L"mô tả"));
    check("GetIconLocation", IShellLinkW_GetIconLocation(l, w, MAX_PATH, &icon) == S_OK && icon == 3 && !lstrcmpiW(w, exe)); check("ShowCmd, Hotkey", IShellLinkW_GetShowCmd(l, &show) == S_OK && show == SW_SHOWMAXIMIZED && IShellLinkW_GetHotkey(l, &key) == S_OK && key == 0x241); check("Resolve", IShellLinkW_Resolve(l, NULL, SLR_NO_UI) == S_OK);
    IShellLinkA *la = NULL; check("bản A", IShellLinkW_QueryInterface(l, &IID_IShellLinkA, (void **)&la) == S_OK && IShellLinkA_GetPath(la, a, MAX_PATH, NULL, 0) == S_OK && strstr(a, "com.exe")); IShellLinkA_Release(la); IPersistFile_Release(f); IShellLinkW_Release(l); DeleteFileW(p);
}

typedef void *HS; typedef struct { void *p[3]; } HSH;
static void t_winrt(void) {
    HMODULE m = LoadLibraryA("api-ms-win-core-winrt-string-l1-1-0.dll"), r = LoadLibraryA("combase.dll"); check("nạp combase", m && r); if (!m || !r) return;
    HRESULT (WINAPI *mk)(LPCWSTR, UINT, HS *) = (void *)GetProcAddress(m, "WindowsCreateString"), (WINAPI *ref)(LPCWSTR, UINT, HSH *, HS *) = (void *)GetProcAddress(m, "WindowsCreateStringReference"), (WINAPI *del)(HS) = (void *)GetProcAddress(m, "WindowsDeleteString"), (WINAPI *dup)(HS, HS *) = (void *)GetProcAddress(m, "WindowsDuplicateString"), (WINAPI *cmp)(HS, HS, INT32 *) = (void *)GetProcAddress(m, "WindowsCompareStringOrdinal"), (WINAPI *cat)(HS, HS, HS *) = (void *)GetProcAddress(m, "WindowsConcatString");
    PCWSTR (WINAPI *raw)(HS, UINT32 *) = (void *)GetProcAddress(m, "WindowsGetStringRawBuffer"); HRESULT (WINAPI *fac_)(HS, REFIID, void **) = (void *)GetProcAddress(r, "RoGetActivationFactory");
    HS a = 0, b = 0, d = 0, e = 0; HSH h; INT32 q = 9; UINT32 n = 0; void *o = (void *)1;
    check("HSTRING", mk && mk(L"Vigil", 5, &a) == S_OK && a && !lstrcmpW(raw(a, &n), L"Vigil") && n == 5); check("HSTRING rỗng là NULL", mk(L"", 0, &b) == S_OK && !b && raw(b, &n) && n == 0);
    check("tham chiếu", ref(L"Vigil", 5, &h, &b) == S_OK && cmp(a, b, &q) == S_OK && q == 0); check("nhân đôi tham chiếu", dup(b, &d) == S_OK && d != b && !lstrcmpW(raw(d, NULL), L"Vigil")); check("nối", cat(a, d, &e) == S_OK && !lstrcmpW(raw(e, NULL), L"VigilVigil"));
    check("lớp WinRT chưa có trả lỗi sạch", fac_(a, &IID_IUnknown, &o) == REGDB_E_CLASSNOTREG && !o); del(a); del(d); del(e);
}

static void t_misc(void) {
    ICreateErrorInfo *ce = NULL; IErrorInfo *ei = NULL; BSTR s = NULL;
    check("GetErrorInfo khi trống", GetErrorInfo(0, &ei) == S_FALSE && !ei);
    check("SetErrorInfo", CreateErrorInfo(&ce) == S_OK && ICreateErrorInfo_SetDescription(ce, L"hỏng") == S_OK && ICreateErrorInfo_QueryInterface(ce, &IID_IErrorInfo, (void **)&ei) == S_OK && SetErrorInfo(0, ei) == S_OK); IErrorInfo_Release(ei); ICreateErrorInfo_Release(ce); ei = NULL;
    check("GetErrorInfo lấy đúng một lần", GetErrorInfo(0, &ei) == S_OK && IErrorInfo_GetDescription(ei, &s) == S_OK && text_is(s, L"hỏng") && IErrorInfo_Release(ei) == 0 && GetErrorInfo(0, &ei) == S_FALSE); SysFreeString(s);
    PROPVARIANT p, q; PropVariantInit(&p); p.vt = VT_LPWSTR; p.pwszVal = CoTaskMemAlloc(8); lstrcpyW(p.pwszVal, L"abc"); check("PropVariantCopy", PropVariantCopy(&q, &p) == S_OK && q.vt == VT_LPWSTR && q.pwszVal != p.pwszVal && !lstrcmpW(q.pwszVal, L"abc") && PropVariantClear(&p) == S_OK && p.vt == VT_EMPTY && PropVariantClear(&q) == S_OK);
    HANDLE h[2] = { CreateEventA(NULL, TRUE, FALSE, NULL), CreateEventA(NULL, TRUE, TRUE, NULL) }; DWORD i = 9; check("CoWaitForMultipleHandles", CoWaitForMultipleHandles(0, 1000, 2, h, &i) == S_OK && i == 1); ResetEvent(h[1]); check("chờ hết giờ", CoWaitForMultipleHandles(0, 10, 2, h, &i) == RPC_S_CALLPENDING); CloseHandle(h[0]); CloseHandle(h[1]);
    IUnknown *ftm = NULL, *im = NULL; Counter own = { &counter_v, 1 }; static const GUID mar = { 3, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } };
    check("CoCreateFreeThreadedMarshaler", CoCreateFreeThreadedMarshaler((IUnknown *)&own, &ftm) == S_OK && IUnknown_QueryInterface(ftm, &mar, (void **)&im) == S_OK && own.ref == 2 && IUnknown_Release(im) == 1 && IUnknown_Release(ftm) == 0);
}

static void t_shell(void) { // thanh tác vụ, hộp chọn tệp, WMI, usp10, kéo thả
    static const GUID bar = { 0x56fdf344, 0xfd6d, 0x11d0, { 0x95, 0x8a, 0, 0x60, 0x97, 0xc9, 0xa0, 0x90 } }, bar3 = { 0xea1afb91, 0x9e28, 0x4b86, { 0x90, 0xe9, 0x9e, 0x9f, 0x8a, 0x5e, 0xef, 0xaf } }, open = { 0xdc1c5a9c, 0xe88a, 0x4dde, { 0xa5, 0xa1, 0x60, 0xf8, 0x2a, 0x20, 0xae, 0xf7 } }, iopen = { 0xd57c7288, 0xd4ad, 0x4768, { 0xbe, 0x02, 0x9d, 0x96, 0x95, 0x32, 0xd9, 0x60 } };
    static const GUID loc = { 0x4590f811, 0x1d3a, 0x11d0, { 0x89, 0x1f, 0, 0xaa, 0, 0x4b, 0x2e, 0x24 } }, iloc = { 0xdc12a687, 0x737f, 0x11cf, { 0x88, 0x4d, 0, 0xaa, 0, 0x4b, 0x2e, 0x24 } };
    ITaskbarList3 *tb = NULL; check("ITaskbarList3", CoCreateInstance(&bar, NULL, CLSCTX_ALL, &bar3, (void **)&tb) == S_OK && ITaskbarList3_HrInit(tb) == S_OK && ITaskbarList3_SetProgressValue(tb, NULL, 1, 2) == S_OK && !ITaskbarList3_Release(tb));
    IFileOpenDialog *d = NULL; DWORD opt = 0; IShellItem *it = NULL; check("IFileOpenDialog", CoCreateInstance(&open, NULL, CLSCTX_ALL, &iopen, (void **)&d) == S_OK && IFileOpenDialog_GetOptions(d, &opt) == S_OK && opt && IFileOpenDialog_SetTitle(d, L"Mở") == S_OK && IFileOpenDialog_GetResult(d, &it) != S_OK && IFileOpenDialog_GetFolder(d, &it) == S_OK);
    LPWSTR w = NULL; check("IShellItem", it && IShellItem_GetDisplayName(it, SIGDN_FILESYSPATH, &w) == S_OK && w && !lstrcmpW(w, L"C:\\")); CoTaskMemFree(w); if (it) IShellItem_Release(it); if (d) check("thả hộp chọn tệp", !IFileOpenDialog_Release(d));
    IWbemLocator *l = NULL; IWbemServices *s = NULL; IEnumWbemClassObject *e = NULL; IWbemClassObject *o = NULL; ULONG got = 0; VARIANT v; BSTR ns = SysAllocString(L"ROOT\\CIMV2"), ql = SysAllocString(L"WQL"), q = SysAllocString(L"SELECT * FROM Win32_VideoController");
    check("WMI nối", CoCreateInstance(&loc, NULL, CLSCTX_ALL, &iloc, (void **)&l) == S_OK && IWbemLocator_ConnectServer(l, ns, NULL, NULL, NULL, 0, NULL, NULL, &s) == S_OK);
    check("WMI hỏi card hình", s && IWbemServices_ExecQuery(s, ql, q, WBEM_FLAG_FORWARD_ONLY, NULL, &e) == S_OK && IEnumWbemClassObject_Next(e, 1000, 1, &o, &got) == S_OK && got == 1); VariantInit(&v);
    check("WMI đọc tên", o && IWbemClassObject_Get(o, L"Name", 0, &v, NULL, NULL) == S_OK && v.vt == VT_BSTR && SysStringLen(v.bstrVal) > 3); VariantClear(&v); check("WMI đọc số", o && IWbemClassObject_Get(o, L"AdapterRAM", 0, &v, NULL, NULL) == S_OK && v.vt == VT_I4 && v.lVal); if (o) IWbemClassObject_Release(o);
    check("WMI hết dòng", e && IEnumWbemClassObject_Next(e, 0, 1, &o, &got) == WBEM_S_FALSE && !got); if (e) IEnumWbemClassObject_Release(e); if (s) IWbemServices_Release(s); if (l) IWbemLocator_Release(l); SysFreeString(ns); SysFreeString(ql); SysFreeString(q);
    HMODULE u = LoadLibraryA("usp10.dll"); HRESULT (WINAPI *item)(const WCHAR *, int, int, const SCRIPT_CONTROL *, const SCRIPT_STATE *, SCRIPT_ITEM *, int *) = (void *)GetProcAddress(u, "ScriptItemize"); SCRIPT_ITEM si[8]; int n = 0; check("ScriptItemize", item && item(L"Việt 123", 8, 8, NULL, NULL, si, &n) == S_OK && n == 2 && si[1].iCharPos == 5 && si[2].iCharPos == 8);
    static const WCHAR files[] = L"C:\\a.txt\0C:\\b c.txt\0"; HGLOBAL h = GlobalAlloc(GPTR, sizeof(DROPFILES) + sizeof files); DROPFILES *df = GlobalLock(h); df->pFiles = sizeof *df; df->fWide = TRUE; df->pt.x = 7; memcpy(df + 1, files, sizeof files); GlobalUnlock(h);
    char a[32]; POINT p; check("DragQueryFile", DragQueryFileW((HDROP)h, 0xffffffff, NULL, 0) == 2 && DragQueryFileW((HDROP)h, 1, NULL, 0) == 10 && DragQueryFileA((HDROP)h, 1, a, 32) == 10 && !strcmp(a, "C:\\b c.txt") && DragQueryPoint((HDROP)h, &p) && p.x == 7); DragFinish((HDROP)h);
}

static HRESULT WINAPI twice(void *obj,LONG x,LONG *out) {
    (void)obj; *out=x*2; return S_OK;
}
static void t_typelib(void) {
    DWORD data[160]={0},*dir=data+22,*info=data+82,*f=data+136;
    memcpy(data,"MSFT",4); data[1]=0x10002; data[5]=0x43; data[6]=1; data[8]=1;
    dir[0]=328; dir[1]=100; dir[20]=428; dir[21]=48;
    dir[28]=476; dir[29]=56; dir[36]=532; dir[37]=8;
    info[0]=TKIND_INTERFACE; info[1]=540; info[6]=1; info[11]=24; info[13]=16;
    memcpy(data+107,&CLSID_Counter,16); memcpy(data+113,&CLSID_Git,16);
    data[121]=3; memcpy(data+122,"Lib",3);
    data[125]=4; memcpy(data+126,"Test",4);
    data[129]=5; memcpy(data+130,"Twice",5);
    data[133]=VT_PTR; data[134]=0x80030003; data[135]=48;
    f[0]=48; f[1]=0x80190019; f[3]=24; f[4]=0x409; f[5]=2;
    f[6]=0x80030003; f[8]=1; f[11]=10; f[12]=42; f[13]=32;
    WCHAR path[300];
    swprintf(path,300,L"vigil-%lu.tlb",GetCurrentProcessId());
    HANDLE h=CreateFileW(path,GENERIC_WRITE,0,NULL,CREATE_NEW,0,NULL);
    if (h==INVALID_HANDLE_VALUE) { check("create tlb",0); return; }
    DWORD n=0;
    check("write tlb",WriteFile(h,data,sizeof data,&n,NULL) && n==sizeof data);
    CloseHandle(h);
    ITypeLib *lib=NULL;
    check("MSFT",LoadTypeLibEx(path,REGKIND_NONE,&lib)==S_OK && lib && ITypeLib_GetTypeInfoCount(lib)==1);
    if (lib) {
        ITypeInfo *t=NULL;
        check("type GUID",ITypeLib_GetTypeInfoOfGuid(lib,&CLSID_Git,&t)==S_OK && t);
        if (t) {
            LPOLESTR name=L"twice"; DISPID id=0;
            check("DispGetIDs",DispGetIDsOfNames(t,&name,1,&id)==S_OK && id==42);
            void *vt[]={NULL,NULL,NULL,(void *)twice},**obj=vt;
            VARIANT v,r; VariantInit(&v); VariantInit(&r); V_VT(&v)=VT_I4; V_I4(&v)=21;
            DISPPARAMS d={&v,NULL,1,0};
            check("DispInvoke",DispInvoke(&obj,t,id,DISPATCH_METHOD,&d,&r,NULL,NULL)==S_OK && V_VT(&r)==VT_I4 && V_I4(&r)==42);
            VariantClear(&r); ITypeInfo_Release(t);
        }
        ITypeLib_Release(lib);
    }
    h=CreateFileW(path,GENERIC_WRITE,0,NULL,TRUNCATE_EXISTING,0,NULL);
    if (h!=INVALID_HANDLE_VALUE) {
        WriteFile(h,data,550,&n,NULL); CloseHandle(h); lib=NULL;
        check("truncated MSFT",LoadTypeLibEx(path,REGKIND_NONE,&lib)==TYPE_E_CANTLOADLIBRARY && !lib);
        if (lib) ITypeLib_Release(lib);
    }
    DeleteFileW(path);
}
static void t_local(void) {
    DWORD cookie=0;
    IMoniker *m=NULL;
    LPOLESTR display=NULL;
    check("file moniker",SUCCEEDED(CreateFileMoniker(L"C:\\test.txt",&m)) && m &&
        SUCCEEDED(IMoniker_GetDisplayName(m,NULL,NULL,&display)) && display && !wcscmp(display,L"C:\\test.txt"));
    CoTaskMemFree(display);
    if (m) IMoniker_Release(m);
    if (FAILED(CoRegisterClassObject(&CLSID_Counter,(IUnknown *)&fac,CLSCTX_LOCAL_SERVER,REGCLS_MULTIPLEUSE,&cookie))) {
        check("local register",0); return;
    }
    IClassFactory *f=NULL;
    m=NULL;
    check("class moniker",SUCCEEDED(CreateClassMoniker(&CLSID_Counter,&m)) && m &&
        SUCCEEDED(BindMoniker(m,0,&IID_IClassFactory,(void **)&f)) && f);
    if (f) IClassFactory_Release(f);
    if (m) IMoniker_Release(m);
    char exe[1024],line[1100];
    STARTUPINFOA si={0}; si.cb=sizeof si;
    PROCESS_INFORMATION pi={0};
    GetModuleFileNameA(NULL,exe,sizeof exe);
    snprintf(line,sizeof line,"\"%s\" rpc-client",exe);
    DWORD code=1;
    if (CreateProcessA(exe,line,NULL,NULL,FALSE,0,NULL,NULL,&si,&pi)) {
        if (WaitForSingleObject(pi.hProcess,20000)==WAIT_OBJECT_0) GetExitCodeProcess(pi.hProcess,&code);
        CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    }
    check("COM local process",!code && !live);
    CoRevokeClassObject(cookie);
}
int main(int argc,char **argv) {
    if (argc>1 && !strcmp(argv[1],"typelib")) {
        CoInitialize(NULL); t_typelib(); CoUninitialize(); return bad!=0;
    }
    if (argc>1 && !strcmp(argv[1],"rpc-client")) {
        CoInitialize(NULL);
        IUnknown *u=NULL;
        HRESULT hr=CoCreateInstance(&CLSID_Counter,NULL,CLSCTX_LOCAL_SERVER,&IID_IUnknown,(void **)&u);
        if (u) IUnknown_Release(u);
        CoUninitialize();
        return FAILED(hr)||!u;
    }
    SetConsoleOutputCP(CP_UTF8); t_factory(); t_local(); t_guid(); t_stream(); t_variant(); t_number(); t_array(); t_link(); t_winrt(); t_misc(); t_shell(); CoUninitialize();
    printf("com: %d phép thử, %d sai\n", ran, bad); return bad != 0;
}
