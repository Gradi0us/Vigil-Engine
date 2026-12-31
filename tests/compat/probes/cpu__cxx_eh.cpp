// Ngoại lệ C++: chọn catch, thứ tự hủy, ném lại, lồng nhau, qua luồng, con trỏ và kế thừa, kiểu lúc chạy.
#include "../probe.h"
#include <exception>
#include <stdexcept>
#include <new>
#include <typeinfo>
#include <memory>
#include <string>
#include <vector>
#include <future>
#include <thread>
#include <functional>
#include <system_error>
#include <algorithm>
#include <cstdint>

static std::string lg;
struct Tr { char ch; explicit Tr(char k) : ch(k) { lg += k; } Tr(const Tr &o) : ch(o.ch) { lg += '='; } ~Tr() { lg += (char)(ch ^ 32); } };
struct Base { virtual ~Base() {} virtual int id() const { return 1; } }; struct Mid : Base { int id() const override { return 2; } }; struct Other { virtual ~Other() {} int o = 7; }; struct Multi : Mid, Other { int id() const override { return 3; } };
struct VA { virtual ~VA() {} int a = 1; }; struct VB : virtual VA { int b = 2; }; struct VC : virtual VA { int c = 3; }; struct VD : VB, VC { int d = 4; };
struct Pod { int a, b, c; }; enum En { E1 = 5 };
static volatile int yes = 1;

