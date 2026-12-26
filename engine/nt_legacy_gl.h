// Ghép trong nt_gl.c để dùng trực tiếp trạng thái của từng ngữ cảnh.
static bool legacy_area(GL *g,int x,int y) {
    return !(g->en&E_SCISSOR) || (x>=g->sc[0] && y>=g->sc[1] &&
        x-(i64)g->sc[0]<g->sc[2] && y-(i64)g->sc[1]<g->sc[3]);
}
static void accumulate(GL *g,u32 op,float factor) {
    if (g->dfb || g->rfb || !fb_size(g) || g->samples>1 || g->in) { err(g,0x502); return; }
    if (op && (op<0x100 || op>0x104)) { err(g,0x500); return; }
    u64 n=(u64)g->w*g->h;
    if (!n || n>0x3ffffff) { err(g,0x505); return; }
    if (g->aw!=g->w || g->ah!=g->h || !g->acc) {
        float *a=calloc(n,16);
        if (!a) { err(g,0x505); return; }
        free(g->acc); g->acc=a; g->aw=g->w; g->ah=g->h;
    }
    u8 *rgba=NULL;
    if (op && op<=0x102) {
        rgba=malloc(n*4);
        if (!rgba) { err(g,0x505); return; }
        if (!grab(g,g->col,gl_fmt(g->d,0x8058,0,0),0,0,0,0,g->w,g->h,0x1908,0x1401,rgba,g->w*4)) {
            free(rgba); err(g,0x502); return;
        }
    }
    for (u32 y=0;y<g->h;y++) for (u32 x=0;x<g->w;x++) {
        if (!legacy_area(g,x,y)) continue;
        for (int k=0;k<4;k++) {
            u32 i=(y*g->w+x)*4+k;
            float *v=g->acc+i;
            switch (op) {
            case 0: *v=g->acc_clear[k]; break;
            case 0x100: *v+=factor*rgba[i]/255.f; break;
            case 0x101: *v=factor*rgba[i]/255.f; break;
            case 0x102: if (g->mask[0][k]) rgba[i]=sat(*v*factor)*255+.5f; break;
            case 0x103: *v*=factor; break;
            case 0x104: *v+=factor; break;
            }
        }
    }
    if (op==0x102) gfx_update_tex(g->g,g->col,0,0,&(VkOffset3D){0},&(VkExtent3D){g->w,g->h,1},
        rgba,g->w*4,n*4);
    free(rgba);
}
L(glClearAccum) {
    for (int i=0;i<4;i++) g->acc_clear[i]=fmaxf(-1,fminf(1,argf(c,i)));
    return 0;
}
L(glAccum) { accumulate(g,U32(0),argf(c,1)); return 0; }
G(glCopyPixels) {
    int w=I32(2),h=I32(3),m,l;
    if (w<0 || h<0) { err(g,0x501); return 0; }
    if (!w || !h) return 0;
    if (U32(4)!=0x1800 || g->dfb || g->samples>1) { err(g,0x502); return 0; }
    const GlFmt *f;
    GTex *src=read_tex(g,0x4000,&m,&l,&f);
    if (!src || !fb_size(g)) { err(g,0x502); return 0; }
    int x=I32(0),y=I32(1);
    int dx=(int)floorf(g->vp[0]+(g->rpos[0]+1)*g->vp[2]*.5f);
    int dy=(int)floorf(g->vp[1]+(g->rpos[1]+1)*g->vp[3]*.5f);
    if (dx<0 || dy<0 || dx>=(int)g->w || dy>=(int)g->h) return 0;
    w=MIN(w,(int)g->w-dx); h=MIN(h,(int)g->h-dy);
    if (x<0 || y<0 || x>0x7fffffff-w || y>0x7fffffff-h || (u64)w*h>0xfffffff) { err(g,0x501); return 0; }
    u8 *p=calloc((size_t)w*h,4);
    if (!p || !grab(g,src,f,m,l,x,y,w,h,0x1908,0x1401,p,w*4)) err(g,0x505);
    else gfx_update_tex(g->g,g->col,0,0,&(VkOffset3D){dx,dy,0},&(VkExtent3D){w,h,1},p,w*4,w*h*4);
    free(p); return 0;
}
G(glCopyTexImage1D) {
    int m=I32(1);
    Tex *t=tex_cur(g,U32(0)); const GlFmt *f=gl_fmt(g->d,U32(2),0,0);
    if (U32(0)!=0xde0 || !f || !t) { err(g,0x500); return 0; }
    if (m<0 || m>15 || I32(5)<0 || U32(6)) { err(g,0x501); return 0; }
    lv_def(t,m,U32(5),1,1,f);
    copy_tex(g,U32(0),m,0,0,0,I32(3),I32(4),U32(5),1);
    if (t->automip) gen_mips(g,t);
    return 0;
}
G(glCopyTexSubImage1D) {
    if (U32(0)!=0xde0) err(g,0x500);
    else if (U32(1)>15 || I32(5)<0) err(g,0x501);
    else copy_tex(g,U32(0),I32(1),I32(2),0,0,I32(3),I32(4),U32(5),1);
    return 0;
}
L(glEdgeFlag) { g->edge=(u8)U32(0)!=0; return 0; }
LV(glEdgeFlagv,0,1) { g->edge=*P(u8,0)!=0; return 0; }
G(glEdgeFlagPointer) {
    if (I32(0)<0) err(g,0x501);
    else { g->edge_ptr=arg(c,1); g->edge_stride=U32(0); }
    return 0;
}
G(glIndexPointer) {
    if (I32(1)<0) err(g,0x501);
    else { g->index_ptr=arg(c,2); g->index_stride=U32(1); g->index_type=U32(0); }
    return 0;
}
G(glGetPointerv) {
    u32 p=U32(0);
    int k=p==0x808e?A_POS:p==0x808f?A_NORMAL:p==0x8090?A_COLOR:p==0x8092?A_TEX+g->cact:-1;
    if (k>=0 && k<NATT) *P(u64,1)=g->vao->a[k].ptr;
    else if (p==0x8093 || p==0x8091) *P(u64,1)=p==0x8093?g->edge_ptr:g->index_ptr;
    else err(g,0x500);
    return 0;
}
G(glGetClipPlane) {
    u32 i=U32(0)-0x3000;
    if (i>7) err(g,0x500); else memcpy(P(void,1),g->clip[i],32);
    return 0;
}
G(glGetPolygonStipple) { memcpy(P(void,0),g->stipple,128); return 0; }
G(glGetTexEnvfv) {
    Env *e=&g->env[g->act&7];
    if (U32(1)==0x2201) memcpy(P(void,2),e->color,16);
    else if (U32(1)==0x2200) *P(float,2)=e->mode;
    else err(g,0x500);
    return 0;
}
static void give(Cpu *c,int kind,int i,double v) {
    if (!kind) P(double,2)[i]=v;
    else if (kind==1) P(float,2)[i]=v;
    else P(i32,2)[i]=(i32)round(fmax(-2147483648.,fmin(2147483647.,v)));
}
static u64 texgen_get(Cpu *c,GL *g,int kind) {
    u32 i=U32(0)-0x2000,k=U32(1);
    Env *e=&g->env[g->act&7];
    if (i>3 || k<0x2500 || k>0x2502) err(g,0x500);
    else if (k==0x2500) give(c,kind,0,e->gmode[i]);
    else for (int j=0;j<4;j++) give(c,kind,j,k==0x2501?e->obj[i][j]:e->eye[i][j]);
    return 0;
}
G(glGetTexGendv) { return texgen_get(c,g,0); }
G(glGetTexGenfv) { return texgen_get(c,g,1); }
G(glGetTexGeniv) { return texgen_get(c,g,2); }
static u64 light_get(Cpu *c,GL *g,bool mat) {
    float a[4]={0};
    Cpu tmp=*c;
    tmp.r[R8]=(u64)a;
    if (mat) b_glGetMaterialfv(&tmp,g); else b_glGetLightfv(&tmp,g);
    u32 p=U32(1);
    bool color=(p>=0x1200 && p<=0x1202) || p==0x1600;
    int n=color || p==0x1203?4:p==0x1204?3:1;
    for (int i=0;i<n;i++) give(c,2,i,a[i]*(color?2147483647.:1.));
    return 0;
}
G(glGetLightiv) { return light_get(c,g,false); }
G(glGetMaterialiv) { return light_get(c,g,true); }

