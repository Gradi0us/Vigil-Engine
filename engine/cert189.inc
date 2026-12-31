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
// Read-only PKCS#7 metadata. Never make a trust decision here. The pointer
// fields of packed messages must point inside the caller's buffer even on WOW.
typedef struct { char *oid; Blob param; } MsgAlg;
typedef struct { char *oid; u32 count, pad; Blob *values; } MsgAttr;
typedef struct { u32 count, pad; MsgAttr *items; } MsgAttrs;
typedef struct { u32 version, pad; Blob issuer, serial; MsgAlg hash, sig; Blob digest; MsgAttrs auth, unauth; } MsgSigner;
typedef struct { u32 n, ptr; } MsgBlob32;
typedef struct { u32 oid; MsgBlob32 param; } MsgAlg32;
typedef struct { u32 oid, count, values; } MsgAttr32;
typedef struct { u32 count, items; } MsgAttrs32;
typedef struct { u32 ver; MsgBlob32 serial; MsgAlg32 alg; MsgBlob32 issuer; u8 rest[80]; } MsgInfo32;
typedef struct { u32 version; MsgBlob32 issuer,serial; MsgAlg32 hash,sig; MsgBlob32 digest; MsgAttrs32 auth,unauth; } MsgSigner32;
_Static_assert(sizeof(MsgInfo32)==112 && sizeof(MsgSigner32)==68,"WOW CERT_INFO and CMSG_SIGNER_INFO");
_Static_assert(sizeof(Info)==208 && sizeof(MsgSigner)==136,"Win64 CERT_INFO and CMSG_SIGNER_INFO");
static MsgBlob32 msg_blob32(Blob b) { return (MsgBlob32){b.n,(u32)(u64)b.p}; }
static MsgAlg32 msg_alg32(MsgAlg v) { return (MsgAlg32){(u32)(u64)v.oid,msg_blob32(v.param)}; }
static MsgAttrs32 msg_attrs32(MsgAttrs v) { return (MsgAttrs32){v.count,(u32)(u64)v.items}; }

