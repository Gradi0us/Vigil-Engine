// Bài kiểm ngoại lệ: C++ try/catch, vectored handler, lỗi bộ nhớ, std::thread. Mã thoát là số phép kiểm sai.
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <csetjmp>
#include <exception>
#include <stdexcept>
#include <string>
#include <vector>
#include <algorithm>
#include <functional>
#if defined(_GLIBCXX_HAS_GTHREADS)
#include <condition_variable>
#include <future>
#include <mutex>
#include <thread>
#endif

static int fails, passed;
static void check(bool ok, const char *what) { (ok ? passed : fails)++; printf("%s %s\n", ok ? "ok " : "SAI", what); fflush(stdout); }
#define NOINLINE __attribute__((noinline))

// Vết các hàm hủy đã chạy. Riêng từng luồng, và không có hàm hủy: mingw giải phóng thread_local trước khi gọi hàm hủy của nó
struct Trace {
    char s[4096]; int n;
    void operator+=(char c) { s[n++ & 4095] = c; }
    bool operator==(const char *t) const { return n == (int)strlen(t) && !memcmp(s, t, n); }
    char back() const { return n ? s[n - 1] : 0; }
    void clear() { n = 0; }
};
static thread_local Trace trace;
struct Guard { char n; explicit Guard(char c) : n(c) {} ~Guard() { trace += n; } };
struct Error : std::runtime_error { int code; Error(const char *m, int c) : std::runtime_error(m), code(c) {} };

static volatile int zero;
static NOINLINE int level(int n, double x) {
    Guard g(char('a' + n)); volatile double keep = x * n; char pad[40]; memset(pad, n, sizeof pad);
    if (n == 0) { if (!zero) throw Error("sâu", 42); return 0; }
    int r = level(n - 1, x + 1);
    return r + (int)keep + pad[3];
}
static NOINLINE int rethrower(int how) {
    Guard g('R');
    try { return level(3, 1.5); }
    catch (const std::exception &e) { trace += '!'; if (how) throw; throw std::string(e.what()); }
}

static void t_cpp() {
    int code = 0; double before = 3.25;
    try { level(5, 2.5); } catch (const Error &e) { code = e.code; }
    check(code == 42 && trace == "abcdef" && before == 3.25, "ném qua sáu khung, hủy đúng thứ tự"); trace.clear();
    try { rethrower(1); } catch (const Error &e) { code = e.code + 1; }
    check(code == 43 && trace == "abcd!R", "ném lại bằng throw;"); trace.clear();
    std::string got; try { rethrower(0); } catch (int) { got = "sai"; } catch (const std::string &s) { got = s; }
    check(got == "sâu" && trace == "abcd!R", "đổi sang kiểu khác giữa đường"); trace.clear();
    int n = 0; for (int i = 0; i < 2000; i++) try { if (i % 2) throw i; level(1, 0); } catch (int v) { n += v & 1; } catch (...) { n++; }
    check(n == 2000, "hai nghìn lần ném"); trace.clear();
    std::exception_ptr p; try { throw Error("giữ", 7); } catch (...) { p = std::current_exception(); }
    code = 0; try { std::rethrow_exception(p); } catch (const Error &e) { code = e.code; } check(code == 7, "exception_ptr"); p = nullptr;
    bool nested = false; try { try { throw std::runtime_error("trong"); } catch (...) { std::throw_with_nested(std::logic_error("ngoài")); } }
    catch (const std::exception &e) { try { std::rethrow_if_nested(e); } catch (const std::runtime_error &i) { nested = !strcmp(i.what(), "trong") && !strcmp(e.what(), "ngoài"); } }
    check(nested, "ngoại lệ lồng nhau");
    struct Quiet { ~Quiet() { try { throw 5; } catch (int) { trace += 'q'; } } };
    try { Quiet q; throw 1; } catch (int v) { trace += char('0' + v); } check(trace == "q1", "ném và bắt trong hàm hủy khi đang dọn"); trace.clear();
    bool range = false; try { std::vector<int> v(3); v.at(zero + 9) = 1; } catch (const std::out_of_range &) { range = true; } check(range, "vector::at ném out_of_range");
    bool len = false; try { std::string s; s.resize(s.max_size() + 1); } catch (const std::length_error &) { len = true; } check(len, "length_error");
    auto spec = [](int v) noexcept(false) { Guard g('L'); std::function<void()> f = [v] { throw v; }; f(); };
    code = 0; try { spec(88); } catch (int v) { code = v; } check(code == 88 && trace == "L", "qua lambda và std::function"); trace.clear();
}

