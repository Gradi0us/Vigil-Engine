// vulkan-1.dll: cửa Vulkan của Windows nối thẳng xuống driver Vulkan của máy.
// Struct của Vulkan trên Windows x64 và trên ARM64 cùng một bố cục, nên con trỏ của chương trình đưa thẳng xuống được.
// Hầu hết các hàm nằm trong nt_vk_gen.h (tools/vksinh.py sinh từ vk.xml). Tệp này viết tay phần phải nghĩ:
//   - nạp driver, lấy con trỏ hàm, vkGetInstanceProcAddr, vkGetDeviceProcAddr
//   - lọc phần mở rộng: chỉ báo thứ mà mọi hàm của nó gọi được từ mã Windows
//   - surface và swapchain cho HWND. Có cửa sổ thật của máy thì dùng swapchain của driver,
//     không thì tự cấp ảnh, chép về bộ nhớ thường rồi đưa cho gui_present_image
//   - callback báo lỗi từ driver vào mã Windows
// và vài hàm Windows mà chỉ DXVK, VKD3D cần: D3DKMT*.
#define _GNU_SOURCE
#include "metric_api.h"
#include "vk_guest_memory.h"
#include "nt_ext.h"
#include "toi_uu.h"
#include <dlfcn.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#include "nt_vk_gen.h"

#define VK(n) static u64 h_##n(Cpu *c)
#define LEN(a) (sizeof(a) / sizeof(*(a)))

// ==== dấu phẩy động ====
// Chương trình đổi MXCSR là đổi thẳng thanh ghi của máy. Driver biên dịch shader phải tính theo kiểu mặc định.
static inline u64 fp_enter(void) {
#ifdef __aarch64__
    u64 v;
    __asm__ volatile("mrs %0, fpcr" : "=r"(v));
    if (__builtin_expect(v != 0, 0)) __asm__ volatile("msr fpcr, xzr");
    return v;
#elif defined(__x86_64__)
    u32 v = __builtin_ia32_stmxcsr();
    if (__builtin_expect((v & 0xffc0) != 0x1f80, 0)) { __builtin_ia32_ldmxcsr(0x1f80); return v; }
    return 0;
#else
    return 0;
#endif
}
static inline void fp_leave(u64 v) {
    if (__builtin_expect(v == 0, 1)) return;
#ifdef __aarch64__
    __asm__ volatile("msr fpcr, %0" :: "r"(v));
#elif defined(__x86_64__)
    __builtin_ia32_ldmxcsr((u32)v);
#endif
}

// ==== driver ====
typedef void *(*Gipa)(u64, const char *);
static void *host_lib;
static Gipa host_gipa, host_gdpa;
static pthread_once_t host_once = PTHREAD_ONCE_INIT;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER; // canh các danh sách dưới đây
static u32 cmd_hash[4096]; // số lệnh + 1

typedef struct Instance { struct Instance *next; u64 h; bool surface; } Instance;
typedef struct Device { struct Device *next; u64 h, phys; bool swapchain; u8 low; u32 low_align; int families; u32 family[16]; } Device;
typedef struct Queue { struct Queue *next; u64 h; Device *dev; u32 family; pthread_mutex_t m; } Queue;
static Instance *instances; static Device *devices; static Queue *_Atomic queues;
static int device_count;
static GuestAllocations guest_memory = GUEST_ALLOCATIONS_INIT;
uint64_t vigil_guest_vk_bytes(void);
uint64_t vigil_guest_vk_bytes(void) { return guest_total(&guest_memory); }

static u32 hash_str(const char *s) { u32 h = 2166136261u; for (; *s; s++) h = (h ^ (u8)*s) * 16777619u; return h ^ h >> 13; }
static int cmd_find(const char *name) {
    for (u32 h = hash_str(name);; h++) { u32 k = cmd_hash[h & 4095]; if (!k) return -1; if (!strcmp(vk_cmd[k - 1].name, name)) return (int)k - 1; }
}
static void host_open(void) {
    for (u32 k = 0; k < C_COUNT; k++) { u32 h = hash_str(vk_cmd[k].name); while (cmd_hash[h & 4095]) h++; cmd_hash[h & 4095] = k + 1; }
    const char *own = getenv("VIGIL_VULKAN"); // đường dẫn driver tự chọn, ví dụ Turnip
    if (own) host_lib = dlopen(own, RTLD_NOW | RTLD_LOCAL);
    if (!host_lib) host_lib = dlopen("libvulkan.so.1", RTLD_NOW | RTLD_LOCAL);
    if (!host_lib) host_lib = dlopen("libvulkan.so", RTLD_NOW | RTLD_LOCAL);
    if (host_lib) host_gipa = (Gipa)dlsym(host_lib, "vkGetInstanceProcAddr");
    if (!host_gipa) { fprintf(stderr, "vigil: máy này không có Vulkan (%s)\n", host_lib ? "thiếu vkGetInstanceProcAddr" : dlerror()); return; }
    host_gdpa = (Gipa)dlsym(host_lib, "vkGetDeviceProcAddr");
}
static bool host_ok(void) { pthread_once(&host_once, host_open); return host_gipa != NULL; }

// Một device: gọi thẳng hàm của driver. Từ hai device: gọi hàm của loader, nó tự tìm driver theo đối tượng.
static void *host_find(int k) {
    if (!host_ok()) return NULL;
    const char *n = vk_cmd[k].name; void *f = NULL;
    if (vk_cmd[k].level == 2 && device_count == 1 && host_gdpa) f = host_gdpa(devices->h, n);
    for (Instance *i = instances; !f && i; i = i->next) f = host_gipa(i->h, n);
    if (!f) f = host_gipa(0, n);
    return f ? f : dlsym(host_lib, n);
}
static void *vk_need(int k) {
    void *f = host_find(k);
    if (!f) die("driver Vulkan của máy không có %s", vk_cmd[k].name);
    atomic_store(&vk_fn[k], f);
    return f;
}
static void refresh(int lv) { // danh sách instance hay device vừa đổi
    for (int k = 0; k < C_COUNT; k++) if (vk_cmd[k].level >= lv) atomic_store(&vk_fn[k], host_find(k));
}

// ==== chuỗi pNext ====
typedef struct { char mem[32768]; size_t used; } Arena; // DXVK nối tới vài chục struct tính năng
static void *arena_get(Arena *a, size_t n) { n = (n + 15) & ~15ul; if (a->used + n > sizeof(a->mem)) return NULL; void *p = a->mem + a->used; a->used += n; return p; }
static u32 struct_size(u32 type) {
    size_t lo = 0, hi = LEN(vk_struct);
    while (lo < hi) { size_t mid = (lo + hi) / 2; if (vk_struct[mid].type < type) lo = mid + 1; else hi = mid; }
    return lo < LEN(vk_struct) && vk_struct[lo].type == type ? vk_struct[lo].size : 0;
}
static void *chain_find(const void *p, u32 type) {
    for (const VkBaseInStructure *s = p; s; s = s->pNext) if ((u32)s->sType == type) return (void *)(uintptr_t)s;
    return NULL;
}
// Chép chuỗi, bỏ mọi struct có sType là drop hoặc drop2. Không bao giờ sửa vùng nhớ của chương trình. Gặp struct lạ thì nối thẳng phần còn lại.
static const void *chain_copy(Arena *a, const void *p, u32 drop, u32 drop2) {
    const void *first = NULL; const void **link = &first;
    for (const VkBaseInStructure *s = p; s; s = s->pNext) {
        if ((u32)s->sType == drop || (u32)s->sType == drop2) continue;
        u32 n = struct_size((u32)s->sType);
        VkBaseInStructure *d = n ? arena_get(a, n) : NULL;
        if (!d) { *link = s; return first; }
        memcpy(d, s, n);
        d->pNext = NULL;
        *link = d; link = (const void **)&d->pNext;
    }
    return first;
}

// ==== phần mở rộng ====
bool vk32_hidden(const char *ext); u32 vk32_report(Cpu *c, u64 fn, const u64 *a, bool utils); // nt_wow_vk.c
static u64 vk_api(const char *n) { u64 at = api_address("vulkan-1", n); return at ? at : api_address("vkext", n); } // "vkext": hàm mở rộng, vulkan-1.dll không xuất
void gui_native_release(void) __attribute__((weak)); // trả mặt vẽ lại cho phần giao diện
#ifdef __ANDROID__
#define HOST_SURFACE_EXT "VK_KHR_android_surface"
void *gui_native_window(u64 hwnd) __attribute__((weak)); // ANativeWindow của cửa sổ, do phần giao diện Android cấp
static bool host_window(void) { return gui_native_window != NULL; }
#else
#define HOST_SURFACE_EXT "VK_EXT_headless_surface"
static bool host_window(void) { static int on = -1; if (on < 0) { const char *e = getenv("VIGIL_VK_WSI"); on = e && !strcmp(e, "driver"); } return on; } // chỉ để thử đường swapchain của driver
#endif

