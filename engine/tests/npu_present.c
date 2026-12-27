#include "../npu_present.h"
#include <assert.h>
#include <string.h>

static unsigned char src[481*241*4],packed[NP_INPUT];
#ifndef _WIN32
static unsigned char output[NP_OUTPUT];
enum { GOOD,STALE,HUNG,FAILED,RESIZE,EXIT_RUNNING };
static void fake_service(int mode) {
    int pair[2];
    assert(!socketpair(AF_UNIX,SOCK_STREAM,0,pair));
    pid_t pid=fork();
    assert(pid>=0);
    if(!pid) {
        close(pair[0]);
        uint64_t frame;
        if(!np_io(pair[1],&frame,sizeof frame,false) || !np_io(pair[1],packed,NP_INPUT,false)) _exit(1);
        if(mode==HUNG || mode==EXIT_RUNNING) for(;;) pause();
        if(mode==FAILED) _exit(2);
        if(mode==STALE) frame--;
        if(mode==RESIZE) usleep(2000);
        output[0]=packed[0];
        _exit(!np_io(pair[1],&frame,sizeof frame,true) || !np_io(pair[1],output,sizeof output,true));
    }
    close(pair[1]);
    assert(np_timeout(pair[0]));
    uint64_t result=0,frame=42;
    if(mode==EXIT_RUNNING) {
        assert(np_io(pair[0],&frame,sizeof frame,true) && np_io(pair[0],packed,NP_INPUT,true));
    } else {
        bool ok=np_exchange(pair[0],frame,&result,packed,output,2);
        assert(ok==(mode!=HUNG && mode!=FAILED));
        if(ok) {
            assert(output[0]==packed[0]);
            assert(np_accept(frame+(mode==RESIZE),result,99,100)==(mode==GOOD));
        }
    }
    close(pair[0]);
    np_reap(pid);
    assert(waitpid(pid,NULL,WNOHANG)==-1 && errno==ECHILD);
}
#endif

int main(void) {
    assert(!np_mode(0,2,0,640,360,640,360));
    assert(!np_mode(1,0,0,640,360,640,360));
    assert(np_mode(1,3,0,640,360,640,360)==NPU_RCAS);
    assert(np_mode(1,0,3,640,360,1280,720)==NPU_OPTICS_LIGHT);
    assert(!np_mode(1,0,3,640,360,1279,720));
    assert(!np_mode(1,2,3,640,360,1280,720));
    assert(!np_mode(1,0,4,640,360,1280,720));
    assert(!np_mode(1,0,5,640,360,1280,720));
    assert(!np_accept(3,2,10,20) && !np_accept(3,3,20,20) && np_accept(3,3,19,20));
    assert(!np_limit(105,210,100,200));
    assert(np_limit(106,210,100,200)==1);
    assert(np_limit(105,211,100,200)==2);
    assert(!np_pack(src,481,241,0,packed).score);
    for(int y=0;y<241;y++) for(int x=240;x<481;x++) {
        unsigned char *v=src+4*(y*481+x);
        v[0]=x&1?255:0;
        v[1]=y&1?255:0;
        v[2]=17;
    }
    RoiTile tile=np_pack(src,481,241,2,packed);
    assert(tile.score && tile.x==240 && !tile.y);
    unsigned i=3*(NP_SIDE*9+10);
    assert(packed[i]==(17^128) && packed[i+1]==128 && packed[i+2]==127);
    assert(packed[NP_INPUT-3]==(17^128));
#ifndef _WIN32
    for(int i=GOOD;i<=EXIT_RUNNING;i++) fake_service(i);
#endif
    puts("PASS NPU Present");
    return 0;
}
