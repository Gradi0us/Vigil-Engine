// Khai báo tối thiểu của thư viện C++ theo ABI của Visual C++ 2015 trở đi. Tự viết từ chuẩn C++ và tài liệu ABI; tên và thứ tự trường phải đúng vì mã chương trình đọc thẳng.
#pragma once
typedef unsigned char u8; typedef unsigned short u16; typedef unsigned u32; typedef long long i64; typedef unsigned long long u64;
#ifdef _WIN64
typedef unsigned long long usize; typedef long long isize;
#else
typedef unsigned usize; typedef int isize;
#endif
#define IMP __declspec(dllimport)
#define EXP __declspec(dllexport)
#define INL __forceinline
struct FILE; typedef unsigned long ulong;
struct _Mbstatet { unsigned long _Wchar; unsigned short _Byte, _State; };
struct _Ctypevec { unsigned int _Page; const short *_Table; int _Delfl; const wchar_t *_LocaleName; };
struct _Cvtvec { unsigned int _Page; unsigned int _Mbcurmax; int _Isclocale; unsigned char _Isleadbyte[32]; };
struct _Collvec { unsigned int _Page; const wchar_t *_LocaleName; };
struct lconv { char *decimal_point, *thousands_sep, *grouping; };
struct tm { int tm_sec, tm_min, tm_hour, tm_mday, tm_mon, tm_year, tm_wday, tm_yday, tm_isdst; };
extern "C" {
IMP void *malloc(usize); IMP void free(void *); IMP void *calloc(usize, usize); IMP void *realloc(void *, usize);
IMP void *memcpy(void *, const void *, usize); IMP void *memmove(void *, const void *, usize); IMP void *memset(void *, int, usize); IMP int memcmp(const void *, const void *, usize); IMP void *memchr(const void *, int, usize);
IMP FILE *__acrt_iob_func(unsigned); IMP int fputc(int, FILE *); IMP int fgetc(FILE *); IMP int ungetc(int, FILE *); IMP u16 fputwc(u16, FILE *); IMP u16 fgetwc(FILE *); IMP u16 ungetwc(u16, FILE *); IMP usize fwrite(const void *, usize, usize, FILE *); IMP int fflush(FILE *); IMP int fclose(FILE *); IMP int _fseeki64(FILE *, i64, int);
IMP FILE *_wfsopen(const wchar_t *, const wchar_t *, int); IMP FILE *_fsopen(const char *, const char *, int);
IMP int __stdio_common_vsprintf(u64, char *, usize, const char *, void *, __builtin_va_list);
IMP double strtod(const char *, char **); IMP float strtof(const char *, char **); IMP i64 _strtoi64(const char *, char **, int); IMP u64 _strtoui64(const char *, char **, int);
IMP const u16 *__pctype_func(void); IMP lconv *localeconv(void); IMP int *_errno(void); IMP char *strerror(int); IMP char *setlocale(int, const char *); IMP usize strftime(char *, usize, const char *, const tm *);
IMP void abort(void); IMP void terminate(void); IMP int rand_s(unsigned *);
IMP usize _beginthreadex(void *, unsigned, unsigned(__stdcall *)(void *), void *, unsigned, unsigned *); IMP void _endthreadex(unsigned);
struct EhData { const char *what; bool free; };
IMP void __std_exception_copy(const EhData *, EhData *); IMP void __std_exception_destroy(EhData *);
IMP void **__current_exception(void); IMP int __uncaught_exceptions(void);
IMP void __stdcall _CxxThrowException(void *, void *);
// kernel32
IMP void __stdcall AcquireSRWLockExclusive(void *); IMP void __stdcall ReleaseSRWLockExclusive(void *); IMP u8 __stdcall TryAcquireSRWLockExclusive(void *);
IMP void __stdcall AcquireSRWLockShared(void *); IMP void __stdcall ReleaseSRWLockShared(void *); IMP u8 __stdcall TryAcquireSRWLockShared(void *);
IMP int __stdcall SleepConditionVariableSRW(void *, void *, ulong, ulong); IMP void __stdcall WakeConditionVariable(void *); IMP void __stdcall WakeAllConditionVariable(void *);
IMP int __stdcall WaitOnAddress(volatile void *, void *, usize, ulong); IMP void __stdcall WakeByAddressSingle(void *); IMP void __stdcall WakeByAddressAll(void *);
IMP ulong __stdcall GetCurrentThreadId(void); IMP void *__stdcall GetCurrentThread(void); IMP ulong __stdcall GetCurrentProcessId(void); IMP void __stdcall Sleep(ulong); IMP int __stdcall SwitchToThread(void); IMP ulong __stdcall WaitForSingleObject(void *, ulong); IMP int __stdcall CloseHandle(void *); IMP int __stdcall GetExitCodeThread(void *, ulong *);
IMP int __stdcall QueryPerformanceCounter(i64 *); IMP int __stdcall QueryPerformanceFrequency(i64 *); IMP void __stdcall GetSystemTimePreciseAsFileTime(u64 *); IMP u64 __stdcall GetTickCount64(void); IMP ulong __stdcall GetLastError(void); IMP void __stdcall SetLastError(ulong);
IMP void __stdcall GetNativeSystemInfo(void *); IMP ulong __stdcall FormatMessageA(ulong, const void *, ulong, ulong, char *, ulong, void *);
IMP int __stdcall MultiByteToWideChar(unsigned, ulong, const char *, int, wchar_t *, int); IMP int __stdcall WideCharToMultiByte(unsigned, ulong, const wchar_t *, int, char *, int, const char *, int *);
IMP int __stdcall GetStringTypeW(ulong, const wchar_t *, int, u16 *);
IMP void *__stdcall CreateThreadpoolWork(void *, void *, void *); IMP void __stdcall SubmitThreadpoolWork(void *); IMP void __stdcall CloseThreadpoolWork(void *); IMP void __stdcall WaitForThreadpoolWorkCallbacks(void *, int); IMP int __stdcall TrySubmitThreadpoolCallback(void *, void *, void *);
IMP void __stdcall RaiseException(ulong, ulong, ulong, const usize *); IMP void *__stdcall CreateEventA(void *, int, int, const char *); IMP int __stdcall SetEvent(void *); IMP int __stdcall ResetEvent(void *);
IMP void *__stdcall RtlPcToFileHeader(void *, void **); IMP ulong __stdcall TlsAlloc(void); IMP void *__stdcall TlsGetValue(ulong); IMP int __stdcall TlsSetValue(ulong, void *);
}
inline void *operator new(usize, void *p) noexcept { return p; }
__attribute__((format(printf, 3, 4))) inline int _snprintf(char *b, usize n, const char *f, ...) { __builtin_va_list v; __builtin_va_start(v, f); int r = __stdio_common_vsprintf(2, b, n, f, 0, v); __builtin_va_end(v); return r; }
template <class T> struct unconst { typedef T t; }; template <class T> struct unconst<const T> { typedef T t; };
static INL usize slen(const char *s) { usize n = 0; while (s[n]) n++; return n; }
static INL void pause() { __asm__ volatile("pause"); }
template <class T> static INL T aadd(T volatile *p, T v) { return __atomic_fetch_add(p, v, __ATOMIC_SEQ_CST); }