// Input length and nesting are bounded before walking. Pack in two passes,
// so a size request and ERROR_MORE_DATA never write even a partial pointer.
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
static bool msg_oid_text(Span body,char text[512]) {
    if(!body.n || body.n>96 || (body.p[body.n-1]&128))return false;
    oid_text(body,text,512);
    return text[0]!=0;
}
static bool msg_oid(MsgArena *a,Span *s,char **out) {
    Der d; char text[512];
    if(!der_want(s,6,&d)||!msg_oid_text(d.body,text))return false;
    *out=msg_take(a,strlen(text)+1);
    if(*out) strcpy(*out,text);
    return true;
}
static bool msg_alg(MsgArena *a,Span *s,MsgAlg *alg) {
    Der d,par;
    if(!der_want(s,0x30,&d)||!msg_oid(a,&d.body,&alg->oid))return false;
    if(d.body.n) {
        if(!der_next(&d.body,&par)||d.body.n)return false;
        // A DER NULL in AlgorithmIdentifier is an empty Parameters blob
        // on Windows. Preserve any actual non-null parameter verbatim.
        if(par.tag==5) return par.body.n==0;
        alg->param=msg_blob(a,par.all,false);
    }
    return true;
}
static bool msg_attrs(MsgArena *a,Span *s,u8 tag,MsgAttrs *out) {
    Der group,item,values,value;
    if(!der_want(s,tag,&group))return true;
    Span scan=group.body;
    while(scan.n) if(!der_want(&scan,0x30,&item)||++out->count>1024)return false;
    size_t stride=wow_on?sizeof(MsgAttr32):sizeof(MsgAttr);
    out->items=msg_take(a,out->count*stride);
    for(u32 i=0;i<out->count;i++) {
        MsgAttr v={0};
        if(!der_want(&group.body,0x30,&item)||!msg_oid(a,&item.body,&v.oid)||
           !der_want(&item.body,0x31,&values)||item.body.n)return false;
        scan=values.body;
        while(scan.n) if(!der_next(&scan,&value)||++v.count>1024)return false;
        size_t width=wow_on?sizeof(MsgBlob32):sizeof(Blob);
        v.values=msg_take(a,v.count*width);
        for(u32 j=0;j<v.count;j++) {
            if(!der_next(&values.body,&value))return false;
            Blob b=msg_blob(a,value.all,false);
            if(v.values) {
                u8 *ptr=(u8*)v.values+j*width;
                if(wow_on) { MsgBlob32 b32=msg_blob32(b); memcpy(ptr,&b32,sizeof b32); }
                else memcpy(ptr,&b,sizeof b);
            }
        }
        if(out->items) {
            u8 *ptr=(u8*)out->items+i*stride;
            if(wow_on) {
                MsgAttr32 item32={(u32)(u64)v.oid,v.count,(u32)(u64)v.values};
                memcpy(ptr,&item32,sizeof item32);
            } else memcpy(ptr,&v,sizeof v);
        }
    }
    return true;
}
typedef struct {
    u32 version;
    Span issuer,serial,hash,auth,sig,digest,unauth;
} MsgParts;
static bool msg_parts(Span s, MsgParts *parts) {
    Der ver,id,issuer,serial,digest,alg,attrs;
    if(!der_want(&s,2,&ver)||ver.body.n!=1||!der_want(&s,0x30,&id)||
       !der_want(&id.body,0x30,&issuer)||!der_want(&id.body,2,&serial)||!serial.body.n||id.body.n)return false;
    parts->version=ver.body.p[0];
    parts->issuer=issuer.all;
    parts->serial=serial.body;
    if(!der_want(&s,0x30,&alg))return false;
    parts->hash=alg.all;
    if(der_want(&s,0xa0,&attrs))parts->auth=attrs.all;
    if(!der_want(&s,0x30,&alg)||!der_want(&s,4,&digest))return false;
    parts->sig=alg.all;
    parts->digest=digest.body;
    if(der_want(&s,0xa1,&attrs))parts->unauth=attrs.all;
    return s.n==0;
}
static bool msg_unpack(MsgParts p,u32 param,MsgArena *a) {
    if(param==7) {
        void *dst=msg_take(a,wow_on?sizeof(MsgInfo32):sizeof(Info));
        Blob issuer=msg_blob(a,p.issuer,false), serial=msg_blob(a,p.serial,true);
        if(dst && wow_on) {
            MsgInfo32 v={.issuer=msg_blob32(issuer),.serial=msg_blob32(serial)};
            memcpy(dst,&v,sizeof v);
        } else if(dst) {
            Info v={.issuer=issuer,.serial=serial};
            memcpy(dst,&v,sizeof v);
        }
        return true;
    }
    if(param==8) {
        void *dst=msg_take(a,wow_on?sizeof(MsgAlg32):sizeof(MsgAlg));
        MsgAlg v={0};
        if(!msg_alg(a,&p.hash,&v))return false;
        if(dst && wow_on) { MsgAlg32 v32=msg_alg32(v); memcpy(dst,&v32,sizeof v32); }
        else if(dst)memcpy(dst,&v,sizeof v);
        return true;
    }
    if(param==9 || param==10) {
        void *dst=msg_take(a,wow_on?sizeof(MsgAttrs32):sizeof(MsgAttrs));
        MsgAttrs v={0};
        if(!msg_attrs(a,param==9?&p.auth:&p.unauth,param==9?0xa0:0xa1,&v))return false;
        if(dst && wow_on) { MsgAttrs32 v32=msg_attrs32(v); memcpy(dst,&v32,sizeof v32); }
        else if(dst)memcpy(dst,&v,sizeof v);
        return true;
    }
    if(param!=6)return false;
    void *dst=msg_take(a,wow_on?sizeof(MsgSigner32):sizeof(MsgSigner));
    MsgSigner v={.version=p.version};
    v.issuer=msg_blob(a,p.issuer,false);
    v.serial=msg_blob(a,p.serial,true);
    if(!msg_alg(a,&p.hash,&v.hash)||!msg_attrs(a,&p.auth,0xa0,&v.auth)||
       !msg_alg(a,&p.sig,&v.sig))return false;
    v.digest=msg_blob(a,p.digest,false);
    if(!msg_attrs(a,&p.unauth,0xa1,&v.unauth))return false;
    if(dst && wow_on) {
        MsgSigner32 v32={v.version,msg_blob32(v.issuer),msg_blob32(v.serial),msg_alg32(v.hash),
            msg_alg32(v.sig),msg_blob32(v.digest),msg_attrs32(v.auth),msg_attrs32(v.unauth)};
        memcpy(dst,&v32,sizeof v32);
    } else if(dst)memcpy(dst,&v,sizeof v);
    return true;
}