static const VkExtensionProperties wsi_instance[] = { { "VK_KHR_surface", 25 }, { "VK_KHR_win32_surface", 6 }, { "VK_KHR_get_surface_capabilities2", 1 } };
static const VkExtensionProperties wsi_device[] = { { "VK_KHR_swapchain", 70 }, { "VK_KHR_swapchain_mutable_format", 1 }, { "VK_KHR_present_id", 1 }, { "VK_KHR_present_wait", 1 } };
enum { OPTIONAL = 2 }; // từ phần thứ hai trở đi: khi dùng swapchain của driver thì chỉ có nếu driver có
static bool in_list(const VkExtensionProperties *l, size_t n, const char *name) { for (size_t k = 0; k < n; k++) if (!strcmp(l[k].extensionName, name)) return true; return false; }
static bool ext_known(const char *name, bool device) {
    size_t lo = 0, hi = LEN(vk_ext);
    while (lo < hi) { size_t mid = (lo + hi) / 2; if (strcmp(vk_ext[mid].name, name) < 0) lo = mid + 1; else hi = mid; }
    return lo < LEN(vk_ext) && !strcmp(vk_ext[lo].name, name) && vk_ext[lo].device == device;
}
static VkExtensionProperties *host_exts(u64 phys, u32 *n) { // người gọi free
    VkExtensionProperties *p = NULL; u32 cap = 0; i32 r;
    do {
        r = phys ? H(vkEnumerateDeviceExtensionProperties)(phys, NULL, &cap, NULL) : H(vkEnumerateInstanceExtensionProperties)(NULL, &cap, NULL);
        free(p); p = calloc(cap + 1, sizeof(*p)); *n = cap;
        if (r || !p) break;
        r = phys ? H(vkEnumerateDeviceExtensionProperties)(phys, NULL, n, p) : H(vkEnumerateInstanceExtensionProperties)(NULL, n, p);
    } while (r == VK_INCOMPLETE);
    if (r || !p) *n = 0;
    return p;
}
static u32 list_out(const void *from, size_t each, u32 have, u32 *count, void *out) { // cách trả danh sách chung của Vulkan
    if (!out) { *count = have; return 0; }
    u32 n = *count < have ? *count : have;
    memcpy(out, from, n * each);
    *count = n;
    return n < have ? VK_INCOMPLETE : 0;
}
static u32 ext_list(u64 phys, const char *layer, u32 *count, void *out) {
    if (layer) { *count = 0; return 0; }
    if (!host_ok()) { *count = 0; return 0; }
    u32 n = 0, k = 0; u64 fp = fp_enter();
    VkExtensionProperties *p = host_exts(phys, &n);
    fp_leave(fp);
    if (!p) return (u32)VK_ERROR_OUT_OF_HOST_MEMORY;
    const VkExtensionProperties *own = phys ? wsi_device : wsi_instance; size_t owned = phys ? LEN(wsi_device) : LEN(wsi_instance);
    VkExtensionProperties *q = realloc(p, (n + 8) * sizeof(*p));
    if (!q) { free(p); return (u32)VK_ERROR_OUT_OF_HOST_MEMORY; }
    bool driver_has[LEN(wsi_device)] = { false };
    for (size_t j = 0; phys && j < owned; j++) driver_has[j] = in_list(q, n, own[j].extensionName);
    for (u32 i = 0; i < n; i++) if (ext_known(q[i].extensionName, phys != 0) && !(wow_on && vk32_hidden(q[i].extensionName)) && !in_list(own, owned, q[i].extensionName)) q[k++] = q[i];
    for (size_t j = 0; j < owned; j++) if (!phys || j < OPTIONAL || !host_window() || driver_has[j]) q[k++] = own[j];
    u32 r = list_out(q, sizeof(*q), k, count, out);
    free(q);
    return r;
}
VK(vkEnumerateInstanceExtensionProperties) { return ext_list(0, P(char, 0), P(u32, 1), P(void, 2)); }
VK(vkEnumerateDeviceExtensionProperties) { return ext_list(arg(c, 0), P(char, 1), P(u32, 2), P(void, 3)); }
VK(vkEnumerateInstanceLayerProperties) { *P(u32, 0) = 0; return 0; } // lớp của máy không phải lớp của Windows
VK(vkEnumerateDeviceLayerProperties) { *P(u32, 1) = 0; return 0; }
VK(vkEnumerateInstanceVersion) {
    if (!host_ok()) { *P(u32, 0) = 1u << 22; return 0; }
    u64 fp = fp_enter(); void *f = host_gipa(0, "vkEnumerateInstanceVersion"); u32 r = 0;
    if (f) r = (u32)((i32 (*)(void *))f)(P(void, 0)); else *P(u32, 0) = 1u << 22;
    fp_leave(fp);
    return r;
}

// ==== callback báo lỗi ====
typedef struct Callback { struct Callback *next; u64 fn, user, handle; int args; } Callback;
static Callback *callbacks;
static u32 guest_report(Callback *b, u64 *a, int n) {
    if (!self) return 0; // luồng riêng của driver không có TEB: bỏ qua, đừng để mã Windows chạy ở đó
    Cpu *g = &self->cpu;
    set_mxcsr(g, g->mxcsr);
    a[n - 1] = b->user;
    u32 v = wow_on ? vk32_report(g, b->fn, a, n == 4) : (u32)guest_call(g, b->fn, n, a);
    fp_enter();
    return v;
}
static u32 on_message(u32 severity, u32 kinds, const void *data, void *user) { return guest_report(user, (u64[]){ severity, kinds, (u64)data, 0 }, 4); }
static u32 on_report(u32 flags, u32 kind, u64 object, size_t where, i32 code, const char *layer, const char *text, void *user) {
    return guest_report(user, (u64[]){ flags, kind, object, where, (u32)code, (u64)layer, (u64)text, 0 }, 8);
}
static Callback *callback_new(u64 fn, u64 user) { Callback *b = calloc(1, sizeof(*b)); if (b) { b->fn = fn; b->user = user; } return b; }
static void callback_keep(Callback *b, u64 handle) { b->handle = handle; pthread_mutex_lock(&lock); b->next = callbacks; callbacks = b; pthread_mutex_unlock(&lock); }
static void callback_drop(u64 handle) {
    pthread_mutex_lock(&lock);
    for (Callback **p = &callbacks; *p; p = &(*p)->next) if ((*p)->handle == handle) { Callback *b = *p; *p = b->next; free(b); break; }
    pthread_mutex_unlock(&lock);
}
VK(vkCreateDebugUtilsMessengerEXT) {
    VkDebugUtilsMessengerCreateInfoEXT i = *P(VkDebugUtilsMessengerCreateInfoEXT, 1);
    Callback *b = callback_new(i.pfnUserCallback, (u64)i.pUserData);
    if (!b) return (u32)VK_ERROR_OUT_OF_HOST_MEMORY;
    i.pfnUserCallback = (u64)on_message; i.pUserData = b; i.pNext = NULL;
    i32 r = H(vkCreateDebugUtilsMessengerEXT)(arg(c, 0), &i, NULL, P(VkDebugUtilsMessengerEXT, 3));
    if (r) free(b); else callback_keep(b, *P(u64, 3));
    return (u32)r;
}
VK(vkDestroyDebugUtilsMessengerEXT) { if (arg(c, 1)) { H(vkDestroyDebugUtilsMessengerEXT)(arg(c, 0), arg(c, 1), NULL); callback_drop(arg(c, 1)); } return 0; }
VK(vkCreateDebugReportCallbackEXT) {
    VkDebugReportCallbackCreateInfoEXT i = *P(VkDebugReportCallbackCreateInfoEXT, 1);
    Callback *b = callback_new(i.pfnCallback, (u64)i.pUserData);
    if (!b) return (u32)VK_ERROR_OUT_OF_HOST_MEMORY;
    i.pfnCallback = (u64)on_report; i.pUserData = b; i.pNext = NULL;
    i32 r = H(vkCreateDebugReportCallbackEXT)(arg(c, 0), &i, NULL, P(VkDebugReportCallbackEXT, 3));
    if (r) free(b); else callback_keep(b, *P(u64, 3));
    return (u32)r;
}
VK(vkDestroyDebugReportCallbackEXT) { if (arg(c, 1)) { H(vkDestroyDebugReportCallbackEXT)(arg(c, 0), arg(c, 1), NULL); callback_drop(arg(c, 1)); } return 0; }

