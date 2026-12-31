// Phần mở rộng của kernel32 và ntdll: canh thư mục, ổ đĩa, bảng atom, chuỗi Rtl, bảng Nt cho section, tiến trình. Được nt_core.c chèn vào.

static u64 win_call(Cpu *c, const char *dll, const char *name, int n, const u64 *a) { u64 f = api_address(dll, name); if (!f) die("thiếu %s!%s", dll, name); return guest_call(c, f, n, a); }
#define WIN(name, ...) win_call(c, "kernel32", name, (int)(sizeof((u64[]){ __VA_ARGS__ }) / 8), (u64[]){ __VA_ARGS__ })

// ======== canh thư mục bằng inotify ========

typedef struct Note { struct Note *next; u32 action; char name[]; } Note;
typedef struct { int wd; char *rel; } WatchDir;
typedef struct DirWatch {
    struct DirWatch *next; File *f; int fd; u32 filter; bool tree, over;
    WatchDir *dirs; int dir_n, dir_cap; Note *head, **tail; u32 held;
    u8 *buf; u32 cap; u64 ov, fn; Obj *thread;      // một yêu cầu đang chờ
    Obj *signal;                                     // FindFirstChangeNotification: event được bật khi có đổi
} DirWatch;
static DirWatch *dir_watches; static pthread_mutex_t dir_mu = PTHREAD_MUTEX_INITIALIZER; static int watch_bell = -1;
void event_set(Obj *o); Obj *event_new(bool manual, bool set);
void thread_queue_apc(Obj *thread, u64 fn, int n, const u64 *a); // nt_thread.c
static u32 watch_mask(u32 f) { u32 m = IN_DELETE_SELF | IN_ONLYDIR; if (f & 3) m |= IN_CREATE | IN_DELETE | IN_MOVED_FROM | IN_MOVED_TO; if (f & 0x104) m |= IN_ATTRIB; if (f & 0x18) m |= IN_MODIFY | IN_CLOSE_WRITE; if (f & 0x20) m |= IN_ACCESS; if (f & 0x40) m |= IN_CREATE; return m; }
static bool is_subdir(int fd, const char *name) { struct stat st; return !fstatat(fd, name, &st, AT_SYMLINK_NOFOLLOW) && S_ISDIR(st.st_mode); } // hệ tệp không cho biết loại trong readdir
static void watch_dir(DirWatch *w, const char *rel, int depth) {
    char p[PMAX]; snprintf(p, sizeof p, "%s%s%s", w->f ? w->f->host : "", *rel ? "/" : "", rel); if (!w->f || depth > 40) return;
    int wd = inotify_add_watch(w->fd, p, watch_mask(w->filter) | (w->tree ? IN_CREATE | IN_MOVED_TO : 0)); if (wd < 0) { w->over = true; return; }
    int i = 0; while (i < w->dir_n && w->dirs[i].wd != wd) i++;
    if (i == w->dir_n) { if (i == w->dir_cap) { w->dir_cap = w->dir_cap ? w->dir_cap * 2 : 16; w->dirs = realloc(w->dirs, (size_t)w->dir_cap * sizeof *w->dirs); if (!w->dirs) die("hết bộ nhớ"); } w->dirs[w->dir_n++] = (WatchDir){ wd, strdup(rel) }; } else { free(w->dirs[i].rel); w->dirs[i].rel = strdup(rel); }
    if (!w->tree) return;
    DIR *d = opendir(p); if (!d) return;
    for (struct dirent *e; (e = readdir(d));) if ((e->d_type == DT_DIR || (e->d_type == DT_UNKNOWN && is_subdir(dirfd(d), e->d_name))) && strcmp(e->d_name, ".") && strcmp(e->d_name, "..")) { char r[PMAX]; snprintf(r, sizeof r, "%s%s%s", rel, *rel ? "/" : "", e->d_name); watch_dir(w, r, depth + 1); }
    closedir(d);
}
static void watch_note(DirWatch *w, u32 action, const char *rel, const char *name) {
    size_t n = strlen(rel) + strlen(name) + 2; if (w->held > 4096) { w->over = true; return; }
    Note *k = malloc(sizeof *k + n); k->next = NULL; k->action = action; snprintf(k->name, n, "%s%s%s", rel, *rel ? "/" : "", name); for (char *p = k->name; *p; p++) if (*p == '/') *p = '\\';
    if (action == 3) for (Note *q = w->head; q; q = q->next) if (!q->next && q->action == 3 && !strcmp(q->name, k->name)) { free(k); return; } // gộp các lần ghi liên tiếp
    *w->tail = k; w->tail = &k->next; w->held++;
}
static void watch_clear(DirWatch *w) { for (Note *k = w->head, *n; k; k = n) { n = k->next; free(k); } w->head = NULL; w->tail = &w->head; w->held = 0; }
static void watch_read(DirWatch *w) { // đọc hết sự kiện đang có
    char b[8192] __attribute__((aligned(8))); ssize_t n;
    while ((n = read(w->fd, b, sizeof b)) > 0) for (char *p = b; p < b + n;) {
        struct inotify_event *e = (void *)p, *x = (void *)(p + sizeof *e + e->len); bool more = (char *)x < b + n, dir = e->mask & IN_ISDIR; p = (char *)x;
        if (e->mask & IN_Q_OVERFLOW) { w->over = true; continue; }
        const char *rel = NULL; int at = -1; for (int i = 0; i < w->dir_n; i++) if (w->dirs[i].wd == e->wd) { rel = w->dirs[i].rel; at = i; }
        if (!rel) continue;
        if (e->mask & IN_IGNORED) { if (at > 0) { free(w->dirs[at].rel); w->dirs[at] = w->dirs[--w->dir_n]; } continue; }
        if (!e->len) continue;
        u32 names = dir ? w->filter & 2 : w->filter & 1; char sub[PMAX]; snprintf(sub, sizeof sub, "%s%s%s", rel, *rel ? "/" : "", e->name);
        if (e->mask & IN_MOVED_FROM && more && x->mask & IN_MOVED_TO && x->cookie == e->cookie) {
            const char *to = NULL; for (int i = 0; i < w->dir_n; i++) if (w->dirs[i].wd == x->wd) to = w->dirs[i].rel;
            if (names) { bool same = to == rel; watch_note(w, same ? 4 : 2, rel, e->name); watch_note(w, same ? 5 : 1, to ? to : "", x->name); }
            if (dir && w->tree) { snprintf(sub, sizeof sub, "%s%s%s", to ? to : "", to && *to ? "/" : "", x->name); watch_dir(w, sub, 0); }
            p += sizeof *x + x->len; continue;
        }
        if (e->mask & (IN_CREATE | IN_MOVED_TO)) { if (names || w->filter & 0x40) watch_note(w, 1, rel, e->name); if (dir && w->tree) watch_dir(w, sub, 0); }
        else if (e->mask & (IN_DELETE | IN_MOVED_FROM)) { if (names) watch_note(w, 2, rel, e->name); }
        else if (!dir) watch_note(w, 3, rel, e->name);
        else if (e->mask & IN_ATTRIB && w->filter & 0x104) watch_note(w, 3, rel, e->name);
    }
}
static u32 watch_fill(DirWatch *w, u8 *b, u32 cap) { // đổ vào FILE_NOTIFY_INFORMATION. 0 byte: có đổi nhưng không kể hết được, chương trình phải tự liệt kê lại
    u32 at = 0; u8 *last = NULL; if (w->over) { watch_clear(w); w->over = false; return 0; }
    while (w->head) {
        Note *k = w->head; u32 n = (u32)a2w(k->name, -1, NULL, 0) * 2; if (at + 12 + n > cap) { if (!last) watch_clear(w); break; }
        u8 *e = b + at; if (last) *(u32 *)(void *)last = (u32)(e - last); ((u32 *)(void *)e)[0] = 0; ((u32 *)(void *)e)[1] = k->action; ((u32 *)(void *)e)[2] = n; u16 *t = a2w_dup(k->name); memcpy(e + 12, t, n); free(t);
        last = e; at = (at + 12 + n + 3) & ~3u; if (!(w->head = k->next)) w->tail = &w->head; w->held--; free(k);
    }
    return last ? (u32)(last - b) + 12 + ((u32 *)(void *)last)[2] : 0;
}
static void watch_answer(DirWatch *w, u32 err) { // đang giữ dir_mu
    u32 n = err ? 0 : watch_fill(w, w->buf, w->cap); u64 ov = w->ov, fn = w->fn; Obj *t = w->thread; w->ov = 0; w->thread = NULL;
    if (fn) { ((Ov *)ov)->bytes = n; atomic_store((_Atomic u64 *)&((Ov *)ov)->internal, to_status(err)); thread_queue_apc(t, fn, 3, (u64[]){ err, n, ov }); obj_put(t); } else io_done(w->f, ov, err, n);
}
static void *dir_watch_main(void *a UNUSED) {
    extern void role_worker(void) __attribute__((weak)); if (role_worker) role_worker();
    for (;;) {
        struct pollfd p[257]; int n = 1; p[0] = (struct pollfd){ watch_bell, POLLIN, 0 };
        LOCK(dir_mu); for (DirWatch *w = dir_watches; w && n < 257; w = w->next) if (w->ov || w->signal) p[n++] = (struct pollfd){ w->fd, POLLIN, 0 }; UNLOCK(dir_mu);
        poll(p, (nfds_t)n, -1); u64 v; if (p[0].revents & POLLIN && read(watch_bell, &v, 8) != 8) continue;
        bool any = false; for (int i = 1; i < n; i++) any |= p[i].revents != 0;
        if (!any) continue;
        struct timespec t = { 0, 2000000 }; nanosleep(&t, NULL); // chờ một chút để gộp: Windows cũng báo theo cụm
        LOCK(dir_mu);
        for (DirWatch *w = dir_watches; w; w = w->next) if (w->ov || w->signal) { watch_read(w); if (!w->head && !w->over) continue; if (w->signal) { watch_clear(w); w->over = false; event_set(w->signal); } else watch_answer(w, 0); }
        UNLOCK(dir_mu);
    }
    return NULL;
}
static void watch_wake(void) { u64 one = 1; if (watch_bell >= 0 && write(watch_bell, &one, 8) < 0) {} }
static DirWatch *watch_new(File *f, u32 filter, bool tree, Obj *signal) { // đang giữ dir_mu
    if (watch_bell < 0) { pthread_t t; pthread_attr_t a; watch_bell = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK); pthread_attr_init(&a); pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED); sigset_t all, old; sigfillset(&all); pthread_sigmask(SIG_SETMASK, &all, &old); role_create(&t, &a, dir_watch_main, NULL); pthread_sigmask(SIG_SETMASK, &old, NULL); pthread_attr_destroy(&a); }
    int fd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC); if (fd < 0) return NULL;
    DirWatch *w = calloc(1, sizeof *w); w->f = f; w->fd = fd; w->filter = filter; w->tree = tree; w->tail = &w->head; w->signal = signal; watch_dir(w, "", 0); if (!w->dir_n) { close(fd); free(w); return NULL; } // chưa canh được chính thư mục gốc
    w->over = false; w->next = dir_watches; dir_watches = w; return w;
}
static void watch_free(DirWatch *w) { watch_clear(w); for (int i = 0; i < w->dir_n; i++) free(w->dirs[i].rel); free(w->dirs); close(w->fd); free(w); }
static void watch_file_gone(File *f) { // handle đóng: yêu cầu đang chờ kết thúc với lỗi hủy
    LOCK(dir_mu); for (DirWatch **p = &dir_watches, *w; (w = *p);) if (w->f == f && !w->signal) { *p = w->next; if (w->ov) watch_answer(w, 995); w->f = NULL; watch_free(w); } else p = &w->next; UNLOCK(dir_mu);
}
static int watch_cancel(File *f, u64 ov) { int n = 0; LOCK(dir_mu); for (DirWatch *w = dir_watches; w; w = w->next) if (w->f == f && w->ov && (!ov || w->ov == ov)) { watch_answer(w, 995); n++; } UNLOCK(dir_mu); return n; }
static u64 dir_changes(Cpu *c, u64 h, u8 *buf, u32 cap, bool tree, u32 filter, u32 *ret, u64 ov, u64 fn) {
    File *f = file_get(c, h, 0); if (!f) return 0;
    if (!(f->access & A_READ)) { obj_put(&f->o); return fail(c, E_ACCESS); } // FILE_LIST_DIRECTORY
    if (!f->dir || !f->host || !filter || filter & ~0x17fu) { obj_put(&f->o); return fail(c, E_PARAM); }
    if (((u64)buf & 3)) { obj_put(&f->o); return fail(c, 998); }
    LOCK(dir_mu); DirWatch *w = dir_watches; while (w && (w->f != f || w->signal)) w = w->next; // cây và bộ lọc giữ như lần gọi đầu, giống Windows
    if (!w && !(w = watch_new(f, filter, tree, NULL))) { UNLOCK(dir_mu); obj_put(&f->o); return fail(c, E_ACCESS); }
    if (w->ov) { UNLOCK(dir_mu); obj_put(&f->o); return fail(c, 170); } // mỗi handle một yêu cầu
    if (ov && f->flags & 0x40000000) {
        ((Ov *)ov)->bytes = 0; atomic_store((_Atomic u64 *)&((Ov *)ov)->internal, 0x103); u64 ev = ((Ov *)ov)->event & ~1ull; if (!fn && ev) { u64 a = ev; UNLOCK(dir_mu); WIN("ResetEvent", a); LOCK(dir_mu); }
        w->buf = buf; w->cap = cap; w->fn = fn; w->ov = ov; w->thread = fn ? handle_get(~0ull - 1, OBJ_THREAD) : NULL; watch_read(w); if (w->head || w->over) watch_answer(w, 0); UNLOCK(dir_mu); watch_wake(); obj_put(&f->o); return 1;
    }
    for (;;) { watch_read(w); if (w->head || w->over) break; UNLOCK(dir_mu); wait_objs(0, NULL, false, mono_ns() + 5000000, false); LOCK(dir_mu); w = dir_watches; while (w && (w->f != f || w->signal)) w = w->next; if (!w) { UNLOCK(dir_mu); obj_put(&f->o); return fail(c, 995); } }
    u32 n = watch_fill(w, buf, cap); UNLOCK(dir_mu); if (ret) *ret = n; obj_put(&f->o); return 1;
}
F(ReadDirectoryChangesW) { return dir_changes(c, arg(c, 0), P(u8, 1), U32(2), U32(3), U32(4), P(u32, 5), arg(c, 6), arg(c, 7)); }
F(ReadDirectoryChangesExW) { return U32(8) == 1 ? dir_changes(c, arg(c, 0), P(u8, 1), U32(2), U32(3), U32(4), P(u32, 5), arg(c, 6), arg(c, 7)) : fail(c, E_PARAM); }
AW(FindFirstChangeNotification) {
    STR(p, 0); char h[PMAX]; struct stat st; if (!host_of(c, p, h)) return BAD_HANDLE; if (stat(h, &st)) return failv(c, path_err(h), BAD_HANDLE); if (!S_ISDIR(st.st_mode)) return failv(c, 267, BAD_HANDLE); if (!U32(2) || U32(2) & ~0x17fu) return failv(c, E_PARAM, BAD_HANDLE);
    Obj *e = event_new(true, false); File *f = calloc(1, sizeof *f); f->host = strdup(h); LOCK(dir_mu); DirWatch *k = watch_new(f, U32(2), U32(1), e); UNLOCK(dir_mu); if (!k) { free(f->host); free(f); obj_put(e); return failv(c, E_ACCESS, BAD_HANDLE); } // f chỉ để giữ đường dẫn
    obj_ref(e); watch_wake(); return handle_new(e);
}
F(FindNextChangeNotification) { Obj *e = handle_get(arg(c, 0), OBJ_EVENT); if (!e) return 0; obj_put(e); return WIN("ResetEvent", arg(c, 0)); }
F(FindCloseChangeNotification) {
    if (arg(c, 0) == BAD_HANDLE) return 1; // cùng đường với CloseHandle(-1)
    Obj *e = handle_get(arg(c, 0), OBJ_EVENT); DirWatch *hit = NULL; if (!e) return 0; LOCK(dir_mu); for (DirWatch **p = &dir_watches; *p; p = &(*p)->next) if ((*p)->signal == e) { hit = *p; *p = hit->next; break; } UNLOCK(dir_mu); obj_put(e);
    if (!hit) return fail(c, E_HANDLE);
    free(hit->f->host); free(hit->f); watch_free(hit); obj_put(e); return handle_close(arg(c, 0));
}
// ReadFileEx, WriteFileEx: tệp trên đĩa xong ngay, ống thì chờ io_done
typedef struct ExIo { struct ExIo *next; u64 ov, fn; Obj *thread; } ExIo;
static ExIo *ex_ios; static pthread_mutex_t ex_mu = PTHREAD_MUTEX_INITIALIZER; static _Atomic int ex_count;
static bool ex_finish(u64 ov, u32 err, u32 n) { // trả true nếu yêu cầu này báo bằng hàm hoàn tất
    if (!atomic_load(&ex_count)) return false;
    ExIo *hit = NULL; LOCK(ex_mu); for (ExIo **p = &ex_ios; *p; p = &(*p)->next) if ((*p)->ov == ov) { hit = *p; *p = hit->next; atomic_fetch_sub(&ex_count, 1); break; } UNLOCK(ex_mu); if (!hit) return false;
    if (main_module && strstr(main_module->name, "setup") && getenv("VIGIL_HISTORY")) {
        static _Atomic u32 rows;
        if (atomic_fetch_add_explicit(&rows, 1, memory_order_relaxed) < 160)
            fprintf(stderr, "[R1823] completion error=%u bytes=%u\n", err, n);
    }
    thread_queue_apc(hit->thread, hit->fn, 3, (u64[]){ err, n, ov }); obj_put(hit->thread); free(hit); return true;
}
static u64 rw_ex(Cpu *c, bool wr) {
    Ov *ov = P(Ov, 3); u64 fn = arg(c, 4), ev; u32 n = 0; if (!ov || !fn) return fail(c, E_PARAM);
    File *f = file_get(c, arg(c, 0), 0); if (!f) return 0; const u32 have = f->access; obj_put(&f->o); // handle đồng bộ cũng dùng được: xong ngay rồi mới gọi hàm hoàn tất
    if (!(have & (wr ? A_WRITE | A_APPEND : A_READ | A_EXEC))) return fail(c, E_ACCESS);
    ExIo *x = malloc(sizeof *x); *x = (ExIo){ NULL, (u64)ov, fn, handle_get(~0ull - 1, OBJ_THREAD) }; LOCK(ex_mu); x->next = ex_ios; ex_ios = x; atomic_fetch_add(&ex_count, 1); UNLOCK(ex_mu);
    ev = ov->event; ov->event = 0; u64 r = file_rw(c, arg(c, 0), P(void, 1), U32(2), &n, ov, wr); u32 e = r ? 0 : get_err(c); ov->event = ev; // hEvent là của chương trình khi dùng hàm hoàn tất
    if (!r && e == 997) { set_err(c, 0); return 1; }
    if (r || e == E_EOF) { ex_finish((u64)ov, e, (u32)ov->bytes); return r ? 1 : (set_err(c, 0), 1); }
    LOCK(ex_mu); for (ExIo **p = &ex_ios; *p; p = &(*p)->next) if ((*p)->ov == (u64)ov) { ExIo *k = *p; *p = k->next; atomic_fetch_sub(&ex_count, 1); obj_put(k->thread); free(k); break; } UNLOCK(ex_mu); return fail(c, e);
}
F(ReadFileEx) { return rw_ex(c, false); }
F(WriteFileEx) { return rw_ex(c, true); }
static u64 scatter(Cpu *c, bool wr) { // mỗi mảnh đúng một trang, chỉ cho handle bất đồng bộ không qua bộ đệm
    const u64 *seg = P(u64, 1); const u32 n = U32(2); u32 at = 0, err = 0; Ov *ov = P(Ov, 4);
    if (!ov || !seg) return fail(c, E_PARAM);
    const u64 base = (u64)ov->off_hi << 32 | ov->off; File *f = file_get(c, arg(c, 0), wr ? A_WRITE : A_READ); if (!f) return 0;
    if (n % 512 || base % 512 || base >> 63 || f->type != FT_DISK || f->dir || (f->flags & 0x60000000) != 0x60000000) { obj_put(&f->o); return fail(c, E_PARAM); }
    while (at < n) {
        const u32 k = n - at < PG ? n - at : PG; ssize_t r = fd_io(f->fd, (void *)seg[at / PG], k, (i64)(base + at), wr);
        if (r < 0) { err = errno == EFAULT && wr ? 1784 : errno_to_win(errno); break; }
        at += (u32)r; if (r < (ssize_t)k) break;
    }
    if (!err && !at && n && !wr) err = E_EOF;
    if (wr && at) file_written(f);
    io_done(f, (u64)ov, err, at); obj_put(&f->o);
    return err ? fail(c, err == E_EOF ? E_PENDING : err) : 1;
}
F(ReadFileScatter) { return scatter(c, false); }
F(WriteFileGather) { return scatter(c, true); }

