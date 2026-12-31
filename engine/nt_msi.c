#include "nt_msi.h"
#include "nt_thieu.h"
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <sys/file.h>
#include <stdarg.h>
#include "nt_winver.h"
#define ARP "Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\"
#define MSI_INDEX "Software\\Vigil\\Installer\\"
#define PRODUCTS MSI_INDEX "Products\\"
enum { VIEW64 = 0x100, VIEW32 = 0x200 };
extern char *reg_text_view(const char *, const char *, u32);
#define EACH(t, name) for (MTable *t = ms_table(s->db, name); t; t = NULL)
#define ROWS(t, i) for (int i = 0; i < t->rows; i++)
#define C(j) cell(t, i, j)
#define IS(name) EQ(action, name)
#define TRY(x)                                                                                                       \
    do {                                                                                                             \
        u32 err_ = (x);                                                                                              \
        if (err_)                                                                                                    \
            return err_;                                                                                             \
    } while (0)
typedef struct Property {
    struct Property *next;
    char *key, *value;
} Property;
enum {
    FILE_CHANGE,
    DIR_CREATE,
    DIR_REMOVE,
    REG_CHANGE,
    SERVICE_NEW,
    SERVICE_START,
    SERVICE_STOP,
    SERVICE_DELETE,
    OLD_PRODUCT, ROLLBACK_ACTION,
    ENV_CHANGE
};
typedef struct Undo {
    struct Undo *prev;
    MHandle *child;
    int kind;
    char *path, *name;
    MBlob old;
    u32 type, view;
    u64 root;
    bool existed, key;
} Undo;
typedef struct Job {
    struct Job *next;
    char *name,*data;
    int mode;
} Job;
typedef struct {
    Job *head,*tail,*commit,*last;
    int mode;
    bool counted,upgrading,executed;
    Cpu *cpu;
    MDatabase *db;
    Package *pkg;
    Property *props;
    Undo *undo;
    u32 handle, ui, view;
    u64 window, button, bar;
    bool remove, reboot, active, failed, cached;
    FILE *log;
} Session;
static _Atomic u32 ui_level = 5;
static pthread_mutex_t log_mutex = PTHREAD_MUTEX_INITIALIZER;
static char log_file[2048];
AW(MsiEnableLog) {
    SARG(path, 1, 2048);
    if (path && U32(0)) {
        char host[4096];
        if (!path_host(path, host, sizeof host))
            return 1622;
        FILE *f = fopen(host, (U32(2) & 1) ? "a" : "w");
        if (!f)
            return 1622;
        fclose(f);
    }
    pthread_mutex_lock(&log_mutex);
    snprintf(log_file, sizeof log_file, "%s", path && U32(0) ? path : "");
    pthread_mutex_unlock(&log_mutex);
    return 0;
}
static void message(Session *s, const char *text, int code) {
    log_api("MSI: %s (%d)", text, code);
    if (s->log) {
        fprintf(s->log, "%s (%d)\n", text, code);
        fflush(s->log);
    }
}
static char *join(Session *s, const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    int n = vsnprintf(NULL, 0, fmt, args);
    va_end(args);
    char *v = n < 0 || n > 65535 ? NULL : ms_space(s->db, n + 1);
    if (!v) {
        s->failed = true;
        return "";
    }
    va_start(args, fmt);
    vsnprintf(v, n + 1, fmt, args);
    va_end(args);
    return v;
}
static const char *prop(Session *s, const char *key) {
    for (Property *p = s->props; p; p = p->next)
        if (!strcmp(p->key, key))
            return p->value;
    return "";
}
static void set(Session *s, const char *key, const char *v) {
    if (!key || !*key)
        return;
    Property *p = s->props;
    while (p && strcmp(p->key, key))
        p = p->next;
    if (!p) {
        p = ms_space(s->db, sizeof *p);
        if (!p || !(p->key = ms_copy(s->db, key))) {
            s->failed = true;
            return;
        }
        p->next = s->props;
        s->props = p;
    }
    p->value = join(s, "%s", NZ(v));
}
static bool contains(const char *list, const char *id) {
    if (EQ(list, "ALL"))
        return true;
    while (*list) {
        size_t n = strcspn(list, ",");
        if (strlen(id) == n && !strncmp(list, id, n))
            return true;
        list += n;
        if (*list)
            list++;
    }
    return false;
}
static bool feature(Session *s, const char *id) {
    const char *state = prop(s, join(s, "&%s", id));
    if (*state)
        return atoi(state) == 3;
    if (contains(prop(s, "REMOVE"), id))
        return false;
    if (contains(prop(s, "ADDLOCAL"), id))
        return true;
    MTable *t = ms_table(s->db, "Feature");
    int i = lookup(t, id);
    const char *override = prop(s, join(s, "Level.%s", id));
    int level = atoi(*override ? override : C(5));
    return i < 0 || (level > 0 && level <= atoi(prop(s, "INSTALLLEVEL")));
}
static const char *resolve(void *ctx, const char *name);
static bool component(Session *s, const char *id) {
    if (!*id)
        return true;
    const char *state = prop(s, join(s, "$%s", id));
    if (*state)
        return atoi(state) == 3;
    MTable *comp = ms_table(s->db, "Component");
    int row = lookup(comp, id);
    if (row < 0)
        return false;
    if (!s->remove) {
        int result = ms_condition(cell(comp, row, 4), resolve, s);
        if (result == 3)
            s->failed = true;
        if (!result || result == 3)
            return false;
    } else if (atoi(cell(comp, row, 3)) & 16)
        return false;
    bool linked = false;
    EACH(t, "FeatureComponents") ROWS(t, i) if (!strcmp(C(1), id)) {
        linked = true;
        if (s->remove || feature(s, C(0)))
            return true;
    }
    return !linked;
}
static const char *resolve(void *ctx, const char *name) {
    Session *s = ctx;
    if (*name == '%') {
        char *v = env_dup(name + 1);
        char *r = join(s, "%s", NZ(v));
        free(v);
        return r;
    }
    if (*name == '!' || *name == '?')
        return *prop(s, "Installed") ? "3" : "2";
    if (*name == '&')
        return feature(s, name + 1) ? "3" : "2";
    if (*name == '$')
        return s->remove ? "2" : prop(s, name)[0] ? prop(s, name) : "3";
    return prop(s, name);
}
static const char *longname(const char *p) {
    const char *q = strchr(p, '|');
    return q ? q + 1 : p;
}
static bool leaf(const char *p) { return p && *p && !strpbrk(p, "\\/:") && strcmp(p, ".") && strcmp(p, ".."); }
static const char *dir(Session *s, const char *id, bool source, int depth) {
    if (depth > 64) {
        s->failed = true;
        return "";
    }
    if (!*id || EQ(id, "TARGETDIR"))
        return prop(s, source ? "SourceDir" : "TARGETDIR");
    if (!source && *prop(s, id)) {
        const char *v = prop(s, id);
        return v[strlen(v) - 1] == '\\' ? v : join(s, "%s\\", v);
    }
    MTable *t = ms_table(s->db, "Directory");
    int i = lookup(t, id);
    if (i < 0) {
        if (source)
            return prop(s, "SourceDir");
        s->failed = true;
        return "";
    }
    const char *parent = dir(s, C(1), source, depth + 1);
    const char *part = C(2), *sep = strchr(part, ':');
    if (sep)
        part = source ? sep + 1 : join(s, "%.*s", (int)(sep - part), part);
    part = longname(part);
    if (!*part || EQ(part, "."))
        return parent;
    if (!leaf(part)) {
        s->failed = true;
        return "";
    }
    return join(s, "%s%s\\", parent, part);
}
static const char *component_dir(Session *s, const char *id, bool source) {
    MTable *t = ms_table(s->db, "Component");
    int i = lookup(t, id);
    if (i < 0)
        s->failed = true;
    return dir(s, C(2), source, 0);
}
static const char *file_path(Session *s, const char *id, bool source) {
    MTable *t = ms_table(s->db, "File");
    int i = lookup(t, id);
    const char *name = longname(C(2));
    if (i < 0 || !leaf(name)) {
        s->failed = true;
        return "";
    }
    return join(s, "%s%s", component_dir(s, C(1), source), name);
}
static const char *format(Session *s, const char *p, Record *rec) {
    if (!strchr(p, '['))
        return p;
    char *out = ms_space(s->db, 32768);
    if (!out) {
        s->failed = true;
        return "";
    }
    size_t n = 0;
    while (*p) {
        const char *end = *p == '[' ? strchr(p, ']') : NULL;
        if (!end) {
            if (n == 32767) {
                s->failed = true;
                return "";
            }
            out[n++] = *p++;
            continue;
        }
        char *key = join(s, "%.*s", (int)(end - p - 1), p + 1);
        p = end + 1;
        const char *v;
        if (*key == '#' || *key == '!')
            v = file_path(s, key + 1, false);
        else if (*key == '$')
            v = component_dir(s, key + 1, false);
        else if (*key == '\\')
            v = key + 1;
        else if (rec && isdigit((unsigned char)*key)) {
            unsigned k = strtoul(key, NULL, 10);
            v = k <= (unsigned)rec->n ? NZ(rec->f[k].s) : "";
        } else
            v = resolve(s, key);
        size_t k = strlen(v);
        if (k > 32767 - n) {
            s->failed = true;
            return "";
        }
        memcpy(out + n, v, k);
        n += k;
    }
    return out;
}
static bool guid(const char *s) {
    if (!s || strlen(s) != 38 || s[0] != '{' || s[37] != '}')
        return false;
    for (int i = 1; i < 37; i++) {
        if (i == 9 || i == 14 || i == 19 || i == 24) {
            if (s[i] != '-')
                return false;
        } else if (!isxdigit((unsigned char)s[i]))
            return false;
    }
    return true;
}
// Chỉ mục dùng chung cho cả hai bản msiexec. Bản cũ chỉ lưu trong Uninstall.
static u32 product_view(const char *code) {
    char path[256];
    snprintf(path, sizeof path, "2 " ARP "%s", code);
    char *cache = reg_text_view(path, "LocalPackage", VIEW32);
    if (!cache)
        return VIEW64;
    free(cache);
    return VIEW32;
}
static char *product_text(const char *code, const char *name) {
    char path[256];
    snprintf(path, sizeof path, "2 " ARP "%s", code);
    return reg_text_view(path, name, product_view(code));
}
static char *product_path(const char *code) {
    if (!guid(code))
        return NULL;
    char path[256];
    snprintf(path, sizeof path, "2 " PRODUCTS "%s", code);
    char *cache = reg_text(path, "LocalPackage");
    return cache ? cache : product_text(code, "LocalPackage");
}
static u32 component_view(Session *s, const char *id) {
    MTable *t = ms_table(s->db, "Component");
    return (atoi(cell(t, lookup(t, id), 3)) & 256) ? VIEW64 : VIEW32;
}
static Session *session(Cpu *c, MHandle *h) {
    if (h->pkg->session)
        return h->pkg->session;
    Package *p = h->pkg;
    Session *s = ms_space(&p->mem, sizeof *s);
    if (!s)
        return NULL;
    p->session = s;
    s->db = &p->mem;
    const char *platform = NZ(s->db->summary[7].text);
    size_t len = strcspn(platform, "; \t");
    s->view = ((len == 3 && !strncasecmp(platform, "x64", len)) ||
               (len == 7 && !strncasecmp(platform, "Intel64", len)) ||
               (len == 5 && !strncasecmp(platform, "Arm64", len))) ? VIEW64 : VIEW32;
    s->pkg = p;
    s->cpu = c;
    s->ui = atomic_load(&ui_level);
    set(s, "TARGETDIR", "C:\\");
    set(s, "ROOTDRIVE", "C:\\");
    set(s, "INSTALLLEVEL", "1");
    set(s, "VersionNT", "1000");
    set(s, "VersionNT64", "1000");
    set(s, "WindowsBuild", WIN_STR(WIN_BUILD));
    set(s, "AdminUser", "1");
    set(s, "Privileged", "1");
    set(s, "WindowsFolder", "C:\\Windows\\");
    set(s, "SystemFolder", "C:\\Windows\\SysWOW64\\");
    set(s, "System64Folder", "C:\\Windows\\System32\\");
    set(s, "ProgramFilesFolder", "C:\\Program Files (x86)\\");
    set(s, "ProgramFiles64Folder", "C:\\Program Files\\");
    set(s, "CommonAppDataFolder", "C:\\ProgramData\\");
    set(s, "DesktopFolder", "C:\\Users\\vigil\\Desktop\\");
    set(s, "AppDataFolder", "C:\\Users\\vigil\\AppData\\Roaming\\");
    set(s, "LocalAppDataFolder", "C:\\Users\\vigil\\AppData\\Local\\");
    set(s, "TempFolder", "C:\\Users\\vigil\\AppData\\Local\\Temp\\");
    set(s, "ProgramMenuFolder", "C:\\Users\\vigil\\AppData\\Roaming\\Microsoft\\Windows\\Start Menu\\Programs\\");
    char temp[2048];
    u32 length = K32("GetTempPathA", sizeof temp, (u64)temp);
    if (length && length < sizeof temp)
        set(s, "TempFolder", temp);
    set(s, "UILevel", join(s, "%u", s->ui & 7));
    set(s, "OriginalDatabase", p->path);
    const char *last = strrchr(p->path, '\\');
    set(s, "SourceDir", join(s, "%.*s", last ? (int)(last - p->path + 1) : 0, p->path));
    EACH(t, "Property") ROWS(t, i) set(s, C(0), C(1));
    char *old = product_path(prop(s, "ProductCode"));
    if (old) {
        set(s, "Installed", "1");
        if (EQ(old, p->path)) {
            char *src = product_text(prop(s, "ProductCode"), "InstallSource");
            if (src)
                set(s, "SourceDir", src);
            free(src);
        }
    }
    free(old);
    return s;
}
static Undo *save(Session *s, int kind, const char *path) {
    Undo *u = ms_space(s->db, sizeof *u);
    if (!u)
        return NULL;
    u->kind = kind;
    u->path = ms_copy(s->db, path);
    if (!u->path)
        return NULL;
    u->prev = s->undo;
    s->undo = u;
    return u;
}
// Ngu?n c? th? ? Z:, ??ch c?i ??t ph?i n?m trong ? C: c?a m?y kh?ch.
static bool destination(const char *win, char host[4096]) {
    char full[4096], root[4096];
    if (!win || !*win || !path_full(win, full, sizeof full) || full[0] != 'C' || !full[3] ||
        !path_host("C:\\", root, sizeof root) || !path_host(full, host, 4096))
        return false;
    size_t n = strlen(root);
    if (!n || strncmp(host, root, n) || host[n] != '/')
        return false;
    for (char *p = host + n + 1;; p++) {
        if (*p && *p != '/')
            continue;
        char last = *p;
        *p = 0;
        struct stat st;
        int rc = lstat(host, &st);
        *p = last;
        if (rc)
            return errno == ENOENT;
        if (S_ISLNK(st.st_mode))
            return false;
        if (!last)
            return true;
    }
}
static u32 folder(Session *s, const char *win, bool remove) {
    char host[4096];
    if (s->failed || !destination(win, host))
        return 1603;
    size_t n = strlen(host);
    while (n > 1 && host[n - 1] == '/')
        host[--n] = 0;
    struct stat st;
    if (remove) {
        if (stat(host, &st))
            return errno == ENOENT ? 0 : 1603;
        Undo *u = save(s, DIR_REMOVE, host);
        if (!u)
            return 8;
        if (rmdir(host)) {
            s->undo = u->prev;
            return errno == ENOTEMPTY ? 0 : 1603;
        }
        return 0;
    }
    char root[4096];
    if (!path_host("C:\\", root, sizeof root))
        return 1603;
    for (char *p = host + strlen(root) + 1;; p++)
        if (*p == '/' || !*p) {
            char ch = *p;
            *p = 0;
            if (lstat(host, &st)) {
                if (errno != ENOENT)
                    return 1603;
                Undo *u = save(s, DIR_CREATE, host);
                if (!u)
                    return 8;
                if (mkdir(host, 0755)) {
                    s->undo = u->prev;
                    return 1603;
                }
            } else if (!S_ISDIR(st.st_mode))
                return 1603;
            if (!ch)
                break;
            *p = ch;
        }
    return 0;
}
static bool write_bytes(const char *host, MBlob b) {
    if (!b.data)
        return !unlink(host) || errno == ENOENT;
    int fd = open(host, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC | O_NOFOLLOW, 0644);
    if (fd < 0)
        return false;
    FILE *f = fdopen(fd, "wb");
    if (!f) {
        close(fd);
        return false;
    }
    bool ok = fwrite(b.data, 1, b.size, f) == b.size;
    return !fclose(f) && ok;
}
static u32 change(Session *s, const char *win, MBlob data) {
    char host[4096];
    if (s->failed || !destination(win, host))
        return 1603;
    if (data.data) {
        const char *p = strrchr(win, '\\');
        if (p && p - win > 2)
            TRY(folder(s, join(s, "%.*s", (int)(p - win + 1), win), false));
    }
    struct stat st;
    MBlob old = {0};
    if (!lstat(host, &st)) {
        if (!S_ISREG(st.st_mode))
            return 1603;
        old = ms_file(s->db, win);
        if (!old.data)
            return 1603;
    } else if (errno != ENOENT)
        return 1603;
    else if (!data.data)
        return 0;
    Undo *u = save(s, FILE_CHANGE, host);
    if (!u)
        return 8;
    u->old = old;
    return write_bytes(host, data) ? 0 : 1603;
}
static u32 reg(Session *s, u32 view, u64 root, const char *key, const char *name, u32 type, const void *value, u32 size) {
    Cpu *c = s->cpu;
    u64 h = 0;
    if (s->failed || !*key)
        return 1603;
    u32 e = ADV("RegOpenKeyExA", root, (u64)key, 0, 0x2001f | view, (u64)&h);
    if (e && e != 2 && e != 3)
        return 1603;
    if (e && !value)
        return 0;
    Undo *u = save(s, REG_CHANGE, key);
    if (!u) {
        if (h)
            ADV("RegCloseKey", h);
        return 8;
    }
    u->key = !e;
    u->view = view;
    u->root = root;
    u->name = ms_copy(s->db, name);
    u32 n = 0;
    if (!u->name) {
        s->undo = u->prev;
        if (h)
            ADV("RegCloseKey", h);
        return 8;
    }
    if (h) {
        e = ADV("RegQueryValueExA", h, (u64)name, 0, (u64)&u->type, 0, (u64)&n);
        if (!e) {
            u->old.data = ms_space(s->db, n);
            if (!u->old.data || ADV("RegQueryValueExA", h, (u64)name, 0, (u64)&u->type, (u64)u->old.data, (u64)&n))
                e = 8;
            else {
                u->old.size = n;
                u->existed = true;
            }
        }
        if (e && e != 2) {
            s->undo = u->prev;
            ADV("RegCloseKey", h);
            return 1603;
        }
    } else if (ADV("RegCreateKeyExA", root, (u64)key, 0, 0, 0, 0x2001f | view, 0, (u64)&h, 0))
        return 1603;
    e = value        ? ADV("RegSetValueExA", h, (u64)name, 0, type, (u64)value, size)
        : u->existed ? ADV("RegDeleteValueA", h, (u64)name)
                     : 0;
    ADV("RegCloseKey", h);
    if (!value && !e) {
        u32 sub = 0, vals = 0;
        if (!ADV("RegOpenKeyExA", root, (u64)key, 0, 0x20019 | view, (u64)&h)) {
            bool empty =
                !ADV("RegQueryInfoKeyA", h, 0, 0, 0, (u64)&sub, 0, 0, (u64)&vals, 0, 0, 0, 0) && !sub && !vals;
            ADV("RegCloseKey", h);
            if (empty)
                ADV("RegDeleteKeyExA", root, (u64)key, view, 0);
        }
    }
    return e ? 1603 : 0;
}
static u32 registry(Session *s, u32 view, int root, const char *key, const char *name, const char *value) {
    if (root == -1)
        root = *prop(s, "ALLUSERS") ? 2 : 1;
    if (root < 0 || root > 3)
        return 1603;
    u32 type = 1, n = 0, v = 0;
    const void *data = value;
    if (value) {
        if (*value == '#' && value[1] == '#')
            value++;
        else if (*value == '#' && value[1] == '%') {
            value += 2;
            type = 2;
        } else if (*value == '#' && value[1] == 'x') {
            value += 2;
            size_t k = strlen(value);
            if (k % 2)
                return 1603;
            u8 *bytes = ms_space(s->db, k / 2);
            if (!bytes)
                return 8;
            for (size_t i = 0; i < k; i += 2) {
                unsigned x;
                if (sscanf(value + i, "%2x", &x) != 1)
                    return 1603;
                bytes[i / 2] = x;
            }
            return reg(s, view, 0x80000000u + root, key, name, 3, bytes, k / 2);
        } else if (*value == '#') {
            v = strtoul(value + 1, NULL, 10);
            type = 4;
        }
        data = type == 4 ? (void *)&v : (const void *)value;
        n = type == 4 ? 4 : strlen(value) + 1;
    }
    return reg(s, view, 0x80000000u + root, key, name, type, data, n);
}