// ==== instance và device ====
// Chọn những tên đưa xuống driver. false: có tên chưa từng báo là có.
static bool ext_pick(const char *const *want, u32 n, u64 phys, const char **out, u32 *count) {
    const VkExtensionProperties *own = phys ? wsi_device : wsi_instance; size_t owned = phys ? LEN(wsi_device) : LEN(wsi_instance);
    for (u32 k = 0; k < n; k++) {
        if (in_list(own, owned, want[k])) continue;
        if (!ext_known(want[k], phys != 0)) { log_api("phần mở rộng %s không có", want[k]); return false; }
        out[(*count)++] = want[k];
    }
    return true;
}
VK(vkCreateInstance) {
    if (!host_ok()) return (u32)VK_ERROR_INCOMPATIBLE_DRIVER;
    VkInstanceCreateInfo i = *P(VkInstanceCreateInfo, 0);
    const char **names = calloc(i.enabledExtensionCount + 5, sizeof(char *)); u32 n = 0, have = 0;
    Arena a; a.used = 0;
    if (!names) return (u32)VK_ERROR_OUT_OF_HOST_MEMORY;
    if (!ext_pick(i.ppEnabledExtensionNames, i.enabledExtensionCount, 0, names, &n)) { free(names); return (u32)VK_ERROR_EXTENSION_NOT_PRESENT; }
    Instance *own = calloc(1, sizeof(*own));
    for (u32 k = 0; k < i.enabledExtensionCount; k++) if (!strcmp(i.ppEnabledExtensionNames[k], "VK_KHR_surface")) own->surface = true;
    u64 fp = fp_enter();
    VkExtensionProperties *h = host_exts(0, &have);
    // driver vẫn cần biết có surface, để device bật được swapchain và hiểu layout PRESENT_SRC
    static const char *const extra[] = { "VK_KHR_surface", "VK_KHR_get_surface_capabilities2", HOST_SURFACE_EXT };
    for (size_t k = 0; own->surface && k < LEN(extra); k++) if (in_list(h, have, extra[k]) && (k < 2 || host_window())) names[n++] = extra[k];
    if (wow_on && in_list(h, have, "VK_KHR_get_physical_device_properties2")) { bool on = false; for (u32 k = 0; k < n; k++) on |= !strcmp(names[k], "VK_KHR_get_physical_device_properties2"); if (!on) names[n++] = "VK_KHR_get_physical_device_properties2"; } // low_way() cần hỏi, kể cả khi chương trình chỉ dùng Vulkan 1.0
    free(h);
    i.ppEnabledExtensionNames = names; i.enabledExtensionCount = n;
    i.enabledLayerCount = 0; i.ppEnabledLayerNames = NULL;
    i.flags = 0;
    Callback *b = NULL;
    if (chain_find(i.pNext, VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT) || chain_find(i.pNext, VK_STRUCTURE_TYPE_DEBUG_REPORT_CALLBACK_CREATE_INFO_EXT)) {
        i.pNext = chain_copy(&a, i.pNext, VK_STRUCTURE_TYPE_DEBUG_REPORT_CALLBACK_CREATE_INFO_EXT, ~0u);
        VkDebugUtilsMessengerCreateInfoEXT *m = chain_find(i.pNext, VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT);
        if (m && (b = callback_new(m->pfnUserCallback, (u64)m->pUserData))) { m->pfnUserCallback = (u64)on_message; m->pUserData = b; }
    }
    bool unpinned = library_begin();
    i32 r = H(vkCreateInstance)(&i, NULL, P(VkInstance, 2));
    library_end(unpinned);
    fp_leave(fp);
    free(names);
    if (r) { free(own); free(b); return (u32)r; }
    own->h = *P(u64, 2);
    if (b) callback_keep(b, own->h);
    pthread_mutex_lock(&lock);
    own->next = instances; instances = own;
    refresh(1);
    pthread_mutex_unlock(&lock);
    return 0;
}
VK(vkDestroyInstance) {
    u64 h = arg(c, 0);
    if (!h) return 0;
    H(vkDestroyInstance)(h, NULL);
    callback_drop(h);
    pthread_mutex_lock(&lock);
    for (Instance **p = &instances; *p; p = &(*p)->next) if ((*p)->h == h) { Instance *i = *p; *p = i->next; free(i); break; }
    pthread_mutex_unlock(&lock);
    return 0;
}
// ==== bộ nhớ ánh xạ cho chương trình 32 bit ====
// Chương trình chỉ thấy địa chỉ dưới 2 GB, còn driver ánh xạ ở đâu tùy nó. Hai cách: bảo driver ánh xạ đúng chỗ đã giữ (VK_EXT_map_memory_placed),
// hoặc tự cấp vùng nhớ thấp rồi cho driver dùng (VK_EXT_external_memory_host).
enum { LOW_NONE, LOW_PLACED, LOW_IMPORT, MAP_PLACED_FEATURES = 1000272000, MAP_PLACED_PROPS = 1000272001, MAP_PLACED_INFO = 1000272002, HOST_POINTER = 0x80 }; // vk.xml đang dùng chưa có VK_EXT_map_memory_placed
typedef struct { u32 type; void *next; u32 placed, range, unmap; } PlacedFeatures;
typedef struct { u32 type; void *next; u64 align; } PlacedProps;
typedef struct { u32 type; const void *next; void *at; } PlacedInfo;
typedef struct LowMem { struct LowMem *next; u64 dev, mem, size; void *at; } LowMem; static LowMem *low_mems;
static u8 low_way(u64 phys, const char **names, u32 *n, u32 *align) {
    u32 have = 0; VkExtensionProperties *h = host_exts(phys, &have); u8 way = LOW_NONE; if (!h) return way;
    if (in_list(h, have, "VK_EXT_map_memory_placed") && in_list(h, have, "VK_KHR_map_memory2")) {
        PlacedFeatures f = { MAP_PLACED_FEATURES, NULL, 0, 0, 0 }; VkPhysicalDeviceFeatures2 q = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, .pNext = &f }; H(vkGetPhysicalDeviceFeatures2)(phys, &q); PlacedProps p = { MAP_PLACED_PROPS, NULL, 0 }; VkPhysicalDeviceProperties2 r = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, .pNext = &p }; H(vkGetPhysicalDeviceProperties2)(phys, &r); if (f.placed && p.align && p.align <= 65536) way = LOW_PLACED; }
    if (!way && in_list(h, have, "VK_EXT_external_memory_host")) { VkPhysicalDeviceExternalMemoryHostPropertiesEXT p = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_MEMORY_HOST_PROPERTIES_EXT }; VkPhysicalDeviceProperties2 r = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, .pNext = &p }; H(vkGetPhysicalDeviceProperties2)(phys, &r); if (p.minImportedHostPointerAlignment && p.minImportedHostPointerAlignment <= 65536) { way = LOW_IMPORT; *align = (u32)p.minImportedHostPointerAlignment; } }
    static const char *const want[][2] = { { NULL, NULL }, { "VK_EXT_map_memory_placed", "VK_KHR_map_memory2" }, { "VK_EXT_external_memory_host", NULL } };
    for (int k = 0; k < 2 && want[way][k]; k++) { bool on = false; for (u32 j = 0; j < *n; j++) on |= !strcmp(names[j], want[way][k]); if (!on) names[(*n)++] = want[way][k]; }
    if (!way) fprintf(stderr, "vigil: driver Vulkan không cho đặt bộ nhớ ánh xạ dưới 2 GB; chương trình 32 bit sẽ không ánh xạ được\n");
    free(h); return way;
}
static LowMem *low_find(u64 dev, u64 mem) { pthread_mutex_lock(&lock); LowMem *m = low_mems; while (m && (m->dev != dev || m->mem != mem)) m = m->next; pthread_mutex_unlock(&lock); return m; }
static void low_keep(u64 dev, u64 mem, u64 size, void *at) { LowMem *m = calloc(1, sizeof *m); if (!m) return; *m = (LowMem){ NULL, dev, mem, size, at }; pthread_mutex_lock(&lock); m->next = low_mems; low_mems = m; pthread_mutex_unlock(&lock); }
static void low_drop(u64 dev, u64 mem) { void *at = NULL; u64 size = 0; pthread_mutex_lock(&lock); for (LowMem **p = &low_mems; *p; p = &(*p)->next) if ((*p)->dev == dev && (*p)->mem == mem) { LowMem *m = *p; *p = m->next; at = m->at; size = m->size; free(m); break; } pthread_mutex_unlock(&lock); if (at) munmap(at, size); }

