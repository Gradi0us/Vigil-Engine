// Phần của tệp mà hệ tệp Linux không có sẵn: thuộc tính DOS, giờ tạo, quyền chia sẻ giữa hai tiến trình, chờ xóa. Chỉ nt_core.c gộp tệp này.
#include <sys/xattr.h>
#include <sys/sysmacros.h>
#ifdef __ANDROID__
#include <android/api-level.h>
#endif

// ---- thuộc tính và giờ ----
// Thuộc tính ngoài READONLY, giờ tạo do chương trình đặt và giờ mà hệ tệp không giữ nổi nằm trong một xattr. Tệp có xattr thì mang thêm bit sticky,
// nên tệp thường không tốn lời gọi hệ thống nào. Hệ tệp không có xattr (thẻ nhớ): im lặng chỉ giữ READONLY như trước.
typedef struct { u32 magic, attr; u64 birth, write, host_write; } FileMeta; // birth, write: 0 là lấy của máy. write chỉ đúng khi giờ sửa của máy còn là host_write
enum { META_MAGIC = 0x31414656, META_STREAMS = 0x80000000 }; // META_STREAMS: có dòng dữ liệu phụ nằm cạnh
#define META_NAME "user.vigil.fa"
enum { FA_RO = 1, FA_HIDDEN = 2, FA_SYSTEM = 4, FA_DIR = 0x10, FA_ARCHIVE = 0x20, FA_NORMAL = 0x80, FA_TEMP = 0x100, FA_SPARSE = 0x200, FA_OFFLINE = 0x1000, FA_NOINDEX = 0x2000, FA_SET = 0x3127 };
typedef struct { struct stat st; u32 attr; u64 birth, access, write; } Look;

