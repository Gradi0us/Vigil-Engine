// Tự kiểm nhập liệu: XInput, DirectInput 8, joystick của winmm, Raw Input, con trỏ. Chạy với VIGIL_INPUT=<tệp mà --kich-ban in ra>.
#define COBJMACROS
#define DIRECTINPUT_VERSION 0x0800
#include <windows.h>
#include <dinput.h>
#include <mmsystem.h>
#include <stdio.h>
#include <string.h>
#include <xinput.h>

static int bad, all;
#define T(x) do { all++; if (!(x)) bad++, printf("HỎNG dòng %d: %s\n", __LINE__, #x); } while (0)
static const char script[] =
    "1 pad 0 plug 1\n20 pad 0 a down\n20 pad 0 lx 32767\n20 pad 0 ly -32768\n20 pad 0 lt 255\n40 pad 0 a up\n40 pad 0 lx 0\n40 pad 0 ly 0\n40 pad 0 lt 0\n40 pad 0 up down\n"
    "20 key 0x41 down\n20 key 0x25 down\n20 rel 7 -3\n20 mouse 300 200 left down\n20 wheel 120\n40 key 0x41 up\n40 key 0x25 up\n40 mouse 310 205 left up\n1000 pad 0 up up\n2000 pad 0 plug 0\n";
static int devices[4], objects, raw_key, raw_move, raw_n; static GUID pad_guid; static DWORD ff;
static BOOL CALLBACK on_device(const DIDEVICEINSTANCEW *d, void *p) {
    const int k = GET_DIDEVICE_TYPE(d->dwDevType);
    (void)p;
    devices[k == DI8DEVTYPE_MOUSE ? 0 : k == DI8DEVTYPE_KEYBOARD ? 1 : k == DI8DEVTYPE_GAMEPAD ? 2 : 3]++;
    if (k == DI8DEVTYPE_GAMEPAD) pad_guid = d->guidInstance, wprintf(L"%ls\n", d->tszProductName);
    return DIENUM_CONTINUE;
}
static BOOL CALLBACK on_object(const DIDEVICEOBJECTINSTANCEW *o, void *p) { objects++; if (o->dwType & DIDFT_FFACTUATOR) ff++; (void)p; return DIENUM_CONTINUE; }
static LRESULT CALLBACK proc(HWND w, UINT m, WPARAM a, LPARAM b) {
    if (m == WM_INPUT) {
        BYTE buf[128]; UINT n = sizeof(buf);
        if (GetRawInputData((HRAWINPUT)b, RID_INPUT, buf, &n, sizeof(RAWINPUTHEADER)) + 1 > 1) {
            const RAWINPUT *r = (RAWINPUT *)buf;
            raw_n++;
            if (r->header.dwType == RIM_TYPEKEYBOARD && r->data.keyboard.VKey == 'A') raw_key++;
            if (r->header.dwType == RIM_TYPEMOUSE && r->data.mouse.lLastX == 7 && r->data.mouse.lLastY == -3) raw_move++;
        }
    }
    return DefWindowProcW(w, m, a, b);
}
static void pump(int ms) { for (const DWORD end = GetTickCount() + ms; (int)(end - GetTickCount()) > 0;) { MSG m; while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) TranslateMessage(&m), DispatchMessageW(&m); MsgWaitForMultipleObjects(0, NULL, FALSE, 4, QS_ALLINPUT); } }

