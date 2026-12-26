// XmlLite. Giữ chuỗi của nút hiện tại đến lần Read tiếp theo.
#include "nt_ext.h"
#include "nt_thieu.h"
#include <stddef.h>
#include <strings.h>

#define INVALID 0x80070057u
#define POINTER 0x80004003u
#define MEMORY 0x8007000eu
#define ENCODING 0xc00cee02u
#define SYNTAX 0xc00cee2du
#define ACTION 0xc00cef0bu
#define X P(Xml,0)
#define W(i) P(u16,i)
#define METHOD(n) static u64 n(Cpu *c)

typedef struct { u16 *p; size_t n, cap; } Buffer;
typedef struct Node {
    struct Node *next;
    u16 *name, *prefix, *local, *value;
    const u16 *uri;
    u32 line, col;
} Node;
typedef struct Frame {
    struct Frame *prev;
    Node tag;
    bool mixed;
} Frame;
typedef struct {
    u64 vt;
    _Atomic u32 refs;
    int kind, cp;
    bool hint, loaded, empty, pending, started, ended, bom;
    void *stream;
    u16 *base, *pos;
    u64 prop[8];
    u32 type, error, depth, roots, line, col, count;
    size_t chunk, sent;
    Buffer data;
    Node node, *attr;
    Frame *top;
} Xml;
static const Guid unknown = {0,0,0,{192,0,0,0,0,0,0,70}};
static const Guid seq = {0x0c733a30,0x2a1c,0x11ce,{0xad,0xe5,0,0xaa,0,0x44,0x77,0x3d}};
static const Guid ids[] = {
    {0x7279fc81,0x709d,0x4095,{0xb6,0x3d,0x69,0xfe,0x4b,0xd,0x90,0x30}},
    {0x7279fc88,0x709d,0x4095,{0xb6,0x3d,0x69,0xfe,0x4b,0xd,0x90,0x30}}
};
static const ApiFn wrapper[3];
static u64 wrapvt(void) { return com_vtable("XmlStream",wrapper,3); }
static u32 unsupported(Cpu *c,const char *what) {
    missing_event(c,"xmllite",what);
    return 0x80004001u;
}
static bool eq(const u16 *a,const u16 *b) {
    if (!a) a=u"";
    if (!b) b=u"";
    while (*a && *a==*b) a++,b++;
    return *a==*b;
}
static bool begins(const u16 *p,const u16 *s) {
    while (*s) if (*p++!=*s++) return false;
    return true;
}
static bool space(u16 v) { return v==32 || v==9 || v==10 || v==13; }
static bool valid(u32 v) {
    return (v<32 && space((u16)v)) || (v>=32 && v<0xd800) || (v>=0xe000 && v<=0xfffd) || (v>=65536 && v<=0x10ffff);
}
static bool chars(const u16 *p,size_t n) {
    for (size_t i=0;i<n;i++) {
        if (p[i]>=0xd800 && p[i]<0xdc00) {
            if (++i==n || p[i]<0xdc00 || p[i]>0xdfff) return false;
        } else if (!valid(p[i])) return false;
    }
    return true;
}
static u16 *dup16(const u16 *s,size_t n) {
    u16 *p=malloc(2*(n+1));
    if (p) { if (n) memcpy(p,s,2*n); p[n]=0; }
    return p;
}
static bool reserve(Buffer *b,size_t n) {
    if (n<=b->cap) return true;
    if (n>SIZE_MAX/4) return false;
    u16 *p=realloc(b->p,n*4);
    if (!p) return false;
    b->p=p; b->cap=n*2;
    return true;
}
static void clear_node(Node *n) {
    Node *head=n;
    while (n) {
        Node *next=n->next;
        free(n->name); free(n->value); free(n->prefix);
        if (n!=head) free(n);
        n=next;
    }
    *head=(Node){0};
}
static void pop(Xml *x) {
    Frame *f=x->top;
    x->top=f->prev; x->depth--;
    clear_node(&f->tag); free(f);
}
static void reset(Xml *x) {
    while (x->top) pop(x);
    clear_node(&x->node);
    free(x->data.p); free(x->base);
    if (x->stream) com_call(x->stream,2,0,NULL);
    memset(&x->type,0,sizeof(*x)-offsetof(Xml,type));
    x->stream=NULL; x->base=x->pos=NULL;
    x->hint=x->loaded=x->empty=x->pending=x->started=x->ended=x->bom=false;
    x->line=x->col=1;
}
METHOD(addref) { return ++X->refs; }
METHOD(query) {
    Xml *x=X;
    if (!arg(c,2)) return POINTER;
    *P(Xml*,2)=NULL;
    if (!arg(c,1) || (!guid_eq(P(Guid,1),&unknown) &&
        (x->kind>=2 || !guid_eq(P(Guid,1),ids+x->kind)))) return 0x80004002u;
    *P(Xml*,2)=x; x->refs++; return 0;
}
static u32 flush(Xml *x);
METHOD(release) {
    Xml *x=X;
    u32 n=--x->refs;
    if (!n) {
        if (x->kind==1 && x->stream) flush(x);
        reset(x); free(x);
    }
    return n;
}
static const ApiFn wrapper[3]={query,addref,release};
static u32 connect_stream(Xml *x,void *stream) {
    u64 a[]={(u64)&seq,(u64)&x->stream};
    u32 hr=com_call(stream,0,2,a);
    if (hr==0x80004002u) {
        static const Guid iid={12,0,0,{192,0,0,0,0,0,0,70}};
        a[0]=(u64)&iid; hr=com_call(stream,0,2,a);
    }
    return hr;
}
static u64 wrap(Cpu *c,bool writer,bool named) {
    Xml **out=P(Xml*,writer?3:5);
    if (!out) return POINTER;
    *out=NULL;
    if (!arg(c,0)) return INVALID;
    if (arg(c,1)) return unsupported(c,"IMalloc");
    u32 cp=U32(2);
    if (named) {
        char name[32];
        w2a(W(2),-1,name,sizeof name);
        cp=!strcasecmp(name,"utf-8") || !strcasecmp(name,"utf8") ? 65001 :
           !strcasecmp(name,"utf-16") || !strcasecmp(name,"utf-16le") ? 1200 :
           !strcasecmp(name,"utf-16be") ? 1201 : 0;
    }
    if (cp!=65001 && cp!=1200 && cp!=1201) {
        missing_event(c,"xmllite","encoding"); return ENCODING;
    }
    Xml *x=calloc(1,sizeof *x);
    if (!x) return MEMORY;
    x->vt=wrapvt(); x->refs=1; x->kind=2+writer; x->cp=cp;
    if (!writer) {
        x->hint=U32(3)!=0;
        if (W(4) && !(x->base=dup16(W(4),wlen(W(4))))) { free(x); return MEMORY; }
    }
    u32 hr=connect_stream(x,P(void,0));
    if (hr) { free(x->base); free(x); return hr; }
    *out=x; return 0;
}
METHOD(in_cp) { return wrap(c,false,false); }
METHOD(in_name) { return wrap(c,false,true); }
METHOD(out_cp) { return wrap(c,true,false); }
METHOD(out_name) { return wrap(c,true,true); }
METHOD(attach) {
    Xml *x=X,*s=P(Xml,1);
    if (x==s) return INVALID;
    if (x->kind && x->stream) { u32 hr=flush(x); if (hr) return hr; }
    reset(x); x->cp=x->kind?65001:0;
    if (!x->kind) x->prop[5]=s?0:4;
    if (!s) return 0;
    if (s->vt!=wrapvt()) return connect_stream(x,s);
    if (s->kind!=x->kind+2) return INVALID;
    if (s->base && !(x->base=dup16(s->base,wlen(s->base)))) return MEMORY;
    x->cp=s->cp; x->hint=s->hint; x->stream=s->stream;
    com_call(x->stream,1,0,NULL); return 0;
}
METHOD(getprop) {
    if (U32(1)>(X->kind?5u:7u)) return INVALID;
    if (!arg(c,2)) return POINTER;
    *P(u64,2)=X->prop[U32(1)]; return 0;
}
METHOD(setprop) {
    Xml *x=X;
    u32 k=U32(1);
    if (k>(x->kind?5u:7u) || (!x->kind && k==5)) return INVALID;
    if ((k==0 || (!x->kind && (k==3 || k==4))) && arg(c,2)) return unsupported(c,"property");
    if (k==(x->kind?4u:1u) && arg(c,2)>2) return INVALID;
    x->prop[k]=arg(c,2); return 0;
}

