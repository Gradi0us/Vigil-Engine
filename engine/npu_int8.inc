// Signed quantized NHWC. -128 encodes black and 127 encodes white.
// Fixed analytic weights, not a learned super-resolution model. Scales for
// subtraction deliberately saturate both ends of the smoothstep parameter.
typedef struct {
    int8_t phases[12][27], taps[5][3][27];
    int32_t bias[12];
} QuantParams;

static uint32_t qarg(Filter *f,int rank,const uint32_t *shape,float scale,int zero,
                     const void *data,size_t size) {
    Driver *d=f->d;
    if (f->failed) return 0;
    Operand o={ANEURALNETWORKS_TENSOR_QUANT8_ASYMM_SIGNED,rank,shape,scale,zero};
    uint32_t id=d->count++;
    f->failed=d->Model_addOperand(d->model,&o) ||
        (data && d->Model_setOperandValue(d->model,id,data,size));
    return id;
}
static uint32_t qop(Filter *f,int opid,int argc,const uint32_t *args,
                     int c,int factor,float scale,int zero) {
    uint32_t shape[]={1,f->h*factor,f->w*factor,c};
    uint32_t id=qarg(f,4,shape,scale,zero,NULL,0);
    if(!f->failed && f->d->Model_addOperation(f->d->model,opid,argc,args,1,&id)) f->failed=true;
    f->ops++;
    return id;
}
#define RGB_SCALE (1.f/255.f)
static uint32_t qconv(Filter *f,QuantParams *p,uint32_t input,int k,int c,
                      const void *weights,float weight_scale) {
    uint32_t shape[]={c,k,k,3};
    uint32_t w=qarg(f,4,shape,weight_scale,0,weights,c*k*k*3), b=0;
    if(!f->failed && operand(f->d,&b,ANEURALNETWORKS_TENSOR_INT32,1,shape,
                              RGB_SCALE*weight_scale,p->bias,4*c)) f->failed=true;
    return qop(f,ANEURALNETWORKS_CONV_2D,7,(uint32_t[]){input,w,b,f->valid,f->one,f->one,f->none},
               c,1,RGB_SCALE,-128);
}
static uint32_t qoptics(Filter *f,QuantParams *p) {
    // 65:18:18:5 is the nearest unity-sum signed-byte kernel to
    // (1-t)^2, t(1-t), t(1-t), t^2 at t=.2171875.
    for(int phase=0;phase<4;phase++) for(int c=0;c<3;c++) {
        int dx=phase&1?1:-1,dy=phase&2?3:-3;
        int8_t *w=p->phases[3*phase+c];
        w[12+c]=65;
        w[3*(4+dx)+c]=w[3*(4+dy)+c]=18;
        w[3*(4+dx+dy)+c]=5;
    }
    uint32_t v=qconv(f,p,f->input,3,12,p->phases,1.f/106);
    uint32_t block=integer(f,2);
    return qop(f,ANEURALNETWORKS_DEPTH_TO_SPACE,2,(uint32_t[]){v,block},3,2,RGB_SCALE,-128);
}
static uint32_t qconstant(Filter *f,float value) {
    int8_t x=value>0?100:0;
    return qarg(f,1,(uint32_t[]){1},value>0?value/100:RGB_SCALE,0,&x,1);
}
static uint32_t qbinary(Filter *f,int opid,uint32_t x,uint32_t y,int c,float scale,int zero) {
    int n=(opid==ANEURALNETWORKS_MINIMUM || opid==ANEURALNETWORKS_MAXIMUM)?2:3;
    return qop(f,opid,n,(uint32_t[]){x,y,f->none},c,1,scale,zero);
}
#define QPAIR(t,x,y,c,s,z) qbinary(f,ANEURALNETWORKS_##t,x,y,c,s,z)
#define QUNIT(t,x,y,c) QPAIR(t,x,y,c,RGB_SCALE,-128)
static uint32_t qsmooth(Filter *f,uint32_t span,float a,float b) {
    // Quantizing span-a with range [0,b-a] clamps in the subtraction.
    // Requantize by 1/(b-a) to restore normalized values.
    uint32_t t=QPAIR(SUB,span,qconstant(f,a),1,(b-a)/255,-128);
    t=QUNIT(MUL,t,qconstant(f,1/(b-a)),1);
    uint32_t sq=QUNIT(MUL,t,t,1);
    uint32_t twice=QPAIR(MUL,t,qconstant(f,2),1,2*RGB_SCALE,-128);
    uint32_t term=QPAIR(SUB,qconstant(f,3),twice,1,3*RGB_SCALE,-128);
    return QUNIT(MUL,sq,term,1);
}
static uint32_t qreduce(Filter *f,int type,uint32_t x) {
    int axis=3;
    uint8_t keep=1;
    uint32_t a=arg(f,ANEURALNETWORKS_TENSOR_INT32,1,(uint32_t[]){1},&axis,4);
    uint32_t b=arg(f,ANEURALNETWORKS_BOOL,0,NULL,&keep,1);
    return qop(f,type,3,(uint32_t[]){x,a,b},1,1,RGB_SCALE,0);
}
static uint32_t qrcas(Filter *f,QuantParams *p,float gain) {
    static const int8_t luma[]={35,118,12};
    const int offsets[]={4,3,5,1,7};
    uint32_t lo=0,hi=0,low=0,high=0,center=0;
    for(int i=0;i<5;i++) {
        for(int c=0;c<3;c++) p->taps[i][c][3*offsets[i]+c]=127;
        uint32_t rgb=qconv(f,p,f->input,3,3,p->taps[i],1.f/127);
        uint32_t u=qconv(f,p,rgb,1,1,luma,1.f/165);
        if(!i) { center=lo=hi=rgb; low=high=u; continue; }
        lo=QUNIT(MINIMUM,lo,rgb,3); hi=QUNIT(MAXIMUM,hi,rgb,3);
        low=QUNIT(MINIMUM,low,u,1); high=QUNIT(MAXIMUM,high,u,1);
    }
    uint32_t span=QUNIT(SUB,high,low,1);
    uint32_t weight=qsmooth(f,span,.008f,.04f);
    uint32_t end=qsmooth(f,span,.2f,.55f);
    end=QUNIT(SUB,qconstant(f,1),end,1);
    weight=QUNIT(MUL,weight,end,1);
    weight=QPAIR(MUL,weight,qconstant(f,gain),1,1.4f*RGB_SCALE,-128);
    // Project the signed luma high-pass in one convolution to avoid
    // accumulating rounding error across four intermediate sums.
    static const int8_t kernel[27]={
        0,0,0, -9,-30,-3, 0,0,0,
        -9,-30,-3, 36,120,12, -9,-30,-3,
        0,0,0,-9,-30,-3, 0,0,0
    };
    uint32_t shape[]={1,3,3,3},bias=0;
    uint32_t k=qarg(f,4,shape,1.f/168,0,kernel,sizeof kernel);
    if(!f->failed && operand(f->d,&bias,ANEURALNETWORKS_TENSOR_INT32,1,shape,
                              RGB_SCALE*(1.f/168),p->bias,4)) f->failed=true;
    uint32_t delta=qop(f,ANEURALNETWORKS_CONV_2D,7,(uint32_t[]){f->input,k,bias,f->valid,f->one,f->one,f->none},
                         1,1,RGB_SCALE,0);
    delta=QPAIR(MUL,weight,delta,1,RGB_SCALE,0);
    lo=QPAIR(SUB,lo,center,3,RGB_SCALE,0); hi=QPAIR(SUB,hi,center,3,RGB_SCALE,0);
    lo=qreduce(f,ANEURALNETWORKS_REDUCE_MAX,lo);
    hi=qreduce(f,ANEURALNETWORKS_REDUCE_MIN,hi);
    delta=QPAIR(MAXIMUM,delta,lo,1,RGB_SCALE,0);
    delta=QPAIR(MINIMUM,delta,hi,1,RGB_SCALE,0);
    return QUNIT(ADD,center,delta,3);
}
#undef QUNIT
#undef QPAIR
#undef RGB_SCALE
