// Nạp EXE và DLL x64, nối hàm nhập, TLS tĩnh, DllMain, tài nguyên, và các hàm LoadLibrary, GetProcAddress...
//
//   Mọi địa chỉ tương đối (RVA) đọc từ tệp đều đi qua at_rva hoặc str_rva: tệp hỏng cho lỗi 193, không làm sập engine.
//   Những gì cần sau lúc nạp (bảng section, thư mục dữ liệu) được chép riêng vào Image, vì có chương trình xóa header của chính nó.
//   DLL tích hợp có một ảnh PE thật trong bộ nhớ: cửa vào từng hàm nằm trong .text, bảng xuất nằm trong .rdata.
#define _GNU_SOURCE
#include "nt_ext.h"
#include "nt_ldr.h"
#include "nt_winver.h"
#ifdef __ANDROID__
#include <android/log.h>
#endif
extern bool path_host_read(const char *, char *, size_t);
#include "nt_thieu.h"
#define set_err(c, e) api_set_error((c), (e))
#include "bo_nho.h"
#include "jit_cache.h"
#include "smc.h"
#include "danhdau.h"
#include <ctype.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "pe_input.h"
#include "pe_loader_args.h"

#ifndef MAP_FIXED_NOREPLACE
#define MAP_FIXED_NOREPLACE 0x100000
#endif
u64 native_stub(const char *dll, const char *name, ApiFn fn); // run.c
void pe_start(const char *host_exe, bool check_only);
extern u64 peb_address;

Module *modules, *main_module;
char *cmdline_utf8;
int g_argc;
char **g_argv;

extern bool wow_on __attribute__((weak)); // decode.c: tiến trình đang chạy EXE 32 bit
#define WOW_ON __builtin_expect(&wow_on && wow_on, 0)
typedef struct Search Search;
typedef struct { u32 rva, size; } Dir;
typedef struct { u32 va, size, flags; } Sec;
typedef struct {
    u32 np, nr, *points, *ranges;
    u64 key, pages[];
} Marks;
static pthread_mutex_t mark_mu = PTHREAD_MUTEX_INITIALIZER;
typedef struct Image {
    Module m;                                 // phải đứng đầu
    bool retain_until_detach;
    bool is_dll, unresolved;
    Marks *marks;
    u64 *sealed; // 0 chưa băm, UINT64_MAX đã đổi quyền
    bool unknown_prot;
    Dir dir[16]; Sec *sec; int sec_n; u16 *pg; // pg: quyền từng trang sau khi chương trình gọi VirtualProtect, 0 là theo section
    u32 stamp; u64 stack; u16 subsystem, sub_major, sub_minor;
    u8 *tls_init; u64 tls_bytes, tls_zero, tls_callbacks; int tls_index;
    bool started, quiet, exe, data, linked;   // quiet: DisableThreadLibraryCalls. data: chỉ nạp để đọc tài nguyên
    struct Image *next_init, *next_made;      // thứ tự khởi tạo; các ảnh tích hợp đã dựng
    const char *key;                          // DLL tích hợp: các tên trong bảng API, cách nhau bằng dấu cách
    Module **deps; int dep_n;                 // DLL mà bảng nhập cần, mỗi cái một lượt giữ
    dev_t dev; ino_t ino;
    u8 *ldr;
    Dir guest_exports;                        // tiến trình 32 bit: bảng xuất mà chương trình thấy (cửa 32 bit)
    struct Image *next_pending; u32 seq; bool pending, noticed, side; // side: comctl32 bản 6 trong WinSxS. nạp vì một hàm chuyển tiếp, chờ gọi DllMain
} Image;
static u8 *vg_module_space(u64 size);
static Image *init_first;                     // theo đúng thứ tự DllMain đã được gọi
static pthread_mutex_t load_lock;
#define IMG(mod) ((Image *)(mod))
enum { PINNED = 1 << 29 };                    // lượt giữ của DLL không bao giờ được gỡ
static u32 rd32(const void *p) { u32 v; memcpy(&v, p, 4); return v; }
static u16 rd16(const void *p) { u16 v; memcpy(&v, p, 2); return v; }
static u64 rd64(const void *p) { u64 v; memcpy(&v, p, 8); return v; }
static void wr16(void *p, u16 v) { memcpy(p, &v, 2); }
static void wr32(void *p, u32 v) { memcpy(p, &v, 4); }
static void wr64(void *p, u64 v) { memcpy(p, &v, 8); }

// n byte ở RVA này, NULL nếu ra ngoài ảnh
static u8 *at_rva(const Module *m, u64 rva, u64 n) { return rva < m->size && n <= m->size - rva ? (u8 *)m->base + rva : NULL; }
static const char *str_rva(const Module *m, u64 rva) { // chuỗi phải kết thúc trong ảnh
    const char *s = (const char *)at_rva(m, rva, 1);
    u64 left = s ? m->size - rva : 0;
    return s && memchr(s, 0, left < 4096 ? left : 4096) ? s : NULL;
}
static bool in_image(const Module *m, u64 at, u64 n) { return at >= m->base && at_rva(m, at - m->base, n); }

// ======== bảng API ========

#define W __attribute__((weak))
extern const Api api_dxgi[] W, api_dll[] W, api_d3d11[] W, api_d3d9[] W, api_d3d12[] W, api_d3dc[] W, api_dinput[] W, api_xaudio[] W, api_gl[] W, api_mf[] W, api_d2d[] W, api_dwrite[] W, api_wic[] W, api_gdiplus[] W, api_d3dx[] W, api_d3d8[] W, api_ddraw[] W, api_nhan[] W, api_cuaso[] W, api_nhan2[] W, api_cuaso2[] W, api_mang2[] W, api_media2[] W, api_msvcp[] W, api_omp[] W, api_dstorage[] W, api_xml[] W, api_rt[] W, api_misc6[] W, api_misc7[] W, api_avi[] W;
#undef W // lớp Direct3D: bỏ tệp nào thì thiếu DLL đó
static const Api *const tables[] = { api_loader, api_core, api_proc, api_thread, api_seh, api_crt, api_snd, api_gui, api_com, api_net, api_vk, api_dxgi, api_d3d11, api_d3d9, api_d3d12, api_d3dc,
    api_dinput, api_xaudio, api_gl, api_mf, api_d2d, api_dwrite, api_wic, api_gdiplus, api_d3dx, api_d3d8, api_ddraw, api_nhan, api_cuaso, api_nhan2, api_cuaso2, api_mang2, api_media2, api_msvcp, api_omp, api_dstorage, api_xml, api_rt, api_misc6, api_misc7, api_avi, api_dll };
enum { TABLES = sizeof tables / sizeof *tables };
typedef struct { const Api *a; u32 number, h; _Atomic u64 at; } Slot; // number: số của cửa API trong run.c. h: băm đủ 32 bit, để khỏi so chuỗi khi khác
// Đoạn liền nhau cùng một DLL trong các bảng: dựng ảnh hay dò tên DLL chỉ duyệt vài trăm đoạn này, không phải hàng vạn hàm
typedef struct { const char *dll; const Api *a; u32 n, dn; } Run;
static Run *runs; static u32 run_n;
static Slot *slots;
static u32 slot_mask;
static u32 hash_dll(const char *dll, size_t dn) { u32 h = 2166136261u; while (dn--) h = (h ^ (u8)*dll++) * 16777619u; return (h ^ '!') * 16777619u; }
static u32 hash_more(u32 h, const char *n) { for (; *n; n++) h = (h ^ (u8)*n) * 16777619u; return h ^ h >> 15; }
static Slot *slot_find(const char *dll, size_t dn, const char *name) {
    const u32 full = hash_more(hash_dll(dll, dn), name);
    for (u32 h = full; slots[h & slot_mask].a; h++) { if (slots[h & slot_mask].h != full) continue; const Api *a = slots[h & slot_mask].a; if (!strcmp(a->name, name) && !strncmp(a->dll, dll, dn) && !a->dll[dn]) return &slots[h & slot_mask]; }
    return NULL;
}
// Tên khác của cùng một hàm, như chính Windows xuất: _o_X của ucrtbase là X, Zw là Nt, setupapi nhắc lại CM_ của cfgmgr32, ncrypt nhắc lại BCrypt, ntdll có một phần CRT
static Slot *slot_named(const char *dll, size_t dn, const char *name) {
    Slot *s = slot_find(dll, dn, name);
    if (s) return s;
#define IS(x) (dn == sizeof(x) - 1 && !memcmp(dll, x, dn))
    if (!strncmp(name, "_o_", 3)) return IS("crt") ? slot_find("crt", 3, name + 3) : NULL;
    if (IS("ntdll")) {
        char t[128];
        if (name[0] == 'Z' && name[1] == 'w' && strlen(name) < sizeof t) { strcpy(t, name); t[0] = 'N'; t[1] = 't'; return slot_find(dll, dn, t); }
        return name[0] == '_' || (name[0] >= 'a' && name[0] <= 'z') ? slot_find("crt", 3, name) : NULL;
    }
    if (IS("setupapi") && !strncmp(name, "CM_", 3)) return slot_find("cfgmgr32", 8, name);
    if (IS("ncrypt") && !strncmp(name, "BCrypt", 6)) return slot_find("bcrypt", 6, name);
#undef IS
    return NULL;
}
static int add_aliases(const char **out, int n, int max);
static void index_tables(void);
static pthread_once_t index_once = PTHREAD_ONCE_INIT;
int api_dlls(const char **out, int max) { // tên các DLL có trong bảng, không lặp
    pthread_once(&index_once, index_tables); // ổ C ghi tệp DLL (stubs_make) trước khi pe_start lập bảng
    int n = 0;
    for (u32 k = 0; k < run_n; k++) {
        const char *last = runs[k].dll; int i = 0; while (i < n && strcmp(out[i], last)) i++;
        if (i == n && n < max) out[n++] = last;
    }
    return add_aliases(out, n, max);
}
static void index_tables(void) {
    // Export the parser in every profile. VIGIL_HID_REPORTS controls which
    // devices offer descriptors, never the ABI of the system hid.dll.
    u32 n = 0, cap = 1024;
    u32 rc = 0; const char *was = NULL;
    for (int k = 0; k < TABLES; k++) { was = NULL; for (const Api *a = tables[k]; a && a->name; a++, n++) { // a->dll trỏ cùng một hằng chuỗi thì chắc chắn cùng DLL; khác con trỏ mới phải so chữ
        if (a->dll != was && (!was || strcmp(a->dll, was))) {
            if (run_n == rc && !(runs = realloc(runs, (rc = rc * 2 + 512) * sizeof *runs))) die("hết bộ nhớ");
            runs[run_n++] = (Run){ a->dll, a, 0, (u32)strlen(a->dll) };
        }
        was = a->dll; runs[run_n - 1].n++; } }
    while (cap < n * 2) cap *= 2;
    slots = calloc(cap, sizeof(*slots)); slot_mask = cap - 1;
    if (!slots) die("hết bộ nhớ");
    for (u32 k = 0; k < run_n; k++) { const Run *r = &runs[k]; const u32 hd = hash_dll(r->dll, r->dn);
        for (const Api *a = r->a, *end = a + r->n; a < end; a++) {
            const u32 full = hash_more(hd, a->name); u32 h = full; bool dup = false;
            for (; slots[h & slot_mask].a && !dup; h++) { const Slot *s = &slots[h & slot_mask]; dup = s->h == full && !strcmp(s->a->name, a->name) && !strcmp(s->a->dll, a->dll); }
            if (!dup) { slots[h & slot_mask].a = a; slots[h & slot_mask].h = full; } // bảng đứng trước thắng
        } }
}

// ======== tên module ========

static void base_name(const char *s, char *out, size_t cap) { // bỏ thư mục, viết thường, thêm .dll nếu thiếu đuôi
    for (const char *p = s; *p; p++) if (*p == '\\' || *p == '/' || (*p == ':' && p == s + 1)) s = p + 1;
    size_t n = 0;
    for (; s[n] && n + 5 < cap; n++) out[n] = (char)tolower((u8)s[n]);
    out[n] = 0;
    if (n && out[n - 1] == '.') { while (n && out[n - 1] == '.') out[--n] = 0; } // "ten." nghĩa là không có đuôi
    else if (!strchr(out, '.')) strcat(out, ".dll");
}
static bool starts(const char *s, const char *p) { return !strncmp(s, p, strlen(p)); }
static bool has_word(const char *list, const char *w) { // w là một từ trong danh sách cách nhau bằng dấu cách
    size_t n = strlen(w);
    if (!n) return false; // LoadLibrary(".dll") hay "thư mục\\": từ rỗng làm vòng lặp đứng mãi
    for (const char *p = list; (p = strstr(p, w)); p += n) if ((p == list || p[-1] == ' ') && (p[n] == ' ' || !p[n])) return true;
    return false;
}

// API set: tên hợp đồng -> DLL chủ. Số cuối cùng của tên không tính, như bộ nạp của Windows. Danh sách theo Windows 11.
typedef struct { const char *host, *sets; } ApiSet;
static const ApiSet api_sets[] = { // bỏ "api-ms-win-"; số sau cùng là bản cao nhất của hợp đồng
    // Windows downlevel API sets. The host can differ even within one family.
    { "kernelbase", "downlevel-advapi32-l1-1 downlevel-kernel32-l1-1 downlevel-normaliz-l1-1 downlevel-shlwapi-l1-1 downlevel-user32-l1-1 downlevel-version-l1-1" },
    { "sechost", "downlevel-advapi32-l2-1" }, { "ntmarta", "downlevel-advapi32-l3-1" },
    { "advapi32", "downlevel-advapi32-l4-1" }, { "kernel32", "downlevel-kernel32-l2-1" },
    { "combase", "downlevel-ole32-l1-1" }, { "shcore", "downlevel-shell32-l1-1 downlevel-shlwapi-l2-1" },
    { "ucrtbase", "crt-conio-l1-1 crt-convert-l1-1 crt-environment-l1-1 crt-filesystem-l1-1 crt-heap-l1-1 crt-locale-l1-1 crt-math-l1-1 crt-multibyte-l1-1 crt-private-l1-1 crt-process-l1-1 crt-runtime-l1-1 crt-stdio-l1-1 crt-string-l1-1 crt-time-l1-1 crt-utility-l1-1" },
    { "kernelbase", "core-appcompat-l1-1 core-appinit-l1-1 core-comm-l1-1 core-console-l1-2 core-console-l2-2 core-console-l3-2 core-datetime-l1-1 core-debug-l1-1 core-delayload-l1-1 core-enclave-l1-1 core-errorhandling-l1-1 core-fibers-l1-1 core-fibers-l2-1 "
        "core-file-fromapp-l1-1 core-file-l1-2 core-file-l2-1 core-handle-l1-1 core-heap-l1-2 core-heap-l2-1 core-interlocked-l1-2 core-io-l1-1 core-job-l1-1 core-kernel32-legacy-l1-1 core-kernel32-private-l1-1 core-largeinteger-l1-1 core-libraryloader-l1-2 core-libraryloader-l2-1 "
        "core-localization-l1-2 core-localization-l2-1 core-localization-obsolete-l1-3 core-memory-l1-1 core-misc-l1-1 core-namedpipe-l1-2 core-namespace-l1-1 core-normalization-l1-1 core-path-l1-1 core-processenvironment-l1-2 core-processsecurity-l1-1 core-processsnapshot-l1-1 "
        "core-processtopology-l1-2 core-profile-l1-1 core-psapi-ansi-l1-1 core-psapi-l1-1 core-psapi-obsolete-l1-1 core-quirks-l1-1 core-realtime-l1-1 core-registry-l1-1 core-registry-private-l1-1 core-shlwapi-legacy-l1-1 core-shlwapi-obsolete-l1-2 "
        "core-sidebyside-l1-1 core-slapi-l1-1 core-string-l1-1 core-string-l2-1 core-stringansi-l1-1 core-stringloader-l1-1 core-synch-l1-2 core-sysinfo-l1-2 core-systemtopology-l1-1 core-threadpool-l1-2 core-threadpool-legacy-l1-1 core-threadpool-private-l1-1 core-timezone-l1-1 core-url-l1-1 "
        "core-heap-obsolete-l1-1 core-version-l1-1 core-versionansi-l1-1 core-windowsceip-l1-1 core-windowserrorreporting-l1-1 core-wow64-l1-1 core-xstate-l2-1 eventing-classicprovider-l1-1 eventing-provider-l1-1 security-base-l1-2 security-appcontainer-l1-1 appmodel-identity-l1-2 gaming-deviceinformation-l1-1" },
    { "kernel32", "core-atoms-l1-1 core-calendar-l1-1 core-console-ansi-l2-1 core-file-ansi-l1-1 core-file-ansi-l2-1 core-firmware-l1-1 core-job-l2-1 core-kernel32-legacy-ansi-l1-1 core-localization-ansi-l1-1 core-namedpipe-ansi-l1-1 core-namespace-ansi-l1-1 "
        "core-privateprofile-l1-1 core-processenvironment-ansi-l1-1 core-processtopology-obsolete-l1-1 core-sidebyside-ansi-l1-1 core-string-obsolete-l1-1 core-synch-ansi-l1-1 core-toolhelp-l1-1 core-processthreads-l1-1 core-util-l1-1 mm-time-l1-1" },
    { "ntdll", "core-apiquery-l1-1 core-crt-l1-1 core-rtlsupport-l1-2 core-xstate-l1-1" },
    { "combase", "core-com-l1-1 core-com-midlproxystub-l1-1 core-com-private-l1-3 core-marshal-l1-1 core-winrt-l1-1 core-winrt-error-l1-1 core-winrt-errorprivate-l1-1 core-winrt-registration-l1-1 core-winrt-roparameterizediid-l1-1 core-winrt-string-l1-1" },
    { "ole32", "core-com-l2-1" }, { "wintypes", "core-winrt-robuffer-l1-1 ro-typeresolution-l1-1" },
    { "advapi32", "core-registry-l2-2 core-shutdown-l1-1 eventing-legacy-l1-1 security-systemfunctions-l1-1" },
    { "sechost", "eventing-consumer-l1-1 eventing-controller-l1-1 security-lsalookup-l1-1 security-lsalookup-l2-1 security-lsalookup-ansi-l2-1 security-sddl-l1-1 security-sddl-ansi-l1-1 security-credentials-l1-1 security-credentials-l2-1 service-core-l1-1 service-management-l1-1 service-management-l2-1 service-winsvc-l1-2 service-private-l1-1" },
    { "ntmarta", "security-provider-l1-1 security-provider-ansi-l1-1" }, { "cryptsp", "security-cryptoapi-l1-1" },
    { "shlwapi", "core-registryuserspecific-l1-1" }, { "shcore", "core-featurestaging-l1-1 shcore-comhelpers-l1-1 shcore-obsolete-l1-1 shcore-path-l1-1 shcore-registry-l1-1 shcore-scaling-l1-1 shcore-stream-l1-1 shcore-stream-winrt-l1-1 shcore-sysinfo-l1-1 shcore-taskpool-l1-1 shcore-thread-l1-1 shcore-unicodeansi-l1-1" },
    { "user32", "ntuser-rectangle-l1-1 ntuser-sysparams-l1-1 rtcore-ntuser-private-l1-1 rtcore-ntuser-window-l1-1 rtcore-ntuser-syscolors-l1-1" },
    { "winmm", "mm-joystick-l1-1 mm-mci-l1-1 mm-misc-l2-1 mm-playsound-l1-1" }, { "winmmbase", "mm-misc-l1-1 mm-mme-l1-1" },
    { "kernel.appcore", "appmodel-runtime-l1-1" }, { "gamingtcui", "gaming-tcui-l1-1" }, { "gamemode", "gaming-expandedresources-l1-1" },
    { "cfgmgr32", "devices-config-l1-1 devices-query-l1-1 devices-swdevice-l1-1" }, { "powrprof", "power-base-l1-1 power-setting-l1-1" }, { "dbgcore", "core-debug-minidump-l1-1" }, { "shell32", "shell-shellfolders-l1-1 shell-changenotify-l1-1" },
};
// Compatibility is the release default.
static bool strict_dll;
static bool is_api_set(const char *n) { return starts(n, "api-") || starts(n, "ext-"); }
// n viết thường, có thể có đuôi .dll. NULL: Windows 10 không có hợp đồng này
static const char *api_set_host(const char *n) {
    char t[128];
    snprintf(t, sizeof(t), "%s", n);
    char *dot = strrchr(t, '.'); if (dot && !strcmp(dot, ".dll")) *dot = 0;
    char *last = strrchr(t, '-'), *minor;
    if (!last) return NULL;
    *last = 0;
    if (starts(t, "ext-ms-win-ntuser-") || starts(t, "ext-ms-win-rtcore-ntuser-")) return "user32";
    if (!strcmp(t, "ext-ms-win-kernel32-package-l1-1")) return "kernel.appcore";
    if ((starts(t, "ext-ms-win-gdi-") && !starts(t, "ext-ms-win-gdi-dc-")) || starts(t, "ext-ms-win-rtcore-gdi-")) return "gdi32";
    if (starts(t, "ext-ms-win-kernel32-")) return "kernel32";
    if (starts(t, "ext-ms-win-shell32-")) return "shell32";
    if (starts(t, "ext-ms-win-com-ole32-")) return "ole32";
    if (starts(t, "ext-ms-win-uxtheme-")) return "uxtheme";
    if (!starts(t, "api-ms-win-") || !(minor = strrchr(t, '-'))) return NULL;
    int want = atoi(minor + 1); size_t stem = (size_t)(minor + 1 - (t + 11));
    for (size_t k = 0; k < sizeof(api_sets) / sizeof(*api_sets); k++)
        for (const char *p = api_sets[k].sets; *p;) {
            size_t len = strcspn(p, " ");
            if (len > stem && !strncmp(p, t + 11, stem) && want >= 1 && want <= atoi(p + stem)) return api_sets[k].host;
            p += len; if (*p) p++;
        }
    return NULL;
}

// DLL tích hợp có tên khác, hoặc gộp hàm của nhiều bảng: tên tệp -> các tên trong bảng API
static const char *const alias[][2] = {
    { "kernelbase", "kernelbase kernel32 advapi32 shlwapi version ole32 shcore" }, { "kernel32", "kernel32 version" }, { "sechost", "advapi32" }, { "cryptbase", "advapi32" }, { "cryptsp", "advapi32" }, { "ntmarta", "advapi32" },
    { "msvcrt", "crt vcruntime140" }, { "ucrtbase", "crt vcruntime140" }, { "ucrtbased", "crt vcruntime140" }, { "msvcr120", "msvcr120 crt vcruntime140" }, { "msvcr110", "crt vcruntime140" }, { "msvcr100", "crt vcruntime140" }, { "msvcr90", "crt vcruntime140" }, { "msvcr80", "crt vcruntime140" },
    { "vcruntime140", "vcruntime140 vcruntime140_1 crt" }, { "vcruntime140_1", "vcruntime140_1 vcruntime140" }, { "combase", "combase ole32" }, { "ole32", "ole32 combase" }, { "wintypes", "wintypes combase" }, { "coml2", "ole32" }, { "rpcrt4", "rpcrt4" },
    { "gdi32full", "gdi32" }, { "win32u", "win32u" }, { "xinput1_3", "xinput1_4" }, { "xinput1_2", "xinput1_4" }, { "xinput1_1", "xinput1_4" }, { "sspicli", "secur32" }, { "shfolder", "shell32" }, { "normaliz", "kernel32" }, { "synchronization", "kernel32" },
    { "shcore", "shcore shlwapi shell32" }, { "windows.storage", "shell32" }, { "winmmbase", "winmm" }, { "comctl32", "comctl32v5 comctl32" }, { "comctl32v6", "comctl32" }, { "kernel.appcore", "kernel.appcore" }, { "msvcp_win", "msvcp140" }, { "schannel", "secur32" }, { "dbgcore", "dbgcore dbghelp" }, { "userenv", "userenv" }, { "cfgmgr32", "cfgmgr32" }, { "powrprof", "powrprof" }, { "avrt", "avrt" }, { "wsock32", "wsock32 ws2_32" },
    { "d3d10_1", "d3d10_1" }, { "dstoragecore", "dstorage" }, { "netutils", "netapi32" }, { "srvcli", "netapi32" }, { "wkscli", "netapi32" }, { "samcli", "netapi32" }, { "logoncli", "netapi32" }, { "devobj", "cfgmgr32 setupapi" },
};
static int add_aliases(const char **out, int n, int max) {
    for (size_t k = 0; k < sizeof alias / sizeof *alias && n < max; k++) {
        int i = 0;
        while (i < n && strcmp(out[i], alias[k][0])) i++;
        if (i == n) out[n++] = alias[k][0];
    }
    return n;
}
static const char *builtin_keys(const char *bare) { // NULL nếu engine không có DLL đó. bare: viết thường, không đuôi
    for (size_t k = 0; k < sizeof(alias) / sizeof(*alias); k++) if (!strcmp(alias[k][0], bare)) return alias[k][1];
    for (u32 k = 0; k < run_n; k++) if (!strcmp(runs[k].dll, bare)) return runs[k].dll;
    return NULL;
}

