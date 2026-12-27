// CPU is only an oracle in the isolated measurement process.
static float curve(float x,float start,float end) {
    float t=fminf(1,fmaxf(0,(x-start)/(end-start)));
    return t*t*(3-2*t);
}
static double filter_error(const NpuGraph *p,Gpu *g,double *sum_sq) {
    int w=p->width,h=p->height,stride=3*(w+2);
    int scale=p->filter==NPU_RCAS?1:2;
    const float *src=g->pixels[0].map,*dst=g->pixels[1].map;
    double maxerr=0;
    for(int y=0;y<h*scale;y++) for(int x=0;x<w*scale;x++) {
        const float *c=src+(y/scale+1)*stride+3*(x/scale+1);
        float expected[3];
        if(scale==2) {
            int dx=(x&1)?3:-3,dy=(y&1)?stride:-stride;
            float t=.2171875f;
            for(int i=0;i<3;i++)
                expected[i]=(1-t)*((1-t)*c[i]+t*c[i+dx])+t*((1-t)*c[i+dy]+t*c[i+dx+dy]);
        } else {
            int offset[]={0,-3,3,-stride,stride};
            float low=1,high=0,min_delta=-1,max_delta=1,sum=0,center=0;
            for(int j=0;j<5;j++) {
                const float *v=c+offset[j];
                float l=.2126f*v[0]+.7152f*v[1]+.0722f*v[2];
                low=fminf(low,l); high=fmaxf(high,l);
                if(j) sum+=l; else center=l;
            }
            for(int i=0;i<3;i++) {
                float lo=0,hi=0;
                for(int j=1;j<5;j++) {
                    float d=c[i+offset[j]]-c[i];
                    lo=fminf(lo,d); hi=fmaxf(hi,d);
                }
                min_delta=fmaxf(min_delta,lo);
                max_delta=fminf(max_delta,hi);
            }
            float span=high-low;
            float delta=p->gain*curve(span,.008f,.04f)*(1-curve(span,.20f,.55f))*(center-.25f*sum);
            for(int i=0;i<3;i++) expected[i]=c[i]+fminf(max_delta,fmaxf(min_delta,delta));
        }
        for(int i=0;i<3;i++) {
            float e=fabsf(*dst++-expected[i]);
            if(!isfinite(e)) return INFINITY;
            maxerr=fmax(maxerr,e);
            *sum_sq+=(double)e*e;
        }
    }
    return maxerr;
}

static int filter_test(FILE *out,NpuBackend b,int mode,int w,int h,int half,float gain,RoiCost *cost) {
    Gpu gpu={.log=out};
    NpuGraph p={.width=w,.height=h,.fp16=half,.filter=mode,.gain=gain};
    Npu *n=NULL;
    int rc=gpu_init(&gpu,&p,b.sync_fd);
    b.sync_fd=gpu.sync;
    if(!rc) rc=npu_build(&n,&b,&p);
    double base[12],gpu_err=0,run[12],total[12],err=0,sum_sq=0;
    int count=0,fences=0;
    for(int k=0;k<14 && !rc;k++) {
        if(k==0 || k==7) {
            float *v=gpu.pixels[0].map;
            for(int y=-1;y<=h;y++) for(int x=-1;x<=w;x++) {
                int a=x<0?0:x>=w?w-1:x, z=y<0?0:y>=h?h-1:y;
                for(int c=0;c<3;c++) {
                    int pattern=(a*13+z*5+c*3)^(a/17+z/9);
                    *v++=k?(pattern&255)/256.f:.25f+(pattern&63)/256.f;
                }
            }
        }
        double times[5],wait=0,t=now_ms(),ms=0;
        int fd=-1;
        rc=submit(&gpu,2,&fd);
        if(!rc) rc=gpu_wait(&gpu,2,t,&ms,&wait);
        if(rc) break;
        if(k==0 || k==7) {
            double dummy=0;
            gpu_err=fmax(gpu_err,filter_error(&p,&gpu,&dummy));
        } else base[count]=ms;
        // Không cho kết quả GPU còn sót che lỗi ghi của NPU.
        if(k==0 || k==7) memset(gpu.pixels[1].map,255,4*elements(&p,1));

        rc=cycle(&gpu,n,times,&fences);
        if(rc) break;
        if(k==0 || k==7) err=fmax(err,filter_error(&p,&gpu,&sum_sq));
        else { run[count]=times[2]; total[count++]=times[4]; }
    }
    qsort(base,count,sizeof(double),compare_ms);
    qsort(run,count,sizeof(double),compare_ms);
    qsort(total,count,sizeof(double),compare_ms);
    fprintf(out,"%s %s %s %dx%d rc=%d samples=%d max_abs=%.6g",b.name,half?"FP16":"INT8",
        mode==NPU_RCAS?"RCAS":"OpticsLight2x",w,h,rc,count,err);
    if(count==12) fprintf(out," npu_ms=%.3f total_ms=%.3f p95_ms=%.3f",
        .5*(run[5]+run[6]),.5*(total[5]+total[6]),total[11]);
    if(count==12 && isfinite(err)) {
        double mse=sum_sq/(2.*elements(&p,1));
        fprintf(out," psnr_db=%.2f",mse>0?-10*log10(mse):INFINITY);
    }
    uint64_t io=(uint64_t)(elements(&p,0)+elements(&p,1))*(1+half);
    fprintf(out," tensor_io_bytes=%llu fences=%d",(unsigned long long)io,fences);
    int ok=!rc && count==12 && err<=2./255 && gpu_err<.0001;
    RoiCost timing={0};
    if(count==12) {
        double gpu_us=500*(base[5]+base[6]),total_us=500*(total[5]+total[6]);
        if(gpu_us>0 && gpu_us<UINT32_MAX && total_us>0 && total[11]*1000<UINT32_MAX)
            timing=(RoiCost){12,(uint32_t)gpu_us,(uint32_t)ceil(total_us),
                             (uint32_t)ceil(total[11]*1000),ok && gpu.bits!=0};
        fprintf(out," gpu_us=%.2f gpu_err=%.6g total_us=%.2f",gpu_us,gpu_err,total_us);
    }
    if(cost) *cost=timing;
    int eligible=w==ROI_TILE && h==ROI_TILE && npu_capacity(&timing,ROI_PERIOD_US,1);
    fprintf(out," route=%s quality=%s\n",eligible?"candidate":"GPU",ok?"PASS":"FAIL");
    fflush(out);
    npu_free(n);
    if(gpu.dirty || rc==NPU_TIMEOUT) return -1;
    gpu_free(&gpu);
    return !ok;
}

int npu_calibrate(FILE *log,const NpuBackend *b,int mode,int half,float gain,RoiCost *cost) {
    if(!cost) return NPU_INVALID;
    *cost=(RoiCost){0};
    if(!log || !b || b->reason[0] || (unsigned)b->kind>3 || (unsigned)half>1 ||
       (mode!=NPU_RCAS && mode!=NPU_OPTICS_LIGHT) || !(gain>=0 && gain<=1.4f))
        return NPU_INVALID;
    int rc=filter_test(log,*b,mode,ROI_TILE,ROI_TILE,half,gain,cost);
    return rc<0 ? NPU_TIMEOUT : rc ? NPU_DRIVER : NPU_OK;
}
