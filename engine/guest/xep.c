// Mã x86-64 của riêng engine chạy trong phía Windows: qsort, bsearch và họ hàng, cùng vài hàm một dòng như tolower.
//
// Vì sao không viết bằng C của máy: mỗi lần so sánh sẽ phải rời mã đã dịch, vào C, rồi gọi ngược ra, đắt gấp trăm lần chính phép so.
// Ở đây hàm sắp xếp là mã Windows như mọi DLL khác, nên gọi hàm so sánh chỉ là một lệnh call. longjmp và ngoại lệ ném từ
// hàm so sánh đi qua bình thường, vì có đủ bảng gỡ khung (.pdata, .xdata) đi kèm.
//
// tools/makhach.py dịch tệp này bằng mingw rồi ghi các byte vào nt_crt_khach.h. Tệp này không nằm trong EXE nào.
// Không được dùng biến toàn cục, hằng số thực hay hàm ngoài: khối byte phải chạy được ở mọi địa chỉ.
typedef unsigned long long u64; typedef unsigned u32; typedef unsigned char u8; typedef unsigned long long size;
typedef int (*Cmp)(const void *, const void *); typedef int (*CmpS)(void *, const void *, const void *);
typedef u64 __attribute__((may_alias, aligned(1))) W8; typedef u32 __attribute__((may_alias, aligned(1))) W4;
#define IN static inline __attribute__((always_inline))
#define EXPORT __attribute__((used, noinline))

typedef struct { size w; void *fn, *ctx; } K;
IN int cmp(const K *k, int s, const u8 *a, const u8 *b) { return s ? ((CmpS)k->fn)(k->ctx, a, b) : ((Cmp)k->fn)(a, b); }
IN void swap(u8 *a, u8 *b, size w) {
    if (w == 8) { u64 t = *(W8 *)a; *(W8 *)a = *(W8 *)b; *(W8 *)b = t; return; }
    if (w == 4) { u32 t = *(W4 *)a; *(W4 *)a = *(W4 *)b; *(W4 *)b = t; return; }
    for (; w >= 8; w -= 8, a += 8, b += 8) { u64 t = *(W8 *)a; *(W8 *)a = *(W8 *)b; *(W8 *)b = t; }
    for (; w; w--, a++, b++) { u8 t = *a; *a = *b; *b = t; }
}

// Vun đống, chỉ khi phép chia quá lệch: giữ trần n log n
IN void sift(const K *k, int s, u8 *base, size i, size n) {
    for (size j; (j = 2 * i + 1) < n; i = j) {
        if (j + 1 < n && cmp(k, s, base + j * k->w, base + (j + 1) * k->w) < 0) j++;
        if (cmp(k, s, base + i * k->w, base + j * k->w) >= 0) return;
        swap(base + i * k->w, base + j * k->w, k->w);
    }
}
static __attribute__((noinline)) void heap(const K *k, int s, u8 *base, size n) {
    for (size i = n / 2; i-- > 0;) sift(k, s, base, i, n);
    for (size i = n; i-- > 1;) { swap(base, base + i * k->w, k->w); sift(k, s, base, 0, i); }
}
static __attribute__((noinline)) u8 *mid3(const K *k, int s, u8 *a, u8 *b, u8 *c) { // phần tử đứng giữa; không đổi chỗ gì
    if (cmp(k, s, a, b) <= 0) return cmp(k, s, b, c) <= 0 ? b : cmp(k, s, a, c) <= 0 ? c : a;
    return cmp(k, s, a, c) <= 0 ? a : cmp(k, s, b, c) <= 0 ? c : b;
}

