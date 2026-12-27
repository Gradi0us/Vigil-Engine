// Mỗi luồng tự ghi. Chỉ khóa danh sách khi gia nhập, rời và chốt khung.
_Static_assert(sizeof(FlLocks) <= 64, "lock counters");
static pthread_mutex_t fl_list_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_once_t fl_once = PTHREAD_ONCE_INIT;
static pthread_key_t fl_key;
static int fl_key_error;
static FlLocks *fl_head;
static u64 fl_retired[FL_LOCKS];
_Thread_local FlLocks *fl_tls;
static _Thread_local FlLocks fl_fallback;
static void fl_retire(void *arg) {
    FlLocks *p = arg;
    pthread_mutex_lock(&fl_list_mu);
    for (FlLocks **q = &fl_head; *q; q = &(*q)->next)
        if (*q == p) { *q = p->next; break; }
    for (int i = 0; i < FL_LOCKS; i++) fl_retired[i] += atomic_load(&p->n[i]);
    pthread_mutex_unlock(&fl_list_mu);
    if (fl_tls == p) fl_tls = NULL;
    (free)(p);
}
static void fl_make_key(void) { fl_key_error = pthread_key_create(&fl_key, fl_retire); }
FlLocks *fl_register(void) {
    pthread_once(&fl_once, fl_make_key);
    // Android có thể dọn TLS trước hàm hủy khóa pthread.
    void *mem = NULL;
    if (fl_key_error || posix_memalign(&mem, 64, 64) || pthread_setspecific(fl_key, mem)) {
        (free)(mem);
        return fl_tls = &fl_fallback;
    }
    fl_tls = mem;
    *fl_tls = (FlLocks){0};
    pthread_mutex_lock(&fl_list_mu);
    fl_tls->next = fl_head;
    fl_head = fl_tls;
    pthread_mutex_unlock(&fl_list_mu);
    return fl_tls;
}
void fl_collect(u64 *v) {
    static u64 prev[FL_LOCKS];
    static _Thread_local u64 local[FL_LOCKS];
    FlLocks *me = fl_locks();
    pthread_mutex_lock(&fl_list_mu);
    for (int i = 0; i < FL_LOCKS; i++) {
        u64 sum = fl_retired[i], mine = atomic_load_explicit(&me->n[i], memory_order_relaxed);
        for (FlLocks *p = fl_head; p; p = p->next) sum += atomic_load_explicit(&p->n[i], memory_order_relaxed);
        u64 delta = mine - local[i];
        v[CPU_FRAMELOG_ENTER+i] = delta;
        v[CPU_FRAMELOG_ENTER_OTHER+i] = sum - prev[i] >= delta ? sum - prev[i] - delta : UINT64_MAX;
        prev[i] = sum;
        local[i] = mine;
    }
    pthread_mutex_unlock(&fl_list_mu);
}
