// Vulkan cho chương trình 32 bit. Struct của Vulkan có con trỏ, size_t và đối tượng điều phối dài 4 byte ở bên 32 bit, 8 byte ở driver;
// bảng bố cục và tham số nằm trong nt_vk32_gen.h (tools/vksinh.py sinh từ vk.xml). Tệp này chỉ có bộ đổi chung và vài lệnh đặc biệt.
#include "nt_wow.h"
#include "nt_vk32_gen.h"
#define LEN(a) (sizeof(a) / sizeof *(a))
#define PTR(T, v) ((T *)(u64)(v))
enum { LEN_ONE, LEN_FIELD, LEN_DEREF, LEN_VIA = 4, OUT = 128 };

// ==== vùng nhớ tạm của một lần gọi ====
typedef struct Block { struct Block *next; } Block;
typedef struct { u8 *at; size_t left; Block *more; u8 first[8192]; } Room;
static void *room_get(Room *r, size_t n) {
    n = (n + 15) & ~15ul;
    if (n > r->left) { size_t z = n > 65536 ? n : 65536; Block *b = malloc(z + 16); if (!b) die("hết bộ nhớ khi đổi struct Vulkan"); b->next = r->more; r->more = b; r->at = (u8 *)b + 16; r->left = z; }
    void *p = r->at; r->at += n; r->left -= n; return memset(p, 0, n);
}
static void room_free(Room *r) { while (r->more) { Block *b = r->more; r->more = b->next; free(b); } }

static u64 obj_up(u32 v) { u64 x; return v && wow_untoken(v, &x) ? x : v; }
static u32 obj_down(u64 v) { return v >> 31 ? wow_token(v) : (u32)v; }
static const S32 *type_find(u32 t) { size_t lo = 0, hi = LEN(vk32_type); while (lo < hi) { size_t m = (lo + hi) / 2; if (vk32_type[m].type < t) lo = m + 1; else hi = m; } return lo < LEN(vk32_type) && vk32_type[lo].type == t ? &vk32_st[vk32_type[lo].st] : NULL; }
static u32 count_at(const F32 *f, const u8 *s) { u32 v; int how = f->len & 127; if (how == LEN_ONE) return 1; memcpy(&v, s + f->at, 4); return how == LEN_DEREF ? v ? *PTR(u32, v) : 0 : v; }
static u32 rd(const void *p) { u32 v; memcpy(&v, p, 4); return v; }
static void wr(void *p, u64 v) { memcpy(p, &v, 8); }

