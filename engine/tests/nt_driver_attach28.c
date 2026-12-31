// Host-only synthetic device stack, linked with --gc-sections.
#include "../nt_driver_may.c"
#include <assert.h>
bool wow_on=false;

static Dev *add_test_device(void) {
    Dev *d=calloc(1,sizeof *d+DEV_SIZE);
    assert(d);
    d->obj[DEV_STACK]=1;
    d->next=devs;
    devs=d;
    return d;
}
static void remove_test_device(Dev *d) {
    d->gone=true;
    retire_stack_locked(d);
}
int main(void) {
    Dev *a=add_test_device(), *b=add_test_device(), *c=add_test_device();
    u64 base=(u64)a->obj, mid=(u64)b->obj, top=(u64)c->obj;
    assert(!wdf_attached_lower(0));
    assert(!wdf_attached_lower(base));
    assert(dev_attach(b->obj,a->obj,NULL)==a->obj);
    assert(dev_attach(c->obj,a->obj,NULL)==b->obj);
    for (int i=0;i<10000;++i) {
        assert(wdf_attached_lower(top)==mid);
        assert(wdf_attached_lower(mid)==base);
    }
    assert(a->borrowed==1 && b->borrowed==1 && !c->borrowed);
    detach_locked(a);
    assert(!wdf_attached_lower(mid));
    assert(wdf_attached_lower(top)==base);
    assert(a->borrowed==2);
    assert(!M(u64,b->obj,DEV_ATTACHED));
    remove_test_device(b);
    assert(dev_of(mid)==b && b->gone && a->borrowed==1);
    assert(!wdf_attached_lower(mid));
    remove_test_device(a);
    assert(dev_of(base)==a && !wdf_attached_lower(top));
    remove_test_device(c);
    assert(!devs);
    a=add_test_device(); b=add_test_device(); c=add_test_device();
    assert(dev_attach(b->obj,a->obj,NULL));
    assert(dev_attach(c->obj,b->obj,NULL));
    remove_test_device(b);
    assert(wdf_attached_lower((u64)c->obj)==(u64)a->obj);
    remove_test_device(c);
    assert(!M(u64,a->obj,DEV_ATTACHED));
    remove_test_device(a);
    assert(!devs);
    puts("WDF slot 32 local lower device, dedup pins, detach/relink and deferred deletion PASS");
}
