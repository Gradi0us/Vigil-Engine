// Bài kiểm ngoại lệ theo ABI của Microsoft: __try/__except/__finally, C++ với __CxxFrameHandler3, và bản nén __CxxFrameHandler4.
// Không dùng tệp tiêu đề nào của Microsoft nên clang dịch được ở mọi máy. Mã thoát là số phép kiểm sai.
//   clang --target=x86_64-pc-windows-msvc -O1 -fexceptions -fcxx-exceptions -fms-extensions -c msvc.cpp -o msvc.obj
//   x86_64-w64-mingw32-dlltool -d msvc_crt.def -l msvc_crt.lib      (và msvc_vc.def, msvc_k32.def)
//   lld-link /entry:start /subsystem:console /nodefaultlib /out:msvc.exe msvc.obj msvc_crt.lib msvc_vc.lib msvc_k32.lib
typedef unsigned char u8; typedef unsigned short u16; typedef unsigned u32; typedef int i32; typedef unsigned long long u64;
extern "C" {
__declspec(dllimport) int printf(const char *, ...);
__declspec(dllimport) void *memcpy(void *, const void *, u64);
__declspec(dllimport) void qsort(void *, u64, u64, int (*)(const void *, const void *));
__declspec(dllimport) __declspec(noreturn) void exit(int);
__declspec(dllimport) void _initterm(void (**)(void), void (**)(void));
__declspec(dllimport) int VirtualProtect(void *, u64, u32, u32 *);
__declspec(dllimport) void *GetModuleHandleA(const char *);
__declspec(dllimport) void RaiseException(u32, u32, u32, const u64 *);
__declspec(dllimport) void *CreateThread(void *, u64, u32 (*)(void *), void *, u32, u32 *);
__declspec(dllimport) u32 WaitForSingleObject(void *, u32);
int __CxxFrameHandler4(...);
unsigned long _exception_code(void); void *_exception_info(void);
int _fltused = 1;
void *memset(void *p, int v, u64 n) { volatile u8 *b = (volatile u8 *)p; while (n--) *b++ = (u8)v; return p; }
void __chkstk(void);
__attribute__((naked)) void __chkstk(void) { // chạm từng trang từ rsp xuống, rax là cỡ khung
    __asm__("pushq %rcx\n pushq %rax\n cmpq $0x1000, %rax\n leaq 24(%rsp), %rcx\n jb 2f\n 1: subq $0x1000, %rcx\n orq $0, (%rcx)\n subq $0x1000, %rax\n cmpq $0x1000, %rax\n ja 1b\n 2: subq %rax, %rcx\n orq $0, (%rcx)\n popq %rax\n popq %rcx\n ret");
}
}
inline void *operator new(u64, void *p) { return p; }
void operator delete(void *) noexcept {}
void operator delete(void *, u64) noexcept {}
const void *type_info_table[2] __asm__("??_7type_info@@6B@") = { 0, 0 };
#define NOINLINE __declspec(noinline)

static int fails, passed;
static void check(bool ok, const char *what) { (ok ? passed : fails)++; printf("%s %s\n", ok ? "ok " : "SAI", what); }
static char trace[256]; static int tn;
static void mark(char c) { if (tn < 255) trace[tn++] = c; trace[tn] = 0; }
static bool traced(const char *t) { int i = 0; while (t[i] && t[i] == trace[i]) i++; bool ok = !t[i] && !trace[i]; if (!ok) printf("    vết: %s, cần: %s\n", trace, t); tn = 0; trace[0] = 0; return ok; }
static volatile int zero;

