// Vài lớp WinRT mà chương trình màn hình nền hay dùng: UISettings, AccessibilitySettings, ApiInformation.
// Mỗi đối tượng có nhiều giao diện; mỗi giao diện là một ô {vtbl} trong cùng khối, số thứ tự nằm ngay trước bảng.
#include "nt_ext.h"
#define F(n) static u64 rt_##n(__attribute__((unused)) Cpu *c)
#define E_NOTIMPL 0x80004001u
#define E_NOINTERFACE 0x80004002u
#define E_POINTER 0x80004003u
#define E_OUTOFMEMORY 0x8007000Eu
#define E_INVALIDARG 0x80070057u
#define REGDB_E_CLASSNOTREG 0x80040154u
enum { MAX_FACE = 6 };
u64 hstring_new(const char *s);                       // nt_com.c
void hstring_text(u64 h, char *out, int cap);
u32 winrt_factory(const char *name, const Guid *iid, void **out);

typedef struct { const char *name; Guid iid; const ApiFn *fn; int n; } Face; // fn: từ sau IInspectable
typedef struct { const char *name; const Face *face; int faces; } Class;
typedef struct Object Object;
typedef struct { u64 vt; Object *owner; } Slot;       // con trỏ giao diện trỏ vào ô này
struct Object { _Atomic u32 ref; const Class *k; Slot slot[MAX_FACE]; };

static const Guid unknown = { 0, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } },
    inspectable = { 0xAF86E2E0, 0xB12D, 0x4C6A, { 0x9C, 0x5A, 0xD7, 0xAA, 0x65, 0x10, 0x1E, 0x90 } },
    agile = { 0x94EA2B94, 0xE9CC, 0x49E0, { 0xC0, 0xFF, 0xEE, 0x64, 0xCA, 0x8F, 0x5B, 0x90 } };

F(qi) {
    Object *o = P(Slot, 0)->owner; const Guid *g = P(Guid, 1); u64 *out = P(u64, 2);
    if (!out) return E_POINTER;
    int i = guid_eq(g, &unknown) || guid_eq(g, &inspectable) || guid_eq(g, &agile) ? 0 : -1;
    for (int k = 0; i < 0 && k < o->k->faces; k++) if (guid_eq(g, &o->k->face[k].iid)) i = k;
    if (i < 0) { *out = 0; return E_NOINTERFACE; }
    atomic_fetch_add(&o->ref, 1); *out = (u64)&o->slot[i]; return 0;
}
F(addref) { return atomic_fetch_add(&P(Slot, 0)->owner->ref, 1) + 1; }
F(release) { Object *o = P(Slot, 0)->owner; u32 n = atomic_fetch_sub(&o->ref, 1) - 1; if (!n) free(o); return n; }
F(iids) {
    const Class *k = P(Slot, 0)->owner->k;
    if (!arg(c, 1) || !arg(c, 2)) return E_POINTER;
    *P(u32, 1) = 0; *P(u64, 2) = 0;
    Guid *g = proc_alloc(sizeof *g * (size_t)k->faces, false);                 // người gọi trả bằng CoTaskMemFree
    if (!g) return E_OUTOFMEMORY;
    for (int i = 0; i < k->faces; i++) g[i] = k->face[i].iid;
    *P(u32, 1) = (u32)k->faces; *P(u64, 2) = (u64)g; return 0;
}
F(class_name) { if (!arg(c, 1)) return E_POINTER; *P(u64, 1) = hstring_new(P(Slot, 0)->owner->k->name); return 0; }
F(trust) { if (!arg(c, 1)) return E_POINTER; *P(u32, 1) = 0; return 0; } // BaseTrust

static u32 make(const Class *k, void **out) {
    Object *o = calloc(1, sizeof *o);
    if (!o) return E_OUTOFMEMORY;
    atomic_init(&o->ref, 1); o->k = k;
    for (int i = 0; i < k->faces; i++) {
        // com_vtable nhớ theo địa chỉ mảng: mỗi giao diện cần một mảng riêng còn sống mãi.
        static struct { const Face *f; ApiFn fn[24]; } known[32];
        static int count; static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
        const Face *f = &k->face[i];
        pthread_mutex_lock(&mu);
        int j = 0;
        while (j < count && known[j].f != f) j++;
        if (j == count) {
            static const ApiFn base[6] = { rt_qi, rt_addref, rt_release, rt_iids, rt_class_name, rt_trust };
            if (count == 32 || f->n > 18) die("bảng WinRT");
            known[j].f = f; memcpy(known[j].fn, base, sizeof base);
            for (int m = 0; m < f->n; m++) known[j].fn[6 + m] = f->fn[m];
            count++;
        }
        pthread_mutex_unlock(&mu);
        o->slot[i] = (Slot){ com_vtable(f->name, known[j].fn, 6 + f->n), o };
    }
    *out = &o->slot[0];
    return 0;
}

