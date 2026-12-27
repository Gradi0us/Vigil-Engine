// Chỉ ghép vào jit.c. Không mang con trỏ Module, Block hoặc Cpu qua lần nhả mu.
enum { CPU_AHEAD_DEPTH = 3, CPU_AHEAD_LIMIT = 256, CPU_AHEAD_QUEUE = 32 };
typedef struct {
    u64 base, size, generation;
    unsigned n;
    u64 target[CPU_AHEAD_LIMIT];
    u8 depth[CPU_AHEAD_LIMIT];
} AheadBatch;
static AheadBatch ahead_seed, *ahead_work, ahead_queue[CPU_AHEAD_QUEUE];
static unsigned ahead_depth, ahead_head, ahead_count;
static pthread_mutex_t ahead_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t ahead_ready = PTHREAD_COND_INITIALIZER;
static void ahead_begin(u64 rip) {
    if (ahead_work) return;
    Module *m = module_at(rip);
    ahead_depth = ahead_seed.n = 0;
    ahead_seed.size = m && !m->builtin ? m->size : 0;
    ahead_seed.base = m ? m->base : 0;
    ahead_seed.generation = atomic_load(&gen);
}
static void ahead_edge(u64 rip) {
    AheadBatch *b = ahead_work ? ahead_work : &ahead_seed;
    if (ahead_depth >= CPU_AHEAD_DEPTH || b->n == CPU_AHEAD_LIMIT ||
        rip - b->base >= b->size || find(rip)) return;
    for (unsigned i = 0; i < b->n; i++) if (b->target[i] == rip) return;
    b->target[b->n] = rip;
    b->depth[b->n++] = ahead_depth + 1;
}
static void ahead_send(void) {
    if (!ahead_seed.n || pthread_mutex_trylock(&ahead_mu)) return;
    if (ahead_count < CPU_AHEAD_QUEUE) {
        ahead_queue[(ahead_head + ahead_count++) % CPU_AHEAD_QUEUE] = ahead_seed;
        pthread_cond_signal(&ahead_ready);
    }
    pthread_mutex_unlock(&ahead_mu);
}
static void ahead_receive(AheadBatch *b) {
    pthread_mutex_lock(&ahead_mu);
    while (!ahead_count) pthread_cond_wait(&ahead_ready, &ahead_mu);
    *b = ahead_queue[ahead_head];
    ahead_head = (ahead_head + 1) % CPU_AHEAD_QUEUE;
    ahead_count--;
    pthread_mutex_unlock(&ahead_mu);
}
