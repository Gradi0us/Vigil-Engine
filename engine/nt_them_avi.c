// AVI đọc từ Src, giữ nguyên strf và đơn vị mẫu của strh.
#include "nt_ext.h"
#include "nt_thieu.h"
#include "mf_dec.h"
#include <limits.h>
#define F(n) static u64 av_##n(Cpu *c)
#define ERR(n) (0x80044000u+(n))
#define VIDEO CC4('v','i','d','s')
typedef struct { u64 offset; u32 size, first; } Block;
typedef struct {
    u32 info[19], fmt_size, n, cap, samples;
    u8 *fmt;
    Block *blocks;
} TrackAvi;
typedef struct {
    u64 vt;
    _Atomic u32 refs;
    Src src;
    u32 info[11], count;
    TrackAvi tracks[100];
} Avi;
typedef struct { u64 vt; _Atomic u32 refs; Avi *file; TrackAvi *t; } StreamAvi;
typedef struct { u64 vt; _Atomic u32 refs; StreamAvi *stream; u8 *dib; u32 header, bytes, stride, next; } Frames;
static const ApiFn file_methods[10], stream_methods[14], frame_methods[7];
static u32 rd32(const u8 *s) { u32 v; memcpy(&v,s,4); return v; }
static u16 rd16(const u8 *s) { u16 v; memcpy(&v,s,2); return v; }
static bool fetch(Avi *f,u64 at,void *p,u32 n) {
    return at<=f->src.size && n<=f->src.size-at && (!n || f->src.read(&f->src,at,p,n)==n);
}
static u32 scan(Avi *f,u64 at,u64 end,int depth,TrackAvi *t,bool movie) {
    if (depth>16) return ERR(102);
    while (end-at>=8) {
        u8 h[56];
        if (!fetch(f,at,h,8)) return ERR(109);
        u32 n=rd32(h+4);
        at+=8;
        if (n>end-at) return ERR(102);
        if (!memcmp(h,"LIST",4)) {
            if (n<4 || !fetch(f,at,h,4)) return ERR(102);
            bool mov=movie || !memcmp(h,"movi",4);
            TrackAvi *child=t;
            if (!memcmp(h,"strl",4)) {
                if (f->count>=100) return ERR(102);
                child=&f->tracks[f->count++];
            }
            if (mov || child || !memcmp(h,"hdrl",4)) {
                u32 hr=scan(f,at+4,at+n,depth+1,child,mov);
                if (hr) return hr;
            }
        } else if (movie && h[0]>='0' && h[0]<='9' && h[1]>='0' && h[1]<='9' &&
                   (!memcmp(h+2,"db",2) || !memcmp(h+2,"dc",2) || !memcmp(h+2,"wb",2))) {
            u32 k=(h[0]-'0')*10+h[1]-'0';
            if (k>=f->count) return ERR(102);
            TrackAvi *s=f->tracks+k;
            if (s->n==s->cap) {
                if (s->cap>=1u<<25) return ERR(103);
                u32 cap=s->cap?s->cap*2:64;
                Block *b=realloc(s->blocks,cap*sizeof *b);
                if (!b) return ERR(103);
                s->blocks=b; s->cap=cap;
            }
            u32 unit=s->info[12], samples=unit?n/unit:1;
            if (n>INT_MAX || samples>INT_MAX-s->samples) return ERR(102);
            s->blocks[s->n++]=(Block){at,n,s->samples};
            s->samples+=samples;
            if (n>s->info[10]) s->info[10]=n;
        } else if (!memcmp(h,"avih",4)) {
            if (n<40 || !fetch(f,at,h,40)) return ERR(102);
            f->info[0]=rd32(h+4); f->info[1]=rd32(h+12); f->info[2]=1;
            f->info[4]=rd32(h+28); f->info[5]=rd32(h+32); f->info[6]=rd32(h+36);
            f->info[7]=rd32(h); f->info[8]=1000000; f->info[9]=rd32(h+16);
        } else if (t && !memcmp(h,"strh",4)) {
            if (n<48 || !fetch(f,at,h,n<56?48:56)) return ERR(102);
            memcpy(t->info,h,12); t->info[4]=rd32(h+12);
            memcpy(t->info+5,h+20,16); t->info[9]=rd32(h+16);
            memcpy(t->info+10,h+36,12);
            if (n>=56) for (int i=0;i<4;i++) t->info[13+i]=(i16)rd16(h+48+2*i);
        } else if (t && !memcmp(h,"strf",4)) {
            if (t->fmt || !n || n>1<<20) return ERR(102);
            t->fmt=malloc(n); t->fmt_size=n;
            if (!t->fmt) return ERR(103);
            if (!fetch(f,at,t->fmt,n)) return ERR(109);
        }
        at+=n;
        if ((n&1) && at<end) at++;
    }
    return at==end?0:ERR(102);
}
static u32 drop_file(Avi *f) {
    u32 refs=--f->refs;
    if (!refs) {
        for (u32 i=0;i<f->count;i++) { free(f->tracks[i].fmt); free(f->tracks[i].blocks); }
        if (f->src.close) f->src.close(&f->src);
        free(f);
    }
    return refs;
}
static u32 open_file(Cpu *c,Avi **out,bool wide,u32 mode,u64 clsid) {
    if (!out || !arg(c,1)) return ERR(106);
    *out=NULL;
    if (mode&0x1003 || clsid) { missing_event(c,"avifil32","open mode"); return ERR(101); }
    char path[4096],host[4096];
    if (wide && w2a(P(u16,1),-1,path,sizeof path)>=sizeof path) return ERR(111);
    if (!path_host(wide?path:P(char,1),host,sizeof host)) return ERR(111);
    Avi *f=calloc(1,sizeof *f);
    if (!f) return ERR(103);
    f->refs=1; f->vt=com_vtable("IAVIFile",file_methods,10);
    u8 h[12];
    u32 hr=0;
    if (!src_file(&f->src,host)) hr=ERR(111);
    else if (!fetch(f,0,h,12) || memcmp(h,"RIFF",4) || memcmp(h+8,"AVI ",4) ||
        rd32(h+4)<4 || rd32(h+4)+8ull>f->src.size) hr=ERR(102);
    else hr=scan(f,12,rd32(h+4)+8ull,0,NULL,false);
    if (!hr && !f->count) hr=ERR(102);
    f->info[3]=f->count;
    for (u32 i=0;!hr && i<f->count;i++) {
        TrackAvi *t=f->tracks+i;
        if (!t->fmt || !t->info[5] || !t->info[6] || t->info[7]>INT_MAX-t->samples) hr=ERR(102);
        t->info[8]=t->samples;
        if (t->info[0]==VIDEO) {
            f->info[7]=t->info[5]; f->info[8]=t->info[6]; f->info[9]=t->samples;
        }
    }
    if (hr) drop_file(f); else *out=f;
    return hr;
}
static u32 get_stream(Avi *f,StreamAvi **out,u32 type,u32 index) {
    if (!out || !f) return ERR(106);
    *out=NULL;
    for (u32 i=0;i<f->count;i++) {
        TrackAvi *t=f->tracks+i;
        if (type && t->info[0]!=type) continue;
        if (index--) continue;
        StreamAvi *s=calloc(1,sizeof *s);
        if (!s) return ERR(103);
        s->vt=com_vtable("IAVIStream",stream_methods,14);
        s->refs=1; s->file=f; s->t=t; f->refs++; *out=s;
        return 0;
    }
    return ERR(115);
}
static u32 open_stream(Cpu *c,bool wide) {
    if (!arg(c,0)) return ERR(106);
    *P(StreamAvi*,0)=NULL;
    Avi *f=NULL;
    u32 hr=open_file(c,&f,wide,U32(4),arg(c,5));
    if (!hr) { hr=get_stream(f,P(StreamAvi*,0),U32(2),U32(3)); drop_file(f); }
    return hr;
}
static u32 drop_stream(StreamAvi *s) {
    u32 refs=--s->refs;
    if (!refs) { drop_file(s->file); free(s); }
    return refs;
}
static u32 info(Cpu *c,bool stream,bool wide) {
    u32 base=stream?76:44,n=base+(wide?128:64);
    if (!arg(c,0) || !arg(c,1)) return ERR(106);
    if (U32(2)<n) return ERR(107);
    memcpy(P(void,1),stream?P(StreamAvi,0)->t->info:P(Avi,0)->info,base);
    memset(P(u8,1)+base,0,n-base);
    if (!stream) memcpy(P(u8,1)+base,wide?(const void*)u"AVI":(const void*)"AVI",wide?6:3);
    return 0;
}
F(AVIFileInit) { (void)c; return 0; } // Không cần đăng ký trình đọc toàn cục.
F(AVIFileExit) { (void)c; return 0; }
F(AVIFileOpenA) { return open_file(c,P(Avi*,0),false,U32(2),arg(c,3)); }
F(AVIFileOpenW) { return open_file(c,P(Avi*,0),true,U32(2),arg(c,3)); }
F(AVIFileAddRef) { return ++P(Avi,0)->refs; }
F(AVIFileRelease) { return drop_file(P(Avi,0)); }
F(AVIFileInfoA) { return info(c,false,false); }
F(AVIFileInfoW) { return info(c,false,true); }
F(AVIFileGetStream) { return get_stream(P(Avi,0),P(StreamAvi*,1),U32(2),U32(3)); }
F(AVIStreamOpenFromFileA) { return open_stream(c,false); }
F(AVIStreamOpenFromFileW) { return open_stream(c,true); }
F(AVIStreamInfoA) { return info(c,true,false); }
F(AVIStreamInfoW) { return info(c,true,true); }
F(AVIStreamAddRef) { return ++P(StreamAvi,0)->refs; }
F(AVIStreamRelease) { return drop_stream(P(StreamAvi,0)); }
#define TRACK P(StreamAvi,0)->t
F(AVIStreamLength) { return TRACK->samples; }
F(AVIStreamStart) { return TRACK->info[7]; }
F(AVIStreamSampleToTime) { return (u32)((double)I32(1)*1000*TRACK->info[5]/TRACK->info[6]+0.5); }
F(AVIStreamTimeToSample) { return (u32)((double)I32(1)*TRACK->info[6]/(1000.*TRACK->info[5])+0.5); }
F(AVIStreamReadFormat) {
    TrackAvi *t=TRACK;
    if (!arg(c,3)) return ERR(106);
    u32 n=arg(c,2)?*P(u32,3):0; *P(u32,3)=t->fmt_size;
    if (arg(c,2)) {
        if (n<t->fmt_size) return ERR(116);
        memcpy(P(void,2),t->fmt,t->fmt_size);
    }
    return 0;
}
static u32 locate(TrackAvi *t,u32 pos) {
    u32 l=0,r=t->n;
    while (l<r) {
        u32 mid=l+(r-l)/2;
        if (t->blocks[mid].first<=pos) l=mid+1; else r=mid;
    }
    return l?l-1:0;
}
F(AVIStreamFindSample) {
    TrackAvi *t=TRACK;
    u32 flags=U32(2),p=flags&8?0:U32(1)-t->info[7];
    if (!t->n) return ~0u;
    if (p>=t->samples) { if (!(flags&4)) return ~0u; p=t->samples-1; }
    if (flags&64) { if (p && !(flags&4)) return ~0u; p=0; }
    Block b=t->blocks[locate(t,p)];
    switch (flags&0xf000) {
        case 0: return p+t->info[7];
        case 0x1000: return t->info[12]?b.size/t->info[12]:1;
        case 0x2000: return (u32)b.offset;
        case 0x3000: return b.size;
        default: return ~0u;
    }
}
F(AVIStreamRead) {
    TrackAvi *t=TRACK;
    u32 pos=U32(1)-t->info[7],unit=t->info[12],want=U32(2),bytes=0,count=0;
    if (arg(c,5)) *P(u32,5)=0;
    if (arg(c,6)) *P(u32,6)=0;
    if (pos>=t->samples) return ERR(115);
    if (I32(2)<-1 || (arg(c,3) && I32(4)<0)) return ERR(106);
    for (u32 i=locate(t,pos);i<t->n && count<want;i++) {
        Block b=t->blocks[i];
        u32 skip=unit*(pos-b.first),n=unit?(b.size-skip)/unit:1;
        if (want==~0u) want=n;
        if (n>want-count) n=want-count;
        u32 size=unit?unit*n:b.size;
        if (size>INT_MAX-bytes || (arg(c,3) && bytes+size>U32(4))) return ERR(116);
        if (arg(c,3) && !fetch(P(StreamAvi,0)->file,b.offset+skip,P(u8,3)+bytes,size)) return ERR(109);
        count+=n; pos+=n; bytes+=size;
    }
    if (arg(c,5)) *P(u32,5)=bytes;
    if (arg(c,6)) *P(u32,6)=count;
    return 0;
}

