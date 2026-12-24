// Dò tên tệp không phân biệt hoa thường mà không phải đọc lại cả thư mục mỗi lần (io.thumuc). Chỉ nt_core.c gộp tệp này.
//
// Mỗi thư mục từng phải dò được nhớ danh sách tên trong một bảng băm. Mỗi lần dùng đều hỏi lại giờ sửa của thư mục (một lời gọi stat):
// ai thêm, xóa hay đổi tên tệp, kể cả tiến trình khác, thì giờ đó đổi và danh sách được đọc lại. Đồng hồ của hệ tệp chạy từng nấc, nên danh sách
// đọc ngay trong nấc vừa sửa chưa được tin: lần sau đọc lại.

typedef struct { char *host, *names; u32 *tab, mask, hash; u64 mtime, used; ino_t ino; dev_t dev; bool sure; } DirNames;
enum { DIRS_KEPT = 64, DIR_MAPS = 256 };
static DirNames dirs_kept[DIRS_KEPT]; static u64 dirs_clock;
static struct { char *typed, *real; } dir_map[DIR_MAPS];  // thư mục như chương trình gõ -> thư mục thật
MUTEX(dirs_mu);

static u32 name_hash(const char *s) { // theo chữ thường
    u32 h = 2166136261u;
    for (const u8 *p = (const u8 *)s; *p;) {
        u32 u = *p;
        if (u < 128) { p++; if (u >= 'A' && u <= 'Z') u += 32; } else { p += utf8_get(p, strlen((const char *)p), &u, NULL); if (u < 0x10000) u = lo16((u16)u); }
        h = (h ^ u) * 16777619u;
    }
    return h;
}
static void dir_names_free(DirNames *d) { free(d->host); free(d->names); free(d->tab); *d = (DirNames){ 0 }; }
static bool dir_names_read(DirNames *d, const char *dir, const struct stat *st) {
    struct timespec now; clock_gettime(CLOCK_REALTIME, &now);
    DIR *h = opendir(dir); if (!h) return false;
    size_t used = 1, cap = 4096, n = 0; char *names = malloc(cap);
    for (struct dirent *e; (e = readdir(h));) {
        size_t k = strlen(e->d_name) + 1;
        if (used + k > cap) names = realloc(names, cap = cap * 2 + k);
        memcpy(names + used, e->d_name, k); used += k; n++;
    }
    closedir(h);
    u32 size = 16; while (size < n * 2) size *= 2;
    u32 *tab = calloc(size, 4);
    if (!tab || !names) { free(tab); free(names); return false; }
    for (size_t at = 1; at < used; at += strlen(names + at) + 1) { u32 i = name_hash(names + at) & (size - 1); while (tab[i]) i = (i + 1) & (size - 1); tab[i] = (u32)at; } // trùng tên khác hoa thường: cái đọc trước đứng trước
    dir_names_free(d);
    i64 age = (now.tv_sec - st->st_mtim.tv_sec) * 1000000000ll + now.tv_nsec - st->st_mtim.tv_nsec;
    *d = (DirNames){ strdup(dir), names, tab, size - 1, name_hash(dir), ts_ns(st->st_mtim), 0, st->st_ino, st->st_dev, age > (st->st_mtim.tv_nsec % 1000000 ? 20000000ll : 2100000000ll) }; // FAT chỉ ghi giờ theo từng 2 giây
    return true;
}
// 1: có, tên thật nằm trong hit. 0: thư mục có mà không có tên đó. -1: không đọc được thư mục
static int dir_find(const char *dir, const char *name, char *hit, size_t cap) {
    struct stat st;
    if (!*dir) dir = "/";
    if (stat(dir, &st) || !S_ISDIR(st.st_mode)) return -1;
    u32 hash = name_hash(dir); int r = 0; DirNames *d = NULL, *old = dirs_kept; bool fresh = false;
    LOCK(dirs_mu);
    for (DirNames *k = dirs_kept; k < dirs_kept + DIRS_KEPT; k++) { if (k->host && k->hash == hash && !strcmp(k->host, dir)) { d = k; break; } if (k->used < old->used) old = k; }
    if (d && d->sure && d->mtime == ts_ns(st.st_mtim) && d->ino == st.st_ino && d->dev == st.st_dev) fresh = true;
    else if (!dir_names_read(d = d ? d : old, dir, &st)) r = -1;
    if (!r) {
        d->used = ++dirs_clock;
        for (u32 i = name_hash(name) & d->mask; d->tab[i]; i = (i + 1) & d->mask) if (!cmpi(d->names + d->tab[i], name)) { snprintf(hit, cap, "%s", d->names + d->tab[i]); r = 1; break; }
    }
    UNLOCK(dirs_mu);
    if (fresh) opt_count(OPT_IO_DIR, 1);
    return r;
}
static bool dir_map_get(const char *typed, char *real, size_t cap) {
    u32 i = name_hash(typed) % DIR_MAPS; bool ok = false;
    LOCK(dirs_mu); if (dir_map[i].typed && !strcmp(dir_map[i].typed, typed)) { snprintf(real, cap, "%s", dir_map[i].real); ok = true; } UNLOCK(dirs_mu);
    return ok;
}
static void dir_map_put(const char *typed, const char *real) {
    u32 i = name_hash(typed) % DIR_MAPS;
    LOCK(dirs_mu); if (!dir_map[i].typed || strcmp(dir_map[i].typed, typed) || strcmp(dir_map[i].real, real)) { free(dir_map[i].typed); free(dir_map[i].real); dir_map[i].typed = strdup(typed); dir_map[i].real = strdup(real); } UNLOCK(dirs_mu);
}