static u32 load_input(Xml *x) {
    Buffer *b=&x->data;
    size_t n=0;
    for (;;) {
        if (!reserve(b,n+4097)) return MEMORY;
        u32 got=0;
        u64 a[]={(u64)b->p+n,4096,(u64)&got};
        u32 hr=com_call(x->stream,3,3,a);
        if (hr>>31) return hr;
        if (got>4096) return 0x8003001eu;
        n+=got;
        if (!got || hr==1) break;
    }
    u8 *s=(u8*)b->p;
    int cp=x->cp;
    if (!cp || x->hint) {
        if (n>=2 && ((s[0]==255 && s[1]==254) || !s[1])) cp=1200;
        else if (n>=2 && ((s[0]==254 && s[1]==255) || !s[0])) cp=1201;
        else if (!cp || (n>=3 && !memcmp(s,"\xef\xbb\xbf",3))) cp=65001;
    }
    b->n=n;
    if (cp==65001) {
        u16 *p=malloc((n+1)*2);
        if (!p) return MEMORY;
        n=a2w((char*)s,n,p,n+1);
        // Giải mã UTF-8 không được tự thay byte sai bằng U+FFFD.
        size_t bytes=w2a(p,n,NULL,0);
        char *check=malloc(bytes+1);
        if (!check) { free(p); return MEMORY; }
        w2a(p,n,check,bytes+1);
        bool ok=bytes==b->n && !memcmp(check,s,bytes);
        free(check); free(s); b->p=p;
        if (!ok) return ENCODING;
    } else {
        if (n%2) return ENCODING;
        n/=2;
        if (cp==1201) for (size_t i=0;i<n;i++) b->p[i]=(b->p[i]<<8)|(b->p[i]>>8);
    }
    if (!chars(b->p,n)) return 0xc00cee2bu;
    size_t j=0;
    for (size_t i=(n && *b->p==0xfeff);i<n;i++) {
        u16 v=b->p[i];
        if (v==13) { if (i+1<n && b->p[i+1]==10) i++; v=10; }
        b->p[j++]=v;
    }
    b->p[j]=0; b->n=j; x->pos=b->p; x->loaded=true;
    return 0;
}
static void step(Xml *x) {
    if (*x->pos++==10) x->line++,x->col=1;
    else x->col++;
}
static void skip(Xml *x) { while (space(*x->pos)) step(x); }
static bool take(Xml *x,const u16 *s) {
    if (!begins(x->pos,s)) return false;
    while (*s++) step(x);
    return true;
}
static bool letter(u16 v) {
    return v=='_' || (v>='a' && v<='z') || (v>='A' && v<='Z') ||
        (v>=0xc0 && v!=0xd7 && v!=0xf7 && v<0xfffe);
}
static bool part(u16 v) { return letter(v) || (v>='0' && v<='9') || v=='-' || v=='.' || v==0xb7; }
static u32 parse_name(Xml *x,Node *n) {
    u16 *start=x->pos;
    size_t k=0;
    if (!letter(*start)) return 0xc00cee39u;
    while (part(*x->pos)) step(x);
    if (take(x,u":")) {
        k=x->pos-start;
        n->prefix=dup16(start,k-1);
        if (!n->prefix) return MEMORY;
        if (!letter(*x->pos)) return 0xc00cee62u;
        while (part(*x->pos)) step(x);
    }
    n->name=dup16(start,x->pos-start);
    if (!n->name) return MEMORY;
    n->local=n->name+k;
    return 0;
}
static u32 decode_entities(u16 *s,bool attr) {
    u16 *p=s;
    while (*s) {
        if (*s!='&') {
            if (attr && *s=='<') return 0xc00cee26u;
            *p++=attr && space(*s)?32:*s;
            s++; continue;
        }
        s++;
        u32 v=0;
        if (*s=='#') {
            s++;
            int base=*s=='x'?16:10;
            if (base==16) s++;
            while (*s && *s!=';') {
                int d=*s>='0' && *s<='9'?*s-'0':*s>='A' && *s<='F'?*s-'A'+10:
                    *s>='a' && *s<='f'?*s-'a'+10:16;
                if (d>=base) return SYNTAX;
                v=v*base+d; s++;
                if (v>0x10ffff) return 0xc00cee2bu;
            }
            if (!valid(v)) return 0xc00cee2bu;
        } else if (begins(s,u"amp;")) v='&',s+=3;
        else if (begins(s,u"lt;")) v='<',s+=2;
        else if (begins(s,u"gt;")) v='>',s+=2;
        else if (begins(s,u"quot;")) v='"',s+=4;
        else if (begins(s,u"apos;")) v='\'',s+=4;
        else return 0xc00cee47u;
        if (*s++!=';') return 0xc00cee22u;
        if (v>65535) { v-=65536; *p++=0xd800+(v>>10); v=0xdc00+(v&1023); }
        *p++=v;
    }
    *p=0; return 0;
}
static const u16 *lookup(Xml *x,const u16 *prefix) {
    if (eq(prefix,u"xml")) return u"http://www.w3.org/XML/1998/namespace";
    if (eq(prefix,u"xmlns")) return u"http://www.w3.org/2000/xmlns/";
    for (Frame *f=x->top;f;f=f->prev)
        for (Node *a=f->tag.next;a;a=a->next)
            if (eq(a->prefix,u"xmlns")?eq(a->local,prefix):eq(a->name,u"xmlns") && eq(prefix,NULL))
                return a->value;
    return eq(prefix,NULL)?u"":NULL;
}
static u32 attributes(Xml *x,Node *n,bool decl) {
    Node *last=n;
    for (;;) {
        bool ws=space(*x->pos);
        skip(x);
        if (decl) { if (take(x,u"?>")) break; }
        else {
            if (take(x,u"/>")) { x->empty=true; break; }
            if (take(x,u">")) break;
        }
        if (!ws) return 0xc00cee21u;
        last->next=calloc(1,sizeof(Node)); last=last->next;
        if (!last) return MEMORY;
        last->line=x->line; last->col=x->col;
        u32 hr=parse_name(x,last);
        if (hr) return hr;
        skip(x);
        if (!take(x,u"=")) return 0xc00cee25u;
        skip(x);
        u16 q=*x->pos;
        if (q!='"' && q!='\'') return 0xc00cee24u;
        step(x);
        u16 *p=x->pos;
        while (*x->pos && *x->pos!=q) step(x);
        if (!*x->pos) return 0xc00cee24u;
        last->value=dup16(p,x->pos-p);
        if (!last->value) return MEMORY;
        step(x);
        if ((hr=decode_entities(last->value,true))) return hr;
        x->count++;
    }
    for (Node *a=n->next;a;a=a->next) {
        a->uri=eq(a->name,u"xmlns")?lookup(x,u"xmlns"):a->prefix?lookup(x,a->prefix):u"";
        if (!a->uri) return 0xc00cee65u;
        for (Node *b=n->next;b!=a;b=b->next)
            if (eq(a->local,b->local) && eq(a->uri,b->uri)) return 0xc00cee3cu;
    }
    return 0;
}
static Node *current(Xml *x) { return x->type==1?&x->top->tag:&x->node; }
static u32 next_node(Xml *x) {
    if (!x->loaded) { u32 hr=load_input(x); if (hr) return hr; }
    if (x->empty || x->type==15) pop(x);
    clear_node(&x->node); x->attr=NULL; x->chunk=x->count=x->type=0; x->empty=false;
    bool doc=x->prop[1]==2;
    if (!*x->pos) return x->top?0xc00cee01u:doc && !x->roots?0xc00cee3au:1;
    Node *n=&x->node;
    n->line=x->line; n->col=x->col;
    const u16 *end=NULL;
    if (!take(x,u"<")) {
        u16 *start=x->pos;
        x->type=13;
        while (*x->pos && *x->pos!='<') {
            if (!space(*x->pos)) x->type=3;
            if (begins(x->pos,u"]]>")) return 0xc00cee4du;
            step(x);
        }
        if (doc && !x->top && x->type==3) return 0xc00cee3au;
        n->value=dup16(start,x->pos-start);
        return n->value?decode_entities(n->value,false):MEMORY;
    }
    if (take(x,u"!--")) x->type=8,end=u"-->";
    else if (take(x,u"![CDATA[")) {
        if (doc && !x->top) return SYNTAX;
        x->type=4; end=u"]]>";
    } else if (take(x,u"!DOCTYPE")) return 0xc00cee4fu;
    else if (take(x,u"?")) {
        u32 hr=parse_name(x,n);
        if (hr) return hr;
        if (eq(n->name,u"xml")) {
            if (n->line!=1 || n->col!=1) return 0xc00cee3eu;
            x->type=17;
            hr=attributes(x,n,true);
            if (hr) return hr;
            return n->next && eq(n->next->name,u"version") && eq(n->next->value,u"1.0")?0:0xc00cee40u;
        }
        skip(x); x->type=7; end=u"?>";
    }
    if (end) {
        u16 *start=x->pos;
        while (*x->pos && !begins(x->pos,end)) {
            if (x->type==8 && begins(x->pos,u"--")) return 0xc00cee2fu;
            step(x);
        }
        n->value=dup16(start,x->pos-start);
        if (!n->value) return MEMORY;
        return take(x,end)?0:0xc00cee01u;
    }
    if (take(x,u"/")) {
        u32 hr=parse_name(x,n);
        if (hr) return hr;
        if (!x->top || !eq(x->top->tag.name,n->name)) return 0xc00cee3bu;
        skip(x); n->uri=x->top->tag.uri; x->type=15;
        return take(x,u">")?0:0xc00cee23u;
    }
    if (!x->top && x->roots++ && doc) return 0xc00cee3au;
    if (x->prop[6] && x->depth>=x->prop[6]) return 0xc00cee81u;
    Frame *f=calloc(1,sizeof *f);
    if (!f) return MEMORY;
    f->prev=x->top; x->top=f; x->depth++;
    f->tag=*n; n=&f->tag; x->type=1;
    u32 hr=parse_name(x,n);
    if (hr || (hr=attributes(x,n,false))) return hr;
    n->uri=lookup(x,n->prefix);
    return n->uri?0:0xc00cee65u;
}