typedef struct { u32 mask, blksize; u64 attributes; u32 nlink, uid, gid; u16 mode, pad; u64 ino, size, blocks, attr_mask; struct { i64 sec; u32 ns; i32 pad; } at, bt, ct, mt; u32 rmaj, rmin, dmaj, dmin; u64 spare[14]; } Statx;
_Static_assert(sizeof(Statx) == 256, "struct statx");
static bool statx_usable(void) {
#ifdef __ANDROID__
    return android_get_device_api_level() >= 30; // trước Android 11 seccomp giết tiến trình gọi statx
#else
    return true;
#endif
}
// Như fstatat và thêm giờ tạo thật (0 nếu hệ tệp không biết)
static int stat_birth(int at, const char *path, int flags, struct stat *st, u64 *birth) {
    *birth = 0;
#ifdef SYS_statx
    static _Atomic bool absent;
    if (!atomic_load_explicit(&absent, memory_order_relaxed) && statx_usable()) {
        Statx x;
        if (!syscall(SYS_statx, at, path, flags, 0xfffu, &x)) {
            *st = (struct stat){ 0 };
            st->st_dev = makedev(x.dmaj, x.dmin); st->st_rdev = makedev(x.rmaj, x.rmin); st->st_ino = x.ino; st->st_mode = x.mode; st->st_nlink = x.nlink; st->st_uid = x.uid; st->st_gid = x.gid;
            st->st_size = (off_t)x.size; st->st_blocks = (blkcnt_t)x.blocks; st->st_blksize = (blksize_t)x.blksize;
            st->st_atim = (struct timespec){ x.at.sec, x.at.ns }; st->st_mtim = (struct timespec){ x.mt.sec, x.mt.ns }; st->st_ctim = (struct timespec){ x.ct.sec, x.ct.ns };
            if (x.mask & 0x800 && x.bt.sec > 0) *birth = ts_ft((struct timespec){ x.bt.sec, x.bt.ns });
            return 0;
        }
        if (errno != ENOSYS && errno != EPERM) return -1;
        atomic_store(&absent, true);
    }
#endif
    return fstatat(at, path, st, flags);
}
static bool meta_read(const char *host, int fd, const struct stat *st, FileMeta *m) {
    if (st->st_mode & S_ISVTX) {
        ssize_t n = fd >= 0 ? fgetxattr(fd, META_NAME, m, sizeof *m) : -1;
        if (n < 0 && host) n = getxattr(host, META_NAME, m, sizeof *m);
        if (n == sizeof *m && m->magic == META_MAGIC) return true;
    }
    *m = (FileMeta){ META_MAGIC, S_ISDIR(st->st_mode) ? 0 : FA_ARCHIVE, 0, 0, 0 };
    return false;
}
static u32 attr_from(const struct stat *st, const FileMeta *m) {
    u32 a = m->attr & (FA_SET | FA_SPARSE);
    if (S_ISDIR(st->st_mode)) a |= FA_DIR;
    if (!(st->st_mode & 0222)) a |= FA_RO;
    return a ? a : FA_NORMAL;
}
static void look_fill(Look *o, u64 birth, const char *host, int fd) {
    FileMeta m; meta_read(host, fd, &o->st, &m);
    o->attr = attr_from(&o->st, &m); o->access = ts_ft(o->st.st_atim); o->write = ts_ft(o->st.st_mtim);
    u64 c = ts_ft(o->st.st_ctim);
    o->birth = m.birth ? m.birth : birth ? birth : o->write < c ? o->write : c; // không biết giờ tạo: lấy giờ sớm nhất còn thấy
    if (m.write && m.host_write == ts_ft(o->st.st_mtim)) o->write = m.write;
}
static bool look_path(const char *host, Look *o) { // tệp mà liên kết trỏ tới, liên kết hỏng thì chính nó
    u64 b; if (stat_birth(AT_FDCWD, host, 0, &o->st, &b) && stat_birth(AT_FDCWD, host, AT_SYMLINK_NOFOLLOW, &o->st, &b)) return false;
    look_fill(o, b, host, -1); return true;
}
static bool look_file(const File *f, Look *o) {
    u64 b; if (f->fd < 0) { errno = EBADF; return false; }
    if (stat_birth(f->fd, "", AT_EMPTY_PATH, &o->st, &b)) return false;
    look_fill(o, b, f->host, f->fd); return true;
}
static bool look_in(const char *dir, const char *name, Look *o) {
    char b[PMAX + NAME_MAX + 1];
    return (size_t)snprintf(b, sizeof b, "%s/%s", strcmp(dir, "/") ? dir : "", name) < sizeof b && look_path(b, o);
}
// Ghi m và quyền ghi của tệp. fd < 0 thì dùng host. Trả 0 hoặc errno của phần READONLY; phần còn lại hỏng thì thôi
static int meta_write(const char *host, int fd, struct stat *st, const FileMeta *m, bool ro) {
    bool dir = S_ISDIR(st->st_mode), plain = (m->attr & ~(u32)(dir ? 0 : FA_RO)) == (dir ? 0u : (u32)FA_ARCHIVE) && !m->birth && !m->write, had = st->st_mode & S_ISVTX;
    mode_t mode = st->st_mode & 07777, want = mode;
    if (!dir) want = ro ? mode & ~0222u : mode & 0222 ? mode : mode | 0200;
    #define META_CHMOD(v) ((fd >= 0 && !fchmod(fd, v)) || (host && !chmod(host, v)))
    if (!plain) {
        if (!dir && !(mode & 0200)) (void)!META_CHMOD(mode | 0200); // xattr đòi quyền ghi
        if (!(fd >= 0 && !fsetxattr(fd, META_NAME, m, sizeof *m, 0)) && !(host && !setxattr(host, META_NAME, m, sizeof *m, 0))) { if (!had) plain = true; }
        else want |= S_ISVTX;
    } else if (had && !((fd >= 0 && !fremovexattr(fd, META_NAME)) || (host && !removexattr(host, META_NAME)))) had = false; // sticky này không phải của ta
    if (plain && had) want &= ~(mode_t)S_ISVTX;
    int e = 0; if ((want != mode || (!plain && !dir && !(mode & 0200))) && !META_CHMOD(want)) e = errno;
    #undef META_CHMOD
    if (!e) st->st_mode = (st->st_mode & ~07777u) | want;
    return e;
}
static int attr_store(const char *host, int fd, struct stat *st, u32 attr) { // attr: FILE_ATTRIBUTE_* chương trình muốn
    FileMeta m; meta_read(host, fd, st, &m); bool dir = S_ISDIR(st->st_mode);
    m.attr = (m.attr & (META_STREAMS | FA_SPARSE)) | (attr & FA_SET & ~(u32)(dir ? FA_TEMP : FA_RO));
    return meta_write(host, fd, st, &m, attr & FA_RO);
}