// ---- C++ ----
struct Guard { char n; Guard(char c) : n(c) {} ~Guard() { mark(n); } };
struct Base { int b; Base(int v) : b(v) {} virtual ~Base() {} };
struct Side { long long s; Side() : s(77) {} virtual int side() { return 5; } };
struct Error : Side, Base { static int alive; int code; Error(int c) : Base(c * 2), code(c) { alive++; } Error(const Error &o) : Side(o), Base(o.b), code(o.code) { alive++; } ~Error() { alive--; } };
int Error::alive; static u64 error_place[8];
struct Virt : virtual Base { int v; Virt() : Base(31), v(9) {} };
NOINLINE static int deep(int n, int how) {
    Guard g((char)('a' + n));
    if (!n) { if (how == 1) throw 42; if (how == 2) throw Error(7); if (how == 3) throw Virt(); if (how == 4) throw "chu"; if (how == 5) throw new (error_place) Error(8); }
    return n ? deep(n - 1, how) + 1 : how;
}
NOINLINE static int catch_kinds(int how) {
    Guard g('K');
    try { return deep(2, how); }
    catch (int v) { return 1000 + v; }
    catch (const Base &b) { return 2000 + b.b; }
    catch (const char *s) { return 3000 + s[0]; }
    catch (Base *p) { return 4000 + p->b; }
}
NOINLINE static int by_value() { try { deep(1, 2); } catch (Error e) { mark('v'); return e.code * 10 + Error::alive; } return -1; }
NOINLINE static int rethrow(int how) {
    try {
        try { deep(1, 2); }
        catch (Error &e) { Guard g('R'); e.code = 70; if (how) throw; throw e.code; }
    }
    catch (int v) { mark('i'); return v; }
    catch (Error &e) { mark('e'); return e.code + 1; }
    return -1;
}
NOINLINE static int inner_try() { // khối try nằm trong khối catch
    int r = 0;
    try { deep(0, 1); }
    catch (...) { try { deep(0, 2); } catch (Side &s) { r = (int)s.s; } mark('.'); try { throw; } catch (int v) { r += v; } }
    return r;
}
NOINLINE static int loop_try(int n) { int r = 0; for (int i = 0; i < n; i++) try { Guard g('.'); if (i % 3 == 1) throw i; if (i % 3 == 2) throw Error(i); r += 100; } catch (int v) { r += v; } catch (...) { r += 1000; } return r; }
static int cmp_calls;
static int cmp_throw(const void *a, const void *b) { Guard g('c'); if (++cmp_calls == 3) throw 5; return *(const int *)a - *(const int *)b; }
NOINLINE static int through_c() { int v[6] = { 6, 5, 4, 3, 2, 1 }; cmp_calls = 0; try { Guard g('S'); qsort(v, 6, 4, cmp_throw); } catch (int x) { return x; } return -1; }
NOINLINE static int catch_many_args(int a, int b, int c, int d, int e, int f, double x) { // tham số trên ngăn xếp và biến sống qua khối catch
    volatile double keep = x * 2; int sum = a + b;
    try { sum += deep(1, zero + 1); } catch (int v) { sum += v + c + d + e + f + (int)keep; }
    return sum;
}
static void t_cxx(const char *tag) {
    printf("[%s]\n", tag);
    check(catch_kinds(1) == 1042 && traced("abcK"), "bắt int, hủy qua ba khung");
    check(catch_kinds(2) == 2014 && traced("abcK") && !Error::alive, "bắt theo lớp cha thứ hai, vật ném được hủy");
    check(catch_kinds(3) == 2031 && traced("abcK"), "bắt theo lớp cha ảo");
    check(catch_kinds(4) == 3000 + 'c' && traced("abcK"), "bắt con trỏ chữ");
    check(catch_kinds(5) == 4016 && traced("abcK"), "bắt con trỏ, dời sang lớp cha"); Error::alive = 0;
    check(by_value() == 72 && traced("abv") && !Error::alive, "bắt theo trị: có bản sao, rồi hủy cả hai");
    check(rethrow(1) == 71 && traced("abRe") && !Error::alive, "throw; giữ nguyên vật đang bay");
    check(rethrow(0) == 70 && traced("abRi") && !Error::alive, "ném kiểu khác từ khối catch");
    check(inner_try() == 77 + 42 && traced("aa."), "try trong catch, rồi ném lại cái ngoài"); check(!Error::alive, "không rò vật nào");
    check(loop_try(9) == 300 + 1 + 4 + 7 + 3000 && traced("........."), "vòng lặp ném và bắt");
    check(through_c() == 5 && traced("cccS"), "bay qua qsort viết bằng C");
    check(catch_many_args(1, 2, 3, 4, 5, 6, 10.5) == 3 + 42 + 18 + 21 && traced("ab"), "biến cục bộ còn đúng trong khối catch");
}

