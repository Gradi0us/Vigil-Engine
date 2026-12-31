// Win32 activation contexts, limited to local manifest metadata. No policy,
// DLL remapping, network access, change of token, elevated process or UI access.
// The immutable documents are parsed only on demand. Never pass a native
// pointer to a guest as a handle, including on WOW32.
#include "vendor/expat/expat.h"
extern const u8 *module_manifest(Module *, u64, bool, u32 *);
enum { ACT_LIMIT = 1 << 20, ACT_MAX_SETTINGS = 32, ACT_MAX_COMPAT = 32, ACT_MAX_DEPTH = 64 };
#define ACT_ASM "urn:schemas-microsoft-com:asm.v1|"
#define ACT_V2  "urn:schemas-microsoft-com:asm.v2|"
#define ACT_V3  "urn:schemas-microsoft-com:asm.v3|"
#define ACT_TRUST_TAG(tag) (!strcmp(name,ACT_V3 tag) || !strcmp(name,ACT_V2 tag))
#define ACT_OS  "urn:schemas-microsoft-com:compatibility.v1|"
#define ACT_SMI "http://schemas.microsoft.com/SMI/"
#define ACT_SMI_DEFAULT ACT_SMI "2005/WindowsSettings"
typedef struct {
    char ns[88], key[72], text[384];
    size_t len;
} ActSetting;
typedef struct {
    u8 guid[16];
    u32 type, reserved;
    u64 version;
} ActElement;
_Static_assert(sizeof(ActElement)==32,"ACTCTX compatibility element");
// Một assembly mà ngữ cảnh gồm có. Số 0 là chính manifest gốc; các số sau là assembly nó cần, đã tìm ra chỗ.
typedef struct {
    char *name, *version, *arch, *token, *lang; // NULL: không khai
    char *path, *dir;                           // manifest và thư mục chứa tệp; NULL: DLL tích hợp của engine
    char **files; u32 nfiles;
    bool optional;
} ActAsm;
typedef struct ActDoc {
    struct ActDoc *next;
    ActAsm *asms; u32 nasms; bool module;
    u32 id, refs, level, ui, nsettings, nelements;
    char *path;
    ActSetting *settings;
    ActElement *elements;
} ActDoc;
typedef struct {
    ActDoc *doc;
    XML_Parser xml;
    unsigned depth, nodes;
    bool optional;
    enum { AX_NONE, AX_ASSEMBLY, AX_TRUST, AX_SECURITY, AX_PRIVILEGES, AX_APP,
           AX_SETTINGS, AX_VALUE, AX_COMPAT, AX_OSAPP, AX_DEP, AX_DEPASM } tags[ACT_MAX_DEPTH];
} ActParse;