// ======== ổ đĩa, tệp ========

static const char vol_c[] = "\\\\?\\Volume{56474c00-0000-0000-0000-000000000043}\\", vol_z[] = "\\\\?\\Volume{56474c00-0000-0000-0000-00000000005a}\\";
enum { FIND_VOL = 0x564F4C };
AW(FindFirstVolume) { if (U32(1) < sizeof vol_c) return failv(c, 206, BAD_HANDLE); str_out(P(void, 0), U32(1), vol_c, w); u64 h = bare_object(); Obj *o = handle_get(h, OBJ_OTHER); obj_put(o); return h; }
AW(FindNextVolume) { static __thread u64 done; if (done == arg(c, 0)) { done = 0; return fail(c, E_NOMOREFILES); } if (U32(2) < sizeof vol_z) return fail(c, 206); str_out(P(void, 1), U32(2), vol_z, w); done = arg(c, 0); return 1; }
F(FindVolumeClose) { return handle_close(arg(c, 0)); }
AW(GetVolumePathNamesForVolumeName) {
    STR(v, 0);
    const char *root = v && !cmpi(v, vol_c) ? "C:\\" : v && !cmpi(v, vol_z) ? "Z:\\" : NULL;
    const u32 cap = U32(2), needed = 5; // drive, colon, backslash, two NULs
    if (!root) return fail(c, E_NOFILE);
    if (P(u32, 3)) *P(u32, 3) = needed;
    if (!arg(c, 1)) return fail(c, cap ? E_PARAM : E_MOREDATA);
    // The W entry point copies a bounded prefix even for a short MULTI_SZ.
    // The A entry point reserves one byte to terminate that prefix.
    u32 n = cap < needed ? cap : needed;
    if (w) {
        for (u32 i = 0; i < n; ++i) P(u16, 1)[i] = i < 3 ? (u8)root[i] : 0;
    } else if (n) {
        memset(P(char, 1), 0, n);
        memcpy(P(char, 1), root, n < 4 ? n - 1 : 3);
    }
    return cap < needed ? fail(c, E_MOREDATA) : 1;
}
AW(SetVolumeMountPoint) { (void)w; return fail(c, E_ACCESS); }
AW(DeleteVolumeMountPoint) { (void)w; return fail(c, E_ACCESS); }
AW(DefineDosDevice) { (void)w; return fail(c, E_ACCESS); }
// Danh sách lập sẵn cho FindFirstFileNameW và FindFirstStreamW, đóng bằng FindClose
typedef struct { Obj o; int n, i; char **names; u64 *size; } NameList;
static void name_list_free(Obj *o) { NameList *l = (NameList *)o; names_free(l->names, l->n); free(l->size); free(l); }
static void name_list_add(NameList *l, const char *s, u64 size) { l->names = realloc(l->names, (size_t)(l->n + 1) * sizeof *l->names); l->size = realloc(l->size, (size_t)(l->n + 1) * 8); if (!l->names || !l->size) die("hết bộ nhớ"); l->size[l->n] = size; l->names[l->n++] = strdup(s); }
static NameList *name_list_new(void) { NameList *l = calloc(1, sizeof *l); obj_init(&l->o, OBJ_FIND, name_list_free); return l; }
static NameList *name_list_get(Cpu *c, u64 h) { NameList *l = (NameList *)handle_get(h, OBJ_FIND); if (l && l->o.destroy != name_list_free) { obj_put(&l->o); set_err(c, E_HANDLE); l = NULL; } return l; }
static u32 link_name(NameList *l, u16 *out, u32 *cap) {
    if (l->i >= l->n) return E_EOF;
    const u32 n = (u32)a2w(l->names[l->i], -1, NULL, 0) + 1, have = *cap; *cap = n; if (have < n) return E_MOREDATA;
    a2w(l->names[l->i++], -1, out, n); return 0;
}
F(FindFirstFileNameW) { // chỉ tìm các liên kết cứng nằm cùng thư mục: Linux không cho biết chúng ở đâu
    bool w = true; STR(p, 0); char h[PMAX], t[PMAX + NAME_MAX + 2]; struct stat st, other; if (!host_of(c, p, h)) return BAD_HANDLE; if (stat(h, &st)) return failv(c, path_err(h), BAD_HANDLE);
    NameList *l = name_list_new(); path_win(h, t, sizeof t); name_list_add(l, t + 2, 0);
    if (st.st_nlink > 1 && !S_ISDIR(st.st_mode)) {
        char d[PMAX]; snprintf(d, sizeof d, "%s", h); char *leaf = strrchr(d, '/'); *leaf++ = 0; DIR *dir = opendir(*d ? d : "/");
        for (struct dirent *e; dir && (e = readdir(dir));) if (e->d_ino == st.st_ino && strcmp(e->d_name, leaf)) { snprintf(t, sizeof t, "%s/%s", d, e->d_name); if (stat(t, &other) || other.st_ino != st.st_ino || other.st_dev != st.st_dev) continue; char q[PMAX]; path_win(t, q, sizeof q); name_list_add(l, q + 2, 0); }
        if (dir) closedir(dir);
    }
    u32 e = link_name(l, P(u16, 3), P(u32, 2)); if (e) { obj_put(&l->o); return failv(c, e, BAD_HANDLE); }
    return handle_new(&l->o);
}
F(FindNextFileNameW) { NameList *l = name_list_get(c, arg(c, 0)); if (!l) return 0; u32 e = link_name(l, P(u16, 2), P(u32, 1)); obj_put(&l->o); return e ? fail(c, e) : 1; }
static bool stream_next(NameList *l, u8 *out) { if (l->i >= l->n) return false; memcpy(out, &l->size[l->i], 8); a2w(l->names[l->i++], -1, (u16 *)(void *)(out + 8), 296); return true; }
F(FindFirstStreamW) {
    bool w = true; STR(p, 0); char h[PMAX], t[PMAX + NAME_MAX + 2]; struct stat st; FileMeta m; int n = 0;
    if (U32(1) || arg(c, 3)) return failv(c, E_PARAM, BAD_HANDLE);
    if (!host_of(c, p, h)) return BAD_HANDLE;
    if (stat(h, &st)) return failv(c, path_err(h), BAD_HANDLE);
    NameList *l = name_list_new(); if (!S_ISDIR(st.st_mode)) name_list_add(l, "::$DATA", (u64)st.st_size);
    char **v = meta_read(h, -1, &st, &m) && m.attr & META_STREAMS ? streams_list(h, &n) : NULL;
    for (int i = 0; i < n; i++) { snprintf(t, sizeof t, "%s:%s", h, v[i]); if (stat(t, &st)) continue; snprintf(t, sizeof t, ":%s:$DATA", v[i]); name_list_add(l, t, (u64)st.st_size); }
    names_free(v, n);
    if (!stream_next(l, P(u8, 2))) { obj_put(&l->o); return failv(c, E_EOF, BAD_HANDLE); }
    return handle_new(&l->o);
}
F(FindNextStreamW) { NameList *l = name_list_get(c, arg(c, 0)); if (!l) return 0; bool ok = stream_next(l, P(u8, 1)); obj_put(&l->o); return ok ? 1 : fail(c, E_EOF); }
F(OpenFileById) { return failv(c, E_NOTSUPPORTED, BAD_HANDLE); }
F(CopyFile2) {
    bool w = true; char ha[PMAX], hb[PMAX]; STR(a, 0); STR(b, 1); const u32 *x = P(u32, 2); CopyHook k = { c, 0, 0, NULL, 0, 0 };
    if (x && x[0] < 32) return 0x80070057u;
    if (!host_of(c, a, ha) || !host_of(c, b, hb)) return 0x80070003u;
    if (x) k.cancel = *(const i32 *const *)(const void *)(x + 2);
    u32 e = bad_name(b) ? E_NAME : do_copy_hook(ha, hb, x && x[1] & 1, k.cancel ? &k : NULL); return e ? 0x80070000u | e : 0;
}
AW(NeedCurrentDirectoryForExePath) { (void)w; return 1; }
AW(CheckNameLegalDOS8Dot3) { STR(p, 0); size_t n = strcspn(p, "."), m = p[n] ? strlen(p + n + 1) : 0; *P(u32, 4) = n && n <= 8 && m <= 3 && !strpbrk(p, " \"*+,/:;<=>?[\\]|") && (!m || !strchr(p + n + 1, '.')); if (P(u32, 3)) *P(u32, 3) = strchr(p, ' ') != NULL; return 1; }
AW(SetFileShortName) { (void)w; return fail(c, 305); }
AW(CreateMailslot) { (void)w; return failv(c, E_NOTSUPPORTED, BAD_HANDLE); }
// LZEXPAND: tệp không nén thì đọc thẳng; tệp SZDD thì từ chối
AW(LZOpenFile) { (void)w; u64 h = w ? WIN("CreateFileW", arg(c, 0), U32(2) & 3 ? 0xC0000000u : 0x80000000u, 3, 0, U32(2) & 0x1000 ? 2 : 3, 0, 0) : WIN("CreateFileA", arg(c, 0), U32(2) & 3 ? 0xC0000000u : 0x80000000u, 3, 0, U32(2) & 0x1000 ? 2 : 3, 0, 0); return h == BAD_HANDLE ? (u64)-1 : h; }
F(LZInit) { int fd = handle_fd(arg(c, 0)); u8 b[8]; if (fd < 0) return (u64)-1; return pread(fd, b, 8, 0) == 8 && !memcmp(b, "SZDD\x88\xf0\x27\x33", 8) ? (u64)-8 : arg(c, 0); }
F(LZClose) { handle_close(arg(c, 0)); return 0; }
F(LZRead) { u32 n = 0; return WIN("ReadFile", arg(c, 0), arg(c, 1), U32(2), (u64)&n, 0) ? n : (u64)-3; }
F(LZSeek) { return (u32)WIN("SetFilePointer", arg(c, 0), U32(1), 0, U32(2)); }
F(LZCopy) { int a = handle_fd(arg(c, 0)), b = handle_fd(arg(c, 1)); char t[65536]; i64 all = 0; ssize_t n; if (a < 0) return (u64)-1; if (b < 0) return (u64)-2; while ((n = read(a, t, sizeof t)) > 0) { if (write(b, t, (size_t)n) != n) return (u64)-4; all += n; } return n < 0 ? (u64)-3 : (u64)all; }

// ======== tiến trình, NUMA, bộ nhớ, công cụ ========