static int dot_name(const char *s) { return s[0] != '.' ? 0 : !s[1] ? 1 : s[1] == '.' && !s[2] ? 2 : 0; }

// ---- quyền chia sẻ giữa hai tiến trình ----
// Mỗi lần mở giữ khóa đọc OFD trên vài byte ở tận cùng dải địa chỉ của chính tệp: byte "đang dùng" và byte "không cho người khác dùng".
// Tiến trình bị giết thì kernel tự trả khóa. Thứ tự byte chọn sao cho kiểu mở thường gặp chỉ cần một khóa liền.
#ifndef F_OFD_GETLK
#define F_OFD_GETLK 36
#endif
// fopen "rb" (đọc, chia sẻ đọc ghi), đọc chỉ chia sẻ đọc, ghi và đọc ghi có chia sẻ: mỗi kiểu đúng một đoạn liền.
enum { SB_DENY_R, SB_DENY_W, SB_USE_R, SB_DENY_D, SB_USE_W, SB_USE_D, SB_N };
#define SHARE_AT ((off_t)(INT64_MAX - 15))
static u32 share_bits(u32 access, u32 share, u32 *test) { // trả các byte phải giữ; test: byte mà người khác không được giữ
    static const struct { u32 a, s; u8 use, deny; } k[3] = { { A_READ | A_EXEC, 1, SB_USE_R, SB_DENY_R }, { A_WRITE | A_APPEND, 2, SB_USE_W, SB_DENY_W }, { A_DELETE, 4, SB_USE_D, SB_DENY_D } };
    u32 hold = 0; *test = 0;
    if (!(access & (A_READ | A_EXEC | A_WRITE | A_APPEND | A_DELETE))) return 0;
    for (int i = 0; i < 3; i++) { if (access & k[i].a) { hold |= 1u << k[i].use; *test |= 1u << k[i].deny; } if (!(share & k[i].s)) { hold |= 1u << k[i].deny; *test |= 1u << k[i].use; } }
    return hold;
}
static bool share_probe(int fd, u32 test) { // true: có người giữ một trong các byte đó
    struct flock l = { .l_type = F_WRLCK, .l_whence = SEEK_SET, .l_start = SHARE_AT, .l_len = SB_N };
    if (!test || fcntl(fd, F_OFD_GETLK, &l) || l.l_type == F_UNLCK) return false;
    for (int i = 0; i < SB_N; i++) if (test & 1u << i) { l = (struct flock){ .l_type = F_WRLCK, .l_whence = SEEK_SET, .l_start = SHARE_AT + i, .l_len = 1 }; if (!fcntl(fd, F_OFD_GETLK, &l) && l.l_type != F_UNLCK) return true; }
    return false;
}
static bool share_take(int fd, u32 access, u32 share) { // false: tiến trình khác không cho
    u32 test, hold = share_bits(access, share, &test);
    for (int i = 0; i < SB_N; i++) if (hold & 1u << i) { int n = 1; while (hold & 1u << (i + n)) n++; struct flock l = { .l_type = F_RDLCK, .l_whence = SEEK_SET, .l_start = SHARE_AT + i, .l_len = n }; fcntl(fd, F_OFD_SETLK, &l); i += n; }
    return !share_probe(fd, test);
}
static void share_drop(int fd) { struct flock l = { .l_type = F_UNLCK, .l_whence = SEEK_SET, .l_start = SHARE_AT, .l_len = SB_N }; fcntl(fd, F_OFD_SETLK, &l); }
static bool share_other(const char *host, u32 access, u32 share) { // như share_take nhưng chỉ hỏi. true: không được
    int fd = open(host, O_RDONLY | O_CLOEXEC | O_NONBLOCK | O_NOCTTY); if (fd < 0) return false;
    u32 test; share_bits(access, share, &test); bool r = share_probe(fd, test); close(fd); return r;
}