static void finish(Session *,bool);
#include "nt_msi_script.h"
static void finish(Session *s, bool rollback) {
    s->head=s->tail=s->commit=s->last=NULL;
    s->counted=false;
    Cpu *c = s->cpu;
    while (s->undo) {
        Undo *u = s->undo;
        s->undo = u->prev;
        u64 h = 0;
        u32 status[7] = {0};
        if (u->kind==OLD_PRODUCT) {
            Session *child=u->child->pkg->session;
            finish(child,rollback);
            handle_close(child->handle);
            obj_put(&u->child->obj);
            continue;
        }
        if (u->kind==ROLLBACK_ACTION) {
            if (rollback && script_call(s,u->path,u->name,18)) message(s,u->path,1603);
            continue;
        }
        bool svc = u->kind >= SERVICE_NEW && u->kind <= SERVICE_DELETE;
        if (!rollback && u->kind != SERVICE_DELETE) {
            if (svc)
                ADV("CloseServiceHandle", u->root);
            continue;
        }
        switch (u->kind) {
        case DIR_CREATE:
            if (rmdir(u->path) && errno != ENOENT)
                message(s, u->path, 1603);
            break;
        case DIR_REMOVE:
            if (mkdir(u->path, 0755) && errno != EEXIST)
                message(s, u->path, 1603);
            break;
        case FILE_CHANGE:
            if (!write_bytes(u->path, u->old))
                message(s, u->path, 1603);
            break;
        case REG_CHANGE:
            if (u->existed) {
                if (!ADV("RegCreateKeyExA", u->root, (u64)u->path, 0, 0, 0, 0x2001f | u->view, 0, (u64)&h, 0)) {
                    if (ADV("RegSetValueExA", h, (u64)u->name, 0, u->type, (u64)u->old.data, u->old.size))
                        message(s, u->path, 1603);
                    ADV("RegCloseKey", h);
                }
            } else {
                if (!ADV("RegOpenKeyExA", u->root, (u64)u->path, 0, 0x2001f | u->view, (u64)&h)) {
                    ADV("RegDeleteValueA", h, (u64)u->name);
                    ADV("RegCloseKey", h);
                }
                if (!u->key)
                    ADV("RegDeleteKeyExA", u->root, (u64)u->path, u->view, 0);
            }
            break;
        case ENV_CHANGE:
            env_set(u->path, u->name);
            break;
        case SERVICE_DELETE:
            if (!rollback && !ADV("DeleteService", u->root))
                message(s, u->path, get_err(c));
            break;
        case SERVICE_NEW:
            ADV("DeleteService", u->root);
            break;
        case SERVICE_START:
            ADV("ControlService", u->root, 1, (u64)status);
            break;
        case SERVICE_STOP:
            ADV("StartServiceA", u->root, 0, 0);
            break;
        }
        if (svc)
            ADV("CloseServiceHandle", u->root);
    }
    s->active = false;
}
void ms_finish(Package *p) {
    Session *s = p->session;
    if (!s)
        return;
    if (s->undo) {
        s->cpu = &self->cpu;
        finish(s, true);
    }
    if (s->log)
        fclose(s->log);
}
static u32 service(Session *s, const char *action) {
    Cpu *c = s->cpu;
    bool install = IS("InstallServices");
    if (install && s->remove)
        return 0;
    EACH(t, install ? "ServiceInstall" : "ServiceControl") ROWS(t, i) {
        const char *id = C(install ? 11 : 5);
        if (!component(s, id))
            continue;
        const char *name = format(s, C(1), NULL);
        int kind = install               ? SERVICE_NEW
                   : IS("StartServices") ? SERVICE_START
                   : IS("StopServices")  ? SERVICE_STOP
                                         : SERVICE_DELETE;
        int mask = kind == SERVICE_START ? 1 : kind == SERVICE_STOP ? 2 : 8;
        if (!install && !(atoi(C(2)) & (mask << (s->remove ? 4 : 0))))
            continue;
        u64 mgr = ADV("OpenSCManagerA", 0, 0, 0xf003f);
        if (!mgr)
            return 1603;
        u64 h = ADV("OpenServiceA", mgr, (u64)name, 0xf01ff);
        if ((install && h) || (!install && !h && get_err(c) == 1060)) {
            if (h)
                ADV("CloseServiceHandle", h);
            ADV("CloseServiceHandle", mgr);
            continue;
        }
        Undo *u = save(s, kind, name);
        if (!u) {
            if (h)
                ADV("CloseServiceHandle", h);
            ADV("CloseServiceHandle", mgr);
            return 8;
        }
        if (install) {
            MTable *comp = ms_table(s->db, "Component");
            const char *key = cell(comp, lookup(comp, id), 5);
            const char *line = join(s, "\"%s\" %s", file_path(s, key, false), format(s, C(10), NULL));
            const char *title = format(s, C(2), NULL);
            const char *group = format(s, C(6), NULL), *account = format(s, C(8), NULL);
            char *dependencies = join(s, "%s%c", C(7), 0);
            for (char *p = dependencies; (p = strstr(p, "[~]")) != NULL;) {
                memmove(p + 1, p + 3, strlen(p + 3) + 1);
                *p++ = 0;
            }
            if (*C(9)) {
                message(s, "ServiceInstall.Password", 50);
                s->failed = true;
            }
            if (!s->failed)
                h = ADV("CreateServiceA", mgr, (u64)name, *title ? (u64)title : 0, 0xf01ff, atoi(C(3)), atoi(C(4)),
                        atoi(C(5)) & 3, (u64)line, *group ? (u64)group : 0, 0, *dependencies ? (u64)dependencies : 0,
                        *account ? (u64)account : 0, 0);
        }
        ADV("CloseServiceHandle", mgr);
        if (!h) {
            s->undo = u->prev;
            return 1603;
        }
        u->root = h;
        if (install && *C(12)) {
            const char *desc = format(s, C(12), NULL);
            if (!ADV("ChangeServiceConfig2A", h, 1, (u64)&desc))
                return 1603;
        }
        if (kind == SERVICE_START || kind == SERVICE_STOP) {
            u32 state[7] = {0};
            bool start = kind == SERVICE_START;
            if (!ADV("QueryServiceStatus", h, (u64)state)) {
                s->undo = u->prev;
                ADV("CloseServiceHandle", h);
                return 1603;
            }
            if (state[1] == (start ? 4u : 1u)) {
                s->undo = u->prev;
                ADV("CloseServiceHandle", h);
                continue;
            }
            u64 args[64];
            int argc = 0;
            if (start && *C(3)) {
                char *next = join(s, "%s", C(3));
                while (next && *next) {
                    if (argc == 64) {
                        s->undo = u->prev;
                        ADV("CloseServiceHandle", h);
                        return 1603;
                    }
                    char *v = next;
                    next = strstr(v, "[~]");
                    if (next) {
                        *next = 0;
                        next += 3;
                    }
                    args[argc++] = (u64)format(s, v, NULL);
                }
            }
            if (!(start ? ADV("StartServiceA", h, argc, (u64)args) : ADV("ControlService", h, 1, (u64)state))) {
                s->undo = u->prev;
                ADV("CloseServiceHandle", h);
                return 1603;
            }
            if (strcmp(C(4), "0")) {
                for (int j = 0; j < 3000; j++) {
                    if (!ADV("QueryServiceStatus", h, (u64)state))
                        return 1603;
                    if (state[1] == (start ? 4u : 1u))
                        break;
                    if (j == 2999)
                        return 1603;
                    usleep(10000);
                }
            }
        }
    }
    return 0;
}
static MBlob cabinet(void *ctx, const char *name) {
    Session *s = ctx;
    MBlob data = ms_stream(s->db, name, false);
    if (!data.data && leaf(name))
        data = ms_file(s->db, join(s, "%s%s", prop(s, "SourceDir"), name));
    return data;
}
static u32 install_file_native(Session *s, const char *id, int seq, int flags, const char *size,const char *version) {
    const char *path = file_path(s, id, false);
    if (s->remove)
        return change(s, path, (MBlob){0});
    if (!overwrite(s,path,version)) return s->failed?1603:0;
    int last = INT_MAX;
    const char *cab = "";
    EACH(t, "Media") ROWS(t, i) {
        int limit = atoi(C(1));
        if (seq <= limit && limit < last) {
            last = limit;
            cab = C(3);
        }
    }
    MBlob b = {0};
    if (*cab && !(flags & 0x2000)) {
        MBlob src = *cab == '#' ? ms_stream(s->db, cab + 1, false) : cabinet(s, cab);
        if (!ms_cab(s->db, src, id, cabinet, s, &b))
            return 1603;
    } else {
        b = ms_file(s->db, file_path(s, id, true));
        if (!b.data)
            b = ms_file(s->db,
                        join(s, "%s%s", prop(s, "SourceDir"), strrchr(path, '\\') ? strrchr(path, '\\') + 1 : path));
    }
    if (!b.data || (*size && strtoull(size, NULL, 10) != b.size))
        return 1603;
    return change(s, path, b);
}
static u32 install_file(Session *s, const char *id, int seq, int flags, const char *size, const char *version) {
    // MSI resolves SystemFolder and System64Folder independently of the bootstrapper.
    Cpu *c = s->cpu;
    u64 saved = 0;
    extern bool wow_on __attribute__((weak));
    bool restore = &wow_on && wow_on && K32("Wow64DisableWow64FsRedirection", (u64)&saved);
    u32 result = install_file_native(s, id, seq, flags, size, version);
    if (restore) K32("Wow64RevertWow64FsRedirection", saved);
    return result;
}
static u32 shortcut(Session *s, const char *path, const char *target, const char *args) {
    if (s->remove)
        return change(s, path, (MBlob){0});
    if (!*target)
        return 1603;
    // LinkInfo có VolumeID, đường dẫn cục bộ và hậu tố trống.
    size_t n = strlen(target) + 1, li = 28 + 17 + n + 1, chars = a2w(args, -1, NULL, 0);
    if (chars > 65535)
        return 1603;
    size_t len = 76 + li + (chars ? 2 + chars * 2 : 0) + 4;
    u8 *b = ms_space(s->db, len + 2);
    if (!b)
        return 8;
    wr4(b, 76);
    wr4(b + 4, 0x21401);
    b[12] = 0xc0;
    b[19] = 0x46;
    wr4(b + 20, 0x82 | (chars ? 32 : 0));
    wr4(b + 60, 1);
    u8 *p = b + 76;
    wr4(p, li);
    wr4(p + 4, 28);
    wr4(p + 8, 1);
    wr4(p + 12, 28);
    wr4(p + 16, 45);
    wr4(p + 24, 45 + n);
    wr4(p + 28, 17);
    wr4(p + 32, 3);
    wr4(p + 40, 16);
    memcpy(p + 45, target, n);
    if (chars) {
        wr2(p + li, chars);
        u16 *wide = ms_space(s->db, (chars + 1) * 2);
        if (!wide)
            return 8;
        a2w(args, -1, wide, chars + 1);
        memcpy(p + li + 2, wide, chars * 2);
    }
    return change(s, path, (MBlob){b, len});
}
static u32 ini(Session *s, const char *path, const char *section, const char *key, const char *value) {
    MBlob old = ms_file(s->db, path);
    if (!old.data && s->remove)
        return 0;
    char *src = ms_space(s->db, old.size + 1),
         *out = ms_space(s->db, old.size + strlen(section) + strlen(key) + strlen(value) + 32);
    if (!src || !out)
        return 8;
    if (old.size)
        memcpy(src, old.data, old.size);
    char *line, *p = out;
    bool here = false, done = false;
    while ((line = strsep(&src, "\n"))) {
        if (!*line && !src)
            break;
        if (*line == '[') {
            if (here && !done && !s->remove) {
                p += sprintf(p, "%s=%s\r\n", key, value);
                done = true;
            }
            here = !strncasecmp(line + 1, section, strlen(section)) && line[1 + strlen(section)] == ']';
        }
        if (here && !strncasecmp(line, key, strlen(key)) && line[strlen(key)] == '=') {
            if (!done && !s->remove)
                p += sprintf(p, "%s=%s\r\n", key, value);
            done = true;
            continue;
        }
        p += sprintf(p, "%s\n", line);
    }
    if (!done && !s->remove) {
        if (!here)
            p += sprintf(p, "[%s]\r\n", section);
        p += sprintf(p, "%s=%s\r\n", key, value);
    }
    return change(s, path, (MBlob){(u8 *)out, (size_t)(p - out)});
}
static u32 publish(Session *s) {
    const char *code = prop(s, "ProductCode");
    if (!guid(code))
        return 1620;
    const char *key = join(s, ARP "%s", code);
    const char *cache = join(s, "C:\\Windows\\Installer\\%s.msi", code);
    if (!s->cached) {
        if (s->remove)
            TRY(change(s, cache, (MBlob){0}));
        else if (!EQ(cache, s->pkg->path)) {
            MDatabase tmp = {0};
            MBlob b = ms_file(&tmp, s->pkg->path);
            u32 err = b.data ? change(s, cache, b) : 1603;
            ms_clear(&tmp);
            if (err)
                return err;
        }
        s->cached = true;
    }
    TRY(membership(s,"Upgrades",prop(s,"UpgradeCode"),NULL));
    TRY(registry(s, VIEW64, 2, join(s, PRODUCTS "%s", code), "LocalPackage", s->remove ? NULL : cache));
    TRY(registry(s,s->view,2,key,"Language",s->remove?NULL:prop(s,"ProductLanguage")));
    const char *names[] = {"DisplayName",     "DisplayVersion",   "Publisher",    "LocalPackage",
                           "UninstallString", "WindowsInstaller", "InstallSource"};
    const char *values[] = {prop(s, "ProductName"),
                            prop(s, "ProductVersion"),
                            prop(s, "Manufacturer"),
                            cache,
                            join(s, "msiexec.exe /x %s", code),
                            "#1",
                            prop(s, "SourceDir")};
    for (size_t i = 0; i < sizeof names / sizeof *names; i++)
        TRY(registry(s, s->view, 2, key, names[i], s->remove ? NULL : values[i]));
    return 0;
}
static u32 custom(Session *s, const char *action) {
    Cpu *c = s->cpu;
    MTable *t = ms_table(s->db, "CustomAction");
    int i = lookup(t, action);
    if (i < 0) {
        if (opt_on(OPT_MISSING)) missing_symbol("MSI","msi.dll",action,0,main_module);
        message(s, action, 1626);
        return 1626;
    }
    unsigned type = atoi(C(1)), k = type & 63;
    const char *source = C(2), *target = format(s, C(3), NULL);
    u32 e = 0;
    const char *exe = NULL, *cwd = NULL, *temp = NULL;
    if (k == 51 || k == 35) {
        set(s, source, target);
        return s->failed ? 1603 : 0;
    }
    if (k == 19) {
        message(s, target, 1603);
        return type & 64 ? 0 : 1603;
    }
    if (k == 1 || k == 2) {
        MBlob b = ms_stream(s->db, join(s, "Binary.%s", source), false);
        temp = exe = join(s, "%svigil-msi-%ld-%u.%s", prop(s, "TempFolder"), (long)getpid(), s->handle,
                          k == 1 ? "dll" : "exe");
        if (!b.data || change(s, temp, b)) {
            e = 1603;
            temp = NULL;
        }
    } else if (k == 17 || k == 18)
        exe = file_path(s, source, false);
    else if (k == 34)
        cwd = dir(s, source, false, 0);
    else if (k == 50)
        exe = prop(s, source);
    else
        e = 1626;
    if (!e && !s->failed) {
        if (k == 1 || k == 17) {
            u64 mod = K32("LoadLibraryA", (u64)exe);
            u64 fn = mod ? K32("GetProcAddress", mod, (u64)target) : 0;
            e = fn ? (u32)guest_call(c, fn, 1, (u64[]){s->handle}) : 1603;
            if (mod)
                K32("FreeLibrary", mod);
        } else {
            u32 code = 0;
            const char *line = exe ? join(s, "\"%s\" %s", exe, target) : target;
            if ((exe && !*exe) || proc_run(exe, line, cwd, 1, true, &code, NULL) || code)
                e = 1603;
        }
    }
    if (temp && !s->failed) {
        Undo *u = s->undo;
        char host[4096];
        if (u && u->kind == FILE_CHANGE && path_host(temp, host, sizeof host) && !strcmp(host, u->path) &&
            write_bytes(u->path, u->old))
            s->undo = u->prev;
    }
    if (e) {
        message(s, action, e);
        if (type & 64)
            return 0;
        return e == 1602 ? 1602 : 1603;
    }
    return s->failed ? 1603 : 0;
}

