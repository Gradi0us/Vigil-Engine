#include "gpu_profile.h"
// Registry: cây khóa trong bộ nhớ và một nhật ký chỉ ghi thêm trên đĩa. Phần của nt_core.c, tách ra cho dễ đọc.
//
//   Tệp Windows\System32\config\vigil.reglog của ổ C: chứa mọi thay đổi, mỗi bản ghi có CRC32. Mọi tiến trình cùng ghi vào một tệp dưới
//   khóa tệp, và trước mỗi thao tác đọc thêm phần người khác vừa ghi: ai ghi sau thì thắng. Mất điện giữa chừng chỉ mất bản ghi cuối.
//   Giá trị mặc định của Windows dựng lại mỗi lần chạy và không nằm trong tệp. Khi chỉ có một tiến trình và tệp đã dài thì chép lại cho gọn.

enum { REG_SZ = 1, REG_EXPAND_SZ = 2, REG_BINARY = 3, REG_DWORD = 4, REG_MULTI_SZ = 7, REG_QWORD = 11 };
typedef struct Val { struct Val *next; char *name; u32 hash, type, size; u8 *data; bool def; } Val; // chữ cất bằng UTF-16, như Windows. def: giá trị mặc định chưa ai đổi
typedef struct Key { struct Key *next, *child, *up; char *name; u32 hash, max_data; Val *vals; u64 time; bool dead, vol, def; } Key; // vol: mất khi tắt máy
typedef struct { Val *last; u64 epoch; } RegHint;
typedef struct { Obj o; Key *k, *alt; RegHint *hint; u32 watch; } KeyObj; // watch: bộ lọc và cỡ cây của lần RegNotifyChangeKeyValue đầu
static u64 reg_epoch; // dưới reg_mu, đổi trước khi bỏ bất kỳ Val nào, kể cả replay
static _Atomic u32 reg_hints;
static Key hive[8] = { { .name = "HKCR" }, { .name = "HKCU" }, { .name = "HKLM" }, { .name = "HKU" }, { .name = "HKPD" }, { .name = "HKCC" }, { .name = "HKDD" }, { .name = "HKCULS" } };
static Key *hkcr, *hkcr_user;
#define USER_SID "S-1-5-21-0-1447642960-1-1001"
MUTEX(reg_mu);
static void reg_changed(Key *k, u32 what); // what: 1 khóa con thêm hay mất, 4 giá trị đổi

static u32 crc_table[256];
static u32 crc32_of(u32 c, const void *p, size_t n) {
    if (!crc_table[1]) for (u32 i = 0; i < 256; i++) { u32 v = i; for (int k = 0; k < 8; k++) v = v & 1 ? v >> 1 ^ 0xEDB88320u : v >> 1; crc_table[i] = v; }
    c = ~c; for (const u8 *b = p; n--; b++) c = c >> 8 ^ crc_table[(c ^ *b) & 255];
    return ~c;
}
static u32 fold_hash(const char *s, size_t n) { u32 h = 2166136261u; const u8 *p = (const u8 *)s, *e = p + n; while (p < e) { u32 u; p += utf8_get(p, (size_t)(e - p), &u, NULL); if (u < 0x10000) u = lo16((u16)u); h = (h ^ u) * 16777619u; } return h; }

static Key *key_child(Key *k, const char *name, size_t n) { u32 h = fold_hash(name, n); for (Key *i = k->child; i; i = i->next) if (i->hash == h && strlen(i->name) == n && !cmpin(i->name, name, n)) return i; return NULL; }
static bool reg_replay; // đang đọc nhật ký hoặc dựng mặc định: không ghi lại
static bool reg_default;
static u32 log_error, log_open_error;
static bool writing_log;
static bool log_put(u8 op, Key *k, const char *name, u32 type, const void *data, u32 size);
static Key *key_walk(Key *k, const char *path, bool make, bool *made) {
    if (made) *made = false;
    while (path && *path) {
        size_t n = strcspn(path, "\\");
        if (n) {
            // những khóa chỉ là tên khác của khóa thật
            Key *i = key_child(k, path, n);
            if (!i && k == &hive[3] && (!cmpin(path, USER_SID, n) || !cmpin(path, USER_SID "_Classes", n)) && n >= sizeof USER_SID - 1) i = path[sizeof USER_SID - 1] == '_' ? hkcr_user : &hive[1];
            if (!i && n == 13 && k->up == &hive[2] && !cmpi(k->name, "SYSTEM") && !cmpin(path, "ControlSet001", 13)) i = key_child(k, "CurrentControlSet", 17);
            if (!i) {
                if (!make) return NULL;
                i = calloc(1, sizeof *i);
                if (!i || !(i->name = strndup(path, n))) { free(i); log_error = E_MEMORY; return NULL; } i->hash = fold_hash(path, n); i->up = k; i->time = now_ft(); i->vol = k->vol; i->def = reg_default;
                if (!reg_replay && !log_put(1, i, NULL, i->vol, NULL, 0)) { free(i->name); free(i); return NULL; }
                Key **t = &k->child; while (*t && upper_order((*t)->name, i->name) < 0) t = &(*t)->next;
                i->next = *t; *t = i; if (made) *made = true;
                if (!reg_replay) reg_changed(k, 1);
            }
            k = i;
        }
        path += n; if (*path) path++;
    }
    return k;
}
static Val *val_find(Key *k, const char *name) { if (!name) name = ""; u32 h = fold_hash(name, strlen(name)); for (Val *v = k->vals; v; v = v->next) if (v->hash == h && !cmpi(v->name, name)) return v; return NULL; }
static bool val_set(Key *k, const char *name, u32 type, const void *data, u32 size) {
    if (!k || size > (64u << 20)) return false;
    Val *v = val_find(k, name);
    u8 *d = malloc(size + 2ull);
    if (!d) return false;
    if (size) memcpy(d, data, size);
    bool fresh = !v;
    if (fresh) {
        v = calloc(1, sizeof *v);
        if (!v || !(v->name = strdup(name ? name : ""))) { free(v); free(d); return false; }
        v->hash = fold_hash(v->name, strlen(v->name));
    }
    if (!reg_replay && !log_put(3, k, v->name, type, d, size)) {
        if (fresh) { free(v->name); free(v); }
        free(d);
        return false;
    }
    if (fresh) {
        Val **t = &k->vals;
        while (*t) t = &(*t)->next;
        *t = v;
    }
    free(v->data); v->data = d; v->size = size; v->type = type; v->def = reg_default; k->time = now_ft();
    // The allocation hint survives replacement by a shorter value.
    if (size > k->max_data) k->max_data = size;
    if (!reg_replay) reg_changed(k, 4);
    return true;
}
typedef struct Gone { struct Gone *next; char *path, *name; } Gone; // khóa hay giá trị mặc định đã bị xóa: phải nhớ lại khi chép gọn
static Gone *gone;
static size_t key_path(const Key *k, char *o, size_t cap) { if (!k->up) return (size_t)snprintf(o, cap, "%s", k->name); size_t n = key_path(k->up, o, cap); return n + (size_t)snprintf(n < cap ? o + n : NULL, n < cap ? cap - n : 0, "\\%s", k->name); }
static void gone_add(Key *k, const char *name) { char p[PMAX]; key_path(k, p, sizeof p); Gone *g = malloc(sizeof *g); *g = (Gone){ gone, strdup(p), name ? strdup(name) : NULL }; gone = g; }
static u32 val_del(Key *k, const char *n) {
    Val *v = val_find(k, n);
    if (!v) return E_NOFILE;
    if (!reg_replay && !log_put(4, k, v->name, 0, NULL, 0)) return log_error;
    reg_epoch++;
    for (Val **t = &k->vals; *t; t = &(*t)->next) if (*t == v) { *t = v->next; break; }
    if (!k->vals) k->max_data = 0;
    if (v->def) gone_add(k, v->name);
    if (!reg_replay) reg_changed(k, 4);
    free(v->name); free(v->data); free(v);
    return 0;
}
static void key_drop(Key *k) { // Key còn có thể nằm trong handle đang mở: chỉ đánh dấu, không free
    reg_epoch++;
    while (k->child) key_drop(k->child);
    for (Val *v = k->vals, *n; v; v = n) { n = v->next; free(v->name); free(v->data); free(v); }
    k->vals = NULL; k->dead = true;
    if (k->up) for (Key **t = &k->up->child; *t; t = &(*t)->next) if (*t == k) { *t = k->next; break; }
}
static void key_kill(Key *k) {
    if (!reg_replay && !log_put(2, k, NULL, 0, NULL, 0)) return;
    if (k->def) gone_add(k, NULL);
    if (!reg_replay) reg_changed(k->up ? k->up : k, 1);
    key_drop(k);
}

