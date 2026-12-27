// Cùng một EXE cho cả hai chế độ, mỗi lần chạy dùng ổ C thử riêng.
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL %d %s (%lu)\n", __LINE__, #x, GetLastError()); ExitProcess(1); } } while (0)
enum { N = 16, ROUNDS = 3000 };
static HANDLE events[N], start, changed;
static volatile LONG word;
static HKEY key, reader;
static LARGE_INTEGER freq;
static const char path[] = "Software\\VigilCoreBench";
static const char name[] = "target";

static void put_value(DWORD x) {
    CHECK(RegSetValueExA(key, name, 0, REG_DWORD, (const BYTE *)&x, sizeof x) == 0);
}
static DWORD get_value(void) {
    DWORD x = 0, type = 0, len = sizeof x;
    CHECK(RegQueryValueExA(reader, name, NULL, &type, (BYTE *)&x, &len) == 0);
    CHECK(type == REG_DWORD && len == sizeof x);
    return x;
}
static DWORD WINAPI writer(void *arg) {
    (void)arg;
    CHECK(WaitForSingleObject(start, 2000) == WAIT_OBJECT_0);
    InterlockedExchange(&word, 7);
    WakeByAddressAll((void *)&word);
    CHECK(RegDeleteValueA(key, name) == 0);
    put_value(42);
    for (int i = N - 1; i >= 0; i--) CHECK(SetEvent(events[i]));
    return 0;
}
static void correctness(void) {
    LONG zero = 0;
    for (SIZE_T n = 1; n <= 8; n *= 2) {
        ULONGLONG a = 1ULL << (8 * n - 1), b = 0;
        CHECK(WaitOnAddress(&a, &b, n, 0));
        CHECK(!WaitOnAddress(&a, &a, n, 0) && GetLastError() == ERROR_TIMEOUT);
    }
    CHECK(!WaitOnAddress(&word, &zero, 3, 0) && GetLastError() == ERROR_INVALID_PARAMETER);
    CHECK(WaitForMultipleObjects(N, events, FALSE, 0) == WAIT_TIMEOUT);
    HANDLE bad[] = { events[0], NULL, events[1] };
    CHECK(WaitForMultipleObjects(3, bad, FALSE, 0) == WAIT_FAILED && GetLastError() == ERROR_INVALID_HANDLE);
    HANDLE denied = NULL;
    CHECK(DuplicateHandle(GetCurrentProcess(), events[0], GetCurrentProcess(), &denied, EVENT_MODIFY_STATE, FALSE, 0));
    bad[1] = denied;
    CHECK(WaitForMultipleObjects(3, bad, FALSE, 0) == WAIT_FAILED && GetLastError() == ERROR_ACCESS_DENIED);
    CHECK(CloseHandle(denied));
    // Mỗi lần mở giới hạn quyền tạo một KeyAccess với cache riêng.
    for (int i = 0; i < 32; i++) {
        CHECK(RegOpenKeyExA(HKEY_CURRENT_USER, path, 0, KEY_QUERY_VALUE, &reader) == 0);
        CHECK(get_value() == 41 && get_value() == 41);
        CHECK(RegDeleteValueA(reader, name) == ERROR_ACCESS_DENIED);
        CHECK(RegCloseKey(reader) == 0);
    }
    CHECK(RegOpenKeyExA(HKEY_CURRENT_USER, path, 0, KEY_READ, &reader) == 0);
    CHECK(get_value() == 41 && get_value() == 41);
    CHECK(RegNotifyChangeKeyValue(key, FALSE, REG_NOTIFY_CHANGE_LAST_SET, changed, TRUE) == 0);
    HANDLE thread = CreateThread(NULL, 0, writer, NULL, 0, NULL);
    CHECK(thread && SetEvent(start));
    CHECK(WaitOnAddress(&word, &zero, sizeof zero, 2000));
    CHECK(InterlockedCompareExchange(&word, 0, 0) == 7);
    CHECK(WaitForMultipleObjects(N, events, TRUE, 2000) == WAIT_OBJECT_0);
    CHECK(WaitForSingleObject(thread, 2000) == WAIT_OBJECT_0);
    CHECK(CloseHandle(thread));
    CHECK(WaitForSingleObject(changed, 2000) == WAIT_OBJECT_0);
    CHECK(get_value() == 42);
    CHECK(WaitForMultipleObjects(N, events, FALSE, 0) == WAIT_OBJECT_0);
    HANDLE pseudo[] = { GetCurrentProcess(), events[1] };
    CHECK(WaitForMultipleObjects(2, pseudo, FALSE, 0) == WAIT_OBJECT_0 + 1);
    DWORD len = 1;
    BYTE b = 0;
    CHECK(RegQueryValueExA(key, name, NULL, NULL, &b, &len) == ERROR_MORE_DATA && len == 4);
    HANDLE extra[1024];
    for (int i = 0; i < 1024; i++) CHECK((extra[i] = CreateEventW(NULL, TRUE, FALSE, NULL)) != NULL);
    for (int i = 1023; i >= 0; i--) CHECK(CloseHandle(extra[i]));
    CHECK(get_value() == 42);
}
static LONGLONG ticks(void) {
    LARGE_INTEGER t;
    CHECK(QueryPerformanceCounter(&t));
    return t.QuadPart;
}
static void report(const char *what, LONGLONG t) {
    printf("%s %.1f ns/call\n", what, (double)(ticks() - t) * 1e9 / (double)freq.QuadPart / ROUNDS);
}
int main(void) {
    CHECK(QueryPerformanceFrequency(&freq));
    HKEY replay;
    CHECK(RegOpenKeyExA(HKEY_CURRENT_USER, "Software\\VigilReplay", 0, KEY_READ, &replay) == 0);
    DWORD size = 0;
    CHECK(RegQueryValueExA(replay, "block", NULL, NULL, NULL, &size) == 0 && size == 131073);
    BYTE tail[2];
    size = sizeof tail;
    CHECK(RegQueryValueExA(replay, "end", NULL, NULL, tail, &size) == 0 && size == 2);
    CHECK(tail[0] == 'O' && tail[1] == 'K');
    CHECK(RegCloseKey(replay) == 0);
    start = CreateEventW(NULL, TRUE, FALSE, NULL);
    changed = CreateEventW(NULL, TRUE, FALSE, NULL);
    CHECK(start && changed);
    for (int i = 0; i < N; i++) CHECK((events[i] = CreateEventW(NULL, TRUE, FALSE, NULL)) != NULL);
    DWORD disposition = 0;
    CHECK(RegCreateKeyExA(HKEY_CURRENT_USER, path, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &key, &disposition) == 0);
    CHECK(disposition == REG_CREATED_NEW_KEY);
    for (DWORD i = 0; i < 256; i++) {
        char label[32];
        snprintf(label, sizeof label, "item%lu", i);
        CHECK(RegSetValueExA(key, label, 0, REG_DWORD, (const BYTE *)&i, sizeof i) == 0);
    }
    put_value(41);
    correctness();
    LONG zero = 0;
    LONGLONG t = ticks();
    for (int i = 0; i < ROUNDS; i++) CHECK(WaitOnAddress(&word, &zero, sizeof zero, 0));
    report("he.diachi", t);
    t = ticks();
    for (int i = 0; i < ROUNDS; i++) CHECK(WaitForMultipleObjects(N, events, FALSE, 0) == WAIT_OBJECT_0);
    report("he.cho", t);
    t = ticks();
    for (int i = 0; i < ROUNDS; i++) CHECK(get_value() == 42);
    report("he.sodangky", t);
    CHECK(RegCloseKey(reader) == 0);
    CHECK(ResetEvent(changed));
    CHECK(RegNotifyChangeKeyValue(key, FALSE, REG_NOTIFY_CHANGE_LAST_SET, changed, TRUE) == 0);
    CHECK(RegCloseKey(key) == 0);
    CHECK(WaitForSingleObject(changed, 2000) == WAIT_OBJECT_0);
    CHECK(RegDeleteKeyA(HKEY_CURRENT_USER, path) == 0);
    for (int i = 0; i < N; i++) CHECK(CloseHandle(events[i]));
    CHECK(CloseHandle(start) && CloseHandle(changed));
    puts("nhan OK");
    return 0;
}
