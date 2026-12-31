// Compare Windows and Vigil on the same x86/x64 executable. No recording or playback.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>
#include <mmddk.h>

static unsigned checks, errors;
static void text(const char *s) {
    DWORD n = 0, written;
    while (((const volatile char *)s)[n]) ++n;
    WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), s, n, &written, NULL);
}
static void number(unsigned n) {
    char buf[11], *p = &buf[10];
    *p = 0;
    do { *--p = (char)('0' + n % 10); n /= 10; } while (n);
    text(p);
}
static void check(unsigned actual, unsigned expected, unsigned line, unsigned id) {
    ++checks;
    if (actual == expected) return;
    ++errors;
    text("ERR media line="); number(line);
    text(" id="); number(id);
    text(" got="); number(actual);
    text(" expected="); number(expected);
    text("\r\n");
}
#define EXPECT(a,b) check((a), (b), __LINE__, id)

// Compare capture and playback diagnostics, including truncated output and guards.
static void error_text(UINT id, BOOL midi) {
    static const UINT sizes[] = {0, 1, 2, 7, 256};
    char a[257], b[257];
    WCHAR w[257], v[257];
    unsigned i, j;
    MMRESULT (WINAPI *in_a)(UINT, LPSTR, UINT) = midi ? midiInGetErrorTextA : waveInGetErrorTextA;
    MMRESULT (WINAPI *in_w)(UINT, LPWSTR, UINT) = midi ? midiInGetErrorTextW : waveInGetErrorTextW;
    MMRESULT (WINAPI *out_a)(UINT, LPSTR, UINT) = midi ? midiOutGetErrorTextA : waveOutGetErrorTextA;
    MMRESULT (WINAPI *out_w)(UINT, LPWSTR, UINT) = midi ? midiOutGetErrorTextW : waveOutGetErrorTextW;
    EXPECT(in_a(id, NULL, 0), MMSYSERR_NOERROR);
    EXPECT(in_w(id, NULL, 0), MMSYSERR_NOERROR);
    EXPECT(in_a(id, NULL, 1), MMSYSERR_INVALPARAM);
    EXPECT(in_w(id, NULL, 1), MMSYSERR_INVALPARAM);
    for (i = 0; i < sizeof sizes / sizeof *sizes; ++i) {
        UINT n = sizes[i];
        BOOL device_error = midi ? (id >= 64 && id <= 71) : (id >= 32 && id <= 35);
        MMRESULT status = id <= 20 || device_error || !n || (id == 21 && n == 1)
            ? MMSYSERR_NOERROR : MMSYSERR_BADERRNUM;
        for (j = 0; j <= n; ++j) {
            ((volatile char *)a)[j] = ((volatile char *)b)[j] = '!';
            ((volatile WCHAR *)w)[j] = ((volatile WCHAR *)v)[j] = L'!';
        }
        EXPECT(in_a(id, a, n), status);
        EXPECT(in_w(id, w, n), status);
        EXPECT(out_a(id, b, n), status);
        EXPECT(out_w(id, v, n), status);
        for (j = 0; j < n && a[j] == b[j] && w[j] == v[j]; ++j) {}
        EXPECT(j, n);
        EXPECT(a[n], '!');
        EXPECT(w[n], L'!');
        EXPECT(b[n], '!');
        EXPECT(v[n], L'!');
        if (n) {
            for (j = 0; j < n && a[j]; ++j) {}
            EXPECT(j < n, 1);
            for (j = 0; j < n && w[j]; ++j) {}
            EXPECT(j < n, 1);
            EXPECT(a[0] != 0, n > 1 && status == 0);
            EXPECT(w[0] != 0, n > 1 && status == 0);
        }
    }
}

