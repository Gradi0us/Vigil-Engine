/* Included after io_done. Only this device has extra space after FileX. */
static bool drv_lab(void);
void event_reset(Obj *o);
void event_set(Obj *o);
typedef struct { FileX base; LabQueue queue; } LabDevice;
static unsigned lab_finish(File *f, u64 ov, u32 tid, bool release) {
    LabQueue *q=&((LabDevice *)f)->queue;
    LabWait done[32];
    pthread_mutex_lock(&q->mu);
    unsigned n=lab_take(q,ov,tid,release,done);
    pthread_mutex_unlock(&q->mu);
    /* An application may close the original numeric handle while retaining
       a duplicate. Complete against the event acquired at submission. */
    for (unsigned i=0;i<n;i++) {
        Ov *request=(Ov *)done[i].ov;
        u32 status=release ? 0 : 0xc0000120u;
        request->bytes=0;
        atomic_store_explicit((_Atomic u64 *)&request->internal,status,memory_order_release);
        if (done[i].event_ref) {
            event_set(done[i].event_ref);
            obj_put(done[i].event_ref);
        }
        if (f->port && !done[i].skip_port)
            port_post(f->port,f->key,done[i].ov,0,status);
    }
    return n;
}
static void lab_destroy(Obj *o) {
    lab_finish((File *)o,0,0,false);
    pthread_mutex_destroy(&((LabDevice *)o)->queue.mu);
    file_destroy(o);
}
static u64 lab_create(Cpu *c,u32 access,u32 flags,u32 disp) {
    if (!drv_lab()) return failv(c,2,BAD_HANDLE);
    if (disp!=3) return failv(c,87,BAD_HANDLE);
    if ((access & 3)!=3) return failv(c,5,BAD_HANDLE);
    LabDevice *d=calloc(1,sizeof *d);
    if (!d) return failv(c,8,BAD_HANDLE);
    if (pthread_mutex_init(&d->queue.mu,NULL)) { free(d); return failv(c,8,BAD_HANDLE); }
    File *f=&d->base.f;
    obj_init(&f->o,OBJ_FILE,lab_destroy);
    f->fd=-1; f->flags=flags; f->type=FT_CHAR;
    LOCK(file_mu);
    f->next=files.next; f->prev=&files; f->next->prev=f; files.next=f;
    UNLOCK(file_mu);
    u64 h=handle_new(&f->o);
    if (!h) { obj_put(&f->o); return failv(c,8,BAD_HANDLE); }
    return h;
}
static u32 lab_dispatch(File *f,u32 code,const void *in,u32 n,void *out,u32 cap,u32 *got,Ov *ov,u32 tid) {
    LabQueue *q=&((LabDevice *)f)->queue;
    if (code==LAB_ECHO) return lab_buffer(in,n,out,cap,got);
    if (n) return 87;
    if (code==LAB_POP && !cap) return lab_finish(f,0,0,true)?0:1168;
    if (code==LAB_COUNT && cap==4 && out) {
        pthread_mutex_lock(&q->mu);
        u32 count=q->count;
        pthread_mutex_unlock(&q->mu);
        memcpy(out,&count,4); *got=4; return 0;
    }
    if (code!=LAB_HOLD || cap || !ov || !(f->flags & 0x40000000)) return 87;
    u64 ev=ov->event & ~1ull;
    Obj *e=ev ? handle_get(ev,OBJ_EVENT) : NULL;
    if (ev && !e) return 6;
    pthread_mutex_lock(&q->mu);
    u32 err=lab_can_hold(q,(u64)ov);
    if (!err) {
        if (e) event_reset(e);
        ov->bytes=0;
        atomic_store_explicit((_Atomic u64 *)&ov->internal,0x103,memory_order_release);
        q->pending[q->count++]=(LabWait){(u64)ov,tid,(ov->event&1)!=0,e};
        e=NULL; /* owned by the queue until completion */
    }
    pthread_mutex_unlock(&q->mu);
    if (e) obj_put(e);
    return err ? err : E_PENDING;
}
