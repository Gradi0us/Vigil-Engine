/* Read-only Windows x64 probe for a projected directory. Build with tools/build_r34_io.cmd.
 * All times are microseconds. The sequential read timer excludes data validation.
 * The bytes repeat after 2 MiB, so content alone cannot distinguish whole-period shifts. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

enum {
    BLOCK = 256 * 1024, MIB = 4 * BLOCK, LENGTH = 8 * MIB + 123,
    PERIOD = 2 * MIB, CHUNK = MIB + 31
};
static BYTE expected[PERIOD + CHUNK], data[CHUNK + 1];
static LONGLONG freq;
static int errors;
static const WCHAR name[] = L".\\r34-test.bin";

static LONGLONG now(void) {
    LARGE_INTEGER t;
    if (!QueryPerformanceCounter(&t)) {
        puts("FAIL QueryPerformanceCounter");
        ExitProcess(2);
    }
    return t.QuadPart;
}

static long long us(LONGLONG ticks) {
    return ticks / freq * 1000000 + (ticks % freq) * 1000000 / freq;
}

static int failure(const char *op, DWORD offset, DWORD code) {
    printf("FAIL op=%s offset=%lu winerr=%lu\n", op, offset, code);
    ++errors;
    return 0;
}

static int mismatch(const char *op, DWORD offset, LONGLONG got, LONGLONG want) {
    printf("FAIL op=%s offset=%lu got=%lld want=%lld\n", op, offset, got, want);
    ++errors;
    return 0;
}

static int check_bytes(const BYTE *bytes, DWORD offset, DWORD count) {
    const BYTE *ref = expected + offset % PERIOD;
    if (!memcmp(bytes, ref, count)) return 1;
    for (DWORD i = 0; i < count; ++i)
        if (bytes[i] != ref[i]) return mismatch("data", offset + i, bytes[i], ref[i]);
    return failure("unstable-data", offset, 0);
}

static int change_to_exe_dir(void) {
    static WCHAR path[32768];
    DWORD n = GetModuleFileNameW(NULL, path, ARRAYSIZE(path));
    if (!n || n >= ARRAYSIZE(path)) return failure("module", 0, GetLastError());
    WCHAR *last = wcsrchr(path, L'\\');
    if (!last) return failure("module-path", 0, ERROR_BAD_PATHNAME);
    last[1] = 0;
    return SetCurrentDirectoryW(path) || failure("cwd", 0, GetLastError());
}

static HANDLE open_file(const WCHAR *path, const char *op) {
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) failure(op, 0, GetLastError());
    return f;
}

static int seek_to(HANDLE f, LONG distance, DWORD mode, DWORD want) {
    LARGE_INTEGER delta, after;
    delta.QuadPart = distance;
    if (!SetFilePointerEx(f, delta, &after, mode)) return failure("seek", want, GetLastError());
    return after.QuadPart == want || mismatch("seek", want, after.QuadPart, want);
}

static int read_chunk(HANDLE f, DWORD offset, DWORD request, LONGLONG *ticks) {
    DWORD want = offset >= LENGTH ? 0 : min(request, LENGTH - offset);
    DWORD got = MAXDWORD;
    data[want] = 0xb6;
    LONGLONG start = now();
    if (!ReadFile(f, data, request, &got, NULL)) return failure("read", offset, GetLastError());
    *ticks += now() - start;
    if (got != want) return mismatch("length", offset, got, want);
    if (data[want] != 0xb6) return mismatch("guard", offset + want, data[want], 0xb6);
    return check_bytes(data, offset, got);
}

static void edges(HANDLE f, const char *phase) {
    LONGLONG start = now(), ticks = 0;
    int before = errors;
    if (seek_to(f, BLOCK - 19, FILE_BEGIN, BLOCK - 19))
        read_chunk(f, BLOCK - 19, 57, &ticks);
    if (seek_to(f, MIB - 17, FILE_BEGIN, MIB - 17))
        read_chunk(f, MIB - 17, CHUNK, &ticks);
    if (seek_to(f, -43, FILE_END, LENGTH - 43)
        && read_chunk(f, LENGTH - 43, 128, &ticks)
        && read_chunk(f, LENGTH, 64, &ticks)
        && seek_to(f, -64, FILE_CURRENT, LENGTH - 64))
        read_chunk(f, LENGTH - 64, 64, &ticks);
    if (seek_to(f, LENGTH + 7, FILE_BEGIN, LENGTH + 7))
        read_chunk(f, LENGTH + 7, 32, &ticks);
    printf("edges=%s read_us=%lld phase_us=%lld errors=%d\n",
           phase, us(ticks), us(now() - start), errors - before);
}

static void stream(HANDLE f, const char *phase) {
    LONGLONG start = now(), ticks = 0;
    DWORD offset = 0;
    int before = errors;
    if (seek_to(f, 0, FILE_BEGIN, 0)) {
        while (offset < LENGTH && read_chunk(f, offset, BLOCK, &ticks))
            offset += min(BLOCK, LENGTH - offset);
        if (offset == LENGTH) read_chunk(f, offset, BLOCK, &ticks);
    }
    printf("stream=%s bytes=%lu read_us=%lld phase_us=%lld errors=%d\n",
           phase, offset, us(ticks), us(now() - start), errors - before);
}

static void mapped(HANDLE f) {
    LONGLONG start = now();
    int before = errors;
    HANDLE m = CreateFileMappingW(f, NULL, PAGE_READONLY, 0, 0, NULL);
    if (!m) {
        failure("mapping", 0, GetLastError());
    } else {
        const BYTE *view = (const BYTE *)MapViewOfFile(m, FILE_MAP_READ, 0, 0, LENGTH);
        if (!view) {
            failure("view", 0, GetLastError());
        } else {
            printf("map_open_us=%lld\n", us(now() - start));
            for (int pass = 1; pass <= 2; ++pass) {
                LONGLONG scan = now();
                DWORD offset = 0;
                while (offset < LENGTH) {
                    DWORD n = min(BLOCK, LENGTH - offset);
                    if (!check_bytes(view + offset, offset, n)) break;
                    offset += n;
                }
                printf("map_pass=%d bytes=%lu scan_us=%lld\n", pass, offset, us(now() - scan));
            }
            if (!UnmapViewOfFile(view)) failure("unmap", 0, GetLastError());
        }
        /* A second, aligned non-zero offset view must end exactly at EOF. */
        const DWORD tail = LENGTH - MIB;
        view = (const BYTE *)MapViewOfFile(m, FILE_MAP_READ, 0, tail, MIB);
        /* LENGTH is not allocation-granularity aligned. */
        if (view) {
            mismatch("alignment", tail, 1, 0);
            if (!UnmapViewOfFile(view)) failure("unmap", tail, GetLastError());
        }
        view = (const BYTE *)MapViewOfFile(m, FILE_MAP_READ, 0, 8 * MIB, 123);
        if (!view) failure("tail-view", 8 * MIB, GetLastError());
        else {
            check_bytes(view, 8 * MIB, 123);
            if (!UnmapViewOfFile(view)) failure("unmap", 8 * MIB, GetLastError());
        }
        if (!CloseHandle(m)) failure("close-map", 0, GetLastError());
    }
    printf("map_phase_us=%lld errors=%d\n", us(now() - start), errors - before);
}

