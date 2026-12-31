// Phần còn thiếu của các DLL mạng và phương tiện nhỏ. Bảng api_mang2 đứng sau, chỉ có hiệu lực với tên chưa ai viết.
// Thứ điện thoại không có (định tuyến ghi được, ARP, Gopher, quay số, màn hình DDC/CI) trả đúng mã lỗi của Windows khi máy thiếu nó.
#define _GNU_SOURCE
#include "nt_them_mang2.h"
#include <arpa/inet.h>
#include <pthread.h>

#define UNUSED __attribute__((unused))
#define F(n) static u64 f_##n(Cpu *c UNUSED)
static u64 fail(Cpu *c, u32 e) { set_err(c, e); return 0; }
static u64 call(Cpu *c, const char *dll, const char *name, int n, const u64 *a) { u64 f = api_address(dll, name); if (!f) { set_err(c, 127); return 0; } return guest_call(c, f, n, a); }
#define CALL(dll, name, ...) call(c, dll, name, (int)(sizeof((u64[]){ __VA_ARGS__ }) / 8), (u64[]){ __VA_ARGS__ })
static u64 pass(Cpu *c, const char *dll, const char *name, int n) { u64 a[12]; for (int i = 0; i < n; i++) a[i] = arg(c, i); return call(c, dll, name, n, a); }
#define SAME(from, dll, to, n) F(from) { return pass(c, dll, #to, n); }
#define ERR(n, v) F(n) { return v; }              // hàm trả thẳng mã lỗi
#define LAST(n, e) F(n) { return fail(c, e); }    // hàm trả 0 kèm LastError
enum { E_DENIED = 5, E_NOTSUP = 50, E_PARAM = 87, E_SMALL = 122, E_NODATA = 232, E_NF = 1168, E_NOMORE = 259 };

