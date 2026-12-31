// Những gì chương trình hỏi về driver và thiết bị mà không cần driver nào: lớp của NtQuerySystemInformation, danh sách driver, winusb.dll, dòng WMI về thiết bị.
#include "nt_them_nhan2.h"
#include <stddef.h>

// ======== driver đang chạy ========
extern int drv_running(KernelModule *out, int max) __attribute__((weak)); // nt_driver.c
int nhan2_kernel_modules(KernelModule *out, int max) {
    static const KernelModule fixed[] = { { 0xFFFFF80000000000ull, 0x1046000, 1, "\\SystemRoot\\system32\\ntoskrnl.exe" }, { 0xFFFFF80001100000ull, 0x6000, 1, "\\SystemRoot\\system32\\hal.dll" } };
    int n = 0; while (n < 2 && n < max) { out[n] = fixed[n]; n++; }
    return n + (drv_running && n < max ? drv_running(out + n, max - n) : 0);
}

// ======== NtQuerySystemInformation: các lớp thêm ========
typedef struct { u32 next, threads; i64 private_ws; u32 hard, high; u64 cycles; i64 born, user, kernel; UStr name; i32 prio, pad; u64 pid, parent; u32 handles, session; u64 key, peak_virt, virt; u32 faults, pad2; u64 peak_ws, ws, pool[4], commit, peak_commit, private_, io[6]; } SysProc;
typedef struct { i64 kernel, user, born; u32 waited, pad; u64 start, pid, tid; i32 prio, base; u32 switches, state, reason, pad2; } SysThread;
_Static_assert(sizeof(SysProc) == 256 && sizeof(SysThread) == 80 && offsetof(SysProc, pid) == 80, "SYSTEM_PROCESS_INFORMATION");
static u32 all_processes(u8 *out, u32 cap, u32 *need) {
    enum { MAXP = 128, MAXT = 512 }; WinProc *p = malloc(MAXP * sizeof *p); u32 *ids = malloc(MAXT * 4), at = 0; int n = proc_list(p, MAXP); u8 *last = NULL; bool fits = true;
    for (int i = 0; i < n; i++) {
        const bool me = p[i].pid == (u32)getpid(); const int t = me ? thread_ids(ids, MAXT) : 0; const char *name = strrchr(p[i].path, '\\'); name = name ? name + 1 : p[i].path;
        const u32 chars = (u32)a2w(name, -1, NULL, 0), size = (u32)((sizeof(SysProc) + (u32)t * sizeof(SysThread) + chars * 2 + 2 + 7) & ~7ull);
        if (at + size > cap || !out) fits = false; // vẫn tính tiếp cỡ cần
        if (fits) {
            SysProc *o = (SysProc *)(void *)(out + at); memset(o, 0, size); SysThread *th = (SysThread *)(o + 1); u16 *text = (u16 *)(void *)(th + t); a2w(name, -1, text, chars + 1); long pages[2] = { 0 }; char f[64]; snprintf(f, sizeof f, "/proc/%u/statm", p[i].pid); FILE *sm = fopen(f, "re"); if (sm) { if (fscanf(sm, "%ld %ld", pages, pages + 1) != 2) pages[0] = pages[1] = 0; fclose(sm); }
            *o = (SysProc){ .threads = (u32)t, .born = (i64)p[i].born, .name = { (u16)(chars * 2), (u16)(chars * 2 + 2), 0, (u64)text }, .prio = 8, .pid = p[i].pid, .parent = p[i].parent, .session = 1 /* luồng của tiến trình khác: không biết nên để 0 */, .virt = (u64)pages[0] * 4096, .peak_virt = (u64)pages[0] * 4096, .ws = (u64)pages[1] * 4096, .peak_ws = (u64)pages[1] * 4096, .commit = (u64)pages[1] * 4096, .private_ = (u64)pages[1] * 4096 };
            for (int k = 0; k < t; k++) th[k] = (SysThread){ .pid = p[i].pid, .tid = ids[k], .prio = 8, .base = 8, .state = 5, .reason = 6 };
            if (last) wr4(last, (u32)(out + at - last)); last = out + at;
        }
        at += size;
    }
    free(p); free(ids); *need = at; return fits ? 0 : S_LEN;
}
static void sysproc32(u8 *o, const SysProc *p, const SysThread *t, const u16 *name) { // bố cục 32 bit: 184 byte, mỗi luồng 64
    u32 v[46] = { 0 }; memcpy(v, p, 56); const u32 at = (u32)(u64)o + 184 + p->threads * 64;
    v[14] = p->name.len | (u32)p->name.max << 16; v[15] = at; v[16] = (u32)p->prio; v[17] = (u32)p->pid; v[18] = (u32)p->parent; v[19] = p->handles; v[20] = p->session;
    v[22] = (u32)p->peak_virt; v[23] = (u32)p->virt; v[24] = p->faults; v[25] = (u32)p->peak_ws; v[26] = (u32)p->ws; v[31] = (u32)p->commit; v[32] = (u32)p->peak_commit; v[33] = (u32)p->private_; memcpy(o, v, 184);
    for (u32 i = 0; i < p->threads; i++) { u32 w[16] = { 0 }; memcpy(w, &t[i], 24); w[7] = (u32)t[i].start; w[8] = (u32)t[i].pid; w[9] = (u32)t[i].tid; w[10] = (u32)t[i].prio; w[11] = (u32)t[i].base; w[12] = t[i].switches; w[13] = t[i].state; w[14] = t[i].reason; memcpy(o + 184 + i * 64, w, 64); }
    memcpy(o + 184 + p->threads * 64, name, p->name.max);
}
static u32 all_processes32(u8 *out, u32 cap, u32 *need) { // dựng bản 64 bit rồi xếp lại
    u32 room = 1 << 16, size, at = 0; u8 *b = NULL, *last = NULL;
    for (;;) { b = realloc(b, room); u32 e = all_processes(b, room, &size); if (!e) break; if (e != S_LEN) { free(b); return e; } room = size + 4096; }
    bool fits = out != NULL;
    for (const u8 *p = b;; p += ((const SysProc *)(const void *)p)->next) {
        const SysProc *s = (const SysProc *)(const void *)p; const u32 z = (184 + s->threads * 64 + s->name.max + 7) & ~7u;
        if (at + z > cap) fits = false;
        if (fits) { sysproc32(out + at, s, (const SysThread *)(s + 1), (const u16 *)s->name.buf); wr4(out + at, 0); if (last) wr4(last, (u32)(out + at - last)); last = out + at; }
        at += z; if (!s->next) break;
    }
    free(b); *need = at; return fits ? 0 : S_LEN;
}
u32 nhan2_sysinfo(u32 cls, void *out, u32 cap, u32 *need) {
    extern struct Mod32 *wow_modules; u32 dummy; if (!need) need = &dummy; u8 b[32] = { 0 }; u32 n = 0; *need = 0;
    if (wow_modules && cls == 5) return all_processes32(out, cap, need);
    if (wow_modules && (cls == 11 || cls == 77)) { // cùng dữ liệu, con trỏ 4 byte: dòng 284 byte, bản có cỡ là 300
        KernelModule m[64]; const int k = nhan2_kernel_modules(m, 64); const u32 row = cls == 11 ? 284 : 300, head = cls == 11 ? 4 : 0; *need = head + (u32)k * row + (cls == 11 ? 0 : 2);
        if (cap < *need || !out) return S_LEN;
        memset(out, 0, *need); if (cls == 11) wr4(out, (u32)k);
        for (int i = 0; i < k; i++) {
            u8 *o = (u8 *)out + head + (u32)i * row; if (cls == 77) { wr2(o, 300); o += 4; }
            wr4(o + 8, (u32)m[i].base); wr4(o + 12, m[i].size); wr4(o + 16, 0x09004000); wr2(o + 20, (u16)i); wr2(o + 22, (u16)i); wr2(o + 24, m[i].loads);
            wr2(o + 26, (u16)(strrchr(m[i].path, '\\') + 1 - m[i].path)); snprintf((char *)o + 28, 256, "%s", m[i].path);
        }
        return 0;
    }
    switch (cls) {
    case 5: return all_processes(out, cap, need);
    case 11: case 77: { // RTL_PROCESS_MODULES, và bản có cỡ từng dòng
        KernelModule m[64]; const int k = nhan2_kernel_modules(m, 64); const u32 row = cls == 11 ? 296 : 320, head = cls == 11 ? 8 : 0, tail = cls == 11 ? 0 : 2; *need = head + (u32)k * row + tail;
        if (cap < *need || !out) return S_LEN;
        memset(out, 0, *need); if (cls == 11) wr4(out, (u32)k);
        for (int i = 0; i < k; i++) {
            u8 *o = (u8 *)out + head + (u32)i * row; if (cls == 77) { wr2(o, 320); o += 8; }
            wr8(o + 16, m[i].base); wr4(o + 24, m[i].size); wr4(o + 28, 0x09004000); wr2(o + 32, (u16)i); wr2(o + 34, (u16)i); wr2(o + 36, m[i].loads); wr2(o + 38, (u16)(strrchr(m[i].path, '\\') + 1 - m[i].path)); snprintf((char *)o + 40, 256, "%s", m[i].path);
        }
        return 0;
    }
    case 21: { u64 v[8] = { 0 }; *need = 64; if (cap < 64) return S_LEN; memcpy(out, v, 64); return 0; } // bộ đệm tệp của Windows: không có
    case 90: n = 32; wr4(b + 16, 2); break;               // SystemBootEnvironmentInformation: UEFI, như GetFirmwareType
    case 103: if (cap < 8 || rd4(out) != 8) { *need = 8; return S_LEN; } wr4((u8 *)out + 4, 0); *need = 8; return 0; // kiểm chữ ký của nhân: không có, nói đúng là không bật
    case 149: n = 3; break;                               // không có trình gỡ lỗi kernel
    default: return S_CLASS;
    }
    *need = n; if (cap < n || !out) return S_LEN; memcpy(out, b, n); return 0;
}