// ---- SEH ----
static int filter(u32 code, u32 want, int r) { mark('f'); return code == want ? r : 0; }
NOINLINE static void poke(int *p) { *p = 1; }
NOINLINE static int seh_simple() { __try { poke((int *)(u64)zero); return 1; } __except (filter(_exception_code(), 0xC0000005, 1)) { return 2; } }
NOINLINE static void finally_both(int raise) { __try { mark('t'); if (raise) RaiseException(0xE0000001, 0, 0, 0); } __finally { mark(_abnormal_termination() ? 'A' : 'n'); } }
NOINLINE static int seh_nested() { __try { __try { finally_both(1); } __except (filter(_exception_code(), 0xE0000002, 1)) { return 1; } } __except (filter(_exception_code(), 0xE0000001, 1)) { mark('x'); return 2; } return 3; }
static int slot, *target;
struct Pointers { struct Record { u32 code, flags; void *next, *addr; u32 n; u64 info[15]; } *rec; u8 *ctx; };
NOINLINE static int fix(Pointers *p) { mark('F'); if (p->rec->n != 2 || p->rec->info[0] != 1 || p->rec->info[1] != 16) return 0; *(u64 *)(p->ctx + 0x80) = *(u64 *)(p->ctx + 0x80) == 16 ? (u64)&slot : *(u64 *)(p->ctx + 0x80); *(u64 *)(p->ctx + 0x78) = *(u64 *)(p->ctx + 0x78) == 16 ? (u64)&slot : *(u64 *)(p->ctx + 0x78); return -1; }
NOINLINE static void put77(int *p) { __asm__ volatile("movl $77, (%0)" : : "c"(p) : "memory"); } // clang chỉ canh các lời gọi trong __try, nên lệnh gây lỗi phải nằm trong hàm con
NOINLINE static int seh_resume() { target = (int *)16; __try { put77(target); return slot; } __except (fix((Pointers *)_exception_info())) { return -1; } }
NOINLINE static void cxx_under_seh() { Guard g('g'); throw 9; }
NOINLINE static int seh_sees_cxx() { __try { cxx_under_seh(); } __except (_exception_code() == 0xE06D7363 ? 1 : 0) { return 5; } return 0; }
NOINLINE static void finally_in_cxx() { __try { deep(0, 1); } __finally { mark('y'); } }
NOINLINE static int cxx_over_seh() { try { finally_in_cxx(); } catch (int v) { return v; } return 0; }
#pragma clang diagnostic ignored "-Winfinite-recursion"
NOINLINE static int recurse(int n) { volatile char pad[900]; pad[n % 900] = (char)n; return zero ? 0 : recurse(n + 1) + pad[(n + 1) % 900]; }
NOINLINE static int overflow() { __try { return recurse(1); } __except (filter(_exception_code(), 0xC00000FD, 1)) { return 7; } }
static u32 overflow_thread(void *p) { for (int i = 0; i < 3; i++) if (overflow() != 7) return 0; *(int *)p = 7; return 0; }
NOINLINE static int quotient(int a) { return a / zero; }
NOINLINE static int divide(int a) { __try { return quotient(a); } __except (_exception_code() == 0xC0000094 ? 1 : 0) { return 8; } }
NOINLINE static void bad_op(int which) {
    if (which == 0) __asm__ volatile("ud2"); else if (which == 1) __asm__ volatile("hlt"); else if (which == 2) __asm__ volatile("cli"); else if (which == 3) __asm__ volatile("int3"); else __asm__ volatile("movq %%cr0, %%rax" : : : "rax");
}
NOINLINE static int bad_ops(int which) { __try { bad_op(which); } __except (1) { return (int)_exception_code(); } return 0; }
static void t_seh() {
    printf("[seh]\n");
    check(seh_simple() == 2 && traced("f"), "__except bắt lỗi truy cập");
    finally_both(0); check(traced("tn"), "__finally khi ra bình thường");
    check(seh_nested() == 2 && traced("tffAx"), "lọc từ trong ra ngoài, rồi mới chạy __finally");
    check(seh_resume() == 77 && traced("F"), "bộ lọc sửa thanh ghi rồi chạy tiếp");
    check(seh_sees_cxx() == 5 && traced("g"), "__except thấy ngoại lệ C++, hàm hủy vẫn chạy");
    check(cxx_over_seh() == 42 && traced("ay"), "ngoại lệ C++ bay qua __finally");
    check(divide(5) == 8, "chia cho 0");
    check((u32)bad_ops(0) == 0xC000001D, "UD2: STATUS_ILLEGAL_INSTRUCTION"); check((u32)bad_ops(1) == 0xC0000096 && (u32)bad_ops(2) == 0xC0000096 && (u32)bad_ops(4) == 0xC0000096, "HLT, CLI, MOV CR0: STATUS_PRIVILEGED_INSTRUCTION"); check((u32)bad_ops(3) == 0x80000003, "INT3");
    int a = overflow(), b = overflow(); check(a == 7 && b == 7 && traced("ff"), "tràn ngăn xếp bắt được hai lần");
    int ok = 0; void *h = CreateThread(0, 0, overflow_thread, &ok, 0, 0); WaitForSingleObject(h, 20000); check(ok == 7 && traced("fff"), "tràn ngăn xếp ở luồng phụ, ba lần");
}

