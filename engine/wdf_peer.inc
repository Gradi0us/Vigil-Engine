// Synchronous transfers between registered software devices in this
// framework instance. No kernel handles or host device paths are opened.
// The completion routine and the sender own separate references. In
// particular, a timeout must never leave a caller's stack pointer in an IRP.
enum { PEER_INVALID = 0xc000000d, PEER_TIMEOUT = 0xc00000b5 };
typedef struct { u8 *p; u32 n; } PeerBuffer;
struct PeerIo {
    PeerIo *next;
    Target *target;
    Device *device;
    FileObj *file;
    _Atomic unsigned refs;
    bool cancelling;
    u64 event[3];
    u64 irp;
    u32 status;
    u64 information;
    u8 *data;
};

static u32 peer_buffer(u64 desc, PeerBuffer *out) {
    *out = (PeerBuffer){0};
    if (!desc) return 0;
    u64 value = M(u64, desc, 8), length = M(u32, desc, 16);
    u8 *p;
    switch (M(u32, desc, 0)) {
    case 1: // WdfMemoryDescriptorTypeBuffer
        p = (void *)value;
        break;
    case 2: // Mapped software MDL only
        if (!value || length > M(u32, value, MDL_COUNT)) return PEER_INVALID;
        p = M(u8 *, value, MDL_VA);
        if (!p && length) return NOT_SUPPORTED;
        break;
    case 3: { // WdfMemoryDescriptorTypeHandle and optional WDFMEMORY_OFFSET
        if (!value) return PEER_INVALID;
        Memory *m = (Memory *)obj(value, O_MEMORY);
        u64 offsets = M(u64, desc, 16);
        u64 start = offsets ? M(u64, offsets, 0) : 0;
        if (m->o.dead || !m->p || start > m->size) return PEER_INVALID;
        length = offsets ? M(u64, offsets, 8) : 0;
        if (!length) length = m->size - start;
        if (length > m->size - start) return PEER_INVALID;
        p = (u8 *)m->p + start;
        break;
    }
    default: return PEER_INVALID;
    }
    if ((!p && length) || length > DRV_MAX) return PEER_INVALID;
    out->p = p;
    out->n = (u32)length;
    return 0;
}

static void peer_put(PeerIo *x) {
    if (atomic_fetch_sub(&x->refs, 1) != 1) return;
    if (x->irp) K(IoFreeIrp, x->irp);
    pool_free(x->data);
    if (x->file) obj_drop(&x->file->o);
    obj_drop(&x->target->o);
    Device *d = x->device;
    pthread_mutex_lock(&listmu);
    bool retire = !--d->inbound && d->retire;
    pthread_mutex_unlock(&listmu);
    free(x);
    if (retire) obj_finish_delete(&d->o);
}

static void peer_cancel(PeerIo *x) {
    // Hold an extra reference at the call site. IoCancelIrp may run
    // EvtRequestCancel and the entire completion chain synchronously.
    pthread_mutex_lock(&listmu);
    bool cancel = !x->cancelling;
    x->cancelling = true;
    pthread_mutex_unlock(&listmu);
    if (cancel) K(IoCancelIrp, x->irp);
}

static void target_quiesce(Target *t, bool cancel, bool wait) {
    for (;;) {
        pthread_mutex_lock(&listmu);
        PeerIo *x = t->pending;
        if (!wait) while (x && x->cancelling) x = x->next;
        if (x) atomic_fetch_add(&x->refs, 1);
        pthread_mutex_unlock(&listmu);
        if (!x) break;
        if (cancel) peer_cancel(x);
        if (wait) K(KeWaitForSingleObject, (u64)x->event, 0ull, 0ull, 0ull, 0ull);
        peer_put(x);
    }
}

static F(WdfPeerCompletion) {
    u64 irp = arg(c, 1);
    PeerIo *x = P(PeerIo, 2);
    x->status = M(u32, irp, IRP_STATUS);
    x->information = M(u64, irp, IRP_INFO);
    pthread_mutex_lock(&listmu);
    x->cancelling = true;
    PeerIo **link = &x->target->pending;
    while (*link && *link != x) link = &(*link)->next;
    if (*link == x) *link = x->next;
    pthread_mutex_unlock(&listmu);
    event_signal(x->event, 1);
    peer_put(x);
    return ST_MORE; // sender or final canceller releases the IRP
}

// The runtime has a bounded table of guest entry points. Reuse one trampoline
// for every transfer, including transfers from several dispatch threads.
static pthread_once_t peer_once = PTHREAD_ONCE_INIT;
static u64 peer_callback;
static void peer_init(void) {
    peer_callback = native_stub("wdf01000", "WdfPeerCompletion", f_WdfPeerCompletion);
}

