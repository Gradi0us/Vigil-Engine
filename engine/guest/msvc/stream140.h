// Luồng vào ra: basic_streambuf, ios_base, basic_ios, basic_ostream, basic_istream, basic_iostream và các facet đi kèm
#pragma once
#include "cpp140.h"
namespace std {
struct ctype_base : locale::facet { enum { alnum = 0x107, alpha = 0x103, cntrl = 0x20, digit = 4, graph = 0x117, lower = 2, print = 0x157, punct = 0x10, space = 0x48, upper = 1, xdigit = 0x80, blank = 0x48 }; ctype_base(usize r = 0) : facet(r) {} ~ctype_base() noexcept override {} };
}
extern "C" { EXP _Ctypevec __cdecl _Getctype(); EXP _Cvtvec __cdecl _Getcvt(); EXP _Collvec __cdecl _Getcoll(); EXP int __cdecl _Tolower(int, const _Ctypevec *); EXP int __cdecl _Toupper(int, const _Ctypevec *); EXP short __cdecl _Getwctype(wchar_t, const _Ctypevec *); EXP wchar_t __cdecl _Towlower(wchar_t, const _Ctypevec *); EXP wchar_t __cdecl _Towupper(wchar_t, const _Ctypevec *);
EXP int __cdecl _Mbrtowc(wchar_t *, const char *, usize, _Mbstatet *, const _Cvtvec *); EXP int __cdecl _Wcrtomb(char *, wchar_t, _Mbstatet *, const _Cvtvec *); }
namespace std {
#pragma clang diagnostic ignored "-Wundefined-inline"
template <class F> const F &facet_of(const locale &l) { // như use_facet: tìm trong locale, chưa có thì tạo bản mặc định và giữ mãi
    static const locale::facet *save; usize id = F::id;
    const locale::facet *f = l._Getfacet(id);
    if (!f) { _Lockit lock(0); if (!save) { F::_Getcat(&save, &l); if (!save) throw bad_cast(); } f = save; }
    return static_cast<const F &>(*f);
}
template <class E> class EXP ctype : public ctype_base {
public:
    typedef short mask; static locale::id id;
    explicit ctype(usize r = 0) : ctype_base(r) { _Init(_Locinfo()); } explicit ctype(const _Locinfo &l, usize r = 0) : ctype_base(r) { _Init(l); }
    static usize __cdecl _Getcat(const facet **p = 0, const locale * = 0) { if (p && !*p) *p = new ctype(0); return 2; }
    bool is(mask m, E c) const { return do_is(m, c); } const E *is(const E *a, const E *b, mask *o) const { return do_is(a, b, o); }
    const E *scan_is(mask m, const E *a, const E *b) const { return do_scan_is(m, a, b); } const E *scan_not(mask m, const E *a, const E *b) const { return do_scan_not(m, a, b); }
    E tolower(E c) const { return do_tolower(c); } const E *tolower(E *a, const E *b) const { return do_tolower(a, b); } E toupper(E c) const { return do_toupper(c); } const E *toupper(E *a, const E *b) const { return do_toupper(a, b); }
    E widen(char c) const { return do_widen(c); } const char *widen(const char *a, const char *b, E *o) const { return do_widen(a, b, o); }
    char narrow(E c, char d = 0) const { return do_narrow(c, d); } const E *narrow(const E *a, const E *b, char d, char *o) const { return do_narrow(a, b, d, o); }
protected:
    ~ctype() noexcept override {}
    void _Init(const _Locinfo &l) { _Ctype = l._Getctype(); _Cvt = l._Getcvt(); }
    virtual bool do_is(mask m, E c) const { return (_Getwctype((wchar_t)c, &_Ctype) & m) != 0; }
    virtual const E *do_is(const E *a, const E *b, mask *o) const { for (; a != b; a++) *o++ = _Getwctype((wchar_t)*a, &_Ctype); return a; }
    virtual const E *do_scan_is(mask m, const E *a, const E *b) const { while (a != b && !do_is(m, *a)) a++; return a; }
    virtual const E *do_scan_not(mask m, const E *a, const E *b) const { while (a != b && do_is(m, *a)) a++; return a; }
    virtual E do_tolower(E c) const { return (E)_Towlower((wchar_t)c, &_Ctype); } virtual const E *do_tolower(E *a, const E *b) const { for (; a != b; a++) *a = do_tolower(*a); return a; }
    virtual E do_toupper(E c) const { return (E)_Towupper((wchar_t)c, &_Ctype); } virtual const E *do_toupper(E *a, const E *b) const { for (; a != b; a++) *a = do_toupper(*a); return a; }
    E _Dowiden(char c) const { _Mbstatet s = {}; wchar_t w; return _Mbrtowc(&w, &c, 1, &s, &_Cvt) < 0 ? (E)0xffff : (E)w; }
    virtual E do_widen(char c) const { return _Dowiden(c); } virtual const char *do_widen(const char *a, const char *b, E *o) const { for (; a != b; a++) *o++ = _Dowiden(*a); return a; }
    char _Donarrow(E c, char d) const { char t[8]; _Mbstatet s = {}; return _Wcrtomb(t, (wchar_t)c, &s, &_Cvt) == 1 ? t[0] : d; }
    virtual char do_narrow(E c, char d) const { return _Donarrow(c, d); } virtual const E *do_narrow(const E *a, const E *b, char d, char *o) const { for (; a != b; a++) *o++ = _Donarrow(*a, d); return a; }
private: _Ctypevec _Ctype; _Cvtvec _Cvt;
};
template <> class EXP ctype<char> : public ctype_base {
public:
    typedef short mask; static locale::id id; static const usize table_size = 256;
    explicit ctype(const mask *t = 0, bool own = false, usize r = 0) : ctype_base(r) { _Init(_Locinfo()); if (t) { _Ctype._Table = t; _Ctype._Delfl = own ? -1 : 0; } }
    explicit ctype(const _Locinfo &l, usize r = 0) : ctype_base(r) { _Init(l); }
    static usize __cdecl _Getcat(const facet **p = 0, const locale * = 0) { if (p && !*p) *p = new ctype(0, false, 0); return 2; }
    bool is(mask m, char c) const { return (_Ctype._Table[(u8)c] & m) != 0; } const char *is(const char *a, const char *b, mask *o) const { for (; a != b; a++) *o++ = _Ctype._Table[(u8)*a]; return a; }
    const char *scan_is(mask m, const char *a, const char *b) const { while (a != b && !is(m, *a)) a++; return a; } const char *scan_not(mask m, const char *a, const char *b) const { while (a != b && is(m, *a)) a++; return a; }
    char tolower(char c) const { return do_tolower(c); } const char *tolower(char *a, const char *b) const { return do_tolower(a, b); } char toupper(char c) const { return do_toupper(c); } const char *toupper(char *a, const char *b) const { return do_toupper(a, b); }
    char widen(char c) const { return do_widen(c); } const char *widen(const char *a, const char *b, char *o) const { return do_widen(a, b, o); }
    char narrow(char c, char d = 0) const { return do_narrow(c, d); } const char *narrow(const char *a, const char *b, char d, char *o) const { return do_narrow(a, b, d, o); }
    const mask *table() const noexcept { return _Ctype._Table; } static const mask *__cdecl classic_table() noexcept { return (const mask *)__pctype_func(); }
protected:
    ~ctype() noexcept override { _Tidy(); }
    void _Init(const _Locinfo &l) { _Ctype = l._Getctype(); } void _Tidy() { if (_Ctype._Delfl < 0) delete[] (short *)_Ctype._Table; }
    virtual char do_tolower(char c) const { return (char)_Tolower((u8)c, &_Ctype); } virtual const char *do_tolower(char *a, const char *b) const { for (; a != b; a++) *a = (char)_Tolower((u8)*a, &_Ctype); return a; }
    virtual char do_toupper(char c) const { return (char)_Toupper((u8)c, &_Ctype); } virtual const char *do_toupper(char *a, const char *b) const { for (; a != b; a++) *a = (char)_Toupper((u8)*a, &_Ctype); return a; }
    virtual char do_widen(char c) const { return c; } virtual const char *do_widen(const char *a, const char *b, char *o) const { memmove(o, a, (usize)(b - a)); return b; }
    virtual char do_narrow(char c, char) const { return c; } virtual const char *do_narrow(const char *a, const char *b, char, char *o) const { memmove(o, a, (usize)(b - a)); return b; }
private: _Ctypevec _Ctype;
};
class EXP codecvt_base : public locale::facet {
public:
    enum { ok, partial, error, noconv }; typedef int result;
    codecvt_base(usize r = 0) : facet(r) {} bool always_noconv() const noexcept { return do_always_noconv(); } int max_length() const noexcept { return do_max_length(); } int encoding() const noexcept { return do_encoding(); } ~codecvt_base() noexcept override {}
protected: virtual bool do_always_noconv() const noexcept { return false; } virtual int do_max_length() const noexcept { return 1; } virtual int do_encoding() const noexcept { return 1; }
};
template <class E> struct wide_code { static int get(u32 *c, const char *s, usize n, const _Cvtvec *v) { // UTF-8 trừ khi locale là "C" của kiểu wchar_t
    u8 a = (u8)*s; if (v && v->_Page != 65001) { *c = a; return 1; }
    if (a < 0x80) { *c = a; return 1; } int k = a >= 0xf5 ? 0 : a >= 0xf0 ? 4 : a >= 0xe0 ? 3 : a >= 0xc2 ? 2 : 0; if (!k) return -1; u32 r = a & (0xff >> (k + 1));
    for (int i = 1; i < k; i++) { if ((usize)i >= n) return -2; u8 b = (u8)s[i]; if (b >> 6 != 2) return -1; r = r << 6 | (b & 63); }
    if ((k == 3 && (r < 0x800 || r >> 11 == 27)) || (k == 4 && (r < 0x10000 || r > 0x10ffff))) return -1; *c = r; return k; }
    static int put(char *o, u32 c, const _Cvtvec *v) { if (v && v->_Page != 65001) { if (c > 255) return -1; o[0] = (char)c; return 1; } if (c < 0x80) { o[0] = (char)c; return 1; } if (c < 0x800) { o[0] = (char)(0xc0 | c >> 6); o[1] = (char)(0x80 | (c & 63)); return 2; } if (c < 0x10000) { o[0] = (char)(0xe0 | c >> 12); o[1] = (char)(0x80 | (c >> 6 & 63)); o[2] = (char)(0x80 | (c & 63)); return 3; } o[0] = (char)(0xf0 | c >> 18); o[1] = (char)(0x80 | (c >> 12 & 63)); o[2] = (char)(0x80 | (c >> 6 & 63)); o[3] = (char)(0x80 | (c & 63)); return 4; } };
template <class E, class B, class S> class EXP codecvt : public codecvt_base {
public:
    typedef int result; static locale::id id; enum { utf = sizeof(E) == 4 || __is_same(E, char16_t) };
    explicit codecvt(usize r = 0) : codecvt_base(r) { _Init(_Locinfo()); } explicit codecvt(const _Locinfo &l, usize r = 0) : codecvt_base(r) { _Init(l); }
    static usize __cdecl _Getcat(const facet **p = 0, const locale * = 0) { if (p && !*p) *p = new codecvt(0); return 2; }
    result in(S &s, const B *a, const B *b, const B *&m, E *c, E *d, E *&n) const { return do_in(s, a, b, m, c, d, n); } result out(S &s, const E *a, const E *b, const E *&m, B *c, B *d, B *&n) const { return do_out(s, a, b, m, c, d, n); }
    result unshift(S &s, B *a, B *b, B *&m) const { return do_unshift(s, a, b, m); } int length(S &s, const B *a, const B *b, usize n) const { return do_length(s, a, b, n); }
protected:
    ~codecvt() noexcept override {} void _Init(const _Locinfo &l) { _Cvt = l._Getcvt(); } const _Cvtvec *how() const { return utf ? 0 : &_Cvt; }
    virtual result do_in(S &st, const B *a, const B *b, const B *&m, E *c, E *d, E *&n) const {
        for (m = a, n = c; m != b;) { u32 v; if (n == d) return partial; int k = wide_code<E>::get(&v, (const char *)m, (usize)(b - m), how()); if (k == -2) return partial; if (k < 0) return error;
            if (sizeof(E) == 2 && v > 0xffff) { if (d - n < 2) return partial; v -= 0x10000; *n++ = (E)(0xd800 | v >> 10); v = 0xdc00 | (v & 1023); } *n++ = (E)v; m += k; } (void)st; return ok; }
    virtual result do_out(S &st, const E *a, const E *b, const E *&m, B *c, B *d, B *&n) const {
        for (m = a, n = c; m != b;) { u32 v = (u32)*m; int u = 1; char t[4]; if (sizeof(E) == 2) v &= 0xffff; if (sizeof(E) == 2 && v >> 10 == 54 && !(how() && how()->_Page != 65001)) { if (b - m < 2) return partial; if ((u32)m[1] >> 10 != 55) return error; v = 0x10000 + ((v & 1023) << 10) + ((u32)m[1] & 1023); u = 2; }
            int k = wide_code<E>::put(t, v, how()); if (k < 0) return error; if (d - n < k) return partial; memcpy(n, t, (usize)k); n += k; m += u; } (void)st; return ok; }
    virtual result do_unshift(S &, B *a, B *, B *&m) const { m = a; return ok; }
    virtual int do_length(S &, const B *a, const B *b, usize n) const { const B *p = a; while (p != b && n) { u32 v; int k = wide_code<E>::get(&v, (const char *)p, (usize)(b - p), how()); if (k < 0) break; usize u = sizeof(E) == 2 && v > 0xffff ? 2 : 1; if (u > n) break; n -= u; p += k; } return (int)(p - a); }
    bool do_always_noconv() const noexcept override { return false; } int do_max_length() const noexcept override { return utf ? 4 : 5; } int do_encoding() const noexcept override { return 0; }
private: _Cvtvec _Cvt;
};
template <> class EXP codecvt<char, char, _Mbstatet> : public codecvt_base { typedef _Mbstatet S; typedef char E; typedef char B;
public:
    typedef int result; static locale::id id;
    explicit codecvt(usize r = 0) : codecvt_base(r) {} explicit codecvt(const _Locinfo &, usize r = 0) : codecvt_base(r) {}
    static usize __cdecl _Getcat(const facet **p = 0, const locale * = 0) { if (p && !*p) *p = new codecvt((usize)0); return 2; }
    result in(S &s, const B *a, const B *b, const B *&m, E *c, E *d, E *&n) const { return do_in(s, a, b, m, c, d, n); } result out(S &s, const E *a, const E *b, const E *&m, B *c, B *d, B *&n) const { return do_out(s, a, b, m, c, d, n); }
    result unshift(S &s, B *a, B *b, B *&m) const { return do_unshift(s, a, b, m); } int length(S &s, const B *a, const B *b, usize n) const { return do_length(s, a, b, n); }
protected:
    ~codecvt() noexcept override {} void _Init(const _Locinfo &) {}
    virtual result do_in(S &, const B *a, const B *, const B *&m, E *c, E *, E *&n) const { m = a; n = c; return noconv; } virtual result do_out(S &, const E *a, const E *, const E *&m, B *c, B *, B *&n) const { m = a; n = c; return noconv; }
    virtual result do_unshift(S &, B *a, B *, B *&m) const { m = a; return noconv; } virtual int do_length(S &, const B *a, const B *b, usize n) const { return (int)(n < (usize)(b - a) ? n : (usize)(b - a)); }
    bool do_always_noconv() const noexcept override { return true; }
};

template <class E, class T> class EXP basic_streambuf {
public:
    typedef typename ei<E>::t I; typedef fpos<_Mbstatet> pos_type; static INL I eof() { return ei<E>::eof; } static INL I up(E c) { return ei<E>::up(c); }
    virtual ~basic_streambuf() noexcept { delete _Plocale; }
    I snextc() { return 1 < _Gnavail() ? up(*_Gnpreinc()) : sbumpc() == eof() ? eof() : sgetc(); } I sbumpc() { return 0 < _Gnavail() ? up(*_Gninc()) : uflow(); } I sgetc() { return 0 < _Gnavail() ? up(*gptr()) : underflow(); } streamsize sgetn(E *p, streamsize n) { return xsgetn(p, n); }
    I sputbackc(E c) { return gptr() && eback() < gptr() && c == gptr()[-1] ? up(*_Gndec()) : pbackfail(up(c)); } I sungetc() { return gptr() && eback() < gptr() ? up(*_Gndec()) : pbackfail(eof()); } void stossc() { if (0 < _Gnavail()) _Gninc(); else uflow(); }
    I sputc(E c) { return 0 < _Pnavail() ? up(*_Pninc() = c) : overflow(up(c)); } streamsize sputn(const E *p, streamsize n) { return xsputn(p, n); }
    virtual void _Lock() {} virtual void _Unlock() {}
    streamsize in_avail() { streamsize n = _Gnavail(); return 0 < n ? n : showmanyc(); }
    pos_type pubseekoff(streamoff o, int w, int m = 3) { return seekoff(o, w, m); } pos_type pubseekpos(pos_type p, int m = 3) { return seekpos(p, m); } basic_streambuf *pubsetbuf(E *p, streamsize n) { return setbuf(p, n); } int pubsync() { return sync(); }
    locale pubimbue(const locale &l) { locale old(*_Plocale); imbue(l); *_Plocale = l; return old; } locale getloc() const { return *_Plocale; }
protected:
    basic_streambuf() : _Plocale(new locale) { _Init(); } basic_streambuf(_Uninitialized) {} basic_streambuf(const basic_streambuf &o) : _Plocale(new locale(o.getloc())) { _Init(); setp(o.pbase(), o.pptr(), o.epptr()); setg(o.eback(), o.gptr(), o.egptr()); }
    basic_streambuf &operator=(const basic_streambuf &o) { if (this != &o) { setp(o.pbase(), o.pptr(), o.epptr()); setg(o.eback(), o.gptr(), o.egptr()); pubimbue(o.getloc()); } return *this; }
    void swap(basic_streambuf &o) { if (this != &o) { E *a = pbase(), *b = pptr(), *c = epptr(), *d = eback(), *e = gptr(), *f = egptr(); setp(o.pbase(), o.pptr(), o.epptr()); setg(o.eback(), o.gptr(), o.egptr()); o.setp(a, b, c); o.setg(d, e, f); locale *l = _Plocale; _Plocale = o._Plocale; o._Plocale = l; } }
    virtual I overflow(I = ei<E>::eof) { return eof(); } virtual I pbackfail(I = ei<E>::eof) { return eof(); } virtual streamsize showmanyc() { return 0; } virtual I underflow() { return eof(); } virtual I uflow() { return underflow() == eof() ? eof() : up(*_Gninc()); }
    virtual streamsize xsgetn(E *p, streamsize n) { streamsize want = n; while (0 < n) { streamsize k = _Gnavail(); if (0 < k) { if (n < k) k = n; memcpy(p, gptr(), (usize)k * sizeof(E)); p += k; n -= k; gbump((int)k); } else { I c = uflow(); if (c == eof()) break; *p++ = (E)c; n--; } } return want - n; }
    virtual streamsize xsputn(const E *p, streamsize n) { streamsize want = n; while (0 < n) { streamsize k = _Pnavail(); if (0 < k) { if (n < k) k = n; memcpy(pptr(), p, (usize)k * sizeof(E)); p += k; n -= k; pbump((int)k); } else { if (overflow(up(*p)) == eof()) break; p++; n--; } } return want - n; }
    virtual pos_type seekoff(streamoff, int, int = 3) { return pos_type(-1); } virtual pos_type seekpos(pos_type, int = 3) { return pos_type(-1); } virtual basic_streambuf *setbuf(E *, streamsize) { return this; } virtual int sync() { return 0; } virtual void imbue(const locale &) {}
    E *eback() const { return *_IGfirst; } E *gptr() const { return *_IGnext; } E *pbase() const { return *_IPfirst; } E *pptr() const { return *_IPnext; } E *egptr() const { return *_IGnext + *_IGcount; } E *epptr() const { return *_IPnext + *_IPcount; }
    void gbump(int n) { *_IGcount -= n; *_IGnext += n; } void pbump(int n) { *_IPcount -= n; *_IPnext += n; }
    void setg(E *a, E *b, E *c) { *_IGfirst = a; *_IGnext = b; *_IGcount = (int)(c - b); } void setp(E *a, E *c) { *_IPfirst = a; *_IPnext = a; *_IPcount = (int)(c - a); } void setp(E *a, E *b, E *c) { *_IPfirst = a; *_IPnext = b; *_IPcount = (int)(c - b); }
    E *_Gndec() { ++*_IGcount; return --*_IGnext; } E *_Gninc() { --*_IGcount; return (*_IGnext)++; } E *_Gnpreinc() { --*_IGcount; return ++*_IGnext; } streamsize _Gnavail() const { return *_IGnext ? *_IGcount : 0; } E *_Pninc() { --*_IPcount; return (*_IPnext)++; } streamsize _Pnavail() const { return *_IPnext ? *_IPcount : 0; }
    void _Init() { _IGfirst = &_Gfirst; _IPfirst = &_Pfirst; _IGnext = &_Gnext; _IPnext = &_Pnext; _IGcount = &_Gcount; _IPcount = &_Pcount; setp(0, 0); setg(0, 0, 0); }
    void _Init(E **a, E **b, int *c, E **d, E **e, int *f) { _IGfirst = a; _IPfirst = d; _IGnext = b; _IPnext = e; _IGcount = c; _IPcount = f; }
private:
    E *_Gfirst, *_Pfirst, **_IGfirst, **_IPfirst, *_Gnext, *_Pnext, **_IGnext, **_IPnext; int _Gcount, _Pcount, *_IGcount, *_IPcount;
protected: locale *_Plocale;
};
enum { F_SKIPWS = 1, F_UNITBUF = 2, F_UPPER = 4, F_BASE = 8, F_POINT = 0x10, F_POS = 0x20, F_LEFT = 0x40, F_RIGHT = 0x80, F_INTERNAL = 0x100, F_DEC = 0x200, F_OCT = 0x400, F_HEX = 0x800, F_SCI = 0x1000, F_FIXED = 0x2000, F_ALPHA = 0x4000, F_ADJ = 0x1c0, F_RADIX = 0xe00, F_FLOAT = 0x3000 };
template <class D> class EXP _Iosb { public: static const int skipws = 1; };
class EXP ios_base : public _Iosb<int> {
public:
    typedef int iostate; typedef int fmtflags; typedef int openmode; typedef int seekdir; enum event { erase_event, imbue_event, copyfmt_event }; typedef void(__cdecl *event_callback)(event, ios_base &, int);
    enum { goodbit, eofbit, failbit, badbit = 4 };
    class failure : public system_error { public: failure(const char *m); };
    class EXP Init { public: Init(); ~Init() noexcept; private: static void __cdecl _Init_ctor(Init *); static void __cdecl _Init_dtor(Init *); static int _Init_cnt; static int &__cdecl _Init_cnt_func(); };
    explicit operator bool() const noexcept { return !fail(); } bool operator!() const noexcept { return fail(); }
    void clear(iostate s, bool re); void clear(iostate s = goodbit) { clear(s, false); } void clear(unsigned s) { clear((iostate)s); } iostate rdstate() const noexcept { return _Mystate; } void setstate(iostate s, bool re) { if (s) clear(rdstate() | s, re); } void setstate(iostate s) { if (s) clear(rdstate() | s, false); } void setstate(unsigned s) { setstate((iostate)s); }
    bool good() const noexcept { return !rdstate(); } bool eof() const noexcept { return rdstate() & eofbit; } bool fail() const noexcept { return rdstate() & (badbit | failbit); } bool bad() const noexcept { return rdstate() & badbit; }
    iostate exceptions() const noexcept { return _Except; } void exceptions(iostate e) { _Except = e & 0x17; clear(_Mystate); } void exceptions(unsigned e) { exceptions((iostate)e); }
    fmtflags flags() const noexcept { return _Fmtfl; } fmtflags flags(fmtflags f) noexcept { int o = _Fmtfl; _Fmtfl = f & 0xffff; return o; } fmtflags setf(fmtflags f) noexcept { int o = _Fmtfl; _Fmtfl |= f & 0xffff; return o; } fmtflags setf(fmtflags f, fmtflags m) noexcept { int o = _Fmtfl; _Fmtfl = (_Fmtfl & ~m) | (f & m & 0xffff); return o; } void unsetf(fmtflags m) noexcept { _Fmtfl &= ~m; }
    streamsize precision() const noexcept { return _Prec; } streamsize precision(streamsize n) noexcept { streamsize o = _Prec; _Prec = n; return o; } streamsize width() const noexcept { return _Wide; } streamsize width(streamsize n) noexcept { streamsize o = _Wide; _Wide = n; return o; }
    locale getloc() const { return *_Ploc; } locale imbue(const locale &l) { locale o(*_Ploc); *_Ploc = l; _Callfns(imbue_event); return o; }
    static int __cdecl xalloc(); long &iword(int i) { return _Findarr(i).lo; } void *&pword(int i) { return _Findarr(i).vp; }
    void register_callback(event_callback f, int i) { _Calls = new _Fnarray{ _Calls, i, f }; }
    ios_base &copyfmt(const ios_base &o); virtual ~ios_base() noexcept; static bool __cdecl sync_with_stdio(bool = true); void swap(ios_base &o) noexcept;
    usize _Stdstr;
protected:
    ios_base() {} void _Init(); static void __cdecl _Addstd(ios_base *);
private:
    struct _Iosarray { _Iosarray *next; int i; long lo; void *vp; }; struct _Fnarray { _Fnarray *next; int i; event_callback f; };
    void _Callfns(event e) { for (_Fnarray *p = _Calls; p; p = p->next) p->f(e, *this, p->i); }
    _Iosarray &_Findarr(int i); void _Tidy() noexcept; static void __cdecl _Ios_base_dtor(ios_base *);
    iostate _Mystate, _Except; fmtflags _Fmtfl; streamsize _Prec, _Wide; _Iosarray *_Arr; _Fnarray *_Calls; locale *_Ploc; static int _Index; static bool _Sync;
};
template <class E, class T> class EXP basic_ios : public ios_base {
public:
    typedef basic_streambuf<E, T> B; typedef basic_ostream<E, T> O;
    explicit basic_ios(B *b) : _Mystrbuf(0) { init(b); } virtual ~basic_ios() noexcept override {}
    void clear(iostate s = goodbit, bool re = false) { ios_base::clear(_Mystrbuf ? s : s | badbit, re); } void clear(unsigned s) { clear((iostate)s); } void setstate(iostate s, bool re = false) { if (s) clear(rdstate() | s, re); } void setstate(unsigned s) { setstate((iostate)s); }
    basic_ios &copyfmt(const basic_ios &o) { _Tiestr = o._Tiestr; _Fillch = o._Fillch; ios_base::copyfmt(o); return *this; }
    O *tie() const noexcept { return _Tiestr; } O *tie(O *t) noexcept { O *o = _Tiestr; _Tiestr = t; return o; } B *rdbuf() const noexcept { return _Mystrbuf; } B *rdbuf(B *b) { B *o = _Mystrbuf; _Mystrbuf = b; clear(); return o; }
    locale imbue(const locale &l) { locale o = ios_base::imbue(l); if (rdbuf()) rdbuf()->pubimbue(l); return o; } E fill() const noexcept { return _Fillch; } E fill(E c) noexcept { E o = _Fillch; _Fillch = c; return o; }
    char narrow(E c, char d = 0) const { return facet_of<ctype<E>>(getloc()).narrow(c, d); } E widen(char c) const { return facet_of<ctype<E>>(getloc()).widen(c); }
    void move(basic_ios &o) { if (this != &o) { _Mystrbuf = 0; _Tiestr = 0; swap(o); } } void move(basic_ios &&o) { move((basic_ios &)o); } void swap(basic_ios &o) noexcept { ios_base::swap(o); O *t = _Tiestr; _Tiestr = o._Tiestr; o._Tiestr = t; E c = _Fillch; _Fillch = o._Fillch; o._Fillch = c; } void set_rdbuf(B *b) noexcept { _Mystrbuf = b; }
protected:
    void init(B *b = 0, bool std = false) { _Init(); _Mystrbuf = b; _Tiestr = 0; _Fillch = widen(' '); if (!_Mystrbuf) setstate(badbit); if (std) _Addstd(this); }
    basic_ios() {}
private: B *_Mystrbuf; O *_Tiestr; E _Fillch;
};
template <class E, class T> class ostreambuf_iterator { public: ostreambuf_iterator(basic_streambuf<E, T> *b) : _Failed(!b), _Strbuf(b) {} void put(E c) { if (_Failed || _Strbuf->sputc(c) == ei<E>::eof) _Failed = true; } bool _Failed; basic_streambuf<E, T> *_Strbuf; };
template <class E, class T> class istreambuf_iterator { public:
    istreambuf_iterator(basic_streambuf<E, T> *b = 0) : _Strbuf(b), _Got(!b), _Val() {} bool end() { if (!_Got) peek(); return !_Strbuf; } E peek() { if (_Got) return _Val; typename ei<E>::t c = _Strbuf ? _Strbuf->sgetc() : ei<E>::eof; if (!_Strbuf || c == ei<E>::eof) _Strbuf = 0; else _Val = (E)c; _Got = true; return _Val; } void next() { if (_Strbuf && _Strbuf->sbumpc() == ei<E>::eof) { _Strbuf = 0; _Got = true; } else _Got = false; }
    basic_streambuf<E, T> *_Strbuf; bool _Got; E _Val; };
int num_int(char *o, u64 v, bool neg, bool is_signed, int fl); int num_real(char *o, usize cap, double v, int fl, streamsize prec);
template <class E> struct punct { E point, sep; const char *group; }; // numpunct của chương trình: chỉ dùng khi locale có đặt
template <class E> class EXP numpunct : public locale::facet { // bản khách nằm trong tiêu đề, ở đây cần đúng thứ tự bảng ảo và id
public:
    static locale::id id; explicit numpunct(usize r = 0) : facet(r) { init(); }
    static usize __cdecl _Getcat(const facet **p = 0, const locale * = 0) { if (p && !*p) *p = new numpunct(0); return 4; }
protected: ~numpunct() noexcept override {} void init() { _Grouping = ""; _Dp = '.'; _Ts = ','; static const E f[] = { 'f', 'a', 'l', 's', 'e', 0 }, t[] = { 't', 'r', 'u', 'e', 0 }; _F = f; _T = t; }
public:
    virtual E do_decimal_point() const { return _Dp; } virtual E do_thousands_sep() const { return _Ts; }
    struct Out { union { char b[16]; void *p; } u; usize n, cap; ~Out() { if (cap > 15 / sizeof(E) + (sizeof(E) == 2 ? 0 : 0)) free(u.p); } const void *c() const { return cap > 16 / sizeof(E) - 1 ? u.p : u.b; } };
    virtual Out do_grouping() const { Out o; memset(&o, 0, sizeof o); o.cap = 15; return o; } virtual Out do_falsename() const { return name(_F); } virtual Out do_truename() const { return name(_T); }
private: static Out name(const E *s) { Out o; memset(&o, 0, sizeof o); o.cap = 16 / sizeof(E) - 1; while (s[o.n]) o.n++; memcpy(o.u.b, s, o.n * sizeof(E)); return o; }
    const char *_Grouping; E _Dp, _Ts; const E *_F, *_T;
};
template <class E, class O> class EXP num_put : public locale::facet { typedef char_traits<E> T;
public:
    static locale::id id; explicit num_put(usize r = 0) : facet(r) {} explicit num_put(const _Locinfo &, usize r = 0) : facet(r) {}
    static usize __cdecl _Getcat(const facet **p = 0, const locale * = 0) { if (p && !*p) *p = new num_put((usize)0); return 4; }
#define PUT(X) O put(O d, ios_base &s, E f, X v) const { return do_put(d, s, f, v); }
    PUT(bool) PUT(long) PUT(unsigned long) PUT(long long) PUT(unsigned long long) PUT(double) PUT(long double) PUT(const void *)
protected:
    ~num_put() noexcept override {} void _Init(const _Locinfo &) {}
    virtual O do_put(O d, ios_base &s, E f, bool v) const { if (!(s.flags() & F_ALPHA)) return do_put(d, s, f, (long)v); const numpunct<E> &p = facet_of<numpunct<E>>(s.getloc()); typename numpunct<E>::Out n = v ? p.do_truename() : p.do_falsename(); return pad(d, s, f, (const E *)n.c(), n.n, 0); }
    virtual O do_put(O d, ios_base &s, E f, long v) const { return whole(d, s, f, (s.flags() & F_RADIX) == F_HEX || (s.flags() & F_RADIX) == F_OCT ? (u64)(unsigned long)v : (u64)(i64)(v < 0 ? -(i64)v : v), v < 0, true); }
    virtual O do_put(O d, ios_base &s, E f, unsigned long v) const { return whole(d, s, f, v, false, false); }
    virtual O do_put(O d, ios_base &s, E f, long long v) const { return whole(d, s, f, (s.flags() & F_RADIX) == F_HEX || (s.flags() & F_RADIX) == F_OCT || v >= 0 ? (u64)v : 0 - (u64)v, v < 0, true); }
    virtual O do_put(O d, ios_base &s, E f, unsigned long long v) const { return whole(d, s, f, v, false, false); }
    virtual O do_put(O d, ios_base &s, E f, double v) const { return real(d, s, f, v); } virtual O do_put(O d, ios_base &s, E f, long double v) const { return real(d, s, f, (double)v); }
    virtual O do_put(O d, ios_base &s, E f, const void *v) const { char t[40]; int n = _snprintf(t, sizeof t, sizeof(void *) == 8 ? "%016llX" : "%08llX", (u64)(usize)v); E w[40]; for (int i = 0; i < n; i++) w[i] = (E)t[i]; return pad(d, s, f, w, (usize)n, 0); }
private:
    static O pad(O d, ios_base &s, E f, const E *t, usize n, usize lead) { usize w = s.width() > 0 && (usize)s.width() > n ? (usize)s.width() - n : 0; int a = s.flags() & F_ADJ; s.width(0); if (a != F_LEFT && a != F_INTERNAL) { while (w) { d.put(f); w--; } } usize i = 0; if (a == F_INTERNAL) { for (; i < lead; i++) d.put(t[i]); while (w) { d.put(f); w--; } } for (; i < n; i++) d.put(t[i]); while (w) { d.put(f); w--; } return d; }
    static O number(O d, ios_base &s, E f, const char *t, usize n, bool isreal) { // chèn dấu nhóm và dấu thập phân của locale
        usize lead = 0; if (n && (t[0] == '+' || t[0] == '-')) lead = 1; if (n > lead + 1 && t[lead] == '0' && (t[lead + 1] == 'x' || t[lead + 1] == 'X')) lead += 2;
        const numpunct<E> &p = facet_of<numpunct<E>>(s.getloc()); usize end = lead; if (isreal && t[lead] > '9') end = n; else while (end < n && ((t[end] >= '0' && t[end] <= '9') || (!isreal && t[end] >= 'A'))) end++;
        E small[128], *w = n * 2 + 8 > 128 ? (E *)malloc((n * 2 + 8) * sizeof(E)) : small; if (!w) _Xbad_alloc(); usize o = 0; typename numpunct<E>::Out g = p.do_grouping(); const char *gp = (const char *)g.c(); u8 sepat[512]; bool any = false; usize digits = end - lead; memset(sepat, 0, sizeof sepat);
        if (g.n && gp[0] > 0 && gp[0] < 127 && !(isreal && t[lead] > '9') && digits < sizeof sepat) { usize left = digits, k = 0; while (gp[k] > 0 && gp[k] < 127 && left > (usize)gp[k]) { left -= (usize)gp[k]; sepat[left] = 1; any = true; if (k + 1 < g.n) k++; } }
        for (usize i = 0; i < n; i++) { if (any && i > lead && i < end && sepat[i - lead]) w[o++] = p.do_thousands_sep(); w[o++] = isreal && t[i] == '.' ? p.do_decimal_point() : (E)t[i]; }
        O r = pad(d, s, f, w, o, lead); if (w != small) free(w); return r; }
    static O whole(O d, ios_base &s, E f, u64 v, bool neg, bool sg) { char t[72]; int n = num_int(t, v, neg, sg, s.flags()); return number(d, s, f, t, (usize)n, false); }
    static O real(O d, ios_base &s, E f, double v) { char t[480], *b = t; streamsize pr = s.precision(); usize cap = sizeof t; if (pr > 100) { cap = (usize)pr + 400; b = (char *)malloc(cap); if (!b) _Xbad_alloc(); } int n = num_real(b, cap, v, s.flags(), pr); O r = number(d, s, f, b, (usize)n, true); if (b != t) free(b); return r; }
};
template <class E, class I> class EXP num_get : public locale::facet {
public:
    static locale::id id; explicit num_get(usize r = 0) : facet(r) {} explicit num_get(const _Locinfo &, usize r = 0) : facet(r) {}
    static usize __cdecl _Getcat(const facet **p = 0, const locale * = 0) { if (p && !*p) *p = new num_get((usize)0); return 4; }
#define GET(X) I get(I a, I b, ios_base &s, int &st, X &v) const { return do_get(a, b, s, st, v); }
    GET(bool) GET(unsigned short) GET(unsigned int) GET(long) GET(unsigned long) GET(long long) GET(unsigned long long) GET(float) GET(double) GET(long double) GET(void *)
protected:
    ~num_get() noexcept override {} void _Init(const _Locinfo &) {}
    virtual I do_get(I a, I b, ios_base &s, int &st, bool &v) const { (void)b;
        if (!(s.flags() & F_ALPHA)) { u64 x = 0; bool neg; a = whole(a, s, st, x, neg, 0xffffffff); v = x != 0; if (x > 1) st |= 2; return a; }
        const numpunct<E> &p = facet_of<numpunct<E>>(s.getloc()); typename numpunct<E>::Out n[2] = { p.do_falsename(), p.do_truename() }; bool on[2] = { true, true }; usize i = 0; int hit = -1;
        for (;; i++) { for (int k = 0; k < 2; k++) if (on[k] && i == n[k].n) { hit = k; on[k] = false; } if ((!on[0] && !on[1]) || a.end()) break; E c = a.peek(); bool more = false; for (int k = 0; k < 2; k++) { on[k] = on[k] && ((const E *)n[k].c())[i] == c; more |= on[k]; } if (!more) break; a.next(); }
        v = hit == 1; if (hit < 0) st |= 2; if (a.end()) st |= 1; return a; }
#define GETU(X, max) virtual I do_get(I a, I, ios_base &s, int &st, X &v) const { u64 x = 0; bool neg; a = whole(a, s, st, x, neg, max); v = (X)(neg && !(st & 2) ? 0 - x : x); return a; }
#define GETS(X, max) virtual I do_get(I a, I, ios_base &s, int &st, X &v) const { u64 x = 0; bool neg; int t = 0; a = whole(a, s, t, x, neg, ~0ull); if (x > (u64)(max) + neg) { x = (u64)(max) + neg; t |= 2; } v = (X)(neg ? 0 - x : x); st |= t; return a; }
    GETU(unsigned short, 0xffff) GETU(unsigned int, 0xffffffff) GETS(long, 0x7fffffff) GETU(unsigned long, 0xffffffff) GETS(long long, 0x7fffffffffffffffll) GETU(unsigned long long, ~0ull)
    virtual I do_get(I a, I, ios_base &s, int &st, float &v) const { char t[800]; a = real(a, s, st, t); char *e; v = strtof(t, &e); check(t, e, st, v == v && (v > 3.4e38f || v < -3.4e38f), v); return a; }
    virtual I do_get(I a, I, ios_base &s, int &st, double &v) const { char t[800]; a = real(a, s, st, t); char *e; v = strtod(t, &e); check(t, e, st, v > 1.7976931348623157e308 || v < -1.7976931348623157e308, v); return a; }
    virtual I do_get(I a, I b, ios_base &s, int &st, long double &v) const { double d = 0; a = do_get(a, b, s, st, d); v = d; return a; }
    virtual I do_get(I a, I, ios_base &s, int &st, void *&v) const { u64 x = 0; bool neg; int f = s.flags(); s.setf(F_HEX, F_RADIX); a = whole(a, s, st, x, neg, ~0ull); s.flags(f); v = (void *)(usize)x; return a; }
private:
    template <class V> static void check(const char *t, const char *e, int &st, bool inf, V &v) { if (!*t || *e) { v = 0; st |= 2; } else if (inf) st |= 2; }
    static I whole(I a, ios_base &s, int &st, u64 &v, bool &neg, u64 max) {
        int r = s.flags() & F_RADIX, base = r == F_OCT ? 8 : r == F_HEX ? 16 : r == 0 ? 0 : 10; const numpunct<E> &p = facet_of<numpunct<E>>(s.getloc()); typename numpunct<E>::Out g = p.do_grouping(); bool any = false, over = false; u64 x = 0; neg = false; E sep = p.do_thousands_sep();
        if (!a.end() && (a.peek() == '-' || a.peek() == '+')) { neg = a.peek() == '-'; a.next(); }
        if (!a.end() && a.peek() == '0' && (base == 0 || base == 16)) { any = true; a.next(); if (!a.end() && (a.peek() == 'x' || a.peek() == 'X')) { any = false; base = 16; a.next(); } else if (!base) base = 8; }
        if (!base) base = 10;
        for (; !a.end(); a.next()) { E c = a.peek(); u32 d = c >= '0' && c <= '9' ? (u32)(c - '0') : c >= 'a' && c <= 'f' ? (u32)(c - 'a' + 10) : c >= 'A' && c <= 'F' ? (u32)(c - 'A' + 10) : 99; if (d >= (u32)base) { if (any && g.n && c == sep) continue; break; } any = true; if (x > (~0ull - d) / (u32)base) over = true; x = x * (u32)base + d; }
        if (a.end()) st |= 1; if (!any) { v = 0; neg = false; st |= 2; } else if (over || x > max) { v = max; st |= 2; } else v = x; return a; }
    static I real(I a, ios_base &s, int &st, char *t) { const numpunct<E> &p = facet_of<numpunct<E>>(s.getloc()); E dp = p.do_decimal_point(), sep = p.do_thousands_sep(); typename numpunct<E>::Out g = p.do_grouping(); int n = 0; bool dot = false, ex = false, dig = false, hex = false;
        for (; !a.end(); a.next()) { E c = a.peek(); char o = 0; if (c >= '0' && c <= '9') { o = (char)c; dig = true; } else if ((c == '-' || c == '+') && (!n || (ex && (t[n - 1] == 'e' || t[n - 1] == 'E' || t[n - 1] == 'p' || t[n - 1] == 'P')))) o = (char)c; else if (c == dp && !dot && !ex) { o = '.'; dot = true; } else if (g.n && c == sep && dig && !dot && !ex) continue; else if (!hex && (c == 'x' || c == 'X') && dig && n && t[n - 1] == '0' && n <= 2) { o = 'x'; hex = true; } else if (dig && !ex && (hex ? c == 'p' || c == 'P' : c == 'e' || c == 'E')) { o = (char)c; ex = true; } else if (hex && !ex && ((c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) o = (char)c; else break; if (n < 798) t[n++] = o; }
        t[n] = 0; if (a.end()) st |= 1; return a; }
};
#define TRY_IO try {
#define CATCH_IO } catch (...) { Ios::setstate(4, true); }
#pragma vtordisp(push, 2) // tiêu đề của Visual C++ cũng đặt mức 2: trước lớp cha ảo có 4 byte vtordisp
template <class E, class T> class EXP basic_ostream : virtual public basic_ios<E, T> {
public:
    typedef basic_ios<E, T> Ios; typedef basic_streambuf<E, T> B; typedef num_put<E, ostreambuf_iterator<E, T>> N; typedef typename ei<E>::t I; typedef ostreambuf_iterator<E, T> It;
    explicit basic_ostream(B *b, bool std = false) { Ios::init(b, std); } basic_ostream(_Uninitialized, bool add = true) { if (add) ios_base::_Addstd(this); } virtual ~basic_ostream() noexcept override {}
protected: basic_ostream(basic_ostream &&o) { Ios::init(); Ios::move((Ios &&)o); } basic_ostream &operator=(basic_ostream &&o) { this->swap(o); return *this; } void swap(basic_ostream &o) { if (this != &o) Ios::swap(o); }
public:
    struct Sentry { basic_ostream &o; bool ok; Sentry(basic_ostream &s) : o(s) { if (o.rdbuf()) o.rdbuf()->_Lock(); ok = o.opfx(); } ~Sentry() noexcept { if (!__uncaught_exceptions()) o._Osfx(); if (o.rdbuf()) o.rdbuf()->_Unlock(); } };
    bool opfx() { if (this->good() && Ios::tie() && Ios::tie() != this) Ios::tie()->flush(); return this->good(); } void osfx() { _Osfx(); }
    void _Osfx() { try { if (this->good() && this->flags() & F_UNITBUF && Ios::rdbuf()->pubsync() == -1) Ios::setstate(4); } catch (...) {} }
    basic_ostream &operator<<(basic_ostream &(__cdecl *f)(basic_ostream &)) { return f(*this); } basic_ostream &operator<<(Ios &(__cdecl *f)(Ios &)) { f(*this); return *this; } basic_ostream &operator<<(ios_base &(__cdecl *f)(ios_base &)) { f(*this); return *this; }
#define OUT_(X, V) basic_ostream &operator<<(X v) { Sentry k(*this); if (k.ok) { int st = 0; TRY_IO if (facet_of<N>(this->getloc()).put(It(Ios::rdbuf()), *this, Ios::fill(), V)._Failed) st = 4; CATCH_IO Ios::setstate(st); } return *this; }
#define RADIX8 ((this->flags() & F_RADIX) == F_HEX || (this->flags() & F_RADIX) == F_OCT)
    OUT_(bool, v) OUT_(short, RADIX8 ? (long)(unsigned short)v : (long)v) OUT_(unsigned short, (unsigned long)v) OUT_(int, (long)v) OUT_(unsigned int, (unsigned long)v) OUT_(long, v) OUT_(unsigned long, v) OUT_(long long, v) OUT_(unsigned long long, v) OUT_(float, (double)v) OUT_(double, v) OUT_(long double, v) OUT_(const void *, v)
    basic_ostream &operator<<(B *b) { int st = 0; bool any = false; { Sentry k(*this); if (k.ok && b) { TRY_IO for (I c = b->sgetc(); c != ei<E>::eof; c = b->snextc()) { if (Ios::rdbuf()->sputc((E)c) == ei<E>::eof) { st |= 4; break; } any = true; } CATCH_IO } } this->width(0); Ios::setstate(!b ? 4 : !any ? st | 2 : st); return *this; }
    basic_ostream &put(E c) { Sentry k(*this); int st = 0; if (!k.ok) st = 4; else { TRY_IO if (Ios::rdbuf()->sputc(c) == ei<E>::eof) st = 4; CATCH_IO } Ios::setstate(st); return *this; }
    basic_ostream &write(const E *p, streamsize n) { Sentry k(*this); int st = 0; if (!k.ok) st = 4; else if (0 < n) { TRY_IO if (Ios::rdbuf()->sputn(p, n) != n) st = 4; CATCH_IO } Ios::setstate(st); return *this; }
    basic_ostream &flush() { if (Ios::rdbuf()) { Sentry k(*this); if (k.ok) { int st = 0; TRY_IO if (Ios::rdbuf()->pubsync() == -1) st = 4; CATCH_IO Ios::setstate(st); } } return *this; }
    basic_ostream &seekp(fpos<_Mbstatet> p) { if (!this->fail() && (streamoff)Ios::rdbuf()->pubseekpos(p, 2) == -1) Ios::setstate(2); return *this; } basic_ostream &seekp(streamoff o, int w) { if (!this->fail() && (streamoff)Ios::rdbuf()->pubseekoff(o, w, 2) == -1) Ios::setstate(2); return *this; } fpos<_Mbstatet> tellp() { return !this->fail() ? Ios::rdbuf()->pubseekoff(0, 1, 2) : fpos<_Mbstatet>(-1); }
};
template <class E, class T> class EXP basic_istream : virtual public basic_ios<E, T> {
public:
    typedef basic_ios<E, T> Ios; typedef basic_streambuf<E, T> B; typedef istreambuf_iterator<E, T> It; typedef num_get<E, It> N; typedef typename ei<E>::t I; enum : int { END = ei<E>::eof };
    explicit basic_istream(B *b, bool std = false) : _Chcount(0) { Ios::init(b, std); } basic_istream(_Uninitialized) { ios_base::_Addstd(this); } virtual ~basic_istream() noexcept override {}
protected: basic_istream(basic_istream &&o) : _Chcount(o._Chcount) { Ios::init(); Ios::move((Ios &&)o); o._Chcount = 0; } basic_istream &operator=(basic_istream &&o) { this->swap(o); return *this; } void swap(basic_istream &o) { if (this != &o) { Ios::swap(o); streamsize t = _Chcount; _Chcount = o._Chcount; o._Chcount = t; } }
public:
    struct Sentry { basic_istream &o; bool ok; Sentry(basic_istream &s, bool raw = false) : o(s) { if (o.rdbuf()) o.rdbuf()->_Lock(); ok = o._Ipfx(raw); } ~Sentry() noexcept { if (o.rdbuf()) o.rdbuf()->_Unlock(); } };
    bool _Ipfx(bool raw = false) { if (this->good()) { if (Ios::tie()) Ios::tie()->flush(); if (!raw && this->flags() & F_SKIPWS) { const ctype<E> &f = facet_of<ctype<E>>(this->getloc()); TRY_IO for (I c = Ios::rdbuf()->sgetc();; c = Ios::rdbuf()->snextc()) { if (c == ei<E>::eof) { Ios::setstate(1); break; } if (!f.is(ctype_base::space, (E)c)) break; } CATCH_IO } if (this->good()) return true; } Ios::setstate(2); return false; }
    bool ipfx(bool raw = false) { return _Ipfx(raw); } void isfx() {}
    basic_istream &operator>>(basic_istream &(__cdecl *f)(basic_istream &)) { return f(*this); } basic_istream &operator>>(Ios &(__cdecl *f)(Ios &)) { f(*this); return *this; } basic_istream &operator>>(ios_base &(__cdecl *f)(ios_base &)) { f(*this); return *this; }
#define IN_(X) basic_istream &operator>>(X &v) { Sentry k(*this); if (k.ok) { int st = 0; TRY_IO facet_of<N>(this->getloc()).get(It(Ios::rdbuf()), It(0), *this, st, v); CATCH_IO Ios::setstate(st); } return *this; }
#define INS_(X, lo, hi) basic_istream &operator>>(X &v) { Sentry k(*this); if (k.ok) { int st = 0; TRY_IO long t = 0; facet_of<N>(this->getloc()).get(It(Ios::rdbuf()), It(0), *this, st, t); if (t < (lo)) { st |= 2; v = (X)(lo); } else if (t > (hi)) { st |= 2; v = (X)(hi); } else v = (X)t; CATCH_IO Ios::setstate(st); } return *this; }
    IN_(bool) INS_(short, -32768, 32767) IN_(unsigned short) INS_(int, -2147483647 - 1, 2147483647) IN_(unsigned int) IN_(long) IN_(unsigned long) IN_(long long) IN_(unsigned long long) IN_(float) IN_(double) IN_(long double) IN_(void *)
    basic_istream &operator>>(B *b) { int st = 0; bool any = false; { Sentry k(*this); if (k.ok && b) { TRY_IO for (I c = Ios::rdbuf()->sgetc();; c = Ios::rdbuf()->snextc()) { if (c == ei<E>::eof) { st |= 1; break; } if (b->sputc((E)c) == ei<E>::eof) break; any = true; } CATCH_IO } } Ios::setstate(!any ? st | 2 : st); return *this; }
    streamsize gcount() const { return _Chcount; }
    I get() { I c = ei<E>::eof; int st = 0; _Chcount = 0; { Sentry k(*this, true); if (!k.ok) st = 0; else { TRY_IO c = Ios::rdbuf()->sbumpc(); if (c == ei<E>::eof) st |= 3; else _Chcount = 1; CATCH_IO } } Ios::setstate(st); return c; }
    basic_istream &get(E &o) { I c = get(); if (c != ei<E>::eof) o = (E)c; return *this; } basic_istream &get(E *p, streamsize n) { return get(p, n, Ios::widen('\n')); } basic_istream &get(E *p, streamsize n, E d) { return line(p, n, d, false); } basic_istream &getline(E *p, streamsize n) { return getline(p, n, Ios::widen('\n')); } basic_istream &getline(E *p, streamsize n, E d) { return line(p, n, d, true); }
    basic_istream &get(B &b) { return get(b, Ios::widen('\n')); } basic_istream &get(B &b, E d) { int st = 0; _Chcount = 0; { Sentry k(*this, true); if (k.ok) { TRY_IO for (I c = Ios::rdbuf()->sgetc();; c = Ios::rdbuf()->snextc()) { if (c == ei<E>::eof) { st |= 1; break; } if ((E)c == d || b.sputc((E)c) == ei<E>::eof) break; _Chcount++; } CATCH_IO } } if (!_Chcount) st |= 2; Ios::setstate(st); return *this; }
    basic_istream &ignore(streamsize n = 1, I d = ei<E>::eof) { int st = 0; _Chcount = 0; { Sentry k(*this, true); if (k.ok && 0 < n) { TRY_IO for (;;) { if (n != 0x7fffffffffffffffll && --n < 0) break; I c = Ios::rdbuf()->sbumpc(); if (c == ei<E>::eof) { st |= 1; break; } _Chcount++; if (c == d) break; } CATCH_IO } } Ios::setstate(st); return *this; }
    basic_istream &read(E *p, streamsize n) { int st = 0; _Chcount = 0; { Sentry k(*this, true); if (k.ok && 0 < n) { TRY_IO streamsize g = Ios::rdbuf()->sgetn(p, n); _Chcount += g; if (g != n) st |= 3; CATCH_IO } } Ios::setstate(st); return *this; }
    streamsize readsome(E *p, streamsize n) { int st = 0; _Chcount = 0; { Sentry k(*this, true); streamsize a; if (!k.ok) st |= 2; else if ((a = Ios::rdbuf()->in_avail()) < 0) st |= 1; else if (0 < a) read(p, n < a ? n : a); } Ios::setstate(st); return _Chcount; }
    I peek() { I c = ei<E>::eof; int st = 0; _Chcount = 0; { Sentry k(*this, true); if (k.ok) { TRY_IO if ((c = Ios::rdbuf()->sgetc()) == ei<E>::eof) st |= 1; CATCH_IO } } Ios::setstate(st); return c; }
    basic_istream &putback(E c) { return back(true, c); } basic_istream &unget() { return back(false, E()); }
    fpos<_Mbstatet> tellg() { Sentry k(*this, true); if (!this->fail()) { TRY_IO return Ios::rdbuf()->pubseekoff(0, 1, 1); CATCH_IO } return fpos<_Mbstatet>(-1); }
    basic_istream &seekg(fpos<_Mbstatet> p) { Ios::clear(this->rdstate() & ~1); Sentry k(*this, true); if (!this->fail() && (streamoff)Ios::rdbuf()->pubseekpos(p, 1) == -1) Ios::setstate(2); return *this; } basic_istream &seekg(streamoff o, int w) { Ios::clear(this->rdstate() & ~1); Sentry k(*this, true); if (!this->fail() && (streamoff)Ios::rdbuf()->pubseekoff(o, w, 1) == -1) Ios::setstate(2); return *this; }
    int sync() { if (!Ios::rdbuf()) return -1; Sentry k(*this, true); if (Ios::rdbuf()->pubsync() == -1) { Ios::setstate(4); return -1; } return 0; }
private:
    basic_istream &line(E *p, streamsize n, E d, bool eat) { int st = 0; bool room = 0 < n; _Chcount = 0; { Sentry k(*this, true); if (k.ok && 0 < n) { TRY_IO for (I c = Ios::rdbuf()->sgetc();; c = Ios::rdbuf()->snextc()) { if (c == ei<E>::eof) { st |= 1; break; } if ((E)c == d) { if (eat) { _Chcount++; Ios::rdbuf()->sbumpc(); } break; } if (--n <= 0) { if (eat) st |= 2; break; } *p++ = (E)c; _Chcount++; } CATCH_IO } } if (room) *p = E(); Ios::setstate(!_Chcount ? st | 2 : st); return *this; }
    basic_istream &back(bool put, E c) { int st = 0; _Chcount = 0; int old = this->rdstate() & ~1; Ios::clear(old); { Sentry k(*this, true); if (k.ok) { TRY_IO if ((put ? Ios::rdbuf()->sputbackc(c) : Ios::rdbuf()->sungetc()) == ei<E>::eof) st |= 4 | old; CATCH_IO } } Ios::setstate(st); return *this; }
    streamsize _Chcount;
};
template <class E, class T> class EXP basic_iostream : public basic_istream<E, T>, public basic_ostream<E, T> {
public: explicit basic_iostream(basic_streambuf<E, T> *b) : basic_istream<E, T>(b, false), basic_ostream<E, T>(_Noinit, false) {} virtual ~basic_iostream() noexcept override {}
protected: basic_iostream(basic_iostream &&o) : basic_istream<E, T>(o.rdbuf(), false), basic_ostream<E, T>(_Noinit, false) { basic_ios<E, T>::init(); basic_ios<E, T>::move((basic_ios<E, T> &&)o); } basic_iostream &operator=(basic_iostream &&o) { this->swap(o); return *this; } void swap(basic_iostream &o) { if (this != &o) basic_ios<E, T>::swap(o); }
};
#pragma vtordisp(pop)
typedef basic_ostream<char, char_traits<char>> ostream; typedef basic_istream<char, char_traits<char>> istream; typedef basic_ostream<wchar_t, char_traits<wchar_t>> wostream; typedef basic_istream<wchar_t, char_traits<wchar_t>> wistream;
}
