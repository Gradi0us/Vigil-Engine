// Tài nguyên của EXE và DLL 32 bit (icon, hộp thoại, chuỗi, menu), danh sách SLIST, và vài hàm có struct xếp khác hẳn.
#include "nt_wow.h"
#define PTR(T, v) ((T *)(u64)(v))
#define S(n) bool wow_r_##n(__attribute__((unused)) Cpu *c, u32 *a, u64 *out); bool wow_r_##n(__attribute__((unused)) Cpu *c, u32 *a, u64 *out)
#define RET(v) do { *out = (u64)(v); return true; } while (0)
typedef struct { const u8 *root; u32 bytes, base, size; } Tree;

static Mod32 *mod_of(u64 h) { h &= ~3ull; return !h ? wow_modules : h >> 31 ? NULL : wow_module_at((u32)h); }
static bool tree_of(const Mod32 *m, Tree *t) {
    const u8 *b = PTR(u8, m->base), *pe = b + *(const u32 *)(const void *)(b + 0x3c); u32 d[2];
    if (*(const u32 *)(const void *)(pe + 0x74) < 3) return false;
    memcpy(d, pe + 0x88, 8);
    if (!d[0] || d[0] >= m->size || d[1] > m->size - d[0] || d[1] < 16) return false;
    *t = (Tree){ b + d[0], d[1], m->base, m->size };
    return true;
}
static u16 low_ch(u16 ch) { return ch >= 'A' && ch <= 'Z' ? ch + 32 : ch; }
static bool entry(const Tree *t, u32 dir, u64 key, bool any, u32 *next) { // key dưới 65536 là số, không thì là chuỗi UTF-16
    if (dir > t->bytes - 16) return false;
    const u16 *h = (const u16 *)(const void *)(t->root + dir), *k = PTR(const u16, key); u32 n = (u32)h[6] + h[7];
    if (n > (t->bytes - dir - 16) / 8) return false;
    const u32 *e = (const u32 *)(const void *)(t->root + dir + 16);
    for (u32 i = 0; i < n; i++, e += 2) {
        bool ok = any;
        if (!ok && e[0] >> 31 && key >= 0x10000) {
            u32 at = e[0] & 0x7fffffff, len = (u32)wlen(k);
            if (at > t->bytes - 2) continue;
            const u16 *s = (const u16 *)(const void *)(t->root + at);
            ok = s[0] == len && 2 * len + 2 <= t->bytes - at;
            for (u32 j = 0; ok && j < len; j++) ok = low_ch(s[1 + j]) == low_ch(k[j]);
        } else if (!ok) ok = key < 0x10000 && e[0] == (u32)key;
        if (ok) { *next = e[1]; return true; }
    }
    return false;
}
static u32 leaf(const Tree *t, u64 type, u64 name, u64 lang) { // RVA của mục dữ liệu (HRSRC trừ đi gốc module), 0 nếu không có
    u32 at;
    if (!entry(t, 0, type, false, &at) || !entry(t, at & 0x7fffffff, name, false, &at)) return 0;
    if (at >> 31) { u32 d = at & 0x7fffffff; if (!(lang && entry(t, d, lang, false, &at)) && !entry(t, d, 0, true, &at)) return 0; }
    return at <= t->bytes - 16 ? (u32)((u64)t->root - t->base) + at : 0;
}
bool wow_resource(u64 inst, u32 type, u64 name, u32 *size, const u8 **out);
bool wow_resource(u64 inst, u32 type, u64 name, u32 *size, const u8 **out) { // nt_img.c hỏi: icon, con trỏ, ảnh, hộp thoại, chuỗi, menu, phím tắt. false: không phải module 32 bit
    Mod32 *m = mod_of(inst); Tree t; *out = NULL;
    if (!m) return false;
    u32 at = tree_of(m, &t) ? leaf(&t, type, name, 0) : 0, d[2];
    if (!at) return true;
    memcpy(d, PTR(u8, m->base + at), 8);
    if (d[0] < m->size && d[1] <= m->size - d[0]) { *size = d[1]; *out = PTR(u8, m->base + d[0]); }
    return true;
}
static u64 key_of(u32 v, bool w, u16 *buf) { // số, "#123" hay chuỗi
    if (v < 0x10000) return v;
    if (w) { u32 n = (u32)wlen(PTR(u16, v)); if (n > 255) n = 255; memcpy(buf, PTR(u16, v), 2 * n); buf[n] = 0; }
    else a2w(PTR(char, v), -1, buf, 256);
    if (buf[0] != '#') return (u64)buf;
    u32 k = 0; for (u16 *s = buf + 1; *s >= '0' && *s <= '9'; s++) k = k * 10 + *s - '0';
    return k & 0xffff;
}
static bool find(Cpu *c, u32 h, u32 type, u32 name, u32 lang, bool w, u64 *out) {
    Mod32 *m = mod_of(h); Tree t; u16 a[256], b[256];
    if (!m) return false;
    if (!tree_of(m, &t)) { set_err(c, 1812); RET(0); }
    u64 kt = key_of(type, w, a), kn = key_of(name, w, b); u32 at = leaf(&t, kt, kn, lang), skip;
    if (!at) { set_err(c, entry(&t, 0, kt, false, &skip) ? 1814 : 1813); RET(0); }
    RET(m->base + at);
}
S(FindResourceA) { return find(c, a[0], a[2], a[1], 0, false, out); }
S(FindResourceW) { return find(c, a[0], a[2], a[1], 0, true, out); }
S(FindResourceExA) { return find(c, a[0], a[1], a[2], a[3] & 0xffff, false, out); }
S(FindResourceExW) { return find(c, a[0], a[1], a[2], a[3] & 0xffff, true, out); }
S(LoadResource) { Mod32 *m = mod_of(a[0]); if (!m) return false; if (a[1] - m->base >= m->size - 16) { set_err(c, 1812); RET(0); } u32 d = *PTR(u32, a[1]); RET(d < m->size ? m->base + d : 0); }
S(SizeofResource) { Mod32 *m = mod_of(a[0]); if (!m) return false; RET(a[1] - m->base < m->size - 16 ? PTR(u32, a[1])[1] : 0); }
S(LockResource) { RET(a[0]); }
static bool names(Cpu *c, u32 *a, bool w, u64 *out) { // (module, loại, hàm, lParam)
    Mod32 *m = mod_of(a[0]); Tree t; u16 b[256]; u32 at;
    if (!m) return false;
    if (!tree_of(m, &t) || !entry(&t, 0, key_of(a[1], w, b), false, &at)) { set_err(c, 1813); RET(0); }
    at &= 0x7fffffff;
    if (at > t.bytes - 16) RET(0);
    const u16 *h = (const u16 *)(const void *)(t.root + at); const u32 *e = (const u32 *)(const void *)(t.root + at + 16); u32 n = (u32)h[6] + h[7], ok = 1;
    if (n > (t.bytes - at - 16) / 8) RET(0);
    for (u32 k = 0; k < n && ok; k++, e += 2) {
        u32 v = e[0]; void *low = NULL;
        if (v >> 31) {
            u32 s = v & 0x7fffffff; if (s > t.bytes - 2) break;
            const u16 *q = (const u16 *)(const void *)(t.root + s); u32 len = q[0]; if (2 * len + 2 > t.bytes - s) break;
            low = wow_calloc(3 * len + 2, 2); if (!low) break;
            if (w) memcpy(low, q + 1, 2 * len); else w2a(q + 1, (i64)len, low, 3 * len + 1);
            v = (u32)(u64)low;
        }
        ok = (u32)wow_call(c, a[2], 4, (u64[]){ a[0], a[1], v, a[3] });
        wow_free(low);
    }
    RET(ok != 0);
}
S(EnumResourceNamesA) { return names(c, a, false, out); }
S(EnumResourceNamesW) { return names(c, a, true, out); }

