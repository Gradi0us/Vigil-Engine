// file_mu bảo vệ hàng đợi và các con trỏ tạm trong lô đến lúc cài ánh xạ.
static pthread_cond_t batch_cond = PTHREAD_COND_INITIALIZER;
static pthread_t batch_thread;
static bool batch_started, batch_exit;

typedef struct { Soft *owner; u64 offset, size; bool complete; } BcSlot;
static void *batch_run(void *unused) {
    (void)unused;
    long page = sysconf(_SC_PAGESIZE);
    pthread_mutex_lock(&file_mu);
    while (!batch_exit) {
        while (!batch_exit && !queue_first) pthread_cond_wait(&batch_cond, &file_mu);
        if (batch_exit) break;
        BcSlot slots[32];
        unsigned count = 0;
        u64 total = 0, extent = 0, room = back_limit() - file_written;
        while (queue_first && count < 32) {
            Soft *s = queue_first;
            u64 n = s->one * s->layers;
            if (count && (page <= 0 || total + n > (2ull << 20))) break;
            unqueue_bc(s);
            if (n > room - total || !back_ready(s)) continue;
            if (count) extent = (extent + page - 1) / page * page;
            BcSlot *b = &slots[count++];
            *b = (BcSlot){s, extent, n, false};
            s->ticket = &b->owner;
            total += n;
            extent += n;
        }
        pthread_mutex_unlock(&file_mu);
        int fd = count ? back_open(extent) : -1;
        for (unsigned i = 0; fd >= 0 && i < count; i++) {
            BcSlot *b = slots + i;
            pthread_mutex_lock(&file_mu);
            bool start = b->owner && !batch_exit;
            if (start) {
                backing = b->owner;
                backing->attempted = true;
            }
            pthread_mutex_unlock(&file_mu);
            if (!start) continue;
            if (lseek(fd, (off_t)b->offset, SEEK_SET) == (off_t)b->offset)
                b->complete = file_write(fd, NULL, b->size);
            pthread_mutex_lock(&file_mu);
            backing = NULL;
            pthread_mutex_unlock(&file_mu);
        }
        bool synced = fd >= 0 && !fdatasync(fd);
        for (unsigned i = 0; i < count; i++) {
            BcSlot *b = slots + i;
            void *map = synced && b->complete ?
                (mmap)(NULL, b->size, PROT_READ, MAP_SHARED, fd, b->offset) : MAP_FAILED;
            pthread_mutex_lock(&file_mu);
            Soft *s = b->owner;
            if (s) {
                s->ticket = NULL;
                if (map != MAP_FAILED) {
                    back_install(s, map, b->size);
                    opt_count(OPT_VRAM_STREAM, b->size);
                } else {
                    if (s->attempted) s->spill = false;
                    atomic_fetch_add(&file_fail, 1);
                }
            } else if (map != MAP_FAILED) munmap(map, b->size);
            pthread_mutex_unlock(&file_mu);
        }
        if (fd >= 0) close(fd);
        pthread_mutex_lock(&file_mu);
    }
    pthread_mutex_unlock(&file_mu);
    return NULL;
}
static void queue_bc(Soft *s) {
    if (s->attempted || s->link || s->ticket || s->pins || !s->raw_ok) return;
    if (!batch_started) {
        batch_exit = false;
        if (pthread_create(&batch_thread, NULL, batch_run, NULL)) {
            atomic_fetch_add(&file_fail, 1);
            return;
        }
        batch_started = true;
    }
    *queue_tail = s;
    s->link = queue_tail;
    queue_tail = &s->queued;
    pthread_cond_signal(&batch_cond);
}
static void batch_stop(void) {
    pthread_mutex_lock(&file_mu);
    batch_exit = true;
    backing = NULL;
    while (queue_first) unqueue_bc(queue_first);
    pthread_cond_signal(&batch_cond);
    pthread_mutex_unlock(&file_mu);
    if (batch_started) pthread_join(batch_thread, NULL);
    batch_started = false;
}
