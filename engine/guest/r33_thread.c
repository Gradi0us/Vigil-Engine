// Build from either x86 or x64 MSVC tools prompt with cl /std:c11 /O2 /MT /W4 r33_thread.c
#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <stdio.h>
#include <string.h>

typedef LONG (NTAPI *Query)(HANDLE, ULONG, void *, ULONG, ULONG *);
typedef LONG (NTAPI *Set)(HANDLE, ULONG, void *, ULONG);
typedef struct { USHORT len, max; PWSTR buf; } Name;
enum { MaskInfo = 4, GroupInfo = 30, NameInfo = 38 };
static Query query;
static Set change;
static unsigned checks;
#define CHECK(test) do { ++checks; if (!(test)) { \
    printf("FAIL line %d %s\n", __LINE__, #test); return 1; \
} } while (0)

static int check_name(HANDLE h, PCWSTR expected, USHORT bytes) {
    union { Name name; BYTE data[96]; } out;
    ULONG n = 0, need = (ULONG)sizeof(Name) + bytes;
    CHECK((ULONG)query(h, NameInfo, NULL, 0, &n) == 0xc0000023 && n == need);
    memset(&out, 0xa5, sizeof out);
    n = 0;
    CHECK((ULONG)query(h, NameInfo, &out, need - 1, &n) == 0xc0000023 && n == need);
    for (ULONG i = 0; i < need; ++i) CHECK(out.data[i] == 0xa5);
    for (int extra = 0; extra <= 8; extra += 8) {
        n = 0;
        CHECK(query(h, NameInfo, &out, need + extra, &n) == 0 && n == need);
        CHECK(out.name.buf == (PWSTR)(out.data + sizeof(Name)));
        CHECK(out.name.len == bytes && out.name.max == bytes);
        CHECK(!memcmp(out.name.buf, expected, bytes));
        CHECK(out.data[need] == 0xa5);
    }
    struct { PWSTR text; ULONG guard; } result = { NULL, 0x12345678 };
    CHECK(GetThreadDescription(h, &result.text) == 0x10000000 && result.text);
    CHECK(result.guard == 0x12345678 && !memcmp(result.text, expected, bytes));
    CHECK(!result.text[bytes / 2]);
    CHECK(!LocalFree(result.text));
    return 0;
}

static int names(HANDLE h) {
    WCHAR text[] = { 'A', 0, 0x03bb, 'B', 'Z', 0 };
    Name name = { 8, 10, text };
    CHECK(SetThreadDescription(h, L"R33") == 0x10000000);
    CHECK(!check_name(h, L"R33", 6));
    CHECK((ULONG)change(h, NameInfo, &name, sizeof name - 1) == 0xc0000004);
    CHECK((ULONG)change(h, NameInfo, &name, sizeof name + 1) == (sizeof(void *) == 4 ? 0 : 0xc0000004));
    CHECK(change(h, NameInfo, &name, sizeof name) == 0);
    name.len = 7;
    CHECK((ULONG)change(h, NameInfo, &name, sizeof name) == 0xc000000d);
    name.len = 8; name.max = 6;
    CHECK((ULONG)change(h, NameInfo, &name, sizeof name) == 0xc000000d);
    CHECK(!check_name(h, text, 8));
    name.len = name.max = 0; name.buf = NULL;
    CHECK(change(h, NameInfo, &name, sizeof name) == 0);
    CHECK(!check_name(h, L"", 0));
    CHECK((ULONG)SetThreadDescription(NULL, L"R33") == 0xd0000008);
    PWSTR empty = NULL;
    CHECK((ULONG)GetThreadDescription(NULL, &empty) == 0xd0000008);
    return 0;
}

static int affinity(HANDLE h) {
    GROUP_AFFINITY base, group, old;
    CHECK(GetThreadGroupAffinity(h, &base) && base.Mask);
    ULONG_PTR process, system;
    CHECK(GetProcessAffinityMask(GetCurrentProcess(), &process, &system));
    CHECK(base.Mask == process && !(process & ~system));
    ULONG_PTR first = base.Mask & (0 - base.Mask), zero = 0;
    ULONG n = 0x12345678;
    CHECK((ULONG)query(h, GroupInfo, &group, sizeof group - 1, &n) == 0xc0000004 && n == 0x12345678);
    CHECK((ULONG)change(h, MaskInfo, &first, sizeof first - 1) == 0xc0000004);
    CHECK((ULONG)change(h, MaskInfo, &zero, sizeof zero) == 0xc000000d);
    CHECK(change(h, MaskInfo, &first, sizeof first) == 0);
    memset(&group, 0xa5, sizeof group);
    CHECK(query(h, GroupInfo, &group, sizeof group, &n) == 0);
    CHECK(n == (sizeof(void *) == 4 ? 0x12345678UL : (ULONG)sizeof group));
    CHECK(group.Mask == first && group.Group == base.Group);
    CHECK(!group.Reserved[0] && !group.Reserved[1] && !group.Reserved[2]);
    group.Reserved[0] = 1;
    CHECK((ULONG)change(h, GroupInfo, &group, sizeof group) == 0xc000000d);
    CHECK(!SetThreadGroupAffinity(h, &group, NULL) && GetLastError() == ERROR_INVALID_PARAMETER);
    group.Reserved[0] = 0; group.Mask = 0;
    CHECK(SetThreadGroupAffinity(h, &group, &old) && old.Mask == first);
    CHECK(GetThreadGroupAffinity(h, &group) && group.Mask == base.Mask);
    CHECK(SetThreadAffinityMask(h, first) == base.Mask);
    CHECK(change(h, GroupInfo, &base, sizeof base) == 0);
    CHECK(GetThreadGroupAffinity(h, &group) && group.Mask == base.Mask);
    return 0;
}

int main(void) {
    HMODULE nt = GetModuleHandleW(L"ntdll.dll");
    CHECK(nt);
    query = (Query)(void *)GetProcAddress(nt, "NtQueryInformationThread");
    change = (Set)(void *)GetProcAddress(nt, "NtSetInformationThread");
    CHECK(query && change);
    HANDLE h = GetCurrentThread();
    CHECK(!names(h));
    CHECK(!affinity(h));
    printf("PASS r33_thread checks=%u\n", checks);
    return 0;
}