// ---- nhật ký ----
typedef struct { u32 size, crc; u8 op, pad[3]; u32 type, path, name, data; } LogHead; // size: cả bản ghi. path, name, data: số byte theo sau
enum { LOG_BIG = 1 << 20 };
_Static_assert(sizeof(LogHead) == 28, "vigil.reglog");
#ifdef VIGIL_SVC_RUST
extern u32 vsvc_reg_size(u32, u32, u32);
#else
static u32 vsvc_reg_size(u32 path, u32 name, u32 data) {
    u64 total = sizeof(LogHead) + (u64)path + name + data;
    return total <= (64u << 20) ? (u32)total : 0;
}
#endif
static int log_fd = -1; static u64 log_pos;
static bool log_lock(int type, off_t at, bool wait) {
    struct flock l = { .l_type = (short)type, .l_whence = SEEK_SET, .l_start = ((off_t)1 << 40) | at, .l_len = 1 };
    for (unsigned i = 0; i < 1000; i++) {
        if (!fcntl(log_fd, F_OFD_SETLK, &l)) return true;
        if (errno == EINTR) continue;
        if (!wait || (errno != EAGAIN && errno != EACCES)) return false;
        usleep(1000);
    }
    errno = EBUSY;
    return false;
}
static Key *key_by_path(const char *p, bool make) { for (int i = 0; i < 8; i++) { size_t n = strlen(hive[i].name); if (!strncmp(p, hive[i].name, n) && (!p[n] || p[n] == '\\')) return p[n] ? key_walk(&hive[i], p + n + 1, make, NULL) : &hive[i]; } return NULL; }
static bool log_apply(const LogHead *h, const char *b) {
    char *path = strndup(b, h->path), *name = strndup(b + h->path, h->name); const u8 *data = (const u8 *)b + h->path + h->name; Key *k;
    if (!path || !name) { free(path); free(name); return false; }
    bool ok = true;
    if (h->op == 1) { k = key_by_path(path, true); if (!k) ok = false; else if (h->type) k->vol = true; }
    else if (h->op == 2) { if ((k = key_by_path(path, false)) && k->up) { key_kill(k); reg_changed(k->up, 1); } }
    else if (h->op == 3) { if ((k = key_by_path(path, true))) { ok = val_set(k, name, h->type, data, h->data); if (ok) reg_changed(k, 4); } else ok = false; }
    else if (h->op == 4) { if ((k = key_by_path(path, false))) { val_del(k, name); reg_changed(k, 4); } }
    else ok = false;
    free(path); free(name);
    return ok;
}
// false: không được cắt đuôi hay nén tệp khi thiếu RAM, lỗi đọc hoặc vượt trần.
static bool log_read(void) {
    struct stat st;
    if (log_fd < 0 || fstat(log_fd, &st)) return false;
    u64 end = (u64)st.st_size;
    if (end <= log_pos) return end == log_pos;
    size_t cap = end - log_pos < 65536 ? (size_t)(end - log_pos) : 65536;
    char *b = malloc(cap);
    if (!b) return false;
    bool was = reg_replay, ok = true;
    reg_replay = true;
    size_t at = 0, used = 0, need = sizeof(LogHead);
    while (end - log_pos >= need) {
        if (used - at < need) {
            used -= at;
            if (at && used) memmove(b, b + at, used);
            at = 0;
            if (cap < need) {
                char *p = realloc(b, need);
                if (!p) { ok = false; break; }
                b = p; cap = need;
            }
            size_t n = cap - used;
            if (n > 65536) n = 65536;
            if (n > end - log_pos - used) n = (size_t)(end - log_pos - used);
            ssize_t got = pread(log_fd, b + used, n, (off_t)(log_pos + used));
            if (got < 0 && errno == EINTR) continue;
            if (got <= 0) { ok = false; break; }
            used += (size_t)got;
            continue;
        }
        LogHead h;
        memcpy(&h, b + at, sizeof h);
        u32 size = vsvc_reg_size(h.path, h.name, h.data);
        if (!size) { ok = false; break; }
        if (h.size != size) { ok = false; break; }
        if (used - at < size) { need = size; continue; }
        if (crc32_of(0, b + at + 8, size - 8) != h.crc) { ok = false; break; }
        if (!log_apply(&h, b + at + sizeof h)) { ok = false; break; }
        at += size; log_pos += size; need = sizeof h;
    }
    reg_replay = was;
    free(b);
    return ok;
}
static u8 *log_record(u8 op, const char *path, const char *name, u32 type, const void *data, u32 size) {
    LogHead h = { 0, 0, op, { 0 }, type, (u32)strlen(path), name ? (u32)strlen(name) : 0, size };
    h.size = vsvc_reg_size(h.path, h.name, size);
    if (!h.size) return NULL;
    u8 *b = malloc(h.size); if (!b) return NULL;
    memcpy(b + sizeof h, path, h.path); if (h.name) memcpy(b + sizeof h + h.path, name, h.name); if (size) memcpy(b + sizeof h + h.path + h.name, data, size);
    memcpy(b, &h, sizeof h); h.crc = crc32_of(0, b + 8, h.size - 8); memcpy(b, &h, sizeof h);
    return b;
}
// Khóa trước khi tìm khóa con hay giá trị. Đọc lại giữa chừng có thể giải phóng con trỏ đang dùng.
static void log_begin(void) {
    log_error = log_open_error;
    if (log_error) return;
    if (log_fd < 0) { log_error = E_IODEVICE; return; }
    if (!log_lock(F_WRLCK, 0, true)) { log_error = errno_to_win(errno); return; }
    writing_log = true;
    errno = 0;
    if (!log_read()) log_error = errno ? errno_to_win(errno) : E_IODEVICE;
}
static u32 log_end(void) {
    if (writing_log) log_lock(F_UNLCK, 0, false);
    writing_log = false;
    u32 e = log_error;
    log_error = 0;
    return e;
}
static bool log_put(u8 op, Key *k, const char *name, u32 type, const void *data, u32 size) {
    char path[PMAX];
    if (log_error) return false;
    if (!writing_log) { log_error = E_IODEVICE; return false; }
    if (key_path(k, path, sizeof path) >= sizeof path) { log_error = E_TOOLONG; return false; }
    u8 *b = log_record(op, path, name, type, data, size);
    if (!b) { log_error = E_MEMORY; return false; }
    u32 n = *(u32 *)b;
    struct stat st;
    if (forced("reg-unplug")) log_error = errno_to_win(ENODEV);
    else if (fstat(log_fd, &st)) log_error = errno_to_win(errno);
    else if ((u64)st.st_size < log_pos) log_error = E_IODEVICE;
    else if ((u64)st.st_size > log_pos && ftruncate(log_fd, (off_t)log_pos)) log_error = errno_to_win(errno);
    else {
        ssize_t wrote;
        do wrote = pwrite(log_fd, b, n, (off_t)log_pos); while (wrote < 0 && errno == EINTR);
        if (wrote == (ssize_t)n) log_pos += n;
        else log_error = wrote < 0 ? errno_to_win(errno) : E_DISKFULL;
    }
    free(b);
    return !log_error;
}
static void snap_put(int fd, u8 op, const char *path, const char *name, u32 type, const void *data, u32 size, bool *ok) { u8 *b = log_record(op, path, name, type, data, size); if (!b || write(fd, b, *(u32 *)b) != (ssize_t)*(u32 *)b) *ok = false; free(b); }
static void snap_key(int fd, Key *k, bool *ok) {
    char p[PMAX];
    if (k->vol || k->dead) return;
    if (key_path(k, p, sizeof p) < sizeof p) {
        if (!k->def && k->up) snap_put(fd, 1, p, NULL, 0, NULL, 0, ok);
        for (Val *v = k->vals; v; v = v->next) if (!v->def) snap_put(fd, 3, p, v->name, v->type, v->data, v->size, ok);
    }
    for (Key *c = k->child; c; c = c->next) snap_key(fd, c, ok);
}
static void log_compact(const char *path) { // chỉ khi không ai khác đang mở
    char t[PMAX]; struct stat st; bool ok = true;
    if (fstat(log_fd, &st) || st.st_size < LOG_BIG || !log_lock(F_WRLCK, 1, false)) return;
    // Tiến trình khác có thể vừa ghi xong rồi đóng tệp trước khi nâng khóa.
    if (!log_read() || fstat(log_fd, &st) || log_pos != (u64)st.st_size) return;
    if (snprintf(t, sizeof t, "%s.moi", path) >= (int)sizeof t) return;
    int fd = open(t, O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (fd < 0) return;
    for (Gone *g = gone; g; g = g->next) snap_put(fd, g->name ? 4 : 2, g->path, g->name, 0, NULL, 0, &ok);
    for (int i = 1; i < 4; i++) snap_key(fd, &hive[i], &ok);
    struct flock l = { .l_type = F_RDLCK, .l_whence = SEEK_SET, .l_start = ((off_t)1 << 40) | 1, .l_len = 1 };
    if (!ok || fsync(fd) || fstat(fd, &st) || fcntl(fd, F_OFD_SETLK, &l) || rename(t, path)) { close(fd); unlink(t); return; }
    close(log_fd); log_fd = fd; log_pos = (u64)st.st_size;
}

// ---- giá trị mặc định ----
static void reg_str(const char *path, const char *name, const char *s) { u16 *t = a2w_dup(s); val_set(key_walk(&hive[path[0] - '0'], path + 2, true, NULL), name, REG_SZ, t, (u32)(wlen(t) + 1) * 2); free(t); }
static void reg_dw(const char *path, const char *name, u32 v) { val_set(key_walk(&hive[path[0] - '0'], path + 2, true, NULL), name, REG_DWORD, &v, 4); }
static Key *display_pending;
static void reg_defaults(void) {
    #define NTV "2 SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion"
    #define WCV "2 SOFTWARE\\Microsoft\\Windows\\CurrentVersion"
    #define CCS "2 SYSTEM\\CurrentControlSet"
    #define BIOS "2 HARDWARE\\DESCRIPTION\\System\\BIOS"
    #define DISPLAY CCS "\\Control\\Class\\{4d36e968-e325-11ce-bfc1-08002be10318}\\0000"
    #define SHF "1 Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Shell Folders"
    #define USF "1 Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\User Shell Folders"
    #define SMF WCV "\\Explorer\\Shell Folders"
    #define INTL "1 Control Panel\\International"
    #define ENVK CCS "\\Control\\Session Manager\\Environment"
    static const char *const v[][3] = {
        // ProductName vẫn là "Windows 10 Pro": Windows 11 thật cũng ghi vậy, chương trình phải nhìn số bản dựng
        { NTV, "ProductName", "Windows 10 Pro" }, { NTV, "CurrentVersion", "6.3" }, { NTV, "CurrentBuild", WIN_STR(WIN_BUILD) }, { NTV, "CurrentBuildNumber", WIN_STR(WIN_BUILD) }, { NTV, "DisplayVersion", WIN_DISPLAY }, { NTV, "ReleaseId", "2009" }, { NTV, "CurrentType", "Multiprocessor Free" },
        { NTV, "EditionID", "Professional" }, { NTV, "InstallationType", "Client" }, { NTV, "SystemRoot", "C:\\Windows" }, { NTV, "PathName", "C:\\Windows" }, { NTV, "BuildLab", WIN_STR(WIN_FILE_BUILD) ".ge_release.240331-1435" }, { NTV, "BuildLabEx", WIN_STR(WIN_FILE_BUILD) ".1.amd64fre.ge_release.240331-1435" },
        { NTV, "RegisteredOwner", "vigil" }, { NTV, "RegisteredOrganization", "" }, { NTV, "ProductId", "00330-80000-00000-AA000" }, { NTV "\\ProfileList", "ProfilesDirectory", "C:\\Users" }, { NTV "\\ProfileList", "Default", "C:\\Users\\Default" }, { NTV "\\ProfileList", "Public", "C:\\Users\\Public" }, { NTV "\\ProfileList", "ProgramData", "C:\\ProgramData" },
        { NTV "\\ProfileList\\" USER_SID, "ProfileImagePath", "C:\\Users\\vigil" }, { NTV "\\FontSubstitutes", "MS Shell Dlg", "Microsoft Sans Serif" }, { NTV "\\FontSubstitutes", "MS Shell Dlg 2", "Tahoma" }, { NTV "\\FontSubstitutes", "Helv", "MS Sans Serif" }, { NTV "\\FontSubstitutes", "Helvetica", "Arial" }, { NTV "\\FontSubstitutes", "Times", "Times New Roman" },
        { WCV, "ProgramFilesDir", "C:\\Program Files" }, { WCV, "ProgramFilesDir (x86)", "C:\\Program Files (x86)" }, { WCV, "CommonFilesDir", "C:\\Program Files\\Common Files" }, { WCV, "CommonFilesDir (x86)", "C:\\Program Files (x86)\\Common Files" }, { WCV, "CommonW6432Dir", "C:\\Program Files\\Common Files" }, { WCV, "ProgramW6432Dir", "C:\\Program Files" }, { WCV, "ProgramFilesPath", "C:\\Program Files" },
        { "2 SOFTWARE\\Microsoft\\Direct3D", NULL, NULL }, { "2 SOFTWARE\\Microsoft\\Direct3D\\Drivers", NULL, NULL }, { "2 SOFTWARE\\Microsoft\\DirectDraw", NULL, NULL }, { "2 SOFTWARE\\Microsoft\\DirectInput", NULL, NULL }, { "2 SOFTWARE\\Microsoft\\DirectSound", NULL, NULL },
        { WCV "\\Uninstall", NULL, NULL }, { WCV "\\App Paths", NULL, NULL }, { WCV "\\Run", NULL, NULL }, { WCV "\\SharedDLLs", NULL, NULL }, { "2 SOFTWARE\\WOW6432Node\\Microsoft\\Windows\\CurrentVersion\\Uninstall", NULL, NULL }, { "1 Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall", NULL, NULL }, { "1 Software\\Microsoft\\Windows\\CurrentVersion\\Run", NULL, NULL },
        { ENVK, "OS", "Windows_NT" }, { ENVK, "PROCESSOR_ARCHITECTURE", "AMD64" }, { ENVK, "ComSpec", "C:\\Windows\\system32\\cmd.exe" }, { ENVK, "Path", "C:\\Windows\\system32;C:\\Windows" }, { ENVK, "PATHEXT", ".COM;.EXE;.BAT;.CMD" }, { ENVK, "TEMP", "C:\\Windows\\TEMP" }, { ENVK, "TMP", "C:\\Windows\\TEMP" }, { ENVK, "windir", "C:\\Windows" },
        { CCS "\\Control\\Session Manager\\KnownDLLs", "kernel32", "kernel32.dll" }, { CCS "\\Control\\Nls\\CodePage", "ACP", "65001" }, { CCS "\\Control\\Nls\\CodePage", "OEMCP", "65001" }, { CCS "\\Control\\Nls\\CodePage", "MACCP", "10000" }, { CCS "\\Control\\Nls\\Language", "Default", "0409" }, { CCS "\\Control\\Nls\\Language", "InstallLanguage", "0409" }, { CCS "\\Control\\Nls\\Locale", "00000409", "1" },
        { CCS "\\Control\\ComputerName\\ComputerName", "ComputerName", "VIGIL" }, { CCS "\\Control\\ComputerName\\ActiveComputerName", "ComputerName", "VIGIL" }, { CCS "\\Services\\Tcpip\\Parameters", "Hostname", "vigil" }, { CCS "\\Services\\Tcpip\\Parameters", "NV Hostname", "vigil" }, { CCS "\\Services\\Tcpip\\Parameters", "Domain", "" },
        { CCS "\\Services\\EventLog\\Application", "File", "C:\\Windows\\System32\\winevt\\Logs\\Application.evtx" }, { CCS "\\Services\\EventLog\\Application\\Application", NULL, NULL }, { CCS "\\Services\\EventLog\\Security", "File", "C:\\Windows\\System32\\winevt\\Logs\\Security.evtx" }, { CCS "\\Services\\EventLog\\Security\\Security", NULL, NULL }, { CCS "\\Services\\EventLog\\System", "File", "C:\\Windows\\System32\\winevt\\Logs\\System.evtx" }, { CCS "\\Services\\EventLog\\System\\System", NULL, NULL },
        { CCS "\\Control\\ProductOptions", "ProductType", "WinNT" }, { CCS "\\Control\\Keyboard Layouts\\00000409", "Layout Text", "US" }, { CCS "\\Control\\Keyboard Layouts\\00000409", "Layout File", "KBDUS.DLL" }, { CCS "\\Control\\GraphicsDrivers", NULL, NULL }, { CCS "\\Control\\MediaProperties\\PrivateProperties\\Joystick\\OEM", NULL, NULL },
        { DISPLAY, "DriverVersion", VIGIL_DISPLAY_VERSION }, { "2 HARDWARE\\DEVICEMAP\\VIDEO", "\\Device\\Video0", "\\Registry\\Machine\\System\\CurrentControlSet\\Control\\Class\\{4d36e968-e325-11ce-bfc1-08002be10318}\\0000" },
        { "2 HARDWARE\\DESCRIPTION\\System", "Identifier", "AT/AT COMPATIBLE" }, { BIOS, "SystemManufacturer", "Vigil" }, { BIOS, "SystemProductName", "Vigil PC" }, { BIOS, "BIOSVendor", "Vigil" }, { BIOS, "BIOSVersion", "5.0" }, { BIOS, "BaseBoardManufacturer", "Vigil" }, { BIOS, "BaseBoardProduct", "Vigil PC" },
        { "1 Control Panel\\Desktop", "FontSmoothing", "2" }, { "1 Control Panel\\Desktop", "Wallpaper", "" }, { "1 Control Panel\\Desktop", "WheelScrollLines", "3" }, { "1 Control Panel\\Desktop", "ScreenSaveActive", "0" }, { "1 Control Panel\\Mouse", "MouseSpeed", "1" }, { "1 Control Panel\\Mouse", "MouseThreshold1", "6" }, { "1 Control Panel\\Mouse", "MouseThreshold2", "10" },
        { "1 Control Panel\\Mouse", "MouseSensitivity", "10" }, { "1 Control Panel\\Mouse", "DoubleClickSpeed", "500" }, { "1 Control Panel\\Keyboard", "KeyboardDelay", "1" }, { "1 Control Panel\\Keyboard", "KeyboardSpeed", "31" }, { INTL, "LocaleName", "en-US" }, { INTL, "Locale", "00000409" }, { INTL, "sCountry", "United States" }, { INTL, "sDecimal", "." }, { INTL, "sThousand", "," },
        { INTL, "sShortDate", "M/d/yyyy" }, { INTL, "sLongDate", "dddd, MMMM d, yyyy" }, { INTL, "sTimeFormat", "h:mm:ss tt" }, { INTL "\\Geo", "Nation", "244" }, { "1 Keyboard Layout\\Preload", "1", "00000409" }, { "1 Environment", "TEMP", "C:\\Users\\vigil\\AppData\\Local\\Temp" }, { "1 Environment", "TMP", "C:\\Users\\vigil\\AppData\\Local\\Temp" },
        { "1 Volatile Environment", "USERNAME", "vigil" }, { "1 Volatile Environment", "APPDATA", "C:\\Users\\vigil\\AppData\\Roaming" }, { "1 Volatile Environment", "LOCALAPPDATA", "C:\\Users\\vigil\\AppData\\Local" }, { "1 Volatile Environment", "USERPROFILE", "C:\\Users\\vigil" },
        { SMF, "Common Documents", "C:\\Users\\Public\\Documents" }, { SMF, "Common AppData", "C:\\ProgramData" }, { SMF, "Common Desktop", "C:\\Users\\Public\\Desktop" }, { SMF, "Common Programs", "C:\\ProgramData\\Microsoft\\Windows\\Start Menu\\Programs" },
        { "0 Folder", "", "Folder" }, { "0 .exe", "", "exefile" }, { "0 exefile\\shell\\open\\command", "", "\"%1\" %*" }, { "0 .txt", "", "txtfile" }, { "0 .dll", "", "dllfile" }, { "0 CLSID", NULL, NULL }, { "0 Directory\\shell", "", "none" }, { "0 Interface", NULL, NULL }, { "0 TypeLib", NULL, NULL },
    };
    static const char *const home[][2] = { { "Personal", "Documents" }, { "AppData", "AppData\\Roaming" }, { "Local AppData", "AppData\\Local" }, { "Desktop", "Desktop" }, { "My Music", "Music" }, { "My Pictures", "Pictures" }, { "My Video", "Videos" }, { "{374DE290-123F-4565-9164-39C4925E467B}", "Downloads" }, { "{4C5C32FF-BB9D-43B0-B5B4-2D72E54EAAA4}", "Saved Games" },
        { "Favorites", "Favorites" }, { "Start Menu", "AppData\\Roaming\\Microsoft\\Windows\\Start Menu" }, { "Programs", "AppData\\Roaming\\Microsoft\\Windows\\Start Menu\\Programs" }, { "Startup", "AppData\\Roaming\\Microsoft\\Windows\\Start Menu\\Programs\\Startup" }, { "Cache", "AppData\\Local\\Microsoft\\Windows\\INetCache" }, { "Fonts", NULL } };
    hkcr = key_walk(&hive[2], "SOFTWARE\\Classes", true, NULL); hkcr_user = key_walk(&hive[1], "Software\\Classes", true, NULL);
    key_walk(&hive[2], "HARDWARE", true, NULL)->vol = true; key_walk(&hive[1], "Volatile Environment", true, NULL)->vol = true;
    for (size_t i = 0; i < sizeof v / sizeof *v; i++) {
        char p[512]; snprintf(p, sizeof p, "%s%s", v[i][0][0] == '0' ? "2 SOFTWARE\\Classes\\" : "", v[i][0] + (v[i][0][0] == '0' ? 2 : 0));
        if (path_component(p, "2 SOFTWARE\\Microsoft")) {
            char x86[544];
            snprintf(x86, sizeof x86, "2 SOFTWARE\\WOW6432Node%s", p + 10);
            if (v[i][2]) reg_str(x86, v[i][1], v[i][1] && !strcmp(v[i][1], "ProgramFilesDir") ? "C:\\Program Files (x86)" : v[i][1] && !strcmp(v[i][1], "CommonFilesDir") ? "C:\\Program Files (x86)\\Common Files" : v[i][2]); else key_walk(&hive[2], x86 + 2, true, NULL);
        }
        if (v[i][2]) reg_str(p, v[i][1], v[i][2]); else key_walk(&hive[p[0] - '0'], p + 2, true, NULL);
    }
    for (size_t i = 0; i < sizeof home / sizeof *home; i++) {
        char full[256], rel[256]; snprintf(full, sizeof full, home[i][1] ? "C:\\Users\\vigil\\%s" : "C:\\Windows\\Fonts", home[i][1]); snprintf(rel, sizeof rel, home[i][1] ? "%%USERPROFILE%%\\%s" : "%%windir%%\\Fonts", home[i][1]);
        reg_str(SHF, home[i][0], full); reg_str(USF, home[i][0], rel); Val *u = val_find(key_walk(&hive[1], &USF[2], true, NULL), home[i][0]); if (u) u->type = REG_EXPAND_SZ;
    }
    static const char *const ntv[] = { NTV, "2 SOFTWARE\\WOW6432Node\\Microsoft\\Windows NT\\CurrentVersion" };
    for (int i = 0; i < 2; i++) { reg_dw(ntv[i], "CurrentMajorVersionNumber", 10); reg_dw(ntv[i], "CurrentMinorVersionNumber", 0); reg_dw(ntv[i], "UBR", WIN_UBR); reg_dw(ntv[i], "InstallDate", 1700000000); }
    for (int i = 0; i < cpu_count(); i++) { char p[80]; snprintf(p, sizeof p, "2 HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\%d", i); reg_str(p, "ProcessorNameString", VG_CPU_BRAND); reg_str(p, "VendorIdentifier", VG_CPU_VENDOR); reg_str(p, "Identifier", vg_cpu_identifier()); reg_dw(p, "~MHz", VG_CPU_MHZ); reg_dw(p, "FeatureSet", 0x3d3e3fff); }
    reg_dw(WCV "\\Policies\\System", "EnableLUA", 1); reg_dw(WCV "\\Policies\\System", "ConsentPromptBehaviorAdmin", 5); reg_dw(CCS "\\Control\\Windows", "CSDVersion", 0);
    // No Windows pagefile path exists for host ZRAM or private cache files.
    val_set(key_walk(&hive[2], "SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Memory Management", true, NULL),
            "PagingFiles", REG_MULTI_SZ, u"\0", 4);
    reg_dw(CCS "\\Control\\FileSystem", "LongPathsEnabled", 1);
    reg_dw("1 Software\\Microsoft\\GameBar", "AutoGameModeEnabled", 0); reg_dw("1 System\\GameConfigStore", "GameDVR_Enabled", 0); reg_dw("1 Software\\Microsoft\\Windows\\CurrentVersion\\GameDVR", "AppCaptureEnabled", 0); reg_dw("1 Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", "AppsUseLightTheme", 1); reg_dw("1 Control Panel\\Desktop", "LogPixels", 96);
    display_pending = key_walk(&hive[2], &DISPLAY[2], true, NULL);
    if (system_builtin("vcruntime140") && system_builtin("msvcp140") && embedded_x64("msvcp140") && system_builtin("ucrtbase")) {
        const char *vc = "2 SOFTWARE\\Microsoft\\VisualStudio\\14.0\\VC\\Runtimes\\x64";
        reg_dw(vc, "Installed", 1);
        reg_dw(vc, "Major", 14);
    }
    // Wine Mono đã đặt vào ổ C: bộ cài thấy .NET Framework như khi MSI của Wine Mono ghi
    bool path_host(const char *win, char *out, size_t cap);
    char clr[4096]; struct stat clr_st;
    if (path_host("C:\\windows\\mono\\mono-2.0", clr, sizeof clr) && !stat(clr, &clr_st)) {
        static const char *const ndp[] = { "v4\\Full", "v4\\Client", "v3.5", "v3.0", "v2.0.50727" };
        for (int w = 0; w < 2; w++) for (size_t i = 0; i < sizeof ndp / sizeof *ndp; i++) {
            char k[160]; snprintf(k, sizeof k, "2 SOFTWARE\\%sMicrosoft\\NET Framework Setup\\NDP\\%s", w ? "WOW6432Node\\" : "", ndp[i]);
            reg_dw(k, "Install", 1); reg_dw(k, "SP", i == 2 ? 1 : i == 4 ? 2 : 0);
            if (i < 2) { reg_dw(k, "Release", 533320); reg_str(k, "Version", "4.8.09032"); }
        }
    }
    if (system_builtin("d3d9")) {
        const char *dx[] = {"2 SOFTWARE\\Microsoft\\DirectX", "2 SOFTWARE\\WOW6432Node\\Microsoft\\DirectX"};
        for (int i = 0; i <= (wow_load != NULL); i++) {
            reg_str(dx[i], "Version", "4.09.00.0904");
            val_set(key_walk(&hive[2], dx[i]+2, true, NULL), "InstalledVersion", REG_BINARY, "\0\0\0\x09\0\0\0\0", 8);
        }
    }
    const char *zone = CCS "\\Control\\TimeZoneInformation";
    u32 tz[43];
    tz_info((u8 *)tz);
    char name[128];
    w2a((u16 *)(tz+1), -1, name, sizeof name);
    reg_dw(zone, "Bias", tz[0]);
    reg_dw(zone, "ActiveTimeBias", tz[0]);
    reg_dw(zone, "StandardBias", tz[21]);
    reg_dw(zone, "DaylightBias", tz[42]);
    const char *zone_key = getenv("VIGIL_TZ_KEY");
    reg_str(zone, "TimeZoneKeyName", zone_key && *zone_key && strlen(zone_key) < 128 ? zone_key : name);
    reg_str(zone, "StandardName", name);
    reg_str(zone, "DaylightName", name);
    for (size_t i = 0; i < sizeof zone_keys / sizeof *zone_keys; i++) { // .NET đọc múi giờ ở đây
        u8 z[432], tzi[44]; char at[160], off[96]; zone_fill(z, &zone_keys[i]); GuestTzi t; memcpy(&t, z, sizeof t);
        memcpy(tzi, &t.bias, 4); memcpy(tzi + 4, &t.standard_bias, 4); memcpy(tzi + 8, &t.daylight_bias, 4); memcpy(tzi + 12, &t.standard_date, 16); memcpy(tzi + 28, &t.daylight_date, 16);
        snprintf(at, sizeof at, NTV "\\Time Zones\\%s", zone_keys[i].key); i32 m = t.bias < 0 ? -t.bias : t.bias; const char *d = strstr(zone_keys[i].key, " Standard Time");
        if (m) snprintf(off, sizeof off, "(UTC%c%02d:%02d) %.*s", t.bias > 0 ? '-' : '+', m / 60, m % 60, d ? (int)(d - zone_keys[i].key) : 32, zone_keys[i].key); else snprintf(off, sizeof off, "(UTC) %.*s", d ? (int)(d - zone_keys[i].key) : 32, zone_keys[i].key);
        Key *k = key_walk(&hive[2], at + 2, true, NULL); val_set(k, "TZI", REG_BINARY, tzi, 44); char day[40]; w2a(t.daylight_name, -1, day, sizeof day);
        reg_str(at, "Display", off); reg_str(at, "Std", zone_keys[i].key); reg_str(at, "Dlt", day);
    }
    key_walk(&hive[3], ".DEFAULT\\Software", true, NULL); key_walk(&hive[5], "Software", true, NULL); key_walk(&hive[5], "System", true, NULL);
    key_walk(&hive[2], &(NTV "\\Fonts")[2], true, NULL);
}
static void reg_init(void) {
    char p[PMAX];
    for (int i = 0; i < 8; i++) hive[i].def = true;
    reg_replay = reg_default = true; reg_defaults(); reg_default = false;
    int len = snprintf(p, sizeof p, "%s/Windows/System32/config", root_dir());
    if (len < 0 || (size_t)len > sizeof p - sizeof "/vigil.reglog") {
        log_open_error = E_TOOLONG;
        reg_replay = false;
        return;
    }
    mkdirs(p);
    strcat(p, "/vigil.reglog");
    for (int turn = 0; turn < 4; turn++) {
        struct stat a, b;
        log_open_error = 0;
        if (forced("reg-ro")) { log_fd = -1; errno = EROFS; }
        else log_fd = open(p, O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK, 0600);
        if (log_fd < 0) {
            log_open_error = errno_to_win(errno);
            log_fd = open(p, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
            if (log_fd < 0) break;
        }
        if (!log_lock(F_RDLCK, 1, true)) {
            log_open_error = errno_to_win(errno);
            close(log_fd); log_fd = -1; break;
        } // còn mở thì không ai được thay tệp
        if (!stat(p, &a) && !fstat(log_fd, &b) && S_ISREG(b.st_mode) && a.st_dev == b.st_dev && a.st_ino == b.st_ino) break;
        close(log_fd); log_fd = -1;
    }
    bool complete = log_read(); reg_replay = false;
    if (log_fd >= 0 && !log_open_error && complete && log_pos) { log_compact(p); log_lock(F_RDLCK, 1, false); }
    log_begin();
    Key *k = key_walk(&hive[2], "SOFTWARE\\Microsoft\\Cryptography", true, NULL);
    if (k && !val_find(k, "MachineGuid")) { u8 g[16]; char t[40]; u16 w[40]; random_fill(g, 16); g[7] = (u8)((g[7] & 15) | 0x40); g[8] = (u8)((g[8] & 63) | 0x80); guid_text(g, t); t[37] = 0; a2w(t + 1, 36, w, 40); val_set(k, "MachineGuid", REG_SZ, w, 74); }
    log_end();
}
static void reg_enter(bool write_log) {
    static pthread_once_t once = PTHREAD_ONCE_INIT;
    pthread_once(&once, reg_init);
    LOCK(reg_mu);
    if (write_log) log_begin();
    else {
        log_error = 0;
        errno = 0;
        if (log_fd >= 0 && !log_read()) log_error = errno ? errno_to_win(errno) : E_IODEVICE;
    }
}
static void reg_lock(void) { reg_enter(false); }

// ---- báo thay đổi: RegNotifyChangeKeyValue báo một lần rồi thôi ----
typedef struct Watch { struct Watch *next; Key *k; bool tree; u32 filter; u64 event, handle; } Watch;
static Watch *watches;
static u32 reg_watch_count;
static int reg_notify_fd = -1, reg_stop_fd = -1;
static void reg_notify(Key *k, u64 closed, u32 what) { // đang giữ reg_mu
    if (!watches) return;
    for (Watch **p = &watches; *p;) {
        Watch *w = *p; Key *q = k; if (w->tree) while (q && q != w->k) q = q->up;
        if (closed ? w->handle != closed : q != w->k || !(w->filter & what)) { p = &w->next; continue; }
        reg_watch_count--;
        *p = w->next; signal_handle(w->event); handle_close(w->event); free(w);
    }
    if (!watches && reg_stop_fd >= 0) {
        uint64_t one = 1;
        while (write(reg_stop_fd, &one, sizeof one) < 0 && errno == EINTR) {}
    }
}
static void reg_changed(Key *k, u32 what) { reg_notify(k, 0, what); }
static void *watch_main(void *u) {
    extern void role_worker(void) __attribute__((weak)); if (role_worker) role_worker();
    (void)u;
    struct pollfd fds[] = { { reg_notify_fd, POLLIN, 0 }, { reg_stop_fd, POLLIN, 0 } };
    for (;;) {
        int r = poll(fds, 2, -1);
        if (r < 0 && errno == EINTR) continue;
        char buf[4096];
        uint64_t stop;
        if (r > 0 && (fds[0].revents & POLLIN)) {
            while (read(fds[0].fd, buf, sizeof buf) < 0 && errno == EINTR) {}
        }
        if (r > 0 && (fds[1].revents & POLLIN)) {
            while (read(fds[1].fd, &stop, sizeof stop) < 0 && errno == EINTR) {}
        }
        LOCK(reg_mu);
        if (watches) log_read();
        if (!watches || r < 0 || ((fds[0].revents | fds[1].revents) & (POLLERR | POLLHUP | POLLNVAL))) {
            close(reg_notify_fd); close(reg_stop_fd);
            reg_notify_fd = reg_stop_fd = -1;
            UNLOCK(reg_mu);
            return NULL;
        }
        UNLOCK(reg_mu);
    }
}
// reg_mu giữ cả lúc đăng ký và khi luồng cuối cùng trả hai fd.
static bool reg_watch_start(void) {
    if (log_fd < 0 || reg_notify_fd >= 0) return true;
    char path[64];
    snprintf(path, sizeof path, "/proc/self/fd/%d", log_fd);
    reg_notify_fd = inotify_init1(IN_CLOEXEC | IN_NONBLOCK);
    if (reg_notify_fd < 0) return false;
    if (inotify_add_watch(reg_notify_fd, path, IN_MODIFY) >= 0) {
        reg_stop_fd = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
        if (reg_stop_fd >= 0) {
            pthread_t t;
            pthread_attr_t a;
            pthread_attr_init(&a);
            pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
            pthread_attr_setstacksize(&a, 256 << 10);
            int e = role_create(&t, &a, watch_main, NULL);
            pthread_attr_destroy(&a);
            if (!e) return true;
            close(reg_stop_fd); reg_stop_fd = -1;
        }
    }
    close(reg_notify_fd); reg_notify_fd = -1;
    return false;
}

// ---- handle và các hàm Reg* ----
static Key *key_of(u64 h, Obj **hold, Key **alt) { // đang giữ reg_mu
    *hold = NULL; if (alt) *alt = NULL;
    if ((u32)h - 0x80000000u < 8 && (h >> 32 == 0 || h >> 32 == 0xffffffff)) { if ((u32)h == 0x80000000u) { if (alt) *alt = hkcr_user; return hkcr; } return &hive[h & 7]; }
    KeyObj *o = (KeyObj *)handle_get(h, OBJ_KEY);
    if (!o) return NULL;
    *hold = &o->o; if (alt) *alt = o->alt && !o->alt->dead ? o->alt : NULL;
    return o->k;
}
static void keyobj_free(Obj *o) {
    RegHint *hint = ((KeyObj *)o)->hint;
    if (hint) { free(hint); atomic_fetch_sub(&reg_hints, 1); }
    free(o);
}
static u64 keyobj_new(Key *k, Key *alt) {
    KeyObj *o = calloc(1, sizeof *o);
    if (!o) return 0;
    obj_init(&o->o, OBJ_KEY, keyobj_free); o->k = k; o->alt = alt;
    u64 h = handle_new(&o->o);
    if (!h) obj_put(&o->o);
    return h;
}
#define REG_ENTER(k, h, write_) Obj *hold; Key *alt UNUSED; reg_enter(write_); Key *k = key_of(h, &hold, &alt); u32 rc = k ? k->dead ? 1018 : log_error : E_HANDLE
#define REG_BEGIN(k, h) REG_ENTER(k, h, false)
#define REG_WRITE(k, h) REG_ENTER(k, h, true)
#define REG_END() do { u32 error_ = log_end(); UNLOCK(reg_mu); obj_put(hold); return error_ && !(rc & 0x80000000u) ? error_ : rc; } while (0)
static Key *walk2(Key *k, Key **alt, const char *p) { Key *a = k ? key_walk(k, p, false, NULL) : NULL, *b = *alt ? key_walk(*alt, p, false, NULL) : NULL; if (!a) { a = b; b = NULL; } *alt = b; return a; } // tìm ở cả hai nhánh của HKCR
// Defer Vulkan initialization until a display key is read.
static void display_defaults(Key *k) {
    if (!display_pending || k != display_pending) return;
    display_pending = NULL;
    const VigilGpuProfile *gpu = vigil_gpu_profile();
    const char *values[][2] = {
        { "DriverDesc", gpu->name }, { "ProviderName", gpu->provider },
        { "MatchingDeviceId", gpu->hardware }, { "HardwareInformation.AdapterString", gpu->name }
    };
    bool replay = reg_replay, def = reg_default;
    reg_default = reg_replay = true;
    for (unsigned i = 0; i < sizeof values / sizeof *values; ++i)
        if (!val_find(k, values[i][0])) reg_str(DISPLAY, values[i][0], values[i][1]);
    u32 small = gpu->vram > 0xfff00000u ? 0xfff00000u : (u32)gpu->vram;
    if (!val_find(k, "HardwareInformation.qwMemorySize")) val_set(k, "HardwareInformation.qwMemorySize", REG_QWORD, &gpu->vram, 8);
    if (!val_find(k, "HardwareInformation.MemorySize")) val_set(k, "HardwareInformation.MemorySize", REG_BINARY, &small, 4);
    reg_replay = replay; reg_default = def;
}
static Val *find2(Key *k, Key *alt, const char *n) { display_defaults(k); Val *v = alt ? val_find(alt, n) : NULL; return v ? v : val_find(k, n); } // nhánh của người dùng thắng

// Khung nhìn 32 bit: HKLM\SOFTWARE\X -> HKLM\SOFTWARE\WOW6432Node\X
static const char *wow_path(Key *k, const char *p, u32 sam, char *buf, size_t cap) {
    if ((sam & 0x100) || (!WOW_ON && !(sam & 0x200))) return p;
    if (!p) p = "";
    bool root = k == &hive[2] && path_component(p, "SOFTWARE");
    if (!root && (!(sam & 0x200) || k->up != &hive[2] || cmpi(k->name, "SOFTWARE"))) return p;
    const char *sub = root ? p + 8 : p;
    while (*sub == '\\') sub++;
    if (path_component(sub, "WOW6432Node") || path_component(sub, "Classes") ||
        path_component(sub, "Microsoft\\Cryptography")) return p;
    snprintf(buf, cap, "%sWOW6432Node%s%s", root ? "SOFTWARE\\" : "", *sub ? "\\" : "", sub);
    return buf;
}
// Chỉ quét phông khi cần. Không giữ reg_mu trong lúc lấy khóa GUI.
extern void gdi_font_entries(void (*)(const char *, const char *));
static void reg_font(const char *family, const char *file) {
    char name[160], win[PMAX];
    path_win(file, win, sizeof win);
    file = !cmpin(win, "C:\\Windows\\Fonts\\", 17) ? win + 17 : win;
    snprintf(name, sizeof name, "%s (TrueType)", family);
    LOCK(reg_mu);
    Key *k = key_walk(&hive[2], &(NTV "\\Fonts")[2], false, NULL);
    if (k && !val_find(k, name)) {
        reg_default = reg_replay = true;
        reg_str(NTV "\\Fonts", name, file);
        reg_default = reg_replay = false;
    }
    UNLOCK(reg_mu);
}
static void reg_fonts_init(void) {
    reg_lock();
    UNLOCK(reg_mu);
    gdi_font_entries(reg_font);
}
// Time Zones: 140 khóa, chỉ dựng khi có người hỏi tới
static void reg_zones_init(void) {
    reg_lock(); reg_default = reg_replay = true;
    const unsigned year = ft_st(now_ft()).year;
    for (size_t i = 0; i < sizeof zone_keys / sizeof *zone_keys; i++) {
        const char *key = zone_keys[i].key; char p[160], text[96], daylight[40]; GuestTzi z; struct { i32 bias, standard, daylight; St standard_date, daylight_date; } tzi;
        if (!zone_by_year(&z, key, year, false)) continue;
        tzi.bias = z.bias; tzi.standard = z.standard_bias; tzi.daylight = z.daylight_bias; tzi.standard_date = z.standard_date; tzi.daylight_date = z.daylight_date;
        const int off = -z.bias, m = abs(off); snprintf(daylight, sizeof daylight, "%s", key); char *s = strstr(daylight, "Standard"); if (s) memcpy(s, "Daylight", 8);
        if (m) snprintf(text, sizeof text, "(UTC%c%02d:%02d) %s", off < 0 ? '-' : '+', m / 60, m % 60, key); else snprintf(text, sizeof text, "(UTC) %s", key);
        for (int w = 0; w < 2; w++) {
            snprintf(p, sizeof p, "2 SOFTWARE\\%sMicrosoft\\Windows NT\\CurrentVersion\\Time Zones\\%s", w ? "WOW6432Node\\" : "", key);
            reg_str(p, "Display", text); reg_str(p, "Std", key); reg_str(p, "Dlt", daylight);
            val_set(key_walk(&hive[2], p + 2, true, NULL), "TZI", REG_BINARY, &tzi, sizeof tzi);
        }
    }
    reg_default = reg_replay = false; UNLOCK(reg_mu);
}
static void reg_fonts(const char *path) {
    static pthread_once_t zones = PTHREAD_ONCE_INIT; if (path && strcasestr(path, "Time Zones")) pthread_once(&zones, reg_zones_init);
    static pthread_once_t once = PTHREAD_ONCE_INIT;
    const char *base = path ? strrchr(path, '\\') : NULL;
    if (path && !cmpi(base ? base + 1 : path, "Fonts")) pthread_once(&once, reg_fonts_init);
}
static u32 reg_open(u64 h, const char *path, bool make, bool vol, u32 sam, u64 *out, u32 *disp) {
    reg_fonts(path);
    bool made = false; char wow[PMAX]; REG_ENTER(k, h, make); if (!out) rc = E_PARAM;
    if ((sam & 0x300) == 0x300) rc = E_PARAM;
    if (!rc) {
        if ((sam & 0x100) && k->up && k->up->up == &hive[2] &&
            !cmpi(k->up->name, "SOFTWARE") && !cmpi(k->name, "WOW6432Node")) k = k->up;
        path = wow_path(k, path, sam, wow, sizeof wow);
        Key *a2 = alt, *t = walk2(k, &a2, path);
        if (!t && make && !vol) { // khóa thường không sống được dưới khóa chỉ tồn tại tới lúc tắt máy
            Key *q = k; const char *s = path; while (s && *s) { while (*s == '\\') s++; size_t n = strcspn(s, "\\"); Key *next = n ? key_child(q, s, n) : NULL; if (!next) break; q = next; s += n; }
            if (q->vol && q != &hive[2]) rc = 1021;
        }
        if (k == &hive[2] && path && (path_component(path, "SAM\\SAM") || path_component(path, "SECURITY"))) rc = E_ACCESS;
        if (rc) t = NULL; else if (!t && make) { t = key_walk(k, path, true, &made); if (t && made && vol && !t->vol && log_put(1, t, NULL, 1, NULL, 0)) t->vol = true; }
        if (rc) {} else if (log_error) rc = log_error; else if (!t) rc = E_NOFILE; else { *out = keyobj_new(t, a2); if (!*out) rc = E_MEMORY; else if (disp) *disp = made ? 1 : 2; }
    }
    if (rc && out) *out = 0;
    REG_END();
}
AW(RegOpenKeyEx) {
    STR(p, 1);
    u64 h = arg(c, 0), *out = P(u64, 4);
    u32 sam = U32(3), root = (u32)h - 0x80000000u;
    // RegOpenKeyEx returns the predefined alias for an empty subkey. A
    // specific WOW64 view or an ordinary key still owns a fresh handle.
    if (out && (!p || !*p) && !(sam & 0x300) && (root < 4 || root == 5) &&
        (h >> 32 == 0 || h >> 32 == 0xffffffff)) {
        *out = h;
        return 0;
    }
    return reg_open(h, p, false, false, sam, out, NULL);
}
AW(RegOpenKey) { STR(p, 1); return reg_open(arg(c, 0), p, false, false, 0, P(u64, 2), NULL); }
AW(RegCreateKeyEx) { STR(p, 1); return p ? reg_open(arg(c, 0), p, true, U32(4) & 1, U32(5), P(u64, 7), P(u32, 8)) : E_PARAM; }
AW(RegCreateKey) { STR(p, 1); return reg_open(arg(c, 0), p, true, false, 0, P(u64, 2), NULL); }
AW(RegOpenKeyTransacted) { STR(p, 1); return reg_open(arg(c, 0), p, false, false, U32(3), P(u64, 4), NULL); }
AW(RegCreateKeyTransacted) { STR(p, 1); return p ? reg_open(arg(c, 0), p, true, U32(4) & 1, U32(5), P(u64, 7), P(u32, 8)) : E_PARAM; }
F(RegOpenCurrentUser) { return reg_open(0x80000001u, "", false, false, 0, P(u64, 1), NULL); }
F(RegOpenUserClassesRoot) { return reg_open(0x80000000u, "", false, false, 0, P(u64, 3), NULL); }
F(RegCloseKey) {
    u64 h = arg(c, 0);
    if ((u32)h - 0x80000000u < 8) return 0;
    Obj *o = handle_get(h, OBJ_KEY);
    if (!o) return E_HANDLE;
    LOCK(reg_mu);
    if (handle_close(h)) reg_notify(NULL, h, 0);
    UNLOCK(reg_mu);
    obj_put(o);
    return 0;
}
F(RegFlushKey) {
    REG_BEGIN(k, arg(c, 0));
    if (!rc && log_open_error) rc = log_open_error;
    if (!rc && log_fd < 0) rc = E_IODEVICE;
    if (!rc && forced("reg-unplug")) rc = errno_to_win(ENODEV);
    if (!rc && fdatasync(log_fd)) rc = errno_to_win(errno);
    REG_END();
}
F(RegNotifyChangeKeyValue) { // (khóa, cả cây, lọc, event, không chờ)
    u64 ev = arg(c, 3), dup = 0; Obj *own = NULL; bool async = U32(4);
    extern Obj *event_new(bool manual, bool set);
    if (U32(2) & ~0x1000000Fu || (async && !ev)) return E_PARAM;
    if (async) { Obj *o = handle_get(ev, OBJ_ANY); if (!o) return E_HANDLE; if (!(dup = handle_new(o))) { obj_put(o); return E_MEMORY; } }
    else {
        own = event_new(true, false);
        if (!own) return E_MEMORY;
        dup = handle_new(obj_ref(own));
        if (!dup) { obj_put(own); obj_put(own); return E_MEMORY; }
    }
    REG_BEGIN(k, arg(c, 0));
    if (!rc) {
        Watch *w = reg_watch_count < 65536 ? malloc(sizeof *w) : NULL;
        if (!w || !reg_watch_start()) { free(w); rc = E_MEMORY; }
        else {
            u32 mode = (U32(2) & 15) | (U32(1) ? 0x100 : 0) | 0x200; // gọi lại trên cùng handle: Windows giữ nguyên bộ lọc của lần đầu
            if (hold) { KeyObj *o = (KeyObj *)hold; if (o->watch) mode = o->watch; else o->watch = mode; }
            *w = (Watch){ watches, k, mode & 0x100, mode & 15, dup, arg(c, 0) }; watches = w;
            reg_watch_count++;
            log_read(); // không bỏ sót thay đổi giữa lần đọc đầu và lúc gắn inotify
        }
    }
    if (rc) handle_close(dup);
    UNLOCK(reg_mu); obj_put(hold);
    if (own) { if (!rc) wait_objs(1, &own, false, -1, false); obj_put(own); }
    return rc;
}
F(RegDisablePredefinedCache) { return 0; }
F(RegDisablePredefinedCacheEx) { return 0; }
F(RegOverridePredefKey) { return arg(c, 1) ? E_NOTIMPL : 0; }

static bool is_text(u32 t) { return t == REG_SZ || t == REG_EXPAND_SZ || t == REG_MULTI_SZ; }
static u32 val_out(const Val *v, u32 *type, void *out, u32 *cb, bool w) {
    u32 need = is_text(v->type) && !w ? (u32)enc8((u16 *)v->data, v->size / 2, NULL, 0, NULL, NULL) : v->size, cap = cb ? *cb : 0;
    if (type) *type = v->type;
    if (cb) *cb = need;
    if (!out) return 0;
    if (!cb) return E_PARAM;
    if (cap < need) return E_MOREDATA;
    if (is_text(v->type) && !w) enc8((u16 *)v->data, v->size / 2, out, cap, NULL, NULL); else memcpy(out, v->data, need);
    return 0;
}
static Val *reg_query(Obj *hold, Key *k, Key *alt, const char *name) {
    display_defaults(k);
    if (!hold || alt || !opt_on(OPT_NT_REG)) return find2(k, alt, name);
    KeyObj *o = (KeyObj *)hold;
    RegHint *hint = o->hint;
    if (hint && hint->epoch == reg_epoch && !strcmp(hint->last->name, name ? name : "")) {
        if (cs_samples) opt_count(OPT_NT_REG, 0);
        return hint->last;
    }
    Val *v = val_find(k, name);
    if (!v) return NULL;
    // Chỉ reg_mu cấp thêm, luồng đóng handle chỉ giảm số đang dùng.
    if (!hint && atomic_load(&reg_hints) < 4096) {
        o->hint = hint = malloc(sizeof *hint);
        if (hint) atomic_fetch_add(&reg_hints, 1);
    }
    if (hint) *hint = (RegHint){ v, reg_epoch };
    return v;
}
AW(RegQueryValueEx) {
    u32 *type = P(u32, 3), *cb = P(u32, 5);
    u8 *out = P(u8, 4);
    if (arg(c, 2) || (out && !cb)) return E_PARAM;
    STR(n, 1); REG_BEGIN(k, arg(c, 0));
    if (!rc) {
        Val *v = reg_query(hold, k, alt, n);
        if (!v) {
            if (type) *type = 0;
            rc = E_NOFILE;
        } else {
            u32 cap = out ? *cb : 0, unit = w ? 2 : 1;
            rc = val_out(v, type, out, cb, w);
            // Spare space allows a NUL but the byte count remains the stored length.
            if (!rc && out && is_text(v->type) && cap - *cb >= unit && v->size >= 2 &&
                !(v->size & 1) && ((u16 *)v->data)[v->size / 2 - 1])
                memset(out + *cb, 0, unit);
        }
    }
    REG_END();
}
AW(RegQueryValue) { STR(p, 1); REG_BEGIN(k, arg(c, 0)); char wow[PMAX]; if (!rc) { Key *t = walk2(k, &alt, wow_path(k, p, 0, wow, sizeof wow)); Val *v = t ? find2(t, alt, NULL) : NULL; static u8 none[2]; const Val empty = { .type = REG_SZ, .size = 2, .data = none }; rc = t ? val_out(v ? v : &empty, NULL, P(void, 2), P(u32, 3), w) : E_NOFILE; } REG_END(); } // khóa có mà chưa đặt giá trị mặc định: chuỗi rỗng
// RegGetValue reports an upper bound on a sizing call for raw strings. Once
// the data fits, count only the terminator actually missing in the value.
static u32 reg_get_out(const Val *v, u32 flags, u32 *type, u8 *out, u32 *cb, bool w) {
    u32 cap = out ? *cb : 0, unit = w ? 2 : 1;
    bool expand = v->type == REG_EXPAND_SZ && !(flags & 0x10000000);
    Val tmp = *v;
    if (expand) {
        char *a = w2a_dup((u16 *)v->data, (i64)wnlen((u16 *)v->data, v->size / 2));
        char *e = a ? env_expand(a) : NULL;
        free(a);
        if (!e) return E_MEMORY;
        tmp.data = (u8 *)a2w_dup(e);
        free(e);
        if (!tmp.data) return E_MEMORY;
        tmp.size = (u32)(wlen((u16 *)tmp.data) + 1) * 2;
        tmp.type = REG_SZ;
    } else if (is_text(tmp.type)) tmp.size &= ~1u;
    u32 rc = val_out(&tmp, type, out, cb, w);
    if (expand) free(tmp.data);
    else if (is_text(tmp.type) && cb) {
        bool multi = tmp.type == REG_MULTI_SZ;
        if (!out || rc == E_MOREDATA) *cb += unit * (multi ? 2 : 1);
        else if (!rc) {
            const u16 *s = (const u16 *)tmp.data;
            u32 count = tmp.size / 2;
            if (!count || s[count-1] || (multi && (count < 2 || s[count-2]))) {
                if (cap - *cb < unit) rc = E_MOREDATA;
                else memset(out + *cb, 0, unit);
                *cb += unit;
            }
        }
    }
    u32 bit = tmp.type == 0 ? 1 : tmp.type == REG_SZ ? 2 : tmp.type == REG_EXPAND_SZ ? 4 :
              tmp.type == REG_BINARY ? 8 : tmp.type == REG_DWORD ? 0x10 : tmp.type == REG_MULTI_SZ ? 0x20 :
              tmp.type == REG_QWORD ? 0x40 : 0;
    u32 mask = flags & 0xffff;
    if (mask != 0xffff && !(mask & bit)) return 1630; // ERROR_UNSUPPORTED_TYPE
    // RRF_RT_DWORD / QWORD accept short binary values. Check the stored
    // length even on size probes and before returning ERROR_MORE_DATA.
    if (tmp.type == REG_BINARY && ((mask == 0x18 && tmp.size > 4) ||
                                   (mask == 0x48 && tmp.size > 8))) return 1629; // ERROR_DATATYPE_MISMATCH
    return rc;
}
AW(RegGetValue) {
    u32 flags = U32(3), *type = P(u32, 4), *cb = P(u32, 6);
    u8 *out = P(u8, 5);
    if (out && !cb) return E_PARAM;
    u32 cap = out ? *cb : 0;
    if (!(flags & 0xffff) || (flags & 0x30000) == 0x30000) {
        if ((flags & 0x20000000) && cap) memset(out, 0, cap);
        return E_PARAM;
    }
    STR(p, 1); STR(n, 2); char wow[PMAX]; reg_fonts(p); REG_BEGIN(k, arg(c, 0));
    if (!rc) {
        Key *t = walk2(k, &alt, wow_path(k, p, (flags >> 8) & 0x300, wow, sizeof wow));
        Val *v = t ? find2(t, alt, n) : NULL;
        if (!v) {
            if (t && type) *type = 0;
            rc = E_NOFILE;
        } else rc = reg_get_out(v, flags, type, out, cb, w);
    }
    // RRF_ZEROONFAILURE always uses the original capacity, never the larger required size.
    if (rc && (flags & 0x20000000) && cap) memset(out, 0, cap);
    REG_END();
}
static u32 reg_store(Key *k, const char *name, u32 type, const void *data, u32 size, bool w) {
    if (!data && size) return E_NOACCESS;
    size_t len = name ? strlen(name) : 0;
    if (len > UINT32_MAX || !vsvc_reg_size(PMAX, (u32)len, size)) return E_MEMORY;
    if (!is_text(type) || w) return val_set(k, name, type, data, size) ? 0 : E_MEMORY;
    const bool open = size && ((const char *)data)[size - 1]; // bản A tự thêm số 0 mà chương trình quên
    size_t n = dec8(data, size, NULL, 0, NULL, NULL);
    if (n + 1 > UINT32_MAX / 2 || !vsvc_reg_size(PMAX, (u32)len, (u32)n * 2)) return E_MEMORY;
    u16 *t = malloc(n * 2 + 2);
    if (!t) return E_MEMORY;
    dec8(data, size, t, n, NULL, NULL);
    if (open) t[n++] = 0;
    bool ok = val_set(k, name, type, t, (u32)n * 2);
    free(t);
    return ok ? 0 : E_MEMORY;
}
AW(RegSetValueEx) { STR(n, 1); REG_WRITE(k, arg(c, 0)); if (!rc) rc = reg_store(k, n, U32(3), P(void, 4), U32(5), w); REG_END(); }
AW(RegSetKeyValue) { STR(p, 1); STR(n, 2); REG_WRITE(k, arg(c, 0)); char wow[PMAX]; if (!rc) rc = reg_store(key_walk(k, wow_path(k, p, 0, wow, sizeof wow), true, NULL), n, U32(3), P(void, 4), U32(5), w); REG_END(); }
AW(RegSetValue) { STR(p, 1); REG_WRITE(k, arg(c, 0)); char wow[PMAX]; if (!rc) rc = reg_store(key_walk(k, wow_path(k, p, 0, wow, sizeof wow), true, NULL), NULL, REG_SZ, P(void, 3), P(void, 3) ? w ? (u32)(wlen(P(u16, 3)) + 1) * 2 : (u32)strlen(P(char, 3)) + 1 : 0, w); REG_END(); }
AW(RegDeleteValue) { STR(n, 1); REG_WRITE(k, arg(c, 0)); if (!rc) { rc = val_del(k, n); if (rc == E_NOFILE && alt) rc = val_del(alt, n); } REG_END(); }
AW(RegDeleteKeyValue) { STR(p, 1); STR(n, 2); REG_WRITE(k, arg(c, 0)); char wow[PMAX]; if (!rc) { Key *t = key_walk(k, wow_path(k, p, 0, wow, sizeof wow), false, NULL); rc = t ? val_del(t, n) : E_NOFILE; } REG_END(); }
static u64 reg_delete(Cpu *c, bool w, bool tree, u32 sam) {
    STR(p, 1); char wow[PMAX]; REG_WRITE(k, arg(c, 0));
    if ((sam & 0x300) == 0x300) rc = E_PARAM;
    if (!rc) {
        Key *t = walk2(k, &alt, wow_path(k, p, sam, wow, sizeof wow)); bool self_ = !p || !*p;
        if (!t) rc = E_NOFILE;
        else if (tree && self_) { while (!log_error && t->child) key_kill(t->child); while (!log_error && t->vals) val_del(t, t->vals->name); }
        else if (!t->up || (!tree && (t->child || self_))) rc = E_ACCESS;
        else key_kill(t);
    }
    REG_END();
}
AW(RegDeleteKey) { return reg_delete(c, w, false, 0); }
AW(RegDeleteKeyEx) { return reg_delete(c, w, false, U32(2)); }
AW(RegDeleteKeyTransacted) { return reg_delete(c, w, false, U32(2)); }
AW(RegDeleteTree) { return reg_delete(c, w, true, 0); }
static u32 name_put(void *o, u32 *cch, const char *s, bool w) { u32 n = (u32)(w ? a2w(s, -1, NULL, 0) : strlen(s)); if (*cch <= n) return E_MOREDATA; str_out(o, *cch, s, w); *cch = n; return 0; }
static Key *nth_key(Key *k, Key *alt, u32 i) { Key *t = k->child; for (; t && i; t = t->next) i--; if (t || !alt) return t; for (t = alt->child; t; t = t->next) if (!key_child(k, t->name, strlen(t->name)) && !i--) return t; return NULL; }
static Val *nth_val(Key *k, Key *alt, u32 i) { display_defaults(k); Val *v = k->vals; for (; v && i; v = v->next) i--; if (v || !alt) return v; for (v = alt->vals; v; v = v->next) if (!val_find(k, v->name) && !i--) return v; return NULL; }
AW(RegEnumKeyEx) {
    REG_BEGIN(k, arg(c, 0));
    if (!rc) { Key *t = nth_key(k, alt, U32(1)); rc = t ? name_put(P(void, 2), P(u32, 3), t->name, w) : E_NOMOREITEMS; if (!rc) { ft_put(P(FT, 7), t->time); if (P(void, 5) && P(u32, 6) && *P(u32, 6)) { if (w) *P(u16, 5) = 0; else *P(char, 5) = 0; } if (P(u32, 6)) *P(u32, 6) = 0; } }
    REG_END();
}
AW(RegEnumKey) { REG_BEGIN(k, arg(c, 0)); u32 n = U32(3); if (!rc) { Key *t = nth_key(k, alt, U32(1)); rc = t ? name_put(P(void, 2), &n, t->name, w) : E_NOMOREITEMS; } REG_END(); }
AW(RegEnumValue) {
    void *name = P(void, 2), *data = P(void, 6);
    u32 *cch = P(u32, 3), *type = P(u32, 5), *cb = P(u32, 7);
    if (arg(c, 4) || !cch || (data && !cb)) return E_PARAM;
    REG_BEGIN(k, arg(c, 0));
    if (!rc) {
        Val *v = nth_val(k, alt, U32(1));
        if (!v) {
            if (w && type) *type = 0;
            rc = E_NOMOREITEMS;
        }
        else if (w) {
            // W can return the complete name even if the data buffer is short.
            rc = name_put(name, cch, v->name, true);
            u32 status = val_out(v, type, rc ? NULL : data, cb, true);
            if (!rc) rc = status;
        } else {
            // A reports the converted size on either overflow. An exact name
            // fit without room for NUL returns data and a terminated prefix.
            size_t len = strlen(v->name);
            rc = val_out(v, type, *cch < len ? NULL : data, cb, false);
            if (!rc && *cch <= len) {
                if (name && len && *cch == len) {
                    memcpy(name, v->name, len - 1);
                    ((char *)name)[len - 1] = 0;
                }
                rc = E_MOREDATA;
            } else if (!rc) rc = name_put(name, cch, v->name, false);
        }
    }
    REG_END();
}
typedef struct { u32 keys, key_len, vals, val_len, data_len; } KeyInfo;
static KeyInfo key_info(Key *k, Key *alt) {
    KeyInfo o = { 0 }; u32 n; Key *t; Val *v;
    o.data_len = alt && alt->max_data > k->max_data ? alt->max_data : k->max_data;
    for (; (t = nth_key(k, alt, o.keys)); o.keys++) if ((n = (u32)a2w(t->name, -1, NULL, 0)) > o.key_len) o.key_len = n;
    for (; (v = nth_val(k, alt, o.vals)); o.vals++) { if ((n = (u32)a2w(v->name, -1, NULL, 0)) > o.val_len) o.val_len = n; if (v->size > o.data_len) o.data_len = v->size; }
    return o;
}
AW(RegQueryInfoKey) {
    REG_BEGIN(k, arg(c, 0));
    if (!rc) {
        KeyInfo i = key_info(k, alt);
        if (P(void, 1) && P(u32, 2) && *P(u32, 2)) { if (w) *P(u16, 1) = 0; else *P(char, 1) = 0; *P(u32, 2) = 0; }
        // Both A and W report the maximum stored byte count, including UTF-16 strings.
        const u32 out[] = { i.keys, i.key_len, 0, i.vals, i.val_len, i.data_len, 0 };
        for (int n = 0; n < 7; n++) if (P(u32, 4 + n)) *P(u32, 4 + n) = out[n];
        ft_put(P(FT, 11), k->time);
    }
    REG_END();
}
typedef struct { u64 name; u32 len, pad; u64 ptr; u32 type, pad2; } ValEnt;
AW(RegQueryMultipleValues) {
    ValEnt *v = P(ValEnt, 1); u32 n = U32(2), need = 0, *cb = P(u32, 4); char name[1024]; REG_BEGIN(k, arg(c, 0));
    for (u32 i = 0; !rc && i < n; i++) {
        const char *s = (const char *)v[i].name; if (w && s) { w2a((const u16 *)s, -1, name, sizeof name); s = name; }
        Val *q = find2(k, alt, s); u32 room;
        if (!q) { rc = 1406; break; }
        val_out(q, &v[i].type, NULL, &v[i].len, w); need = (need + 7) & ~7u; room = *cb > need ? *cb - need : 0; v[i].ptr = arg(c, 3) + need;
        if (P(void, 3) && room >= v[i].len) val_out(q, NULL, P(u8, 3) + need, &room, w);
        need += v[i].len;
    }
    if (!rc) { if (*cb < need || !P(void, 3)) rc = E_MOREDATA; *cb = need; }
    REG_END();
}
static void tree_copy(Key *from, Key *to) {
    if (!to || log_error || from == to) return;
    for (Val *v = from->vals; v; v = v->next)
        if (!val_set(to, v->name, v->type, v->data, v->size)) {
            if (!log_error) log_error = E_MEMORY;
            return;
        }
    for (Key *k = from->child; k && !log_error; k = k->next)
        if (k != to) tree_copy(k, key_walk(to, k->name, true, NULL));
}
static u64 copy_tree(Cpu *c, bool w) { STR(p, 1); REG_WRITE(k, arg(c, 0)); char wow[PMAX]; Obj *h2 = NULL; Key *to = key_of(arg(c, 2), &h2, NULL), *from = rc ? NULL : walk2(k, &alt, wow_path(k, p, 0, wow, sizeof wow)); if (!rc) rc = !to ? E_HANDLE : !from ? E_NOFILE : 0; if (!rc) tree_copy(from, to); obj_put(h2); REG_END(); }
AW(RegCopyTree) { return copy_tree(c, w); }
F(RegRenameKey) { bool w = true; STR(p, 1); STR(n, 2); REG_WRITE(k, arg(c, 0)); char wow[PMAX]; if (!rc) { Key *t = key_walk(k, wow_path(k, p, 0, wow, sizeof wow), false, NULL); if (!t) rc = E_NOFILE; else if (!t->up || !n || strchr(n, '\\')) rc = E_PARAM; else if (key_child(t->up, n, strlen(n))) rc = E_ACCESS; else { tree_copy(t, key_walk(t->up, n, true, NULL)); if (!log_error) key_kill(t); } } REG_END(); }
AW(RegLoadKey) { return E_NOPRIV; }
AW(RegUnLoadKey) { return E_NOPRIV; }
AW(RegSaveKey) { return E_NOPRIV; }
AW(RegSaveKeyEx) { return E_NOPRIV; }
AW(RegRestoreKey) { return E_NOPRIV; }
AW(RegReplaceKey) { return E_NOPRIV; }
AW(RegLoadAppKey) { return E_NOPRIV; }
AW(RegConnectRegistry) { if (arg(c, 0)) return 53; *P(u64, 2) = arg(c, 1); return 0; }
F(RegGetKeySecurity) { u32 *n = P(u32, 3), have = *n; *n = 20; if (have < 20) return E_SMALLBUF; memset(P(void, 2), 0, 20); P(u8, 2)[0] = 1; P(u8, 2)[3] = 0x80; return 0; }
F(RegSetKeySecurity) { return 0; }
F(RegQueryReflectionKey) { *P(u32, 1) = 1; return 0; }
F(RegDisableReflectionKey) { return 0; }
F(RegEnableReflectionKey) { return 0; }
static u32 val_expand(const Val *v, u32 *type, void *out, u32 *cb, bool w) { // REG_EXPAND_SZ: shlwapi thay biến môi trường rồi trả về như REG_SZ
    if (v->type != 2 || (!out && !cb)) { u32 rc = val_out(v, type, out, cb, w); if (type && *type == 2) *type = 1; return rc; }
    u32 n = v->size / 2; u16 *s = calloc(n + 1, 2); if (!s) return 8;
    memcpy(s, v->data, n * 2);
    u32 k = env_expand_w(s, NULL, 0); u16 *t = calloc(k + 1, 2); if (!t) { free(s); return 8; }
    env_expand_w(s, t, k); free(s);
    Val e = *v; e.type = 1; e.data = (void *)t; e.size = k * 2;
    u32 rc = val_out(&e, type, out, cb, w); free(t); return rc;
}
AW(SHGetValue) { STR(p, 1); STR(n, 2); REG_BEGIN(k, arg(c, 0)); char wow[PMAX]; if (!rc) { Key *t = walk2(k, &alt, wow_path(k, p, 0, wow, sizeof wow)); Val *v = t ? find2(t, alt, n) : NULL; rc = v ? val_expand(v, P(u32, 3), P(void, 4), P(u32, 5), w) : E_NOFILE; } REG_END(); }
AW(SHQueryValueEx) { STR(n, 1); REG_BEGIN(k, arg(c, 0)); if (!rc) { Val *v = find2(k, alt, n); rc = v ? val_expand(v, P(u32, 3), P(void, 4), P(u32, 5), w) : E_NOFILE; } REG_END(); }
AW(SHSetValue) { STR(p, 1); STR(n, 2); REG_WRITE(k, arg(c, 0)); char wow[PMAX]; if (!rc) rc = reg_store(key_walk(k, wow_path(k, p, 0, wow, sizeof wow), true, NULL), n, U32(3), P(void, 4), U32(5), w); REG_END(); }
AW(SHDeleteValue) { STR(p, 1); STR(n, 2); REG_WRITE(k, arg(c, 0)); char wow[PMAX]; if (!rc) { Key *t = key_walk(k, wow_path(k, p, 0, wow, sizeof wow), false, NULL); rc = t ? val_del(t, n) : E_NOFILE; } REG_END(); }
AW(SHDeleteKey) { return reg_delete(c, w, true, 0); }
AW(SHDeleteEmptyKey) { return reg_delete(c, w, false, 0); }

// Cho phần khác của engine: path là "2 SOFTWARE\\..." (số là hive), trả chữ UTF-8, người gọi free. NULL nếu không có
char *reg_text_view(const char *path, const char *name, u32 sam) {
    char wow[PMAX];
    char *r = NULL; reg_lock(); Key *k = path[0] == '0' ? NULL : &hive[path[0] - '0'], *alt = NULL;
    if (!k) { k = hkcr; alt = hkcr_user; }
    if ((k = walk2(k, &alt, wow_path(k, path + 2, sam, wow, sizeof wow)))) { Val *v = find2(k, alt, name); if (v && is_text(v->type)) { char *t = w2a_dup((u16 *)v->data, (i64)wnlen((u16 *)v->data, v->size / 2)); r = v->type == REG_EXPAND_SZ ? env_expand(t) : strdup(t); free(t); } }
    UNLOCK(reg_mu); return r;
}
char *reg_text(const char *path, const char *name) {
    return reg_text_view(path, name, 0x100);
}

// ---- ntdll ----
static u32 nt_key_open(u32 sam, u64 oa, bool make, bool vol, u64 *out, u32 *disp) { // \Registry\Machine\..., \Registry\User\<SID>\..., hoặc tương đối theo handle
    const u8 *a = (const u8 *)oa; u64 root = *(const u64 *)(a + 8); const u8 *us = *(const u8 *const *)(a + 16); char p[PMAX] = ""; const char *s = p;
    if (us) w2a(*(const u16 *const *)(us + 8), *(const u16 *)us / 2, p, sizeof p);
    if (!root) {
        if (!cmpin(p, "\\Registry\\Machine", 17) && (!p[17] || p[17] == '\\')) { root = 0x80000002u; s = p + 17; } else if (!cmpin(p, "\\Registry\\User", 14) && (!p[14] || p[14] == '\\')) { root = 0x80000003u; s = p + 14; } else return 0xC0000034;
        if (*s) s++;
    }
    u32 e = reg_open(root, s, make, vol, sam, out, disp);
    return e ? to_status(e) : 0;
}
F(NtOpenKey) { return nt_key_open(U32(1), arg(c, 2), false, false, P(u64, 0), NULL); }
F(NtOpenKeyEx) { return nt_key_open(U32(1), arg(c, 2), false, false, P(u64, 0), NULL); }
F(NtCreateKey) { return nt_key_open(U32(1), arg(c, 2), true, U32(5) & 1, P(u64, 0), P(u32, 6)); }
static char *us_dup(const u8 *s) { return s ? w2a_dup(*(const u16 *const *)(s + 8), *(const u16 *)s / 2) : strdup(""); }
static u32 val_info(const Val *v, u32 cls, u8 *o, u32 cap, u32 *need) { // KEY_VALUE_BASIC, FULL, PARTIAL_INFORMATION
    u16 *n = a2w_dup(v->name); u32 nb = (u32)wlen(n) * 2, head = cls == 0 ? 12 : cls == 1 ? 20 : 12, at = cls == 1 ? (head + nb + 7) & ~7u : head, total = cls == 0 ? head + nb : at + v->size, st = 0;
    if (cls > 2) { free(n); return 0xC000000D; }
    if (need) *need = total;
    if (cap < head) st = 0xC0000023;
    else {
        ((u32 *)o)[0] = 0; ((u32 *)o)[1] = v->type; if (cls == 0) ((u32 *)o)[2] = nb; else if (cls == 1) { ((u32 *)o)[2] = at; ((u32 *)o)[3] = v->size; ((u32 *)o)[4] = nb; } else ((u32 *)o)[2] = v->size;
        if (cap < total) st = 0x80000005; else { if (cls < 2) memcpy(o + head, n, nb); if (cls) memcpy(o + at, v->data, v->size); }
    }
    free(n); return st;
}
F(NtQueryValueKey) { char *n = us_dup(P(u8, 1)); REG_BEGIN(k, arg(c, 0)); if (rc) rc = to_status(rc); else { Val *v = find2(k, alt, n); rc = v ? val_info(v, U32(2), P(u8, 3), U32(4), P(u32, 5)) : 0xC0000034; } free(n); REG_END(); }
F(NtEnumerateValueKey) { REG_BEGIN(k, arg(c, 0)); if (rc) rc = to_status(rc); else { Val *v = nth_val(k, alt, U32(1)); rc = v ? val_info(v, U32(2), P(u8, 3), U32(4), P(u32, 5)) : 0x8000001A; } REG_END(); }
static u32 key_nt_info(Key *k, Key *alt, u32 cls, u8 *o, u32 cap, u32 *need) { // KEY_BASIC, NODE, FULL, NAME, CACHED
    char path[PMAX]; u16 *n; u32 nb, head, st = 0; KeyInfo i = key_info(k, alt); u8 b[64] = { 0 };
    if (cls == 3) { char t[PMAX]; key_path(k, t, sizeof t); snprintf(path, sizeof path, "\\REGISTRY\\%s%s", !strncmp(t, "HKLM", 4) ? "MACHINE" : !strncmp(t, "HKU", 3) ? "USER" : "USER\\" USER_SID, strchr(t, '\\') ? strchr(t, '\\') : ""); } else snprintf(path, sizeof path, "%s", k->name);
    n = a2w_dup(path); nb = (u32)wlen(n) * 2; *(u64 *)b = k->time;
    if (cls == 0) { head = 16; ((u32 *)b)[3] = nb; } else if (cls == 1) { head = 24; ((u32 *)b)[3] = ~0u; ((u32 *)b)[5] = nb; } else if (cls == 3) { head = 4; *(u32 *)b = nb; }
    else if (cls == 2) { head = 44; u32 *q = (u32 *)b; q[3] = ~0u; q[5] = i.keys; q[6] = i.key_len * 2; q[8] = i.vals; q[9] = i.val_len * 2; q[10] = i.data_len; nb = 0; }
    else if (cls == 4) { head = 36; u32 *q = (u32 *)b; q[3] = i.keys; q[4] = i.key_len * 2; q[5] = i.vals; q[6] = i.val_len * 2; q[7] = i.data_len; q[8] = nb; nb = 0; }
    else { free(n); return 0xC000000D; }
    if (need) *need = head + nb;
    if (cap < head) st = 0xC0000023; else { memcpy(o, b, head); if (cap < head + nb) st = 0x80000005; else memcpy(o + head, n, nb); }
    free(n); return st;
}
F(NtQueryKey) { REG_BEGIN(k, arg(c, 0)); rc = rc ? to_status(rc) : key_nt_info(k, alt, U32(1), P(u8, 2), U32(3), P(u32, 4)); REG_END(); }
F(NtEnumerateKey) { REG_BEGIN(k, arg(c, 0)); if (rc) rc = to_status(rc); else { Key *t = nth_key(k, alt, U32(1)); rc = t ? key_nt_info(t, NULL, U32(2), P(u8, 3), U32(4), P(u32, 5)) : 0x8000001A; } REG_END(); }
#define REG_NT_END() do { u32 error_ = log_end(); UNLOCK(reg_mu); obj_put(hold); return to_status(error_ ? error_ : rc); } while (0)
F(NtSetValueKey) { char *n = us_dup(P(u8, 1)); REG_WRITE(k, arg(c, 0)); if (!rc) rc = reg_store(k, n, U32(3), P(void, 4), U32(5), true); free(n); REG_NT_END(); }
F(NtDeleteValueKey) { char *n = us_dup(P(u8, 1)); REG_WRITE(k, arg(c, 0)); if (!rc) rc = val_del(k, n); free(n); REG_NT_END(); }
F(NtDeleteKey) { REG_WRITE(k, arg(c, 0)); if (!rc && (!k->up || k->child)) { rc = 0xC0000121; REG_END(); } if (!rc) key_kill(k); REG_NT_END(); }
F(NtFlushKey) { return to_status((u32)f_RegFlushKey(c)); }
F(RtlFormatCurrentUserKeyPath) { u16 *t = a2w_dup("\\Registry\\User\\" USER_SID); u32 n = (u32)wlen(t) * 2; u16 *o = heap_alloc(&proc_heap, n + 2, false); memcpy(o, t, n + 2); free(t); *P(u16, 0) = (u16)n; P(u16, 0)[1] = (u16)(n + 2); *(u64 *)(P(u8, 0) + 8) = (u64)o; return 0; }
F(RtlComputeCrc32) { return crc32_of(U32(0), P(void, 1), U32(2)); }

#define REG_TABLE \
    V2(RegOpenKeyEx) V2(RegOpenKey) V2(RegCreateKeyEx) V2(RegCreateKey) V2(RegOpenKeyTransacted) V2(RegCreateKeyTransacted) V(RegOpenCurrentUser) V(RegOpenUserClassesRoot) V(RegCloseKey) V(RegFlushKey) V(RegNotifyChangeKeyValue) \
    V(RegDisablePredefinedCache) V(RegDisablePredefinedCacheEx) V(RegOverridePredefKey) V2(RegQueryValueEx) V2(RegQueryValue) V2(RegGetValue) V2(RegSetValueEx) V2(RegSetKeyValue) V2(RegSetValue) V2(RegDeleteValue) \
    V2(RegDeleteKeyValue) V2(RegDeleteKey) V2(RegDeleteKeyEx) V2(RegDeleteKeyTransacted) V2(RegDeleteTree) V2(RegEnumKeyEx) V2(RegEnumKey) V2(RegEnumValue) V2(RegQueryInfoKey) V2(RegQueryMultipleValues) V2(RegCopyTree) V(RegRenameKey) \
    V2(RegLoadKey) V2(RegUnLoadKey) V2(RegSaveKey) V2(RegSaveKeyEx) V2(RegRestoreKey) V2(RegReplaceKey) V2(RegLoadAppKey) V2(RegConnectRegistry) V(RegGetKeySecurity) V(RegSetKeySecurity) V(RegQueryReflectionKey) V(RegDisableReflectionKey) V(RegEnableReflectionKey) \
    L2(SHGetValue) L2(SHQueryValueEx) L2(SHSetValue) L2(SHDeleteValue) L2(SHDeleteKey) L2(SHDeleteEmptyKey) \
    N(NtOpenKey) N(NtOpenKeyEx) N(NtCreateKey) N(NtQueryValueKey) N(NtEnumerateValueKey) N(NtQueryKey) N(NtEnumerateKey) N(NtSetValueKey) N(NtDeleteValueKey) N(NtDeleteKey) N(NtFlushKey) N(RtlFormatCurrentUserKeyPath) N(RtlComputeCrc32) \
    ZW(OpenKey) ZW(OpenKeyEx) ZW(CreateKey) ZW(QueryValueKey) ZW(EnumerateValueKey) ZW(QueryKey) ZW(EnumerateKey) ZW(SetValueKey) ZW(DeleteValueKey) ZW(DeleteKey) ZW(FlushKey)