static void act_asm_free(ActAsm *a) {
    free(a->name); free(a->version); free(a->arch); free(a->token); free(a->lang); free(a->path); free(a->dir);
    for (u32 i=0;i<a->nfiles;i++) free(a->files[i]);
    free(a->files);
}
static ActAsm *act_asm_add(ActDoc *d) {
    if (d->nasms>=256) return NULL;
    ActAsm *v=realloc(d->asms,(d->nasms+1)*sizeof *v);
    if (!v) return NULL;
    d->asms=v; memset(v+d->nasms,0,sizeof *v);
    return v+d->nasms++;
}
static void act_free(ActDoc *d) {
    if (!d) return;
    for (u32 i=0;i<d->nasms;i++) act_asm_free(d->asms+i);
    free(d->asms);
    free(d->elements); free(d->settings); free(d->path); free(d);
}
static const char *act_attr(const char **attrs, const char *key) {
    for (; *attrs; attrs+=2) if (!strcmp(attrs[0],key)) return attrs[1];
    return "";
}
static char *act_dup(const char **attrs, const char *key) { const char *s=act_attr(attrs,key); return *s ? strdup(s) : NULL; }
static void act_identity(ActAsm *a, const char **attrs) {
    if (a->name) return; // khai hai lần: lấy lần đầu
    a->name=act_dup(attrs,"name"); a->version=act_dup(attrs,"version"); a->arch=act_dup(attrs,"processorArchitecture");
    a->token=act_dup(attrs,"publicKeyToken"); a->lang=act_dup(attrs,"language");
}
static bool act_guid(const char *s, u8 dest[16]) {
    static const u8 order[]={3,2,1,0,5,4,7,6,8,9,10,11,12,13,14,15};
    if (strlen(s)!=38 || s[0]!='{' || s[37]!='}') return false;
    for (unsigned i=0,j=1;i<16;i++) {
        if ((i==4 || i==6 || i==8 || i==10) && s[j++]!='-') return false;
        unsigned n=0;
        for (unsigned k=0;k<2;k++) {
            int v=tolower((unsigned char)s[j++]);
            if (v>='0' && v<='9') n=n*16+(unsigned)(v-'0');
            else if (v>='a' && v<='f') n=n*16+(unsigned)(v-'a'+10);
            else return false;
        }
        dest[order[i]]=(u8)n;
    }
    return true;
}
static void XMLCALL act_start(void *opaque, const char *name, const char **attrs) {
    ActParse *p=opaque;
    ActDoc *d=p->doc;
    if (p->depth>=ACT_MAX_DEPTH || ++p->nodes>8192) goto reject;
    unsigned depth=p->depth++;
    int parent=depth ? (int)p->tags[depth-1] : AX_NONE;
    p->tags[depth]=AX_NONE;
    if (!depth) {
        if (strcmp(name,ACT_ASM "assembly") || strcmp(act_attr(attrs,"manifestVersion"),"1.0")) goto reject;
        p->tags[0]=AX_ASSEMBLY;
        if (!act_asm_add(d)) goto reject;
    } else if (parent==AX_ASSEMBLY && !strcmp(name,ACT_ASM "assemblyIdentity")) act_identity(d->asms,attrs);
    else if (parent==AX_ASSEMBLY && !strcmp(name,ACT_ASM "file")) {
        ActAsm *a=d->asms; const char *file=act_attr(attrs,"name");
        if (*file && a->nfiles<1024) {
            char **v=realloc(a->files,(a->nfiles+1)*sizeof *v);
            if (!v || !(v[a->nfiles]=strdup(file))) { if (v) a->files=v; goto reject; }
            a->files=v; a->nfiles++;
        }
    } else if (parent==AX_ASSEMBLY && !strcmp(name,ACT_ASM "dependency")) { p->tags[depth]=AX_DEP; p->optional=!strcasecmp(act_attr(attrs,"optional"),"yes"); }
    else if (parent==AX_DEP && !strcmp(name,ACT_ASM "dependentAssembly")) p->tags[depth]=AX_DEPASM;
    else if (parent==AX_DEPASM && !strcmp(name,ACT_ASM "assemblyIdentity")) {
        ActAsm *a=act_asm_add(d);
        if (!a) goto reject;
        act_identity(a,attrs); a->optional=p->optional;
    } else if (parent==AX_ASSEMBLY && ACT_TRUST_TAG("trustInfo")) p->tags[depth]=AX_TRUST;
    else if (parent==AX_TRUST && ACT_TRUST_TAG("security")) p->tags[depth]=AX_SECURITY;
    else if (parent==AX_SECURITY && ACT_TRUST_TAG("requestedPrivileges")) p->tags[depth]=AX_PRIVILEGES;
    else if (parent==AX_PRIVILEGES && ACT_TRUST_TAG("requestedExecutionLevel")) {
        const char *level=act_attr(attrs,"level"), *ui=act_attr(attrs,"uiAccess");
        if (d->level) goto reject;
        if (!strcmp(level,"asInvoker")) d->level=1;
        else if (!strcmp(level,"highestAvailable")) d->level=2;
        else if (!strcmp(level,"requireAdministrator")) d->level=3;
        else goto reject;
        if (!strcasecmp(ui,"true")) d->ui=1;
        else if (*ui && strcasecmp(ui,"false")) goto reject;
    } else if (parent==AX_ASSEMBLY && !strcmp(name,ACT_OS "compatibility")) p->tags[depth]=AX_COMPAT;
    else if (parent==AX_COMPAT && !strcmp(name,ACT_OS "application")) p->tags[depth]=AX_OSAPP;
    else if (parent==AX_OSAPP && !strcmp(name,ACT_OS "supportedOS")) {
        ActElement e={.type=1};
        if (d->nelements>=ACT_MAX_COMPAT || !act_guid(act_attr(attrs,"Id"),e.guid)) goto reject;
        ActElement *v=realloc(d->elements,(d->nelements+1)*sizeof *v);
        if (!v) goto reject;
        d->elements=v;
        v[d->nelements++]=e;
    } else if (parent==AX_ASSEMBLY && !strcmp(name,ACT_V3 "application")) p->tags[depth]=AX_APP;
    else if (parent==AX_APP && !strcmp(name,ACT_V3 "windowsSettings")) p->tags[depth]=AX_SETTINGS;
    else if (parent==AX_SETTINGS && !strncmp(name,ACT_SMI,sizeof(ACT_SMI)-1)) {
        const char *sep=strchr(name,'|');
        if (!sep || d->nsettings>=ACT_MAX_SETTINGS) goto reject;
        ActSetting *v=realloc(d->settings,(d->nsettings+1)*sizeof *v);
        if (!v) goto reject;
        d->settings=v;
        ActSetting *s=v+d->nsettings++;
        memset(s,0,sizeof *s);
        size_t n=(size_t)(sep-name);
        if (n>=sizeof s->ns || strlen(sep+1)>=sizeof s->key) goto reject;
        memcpy(s->ns,name,n);
        strcpy(s->key,sep+1);
        p->tags[depth]=AX_VALUE;
    }
    return;
reject:
    XML_StopParser(p->xml,XML_FALSE);
}
static void XMLCALL act_text(void *opaque, const char *text, int len) {
    ActParse *p=opaque;
    if (!p->depth || p->tags[p->depth-1]!=AX_VALUE || len<=0) return;
    ActSetting *s=p->doc->settings+p->doc->nsettings-1;
    if ((size_t)len>=sizeof(s->text)-s->len) { XML_StopParser(p->xml,XML_FALSE); return; }
    memcpy(s->text+s->len,text,(size_t)len);
    s->len+=(size_t)len;
}
static void XMLCALL act_end(void *opaque, const char *name UNUSED) {
    ActParse *p=opaque;
    if (p->depth) --p->depth;
}
static void XMLCALL act_dtd(void *opaque,const char *a UNUSED,const char *b UNUSED,
        const char *c UNUSED,int subset UNUSED) {
    XML_StopParser(((ActParse *)opaque)->xml,XML_FALSE);
}
static ActDoc *act_parse(const u8 *bytes, size_t n, const char *path) {
    if (!bytes || !n || n>ACT_LIMIT || !path) return NULL;
    ActDoc *doc=calloc(1,sizeof *doc);
    if (!doc) return NULL;
    ActParse p={.doc=doc,.xml=XML_ParserCreateNS(NULL,'|')};
    if (!p.xml) { free(doc); return NULL; }
    XML_SetUserData(p.xml,&p);
    XML_SetElementHandler(p.xml,act_start,act_end);
    XML_SetCharacterDataHandler(p.xml,act_text);
    XML_SetStartDoctypeDeclHandler(p.xml,act_dtd);
    bool parsed=XML_Parse(p.xml,(const char *)bytes,(int)n,XML_TRUE)==XML_STATUS_OK;
    XML_ParserFree(p.xml);
    if (!parsed || !p.nodes || !(doc->path=strdup(path))) { act_free(doc); return NULL; }
    return doc;
}

