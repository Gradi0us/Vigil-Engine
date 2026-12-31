// rpcrt4: chuỗi địa chỉ, handle, và bộ đóng gói NDR cho mã do MIDL sinh. Không có đường truyền RPC ra ngoài tiến trình:
// lời gọi cần máy chủ thật ném đúng mã RPC_S_SERVER_UNAVAILABLE như Windows khi dịch vụ không chạy.
#include "nt_them_nhan2.h"

// @dll rpcrt4
static _Noreturn void rpc_raise(Cpu *c, u32 e) { K32("RaiseException", e, 1, 0, 0); process_exit(e); }
F(RpcRaiseException) { rpc_raise(c, U32(0)); } F(RpcExceptionFilter) { switch (U32(0)) { case 0xC0000005u: case 0x80000002u: case 0xC0000096u: case 0xC000001Du: case 0x80000003u: case 0xC00000FDu: case 0xC0000006u: return 0; } return 1; } F(I_RpcExceptionFilter) { return f_RpcExceptionFilter(c); }
// ======== chuỗi địa chỉ [mã@]giao thức:máy[cổng,tùy chọn] ========
AW(RpcStringBindingCompose) { char p[5][300], t[1600]; for (int i = 0; i < 5; i++) if (!str_in(arg(c, i), w, p[i], 300)) p[i][0] = 0; int k = snprintf(t, sizeof t, "%s%s%s%s%s", p[0], *p[0] ? "@" : "", p[1], *p[1] || *p[2] ? ":" : "", p[2]); if (*p[3] || *p[4]) snprintf(t + k, sizeof t - (size_t)k, "[%s%s%s]", p[3], *p[4] ? "," : "", p[4]); if (P(u64, 5)) { *P(u64, 5) = str_heap(t, w); if (!*P(u64, 5)) return 14; } return 0; }
static bool bind_split(char *s, char *o[5]) { static char nil[1]; for (int i = 0; i < 5; i++) o[i] = nil; char *a = strchr(s, '@'); if (a) { *a = 0; o[0] = s; s = a + 1; } char *q = strchr(s, ':'); if (!q) return false; *q = 0; o[1] = s; s = q + 1; o[2] = s; char *b = strchr(s, '['); if (b) { *b++ = 0; char *e = strchr(b, ']'); if (!e) return false; *e = 0; char *m = strchr(b, ','); if (m) *m++ = 0; if (!strncmp(b, "endpoint=", 9)) b += 9; o[3] = b; if (m) o[4] = m; } return true; }
AW(RpcStringBindingParse) { SARG(s, 0, 1600); char *o[5]; if (!s || !bind_split(s, o)) return 1700; for (int i = 0; i < 5; i++) if (P(u64, i + 1)) *P(u64, i + 1) = str_heap(o[i], w); return 0; }
static const char *const protos[] = { "ncalrpc", "ncacn_np", "ncacn_ip_tcp", "ncadg_ip_udp", "ncacn_http" }; static int proto(const char *s) { for (int i = 0; i < 5; i++) if (!strcmp(protos[i], s)) return i; return -1; }
static bool proto_shape(const char *s) { return !strncmp(s, "nca", 3); }
typedef struct { u32 magic, authn, authz, level, com_timeout; u64 call_timeout; Guid obj; char part[5][300]; bool server, dont_linger; } Bind; enum { B_MAGIC = 0x424E4431 };
static Bind *bnd(u64 h) { Bind *b = (Bind *)h; return h && !(h & 7) && b->magic == B_MAGIC ? b : NULL; }
AW(RpcBindingFromStringBinding) { SARG(s, 0, 1600); char *o[5]; if (!s || !bind_split(s, o)) return 1700; if (proto(o[1]) < 0) return proto_shape(o[1]) ? 1703 : 1704; Bind *b = calloc(1, sizeof *b); if (!b) return 14; b->magic = B_MAGIC; b->com_timeout = 5; for (int i = 0; i < 5; i++) snprintf(b->part[i], 300, "%s", o[i]); if (*o[0] && (u32)CALL("rpcrt4", "UuidFromStringA", (u64)o[0], (u64)&b->obj)) { free(b); return 1705; } *P(u64, 1) = (u64)b; return 0; } // PROTSEQ_NOT_SUPPORTED, INVALID_RPC_PROTSEQ, INVALID_STRING_UUID
AW(RpcBindingToStringBinding) {
    Bind *b = bnd(arg(c, 0));
    if (!b) return 1702;
    // Serialize the current object, not the original string captured before SetObject.
    const Guid *g = &b->obj;
    const Guid nil = {0};
    char id[38] = {0}, t[1600];
    if (memcmp(g, &nil, sizeof nil)) {
        snprintf(id, sizeof id, "%08x-%04x-%04x-%02x%02x-%02x%02x%02x%02x%02x%02x@",
            g->a, g->b, g->c, g->d[0], g->d[1], g->d[2], g->d[3],
            g->d[4], g->d[5], g->d[6], g->d[7]);
    }
    int k = snprintf(t, sizeof t, "%s%s:%s", id, b->part[1], b->part[2]);
    if (*b->part[3] || *b->part[4])
        snprintf(t + k, sizeof t - (size_t)k, "[%s%s%s]", b->part[3], *b->part[4] ? "," : "", b->part[4]);
    *P(u64, 1) = str_heap(t, w);
    return *P(u64, 1) ? 0 : 14;
}
F(RpcBindingFree) { Bind *b = P(u64, 0) ? bnd(*P(u64, 0)) : NULL; if (!b) return 1702; b->magic = 0; free(b); *P(u64, 0) = 0; return 0; } F(RpcBindingCopy) { Bind *b = bnd(arg(c, 0)), *n; if (!b) return 1702; n = malloc(sizeof *n); if (!n) return 14; *n = *b; *P(u64, 1) = (u64)n; return 0; } F(RpcBindingReset) { Bind *b = bnd(arg(c, 0)); if (!b) return 1702; b->part[3][0] = 0; return 0; }
F(RpcBindingInqObject) { Bind *b = bnd(arg(c, 0)); if (!b) return 1702; *P(Guid, 1) = b->obj; return 0; } F(RpcBindingSetObject) { Bind *b = bnd(arg(c, 0)); if (!b) return 1702; if (P(Guid, 1)) b->obj = *P(Guid, 1); else memset(&b->obj, 0, 16); return 0; }
// Per-binding metadata. BindingCopy snapshots these fields and Reset only drops the endpoint.
F(RpcBindingSetOption) {
    Bind *b = bnd(arg(c, 0));
    if (!b) return 1702;
    if (U32(1) >= 17) return 87;
    if (U32(1) == 12) b->call_timeout = arg(c, 2); // RPC_C_OPT_CALL_TIMEOUT
    else if (U32(1) == 13) b->dont_linger = arg(c, 2) != 0;
    else return 1764;
    return 0;
}
F(RpcBindingInqOption) {
    Bind *b = bnd(arg(c, 0));
    if (!b) return 1702;
    if (U32(1) >= 17) return 87;
    if (U32(1) != 12 && U32(1) != 13) return 1764; // RPC_S_CANNOT_SUPPORT
    if (!P(u64, 2)) return 87;
    *P(u64, 2) = U32(1) == 12 ? b->call_timeout : b->dont_linger ? 32 : 0;
    return 0;
}
F(RpcBindingServerFromClient) { *P(u64, 1) = 0; return 1725; }
static u64 set_auth(Cpu *c) { Bind *b = bnd(arg(c, 0)); if (!b) return 1702; if (U32(3) != 0 && U32(3) != 9 && U32(3) != 10 && U32(3) != 14 && U32(3) != 16 && U32(3) != ~0u) return 1747; b->level = U32(2); b->authn = U32(3); b->authz = U32(5); return 0; } F(RpcBindingSetAuthInfoA) { return set_auth(c); } F(RpcBindingSetAuthInfoW) { return set_auth(c); } F(RpcBindingSetAuthInfoExA) { return set_auth(c); } F(RpcBindingSetAuthInfoExW) { return set_auth(c); }
static u64 inq_auth(Cpu *c) { Bind *b = bnd(arg(c, 0)); if (!b) return 1702; if (!b->level) return 1746; if (P(u64, 1)) *P(u64, 1) = 0; if (P(u32, 2)) *P(u32, 2) = b->level; if (P(u32, 3)) *P(u32, 3) = b->authn; if (P(u64, 4)) *P(u64, 4) = 0; if (P(u32, 5)) *P(u32, 5) = b->authz; return 0; } F(RpcBindingInqAuthInfoA) { return inq_auth(c); } F(RpcBindingInqAuthInfoW) { return inq_auth(c); } F(RpcBindingInqAuthInfoExA) { return inq_auth(c); } F(RpcBindingInqAuthInfoExW) { return inq_auth(c); }
E2(RpcBindingInqAuthClient, 1746) E2(RpcBindingInqAuthClientEx, 1746) F(I_RpcBindingInqTransportType) { Bind *b = bnd(arg(c, 0)); if (!b) return 1702; *P(u32, 1) = b->part[1][3] == 'l' ? 4 : 1; return 0; } E1(I_RpcBindingInqLocalClientPID, 1725) F(RpcBindingVectorFree) { u64 *v = P(u64, 0) ? (u64 *)*P(u64, 0) : NULL; if (!v) return 87; for (u32 i = 0; i < *(u32 *)v; i++) { Bind *b = bnd(v[i + 1]); if (b) { b->magic = 0; free(b); } } proc_free(v); *P(u64, 0) = 0; return 0; }
// ======== phía máy chủ: đăng ký được, nhưng chỉ người trong tiến trình thấy ========
static struct { u64 spec, epv; } ifs[64]; static int if_n, ep_n, listening; static char eps[32][2][300]; static pthread_mutex_t rmu = PTHREAD_MUTEX_INITIALIZER;
static u64 reg_if(Cpu *c) { if (!arg(c, 0)) return 87; pthread_mutex_lock(&rmu); int i = 0; while (i < if_n && ifs[i].spec != arg(c, 0)) i++; if (i == 64) { pthread_mutex_unlock(&rmu); return 14; } ifs[i].spec = arg(c, 0); ifs[i].epv = arg(c, 2); if (i == if_n) if_n++; pthread_mutex_unlock(&rmu); return 0; } F(RpcServerRegisterIf) { return reg_if(c); } F(RpcServerRegisterIfEx) { return reg_if(c); } F(RpcServerRegisterIf2) { return reg_if(c); } F(RpcServerRegisterIf3) { return reg_if(c); }
static u64 unreg_if(Cpu *c) { u32 r = arg(c, 0) ? 1717 : 0; pthread_mutex_lock(&rmu); if (!arg(c, 0)) if_n = 0; for (int i = 0; i < if_n; i++) if (ifs[i].spec == arg(c, 0)) { ifs[i] = ifs[--if_n]; r = 0; break; } pthread_mutex_unlock(&rmu); return r; } F(RpcServerUnregisterIf) { return unreg_if(c); } F(RpcServerUnregisterIfEx) { return unreg_if(c); }
static u64 use_ep(Cpu *c, bool w, bool ep) { char p[300], e[300] = ""; if (!str_in(arg(c, 0), w, p, 300)) return 1704; if (ep && str_in(arg(c, 2), w, e, 300) && !*e) return 1706; if (proto(p) < 0) return proto_shape(p) ? 1703 : 1704; pthread_mutex_lock(&rmu); for (int i = 0; ep && i < ep_n; i++) if (!strcmp(eps[i][0], p) && !strcmp(eps[i][1], e)) { pthread_mutex_unlock(&rmu); return 1740; } if (ep_n == 32) { pthread_mutex_unlock(&rmu); return 14; } { strcpy(eps[ep_n][0], p); snprintf(eps[ep_n++][1], 300, "%s", e); } pthread_mutex_unlock(&rmu); return 0; } // DUPLICATE_ENDPOINT
AW(RpcServerUseProtseqEp) { return use_ep(c, w, true); } AW(RpcServerUseProtseqEpEx) { return use_ep(c, w, true); } AW(RpcServerUseProtseq) { return use_ep(c, w, false); }
static pthread_cond_t rpc_stopped=PTHREAD_COND_INITIALIZER;
static u64 listen_generation;
static u64 wait_listen(bool start,bool wait) {
    u32 status=0;
    pthread_mutex_lock(&rmu);
    if (start && listening) status=1713;
    else if (start && !ep_n) status=1720;
    else if (!start && !listening) status=1715;
    else {
        if (start) listening=1;
        u64 generation=listen_generation;
        while (wait && listening && generation==listen_generation)
            pthread_cond_wait(&rpc_stopped,&rmu);
    }
    pthread_mutex_unlock(&rmu);
    return status;
}
F(RpcServerListen) { return wait_listen(true,!U32(2)); }
F(RpcMgmtWaitServerListen) { return wait_listen(false,true); }
F(RpcMgmtStopServerListening) {
    if (arg(c,0)) return 1722;
    pthread_mutex_lock(&rmu);
    u32 status=listening?0:1715;
    if (listening) {
        listening=0;
        listen_generation++;
        pthread_cond_broadcast(&rpc_stopped);
    }
    pthread_mutex_unlock(&rmu);
    return status;
}
F(RpcMgmtIsServerListening) { return arg(c,0)?1722:wait_listen(false,false); }
F(RpcServerInqBindings) {
    if (!arg(c,0)) return 87;
    *P(u64,0)=0;
    pthread_mutex_lock(&rmu);
    int count=ep_n; // Các endpoint đã công bố không đổi.
    pthread_mutex_unlock(&rmu);
    if (!count) return 1718;
    u64 *v=proc_alloc(8+8ull*(u32)count,true);
    if (!v) return 14;
    *(u32 *)v=(u32)count;
    for (int i=0;i<count;i++) {
        Bind *b=calloc(1,sizeof *b);
        if (!b) {
            while (i>0) free((void *)v[i--]);
            proc_free(v);
            return 14;
        }
        b->magic=B_MAGIC;
        b->com_timeout=5;
        b->server=true;
        strcpy(b->part[1],eps[i][0]);
        strcpy(b->part[3],eps[i][1]);
        v[i+1]=(u64)b;
    }
    *P(u64,0)=(u64)v;
    return 0;
}
// Session-scoped endpoint metadata only. No pointers cross process boundaries.
#include <fcntl.h>
#include <sys/file.h>
#include <sys/mman.h>
typedef struct { u8 id[20]; Guid object; char ep[300], annotation[256]; u32 pid; u64 inode; } LocalEndpoint;
typedef struct { u32 count; LocalEndpoint entries[128]; } EpTable;
extern const char *vg_rpc_session(void);
static EpTable *ep_table;
static int ep_fd=-1;
#define local_eps (ep_table->entries)
#define local_ep_count (ep_table->count)
static u64 ep_inode(u32 pid) {
    char path[64]; struct stat st;
    snprintf(path,sizeof path,"/proc/%u",pid);
    return stat(path,&st) ? 0 : (u64)st.st_ino;
}
static bool ep_lock(void) {
    pthread_mutex_lock(&rmu);
    if (ep_fd<0) {
        const char *dir=vg_rpc_session();
        if (!dir) goto fail;
        int d=open(dir,O_RDONLY|O_DIRECTORY|O_CLOEXEC|O_NOFOLLOW);
        struct stat st;
        if (d<0) goto fail;
        int fd=-1;
        if (!fstat(d,&st) && st.st_uid==getuid() && !(st.st_mode&0022))
            fd=openat(d,"rpc-local-v3",O_CREAT|O_RDWR|O_CLOEXEC|O_NOFOLLOW,0600);
        close(d);
        if (fd<0) goto fail;
        if (fstat(fd,&st) || st.st_uid!=getuid() || !S_ISREG(st.st_mode) ||
            st.st_nlink!=1 || (st.st_size && st.st_size!=(off_t)sizeof(EpTable)) ||
            ftruncate(fd,sizeof(EpTable))) { close(fd); goto fail; }
        void *mem=mmap(NULL,sizeof(EpTable),PROT_READ|PROT_WRITE,MAP_SHARED,fd,0);
        if (mem==MAP_FAILED) {close(fd);goto fail;}
        ep_table=mem;ep_fd=fd;
    }
    if (flock(ep_fd,LOCK_EX)) goto fail;
    if (local_ep_count>128) local_ep_count=0;
    for (u32 i=0;i<local_ep_count;) {
        LocalEndpoint *e=local_eps+i;
        if (!e->inode || !memchr(e->ep,0,sizeof e->ep) || !memchr(e->annotation,0,sizeof e->annotation) || ep_inode(e->pid)!=e->inode)
            *e=local_eps[--local_ep_count];
        else i++;
    }
    return true;
fail:
    pthread_mutex_unlock(&rmu);
    return false;
}
static void ep_unlock(void) {
    if (ep_fd>=0) flock(ep_fd,LOCK_UN);
    pthread_mutex_unlock(&rmu);
}
static u64 local_ep_update(Cpu *c, bool replace, bool remove, bool wide) {
    char annotation[256]={0};
    if (!remove) str_in(arg(c,3),wide,annotation,sizeof annotation);
    annotation[sizeof annotation-1]=0;
    const u8 *spec=P(u8,0);
    const u64 *vec=P(u64,1);
    if (!spec || !vec) return 87;
    // x64 UUID_VECTOR has aligned pointers. Collapse duplicates before locking.
    Guid objects[128]={0};
    const u64 *obj=P(u64,2);
    u32 count=obj ? 0 : 1;
    if (obj) {
        u32 total=*(const u32 *)obj;
        if (!total || total>128) return 1764;
        for (u32 i=0;i<total;i++) {
            const Guid *g=(const Guid *)obj[i+1];
            if (!g) return 1764;
            u32 j=0;
            while (j<count && memcmp(objects+j,g,sizeof(Guid))) j++;
            if (j==count) objects[count++]=*g;
        }
    }
    u32 n=*(const u32 *)vec;
    if (!n || n>32) return 87;
    Bind *bindings[32];
    for (u32 i=0;i<n;i++) {
        Bind *b=bnd(vec[i+1]);
        if (!b) return 1702;
        if (strcmp(b->part[1],"ncalrpc") || *b->part[2] || !*b->part[3]) return 1753;
        bindings[i]=b;
    }
    u32 status=0, pid=(u32)getpid();
    u64 inode=ep_inode(pid);
    if (!inode || !ep_lock()) return 1722;
    bool drop[128]={0}, unique[32];
    u32 retained=local_ep_count, adding=0;
    for (u32 i=0;i<n;i++) {
        unique[i]=true;
        for (u32 j=0;j<i;j++) if (!strcmp(bindings[i]->part[3],bindings[j]->part[3])) unique[i]=false;
        if (unique[i]) adding+=count;
    }
    for (u32 k=0;k<local_ep_count;k++) {
        LocalEndpoint *e=local_eps+k;
        if (memcmp(e->id,spec+4,20)) continue;
        u32 j=0;
        while (j<count && memcmp(objects+j,&e->object,sizeof(Guid))) j++;
        if (j==count) continue;
        drop[k]=replace;
        for (u32 i=0;i<n;i++) if (!strcmp(e->ep,bindings[i]->part[3])) drop[k]=true;
        if (drop[k]) retained--;
    }
    if (!remove && retained+adding>128) status=14;
    else if (remove && retained==local_ep_count) status=1752;
    else {
        u32 dst=0;
        for (u32 k=0;k<local_ep_count;k++) if (!drop[k]) {
            if (dst!=k) local_eps[dst]=local_eps[k];
            dst++;
        }
        if (!remove) for (u32 i=0;i<n;i++) if (unique[i]) for (u32 j=0;j<count;j++) {
            LocalEndpoint *e=&local_eps[dst++];
            memcpy(e->id,spec+4,20);
            e->object=objects[j];
            e->pid=pid; e->inode=inode;
            strcpy(e->ep,bindings[i]->part[3]);
            strcpy(e->annotation,annotation);
        }
        local_ep_count=dst;
    }
    ep_unlock();
    return status;
}
AW(RpcEpRegister) { return local_ep_update(c,true,false,w); }
AW(RpcEpRegisterNoReplace) { return local_ep_update(c,false,false,w); }
F(RpcEpUnregister) { return local_ep_update(c,false,true,false); }
// Local endpoint map snapshots. No file lock across client calls, and no
// pointers are copied into the session file or accepted from foreign queries.
typedef struct EpQuery {
    struct EpQuery *next;
    u32 index, count;
    LocalEndpoint entries[];
} EpQuery;
static EpQuery *queries;
static bool ep_matches(const u8 *id,const u8 *requested,u32 option) {
    if (memcmp(id,requested,16)) return false;
    u16 ver[2], want[2];
    memcpy(ver,id+16,4);
    memcpy(want,requested+16,4);
    switch (option) {
    case 1: return true;
    case 2: return ver[0]==want[0] && ver[1]>=want[1];
    case 3: return ver[0]==want[0] && ver[1]==want[1];
    case 4: return ver[0]==want[0];
    case 5: return ver[0]<want[0] || (ver[0]==want[0] && ver[1]<=want[1]);
    default: return false;
    }
}
F(RpcMgmtEpEltInqBegin) {
    u32 type=U32(1), option=U32(3);
    const u8 *id=P(u8,2);
    const Guid *object=P(Guid,4);
    u64 *out=P(u64,5);
    if (!out) return 87;
    *out=0;
    if (arg(c,0)) {
        Bind *b=bnd(arg(c,0));
        if (!b) return 1702;
        if (strcmp(b->part[1],"ncalrpc") || *b->part[2]) return 1722;
    }
    if (type>3 || ((type&1) && !id) || ((type&2) && !object)) return 87;
    if ((type&1) && (option<1 || option>5)) return 1756;
    if (!ep_lock()) return 1722;
    EpQuery *q=calloc(1,sizeof *q+local_ep_count*sizeof(LocalEndpoint));
    if (!q) {ep_unlock();return 14;}
    for (u32 i=0;i<local_ep_count;i++) {
        LocalEndpoint *e=local_eps+i;
        if ((type&1) && !ep_matches(e->id,id,option)) continue;
        if ((type&2) && memcmp(object,&e->object,sizeof(Guid))) continue;
        q->entries[q->count++]=*e;
    }
    q->next=queries;
    queries=q;
    ep_unlock();
    *out=(u64)q;
    return 0;
}
AW(RpcMgmtEpEltInqNext) {
    if (!arg(c,1)) return 87;
    pthread_mutex_lock(&rmu);
    EpQuery *q=queries;
    while (q && (u64)q!=arg(c,0)) q=q->next;
    if (!q || q->index==q->count) {
        pthread_mutex_unlock(&rmu);
        return q ? 1772 : 87;
    }
    LocalEndpoint entry=q->entries[q->index++];
    pthread_mutex_unlock(&rmu);
    Bind *b=NULL;
    if (arg(c,2)) {
        b=calloc(1,sizeof *b);
        if (!b) return 14;
        b->magic=B_MAGIC;
        b->com_timeout=5;
        strcpy(b->part[1],"ncalrpc");
        strcpy(b->part[3],entry.ep);
    }
    if (arg(c,4)) {
        u64 annotation=str_heap(entry.annotation,w);
        if (!annotation) {free(b);return 14;}
        *P(u64,4)=annotation;
    }
    memcpy(P(u8,1),entry.id,20);
    if (b) *P(u64,2)=(u64)b;
    if (arg(c,3)) *P(Guid,3)=entry.object;
    return 0;
}
F(RpcMgmtEpEltInqDone) {
    u64 *handle=P(u64,0);
    if (!handle) return 87;
    pthread_mutex_lock(&rmu);
    EpQuery **link=&queries;
    while (*link && (u64)*link!=*handle) link=&(*link)->next;
    EpQuery *q=*link;
    if(q) *link=q->next;
    pthread_mutex_unlock(&rmu);
    if (!q) return 87;
    *handle=0;
    free(q);
    return 0;
}
F(RpcEpResolveBinding) {
    Bind *b=bnd(arg(c,0));
    if (!b) return 1702;
    if (*b->part[3]) return 0;
    Guid nil={0};
    if (!arg(c,1) || strcmp(b->part[1],"ncalrpc") || *b->part[2]) return 1753;
    u32 status=1753;
    const u8 *id=P(u8,1)+4;
    u16 requested;
    memcpy(&requested,id+18,sizeof requested);
    if (!ep_lock()) return 1722;
    // Prefer an explicit object mapping. A nil object registration is a fallback.
    for (int pass=0;pass<2 && status;pass++) {
        if (pass && !memcmp(&b->obj,&nil,sizeof nil)) break;
        const Guid *target=pass ? &nil : &b->obj;
        for (u32 k=0;k<local_ep_count;k++) {
            const LocalEndpoint *e=local_eps+k;
            u16 minor;
            memcpy(&minor,e->id+18,sizeof minor);
            if (memcmp(e->id,id,18) || minor<requested || memcmp(&e->object,target,sizeof nil)) continue;
            strcpy(b->part[3],e->ep);
            status=0;
            break;
        }
    }
    ep_unlock();
    return status;
}
E2(RpcServerRegisterAuthInfo, 0) AW(RpcServerInqDefaultPrincName) { u16 t[260]; char s[300]; u32 n = 260; ADV("GetUserNameW", (u64)t, (u64)&n); w2a(t, -1, s, sizeof s); *P(u64, 1) = str_heap(s, w); return 0; } E1(RpcMgmtSetServerStackSize, 0) E1(RpcMgmtSetAuthorizationFn, 0) E1(RpcMgmtEnableIdleCleanup, 0)
F(RpcMgmtSetComTimeout) {
    Bind *b = bnd(arg(c, 0));
    if (!b) return 1702;
    if (U32(1) > 10) return 1709;
    b->com_timeout = U32(1);
    return 0;
}
F(RpcMgmtInqComTimeout) {
    Bind *b = bnd(arg(c, 0));
    if (!b) return 1702;
    if (!P(u32, 1)) return 87;
    *P(u32, 1) = b->com_timeout;
    return 0;
}
E1(RpcMgmtSetCancelTimeout, 0) E1(RpcMgmtInqIfIds, 1722) E1(RpcMgmtInqStats, 1722) E1(RpcMgmtStatsVectorFree, 0)
AW(RpcNetworkIsProtseqValid) { SARG(s, 0, 100); return !s || !proto_shape(s) ? 1704 : proto(s) < 0 ? 1703 : 0; } AW(RpcNetworkInqProtseqs) { u64 *v = proc_alloc(8 + 5 * 8, true); *(u32 *)v = 5; for (int i = 0; i < 5; i++) v[i + 1] = str_heap(protos[i], w); *P(u64, 0) = (u64)v; return 0; } static u64 pv_free(Cpu *c) { u64 *v = P(u64, 0) ? (u64 *)*P(u64, 0) : NULL; if (v) { for (u32 i = 0; i < *(u32 *)v; i++) proc_free((void *)v[i + 1]); proc_free(v); *P(u64, 0) = 0; } return 0; } F(RpcProtseqVectorFreeA) { return pv_free(c); } F(RpcProtseqVectorFreeW) { return pv_free(c); }
F(RpcObjectSetType) { return 0; } F(RpcIfInqId) { memcpy(P(void, 1), P(u8, 0) + 4, 20); return 0; } E1(RpcImpersonateClient, 1725) E1(RpcRevertToSelf, 1725) E1(RpcRevertToSelfEx, 1725) E1(I_RpcGetCurrentCallHandle, 0) E1(RpcCancelThread, 5) E1(RpcCancelThreadEx, 5) E1(RpcSsDontSerializeContext, 0) F(RpcSsDestroyClientContext) { if (P(u64, 0)) *P(u64, 0) = 0; return 0; } F(RpcSmDestroyClientContext) { if (P(u64, 0)) *P(u64, 0) = 0; return 0; }
AW(DceErrorInqText) { char t[256]; u32 n = (u32)K32("FormatMessageA", 0x1200, 0, U32(0), 0, (u64)t, 256, 0); if (!n) snprintf(t, sizeof t, "Unknown error"); str_put(arg(c, 1), 256, t, w); return n ? 0 : 87; } F(I_UuidCreate) { return CALL("rpcrt4", "UuidCreate", arg(c, 0)); }
E1(RpcErrorStartEnumeration, 1168) E1(RpcErrorGetNextRecord, 87) E1(RpcErrorEndEnumeration, 0) E1(RpcErrorSaveErrorInfo, 87) E1(RpcErrorLoadErrorInfo, 87) F(TowerConstruct) { return 1703; } F(TowerExplode) { return 87; }
// ======== lời gọi không đồng bộ ========
F(RpcAsyncInitializeHandle) { u8 *a = P(u8, 0); if (!a || U32(1) < 112) return 87; memset(a, 0, 112); wr4(a, 112); wr4(a + 4, 0x43595341); return 0; } static u32 as(u64 p) { return p && rd4((u8 *)p + 4) == 0x43595341 ? 0 : 1914; } F(RpcAsyncGetCallStatus) { u32 e = as(arg(c, 0)); return e ? e : 1722; } F(RpcAsyncCompleteCall) { u32 e = as(arg(c, 0)); return e ? e : 1722; } F(RpcAsyncAbortCall) { u32 e = as(arg(c, 0)); return e ? e : 0; } F(RpcAsyncCancelCall) { u32 e = as(arg(c, 0)); return e ? e : 0; }
#define f_RpcInitializeAsyncHandle f_RpcAsyncInitializeHandle
#define f_RpcGetAsyncCallStatus f_RpcAsyncGetCallStatus
#define f_RpcCompleteAsyncCall f_RpcAsyncCompleteCall
#define f_RpcAbortAsyncCall f_RpcAsyncAbortCall
#define f_RpcCancelAsyncCall f_RpcAsyncCancelCall
E1(I_RpcAbortAsyncCall, 1914) E1(I_RpcAsyncAbortCall, 1914) E1(I_RpcAsyncSetHandle, 1914)
// ======== bộ đệm và đường truyền ========
F(I_RpcAllocate) { return (u64)proc_alloc(U32(0), true); } F(I_RpcFree) { if (arg(c, 0)) proc_free(P(void, 0)); return 0; } F(I_RpcGetBuffer) { u8 *m = P(u8, 0); u64 b = (u64)proc_alloc(rd4(m + 24) + 16ull, true); wr8(m + 16, b); return b ? 0 : 14; } F(I_RpcFreeBuffer) { u8 *m = P(u8, 0); if (rd8(m + 16)) proc_free((void *)rd8(m + 16)); wr8(m + 16, 0); return 0; } E1(I_RpcSend, 1722) E1(I_RpcReceive, 1722) E1(I_RpcSendReceive, 1722) E1(I_RpcNegotiateTransferSyntax, 1722)
F(NdrOleAllocate) { return CALL("ole32", "CoTaskMemAlloc", arg(c, 0)); } F(NdrOleFree) { CALL("ole32", "CoTaskMemFree", arg(c, 0)); return 0; }
// ======== NDR ========
// MIDL_STUB_MESSAGE theo rpcndr.h, x64
typedef struct { u8 *rpc, *buf, *start, *end, *mark; u32 len, memsize; u8 *mem; u8 client, pad; u16 fl2; u32 reuse; u64 all_ctx, pq; u32 ignore, p0; u8 *ptrmark; u8 corr, ufl; u16 uniq; u32 p1; u64 max; u32 off, actual; u64 alloc, free_; u8 *stack; u64 pres, trans, saved; u8 *desc; u64 full; u32 ref, ptrlen; u32 bits, dest; u64 pdest, savedctx; i32 param, p2; u64 channel; } Msg;
_Static_assert(__builtin_offsetof(Msg, max) == 104 && __builtin_offsetof(Msg, desc) == 168 && __builtin_offsetof(Msg, channel) == 224, "MIDL_STUB_MESSAGE");
static u32 fc_size(u8 f) { switch (f) { case 1: case 2: case 3: case 4: return 1; case 5: case 6: case 7: case 0x0D: return 2; case 8: case 9: case 0x0A: case 0x0E: case 0x10: return 4; case 0x0B: case 0x0C: case 0xB8: case 0xB9: return 8; } return 0; }
static u64 msg_alloc(Cpu *c, Msg *m, u64 n) { u64 p = m->alloc ? guest_call(c, m->alloc, 1, &n) : (u64)proc_alloc(n, true); if (!p) rpc_raise(c, 14); memset((void *)p, 0, n); return p; }
static void msg_free(Cpu *c, Msg *m, u64 p) { if (!p) return; if (m->free_) guest_call(c, m->free_, 1, &p); else proc_free((void *)p); }
static void need(Cpu *c, Msg *m, u64 n) { u8 *e = m->end ? m->end : m->start + rd4(m->rpc + 24); if (n > (u64)(e - m->buf) || m->buf > e) rpc_raise(c, 1783); } // RPC_X_BAD_STUB_DATA
static void align_(Msg *m, u32 a, bool wr) { while ((u64)(m->buf - m->start) & (a - 1)) { if (wr) *m->buf = 0; m->buf++; } }
// số phần tử theo mô tả tương quan 4 byte
static u64 conf(Cpu *c, Msg *m, const u8 *mem, const u8 *f) { u8 k = f[0] & 0xf0, op = f[1]; i16 o = (i16)rd2(f + 2); if (k == 0x40) return (u32)f[1] << 16 | rd2(f + 2); if (op == 0x59) { u64 fn = rd8(m->desc + 48); if (!fn) rpc_raise(c, 1783); guest_call(c, *(u64 *)(fn + 8ull * (u16)o), 1, (u64[]){ (u64)m }); return m->max; } const u8 *b = k == 0x20 ? m->stack : k == 0x10 ? mem : m->mem ? m->mem : mem; if (!b) return m->max; b += o; if (op == 0x54) b = (u8 *)rd8(b); if (!b) return 0; u64 v; switch (f[0] & 15) { case 1: case 2: case 4: v = *b; break; case 3: v = (u64)(i64)(i8)*b; break; case 5: case 7: case 0xD: v = rd2(b); break; case 6: v = (u64)(i64)(i16)rd2(b); break; case 0xB: v = rd8(b); break; default: v = rd4(b); } if (op == 0x55) v /= 2; else if (op == 0x56) v *= 2; else if (op == 0x57) v++; else if (op == 0x58) v--; return v; }
enum { SIZE, PUT, GET, FREE };
static void ndr(Cpu *c, Msg *m, u8 **pm, u8 *f, int op, bool body);
static void raw(Cpu *c, Msg *m, u8 *p, u64 n, u32 a, int op) { if (op == SIZE) { m->len = (m->len + a - 1) & ~(a - 1); m->len += (u32)n; } else if (op == PUT) { align_(m, a, true); need(c, m, n); memcpy(m->buf, p, n); m->buf += n; } else if (op == GET) { align_(m, a, false); need(c, m, n); if (p) memcpy(p, m->buf, n); m->buf += n; } }
static u32 word4(Cpu *c, Msg *m, u32 v, int op) { raw(c, m, (u8 *)&v, 4, 4, op); return v; }
static void base(Cpu *c, Msg *m, u8 *p, u8 t, int op) { u32 n = fc_size(t); if (!n) rpc_raise(c, 1766); if (t == 0xB8 || t == 0xB9) { u32 v = p && op == PUT ? rd4(p) : 0; raw(c, m, (u8 *)&v, 4, 4, op); if (op == GET) wr8(p, t == 0xB8 ? (u64)(i64)(i32)v : v); return; } raw(c, m, p, n, n, op); }
static u32 mem_size(const u8 *f) { switch (f[0]) { case 0x15: case 0x16: case 0x17: case 0x18: case 0x19: case 0x1A: case 0x1D: return rd2(f + 2); case 0x1E: return rd4(f + 2); case 0x11: case 0x12: case 0x13: case 0x14: case 0x2F: return 8; case 0xB7: return fc_size(f[1] & 15); case 0x26: return rd2(f + 2); case 0x29: return 2u * rd2(f + 2); } return fc_size(f[0]); }
static u32 pre_size(const u8 *f) { return f[0] == 0x17 || f[0] == 0x18 || f[0] == 0x19 || f[0] == 0x2F ? 0 : mem_size(f); } // cỡ cấp trước; vật cỡ đổi được thì chờ đọc số phần tử
static void pointer(Cpu *c, Msg *m, u8 **slot, u8 *f, int op, bool embedded) { // con trỏ: 4 byte số hiệu rồi tới vật được trỏ
    u8 t = f[0], at = f[1]; u8 *to; u8 simple[2]; if (at & 8) { simple[0] = f[2]; simple[1] = 0x5B; to = simple; } else to = f + 2 + (i16)rd2(f + 2); (void)embedded;
    if (op == FREE) { if (!*slot) return; if (at & 16) { u8 *q = (u8 *)rd8(*slot); if (q) pointer(c, m, &q, to, op, false); } else if (!(at & 8)) ndr(c, m, slot, to, op, false); if (!(at & 6)) { msg_free(c, m, (u64)*slot); *slot = NULL; } return; }
    if (t != 0x11) { u32 id = op == GET ? 0 : *slot ? 0x20000 + 4u * m->uniq++ : 0; id = word4(c, m, id, op); if (op == GET ? !id : !*slot) { if (op == GET) *slot = NULL; return; } } else if (op != GET && !*slot) rpc_raise(c, 1780); // RPC_X_NULL_REF_POINTER
    if (at & 16) { u8 **q = (u8 **)*slot; if (op == GET && !q) { q = (u8 **)msg_alloc(c, m, 8); *slot = (u8 *)q; } ndr(c, m, q, to, op, false); return; } if (op == GET && (at & 8 || pre_size(to)) && !*slot) *slot = (u8 *)msg_alloc(c, m, at & 8 ? fc_size(f[2]) : pre_size(to)); if (at & 8) base(c, m, *slot, f[2], op); else ndr(c, m, slot, to, op, false); }