F(DebugBreak) { u64 a[4] = { 0x80000003u, 0, 0, 0 }; return win_call(c, "kernel32", "RaiseException", 4, a); }
#define f_DbgBreakPoint f_DebugBreak
#define f_DbgUserBreakPoint f_DebugBreak
F(DebugBreakProcess) { return fail(c, E_ACCESS); }
F(DebugActiveProcess) { return fail(c, E_ACCESS); }
F(DebugActiveProcessStop) { return fail(c, E_ACCESS); }
F(DebugSetProcessKillOnExit) { return fail(c, E_HANDLE); }
F(WaitForDebugEvent) { u32 ms = U32(1); WIN("Sleep", ms < 1000 ? ms : 1000); return fail(c, 121); }
#define f_WaitForDebugEventEx f_WaitForDebugEvent
F(ContinueDebugEvent) { return fail(c, E_PARAM); }
F(FatalExit) { process_exit(U32(0)); }
AW(FatalAppExit) { STR(s, 1); fprintf(stderr, "vigil: chương trình dừng: %s\n", s ? s : ""); process_exit(0); }
F(GetProcessWorkingSetSizeEx) { *P(u64, 1) = 200 * PG; *P(u64, 2) = 1u << 30; if (P(u32, 3)) *P(u32, 3) = 0; return 1; }
F(QueryWorkingSetEx) { u64 *v = P(u64, 1); for (u32 i = 0; i < U32(2) / 16; i++) { Mbi m; bool ok = vm_query(v[2 * i], &m) && m.state == 0x1000; v[2 * i + 1] = ok ? (ram_present(v[2 * i] & ~(PG - 1), PG) != 0) | (u64)(m.prot & 0x7ff) << 4 | (m.type != 0x20000 ? 1ull << 15 : 0) : 0; } return 1; }
F(QueryWorkingSet) { if (U32(2) >= 8) *P(u64, 1) = 1ull << 20; return fail(c, 24); }
F(GetWsChanges) { return fail(c, E_NOTSUPPORTED); }
F(GetWsChangesEx) { return fail(c, E_NOTSUPPORTED); }
F(InitializeProcessForWsWatch) { return fail(c, E_NOTSUPPORTED); }
extern int nhan2_kernel_modules(KernelModule *out, int max) __attribute__((weak)); // nt_them_thietbi.c
F(EnumDeviceDrivers) { KernelModule m[64]; int n = nhan2_kernel_modules ? nhan2_kernel_modules(m, 64) : 0; u64 *o = P(u64, 0); for (int i = 0; i < n && (u32)i < U32(1) / 8; i++) o[i] = m[i].base; *P(u32, 2) = (u32)n * 8; return 1; }
static bool kernel_module(u64 base, KernelModule *o) { KernelModule m[64]; int n = nhan2_kernel_modules ? nhan2_kernel_modules(m, 64) : 0; for (int i = 0; i < n; i++) if (m[i].base == base) return *o = m[i], true; return false; }
AW(GetDeviceDriverBaseName) { KernelModule m; return !kernel_module(arg(c, 0), &m) ? fail(c, E_HANDLE) : U32(2) ? str_out(P(void, 1), U32(2), strrchr(m.path, '\\') + 1, w) : 0; }
AW(GetDeviceDriverFileName) { KernelModule m; return !kernel_module(arg(c, 0), &m) ? fail(c, E_HANDLE) : U32(2) ? str_out(P(void, 1), U32(2), m.path, w) : 0; }
AW(EnumPageFiles) { u32 i[5] = { 20, 0, 1u << 20, 0, 0 }; u64 a[3] = { arg(c, 1), (u64)i, 0 }; u16 t[32]; char b[32] = "C:\\pagefile.sys"; a2w(b, -1, t, 32); a[2] = w ? (u64)t : (u64)b; guest_call(c, arg(c, 0), 3, a); return 1; }
F(GetProcessDEPPolicy) { if (P(u32, 1)) *P(u32, 1) = 3; if (P(u32, 2)) *P(u32, 2) = 1; return 1; }
F(GetProcessShutdownParameters) { *P(u32, 0) = 0x280; *P(u32, 1) = 0; return 1; }
F(IsProcessCritical) { *P(u32, 1) = 0; return 1; }
F(IsWow64GuestMachineSupported) { *P(u32, 1) = 0; return 0; }
F(GetSystemRegistryQuota) { if (P(u32, 0)) *P(u32, 0) = 1u << 30; if (P(u32, 1)) *P(u32, 1) = 1u << 24; return 1; }
F(GetSystemFileCacheSize) { *P(u64, 0) = 1u << 20; *P(u64, 1) = 1ull << 40; *P(u32, 2) = 0; return 1; }
F(SetSystemFileCacheSize) { return fail(c, 1314); }
F(GetNumaNodeProcessorMaskEx) { if (U32(0)) return fail(c, E_PARAM); u64 *o = P(u64, 1); o[0] = cpu_mask(); o[1] = 0; return 1; }
F(GetNumaProcessorNodeEx) { *P(u16, 1) = 0; return 1; }
F(GetNumaAvailableMemoryNode) { struct sysinfo s; sysinfo(&s); if (U32(0) & 0xff) return fail(c, E_PARAM); *P(u64, 1) = (u64)s.freeram * s.mem_unit; return 1; }
#define f_GetNumaAvailableMemoryNodeEx f_GetNumaAvailableMemoryNode
F(GetNumaProximityNode) { if (U32(0)) return fail(c, E_PARAM); *P(u8, 1) = 0; return 1; }
F(GetNumaProximityNodeEx) { if (U32(0)) return fail(c, E_PARAM); *P(u16, 1) = 0; return 1; }
F(GetNumaNodeNumberFromHandle) { *P(u16, 1) = 0; return 1; }
// Hai sự kiện dùng chung cho mọi handle: 0 bật khi máy sắp thiếu (mức 2 trở lên), 1 bật khi còn nhiều (mức 0). Luồng nền của bo_nho.c giữ cho đúng.
void event_reset(Obj *o); void event_set(Obj *o);
static Obj *ram_event[2]; MUTEX(ram_event_mu);
static void ram_event_put(int level) { for (int i = 0; i < 2; i++) if (ram_event[i]) { if (i ? level == 0 : level >= 2) event_set(ram_event[i]); else event_reset(ram_event[i]); } }
F(CreateMemoryResourceNotification) {
    u32 k = U32(0); if (k > 1) return fail(c, E_PARAM);
    LOCK(ram_event_mu);
    if (!ram_event[k]) { int l = ram_pressure(); ram_event[k] = event_new(true, k ? l == 0 : l >= 2); if (ram_event[k]) { ram_watch(ram_event_put); ram_start(); } }
    Obj *o = ram_event[k]; if (o) obj_ref(o);
    UNLOCK(ram_event_mu);
    u64 h = o ? handle_new(o) : 0; if (o && !h) obj_put(o);
    return h ? h : fail(c, E_MEMORY);
}
F(QueryMemoryResourceNotification) { Obj *o = handle_get(arg(c, 0), OBJ_EVENT); if (!o) return 0; int k = o == ram_event[0] ? 0 : o == ram_event[1] ? 1 : -1; obj_put(o); if (k < 0) return fail(c, E_HANDLE); int l = ram_pressure(); *P(u32, 1) = k ? l == 0 : l >= 2; return 1; }
F(AllocateUserPhysicalPages) { return fail(c, 1314); }
F(MapUserPhysicalPages) { return fail(c, E_PARAM); }
F(FreeUserPhysicalPages) { return fail(c, E_PARAM); }
F(QueryIdleProcessorCycleTime) { u32 *n = P(u32, 0), need = (u32)cpu_count() * 8, cap = *n; *n = need; if (!P(void, 1) || cap < need) return fail(c, E_SMALLBUF); memset(P(void, 1), 0, need); return 1; }
F(Toolhelp32ReadProcessMemory) { u32 pid = U32(0); return pid && pid != (u32)getpid() ? fail(c, E_ACCESS) : WIN("ReadProcessMemory", ~0ull, arg(c, 1), arg(c, 2), arg(c, 3), arg(c, 4)); }
F(Heap32ListFirst) { u8 *o = P(u8, 1); if (*(u64 *)o != 40) return fail(c, E_PARAM); *(u32 *)(o + 8) = (u32)getpid(); *(u64 *)(o + 16) = (u64)&proc_heap; *(u32 *)(o + 24) = 1; return 1; }
F(Heap32ListNext) { return fail(c, E_NOMOREFILES); }
F(Heap32First) { return fail(c, E_NOMOREFILES); } // heap của tiến trình không giữ danh sách khối
F(Heap32Next) { return fail(c, E_NOMOREFILES); }
F(PssCaptureSnapshot) { if (P(u64, 3)) *P(u64, 3) = 0; return E_NOTSUPPORTED; }
F(PssQuerySnapshot) { return E_HANDLE; }
F(PssFreeSnapshot) { return E_HANDLE; }
F(GetApplicationRestartSettings) { return 0x80070490u; }
F(ApplicationRecoveryInProgress) { *P(u32, 0) = 0; return 0; }
F(ApplicationRecoveryFinished) { return 0; }
F(UnregisterApplicationRecoveryCallback) { return 0; }
F(WerUnregisterFile) { return 0; }
F(WerUnregisterMemoryBlock) { return 0; }
F(WerUnregisterRuntimeExceptionModule) { return 0; }
F(WerRegisterCustomMetadata) { return 0; }
F(WerUnregisterCustomMetadata) { return 0; }
F(WerRegisterExcludedMemoryBlock) { return 0; }
F(WerUnregisterExcludedMemoryBlock) { return 0; }
F(WerRegisterAdditionalProcess) { return 0; }
F(WerUnregisterAdditionalProcess) { return 0; }
F(WerRegisterAppLocalDump) { return 0; }
F(WerUnregisterAppLocalDump) { return 0; }
// Gói AppX: chương trình thường không nằm trong gói nào
F(GetCurrentPackageInfo) { if (P(u32, 1)) *P(u32, 1) = 0; return 15700; }
F(GetCurrentPackagePath) { if (P(u32, 0)) *P(u32, 0) = 0; return 15700; }
F(GetCurrentApplicationUserModelId) { if (P(u32, 0)) *P(u32, 0) = 0; return 15703; }
F(GetPackageFamilyName) { if (P(u32, 1)) *P(u32, 1) = 0; return 15700; }
F(GetPackageFullName) { if (P(u32, 1)) *P(u32, 1) = 0; return 15700; }
F(GetPackageId) { if (P(u32, 1)) *P(u32, 1) = 0; return 15700; }
F(GetApplicationUserModelId) { if (P(u32, 1)) *P(u32, 1) = 0; return 15703; }
F(BaseSetLastNTError) { const u32 e = nt_to_win(U32(0)); set_err(c, e); return e; }
F(GetPackagePath) { if (!P(u32, 2)) return E_PARAM; *P(u32, 2) = 0; return 1168; } // không có gói nào được cài: ERROR_NOT_FOUND
F(OpenPackageInfoByFullName) { if (!arg(c, 0) || U32(1) || !P(u64, 2)) return E_PARAM; *P(u64, 2) = 0; return 1168; }
F(OpenPackageInfoByFullNameForUser) { if (!arg(c, 1) || U32(2) || !P(u64, 3)) return E_PARAM; *P(u64, 3) = 0; return 1168; }
F(ClosePackageInfo) { return arg(c, 0) ? 0 : E_PARAM; }
F(GetPackageInfo) { return E_PARAM; } // không gói nào mở được nên không có tay nắm hợp lệ
F(GetPackageApplicationIds) { return E_PARAM; }
F(GetPackagesByPackageFamily) { if (P(u32, 1)) *P(u32, 1) = 0; if (P(u32, 3)) *P(u32, 3) = 0; return 0; }
F(FindPackagesByPackageFamily) { if (P(u32, 2)) *P(u32, 2) = 0; if (P(u32, 4)) *P(u32, 4) = 0; return 0; }
F(AppPolicyGetClrCompat) { *P(u32, 1) = 1; return 0; }
F(AppPolicyGetCreateFileAccess) { *P(u32, 1) = 0; return 0; }
F(AppPolicyGetLifecycleManagement) { *P(u32, 1) = 0; return 0; }
F(AppPolicyGetMediaFoundationCodecLoading) { *P(u32, 1) = 0; return 0; }
// Không gian tên riêng: chỉ đủ cho một tiến trình, tên vẫn nằm chung
AW(CreateBoundaryDescriptor) { (void)w; return bare_object(); }
F(DeleteBoundaryDescriptor) { handle_close(arg(c, 0)); return 0; }
F(AddSIDToBoundaryDescriptor) { return 1; }
F(AddIntegrityLabelToBoundaryDescriptor) { return 1; }
// Bí danh đang mở của tiến trình: tên "bí danh\X" là một tên trong không gian ấy. Tiến trình khác không mở được.
typedef struct Alias { struct Alias *next; u64 h; char name[]; } Alias;
static Alias *aliases; MUTEX(alias_mu);
bool private_alias(const char *name, size_t n); // nt_proc.c hỏi; n: độ dài phần bí danh
bool private_alias(const char *name, size_t n) { bool hit = false; LOCK(alias_mu); for (Alias *a = aliases; a && !hit; a = a->next) hit = strlen(a->name) == n && !cmpin(a->name, name, n); UNLOCK(alias_mu); return hit; }
AW(CreatePrivateNamespace) { // (quyền, ranh giới, bí danh)
    STR(n, 2); if (!n || !*n || !arg(c, 1)) return fail(c, E_PARAM);
    if (private_alias(n, strlen(n))) return fail(c, E_EXISTS);
    Alias *a = malloc(sizeof *a + strlen(n) + 1); if (!a) return fail(c, E_MEMORY);
    strcpy(a->name, n); const u64 h = a->h = bare_object(); LOCK(alias_mu); a->next = aliases; aliases = a; UNLOCK(alias_mu);
    return h;
}
AW(OpenPrivateNamespace) { STR(n, 1); return n && private_alias(n, strlen(n)) ? bare_object() : fail(c, E_NOPATH); }
F(ClosePrivateNamespace) { LOCK(alias_mu); for (Alias **p = &aliases; *p; p = &(*p)->next) if ((*p)->h == arg(c, 0)) { Alias *a = *p; *p = a->next; free(a); break; } UNLOCK(alias_mu); return handle_close(arg(c, 0)); }
// Cổng nối tiếp: không có cổng nào nên không handle nào hợp lệ
#define NOCOMM(n) F(n) { return fail(c, E_HANDLE); }
NOCOMM(GetCommState) NOCOMM(SetCommState) NOCOMM(GetCommTimeouts) NOCOMM(SetCommTimeouts) NOCOMM(GetCommMask) NOCOMM(SetCommMask) NOCOMM(GetCommProperties) NOCOMM(GetCommModemStatus) NOCOMM(ClearCommError) NOCOMM(PurgeComm) NOCOMM(SetupComm) NOCOMM(EscapeCommFunction) NOCOMM(WaitCommEvent) NOCOMM(SetCommBreak) NOCOMM(ClearCommBreak)
NOCOMM(TransmitCommChar) NOCOMM(GetCommConfig) NOCOMM(SetCommConfig) NOCOMM(GetMailslotInfo) NOCOMM(SetMailslotInfo)
AW(BuildCommDCB) { (void)w; return fail(c, E_PARAM); }
AW(SetComputerName) { (void)w; return fail(c, E_ACCESS); }
AW(SetComputerNameEx) { (void)w; return fail(c, E_ACCESS); }
F(SetTimeZoneInformation) { return fail(c, 1314); }
F(SetDynamicTimeZoneInformation) { return fail(c, 1314); }
F(SetSystemTimeAdjustment) { return fail(c, 1314); }
AW(SetFirmwareEnvironmentVariable) { (void)w; return fail(c, 1314); }
#include "nt_core_rsrc.h"
F(BackupRead) { return fail(c, E_NOTSUPPORTED); }
F(BackupWrite) { return fail(c, E_NOTSUPPORTED); }
F(BackupSeek) { return fail(c, E_NOTSUPPORTED); }
F(IsBadHugeReadPtr) { return f_IsBadReadPtr(c); }
F(IsBadHugeWritePtr) { return f_IsBadWritePtr(c); }
F(GlobalCompact) { return 0x7fffffff; }
#define f_LocalCompact f_GlobalCompact
F(LocalShrink) { return 0x7fffffff; }
F(GlobalFix) { return 0; }
F(GlobalUnfix) { return 0; }
F(GlobalWire) { return f_GlobalLock(c); }
F(GlobalUnWire) { return f_GlobalUnlock(c); }
AW(GlobalAddAtomEx) { return w ? WIN("GlobalAddAtomW", arg(c, 0)) : WIN("GlobalAddAtomA", arg(c, 0)); }
F(InitAtomTable) { return 1; }