// ---- thiết lập của Windows, hỏi qua đúng API thường để luôn khớp với phần còn lại ----
static u64 user(Cpu *c, const char *name, int n, const u64 *a) { u64 f = api_address("user32", name); return f ? guest_call(c, f, n, a) : 0; }
static u32 metric(Cpu *c, int i) { return (u32)user(c, "GetSystemMetrics", 1, (u64[]){ (u64)i }); }
static u32 parameter(Cpu *c, u32 what, u32 other) { u32 v = other; return user(c, "SystemParametersInfoW", 4, (u64[]){ what, 0, (u64)&v, 0 }) ? v : other; }
static u32 reg_dword(Cpu *c, const char *key, const char *value, u32 other) {
    u16 k[200], v[80]; u32 d = 0, n = 4;
    u64 f = api_address("advapi32", "RegGetValueW");
    a2w(key, -1, k, 200); a2w(value, -1, v, 80);
    return f && !(u32)guest_call(c, f, 7, (u64[]){ 0xFFFFFFFF80000001ull, (u64)k, (u64)v, 0x10, 0, (u64)&d, (u64)&n }) ? d : other;
}
static u64 size_out(Cpu *c, float w, float h) { float *o = P(float, 1); if (!o) return E_POINTER; o[0] = w; o[1] = h; return 0; }
static u64 u32_out(Cpu *c, u32 v) { if (!arg(c, 1)) return E_POINTER; *P(u32, 1) = v; return 0; }
static u64 bool_out(Cpu *c, int at, bool v) { if (!arg(c, at)) return E_POINTER; *P(u8, at) = v; return 0; }
static u64 color_out(Cpu *c, u32 argb) { u8 *o = P(u8, 2); if (!o) return E_POINTER; o[0] = (u8)(argb >> 24); o[1] = (u8)(argb >> 16); o[2] = (u8)(argb >> 8); o[3] = (u8)argb; return 0; }

// Sự kiện: thiết lập không đổi giữa chừng nên không bao giờ gọi, nhưng vẫn giữ và trả lượt tham chiếu như Windows.
typedef struct Hook { struct Hook *next; void *fn; } Hook;
static Hook *hooks; static pthread_mutex_t hook_mu = PTHREAD_MUTEX_INITIALIZER;
F(event_add) {
    if (!arg(c, 1) || !arg(c, 2)) return E_INVALIDARG;
    Hook *h = malloc(sizeof *h); if (!h) return E_OUTOFMEMORY;
    h->fn = P(void, 1); com_call(h->fn, 1, 0, NULL);
    pthread_mutex_lock(&hook_mu); h->next = hooks; hooks = h; pthread_mutex_unlock(&hook_mu);
    *P(u64, 2) = (u64)h; return 0;
}
F(event_remove) {
    pthread_mutex_lock(&hook_mu);
    Hook **p = &hooks; while (*p && (u64)*p != arg(c, 1)) p = &(*p)->next;
    Hook *h = *p; if (h) *p = h->next;
    pthread_mutex_unlock(&hook_mu);
    if (h) { com_call(h->fn, 2, 0, NULL); free(h); }
    return 0;
}