static u32 advance(Xml *x) {
    if (x->error) return x->error;
    if (!x->stream) return 1;
    u32 hr=next_node(x);
    x->prop[5]=hr==1?3:hr?2:1;
    if (hr>>31) x->error=hr;
    return hr;
}
METHOD(read_xml) {
    u32 hr=advance(X);
    if (arg(c,1)) *P(u32,1)=hr?0:X->type;
    return hr;
}
METHOD(node_type) {
    if (!arg(c,1)) return POINTER;
    *P(u32,1)=X->attr?2:X->type; return 0;
}
static u32 move_attr(Xml *x,Node *a) {
    if (!a) return 1;
    x->attr=a; x->chunk=0; return 0;
}
METHOD(first_attr) { return move_attr(X,current(X)->next); }
METHOD(next_attr) { return move_attr(X,(X->attr?X->attr:current(X))->next); }
METHOD(find_attr) {
    if (!W(1)) return INVALID;
    for (Node *a=current(X)->next;a;a=a->next)
        if (eq(W(1),a->local) && eq(W(2),a->uri)) return move_attr(X,a);
    return 1;
}
METHOD(element) {
    if (!X->attr) return 1;
    X->attr=NULL; X->chunk=0; return 0;
}
static Node *selected(Xml *x) { return x->attr?x->attr:current(x); }
static u32 string_result(Cpu *c,const u16 *s) {
    if (!arg(c,1)) return POINTER;
    if (!s) s=u"";
    *P(const u16*,1)=s;
    if (arg(c,2)) *P(u32,2)=wlen(s);
    return 0;
}
METHOD(qname) { return string_result(c,selected(X)->name); }
METHOD(uri) { return string_result(c,selected(X)->uri); }
METHOD(local) { return string_result(c,selected(X)->local); }
METHOD(prefix) { return string_result(c,selected(X)->prefix); }
METHOD(base) { return string_result(c,X->base); }
METHOD(value) {
    u16 *s=selected(X)->value;
    return string_result(c,s?s+X->chunk:NULL);
}
METHOD(chunk) {
    if (!arg(c,3) || (!W(1) && U32(2))) return POINTER;
    u16 *s=selected(X)->value;
    size_t n=s?wlen(s)-X->chunk:0;
    if (n>U32(2)) n=U32(2);
    if (n) memcpy(W(1),s+X->chunk,n*2);
    X->chunk+=n; *P(u32,3)=n; return n?0:1;
}
METHOD(is_default) { (void)c; return 0; } // Không cho DTD khai báo giá trị mặc định.
METHOD(is_empty) { return X->empty && !X->attr; }
METHOD(eof_xml) { return X->prop[5]==3; }
static u32 number(Cpu *c,u32 v) {
    if (!arg(c,1)) return POINTER;
    *P(u32,1)=v; return 0;
}
METHOD(line) { return number(c,selected(X)->line); }
METHOD(column) { return number(c,selected(X)->col); }
METHOD(count) { return number(c,X->count); }
static u32 level(Xml *x) { return x->depth-(x->type==1 || x->type==15)+(x->attr!=NULL); }
METHOD(depth) { return number(c,level(X)); }