VK(vkCreateDevice) {
    VkDeviceCreateInfo i = *P(VkDeviceCreateInfo, 1); u64 phys = arg(c, 0);
    const char **names = calloc(i.enabledExtensionCount + 10, sizeof(char *)); u32 n = 0, have = 0;
    Device *d = calloc(1, sizeof(*d));
    if (!names || !d) { free(names); free(d); return (u32)VK_ERROR_OUT_OF_HOST_MEMORY; }
    if (!ext_pick(i.ppEnabledExtensionNames, i.enabledExtensionCount, phys, names, &n)) { free(names); free(d); return (u32)VK_ERROR_EXTENSION_NOT_PRESENT; }
    for (u32 k = 0; k < i.enabledExtensionCount; k++) if (!strcmp(i.ppEnabledExtensionNames[k], "VK_KHR_swapchain")) d->swapchain = true;
    u64 fp = fp_enter();
    if (d->swapchain) {
        VkExtensionProperties *h = host_exts(phys, &have);
        for (size_t k = 0; k < (host_window() ? LEN(wsi_device) : OPTIONAL); k++) if (in_list(h, have, wsi_device[k].extensionName)) names[n++] = wsi_device[k].extensionName;
        free(h);
    }
    i.ppEnabledExtensionNames = names; i.enabledExtensionCount = n;
    i.enabledLayerCount = 0; i.ppEnabledLayerNames = NULL;
    PlacedFeatures pf = { MAP_PLACED_FEATURES, NULL, 1, 0, 0 }; if (wow_on) { d->low = low_way(phys, names, &n, &d->low_align); }
    i.enabledExtensionCount = n; Arena a; a.used = 0;
    if (!host_window()) i.pNext = chain_copy(&a, i.pNext, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_ID_FEATURES_KHR, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_WAIT_FEATURES_KHR);
    if (d->low == LOW_PLACED) { pf.next = (void *)(uintptr_t)i.pNext; i.pNext = &pf; }
    bool unpinned = library_begin();
    i32 r = H(vkCreateDevice)(phys, &i, NULL, P(VkDevice, 3));
    library_end(unpinned);
    fp_leave(fp);
    free(names);
    if (r) { free(d); return (u32)r; }
    d->h = *P(u64, 3); d->phys = phys;
    const VkDeviceQueueCreateInfo *made = i.pQueueCreateInfos;
    for (u32 k = 0; k < i.queueCreateInfoCount && d->families < 16; k++) d->family[d->families++] = made[k].queueFamilyIndex;
    pthread_mutex_lock(&lock);
    d->next = devices; devices = d; device_count++;
    refresh(2);
    pthread_mutex_unlock(&lock);
    return 0;
}
static u64 features(Cpu *c, PFN_vkGetPhysicalDeviceFeatures2 f) {
    VkPhysicalDeviceFeatures2 *o = P(VkPhysicalDeviceFeatures2, 1);
    f(arg(c, 0), o);
    if (host_window()) return 0;
    VkPhysicalDevicePresentIdFeaturesKHR *i = chain_find(o->pNext, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_ID_FEATURES_KHR);
    VkPhysicalDevicePresentWaitFeaturesKHR *w = chain_find(o->pNext, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_WAIT_FEATURES_KHR);
    if (i) i->presentId = 1;
    if (w) w->presentWait = 1;
    return 0;
}
VK(vkGetPhysicalDeviceFeatures2) { return features(c, H(vkGetPhysicalDeviceFeatures2)); }
VK(vkGetPhysicalDeviceFeatures2KHR) { return features(c, H(vkGetPhysicalDeviceFeatures2KHR)); }
static Device *device_of(u64 h) { pthread_mutex_lock(&lock); Device *d = devices; while (d && d->h != h) d = d->next; pthread_mutex_unlock(&lock); return d; }
VK(vkAllocateMemory) {
    u64 device = arg(c, 0);
    const VkMemoryAllocateInfo *info = P(VkMemoryAllocateInfo, 1);
    VkDeviceMemory *out = P(VkDeviceMemory, 3);
    u64 fp = fp_enter();
    VkResult result = 1; Device *d = wow_on ? device_of(device) : NULL; void *low = NULL; VkMemoryAllocateInfo mine = *info; u64 size = info->allocationSize;
    if (d && d->low == LOW_IMPORT) {
        VkPhysicalDeviceMemoryProperties t; H(vkGetPhysicalDeviceMemoryProperties)(d->phys, &t); size = (size + d->low_align - 1) / d->low_align * d->low_align;
        if (info->memoryTypeIndex < t.memoryTypeCount && t.memoryTypes[info->memoryTypeIndex].propertyFlags & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT && (low = wow_mmap(size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0)) != MAP_FAILED) {
            VkMemoryHostPointerPropertiesEXT p = { .sType = VK_STRUCTURE_TYPE_MEMORY_HOST_POINTER_PROPERTIES_EXT }; VkImportMemoryHostPointerInfoEXT h = { .sType = VK_STRUCTURE_TYPE_IMPORT_MEMORY_HOST_POINTER_INFO_EXT, .pNext = info->pNext, .handleType = HOST_POINTER, .pHostPointer = low };
            if (!H(vkGetMemoryHostPointerPropertiesEXT)(device, HOST_POINTER, low, &p) && p.memoryTypeBits >> info->memoryTypeIndex & 1) { mine.pNext = &h; mine.allocationSize = size; result = H(vkAllocateMemory)(device, &mine, NULL, out); }
            if (result) { munmap(low, size); low = NULL; } } else low = NULL; }
    if (result) result = H(vkAllocateMemory)(device, info, NULL, out);
    if (d && !result) low_keep(device, *out, size, low);
    fp_leave(fp);
    if (result == 0) guest_allocated(&guest_memory, device, *out, info->allocationSize);
    return (u32)result;
}
VK(vkFreeMemory) {
    u64 device = arg(c, 0), handle = arg(c, 1);
    // Drop the record before the driver can recycle this handle on another thread.
    guest_released(&guest_memory, device, handle);
    u64 fp = fp_enter();
    H(vkFreeMemory)(device, handle, NULL);
    if (wow_on) low_drop(device, handle);
    fp_leave(fp);
    return 0;
}
static u32 map_memory(u64 dev, u64 mem, u64 off, u64 size, u32 flags, const void *next, void **out) {
    u64 fp = fp_enter(); i32 r; Device *d = wow_on ? device_of(dev) : NULL; LowMem *m = d ? low_find(dev, mem) : NULL;
    if (m && d->low == LOW_PLACED) { // ánh xạ cả khối: gỡ ra là driver trả luôn chỗ đã giữ
        void *at = wow_mmap(m->size, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0); if (at == MAP_FAILED) { fp_leave(fp); return (u32)VK_ERROR_OUT_OF_HOST_MEMORY; }
        PlacedInfo p = { MAP_PLACED_INFO, next, at }; VkMemoryMapInfoKHR i = { .sType = VK_STRUCTURE_TYPE_MEMORY_MAP_INFO_KHR, .pNext = &p, .flags = flags | 1, .memory = mem, .size = VK_WHOLE_SIZE }; r = H(vkMapMemory2KHR)(dev, &i, out); if (r) munmap(at, m->size); else *out = (char *)*out + off;
    } else r = H(vkMapMemory)(dev, mem, off, size, flags, out);
    fp_leave(fp);
    if (!r && wow_on && (u64)*out >> 31) { log_api("vkMapMemory: driver ánh xạ ở %p, chương trình 32 bit không với tới", *out); H(vkUnmapMemory)(dev, mem); *out = NULL; return (u32)VK_ERROR_MEMORY_MAP_FAILED; }
    return (u32)r;
}
VK(vkMapMemory) { return map_memory(arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3), U32(4), NULL, P(void *, 5)); }
VK(vkMapMemory2KHR) { const VkMemoryMapInfoKHR *i = P(VkMemoryMapInfoKHR, 1); return map_memory(arg(c, 0), i->memory, i->offset, i->size, i->flags, i->pNext, P(void *, 2)); }
VK(vkMapMemory2) { return h_vkMapMemory2KHR(c); }
VK(vkDestroyDevice) {
    u64 h = arg(c, 0);
    if (!h) return 0;
    H(vkDestroyDevice)(h, NULL);
    pthread_mutex_lock(&lock);
    for (Queue *q = queues; q; q = q->next) if (q->dev && q->dev->h == h) { q->dev = NULL; q->h = 0; } // ô để lại dùng cho queue sau: luồng khác có thể đang đi qua danh sách
    for (Device **p = &devices; *p; p = &(*p)->next) if ((*p)->h == h) { Device *d = *p; *p = d->next; free(d); device_count--; break; }
    guest_device_gone(&guest_memory, h, !device_count);
    if (device_count) refresh(2); // không refresh khi hết device: hàm cũ có thể còn được hỏi, và lần tạo sau sẽ đặt lại
    pthread_mutex_unlock(&lock);
    return 0;
}

// ==== lấy con trỏ hàm ====
static bool is_wsi(const char *n) { return strstr(n, "SurfaceKHR") || strstr(n, "SwapchainKHR") || strstr(n, "SwapchainImages") || strstr(n, "NextImage") || !strcmp(n, "vkQueuePresentKHR") || strstr(n, "PhysicalDeviceSurface") || strstr(n, "PresentRectangles") || strstr(n, "PresentModes") || strstr(n, "PresentCapabilities") || strstr(n, "Win32Presentation") || !strcmp(n, "vkWaitForPresentKHR"); }
VK(vkGetInstanceProcAddr) {
    u64 inst = arg(c, 0); const char *n = P(char, 1);
    if (!host_ok() || !n) return 0;
    int k = cmd_find(n);
    if (k < 0) { log_api("vkGetInstanceProcAddr(%s): engine không biết hàm này", n); return 0; }
    static const char *const global[] = { "vkGetInstanceProcAddr", "vkCreateInstance", "vkEnumerateInstanceVersion", "vkEnumerateInstanceExtensionProperties", "vkEnumerateInstanceLayerProperties" };
    for (size_t j = 0; j < LEN(global); j++) if (!strcmp(n, global[j])) return vk_api(n);
    if (!inst) return 0;
    if (is_wsi(n)) {
        bool on = false;
        pthread_mutex_lock(&lock);
        for (Instance *i = instances; i; i = i->next) if (i->h == inst) on = i->surface;
        pthread_mutex_unlock(&lock);
        return on ? vk_api(n) : 0;
    }
    return host_gipa(inst, n) ? vk_api(n) : 0;
}
VK(vkGetDeviceProcAddr) {
    u64 dev = arg(c, 0); const char *n = P(char, 1);
    if (!dev || !n || !host_ok()) return 0;
    int k = cmd_find(n);
    if (k < 0 || vk_cmd[k].level != 2) return 0;
    if (is_wsi(n)) { Device *d = device_of(dev); return d && d->swapchain ? vk_api(n) : 0; }
    return host_gdpa(dev, n) ? vk_api(n) : 0;
}

// ==== hàng đợi ====
// Engine cũng nộp việc của mình (chép khung, báo semaphore) vào hàng đợi của chương trình, từ luồng khác. Vulkan không cho hai luồng nộp cùng lúc.
static Queue *queue_find(u64 h) { for (Queue *q = queues; q; q = q->next) if (q->h == h) return q; return NULL; }
static void queue_add(u64 h, u64 dev, u32 family) {
    if (!h || queue_find(h)) return;
    Device *d = device_of(dev);
    pthread_mutex_lock(&lock);
    Queue *q = queue_find(h);
    if (!q && (q = queue_find(0))) { q->family = family; q->dev = d; q->h = h; }
    else if (!q && (q = calloc(1, sizeof(*q)))) { q->h = h; q->dev = d; q->family = family; pthread_mutex_init(&q->m, NULL); q->next = queues; queues = q; }
    pthread_mutex_unlock(&lock);
}
static Queue *queue_any(Device *d) {
    for (Queue *q = queues; q; q = q->next) if (q->dev == d && q->h) return q;
    u64 h = 0;
    H(vkGetDeviceQueue)(d->h, d->family[0], 0, &h);
    queue_add(h, d->h, d->family[0]);
    return queue_find(h);
}
static inline void q_lock(Queue *q) { if (q) pthread_mutex_lock(&q->m); }
static inline void q_unlock(Queue *q) { if (q) pthread_mutex_unlock(&q->m); }
VK(vkGetDeviceQueue) { u64 *out = P(u64, 3); H(vkGetDeviceQueue)(arg(c, 0), U32(1), U32(2), out); queue_add(*out, arg(c, 0), U32(1)); return 0; }
VK(vkGetDeviceQueue2) { u64 *out = P(u64, 2); H(vkGetDeviceQueue2)(arg(c, 0), P(void, 1), out); queue_add(*out, arg(c, 0), P(VkDeviceQueueInfo2, 1)->queueFamilyIndex); return 0; }
#define SUBMIT(n) VK(n) { Queue *q = queue_find(arg(c, 0)); u64 fp = fp_enter(); q_lock(q); i32 r = H(n)(arg(c, 0), U32(1), P(void, 2), arg(c, 3)); q_unlock(q); fp_leave(fp); return (u32)r; }
SUBMIT(vkQueueSubmit)
SUBMIT(vkQueueSubmit2)
SUBMIT(vkQueueSubmit2KHR)
SUBMIT(vkQueueBindSparse)
VK(vkQueueWaitIdle) { // không giữ khóa trong lúc chờ: việc đang chờ có thể do luồng khác nộp tiếp mới xong
    Queue *q = queue_find(arg(c, 0));
    if (!q) return (u32)H(vkQueueWaitIdle)(arg(c, 0));
    u64 dev = q->dev->h, fence = 0; VkFenceCreateInfo f = { .sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO }; u64 fp = fp_enter();
    i32 r = H(vkCreateFence)(dev, &f, NULL, &fence);
    if (!r) { q_lock(q); r = H(vkQueueSubmit)(q->h, 0, NULL, fence); q_unlock(q); }
    if (!r) r = H(vkWaitForFences)(dev, 1, &fence, 1, ~0ull);
    if (fence) H(vkDestroyFence)(dev, fence, NULL);
    fp_leave(fp);
    return (u32)r;
}