// Các đoạn delta RLE giữ lại điểm ảnh của khung trước.
static bool unpack_pixels(const u8 *p,size_t n,bool four,u32 w,u32 h,u8 *pixels,u32 stride) {
    u32 x=0,y=0;
    while (n>=2) {
        u32 run=p[0],v=p[1];
        p+=2; n-=2;
        if (!run && !v) { if (y>=h) return false; x=0; y++; continue; }
        if (!run && v==1) return true;
        if (!run && v==2) {
            if (n<2) return false;
            x+=p[0]; y+=p[1]; p+=2; n-=2;
            if (x>w || y>=h) return false;
            continue;
        }
        u32 len=run?run:v,bytes=run?0:four?(len+1)/2:len;
        bytes=(bytes+1)&~1u;
        if (bytes>n || y>=h || x>w || len>w-x) return false;
        u8 *row=pixels+(size_t)stride*y;
        for (u32 i=0;i<len;i++,x++) {
            u8 b=run?v:p[four?i/2:i];
            if (!four) row[x]=b;
            else {
                u8 k=i&1?b&15:b>>4;
                row[x/2]=x&1?(row[x/2]&240)|k:(row[x/2]&15)|(k<<4);
            }
        }
        p+=bytes; n-=bytes;
    }
    return y==h || (y+1==h && x==w);
}
F(AVIStreamGetFrameOpen) {
    TrackAvi *t=TRACK;
    u8 *p=t->fmt;
    if (t->info[0]!=VIDEO || t->fmt_size<40 || rd32(p)<40 || rd32(p)>t->fmt_size || rd16(p+12)!=1) return 0;
    i32 w=rd32(p+4),h=rd32(p+8);
    u32 bits=rd16(p+14),comp=rd32(p+16),colors=rd32(p+32);
    if (w<=0 || w>32768 || !h || h>32768 || h< -32768) return 0;
    if (!(bits==1 || bits==4 || bits==8 || bits==16 || bits==24 || bits==32) ||
        (comp && !(comp==1 && bits==8) && !(comp==2 && bits==4)) ||
        (arg(c,1)>1 && rd16(P(u8,1)+14)!=bits)) {
        missing_event(c,"avifil32","frame format"); return 0;
    }
    if (!colors && bits<=8) colors=1u<<bits;
    u32 hdr=rd32(p)+colors*4;
    if (colors>256 || hdr>t->fmt_size || (h<0 && comp)) return 0;
    u32 stride=((w*bits+31)/32)*4;
    u64 bytes=(u64)stride*abs(h);
    if (bytes>512u<<20) return 0;
    Frames *g=calloc(1,sizeof *g);
    if (!g) return 0;
    g->dib=calloc(1,hdr+bytes);
    if (!g->dib) { free(g); return 0; }
    g->vt=com_vtable("IGetFrame",frame_methods,7);
    g->stream=P(StreamAvi,0); g->stream->refs++; g->refs=1;
    g->header=hdr; g->bytes=bytes; g->stride=stride;
    memcpy(g->dib,p,hdr); memset(g->dib+16,0,4); memcpy(g->dib+20,&g->bytes,4);
    return (u64)g;
}
F(AVIStreamGetFrame) {
    Frames *g=P(Frames,0);
    if (!g) return 0;
    TrackAvi *t=g->stream->t;
    u32 index=U32(1)-t->info[7],comp=rd32(t->fmt+16);
    if (index>=t->n) return 0;
    u8 *dst=g->dib+g->header;
    if (index+1<g->next) { g->next=0; memset(dst,0,g->bytes); }
    if (!comp) {
        while (index && !t->blocks[index].size) index--;
        Block b=t->blocks[index];
        if (b.size<g->bytes || !fetch(g->stream->file,b.offset,dst,g->bytes)) return 0;
    } else while (g->next<=index) {
        Block b=t->blocks[g->next];
        if (b.size) {
            u8 *p=malloc(b.size);
            if (!p) return 0;
            bool ok=fetch(g->stream->file,b.offset,p,b.size) &&
                unpack_pixels(p,b.size,comp==2,rd32(g->dib+4),rd32(g->dib+8),dst,g->stride);
            free(p);
            if (!ok) { g->next=0; memset(dst,0,g->bytes); return 0; }
        }
        g->next++;
    }
    return (u64)g->dib;
}
F(frame_add) { return ++P(Frames,0)->refs; }
F(frame_release) {
    Frames *g=P(Frames,0);
    u32 n=--g->refs;
    if (!n) { free(g->dib); drop_stream(g->stream); free(g); }
    return n;
}
F(AVIStreamGetFrameClose) {
    if (!arg(c,0)) return ERR(108);
    av_frame_release(c); return 0;
}
F(query) {
    if (!arg(c,2)) return 0x80004003u;
    *P(u64,2)=0;
    u64 vt=*P(u64,0);
    int k=vt==com_vtable("IAVIFile",file_methods,10)?0:vt==com_vtable("IAVIStream",stream_methods,14)?1:3;
    Guid id={0x20020+k,0,0,{192,0,0,0,0,0,0,70}};
    if (!P(Guid,1)->a) id.a=0;
    if (!guid_eq(&id,P(Guid,1))) return 0x80004002u;
    if (!k) av_AVIFileAddRef(c);
    else if (k==1) av_AVIStreamAddRef(c);
    else av_frame_add(c);
    *P(u64,2)=arg(c,0); return 0;
}
F(readonly) { return arg(c,0)?ERR(114):ERR(108); }
F(unsupported) { missing_event(c,"avifil32","stream extension"); return ERR(101); }
static const ApiFn file_methods[10]={av_query,av_AVIFileAddRef,av_AVIFileRelease,av_AVIFileInfoW,
    av_AVIFileGetStream,av_readonly,av_readonly,av_unsupported,av_readonly,av_readonly};