// DLL nào được lấy tệp đi kèm chương trình thay cho bản tích hợp. VIGIL_DLL="dxgi=n;d3d11=b;ten=tat":
// n là tệp của game trước, b là chỉ dùng bản tích hợp, tat là coi như không có.
enum { USE_FILE_FIRST, USE_BUILTIN, USE_NOTHING };
static int dll_policy(const char *bare) {
    static const char *env; static bool asked;
    if (!asked) { env = getenv("VIGIL_DLL"); asked = true; }
    size_t n = strlen(bare);
    for (const char *p = env; p && *p; p += strcspn(p, ";,"), p += *p != 0)
        if (!strncasecmp(p, bare, n) && p[n] == '=') return p[n + 1] == 'b' ? USE_BUILTIN : p[n + 1] == 't' ? USE_NOTHING : USE_FILE_FIRST;
    // KnownDLLs của Windows, và thư viện C: bản tích hợp chạy thẳng trên ARM64 và hiểu cách engine bắt ngoại lệ
    static const char known[] = "kernel32 ntdll kernelbase user32 gdi32 gdi32full win32u advapi32 sechost cryptbase cryptsp rpcrt4 ole32 oleaut32 combase shell32 shlwapi shcore ws2_32 msvcrt comdlg32 imm32 psapi normaliz setupapi cfgmgr32 bcryptprimitives ucrtbase "
        "vcruntime140 vcruntime140_1 msvcr120 msvcr110 msvcr100 msvcr90 msvcr80 ucrtbased";
    return has_word(known, bare) ? USE_BUILTIN : USE_FILE_FIRST;
}

static bool same_text(const char *a, const char *b) { return !strcasecmp(a, b); }
static bool has_dir(const char *s) { return strpbrk(s, "\\/") || (s[0] && s[1] == ':'); }
extern bool act_controls_v6(void) __attribute__((weak)); // nt_actctx.inc
extern bool act_dll_path(const char *file, char *out, size_t cap) __attribute__((weak));
extern bool act_enter_module(u64 base, const char *path) __attribute__((weak));
extern void act_leave_module(void) __attribute__((weak));
Module *module_find(const char *name) {
    char n[64], full[4096]; const char *host;
    if (!name || !*name) return NULL;
    base_name(name, n, sizeof(n));
    if (!*n) return NULL;
    if (is_api_set(n) && (host = api_set_host(n))) snprintf(n, sizeof(n), "%s.dll", host);
    const bool side = !strcmp(n, "comctl32.dll") && act_controls_v6 && act_controls_v6(); // hai bản comctl32 cùng tên: theo ngữ cảnh kích hoạt
    bool dir = has_dir(name) && path_full(name, full, sizeof(full));
    if (has_dir(name) && !dir) return NULL;
    if (dir) {
        const char *tail = strrchr(full, '\\');
        if (!strchr(tail ? tail : full, '.')) {
            if (strlen(full) > sizeof(full) - sizeof(".dll")) return NULL;
            strcat(full, ".dll");
        }
    }
    for (Module *m = atomic_load((Module *_Atomic *)&modules); m; m = m->next)
        if (!IMG(m)->data && !strcmp(m->name, n) && (dir ? same_text(m->path, full) : !m->builtin || IMG(m)->side == side)) return m;
    return NULL;
}
Module *module_at(u64 a) { // không khóa: nt_core gọi trong lúc giữ khóa của nó
    for (Module *m = atomic_load((Module *_Atomic *)&modules); m; m = m->next) if (a - m->base < m->size) return m;
    return NULL;
}
extern bool wow_file_mapped(dev_t dev, ino_t ino) __attribute__((weak));
bool pe_file_mapped(dev_t dev, ino_t ino);
bool pe_file_mapped(dev_t dev, ino_t ino) {
    if (!ino) return false;
    if (WOW_ON) return wow_file_mapped && wow_file_mapped(dev, ino);
    for (Module *m = atomic_load((Module *_Atomic *)&modules); m; m = m->next) if (IMG(m)->ino == ino && IMG(m)->dev == dev) return true;
    return false;
}
static Module *module_handle(u64 h) { Module *m = h ? module_at(h & ~3ull) : main_module; return m && m->base == (h ? h & ~3ull : m->base) ? m : NULL; }
// Resource-only mappings remain addressable by FindResource and FreeLibrary,
// but are absent from the Windows loader's executable module list.
static Module *loaded_module(Module *m) { return m && !IMG(m)->data ? m : NULL; }
u32 ldr_next_seq(void) { static _Atomic u32 n; return atomic_fetch_add(&n, 1); }
extern int wow_views(ModView *out, int max) __attribute__((weak));     // nt_wow_pe.c
extern bool wow_view_at(u64 at, ModView *out) __attribute__((weak));
static void view_of(Module *m, ModView *v) {
    *v = (ModView){ m->base, m->size, m->entry, IMG(m)->stamp, IMG(m)->seq, IMG(m)->exe || m->refs >= PINNED ? 0xffff : (u32)m->refs, m->builtin, IMG(m)->exe, "", "" };
    memcpy(v->name, m->name, sizeof v->name); memcpy(v->path, m->path, sizeof v->path);
}
static int by_seq(const void *a, const void *b) { const ModView *x = a, *y = b; return x->exe != y->exe ? (x->exe ? -1 : 1) : x->seq < y->seq ? -1 : x->seq > y->seq; }
int ldr_views(ModView **out) {
    int n = 0, cap = 0;
    *out = NULL;
    pthread_mutex_lock(&load_lock);
    for (Module *m = modules; m; m = m->next) cap++;
    if (WOW_ON && wow_views) cap += wow_views(NULL, 0);
    ModView *v = calloc((size_t)cap + 1, sizeof *v);
    if (v) {
        for (Module *m = modules; m && n < cap; m = m->next) if (!IMG(m)->data) view_of(m, &v[n++]);
        if (WOW_ON && wow_views) n += wow_views(v + n, cap - n);
        qsort(v, (size_t)n, sizeof *v, by_seq);
    }
    pthread_mutex_unlock(&load_lock);
    *out = v;
    return n;
}
bool ldr_view_at(u64 at, ModView *out) {
    pthread_mutex_lock(&load_lock);
    Module *m = module_at(at);
    if (m) view_of(m, out);
    bool ok = m || (WOW_ON && wow_view_at && wow_view_at(at, out));
    pthread_mutex_unlock(&load_lock);
    return ok;
}
const u8 *ldr_dir(u64 base, u64 size, int k, u32 *bytes) {
    const u8 *b = (const u8 *)base; u32 at, d[2];
    *bytes = 0;
    if (size < 0x200 || rd16(b) != 0x5a4d || (at = rd32(b + 0x3c)) > size - 0x108 || rd32(b + at) != 0x4550) return NULL;
    u32 first = rd16(b + at + 24) == 0x10b ? 96 : 112;
    if ((u32)k >= rd32(b + at + 24 + first - 4) || k > 15) return NULL;
    memcpy(d, b + at + 24 + first + 8 * k, 8);
    if (!d[0] || !d[1] || d[0] >= size || d[1] > size - d[0]) return NULL;
    *bytes = d[1];
    return b + d[0];
}
static void link_module(Module *m) {
    Module **p = &modules;
    while (*p) p = &(*p)->next;
    m->next = NULL;
    IMG(m)->seq = ldr_next_seq();
    atomic_store((Module *_Atomic *)p, m);
    IMG(m)->linked = true;
}

// ======== đọc PE ========

void *pe_dir(Module *m, int k, u32 *size) {
    if (!m || (u32)k >= 16) return NULL;
    Dir d = IMG(m)->dir[k]; void *p = d.rva && d.size ? at_rva(m, d.rva, d.size) : NULL;
    if (p && size) *size = d.size;
    return p;
}
// Quyền của một địa chỉ trong module: theo VirtualProtect nếu đã đổi, không thì theo bảng section. left: khoảng liền sau có cùng quyền (VirtualQuery)
static u32 image_prot(Image *im, const u16 *pg, u64 rva, u64 *end) {
    *end = rva + 0x1000;
    if (pg && pg[rva >> 12]) return pg[rva >> 12];
    for (int k = 0; k < im->sec_n; k++) {
        Sec s = im->sec[k]; u64 e = ((u64)s.va + s.size + 0xfff) & ~0xfffull;
        if (rva < s.va || rva >= e) continue;
        if (!pg) *end = e;
        return s.flags >> 29 & 1 ? s.flags >> 31 ? 0x40 : 0x20 : s.flags >> 31 ? 0x04 : 0x02;
    }
    return 0x02;
}
u32 module_prot(Module *m, u64 at, u64 *left) {
    u64 rva = (at - m->base) & ~0xfffull, end, e;
    u16 *pg = atomic_load((u16 *_Atomic *)&IMG(m)->pg);
    u32 prot = image_prot(IMG(m), pg, rva, &end);
    while (left && end < m->size && image_prot(IMG(m), pg, end, &e) == prot) end = e;
    if (left) *left = end - rva;
    return prot;
}
u32 pe_jit_prot(u64 at) {
    Module *m = module_at(at);
    if (!m) return UINT32_MAX;
    return IMG(m)->unknown_prot ? 0 : module_prot(m, at, NULL);
}
u64 *pe_jit_sealed(u64 at) { // giữ vm_mu, chỉ nhận quyền đã đặt thật bằng mprotect
    Module *m = module_at(at);
    if (!m || m->builtin || IMG(m)->unknown_prot || !IMG(m)->sealed) return NULL;
    u64 k = (at - m->base) >> 12;
    if (IMG(m)->pg[k] != 0x20 || IMG(m)->sealed[k] == UINT64_MAX) return NULL;
    return &IMG(m)->sealed[k];
}
void module_set_prot(Module *m, u64 at, u64 size, u32 prot) { // at, size tròn trang và nằm trong module
    u16 *pg = IMG(m)->pg, *none = NULL;
    if (!pg) { pg = calloc((m->size + 0xffff) >> 12, 2); if (!pg) { IMG(m)->unknown_prot = true; return; } if (!atomic_compare_exchange_strong((u16 *_Atomic *)&IMG(m)->pg, &none, pg)) { free(pg); pg = none; } }
    Image *im = IMG(m);
    if (!im->sealed && !m->builtin && prot == 0x20 && opt_on(OPT_CPU_PAGEHASH) && sysconf(_SC_PAGESIZE) == 4096)
        im->sealed = calloc((m->size + 4095) >> 12, sizeof *im->sealed);
    for (u64 k = (at - m->base) >> 12, n = k + (size >> 12); k < n; k++) {
        if (im->sealed && (pg[k] || prot != 0x20)) im->sealed[k] = UINT64_MAX;
        pg[k] = (u16)prot;
    }
}
int pe_subsystem(void) { return IMG(main_module)->subsystem; }

static Module *load(const char *name, const Search *s, u32 *err, int depth);
static u64 forwarded(Module *from, const char *text, int depth);
static void dep_add(Image *im, Module *x);
static void start_pending(void);
// Tra ngược trên chính bảng xuất đã dựng, kể cả số tự cấp.
const char *builtin_export_name(Module *m, u32 ordinal);
const char *builtin_export_name(Module *m, u32 ordinal) {
    u32 size;
    u8 *e = pe_dir(m, 0, &size);
    if (!e || size < 40) return NULL;
    u32 k = ordinal - rd32(e + 16), n = rd32(e + 24);
    if (k >= rd32(e + 20)) return NULL;
    u8 *names = at_rva(m, rd32(e + 32), (u64)n * 4);
    u8 *ords = at_rva(m, rd32(e + 36), (u64)n * 2);
    if (names && ords) for (u32 i = 0; i < n; i++)
        if (rd16(ords + 2ull * i) == k) return str_rva(m, rd32(names + 4ull * i));
    return NULL;
}

static u64 find_export(Module *m, const char *name, u32 ordinal, int hint, int depth) {
    u32 size; u8 *e = pe_dir(m, 0, &size);
    if (!e || size < 40) return 0;
    u32 first = rd32(e + 16), nf = rd32(e + 20), nn = rd32(e + 24), k = ordinal - first;
    u8 *fns = at_rva(m, rd32(e + 28), (u64)nf * 4);
    if (!fns) return 0;
    if (name) {
        u8 *names = at_rva(m, rd32(e + 32), (u64)nn * 4), *ords = at_rva(m, rd32(e + 36), (u64)nn * 2);
        const char *s; u32 lo = 0, hi = nn;
        if (!names || !ords || !nn) return 0;
        if (hint >= 0 && (u32)hint < nn && (s = str_rva(m, rd32(names + 4 * hint))) && !strcmp(s, name)) lo = (u32)hint;
        else {
            while (lo < hi) { // tên trong bảng xuất xếp theo thứ tự byte
                u32 mid = (lo + hi) / 2;
                if (!(s = str_rva(m, rd32(names + 4 * mid)))) return 0;
                if (strcmp(s, name) < 0) lo = mid + 1; else hi = mid;
            }
            if (lo == nn || !(s = str_rva(m, rd32(names + 4 * lo))) || strcmp(s, name)) return 0;
        }
        k = rd16(ords + 2 * lo);
    }
    if (k >= nf) return 0;
    u32 rva = rd32(fns + 4 * (u64)k), at = IMG(m)->dir[0].rva;
    if (!rva) return 0;
    if (rva - at >= size) return m->base + rva; // bảng xuất có thể bị thư viện móc hàm sửa cho trỏ ra ngoài ảnh
    const char *f = str_rva(m, rva); // nằm trong thư mục xuất: chuyển tiếp "DLL.Ten" hoặc "DLL.#so"
    return f ? forwarded(m, f, depth + 1) : 0;
}
static Image *pending_first; static int binding; // binding: đang nối bảng nhập, chưa được chạy mã của khách
// DLL đích của hàm chuyển tiếp thành phụ thuộc của DLL chuyển tiếp: gỡ cùng nó, và DllMain chạy trước khi hàm được gọi
static u64 forwarded(Module *from, const char *text, int depth) {
    char fwd[300]; u32 e = 0;
    if (depth > 16 || strlen(text) >= sizeof(fwd)) return 0;
    strcpy(fwd, text);
    char *dot = strrchr(fwd, '.');
    if (!dot || dot == fwd) return 0;
    *dot = 0;
    Module *t = module_find(fwd);
    if (!t && (t = load(fwd, NULL, &e, depth))) {
        Image *im = IMG(t);
        if (!im->started && !im->pending) { im->pending = true; im->next_pending = pending_first; pending_first = im; }
        if (from && !from->builtin) dep_add(IMG(from), t);
        if (!binding) start_pending();
    }
    return !t ? 0 : dot[1] == '#' ? find_export(t, NULL, (u32)atoi(dot + 2), -1, depth) : find_export(t, dot + 1, 0, -1, depth);
}

// Tìm đúng trong DLL được hỏi. Biến xuất của thư viện C nằm ngoài ảnh nên không có trong bảng xuất: tìm riêng.
u64 module_proc(Module *m, const char *name, u32 ordinal) {
    u64 v = find_export(m, name, ordinal, -1, 0);
    if (v || !name) return v;
    if (!m->builtin) {
        if (!IMG(m)->key) return 0;
        // Hai tên ABI cùng trỏ tới một biến trong ảnh C++ nhúng.
        if (!strcmp(name, "?_Raise_handler@std@@3P6AXAEBVexception@stdext@@@ZEA"))
            return find_export(m, "?_Raise_handler@std@@3P6AXAEBVexception@1@@ZEA", 0, -1, 0);
        return api_address(IMG(m)->key, name);
    }
    if (!strcmp(m->name, "msvcr120.dll") && name[0] == '?') {
        const char *lib = strstr(name, "@Concurrency@@") ? "concrt140" :
            !strncmp(name, "?__ExceptionPtr", 15) ? "vgcpp140" : NULL;
        if (lib && strlen(name) < 280) {
            char target[300];
            snprintf(target, sizeof target, "%s.%s", lib, name);
            v = forwarded(NULL, target, 1);
            if (v) return v;
        }
    }
    for (const char *k = IMG(m)->key; *k;) {
        size_t n = strcspn(k, " "); Slot *s = slot_find(k, n, name);
        if (s && !s->a->fn) return (u64)s->a->data;
        if (!s && !strict_dll && (s = slot_named(k, n, name))) return api_address(s->a->dll, s->a->name);
        k += n; if (*k) k++;
    }
    return 0;
}

// ======== DLL tích hợp ========