// bố cục con trỏ của cấu trúc phẳng và mảng (FC_PP): mỗi mục { lệch nhớ, lệch bộ đệm, mô tả con trỏ 4 byte }
static u8 *layout(Cpu *c, Msg *m, u8 *mem, u8 *f, u64 count, int op) { if (*f != 0x4B) return f; f += 2; while (*f != 0x5B) { u32 rep = 1, inc = 0, n, base_ = 0; if (*f == 0x46) { n = 1; f += 2; } else if (*f == 0x47 || *f == 0x48) { bool fix = *f == 0x47; if (fix) { rep = rd2(f + 2); f += 4; } else { rep = (u32)count; f += 2; } inc = rd2(f); base_ = rd2(f + 2); n = rd2(f + 4); f += 6; } else rpc_raise(c, 1766); (void)base_; for (u32 r = 0; r < rep; r++) for (u32 i = 0; i < n; i++) { u8 *e = f + 8 * i, *s = mem + rd2(e) + r * inc; if (op == GET) wr8(s, 0); pointer(c, m, (u8 **)(void *)s, e + 4, op, true); } f += 8 * n; } return f + 1; }
static u8 *fields(Cpu *c, Msg *m, u8 *mem, u8 *f, u8 *pl, int op, int phase) { u32 at = 0; for (;; f++) { u8 t = *f; if (t == 0x5B) return f; if (t == 0x5C) continue; if (t >= 0x37 && t <= 0x39) { u32 a = 2u << (t - 0x37); at = (at + a - 1) & ~(a - 1); continue; } if (t >= 0x3D && t <= 0x43) { at += t - 0x3Cu; continue; }
        if (t == 0x36) { if (!phase) { u32 id = op == GET ? 0 : rd8(mem + at) ? 0x20000 + 4u * m->uniq++ : 0; if (op != FREE) { id = word4(c, m, id, op); if (op == GET) wr8(mem + at, id); } } else if (rd8(mem + at)) { u8 d[4]; memcpy(d, pl, 4); u8 *q = (u8 *)rd8(mem + at); if (op == GET) q = NULL; u8 *real = pl; u8 *to = real[1] & 8 ? NULL : real + 2 + (i16)rd2(real + 2); if (op == FREE) pointer(c, m, (u8 **)(void *)(mem + at), real, op, true); else if (to) { if (op == GET && pre_size(to)) q = (u8 *)msg_alloc(c, m, pre_size(to)); ndr(c, m, &q, to, op, false); if (op == GET) wr8(mem + at, (u64)q); } else { if (op == GET) q = (u8 *)msg_alloc(c, m, fc_size(real[2])); base(c, m, q, real[2], op); if (op == GET) wr8(mem + at, (u64)q); } } if (phase) pl += 4; at += 8; continue; }
        if (t == 0x4C) { u8 *to = f + 2 + (i16)rd2(f + 2); at += f[1]; u8 *q = mem + at; if (!phase) ndr(c, m, &q, to, op, true); at += mem_size(to); f += 3; continue; } u32 n = fc_size(t); if (!n) rpc_raise(c, 1766); if (!phase && op != FREE) base(c, m, mem + at, t, op); at += n; } }