// Ghi theo số byte thực sự được ISequentialStream nhận, kể cả khi ghi thiếu.
static u32 flush(Xml *x) {
    Buffer *b=&x->data;
    if (!x->stream || !b->n) return x->error;
    size_t n=x->cp==65001?w2a(b->p,b->n,NULL,0):b->n*2;
    u8 *buf=malloc(n+1);
    if (!buf) return MEMORY;
    if (x->cp==65001) w2a(b->p,b->n,(char*)buf,n+1);
    else for (size_t i=0;i<n;i++) buf[i]=((u8*)b->p)[i^(x->cp==1201)];
    u32 hr=0;
    while (x->sent<n) {
        u32 done=0,ask=n-x->sent>0x100000?0x100000:n-x->sent;
        u64 a[]={(u64)(buf+x->sent),ask,(u64)&done};
        hr=com_call(x->stream,4,3,a);
        if (done>ask || (!done && !hr)) hr=0x8003001du;
        if (done<=ask) x->sent+=done;
        if (hr) break;
    }
    free(buf);
    if (!hr) b->n=x->sent=0;
    return hr?hr:x->error;
}
METHOD(flush_xml) { return flush(X); }
static void putn(Xml *x,const u16 *s,size_t n) {
    Buffer *b=&x->data;
    if (!n || x->error) return;
    if (!reserve(b,b->n+n+2)) { x->error=MEMORY; return; }
    if (!x->bom && x->prop[2] && x->cp!=65001) b->p[b->n++]=0xfeff;
    x->bom=true;
    memcpy(b->p+b->n,s,2*n); b->n+=n; b->p[b->n]=0;
}
static void put(Xml *x,const u16 *s) { if (s) putn(x,s,wlen(s)); }
static void escaped(Xml *x,const u16 *s,size_t n,bool attr) {
    if (!chars(s,n)) { x->error=0xc00cee2bu; return; }
    for (size_t i=0;i<n;i++) {
        u16 v=s[i];
        const u16 *r=v=='<'?u"&lt;":v=='&'?u"&amp;":v=='>'?u"&gt;":
            attr && v=='"'?u"&quot;":attr && v==10?u"&#xA;":attr && v==9?u"&#x9;":v==13?u"&#xD;":NULL;
        if (r) put(x,r); else putn(x,s+i,1);
    }
}
static void close_tag(Xml *x) {
    if (x->pending) { put(x,u">"); x->pending=false; }
}
static void indent(Xml *x) {
    if (!x->prop[1] || (x->top && x->top->mixed) || !x->bom) return;
    put(x,u"\r\n");
    for (u32 i=0;i<x->depth;i++) put(x,u"  ");
}
static bool good_name(const u16 *s) {
    if (!s || !letter(*s)) return false;
    while (part(*s)) s++;
    return !*s;
}
static u16 *qualified(const u16 *p,const u16 *s) {
    size_t a=p?wlen(p):0,b=wlen(s);
    u16 *r=malloc(2*(a+b+2));
    if (r) {
        if (a) { memcpy(r,p,2*a); r[a++]=':'; }
        memcpy(r+a,s,2*(b+1));
    }
    return r;
}
static u32 attribute(Xml *x,const u16 *p,const u16 *s,const u16 *ns,const u16 *v) {
    if (!x->pending) return ACTION;
    if (!good_name(s) || (p && *p && !good_name(p))) return INVALID;
    Node *t=&x->top->tag;
    bool decl=eq(p,u"xmlns") || (eq(p,NULL) && eq(s,u"xmlns"));
    if (!decl && !eq(p,NULL) && !eq(lookup(x,p),ns) && !eq(ns,NULL)) {
        u32 hr=attribute(x,u"xmlns",p,NULL,ns);
        if (hr) return hr;
    }
    if (!decl && !eq(p,NULL) && !lookup(x,p)) return 0xc00cef09u;
    if (!decl && eq(p,NULL) && !eq(ns,NULL)) {
        u16 auto_p[16]; char tmp[16];
        do {
            snprintf(tmp,sizeof tmp,"p%u",++x->count);
            a2w(tmp,-1,auto_p,16);
        } while (lookup(x,auto_p));
        return attribute(x,auto_p,s,ns,v);
    }
    for (Node *b=t->next;b;b=b->next)
        if (eq(p,b->prefix) && eq(s,b->local)) return 0xc00cef04u;
    Node *a=calloc(1,sizeof *a);
    if (!a) return MEMORY;
    a->next=t->next; t->next=a;
    a->name=qualified(p,s); a->value=dup16(v,v?wlen(v):0);
    if (!a->name || !a->value) return MEMORY;
    a->local=a->name;
    if (p && *p) {
        a->prefix=dup16(p,wlen(p));
        if (!a->prefix) return MEMORY;
        a->local+=wlen(p)+1;
    }
    put(x,u" "); put(x,a->name); put(x,u"=\"");
    escaped(x,a->value,wlen(a->value),true); put(x,u"\"");
    return x->error;
}
static u32 start(Xml *x,const u16 *p,const u16 *s,const u16 *ns) {
    if (!good_name(s) || (!eq(p,NULL) && !good_name(p))) return INVALID;
    if (!x->top && x->roots && x->prop[4]==2) return ACTION;
    const u16 *old=lookup(x,p);
    if (!eq(p,NULL) && !old && eq(ns,NULL)) return 0xc00cef09u;
    Frame *f=calloc(1,sizeof *f);
    if (!f) return MEMORY;
    f->tag.name=qualified(p,s);
    if (!f->tag.name) { free(f); return MEMORY; }
    if (!x->top) x->roots++;
    close_tag(x); indent(x);
    put(x,u"<"); put(x,f->tag.name);
    f->prev=x->top; x->top=f; x->depth++; x->pending=true;
    if (ns && !eq(ns,old))
        return eq(p,NULL)?attribute(x,NULL,u"xmlns",NULL,ns):attribute(x,u"xmlns",p,NULL,ns);
    return x->error;
}
static u32 finish(Xml *x,bool full) {
    if (!x->top) return ACTION;
    if (x->pending && !full) put(x,x->prop[5]?u"/>":u" />");
    else {
        bool newline=!x->pending && !x->top->mixed;
        close_tag(x);
        if (newline && x->prop[1]) {
            put(x,u"\r\n");
            for (u32 i=1;i<x->depth;i++) put(x,u"  ");
        }
        put(x,u"</"); put(x,x->top->tag.name); put(x,u">");
    }
    pop(x); x->pending=false;
    return x->error;
}
static u32 document(Xml *x,u32 standalone) {
    if (x->started || x->roots || x->prop[4]==1) return ACTION;
    if (standalone>2) return INVALID;
    x->started=true;
    if (!x->prop[3]) {
        put(x,u"<?xml version=\"1.0\" encoding=\"");
        put(x,x->cp==65001?u"utf-8":x->cp==1200?u"utf-16":u"utf-16BE");
        put(x,u"\"");
        if (standalone) put(x,standalone==1?u" standalone=\"yes\"":u" standalone=\"no\"");
        put(x,u"?>");
    }
    return x->error;
}

