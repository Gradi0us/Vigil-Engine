// \Device\Afd: hỏi trạng thái nhiều socket qua cổng hoàn thành (IOCTL_AFD_POLL). mio của Rust, wepoll, libuv dùng cách này thay cho select.
// Mỗi yêu cầu treo ở từng Sock; luồng epoll của engine gọi pump rồi afd_check. Ghép vào nt_net.c.

enum { AFD_RECV = 1, AFD_OOB = 2, AFD_SEND = 4, AFD_DISCONNECT = 8, AFD_ABORT = 0x10, AFD_LOCAL_CLOSE = 0x20, AFD_ACCEPT = 0x80, AFD_CONNECT_FAIL = 0x100, IOCTL_AFD_POLL = 0x12024, AFD_MAX = 256 };
typedef struct { u64 h; u32 events, status; } AfdEntry;
typedef struct { i64 timeout; u32 n, exclusive; AfdEntry e[]; } AfdInfo;
typedef struct AfdReq { // một yêu cầu. refs: số Sock đang treo cộng người giữ khác
    _Atomic int refs; _Atomic bool done; bool ready; // done chọn người ghi, ready dưới afd_mu báo đã ghi xong
    DevIo q; bool quiet; Obj *owner, *port; u64 key; // owner: handle mà yêu cầu gửi tới, để hủy
    unsigned trace_id, trace_req;
    pthread_cond_t wake; bool waitable; i64 until;
    AfdInfo *out; u32 status, bytes;
    struct AfdReq *next;
} AfdReq;
struct AfdNode { struct AfdNode *next; AfdReq *r; u64 h; u32 want; };
static pthread_mutex_t afd_mu = PTHREAD_MUTEX_INITIALIZER; // cho người gọi kiểu chặn
static AfdReq *afd_all; // đang chờ, để hủy theo handle

static void afd_put(AfdReq *r) { if (atomic_fetch_sub(&r->refs, 1) == 1) { if (r->waitable) pthread_cond_destroy(&r->wake); obj_put(r->port); obj_put(r->owner); obj_put(r->q.thread); free(r); } }
static bool afd_finish(AfdReq *r, u32 status, u64 h, u32 events) { // đúng một người thắng. events 0: không có socket nào sẵn sàng
    if (atomic_exchange(&r->done, true)) return false;
    pthread_mutex_lock(&afd_mu); for (AfdReq **p = &afd_all; *p; p = &(*p)->next) if (*p == r) { *p = r->next; break; } pthread_mutex_unlock(&afd_mu);
    u32 n = events != 0; r->status = status; r->bytes = status >> 30 == 3 ? 0 : 16 + n * (u32)sizeof(AfdEntry);
    if (r->bytes) { r->out->n = n; if (n) r->out->e[0] = (AfdEntry){ h, events, 0 }; }
    if (r->q.iosb) {
        u64 *io = (u64 *)r->q.iosb; io[1] = r->bytes; __atomic_store_n(&io[0], status, __ATOMIC_RELEASE);
        if (r->q.event & ~1ull) signal_handle(r->q.event & ~1ull);
        if (r->q.apc && r->q.thread) thread_queue_apc(r->q.thread, r->q.apc, 3, (u64[]){ r->q.ctx, r->q.iosb, 0 });
        else if (r->port && r->q.ctx && !r->quiet) port_complete(r->port, r->key, r->q.ctx, r->bytes, status);
    }
    if (r->trace_req) net_async(r->trace_id, r->trace_req, status == 0x102 ? "afd_timeout" :
            status == 0xC0000120u ? "afd_cancel" : status ? "afd_error" : "afd_ready", status ? status : events);
    pthread_mutex_lock(&afd_mu); r->ready = true; if (r->waitable) pthread_cond_signal(&r->wake); pthread_mutex_unlock(&afd_mu);
    return true;
}
static u32 afd_state(Sock *s) { // đang giữ s->mu: các sự kiện AFD đang đúng lúc này
    if (atomic_load(&s->closed)) return AFD_LOCAL_CLOSE;
    if (s->connecting) { int e = connect_poll(s); if (e == AGAIN) return 0; if (e) { atomic_store(&s->so_err, (u32)e); return AFD_CONNECT_FAIL; } }
    if (s->failed) return AFD_CONNECT_FAIL;
    if (atomic_load(&s->tcp_reset)) return AFD_ABORT;
    if (idle(s)) return 0;
    struct pollfd p = { s->fd, POLLIN | POLLOUT | POLLPRI | POLLRDHUP, 0 }; u32 r = 0;
    if (poll(&p, 1, 0) <= 0) return 0;
    if (s->listening) return p.revents & POLLIN ? AFD_ACCEPT : 0;
    if (s->type != SOCK_STREAM) return (p.revents & (POLLIN | POLLERR) ? AFD_RECV : 0) | (p.revents & POLLOUT ? AFD_SEND : 0);
    if (p.revents & POLLPRI) r |= AFD_OOB;
    if (p.revents & (POLLIN | POLLHUP | POLLERR | POLLRDHUP)) {
        char b; ssize_t k = recv(s->fd, &b, 1, MSG_PEEK | MSG_DONTWAIT);
        if (k > 0) r |= AFD_RECV;
        else if (k < 0 && errno != EAGAIN && errno != EINTR) {
            if (!remember_reset(s, errno)) atomic_store(&s->so_err, wsa_error(errno));
            return r | AFD_ABORT;
        }
        if (!k || p.revents & POLLRDHUP) r |= AFD_DISCONNECT;
    }
    if (p.revents & POLLOUT && !(s->shut & 2)) r |= AFD_SEND;
    return r;
}
static void afd_check(Sock *s) { // đang giữ s->mu
    if (!s->polls) return;
    u32 now = afd_state(s);
    for (struct AfdNode **p = &s->polls, *k; (k = *p);) {
        u32 hit = now & (k->want | AFD_LOCAL_CLOSE); // đóng tại chỗ luôn được báo
        if (hit) afd_finish(k->r, 0, k->h, hit);
        if (atomic_load(&k->r->done)) { *p = k->next; afd_put(k->r); free(k); } else p = &k->next;
    }
}
static u32 afd_cancel(Obj *owner, u64 iosb) {
    u32 n = 0;
    for (;;) {
        AfdReq *r; pthread_mutex_lock(&afd_mu);
        for (r = afd_all; r && !(r->owner == owner && (!iosb || r->q.iosb == iosb)); r = r->next) { }
        if (r) { atomic_fetch_add(&r->refs, 1); for (AfdReq **p = &afd_all; *p; p = &(*p)->next) if (*p == r) { *p = r->next; break; } }
        pthread_mutex_unlock(&afd_mu);
        if (!r) return n;
        n += afd_finish(r, 0xC0000120u, 0, 0); afd_put(r); // nút còn ở Sock tự gỡ ở lượt afd_check sau
    }
}
// The old unconditional sleep pinned a detached thread and request until the full
// timeout even after cancellation. One waiter per request, no unrelated wakeups.
static void *afd_timer(void *p) {
    AfdReq *r = p;
    struct timespec d = {r->until / 1000000000, r->until % 1000000000};
    pthread_mutex_lock(&afd_mu);
    int err = 0;
    while (!r->ready && !err) err = pthread_cond_timedwait(&r->wake, &afd_mu, &d);
    pthread_mutex_unlock(&afd_mu);
    if (err) afd_finish(r, err == ETIMEDOUT ? 0x102 : 0xC000009Au, 0, 0);
    afd_put(r);
    return NULL;
}