// ==== surface ====
typedef struct { u64 hwnd, host; } Surface; // host: surface thật của driver, 0 nếu engine tự trình
static bool surface_size(Surface *s, u32 *w, u32 *h) { int x = 0, y = 0; if (!gui_client_size(s->hwnd, &x, &y)) return false; *w = x > 0 ? (u32)x : 0; *h = y > 0 ? (u32)y : 0; return true; }
static u64 host_surface(u64 inst, u64 hwnd) {
    if (!host_window()) return 0;
    u64 out = 0; void *f; i32 r = -1;
#ifdef __ANDROID__
    struct { u32 type; const void *next; u32 flags; void *window; } i = { 1000008000, NULL, 0, gui_native_window(hwnd) };
    f = i.window ? host_gipa(inst, "vkCreateAndroidSurfaceKHR") : NULL;
#else
    (void)hwnd;
    struct { u32 type; const void *next; u32 flags; } i = { 1000256000, NULL, 0 };
    f = host_gipa(inst, "vkCreateHeadlessSurfaceEXT");
#endif
    if (f) r = ((i32 (*)(u64, const void *, const void *, u64 *))f)(inst, &i, NULL, &out);
    if (r && gui_native_release) gui_native_release();
    return r ? 0 : out;
}
VK(vkCreateWin32SurfaceKHR) {
    int w, h; u64 hwnd = (u64)P(VkWin32SurfaceCreateInfoKHR, 1)->hwnd;
    if (!gui_client_size(hwnd, &w, &h)) return (u32)VK_ERROR_NATIVE_WINDOW_IN_USE_KHR;
    Surface *s = calloc(1, sizeof(*s));
    if (!s) return (u32)VK_ERROR_OUT_OF_HOST_MEMORY;
    s->hwnd = hwnd; s->host = host_surface(arg(c, 0), hwnd);
    *P(u64, 3) = (u64)s;
    return 0;
}
VK(vkDestroySurfaceKHR) { Surface *s = P(Surface, 1); if (s && s->host) { H(vkDestroySurfaceKHR)(arg(c, 0), s->host, NULL); if (gui_native_release) gui_native_release(); } free(s); return 0; }
VK(vkGetPhysicalDeviceWin32PresentationSupportKHR) { (void)c; return 1; }
VK(vkGetPhysicalDeviceSurfaceSupportKHR) {
    Surface *s = P(Surface, 2);
    if (s->host) return (u32)H(vkGetPhysicalDeviceSurfaceSupportKHR)(arg(c, 0), U32(1), s->host, P(u32, 3));
    u32 n = 32; VkQueueFamilyProperties q[32];
    H(vkGetPhysicalDeviceQueueFamilyProperties)(arg(c, 0), &n, q);
    *P(u32, 3) = U32(1) < n && (q[U32(1)].queueFlags & (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT | VK_QUEUE_TRANSFER_BIT)) != 0;
    return 0;
}
enum { USAGE = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_INPUT_ATTACHMENT_BIT };
static u32 surface_caps(u64 phys, Surface *s, VkSurfaceCapabilitiesKHR *o) {
    u32 w, h;
    if (!surface_size(s, &w, &h)) return (u32)VK_ERROR_SURFACE_LOST_KHR;
    if (s->host) {
        i32 r = H(vkGetPhysicalDeviceSurfaceCapabilitiesKHR)(phys, s->host, o);
        if (r) return (u32)r;
    } else {
        VkPhysicalDeviceProperties p; VkFormatProperties f;
        H(vkGetPhysicalDeviceProperties)(phys, &p);
        H(vkGetPhysicalDeviceFormatProperties)(phys, VK_FORMAT_B8G8R8A8_UNORM, &f);
        *o = (VkSurfaceCapabilitiesKHR){ .minImageCount = 2, .maxImageCount = 8, .maxImageArrayLayers = 1, .supportedTransforms = 1, .currentTransform = 1, .supportedCompositeAlpha = 1,
            .supportedUsageFlags = USAGE | (f.optimalTilingFeatures & VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT ? VK_IMAGE_USAGE_STORAGE_BIT : 0u) };
        o->maxImageExtent.width = o->maxImageExtent.height = p.limits.maxImageDimension2D;
    }
    o->minImageExtent.width = w ? 1 : 0; o->minImageExtent.height = h ? 1 : 0;
    if (!w || !h) w = h = 0, o->minImageExtent = o->maxImageExtent = (VkExtent2D){ 0, 0 }; // cửa sổ thu nhỏ, như driver Windows
    else o->minImageExtent = o->maxImageExtent = (VkExtent2D){ w, h };
    o->currentExtent = (VkExtent2D){ w, h };
    o->currentTransform = 1; o->supportedTransforms |= 1;
    return 0;
}
VK(vkGetPhysicalDeviceSurfaceCapabilitiesKHR) { return surface_caps(arg(c, 0), P(Surface, 1), P(VkSurfaceCapabilitiesKHR, 2)); }
VK(vkGetPhysicalDeviceSurfaceCapabilities2KHR) { return surface_caps(arg(c, 0), (Surface *)P(VkPhysicalDeviceSurfaceInfo2KHR, 1)->surface, &P(VkSurfaceCapabilities2KHR, 2)->surfaceCapabilities); }

static const u32 show_format[] = { VK_FORMAT_B8G8R8A8_UNORM, VK_FORMAT_B8G8R8A8_SRGB, VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_R8G8B8A8_SRGB, VK_FORMAT_A2B10G10R10_UNORM_PACK32 };
static u32 surface_formats(u64 phys, VkSurfaceFormatKHR *o) {
    u32 n = 0;
    for (size_t k = 0; k < LEN(show_format); k++) {
        VkFormatProperties f;
        H(vkGetPhysicalDeviceFormatProperties)(phys, show_format[k], &f);
        if (f.optimalTilingFeatures & VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT) o[n++] = (VkSurfaceFormatKHR){ show_format[k], VK_COLOR_SPACE_SRGB_NONLINEAR_KHR };
    }
    return n;
}
VK(vkGetPhysicalDeviceSurfaceFormatsKHR) {
    Surface *s = P(Surface, 1); VkSurfaceFormatKHR f[8];
    if (s->host) return (u32)H(vkGetPhysicalDeviceSurfaceFormatsKHR)(arg(c, 0), s->host, P(u32, 2), P(VkSurfaceFormatKHR, 3));
    return list_out(f, sizeof(*f), surface_formats(arg(c, 0), f), P(u32, 2), P(void, 3));
}
VK(vkGetPhysicalDeviceSurfaceFormats2KHR) {
    Surface *s = (Surface *)P(VkPhysicalDeviceSurfaceInfo2KHR, 1)->surface; VkSurfaceFormatKHR f[64]; u32 have = 64, *count = P(u32, 2); VkSurfaceFormat2KHR *o = P(VkSurfaceFormat2KHR, 3);
    if (s->host) { i32 r = H(vkGetPhysicalDeviceSurfaceFormatsKHR)(arg(c, 0), s->host, &have, f); if (r < 0) return (u32)r; }
    else have = surface_formats(arg(c, 0), f);
    if (!o) { *count = have; return 0; }
    u32 n = *count < have ? *count : have;
    for (u32 k = 0; k < n; k++) o[k].surfaceFormat = f[k];
    *count = n;
    return n < have ? VK_INCOMPLETE : 0;
}
VK(vkGetPhysicalDeviceSurfacePresentModesKHR) {
    static const u32 mode[] = { VK_PRESENT_MODE_FIFO_KHR, VK_PRESENT_MODE_FIFO_RELAXED_KHR, VK_PRESENT_MODE_MAILBOX_KHR, VK_PRESENT_MODE_IMMEDIATE_KHR };
    Surface *s = P(Surface, 1);
    if (s->host) return (u32)H(vkGetPhysicalDeviceSurfacePresentModesKHR)(arg(c, 0), s->host, P(u32, 2), P(u32, 3));
    return list_out(mode, 4, LEN(mode), P(u32, 2), P(void, 3));
}
VK(vkGetPhysicalDevicePresentRectanglesKHR) {
    VkRect2D r = { 0 };
    if (!surface_size(P(Surface, 1), &r.extent.width, &r.extent.height)) return (u32)VK_ERROR_SURFACE_LOST_KHR;
    return list_out(&r, sizeof(r), 1, P(u32, 2), P(void, 3));
}
VK(vkGetDeviceGroupPresentCapabilitiesKHR) { VkDeviceGroupPresentCapabilitiesKHR *o = P(VkDeviceGroupPresentCapabilitiesKHR, 1); memset(o->presentMask, 0, sizeof(o->presentMask)); o->presentMask[0] = 1; o->modes = 1; return 0; }
VK(vkGetDeviceGroupSurfacePresentModesKHR) { *P(u32, 2) = 1; return 0; }