static u32 msg_bytes(void *dst,u32 *size,const void *src,size_t len) {
    if(!size || len>UINT32_MAX)return INVAL;
    u32 cap=dst?*size:0;
    *size=(u32)len;
    if(!dst)return 0;
    if(cap<len)return MORE;
    if(len)memcpy(dst,src,len);
    return 0;
}
static u32 msg_metadata(CertMessage *m,u32 param,u32 index,void *dst,u32 *size) {
    Span s={m->encoded,m->bytes};
    Der root,oid,wrapper,data,ver,content,tmp,set,crls={0},chosen={0};
    u32 val=0;
    if(!size)return INVAL;
    if(!der_want(&s,0x30,&root)||!der_want(&root.body,6,&oid)||!oid_is(oid.body,"1.2.840.113549.1.7.2")||
       !der_want(&root.body,0xa0,&wrapper)||!der_want(&wrapper.body,0x30,&data)||
       !der_want(&data.body,2,&ver)||!der_want(&data.body,0x31,&tmp)||!der_want(&data.body,0x30,&content))return BADTAG;
    // WIN_CERTIFICATE can include alignment padding after the actual message.
    if(param==29)return msg_bytes(dst,size,root.all.p,root.all.n);
    if(param==30) {
        if(!ver.body.n || ver.body.n>4 || (ver.body.p[0]&0x80))return BADTAG;
        for(size_t i=0;i<ver.body.n;i++)val=(val<<8)|ver.body.p[i];
        return msg_bytes(dst,size,&val,sizeof val);
    }
    if(param==2 || param==4) {
        if(!der_want(&content.body,6,&oid))return BADTAG;
        if(param==4) {
            char text[512];
            if(!msg_oid_text(oid.body,text))return BADTAG;
            return msg_bytes(dst,size,text,strlen(text)+1);
        }
        if(!content.body.n)return msg_bytes(dst,size,NULL,0);
        if(!der_want(&content.body,0xa0,&wrapper)||content.body.n||
           !der_next(&wrapper.body,&tmp)||wrapper.body.n)return BADTAG;
        Span payload=tmp.tag==4?tmp.body:tmp.all;
        return msg_bytes(dst,size,payload.p,payload.n);
    }
    der_want(&data.body,0xa0,&tmp);
    if(der_want(&data.body,0xa1,&tmp))crls=tmp;
    if(!der_want(&data.body,0x31,&set)||data.body.n)return BADTAG;
    bool crl=param==13 || param==14;
    Span all=crl?crls.body:set.body;
    while(all.n) {
        if(!der_next(&all,&tmp) || (!crl && tmp.tag!=0x30) || val>=4096)return BADTAG;
        if(val++==index)chosen=tmp;
    }
    if(param==5 || param==13)return msg_bytes(dst,size,&val,sizeof val);
    if(index>=val)return 0x80091008u; // CRYPT_E_INVALID_INDEX
    if(param==28 || param==14)return msg_bytes(dst,size,chosen.all.p,chosen.all.n);
    MsgParts p={0};
    if(!msg_parts(chosen.body,&p))return BADTAG;
    if(param==27)return msg_bytes(dst,size,p.digest.p,p.digest.n);
    MsgArena a={0};
    if(!msg_unpack(p,param,&a)||a.used>(32u<<20))return BADTAG;
    u32 cap=dst?*size:0;
    *size=(u32)a.used;
    if(!dst)return 0;
    if(cap<a.used)return MORE;
    if(wow_on && (u64)dst>UINT32_MAX-a.used)return INVAL;
    memset(dst,0,a.used);
    a=(MsgArena){dst,0};
    return msg_unpack(p,param,&a)?0:BADTAG;
}
API(crypt32, CryptMsgGetParam) {
    CertMessage *m=msg_get(arg(c,0));
    if (!m) return bad(c,6);
    u32 val=0, i=U32(2), bytes=4, *size=P(u32,4), err=0;
    const void *src=&val;
    void *dst=P(void,3);
    switch (U32(1)) {
        case 1: val=2; break;
        case 2: case 4: case 5: case 6: case 7: case 8: case 9: case 10:
        case 13: case 14: case 27: case 28: case 29: case 30:
            err=msg_metadata(m,U32(1),i,dst,size);
            obj_put(&m->o);
            return err ? bad(c,err) : 1;
        case 11: val=m->certs->n; break;
        case 12:
            if (i>=(u32)m->certs->n) { err=0x80091008u; break; }
            src=m->certs->v[i]->der; bytes=m->certs->v[i]->n; break;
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