// ==== struct 32 bit -> struct của driver ====
static void up(Room *r, const S32 *t, const u8 *s, u8 *d);
static void *chain_up(Room *r, u32 at) { // struct lạ thì bỏ: không biết bố cục
    void *first = NULL; u8 *link = NULL;
    while (at) {
        const S32 *t = type_find(rd(PTR(u8, at)));
        if (t) { u8 *n = room_get(r, t->z64); up(r, t, PTR(u8, at), n); if (link) wr(link + 8, (u64)n); else first = n; link = n; }
        else log_api("Vulkan 32 bit: bỏ struct sType %u", rd(PTR(u8, at)));
        at = rd(PTR(u8, at) + 4);
    }
    return first;
}
static void *array_up(Room *r, const S32 *t, const u8 *s, u32 n) { u8 *d = room_get(r, (size_t)t->z64 * n); for (u32 k = 0; k < n; k++) up(r, t, s + k * t->z32, d + (size_t)k * t->z64); return d; }
static void *cells_up(Room *r, int kind, const u32 *s, u32 n) { u64 *d = room_get(r, 8ul * n); for (u32 k = 0; k < n; k++) d[k] = kind == K_PDISP ? obj_up(s[k]) : s[k]; return d; }
static void up(Room *r, const S32 *t, const u8 *s, u8 *d) { // chưa nối pNext: nexts() lo
    for (const F32 *f = vk32_f + t->first, *e = f + t->count; f < e; f++) {
        const u8 *a = s + f->o32; u8 *b = d + f->o64;
        switch (f->kind) {
        case K_COPY: memcpy(b, a, f->n); break;
        case K_SIZE: case K_FN: case K_PTR: for (int k = 0; k < f->n; k++) wr(b + k * 8, rd(a + k * 4)); break;
        case K_DISP: for (int k = 0; k < f->n; k++) wr(b + k * 8, obj_up(rd(a + k * 4))); break;
        case K_NEXT: break;
        case K_STRUCT: { const S32 *q = &vk32_st[f->t]; for (int k = 0; k < f->n; k++) up(r, q, a + k * q->z32, b + k * q->z64); break; }
        default: {
            u32 p = rd(a), n = p >> 16 ? count_at(f, s) : 0; if (!p || !n) { wr(b, p); break; }
            if (f->kind == K_PST) wr(b, (u64)array_up(r, &vk32_st[f->t], PTR(u8, p), n));
            else if (f->kind == K_PPST) { u64 *o = room_get(r, 8ul * n); for (u32 k = 0; k < n; k++) { u32 q = PTR(u32, p)[k]; o[k] = q ? (u64)array_up(r, &vk32_st[f->t], PTR(u8, q), 1) : 0; } wr(b, (u64)o); }
            else wr(b, (u64)cells_up(r, f->kind, PTR(u32, p), n));
            break; }
        }
    }
}
static bool has_next(const S32 *t) { return t->count > 1 && vk32_f[t->first + 1].kind == K_NEXT; }
// Các struct lồng nhau cũng có pNext riêng: đi lại một lượt và nối chuỗi cho từng cái
static void nexts(Room *r, const S32 *t, const u8 *s, u8 *d) {
    for (const F32 *f = vk32_f + t->first, *e = f + t->count; f < e; f++) {
        const u8 *a = s + f->o32; u8 *b = d + f->o64; const S32 *q = &vk32_st[f->t]; u64 at;
        if (f->kind == K_NEXT) { u32 p = rd(a); if (p >> 16) wr(b, (u64)chain_up(r, p)); for (u8 *n = p >> 16 ? *(u8 **)(void *)b : NULL; n; n = *(u8 **)(void *)(n + 8)) { u32 g = p; while (g && rd(PTR(u8, g)) != rd(n)) g = rd(PTR(u8, g) + 4); const S32 *w = type_find(rd(n)); if (!g || !w) continue; S32 tail = *w; tail.first += 2; tail.count -= 2; nexts(r, &tail, PTR(u8, g), n); } } // hai ô đầu (sType, pNext) của mắt xích đã xong
        else if (f->kind == K_STRUCT) for (int k = 0; k < f->n; k++) nexts(r, q, a + k * q->z32, b + k * q->z64);
        else if (f->kind == K_PST && rd(a) >> 16) { u32 n = count_at(f, s); memcpy(&at, b, 8); for (u32 k = 0; k < n; k++) nexts(r, q, PTR(u8, rd(a)) + k * q->z32, PTR(u8, at) + (size_t)k * q->z64); }
        else if (f->kind == K_PPST && rd(a) >> 16) { u32 n = count_at(f, s); memcpy(&at, b, 8); for (u32 k = 0; k < n; k++) if (PTR(u32, rd(a))[k]) nexts(r, q, PTR(u8, PTR(u32, rd(a))[k]), PTR(u8, PTR(u64, at)[k])); }
    }
}
static void full_up(Room *r, const S32 *t, const u8 *s, u8 *d) { up(r, t, s, d); nexts(r, t, s, d); }

