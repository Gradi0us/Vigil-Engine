// MSFT: mọi vị trí tương đối đều kiểm tra trong vùng chứa nó.
typedef struct { const u8 *p; u32 n; } TSpan;
static const u8 *tl_at(TSpan s,u64 at,u64 n) {
    return at<=s.n && n<=s.n-at ? s.p+at : NULL;
}
static u16 tl16(const u8 *p) { return p[0]|p[1]<<8; }
static TSpan tl_rva(TSpan file,const u8 *sec,u32 count,u32 rva,u32 n) {
    for (u32 i=0;i<count;i++,sec+=40) {
        u32 base=rd32(sec+12),len=rd32(sec+16);
        if (rva<base || rva-base>len || n>len-(rva-base)) continue;
        const u8 *p=tl_at(file,(u64)rd32(sec+20)+(rva-base),n);
        if (p) return (TSpan){p,n};
    }
    return (TSpan){0};
}
static TSpan tl_resource(TSpan file,u32 id) {
    TSpan empty={0};
    if (!tl_at(file,0,64) || tl16(file.p)!=0x5a4d) return empty;
    u64 off=rd32(file.p+60);
    const u8 *pe=tl_at(file,off,26);
    if (!pe || rd32(pe)!=0x4550) return empty;
    u32 count=tl16(pe+6),opt=tl16(pe+20),dir=tl16(pe+24)==0x20b?128:112;
    const u8 *sec=tl_at(file,off+24+opt,40*count);
    if (!sec || opt<dir+8) return empty;
    const u8 *rs=pe+24+dir;
    TSpan root=tl_rva(file,sec,count,rd32(rs),rd32(rs+4));
    off=0;
    for (int level=0;level<3;level++) {
        const u8 *d=tl_at(root,off,16);
        if (!d) return empty;
        u32 n=tl16(d+12)+tl16(d+14);
        const u8 *entry=tl_at(root,off+16,n*8);
        if (!entry) return empty;
        u32 j=0;
        for (;j<n;j++,entry+=8) {
            u32 key=rd32(entry);
            if (!level) {
                const u8 *s=tl_at(root,key&0x7fffffff,16);
                if (!(key>>31) || !s || tl16(s)!=7 || memcmp(s+2,u"TYPELIB",14)) continue;
            } else if (level==1 && id && key!=id) continue;
            u32 value=rd32(entry+4);
            if ((value>>31)!=(level<2)) return empty;
            off=value&0x7fffffff;
            break;
        }
        if (j==n) return empty;
    }
    const u8 *data=tl_at(root,off,16);
    return data?tl_rva(file,sec,count,rd32(data),rd32(data+4)):empty;
}
typedef struct {
    u32 id,slot,invoke;
    char name[256];
    Signature sig;
    bool supported;
} TMethod;
typedef struct TLib TLib;
typedef struct {
    u64 vt;
    TLib *lib;
    Guid iid;
    u32 index,kind,flags,count,version;
    char name[256];
    TMethod *methods;
} TInfo;
struct TLib {
    u64 vt;
    TLib *lib;
    Guid iid;
    u32 refs,count,version,lcid,flags,sys;
    char name[256];
    TLib *next;
    TInfo info[];
};
MUTEX(tl_mu);
static TLib *tl_list;
static bool tl_name(TSpan names,u32 off,char *out) {
    const u8 *p=tl_at(names,off,12);
    if (!p || !tl_at(names,off,12+p[8]) || memchr(p+12,0,p[8])) return false;
    memcpy(out,p+12,p[8]); out[p[8]]=0;
    return true;
}
static bool tl_guid(TSpan guids,u32 off,Guid *out) {
    const u8 *p=tl_at(guids,off,24);
    if (!p) return false;
    memcpy(out,p,16);
    return true;
}
static bool tl_scalar(u32 vt) {
    return vt==2 || vt==3 || vt==8 || vt==10 || vt==11 || (vt>=16 && vt<=23);
}
static bool tl_sig(const u8 *f,u32 len,TSpan desc,Signature *sig) {
    u32 argc=tl16(f+20);
    if (argc>15 || 24+12*argc>len || tl16(f+22) || tl16(f+4)!=25) return false;
    for (u32 i=0;i<argc;i++) {
        const u8 *a=f+len-12*(argc-i);
        u32 type=rd32(a),flags=rd32(a+8);
        if (flags&2) {
            const u8 *ptr=tl_at(desc,type,8);
            if (i+1!=argc || !ptr || tl16(ptr)!=26 || (flags&1)) return false;
            type=rd32(ptr+4);
            if (!(type>>31) || !tl_scalar(type&65535)) return false;
            sig->out=(u16)type;
        } else {
            if (!(type>>31) || !tl_scalar(type&65535) || (flags&~1u)) return false;
            sig->type[sig->count++]=(u16)type;
        }
    }
    return true;
}
static bool tl_parse_info(TSpan file,TSpan *seg,const u8 *b,TInfo *t,u32 *budget) {
    t->kind=b[0]&15; t->flags=rd32(b+48); t->version=rd32(b+56);
    if (rd32(b+44)!=~0u && !tl_guid(seg[5],rd32(b+44),&t->iid)) return false;
    if (!tl_name(seg[7],rd32(b+52),t->name)) return false;
    t->count=tl16(b+24);
    if (!t->count) return true;
    u32 all=t->count+tl16(b+26);
    u64 off=rd32(b+4);
    const u8 *size=tl_at(file,off,4);
    if (!size || t->count>*budget) return false;
    *budget-=t->count;
    u32 bytes=rd32(size);
    const u8 *base=tl_at(file,off+4,(u64)bytes+12*all);
    if (!base) return false;
    const u8 *ids=base+bytes;
    t->methods=calloc(t->count,sizeof(TMethod));
    if (!t->methods) return false;
    for (u32 i=0;i<t->count;i++) {
        TMethod *m=t->methods+i;
        u32 pos=rd32(ids+8*all+i*4);
        if (pos>bytes || bytes-pos<24) return false;
        const u8 *f=base+pos;
        u32 len=tl16(f),name=rd32(ids+4*all+i*4);
        if (len<24 || len>bytes-pos || 12u*tl16(f+20)>len-24) return false;
        if (name==~0u && i) memcpy(m->name,m[-1].name,sizeof m->name);
        else if (!tl_name(seg[7],name,m->name)) return false;
        m->id=rd32(ids+4*i); m->invoke=(f[16]>>3)&15;
        u32 stride=t->lib->sys==3?8:4,vt=tl16(f+12);
        m->slot=vt/stride;
        m->sig.dual=(t->flags&64)!=0;
        m->supported=(t->kind==3 || (t->kind==4 && m->sig.dual)) &&
            vt%stride==0 && m->slot>=(m->sig.dual?7u:3u) && m->slot<4096 &&
            tl_sig(f,len,seg[9],&m->sig);
    }
    return true;
}
static void tl_free(TLib *lib) {
    for (u32 i=0;i<lib->count;i++) free(lib->info[i].methods);
    free(lib);
}
static TLib *tl_parse(TSpan file) {
    const u8 *h=tl_at(file,0,84);
    if (!h || memcmp(h,"MSFT",4)) return NULL;
    u32 count=rd32(h+32),flags=rd32(h+20);
    if (count>8192) return NULL;
    const u8 *dir=tl_at(file,84+4*count+((flags&256)?4:0),240);
    if (!dir) return NULL;
    TSpan seg[15]={0};
    for (int i=0;i<15;i++,dir+=16) {
        u32 n=rd32(dir+4);
        if (!n) continue;
        seg[i]=(TSpan){tl_at(file,rd32(dir),n),n};
        if (!seg[i].p) return NULL;
    }
    TLib *lib=calloc(1,sizeof *lib+count*sizeof(TInfo));
    if (!lib) return NULL;
    lib->lib=lib; lib->refs=1; lib->count=count; lib->sys=flags&15;
    lib->version=rd32(h+24); lib->lcid=rd32(h+12); lib->flags=rd32(h+28);
    if (!tl_guid(seg[5],rd32(h+8),&lib->iid) || !tl_name(seg[7],rd32(h+56),lib->name)) goto bad;
    u32 budget=65536;
    for (u32 i=0;i<count;i++) {
        TInfo *t=lib->info+i;
        t->lib=lib; t->index=i;
        const u8 *b=tl_at(seg[0],rd32(h+84+4*i),100);
        if (!b || !tl_parse_info(file,seg,b,t,&budget)) goto bad;
    }
    return lib;
bad:
    tl_free(lib); return NULL;
}
static TInfo *tl_find(TLib *l,const Guid *id) {
    for (u32 i=0;i<l->count;i++) if (guid_eq(&l->info[i].iid,id)) return l->info+i;
    return NULL;
}
static bool type_signature(const Guid *id,int op,Signature *out) {
    bool found=false;
    LOCK(tl_mu);
    for (TLib *l=tl_list;l;l=l->next) {
        TInfo *t=tl_find(l,id);
        if (!t || (t->kind!=3 && t->kind!=4)) continue;
        *out=(Signature){.dual=(t->flags&64)!=0};
        if (op<0 || (op<7 && out->dual)) found=true;
        else for (u32 i=0;i<t->count;i++) {
            TMethod *m=t->methods+i;
            if (m->slot!=(u32)op || !m->supported) continue;
            // Proxy hiện ghi 4 byte cho các kiểu này.
            if (m->sig.out>=16 && m->sig.out<=18) break;
            *out=m->sig; found=true; break;
        }
        break;
    }
    UNLOCK(tl_mu);
    if (!found && op>=3) log_api("COM: chua ho tro IID %08x slot %d",id->a,op);
    return found;
}
static u32 tl_hold(TLib *l) {
    LOCK(tl_mu); u32 refs=++l->refs; UNLOCK(tl_mu);
    return refs;
}
static u32 tl_drop(TLib *l) {
    LOCK(tl_mu);
    u32 refs=--l->refs;
    if (!refs) {
        TLib **p=&tl_list;
        while (*p && *p!=l) p=&(*p)->next;
        if (*p) *p=l->next;
    }
    UNLOCK(tl_mu);
    if (!refs) tl_free(l);
    return refs;
}
static TLib *tl_owner(Cpu *c) { TLib *l; memcpy(&l,P(u8,0)+8,8); return l; }
F(tl_add) { return tl_hold(tl_owner(c)); }
F(tl_release) { return tl_drop(tl_owner(c)); }
F(tl_qi) {
    if (!arg(c,1) || !arg(c,2)) return E_POINTER;
    Guid iid=IID_IUnknown;
    iid.a=P(TLib,0)==tl_owner(c)?0x20402:0x20401;
    *P(u64,2)=0;
    if (!guid_eq(P(Guid,1),&iid) && !guid_eq(P(Guid,1),&IID_IUnknown)) return E_NOINTERFACE;
    *P(u64,2)=arg(c,0); f_tl_add(c); return 0;
}
F(tl_count) { return P(TLib,0)->count; }
F(tl_get) {
    TLib *l=P(TLib,0);
    if (!arg(c,2)) return E_POINTER;
    *P(u64,2)=0;
    if (U32(1)>=l->count) return DISP_E_BADINDEX;
    *P(TInfo *,2)=l->info+U32(1); tl_hold(l); return 0;
}
F(tl_kind) {
    TLib *l=P(TLib,0);
    if (!arg(c,2)) return E_POINTER;
    if (U32(1)>=l->count) return DISP_E_BADINDEX;
    *P(u32,2)=l->info[U32(1)].kind; return 0;
}
F(tl_byid) {
    if (!arg(c,1) || !arg(c,2)) return E_POINTER;
    TInfo *t=tl_find(P(TLib,0),P(Guid,1));
    *P(TInfo *,2)=t;
    if (!t) return 0x8002802bu;
    tl_hold(t->lib); return 0;
}
F(tl_parent) {
    TInfo *t=P(TInfo,0);
    if (!arg(c,1) || !arg(c,2)) return E_POINTER;
    *P(TLib *,1)=t->lib; *P(u32,2)=t->index; tl_hold(t->lib); return 0;
}
F(tl_attr) {
    TLib *l=tl_owner(c);
    if (!arg(c,1)) return E_POINTER;
    u32 *v=calloc(1,96);
    *P(u32 *,1)=v;
    if (!v) return E_OUTOFMEMORY;
    if (l==P(TLib,0)) {
        memcpy(v,&l->iid,16); v[4]=l->lcid; v[5]=l->sys; v[6]=l->version; v[7]=l->flags;
    } else {
        TInfo *t=P(TInfo,0);
        memcpy(v,&t->iid,16); v[4]=l->lcid; v[6]=v[7]=~0u;
        v[10]=8; v[11]=t->kind; v[12]=t->count;
        v[14]=t->flags<<16; v[15]=t->version;
        u32 slots=t->flags&64?7:3;
        for (u32 i=0;i<t->count;i++) if (t->methods[i].supported && slots<=t->methods[i].slot) slots=t->methods[i].slot+1;
        v[13]=(slots<<16); v[14]|=8;
    }
    return 0;
}
F(tl_free_attr) { free(P(void,1)); return 0; }
F(tl_doc) {
    TLib *l=tl_owner(c);
    const char *name=NULL;
    if (P(TLib,0)==l) {
        if (U32(1)==~0u) name=l->name;
        else if (U32(1)<l->count) name=l->info[U32(1)].name;
    } else {
        TInfo *t=P(TInfo,0);
        if (U32(1)==~0u) name=t->name;
        else for (u32 i=0;i<t->count;i++) if (t->methods[i].id==U32(1)) name=t->methods[i].name;
    }
    if (!name) return 0x8002802bu;
    if (arg(c,3)) *P(u64,3)=0;
    if (arg(c,4)) *P(u32,4)=0;
    if (arg(c,5)) *P(u64,5)=0;
    if (arg(c,2) && !(*P(u64,2)=bstr_text(name))) return E_OUTOFMEMORY;
    return 0;
}
F(tl_ids) {
    TInfo *t=P(TInfo,0);
    if (!arg(c,1) || !arg(c,3) || !U32(2) || !*P(u16 *,1)) return E_INVALIDARG;
    char name[1024]; w2a(*P(u16 *,1),-1,name,sizeof name);
    for (u32 i=0;i<U32(2);i++) P(u32,3)[i]=~0u;
    for (u32 i=0;i<t->count;i++) if (!strcasecmp(t->methods[i].name,name)) {
        *P(u32,3)=t->methods[i].id;
        if (U32(2)==1) return 0;
        break;
    }
    return 0x80020006u;
}
F(tl_invoke) {
    TInfo *t=P(TInfo,0);
    DispArgs *d=P(DispArgs,4);
    if (!arg(c,1) || !d || (d->count && !d->args)) return E_INVALIDARG;
    for (u32 i=0;i<t->count;i++) {
        TMethod *m=t->methods+i;
        if (m->id!=U32(2) || !(m->invoke&U32(3))) continue;
        if (!m->supported) return f_not_impl(c);
        Signature *s=&m->sig;
        if (d->count!=(u32)s->count) return 0x8002000eu;
        if (d->names && !(d->names==1 && d->count && d->named && d->named[0]==-3 && (U32(3)&12))) return 0x80020007u;
        Var tmp[15]={0},result={.vt=s->out};
        u64 args[15]={0};
        u32 hr=0;
        for (int j=0;j<s->count;j++) {
            u32 k=d->count-1-j;
            hr=var_change(tmp+j,d->args+k,s->type[j]);
            if (hr) { if (arg(c,7)) *P(u32,7)=k; break; }
            args[j]=tmp[j].q;
        }
        if (s->out) args[s->count]=(u64)&result.q;
        if (!hr) hr=com_call(P(void,1),m->slot,s->count+!!s->out,args);
        for (int j=0;j<s->count;j++) var_clear(tmp+j);
        if (!(hr>>31) && arg(c,5)) *P(Var,5)=result;
        else var_clear(&result);
        return hr;
    }
    return 0x80020003u;
}
F(DispInvoke) {
    return arg(c,1)?com_call(P(void,1),11,7,(u64[]){arg(c,0),arg(c,2),arg(c,3),arg(c,4),arg(c,5),arg(c,6),arg(c,7)}):E_INVALIDARG;
}
F(DispGetIDsOfNames) {
    return arg(c,0)?com_call(P(void,0),10,3,(u64[]){arg(c,1),arg(c,2),arg(c,3)}):E_INVALIDARG;
}
#define TL_BAD 0x80029c4au
#define TL_MISSING 0x8002801du
#define TL_REG 0x8002801cu
#define TL_ADV(fn,...) guest_call(c,api_address("advapi32",fn),sizeof((u64[]){__VA_ARGS__})/8,(u64[]){__VA_ARGS__})
static void tl_key(char *key,const Guid *g,u32 ver,u32 lcid,u32 sys) {
    char id[40]; guid_text(g,id);
    snprintf(key,160,"0 TypeLib\\%s\\%x.%x\\%x\\win%d",id,ver&65535,ver>>16,lcid,sys==3?64:32);
}
static u32 tl_register(Cpu *c,TLib *l,const u16 *path,bool user) {
    if (!l || !path) return E_INVALIDARG;
    LOCK(tl_mu);
    TLib *it=tl_list;
    while (it && it!=l) it=it->next;
    UNLOCK(tl_mu);
    if (!it) return f_not_impl(c);
    char key[160],sub[200];
    tl_key(key,&l->iid,l->version,l->lcid,l->sys);
    snprintf(sub,sizeof sub,"%s%s",user?"Software\\Classes\\":"",key+2);
    u64 h=0;
    if (TL_ADV("RegCreateKeyExA",user?0x80000001u:0x80000000u,(u64)sub,0,0,0,2,0,(u64)&h,0)) return TL_REG;
    u32 err=TL_ADV("RegSetValueExW",h,0,0,1,(u64)path,2*(wlen(path)+1));
    TL_ADV("RegCloseKey",h);
    return err?TL_REG:0;
}
// stdole2.tlb của hệ thống: tên, GUID và loại của các kiểu mà thư viện khác hay trỏ tới. Không kèm mô tả từng hàm.
static TLib *tl_stdole(void) {
    static const struct { const char *name; u32 kind; Guid id; } t[]={
        {"IUnknown",3,{0,0,0,{192,0,0,0,0,0,0,70}}},{"IDispatch",3,{0x20400,0,0,{192,0,0,0,0,0,0,70}}},
        {"IEnumVARIANT",3,{0x20404,0,0,{192,0,0,0,0,0,0,70}}},
        {"OLE_COLOR",6,{0x66504301,0xbe0f,0x101a,{0x8b,0xbb,0,0xaa,0,0x30,0x0c,0xab}}},
        {"IFont",3,{0xbef6e002,0xa874,0x101a,{0x8b,0xba,0,0xaa,0,0x30,0x0c,0xab}}},
        {"Font",4,{0xbef6e003,0xa874,0x101a,{0x8b,0xba,0,0xaa,0,0x30,0x0c,0xab}}},
        {"StdFont",5,{0x0be35203,0x8f91,0x11ce,{0x9d,0xe3,0,0xaa,0,0x4b,0xb8,0x51}}},
        {"IPicture",3,{0x7bf80980,0xbf32,0x101a,{0x8b,0xbb,0,0xaa,0,0x30,0x0c,0xab}}},
        {"Picture",4,{0x7bf80981,0xbf32,0x101a,{0x8b,0xbb,0,0xaa,0,0x30,0x0c,0xab}}},
        {"StdPicture",5,{0x0be35204,0x8f91,0x11ce,{0x9d,0xe3,0,0xaa,0,0x4b,0xb8,0x51}}},
    };
    enum { N=sizeof t/sizeof *t };
    TLib *l=calloc(1,sizeof *l+N*sizeof(TInfo));
    if (!l) return NULL;
    l->lib=l; l->refs=1; l->count=N; l->sys=wow_on?1:3; l->version=2;
    l->iid=(Guid){0x20430,0,0,{192,0,0,0,0,0,0,70}};
    strcpy(l->name,"stdole");
    for (u32 i=0;i<N;i++) { TInfo *o=l->info+i; o->lib=l; o->index=i; o->kind=t[i].kind; o->iid=t[i].id; strcpy(o->name,t[i].name); }
    return l;
}
static u32 tl_load(Cpu *c,const u16 *path,u32 mode,TLib **out) {
    static const ApiFn libfn[13]={f_tl_qi,f_tl_add,f_tl_release,f_tl_count,f_tl_get,f_tl_kind,
        f_tl_byid,f_tl_attr,NULL,f_tl_doc,NULL,NULL,f_tl_free_attr};
    static const ApiFn infofn[22]={[0]=f_tl_qi,[1]=f_tl_add,[2]=f_tl_release,[3]=f_tl_attr,
        [10]=f_tl_ids,[11]=f_tl_invoke,[12]=f_tl_doc,[18]=f_tl_parent,[19]=f_tl_free_attr};
    if (!out) return E_POINTER;
    *out=NULL;
    if (!path || mode>2) return E_INVALIDARG;
    char winpath[4096],host[4096];
    if (wlen(path)>1023) return TL_BAD;
    w2a(path,-1,winpath,sizeof winpath);
    u32 id=0;
    char *tail=strrchr(winpath,'\\');
    if (tail && tail[1] && strspn(tail+1,"0123456789")==strlen(tail+1)) {
        unsigned long n=strtoul(tail+1,NULL,10);
        if (!n || n>65535) return TL_BAD;
        id=n; *tail=0;
    }
    if (!path_host(winpath,host,sizeof host)) return TL_BAD;
    FILE *f=fopen(host,"rb");
    char *leaf=strrchr(winpath,'\\');
    leaf=leaf?leaf+1:winpath;
    if (!f && strcasecmp(leaf,"stdole2.tlb") && strcasecmp(leaf,"stdole32.tlb")) return TL_BAD;
    struct stat st;
    TLib *l=f?NULL:tl_stdole();
    if (f && !fstat(fileno(f),&st) && S_ISREG(st.st_mode) && st.st_size>=4 && st.st_size<=64*1024*1024) {
        u32 n=(u32)st.st_size;
        u8 *p=malloc(n);
        if (p && fread(p,1,n,f)==n) {
            TSpan file={p,n};
            l=tl_parse(!id && !memcmp(p,"MSFT",4)?file:tl_resource(file,id));
        }
        free(p);
    }
    if (f) fclose(f);
    if (!l) { log_api("COM: TYPELIB khong hop le hoac chua ho tro"); return TL_BAD; }
    l->vt=com_vtable("ITypeLib",libfn,13);
    u64 vt=com_vtable("ITypeInfo",infofn,22);
    for (u32 i=0;i<l->count;i++) l->info[i].vt=vt;
    LOCK(tl_mu); l->next=tl_list; tl_list=l; UNLOCK(tl_mu);
    if (mode==1 || (!mode && (strchr(winpath,'\\') || strchr(winpath,'/')))) {
        u32 hr=tl_register(c,l,path,false);
        if (hr && mode==1) { tl_drop(l); return hr; }
    }
    *out=l; return 0;
}
F(LoadTypeLib) { return tl_load(c,P(u16,0),0,P(TLib *,1)); }
F(LoadTypeLibEx) { return tl_load(c,P(u16,0),U32(1),P(TLib *,2)); }
F(RegisterTypeLib) { return tl_register(c,P(TLib,0),P(u16,1),false); }
F(RegisterTypeLibForUser) { return tl_register(c,P(TLib,0),P(u16,1),true); }
F(UnRegisterTypeLib) {
    if (!arg(c,0)) return E_INVALIDARG;
    char key[160];
    tl_key(key,P(Guid,0),(U32(1)&65535)|(U32(2)<<16),U32(3),U32(4));
    u32 e=TL_ADV("RegDeleteKeyA",0x80000000u,(u64)(key+2));
    return !e?0:e==2?TL_MISSING:TL_REG;
}
F(QueryPathOfRegTypeLib) {
    if (!arg(c,0) || !arg(c,4)) return E_INVALIDARG;
    *P(u64,4)=0;
    for (int k=0;k<4;k++) {
        char key[160],user[200];
        tl_key(key,P(Guid,0),(U32(1)&65535)|(U32(2)<<16),k>=2?0:U32(3),k&1?1:3);
        snprintf(user,sizeof user,"1 Software\\Classes\\%s",key+2);
        char *p=reg_text(user,NULL);
        if (!p) p=reg_text(key,NULL);
        if (p) { *P(u64,4)=bstr_text(p); free(p); return *P(u64,4)?0:E_OUTOFMEMORY; }
    }
    return TL_MISSING;
}
F(LoadRegTypeLib) {
    u32 hr=f_QueryPathOfRegTypeLib(c);
    if (hr) return hr;
    u64 path=*P(u64,4);
    hr=tl_load(c,(u16 *)path,2,P(TLib *,4));
    bstr_free(path); return hr;
}
#undef TL_ADV
