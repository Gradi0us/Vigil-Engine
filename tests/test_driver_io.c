#define _POSIX_C_SOURCE 200809L
#include <stdint.h>
#include <pthread.h>
#include <string.h>
#include <stdio.h>
#include <assert.h>
#include <stdbool.h>
#include <stdatomic.h>
typedef uint32_t u32;
typedef uint64_t u64;
#include "nt_driver_queue.h"

static LabQueue queue={.mu=PTHREAD_MUTEX_INITIALIZER};
static atomic_int wins[33];
static pthread_barrier_t barrier;
enum { ROUNDS=31250 };

static void *race(void *arg) {
    LabWait done[32];
    for (unsigned pass=0;pass<ROUNDS;pass++) {
        pthread_barrier_wait(&barrier);
        for (unsigned i=1;i<=32;i++) {
            pthread_mutex_lock(&queue.mu);
            unsigned n=lab_take(&queue,arg?i:0,0,!arg,done);
            pthread_mutex_unlock(&queue.mu);
            for (unsigned j=0;j<n;j++) assert(!atomic_fetch_add(&wins[done[j].ov],1));
        }
        pthread_barrier_wait(&barrier);
    }
    return NULL;
}
int main(void) {
    char data[8]="abc";
    unsigned got=0;
    assert(lab_buffer(data,3,data,2,&got)==122 && !got);
    assert(lab_buffer(data,4097,data,4,&got)==87);
    assert(!lab_buffer(data,3,data+1,4,&got) && got==3 && !memcmp(data,"aabc",4));
    LabWait done[32];
    assert(lab_can_hold(&queue,0)==87);
    for (unsigned i=1;i<=32;i++) {
        assert(!lab_can_hold(&queue,i));
        lab_push(&queue,(LabWait){.ov=i,.tid=i%2+1});
        assert(lab_can_hold(&queue,i)==87);
    }
    assert(lab_can_hold(&queue,33)==1816);
    assert(lab_take(&queue,0,1,false,done)==16 && queue.count==16);
    assert(lab_take(&queue,0,0,true,done)==1 && done[0].ov==1);
    assert(lab_take(&queue,0,0,false,done)==15 && !queue.count);
    for (unsigned i=1;i<=32;i++) lab_push(&queue,(LabWait){.ov=i});
    for (unsigned i=1;i<=23;i++) {
        assert(lab_take(&queue,0,0,true,done)==1 && done[0].ov==i);
        lab_push(&queue,(LabWait){.ov=i+32});
    }
    assert(lab_can_hold(&queue,55)==87);
    assert(lab_take(&queue,31,0,false,done)==1 && done[0].ov==31);
    assert(lab_take(&queue,0,0,false,done)==31);
    for (unsigned i=0;i<31;i++) assert(done[i].ov==24+i+(i>=7));
    pthread_t a,b;
    assert(!pthread_barrier_init(&barrier,NULL,3));
    assert(!pthread_create(&a,NULL,race,NULL));
    assert(!pthread_create(&b,NULL,race,&queue));
    for (int pass=0;pass<ROUNDS;pass++) {
        for (unsigned i=1;i<=32;i++) {
            wins[i]=0;
            lab_push(&queue,(LabWait){.ov=i,.tid=1});
        }
        pthread_barrier_wait(&barrier);
        pthread_barrier_wait(&barrier);
        for(int i=1;i<=32;i++) assert(wins[i]==1);
        assert(!queue.count);
    }
    pthread_join(a,NULL); pthread_join(b,NULL);
    pthread_barrier_destroy(&barrier);
    printf("%d requests completed exactly once\n",32*ROUNDS);
}
