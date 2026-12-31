// Android NDK regression. Uses real BufferQueues, no display and no guest process.
// clang --target=aarch64-linux-android29 -O2 -ffunction-sections -Wl,--gc-sections
//   -Iengine -Icore engine/tests/surface_cycle.c -landroid -lmediandk -o surface_cycle
#include <assert.h>
#include <media/NdkImageReader.h>
#include <unistd.h>
#include "../../android/screen_android.c"

bool ban_on;
static u64 filled;
void gui_filled(u64 hwnd) { filled = hwnd; }
static double ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1000000.0;
}
static void *restore(void *arg) {
    usleep(5000);
    vigil_surface(arg);
    return NULL;
}
int main(void) {
    enum { CYCLES = 40 };
    AImageReader *queue[2];
    ANativeWindow *winq[2];
    for (int i = 0; i < 2; i++) {
        assert(AImageReader_new(64, 64, AIMAGE_FORMAT_RGBA_8888, 2, &queue[i]) == AMEDIA_OK);
        assert(AImageReader_getWindow(queue[i], &winq[i]) == AMEDIA_OK);
    }
    assert(!gui_native_window(1) && !filled && !detached);
    vigil_surface(winq[0]);
    assert(gui_native_window(55) == winq[0] && filled == 55);
    vigil_surface(NULL);
    double start = ms();
    assert(!gui_native_window(55) && !filled && detached);
    double timeout = ms() - start;
    assert(timeout >= 47 && timeout < 500);
    int woke = 0;
    for (int i = 0; i < CYCLES; i++) {
        pthread_t t;
        vigil_surface(NULL);
        vigil_surface(NULL); // repeated destroy from the activity
        assert(detached);
        assert(!pthread_create(&t, NULL, restore, winq[i % 2]));
        start = ms();
        ANativeWindow *w = gui_native_window(88);
        if (w && ms() - start < 45) woke++;
        assert(!pthread_join(t, NULL));
        if (!w) w = gui_native_window(88); // a delayed producer may time out
        assert(w == winq[i % 2] && filled == 88 && !detached && taken);
    }
    gui_native_release();
    assert(!taken && !filled);
    vigil_surface(NULL);
    assert(!gui_native_window(0));
    for (int i = 0; i < 2; i++) AImageReader_delete(queue[i]);
    assert(woke > CYCLES / 2);
    printf("PASS surface cycles=%d woke_before_timeout=%d timeout_ms=%.2f\n", CYCLES, woke, timeout);
    return 0;
}