#define USER(fn, ...) CALL("user32", fn, __VA_ARGS__)
static bool progress(Session *s, const char *action, int percent) {
    if ((s->ui & 7) <= 2)
        return true;
    Cpu *c = s->cpu;
    char title[512];
    snprintf(title, sizeof title, "%s  %d%%  %s", prop(s, "ProductName"), percent, action);
    if (!s->window) {
        s->window =
            USER("CreateWindowExA", 0, (u64) "STATIC", (u64)title, 0x10ca0000, 180, 160, 460, 126, 0, 0, 0, 0);
        if (!s->window) {
            message(s, "CreateWindowExA", get_err(c));
            s->failed = true;
            return false;
        }
        s->button =
            USER("CreateWindowExA", 0, (u64) "BUTTON", (u64) "Huỷ", 0x50000000, 324, 42, 104, 32, s->window, 2, 0, 0);
        s->bar =
            USER("CreateWindowExA", 0, (u64) "msctls_progress32", 0, 0x50000000, 16, 48, 288, 20, s->window, 3, 0, 0);
        if (!s->button || !s->bar) {
            message(s, "CreateWindowExA", get_err(c));
            s->failed = true;
            return false;
        }
    } else
        USER("SetWindowTextA", s->window, (u64)title);
    USER("SendMessageW", s->bar, 0x402, percent, 0);
    USER("UpdateWindow", s->window);
    u64 msg[8];
    for (int j = 0; j < 128 && USER("PeekMessageW", (u64)msg, s->window, 0, 0, 1); j++) {
        if ((u32)msg[1] == 16 || ((u32)msg[1] == 273 && (msg[2] & 65535) == 2) ||
            (msg[0] == s->button && (u32)msg[1] == 514))
            return false;
        USER("TranslateMessage", (u64)msg);
        USER("DispatchMessageW", (u64)msg);
    }
    return USER("IsWindow", s->window) != 0;
}
#include "nt_msi_dialog.h"
// Chỉ lấy trạng thái đã công bố nếu người cài chưa chọn tính năng.
static u32 migrate_features(Session *s) {
    if (*prop(s,"Installed") || *prop(s,"Preselected") || *prop(s,"ADDLOCAL") ||
        *prop(s,"REMOVE") || *prop(s,"ADDSOURCE") || *prop(s,"REINSTALL")) return 0;
    Cpu *c = s->cpu;
    EACH(t,"Upgrade") ROWS(t,i) {
        if (!(atoi(C(4)) & 1)) continue;
        char *list = ms_copy(s->db, prop(s,C(6)));
        if (!list) return 8;
        while (list && *list) {
            const char *id = strsep(&list,";");
            if (!guid(id)) continue;
            u64 h = 0;
            const char *key = join(s, ARP "%s", id);
            if (ADV("RegOpenKeyExA", 0x80000002u, (u64)key, 0, 0x20019 | product_view(id), (u64)&h)) continue;
            EACH(f,"Feature") ROWS(f,j) {
                const char *name = cell(f,j,0), *state = join(s,"&%s",name);
                if (*prop(s,state)) continue;
                u32 value = 0, type = 0, n = sizeof value;
                const char *entry = join(s,"Feature.%s",name);
                if (!ADV("RegQueryValueExA",h,(u64)entry,0,(u64)&type,(u64)&value,(u64)&n) &&
                    type == 4 && n == sizeof value && (value == 2 || value == 3))
                    set(s,state,value == 3 ? "3" : "2");
            }
            ADV("RegCloseKey",h);
        }
    }
    return s->failed ? 1603 : 0;
}