// Số thứ tự cố định của vài DLL cũ: có chương trình nhập theo số
typedef struct { const char *dll, *names; } OrdinalMap;
static const OrdinalMap wow_ordinals[] = {
#include "nt_wow_ord.h"
};
static const OrdinalMap x64_ordinals[] = {
#include "nt_x64_ord.h"
};
static const OrdinalMap ordinals[] = { // "số Tên", cách nhau bằng dấu cách
    { "wldap32", "10 ldap_abandon 11 ldap_add 12 ldap_get_optionW 13 ldap_unbind 14 ldap_set_optionW "
        "16 LdapGetLastError 17 cldap_open 18 LdapMapErrorToWin32 19 ldap_compare 20 ldap_delete "
        "21 ldap_result2error 22 ldap_err2string 23 ldap_modify 24 ldap_modrdn 25 ldap_open "
        "26 ldap_first_entry 27 ldap_next_entry 28 cldap_openW 29 LdapUTF8ToUnicode 30 ldap_get_dn "
        "31 ldap_dn2ufn 32 ldap_first_attribute 33 ldap_next_attribute 34 ldap_get_values 35 ldap_get_values_len "
        "36 ldap_count_entries 37 ldap_count_values 38 ldap_value_free 39 ldap_explode_dn 40 ldap_result "
        "41 ldap_msgfree 42 ldap_addW 43 ldap_search 44 ldap_add_s 45 ldap_bind_s "
        "46 ldap_unbind_s 47 ldap_delete_s 48 ldap_modify_s 49 ldap_modrdn_s 50 ldap_search_s "
        "51 ldap_search_st 52 ldap_compare_s 53 LdapUnicodeToUTF8 54 ber_bvfree 55 cldap_openA "
        "56 ldap_addA 57 ldap_add_ext 58 ldap_add_extA 59 ldap_simple_bind 60 ldap_simple_bind_s "
        "61 ldap_bind 62 ldap_add_extW 63 ldap_add_ext_s 64 ldap_add_ext_sA 65 ldap_add_ext_sW "
        "66 ldap_add_sA 67 ldap_modrdn2 68 ldap_modrdn2_s 69 ldap_add_sW 70 ldap_bindA "
        "71 ldap_bindW 72 ldap_bind_sA 73 ldap_bind_sW 74 ldap_close_extended_op 75 ldap_compareA "
        "76 ldap_compareW 77 ldap_count_values_len 78 ldap_compare_ext 79 ldap_value_free_len 80 ldap_compare_extA "
        "81 ldap_compare_extW 82 ldap_perror 83 ldap_compare_ext_s 84 ldap_compare_ext_sA 85 ldap_compare_ext_sW "
        "86 ldap_compare_sA 87 ldap_compare_sW 88 ldap_connect 89 ldap_control_free 90 ldap_control_freeA "
        "91 ldap_control_freeW 92 ldap_controls_free 93 ldap_controls_freeA 94 ldap_controls_freeW 95 ldap_count_references "
        "96 ldap_count_valuesA 97 ldap_count_valuesW 98 ldap_create_page_control 99 ldap_create_page_controlA 100 ldap_create_page_controlW "
        "101 ldap_create_sort_control 102 ldap_create_sort_controlA 103 ldap_create_sort_controlW 104 ldap_deleteA 105 ldap_deleteW "
        "106 ldap_delete_ext 107 ldap_delete_extA 108 ldap_delete_extW 109 ldap_delete_ext_s 110 ldap_delete_ext_sA "
        "111 ldap_delete_ext_sW 112 ldap_delete_sA 113 ldap_delete_sW 114 ldap_dn2ufnW 115 ldap_encode_sort_controlA "
        "116 ldap_encode_sort_controlW 117 ldap_err2stringA 118 ldap_err2stringW 119 ldap_escape_filter_elementA 120 ldap_escape_filter_elementW "
        "121 ldap_explode_dnA 122 ldap_explode_dnW 123 ldap_extended_operation 124 ldap_extended_operationA 125 ldap_extended_operationW "
        "126 ldap_first_attributeA 127 ldap_first_attributeW 128 ldap_first_reference 129 ldap_free_controls 130 ldap_free_controlsA "
        "131 ldap_free_controlsW 132 ldap_get_dnA 133 ldap_get_dnW 134 ldap_get_next_page 135 ldap_get_next_page_s "
        "136 ldap_get_option 137 ldap_get_optionA 138 ldap_get_paged_count 139 ldap_get_valuesA 140 ldap_get_valuesW "
        "141 ldap_get_values_lenA 142 ldap_get_values_lenW 143 ldap_init 144 ldap_initA 145 ldap_initW "
        "146 ldap_memfreeA 147 ldap_memfreeW 148 ldap_modifyA 149 ldap_modifyW 150 ldap_modify_ext "
        "151 ldap_modify_extA 152 ldap_modify_extW 153 ldap_modify_ext_s 154 ldap_modify_ext_sA 155 ldap_modify_ext_sW "
        "156 ldap_modify_sA 157 ldap_modify_sW 158 ldap_modrdn2A 159 ldap_modrdn2W 160 ldap_modrdn2_sA "
        "161 ldap_modrdn2_sW 162 ldap_modrdnA 163 ldap_modrdnW 164 ldap_modrdn_sA 165 ldap_modrdn_sW "
        "166 ldap_next_attributeA 167 ldap_next_attributeW 168 ldap_next_reference 169 ldap_openA 170 ldap_openW "
        "171 ldap_parse_page_control 172 ldap_parse_page_controlA 173 ldap_parse_page_controlW 174 ldap_parse_reference 175 ldap_parse_referenceA "
        "176 ldap_parse_referenceW 177 ldap_parse_result 178 ldap_parse_resultA 179 ldap_parse_resultW 180 ldap_parse_sort_control "
        "181 ldap_parse_sort_controlA 182 ldap_parse_sort_controlW 183 ldap_rename_ext 184 ldap_rename_extA 185 ldap_rename_extW "
        "186 ldap_rename_ext_s 187 ldap_rename_ext_sA 188 ldap_rename_ext_sW 189 ldap_searchA 190 ldap_searchW "
        "191 ldap_search_abandon_page 192 ldap_search_ext 193 ldap_search_extA 194 ldap_search_extW 195 ldap_search_ext_s "
        "196 ldap_search_ext_sA 197 ldap_escape_filter_element 198 ldap_set_dbg_flags 199 ldap_set_dbg_routine 200 ldap_memfree "
        "201 ldap_startup 202 ldap_cleanup 203 ldap_search_ext_sW 204 ldap_search_init_page 205 ldap_search_init_pageA "
        "206 ldap_search_init_pageW 207 ldap_search_sA 208 ldap_search_sW 209 ldap_search_stA 210 ldap_search_stW "
        "211 ldap_set_option 212 ldap_set_optionA 213 ldap_simple_bindA 214 ldap_simple_bindW 215 ldap_simple_bind_sA "
        "216 ldap_simple_bind_sW 217 ldap_sslinit 218 ldap_sslinitA 219 ldap_sslinitW 220 ldap_ufn2dn "
        "221 ldap_ufn2dnA 222 ldap_ufn2dnW 223 ldap_value_freeA 224 ldap_value_freeW 230 ldap_check_filterA "
        "231 ldap_check_filterW 232 ldap_dn2ufnA 300 ber_init 301 ber_free 302 ber_bvecfree "
        "303 ber_bvdup 304 ber_alloc_t 305 ber_skip_tag 306 ber_peek_tag 307 ber_first_element "
        "308 ber_next_element 309 ber_flatten 310 ber_printf 311 ber_scanf 312 ldap_conn_from_msg "
        "313 ldap_sasl_bindW 314 ldap_sasl_bind_sW 315 ldap_sasl_bindA 316 ldap_sasl_bind_sA 317 ldap_parse_extended_resultW "
        "318 ldap_parse_extended_resultA 319 ldap_create_vlv_controlW 320 ldap_create_vlv_controlA 321 ldap_parse_vlv_controlW 322 ldap_parse_vlv_controlA "
        "329 ldap_start_tls_sW 330 ldap_start_tls_sA 331 ldap_stop_tls_s 332 ldap_extended_operation_sW 333 ldap_extended_operation_sA" },
    // Windows MSI ordinals shared by the x86 and x64 system libraries.
    { "msi",
        "5 MsiAdvertiseProductA 6 MsiAdvertiseProductW 7 MsiCloseAllHandles 8 MsiCloseHandle "
        "9 MsiCollectUserInfoA 10 MsiCollectUserInfoW 11 MsiConfigureFeatureA 12 MsiConfigureFeatureFromDescriptorA "
        "13 MsiConfigureFeatureFromDescriptorW 14 MsiConfigureFeatureW 15 MsiConfigureProductA 16 MsiConfigureProductW "
        "17 MsiCreateRecord 18 MsiDatabaseApplyTransformA 19 MsiDatabaseApplyTransformW 20 MsiDatabaseCommit "
        "21 MsiDatabaseExportA 22 MsiDatabaseExportW 23 MsiDatabaseGenerateTransformA 24 MsiDatabaseGenerateTransformW "
        "25 MsiDatabaseGetPrimaryKeysA 26 MsiDatabaseGetPrimaryKeysW 27 MsiDatabaseImportA 28 MsiDatabaseImportW "
        "29 MsiDatabaseMergeA 30 MsiDatabaseMergeW 31 MsiDatabaseOpenViewA 32 MsiDatabaseOpenViewW "
        "33 MsiDoActionA 34 MsiDoActionW 35 MsiEnableUIPreview 36 MsiEnumClientsA "
        "37 MsiEnumClientsW 38 MsiEnumComponentQualifiersA 39 MsiEnumComponentQualifiersW 40 MsiEnumComponentsA "
        "41 MsiEnumComponentsW 42 MsiEnumFeaturesA 43 MsiEnumFeaturesW 44 MsiEnumProductsA "
        "45 MsiEnumProductsW 46 MsiEvaluateConditionA 47 MsiEvaluateConditionW 48 MsiGetLastErrorRecord "
        "49 MsiGetActiveDatabase 50 MsiGetComponentStateA 51 MsiGetComponentStateW 52 MsiGetDatabaseState "
        "53 MsiGetFeatureCostA 54 MsiGetFeatureCostW 55 MsiGetFeatureInfoA 56 MsiGetFeatureInfoW "
        "57 MsiGetFeatureStateA 58 MsiGetFeatureStateW 59 MsiGetFeatureUsageA 60 MsiGetFeatureUsageW "
        "61 MsiGetFeatureValidStatesA 62 MsiGetFeatureValidStatesW 63 MsiGetLanguage 64 MsiGetMode "
        "65 MsiGetProductCodeA 66 MsiGetProductCodeW 67 MsiGetProductInfoA 68 MsiGetProductInfoFromScriptA "
        "69 MsiGetProductInfoFromScriptW 70 MsiGetProductInfoW 71 MsiGetProductPropertyA 72 MsiGetProductPropertyW "
        "73 MsiGetPropertyA 74 MsiGetPropertyW 75 MsiGetSourcePathA 76 MsiGetSourcePathW "
        "77 MsiGetSummaryInformationA 78 MsiGetSummaryInformationW 79 MsiGetTargetPathA 80 MsiGetTargetPathW "
        "81 MsiGetUserInfoA 82 MsiGetUserInfoW 83 MsiInstallMissingComponentA 84 MsiInstallMissingComponentW "
        "85 MsiInstallMissingFileA 86 MsiInstallMissingFileW 87 MsiInstallProductA 88 MsiInstallProductW "
        "89 MsiLocateComponentA 90 MsiLocateComponentW 91 MsiOpenDatabaseA 92 MsiOpenDatabaseW "
        "93 MsiOpenPackageA 94 MsiOpenPackageW 95 MsiOpenProductA 96 MsiOpenProductW "
        "97 MsiPreviewBillboardA 98 MsiPreviewBillboardW 99 MsiPreviewDialogA 100 MsiPreviewDialogW "
        "101 MsiProcessAdvertiseScriptA 102 MsiProcessAdvertiseScriptW 103 MsiProcessMessage 104 MsiProvideComponentA "
        "105 MsiProvideComponentFromDescriptorA 106 MsiProvideComponentFromDescriptorW 107 MsiProvideComponentW 108 MsiProvideQualifiedComponentA "
        "109 MsiProvideQualifiedComponentW 110 MsiQueryFeatureStateA 111 MsiQueryFeatureStateW 112 MsiQueryProductStateA "
        "113 MsiQueryProductStateW 114 MsiRecordDataSize 115 MsiRecordGetFieldCount 116 MsiRecordGetInteger "
        "117 MsiRecordGetStringA 118 MsiRecordGetStringW 119 MsiRecordIsNull 120 MsiRecordReadStream "
        "121 MsiRecordSetInteger 122 MsiRecordSetStreamA 123 MsiRecordSetStreamW 124 MsiRecordSetStringA "
        "125 MsiRecordSetStringW 126 MsiReinstallFeatureA 127 MsiReinstallFeatureFromDescriptorA 128 MsiReinstallFeatureFromDescriptorW "
        "129 MsiReinstallFeatureW 130 MsiReinstallProductA 131 MsiReinstallProductW 132 MsiSequenceA "
        "133 MsiSequenceW 134 MsiSetComponentStateA 135 MsiSetComponentStateW 136 MsiSetExternalUIA "
        "137 MsiSetExternalUIW 138 MsiSetFeatureStateA 139 MsiSetFeatureStateW 140 MsiSetInstallLevel "
        "141 MsiSetInternalUI 142 MsiVerifyDiskSpace 143 MsiSetMode 144 MsiSetPropertyA "
        "145 MsiSetPropertyW 146 MsiSetTargetPathA 147 MsiSetTargetPathW 148 MsiSummaryInfoGetPropertyA "
        "149 MsiSummaryInfoGetPropertyCount 150 MsiSummaryInfoGetPropertyW 151 MsiSummaryInfoPersist 152 MsiSummaryInfoSetPropertyA "
        "153 MsiSummaryInfoSetPropertyW 154 MsiUseFeatureA 155 MsiUseFeatureW 156 MsiVerifyPackageA "
        "157 MsiVerifyPackageW 158 MsiViewClose 159 MsiViewExecute 160 MsiViewFetch "
        "161 MsiViewGetErrorA 162 MsiViewGetErrorW 163 MsiViewModify 164 MsiDatabaseIsTablePersistentA "
        "165 MsiDatabaseIsTablePersistentW 166 MsiViewGetColumnInfo 167 MsiRecordClearData 168 MsiEnableLogA "
        "169 MsiEnableLogW 170 MsiFormatRecordA 171 MsiFormatRecordW 172 MsiGetComponentPathA "
        "173 MsiGetComponentPathW 174 MsiApplyPatchA 175 MsiApplyPatchW 176 MsiAdvertiseScriptA "
        "177 MsiAdvertiseScriptW 178 MsiGetPatchInfoA 179 MsiGetPatchInfoW 180 MsiEnumPatchesA "
        "181 MsiEnumPatchesW 183 MsiGetProductCodeFromPackageCodeA 184 MsiGetProductCodeFromPackageCodeW 185 MsiCreateTransformSummaryInfoA "
        "186 MsiCreateTransformSummaryInfoW 187 MsiQueryFeatureStateFromDescriptorA 188 MsiQueryFeatureStateFromDescriptorW 189 MsiConfigureProductExA "
        "190 MsiConfigureProductExW 191 MsiInvalidateFeatureCache 192 MsiUseFeatureExA 193 MsiUseFeatureExW "
        "194 MsiGetFileVersionA 195 MsiGetFileVersionW 196 MsiLoadStringA 197 MsiLoadStringW "
        "198 MsiMessageBoxA 199 MsiMessageBoxW 200 MsiDecomposeDescriptorA 201 MsiDecomposeDescriptorW "
        "202 MsiProvideQualifiedComponentExA 203 MsiProvideQualifiedComponentExW 204 MsiEnumRelatedProductsA 205 MsiEnumRelatedProductsW "
        "206 MsiSetFeatureAttributesA 207 MsiSetFeatureAttributesW 208 MsiSourceListClearAllA 209 MsiSourceListClearAllW "
        "210 MsiSourceListAddSourceA 211 MsiSourceListAddSourceW 212 MsiSourceListForceResolutionA 213 MsiSourceListForceResolutionW "
        "214 MsiIsProductElevatedA 215 MsiIsProductElevatedW 216 MsiGetShortcutTargetA 217 MsiGetShortcutTargetW "
        "218 MsiGetFileHashA 219 MsiGetFileHashW 220 MsiEnumComponentCostsA 221 MsiEnumComponentCostsW "
        "222 MsiCreateAndVerifyInstallerDirectory 223 MsiGetFileSignatureInformationA 224 MsiGetFileSignatureInformationW 225 MsiProvideAssemblyA "
        "226 MsiProvideAssemblyW 227 MsiAdvertiseProductExA 228 MsiAdvertiseProductExW 229 MsiNotifySidChangeA "
        "230 MsiNotifySidChangeW 231 MsiOpenPackageExA 232 MsiOpenPackageExW 233 MsiDeleteUserDataA "
        "234 MsiDeleteUserDataW 237 MsiRemovePatchesA 238 MsiRemovePatchesW 239 MsiApplyMultiplePatchesA "
        "240 MsiApplyMultiplePatchesW 241 MsiExtractPatchXMLDataA 242 MsiExtractPatchXMLDataW 243 MsiGetPatchInfoExA "
        "244 MsiGetPatchInfoExW 245 MsiEnumProductsExA 246 MsiEnumProductsExW 247 MsiGetProductInfoExA "
        "248 MsiGetProductInfoExW 249 MsiQueryComponentStateA 250 MsiQueryComponentStateW 251 MsiQueryFeatureStateExA "
        "252 MsiQueryFeatureStateExW 253 MsiDeterminePatchSequenceA 254 MsiDeterminePatchSequenceW 255 MsiSourceListAddSourceExA "
        "256 MsiSourceListAddSourceExW 257 MsiSourceListClearSourceA 258 MsiSourceListClearSourceW 259 MsiSourceListClearAllExA "
        "260 MsiSourceListClearAllExW 261 MsiSourceListForceResolutionExA 262 MsiSourceListForceResolutionExW 263 MsiSourceListEnumSourcesA "
        "264 MsiSourceListEnumSourcesW 265 MsiSourceListGetInfoA 266 MsiSourceListGetInfoW 267 MsiSourceListSetInfoA "
        "268 MsiSourceListSetInfoW 269 MsiEnumPatchesExA 270 MsiEnumPatchesExW 271 MsiSourceListEnumMediaDisksA "
        "272 MsiSourceListEnumMediaDisksW 273 MsiSourceListAddMediaDiskA 274 MsiSourceListAddMediaDiskW 275 MsiSourceListClearMediaDiskA "
        "276 MsiSourceListClearMediaDiskW 277 MsiDetermineApplicablePatchesA 278 MsiDetermineApplicablePatchesW 279 MsiMessageBoxExA "
        "280 MsiMessageBoxExW 281 MsiSetExternalUIRecord 282 MsiGetPatchFileListA 283 MsiGetPatchFileListW "
        "284 MsiBeginTransactionA 285 MsiBeginTransactionW 286 MsiEndTransaction 287 MsiJoinTransaction "
        "288 MsiSetOfflineContextW 289 MsiEnumComponentsExA 290 MsiEnumComponentsExW 291 MsiEnumClientsExA "
        "292 MsiEnumClientsExW 293 MsiGetComponentPathExA 294 MsiGetComponentPathExW" },
    { "cabinet", "20 FDICreate 21 FDIIsCabinet 22 FDICopy 23 FDIDestroy 24 FDITruncateCabinet" },
    { "oleaut32", "277 VarUI4FromStr 2 SysAllocString 3 SysReAllocString 4 SysAllocStringLen 5 SysReAllocStringLen 6 SysFreeString 7 SysStringLen 8 VariantInit 9 VariantClear 10 VariantCopy 11 VariantCopyInd 12 VariantChangeType 13 VariantTimeToDosDateTime 14 DosDateTimeToVariantTime 15 SafeArrayCreate 16 SafeArrayDestroy "
        "17 SafeArrayGetDim 18 SafeArrayGetElemsize 19 SafeArrayGetUBound 20 SafeArrayGetLBound 21 SafeArrayLock 22 SafeArrayUnlock 23 SafeArrayAccessData 24 SafeArrayUnaccessData 25 SafeArrayGetElement 26 SafeArrayPutElement 27 SafeArrayCopy 28 DispGetParam 29 DispGetIDsOfNames 30 DispInvoke 31 CreateDispTypeInfo "
        "32 CreateStdDispatch 33 RegisterActiveObject 34 RevokeActiveObject 35 GetActiveObject 36 SafeArrayAllocDescriptor 37 SafeArrayAllocData 38 SafeArrayDestroyDescriptor 39 SafeArrayDestroyData 40 SafeArrayRedim 41 SafeArrayAllocDescriptorEx 42 SafeArrayCreateEx 43 SafeArrayCreateVectorEx 44 SafeArraySetRecordInfo "
        "45 SafeArrayGetRecordInfo 77 SafeArrayGetVartype 94 VarDateFromStr 114 VarBstrFromDate 146 DispCallFunc 147 VariantChangeTypeEx 148 SafeArrayPtrOfIndex 149 SysStringByteLen 150 SysAllocStringByteLen 161 LoadTypeLib 162 LoadRegTypeLib 163 RegisterTypeLib 164 QueryPathOfRegTypeLib 165 LHashValOfNameSys 166 LHashValOfNameSysA "
        "170 OaBuildVersion 183 LoadTypeLibEx 184 SystemTimeToVariantTime 185 VariantTimeToSystemTime 186 UnRegisterTypeLib 200 GetErrorInfo 201 SetErrorInfo 202 CreateErrorInfo 228 VarCyFromDec 323 GetRecordInfoFromTypeInfo 313 VarBstrCat 314 VarBstrCmp 411 SafeArrayCreateVector 418 OleLoadPicture 419 OleCreatePictureIndirect 420 OleCreateFontIndirect" },
    { "ws2_32", "1 accept 2 bind 3 closesocket 4 connect 5 getpeername 6 getsockname 7 getsockopt 8 htonl 9 htons 10 ioctlsocket 11 inet_addr 12 inet_ntoa 13 listen 14 ntohl 15 ntohs 16 recv 17 recvfrom 18 select 19 send 20 sendto 21 setsockopt 22 shutdown 23 socket 51 gethostbyaddr 52 gethostbyname 53 getprotobyname 54 getprotobynumber "
        "55 getservbyname 56 getservbyport 57 gethostname 101 WSAAsyncSelect 102 WSAAsyncGetHostByAddr 103 WSAAsyncGetHostByName 104 WSAAsyncGetProtoByNumber 105 WSAAsyncGetProtoByName 106 WSAAsyncGetServByPort 107 WSAAsyncGetServByName 108 WSACancelAsyncRequest 109 WSASetBlockingHook 110 WSAUnhookBlockingHook 111 WSAGetLastError "
        "112 WSASetLastError 113 WSACancelBlockingCall 114 WSAIsBlocking 115 WSAStartup 116 WSACleanup 151 __WSAFDIsSet" },
    { "wsock32", "1 accept 2 bind 3 closesocket 4 connect 5 getpeername 6 getsockname 7 getsockopt 8 htonl 9 htons 10 inet_addr 11 inet_ntoa 12 ioctlsocket 13 listen 14 ntohl 15 ntohs 16 recv 17 recvfrom 18 select 19 send 20 sendto 21 setsockopt 22 shutdown 23 socket 51 gethostbyaddr 52 gethostbyname 53 getprotobyname 54 getprotobynumber "
        "55 getservbyname 56 getservbyport 57 gethostname 101 WSAAsyncSelect 111 WSAGetLastError 112 WSASetLastError 115 WSAStartup 116 WSACleanup 151 __WSAFDIsSet" },
    { "comctl32", "13 MakeDragList 14 LBItemFromPt 15 DrawInsert 16 CreateUpDownControl 17 InitCommonControls 71 Alloc 72 ReAlloc 73 Free 74 GetSize 320 DSA_Create 321 DSA_Destroy 322 DSA_GetItem 323 DSA_GetItemPtr 324 DSA_InsertItem 325 DSA_SetItem 326 DSA_DeleteItem 327 DSA_DeleteAllItems 328 DPA_Create 329 DPA_Destroy 330 DPA_Grow 331 DPA_Clone 332 DPA_GetPtr 333 DPA_GetPtrIndex 334 DPA_InsertPtr 335 DPA_SetPtr 336 DPA_DeletePtr 337 DPA_DeleteAllPtrs 338 DPA_Sort 339 DPA_Search 340 DPA_CreateEx 344 TaskDialog 345 TaskDialogIndirect 380 LoadIconMetric 410 SetWindowSubclass 411 GetWindowSubclass 412 RemoveWindowSubclass 413 DefSubclassProc" },
    { "dsound", "1 DirectSoundCreate 2 DirectSoundEnumerateA 3 DirectSoundEnumerateW 4 DllCanUnloadNow 5 DllGetClassObject 6 DirectSoundCaptureCreate 7 DirectSoundCaptureEnumerateA 8 DirectSoundCaptureEnumerateW 9 GetDeviceID 10 DirectSoundFullDuplexCreate 11 DirectSoundCreate8 12 DirectSoundCaptureCreate8" },
    { "xinput1_4", "2 XInputGetState 3 XInputSetState 4 XInputGetCapabilities 5 XInputEnable 7 XInputGetBatteryInformation 8 XInputGetKeystroke 10 XInputGetAudioDeviceIds 100 XInputGetStateEx" },
    { "xinput1_3", "2 XInputGetState 3 XInputSetState 4 XInputGetCapabilities 5 XInputEnable 6 XInputGetDSoundAudioDeviceGuids 7 XInputGetBatteryInformation 8 XInputGetKeystroke 100 XInputGetStateEx" },
    { "d2d1",
        "1 D2D1CreateFactory 2 D2D1MakeRotateMatrix 3 D2D1MakeSkewMatrix 4 D2D1IsMatrixInvertible 5 D2D1InvertMatrix "
        "6 D2D1ConvertColorSpace 7 D2D1CreateDevice 8 D2D1CreateDeviceContext 9 D2D1SinCos 10 D2D1Tan "
        "11 D2D1Vec3Length 12 D2D1ComputeMaximumScaleFactor 13 D2D1GetGradientMeshInteriorPointsFromCoonsPatch" },
    { "xaudio2_8",
        "1 XAudio2Create 2 CreateAudioReverb 3 CreateAudioVolumeMeter 4 CreateFX 5 X3DAudioCalculate "
        "6 X3DAudioInitialize 7 XAudio2CreateWithVersionInfo" },
    { "xaudio2_9",
        "1 XAudio2Create 2 CreateAudioReverb 3 CreateAudioVolumeMeter 4 CreateFX 5 X3DAudioCalculate "
        "6 X3DAudioInitialize 7 CreateAudioReverbV2_8 8 XAudio2CreateV2_9 9 XAudio2CreateWithVersionInfo "
        "10 XAudio2CreateWithSharedContexts" },
    { "d3d12", "101 D3D12CreateDevice 102 D3D12GetDebugInterface" },
    { "shlwapi", "1 ParseURLA 2 ParseURLW 12 SHCreateMemStream 176 IUnknown_QueryService 219 QISearch 437 IsOS 487 SHLoadIndirectString" },
    { "winspool.drv", "203 GetDefaultPrinterW" },
    { "shell32", "2 SHChangeNotifyRegister 4 SHChangeNotifyDeregister 190 ILCreateFromPathW 28 SHILCreateFromPath 155 ILFree 157 ILCreateFromPath 165 SHCreateDirectory 680 IsUserAnAdmin 701 CDefFolderMenu_Create2" },
};
// Hàm mà DLL này xuất nhưng thân nằm ở DLL khác: cùng một cửa số với bản gốc
static const struct { const char *dll, *from, *names; } borrowed[] = {
    { "kernel32", "winmm", "timeBeginPeriod timeEndPeriod timeGetDevCaps timeGetSystemTime timeGetTime" },
    { "kernel.appcore", "kernel32", "GetCurrentPackageId GetCurrentPackageFullName GetCurrentPackageFamilyName GetCurrentPackageInfo GetCurrentPackagePath GetCurrentApplicationUserModelId GetPackageFullName GetPackageFamilyName GetPackageId GetPackageInfo GetPackagePath "
        "GetPackagesByPackageFamily GetPackagePathByFullName FindPackagesByPackageFamily OpenPackageInfoByFullName ClosePackageInfo GetApplicationUserModelId ParseApplicationUserModelId FormatApplicationUserModelId PackageFamilyNameFromFullName PackageFamilyNameFromId PackageFullNameFromId "
        "PackageIdFromFullName PackageNameAndPublisherIdFromFamilyName VerifyPackageFamilyName VerifyPackageFullName VerifyPackageId VerifyApplicationUserModelId AppPolicyGetProcessTerminationMethod AppPolicyGetThreadInitializationType AppPolicyGetShowDeveloperDiagnostic AppPolicyGetWindowingModel "
        "AppPolicyGetClrCompat AppPolicyGetCreateFileAccess AppPolicyGetLifecycleManagement AppPolicyGetMediaFoundationCodecLoading" },
};
static const struct { const char *dll, *to, *name; } same_as[] = { { "shell32", "ILCreateFromPathW", "ILCreateFromPath" }, { "xinput1_4", "XInputGetState", "XInputGetStateEx" }, { "xinput1_3", "XInputGetState", "XInputGetStateEx" } };

typedef struct { const char *name; u64 key; u32 number, ordinal, priority; } Export; // key: 8 chữ đầu, chữ đầu ở byte cao, so nhanh hơn strcmp
static u64 name_key(const char *s) { u64 k = 0; for (int i = 0; i < 8; i++) { k <<= 8; if (*s) k |= (u8)*s++; } return k; }
static int by_name(const void *a, const void *b) { const Export *x = a, *y = b; return x->key != y->key ? (x->key < y->key ? -1 : 1) : !(x->key & 0xff) ? 0 : strcmp(x->name + 8, y->name + 8); }
static u32 assign_ordinals(Export *ex, int n, const char *bare, const OrdinalMap *map, size_t count, u32 top) {
    for (size_t k = 0; k < count; k++) if (!strcmp(map[k].dll, bare)) {
        char w[96];
        for (const char *p = map[k].names; *p;) {
            u32 o = (u32)strtoul(p, (char **)&p, 10); size_t w_n = strcspn(++p, " ");
            snprintf(w, sizeof(w), "%.*s", (int)w_n, p); p += w_n; if (*p) p++;
            Export *e = bsearch(&(Export){ .name = w, .key = name_key(w) }, ex, (size_t)n, sizeof(*ex), by_name);
            if (e && !e->ordinal) e->ordinal = o;
            if (o > top) top = o;
        }
    }
    return top;
}
// Keep generated name-only entries outside the Windows export range. In
// particular, unsupported ordinals must stay empty even as new names arrive.
static u32 reserved_ordinals(const char *bare) {
    static const struct { const char *dll; u32 last; } limits[] = {
        { "oleaut32", 504 }, { "shell32", 2002 }, { "shlwapi", 930 },
        { "xaudio2_8", 11 }, // x86 also has four decorated exports
        { "user32", 2811 }, // includes newer SDK imports beyond build 22621
        { "wininet", 427 }, // SDK ordinal-only entries have no named equivalent
        { "uxtheme", 194 }, // no theme implementation for #47 or #61
    };
    for (size_t i = 0; i < sizeof limits / sizeof *limits; ++i)
        if (!strcmp(bare, limits[i].dll)) return limits[i].last;
    return 0;
}
extern u32 builtin_version(u8 *out, const char *file) __attribute__((weak)); // nt_core_shell.h: khối VS_VERSIONINFO, tối đa 4 KB
extern u32 wow_door_add(Module *m, u64 at, u32 n) __attribute__((weak));     // nt_wow.c: n cửa 32 bit liền nhau trong ảnh; trả về số của cửa đầu
// Hai DLL dùng chung một bảng nhưng bản thật thiếu hàm này: chương trình dò GetProcAddress để đoán đời của XInput.
static bool absent_from(const char *bare, const char *name) {
    static const struct { const char *dll, *name; } no[] = { { "xinput1_4", "XInputGetDSoundAudioDeviceGuids" }, { "xinput1_3", "XInputGetAudioDeviceIds" }, { "xinput1_2", "XInputGetAudioDeviceIds" }, { "xinput1_1", "XInputGetAudioDeviceIds" } };
    for (size_t i = 0; i < sizeof no / sizeof *no; i++) if (!strcmp(no[i].dll, bare) && !strcmp(no[i].name, name)) return true;
    return false;
}
static Image *made; // mọi ảnh tích hợp đã dựng
static pthread_mutex_t made_lock = PTHREAD_MUTEX_INITIALIZER;