static u32 text_xml(Xml *x,const u16 *s,size_t n,bool raw) {
    if (!s && n) return INVALID;
    if (!raw && !x->top && x->prop[4]==2 && n) return ACTION;
    close_tag(x);
    if (x->top) x->top->mixed=true;
    if (raw) putn(x,s,n); else escaped(x,s,n,false);
    return x->error;
}
static u32 special(Xml *x,int type,const u16 *name,const u16 *s) {
    if (type==7 && !good_name(name)) return INVALID;
    if (!s) s=u"";
    if (!chars(s,wlen(s))) return 0xc00cee2bu;
    close_tag(x);
    if (type!=4) indent(x);
    else if (x->top) x->top->mixed=true;
    put(x,type==7?u"<?":type==4?u"<![CDATA[":u"<!--");
    if (type==7) { put(x,name); if (*s) put(x,u" "); }
    while (*s) {
        if (type==4 && begins(s,u"]]>")) { put(x,u"]]]]><![CDATA[>"); s+=3; continue; }
        putn(x,s,1);
        if ((type==8 && *s=='-' && (!s[1] || s[1]=='-')) ||
            (type==7 && *s=='?' && s[1]=='>')) put(x,u" ");
        s++;
    }
    put(x,type==7?u"?>":type==4?u"]]>":u"-->");
    return x->error;
}
static u32 copy_attrs(Xml *x,Node *a) {
    for (;a;a=a->next) {
        u32 hr=attribute(x,a->prefix,a->local,NULL,a->value);
        if (hr) return hr;
    }
    return 0;
}
static u32 copy_node(Xml *x,Xml *r) {
    Node *n=selected(r);
    if (r->attr) return attribute(x,n->prefix,n->local,n->uri,n->value);
    switch (r->type) {
    case 0: return 0;
    case 1: {
        u32 hr=start(x,n->prefix,n->local,n->uri);
        if (hr) return hr;
        for (Node *a=n->next;a;a=a->next) {
            if ((eq(a->prefix,u"xmlns") && eq(lookup(x,a->local),a->value)) ||
                (eq(a->name,u"xmlns") && eq(lookup(x,NULL),a->value))) continue;
            hr=attribute(x,a->prefix,a->local,NULL,a->value);
            if (hr) return hr;
        }
        return r->empty?finish(x,false):0;
    }
    case 3: case 13: return text_xml(x,n->value,wlen(n->value),r->type==13);
    case 4: case 7: case 8: return special(x,r->type,n->name,n->value);
    case 15: return finish(x,true);
    case 17: return document(x,0);
    default: return INVALID;
    }
}
static u64 reader_vt(void);
static u32 write_op(Cpu *c,int op) {
    Xml *x=X;
    const u16 *s=W(1);
    if (!x->stream || x->ended) return ACTION;
    if (x->error) return x->error;
    switch (op) {
    case 6: case 20: case 21: {
        Xml *r=P(Xml,1);
        if (!r) return INVALID;
        if (r->vt!=reader_vt()) return unsupported(c,"external IXmlReader");
        if (op==6) return copy_attrs(x,r->attr?r->attr:current(r)->next);
        if (op==21 || r->attr) return copy_node(x,r);
        bool all=!r->type;
        u32 d=level(r);
        do {
            u32 hr=copy_node(x,r);
            if (hr) return hr;
            hr=advance(r);
            if (hr) return hr==1?0:hr;
        } while (all || level(r)>d || (level(r)==d && r->type==15));
        return 0;
    }
    case 7: return attribute(x,s,W(2),W(3),W(4));
    case 8: return special(x,4,NULL,s);
    case 9: case 29: {
        u32 v=(u16)U32(1);
        if (op==29) {
            u32 hi=(u16)U32(2);
            if (v<0xdc00 || v>0xdfff || hi<0xd800 || hi>0xdbff) return 0xc00cef0cu;
            v=65536+(hi-0xd800)*1024+v-0xdc00;
        }
        if (!valid(v)) return 0xc00cee2bu;
        char tmp[24]; u16 ref[24];
        snprintf(tmp,sizeof tmp,"&#x%X;",v);
        return text_xml(x,ref,a2w(tmp,-1,ref,24),true);
    }
    case 10: case 25: return text_xml(x,s,U32(2),op==25);
    case 11: return special(x,8,NULL,s);
    case 12:
        if (x->roots || !good_name(s) || (W(2) && !W(3))) return ACTION;
        indent(x); put(x,u"<!DOCTYPE "); put(x,s);
        if (W(2)) { put(x,u" PUBLIC \""); put(x,W(2)); put(x,u"\""); }
        if (W(3)) { put(x,W(2)?u" \"":u" SYSTEM \""); put(x,W(3)); put(x,u"\""); }
        if (W(4)) { put(x,u" ["); put(x,W(4)); put(x,u"]"); }
        put(x,u">"); break;
    case 13: case 27: {
        u32 hr=start(x,s,W(2),W(3));
        if (hr || op==27) return hr;
        if (W(4) && (hr=text_xml(x,W(4),wlen(W(4)),false))) return hr;
        return finish(x,false);
    }
    case 14:
        if (!x->roots && x->prop[4]==2) return ACTION;
        while (x->top) { u32 hr=finish(x,false); if (hr) return hr; }
        x->ended=true; break;
    case 15: case 17: return finish(x,op==17);
    case 16:
        if (!good_name(s)) return INVALID;
        close_tag(x); put(x,u"&"); put(x,s); put(x,u";");
        if (x->top) x->top->mixed=true;
        break;
    case 18: case 19:
        if (!s || !*s || (op==18 && !letter(*s))) return INVALID;
        for (const u16 *p=s;*p;p++) if (*p!=':' && !part(*p)) return INVALID;
        return text_xml(x,s,wlen(s),true);
    case 22: return special(x,7,s,W(2));
    case 23:
        if (!good_name(s)) return INVALID;
        if (!eq(W(2),NULL) && !eq(lookup(x,NULL),W(2))) {
            const u16 *p=NULL;
            for (Frame *f=x->top;f && !p;f=f->prev)
                for (Node *a=f->tag.next;a;a=a->next)
                    if (eq(a->prefix,u"xmlns") && eq(lookup(x,a->local),W(2))) { p=a->local; break; }
            if (!p) return 0xc00cef09u;
            close_tag(x); put(x,p); put(x,u":");
        }
        return text_xml(x,s,wlen(s),true);
    case 24: case 28: return text_xml(x,s,s?wlen(s):0,op==24);
    case 26: return document(x,U32(1));
    case 30:
        if (!s) return INVALID;
        for (const u16 *p=s;*p;p++) if (!space(*p)) return 0xc00cef01u;
        return text_xml(x,s,wlen(s),true);
    }
    return x->error;
}
#define XML_OPS(F) F(6) F(7) F(8) F(9) F(10) F(11) F(12) F(13) F(14) F(15) F(16) F(17) F(18) \
    F(19) F(20) F(21) F(22) F(23) F(24) F(25) F(26) F(27) F(28) F(29) F(30)