static void ndr(Cpu *c, Msg *m, u8 **pm, u8 *f, int op, bool body) {
    u8 t = f[0]; if (op == FREE && !*pm) return; switch (t) {
        case 0x11: case 0x12: case 0x13: case 0x14: pointer(c, m, pm, f, op, body); return;
        case 0x15: case 0x16: { u32 n = rd2(f + 2); if (op == GET && !*pm) *pm = (u8 *)msg_alloc(c, m, n); if (op != FREE) raw(c, m, *pm, n, f[1] + 1u, op); if (t == 0x16) layout(c, m, *pm, f + 4, 1, op); return; }
        case 0x1A: { u32 n = rd2(f + 2); i16 po = (i16)rd2(f + 6); if (rd2(f + 4)) rpc_raise(c, 1764); if (op == GET && !*pm) *pm = (u8 *)msg_alloc(c, m, n); if (op != FREE) raw(c, m, *pm, 0, f[1] + 1u, op); u8 *keep = m->mem; m->mem = *pm; u8 *pl = po ? f + 6 + po : NULL; fields(c, m, *pm, f + 8, pl, op, 0); if (pl) fields(c, m, *pm, f + 8, pl, op, 1); m->mem = keep; return; }
        case 0x1B: { u32 es = rd2(f + 2); u64 k = op == GET ? 0 : conf(c, m, *pm, f + 4); if (op != FREE) k = word4(c, m, (u32)k, op); if (k * es > 0x7fffffff) rpc_raise(c, 1734); if (op == GET) { need(c, m, k * es); if (!*pm) *pm = (u8 *)msg_alloc(c, m, k * es + 1); } m->max = k; if (op != FREE) raw(c, m, *pm, k * es, f[1] + 1u, op); layout(c, m, *pm, f + 8, k, op); return; }
        case 0x1C: { u32 es = rd2(f + 2); u64 k = op == GET ? 0 : conf(c, m, *pm, f + 4), v = op == GET ? 0 : conf(c, m, *pm, f + 8); if (op == FREE) { layout(c, m, *pm, f + 12, v, op); return; } k = word4(c, m, (u32)k, op); word4(c, m, 0, op); v = word4(c, m, (u32)v, op); if (v > k || k * es > 0x7fffffff) rpc_raise(c, 1734); if (op == GET && !*pm) *pm = (u8 *)msg_alloc(c, m, k * es + 1); raw(c, m, *pm, v * es, f[1] + 1u, op); layout(c, m, *pm, f + 12, v, op); return; }
        case 0x1D: case 0x1E: { u32 n = t == 0x1D ? rd2(f + 2) : rd4(f + 2); if (op == GET && !*pm) *pm = (u8 *)msg_alloc(c, m, n); if (op != FREE) raw(c, m, *pm, n, f[1] + 1u, op); layout(c, m, *pm, f + (t == 0x1D ? 4 : 6), 1, op); return; }
        case 0x17: case 0x18: { u32 n = rd2(f + 2); u8 *a = f + 4 + (i16)rd2(f + 4); if (*a == 0x22 || *a == 0x25) rpc_raise(c, 1764); u32 es = rd2(a + 2); u8 *keep = m->mem; m->mem = *pm; u64 k = op == GET ? 0 : conf(c, m, *pm, a + 4); if (op != FREE) k = word4(c, m, (u32)k, op); if (k * es > 0x7fffffff) rpc_raise(c, 1734); if (op == GET) { need(c, m, k * es); if (!*pm) *pm = (u8 *)msg_alloc(c, m, n + k * es); } if (op != FREE) raw(c, m, *pm, n + k * es, f[1] + 1u, op); if (t == 0x18) layout(c, m, *pm, f + 6, k, op); m->mem = keep; return; }
        case 0x22: case 0x25: case 0x26: case 0x29: { if (op == FREE) return; u32 es = t == 0x22 || t == 0x26 ? 1 : 2; bool cf = t < 0x26; u32 n = 0; if (op != GET) n = (u32)(es == 1 ? strlen((char *)*pm) : wlen((u16 *)*pm)) + 1; u32 mx = cf ? f[1] == 0x44 && op != GET ? (u32)conf(c, m, *pm, f + 2) : n : rd2(f + 2); if (cf) mx = word4(c, m, mx, op); if (word4(c, m, 0, op) && op == GET) rpc_raise(c, 1783); n = word4(c, m, n, op); if (n > mx || (u64)mx * es > 0x7fffffff) rpc_raise(c, 1783); if (op == GET) { need(c, m, (u64)n * es); if (!n || (es == 1 ? m->buf[n - 1] : rd2(m->buf + 2 * (n - 1)))) rpc_raise(c, 1783); if (!*pm) *pm = (u8 *)msg_alloc(c, m, (u64)mx * es); } raw(c, m, *pm, (u64)n * es, es, op); return; }
        case 0x2F: { // con trỏ giao diện: cùng tiến trình nên gói bằng luồng của CoMarshalInterface
            if (op == FREE) { u64 o = (u64)*pm; if (o) com_call((void *)o, 2, 0, NULL); *pm = NULL; return; } Guid iid; if (f[1] == 0x5A) memcpy(&iid, f + 2, 16); else { u64 q = conf(c, m, *pm, f + 2); memcpy(&iid, q > 0x10000 ? (void *)q : f + 2, 16); } u64 st = 0, hg = 0; if (op != GET) { u32 id = word4(c, m, *pm ? 0x20000 + 4u * m->uniq++ : 0, op), n = 0; if (!id && op == PUT) return; if (!*pm) return; if (CALL("ole32", "CreateStreamOnHGlobal", 0, 1, (u64)&st) & 0x80000000u) rpc_raise(c, 14); if ((u32)CALL("ole32", "CoMarshalInterface", st, (u64)&iid, (u64)*pm, m->dest, m->pdest, 0) >> 31) { com_call((void *)st, 2, 0, NULL); rpc_raise(c, 1766); } CALL("ole32", "GetHGlobalFromStream", st, (u64)&hg); u64 pos = 0; com_call((void *)st, 5, 3, (u64[]){ 0, 1, (u64)&pos }); n = (u32)pos; u64 g = K32("GlobalLock", hg); word4(c, m, n, op); word4(c, m, n, op); if (op == SIZE) { u64 z = 0; com_call((void *)st, 5, 3, (u64[]){ 0, 0, (u64)&z }); CALL("ole32", "CoReleaseMarshalData", st); } raw(c, m, (u8 *)g, n, 1, op); K32("GlobalUnlock", hg); com_call((void *)st, 2, 0, NULL); return; }
            u32 id = word4(c, m, 0, op); *pm = NULL; if (!id) return; word4(c, m, 0, op); u32 n = word4(c, m, 0, op); need(c, m, n); u64 w = 0; CALL("ole32", "CreateStreamOnHGlobal", 0, 1, (u64)&st); com_call((void *)st, 4, 3, (u64[]){ (u64)m->buf, n, (u64)&w }); m->buf += n; com_call((void *)st, 5, 3, (u64[]){ 0, 0, 0 }); u64 o = 0; u32 hr = (u32)CALL("ole32", "CoUnmarshalInterface", st, (u64)&iid, (u64)&o); com_call((void *)st, 2, 0, NULL); if (hr >> 31) rpc_raise(c, hr); *pm = (u8 *)o; return; }
        case 0xB7: { u8 b = f[1] & 15; if (op == GET && !*pm) *pm = (u8 *)msg_alloc(c, m, fc_size(b)); if (op != FREE) base(c, m, *pm, b, op); if (op == GET) { i64 v = fc_size(b) == 1 ? **pm : fc_size(b) == 2 ? rd2(*pm) : (i64)(i32)rd4(*pm); if (v < (i64)(i32)rd4(f + 2) || v > (i64)(i32)rd4(f + 6)) rpc_raise(c, 1734); } return; } }
    if (fc_size(t)) { if (op == GET && !*pm) *pm = (u8 *)msg_alloc(c, m, fc_size(t)); if (op != FREE) base(c, m, *pm, t, op); return; } rpc_raise(c, 1764); } // RPC_S_CANNOT_SUPPORT: hợp, transmit_as, user_marshal