// ==== swapchain ====
enum { IMAGES = 8 };
typedef struct { u64 h, mem; u8 state; } Image; // state: 0 rảnh, 1 chương trình đang giữ
typedef struct {
    Device *dev; Surface *surf; u64 host;
    u32 w, h, format, count, next; _Atomic bool retired; bool coherent, fifo;
    Image img[IMAGES];
    u64 buf, bufmem; u32 *px, *turned;            // nơi driver chép khung ra; turned: bản đã đổi thứ tự màu
    u64 pool, cmd, fence; u32 pool_family;        // cấp ở lần trình đầu tiên
    u64 shown;                                    // số khung (VkPresentIdKHR) đã lên màn hình
    u64 due;                                      // mốc trình kế tiếp khi đồng bộ dọc
    pthread_mutex_t m; pthread_cond_t cv;
} Swapchain;

static u64 now_ns(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (u64)t.tv_sec * 1000000000ull + (u64)t.tv_nsec; }
static int memory_type(u64 phys, u32 bits, u32 want) {
    VkPhysicalDeviceMemoryProperties p;
    H(vkGetPhysicalDeviceMemoryProperties)(phys, &p);
    for (u32 k = 0; k < p.memoryTypeCount; k++) if (bits >> k & 1 && (p.memoryTypes[k].propertyFlags & want) == want) return (int)k;
    return -1;
}
static i32 memory_get(Device *d, const VkMemoryRequirements *q, int type, u64 image, u64 *out) {
    VkMemoryDedicatedAllocateInfo own = { .sType = VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO, .image = image };
    VkMemoryAllocateInfo i = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .pNext = image ? &own : NULL, .allocationSize = q->size, .memoryTypeIndex = (u32)type };
    return type < 0 ? VK_ERROR_OUT_OF_DEVICE_MEMORY : H(vkAllocateMemory)(d->h, &i, NULL, out);
}
static void swapchain_free(Swapchain *s) {
    u64 d = s->dev->h;
    if (s->host) H(vkDestroySwapchainKHR)(d, s->host, NULL);
    if (s->fence) H(vkDestroyFence)(d, s->fence, NULL);
    if (s->pool) H(vkDestroyCommandPool)(d, s->pool, NULL);
    if (s->buf) H(vkDestroyBuffer)(d, s->buf, NULL);
    if (s->bufmem) H(vkFreeMemory)(d, s->bufmem, NULL);
    for (u32 k = 0; k < s->count; k++) { if (s->img[k].h) H(vkDestroyImage)(d, s->img[k].h, NULL); if (s->img[k].mem) H(vkFreeMemory)(d, s->img[k].mem, NULL); }
    pthread_mutex_destroy(&s->m); pthread_cond_destroy(&s->cv);
    free(s->turned); free(s);
}
static VkImageCreateInfo swapchain_image(const VkSwapchainCreateInfoKHR *i, Arena *a) {
    VkImageCreateInfo o = { .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D, .format = i->imageFormat, .extent = { i->imageExtent.width, i->imageExtent.height, 1 }, .mipLevels = 1, .arrayLayers = 1,
        .samples = 1, .tiling = VK_IMAGE_TILING_OPTIMAL, .usage = i->imageUsage | VK_IMAGE_USAGE_TRANSFER_SRC_BIT, .sharingMode = i->imageSharingMode,
        .queueFamilyIndexCount = i->imageSharingMode ? i->queueFamilyIndexCount : 0, .pQueueFamilyIndices = i->pQueueFamilyIndices };
    const VkImageFormatListCreateInfo *l = chain_find(i->pNext, VK_STRUCTURE_TYPE_IMAGE_FORMAT_LIST_CREATE_INFO);
    if (i->flags & VK_SWAPCHAIN_CREATE_MUTABLE_FORMAT_BIT_KHR) o.flags |= VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT | VK_IMAGE_CREATE_EXTENDED_USAGE_BIT;
    if (l && l->viewFormatCount) { VkImageFormatListCreateInfo *n = arena_get(a, sizeof(*n)); *n = *l; n->pNext = NULL; o.pNext = n; }
    return o;
}
static i32 swapchain_images(Swapchain *s, const VkSwapchainCreateInfoKHR *i) {
    Arena a; a.used = 0;
    VkImageCreateInfo ci = swapchain_image(i, &a); VkMemoryRequirements q; i32 r; u64 d = s->dev->h, phys = s->dev->phys;
    for (; s->count < i->minImageCount && s->count < IMAGES; s->count++) {
        Image *m = &s->img[s->count];
        if ((r = H(vkCreateImage)(d, &ci, NULL, &m->h))) return r;
        H(vkGetImageMemoryRequirements)(d, m->h, &q);
        int t = memory_type(phys, q.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        if ((r = memory_get(s->dev, &q, t < 0 ? memory_type(phys, q.memoryTypeBits, 0) : t, m->h, &m->mem)) || (r = H(vkBindImageMemory)(d, m->h, m->mem, 0))) { s->count++; return r; }
    }
    VkBufferCreateInfo b = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = (u64)s->w * s->h * 4, .usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT };
    if ((r = H(vkCreateBuffer)(d, &b, NULL, &s->buf))) return r;
    H(vkGetBufferMemoryRequirements)(d, s->buf, &q);
    int t = memory_type(phys, q.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_CACHED_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT); // CPU đọc: bắt buộc có bộ đệm, không thì chậm hàng chục lần
    s->coherent = t >= 0;
    if (t < 0) t = memory_type(phys, q.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_CACHED_BIT);
    if (t < 0) { t = memory_type(phys, q.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT); s->coherent = true; }
    if ((r = memory_get(s->dev, &q, t, 0, &s->bufmem)) || (r = H(vkBindBufferMemory)(d, s->buf, s->bufmem, 0))) return r;
    if ((r = H(vkMapMemory)(d, s->bufmem, 0, VK_WHOLE_SIZE, 0, (void **)&s->px))) return r;
    VkFenceCreateInfo f = { .sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
    if (i->imageFormat != VK_FORMAT_B8G8R8A8_UNORM && i->imageFormat != VK_FORMAT_B8G8R8A8_SRGB && !(s->turned = malloc(b.size))) return VK_ERROR_OUT_OF_HOST_MEMORY;
    return H(vkCreateFence)(d, &f, NULL, &s->fence);
}
VK(vkCreateSwapchainKHR) {
    const VkSwapchainCreateInfoKHR *i = P(VkSwapchainCreateInfoKHR, 1); Surface *surf = (Surface *)i->surface; Swapchain *old = (Swapchain *)i->oldSwapchain, *s; u32 w, h;
    if (old) {
        pthread_mutex_lock(&old->m);
        old->retired = true;
        pthread_cond_broadcast(&old->cv);
        pthread_mutex_unlock(&old->m);
    }
    if (!surface_size(surf, &w, &h)) return (u32)VK_ERROR_SURFACE_LOST_KHR;
    if (!i->imageExtent.width || !i->imageExtent.height) return (u32)VK_ERROR_INITIALIZATION_FAILED;
    if (!(s = calloc(1, sizeof(*s)))) return (u32)VK_ERROR_OUT_OF_HOST_MEMORY;
    pthread_condattr_t ca;
    pthread_condattr_init(&ca); pthread_condattr_setclock(&ca, CLOCK_MONOTONIC);
    pthread_mutex_init(&s->m, NULL); pthread_cond_init(&s->cv, &ca); pthread_condattr_destroy(&ca);
    s->dev = device_of(arg(c, 0)); s->surf = surf; s->w = i->imageExtent.width; s->h = i->imageExtent.height; s->format = i->imageFormat;
    s->fifo = i->presentMode == VK_PRESENT_MODE_FIFO_KHR || i->presentMode == VK_PRESENT_MODE_FIFO_RELAXED_KHR;
    i32 r; u64 fp = fp_enter();
    if (surf->host) {
        VkSwapchainCreateInfoKHR n = *i; Arena a; a.used = 0;
        n.pNext = chain_copy(&a, n.pNext, VK_STRUCTURE_TYPE_SURFACE_FULL_SCREEN_EXCLUSIVE_INFO_EXT, ~0u);
        n.surface = surf->host; n.oldSwapchain = old ? old->host : 0;
        r = H(vkCreateSwapchainKHR)(s->dev->h, &n, NULL, &s->host);
    } else r = swapchain_images(s, i);
    if (r) { swapchain_free(s); fp_leave(fp); return (u32)r; }
    fp_leave(fp);
    log_api("swapchain %ux%u, %u ảnh, định dạng %u%s", s->w, s->h, s->count, s->format, s->host ? ", của driver" : "");
    *P(u64, 3) = (u64)s;
    return 0;
}
VK(vkDestroySwapchainKHR) { Swapchain *s = P(Swapchain, 1); if (s) swapchain_free(s); return 0; }
VK(vkGetSwapchainImagesKHR) {
    Swapchain *s = P(Swapchain, 1); u64 h[IMAGES];
    if (s->host) return (u32)H(vkGetSwapchainImagesKHR)(arg(c, 0), s->host, P(u32, 2), P(u64, 3));
    for (u32 k = 0; k < s->count; k++) h[k] = s->img[k].h;
    return list_out(h, 8, s->count, P(u32, 2), P(void, 3));
}
static i32 swapchain_state(Swapchain *s) { // cửa sổ có còn khớp với ảnh không
    u32 w, h;
    if (!surface_size(s->surf, &w, &h)) return VK_ERROR_SURFACE_LOST_KHR;
    return s->retired || w != s->w || h != s->h ? VK_ERROR_OUT_OF_DATE_KHR : 0;
}
static u32 acquire(Swapchain *s, u64 timeout, u64 semaphore, u64 fence, u32 *index) {
    i32 r = swapchain_state(s);
    if (r) return (u32)r;
    if (s->host) return (u32)H(vkAcquireNextImageKHR)(s->dev->h, s->host, timeout, semaphore, fence, index);
    u64 end = now_ns() + timeout; bool forever = end < timeout; u32 k;
    pthread_mutex_lock(&s->m);
    for (;;) {
        if (s->retired) { pthread_mutex_unlock(&s->m); return (u32)VK_ERROR_OUT_OF_DATE_KHR; }
        for (k = 0; k < s->count && s->img[(s->next + k) % s->count].state; k++) {}
        if (k < s->count) break;
        u64 now = now_ns();
        if (!timeout || (!forever && now >= end)) { pthread_mutex_unlock(&s->m); return timeout ? VK_TIMEOUT : VK_NOT_READY; }
        // Đổi cỡ cửa sổ không đánh thức luồng đang chờ ảnh.
        u64 wake = !forever && end < now + 50000000 ? end : now + 50000000;
        struct timespec t = { (time_t)(wake / 1000000000), (long)(wake % 1000000000) };
        pthread_cond_timedwait(&s->cv, &s->m, &t);
        if ((r = swapchain_state(s))) { pthread_mutex_unlock(&s->m); return (u32)r; }
    }
    k = (s->next + k) % s->count;
    s->img[k].state = 1; s->next = (k + 1) % s->count;
    pthread_mutex_unlock(&s->m);
    // Ảnh rảnh là dùng được ngay. Vulkan không có cách báo semaphore từ CPU, nên nộp một lần rỗng chỉ để báo.
    VkSubmitInfo i = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .signalSemaphoreCount = semaphore != 0, .pSignalSemaphores = &semaphore };
    Queue *q = queue_any(s->dev);
    if (q) { q_lock(q); r = H(vkQueueSubmit)(q->h, 1, &i, fence); q_unlock(q); }
    else r = VK_ERROR_OUT_OF_HOST_MEMORY;
    if (r) {
        pthread_mutex_lock(&s->m);
        s->img[k].state = 0;
        pthread_cond_broadcast(&s->cv);
        pthread_mutex_unlock(&s->m);
    } else *index = k;
    return (u32)r;
}
VK(vkAcquireNextImageKHR) { u64 fp = fp_enter(); u32 r = acquire(P(Swapchain, 1), arg(c, 2), arg(c, 3), arg(c, 4), P(u32, 5)); fp_leave(fp); return r; }
VK(vkAcquireNextImage2KHR) { const VkAcquireNextImageInfoKHR *i = P(VkAcquireNextImageInfoKHR, 1); u64 fp = fp_enter(); u32 r = acquire((Swapchain *)i->swapchain, i->timeout, i->semaphore, i->fence, P(u32, 2)); fp_leave(fp); return r; }