// ==== struct của driver -> struct 32 bit: chỉ những ô driver ghi được ====
static void down(const S32 *t, const u8 *d, u8 *s) {
    for (const F32 *f = vk32_f + t->first, *e = f + t->count; f < e; f++) {
        u8 *a = s + f->o32; const u8 *b = d + f->o64; const S32 *q = &vk32_st[f->t]; u64 v;
        switch (f->kind) {
        case K_COPY: memcpy(a, b, f->n); break;
        case K_SIZE: for (int k = 0; k < f->n; k++) memcpy(a + k * 4, b + k * 8, 4); break; // số nhỏ hơn 4 GB
        case K_DISP: for (int k = 0; k < f->n; k++) { memcpy(&v, b + k * 8, 8); u32 o = obj_down(v); memcpy(a + k * 4, &o, 4); } break;
        case K_STRUCT: for (int k = 0; k < f->n; k++) down(q, b + k * q->z64, a + k * q->z32); break;
        case K_NEXT: { memcpy(&v, b, 8); for (u32 g = rd(a); g >> 16; g = rd(PTR(u8, g) + 4)) { const S32 *w = type_find(rd(PTR(u8, g))); u64 n = v; while (n && rd(PTR(u8, n)) != rd(PTR(u8, g))) n = *PTR(u64, n + 8); if (!w || !n) continue; S32 tail = *w; tail.first += 2; tail.count -= 2; if (w->count > 2) down(&tail, PTR(u8, n), PTR(u8, g)); } break; }
        case K_PST: if (f->len & OUT && rd(a) >> 16) { u32 n = count_at(f, s); memcpy(&v, b, 8); for (u32 k = 0; k < n; k++) down(q, PTR(u8, v) + (size_t)k * q->z64, PTR(u8, rd(a)) + k * q->z32); } break;
        case K_PDISP: if (f->len & OUT && rd(a) >> 16) { u32 n = count_at(f, s); memcpy(&v, b, 8); for (u32 k = 0; k < n; k++) PTR(u32, rd(a))[k] = obj_down(PTR(u64, v)[k]); } break;
        default: break;
        }
    }
}

// ==== gọi ====
int vk32_find(const char *name) { size_t lo = 0, hi = LEN(vk32_c); while (lo < hi) { size_t m = (lo + hi) / 2; if (strcmp(vk32_c[m].name, name) < 0) lo = m + 1; else hi = m; } return lo < LEN(vk32_c) && !strcmp(vk32_c[lo].name, name) ? (int)lo + 1 : 0; }
int vk32_bytes(int k) { return vk32_c[k - 1].bytes; }
bool vk32_hidden(const char *ext) { for (size_t k = 0; k < LEN(vk32_hide); k++) if (!strcmp(vk32_hide[k], ext)) return true; return false; }
static u32 arg_count(const A32 *p, const u32 *const *at) { int how = p->len & 127; if (how == LEN_ONE) return 1; u32 v = *at[p->at]; return how == LEN_FIELD ? v : v >> 16 ? how == LEN_DEREF ? *PTR(u32, v) : rd(PTR(u8, v) + p->off) : 0; }
u64 vk32_call(Cpu *c, int id, u32 *a) {
    const C32 *q = &vk32_c[id - 1]; const A32 *p = vk32_a + q->first; u64 v[16] = { 0 }; const u32 *at[16]; u32 had[16] = { 0 }; Room r; r.at = r.first; r.left = sizeof r.first; r.more = NULL; u32 *s = a; u8 keep[4][16];
    for (int k = 0; k < 4; k++) memcpy(keep[k], &c->x[k], 16);
    for (int k = 0; k < q->count; k++) { at[k] = s; s += p[k].kind == K_LONG ? 2 : 1; }
    for (int k = 0; k < q->count; k++) {
        const u32 w = *at[k];
        switch (p[k].kind) {
        case K_LONG: memcpy(&v[k], at[k], 8); break;
        case K_FLOAT: v[k] = w; if (k < 4) { memset(&c->x[k], 0, 16); memcpy(&c->x[k], &w, 4); } break;
        case K_DISP: v[k] = obj_up(w); break;
        case K_NULL: break;
        case K_PDISP: case K_PSIZE: case K_PST: {
            if (!(w >> 16)) { v[k] = w; break; } u32 n = had[k] = arg_count(&p[k], at); if (n > 1u << 20) die("%s: số đếm %u vô lý", q->name, n); if (!n) { v[k] = w; break; }
            if (p[k].kind != K_PST) { v[k] = (u64)(p[k].kind == K_PDISP && p[k].len & OUT ? room_get(&r, 8ul * n) : cells_up(&r, p[k].kind, PTR(u32, w), n)); break; }
            const S32 *t = &vk32_st[p[k].t]; u8 *d = room_get(&r, (size_t)t->z64 * n); if (!(p[k].len & OUT) || has_next(t)) for (u32 j = 0; j < n; j++) full_up(&r, t, PTR(u8, w) + j * t->z32, d + (size_t)j * t->z64); v[k] = (u64)d; break; }
        default: v[k] = w; break;
        }
    }
    u64 pp = 0, *raw = NULL; if (!strncmp(q->name, "vkMapMemory", 11) && v[q->count - 1]) { raw = &pp; v[q->count - 1] = (u64)raw; } // void **: ô 4 byte
    u64 fn = api_address("vulkan-1", q->name); if (!fn) fn = api_address("vkext", q->name); const u64 e = wow_engine_at(c, fn, q->count, v); const bool ok = (i32)e >= 0 || strstr(q->name, "GetPhysical") || strstr(q->name, "Requirements");
    if (raw && !(u32)e) *PTR(u32, *at[q->count - 1]) = (u32)pp;
    for (int k = 0; k < q->count && ok; k++) if (p[k].len & OUT && had[k]) {
        u32 n = arg_count(&p[k], at), w = *at[k]; if (n > had[k]) n = had[k]; const S32 *t = &vk32_st[p[k].t];
        for (u32 j = 0; j < n; j++) if (p[k].kind == K_PST) down(t, (u8 *)v[k] + (size_t)j * t->z64, PTR(u8, w) + j * t->z32); else PTR(u32, w)[j] = p[k].kind == K_PDISP ? obj_down(((u64 *)v[k])[j]) : (u32)((u64 *)v[k])[j];
    }
    for (int k = 0; k < 4; k++) memcpy(&c->x[k], keep[k], 16);
    room_free(&r);
    if (strstr(q->name, "ProcAddr")) { const char *n = PTR(char, *at[1]); return e ? wow_stub_named("vulkan-1", n, e) : 0; }
    return e;
}