static u64 f_n_put(Cpu *c) { u8 *p = P(u8, 1); ndr(c, P(Msg, 0), &p, P(u8, 2), PUT, false); return 0; } static u64 f_n_size(Cpu *c) { u8 *p = P(u8, 1); ndr(c, P(Msg, 0), &p, P(u8, 2), SIZE, false); return 0; } static u64 f_n_free(Cpu *c) { u8 *p = P(u8, 1); ndr(c, P(Msg, 0), &p, P(u8, 2), FREE, false); return 0; }
static u64 f_n_get(Cpu *c) { u8 **pp = P(u8 *, 1); if (U32(3) & 0xff) *pp = NULL; ndr(c, P(Msg, 0), pp, P(u8, 2), GET, false); return 0; } static u64 f_n_mem(Cpu *c) { Msg *m = P(Msg, 0); m->memsize += mem_size(P(u8, 1)); return m->memsize; } static u64 f_n_bad(Cpu *c) { rpc_raise(c, 1764); }
F(NdrSimpleTypeMarshall) { base(c, P(Msg, 0), P(u8, 1), (u8)U32(2), PUT); return 0; } F(NdrSimpleTypeUnmarshall) { base(c, P(Msg, 0), P(u8, 1), (u8)U32(2), GET); return 0; } F(NdrRangeUnmarshall) { return f_n_get(c); }
F(NdrClientInitializeNew) { u8 *r = P(u8, 0); Msg *m = P(Msg, 1); u8 *d = P(u8, 2); memset(m, 0, sizeof *m); memset(r, 0, 80); m->rpc = r; m->client = 1; m->desc = d; m->alloc = rd8(d + 8); m->free_ = rd8(d + 16); wr4(r + 8, 0x10); wr4(r + 28, U32(3) | 0x8000); wr8(r + 40, rd8(d)); return 0; }
F(NdrServerInitializeNew) { u8 *r = P(u8, 0); Msg *m = P(Msg, 1); u8 *d = P(u8, 2); memset(m, 0, sizeof *m); m->rpc = r; m->desc = d; m->alloc = rd8(d + 8); m->free_ = rd8(d + 16); m->buf = m->start = (u8 *)rd8(r + 16); m->end = m->start + rd4(r + 24); return (u64)m; }
F(NdrGetBuffer) { Msg *m = P(Msg, 0); wr4(m->rpc + 24, U32(1)); u64 b = (u64)proc_alloc(U32(1) + 16ull, true); wr8(m->rpc + 16, b); m->start = m->buf = (u8 *)b; m->end = m->buf + U32(1); m->len = U32(1); m->saved = arg(c, 2); return b; } F(NdrFreeBuffer) { Msg *m = P(Msg, 0); u64 b = rd8(m->rpc + 16); if (b) proc_free((void *)b); wr8(m->rpc + 16, 0); return 0; }
F(NdrSendReceive) { rpc_raise(c, 1722); } F(NdrClientCall2) { rpc_raise(c, 1722); } F(NdrpClientCall2) { rpc_raise(c, 1722); } F(NdrClientCall3) { rpc_raise(c, 1722); } F(NdrAsyncClientCall) { rpc_raise(c, 1722); } F(Ndr64AsyncClientCall) { rpc_raise(c, 1722); }
F(NdrConvert) { Msg *m = P(Msg, 0); if ((rd4(m->rpc + 8) & 0xffff) != 0x10) rpc_raise(c, 1764); return 0; } F(NdrConvert2) { return f_NdrConvert(c); } F(NdrAllocate) { return msg_alloc(c, P(Msg, 0), arg(c, 1)); } F(NdrClearOutParameters) { u8 *f = P(u8, 1); u32 n = f[0] == 0x11 && f[1] & 8 ? fc_size(f[2]) : f[0] >= 0x11 && f[0] <= 0x14 ? f[1] & 16 ? 8 : mem_size(f + 2 + (i16)rd2(f + 2)) : mem_size(f); if (P(u8, 2) && n) memset(P(u8, 2), 0, n); return 0; }
F(NdrMapCommAndFaultStatus) { if (P(u32, 1)) *P(u32, 1) = 0; if (P(u32, 2)) *P(u32, 2) = 0; u32 e = U32(3); bool comm = e == 1722 || e == 1723 || e == 1726 || e == 1727 || e == 1753 || e == 1818; if (P(u32, 1) && comm) { *P(u32, 1) = e; return 0; } if (P(u32, 2) && !comm) { *P(u32, 2) = e; return 0; } return e; } E1(NdrCorrelationInitialize, 0) E1(NdrCorrelationPass, 0) E1(NdrCorrelationFree, 0)
// ---- bảng con trỏ đầy đủ ----
typedef struct { u32 magic, n; u64 p[4096]; u8 seen[4096]; } FullT; F(NdrFullPointerXlatInit) { FullT *t = calloc(1, sizeof *t); t->n = 1; return (u64)t; } F(NdrFullPointerXlatFree) { free(P(void, 0)); return 0; } F(NdrFullPointerQueryPointer) { FullT *t = P(FullT, 0); if (!P(void, 1)) { *P(u32, 3) = 0; return 1; } u32 i = 1; while (i < t->n && t->p[i] != arg(c, 1)) i++; if (i == 4096) rpc_raise(c, 14); if (i == t->n) { t->p[t->n++] = arg(c, 1); } *P(u32, 3) = i * 4 + 0x20000; u8 b = (u8)U32(2), was = t->seen[i] & b; t->seen[i] |= b; return was != 0; }
F(NdrFullPointerQueryRefId) { FullT *t = P(FullT, 0); u32 i = (U32(1) - 0x20000) / 4; if (!U32(1)) { *P(u64, 3) = 0; return 1; } if (i >= 4096) rpc_raise(c, 1783); *P(u64, 3) = t->p[i]; u8 b = (u8)U32(2), was = t->seen[i] & b; t->seen[i] |= b; return was != 0; } F(NdrFullPointerInsertRefId) { FullT *t = P(FullT, 0); u32 i = (U32(1) - 0x20000) / 4; if (i >= 4096) rpc_raise(c, 1783); t->p[i] = arg(c, 2); if (i >= t->n) t->n = i + 1; return 0; } F(NdrFullPointerFree) { FullT *t = P(FullT, 0); u32 i = 1; while (i < t->n && t->p[i] != arg(c, 1)) i++; if (i == t->n || t->seen[i] & 4) return 0; t->seen[i] |= 4; return 1; }
// ---- proxy và stub của COM ----
F(IUnknown_QueryInterface_Proxy) { u64 o = arg(c, 0); return guest_call(c, (*(u64 **)o)[0], 3, (u64[]){ o, arg(c, 1), arg(c, 2) }); } F(IUnknown_AddRef_Proxy) { u64 o = arg(c, 0); return guest_call(c, (*(u64 **)o)[1], 1, &o); } F(IUnknown_Release_Proxy) { u64 o = arg(c, 0); return guest_call(c, (*(u64 **)o)[2], 1, &o); }
// CStdStubBuffer { bảng hàm, số lượt, đối tượng phía máy chủ, nhà máy }. Trước bảng hàm là đầu { IID *, số hàm, bảng điều phối, ... }
F(CStdStubBuffer_QueryInterface) { static const u8 unk[16] = { [8] = 0xC0, [15] = 0x46 }, stub[16] = { 0x00, 0x0A, 0x5A, 0xD5, 0x86, 0x4A, 0xD0, 0x11, 0xAF, 0x99, 0x00, 0xAA, 0x00, 0x4B, 0x86, 0x3A }; static const Guid ib = { 0xD5F56AFC, 0x593B, 0x101A, { 0xB5, 0x69, 0x08, 0x00, 0x2B, 0x2D, 0xBF, 0x7A } }; (void)stub; if (!memcmp(P(void, 1), unk, 16) || guid_eq(P(Guid, 1), &ib)) { __atomic_add_fetch(&P(u32, 0)[2], 1, __ATOMIC_SEQ_CST); *P(u64, 2) = arg(c, 0); return 0; } *P(u64, 2) = 0; return 0x80004002u; }
F(CStdStubBuffer_AddRef) { return __atomic_add_fetch(&P(u32, 0)[2], 1, __ATOMIC_SEQ_CST); } F(CStdStubBuffer_Connect) { u64 *t = P(u64, 0), o = 0; if (!arg(c, 1)) return 0x80070057u; u64 iid = *(u64 *)(t[0] - 32); u32 hr = com_call(P(void, 1), 0, 2, (u64[]){ iid, (u64)&o }); if (hr >> 31) return hr; u64 old = t[2]; t[2] = o; if (old) com_call((void *)old, 2, 0, NULL); return 0; } F(CStdStubBuffer_Disconnect) { u64 *t = P(u64, 0), old = t[2]; t[2] = 0; if (old) com_call((void *)old, 2, 0, NULL); return 0; }
F(CStdStubBuffer_CountRefs) { return P(u64, 0)[2] ? 1 : 0; } F(CStdStubBuffer_IsIIDSupported) { u64 *t = P(u64, 0); return guid_eq((Guid *)*(u64 *)(t[0] - 32), P(Guid, 1)) ? arg(c, 0) : 0; } F(CStdStubBuffer_DebugServerQueryInterface) { *P(u64, 1) = P(u64, 0)[2]; return P(u64, 0)[2] ? 0 : 0x8000FFFFu; } F(CStdStubBuffer_DebugServerRelease) { return 0; }
F(CStdStubBuffer_Invoke) { u64 *t = P(u64, 0); u8 *msg = P(u8, 1); u32 n = *(u32 *)(t[0] - 24), meth = rd4(msg + 20); u64 *disp = *(u64 **)(t[0] - 16); if (!disp || meth >= n) return 0x80010109u; u32 ph = 1; guest_call(c, disp[meth], 4, (u64[]){ arg(c, 0), arg(c, 2), arg(c, 1), (u64)&ph }); return 0; }
static u64 stub_rel(Cpu *c) { u32 n = __atomic_sub_fetch(&P(u32, 0)[2], 1, __ATOMIC_SEQ_CST); if (!n) { u64 *t = P(u64, 0); if (t[2]) com_call((void *)t[2], 2, 0, NULL); proc_free(t); if (arg(c, 1)) __atomic_sub_fetch((u32 *)(arg(c, 1) + 8), 1, __ATOMIC_SEQ_CST); } return n; } F(NdrCStdStubBuffer_Release) { return stub_rel(c); } F(NdrCStdStubBuffer2_Release) { return stub_rel(c); }
F(NdrDllGetClassObject) { if (P(u64, 2)) *P(u64, 2) = 0; return 0x80040111u; } F(NdrDllCanUnloadNow) { return !P(u32, 0) || !P(u32, 0)[2] ? 0 : 1; } E1(NdrDllRegisterProxy, 0) E1(NdrDllUnregisterProxy, 0) E1(DllRegisterServer, 0) E1(CreateProxyFromTypeInfo, 0x80004001u) E1(CreateStubFromTypeInfo, 0x80004001u) // proxy và stub không cần tới: COM của engine nối thẳng trong tiến trình
F(NdrProxyInitialize) { u8 *r = P(u8, 1); Msg *m = P(Msg, 2); u8 *d = P(u8, 3); (void)f_NdrClientInitializeNew; memset(m, 0, sizeof *m); memset(r, 0, 80); m->rpc = r; m->client = 1; m->desc = d; m->alloc = rd8(d + 8); m->free_ = rd8(d + 16); wr4(r + 8, 0x10); wr4(r + 28, U32(4)); return 0; } F(NdrProxyGetBuffer) { rpc_raise(c, 0x800401FDu); } F(NdrProxySendReceive) { rpc_raise(c, 0x800401FDu); } E1(NdrProxyFreeBuffer, 0) F(NdrProxyErrorHandler) { u32 e = U32(0); return e >> 31 ? e : 0x80070000u | (e & 0xffff); } // CO_E_OBJNOTCONNECTED
F(NdrStubInitialize) { return f_NdrServerInitializeNew(c); } F(NdrStubGetBuffer) { rpc_raise(c, 0x800401FDu); } F(NdrStubForwardingFunction) { rpc_raise(c, 1764); } F(NdrStubCall2) { rpc_raise(c, 1764); } F(NdrServerCall2) { rpc_raise(c, 1764); } F(NdrServerCallAll) { rpc_raise(c, 1764); } F(NdrAsyncServerCall) { rpc_raise(c, 1764); } E1(NdrGetUserMarshalInfo, 87)
// ---- handle ngữ cảnh ----
F(NDRCContextBinding) { rpc_raise(c, 6); } F(NDRCContextMarshall) { if (P(void, 1)) memset(P(void, 1), 0, 20); return 0; } F(NDRCContextUnmarshall) { static const u8 z[20] = { 0 }; if (P(u8, 2) && memcmp(P(void, 2), z, 20)) rpc_raise(c, 1722); *P(u64, 0) = 0; return 0; } F(NdrClientContextMarshall) { u8 z[20] = { 0 }; if (!arg(c, 1) && U32(2)) rpc_raise(c, 6); raw(c, P(Msg, 0), z, 20, 4, PUT); return 0; } F(NdrClientContextUnmarshall) { raw(c, P(Msg, 0), NULL, 20, 4, GET); *P(u64, 1) = 0; return 0; }
// @also rpcrt4: NDRSContextMarshall=n_bad NDRSContextMarshall2=n_bad NDRSContextMarshallEx=n_bad NDRSContextUnmarshall=n_bad NDRSContextUnmarshall2=n_bad NDRSContextUnmarshallEx=n_bad NdrServerContextMarshall=n_bad NdrServerContextNewMarshall=n_bad NdrServerContextNewUnmarshall=n_bad NdrServerContextUnmarshall=n_bad NdrContextHandleInitialize=n_bad
F(NdrContextHandleSize) { Msg *m = P(Msg, 0); m->len = ((m->len + 3) & ~3u) + 20; return 0; }
// ---- cất ra bộ đệm (Mes*) ----
typedef struct { u32 magic; int kind; u64 a, b, d, f; u32 n; } Mes; enum { MES_MAGIC = 0x4D455331 }; static u64 mes(Cpu *c, u64 out, int k) { (void)c; Mes *m = calloc(1, sizeof *m); m->magic = MES_MAGIC; m->kind = k; *(u64 *)out = (u64)m; return 0; }
F(MesEncodeFixedBufferHandleCreate) { if (arg(c, 0) & 7 || U32(1) < 8) return 1901; return mes(c, arg(c, 3), 1); } F(MesEncodeDynBufferHandleCreate) { return mes(c, arg(c, 2), 2); } F(MesEncodeIncrementalHandleCreate) { return mes(c, arg(c, 3), 3); } F(MesDecodeBufferHandleCreate) { if (arg(c, 0) & 7 || U32(1) < 8) return 1901; return mes(c, arg(c, 2), 4); } F(MesDecodeIncrementalHandleCreate) { return mes(c, arg(c, 2), 5); }
static Mes *mh(u64 h) { Mes *m = (Mes *)h; return h && !(h & 7) && m->magic == MES_MAGIC ? m : NULL; } F(MesHandleFree) { Mes *m = mh(arg(c, 0)); if (m) { m->magic = 0; free(m); } return 0; } F(MesBufferHandleReset) { return mh(arg(c, 0)) ? 0 : 87; } F(MesIncrementalHandleReset) { return mh(arg(c, 0)) ? 0 : 87; } F(NdrMesProcEncodeDecode) { rpc_raise(c, 1764); } F(NdrMesTypeEncode2) { rpc_raise(c, 1764); } F(NdrMesTypeDecode2) { rpc_raise(c, 1764); } F(NdrMesTypeFree2) { return 0; }
// @also rpcrt4: NdrByteCountPointerBufferSize=n_bad NdrByteCountPointerFree=n_bad NdrByteCountPointerMarshall=n_bad NdrByteCountPointerUnmarshall=n_bad NdrComplexArrayBufferSize=n_bad NdrComplexArrayFree=n_bad NdrComplexArrayMarshall=n_bad NdrComplexArrayMemorySize=n_bad NdrComplexArrayUnmarshall=n_bad NdrComplexStructBufferSize=n_size NdrComplexStructFree=n_free NdrComplexStructMarshall=n_put NdrComplexStructMemorySize=n_mem NdrComplexStructUnmarshall=n_get NdrConformantArrayBufferSize=n_size NdrConformantArrayFree=n_free NdrConformantArrayMarshall=n_put NdrConformantArrayMemorySize=n_mem NdrConformantArrayUnmarshall=n_get NdrConformantStringBufferSize=n_size NdrConformantStringMarshall=n_put NdrConformantStringMemorySize=n_mem NdrConformantStringUnmarshall=n_get NdrConformantStructBufferSize=n_size NdrConformantStructFree=n_free NdrConformantStructMarshall=n_put NdrConformantStructMemorySize=n_mem NdrConformantStructUnmarshall=n_get NdrConformantVaryingArrayBufferSize=n_size NdrConformantVaryingArrayFree=n_free NdrConformantVaryingArrayMarshall=n_put NdrConformantVaryingArrayMemorySize=n_mem NdrConformantVaryingArrayUnmarshall=n_get NdrConformantVaryingStructBufferSize=n_bad NdrConformantVaryingStructFree=n_bad NdrConformantVaryingStructMarshall=n_bad NdrConformantVaryingStructMemorySize=n_bad NdrConformantVaryingStructUnmarshall=n_bad NdrEncapsulatedUnionBufferSize=n_bad NdrEncapsulatedUnionFree=n_bad NdrEncapsulatedUnionMarshall=n_bad NdrEncapsulatedUnionMemorySize=n_bad NdrEncapsulatedUnionUnmarshall=n_bad NdrFixedArrayBufferSize=n_size NdrFixedArrayFree=n_free NdrFixedArrayMarshall=n_put NdrFixedArrayMemorySize=n_mem NdrFixedArrayUnmarshall=n_get NdrInterfacePointerBufferSize=n_size NdrInterfacePointerFree=n_free NdrInterfacePointerMarshall=n_put NdrInterfacePointerMemorySize=n_mem NdrInterfacePointerUnmarshall=n_get NdrNonConformantStringBufferSize=n_size NdrNonConformantStringMarshall=n_put NdrNonConformantStringMemorySize=n_mem NdrNonConformantStringUnmarshall=n_get NdrNonEncapsulatedUnionBufferSize=n_bad NdrNonEncapsulatedUnionFree=n_bad NdrNonEncapsulatedUnionMarshall=n_bad NdrNonEncapsulatedUnionMemorySize=n_bad NdrNonEncapsulatedUnionUnmarshall=n_bad NdrPointerBufferSize=n_size NdrPointerFree=n_free NdrPointerMarshall=n_put NdrPointerMemorySize=n_mem NdrPointerUnmarshall=n_get NdrSimpleStructBufferSize=n_size NdrSimpleStructFree=n_free NdrSimpleStructMarshall=n_put NdrSimpleStructMemorySize=n_mem NdrSimpleStructUnmarshall=n_get NdrUserMarshalBufferSize=n_bad NdrUserMarshalFree=n_bad NdrUserMarshalMarshall=n_bad NdrUserMarshalMemorySize=n_bad NdrUserMarshalUnmarshall=n_bad NdrVaryingArrayBufferSize=n_bad NdrVaryingArrayFree=n_bad NdrVaryingArrayMarshall=n_bad NdrVaryingArrayMemorySize=n_bad NdrVaryingArrayUnmarshall=n_bad NdrXmitOrRepAsBufferSize=n_bad NdrXmitOrRepAsFree=n_bad NdrXmitOrRepAsMarshall=n_bad NdrXmitOrRepAsMemorySize=n_bad NdrXmitOrRepAsUnmarshall=n_bad
// ==== bảng ====
static const Api api_n2_ndr[] = {
    { "rpcrt4", "RpcRaiseException", f_RpcRaiseException, NULL }, { "rpcrt4", "RpcExceptionFilter", f_RpcExceptionFilter, NULL }, { "rpcrt4", "I_RpcExceptionFilter", f_I_RpcExceptionFilter, NULL },
    { "rpcrt4", "RpcStringBindingComposeA", f_RpcStringBindingComposeA, NULL }, { "rpcrt4", "RpcStringBindingComposeW", f_RpcStringBindingComposeW, NULL }, { "rpcrt4", "RpcStringBindingParseA", f_RpcStringBindingParseA, NULL },
    { "rpcrt4", "RpcStringBindingParseW", f_RpcStringBindingParseW, NULL }, { "rpcrt4", "RpcBindingFromStringBindingA", f_RpcBindingFromStringBindingA, NULL },
    { "rpcrt4", "RpcBindingFromStringBindingW", f_RpcBindingFromStringBindingW, NULL }, { "rpcrt4", "RpcBindingToStringBindingA", f_RpcBindingToStringBindingA, NULL },
    { "rpcrt4", "RpcBindingToStringBindingW", f_RpcBindingToStringBindingW, NULL }, { "rpcrt4", "RpcBindingFree", f_RpcBindingFree, NULL }, { "rpcrt4", "RpcBindingCopy", f_RpcBindingCopy, NULL },
    { "rpcrt4", "RpcBindingReset", f_RpcBindingReset, NULL }, { "rpcrt4", "RpcBindingInqObject", f_RpcBindingInqObject, NULL }, { "rpcrt4", "RpcBindingSetObject", f_RpcBindingSetObject, NULL },
    { "rpcrt4", "RpcBindingInqOption", f_RpcBindingInqOption, NULL }, { "rpcrt4", "RpcBindingSetOption", f_RpcBindingSetOption, NULL }, { "rpcrt4", "RpcBindingServerFromClient", f_RpcBindingServerFromClient, NULL }, { "rpcrt4", "RpcBindingSetAuthInfoA", f_RpcBindingSetAuthInfoA, NULL },
    { "rpcrt4", "RpcBindingSetAuthInfoW", f_RpcBindingSetAuthInfoW, NULL }, { "rpcrt4", "RpcBindingSetAuthInfoExA", f_RpcBindingSetAuthInfoExA, NULL }, { "rpcrt4", "RpcBindingSetAuthInfoExW", f_RpcBindingSetAuthInfoExW, NULL },
    { "rpcrt4", "RpcBindingInqAuthInfoA", f_RpcBindingInqAuthInfoA, NULL }, { "rpcrt4", "RpcBindingInqAuthInfoW", f_RpcBindingInqAuthInfoW, NULL }, { "rpcrt4", "RpcBindingInqAuthInfoExA", f_RpcBindingInqAuthInfoExA, NULL },
    { "rpcrt4", "RpcBindingInqAuthInfoExW", f_RpcBindingInqAuthInfoExW, NULL }, { "rpcrt4", "RpcBindingInqAuthClientA", f_RpcBindingInqAuthClientA, NULL },
    { "rpcrt4", "RpcBindingInqAuthClientW", f_RpcBindingInqAuthClientW, NULL }, { "rpcrt4", "RpcBindingInqAuthClientExA", f_RpcBindingInqAuthClientExA, NULL },
    { "rpcrt4", "RpcBindingInqAuthClientExW", f_RpcBindingInqAuthClientExW, NULL }, { "rpcrt4", "I_RpcBindingInqTransportType", f_I_RpcBindingInqTransportType, NULL },
    { "rpcrt4", "I_RpcBindingInqLocalClientPID", f_I_RpcBindingInqLocalClientPID, NULL }, { "rpcrt4", "RpcBindingVectorFree", f_RpcBindingVectorFree, NULL }, { "rpcrt4", "RpcServerRegisterIf", f_RpcServerRegisterIf, NULL },
    { "rpcrt4", "RpcServerRegisterIfEx", f_RpcServerRegisterIfEx, NULL }, { "rpcrt4", "RpcServerRegisterIf2", f_RpcServerRegisterIf2, NULL }, { "rpcrt4", "RpcServerRegisterIf3", f_RpcServerRegisterIf3, NULL },
    { "rpcrt4", "RpcServerUnregisterIf", f_RpcServerUnregisterIf, NULL }, { "rpcrt4", "RpcServerUnregisterIfEx", f_RpcServerUnregisterIfEx, NULL }, { "rpcrt4", "RpcServerUseProtseqEpA", f_RpcServerUseProtseqEpA, NULL },
    { "rpcrt4", "RpcServerUseProtseqEpW", f_RpcServerUseProtseqEpW, NULL }, { "rpcrt4", "RpcServerUseProtseqEpExA", f_RpcServerUseProtseqEpExA, NULL }, { "rpcrt4", "RpcServerUseProtseqEpExW", f_RpcServerUseProtseqEpExW, NULL },
    { "rpcrt4", "RpcServerUseProtseqA", f_RpcServerUseProtseqA, NULL }, { "rpcrt4", "RpcServerUseProtseqW", f_RpcServerUseProtseqW, NULL }, { "rpcrt4", "RpcServerListen", f_RpcServerListen, NULL },
    { "rpcrt4", "RpcMgmtWaitServerListen", f_RpcMgmtWaitServerListen, NULL }, { "rpcrt4", "RpcMgmtStopServerListening", f_RpcMgmtStopServerListening, NULL },
    { "rpcrt4", "RpcMgmtIsServerListening", f_RpcMgmtIsServerListening, NULL }, { "rpcrt4", "RpcServerInqBindings", f_RpcServerInqBindings, NULL }, { "rpcrt4", "RpcEpRegisterA", f_RpcEpRegisterA, NULL },
    { "rpcrt4", "RpcEpRegisterW", f_RpcEpRegisterW, NULL }, { "rpcrt4", "RpcEpRegisterNoReplaceA", f_RpcEpRegisterNoReplaceA, NULL }, { "rpcrt4", "RpcEpRegisterNoReplaceW", f_RpcEpRegisterNoReplaceW, NULL },
    { "rpcrt4", "RpcEpUnregister", f_RpcEpUnregister, NULL }, { "rpcrt4", "RpcEpResolveBinding", f_RpcEpResolveBinding, NULL }, { "rpcrt4", "RpcServerRegisterAuthInfoA", f_RpcServerRegisterAuthInfoA, NULL },
    { "rpcrt4", "RpcServerRegisterAuthInfoW", f_RpcServerRegisterAuthInfoW, NULL }, { "rpcrt4", "RpcServerInqDefaultPrincNameA", f_RpcServerInqDefaultPrincNameA, NULL },
    { "rpcrt4", "RpcServerInqDefaultPrincNameW", f_RpcServerInqDefaultPrincNameW, NULL }, { "rpcrt4", "RpcMgmtSetServerStackSize", f_RpcMgmtSetServerStackSize, NULL },
    { "rpcrt4", "RpcMgmtSetAuthorizationFn", f_RpcMgmtSetAuthorizationFn, NULL }, { "rpcrt4", "RpcMgmtEnableIdleCleanup", f_RpcMgmtEnableIdleCleanup, NULL }, { "rpcrt4", "RpcMgmtInqComTimeout", f_RpcMgmtInqComTimeout, NULL }, { "rpcrt4", "RpcMgmtSetComTimeout", f_RpcMgmtSetComTimeout, NULL },
    { "rpcrt4", "RpcMgmtSetCancelTimeout", f_RpcMgmtSetCancelTimeout, NULL }, { "rpcrt4", "RpcMgmtEpEltInqBegin", f_RpcMgmtEpEltInqBegin, NULL },
    { "rpcrt4", "RpcMgmtEpEltInqNextA", f_RpcMgmtEpEltInqNextA, NULL },
    { "rpcrt4", "RpcMgmtEpEltInqNextW", f_RpcMgmtEpEltInqNextW, NULL },
    { "rpcrt4", "RpcMgmtEpEltInqDone", f_RpcMgmtEpEltInqDone, NULL },
 { "rpcrt4", "RpcMgmtInqIfIds", f_RpcMgmtInqIfIds, NULL },
    { "rpcrt4", "RpcMgmtInqStats", f_RpcMgmtInqStats, NULL }, { "rpcrt4", "RpcMgmtStatsVectorFree", f_RpcMgmtStatsVectorFree, NULL }, { "rpcrt4", "RpcNetworkIsProtseqValidA", f_RpcNetworkIsProtseqValidA, NULL },
    { "rpcrt4", "RpcNetworkIsProtseqValidW", f_RpcNetworkIsProtseqValidW, NULL }, { "rpcrt4", "RpcNetworkInqProtseqsA", f_RpcNetworkInqProtseqsA, NULL }, { "rpcrt4", "RpcNetworkInqProtseqsW", f_RpcNetworkInqProtseqsW, NULL },
    { "rpcrt4", "RpcProtseqVectorFreeA", f_RpcProtseqVectorFreeA, NULL }, { "rpcrt4", "RpcProtseqVectorFreeW", f_RpcProtseqVectorFreeW, NULL }, { "rpcrt4", "RpcObjectSetType", f_RpcObjectSetType, NULL },
    { "rpcrt4", "RpcIfInqId", f_RpcIfInqId, NULL }, { "rpcrt4", "RpcImpersonateClient", f_RpcImpersonateClient, NULL }, { "rpcrt4", "RpcRevertToSelf", f_RpcRevertToSelf, NULL },
    { "rpcrt4", "RpcRevertToSelfEx", f_RpcRevertToSelfEx, NULL }, { "rpcrt4", "I_RpcGetCurrentCallHandle", f_I_RpcGetCurrentCallHandle, NULL }, { "rpcrt4", "RpcCancelThread", f_RpcCancelThread, NULL },
    { "rpcrt4", "RpcCancelThreadEx", f_RpcCancelThreadEx, NULL }, { "rpcrt4", "RpcSsDontSerializeContext", f_RpcSsDontSerializeContext, NULL }, { "rpcrt4", "RpcSsDestroyClientContext", f_RpcSsDestroyClientContext, NULL },
    { "rpcrt4", "RpcSmDestroyClientContext", f_RpcSmDestroyClientContext, NULL }, { "rpcrt4", "DceErrorInqTextA", f_DceErrorInqTextA, NULL }, { "rpcrt4", "DceErrorInqTextW", f_DceErrorInqTextW, NULL },
    { "rpcrt4", "I_UuidCreate", f_I_UuidCreate, NULL }, { "rpcrt4", "RpcErrorStartEnumeration", f_RpcErrorStartEnumeration, NULL }, { "rpcrt4", "RpcErrorGetNextRecord", f_RpcErrorGetNextRecord, NULL },
    { "rpcrt4", "RpcErrorEndEnumeration", f_RpcErrorEndEnumeration, NULL }, { "rpcrt4", "RpcErrorSaveErrorInfo", f_RpcErrorSaveErrorInfo, NULL }, { "rpcrt4", "RpcErrorLoadErrorInfo", f_RpcErrorLoadErrorInfo, NULL },
    { "rpcrt4", "TowerConstruct", f_TowerConstruct, NULL }, { "rpcrt4", "TowerExplode", f_TowerExplode, NULL }, { "rpcrt4", "RpcAsyncInitializeHandle", f_RpcAsyncInitializeHandle, NULL },
    { "rpcrt4", "RpcAsyncGetCallStatus", f_RpcAsyncGetCallStatus, NULL }, { "rpcrt4", "RpcAsyncCompleteCall", f_RpcAsyncCompleteCall, NULL }, { "rpcrt4", "RpcAsyncAbortCall", f_RpcAsyncAbortCall, NULL },
    { "rpcrt4", "RpcAsyncCancelCall", f_RpcAsyncCancelCall, NULL }, { "rpcrt4", "RpcInitializeAsyncHandle", f_RpcInitializeAsyncHandle, NULL }, { "rpcrt4", "RpcGetAsyncCallStatus", f_RpcGetAsyncCallStatus, NULL },
    { "rpcrt4", "RpcCompleteAsyncCall", f_RpcCompleteAsyncCall, NULL }, { "rpcrt4", "RpcAbortAsyncCall", f_RpcAbortAsyncCall, NULL }, { "rpcrt4", "RpcCancelAsyncCall", f_RpcCancelAsyncCall, NULL },
    { "rpcrt4", "I_RpcAbortAsyncCall", f_I_RpcAbortAsyncCall, NULL }, { "rpcrt4", "I_RpcAsyncAbortCall", f_I_RpcAsyncAbortCall, NULL }, { "rpcrt4", "I_RpcAsyncSetHandle", f_I_RpcAsyncSetHandle, NULL },
    { "rpcrt4", "I_RpcAllocate", f_I_RpcAllocate, NULL }, { "rpcrt4", "I_RpcFree", f_I_RpcFree, NULL }, { "rpcrt4", "I_RpcGetBuffer", f_I_RpcGetBuffer, NULL }, { "rpcrt4", "I_RpcFreeBuffer", f_I_RpcFreeBuffer, NULL },
    { "rpcrt4", "I_RpcSend", f_I_RpcSend, NULL }, { "rpcrt4", "I_RpcReceive", f_I_RpcReceive, NULL }, { "rpcrt4", "I_RpcSendReceive", f_I_RpcSendReceive, NULL },
    { "rpcrt4", "I_RpcNegotiateTransferSyntax", f_I_RpcNegotiateTransferSyntax, NULL }, { "rpcrt4", "NdrOleAllocate", f_NdrOleAllocate, NULL }, { "rpcrt4", "NdrOleFree", f_NdrOleFree, NULL },
    { "rpcrt4", "NdrSimpleTypeMarshall", f_NdrSimpleTypeMarshall, NULL }, { "rpcrt4", "NdrSimpleTypeUnmarshall", f_NdrSimpleTypeUnmarshall, NULL }, { "rpcrt4", "NdrRangeUnmarshall", f_NdrRangeUnmarshall, NULL },
    { "rpcrt4", "NdrClientInitializeNew", f_NdrClientInitializeNew, NULL }, { "rpcrt4", "NdrServerInitializeNew", f_NdrServerInitializeNew, NULL }, { "rpcrt4", "NdrGetBuffer", f_NdrGetBuffer, NULL },
    { "rpcrt4", "NdrFreeBuffer", f_NdrFreeBuffer, NULL }, { "rpcrt4", "NdrSendReceive", f_NdrSendReceive, NULL }, { "rpcrt4", "NdrClientCall2", f_NdrClientCall2, NULL }, { "rpcrt4", "NdrpClientCall2", f_NdrpClientCall2, NULL },
    { "rpcrt4", "NdrClientCall3", f_NdrClientCall3, NULL }, { "rpcrt4", "NdrAsyncClientCall", f_NdrAsyncClientCall, NULL }, { "rpcrt4", "Ndr64AsyncClientCall", f_Ndr64AsyncClientCall, NULL },
    { "rpcrt4", "NdrConvert", f_NdrConvert, NULL }, { "rpcrt4", "NdrConvert2", f_NdrConvert2, NULL }, { "rpcrt4", "NdrAllocate", f_NdrAllocate, NULL }, { "rpcrt4", "NdrClearOutParameters", f_NdrClearOutParameters, NULL },
    { "rpcrt4", "NdrMapCommAndFaultStatus", f_NdrMapCommAndFaultStatus, NULL }, { "rpcrt4", "NdrCorrelationInitialize", f_NdrCorrelationInitialize, NULL }, { "rpcrt4", "NdrCorrelationPass", f_NdrCorrelationPass, NULL },
    { "rpcrt4", "NdrCorrelationFree", f_NdrCorrelationFree, NULL }, { "rpcrt4", "NdrFullPointerXlatInit", f_NdrFullPointerXlatInit, NULL }, { "rpcrt4", "NdrFullPointerXlatFree", f_NdrFullPointerXlatFree, NULL },
    { "rpcrt4", "NdrFullPointerQueryPointer", f_NdrFullPointerQueryPointer, NULL }, { "rpcrt4", "NdrFullPointerQueryRefId", f_NdrFullPointerQueryRefId, NULL },
    { "rpcrt4", "NdrFullPointerInsertRefId", f_NdrFullPointerInsertRefId, NULL }, { "rpcrt4", "NdrFullPointerFree", f_NdrFullPointerFree, NULL },
    { "rpcrt4", "IUnknown_QueryInterface_Proxy", f_IUnknown_QueryInterface_Proxy, NULL }, { "rpcrt4", "IUnknown_AddRef_Proxy", f_IUnknown_AddRef_Proxy, NULL },
    { "rpcrt4", "IUnknown_Release_Proxy", f_IUnknown_Release_Proxy, NULL }, { "rpcrt4", "CStdStubBuffer_QueryInterface", f_CStdStubBuffer_QueryInterface, NULL },
    { "rpcrt4", "CStdStubBuffer_AddRef", f_CStdStubBuffer_AddRef, NULL }, { "rpcrt4", "CStdStubBuffer_Connect", f_CStdStubBuffer_Connect, NULL }, { "rpcrt4", "CStdStubBuffer_Disconnect", f_CStdStubBuffer_Disconnect, NULL },
    { "rpcrt4", "CStdStubBuffer_CountRefs", f_CStdStubBuffer_CountRefs, NULL }, { "rpcrt4", "CStdStubBuffer_IsIIDSupported", f_CStdStubBuffer_IsIIDSupported, NULL },
    { "rpcrt4", "CStdStubBuffer_DebugServerQueryInterface", f_CStdStubBuffer_DebugServerQueryInterface, NULL }, { "rpcrt4", "CStdStubBuffer_DebugServerRelease", f_CStdStubBuffer_DebugServerRelease, NULL },
    { "rpcrt4", "CStdStubBuffer_Invoke", f_CStdStubBuffer_Invoke, NULL }, { "rpcrt4", "NdrCStdStubBuffer_Release", f_NdrCStdStubBuffer_Release, NULL },
    { "rpcrt4", "NdrCStdStubBuffer2_Release", f_NdrCStdStubBuffer2_Release, NULL }, { "rpcrt4", "NdrDllGetClassObject", f_NdrDllGetClassObject, NULL }, { "rpcrt4", "NdrDllCanUnloadNow", f_NdrDllCanUnloadNow, NULL },
    { "rpcrt4", "NdrDllRegisterProxy", f_NdrDllRegisterProxy, NULL }, { "rpcrt4", "NdrDllUnregisterProxy", f_NdrDllUnregisterProxy, NULL }, { "rpcrt4", "DllRegisterServer", f_DllRegisterServer, NULL },
    { "rpcrt4", "CreateProxyFromTypeInfo", f_CreateProxyFromTypeInfo, NULL }, { "rpcrt4", "CreateStubFromTypeInfo", f_CreateStubFromTypeInfo, NULL }, { "rpcrt4", "NdrProxyInitialize", f_NdrProxyInitialize, NULL },
    { "rpcrt4", "NdrProxyGetBuffer", f_NdrProxyGetBuffer, NULL }, { "rpcrt4", "NdrProxySendReceive", f_NdrProxySendReceive, NULL }, { "rpcrt4", "NdrProxyFreeBuffer", f_NdrProxyFreeBuffer, NULL },
    { "rpcrt4", "NdrProxyErrorHandler", f_NdrProxyErrorHandler, NULL }, { "rpcrt4", "NdrStubInitialize", f_NdrStubInitialize, NULL }, { "rpcrt4", "NdrStubGetBuffer", f_NdrStubGetBuffer, NULL },
    { "rpcrt4", "NdrStubForwardingFunction", f_NdrStubForwardingFunction, NULL }, { "rpcrt4", "NdrStubCall2", f_NdrStubCall2, NULL }, { "rpcrt4", "NdrServerCall2", f_NdrServerCall2, NULL },
    { "rpcrt4", "NdrServerCallAll", f_NdrServerCallAll, NULL }, { "rpcrt4", "NdrAsyncServerCall", f_NdrAsyncServerCall, NULL }, { "rpcrt4", "NdrGetUserMarshalInfo", f_NdrGetUserMarshalInfo, NULL },
    { "rpcrt4", "NDRCContextBinding", f_NDRCContextBinding, NULL }, { "rpcrt4", "NDRCContextMarshall", f_NDRCContextMarshall, NULL }, { "rpcrt4", "NDRCContextUnmarshall", f_NDRCContextUnmarshall, NULL },
    { "rpcrt4", "NdrClientContextMarshall", f_NdrClientContextMarshall, NULL }, { "rpcrt4", "NdrClientContextUnmarshall", f_NdrClientContextUnmarshall, NULL }, { "rpcrt4", "NDRSContextMarshall", f_n_bad, NULL },
    { "rpcrt4", "NDRSContextMarshall2", f_n_bad, NULL }, { "rpcrt4", "NDRSContextMarshallEx", f_n_bad, NULL }, { "rpcrt4", "NDRSContextUnmarshall", f_n_bad, NULL }, { "rpcrt4", "NDRSContextUnmarshall2", f_n_bad, NULL },
    { "rpcrt4", "NDRSContextUnmarshallEx", f_n_bad, NULL }, { "rpcrt4", "NdrServerContextMarshall", f_n_bad, NULL }, { "rpcrt4", "NdrServerContextNewMarshall", f_n_bad, NULL },
    { "rpcrt4", "NdrServerContextNewUnmarshall", f_n_bad, NULL }, { "rpcrt4", "NdrServerContextUnmarshall", f_n_bad, NULL }, { "rpcrt4", "NdrContextHandleInitialize", f_n_bad, NULL },
    { "rpcrt4", "NdrContextHandleSize", f_NdrContextHandleSize, NULL }, { "rpcrt4", "MesEncodeFixedBufferHandleCreate", f_MesEncodeFixedBufferHandleCreate, NULL },
    { "rpcrt4", "MesEncodeDynBufferHandleCreate", f_MesEncodeDynBufferHandleCreate, NULL }, { "rpcrt4", "MesEncodeIncrementalHandleCreate", f_MesEncodeIncrementalHandleCreate, NULL },
    { "rpcrt4", "MesDecodeBufferHandleCreate", f_MesDecodeBufferHandleCreate, NULL }, { "rpcrt4", "MesDecodeIncrementalHandleCreate", f_MesDecodeIncrementalHandleCreate, NULL },
    { "rpcrt4", "MesHandleFree", f_MesHandleFree, NULL }, { "rpcrt4", "MesBufferHandleReset", f_MesBufferHandleReset, NULL }, { "rpcrt4", "MesIncrementalHandleReset", f_MesIncrementalHandleReset, NULL },
    { "rpcrt4", "NdrMesProcEncodeDecode", f_NdrMesProcEncodeDecode, NULL }, { "rpcrt4", "NdrMesTypeEncode2", f_NdrMesTypeEncode2, NULL }, { "rpcrt4", "NdrMesTypeDecode2", f_NdrMesTypeDecode2, NULL },
    { "rpcrt4", "NdrMesTypeFree2", f_NdrMesTypeFree2, NULL }, { "rpcrt4", "NdrByteCountPointerBufferSize", f_n_bad, NULL }, { "rpcrt4", "NdrByteCountPointerFree", f_n_bad, NULL },
    { "rpcrt4", "NdrByteCountPointerMarshall", f_n_bad, NULL }, { "rpcrt4", "NdrByteCountPointerUnmarshall", f_n_bad, NULL }, { "rpcrt4", "NdrComplexArrayBufferSize", f_n_bad, NULL },
    { "rpcrt4", "NdrComplexArrayFree", f_n_bad, NULL }, { "rpcrt4", "NdrComplexArrayMarshall", f_n_bad, NULL }, { "rpcrt4", "NdrComplexArrayMemorySize", f_n_bad, NULL }, { "rpcrt4", "NdrComplexArrayUnmarshall", f_n_bad, NULL },
    { "rpcrt4", "NdrComplexStructBufferSize", f_n_size, NULL }, { "rpcrt4", "NdrComplexStructFree", f_n_free, NULL }, { "rpcrt4", "NdrComplexStructMarshall", f_n_put, NULL },
    { "rpcrt4", "NdrComplexStructMemorySize", f_n_mem, NULL }, { "rpcrt4", "NdrComplexStructUnmarshall", f_n_get, NULL }, { "rpcrt4", "NdrConformantArrayBufferSize", f_n_size, NULL },
    { "rpcrt4", "NdrConformantArrayFree", f_n_free, NULL }, { "rpcrt4", "NdrConformantArrayMarshall", f_n_put, NULL }, { "rpcrt4", "NdrConformantArrayMemorySize", f_n_mem, NULL },
    { "rpcrt4", "NdrConformantArrayUnmarshall", f_n_get, NULL }, { "rpcrt4", "NdrConformantStringBufferSize", f_n_size, NULL }, { "rpcrt4", "NdrConformantStringMarshall", f_n_put, NULL },
    { "rpcrt4", "NdrConformantStringMemorySize", f_n_mem, NULL }, { "rpcrt4", "NdrConformantStringUnmarshall", f_n_get, NULL }, { "rpcrt4", "NdrConformantStructBufferSize", f_n_size, NULL },
    { "rpcrt4", "NdrConformantStructFree", f_n_free, NULL }, { "rpcrt4", "NdrConformantStructMarshall", f_n_put, NULL }, { "rpcrt4", "NdrConformantStructMemorySize", f_n_mem, NULL },
    { "rpcrt4", "NdrConformantStructUnmarshall", f_n_get, NULL }, { "rpcrt4", "NdrConformantVaryingArrayBufferSize", f_n_size, NULL }, { "rpcrt4", "NdrConformantVaryingArrayFree", f_n_free, NULL },
    { "rpcrt4", "NdrConformantVaryingArrayMarshall", f_n_put, NULL }, { "rpcrt4", "NdrConformantVaryingArrayMemorySize", f_n_mem, NULL }, { "rpcrt4", "NdrConformantVaryingArrayUnmarshall", f_n_get, NULL },
    { "rpcrt4", "NdrConformantVaryingStructBufferSize", f_n_bad, NULL }, { "rpcrt4", "NdrConformantVaryingStructFree", f_n_bad, NULL }, { "rpcrt4", "NdrConformantVaryingStructMarshall", f_n_bad, NULL },
    { "rpcrt4", "NdrConformantVaryingStructMemorySize", f_n_bad, NULL }, { "rpcrt4", "NdrConformantVaryingStructUnmarshall", f_n_bad, NULL }, { "rpcrt4", "NdrEncapsulatedUnionBufferSize", f_n_bad, NULL },
    { "rpcrt4", "NdrEncapsulatedUnionFree", f_n_bad, NULL }, { "rpcrt4", "NdrEncapsulatedUnionMarshall", f_n_bad, NULL }, { "rpcrt4", "NdrEncapsulatedUnionMemorySize", f_n_bad, NULL },
    { "rpcrt4", "NdrEncapsulatedUnionUnmarshall", f_n_bad, NULL }, { "rpcrt4", "NdrFixedArrayBufferSize", f_n_size, NULL }, { "rpcrt4", "NdrFixedArrayFree", f_n_free, NULL }, { "rpcrt4", "NdrFixedArrayMarshall", f_n_put, NULL },
    { "rpcrt4", "NdrFixedArrayMemorySize", f_n_mem, NULL }, { "rpcrt4", "NdrFixedArrayUnmarshall", f_n_get, NULL }, { "rpcrt4", "NdrInterfacePointerBufferSize", f_n_size, NULL },
    { "rpcrt4", "NdrInterfacePointerFree", f_n_free, NULL }, { "rpcrt4", "NdrInterfacePointerMarshall", f_n_put, NULL }, { "rpcrt4", "NdrInterfacePointerMemorySize", f_n_mem, NULL },
    { "rpcrt4", "NdrInterfacePointerUnmarshall", f_n_get, NULL }, { "rpcrt4", "NdrNonConformantStringBufferSize", f_n_size, NULL }, { "rpcrt4", "NdrNonConformantStringMarshall", f_n_put, NULL },
    { "rpcrt4", "NdrNonConformantStringMemorySize", f_n_mem, NULL }, { "rpcrt4", "NdrNonConformantStringUnmarshall", f_n_get, NULL }, { "rpcrt4", "NdrNonEncapsulatedUnionBufferSize", f_n_bad, NULL },
    { "rpcrt4", "NdrNonEncapsulatedUnionFree", f_n_bad, NULL }, { "rpcrt4", "NdrNonEncapsulatedUnionMarshall", f_n_bad, NULL }, { "rpcrt4", "NdrNonEncapsulatedUnionMemorySize", f_n_bad, NULL },
    { "rpcrt4", "NdrNonEncapsulatedUnionUnmarshall", f_n_bad, NULL }, { "rpcrt4", "NdrPointerBufferSize", f_n_size, NULL }, { "rpcrt4", "NdrPointerFree", f_n_free, NULL }, { "rpcrt4", "NdrPointerMarshall", f_n_put, NULL },
    { "rpcrt4", "NdrPointerMemorySize", f_n_mem, NULL }, { "rpcrt4", "NdrPointerUnmarshall", f_n_get, NULL }, { "rpcrt4", "NdrSimpleStructBufferSize", f_n_size, NULL }, { "rpcrt4", "NdrSimpleStructFree", f_n_free, NULL },
    { "rpcrt4", "NdrSimpleStructMarshall", f_n_put, NULL }, { "rpcrt4", "NdrSimpleStructMemorySize", f_n_mem, NULL }, { "rpcrt4", "NdrSimpleStructUnmarshall", f_n_get, NULL },
    { "rpcrt4", "NdrUserMarshalBufferSize", f_n_bad, NULL }, { "rpcrt4", "NdrUserMarshalFree", f_n_bad, NULL }, { "rpcrt4", "NdrUserMarshalMarshall", f_n_bad, NULL }, { "rpcrt4", "NdrUserMarshalMemorySize", f_n_bad, NULL },
    { "rpcrt4", "NdrUserMarshalUnmarshall", f_n_bad, NULL }, { "rpcrt4", "NdrVaryingArrayBufferSize", f_n_bad, NULL }, { "rpcrt4", "NdrVaryingArrayFree", f_n_bad, NULL }, { "rpcrt4", "NdrVaryingArrayMarshall", f_n_bad, NULL },
    { "rpcrt4", "NdrVaryingArrayMemorySize", f_n_bad, NULL }, { "rpcrt4", "NdrVaryingArrayUnmarshall", f_n_bad, NULL }, { "rpcrt4", "NdrXmitOrRepAsBufferSize", f_n_bad, NULL }, { "rpcrt4", "NdrXmitOrRepAsFree", f_n_bad, NULL },
    { "rpcrt4", "NdrXmitOrRepAsMarshall", f_n_bad, NULL }, { "rpcrt4", "NdrXmitOrRepAsMemorySize", f_n_bad, NULL }, { "rpcrt4", "NdrXmitOrRepAsUnmarshall", f_n_bad, NULL },
    { NULL, NULL, NULL, NULL }
};
JOIN(api_n2_ndr)
