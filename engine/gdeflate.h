// GDeflate (NVIDIA nvCOMP), luồng TileStream của DirectStorage.
// Mỗi lượt lấy một ký hiệu trên từng làn, khoảng cách chậm một lượt.
typedef struct { u64 bits; unsigned n; } GdLane;
typedef struct { const u8 *p; size_t left; GdLane lanes[32]; } GdBits;
typedef struct { int count[16], sym[288]; } GdTree;

static u32 gd_word(const u8 *p) { u32 w; memcpy(&w,p,4); return w; }
static bool gd_fill(GdBits *b, unsigned i) {
    GdLane *l = b->lanes + (i & 31);
    if (l->n < 32) {
        if (b->left < 4) return false;
        l->bits |= (u64)gd_word(b->p) << l->n;
        l->n += 32; b->p += 4; b->left -= 4;
    }
    return true;
}
static unsigned gd_take(GdBits *b, unsigned i, unsigned n) {
    GdLane *l = b->lanes + (i & 31);
    unsigned x = l->bits & ((1u << n)-1);
    l->bits >>= n; l->n -= n; return x;
}
static bool gd_tree(GdTree *t, const u8 *len, int n, int limit) {
    int next[16], left = 1, sum = 0;
    memset(t,0,sizeof *t);
    for (int j=0;j<n;j++) if (len[j]) t->count[len[j]]++;
    for (int j=1;j<=limit;j++) {
        left = left*2 - t->count[j]; if (left<0) return false;
        next[j]=sum; sum+=t->count[j];
    }
    if (left && (limit==7 || sum>1 || sum!=t->count[1])) return false;
    for (int j=0;j<n;j++) if (len[j]) t->sym[next[len[j]]++]=j;
    return true;
}
static int gd_code(GdBits *b, int i, const GdTree *t) {
    int x=0, base=0;
    for (int j=1;j<=15;j++) {
        x=x*2+gd_take(b,i,1);
        if (x<t->count[j]) return t->sym[base+x];
        base+=t->count[j]; x-=t->count[j];
    }
    return -1;
}
static bool gd_tables(GdBits *b, int type, GdTree *lit, GdTree *dist) {
    u8 len[320]; int nl=288, nd=32;
    if (type==1) {
        for (int j=0;j<288;j++) len[j]=j<144?8:j<256?9:j<280?7:8;
        memset(len+288,5,32);
    } else {
        static const u8 order[]={16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15};
        nl=257+gd_take(b,0,5); nd=1+gd_take(b,0,5);
        int nc=4+gd_take(b,0,4);
        if (nl>286 || !gd_fill(b,0)) return false;
        u8 cl[19]={0}; GdTree codes;
        for (int i=0;i<nc;i++) { cl[order[i]]=gd_take(b,i,3); if (!gd_fill(b,i)) return false; }
        if (!gd_tree(&codes,cl,19,7)) return false;
        for (int at=0,i=0;at<nl+nd;i++) {
            int s=gd_code(b,i,&codes), n=1;
            if (s<0 || (s==16 && !at)) return false;
            if (s>=16) {
                n=(s==18?11:3)+gd_take(b,i,s==16?2:s==17?3:7);
                s=s==16?len[at-1]:0;
            }
            if (n>nl+nd-at || !gd_fill(b,i)) return false;
            memset(len+at,s,n); at+=n;
        }
    }
    return len[256] && gd_tree(lit,len,nl,15) && gd_tree(dist,len+nl,nd,15);
}
static bool gd_tile(const u8 *p, size_t size, u8 *out, unsigned cap) {
    GdBits b={.p=p,.left=size};
    for (int i=0;i<32;i++) if (!gd_fill(&b,i)) return false;
    unsigned pos=0, last;
    do {
        last=gd_take(&b,0,1);
        int type=gd_take(&b,0,2);
        if (type==3 || !gd_fill(&b,0)) return false;
        if (!type) {
            unsigned n=gd_take(&b,0,16);
            if (n>cap-pos || !gd_fill(&b,0)) return false;
            for (unsigned i=0;i<n;i++) { out[pos++]=gd_take(&b,i,8); if (!gd_fill(&b,i)) return false; }
            continue;
        }
        GdTree lit,dist;
        if (!gd_tables(&b,type,&lit,&dist)) return false;
        unsigned offset[32], length[32]={0}, pending=0;
        bool end=false;
        for (int i=0;!end || pending;i=(i+1)&31) {
            if (length[i]) {
                int s=gd_code(&b,i,&dist); if (s<0) return false;
                unsigned e=s<4?0:(s/2-1);
                unsigned d=1+(s<4?(unsigned)s:((2u+(s&1))<<e)+gd_take(&b,i,e));
                if (d>offset[i]) return false;
                for (unsigned k=offset[i];k<offset[i]+length[i];k++) out[k]=out[k-d];
                length[i]=0; pending--;
            } else if (!end) {
                int s=gd_code(&b,i,&lit);
                if (s<0 || s>285) return false;
                if (s==256) end=true;
                else if (s<256) { if (pos==cap) return false; out[pos++]=s; }
                else {
                    unsigned k=s-257, e=k<8?0:k/4-1;
                    unsigned n=3+(k==28?gd_take(&b,i,16):k<8?k:((4+(k&3))<<e)+gd_take(&b,i,e));
                    if (n>cap-pos) return false;
                    offset[i]=pos; length[i]=n; pending++; pos+=n;
                }
            }
            if (!gd_fill(&b,i)) return false;
        }
    } while (!last);
    return pos==cap;
}
