// Self-contained Windows/Vigil process and primary thread handle checks.
// cl /std:c11 /O2 /MT r32_proc.c
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned checks, failures;
#define CHECK(x) do { ++checks; if (!(x)) { DWORD err = GetLastError(); \
    printf("FAIL line=%d error=%lu %s\n", __LINE__, err, #x); ++failures; } } while (0)
#define FAILS(x,err) do { SetLastError(0); CHECK(!(x) && GetLastError() == (err)); } while (0)

static HANDLE copy_handle(HANDLE src, DWORD rights) {
    HANDLE dst = NULL;
    HANDLE me = GetCurrentProcess();
    CHECK(DuplicateHandle(me, src, me, &dst, rights, FALSE, 0));
    return dst;
}

static void process_checks(HANDLE process, DWORD pid) {
    DWORD code = 0x13572468;
    HANDLE sync = copy_handle(process, SYNCHRONIZE);
    HANDLE query = copy_handle(process, PROCESS_QUERY_LIMITED_INFORMATION);
    if (sync) {
        FAILS(GetProcessId(sync), ERROR_ACCESS_DENIED);
        FAILS(GetExitCodeProcess(sync, &code), ERROR_ACCESS_DENIED);
        CHECK(code == 0x13572468);
        CloseHandle(sync);
    }
    if (query) {
        CHECK(GetProcessId(query) == pid);
        CHECK(GetExitCodeProcess(query, &code) && code == STILL_ACTIVE);
        CloseHandle(query);
    }
}

static void check_inheritance(WCHAR *path, PROCESS_INFORMATION *worker) {
    HANDLE sync = copy_handle(worker->hProcess, SYNCHRONIZE);
    HANDLE thread = copy_handle(worker->hThread, THREAD_QUERY_LIMITED_INFORMATION);
    if (sync && thread) {
        CHECK(SetHandleInformation(sync, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT));
        CHECK(SetHandleInformation(thread, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT));
        WCHAR command[1152];
        STARTUPINFOW si = { .cb = sizeof(si) };
        PROCESS_INFORMATION child = {0};
        swprintf(command, 1152, L"\"%ls\" observer %lu %lu %lu %lu", path,
                 (DWORD)(ULONG_PTR)sync, (DWORD)(ULONG_PTR)thread,
                 worker->dwProcessId, worker->dwThreadId);
        CHECK(CreateProcessW(path, command, NULL, NULL, TRUE, 0, NULL, NULL, &si, &child));
        if (child.hProcess) {
            DWORD code = 0, wait = WaitForSingleObject(child.hProcess, 15000);
            CHECK(wait == WAIT_OBJECT_0);
            if (wait != WAIT_OBJECT_0) TerminateProcess(child.hProcess, 1);
            CHECK(GetExitCodeProcess(child.hProcess, &code) && code == 0);
            CloseHandle(child.hProcess);
            CloseHandle(child.hThread);
        }
    }
    if (sync) CloseHandle(sync);
    if (thread) CloseHandle(thread);
}

int main(int argc, char **argv) {
    if (argc == 2 && !strcmp(argv[1], "worker")) ExitProcess(0x5137face);
    if (argc == 6 && !strcmp(argv[1], "observer")) {
        HANDLE sync = (HANDLE)(ULONG_PTR)strtoul(argv[2], NULL, 10);
        HANDLE thread = (HANDLE)(ULONG_PTR)strtoul(argv[3], NULL, 10);
        CHECK(WaitForSingleObject(sync, 0) == WAIT_TIMEOUT);
        FAILS(GetProcessId(sync), ERROR_ACCESS_DENIED);
        CHECK(GetProcessIdOfThread(thread) == strtoul(argv[4], NULL, 10));
        CHECK(GetThreadId(thread) == strtoul(argv[5], NULL, 10));
        FAILS(GetProcessId(thread), ERROR_INVALID_HANDLE);
        CloseHandle(sync);
        CloseHandle(thread);
        return failures != 0;
    }
    if (argc != 1) return 4;
    WCHAR path[1024], command[1100];
    DWORD n = GetModuleFileNameW(NULL, path, 1024);
    if (!n || n >= 1024 || swprintf(command, 1100, L"\"%ls\" worker", path) <= 0) return 2;
    CHECK(GetProcessId(GetCurrentProcess()) == GetCurrentProcessId());
    process_checks(GetCurrentProcess(), GetCurrentProcessId());
    STARTUPINFOW si = { .cb = sizeof(si) };
    PROCESS_INFORMATION pi = {0};
    CHECK(CreateProcessW(NULL, command, NULL, NULL, FALSE, CREATE_SUSPENDED, NULL, NULL, &si, &pi));
    if (!pi.hProcess) return 3;
    process_checks(pi.hProcess, pi.dwProcessId);
    DWORD code = 0x12345678;
    FAILS(GetProcessId(pi.hThread), ERROR_INVALID_HANDLE);
    FAILS(GetExitCodeProcess(pi.hThread, &code), ERROR_INVALID_HANDLE);
    FAILS(GetThreadId(pi.hProcess), ERROR_INVALID_HANDLE);
    FAILS(GetProcessIdOfThread(pi.hProcess), ERROR_INVALID_HANDLE);
    FAILS(GetExitCodeThread(pi.hProcess, &code), ERROR_INVALID_HANDLE);
    CHECK(code == 0x12345678);
    CHECK(GetThreadId(pi.hThread) == pi.dwThreadId);
    CHECK(GetProcessIdOfThread(pi.hThread) == pi.dwProcessId);
    CHECK(GetExitCodeThread(pi.hThread, &code) && code == STILL_ACTIVE);
    check_inheritance(path, &pi);
    HANDLE sync = copy_handle(pi.hThread, SYNCHRONIZE);
    if (sync) {
        FAILS(GetThreadId(sync), ERROR_ACCESS_DENIED);
        FAILS(GetProcessIdOfThread(sync), ERROR_ACCESS_DENIED);
        FAILS(GetExitCodeThread(sync, &code), ERROR_ACCESS_DENIED);
        SetLastError(0);
        CHECK(ResumeThread(sync) == (DWORD)-1 && GetLastError() == ERROR_ACCESS_DENIED);
        CHECK(WaitForSingleObject(sync, 0) == WAIT_TIMEOUT);
        CloseHandle(sync);
    }
    HANDLE query = copy_handle(pi.hThread, THREAD_QUERY_LIMITED_INFORMATION | SYNCHRONIZE);
    CHECK(ResumeThread(pi.hThread) == 1);
    CloseHandle(pi.hThread);
    DWORD wait = WaitForSingleObject(pi.hProcess, 15000);
    CHECK(wait == WAIT_OBJECT_0);
    if (wait != WAIT_OBJECT_0) TerminateProcess(pi.hProcess, 1);
    CHECK(GetExitCodeProcess(pi.hProcess, &code) && code == 0x5137face);
    CloseHandle(pi.hProcess);
    if (query) {
        CHECK(WaitForSingleObject(query, 1000) == WAIT_OBJECT_0);
        CHECK(GetThreadId(query) == pi.dwThreadId);
        CHECK(GetProcessIdOfThread(query) == pi.dwProcessId);
        CHECK(GetExitCodeThread(query, &code) && code == 0x5137face);
        CloseHandle(query);
    }
    printf("r32_proc checks=%u failures=%u\n", checks, failures);
    return failures != 0;
}