// Quicksort chọn chốt kỹ, có trần n log n, cho đầu vào mà cách của Windows chia rất lệch. Tại chỗ: hàm so sánh có thể nhảy ra ngoài bất cứ lúc nào nên không được cấp vùng nhớ tạm.
static __attribute__((noinline)) void steady(u8 *base, size n, const K *k, int s) {
    const size w = k->w;
    struct { u8 *at; size n; int depth; } todo[64], *top = todo;
    int depth = 0;
    if (n < 2) return;
    { // đã xếp sẵn, hoặc xếp ngược, là trường hợp rất hay gặp: chỉ tốn n lần so
        u8 *p = base; size i = 1;
        while (i < n && cmp(k, s, p, p + w) <= 0) { p += w; i++; }
        if (i == n) return;
        if (i == 1) {
            for (i = 2, p += w; i < n && cmp(k, s, p, p + w) > 0; p += w) i++;
            if (i == n) { for (u8 *q = base; q < p; q += w, p -= w) swap(q, p, w); return; }
        }
    }
    for (size m = n; m; m >>= 1) depth += 2;
    for (;;) {
        while (n > 8) {
            if (!depth--) { heap(k, s, base, n); n = 0; break; }
            u8 *last = base + (n - 1) * w, *mid = base + (n >> 1) * w, *i, *j;
            if (n > 40) {
                size d = (n >> 3) * w;
                u8 *a = mid3(k, s, base, base + d, base + 2 * d), *b = mid3(k, s, mid - d, mid, mid + d), *c = mid3(k, s, last - 2 * d, last - d, last);
                mid = mid3(k, s, a, b, c);
            } else mid = mid3(k, s, base, mid, last);
            if (mid != base) swap(base, mid, w);        // chốt nằm ở đầu trong lúc chia
            for (i = base, j = last + w;;) {
                do i += w; while (i < last && cmp(k, s, i, base) < 0);
                do j -= w; while (j > base && cmp(k, s, j, base) > 0);
                if (i >= j) break;
                swap(i, j, w);
            }
            if (j != base) swap(base, j, w);
            size left = (size)(j - base) / w, right = n - left - 1;
            u8 *r = j + w;
            if (left < right) { top->at = r; top->n = right; n = left; } else { top->at = base; top->n = left; base = r; n = right; }
            top->depth = depth; top++;                  // cất phần lớn, làm phần nhỏ trước: chồng không quá log2(n)
        }
        for (u8 *e = base + n * w, *p = base + w; n > 1 && p < e; p += w)
            for (u8 *q = p; q > base && cmp(k, s, q - w, q) > 0; q -= w) swap(q - w, q, w);
        if (top == todo) return;
        top--; base = top->at; n = top->n; depth = top->depth;
    }
}
// Đúng dãy so sánh và đổi chỗ của CRT Windows: sort không ổn định, nên thứ tự các phần tử bằng nhau là thứ game thấy được (replay, sinh màn chơi
// theo hạt giống). Đoạn tới 8 phần tử thì chọn phần tử lớn nhất đưa về cuối; dài hơn thì chia theo trung vị của đầu, giữa, cuối.
// Khác Windows một chỗ: hai lần chia liên tiếp đều lệch hẳn (dãy hình chuông...) thì sang steady(), ở đó bản của Windows chậm gấp đôi trở lên.
// Hàm so sánh có thể nhảy ra ngoài bất cứ lúc nào nên không được cấp vùng nhớ tạm.
static __attribute__((noinline)) void sort(u8 *base, size n, const K *k, int s) {
    const size w = k->w;
    struct { u8 *lo, *hi; int bad; } todo[64], *top = todo;
    int bad = 0;
    if (n < 2) return;
    u8 *lo = base, *hi = base + (n - 1) * w;
    for (;;) {
        size count = (size)(hi - lo) / w + 1;
        if (count <= 8) {
            for (; hi > lo; hi -= w) {
                u8 *most = lo;
                for (u8 *p = lo + w; p <= hi; p += w) if (cmp(k, s, p, most) > 0) most = p;
                if (most != hi) swap(most, hi, w);
            }
        } else if (bad >= 2) steady(lo, count, k, s);
        else {
            u8 *mid = lo + (count / 2) * w, *i = lo, *j = hi;
            if (cmp(k, s, lo, mid) > 0) swap(lo, mid, w);
            if (cmp(k, s, lo, hi) > 0) swap(lo, hi, w);
            if (cmp(k, s, mid, hi) > 0) swap(mid, hi, w);
            for (;;) {
                if (mid > i) do i += w; while (i < mid && cmp(k, s, i, mid) <= 0);
                if (mid <= i) do i += w; while (i <= hi && cmp(k, s, i, mid) <= 0);
                do j -= w; while (j > mid && cmp(k, s, j, mid) > 0);
                if (j < i) break;
                if (i != j) swap(i, j, w);
                if (mid == j) mid = i;                  // chốt vừa bị dời
            }
            j += w;
            if (mid < j) do j -= w; while (j > mid && !cmp(k, s, j, mid));
            if (mid >= j) do j -= w; while (j > lo && !cmp(k, s, j, mid));
            size left = (size)(j - lo) / w, right = i < hi ? (size)(hi - i) / w : 0;
            bad = count >= 256 && (left < right ? left : right) < count / 64 ? bad + 1 : 0;
            // cất phần lớn, làm phần nhỏ trước: chồng không quá log2(n)
            if (j - lo >= hi - i) {
                if (lo < j) { top->lo = lo; top->hi = j; top->bad = bad; top++; }
                if (i < hi) { lo = i; continue; }
            } else {
                if (i < hi) { top->lo = i; top->hi = hi; top->bad = bad; top++; }
                if (lo < j) { hi = j; continue; }
            }
        }
        if (top == todo) return;
        top--; lo = top->lo; hi = top->hi; bad = top->bad;
    }
}
EXPORT void khach_qsort(void *base, size n, size w, void *fn) { if (base && w && fn) { K k = { w, fn, 0 }; sort(base, n, &k, 0); } }
EXPORT void khach_qsort_s(void *base, size n, size w, void *fn, void *ctx) { if (base && w && fn) { K k = { w, fn, ctx }; sort(base, n, &k, 1); } }