// ---- đổi bảng của các hàm trên sang bản 4 ngay trong bộ nhớ, rồi chạy lại ----
// clang chỉ sinh bản 3. Bản 4 (Visual Studio 2019 trở đi) là cùng nội dung nén lại, nên dựng được từ bản 3.
struct Info3 { u32 magic; i32 max_state; u32 unwind, n_try, tries, n_ip, ips; i32 help; u32 types; i32 flags; };
struct RtFn { u32 begin, end, unwind; };
#pragma data_seg(".fh4")
__declspec(allocate(".fh4")) static u8 pool[16384] = { 1 };
#pragma data_seg()
static u8 *base, *at = pool;
static u32 rva(const void *p) { return (u32)((u8 *)p - base); }
static void pack(u32 v) { // 1 tới 5 byte, số bit 1 ở đuôi là số byte thêm
    if (v < 1u << 7) *at++ = (u8)(v << 1);
    else if (v < 1u << 14) { u16 w = (u16)(v << 2 | 1); memcpy(at, &w, 2); at += 2; }
    else if (v < 1u << 21) { u32 w = v << 3 | 3; memcpy(at, &w, 3); at += 3; }
    else if (v < 1u << 28) { u32 w = v << 4 | 7; memcpy(at, &w, 4); at += 4; }
    else { *at++ = 15; memcpy(at, &v, 4); at += 4; }
}
static void put32(u32 v) { memcpy(at, &v, 4); at += 4; }
// Bản 3 dùng chung một bảng cho cả hàm lẫn các khối catch của nó; bản 4 cho mỗi khối catch một bảng riêng, trạng thái đánh số lại từ 0
static u32 pack_unwind(const Info3 *f, int lo, int hi) {
    const i32 *row = (const i32 *)(base + f->unwind); u8 *start, *pos[64]; u32 r = rva(at);
    pack((u32)(hi - lo + 1)); start = at;
    for (int i = lo; i <= hi; i++) { pos[i] = at; u32 back = row[2 * i] < lo ? (u32)(at - start) + 1 : (u32)(at - pos[row[2 * i]]); pack(back << 2 | (row[2 * i + 1] ? 3 : 0)); if (row[2 * i + 1]) put32((u32)row[2 * i + 1]); }
    return r;
}
static u32 pack_tries(const Info3 *f, int lo, int hi) { // 0 nếu không có khối try nào trong khoảng
    const i32 *t = (const i32 *)(base + f->tries); u32 lists[16], n = 0;
    for (u32 i = 0; i < f->n_try; i++) {
        if (t[5 * i] < lo || t[5 * i + 2] > hi) continue;
        const i32 *h = (const i32 *)(base + t[5 * i + 4]); lists[i] = rva(at); n++; pack((u32)t[5 * i + 3]);
        for (int k = 0; k < t[5 * i + 3]; k++, h += 5) { *at++ = (u8)((h[0] ? 1 : 0) | (h[1] ? 2 : 0) | (h[2] ? 4 : 0)); if (h[0]) pack((u32)h[0]); if (h[1]) put32((u32)h[1]); if (h[2]) pack((u32)h[2]); put32((u32)h[3]); }
    }
    u32 r = rva(at); if (!n) return 0;
    pack(n);
    for (u32 i = 0; i < f->n_try; i++) { if (t[5 * i] < lo || t[5 * i + 2] > hi) continue; for (int k = 0; k < 3; k++) pack((u32)(t[5 * i + k] - lo)); put32(lists[i]); }
    return r;
}
static int convert_all() {
    base = (u8 *)GetModuleHandleA(0); const u8 *nt = base + *(u32 *)(base + 0x3c); u32 dir = *(u32 *)(nt + 24 + 112 + 24), size = *(u32 *)(nt + 24 + 116 + 24); int n = 0;
    const RtFn *f = (const RtFn *)(base + dir);
    for (u32 i = 0; i < size / 12; i++) {
        u8 *ui = base + f[i].unwind; if (!(ui[0] >> 3 & 3)) continue;
        u32 *h = (u32 *)(ui + 4 + ((ui[2] + 1) & ~1) * 2); const Info3 *g = (const Info3 *)(base + h[1]); if (g->magic >> 8 != 0x199305) continue; // bảng của __C_specific_handler bắt đầu bằng số khối
        i32 frame = -1, lo = 0, hi = g->max_state - 1; const i32 *t = (const i32 *)(base + g->tries); // là khối catch?
        for (u32 a = 0; a < g->n_try; a++) { const i32 *c = (const i32 *)(base + t[5 * a + 4]); for (int b = 0; b < t[5 * a + 3]; b++) if ((u32)c[5 * b + 3] == f[i].begin) frame = c[5 * b + 4], lo = t[5 * a + 1] + 1, hi = t[5 * a + 2]; }
        u32 uw = hi >= lo ? pack_unwind(g, lo, hi) : 0, tr = pack_tries(g, lo, hi);
        const u32 *ip = (const u32 *)(base + g->ips); u32 map = rva(at), count = 0, last = f[i].begin;
        for (u32 a = 0; a < g->n_ip; a++) count += ip[2 * a] >= f[i].begin && ip[2 * a] < f[i].end;
        pack(count); for (u32 a = 0; a < g->n_ip; a++) if (ip[2 * a] >= f[i].begin && ip[2 * a] < f[i].end) { pack(ip[2 * a] - last); last = ip[2 * a]; int st = (int)ip[2 * a + 1]; pack(st < lo ? 0 : (u32)(st - lo + 1)); }
        u32 info = rva(at); *at++ = (u8)((frame >= 0 ? 1 : 0) | (uw ? 8 : 0) | (tr ? 16 : 0) | (g->flags & 1 ? 32 : 0));
        if (uw) put32(uw);
        if (tr) put32(tr);
        put32(map); if (frame >= 0) pack((u32)frame);
        u32 old; VirtualProtect(h, 8, 4, &old); h[0] = rva((void *)__CxxFrameHandler4); h[1] = info; VirtualProtect(h, 8, old, &old); n++;
    }
    return n;
}

extern "C" void start() {
    _initterm(0, 0); // mã khởi động nào của Microsoft cũng gọi hàm này đầu tiên
    t_seh(); t_cxx("c++ bản 3");
    int n = convert_all(); check(n >= 12 && at < pool + sizeof pool, "đổi bảng sang bản 4"); printf("    %d hàm, %d byte\n", n, (int)(at - pool));
    t_cxx("c++ bản 4"); check(seh_sees_cxx() == 5 && traced("g") && cxx_over_seh() == 42 && traced("ay"), "bản 4 lẫn với __finally");
    printf("%d đúng, %d sai\n", passed, fails);
    exit(fails);
}
