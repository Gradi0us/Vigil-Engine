// Run only in a disposable directory on Android. Loads the APK's actual
// libvigilengine.so and a synthetic D3D11 guest. No system UI or input events.
#include "../../android/vigil_android.h"
#include <android/native_window.h>
#include <media/NdkImageReader.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

enum { CYCLES = 4 };
typedef struct {
    AImageReader *reader;
    ANativeWindow *window;
    _Atomic unsigned received;
    _Atomic unsigned colors;
    _Atomic long long first_ns;
} Sink;
static Sink sinks[CYCLES + 1];
static int result_fd;
static long long now_ns(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000000000LL + t.tv_nsec;
}
static void consume(void *ctx, AImageReader *reader) {
    Sink *sink = ctx;
    AImage *image = NULL;
    if (AImageReader_acquireLatestImage(reader, &image) != AMEDIA_OK || !image) return;
    long long zero = 0;
    atomic_compare_exchange_strong(&sink->first_ns, &zero, now_ns());
    uint8_t *pixels;
    int length, stride;
    if (!AImage_getPlaneData(image, 0, &pixels, &length) &&
        !AImage_getPlaneRowStride(image, 0, &stride) && stride > 0 &&
        length >= 180LL * stride + 1284) {
        const uint8_t *p = pixels + 180 * stride + 1280;
        // Accept both gamma-encoded and linear outputs. A repeated or
        // all-black buffer cannot satisfy both colors.
        if (p[1] > 20 && p[2] > 100)
            atomic_fetch_or(&sink->colors, p[0] < 140 ? 1u : 2u);
    }
    AImage_delete(image);
    atomic_fetch_add(&sink->received, 1);
}
static int open_sink(Sink *sink) {
    AImageReader_ImageListener listener = { sink, consume };
    if (AImageReader_new(640, 360, AIMAGE_FORMAT_RGBA_8888, 4, &sink->reader) != AMEDIA_OK ||
        AImageReader_setImageListener(sink->reader, &listener) != AMEDIA_OK ||
        AImageReader_getWindow(sink->reader, &sink->window) != AMEDIA_OK) return -1;
    vigil_surface(sink->window);
    return 0;
}
static int wait_output(Sink *sink) {
    for (int i = 0; i < 450; ++i) {
        if (atomic_load(&sink->received) >= 10) return 0;
        usleep(10000);
    }
    dprintf(result_fd, "ERR output stalled frames=%llu consumer=%u\n",
        (unsigned long long)vigil_frames(), atomic_load(&sink->received));
    return -1;
}
int main(int argc, char **argv) {
    if (argc != 4) return 9;
    result_fd = dup(2);
    if (open_sink(&sinks[0]) < 0) return 10;
    VigilStart s = { .exe = argv[1], .root = argv[2], .tmp = argv[3],
        .options = "VIGIL_SCREEN=640x360" };
    if (vigil_start(&s)) return 11;
    if (wait_output(&sinks[0])) return 12;
    float ms[256];
    unsigned bad = 0;
    for (int c = 0; c < CYCLES; c++) {
        vigil_gaps(ms, 256);
        vigil_background(true);
        vigil_surface(NULL);
        vigil_surface(NULL);
        usleep(30000);
        uint64_t before = vigil_frames();
        usleep(180000);
        uint64_t after = vigil_frames();
        long long start = now_ns();
        if (open_sink(&sinks[c+1]) < 0) _exit(13);
        vigil_background(false);
        if (wait_output(&sinks[c+1])) _exit(14);
        int n = vigil_gaps(ms, 256);
        float worst = 0;
        for (int j = 0; j < n; ++j) if (ms[j] > worst) worst = ms[j];
        unsigned got = atomic_load(&sinks[c+1].received);
        dprintf(result_fd, "QA cycle=%d at=%llu hidden_frames=%llu delivered=%u total=%llu intervals=%d max_ms=%.1f\n",
            c+1, (unsigned long long)before, (unsigned long long)(after - before), got,
            (unsigned long long)vigil_frames(), n, worst);
        unsigned colors = atomic_load(&sinks[c+1].colors);
        double first_ms = (atomic_load(&sinks[c+1].first_ns) - start) / 1e6;
        dprintf(result_fd, "QA output=%d colors=%u first_ms=%.1f\n", c+1, colors, first_ms);
        if (after != before || !n || worst >= 180 || got < 10 || colors != 3 || first_ms < 0) bad++;
        AImageReader_delete(sinks[c].reader);
    }
    dprintf(result_fd, "QA cycles=%u errors=%u\n", CYCLES, bad);
    if (bad) _exit(15);
    char done[2048];
    int len = snprintf(done, sizeof(done), "%s/done.txt", s.root);
    if (len < 0 || (size_t)len >= sizeof(done)) return 16;
    FILE *f = fopen(done, "w");
    if (!f) return 17;
    fclose(f);
    sleep(4); // normal guest exit terminates this process
    return 18;
}