u64 msvcrt_low, msvcrt_size, ucrt_low, ucrt_size; // nt_crt.c: ảnh của msvcrt.dll và ucrtbase.dll
// Dựng ảnh PE cho một DLL tích hợp. Mỗi hàm một cửa 16 byte: 5 byte nop để thư viện móc hàm có chỗ ghi lệnh nhảy, rồi F4 <số>.
// Hàm Windows chỉ xuất ở kernelbase; chương trình dò ở kernel32 phải thấy là không có
static const char base_only[] = "WaitOnAddress WakeByAddressSingle WakeByAddressAll VirtualAlloc2 MapViewOfFile3 MapViewOfFile3FromApp";
static const char only_v6[] = "TaskDialog TaskDialogIndirect LoadIconMetric LoadIconWithScaleDown DrawShadowText HIMAGELIST_QueryInterface ImageList_CoCreateInstance ImageList_ReadEx ImageList_WriteEx";
static Image *image_build(const char *bare, const char *keys) { // đang giữ made_lock
    int cap = 256, n = 0; Export *ex = malloc((size_t)cap * sizeof(*ex));
    Image *im = calloc(1, sizeof(*im));
    if (!ex || !im) die("hết bộ nhớ");
    for (const char *k = keys; *k;) {
        size_t kn = strcspn(k, " ");
        for (u32 t = 0; t < run_n; t++) { if (runs[t].dn != kn || memcmp(runs[t].dll, k, kn)) continue; for (const Api *a = runs[t].a, *end = a + runs[t].n; a < end; a++) {
            if (!a->fn) continue;
            if (absent_from(bare, a->name)) continue;
            Slot *s = slot_find(k, kn, a->name);
            if (!s || s->a != a || (!strcmp(bare, "comctl32") && has_word(only_v6, a->name)) || (!strcmp(bare, "kernel32") && has_word(base_only, a->name))) continue;
            if (!s->number) s->number = rd32((u8 *)native_stub(a->dll, a->name, opt_on(OPT_MISSING) ? missing_bind(a) : a->fn) + 1) + 1;
            if (n == cap && !(ex = realloc(ex, (size_t)(cap *= 2) * sizeof(*ex)))) die("hết bộ nhớ");
            ex[n++] = (Export){ a->name, name_key(a->name), s->number, 0, (u32)(k - keys) };
        } }
        k += kn; if (*k) k++;
    }
    for (size_t k = 0; k < sizeof(borrowed) / sizeof(*borrowed); k++) if (!strcmp(borrowed[k].dll, bare)) for (const char *p = borrowed[k].names; *p;) {
        char w[80]; size_t len = strcspn(p, " "); snprintf(w, sizeof w, "%.*s", (int)len, p); p += len; if (*p) p++;
        Slot *s = slot_find(borrowed[k].from, strlen(borrowed[k].from), w);
        if (!s || !s->a->fn) continue;
        if (!s->number) s->number = rd32((u8 *)native_stub(s->a->dll, s->a->name, opt_on(OPT_MISSING) ? missing_bind(s->a) : s->a->fn) + 1) + 1;
        if (n == cap && !(ex = realloc(ex, (size_t)(cap *= 2) * sizeof(*ex)))) die("hết bộ nhớ");
        ex[n++] = (Export){ s->a->name, name_key(s->a->name), s->number, 0, 0xffffff };
    }
    for (size_t k = 0; k < sizeof(same_as) / sizeof(*same_as); k++) if (!strcmp(same_as[k].dll, bare)) // hàm chỉ có số thứ tự, cùng thân với hàm khác
        for (int i = 0; i < n; i++) if (!strcmp(ex[i].name, same_as[k].to)) { ex = realloc(ex, (size_t)(n + 2) * sizeof(*ex)); if (!ex) die("hết bộ nhớ"); cap = n + 2; ex[n] = ex[i]; ex[n].key = name_key(same_as[k].name); ex[n++].name = same_as[k].name; break; }
    qsort(ex, (size_t)n, sizeof(*ex), by_name);
    // Ưu tiên khóa đứng trước. Số cửa phụ thuộc DLL nào được nạp trước.
    int uniq = 0;
    for (int i = 0; i < n; i++) {
        if (uniq && !strcmp(ex[uniq - 1].name, ex[i].name)) {
            if (ex[i].priority < ex[uniq - 1].priority) ex[uniq - 1] = ex[i];
        } else ex[uniq++] = ex[i];
    }
    n = uniq;
    const char *family = !strcmp(bare, "comctl32v6") ? "comctl32" : bare; // bản 6 giữ nguyên số thứ tự của comctl32
    u32 top = reserved_ordinals(family); size_t text = 0, chars = strlen(bare) + 8;
    top = assign_ordinals(ex,n,family,ordinals,sizeof ordinals / sizeof *ordinals,top);
    if (WOW_ON) top = assign_ordinals(ex,n,family,wow_ordinals,sizeof wow_ordinals / sizeof *wow_ordinals,top);
    else top = assign_ordinals(ex,n,family,x64_ordinals,sizeof x64_ordinals / sizeof *x64_ordinals,top);
    u32 next = top; // hàm không có số riêng thì đánh số tiếp theo thứ tự tên
    for (int i = 0; i < n; i++) { if (!ex[i].ordinal) ex[i].ordinal = ++next; chars += strlen(ex[i].name) + 1; }
    u32 last = next ? next : 1;
    // .text: cửa 64 bit, rồi (tiến trình 32 bit) cửa 32 bit, rồi hàm vào của DLL
    bool w32 = WOW_ON && wow_door_add;
    u32 doors = 0x1000 + (u32)n * 16, start = doors + (w32 ? (u32)n * 16 : 0);
    text = (start + 80 - 0x1000 + 0xfff) & ~0xfffull;
    u8 *ver = calloc(1, 0x1000);
    if (!ver) die("hết bộ nhớ");
    char file[64]; snprintf(file, sizeof(file), "%s.dll", bare);
    u32 ver_n = builtin_version ? builtin_version(ver, file) : 0;
    size_t edata = 40 + (size_t)last * (w32 ? 8 : 4) + (size_t)n * 6 + chars + (w32 ? 44 : 0), rsrc = (0x1000 + text + edata + 0xfff) & ~0xfffull, reloc = rsrc + 0x2000, size = (reloc + 0x1000 + 0xffff) & ~0xffffull;
    u8 *b = vg_module_space(size);
    if (!b) die("hết bộ nhớ");
    u32 at_e = 0x1000 + (u32)text, at_f = at_e + 40, at_n = at_f + last * 4, at_o = at_n + (u32)n * 4, at_s = at_o + (u32)n * 2;
    // header: PE32+, hoặc PE32 khi chương trình là bản 32 bit
    u32 opt = w32 ? 224 : 240, dirs = w32 ? 96 : 112;
    memcpy(b, "MZ", 2); wr16(b + 0x18, 0x40); wr32(b + 0x3c, 0x80);
    u8 *h = b + 0x80, *o = h + 24, *s = o + opt;
    memcpy(h, "PE\0\0", 4); wr16(h + 4, w32 ? 0x14c : 0x8664); wr16(h + 6, 4); wr32(h + 8, 0x5f5e1000); wr16(h + 20, (u16)opt); wr16(h + 22, w32 ? 0x2102 : 0x2022);
    wr16(o, w32 ? 0x10b : 0x20b); o[2] = 14; wr32(o + 4, (u32)text); wr32(o + 16, start); wr32(o + 20, 0x1000);
    if (w32) { wr32(o + 24, at_e); wr32(o + 28, (u32)(u64)b); } else wr64(o + 24, (u64)b);
    wr32(o + 32, 0x1000); wr32(o + 36, 0x200); wr16(o + 40, 10); wr16(o + 44, 10); wr16(o + 48, 10); wr32(o + 56, (u32)size); wr32(o + 60, 0x400); wr16(o + 68, 3); wr16(o + 70, w32 ? 0x4140 : 0x4160);
    static const u32 room[4] = { 0x40000, 0x1000, 0x100000, 0x1000 }; // ngăn xếp, heap: giữ chỗ và cấp ngay
    for (int k = 0; k < 4; k++) { if (w32) wr32(o + 72 + 4 * k, room[k]); else wr64(o + 72 + 8 * k, room[k]); }
    wr32(o + dirs - 4, 16);
    #define DIR(k, at, len) do { wr32(o + dirs + 8 * (k), (u32)(at)); wr32(o + dirs + 4 + 8 * (k), (u32)(len)); im->dir[k] = (Dir){ (u32)(at), (u32)(len) }; } while (0)
    DIR(0, at_e, edata);
    if (ver_n) DIR(2, rsrc, 0x58 + ver_n);
    DIR(5, reloc, 8);
    #undef DIR
    const struct { const char *name; u32 at, len, flags; } parts[4] = { { ".text", 0x1000, (u32)text, 0x60000020 }, { ".rdata", at_e, (u32)edata, 0x40000040 }, { ".rsrc", (u32)rsrc, 0x58 + ver_n, 0x40000040 }, { ".reloc", (u32)reloc, 8, 0x42000040 } };
    im->sec = calloc(4, sizeof(Sec)); im->sec_n = 4;
    if (!im->sec) die("hết bộ nhớ");
    for (int k = 0; k < 4; k++, s += 40) {
        memcpy(s, parts[k].name, strlen(parts[k].name)); wr32(s + 8, parts[k].len); wr32(s + 12, parts[k].at); wr32(s + 16, (parts[k].len + 0x1ff) & ~0x1ffu); wr32(s + 20, 0x400 + parts[k].at - 0x1000); wr32(s + 36, parts[k].flags);
        im->sec[k] = (Sec){ parts[k].at, parts[k].len, parts[k].flags };
    }
    wr32(b + reloc, 0x1000); wr32(b + reloc + 4, 8); // không có địa chỉ nào phải dời
    if (ver_n) { // RT_VERSION, số 1, tiếng Anh
        const u32 tree[] = { 0, 0, 0, 1u << 16, 16, 0x80000018, 0, 0, 0, 1u << 16, 1, 0x80000030, 0, 0, 0, 1u << 16, 0x409, 0x48, (u32)rsrc + 0x58, ver_n, 0, 0 };
        memcpy(b + rsrc, tree, sizeof tree); memcpy(b + rsrc + 0x58, ver, ver_n);
    }
    free(ver);
    memcpy(b + start, w32 ? "\xb8\1\0\0\0\xc2\x0c\0" : "\xb8\1\0\0\0\xc3\xcc\xcc", 8); // DllMain trả về TRUE
    int nth = w32 ? -1 : !strcmp(bare, "kernel32") ? 0 : !strcmp(bare, "ntdll") ? 1 : -1;
    if (nth >= 0) { // khung nền của mọi luồng: sub rsp, 28h rồi gọi hàm chính; chỗ trả về là cửa kết thúc của guest_call
        extern u64 thread_base[2]; extern u32 return_stub_code(void);
        u32 fn = start + 16, info = start + 48;
        memcpy(b + fn, "\x48\x83\xec\x28\xff\xd2\xf4", 7); wr32(b + fn + 7, return_stub_code());
        memcpy(b + info, "\1\4\1\0\4\x42\0\0", 8); // UNWIND_INFO: lời mở đầu 4 byte, cấp 28h
        const u32 rt[3] = { fn, fn + 16, info };
        memcpy(b + info + 8, rt, 12);
        wr32(o + dirs + 8 * 3, info + 8); wr32(o + dirs + 4 + 8 * 3, 12); im->dir[3] = (Dir){ info + 8, 12 };
        thread_base[nth] = (u64)b + fn + 6;
    }
    // cửa vào và bảng xuất
    static const char *const upper[] = { "kernel32", "user32", "gdi32", "advapi32", "kernelbase", "shell32", "ws2_32", "version", "winmm", "imm32", "oleaut32", "comctl32", "comdlg32", "shlwapi", "psapi", "setupapi", "rpcrt4", "iphlpapi", "opengl32", "winspool", "msacm32", "wininet" };
    char shown[64]; strcpy(shown, file); // tên trong bảng xuất, viết như chính Windows
    for (size_t k = 0; k < sizeof upper / sizeof *upper; k++) if (!strcmp(upper[k], bare)) for (size_t i = 0; i < strlen(bare); i++) shown[i] = (char)toupper((u8)shown[i]);
    u8 *e = b + at_e; u32 str = at_s;
    wr32(e + 4, 0x5f5e1000); wr32(e + 12, str); wr32(e + 16, 1); wr32(e + 20, last); wr32(e + 24, (u32)n); wr32(e + 28, at_f); wr32(e + 32, at_n); wr32(e + 36, at_o);
    strcpy((char *)b + str, shown); str += (u32)strlen(shown) + 1;
    u32 first32 = w32 && n ? wow_door_add(&im->m, (u64)b + doors, (u32)n) : 0, at_g = (at_s + (u32)chars + 3) & ~3u; // bảng xuất thứ hai: chính Windows 32 bit thấy nó
    for (int i = 0; i < n; i++) {
        u32 stub = 0x1000 + 16 * (u32)i, num = ex[i].number - 1;
        memcpy(b + stub, "\x0f\x1f\x44\0\0\xf4", 6); wr32(b + stub + 6, num); b[stub + 10] = 0xc3; memset(b + stub + 11, 0xcc, 5); // C3: nơi "đang đứng" của một hàm đã vào trong (nt_seh.c)
        wr32(b + at_f + 4 * (ex[i].ordinal - 1), stub); wr32(b + at_n + 4 * (u32)i, str); wr16(b + at_o + 2 * (u32)i, (u16)(ex[i].ordinal - 1));
        strcpy((char *)b + str, ex[i].name); str += (u32)strlen(ex[i].name) + 1;
        if (w32) {
            u32 door = doors + 16 * (u32)i;
            memcpy(b + door, "\x0f\x1f\x44\0\0\xf4", 6); wr32(b + door + 6, first32 + (u32)i); memset(b + door + 10, 0xcc, 6);
            wr32(b + at_g + 40 + 4 * (ex[i].ordinal - 1), door);
        }
    }
    if (w32) { // cùng tên và số, khác cột địa chỉ
        memcpy(b + at_g, e, 40); wr32(b + at_g + 28, at_g + 40);
        im->guest_exports = (Dir){ at_g, 40 + 4 * last };
        wr32(o + dirs, at_g);  wr32(o + dirs + 4, 40 + 4 * last);
    }
    free(ex);
    im->m.base = (u64)b; im->m.size = size; im->m.builtin = true; im->tls_index = -1; im->started = true; im->key = keys; im->stamp = 0x5f5e1000;
    im->m.entry = (u64)b + start;
    snprintf(im->m.name, sizeof(im->m.name), "%s", file);
    snprintf(im->m.path, sizeof(im->m.path), "C:\\Windows\\System32\\%s", !strcmp(bare, "kernel32") ? "KERNEL32.DLL" : !strcmp(bare, "kernelbase") ? "KERNELBASE.dll" : file);
    if (!strcmp(bare, "comctl32v6")) {
        im->side = true; strcpy(im->m.name, "comctl32.dll");
        snprintf(im->m.path, sizeof(im->m.path), "C:\\Windows\\WinSxS\\%s_microsoft.windows.common-controls_6595b64144ccf1df_6.0.%u.1_none_%s\\comctl32.dll", WOW_ON ? "x86" : "amd64", WIN_BUILD, WOW_ON ? "a8625c1886757984" : "3e0a1b8ea2ff0a8b");
    }
    if (!strcmp(bare, "msvcrt")) msvcrt_low = (u64)b, msvcrt_size = size;
    if (!strcmp(bare, "ucrtbase")) ucrt_low = (u64)b, ucrt_size = size;
    im->next_made = made; made = im;
    return im;
}
static Image *builtin_image(const char *bare) { // dựng một lần; NULL nếu engine không có DLL đó
    char file[64]; Image *im; const bool side = !strcmp(bare, "comctl32v6");
    snprintf(file, sizeof(file), "%s.dll", side ? "comctl32" : bare);
    pthread_mutex_lock(&made_lock);
    for (im = made; im && (strcmp(im->m.name, file) || im->side != side); im = im->next_made) {}
    const char *keys = im ? NULL : builtin_keys(bare);
    if (keys) im = image_build(bare, keys);
    pthread_mutex_unlock(&made_lock);
    return im;
}
// Địa chỉ chính thức của một hàm: cửa vào nằm trong DLL mang tên bảng. Chương trình hay so con trỏ hàm nên chỉ được có một.
u64 api_address(const char *dll, const char *name) {
    Slot *s = slot_find(dll, strlen(dll), name);
    if (!s) return 0;
    if (!s->a->fn) return (u64)s->a->data;
    u64 v = atomic_load(&s->at);
    if (v) return v;
    Image *im = builtin_image(!strcmp(dll, "crt") ? "ucrtbase" : !strcmp(dll, "comctl32") ? "comctl32v6" : !strcmp(dll, "kernel32") && has_word(base_only, name) ? "kernelbase" : dll); // bản 6 có đủ hàm
    v = im ? find_export(&im->m, name, 0, -1, 0) : 0;
    atomic_store(&s->at, v);
    return v;
}

// ======== tìm tệp DLL ========

struct Search { const char *first; u32 flags; bool no_resolve; }; // flags: LOAD_LIBRARY_SEARCH_*
enum { IN_DLL_DIR = 0x100, IN_APP = 0x200, IN_USER = 0x400, IN_SYSTEM = 0x800, IN_DEFAULT = 0x1000 };
typedef struct UserDir { struct UserDir *next; char path[]; } UserDir;
static UserDir *user_dirs;      // AddDllDirectory
static char *dll_dir;           // SetDllDirectory: NULL là chưa đặt, "" là bỏ thư mục hiện tại
static _Atomic u32 default_flags; // SetDefaultDllDirectories
static pthread_mutex_t dir_lock = PTHREAD_MUTEX_INITIALIZER;

static bool file_exists(const char *p) { struct stat s; return !stat(p, &s) && S_ISREG(s.st_mode); }
bool pe_stub_file(const char *host); // nt_core.c: tệp đại diện của DLL tích hợp, chỉ để chương trình nhìn thấy
static bool real_file(const char *p) { const char *d = strrchr(p, '/'); return file_exists(p) && !(d && d - p > 8 && (!strncasecmp(d - 8, "system32", 8) || !strncasecmp(d - 8, "syswow64", 8)) && pe_stub_file(p)); }
static bool file_in(const char *dir, const char *file, char *host, size_t cap, bool (*accept)(const char *)) {
    char t[4096]; size_t n = strlen(dir);
    if (n + strlen(file) + 2 > sizeof(t)) return false;
    memcpy(t, dir, n);
    if (n && t[n - 1] != '\\' && t[n - 1] != '/') t[n++] = '\\';
    strcpy(t + n, file);
    return path_host_read(t, host, cap) && accept(host);
}
enum { NO_CWD = 0x2000 };                     // LOAD_LIBRARY_SAFE_CURRENT_DIRS
static u32 search_flags(u32 flags) {
    u32 fl = flags & 0x1f00;
    if (!fl) fl = atomic_load(&default_flags);
    if (fl & IN_DEFAULT) fl |= IN_APP | IN_USER | IN_SYSTEM;
    return fl;
}
bool pe_search_system(u32 flags) {
    u32 fl = search_flags(flags);
    return !fl || (fl & IN_SYSTEM);
}
enum { FOUND_NONE, FOUND_FILE, FOUND_BUILTIN };
// file: tên có đuôi, có thể kèm thư mục tương đối. can_builtin: engine có DLL này và được phép dùng
static int find_dll(const char *file, bool can_builtin, const Search *s, char *host, size_t cap,
                    const char *app_path, bool (*accept)(const char *)) {
    char d[4096]; int r = FOUND_NONE;
    u32 fl = search_flags(s ? s->flags : 0);
    pthread_mutex_lock(&dir_lock);
    #define TRY(dir) (!r && file_in((dir), file, host, cap, accept) ? (void)(r = FOUND_FILE) : (void)0)
    #define SYSTEM() do { if (!r && can_builtin) r = FOUND_BUILTIN; TRY("C:\\Windows\\System32"); } while (0)
    snprintf(d, sizeof(d), "%s", app_path ? app_path : main_module ? main_module->path : "");
    char *slash = strrchr(d, '\\');
    if (slash) slash[slash == d + 2 && d[1] == ':' ? 1 : 0] = 0;
    if (fl) {
        if ((fl & IN_DLL_DIR) && s && s->first) TRY(s->first);
        if (fl & IN_APP) TRY(d);
        if (fl & IN_USER) { if (dll_dir && *dll_dir) TRY(dll_dir); for (UserDir *u = user_dirs; u; u = u->next) TRY(u->path); }
        if (fl & IN_SYSTEM) SYSTEM();
    } else {
        TRY(s && s->first ? s->first : d);
        if (dll_dir && *dll_dir) TRY(dll_dir);
        SYSTEM();
        TRY("C:\\Windows");
        if (!dll_dir && !(s && s->flags & NO_CWD)) TRY(".");
        char *path = r ? NULL : env_dup("PATH");
        for (char *p = path, *e; p && !r; p = e) {
            e = strchr(p, ';');
            if (e) *e++ = 0;
            size_t len = strlen(p);
            if (len >= 2 && p[0] == '"' && p[len - 1] == '"') {
                p[len - 1] = 0;
                p++;
            }
            if (*p) TRY(p);
        }
        free(path);
    }
    #undef TRY
    #undef SYSTEM
    pthread_mutex_unlock(&dir_lock);
    return r;
}

// Như trên, nhưng tính cả DLL tích hợp ở đúng chỗ của System32: 1 là tệp, 2 là bản tích hợp
int pe_find_any32(const char *file, const char *app_path, const char *first, u32 flags, bool (*accept)(const char *), char *host, size_t cap) {
    char bare[64];
    base_name(file, bare, sizeof bare);
    char *dot = strrchr(bare, '.');
    if (dot && !strcmp(dot, ".dll")) *dot = 0;
    int policy = dll_policy(bare);
    bool have = !has_dir(file) && policy != USE_NOTHING && builtin_keys(bare);
    if (have && policy == USE_BUILTIN) return FOUND_BUILTIN;
    Search q = { first, flags & 0x3f00, false };
    return find_dll(file, have, &q, host, cap, app_path, accept);
}

bool pe_find_dll32(const char *file, const char *app_path, const char *first,
                   u32 flags, bool (*accept)(const char *), char *host, size_t cap) {
    // During initial PE32 binding, main_module has not yet been published.
    Search q = { first, flags & 0x1f00, false };
    return find_dll(file, false, &q, host, cap, app_path, accept) == FOUND_FILE;
}

// ======== ánh xạ một tệp ========