// Hàm so sánh do qsort của engine (mã C) gọi: ngoại lệ phải bay qua phần C
static int calls; static bool found_a, found_b;
static int cmp_throw(const void *a, const void *b) { Guard g('c'); if (++calls == 5) throw Error("trong qsort", 5); return *(const int *)a - *(const int *)b; }
static int cmp_nested(const void *a, const void *b) {
    try { int v[8] = { 8, 7, 6, 5, 4, 3, 2, 1 }; calls = 0; qsort(v, 8, sizeof *v, cmp_throw); } catch (const Error &) { found_a = true; if (++zero > 2) { zero = 0; throw; } }
    return *(const int *)a - *(const int *)b;
}
static NOINLINE void sort_it(int *v, size_t n, int (*f)(const void *, const void *)) { Guard g('S'); qsort(v, n, sizeof *v, f); }
static void t_callback() {
    int v[64]; for (int i = 0; i < 64; i++) v[i] = (i * 37) % 64;
    int code = 0; calls = 0; try { sort_it(v, 64, cmp_throw); } catch (const Error &e) { code = e.code; }
    check(code == 5 && trace == "cccccS", "ném xuyên qua qsort"); trace.clear();
    try { sort_it(v, 64, cmp_nested); } catch (const Error &) { found_b = true; }
    check(found_a && found_b && trace.back() == 'S', "qsort lồng qsort, ném lại xuyên hai tầng"); trace.clear();
}

struct Base { virtual ~Base() {} }; struct Left : virtual Base { int l = 1; }; struct Right : virtual Base { int r = 2; }; struct Both : Left, Right { int b = 3; };
static void t_rtti() {
    Both o; Base *b = &o; Left *l = dynamic_cast<Left *>(b); Right *r = dynamic_cast<Right *>(l);
    check(l && r && r->r == 2 && dynamic_cast<Both *>(r) == &o, "dynamic_cast chéo và xuống");
    Left alone; Base *a = &alone; bool bad = false; try { (void)dynamic_cast<Right &>(*a); } catch (const std::bad_cast &) { bad = true; }
    check(!dynamic_cast<Right *>(a) && bad, "dynamic_cast sai kiểu");
    int code = 0; try { throw Both(); } catch (Right &x) { code = x.r; } check(code == 2, "bắt theo lớp cha ảo");
}

