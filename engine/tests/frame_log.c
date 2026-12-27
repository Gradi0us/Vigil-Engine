#define _GNU_SOURCE
#include "../frame_log.h"
#include "../../android/tap_pad.h"
#include <assert.h>
#include <unistd.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include "../frame_log_impl.h"

_Atomic u8 vg_opt[OPT_COUNT];
_Atomic u64 fl_counts[CPU_FRAMELOG_COUNT], fl_mouse_at, fl_present_at, fl_serial;
_Thread_local u64 fl_sync, fl_jit, fl_blocks;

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
    assert(tap_event(&q, &e, f+3, f+4) && !e.down && !q.pending);
    assert(tap_event(&q, &down, f+3, f+5));
    assert(!tap_event(&q, &up, f+3, f+6));
    assert(tap_event(&q, &up, f+3, f+60000005));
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
    tap_pad_poll(&p, f+3, f+4);
    assert(!p.p.buttons && !p.p.left && p.packet == 2);
    tap_pad_send(&p, &down, f+3, f+5);
    tap_pad_send(&p, &up, f+3, f+6);
    tap_pad_poll(&p, f+3, f+60000005);
    assert(!p.p.buttons && p.packet == 4);
    tap_pad_send(&p, &down, 0, f);
    tap_pad_send(&p, &up, 0, f+1);
    assert(!p.p.buttons && !p.count);
    tap_pad_send(&p, &down, f, f+10);
    tap_pad_send(&p, &up, f, f+11);
    tap_pad_send(&p, &down, f, f+12);
    tap_pad_send(&p, &up, f, f+13);
    u32 packet = p.packet;
    tap_pad_poll(&p, f+14, f+15);
    assert(p.packet == packet+2 && p.p.buttons && p.count == 1);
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
    fl_jit = 8000000;
    fl_blocks = 3;
    fl_sync = 1000000;
    fl_add(CPU_FRAMELOG_DRAW, 10);
    atomic_store(&fl_mouse_at, fl_now());
    fl.last -= 120000000;
    fl_present();
    fl_gpu(2, 9500000);
    pthread_mutex_lock(&fl.mu);
    fl.last -= 200000000;
    pthread_mutex_unlock(&fl.mu);
    fl_present();
    pthread_mutex_lock(&fl.mu);
    assert(fl_ring[2].slow && fl_ring[2].click && fl_ring[2].v[CPU_FRAMELOG_GPU] == 9500000);
    assert(fl_ring[2].v[CPU_FRAMELOG_JIT] == 8000000 && fl_ring[2].v[CPU_FRAMELOG_BLOCKS] == 3);
    assert(!fl_ring[3].v[CPU_FRAMELOG_JIT] && !fl_ring[3].v[CPU_FRAMELOG_DRAW]);
    assert(fl_ring[3].slow && fl.started && fl.trigger == fl_ring[2].at);
    pthread_mutex_unlock(&fl.mu);
    for (int i = 0; i < 300; i++) {
        FILE *file = fopen("khung-cham.csv", "r");
        if (file) {
            char line[768];
            int rows = 0;
            while (fgets(line, sizeof line, file)) rows++;
            fclose(file);
            if (rows == 4) { fl_finish(stderr); return 0; }
        }
        usleep(10000);
    }
    return 1;
}
