// Hàm chia 64 bit cho clang khi không liên kết CRT.
using U = unsigned long long;
static U divide(U a, U b, bool sign, bool rem) {
    bool neg = sign && (a >> 63), inv = sign && (b >> 63);
    if (neg) a = -a;
    if (inv) b = -b;
    U r = 0, q = 0;
    for (int i = 64; i; --i) {
        r = (r << 1) | (a >> 63);
        a <<= 1;
        q <<= 1;
        if (r >= b) { r -= b; ++q; }
    }
    if (rem) return neg ? -r : r;
    return neg != inv ? -q : q;
}
#define DIV(name,s,r) extern "C" U __stdcall name(U,U) __asm__("__" #name); \
    extern "C" U __stdcall name(U a,U b) { return divide(a,b,s,r); }
DIV(alldiv,true,false)
DIV(allrem,true,true)
DIV(aulldiv,false,false)
DIV(aullrem,false,true)
