// Phần tiếng nằm ngoài nt_snd.c: mmio* của winmm (đọc ghi tệp RIFF, game đời cũ dùng để mở .wav).
#include "nt_ext.h"
#include "nt_mf.h"
extern int host_unlink(const char *host); // nt_core_fsmeta.h: từ chối nút thiết bị
#include <unistd.h>

#define MIN(a, b) ((a) < (b) ? (a) : (b))
#define F(n) static u64 f_##n(__attribute__((unused)) Cpu *c)
enum { MMIO_CREATE = 0x1000, MMIO_DELETE = 0x200, MMIO_EXIST = 0x4000, ERR_NOTFOUND = 257, ERR_OPEN = 259, ERR_WRITE = 262, ERR_CHUNK = 265 };
typedef struct Mmio { struct Mmio *next; u64 h; FILE *f; u8 *mem; i64 size, at; bool own, write, dirty; u32 fcc; } Mmio; // tệp được nạp cả vào bộ nhớ; ghi thì trả ra đĩa lúc đóng
typedef struct { u32 id, size, type, ofs, flags; } Chunk; // MMCKINFO
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static Mmio *all; static u64 ids = 0xa0001;
static const u32 RIFF = 0x46464952, LIST = 0x5453494c;

static Mmio *get(u64 h) { pthread_mutex_lock(&mu); Mmio *m = all; while (m && m->h != h) m = m->next; pthread_mutex_unlock(&mu); return m; }
static bool grow(Mmio *m, i64 need) {
    if (need <= m->size) return true;
    if (!m->own || need > 1 << 30) return false;
    u8 *p = realloc(m->mem, (size_t)need);
    if (!p) return false;
    memset(p + m->size, 0, (size_t)(need - m->size)); m->mem = p; m->size = need;
    return true;
}
static u64 open_file(Cpu *c, bool wide) { // (tên, *MMIOINFO, cờ). MMIOINFO x64: cờ 0, FOURCC 4, thủ tục 8, lỗi 16, cỡ bộ đệm 32, bộ đệm 40
    u8 *info = P(u8, 1); const u32 fl = U32(2); char name[1024] = "", host[2048]; u32 fcc = 0; u64 buf = 0; i32 n = 0;
    if (info) memcpy(&fcc, info + 4, 4), memcpy(&n, info + 32, 4), memcpy(&buf, info + 40, 8), memset(info + 16, 0, 4);
    if (arg(c, 0)) { if (wide) w2a(P(u16, 0), -1, name, sizeof(name)); else snprintf(name, sizeof(name), "%s", P(char, 0)); }
    const bool found = name[0] && path_host(name, host, sizeof(host));
    if (fl & MMIO_EXIST) return found && !access(host, F_OK);
    if (fl & MMIO_DELETE) return found && !host_unlink(host);
    Mmio *m = calloc(1, sizeof(*m));
    if (!m) return 0;
    m->write = fl & 3;
    if (name[0]) {
        m->own = true;
        m->f = name[0] ? fopen(host, fl & MMIO_CREATE ? "wb+" : m->write ? "rb+" : "rb") : NULL;
        if (m->f && !fseeko(m->f, 0, SEEK_END)) {
            const i64 len = ftello(m->f);
            rewind(m->f);
            if (len > 0 && len <= 1 << 30 && (m->mem = malloc((size_t)len)) && fread(m->mem, 1, (size_t)len, m->f) == (size_t)len) m->size = len;
        }
        if (!m->f) { if (info) memcpy(info + 16, &(u32){ access(host, F_OK) ? ERR_NOTFOUND : ERR_OPEN }, 4); free(m); return 0; }
    } else if (buf && n > 0 && (fcc == 0x204d454d || !fcc)) m->mem = (u8 *)buf, m->size = n; // FOURCC_MEM trên bộ đệm của chương trình
    else m->own = true, m->write = true;
    pthread_mutex_lock(&mu); m->h = ids++; m->next = all; all = m; pthread_mutex_unlock(&mu);
    return m->h;
}
F(mmioOpenA) { return open_file(c, false); }
F(mmioOpenW) { return open_file(c, true); }
static u32 flush(Mmio *m) {
    if (!m->f || !m->dirty) return 0;
    m->dirty = false;
    rewind(m->f);
    return fwrite(m->mem, 1, (size_t)m->size, m->f) == (size_t)m->size && !fflush(m->f) ? 0 : ERR_WRITE;
}
F(mmioClose) {
    Mmio *m = get(arg(c, 0));
    if (!m) return 5; // MMSYSERR_INVALHANDLE
    const u32 r = flush(m);
    pthread_mutex_lock(&mu); for (Mmio **p = &all; *p; p = &(*p)->next) if (*p == m) { *p = m->next; break; } pthread_mutex_unlock(&mu);
    if (m->f) fclose(m->f);
    if (m->own) free(m->mem);
    free(m);
    return r;
}
F(mmioFlush) { Mmio *m = get(arg(c, 0)); return m ? flush(m) : 5; }
F(mmioRead) { Mmio *m = get(arg(c, 0)); i64 n = I32(2); if (!m || n < 0) return (u32)-1; if (n > m->size - m->at) n = m->size - m->at; if (n < 0) n = 0; if (n) memcpy(P(u8, 1), m->mem + m->at, (size_t)n); m->at += n; return (u64)n; }
F(mmioWrite) { Mmio *m = get(arg(c, 0)); const i64 n = I32(2); if (!m || n < 0 || !m->write || !grow(m, m->at + n)) return (u32)-1; memcpy(m->mem + m->at, P(u8, 1), (size_t)n); m->at += n; m->dirty = true; return (u64)n; }
F(mmioSeek) { Mmio *m = get(arg(c, 0)); if (!m) return (u32)-1; const i64 at = I32(1) + (I32(2) == 1 ? m->at : I32(2) == 2 ? m->size : 0); if (at < 0) return (u32)-1; m->at = at; return (u32)at; }
F(mmioGetInfo) { // đưa cả tệp ra làm bộ đệm: chương trình đọc thẳng qua pchNext rồi gọi mmioSetInfo hoặc mmioAdvance
    Mmio *m = get(arg(c, 0)); u8 *o = P(u8, 1);
    if (!m || !o) return 5;
    const u64 base = (u64)m->mem, next = base + (u64)(m->at < m->size ? m->at : m->size), end = base + (u64)m->size; const i32 n = (i32)m->size, zero = 0, at = (i32)m->at;
    memset(o, 0, 104);
    memcpy(o + 32, &n, 4); memcpy(o + 40, &base, 8); memcpy(o + 48, &next, 8); memcpy(o + 56, &end, 8); memcpy(o + 64, &end, 8); memcpy(o + 72, &zero, 4); memcpy(o + 76, &at, 4); memcpy(o + 96, &m->h, 8);
    return 0;
}
static u64 set_next(Mmio *m, const u8 *info) { u64 next; memcpy(&next, info + 48, 8); if (next < (u64)m->mem || next > (u64)m->mem + (u64)m->size) return 11; m->at = (i64)(next - (u64)m->mem); u32 fl; memcpy(&fl, info, 4); if (fl & 0x10000000) m->dirty = true; return 0; }
F(mmioSetInfo) { Mmio *m = get(arg(c, 0)); return m && P(u8, 1) ? set_next(m, P(u8, 1)) : 5; }
F(mmioAdvance) { Mmio *m = get(arg(c, 0)); if (!m) return 5; if (P(u8, 1)) { const u64 r = set_next(m, P(u8, 1)); if (r) return r; } if (U32(2) == 1 && m->at >= m->size && !grow(m, m->size + 65536)) return ERR_WRITE; return P(u8, 1) ? f_mmioGetInfo(c) : 0; }
F(mmioSetBuffer) { return get(arg(c, 0)) ? 0 : 5; }
F(mmioDescend) { // (h, *mảnh, *cha, cờ: 0x10 tìm mảnh, 0x20 tìm RIFF, 0x40 tìm LIST)
    Mmio *m = get(arg(c, 0)); Chunk *k = P(Chunk, 1); const Chunk *up = P(Chunk, 2); const u32 fl = U32(3);
    if (!m || !k) return 5;
    const i64 end = up ? MIN((i64)up->ofs + up->size, m->size) : m->size; const u32 want = fl & 0x20 ? RIFF : fl & 0x40 ? LIST : k->id, type = k->type;
    for (;;) {
        u32 h[3] = { 0 };
        if (m->at + 8 > end) return ERR_CHUNK;
        memcpy(h, m->mem + m->at, m->at + 12 <= end ? 12 : 8);
        const bool box = h[0] == RIFF || h[0] == LIST;
        if (!(fl & 0x70) || (h[0] == want && (!(fl & 0x60) || h[2] == type))) {
            *k = (Chunk){ h[0], h[1], box ? h[2] : 0, (u32)m->at + 8, 0 };
            m->at += box ? 12 : 8;
            return 0;
        }
        m->at += 8 + (i64)h[1] + (h[1] & 1);
    }
}
F(mmioCreateChunk) { Mmio *m = get(arg(c, 0)); Chunk *k = P(Chunk, 1); const u32 fl = U32(2); if (!m || !k) return 5; if (fl & 0x20) k->id = RIFF; else if (fl & 0x40) k->id = LIST; const bool box = k->id == RIFF || k->id == LIST; if (!m->write || !grow(m, m->at + (box ? 12 : 8))) return ERR_WRITE; k->ofs = (u32)m->at + 8; k->flags = 0x10000000; const u32 h[3] = { k->id, k->size, k->type }; memcpy(m->mem + m->at, h, box ? 12 : 8); m->at += box ? 12 : 8; m->dirty = true; return 0; }
F(mmioAscend) { // ra khỏi mảnh; đang ghi thì sửa lại cỡ cho đúng
    Mmio *m = get(arg(c, 0)); Chunk *k = P(Chunk, 1);
    if (!m || !k) return 5;
    if (k->flags & 0x10000000) {
        const u32 n = (u32)(m->at - k->ofs);
        if (n != k->size) k->size = n, memcpy(m->mem + k->ofs - 4, &n, 4);
        if (n & 1 && !grow(m, (i64)k->ofs + n + 1)) return ERR_WRITE;
        k->flags = 0; m->dirty = true;
    }
    m->at = (i64)k->ofs + k->size + (k->size & 1);
    return 0;
}
static u64 fourcc(const char *s, u32 fl) { char t[5] = "    "; for (int i = 0; i < 4 && s[i]; i++) t[i] = fl & 0x10 && s[i] >= 'a' && s[i] <= 'z' ? (char)(s[i] - 32) : s[i]; u32 v; memcpy(&v, t, 4); return v; }
F(mmioStringToFOURCCA) { return fourcc(P(char, 0), U32(1)); }
F(mmioStringToFOURCCW) { char s[16]; w2a(P(u16, 0), -1, s, sizeof(s)); return fourcc(s, U32(1)); }
F(mmioInstallIOProc) { return 0; }

#define E(n) { "winmm", #n, f_##n, NULL }
#define MCI_ROW(n) { "winmm", #n, mci_##n, NULL },
const Api api_xaudio[] = { MCI_LIST(MCI_ROW) E(mmioOpenA), E(mmioOpenW), E(mmioClose), E(mmioFlush), E(mmioRead), E(mmioWrite), E(mmioSeek), E(mmioGetInfo), E(mmioSetInfo), E(mmioAdvance), E(mmioSetBuffer), E(mmioDescend), E(mmioCreateChunk), E(mmioAscend),
    E(mmioStringToFOURCCA), E(mmioStringToFOURCCW), { "winmm", "mmioInstallIOProcA", f_mmioInstallIOProc, NULL }, { "winmm", "mmioInstallIOProcW", f_mmioInstallIOProc, NULL }, { 0 } };
