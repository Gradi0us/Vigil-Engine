// Bộ nhớ dưới 2 GB cho tiến trình 32 bit.
#define VG_PLAIN_MALLOC
#include "nt_wow.h"
#include <errno.h>
#ifndef MAP_FIXED_NOREPLACE
#define MAP_FIXED_NOREPLACE 0x100000
#endif

enum { LOW = 0x01000000, FROM = 0x20000000, TOP = 0x7e000000, STEP = 0x10000 };
static pthread_mutex_t map_mu = PTHREAD_MUTEX_INITIALIZER, heap_mu = PTHREAD_MUTEX_INITIALIZER;
static u64 cursor = FROM;

void *wow_mmap(size_t n, int prot, int flags, int fd, off_t off) {
    n = (n + STEP - 1) & ~(size_t)(STEP - 1);
    if (n >= TOP - LOW) { errno = ENOMEM; return MAP_FAILED; }
    pthread_mutex_lock(&map_mu);
    void *got = MAP_FAILED;
    u64 at = cursor, step = n / 4 > STEP ? (n / 4 + STEP - 1) & ~(u64)(STEP - 1) : STEP;
    for (int round = 0; round < 2; ) {
        if (at + n > TOP) { at = LOW; round++; continue; }
        void *p = mmap((void *)at, n, prot, flags | MAP_FIXED_NOREPLACE, fd, off);
        if (p == (void *)at) { got = p; cursor = at + n; break; }
        if (p != MAP_FAILED) munmap(p, n); // nhân cũ không biết cờ NOREPLACE: nó đặt ở chỗ khác
        else if (errno != EEXIST && errno != EINVAL && errno != EPERM) break;
        at += step;
    }
    pthread_mutex_unlock(&map_mu);
    if (got == MAP_FAILED) errno = ENOMEM;
    return got;
}

// Heap nhỏ theo cỡ: mỗi khối có 16 byte đầu. Từ 128 KB trở lên thì xin thẳng hệ điều hành.
typedef struct Head { u64 magic; u32 cls, size; } Head;
typedef struct Free { Head h; struct Free *next; } Free;
enum { CLASSES = 68, BIG = 1 << 17 }; // class_of trả tới 64
#define LIVE 0x57304c4f57ull
#define DEAD 0x44304c4f57ull
#define ALIAS 0x41304c4f57ull                // khối canh lề: size là khoảng cách ngược về khối thật
static Free *lists[CLASSES];
static u8 *chunk; static u32 chunk_left;

