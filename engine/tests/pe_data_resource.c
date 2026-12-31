// Unit coverage of the bounded reader. These files contain only a minimal
// header, directory and a short text fixture. They cannot be executed.
#include "../pe_data_resource.h"
#include <assert.h>
#include <stdio.h>

static void put16(unsigned char *p, unsigned n) {
    p[0]=(unsigned char)n;
    p[1]=(unsigned char)(n>>8);
}
static void put32(unsigned char *p, unsigned n) {
    put16(p,n);
    put16(p+2,n>>16);
}
static void table(unsigned char *p,unsigned id,unsigned next) {
    put16(p+(id>>31 ? 12:14),1);
    put32(p+16,id);
    put32(p+20,next);
}
static FILE *fixture(int plus, int named) {
    FILE *out=tmpfile();
    assert(out);
    unsigned char image[1024]={0};
    unsigned char *pe=image+0x80;
    unsigned char *opt=pe+24;
    unsigned base=plus?112:96;
    unsigned char *sec=opt+base+24;
    unsigned char *r=image+512;
    put16(image,0x5a4d); put32(image+60,128);
    put32(pe,0x4550); put16(pe+6,2); put16(pe+20,base+24);
    put16(opt,plus?0x20b:0x10b); put32(opt+base-4,3);
    put32(opt+base+16,0x2000); put32(opt+base+20,512);
    put32(sec+12,0x2000); put32(sec+16,512); put32(sec+20,512);
    // The payload is deliberately in a different section of the file.
    put32(sec+52,0x3000); put32(sec+56,6); put32(sec+60,0x4000000);
    table(r,24,0x80000020);
    table(r+32,named?0x80000080:1,0x80000040);
    table(r+64,1033,96);
    put32(r+96,0x3000); put32(r+100,6);
    put16(r+128,4);
    for (int i=0;i<4;++i) put16(r+130+i*2,(unsigned)"Test"[i]);
    assert(fwrite(image,1,sizeof image,out)==sizeof image);
    assert(!fseek(out,0x4000000,SEEK_SET));
    assert(fwrite("hello",1,6,out)==6 && !fflush(out));
    return out;
}
static void check(int fd, PeDataRequest req, unsigned expected) {
    unsigned char *out=NULL;
    uint32_t len=0;
    unsigned e=pe_read_data(fd,&req,&out,&len);
    assert(e==expected);
    if (!e) assert(out && len==6 && !memcmp(out,"hello",6));
    else assert(!out && !len);
    free(out);
}
int main(void) {
    const uint16_t name[]={'t','E','s','T',0};
    for (int plus=0;plus<2;++plus) for (int named=0;named<2;++named) {
        FILE *f=fixture(plus,named);
        int fd=fileno(f);
        PeDataRequest req={.type=24,.id=1,.maximum=64,.name=named?name:NULL};
        check(fd,req,0);
        req.language=1033; check(fd,req,0);
        req.language=1034; check(fd,req,1815);
        req.language=0; req.maximum=5; check(fd,req,1812);
        req.maximum=64; req.type=16; check(fd,req,1813);
        req.type=24; req.name=NULL; req.id=77; check(fd,req,1814);
        req.id=0; check(fd,req,0);
        assert(!ftruncate(fd,1024)); check(fd,req,1812);
        fclose(f);
    }
    puts("QA PE resources PE32/PE32+ named/numbered checks=32 errors=0");
    return 0;
}
