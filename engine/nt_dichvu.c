// Trình quản lý dịch vụ cục bộ. Registry giữ cấu hình, tệp chung chỉ giữ phiên chạy.
#define _GNU_SOURCE
#include "nt_driver.h"
#include "../pc/svc/svc.h"
#include <linux/futex.h>
#include <sys/syscall.h>
#include "toi_uu.h"
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#ifndef F_OFD_SETLK
#define F_OFD_GETLK 36
#define F_OFD_SETLK 37
#endif

extern void svc_write(const char *, const char *, u32, const void *, u32);
extern char *svc_names(void);
extern bool thread_start_host(void (*)(void *), void *);

#define F(n) u64 f_##n(Cpu *c)
#define AW(n) static u64 do_##n(Cpu *, bool); \
    F(n##A) { return do_##n(c, false); } F(n##W) { return do_##n(c, true); } \
    static u64 do_##n(Cpu *c, bool w)
#define EACH(p,list) for (char *p = (list); p && *p; p += strlen(p) + 1)
#define AUTO(fn) __attribute__((cleanup(fn)))
static void release(void *p) { void *v; memcpy(&v,p,sizeof v); free(v); }
#define STRING(x,v) char *x AUTO(release) = (v)
static u64 fail(Cpu *c, u32 e) { set_err(c, e); return 0; }
static u32 unsupported(const char *what, u32 e) { log_api("dịch vụ: chưa hỗ trợ %s (%u)", what, e); return e; }
static i64 now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (i64)t.tv_sec * 1000 + t.tv_nsec / 1000000; }
// Bộ đếm dùng chung ngăn mất sự kiện giữa nhả khóa và FUTEX_WAIT.
static _Atomic u32 *epoch;
static void changed(void) {
    atomic_fetch_add(epoch,1);
    syscall(SYS_futex,epoch,FUTEX_WAKE,INT_MAX,NULL,NULL,0);
}
static void wait_change(u32 before, i64 until) {
    i64 ms=until-now();
    if (ms<=0) return;
    struct timespec t={ms/1000,(ms%1000)*1000000};
    syscall(SYS_futex,epoch,FUTEX_WAIT,before,&t,NULL,0);
}

// Chữ nội bộ UTF-8, danh sách giữ cả hai số 0 cuối.
static char *text(const void *p, bool w, bool multi) {
    if (!p) return NULL;
    size_t n = 0;
    if (w) {
        const u16 *s = p;
        while (n<32768 && s[n]) {
            while (n<32768 && s[n]) n++;
            if (!multi) break;
            n++;
        }
        if (n>=32768) return NULL;
        size_t len = w2a(s, n, NULL, 0);
        char *out = calloc(len + 2, 1);
        if (out) w2a(s, n, out, len + 1);
        return out;
    }
    const char *s = p;
    while (n<131072 && s[n]) {
        n+=strnlen(s+n,131072-n);
        if (!multi) break;
        n++;
    }
    if (n>=131072) return NULL;
    char *out = calloc(n + 2, 1);
    if (out) memcpy(out, s, n);
    return out;
}
static u32 encode(void *dst, const char *s, bool w, bool multi) {
    size_t n = strlen(s);
    if (multi) {
        n = 0;
        EACH(p, (char *)s) n += strlen(p) + 1;
    }
    if (multi && !n) n=1;
    size_t len = w ? a2w(s, n, NULL, 0) : n;
    if (dst) {
        if (w) a2w(s, n, dst, len + 1);
        else memcpy(dst, s, n + 1);
    }
    return (len + 1) * (w ? 2 : 1);
}
enum { AUDIO, INSTALLER, CERTS, EVENTS, PNP_LOCAL, WMI_LOCAL, DNS_LOCAL, NSI_LOCAL, BACKENDS, IDLE_MS=30000 };
static const char *const backend_names[BACKENDS]={"AudioSrv","msiserver","CryptSvc","EventLog","PlugPlay","Winmgmt","Dnscache","nsi"};
static _Atomic i64 *active_until;
#ifdef VIGIL_SVC_BACKENDS
extern const Api api_snd[],api_net[];
extern Api api_nhan2[] __attribute__((weak));
static pthread_once_t backend_once=PTHREAD_ONCE_INIT;
static bool available[BACKENDS];
extern int vigil_wmi_linked(void) __attribute__((weak));
static void detect_backends(void) {
    available[WMI_LOCAL]=vigil_wmi_linked && vigil_wmi_linked();
    const Api *tables[]={api_snd,api_nhan2,api_net,api_core,api_nhan2,NULL,api_net,api_net};
    const char *functions[]={"waveOutOpen","MsiInstallProductW","CertOpenStore","ReportEventW","SetupDiGetClassDevsW",NULL,"DnsQuery_W","GetAdaptersAddresses"};
    for (int i=0;i<BACKENDS;i++) {
        for (const Api *a=tables[i];a && a->name;a++) if (a->fn && !strcmp(a->name,functions[i])) {
            available[i]=true;
            break;
        }
    }
}
#endif
static int backend(const char *name) {
#ifdef VIGIL_SVC_BACKENDS
    for (int i=0;i<BACKENDS;i++) if (!svc_compare(name,backend_names[i])) {
        pthread_once(&backend_once,detect_backends);
        if (!available[i]) return -1;
        // Tôn trọng dịch vụ EXE đã cài trước khi có backend nội bộ.
        u32 *type AUTO(release)=svc_read(name,"Type",4,NULL);
        return type ? -1 : i;
    }
#else
    (void)name;
#endif
    return -1;
}
static char *all_names(void) {
    char *names=svc_names();
    if (!names) return NULL;
    size_t size=1;
    EACH(n,names) size+=strlen(n)+1;
    for (int i=0;i<BACKENDS;i++) {
        const char *key=backend_names[i];
        if (backend(key)<0) continue;
        bool found=false;
        EACH(n,names) if (!svc_compare(n,key)) { found=true; break; }
        if (found) continue;
        size_t len=strlen(key)+1;
        char *more=realloc(names,size+len);
        if (!more) { free(names); return NULL; }
        names=more;
        memcpy(names+size-1,key,len);
        size+=len;
        names[size-1]=0;
    }
    return names;
}
static u32 number(const char *name, const char *field) {
    if (backend(name)>=0) {
        if (!strcmp(field,"Type")) return 32;
        if (!strcmp(field,"Start")) return 3;
        if (!strcmp(field,"ErrorControl")) return 1;
        return 0;
    }
    u32 size = 0, *p = svc_read(name, field, 4, &size);
    u32 n = p && size == 4 ? *p : 0;
    free(p);
    return n;
}
static void putnum(const char *name, const char *field, u32 n) { svc_write(name, field, 4, &n, 4); }
static char *readstr(const char *name, const char *field, const char *fallback) {
    bool multi = !strcmp(field, "DependOnService") || !strcmp(field, "RequiredPrivileges");
    if (backend(name)>=0) return multi ? calloc(2,1) : strdup(fallback);
    void *v = svc_read(name, field, multi ? 7 : 1, NULL);
    char *s = text(v, true, multi);
    free(v);
    if (!s || !*s) { free(s); return multi ? calloc(2,1) : strdup(fallback); }
    return s;
}
static void putstr(const char *name, const char *field, const char *s) {
    if (!s) return;
    bool multi = !strcmp(field, "DependOnService");
    u32 size = encode(NULL, s, true, multi);
    void *p = malloc(size);
    if (!p) return;
    encode(p, s, true, multi);
    svc_write(name, field, multi ? 7 : !strcmp(field, "ImagePath") ? 2 : 1, p, size);
    free(p);
}

enum { STOPPED=1, STARTING, STOPPING, RUNNING, RESUMING, PAUSING, PAUSED, SLOTS=256 };
enum { CONNECT=1, CREATE_SERVICE=2, ENUM_SERVICES=4,
       QUERY_CONFIG=1, CHANGE_CONFIG=2, QUERY_STATUS=4, ENUM_DEPENDENTS=8,
       START=16, STOP=32, PAUSE_CONTINUE=64, INTERROGATE=128, USER_CONTROL=256, DELETE_SERVICE=0x10000 };