static void probe(void) {
    LONGLONG start = now();
    WIN32_FILE_ATTRIBUTE_DATA info = {0};
    BOOL attrs = GetFileAttributesExW(name, GetFileExInfoStandard, &info);
    if (!attrs) failure("attrs", 0, GetLastError());
    else {
        if (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
            mismatch("directory", 0, 1, 0);
        if (info.nFileSizeHigh || info.nFileSizeLow != LENGTH)
            mismatch("attr-size", 0, (LONGLONG)info.nFileSizeHigh * 4294967296LL + info.nFileSizeLow, LENGTH);
    }
    HANDLE f = open_file(name, "open");
    if (f == INVALID_HANDLE_VALUE) return;
    LARGE_INTEGER size = {0};
    FILETIME ft = {0};
    if (!GetFileSizeEx(f, &size)) failure("size", 0, GetLastError());
    else if (size.QuadPart != LENGTH) mismatch("size", 0, size.QuadPart, LENGTH);
    if (!GetFileTime(f, NULL, NULL, &ft)) failure("time", 0, GetLastError());
    else if (attrs && memcmp(&info.ftLastWriteTime, &ft, sizeof ft))
        mismatch("time-match", 0, 0, 1);
    printf("meta_us=%lld size=%lld attrs=%lx errors=%d\n",
           us(now() - start), size.QuadPart, info.dwFileAttributes, errors);
    if (size.QuadPart == LENGTH) {
        edges(f, "first");
        edges(f, "repeat");
        start = now();
        int before = errors;
        HANDLE second = open_file(L".\\R34-TeSt.BIN", "mixed-case");
        if (second != INVALID_HANDLE_VALUE) {
            LONGLONG ticks = 0;
            read_chunk(second, 0, 73, &ticks);
            seek_to(f, 0, FILE_CURRENT, LENGTH + 7);
            if (!CloseHandle(second)) failure("close-case", 0, GetLastError());
        }
        printf("case_us=%lld errors=%d\n", us(now() - start), errors - before);
        stream(f, "first");
        stream(f, "repeat");
        mapped(f);
    }
    if (!CloseHandle(f)) failure("close", 0, GetLastError());
}

int main(void) {
    LARGE_INTEGER hz;
    if (!QueryPerformanceFrequency(&hz) || hz.QuadPart <= 0) {
        puts("FAIL QueryPerformanceFrequency");
        return 2;
    }
    freq = hz.QuadPart;
    for (DWORD k = 0; k < sizeof expected; ++k)
        expected[k] = (BYTE)(k * 17 + (k >> 13) * 7 + 11);
    if (change_to_exe_dir()) probe();
    printf("r34_io bits=64 errors=%d\n", errors);
    return errors != 0;
}
