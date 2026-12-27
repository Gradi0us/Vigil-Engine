/* Private, opt-in, process-local buffered device. No executable driver input. */
#define LAB_ECHO  0x22e100u
#define LAB_HOLD  0x22e108u
#define LAB_POP   0x22e10cu
#define LAB_COUNT 0x22e110u
typedef struct { u64 ov; u32 tid; bool skip_port; void *event_ref; } LabWait;
typedef struct {
    pthread_mutex_t mu;
    unsigned count, head;
    LabWait pending[32];
} LabQueue;
/* Under mu, after lab_can_hold. FIFO release never shifts other requests. */
static void lab_push(LabQueue *q, LabWait request) {
    q->pending[(q->head+q->count)&31u]=request;
    q->count++;
}

static u32 lab_buffer(const void *in, u32 n, void *out, u32 cap, u32 *got) {
    if (!n || !in || n>4096 || cap>4096) return 87;
    if (cap<n) return 122;
    if (!out) return 87;
    memmove(out,in,n);
    *got=n;
    return 0;
}
/* Under mu. Detach before publishing completion, so cancel and release cannot both win. */
static unsigned lab_take(LabQueue *q, u64 ov, u32 tid, bool first, LabWait *done) {
    if (first && !ov && !tid && q->count) {
        done[0]=q->pending[q->head];
        q->head=(q->head+1)&31u;
        q->count--;
        return 1;
    }
    unsigned keep=0,n=0;
    for (unsigned i=0;i<q->count;i++) {
        LabWait r=q->pending[(q->head+i)&31u];
        if ((!first || !n) && (!ov || r.ov==ov) && (!tid || r.tid==tid)) done[n++]=r;
        else {
            if (keep!=i) q->pending[(q->head+keep)&31u]=r;
            keep++;
        }
    }
    q->count=keep;
    return n;
}
static u32 lab_can_hold(LabQueue *q, u64 ov) {
    if (!ov) return 87;
    for (unsigned i=0;i<q->count;i++) if (q->pending[(q->head+i)&31u].ov==ov) return 87;
    return q->count>=32 ? 1816 : 0;
}
