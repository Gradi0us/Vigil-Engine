// Dựng bằng clang với ABI Visual C++ để có FuncInfo x86.
extern "C" {
__declspec(dllimport) void __stdcall ExitProcess(unsigned);
const void *types[2] __asm__("??_7type_info@@6B@") = {};
}
static volatile int destroyed, caught, alive;
struct Counted {
    Counted() { ++alive; }
    Counted(const Counted &) { ++alive; }
    ~Counted() { --alive; }
};
__declspec(noinline) static void replace_exception() {
    try { throw Counted(); }
    catch (const Counted &) { throw 17; }
}
struct Guard { ~Guard() { ++destroyed; } };
struct Left { int pad; };
struct Base { int value; };
struct Child : Left, Base {};
__declspec(noinline) static void raise_child() {
    Guard g;
    throw Child{{19},{42}};
}
__declspec(noinline) static void again() {
    try { raise_child(); }
    catch (const Base &b) { if (b.value == 42 && destroyed == 1) ++caught; throw; }
}
extern "C" void start() {
    try {
        try { again(); }
        catch (const Child &d) { if (d.pad == 19) ++caught; throw 7; }
    } catch (...) { ++caught; }
    try { replace_exception(); }
    catch (int n) { if (n == 17 && !alive) ++caught; }
    ExitProcess(caught == 4 && destroyed == 1 ? 0 : 1);
}
