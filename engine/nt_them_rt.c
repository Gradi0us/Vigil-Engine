// Hàng đợi IoRing phiên bản 1, từng lô chạy theo thứ tự trên luồng của engine.
#include "nt_ext.h"
#include "nt_thieu.h"
#include <pthread.h>
#include <time.h>
#include <errno.h>
#define F(n) static u64 rt_##n(Cpu *c)
#define INVALID 0x80070057u
#define BAD 0x80070006u
#define NOMEM 0x8007000eu
#define LIMIT 65536u
extern bool thread_start_host(void (*fn)(void *),void *p);

typedef struct { u32 kind; u64 value; } Ref;
typedef struct { u64 data; u32 hr; u64 bytes; } Result;
typedef struct { u64 address; u32 len; } Region;
typedef struct {
    u32 op,n;
    Ref file,buf;
    u64 off,data;
    void *items;
    bool cancelled,found;
} Request;
typedef struct Ring {
    struct Ring *next;
    u32 info[5], staged, begin, queued, head, ready, nfile, nbuf;
    u64 event,*files;
    Region *buffers;
    Request *build,*jobs;
    Result *cq;
    bool running,closed;
    u32 waits;
    pthread_cond_t changed;
} Ring;
static Ring *rings;
static pthread_mutex_t mu=PTHREAD_MUTEX_INITIALIZER;
static u32 power2(u32 n) { u32 p=1; while (p<n) p*=2; return p; }
static struct timespec deadline(u64 ns) {
    struct timespec t;
    clock_gettime(CLOCK_REALTIME,&t);
    ns+=t.tv_nsec; t.tv_sec+=ns/1000000000; t.tv_nsec=ns%1000000000;
    return t;
}
static Ring *acquire(u64 h) {
    pthread_mutex_lock(&mu);
    for (Ring *r=rings;r;r=r->next) if ((u64)r==h && !r->closed) return r;
    pthread_mutex_unlock(&mu); return NULL;
}
static u32 unlock_ring(u32 hr) { pthread_mutex_unlock(&mu); return hr; }
static u64 pin(u64 h,int type) {
    Obj *o=handle_get(h,type);
    if (!o) return 0;
    u64 dup=handle_new(o);
    if (!dup) obj_put(o);
    return dup;
}
static void discard(u64 *files,u32 n) {
    if (files) for (u32 i=0;i<n;i++) if (files[i]) handle_close(files[i]);
    free(files);
}
F(QueryIoRingCapabilities) {
    if (!arg(c,0)) return INVALID;
    memcpy(P(void,0),(u32[]){1,LIMIT,LIMIT*2,3},16); return 0;
}
F(CreateIoRing) {
    if (!arg(c,4)) return INVALID;
    *P(u64,4)=0;
    if (U32(0)!=1) return 0x80460003u;
    if (U32(1)) return 0x80460001u;
    if (U32(2)>LIMIT) return 0x80460004u;
    if (U32(3)>2*LIMIT) return 0x80460005u;
    if (!U32(2)) return INVALID;
    u32 sq=power2(U32(2)),cq=power2(U32(3));
    if (cq<sq*2) cq=sq*2;
    Ring *r=calloc(1,sizeof *r);
    if (!r) return NOMEM;
    r->build=calloc(sq,sizeof(Request)); r->jobs=calloc(cq,sizeof(Request)); r->cq=calloc(cq,sizeof(Result));
    if (!r->build || !r->jobs || !r->cq || pthread_cond_init(&r->changed,NULL)) {
        free(r->build); free(r->jobs); free(r->cq); free(r); return NOMEM;
    }
    memcpy(r->info,(u32[]){1,0,arg(c,1)>>32,sq,cq},20);
    pthread_mutex_lock(&mu);
    r->next=rings; rings=r; *P(u64,4)=(u64)r;
    return unlock_ring(0);
}
F(GetIoRingInfo) {
    if (!arg(c,1)) return INVALID;
    Ring *r=acquire(arg(c,0));
    if (!r) return BAD;
    memcpy(P(void,1),r->info,20); return unlock_ring(0);
}
F(IsIoRingOpSupported) {
    if (!acquire(arg(c,0))) return 0;
    return unlock_ring(U32(1)<=4);
}
F(SetIoRingCompletionEvent) {
    Ring *r=acquire(arg(c,0));
    if (!r) return BAD;
    u64 event=arg(c,1)?pin(arg(c,1),OBJ_EVENT):0;
    if (arg(c,1) && !event) return unlock_ring(BAD);
    if (r->event) handle_close(r->event);
    r->event=event;
    if (event && r->ready) signal_handle(event);
    return unlock_ring(0);
}
static Ref ref_arg(Cpu *c,int i,bool buffer) {
    if (!wow_on) return *P(Ref,i);
    u32 *a=P(u32,i);
    return (Ref){a[0],a[1]|(buffer?(u64)a[2]<<32:0)};
}
static u32 build(Cpu *c,u32 op) {
    Ring *r=acquire(arg(c,0));
    if (!r) return BAD;
    if (r->staged==r->info[3]) return unlock_ring(0x80460002u);
    Request q={.op=op,.data=arg(c,3)};
    if (op==1 || op==4) {
        if (!arg(c,1)) return unlock_ring(INVALID);
        q.file=ref_arg(c,1,false);
        if (q.file.kind>1) return unlock_ring(INVALID);
        if (op==4) q.off=arg(c,2);
        else {
            if (!arg(c,2) || U32(6)>1) return unlock_ring(INVALID);
            q.buf=ref_arg(c,2,true);
            if (q.buf.kind>1) return unlock_ring(INVALID);
            q.n=U32(3); q.off=arg(c,4); q.data=arg(c,5);
        }
    } else if ((q.n=U32(1))) {
        if (!arg(c,2) || q.n>LIMIT) return unlock_ring(INVALID);
        q.items=calloc(q.n,op==2?8:sizeof(Region));
        if (!q.items) return unlock_ring(NOMEM);
        for (u32 i=0;i<q.n;i++) {
            if (op==2) ((u64*)q.items)[i]=wow_on?P(u32,2)[i]:P(u64,2)[i];
            else ((Region*)q.items)[i]=wow_on?(Region){P(u32,2)[i*2],P(u32,2)[i*2+1]}:P(Region,2)[i];
        }
    }
    r->build[r->staged++]=q;
    return unlock_ring(0);
}
F(BuildIoRingReadFile) { return build(c,1); }
F(BuildIoRingRegisterFileHandles) { return build(c,2); }
F(BuildIoRingRegisterBuffers) { return build(c,3); }
F(BuildIoRingCancelRequest) { return build(c,4); }

