/* Link with dinput8 and dxguid. No input acquisition or change to device settings. */
#define COBJMACROS
#define DIRECTINPUT_VERSION 0x0800
#include <windows.h>
#include <dinput.h>
#include <stdio.h>

static int failures;
#define CHECK(x) do { if (!(x)) { ++failures; printf("FAIL %d %s\n", __LINE__, #x); } } while (0)

static BOOL CALLBACK first(const DIDEVICEINSTANCEW *instance, void *context) {
    *(GUID *)context = instance->guidInstance;
    return DIENUM_STOP;
}

static void check_device(IDirectInput8W *di, const GUID *guid, BOOL pad) {
    IDirectInputDevice8W *dev = NULL;
    DIDEVICEOBJECTINSTANCEW obj = { .dwSize = sizeof(obj) };
    const DWORD x = DIMAKEUSAGEDWORD(1, 0x30);
    HRESULT hr = IDirectInput8_CreateDevice(di, guid, &dev, NULL);
    CHECK(hr == DI_OK && dev);
    if (!dev) return;
    /* Leave other axes unmapped and put X at a custom offset. */
    DIOBJECTDATAFORMAT axis = { &GUID_XAxis, 4, DIDFT_AXIS | DIDFT_ANYINSTANCE, 0 };
    DIDATAFORMAT format = { sizeof(format), sizeof(axis), pad ? DIDF_ABSAXIS : DIDF_RELAXIS, 8, 1, &axis };
    hr = IDirectInputDevice8_SetDataFormat(dev, &format);
    CHECK(hr == DI_OK);
    hr = IDirectInputDevice8_GetObjectInfo(dev, &obj, 4, DIPH_BYOFFSET);
    CHECK(hr == DI_OK && IsEqualGUID(&obj.guidType, &GUID_XAxis));
    /* Windows system mice may have no HID usage information. */
    DWORD type = obj.dwType;
    hr = IDirectInputDevice8_GetObjectInfo(dev, &obj, x, DIPH_BYUSAGE);
    CHECK(hr == DI_OK || (!pad && hr == DIERR_UNSUPPORTED));
    if (pad || SUCCEEDED(hr)) {
        CHECK(hr == DI_OK && obj.dwType == type && IsEqualGUID(&obj.guidType, &GUID_XAxis));
        CHECK(obj.wUsagePage == 1 && obj.wUsage == 0x30);

        CHECK(FAILED(IDirectInputDevice8_GetObjectInfo(dev, &obj, DIMAKEUSAGEDWORD(0x30, 1), DIPH_BYUSAGE)));
    }
    hr = IDirectInputDevice8_GetObjectInfo(dev, &obj, type, DIPH_BYID);
    CHECK(hr == DI_OK && obj.dwType == type && IsEqualGUID(&obj.guidType, &GUID_XAxis));
    CHECK(FAILED(IDirectInputDevice8_GetObjectInfo(dev, &obj, MAXDWORD, DIPH_BYOFFSET)));
    IDirectInputDevice8_Release(dev);
}

int main(void) {
    IDirectInput8W *di = NULL;
    GUID pad = {0};
    HRESULT hr = DirectInput8Create(GetModuleHandleW(NULL), DIRECTINPUT_VERSION,
                                    &IID_IDirectInput8W, (void **)&di, NULL);
    CHECK(hr == DI_OK && di);
    if (!di) return 1;
    check_device(di, &GUID_SysMouse, FALSE);
    CHECK(IDirectInput8_EnumDevices(di, DI8DEVTYPE_GAMEPAD, first, &pad, DIEDFL_ATTACHEDONLY) == DI_OK);
    const GUID none = {0};
    if (!IsEqualGUID(&pad, &none)) check_device(di, &pad, TRUE);
    else puts("SKIP no gamepad attached");
    IDirectInput8_Release(di);
    if (!failures) puts("PASS r32_pad");
    return failures != 0;
}
