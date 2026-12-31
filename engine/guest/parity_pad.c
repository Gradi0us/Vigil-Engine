// DirectInput 8 discovery only. No Acquire, input reads, window, or device changes.
#define COBJMACROS
#define DIRECTINPUT_VERSION 0x0800
#include <windows.h>
#include <dinput.h>

static unsigned checks, failures;
static const GUID unknown = { 0x71721561, 0xe68c, 0x4ea4, { 0x8d, 0x5d, 0x27, 0xc3, 0xb4, 0xc5, 0xa6, 0x1b } };

static void print(const char *s) {
    DWORD len = 0, written;
    while (s[len]) ++len;
    if (!WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), s, len, &written, NULL) || written != len)
        ExitProcess(2);
}

static void number(DWORD n, DWORD base) {
    char buf[12];
    int i = sizeof(buf) - 1;
    buf[i] = 0;
    do { buf[--i] = "0123456789abcdef"[n % base]; n /= base; } while (n);
    print(buf + i);
}

static void check(const char *name, DWORD value, DWORD expected) {
    ++checks;
    if (value == expected) return;
    ++failures;
    print("FAIL "); print(name); print(" got=0x"); number(value, 16);
    print(" expected=0x"); number(expected, 16); print("\n");
}

typedef struct { DWORD calls, type, size; } Seen;

static BOOL CALLBACK first(const DIDEVICEINSTANCEW *device, void *context) {
    Seen *seen = (Seen *)context;
    ++seen->calls;
    seen->type = GET_DIDEVICE_TYPE(device->dwDevType);
    seen->size = device->dwSize;
    return DIENUM_STOP;
}

static void enumerate(IDirectInput8W *di, DWORD cls, DWORD flags, HRESULT expected, DWORD type) {
    Seen seen = {0, 0, 0};
    unsigned before = failures;
    HRESULT hr = IDirectInput8_EnumDevices(di, cls, first, &seen, flags);
    check("EnumDevices", hr, expected);
    // A controller or supplemental device might be present. Never assume its count.
    if (type == MAXDWORD) {
        check("DIENUM_STOP", seen.calls <= 1, TRUE);
    } else {
        check("callbacks", seen.calls, type != 0);
        if (type) check("device type", seen.type, type);
    }
    check("dwSize", !seen.calls || seen.size == sizeof(DIDEVICEINSTANCEW), TRUE);
    if (before != failures) {
        print("class=0x"); number(cls, 16); print(" flags=0x"); number(flags, 16); print("\n");
    }
}

void mainCRTStartup(void) {
    IDirectInput8W *di = NULL;
    IDirectInputDevice8W *dev = (IDirectInputDevice8W *)(UINT_PTR)1;
    const DWORD allowed = DIEDFL_ATTACHEDONLY | DIEDFL_FORCEFEEDBACK | DIEDFL_INCLUDEALIASES |
                          DIEDFL_INCLUDEPHANTOMS | DIEDFL_INCLUDEHIDDEN;
    DWORD bit, cls;
    HRESULT hr = DirectInput8Create(GetModuleHandleW(NULL), DIRECTINPUT_VERSION,
                                    &IID_IDirectInput8W, (void **)&di, NULL);
    check("DirectInput8Create", hr, DI_OK);
    check("IDirectInput8W", di != NULL, TRUE);
    if (FAILED(hr) || !di) ExitProcess(1);

    enumerate(di, DI8DEVCLASS_POINTER, DIEDFL_ATTACHEDONLY, DI_OK, DI8DEVTYPE_MOUSE);
    enumerate(di, DI8DEVTYPE_KEYBOARD, DIEDFL_ALLDEVICES, DI_OK, DI8DEVTYPE_KEYBOARD);
    enumerate(di, DI8DEVCLASS_GAMECTRL, DIEDFL_ATTACHEDONLY, DI_OK, MAXDWORD);
    enumerate(di, DI8DEVTYPE_GAMEPAD, DIEDFL_ATTACHEDONLY, DI_OK, MAXDWORD);
    enumerate(di, DI8DEVTYPE_SUPPLEMENTAL, DIEDFL_ATTACHEDONLY, DI_OK, MAXDWORD);
    for (cls = 5; cls < DI8DEVTYPE_DEVICE; ++cls)
        enumerate(di, cls, DIEDFL_ATTACHEDONLY, DIERR_INVALIDPARAM, 0);
    enumerate(di, DI8DEVTYPE_SUPPLEMENTAL + 1, 0, DIERR_INVALIDPARAM, 0);
    enumerate(di, 0x412, 0, DIERR_INVALIDPARAM, 0);
    enumerate(di, MAXDWORD, 0, DIERR_INVALIDPARAM, 0);
    for (bit = 1; bit; bit <<= 1) {
        if (bit & allowed)
            enumerate(di, DI8DEVCLASS_KEYBOARD, bit, DI_OK, bit == DIEDFL_FORCEFEEDBACK ? 0 : DI8DEVTYPE_KEYBOARD);
        else
            enumerate(di, DI8DEVCLASS_KEYBOARD, bit, DIERR_INVALIDPARAM, 0);
    }
    enumerate(di, DI8DEVCLASS_KEYBOARD, allowed, DI_OK, 0);
    enumerate(di, DI8DEVCLASS_KEYBOARD, allowed & ~DIEDFL_FORCEFEEDBACK, DI_OK, DI8DEVTYPE_KEYBOARD);
    enumerate(di, DI8DEVCLASS_KEYBOARD, 3, DIERR_INVALIDPARAM, 0);
    check("null callback", IDirectInput8_EnumDevices(di, DI8DEVCLASS_GAMECTRL, NULL, NULL, 0), (DWORD)DIERR_INVALIDPARAM);
    check("mouse", IDirectInput8_GetDeviceStatus(di, &GUID_SysMouse), DI_OK);
    check("keyboard", IDirectInput8_GetDeviceStatus(di, &GUID_SysKeyboard), DI_OK);
    check("mouse em", IDirectInput8_GetDeviceStatus(di, &GUID_SysMouseEm), DI_NOTATTACHED);
    check("mouse em2", IDirectInput8_GetDeviceStatus(di, &GUID_SysMouseEm2), DI_NOTATTACHED);
    check("keyboard em", IDirectInput8_GetDeviceStatus(di, &GUID_SysKeyboardEm), DI_NOTATTACHED);
    check("keyboard em2", IDirectInput8_GetDeviceStatus(di, &GUID_SysKeyboardEm2), DI_NOTATTACHED);
    check("unknown status", IDirectInput8_GetDeviceStatus(di, &unknown), (DWORD)DIERR_DEVICENOTREG);
    hr = IDirectInput8_CreateDevice(di, &unknown, &dev, NULL);
    check("unknown create", hr, (DWORD)DIERR_DEVICENOTREG);
    check("unknown output cleared", dev == NULL, TRUE);
    if (SUCCEEDED(hr) && dev && (UINT_PTR)dev != 1) IDirectInputDevice8_Release(dev);
    IDirectInput8_Release(di);
    print("parity_pad checks="); number(checks, 10); print(" failures="); number(failures, 10); print("\n");
    ExitProcess(failures != 0);
}