// Vùng cho module, bội của 64 KB như Windows. want = 0: đâu cũng được
static u8 *module_space(u64 want, u64 size) {
    size = (size + 0xffff) & ~0xffffull;
    if (want) {
        u8 *b = mmap((void *)want, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_FIXED_NOREPLACE, -1, 0);
        if (b == (u8 *)want) { ram_add(RAM_IMAGE, (i64)size); return b; }
        if (b != MAP_FAILED) munmap(b, size); // nhân cũ không biết cờ NOREPLACE
        return NULL;
    }
    u8 *big = mmap(NULL, size + 0x10000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (big == MAP_FAILED) return NULL;
    u8 *b = (u8 *)(((u64)big + 0xffff) & ~0xffffull);
    if (b > big) munmap(big, (size_t)(b - big));
    if (big + 0x10000 > b) munmap(b + size, (size_t)(big + 0x10000 - b));
    ram_add(RAM_IMAGE, (i64)size);
    return b;
}
static u8 *vg_module_space(u64 size) { return module_space(0, size); }

static bool relocate(Image *im, u64 delta) {
    Module *m = &im->m; Dir r = im->dir[5];
    for (u64 p = r.rva, end = (u64)r.rva + r.size; p + 8 <= end;) {
        u8 *h = at_rva(m, p, 8);
        if (!h) return false;
        u32 page = rd32(h), n = rd32(h + 4); u8 *v = at_rva(m, p, n);
        if (n < 8) break; // có trình nối để một khối rỗng ở cuối
        if (!v) return false;
        for (u32 q = 8; q + 2 <= n; q += 2) {
            u16 e = rd16(v + q); u64 at = (u64)page + (e & 0xfff); u8 *t;
            if (e >> 12 == 10) { if (!(t = at_rva(m, at, 8))) return false; wr64(t, rd64(t) + delta); }
            else if (e >> 12 == 3) { if (!(t = at_rva(m, at, 4))) return false; wr32(t, rd32(t) + (u32)delta); }
            else if (e >> 12) return false; // kiểu lạ: tệp hỏng hoặc không phải x64
        }
        p += n;
    }
    return true;
}
static void image_free(Image *im) { // chỉ khi chưa ai thấy ảnh này
    if (im->m.base) { u64 n = (im->m.size + 0xffff) & ~0xffffull; munmap((void *)im->m.base, n); ram_add(RAM_IMAGE, -(i64)n); }
    free(im->sec); free(im->sealed); free(im->pg); free(im);
}

static u32 other_machine(u16 k) { return k == 0x14c || k == 0x1c4 || k == 0xaa64 ? 216 : 193; } // máy mà Windows biết nhưng không chạy được ở đây
// Đọc header, không ánh xạ. Trả về mã lỗi Windows. pe nhận vị trí của "PE\0\0"
static u32 check_header(const u8 *f, u64 len, u32 *pe) {
    if (len < 0x40 || rd16(f) != 0x5a4d) return 193;
    u32 at = rd32(f + 0x3c);
    if (at < 4 || at > len || len - at < 0x18 || rd32(f + at) != 0x4550) return 193;
    if (rd16(f + at + 4) != 0x8664) return other_machine(rd16(f + at + 4)); // EXE 32 bit hoặc ARM
    if (len - at < 0x108 || rd16(f + at + 24) != 0x20b || rd16(f + at + 20) < 112) return 193;
    *pe = at;
    return 0;
}
// DLL .NET "AnyCPU" ghi trên đĩa là PE32 nhưng chỉ chứa IL. Bộ nạp x64 của Windows vẫn nhận: nó đổi header sang PE32+ và không chạy điểm vào,
// không nối mscoree. CoreCLR nạp mọi assembly theo cách này. Trả về bản đã đổi (malloc), NULL nếu tệp không thuộc loại đó.
static u8 *il_image(int fd, u64 *len, bool exe) { // exe: EXE đánh dấu "ưu tiên 32 bit" thì chạy thành tiến trình 32 bit như trên Windows x64
    u8 h[0x400]; u32 at, n, grow = 0x200;
    if (*len < sizeof h || *len > 1u << 30 || pread(fd, h, sizeof h, 0) != (ssize_t)sizeof h || rd16(h) != 0x5a4d || (at = rd32(h + 0x3c)) > sizeof h - 0x1f8) return NULL;
    const u8 *nt = h + at, *o = nt + 24; u32 rva = rd32(o + 96 + 8 * 14), off = 0;
    if (rd32(nt) != 0x4550 || rd16(nt + 4) != 0x14c || rd16(nt + 20) != 224 || rd16(o) != 0x10b || rd32(o + 92) != 16 || !rva || (n = rd16(nt + 6)) > 16 || at + 248 + 40 * n > sizeof h) return NULL;
    for (u32 k = 0; k < n; k++) { const u8 *s = o + 224 + 40 * k; if (rva - rd32(s + 12) < rd32(s + 16)) off = rva - rd32(s + 12) + rd32(s + 20); }
    u8 cor[24];
    if (!off || pread(fd, cor, 24, off) != 24 || (rd32(cor + 16) & 0x20003) == 3 || (exe && (rd32(cor + 16) & 0x20002) == 0x20002) || !(rd32(cor + 16) & 1)) return NULL; // ILONLY, và không đòi 32 bit
    if (rd32(o + 60) > *len || grow + rd32(o + 60) < at + 264 + 40 * n) return NULL; // cỡ header do tệp khai: phải chứa đủ bảng section và nằm trong tệp
    u8 *b = malloc(*len + grow); // chừa chỗ cho header dài thêm: mọi phần dữ liệu lùi lại
    if (!b || pread(fd, b + grow, *len, 0) != (ssize_t)*len) { free(b); return NULL; }
    memcpy(b, h, at + 24);
    u8 *q = b + at, *w = q + 24;
    wr16(q + 4, 0x8664); wr16(q + 20, 240); wr16(q + 22, rd16(nt + 22) & ~0x100);
    memcpy(w, o, 24); wr16(w, 0x20b); wr32(w + 16, 0); wr64(w + 24, rd32(o + 28)); memcpy(w + 32, o + 32, 40);
    for (int k = 0; k < 4; k++) wr64(w + 72 + 8 * k, rd32(o + 72 + 4 * k));
    wr32(w + 104, rd32(o + 88)); wr32(w + 108, 16); memcpy(w + 112, o + 96, 128);
    static const u8 drop[] = { 1, 5, 12 };                                      // hàm nhập, bảng dời chỗ, IAT: chỉ phục vụ đoạn mã x86 gọi mscoree
    for (int k = 0; k < 3; k++) wr64(w + 112 + 8 * drop[k], 0);
    memcpy(w + 240, o + 224, 40 * n); memset(w + 240 + 40 * n, 0, (size_t)(b + grow + rd32(o + 60) - (w + 240 + 40 * n)));
    for (u32 k = 0; k < n; k++) if (rd32(w + 240 + 40 * k + 20)) wr32(w + 240 + 40 * k + 20, rd32(w + 240 + 40 * k + 20) + grow);
    wr32(w + 60, rd32(o + 60) + grow);
    *len += grow;
    return b;
}
// Ánh xạ tệp vào bộ nhớ và dời địa chỉ. Chưa nối hàm nhập.
// DLL nhúng: có ảnh PE x64 thật nằm trong engine (nt_msvcp_anh.c), nạp như một tệp đi kèm chương trình
extern const u8 *pe_nhung(const char *bare, u32 *size) __attribute__((weak));
static Image *map_image(const char *host, const u8 *mem, u32 mem_size, u32 *err, bool data) { // mem khác NULL: đọc từ bộ nhớ, host là tên Windows. data: chỉ xem tài nguyên, của máy nào cũng được
    *err = 126;
    struct stat st = { 0 };
    int fd = mem ? -1 : open(host, O_RDONLY | O_CLOEXEC);
    if (!mem && (fd < 0 || fstat(fd, &st))) { if (fd >= 0) close(fd); return NULL; }
    u64 len = mem ? mem_size : (u64)st.st_size;
    PeInput input;
    u8 *il = mem || WOW_ON || data ? NULL : il_image(fd, &len, false);
    *err = pe_in_begin(&input, il ? -1 : fd, il ? il : mem, len, data ? 2 : 0);
    bool pe32 = data && *err == 193 && !(*err = pe_in_begin(&input, fd, mem, len, 3));
    if (*err) { if (fd >= 0) close(fd); free(il); return NULL; }
    *err = 193; // không phải chương trình Win64 hợp lệ
    Image *im = calloc(1, sizeof(*im)); u32 pe = input.offset;
    if (!im) die("hết bộ nhớ");
    const u8 *nt = input.nt, *o = nt + 24, *s = o + rd16(nt + 20);
    u32 sections = rd16(nt + 6), size = rd32(o + 56), headers = rd32(o + 60), flags = rd16(nt + 22), align = rd32(o + 32), entry = rd32(o + 16), dirs = rd32(o + (pe32 ? 92 : 108)), dir_at = pe32 ? 96 : 112;
    u64 want = pe32 ? rd32(o + 28) : rd64(o + 24), table = (u64)pe + input.header;
    if (!size || size > 0x7fffffff || !sections || sections > 96 || table > len || table > size || headers > size || pe + 0x108ull > size || want & 0xffff || entry >= size) goto bad;
    u64 copy = headers > table ? headers : table;
    if (copy < pe + 0x108ull) copy = pe + 0x108ull;
    if (copy > len) copy = len;
    u8 *b = want >= 0x10000 && want < 0x7fff00000000ull ? module_space(want, size) : NULL;
    if (!b && !(b = module_space(0, size))) { *err = 8; goto bad; }
    im->m.base = (u64)b; im->m.size = size;
    if (align < 0x1000) copy = len < size ? len : size; // flat image
    if (!pe_in_headers(&input, b, (size_t)copy)) goto bad;
    im->sec = calloc(sections, sizeof(Sec)); im->sec_n = (int)sections;
    if (!im->sec) die("hết bộ nhớ");
    for (u32 k = 0; k < sections; k++, s += 40) {
        u64 va = rd32(s + 12), raw = rd32(s + 16), at = rd32(s + 20), vs = rd32(s + 8);
        if (!vs) vs = raw;
        if (va >= size ? vs != 0 : vs > size - va) goto bad;
        im->sec[k] = (Sec){ (u32)va, (u32)vs, rd32(s + 36) };
        if (align < 0x1000 || !raw || va >= size) continue;
        at &= ~0x1ffull;
        if (raw > ((vs + 0xfff) & ~0xfffull)) raw = (vs + 0xfff) & ~0xfffull;
        if (at >= len || raw > len - at + 0x1ff) goto bad; // tệp bị cắt cụt. Thiếu phần đệm cuối tệp thì bỏ qua
        if (raw > len - at) raw = len - at;
        if (raw > size - va) raw = size - va;
        if (!pe_in_copy(&input, b + va, at, (size_t)raw)) goto bad;
    }
    if (dirs > 16) dirs = 16;
    if (rd16(nt + 20) < dir_at + 8 * dirs) dirs = (rd16(nt + 20) - dir_at) / 8;
    for (u32 k = 0; k < dirs; k++) im->dir[k] = (Dir){ rd32(o + dir_at + 8 * k), rd32(o + dir_at + 4 + 8 * k) };
    im->stamp = rd32(nt + 8); im->stack = rd64(o + 72); im->subsystem = rd16(o + 68); im->sub_major = rd16(o + 48); im->sub_minor = rd16(o + 50);
    if (il) { want = (u64)b; wr64(b + pe + 24 + 24, want); } // không có địa chỉ nào phải dời
    if ((u64)b != want && !data) {
        // Không có bảng dời chỗ mà cũng không khai là đã bỏ đi: DLL không cần sửa địa chỉ nào (DLL tài nguyên)
        if (flags & 1 || (!im->dir[5].rva && !(flags & 0x2000))) { *err = 487; goto bad; }
        if (im->dir[5].rva && !relocate(im, (u64)b - want)) goto bad;
        wr64(b + pe + 24 + 24, (u64)b); // ImageBase trong header theo chỗ nằm thật
    }
    pe_in_end(&input, true);
    if (fd >= 0) close(fd);
    free(il);
    im->m.entry = entry ? (u64)b + entry : 0;
    im->is_dll = (flags & 0x2000) != 0; // IMAGE_FILE_DLL
    im->m.refs = 1;
    im->tls_index = -1;
    im->dev = st.st_dev; im->ino = st.st_ino;
    if (mem) snprintf(im->m.path, sizeof(im->m.path), "%s", host);
    else path_win(host, im->m.path, sizeof(im->m.path));
    base_name(im->m.path, im->m.name, sizeof(im->m.name));
    *err = 0;
    return im;
bad:
    pe_in_end(&input, false);
    if (fd >= 0) close(fd);
    free(il);
    image_free(im);
    return NULL;
}
// Cho CreateProcess và GetBinaryType: 0 là EXE x64 chạy được. subsystem: 2 cửa sổ, 3 console
extern int wow_load(const char *host, Module *m, u32 *subsystem) __attribute__((weak)); // nt_wow.c: nạp EXE 32 bit; 0 nếu không phải
u32 pe_probe(const char *host, u32 *subsystem) {
    u8 h[4096]; int fd = open(host, O_RDONLY | O_CLOEXEC); u32 pe = 0, e = 0;
    if (fd < 0) return 2;
    struct stat st; ssize_t n = pread(fd, h, sizeof(h), 0);
    if (n < 0 || fstat(fd, &st) || !S_ISREG(st.st_mode)) e = 5;
    else if (n >= 0x40 && rd16(h) == 0x5a4d && rd32(h + 0x3c) > sizeof(h) - 0x108) { // vỏ DOS dài
        u8 t[0x108]; u32 at = rd32(h + 0x3c);
        if (pread(fd, t, sizeof(t), at) != (ssize_t)sizeof(t) || rd32(t) != 0x4550) e = 193;
        else if (rd16(t + 4) != 0x8664 && !(wow_load && rd16(t + 4) == 0x14c)) e = other_machine(rd16(t + 4));
        else { if (rd16(t + 22) & 0x2000) e = 193; if (subsystem) *subsystem = rd16(t + 24 + 68); }
    } else if (wow_load && n >= 0x40 && rd16(h) == 0x5a4d && rd32(h + 0x3c) + 0x108ull <= (u64)n && rd32(h + rd32(h + 0x3c)) == 0x4550 && rd16(h + rd32(h + 0x3c) + 4) == 0x14c) { // PE32: phần 32 bit chạy nó
        pe = rd32(h + 0x3c); if (rd16(h + pe + 22) & 0x2000) e = 193; if (subsystem) *subsystem = rd16(h + pe + 24 + 68);
    } else if (!(e = check_header(h, (u64)n, &pe))) { if (rd16(h + pe + 22) & 0x2000) e = 193; if (subsystem) *subsystem = rd16(h + pe + 24 + 68); } // DLL không chạy được
    close(fd);
    if (e == 193 && n >= 2 && rd16(h) == 0x5a4d && !pe && !(n >= 0x40 && rd32(h + 0x3c) + 4ull <= (u64)n && rd32(h + rd32(h + 0x3c)) == 0x4550)) e = 216; // có MZ mà không có đầu PE: chương trình DOS 16 bit. Windows 11 trả 216 cả với tệp chữ mang đuôi .exe, nhưng bản thử proc.exe đi kèm chờ 193
    return e;
}

// ======== TLS tĩnh ========

enum { TLS_MAX = 1024 };
static Image *tls_mods[TLS_MAX];
static int tls_count;
typedef struct Attached { Thread *t; u64 *vec; struct Attached *next; } Attached;
static Attached *attached;
static pthread_mutex_t attached_lock = PTHREAD_MUTEX_INITIALIZER;

static bool tls_block(u64 *vec, Image *im) {
    void *p = NULL;
    if (posix_memalign(&p, 64, im->tls_bytes + im->tls_zero + 64)) return false;
    memcpy(p, im->tls_init, im->tls_bytes);
    memset((u8 *)p + im->tls_bytes, 0, im->tls_zero);
    atomic_store((_Atomic u64 *)&vec[im->tls_index], (u64)p);
    return true;
}
static u32 tls_register(Image *im) { // mã lỗi Windows
    Dir t = im->dir[9]; u8 *d = t.rva ? at_rva(&im->m, t.rva, 40) : NULL; u32 err = 0;
    if (!t.rva) return 0;
    if (!d) return 193;
    u64 from = rd64(d), to = rd64(d + 8), index = rd64(d + 16);
    if (to < from || (to > from && !in_image(&im->m, from, to - from)) || rd32(d + 32) > 1u << 28 || (index && !in_image(&im->m, index, 4))) return 193;
    im->tls_init = (u8 *)from; im->tls_bytes = to - from; im->tls_zero = rd32(d + 32); im->tls_callbacks = rd64(d + 24);
    pthread_mutex_lock(&attached_lock);
    int k = !im->exe; while (k < tls_count && tls_mods[k]) k++; // chỗ của DLL đã gỡ thì dùng lại. Số 0 luôn để cho EXE: Visual C++ (/GL) viết cứng số đó vào mã của EXE, mà DLL lại đăng ký trước
    if (k == TLS_MAX) err = 8;
    else {
        im->tls_index = k;
        if (index) wr32((void *)index, (u32)k);
        for (Attached *a = attached; a && !err; a = a->next) if (!tls_block(a->vec, im)) err = 8; // luồng đang sống cũng phải có ngay
        tls_mods[k] = im; if (k >= tls_count) tls_count = k + 1;
    }
    pthread_mutex_unlock(&attached_lock);
    return err;
}
static void tls_forget(Image *im) {
    if (im->tls_index < 0) return;
    pthread_mutex_lock(&attached_lock);
    tls_mods[im->tls_index] = NULL;
    for (Attached *a = attached; a; a = a->next) free((void *)atomic_exchange((_Atomic u64 *)&a->vec[im->tls_index], 0));
    pthread_mutex_unlock(&attached_lock);
    im->tls_index = -1;
}
static void tls_attach(Thread *t) {
    Attached *a = calloc(1, sizeof(*a));
    if (a) a->vec = calloc(TLS_MAX, 8);
    if (!a || !a->vec) die("hết bộ nhớ cho TLS");
    a->t = t;
    pthread_mutex_lock(&attached_lock);
    for (int k = 0; k < tls_count; k++) if (tls_mods[k] && !tls_block(a->vec, tls_mods[k])) die("hết bộ nhớ cho TLS");
    a->next = attached; attached = a;
    *(u64 *)(t->teb + TEB_TLS) = (u64)a->vec;
    pthread_mutex_unlock(&attached_lock);
}
static void tls_detach(Thread *t) {
    pthread_mutex_lock(&attached_lock);
    for (Attached **p = &attached; *p; p = &(*p)->next) if ((*p)->t == t) {
        Attached *a = *p; *p = a->next;
        for (int k = 0; k < tls_count; k++) free((void *)a->vec[k]);
        *(u64 *)(t->teb + TEB_TLS) = 0;
        free(a->vec); free(a);
        break;
    }
    pthread_mutex_unlock(&attached_lock);
}
void modules_forget(Thread *t);
void modules_forget(Thread *t) { tls_detach(t); } // luồng bị TerminateThread: gỡ mà không gọi DllMain
// Luồng dừng giữa DllMain (TerminateThread, hay ExitThread gọi trong đó) còn cầm khóa bộ nạp: không trả thì mọi luồng mở sau đó kẹt mãi.
// Khóa đệ quy: không phải chủ thì unlock báo EPERM và không đụng gì.
void modules_unlock(void);
void modules_unlock(void) { while (!pthread_mutex_unlock(&load_lock)) {} }
static void nothing(Cpu *c, void *out) { (void)c; (void)out; }
static Thread *_Atomic closing; // luồng đang đóng tiến trình: từ lúc đó không luồng nào khác được mở hay đóng thêm
// Dừng mọi luồng khác của chương trình ở ranh giới lệnh, để DllMain lúc đóng tiến trình chạy một mình như trên Windows
void threads_freeze(void) {
    extern u32 thread_suspend(void *o) __attribute__((weak));
    extern int thread_peek(void *o, void *out, void (*copy)(Cpu *, void *)) __attribute__((weak));
    void *list[256]; int n = 0;
    if (!thread_suspend || !thread_peek || !self) return;
    atomic_store(&closing, self);
    pthread_mutex_lock(&load_lock); // như Windows: giữ khóa bộ nạp trước, để không luồng nào bị dừng khi đang ở giữa DllMain
    pthread_mutex_lock(&attached_lock);
    for (Attached *a = attached; a && n < 256; a = a->next) if (a->t != self && a->t->obj) { thread_suspend(a->t->obj); list[n++] = obj_ref(a->t->obj); }
    pthread_mutex_unlock(&attached_lock);
    for (int k = 0; k < n; k++) { thread_peek(list[k], NULL, nothing); obj_put(list[k]); } // chờ tới khi nó đứng yên hoặc đang nằm trong một hàm C
}

// ======== DllMain ========

static bool notify(Thread *t, Image *im, u32 reason, bool fixed) { // fixed: nạp cùng EXE, hoặc đóng vì tiến trình thoát
    u64 a[3] = { im->m.base, reason, fixed && reason < 2 };
    for (u64 p = im->tls_callbacks; p && in_image(&im->m, p, 8) && rd64((void *)p); p += 8) guest_call(&t->cpu, rd64((void *)p), 3, a);
    if (im->exe || im->m.builtin || !im->m.entry || (im->quiet && reason >= 2)) return true;
    return (u32)guest_call(&t->cpu, im->m.entry, 3, a) != 0 || reason != 1;
}
static u8 *ldr;
static u64 ldr_heads[32][2];                  // bảng băm theo tên của bộ nạp
extern void wow_ldr_add(const Module *m) __attribute__((weak));
extern void wow_ldr_del(u32 base) __attribute__((weak));
static void list_add(u64 head, u64 at) { u64 last = *(u64 *)(head + 8); *(u64 *)at = head; *(u64 *)(at + 8) = last; *(u64 *)(head + 8) = at; *(u64 *)last = at; }
static void init_add(Image *im) {
    Image **p = &init_first;
    while (*p) p = &(*p)->next_init;
    im->next_init = NULL; *p = im;
    if (im->ldr && !im->exe) { list_add((u64)ldr + 0x30, (u64)im->ldr + 0x20); *(u32 *)(im->ldr + 0x68) |= 0x80000; }
}
static void pending_del(Image *im) {
    for (Image **p = &pending_first; *p; p = &(*p)->next_pending) if (*p == im) { *p = im->next_pending; break; }
    im->pending = false;
}
static void init_del(Image *im) {
    for (Image **p = &init_first; *p; p = &(*p)->next_init) if (*p == im) { *p = im->next_init; break; }
    if (im->ldr) { u64 *l = (u64 *)(im->ldr + 0x20); if (l[0]) { *(u64 *)l[1] = l[0]; *(u64 *)(l[0] + 8) = l[1]; l[0] = l[1] = 0; } }
}
// DLL phụ thuộc trước, rồi tới nó. false: có DllMain từ chối, *bad là tên
static bool start_image(Thread *t, Image *im, bool fixed, const char **bad) {
    if (im->started || im->unresolved) return true;
    im->started = true; // đặt trước: hai DLL có thể cần lẫn nhau
    for (int k = 0; k < im->dep_n; k++) if (!start_image(t, IMG(im->deps[k]), fixed, bad)) return false;
    init_add(im);
    log_api("DllMain %s", im->m.name);
    if (notify(t, im, 1, fixed)) return true;
    *bad = im->m.name;
    notify(t, im, 0, fixed);
    init_del(im); im->started = false;
    return false;
}
// Chạy DllMain cho các DLL được nạp vì hàm chuyển tiếp. Giữ load_lock
static void start_pending(void) {
    const char *bad = "?";
    while (self && pending_first) {
        Image *im = pending_first;
        pending_first = im->next_pending; im->pending = false;
        if (!start_image(self, im, false, &bad)) log_api("DllMain của %s trả về 0", bad);
    }
}
extern void wow_attach(Thread *t, u32 reason) __attribute__((weak));
void modules_attach(Thread *t, u32 reason) {
    if (WOW_ON) { wow_attach(t, reason); if (reason == 3) gui_thread_exit(t); return; }
    if (atomic_load(&closing) && atomic_load(&closing) != t) for (;;) pause();
    if (reason == 1 || reason == 2) tls_attach(t);
    pthread_mutex_lock(&load_lock);
    if (reason == 1) {
        const char *bad = "?";
        start_pending();
        if (!start_image(t, IMG(main_module), true, &bad)) { fprintf(stderr, "vigil: %s không khởi động được\n", bad); process_exit(0xC0000142); }
    } else {
        int n = 0; for (Image *i = init_first; i; i = i->next_init) n++;
        Image **list = malloc(((size_t)n + 1) * sizeof(*list));
        if (!list) die("hết bộ nhớ");
        n = 0; for (Image *i = init_first; i; i = i->next_init) list[n++] = i;
        if (reason == 2) { for (int k = 0; k < n; k++) notify(t, list[k], 2, false); }
        else for (int k = n; k--;) notify(t, list[k], reason, true);
        free(list);
    }
    pthread_mutex_unlock(&load_lock);
    if (reason == 3) { gui_thread_exit(t); tls_detach(t); }
}

// ======== nạp và nối ========

static u32 missing_functions;
static bool check_mode;
// Chỉ dùng khi nối bảng nhập: hàm có thật nhưng engine xếp ở bảng của DLL họ hàng
static u64 near_proc(const char *name) {
    static const char *const near[] = { "kernel32", "ntdll", "advapi32", "user32", "gdi32", "ole32", "shlwapi", "shell32", "crt", "vcruntime140", "winmm", "version", "psapi", "bcrypt", "oleaut32", "secur32", "bcryptprimitives", "shcore", "comctl32", "rpcrt4", "cfgmgr32", "powrprof", "userenv" };
    u64 v;
    if (starts(name, "_o_")) return api_address("crt", name + 3); // api-ms-win-crt-private
    for (size_t k = 0; k < sizeof(near) / sizeof(*near); k++) if ((v = api_address(near[k], name))) return v;
    return 0;
}
static bool import_one(Module *from, Module *dll, const char *dll_name, u64 entry, u64 *out) { // false: bảng nhập hỏng
    const u8 *h = entry >> 63 ? NULL : at_rva(from, entry, 3); const char *name = h ? str_rva(from, entry + 2) : NULL;
    if (!(entry >> 63) && !name) return false;
    u64 v = find_export(dll, name, (u16)entry, h ? rd16(h) : -1, 0);
    if (!v && name && !dll->builtin && IMG(dll)->key) v = module_proc(dll, name, 0);
    if (!v && dll->builtin && name) {
        if (!(v = module_proc(dll, name, 0)) && !strict_dll && (v = near_proc(name))) log_api("%s nhập %s.%s: lấy ở DLL khác", from->name, dll_name, name);
    }
    if ((*out = v)) return true;
    missing_functions++;
    char shown[32];
    if (!name) snprintf(shown, sizeof(shown), "#%u", (u16)entry);
    if (strict_dll && !check_mode) {
        const char *symbol = name ? name : shown;
#ifdef __ANDROID__
        __android_log_print(ANDROID_LOG_WARN, "VigilDLL", "import %.100s -> %.100s.%.160s error=%u", from->name, dll_name, symbol, name ? 127u : 182u);
#endif
        if (opt_on(OPT_MISSING)) missing_symbol("import", dll_name, name, (u16)entry, from);
        if (self) log_api("DLL import: %s -> %s.%s (error %u)", from->name, dll_name, symbol, name ? 127u : 182u);
        else fprintf(stderr, "vigil: %s -> %s.%s missing\n", from->name, dll_name, symbol);
        return true; // zero address distinguishes a missing export from an invalid PE
    }
    const char *keep = strdup(name ? name : shown);
    if (opt_on(OPT_MISSING)) missing_symbol("import", dll_name, keep, 0, from);
    if (check_mode) printf("  thiếu %s.%s\n", dll_name, keep);
    log_api("%s cần %s.%s, engine chưa có", from->name, dll_name, keep);
    *out = native_stub(strdup(dll_name), keep, NULL); // chỉ dừng nếu chương trình thật sự gọi tới
    return true;
}
static void release(Image *im);
static void dep_add(Image *im, Module *x) {
    Module **more = realloc(im->deps, ((size_t)im->dep_n + 1) * sizeof(*more));
    if (!more) die("hết bộ nhớ");
    im->deps = more; im->deps[im->dep_n++] = x;
}
static u32 bind_imports(Image *im, const Search *s, int depth) { // mã lỗi Windows
    Module *m = &im->m; Dir t = im->dir[1]; u32 err = 0;
    if (!t.rva) return 0;
    for (u64 at = t.rva;; at += 20) {
        u8 *d = at_rva(m, at, 20);
        if (!d) return 193;
        u32 name = rd32(d + 12), iat = rd32(d + 16), look = rd32(d) ? rd32(d) : iat;
        if (!name) return 0;
        if (!iat) return 0;
        const char *dll = str_rva(m, name);
        if (!dll || !*dll) return 193;
        Module *x = load(dll, s, &err, depth + 1);
        if (!x) {
#ifdef __ANDROID__
            if (strict_dll) __android_log_print(ANDROID_LOG_WARN, "VigilDLL", "dependency %.100s -> %.100s error=%u", m->name, dll, (unsigned)(err ? err : 126));
#endif
            if (self) log_api("DLL dependency: %s -> %s (error %u)", m->name, dll, (unsigned)(err ? err : 126));
            if (check_mode) printf("  thiếu cả thư viện %s\n", dll);
            else if (!self) fprintf(stderr, err == 193 || err == 216 ? "vigil: %s không phải DLL x64 hợp lệ\n" : "vigil: không tìm thấy %s\n", dll); // lúc mở EXE; sau đó thì LoadLibrary tự báo lỗi
            if (!check_mode) return err ? err : 126;
            missing_functions++;
            continue;
        }
        dep_add(im, x);
        for (u64 k = 0;; k += 8) {
            u8 *from = at_rva(m, look + k, 8), *to = at_rva(m, iat + k, 8); u64 v, got;
            if (!from || !to) return 193;
            if (!(v = rd64(from))) break;
            if (!import_one(m, x, dll, v, &got)) return 193;
            if (!got) return v >> 63 ? 182 : 127;
            wr64(to, got);
        }
    }
}
// Chỉ nhận vùng mã có sẵn, không cho ghi. Chép bảng trước khi khách chạy.
static Marks *read_marks(Image *im) {
    Module *m = &im->m;
    u32 size = 0;
    const u8 *cfg = pe_dir(m, 10, &size);
    if (!cfg || size < 0x108 || rd32(cfg) < 0x108 || rd32(cfg) > size) return NULL;
    u64 va = rd64(cfg + 0x100);
    if (!in_image(m, va, 24)) return NULL;
    const u8 *h = (const u8 *)va;
    u32 version = rd32(h + 4), a = rd32(h + 8), na = rd32(h + 12), b = rd32(h + 16), nb = rd32(h + 20);
    if (rd32(h) != 24 || !(version == 1 || version == 0x10001 || version == 0x80028002 || version == 0x80038003)) return NULL;
    if ((na & 3) || !nb || (nb & 7) || ((a == 0) != (na == 0)) || !b || (a && !at_rva(m, a, na)) || !at_rva(m, b, nb)) return NULL;
    if (na && (u64)a < (u64)b + nb && (u64)b < (u64)a + na) return NULL;
    size_t pages = (m->size + 4095) >> 12;
    Marks *t = calloc(1, sizeof *t + pages * 8 + na + nb);
    if (!t) return NULL;
    t->points = (u32 *)(t->pages + pages); t->np = na / 4;
    t->ranges = t->points + t->np; t->nr = nb / 8;
    if (na) memcpy(t->points, (void *)(m->base + a), na);
    memcpy(t->ranges, (void *)(m->base + b), nb);
    u32 end = 0, j = 0;
    for (u32 k = 0; k < t->nr; k++) {
        u32 r = t->ranges[2*k], n = t->ranges[2*k+1];
        if (!r || !n || r < end || !at_rva(m, r, n)) goto bad;
        end = r + n;
        int s = 0;
        for (; s < im->sec_n; s++) {
            Sec sec = im->sec[s];
            if ((sec.flags & 0xa0000000u) == 0x20000000 && r >= sec.va && end <= sec.va + sec.size) break;
        }
        if (s == im->sec_n) goto bad;
        while (j < t->np && t->points[j] < end) {
            if (t->points[j] < r || (j && t->points[j] <= t->points[j-1])) goto bad;
            j++;
        }
        for (u32 p = r >> 12; p <= (end-1) >> 12; p++)
            if (!t->pages[p]) t->pages[p] = cache_hash(7, (void *)(m->base + p*4096ull), 4096);
    }
    if (j != t->np) goto bad;
    t->key = cache_hash(cache_hash(9, h, 24), t->points, (size_t)na + nb) | 1;
    return t;
bad:
    free(t);
    return NULL;
}

static u32 upper_mark(const u32 *v, u32 n, u32 step, u32 x) {
    u32 l = 0;
    while (l < n) {
        u32 mid = l + (n-l)/2;
        if (v[mid*step] <= x) l = mid+1;
        else n = mid;
    }
    return l;
}

// len = 0 kiểm lại cả trang một lần khi dựng khối hoặc đọc bản lưu.
u64 pe_mark(u64 pc, u32 len) {
    Module *m = module_at(pc);
    if (!m || m->builtin) return 0;
    u32 r = (u32)(pc - m->base), page = r >> 12;
    u64 result = 0;
    pthread_mutex_lock(&mark_mu);
    Marks *t = IMG(m)->marks;
    if (t && t->pages[page]) {
        if (!len) {
            if (cache_hash(7, (void *)(pc & ~4095ull), 4096) != t->pages[page]) t->pages[page] = 0;
            else result = t->key;
        } else {
            u32 k = upper_mark(t->ranges, t->nr, 2, r);
            if (k && (u64)r + len <= t->ranges[2*k-2] + t->ranges[2*k-1]) {
                u32 j = upper_mark(t->points, t->np, 1, r);
                result = j && t->points[j-1] == r ? MARK_ORDERED : MARK_PLAIN;
            }
        }
    }
    pthread_mutex_unlock(&mark_mu);
    return result;
}

void pe_mark_drop(u64 first, u64 last) {
    pthread_mutex_lock(&mark_mu);
    for (Module *m = atomic_load((Module *_Atomic *)&modules); m; m = m->next) {
        u64 lo = m->base >> 12, hi = (m->base + m->size - 1) >> 12;
        if (m->builtin || last < lo || first > hi || !IMG(m)->marks) continue;
        u64 start = first > lo ? first - lo : 0, stop = last < hi ? last - lo : hi - lo;
        memset(IMG(m)->marks->pages + start, 0, (stop - start + 1) * 8);
    }
    pthread_mutex_unlock(&mark_mu);
}

static void protect_sections(Image *im) {
    Marks *marks = opt_on(OPT_CPU_MARK) ? read_marks(im) : NULL;
    u32 old;
    for (int k = 0; k < im->sec_n; k++) {
        Sec s = im->sec[k];
        if (!(s.flags >> 31) && s.size && !(s.va & 0xfff)) vm_protect(im->m.base + s.va, s.size, s.flags >> 29 & 1 ? 0x20 : 0x02, &old);
    }
    if (marks) {
        pthread_mutex_lock(&mark_mu);
        im->marks = marks;
        pthread_mutex_unlock(&mark_mu);
    }
}
static void ldr_add(Image *im);
static void ldr_del(Image *im);
static void dll_notice(Image *im, u32 reason);

static void unlink_image(Image *im) {
    for (Module **p = &modules; *p; p = &(*p)->next) if (*p == &im->m) { atomic_store((Module *_Atomic *)p, im->m.next); break; }
    im->linked = false;
}
// Bỏ hẳn một ảnh đọc từ tệp. Vỏ Image để lại: luồng khác có thể đang đi qua danh sách module
// Keep copied labels only. Never follow a released Image from the exception path.
static struct { u64 base, size; char name[64]; } retired[32];
static unsigned retired_next;
void history_retired_image(u64 pc, char *out, size_t cap) {
    if (pthread_mutex_trylock(&mark_mu)) { snprintf(out, cap, "busy"); return; }
    snprintf(out, cap, "none");
    for (unsigned i = 0; i < 32; ++i) {
        unsigned slot = (retired_next - 1 - i) % 32;
        if (pc - retired[slot].base < retired[slot].size) {
            snprintf(out, cap, "%s", retired[slot].name);
            break;
        }
    }
    pthread_mutex_unlock(&mark_mu);
}
static void discard(Image *im) {
    pthread_mutex_lock(&mark_mu);
    if (getenv("VIGIL_HISTORY")) {
        unsigned slot = retired_next++ % 32;
        retired[slot].base = im->m.base;
        retired[slot].size = im->m.size;
        snprintf(retired[slot].name, sizeof retired[slot].name, "%s", im->m.name);
    }
    free(im->marks); im->marks = NULL;
    pthread_mutex_unlock(&mark_mu);
    init_del(im); pending_del(im);
    vm_jit_pin(true);
    unlink_image(im);
    vm_smc_reset(im->m.base, im->m.base + im->m.size);
    vm_jit_forget();
    free(im->sealed); im->sealed = NULL;
    vm_jit_pin(false);
    ldr_del(im); tls_forget(im);
    Module **deps = im->deps; int n = im->dep_n;
    im->deps = NULL; im->dep_n = 0;
    code_changed(im->m.base, im->m.size);
    vm_jit_pin(true);
    munmap((void *)im->m.base, (im->m.size + 0xffff) & ~0xffffull);
    vm_jit_pin(false);
    ram_add(RAM_IMAGE, -(i64)((im->m.size + 0xffff) & ~0xffffull));
    for (int k = 0; k < n; k++) release(IMG(deps[k]));
    free(deps);
}
static void release(Image *im) { // bỏ một lượt giữ
    if (im->exe || im->m.refs <= 0 || --im->m.refs > 0) return;
    if (im->m.builtin) { // ảnh nằm lại trong bộ nhớ, chỉ rời danh sách như Windows gỡ DLL
        dll_notice(im, 2);
        init_del(im); unlink_image(im); ldr_del(im);
        for (int k = 0; k < im->dep_n; k++) release(IMG(im->deps[k]));
        im->dep_n = 0;
        return;
    }
    if (im->started && im->retain_until_detach) {
        im->m.refs = 1;
        if (getenv("VIGIL_HISTORY"))
            fprintf(stderr, "[R1821] pid=%d retained telemetry.dll for launcher lifetime\n", getpid());
        return;
    }
    if (im->started && self) notify(self, im, 0, false);
    if (im->noticed) dll_notice(im, 2);
    im->started = false;
    discard(im);
}

// DLL hệ thống mà DLL này nhập sẵn trên Windows, và chương trình hay hỏi bằng GetModuleHandle
static const char *const system_deps[][2] = { { "d3d11", "dxgi" }, { "d3d10", "dxgi" }, { "d3d10_1", "dxgi" }, { "d3d10core", "dxgi" }, { "dwmapi", "user32" }, { "user32", "gdi32" }, { "comctl32", "user32" }, { "shell32", "user32" }, { "winmm", "user32" } };
void pe_release(Module *m) { pthread_mutex_lock(&load_lock); release(IMG(m)); pthread_mutex_unlock(&load_lock); }
static Module *link_builtin(const char *bare) {
    const char *family = bare;
    if (!strcmp(bare, "comctl32") && act_controls_v6 && act_controls_v6()) bare = "comctl32v6";
    Image *im = builtin_image(bare);
    if (!im) return NULL;
    if (im->m.refs < PINNED) im->m.refs++;
    if (!im->linked) { // dsound tự giữ mình lại sau lần nạp đầu, vì luồng trộn tiếng còn chạy
        im->m.refs = !strcmp(bare, "dsound") ? PINNED : 1; link_module(&im->m); ldr_add(im);
        for (size_t k = 0; k < sizeof system_deps / sizeof *system_deps; k++) if (!strcmp(system_deps[k][0], family)) {
            char file[64]; snprintf(file, sizeof file, "%s.dll", system_deps[k][1]);
            Module *x = module_find(file);
            if (x) x->refs++; else x = link_builtin(system_deps[k][1]);
            if (x) dep_add(im, x);
        }
        init_add(im); dll_notice(im, 1);
    }
    return &im->m;
}

// A failed resource lookup must never retry as an unrestricted executable
// load. Only synthetic native modules can be supplied without a backing file.
Module *pe_builtin_fallback(const char *file, u32 flags) {
    if (has_dir(file) || strlen(file) >= 59) return NULL;
    char bare[64];
    base_name(file, bare, sizeof bare);
    if (is_api_set(bare)) {
        const char *host = api_set_host(bare);
        if (!host) return NULL;
        snprintf(bare, sizeof bare, "%s.dll", host);
    }
    char *dot = strrchr(bare, '.');
    if (dot && !strcmp(dot, ".dll")) *dot = 0;
    else if (!builtin_keys(bare)) return NULL;
    pthread_mutex_lock(&load_lock);
    int policy = dll_policy(bare);
    Module *m = NULL;
    if (policy != USE_NOTHING && (pe_search_system(flags) || policy == USE_BUILTIN))
        m = link_builtin(bare);
    pthread_mutex_unlock(&load_lock);
    return m;
}

const char *pe_sxs_path(const char *name, char *buf, size_t cap) {
    char file[64], bare[64];
    if (!act_dll_path || !*name || has_dir(name) || strlen(name) > 58) return NULL;
    base_name(name, file, sizeof file); snprintf(bare, sizeof bare, "%s", file);
    char *dot = strrchr(bare, '.'); if (dot && !strcmp(dot, ".dll")) *dot = 0;
    if (dll_policy(bare) != USE_FILE_FIRST) return NULL; // bản tích hợp thắng, như KnownDLLs
    if (!act_dll_path(file, buf, cap)) return NULL;
    // Manifest kê tệp mà tệp không nằm đó (Inno Setup kê loadFrom System32): DLL tích hợp vẫn phải nạp được
    char host[4096];
    if (builtin_keys(bare) && !(path_host_read(buf, host, sizeof host) && real_file(host))) return NULL;
    return buf;
}
static Module *load(const char *name, const Search *s, u32 *err, int depth) {
    char file[64], bare[64], rel[1024], host[4096], full[4096];
    *err = 126;
    if (depth > 64 || !*name || strlen(name) >= sizeof(rel)) return NULL;
    base_name(name, file, sizeof(file));
    bool path = has_dir(name);
    if (!path && is_api_set(file)) {
        const char *h = api_set_host(file);
        if (!h && !strict_dll && depth && starts(file, "api-ms-win-")) h = "kernelbase"; // nhập tĩnh từ hợp đồng lạ: cứ thử, thiếu hàm nào sẽ báo hàm đó
        if (!h) return NULL;
        snprintf(file, sizeof(file), "%s.dll", h); name = file;
    }
    char moved[1024]; const char *side = path ? NULL : pe_sxs_path(file, moved, sizeof moved);
    if (side) { name = side; path = true; }
    Module *m = path ? NULL : module_find(name);
    if (m) { m->refs++; return m; }
    snprintf(bare, sizeof(bare), "%s", file);
    char *dot = strrchr(bare, '.');
    if (dot && !strcmp(dot, ".dll")) *dot = 0;
    int policy = dll_policy(bare); bool have = policy != USE_NOTHING && builtin_keys(bare);
    snprintf(rel, sizeof(rel), "%s", name);
    { char *t = rel; for (char *p = rel; *p; p++) if (*p == '\\' || *p == '/') t = p + 1; size_t n = strlen(rel); if (n && rel[n - 1] == '.') rel[n - 1] = 0; else if (!strchr(t, '.') && n + 5 < sizeof(rel)) strcat(rel, ".dll"); }
    int found = FOUND_NONE;
    if (policy == USE_NOTHING) return NULL;
    if (path && (rel[1] == ':' || rel[0] == '\\' || rel[0] == '/')) { // đường dẫn đầy đủ
        if (!path_full(rel, full, sizeof(full))) return NULL;
        for (m = modules; m; m = m->next) if (!IMG(m)->data && same_text(m->path, full)) { m->refs++; return m; }
        bool system = starts(full, "C:\\") && (!strncasecmp(full + 3, "Windows\\System32\\", 17) || !strncasecmp(full + 3, "Windows\\Sysnative\\", 18)) && !strchr(full + 21, '\\');
        if (system && have) found = FOUND_BUILTIN;
        else if (path_host_read(full, host, sizeof(host)) && real_file(host)) found = FOUND_FILE;
    } else if (have && policy == USE_BUILTIN && !path) found = FOUND_BUILTIN;
    else found = find_dll(rel, have && !path, s, host, sizeof(host), NULL, real_file);
    u32 mem_size = 0; const u8 *mem = found == FOUND_BUILTIN && pe_nhung ? pe_nhung(!strcmp(bare, "msvcp_win") ? "msvcp140" : bare, &mem_size) : NULL;
    if (mem) { found = FOUND_FILE; snprintf(host, sizeof(host), "C:\\Windows\\System32\\%s.dll", bare); }
    if (found == FOUND_BUILTIN) return link_builtin(bare);
    if (found == FOUND_NONE) return NULL;
    struct stat st;
    if (!mem && !stat(host, &st)) for (m = modules; m; m = m->next) if (!m->builtin && !IMG(m)->data && IMG(m)->ino == st.st_ino && IMG(m)->dev == st.st_dev) { m->refs++; return m; }
    Image *im = map_image(host, mem, mem_size, err, false);
    if (!im) { if (*err == 216) *err = 193; return NULL; } // LoadLibrary không phân biệt sai máy với tệp hỏng
    // A secondary EXE or DONT_RESOLVE_DLL_REFERENCES mapping stays visible
    // to GetProcAddress and keeps its original mode until the final release.
    im->unresolved = !im->is_dll || (s && s->no_resolve);
    if (mem && (!strcmp(bare, "msvcp140") || !strcmp(bare, "vgcpp140"))) im->key = "msvcp140";
    link_module(&im->m); // trước khi nối: hai DLL có thể cần lẫn nhau
    ldr_add(im);
    binding++;
    bool own = !im->unresolved && act_enter_module && act_enter_module(im->m.base, im->m.path);
    if (!im->unresolved && !(*err = bind_imports(im, s, depth))) *err = tls_register(im);
    if (own) act_leave_module();
    binding--;
    if (*err) { discard(im); return NULL; }
    if (!check_mode) protect_sections(im);
    dll_notice(im, 1); im->noticed = true;
    // The HoYoPlay bootstrap releases telemetry while its workers are still
    // running. Retain one loader reference through process detach, without
    // changing HYP.exe, the game, or ordinary FreeLibrary behaviour elsewhere.
    if (!check_mode && !mem && main_module && same_text(main_module->name, "launcher.exe") &&
        same_text(im->m.name, "telemetry.dll")) {
        const char *slash = strrchr(host, '/');
        const char *option = getenv("VIGIL_HYP_RETAIN");
        char sibling[sizeof host];
        if (slash && (!option || strcmp(option, "0"))) {
            size_t prefix = (size_t)(slash + 1 - host);
            if (prefix + sizeof "HYP.exe" <= sizeof sibling) {
                memcpy(sibling, host, prefix);
                memcpy(sibling + prefix, "HYP.exe", sizeof "HYP.exe");
                if (!stat(sibling, &st) && S_ISREG(st.st_mode)) im->retain_until_detach = true;
            }
        }
    }
    return &im->m;
}
static Module *load_and_start(const char *name, const Search *s, u32 *err) {
    u32 e = 0; const char *bad = "?";
    pthread_mutex_lock(&load_lock);
    Module *m = load(name, s, &e, 0);
    if (!binding) start_pending();
    if (m && self && !start_image(self, IMG(m), false, &bad)) { log_api("DllMain của %s trả về 0", bad); e = 1114; IMG(m)->started = false; release(IMG(m)); m = NULL; }
    pthread_mutex_unlock(&load_lock);
    if (err) *err = m ? 0 : e;
    return m;
}
Module *module_load(const char *name, u32 *err) { return load_and_start(name, NULL, err); }

// ======== PEB: có chương trình đi thẳng vào đây để tìm module và dòng lệnh ========

static u8 *peb;
static void uni(u8 *at, const char *s) { // UNICODE_STRING
    size_t n = a2w(s, -1, NULL, 0);
    u16 *w = calloc(n + 1, 2);
    if (!w) die("hết bộ nhớ");
    a2w(s, -1, w, n + 1);
    wr16(at, (u16)(n * 2)); wr16(at + 2, (u16)(n * 2 + 2)); wr64(at + 8, (u64)w);
}
enum { LDR_BUCKETS = 32 };
static u32 ldr_hash(const u16 *w) { u32 h = 0; for (; *w; w++) h = h * 65599 + upper16(*w); return h; } // RtlHashUnicodeString, kiểu x65599
static void ldr_add(Image *im) { // LDR_DATA_TABLE_ENTRY của x64, kèm LDR_DDAG_NODE ở 0x140
    if (WOW_ON) { if (wow_ldr_add) wow_ldr_add(&im->m); return; }
    if (!ldr || im->ldr) return;
    u8 *e = calloc(1, 0x140 + 0x50);
    if (!e) return;
    im->ldr = e;
    for (int k = 0; k < 2; k++) list_add((u64)ldr + 0x10 + 16 * (u64)k, (u64)e + 16 * (u64)k); // thứ tự nạp và thứ tự bộ nhớ; thứ tự khởi tạo do init_add
    bool fixed = !self;                       // nạp cùng EXE
    *(u64 *)(e + 0x30) = im->m.base; *(u64 *)(e + 0x38) = im->m.entry; *(u32 *)(e + 0x40) = (u32)im->m.size;
    uni(e + 0x48, im->m.path);
    const char *tail = strrchr(im->m.path, '\\'); tail = tail ? tail + 1 : im->m.path;
    size_t skip = a2w(im->m.path, tail - im->m.path, NULL, 0);
    u16 *base = (u16 *)rd64(e + 0x50) + skip; // tên ngắn nằm ngay trong đường dẫn, như Windows
    wr16(e + 0x58, (u16)(rd16(e + 0x48) - 2 * skip)); wr16(e + 0x5a, (u16)(rd16(e + 0x4a) - 2 * skip)); wr64(e + 0x60, (u64)base);
    *(u32 *)(e + 0x68) = 0x22cc; *(u16 *)(e + 0x6c) = fixed ? 0xffff : 6; *(i16 *)(e + 0x6e) = im->tls_index >= 0 || im->dir[9].rva ? -1 : 0;
    u32 hash = ldr_hash(base);
    list_add((u64)ldr_heads[hash % LDR_BUCKETS], (u64)e + 0x70);
    *(u32 *)(e + 0x80) = im->stamp; *(u64 *)(e + 0xf8) = im->m.base; *(u32 *)(e + 0x108) = hash;
    *(u32 *)(e + 0x10c) = fixed ? 0 : 4; *(u32 *)(e + 0x114) = 1;
    u8 *node = e + 0x140;                     // các module cùng một nút phụ thuộc: ở đây luôn một
    *(u64 *)(e + 0x98) = (u64)node;
    *(u64 *)node = *(u64 *)(node + 8) = (u64)e + 0xa0; *(u64 *)(e + 0xa0) = *(u64 *)(e + 0xa8) = (u64)node;
    *(u32 *)(node + 0x18) = fixed ? ~0u : 1; *(u32 *)(node + 0x38) = 9; // LdrModulesReadyToRun
}
static void ldr_del(Image *im) {
    if (WOW_ON) { if (wow_ldr_del) wow_ldr_del((u32)im->m.base); return; }
    u8 *e = im->ldr;
    if (!e) return;
    for (int k = 0; k < 4; k++) if (k != 2) { u64 *l = (u64 *)(e + (k == 3 ? 0x70 : 16 * k)); *(u64 *)l[1] = l[0]; *(u64 *)(l[0] + 8) = l[1]; }
    im->ldr = NULL;
    free((void *)rd64(e + 0x50)); free(e);
}

// ---- LdrRegisterDllNotification: lớp phủ và bộ móc hàm chờ d3d11.dll, dxgi.dll... bằng cách này ----
typedef struct Notice { struct Notice *next; u64 fn, ctx; } Notice;
static Notice *notices;
extern void wow_dll_notice(u64 fn, u64 ctx, u32 reason, const Module *m) __attribute__((weak));
static void notice_send(const Module *m, const u8 *names, u32 reason) {
    if (!notices || !self) return;
    int n = 0;
    for (Notice *q = notices; q; q = q->next) n++;
    Notice *copy = malloc((size_t)n * sizeof *copy);
    if (!copy) return;
    n = 0; for (Notice *q = notices; q; q = q->next) copy[n++] = *q; // hàm được gọi có thể tự hủy đăng ký
    u64 data[5] = { 0, (u64)names, (u64)names + 0x10, m->base, (u32)m->size }; // LDR_DLL_NOTIFICATION_DATA: cờ, tên đầy đủ, tên ngắn, gốc, cỡ
    for (int k = 0; k < n; k++) {
        if (WOW_ON) { if (wow_dll_notice) wow_dll_notice(copy[k].fn, copy[k].ctx, reason, m); }
        else guest_call(&self->cpu, copy[k].fn, 3, (u64[]){ reason, (u64)data, copy[k].ctx });
    }
    free(copy);
}
static void dll_notice(Image *im, u32 reason) { if (WOW_ON) notice_send(&im->m, NULL, reason); else if (im->ldr) notice_send(&im->m, im->ldr + 0x48, reason); }
void pe_notice(const Module *m, u32 reason) { notice_send(m, NULL, reason); }

// ---- API_SET_NAMESPACE bản 6: có bộ nạp tự viết và phần mềm bảo vệ tự tra bảng này ----
typedef struct { char name[72]; const char *host; u32 hash; } SetName;
static int set_by_name(const void *a, const void *b) { return strcmp(((const SetName *)a)->name, ((const SetName *)b)->name); }
static int set_by_hash(const void *a, const void *b) { u32 x = *(const u32 *)a, y = *(const u32 *)b; return x < y ? -1 : x > y; }
u8 *api_set_map(void) {
    int n = 0, cap = 1024;
    SetName *v = calloc((size_t)cap, sizeof *v);
    if (!v) return NULL;
    for (size_t k = 0; k < sizeof api_sets / sizeof *api_sets; k++) for (const char *p = api_sets[k].sets; *p;) {
        size_t len = strcspn(p, " "), stem = len;
        while (stem && p[stem - 1] != '-') stem--;
        for (int m = 1, top = atoi(p + stem); m <= top && n < cap; m++, n++) {
            snprintf(v[n].name, sizeof v[n].name, "api-ms-win-%.*s%d-0", (int)stem, p, m);
            v[n].host = api_sets[k].host;
            for (const char *q = v[n].name, *e = strrchr(q, '-'); q < e; q++) v[n].hash = v[n].hash * 31 + (u8)*q; // phần trước dấu gạch cuối
        }
        p += len; if (*p) p++;
    }
    qsort(v, (size_t)n, sizeof *v, set_by_name);
    size_t names = 0;
    for (int k = 0; k < n; k++) names += 2 * (strlen(v[k].name) + strlen(v[k].host) + 4);
    u32 entries = 28, values = entries + 24 * (u32)n, hashes = values + 20 * (u32)n, text = hashes + 8 * (u32)n, size = text + (u32)names;
    u8 *b = calloc(1, size);
    if (b) {
        const u32 head[7] = { 6, size, 0, (u32)n, entries, hashes, 31 };
        memcpy(b, head, 28);
        for (int k = 0; k < n; k++) {
            u32 a = text; for (const char *q = v[k].name; *q; q++, text += 2) wr16(b + text, (u8)*q);
            u32 h = text; for (const char *q = v[k].host; *q; q++, text += 2) wr16(b + text, (u8)*q);
            for (const char *q = ".dll"; *q; q++, text += 2) wr16(b + text, (u8)*q);
            const u32 e[6] = { 0, a, h - a, 2 * (u32)(strrchr(v[k].name, '-') - v[k].name), values + 20 * (u32)k, 1 }, x[5] = { 0, 0, 0, h, text - h }, y[2] = { v[k].hash, (u32)k };
            memcpy(b + entries + 24 * k, e, 24); memcpy(b + values + 20 * k, x, 20); memcpy(b + hashes + 8 * k, y, 8);
        }
        qsort(b + hashes, (size_t)n, 8, set_by_hash);
    }
    free(v);
    return b;
}
u16 *cmdline_w;                               // chính vùng đệm trong ProcessParameters: GetCommandLineW trả về nó
static u8 *cwd_field;                         // UNICODE_STRING CurrentDirectory
extern void wow_peb_cwd(const char *dir) __attribute__((weak));
void peb_cwd(void);
void peb_cwd(void) { // gọi sau SetCurrentDirectory
    char dir[4096]; cwd_get(dir, sizeof(dir) - 1);
    if (dir[0] && dir[strlen(dir) - 1] != '\\') strcat(dir, "\\");
    if (WOW_ON) { if (wow_peb_cwd) wow_peb_cwd(dir); return; }
    if (!cwd_field) return;
    size_t n = a2w(dir, -1, (u16 *)rd64(cwd_field + 8), rd16(cwd_field + 2) / 2u);
    if (2 * n < rd16(cwd_field + 2)) wr16(cwd_field, (u16)(2 * n));
}
static void peb_init(void) {
    peb = calloc(1, 0x1000); ldr = calloc(1, 0x100);
    u64 *cs = calloc(2, 40), *bits = calloc(2, 16);
    if (!peb || !ldr || !cs || !bits) die("hết bộ nhớ");
    peb_address = (u64)peb;
    *(u32 *)ldr = 0x58; ldr[4] = 1;
    for (int k = 0; k < 3; k++) { u64 h = (u64)ldr + 0x10 + 16 * (u64)k; *(u64 *)h = *(u64 *)(h + 8) = h; }
    for (int k = 0; k < LDR_BUCKETS; k++) ldr_heads[k][0] = ldr_heads[k][1] = (u64)ldr_heads[k];
    *(u64 *)(peb + 0x18) = (u64)ldr;
    for (int k = 0; k < 2; k++) *(i32 *)((u8 *)(cs + 5 * k) + 8) = -1; // CRITICAL_SECTION đang mở
    *(u64 *)(peb + 0x38) = (u64)cs; *(u64 *)(peb + 0x110) = (u64)(cs + 5); // FastPebLock, LoaderLock
    *(u64 *)(peb + 0x68) = (u64)api_set_map();
    *(u32 *)bits = 64; bits[1] = (u64)peb + 0x80; *(u64 *)(peb + 0x78) = (u64)bits; // TlsBitmap
    *(u32 *)(bits + 2) = 1024; bits[3] = (u64)peb + 0x240; *(u64 *)(peb + 0x238) = (u64)(bits + 2); // TlsExpansionBitmap
    *(u32 *)(peb + 0xb8) = (u32)sysconf(_SC_NPROCESSORS_ONLN);
    *(u32 *)(peb + 0x118) = 10; *(u16 *)(peb + 0x120) = WIN_BUILD; *(u32 *)(peb + 0x124) = 2;
    *(u32 *)(peb + 0x2c0) = 1;
    *(u64 *)(peb + 0xc8) = 0x100000; *(u64 *)(peb + 0xd0) = 0x2000; *(u32 *)(peb + 0xe8) = 1; *(u32 *)(peb + 0xec) = 16; // cỡ heap mặc định, số heap
}
static void peb_finish(const StartInfo *si) {
    u8 *p = calloc(1, 0x500); Image *im = IMG(main_module); u64 *heaps = calloc(16, 8);
    if (!p || !heaps) die("hết bộ nhớ");
    *(u64 *)(peb + 0x10) = main_module->base;
    *(u64 *)(peb + 0x20) = (u64)p;
    *(u32 *)(peb + 0x128) = im->subsystem; *(u32 *)(peb + 0x12c) = im->sub_major; *(u32 *)(peb + 0x130) = im->sub_minor;
    u64 heap = api_address("kernel32", "GetProcessHeap");
    if (heap) *(u64 *)(peb + 0x30) = heaps[0] = guest_call(&self->cpu, heap, 0, NULL);
    *(u64 *)(peb + 0xf0) = (u64)heaps;
    *(u32 *)p = *(u32 *)(p + 4) = 0x440; *(u32 *)(p + 8) = 1;
    for (int k = 0; k < 3; k++) *(u64 *)(p + 0x20 + 8 * k) = std_handle(k);
    u16 *cwd = calloc(4096, 2);
    if (!cwd) die("hết bộ nhớ");
    wr16(p + 0x3a, 8190); wr64(p + 0x40, (u64)cwd); cwd_field = p + 0x38;
    peb_cwd();
    uni(p + 0x50, ""); uni(p + 0x60, main_module->path); uni(p + 0x70, cmdline_utf8); cmdline_w = (u16 *)rd64(p + 0x78);
    uni(p + 0xb0, si->title ? si->title : main_module->path); uni(p + 0xc0, "Winsta0\\Default"); uni(p + 0xd0, "");
    memcpy(p + 0x88, si->v, 32); *(u32 *)(p + 0xa8) = si->show;
    u64 env = api_address("kernel32", "GetEnvironmentStringsW");
    if (env) *(u64 *)(p + 0x80) = guest_call(&self->cpu, env, 0, NULL);
}

// ======== LoadLibrary và họ hàng ========

#define F(n) static u64 f_##n(__attribute__((unused)) Cpu *c)
static u64 fail(Cpu *c, u32 e) { set_err(c, e); return 0; }
static char *str_arg(Cpu *c, int i, bool w) { // người gọi free
    if (!w) return strdup(P(char, i));
    size_t n = w2a(P(u16, i), -1, NULL, 0);
    char *s = malloc(n + 1);
    if (s) w2a(P(u16, i), -1, s, n + 1);
    return s;
}
static u64 get_module(Cpu *c, bool w) {
    if (!arg(c, 0)) return main_module->base;
    char *s = str_arg(c, 0, w); Module *m = module_find(s);
    free(s);
    return m ? m->base : fail(c, 126);
}
F(GetModuleHandleA) { return get_module(c, false); }
F(GetModuleHandleW) { return get_module(c, true); }
static u64 get_module_ex(Cpu *c, bool w) {
    u32 fl = U32(0); u64 *out = P(u64, 2); Module *m;
    if (!out) return fail(c, 87);
    *out = 0;
    if (!pe_valid_module_query(fl, arg(c, 1))) return fail(c, 87);
    pthread_mutex_lock(&load_lock);
    if (!arg(c, 1)) m = main_module;
    else if (fl & 4) m = loaded_module(module_at(arg(c, 1)));
    else { char *s = str_arg(c, 1, w); m = module_find(s); free(s); }
    if (m) { if (fl & 1) m->refs = PINNED; else if (!(fl & 2)) m->refs++; }
    pthread_mutex_unlock(&load_lock);
    if (!m) return fail(c, 126);
    *out = m->base;
    return 1;
}
F(GetModuleHandleExA) { return get_module_ex(c, false); }
F(GetModuleHandleExW) { return get_module_ex(c, true); }
static u64 module_file(Cpu *c, bool w) {
    Module *m = loaded_module(module_handle(arg(c, 0))); u32 cap = U32(2);
    if (!m) return fail(c, 126);
    if (!cap) return fail(c, 122);
    size_t n;
    if (w) { n = a2w(m->path, -1, P(u16, 1), cap); } else { n = strlen(m->path); snprintf(P(char, 1), cap, "%s", m->path); }
    if (n >= cap) { set_err(c, 122); return cap; }
    set_err(c, 0);
    return n;
}
F(GetModuleFileNameA) { return module_file(c, false); }
F(GetModuleFileNameW) { return module_file(c, true); }

static u64 load_library(Cpu *c, bool w, u32 flags) {
    if (!arg(c, 0) || !pe_valid_load_args(0, flags) ||
        (flags & 8 && flags & 0x1f00)) return fail(c, 87);
    char *s = str_arg(c, 0, w), full[4096]; u32 e = 0; u64 r = 0;
    if (!s) return fail(c, 8);
    for (size_t n = strlen(s); n && s[n - 1] == ' ';) s[--n] = 0;
    if (!*s) { free(s); return fail(c, 87); }
    // An existing executable image takes precedence over a new resource
    // mapping. Hold the loader lock across lookup AND reference acquisition.
    // DLL_LOAD_DIR needs a full path only if a search is actually required.
    bool relative_dir = (flags & IN_DLL_DIR) && !pe_full_dll_name(s);
    if ((flags & 0x62) || relative_dir) {
        pthread_mutex_lock(&load_lock);
        Module *loaded = relative_dir && has_dir(s) ? NULL : module_find(s);
        if (loaded && !IMG(loaded)->data) {
            r = loaded->base;
            if (!IMG(loaded)->exe) loaded->refs++;
        }
        pthread_mutex_unlock(&load_lock);
        if (r || relative_dir) { free(s); return r ? r : fail(c, 87); }
    }
    if (flags & 0x62) { // chỉ xem như dữ liệu: không chạy, không nối. Windows đánh dấu bằng bit thấp của handle
        char host[4096], rel[1100]; Search q = { NULL, flags & 0x1f00, false };
        if (strlen(s) > sizeof(rel) - sizeof(".dll")) { free(s); return fail(c, 206); }
        strcpy(rel, s);
        char *tail = strrchr(rel, '\\'); if (!strchr(tail ? tail : rel, '.')) strcat(rel, ".dll");
        bool full_path = rel[0] && (rel[1] == ':' || rel[0] == '\\' || rel[0] == '/');
        if (full_path ? path_host_read(rel, host, sizeof(host)) && file_exists(host) :
            find_dll(rel, false, &q, host, sizeof(host), NULL, real_file) == FOUND_FILE) {
            Image *im = map_image(host, NULL, 0, &e, true);
            if (im) { im->started = im->quiet = im->data = true; im->m.entry = 0; im->m.name[0] = 0; pthread_mutex_lock(&load_lock); link_module(&im->m); pthread_mutex_unlock(&load_lock); r = im->m.base | (flags & 0x20 ? 2 : 1); }
        } else { // DLL tích hợp: không có tệp, nhưng ảnh trong bộ nhớ đọc được
            Module *m = pe_builtin_fallback(s, flags);
            if (m) r = m->base;
            else e = 2;
        }
        free(s);
        return r ? r : fail(c, e ? e : 2);
    }
    Search q = { NULL, flags & 0x3f00, (flags & 1) != 0 }; char first[4096];
    if ((flags & (8 | IN_DLL_DIR)) && has_dir(s) && path_full(s, full, sizeof(full))) { strcpy(first, full); char *t = strrchr(first, '\\'); if (t) *t = 0; q.first = first; }
    else if (flags & IN_DLL_DIR) { free(s); return fail(c, 87); }
    Module *m = load_and_start(s, &q, &e);
    log_api("LoadLibrary %s = %lx (%u)", s, m ? (long)m->base : 0, e);
    free(s);
    return m ? m->base : fail(c, e ? e : 126);
}
F(LoadLibraryA) { return load_library(c, false, 0); }
F(LoadLibraryW) { return load_library(c, true, 0); }
F(LoadLibraryExA) { return arg(c, 1) ? fail(c, 87) : load_library(c, false, U32(2)); }
F(LoadLibraryExW) { return arg(c, 1) ? fail(c, 87) : load_library(c, true, U32(2)); }
F(LoadPackagedLibrary) { return fail(c, 15700); } // APPMODEL_ERROR_NO_PACKAGE
static u32 free_library(u64 h) {
    pthread_mutex_lock(&load_lock);
    Module *m = h ? module_handle(h) : NULL;
    if (m) release(IMG(m));
    pthread_mutex_unlock(&load_lock);
    return m ? 0 : 126;
}
F(FreeLibrary) { if (!arg(c, 0)) return fail(c, 126); u32 e = free_library(arg(c, 0)); return e ? fail(c, e) : 1; }
static bool disable_thread_calls(u64 h) {
    // Only an exact loader entry is valid here. module_handle also accepts
    // NULL for the main image and masks the low bits of resource handles.
    if (!h) return false;
    pthread_mutex_lock(&load_lock);
    Module *m = loaded_module(module_at(h));
    bool valid = m && m->base == h;
    if (valid && !IMG(m)->tls_callbacks) IMG(m)->quiet = true;
    pthread_mutex_unlock(&load_lock);
    return valid;
}
F(DisableThreadLibraryCalls) { return disable_thread_calls(arg(c, 0)) ? 1 : fail(c, 126); }
static u64 proc_locked(Module *m, const char *name, u32 ordinal) { // chuyển tiếp có thể phải nạp thêm DLL
    pthread_mutex_lock(&load_lock); u64 v = module_proc(m, name, ordinal); pthread_mutex_unlock(&load_lock);
    return v;
}
F(GetProcAddress) {
    Module *m = loaded_module(module_handle(arg(c, 0))); u64 n = arg(c, 1);
    u64 v = !m ? 0 : n >> 16 ? proc_locked(m, (char *)n, 0) : proc_locked(m, NULL, (u32)n);
    if (!v && m && opt_on(OPT_API_ERRORS)) api_absent(m->name, n >> 16 ? (char *)n : NULL, (u16)n, n >> 16 ? 127 : 182);
    if (!v && m && opt_on(OPT_MISSING)) missing_symbol("GetProcAddress", m->name, n >> 16 ? (char *)n : NULL, (u16)n, module_at(*((u64 *)c->r[RSP])));
    if (!v && n >> 16) log_api("GetProcAddress %s.%s: không có", m ? m->name : "?", (char *)n);
    return v ? v : fail(c, !m ? 126 : n >> 16 ? 127 : 182);
}
extern u32 wow_proc(u32 h, const char *name, u32 ordinal) __attribute__((weak));
u64 ldr_proc(const ModView *v, const char *name) {
    if (WOW_ON) return wow_proc ? wow_proc((u32)v->base, name, 0) : 0;
    Module *m = module_at(v->base);
    return m ? proc_locked(m, name, 0) : 0;
}
F(GetProcAddressForCaller) { return f_GetProcAddress(c); }

// Thư mục tìm DLL
static u64 set_dll_dir(Cpu *c, bool w) {
    char *s = arg(c, 0) ? str_arg(c, 0, w) : NULL;
    if (!s && arg(c, 0)) return fail(c, 8);
    if (s && strchr(s, ';')) { free(s); return fail(c, 87); }
    pthread_mutex_lock(&dir_lock); free(dll_dir); dll_dir = s; pthread_mutex_unlock(&dir_lock);
    return 1;
}
F(SetDllDirectoryA) { return set_dll_dir(c, false); }
F(SetDllDirectoryW) { return set_dll_dir(c, true); }
static u64 get_dll_dir(Cpu *c, bool w) {
    pthread_mutex_lock(&dir_lock); char *s = strdup(dll_dir ? dll_dir : ""); pthread_mutex_unlock(&dir_lock);
    if (!s) return fail(c, 8);
    size_t n = w ? a2w(s, -1, NULL, 0) : strlen(s); u32 cap = U32(0);
    // Win11 x86/x64: W clears LastError even on a size probe. A clears it
    // only when it actually copies the empty directory.
    if (w || (!n && cap && arg(c, 1))) set_err(c, 0);
    if (cap > n && arg(c, 1)) {
        if (w) a2w(s, -1, P(u16, 1), cap);
        else {
            memcpy(P(char, 1), s, n + 1);
            // Win11 reference ref688: successful nonempty ANSI copies return
            // one less than the copied ASCII length. Size probes include NUL.
            if (n) {
                size_t k = 0;
                while (k < n && (unsigned char)s[k] < 128) ++k;
                if (k == n) --n;
            }
        }
    } else {
        if (cap && arg(c, 1)) {
            if (w) *P(u16, 1) = 0;
            else *P(char, 1) = 0;
        }
        n++;
    }
    free(s);
    return n;
}
F(GetDllDirectoryA) { return get_dll_dir(c, false); }
F(GetDllDirectoryW) { return get_dll_dir(c, true); }
F(SetDefaultDllDirectories) { u32 fl = U32(0); if (!fl || fl & ~0x1e00u) return fail(c, 87); default_flags = fl; return 1; }
F(AddDllDirectory) {
    if (!arg(c, 0)) return fail(c, 87);
    char *s = str_arg(c, 0, true), host[4096]; struct stat st;
    bool full = s && pe_full_dll_name(s);
    if (!full || !path_host(s, host, sizeof(host)) || stat(host, &st) || !S_ISDIR(st.st_mode)) { free(s); return fail(c, full ? 2 : 87); }
    UserDir *u = malloc(sizeof(*u) + strlen(s) + 1);
    if (!u) die("hết bộ nhớ");
    strcpy(u->path, s); free(s);
    pthread_mutex_lock(&dir_lock); u->next = user_dirs; user_dirs = u; pthread_mutex_unlock(&dir_lock);
    return (u64)u;
}
F(RemoveDllDirectory) {
    UserDir *hit = NULL;
    pthread_mutex_lock(&dir_lock);
    for (UserDir **p = &user_dirs; *p; p = &(*p)->next) if (*p == P(UserDir, 0)) { hit = *p; *p = hit->next; break; }
    pthread_mutex_unlock(&dir_lock);
    free(hit);
    return hit ? 1 : fail(c, 87);
}
F(IsApiSetImplemented) { char n[128]; base_name(P(char, 0), n, sizeof(n)); return is_api_set(n) && api_set_host(n); }

// __delayload trên Windows mới: nối một hàm nạp trễ. Hỏng thì hỏi hàm móc của chương trình, rồi ném ngoại lệ như Windows.
static u64 delay_fail(Cpu *c, const char *dll, const char *name, u32 ordinal, u64 slot, u32 err) {
    u64 info[9] = { 72, arg(c, 1), slot, (u64)dll, name != NULL, name ? (u64)name : ordinal, 0, 0, err }, hook = arg(c, 2), sys = arg(c, 3), a[4] = { name ? 4 : 3, (u64)info };
    u64 v = hook ? guest_call(c, hook, 2, a) : 0;
    if (!v && sys) { a[0] = (u64)dll; a[1] = name ? (u64)name : ordinal; v = guest_call(c, sys, 2, a); }
    if (v) return *(u64 *)slot = v;
    u64 raise = api_address("kernel32", "RaiseException"), ptr = (u64)info, r[4] = { err == 126 ? 0xC06D007E : 0xC06D007F, 0, 1, (u64)&ptr };
    if (raise) guest_call(c, raise, 4, r);
    return 0;
}
F(ResolveDelayLoadedAPI) {
    Module *m = module_handle(arg(c, 0)); u8 *d = P(u8, 1); u64 *slot = P(u64, 4), v = 0; u32 e = 0;
    if (!m) return 0;
    const char *dll = str_rva(m, rd32(d + 4));
    u64 k = (u64)slot - (m->base + rd32(d + 12)); u8 *at = at_rva(m, rd32(d + 16) + k, 8), *home = at_rva(m, rd32(d + 8), 8);
    if (!dll || !at || !home) return 0;
    u64 entry = rd64(at); const char *name = entry >> 63 ? NULL : str_rva(m, entry + 2);
    Module *t = rd64(home) ? module_at(rd64(home)) : module_load(dll, &e);
    if (!t) return delay_fail(c, dll, name, (u16)entry, (u64)slot, 126);
    wr64(home, t->base);
    pthread_mutex_lock(&load_lock); v = module_proc(t, name, (u16)entry); pthread_mutex_unlock(&load_lock);
    if (!v && !strict_dll && t->builtin && name) v = near_proc(name);
    if (!v && opt_on(OPT_MISSING)) missing_symbol("import", dll, name, (u16)entry, m);
    return v ? (*slot = v) : delay_fail(c, dll, name, (u16)entry, (u64)slot, 127);
}
#define f_LdrResolveDelayLoadedAPI f_ResolveDelayLoadedAPI
F(QueryOptionalDelayLoadedAPI) { Module *m = module_find(P(char, 1)); if (!m) m = module_load(P(char, 1), NULL); return m && proc_locked(m, P(char, 2), 0); }

// ntdll
enum { ST_NO_DLL = 0xc0000135, ST_NO_ENTRY = 0xc0000139 };
static void ustr(const u8 *s, char *out, size_t cap) { w2a((u16 *)rd64(s + 8), rd16(s) / 2, out, cap); }
F(LdrGetDllHandle) { char n[2048]; ustr(P(u8, 2), n, sizeof(n)); Module *m = module_find(n); if (!m) return ST_NO_DLL; *P(u64, 3) = m->base; return 0; }
F(LdrGetDllHandleEx) { char n[2048]; ustr(P(u8, 3), n, sizeof(n)); Module *m = module_find(n); if (!m) return ST_NO_DLL; if (U32(0) & 2) m->refs = PINNED; else if (!(U32(0) & 1)) m->refs++; if (P(u64, 4)) *P(u64, 4) = m->base; return 0; }
F(LdrLoadDll) { char n[2048]; u32 e; ustr(P(u8, 2), n, sizeof(n)); Module *m = module_load(n, &e); if (!m) return e == 193 || e == 216 ? 0xc000007b : e == 1114 ? 0xc0000142 : e == 127 ? ST_NO_ENTRY : e == 182 ? 0xc0000138 : ST_NO_DLL; *P(u64, 3) = m->base; return 0; }
F(LdrUnloadDll) { return free_library(arg(c, 0)) ? ST_NO_DLL : 0; }
F(LdrAddRefDll) { Module *m = module_handle(arg(c, 1)); if (!m) return ST_NO_DLL; if (U32(0) & 1) m->refs = PINNED; else m->refs++; return 0; }
F(LdrDisableThreadCalloutsForDll) { return disable_thread_calls(arg(c, 0)) ? 0 : ST_NO_DLL; }
F(LdrGetProcedureAddress) {
    Module *m = module_handle(arg(c, 0)); u8 *s = P(u8, 1); char n[512] = "";
    if (s) snprintf(n, sizeof(n), "%.*s", rd16(s), (char *)rd64(s + 8));
    if (!m) return ST_NO_DLL;
    u64 v = proc_locked(m, s ? n : NULL, U32(2));
    if (!v) return !s ? 0xc0000138 : ST_NO_ENTRY;
    *P(u64, 3) = v;
    return 0;
}
#define f_LdrGetProcedureAddressEx f_LdrGetProcedureAddress
#define f_LdrGetProcedureAddressForCaller f_LdrGetProcedureAddress
F(LdrLockLoaderLock) { if (P(u32, 1)) *P(u32, 1) = 1; if (P(u64, 2)) *P(u64, 2) = self->id; pthread_mutex_lock(&load_lock); return 0; }
F(LdrUnlockLoaderLock) { pthread_mutex_unlock(&load_lock); return 0; }
u32 pe_notice_add(u32 flags, u64 fn, u64 ctx, u64 *cookie) {
    if (flags || !fn || !cookie) return 0xc000000d;
    Notice *q = malloc(sizeof *q), **p;
    if (!q) return 0xc0000017;
    *q = (Notice){ NULL, fn, ctx };
    pthread_mutex_lock(&load_lock);
    for (p = &notices; *p; p = &(*p)->next) {}
    *p = q;
    pthread_mutex_unlock(&load_lock);
    *cookie = (u64)q;
    return 0;
}
u32 pe_notice_drop(u64 cookie) {
    Notice *hit = NULL;
    pthread_mutex_lock(&load_lock);
    for (Notice **p = &notices; *p; p = &(*p)->next) if ((u64)*p == cookie) { hit = *p; *p = hit->next; break; }
    pthread_mutex_unlock(&load_lock);
    free(hit);
    return hit ? 0 : ST_NO_DLL;
}
F(LdrRegisterDllNotification) { return pe_notice_add(U32(0), arg(c, 1), arg(c, 2), P(u64, 3)); }
F(LdrUnregisterDllNotification) { return pe_notice_drop(arg(c, 0)); }

// ---- tài nguyên: cây ba tầng loại, tên, ngôn ngữ. Mọi độ lệch tính từ gốc cây ----
// Res: ảnh có cây đó, của EXE 32 hay 64 bit, nạp để chạy hay chỉ để đọc
typedef struct { u64 base, size; u32 rva; bool builtin; } Res;
extern bool wow_res_view(u64 h, u64 *base, u64 *size) __attribute__((weak)); // nt_wow_pe.c
static bool res_open(u64 h, Res *r) {
    if (WOW_ON) {
        u32 n;
        if (wow_res_view && wow_res_view(h, &r->base, &r->size)) { const u8 *d = ldr_dir(r->base, r->size, 2, &n); r->rva = d ? (u32)((u64)d - r->base) : 0; r->builtin = false; return true; }
        if (!h) return false;
    }
    Module *m = module_handle(h);
    if (!m) return false;
    *r = (Res){ m->base, m->size, IMG(m)->dir[2].size ? IMG(m)->dir[2].rva : 0, m->builtin };
    return true;
}
static u8 *res_rva(const Res *m, u64 rva, u64 n) { return rva < m->size && n <= m->size - rva ? (u8 *)m->base + rva : NULL; }
static u8 *res_at(const Res *m, u64 off, u64 n) { return m->rva ? res_rva(m, m->rva + off, n) : NULL; }
static int res_count(const Res *m, u64 dir) { // số mục thật sự đọc được, -1 nếu bảng hỏng
    u8 *d = res_at(m, dir, 16);
    if (!d) return -1;
    int n = rd16(d + 12) + rd16(d + 14);
    return res_at(m, dir + 16, 8 * (u64)n) || !n ? n : -1;
}
static u16 *res_name(const Res *m, u32 id, int *n) { // id có bit cao: chỗ của tên
    u8 *s = res_at(m, id & 0x7fffffff, 2); *n = s ? rd16(s) : 0;
    return s ? (u16 *)res_at(m, (u64)(id & 0x7fffffff) + 2, 2 * (u64)*n) : NULL;
}
static bool res_same(const Res *m, u32 id, u64 want, const u16 *text, size_t len) {
    if (!(want >> 16)) return !(id >> 31) && (u16)id == want;
    if (text[0] == '#') { u32 v = 0; for (size_t k = 1; k < len; k++) v = v * 10 + (u32)(text[k] - '0'); return id == v; }
    int n; u16 *s = id >> 31 ? res_name(m, id, &n) : NULL;
    if (!s || (size_t)n != len) return false;
    for (int k = 0; k < n; k++) if (upper16(rd16(s + k)) != upper16(text[k])) return false;
    return true;
}
// Đi xuống một tầng. want: số, hoặc con trỏ chữ. false nếu không có; *out là độ lệch của tầng dưới
static bool res_step(const Res *m, u64 dir, u64 want, bool w, u64 *out) {
    int n = res_count(m, dir); u16 *text = NULL, *own = NULL; size_t len = 0; bool ok = false;
    if (want >> 16) {
        if (w) { text = (u16 *)want; len = wlen(text); }
        else { len = a2w((char *)want, -1, NULL, 0); own = text = malloc((len + 1) * 2); if (!own) return false; a2w((char *)want, -1, own, len + 1); }
    }
    for (int k = 0; k < n && !ok; k++) { u8 *e = res_at(m, dir + 16 + 8 * (u64)k, 8); if (res_same(m, rd32(e), want, text, len)) { *out = rd32(e + 4) & 0x7fffffff; ok = true; } }
    free(own);
    return ok;
}
extern bool wow_resource(u64, u32, u64, u32 *, const u8 **) __attribute__((weak));
const u8 *module_manifest(Module *m, u64 id, bool wide, u32 *size);
const u8 *module_manifest(Module *m, u64 id, bool wide, u32 *size) {
    if (WOW_ON && m && m==main_module && wow_resource) {
        const u8 *out=NULL;
        u16 *text=NULL;
        if (!wide && (id >> 16)) {
            size_t chars=a2w((const char *)id,-1,NULL,0);
            if (chars>65535 || !(text=malloc(2*(chars+1)))) return NULL;
            a2w((const char *)id,-1,text,chars+1);
            id=(u64)text;
        }
        wow_resource(m->base,24,id,size,&out);
        free(text);
        return out;
    }
    u64 dir; Res r;
    if (!m || m->builtin || !res_open(m->base, &r) || !res_step(&r, 0, 24, true, &dir) || !res_step(&r, dir, id, wide, &dir) ||
        res_count(&r, dir) < 1) return NULL;
    u8 *leaf = res_at(&r, rd32(res_at(&r, dir + 16, 8) + 4) & 0x7fffffff, 16);
    if (!leaf) return NULL;
    *size = rd32(leaf + 4);
    return at_rva(m, rd32(leaf), *size);
}
const u8 *exe_manifest(u32 *size);
const u8 *exe_manifest(u32 *size) { return module_manifest(main_module, 1, true, size); }
bool embedded_x64(const char *name);
bool embedded_x64(const char *name) {
    u32 size = 0;
    return pe_nhung && pe_nhung(name, &size) && size;
}
bool system_builtin(const char *name);
bool system_builtin(const char *name) {
    char file[128];
    if (!name || !*name || strlen(name) > sizeof(file) - 5 || has_dir(name)) return false;
    base_name(name, file, sizeof(file));
    char *dot = strrchr(file, '.');
    if (!dot || strcmp(dot, ".dll")) return false;
    *dot = 0;
    const char *host = is_api_set(file) ? api_set_host(file) : file;
    return host && dll_policy(host) != USE_NOTHING && builtin_keys(host) != NULL;
}
static u8 *res_find(const Res *m, u64 type, u64 name, u32 lang, bool w, u32 *err) { // mục dữ liệu 16 byte
    u64 d, l;
    *err = 1812;
    if (res_count(m, 0) < 0) { if (m->builtin) *err = 1813; return NULL; }
    *err = 1813; if (!res_step(m, 0, type, w, &d)) return NULL;
    *err = 1814; if (!res_step(m, d, name, w, &d)) return NULL;
    // 0 là trung tính trước; 0x400, 0x800 (ngôn ngữ của người dùng, của máy) thì bản tiếng Anh trước
    static const u32 user[] = { 0x409, 9, 0 };
    bool neutral = lang == 0 || lang == 0x400 || lang == 0x800;
    const u32 order[5] = { lang, neutral ? user[0] : lang & 0x3ff, neutral ? user[1] : 0, user[2], 0 };
    *err = 1815;
    for (int k = 0; k < (neutral ? 4 : 3); k++) if (res_step(m, d, order[k], w, &l)) goto found;
    if (!neutral || res_count(m, d) < 1) return NULL;
    l = rd32(res_at(m, d + 16, 8) + 4) & 0x7fffffff; // không có ngôn ngữ nào hợp: lấy cái đầu tiên
found:;
    u8 *leaf = res_at(m, l, 16);
    *err = 1812;
    return leaf && res_rva(m, rd32(leaf), rd32(leaf + 4)) ? leaf : NULL;
}
static u64 find_resource(Cpu *c, u64 type, u64 name, u32 lang, bool w) {
    Res m; u32 err = 1812; u8 *leaf = res_open(arg(c, 0), &m) ? res_find(&m, type, name, lang, w, &err) : NULL;
    return leaf ? (u64)leaf : fail(c, err);
}
const u8 *ldr_resource(u64 h, u64 type, u64 name, u32 lang, u32 *size, u32 *err) {
    Res m; *err = 1812;
    u8 *leaf = res_open(h, &m) ? res_find(&m, type, name, lang, true, err) : NULL;
    if (!leaf) return NULL;
    *size = rd32(leaf + 4);
    return res_rva(&m, rd32(leaf), *size);
}
F(FindResourceA) { return find_resource(c, arg(c, 2), arg(c, 1), 0, false); }
F(FindResourceW) { return find_resource(c, arg(c, 2), arg(c, 1), 0, true); }
F(FindResourceExA) { return find_resource(c, arg(c, 1), arg(c, 2), U32(3) & 0xffff, false); }
F(FindResourceExW) { return find_resource(c, arg(c, 1), arg(c, 2), U32(3) & 0xffff, true); }
static u8 *res_leaf(Cpu *c, Res *m) { // mục mà FindResource trả về. Đặt mã lỗi khi sai
    u64 h = arg(c, 1);
    if (!h) { set_err(c, 87); return NULL; }
    if (!res_open(arg(c, 0), m) || h < m->base || !res_rva(m, h - m->base, 16)) { set_err(c, 1812); return NULL; }
    return (u8 *)h;
}
F(LoadResource) { Res m; u8 *l = res_leaf(c, &m), *p = l ? res_rva(&m, rd32(l), rd32(l + 4)) : NULL; if (l && !p) set_err(c, 1812); return (u64)p; }
F(LockResource) { return arg(c, 0); }
F(SizeofResource) { Res m; u8 *l = res_leaf(c, &m); return l ? rd32(l + 4) : 0; }
F(FreeResource) { return 0; }
static u64 enum_res(Cpu *c, int level, bool w) { // 0 loại, 1 tên, 2 ngôn ngữ
    Res view, *m = &view; u64 d = 0, r = 1; bool ok = res_open(arg(c, 0), m);
    u64 mod = arg(c, 0), a1 = arg(c, 1), a2 = arg(c, 2), fn = arg(c, level + 1), param = arg(c, level + 2);
    if (!ok || res_count(m, 0) < 0) return fail(c, ok && m->builtin ? 1813 : 1812);
    if (level > 0 && !res_step(m, d, a1, w, &d)) return fail(c, 1813);
    if (level > 1 && !res_step(m, d, a2, w, &d)) return fail(c, 1814);
    for (int k = 0, n = res_count(m, d); k < n && r; k++) {
        u32 id = rd32(res_at(m, d + 16 + 8 * (u64)k, 8)); u64 shown = (u16)id; char *own = NULL; int len;
        if (id >> 31) { // tên không có số 0 ở cuối: chép ra
            u16 *s = res_name(m, id, &len);
            if (!s || !(own = calloc((size_t)len + 1, 4))) continue;
            if (w) memcpy(own, s, (size_t)len * 2); else w2a(s, len, own, (size_t)len * 4 + 1);
            shown = (u64)own;
        }
        u64 a[5] = { mod, shown, param };
        if (level == 1) { a[1] = a1; a[2] = shown; a[3] = param; }
        if (level == 2) { a[1] = a1; a[2] = a2; a[3] = shown; a[4] = param; }
        r = (u32)guest_call(c, fn, 3 + level, a) != 0;
        free(own);
    }
    return r ? r : fail(c, 15106); // hàm gọi lại bảo dừng
}
F(EnumResourceTypesA) { return enum_res(c, 0, false); }
F(EnumResourceTypesW) { return enum_res(c, 0, true); }
F(EnumResourceNamesA) { return enum_res(c, 1, false); }
F(EnumResourceNamesW) { return enum_res(c, 1, true); }
F(EnumResourceLanguagesA) { return enum_res(c, 2, false); }
F(EnumResourceLanguagesW) { return enum_res(c, 2, true); }
F(LdrFindResource_U) { // {loại, tên, ngôn ngữ}
    u64 *id = P(u64, 1);
    if (!id || U32(2) != 3) return 0xc000000d;
    u64 v = find_resource(c, id[0], id[1], (u32)id[2], true);
    if (!v) return get_err(c) == 1813 ? 0xc000008a : get_err(c) == 1814 ? 0xc000008b : 0xc0000204;
    *P(u64, 3) = v; return 0;
}
F(LdrAccessResource) { Res m; u8 *l = res_leaf(c, &m); if (!l) return 0xc0000089; if (P(u64, 2)) *P(u64, 2) = m.base + rd32(l); if (P(u32, 3)) *P(u32, 3) = rd32(l + 4); return 0; }
bool guest_range_ok(const void *p, size_t bytes, bool write); // nt_core.c
F(RtlImageNtHeader) {
    u64 b = arg(c, 0); ModView v;
    if (!b || !guest_range_ok((void *)b, 64, false) || rd16((void *)b) != 0x5a4d) return 0;
    u32 at = rd32((void *)(b + 0x3c));
    if (at >= 0x10000000 || (ldr_view_at(b, &v) && at > v.size - 0x108) || !guest_range_ok((void *)(b + at), 0x60, false)) return 0;
    return rd32((void *)(b + at)) == 0x4550 ? b + at : 0;
}
static void *file_dir(u64 base, int k, u32 *bytes) { // tệp PE đọc nguyên vào bộ nhớ: đổi RVA ra vị trí trong tệp theo bảng section
    const u8 *b = (const u8 *)base;
    if (!guest_range_ok(b, 64, false) || rd16(b) != 0x5a4d) return NULL;
    const u8 *h = b + rd32(b + 0x3c);
    if (!guest_range_ok(h, 0x108, false) || rd32(h) != 0x4550) return NULL;
    u32 first = rd16(h + 24) == 0x10b ? 96 : 112, n = rd16(h + 6);
    if ((u32)k >= rd32(h + 24 + first - 4)) return NULL;
    u32 rva = rd32(h + 24 + first + 8 * k), size = rd32(h + 28 + first + 8 * k);
    const u8 *s = h + 24 + rd16(h + 20);
    if (!rva || !guest_range_ok(s, 40 * n, false)) return NULL;
    *bytes = size;
    if (rva < rd32(h + 24 + 60)) return (void *)(b + rva);
    for (; n--; s += 40) if (rva - rd32(s + 12) < rd32(s + 16)) return (void *)(b + rd32(s + 20) + rva - rd32(s + 12));
    *bytes = 0;
    return NULL;
}
F(RtlImageDirectoryEntryToData) { // (gốc, đã ánh xạ, số thư mục, cỡ)
    Module *m = module_at(arg(c, 0) & ~3ull); u32 n = 0; void *p = m ? pe_dir(m, U32(2) & 0xffff, &n) : NULL;
    if (p && !(u16)U32(2) && m->builtin && IMG(m)->guest_exports.rva) { Dir d = IMG(m)->guest_exports; n = d.size; p = at_rva(m, d.rva, d.size); }
    ModView v;
    if (!m && WOW_ON && ldr_view_at(arg(c, 0) & ~3ull, &v)) p = (void *)ldr_dir(v.base, v.size, U32(2) & 0xffff, &n);
    else if (!m && !U32(1)) p = file_dir(arg(c, 0) & ~3ull, U32(2) & 0xffff, &n);
    if (P(u32, 3)) *P(u32, 3) = n;
    return (u64)p;
}
F(RtlImageRvaToVa) { ModView v; return ldr_view_at(arg(c, 1), &v) && U32(2) < v.size ? v.base + U32(2) : 0; }

#define K(n) { "kernel32", #n, f_##n, NULL },
#define N(n) { "ntdll", #n, f_##n, NULL },
const Api api_loader[] = {
    K(GetModuleHandleA) K(GetModuleHandleW) K(GetModuleHandleExA) K(GetModuleHandleExW) K(GetModuleFileNameA) K(GetModuleFileNameW)
    K(LoadLibraryA) K(LoadLibraryW) K(LoadLibraryExA) K(LoadLibraryExW) K(LoadPackagedLibrary) K(FreeLibrary) K(DisableThreadLibraryCalls) K(GetProcAddress) K(GetProcAddressForCaller)
    K(SetDllDirectoryA) K(SetDllDirectoryW) K(GetDllDirectoryA) K(GetDllDirectoryW) K(SetDefaultDllDirectories) K(AddDllDirectory) K(RemoveDllDirectory) K(IsApiSetImplemented)
    K(ResolveDelayLoadedAPI) K(QueryOptionalDelayLoadedAPI)
    K(FindResourceA) K(FindResourceW) K(FindResourceExA) K(FindResourceExW) K(LoadResource) K(LockResource) K(SizeofResource) K(FreeResource)
    K(EnumResourceTypesA) K(EnumResourceTypesW) K(EnumResourceNamesA) K(EnumResourceNamesW) K(EnumResourceLanguagesA) K(EnumResourceLanguagesW)
    N(LdrGetDllHandle) N(LdrGetDllHandleEx) N(LdrLoadDll) N(LdrUnloadDll) N(LdrAddRefDll) N(LdrDisableThreadCalloutsForDll) N(LdrGetProcedureAddress) N(LdrGetProcedureAddressEx) N(LdrGetProcedureAddressForCaller)
    N(LdrLockLoaderLock) N(LdrUnlockLoaderLock) N(LdrRegisterDllNotification) N(LdrUnregisterDllNotification) N(LdrResolveDelayLoadedAPI) N(LdrFindResource_U) N(LdrAccessResource)
    N(RtlImageNtHeader) N(RtlImageDirectoryEntryToData) N(RtlImageRvaToVa)
    { NULL, NULL, NULL, NULL }
};

// Ảnh .sys cho máy chủ driver: không DllMain, không TLS, hàm nhập lấy ở bảng của nhân qua find. missing: số hàm chưa có, từng hàm đã báo ra stderr
Module *pe_driver_load(const char *host, u64 (*find)(const char *, const char *, u32), u32 *missing, u32 *err);
Module *pe_driver_load(const char *host, u64 (*find)(const char *, const char *, u32), u32 *missing, u32 *err) {
    Image *im = map_image(host, NULL, 0, err, false); *missing = 0; if (!im) return NULL;
    Module *m = &im->m; Dir t = im->dir[1]; *err = 193;
    for (u64 at = t.rva; t.rva; at += 20) {
        u8 *d = at_rva(m, at, 20); if (!d) return NULL;
        u32 name = rd32(d + 12), iat = rd32(d + 16), look = rd32(d) ? rd32(d) : iat; if (!name || !iat) break;
        const char *dll = str_rva(m, name); if (!dll) return NULL;
        for (u64 k = 0;; k += 8) {
            u8 *from = at_rva(m, look + k, 8), *to = at_rva(m, iat + k, 8); if (!from || !to) return NULL;
            u64 v = rd64(from), got; if (!v) break;
            const char *fn = v >> 63 ? NULL : str_rva(m, v + 2); if (!(v >> 63) && !fn) return NULL;
            if (!(got = find(dll, fn, (u16)v))) { if (fn) fprintf(stderr, "vigil: driver %s cần %s!%s, engine chưa có\n", m->name, dll, fn); else fprintf(stderr, "vigil: driver %s cần %s!#%u, engine chưa có\n", m->name, dll, (u16)v); ++*missing; }
            wr64(to, got);
        }
    }
    u32 lc = im->dir[10].rva; u8 *cfg = lc ? at_rva(m, lc, 0x60) : NULL; u64 at = cfg ? rd64(cfg + 0x58) : 0; // cookie chống tràn: trình nạp của nhân phải đặt giá trị ngẫu nhiên
    if (at && in_image(m, at, 8)) { struct timespec now; clock_gettime(CLOCK_MONOTONIC, &now); wr64((void *)at, ((u64)now.tv_nsec * 0x9E3779B97F4A7C15ull ^ (u64)getpid() << 20 ^ m->base) >> 16 | 1); }
    link_module(m); ldr_add(im); protect_sections(im);
    *err = 0; return m;
}

// ======== mở EXE ========

static const char *load_error(u32 e) {
    if (e == 127 || e == 182) return e == 127 ? "missing DLL export" : "missing DLL ordinal";
    return e == 216 ? "đây không phải EXE x64 (có thể là bản 32 bit)" : e == 193 ? "tệp không phải EXE Windows hợp lệ" : e == 487 ? "vùng địa chỉ EXE cần đã bị chiếm" : e == 8 ? "không đủ bộ nhớ" : e == 126 ? "thiếu thư viện" : "không mở được tệp";
}
// Nạp EXE và mọi DLL nó cần. check_only: chỉ in những hàm engine còn thiếu.
void pe_start(const char *host_exe, bool check_only) {
    pthread_mutexattr_t a;
    pthread_mutexattr_init(&a); pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE);
    pthread_mutex_init(&load_lock, &a);
    const char *strict = getenv("VIGIL_DLL_STRICT");
    strict_dll = strict && !strcmp(strict, "1");
    check_mode = check_only;
    history_start();
    pthread_once(&index_once, index_tables);
    peb_init();
    bool net64 = false; // EXE .NET "AnyCPU": bộ chạy .NET viết riêng chạy nó thành tiến trình 64 bit như Windows x64; đường Wine Mono vẫn dùng bản 32 bit
    if (host_exe && getenv("VIGIL_CLR") && !strcmp(getenv("VIGIL_CLR"), "native")) { const int fd = open(host_exe, O_RDONLY | O_CLOEXEC); struct stat st; if (fd >= 0) { if (!fstat(fd, &st)) { u64 len = (u64)st.st_size; u8 *il = il_image(fd, &len, true); net64 = il != NULL; free(il); } close(fd); } }
    if (host_exe && wow_load && !net64) {
        Image *w = calloc(1, sizeof *w); u32 ss = 0;
        if (w && wow_load(host_exe, &w->m, &ss)) { w->exe = true; w->subsystem = ss; main_module = &w->m; if (check_only) exit(0); self = thread_new(1 << 20); if (!self) die("không cấp được luồng chính"); return; }
        free(w);
    }
    u32 e;
    Image *im = host_exe ? map_image(host_exe, NULL, 0, &e, false) : builtin_image("msi");
    if (!host_exe) {
        if (!im) die("msi.dll");
        strcpy(im->m.path, !strncmp(cmdline_utf8, "@vigil-driver", 13) ? "C:\\Windows\\System32\\vigil-driver.exe" : "C:\\Windows\\System32\\msiexec.exe");
        im->subsystem = 2;
    }
    if (!im) die("%s: %s", host_exe, load_error(e));
    im->exe = true;
    main_module = &im->m;
    history_dump("image", 0);
    link_module(main_module);
    ldr_add(im); // EXE luôn đứng đầu danh sách của PEB
    load("ntdll.dll", NULL, &e, 0);
    Module *k32 = load("kernel32.dll", NULL, &e, 0);
    load("kernelbase.dll", NULL, &e, 0);
    init_del(IMG(k32)); init_add(IMG(k32)); // Windows khởi tạo kernelbase trước kernel32, có mã đi theo danh sách này
    if ((e = bind_imports(im, NULL, 0)) || (e = tls_register(im))) die("không chạy được %s: %s", main_module->name, load_error(e));
    if (check_only) {
        printf("%s: %u hàm hoặc thư viện còn thiếu\n", main_module->name, missing_functions);
        exit(missing_functions != 0);
    }
    for (Module *m = modules; m; m = m->next) m->refs = PINNED; // DLL nạp cùng EXE ở lại tới hết tiến trình
    if (host_exe) protect_sections(im);
    u64 stack = im->stack < 1 << 20 ? 1 << 20 : im->stack > 256 << 20 ? 256 << 20 : im->stack;
    self = thread_new(stack);
    if (!self) die("không cấp được luồng chính");
    peb_finish(&start_info);
}