// ======== Windows.UI.ViewManagement.UISettings ========
F(hand) { return u32_out(c, metric(c, 46) ? 0 : 1); }                         // SM_MENUDROPALIGNMENT: khác 0 là tay trái
F(cursor_size) { return size_out(c, (float)metric(c, 13), (float)metric(c, 14)); }
F(bar_size) { return size_out(c, (float)metric(c, 2), (float)metric(c, 3)); }
F(arrow_size) { return size_out(c, (float)metric(c, 21), (float)metric(c, 20)); }
F(thumb_size) { return size_out(c, (float)metric(c, 10), (float)metric(c, 9)); }
F(message_duration) { return u32_out(c, parameter(c, 0x2016, 5)); }           // SPI_GETMESSAGEDURATION
F(animations) { return bool_out(c, 1, parameter(c, 0x1042, 1) != 0); }        // SPI_GETCLIENTAREAANIMATION
F(caret_browsing) { return bool_out(c, 1, parameter(c, 0x104C, 0) != 0); }    // SPI_GETCARETBROWSING
F(caret_blink) { return u32_out(c, (u32)user(c, "GetCaretBlinkTime", 0, NULL)); }
F(caret_width) { return u32_out(c, parameter(c, 0x2006, 1)); }                // SPI_GETCARETWIDTH
F(double_click) { return u32_out(c, (u32)user(c, "GetDoubleClickTime", 0, NULL)); }
F(hover_time) { return u32_out(c, parameter(c, 0x66, 400)); }                 // SPI_GETMOUSEHOVERTIME
F(element_color) {                                                            // UIElementType 0..15 theo thứ tự COLOR_*
    static const u8 index[16] = { 2, 9, 15, 18, 17, 13, 14, 3, 19, 26, 11, 6, 5, 8, 0, 0 };
    u32 e = U32(1), v;
    if (e > 13) return E_INVALIDARG;                                           // các màu từ 1000 trở đi chỉ có ở điện thoại
    v = (u32)user(c, "GetSysColor", 1, (u64[]){ index[e] });
    return color_out(c, 0xFF000000u | (v & 0xFF) << 16 | (v & 0xFF00) | (v >> 16 & 0xFF));
}
F(text_scale) { double *o = P(double, 1); if (!o) return E_POINTER; *o = reg_dword(c, "Software\\Microsoft\\Accessibility", "TextScaleFactor", 100) / 100.0; return 0; }
F(color_value) {
    // Bảy sắc độ của màu nhấn mặc định #0078D4, từ tối nhất tới sáng nhất
    static const u32 accent[7] = { 0xFF001A68, 0xFF003E92, 0xFF0067C0, 0xFF0078D4, 0xFF0091F8, 0xFF4CC2FF, 0xFF99EBFF };
    i32 k = I32(1);
    if (k < 0 || k > 8) return E_INVALIDARG;
    if (k >= 2) return color_out(c, accent[k - 2]);
    bool light = reg_dword(c, "Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", "AppsUseLightTheme", 1) != 0;
    return color_out(c, light == (k == 0) ? 0xFFFFFFFF : 0xFF000000);
}
F(effects) { return bool_out(c, 1, reg_dword(c, "Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", "EnableTransparency", 1) != 0); }
F(auto_hide) { return bool_out(c, 1, reg_dword(c, "Control Panel\\Accessibility", "DynamicScrollbars", 1) != 0); }
static const ApiFn ui1[] = { rt_hand, rt_cursor_size, rt_bar_size, rt_arrow_size, rt_thumb_size, rt_message_duration, rt_animations, rt_caret_browsing, rt_caret_blink, rt_caret_width, rt_double_click, rt_hover_time, rt_element_color },
    ui2[] = { rt_text_scale, rt_event_add, rt_event_remove }, ui3[] = { rt_color_value, rt_event_add, rt_event_remove },
    ui4[] = { rt_effects, rt_event_add, rt_event_remove }, ui5[] = { rt_auto_hide, rt_event_add, rt_event_remove },
    ui6[] = { rt_event_add, rt_event_remove, rt_event_add, rt_event_remove };
#define FACE(n, a, b, d, t) { n, { a, b, d, { P8 t } }, 
#define P8(x0, x1, x2, x3, x4, x5, x6, x7) x0, x1, x2, x3, x4, x5, x6, x7
#define COUNT(a) (int)(sizeof(a) / sizeof *(a))
static const Face ui_faces[] = {
    FACE("IUISettings", 0x85361600, 0x1c63, 0x4627, (0xbc, 0xb1, 0x3a, 0x89, 0xe0, 0xbc, 0x9c, 0x55)) ui1, COUNT(ui1) },
    FACE("IUISettings2", 0xbad82401, 0x2721, 0x44f9, (0xbb, 0x91, 0x2b, 0xb2, 0x28, 0xbe, 0x44, 0x2f)) ui2, COUNT(ui2) },
    FACE("IUISettings3", 0x03021be4, 0x5254, 0x4781, (0x81, 0x94, 0x51, 0x68, 0xf7, 0xd0, 0x6d, 0x7b)) ui3, COUNT(ui3) },
    FACE("IUISettings4", 0x52bb3002, 0x919b, 0x4d6b, (0x9b, 0x78, 0x8d, 0xd6, 0x6f, 0xf4, 0xb9, 0x3b)) ui4, COUNT(ui4) },
    FACE("IUISettings5", 0x5349d588, 0x0cb5, 0x5f05, (0xbd, 0x34, 0x70, 0x6b, 0x32, 0x31, 0xf0, 0xbd)) ui5, COUNT(ui5) },
    FACE("IUISettings6", 0xaef19bd7, 0xfe31, 0x5a04, (0xad, 0xa4, 0x46, 0x9a, 0xae, 0xc6, 0xdf, 0xa9)) ui6, COUNT(ui6) } };