// ======== winusb.dll: không có thiết bị USB nào do WinUSB giữ, nên mọi lượt mở đều hỏng đúng cách ========
F(WinUsb_Initialize) { if (P(u64, 1)) *P(u64, 1) = 0; Obj *o = handle_get(arg(c, 0), OBJ_FILE); if (!o) return fail(c, 6); obj_put(o); return fail(c, 1); } // handle thật nhưng driver của nó không phải WinUSB
FAILS(winusb_no, 6)
F(WinUsb_ParseConfigurationDescriptor) { // thuần tính trên bộ nhớ: (cấu hình, từ đâu, giao diện, kiểu khác, lớp, lớp con, giao thức), -1 là gì cũng được
    const u8 *b = P(u8, 0), *p = P(u8, 1), *end; if (!b || !p) return 0; end = b + rd2(b + 2);
    for (; p + 2 <= end && p[0]; p += p[0]) { bool ok = p[1] == 4 && p + 9 <= end; const u8 at[5] = { 2, 3, 5, 6, 7 }; for (int i = 0; i < 5 && ok; i++) if (I32(2 + i) != -1 && p[at[i]] != (u8)I32(2 + i)) ok = false; if (ok) return (u64)p; }
    return 0;
}
F(WinUsb_ParseDescriptors) { const u8 *b = P(u8, 0), *p = P(u8, 2), *end = b + U32(1); if (!b || !p || p < b) return 0; for (; p + 2 <= end && p[0]; p += p[0]) if (p[1] == (u8)U32(3)) return (u64)p; return 0; }