static __attribute__((noinline)) void *search(const u8 *key, const u8 *base, size n, const K *k, int s) {
    while (n) {
        const u8 *m = base + (n >> 1) * k->w;
        int r = cmp(k, s, key, m);
        if (!r) return (void *)m;
        if (r > 0) { base = m + k->w; n -= (n >> 1) + 1; } else n >>= 1;
    }
    return 0;
}
EXPORT void *khach_bsearch(const void *key, const void *base, size n, size w, void *fn) { K k = { w, fn, 0 }; return search(key, base, n, &k, 0); }
EXPORT void *khach_bsearch_s(const void *key, const void *base, size n, size w, void *fn, void *ctx) { K k = { w, fn, ctx }; return search(key, base, n, &k, 1); }

static __attribute__((noinline)) void *find(const u8 *key, u8 *base, u32 *n, const K *k, int s, int add) {
    u8 *p = base;
    for (u32 i = 0; i < *n; i++, p += k->w) if (!cmp(k, s, key, p)) return p;
    if (!add) return 0;
    for (size i = 0; i < k->w; i++) ((volatile u8 *)p)[i] = key[i];
    ++*n;
    return p;
}
EXPORT void *khach_lfind(const void *key, void *base, u32 *n, u32 w, void *fn) { K k = { w, fn, 0 }; return find(key, base, n, &k, 0, 0); }
EXPORT void *khach_lsearch(const void *key, void *base, u32 *n, u32 w, void *fn) { K k = { w, fn, 0 }; return find(key, base, n, &k, 0, 1); }
EXPORT void *khach_lfind_s(const void *key, void *base, u32 *n, size w, void *fn, void *ctx) { K k = { w, fn, ctx }; return find(key, base, n, &k, 1, 0); }
EXPORT void *khach_lsearch_s(const void *key, void *base, u32 *n, size w, void *fn, void *ctx) { K k = { w, fn, ctx }; return find(key, base, n, &k, 1, 1); }

// Hàm nhỏ tới mức riêng việc rời mã đã dịch đã đắt hơn chính nó. Giá trị trả về khớp bảng _pctype của nt_crt.c.
IN u32 up(int c) { return (u32)c - 'A' < 26; }
IN u32 low(int c) { return (u32)c - 'a' < 26; }
IN u32 num(int c) { return (u32)c - '0' < 10; }
EXPORT int khach_isupper(int c) { return up(c) ? 1 : 0; }
EXPORT int khach_islower(int c) { return low(c) ? 2 : 0; }
EXPORT int khach_isdigit(int c) { return num(c) ? 4 : 0; }
EXPORT int khach_isalpha(int c) { return up(c) ? 1 : low(c) ? 2 : 0; }
EXPORT int khach_isalnum(int c) { return up(c) ? 1 : low(c) ? 2 : num(c) ? 4 : 0; }
EXPORT int khach_isxdigit(int c) { return num(c) || ((u32)c | 32) - 'a' < 6 ? 0x80 : 0; }
EXPORT int khach_isspace(int c) { return c == 32 || (u32)c - 9 < 5 ? 8 : 0; }
EXPORT int khach_tolower(int c) { return up(c) ? c + 32 : c; }
EXPORT int khach_toupper(int c) { return low(c) ? c - 32 : c; }
EXPORT int khach_abs(int c) { return c < 0 ? (int)(0 - (u32)c) : c; }
EXPORT long long khach_llabs(long long c) { return c < 0 ? (long long)(0 - (u64)c) : c; }
