#include <windows.h>
#include <stdint.h>
#include <stdio.h>

// Để linker sinh relocation cho VA trong load config, script điền các RVA.
struct Config { unsigned char pad[256]; void *va; unsigned int meta[32]; };
struct Config config __attribute__((section(".vmark"), used)) = { {0}, config.meta, {0} };

// Mỗi lượt đồng bộ đi qua đúng một điểm. Cùng mã máy cho dữ liệu thường.
extern int take(int *);
extern void give(int *, int);
extern int read_data(int *);
extern void write_data(int *, int);
extern void locked(int *);
__asm__(
    ".text\n"
    ".globl take, give, read_data, write_data, locked, mark_end\n"
    "take: mov (%rcx),%eax; ret\n"
    "give: mov %edx,(%rcx); ret\n"
    "read_data: mov (%rcx),%eax; ret\n"
    "write_data: mov %edx,(%rcx); ret\n"
    "locked: lock addl $0,(%rcx); ret\n"
    "mark_end: nop\n");

enum { N = 4096, CAP = 32 };
static int flag, data, seq, left, right, head, tail, queue[CAP];
static int cells[2][N], results[2][N], rail[2], arrived[2];
static void wait_for(int *p, int v) {
    while (take(p) != v) YieldProcessor();
}
static DWORD WINAPI worker(void *arg) {
    int id = (int)(uintptr_t)arg;
    int bad = 0;
    for (int i = 1; i <= N; i++) {
        wait_for(&flag, id);
        if (!id) write_data(&data, i);
        else bad |= read_data(&data) != i;
        give(&flag, 1-id);
    }
    for (int i = 0; i < N; i++) {
        give(&arrived[id], i+1);
        while (take(&arrived[1-id]) <= i) YieldProcessor();
        write_data(&cells[id][i], 1);
        locked(&rail[id]);
        results[id][i] = read_data(&cells[1-id][i]);
    }
    for (int i = 1; i <= N; i++) {
        if (!id) {
            give(&seq, 2*i-1);
            MemoryBarrier();
            write_data(&left, i);
            write_data(&right, i);
            give(&seq, 2*i);
        } else {
            int a, b, s;
            for (;;) {
                s = take(&seq);
                if (s & 1) continue;
                a = read_data(&left);
                b = read_data(&right);
                MemoryBarrier();
                if (s == take(&seq)) break;
            }
            bad |= a != b || 2*a != s;
        }
    }
    for (int i = 0; i < N; i++) {
        if (!id) {
            while (i - take(&head) >= CAP) YieldProcessor();
            write_data(&queue[i % CAP], i+1);
            give(&tail, i+1);
        } else {
            while (take(&tail) <= i) YieldProcessor();
            bad |= read_data(&queue[i % CAP]) != i+1;
            give(&head, i+1);
        }
    }
    return (DWORD)bad;
}

int main(void) {
    HANDLE th[2];
    for (int k = 0; k < 2; k++) {
        th[k] = CreateThread(NULL, 0, worker, (void *)(uintptr_t)k, 0, NULL);
        if (!th[k]) return 2;
    }
    for (int k = 0; k < 2; k++) {
        DWORD status;
        if (WaitForSingleObject(th[k], 60000) != WAIT_OBJECT_0 ||
            !GetExitCodeThread(th[k], &status) || status) return 3;
        CloseHandle(th[k]);
    }
    for (int i = 0; i < N; i++) if (!results[0][i] && !results[1][i]) return 4;
    puts("danhdau MP, SB+LOCK, seqlock, queue OK");
    return 0;
}