// ---- chờ xóa ----
// Giữ file_mu. FileX.pend: tệp đã bị đánh dấu xóa, mất khi handle cuối đóng và không ai mở được nữa. FileX.gone: tên đã mất rồi (DeleteFile kiểu POSIX của Windows 11).
static _Atomic int pend_n;
static bool same_file(const File *g, const struct stat *st) { return g->host && g->ino == st->st_ino && g->dev == st->st_dev; }
static bool pending_at(const struct stat *st) { if (!atomic_load_explicit(&pend_n, memory_order_relaxed)) return false; for (File *g = files.next; g != &files; g = g->next) if (((FileX *)g)->pend && same_file(g, st)) return true; return false; }
static bool pending_look(const struct stat *st) { if (!atomic_load_explicit(&pend_n, memory_order_relaxed)) return false; LOCK(file_mu); bool r = pending_at(st); UNLOCK(file_mu); return r; }
static bool pending_parent(const char *host) { // tệp mới không được sinh ra trong thư mục đang chờ xóa
    char b[PMAX]; struct stat st; if (!atomic_load_explicit(&pend_n, memory_order_relaxed)) return false;
    snprintf(b, sizeof b, "%s", host); char *s = strrchr(b, '/'); if (!s || s == b) return false; *s = 0; return !stat(b, &st) && pending_at(&st);
}
static void pend_set(File *f, bool on) { FileX *x = (FileX *)f; if (x->pend == on) return; x->pend = on; atomic_fetch_add(&pend_n, on ? 1 : -1); }
static void pend_all(const struct stat *st, bool on) { for (File *g = files.next; g != &files; g = g->next) if (same_file(g, st)) pend_set(g, on); }
static void gone_all(const struct stat *st, const char *host) { // tên host vừa mất: các handle còn mở không được xóa nhầm tệp mới trùng tên
    for (File *g = files.next; g != &files; g = g->next) if (same_file(g, st) && !strcmp(g->host, host)) { pend_set(g, false); g->del = false; ((FileX *)g)->gone = true; }
}
static bool open_any(const struct stat *st) { for (File *g = files.next; g != &files; g = g->next) if (same_file(g, st)) return true; return false; }
static bool open_under(const char *dir) { size_t n = strlen(dir); for (File *g = files.next; g != &files; g = g->next) if (g->host && !((FileX *)g)->gone && !strncmp(g->host, dir, n) && g->host[n] == '/') return true; return false; }

// ---- khóa vùng chặn đọc ghi ----
static _Atomic int range_n; // số vùng LockFile đang giữ trong tiến trình
static bool range_meet(const Range *r, u64 off, u64 len) { return len && r->len && (off < r->off ? r->off - off < len : off - r->off < r->len); }
static bool range_blocks(const File *f, u64 off, u64 len, bool wr) {
    bool hit = false; LOCK(file_mu);
    for (File *g = files.next; g != &files && !hit; g = g->next) if (g->locks && g->ino == f->ino && g->dev == f->dev)
        for (Range *r = g->locks; r && !hit; r = r->next) hit = (g == f ? wr && !r->excl : wr || r->excl) && range_meet(r, off, len);
    UNLOCK(file_mu); return hit;
}

// ---- tệp đang được ánh xạ: không được cắt ngắn ----
typedef struct MapKey { struct MapKey *next; const Mapping *m; dev_t dev; ino_t ino; } MapKey;
static MapKey *map_keys; static _Atomic int map_key_n; MUTEX(map_key_mu);
static void map_key_add(const Mapping *m, const struct stat *st) { MapKey *k = malloc(sizeof *k); if (!k) return; LOCK(map_key_mu); *k = (MapKey){ map_keys, m, st->st_dev, st->st_ino }; map_keys = k; UNLOCK(map_key_mu); atomic_fetch_add(&map_key_n, 1); }
static void map_key_drop(const Mapping *m) {
    if (!atomic_load(&map_key_n)) return;
    MapKey *hit = NULL; LOCK(map_key_mu); for (MapKey **p = &map_keys; *p; p = &(*p)->next) if ((*p)->m == m) { hit = *p; *p = hit->next; break; } UNLOCK(map_key_mu);
    if (hit) { free(hit); atomic_fetch_sub(&map_key_n, 1); }
}
static bool map_holds(dev_t dev, ino_t ino, u64 size) { // cắt còn size byte thì có ánh xạ nào mất phần đuôi không
    if (!atomic_load_explicit(&map_key_n, memory_order_relaxed)) return false;
    bool r = false; LOCK(map_key_mu); for (MapKey *k = map_keys; k && !r; k = k->next) r = k->ino == ino && k->dev == dev && size < k->m->size; UNLOCK(map_key_mu); return r;
}

