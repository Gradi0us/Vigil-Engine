// Chỉ lưu bản BC gốc dùng cho chép và đọc lại.
static pthread_t back_thread;
static bool back_started, back_busy;
static u64 back_bytes;

static void *back_run(void *unused) {
    (void)unused;
    u64 n = back_bytes;
    void *map = back_file(NULL, n);
    pthread_mutex_lock(&file_mu);
    if (backing && map != MAP_FAILED) {
        back_install(backing, map, n);
        opt_count(OPT_MEM_BC_BACK, n);
    } else {
        if (map != MAP_FAILED) munmap(map, n);
        if (backing) {
            backing->retired = back_time();
            atomic_fetch_add(&file_fail, 1);
        }
    }
    backing = NULL;
    back_busy = false;
    pthread_mutex_unlock(&file_mu);
    return NULL;
}
static void back_stop(void) {
    pthread_mutex_lock(&file_mu);
    backing = NULL;
    bool join = back_started;
    back_started = false;
    pthread_mutex_unlock(&file_mu);
    if (join) pthread_join(back_thread, NULL);
}
void bc_pressure(bool high) {
    if (opt_on(OPT_VRAM_STREAM)) return;
    if (!atomic_load(&file_active) || pthread_mutex_trylock(&file_mu)) return;
    if (!high) backing = NULL;
    if (!high || back_busy) { pthread_mutex_unlock(&file_mu); return; }
    if (back_started) {
        pthread_join(back_thread, NULL);
        back_started = false;
    }
    u64 now = back_time(), largest = 0;
    pthread_rwlock_rdlock(&soft_mu);
    for (size_t i = 0; i < sizeof soft / sizeof *soft; i++) {
        for (Soft *s = soft[i]; s; s = s->next) {
            if (!s->spill || !s->raw_ok || !vram_idle(now, s->retired, s->pins)) continue;
            u64 n = s->one * s->layers;
            if (n > largest && n <= file_limit - file_written) {
                backing = s;
                largest = n;
            }
        }
    }
    pthread_rwlock_unlock(&soft_mu);
    if (backing && back_ready(backing)) {
        back_bytes = largest;
        if (!pthread_create(&back_thread, NULL, back_run, NULL)) back_started = back_busy = true;
    }
    if (!back_busy) backing = NULL;
    pthread_mutex_unlock(&file_mu);
}