// ======== WMI về thiết bị: nt_themshell.c gọi ========
bool nhan2_dev_text(int i, int what, char *t, size_t cap); // nt_them_nhan2_inf.c
enum { DC_DISPLAY, DC_DISK, DC_NET, DC_MEDIA, DC_MONITOR = 5, DC_KEYBOARD = 7, DC_MOUSE };
static const char *const wmi_cls[] = { "Win32_PnPEntity", "Win32_PnPSignedDriver", "Win32_SystemDriver", "Win32_DiskDrive", "Win32_LogicalDisk", "Win32_NetworkAdapter", "Win32_SoundDevice", "Win32_PhysicalMemory", "Win32_DesktopMonitor", "Win32_Keyboard", "Win32_PointingDevice" };
enum { W_ENTITY, W_SIGNED, W_DRIVER, W_DISK, W_LOGICAL, W_NET, W_SOUND, W_MEMORY, W_MONITOR, W_KEYBOARD, W_MOUSE, W_COUNT };
int nhan2_wmi_class(const char *q) { // tên lớp sau FROM, hay cả câu là tên lớp
    const char *p = strcasestr(q, "from "); p = p ? p + 5 : q; while (*p == ' ') p++; size_t n = strcspn(p, " \t\r\n");
    for (int i = 0; i < W_COUNT; i++) if (strlen(wmi_cls[i]) == n && !strncasecmp(p, wmi_cls[i], n)) return i;
    return -1;
}
static int wmi_device(int k, int row) { // dòng thứ row của lớp k là thiết bị số mấy, -1 là hết
    static const i8 only[W_COUNT] = { [W_ENTITY] = -1, [W_SIGNED] = -1, [W_DISK] = DC_DISK, [W_NET] = DC_NET, [W_SOUND] = DC_MEDIA, [W_MONITOR] = DC_MONITOR, [W_KEYBOARD] = DC_KEYBOARD, [W_MOUSE] = DC_MOUSE }; char t[16];
    for (int i = 0; nhan2_dev_text(i, -3, t, sizeof t); i++) if ((only[k] < 0 || atoi(t) == only[k]) && !row--) return i;
    return -1;
}
extern bool drv_service(int row, char *name, char *path, u32 *state, u32 *start, u32 *type) __attribute__((weak)); // nt_dichvu.c: driver đã đăng ký; mỗi chỗ 300 byte
bool nhan2_wmi_row(int k, int row) { char a[300], b[300]; u32 v[3]; return k == W_LOGICAL || k == W_MEMORY ? row == 0 : k == W_DRIVER ? drv_service && drv_service(row, a, b, v, v + 1, v + 2) : wmi_device(k, row) >= 0; }
// Trả kiểu CIM: 0 không có thuộc tính này, 8 chữ, 19 số 32 bit, 21 số 64 bit (đưa ra bằng chữ), 11 đúng sai
int nhan2_wmi_get(int k, int row, const char *n, char *t, size_t cap, u32 *num) {
#define IS(x) (!strcasecmp(n, x))
#define TEXT(...) return snprintf(t, cap, __VA_ARGS__), 8
#define NUM(v) return *num = (u32)(v), 19
#define BIG(v) return snprintf(t, cap, "%llu", (unsigned long long)(v)), 21
#define BOOL_(v) return *num = (v), 11
    *t = 0; *num = 0; if (IS("__CLASS") || IS("CreationClassName")) TEXT("%s", wmi_cls[k]);
    if (k == W_DRIVER) {
        char name[300], path[300]; u32 state, start, type; static const char *const st[] = { "Unknown", "Stopped", "Start Pending", "Stop Pending", "Running" }, *const mode[] = { "Boot", "System", "Auto", "Manual", "Disabled" }; if (!drv_service || !drv_service(row, name, path, &state, &start, &type)) return 0;
        if (IS("Name") || IS("Caption") || IS("DisplayName") || IS("Description")) TEXT("%s", name); if (IS("PathName")) TEXT("%s", path); if (IS("State")) TEXT("%s", st[state < 5 ? state : 0]); if (IS("Started")) BOOL_(state == 4); if (IS("Status")) TEXT("OK"); if (IS("StartMode")) TEXT("%s", mode[start < 5 ? start : 3]); if (IS("ServiceType")) TEXT("%s", type == 2 ? "File System Driver" : "Kernel Driver"); return 0;
    }
    if (IS("Status")) TEXT("OK"); if (IS("Availability")) NUM(3); if (IS("ConfigManagerErrorCode")) NUM(0);
    if (k == W_LOGICAL) {
        u64 v[3] = { 0 }; Cpu *c = &self->cpu; K32("GetDiskFreeSpaceExW", (u64)u"C:\\", (u64)v, (u64)(v + 1), (u64)(v + 2));
        if (IS("DeviceID") || IS("Name") || IS("Caption")) TEXT("C:"); if (IS("DriveType")) NUM(3); if (IS("MediaType")) NUM(12); if (IS("Description")) TEXT("Local Fixed Disk"); if (IS("FileSystem")) TEXT("NTFS"); if (IS("VolumeName")) TEXT("Vigil"); if (IS("Size")) BIG(v[1]); if (IS("FreeSpace")) BIG(v[0]); return 0;
    }
    if (k == W_MEMORY) { struct { u32 len, load; u64 v[7]; } m = { .len = 64 }; Cpu *c = &self->cpu; K32("GlobalMemoryStatusEx", (u64)&m); if (IS("Capacity")) BIG(m.v[0]); if (IS("Name") || IS("Caption") || IS("Description")) TEXT("Physical Memory"); if (IS("DeviceLocator")) TEXT("DIMM 0"); return 0; } // tốc độ và hãng: không biết, không bịa
    const int i = wmi_device(k, row); if (i < 0) return 0;
#define DEV(what) return nhan2_dev_text(i, what, t, cap), *t ? 8 : 0
    if (IS("PNPDeviceID") || (IS("DeviceID") && k != W_DISK && k != W_NET && k != W_MONITOR)) DEV(-1);
    if (k == W_SIGNED) { if (IS("DeviceName") || IS("FriendlyName") || IS("Description")) DEV(0); if (IS("DriverVersion")) DEV(-2); if (IS("DriverProviderName") || IS("Manufacturer")) DEV(11); if (IS("DeviceClass")) DEV(7); if (IS("HardWareID")) DEV(1); if (IS("ClassGuid")) DEV(8); if (IS("DriverDate")) { nhan2_dev_text(i, -2, t, cap); TEXT("%s", !strncmp(t, "10.", 3) ? "20060621000000.******+***" : "20240611000000.******+***"); } return 0; } // IsSigned: engine không kiểm chữ ký nên không trả lời
    if (IS("Name") || IS("Caption") || IS("Description") || IS("Model") || IS("ProductName")) DEV(0); if (IS("Manufacturer")) DEV(11); if (IS("Service") || IS("ServiceName")) DEV(4); if (IS("ClassGuid")) DEV(8); if (IS("PNPClass")) DEV(7); if (IS("Present")) BOOL_(1);
    if (k == W_DISK) { // cùng số với DeviceIoControl trên \\.\PhysicalDrive0
        Cpu *c = &self->cpu; if (IS("DeviceID")) TEXT("\\\\.\\PHYSICALDRIVE0"); if (IS("Index")) NUM(0); if (IS("InterfaceType")) TEXT("SCSI"); if (IS("MediaType")) TEXT("Fixed hard disk media"); if (IS("SerialNumber")) TEXT("VIGIL0001"); if (IS("FirmwareRevision")) TEXT("1.0"); if (IS("BytesPerSector")) NUM(512); if (IS("Partitions")) NUM(1);
        if (IS("Size")) { u64 h = K32("CreateFileW", (u64)u"\\\\.\\PhysicalDrive0", 0, 3, 0, 3, 0, 0), len = 0; u32 got; if (h != ~0ull) { K32("DeviceIoControl", h, 0x7405C, 0, 0, (u64)&len, 8, (u64)&got, 0); handle_close(h); } BIG(len); }
    }
    if (k == W_NET) { if (IS("DeviceID") || IS("Index") || IS("InterfaceIndex")) { if (IS("DeviceID")) TEXT("%d", row); NUM(row); } if (IS("AdapterType")) TEXT("Ethernet 802.3"); if (IS("NetEnabled") || IS("PhysicalAdapter")) BOOL_(1); }
    if (k == W_MONITOR && IS("DeviceID")) TEXT("DesktopMonitor%d", row + 1);
    if (k == W_MOUSE && IS("NumberOfButtons")) NUM(5); if (k == W_KEYBOARD && IS("NumberOfFunctionKeys")) NUM(12);
    return 0;
}

#define N(d, n) { d, #n, f_##n, NULL }
#define U(n) { "winusb", "WinUsb_" #n, f_winusb_no, NULL }
static const Api api_thietbi[] = {
    N("winusb", WinUsb_Initialize), N("winusb", WinUsb_ParseConfigurationDescriptor), N("winusb", WinUsb_ParseDescriptors), U(AbortPipe), U(ControlTransfer), U(FlushPipe), U(Free), U(GetAdjustedFrameNumber), U(GetAssociatedInterface), U(GetCurrentAlternateSetting), U(GetCurrentFrameNumber),
    U(GetDescriptor), U(GetOverlappedResult), U(GetPipePolicy), U(GetPowerPolicy), U(QueryDeviceInformation), U(QueryInterfaceSettings), U(QueryPipe), U(QueryPipeEx), U(ReadIsochPipe), U(ReadIsochPipeAsap), U(ReadPipe), U(RegisterIsochBuffer), U(ResetPipe), U(SetCurrentAlternateSetting),
    U(SetPipePolicy), U(SetPowerPolicy), U(UnregisterIsochBuffer), U(WriteIsochPipe), U(WriteIsochPipeAsap), U(WritePipe), { 0 } };
JOIN(api_thietbi)