// ==== driver báo lỗi vào callback 32 bit ====
static u32 text_low(char **keep, int *n, u64 s) { if (!s) return 0; char *p = wow_strdup(PTR(char, s)); if (p && *n < 40) keep[(*n)++] = p; return (u32)(u64)p; }
u32 vk32_report(Cpu *c, u64 fn, const u64 *a, bool utils) {
    char *keep[40]; int n = 0; u64 v[9]; u32 r;
    if (!utils) { u64 w[9] = { a[0], a[1], (u32)a[2], a[2] >> 32, (u32)a[3], a[4], text_low(keep, &n, a[5]), text_low(keep, &n, a[6]), a[7] }; memcpy(v, w, sizeof v); r = (u32)guest_call(c, fn, 9, v); }
    else { // VkDebugUtilsMessengerCallbackDataEXT; nhãn của hàng đợi và command buffer bỏ qua
        const struct { u32 type; u64 next; u32 flags; u64 id_name; i32 id; u64 text; u32 nq; u64 q; u32 nc; u64 cb; u32 no; u64 obj; } *d = PTR(void, a[2]); const struct { u32 type; u64 next; u32 kind; u64 h, name; } *o = PTR(void, d->obj); u32 no = d->no > 16 ? 16 : d->no;
        struct { u32 type, next, kind, pad; u64 h; u32 name, pad2; } *po = wow_calloc(no + 1, sizeof *po); u32 *m = wow_calloc(1, 48); if (!po || !m) { wow_free(po); wow_free(m); return 0; }
        for (u32 k = 0; k < no; k++) { po[k].type = o[k].type; po[k].kind = o[k].kind; po[k].h = o[k].h; po[k].name = text_low(keep, &n, o[k].name); }
        m[0] = d->type; m[2] = d->flags; m[3] = text_low(keep, &n, d->id_name); m[4] = (u32)d->id; m[5] = text_low(keep, &n, d->text); m[10] = no; m[11] = (u32)(u64)po; r = (u32)guest_call(c, fn, 4, (u64[]){ a[0], a[1], (u64)m, a[3] }); wow_free(po); wow_free(m);
    }
    while (n) wow_free(keep[--n]);
    return r;
}
