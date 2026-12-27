#include "../nap.h"
#include <assert.h>
#include <string.h>

enum { N = 37, SIZE = 4096 };
static unsigned char src[N][SIZE], ref[N][SIZE], got[N][SIZE];

int main(void) {
    uint64_t cost[N];
    for (unsigned i = 0; i < N; i++) {
        cost[i] = i == 9 ? 3*LOAD_PIXELS : i%3 ? 65536 : 1048576;
        for (unsigned j = 0; j < SIZE; j++) src[i][j] = (unsigned char)(i*23+j*37);
        memcpy(ref[i],src[i],SIZE);
    }
    unsigned cursor = 0, frames = 0;
    while (cursor < N) {
        LoadBudget budget = {0};
        unsigned start = cursor, pixels = 0;
        // Nhiều lần Execute trong một khung cùng chia một hạn mức.
        while (cursor < N) {
            unsigned left = N-cursor, count = left < 3 ? left : 3;
            unsigned n = load_take(&budget,cost+cursor,count);
            for (unsigned j = 0; j < n; j++, cursor++) {
                memcpy(got[cursor],src[cursor],SIZE);
                pixels += (unsigned)cost[cursor];
            }
            if (n < count) break;
        }
        assert(cursor > start && cursor-start <= LOAD_LISTS);
        assert(pixels <= LOAD_PIXELS || cursor-start == 1);
        frames++;
    }
    assert(frames > 1 && !memcmp(ref,got,sizeof got));
    uint64_t mixed[] = {LOAD_PIXELS,0,0,1};
    LoadBudget b = {0};
    assert(load_take(&b,mixed,4) == 3);
    uint64_t tiny[] = {1,1,1,1,1};
    b = (LoadBudget){0};
    assert(load_take(&b,tiny,5) == LOAD_LISTS);
    assert(load_take(&b,tiny,1) == 0);
    b = (LoadBudget){0};
    uint64_t huge[] = {UINT64_MAX,1};
    assert(load_take(&b,huge,2) == 1 && b.pixels == LOAD_PIXELS);
    return 0;
}
