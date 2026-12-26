// Kiểm HLSL -> DXBC -> SPIR-V, không cần thiết bị Vulkan.
#include "../d3d_spv.h"
#include "../toi_uu.h"
#include <strings.h>

bool wow_on;
_Atomic u8 vg_opt[OPT_COUNT];
_Atomic u64 vg_opt_hits[OPT_COUNT], vg_opt_gain[OPT_COUNT];
bool path_host(const char *p, char *out, size_t n) { (void)p; (void)out; (void)n; return false; }
u32 com_call(void *p, int i, int n, const u64 *a) { (void)p; (void)i; (void)n; (void)a; return 0; }
bool spv_check(const u32 *, size_t);

#define TEST(x) do { if (!(x)) { fprintf(stderr,"line %d: %s\n",__LINE__,#x); exit(1); } } while (0)
enum { FLAT=1, NP=2, CENTER=4, SAMPLE=8 };
static const char *qual[] = { "", "nointerpolation", "linear", "centroid", "noperspective",
                              "noperspective centroid", "sample", "noperspective sample" };
static const int expected[] = { 0, FLAT, 0, CENTER, NP, NP|CENTER, SAMPLE, NP|SAMPLE };

static void inspect(const Shader *s, int mode, bool pair, u32 component) {
    bool ps = s->stage == SH_PS;
    const ShElem *sig = ps ? s->in : s->out;
    int found = 0;
    for (int i=0; i<(ps ? s->in_n : s->out_n); i++) if (!strcasecmp(sig[i].name,"TEXCOORD")) {
        TEST(sig[i].reg==1 && sig[i].mask==(1u<<component) && !sig[i].index && sig[i].type==3);
        found++;
    }
    TEST(found==1 && spv_check(s->code,s->words));
    u32 id=0, storage=ps ? SpvStorageClassInput : SpvStorageClassOutput;
    u32 col=0;
    int flags=0, access=0, scale=0, cap=0, var=0;
    const u32 *end=s->code+s->words;
    for (const u32 *w=s->code+5; w<end; w+=w[0]>>16)
        if ((w[0]&65535)==SpvOpDecorate && w[2]==SpvDecorationLocation && w[3]==1) {
            TEST(!id);
            id=w[1];
        }
    TEST(id);
    for (const u32 *w=s->code+5; w<end; w+=w[0]>>16) {
        u32 op=w[0]&65535;
        if (op==SpvOpVariable && w[2]==id) { TEST(w[3]==storage); var++; }
        if (op==SpvOpCapability && w[1]==SpvCapabilitySampleRateShading) cap++;
        if (op==SpvOpVectorTimesScalar) scale++;
        if (ps ? op==SpvOpLoad && w[3]==id : op==SpvOpStore && w[1]==id) access++;
        if (op!=SpvOpDecorate) continue;
        if (w[1]==id && w[2]==SpvDecorationComponent) col=w[3];
        int f=w[2]==SpvDecorationFlat ? FLAT : w[2]==SpvDecorationNoPerspective ? NP :
              w[2]==SpvDecorationCentroid ? CENTER : w[2]==SpvDecorationSample ? SAMPLE : 0;
        if (f) { TEST(ps && w[1]==id && !(flags&f)); flags|=f; }
    }
    TEST(col==component && var==1 && access && scale==pair);
    TEST(flags==(ps && !pair ? expected[mode] : 0));
    TEST(cap==(ps && mode>=6) && s->sample_rate==(cap!=0));
}