static int map_index(u32 p) { return p-0xd90<9?(int)p-0xd90:p-0xdb0<9?(int)p-0xdb0+9:-1; }
static double real_at(Cpu *c,int i,bool dbl) { return dbl?argd(c,i):argf(c,i); }
static u64 define_map(Cpu *c,GL *g,bool two,bool dbl) {
    static const int sizes[]={4,1,3,1,2,3,4,3,4};
    int k=map_index(U32(0));
    if (k<0 || (k>=9)!=two) { err(g,0x500); return 0; }
    int n=sizes[k%9],a=I32(4),b=two?I32(8):1,s=I32(3),t=two?I32(7):0;
    double u=real_at(c,1,dbl),v=real_at(c,2,dbl),y=two?real_at(c,5,dbl):0,z=two?real_at(c,6,dbl):1;
    if (a<1 || a>32 || b<1 || b>32 || s<n || (two && t<n) || u==v || y==z) { err(g,0x501); return 0; }
    int at=two?9:5;
    double *p=malloc(a*b*n*sizeof(double));
    if (!p) { err(g,0x505); return 0; }
    for (int i=0;i<a;i++) for (int j=0;j<b;j++) for (int l=0;l<n;l++) {
        u64 src=(u64)i*s+(u64)j*t+l;
        p[(i*b+j)*n+l]=dbl?P(double,at)[src]:P(float,at)[src];
    }
    LegacyMap *m=g->maps+k;
    free(m->points); *m=(LegacyMap){a,b,n,{u,v,y,z},p,m->on};
    return 0;
}
G(glMap1f) { return define_map(c,g,false,false); }
G(glMap1d) { return define_map(c,g,false,true); }
G(glMap2f) { return define_map(c,g,true,false); }
G(glMap2d) { return define_map(c,g,true,true); }
static u64 query_map(Cpu *c,GL *g,int kind) {
    int k=map_index(U32(0));
    if (k<0) { err(g,0x500); return 0; }
    LegacyMap *m=g->maps+k;
    if (U32(1)==0xa00) {
        if (!m->points) { err(g,0x502); return 0; }
        for (int i=0;i<m->a*m->b*m->n;i++) give(c,kind,i,m->points[i]);
    } else if (U32(1)==0xa01) {
        give(c,kind,0,m->a); if (k>=9) give(c,kind,1,m->b);
    } else if (U32(1)==0xa02) {
        for (int i=0;i<(k>=9?4:2);i++) give(c,kind,i,m->range[i]);
    } else err(g,0x500);
    return 0;
}
G(glGetMapdv) { return query_map(c,g,0); }
G(glGetMapfv) { return query_map(c,g,1); }
G(glGetMapiv) { return query_map(c,g,2); }
static u64 grid(Cpu *c,GL *g,bool two,bool dbl) {
    if (I32(0)<1 || (two && I32(3)<1)) { err(g,0x501); return 0; }
    for (int j=0;j<(two?2:1);j++) {
        double *v=g->grid[two][j];
        v[0]=real_at(c,j*3+1,dbl); v[1]=(real_at(c,j*3+2,dbl)-v[0])/I32(j*3);
    }
    return 0;
}
L(glMapGrid1d) { return grid(c,g,false,true); }
L(glMapGrid1f) { return grid(c,g,false,false); }
L(glMapGrid2d) { return grid(c,g,true,true); }
L(glMapGrid2f) { return grid(c,g,true,false); }
static double curve(double *p,int count,double u) {
    for (int n=count-1;n>0;n--) for (int i=0;i<n;i++) p[i]+=(p[i+1]-p[i])*u;
    return p[0];
}
static u64 evaluate(GL *g,bool two,double u,double v) {
    float saved[NATT][4];
    memcpy(saved,g->cur,sizeof saved);
    LegacyMap *maps=g->maps+(two?9:0);
    for (int k=0;k<9;k++) {
        LegacyMap *m=maps+k;
        if (!m->on || !m->points || k==1 || (k==7 && maps[8].on)) continue;
        double x=(u-m->range[0])/(m->range[1]-m->range[0]);
        double y=(v-m->range[2])/(m->range[3]-m->range[2]);
        double q[4]={0,0,0,1},a[32]={0},b[32]={0};
        for (int l=0;l<m->n;l++) {
            for (int i=0;i<m->a;i++) {
                for (int j=0;j<m->b;j++) b[j]=m->points[(i*m->b+j)*m->n+l];
                a[i]=curve(b,m->b,y);
            }
            q[l]=curve(a,m->a,x);
        }
        attr(g,k==0?A_COLOR:k==2?A_NORMAL:k>=7?A_POS:A_TEX,q[0],q[1],q[2],q[3]);
    }
    memcpy(g->cur,saved,sizeof saved); return 0;
}
L(glEvalCoord1f) { return evaluate(g,false,argf(c,0),0); }
L(glEvalCoord1d) { return evaluate(g,false,argd(c,0),0); }
L(glEvalCoord2f) { return evaluate(g,true,argf(c,0),argf(c,1)); }
L(glEvalCoord2d) { return evaluate(g,true,argd(c,0),argd(c,1)); }
LV(glEvalCoord1fv,0,4) { return evaluate(g,false,*P(float,0),0); }
LV(glEvalCoord1dv,0,8) { return evaluate(g,false,*P(double,0),0); }
LV(glEvalCoord2fv,0,8) { return evaluate(g,true,P(float,0)[0],P(float,0)[1]); }
LV(glEvalCoord2dv,0,16) { return evaluate(g,true,P(double,0)[0],P(double,0)[1]); }
static u64 point(GL *g,bool two,int i,int j) {
    double (*v)[2]=g->grid[two];
    return evaluate(g,two,v[0][0]+i*v[0][1],v[1][0]+j*v[1][1]);
}
L(glEvalPoint1) { return point(g,false,I32(0),0); }
L(glEvalPoint2) { return point(g,true,I32(0),I32(1)); }
static u64 mesh(Cpu *c,GL *g,bool two) {
    u32 mode=U32(0);
    if (mode<0x1b00 || mode>(two?0x1b02u:0x1b01u)) { err(g,0x500); return 0; }
    if (g->in) { err(g,0x502); return 0; }
    i64 left=I32(1),right=I32(2),low=two?I32(3):0,high=two?I32(4):0;
    if (left>right || low>high) return 0;
    Cpu tmp=*c;
    tmp.r[RCX]=mode==0x1b02?8:mode==0x1b01?3:0;
    for (i64 j=low;j<=high-(mode==0x1b02);j++) {
        b_glBegin(&tmp,g);
        for (i64 i=left;i<=right;i++) {
            point(g,two,i,j);
            if (mode==0x1b02) point(g,true,i,j+1);
        }
        b_glEnd(&tmp,g);
    }
    if (two && mode==0x1b01) for (i64 i=left;i<=right;i++) {
        b_glBegin(&tmp,g);
        for (i64 j=low;j<=high;j++) point(g,true,i,j);
        b_glEnd(&tmp,g);
    }
    return 0;
}
L(glEvalMesh1) { return mesh(c,g,false); }
L(glEvalMesh2) { return mesh(c,g,true); }