typedef struct { u32 type, state, accepted, error, specific, checkpoint, hint, pid, flags; } Status;
typedef struct {
    char name[1025], args[8192];
    Status status;
    u32 deleted, argc, command, serial, ack, result;
    u16 attached, automatic;
    u64 inode;
    i64 failed_at;
    u32 failures,reported;
} Slot;
static Slot *slots;
extern const char *vg_rpc_session(void);
static const char *directory;
static char filename[PATH_MAX];
static pthread_once_t once = PTHREAD_ONCE_INIT;
static pthread_once_t trigger_once=PTHREAD_ONCE_INIT;
static void init_triggers(void);
static bool lock_byte(int fd, int type, int index) {
    struct flock l = { .l_type = type, .l_start = index, .l_len = 1 };
    return fcntl(fd, F_OFD_SETLK, &l) == 0;
}
static void init(void) {
    struct stat st;
    directory = vg_rpc_session();
    if (!directory || lstat(directory, &st) || !S_ISDIR(st.st_mode) || st.st_uid != getuid()) return;
    snprintf(filename, sizeof filename, "%s/services-v3", directory);
    int fd = open(filename, O_RDWR|O_CREAT|O_NOFOLLOW|O_CLOEXEC, 0600);
    if (fd < 0) return;
    size_t size = SLOTS * sizeof(Slot) + 8 + BACKENDS*sizeof *active_until;
    if (!ftruncate(fd, size)) {
        void *p = mmap(NULL, size, PROT_READ|PROT_WRITE, MAP_SHARED, fd, 0);
        if (p != MAP_FAILED) {
            slots = p;
            epoch=(_Atomic u32 *)(slots+SLOTS);
            active_until=(_Atomic i64 *)((u8 *)epoch+8);
        }
    }
    close(fd);
}
static bool lock_until(int fd,i64 until) {
    i64 limit=now()+5000;
    if (until>limit) until=limit;
    for (i64 delay=1;;) {
        if (lock_byte(fd,F_WRLCK,0)) return true;
        if (errno!=EAGAIN && errno!=EACCES && errno!=EINTR) break;
        i64 left=until-now();
        if (left<=0) break;
        nanosleep(&(struct timespec){0,(left<delay ? left : delay)*1000000},NULL);
        if (delay<64) delay*=2;
        if (now()>=until) break;
    }
    return false;
}
static int enter(i64 until) {
    pthread_once(&once, init);
    if (!slots) return -1;
    int fd = open(filename, O_RDWR|O_NOFOLLOW|O_CLOEXEC);
    if (fd < 0) return -1;
    if (lock_until(fd,until)) return fd;
    close(fd);
    return -1;
}
static void leave(int *fd) { if (*fd >= 0) close(*fd); *fd = -1; }
#define GUARD int guard AUTO(leave) = enter(now()+5000); if (guard < 0) return fail(c,1055)
#ifdef VIGIL_SVC_BACKENDS
// Ghi sau khi ReportEvent đã kiểm nguồn. Mỗi bản ghi có một dòng, tối đa 1 KiB.
static bool journal(Cpu *c,bool wide) {
    char path[PATH_MAX],line[1024];
    snprintf(path,sizeof path,"%s/eventlog.txt",directory);
    int fd AUTO(leave)=open(path,O_WRONLY|O_CREAT|O_APPEND|O_NOFOLLOW|O_CLOEXEC|O_NONBLOCK,0600);
    struct stat st;
    if (fd<0 || !lock_until(fd,now()+5000)) return false;
    if (fstat(fd,&st) || !S_ISREG(st.st_mode) ||
        st.st_uid!=getuid() || st.st_nlink!=1) return false;
    int len=snprintf(line,sizeof line,"%lld %u %u %u %u %u ",(long long)time(NULL),
                     (unsigned)getpid(),U32(1),U32(2),U32(3),U32(6));
    if ((u16)U32(5) && arg(c,7) && *P(u64,7)) {
        STRING(msg,text((void *)*P(u64,7),wide,false));
        if (msg) for (size_t i=0;msg[i] && len<(int)sizeof line-1;i++)
            line[len++]=(unsigned char)msg[i]<32 ? ' ' : msg[i];
    }
    line[len++]='\n';
    if (st.st_size+len>1024*1024 && ftruncate(fd,0)) return false;
    return write(fd,line,len)==len;
}
// Chỉ gắn khi pe.c đã tìm thấy hàm thật. Giữ nguyên kết quả và LastError của backend.
static void touch_backend(int id) {
    pthread_once(&once,init);
    if (!slots) return;
    i64 at=now();
    if (atomic_exchange(active_until+id,at+IDLE_MS)<=at) changed();
}
void svc_wmi_activity(void);
void svc_wmi_activity(void) { touch_backend(WMI_LOCAL); }
#define SERVICE_APIS(X) \
    X("dnsapi",DnsQuery_A,DNS_LOCAL) X("dnsapi",DnsQuery_W,DNS_LOCAL) X("dnsapi",DnsFlushResolverCache,DNS_LOCAL) \
    X("iphlpapi",GetAdaptersAddresses,NSI_LOCAL) X("iphlpapi",GetIfTable,NSI_LOCAL) \
    X("setupapi",SetupDiGetClassDevsA,PNP_LOCAL) X("setupapi",SetupDiGetClassDevsW,PNP_LOCAL) \
    X("winmm",waveOutOpen,AUDIO) X("winmm",waveOutWrite,AUDIO) \
    X("winmm",waveInOpen,AUDIO) X("dsound",DirectSoundCreate,AUDIO) \
    X("dsound",DirectSoundCreate8,AUDIO) \
    X("msi",MsiOpenDatabaseA,INSTALLER) X("msi",MsiOpenDatabaseW,INSTALLER) \
    X("msi",MsiOpenPackageA,INSTALLER) X("msi",MsiOpenPackageW,INSTALLER) \
    X("msi",MsiInstallProductA,INSTALLER) X("msi",MsiInstallProductW,INSTALLER) \
    X("msi",MsiQueryProductStateA,INSTALLER) X("msi",MsiQueryProductStateW,INSTALLER) \
    X("crypt32",CertOpenStore,CERTS) X("crypt32",CertCreateCertificateContext,CERTS) \
    X("crypt32",CryptStringToBinaryA,CERTS) X("crypt32",CryptStringToBinaryW,CERTS) \
    X("advapi32",ReportEventA,EVENTS) X("advapi32",ReportEventW,EVENTS)
