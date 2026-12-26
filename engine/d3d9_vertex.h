// ProcessVertices dùng cùng bảng ma trận, vật liệu và đèn với shader cố định.
static float pv_dot(const float *a,const float *b) { return a[0]*b[0]+a[1]*b[1]+a[2]*b[2]; }
static float pv_unit(float *a) {
    float len=sqrtf(pv_dot(a,a));
    if (len>0) for (int i=0;i<3;i++) a[i]/=len;
    return len;
}
static const u8 *pv_src(St *s,const Elem *e,u64 vertex) {
    if (!e || e->stream>=16) return NULL;
    Buf *b=s->vb[e->stream];
    u64 start=(u64)s->vboff[e->stream]+e->off;
    if (!b || !b->sys || start>b->size || vertex>UINT32_MAX) return NULL;
    u64 a=start+vertex*s->stride[e->stream];
    if (a>b->size || decl_size(e->type)>b->size-a) return NULL;
    return b->sys+a;
}
static u32 pv_pack(float *c) {
    u32 v=0; static const int shift[]={16,8,0,24};
    for (int i=0;i<4;i++) v|=(u32)(fminf(1,fmaxf(0,c[i]))*255+0.5f)<<shift[i];
    return v;
}
static void pv_light(St *s,float o[][4],u64 vertex,float *eye,float *normal,u32 result[2]) {
    float col[2][4], *mat[]={s->mtl,s->mtl+8,s->mtl+4,s->mtl+12};
    if (s->rs[141]) for (int j=0;j<2;j++) {
        const Elem *e=decl_get(s->decl,10,j); const u8 *p=pv_src(s,e,vertex);
        if (!p || e->type!=4) continue;
        u32 v; memcpy(&v,p,4); color4(col[j],v);
        for (int k=0;k<4;k++) if (s->rs[145+k]==(u32)j+1) mat[k]=col[j];
    }
    float diff[4]={0,0,0,mat[0][3]}, spec[4]={0,0,0,1}, view[3]={0,0,-1};
    if (s->rs[142]) { for (int i=0;i<3;i++) view[i]=-eye[i]; pv_unit(view); }
    if (s->rs[143]) pv_unit(normal);
    for (int i=0;i<3;i++) diff[i]=mat[3][i]+mat[2][i]*o[FFV_AMB][i];
    for (int k=0,j=0;k<s->light_n && j<8;k++) if (s->light[k].on) {
        u32 type; memcpy(&type,s->light[k].raw,4);
        float (*q)[4]=o+FFV_LIGHT+7*j++, l[3],h[3], att=1;
        for (int i=0;i<3;i++) l[i]=type==3?-q[4][i]:q[3][i]-eye[i];
        float r=pv_unit(l);
        if (type!=3) {
            float a=q[5][0]+r*(q[5][1]+r*q[5][2]);
            if (r>q[3][3] || a<=0) continue;
            att=1/a;
            if (type==2) {
                float dir[3]; memcpy(dir,q[4],12); pv_unit(dir);
                float x=-pv_dot(dir,l);
                if (x<=q[6][1]) continue;
                if (x<q[6][0]) att*=powf((x-q[6][1])*q[6][2],q[4][3]);
            }
        }
        for (int i=0;i<3;i++) h[i]=view[i]+l[i];
        pv_unit(h);
        float nd=fmaxf(0,pv_dot(normal,l)), ns=s->rs[29] && nd>0?powf(fmaxf(0,pv_dot(normal,h)),s->mtl[16]):0;
        for (int i=0;i<3;i++) {
            diff[i]+=att*(q[2][i]*mat[2][i]+q[0][i]*mat[0][i]*nd);
            spec[i]+=att*q[1][i]*mat[1][i]*ns;
        }
    }
    result[0]=pv_pack(diff); result[1]=pv_pack(spec);
}
static bool pv_transform(St *s,float o[][4],u64 v,float screen[4],u32 colors[2]) {
    const Elem *pe=decl_get(s->decl,0,0), *ne=decl_get(s->decl,3,0);
    const u8 *p=pv_src(s,pe,v), *n=pv_src(s,ne,v);
    if (!p || pe->type!=2 || (ne && (!n || ne->type!=2))) return false;
    float pos[3], normal[3]={0}, eye[4]={0}, norm[3]={0}, left=1;
    memcpy(pos,p,12); if (n) memcpy(normal,n,12);
    unsigned weights=s->rs[151]<=3?s->rs[151]:0;
    bool indexed=s->rs[167] && (weights || s->rs[151]==256);
    const Elem *ie=decl_get(s->decl,2,0), *we=decl_get(s->decl,1,0);
    const u8 *idx=pv_src(s,ie,v), *w=pv_src(s,we,v);
    if (indexed && (!idx || (ie->type!=4 && ie->type!=5 && ie->type!=8))) return false;
    if (weights && (!w || we->type>3 || we->type+1u<weights)) return false;
    for (unsigned j=0;j<=weights;j++) {
        float f=left; if (j<weights) memcpy(&f,w+4*j,4); left-=f;
        unsigned k=indexed?idx[ie->type==4 && j<3?2-j:j]:j;
        if (k>=FFV_COUNT) return false;
        float (*m)[4]=o+(indexed?FFV_PALETTE+7*k:FFV_WV+4*k);
        float (*a)[4]=indexed?m+4:o+FFV_NRM+3*k;
        for (int i=0;i<4;i++) {
            eye[i]+=f*(pos[0]*m[0][i]+pos[1]*m[1][i]+pos[2]*m[2][i]+m[3][i]);
            if (i<3) norm[i]+=f*(normal[0]*a[0][i]+normal[1]*a[1][i]+normal[2]*a[2][i]);
        }
    }
    if (s->rs[137]) pv_light(s,o,v,eye,norm,colors);
    for (int i=0;i<4;i++) for (int j=0;j<4;j++) screen[i]+=eye[j]*o[FFV_PROJ+j][i];
    float iw=screen[3]!=0?1/screen[3]:1, z=bitsf(s->vp[4]);
    screen[0]=(screen[0]*iw+1)*0.5f*s->vp[2]+s->vp[0];
    screen[1]=(1-screen[1]*iw)*0.5f*s->vp[3]+s->vp[1];
    screen[2]=screen[2]*iw*(bitsf(s->vp[5])-z)+z; screen[3]=iw;
    return true;
}
