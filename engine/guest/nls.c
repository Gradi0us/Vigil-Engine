// Đối chiếu từng chiều với mẫu cố định.
#define __USE_MINGW_ANSI_STDIO 0
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

static int failed;
static unsigned sample;
#define CHECK(x) do { if (!(x)) { ++failed; printf("SAI dòng %d, mẫu %u: %s\n", __LINE__, sample, #x); } } while (0)
#define ERROR_CHECK(call, err) do { SetLastError(0); CHECK((call) == 0 && GetLastError() == (err)); } while (0)

static void locale_test(const wchar_t *name, LCID id) {
    wchar_t out[LOCALE_NAME_MAX_LENGTH] = {0};
    sample = (unsigned)id;
    CHECK(LocaleNameToLCID(name, 0) == id);
    CHECK(LCIDToLocaleName(id, out, LOCALE_NAME_MAX_LENGTH, 0) == 6 && !wmemcmp(out, name, 6));
    ERROR_CHECK(LCIDToLocaleName(id, out, 5, 0), ERROR_INSUFFICIENT_BUFFER);
}

static void page_test(UINT cp, const char *bytes, const wchar_t *wide) {
    char mb[3] = {0};
    wchar_t wc[2] = {0};
    int n = (int)strlen(bytes) + 1;
    sample = cp;
    CHECK(MultiByteToWideChar(cp, 0, bytes, -1, NULL, 0) == 2);
    CHECK(MultiByteToWideChar(cp, 0, bytes, -1, wc, 2) == 2 && !wmemcmp(wc, wide, 2));
    CHECK(WideCharToMultiByte(cp, 0, wide, -1, NULL, 0, NULL, NULL) == n);
    CHECK(WideCharToMultiByte(cp, 0, wide, -1, mb, n, NULL, NULL) == n && !memcmp(mb, bytes, (size_t)n));
    ERROR_CHECK(MultiByteToWideChar(cp, 0, bytes, -1, wc, 1), ERROR_INSUFFICIENT_BUFFER);
    ERROR_CHECK(WideCharToMultiByte(cp, 0, wide, -1, mb, n - 1, NULL, NULL), ERROR_INSUFFICIENT_BUFFER);
    CHECK(!IsDBCSLeadByteEx(cp, 'A'));
    CHECK(!!IsDBCSLeadByteEx(cp, (BYTE)bytes[0]) == (n == 3));
    if (n == 3) {
        ERROR_CHECK(MultiByteToWideChar(cp, MB_ERR_INVALID_CHARS, bytes, 1, wc, 2), ERROR_NO_UNICODE_TRANSLATION);
        // Windows dùng dấu chấm giữa trên trang 932.
        wchar_t replacement = cp == 932 ? 0x30fb : L'?';
        CHECK(MultiByteToWideChar(cp, 0, bytes, 1, wc, 2) == 1 && wc[0] == replacement);
    }
}

int main(void) {
    wchar_t decimal[2] = {0};
    locale_test(L"ja-JP", 0x0411);
    locale_test(L"vi-VN", 0x042a);
    locale_test(L"zh-CN", 0x0804);
    locale_test(L"de-DE", 0x0407);
    CHECK(GetLocaleInfoEx(L"de-DE", LOCALE_SDECIMAL | LOCALE_NOUSEROVERRIDE, decimal, 2) == 2
          && decimal[0] == L',' && !decimal[1]);
    page_test(932, "\x82\xa0", L"\u3042");
    page_test(936, "\xd6\xd0", L"\u4e2d");
    page_test(949, "\xb0\xa1", L"\uac00");
    page_test(950, "\xa4\xa4", L"\u4e2d");
    page_test(1252, "\x80", L"\u20ac");
    printf("%s NLS (%d lỗi)\n", failed ? "SAI" : "ĐẠT", failed);
    return failed ? 1 : 0;
}
