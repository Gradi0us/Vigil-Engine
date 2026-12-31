// Linux host unit test. Build with -ffunction-sections -fdata-sections
// -Wl,--gc-sections -pthread -I../core. No guest drivers or device required.
#include "../nt_driver_wdf.c"
#include <assert.h>
#include <stdio.h>
static bool arm_ok(Req *r) { return r->queued && !r->owned; }
static bool cancelled(Req *r) { (void)r; return false; }
static Device dev, other;
static Queue a = {.dev=&dev,.type=3,.accept=true,.mu=PTHREAD_MUTEX_INITIALIZER};
static Queue b = {.dev=&dev,.type=3,.accept=true,.mu=PTHREAD_MUTEX_INITIALIZER};
static void *cross(void *arg) {
    Queue *src = arg, *dst = src == &a ? &b : &a;
    for (int i=0; i<100000; i++) {
        Req r = {.dev=&dev,.q=src,.owned=true};
        QueueNotice notice={0};
        assert(queue_publish(dst,&r,false,&notice,cancelled)==0);
        assert(notice.cancelled && r.owned && !r.queued && r.q==dst);
    }
    return NULL;
}
int main(void) {
    Req r={.dev=&dev,.q=&a,.owned=true};
    QueueNotice n={0};
    a.owned=1;
    b.accept=false;
    assert(queue_publish(&b,&r,false,&n,arm_ok)==WDF_BUSY);
    b.accept=true;
    b.dev=&other;
    assert(queue_publish(&b,&r,false,&n,arm_ok)==ST_INVALID);
    b.dev=&dev;
    r.cancel=1;
    assert(queue_publish(&b,&r,false,&n,arm_ok)==ST_INVALID);
    assert(a.owned==1 && r.owned && r.q==&a && !b.head);
    r.cancel=0;
    b.ready=75; b.ready_ctx=19;
    assert(!queue_publish(&b,&r,false,&n,arm_ok));
    assert(!a.owned && b.head==&r && b.tail==&r && !n.fn && r.queued);
    b.dispatch=true;
    n=ready_notice(&b);
    assert(n.fn==75 && n.ctx==19);
    Req second={.dev=&dev,.q=&b,.owned=true};
    b.owned=1;
    n=(QueueNotice){0};
    assert(!queue_publish(&b,&second,true,&n,arm_ok));
    assert(!n.fn && b.head==&second && second.next==&r && b.tail==&r && !b.owned);
    b.head=b.tail=NULL;
    a.owned=b.owned=100000;
    pthread_t x,y;
    assert(!pthread_create(&x,NULL,cross,&a));
    assert(!pthread_create(&y,NULL,cross,&b));
    assert(!pthread_join(x,NULL) && !pthread_join(y,NULL));
    assert(a.owned==100000 && b.owned==100000 && !a.head && !b.head);
    puts("R28 queue ownership, manual readiness and 200000 racing cancelled transfers PASS");
}
