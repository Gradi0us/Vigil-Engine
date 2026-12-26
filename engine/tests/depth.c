#include "../snd_depth.h"
#include <assert.h>
#include <stdio.h>
#include <time.h>

int main(void) {
    SoundDepth s = { .depth = 2 };
    assert(!sound_step(&s, 0, 480, 48000));
    assert(!sound_step(&s, 130, 480, 48000));
    assert(!sound_step(&s, 480, 480, 48000) && s.depth == 2);
    assert(sound_step(&s, 479, 480, 48000) && s.depth == 3);
    assert(!sound_step(&s, 0, 480, 48000) && s.depth == 3);
    for (int i = 0; i < 2; i++) {
        sound_step(&s, 480, 480, 48000);
        assert(sound_step(&s, 0, 480, 48000) && s.depth == 4);
    }
    for (unsigned d = 4; d > 2; d--) {
        for (int k = 0; k < 499; k++) sound_step(&s, 441, 441, 44100);
        assert(s.depth == d);
        sound_step(&s, 441, 441, 44100);
        assert(s.depth == d - 1);
    }
    clock_t start = clock();
    unsigned misses = 0;
    for (unsigned i = 1; i <= 10000000; i++)
        misses += sound_step(&s, i % 1000 ? 480 : 0, 480, 48000);
    assert(misses == 10000 && s.depth == 3);
    printf("depth OK, %u misses, %.3f ms\n", misses, 1000.0 * (clock() - start) / CLOCKS_PER_SEC);
    return 0;
}
