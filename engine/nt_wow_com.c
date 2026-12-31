// Đồ hoạ, tiếng và tay cầm của chương trình 32 bit: những hàm COM mà đổi từng tham số chưa đủ.
//   @M @m  ID3D11DeviceContext::Map, Unmap      @B @T @S @n @t  Map và Unmap của ID3D10Buffer, ID3D10Texture, IDXGISurface
//   @F @G  IDirectInputDevice8::SetDataFormat, GetDeviceData
// Vùng Map của driver thường nằm trên 4 GB: chương trình nhận một bản ở vùng thấp, chép lại lúc Unmap. Driver đặt được vùng Map dưới 2 GB thì không có bản nào.
#include "nt_wow.h"
#include "d3d.h"
#include "toi_uu.h"
#define PTR(T, v) ((T *)(u64)(v))
enum { MAP_READ = 1, MAP_WRITE, MAP_READWRITE, MAP_DISCARD, MAP_NOOVERWRITE, KEEP = 32 << 20 };
typedef struct Shadow { struct Shadow *next; u64 res; u32 sub, type; size_t size; u8 *low, *high; u64 used; bool partial; } Shadow;
static Shadow *shadows; static size_t shadow_held; static u64 shadow_clock; // bản không còn dùng được giữ lại cho lần Map sau, tới KEEP byte
static pthread_mutex_t shadow_mu = PTHREAD_MUTEX_INITIALIZER;