#define OP(i) METHOD(write_##i) { return write_op(c,i); }
XML_OPS(OP)
#define SLOT(i) write_##i,
static u64 reader_vt(void) {
    static const ApiFn methods[]={query,addref,release,attach,getprop,setprop,read_xml,node_type,
        first_attr,next_attr,find_attr,element,qname,uri,local,prefix,value,chunk,base,is_default,
        is_empty,line,column,count,depth,eof_xml};
    return com_vtable("IXmlReader",methods,26);
}
static u64 writer_vt(void) {
    static const ApiFn methods[]={query,addref,release,attach,getprop,setprop,XML_OPS(SLOT) flush_xml};
    return com_vtable("IXmlWriter",methods,32);
}
static u32 create(Cpu *c,bool writer) {
    if (!arg(c,1)) return POINTER;
    *P(Xml*,1)=NULL;
    if (!arg(c,0)) return INVALID;
    if (!guid_eq(P(Guid,0),ids+writer) && !guid_eq(P(Guid,0),&unknown)) return 0x80004002u;
    if (arg(c,2)) return unsupported(c,"IMalloc");
    Xml *x=calloc(1,sizeof *x);
    if (!x) return MEMORY;
    x->kind=writer; x->refs=1; x->vt=writer?writer_vt():reader_vt();
    if (writer) x->prop[2]=1,x->prop[4]=2;
    else x->prop[1]=2,x->prop[5]=4,x->prop[6]=256,x->prop[7]=10000000;
    *P(Xml*,1)=x; return 0;
}
METHOD(reader) { return create(c,false); }
METHOD(writer) { return create(c,true); }
const Api api_xml[]={
    {"xmllite","CreateXmlReader",reader,NULL},
    {"xmllite","CreateXmlWriter",writer,NULL},
    {"xmllite","CreateXmlReaderInputWithEncodingCodePage",in_cp,NULL},
    {"xmllite","CreateXmlReaderInputWithEncodingName",in_name,NULL},
    {"xmllite","CreateXmlWriterOutputWithEncodingCodePage",out_cp,NULL},
    {"xmllite","CreateXmlWriterOutputWithEncodingName",out_name,NULL},
    {0}
};