static i32 record_copy(Swapchain *s, Queue *q, u32 index) {
    u64 d = s->dev->h; i32 r;
    if (s->pool && s->pool_family != q->family) { H(vkDestroyCommandPool)(d, s->pool, NULL); s->pool = 0; }
    if (!s->pool) {
        VkCommandPoolCreateInfo p = { .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, .queueFamilyIndex = q->family };
        if ((r = H(vkCreateCommandPool)(d, &p, NULL, &s->pool))) return r;
        s->pool_family = q->family;
        VkCommandBufferAllocateInfo a = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = s->pool, .commandBufferCount = 1 };
        if ((r = H(vkAllocateCommandBuffers)(d, &a, &s->cmd))) return r;
    }
    VkCommandBufferBeginInfo b = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT };
    if ((r = H(vkBeginCommandBuffer)(s->cmd, &b))) return r;
    VkImageMemoryBarrier m = { .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT, .dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT, .oldLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, .newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
        .srcQueueFamilyIndex = ~0u, .dstQueueFamilyIndex = ~0u, .image = s->img[index].h, .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } };
    const bool tight = opt_on(OPT_GPU_BARRIER); if (tight) { m.srcAccessMask = 0; opt_count(OPT_GPU_BARRIER, 0); } // semaphore của chương trình được chờ đúng ở tầng chép (xem present)
    H(vkCmdPipelineBarrier)(s->cmd, tight ? VK_PIPELINE_STAGE_TRANSFER_BIT : VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 1, &m);
    VkBufferImageCopy z = { .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, .imageExtent = { s->w, s->h, 1 } };
    H(vkCmdCopyImageToBuffer)(s->cmd, s->img[index].h, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, s->buf, 1, &z);
    m.srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT; m.dstAccessMask = 0; m.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL; m.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    VkBufferMemoryBarrier h = { .sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT, .dstAccessMask = VK_ACCESS_HOST_READ_BIT, .srcQueueFamilyIndex = ~0u, .dstQueueFamilyIndex = ~0u, .buffer = s->buf, .size = VK_WHOLE_SIZE };
    H(vkCmdPipelineBarrier)(s->cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 0, NULL, 1, &h, 1, &m);
    return H(vkEndCommandBuffer)(s->cmd);
}
static void show(Swapchain *s) {
    const u32 *px = s->px; size_t n = (size_t)s->w * s->h;
    if (!s->coherent) { VkMappedMemoryRange g = { .sType = VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE, .memory = s->bufmem, .size = VK_WHOLE_SIZE }; H(vkInvalidateMappedMemoryRanges)(s->dev->h, 1, &g); }
    if (s->turned) {
        u32 *restrict o = s->turned;
        if (s->format == VK_FORMAT_A2B10G10R10_UNORM_PACK32) for (size_t k = 0; k < n; k++) { u32 v = px[k]; o[k] = (v >> 2 & 0xff) << 16 | (v >> 12 & 0xff) << 8 | (v >> 22 & 0xff) | 0xff000000u; }
        else for (size_t k = 0; k < n; k++) { u32 v = px[k]; o[k] = (v & 0xff00ff00u) | (v & 0xff) << 16 | (v >> 16 & 0xff); }
        px = o;
    }
    gui_present_image(s->surf->hwnd, px, (int)s->w, (int)s->h, (int)s->w * 4);
    if (s->fifo) { // 60 khung mỗi giây. Backend có nhịp thật của màn hình thì gui_present_image đã chặn sẵn, ở đây không ngủ thêm
        u64 t = now_ns();
        if (s->due > t) { struct timespec w = { (time_t)(s->due / 1000000000), (long)(s->due % 1000000000) }; clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &w, NULL); }
        else s->due = t;
        s->due += 16666667;
    }
}
static u32 present_host(Queue *q, const VkPresentInfoKHR *p) {
    VkPresentInfoKHR n = *p; u64 h[16];
    if (n.swapchainCount > 16) return (u32)VK_ERROR_OUT_OF_HOST_MEMORY;
    for (u32 k = 0; k < n.swapchainCount; k++) h[k] = ((Swapchain *)n.pSwapchains[k])->host;
    n.pSwapchains = h;
    q_lock(q); i32 r = H(vkQueuePresentKHR)(q->h, &n); q_unlock(q);
    for (u32 k = 0; r >= 0 && k < n.swapchainCount; k++) { // cỡ cửa sổ là chuyện của engine, driver không biết
        i32 one = swapchain_state((Swapchain *)p->pSwapchains[k]);
        if (one) { r = one; if (n.pResults) n.pResults[k] = one; }
    }
    return (u32)r;
}
static u32 present(Queue *q, const VkPresentInfoKHR *p) {
    u64 cmd[16]; u32 n = p->swapchainCount; i32 r = 0, worst = 0;
    if (!n || n > 16) return (u32)VK_ERROR_OUT_OF_HOST_MEMORY;
    frame_present(); METRIC_API(3);
    if (((Swapchain *)p->pSwapchains[0])->host) return present_host(q, p);
    Swapchain *first = (Swapchain *)p->pSwapchains[0]; u64 d = first->dev->h;
    for (u32 k = 0; k < n && !r; k++) { Swapchain *s = (Swapchain *)p->pSwapchains[k]; r = record_copy(s, q, p->pImageIndices[k]); cmd[k] = s->cmd; }
    u32 wait_few[16], *wait = p->waitSemaphoreCount <= 16 ? wait_few : malloc(p->waitSemaphoreCount * 4);
    if (!wait) return (u32)VK_ERROR_OUT_OF_HOST_MEMORY;
    for (u32 k = 0; k < p->waitSemaphoreCount; k++) wait[k] = opt_on(OPT_GPU_BARRIER) ? VK_PIPELINE_STAGE_TRANSFER_BIT : VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
    VkSubmitInfo i = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .waitSemaphoreCount = p->waitSemaphoreCount, .pWaitSemaphores = p->pWaitSemaphores, .pWaitDstStageMask = wait, .commandBufferCount = r ? 0 : n, .pCommandBuffers = cmd };
    q_lock(q); i32 e = H(vkQueueSubmit)(q->h, 1, &i, first->fence); q_unlock(q);
    if (!e) e = H(vkWaitForFences)(d, 1, &first->fence, 1, ~0ull);
    if (!e) H(vkResetFences)(d, 1, &first->fence);
    if (wait != wait_few) free(wait);
    if (!r) r = e;
    const VkPresentIdKHR *id = chain_find(p->pNext, VK_STRUCTURE_TYPE_PRESENT_ID_KHR);
    for (u32 k = 0; k < n; k++) {
        Swapchain *s = (Swapchain *)p->pSwapchains[k];
        if (!r) show(s);
        pthread_mutex_lock(&s->m);
        s->img[p->pImageIndices[k]].state = 0;
        if (!r && id && id->pPresentIds && id->pPresentIds[k] > s->shown) s->shown = id->pPresentIds[k];
        pthread_cond_broadcast(&s->cv);
        pthread_mutex_unlock(&s->m);
        i32 one = r ? r : swapchain_state(s);
        if (p->pResults) p->pResults[k] = one;
        if (one && (!worst || one < 0)) worst = one;
    }
    return (u32)worst;
}
VK(vkQueuePresentKHR) { u64 fp = fp_enter(); u32 r = present(queue_find(arg(c, 0)), P(VkPresentInfoKHR, 1)); fp_leave(fp); return r; }