// ---- mẫu tên kiểu NT ----
// * mọi chuỗi. ? một ký tự. '<' như * nhưng không vượt dấu chấm cuối. '>' một ký tự, hoặc không gì cả ở dấu chấm và ở cuối. '"' dấu chấm, hoặc không gì cả ở cuối.
static bool name_match(const u16 *p, int pn, const u16 *s, int sn) {
    u8 a[2][1032]; int cur = 0, last = -1;
    if (pn > 1030) return false;
    for (int i = 0; i < sn; i++) if (s[i] == '.') last = i;
    memset(a, 0, sizeof a); a[0][0] = 1;
    for (int i = 0; i <= sn; i++) {
        u8 *now = a[cur], *next = a[cur ^ 1]; bool any = false; memset(next, 0, (size_t)pn + 1);
        for (int j = 0; j < pn; j++) if (now[j] && (p[j] == '*' || p[j] == '<' || (p[j] == '>' && (i == sn || s[i] == '.')) || (p[j] == '"' && i == sn))) now[j + 1] = 1;
        if (i == sn) return now[pn];
        for (int j = 0; j < pn; j++) if (now[j]) {
            if (p[j] == '*' || (p[j] == '<' && i != last)) next[j] = 1;
            else if (p[j] == '?' || (p[j] == '>' && s[i] != '.') || (p[j] == '"' && s[i] == '.') || (p[j] != '<' && p[j] != '>' && p[j] != '"' && up16(p[j]) == up16(s[i]))) next[j + 1] = 1;
            else continue;
            any = true;
        }
        if (!any) return false;
        cur ^= 1;
    }
    return false;
}
static int dos_pattern(const char *in, u16 *p) { // mẫu mà FindFirstFile nhận -> mẫu NT, như kernel32
    size_t bytes = strlen(in); bool dot = false;
    while (bytes && (in[bytes - 1] == ' ' || in[bytes - 1] == '.')) { dot |= in[bytes - 1] == '.' && !in[bytes]; bytes--; }
    if (!bytes) bytes = strlen(in);
    int n = (int)a2w(in, (i64)bytes, NULL, 0); if (n > 1000) return -1;
    a2w(in, (i64)bytes, p, 1001);
    if (n == 3 && p[0] == '*' && p[1] == '.' && p[2] == '*') { p[0] = '*'; return 1; }
    bool star = dot && n && p[n - 1] == '*';
    for (int i = 0; i < n; i++) {
        u16 ch = p[i], after = i + 1 < n ? p[i + 1] : 0;
        if (ch == '?') p[i] = '>';
        else if (ch == '.' && (after == '?' || after == '*')) p[i] = '"';
        else if (ch == '*' && after == '.') p[i] = '<';
    }
    if (star) p[n - 1] = '<';
    return n;
}