static u32 run_job(Ring *r,Request q,u64 *bytes) {
    if (q.op==4) return q.found?0:0x80070490u;
    if (q.op==3) {
        free(r->buffers); r->buffers=q.items; r->nbuf=q.n; return 0;
    }
    if (q.op==2) {
        u64 *a=q.items;
        for (u32 i=0;i<q.n;i++) {
            if (a[i] && !(a[i]=pin(a[i],OBJ_FILE))) { discard(a,i); return BAD; }
        }
        discard(r->files,r->nfile); r->files=a; r->nfile=q.n; return 0;
    }
    if (q.cancelled) return 0x800703e3u;
    u64 h=q.file.value,buf=q.buf.value;
    if (q.file.kind) {
        if ((u32)h>=r->nfile) return BAD;
        h=r->files[(u32)h];
    }
    if (q.buf.kind) {
        u32 index=buf,offset=buf>>32;
        if (index>=r->nbuf) return INVALID;
        Region b=r->buffers[index];
        if (!b.address || offset>b.len || q.n>b.len-offset) return INVALID;
        buf=b.address+offset;
    }
    if ((!buf && q.n) || q.off>>63) return INVALID;
    File *f=(File*)handle_get(h,OBJ_FILE);
    if (!f) return BAD;
    bool disk=f->type==1 && !f->dir && !f->ops && !f->pipe;
    obj_put(&f->o);
    if (!disk) return 0x80070032u;
    Ov ov={.off=q.off,.off_hi=q.off>>32};
    u32 got=0;
    Cpu *c=&self->cpu;
    u64 fn=api_address("kernel32","ReadFile");
    if (!fn) return 0x80004001u;
    u64 ok=guest_call(c,fn,5,(u64[]){h,buf,q.n,(u64)&got,(u64)&ov});
    *bytes=got;
    return ok?0:0x80070000u|(get_err(c)&65535);
}
static void worker(void *p) {
    Ring *r=p;
    pthread_mutex_lock(&mu);
    while (r->queued) {
        Request q=r->jobs[r->begin];
        Result result={.data=q.data};
        pthread_mutex_unlock(&mu);
        result.hr=run_job(r,q,&result.bytes);
        pthread_mutex_lock(&mu);
        r->begin=(r->begin+1)%r->info[4]; r->queued--;
        r->cq[(r->head+r->ready)%r->info[4]]=result;
        if (!r->ready++ && r->event) signal_handle(r->event);
        pthread_cond_broadcast(&r->changed);
    }
    r->running=false;
    pthread_cond_broadcast(&r->changed);
    pthread_mutex_unlock(&mu);
}
F(SubmitIoRing) {
    Ring *r=acquire(arg(c,0));
    if (!r) return BAD;
    u32 n=r->staged,wait=U32(1),ms=U32(2),capacity=r->info[4];
    if (arg(c,3)) *P(u32,3)=0;
    if (n+r->ready+r->queued>capacity) return unlock_ring(0x80460008u);
    if (wait==~0u) wait=n+r->ready+r->queued;
    if (wait>capacity) return unlock_ring(INVALID);
    for (u32 i=0;i<n;i++) {
        Request *q=&r->build[i];
        if (q->op==4) for (u32 j=0;j<i;j++) {
            Request *a=&r->build[j];
            if (a->op==1 && a->data==q->off && a->file.kind==q->file.kind &&
                a->file.value==q->file.value) q->found=a->cancelled=true;
        }
    }
    if (n && !r->running) {
        if (!thread_start_host(worker,r)) return unlock_ring(NOMEM);
        r->running=true;
    }
    for (u32 i=0;i<n;i++) r->jobs[(r->begin+r->queued++)%capacity]=r->build[i];
    r->staged=0;
    if (arg(c,3)) *P(u32,3)=n;
    struct timespec until=deadline(ms*1000000ull);
    r->waits++;
    while (!r->closed && r->ready<wait) {
        int rc=ms==~0u?pthread_cond_wait(&r->changed,&mu):pthread_cond_timedwait(&r->changed,&mu,&until);
        if (rc) break;
    }
    r->waits--;
    pthread_cond_broadcast(&r->changed);
    return unlock_ring(r->closed?BAD:r->ready<wait?0x80070102u:0);
}
F(PopIoRingCompletion) {
    if (!arg(c,1)) return INVALID;
    Ring *r=acquire(arg(c,0));
    if (!r) return BAD;
    if (!r->ready) return unlock_ring(1);
    Result v=r->cq[r->head]; r->head=(r->head+1)%r->info[4]; r->ready--;
    if (wow_on) memcpy(P(void,1),(u32[]){v.data,v.hr,v.bytes},12);
    else *P(Result,1)=v;
    return unlock_ring(0);
}
F(CloseIoRing) {
    Ring *r=acquire(arg(c,0));
    if (!r) return BAD;
    r->closed=true; pthread_cond_broadcast(&r->changed);
    while (r->running || r->waits) pthread_cond_wait(&r->changed,&mu);
    Ring **p=&rings;
    while (*p!=r) p=&(*p)->next;
    *p=r->next; pthread_mutex_unlock(&mu);
    pthread_cond_destroy(&r->changed);
    if (r->event) handle_close(r->event);
    for (u32 i=0;i<r->staged;i++) free(r->build[i].items);
    discard(r->files,r->nfile); free(r->buffers); free(r->jobs); free(r->build); free(r->cq); free(r);
    return 0;
}