// ======== INI, bàn điều khiển, chữ ========

AW(GetPrivateProfileStruct) { // chữ hexa kèm tổng kiểm một byte ở cuối
    u8 *o = P(u8, 2); u32 n = U32(3), sum = 0; char *t = calloc(1, 2 * (size_t)n + 8); u16 *tw = calloc(2 * (size_t)n + 8, 2); u32 k = (u32)(w ? WIN("GetPrivateProfileStringW", arg(c, 0), arg(c, 1), 0, (u64)tw, 2 * n + 4, arg(c, 4)) : WIN("GetPrivateProfileStringA", arg(c, 0), arg(c, 1), 0, (u64)t, 2 * n + 4, arg(c, 4)));
    if (w) for (u32 i = 0; i < k; i++) t[i] = (char)tw[i];
    bool ok = k == 2 * n + 2; for (u32 i = 0; ok && i <= n; i++) { unsigned v; if (sscanf(t + 2 * i, "%2x", &v) != 1) ok = false; else if (i < n) { o[i] = (u8)v; sum += v; } else ok = (sum & 255) == v; } free(t); free(tw); return ok ? 1 : fail(c, k && k != 2 * n + 2 ? E_BADLENGTH : 13);
}
AW(WritePrivateProfileStruct) { const u8 *d = P(u8, 2); u32 n = U32(3), sum = 0; char *t = calloc(1, 2 * (size_t)n + 8); u16 *tw = calloc(2 * (size_t)n + 8, 2); for (u32 i = 0; d && i < n; i++) { sprintf(t + 2 * i, "%02X", d[i]); sum += d[i]; } if (d) sprintf(t + 2 * n, "%02X", sum & 255); a2w(t, -1, tw, 2 * (size_t)n + 8); u64 r = w ? WIN("WritePrivateProfileStringW", arg(c, 0), arg(c, 1), d ? (u64)tw : 0, arg(c, 4)) : WIN("WritePrivateProfileStringA", arg(c, 0), arg(c, 1), d ? (u64)t : 0, arg(c, 4)); free(t); free(tw); return r; }
AW(WritePrivateProfileSection) { // (mục, "a=1\0b=2\0\0", tệp): xóa mục rồi ghi lại từng dòng
    const char *fn = w ? "WritePrivateProfileStringW" : "WritePrivateProfileStringA"; u64 r = WIN(fn, arg(c, 0), 0, 0, arg(c, 2)); const u8 *s = P(u8, 1); if (!s) return r;
    for (;;) { size_t n = w ? wlen((const u16 *)s) : strlen((const char *)s); if (!n) break; char *k = w ? w2a_dup((const u16 *)s, -1) : strdup((const char *)s), *e = strchr(k, '='); if (e) *e = 0; u16 *kw = a2w_dup(k), *vw = a2w_dup(e ? e + 1 : ""); r &= w ? WIN(fn, arg(c, 0), (u64)kw, (u64)vw, arg(c, 2)) : WIN(fn, arg(c, 0), (u64)k, (u64)(e ? e + 1 : ""), arg(c, 2)); free(k); free(kw); free(vw); s += (n + 1) * (w ? 2 : 1); }
    return r;
}
static const char win_ini[] = "C:\\Windows\\win.ini";
AW(WriteProfileString) { u16 *f = a2w_dup(win_ini); u64 r = w ? WIN("WritePrivateProfileStringW", arg(c, 0), arg(c, 1), arg(c, 2), (u64)f) : WIN("WritePrivateProfileStringA", arg(c, 0), arg(c, 1), arg(c, 2), (u64)win_ini); free(f); return r; }
AW(GetProfileSection) { u16 *f = a2w_dup(win_ini); u64 r = w ? WIN("GetPrivateProfileSectionW", arg(c, 0), arg(c, 1), U32(2), (u64)f) : WIN("GetPrivateProfileSectionA", arg(c, 0), arg(c, 1), U32(2), (u64)win_ini); free(f); return r; }
AW(GetConsoleAlias) { (void)w; return 0; }
AW(AddConsoleAlias) { (void)w; return fail(c, E_NOTSUPPORTED); }
AW(GetConsoleAliasesLength) { (void)w; (void)c; return 0; }
AW(GetConsoleAliases) { (void)w; (void)c; return 0; }
F(GetConsoleSelectionInfo) { memset(P(void, 0), 0, 20); return 1; }
F(GetConsoleHistoryInfo) { u32 *o = P(u32, 0); o[1] = 50; o[2] = 4; o[3] = 0; return 1; }
F(SetConsoleHistoryInfo) { return 1; }
F(GetCurrentConsoleFont) { if (con_tty(c, arg(c, 0)) < 0) return 0; P(u32, 2)[0] = 0; P(u32, 2)[1] = 16u << 16 | 8; return 1; }
F(GetConsoleFontSize) { return con_tty(c, arg(c, 0)) < 0 ? 0 : 16u << 16 | 8; }
F(SetConsoleDisplayMode) { return fail(c, E_NOTSUPPORTED); }
F(CreatePseudoConsole) { if (P(u64, 4)) *P(u64, 4) = 0; return E_NOTIMPL; }
F(ResizePseudoConsole) { return 0x80070006u; }
F(ClosePseudoConsole) { return 0; }
F(ReadConsoleOutputAttribute) { *P(u32, 4) = 0; return fail(c, E_NOTSUPPORTED); }
F(IsValidLanguageGroup) { return U32(0) == 1; }
F(IsValidNLSVersion) { return 1; }
F(GetFileMUIPath) { return fail(c, 15100); }
F(GetFileMUIInfo) { return fail(c, 15100); }
F(GetUILanguageInfo) { if (P(u32, 4)) *P(u32, 4) = 0x24; if (P(u32, 3)) *P(u32, 3) = 0; return 1; }
F(NotifyUILanguageChange) { return 1; }
static const NlsLoc *geo_of(u32 nation, const char *iso) { // nước theo số GEOID, hoặc mã hai hay ba chữ
    char b[64], num[12]; snprintf(num, sizeof num, "%u", nation);
    for (int i = 0; i < nls_nlocs; i++) { const NlsLoc *l = &nls_locs[i]; if (l->neutral) continue; if (iso ? !strcasecmp(loc_value(l, 0x5A, b, sizeof b), iso) || !strcasecmp(loc_value(l, 7, b, sizeof b), iso) : !strcmp(loc_value(l, 0x5B, b, sizeof b), num)) return l; }
    return NULL;
}
static u64 geo_info(Cpu *c, const NlsLoc *l, u32 type, void *o, i32 cap, bool w) {
    static const u32 map[] = { [1] = 0x5B, [4] = 0x5A, [5] = 7, [6] = 0x5C, [7] = 1, [8] = 0x1002, [9] = 0x1002, [14] = 5, [15] = 0x15, [16] = 0x14, [17] = 0x5A, [18] = 0x5B };
    if (!l) return fail(c, E_PARAM);
    if (l == us_loc() && (type == 2 || type == 3 || type == 9 || type == 12)) return nls_out(c, o, cap, type == 2 ? "39.45" : type == 3 ? "-98.908" : type == 9 ? "United States of America" : "840", w);
    if (type >= sizeof map / sizeof *map || !map[type]) return fail(c, E_BADFLAGS);
    char b[128]; return nls_out(c, o, cap, loc_value(l, map[type], b, sizeof b), w);
}
AW(GetGeoInfo) { return geo_info(c, U32(0) == ~0u ? us_loc() : geo_of(U32(0), NULL), U32(1), P(void, 2), I32(3), w); }
F(GetGeoInfoEx) { char iso[16]; if (!P(u16, 0)) return fail(c, E_PARAM); w2a(P(u16, 0), -1, iso, sizeof iso); return geo_info(c, geo_of(0, iso), U32(1), P(void, 2), I32(3), true); }
F(EnumSystemGeoID) { u64 a = 244; guest_call(c, arg(c, 2), 1, &a); return 1; }
F(EnumSystemGeoNames) { call_string(c, arg(c, 1), "US", true, 2, arg(c, 2), 0); return 1; }
F(SetUserGeoID) { return 1; }
F(EnumDateFormatsExEx) { return enum_formats(c, true, true, true, 3, 1, arg(c, 3)); }
AW(EnumDateFormatsEx) { return enum_formats(c, true, false, w, 2, 1, 0); }
F(EnumTimeFormatsEx) { return enum_formats(c, false, true, true, 2, arg(c, 3), 0); }
F(GetStringScripts) { return nls_out(c, P(void, 3), I32(4), "Latn;", true); }
F(VerifyScripts) { return 1; }
F(GetCurrencyFormatEx) { bool w = true; STR(v, 2); return number_format(c, loc_of(c, 0, true), v, P(u8, 3), P(void, 4), I32(5), true, true); }
F(FoldStringA) {
    const char *s = P(char, 1); i32 n = I32(2), cap = I32(4); u32 fl = U32(0); if (!s || !n || n < -1 || cap < 0) return fail(c, E_PARAM);
    if (!fl || (fl & ~0x20F0u) || (fl & 0x60) == 0x60) return fail(c, E_BADFLAGS);
    size_t len = n < 0 ? strlen(s) + 1 : (size_t)n, k = dec8(s, len, NULL, 0, NULL, NULL), m; u16 *t = malloc((k + 1) * 2); dec8(s, len, t, k, NULL, NULL);
    u16 *q = fold_text(fl, t, k, &m); u64 r = enc8(q, m, cap ? P(char, 3) : NULL, (size_t)cap, NULL, NULL); free(t); free(q); return cap && r > (u64)cap ? fail(c, E_SMALLBUF) : r;
}
// Tên miền quốc tế: Punycode theo RFC 3492, viết thường ASCII
static u32 puny_adapt(u32 d, u32 n, bool first) { u32 k = 0; d = first ? d / 700 : d / 2; for (d += d / n; d > 455; k += 36) d /= 35; return k + 36 * d / (d + 38); }
static int puny_encode(const u32 *in, int n, char *o, int cap) { // -1 nếu hỏng
    int k = 0, h, b; u32 cp = 128, delta = 0, bias = 72; for (int i = 0; i < n; i++) if (in[i] < 128) { if (k >= cap) return -1; o[k++] = (char)in[i]; }
    h = b = k; if (b) { if (k >= cap) return -1; o[k++] = '-'; }
    while (h < n) { u32 m = ~0u; for (int i = 0; i < n; i++) if (in[i] >= cp && in[i] < m) m = in[i]; delta += (m - cp) * (u32)(h + 1); cp = m; for (int i = 0; i < n; i++) { if (in[i] < cp) delta++; if (in[i] != cp) continue; u32 q = delta; for (u32 j = 36;; j += 36) { u32 t = j <= bias ? 1 : j >= bias + 26 ? 26 : j - bias; if (k >= cap) return -1; if (q < t) { o[k++] = (char)(q < 26 ? 'a' + q : '0' + q - 26); break; } u32 d = t + (q - t) % (36 - t); o[k++] = (char)(d < 26 ? 'a' + d : '0' + d - 26); q = (q - t) / (36 - t); } bias = puny_adapt(delta, (u32)h + 1, h == b); delta = 0; h++; } delta++; cp++; }
    return k;
}
static int puny_decode(const char *s, int n, u32 *o, int cap) {
    int b = -1, k = 0; for (int i = 0; i < n; i++) if (s[i] == '-') b = i; for (int i = 0; i < b; i++) { if (k >= cap) return -1; o[k++] = (u8)s[i]; }
    u32 cp = 128, bias = 72, i = 0; for (int p = b < 0 ? 0 : b + 1; p < n;) { u32 old = i, w = 1; for (u32 j = 36;; j += 36) { if (p >= n) return -1; int ch = s[p++] | 32; u32 d = ch >= 'a' && ch <= 'z' ? (u32)ch - 'a' : s[p - 1] >= '0' && s[p - 1] <= '9' ? (u32)s[p - 1] - 22 : 99; if (d > 35) return -1; i += d * w; u32 t = j <= bias ? 1 : j >= bias + 26 ? 26 : j - bias; if (d < t) break; w *= 36 - t; } if (k >= cap) return -1; bias = puny_adapt(i - old, (u32)k + 1, !old); cp += i / (u32)(k + 1); i %= (u32)(k + 1); memmove(o + i + 1, o + i, (size_t)(k - (int)i) * 4); o[i++] = cp; k++; }
    return k;
}
static u64 idn(Cpu *c, bool enc) { // (cờ, chữ, n, ra, cỡ)
    char *in = w2a_dup(P(u16, 1), I32(2)), out[2048]; size_t k = 0; bool zero = I32(2) < 0, bad = false;
    for (char *l = in; !bad;) {
        size_t n = strcspn(l, "."); u32 cp[256], u; int m = 0; bool ext = false, e2; for (size_t i = 0; i < n && m < 255;) { i += (size_t)utf8_get((u8 *)l + i, n - i, &u, &e2); if (u < 128) u = (u32)(u >= 'A' && u <= 'Z' && enc ? u + 32 : u); else { ext = true; if (u < 0x10000) u = lo16((u16)u); } cp[m++] = u; }
        if (k > sizeof out - 300) bad = true;
        else if (enc && ext) { memcpy(out + k, "xn--", 4); int r = puny_encode(cp, m, out + k + 4, 59); if (r < 0) bad = true; else k += 4 + (size_t)r; }
        else if (!enc && n > 4 && !strncasecmp(l, "xn--", 4)) { m = puny_decode(l + 4, (int)n - 4, cp, 255); if (m < 0) bad = true; for (int i = 0; i < m && k < sizeof out - 8; i++) k += (size_t)utf8_put(out + k, cp[i]); }
        else { if (enc && (n > 63 || (!n && l[n]))) bad = true; for (int i = 0; i < m && k < sizeof out - 8; i++) k += (size_t)utf8_put(out + k, cp[i]); }
        if (!l[n]) break;
        out[k++] = '.'; l += n + 1;
    }
    out[k] = 0; free(in); if (bad) return fail(c, 123); u32 need = (u32)a2w(out, -1, NULL, 0) + zero; if (!I32(4)) return need; if (U32(4) < need) return fail(c, E_SMALLBUF); u16 *t = a2w_dup(out); memcpy(P(void, 3), t, need * 2); free(t); return need;
}
F(IdnToAscii) { return idn(c, true); }
F(IdnToUnicode) { return idn(c, false); }

// ======== ntdll: chuỗi ========

