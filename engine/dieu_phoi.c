// Nhịp khung: sổ khung và nhạc trưởng của ../core/nhip.c nối vào engine. Bản khung: mới chỉ đếm.
#include "toi_uu.h"

static _Atomic u64 frames, submits, wait_ns, busy_ns;
void frame_present(void) { atomic_fetch_add(&frames, 1); }
void frame_wait_gpu(u64 ns) { atomic_fetch_add(&wait_ns, ns); }
void frame_gpu_busy(u64 ns) { atomic_fetch_add(&busy_ns, ns); }
void frame_submit(void) { atomic_fetch_add(&submits, 1); }
int frame_depth(int wanted) { return wanted + opt_on(OPT_SYNC_BUFFER); }
i64 frame_next_time(i64 now, i64 period) { (void)period; return now; }