static u32 action_run(Session *s, const char *action) {
    if (IS("ValidateProductID")) {
        const char *pid = prop(s,"PIDKEY");
        if (!*prop(s,"ProductID") && *pid) {
            if (*prop(s,"PIDTemplate")) {
                if (opt_on(OPT_MISSING)) missing_event(s->cpu,"MSI","PIDTemplate");
                message(s,action,1626);
                return 1626;
            }
            set(s,"ProductID",pid);
        }
        return s->failed ? 1603 : 0;
    }
    if (IS("MigrateFeatureStates")) return migrate_features(s);
    if (IS("FindRelatedProducts") || IS("RemoveExistingProducts")) return related(s,IS("RemoveExistingProducts"));
    if (IS("ExecuteAction")) {
        if (s->executed) return 1603;
        s->executed=true;
        return sequence(s,false);
    }
    if (IS("InstallExecute")||IS("InstallExecuteAgain")) return s->active?flush_script(s,false):1603;
    if (lookup(ms_table(s->db,"Dialog"),action)>=0) return show_dialog(s,action,0);
    s->remove = EQ(prop(s, "REMOVE"), "ALL");
    bool del = s->remove;
    if (IS("InstallInitialize")) {
        s->active = true;
        return 0;
    }
    if (IS("InstallFinalize")) {
        if (!s->active)
            return 1603;
        TRY(flush_script(s,true));
        s->active = false;
        return 0;
    }
    if (IS("ProcessComponents") || IS("InstallFiles") || IS("RemoveFiles") || IS("RegisterProduct") || IS("PublishProduct"))
        TRY(clients(s));
    if (IS("CostInitialize")) {
        set(s, "CostingComplete", "0");
        return 0;
    }
    if (IS("FileCost")) {
        u64 bytes = 0;
        EACH(t, "File") ROWS(t, i) if (component(s, C(1))) bytes += strtoull(C(3), NULL, 10);
        set(s, "PrimaryVolumeSpaceRequired", join(s, "%llu", (unsigned long long)((bytes + 511) / 512)));
        return 0;
    }
    if (IS("CostFinalize")) {
        EACH(t, "Condition") ROWS(t, i) {
            int test = ms_condition(C(2), resolve, s);
            if (test == 3)
                return 1603;
            if (test == 1)
                set(s, join(s, "Level.%s", C(0)), C(1));
        }
        EACH(t, "Directory") ROWS(t, i) if (!*prop(s, C(0))) set(s, C(0), dir(s, C(0), false, 0));
        set(s, "CostingComplete", "1");
        return s->failed ? 1603 : 0;
    }
    if (IS("InstallValidate"))
        return !*prop(s, "ProductCode") ? 1620 : s->failed ? 1603 : 0;
    if (IS("AppSearch")) {
        MTable *r = ms_table(s->db, "RegLocator");
        EACH(t, "AppSearch") ROWS(t, i) {
            int j = lookup(r, C(1));
            if (j < 0) {
                MTable *loc = ms_table(s->db, "DrLocator"), *signature = ms_table(s->db, "Signature");
                j = lookup(loc, C(1));
                if (j < 0) {
                    message(s, C(1), 50);
                    continue;
                }
                const char *path = format(s, cell(loc, j, 2), NULL);
                int k = lookup(signature, C(1));
                if (k >= 0) {
                    const char *name = longname(cell(signature, k, 1));
                    if (!leaf(name))
                        return 1603;
                    path = join(s, "%s\\%s", path, name);
                }
                char host[4096];
                struct stat st;
                if (path_host(path, host, sizeof host) && !stat(host, &st))
                    set(s, C(0), path);
                continue;
            }
            int root = atoi(cell(r, j, 1));
            if (root < 0 || root > 3)
                return 1603;
            u32 view = (atoi(cell(r, j, 4)) & 16) ? VIEW64 : VIEW32;
            char *v = reg_text_view(join(s, "%d %s", root, format(s, cell(r, j, 2), NULL)), cell(r, j, 3), view);
            if (v)
                set(s, C(0), v);
            free(v);
        }
        return 0;
    }
    if (IS("LaunchConditions")) {
        EACH(t, "LaunchCondition") ROWS(t, i) if (ms_condition(C(0), resolve, s) != 1) {
            message(s, format(s, C(1), NULL), 1603);
            return 1603;
        }
        return 0;
    }
    if (IS("CreateFolders") || IS("RemoveFolders")) {
        if (del == IS("RemoveFolders")) {
            EACH(t, "CreateFolder") ROWS(t, i) if (component(s, C(1))) TRY(folder(s, dir(s, C(0), false, 0), del));
        }
        return 0;
    }
    if (IS("InstallFiles") || IS("RemoveFiles")) {
        if (IS("RemoveFiles")) {
            EACH(t, "RemoveFile") ROWS(t, i) if (component(s, C(1)) && (atoi(C(4)) & (del ? 2 : 1))) {
                const char *base = dir(s, C(3), false, 0);
                if (!*C(2))
                    TRY(folder(s, base, true));
                else if (leaf(longname(C(2))))
                    TRY(change(s, join(s, "%s%s", base, longname(C(2))), (MBlob){0}));
            }
        }
        if (del == IS("RemoveFiles")) {
            EACH(t, "File") ROWS(t, i) if (component(s, C(1))) {
                if (s->window && !progress(s, action, 100 * i / t->rows))
                    return 1602;
                TRY(install_file(s, C(0), atoi(C(7)), atoi(C(6)), C(3), C(4)));
            }
        }
        return 0;
    }
    if (IS("DuplicateFiles") || IS("RemoveDuplicateFiles")) {
        if (del == IS("RemoveDuplicateFiles")) {
            EACH(t, "DuplicateFile") ROWS(t, i) if (component(s, C(1))) {
                const char *src = file_path(s, C(2), false), *name = *C(3) ? longname(C(3)) : strrchr(src, '\\');
                if (!name)
                    return 1603;
                if (*name == '\\')
                    name++;
                if (!leaf(name))
                    return 1603;
                const char *dest = *C(4) ? dir(s, C(4), false, 0) : component_dir(s, C(1), false);
                MBlob b = del ? (MBlob){0} : ms_file(s->db, src);
                if (!del && !b.data)
                    return 1603;
                TRY(change(s, join(s, "%s%s", dest, name), b));
            }
        }
        return 0;
    }
    if (IS("WriteRegistryValues") || IS("RemoveRegistryValues")) {
        if (del == IS("RemoveRegistryValues")) {
            EACH(t, "Registry") ROWS(t, i) if (component(s, C(5))) {
                const char *name = format(s, C(3), NULL);
                if (EQ(name, "+") || EQ(name, "*") || EQ(name, "-"))
                    name = "";
                TRY(registry(s, component_view(s, C(5)), atoi(C(1)), format(s, C(2), NULL), name, del ? NULL : format(s, C(4), NULL)));
            }
        }
        if (!del && IS("RemoveRegistryValues")) {
            EACH(t, "RemoveRegistry")
            ROWS(t, i)
            if (component(s, C(4)))
                TRY(registry(s, component_view(s, C(4)), atoi(C(1)), format(s, C(2), NULL), format(s, C(3), NULL), NULL));
        }
        return 0;
    }
    if (IS("CreateShortcuts") || IS("RemoveShortcuts")) {
        if (del == IS("RemoveShortcuts")) {
            EACH(t, "Shortcut") ROWS(t, i) if (component(s, C(3))) {
                const char *name = longname(C(2)), *target = format(s, C(4), NULL);
                if (!leaf(name))
                    return 1603;
                if (!strchr(target, '\\')) {
                    MTable *comp = ms_table(s->db, "Component");
                    target = file_path(s, cell(comp, lookup(comp, C(3)), 5), false);
                }
                bool ext = strlen(name) >= 4 && EQ(name + strlen(name) - 4, ".lnk");
                TRY(shortcut(s, join(s, "%s%s%s", dir(s, C(1), false, 0), name, ext ? "" : ".lnk"), target,
                             format(s, C(5), NULL)));
            }
        }
        return 0;
    }
    if (IS("WriteIniValues") || IS("RemoveIniValues")) {
        if (del == IS("RemoveIniValues")) {
            EACH(t, "IniFile") ROWS(t, i) if (component(s, C(7))) {
                const char *name = longname(C(1));
                if (!leaf(name))
                    return 1603;
                TRY(ini(s, join(s, "%s%s", dir(s, *C(2) ? C(2) : "WindowsFolder", false, 0), name),
                        format(s, C(3), NULL), format(s, C(4), NULL), format(s, C(5), NULL)));
            }
        }
        return 0;
    }
    if (IS("WriteEnvironmentStrings") || IS("RemoveEnvironmentStrings")) {
        if (del == IS("RemoveEnvironmentStrings")) {
            EACH(t, "Environment") ROWS(t, i) if (component(s, C(3))) {
                const char *name = C(1) + strspn(C(1), "=-+!*");
                bool system = strchr(C(1), '*') != NULL;
                if (!*name)
                    return 1603;
                const char *value = del ? NULL : format(s, C(2), NULL);
                const char *marker = strstr(C(2), "[~]");
                char *previous = env_dup(name);
                const char *old_value = join(s, "%s", NZ(previous));
                bool present = previous != NULL;
                free(previous);
                if (!del && strchr(C(1), '+') && present)
                    continue;
                if (!del && strchr(C(1), '!'))
                    value = NULL;
                else if (marker) {
                    const char *left = format(s, join(s, "%.*s", (int)(marker - C(2)), C(2)), NULL);
                    const char *right = format(s, marker + 3, NULL);
                    size_t a = strlen(left), b = strlen(right), n = strlen(old_value);
                    if (del) {
                        if (!present)
                            continue;
                        if (n < a + b || strncmp(old_value, left, a) || strcmp(old_value + n - b, right))
                            continue;
                        value = n == a + b ? NULL : join(s, "%.*s", (int)(n - a - b), old_value + a);
                    } else if (present)
                        value = join(s, "%s%s%s", left, old_value, right);
                    else
                        value = join(s, "%.*s%s", (int)(a && left[a - 1] == ';' ? a - 1 : a), left,
                                     *right == ';' ? right + 1 : right);
                }
                TRY(registry(s, s->view, system ? 2 : 1,
                             system ? "SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Environment"
                                    : "Environment",
                             name, value));
                Undo *u = save(s, ENV_CHANGE, name);
                if (!u)
                    return 8;
                char *old = env_dup(name);
                u->name = ms_copy(s->db, old);
                free(old);
                if (!env_set(name, value) && value)
                    return 1603;
            }
        }
        return 0;
    }
    if (IS("InstallServices") || IS("DeleteServices") || IS("StartServices") || IS("StopServices"))
        return service(s, action);
    if (IS("RegisterUser")) {
        const char *code = prop(s,"ProductCode");
        if (!guid(code)) return 1620;
        const char *key = join(s, ARP "%s", code);
        const char *fields[] = {"USERNAME","COMPANYNAME","ProductID"};
        const char *names[] = {"RegOwner","RegCompany","ProductID"};
        for (int k = 0; k < 3; k++) {
            const char *v = prop(s, fields[k]);
            if (del || *v) TRY(reg(s,s->view,0x80000002u,key,names[k],1,del ? NULL : v,del ? 0 : strlen(v)+1));
        }
        return 0;
    }
    if (IS("RegisterProduct") || IS("PublishProduct") || IS("UnpublishProduct") || IS("UnregisterProduct"))
        return publish(s);
    if (IS("PublishFeatures") || IS("UnpublishFeatures")) {
        if (del == IS("UnpublishFeatures")) {
            EACH(t, "Feature")
            ROWS(t, i)
            TRY(registry(s, s->view, 2, join(s, ARP "%s", prop(s, "ProductCode")), join(s, "Feature.%s", C(0)),
                         del                ? NULL
                         : feature(s, C(0)) ? "#3"
                                            : "#2"));
        }
        return 0;
    }
    if (IS("ScheduleReboot") || IS("ForceReboot")) {
        s->reboot = true;
        return 0;
    }
    if (IS("ProcessComponents")) {
        EACH(t, "Component") ROWS(t, i) set(s, join(s, "$%s", C(0)), component(s, C(0)) ? "3" : "2");
        return 0;
    }
    return custom(s, action);
}
static u32 run_action(Session *s, const char *action) {
    message(s, action, 0);
    int mode=scheduled(s,action);
    if (mode) {
        if (!s->active || s->mode) return 1603;
        Job *j=ms_space(s->db,sizeof *j);
        if (!j || !(j->name=ms_copy(s->db,action)) || !(j->data=ms_copy(s->db,prop(s,action)))) return 8;
        j->mode=mode;
        if (s->tail) s->tail->next=j; else s->head=j;
        s->tail=j;
        return 0;
    }
    u32 e = action_run(s, action);
    if (!e && s->failed)
        e = 1603;
    if (e)
        message(s, action, e);
    return e;
}
typedef struct {
    int seq, index;
} Step;
static int step_cmp(const void *a, const void *b) {
    const Step *x = a, *y = b;
    return (x->seq > y->seq) - (x->seq < y->seq);
}
static u32 sequence(Session *s,bool ui) {
    MTable *t = ms_table(s->db, ui?"InstallUISequence":"InstallExecuteSequence");
    if (!t || !t->rows || t->count < 3)
        return 1620;
    if (!guid(prop(s, "ProductCode")))
        return 1620;
    if (s->remove && !*prop(s, "Installed"))
        return 1605;
    Step *steps = ms_space(s->db, t->rows * sizeof *steps);
    if (!steps)
        return 8;
    for (int i = 0; i < t->rows; i++)
        steps[i] = (Step){atoi(C(2)), i};
    qsort(steps, t->rows, sizeof *steps, step_cmp);
    for (int j = 0; j < t->rows; j++) {
        int i = steps[j].index;
        if (steps[j].seq <= 0)
            continue;
        int test = ms_condition(C(1), resolve, s);
        if (test == 3) {
            message(s, C(1), 1603);
            return 1603;
        }
        if (!test)
            continue;
        if (!ui && !progress(s, C(0), j * 100 / t->rows))
            return s->failed ? 1603 : 1602;
        u32 e = run_action(s, C(0));
        if (e)
            return e == 1602 ? 1602 : 1603;
    }
    if (ui) return 0;
    if (s->active) return 1603;
    if (s->remove) {
        TRY(run_action(s, "UnpublishFeatures"));
        TRY(publish(s));
    }
    return s->failed ? 1603 : s->reboot ? 3010 : 0;
}