#define BIND(lib,n,id) \
    static _Atomic(ApiFn) real_##n; \
    static u64 call_##n(Cpu *c) { \
        if (id!=EVENTS && id!=PNP_LOCAL) touch_backend(id); \
        u64 result=atomic_load(&real_##n)(c); \
        if (id==EVENTS && result) { \
            pthread_once(&once,init); \
            if (!slots || !journal(c,#n[sizeof(#n)-2]=='W')) return fail(c,29); \
        } \
        if (id==PNP_LOCAL ? (result && result!=~0ull) : (id!=EVENTS || result)) touch_backend(id); \
        return result; \
    }
SERVICE_APIS(BIND)
#undef BIND
static _Atomic(ApiFn) real_register;
static u64 register_provider(Cpu *c) {
    u64 rc=atomic_load(&real_register)(c);
    if (!rc) pthread_once(&trigger_once,init_triggers);
    return rc;
}
extern u64 native_stub(const char *,const char *,ApiFn);
u64 svc_native_stub(const char *dll,const char *name,ApiFn fn) {
    static __thread const char *plain; if (dll && dll == plain) return native_stub(dll,name,fn); // cùng con trỏ với lần trước và lần đó không có gì để thay
    if (fn && dll && name && (!strcmp(dll,"setupapi") || !strcmp(dll,"winmm") || !strcmp(dll,"dsound") ||
        !strcmp(dll,"dnsapi") || !strcmp(dll,"iphlpapi") || !strcmp(dll,"msi") || !strcmp(dll,"crypt32") || !strcmp(dll,"advapi32"))) {
        if (!strcmp(name,"EventRegister") && !strcmp(dll,"advapi32")) {
            atomic_store(&real_register,fn);
            return native_stub(dll,name,register_provider);
        }
#define BIND(lib,n,id) if (!strcmp(name,#n) && !strcmp(dll,lib)) { \
        atomic_store(&real_##n,fn); return native_stub(dll,name,call_##n); }
        SERVICE_APIS(BIND)
#undef BIND
    } else if (fn && dll && name) plain = dll;
    return native_stub(dll,name,fn);
}
#undef SERVICE_APIS
#endif
static u64 process_inode(u32 pid) {
    char path[PATH_MAX];
    snprintf(path, sizeof path, "%s/p/%u", directory, pid);
    int fd = open(path, O_RDONLY|O_CLOEXEC);
    if (fd < 0) return 0;
    struct stat st;
    struct flock l = { .l_type = F_WRLCK, .l_len = 1 };
    u64 ino = !fcntl(fd, F_OFD_GETLK, &l) && l.l_type != F_UNLCK && !fstat(fd, &st) ? st.st_ino : 0;
    close(fd);
    return ino;
}
static void stopped(Slot *s, u32 error) {
    s->status = (Status){ .type=s->status.type, .state=STOPPED, .error=error };
    s->command = s->attached = 0;
    changed();
}
static Status internal_status(int i) {
    bool running=atomic_load(active_until+i)>now();
    return (Status){.type=32,.state=running ? RUNNING : STOPPED,.accepted=running ? 1 : 0};
}
static void refresh(Slot *s) {
    int i=backend(s->name);
    if (i>=0) { s->status=internal_status(i); return; }
    if (s->status.pid && (!s->inode || process_inode(s->status.pid) != s->inode)) stopped(s,1067);
}
// Mỗi handle giữ khóa đọc riêng. Hệ điều hành tự nhả cả khi tiến trình chết ngang.
static bool reap(Slot *s, int fd) {
    refresh(s);
    int index = 1 + (int)(s - slots);
    if (s->status.pid || !lock_byte(fd, F_WRLCK, index)) return false;
    if (s->deleted) svc_write(s->name, NULL, 0, NULL, 0);
    memset(s, 0, sizeof *s);
    lock_byte(fd, F_UNLCK, index);
    return true;
}
static Slot *lookup(const char *name, int fd, bool create) {
    Slot *empty = NULL;
    for (Slot *s = slots; s < slots + SLOTS; s++) {
        if (!*s->name) { if (!empty) empty = s; continue; }
        if (!svc_compare(s->name, name)) {
            refresh(s);
            if (!s->deleted || !reap(s, fd)) return s;
            empty = s;
        }
    }
    if (!create || strlen(name) >= sizeof slots->name) return NULL;
    if (!empty) for (Slot *s = slots; s < slots + SLOTS; s++) if (reap(s, fd)) { empty = s; break; }
    if (!empty) return NULL;
    strcpy(empty->name, name);
    empty->status.type = number(name,"Type");
    stopped(empty,0);
    if (backend(name)>=0) refresh(empty);
    return empty;
}
static Status shown(Status s) { if (s.type & 3) s.pid = 0; return s; } // driver nhân không có tiến trình: pid của máy chủ chỉ để engine dùng
typedef struct { Obj obj; Slot *slot; u32 rights; int fd; } Handle;
static void cancel_notify(Handle *);
static void destroy(Obj *o) {
    Handle *h = (Handle *)o;
    cancel_notify(h);
    if (h->fd >= 0) {
        int fd = enter(now()+5000);
        close(h->fd);
        if (fd >= 0) { if (h->slot->deleted) reap(h->slot, fd); close(fd); }
    }
    free(h);
}
// Chỉ hỗ trợ ACL thường với ACE cho phép/từ chối và SID nằm trọn trong ACE.
static bool acl_valid(const u8 *a,u32 size) {
    if (!a || size<8 || size>65535 || a[0]!=2) return false;
    u16 bytes,count;
    memcpy(&bytes,a+2,2);
    memcpy(&count,a+4,2);
    if (bytes!=size) return false;
    u32 at=8;
    for (u32 i=0;i<count;i++) {
        if (size-at<16 || a[at]>1) return false;
        u16 len;
        memcpy(&len,a+at+2,2);
        if (len>size-at || len<16 || (len&3) || a[at+8]!=1 ||
            a[at+9]>15 || 16u+4u*a[at+9]!=len) return false;
        at+=len;
    }
    return true;
}
static u32 check_acl(Cpu *c,const char *name,u32 *rights) {
    u32 size=0;
    u8 *acl AUTO(release)=svc_read(name,"VigilServiceDacl",3,&size);
    if (!acl) { if (*rights&0x02000000u) *rights|=0xf01ff; return 0; }
    if (!acl_valid(acl,size)) return 1336;
    u64 sd[5]={0x40001,0,0,0,(u64)acl};
    u32 mapping[]={0x2008d,0x20002,0x20170,0xf01ff},got=0,ok=0;
    u64 args[]={(u64)sd,0,0x02000000,(u64)mapping,0,0,(u64)&got,(u64)&ok};
    if (!guest_call(c,api_address("advapi32","AccessCheck"),8,args)) return 5;
    if ((*rights&0xf01ffu)&~got) return 5;
    if (*rights&0x02000000u) {
        if (!ok) return 5;
        *rights|=got&0xf01ff;
    }
    return 0;
}
static u64 make_handle(Cpu *c, Slot *s, u32 rights) {
    if (rights & ~(0xf3000000u | (s ? 0xf01ffu : 0xf003fu))) return fail(c,5);
    if (rights & 0x01000000u) return fail(c,1314);
    if (rights & 0x10000000) rights |= s ? 0xf01ff : 0xf003f;
    if (rights & 0x80000000) rights |= s ? 0x2008d : 0x20014;
    if (rights & 0x40000000) rights |= s ? 0x20002 : 0x20022;
    if (rights & 0x20000000) rights |= s ? 0x20170 : 0x20009;
    if (s) {
        u32 e=check_acl(c,s->name,&rights);
        if (e) return fail(c,e);
    } else if (rights&0x02000000u) rights|=0xf003f;
    Handle *h = calloc(1, sizeof *h);
    if (!h) return fail(c,8);
    obj_init(&h->obj, OBJ_OTHER, destroy);
    h->slot = s;
    h->fd = -1;
    if (s) {
        h->fd = open(filename, O_RDWR|O_CLOEXEC|O_NOFOLLOW);
        if (h->fd < 0 || !lock_byte(h->fd,F_RDLCK,1+(int)(s-slots))) goto bad;
    }
    h->rights = rights | (s ? 0 : 1);
    u64 v = handle_new(&h->obj);
    if (v) return v;
bad:
    leave(&h->fd);
    free(h);
    return fail(c,8);
}
static void drop(Handle **h) { if (*h) obj_put(&(*h)->obj); }
static Handle *get(Cpu *c, int service, u32 rights) {
    Obj *o = handle_get(arg(c,0),OBJ_OTHER);
    Handle *h = (Handle *)o;
    if (!o || o->destroy != destroy || (service >= 0 && !!h->slot != service)) {
        obj_put(o); set_err(c,6); return NULL;
    }
    if ((h->rights & rights) != rights) { obj_put(o); set_err(c,5); return NULL; }
    return h;
}
#define REQUIRE(kind,rights) Handle *h AUTO(drop) = get(c,kind,rights); if (!h) return 0
static void load_triggers(char *names);
static bool cache_triggers(const char *,const void *,u32);
static void init_triggers(void) {
    STRING(names,svc_names());
    load_triggers(names);
}
AW(OpenSCManager) {
    STRING(machine,text(P(void,0),w,false));
    STRING(db,text(P(void,1),w,false));
    const char *m = machine;
    if (m && !strncmp(m,"\\\\",2)) m += 2;
    if (m && *m && strcmp(m,".") && svc_compare(m,"VIGIL") && svc_compare(m,"localhost")) return fail(c,1722);
    if ((arg(c,0) && !machine) || (arg(c,1) && !db)) return fail(c,87);
    if (db && !svc_compare(db,"ServicesFailed")) return fail(c,1065); // ERROR_DATABASE_DOES_NOT_EXIST
    if (db && svc_compare(db,"ServicesActive")) return fail(c,123);
    pthread_once(&trigger_once,init_triggers);
    return make_handle(c,NULL,U32(2));
}
F(CloseServiceHandle) {
    REQUIRE(-1,0);
    cancel_notify(h);
    return handle_close(arg(c,0));
}
// Tương thích Vista trở lên. SC_LOCK là handle riêng, không chặn StartService.
static void lock_drop(Obj *o) { free(o); }
u64 svc_db_lock(Cpu *c) {
    REQUIRE(0,8);
    Obj *token=calloc(1,sizeof *token);
    if (!token) return fail(c,8);
    obj_init(token,OBJ_OTHER,lock_drop);
    u64 id=handle_new(token);
    if (!id) { obj_put(token); return fail(c,8); }
    return id;
}
u64 svc_db_unlock(Cpu *c) {
    Obj *o=handle_get(arg(c,0),OBJ_OTHER);
    bool valid=o && o->destroy==lock_drop;
    obj_put(o);
    if (!valid) return fail(c,6);
    return handle_close(arg(c,0));
}
u64 svc_db_status(Cpu *c) {
    REQUIRE(0,16);
    if (!arg(c,3)) return fail(c,87);
    u32 size=wow_on ? 12 : 24;
    *P(u32,3)=size;
    if (!arg(c,1) || U32(2)<size) return fail(c,122);
    memset(P(void,1),0,size);
    return 1;
}
static bool valid(const char *name) {
    return name && *name && !strpbrk(name,"/\\") && a2w(name,-1,NULL,0) <= 256;
}
AW(OpenService) {
    REQUIRE(0,CONNECT);
    STRING(name,text(P(void,1),w,false));
    if (!name || !*name) return fail(c,123);
    if (a2w(name,-1,NULL,0)>256) return fail(c,1783); // RPC_X_BAD_STUB_DATA
    if (strpbrk(name,"/\\")) return fail(c,123);
    GUARD;
    Slot *s = lookup(name,guard,false);
    if (s && s->deleted) return fail(c,1072);
    if (!number(name,"Type")) return fail(c,unsupported(name,1060));
    if (!s) s = lookup(name,guard,true);
    return s ? make_handle(c,s,U32(2)) : fail(c,8);
}
F(DeleteService) {
    REQUIRE(1,DELETE_SERVICE);
    GUARD;
    if (h->slot->deleted) return fail(c,1072);
    if (backend(h->slot->name)>=0) return fail(c,5);
    h->slot->deleted = 1;
    cache_triggers(h->slot->name,NULL,0);
    changed();
    return 1;
}

static char *resolve(const char *value, bool by_display, const char *skip) {
    STRING(names,all_names());
    EACH(n,names) {
        if (skip && !svc_compare(n,skip)) continue;
        STRING(d,readstr(n,"DisplayName",n));
        if (!svc_compare(value,by_display ? d : n)) return strdup(by_display ? n : d);
    }
    return NULL;
}
static u64 translate(Cpu *c, bool w, bool key) {
    REQUIRE(0,CONNECT);
    STRING(input,text(P(void,1),w,false));
    u32 *len = P(u32,3);
    if (!input || !len) return fail(c,87);
    GUARD;
    STRING(out,resolve(input,key,NULL));
    // The SCM stubs size the retry in UTF-16 units (twice that for A).
    // A successful ANSI call preserves the input capacity. Windows also
    // clears the first character on failure if the stub uses the caller buffer.
    u32 cap = *len, unit = w ? 2 : 1;
    void *dst = P(void,2);
    if (!out || !dst || cap < unit || cap < encode(NULL,out,w,false)/unit) {
        if (dst && cap >= unit) memset(dst,0,unit);
        if (!out) {
            if (!dst || cap < unit) *len = unit;
            return fail(c,1060);
        }
        *len = (encode(NULL,out,true,false)-2)/unit;
        return fail(c,122);
    }
    u32 written = encode(dst,out,w,false);
    if (w) *len = written/2-1;
    return 1;
}
AW(GetServiceKeyName) { return translate(c,w,true); }
AW(GetServiceDisplayName) { return translate(c,w,false); }

static u64 configure(Cpu *c, bool w, bool create) {
    REQUIRE(create ? 0 : 1,create ? CREATE_SERVICE : CHANGE_CONFIG);
    int i = create ? 4 : 1;
    STRING(name,create ? text(P(void,1),w,false) : strdup(h->slot->name));
    STRING(display,text(P(void,create ? 2 : 10),w,false));
    STRING(image,text(P(void,i+3),w,false));
    STRING(group,text(P(void,i+4),w,false));
    STRING(deps,text(P(void,i+6),w,true));
    STRING(account,text(P(void,i+7),w,false));
    if (!valid(name)) return fail(c,123);
    if ((create && !image) || (image && !*image)) return fail(c,87);
    if (arg(c,i+8)) return fail(c,unsupported("mật khẩu",50));
    if (arg(c,i+5)) return fail(c,unsupported("thẻ nhóm",50));
    GUARD;
    Slot *s = create ? lookup(name,guard,false) : h->slot;
    if (s && s->deleted) return fail(c,1072);
    if ((arg(c,create ? 2 : 10) && !display) || (arg(c,i+3) && !image) ||
        (arg(c,i+4) && !group) || (arg(c,i+6) && !deps) || (arg(c,i+7) && !account)) return fail(c,87);
    if (!create && backend(name)>=0) return fail(c,5);
    if (create && number(name,"Type")) return fail(c,1073);
    u32 type = U32(i), start = U32(i+1), error = U32(i+2);
    if (!create) {
        if (type == ~0u) type = number(name,"Type");
        if (start == ~0u) start = number(name,"Start");
        if (error == ~0u) error = number(name,"ErrorControl");
    }
    if ((type != 1 && type != 2 && type != 16 && type != 32 && type != 272 && type != 288)
        || start > 4 || (type >= 16 && start < 2) || error > 3) return fail(c,87);
    if (display && a2w(display,-1,NULL,0)>256) return fail(c,87);
    if (account && *account && svc_compare(account,"LocalSystem") && !(type&3))
        return fail(c,unsupported("tài khoản dịch vụ",1057));
    if (display || create) {
        const char *d = display && *display ? display : name;
        STRING(conflict,resolve(d,true,name));
        STRING(other,resolve(d,false,name));
        STRING(key,resolve(name,true,name));
        if (conflict || other || key) return fail(c,1078);
    }
    u64 result = 1;
    if (create) {
        if (!s) s = lookup(name,guard,true);
        if (!s) return fail(c,8);
        result = make_handle(c,s,U32(3));
        if (!result) return 0;
    }
    putstr(name,"ImagePath",image);
    putstr(name,"Group",group);
    putstr(name,"DependOnService",deps);
    if (account || create) putstr(name,"ObjectName",account && *account ? account : "LocalSystem");
    if (display || create) putstr(name,"DisplayName",display && *display ? display : name);
    putnum(name,"Start",start);
    putnum(name,"ErrorControl",error);
    putnum(name,"Type",type);
    if (!s->status.pid) s->status.type = type;
    return result;
}
AW(CreateService) { return configure(c,w,true); }
AW(ChangeServiceConfig) { return configure(c,w,false); }

typedef struct { u32 type,start,error; void *image,*group; u32 tag; void *deps,*account,*display; } Config;
typedef struct { u32 reset; void *message,*command; u32 count; void *actions; } Failure;
// Các con trỏ trong registry là độ lệch 32 bit, không giữ địa chỉ của bên gọi.
typedef struct { u32 reset,message,command,count,actions; } FailureDisk;
typedef struct { u8 *base; u32 cap,used; bool wide; } Buffer;
static void *append(Buffer *b, const char *s, bool multi) {
    if (!s) { b->base=NULL; return NULL; }
    u32 n = encode(NULL,s,b->wide,multi);
    // SCM sizes ANSI replies before converting the UTF-16 payload in place.
    // The local ANSI encoding is UTF-8, which can also be larger.
    if (!b->wide) {
        u32 wide = encode(NULL,s,true,multi);
        if (wide>n) n=wide;
    }
    void *p = b->base && b->used+n <= b->cap ? b->base+b->used : NULL;
    if (p) encode(p,s,b->wide,multi);
    b->used += n;
    return p;
}
static u64 finish(Cpu *c, Buffer *b, u32 *needed) {
    if (!needed) return fail(c,87);
    *needed = b->used;
    return b->base && b->cap >= b->used ? 1 : fail(c,122);
}
// WOW phải chuyển nguyên địa chỉ bộ đệm, không dùng bản sao một struct trên stack host.
static bool temporary(const void *p) { return wow_on && (uintptr_t)p>UINT32_MAX; }
static void *ptr_at(const void *p, unsigned i) {
    uintptr_t value=0;
    size_t width=wow_on ? 4 : 8;
    memcpy(&value,(const u8 *)p+i*width,width);
    return (void *)value;
}
static void store_ptr(void *dst,void *value) { memcpy(dst,&value,wow_on ? 4 : 8); }
static void *config_string(Buffer *b,const char *s,bool multi) {
    u32 mask=wow_on ? 3 : 7;
    b->used=(b->used+mask)&~mask;
    return append(b,s,multi);
}
AW(QueryServiceConfig) {
    REQUIRE(1,QUERY_CONFIG);
    GUARD;
    const char *n = h->slot->name;
    Buffer b = { P(u8,1),U32(2),wow_on ? 36 : sizeof(Config),w };
    if (temporary(b.base)) return fail(c,unsupported("WOW QueryServiceConfig",50));
    Config q = { .type=number(n,"Type"), .start=number(n,"Start"), .error=number(n,"ErrorControl") };
    STRING(image,readstr(n,"ImagePath",""));
    STRING(group,readstr(n,"Group",""));
    STRING(deps,readstr(n,"DependOnService",""));
    STRING(account,readstr(n,"ObjectName","LocalSystem"));
    STRING(display,readstr(n,"DisplayName",n));
    if (!image || !group || !deps || !account || !display) return fail(c,8);
    q.image = config_string(&b,image,false);
    q.group = config_string(&b,group,false);
    q.deps = config_string(&b,deps,true);
    q.account = config_string(&b,account,false);
    q.display = config_string(&b,display,false);
    if (!finish(c,&b,P(u32,3))) return 0;
    if (wow_on) {
        u32 x[]={q.type,q.start,q.error,(u32)(u64)q.image,(u32)(u64)q.group,q.tag,
                 (u32)(u64)q.deps,(u32)(u64)q.account,(u32)(u64)q.display};
        memcpy(b.base,x,sizeof x);
    } else memcpy(b.base,&q,sizeof q);
    return 1;
}
static FailureDisk *failure_read(const char *name) {
    u32 size = 0;
    FailureDisk *f = svc_read(name,"FailureActions",3,&size);
    if (f && size >= sizeof *f && f->count<=1024 && f->actions <= size && f->count <= (size-f->actions)/8
        && (!f->count || f->actions>=sizeof *f)
        && (!f->message || (f->message>=sizeof *f && f->message<size))
        && (!f->command || (f->command>=sizeof *f && f->command<size))
        && !((f->command|f->message)&1)) return f;
    free(f);
    return calloc(1,sizeof *f);
}
static char *disk_text(FailureDisk *f, u32 offset) {
    return offset ? text((u8 *)f+offset,true,false) : NULL;
}
// Trigger tùy chỉnh không có dữ liệu lọc. Lưu GUID theo giá trị.
typedef struct { u32 kind,action; u8 guid[16]; } Trigger;
enum { TRIGGERS=64 };
typedef struct { char *name; Trigger *items; u32 count; } Subscription;
static Subscription subscriptions[SLOTS];
static pthread_mutex_t trigger_mu=PTHREAD_MUTEX_INITIALIZER;
_Atomic bool svc_has_triggers;
static u32 subscription_count;
// Thay cả bộ GUID trong một lần giữ khóa. Không giữ khóa khi gọi dịch vụ.
static bool cache_triggers(const char *name,const void *data,u32 count) {
    char *key=count ? strdup(name) : NULL;
    Trigger *items=count ? malloc(count*sizeof *items) : NULL;
    if (count && (!key || !items)) { free(key); free(items); return false; }
    if (count) memcpy(items,data,count*sizeof *items);
    pthread_mutex_lock(&trigger_mu);
    u32 i=0;
    while (i<subscription_count && svc_compare(name,subscriptions[i].name)) i++;
    if (i<subscription_count) {
        free(subscriptions[i].name);
        free(subscriptions[i].items);
        subscriptions[i]=subscriptions[--subscription_count];
    }
    if (count && subscription_count==SLOTS) {
        pthread_mutex_unlock(&trigger_mu);
        free(key);
        free(items);
        return false;
    }
    if (count) subscriptions[subscription_count++]=(Subscription){key,items,count};
    atomic_store(&svc_has_triggers,subscription_count!=0);
    pthread_mutex_unlock(&trigger_mu);
    return true;
}
static void load_triggers(char *names) {
    EACH(n,names) {
        u32 size=0;
        Trigger *items AUTO(release)=svc_read(n,"VigilTriggers",3,&size);
        if (items && size && size<=TRIGGERS*sizeof *items && !(size%sizeof *items))
            if (!cache_triggers(n,items,size/sizeof *items)) log_api("SERVICE_TRIGGER: 8");
    }
}
static u64 set_triggers(Cpu *c,const char *name) {
    u8 *info=P(u8,2);
    u32 count;
    memcpy(&count,info,4);
    u8 *items=ptr_at(info,1);
    if (count>TRIGGERS || (count && !items) || ptr_at(info,2)) return fail(c,87);
    Trigger saved[TRIGGERS];
    for (u32 i=0;i<count;i++) {
        u8 *p=items+i*(wow_on ? 20 : 32);
        memcpy(&saved[i],p,8);
        u8 *guid=ptr_at(p+8,0);
        u32 filters;
        memcpy(&filters,p+(wow_on ? 12 : 16),4);
        if (saved[i].kind!=20 || filters) return fail(c,unsupported("SERVICE_TRIGGER",50));
        if (!guid || !saved[i].action || saved[i].action>2) return fail(c,87);
        memcpy(saved[i].guid,guid,16);
    }
    if (!cache_triggers(name,saved,count)) return fail(c,8);
    svc_write(name,"VigilTriggers",3,saved,count*sizeof *saved);
    return 1;
}
static u64 query_triggers(Cpu *c,const char *name,Buffer *b) {
    u32 size=0,header=wow_on ? 12 : 24,stride=wow_on ? 20 : 32;
    Trigger *t AUTO(release)=svc_read(name,"VigilTriggers",3,&size);
    if (size%sizeof *t || size>TRIGGERS*sizeof *t) return fail(c,13);
    u32 n=size/sizeof *t;
    b->used=header+n*(stride+16);
    if (!finish(c,b,P(u32,4))) return 0;
    memset(b->base,0,b->used);
    memcpy(b->base,&n,4);
    u8 *items=b->base+header;
    if (n) store_ptr(b->base+(wow_on ? 4 : 8),items);
    for (u32 i=0;i<n;i++) {
        u8 *p=items+i*stride,*guid=items+n*stride+i*16;
        memcpy(p,t+i,8);
        store_ptr(p+8,guid);
        memcpy(guid,t[i].guid,16);
    }
    return 1;
}
static const char *option_key(u32 level) {
    switch (level) {
    case 3: return "DelayedAutoStart";
    case 4: return "FailureActionsOnNonCrashFailures";
    case 5: return "ServiceSidType";
    case 7: return "PreshutdownTimeout";
    default: return NULL;
    }
}
AW(ChangeServiceConfig2) {
    REQUIRE(1,CHANGE_CONFIG);
    GUARD;
    const char *name = h->slot->name;
    if (h->slot->deleted) return fail(c,1072);
    if (backend(name)>=0) return fail(c,5);
    if (!arg(c,2)) return fail(c,87);
    if (U32(1)==8) return w ? set_triggers(c,name) : fail(c,124);
    const char *key=option_key(U32(1));
    if (key) {
        u32 value;
        memcpy(&value,P(void,2),4);
        if (U32(1)==5 && value!=0 && value!=1 && value!=3) return fail(c,87);
        putnum(name,key,U32(1)<=4 ? !!value : value);
        return 1;
    }
    if (U32(1)==1) {
        STRING(desc,text(ptr_at(P(void,2),0),w,false));
        if (!desc && ptr_at(P(void,2),0)) return fail(c,87);
        putstr(name,"Description",desc);
        return 1;
    }
    if (U32(1)!=2) return fail(c,unsupported("ChangeServiceConfig2",124));
    Failure local,*in=&local;
    if (wow_on) {
        u32 x[5];
        memcpy(x,P(void,2),sizeof x);
        local=(Failure){x[0],(void *)(u64)x[1],(void *)(u64)x[2],x[3],(void *)(u64)x[4]};
    } else memcpy(in,P(void,2),sizeof local);
    FailureDisk *old AUTO(release) = failure_read(name);
    if (!old) return fail(c,8);
    STRING(msg,in->message ? text(in->message,w,false) : disk_text(old,old->message));
    STRING(cmd,in->command ? text(in->command,w,false) : disk_text(old,old->command));
    if ((in->message && !msg) || (in->command && !cmd)) return fail(c,87);
    u32 count = in->actions ? in->count : old->count;
    if (count > 1024) return fail(c,87);
    void *actions = in->actions ? in->actions : (u8 *)old + old->actions;
    for (u32 j=0;j<count;j++) {
        u32 action;
        memcpy(&action,(u8 *)actions+j*8,4);
        if (action > 3) return fail(c,87);
        if (action==2) return fail(c,unsupported("SC_ACTION_REBOOT",1314));
        if (action==3) return fail(c,unsupported("SC_ACTION_RUN_COMMAND",50));
        if (action==1 && !(h->rights&START)) return fail(c,5);
    }
    Buffer b = { NULL,0,sizeof(FailureDisk)+8*count,true };
    if (msg && *msg) append(&b,msg,false);
    if (cmd && *cmd) append(&b,cmd,false);
    FailureDisk *f AUTO(release) = calloc(1,b.used);
    if (!f) return fail(c,8);
    b.base = (u8 *)f; b.cap = b.used; b.used = sizeof *f + 8*count;
    f->reset = in->actions ? in->reset : old->reset;
    f->count = count;
    if (count) { f->actions = sizeof *f; memcpy(f+1,actions,8*count); }
    if (msg && *msg) { f->message=b.used; append(&b,msg,false); }
    if (cmd && *cmd) { f->command=b.used; append(&b,cmd,false); }
    svc_write(name,"FailureActions",3,f,b.used);
    return 1;
}
AW(QueryServiceConfig2) {
    REQUIRE(1,QUERY_CONFIG);
    GUARD;
    const char *name = h->slot->name;
    Buffer b = { P(u8,2),U32(3),wow_on ? 4 : 8,w };
    if (U32(1)==8) return w ? query_triggers(c,name,&b) : fail(c,124);
    // Query only. Never grant privileges or change protection settings here.
    if (U32(1)==6) { // SERVICE_REQUIRED_PRIVILEGES_INFO, optional MULTI_SZ
        STRING(privs,readstr(name,"RequiredPrivileges",""));
        if (!privs) return fail(c,8);
        if (*privs && temporary(b.base)) return fail(c,unsupported("WOW RequiredPrivileges",50));
        void *list = *privs ? append(&b,privs,true) : NULL;
        if (!finish(c,&b,P(u32,4))) return 0;
        store_ptr(b.base,list);
        return 1;
    }
    if (U32(1)==9) { // Preferred NUMA node unavailable on this backend.
        if (arg(c,4)) *P(u32,4)=0;
        return fail(c,87);
    }
    const char *key=U32(1)==12 ? "LaunchProtected" : option_key(U32(1));
    if (key) {
        b.used=4;
        if (!finish(c,&b,P(u32,4))) return 0;
        u32 value=number(name,key);
        memcpy(b.base,&value,4);
        return 1;
    }
    if (U32(1)==1) {
        STRING(desc,readstr(name,"Description",""));
        if (!desc) return fail(c,8);
        void *p = *desc ? append(&b,desc,false) : NULL;
        if (!finish(c,&b,P(u32,4))) return 0;
        store_ptr(b.base,p);
        return 1;
    }
    if (U32(1)!=2) return fail(c,unsupported("QueryServiceConfig2",124));
    FailureDisk *f AUTO(release) = failure_read(name);
    if (!f) return fail(c,8);
    STRING(msg,disk_text(f,f->message));
    STRING(cmd,disk_text(f,f->command));
    Failure out = { .reset=f->reset, .count=f->count };
    u32 fixed=wow_on ? 20 : sizeof out;
    b.used = fixed + 8*f->count;
    if (msg) out.message = append(&b,msg,false);
    if (cmd) out.command = append(&b,cmd,false);
    if (!finish(c,&b,P(u32,4))) return 0;
    if (f->count) {
        out.actions = b.base + fixed;
        memcpy(out.actions,(u8 *)f+f->actions,8*f->count);
    }
    if (wow_on) {
        u32 x[]={out.reset,(u32)(u64)out.message,(u32)(u64)out.command,out.count,(u32)(u64)out.actions};
        memcpy(b.base,x,sizeof x);
    } else memcpy(b.base,&out,sizeof out);
    return 1;
}
F(QueryServiceStatus) {
    REQUIRE(1,QUERY_STATUS);
    if (!arg(c,1)) return fail(c,87);
    GUARD;
    refresh(h->slot);
    Status st=shown(h->slot->status);
    memcpy(P(void,1),&st,28);
    return 1;
}
F(QueryServiceStatusEx) {
    REQUIRE(1,QUERY_STATUS);
    if (U32(1)) return fail(c,124);
    Buffer b = { P(u8,2),U32(3),sizeof(Status),false };
    if (!finish(c,&b,P(u32,4))) return 0;
    GUARD;
    refresh(h->slot);
    Status st=shown(h->slot->status);
    memcpy(b.base,&st,sizeof(Status));
    return 1;
}

static bool depends(const char *name, const char *target) {
    STRING(deps,readstr(name,"DependOnService",""));
    EACH(d,deps) if (!svc_compare(d,target)) return true;
    return false;
}
static bool needed(const char *name) {
    for (Slot *s=slots;s<slots+SLOTS;s++) {
        if (!s->status.pid) continue;
        refresh(s);
        if (s->status.pid && depends(s->name,name)) return true;
    }
    return false;
}
static u64 enumerate(Cpu *c, bool w, bool ex, bool dependent) {
    int i = dependent ? 2 : ex ? 4 : 3;
    u32 type = dependent ? ~0u : U32(i-2), state = U32(i-1);
    u8 *base = P(u8,i);
    u32 cap = base ? U32(i+1) : 0, *bytes = P(u32,i+2), *count = P(u32,i+3);
    u32 *resume = dependent ? NULL : P(u32,i+4);
    if (ex && U32(1)) return fail(c,124);
    if (!bytes || !count) return fail(c,87);
    u32 first=resume ? *resume : 0;
    // Windows validates the resume cursor before initializing RPC outputs.
    if (first>262144) return fail(c,1783);
    *bytes = *count = 0;
    REQUIRE(dependent,dependent ? ENUM_DEPENDENTS : ENUM_SERVICES);
    if (!state || state>3 || !type || (!dependent && (type & ~0x3ffu))) return fail(c,87);
    STRING(group,ex ? text(P(void,i+5),w,false) : NULL);
    if (ex && arg(c,i+5) && !group) return fail(c,87);
    bool known=!group || !*group;
    GUARD;
    STRING(names,all_names());
    if (!names) return fail(c,8);
    if (temporary(base)) return fail(c,unsupported("WOW EnumServicesStatus",50));
    u32 index=0, stride=wow_on ? (ex ? 44 : 36) : (ex ? 56 : 48);
    cap &= ~1u;
    EACH(n,names) {
        index++;
        if (index<=first && known) continue;
        if (group) {
            STRING(g,readstr(n,"Group",""));
            if (!g) return fail(c,8);
            if (svc_compare(group,g)) continue;
            known=true;
            if (index<=first) continue;
        }
        Slot *s = lookup(n,guard,false);
        Status st = s ? s->status : (Status){ .type=number(n,"Type"), .state=STOPPED };
        int id=backend(n);
        if (id>=0) st=internal_status(id);
        st = shown(st);
        if (!(st.type&type) || !(state & (st.state==STOPPED ? 2 : 1))) continue;
        if (dependent && !depends(n,h->slot->name)) continue;
        STRING(display,readstr(n,"DisplayName",n));
        if (!display) return fail(c,8);
        Buffer measure = { NULL,0,0,w };
        append(&measure,n,false);
        append(&measure,display,false);
        u32 size = (measure.used+1)&~1u;
        if (*bytes || stride*(*count+1)+size > cap) {
            *bytes += stride+size;
            continue;
        }
        cap -= size;
        Buffer b = { base+cap,size,0,w };
        void *pair[2];
        pair[0]=append(&b,n,false);
        pair[1]=append(&b,display,false);
        u8 *entry = base + stride * (*count)++;
        store_ptr(entry,pair[0]);
        store_ptr(entry+(wow_on ? 4 : 8),pair[1]);
        memcpy(entry+(wow_on ? 8 : 16),&st,ex ? 36 : 28);
        if (resume) *resume=index;
    }
    if (!known) return fail(c,1060);
    if (!*bytes && *count && resume) *resume=0;
    return *bytes ? fail(c,234) : 1;
}
AW(EnumServicesStatus) { return enumerate(c,w,false,false); }
AW(EnumServicesStatusEx) { return enumerate(c,w,true,false); }
AW(EnumDependentServices) { return enumerate(c,w,false,true); }

static _Atomic bool exiting;
// Kiểm toàn bộ nhánh trước khi tạo tiến trình đầu tiên.
typedef struct {
    uint64_t rows[SLOTS][4];
    char *names[SLOTS];
    uint16_t order[SLOTS];
} Graph;
static u32 preflight(const char *root,int fd) {
    Graph *g AUTO(release)=calloc(1,sizeof *g);
    if (!g) return 8;
    g->names[0]=(char *)root;
    u32 n=1,err=0;
    for (u32 i=0;i<n && !err;i++) {
        Slot *s=lookup(g->names[i],fd,false);
        if (s && s->deleted) { err=i ? 1075 : 1072; break; }
        if (s && s->status.state==RUNNING) continue;
        if (!number(g->names[i],"Type")) { err=i ? 1075 : 1060; break; }
        if (number(g->names[i],"Start")==4) { err=i ? 1068 : 1058; break; }
        STRING(deps,readstr(g->names[i],"DependOnService",""));
        if (!deps) { err=8; break; }
        EACH(d,deps) {
            u32 j=0;
            while (j<n && svc_compare(g->names[j],d)) j++;
            if (j==n) {
                if (!valid(d)) { err=1075; break; }
                if (n==SLOTS || !(g->names[n]=strdup(d))) { err=8; break; }
                n++;
            }
            g->rows[i][j/64]|=UINT64_C(1)<<(j%64);
        }
    }
    if (!err) err=vsvc_plan(g->rows,n,g->order,SLOTS);
    for (u32 i=1;i<n;i++) free(g->names[i]);
    return err;
}
typedef struct Parent { const char *name; struct Parent *prev; } Parent;
static void monitor_failure(Slot *,u64);
static u32 start(Cpu *c, const char *name, Parent *path, bool w, i64 until, bool automatic) {
    int depth=0;
    for (Parent *p=path;p;p=p->prev)
        if (++depth>SLOTS || !svc_compare(p->name,name)) return 1059;
    if (now() >= until) return 1053;
    int fd AUTO(leave) = enter(until);
    if (fd<0) return 1055;
    Slot *s = lookup(name,fd,false);
    if (s && s->deleted) return 1072;
    u32 type = number(name,"Type");
    if (!type) return 1060;
    int id=backend(name);
    if (id>=0) {
        if (!path && (U32(1)>1024 || (U32(1) && !arg(c,2)))) return 87;
        if (!s && !(s=lookup(name,fd,true))) return 8;
        if (s->status.state==RUNNING) return path ? 0 : 1056;
        atomic_store(active_until+id,now()+IDLE_MS);
        refresh(s);
        changed();
        return 0;
    }
    // Count actual SCM driver requests, including failed attempts, not device opens.
    if (type & 3) {
        opt_count(OPT_DRIVER, 0);
        log_api("SCM driver start requested, type=%u enabled=%d", (unsigned)type, opt_on(OPT_DRIVER));
    }
    if (type & 3 && !opt_on(OPT_DRIVER)) return unsupported("driver nhân",50);
    if (s && s->status.pid) return path && s->status.state==RUNNING ? 0 : 1056;
    u32 policy=vsvc_start(number(name,"Start"),0,0);
    if (policy) return policy;
    if (!path || !*path->name) {
        u32 error=preflight(name,fd);
        if (error) return error;
    }
    STRING(deps,readstr(name,"DependOnService",""));
    Parent node = {name,path};
    EACH(dep,deps) {
        leave(&fd);
        u32 err = start(c,dep,&node,w,until,automatic);
        if (err) return err==1059 || err==1053 || err==1055 ? err : err==1060 || err==1072 ? 1075 : 1068;
    }
    if (fd<0 && (fd=enter(until))<0) return 1055;
    if (now()>=until) return 1053;
    EACH(dep,deps) {
        Slot *d = lookup(dep,fd,false);
        if (!d || d->status.state!=RUNNING || d->command==1) return 1068;
    }
    s = lookup(name,fd,true);
    if (!s) return 8;
    if (s->deleted || !number(name,"Type")) return 1072;
    if (s->status.pid) return 1056;
    if (number(name,"Start")==4) return 1058;
    STRING(image,readstr(name,"ImagePath",""));
    if (type & 3) { free(image); if (asprintf(&image,"@vigil-driver %s",name) < 0) { image=NULL; return 8; } } // máy chủ tự đọc ImagePath
    if (!image) return 8;
    if (!*image) return 2;
    u32 argc = path ? 0 : U32(1);
    if (argc>1024 || (argc && !arg(c,2))) return 87;
    size_t pos=0;
    for (u32 j=0;j<argc;j++) {
        if (temporary(P(void,2)) && argc>1) return 50;
        STRING(a,text(ptr_at(P(void,2),j),w,false));
        if (!a || pos+strlen(a)+1>sizeof s->args) return 87;
        strcpy(s->args+pos,a);
        pos += strlen(a)+1;
    }
    u64 si[14] = {104};
    struct { u64 process,thread; u32 pid,tid; } pi = {0};
    u64 args[] = {0,(u64)image,0,0,0,0,0,0,(u64)si,(u64)&pi};
    if (automatic && atomic_load(&exiting)) return 1115;
    if (!guest_call(c,api_address("kernel32","CreateProcessA"),10,args)) return get_err(c) ? get_err(c) : 1067;
    handle_close(pi.thread);
    s->reported=0;
    s->automatic=automatic;
    s->argc=argc;
    s->inode=process_inode(pi.pid);
    s->attached=s->command=s->ack=s->serial=0;
    s->status=(Status){ .type=type, .state=STARTING, .hint=30000, .pid=pi.pid };
    monitor_failure(s,pi.process);
    changed();
    u32 err=1053;
    for (;;) {
        refresh(s);
        if (s->status.state==STOPPED) { err=s->status.error ? s->status.error : 1067; break; }
        if (s->status.pid!=pi.pid) { err=1067; break; }
        if (s->status.state==RUNNING || (!path && s->attached && s->status.state==STARTING)) { err=0; break; }
        if (now()>=until) { stopped(s,1053); break; }
        u32 before=atomic_load(epoch);
        leave(&fd);
        wait_change(before,until);
        fd=enter(until);
        if (fd<0) { err=1055; break; }
    }
    if (err==1053) guest_call(c,api_address("kernel32","TerminateProcess"),2,(u64[]){pi.process,1053});
    handle_close(pi.process);
    return err;
}
extern u32 wait_objs(int,Obj **,bool,i64,bool);
typedef struct { Slot *slot; Obj *process; u64 inode; } Recovery;
static void recover(void *argp) {
    Recovery *job AUTO(release)=argp;
    u32 rc=wait_objs(1,&job->process,false,-1,false);
    obj_put(job->process);
    if (rc || atomic_load(&exiting)) return;
    int fd AUTO(leave)=enter(now()+5000);
    Slot *s=job->slot;
    if (fd<0 || s->inode!=job->inode) return;
    if (s->status.pid) stopped(s,1067);
    if (s->deleted) { reap(s,fd); return; }
    if (s->reported && (!s->status.error || !number(s->name,"FailureActionsOnNonCrashFailures"))) return;
    FailureDisk *f AUTO(release)=failure_read(s->name);
    if (!f || !f->count) return;
    i64 at=now();
    u64 pick=vsvc_failure(s->failures,at-s->failed_at,f->reset,f->count);
    if (!pick) return;
    s->failed_at=at;
    s->failures=(u32)(pick>>32);
    u32 action[2];
    memcpy(action,(u8 *)f+f->actions+8*((u32)pick-1),8);
    if (action[0]!=1) {
        if (action[0]) unsupported("FailureActions",50);
        return;
    }
    i64 until=at+action[1];
    while (!s->deleted && s->inode==job->inode && !atomic_load(&exiting)) {
        if (now()>=until) {
            STRING(name,strdup(s->name));
            bool automatic=s->automatic;
            leave(&fd);
            Parent root={"",NULL};
            u32 e=name ? start(&self->cpu,name,&root,true,now()+30000,automatic) : 8;
            if (e) log_api("SC_ACTION_RESTART: %u",e);
            return;
        }
        u32 before=atomic_load(epoch);
        leave(&fd);
        wait_change(before,until);
        fd=enter(now()+5000);
        if (fd<0) return;
    }
}
static void monitor_failure(Slot *s,u64 handle) {
    // Unexpected exits must wake StartService, ControlService and subscribers
    // even when the service has no configured recovery actions.
    if (!s->inode) return;
    Recovery *job=malloc(sizeof *job);
    if (job) {
        *job=(Recovery){s,handle_get(handle,OBJ_EVENT),s->inode};
        if (job->process && thread_start_host(recover,job)) return;
        obj_put(job->process);
        free(job);
    }
    unsupported("service process monitor",8);
}
AW(StartService) {
    REQUIRE(1,START);
    u32 e=start(c,h->slot->name,NULL,w,now()+30000,false);
    return e ? fail(c,e) : 1;
}
// Một khóa đọc cho mỗi tiến trình gốc. Khóa riêng tuần tự hóa mở/tắt.
static _Atomic int boot_fd=-1;
static void boot_worker(void *list) {
    STRING(names,list);
    Parent root={"",NULL};
    for (u32 phase=1;phase<=2;phase++) EACH(n,names) {
        if (atomic_load(&exiting)) return;
        if ((number(n,"Type")&0x30) && !vsvc_start(number(n,"Start"),number(n,"DelayedAutoStart"),phase)) {
            u32 err=start(&self->cpu,n,&root,true,now()+30000,true);
            if (err) log_api("AUTO_START %s: %u",n,err);
        }
    }
}
void svc_boot(void) {
    pthread_once(&trigger_once,init_triggers);
    STRING(names,svc_names());
    bool automatic=false;
    EACH(n,names) if ((number(n,"Type")&0x30) && number(n,"Start")==2) {
        automatic=true;
        break;
    }
    if (!automatic) return;
    int fd=enter(now()+5000);
    if (fd<0) return;
    // Khóa 0 bảo vệ lúc chọn tiến trình đầu và chuyển sang khóa đọc.
    bool first=lock_byte(fd,F_WRLCK,SLOTS+2);
    if (!lock_byte(fd,F_RDLCK,SLOTS+2)) { close(fd); return; }
    lock_byte(fd,F_UNLCK,0);
    atomic_store(&boot_fd,fd);
    if (!first || atomic_load(&exiting)) return;
    if (thread_start_host(boot_worker,names)) names=NULL;
    else log_api("AUTO_START: thread creation failed");
}
void svc_shutdown(void) {
    atomic_store(&exiting,true);
    pthread_once(&once,init);
    if (!slots) return;
    {
        int guard AUTO(leave)=enter(now()+5000);
        if (guard>=0) for (Slot *s=slots;s<slots+SLOTS;s++)
            if (s->status.pid==(u32)getpid()) stopped(s,1067);
    }
    int fd AUTO(leave)=atomic_exchange(&boot_fd,-1);
    if (fd<0) return;
    if (!lock_byte(fd,F_WRLCK,SLOTS+2)) { leave(&fd); changed(); return; }
    // Khóa đọc còn giữ dispatcher sống trong lúc gửi lệnh dừng.
    if (!lock_byte(fd,F_RDLCK,SLOTS+2)) return;
    changed();
    bool sent[SLOTS]={0};
    i64 until=now()+3000;
    while (now()<until) {
        int guard AUTO(leave)=enter(until);
        if (guard<0) return;
        bool pending=false;
        for (int i=0;i<SLOTS;i++) {
            Slot *s=slots+i;
            if (!s->automatic || !s->status.pid) continue;
            refresh(s);
            if (!s->status.pid) continue;
            if (s->status.state==STARTING) continue;
            pending=true;
            if (sent[i] || s->command || s->status.state==STOPPING || needed(s->name)) continue;
            u32 cmd=s->status.accepted&4?5:s->status.accepted&1?1:0;
            if (!cmd) continue;
            ++s->serial; s->command=cmd; sent[i]=true; changed();
        }
        if (!pending) { leave(&fd); changed(); return; }
        u32 before=atomic_load(epoch);
        leave(&guard);
        wait_change(before,until);
    }
    leave(&fd); changed();
    log_api("AUTO_START: qua han dung dich vu");
}
static u64 control_slot(Cpu *c, Slot *s, int *held, u32 cmd, u8 *out, bool ex);
static u64 control(Cpu *c, bool ex) {
    u32 cmd=U32(1);
    if (cmd<1 || (cmd>4 && cmd<128) || cmd>255) return fail(c,1052);
    REQUIRE(1,cmd==1 ? STOP : cmd==4 ? INTERROGATE : cmd>=128 ? USER_CONTROL : PAUSE_CONTINUE);
    if (ex && U32(2)!=1) return fail(c,124);
    if (!arg(c,ex ? 3 : 2)) return fail(c,87);
    u8 *out = ex ? P(u8,3)+(wow_on ? 8 : 16) : P(u8,2);
    GUARD;
    Slot *s=h->slot;
    return control_slot(c,s,&guard,cmd,out,ex);
}
static u64 control_slot(Cpu *c, Slot *s, int *held, u32 cmd, u8 *out, bool ex) {
#define SHOW do { Status st_=shown(s->status); memcpy(out,&st_,ex ? 36 : 28); } while (0)
    refresh(s);
    SHOW;
    int id=backend(s->name);
    if (id>=0) {
        if (s->status.state!=RUNNING) return fail(c,1062);
        if (cmd==4) return 1;
        if (cmd!=1) return fail(c,1052);
        if (needed(s->name)) return fail(c,1051);
        atomic_store(active_until+id,0);
        refresh(s);
        changed();
        SHOW;
        return 1;
    }
    if (!s->status.pid) return fail(c,1062);
    if (s->command || s->status.state==STOPPING || s->status.state==STARTING) return fail(c,1061);
    if (cmd==1 && needed(s->name)) return fail(c,1051);
    if ((cmd==1 && !(s->status.accepted&1)) || ((cmd==2 || cmd==3) && !(s->status.accepted&2))) return fail(c,1052);
    u32 serial=++s->serial, pid=s->status.pid;
    s->command=cmd;
    changed();
    i64 until=now()+30000;
    for (;;) {
        u32 before=atomic_load(epoch);
        leave(held);
        wait_change(before,until);
        *held=enter(until);
        if (*held<0) return fail(c,1055);
        refresh(s);
        SHOW;
        if (s->ack==serial) return s->result ? fail(c,s->result) : 1;
        // Handler có thể báo STOPPED trước khi dispatcher ghi kết quả.
        if (!s->status.pid && cmd==1 && s->status.state==STOPPED && !s->status.error) return 1;
        if (s->status.pid!=pid) return fail(c,1067);
        if (now()>=until) { if (s->serial==serial) s->command=0; return fail(c,1053); }
    }
}
// Gọi sau khi nhả khóa EventReg. Không giữ khóa SCM khi khởi động.
void svc_provider_event(Cpu *c,const u8 guid[16]) {
    if (!c || !guid || atomic_load(&exiting)) return;
    u32 saved=get_err(c);
    struct { char *name; Trigger t; } matches[SLOTS];
    u32 count=0;
    pthread_mutex_lock(&trigger_mu);
    for (u32 i=0;i<subscription_count;i++) {
        Subscription *sub=&subscriptions[i];
        for (u32 j=0;j<sub->count;j++) {
            if (memcmp(guid,sub->items[j].guid,16)) continue;
            matches[count].name=strdup(sub->name);
            if (matches[count].name) matches[count++].t=sub->items[j];
            break;
        }
    }
    pthread_mutex_unlock(&trigger_mu);
    for (u32 i=0;i<count;i++) {
        STRING(n,matches[i].name);
        Trigger t=matches[i].t;
        int fd AUTO(leave)=enter(now()+5000);
        if (fd<0) continue;
        Slot *s=lookup(n,fd,false);
        if (s && s->deleted) continue;
        u32 action=vsvc_trigger(t.kind,t.action,20,0,0,
                                s ? s->status.state : STOPPED,number(n,"Start"));
        u32 err=0;
        if (action==1) {
            Parent root={"",NULL};
            leave(&fd);
            err=start(c,n,&root,true,now()+30000,false);
        } else if (action==2 && s) {
            u8 status[28];
            if (!control_slot(c,s,&fd,1,status,false)) err=get_err(c);
        }
        if (err) log_api("SERVICE_TRIGGER %s: %u",n,err);
    }
    set_err(c,saved);
}
F(ControlService) { return control(c,false); }
AW(ControlServiceEx) { (void)w; return control(c,true); }

// ---- driver .sys: NtLoadDriver, máy chủ báo trạng thái, và danh sách cho WMI cùng EnumDeviceDrivers ----
u32 svc_driver_start(Cpu *c, const char *name) {
    Parent none={"",NULL};
    u32 type=number(name,"Type");
    if (!type || !(type&3)) return type ? 87 : 1060;
    int guard=enter(now()+5000);
    if (guard<0) return 1055;
    Slot *s=lookup(name,guard,false);
    bool on=s && s->status.pid;
    leave(&guard);
    return on ? 1056 : start(c,name,&none,false,now()+30000,false);
}
u32 svc_driver_stop(Cpu *c, const char *name) {
    u8 out[36];
    int guard AUTO(leave)=enter(now()+5000);
    if (guard<0) return 1055;
    Slot *s=lookup(name,guard,false);
    if (!s || !(s->status.type&3)) return 1062;
    return control_slot(c,s,&guard,1,out,false) ? 0 : get_err(c);
}
int svc_driver_step(u32 state, u32 accepted, u32 error, const char *path, u32 size) {
    int guard AUTO(leave)=enter(now()+5000);
    if (guard<0) return 0;
    for (Slot *s=slots;s<slots+SLOTS;s++) if (*s->name && s->status.pid==(u32)getpid() && s->status.type&3) {
        if (path) { memcpy(s->args,&size,4); snprintf(s->args+4,sizeof s->args-4,"%s",path); }
        int cmd=(int)s->command;
        if (state==STOPPED) { s->ack=s->serial; s->result=0; stopped(s,error); }
        else if (state) { s->status.state=state; s->status.accepted=accepted; s->status.hint=0; if (cmd) { s->ack=s->serial; s->result=0; s->command=0; } }
        if (state) changed();
        return cmd;
    }
    return -1;
}
int drv_running(KernelModule *out, int max);
int drv_running(KernelModule *out, int max) {
    int n=0, guard AUTO(leave)=opt_on(OPT_DRIVER) ? enter(now()+5000) : -1;
    if (guard<0) return 0;
    u64 at=0xFFFFF80200000000ull;
    for (Slot *s=slots;s<slots+SLOTS && n<max;s++) {
        if (!*s->name || !(s->status.type&3) || !s->status.pid) continue;
        refresh(s);
        if (s->status.state!=RUNNING) continue;
        KernelModule *m=out+n++;
        *m=(KernelModule){ .base=at, .loads=1 };
        memcpy(&m->size,s->args,4);
        snprintf(m->path,sizeof m->path,"\\??\\%.290s",s->args+4);
        at+=(m->size+0x1fffff)&~0xfffffull;
    }
    return n;
}
bool drv_service(int row, char *name, char *path, u32 *state, u32 *start_, u32 *type);
bool drv_service(int row, char *name, char *path, u32 *state, u32 *start_, u32 *type) {
    int guard AUTO(leave)=enter(now()+5000);
    if (guard<0) return false;
    STRING(names,svc_names());
    EACH(n,names) {
        u32 t=number(n,"Type");
        if (!(t&3) || row--) continue;
        Slot *s=lookup(n,guard,false);
        STRING(image,readstr(n,"ImagePath",""));
        snprintf(name,300,"%s",n);
        snprintf(path,300,"%s",image);
        *state=s && s->status.state ? s->status.state : STOPPED; *start_=number(n,"Start"); *type=t;
        return true;
    }
    return false;
}

// Chỉ tiến trình có hồ sơ khớp với phiên khởi động mới nhận được lệnh.
typedef struct { Slot *slot; u64 handler,context; bool ex; } Dispatcher;
static Dispatcher dispatcher;
static Slot *current(void) {
    Slot *s=dispatcher.slot;
    return s && s->status.pid==(u32)getpid() ? s : NULL;
}
static u64 register_handler(Cpu *c, bool w, bool ex) {
    GUARD;
    Slot *s=current();
    if (!s) return fail(c,1063);
    STRING(name,text(P(void,0),w,false));
    if (!(s->status.type&16) && (!name || svc_compare(name,s->name))) return fail(c,1083);
    if (!arg(c,1)) return fail(c,87);
    dispatcher.handler=arg(c,1);
    dispatcher.context=ex ? arg(c,2) : 0;
    dispatcher.ex=ex;
    return wow_on ? 0x53564301u : (u64)&dispatcher;
}
AW(RegisterServiceCtrlHandler) { return register_handler(c,w,false); }
AW(RegisterServiceCtrlHandlerEx) { return register_handler(c,w,true); }
F(SetServiceStatus) {
    GUARD;
    Slot *s=current();
    if (!s || !dispatcher.handler || arg(c,0)!=(wow_on ? 0x53564301u : (u64)&dispatcher)) return fail(c,6);
    Status *in=P(Status,1);
    if (!in || vsvc_transition(s->status.state,in->state)) return fail(c,13);
    memcpy(&s->status,in,28);
    if (in->state==STOPPED) { s->reported=1; s->status.pid=0; }
    changed();
    return 1;
}
typedef struct { u64 fn; u32 count; void *argv[]; } Main;
static void run_main(void *argp) {
    Main *m=argp;
    void *args=m->argv;
    if (wow_on) {
        args=calloc(m->count+1,4);
        if (args) for (u32 i=0;i<m->count;i++) store_ptr((u8 *)args+4*i,m->argv[i]);
    }
    if (args) guest_call(&self->cpu,m->fn,2,(u64[]){m->count,(u64)args});
    if (wow_on) free(args);
    for (u32 i=0;i<m->count;i++) free(m->argv[i]);
    free(m);
    int fd AUTO(leave)=enter(now()+5000);
    if (fd>=0 && current()) stopped(current(),1067);
}
AW(StartServiceCtrlDispatcher) {
    int guard AUTO(leave)=enter(now()+5000);
    if (guard<0) return fail(c,1055);
    if (dispatcher.slot) return fail(c,1056);
    Slot *s=NULL;
    for (Slot *p=slots;p<slots+SLOTS;p++)
        if (p->status.pid==(u32)getpid() && p->status.state==STARTING && p->inode && p->inode==process_inode(p->status.pid)) { s=p; break; }
    if (!s) return fail(c,1063);
    void *table=P(void,0);
    u64 fn=0;
    if (!table) return fail(c,87);
    bool tmp=temporary(table);
    for (unsigned j=0;j<(tmp ? 1u : SLOTS);j++) {
        void *target=tmp ? ((void **)table)[1] : ptr_at(table,2*j+1);
        if (!target) break;
        STRING(name,text(tmp ? *(void **)table : ptr_at(table,2*j),w,false));
        if ((s->status.type&16) || (name && !svc_compare(name,s->name))) { fn=(u64)target; break; }
    }
    if (!fn) { stopped(s,1083); return fail(c,1083); }
    if (s->argc>1024) return fail(c,13);
    Main *m=calloc(1,sizeof *m+(s->argc+2)*sizeof(void *));
    if (!m) return fail(c,8);
    m->fn=fn;
    m->count=s->argc+1;
    const char *p=s->args;
    for (u32 i=0;i<m->count;i++) {
        const char *a=i ? p : s->name;
        m->argv[i]=malloc(encode(NULL,a,w,false));
        if (!m->argv[i]) goto bad;
        encode(m->argv[i],a,w,false);
        if (i) p+=strlen(p)+1;
    }
    dispatcher.slot=s;
    if (!thread_start_host(run_main,m)) goto bad;
    s->attached=1;
    changed();
    while (current()) {
        // Tiến trình gốc cuối có thể đã thoát khi dịch vụ còn đang khởi động.
        if (s->automatic && lock_byte(guard,F_WRLCK,SLOTS+2)) {
            stopped(s,1067);
            break;
        }
        u32 cmd=s->command, serial=s->serial;
        Dispatcher d=dispatcher;
        u32 before=atomic_load(epoch);
        leave(&guard);
        u32 result=0;
        if (!cmd) syscall(SYS_futex,epoch,FUTEX_WAIT,before,NULL,NULL,0);
        else if (!d.handler) result=1061;
        else {
            u64 r=guest_call(c,d.handler,d.ex ? 4 : 1,(u64[]){cmd,0,0,d.context});
            if (d.ex) result=(u32)r;
        }
        guard=enter(now()+5000);
        if (guard<0) return fail(c,1055);
        if (cmd && s->serial==serial && s->command==cmd) {
            s->result=result;
            s->ack=serial;
            s->command=0;
            changed();
        }
    }
    if (*s->name && !s->status.pid && s->deleted) reap(s,guard);
    return 1;
bad:
    dispatcher.slot=NULL;
    for (u32 i=0;i<m->count;i++) free(m->argv[i]);
    free(m);
    stopped(s,8);
    return fail(c,8);
}
F(QueryServiceObjectSecurity) {
    u32 what=U32(1);
    REQUIRE(-1,(what&8 ? 0x1000000u : 0) | (what&7 ? 0x20000u : 0));
    if (!what || (what&~15u) || !arg(c,4)) return fail(c,87);
    GUARD;
    u32 size=0;
    u8 *acl AUTO(release)=h->slot && (what&4) ?
        svc_read(h->slot->name,"VigilServiceDacl",3,&size) : NULL;
    if (acl && !acl_valid(acl,size)) return fail(c,1336);
    u32 sd[128]={0},n=0;
    u64 args[]={arg(c,0),acl ? what&~4u : what,(u64)sd,sizeof sd,(u64)&n};
    if (!guest_call(c,api_address("advapi32","GetKernelObjectSecurity"),5,args)) return 0;
    if (n<20 || n>sizeof sd) return fail(c,1338);
    if (acl) { sd[0]|=0x40000; sd[4]=n; }
    *P(u32,4)=n+size;
    if (!arg(c,2) || U32(3)<n+size) return fail(c,122);
    memcpy(P(void,2),sd,n);
    if (acl) memcpy(P(u8,2)+n,acl,size);
    return 1;
}
F(SetServiceObjectSecurity) {
    u32 what=U32(1);
    REQUIRE(-1,(what&8 ? 0x1000000u : 0) | (what&4 ? 0x40000u : 0) | (what&3 ? 0x80000u : 0));
    if (!what || (what&~15u) || !arg(c,2)) return fail(c,87);
    if (!h->slot || what!=4) return fail(c,unsupported("SetServiceObjectSecurity",50));
    u8 *sd=P(u8,2);
    if (sd[0]!=1 || !(sd[2]&4)) return fail(c,1338);
    u8 *acl;
    if (sd[3]&128) {
        u32 off;
        memcpy(&off,sd+16,4);
        if (off<20 || off>65536 || (off&3)) return fail(c,1338);
        acl=sd+off;
    } else acl=ptr_at(sd+(wow_on ? 4 : 8),3);
    if (!acl) return fail(c,unsupported("NULL DACL",50));
    u16 bytes;
    memcpy(&bytes,acl+2,2);
    if (!acl_valid(acl,bytes)) return fail(c,1336);
    GUARD;
    if (h->slot->deleted) return fail(c,1072);
    if (backend(h->slot->name)>=0) return fail(c,5);
    svc_write(h->slot->name,"VigilServiceDacl",3,acl,bytes);
    return 1;
}
// Một luồng ngủ theo sự kiện cho mọi đăng ký chưa hoàn tất trong tiến trình.
extern void thread_queue_apc(Obj *,u64,int,const u64 *);
typedef struct Watch {
    Handle *owner;
    Obj *thread;
    u8 *buf;
    u64 fn;
    u32 mask;
    struct Watch *next;
} Watch;
static Watch *watches;
static bool watching;
static pthread_mutex_t watch_mu=PTHREAD_MUTEX_INITIALIZER;
static void forget(Watch **link) {
    Watch *w=*link;
    *link=w->next;
    obj_put(w->thread);
    free(w);
}
static void cancel_notify(Handle *h) {
    pthread_mutex_lock(&watch_mu);
    for (Watch **p=&watches;*p;p=&(*p)->next) if ((*p)->owner==h) {
        forget(p);
        changed();
        break;
    }
    pthread_mutex_unlock(&watch_mu);
}
static bool deliver(Watch *w) {
    Slot *s=w->owner->slot;
    refresh(s);
    u32 hit=vsvc_notify(s->status.state,w->mask,s->deleted);
    if (!hit) return false;
    Status st=shown(s->status);
    u8 *base=w->buf+(wow_on ? 12 : 24);
    memset(base,0,4);
    memcpy(base+4,&st,36);
    memcpy(base+40,&hit,4);
    store_ptr(base+(wow_on ? 44 : 48),NULL);
    thread_queue_apc(w->thread,w->fn,1,(u64[]){(u64)w->buf});
    return true;
}
static void watch_worker(void *unused) {
    (void)unused;
    for (;;) {
        int guard AUTO(leave)=enter(now()+5000);
        pthread_mutex_lock(&watch_mu);
        u32 before=atomic_load(epoch);
        Watch **link=&watches;
        while (*link) {
            if (guard<0 || deliver(*link)) forget(link);
            else link=&(*link)->next;
        }
        i64 deadline=0;
        for (Watch *w=watches;w;w=w->next) {
            int id=backend(w->owner->slot->name);
            if (id<0 || w->owner->slot->status.state!=RUNNING) continue;
            i64 end=atomic_load(active_until+id);
            if (!deadline || end<deadline) deadline=end;
        }
        bool done=!watches;
        if (done) watching=false;
        pthread_mutex_unlock(&watch_mu);
        leave(&guard);
        if (done) return;
        if (deadline) { wait_change(before,deadline); continue; }
        syscall(SYS_futex,epoch,FUTEX_WAIT,before,NULL,NULL,0);
    }
}
AW(NotifyServiceStatusChange) {
    (void)w;
    Handle *h AUTO(drop)=get(c,-1,0);
    if (!h) return 6;
    if (!(h->rights & (h->slot ? QUERY_STATUS : ENUM_SERVICES))) return 5;
    u8 *buf=P(u8,2);
    if (!buf || !U32(1)) return 87;
    if (temporary(buf)) return unsupported("WOW SERVICE_NOTIFY",50);
    u32 version;
    memcpy(&version,buf,4);
    if (version!=2) return 87;
    u64 fn=(u64)ptr_at(buf,1);
    if (!fn) return 87;
    if (!h->slot) return U32(1)&~384u ? 87 : unsupported("SCM create/delete",50);
    if (U32(1)&~639u) return 87;
    int guard AUTO(leave)=enter(now()+5000);
    if (guard<0) return 1055;
    if (h->slot->status.type&3) return 87;
    if (h->slot->deleted) return 1072;
    Obj *thread=handle_get(~0ull-1,OBJ_THREAD);
    if (!thread) return 6;
    u32 err=0,count=0;
    pthread_mutex_lock(&watch_mu);
    for (Watch *p=watches;p;p=p->next) {
        if (p->owner==h || p->buf==buf) err=87;
        count++;
    }
    if (count>=SLOTS) err=8;
    if (!err) {
        Watch *item=calloc(1,sizeof *item);
        if (!item) err=8;
        else {
            *item=(Watch){h,thread,buf,fn,U32(1),watches};
            thread=NULL;
            watches=item;
            if (deliver(item)) forget(&watches);
            else if (watching) changed();
            else if (!(watching=thread_start_host(watch_worker,NULL))) {
                forget(&watches);
                err=8;
            }
        }
    }
    pthread_mutex_unlock(&watch_mu);
    obj_put(thread);
    return err;
}