// Ownership: the process keeps one reference to the default context. Each
// active frame and returned handle holds one reference on its document.
MUTEX(act_mu);
static ActDoc *act_docs;
static u32 act_default_id;
static u32 act_serial=0x120000;
static ActDoc *act_publish(ActDoc *doc) {
    if (!doc) return NULL;
    LOCK(act_mu);
    if (act_serial>=0x6fffffffu) { UNLOCK(act_mu); act_free(doc); return NULL; }
    doc->id=++act_serial;
    doc->refs=1;
    doc->next=act_docs;
    act_docs=doc;
    UNLOCK(act_mu);
    return doc;
}
static ActDoc *act_get(u64 h) {
    if (!h) return NULL;
    LOCK(act_mu);
    ActDoc *d=act_docs;
    while (d && d->id!=h) d=d->next;
    if (d && d->refs!=UINT32_MAX) ++d->refs;
    else d=NULL;
    UNLOCK(act_mu);
    return d;
}
static void act_release(u64 h) {
    if (!h) return;
    LOCK(act_mu);
    ActDoc **v=&act_docs;
    while (*v && (*v)->id!=h) v=&(*v)->next;
    ActDoc *d=*v;
    if (d && d->refs && --d->refs==0) *v=d->next;
    else d=NULL;
    UNLOCK(act_mu);
    act_free(d);
}
static Cpu *act_cpu(void) { static Cpu none; return self ? &self->cpu : &none; } // chỉ để ghi mã lỗi
static u32 act_read_file(const char *host, const char *win, ActDoc **doc);
static u32 act_read_pe(Cpu *c, const char *win, u64 resource, bool wide, u16 lang, ActDoc **doc);
static void act_dir_of(const char *path, char *out, size_t cap) { snprintf(out,cap,"%s",path); char *t=strrchr(out,'\\'); if (t) *t=0; }
// Assembly của Windows và của thư viện Visual C++: engine có sẵn DLL tương ứng
static bool act_system(const ActAsm *a) { return a->name && a->token && !strncasecmp(a->name,"Microsoft.",10); }
static bool act_controls6(const ActAsm *a) { return a->name && !strcasecmp(a->name,"Microsoft.Windows.Common-Controls") && a->version && a->version[0]=='6' && a->version[1]=='.'; }
static ActDoc *act_probe(Cpu *c, const ActAsm *a, const char *root) { // thứ tự tìm assembly riêng của Windows
    char path[PMAX], host[PMAX];
    static const char *const form[]={"%s\\%s.dll","%s\\%s.manifest","%s\\%s\\%s.dll","%s\\%s\\%s.manifest"};
    if (!a->name || strpbrk(a->name,"\\/:")) return NULL;
    for (int i=0;i<4;i++) {
        ActDoc *d=NULL;
        _Pragma("GCC diagnostic push") _Pragma("GCC diagnostic ignored \"-Wformat-nonliteral\"") _Pragma("GCC diagnostic ignored \"-Wformat-extra-args\"")
        int n=snprintf(path,sizeof path,form[i],root,a->name,a->name);
        _Pragma("GCC diagnostic pop")
        if (n<0 || (size_t)n>=sizeof path || !host_mode(c,path,host,true) || access(host,R_OK)) continue;
        if (!(i&1 ? act_read_file(host,path,&d) : act_read_pe(c,path,1,true,0,&d))) {
            const ActAsm *got=d->asms;
            if (got->name && !strcasecmp(got->name,a->name) && (!a->version || (got->version && !strcmp(got->version,a->version)))) return d;
        }
        act_free(d);
    }
    return NULL;
}
static bool act_resolve(Cpu *c, ActDoc *d, const char *root) { // mọi assembly cần thiết phải có, kể cả của assembly con
    if (!d->nasms) return true;
    if (!d->asms[0].path) { char dir[PMAX]; act_dir_of(d->path,dir,sizeof dir); d->asms[0].path=strdup(d->path); d->asms[0].dir=strdup(dir); }
    for (u32 i=1;i<d->nasms;i++) {
        ActDoc *sub=act_controls6(d->asms+i) ? NULL : act_probe(c,d->asms+i,root);
        if (!sub) {
            if (!act_system(d->asms+i)) {
                if (!d->asms[i].optional) return false;
                act_asm_free(d->asms+i); memmove(d->asms+i,d->asms+i+1,(--d->nasms-i)*sizeof *d->asms); i--;
            }
            continue;
        }
        char dir[PMAX]; act_dir_of(sub->path,dir,sizeof dir);
        ActAsm own=sub->asms[0]; memset(sub->asms,0,sizeof own);
        own.path=strdup(sub->path); own.dir=strdup(dir);
        act_asm_free(d->asms+i); d->asms[i]=own;
        for (u32 k=1;k<sub->nasms;k++) { // assembly con cần thêm: nối vào cuối nếu chưa có
            bool have=false;
            for (u32 j=1;j<d->nasms;j++) have|=sub->asms[k].name && d->asms[j].name && !strcasecmp(d->asms[j].name,sub->asms[k].name);
            ActAsm *a=have ? NULL : act_asm_add(d);
            if (a) { *a=sub->asms[k]; memset(sub->asms+k,0,sizeof *a); }
        }
        act_free(sub);
    }
    return true;
}
static void act_init_default(void) {
    u32 size=0;
    const u8 *xml=exe_manifest(&size);
    if (xml && main_module) {
        ActDoc *d=act_parse(xml,size,main_module->path);
        char dir[PMAX]; act_dir_of(main_module->path,dir,sizeof dir);
        if (d && !act_resolve(act_cpu(),d,dir)) log_api("manifest của EXE cần một assembly không có; vẫn chạy"); // Windows không cho chạy, ở đây cứ thử
        if ((d=act_publish(d))) act_default_id=d->id;
    } else if (main_module) { // không có trong EXE: tệp tên.exe.manifest đặt cạnh
        char win[PMAX], host[PMAX], dir[PMAX]; ActDoc *d=NULL;
        act_dir_of(main_module->path,dir,sizeof dir);
        if (snprintf(win,sizeof win,"%s.manifest",main_module->path)<(int)sizeof win && host_mode(act_cpu(),win,host,true) && !access(host,R_OK) && !act_read_file(host,win,&d)) {
            act_resolve(act_cpu(),d,dir);
            if ((d=act_publish(d))) act_default_id=d->id;
        }
    }
}
typedef struct ActFrame {
    struct ActFrame *prev;
    u32 id, cookie;
} ActFrame;
static pthread_key_t act_key;
static pthread_once_t act_key_once=PTHREAD_ONCE_INIT, act_default_once=PTHREAD_ONCE_INIT;
static bool act_have_key;
static _Atomic u32 act_next_cookie=1;
static void act_pop(void *p) {
    ActFrame *top=p;
    while (top) {
        ActFrame *previous=top->prev;
        act_release(top->id);
        free(top);
        top=previous;
    }
}
static void act_init_key(void) { act_have_key=!pthread_key_create(&act_key,act_pop); }
static ActFrame *act_top(void) {
    pthread_once(&act_key_once,act_init_key);
    return act_have_key ? pthread_getspecific(act_key) : NULL;
}
bool act_is_active(u64 h) {
    for (ActFrame *f=act_top();f;f=f->prev) if (f->id==h) return true;
    return false;
}
static ActDoc *act_lookup(u32 flags,u64 handle) {
    if (!main_module) return NULL; // chưa mở xong EXE
    if (flags==4) {
        ActFrame *f=act_top();
        // ActivateActCtx(NULL) masks an explicit stack entry, while normal
        // process metadata still applies to QUERY_ACTCTX_FLAG_USE_ACTIVE_ACTCTX.
        if (f && f->id) return act_get(f->id);
    } else if (handle && !flags) return act_get(handle);
    pthread_once(&act_default_once,act_init_default);
    return act_get(act_default_id);
}
static u32 act_read_file(const char *host, const char *win, ActDoc **doc) {
    int fd=open(host,O_RDONLY|O_CLOEXEC|O_NONBLOCK);
    if (fd<0) return path_err(host);
    u32 e=14001; // ERROR_SXS_CANT_GEN_ACTCTX
    struct stat st;
    if (!fstat(fd,&st) && S_ISREG(st.st_mode) && !st.st_size) e=1006; // ERROR_FILE_INVALID: không ánh xạ được tệp rỗng
    else if (!fstat(fd,&st) && S_ISREG(st.st_mode) && st.st_size>0 && st.st_size<=ACT_LIMIT) {
        size_t size=(size_t)st.st_size;
        u8 *buf=malloc(size);
        if (!buf) e=E_MEMORY;
        else {
            size_t off=0;
            while (off<size) {
                ssize_t k=read(fd,buf+off,size-off);
                if (k<0 && errno==EINTR) continue;
                if (k<=0) break;
                off+=(size_t)k;
            }
            if (off==size && (*doc=act_parse(buf,size,win))) e=0;
            free(buf);
        }
    }
    close(fd);
    return e;
}
// Query a separate EXE/DLL as data, without loading it into this process.
// A requested execution level is metadata and never grants any access.
static u32 act_read_pe(Cpu *c, const char *win, u64 resource, bool wide, u16 lang, ActDoc **doc) {
    char host[PMAX];
    if (!host_mode(c,win,host,true)) return E_NOPATH;
    PeDataRequest request={.type=24,.language=lang,.maximum=ACT_LIMIT};
    u16 *converted=NULL;
    if (!(resource>>16)) request.id=(u16)resource;
    else if (wide) request.name=(const u16 *)resource;
    else {
        const char *key=(const char *)resource;
        if (strnlen(key,65536)>=65536) return E_PARAM;
        converted=a2w_dup(key);
        if (!converted) return E_MEMORY;
        request.name=converted;
    }
    u8 *bytes=NULL;
    u32 size=0;
    int fd=open(host,O_RDONLY|O_CLOEXEC|O_NONBLOCK);
    u32 err=fd<0 ? path_err(host) : pe_read_data(fd,&request,&bytes,&size);
    if (fd>=0) close(fd);
    free(converted);
    if (!err && !(*doc=act_parse(bytes,size,win))) err=14001;
    free(bytes);
    return err;
}
AW(CreateActCtx) {
    typedef struct {
        u32 cb, flags;
        u64 source;
        u16 arch, language;
        u32 pad;
        u64 directory, resource, application, module;
    } Input;
    const Input *a=P(Input,0);
    if (!a || a->cb!=sizeof *a || (a->flags & ~255u)) return failv(c,E_PARAM,BAD_HANDLE);
    if (a->flags & (16|64)) return failv(c,E_NOTSUPPORTED,BAD_HANDLE);
    ActDoc *d=NULL;
    u32 e=0;
    char full[PMAX];
    if ((a->flags & 128) && !(a->flags & 8)) return failv(c,E_PARAM,BAD_HANDLE);
    if (a->flags & 8) {
        Module *m=NULL;
        if (!a->resource) return failv(c,E_PARAM,BAD_HANDLE);
        if (a->flags & 128) {
            u32 n=0, why=0; u16 *named=NULL; u64 id=a->resource;
            ModView *v=malloc(sizeof *v);
            if (!v || !ldr_view_at(a->module,v) || v->base!=a->module) { free(v); return failv(c,E_HANDLE,BAD_HANDLE); }
            if (!w && (id>>16)) id=(u64)(named=a2w_dup((const char *)id));
            const u8 *bytes=ldr_resource(a->module,24,id,(a->flags & 2) ? a->language : 0,&n,&why);
            free(named);
            if (bytes && !(d=act_parse(bytes,n,v->path))) why=14001;
            snprintf(full,sizeof full,"%s",v->path); free(v);
            if (!bytes || !d) return failv(c,why,BAD_HANDLE);
            goto parsed;
        } else {
            char path[PMAX];
            const char *source=(const char *)a->source;
            if (!source) return failv(c,E_PARAM,BAD_HANDLE);
            if (w) { if (w2a((const u16 *)a->source,-1,path,sizeof path)>=sizeof path) return failv(c,E_TOOLONG,BAD_HANDLE); source=path; }
            if (!path_full(source,full,sizeof full)) return failv(c,E_NOPATH,BAD_HANDLE);
            if (main_module && !cmpi(full,main_module->path)) m=main_module;
        }
        if (m) {
            u32 n=0;
            const u8 *bytes=module_manifest(m,a->resource,w,&n);
            if (!bytes) return failv(c,1814,BAD_HANDLE);
            d=act_parse(bytes,n,m->path);
            if (!d) e=14001;
        } else e=act_read_pe(c,full,a->resource,w,(a->flags & 2) ? a->language : 0,&d);
    } else {
        char path[PMAX], host[PMAX];
        const char *source=(const char *)a->source;
        if (!source) return failv(c,E_PARAM,BAD_HANDLE);
        if (w) { if (w2a((const u16 *)a->source,-1,path,sizeof path)>=sizeof path) return failv(c,E_TOOLONG,BAD_HANDLE); source=path; }
        if (!path_full(source,full,sizeof full) || !host_mode(c,full,host,true))
            return failv(c,E_NOPATH,BAD_HANDLE);
        e=act_read_file(host,full,&d);
    }
    if (e) return failv(c,e,BAD_HANDLE);
parsed:;
    char root[PMAX];
    if (a->flags & 4) { // lpAssemblyDirectory
        char given[PMAX];
        if (!a->directory) { act_free(d); return failv(c,E_PARAM,BAD_HANDLE); }
        if (w) w2a((const u16 *)a->directory,-1,given,sizeof given); else snprintf(given,sizeof given,"%s",(const char *)a->directory);
        given[sizeof given-1]=0;
        if (!path_full(given,root,sizeof root)) { act_free(d); return failv(c,E_NOPATH,BAD_HANDLE); }
        size_t n=strlen(root); if (n && root[n-1]=='\\') root[n-1]=0;
    } else act_dir_of(full,root,sizeof root);
    if (!act_resolve(c,d,root)) { act_free(d); return failv(c,14001,BAD_HANDLE); }
    d=act_publish(d);
    return d ? d->id : failv(c,E_MEMORY,BAD_HANDLE);
}
F(AddRefActCtx) { (void)act_get(arg(c,0)); return 0; }
F(ReleaseActCtx) { act_release(arg(c,0)); return 0; }
F(GetCurrentActCtx) {
    u64 *out=P(u64,0);
    if (!out) return fail(c,E_PARAM);
    ActFrame *f=act_top();
    ActDoc *d=f ? act_get(f->id) : NULL;
    *out=d ? d->id : 0;
    return 1;
}
F(ActivateActCtx) {
    if (!P(u64,1)) return fail(c,E_PARAM);
    u64 id=arg(c,0);
    ActFrame *prev=act_top();
    if (!act_have_key) return fail(c,E_MEMORY);
    if (id && !act_get(id)) return fail(c,E_HANDLE);
    ActFrame *f=malloc(sizeof *f);
    if (!f) { act_release(id); return fail(c,E_MEMORY); }
    f->id=(u32)id;
    f->prev=prev;
    do f->cookie=atomic_fetch_add_explicit(&act_next_cookie,1,memory_order_relaxed); while (!f->cookie);
    if (pthread_setspecific(act_key,f)) { act_release(id); free(f); return fail(c,E_MEMORY); }
    *P(u64,1)=f->cookie;
    return 1;
}
F(DeactivateActCtx) {
    u32 flags=U32(0);
    u64 cookie=arg(c,1);
    ActFrame *head=act_top(), *f=head;
    if (flags & ~1u || !cookie) return fail(c,E_PARAM);
    if (flags&1) while (f && f->cookie!=cookie) f=f->prev;
    if (!f || f->cookie!=cookie) return fail(c,E_PARAM);
    if (pthread_setspecific(act_key,f->prev)) return fail(c,E_MEMORY);
    f->prev=NULL;
    act_pop(head);
    return 1;
}

