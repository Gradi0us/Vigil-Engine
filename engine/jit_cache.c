// Mỗi module của chương trình có một tệp trong <gốc>/.vigil/ma, tên là băm của: chính bộ dịch (build-id), các lựa chọn dịch, phần đầu PE và địa chỉ nạp.
//
// Tệp là một dãy bản ghi chỉ ghi nối thêm, ánh xạ vào bộ nhớ, nên không cần bước "lưu khi thoát": tiến trình bị giết lúc nào thì những khối đã ghi vẫn còn.
// Mỗi bản ghi tự mang băm của phần đầu và phần thân; bản ghi dở dang hay hỏng thì không khớp băm và bị bỏ. Chỉ tiến trình giữ được flock mới ghi, các tiến
// trình khác chỉ đọc. Không bao giờ cắt ngắn tệp đang có, nên người đang đọc không vấp SIGBUS.
//
// Kiểm băm mọi byte x86 đã dùng, theo từng đoạn hoặc cả trang PE còn nguyên quyền chỉ đọc.
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#define VG_PLAIN_MALLOC
#include "nt_wow.h"
#include "toi_uu.h"
#include "jit_cache.h"
#include "danhdau.h"
#pragma weak pe_mark
#pragma weak pe_jit_sealed
#pragma weak vm_jit_page
#pragma weak vm_jit_pin
bool jit_pinned;
#include <dirent.h>
#include <elf.h>
#include <errno.h>
#include <fcntl.h>
#include <link.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/file.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#pragma weak module_at
#pragma weak vg_root
#pragma weak wow_module_at
#pragma weak jit_odd

enum { ODD = 4, MAGIC = 0x324d4756, FILE_MAX = 256 << 20, STEP = 128 << 10, FILES = 128 };
// Bit cao của odd báo có thêm 8 byte sau bảng nối. Bản thường giữ nguyên kích thước.
#define HAS_PAGE (1u << 31)
static const u64 DIR_MAX = 1024ull << 20;                      // cả thư mục: quá mức thì bỏ tệp lâu không dùng nhất
typedef struct {
    u32 magic, size;                                          // size: cả bản ghi, bội của 16
    u64 rip, source, body;                                    // source: băm các đoạn x86. body: băm phần sau đầu này
    u32 bytes, slots, nslot; u16 nspan, nfix, nlink, tso;
    u32 hot, odd, pad; u64 check;                                       // băm của chính đầu này
} Head;
// Every record starts on a 16-byte boundary in a <=256 MiB mapping.
// That leaves 8 bits for a nonzero hash tag without growing the RAM index.
_Static_assert(FILE_MAX <= (1u << 28), "packed cache offset");
typedef struct { u64 base, size; u8 *map; u32 tail, room; int fd; bool writer; u32 *index, mask, count; } Store;
_Atomic u64 cache_hits, cache_saved;
static Store files[FILES]; static u32 nfiles;
static u64 setup; static char dir[1100]; static bool ready;

u64 cache_hash(u64 h, const void *p, size_t n) {
    const u8 *a = p; u64 v;
    h ^= n * 0x9e3779b97f4a7c15ull;
    for (; n >= 8; n -= 8, a += 8) { memcpy(&v, a, 8); u128 m = (u128)(h ^ v ^ 0xa0761d6478bd642full) * 0xe7037ed1a0b428dbull; h = (u64)m ^ (u64)(m >> 64); }
    if (n) { v = 0; memcpy(&v, a, n); u128 m = (u128)(h ^ v ^ 0x8ebc6af09c88c6e3ull) * 0x589965cc75374cc3ull; h = (u64)m ^ (u64)(m >> 64); }
    return h ^ h >> 29;
}
static u64 head_check(const Head *h) { return cache_hash(0x5649474cu, h, offsetof(Head, check)); }

