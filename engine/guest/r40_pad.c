// DirectInput 8 discovery only. No acquisition or input reads.
// cl /W4 /WX /O1 /GS- /Zl r40_pad.c /link /nodefaultlib /entry:mainCRTStartup /subsystem:console kernel32.lib dinput8.lib dxguid.lib
#define COBJMACROS
#define DIRECTINPUT_VERSION 0x0800
#include <windows.h>
#include <dinput.h>

static unsigned failures;

static void print(const char *s) {
    DWORD n = 0, written;
    while (s[n]) ++n;
    if (!WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), s, n, &written, NULL) || written != n)
        ExitProcess(2);
}

static BOOL CALLBACK count(const DIDEVICEOBJECTINSTANCEW *obj, void *ctx) {
    if (obj->dwSize != sizeof(*obj)) {
        print("FAIL object size\n");
        ++failures;
    }
    ++*(DWORD *)ctx;
    return DIENUM_CONTINUE;
}

static DWORD objects(IDirectInputDevice8W *device, DWORD flags, HRESULT expected, DWORD total,
                     const char *test) {
    DWORD calls = 0;
    HRESULT hr = IDirectInputDevice8_EnumObjects(device, count, &calls, flags);
    if (hr != expected || (total == MAXDWORD ? !calls : calls != total)) {
        print("FAIL "); print(test); print("\n");
        ++failures;
    }
    return calls;
}

static void probe(IDirectInput8W *di, const GUID *guid, DWORD type) {
    IDirectInputDevice8W *device = NULL;
    if (IDirectInput8_CreateDevice(di, guid, &device, NULL) != DI_OK || !device) {
        print("FAIL CreateDevice\n");
        ++failures;
        return;
    }
    // Use device-specific counts, since Windows machines have different numbers of keys.
    DWORD n = objects(device, type, DI_OK, MAXDWORD, "base type");
    objects(device, type | DIDFT_VENDORDEFINED | DIDFT_ALIAS, DI_OK, n, "alias and vendor");
    objects(device, type | DIDFT_NOCOLLECTION, DI_OK, n, "uncollected type");
    objects(device, DIDFT_NOCOLLECTION, DI_OK, 0, "uncollected alone");
    objects(device, type | DIDFT_ENUMCOLLECTION(1), DI_OK, 0, "collection 1");
    objects(device, DIDFT_FFACTUATOR, DI_OK, 0, "actuator");
    objects(device, DIDFT_FFEFFECTTRIGGER, DI_OK, 0, "trigger");
    objects(device, type | DIDFT_FFEFFECTTRIGGER, DI_OK, 0, "typed trigger");
    objects(device, DIDFT_OUTPUT, DI_OK, 0, "output");
    objects(device, type | DIDFT_OUTPUT, DI_OK, 0, "typed output");
    objects(device, 0x20 | type, DIERR_INVALIDPARAM, 0, "bit 5");
    objects(device, 0x20000000, DIERR_INVALIDPARAM, 0, "bit 29");
    objects(device, 0x40000000, DIERR_INVALIDPARAM, 0, "bit 30");
    objects(device, 0x80000000, DIERR_INVALIDPARAM, 0, "bit 31");
    objects(device, MAXDWORD, DIERR_INVALIDPARAM, 0, "all bits");
    IDirectInputDevice8_Release(device);
}

void mainCRTStartup(void) {
    IDirectInput8W *di = NULL;
    if (DirectInput8Create(GetModuleHandleW(NULL), DIRECTINPUT_VERSION, &IID_IDirectInput8W,
                           (void **)&di, NULL) != DI_OK || !di) {
        print("FAIL DirectInput8Create\n");
        ExitProcess(1);
    }
    print("r40_pad mouse\n");
    probe(di, &GUID_SysMouse, DIDFT_AXIS);
    print("r40_pad keyboard\n");
    probe(di, &GUID_SysKeyboard, DIDFT_BUTTON);
    IDirectInput8_Release(di);
    if (!failures) print("PASS r40_pad\n");
    ExitProcess(failures != 0);
}
