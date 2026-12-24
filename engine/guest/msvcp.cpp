// Bài kiểm msvcp140, concrt140, vcomp140: gọi thẳng các tên mà trình dịch Visual C++ sinh ra, và đọc bố cục đối tượng bằng số lệch cố định của ABI.
// Dựng như msvc.cpp, không cần tiêu đề của Microsoft. Mã thoát là số phép kiểm sai.
typedef unsigned char u8; typedef unsigned short u16; typedef unsigned u32; typedef int i32; typedef long long i64; typedef unsigned long long u64;
#define IMP __declspec(dllimport)
struct _Mbstatet { unsigned long a; unsigned short b, c; };
extern "C" {
IMP int printf(const char *, ...); IMP int _configure_narrow_argv(int); IMP void *memcpy(void *, const void *, u64); IMP int strcmp(const char *, const char *); IMP __declspec(noreturn) void exit(int); IMP void *malloc(u64); IMP void free(void *); IMP int fflush(void *);
IMP u64 _beginthreadex(void *, u32, u32 (*)(void *), void *, u32, u32 *); IMP u32 WaitForSingleObject(void *, u32); IMP int CloseHandle(void *); IMP void Sleep(u32); IMP void *GetModuleHandleA(const char *); IMP void *GetProcAddress(void *, const char *); IMP u32 GetCurrentThreadId(void);
int _fltused = 1; void *memset(void *p, int v, u64 n) { volatile u8 *b = (volatile u8 *)p; while (n--) *b++ = (u8)v; return p; } void _purecall(void) { exit(99); }
IMP int _Mtx_init_in_situ(void *, int); IMP int _Mtx_lock(void *); IMP int _Mtx_unlock(void *); IMP int _Mtx_trylock(void *); IMP void _Mtx_destroy_in_situ(void *); IMP void _Cnd_init_in_situ(void *); IMP int _Cnd_wait(void *, void *); IMP int _Cnd_signal(void *); IMP int _Cnd_broadcast(void *);
struct xt { i64 sec; long nsec; }; IMP int _Cnd_timedwait(void *, void *, const xt *); IMP i64 _Xtime_get_ticks(void); IMP i64 _Query_perf_counter(void); IMP i64 _Query_perf_frequency(void); struct Thr { void *h; u32 id; }; IMP int _Thrd_join(Thr, int *); IMP u32 _Thrd_id(void); IMP u32 _Thrd_hardware_concurrency(void); IMP int _Thrd_start(Thr *, u32 (*)(void *), void *); IMP void _Thrd_yield(void);
}
const void *type_info_table[2] __asm__("??_7type_info@@6B@") = { 0, 0 };
void operator delete(void *p) noexcept { free(p); } void operator delete(void *p, u64) noexcept { free(p); } void *operator new(u64 n) { return malloc(n); }
IMP void __ExceptionPtrCreate(void *); IMP void __ExceptionPtrDestroy(void *); IMP void __ExceptionPtrCopy(void *, const void *); IMP void __ExceptionPtrCurrentException(void *); IMP void __ExceptionPtrRethrow(const void *); IMP bool __ExceptionPtrToBool(const void *); IMP bool __ExceptionPtrCompare(const void *, const void *);
namespace std {
struct Data { const char *what; bool own; }; class exception { public: Data d; virtual ~exception() {} virtual const char *what() const { return d.what; } }; class logic_error : public exception {}; class length_error : public logic_error {}; class out_of_range : public logic_error {}; class runtime_error : public exception {};
template <class E> struct char_traits; template <class S> class fpos { i64 a, b; S c; };
class IMP locale { public: class facet; class _Locimp; locale(); locale(const locale &); ~locale(); static const locale &__cdecl classic(); void *pad; void *imp; };
class IMP ios_base { public: virtual ~ios_base(); int flags(int); int setf(int, int); i64 precision(i64); i64 width(i64); void clear(int, bool); bool good() const; void exceptions(int); int rdstate() const; void *&pword(int); static int __cdecl xalloc(); u64 stdstr; int state, except, fmt; i64 prec, wide; void *arr, *calls, *loc; };
template <class E, class T> class basic_ostream; template <class E, class T> class basic_istream;
template <class E, class T> class IMP basic_streambuf { public: virtual ~basic_streambuf(); int sputc(E); i64 sputn(const E *, i64); int sgetc(); int sbumpc(); i64 in_avail(); locale getloc() const; virtual void _Lock(); virtual void _Unlock();
protected: basic_streambuf(); virtual int overflow(int); virtual int pbackfail(int); virtual i64 showmanyc(); virtual int underflow(); virtual int uflow(); virtual i64 xsgetn(E *, i64); virtual i64 xsputn(const E *, i64); virtual fpos<_Mbstatet> seekoff(i64, int, int); virtual fpos<_Mbstatet> seekpos(fpos<_Mbstatet>, int); virtual basic_streambuf *setbuf(E *, i64); virtual int sync(); virtual void imbue(const locale &);
    void setp(E *, E *); void setg(E *, E *, E *); E *pptr() const; E *pbase() const; E *f[2], **ff[2], *n[2], **nn[2]; int c[2], *cc[2]; locale *l; };
template <class E, class T> class IMP basic_ios : public ios_base { public: virtual ~basic_ios(); E widen(char) const; E fill(E); basic_streambuf<E, T> *rdbuf() const; void clear(int, bool); void setstate(int, bool); protected: basic_ios(); void *buf, *tie; E fillch; };
#pragma vtordisp(push, 2)
template <class E, class T> class IMP basic_ostream : virtual public basic_ios<E, T> { public: explicit basic_ostream(basic_streambuf<E, T> *, bool); virtual ~basic_ostream(); basic_ostream &operator<<(int); basic_ostream &operator<<(double); basic_ostream &operator<<(bool); basic_ostream &operator<<(u64); basic_ostream &operator<<(const void *); basic_ostream &operator<<(basic_ostream &(__cdecl *)(basic_ostream &)); basic_ostream &flush(); basic_ostream &put(E); basic_ostream &write(const E *, i64); void _Osfx(); };
template <class E, class T> class IMP basic_istream : virtual public basic_ios<E, T> { public: explicit basic_istream(basic_streambuf<E, T> *, bool); virtual ~basic_istream(); basic_istream &operator>>(int &); basic_istream &operator>>(double &); basic_istream &operator>>(bool &); basic_istream &operator>>(short &); int get(); basic_istream &getline(E *, i64); basic_istream &read(E *, i64); i64 gcount() const; int peek(); basic_istream &unget(); i64 count; };
#pragma vtordisp(pop)
typedef basic_streambuf<char, char_traits<char>> sbuf; typedef basic_ostream<char, char_traits<char>> ostream; typedef basic_istream<char, char_traits<char>> istream; typedef basic_ios<char, char_traits<char>> ios;
extern IMP ostream cout; extern IMP ostream cerr; extern IMP istream cin; IMP int __cdecl uncaught_exceptions(); IMP void __cdecl _Xlength_error(const char *); IMP void __cdecl _Xout_of_range(const char *); IMP void __cdecl _Xbad_alloc(); IMP u32 __cdecl _Random_device(); IMP const char *__cdecl _Syserror_map(int); IMP int __cdecl _Winerror_map(int);
}
using namespace std;
#define NOINLINE __declspec(noinline)
static int fails, passed; static void check(bool ok, const char *what) { (ok ? passed : fails)++; if (!ok) printf("SAI %s\n", what); }
struct Mem : sbuf { char b[64]; int over; Mem() : over(0) { setp(b, b + 8); } int overflow(int c) override { long n = (long)(pptr() - b); if (c == -1 || n >= 50) return -1; over++; setp(b + n, b + n + 8); char *p = pptr(); *nn[1] = p + 1; --*cc[1]; *p = (char)c; return c; } const char *text() { *pptr() = 0; return b; } void reset() { setp(b, b + 8); } };
struct Src : sbuf { Src(const char *s) { long n = 0; while (s[n]) n++; setg((char *)s, (char *)s, (char *)s + n); } };
static ostream &__cdecl nl(ostream &o) { return o.put('\n').flush(); }
static void t_stream() {
    Mem m; ostream o(&m, false); check(sizeof(sbuf) == 0x68 && sizeof(ostream) == 0x70 && sizeof(istream) == 0x78 && sizeof(ios_base) == 0x48, "cỡ lớp");
    check((char *)static_cast<ios *>(&o) - (char *)&o == 0x10 && *(int *)(*(char **)&o + 4) == 0x10, "bảng lớp cha ảo"); check(o.fmt == 0x201 && o.prec == 6 && o.state == 0 && o.rdbuf() == &m && *(char *)((char *)static_cast<ios *>(&o) + 0x58) == ' ', "ios::init");
    o << 42; o.put(' '); o << -1.5; o.put(' '); o << true; o.put(' '); o.fmt = 0x201 | 0x4000; o << true; check(!strcmp(m.text(), "42 -1.5 1 true"), m.text()); check(m.over >= 1, "overflow của lớp con được gọi"); m.reset();
    o.flags(0x808 | 4); o << 255; o.flags(0x201); o.width(6); o.fill('*'); o << 7; o.flags(0x2000 | 0x201); o.precision(3); o << 3.14159; check(!strcmp(m.text(), "0XFF*****73.142"), m.text()); m.reset();
    o.flags(0x201 | 0x100 | 0x20); o.width(7); o << 12; o.flags(0x201 | 0x1000); o.precision(2); o << 12345.678; check(!strcmp(m.text(), "+****121.23e+04"), m.text()); m.reset(); o.flags(0x201); o << (u64)18446744073709551615ull; o << (const void *)0x1234; check(!strcmp(m.text(), "184467440737095516150000000000001234"), m.text());
    cout << 2026; cout.put(' '); cout << 1.25; cout << nl; check(cout.good(), "cout");
    void *loc = cout.loc; check(loc && *(void **)((char *)loc + 8) == *(void **)((char *)&locale::classic() + 8), "locale: con trỏ ở lệch 8"); int k = ios_base::xalloc(); o.pword(k) = &m; check(o.pword(k) == &m, "pword");
    Src s("  17 -2.5e2 1 99999 dong mot\nhai"); istream i(&s, false); int a = 0; double d = 0; bool b = false; short h = 0; i >> a >> d >> b >> h; check(a == 17 && d == -250 && b && h == 32767 && i.rdstate() == 2, "đọc số, quá cỡ thì đặt failbit");
    static_cast<ios &>(i).clear(0, false); char line[16]; check(i.get() == ' ', "get"); i.getline(line, 16); check(!strcmp(line, "dong mot") && i.gcount() == 9, "getline"); check(i.peek() == 'h', "peek"); i.read(line, 5); check(i.gcount() == 3 && i.rdstate() == 3, "read tới cuối");
}
struct Boom { int v; Boom(int x) : v(x) { made++; } Boom(const Boom &o) : v(o.v + 1) { made++; } ~Boom() { v = -1; dead++; } static int made, dead; }; int Boom::made, Boom::dead;
NOINLINE static int which(int k) { try { if (k == 0) _Xlength_error("dai qua"); if (k == 1) _Xout_of_range("ngoai"); if (k == 2) _Xbad_alloc(); } catch (const length_error &e) { return strcmp(e.what(), "dai qua") ? -1 : 1; } catch (const logic_error &e) { return strcmp(e.what(), "ngoai") ? -2 : 2; } catch (const exception &) { return 3; } return 0; }
NOINLINE static int fail_throw() { Mem m; ostream o(&m, false); try { o.exceptions(4); o.setstate(4, false); } catch (const runtime_error &e) { return e.what()[0] == 'i' ? 1 : 2; } return 0; }
NOINLINE static void grab(void *p) { try { throw Boom(5); } catch (...) { __ExceptionPtrCurrentException(p); } }
static void t_throw() {
    check(which(0) == 1, "_Xlength_error bắt theo đúng kiểu"); check(which(1) == 2, "_Xout_of_range bắt theo lớp cha"); check(which(2) == 3, "_Xbad_alloc"); check(fail_throw() == 1, "exceptions() ném failure");
    u64 p[2], q[2]; __ExceptionPtrCreate(p); check(!__ExceptionPtrToBool(p), "exception_ptr rỗng"); grab(p); check(__ExceptionPtrToBool(p), "current_exception"); __ExceptionPtrCopy(q, p); check(__ExceptionPtrCompare(p, q), "hai con trỏ cùng vật"); __ExceptionPtrDestroy(p); int v = 0;
    for (int k = 0; k < 2; k++) try { __ExceptionPtrRethrow(q); } catch (const Boom &b) { v += b.v; } check(v == 14, "rethrow hai lần, mỗi lần một bản sao"); int d = Boom::dead; __ExceptionPtrDestroy(q); check(Boom::dead == d + 1 && Boom::dead == Boom::made, "không rò vật ném");
    __ExceptionPtrCreate(p); try { try { _Xlength_error("lai"); } catch (...) { __ExceptionPtrCurrentException(p); } __ExceptionPtrRethrow(p); } catch (const length_error &e) { v = strcmp(e.what(), "lai") ? 0 : 77; } check(v == 77, "rethrow lỗi của thư viện"); __ExceptionPtrDestroy(p); check(std::uncaught_exceptions() == 0, "uncaught_exceptions");
}
static u64 mtx[10], cnd[9]; static int count, stage;
static u32 adder(void *) { for (int i = 0; i < 20000; i++) { _Mtx_lock(mtx); count++; _Mtx_unlock(mtx); } return 7; }
static u32 waiter(void *) { _Mtx_lock(mtx); while (stage == 0) _Cnd_wait(cnd, mtx); stage++; _Mtx_unlock(mtx); return 0; }
static void t_thread() {
    _Mtx_init_in_situ(mtx, 2); _Cnd_init_in_situ(cnd); Thr t[4]; int code = 0, sum = 0; for (auto &x : t) check(_Thrd_start(&x, adder, 0) == 0, "_Thrd_start"); for (auto &x : t) { _Thrd_join(x, &code); sum += code; } check(count == 80000 && sum == 28, "bốn luồng cùng cộng qua khóa");
    for (auto &x : t) _Thrd_start(&x, waiter, 0); Sleep(5); _Mtx_lock(mtx); check(_Mtx_trylock(mtx) == 3, "khóa thường không vào lại được"); stage = 1; _Mtx_unlock(mtx); _Cnd_broadcast(cnd); for (auto &x : t) _Thrd_join(x, 0); check(stage == 5, "biến điều kiện đánh thức đủ");
    i64 n = _Xtime_get_ticks() + 300000; xt until = { n / 10000000, (long)(n % 10000000) * 100 }; _Mtx_lock(mtx); int r = 0; while (r == 0) r = _Cnd_timedwait(cnd, mtx, &until); _Mtx_unlock(mtx); check(r == 2 && _Xtime_get_ticks() >= n - 20000, "chờ có hạn"); u64 zero[10] = { 0 }; *(int *)zero = 2; *(int *)((char *)zero + 72) = -1; check(_Mtx_lock(zero) == 0 && _Mtx_unlock(zero) == 0, "khóa khởi tạo bằng hằng, không gọi init");
    check(_Thrd_id() == GetCurrentThreadId() && _Thrd_hardware_concurrency() > 0 && _Query_perf_frequency() > 0, "thông tin luồng"); check(_Random_device() != _Random_device() || _Random_device() != _Random_device(), "random_device"); check(_Winerror_map(2) == 2 && _Winerror_map(5) == 13 && !strcmp(_Syserror_map(13), "permission denied"), "bảng lỗi");
}
// ---- vcomp140: mã mà /openmp sinh ra, viết bằng tay ----
extern "C" { IMP void _vcomp_fork(int, int, void *, ...); IMP void _vcomp_for_static_simple_init(u32, u32, int, int, int *, int *); IMP void _vcomp_for_static_init(int, int, int, int, u32 *, int *, int *, int *, int *); IMP void _vcomp_for_static_end(void); IMP void _vcomp_for_dynamic_init(u32, u32, u32, int, u32); IMP int _vcomp_for_dynamic_next(int *, int *); IMP void _vcomp_for_dynamic_init_i8(u32, u64, u64, i64, u64); IMP int _vcomp_for_dynamic_next_i8(i64 *, i64 *);
IMP void _vcomp_barrier(void); IMP void _vcomp_reduction_i4(u32, int *, int); IMP void _vcomp_reduction_r8(u32, double *, double); IMP void _vcomp_atomic_add_i4(int *, int); IMP void _vcomp_atomic_div_r4(float *, float); IMP int _vcomp_single_begin(int); IMP void _vcomp_single_end(void); IMP int _vcomp_master_begin(void); IMP void _vcomp_enter_critsect(void **); IMP void _vcomp_leave_critsect(void *); IMP void _vcomp_sections_init(int); IMP int _vcomp_sections_next(void); IMP void _vcomp_set_num_threads(int); IMP void _vcomp_ordered_begin(void); IMP void _vcomp_ordered_end(void); IMP int omp_get_thread_num(void); IMP int omp_get_num_threads(void); IMP int omp_in_parallel(void); IMP double omp_get_wtime(void); }
static void *crit; static int order[64], order_n;
static void par_sum(int *sum, double *real, int *n) { int b, e, s = 0; double r = 0; _vcomp_for_static_simple_init(0, 999, 1, 1, &b, &e); for (int i = b; i <= e; i++) { s += i; r += i * 0.5; } _vcomp_for_static_end(); _vcomp_reduction_i4(0x100, sum, s); _vcomp_reduction_r8(0x100, real, r); _vcomp_atomic_add_i4(n, 1); }
static void par_mix(int *dyn, int *guided, int *stat, int *single, int *sect, int *crt, int *big) {
    int b, e; _vcomp_for_dynamic_init(0x42, 1, 100, 1, 7); while (_vcomp_for_dynamic_next(&b, &e)) for (int i = b; i <= e; i++) _vcomp_atomic_add_i4(dyn, i); _vcomp_for_dynamic_init(0x03, 100, 1, 1, 2); while (_vcomp_for_dynamic_next(&b, &e)) for (int i = b; i >= e; i--) _vcomp_atomic_add_i4(guided, i);
    u32 loops; int next, last, mine = 0; _vcomp_for_static_init(0, 102, 1, 10, &loops, &b, &e, &next, &last); for (; loops; loops--) { int end = b == last ? 102 : e; for (int i = b; i <= end; i++) mine += i; b += next; e += next; } _vcomp_atomic_add_i4(stat, mine);
    for (int k = 0; k < 100; k++) { if (_vcomp_single_begin(1)) { _vcomp_atomic_add_i4(single, 1); } _vcomp_single_end(); } _vcomp_barrier(); _vcomp_sections_init(5); for (int k; (k = _vcomp_sections_next()) >= 0;) _vcomp_atomic_add_i4(sect, k + 1); _vcomp_barrier();
    for (int k = 0; k < 500; k++) { _vcomp_enter_critsect(&crit); *crt += 1; _vcomp_leave_critsect(crit); } i64 lb, le; _vcomp_for_dynamic_init_i8(0x42, 5000000000ull, 5000000009ull, 3, 1); while (_vcomp_for_dynamic_next_i8(&lb, &le)) for (i64 i = lb; i <= le; i += 3) _vcomp_atomic_add_i4(big, (int)(i - 5000000000ll));
    _vcomp_barrier(); _vcomp_for_dynamic_init(0x42, 0, 39, 1, 3); while (_vcomp_for_dynamic_next(&b, &e)) for (int i = b; i <= e; i++) { _vcomp_ordered_begin(); order[order_n++] = i; _vcomp_ordered_end(); }
}
static void par_alone(int *n) { *n = omp_get_num_threads() * 10 + omp_in_parallel(); }
static void t_omp() {
    int sum = 0, n = 0; double real = 0; _vcomp_set_num_threads(4); _vcomp_fork(1, 3, (void *)par_sum, &sum, &real, &n); check(sum == 499500 && real == 249750 && n == 4, "omp parallel for cộng dồn"); int m[7] = { 0 }; bool ok = true;
    for (int r = 0; r < 30 && ok; r++) { memset(m, 0, sizeof m); order_n = 0; _vcomp_set_num_threads(4); _vcomp_fork(1, 7, (void *)par_mix, m, m + 1, m + 2, m + 3, m + 4, m + 5, m + 6); ok = m[0] == 5050 && m[1] == 5050 && m[2] == 102 * 103 / 2 && m[3] == 100 && m[4] == 15 && m[5] == 2000 && m[6] == 18 && order_n == 40; for (int i = 0; i < 40 && ok; i++) ok = order[i] == i; }
    check(ok, "omp động, guided, khúc, single, sections, critical, i8, ordered"); if (!ok) printf("    %d %d %d %d %d %d %d thứ tự %d\n", m[0], m[1], m[2], m[3], m[4], m[5], m[6], order_n); _vcomp_fork(0, 1, (void *)par_alone, &n); check(n == 10, "omp if(0) chạy một mình"); float f = 9; _vcomp_atomic_div_r4(&f, 2); check(f == 4.5f && omp_get_thread_num() == 0, "omp atomic số thực");
}
// ---- concrt140 và các DLL vệ tinh ----
namespace Concurrency { class IMP critical_section { public: critical_section(); ~critical_section(); void lock(); bool try_lock(); void unlock(); u64 room[8]; }; class IMP event { public: event(); ~event(); void set(); void reset(); u64 wait(u32); u64 room[4]; };
namespace details { class _CancellationTokenState; enum _TaskCollectionStatus { a_ }; class _UnrealizedChore { public: virtual ~_UnrealizedChore() {} void(__cdecl *fn)(void *); void *coll; void *wrap; bool own, det; int *sum, v; }; class IMP _StructuredTaskCollection { public: _StructuredTaskCollection(_CancellationTokenState *); ~_StructuredTaskCollection(); void _Schedule(_UnrealizedChore *); _TaskCollectionStatus __stdcall _RunAndWait(_UnrealizedChore *); void _Cancel(); u64 room[8]; }; struct IMP _CurrentScheduler { static u32 __cdecl _GetNumberOfVirtualProcessors(); }; } }
extern "C" { IMP double __std_smf_hypot3(double, double, double) noexcept; IMP int __std_atomic_wait_direct(const void *, void *, u64, u32) noexcept; IMP void __std_atomic_notify_all_direct(const void *) noexcept; }
typedef Concurrency::details::_UnrealizedChore Chore; static void __cdecl chore_add(void *p) { Chore *k = (Chore *)p; _vcomp_atomic_add_i4(k->sum, k->v); if (k->v < 0) _Xout_of_range("viec"); }
static void __cdecl chore_nest(void *p) { Chore *k = (Chore *)p; Concurrency::details::_StructuredTaskCollection g(0); Chore in[4]; for (auto &x : in) { x.fn = chore_add; x.own = false; x.sum = k->sum; x.v = k->v; g._Schedule(&x); } g._RunAndWait(0); }
static Concurrency::event *ev; static int flag; static u32 setter(void *) { Sleep(5); flag = 5; __std_atomic_notify_all_direct(&flag); ev->set(); return 0; }
static void t_conc() {
    int sum = 0; { Concurrency::details::_StructuredTaskCollection g(0); Chore c[40]; for (int i = 0; i < 40; i++) { c[i].fn = chore_nest; c[i].own = false; c[i].sum = &sum; c[i].v = i + 1; g._Schedule(&c[i]); } g._RunAndWait(0); } check(sum == 820 * 4, "nhóm việc lồng nhau, 40 nhóm trong một nhóm");
    int got = 0; { Concurrency::details::_StructuredTaskCollection g(0); Chore c; c.fn = chore_add; c.own = false; c.sum = &sum; c.v = -1; g._Schedule(&c); try { g._RunAndWait(0); } catch (const out_of_range &e) { got = !strcmp(e.what(), "viec"); } } check(got == 1, "ngoại lệ trong việc được ném lại ở nơi chờ");
    Concurrency::critical_section cs; cs.lock(); got = 0; try { cs.lock(); } catch (const exception &) { got = 1; } cs.unlock(); check(got && cs.try_lock(), "critical_section khóa hai lần thì ném improper_lock"); cs.unlock();
    Concurrency::event e; ev = &e; check(e.wait(2) == ~0ull, "event hết giờ"); Thr t; _Thrd_start(&t, setter, 0); int zero = 0; while (*(volatile int *)&flag == 0) __std_atomic_wait_direct(&flag, &zero, 4, ~0u); check(e.wait(~0u) == 0 && flag == 5, "event và atomic::wait"); _Thrd_join(t, 0);
    check(Concurrency::details::_CurrentScheduler::_GetNumberOfVirtualProcessors() > 0 && __std_smf_hypot3(2, 3, 6) == 7, "số bộ xử lý ảo, hypot ba số");
}
extern "C" void start(void) {
    _configure_narrow_argv(1); t_stream(); t_throw(); t_thread();
    t_omp(); t_conc();
    printf("%s: %d đúng, %d sai\n", fails ? "SAI" : "DAT", passed, fails); fflush(0); exit(fails);
}