// Bộ dịch là bản nào: build-id của trình liên kết; không có thì băm cả phần mã
typedef struct { u64 id, here; } Self_;
static int own_image(struct dl_phdr_info *i, size_t n, void *arg) {
    Self_ *s = arg; (void)n;
    bool mine = false; u64 text = 0, len = 0;
    for (int k = 0; k < i->dlpi_phnum; k++) {
        const ElfW(Phdr) *p = &i->dlpi_phdr[k]; u64 a = i->dlpi_addr + p->p_vaddr;
        if (p->p_type == PT_LOAD && s->here >= a && s->here < a + p->p_memsz) mine = true, text = a, len = p->p_filesz;
    }
    if (!mine) return 0;
    for (int k = 0; k < i->dlpi_phnum; k++) {
        const ElfW(Phdr) *p = &i->dlpi_phdr[k];
        if (p->p_type != PT_NOTE) continue;
        for (const u8 *q = (const u8 *)(i->dlpi_addr + p->p_vaddr), *end = q + p->p_memsz; q + 12 <= end; ) {
            u32 h[3]; memcpy(h, q, 12);
            u64 next = 12 + (((u64)h[0] + 3) & ~3ull) + (((u64)h[1] + 3) & ~3ull);
            if (next > (u64)(end - q)) break;
            if (h[2] == NT_GNU_BUILD_ID && h[0] == 4 && !memcmp(q + 12, "GNU", 4)) { s->id = cache_hash(1, q + 16, h[1]); return 1; }
            q += next;
        }
    }
    s->id = cache_hash(2, (const void *)text, len);
    return 1;
}
static bool make_dir(const char *p) { return !mkdir(p, 0700) || errno == EEXIST; }
// One directory scan per process, even when a large cache needs many evictions.
// Only consider names produced by file_open. Never follow symlinks or remove a
// file a writer owns. Missing, replaced or recently touched entries can wait.
enum { TRIM_LIMIT = 64 };
typedef struct {
    char name[17];
    ino_t ino;
    struct timespec touched;
} TrimFile;
static bool cache_entry(const char *p) {
    for (unsigned i = 0; i < 16; i++)
        if ((unsigned)(p[i] - '0') > 9 && (unsigned)(p[i] - 'a') > 5) return false;
    return !p[16];
}
static int trim_order(const TrimFile *a, const TrimFile *b) {
    if (a->touched.tv_sec != b->touched.tv_sec)
        return a->touched.tv_sec < b->touched.tv_sec ? -1 : 1;
    if (a->touched.tv_nsec != b->touched.tv_nsec)
        return a->touched.tv_nsec < b->touched.tv_nsec ? -1 : 1;
    return strcmp(a->name, b->name);
}
static void trim_to(u64 limit) {
    DIR *d = opendir(dir);
    if (!d) return;
    const int parent = dirfd(d);
    u64 total = 0;
    TrimFile oldest[TRIM_LIMIT];
    unsigned count = 0;
    for (struct dirent *e; (e = readdir(d)); ) {
        const char *name = e->d_name;
        if (!cache_entry(name)) continue;
        struct stat st;
        if (fstatat(parent, name, &st, AT_SYMLINK_NOFOLLOW) || !S_ISREG(st.st_mode)) continue;
        total += (u64)st.st_blocks * 512;
        if (!st.st_blocks) continue;
        TrimFile entry = { .ino = st.st_ino, .touched = st.st_mtim };
        memcpy(entry.name, name, sizeof entry.name);
        // Keep at most 64 candidates sorted by oldest access (futimens on open).
        unsigned lo = 0, hi = count;
        if (count == TRIM_LIMIT && trim_order(&entry, &oldest[TRIM_LIMIT-1]) >= 0) continue;
        while (lo < hi) {
            unsigned mid = (lo + hi) / 2;
            if (trim_order(&entry, &oldest[mid]) < 0) hi = mid;
            else lo = mid + 1;
        }
        unsigned last = count < TRIM_LIMIT ? count : TRIM_LIMIT-1;
        if (lo < last) memmove(oldest + lo + 1, oldest + lo, (last - lo) * sizeof entry);
        oldest[lo] = entry;
        if (count < TRIM_LIMIT) count++;
    }
    for (unsigned i = 0; total > limit && i < count; i++) {
        const TrimFile *e = &oldest[i];
        int fd = openat(parent, e->name, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
        if (fd < 0) continue;
        struct stat st;
        if (!flock(fd, LOCK_EX | LOCK_NB) && !fstat(fd, &st) && S_ISREG(st.st_mode) &&
            st.st_ino == e->ino && st.st_mtim.tv_sec == e->touched.tv_sec &&
            st.st_mtim.tv_nsec == e->touched.tv_nsec && !unlinkat(parent, e->name, 0)) {
            const u64 bytes = (u64)st.st_blocks * 512;
            total = total > bytes ? total - bytes : 0;
        }
        close(fd);
    }
    closedir(d);
}
void cache_start(u64 options) {
    Self_ s = { 0, (u64)&cache_start };
    dl_iterate_phdr(own_image, &s);
    if (!s.id) return;
    setup = cache_hash(s.id, &options, sizeof options);
    ready = true;
}
static bool place(void) { // thư mục chỉ biết được sau khi nt_core.c đọc VIGIL_ROOT
    static int state;
    if (state) return state > 0;
    if (!vg_root || !vg_root[0]) return false;
    state = -1;
    snprintf(dir, sizeof dir, "%s/.vigil", vg_root); if (!make_dir(dir)) return false;
    snprintf(dir, sizeof dir, "%s/.vigil/ma", vg_root); if (!make_dir(dir)) return false;
    trim_to(DIR_MAX);
    state = 1;
    return true;
}
static u32 spot(u64 rip, u32 tso_) { return (u32)(((rip << 3 | tso_) * 0x9e3779b97f4a7c15ull) >> 32); }
static u32 index_tag(u32 hash) {
    u32 tag = hash >> 24;
    return tag ? tag : 1;
}
static u32 index_at(u32 entry) { return (entry >> 8) << 4; }
static inline u32 *probe_index(Store *f, u32 hash, u64 rip, u32 tso_) {
    const u32 tag = index_tag(hash);
    for (u32 k = hash; ; k++) {
        u32 *e = &f->index[k & f->mask];
        if (!*e) return e;
        if ((u8)*e != tag) continue; // never fault in unrelated code on a tag mismatch
        const Head *o = (const Head *)(f->map + index_at(*e));
        if (o->rip == rip && o->tso == tso_) return e;
    }
}
static void put(Store *f, u32 at) {
    const Head *h = (const Head *)(f->map + at);
    u32 hash = spot(h->rip, h->tso);
    if (!f->index || (f->count + 1) * 2 > f->mask + 1) {
        // Regenerated blocks replace an existing key. At the 50% threshold,
        // avoid faulting every old header back in just to reinsert that key.
        if (f->index) {
            u32 *e = probe_index(f, hash, h->rip, h->tso);
            if (*e) { *e = (at << 4) | index_tag(hash); return; }
        }
        u32 n = f->index ? (f->mask + 1) * 2 : 1024;
        // Estimate two slots per KiB on reopen. Continue to grow for smaller records.
        if (!f->index) while (n < f->room / 512) n *= 2;
        u32 *t = calloc(n, sizeof *t);
        if (!t && !f->index && n > 1024) { n = 1024; t = calloc(n, sizeof *t); }
        if (!t) return;
        for (u32 i = 0; f->index && i <= f->mask; i++) {
            u32 old = f->index[i];
            if (!old) continue;
            const Head *o = (const Head *)(f->map + index_at(old));
            u32 k = spot(o->rip, o->tso);
            while (t[k & (n - 1)]) k++;
            t[k & (n - 1)] = old;
        }
        free(f->index);
        f->index = t; f->mask = n - 1;
    }
    u32 *e = probe_index(f, hash, h->rip, h->tso);
    if (!*e) f->count++;
    *e = (at << 4) | index_tag(hash);
}
static bool sane(const Head *h, u64 left) {
    if (h->magic != MAGIC || h->check != head_check(h) || h->size > left || h->size & 15) return false;
    u64 need = sizeof *h + (u64)h->bytes + h->nspan * sizeof(CacheSpan) + h->nfix * sizeof(CacheFix) + h->nlink * sizeof(CacheLink);
    if (h->odd & HAS_PAGE) need += sizeof(u64);
    return !(h->pad & 7) && need + h->pad <= h->size && !(h->bytes & 7) && h->tso <= ODD && h->slots <= h->bytes;
}
static bool file_open(Store *f, u64 k) {
    char p[1400]; snprintf(p, sizeof p, "%s/%016llx", dir, (unsigned long long)k);
    int fd = open(p, O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
    struct stat st;
    if (fd < 0) return false;
    if (fstat(fd, &st) || !S_ISREG(st.st_mode)) { close(fd); return false; }
    f->writer = !flock(fd, LOCK_EX | LOCK_NB);
    futimens(fd, NULL);
    f->map = mmap(NULL, FILE_MAX, PROT_READ | (f->writer ? PROT_WRITE : 0), MAP_SHARED | MAP_NORESERVE, fd, 0);
    if (f->map == MAP_FAILED) { f->map = NULL; close(fd); return false; }
    f->room = st.st_size > FILE_MAX ? FILE_MAX : (u32)st.st_size; f->room &= ~15u;
    f->fd = fd;
    while (f->tail + sizeof(Head) <= f->room) {
        const Head *h = (const Head *)(f->map + f->tail);
        if (!sane(h, f->room - f->tail)) break;
        put(f, f->tail);
        if (h->tso == ODD && jit_odd) jit_odd(h->rip);
        f->tail += h->size;
    }
    return true;
}
static Store *file_of(u64 rip, bool lookup) {
    if (!ready) return NULL;
    for (u32 k = 0; k < nfiles; k++) if (rip - files[k].base < files[k].size) return files[k].map ? &files[k] : NULL;
    if (!module_at || nfiles == FILES) return NULL;
    u64 base, size;
    if (wow_on) { Mod32 *m = wow_module_at ? wow_module_at((u32)rip) : NULL; if (!m) return NULL; base = m->base; size = m->size; }
    else { Module *m = module_at(rip); if (!m || m->builtin) return NULL; base = m->base; size = m->size; }
    if (size < 4096) return NULL;
    if (jit_pinned && vm_jit_page && vm_jit_page(base) <= 0) return NULL;
    Store *f = &files[nfiles];
    *f = (Store){ .base = base, .size = size, .fd = -1 };
    u64 k = cache_hash(setup, &f->base, 16);
    if (!memcmp((const void *)base, "MZ", 2)) k = cache_hash(k, (const void *)base, 1024);
    // Đầu lần tra chưa giữ kết quả readable nào. Nhả VM trong lúc quét mục lục.
    bool pause = lookup && jit_pinned && vm_jit_pin;
    if (pause) vm_jit_pin(false);
    bool ok = place();
    if (ok) { nfiles++; ok = file_open(f, k); }
    if (pause) vm_jit_pin(true);
    return ok ? f : NULL;
}
// Giữ cả băm đoạn cũ để vẫn phục hồi được khi trang khác ở ngoài đoạn.
static u64 page_key(const CacheSpan *s, u32 n, bool restore) {
    if (!jit_pinned || !opt_on(OPT_CPU_PAGEHASH) || wow_on || !pe_jit_sealed ||
        opt_on(OPT_CPU_MARK) || !n) return 0;
    u64 base = s[0].at & ~4095ull;
    for (u32 k = 0; k < n; k++)
        if (!s[k].len || s[k].at - base >= 4096 || s[k].len > 4096 - (s[k].at - base)) return 0;
    u64 *key = pe_jit_sealed(base);
    if (!key) return 0;
    if (!*key) {
        *key = cache_hash(base, (const void *)base, 4096);
        if (restore && cs_samples) atomic_fetch_add_explicit(&jit_reasons[JR_AFTER], 4096, memory_order_relaxed);
    } else if (restore) jit_note(JR_REUSE);
    return *key;
}
static bool source_hash(const CacheSpan *s, u32 n, bool (*readable)(u64), u64 *out) {
    u64 h = 7;
    for (u32 k = 0; k < n; k++) {
        if (!s[k].len || s[k].len > 1 << 16 || s[k].at + s[k].len <= s[k].at) return false;
        // Tính lại theo từng trang, kể cả khi DLL mới dùng lại địa chỉ cũ.
        u64 last = (s[k].at + s[k].len - 1) >> 12;
        for (u64 page = s[k].at >> 12; page <= last; page++) {
            if (readable && !readable(page << 12)) return false;
            if (pe_mark && !wow_on && opt_on(OPT_CPU_MARK)) {
                u64 key = pe_mark(page << 12, 0);
                h = cache_hash(h, &key, sizeof key);
            }
        }
        if (readable && cs_samples) atomic_fetch_add_explicit(&jit_reasons[JR_AFTER], s[k].len, memory_order_relaxed);
        h = cache_hash(h ^ s[k].at, (const void *)s[k].at, s[k].len);
    }
    *out = h;
    return true;
}
bool cache_find(u64 rip, u32 tso_, bool (*readable)(u64), Cached *o) {
    Store *f = file_of(rip, true);
    if (!f || !f->index) { jit_note(JR_NOFILE); return false; }
    u32 entry = *probe_index(f, spot(rip, tso_), rip, tso_);
    if (!entry) { jit_note(JR_NOKEY); return false; }
    u32 at = index_at(entry);
    const Head *h = (const Head *)(f->map + at); const u8 *p = (const u8 *)(h + 1); u64 s;
    if (!sane(h, f->room - at)) { jit_note(JR_CORRUPT); return false; }             // tệp có thể bị người khác sửa sau khi đọc mục lục
    *o = (Cached){ .rip = rip, .fd = f->fd, .offset = (u32)(p - f->map) + h->pad, .code = p + h->pad, .bytes = h->bytes, .hot = h->hot, .slots = h->slots, .nslot = h->nslot, .nspan = h->nspan, .nfix = h->nfix, .nlink = h->nlink, .tso = h->tso, .odd = h->odd & ~HAS_PAGE };
    o->span = (const CacheSpan *)(o->code + h->bytes); o->fix = (const CacheFix *)(o->span + h->nspan); o->link = (const CacheLink *)(o->fix + h->nfix);
    if (cache_hash(3, p, h->size - sizeof *h) != h->body) { jit_note(JR_CORRUPT); return false; }
    if (cs_samples) {
        u64 bytes = 0;
        for (u32 i = 0; i < h->nspan; i++) bytes += o->span[i].len;
        atomic_fetch_add_explicit(&jit_reasons[JR_BEFORE], bytes, memory_order_relaxed);
    }
    u64 page = 0;
    if (h->odd & HAS_PAGE) memcpy(&page, o->link + h->nlink, sizeof page);
    if (!page || page_key(o->span, h->nspan, true) != page) {
        if (!source_hash(o->span, h->nspan, readable, &s)) { jit_note(JR_UNREADABLE); return false; }
        if (s != h->source) { jit_note(JR_CHANGED); return false; }
    }
    atomic_fetch_add_explicit(&cache_hits, 1, memory_order_relaxed);
    return true;
}
void cache_add(const Cached *c) {
    Store *f = file_of(c->rip, false);
    if (!f || !f->writer) return;
    u32 pad = 0;
    if (!c->hot && c->slots >= 4096 && opt_on(OPT_CPU_MAP)) {
        long page = sysconf(_SC_PAGESIZE);
        if (page > 0 && page <= (long)c->slots)
            pad = (0u - f->tail - (u32)sizeof(Head)) & ((u32)page - 1);
    }
    u64 page_key_ = page_key(c->span, c->nspan, false);
    u32 size = (u32)(sizeof(Head) + pad + (page_key_ ? sizeof(u64) : 0) + c->bytes + c->nspan * sizeof(CacheSpan) + c->nfix * sizeof(CacheFix) + c->nlink * sizeof(CacheLink) + 15) & ~15u;
    if (f->tail + size > f->room) {
        u32 room = (f->tail + size + STEP - 1) & ~(STEP - 1u);
        if (room > FILE_MAX || posix_fallocate(f->fd, f->room, room - f->room)) { f->writer = false; return; } // hết đĩa: từ đây chỉ đọc. Xin chỗ trước nên ghi vào vùng ánh xạ không vấp lỗi
        f->room = room;
    }
    u8 *q = f->map + f->tail, *p = q + sizeof(Head);
    Head h = { .pad = pad, .size = size, .magic = MAGIC, .rip = c->rip, .bytes = c->bytes, .hot = c->hot, .slots = c->slots, .nslot = c->nslot, .nspan = c->nspan, .nfix = c->nfix, .nlink = c->nlink, .tso = c->tso, .odd = c->odd };
    if (!source_hash(c->span, c->nspan, NULL, &h.source)) return;
    if (page_key_) h.odd |= HAS_PAGE;
    memset(q, 0, sizeof h + pad); p += pad;
    const u32 one = c->hot ? c->hot : c->bytes;
    memcpy(p, c->code, one); if (one < c->bytes) memcpy(p + one, c->cold, c->bytes - one);
    p += c->bytes;
    memcpy(p, c->span, c->nspan * sizeof(CacheSpan)); p += c->nspan * sizeof(CacheSpan);
    memcpy(p, c->fix, c->nfix * sizeof(CacheFix)); p += c->nfix * sizeof(CacheFix);
    memcpy(p, c->link, c->nlink * sizeof(CacheLink)); p += c->nlink * sizeof(CacheLink);
    if (page_key_) { memcpy(p, &page_key_, sizeof page_key_); p += sizeof page_key_; }
    memset(p, 0, (size_t)(q + size - p));
    h.body = cache_hash(3, q + sizeof h, size - sizeof h);
    h.check = head_check(&h);
    atomic_thread_fence(memory_order_release);
    memcpy(q, &h, sizeof h);
    put(f, f->tail);
    f->tail += size;
    atomic_fetch_add_explicit(&cache_saved, 1, memory_order_relaxed);
}
void cache_odd(u64 rip) {
    Store *f = file_of(rip, false);
    if (!f || !f->writer) return;
    if (f->index && *probe_index(f, spot(rip, ODD), rip, ODD)) return;
    const CacheSpan one = { rip, 1, 0 };
    cache_add(&(Cached){ .rip = rip, .code = (const u8 *)&one, .span = &one, .nspan = 1, .tso = ODD });
}