// SLIST_HEADER của i386: 8 byte { con trỏ đầu, độ sâu 16 bit, số thứ tự 16 bit }, đổi bằng một lần so và thay 8 byte
S(SListInit) { *PTR(u64, a[0]) = 0; RET(0); }
S(SListPush) {
    u64 *h = PTR(u64, a[0]), v = __atomic_load_n(h, __ATOMIC_ACQUIRE), x;
    do { *PTR(u32, a[1]) = (u32)v; x = a[1] | (u64)(u16)((v >> 32) + 1) << 32 | (u64)(u16)((v >> 48) + 1) << 48; } while (!__atomic_compare_exchange_n(h, &v, x, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE));
    RET((u32)v);
}
S(SListPop) {
    u64 *h = PTR(u64, a[0]), v = __atomic_load_n(h, __ATOMIC_ACQUIRE), x;
    do { if (!(u32)v) RET(0); x = *PTR(u32, (u32)v) | (u64)(u16)((v >> 32) - 1) << 32 | (v >> 48) << 48; } while (!__atomic_compare_exchange_n(h, &v, x, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE));
    RET((u32)v);
}
S(SListFlush) { u64 *h = PTR(u64, a[0]), v = __atomic_load_n(h, __ATOMIC_ACQUIRE); while (!__atomic_compare_exchange_n(h, &v, v >> 48 << 48, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {} RET((u32)v); }
S(SListDepth) { RET((u16)(__atomic_load_n(PTR(u64, a[0]), __ATOMIC_ACQUIRE) >> 32)); }

S(WSAStartup) { // WSADATA: 32 bit để hai chuỗi trước, 64 bit để số và con trỏ trước
    u8 t[512] = { 0 }; u64 fn = api_address("ws2_32", "WSAStartup"); u8 *o = PTR(u8, a[1]);
    if (!fn || !o) return false;
    u64 r = wow_engine_at(c, fn, 2, (u64[]){ a[0], (u64)t });
    memset(o, 0, 400); memcpy(o, t, 4); memcpy(o + 4, t + 16, 257 + 129); memcpy(o + 390, t + 4, 4);
    RET(r);
}
// addrinfo và hostent là danh sách có con trỏ: chép cả xuống vùng thấp
typedef struct { i32 flags, family, type, proto; u64 len, name, addr, next; } Info64; typedef struct { i32 flags, family, type, proto; u32 len, name, addr, next; } Info32;
static bool lookup(Cpu *c, const char *fname, bool w, u32 *a, u64 *out) {
    u64 fn = api_address("ws2_32", fname), done = api_address("ws2_32", w ? "FreeAddrInfoW" : "freeaddrinfo"), list = 0; Info64 h = { 0 }; const Info32 *q = PTR(Info32, a[2]);
    if (!fn || !done || !a[3]) return false;
    if (q) memcpy(&h, q, 16);
    u32 *put = PTR(u32, a[3]); *put = 0;
    u32 r = (u32)wow_engine_at(c, fn, 4, (u64[]){ a[0], a[1], q ? (u64)&h : 0, (u64)&list });
    if (!r) {
        for (Info64 *p = PTR(Info64, list); p; p = PTR(Info64, p->next)) { // một khối cho mỗi mục: struct, địa chỉ, tên
            size_t name = !p->name ? 0 : w ? 2 * (wlen(PTR(u16, p->name)) + 1) : strlen(PTR(char, p->name)) + 1;
            Info32 *o = wow_calloc(1, sizeof *o + p->len + name + 8); if (!o) break;
            memcpy(o, p, 16); o->len = (u32)p->len; if (p->addr) { o->addr = (u32)(u64)(o + 1); memcpy(o + 1, PTR(void, p->addr), p->len); }
            if (name) { u8 *t = (u8 *)(o + 1) + ((p->len + 3) & ~3ull); memcpy(t, PTR(void, p->name), name); o->name = (u32)(u64)t; }
            *put = (u32)(u64)o; put = &o->next;
        }
        wow_engine_at(c, done, 1, &list);
    }
    RET(r);
}
S(getaddrinfo) { return lookup(c, "getaddrinfo", false, a, out); }
S(GetAddrInfoW) { return lookup(c, "GetAddrInfoW", true, a, out); }
S(freeaddrinfo) { for (u32 p = a[0], n; p; p = n) { n = PTR(Info32, p)->next; wow_free(PTR(void, p)); } RET(0); }
// ADDRINFOEX có thêm blob, kích thước và GUID trước liên kết kế tiếp.
// Bộ phân giải đồng bộ của engine chỉ trả địa chỉ và tên chuẩn.
typedef struct { i32 flags,family,type,proto; u64 len,name,addr,blob,bloblen,provider,next; } Ex64;
typedef struct { i32 flags,family,type,proto; u32 len,name,addr,blob,bloblen,provider,next; } Ex32;
static void free_ex32(u32 at) {
    while (at) {
        Ex32 *p=PTR(Ex32,at);
        at=p->next;
        wow_free(p);
    }
}
static bool lookup_ex(Cpu *c,bool wide,u32 *a,u64 *out) {
    u64 fn=api_address("ws2_32",wide?"GetAddrInfoExW":"GetAddrInfoExA");
    u64 done=api_address("ws2_32","FreeAddrInfoExW"),list=0;
    if (!fn || !done || !a[5]) return false;
    Ex64 hint={0};
    if (a[4]) memcpy(&hint,PTR(void,a[4]),16);
    u32 *head=PTR(u32,a[5]),*tail=head;
    *head=0;
    if (a[9]) *PTR(u32,a[9])=0;
    u64 args[]={a[0],a[1],a[2],a[3],a[4]?(u64)&hint:0,(u64)&list,a[6],0,0,0};
    u32 err=wow_engine_at(c,fn,10,args);
    for (Ex64 *p=PTR(Ex64,list); !err && p; p=PTR(Ex64,p->next)) {
        size_t name=!p->name?0:wide?2*(wlen(PTR(u16,p->name))+1):strlen(PTR(char,p->name))+1;
        size_t room=(p->len+3)&~3ull;
        Ex32 *o=wow_calloc(1,sizeof *o+room+name);
        if (!o) {
            free_ex32(*head); *head=0; err=8; set_err(c,err); break;
        }
        memcpy(o,p,16); o->len=(u32)p->len;
        if (p->addr) { o->addr=(u32)(u64)(o+1); memcpy(o+1,PTR(void,p->addr),p->len); }
        if (name) {
            u8 *dest=(u8*)(o+1)+room;
            memcpy(dest,PTR(void,p->name),name); o->name=(u32)(u64)dest;
        }
        *tail=(u32)(u64)o; tail=&o->next;
    }
    if (list) wow_engine_at(c,done,1,&list);
    RET(err);
}
S(GetAddrInfoExA) { return lookup_ex(c,false,a,out); }
S(GetAddrInfoExW) { return lookup_ex(c,true,a,out); }
S(FreeAddrInfoEx) { free_ex32(a[0]); RET(0); }

static bool host_of(Cpu *c, const char *fname, int n, const u64 *v, u64 *out) {
    u64 fn = api_address("ws2_32", fname), r = fn ? wow_engine_at(c, fn, n, v) : 0; static __thread u8 *keep;
    if (!fn) return false;
    if (!r) RET(0);
    struct Host { u64 name, alias; i16 type, len; u64 list; } *h = PTR(struct Host, r); struct { u32 name, alias; i16 type, len; u32 list; } o = { .type = h->type, .len = h->len };
    if (!keep && !(keep = wow_malloc(4096))) RET(0);
    u32 *list = (u32 *)(void *)(keep + 16), k = 0; u8 *t = keep + 256; // tối đa 31 địa chỉ
    for (const u64 *p = PTR(u64, h->list); p && p[k] && k < 31; k++) { memcpy(t, PTR(void, p[k]), (size_t)h->len); list[k] = (u32)(u64)t; t += 16; }
    list[k] = 0; list[k + 1] = 0; o.list = (u32)(u64)list; o.alias = (u32)(u64)&list[k + 1];
    snprintf((char *)t, 256, "%s", PTR(char, h->name)); o.name = (u32)(u64)t; memcpy(keep, &o, 16);
    RET((u32)(u64)keep);
}
S(gethostbyname) { return host_of(c, "gethostbyname", 1, (u64[]){ a[0] }, out); }
S(gethostbyaddr) { return host_of(c, "gethostbyaddr", 3, (u64[]){ a[0], a[1], a[2] }, out); }
S(WSAPoll) { // WSAPOLLFD: 8 byte ở đây, 16 byte trong engine
    u64 fn = api_address("ws2_32", "WSAPoll"); u32 n = a[1]; struct { u64 fd; i16 ev, rev; u32 pad; } *t = n && n <= 65536 ? calloc(n, 16) : NULL; struct { u32 fd; i16 ev, rev; } *q = PTR(void, a[0]);
    if (!fn || !t || !q) { free(t); return false; }
    for (u32 k = 0; k < n; k++) { t[k].fd = q[k].fd; t[k].ev = q[k].ev; }
    u64 r = wow_engine_at(c, fn, 3, (u64[]){ (u64)t, n, a[2] });
    for (u32 k = 0; k < n; k++) q[k].rev = t[k].rev;
    free(t);
    RET(r);
}
S(QueuedEx) { // OVERLAPPED_ENTRY { khoá, OVERLAPPED *, trạng thái, số byte }: 16 byte ở đây, 32 byte trong engine
    u64 fn = api_address("kernel32", "GetQueuedCompletionStatusEx"); u32 n = a[2] > 4096 ? 4096 : a[2], *o = PTR(u32, a[1]); struct { u64 key, over, st; u32 n, pad; } *t = calloc(n + 1u, 32);
    if (!fn || !t) { free(t); return false; }
    u64 r = wow_engine_at(c, fn, 6, (u64[]){ wow_ptr64(a[0]), (u64)t, n, a[3], a[4], a[5] });
    if ((u32)r) for (u32 k = 0; k < *PTR(u32, a[3]) && k < n; k++) { o[4 * k] = (u32)t[k].key; o[4 * k + 1] = wow_ptr32(t[k].over); o[4 * k + 2] = (u32)t[k].st; o[4 * k + 3] = t[k].n; }
    free(t);
    RET(r);
}