// ======== iphlpapi ========
static u64 from_stack(Cpu *c, const char *fn, int extra) { // AllocateAndGet...FromStack(*bảng, xếp, heap, cờ)
    u32 n = 0, e = 0; void *b = NULL; for (int t = 0; t < 4; t++) { e = extra ? (u32)CALL("iphlpapi", fn, (u64)b, (u64)&n, U32(1), 2, (u64)extra, 0) : (u32)CALL("iphlpapi", fn, (u64)b, (u64)&n, U32(1)); if (e != E_SMALL) break; if (b) CALL("kernel32", "HeapFree", arg(c, 2), 0, (u64)b); b = (void *)CALL("kernel32", "HeapAlloc", arg(c, 2), U32(3), n); if (!b) return 8; }
    if (e && b) { CALL("kernel32", "HeapFree", arg(c, 2), 0, (u64)b); b = NULL; } *P(u64, 0) = (u64)b; return e;
}
F(AllocateAndGetIfTableFromStack) { return from_stack(c, "GetIfTable", 0); } F(AllocateAndGetIpAddrTableFromStack) { return from_stack(c, "GetIpAddrTable", 0); } F(AllocateAndGetIpForwardTableFromStack) { return from_stack(c, "GetIpForwardTable", 0); } F(AllocateAndGetIpNetTableFromStack) { return from_stack(c, "GetIpNetTable", 0); }
F(AllocateAndGetTcpTableFromStack) { return from_stack(c, "GetTcpTable", 0); } F(AllocateAndGetUdpTableFromStack) { return from_stack(c, "GetUdpTable", 0); } F(AllocateAndGetTcpExTableFromStack) { return from_stack(c, "GetExtendedTcpTable", 5); }
ERR(CreateIpNetEntry, E_DENIED) ERR(CreateProxyArpEntry, E_DENIED) ERR(DeleteIpNetEntry, E_DENIED) ERR(DeleteProxyArpEntry, E_DENIED) ERR(SetIfEntry, E_DENIED) ERR(SetIpForwardEntry, E_DENIED) ERR(SetIpNetEntry, E_DENIED) ERR(SetIpStatistics, E_DENIED) ERR(SetIpTTL, E_DENIED) ERR(SetTcpEntry, E_DENIED) ERR(UnenableRouter, E_DENIED) ERR(SetPerTcp6ConnectionEStats, E_DENIED) // cần quyền quản trị mạng, app Android không có
F(GetTcpStatisticsEx) { if (U32(1) != 2 && U32(1) != 23) return E_PARAM; return CALL("iphlpapi", "GetTcpStatistics", arg(c, 0)); } F(GetUdpStatisticsEx) { if (U32(1) != 2 && U32(1) != 23) return E_PARAM; return CALL("iphlpapi", "GetUdpStatistics", arg(c, 0)); } F(GetIpStatisticsEx) { if (U32(1) != 2 && U32(1) != 23) return E_PARAM; return CALL("iphlpapi", "GetIpStatistics", arg(c, 0)); }
F(GetIcmpStatistics) { if (!arg(c, 0)) return E_PARAM; memset(P(void, 0), 0, 104); return 0; } F(GetIcmpStatisticsEx) { if (!arg(c, 0) || (U32(1) != 2 && U32(1) != 23)) return E_PARAM; memset(P(void, 0), 0, 2 * (8 + 256 * 4)); return 0; }
F(GetAnycastIpAddressTable) { if (!arg(c, 1)) return E_PARAM; *P(u64, 1) = 0; return E_NF; } F(GetIpNetTable2) { if (!arg(c, 1)) return E_PARAM; *P(u64, 1) = 0; return E_NF; }
F(GetIfEntry2Ex) { return CALL("iphlpapi", "GetIfEntry2", arg(c, 1)); } F(GetIfTable2Ex) { if (U32(0) > 1) return E_PARAM; return CALL("iphlpapi", "GetIfTable2", arg(c, 1)); }
F(GetUniDirectionalAdapterInfo) { u32 *n = P(u32, 1); if (!n) return E_PARAM; if (!arg(c, 0) || *n < 4) { *n = 8; return E_SMALL; } *P(u32, 0) = 0; return 0; }
F(GetRTTAndHopCount) { return 0; } ERR(GetOwnerModuleFromTcpEntry, E_NF) ERR(GetOwnerModuleFromTcp6Entry, E_NF) ERR(GetPerTcp6ConnectionEStats, E_NF)
static u64 tcp_v2(Cpu *c, u32 af, u32 rec, u32 pid_at) { u32 *n = P(u32, 1), need = 0, e; (void)pid_at; if (!n) return E_PARAM; e = (u32)CALL("iphlpapi", "GetExtendedTcpTable", 0, (u64)&need, U32(2), af, 5, 0); if (e != E_SMALL && e) return e; u8 *t = calloc(1, need + 64), *o = P(u8, 0); need += 64; if ((e = (u32)CALL("iphlpapi", "GetExtendedTcpTable", (u64)t, (u64)&need, U32(2), af, 5, 0))) { free(t); return e; } u32 k = *(u32 *)t, src = af == 2 ? 24 : 56, z = 4 + k * rec; if (!o || *n < z) { *n = z; free(t); return E_SMALL; } *n = z; *(u32 *)o = k; for (u32 i = 0; i < k; i++) { u8 *s = t + 4 + i * src, *d = o + 4 + i * rec; memset(d, 0, rec); if (af == 2) memcpy(d, s, 24); else { memcpy(d, s, 16); memcpy(d + 16, s + 16, 4); memcpy(d + 20, s + 20, 4); memcpy(d + 24, s + 24, 16); memcpy(d + 40, s + 40, 4); memcpy(d + 44, s + 44, 4); memcpy(d + 48, s + 48, 4); memcpy(d + 52, s + 52, 4); } } free(t); return 0; }
F(GetTcpTable2) { return tcp_v2(c, 2, 28, 20); } F(GetTcp6Table2) { return tcp_v2(c, 23, 60, 52); }
F(GetUdp6Table) { u32 *n = P(u32, 1); if (!n) return E_PARAM; return CALL("iphlpapi", "GetExtendedUdpTable", arg(c, 0), arg(c, 1), U32(2), 23, 0, 0); }
F(CreateSortedAddressPairs) {
    if (arg(c, 0) || U32(1)) return E_PARAM; // explicit source lists are reserved
    return net_address_pairs(P(u8, 2), U32(3), P(u64, 5), P(u32, 6));
}
static u64 icmp_replies(Cpu *c, u32 min) { if (!arg(c, 0) || U32(1) < min) return fail(c, E_PARAM); return *P(u32, 0) || min == 40 ? 1 : fail(c, 11010); } F(IcmpParseReplies) { return icmp_replies(c, 40); } F(Icmp6ParseReplies) { return icmp_replies(c, 36); }
F(ParseNetworkString) { // (chữ, loại nhận, *thông tin, *cổng, *độ dài tiền tố)
    char t[256], h[256]; if (!arg(c, 0)) return E_PARAM; w2a(P(u16, 0), -1, t, sizeof t); u32 ty = U32(1); u8 *o = P(u8, 2); u16 port = 0; int pre = 255; snprintf(h, sizeof h, "%s", t); char *sl = strchr(h, '/'), *co; if (sl) { *sl = 0; char *e; pre = (int)strtol(sl + 1, &e, 10); if (*e || e == sl + 1) return E_PARAM; } u8 ip[16]; int f = 0; char *a = h; if (*h == '[') { char *e = strchr(h, ']'); if (!e) return E_PARAM; *e = 0; a = h + 1; if (e[1] == ':') port = (u16)atoi(e + 2); } else if ((co = strchr(h, ':')) && !strchr(co + 1, ':')) { *co = 0; long v = strtol(co + 1, NULL, 10); if (v < 1 || v > 65535) return E_PARAM; port = (u16)v; }
    if (inet_pton(AF_INET, a, ip) == 1) f = 4; else if (inet_pton(AF_INET6, a, ip) == 1) f = 6; bool pfx = pre != 255; if (f && pfx && (pre < 0 || pre > (f == 4 ? 32 : 128))) return E_PARAM; u32 kind = f == 4 ? (pfx ? 4 : port ? 2 : 1) : f == 6 ? (pfx ? 0x20 : port ? 0x10 : 8) : (port ? 0x80 : 0x40); if (!f && (strspn(a, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-._") != strlen(a) || !*a || strspn(a, "0123456789.") == strlen(a))) return E_PARAM; if (!(ty & kind)) return E_PARAM;
    if (o) { memset(o, 0, 528); *(u32 *)o = f == 4 ? 2 : f == 6 ? 3 : 1; if (f == 4) { *(u16 *)(o + 4) = 2; *(u16 *)(o + 6) = htons(port); memcpy(o + 8, ip, 4); } else if (f == 6) { *(u16 *)(o + 4) = 23; *(u16 *)(o + 6) = htons(port); memcpy(o + 12, ip, 16); } else a2w(a, -1, (u16 *)(o + 4), 256); } if (arg(c, 3)) *P(u16, 3) = port; if (arg(c, 4)) *P(u8, 4) = (u8)pre; return 0;
}
// ======== dnsapi ========
static u64 name_valid(const char *s, u32 fmt) { // 0 tên miền, 1 nhãn, 2 máy đầy đủ, 3 nhãn máy, 4 ký tự đại diện, 5 SRV
    size_t n = strlen(s); if (!n) return 123; if (n > 255) return 123; if (!strcmp(s, ".")) return fmt == 0 ? 0 : 123; bool odd = false; int labels = 0; if ((fmt == 1 || fmt == 3) && strchr(s, '.')) return 123;
    for (const char *p = s; *p;) { size_t l = strcspn(p, "."); if (!l || l > 63) return 123; for (size_t i = 0; i < l; i++) { u8 ch = (u8)p[i]; if (ch == '*' && fmt == 4 && !labels && l == 1) continue; if (ch == '_' && !i && fmt == 5) continue; if (ch == ' ' || strchr("{|}~[\\]^':;<=>?@!\"#$%()+/,*&", ch)) return 9560; if (ch == '_' || ch > 127) odd = true; } if ((fmt == 2 || fmt == 3) && strspn(p, "0123456789") == l && !p[l] && fmt == 3) return 9552; labels++; p += l; if (*p) p++; } return odd ? 9556 : 0; // INVALID_NAME_CHAR, NUMERIC_NAME, NON_RFC_NAME
}
F(DnsValidateName_A) { return arg(c, 0) ? name_valid(P(char, 0), U32(1)) : 123; } F(DnsValidateName_W) { char t[800]; if (!arg(c, 0)) return 123; w2a(P(u16, 0), -1, t, sizeof t); return name_valid(t, U32(1)); }
#define f_DnsValidateName_UTF8 f_DnsValidateName_A
F(DnsNameCompare_A) { char a[300], b[300]; snprintf(a, sizeof a, "%s", P(char, 0)); snprintf(b, sizeof b, "%s", P(char, 1)); size_t n = strlen(a), m = strlen(b); if (n > 1 && a[n - 1] == '.') a[n - 1] = 0; if (m > 1 && b[m - 1] == '.') b[m - 1] = 0; return !strcasecmp(a, b); }
F(DnsAcquireContextHandle_A) { if (!arg(c, 2)) return E_PARAM; u32 *h = calloc(1, 16); *h = 0x534E44; *P(u64, 2) = (u64)h; return 0; } F(DnsReleaseContextHandle) { u32 *h = P(u32, 0); if (h && *h == 0x534E44) { *h = 0; free(h); } return 0; }
#define f_DnsAcquireContextHandle_W f_DnsAcquireContextHandle_A
F(DnsFlushResolverCacheEntry_A) { return arg(c, 0) != 0; } F(DnsGetCacheDataTable) { if (arg(c, 0)) *P(u64, 0) = 0; return 0; } // engine không giữ bộ đệm DNS riêng
#define f_DnsFlushResolverCacheEntry_W f_DnsFlushResolverCacheEntry_A
#define f_DnsFlushResolverCacheEntry_UTF8 f_DnsFlushResolverCacheEntry_A
static bool rr_same(const u8 *a, const u8 *b) { u16 n = *(u16 *)(a + 18); return *(u16 *)(a + 16) == *(u16 *)(b + 16) && n == *(u16 *)(b + 18) && !strcasecmp(*(char *const *)(a + 8) ? *(char *const *)(a + 8) : "", *(char *const *)(b + 8) ? *(char *const *)(b + 8) : "") && (*(u16 *)(a + 16) != 1 && *(u16 *)(a + 16) != 28 ? true : !memcmp(a + 32, b + 32, *(u16 *)(a + 16) == 1 ? 4 : 16)); }
F(DnsRecordCompare) { return arg(c, 0) && arg(c, 1) && rr_same(P(u8, 0), P(u8, 1)); } F(DnsRecordSetDetach) { u8 *r = P(u8, 0); if (!r || !*(u64 *)r) return 0; while (*(u64 *)*(u64 *)r) r = (u8 *)*(u64 *)r; u64 last = *(u64 *)r; *(u64 *)r = 0; return last; }
F(DnsRecordSetCompare) { bool same = true; for (u8 *a = P(u8, 0); a; a = *(u8 **)a) { bool hit = false; for (u8 *b = P(u8, 1); b && !hit; b = *(u8 **)b) hit = rr_same(a, b); same &= hit; } for (u8 *b = P(u8, 1); b; b = *(u8 **)b) { bool hit = false; for (u8 *a = P(u8, 0); a && !hit; a = *(u8 **)a) hit = rr_same(a, b); same &= hit; } if (arg(c, 2)) *P(u64, 2) = 0; if (arg(c, 3)) *P(u64, 3) = 0; return same; }
static u64 write_question(Cpu *c, bool wide) { // (vùng, *cỡ, tên, loại, xid, đệ quy)
    char t[300]; u32 *n = P(u32, 1); if (!n || !arg(c, 2)) return fail(c, E_PARAM); if (wide) w2a(P(u16, 2), -1, t, sizeof t); else snprintf(t, sizeof t, "%s", P(char, 2)); size_t l = strlen(t); if (l && t[l - 1] == '.') t[--l] = 0; if (name_valid(t, 0) == 123) return fail(c, 123); u32 need = 12 + (u32)l + 2 + 4; if (!arg(c, 0) || *n < need) { *n = need; return fail(c, E_SMALL); } u8 *o = P(u8, 0); memset(o, 0, 12); *(u16 *)o = U32(4) & 0xffff; o[2] = U32(5) ? 1 : 0; *(u16 *)(o + 4) = 1; u8 *w = o + 12; for (char *p = t; *p;) { size_t k = strcspn(p, "."); *w++ = (u8)k; memcpy(w, p, k); w += k; p += k + (p[k] == '.'); } *w++ = 0; *w++ = (u8)(U32(3) >> 8); *w++ = (u8)U32(3); *w++ = 0; *w++ = 1; *n = need; return 1;
}
F(DnsWriteQuestionToBuffer_W) { return write_question(c, true); } F(DnsWriteQuestionToBuffer_UTF8) { return write_question(c, false); }
// Đọc một thông điệp DNS (phần đầu đã theo thứ tự byte của máy, thân theo thứ tự mạng) thành danh sách DNS_RECORD, mỗi bản ghi một khối
enum { DNS_BAD_PACKET = 9502, DNS_NO_RECORD = 9501, DNS_REC = 32 };
static size_t dns_name(const u8 *m, size_t n, size_t at, char o[1100]) { // vị trí sau tên, 0 nếu hỏng
    size_t k = 0, end = 0; int jumps = 0;
    for (;;) {
        if (at >= n) return 0;
        const u8 l = m[at++];
        if (l >= 0xc0) { if (at >= n || ++jumps > 64) return 0; if (!end) end = at + 1; at = (size_t)(l & 0x3f) << 8 | m[at]; continue; }
        if (l > 63 || at + l > n || k + l > 255) return 0;
        if (!l) break;
        if (k) o[k++] = '.';
        memcpy(o + k, m + at, l); k += l; at += l;
    }
    if (!k) o[k++] = '.';
    o[k] = 0; return end ? end : at;
}
static u16 be16(const u8 *p) { return (u16)(p[0] << 8 | p[1]); }
static u32 dns_be32(const u8 *p) { return (u32)be16(p) << 16 | be16(p + 2); }
typedef struct { u8 *r; size_t at; bool wide; } DnsOut;
static u64 dns_text(DnsOut *o, const char *s) { u8 *p = o->r + o->at; const size_t n = strlen(s) + 1; if (o->wide) a2w(s, -1, (u16 *)(void *)p, n); else memcpy(p, s, n); o->at += o->wide ? n * 2 : n; o->at = (o->at + 7) & ~(size_t)7; return (u64)p; }
static u32 dns_extract(const u8 *m, size_t n, bool wide, u64 *out) {
    u16 h[6]; if (!m || !out) return E_PARAM;
    *out = 0; if (n < 12) return DNS_BAD_PACKET;
    memcpy(h, m, 12); if (!(m[2] & 0x80)) return DNS_BAD_PACKET;      // không phải câu trả lời
    if (m[3] & 15) return 9000u + (m[3] & 15);                         // DNS_ERROR_RCODE_*
    char name[1100], extra[1100]; size_t at = 12; u64 *link = out; u32 e = 0;
    for (u32 i = 0; i < h[2]; i++) if (!(at = dns_name(m, n, at, name)) || (at += 4) > n) return DNS_BAD_PACKET;
    for (u32 sec = 1; sec < 4 && !e; sec++) for (u32 i = 0; i < h[2 + sec] && !e; i++) {
        if (!(at = dns_name(m, n, at, name)) || at + 10 > n) { e = DNS_BAD_PACKET; break; }
        const u32 type = be16(m + at), ttl = dns_be32(m + at + 4), len = be16(m + at + 8); const size_t d = at + 10; if (d + len > n) { e = DNS_BAD_PACKET; break; }
        u8 *r = calloc(1, 160 + 3 * 2300 + len * 12ull), *v = r + DNS_REC; if (!r) { e = 8; break; } // đủ cho ba tên và mọi đoạn TXT
        DnsOut o = { r, 160, wide }; u32 size = 0; bool bad = false;
        *(u64 *)(void *)(r + 8) = dns_text(&o, name); *(u16 *)(void *)(r + 16) = (u16)type; *(u32 *)(void *)(r + 20) = sec | (wide ? 1u : 2u) << 3; *(u32 *)(void *)(r + 24) = ttl;
        if ((type == 1 && len == 4) || (type == 28 && len == 16)) memcpy(v, m + d, size = len);
        else if (type == 2 || type == 5 || type == 12 || type == 39) { size = 8; bad = !dns_name(m, n, d, extra); if (!bad) *(u64 *)(void *)v = dns_text(&o, extra); }
        else if (type == 15 && len > 2) { size = 16; bad = !dns_name(m, n, d + 2, extra); if (!bad) *(u64 *)(void *)v = dns_text(&o, extra), *(u16 *)(void *)(v + 8) = be16(m + d); }
        else if (type == 33 && len > 6) { size = 16; bad = !dns_name(m, n, d + 6, extra); if (!bad) *(u64 *)(void *)v = dns_text(&o, extra); for (int k = 0; k < 3; k++) *(u16 *)(void *)(v + 8 + k * 2) = be16(m + d + k * 2); }
        else if (type == 6) { size = 40; size_t q = dns_name(m, n, d, extra); if (q) *(u64 *)(void *)v = dns_text(&o, extra), q = dns_name(m, n, q, extra); bad = !q || q + 20 > n; if (!bad) { *(u64 *)(void *)(v + 8) = dns_text(&o, extra); for (int k = 0; k < 5; k++) *(u32 *)(void *)(v + 16 + k * 4) = dns_be32(m + q + k * 4); } }
        else if (type == 16 || type == 13) { // các đoạn chữ có độ dài đứng trước
            u32 k = 0; for (size_t q = d; q < d + len; q += 1 + m[q]) k++;
            o.at = 160 + k * 8ull; *(u64 *)(void *)(r + 8) = dns_text(&o, name); size = 8 + k * 8; *(u32 *)(void *)v = k; k = 0;
            for (size_t q = d; q < d + len && !bad; q += 1 + m[q]) { const u32 l = m[q]; if (q + 1 + l > d + len) { bad = true; break; } memcpy(extra, m + q + 1, l); extra[l] = 0; ((u64 *)(void *)(v + 8))[k++] = dns_text(&o, extra); }
        } else { size = 4 + len; *(u32 *)(void *)v = len; if (4 + len > 160 - DNS_REC) { o.at = DNS_REC + 4 + len + 8; *(u64 *)(void *)(r + 8) = dns_text(&o, name); } memcpy(v + 4, m + d, len); } // loại khác: nguyên dữ liệu
        *(u16 *)(void *)(r + 18) = (u16)size; at = d + len; if (bad) { free(r); e = DNS_BAD_PACKET; break; }
        *link = (u64)r; link = (u64 *)(void *)r;
    }
    if (e) { for (u64 p = *out, q; p; p = q) q = *(u64 *)p, free((void *)p); *out = 0; return e; }
    return *out ? 0 : DNS_NO_RECORD;
}
F(DnsExtractRecordsFromMessage_W) { return dns_extract(P(u8, 0), U32(1) & 0xffff, true, P(u64, 2)); }
F(DnsExtractRecordsFromMessage_UTF8) { return dns_extract(P(u8, 0), U32(1) & 0xffff, false, P(u64, 2)); }
ERR(DnsModifyRecordsInSet_A, 9005) ERR(DnsModifyRecordsInSet_UTF8, 9005) ERR(DnsReplaceRecordSetA, 9005) ERR(DnsReplaceRecordSetUTF8, 9005) ERR(DnsReplaceRecordSetW, 9005) // DNS_ERROR_RCODE_REFUSED: không máy chủ nào cho khách sửa vùng
ERR(DnsServiceBrowse, E_NOTSUP) ERR(DnsServiceBrowseCancel, E_PARAM) ERR(DnsServiceDeRegister, E_NOTSUP) ERR(DnsServiceRegister, E_NOTSUP) ERR(DnsServiceRegisterCancel, E_PARAM) ERR(DnsServiceResolve, E_NOTSUP) ERR(DnsServiceResolveCancel, E_PARAM) ERR(DnsStartMulticastQuery, E_NOTSUP) ERR(DnsStopMulticastQuery, E_PARAM) F(DnsServiceFreeInstance) { proc_free(P(void, 0)); return 0; }
// ======== ws2_32, mswsock ========
F(WPUCompleteOverlappedRequest) { if (arg(c, 4)) *P(u32, 4) = 10022; return ~0u; } // chỉ dành cho nhà cung cấp lớp
F(WSApSetPostRoutine) { return 0; } F(WSCEnableNSProvider) { set_err(c, 10022); return ~0u; } SAME(WSCEnumProtocols32, "ws2_32", WSCEnumProtocols, 4)
static u64 wsc_deny(Cpu *c, int at) { if (arg(c, at)) *P(u32, at) = 10013; return ~0u; } F(WSCGetApplicationCategory) { if (arg(c, 5)) *P(u32, 5) = 11003; return ~0u; } F(WSCSetApplicationCategory) { return wsc_deny(c, 6); } F(WSCInstallNameSpace) { set_err(c, 10013); return ~0u; } F(WSCUnInstallNameSpace) { set_err(c, 10013); return ~0u; } F(WSCInstallProvider64_32) { return wsc_deny(c, 4); } F(WSCWriteProviderOrder) { return 10013; } // WSAEACCES: cần quản trị
SAME(EnumProtocolsA, "ws2_32", WSAEnumProtocolsA, 3) SAME(EnumProtocolsW, "ws2_32", WSAEnumProtocolsW, 3)
// ======== winhttp, wininet ========
F(WinHttpFreeProxyResultEx) { return 0; } F(WinHttpFreeProxySettings) { return 0; } ERR(WinHttpGetProxyForUrlEx2, 12180) ERR(WinHttpGetProxyResultEx, 12180) ERR(WinHttpReadProxySettings, E_NF) ERR(WinHttpWriteProxySettings, E_DENIED) F(WinHttpGetProxySettingsVersion) { if (!arg(c, 1)) return E_PARAM; *P(u32, 1) = 1; return 0; }
LAST(CreateUrlCacheContainerA, E_DENIED) LAST(DeleteUrlCacheContainerA, E_DENIED) LAST(FindFirstUrlCacheContainerA, E_NOMORE) LAST(FindNextUrlCacheContainerA, E_NOMORE) LAST(FindNextUrlCacheEntryExA, E_NOMORE) LAST(FindNextUrlCacheGroup, E_NOMORE) LAST(GopherCreateLocatorA, E_NOTSUP) LAST(GopherFindFirstFileA, E_NOTSUP) LAST(GopherGetAttributeA, E_NOTSUP) LAST(GopherGetLocatorTypeA, E_NOTSUP) LAST(GopherOpenFileA, E_NOTSUP) LAST(DetectAutoProxyUrl, 12180) LAST(InternetInitializeAutoProxyDll, 12178) LAST(FtpGetFileSize, 6) LAST(GetUrlCacheGroupAttributeA, 2) LAST(SetUrlCacheGroupAttributeA, 2) LAST(SetUrlCacheEntryGroup, 2) LAST(SetUrlCacheConfigInfoA, E_DENIED) LAST(InternetGetSecurityInfoByURL, 12044) LAST(InternetShowSecurityInfoByURL, 12044) LAST(InternetGetPerSiteCookieDecisionA, 2) LAST(InternetEnumPerSiteCookieDecisionA, E_NOMORE) LAST(InternetSetPerSiteCookieDecisionA, E_NOTSUP) LAST(ResumeSuspendedDownload, 6) LAST(IncrementUrlCacheHeaderData, 2)
ERR(InternetDial, 623) ERR(InternetHangUp, 6) ERR(PrivacyGetZonePreferenceW, 2) ERR(PrivacySetZonePreferenceW, E_NOTSUP) F(InternetClearAllPerSiteCookieDecisions) { return 1; } F(DeleteWpadCacheForNetworks) { return 1; } F(IsHostInProxyBypassList) { return 0; } F(DeleteIE3Cache) { return 1; } F(RunOnceUrlCache) { return 0; } // 623: không có danh bạ quay số
F(GetUrlCacheConfigInfoA) { u32 *o = P(u32, 0); if (!o || o[0] < 72) return fail(c, E_PARAM); memset(o + 1, 0, 68); return 1; }
#define TWO(a, b) { "wininet", #a, f_##b, NULL }
// ======== crypt32: phần lẻ ========
LAST(CertCreateCRLContext, 0x8009310Bu) LAST(CertCreateCTLContext, 0x8009310Bu) LAST(CertAddEncodedCRLToStore, 0x8009310Bu) LAST(CertAddEncodedCTLToStore, 0x8009310Bu) LAST(CertGetCRLFromStore, 0x80092004u) LAST(CertGetCRLContextProperty, 0x80092004u) LAST(CertGetCTLContextProperty, 0x80092004u) LAST(CertFindChainInStore, 0x80092004u) LAST(CertGetStoreProperty, 0x80092004u) LAST(CertVerifyCTLUsage, 0x80092004u) LAST(CryptFindCertificateKeyProvInfo, 0x8009200Bu) LAST(PFXExportCertStoreEx, 0x80090029u) LAST(PFXVerifyPassword, 86) LAST(CryptSIPLoad, 0x800B0001u) LAST(CryptSIPRetrieveSubjectGuid, 0x800B0003u) LAST(CryptMsgOpenToEncode, 0x80091002u) LAST(CryptEncryptMessage, 0x80091002u) LAST(CryptSignMessage, 0x8009200Bu) LAST(CryptMsgControl, 0x80091002u)
F(CertVerifyRevocation) { u32 *s = P(u32, 6); if (s && *s >= 16) { s[1] = 0; s[2] = 0x80092012u; s[3] = 0; } return fail(c, 0x80092012u); } // CRYPT_E_NO_REVOCATION_CHECK: engine không tải CRL hay OCSP
F(CertVerifyCRLRevocation) { return 1; } F(CertIsValidCRLForCertificate) { return 0; } F(CertFindCertificateInCRL) { if (arg(c, 3)) *P(u64, 3) = 0; return 1; } F(CertVerifyCRLTimeValidity) { u64 t; CALL("kernel32", "GetSystemTimeAsFileTime", (u64)&t); const u8 *i = P(u8, 1); u64 a = arg(c, 0) ? *P(u64, 0) : t; return a < *(u64 *)(i + 48) ? ~0u : *(u64 *)(i + 56) && a > *(u64 *)(i + 56) ? 1 : 0; }
F(CryptFindLocalizedName) { return 0; }
// ======== bcrypt: cấu hình của máy ========
ERR(BCryptAddContextFunction, 0xC0000022u) ERR(BCryptAddContextFunctionProvider, 0xC0000022u) ERR(BCryptRemoveContextFunction, 0xC0000022u) ERR(BCryptRemoveContextFunctionProvider, 0xC0000022u) ERR(BCryptRegisterProvider, 0xC0000022u) ERR(BCryptUnregisterProvider, 0xC0000022u) ERR(BCryptEnumContextFunctions, 0xC0000225u)
// ======== dxva2: chỉnh màn hình qua DDC/CI ========
enum { NO_DDC = 0xC0262582u }; // ERROR_GRAPHICS_I2C_NOT_SUPPORTED
F(GetNumberOfPhysicalMonitorsFromHMONITOR) { if (!arg(c, 0) || !arg(c, 1)) return fail(c, E_PARAM); *P(u32, 1) = 1; return 1; }
F(GetPhysicalMonitorsFromHMONITOR) { if (!arg(c, 0) || U32(1) < 1 || !arg(c, 2)) return fail(c, E_PARAM); u8 *o = P(u8, 2); *(u64 *)o = 0x4D50; a2w("Generic PnP Monitor", -1, (u16 *)(o + 8), 128); return 1; }
F(DestroyPhysicalMonitor) { return arg(c, 0) == 0x4D50 ? 1 : fail(c, 0xC026258Cu); } F(DestroyPhysicalMonitors) { return U32(0) && !arg(c, 1) ? fail(c, E_PARAM) : 1; } // ERROR_GRAPHICS_INVALID_PHYSICAL_MONITOR_HANDLE
F(ddc_none) { return fail(c, arg(c, 0) == 0x4D50 ? NO_DDC : 0xC026258Cu); } ERR(hr_noimpl, 0x80004002u) F(GetNumberOfPhysicalMonitorsFromIDirect3DDevice9) { if (!arg(c, 0) || !arg(c, 1)) return 0x80070057u; *P(u32, 1) = 1; return 0; } F(GetPhysicalMonitorsFromIDirect3DDevice9) { if (!arg(c, 0) || !U32(1) || !arg(c, 2)) return 0x80070057u; u8 *o = P(u8, 2); *(u64 *)o = 0x4D50; a2w("Generic PnP Monitor", -1, (u16 *)(o + 8), 128); return 0; }
ERR(no_video, 0x80004001u) ERR(no_opm, 0xC0262500u) // không có bộ giải mã DXVA hay đầu ra OPM

// ======== opengl32: các dạng tham số khác của hàm nt_gl.c đã có. Gọi qua cửa thường nên danh sách lệnh (glNewList) vẫn ghi được ========
static u64 gl_f(Cpu *c, const char *name, float x, float y, float z, float w) { float v[4] = { x, y, z, w }; for (int i = 0; i < 4; i++) { memset(&c->x[i], 0, 16); c->x[i].f[0] = v[i]; } CALL("opengl32", name, 0, 0, 0, 0); return 0; }
#define RPOS(sfx, T, n) F(glRasterPos##n##sfx##v) { const T *p = P(T, 0); return gl_f(c, "glRasterPos2f", (float)p[0], (float)p[1], 0, 1); }
RPOS(d, double, 2) RPOS(f, float, 2) RPOS(i, i32, 2) RPOS(s, i16, 2) RPOS(d, double, 3) RPOS(f, float, 3) RPOS(i, i32, 3) RPOS(s, i16, 3) RPOS(d, double, 4) RPOS(f, float, 4) RPOS(i, i32, 4) RPOS(s, i16, 4)
F(glRasterPos2d) { return gl_f(c, "glRasterPos2f", (float)argd(c, 0), (float)argd(c, 1), 0, 1); } F(glRasterPos3f) { return gl_f(c, "glRasterPos2f", argf(c, 0), argf(c, 1), 0, 1); } F(glRasterPos3i) { return gl_f(c, "glRasterPos2f", (float)I32(0), (float)I32(1), 0, 1); } F(glRasterPos2s) { return gl_f(c, "glRasterPos2f", (i16)arg(c, 0), (i16)arg(c, 1), 0, 1); }
F(glRectd) { return gl_f(c, "glRectf", (float)argd(c, 0), (float)argd(c, 1), (float)argd(c, 2), (float)argd(c, 3)); } F(glRecti) { return gl_f(c, "glRectf", (float)I32(0), (float)I32(1), (float)I32(2), (float)I32(3)); } F(glRects) { return gl_f(c, "glRectf", (i16)arg(c, 0), (i16)arg(c, 1), (i16)arg(c, 2), (i16)arg(c, 3)); }
#define RECTV(sfx, T) F(glRect##sfx##v) { const T *a = P(T, 0), *b = P(T, 1); return gl_f(c, "glRectf", (float)a[0], (float)a[1], (float)b[0], (float)b[1]); }
RECTV(d, double) RECTV(f, float) RECTV(i, i32) RECTV(s, i16)
#define TEX1(sfx, e) F(glTexCoord1##sfx) { return gl_f(c, "glTexCoord2f", (float)(e), 0, 0, 1); }
TEX1(dv, *P(double, 0)) TEX1(fv, *P(float, 0)) TEX1(i, I32(0)) TEX1(iv, *P(i32, 0)) TEX1(s, (i16)arg(c, 0)) TEX1(sv, *P(i16, 0))
static float unit_i(i32 v) { return (float)((2.0 * v + 1) / 4294967295.0); } // màu dạng số nguyên trải ra [-1, 1]
F(glMaterialiv) { const i32 *p = P(i32, 2); float v[4]; u32 k = U32(1); int n = k == 0x1601 ? 1 : k == 0x1603 ? 3 : 4; for (int i = 0; i < n; i++) v[i] = n == 4 ? unit_i(p[i]) : (float)p[i]; return CALL("opengl32", "glMaterialfv", U32(0), k, (u64)v); }
F(glLightModeliv) { const i32 *p = P(i32, 1); float v[4]; u32 k = U32(0); for (int i = 0; i < (k == 0x0B53 ? 4 : 1); i++) v[i] = k == 0x0B53 ? unit_i(p[i]) : (float)p[i]; return CALL("opengl32", "glLightModelfv", k, (u64)v); }
#define GENV(sfx, T) F(glTexGen##sfx) { const T *p = P(T, 2); float v[4]; for (int i = 0; i < (U32(1) == 0x2500 ? 1 : 4); i++) v[i] = (float)p[i]; return CALL("opengl32", "glTexGenfv", U32(0), U32(1), (u64)v); }
GENV(dv, double) GENV(iv, i32) F(glTexGend) { float v = (float)argd(c, 2); return CALL("opengl32", "glTexGenfv", U32(0), U32(1), (u64)&v); }
F(glAreTexturesResident) { return 1; } // GPU điện thoại dùng chung RAM: ảnh nào cũng ở sẵn
F(gl_index) { return 0; } // chế độ bảng màu: định dạng điểm ảnh của engine đều là RGBA, khi đó OpenGL cho các hàm này không tác dụng
F(wgl_no_layer) { return 0; } // không có lớp phủ
#define GI(n) { "opengl32", #n, f_gl_index, NULL },
#define GW(n) { "opengl32", #n, f_wgl_no_layer, NULL },
#define G(n) T("opengl32", n)
#define GL_ROWS G(glRasterPos2dv) G(glRasterPos2fv) G(glRasterPos2iv) G(glRasterPos2sv) G(glRasterPos3dv) G(glRasterPos3fv) G(glRasterPos3iv) G(glRasterPos3sv) G(glRasterPos4dv) G(glRasterPos4fv) G(glRasterPos4iv) G(glRasterPos4sv) G(glRasterPos2d) G(glRasterPos2s) G(glRasterPos3f) G(glRasterPos3i) \
    { "opengl32", "glRasterPos3d", f_glRasterPos2d, NULL }, { "opengl32", "glRasterPos4d", f_glRasterPos2d, NULL }, { "opengl32", "glRasterPos4f", f_glRasterPos3f, NULL }, { "opengl32", "glRasterPos4i", f_glRasterPos3i, NULL }, { "opengl32", "glRasterPos3s", f_glRasterPos2s, NULL }, { "opengl32", "glRasterPos4s", f_glRasterPos2s, NULL }, \
    G(glRectd) G(glRecti) G(glRects) G(glRectdv) G(glRectfv) G(glRectiv) G(glRectsv) G(glTexCoord1dv) G(glTexCoord1fv) G(glTexCoord1i) G(glTexCoord1iv) G(glTexCoord1s) G(glTexCoord1sv) G(glMaterialiv) G(glLightModeliv) G(glTexGendv) G(glTexGeniv) G(glTexGend) G(glAreTexturesResident) \
    GI(glIndexd) GI(glIndexdv) GI(glIndexf) GI(glIndexfv) GI(glIndexi) GI(glIndexiv) GI(glIndexs) GI(glIndexsv) GI(glIndexub) GI(glIndexubv) GI(glIndexMask) GI(glClearIndex) GW(wglDescribeLayerPlane) GW(wglGetLayerPaletteEntries) GW(wglSetLayerPaletteEntries) GW(wglRealizeLayerPalette) GW(wglGetDefaultProcAddress)

// msacm32 nằm ở nt_them_mang2_phim.c
u64 m_acmGetVersion(Cpu *c); u64 m_acmDriverEnum(Cpu *c); u64 m_acmDriverOpen(Cpu *c); u64 m_acmDriverClose(Cpu *c); u64 m_acmMetrics(Cpu *c); u64 m_acmStreamOpen(Cpu *c); u64 m_acmStreamClose(Cpu *c); u64 m_acmStreamReset(Cpu *c); u64 m_acmStreamMessage(Cpu *c); u64 m_acmStreamSize(Cpu *c); u64 m_acmStreamPrepareHeader(Cpu *c); u64 m_acmStreamUnprepareHeader(Cpu *c); u64 m_acmStreamConvert(Cpu *c); u64 m_acmFormatSuggest(Cpu *c); 
#define T(d, n) { d, #n, f_##n, NULL },
#define A2(d, n) { d, #n "A", f_##n##A, NULL }, { d, #n "W", f_##n##A, NULL },
#define V(n) { "dxva2", #n, f_ddc_none, NULL },
#define I(n) T("iphlpapi", n)
#define D(n) T("dnsapi", n)
#define W(n) T("ws2_32", n)
#define N(n) T("wininet", n)
#define C(n) T("crypt32", n)
#define B(n) T("bcrypt", n)
const Api api_mang2[] = {
    I(AllocateAndGetIfTableFromStack) I(AllocateAndGetIpAddrTableFromStack) I(AllocateAndGetIpForwardTableFromStack) I(AllocateAndGetIpNetTableFromStack) I(AllocateAndGetTcpTableFromStack) I(AllocateAndGetUdpTableFromStack) I(AllocateAndGetTcpExTableFromStack)
    I(CreateIpNetEntry) I(CreateProxyArpEntry) I(DeleteIpNetEntry) I(DeleteProxyArpEntry) I(SetIfEntry) I(SetIpForwardEntry) I(SetIpNetEntry) I(SetIpStatistics) I(SetIpTTL) I(SetTcpEntry) I(UnenableRouter) I(SetPerTcp6ConnectionEStats) I(GetTcpStatisticsEx) I(GetUdpStatisticsEx) I(GetIpStatisticsEx) I(GetIcmpStatistics) I(GetIcmpStatisticsEx)
    I(GetAnycastIpAddressTable) I(GetIpNetTable2) I(GetIfEntry2Ex) I(GetIfTable2Ex) I(GetUniDirectionalAdapterInfo) I(GetRTTAndHopCount) I(GetOwnerModuleFromTcpEntry) I(GetOwnerModuleFromTcp6Entry) I(GetPerTcp6ConnectionEStats) I(GetTcpTable2) I(GetTcp6Table2) I(GetUdp6Table) I(CreateSortedAddressPairs) I(IcmpParseReplies) I(Icmp6ParseReplies) I(ParseNetworkString)
    D(DnsExtractRecordsFromMessage_W) D(DnsExtractRecordsFromMessage_UTF8) D(DnsValidateName_A) D(DnsValidateName_W) D(DnsValidateName_UTF8) D(DnsNameCompare_A) D(DnsAcquireContextHandle_A) D(DnsAcquireContextHandle_W) D(DnsReleaseContextHandle) D(DnsFlushResolverCacheEntry_A) D(DnsFlushResolverCacheEntry_W) D(DnsFlushResolverCacheEntry_UTF8) D(DnsGetCacheDataTable) D(DnsRecordCompare) D(DnsRecordSetDetach) D(DnsRecordSetCompare) D(DnsWriteQuestionToBuffer_W) D(DnsWriteQuestionToBuffer_UTF8)
    D(DnsModifyRecordsInSet_A) D(DnsModifyRecordsInSet_UTF8) D(DnsReplaceRecordSetA) D(DnsReplaceRecordSetUTF8) D(DnsReplaceRecordSetW) D(DnsServiceBrowse) D(DnsServiceBrowseCancel) D(DnsServiceDeRegister) D(DnsServiceRegister) D(DnsServiceRegisterCancel) D(DnsServiceResolve) D(DnsServiceResolveCancel) D(DnsStartMulticastQuery) D(DnsStopMulticastQuery) D(DnsServiceFreeInstance)
    W(WPUCompleteOverlappedRequest) W(WSApSetPostRoutine) W(WSCEnableNSProvider) W(WSCEnumProtocols32) W(WSCGetApplicationCategory) W(WSCSetApplicationCategory) W(WSCInstallNameSpace) W(WSCUnInstallNameSpace) W(WSCInstallProvider64_32) W(WSCWriteProviderOrder) T("mswsock", EnumProtocolsA) T("mswsock", EnumProtocolsW)
    T("winhttp", WinHttpFreeProxyResultEx) T("winhttp", WinHttpFreeProxySettings) T("winhttp", WinHttpGetProxyForUrlEx2) T("winhttp", WinHttpGetProxyResultEx) T("winhttp", WinHttpReadProxySettings) T("winhttp", WinHttpWriteProxySettings) T("winhttp", WinHttpGetProxySettingsVersion)
    A2("wininet", CreateUrlCacheContainer) A2("wininet", DeleteUrlCacheContainer) A2("wininet", FindFirstUrlCacheContainer) A2("wininet", FindNextUrlCacheContainer) A2("wininet", FindNextUrlCacheEntryEx) N(FindNextUrlCacheGroup) A2("wininet", GopherCreateLocator) A2("wininet", GopherFindFirstFile) A2("wininet", GopherGetAttribute) A2("wininet", GopherGetLocatorType) A2("wininet", GopherOpenFile)
    N(DetectAutoProxyUrl) N(InternetInitializeAutoProxyDll) N(FtpGetFileSize) N(GetUrlCacheGroupAttributeA) A2("wininet", SetUrlCacheGroupAttribute) N(SetUrlCacheEntryGroup) TWO(SetUrlCacheEntryGroupA, SetUrlCacheEntryGroup), A2("wininet", SetUrlCacheConfigInfo) A2("wininet", GetUrlCacheConfigInfo) N(InternetGetSecurityInfoByURL) TWO(InternetGetSecurityInfoByURLA, InternetGetSecurityInfoByURL), N(InternetShowSecurityInfoByURL) TWO(InternetShowSecurityInfoByURLA, InternetShowSecurityInfoByURL), TWO(InternetShowSecurityInfoByURLW, InternetShowSecurityInfoByURL),
    N(InternetGetPerSiteCookieDecisionA) A2("wininet", InternetEnumPerSiteCookieDecision) N(InternetSetPerSiteCookieDecisionA) N(ResumeSuspendedDownload) N(IncrementUrlCacheHeaderData) N(InternetDial) TWO(InternetDialA, InternetDial), TWO(InternetDialW, InternetDial), N(InternetHangUp) N(PrivacyGetZonePreferenceW) N(PrivacySetZonePreferenceW) N(InternetClearAllPerSiteCookieDecisions) N(DeleteWpadCacheForNetworks) N(IsHostInProxyBypassList) N(DeleteIE3Cache) N(RunOnceUrlCache)
    C(CertCreateCRLContext) C(CertCreateCTLContext) C(CertAddEncodedCRLToStore) C(CertAddEncodedCTLToStore) C(CertGetCRLFromStore) C(CertGetCRLContextProperty) C(CertGetCTLContextProperty) C(CertFindChainInStore) C(CertGetStoreProperty) C(CertVerifyCTLUsage) C(CryptFindCertificateKeyProvInfo) C(PFXExportCertStoreEx) { "crypt32", "PFXExportCertStore", f_PFXExportCertStoreEx, NULL }, C(PFXVerifyPassword) C(CryptSIPLoad) C(CryptSIPRetrieveSubjectGuid) C(CryptMsgOpenToEncode) C(CryptEncryptMessage) C(CryptSignMessage) C(CryptMsgControl)
    C(CertVerifyRevocation) C(CertVerifyCRLRevocation) C(CertIsValidCRLForCertificate) C(CertFindCertificateInCRL) C(CertVerifyCRLTimeValidity) C(CryptFindLocalizedName) B(BCryptAddContextFunction) B(BCryptAddContextFunctionProvider) B(BCryptRemoveContextFunction) B(BCryptRemoveContextFunctionProvider) B(BCryptRegisterProvider) B(BCryptUnregisterProvider) B(BCryptEnumContextFunctions)
    T("dxva2", GetNumberOfPhysicalMonitorsFromHMONITOR) T("dxva2", GetPhysicalMonitorsFromHMONITOR) T("dxva2", GetNumberOfPhysicalMonitorsFromIDirect3DDevice9) T("dxva2", GetPhysicalMonitorsFromIDirect3DDevice9) T("dxva2", DestroyPhysicalMonitor) T("dxva2", DestroyPhysicalMonitors) V(CapabilitiesRequestAndCapabilitiesReply) V(DegaussMonitor) V(GetCapabilitiesStringLength) V(GetMonitorBrightness) V(GetMonitorCapabilities) V(GetMonitorColorTemperature) V(GetMonitorContrast) V(GetMonitorDisplayAreaPosition) V(GetMonitorDisplayAreaSize) V(GetMonitorRedGreenOrBlueDrive) V(GetMonitorRedGreenOrBlueGain) V(GetMonitorTechnologyType) V(GetTimingReport) V(GetVCPFeatureAndVCPFeatureReply)
    V(RestoreMonitorFactoryColorDefaults) V(RestoreMonitorFactoryDefaults) V(SaveCurrentMonitorSettings) V(SaveCurrentSettings) V(SetMonitorBrightness) V(SetMonitorColorTemperature) V(SetMonitorContrast) V(SetMonitorDisplayAreaPosition) V(SetMonitorDisplayAreaSize) V(SetMonitorRedGreenOrBlueDrive) V(SetMonitorRedGreenOrBlueGain) V(SetVCPFeature)
    { "dxva2", "DXVA2CreateVideoService", f_hr_noimpl, NULL }, { "dxva2", "DXVAHD_CreateDevice", f_no_video, NULL }, { "dxva2", "OPMGetVideoOutputsFromHMONITOR", f_no_opm, NULL }, { "dxva2", "OPMGetVideoOutputsFromIDirect3DDevice9Object", f_no_opm, NULL },
    GL_ROWS
    { "msacm32", "acmGetVersion", m_acmGetVersion, NULL }, { "msacm32", "acmDriverEnum", m_acmDriverEnum, NULL }, { "msacm32", "acmDriverOpen", m_acmDriverOpen, NULL }, { "msacm32", "acmDriverClose", m_acmDriverClose, NULL }, { "msacm32", "acmMetrics", m_acmMetrics, NULL }, { "msacm32", "acmStreamOpen", m_acmStreamOpen, NULL }, { "msacm32", "acmStreamClose", m_acmStreamClose, NULL }, { "msacm32", "acmStreamReset", m_acmStreamReset, NULL }, { "msacm32", "acmStreamMessage", m_acmStreamMessage, NULL }, { "msacm32", "acmStreamSize", m_acmStreamSize, NULL }, { "msacm32", "acmStreamPrepareHeader", m_acmStreamPrepareHeader, NULL }, { "msacm32", "acmStreamUnprepareHeader", m_acmStreamUnprepareHeader, NULL }, { "msacm32", "acmStreamConvert", m_acmStreamConvert, NULL }, { "msacm32", "acmFormatSuggest", m_acmFormatSuggest, NULL }, 
    { NULL, NULL, NULL, NULL }
};
