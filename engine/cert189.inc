// Bounded PE certificate directory reader. Metadata only, never a trust decision.
static bool cert_read_at(FILE *f, u64 size, u64 off, void *out, size_t n) {
    return off <= size && n <= size-off && !fseeko(f,(off_t)off,SEEK_SET) && fread(out,1,n,f)==n;
}
static u8 *embedded_cert(const char *win, size_t *n, u32 *error) {
    char h[1024];
    *error = NO_FILE;
    if (!path_host(win,h,sizeof h)) return NULL;
    FILE *f=fopen(h,"rb");
    if (!f) return NULL;
    struct stat st;
    u8 *p=NULL;
    u16 mz, magic, opt;
    u32 at, signature, dirs, entry[2], len;
    u16 kind;
    *error=0x80092009u;
    if (fstat(fileno(f),&st) || st.st_size<64) goto done;
    u64 size=st.st_size;
    if (!cert_read_at(f,size,0,&mz,2) || mz!=0x5a4d || !cert_read_at(f,size,60,&at,4) ||
        !cert_read_at(f,size,at,&signature,4) || signature!=0x4550) goto done;
    u64 header=(u64)at+24;
    if (!cert_read_at(f,size,header-4,&opt,2) || !cert_read_at(f,size,header,&magic,2)) goto done;
    u32 base=magic==0x20b ? 112 : magic==0x10b ? 96 : 0;
    if (!base || opt<base+40 || !cert_read_at(f,size,header+base-4,&dirs,4) || dirs<5 ||
        !cert_read_at(f,size,header+base+32,entry,8)) goto done;
    u64 pos=entry[0], end=pos+entry[1];
    if (pos<header+opt || end>size || (pos&7)) goto done;
    for (int i=0;i<64 && pos+8<=end;i++) {
        if (!cert_read_at(f,end,pos,&len,4) || len<=8 || len>end-pos ||
            !cert_read_at(f,end,pos+6,&kind,2)) break;
        if (kind==2) {
            if (len>(16u<<20)) break;
            p=malloc(len-8);
            if (!p) { *error=8; break; }
            if (!cert_read_at(f,end,pos+8,p,len-8)) { free(p); p=NULL; break; }
            *n=len-8;
            break;
        }
        pos+=((u64)len+7)&~7ull;
    }
done:
    fclose(f);
    return p;
}