static void act_field(u8 *dest,u64 value) {
    if (WOW_ON) { u32 lo=(u32)value; memcpy(dest,&lo,4); }
    else memcpy(dest,&value,8);
}
static void act_ident_text(const ActAsm *a, char *o, size_t cap) { // tên, rồi thuộc tính theo thứ tự chữ cái
    const struct { const char *k,*v; } f[]={{"language",a->lang},{"processorArchitecture",a->arch},{"publicKeyToken",a->token},{"type","win32"},{"version",a->version}};
    size_t n=(size_t)snprintf(o,cap,"%s",a->name ? a->name : "");
    for (size_t i=0;i<sizeof f/sizeof *f && n<cap;i++) {
        const char *v=f[i].v;
        if (v && !strcmp(v,"*")) v=i==1 ? WOW_ON ? "x86" : "amd64" : NULL;
        if (v) n+=(size_t)snprintf(o+n,cap-n,",%s=\"%s\"",f[i].k,v);
    }
}
static ActDoc *act_of_module(Cpu *c, u64 base, const char *path) { // ngữ cảnh từ manifest số 2 của DLL, tạo ở lần hỏi đầu
    LOCK(act_mu);
    ActDoc *d=act_docs;
    while (d && (!d->module || strcasecmp(d->path,path))) d=d->next;
    if (d) ++d->refs;
    UNLOCK(act_mu);
    if (d) return d;
    u32 n=0, why=0; const u8 *b=ldr_resource(base,24,2,0,&n,&why);
    if (!b || !(d=act_parse(b,n,path))) return NULL;
    char dir[PMAX]; act_dir_of(path,dir,sizeof dir);
    if (!act_resolve(c,d,dir)) { act_free(d); return NULL; }
    d->module=true;
    return (d=act_publish(d)) ? act_get(d->id) : NULL;  // một lượt giữ ở lại, cho lần hỏi sau
}
F(QueryActCtxW) {
    const u32 flags=U32(0), selector=flags&0x7fffffffu, cls=U32(3);
    u64 h=arg(c,1), cap=arg(c,5);
    u8 *out=P(u8,4);
    u64 *used=P(u64,6);
    const bool wow=WOW_ON;
    if (used) *used=0;
    if ((flags>>31 && cls!=1) || (selector!=0 && selector!=4 && selector!=8 && selector!=16) ||
        (selector==4 && h) || (!out && cap)) return fail(c,E_PARAM);
    ActDoc *own=NULL;
    if (selector==8 || selector==16) {
        ModView *v=malloc(sizeof *v);
        bool ok=v && ldr_view_at(h,v) && (selector!=8 || v->base==h), exe=ok && v->exe;
        own=ok && !exe && !v->builtin ? act_of_module(c,v->base,v->path) : NULL;
        free(v);
        if (!ok) return fail(c,E_PARAM);
        if (!exe && !own) { // DLL không có manifest số 2: chạy trong ngữ cảnh của tiến trình
            if (cls!=1) return fail(c,E_PARAM);
            const size_t n=wow ? 8 : 16;
            if (used) *used=n;
            if (!out || cap<n) return fail(c,E_SMALLBUF);
            memset(out,0,n); return 1;
        }
    }
    ActDoc *d=own ? own : act_lookup(selector,h);
    if (!d && h && !selector) return fail(c,E_HANDLE);
    u32 e=0, id=d ? d->id : 0;
    size_t need=0, path_chars=0, dir_chars=0;
    size_t header=wow ? 48 : 64;
    const ActAsm *as=NULL; char ident[1024]; const char *as_text[4]={0}; size_t as_len[4]={0};
    switch (cls) {
    case 1: need=wow ? 8 : 16; break; // ActivationContextBasicInformation
    case 2:
        need=header;
        if (d) {
            const char *last=strrchr(d->path,'\\');
            path_chars=a2w(d->path,-1,NULL,0);
            dir_chars=last ? a2w(d->path,(i64)(last+1-d->path),NULL,0) : 0;
            need+=2*(path_chars+1+dir_chars+1);
        }
        break;
    case 3: { // AssemblyDetailedInformationInActivationContext: số thứ tự từ 1, 0 cũng là manifest gốc
        const u32 *at=P(u32,2);
        if (!d || !at || *at>d->nasms) { e=E_PARAM; break; }
        as=d->asms+(*at ? *at-1 : 0);
        act_ident_text(as,ident,sizeof ident);
        as_text[0]=ident; as_text[1]=as->path; as_text[3]=as->dir ? strrchr(as->dir,'\\') : NULL;
        if (as_text[3]) as_text[3]++;
        need=wow ? 88 : 104;
        for (int i=0;i<4;i++) if (as_text[i]) { as_len[i]=a2w(as_text[i],-1,NULL,0); need+=2*(as_len[i]+1); }
        break;
    }
    case 5: need=3*sizeof(u32); break; // requested level, not token elevation
    case 6: need=d ? 8+sizeof(ActElement)*d->nelements : 0; break;
    default: e=E_PARAM; break;
    }
    if (used) *used=need;
    if (!e && need && (!out || cap<need)) e=E_SMALLBUF;
    if (!e && need) {
        memset(out,0,need);
        if (cls==1) {
            act_field(out,id);
            if (!(flags>>31)) id=0; // the caller receives our reference
        } else if (d && cls==2) {
            u32 lengths[9]={0,1,d->nasms,2,(u32)path_chars,1,0,2,(u32)dir_chars};
            memcpy(out,lengths,sizeof lengths);
            u8 *path=out+header, *dir=path+2*(path_chars+1);
            a2w(d->path,-1,(u16 *)path,path_chars+1);
            memcpy(dir,path,dir_chars*2);
            act_field(out+(wow ? 36 : 40),(u64)path);
            act_field(out+(wow ? 44 : 56),(u64)dir);
        } else if (as) { // số tệp luôn là 0: Windows cũng trả vậy cho assembly khai bằng <file>
            u32 v[16]={0,2*(u32)as_len[0],as_len[1] ? 2 : 1,2*(u32)as_len[1]};
            sscanf(as->version ? as->version : "0","%u.%u",v+11,v+12);
            v[8]=1; v[15]=2*(u32)as_len[3];
            memcpy(out,v,64);
            u8 *put=out+(wow ? 88 : 104);
            for (int i=0;i<4;i++) if (as_text[i]) { a2w(as_text[i],-1,(u16 *)put,as_len[i]+1); act_field(out+64+i*(wow ? 4 : 8),(u64)put); put+=2*(as_len[i]+1); }
        } else if (d && cls==5) {
            u32 info[3]={0,d->level,d->ui};
            memcpy(out,info,sizeof info);
        } else if (d && cls==6) {
            memcpy(out,&d->nelements,4);
            if (d->nelements) memcpy(out+8,d->elements,need-8);
        }
    }
    act_release(id);
    return e ? fail(c,e) : 1;
}

