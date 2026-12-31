/* Read-only DOM for in-memory installer manifests. No network or DTD. */
#include "vendor/expat/expat.h"
static const Guid xml_dispatch = {0x20400,0,0,{192,0,0,0,0,0,0,70}};
#define DOM_ID(n) {0x2933bf80+(n),0x7b36,0x11d2,{178,14,0,192,79,152,62,96}}
static const Guid xml_node=DOM_ID(0), xml_doc=DOM_ID(1), xml_element=DOM_ID(6), xml_list=DOM_ID(2), xml_map=DOM_ID(3), xml_attr=DOM_ID(5);
#undef DOM_ID
typedef struct Dom Dom;
struct Dom {
    u64 vt;
    _Atomic u32 refs;
    char *name, **attrs, *text;
    size_t len, cap;
    Dom *first,*last,*next;
    i16 flags[4];
    bool attribute;
};
static const ApiFn dom_methods[76], element_methods[52], attr_methods[46];
static Dom *dom_new(const char *name) {
    Dom *d=calloc(1,sizeof *d);
    if (!d) return NULL;
    if (name && !(d->name=strdup(name))) { free(d); return NULL; }
    d->vt=name ? com_vtable("IXMLDOMElement",element_methods,52)
               : com_vtable("IXMLDOMDocument",dom_methods,76);
    atomic_init(&d->refs,1);
    d->flags[0]=d->flags[1]=-1;
    return d;
}
static u32 dom_drop(Dom *d) {
    u32 left=atomic_fetch_sub(&d->refs,1)-1;
    if (!left) {
        for (Dom *n=d->first,*next;n;n=next) { next=n->next; dom_drop(n); }
        if (d->attrs) for (char **a=d->attrs;*a;a++) free(*a);
        free(d->attrs); free(d->text); free(d->name); free(d);
    }
    return left;
}
static bool dom_supports(Dom *d,const Guid *g) {
    return guid_eq(g,&IID_IUnknown)||guid_eq(g,&xml_dispatch)||guid_eq(g,&xml_node)
        ||guid_eq(g,d->attribute?&xml_attr:d->name?&xml_element:&xml_doc);
}
static u32 xml_create(const Guid *g,void **out) {
    *out=NULL;
    Dom *d=dom_new(NULL);
    if (!d) return E_OUTOFMEMORY;
    if (!dom_supports(d,g)) { dom_drop(d); return E_NOINTERFACE; }
    *out=d; return S_OK;
}
F(dom_qi) {
    Dom *d=P(Dom,0);
    if (!arg(c,2)) return E_POINTER;
    *P(Dom*,2)=NULL;
    if (!dom_supports(d,P(Guid,1))) return E_NOINTERFACE;
    atomic_fetch_add(&d->refs,1); *P(Dom*,2)=d; return S_OK;
}
F(dom_add) { return atomic_fetch_add(&P(Dom,0)->refs,1)+1; }
F(dom_release) { return dom_drop(P(Dom,0)); }
typedef struct { XML_Parser parser; Dom *stack[129]; unsigned depth,count; } DomBuild;
static void dom_start(void *opaque,const char *name,const char **attrs) {
    DomBuild *b=opaque;
    if (b->depth>=128 || ++b->count>65536) goto error;
    Dom *p=b->stack[b->depth],*d=dom_new(name);
    if (!d) goto error;
    if (p->last) p->last->next=d; else p->first=d;
    p->last=d; b->stack[++b->depth]=d;
    size_t n=0;
    while (attrs[n]) n++;
    if (n) {
        d->attrs=calloc(n+1,sizeof(char*));
        if (!d->attrs) goto error;
        for (size_t i=0;i<n;i++) if (!(d->attrs[i]=strdup(attrs[i]))) goto error;
    }
    return;
error:
    XML_StopParser(b->parser,XML_FALSE);
}
static void dom_end(void *opaque,const char *name UNUSED) {
    DomBuild *b=opaque;
    if (b->depth) b->depth--;
}
static void dom_chars(void *opaque,const char *s,int n) {
    DomBuild *b=opaque;
    if (!b->depth || n<=0) return;
    Dom *d=b->stack[b->depth];
    if (d->len+n+1>d->cap) {
        size_t cap=(d->len+n+1)*2;
        char *t=realloc(d->text,cap);
        if (!t) { XML_StopParser(b->parser,XML_FALSE); return; }
        d->text=t; d->cap=cap;
    }
    memcpy(d->text+d->len,s,n); d->len+=n; d->text[d->len]=0;
}
static void dom_reject(void *opaque,const char *n UNUSED,const char *s UNUSED,const char *p UNUSED,int i UNUSED) {
    XML_StopParser(((DomBuild*)opaque)->parser,XML_FALSE);
}
static u32 dom_parse(Cpu *c,const char *src,u32 bytes,const char *encoding) {
    if (!arg(c,2)) return E_POINTER;
    *P(i16,2)=0;
    Dom *d=P(Dom,0);
    for (Dom *n=d->first,*next;n;n=next) { next=n->next; dom_drop(n); }
    d->first=d->last=NULL;

    if (!src || !bytes || bytes>16777216 || (encoding && (bytes&1))) return S_FALSE;
    Dom temp={0};
    DomBuild b={.parser=XML_ParserCreate(encoding),.stack={&temp}};
    if (!b.parser) return E_OUTOFMEMORY;
    XML_SetUserData(b.parser,&b);
    XML_SetElementHandler(b.parser,dom_start,dom_end);
    XML_SetCharacterDataHandler(b.parser,dom_chars);
    XML_SetStartDoctypeDeclHandler(b.parser,dom_reject);
    int ok=XML_Parse(b.parser,src,(int)bytes,1)==XML_STATUS_OK;
    XML_ParserFree(b.parser);
    if (!ok) { if (temp.first) dom_drop(temp.first); return S_FALSE; }
    d->first=temp.first; d->last=temp.last;
    *P(i16,2)=-1; return S_OK;
}
F(dom_load_xml) { return dom_parse(c,P(char,1),bstr_bytes(arg(c,1)),"UTF-16LE"); }
F(dom_load) {
    if (!arg(c,2)||!arg(c,1)) return E_POINTER;
    *P(i16,2)=0;
    Var *v=P(Var,1);
    if (getenv("VIGIL_HISTORY")) fprintf(stderr,"[XML28] load vt=%04x\n",v->vt);
    if (!v->p) return E_INVALIDARG;
    if (v->vt==8) {
        // MSXML load(BSTR) takes a filename, not the XML payload.
        char win[4096],host[4096];
        if(w2a(v->p,-1,win,sizeof win)>=sizeof win || !*win ||
           strstr(win,"://") || !strncmp(win,"\\\\",2) || !strncmp(win,"//",2) ||
           !path_host(win,host,sizeof host)) return S_FALSE;
        int fd=open(host,O_RDONLY|O_CLOEXEC|O_NONBLOCK);
        if(fd<0)return S_FALSE;
        struct stat st;
        if(fstat(fd,&st)||!S_ISREG(st.st_mode)||st.st_size<=0||st.st_size>16777216){
            close(fd);return S_FALSE;
        }
        size_t len=(size_t)st.st_size,used=0;
        char *buf=malloc(len);
        if(!buf){close(fd);return E_OUTOFMEMORY;}
        while(used<len){
            ssize_t n=read(fd,buf+used,len-used);
            if(n<0 && errno==EINTR)continue;
            if(n<=0)break;
            used+=(size_t)n;
        }
        close(fd);
        u32 hr=used==len?dom_parse(c,buf,(u32)len,NULL):S_FALSE;
        if(getenv("VIGIL_HISTORY"))fprintf(stderr,"[XML37] file bytes=%zu hr=%08x\n",used,hr);
        free(buf);return hr;
    }
    if (v->vt==0x2011) {
        Sa *a=v->p;
        if(a->dims!=1||a->size!=1) return E_INVALIDARG;
        if (wow_on) {
            const u32 *x=v->p;
            return dom_parse(c,(const char*)(u64)x[3],x[4],NULL);
        }
        return dom_parse(c,(const char*)a->data,a->b[0].n,NULL);
    }
    if (v->vt!=13 && v->vt!=9) return E_NOTIMPL;
    void *stream=NULL;
    u32 hr=com_qi(v->p,&IID_IStream,&stream);
    if (hr) return hr;
    u32 cap=32768,used=0;
    char *buf=proc_alloc(cap,false);
    if (!buf) { com_release(stream); return E_OUTOFMEMORY; }
    for (;;) {
        if (cap==used) {
            if (cap>=16777217) { hr=E_INVALIDARG; break; }
            cap=cap>=16777216?16777217:cap*2;
            char *next=proc_realloc(buf,cap);
            if (!next) { hr=E_OUTOFMEMORY; break; }
            buf=next;
        }
        u32 got=0;
        hr=com_call(stream,3,3,(u64[]){(u64)(buf+used),cap-used,(u64)&got});
        if (hr>1) break;
        if (got>cap-used) { hr=E_FAIL; break; }
        used+=got;
        if (hr==S_FALSE || !got) { hr=dom_parse(c,buf,used,NULL); break; }
    }
    if (getenv("VIGIL_HISTORY")) fprintf(stderr,"[XML28] bytes=%u hr=%08x\n",used,hr);
    proc_free(buf); com_release(stream); return hr;
}
F(dom_first) {
    if (!arg(c,1)) return E_POINTER;
    Dom *n=P(Dom,0)->first;
    *P(Dom*,1)=n;
    if (!n) return S_FALSE;
    atomic_fetch_add(&n->refs,1); return S_OK;
}
F(dom_name) {
    if (!arg(c,1)) return E_POINTER;
    const char *s=P(Dom,0)->name;
    return (*P(u64,1)=bstr_text(s?s:"#document"))?S_OK:E_OUTOFMEMORY;
}
F(dom_text) {
    if (!arg(c,1)) return E_POINTER;
    Dom *d=P(Dom,0);
    if (!d->name) d=d->first;
    if (d && d->first) return E_NOTIMPL;
    return (*P(u64,1)=bstr_text(d && d->text?d->text:""))?S_OK:E_OUTOFMEMORY;
}
F(dom_attr) {
    if (!arg(c,2)||!arg(c,1)) return E_POINTER;
    Var *v=P(Var,2); *v=(Var){.vt=1};
    char key[512];
    if (w2a(P(u16,1),-1,key,sizeof key)>=sizeof key) return E_INVALIDARG;
    for (char **a=P(Dom,0)->attrs;a && *a;a+=2) if (!strcmp(key,a[0])) {
        v->q=bstr_text(a[1]); if (!v->q) return E_OUTOFMEMORY;
        v->vt=8; return S_OK;
    }
    return S_FALSE;
}
#define DOM_FLAG(i) F(dom_get##i) { if(!arg(c,1))return E_POINTER; *P(i16,1)=P(Dom,0)->flags[i];return S_OK; } \
 F(dom_put##i) { if (i==2 && U32(1)) return E_NOTIMPL; P(Dom,0)->flags[i]=U32(1)?-1:0;return S_OK; }
DOM_FLAG(0) DOM_FLAG(1) DOM_FLAG(2) DOM_FLAG(3)
#undef DOM_FLAG
// Snapshot lists hold their nodes independently of document reloads.
typedef struct { u64 vt; _Atomic u32 refs; bool map; u32 count,pos; Dom **items; } DomList;
F(list_qi) {
    DomList *l=P(DomList,0); Guid *g=P(Guid,1);
    if(!arg(c,2)) return E_POINTER;
    *P(DomList*,2)=NULL;
    if(!guid_eq(g,&IID_IUnknown)&&!guid_eq(g,&xml_dispatch)&&!guid_eq(g,l->map?&xml_map:&xml_list)) return E_NOINTERFACE;
    *P(DomList*,2)=l; atomic_fetch_add(&l->refs,1); return S_OK;
}
F(list_add) { return atomic_fetch_add(&P(DomList,0)->refs,1)+1; }
static u32 list_drop(DomList *l) {
    u32 left=atomic_fetch_sub(&l->refs,1)-1;
    if(!left) {
        for(u32 i=0;i<l->count;i++) dom_drop(l->items[i]);
        free(l->items); free(l);
    }
    return left;
}
F(list_release) { return list_drop(P(DomList,0)); }
static u32 dom_return(Dom **out,Dom *d) {
    if(!out) return E_POINTER;
    *out=d;
    if(!d) return S_FALSE;
    atomic_fetch_add(&d->refs,1); return S_OK;
}
F(list_item) {
    DomList *l=P(DomList,0);
    return dom_return(P(Dom*,2),U32(1)<l->count?l->items[U32(1)]:NULL);
}
F(list_next) {
    DomList *l=P(DomList,0);
    return dom_return(P(Dom*,1),l->pos<l->count?l->items[l->pos++]:NULL);
}
F(list_length) { if(!arg(c,1))return E_POINTER; *P(u32,1)=P(DomList,0)->count;return S_OK; }
F(list_reset) { P(DomList,0)->pos=0;return S_OK; }
F(list_named) {
    DomList *l=P(DomList,0); char key[512];
    if(!arg(c,1)||w2a(P(u16,1),-1,key,sizeof key)>=sizeof key) return E_INVALIDARG;
    for(u32 i=0;i<l->count;i++) if(!strcmp(l->items[i]->name,key))return dom_return(P(Dom*,2),l->items[i]);
    return dom_return(P(Dom*,2),NULL);
}
static const ApiFn list_methods[12]={f_list_qi,f_list_add,f_list_release,[7]=f_list_item,f_list_length,f_list_next,f_list_reset};
static const ApiFn map_methods[17]={f_list_qi,f_list_add,f_list_release,[7]=f_list_named,[10]=f_list_item,f_list_length,[14]=f_list_next,f_list_reset};
static DomList *list_new(bool map) {
    DomList *l=calloc(1,sizeof *l);
    if(l) {
        l->vt=map?com_vtable("IXMLDOMNamedNodeMap",map_methods,17):com_vtable("IXMLDOMNodeList",list_methods,12);
        atomic_init(&l->refs,1); l->map=map;
    }
    return l;
}
static bool list_append(DomList *l,Dom *d) {
    if(!(l->count%16)) {
        Dom **items=realloc(l->items,(l->count+16)*sizeof *items);
        if(!items)return false;
        l->items=items;
    }
    atomic_fetch_add(&d->refs,1);l->items[l->count++]=d;return true;
}
static Dom *attr_node(char **a) {
    Dom *d=dom_new(a[0]);
    if(!d)return NULL;
    d->text=strdup(a[1]);
    if(!d->text){dom_drop(d);return NULL;}
    d->attribute=true; d->vt=com_vtable("IXMLDOMAttribute",attr_methods,46);
    return d;
}
F(dom_map) {
    if(!arg(c,1))return E_POINTER;
    *P(DomList*,1)=NULL;
    DomList *l=list_new(true);
    if(!l)return E_OUTOFMEMORY;
    for(char **a=P(Dom,0)->attrs;a&&*a;a+=2) {
        Dom *d=attr_node(a);
        if(!d||!list_append(l,d)){if(d)dom_drop(d);list_drop(l);return E_OUTOFMEMORY;}
        dom_drop(d);
    }
    *P(DomList*,1)=l;return S_OK;
}
F(dom_value) {
    if(!arg(c,1))return E_POINTER;
    Var *v=P(Var,1);*v=(Var){.vt=1};
    if(!P(Dom,0)->attribute)return S_FALSE;
    v->q=bstr_text(P(Dom,0)->text);if(!v->q)return E_OUTOFMEMORY;
    v->vt=8;return S_OK;
}
F(dom_type) { if(!arg(c,1))return E_POINTER;Dom *d=P(Dom,0);*P(u32,1)=d->attribute?2:d->name?1:9;return S_OK; }
// Evaluate child axes in document order, once per matching node even for unions.
static u32 dom_walk(Dom *parent,char **tests,unsigned count,DomList *list,Dom **first) {
    for(Dom *d=parent->first;d;d=d->next){
        char *next[64]; unsigned depth=0;
        bool match=false;
        for(unsigned i=0;i<count;i++){
            char *test=tests[i];
            if (*test=='/') {
                next[depth++]=test++;
                if (!strcmp(test,"*")||!strcmp(test,d->name))match=true;
                continue;
            }
            char *slash=strchr(tests[i],'/');
            size_t len=slash?(size_t)(slash-tests[i]):strlen(tests[i]);
            if(!(len==1&&tests[i][0]=='*') && (strlen(d->name)!=len||memcmp(tests[i],d->name,len)))continue;
            if(slash)next[depth++]=slash+1;
            else match=true;
        }
        if(match) {
            if(first)return dom_return(first,d);
            if(!list_append(list,d))return E_OUTOFMEMORY;
        }
        if(depth) {
            u32 hr=dom_walk(d,next,depth,list,first);
            if(hr!=S_FALSE)return hr;
        }
    }
    return S_FALSE;
}
static u32 dom_select(Cpu *c,bool one,bool children) {
    Dom *parent=P(Dom,0);
    void **out=P(void*,children?1:2);
    if(!out)return E_POINTER;
    *out=NULL;
    char query[512]="*";
    if(!children&&(!arg(c,1)||w2a(P(u16,1),-1,query,sizeof query)>=sizeof query))return E_INVALIDARG;
    char *q=query;
    if(!strncmp(q,"./",2))q+=2;
    char *tests[64]; unsigned count=0;
    char *rest=q;
    while(rest){
        char *test=strsep(&rest,"|");
        test+=strspn(test," \t\r\n");
        size_t len=strlen(test);
        while(len && strchr(" \t\r\n",test[len-1]))test[--len]=0;
        if(!strncmp(test,"./",2))test+=2;
        if(parent->name==NULL && test[0]=='/')test++;
        if(*test=='/' && test[1] && !strpbrk(test+1,"/[]() \t\r\n") && count<64){
            tests[count++]=test;
            continue;
        }
        if(!*test||*test=='/'||strstr(test,"//")||test[strlen(test)-1]=='/'||strpbrk(test,"[]() \t\r\n")||count==64)return E_NOTIMPL;
        tests[count++]=test;
    }
    q=tests[0];
    if(one&&*q=='@') {
        for(char **a=parent->attrs;a&&*a;a+=2)if(!strcmp(q+1,a[0]))return (*out=attr_node(a))?S_OK:E_OUTOFMEMORY;
        return S_FALSE;
    }
    DomList *l=one?NULL:list_new(false);
    if(!one&&!l)return E_OUTOFMEMORY;
    u32 hr=dom_walk(parent,tests,count,l,one?(Dom**)out:NULL);
    if(one)return hr;
    if(hr!=S_FALSE){list_drop(l);return hr;}
    *out=l;return S_OK;
}
F(dom_one){return dom_select(c,true,false);}
F(dom_many){
    u32 hr=dom_select(c,false,false);
    // Windows x86 MSXML clears stale last-error on successful selectNodes.
    if(hr==S_OK)set_err(c,0);
    return hr;
}
F(dom_children){return dom_select(c,false,true);}
#define DOM_COMMON f_dom_qi,f_dom_add,f_dom_release,[7]=f_dom_name,[8]=f_dom_value,[10]=f_dom_type,[12]=f_dom_children,[13]=f_dom_first,[17]=f_dom_map,[26]=f_dom_text,[36]=f_dom_many,[37]=f_dom_one,[41]=f_dom_name
static const ApiFn attr_methods[46]={DOM_COMMON,[43]=f_dom_name,[44]=f_dom_value};
static const ApiFn element_methods[52]={DOM_COMMON,[43]=f_dom_name,[44]=f_dom_attr};
static const ApiFn dom_methods[76]={DOM_COMMON,[45]=f_dom_first,[58]=f_dom_load,[62]=f_dom_get0,f_dom_put0,
    [65]=f_dom_load_xml,[67]=f_dom_get1,f_dom_put1,f_dom_get2,f_dom_put2,f_dom_get3,f_dom_put3};
#undef DOM_COMMON
