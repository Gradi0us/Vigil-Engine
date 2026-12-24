// Từ engine: gcc -std=gnu11 -O2 -Wall -Wextra tests/snd_clock.c -pthread -lm -o snd_clock
#include <assert.h>
#include <time.h>
static unsigned long long ticks;
static int fake_time(clockid_t id, struct timespec *t) {
    assert(id == CLOCK_MONOTONIC);
    t->tv_sec = ticks / 1000000000;
    t->tv_nsec = ticks % 1000000000;
    return 0;
}
#define clock_gettime fake_time
#define SND_CLOCK_TEST
#include "../snd.c"
#undef clock_gettime

bool wow_on = false;

static int fill(void *who, float *out, int n, int rate, int ch) {
    u64 *serial = who;
    assert(rate == SND_RATE && ch == 2 && n == SND_BLOCK);
    for (int i = 0; i < n; i++) {
        float x = (float)++*serial / 16777216;
        out[2*i] = x;
        out[2*i+1] = -x;
    }
    return n;
}

static void simulate(int n, double speed, bool pause) {
    u64 sent = 0, received = 0;
    SndVoice *v = snd_open(fill, &sent, SND_RATE, 2);
    assert(v);
    atomic_store(&v->on, true); // tự chạy đồng hồ, không tạo luồng thiết bị
    ring_reset();
    atomic_store(&dev_latency, 0);
    const u64 interval = (u64)(1e9 * n / (SND_RATE * speed) + .5);
    u64 reader = 1, writer = 1, probe = 1, last = 1;
    double prev = 0;
    int misses = 0, max_pending = 0;
    while (probe <= 180000000000ull) {
        if (reader <= writer && reader <= probe) {
            float out[2 * 1536];
            ticks = last = reader;
            const u64 before = snd_underruns(NULL);
            ring_read(out, n);
            int count = 0;
            while (count < n && out[2*count] != 0) {
                float x = (float)++received / 16777216;
                assert(out[2*count] == x && out[2*count+1] == -x);
                count++;
            }
            for (int i = 2*count; i < 2*n; i++) assert(out[i] == 0);
            assert(snd_underruns(NULL) == before + (count < n));
            if (count < n) { misses++; assert(ticks < 5000000000ull); }
            reader += pause && reader == 1 ? 70000000 : interval;
        } else if (writer <= probe) {
            ticks = writer;
            const int pending = ring_pending();
            const int hardware = 3500 + n - (int)((ticks - last) * 1e-9 * SND_RATE * speed);
            ring_latency(hardware, pending);
            const u64 period = ring_tick();
            assert(period >= 9800000 && period <= 10200000);
            assert(ring_pending() == pending + SND_BLOCK);
            writer += period;
            if (ticks > 5000000000ull) {
                if (pending > max_pending) max_pending = pending;
                assert(pending <= n + SND_BLOCK);
                const int extra = snd_latency_frames() - SND_BLOCK - 3500;
                assert(extra >= n && extra <= n + SND_BLOCK);
            }
        } else {
            ticks = probe;
            double pos = snd_pos(v);
            assert(pos >= prev);
            if (ticks > 5000000000ull) {
                assert(fabs(pos - prev - 48 * speed) < 12);
                assert(fabs(pos - ((double)sent - snd_latency_frames())) <= SND_BLOCK + 12);
            }
            prev = pos;
            probe += 1000000;
        }
        assert(sent == received + ring_pending());
    }
    printf("%d x %.3f: %d hụt lúc mở, tối đa %d khung trước khi trộn\n", n, speed, misses, max_pending);
    atomic_store(&v->on, false);
    snd_close(v);
}

static void stalled(void) {
    ring_reset();
    for (int i = 0; i < RING_FRAMES / SND_BLOCK; i++) ring_tick();
    assert(ring_pending() == RING_FRAMES);
    const u64 blocks = atomic_load(&st_blocks), misses = snd_underruns(NULL);
    float out[2 * (SND_BLOCK + 1)];
    ring_read(out, 1);
    ring_tick();
    assert(atomic_load(&st_blocks) == blocks);
    while (ring_pending() >= SND_BLOCK) ring_read(out, SND_BLOCK);
    memset(out, 1, sizeof out);
    ring_read(out, SND_BLOCK + 1);
    for (int i = 0; i < 2 * (SND_BLOCK + 1); i++) assert(out[i] == 0);
    assert(!ring_pending() && snd_underruns(NULL) == misses + 1);
}

int main(void) {
    stalled();
    for (int i = -1; i <= 1; i++) {
        simulate(1536, 1 + .005*i, true);
        simulate(192, 1 + .005*i, true);
        simulate(SND_BLOCK, 1 + .005*i, false);
    }
    return 0;
}