// ---- SEH thuần ----
static volatile DWORD last_code; static volatile ULONG_PTR info0, info1; static volatile int veh_calls; static void *volatile page; static volatile bool order_ok = true;
static LONG CALLBACK veh_continue(EXCEPTION_POINTERS *p) {
    last_code = p->ExceptionRecord->ExceptionCode; info0 = p->ExceptionRecord->ExceptionInformation[0]; info1 = p->ExceptionRecord->ExceptionInformation[1];
    if (last_code == 0x20474343 || last_code == 0x21474343 || last_code == 0x22474343) return EXCEPTION_CONTINUE_SEARCH;
    veh_calls++;
    if (last_code == EXCEPTION_ACCESS_VIOLATION && page) { DWORD old; VirtualProtect(page, 4096, PAGE_READWRITE, &old); return EXCEPTION_CONTINUE_EXECUTION; }
    if (last_code == EXCEPTION_GUARD_PAGE) return EXCEPTION_CONTINUE_EXECUTION;
    if (last_code == EXCEPTION_ACCESS_VIOLATION && info0 == 8) { p->ContextRecord->Rip = *(DWORD64 *)p->ContextRecord->Rsp; p->ContextRecord->Rsp += 8; p->ContextRecord->Rax = 77; return EXCEPTION_CONTINUE_EXECUTION; }
    if (last_code == EXCEPTION_BREAKPOINT) { p->ContextRecord->Rip++; return EXCEPTION_CONTINUE_EXECUTION; }
    if (last_code == EXCEPTION_INT_DIVIDE_BY_ZERO) { p->ContextRecord->Rcx = 3; return EXCEPTION_CONTINUE_EXECUTION; }
    return EXCEPTION_CONTINUE_EXECUTION;
}
static LONG CALLBACK veh_first(EXCEPTION_POINTERS *) { order_ok = false; return EXCEPTION_CONTINUE_SEARCH; }
static LONG CALLBACK veh_seen(EXCEPTION_POINTERS *) { order_ok = true; return EXCEPTION_CONTINUE_SEARCH; }
static NOINLINE unsigned divide(unsigned a, unsigned b) { unsigned q, r; __asm__ volatile("divl %%ecx" : "=a"(q), "=d"(r) : "a"(a), "d"(0), "c"(b) : "cc"); return q; }
static void t_vectored() {
    void *h = AddVectoredExceptionHandler(1, veh_continue); void *s = AddVectoredExceptionHandler(1, veh_seen); void *f = AddVectoredExceptionHandler(1, veh_first);
    ULONG_PTR a[2] = { 11, 22 }; volatile int alive = 1; RaiseException(0xE1234567, 0, 2, a); alive++;
    check(last_code == 0xE1234567 && info0 == 11 && info1 == 22 && alive == 2 && order_ok, "vectored handler bắt RaiseException rồi chạy tiếp"); RemoveVectoredExceptionHandler(s); RemoveVectoredExceptionHandler(f);
    page = VirtualAlloc(NULL, 4096, MEM_RESERVE | MEM_COMMIT, PAGE_READONLY);
    *(volatile int *)((char *)page + 16) = 99;
    check(last_code == EXCEPTION_ACCESS_VIOLATION && info0 == 1 && info1 == (ULONG_PTR)page + 16 && *(int *)((char *)page + 16) == 99, "ghi vào trang chỉ đọc: handler mở trang rồi chạy lại lệnh");
    DWORD old; VirtualProtect(page, 4096, PAGE_NOACCESS, &old); int v = *(volatile int *)((char *)page + 16); check(v == 99 && info0 == 0, "đọc trang bị khóa");
    VirtualProtect(page, 4096, PAGE_READWRITE | PAGE_GUARD, &old); v = *(volatile int *)((char *)page + 16); check(v == 99 && last_code == EXCEPTION_GUARD_PAGE, "trang canh báo một lần rồi mở"); VirtualFree(page, 0, MEM_RELEASE); page = NULL;
    unsigned q = divide(12, zero); check(last_code == EXCEPTION_INT_DIVIDE_BY_ZERO && q == 4, "chia cho 0, sửa số chia rồi chạy lại");
    int (*volatile nowhere)(int) = (int (*)(int))(ULONG_PTR)zero; check(nowhere(1) == 77 && last_code == EXCEPTION_ACCESS_VIOLATION && info1 == 0, "gọi con trỏ hàm rỗng, handler đưa về");
    veh_calls = 0; __asm__ volatile("int3"); check(veh_calls == 1 && last_code == EXCEPTION_BREAKPOINT, "int3");
    check(RemoveVectoredExceptionHandler(h) && !RemoveVectoredExceptionHandler(h), "gỡ vectored handler");
}