typedef struct { Obj o; Store *certs; u8 *encoded; u32 bytes; } CertMessage;
static void msg_free(Obj *o) {
    CertMessage *m=(CertMessage *)o;
    obj_put(&m->certs->o); free(m->encoded); free(m);
}
static CertMessage *msg_get(u64 h) {
    Obj *o=handle_get(h,OBJ_OTHER);
    if (!o || o->destroy!=msg_free) { obj_put(o); return NULL; }
    return (CertMessage *)o;
}
// Read-only PKCS#7 metadata. Pointers are confined to the caller's output.
typedef struct { char *oid; Blob param; } MsgAlg;
typedef struct { char *oid; u32 count, pad; Blob *values; } MsgAttr;
typedef struct { u32 count, pad; MsgAttr *items; } MsgAttrs;
typedef struct { u32 version, pad; Blob issuer, serial; MsgAlg hash, sig; Blob digest; MsgAttrs auth, unauth; } MsgSigner;
typedef struct { u8 *base; size_t used; } MsgArena;
static void *msg_take(MsgArena *a,size_t n) {
    size_t off=a->used;
    a->used+=(n+7)&~(size_t)7;
    return a->base && n ? a->base+off : NULL;
}
static Blob msg_blob(MsgArena *a,Span s,bool reverse) {
    u8 *p=msg_take(a,s.n);
    if (p && reverse) for(size_t i=0;i<s.n;i++) p[i]=s.p[s.n-1-i];
    else if(p) memcpy(p,s.p,s.n);
    return (Blob){(u32)s.n,0,p};
}
static bool msg_oid(MsgArena *a,Span *s,char **out) {
    Der d; char t[512];
    if(!der_want(s,6,&d)||!d.body.n||d.body.n>96||d.body.p[d.body.n-1]&128)return false;
    oid_text(d.body,t,sizeof t);
    *out=msg_take(a,strlen(t)+1);
    if(*out) strcpy(*out,t);
    return true;
}
static bool msg_alg(MsgArena *a,Span *s,MsgAlg *alg) {
    Der d,par;
    if(!der_want(s,0x30,&d)||!msg_oid(a,&d.body,&alg->oid))return false;
    if(d.body.n) {
        if(!der_next(&d.body,&par)||d.body.n)return false;
        alg->param=msg_blob(a,par.all,false);
    }
    return true;
}
static bool msg_attrs(MsgArena *a,Span *s,u8 tag,MsgAttrs *out) {
    Der group,item,values,value;
    if(!der_want(s,tag,&group))return true;
    Span scan=group.body;
    while(scan.n) if(!der_want(&scan,0x30,&item)||++out->count>1024)return false;
    out->items=msg_take(a,out->count*sizeof(MsgAttr));
    for(u32 i=0;i<out->count;i++) {
        MsgAttr v={0};
        if(!der_want(&group.body,0x30,&item)||!msg_oid(a,&item.body,&v.oid)||
           !der_want(&item.body,0x31,&values)||item.body.n)return false;
        scan=values.body;
        while(scan.n) if(!der_next(&scan,&value)||++v.count>1024)return false;
        v.values=msg_take(a,v.count*sizeof(Blob));
        for(u32 j=0;j<v.count;j++) {
            if(!der_next(&values.body,&value))return false;
            Blob b=msg_blob(a,value.all,false);
            if(v.values)v.values[j]=b;
        }
        if(out->items)out->items[i]=v;
    }
    return true;
}
static bool msg_unpack(Span s,bool cert,MsgArena *a) {
    Der ver,id,issuer,serial,digest;
    if(!der_want(&s,2,&ver)||ver.body.n!=1||!der_want(&s,0x30,&id)||
       !der_want(&id.body,0x30,&issuer)||!der_want(&id.body,2,&serial)||!serial.body.n||id.body.n)return false;
    if(cert) {
        Info *dst=msg_take(a,sizeof(Info));
        Info info={0};
        info.issuer=msg_blob(a,issuer.all,false);
        info.serial=msg_blob(a,serial.body,true);
        if(dst)memcpy(dst,&info,sizeof info);
        return true;
    }
    MsgSigner *dst=msg_take(a,sizeof(MsgSigner));
    MsgSigner info={.version=ver.body.p[0]};
    info.issuer=msg_blob(a,issuer.all,false);
    info.serial=msg_blob(a,serial.body,true);
    if(!msg_alg(a,&s,&info.hash)||!msg_attrs(a,&s,0xa0,&info.auth)||
       !msg_alg(a,&s,&info.sig)||!der_want(&s,4,&digest))return false;
    info.digest=msg_blob(a,digest.body,false);
    if(!msg_attrs(a,&s,0xa1,&info.unauth)||s.n)return false;
    if(dst)memcpy(dst,&info,sizeof info);
    return true;
}
static u32 msg_signers(CertMessage *m,u32 param,u32 index,void *dst,u32 *size) {
    Span s={m->encoded,m->bytes},selected={0};
    Der root,oid,wrapper,data,tmp,set;
    if(!size)return INVAL;
    if(!der_want(&s,0x30,&root)||!der_want(&root.body,6,&oid)||!oid_is(oid.body,"1.2.840.113549.1.7.2")||
       !der_want(&root.body,0xa0,&wrapper)||!der_want(&wrapper.body,0x30,&data)||
       !der_want(&data.body,2,&tmp)||!der_want(&data.body,0x31,&tmp)||!der_want(&data.body,0x30,&tmp))return BADTAG;
    der_want(&data.body,0xa0,&tmp); der_want(&data.body,0xa1,&tmp);
    if(!der_want(&data.body,0x31,&set)||data.body.n)return BADTAG;
    u32 count=0;
    while(set.body.n) {
        if(!der_want(&set.body,0x30,&tmp)||count>=4096)return BADTAG;
        if(count++==index)selected=tmp.body;
    }
    u32 cap=dst ? *size : 0;
    if(param==5) {
        *size=4;
        if(dst && cap<4)return MORE;
        if(dst)memcpy(dst,&count,4);
        return 0;
    }
    if(index>=count)return 0x80091008u;
    if(wow_on)return 50;
    MsgArena a={0};
    if(!msg_unpack(selected,param==7,&a)||a.used>(32u<<20))return BADTAG;
    *size=(u32)a.used;
    if(!dst)return 0;
    if(cap<a.used)return MORE;
    memset(dst,0,a.used);
    a=(MsgArena){dst,0};
    return msg_unpack(selected,param==7,&a) ? 0 : BADTAG;
}
API(crypt32, CryptMsgGetParam) {
    CertMessage *m=msg_get(arg(c,0));
    if (!m) return bad(c,6);
    u32 val=0, i=U32(2), bytes=4, *size=P(u32,4), err=0;
    const void *src=&val;
    void *dst=P(void,3);
    switch (U32(1)) {
        case 1: val=2; break;
        case 5: case 6: case 7:
            err=msg_signers(m,U32(1),i,dst,size);
            obj_put(&m->o);
            return err ? bad(c,err) : 1;
        case 11: val=m->certs->n; break;
        case 12:
            if (i>=(u32)m->certs->n) { err=0x80091008u; break; }
            src=m->certs->v[i]->der; bytes=m->certs->v[i]->n; break;
        case 29: src=m->encoded; bytes=m->bytes; break;
        default: err=0x80091004u;
    }
    if (!size) err=INVAL;
    if (!err) {
        if (dst && *size<bytes) err=MORE;
        else if (dst) memcpy(dst,src,bytes);
        *size=bytes;
    }
    obj_put(&m->o);
    return err ? bad(c,err) : 1;
}
API(crypt32, CryptMsgClose) {
    CertMessage *m=msg_get(arg(c,0));
    if (!m) return bad(c,6);
    handle_close(arg(c,0)); obj_put(&m->o); return 1;
}
