// NHWC FP16 RGB with one replicated border texel. The output excludes the border.
// Separate graphs: RCAS at 1:1 in display space, Optics Light at exactly 2x.
typedef struct {
    Driver *d;
    uint32_t h,w,none,one,valid,input,ops;
    bool failed;
    __fp16 weights[12][27], zero[12], taps[5][3][27];
} Filter;

static uint32_t arg(Filter *f,int type,int rank,const uint32_t *shape,const void *v,size_t size) {
    uint32_t id=0;
    if (!f->failed && operand(f->d,&id,type,rank,shape,0,v,size)) f->failed=true;
    return id;
}
static uint32_t integer(Filter *f,int x) { return arg(f,ANEURALNETWORKS_INT32,0,NULL,&x,4); }
static uint32_t constant(Filter *f,float x) {
    __fp16 v=x;
    return arg(f,ANEURALNETWORKS_TENSOR_FLOAT16,1,(uint32_t[]){1},&v,2);
}
static uint32_t op(Filter *f,int type,int count,uint32_t *args,int channels,int scale) {
    uint32_t shape[]={1,f->h*scale,f->w*scale,channels};
    uint32_t out=arg(f,ANEURALNETWORKS_TENSOR_FLOAT16,4,shape,NULL,0);
    if (!f->failed && f->d->Model_addOperation(f->d->model,type,count,args,1,&out)) f->failed=true;
    f->ops++;
    return out;
}
static uint32_t conv(Filter *f,uint32_t src,int k,int channels,const void *weights) {
    uint32_t shape[]={channels,k,k,3};
    uint32_t w=arg(f,ANEURALNETWORKS_TENSOR_FLOAT16,4,shape,weights,channels*k*k*6);
    uint32_t bias=arg(f,ANEURALNETWORKS_TENSOR_FLOAT16,1,shape,f->zero,2*channels);
    return op(f,ANEURALNETWORKS_CONV_2D,7,(uint32_t[]){src,w,bias,f->valid,f->one,f->one,f->none},channels,1);
}
static uint32_t pair_op(Filter *f,int type,uint32_t x,uint32_t y,int c) {
    int n=(type==ANEURALNETWORKS_MINIMUM || type==ANEURALNETWORKS_MAXIMUM)?2:3;
    return op(f,type,n,(uint32_t[]){x,y,f->none},c,1);
}
#define BIN(t,x,y,c) pair_op(f,ANEURALNETWORKS_##t,x,y,c)
static uint32_t smooth_weight(Filter *f,uint32_t span,float a,float b) {
    uint32_t t=BIN(SUB,span,constant(f,a),1);
    t=BIN(MUL,t,constant(f,1/(b-a)),1);
    t=BIN(MAXIMUM,t,constant(f,0),1);
    t=BIN(MINIMUM,t,constant(f,1),1);
    uint32_t q=BIN(MUL,t,t,1), r=BIN(MUL,t,constant(f,2),1);
    r=BIN(SUB,constant(f,3),r,1);
    return BIN(MUL,q,r,1);
}
static uint32_t reduce_rgb(Filter *f,int type,uint32_t x) {
    int axis=3;
    uint8_t keep=1;
    uint32_t a=arg(f,ANEURALNETWORKS_TENSOR_INT32,1,(uint32_t[]){1},&axis,4);
    uint32_t b=arg(f,ANEURALNETWORKS_BOOL,0,NULL,&keep,1);
    return op(f,type,3,(uint32_t[]){x,a,b},1,1);
}
static uint32_t rcas_graph(Filter *f,float gain) {
    static const __fp16 luma[]={.2126,.7152,.0722};
    int offsets[]={4,3,5,1,7};
    uint32_t lo=0,hi=0,low=0,high=0,center=0,y=0,sum=0;
    for(int i=0;i<5;i++) {
        for(int c=0;c<3;c++) f->taps[i][c][3*offsets[i]+c]=1;
        uint32_t rgb=conv(f,f->input,3,3,f->taps[i]);
        uint32_t u=conv(f,rgb,1,1,luma);
        if(!i) { center=lo=hi=rgb; y=low=high=u; continue; }
        lo=BIN(MINIMUM,lo,rgb,3); hi=BIN(MAXIMUM,hi,rgb,3);
        low=BIN(MINIMUM,low,u,1); high=BIN(MAXIMUM,high,u,1);
        sum=i==1?u:BIN(ADD,sum,u,1);
    }
    uint32_t span=BIN(SUB,high,low,1);
    uint32_t weight=smooth_weight(f,span,.008f,.04f);
    uint32_t end=smooth_weight(f,span,.2f,.55f);
    end=BIN(SUB,constant(f,1),end,1);
    weight=BIN(MUL,weight,end,1);
    weight=BIN(MUL,weight,constant(f,gain),1);
    sum=BIN(MUL,sum,constant(f,.25),1);
    uint32_t delta=BIN(SUB,y,sum,1);
    delta=BIN(MUL,weight,delta,1);
    lo=BIN(SUB,lo,center,3); hi=BIN(SUB,hi,center,3);
    lo=reduce_rgb(f,ANEURALNETWORKS_REDUCE_MAX,lo);
    hi=reduce_rgb(f,ANEURALNETWORKS_REDUCE_MIN,hi);
    delta=BIN(MAXIMUM,delta,lo,1);
    delta=BIN(MINIMUM,delta,hi,1);
    return BIN(ADD,center,delta,3);
}
#undef BIN
static uint32_t optics_graph(Filter *f) {
    // lightUV at quarter texel: mix(.25, smoothstep(0,1,.25), .35)
    const float t=.2171875f;
    for(int p=0;p<4;p++) for(int c=0;c<3;c++) {
        int dx=p&1?1:-1,dy=p&2?3:-3;
        __fp16 *w=f->weights[3*p+c];
        w[12+c]=(1-t)*(1-t);
        w[3*(4+dx)+c]=w[3*(4+dy)+c]=t*(1-t);
        w[3*(4+dx+dy)+c]=t*t;
    }
    uint32_t v=conv(f,f->input,3,12,f->weights);
    uint32_t block=integer(f,2);
    return op(f,ANEURALNETWORKS_DEPTH_TO_SPACE,2,(uint32_t[]){v,block},3,2);
}
#include "npu_int8.inc"