template <class F> static std::string which(F f) {
    try { f(); return "none"; } catch (int v) { return "int " + std::to_string(v); } catch (const char *s) { return std::string("cstr ") + s; } catch (const Mid &m) { return "Mid " + std::to_string(m.id()); } catch (const Base &b) { return "Base " + std::to_string(b.id()); } catch (Other *p) { return "Other* " + std::to_string(p->o); } catch (const std::logic_error &e) { return std::string("logic ") + e.what(); } catch (const std::exception &e) { return std::string("std ") + (e.what()[0] ? "msg" : "empty"); } catch (Pod p) { return "Pod " + std::to_string(p.a + p.b + p.c); } catch (En e) { return "En " + std::to_string((int)e); } catch (...) { return "..."; }
}
static void select() {
    P_STR("int", which([] { if (yes) throw 42; }).c_str()); P_STR("cstr", which([] { if (yes) throw "hi"; }).c_str()); P_STR("base", which([] { if (yes) throw Base(); }).c_str()); P_STR("mid", which([] { if (yes) throw Mid(); }).c_str()); P_STR("multi_by_mid", which([] { if (yes) throw Multi(); }).c_str());
    static Multi m; P_STR("ptr_adjusted", which([] { if (yes) throw &m; }).c_str()); P_STR("out_of_range", which([] { throw std::out_of_range("oor"); }).c_str()); P_STR("runtime", which([] { throw std::runtime_error("rt"); }).c_str()); P_STR("pod", which([] { if (yes) throw Pod{ 1, 2, 3 }; }).c_str()); P_STR("enum", which([] { if (yes) throw E1; }).c_str()); P_STR("double", which([] { if (yes) throw 1.5; }).c_str()); P_STR("long_not_int", which([] { if (yes) throw 5L; }).c_str()); P_STR("none", which([] {}).c_str());
    P_STR("vector_at", which([] { std::vector<int> v(3); v.at((size_t)yes + 9) = 1; }).c_str()); P_STR("bad_alloc", which([] { volatile size_t n = ~(size_t)0 / 4; std::vector<char> v; v.reserve(n / 2 + n); }).c_str()); P_STR("new_huge", which([] { volatile size_t n = ~(size_t)0 / 2 - 64; void *p = ::operator new(n); ::operator delete(p); }).c_str()); P_NUM("nothrow", ::operator new(~(size_t)0 / 2 - 64, std::nothrow) == nullptr); P_STR("stoi_bad", which([] { (void)std::stoi("zz"); }).c_str()); P_STR("stoi_range", which([] { (void)std::stoi("99999999999"); }).c_str()); P_STR("bad_function", which([] { std::function<void()> f; f(); }).c_str()); P_STR("bad_cast", which([] { Base b; Base *volatile p = &b; (void)dynamic_cast<Mid &>(*p); }).c_str());
    try { if (yes) throw VD(); } catch (VA &v) { P_NUM("virtual_base", v.a); } try { if (yes) throw VD(); } catch (VC &v) { printf("virtual_mid = %d %d\n", v.c, v.a); }
    try { try { if (yes) throw Tr('q'); } catch (Tr t) { lg += '|'; } } catch (...) {} P_STR("by_value_log", lg.c_str()); lg.clear(); try { if (yes) throw (int *)nullptr; } catch (const void *p) { P_NUM("ptr_to_cvoid", p == nullptr); } try { if (yes) throw nullptr; } catch (int *p) { P_NUM("nullptr_to_int_ptr", p == nullptr); } catch (...) { P_NUM("nullptr_to_int_ptr", -1); }
}
__declspec(noinline) static void thrower(int d) { Tr t((char)('A' + d)); if (d == 3) throw std::runtime_error("deep"); thrower(d + 1); lg += '!'; }
struct Part { Tr a{ 'M' }, b{ 'N' }; Part() { if (yes) throw 1; } ~Part() { lg += '!'; } };
struct InDtor { ~InDtor() { lg += std::to_string(std::uncaught_exceptions()); try { if (yes) throw 1; } catch (int) { lg += 'i'; } lg += std::to_string(std::uncaught_exceptions()); } };
static void unwinding() {
    lg.clear(); try { thrower(0); } catch (std::exception &e) { lg += e.what(); } P_STR("order", lg.c_str()); lg.clear(); try { Part p; } catch (int) { lg += 'c'; } P_STR("ctor_partial", lg.c_str()); lg.clear(); try { InDtor d; if (yes) throw 5; } catch (int v) { lg += (char)('0' + v); } P_STR("throw_in_dtor", lg.c_str()); P_NUM("uncaught_outside", std::uncaught_exceptions());
    lg.clear(); try { struct T3 { Tr t{ 'P' }; T3() { static int n; if (++n == 3) throw 1; } }; T3 *p = new T3[5]; delete[] p; } catch (int) { lg += 'c'; } P_STR("array_new", lg.c_str());
    lg.clear(); for (int i = 0; i < 3; i++) { Tr t((char)('X' + i)); try { if (i == 1) throw i; if (i == 2) continue; } catch (int) { lg += '#'; continue; } } P_STR("continue_in_catch", lg.c_str());
}
static void rethrow() {
    lg.clear(); try { try { throw Multi(); } catch (Base &) { lg += 'b'; throw; } } catch (Other &o) { lg += (char)('0' + o.o); } P_STR("rethrow_keeps_type", lg.c_str()); lg.clear(); try { try { throw std::runtime_error("one"); } catch (std::exception &) { try { throw 2; } catch (int) { lg += 'i'; } throw; } } catch (std::runtime_error &e) { lg += e.what(); } P_STR("rethrow_after_inner", lg.c_str());
    lg.clear(); try { try { throw 1; } catch (int) { Tr t('Z'); throw std::string("new"); } } catch (std::string &s) { lg += s; } P_STR("throw_from_catch", lg.c_str()); lg.clear(); std::exception_ptr ep; try { throw std::invalid_argument("kept"); } catch (...) { ep = std::current_exception(); } try { std::rethrow_exception(ep); } catch (std::invalid_argument &e) { lg += e.what(); } P_STR("exception_ptr", lg.c_str()); P_NUM("current_none", std::current_exception() == nullptr);
    try { try { throw std::runtime_error("inner"); } catch (...) { std::throw_with_nested(std::logic_error("outer")); } } catch (std::exception &e) { lg = e.what(); try { std::rethrow_if_nested(e); } catch (std::exception &n) { lg += '>'; lg += n.what(); } } P_STR("nested", lg.c_str());
    auto fn = []() -> int { try { throw 3; } catch (int v) { return v * 2; } }; P_NUM("return_from_catch", fn()); int n = 0; for (int i = 0; i < 5000; i++) try { if (i % 2) throw i; else throw std::string("x"); } catch (int) { n++; } catch (std::string &) { n += 2; } P_NUM("many", n); try { [] { try { throw 1; } catch (double) {} }(); } catch (int) { P_NUM("passes_wrong_catch", 1); }
    try { throw std::system_error(std::make_error_code(std::errc::no_such_file_or_directory), "ctx"); } catch (std::system_error &e) { P_STR("system_error", e.what()); P_NUM("system_error_code", e.code().value()); } P_STR("win32_category", std::system_category().name()); P_NUM("win32_maps", std::error_code(5, std::system_category()) == std::errc::permission_denied); P_STR("future_error", std::future_error(std::future_errc::broken_promise).what());
}
static void threads() {
    auto f = std::async(std::launch::async, []() -> int { if (yes) throw std::runtime_error("async"); return 1; }); try { f.get(); } catch (std::exception &e) { P_STR("async", e.what()); }
    std::promise<int> p; auto g = p.get_future(); std::thread t([&] { try { throw 9; } catch (...) { p.set_exception(std::current_exception()); } }); t.join(); try { g.get(); } catch (int v) { P_NUM("promise", v); } { std::future<int> h; { std::promise<int> q; h = q.get_future(); } try { h.get(); } catch (std::future_error &e) { P_NUM("broken_promise", e.code() == std::future_errc::broken_promise); } }
    std::vector<std::thread> v; volatile LONG ok = 0; for (int i = 0; i < 4; i++) v.emplace_back([&ok] { for (int k = 0; k < 500; k++) try { throw k; } catch (int e) { if (e == k) InterlockedIncrement(&ok); } }); for (auto &x : v) x.join(); P_NUM("parallel", ok);
}
static int seh_code; static int code_filter(unsigned c, EXCEPTION_POINTERS *p) { seh_code = (int)c; printf("cxx_params = %lu\n", (unsigned long)p->ExceptionRecord->NumberParameters); printf("cxx_magic = 0x%x\n", (unsigned)p->ExceptionRecord->ExceptionInformation[0]); printf("cxx_noncontinuable = %lu\n", p->ExceptionRecord->ExceptionFlags & 1); return EXCEPTION_EXECUTE_HANDLER; }
static void cxx_throw() { Tr t('S'); throw 5; }
static void seh_call(void (*volatile f)()) { __try { f(); } __except (code_filter(GetExceptionCode(), GetExceptionInformation())) { P_HR("cxx_code", seh_code); } }
static void raise_seh() { RaiseException(0xE0000042, 0, 0, NULL); }
static void eat_all() { void (*volatile f)() = raise_seh; try { f(); lg += '!'; } catch (...) { lg += 'A'; } }
static void seh_around(void (*volatile f)()) { __try { f(); } __except (1) { lg += 'S'; } }
static void qs_cb() { int a[8] = { 3, 1, 2, 5, 4, 7, 6, 0 }; Tr t('K'); qsort(a, 8, sizeof(int), [](const void *, const void *) -> int { if (yes) throw 77; return 0; }); }
static BOOL CALLBACK loc_cb(LPWSTR, DWORD, LPARAM) { Tr t('L'); if (yes) throw 78; return FALSE; }
static void mixing() {
    lg.clear(); seh_call(cxx_throw); P_STR("seh_catches_cxx", lg.c_str()); lg.clear(); seh_around(eat_all); P_STR("ehsc_catch_all_ignores_seh", lg.c_str()); lg.clear(); try { qs_cb(); } catch (int v) { lg += std::to_string(v); } P_STR("through_qsort", lg.c_str()); lg.clear(); try { EnumSystemLocalesEx(loc_cb, LOCALE_ALL, 0, NULL); } catch (int v) { lg += std::to_string(v); } P_STR("through_enum", lg.c_str());
    { auto old = std::set_terminate([] {}); P_NUM("set_terminate", std::get_terminate() != nullptr && old != std::get_terminate()); std::set_terminate(old); } 
}
template <class T, int N> struct Tmpl { T v[N]; }; namespace ns { struct Inner {}; enum class Color { r }; union U { int a; }; }
static void rtti() {
    Multi m; Base *b = &m; Other *o = dynamic_cast<Other *>(b); P_NUM("cross_cast", o && o->o == 7); P_NUM("down_cast", dynamic_cast<Multi *>(o) == &m); P_NUM("cast_void", dynamic_cast<void *>(o) == (void *)&m); Base plain; Base *volatile pb = &plain; P_NUM("fail_cast", dynamic_cast<Mid *>(pb) == nullptr); VD vd; VA *va = &vd; P_NUM("virtual_down", dynamic_cast<VC *>(va) == static_cast<VC *>(&vd)); Base *volatile np = nullptr; P_NUM("null_cast", dynamic_cast<Mid *>(np) == nullptr);
    P_STR("typeid_dynamic", typeid(*b).name()); P_STR("typeid_int", typeid(int).name()); P_STR("typeid_ptr", typeid(const char *).name()); P_STR("typeid_tmpl", typeid(Tmpl<unsigned short, 3>).name()); P_STR("typeid_ns", typeid(ns::Inner).name()); P_STR("typeid_enum", typeid(ns::Color).name()); P_STR("typeid_union", typeid(ns::U).name()); P_STR("typeid_fn", typeid(int(*)(double)).name()); P_STR("raw_name", typeid(Base).raw_name()); P_NUM("typeid_eq", typeid(*b) == typeid(Multi)); P_NUM("typeid_ne", typeid(*b) != typeid(Mid)); P_NUM("hash_eq", typeid(*b).hash_code() == typeid(Multi).hash_code()); try { (void)typeid(*np).name(); P_NUM("typeid_null", 0); } catch (std::bad_typeid &e) { P_STR("typeid_null", e.what()); }
}

PROBE_MAIN({ "select", select }, { "unwinding", unwinding }, { "rethrow", rethrow }, { "threads", threads }, { "mixing", mixing }, { "rtti", rtti })
