#pragma once
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdatomic.h>
#include <unistd.h>

// Count a 16x9 grid. No image data, paths or pointer values leave the process.
static inline void frame_probe(const char *stage, unsigned win, const void *pixels,
                               int w, int h, int pitch, _Atomic unsigned *counter) {
    static _Atomic int enabled;
    int state = atomic_load_explicit(&enabled,memory_order_relaxed);
    if (!state) {
        const char *e = getenv("VIGIL_HISTORY");
        state = e && e[0]=='1' && !e[1] ? 1 : -1;
        atomic_store_explicit(&enabled,state,memory_order_relaxed);
    }
    if (state < 0 || !pixels || w < 16 || h < 9 || atomic_load(counter)>=512) return;
    unsigned seq = atomic_fetch_add_explicit(counter,1,memory_order_relaxed)+1;
    if (seq>12 && (seq & (seq-1))) return;
    unsigned lit=0,alpha=0,diff=0,first=0;
    for (int y=0;y<9;y++) {
        const uint32_t *row=(const uint32_t *)((const char *)pixels+(intptr_t)((2*y+1)*h/18)*pitch);
        for (int x=0;x<16;x++) {
            uint32_t p=row[(2*x+1)*w/32];
            if (!x && !y) first=p;
            lit+=(p&0xffffff)!=0;
            alpha+=(p>>24)!=0;
            diff+=((p^first)&0xffffff)!=0;
        }
    }
    fprintf(stderr,"[R1817] pid=%d stage=%s win=%u seq=%u size=%dx%d lit=%u alpha=%u diff=%u\n",
            (int)getpid(),stage,win,seq,w,h,lit,alpha,diff);
}
#define FRAME_PROBE(stage,win,p,w,h,pitch) do { static _Atomic unsigned samples; \
    frame_probe(stage,win,p,w,h,pitch,&samples); } while (0)
