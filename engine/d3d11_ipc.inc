// NT shared, keyed DXGI textures. Only mapped by the engine. No guest virtual
// address or Vulkan handle is meaningful in another process.
static bool shared11_desc(u32 w, u32 h, u32 fmt, u32 bind) {
    return w && h && w <= 16384 && h <= 16384 && (u64)w*h <= 16777216 &&
        (fmt == 28 || fmt == 87) && !(bind & ~(u32)(B_RT | B_SRV | B_UAV));
}

static bool shared11_pixels(Res *r, Shared11 *s, bool upload) {
    Cx *x = r->o.dev->imm;
    if (!x) return false;
    draw_wait(x);
    u32 row, slice, pitch = r->w * 4;
    void *p;
    if (!gfx_map_tex(x->g, r->t, 0, 0, upload ? 3 : 0, false, &p, &row, &slice)) return false;
    bool ok = p && row >= pitch && (u64)row*r->h <= slice;
    if (ok) for (u32 i = 0; i < r->h; ++i) {
        u8 *a = (u8 *)p + (size_t)i * row, *b = s->pixels + (size_t)i * pitch;
        if (upload) memcpy(a, b, pitch); else memcpy(b, a, pitch);
    }
    gfx_unmap_tex(x->g, r->t, 0, 0);
    if (upload) gfx_flush(x->g);
    return ok;
}

static u32 shared11_export(Res *r, const u16 *name, u64 *out) {
    Keyed *k = r->key;
    size_t bytes = sizeof(Shared11) + (size_t)r->w*r->h*4;
    int fd = (int)syscall(SYS_memfd_create, "vigil-dxgi", 1u);
    if (fd < 0) return E_OUTOFMEMORY;
    if (ftruncate(fd, (off_t)bytes)) { close(fd); return E_OUTOFMEMORY; }
    Shared11 *s = mmap(NULL, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (s == MAP_FAILED) { close(fd); return E_OUTOFMEMORY; }
    Mapping *m = (Mapping *)mapping_obj(fd, bytes, 4, NULL, false);
    m->gpu_shared = true;
    u64 h = handle_new(&m->o);
    if (!h) { obj_put(&m->o); munmap(s, bytes); return E_OUTOFMEMORY; }
    Obj *token = handle_get(h, OBJ_MAPPING);
    u32 hr = D3D_OK;
    pthread_mutex_lock(&k->mu);
    s->version = 1; s->w = r->w; s->h = r->h; s->fmt = r->fmt; s->bind = r->bind;
    atomic_init(&s->owner, k->who ? (u32)getpid() : 0);
    atomic_init(&s->key, k->key); atomic_init(&s->serial, 1);
    // The texture may have been released before CreateSharedHandle.
    if (k->ipc) hr = DXGI_ERROR_INVALID_CALL;
    else if (!token || (!k->who && !shared11_pixels(r, s, false))) hr = E_OUTOFMEMORY;
    else if (!share_put(h, &r->o, name, token)) hr = name ? DXGI_ERROR_NAME_ALREADY_EXISTS : E_OUTOFMEMORY;
    else {
        k->ipc = s; k->bytes = bytes; k->serial = 1;
        pthread_cond_broadcast(&k->cv);
        *out = h;
    }
    pthread_mutex_unlock(&k->mu);
    if (hr) { obj_put(token); handle_close(h); munmap(s, bytes); }
    return hr;
}

static u32 shared11_import(Dv *d, u64 h, const Guid *iid, void **out) {
    Mapping *m = (Mapping *)handle_get(h, OBJ_MAPPING);
    if (!m) return E_INVALIDARG;
    if (m->gpu_shared && (mapping_rights(h, &m->o) & 6u) != 6u) {
        obj_put(&m->o);
        return 0x80070005u; // E_ACCESSDENIED, as on Windows for zero-access copies.
    }
    struct stat st;
    Shared11 *s = MAP_FAILED;
    size_t bytes = m->size;
    if (m->gpu_shared && !m->base && bytes >= sizeof *s && bytes <= sizeof *s + (64u<<20) &&
        !fstat(m->fd, &st) && st.st_size == (off_t)bytes)
        s = mmap(NULL, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, m->fd, 0);
    obj_put(&m->o);
    if (s == MAP_FAILED) return E_INVALIDARG;
    Res t = { .w = s->w, .h = s->h, .fmt = s->fmt, .bind = s->bind,
        .d = 1, .layers = 1, .mips = 1, .samples = 1, .misc = M_NT | M_KEYED };
    void *tex = NULL;
    u32 hr = E_INVALIDARG;
    if (s->version == 1 && shared11_desc(t.w, t.h, t.fmt, t.bind) &&
            bytes == sizeof *s + (size_t)t.w*t.h*4)
        hr = make_tex(d, K_TEX2, t, NULL, &tex);
    if (hr) { munmap(s, bytes); return hr; }
    Res *r = tex;
    r->key->ipc = s; r->key->bytes = bytes;
    hr = ob_qi(&r->o, iid, out);
    ob_rel(r);
    return hr;
}

static void shared11_wake(Shared11 *s) {
    syscall(SYS_futex, &s->serial, FUTEX_WAKE, INT_MAX, NULL, NULL, 0);
}

// Enter/leave with k->mu held. Never sleep with a process-local lock held.
static u32 shared11_acquire(Res *r, u64 key, u32 ms, struct timespec end) {
    Keyed *k = r->key;
    Shared11 *s = k->ipc;
    for (;;) {
        if (k->who == r->o.dev) return DXGI_ERROR_INVALID_CALL;
        u32 seq = atomic_load(&s->serial), owner = atomic_load(&s->owner);
        if (owner == UINT32_MAX) return 0x80; // WAIT_ABANDONED
        if (owner && owner != (u32)getpid() && kill((pid_t)owner, 0) < 0 && errno == ESRCH) {
            if (atomic_compare_exchange_strong(&s->owner, &owner, UINT32_MAX)) shared11_wake(s);
            continue;
        }
        if (!owner && atomic_load(&s->key) == key &&
                atomic_compare_exchange_strong(&s->owner, &owner, (u32)getpid())) {
            // Another process could have completed an entire cycle during CAS.
            if (atomic_load(&s->key) != key) {
                atomic_store(&s->owner, 0); shared11_wake(s); continue;
            }
            seq = atomic_load(&s->serial);
            if (k->serial != seq && !shared11_pixels(r, s, true)) {
                atomic_store(&s->owner, 0); shared11_wake(s); return E_OUTOFMEMORY;
            }
            k->serial = seq; k->who = r->o.dev;
            return D3D_OK;
        }
        long ns = 50000000;
        if (ms != ~0u) {
            struct timespec now; clock_gettime(CLOCK_REALTIME, &now);
            long long left = (end.tv_sec - now.tv_sec)*1000000000ll + end.tv_nsec - now.tv_nsec;
            if (left <= 0) return 0x102;
            if (left < ns) ns = (long)left;
        }
        pthread_mutex_unlock(&k->mu);
        syscall(SYS_futex, &s->serial, FUTEX_WAIT, seq, &(struct timespec){0, ns}, NULL, 0);
        pthread_mutex_lock(&k->mu);
    }
}

static void keyed_free(Keyed *k) {
    if (!k || atomic_fetch_sub(&k->ref, 1) != 1) return;
    if (k->ipc) {
        if (k->who) { atomic_store(&k->ipc->owner, UINT32_MAX); shared11_wake(k->ipc); }
        munmap(k->ipc, k->bytes);
    }
    pthread_mutex_destroy(&k->mu); pthread_cond_destroy(&k->cv); free(k);
}