// ======== Windows.UI.ViewManagement.AccessibilitySettings ========
F(high_contrast) { u32 v[4] = { 16, 0, 0, 0 }; user(c, "SystemParametersInfoW", 4, (u64[]){ 0x42, 16, (u64)v, 0 }); return bool_out(c, 1, v[1] & 1); }
F(contrast_name) { if (!arg(c, 1)) return E_POINTER; *P(u64, 1) = hstring_new("High Contrast Black"); return 0; }
static const ApiFn acc1[] = { rt_high_contrast, rt_contrast_name, rt_event_add, rt_event_remove };
static const Face acc_faces[] = { FACE("IAccessibilitySettings", 0xfe0e8147, 0xc4c0, 0x4562, (0xb9, 0x62, 0x13, 0x27, 0xb5, 0x2a, 0xd5, 0xb9)) acc1, COUNT(acc1) } };

static const Class objects[] = {
    { "Windows.UI.ViewManagement.UISettings", ui_faces, COUNT(ui_faces) },
    { "Windows.UI.ViewManagement.AccessibilitySettings", acc_faces, COUNT(acc_faces) } };

// ======== Windows.Foundation.Metadata.ApiInformation ========
// Trả lời theo những gì engine thật sự có, để chương trình chọn đường lùi của nó.
static bool known_type(const char *n) {
    for (int i = 0; i < COUNT(objects); i++) if (!strcmp(n, objects[i].name)) return true;
    return !strcmp(n, "Windows.Foundation.Metadata.ApiInformation");
}
F(type_present) { char n[256]; hstring_text(arg(c, 1), n, sizeof n); return bool_out(c, 2, known_type(n)); }
F(member_present) { return bool_out(c, 3, false); }
F(arity_present) { return bool_out(c, 4, false); }
F(contract_major) { char n[256]; hstring_text(arg(c, 1), n, sizeof n); return bool_out(c, 3, !strcmp(n, "Windows.Foundation.FoundationContract") && (u16)arg(c, 2) <= 4); }
F(contract_minor) { char n[256]; hstring_text(arg(c, 1), n, sizeof n); return bool_out(c, 4, !strcmp(n, "Windows.Foundation.FoundationContract") && (u16)arg(c, 2) <= 4); }
F(activate) {
    Object *o = P(Slot, 0)->owner;
    if (!arg(c, 1)) return E_POINTER;
    *P(u64, 1) = 0;
    for (int i = 0; i < COUNT(objects); i++) if (!strcmp(o->k->name, objects[i].name)) return make(&objects[i], P(void *, 1));
    return E_NOTIMPL;                                                         // lớp chỉ có hàm tĩnh
}
static const ApiFn act[] = { rt_activate },
    api1[] = { rt_type_present, rt_member_present, rt_arity_present, rt_member_present, rt_member_present, rt_member_present, rt_member_present, rt_member_present, rt_contract_major, rt_contract_minor };
#define ACTIVATION FACE("IActivationFactory", 0x35, 0, 0, (0xC0, 0, 0, 0, 0, 0, 0, 0x46)) act, 1 }
static const Face plain[] = { ACTIVATION }, api_faces[] = { ACTIVATION,
    FACE("IApiInformationStatics", 0x997439fe, 0xf681, 0x4a11, (0xb4, 0x16, 0xc1, 0x3a, 0x47, 0xe8, 0xba, 0x36)) api1, COUNT(api1) } };
static const Class factories[] = {
    { "Windows.UI.ViewManagement.UISettings", plain, 1 },
    { "Windows.UI.ViewManagement.AccessibilitySettings", plain, 1 },
    { "Windows.Foundation.Metadata.ApiInformation", api_faces, 2 } };

u32 winrt_factory(const char *name, const Guid *iid, void **out) {
    for (int i = 0; i < COUNT(factories); i++) if (!strcmp(name, factories[i].name)) {
        void *o; u32 hr = make(&factories[i], &o);
        if (hr) return hr;
        hr = com_call(o, 0, 2, (u64[]){ (u64)iid, (u64)out });
        com_call(o, 2, 0, NULL);
        return hr;
    }
    return REGDB_E_CLASSNOTREG;
}