// Đường tự trình đưa khung lên màn hình ngay trong vkQueuePresentKHR, nên chờ ở đây là chờ lần gọi đó xong.
VK(vkWaitForPresentKHR) {
    Swapchain *s = P(Swapchain, 1); u64 id = arg(c, 2), timeout = arg(c, 3), end = now_ns() + timeout; bool forever = end < timeout; i32 r = 0;
    if (s->host) return (u32)H(vkWaitForPresentKHR)(s->dev->h, s->host, id, timeout);
    pthread_mutex_lock(&s->m);
    while (s->shown < id) {
        if ((r = swapchain_state(s))) break;
        u64 now = now_ns(), wake = !forever && end < now + 50000000 ? end : now + 50000000; // cửa sổ đổi cỡ thì không ai đánh thức: tự xem lại 20 lần mỗi giây
        if (!forever && now >= end) { r = VK_TIMEOUT; break; }
        struct timespec t = { (time_t)(wake / 1000000000), (long)(wake % 1000000000) };
        pthread_cond_timedwait(&s->cv, &s->m, &t);
    }
    pthread_mutex_unlock(&s->m);
    return (u32)r;
}

// ==== ảnh của swapchain do chương trình tự tạo (VkImageSwapchainCreateInfoKHR) ====
VK(vkCreateImage) {
    const VkImageCreateInfo *i = P(VkImageCreateInfo, 1); const VkImageSwapchainCreateInfoKHR *w = chain_find(i->pNext, VK_STRUCTURE_TYPE_IMAGE_SWAPCHAIN_CREATE_INFO_KHR);
    u64 fp = fp_enter(); i32 r;
    if (!w) r = H(vkCreateImage)(arg(c, 0), i, NULL, P(u64, 3));
    else {
        Arena a; a.used = 0; VkImageCreateInfo n = *i; Swapchain *s = (Swapchain *)w->swapchain;
        n.pNext = chain_copy(&a, i->pNext, VK_STRUCTURE_TYPE_IMAGE_SWAPCHAIN_CREATE_INFO_KHR, ~0u);
        n.usage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        VkImageSwapchainCreateInfoKHR to = *w;
        if (s && s->host) { to.swapchain = s->host; to.pNext = n.pNext; n.pNext = &to; }
        r = H(vkCreateImage)(arg(c, 0), &n, NULL, P(u64, 3));
    }
    fp_leave(fp);
    return (u32)r;
}
static u32 bind_images(Cpu *c, PFN_vkBindImageMemory2 f) {
    u32 n = U32(1); const VkBindImageMemoryInfo *i = P(VkBindImageMemoryInfo, 2); bool any = false;
    for (u32 k = 0; k < n; k++) any |= chain_find(i[k].pNext, VK_STRUCTURE_TYPE_BIND_IMAGE_MEMORY_SWAPCHAIN_INFO_KHR) != NULL;
    if (!any) return (u32)f(arg(c, 0), n, i);
    for (u32 k = 0; k < n; k++) {
        VkBindImageMemoryInfo b = i[k]; VkBindImageMemorySwapchainInfoKHR to; Arena a; a.used = 0;
        const VkBindImageMemorySwapchainInfoKHR *w = chain_find(b.pNext, VK_STRUCTURE_TYPE_BIND_IMAGE_MEMORY_SWAPCHAIN_INFO_KHR);
        if (w) {
            Swapchain *s = (Swapchain *)w->swapchain;
            b.pNext = chain_copy(&a, b.pNext, VK_STRUCTURE_TYPE_BIND_IMAGE_MEMORY_SWAPCHAIN_INFO_KHR, ~0u);
            if (s->host) { to = *w; to.swapchain = s->host; to.pNext = b.pNext; b.pNext = &to; } else b.memory = s->img[w->imageIndex].mem, b.memoryOffset = 0;
        }
        i32 r = f(arg(c, 0), 1, &b);
        if (r) return (u32)r;
    }
    return 0;
}
VK(vkBindImageMemory2) { return bind_images(c, H(vkBindImageMemory2)); }
VK(vkBindImageMemory2KHR) { return bind_images(c, H(vkBindImageMemory2KHR)); }

// ==== hàm Windows mà DXVK và VKD3D hỏi quanh GPU ====
#define F(n) static u64 f_##n(__attribute__((unused)) Cpu *c)
F(AllocateLocallyUniqueId) { static _Atomic u64 next = 0x10000; *P(u64, 0) = atomic_fetch_add(&next, 1); return 1; }
// Không có nhân đồ họa của Windows ở dưới: mọi việc chia sẻ tài nguyên qua D3DKMT đều báo không hỗ trợ
F(D3DKMTNone) { return 0xc00000bb; }
// DXVK gọi mỗi khi hủy luồng: tiến trình đang đóng thì đừng chờ luồng nào nữa. Cờ do process_exit của nt_core.c bật.
extern _Atomic int process_ending __attribute__((weak));
F(RtlDllShutdownInProgress) { return &process_ending && atomic_load(&process_ending) != 0; }
// Đường dẫn cho VKD3D (d3d12.dll tìm d3d12core.dll cạnh nó)
F(PathCchRemoveFileSpec) {
    u16 *p = P(u16, 0); size_t n = wlen(p), k = n;
    while (k && p[k - 1] != '\\') k--;
    if (!k) { if (!n) return 1; p[0] = 0; return 0; }
    if (k == n && k == 3 && p[1] == ':') return 1; // "C:\" không còn gì để bỏ
    if (!(k == 3 && p[1] == ':')) k--;
    p[k] = 0;
    return 0;
}
F(PathCchCombineEx) {
    u16 *o = P(u16, 0); size_t cap = arg(c, 1), n = 0; const u16 *a = P(u16, 2), *b = P(u16, 3); u16 t[1024];
    bool whole = b && b[0] && (b[1] == ':' || (b[0] == '\\' && b[1] == '\\'));
    if (!o || !cap) return 0x80070057;
    if (a && !whole) { while (a[n] && n < 1000) { t[n] = a[n]; n++; } if (n && t[n - 1] != '\\' && b && *b) t[n++] = '\\'; if (b && *b == '\\') b++; }
    for (; b && *b && n < 1023; b++) {
        u16 at = n ? t[n - 1] : '\\';
        if (at == '\\' && b[0] == '.' && (b[1] == '\\' || !b[1])) { if (b[1]) b++; continue; }
        if (at == '\\' && b[0] == '.' && b[1] == '.' && (b[2] == '\\' || !b[2])) { if (n > 3) { n--; while (n && t[n - 1] != '\\') n--; } b += b[2] ? 2 : 1; continue; }
        t[n++] = *b;
    }
    if (n >= cap) { o[0] = 0; return 0x8007007a; }
    memcpy(o, t, n * 2); o[n] = 0;
    return 0;
}
F(PathCchCombine) { return f_PathCchCombineEx(c); }

const Api api_vk[] = {
    VK_ROWS
    { "advapi32", "AllocateLocallyUniqueId", f_AllocateLocallyUniqueId, NULL }, { "ntdll", "RtlDllShutdownInProgress", f_RtlDllShutdownInProgress, NULL },
    { "shlwapi", "PathCchRemoveFileSpec", f_PathCchRemoveFileSpec, NULL }, { "shlwapi", "PathCchCombineEx", f_PathCchCombineEx, NULL }, { "shlwapi", "PathCchCombine", f_PathCchCombine, NULL },
#define K(n) { "gdi32", "D3DKMT" #n, f_D3DKMTNone, NULL }
    K(CloseAdapter), K(CreateDevice), K(DestroyAllocation), K(DestroyDevice), K(DestroyKeyedMutex), K(DestroySynchronizationObject), K(Escape), K(OpenAdapterFromLuid), K(OpenAdapterFromHdc), K(OpenAdapterFromGdiDisplayName),
    K(OpenResource2), K(OpenResourceFromNtHandle), K(OpenSyncObjectFromNtHandle), K(QueryResourceInfo), K(QueryResourceInfoFromNtHandle), K(ShareObjects), K(QueryAdapterInfo), K(QueryStatistics), K(QueryVideoMemoryInfo),
    K(EnumAdapters2), K(CreateAllocation), K(OpenResource), K(CreateDCFromMemory), K(DestroyDCFromMemory), K(SetProcessSchedulingPriorityClass),
    { NULL, NULL, NULL, NULL }
};
