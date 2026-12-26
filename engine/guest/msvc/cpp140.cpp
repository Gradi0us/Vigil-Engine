// msvcp140.dll của engine: phần thư viện C++ của Visual C++ mà chương trình nhập vào. Là mã x64 thật, dựng sẵn thành nt_msvcp_anh.c, nên bảng ảo và lớp cha ảo đúng ABI một cách tự nhiên.
//   dựng: guest/msvc/dung.sh
#include "stream140.h"
extern "C" { int _fltused = 1; int __stdcall DllMain140(void *, ulong, void *);
#ifdef _WIN64
__attribute__((naked)) void __chkstk(void) { __asm__("pushq %rcx\n pushq %rax\n cmpq $0x1000, %rax\n leaq 24(%rsp), %rcx\n jb 2f\n 1: subq $0x1000, %rcx\n orq $0, (%rcx)\n subq $0x1000, %rax\n cmpq $0x1000, %rax\n ja 1b\n 2: subq %rax, %rcx\n orq $0, (%rcx)\n popq %rax\n popq %rcx\n ret"); }
#else
__attribute__((naked)) void _chkstk(void) { __asm__("push %ecx\n lea 8(%esp),%ecx\n sub %eax,%ecx\n mov %esp,%eax\n mov %ecx,%esp\n mov (%eax),%ecx\n pushl 4(%eax)\n ret"); }
#endif
const void *type_info_table[2] __asm__("??_7type_info@@6B@") = { 0, 0 };
void _purecall(void) { abort(); }
int atexit(void (*)(void)) { return 0; } // đối tượng toàn cục của DLL sống tới hết tiến trình
}
void *operator new(usize n) { void *p = malloc(n ? n : 1); if (!p) std::_Xbad_alloc(); return p; }
void *operator new[](usize n) { return operator new(n); }
void operator delete(void *p) noexcept { free(p); } void operator delete(void *p, usize) noexcept { free(p); } void operator delete[](void *p) noexcept { free(p); } void operator delete[](void *p, usize) noexcept { free(p); }

