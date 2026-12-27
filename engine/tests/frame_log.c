#define _GNU_SOURCE
#include "../frame_log.h"
#include "../tap_pad.h"
#include <assert.h>
#include <unistd.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include "../frame_log_impl.h"

void cpu_ahead_report(FILE *out) { (void)out; }
_Atomic u8 vg_opt[OPT_COUNT];
_Atomic u64 fl_counts[CPU_FRAMELOG_COUNT], fl_mouse_at, fl_present_at, fl_serial;
_Thread_local u64 fl_sync, fl_jit, fl_blocks;
#include "../frame_locks.h"
_Thread_local FlBuild fl_build;
_Thread_local u64 fl_d3d_start;
_Thread_local u64 fl_local[CPU_FRAMELOG_COUNT];
_Thread_local _Atomic u64 fl_signals, fl_signal_ns;
_Atomic u64 tap_frames, tap_reads;

static Thread guest;
static u8 image[8192];
static u64 stack[128];
static Module mod;
Thread *fl_current(void) { return &guest; }
Module *module_at(u64 v) { return v - mod.base < mod.size ? &mod : NULL; }
u32 module_prot(Module *m, u64 v, u64 *left) {
    (void)m; (void)v; (void)left;
    return 0x20;
}
static void *other_locks(void *unused) {
    (void)unused;
    for (int i = 0; i < 9; i++) fl_inc(FL_ENTER);
    fl_inc(FL_BUSY);
    fl_inc(FL_RMW);
    return NULL;
}
static void check_tap(int type) {
    TapQueue q = {0};
    u64 f = 1000000000;
    ScreenEvent down = { .type = type, .key = 65, .down = true }, up = down;
    up.down = false;
    assert(tap_event(&q, &down, 0, f));
    assert(tap_event(&q, &up, 0, f+1));
    assert(tap_event(&q, &down, f, f));
    assert(!tap_event(&q, &up, f, f+1));
    ScreenEvent e = down;
    assert(!tap_event(&q, &e, f, f+2));
    tap_frames++;
    assert(!tap_event(&q, &e, f+3, f+4));
    tap_frames++;
    assert(tap_event(&q, &e, f+5, f+6) && !e.down && !q.pending);
    tap_read();
    for (int i = 0; i < 6; i++) {
        assert(tap_event(&q, &down, f, f+10));
        tap_frames++;
        assert(!tap_event(&q, &up, f+11, f+12));
        tap_frames++;
        assert(!tap_event(&q, &up, f+13, f+14));
        tap_read();
        assert(tap_event(&q, &up, f+13, f+15));
    }
    assert(tap_event(&q, &down, f, f+20));
    assert(!tap_event(&q, &up, f, f+150000019));
    assert(tap_event(&q, &up, f, f+150000020));
    tap_reads = 0;
    assert(tap_event(&q, &down, f, f+600000000));
    assert(tap_event(&q, &up, f, f+600000001));
}
static void check_pad(void) {
    TapPad p = {0};
    VigilPad down = { .buttons = 4096, .left = 255 }, up = {0};
    u64 f = 1000000000;
    tap_pad_send(&p, &down, f, f+1);
    tap_pad_send(&p, &up, f, f+2);
    assert(p.p.buttons && p.p.left && p.packet == 1);
    tap_frames++;
    tap_pad_poll(&p, f+2, f+3);
    assert(p.p.buttons && p.p.left);
    tap_frames++;
    tap_pad_poll(&p, f+3, f+4);
    assert(p.p.buttons && p.p.left);
    p.reads++;
    tap_pad_poll(&p, f+3, f+5);
    assert(!p.p.buttons && !p.p.left && p.packet == 2);
    tap_pad_send(&p, &down, f+3, f+5);
    tap_pad_send(&p, &up, f+3, f+6);
    tap_pad_poll(&p, f+3, f+150000005);
    assert(!p.p.buttons && p.packet == 4);
    tap_pad_send(&p, &down, 0, f);
    tap_pad_send(&p, &up, 0, f+1);
    assert(!p.p.buttons && !p.count);
    tap_pad_send(&p, &down, f, f+10);
    tap_pad_send(&p, &up, f, f+11);
    tap_pad_send(&p, &down, f, f+12);
    tap_pad_send(&p, &up, f, f+13);
    u32 packet = p.packet;
    tap_frames += 2; p.reads++;
    tap_pad_poll(&p, f+14, f+15);
    assert(p.packet == packet+2 && p.p.buttons && p.count == 1);
    tap_frames += 2; p.reads++;
    tap_pad_poll(&p, f+16, f+17);
    assert(!p.p.buttons && !p.count);
}
int main(void) {
    check_tap(SE_KEY);
    check_tap(SE_BUTTON);
    check_pad();
    assert(!fl_on());
    vg_opt[OPT_CPU_FRAMELOG] = 1;
    fl_ring[1].v[CPU_FRAMELOG_FRAME] = 40000000;
    assert(!fl_slow(2, 64000000) && fl_slow(2, 64000001));
    assert(!fl_slow(1, 55000000));
    fl_present();
    fl_present();
    assert(fl_ring[1].v[CPU_FRAMELOG_SPIN] == UINT64_MAX);
    assert(!ft.sig && fl_ring[1].v[CPU_FRAMELOG_ENTER] == UINT64_MAX);
    mod = (Module){ .base = (u64)image, .size = sizeof image, .name = "trace.exe" };
    image[4096] = 0xe8;
    image[4110] = 0xff; image[4111] = 0xd0;
    stack[0] = mod.base + 4101;
    stack[1] = mod.base + 4109;
    stack[2] = mod.base + 4112;
    guest.stack_low = guest.cpu.r[RSP] = (u64)stack;
    guest.stack_high = guest.stack_low + sizeof stack;
    guest.cpu.rip = mod.base + 4200;
    vg_opt[OPT_CPU_FRAMELOG] = 2;
    pthread_t worker;
    assert(!pthread_create(&worker, NULL, other_locks, NULL));
    fl_inc(FL_ENTER); fl_inc(FL_ENTER); fl_inc(FL_BUSY);
    assert(!pthread_join(worker, NULL));
    assert(fl_begin(CPU_FRAMELOG_D3D));
    assert(!fl_begin(CPU_FRAMELOG_D3D));
    fl_end(true);
    assert(!fl_begin(CPU_FRAMELOG_GUI));
    fl_signals = 5; fl_signal_ns = 123;
    fl_local[CPU_FRAMELOG_MISS] = 44;
    fl_build = (FlBuild){ .restored = 7, .first = "fixture.exe+0x20" };
    fl_add(CPU_FRAMELOG_WAIT, 4);
    fl_jit = 8000000;
    fl_blocks = 3;
    fl_sync = 1000000;
    fl_add(CPU_FRAMELOG_DRAW, 10);
    atomic_store(&fl_mouse_at, fl_now());
    pthread_mutex_lock(&fl.mu);
    fl.last -= 120000000;
    pthread_mutex_unlock(&fl.mu);
    fl_present();
    fl_gpu(2, 9500000);
    pthread_mutex_lock(&fl.mu);
    fl.last -= 200000000;
    pthread_mutex_unlock(&fl.mu);
    fl_present();
    pthread_mutex_lock(&fl.mu);
    assert(ft.sig && fl_ring[2].v[CPU_FRAMELOG_ENTER] == 2 && fl_ring[2].v[CPU_FRAMELOG_BUSY] == 1);
    assert(fl_ring[2].v[CPU_FRAMELOG_ENTER_OTHER] == 9 && fl_ring[2].v[CPU_FRAMELOG_BUSY_OTHER] == 1);
    assert(fl_ring[2].v[CPU_FRAMELOG_RMW_OTHER] == 1 && !fl_ring[3].v[CPU_FRAMELOG_RMW_OTHER]);
    assert(fl_ring[2].slow && fl_ring[2].click && fl_ring[2].v[CPU_FRAMELOG_GPU] == 9500000);
    assert(fl_ring[2].v[CPU_FRAMELOG_JIT] == 8000000 && fl_ring[2].v[CPU_FRAMELOG_BLOCKS] == 3);
    assert(fl_ring[2].v[CPU_FRAMELOG_D3D] == 2 && fl_ring[2].v[CPU_FRAMELOG_GUI] == 1);
    assert(fl_ring[2].v[CPU_FRAMELOG_SIGNALS] == 5 && fl_ring[2].v[CPU_FRAMELOG_SIGNAL_NS] == 123);
    assert(fl_ring[2].v[CPU_FRAMELOG_MISS] == 44 && fl_ring[2].v[CPU_FRAMELOG_WAIT] == 4);
    assert(fl_ring[2].v[CPU_FRAMELOG_RESTORED] == 7 && !strcmp(fl_ring[2].first, "fixture.exe+0x20"));
    assert(!fl_ring[3].first[0] && !fl_ring[3].v[CPU_FRAMELOG_MISS] && !fl_ring[3].v[CPU_FRAMELOG_SIGNALS]);
    assert(!fl_ring[3].v[CPU_FRAMELOG_JIT] && !fl_ring[3].v[CPU_FRAMELOG_DRAW]);
    assert(fl_ring[3].slow && fl.started && fl.trigger == fl_ring[2].at);
    pthread_mutex_unlock(&fl.mu);
    for (int i = 0; i < 300; i++) {
        FILE *file = fopen("khung-cham.csv", "r");
        if (file) {
            char line[1280];
            int rows = 0;
            while (fgets(line, sizeof line, file)) {
                int commas = 0;
                for (char *q = line; *q; q++) commas += *q == ',';
                assert(commas == CPU_FRAMELOG_COUNT + 6);
                if (!rows) {
                    assert(strstr(line, "utime_ms,stime_ms,minflt") && strstr(line, "first_block"));
                    assert(strstr(line, "cs_enter,cs_busy,rmw_fail,cs_enter_other,cs_busy_other,rmw_fail_other,"));
                }
                if (rows == 2) assert(strstr(line, "fixture.exe+0x20"));
                rows++;
            }
            fclose(file);
            if (rows == 4) {
                fl_finish(stderr);
                assert(ft.slots == FL_SHOTS && ft.sent > 0 && ft.sent <= FL_SHOTS);
                assert(ft.rip == guest.cpu.rip && ft.words == 128);
                assert(ft.stack[0] == stack[0] && guest.cpu.r[RSP] == (u64)stack);
                assert(fl_return(stack[0]) && !fl_return(stack[1]) && fl_return(stack[2]));
                fl_group_stack(); fl_group_stack();
                assert(ft.used == 1 && ft.chain[0].count == 2 && ft.chain[0].pc[2] == stack[2]);
                fl_forget(&guest.cpu);
                assert(!atomic_load(&ft.cpu));
                return 0;
            }
        }
        usleep(10000);
    }
    return 1;
}