// ---- dòng dữ liệu phụ ----
static void names_free(char **v, int n);
// "a.txt:x" nằm trong tệp "a.txt:x" cạnh "a.txt" và bị giấu khỏi danh sách. Dấu ':' không thể có trong tên của Windows nên không đụng tên thật nào.
static char *stream_sep(const char *host) { const char *leaf = strrchr(host, '/'); leaf = leaf ? leaf + 1 : host; char *s = strchr(leaf, ':'); return s && s != leaf ? s : NULL; }
static bool stream_base(const char *host) { // tệp chủ phải có, và phải nhớ là có dòng phụ
    char b[PMAX]; struct stat st; FileMeta m; snprintf(b, sizeof b, "%s", host); *stream_sep(b) = 0;
    if (stat(b, &st)) { int fd = open(b, O_CREAT | O_RDWR | O_CLOEXEC, 0666); if (fd < 0) return false; fstat(fd, &st); close(fd); }
    meta_read(b, -1, &st, &m); if (!(m.attr & META_STREAMS)) { m.attr |= META_STREAMS; meta_write(b, -1, &st, &m, !S_ISDIR(st.st_mode) && !(st.st_mode & 0222)); }
    return true;
}
static char **streams_list(const char *host, int *n) { // tên các dòng phụ
    char d[PMAX]; snprintf(d, sizeof d, "%s", host); char *leaf = strrchr(d, '/'); *n = 0; if (!leaf) return NULL;
    *leaf++ = 0; size_t k = strlen(leaf); DIR *h = opendir(*d ? d : "/"); char **v = NULL; if (!h) return NULL;
    for (struct dirent *e; (e = readdir(h));) if (!strncmp(e->d_name, leaf, k) && e->d_name[k] == ':') { char **q = realloc(v, (size_t)(*n + 1) * sizeof *v); if (!q) break; v = q; v[(*n)++] = strdup(e->d_name + k + 1); }
    closedir(h); return v;
}
static u32 do_copy(const char *a, const char *b, bool keep);
static void streams_follow(const char *a, const char *b, bool move) { // b NULL: xóa
    int n; char **v = streams_list(a, &n), x[PMAX], y[PMAX];
    for (int i = 0; i < n; i++) { snprintf(x, sizeof x, "%s:%s", a, v[i]); if (!b) { unlink(x); continue; } snprintf(y, sizeof y, "%s:%s", b, v[i]); if (move) rename(x, y); else if (!do_copy(x, y, false)) stream_base(y); }
    names_free(v, n);
}
static bool in_drive_c(const char *host) { const size_t n = strlen(vg_root); return n && !strncmp(host, vg_root, n) && host[n] == '/'; } // chỉ ở ổ C mọi tên có ':' mới chắc là do ta tạo; ngoài đó có thể là tệp thật của người dùng ("12:30.txt")
static bool orphans_drop(const char *dir) { // chỉ còn dòng phụ của tệp đã mất (hệ tệp không có xattr để nhớ): với Windows thư mục này trống
    DIR *h = opendir(dir); bool ok = h != NULL; char p[PMAX + NAME_MAX + 2]; struct stat st; if (!h) return false;
    for (int pass = 0; pass < 2 && ok; pass++) { rewinddir(h); for (struct dirent *e; ok && (e = readdir(h));) { if (dot_name(e->d_name)) continue; snprintf(p, sizeof p, "%s/%s", dir, e->d_name); char *s = stream_sep(p); if (!s) { ok = false; break; } if (pass) unlink(p); else { *s = 0; ok = lstat(p, &st) && errno == ENOENT; } } }
    closedir(h); return ok;
}
// Tên như NUL, CON dẫn tới nút thiết bị của máy: chương trình không bao giờ được xóa, đổi tên hay đổi quyền nó. errno = EACCES
bool host_device(const char *host);
bool host_device(const char *host) { struct stat st; if (!strncmp(host, "/proc/self/fd/", 14) || (!lstat(host, &st) && (S_ISCHR(st.st_mode) || S_ISBLK(st.st_mode)))) { errno = EACCES; return true; } return false; }
int host_unlink(const char *host);
int host_unlink(const char *host) { return host_device(host) ? -1 : unlink(host); }
static int host_remove(const char *host, const struct stat *st) {
    if (S_ISCHR(st->st_mode) || S_ISBLK(st->st_mode)) { errno = EACCES; return -1; }
    FileMeta m; const bool streams = meta_read(host, -1, st, &m) && m.attr & META_STREAMS; int r = S_ISDIR(st->st_mode) ? rmdir(host) : unlink(host);
    if (r && S_ISDIR(st->st_mode) && errno == ENOTEMPTY) { if (in_drive_c(host) && orphans_drop(host)) r = rmdir(host); else errno = ENOTEMPTY; }
    if (!r && streams) streams_follow(host, NULL, false);
    return r;
}