int main(int argc, char **argv) {
    if (argc > 1 && !strcmp(argv[1], "--kich-ban")) { fputs(script, stdout); return 0; }
    WNDCLASSW wc = { .lpfnWndProc = proc, .lpszClassName = L"pad", .hInstance = GetModuleHandleW(NULL) };
    RegisterClassW(&wc);
    HWND w = CreateWindowExW(0, L"pad", L"pad", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 640, 480, NULL, NULL, wc.hInstance, NULL);
    RAWINPUTDEVICE rd[2] = { { 1, 2, 0, w }, { 1, 6, 0, w } }, back[4]; UINT rn = 4;
    T(RegisterRawInputDevices(rd, 2, sizeof(*rd))); T(GetRegisteredRawInputDevices(back, &rn, sizeof(*back)) == 2);
    RAWINPUTDEVICELIST list[8]; UINT ln = 8;
    T(GetRawInputDeviceList(list, &ln, sizeof(*list)) >= 2);
    XINPUT_STATE xs; XINPUT_KEYSTROKE ks; const DWORD end = GetTickCount() + 3000;
    while (XInputGetState(0, &xs) && (int)(end - GetTickCount()) > 0) pump(4);
    T(!XInputGetState(0, &xs)); T(XInputGetState(1, &xs) == ERROR_DEVICE_NOT_CONNECTED); T(XInputGetState(9, &xs) == ERROR_BAD_ARGUMENTS);
    HMODULE legacy = LoadLibraryA("xinput9_1_0.dll");
    DWORD (WINAPI *get9)(DWORD, XINPUT_STATE *) = (void *)GetProcAddress(legacy, "XInputGetState");
    DWORD (WINAPI *set9)(DWORD, XINPUT_VIBRATION *) = (void *)GetProcAddress(legacy, "XInputSetState");
    XINPUT_VIBRATION stop = { 0, 0 };
    T(get9 && !get9(0, &xs) && get9(1, &xs) == ERROR_DEVICE_NOT_CONNECTED);
    T(set9 && !set9(0, &stop) && set9(1, &stop) == ERROR_DEVICE_NOT_CONNECTED);
    if (legacy) FreeLibrary(legacy);
    XINPUT_CAPABILITIES cap; T(!XInputGetCapabilities(0, 0, &cap) && cap.Type == XINPUT_DEVTYPE_GAMEPAD);

    IDirectInput8W *di = NULL; IUnknown *u = NULL;
    T(!DirectInput8Create(wc.hInstance, 0x800, &IID_IDirectInput8W, (void **)&di, NULL));
    if (!di) return 1;
    T(!IDirectInput8_QueryInterface(di, &IID_IUnknown, (void **)&u)); if (u) IUnknown_Release(u);
    T(!IDirectInput8_EnumDevices(di, DI8DEVCLASS_ALL, on_device, NULL, DIEDFL_ATTACHEDONLY));
    T(devices[0] == 1 && devices[1] == 1 && devices[2] == 1 && !devices[3]);
    IDirectInputDevice8W *k = NULL, *m = NULL, *j = NULL;
    T(!IDirectInput8_CreateDevice(di, &GUID_SysKeyboard, &k, NULL)); T(!IDirectInput8_CreateDevice(di, &GUID_SysMouse, &m, NULL)); T(!IDirectInput8_CreateDevice(di, &pad_guid, &j, NULL));
    if (!k || !m || !j) return 1;
    T(!IDirectInputDevice8_SetDataFormat(k, &c_dfDIKeyboard)); T(!IDirectInputDevice8_SetDataFormat(m, &c_dfDIMouse2)); T(!IDirectInputDevice8_SetDataFormat(j, &c_dfDIJoystick2));
    T(!IDirectInputDevice8_SetCooperativeLevel(k, w, DISCL_FOREGROUND | DISCL_NONEXCLUSIVE)); T(!IDirectInputDevice8_SetCooperativeLevel(m, w, DISCL_FOREGROUND | DISCL_NONEXCLUSIVE)); T(IDirectInputDevice8_SetCooperativeLevel(j, w, 0) == DIERR_INVALIDPARAM);
    DIPROPDWORD dw = { { sizeof(dw), sizeof(dw.diph), 0, DIPH_DEVICE }, 64 };
    T(!IDirectInputDevice8_SetProperty(k, DIPROP_BUFFERSIZE, &dw.diph)); T(!IDirectInputDevice8_SetProperty(m, DIPROP_BUFFERSIZE, &dw.diph)); T(!IDirectInputDevice8_SetProperty(j, DIPROP_BUFFERSIZE, &dw.diph));
    DIPROPRANGE pr = { { sizeof(pr), sizeof(pr.diph), 0, DIPH_DEVICE }, -1000, 1000 };
    T(!IDirectInputDevice8_SetProperty(j, DIPROP_RANGE, &pr.diph));
    dw.dwData = 1000; dw.diph.dwObj = DIJOFS_X; dw.diph.dwHow = DIPH_BYOFFSET; T(!IDirectInputDevice8_SetProperty(j, DIPROP_DEADZONE, &dw.diph));
    dw.dwData = 0; T(!IDirectInputDevice8_GetProperty(j, DIPROP_DEADZONE, &dw.diph) && dw.dwData == 1000);
    dw.diph.dwObj = 0; dw.diph.dwHow = DIPH_DEVICE; T(!IDirectInputDevice8_GetProperty(j, DIPROP_VIDPID, &dw.diph) && dw.dwData == 0x028e045e);
    DIDEVCAPS dc = { .dwSize = sizeof(dc) }; T(!IDirectInputDevice8_GetCapabilities(j, &dc) && dc.dwAxes == 5 && dc.dwButtons == 10 && dc.dwPOVs == 1 && dc.dwFlags & DIDC_FORCEFEEDBACK);
    T(!IDirectInputDevice8_EnumObjects(j, on_object, NULL, DIDFT_ALL) && objects == 16 && ff == 2);
    DIDEVICEINSTANCEW inst = { .dwSize = sizeof(inst) }; T(!IDirectInputDevice8_GetDeviceInfo(j, &inst) && IsEqualGUID(&inst.guidInstance, &pad_guid));
    BYTE keys[256]; DIMOUSESTATE2 ms; DIJOYSTATE2 js; DIDEVICEOBJECTDATA od[64];
    T(IDirectInputDevice8_GetDeviceState(k, 256, keys) == DIERR_NOTACQUIRED);
    HANDLE ev = CreateEventW(NULL, FALSE, FALSE, NULL), jev = CreateEventW(NULL, FALSE, FALSE, NULL);
    T(!IDirectInputDevice8_SetEventNotification(k, ev)); T(!IDirectInputDevice8_SetEventNotification(j, jev));
    T(!IDirectInputDevice8_Acquire(k)); T(!IDirectInputDevice8_Acquire(m)); T(!IDirectInputDevice8_Acquire(j)); T(IDirectInputDevice8_Acquire(j) == S_FALSE);
    T(!IDirectInputDevice8_GetDeviceState(j, sizeof(js), &js) && js.rgdwPOV[0] == ~0u && js.rgdwPOV[1] == ~0u && js.lX == 0);

    BOOL a = FALSE, left = FALSE, stick = FALSE, wheel = FALSE, joy = FALSE, down = FALSE, repeat = FALSE, up = FALSE, hat = FALSE; int mx = 0, my = 0;
    for (const DWORD stop = GetTickCount() + 6000; (int)(stop - GetTickCount()) > 0;) {
        if (!IDirectInputDevice8_GetDeviceState(k, 256, keys)) a |= keys[DIK_A] >> 7, left |= keys[DIK_LEFT] >> 7;
        if (!IDirectInputDevice8_GetDeviceState(m, sizeof(ms), &ms)) mx += ms.lX, my += ms.lY, wheel |= ms.lZ == 120;
        if (!IDirectInputDevice8_Poll(j) && !IDirectInputDevice8_GetDeviceState(j, sizeof(js), &js)) stick |= js.lX == 1000 && js.lY == 1000 && js.lZ > 900 && js.rgbButtons[0] == 0x80, hat |= js.rgdwPOV[0] == 0;
        JOYINFOEX ji = { .dwSize = sizeof(ji), .dwFlags = JOY_RETURNALL }; if (!joyGetPosEx(0, &ji)) joy |= ji.dwXpos == 65535 && ji.dwYpos == 65535 && ji.dwButtons == 1;
        if (!XInputGetKeystroke(XUSER_INDEX_ANY, 0, &ks)) { if (ks.VirtualKey == VK_PAD_A) down |= ks.Flags == XINPUT_KEYSTROKE_KEYDOWN, up |= ks.Flags == XINPUT_KEYSTROKE_KEYUP; repeat |= !!(ks.Flags & XINPUT_KEYSTROKE_REPEAT); }
        if (up && hat && a) break;
        pump(2);
    }
    pump(120);
    printf("chuột cộng dồn %d %d\n", mx, my);
    T(a); T(left); T(stick); T(wheel); T(joy); T(down); T(up); T(hat); (void)repeat;
    T(WaitForSingleObject(ev, 0) == WAIT_OBJECT_0); T(WaitForSingleObject(jev, 100) == WAIT_OBJECT_0);
    DWORD n = 64; T(!IDirectInputDevice8_GetDeviceData(k, sizeof(*od), od, &n, DIGDD_PEEK) && n == 4 && od[0].dwOfs == DIK_A && od[0].dwData == 0x80 && od[1].dwOfs == DIK_LEFT && od[3].dwData == 0);
    n = INFINITE; T(!IDirectInputDevice8_GetDeviceData(k, sizeof(*od), NULL, &n, 0) && n == 4); n = 64; T(!IDirectInputDevice8_GetDeviceData(k, sizeof(*od), od, &n, 0) && n == 0);
    n = 64; T(!IDirectInputDevice8_GetDeviceData(m, sizeof(*od), od, &n, 0) && n >= 5); n = 64; T(!IDirectInputDevice8_GetDeviceData(j, sizeof(*od), od, &n, 0) && n >= 6);
    T(raw_key == 2); T(raw_move == 1); printf("WM_INPUT %d\n", raw_n);

    XINPUT_VIBRATION v = { 40000, 20000 }; T(!XInputSetState(0, &v)); v = (XINPUT_VIBRATION){ 0, 0 }; T(!XInputSetState(0, &v));
    DWORD axes[2] = { DIJOFS_X, DIJOFS_Y }; LONG dir[2] = { 0, 0 }; DICONSTANTFORCE cf = { 10000 }; IDirectInputEffect *fx = NULL; DWORD st = 0;
    DIEFFECT e = { sizeof(e), DIEFF_CARTESIAN | DIEFF_OBJECTOFFSETS, 60000, 0, DI_FFNOMINALMAX, DIEB_NOTRIGGER, 0, 2, axes, dir, NULL, sizeof(cf), &cf, 0 };
    T(!IDirectInputDevice8_CreateEffect(j, &GUID_ConstantForce, &e, &fx, NULL));
    if (fx) { T(!IDirectInputEffect_Start(fx, 1, 0)); T(!IDirectInputEffect_GetEffectStatus(fx, &st) && st == DIEGES_PLAYING); Sleep(100); T(!IDirectInputEffect_GetEffectStatus(fx, &st) && !st); IDirectInputEffect_Release(fx); }

    RECT cr = { 100, 100, 200, 200 }, got; POINT p;
    T(ClipCursor(&cr) && GetClipCursor(&got) && got.left == 100); SetCursorPos(500, 500); T(GetCursorPos(&p) && p.x == 199 && p.y == 199); ClipCursor(NULL); SetCursorPos(320, 240); T(GetCursorPos(&p) && p.x == 320 && p.y == 240);
    T(!SetCapture(w) && GetCapture() == w); ReleaseCapture(); T(!GetCapture()); T(ShowCursor(FALSE) == -1); T(ShowCursor(TRUE) == 0);

    T(!IDirectInputDevice8_Unacquire(j)); IDirectInputDevice8_Release(j); IDirectInputDevice8_Release(k); T(!IDirectInputDevice8_Release(m)); T(!IDirectInput8_Release(di));
    // tệp RIFF: viết một .wav nhỏ rồi đọc lại
    HMMIO h = mmioOpenW(L"C:\\pad.wav", NULL, MMIO_CREATE | MMIO_READWRITE); MMCKINFO riff = { .fccType = mmioFOURCC('W', 'A', 'V', 'E') }, ck = { .ckid = mmioFOURCC('f', 'm', 't', ' ') }; PCMWAVEFORMAT f = { { WAVE_FORMAT_PCM, 1, 8000, 16000, 2 }, 16 }, g; char d[4] = "";
    T(h && !mmioCreateChunk(h, &riff, MMIO_CREATERIFF) && !mmioCreateChunk(h, &ck, 0) && mmioWrite(h, (char *)&f, sizeof(f)) == sizeof(f) && !mmioAscend(h, &ck, 0));
    ck.ckid = mmioFOURCC('d', 'a', 't', 'a'); ck.cksize = 0; T(!mmioCreateChunk(h, &ck, 0) && mmioWrite(h, "abc", 3) == 3 && !mmioAscend(h, &ck, 0) && !mmioAscend(h, &riff, 0) && !mmioClose(h, 0));
    h = mmioOpenW(L"C:\\pad.wav", NULL, MMIO_READ); memset(&riff, 0, sizeof(riff)); riff.fccType = mmioFOURCC('W', 'A', 'V', 'E');
    T(h && !mmioDescend(h, &riff, NULL, MMIO_FINDRIFF)); ck.ckid = mmioFOURCC('f', 'm', 't', ' '); T(!mmioDescend(h, &ck, &riff, MMIO_FINDCHUNK) && ck.cksize == 16 && mmioRead(h, (char *)&g, 16) == 16 && !memcmp(&f, &g, 16) && !mmioAscend(h, &ck, 0));
    ck.ckid = mmioFOURCC('d', 'a', 't', 'a'); T(!mmioDescend(h, &ck, &riff, MMIO_FINDCHUNK) && ck.cksize == 3 && mmioRead(h, d, 3) == 3 && !strcmp(d, "abc")); ck.ckid = mmioFOURCC('z', 'z', 'z', 'z'); T(mmioDescend(h, &ck, &riff, MMIO_FINDCHUNK) == MMIOERR_CHUNKNOTFOUND); T(!mmioClose(h, 0)); DeleteFileW(L"C:\\pad.wav");
    printf("pad: %d/%d đạt\n", all - bad, all);
    return bad != 0;
}