static void properties(Session *s, const char *line) {
    char *p = ms_copy(s->db, NZ(line));
    if (!p) {
        s->failed = true;
        return;
    }
    while (*p) {
        p += strspn(p, " \t");
        if (!*p)
            break;
        char *key = p;
        p += strcspn(p, "= \t");
        if (*p != '=') {
            s->failed = true;
            return;
        }
        *p++ = 0;
        char *val = p, *out = p;
        bool quoted = false;
        while (*p && (quoted || !isspace((unsigned char)*p))) {
            if (*p == '"') {
                quoted = !quoted;
                p++;
            } else
                *out++ = *p++;
        }
        if (*p)
            p++;
        *out = 0;
        if (quoted) {
            s->failed = true;
            return;
        }
        set(s, key, val);
    }
}
static u32 run_sequence(Session *s) {
    Cpu *c = s->cpu;
    char host[4096];
    if (!destination("C:\\Windows\\Temp\\vigil-msi.lock", host))
        return 1603;
    int lock = open(host, O_CREAT | O_RDWR | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (lock < 0)
        return 1603;
    if (flock(lock, LOCK_EX | LOCK_NB)) {
        int error = errno;
        close(lock);
        return error == EWOULDBLOCK ? 1618 : 1603;
    }
    s->remove = EQ(prop(s, "REMOVE"), "ALL");
    s->cached = false;
    s->executed=false;
    u32 e=(s->ui&7)>=4 && ms_table(s->db,"InstallUISequence") ? sequence(s,true) : 0;
    if (!e && !s->executed) e=sequence(s,false);
    finish(s, e != 0 && e != 3010);
    message(s, "msiexec", e);
    if (s->window)
        USER("DestroyWindow", s->window);
    s->window = s->button = s->bar = 0;
    close(lock);
    return e;
}
static u32 install(Cpu *c, const char *path, const char *args, char mode, const char *log, u32 ui) {
    if (!path || !*path)
        return 1619;
    char *old = *path == '{' ? product_path(path) : NULL;
    if (*path == '{' && !old)
        return 1605;
    MHandle *h = NULL;
    u32 e = ms_open(old ? old : path, SESSION, &h);
    free(old);
    if (e)
        return e;
    u32 id;
    e = ms_publish(h, &id);
    if (e)
        return e;
    obj_ref(&h->obj);
    Session *s = session(c, h);
    if (!s) {
        e = 8;
        goto end;
    }
    s->handle = id;
    s->ui = ui;
    set(s, "UILevel", join(s, "%u", ui & 7));
    properties(s, args);
    if (*prop(s,"TRANSFORMS")) {
        char *list=ms_copy(s->db,prop(s,"TRANSFORMS"));
        if (!list) { e=8; goto end; }
        while (list && *list) {
            char *file=strsep(&list,";");
            MBlob b=ms_file(s->db,file);
            if (!b.data && leaf(file)) b=ms_file(s->db,join(s,"%s%s",prop(s,"SourceDir"),file));
            if (!ms_transform(s->db,b,0)) { e=1624; message(s,file,e); goto end; }
        }
        h->pkg->session=NULL;
        s=session(c,h);
        if (!s) { e=8; goto end; }
        s->handle=id; s->ui=ui;
        set(s,"UILevel",join(s,"%u",ui&7));
        properties(s,args);
    }
    if (mode == 'x')
        set(s, "REMOVE", "ALL");
    if (mode == 'f') {
        if (!*prop(s, "Installed")) {
            e = 1605;
            goto end;
        }
        set(s, "REINSTALL", "ALL");
    }
    s->remove = EQ(prop(s, "REMOVE"), "ALL");
    if (*path == '{' && !EQ(path, prop(s, "ProductCode"))) {
        e = 1605;
        goto end;
    }
    if (s->failed) {
        e = 1639;
        goto end;
    }
    char host[4096];
    char configured[2048];
    pthread_mutex_lock(&log_mutex);
    memcpy(configured, log_file, sizeof configured);
    pthread_mutex_unlock(&log_mutex);
    bool explicit_log = log != NULL;
    if (!log && *configured)
        log = configured;
    if (log && (!path_host(log, host, sizeof host) || !(s->log = fopen(host, explicit_log ? "w" : "a")))) {
        e = 1622;
        goto end;
    }
    e = run_sequence(s);
end:
    handle_close(id);
    obj_put(&h->obj);
    return e;
}
u32 msiexec_main(Cpu *c) {
    const char *path = NULL, *log = NULL;
    char mode = 0;
    u32 ui = 5;
    char args[16384] = "";
    size_t n = 0;
    for (int i = 1; i < g_argc; i++) {
        const char *p = g_argv[i];
        if (*p == '/' || *p == '-') {
            p++;
            char k = tolower((unsigned char)*p);
            if (EQ(p, "qn"))
                ui = 2;
            else if (EQ(p, "qb") || EQ(p, "passive"))
                ui = 3;
            else if (k == 'l') {
                if (++i >= g_argc)
                    return 1639;
                log = g_argv[i];
            } else if (k == 'i' || k == 'x' || k == 'f') {
                mode = k;
                p++;
                if (k == 'f')
                    p += strspn(p, "pocedamusvPOCEDAMUSV");
                if (!*p) {
                    if (++i >= g_argc)
                        return 1639;
                    p = g_argv[i];
                }
                path = p;
            } else
                return 1639;
        } else {
            const char *eq = strchr(p, '=');
            if (!eq)
                return 1639;
            int len = snprintf(args + n, sizeof args - n, "%.*s=\"%s\" ", (int)(eq - p), p, eq + 1);
            if (len < 0 || (size_t)len >= sizeof args - n)
                return 1639;
            n += len;
        }
    }
    return mode ? install(c, path, args, mode, log, ui) : 1639;
}
F(MsiSetInternalUI) {
    u32 level = U32(0);
    if (arg(c, 1))
        *P(u64, 1) = 0;
    return level ? atomic_exchange(&ui_level, level) : atomic_load(&ui_level);
}
AW(MsiInstallProduct) {
    SARG(path, 0, 2048);
    SARG(args, 1, 16384);
    return install(c, path, args, 'i', NULL, atomic_load(&ui_level));
}
AW(MsiVerifyPackage) {
    SARG(path, 0, 2048);
    MHandle *h = NULL;
    u32 e = ms_open(path, DB, &h);
    if (h)
        obj_put(&h->obj);
    return e;
}
static u32 open_package(Cpu *c, bool w, int k, bool product) {
    SARG(path, 0, 2048);
    MHandle *h = NULL;
    char *old = product ? product_path(path) : NULL;
    if (product && !old)
        return 1605;
    u32 e = ms_open(old ? old : path, SESSION, &h);
    free(old);
    if (e)
        return e;
    Session *s = session(c, h);
    if (!s) {
        obj_put(&h->obj);
        return 8;
    }
    return ms_publish(h, P(u32, k));
}
AW(MsiOpenPackage) { return open_package(c, w, 1, false); }
AW(MsiOpenPackageEx) { return open_package(c, w, 2, false); }
AW(MsiOpenProduct) { return open_package(c, w, 1, true); }
// Machine products, network/file sources only. Keep the list with the shared MSI index.
AW(MsiSourceListAddSourceEx) {
    SARG(code, 0, 128);
    SARG(source, 4, 4096);
    if (!guid(code) || arg(c, 1) || U32(2) != 4 || U32(3) != 1 || !source || !*source) return 87;
    char *cache = product_path(code);
    if (!cache) return 1605;
    free(cache);
    char path[256], value[16], dir[4096];
    size_t len = strlen(source);
    if (len + 2 > sizeof dir) return 87;
    memcpy(dir, source, len);
    if (dir[len - 1] != '\\') dir[len++] = '\\';
    dir[len] = 0;
    snprintf(path, sizeof path, "2 " PRODUCTS "%s\\SourceList\\Net", code);
    u32 index = 1;
    for (; index <= 1024; ++index) {
        snprintf(value, sizeof value, "%u", index);
        char *old = reg_text_view(path, value, VIEW64);
        if (!old) break;
        bool same = EQ(old, dir);
        free(old);
        if (same) return 0;
    }
    if (index > 1024) return 8;
    if (U32(5) && U32(5) < index) return 50;
    u64 key = 0;
    u32 err = ADV("RegCreateKeyExA", 0x80000002u, (u64)(path + 2), 0, 0, 0, 0x2001f | VIEW64, 0, (u64)&key, 0);
    if (err) return err;
    err = ADV("RegSetValueExA", key, (u64)value, 0, 1, (u64)dir, len + 1);
    ADV("RegCloseKey", key);
    return err;
}
AW(MsiQueryProductState) {
    SARG(code, 0, 128);
    if (!guid(code))
        return (u64)-2;
    char *v = product_path(code);
    if (!v)
        return (u64)-1;
    free(v);
    return 5;
}
// Only machine registrations are published by publish(). Never expose
// them as per-user registrations or infer installed state from a GUID alone.
AW(MsiEnumRelatedProducts) {
    SARG(upgrade, 0, 128);
    if (!guid(upgrade) || U32(1) || !arg(c,3))
        return 87;
    char *codes=reg_text("2 " MSI_INDEX "Upgrades",upgrade), *cursor=codes;
    u32 index=U32(2), result=259;
    while (cursor && *cursor) {
        char *code=strsep(&cursor,";");
        char *cache=product_path(code);
        if (!cache) continue;
        free(cache);
        if (index) { index--; continue; }
        str_put(arg(c,3),39,code,w);
        result=0;
        break;
    }
    free(codes);
    return result;
}
static u32 product_info(const char *code,const char *name,bool w,u64 dst,u32 *size) {
    if (!name || !*name || !guid(code) || (dst && !size))
        return 87;
    char *path=product_path(code);
    if (!path) return 1605;
    const char *key=EQ(name,"InstalledProductName") || EQ(name,"ProductName") ? "DisplayName" :
                    EQ(name,"VersionString") ? "DisplayVersion" : name;
    char *value=EQ(name,"LocalPackage") ? path : EQ(name,"State") ? strdup("5") : product_text(code,key);
    u32 result=!value ? 1608 : size ? ms_output(value,w,dst,size) : 0;
    if (value!=path) free(value);
    free(path);
    return result;
}
AW(MsiGetProductInfo) {
    SARG(code,0,128);
    SARG(name,1,128);
    return product_info(code,name,w,arg(c,2),P(u32,3));
}
AW(MsiGetProductInfoEx) {
    SARG(code,0,128);
    SARG(name,3,128);
    u32 context=U32(2);
    if (!guid(code) || !name || !*name || (arg(c,4) && !arg(c,5))) return 87;
    if (context==1 || context==2) return 1605;
    if (context!=4 || arg(c,1)) return 87;
    return product_info(code,name,w,arg(c,4),P(u32,5));
}
AW(MsiReinstallProduct) {
    SARG(code, 0, 128);
    return install(c, code, NULL, 'f', NULL, atomic_load(&ui_level));
}
AW(MsiConfigureProduct) {
    SARG(code, 0, 128);
    return install(c, code, NULL, U32(2) == 2 ? 'x' : 'i', NULL, atomic_load(&ui_level));
}
AW(MsiConfigureProductEx) {
    SARG(code, 0, 128);
    SARG(args, 3, 16384);
    return install(c, code, args, U32(2) == 2 ? 'x' : 'i', NULL, atomic_load(&ui_level));
}
#define SESSION_GET                                                                                                  \
    GET(SESSION);                                                                                                    \
    Session *s = session(c, h);                                                                                      \
    if (!s)                                                                                                          \
        return 8;                                                                                                    \
    s->cpu = c;                                                                                                      \
    s->handle = U32(0)
#define NAME                                                                                                         \
    SESSION_GET;                                                                                                     \
    SARG(name, 1, 2048);                                                                                             \
    if (!name)                                                                                                       \
    return 87
AW(MsiGetProperty) {
    NAME;
    if (s->mode>=17 && !EQ(name,"CustomActionData") && !EQ(name,"ProductCode") && !EQ(name,"UserSID"))
        return ms_output("",w,arg(c,2),P(u32,3));
    return ms_output(prop(s, name), w, arg(c, 2), P(u32, 3));
}
AW(MsiSetProperty) {
    NAME;
    SARG(v, 2, 16384);
    set(s, name, v);
    return s->failed ? 8 : 0;
}
AW(MsiSetTargetPath) {
    NAME;
    SARG(v, 2, 2048);
    if (!v)
        return 87;
    set(s, name, v);
    return s->failed ? 8 : 0;
}
AW(MsiGetTargetPath) {
    NAME;
    const char *v = dir(s, name, false, 0);
    return s->failed ? 267 : ms_output(v, w, arg(c, 2), P(u32, 3));
}
AW(MsiGetSourcePath) {
    NAME;
    const char *v = dir(s, name, true, 0);
    return s->failed ? 267 : ms_output(v, w, arg(c, 2), P(u32, 3));
}
AW(MsiEvaluateCondition) {
    SESSION_GET;
    SARG(v, 1, 16384);
    return ms_condition(v, resolve, s);
}
AW(MsiDoAction) {
    NAME;
    if (EQ(name, "INSTALL"))
        return run_sequence(s);
    u32 e = run_action(s, name);
    if (e || EQ(name, "InstallFinalize"))
        finish(s, e != 0);
    return e;
}
AW(MsiFormatRecord) {
    HOLD(r, U32(1), RECORD);
    if (!r)
        return 6;
    HOLD(h, U32(0), SESSION);
    if (!h && U32(0))
        return 6;
    MDatabase tmp = {0};
    Session local = {.db = &tmp};
    Session *s = h ? session(c, h) : &local;
    if (!s)
        return 8;
    const char *v = format(s, NZ(r->rec.f[0].s), &r->rec);
    u32 e = s->failed ? 1603 : ms_output(v, w, arg(c, 2), P(u32, 3));
    ms_clear(&tmp);
    return e;
}
F(MsiSetInstallLevel) {
    SESSION_GET;
    set(s, "INSTALLLEVEL", join(s, "%u", U32(1)));
    return 0;
}
static u32 state(Cpu *c, bool w, bool comp, bool write) {
    NAME;
    MTable *t = ms_table(s->db, comp ? "Component" : "Feature");
    if (lookup(t, name) < 0)
        return comp ? 1607 : 1606;
    if (write) {
        set(s, join(s, "%c%s", comp ? '$' : '&', name), join(s, "%d", I32(2)));
        return 0;
    }
    if (!arg(c, 2) || !arg(c, 3))
        return 87;
    *P(u32, 2) = *prop(s, "Installed") ? 3 : 2;
    *P(u32, 3) = !s->remove && (comp ? component(s, name) : feature(s, name)) ? 3 : 2;
    return 0;
}
AW(MsiSetComponentState) { return state(c, w, true, true); }
AW(MsiGetComponentState) { return state(c, w, true, false); }
AW(MsiSetFeatureState) { return state(c, w, false, true); }
AW(MsiGetFeatureState) { return state(c, w, false, false); }
AW(MsiGetProductProperty) { return g_MsiGetProperty(c, w); }
AW(MsiQueryFeatureState) {
    SARG(code, 0, 128);
    SARG(name, 1, 256);
    if (!guid(code) || !name)
        return (u64)-2;
    char key[256], value[300];
    u32 state = 0, size = 4;
    snprintf(key, sizeof key, ARP "%s", code);
    snprintf(value, sizeof value, "Feature.%s", name);
    return ADV("RegGetValueA", 0x80000002, (u64)key, (u64)value, 16 | (product_view(code) << 8), 0, (u64)&state, (u64)&size) ? (u64)-1 : state;
}
u64 ms_get_mode(u32 handle,u32 mode) {
    HOLD(h,handle,SESSION);
    Session *s=h?h->pkg->session:NULL;
    if (mode<17 || mode>19) log_api("MSI: MsiGetMode %u",mode);
    return s && mode>=17 && mode<=19 && (u32)s->mode==mode;
}
AW(MsiDatabaseApplyTransform) {
    GET(DB);
    SARG(path,1,2048);
    if (!path) return 87;
    MDatabase tmp={0};
    MBlob b=ms_file(&tmp,path);
    bool ok=ms_transform(&h->pkg->mem,b,U32(2));
    ms_clear(&tmp);
    if (!ok) log_api("MSI: transform %s (1624)",path);
    return ok?0:1624;
}
static const Api installer_api[] = {
    MS2(MsiDatabaseApplyTransform)
    MS2(MsiSourceListAddSourceEx)
    MS2(MsiEnableLog) MS2(MsiGetProductProperty) MS2(MsiQueryFeatureState) MS(MsiSetInternalUI) MS2(MsiInstallProduct)
        MS2(MsiVerifyPackage) MS2(MsiOpenPackage) MS2(MsiOpenPackageEx) MS2(MsiOpenProduct) MS2(MsiQueryProductState)
            MS2(MsiGetProductInfo) MS2(MsiGetProductInfoEx) MS2(MsiEnumRelatedProducts) MS2(MsiReinstallProduct) MS2(MsiConfigureProduct) MS2(MsiConfigureProductEx)
                MS2(MsiGetProperty) MS2(MsiSetProperty) MS2(MsiSetTargetPath) MS2(MsiGetTargetPath)
                    MS2(MsiGetSourcePath) MS2(MsiEvaluateCondition) MS2(MsiDoAction) MS2(MsiFormatRecord)
                        MS(MsiSetInstallLevel) MS2(MsiSetComponentState) MS2(MsiGetComponentState)
                            MS2(MsiSetFeatureState) MS2(MsiGetFeatureState){0}};
JOIN(installer_api)