static const ApiFn stream_methods[14]={av_query,av_AVIStreamAddRef,av_AVIStreamRelease,av_unsupported,
    av_AVIStreamInfoW,av_AVIStreamFindSample,av_AVIStreamReadFormat,av_readonly,av_AVIStreamRead,
    av_readonly,av_readonly,av_unsupported,av_readonly,av_readonly};
static const ApiFn frame_methods[7]={av_query,av_frame_add,av_frame_release,av_AVIStreamGetFrame,
    av_unsupported,av_unsupported,av_unsupported};

typedef struct { u64 dc,palette; u8 *header; u32 size; } Draw;
F(DrawDibOpen) { (void)c; return (u64)calloc(1,sizeof(Draw)); }
F(DrawDibEnd) {
    Draw *d=P(Draw,0);
    if (!d) return 0;
    free(d->header); d->header=NULL; d->size=0; d->dc=0; return 1;
}
F(DrawDibClose) { if (!av_DrawDibEnd(c)) return 0; free(P(Draw,0)); return 1; }
static bool configure(Draw *d,u64 dc,u8 *h) {
    if (!d || !dc || !h || rd32(h)<40 || rd32(h)>124 || rd32(h+16)>3) return false;
    u32 colors=rd32(h+32),bits=rd16(h+14);
    if (!colors && bits<=8) colors=1u<<bits;
    if (colors>256) return false;
    u32 size=rd32(h)+colors*4+(rd32(h)==40 && rd32(h+16)==3?12:0);
    u8 *p=malloc(size);
    if (!p) return false;
    memcpy(p,h,size); free(d->header);
    d->header=p; d->size=size; d->dc=dc; return true;
}
F(DrawDibBegin) { return configure(P(Draw,0),arg(c,1),P(u8,4)); }
F(DrawDibDraw) {
    Draw *d=P(Draw,0);
    if (!d) return 0;
    u64 dc=arg(c,1)?arg(c,1):d->dc;
    if (arg(c,6) && !configure(d,dc,P(u8,6))) return 0;
    if (!d->header || !dc) return 0;
    u64 bits=arg(c,7);
    if (!bits && arg(c,6)) bits=arg(c,6)+d->size;
    if (!bits || rd32(d->header+8)==0x80000000u) return 0;
    int w=I32(10)==-1?(int)rd32(d->header+4):I32(10);
    int h=I32(11)==-1?abs((i32)rd32(d->header+8)):I32(11);
    u64 a[]={dc,arg(c,2),arg(c,3),I32(4)==-1?w:I32(4),I32(5)==-1?h:I32(5),
        arg(c,8),arg(c,9),w,h,bits,(u64)d->header,0,0xcc0020};
    u64 fn=api_address("gdi32","StretchDIBits");
    return fn && (i32)guest_call(c,fn,13,a)>0;
}
F(VideoForWindowsVersion) { (void)c; return 0x010a0000; }
#include "vfw_codec.inc"
#define A(n) {"avifil32",#n,av_##n,NULL}
#define D(n) {"msvfw32",#n,av_##n,NULL}
const Api api_avi[]={
    A(AVIFileInit),A(AVIFileExit),A(AVIFileOpenA),A(AVIFileOpenW),A(AVIFileAddRef),A(AVIFileRelease),
    A(AVIFileInfoA),A(AVIFileInfoW),A(AVIFileGetStream),A(AVIStreamOpenFromFileA),A(AVIStreamOpenFromFileW),
    A(AVIStreamInfoA),A(AVIStreamInfoW),A(AVIStreamAddRef),A(AVIStreamRelease),A(AVIStreamLength),
    A(AVIStreamStart),A(AVIStreamReadFormat),A(AVIStreamRead),A(AVIStreamFindSample),A(AVIStreamTimeToSample),
    A(AVIStreamSampleToTime),A(AVIStreamGetFrameOpen),A(AVIStreamGetFrame),A(AVIStreamGetFrameClose),
    D(ICInfo),D(ICOpen),D(ICClose),D(ICGetInfo),D(ICSendMessage),D(ICCompress),D(ICDecompress),
    D(DrawDibOpen),D(DrawDibClose),D(DrawDibDraw),D(DrawDibBegin),D(DrawDibEnd),D(VideoForWindowsVersion),{0}
};