namespace std {
typedef i64 streamoff; typedef i64 streamsize;
class exception {
public:
    exception() noexcept : d{ 0, false } {}
    explicit exception(const char *const &m) noexcept : d{ 0, false } { EhData s = { m, true }; __std_exception_copy(&s, &d); }
    exception(const char *const &m, int) noexcept : d{ m, false } {}
    exception(const exception &o) noexcept : d{ 0, false } { __std_exception_copy(&o.d, &d); }
    exception &operator=(const exception &o) noexcept { if (this != &o) { __std_exception_destroy(&d); __std_exception_copy(&o.d, &d); } return *this; }
    virtual ~exception() noexcept { __std_exception_destroy(&d); }
    virtual const char *what() const { return d.what ? d.what : "Unknown exception"; }
private:
    EhData d;
};
#define EXC(name, base) class name : public base { public: explicit name(const char *m) : base(m) {} };
EXC(logic_error, exception) EXC(runtime_error, exception) EXC(length_error, logic_error) EXC(out_of_range, logic_error) EXC(invalid_argument, logic_error) EXC(domain_error, logic_error) EXC(overflow_error, runtime_error) EXC(range_error, runtime_error) EXC(underflow_error, runtime_error)
class bad_alloc : public exception { public: bad_alloc() noexcept : exception("bad allocation", 1) {} };
class bad_cast : public exception { public: bad_cast() noexcept : exception("bad cast", 1) {} };
class bad_function_call : public exception { public: bad_function_call() noexcept {} const char *what() const override { return "bad function call"; } };
class bad_exception : public exception { public: bad_exception() noexcept : exception("bad exception", 1) {} };

// chuỗi của Visual C++: 16 byte đệm tại chỗ, độ dài, sức chứa
struct String {
    union { char in[16]; char *p; } b; usize size, cap;
    String(const char *s) { usize n = slen(s); size = n; cap = 15; char *d = b.in; if (n > 15) { cap = n | 15; d = b.p = (char *)malloc(cap + 1); if (!d) abort(); } memcpy(d, s, n + 1); }
    String(const String &o) : String(o.c()) {}
    ~String() { if (cap > 15) free(b.p); }
    const char *c() const { return cap > 15 ? b.p : b.in; }
};
class error_category; class error_condition { public: int v; const error_category *c; }; class error_code { public: int v; const error_category *c; };
class error_category { // bản đủ để thư viện ném system_error
public:
    virtual ~error_category() noexcept {}
    virtual const char *name() const noexcept = 0; virtual String message(int) const = 0;
    virtual error_condition default_error_condition(int v) const noexcept { return { v, this }; }
    virtual bool equivalent(int v, const error_condition &c) const noexcept { return c.c->addr == addr && c.v == v; }
    virtual bool equivalent(const error_code &c, int v) const noexcept { return c.c->addr == addr && c.v == v; }
    usize addr;
};
class _System_error : public runtime_error { public: error_code code_; _System_error(error_code e, const char *m) : runtime_error(m), code_(e) {} };
class system_error : public _System_error { public: system_error(error_code e, const char *m) : _System_error(e, m) {} };
class future_error : public logic_error { public: error_code code_; future_error(error_code e, const char *m) : logic_error(m), code_(e) {} };

#ifndef FROM_CONCRT
EXP void __cdecl _Xlength_error(const char *); EXP void __cdecl _Xout_of_range(const char *); EXP void __cdecl _Xinvalid_argument(const char *); EXP void __cdecl _Xoverflow_error(const char *); EXP void __cdecl _Xruntime_error(const char *); EXP void __cdecl _Xbad_alloc(); EXP void __cdecl _Xbad_function_call();
extern const error_category &cat_generic, &cat_iostream, &cat_system, &cat_future;

enum _Uninitialized { _Noinit };
template <class T> class EXP _Yarn {
public:
    _Yarn() noexcept : _Myptr(0), _Nul(0) {}
    _Yarn(const _Yarn &o) noexcept : _Myptr(0), _Nul(0) { *this = o; }
    _Yarn(const T *s) noexcept : _Myptr(0), _Nul(0) { *this = s; }
    _Yarn &operator=(const _Yarn &o) noexcept { return *this = o._Myptr; }
    _Yarn &operator=(const T *s) noexcept { if (_Myptr != s) { _Tidy(); if (s) { usize n = 0; while (s[n]) n++; n = (n + 1) * sizeof(T); if ((_Myptr = (T *)malloc(n))) memcpy(_Myptr, s, n); } } return *this; }
    ~_Yarn() noexcept { _Tidy(); }
    bool empty() const noexcept { return !_Myptr; } bool _Empty() const noexcept { return !_Myptr; }
    const T *c_str() const noexcept { return _Myptr ? _Myptr : &_Nul; } const T *_C_str() const noexcept { return c_str(); }
private:
    void _Tidy() noexcept { free(_Myptr); _Myptr = 0; }
    T *_Myptr; T _Nul;
};
class EXP _Lockit {
public:
    _Lockit(); explicit _Lockit(int) noexcept; ~_Lockit() noexcept;
    static void __cdecl _Lockit_ctor(int) noexcept; static void __cdecl _Lockit_dtor(int) noexcept;
private:
    static void __cdecl _Lockit_ctor(_Lockit *) noexcept; static void __cdecl _Lockit_ctor(_Lockit *, int) noexcept; static void __cdecl _Lockit_dtor(_Lockit *) noexcept;
    int _Locktype;
};
class EXP _Init_locks { public: _Init_locks(); ~_Init_locks() noexcept; private: static void __cdecl _Init_locks_ctor(_Init_locks *); static void __cdecl _Init_locks_dtor(_Init_locks *) noexcept; };
class EXP _Facet_base { public: virtual ~_Facet_base() noexcept {} virtual void _Incref() noexcept = 0; virtual _Facet_base *_Decref() noexcept = 0; };
class _Locinfo;
class EXP locale {
public:
    typedef int category; static const int none = 0, collate = 1, ctype = 2, monetary = 4, numeric = 8, time = 16, messages = 32, all = 63;
    class EXP id { public: id(usize v = 0) : _Id(v) {} operator usize(); private: usize _Id; static int _Id_cnt; id(const id &) = delete; id &operator=(const id &) = default; };
    class _Locimp;
    class EXP facet : public _Facet_base {
    public:
        static usize __cdecl _Getcat(const facet ** = 0, const locale * = 0) { return (usize)-1; }
        void _Incref() noexcept override { aadd(&_Myrefs, 1ul); }
        _Facet_base *_Decref() noexcept override { return aadd(&_Myrefs, ~0ul) == 1 ? this : 0; }
    protected:
        explicit facet(usize n = 0) : _Myrefs((ulong)n) {}
        ~facet() noexcept override {}
    private:
        ulong _Myrefs; facet(const facet &) = delete;
    };
    class EXP _Locimp : public facet {
    protected: ~_Locimp() noexcept override;
    private:
        static _Locimp *__cdecl _New_Locimp(bool = false); static _Locimp *__cdecl _New_Locimp(const _Locimp &);
        static void __cdecl _Locimp_dtor(_Locimp *); static void __cdecl _Locimp_Addfac(_Locimp *, facet *, usize); static void __cdecl _Locimp_ctor(_Locimp *, const _Locimp &);
        static _Locimp *__cdecl _Makeloc(const _Locinfo &, int, _Locimp *, const locale *); static void __cdecl _Makewloc(const _Locinfo &, int, _Locimp *, const locale *); static void __cdecl _Makeushloc(const _Locinfo &, int, _Locimp *, const locale *); static void __cdecl _Makexloc(const _Locinfo &, int, _Locimp *, const locale *);
        _Locimp(bool t = false) : facet(1), _Facetvec(0), _Facetcount(0), _Catmask(0), _Xparent(t), _Name("*") {}
        _Locimp(const _Locimp &o) : facet(1), _Facetvec(0), _Facetcount(0), _Catmask(0), _Xparent(o._Xparent), _Name(o._Name) { _Locimp_ctor(this, o); }
        void _Addfac(facet *, usize);
        facet **_Facetvec; usize _Facetcount; int _Catmask; bool _Xparent; _Yarn<char> _Name; static _Locimp *_Clocptr;
        friend locale;
    };
    locale() noexcept; locale(const locale &o) noexcept { _Ptr = o._Ptr; _Ptr->_Incref(); }
    locale(_Uninitialized) {}
    const locale &operator=(const locale &o) noexcept { if (_Ptr != o._Ptr) { _Facet_base *d = _Ptr->_Decref(); if (d) delete d; _Ptr = o._Ptr; _Ptr->_Incref(); } return *this; }
    ~locale() noexcept { if (_Ptr) { _Facet_base *d = _Ptr->_Decref(); if (d) delete d; } }
    const facet *_Getfacet(usize) const;
    static const locale &__cdecl classic(); static locale __cdecl global(const locale &); static locale __cdecl empty();
    bool operator==(const locale &o) const noexcept; const char *c_str() const { return _Ptr ? _Ptr->_Name.c_str() : ""; } const char *_C_str() const { return c_str(); }
    void _Addfac(facet *f, usize n) { _Ptr->_Addfac(f, n); } // chỉ dùng trong thư viện
private:
    locale(_Locimp *p) : _Ptr(p) {}
    static _Locimp *__cdecl _Init(bool = false); static _Locimp *__cdecl _Getgloballocale(); static void __cdecl _Setgloballocale(void *);
    [[maybe_unused]] void *_Pad0; _Locimp *_Ptr;
};
class EXP _Locinfo {
public:
    typedef ::_Ctypevec _Ctypevec; typedef ::_Collvec _Collvec; typedef ::_Cvtvec _Cvtvec;
    static void __cdecl _Locinfo_ctor(_Locinfo *, const char *); static void __cdecl _Locinfo_ctor(_Locinfo *, int, const char *); static void __cdecl _Locinfo_dtor(_Locinfo *); static _Locinfo &__cdecl _Locinfo_Addcats(_Locinfo *, int, const char *);
    _Locinfo(const char *s = "C") : _Lock(0) { _Locinfo_ctor(this, s); } _Locinfo(int c, const char *s) : _Lock(0) { _Locinfo_ctor(this, c, s); } ~_Locinfo() noexcept { _Locinfo_dtor(this); }
    _Locinfo &_Addcats(int c, const char *s) { return _Locinfo_Addcats(this, c, s); }
    const char *_Getname() const { return _Newlocname.c_str(); }
    _Ctypevec _Getctype() const; _Cvtvec _Getcvt() const; _Collvec _Getcoll() const; const lconv *_Getlconv() const { return localeconv(); }
    const char *_Getdays() const; const char *_Getmonths() const; const char *_Getfalse() const { return "false"; } const char *_Gettrue() const { return "true"; } int _Getdateorder() const { return 2; }
    const u16 *_W_Getdays() const; const u16 *_W_Getmonths() const;
private:
    _Lockit _Lock; _Yarn<char> _Days, _Months; _Yarn<wchar_t> _W_Days, _W_Months; _Yarn<char> _Oldlocname, _Newlocname;
};
template <class S> class EXP fpos {
public:
    fpos(streamoff o = 0) noexcept : _Myoff(o), _Fpos(0), _Mystate() {} fpos(S s, i64 p) noexcept : _Myoff(0), _Fpos(p), _Mystate(s) {}
    operator streamoff() const noexcept { return _Myoff + _Fpos; }
    S state() const noexcept { return _Mystate; } void state(S s) noexcept { _Mystate = s; }
private: streamoff _Myoff; i64 _Fpos; S _Mystate;
};
typedef fpos<_Mbstatet> streampos;
template <class E> struct char_traits; // chỉ để đúng tên
template <class E, class T> class basic_streambuf; template <class E, class T> class basic_istream; template <class E, class T> class basic_ostream;
template <class E> struct ei { typedef u16 t; static const u16 eof = 0xffff; static u16 up(E c) { return (u16)c; } };
template <> struct ei<char> { typedef int t; static const int eof = -1; static int up(char c) { return (u8)c; } };
#endif
}