static u32 afd_poll(Obj *owner, Obj *port, u64 key, const void *in, u32 nin, void *out, u32 nout, u64 *info, const DevIo *q) {
    const AfdInfo *a = in; *info = 0; extern struct Mod32 *wow_modules; if (wow_modules) return 0xC00000BBu; // chưa đổi bố cục cho chương trình 32 bit
    if (!a || !out || nin < 16 || nout < 16 || !a->n || a->n > AFD_MAX || nin < 16 + a->n * sizeof(AfdEntry) || nout < 16 + sizeof(AfdEntry)) return 0xC000000Du;
    i64 now = now_ns(), until = a->timeout == INT64_MAX ? -1 : a->timeout <= 0 ? now + (a->timeout > -(1ll << 53) ? -a->timeout * 100 : 1ll << 60) : now + 1; // âm: quãng thời gian. Dương: mốc giờ, coi như đã tới
    u32 n = a->n; AfdReq *r = calloc(1, sizeof *r); AfdEntry list[AFD_MAX]; Sock *socks[AFD_MAX]; bool sync = !q; memcpy(list, a->e, n * sizeof *list);
    if (!r) return 0xC000009Au;
    for (u32 i = 0; i < n; i++) if (!(socks[i] = (Sock *)handle_get(list[i].h, OBJ_SOCKET))) { while (i--) obj_put(&socks[i]->o); free(r); return 0xC0000008u; }
    atomic_init(&r->refs, 1); r->out = out; r->owner = obj_ref(owner);
    if (q) { r->q = *q; r->q.thread = NULL; r->quiet = q->event & 1 && !q->nt; if (port) r->port = obj_ref(port), r->key = key; }
    // Hỏi ngay trước đã: phần lớn lượt hỏi có câu trả lời liền
    u32 at = n, hit = 0;
    for (u32 i = 0; i < n && !hit; i++) { pthread_mutex_lock(&socks[i]->mu); hit = afd_state(socks[i]) & (list[i].events | AFD_LOCAL_CLOSE); pthread_mutex_unlock(&socks[i]->mu); if (hit) at = i; }
    if (n == 1 && socks[0]->trace_id && atomic_load(&async_lines) < 384) {
        r->trace_id = socks[0]->trace_id;
        r->trace_req = 1 + atomic_fetch_add(&async_seq, 1);
        net_async(r->trace_id, r->trace_req, "afd_submit", list[0].events);
    }
    if (hit || !a->timeout) {
        if (r->trace_req) net_async(r->trace_id, r->trace_req, hit ? "afd_immediate" : "afd_timeout", hit ? hit : 0x102);
        AfdInfo *o = out; o->n = hit != 0; if (hit) o->e[0] = (AfdEntry){ list[at].h, hit, 0 };
        *info = 16 + (hit != 0) * sizeof(AfdEntry); for (u32 i = 0; i < n; i++) obj_put(&socks[i]->o);
        afd_put(r); return hit ? 0 : 0x102;
    }
    r->until = until;
    if (sync || until >= 0) {
        pthread_condattr_t attr;
        if (!pthread_condattr_init(&attr)) {
            r->waitable = !pthread_condattr_setclock(&attr, CLOCK_MONOTONIC) && !pthread_cond_init(&r->wake, &attr);
            pthread_condattr_destroy(&attr);
        }
        if (!r->waitable) {
            for (u32 i = 0; i < n; i++) obj_put(&socks[i]->o);
            afd_put(r);
            return 0xC000009Au;
        }
    }
    if (q) r->q.thread = q->thread;
    pthread_mutex_lock(&afd_mu); r->next = afd_all; afd_all = r; pthread_mutex_unlock(&afd_mu);
    for (u32 i = 0; i < n; i++) {
        struct AfdNode *k = malloc(sizeof *k);
        if (!k) {
            afd_finish(r, 0xC000009Au, 0, 0);
            for (; i < n; i++) obj_put(&socks[i]->o);
            break;
        }
        *k = (struct AfdNode){ NULL, r, list[i].h, list[i].events }; atomic_fetch_add(&r->refs, 1);
        pthread_mutex_lock(&socks[i]->mu); k->next = socks[i]->polls; socks[i]->polls = k; watch(socks[i]); afd_check(socks[i]); pthread_mutex_unlock(&socks[i]->mu); // hỏi lại sau khi đã treo: không lọt sự kiện nào
        obj_put(&socks[i]->o);
    }
    if (sync) {
        struct timespec d; pthread_mutex_lock(&afd_mu);
        while (!r->ready) { // chờ từng nhịp để luồng còn dừng được khi tiến trình đóng
            if (until >= 0 && now_ns() >= until && !atomic_load(&r->done)) { pthread_mutex_unlock(&afd_mu); afd_finish(r, 0x102, 0, 0); pthread_mutex_lock(&afd_mu); continue; }
            i64 next = now_ns() + 20000000;
            if (until >= 0 && until < next && !atomic_load(&r->done)) next = until;
            d = (struct timespec){next / 1000000000, next % 1000000000};
            pthread_cond_timedwait(&r->wake, &afd_mu, &d);
        }
        pthread_mutex_unlock(&afd_mu);
        u32 st = r->status; *info = r->bytes; afd_put(r); return st;
    }
    if (until >= 0 && !atomic_load(&r->done)) {
        atomic_fetch_add(&r->refs, 1);
        pthread_t th;
        pthread_attr_t attr;
        int err = pthread_attr_init(&attr);
        if (!err) {
            err = pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
            if (!err) err = pthread_attr_setstacksize(&attr, 256 << 10);
            if (!err) err = pthread_create(&th, &attr, afd_timer, r);
            pthread_attr_destroy(&attr);
        }
        if (err) { afd_finish(r, 0xC000009Au, 0, 0); afd_put(r); }
    }
    afd_put(r); return 0x103;
}
u32 socket_ioctl(Obj *o, u32 code, const void *in, u32 nin, void *out, u32 nout, u64 *info, const DevIo *q) { // DeviceIoControl gửi thẳng vào một socket
    Sock *s = (Sock *)o; if (code != IOCTL_AFD_POLL) { log_api("AFD %08x trên socket: chưa có", code); return 0xC0000010u; }
    u32 st = afd_poll(o, s->port, s->key, in, nin, out, nout, info, q); if (!q || st == 0x103 || st >> 30 == 3) return st;
    u64 *io = (u64 *)q->iosb; io[1] = *info; __atomic_store_n(&io[0], st, __ATOMIC_RELEASE); if (q->event & ~1ull) signal_handle(q->event & ~1ull);
    if (q->apc && q->thread) thread_queue_apc(q->thread, q->apc, 3, (u64[]){ q->ctx, q->iosb, 0 }); else if (s->port && q->ctx && (q->nt || !(q->event & 1)) && !(s->notify & 1)) port_complete(s->port, s->key, q->ctx, (u32)*info, st);
    return st;
}
static u32 afd_io(File *f, int op, u32 code, u64 off, const void *in, u32 nin, void *out, u32 nout, u64 *info, const DevIo *q) {
    (void)off; if (op == DEV_IOCTL && code == IOCTL_AFD_POLL) return afd_poll(&f->o, (Obj *)f->port, f->key, in, nin, out, nout, info, q);
    if (op == DEV_IOCTL || op == DEV_FSCTL) log_api("AFD %08x: chưa có", code);
    return 0xC0000010u;
}
static int afd_cancel_file(File *f, u64 iosb) { return (int)afd_cancel(&f->o, iosb); }
u64 afd_open(void) { static const DevOps ops = { afd_io, afd_cancel_file, NULL }; Obj *o = dev_obj(&ops, NULL, 0x12019f, 2); u64 h = handle_new(o); if (!h) obj_put(o); return h; }