static volatile unsigned calls;
static volatile DWORD_PTR seen[5];
static void CALLBACK capture(HDRVR device, UINT msg, DWORD_PTR instance, DWORD_PTR p1, DWORD_PTR p2) {
    ++calls;
    seen[0] = (DWORD_PTR)device;
    seen[1] = msg;
    seen[2] = instance;
    seen[3] = p1;
    seen[4] = p2;
}
#ifdef _WIN64
#define HIGH_BITS ((DWORD_PTR)0x1234567800000000ULL)
#else
#define HIGH_BITS 0
#endif
static void callbacks(void) {
    const UINT id = WM_APP + 31;
    const DWORD_PTR dev = HIGH_BITS | 0x1234, inst = HIGH_BITS | 0x55aa, p1 = HIGH_BITS | 0x3344, p2 = HIGH_BITS | 0x7777;
    HANDLE ev = CreateEventW(NULL, FALSE, FALSE, NULL);
    MSG msg;
#define SEND(cb,flags) DriverCallback((DWORD_PTR)(cb), (flags), (HDRVR)dev, id, inst, p1, p2)
    EXPECT(SEND(capture, DCB_FUNCTION), TRUE);
    EXPECT(calls, 1);
    EXPECT(seen[0] == dev, 1);
    EXPECT(seen[1] == id, 1);
    EXPECT(seen[2] == inst, 1);
    EXPECT(seen[3] == p1, 1);
    EXPECT(seen[4] == p2, 1);
    EXPECT(SEND(capture, DCB_FUNCTION | DCB_NOSWITCH), TRUE);
    EXPECT(calls, 2);
    EXPECT(SEND(0, 0), FALSE);
    EXPECT(SEND(capture, DCB_NULL), FALSE);
    EXPECT(SEND(0, DCB_EVENT), FALSE);
    EXPECT(SEND(0x7fffffff, DCB_TASK), FALSE);
    EXPECT(SEND(capture, 4), FALSE);
    EXPECT(SEND(capture, 7), FALSE);
    EXPECT(calls, 2);
    EXPECT(ev != NULL, 1);
    if (ev) {
        EXPECT(WaitForSingleObject(ev, 0), WAIT_TIMEOUT);
        EXPECT(SEND(ev, DCB_EVENT), TRUE);
        EXPECT(WaitForSingleObject(ev, 0), WAIT_OBJECT_0);
        EXPECT(WaitForSingleObject(ev, 0), WAIT_TIMEOUT);
        EXPECT(CloseHandle(ev), TRUE);
    }
    EXPECT(PeekMessageW(&msg, NULL, id, id, PM_REMOVE), FALSE);
    EXPECT(SEND(GetCurrentThreadId(), DCB_TASK), TRUE);
    BOOL got = PeekMessageW(&msg, NULL, id, id, PM_REMOVE);
    EXPECT(got, TRUE);
    if (got) {
        EXPECT(msg.hwnd == NULL, 1);
        EXPECT(msg.message, id);
        EXPECT(msg.wParam == dev, 1);
        EXPECT((DWORD_PTR)msg.lParam == p1, 1);
    }
    HWND win = CreateWindowExW(0, L"STATIC", L"s17_media", WS_POPUP, 0, 0, 1, 1, NULL, NULL, NULL, NULL);
    EXPECT(win != NULL, 1);
    if (win) {
        EXPECT(SEND(win, DCB_WINDOW), TRUE);
        got = PeekMessageW(&msg, win, id, id, PM_REMOVE);
        EXPECT(got, TRUE);
        if (got) {
            EXPECT(msg.hwnd == win, 1);
            EXPECT(msg.message, id);
            EXPECT(msg.wParam == dev, 1);
            EXPECT((DWORD_PTR)msg.lParam == p1, 1);
        }
        EXPECT(DestroyWindow(win), TRUE);
    }
#undef SEND
}

void __cdecl start(void) {
    unsigned i;
    for (i = 0; i <= 36; ++i) {
        error_text(i, FALSE);
        error_text(i, TRUE);
    }
    for (i = 63; i <= 72; ++i) error_text(i, TRUE);
    error_text(64, FALSE);
    error_text(0x10001, FALSE);
    error_text(~0u, FALSE);
    error_text(~0u, TRUE);
    callbacks();
    text("QA MEDIA checks="); number(checks);
    text(" errors="); number(errors);
    text("\r\n");
    ExitProcess(errors != 0);
}