#define USTR(i) P(UStr, i)
F(RtlInitUnicodeStringEx) { size_t n = arg(c, 1) ? wlen(P(u16, 1)) * 2 : 0; if (n > 0xfffc) return 0xC0000106u; f_RtlInitUnicodeString(c); return 0; }
F(RtlInitAnsiStringEx) { if (arg(c, 1) && strlen(P(char, 1)) > 0xfffe) return 0xC0000106u; f_RtlInitAnsiString(c); return 0; }
F(RtlCreateUnicodeString) { UStr *u = USTR(0); size_t n = wlen(P(u16, 1)) * 2 + 2; if (n > 0xfffe) return 0; u->buf = (u64)heap_alloc(&proc_heap, n, false); memcpy((void *)u->buf, P(void, 1), n); u->len = (u16)(n - 2); u->max = (u16)n; return 1; }
F(RtlCreateUnicodeStringFromAsciiz) { u16 *t = a2w_dup(P(char, 1)); u64 a[2] = { arg(c, 0), (u64)t }; UStr *u = (UStr *)a[0]; size_t n = wlen(t) * 2 + 2; if (n > 0xfffe) { free(t); return 0; } u->buf = (u64)heap_alloc(&proc_heap, n, false); memcpy((void *)u->buf, t, n); u->len = (u16)(n - 2); u->max = (u16)n; free(t); return 1; }
F(RtlCopyUnicodeString) { UStr *d = USTR(0), *s = USTR(1); if (!s) { d->len = 0; return 0; } u16 n = s->len < d->max ? s->len : d->max; memmove((void *)d->buf, (void *)s->buf, n); d->len = n; if (n + 2 <= d->max) ((u16 *)d->buf)[n / 2] = 0; return 0; }
F(RtlCopyString) { UStr *d = USTR(0), *s = USTR(1); if (!s) { d->len = 0; return 0; } u16 n = s->len < d->max ? s->len : d->max; memmove((void *)d->buf, (void *)s->buf, n); d->len = n; return 0; }
static u32 ustr_add(UStr *d, const u16 *s, size_t n) { if (d->len + n > d->max) return NTS_SMALL; memmove((u8 *)d->buf + d->len, s, n); d->len = (u16)(d->len + n); if (d->len + 2 <= d->max) ((u16 *)d->buf)[d->len / 2] = 0; return 0; }
F(RtlAppendUnicodeToString) { return arg(c, 1) ? ustr_add(USTR(0), P(u16, 1), wlen(P(u16, 1)) * 2) : 0; }
F(RtlAppendUnicodeStringToString) { return ustr_add(USTR(0), (u16 *)USTR(1)->buf, USTR(1)->len); }
F(RtlDuplicateUnicodeString) { UStr *s = USTR(1), *d = USTR(2); u32 fl = U32(0); if (fl & ~3u || !s) return NTS_PARAM; if (!s->len && !(fl & 2)) { *d = (UStr){ 0, 0, 0, 0 }; return 0; } u32 n = s->len + (fl & 1 ? 2u : 0); u8 *b = heap_alloc(&proc_heap, n, true); memcpy(b, (void *)s->buf, s->len); *d = (UStr){ s->len, (u16)n, 0, (u64)b }; return 0; }
static u64 ustr_case(Cpu *c, bool up) { UStr *d = USTR(0), *s = USTR(1); if (U32(2) & 0xff) { d->buf = (u64)heap_alloc(&proc_heap, s->len + 2u, true); d->max = s->len; } else if (d->max < s->len) return 0x80000005u; for (u32 i = 0; i < s->len / 2u; i++) ((u16 *)d->buf)[i] = up ? up16(((u16 *)s->buf)[i]) : lo16(((u16 *)s->buf)[i]); d->len = s->len; return 0; }
F(RtlUpcaseUnicodeString) { return ustr_case(c, true); }
F(RtlDowncaseUnicodeString) { return ustr_case(c, false); }
F(RtlPrefixUnicodeString) { UStr *a = USTR(0), *b = USTR(1); return a->len <= b->len && !ordinal((u16 *)a->buf, a->len / 2, (u16 *)b->buf, a->len / 2, U32(2) & 0xff); }
F(RtlHashUnicodeString) { UStr *u = USTR(0); u32 h = 0; if (!u || !P(u32, 3) || U32(2) > 1) return NTS_PARAM; for (u32 i = 0; i < u->len / 2u; i++) { u16 x = ((u16 *)u->buf)[i]; h = h * 65599 + (U32(1) & 0xff ? up16(x) : x); } *P(u32, 3) = h; return 0; }
F(RtlEqualString) { UStr *a = USTR(0), *b = USTR(1); return a->len == b->len && !(U32(2) & 0xff ? cmpin((char *)a->buf, (char *)b->buf, a->len) : memcmp((char *)a->buf, (char *)b->buf, a->len)); }
F(RtlFindCharInUnicodeString) { u32 fl = U32(0); UStr *s = USTR(1), *set = USTR(2); int n = s->len / 2; for (int i = 0; i < n; i++) { int k = fl & 1 ? n - 1 - i : i; u16 x = ((u16 *)s->buf)[k]; bool in = false; for (int j = 0; j < set->len / 2; j++) { u16 y = ((u16 *)set->buf)[j]; in |= fl & 4 ? up16(x) == up16(y) : x == y; } if (in != !!(fl & 2)) { *P(u16, 3) = (u16)(fl & 1 ? k * 2 : k * 2 + 2); return 0; } } *P(u16, 3) = 0; return NTS_NOTFOUND; }
static u64 int_text(u64 v, u32 base, bool w, u32 cap, void *o, UStr *u) { char b[70]; int k = 69; b[k] = 0; if (!base) base = 10; if (base != 2 && base != 8 && base != 10 && base != 16) return NTS_PARAM; do b[--k] = "0123456789ABCDEF"[v % base]; while (v /= base); u32 n = (u32)(69 - k); if (u) { if (u->max < n * 2) return 0x80000005u; a2w(b + k, -1, (u16 *)u->buf, u->max / 2u); u->len = (u16)(n * 2); return 0; } if (cap < n) return 0x80000005u; memcpy(o, b + k, n + (cap > n)); (void)w; return 0; }
F(RtlIntegerToUnicodeString) { return int_text(U32(0), U32(1), true, 0, NULL, USTR(2)); }
F(RtlInt64ToUnicodeString) { return int_text(arg(c, 0), U32(1), true, 0, NULL, USTR(2)); }
F(RtlIntegerToChar) { return int_text(U32(0), U32(1), false, U32(2), P(void, 3), NULL); }
F(RtlLargeIntegerToChar) { return int_text(*P(u64, 0), U32(1), false, U32(2), P(void, 3), NULL); }
static u32 parse_int(const char *s, u32 base, u32 *o) { while (*s && *s <= ' ') s++; bool neg = *s == '-'; if (*s == '-' || *s == '+') s++; if (!base) { base = 10; if (*s == '0' && s[1]) { char k = s[1]; if (k == 'x') base = 16; else if (k == 'o') base = 8; else if (k == 'b') base = 2; if (base != 10) s += 2; } } else if (base != 2 && base != 8 && base != 10 && base != 16) return NTS_PARAM; u32 v = 0; for (; *s; s++) { u32 d = *s >= '0' && *s <= '9' ? (u32)*s - '0' : *s >= 'A' && *s <= 'F' ? (u32)*s - 55 : *s >= 'a' && *s <= 'f' ? (u32)*s - 87 : 99; if (d >= base) break; v = v * base + d; } *o = neg ? -v : v; return 0; }
F(RtlUnicodeStringToInteger) { char *s = w2a_dup((u16 *)USTR(0)->buf, USTR(0)->len / 2); u32 r = parse_int(s, U32(1), P(u32, 2)); free(s); return r; }
F(RtlCharToInteger) { return P(char, 0) ? parse_int(P(char, 0), U32(1), P(u32, 2)) : NTS_PARAM; }
F(RtlMultiByteToUnicodeN) { size_t put; bool bad; dec8(P(char, 3), U32(4), P(u16, 0), U32(1) / 2, &put, &bad); if (P(u32, 2)) *P(u32, 2) = (u32)put * 2; return 0; }
F(RtlMultiByteToUnicodeSize) { *P(u32, 0) = (u32)a2w(P(char, 1), U32(2), NULL, 0) * 2; return 0; }
F(RtlUnicodeToMultiByteN) { size_t put; bool bad; enc8(P(u16, 3), U32(4) / 2, P(char, 0), U32(1), &put, &bad); if (P(u32, 2)) *P(u32, 2) = (u32)put; return 0; }
F(RtlUnicodeToMultiByteSize) { *P(u32, 0) = (u32)w2a(P(u16, 1), U32(2) / 2, NULL, 0); return 0; }
F(RtlUnicodeToUTF8N) { size_t put, need = w2a(P(u16, 3), U32(4) / 2, NULL, 0); bool bad = false; if (!arg(c, 0)) { *P(u32, 2) = (u32)need; return 0; } enc8(P(u16, 3), U32(4) / 2, P(char, 0), U32(1), &put, &bad); if (P(u32, 2)) *P(u32, 2) = (u32)put; return need > U32(1) ? NTS_SMALL : bad ? 0x107 : 0; }
F(RtlUTF8ToUnicodeN) { size_t put, need = a2w(P(char, 3), U32(4), NULL, 0) * 2; bool bad = false; if (!arg(c, 0)) { *P(u32, 2) = (u32)need; return 0; } dec8(P(char, 3), U32(4), P(u16, 0), U32(1) / 2, &put, &bad); if (P(u32, 2)) *P(u32, 2) = (u32)put * 2; return need > U32(1) ? NTS_SMALL : bad ? 0x107 : 0; }
F(RtlAnsiStringToUnicodeSize) { return a2w((char *)USTR(0)->buf, USTR(0)->len, NULL, 0) * 2 + 2; }
F(RtlUnicodeStringToAnsiSize) { return w2a((u16 *)USTR(0)->buf, USTR(0)->len / 2, NULL, 0) + 1; }
F(RtlGUIDFromString) { char *s = w2a_dup((u16 *)USTR(0)->buf, USTR(0)->len / 2); unsigned a, b, d, e[8]; u8 *g = P(u8, 1); int r = sscanf(s, "{%8x-%4x-%4x-%2x%2x-%2x%2x%2x%2x%2x%2x}", &a, &b, &d, e, e + 1, e + 2, e + 3, e + 4, e + 5, e + 6, e + 7); size_t n = strlen(s); free(s); if (r != 11 || n != 38) return NTS_PARAM; memcpy(g, &a, 4); g[4] = (u8)b; g[5] = (u8)(b >> 8); g[6] = (u8)d; g[7] = (u8)(d >> 8); for (int i = 0; i < 8; i++) g[8 + i] = (u8)e[i]; return 0; }
F(RtlStringFromGUID) { char t[40]; guid_text(P(u8, 0), t); UStr *u = USTR(1); u->buf = (u64)heap_alloc(&proc_heap, 78, false); a2w(t, -1, (u16 *)u->buf, 39); u->len = 76; u->max = 78; return 0; }
static const char *ip4_parse(const char *s, bool strict, u8 *o) { // a.b.c.d; không strict thì nhận cả dạng thiếu phần và hệ 8, 16
    u32 v[4]; int n = 0; for (;;) { char *e; if (*s < '0' || *s > '9') return NULL; unsigned long x = strtoul(s, &e, strict ? 10 : 0); if (e == s || x > 0xffffffff) return NULL; v[n++] = (u32)x; s = e; if (*s != '.' || n == 4) break; s++; }
    if (strict && n != 4) return NULL;
    for (int i = 0; i < n - 1; i++) if (v[i] > 255) return NULL;
    if (n > 1 && v[n - 1] >> (8 * (5 - n))) return NULL;
    u32 a = v[n - 1]; for (int i = 0; i < n - 1; i++) a |= v[i] << (24 - 8 * i); put_be32(o, a); return s;
}
AW(RtlIpv4AddressToString) { const u8 *a = P(u8, 0); char b[20]; int n = sprintf(b, "%u.%u.%u.%u", a[0], a[1], a[2], a[3]); if (w) { a2w(b, -1, P(u16, 1), 20); return arg(c, 1) + 2 * (u64)n; } strcpy(P(char, 1), b); return arg(c, 1) + (u64)n; }
AW(RtlIpv4StringToAddress) { char *s = w ? w2a_dup(P(u16, 0), -1) : strdup(P(char, 0)); const char *e = ip4_parse(s, U32(1) & 0xff, P(u8, 3)); *P(u64, 2) = arg(c, 0) + (e ? (u64)(e - s) * (w ? 2 : 1) : 0); free(s); return e ? 0 : NTS_PARAM; }
static int ip6_text(const u8 *a, char *o) { char b[64]; if (!inet_ntop(AF_INET6, a, b, sizeof b)) return 0; return sprintf(o, "%s", b); }
AW(RtlIpv6AddressToString) { char b[64]; int n = ip6_text(P(u8, 0), b); if (w) { a2w(b, -1, P(u16, 1), 46); return arg(c, 1) + 2 * (u64)n; } strcpy(P(char, 1), b); return arg(c, 1) + (u64)n; }
AW(RtlIpv6StringToAddress) { char *s = w ? w2a_dup(P(u16, 0), -1) : strdup(P(char, 0)); size_t n = strspn(s, "0123456789abcdefABCDEF:."); char k = s[n]; s[n] = 0; int r = inet_pton(AF_INET6, s, P(void, 2)); s[n] = k; *P(u64, 1) = arg(c, 0) + (r == 1 ? n * (w ? 2 : 1) : 0); free(s); return r == 1 ? 0 : NTS_PARAM; }
AW(RtlEthernetAddressToString) { const u8 *a = P(u8, 0); char b[20]; int n = sprintf(b, "%02X-%02X-%02X-%02X-%02X-%02X", a[0], a[1], a[2], a[3], a[4], a[5]); if (w) { a2w(b, -1, P(u16, 1), 20); return arg(c, 1) + 2 * (u64)n; } strcpy(P(char, 1), b); return arg(c, 1) + (u64)n; }

// ======== ntdll: giờ, CPU, heap, cây nhị phân ========