static u64 vcall(Cpu *c, u64 obj, int slot, int n, const u64 *v) { return wow_engine_at(c, (*PTR(u64 *, obj))[slot], n, v); }
static u32 shadow_map(u64 res, u32 sub, u32 type, u64 high, size_t size, bool buffer) {
    pthread_mutex_lock(&shadow_mu);
    Shadow *s = shadows;
    while (s && (s->res != res || s->sub != sub || s->high)) s = s->next;
    if (s && s->size != size) { shadow_held += size - s->size; wow_free(s->low); s->size = size; s->low = wow_malloc(size); }
    if (!s) {
        for (Shadow **p = &shadows, *o; shadow_held + size > KEEP && (o = *p); ) { if (o->high || o->used + 64 > shadow_clock) { p = &o->next; continue; } *p = o->next; shadow_held -= o->size; wow_free(o->low); free(o); }
        s = calloc(1, sizeof *s);
        if (s) { s->res = res; s->sub = sub; s->size = size; s->low = wow_malloc(size); s->next = shadows; shadows = s; shadow_held += size; }
    }
    if (!s || !s->low) die("hết bộ nhớ thấp khi Map %zu byte", size);
    s->partial = buffer && opt_on(OPT_WOW_BUFFER);
    s->used = ++shadow_clock; s->type = type; s->high = PTR(u8, high);
    if (type == MAP_READ || type == MAP_WRITE || type == MAP_READWRITE || type == MAP_NOOVERWRITE) memcpy(s->low, s->high, size);
    pthread_mutex_unlock(&shadow_mu);
    return (u32)(u64)s->low;
}
u32 wow_shadow_get(u64 res, u32 sub, u32 type, u64 high, size_t size) {
    return shadow_map(res,sub,type,high,size,false);
}
// So với đích thật vì DISCARD có thể đổi vùng nhớ giữa hai lần Map.
static void buffer_put(Shadow *s) {
    size_t saved = 0;
    for (size_t at = 0; at < s->size; ) {
        size_t n = s->size-at < 64 ? s->size-at : 64;
        u8 *dst = s->high+at, *src = s->low+at;
        if (!memcmp(dst,src,n)) saved += n;
        else {
            size_t i = 0;
            while (i < n) {
                size_t start = i;
                while (i < n && dst[i] != src[i]) ++i;
                if (i > start) memcpy(dst+start,src+start,i-start);
                while (i < n && dst[i] == src[i]) { ++i; ++saved; }
            }
        }
        at += n;
    }
    opt_count(OPT_WOW_BUFFER,saved);
}
void wow_shadow_put(u64 res, u32 sub) {
    pthread_mutex_lock(&shadow_mu);
    for (Shadow *s = shadows; s; s = s->next) if (s->res == res && s->sub == sub && s->high) {
        if (s->type != MAP_READ) {
            if (s->partial) buffer_put(s);
            else memcpy(s->high, s->low, s->size);
        }
        s->high = NULL;
        break;
    }
    pthread_mutex_unlock(&shadow_mu);
}
void wow_shadow_flush(u64 res, u32 at, u32 n) { // chép một đoạn trong lúc vẫn còn Map
    pthread_mutex_lock(&shadow_mu);
    for (Shadow *s = shadows; s; s = s->next) if (s->res == res && s->high) { if (at <= s->size) memcpy(s->high + at, s->low + at, n < s->size - at ? n : s->size - at); break; }
    pthread_mutex_unlock(&shadow_mu);
}
static bool block_fmt(u32 f) { return (f >= 70 && f <= 84) || (f >= 94 && f <= 99); }
// Cỡ vùng Map của một tài nguyên. slot: vị trí của GetDesc trong bảng hàm
static size_t map_size(Cpu *c, u64 res, u32 sub, int slot, u32 row, u32 slice, bool *buffer) {
    _Alignas(16) u32 d[16] = { 0 }, kind = 0;
    vcall(c, res, 7, 2, (u64[]){ res, (u64)&kind }); vcall(c, res, slot, 2, (u64[]){ res, (u64)d });
    if (buffer) *buffer = kind == 1;
    if (kind == 1) return d[0];
    if (kind == 2) return row;
    u32 mips = kind == 3 ? d[2] : d[3], l = mips ? sub % mips : 0, h = d[1] >> l, z = kind == 4 ? d[2] >> l : 1;
    if (!h) h = 1;
    if (!z) z = 1;
    if (block_fmt(d[4])) h = (h + 3) / 4;
    return z > 1 ? (size_t)slice * (z - 1) + (size_t)row * h : (size_t)row * h;
}
static bool high_of(u32 v, u64 *at) { *at = v; return v && wow_untoken(v, at) && *at >> 31; }
void wow_hook_before(Cpu *c, char h, u32 *a) {
    (void)c;
    if (h == 'm') wow_shadow_put(wow_ptr64(a[1]), a[2]);
    if (h == 't') wow_shadow_put(wow_ptr64(a[0]), a[1]);
    if (h == 'n') { u64 o = wow_ptr64(a[0]); wow_shadow_put(o, 0); }
}
u64 wow_hook_after(Cpu *c, char h, u32 *a, u64 r) {
    u64 at;
    if ((i32)r < 0) return r;
    if (h == 'M' && a[5]) { u32 *o = PTR(u32, a[5]); u64 res = wow_ptr64(a[1]); if (high_of(o[0], &at)) {
        bool buffer;
        size_t size = map_size(c,res,a[2],10,o[1],o[2],&buffer);
        o[0] = shadow_map(res,a[2],a[3],at,size,buffer);
    } }
    if (h == 'B' && a[3]) { u32 *o = PTR(u32, a[3]); u64 res = wow_ptr64(a[0]); if (high_of(o[0], &at)) o[0] = shadow_map(res, 0, a[1], at, map_size(c, res, 0, 12, 0, 0, NULL), true); }
    if (h == 'T' && a[4]) { u32 *o = PTR(u32, a[4]); u64 res = wow_ptr64(a[0]); u32 kind = 0; vcall(c, res, 7, 2, (u64[]){ res, (u64)&kind });
        if (kind == 2) {
            if (high_of(*o, &at)) {
                u32 d[8] = { 0 };
                vcall(c, res, 12, 2, (u64[]){ res, (u64)d });
                const DxFmt *fmt = dx_format(d[3]);
                u32 level = d[1] ? a[1] % d[1] : 0;
                u32 width = level < 32 ? d[0] >> level : 0;
                // Texture1D không trả RowPitch. Chỉ chép đúng một hàng của mức mip.
                if (!fmt) {
                    vcall(c, res, 11, 2, (u64[]){ res, a[1] });
                    log_api("Map Texture1D: định dạng lạ");
                    *o = 0;
                    return DXGI_ERROR_UNSUPPORTED;
                }
                *o = wow_shadow_get(res, a[1], a[2], at, dx_row_pitch(fmt, width ? width : 1));
            }
        }
        else if (high_of(o[0], &at)) o[0] = wow_shadow_get(res, a[1], a[2], at, map_size(c, res, a[1], 12, o[1], kind == 4 ? o[2] : 0, NULL)); }
    if (h == 'S' && a[1]) { u32 *o = PTR(u32, a[1]); u64 s = wow_ptr64(a[0]); u32 d[8] = { 0 }; if (high_of(o[1], &at)) { vcall(c, s, 8, 2, (u64[]){ s, (u64)d }); o[1] = wow_shadow_get(s, 0, a[2] & 1 && !(a[2] & 2) ? MAP_READ : MAP_READWRITE, at, (size_t)o[0] * d[1]); } }
    return r;
}
// Hàm mà lớp này gọi thay hẳn. false: đi đường chung
bool wow_hook_instead(Cpu *c, char h, const char *name, int slot, u32 *a, u64 *out) {
    u64 o = wow_ptr64(a[0]);
    if (h <= '9') return wow12_hook(c, h, slot, a, out);
    if (h == 'V') { // XAUDIO2FX_VOLUMEMETER_LEVELS { đỉnh *, mức *, số kênh }: 12 byte ở đây, 20 byte trong engine. Hiệu ứng khác không có con trỏ
        if (a[3] != 12 || !a[2]) return false;
        u8 t[20]; u32 *q = PTR(u32, a[2]); u64 v[2] = { q[0], q[1] }; memcpy(t, v, 16); memcpy(t + 16, q + 2, 4);
        u64 r = vcall(c, o, slot, 4, (u64[]){ o, a[1], (u64)t, 20 });
        if ((i32)r < 0) return false; // hiệu ứng 12 byte khác
        *out = r;
        return true;
    }
    if (h == 'p') { // SetPrivateData với D3DSPD_IUNKNOWN: 4 byte dữ liệu là chính con trỏ đối tượng
        if (!(a[4] & 1) || a[3] != 4) return false;
        *out = vcall(c, o, slot, 5, (u64[]){ o, a[1], wow_obj64(a[2], wow_iface_named("IUnknown")), 8, a[4] });
        return true;
    }
    if (h == 'P') { // GetPrivateData: thứ đã cất có thể là một con trỏ 8 byte của engine
        bool nine = !strncmp(name, "IDirect3D", 9); u32 data = a[nine ? 2 : 3], *size = PTR(u32, a[nine ? 3 : 2]), n = 0;
        if (!size) return false;
        u64 q[4] = { o, a[1], nine ? 0 : (u64)&n, nine ? (u64)&n : 0 };
        *out = vcall(c, o, slot, 4, q);
        if ((i32)*out < 0) { *size = n; return true; }
        u8 *t = calloc(1, n + 16u); u64 v = 0; u32 low;
        if (!t) return false;
        if (n == 8 || data) { q[nine ? 2 : 3] = (u64)t; *out = vcall(c, o, slot, 4, q); memcpy(&v, t, 8); }
        extern bool wow_real_known(u64); extern u32 wow_wrap_named(u64, const char *);
        bool rev = n == 8 && wow_is_rev(v), ours = n == 8 && !rev && v >> 16 && !(v & 7) && wow_real_known(v); // đối tượng của engine: bản đại diện của nó
        if (ours) { low = wow_wrap_named(v, "IUnknown"); memcpy(t, &low, 4); n = 4; if (!data || *size < 4) com_call((void *)v, 2, 0, NULL); }
        if (rev) { low = wow_ptr32(v); memcpy(t, &low, 4); n = 4; if (!data || *size < 4) com_call((void *)v, 2, 0, NULL); }
        if (data && *size < n) *out = nine ? 0x88760867u : 0x887A0003u;
        else if (data) memcpy(PTR(void, data), t, n);
        *size = n; free(t);
        return true;
    }
    if (h == 'F' && a[1]) { // DIDATAFORMAT, mỗi mục DIOBJECTDATAFORMAT có con trỏ GUID đứng đầu
        const u32 *f = PTR(u32, a[1]); u32 n = f[4];
        if (n > 4096) return false;
        struct { u32 size, osize, flags, data, n, pad; u64 at; } g = { 32, 24, f[2], f[3], n, 0, 0 };
        struct Obj { u64 guid; u32 off, type, flags, pad; } *v = calloc(n + 1u, sizeof *v);
        if (!v) return false;
        for (u32 k = 0; k < n; k++) { const u32 *q = PTR(u32, f[5]) + 4 * k; v[k] = (struct Obj){ q[0], q[1], q[2], q[3], 0 }; }
        g.at = (u64)v; *out = vcall(c, o, slot, 2, (u64[]){ o, (u64)&g }); free(v);
        return true;
    }
    if (h == 'G') { // DIDEVICEOBJECTDATA: 16 byte ở đời 3, 20 byte ở đây, 24 byte trong engine
        u32 cb = a[1], n = a[3] ? *PTR(u32, a[3]) : 0; u8 *v = NULL;
        if ((cb != 20 && cb != 16) || !a[3]) return false;
        if (a[2]) { if (n > 65536) n = *PTR(u32, a[3]) = 65536; v = calloc(n + 1u, 24); if (!v) return false; }
        *out = vcall(c, o, slot, 5, (u64[]){ o, 24, (u64)v, a[3], a[4] });
        if (v && (i32)*out >= 0) for (u32 k = 0; k < *PTR(u32, a[3]) && k < n; k++) memcpy(PTR(u8, a[2]) + cb * k, v + 24 * k, 16), cb == 20 ? (void)memcpy(PTR(u8, a[2]) + cb * k + 16, v + 24 * k + 16, 4) : (void)0;
        free(v);
        return true;
    }
    return false;
}