namespace std {
// ======== lỗi ========
static const char *const posix_text[] = { "success", "operation not permitted", "no such file or directory", "no such process", "interrupted", "io error", "no such device or address", "argument list too long", "executable format error", "bad file descriptor", "no child process", "resource unavailable try again", "not enough memory", "permission denied", "bad address", 0, "device or resource busy", "file exists", "cross device link", "no such device",
    "not a directory", "is a directory", "invalid argument", "too many files open in system", "too many files open", "inappropriate io control operation", 0, "file too large", "no space on device", "invalid seek", "read only file system", "too many links", "broken pipe", "argument out of domain", "result out of range", 0, "resource deadlock would occur", 0, "filename too long", "no lock available", "function not supported", "directory not empty", "illegal byte sequence" };
static const struct { int v; const char *s; } posix_more[] = { { 100, "address in use" }, { 101, "address not available" }, { 102, "address family not supported" }, { 103, "connection already in progress" }, { 104, "bad message" }, { 105, "operation canceled" }, { 106, "connection aborted" }, { 107, "connection refused" }, { 108, "connection reset" }, { 109, "destination address required" }, { 110, "host unreachable" }, { 111, "identifier removed" }, { 112, "operation in progress" }, { 113, "already connected" }, { 114, "too many symbolic link levels" }, { 115, "message size" }, { 116, "network down" }, { 117, "network reset" }, { 118, "network unreachable" }, { 119, "no buffer space" }, { 120, "no message available" }, { 121, "no link" }, { 122, "no message" }, { 123, "no protocol option" }, { 124, "no stream resources" }, { 125, "not a stream" }, { 126, "not connected" }, { 127, "state not recoverable" }, { 128, "not a socket" }, { 129, "not supported" }, { 130, "operation not supported" }, { 132, "value too large" }, { 133, "owner dead" }, { 134, "protocol error" }, { 135, "protocol not supported" }, { 136, "wrong protocol type" }, { 137, "stream timeout" }, { 138, "timed out" }, { 139, "text file busy" }, { 140, "operation would block" } };
EXP const char *__cdecl _Syserror_map(int e) { if (e >= 0 && e < (int)(sizeof posix_text / sizeof *posix_text)) return posix_text[e] ? posix_text[e] : "unknown error"; for (auto &m : posix_more) if (m.v == e) return m.s; return "unknown error"; }
EXP int __cdecl _Winerror_map(int e) { // mã Win32 -> errno
    static const short t[][2] = { { 1, 40 }, { 2, 2 }, { 3, 2 }, { 4, 24 }, { 5, 13 }, { 6, 22 }, { 8, 12 }, { 12, 13 }, { 14, 12 }, { 15, 19 }, { 16, 13 }, { 17, 18 }, { 19, 13 }, { 20, 19 }, { 21, 11 }, { 25, 5 }, { 29, 5 }, { 30, 5 }, { 32, 13 }, { 33, 39 }, { 39, 28 }, { 53, 2 }, { 55, 19 }, { 64, 2 }, { 65, 13 }, { 67, 2 }, { 80, 17 }, { 82, 13 }, { 87, 22 }, { 103, 5 }, { 110, 5 }, { 111, 38 }, { 112, 28 }, { 123, 22 }, { 131, 22 }, { 145, 41 }, { 148, 16 }, { 161, 2 }, { 170, 16 }, { 183, 17 }, { 206, 38 }, { 212, 39 }, { 267, 22 }, { 433, 19 }, { 995, 105 }, { 998, 13 }, { 1003, 13 }, { 1237, 11 }, { 1816, 12 }, { 1920, 13 }, { 2404, 16 }, { 10004, 4 }, { 10009, 9 }, { 10013, 13 }, { 10014, 14 }, { 10022, 22 }, { 10024, 24 }, { 10035, 140 }, { 10036, 112 }, { 10037, 103 }, { 10038, 128 }, { 10039, 109 }, { 10040, 115 }, { 10041, 136 }, { 10042, 123 }, { 10043, 135 }, { 10045, 130 }, { 10047, 102 }, { 10048, 100 }, { 10049, 101 }, { 10050, 116 }, { 10051, 118 }, { 10052, 117 }, { 10053, 106 }, { 10054, 108 }, { 10055, 119 }, { 10056, 113 }, { 10057, 126 }, { 10060, 138 }, { 10061, 107 }, { 10063, 38 }, { 10065, 110 } };
    for (auto &m : t) if (m[0] == e) return m[1]; return 0; }
EXP unsigned long __cdecl _Winerror_message(unsigned long e, char *b, unsigned long n) { return FormatMessageA(0x1200, 0, e, 0, b, n, 0); }
static String win_text(int v) { char t[300]; ulong n = _Winerror_message((ulong)v, t, sizeof t - 1); while (n && (u8)t[n - 1] <= 32) n--; t[n] = 0; return String(n ? t : "unknown error"); }
// Visual C++ 2010-2013 khai báo _Winerror_map trả về chuỗi; cùng tên nhưng khác kiểu nên khác tên đã mã hóa. DLL chuyển tiếp msvcp100-120 trỏ về đây.
extern "C" __declspec(dllexport) const char *__cdecl vg_winerror_text(int e) { int v = _Winerror_map(e); return v || !e ? _Syserror_map(v) : "unknown error"; }
struct CatGeneric : error_category { CatGeneric() { addr = 3; } const char *name() const noexcept override { return "generic"; } String message(int v) const override { return String(_Syserror_map(v)); } };
struct CatStream : error_category { CatStream() { addr = 5; } const char *name() const noexcept override { return "iostream"; } String message(int v) const override { return String(v == 1 ? "iostream stream error" : _Syserror_map(v)); } };
struct CatSystem : error_category { CatSystem() { addr = 7; } const char *name() const noexcept override { return "system"; } String message(int v) const override { return win_text(v); } error_condition default_error_condition(int v) const noexcept override { int e = _Winerror_map(v); return e || !v ? error_condition{ e, &cat_generic } : error_condition{ v, &cat_system }; } };
static const char *future_text(int v) { return v == 1 ? "broken promise" : v == 2 ? "future already retrieved" : v == 3 ? "promise already satisfied" : v == 4 ? "no state" : "unknown error"; }
struct CatFuture : error_category { CatFuture() { addr = 1; } const char *name() const noexcept override { return "future"; } String message(int v) const override { return String(future_text(v)); } };
static CatGeneric c_generic; static CatStream c_stream; static CatSystem c_system; static CatFuture c_future;
const error_category &cat_generic = c_generic, &cat_iostream = c_stream, &cat_system = c_system, &cat_future = c_future;
__declspec(noreturn) static void sys_throw(int v, const char *m) { char t[200]; _snprintf(t, sizeof t, m ? "%s: %s" : "%s%s", m ? m : "", _Syserror_map(v)); t[199] = 0; throw system_error(error_code{ v, &cat_generic }, t); }
EXP void __cdecl _Xlength_error(const char *m) { throw length_error(m); } EXP void __cdecl _Xout_of_range(const char *m) { throw out_of_range(m); } EXP void __cdecl _Xinvalid_argument(const char *m) { throw invalid_argument(m); }
EXP void __cdecl _Xoverflow_error(const char *m) { throw overflow_error(m); } EXP void __cdecl _Xruntime_error(const char *m) { throw runtime_error(m); } EXP void __cdecl _Xbad_alloc() { throw bad_alloc(); } EXP void __cdecl _Xbad_function_call() { throw bad_function_call(); }
namespace regex_constants { enum error_type { e_collate }; }
class regex_error : public runtime_error { public: regex_constants::error_type code_; regex_error(regex_constants::error_type e, const char *m) : runtime_error(m), code_(e) {} };
EXP void __cdecl _Xregex_error(regex_constants::error_type e) { static const char *const t[] = { "regex_error(error_collate): The expression contained an invalid collating element name.", "regex_error(error_ctype): The expression contained an invalid character class name.", "regex_error(error_escape): The expression contained an invalid escaped character, or a trailing escape.", "regex_error(error_backref): The expression contained an invalid back reference.", "regex_error(error_brack): The expression contained mismatched [ and ].", "regex_error(error_paren): The expression contained mismatched ( and ).", "regex_error(error_brace): The expression contained mismatched { and }.", "regex_error(error_badbrace): The expression contained an invalid range in a { expression }.", "regex_error(error_range): The expression contained an invalid character range, such as [b-a] in most encodings.", "regex_error(error_space): There was insufficient memory to convert the expression into a finite state machine.", "regex_error(error_badrepeat): One of *?+{ was not preceded by a valid regular expression.", "regex_error(error_complexity): The complexity of an attempted match against a regular expression exceeded a pre-set level.", "regex_error(error_stack): There was insufficient memory to determine whether the regular expression could match the specified character sequence.", "regex_error(error_parse)", "regex_error(error_syntax)" };
    throw regex_error(e, (unsigned)e < 15 ? t[e] : "regex_error"); }
EXP void __cdecl _Throw_C_error(int c) { sys_throw(c == 1 ? 12 : c == 2 ? 138 : c == 3 ? 16 : 22, 0); } // nomem, timedout, busy, error
EXP void __cdecl _Throw_Cpp_error(int c) { static const int code[] = { 22, 36, 1, 11, 11, 11, 22 }; static const char *const t[] = { "invalid argument", 0, 0, 0, 0, 0, 0 }; (void)t; sys_throw((unsigned)c < 7 ? code[c] : 22, 0); }
EXP void __cdecl _Throw_future_error(const error_code &e) { throw future_error(e, future_text(e.v)); }
ios_base::failure::failure(const char *m) : system_error(error_code{ 1, &cat_iostream }, 0) { char t[160]; _snprintf(t, sizeof t, "%s: iostream stream error", m); static_cast<exception &>(*this) = exception((const char *const &)*(new const char *(t))); }
typedef void(__cdecl *raise_fn)(const exception &); EXP raise_fn _Raise_handler = 0;
EXP void __cdecl _Debug_message(const wchar_t *, const wchar_t *, unsigned) { terminate(); } EXP bool __cdecl uncaught_exception() { return __uncaught_exceptions() > 0; } EXP int __cdecl uncaught_exceptions() { return __uncaught_exceptions(); }
EXP unsigned int __cdecl _Random_device() { unsigned v = 0; if (rand_s(&v)) _Xruntime_error("invalid random_device value"); return v; }
typedef void(__cdecl *new_handler)(); static new_handler the_handler; EXP new_handler __cdecl get_new_handler() noexcept { return the_handler; } EXP new_handler __cdecl set_new_handler(new_handler h) noexcept { return __atomic_exchange_n(&the_handler, h, __ATOMIC_SEQ_CST); }

// ======== khóa của thư viện và locale ========
static struct RecLock { void *srw; ulong owner; int depth; void in() { ulong me = GetCurrentThreadId(); if (__atomic_load_n(&owner, __ATOMIC_RELAXED) == me) { depth++; return; } AcquireSRWLockExclusive(&srw); __atomic_store_n(&owner, me, __ATOMIC_RELAXED); depth = 1; } void out() { if (--depth) return; __atomic_store_n(&owner, 0ul, __ATOMIC_RELAXED); ReleaseSRWLockExclusive(&srw); } } locks[8];
void __cdecl _Lockit::_Lockit_ctor(int k) noexcept { locks[k & 7].in(); } void __cdecl _Lockit::_Lockit_dtor(int k) noexcept { locks[k & 7].out(); }
void __cdecl _Lockit::_Lockit_ctor(_Lockit *l) noexcept { _Lockit_ctor(l, 0); } void __cdecl _Lockit::_Lockit_ctor(_Lockit *l, int k) noexcept { l->_Locktype = k & 7; locks[k & 7].in(); } void __cdecl _Lockit::_Lockit_dtor(_Lockit *l) noexcept { locks[l->_Locktype & 7].out(); }
_Lockit::_Lockit() { _Lockit_ctor(this); } _Lockit::_Lockit(int k) noexcept { _Lockit_ctor(this, k); } _Lockit::~_Lockit() noexcept { _Lockit_dtor(this); }
void __cdecl _Init_locks::_Init_locks_ctor(_Init_locks *) {} void __cdecl _Init_locks::_Init_locks_dtor(_Init_locks *) noexcept {} _Init_locks::_Init_locks() {} _Init_locks::~_Init_locks() noexcept {}
int locale::id::_Id_cnt = 0;
locale::id::operator usize() { usize v = __atomic_load_n(&_Id, __ATOMIC_ACQUIRE); if (!v) { _Lockit l(0); if (!(v = _Id)) { v = (usize)++_Id_cnt; __atomic_store_n(&_Id, v, __ATOMIC_RELEASE); } } return v; }
locale::_Locimp *locale::_Locimp::_Clocptr = 0; static locale::facet *global_imp; alignas(16) static char classic_mem[sizeof(locale)];
locale::_Locimp *__cdecl locale::_Locimp::_New_Locimp(bool t) { return new _Locimp(t); } locale::_Locimp *__cdecl locale::_Locimp::_New_Locimp(const _Locimp &o) { return new _Locimp(o); }
void __cdecl locale::_Locimp::_Locimp_dtor(_Locimp *p) { _Lockit l(0); for (usize i = 0; i < p->_Facetcount; i++) if (p->_Facetvec[i]) { _Facet_base *d = p->_Facetvec[i]->_Decref(); if (d) delete d; } free(p->_Facetvec); p->_Facetvec = 0; p->_Facetcount = 0; }
locale::_Locimp::~_Locimp() noexcept { _Locimp_dtor(this); }
void __cdecl locale::_Locimp::_Locimp_ctor(_Locimp *p, const _Locimp &o) { _Lockit l(0); if (&o == _Clocptr && !o._Facetcount) return; if (o._Facetcount) { p->_Facetvec = (facet **)calloc(o._Facetcount, sizeof(facet *)); if (!p->_Facetvec) _Xbad_alloc(); p->_Facetcount = o._Facetcount; for (usize i = 0; i < o._Facetcount; i++) if ((p->_Facetvec[i] = o._Facetvec[i])) p->_Facetvec[i]->_Incref(); } p->_Catmask = o._Catmask; }
void __cdecl locale::_Locimp::_Locimp_Addfac(_Locimp *p, facet *f, usize id) { _Lockit l(0); if (p->_Facetcount <= id) { usize n = id + 1 < 40 ? 40 : id + 1; facet **v = (facet **)realloc(p->_Facetvec, n * sizeof(facet *)); if (!v) _Xbad_alloc(); memset(v + p->_Facetcount, 0, (n - p->_Facetcount) * sizeof(facet *)); p->_Facetvec = v; p->_Facetcount = n; } f->_Incref(); facet *o = p->_Facetvec[id]; p->_Facetvec[id] = f; if (o) { _Facet_base *d = o->_Decref(); if (d) delete d; } }
void locale::_Locimp::_Addfac(facet *f, usize id) { _Locimp_Addfac(this, f, id); }
locale::_Locimp *__cdecl locale::_Locimp::_Makeloc(const _Locinfo &l, int cat, _Locimp *p, const locale *) { p->_Catmask |= cat; p->_Name = l._Getname(); return p; } // facet thiếu được tạo khi có người hỏi (use_facet)
void __cdecl locale::_Locimp::_Makewloc(const _Locinfo &, int, _Locimp *, const locale *) {} void __cdecl locale::_Locimp::_Makeushloc(const _Locinfo &, int, _Locimp *, const locale *) {} void __cdecl locale::_Locimp::_Makexloc(const _Locinfo &, int, _Locimp *, const locale *) {}
locale::_Locimp *__cdecl locale::_Init(bool ref) { _Lockit l(0); if (!global_imp) { _Locimp *p = _Locimp::_New_Locimp(false); p->_Name = "C"; p->_Catmask = all; _Locimp::_Clocptr = p; global_imp = p; p->_Incref(); *(_Locimp **)(classic_mem + sizeof(void *)) = p; } if (ref) global_imp->_Incref(); return static_cast<_Locimp *>(global_imp); }
locale::_Locimp *__cdecl locale::_Getgloballocale() { return static_cast<_Locimp *>(global_imp); } void __cdecl locale::_Setgloballocale(void *p) { global_imp = (facet *)p; }
locale::locale() noexcept { _Ptr = _Init(true); }
const locale::facet *locale::_Getfacet(usize i) const { const facet *f = i < _Ptr->_Facetcount ? _Ptr->_Facetvec[i] : 0; if (f || !_Ptr->_Xparent) return f; _Locimp *g = _Getgloballocale(); return i < g->_Facetcount ? g->_Facetvec[i] : 0; }
const locale &__cdecl locale::classic() { _Init(); return *(const locale *)classic_mem; } locale __cdecl locale::empty() { return locale(_Locimp::_New_Locimp(true)); }
locale __cdecl locale::global(const locale &n) { locale old; _Lockit l(0); if (n._Ptr != global_imp) { _Facet_base *d = global_imp->_Decref(); if (d) delete d; global_imp = n._Ptr; global_imp->_Incref(); const char *s = n.c_str(); if (s[0] != '*') setlocale(0, s); } return old; }
bool locale::operator==(const locale &o) const noexcept { if (_Ptr == o._Ptr) return true; const char *a = c_str(), *b = o.c_str(); if (a[0] == '*') return false; while (*a && *a == *b) a++, b++; return *a == *b; }
void __cdecl _Locinfo::_Locinfo_ctor(_Locinfo *l, const char *s) { const char *o = setlocale(0, 0); l->_Oldlocname = o ? o : ""; if (s) s = setlocale(0, s); l->_Newlocname = s ? s : "*"; }
void __cdecl _Locinfo::_Locinfo_ctor(_Locinfo *l, int cat, const char *s) { const char *o = setlocale(0, 0); l->_Oldlocname = o ? o : ""; l->_Newlocname = "*"; _Locinfo_Addcats(l, cat, s); }
_Locinfo &__cdecl _Locinfo::_Locinfo_Addcats(_Locinfo *l, int cat, const char *s) { if (s[0] == '*' && !s[1]) return *l; const char *r = 0; if (!cat) r = setlocale(0, 0); else if (cat == locale::all) r = setlocale(0, s); else for (int i = 0; i < 6; i++) if (cat & 1 << i) r = setlocale(i + 1, s); l->_Newlocname = r ? r : "*"; return *l; }
void __cdecl _Locinfo::_Locinfo_dtor(_Locinfo *l) { if (!l->_Oldlocname.empty()) setlocale(0, l->_Oldlocname.c_str()); }
_Ctypevec _Locinfo::_Getctype() const { return ::_Getctype(); } _Cvtvec _Locinfo::_Getcvt() const { return ::_Getcvt(); } _Collvec _Locinfo::_Getcoll() const { return ::_Getcoll(); }
static const char days[] = ":Sun:Sunday:Mon:Monday:Tue:Tuesday:Wed:Wednesday:Thu:Thursday:Fri:Friday:Sat:Saturday", months[] = ":Jan:January:Feb:February:Mar:March:Apr:April:May:May:Jun:June:Jul:July:Aug:August:Sep:September:Oct:October:Nov:November:Dec:December";
static const wchar_t wdays[] = L":Sun:Sunday:Mon:Monday:Tue:Tuesday:Wed:Wednesday:Thu:Thursday:Fri:Friday:Sat:Saturday", wmonths[] = L":Jan:January:Feb:February:Mar:March:Apr:April:May:May:Jun:June:Jul:July:Aug:August:Sep:September:Oct:October:Nov:November:Dec:December";
const char *_Locinfo::_Getdays() const { return days; } const char *_Locinfo::_Getmonths() const { return months; } const u16 *_Locinfo::_W_Getdays() const { return (const u16 *)wdays; } const u16 *_Locinfo::_W_Getmonths() const { return (const u16 *)wmonths; }
EXP void __cdecl _Facet_Register(_Facet_base *) {} // facet mặc định sống tới hết tiến trình

// ======== ios_base ========
int ios_base::_Index = 0; bool ios_base::_Sync = true; static ios_base *std_list[10]; static int std_open[10];
int ios_base::Init::_Init_cnt = 1; int &__cdecl ios_base::Init::_Init_cnt_func() { return _Init_cnt; } static void flush_std(); void __cdecl ios_base::Init::_Init_ctor(Init *) { aadd(&_Init_cnt, 1); } void __cdecl ios_base::Init::_Init_dtor(Init *) { if (aadd(&_Init_cnt, -1) <= 2) flush_std(); } ios_base::Init::Init() { _Init_ctor(this); } ios_base::Init::~Init() noexcept { _Init_dtor(this); }
void ios_base::clear(iostate s, bool re) { _Mystate = s & 0x17; int f = _Mystate & _Except; if (!f) return; if (re) throw; throw failure(f & 4 ? "ios_base::badbit set" : f & 2 ? "ios_base::failbit set" : "ios_base::eofbit set"); }
int __cdecl ios_base::xalloc() { return aadd(&_Index, 1); }
ios_base::_Iosarray &ios_base::_Findarr(int i) { static _Iosarray stub; _Iosarray *q = 0; if (i < 0) { setstate(4); return stub; } for (_Iosarray *p = _Arr; p; p = p->next) { if (p->i == i) return *p; if (!q && !p->lo && !p->vp) q = p; } if (q) { q->i = i; return *q; } return *(_Arr = new _Iosarray{ _Arr, i, 0, 0 }); }
void ios_base::_Tidy() noexcept { _Callfns(erase_event); for (_Iosarray *p = _Arr, *n; p; p = n) { n = p->next; delete p; } _Arr = 0; for (_Fnarray *p = _Calls, *n; p; p = n) { n = p->next; delete p; } _Calls = 0; }
ios_base &ios_base::copyfmt(const ios_base &o) { if (this != &o) { _Tidy(); *_Ploc = *o._Ploc; _Fmtfl = o._Fmtfl; _Prec = o._Prec; _Wide = o._Wide; for (_Iosarray *p = o._Arr; p; p = p->next) if (p->lo || p->vp) { iword(p->i) = p->lo; pword(p->i) = p->vp; } for (_Fnarray *p = o._Calls; p; p = p->next) register_callback(p->f, p->i); _Callfns(copyfmt_event); exceptions(o._Except); } return *this; }
void __cdecl ios_base::_Ios_base_dtor(ios_base *p) { if (0 < p->_Stdstr && --std_open[p->_Stdstr] > 0) return; p->_Tidy(); delete p->_Ploc; p->_Ploc = 0; }
ios_base::~ios_base() noexcept { _Ios_base_dtor(this); }
void ios_base::_Init() { _Ploc = 0; _Stdstr = 0; _Except = 0; _Fmtfl = F_SKIPWS | F_DEC; _Prec = 6; _Wide = 0; _Arr = 0; _Calls = 0; clear(0); _Ploc = new locale; }
void __cdecl ios_base::_Addstd(ios_base *p) { _Lockit l(2); usize i = 1; for (; i < 8; i++) if (!std_list[i] || std_list[i] == p) break; p->_Stdstr = i; std_list[i] = p; std_open[i]++; }
bool __cdecl ios_base::sync_with_stdio(bool v) { _Lockit l(2); bool o = _Sync; _Sync = v; return o; }
template <class T> static INL void swp(T &a, T &b) { T t = a; a = b; b = t; }
void ios_base::swap(ios_base &o) noexcept { if (this == &o) return; swp(_Mystate, o._Mystate); swp(_Except, o._Except); swp(_Fmtfl, o._Fmtfl); swp(_Prec, o._Prec); swp(_Wide, o._Wide); swp(_Arr, o._Arr); swp(_Calls, o._Calls); swp(_Ploc, o._Ploc); }

// ======== số thành chữ ========
int num_int(char *o, u64 v, bool neg, bool sg, int fl) { char t[32]; int n = 0, r = fl & F_RADIX; char *s = o; const char *dg = fl & F_UPPER ? "0123456789ABCDEF" : "0123456789abcdef"; u64 x = v;
    if (r == F_HEX) { do t[n++] = dg[x & 15]; while (x >>= 4); if (fl & F_BASE && v) { *o++ = '0'; *o++ = fl & F_UPPER ? 'X' : 'x'; } } else if (r == F_OCT) { do t[n++] = (char)('0' + (x & 7)); while (x >>= 3); if (fl & F_BASE && v) t[n++] = '0'; }
    else { do t[n++] = (char)('0' + x % 10); while (x /= 10); if (neg) *o++ = '-'; else if (sg && fl & F_POS) *o++ = '+'; } while (n) *o++ = t[--n]; return (int)(o - s); }
int num_real(char *o, usize cap, double v, int fl, streamsize pr) { char f[16], *p = f; int ff = fl & F_FLOAT; bool up = fl & F_UPPER; *p++ = '%'; if (fl & F_POS) *p++ = '+'; if (fl & F_POINT) *p++ = '#'; if (ff != F_FLOAT) { *p++ = '.'; *p++ = '*'; } *p++ = ff == F_FIXED ? (up ? 'F' : 'f') : ff == F_SCI ? (up ? 'E' : 'e') : ff == F_FLOAT ? (up ? 'A' : 'a') : (up ? 'G' : 'g'); *p = 0;
    int k = pr <= 0 && ff != F_FIXED && !(pr == 0 && ff) ? (pr < 0 || !ff ? (pr == 0 ? 0 : 6) : 0) : pr < 0 ? 6 : (int)pr; int n = ff == F_FLOAT ? _snprintf(o, cap, f, v) : _snprintf(o, cap, f, k, v); return n < 0 ? (int)cap : n; }

// ======== lớp có sẵn cho char, wchar_t, unsigned short ========
#define IDS(E) template <> EXP locale::id ctype<E>::id; template <> locale::id numpunct<E>::id; template <> locale::id num_put<E, ostreambuf_iterator<E, char_traits<E>>>::id; template <> locale::id num_get<E, istreambuf_iterator<E, char_traits<E>>>::id; template <> locale::id codecvt<E, char, _Mbstatet>::id;
template <class E> locale::id ctype<E>::id; template <class E> locale::id numpunct<E>::id; template <class E, class O> locale::id num_put<E, O>::id; template <class E, class O> locale::id num_get<E, O>::id; template <class E, class B, class S> locale::id codecvt<E, B, S>::id; EXP locale::id ctype<char>::id; EXP locale::id codecvt<char, char, _Mbstatet>::id;
template class EXP fpos<_Mbstatet>; template class EXP _Yarn<char>; template class EXP _Yarn<wchar_t>;
template class EXP ctype<wchar_t>; template class EXP ctype<u16>; template class EXP codecvt<wchar_t, char, _Mbstatet>; template class EXP codecvt<u16, char, _Mbstatet>; template class EXP codecvt<char16_t, char, _Mbstatet>; template class EXP codecvt<char32_t, char, _Mbstatet>;
#define SET(E) template class EXP numpunct<E>; template class EXP num_put<E, ostreambuf_iterator<E, char_traits<E>>>; template class EXP num_get<E, istreambuf_iterator<E, char_traits<E>>>; template class EXP basic_streambuf<E, char_traits<E>>; template class EXP basic_ios<E, char_traits<E>>; template class EXP basic_ostream<E, char_traits<E>>; template class EXP basic_istream<E, char_traits<E>>; template class EXP basic_iostream<E, char_traits<E>>;
SET(char) SET(wchar_t) SET(u16)
// facet mà thân nằm trong tiêu đề của chương trình, DLL chỉ giữ số id chung
template <class E> class EXP collate : public locale::facet { public: static locale::id id; }; template <class E> locale::id collate<E>::id; template <class E> class EXP messages : public locale::facet { public: static locale::id id; }; template <class E> locale::id messages<E>::id;
template <class E, bool I> class EXP moneypunct : public locale::facet { public: static locale::id id; }; template <class E, bool I> locale::id moneypunct<E, I>::id; template <class E, class O> class EXP money_put : public locale::facet { public: static locale::id id; }; template <class E, class O> locale::id money_put<E, O>::id; template <class E, class O> class EXP money_get : public locale::facet { public: static locale::id id; }; template <class E, class O> locale::id money_get<E, O>::id;
template <class E, class O> class EXP time_put : public locale::facet { public: static locale::id id; explicit time_put(usize r = 0) : facet(r) {} explicit time_put(const _Locinfo &, usize r = 0) : facet(r) {} static usize __cdecl _Getcat(const facet **p = 0, const locale * = 0) { if (p && !*p) *p = new time_put((usize)0); return 5; }
    O put(O d, ios_base &s, E f, const tm *t, char k, char m = 0) const { return do_put(d, s, f, t, k, m); } O put(O d, ios_base &s, E f, const tm *t, const E *a, const E *b) const { for (; a != b; a++) { if (*a != '%') { d.put(*a); continue; } if (++a == b) { d.put('%'); break; } char m = 0; if (*a == 'E' || *a == 'O' || *a == 'Q' || *a == '#') { m = (char)*a; if (++a == b) { d.put('%'); d.put((E)m); break; } } d = do_put(d, s, f, t, (char)*a, m); } return d; }
protected: ~time_put() noexcept override {} virtual O do_put(O d, ios_base &, E, const tm *t, char k, char m) const { char f[6] = " %", b[512]; int n = 2; if (m) f[n++] = m; f[n++] = k; f[n] = 0; usize g = strftime(b, sizeof b, f, t); for (usize i = 1; i < g;) { u32 c = (u8)b[i]; int u = 1; if (sizeof(E) == 2 && c >= 0x80) { u = wide_code<E>::get(&c, b + i, g - i, 0); if (u < 1) { u = 1; c = '?'; } } d.put((E)c); i += (usize)u; } return d; } };
template <class E, class O> locale::id time_put<E, O>::id;
template <class E, class I> class EXP time_get : public locale::facet { public: static locale::id id; }; template <class E, class I> locale::id time_get<E, I>::id;
#define SETF(E) template class EXP collate<E>; template class EXP messages<E>; template class EXP moneypunct<E, true>; template class EXP moneypunct<E, false>; template class EXP money_put<E, ostreambuf_iterator<E, char_traits<E>>>; template class EXP money_get<E, istreambuf_iterator<E, char_traits<E>>>; template class EXP time_put<E, ostreambuf_iterator<E, char_traits<E>>>; template class EXP time_get<E, istreambuf_iterator<E, char_traits<E>>>;
SETF(char) SETF(wchar_t) SETF(u16)

// ======== cout, cin, cerr, clog: đệm đi thẳng qua stdio nên lẫn với printf vẫn đúng thứ tự ========
template <class E> struct StdBuf : basic_streambuf<E, char_traits<E>> { typedef typename ei<E>::t I; FILE *f; StdBuf(FILE *p) : f(p) {}
    static int wr(char c, FILE *f) { return fputc((u8)c, f); } static int rd(char, FILE *f) { return fgetc(f); } static int un(char c, FILE *f) { return ungetc((u8)c, f); } template <class W> static u16 wr(W c, FILE *f) { return fputwc((u16)c, f); } template <class W> static u16 rd(W, FILE *f) { return fgetwc(f); } template <class W> static u16 un(W c, FILE *f) { return ungetwc((u16)c, f); }
    I overflow(I c) override { return c == ei<E>::eof ? 0 : (I)wr((E)c, f); } I uflow() override { return (I)rd(E(), f); } I underflow() override { I c = uflow(); if (c != ei<E>::eof) un((E)c, f); return c; } I pbackfail(I c) override { return c == ei<E>::eof ? c : (I)un((E)c, f); }
    streamsize xsputn(const E *p, streamsize n) override { if (sizeof(E) == 1) return (streamsize)fwrite(p, 1, (usize)n, f); streamsize i = 0; while (i < n && wr(p[i], f) != 0xffff) i++; return i; } int sync() override { return fflush(f) ? -1 : 0; } };
#pragma init_seg(lib)
static StdBuf<char> b_in(__acrt_iob_func(0)), b_out(__acrt_iob_func(1)), b_err(__acrt_iob_func(2)); static StdBuf<wchar_t> wb_in(__acrt_iob_func(0)), wb_out(__acrt_iob_func(1)), wb_err(__acrt_iob_func(2));
EXP extern istream cin; EXP extern ostream cout, cerr, clog; EXP extern wistream wcin; EXP extern wostream wcout, wcerr, wclog;
istream cin(&b_in, true); ostream cout(&b_out, true), cerr(&b_err, true), clog(&b_err, true); wistream wcin(&wb_in, true); wostream wcout(&wb_out, true), wcerr(&wb_err, true), wclog(&wb_err, true);
EXP istream *_Ptr_cin = &cin; EXP ostream *_Ptr_cout = &cout, *_Ptr_cerr = &cerr, *_Ptr_clog = &clog; EXP wistream *_Ptr_wcin = &wcin; EXP wostream *_Ptr_wcout = &wcout, *_Ptr_wcerr = &wcerr, *_Ptr_wclog = &wclog;
static void tie_std() { cin.tie(&cout); cerr.tie(&cout); cerr.setf(F_UNITBUF); wcin.tie(&wcout); wcerr.tie(&wcout); wcerr.setf(F_UNITBUF); } static void flush_std() { try { cout.flush(); clog.flush(); } catch (...) {} }

// ======== mở tệp cho basic_filebuf ========
template <class C> static FILE *open_mode(const C *name, int mode, int prot, FILE *(*op)(const C *, const C *, int)) {
    static const struct { int m; const char *s; } t[] = { { 1, "r" }, { 2, "w" }, { 2 | 16, "w" }, { 2 | 8, "a" }, { 1 | 2, "r+" }, { 1 | 2 | 16, "w+" }, { 1 | 2 | 8, "a+" }, { 8, "a" }, { 1 | 8, "a+" } };
    bool ate = mode & 4, bin = mode & 0x20, must = mode & 0x40, fresh = mode & 0x80; int m = mode & 0x1b; if (m == 1 || m == 3) {} static const C rd[] = { 'r', 0 };
    for (auto &e : t) if (e.m == m) { FILE *f; if ((must || fresh) && m != 1) { f = op(name, rd, prot); if (f) { fclose(f); if (fresh && m & 10) return 0; } else if (must) return 0; } C s[5]; int n = 0; while (e.s[n]) { s[n] = (C)e.s[n]; n++; } if (bin) s[n++] = 'b'; s[n] = 0; f = op(name, s, prot); if (f && ate && _fseeki64(f, 0, 2)) { fclose(f); return 0; } return f; }
    return 0; }
static FILE *op_a(const char *n, const char *m, int p) { return _fsopen(n, m, p); } static FILE *op_w(const wchar_t *n, const wchar_t *m, int p) { return _wfsopen(n, m, p); }
}
struct _iobuf;
namespace std {
EXP _iobuf *__cdecl _Fiopen(const char *n, int m, int p) { return (_iobuf *)open_mode<char>(n, m, p, op_a); } EXP _iobuf *__cdecl _Fiopen(const wchar_t *n, int m, int p) { return (_iobuf *)open_mode<wchar_t>(n, m, p, op_w); } EXP _iobuf *__cdecl _Fiopen(const u16 *n, int m, int p) { return (_iobuf *)open_mode<wchar_t>((const wchar_t *)n, m, p, op_w); }
EXP extern const streamoff _BADOFF = -1; EXP i64 _Fpz = 0;
template <class A> struct EXP _Smanip { _Smanip(void(__cdecl *f)(ios_base &, A), A a) : _Pfun(f), _Manarg(a) {} void(__cdecl *_Pfun)(ios_base &, A); A _Manarg; };
static void __cdecl m_prec(ios_base &s, streamsize n) { s.precision(n); } static void __cdecl m_wide(ios_base &s, streamsize n) { s.width(n); } static void __cdecl m_base(ios_base &s, int b) { s.setf(b == 8 ? F_OCT : b == 10 ? F_DEC : b == 16 ? F_HEX : 0, F_RADIX); } static void __cdecl m_set(ios_base &s, int f) { s.setf(f); } static void __cdecl m_reset(ios_base &s, int f) { s.setf(0, f); }
EXP _Smanip<streamsize> __cdecl setprecision(streamsize n) { return _Smanip<streamsize>(m_prec, n); } EXP _Smanip<streamsize> __cdecl setw(streamsize n) { return _Smanip<streamsize>(m_wide, n); } EXP _Smanip<int> __cdecl setbase(int n) { return _Smanip<int>(m_base, n); } EXP _Smanip<int> __cdecl setiosflags(int n) { return _Smanip<int>(m_set, n); } EXP _Smanip<int> __cdecl resetiosflags(int n) { return _Smanip<int>(m_reset, n); }

// ======== _Pad: mở luồng, chờ luồng kia chạy ========
}
#include "luong140.h"
#include "phu140.h"
extern "C" { typedef void(__cdecl *Pvfv)(void);
#pragma section(".CRT$XCA", long, read)
#pragma section(".CRT$XCZ", long, read)
__declspec(allocate(".CRT$XCA")) Pvfv first_init[] = { 0 }; __declspec(allocate(".CRT$XCZ")) Pvfv last_init[] = { 0 };
int __stdcall DllMain140(void *, ulong why, void *) { if (why == 1) { std::locale::classic(); for (Pvfv *p = first_init; p < last_init; p++) if (*p) (*p)(); std::tie_std(); } else if (why == 0) std::flush_std(); else if (why == 3) thread_gone(); return 1; } }