// ---- tra tên trong ngữ cảnh: bộ nạp, FindActCtxSectionString ----
static bool act_file_in(const ActDoc *d, const char *file, char *out, size_t cap) {
    for (u32 i=0;d && i<d->nasms;i++) for (u32 k=0;d->asms[i].dir && k<d->asms[i].nfiles;k++)
        if (!strcasecmp(d->asms[i].files[k],file)) return snprintf(out,cap,"%s\\%s",d->asms[i].dir,file)<(int)cap;
    return false;
}
static bool act_has6(const ActDoc *d) { for (u32 i=1;d && i<d->nasms;i++) if (act_controls6(d->asms+i)) return true; return false; }
bool act_controls_v6(void);
bool act_controls_v6(void) { // ngữ cảnh đang có hiệu lực dùng comctl32 bản 6?
    ActDoc *d=act_lookup(4,0); bool v6=act_has6(d);
    if (d) act_release(d->id);
    return v6;
}
bool act_dll_path(const char *file, char *out, size_t cap);
bool act_dll_path(const char *file, char *out, size_t cap) { // DLL thuộc một assembly riêng: đường dẫn đầy đủ
    ActDoc *d=act_lookup(4,0); bool ok=act_file_in(d,file,out,cap);
    if (d) act_release(d->id);
    return ok;
}
// Luồng mới thừa hưởng ngữ cảnh đang có hiệu lực của luồng tạo ra nó
u32 act_inherit(void);
u32 act_inherit(void) { ActFrame *f=act_top(); ActDoc *d=f && f->id ? act_get(f->id) : NULL; return d ? d->id : 0; }
void act_adopt(u32 id);
void act_adopt(u32 id) {
    if (!id) return;
    act_top();
    ActFrame *f=act_have_key ? calloc(1,sizeof *f) : NULL;
    if (!f) { act_release(id); return; }
    f->id=id; f->cookie=atomic_fetch_add_explicit(&act_next_cookie,1,memory_order_relaxed);
    if (pthread_setspecific(act_key,f)) { free(f); act_release(id); }
}
// Manifest số 2 của một DLL có hiệu lực trong lúc nối bảng nhập của chính nó
bool act_enter_module(u64 base, const char *path);
bool act_enter_module(u64 base, const char *path) {
    u32 n=0, why=0;
    const u8 *b=main_module ? ldr_resource(base,24,2,0,&n,&why) : NULL;
    ActDoc *d=b ? act_parse(b,n,path) : NULL;
    if (!d) return false;
    char dir[PMAX]; act_dir_of(path,dir,sizeof dir);
    if (d->nasms<2 || !act_resolve(act_cpu(),d,dir)) { act_free(d); return false; }
    if (!(d=act_publish(d))) return false;
    ActFrame *prev=act_top(), *f=act_have_key ? calloc(1,sizeof *f) : NULL;
    if (!f) { act_release(d->id); return false; }
    f->id=d->id; f->prev=prev; f->cookie=~0u;
    if (pthread_setspecific(act_key,f)) { free(f); act_release(d->id); return false; }
    return true;
}
void act_leave_module(void);
void act_leave_module(void) { ActFrame *f=act_top(); if (!f) return; pthread_setspecific(act_key,f->prev); f->prev=NULL; act_pop(f); }