static u32 peer_send(Cpu *c, unsigned major) {
    const bool ioctl = major == IRP_IOCTL || major == 15;
    Target *t = O(Target, 1, O_TARGET);
    u64 *bytes = P(u64, ioctl ? 7 : 6);
    if (bytes) *bytes = 0;
    if (kt.irql || arg(c, 2)) return NOT_SUPPORTED; // only framework-created synchronous requests
    u64 options = arg(c, ioctl ? 6 : 5);
    if (options && M(u32, options, 0) != 16) return 0xc0000004u;
    u32 flags = options ? M(u32, options, 4) : 0;
    if (flags & ~3u) return NOT_SUPPORTED;
    i64 timeout = (flags & 1) ? M(i64, options, 8) : 0;
    u32 code = ioctl ? U32(3) : 0;
    if (code & 3u) return NOT_SUPPORTED; // METHOD_BUFFERED
    PeerBuffer in, outbuf;
    u32 st = peer_buffer(ioctl ? arg(c, 4) : major == IRP_WRITE ? arg(c, 3) : 0, &in);
    if (st) return st;
    st = peer_buffer(ioctl ? arg(c, 5) : major == IRP_READ ? arg(c, 3) : 0, &outbuf);
    if (st) return st;
    u32 size = in.n > outbuf.n ? in.n : outbuf.n;
    PeerIo *x = calloc(1, sizeof *x);
    if (!x) return ST_NOMEM;
    event_init(x->event, T_EVENT, 0);
    atomic_init(&x->refs, 2);
    x->target = t;
    pthread_mutex_lock(&listmu);
    Device *d = !t->o.dead && target_state(t) == T_RUNNING ? local_device(t->wdm) : NULL;
    if (!d || (t->file && !(x->file = local_file(d, t->file)))) st = BAD_STATE;
    else if (!ioctl && !(M(u32, d->wdm, DEV_FLAGS) & 4)) st = NOT_SUPPORTED;
    else if (d->inbound >= 64) st = ST_NOMEM;
    if (!st) {
        x->device = d;
        d->inbound++;
        atomic_fetch_add(&t->o.refs, 1);
        if (x->file) atomic_fetch_add(&x->file->o.refs, 1);
    }
    pthread_mutex_unlock(&listmu);
    if (st) { free(x); return st; }

    u64 irp = x->irp = K(IoAllocateIrp, 1ull, 0ull);
    if (!irp || (size && !(x->data = pool(size)))) { st = ST_NOMEM; goto discard; }
    if (in.n) memcpy(x->data, in.p, in.n);
    if (size > in.n) memset(x->data + in.n, 0, size - in.n);
    M(u64, irp, IRP_SYS) = (u64)x->data;
    M(u64, irp, IRP_THREAD) = (u64)kt.thread;
    u8 *sl = M(u8 *, irp, IRP_CUR) - SL_SIZE;
    sl[0] = (u8)major;
    M(u64, sl, SL_FILE) = M(u64, irp, IRP_FILE) = x->file ? x->file->fo : 0;
    M(u32, sl, SL_PARAM) = ioctl ? outbuf.n : size;
    if (ioctl) {
        M(u32, sl, SL_PARAM + 8) = in.n;
        M(u32, sl, SL_PARAM + 16) = code;
    } else if (arg(c, 4)) M(u64, sl, SL_PARAM + 16) = *P(u64, 4);
    sl[SL_CONTROL] = 0xe0; // success, failure or cancellation
    M(u64, sl, SL_CTX) = (u64)x;
    pthread_once(&peer_once, peer_init);
    M(u64, sl, SL_DONE) = peer_callback;
    // Revalidate after allocation and publish before the first callback.
    pthread_mutex_lock(&listmu);
    if (target_state(t) != T_RUNNING || t->o.dead || t->wdm != d->wdm ||
        t->serial != d->serial || (x->file ? x->file->serial : 0) != t->file_serial) st = BAD_STATE;
    else { x->next = t->pending; t->pending = x; }
    pthread_mutex_unlock(&listmu);
    if (st) goto discard;
    K(IofCallDriver, d->wdm, irp);
    st = (u32)K(KeWaitForSingleObject, (u64)x->event, 0ull, 0ull, 0ull, (flags & 1) ? (u64)&timeout : 0ull);
    if (st) {
        peer_cancel(x);
        if (st == 0x102) st = PEER_TIMEOUT;
    } else {
        st = x->status;
        u32 cap = major == IRP_WRITE ? in.n : outbuf.n;
        if (st >> 30 != 3) {
            if (x->information > cap) st = 0xc0000004u;
            else {
                if (outbuf.n && x->information) memcpy(outbuf.p, x->data, x->information);
                if (bytes) *bytes = x->information;
            }
        }
    }
    peer_put(x);
    return st;
discard:
    // No completion callback was installed on a submitted request.
    atomic_store(&x->refs, 1);
    peer_put(x);
    return st;
}

F(WdfIoTargetSendReadSynchronously) { return peer_send(c, IRP_READ); }
F(WdfIoTargetSendWriteSynchronously) { return peer_send(c, IRP_WRITE); }
F(WdfIoTargetSendIoctlSynchronously) { return peer_send(c, IRP_IOCTL); }
F(WdfIoTargetSendInternalIoctlSynchronously) { return peer_send(c, 15); }
