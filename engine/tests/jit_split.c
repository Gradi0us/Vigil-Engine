// Cần địa chỉ ghi của lối phụ, kể cả khi vùng chạy được ánh xạ riêng.
#include "../jit.c"
#include <stdarg.h>
#include <stdio.h>

bool use_jit = true, tso, trace_api;
_Atomic u64 blocks_made, insns_made, host_bytes;
char vg_root[1024];
void native_call(Cpu *c, u32 k) { (void)k; c->stop = 1; }
const char *native_info(u32 k, void **fn) { (void)k; (void)fn; return NULL; }
void enable_tso(void) {}
_Noreturn void die(const char *fmt, ...) {
    va_list args; va_start(args, fmt); vfprintf(stderr, fmt, args); va_end(args);
    fputc('\n', stderr); _exit(3);
}

enum { WORKERS = 4, ROUNDS = 4096 };
static pthread_barrier_t phase;
static u8 extra[ROUNDS][16];
static u8 test_code[4096] __attribute__((aligned(4096))) = { 0xb8, 0, 0, 0, 0, 0xff, 0xe2 }; // mov eax, n; jmp rdx
static _Thread_local volatile sig_atomic_t traps;

static void sync_trap(int sig, siginfo_t *info, void *ctx) {
    (void)sig; (void)info;
    mcontext_t *m = &((ucontext_t *)ctx)->uc_mcontext;
    Cpu *c = (Cpu *)m->regs[RCPU];
    u64 pc, sp, before = c->rip, old_sp = c->r[RSP];
    if (!jit_sample(c, ctx, &pc, &sp) || pc != (u64)test_code || sp != m->regs[G(RSP)] ||
        c->rip != before || c->r[RSP] != old_sp) _exit(5);
    if (jit_sync(c, ctx) != 1 || c->rip != (u64)test_code || m->regs[TA] != c->rip) _exit(4);
    traps++;
    m->pc = st_exit;
}

static void *worker(void *arg) {
    Cpu cpu = {0};
    u64 rip = (u64)test_code;
    cpu.r[RDX] = rip + 128;
    for (u32 i = 0; i < ROUNDS; i++) {
        pthread_barrier_wait(&phase);
        atomic_store(&cpu.poll, 0);
        cpu.rip = rip;
        u32 *entry = find_code(&cpu);
        if (!entry) die("Không dịch được vòng %u", i);
        jit_enter(&cpu, entry);
        if (cpu.r[RAX] != i || cpu.rip != rip + 128) die("Mã cũ ở vòng %u", i);
        pthread_barrier_wait(&phase);
        if (!arg) {
            // C_POLL nạp rip rồi nhảy tới st_exit. Bẫy ngay ở lệnh nhảy.
            Block *b = find(rip);
            if (!b || b->code != entry) die("Sai khối");
            u32 *side = (u32 *)(b + 1);
            if ((side[1] & 0xfc000000) != A_B) die("Sai lối phụ");
            side[1] = 0xd4200000;
            clear_cache((u64)(side + 1) + rx, 4);
            u32 next = i + 1;
            memcpy(test_code + 1, &next, 4);
            jit_drop(rip + 1, 4);
            if (jit_find(rip) || atomic_load(&look[rip & (LOOK - 1)]) == entry) die("Còn mã đã gỡ");
        } else {
            // Tra lại cùng lúc luồng ghi đang gỡ. Sau rào không được còn đích cũ.
            for (int j = 0; j < 8; j++) jit_find(rip);
        }
        pthread_barrier_wait(&phase);
        if (atomic_load(&look[rip & (LOOK - 1)]) == entry) die("Công bố lại mã cũ");
        // Thêm đầu khối vào miếng khi các luồng khác đang tra ngược.
        if (!arg && !jit_block((u64)extra[i])) die("Không dịch được khối phụ");
        // Chưa báo đã rời mã cũ, nên lối dò dừng vẫn phải chạy được.
        jit_enter(&cpu, entry - 2);
        if (traps != (int)i + 1 || cpu.rip != rip) die("Sai tín hiệu vòng %u", i);
    }
    jit_thread_free(&cpu);
    return NULL;
}

int main(void) {
    decode_init();
    for (int i = 0; i < ROUNDS; i++) memcpy(extra[i], test_code, 7);
    setenv("VG_JIT_MB", "2", 1);
    atomic_store(&vg_opt[OPT_CPU_SPLIT], 1);
    atomic_store(&vg_opt[OPT_CPU_CACHE], 0);
    if (!jit_init() || !split || nchunk != 3) die("Không dựng được JIT tách");
    chunk_size = 4096; ct = (u32 *)(chunk_at(0) + chunk_size);
    struct sigaction sa = { .sa_sigaction = sync_trap, .sa_flags = SA_SIGINFO };
    sigemptyset(&sa.sa_mask);
    if (sigaction(SIGTRAP, &sa, NULL) || pthread_barrier_init(&phase, NULL, WORKERS)) die("Không đặt được bẫy");
    pthread_t ids[WORKERS];
    for (int i = 0; i < WORKERS; i++)
        if (pthread_create(&ids[i], NULL, worker, i ? &ids[i] : NULL)) die("Không mở được luồng");
    for (int i = 0; i < WORKERS; i++) pthread_join(ids[i], NULL);
    if (chunk_seq < 100 || blocks_made != 2 * ROUNDS) die("Sai số lần đổi miếng hoặc dịch khối");
    printf("cpu.tach: %d tín hiệu, %llu lần đổi miếng\n", WORKERS * ROUNDS, (unsigned long long)chunk_seq);
    return 0;
}
