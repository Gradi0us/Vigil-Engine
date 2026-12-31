// One browser GPU process, two hidden render hosts and two visible parents.
// Test the shared-desktop contract directly, without depending on Chromium.
#include "../nt_ban.c"
#include <assert.h>
bool wow_on;
int screen_top;
_Atomic u64 vg_opt_hits[OPT_COUNT], vg_opt_gain[OPT_COUNT];
static Share table_test;
static const u32 hosts[]={0x4010101,0x4010102};
static const u32 visuals[]={0x4010103,0x4010104};
static const u32 parents[]={0x10101,0x10102};
enum { UI=1331, GPU=1332 };
static void host_pid(int n) { me=n; ban_slot=n==UI?0:1; }
static void publish(int k) {
    host_pid(GPU);
    const u32 color=(u32)k+1;
    assert(ban_publish_visual(visuals[k],hosts[k],&color,1,1,4));
    host_pid(UI);
}
static int windows(void) {
    Layer l[8]; int n=layers(l,8,480,320);
    int seen=0;
    for (int i=0;i<n;i++) {
        if (l[i].w.h==hosts[0]) seen|=1;
        else if (l[i].w.h==hosts[1]) seen|=2;
    }
    layers_free(l,n);
    return seen;
}
int main(void) {
    sh=&table_test; ban_on=true;
    sh->w=480;sh->h=320;
    atomic_store(&sh->proc[0].pid,UI);atomic_store(&sh->proc[1].pid,GPU);
    u32 old=0;
    for (int i=0;i<2;i++) {
        Rect r={i*150,0,i*150+140,110};
        Slot *top=&sh->win[i], *gpu=&sh->win[2+i];
        top->w=(BanWin){.pid=UI,.h=parents[i],.flags=BAN_SHOWN,.wr=r,.cr=r,.alpha=255};
        gpu->w=(BanWin){.pid=GPU,.h=hosts[i],.wr=r,.cr=r,.alpha=255};
        sh->children[i]=(BanWin){.pid=GPU,.h=visuals[i],.owner=hosts[i],.wr=r,.cr=r};
        // Map just two sparse test slots. The engine writes a single pixel.
        pics[2+i]=mmap(NULL,PICS*PIC,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS|MAP_NORESERVE,-1,0);
        assert(pics[2+i]!=MAP_FAILED);
        sh->order[i]=(u16)i;
        sh->order[2+i]=(u16)(2+i);
    }
    sh->order_n=4; host_pid(UI);
    assert(ban_bind_visual(visuals[0],parents[0],&old) && old==hosts[0]);
    publish(0);
    assert(windows()==1);
    assert(ban_bind_visual(visuals[0],parents[0],&old) && old==parents[0]);
    int repeat=windows();
    assert(ban_bind_visual(visuals[1],parents[1],&old));
    publish(1);
    int dual=windows();
    sh->win[0].w.flags=0;
    int hidden=windows();
    sh->win[0].w.flags=BAN_SHOWN;
    int resumed=windows();
    for (int i=0;i<100;i++) {
        int k=i%2;
        assert(ban_bind_visual(visuals[k],parents[k],&old) && old==parents[k]);
        assert(windows()==3);
        publish(k);
        assert(*(u32 *)pic(2+k,(int)sh->win[2+k].front)==(u32)k+1);
    }
    ban_drop(visuals[0]);
    sh->children[0].h=visuals[0];
    assert(windows()==2);
    drop_children(GPU);
    int gone_state=windows();
    sh->children[1].h=visuals[1];
    int reused=windows();
    printf("QA VISUAL masks repeat=%d dual=%d hidden=%d restored=%d gone=%d reused=%d\n",repeat,dual,hidden,resumed,gone_state,reused);
    for(int j=0;j<4;j++) assert(!atomic_load(&sh->win[j].reading[0]));
    for(int j=2;j<4;j++) assert(!munmap(pics[j],PICS*PIC));
    return repeat!=1 || dual!=3 || hidden!=2 || resumed!=3 || gone_state || reused;
}
