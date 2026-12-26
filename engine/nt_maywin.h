// Bản tương thích mà Win32 trả cho EXE.
#pragma once
static WindowsVersion reported_version = {6, 2, 9200};
extern const u8 *exe_manifest(u32 *);
extern bool embedded_x64(const char *);
extern bool system_builtin(const char *);
extern int wow_load(const char *, Module *, u32 *) __attribute__((weak));

static void read_compatibility(void) {
    u32 size = 0;
    const u8 *bytes = exe_manifest(&size);
    if (!bytes || size < 4 || size > (1u << 20)) return;
    char *xml = malloc(size + 1);
    if (!xml) return;
    bool wide = bytes[1] == 0 || (bytes[0] == 0xff && bytes[1] == 0xfe);
    u32 n = wide ? size / 2 : size;
    for (u32 i = 0; i < n; i++) xml[i] = bytes[i * (wide ? 2 : 1)];
    xml[n] = 0;
    for (char *p = xml; (p = strchr(p, '<')); ) {
        if (!strncmp(p, "<!--", 4)) {
            p = strstr(p + 4, "-->");
            if (!p) break;
            p += 3;
            continue;
        }
        char *end = strchr(++p, '>');
        if (!end) break;
        *end = 0;
        char *name = p + strcspn(p, " \t\r\n");
        char *prefix = memchr(p, ':', name - p);
        if (prefix) p = prefix + 1;
        if (name - p == 11 && !strncmp(p, "supportedOS", 11)) {
            char *id = name;
            while ((id = strstr(id, "Id")) && !strchr(" \t\r\n", id[-1])) id += 2;
            if (id) {
                id += 2;
                id += strspn(id, " \t\r\n");
                if (*id == '=') {
                    id++;
                    id += strspn(id, " \t\r\n");
                    if ((*id == '"' || *id == '\'') && strlen(id) >= 40 && id[39] == *id) {
                        if (!strncasecmp(id+1, "{8e0f7a12-bfb3-4fe8-b9a5-48fd50a15a9a}", 38)) {
                            reported_version = native_version;
                            break;
                        }
                        if (!strncasecmp(id+1, "{1f676c76-80e1-4239-95bb-83d0f6d0da78}", 38))
                            reported_version = (WindowsVersion){6, 3, 9600};
                    }
                }
            }
        }
        p = end + 1;
    }
    free(xml);
}
static WindowsVersion win32_version(void) {
    static pthread_once_t once = PTHREAD_ONCE_INIT;
    pthread_once(&once, read_compatibility);
    return reported_version;
}