static int compile_filter(Driver *d,const NpuGraph *g) {
    Filter f={.d=d,.w=g->width,.h=g->height};
    if(d->Model_create(&d->model)) return NPU_DRIVER;
    QuantParams q={0};
    uint32_t shape[]={1,f.h+2,f.w+2,3};
    f.input=g->fp16 ? arg(&f,ANEURALNETWORKS_TENSOR_FLOAT16,4,shape,NULL,0)
                    : qarg(&f,4,shape,1.f/255,-128,NULL,0);
    f.none=integer(&f,0); f.one=integer(&f,1); f.valid=integer(&f,2);
    uint32_t x;
    if(g->fp16) x=g->filter==NPU_RCAS?rcas_graph(&f,g->gain):optics_graph(&f);
    else x=g->filter==NPU_RCAS?qrcas(&f,&q,g->gain):qoptics(&f,&q);
    if(f.failed || d->Model_identifyInputsAndOutputs(d->model,1,&f.input,1,&x) || d->Model_finish(d->model)) return NPU_DRIVER;
    double start=now_ms();
    if(d->neuron) {
        if(d->Compilation_create(d->model,&d->comp)) return NPU_DRIVER;
    } else {
        const void *devices[]={d->device};
        bool supported[96]={0};
        if(f.ops>96 || d->Model_getSupportedOperationsForDevices(d->model,devices,1,supported)) return NPU_UNAVAILABLE;
        for(unsigned i=0;i<f.ops;i++) if(!supported[i]) return NPU_UNAVAILABLE;
        if(d->Compilation_createForDevices(d->model,devices,1,&d->comp)) return NPU_DRIVER;
    }
    int rc=d->Compilation_finish(d->comp);
    d->compile_ms=now_ms()-start;
    return rc?NPU_DRIVER:0;
}
