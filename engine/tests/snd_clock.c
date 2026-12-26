// Từ engine: gcc -std=gnu11 -O2 -Wall -Wextra -I. -I../core tests/snd_clock.c bo_nho.c toi_uu.c dieu_phoi.c ../core/nhip.c -pthread -lm -o snd_clock
#include <assert.h>
#include <time.h>
static unsigned long long ticks;
static int fake_time(clockid_t id, struct timespec *t) {
    assert(id == CLOCK_MONOTONIC);
    t->tv_sec = ticks / 1000000000;
    t->tv_nsec = ticks % 1000000000;
    return 0;
}
static int fake_sleep(clockid_t, int, const struct timespec *, struct timespec *);
#define clock_nanosleep fake_sleep
#define clock_gettime fake_time
#define SND_CLOCK_TEST
#include "../snd.c"
#undef clock_gettime
#undef clock_nanosleep

bool wow_on = false; char vg_root[1024];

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

static Opening opening;
static u64 done_at, ready_at;
static SndVoice *probe_voice;
static int fake_sleep(clockid_t id, int flags, const struct timespec *t, struct timespec *rem) {
    assert(id == CLOCK_MONOTONIC && flags == TIMER_ABSTIME && !rem);
    ticks = (u64)t->tv_sec * 1000000000 + t->tv_nsec;
    assert(ticks <= 5000000001ull);
    assert(fabs(snd_pos(probe_voice) - (ticks - 1) * 1e-9 * SND_RATE) < 1);
    if (ticks >= done_at) atomic_store(&opening.done, true);
    if (ticks >= ready_at) atomic_store(&opening.ready, true);
    return 0;
}

static void slow_open(int done_ms, int ready_ms, int expected_ms) {
    u64 sent = 0;
    ticks = 1;
    done_at = ticks + done_ms * 1000000ull;
    ready_at = ticks + ready_ms * 1000000ull;
    atomic_store(&opening.done, false);
    atomic_store(&opening.ready, false);
    ring_reset();
    atomic_store(&dev_latency, 0);
    probe_voice = snd_open(fill, &sent, SND_RATE, 2);
    assert(probe_voice);
    atomic_store(&probe_voice->on, true);
    u64 next = run_clock(&opening, 0);
    assert(next == ticks && ticks == 1 + expected_ms * 1000000ull);
    assert(sent == (u64)expected_ms * 48 && !ring_pending());
    if (atomic_load(&opening.ready)) {
        float out[2 * SND_BLOCK];
        const u64 silent = sent;
        for (int i = 0; i < 40; i++) {
            ticks = next;
            double before = snd_pos(probe_voice);
            next += ring_tick();
            double after = snd_pos(probe_voice);
            assert(after >= before && after - before <= SND_BLOCK * .02 + 1);
            ring_read(out, SND_BLOCK);
            assert(out[0] == (float)(silent + i * SND_BLOCK + 1) / 16777216);
            assert(sent == silent + (i + 1) * SND_BLOCK);
        }
    }
    printf("open=%d callback=%d silent=%d ms total=%llu frames\n",
           done_ms, ready_ms, expected_ms, (unsigned long long)sent);
    atomic_store(&probe_voice->on, false);
    snd_close(probe_voice);
}

static void latency_jump(int ms) {
    u64 sent = 0;
    ticks = 1;
    done_at = ready_at = ticks + 210000000;
    atomic_store(&opening.done, false);
    atomic_store(&opening.ready, false);
    ring_reset();
    atomic_store(&dev_latency, 0);
    probe_voice = snd_open(fill, &sent, SND_RATE, 2);
    assert(probe_voice);
    atomic_store(&probe_voice->on, true);
    u64 next = run_clock(&opening, 0);
    double last = snd_pos(probe_voice);
    assert(next == 210000001 && fabs(last - 210 * 48) < 1);
    for (int phase = 0; phase < 2; phase++) {
        int delay = phase ? 0 : ms * 48;
        atomic_store(&dev_latency, delay);
        assert(snd_latency_frames() == SND_BLOCK + delay);
        for (int i = 0; i < 1010; i++) {
            float out[2 * SND_BLOCK];
            u64 period = ring_tick(), start = next;
            next += period;
            ring_read(out, SND_BLOCK);
            for (int part = 1; part <= 10; part++) {
                ticks = start + period * part / 10;
                double pos = snd_pos(probe_voice);
                assert(pos - last >= 46.79 && pos - last <= 49.21);
                u64 lead = snd_write_lead(12000, SND_RATE, sent - (u64)pos);
                assert(lead > 0 && lead <= 80 * 48);
                last = pos;
            }
        }
        assert(fabs(last - ((double)sent - delay)) < 1);
    }
    atomic_store(&probe_voice->on, false);
    snd_close(probe_voice);
}

static void warm_start(void) {
    u64 sent = 0;
    ticks = 1;
    atomic_store(&dev_latency, 250 * 48);
    SndVoice *v = snd_open(fill, &sent, SND_RATE, 2);
    assert(v);
    atomic_store(&v->on, true);
    for (int i = 0; i < 70; i++) {
        float out[2 * SND_BLOCK];
        mix_block(out, SND_BLOCK, 10000000);
        ticks += 10000000;
        double ms = snd_pos(v) / 48;
        if (i == 38) assert(fabs(ms * 88.2 - 35280) <= 1800); // đầu khối cuối của waveOut
        if (i == 59) assert(fabs(ms - 600) <= 45);
        if (i == 69) assert(fabs(ms - 700) <= 25);
    }
    assert(snd_write_lead(2, 44100, 11025) == 1);
    atomic_store(&v->on, false);
    snd_close(v);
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
    if (opt_on(OPT_MEM_DYNAMIC)) {
        SndRs rs;
        assert(snd_rs_init(&rs, 2));
        snd_rs_step(&rs, 8);
        SndKernel *kernel = atomic_load(&rs.kernel);
        int half = kernel->half;
        float c = kernel->c[half];
        filter_shrink(3);
        assert(atomic_load(&rs.kernel) == kernel && kernel->c[half] == c);
        snd_rs_free(&rs);
        filter_shrink(3);
        assert(!ram_zones[Z_SOUND].held && !atomic_load(&kernels[0]));
        assert(snd_rs_init(&rs, 2));
        snd_rs_step(&rs, 8);
        assert(atomic_load(&rs.kernel)->c[half] == c);
        snd_rs_free(&rs);
    }
    slow_open(210, 210, 210);
    slow_open(215, 80, 220);
    slow_open(80, 215, 220);
    slow_open(3200, 3200, 3200);
    slow_open(210, 9999, 1210);
    latency_jump(144);
    latency_jump(250);
    warm_start();
    stalled();
    for (int i = -1; i <= 1; i++) {
        simulate(1536, 1 + .005*i, true);
        simulate(192, 1 + .005*i, true);
        simulate(SND_BLOCK, 1 + .005*i, false);
    }
    return 0;
}