// Mỗi lần chờ tiếp theo bàn giao lượt cho thành viên kế tiếp.
typedef struct Member { struct Member *next; u32 tid; } Member;
typedef struct Group {
    struct Group *next;
    Guid id;
    Member *first,*owner,*turn;
    u64 period,timeout;
    struct timespec tick;
    bool active;
} Group;
static Group *groups;
static pthread_cond_t order=PTHREAD_COND_INITIALIZER;
static u32 fail_order(Cpu *c,u32 e) { set_err(c,e); return unlock_ring(0); }
static u32 new_group(Cpu *c,bool ex) {
    static u32 serial;
    Guid zero={0};
    pthread_mutex_lock(&mu);
    if (!arg(c,0) || !arg(c,1) || !arg(c,2) || (ex && !arg(c,4)) ||
        *P(i64,1)<=0 || *P(i64,1)>864000000000ll) return fail_order(c,87);
    Guid *id=P(Guid,2);
    if (guid_eq(id,&zero)) *id=(Guid){++serial,0x8326,0x4021,{0x80,0,0,0,0,0,0,1}};
    for (Group *g=groups;g;g=g->next) if (guid_eq(&g->id,id)) return fail_order(c,183);
    Group *g=calloc(1,sizeof *g);
    Member *m=calloc(1,sizeof *m);
    if (!g || !m) { free(g); free(m); return fail_order(c,8); }
    g->id=*id; g->owner=g->first=g->turn=m; m->tid=self->id;
    g->period=*P(u64,1)*100;
    g->timeout=arg(c,3) && *P(u64,3)<864000000000ull?*P(u64,3)*100:0;
    g->tick=deadline(g->period);
    g->next=groups; groups=g; *P(u64,0)=(u64)m;
    return unlock_ring(1);
}
F(AvRtCreateThreadOrderingGroup) { return new_group(c,false); }
F(AvRtCreateThreadOrderingGroupExA) { return new_group(c,true); }
F(AvRtCreateThreadOrderingGroupExW) { return new_group(c,true); }
F(AvRtJoinThreadOrderingGroup) {
    pthread_mutex_lock(&mu);
    if (!arg(c,0) || !arg(c,1)) return fail_order(c,87);
    Group *g=groups;
    while (g && !guid_eq(&g->id,P(Guid,1))) g=g->next;
    if (!g) return fail_order(c,1168);
    for (Member *m=g->first;m;m=m->next) if (m->tid==self->id) return fail_order(c,183);
    Member *m=calloc(1,sizeof *m);
    if (!m) return fail_order(c,8);
    Member **p=&g->first;
    while (*p && (!U32(2) || *p!=g->owner)) p=&(*p)->next;
    m->tid=self->id; m->next=*p; *p=m; *P(u64,0)=(u64)m;
    if (!g->active && g->turn==m->next) g->turn=m;
    pthread_cond_broadcast(&order); return unlock_ring(1);
}
static void handoff(Group *g,Member *m) {
    g->active=false; g->turn=m->next?m->next:g->first;
    if (!m->next) g->tick=deadline(g->period);
    pthread_cond_broadcast(&order);
}
static u32 ordering(Cpu *c,int op) {
    pthread_mutex_lock(&mu);
    Group **link=&groups;
    for (;*link;link=&(*link)->next) {
        Group *g=*link;
        Member **p=&g->first;
        while (*p && (u64)*p!=arg(c,0)) p=&(*p)->next;
        Member *m=*p;
        if (!m) continue;
        if (m->tid!=self->id) return fail_order(c,5);
        if (op==2) {
            if (m!=g->owner) return fail_order(c,87);
            if (g->first!=m || m->next) return fail_order(c,170);
            *link=g->next; free(m); free(g); return unlock_ring(1);
        }
        if (op==1) {
            if (m==g->owner) return fail_order(c,87);
            if (g->turn==m) handoff(g,m);
            *p=m->next; free(m); return unlock_ring(1);
        }
        if (g->turn==m && g->active) handoff(g,m);
        struct timespec until=deadline(g->timeout+g->period);
        for (;;) {
            if (g->turn==m) {
                if (m!=g->first || pthread_cond_timedwait(&order,&mu,&g->tick)==ETIMEDOUT) {
                    if (g->turn!=m) continue;
                    g->active=true; return unlock_ring(1);
                }
            } else if (!g->timeout) pthread_cond_wait(&order,&mu);
            else if (pthread_cond_timedwait(&order,&mu,&until)==ETIMEDOUT) return fail_order(c,1460);
        }
    }
    return fail_order(c,6);
}
F(AvRtDeleteThreadOrderingGroup) { return ordering(c,2); }
F(AvRtLeaveThreadOrderingGroup) { return ordering(c,1); }
F(AvRtWaitOnThreadOrderingGroup) { return ordering(c,0); }
F(GetPointerCursorId) {
    if (U32(0)!=1 || !arg(c,1)) { set_err(c,87); return 0; }
    *P(u32,1)=1; return 1;
}
F(GetPointerDevice) { set_err(c,arg(c,1)?6:87); return 0; }
F(GetPointerDeviceCursors) { set_err(c,arg(c,1)?6:87); return 0; }
F(EndTask) {
    u64 hwnd=arg(c,0),force=U32(2);
    u64 is=api_address("user32","IsWindow");
    if (!is || !guest_call(c,is,1,&hwnd)) { set_err(c,1400); return 0; }
    u64 send=api_address("user32","SendMessageW");
    if (!send) return 0;
    guest_call(c,send,4,(u64[]){hwnd,16,0,0});
    if (!guest_call(c,is,1,&hwnd)) return 1;
    u64 destroy=api_address("user32","DestroyWindow");
    return force && destroy && guest_call(c,destroy,1,&hwnd);
}
static u64 desktop(Cpu *c,const char *name) {
    if (!arg(c,0) || arg(c,1) || arg(c,2) || arg(c,7)) { set_err(c,87); return 0; }
    u64 fn=api_address("user32",name);
    if (!fn) { set_err(c,120); return 0; }
    u64 args[6];
    for (int i=0;i<6;i++) args[i]=arg(c,i);
    return guest_call(c,fn,6,args);
}
F(CreateDesktopExA) { return desktop(c,"CreateDesktopA"); }
F(CreateDesktopExW) { return desktop(c,"CreateDesktopW"); }
#define K(n) {"kernel32",#n,rt_##n,NULL}
#define V(n) {"avrt",#n,rt_##n,NULL}
#define U(n) {"user32",#n,rt_##n,NULL}
const Api api_rt[]={
    K(QueryIoRingCapabilities),K(CreateIoRing),K(GetIoRingInfo),K(IsIoRingOpSupported),K(SetIoRingCompletionEvent),
    K(BuildIoRingReadFile),K(BuildIoRingRegisterBuffers),K(BuildIoRingRegisterFileHandles),K(BuildIoRingCancelRequest),
    K(SubmitIoRing),K(PopIoRingCompletion),K(CloseIoRing),
    V(AvRtCreateThreadOrderingGroup),V(AvRtCreateThreadOrderingGroupExA),V(AvRtCreateThreadOrderingGroupExW),
    V(AvRtJoinThreadOrderingGroup),V(AvRtDeleteThreadOrderingGroup),V(AvRtLeaveThreadOrderingGroup),
    V(AvRtWaitOnThreadOrderingGroup),U(GetPointerCursorId),U(GetPointerDevice),U(GetPointerDeviceCursors),
    U(EndTask),U(CreateDesktopExA),U(CreateDesktopExW),{0}
};
