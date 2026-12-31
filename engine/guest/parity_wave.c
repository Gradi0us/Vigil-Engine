// Chạy cùng tệp PE trên Windows và Vigil. Không mở thiết bị, không phát tiếng.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>

static unsigned checks, errors;
static void write_text(const char *s) {
    DWORD len = 0, written;
    while (s[len]) ++len;
    WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), s, len, &written, NULL);
}
static void number(unsigned n) {
    char buf[11], *p = &buf[10];
    *p = 0;
    do { *--p = (char)('0' + n % 10); n /= 10; } while (n);
    write_text(p);
}
static void check(unsigned got, unsigned expected, unsigned line, unsigned id) {
    ++checks;
    if (got == expected) return;
    ++errors;
    write_text("ERR wave line="); number(line);
    write_text(" id="); number(id);
    write_text(" got="); number(got);
    write_text(" expected="); number(expected);
    write_text("\r\n");
}
#define EXPECT(got, want) check((got), (want), __LINE__, id)

static void query(void) {
    const UINT id = 0x123456;
    const WAVEFORMATEX pcm = { WAVE_FORMAT_PCM, 2, 44100, 176400, 4, 16, 0 };
    HWAVEOUT out = (HWAVEOUT)(UINT_PTR)0x11223344;
    EXPECT(waveOutOpen(&out, id, &pcm, 0, 0, WAVE_FORMAT_QUERY), MMSYSERR_BADDEVICEID);
    EXPECT(out == (HWAVEOUT)(UINT_PTR)0x11223344, 1);
    EXPECT(waveOutOpen(NULL, id, NULL, 0, 0, WAVE_FORMAT_QUERY), MMSYSERR_INVALPARAM);
    EXPECT(waveOutOpen(NULL, WAVE_MAPPER, NULL, 0, 0, WAVE_FORMAT_QUERY), MMSYSERR_INVALPARAM);
    EXPECT(waveOutOpen(NULL, 0, NULL, 0, 0, WAVE_FORMAT_QUERY), MMSYSERR_INVALPARAM);
}

static void invalid_handle(void) {
    const UINT id = 0x123456;
    const HWAVEOUT bad = (HWAVEOUT)(UINT_PTR)id;
    DWORD v = 0x76543210;
    UINT result = 0x456;
    EXPECT(waveOutGetPitch(bad, &v), MMSYSERR_INVALHANDLE);
    EXPECT(v, 0x76543210);
    EXPECT(waveOutGetPitch(bad, NULL), MMSYSERR_INVALPARAM);
    EXPECT(waveOutSetPitch(bad, 65536), MMSYSERR_INVALHANDLE);
    EXPECT(waveOutGetPlaybackRate(bad, &v), MMSYSERR_INVALHANDLE);
    EXPECT(v, 0x76543210);
    EXPECT(waveOutGetID(bad, &result), MMSYSERR_INVALHANDLE);
    EXPECT(result, 0x456);
    EXPECT(waveOutGetVolume(bad, &v), MMSYSERR_BADDEVICEID);
    EXPECT(v, 0x76543210);
    EXPECT(waveOutMessage(bad, 0, 0, 0), MMSYSERR_BADDEVICEID);
}

// Không phụ thuộc ngôn ngữ của thông báo. Đặt giá trị canh sau vùng cho phép.
static void error_text(UINT id, MMRESULT status) {
    char a[257];
    WCHAR w[257];
    volatile char *fill_a = a;
    volatile WCHAR *fill_w = w;
    unsigned k;
    a[0] = a[1] = a[5] = a[256] = '!';
    w[0] = w[1] = w[5] = w[256] = L'!';
    EXPECT(waveOutGetErrorTextA(id, NULL, 0), MMSYSERR_NOERROR);
    EXPECT(waveOutGetErrorTextW(id, NULL, 0), MMSYSERR_NOERROR);
    EXPECT(waveOutGetErrorTextA(id, NULL, 1), MMSYSERR_INVALPARAM);
    EXPECT(waveOutGetErrorTextW(id, NULL, 1), MMSYSERR_INVALPARAM);
    EXPECT(waveOutGetErrorTextA(id, a, 0), MMSYSERR_NOERROR);
    EXPECT(waveOutGetErrorTextW(id, w, 0), MMSYSERR_NOERROR);
    EXPECT(a[0], '!');
    EXPECT(w[0], L'!');
    // Mã 21 thuộc dải MMSYSERR nhưng Windows 11 không có chuỗi tương ứng.
    EXPECT(waveOutGetErrorTextA(id, a, 1), id == 21 ? MMSYSERR_NOERROR : status);
    EXPECT(waveOutGetErrorTextW(id, w, 1), id == 21 ? MMSYSERR_NOERROR : status);
    EXPECT(a[0], 0);
    EXPECT(w[0], 0);
    EXPECT(a[1], '!');
    EXPECT(w[1], L'!');
    for (k = 0; k < 5; ++k) { fill_a[k] = '!'; fill_w[k] = L'!'; }
    EXPECT(waveOutGetErrorTextA(id, a, 5), status);
    EXPECT(waveOutGetErrorTextW(id, w, 5), status);
    EXPECT(a[0] != 0, status == 0);
    EXPECT(w[0] != 0, status == 0);
    for (k = 0; k < 5 && a[k]; ++k) {}
    EXPECT(k < 5, 1);
    for (k = 0; k < 5 && w[k]; ++k) {}
    EXPECT(k < 5, 1);
    EXPECT(a[5], '!');
    EXPECT(w[5], L'!');
    for (k = 0; k < 256; ++k) { fill_a[k] = '!'; fill_w[k] = L'!'; }
    EXPECT(waveOutGetErrorTextA(id, a, 256), status);
    EXPECT(waveOutGetErrorTextW(id, w, 256), status);
    EXPECT(a[0] != 0, status == 0);
    EXPECT(w[0] != 0, status == 0);
    for (k = 0; k < 256 && a[k]; ++k) {}
    EXPECT(k < 256, 1);
    for (k = 0; k < 256 && w[k]; ++k) {}
    EXPECT(k < 256, 1);
    EXPECT(a[256], '!');
    EXPECT(w[256], L'!');
}

void __cdecl start(void) {
    unsigned i;
    query();
    invalid_handle();
    for (i = 0; i <= 36; ++i)
        error_text(i, (i <= 20 || (i >= 32 && i <= 35)) ? MMSYSERR_NOERROR : MMSYSERR_BADERRNUM);
    error_text(64, MMSYSERR_BADERRNUM);
    error_text(0x10001, MMSYSERR_BADERRNUM);
    error_text(~0u, MMSYSERR_BADERRNUM);
    write_text("QA WAVE checks="); number(checks);
    write_text(" errors="); number(errors);
    write_text("\r\n");
    ExitProcess(errors != 0);
}