enum { ACT_SECTION_DLL=2, ACT_SECTION_CLASS=3 };
static u64 act_find(Cpu *c, bool w) {
    static const char *const classes[]={"Button","ComboBox","ComboLBox","Edit","ListBox","ScrollBar","Static","ComboBoxEx32","SysAnimate32","SysDateTimePick32","SysHeader32","SysIPAddress32","SysLink","SysListView32","SysMonthCal32","SysPager","SysTabControl32","SysTreeView32",
        "NativeFontCtl","ReBarWindow32","ToolbarWindow32","msctls_hotkey32","msctls_progress32","msctls_statusbar32","msctls_trackbar32","msctls_updown32","tooltips_class32"};
    static const u32 dll_data[5]={20,2,0,0,0}; // ACTIVATION_CONTEXT_DATA_DLL_REDIRECTION, đường dẫn suy ra từ assembly
    static struct { u32 h[6]; u16 text[64]; } class_data[sizeof classes/sizeof *classes];
    const u32 flags=U32(0), section=U32(2); u8 *o=P(u8,4);
    if ((flags & ~1u) || arg(c,1) || !arg(c,3) || !o) return fail(c,E_PARAM);
    if (*(u32 *)(void *)o<(WOW_ON ? 40u : 64u)) return fail(c,E_PARAM);
    char name[300]; if (w) w2a(P(u16,3),-1,name,sizeof name); else snprintf(name,sizeof name,"%s",P(char,3));
    name[sizeof name-1]=0;
    ActDoc *d=act_lookup(4,0); const void *data=NULL; u32 bytes=0; char path[PMAX];
    if (section==ACT_SECTION_DLL) {
        // comctl32 5.82 nằm trong ngữ cảnh mặc định của hệ thống, nên tên này lúc nào cũng tra được
        if (act_file_in(d,name,path,sizeof path) || !strcasecmp(name,"comctl32.dll")) data=dll_data, bytes=sizeof dll_data;
    } else if (section==ACT_SECTION_CLASS) {
        if (act_has6(d)) for (size_t i=0;i<sizeof classes/sizeof *classes;i++) if (!strcasecmp(classes[i],name)) {
            char full[64]; snprintf(full,sizeof full,"6.0.%u.1!%s",WIN_BUILD,classes[i]);
            const u32 a=(u32)strlen(full)*2, b=24; // ACTIVATION_CONTEXT_DATA_WINDOW_CLASS_REDIRECTION
            if (!class_data[i].h[0]) { a2w(full,-1,class_data[i].text,40); a2w("comctl32.dll",-1,class_data[i].text+a/2+1,20); memcpy(class_data[i].h+1,(u32[]){0,a,24,b,24+a+2},20); class_data[i].h[0]=24; }
            data=class_data+i; bytes=24+a+2+b+2;
        }
    } else { if (d) act_release(d->id); return fail(c,14007); }
    const u32 cb=*(u32 *)(void *)o; const u32 id=d ? d->id : 0;
    if (!data) { if (d) act_release(id); return fail(c,14007); }
    memset(o+4,0,(cb<72 ? cb : 72)-4); *(u32 *)(void *)(o+4)=1; *(u64 *)(void *)(o+8)=(u64)data; *(u32 *)(void *)(o+16)=bytes; // bố cục x64; tiến trình 32 bit do lớp đổi struct lo
    if (flags & 1) *(u64 *)(void *)(o+56)=id;
    if (cb>=68) *(u32 *)(void *)(o+64)=1;
    if (d && !(flags & 1)) act_release(id);
    return 1;
}
F(FindActCtxSectionStringA) { return act_find(c,false); }
F(FindActCtxSectionStringW) { return act_find(c,true); }
u64 act_query_setting(Cpu *c) {
    const u64 handle=arg(c,1);
    u64 *used=P(u64,6);
    u16 *buf=P(u16,4);
    const u64 cap=arg(c,5);
    char key[72], ns[88]=ACT_SMI_DEFAULT;
    if (used) *used=0;
    if (U32(0) || !arg(c,3) || (!buf && cap)) return fail(c,E_PARAM);
    if (w2a(P(u16,3),-1,key,sizeof key)>=sizeof key ||
        (arg(c,2) && w2a(P(u16,2),-1,ns,sizeof ns)>=sizeof ns)) return fail(c,14007);
    ActDoc *d=act_lookup(0,handle);
    if (!d) return fail(c,handle ? E_HANDLE : 14007);
    u32 e=14007;
    for (u32 i=0;i<d->nsettings;i++) {
        ActSetting *s=d->settings+i;
        if (strcmp(ns,s->ns) || strcmp(key,s->key)) continue;
        const size_t n=a2w(s->text,-1,NULL,0)+1;
        if (used) *used=n;
        e=E_SMALLBUF;
        if (buf && cap>=n) { a2w(s->text,-1,buf,n); e=0; }
        break;
    }
    act_release(d->id);
    return e ? fail(c,e) : 1;
}
#undef ACT_ASM
#undef ACT_TRUST_TAG
#undef ACT_V2
#undef ACT_V3
#undef ACT_OS
#undef ACT_SMI
#undef ACT_SMI_DEFAULT