typedef struct { i16 y, m, d, h, mi, s, ms, wd; } TimeFields;
F(RtlTimeToTimeFields) { St t = ft_st(ft_get(P(FT, 0))); *P(TimeFields, 1) = (TimeFields){ (i16)t.year, (i16)t.month, (i16)t.day, (i16)t.hour, (i16)t.min, (i16)t.sec, (i16)t.ms, (i16)t.dow }; return 0; }
F(RtlTimeFieldsToTime) { const TimeFields *f = P(TimeFields, 0); St t = { (u16)f->y, (u16)f->m, 0, (u16)f->d, (u16)f->h, (u16)f->mi, (u16)f->s, (u16)f->ms }; if (!st_valid(&t)) return 0; ft_put(P(FT, 1), st_ft(&t)); return 1; }
F(RtlTimeToSecondsSince1980) { u64 s = ft_get(P(FT, 0)) / 10000000, e = EPOCH_1601 + 315532800; if (s < e || s - e > 0xffffffff) return 0; *P(u32, 1) = (u32)(s - e); return 1; }
F(RtlSecondsSince1980ToTime) { ft_put(P(FT, 1), (U32(0) + EPOCH_1601 + 315532800) * 10000000); return 0; }
F(RtlSystemTimeToLocalTime) { ft_put(P(FT, 1), ft_get(P(FT, 0)) + (u64)(tz_off() * 10000000)); return 0; }
F(RtlLocalTimeToSystemTime) { ft_put(P(FT, 1), ft_get(P(FT, 0)) - (u64)(tz_off() * 10000000)); return 0; }
F(RtlGetSystemTimePrecise) { return now_ft(); }
F(RtlQueryUnbiasedInterruptTime) { return f_QueryUnbiasedInterruptTime(c); }
F(NtGetTickCount) { return f_GetTickCount(c); }
F(RtlGetCurrentProcessorNumber) { return (u32)WIN("GetCurrentProcessorNumber", 0); }
#define f_NtGetCurrentProcessorNumber f_RtlGetCurrentProcessorNumber
F(RtlGetCurrentProcessorNumberEx) { *P(u32, 0) = (u32)WIN("GetCurrentProcessorNumber", 0) << 16; return 0; }
F(RtlIsCurrentProcess) { return arg(c, 0) == ~0ull; }
F(RtlIsCurrentThread) { return arg(c, 0) == ~0ull - 1; }
F(RtlGetNtProductType) { *P(u32, 0) = 1; return 1; }
F(RtlGetNtSystemRoot) { static u16 t[16]; a2w("C:\\Windows", -1, t, 16); return (u64)t; }
F(RtlGetSuiteMask) { return 0x100; }
F(RtlGetProductInfo) { *P(u32, 4) = 48; return 1; }
F(RtlGetNtGlobalFlags) { return 0; }
F(RtlAreLongPathsEnabled) { return 1; }
F(RtlGetLastNtStatus) { return *(u32 *)(c->gs + 0x1250); }
F(RtlGetThreadErrorMode) { return (u32)WIN("GetThreadErrorMode", 0); }
F(RtlSetThreadErrorMode) { return WIN("SetThreadErrorMode", U32(0), arg(c, 1)) ? 0 : NTS_PARAM; }
F(RtlCreateHeap) { return WIN("HeapCreate", U32(0) & 5, 0, 0); }
F(RtlDestroyHeap) { return WIN("HeapDestroy", arg(c, 0)) ? 0 : arg(c, 0); }
F(RtlLockHeap) { return f_HeapLock(c); }
F(RtlUnlockHeap) { return f_HeapUnlock(c); }
F(RtlSetHeapInformation) { return f_HeapSetInformation(c) ? 0 : NTS_PARAM; }
F(RtlCompactHeap) { return 0x7fffffff; }
F(RtlGetProcessHeaps) { return f_GetProcessHeaps(c); }
F(RtlIsZeroMemory) { const u8 *p = P(u8, 0); for (u64 i = 0; i < arg(c, 1); i++) if (p[i]) return 0; return 1; }
F(RtlCompareMemoryUlong) { const u32 *p = P(u32, 0); u64 n = arg(c, 1) / 4, i = 0; while (i < n && p[i] == U32(2)) i++; return i * 4; }
#define f_RtlCopyMemoryNonTemporal f_RtlMoveMemory
#define f_RtlFillMemoryNonTemporal f_RtlFillMemory
F(RtlCrc32) { static u32 t[256]; static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER; LOCK(mu); if (!t[1]) for (u32 i = 0; i < 256; i++) { u32 v = i; for (int k = 0; k < 8; k++) v = v >> 1 ^ (v & 1 ? 0xEDB88320u : 0); t[i] = v; } UNLOCK(mu); const u8 *p = P(u8, 0); u32 v = ~U32(2); for (u64 n = arg(c, 1); n--;) v = v >> 8 ^ t[(v ^ *p++) & 255]; return ~v; }
F(RtlSetProcessIsCritical) { return 0xC0000061u; }
F(RtlSetThreadIsCritical) { return 0xC0000061u; }
static pthread_mutex_t peb_mu = PTHREAD_RECURSIVE_MUTEX_INITIALIZER_NP;
F(RtlAcquirePebLock) { LOCK(peb_mu); return 0; }
F(RtlReleasePebLock) { UNLOCK(peb_mu); return 0; }
F(DbgPrint) { log_api("DbgPrint: %s", P(char, 0) ? P(char, 0) : ""); return 0; } // chỉ ghi khuôn chữ, không điền tham số
F(DbgPrintEx) { log_api("DbgPrintEx: %s", P(char, 2) ? P(char, 2) : ""); return 0; }
F(DbgQueryDebugFilterState) { return 0; }
F(DbgUiConnectToDbg) { return 0xC0000022u; }
F(RtlImpersonateSelf) { return f_ImpersonateSelf(c) ? 0 : NTS_PARAM; }
// Dãy bit
typedef struct { u32 bits, pad; u32 *b; } Bitmap;
static bool bit_at(const Bitmap *m, u32 i) { return m->b[i / 32] >> (i % 32) & 1; }
static void bits_put(Bitmap *m, u32 i, u32 n, bool on) { for (; n && i < m->bits; i++, n--) if (on) m->b[i / 32] |= 1u << (i % 32); else m->b[i / 32] &= ~(1u << (i % 32)); }
static u32 bits_find(const Bitmap *m, u32 n, u32 hint, bool on) { if (!n) return hint & ~7u; if (hint >= m->bits) hint = 0; for (int pass = 0; pass < 2; pass++) { u32 run = 0, to = pass ? (hint + n < m->bits ? hint + n : m->bits) : m->bits; for (u32 i = pass ? 0 : hint; i < to; i++) { run = bit_at(m, i) == on ? run + 1 : 0; if (run == n) return i + 1 - n; } } return ~0u; }
F(RtlInitializeBitMap) { *P(Bitmap, 0) = (Bitmap){ U32(2), 0, P(u32, 1) }; return 0; }
F(RtlClearAllBits) { Bitmap *m = P(Bitmap, 0); memset(m->b, 0, (m->bits + 31) / 32 * 4); return 0; }
F(RtlSetAllBits) { Bitmap *m = P(Bitmap, 0); memset(m->b, 255, (m->bits + 31) / 32 * 4); return 0; }
F(RtlSetBits) { bits_put(P(Bitmap, 0), U32(1), U32(2), true); return 0; }
F(RtlClearBits) { bits_put(P(Bitmap, 0), U32(1), U32(2), false); return 0; }
F(RtlSetBit) { bits_put(P(Bitmap, 0), U32(1), 1, true); return 0; }
F(RtlClearBit) { bits_put(P(Bitmap, 0), U32(1), 1, false); return 0; }
F(RtlTestBit) { return bit_at(P(Bitmap, 0), U32(1)); }
F(RtlFindClearBits) { return bits_find(P(Bitmap, 0), U32(1), U32(2), false); }
F(RtlFindSetBits) { return bits_find(P(Bitmap, 0), U32(1), U32(2), true); }
F(RtlFindClearBitsAndSet) { u32 i = bits_find(P(Bitmap, 0), U32(1), U32(2), false); if (i != ~0u) bits_put(P(Bitmap, 0), i, U32(1), true); return i; }
F(RtlFindSetBitsAndClear) { u32 i = bits_find(P(Bitmap, 0), U32(1), U32(2), true); if (i != ~0u) bits_put(P(Bitmap, 0), i, U32(1), false); return i; }
F(RtlNumberOfSetBits) { Bitmap *m = P(Bitmap, 0); u32 n = 0; for (u32 i = 0; i < m->bits; i++) n += bit_at(m, i); return n; }
F(RtlNumberOfClearBits) { return P(Bitmap, 0)->bits - (u32)f_RtlNumberOfSetBits(c); }
static bool bits_all(const Bitmap *m, u32 i, u32 n, bool on) { if (!n || i + (u64)n > m->bits) return false; for (; n; i++, n--) if (bit_at(m, i) != on) return false; return true; }
F(RtlAreBitsSet) { return bits_all(P(Bitmap, 0), U32(1), U32(2), true); }
F(RtlAreBitsClear) { return bits_all(P(Bitmap, 0), U32(1), U32(2), false); }
F(RtlFindMostSignificantBit) { return arg(c, 0) ? 63u - (u32)__builtin_clzll(arg(c, 0)) : 0xff; }
F(RtlFindLeastSignificantBit) { return arg(c, 0) ? (u32)__builtin_ctzll(arg(c, 0)) : 0xff; }

// ======== ntdll: đối tượng, section, tiến trình ========

static const char *oa_name(u64 oa, char *b, size_t cap) { // tên đối tượng, bỏ phần \BaseNamedObjects\ ở đầu
    if (!oa || !*(u64 *)(oa + 16)) return NULL;
    UStr *u = *(UStr **)(oa + 16); w2a((u16 *)u->buf, u->len / 2, b, cap); char *p = strstr(b, "BaseNamedObjects\\"); return p ? p + 17 : b;
}
F(NtCreateSection) { // (*handle, quyền, oa, *cỡ, bảo vệ, thuộc tính, tệp)
    char b[512]; const char *n = oa_name(arg(c, 2), b, sizeof b); u16 *nw = n ? a2w_dup(n) : NULL; u64 size = P(u64, 3) ? *P(u64, 3) : 0, attr = U32(5) & 0x0f000000; if (attr == 0x08000000) attr = 0;
    u64 h = WIN("CreateFileMappingW", arg(c, 6) ? arg(c, 6) : BAD_HANDLE, 0, U32(4) | attr, size >> 32, (u32)size, (u64)nw); free(nw); if (!h) return to_status(get_err(c)); *P(u64, 0) = h; return 0;
}
F(NtOpenSection) { char b[512]; const char *n = oa_name(arg(c, 2), b, sizeof b); if (!n) return NTS_PARAM; u16 *nw = a2w_dup(n); u64 h = WIN("OpenFileMappingW", U32(1) & 6 ? U32(1) & 6 : 4, 0, (u64)nw); free(nw); if (!h) return 0xC0000034u; *P(u64, 0) = h; return 0; }
F(NtMapViewOfSection) { // (section, tiến trình, *gốc, -, -, *lệch, *cỡ, -, loại, bảo vệ)
    u64 off = P(u64, 5) ? *P(u64, 5) : 0, size = *P(u64, 6); u32 p = U32(9) & 0xff, want = p == 2 ? 4 : p == 4 ? 6 : p == 8 ? 1 : p == 0x10 || p == 0x20 ? 0x24 : p == 0x40 ? 0x26 : p == 0x80 ? 0x21 : 0; if (arg(c, 1) != ~0ull && (u32)arg(c, 1) != ~0u) return 0xC0000022u; if (!want) return 0xC0000045u;
    u64 at = WIN("MapViewOfFileEx", arg(c, 0), want, off >> 32, (u32)off, size, *P(u64, 2)); if (!at) return to_status(get_err(c)); Mbi m; if (!size && vm_query(at, &m)) size = m.size; *P(u64, 2) = at; *P(u64, 6) = round_up(size, PG); return 0;
}
F(NtUnmapViewOfSection) { Mbi m; if (!vm_query(arg(c, 1), &m) || m.state == 0x10000) return 0xC0000019u; return WIN("UnmapViewOfFile", m.alloc_base) ? 0 : 0xC0000019u; }
F(NtUnmapViewOfSectionEx) { return f_NtUnmapViewOfSection(c); }
F(NtExtendSection) { return NTS_NOTSUP; }
F(NtQuerySection) { Mapping *m = (Mapping *)handle_get(arg(c, 0), OBJ_MAPPING); if (!m) return NTS_HANDLE; u64 size = m->size; obj_put(&m->o); if (U32(1)) return 0xC0000049u; if (arg(c, 3) < 24) return 0xC0000004u; u64 *o = P(u64, 2); o[0] = 0; o[1] = 0x8000000; o[2] = size; if (P(u64, 4)) *P(u64, 4) = 24; return 0; }
F(NtReadVirtualMemory) { u64 got = 0; if (WIN("ReadProcessMemory", arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3), (u64)&got)) { if (P(u64, 4)) *P(u64, 4) = got; return 0; } if (P(u64, 4)) *P(u64, 4) = got; return got ? 0x8000000Du : to_status(get_err(c)); }
F(NtWriteVirtualMemory) { u64 got = 0; bool ok = WIN("WriteProcessMemory", arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3), (u64)&got); if (P(u64, 4)) *P(u64, 4) = got; return ok ? 0 : to_status(get_err(c)); }
F(NtLockVirtualMemory) { return 0; }
F(NtUnlockVirtualMemory) { return 0; }
F(NtFlushVirtualMemory) { return WIN("FlushViewOfFile", *P(u64, 1), *P(u64, 2)) ? 0 : NTS_PARAM; }
F(NtFlushProcessWriteBuffers) { return f_FlushProcessWriteBuffers(c); }
F(NtAllocateVirtualMemoryEx) { if (U32(6)) return NTS_PARAM; return f_NtAllocateVirtualMemory((c->r[R8] = 0, *(arg_home(c) + 5) = U32(4), *(arg_home(c) + 4) = U32(3), c->r[R9] = arg(c, 2), c)); }
F(NtDuplicateObject) { u64 out = 0; if (!WIN("DuplicateHandle", arg(c, 0), arg(c, 1), arg(c, 2) ? arg(c, 2) : ~0ull, arg(c, 3) ? (u64)&out : 0, U32(4), !!(U32(5) & 2), U32(6) & 3)) return to_status(get_err(c)); if (P(u64, 3)) *P(u64, 3) = out; return 0; }
F(NtCompareObjects) { return WIN("CompareObjectHandles", arg(c, 0), arg(c, 1)) ? 0 : 0xC00001ACu; }
F(NtOpenProcess) { u64 *id = P(u64, 3); if (!id) return NTS_PARAM; u64 h = WIN("OpenProcess", U32(1), 0, (u32)id[0]); if (!h) return get_err(c) == E_PARAM ? 0xC000000Bu : to_status(get_err(c)); *P(u64, 0) = h; return 0; }
F(NtQueryObject) { // 0 cơ bản, 1 tên, 2 loại, 4 cờ
    Obj *o = NULL; u32 cls = U32(1), cap = U32(3), n; u8 b[1200] = { 0 }; u64 at = arg(c, 2); if (cls != 3 && !(o = handle_get(arg(c, 0), OBJ_ANY))) return NTS_HANDLE; int t = o ? o->type : 0; char host[PMAX] = "";
    if (t == OBJ_SHARED) {
        extern int guest_sync_type(const Obj *);
        t = guest_sync_type(o);
    }
    u32 granted = o ? mapping_rights(arg(c, 0), o) : 0;
    if (o && t == OBJ_FILE && ((File *)o)->host) snprintf(host, sizeof host, "%s", ((File *)o)->host);
    obj_put(o);
    static const char *const kind[] = { [OBJ_FILE] = "File", [OBJ_MAPPING] = "Section", [OBJ_EVENT] = "Event", [OBJ_MUTEX] = "Mutant", [OBJ_SEMAPHORE] = "Semaphore", [OBJ_THREAD] = "Thread", [OBJ_PROCESS] = "Process", [OBJ_TIMER] = "Timer", [OBJ_KEY] = "Key", [OBJ_OTHER] = "Token" };
    if (cls == 0) { n = 56; *(u32 *)(b + 4) = granted == ~0u || arg(c,0) >= ~1ull ? 0x1fffff : granted; *(u32 *)(b + 8) = 2; *(u32 *)(b + 12) = 1; }
    else if (cls == 1) { char p[PMAX], q[PMAX + 40] = ""; if (*host) { path_win(host, p, sizeof p); snprintf(q, sizeof q, "\\Device\\HarddiskVolume%d%s", p[0] == 'C' ? 1 : 2, p + 2); } u32 k = (u32)a2w(q, -1, (u16 *)(b + 16), 590) * 2; n = k ? 18 + k : 16; if (k) *(UStr *)(void *)b = (UStr){ (u16)k, (u16)(k + 2), 0, at + 16 }; }
    else if (cls == 2) { const char *s = t > 0 && t <= OBJ_OTHER && kind[t] ? kind[t] : "File"; u32 k = (u32)a2w(s, -1, (u16 *)(b + 104), 40) * 2; *(UStr *)(void *)b = (UStr){ (u16)k, (u16)(k + 2), 0, at + 104 }; n = 104 + k + 2; }
    else if (cls == 4) { u32 fl = 0; WIN("GetHandleInformation", arg(c, 0), (u64)&fl); b[0] = fl & 1; b[1] = fl >> 1 & 1; n = 2; }
    else return 0xC0000003u;
    if (WOW_ON && (cls == 1 || cls == 2)) {
        // UNICODE_STRING ngắn hơn 8 byte, các trường thống kê còn lại giữ nguyên.
        u32 ptr = (b[0] || b[1]) ? (u32)at + (cls == 1 ? 8 : 96) : 0;
        memcpy(b + 4, &ptr, 4);
        memmove(b + 8, b + 16, n - 16);
        n -= 8;
    }
    if (P(u32, 4)) *P(u32, 4) = n;
    if (cap < n) return 0xC0000004u;
    memcpy((void *)at, b, n); return 0;
}
F(NtSetInformationObject) { if (U32(1) != 4 || U32(3) < 2) return 0xC0000003u; const u8 *b = P(u8, 2); return WIN("SetHandleInformation", arg(c, 0), 3, (b[0] ? 1u : 0) | (b[1] ? 2u : 0)) ? 0 : NTS_HANDLE; }
F(NtCreateIoCompletion) { u64 h = WIN("CreateIoCompletionPort", BAD_HANDLE, 0, 0, U32(3)); if (!h) return to_status(get_err(c)); *P(u64, 0) = h; return 0; }
F(NtSetIoCompletion) { Port *p = port_get(c, arg(c, 0)); if (!p) return NTS_HANDLE; port_post(p, arg(c, 1), arg(c, 2), (u32)arg(c, 4), U32(3)); obj_put(&p->o); return 0; }
static i64 nt_deadline(const i64 *t) { if (!t) return -1; i64 d = *t < 0 ? -*t : *t - (i64)now_ft(); return mono_ns() + (d > 0 ? d * 100 : 0); }
static u32 port_wait(Cpu *c, u64 h, Packet *out, int max, const i64 *t, int *got, bool alertable) { Port *p = port_get(c, h); if (!p) return NTS_HANDLE; i64 end = nt_deadline(t); u32 ms = end < 0 ? ~0u : (u32)((end - mono_ns() + 999999) / 1000000 < 0 ? 0 : (end - mono_ns() + 999999) / 1000000); *got = alertable ? port_alertable(p, out, max, end) : port_take(p, out, max, ms);
    obj_put(&p->o);
    if (*got == PORT_APC) { *got = 0; return 0xc0; }
    return *got > 0 ? 0 : 0x102; }