static void run_case(int mode, int opt, bool ps, bool pair, const char *dir) {
    char src[512];
    snprintf(src,sizeof src,ps ?
        "float4 main(float4 p:SV_Position,%s float u:TEXCOORD0):SV_Target {return float4(u>=0.5?1:0,0,0,saturate(p.z*2));}" :
        "struct V {float4 p:SV_Position; %s float u:TEXCOORD0;};"
        "V main(uint i:SV_VertexID){ V o; float w=1+i;"
        "o.p=float4(i==1?3:-1,i==2?-3:1,0.5,1)*w; o.u=i==1?2:0;return o;}",qual[mode]);
    void *blob=NULL;
    char *msg=NULL;
    size_t size=0;
    vg_opt[OPT_GPU_SPV]=opt;
    u32 hr=hlsl_compile(src,strlen(src),"uv","main",ps?"ps_5_0":"vs_5_0",0,&blob,&size,&msg);
    if (hr && msg) fprintf(stderr,"%s\n",msg);
    free(msg);
    TEST(!hr && blob);
    TEST(dxbc_linear_mask(blob,size)==(ps && mode==4 ? 2u : 0u));
    if (ps && pair) {
        const char *vs[] = {
            "struct V {float4 p:SV_Position; noperspective float u:TEXCOORD0;};"
            "V main(uint i:SV_VertexID){ V o; float w=1+i;"
            "o.p=float4(i==1?3:-1,i==2?-3:1,0.5,1)*w; o.u=i==1?2:0;return o;}",
            "struct V{float4 p:SV_Position;float u:TEXCOORD1;};"
            "V main(float4 p:POSITION){V o;o.p=p;o.u=p.x;return o;}"
        };
        for (int k=0;k<2;k++) {
            void *v=NULL;
            size_t n=0;
            TEST(!hlsl_compile(vs[k],strlen(vs[k]),"pair","main","vs_5_0",0,&v,&n,NULL));
            TEST(dxbc_linear_pair(v,n,blob,size,2)==(k==0));
            TEST(!dxbc_linear_pair(v,n,blob,size,4));
            TEST(!dxbc_linear_pair(v,16,blob,size,2));
            free(v);
        }
    }
    if (ps) {
        u32 len;
        const u32 *t=(const void *)dxbc_chunk(blob,size,"SHEX",&len);
        TEST(t && len>=8);
        int count=0;
        for (u32 i=2; i<len/4;) {
            u32 n=t[i]>>24&127;
            TEST(n && n<=len/4-i);
            if ((t[i]&2047)==98) {
                TEST(n==3 && (int)(t[i]>>11&15)==mode && t[i+2]==1 && (t[i+1]&240)==16);
                count++;
            }
            i+=n;
        }
        TEST(count==1);
    }
    ShOpts o={0};
    o.spec[6]=pair ? 2 : 0;
    Shader s;
    TEST(shader_dxbc(blob,size,&o,&s));
    TEST(s.stage==(ps ? SH_PS : SH_VS));
    inspect(&s,mode,pair,0);
    if (dir) {
        char path[512];
        int n=snprintf(path,sizeof path,"%s/uv-%d-%d-%d-%d.spv",dir,mode,opt,ps,pair);
        TEST(n>0 && (size_t)n<sizeof path);
        FILE *fp=fopen(path,"wb");
        TEST(fp && fwrite(s.code,4,s.words,fp)==s.words && !fclose(fp));
    }
    shader_free(&s);
    free(blob);
}
// Hai kênh cùng thanh ghi, kênh thứ ba có chế độ khác và một trường hợp đánh giá lại.
static void check_masks(void) {
    const char *src[] = {
        "float4 main(float4 p:SV_Position,noperspective float u:TEXCOORD0,"
        "noperspective float v:TEXCOORD1,linear float a:TEXCOORD2):SV_Target{return float4(u,v,a,p.z);}",
        "float4 main(float4 p:SV_Position,noperspective float u:TEXCOORD0):SV_Target"
        "{return float4(EvaluateAttributeCentroid(u),0,0,p.z);}"
    };
    for (int i=0;i<2;i++) {
        void *b=NULL;
        size_t n=0;
        TEST(!hlsl_compile(src[i],strlen(src[i]),"packed","main","ps_5_0",0,&b,&n,NULL));
        TEST(dxbc_linear_mask(b,n)==(i ? 0u : 2u));
        TEST(!dxbc_linear_mask(b,16));
        Shader s;
        ShOpts o={0};
        TEST(shader_dxbc(b,n,&o,&s));
        TEST(spv_check(s.code,s.words));
        if (!i) {
            TEST(s.in_n==4 && s.in[1].reg==1 && s.in[2].reg==1 && s.in[3].reg==2);
            TEST(s.in[1].mask==1 && s.in[2].mask==2 && s.in[3].mask==1);
        }
        shader_free(&s);
        free(b);
    }
}
static void run_dxil(int mode, int opt, int ps, const char *dir) {
    char path[512];
    unsigned char blob[8192];
    int n=snprintf(path,sizeof path,"%s/uv-%d-%d.dxil",dir,mode,ps);
    TEST(n>0 && (size_t)n<sizeof path);
    FILE *fp=fopen(path,"rb");
    TEST(fp);
    size_t size=fread(blob,1,sizeof blob,fp);
    TEST(size && size<sizeof blob && !fclose(fp));
    ShOpts o={0};
    Shader s;
    vg_opt[OPT_GPU_SPV]=opt;
    TEST(!dxbc_linear_mask(blob,size));
    TEST(shader_dxbc(blob,size,&o,&s));
    TEST(s.stage==(ps ? SH_PS : SH_VS));
    inspect(&s,mode,false,2);
    n=snprintf(path,sizeof path,"%s/uv-dxil-%d-%d-%d.spv",dir,mode,opt,ps);
    TEST(n>0 && (size_t)n<sizeof path);
    fp=fopen(path,"wb");
    TEST(fp && fwrite(s.code,4,s.words,fp)==s.words && !fclose(fp));
    shader_free(&s);
}

int main(int argc,char **argv) {
    check_masks();
    for (int m=1;m<=7;m++) for (int opt=0;opt<=1;opt++) for (int ps=0;ps<=1;ps++)
        for (int pair=0;pair<=(m==4);pair++) run_case(m,opt,ps,pair,argc>1?argv[1]:NULL);
    if (argc>2) {
        for (int m=1;m<=7;m++) for (int opt=0;opt<=1;opt++) for (int ps=0;ps<=1;ps++)
            run_dxil(m,opt,ps,argv[1]);
        puts("OK 28 DXIL");
    }
    puts("OK 32 SM5");
    return 0;
}
