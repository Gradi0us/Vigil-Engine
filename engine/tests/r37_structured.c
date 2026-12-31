// See tools/check_r37_structured.py. Run the real SM5 translator and optimizer
// against the six DXBC blobs used by the guest reference executable.
#include "d3d.h"
#include "r37_structured.h"
bool useopt;
bool shader_dxil(const void *b,size_t n,const ShOpts *o,Shader *s) { return false; }

static int checks,failures;
static bool locate(void *who,int stage,const ShRes *r,ShLoc *l) {
    *l=(ShLoc){LOC_SET,0,r->cls*64u+r->reg,0,0,false};
    return true;
}
static void probe(const char *name,const unsigned char *dx,size_t bytes,
                  int stage,int kind,u32 address,u32 value,u32 ticket) {
    Shader s={0}; ShOpts opts={.locate=locate,.gs_split=kind>0};
    bool ok=shader_dxbc(dx,bytes,&opts,&s);
    checks++;
    if (!ok || s.stage!=stage || s.gs_sum_kind!=(u32)kind ||
        (kind && (s.gs_sum_slot!=7 || s.gs_sum_word!=address || s.gs_sum_value!=value ||
                  s.ticket_word!=ticket || s.ticket_step!=(kind==10) || s.res_n))) {
        printf("FAIL name=%s kind=%d opt=%d err=%s slot=%u word=%u value=%u ticket=%u\n",
               name,kind,useopt,s.err,s.gs_sum_slot,s.gs_sum_word,s.gs_sum_value,s.ticket_word);
        failures++;
    } else {
        char buf[100]; snprintf(buf,sizeof buf,"%s-%d-%d.spv",name,useopt,kind);
        FILE *f=fopen(buf,"wb");
        if (!f || fwrite(s.code,4,s.words,f)!=s.words) failures++;
        if (f) fclose(f);
    }
    shader_free(&s);
}

// Construct a private one-chunk container. Negative cases are consumed by the
// translator only, never handed to a driver or written back to the guest.
static void reject(const char *name,u32 element,u32 offset,const u32 *extra,size_t count) {
    u32 n=0;
    const u8 *p=dxbc_chunk(code_ticket,sizeof code_ticket,"SHEX",&n);
    u32 blob[1024]={0x43425844,0,0,0,0,1,0,1,36,0x58454853};
    u32 *t=blob+11;
    checks++;
    if (!p || n>3000 || count>128 || n%4) { failures++;return; }
    memcpy(t,p,n);
    size_t k=2;
    while (k<n/4 && (t[k]&2047)!=170) {
        u32 len=t[k]>>24&127;
        if (!len) { failures++;return; }
        k+=len;
    }
    if (k+10>=n/4 || t[k+3]!=0x4002 || (t[k]>>24&127)!=10) { failures++;return; }
    t[k+4]=element;t[k+5]=offset;k+=10;
    if (count) {
        memmove(t+k+count,t+k,n-4*k);
        memcpy(t+k,extra,count*4);
    }
    blob[10]=n+(u32)count*4;
    blob[6]=44+blob[10]; t[1]=blob[10]/4;
    Shader s={0}; ShOpts opts={.locate=locate,.gs_split=true};
    if (shader_dxbc(blob,blob[6],&opts,&s) ||
        strcmp(s.err,"unsupported pre-raster atomic dependency") || s.words || s.code) {
        printf("FAIL reject=%s error=%s\n",name,s.err);
        failures++;
    }
    shader_free(&s);
}

int main(void) {
    for (int j=0;j<2;j++) {
        useopt=j;
#define NATIVE(x,stage) probe(#x,code_##x,sizeof code_##x,stage,0,0,0,0)
        NATIVE(vs,SH_VS);NATIVE(hs,SH_HS);NATIVE(ds,SH_DS);
        NATIVE(gs,SH_GS);NATIVE(ticket,SH_GS);NATIVE(ps,SH_PS);
        probe("hs",code_hs,sizeof code_hs,SH_HS,1,6,6,0);
        probe("ds",code_ds,sizeof code_ds,SH_DS,4,1,64,0);
        probe("gs",code_gs,sizeof code_gs,SH_GS,1,11,3,0);
        probe("ticket",code_ticket,sizeof code_ticket,SH_GS,10,5,1,15);
    }
    reject("alias",1,4,NULL,0);
    reject("unaligned",3,2,NULL,0);
    reject("out-of-record",3,16,NULL,0);
    reject("overflow",0x10000000u,0,NULL,0);
    // if (false) r0.x=0; endif; mov o0.x,r0.x. A conditional overwrite
    // cannot establish that the ticket value is dead at the join.
    const u32 branch[]={0x0304001f,0x4001,0,0x05000036,0x100012,0,0x4001,0,
                        0x01000015,0x05000036,0x102012,0,0x10000a,0};
    reject("branch",3,12,branch,sizeof branch/4);
    printf("R37_SM5 checks=%d failures=%d\n",checks,failures);
    return failures?1:0;
}