// ---- struct của XAudio2 và X3DAudio xếp sát từng byte ----
void *wow_sends(u32 at, u32 iface) { // XAUDIO2_VOICE_SENDS { số, * { cờ, voice } }
    u32 n = PTR(u32, at)[0], *q = PTR(u32, PTR(u32, at)[1]);
    if (n > 256) n = 256;
    u8 *t = malloc(16 + 12 * (size_t)n); u64 v = (u64)t + 16;
    if (!t) die("hết bộ nhớ");
    memcpy(t, &n, 4); memcpy(t + 4, &v, 8);
    for (u32 k = 0; k < n; k++) { u64 o = wow_obj64(q[2 * k + 1], iface); memcpy(t + 16 + 12 * k, &q[2 * k], 4); memcpy(t + 20 + 12 * k, &o, 8); }
    return t;
}
void *wow_chain(u32 at, u32 iface) { // XAUDIO2_EFFECT_CHAIN { số, * { hiệu ứng, bật, số kênh } }
    u32 n = PTR(u32, at)[0], *q = PTR(u32, PTR(u32, at)[1]);
    if (n > 256) n = 256;
    u8 *t = malloc(16 + 16 * (size_t)n); u64 v = (u64)t + 16;
    if (!t) die("hết bộ nhớ");
    memcpy(t, &n, 4); memcpy(t + 4, &v, 8);
    for (u32 k = 0; k < n; k++) { u64 o = wow_obj64(q[3 * k], iface); memcpy(t + 16 + 16 * k, &o, 8); memcpy(t + 24 + 16 * k, &q[3 * k + 1], 8); }
    return t;
}
static u64 curve64(u32 at, u8 *t) { if (!at) return 0; u64 p = PTR(u32, at)[0]; memcpy(t, &p, 8); memcpy(t + 8, PTR(u8, at) + 4, 4); return (u64)t; }
// MFTEnumEx, MFTEnum2: mảng IMFActivate do engine cấp có ô 8 byte, mã 32 bit cần ô 4 byte trỏ tới bản đại diện
u32 wow_wrap_named(u64 real, const char *iface);
static bool mft_list(Cpu *c, const char *name, u32 *a, u64 *out) { // a: GUID theo giá trị (4 ô), cờ, vào, ra, [thuộc tính], *mảng, *số
    const bool two = name[7] == '2'; const u32 *q = a + (two ? 8 : 7);
    const u64 fn = api_address("mfplat", name), take = api_address("ole32", "CoTaskMemAlloc"), drop = api_address("ole32", "CoTaskMemFree");
    if (!fn || !take || !drop || !q[0] || !q[1]) return false;
    u64 *l = NULL; u32 n = 0; u64 v[7] = { (u64)a, a[4], a[5], a[6] }; int k = 4;
    if (two) v[k++] = wow_obj64(a[7], wow_iface_named("IMFAttributes"));
    v[k++] = (u64)&l; v[k++] = (u64)&n;
    *out = wow_engine_at(c, fn, k, v);
    *PTR(u32, q[0]) = 0; *PTR(u32, q[1]) = n;
    if (!l) return true;
    const u64 low = wow_engine_at(c, take, 1, (u64[]){ 4 * (u64)n });
    for (u32 i = 0; low && i < n; i++) ((u32 *)low)[i] = wow_wrap_named(l[i], "IMFActivate");
    wow_engine_at(c, drop, 1, (u64[]){ (u64)l });
    *PTR(u32, q[0]) = wow_ptr32(low);
    if (!low) *out = 0x8007000Eu;
    return true;
}
bool wow_s_MFTEnumEx(Cpu *c, u32 *a, u64 *out) { return mft_list(c, "MFTEnumEx", a, out); }
bool wow_s_MFTEnum2(Cpu *c, u32 *a, u64 *out) { return mft_list(c, "MFTEnum2", a, out); }
bool wow_s_X3DAudioCalculate(Cpu *c, u32 *a, u64 *out) {
    u64 fn = api_address("x3daudio1_7", "X3DAudioCalculate");
    if (!fn || !a[1] || !a[2] || !a[4]) return false;
    u8 l[56], e[128], d[64], cv[5][12]; const u8 *l3 = PTR(u8, a[1]), *e3 = PTR(u8, a[2]); u8 *d3 = PTR(u8, a[4]); u64 v;
    memcpy(l, l3, 48); v = *PTR(u32, a[1] + 48); memcpy(l + 48, &v, 8);
    v = *PTR(u32, a[2]); memcpy(e, &v, 8); memcpy(e + 8, e3 + 4, 64); v = *PTR(u32, a[2] + 68); memcpy(e + 72, &v, 8);
    for (int k = 0; k < 5; k++) { v = curve64(*PTR(u32, a[2] + 72 + 4 * (u32)k), cv[k]); memcpy(e + 80 + 8 * k, &v, 8); }
    memcpy(e + 120, e3 + 92, 8);
    v = *PTR(u32, a[4]); memcpy(d, &v, 8); v = *PTR(u32, a[4] + 4); memcpy(d + 8, &v, 8); memcpy(d + 16, d3 + 8, 40);
    *out = wow_engine_at(c, fn, 5, (u64[]){ a[0], (u64)l, (u64)e, a[3], (u64)d });
    memcpy(d3 + 8, d + 16, 40);
    return true;
}
