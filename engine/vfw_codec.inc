// Video for Windows. Bottom-up, indexed 8-bit DIB <-> RLE8 key frames.
// This codec is opt-in via ICOpen. It never touches the game's swap chain.
enum { IC_NO=-1, IC_FMT=-2, IC_ARG=-6, IC_SIZE=-7, IC_HANDLE=-8 };
enum { IC_MRLE=CC4('M','R','L','E'), IC_VIDEO=CC4('v','i','d','c'), IC_SLOTS=64, IC_LIMIT=256*1024*1024 };
typedef struct {
    u32 size,type,handler,flags,version,icm;
    u16 name[16],description[128],driver[128];
} IcInfo;
_Static_assert(sizeof(IcInfo)==568,"VfW ICINFO");
static _Atomic u32 ic_keys[IC_SLOTS], ic_next;

static bool ic_fourcc(u32 code,u32 other) {
    return (code|0x20202020u)==(other|0x20202020u);
}
static bool ic_valid(u64 h) {
    return h && h<=UINT32_MAX && atomic_load(&ic_keys[h%IC_SLOTS])==h;
}
static i64 ic_info(IcInfo *info,u64 bytes) {
    if (!info || bytes<sizeof *info) return 0;
    *info=(IcInfo){.size=sizeof *info,.type=IC_VIDEO,.handler=IC_MRLE,.version=0x10000,.icm=0x0104,
        .name=u"Vigil RLE8",.description=u"Vigil DIB RLE8",.driver=u"msvfw32.dll"};
    return sizeof *info;
}
F(ICInfo) {
    return (!U32(0) || ic_fourcc(U32(0),IC_VIDEO)) &&
        (!U32(1) || ic_fourcc(U32(1),IC_MRLE)) && ic_info(P(IcInfo,2),sizeof(IcInfo));
}
F(ICOpen) {
    if (!ic_fourcc(U32(0),IC_VIDEO) || (U32(1) && !ic_fourcc(U32(1),IC_MRLE)) ||
        !U32(2) || U32(2)>5) return 0;
    // Never expose host pointers as handles. An old handle cannot close a
    // different codec instance when its slot is reused.
    u32 base=atomic_fetch_add(&ic_next,IC_SLOTS);
    for (u32 i=0;i<IC_SLOTS;i++) {
        u32 key=0x40000000u|(base&0x3fffffc0u)|i, empty=0;
        if (atomic_compare_exchange_strong(&ic_keys[i],&empty,key)) return key;
    }
    return 0;
}
F(ICClose) {
    u64 h=arg(c,0);
    u32 key=(u32)h;
    return h && h<=UINT32_MAX && atomic_compare_exchange_strong(&ic_keys[key%IC_SLOTS],&key,0)?0:IC_HANDLE;
}
F(ICGetInfo) {
    return ic_valid(arg(c,0))?ic_info(P(IcInfo,1),U32(2)):0;
}
typedef struct { u32 w,h,stride,bytes,cap,hdr; } IcLayout;
static bool ic_layout(const u8 *h,bool packed,IcLayout *l) {
    if (!h || rd32(h)!=40 || rd16(h+12)!=1 || rd16(h+14)!=8 ||
        rd32(h+16)!=(u32)packed || rd32(h+32)>256) return false;
    u32 w=rd32(h+4),height=rd32(h+8);
    if (!w || w>INT_MAX || !height || height>INT_MAX) return false;
    u32 stride=(w+3u)&~3u;
    u64 bytes=(u64)stride*height,cap=((u64)w*2+2)*height+2;
    if (bytes>IC_LIMIT || cap>IC_LIMIT) return false;
    u32 colors=rd32(h+32);
    *l=(IcLayout){w,height,stride,(u32)bytes,(u32)cap,40+4*(colors?colors:256)};
    return true;
}
static bool ic_compatible(const u8 *fmt,bool packed,const IcLayout *l) {
    IcLayout out;
    return ic_layout(fmt,packed,&out) && l->w==out.w && l->h==out.h;
}
static void ic_put(u8 *p,u32 v) { memcpy(p,&v,4); }
static inline u32 ic_run(const u8 *s,u32 n) {
    u32 len=1;
    while (len<n && len<255 && s[len]==s[0]) len++;
    return len;
}
// Every output command checks remaining capacity before the first write.
static u32 ic_pack(const u8 *input,const IcLayout *l,u8 *dst,u32 cap) {
    u32 size=0;
    for (u32 y=0;y<l->h;y++) {
        const u8 *row=input+(size_t)y*l->stride;
        for (u32 x=0;x<l->w;) {
            if (cap-size<2) return 0;
            u32 same=ic_run(row+x,l->w-x);
            if (same>=3 || l->w-x<3) {
                dst[size++]=(u8)same; dst[size++]=row[x]; x+=same; continue;
            }
            // Literal packets 0, 1 and 2 are reserved escape codes.
            u32 count=1;
            while (count<255 && x+count<l->w) {
                u32 i=x+count;
                if (i+2<l->w && row[i]==row[i+1] && row[i]==row[i+2]) break;
                count++;
            }
            if (count<3) {
                dst[size++]=(u8)same; dst[size++]=row[x]; x+=same;
            } else {
                if (cap-size<2+count+(count&1)) return 0;
                dst[size++]=0; dst[size++]=(u8)count;
                memcpy(dst+size,row+x,count); size+=count;
                if (count&1) dst[size++]=0;
                x+=count;
            }
        }
        if (cap-size<2) return 0;
        dst[size++]=0; dst[size++]=0;
    }
    if (cap-size<2) return 0;
    dst[size++]=0; dst[size++]=1;
    return size;
}
static i64 ic_frame(bool compress,u8 *src,const u8 *pixels,u8 *out,u8 *dst,u32 *ck,u32 *flags) {
    IcLayout l;
    if (!ic_layout(src,!compress,&l) || !ic_compatible(out,compress,&l)) return IC_FMT;
    if (!pixels || !dst || pixels==dst) return IC_ARG;
    u32 in=rd32(src+20),capacity=rd32(out+20);
    if (!compress) {
        if (!in || in>IC_LIMIT || (capacity && capacity<l.bytes)) return IC_SIZE;
        if (!unpack_pixels(pixels,in,false,l.w,l.h,dst,l.stride)) return IC_FMT;
        ic_put(out+20,l.bytes);
    } else {
        if (in && in<l.bytes) return IC_SIZE;
        u32 written=ic_pack(pixels,&l,dst,capacity?capacity:l.cap);
        if (!written) return IC_SIZE;
        ic_put(out+20,written);
        if (ck) *ck=CC4('0','0','d','c');
        if (flags) *flags=0x10;
    }
    return 0;
}
F(ICCompress) {
    if (!ic_valid(arg(c,0))) return IC_HANDLE;
    return ic_frame(true,P(u8,4),P(u8,5),P(u8,2),P(u8,3),P(u32,6),P(u32,7));
}
F(ICDecompress) {
    if (!ic_valid(arg(c,0))) return IC_HANDLE;
    return ic_frame(false,P(u8,2),P(u8,3),P(u8,4),P(u8,5),NULL,NULL);
}
static void *ic_pointer(const u8 *p,unsigned n) {
    u64 v=0;
    u32 size=wow_on?4:8;
    memcpy(&v,p+n*size,size);
    return (void *)v;
}
F(ICSendMessage) {
    if (!ic_valid(arg(c,0))) return IC_HANDLE;
    u32 msg=U32(1);
    u8 *a=P(u8,2),*b=P(u8,3);
    if (msg==0x5002) return ic_info((IcInfo *)a,arg(c,3));
    if (msg==0x5000 || msg==0x5001) return !b?0:IC_NO;
    if (msg==0x4009 || msg==0x400e) return 0;
    if (msg==0x4008 || msg==0x400d) {
        bool enc=msg==0x4008;
        if (!a || arg(c,3)<(enc?(wow_on?48u:88u):(wow_on?24u:48u))) return IC_SIZE;
        return ic_frame(enc,ic_pointer(a,enc?3:1),ic_pointer(a,enc?4:2),
            ic_pointer(a,enc?1:3),ic_pointer(a,enc?2:4),enc?ic_pointer(a,5):NULL,enc?ic_pointer(a,6):NULL);
    }
    if (msg<0x4004 || msg>0x400c) return IC_NO;
    bool enc=msg<0x400a;
    IcLayout l;
    if (!ic_layout(a,!enc,&l)) return IC_FMT;
    if (msg==0x4004 || msg==0x400a) {
        if (!b) return l.hdr;
        memmove(b,a,l.hdr);
        ic_put(b+16,enc?1:0);
        ic_put(b+20,enc?l.cap:l.bytes);
        return 0;
    }
    if (b && !ic_compatible(b,enc,&l)) return IC_FMT;
    if (msg==0x4005) return l.cap;
    if ((msg==0x4007 || msg==0x400c) && !b) return IC_ARG;
    return 0;
}