F(NtRemoveIoCompletion) { Packet k; int n = 0; u32 r = port_wait(c, arg(c, 0), &k, 1, P(i64, 4), &n, false); if (r) return r; *P(u64, 1) = k.key; *P(u64, 2) = k.ov; u64 *io = P(u64, 3); io[0] = k.status; io[1] = k.bytes; return 0; }
F(NtRemoveIoCompletionEx) { Packet k[64]; int n = 0, max = U32(2) < 64 ? (int)U32(2) : 64; u32 r = port_wait(c, arg(c, 0), k, max, P(i64, 4), &n, U32(5) & 0xff); *P(u32, 3) = (u32)n; for (int i = 0; i < n; i++) { u64 *e = P(u64, 1) + 4 * i; e[0] = k[i].key; e[1] = k[i].ov; e[2] = k[i].status; e[3] = k[i].bytes; } return r; }
static bool nt_path(u64 at, char *p, size_t cap) { // OBJECT_ATTRIBUTES -> đường dẫn, kể cả khi tên tính từ một handle thư mục
    const u64 *oa = (const u64 *)at; const UStr *n = (const UStr *)oa[2]; *p = 0; if (!n) return false;
    if (oa[1]) { File *f = (File *)handle_get(oa[1], OBJ_FILE); if (!f) return false; path_win(f->host ? f->host : "/", p, cap - 1); obj_put(&f->o); if (n->len) strcat(p, "\\"); }
    size_t k = strlen(p); w2a((u16 *)n->buf, n->len / 2, p + k, cap - k); return true;
}
F(NtDeleteFile) { char b[PMAX], h[PMAX]; if (!nt_path(arg(c, 0), b, sizeof b) || !path_host(b, h, sizeof h)) return 0xC000003Au; struct stat st; u32 e = do_delete(h, !stat(h, &st) && S_ISDIR(st.st_mode)); return e ? to_status(e) : 0; }
static u64 nt_attr(Cpu *c, bool full) { char b[PMAX], h[PMAX]; Look o; if (!nt_path(arg(c, 0), b, sizeof b) || !path_host(b, h, sizeof h)) return 0xC000003Au; if (!look_path(h, &o)) return path_err(h) == E_NOPATH ? 0xC000003Au : 0xC0000034u; u64 *q = P(u64, 1); const struct stat st = o.st; if (pending_look(&st)) return 0xC0000056u; q[0] = o.birth; q[1] = o.access; q[2] = o.write; q[3] = ts_ft(st.st_ctim); if (full) { q[4] = (u64)st.st_blocks * 512; q[5] = S_ISDIR(st.st_mode) ? 0 : (u64)st.st_size; q[6] = o.attr; } else q[4] = o.attr; return 0; }
F(NtQueryAttributesFile) { return nt_attr(c, false); }
F(NtQueryFullAttributesFile) { return nt_attr(c, true); }
F(NtFlushBuffersFile) { u64 *io = P(u64, 1); if (!WIN("FlushFileBuffers", arg(c, 0))) return to_status(get_err(c)); if (io) io[0] = io[1] = 0; return 0; }
F(NtCancelIoFile) { if (!WIN("CancelIo", arg(c, 0))) return to_status(get_err(c)); u64 *io = P(u64, 1); if (io) io[0] = io[1] = 0; return 0; }
F(NtCancelIoFileEx) { if (!WIN("CancelIoEx", arg(c, 0), arg(c, 1))) return get_err(c) == E_NOTFOUND ? NTS_NOTFOUND : to_status(get_err(c)); u64 *io = P(u64, 2); if (io) io[0] = io[1] = 0; return 0; }
F(NtLockFile) { u32 e = 0; if (!file_lock(c, arg(c, 0), *P(u64, 5), *P(u64, 6), (U32(8) & 0xff ? 1u : 0) | (U32(9) & 0xff ? 2u : 0), NULL)) e = get_err(c); u64 *io = P(u64, 4); if (io) { io[0] = to_status(e); io[1] = 0; } return e ? to_status(e) : 0; }
F(NtUnlockFile) { return file_unlock(c, arg(c, 0), *P(u64, 2), *P(u64, 3)) ? 0 : to_status(get_err(c)); }
F(NtQueryVolumeInformationFile) { // 1 ổ, 3 cỡ, 4 loại thiết bị, 5 hệ tệp, 7 cỡ đầy đủ
    File *f = file_get(c, arg(c, 0), 0); struct statvfs s; u64 *io = P(u64, 1); u8 b[128] = { 0 }; u32 n, cap = U32(3); if (!f) return NTS_HANDLE; bool ok = f->fd >= 0 && !fstatvfs(f->fd, &s); int type = f->type; u32 serial = volume_serial(f->dev); obj_put(&f->o); if (!ok) memset(&s, 0, sizeof s); u64 unit = s.f_frsize ? s.f_frsize : PG;
    switch (U32(4)) { case 1: n = 18; *(u32 *)(b + 8) = serial; break; case 3: n = 24; *(u64 *)b = s.f_blocks; *(u64 *)(b + 8) = s.f_bavail; *(u32 *)(b + 16) = (u32)(unit / 512); *(u32 *)(b + 20) = 512; break; case 4: n = 8; *(u32 *)b = type == FT_CHAR ? 0x50 : type == FT_PIPE ? 0x11 : 7; *(u32 *)(b + 4) = 0x20000; break; case 5: n = 20; *(u32 *)b = 0x3E72EFF & ~0x3u; *(u32 *)(b + 4) = 255; *(u32 *)(b + 8) = 8; a2w("NTFS", -1, (u16 *)(b + 12), 5); break; case 7: n = 32; *(u64 *)b = s.f_blocks; *(u64 *)(b + 8) = s.f_bavail; *(u64 *)(b + 16) = s.f_bfree; *(u32 *)(b + 24) = (u32)(unit / 512); *(u32 *)(b + 28) = 512; break; default: return 0xC0000003u; }
    if (cap < n) return 0xC0000004u;
    memcpy(P(void, 2), b, n); if (io) { io[0] = 0; io[1] = n; } return 0;
}
static const u16 L_STAR[] = { '*', 0 };
F(NtQueryDirectoryFile) { // (handle, event, apc, ctx, *io, ra, cỡ, loại, một mục, *mẫu, từ đầu)
    File *f = file_get(c, arg(c, 0), 0); u8 *o = P(u8, 5), *last = NULL; u32 cap = U32(6), cls = U32(7), used = 0; u64 *io = P(u64, 4), r = 0; UStr *pat = USTR(9); if (!f) return NTS_HANDLE; if (!f->dir) { obj_put(&f->o); return NTS_PARAM; }
    u32 at = cls == 1 ? 64 : cls == 2 ? 68 : cls == 3 ? 94 : cls == 12 ? 12 : cls == 37 ? 104 : cls == 38 ? 80 : 0; if (!at) { obj_put(&f->o); return 0xC0000003u; }
    bool first = U32(10) & 0xff || !f->names; if (first) { const u16 *q = L_STAR; int k = 1; if (pat && pat->len) { q = (u16 *)pat->buf; k = pat->len / 2; } names_free(f->names, f->name_n); f->name_i = f->name_n = 0; f->names = dir_match(f->host, q, k, true, &f->name_n); }
    for (; f->name_i < f->name_n; f->name_i++) {
        const char *s = f->names[f->name_i]; Look o2; u32 n = (u32)a2w(s, -1, NULL, 0) * 2; if (!look_in(f->host, s, &o2)) continue; const struct stat st = o2.st; if (used + at + n > cap) { if (!last) r = used + at > cap ? 0xC0000004u : 0x80000005u; break; }
        u8 *e = o + used; memset(e, 0, at); if (last) *(u32 *)(void *)last = (u32)(e - last); u32 name_n = 60; if (cls == 12) name_n = 8; else { u64 q[6] = { o2.birth, o2.access, o2.write, ts_ft(st.st_ctim), S_ISDIR(st.st_mode) ? 0 : (u64)st.st_size, (u64)st.st_blocks * 512 }; memcpy(e + 8, q, 48); *(u32 *)(void *)(e + 56) = o2.attr; } *(u32 *)(void *)(e + name_n) = n; if (cls == 37) *(u64 *)(void *)(e + 96) = st.st_ino; if (cls == 38) *(u64 *)(void *)(e + 72) = st.st_ino;
        u16 *t = a2w_dup(s); memcpy(e + at, t, n); free(t); last = e; used += at + n; io[1] = used; used = (used + 7) & ~7u; if (U32(8) & 0xff) { f->name_i++; break; }
    }
    if (!last && !r) r = first ? 0xC000000Fu : 0x80000006u; // NO_SUCH_FILE, NO_MORE_FILES
    if (!last) io[1] = 0;
    io[0] = r; obj_put(&f->o); return r;
}
F(NtAllocateLocallyUniqueId) { static _Atomic u64 n = 0x10000; *P(u64, 0) = atomic_fetch_add(&n, 1); return 0; }
F(NtAllocateUuids) { random_fill(P(void, 0), 8); return 0; }
F(NtQueryDefaultLocale) { *P(u32, 1) = LCID_US; return 0; }
F(NtQueryDefaultUILanguage) { *P(u16, 0) = LCID_US; return 0; }
#define f_NtQueryInstallUILanguage f_NtQueryDefaultUILanguage
F(NtSetThreadExecutionState) { *P(u32, 1) = 0x80000000u; return 0; }
F(NtQueryLicenseValue) { return 0xC0000034u; }
F(NtDebugActiveProcess) { return 0xC0000022u; }
F(NtSetDebugFilterState) { return 0xC0000022u; }
F(NtQueryDebugFilterState) { return 0; }
F(NtSystemDebugControl) { return 0xC0000354u; } // STATUS_DEBUGGER_INACTIVE
F(NtSetSystemInformation) { return 0xC0000061u; }
extern u32 svc_driver_start(Cpu *c, const char *name), svc_driver_stop(Cpu *c, const char *name); // nt_dichvu.c
static u64 nt_driver(Cpu *c, bool load) { // tên là khóa \Registry\Machine\System\CurrentControlSet\Services\X
    if (!opt_on(OPT_DRIVER)) return 0xC0000061u;
    UStr *u = P(UStr, 0); if (!u || !u->buf || !u->len) return 0xC000000Du;
    char *p = w2a_dup((u16 *)u->buf, u->len / 2), *s = strrchr(p, '\\'); u32 old = get_err(c), e = strncasecmp(p, "\\Registry\\Machine\\System\\", 25) || !s ? 2 : load ? svc_driver_start(c, s + 1) : svc_driver_stop(c, s + 1);
    free(p); set_err(c, old); return e == 1060 ? 0xC0000034u : e == 1056 ? 0xC000010Eu : e == 1052 ? 0xC0000010u : e == 1062 ? 0xC0000034u : to_status(e);
}
F(NtLoadDriver) { return nt_driver(c, true); }
F(NtUnloadDriver) { return nt_driver(c, false); }
F(NtShutdownSystem) { return 0xC0000061u; }
F(NtRaiseHardError) { if (P(u32, 5)) *P(u32, 5) = 1; return 0xC0000061u; }
F(NtIsProcessInJob) { u32 in = 0; return WIN("IsProcessInJob", arg(c, 0), arg(c, 1), (u64)&in) ? in ? 0x124 : 0x123 : to_status(get_err(c)); }
F(NtOpenDirectoryObject) { return 0xC0000034u; }
F(NtOpenSymbolicLinkObject) { return 0xC0000034u; }
F(NtPowerInformation) { return 0xC0000002u; }
F(NtCreateProcessEx) { return 0xC0000002u; }
F(NtCreateUserProcess) { return 0xC0000002u; }
F(RtlFindExportedRoutineByName) { return WIN("GetProcAddress", arg(c, 0), arg(c, 1)); }
F(RtlQueryEnvironmentVariable) { // (môi trường, tên, n chữ, ra, cỡ chữ, *cần)
    if (arg(c, 0)) return NTS_NOTSUP;
    char *n = w2a_dup(P(u16, 1), (i64)arg(c, 2)), *v = env_dup(n); free(n); if (!v) return 0xC0000100u; u32 k = (u32)a2w(v, -1, NULL, 0), r = 0; if (P(u64, 5)) *P(u64, 5) = arg(c, 4) > k ? k : k + 1; if (arg(c, 4) < k) r = NTS_SMALL; else { u16 *t = a2w_dup(v); memcpy(P(void, 3), t, (k + (arg(c, 4) > k)) * 2); free(t); } free(v); return r; }
F(RtlQueryEnvironmentVariable_U) { if (arg(c, 0)) return NTS_NOTSUP; UStr *u = USTR(1), *o = USTR(2); char *n = w2a_dup((u16 *)u->buf, u->len / 2), *v = env_dup(n); free(n); if (!v) return 0xC0000100u; u32 k = (u32)a2w(v, -1, NULL, 0) * 2, r = 0; o->len = (u16)k; if (o->max < k) r = NTS_SMALL; else { u16 *t = a2w_dup(v); memcpy((void *)o->buf, t, k + (o->max > k + 1 ? 2 : 0)); free(t); } free(v); return r; }
F(RtlSetEnvironmentVariable) { if (arg(c, 0)) return NTS_NOTSUP; UStr *u = USTR(1), *v = USTR(2); char *n = w2a_dup((u16 *)u->buf, u->len / 2), *t = v && v->buf ? w2a_dup((u16 *)v->buf, v->len / 2) : NULL; env_set(n, t); free(n); free(t); return 0; }
F(RtlGetCurrentDirectory_U) { char d[PMAX]; cwd_get(d, sizeof d); size_t n = strlen(d); if (n > 3) strcpy(d + n, "\\"); u32 k = (u32)a2w(d, -1, NULL, 0) * 2; if (U32(0) <= k) return k + 2; a2w(d, -1, P(u16, 1), k / 2 + 1); return k; }
F(RtlSetCurrentDirectory_U) { char *p = w2a_dup((u16 *)USTR(0)->buf, USTR(0)->len / 2); u32 e = cwd_set(p); free(p); return e ? to_status(e) : 0; }
F(RtlGetFullPathName_U) { bool w = true; STR(p, 0); char f[PMAX]; if (!p || !*p || !path_full(p, f, sizeof f)) return 0; u32 k = (u32)a2w(f, -1, NULL, 0) * 2; if (U32(1) <= k) return k + 2; a2w(f, -1, P(u16, 2), k / 2 + 1); if (P(u64, 3)) { u16 *o = P(u16, 2), *b = o; for (u16 *q = o; *q; q++) if (*q == '\\') b = q + 1; *P(u64, 3) = *b ? (u64)b : 0; } return k; }
F(RtlDosPathNameToNtPathName_U_WithStatus) { bool w = true; STR(p, 0); char f[PMAX], n[PMAX + 8]; UStr *u = USTR(1); if (!p || !*p || !path_full(!strncmp(p, "\\\\?\\", 4) ? p + 4 : p, f, sizeof f)) return 0xC0000033u; snprintf(n, sizeof n, "\\??\\%s", f); u32 k = (u32)a2w(n, -1, NULL, 0); u16 *b = heap_alloc(&proc_heap, 2 * (size_t)k + 2, false); a2w(n, -1, b, k + 1); *u = (UStr){ (u16)(2 * k), (u16)(2 * k + 2), 0, (u64)b }; if (P(u64, 2)) { u16 *e = b; for (u16 *q = b; *q; q++) if (*q == '\\') e = q + 1; *P(u64, 2) = *e ? (u64)e : 0; } if (P(void, 3)) memset(P(void, 3), 0, 32); return 0; }
F(RtlDosPathNameToNtPathName_U) { return !f_RtlDosPathNameToNtPathName_U_WithStatus(c); }
#define f_RtlDosPathNameToRelativeNtPathName_U f_RtlDosPathNameToNtPathName_U
#define f_RtlDosPathNameToRelativeNtPathName_U_WithStatus f_RtlDosPathNameToNtPathName_U_WithStatus
F(RtlReleaseRelativeName) { return 0; }
F(RtlDetermineDosPathNameType_U) { const u16 *p = P(u16, 0); bool a = p[0] == '\\' || p[0] == '/', b = a && (p[1] == '\\' || p[1] == '/'); return b ? (p[2] == '.' || p[2] == '?') ? p[3] == '\\' || p[3] == '/' ? 6 : p[3] ? 1 : 7 : 1 : a ? 4 : p[0] && p[1] == ':' ? p[2] == '\\' || p[2] == '/' ? 2 : 3 : 5; }
F(RtlDoesFileExists_U) { bool w = true; STR(p, 0); char h[PMAX]; return p && path_host(p, h, sizeof h) && !access(h, F_OK); }
F(RtlIsDosDeviceName_U) { return 0; }