static u32 class_of(u32 n, u32 *cap) { // n gồm cả phần đầu. 16 byte một nấc tới 512, sau đó 4 nấc cho mỗi lần gấp đôi
    if (n <= 512) { u32 k = (n + 15) / 16; *cap = k * 16; return k; }
    int b = 31 - __builtin_clz(n - 1);                    // 2^b < n <= 2^(b+1)
    u32 q = (n - 1 - (1u << b)) >> (b - 2);
    *cap = (1u << b) + ((q + 1) << (b - 2));
    return 33 + (u32)(b - 9) * 4 + q;
}
static bool is_low(const void *p) { return (u64)p >= STEP && (u64)p < 1ull << 31; }
void *wow_malloc(size_t n) {
    if (n > TOP) { errno = ENOMEM; return NULL; }
    if (!n) n = 1;
    if (n + sizeof(Head) > BIG) {
        Head *h = wow_mmap(n + sizeof(Head), PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
        if (h == MAP_FAILED) return NULL;
        *h = (Head){ LIVE, CLASSES, (u32)(((n + sizeof(Head) + STEP - 1) & ~(size_t)(STEP - 1)) - sizeof(Head)) };
        return h + 1;
    }
    u32 cap, k = class_of((u32)(n + sizeof(Head)), &cap);
    pthread_mutex_lock(&heap_mu);
    Free *f = lists[k];
    if (f) lists[k] = f->next;
    else {
        if (chunk_left < cap) {
            u8 *m = wow_mmap(1 << 20, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
            if (m == MAP_FAILED) { pthread_mutex_unlock(&heap_mu); return NULL; }
            chunk = m; chunk_left = 1 << 20;
        }
        f = (Free *)chunk; chunk += cap; chunk_left -= cap;
    }
    f->h = (Head){ LIVE, k, cap - (u32)sizeof(Head) };
    pthread_mutex_unlock(&heap_mu);
    return &f->h + 1;
}
static void *real_block(void *p) { const Head *h = (const Head *)p - 1; return is_low(p) && !((u64)p & 15) && h->magic == ALIAS ? (u8 *)p - h->size : p; }
int wow_memalign(void **out, size_t align, size_t n); // như posix_memalign, trả lại bằng free
int wow_memalign(void **out, size_t align, size_t n) {
    if (align <= 16) align = 16;
    u8 *p = n > TOP ? NULL : wow_malloc(n + align + sizeof(Head));
    if (!p) return ENOMEM;
    u8 *q = (u8 *)(((u64)p + align - 1) & ~(u64)(align - 1));
    if (q != p) ((Head *)q)[-1] = (Head){ ALIAS, 0, (u32)(q - p) };
    *out = q;
    return 0;
}
static Head *head(const void *p) { Head *h = (Head *)p - 1; return is_low(p) && !((u64)p & 15) && h->magic == LIVE ? h : NULL; }
void wow_free(void *p) {
    if (!p) return;
    p = real_block(p);
    if (!is_low(p)) { free(p); return; }                  // khối libc cấp trước khi bật chế độ này, hoặc của realpath, getline
    Head *h = head(p);
    if (!h) return;
    h->magic = DEAD;
    if (h->cls == CLASSES) { munmap(h, h->size + sizeof(Head)); return; }
    pthread_mutex_lock(&heap_mu);
    Free *f = (Free *)h; f->next = lists[h->cls]; lists[h->cls] = f;
    pthread_mutex_unlock(&heap_mu);
}
size_t wow_usable(void *p) { if (p && real_block(p) != p) return wow_usable(real_block(p)) - (size_t)((u8 *)p - (u8 *)real_block(p)); Head *h = p ? head(p) : NULL; return h ? h->size : p && !is_low(p) ? malloc_usable_size(p) : 0; }
void *wow_calloc(size_t n, size_t k) {
    size_t t;
    if (__builtin_mul_overflow(n, k, &t)) { errno = ENOMEM; return NULL; }
    void *p = wow_malloc(t);
    if (p && head(p)->cls != CLASSES) memset(p, 0, t);
    return p;
}
void *wow_realloc(void *p, size_t n) {
    if (!p) return wow_malloc(n);
    size_t old = wow_usable(p);
    if (n <= old && n >= old / 2 && is_low(p)) return p;
    void *q = wow_malloc(n);
    if (!q) return NULL;
    memcpy(q, p, old < n ? old : n);
    wow_free(p);
    return q;
}
char *wow_strdup(const char *s) { size_t n = strlen(s) + 1; char *p = wow_malloc(n); return p ? memcpy(p, s, n) : NULL; }
char *wow_low_str(const char *s) { char *p = wow_strdup(s ? s : ""); if (!p) die("hết bộ nhớ thấp"); return p; }

// ---- số thay cho giá trị 64 bit ----
enum { TOKENS = 1 << 15, TOKEN_STEP = 32 };
static u64 token_base, tokens[TOKENS]; static u32 token_n = 1, token_hash[TOKENS * 2];
static pthread_mutex_t token_mu = PTHREAD_MUTEX_INITIALIZER;
u32 wow_token(u64 v) {
    pthread_mutex_lock(&token_mu);
    if (!token_base) { // vùng cấm đọc: chương trình mà đọc thật vào đó thì nhận lỗi truy cập, không đọc nhầm chỗ khác
        void *p = wow_mmap(TOKENS * TOKEN_STEP, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
        if (p == MAP_FAILED) die("hết bộ nhớ thấp");
        token_base = (u64)p;
    }
    u32 h = (u32)(v * 0x9e3779b97f4a7c15ull >> 48) & (TOKENS * 2 - 1), k;
    while ((k = token_hash[h]) && tokens[k] != v) h = (h + 1) & (TOKENS * 2 - 1);
    if (!k) {
        if (token_n == TOKENS) die("chương trình 32 bit cầm quá nhiều đối tượng của engine cùng lúc");
        k = token_n++; tokens[k] = v; token_hash[h] = k;
    }
    pthread_mutex_unlock(&token_mu);
    return (u32)(token_base + (u64)k * TOKEN_STEP);
}
bool wow_untoken(u32 t, u64 *v) {
    u64 off = t - token_base;
    if (!token_base || t < token_base || off >= TOKENS * TOKEN_STEP || off % TOKEN_STEP || off / TOKEN_STEP >= token_n) return false;
    *v = tokens[off / TOKEN_STEP];
    return true;
}
