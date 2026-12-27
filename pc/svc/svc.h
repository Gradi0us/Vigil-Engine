#ifndef VIGIL_SVC_H
#define VIGIL_SVC_H
#include <stdint.h>
#include <stddef.h>
// Mỗi bit j của hàng i chỉ i cần j. Chỉ đọc thứ tự khi trả về 0.
// phase 0 gọi trực tiếp, 1 tự chạy, 2 tự chạy trễ.
// failure trả số lỗi ở 32 bit cao và số thứ tự hành động (từ 1) ở phần thấp.
// trigger so khớp loại và khóa sự kiện, filter=0 nhận mọi khóa.
#ifdef VIGIL_SVC_RUST
uint32_t vsvc_plan(const uint64_t (*)[4],uint32_t,uint16_t *,uint32_t);
uint32_t vsvc_transition(uint32_t,uint32_t);
uint32_t vsvc_start(uint32_t,uint32_t,uint32_t);
uint32_t vsvc_notify(uint32_t,uint32_t,uint32_t);
uint64_t vsvc_failure(uint32_t,uint64_t,uint32_t,uint32_t);
uint32_t vsvc_trigger(uint32_t,uint32_t,uint32_t,uint64_t,uint64_t,uint32_t,uint32_t);
#else
static inline uint32_t vsvc_plan(const uint64_t (*rows)[4],uint32_t n,uint16_t *out,uint32_t cap) {
    uintptr_t a=(uintptr_t)rows,b=(uintptr_t)out;
    if (!n || n>256 || cap<n || !a || !b || a%8 || b%2 ||
        a>UINTPTR_MAX-32*n || b>UINTPTR_MAX-2*n || (a<b+2*n && b<a+32*n)) return 87;
    uint8_t mark[256]={0};
    uint16_t path[256],next[256];
    unsigned used=0;
    for (unsigned root=0;root<n;root++) {
        if (mark[root]) continue;
        unsigned depth=1;
        path[0]=(uint16_t)root; next[0]=0; mark[root]=1;
        while (depth) {
            unsigned k=depth-1,v=path[k],i=next[k];
            while (i<256 && !(rows[v][i/64] & (UINT64_C(1)<<(i%64)))) i++;
            if (i==256) { mark[v]=2; out[used++]=(uint16_t)v; depth--; continue; }
            if (i>=n) return 1075;
            if (mark[i]==1) return 1059;
            next[k]=(uint16_t)(i+1);
            if (!mark[i]) { mark[i]=1; path[depth]=(uint16_t)i; next[depth++]=0; }
        }
    }
    return 0;
}
static inline uint32_t vsvc_transition(uint32_t old,uint32_t state) {
    static const unsigned allow[]={0,6,0x16,10,0xda,0xba,0xda,0xba};
    return old<=7 && state<=7 && (allow[old]&(1u<<state)) ? 0 : 13;
}
static inline uint32_t vsvc_start(uint32_t mode,uint32_t delayed,uint32_t phase) {
    if (mode>4 || phase>2) return 87;
    if (mode==4) return 1058;
    return !phase || (mode==2 && phase==1u+!!delayed) ? 0 : 1062;
}
static inline uint32_t vsvc_notify(uint32_t state,uint32_t mask,uint32_t deleted) {
    return mask & ((state && state<=7 ? 1u<<(state-1) : 0) | (deleted ? 512u : 0));
}
static inline uint64_t vsvc_failure(uint32_t prev,uint64_t elapsed,uint32_t reset,uint32_t count) {
    if (!count || count>1024) return 0;
    uint32_t times=reset!=UINT32_MAX && elapsed>=1000ull*reset ? 1 : prev+(prev!=UINT32_MAX);
    return ((uint64_t)times<<32) | (times<count ? times : count);
}
static inline uint32_t vsvc_trigger(uint32_t kind,uint32_t action,uint32_t event,uint64_t filter,
                                    uint64_t value,uint32_t state,uint32_t mode) {
    if (!kind || kind!=event || (filter && filter!=value)) return 0;
    if (action==1 && state==1 && !vsvc_start(mode,0,0)) return 1;
    return action==2 && (state==4 || state==7) ? 2 : 0;
}
#endif
#endif