// Lùi ngăn xếp bằng tay, và RtlCaptureStackBackTrace
static NOINLINE int walk(void **out, int n) {
    CONTEXT c; RtlCaptureContext(&c); int got = 0;
    while (got < n && c.Rip) {
        out[got++] = (void *)c.Rip; DWORD64 base; PRUNTIME_FUNCTION f = RtlLookupFunctionEntry(c.Rip, &base, NULL); if (!f) break;
        void *data; DWORD64 frame; RtlVirtualUnwind(UNW_FLAG_NHANDLER, base, c.Rip, f, &c, &data, &frame, NULL);
    }
    return got;
}
static NOINLINE int walk_deep(int n, void **out, int cap, void **bt, int *nbt) { volatile char pad[100]; pad[n] = 1; int r = n ? walk_deep(n - 1, out, cap, bt, nbt) : (*nbt = RtlCaptureStackBackTrace(0, cap, bt, NULL), walk(out, cap)); return r + pad[n] - 1; }
static void t_unwind() {
    void *a[40], *b[40]; int nb = 0, n = walk_deep(6, a, 40, b, &nb); bool same = nb >= 8 && n >= 9;
    for (int i = 1; same && i < 7; i++) same = a[i + 2] == b[i + 1]; // a có thêm khung của walk
    check(n >= 9, "lùi qua các khung đệ quy"); check(same, "RtlCaptureStackBackTrace khớp với lùi tay");
    void *base = NULL; check(RtlPcToFileHeader((void *)&walk, &base) == GetModuleHandleA(NULL) && base == GetModuleHandleA(NULL), "RtlPcToFileHeader");
    jmp_buf j; volatile int k = 0; Guard *keep = new Guard('x'); int r = setjmp(j); if (r < 5) { k++; longjmp(j, r + 1); } delete keep; trace.clear(); check(k == 5, "setjmp, longjmp");
}

static LONG WINAPI filter_exit(EXCEPTION_POINTERS *p) { printf("ok  bộ lọc cuối cùng nhận 0x%lx\n%d đúng, %d sai\n", p->ExceptionRecord->ExceptionCode, passed + 1, fails); fflush(stdout); ExitProcess(fails); }

#if defined(_GLIBCXX_HAS_GTHREADS)
static void t_std() {
    std::mutex m; std::condition_variable cv; long sum = 0; bool ready = false; std::vector<std::thread> ts;
    for (int i = 0; i < 6; i++) ts.emplace_back([&, i] { { std::unique_lock<std::mutex> l(m); cv.wait(l, [&] { return ready; }); } for (int k = 0; k < 2000; k++) { std::lock_guard<std::mutex> l(m); sum += i; } });
    { std::lock_guard<std::mutex> l(m); ready = true; } cv.notify_all(); for (auto &t : ts) t.join();
    check(sum == 2000 * 15, "std::thread, mutex, condition_variable");
    std::vector<std::thread> tt; std::vector<int> got(8);
    for (int i = 0; i < 8; i++) tt.emplace_back([&got, i] { for (int k = 0; k < 200; k++) try { level(i % 4 + 1, k); } catch (const Error &e) { got[i] += e.code; } });
    for (auto &t : tt) t.join();
    check(std::all_of(got.begin(), got.end(), [](int v) { return v == 8400; }), "tám luồng cùng ném"); trace.clear();
    auto f = std::async(std::launch::async, []() -> int { throw Error("từ luồng khác", 31); }); int code = 0; try { f.get(); } catch (const Error &e) { code = e.code; } check(code == 31, "ngoại lệ đi qua std::future");
    static thread_local int tl = 4; tl = 9; int other = 0; std::thread([&] { other = tl; }).join(); check(other == 4 && tl == 9, "thread_local");
    std::once_flag once; int n = 0; for (int i = 0; i < 3; i++) std::call_once(once, [&] { n++; }); check(n == 1, "call_once");
}
#endif

int main(int argc, char **argv) {
    if (argc > 1 && !strcmp(argv[1], "crash")) { int *volatile p = (int *)16; *p = 1; return 0; }
    if (argc > 1 && !strcmp(argv[1], "jump")) { void (*volatile f)() = (void (*)())(ULONG_PTR)zero; f(); return 0; }
    if (argc > 1 && !strcmp(argv[1], "raise")) { RaiseException(0xE0000001, 0, 0, NULL); return 0; }
    printf("[cpp]\n"); t_cpp(); printf("[callback]\n"); t_callback(); printf("[rtti]\n"); t_rtti(); printf("[vectored]\n"); t_vectored(); printf("[unwind]\n"); t_unwind();
#if defined(_GLIBCXX_HAS_GTHREADS)
    printf("[std]\n"); t_std();
#endif
    SetUnhandledExceptionFilter(filter_exit); RaiseException(0xE7654321, 0, 0, NULL); // không về lại đây
    printf("SAI bộ lọc cuối cùng không được gọi\n");
    return fails + 1;
}