#define NZ(n) { "ntdll", "Nt" #n, f_Nt##n, NULL }, { "ntdll", "Zw" #n, f_Nt##n, NULL },
#define NN(n, f) { "ntdll", #n, f_##f, NULL },
#define KM(n, f) { "kernel32", #n, f_##f, NULL },
#define EXT_TABLE \
    K(ReadDirectoryChangesW) K(ReadDirectoryChangesExW) K2(FindFirstChangeNotification) K(FindNextChangeNotification) K(FindCloseChangeNotification) K(ReadFileEx) K(WriteFileEx) K(ReadFileScatter) K(WriteFileGather) \
    K2(FindFirstVolume) K2(FindNextVolume) K(FindVolumeClose) K2(GetVolumePathNamesForVolumeName) K2(SetVolumeMountPoint) K2(DeleteVolumeMountPoint) K2(DefineDosDevice) K(FindFirstFileNameW) K(FindNextFileNameW) K(FindFirstStreamW) K(FindNextStreamW) K(OpenFileById) K(CopyFile2) \
    K2(NeedCurrentDirectoryForExePath) K2(CheckNameLegalDOS8Dot3) K2(SetFileShortName) K2(CreateMailslot) K2(LZOpenFile) K(LZInit) K(LZClose) K(LZRead) K(LZSeek) K(LZCopy) K(DebugBreak) K(DebugBreakProcess) K(DebugActiveProcess) K(DebugActiveProcessStop) K(DebugSetProcessKillOnExit) \
    K(WaitForDebugEvent) K(WaitForDebugEventEx) K(ContinueDebugEvent) K(FatalExit) K2(FatalAppExit) K(GetProcessWorkingSetSizeEx) KP(QueryWorkingSet) KP(QueryWorkingSetEx) KP(GetWsChanges) KP(GetWsChangesEx) KP(InitializeProcessForWsWatch) KP(EnumDeviceDrivers) KP2(GetDeviceDriverBaseName) KP2(GetDeviceDriverFileName) KP2(EnumPageFiles) \
    I(QueryWorkingSet) I(QueryWorkingSetEx) I(GetWsChanges) I(GetWsChangesEx) I(InitializeProcessForWsWatch) I(EnumDeviceDrivers) I2(GetDeviceDriverBaseName) I2(GetDeviceDriverFileName) I2(EnumPageFiles) K(GetProcessDEPPolicy) K(GetProcessShutdownParameters) K(IsProcessCritical) K(IsWow64GuestMachineSupported) \
    K(GetSystemRegistryQuota) K(GetSystemFileCacheSize) K(SetSystemFileCacheSize) K(GetNumaNodeProcessorMaskEx) K(GetNumaProcessorNodeEx) K(GetNumaAvailableMemoryNode) K(GetNumaAvailableMemoryNodeEx) K(GetNumaProximityNode) K(GetNumaProximityNodeEx) K(GetNumaNodeNumberFromHandle) K(CreateMemoryResourceNotification) K(QueryMemoryResourceNotification) \
    K(AllocateUserPhysicalPages) K(MapUserPhysicalPages) K(FreeUserPhysicalPages) K(QueryIdleProcessorCycleTime) K(Toolhelp32ReadProcessMemory) K(Heap32ListFirst) K(Heap32ListNext) K(Heap32First) K(Heap32Next) K(PssCaptureSnapshot) K(PssQuerySnapshot) K(PssFreeSnapshot) K(GetApplicationRestartSettings) \
    K(ApplicationRecoveryInProgress) K(ApplicationRecoveryFinished) K(UnregisterApplicationRecoveryCallback) K(WerUnregisterFile) K(WerUnregisterMemoryBlock) K(WerUnregisterRuntimeExceptionModule) K(WerRegisterCustomMetadata) K(WerUnregisterCustomMetadata) K(WerRegisterExcludedMemoryBlock) K(WerUnregisterExcludedMemoryBlock) \
    K(WerRegisterAdditionalProcess) K(WerUnregisterAdditionalProcess) K(WerRegisterAppLocalDump) K(WerUnregisterAppLocalDump) K(GetCurrentPackageInfo) K(GetPackagePath) K(OpenPackageInfoByFullName) K(OpenPackageInfoByFullNameForUser) K(ClosePackageInfo) K(GetPackageInfo) K(GetPackageApplicationIds) K(BaseSetLastNTError) K(GetCurrentPackagePath) K(GetCurrentApplicationUserModelId) K(GetPackageFamilyName) K(GetPackageFullName) K(GetPackageId) K(GetApplicationUserModelId) K(GetPackagesByPackageFamily) \
    K(FindPackagesByPackageFamily) K(AppPolicyGetClrCompat) K(AppPolicyGetCreateFileAccess) K(AppPolicyGetLifecycleManagement) K(AppPolicyGetMediaFoundationCodecLoading) K2(CreateBoundaryDescriptor) K(DeleteBoundaryDescriptor) K(AddSIDToBoundaryDescriptor) K(AddIntegrityLabelToBoundaryDescriptor) K2(CreatePrivateNamespace) K2(OpenPrivateNamespace) K(ClosePrivateNamespace) \
    K(GetCommState) K(SetCommState) K(GetCommTimeouts) K(SetCommTimeouts) K(GetCommMask) K(SetCommMask) K(GetCommProperties) K(GetCommModemStatus) K(ClearCommError) K(PurgeComm) K(SetupComm) K(EscapeCommFunction) K(WaitCommEvent) K(SetCommBreak) K(ClearCommBreak) K(TransmitCommChar) K(GetCommConfig) K(SetCommConfig) \
    K(GetMailslotInfo) K(SetMailslotInfo) K2(BuildCommDCB) K2(SetComputerName) K2(SetComputerNameEx) K(SetTimeZoneInformation) K(SetDynamicTimeZoneInformation) K(SetSystemTimeAdjustment) K2(SetFirmwareEnvironmentVariable) K2(BeginUpdateResource) K2(UpdateResource) K2(EndUpdateResource) \
    K(BackupRead) K(BackupWrite) K(BackupSeek) K(IsBadHugeReadPtr) K(IsBadHugeWritePtr) K(GlobalCompact) K(LocalCompact) K(LocalShrink) K(GlobalFix) K(GlobalUnfix) K(GlobalWire) K(GlobalUnWire) K2(GlobalAddAtomEx) K(InitAtomTable) K2(GetPrivateProfileStruct) K2(WritePrivateProfileStruct) K2(WritePrivateProfileSection) \
    K2(WriteProfileString) K2(GetProfileSection) K2(GetConsoleAlias) K2(AddConsoleAlias) K2(GetConsoleAliasesLength) K2(GetConsoleAliases) K(GetConsoleSelectionInfo) K(GetConsoleHistoryInfo) K(SetConsoleHistoryInfo) K(GetCurrentConsoleFont) K(GetConsoleFontSize) K(SetConsoleDisplayMode) K(CreatePseudoConsole) K(ResizePseudoConsole) \
    K(ClosePseudoConsole) K(ReadConsoleOutputAttribute) K(IsValidLanguageGroup) K(IsValidNLSVersion) K(GetFileMUIPath) K(GetFileMUIInfo) K(GetUILanguageInfo) K(NotifyUILanguageChange) K2(GetGeoInfo) K(GetGeoInfoEx) K(EnumSystemGeoID) K(EnumSystemGeoNames) K(SetUserGeoID) K(EnumDateFormatsExEx) K2(EnumDateFormatsEx) K(EnumTimeFormatsEx) \
    K(GetStringScripts) K(VerifyScripts) K(GetCurrencyFormatEx) K(FoldStringA) K(IdnToAscii) K(IdnToUnicode) KM(lstrcat, lstrcatA) KM(lstrcmp, lstrcmpA) KM(lstrcmpi, lstrcmpiA) KM(lstrcpy, lstrcpyA) KM(lstrcpyn, lstrcpynA) KM(lstrlen, lstrlenA) KM(ReplaceFile, ReplaceFileW) \
    N(RtlInitUnicodeStringEx) N(RtlInitAnsiStringEx) NN(RtlInitString, RtlInitAnsiString) NN(RtlInitStringEx, RtlInitAnsiStringEx) NN(RtlInitUTF8String, RtlInitAnsiString) N(RtlCreateUnicodeString) N(RtlCreateUnicodeStringFromAsciiz) N(RtlCopyUnicodeString) N(RtlCopyString) N(RtlAppendUnicodeToString) N(RtlAppendUnicodeStringToString) \
    N(RtlDuplicateUnicodeString) N(RtlUpcaseUnicodeString) N(RtlDowncaseUnicodeString) N(RtlPrefixUnicodeString) N(RtlHashUnicodeString) N(RtlEqualString) N(RtlFindCharInUnicodeString) N(RtlIntegerToUnicodeString) N(RtlInt64ToUnicodeString) N(RtlIntegerToChar) N(RtlLargeIntegerToChar) N(RtlUnicodeStringToInteger) N(RtlCharToInteger) \
    N(RtlMultiByteToUnicodeN) NN(RtlOemToUnicodeN, RtlMultiByteToUnicodeN) N(RtlMultiByteToUnicodeSize) N(RtlUnicodeToMultiByteN) NN(RtlUnicodeToOemN, RtlUnicodeToMultiByteN) N(RtlUnicodeToMultiByteSize) N(RtlUnicodeToUTF8N) N(RtlUTF8ToUnicodeN) N(RtlAnsiStringToUnicodeSize) NN(RtlxAnsiStringToUnicodeSize, RtlAnsiStringToUnicodeSize) \
    N(RtlUnicodeStringToAnsiSize) NN(RtlxUnicodeStringToAnsiSize, RtlUnicodeStringToAnsiSize) NN(RtlOemStringToUnicodeString, RtlAnsiStringToUnicodeString) NN(RtlUnicodeStringToOemString, RtlUnicodeStringToAnsiString) NN(RtlUTF8StringToUnicodeString, RtlAnsiStringToUnicodeString) NN(RtlUnicodeStringToUTF8String, RtlUnicodeStringToAnsiString) \
    NN(RtlFreeOemString, RtlFreeAnsiString) NN(RtlFreeUTF8String, RtlFreeAnsiString) N(RtlGUIDFromString) N(RtlStringFromGUID) N(RtlIpv4AddressToStringA) N(RtlIpv4AddressToStringW) N(RtlIpv4StringToAddressA) N(RtlIpv4StringToAddressW) N(RtlIpv6AddressToStringA) N(RtlIpv6AddressToStringW) N(RtlIpv6StringToAddressA) N(RtlIpv6StringToAddressW) \
    N(RtlEthernetAddressToStringA) N(RtlEthernetAddressToStringW) N(RtlTimeToTimeFields) N(RtlTimeFieldsToTime) N(RtlTimeToSecondsSince1980) N(RtlSecondsSince1980ToTime) N(RtlSystemTimeToLocalTime) N(RtlLocalTimeToSystemTime) N(RtlGetSystemTimePrecise) N(RtlQueryUnbiasedInterruptTime) NZ(GetTickCount) NZ(GetCurrentProcessorNumber) \
    N(RtlGetCurrentProcessorNumber) N(RtlGetCurrentProcessorNumberEx) N(RtlIsCurrentProcess) N(RtlIsCurrentThread) N(RtlGetNtProductType) N(RtlGetNtSystemRoot) N(RtlGetSuiteMask) N(RtlGetProductInfo) N(RtlGetNtGlobalFlags) N(RtlAreLongPathsEnabled) N(RtlGetLastNtStatus) N(RtlGetThreadErrorMode) N(RtlSetThreadErrorMode) \
    N(RtlCreateHeap) N(RtlDestroyHeap) N(RtlLockHeap) N(RtlUnlockHeap) N(RtlSetHeapInformation) N(RtlCompactHeap) N(RtlGetProcessHeaps) N(RtlIsZeroMemory) N(RtlCompareMemoryUlong) N(RtlCopyMemoryNonTemporal) N(RtlFillMemoryNonTemporal) N(RtlCrc32) N(RtlSetProcessIsCritical) N(RtlSetThreadIsCritical) N(RtlAcquirePebLock) N(RtlReleasePebLock) \
    N(DbgBreakPoint) N(DbgUserBreakPoint) N(DbgPrint) N(DbgPrintEx) N(DbgQueryDebugFilterState) N(DbgUiConnectToDbg) N(RtlImpersonateSelf) N(RtlInitializeBitMap) N(RtlClearAllBits) N(RtlSetAllBits) N(RtlSetBits) N(RtlClearBits) N(RtlSetBit) N(RtlClearBit) N(RtlTestBit) N(RtlFindClearBits) N(RtlFindSetBits) N(RtlFindClearBitsAndSet) \
    N(RtlFindSetBitsAndClear) N(RtlNumberOfSetBits) N(RtlNumberOfClearBits) N(RtlAreBitsSet) N(RtlAreBitsClear) N(RtlFindMostSignificantBit) N(RtlFindLeastSignificantBit) NZ(CreateSection) NZ(OpenSection) NZ(MapViewOfSection) NZ(UnmapViewOfSection) NZ(UnmapViewOfSectionEx) NZ(ExtendSection) NZ(QuerySection) NZ(ReadVirtualMemory) \
    NZ(WriteVirtualMemory) NZ(LockVirtualMemory) NZ(UnlockVirtualMemory) NZ(FlushVirtualMemory) NZ(FlushProcessWriteBuffers) NZ(AllocateVirtualMemoryEx) NZ(DuplicateObject) NZ(CompareObjects) NZ(OpenProcess) NZ(QueryObject) NZ(SetInformationObject) NZ(CreateIoCompletion) NZ(SetIoCompletion) NZ(RemoveIoCompletion) NZ(RemoveIoCompletionEx) \
    NZ(DeleteFile) NZ(QueryAttributesFile) NZ(QueryFullAttributesFile) NZ(FlushBuffersFile) NZ(CancelIoFile) NZ(CancelIoFileEx) NZ(LockFile) NZ(UnlockFile) NZ(QueryVolumeInformationFile) NZ(QueryDirectoryFile) NZ(DeviceIoControlFile) NZ(FsControlFile) NZ(AllocateLocallyUniqueId) NZ(AllocateUuids) NZ(QueryDefaultLocale) \
    NZ(QueryDefaultUILanguage) NZ(QueryInstallUILanguage) NZ(SetThreadExecutionState) NZ(QueryLicenseValue) NZ(DebugActiveProcess) NZ(SetDebugFilterState) NZ(QueryDebugFilterState) NZ(SystemDebugControl) NZ(SetSystemInformation) NZ(LoadDriver) NZ(UnloadDriver) NZ(ShutdownSystem) NZ(RaiseHardError) NZ(IsProcessInJob) \
    NZ(OpenDirectoryObject) NZ(OpenSymbolicLinkObject) NZ(PowerInformation) NZ(CreateProcessEx) NZ(CreateUserProcess) N(RtlFindExportedRoutineByName) N(RtlQueryEnvironmentVariable) N(RtlQueryEnvironmentVariable_U) N(RtlSetEnvironmentVariable) N(RtlGetCurrentDirectory_U) N(RtlSetCurrentDirectory_U) N(RtlGetFullPathName_U) \
    N(RtlDosPathNameToNtPathName_U) N(RtlDosPathNameToNtPathName_U_WithStatus) N(RtlDosPathNameToRelativeNtPathName_U) N(RtlDosPathNameToRelativeNtPathName_U_WithStatus) N(RtlReleaseRelativeName) N(RtlDetermineDosPathNameType_U) N(RtlDoesFileExists_U) N(RtlIsDosDeviceName_U)
