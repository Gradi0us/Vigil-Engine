// Mạng: ws2_32, wsock32, mswsock, iphlpapi, dnsapi, winhttp, wininet và phần kho chứng chỉ của crypt32, viết thẳng trên socket của Linux.
//
//   SOCKET là handle trong bảng chung, bọc một fd. fd luôn ở chế độ không chặn; lượt gọi chặn của Windows là "thử, chưa được thì poll".
//   Nhờ vậy hạn chờ tính được, closesocket ở luồng khác cắt ngang được, và lượt chồng lấp chung đường với lượt thường.
//   Một luồng epoll cho cả tiến trình làm nốt các lượt chồng lấp và báo FD_READ, FD_WRITE... Nó không bao giờ chạy mã Windows.
//   epoll theo sườn: thử rồi xếp hàng đều làm khi giữ s->mu, nên sườn đến giữa chừng phải chờ khóa và sẽ thấy lượt vừa xếp.
#define _GNU_SOURCE
#include "nt_ext.h"
#include "toi_uu.h"
#include "nt_them_mang2.h"
#include "nt_them_mang2_bang.h"
#include <fnmatch.h>
#include <arpa/inet.h>
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <limits.h>
#include <net/if.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <strings.h>
#include <sys/epoll.h>
#include <sys/ioctl.h>
#include <sys/sendfile.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/uio.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

// nt_thread.c
Obj *event_new(bool manual, bool set);
void completion_event_set(Obj *o);
void completion_event_reset(Obj *o);
Obj *completion_event_get(u64 h);
u32 wait_objs(int n, Obj **objs, bool all, i64 deadline, bool alertable);
i64 deadline_ms(u32 ms);
bool thread_start_host(void (*fn)(void *), void *arg);
bool thread_checkpoint(void);                                           // đứng lại nếu có ai SuspendThread; true: TerminateThread, phải trả về ngay
void thread_queue_apc(Obj *thread, u64 fn, int n, const u64 *a);

// Cho tệp khác gọi (khai extern ở nơi dùng)
bool socket_cancel(Obj *socket, u64 overlapped, u32 tid);               // CancelIoEx (tid = 0), CancelIo (tid của luồng gọi, overlapped = 0). false: không có lượt nào
void socket_notify_modes(Obj *socket, u8 modes);                        // SetFileCompletionNotificationModes
bool socket_wait(u64 overlapped, i64 deadline);                         // chờ một lượt chồng lấp không có event; false: hết giờ
u32 net_status_error(u32 status, bool winsock);                         // NTSTATUS trong OVERLAPPED -> mã WSA, hoặc mã Win32 như GetOverlappedResult trả

enum {
    WSAEINTR = 10004, WSAEACCES = 10013, WSAEFAULT = 10014, WSAEINVAL = 10022, WSAEMFILE = 10024, WSAEWOULDBLOCK = 10035, WSAEINPROGRESS, WSAEALREADY, WSAENOTSOCK, WSAEDESTADDRREQ,
    WSAEMSGSIZE = 10040, WSAEPROTOTYPE, WSAENOPROTOOPT, WSAEPROTONOSUPPORT, WSAESOCKTNOSUPPORT, WSAEOPNOTSUPP, WSAEPFNOSUPPORT, WSAEAFNOSUPPORT, WSAEADDRINUSE, WSAEADDRNOTAVAIL,
    WSAENETDOWN = 10050, WSAENETUNREACH, WSAENETRESET, WSAECONNABORTED, WSAECONNRESET, WSAENOBUFS, WSAEISCONN, WSAENOTCONN, WSAESHUTDOWN, WSAETOOMANYREFS,
    WSAETIMEDOUT = 10060, WSAECONNREFUSED = 10061, WSAEHOSTDOWN = 10064, WSAEHOSTUNREACH = 10065, WSASYSNOTREADY = 10091, WSAVERNOTSUPPORTED = 10092, WSANOTINITIALISED = 10093,
    WSAEDISCON = 10101, WSASERVICE_NOT_FOUND = 10108, WSATYPE_NOT_FOUND = 10109, WSAHOST_NOT_FOUND = 11001, WSATRY_AGAIN, WSANO_RECOVERY, WSANO_DATA,
    ERR_HANDLE = 6, ERR_MEMORY = 8, ERR_PARAM = 87, ERR_BUFFER = 122, ERR_UNSUPPORTED = 50, ERR_OVERFLOW = 111, ERR_NODATA = 232, ERR_ABORTED = 995, ERR_INCOMPLETE = 996, ERR_PENDING = 997,
    AGAIN = -1, MOVED = -2 // kết quả nội bộ của một lượt thử, không phải mã lỗi
};
enum { ST_PENDING = 0x103 };
#define ST_CANCELLED 0xC0000120u
enum { FD_READ_ = 1, FD_WRITE_ = 2, FD_OOB_ = 4, FD_ACCEPT_ = 8, FD_CONNECT_ = 16, FD_CLOSE_ = 32 };
enum { WIN_INET6 = 23 };
#define ERR32 0xffffffffull // SOCKET_ERROR của hàm trả int: 32 bit cao phải là 0, có chương trình (Go) so cả thanh ghi
#define BAD (~0ull)         // INVALID_SOCKET

#define F(name) static u64 f_##name(__attribute__((unused)) Cpu *c)
static u64 wfail(Cpu *c, u32 e) { set_err(c, e); return ERR32; }
static u64 sfail(Cpu *c, u32 e) { set_err(c, e); return BAD; }
static u64 fail0(Cpu *c, u32 e) { set_err(c, e); return 0; }
static i64 now_ns(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000000000ll + t.tv_nsec; }
static int left_ms(i64 deadline) { // cho poll: -1 là vô hạn
    if (deadline < 0) return -1;
    i64 d = deadline ? (deadline - now_ns() + 999999) / 1000000 : 0;
    return d < 0 ? 0 : d > INT_MAX ? INT_MAX : (int)d;
}

static u32 wsa_error(int e) {
    switch (e) {
    case 0: return 0;
    case EINTR: return WSAEINTR;
    case EBADF: case ENOTSOCK: return WSAENOTSOCK;
    case EPERM: case EACCES: return WSAEACCES;
    case EFAULT: return WSAEFAULT;
    case EMFILE: case ENFILE: return WSAEMFILE;
    case EAGAIN: return WSAEWOULDBLOCK;
    case EINPROGRESS: return WSAEWOULDBLOCK;
    case EALREADY: return WSAEALREADY;
    case EDESTADDRREQ: return WSAEDESTADDRREQ;
    case EMSGSIZE: return WSAEMSGSIZE;
    case EPROTOTYPE: return WSAEPROTOTYPE;
    case ENOPROTOOPT: return WSAENOPROTOOPT;
    case EPROTONOSUPPORT: return WSAEPROTONOSUPPORT;
    case ESOCKTNOSUPPORT: return WSAESOCKTNOSUPPORT;
    case EOPNOTSUPP: return WSAEOPNOTSUPP;
    case EPFNOSUPPORT: case EAFNOSUPPORT: return WSAEAFNOSUPPORT;
    case EADDRINUSE: return WSAEADDRINUSE;
    case EADDRNOTAVAIL: case ENODEV: return WSAEADDRNOTAVAIL;
    case ENETDOWN: return WSAENETDOWN;
    case ENETUNREACH: return WSAENETUNREACH;
    case ENETRESET: return WSAENETRESET;
    case ECONNABORTED: return WSAECONNABORTED;
    case ECONNRESET: case EPIPE: return WSAECONNRESET;
    case ENOBUFS: case ENOMEM: return WSAENOBUFS;
    case EISCONN: return WSAEISCONN;
    case ENOTCONN: return WSAENOTCONN;
    case ESHUTDOWN: return WSAESHUTDOWN;
    case ETIMEDOUT: return WSAETIMEDOUT;
    case ECONNREFUSED: return WSAECONNREFUSED;
    case EHOSTDOWN: return WSAEHOSTDOWN;
    case EHOSTUNREACH: return WSAEHOSTUNREACH;
    default: return WSAEINVAL;
    }
}
// Lượt chồng lấp ghi NTSTATUS vào OVERLAPPED; ws2_32 và kernel32 đọc ra hai họ mã lỗi khác nhau
static const struct { u32 wsa, status, dos; } status_map[] = {
    { ERR_ABORTED, ST_CANCELLED, 995 }, { WSAECONNRESET, 0xC000020D, 64 }, { WSAECONNREFUSED, 0xC0000236, 1225 }, { WSAECONNABORTED, 0xC0000241, 1236 }, { WSAETIMEDOUT, 0xC00000B5, 121 },
    { WSAEMSGSIZE, 0x80000005, 234 }, { WSAEHOSTUNREACH, 0xC000023D, 1232 }, { WSAENETUNREACH, 0xC000023C, 1231 }, { WSAEADDRNOTAVAIL, 0xC0000141, 1214 }, { WSAENOTCONN, 0xC000020C, 1229 },
    { WSAESHUTDOWN, 0xC0000237, 1226 }, { WSAENETDOWN, 0xC00000DF, 64 }, { WSAENOBUFS, 0xC000009A, 1450 }, { WSAEACCES, 0xC0000022, 5 }, { WSAEINVAL, 0xC000000D, 87 }, { WSAENETRESET, 0xC000021E, 64 },
    { WSAENOTSOCK, 0xC0000008, 6 }, { WSAEFAULT, 0xC0000005, 998 }, { WSAEISCONN, 0xC000020A, 1227 }, { WSAEADDRINUSE, 0xC000020A, 1227 },
};
static u32 error_status(u32 e) {
    if (!e) return 0;
    for (size_t k = 0; k < sizeof status_map / sizeof *status_map; k++) if (status_map[k].wsa == e) return status_map[k].status;
    return 0xC0000001;
}
u32 net_status_error(u32 st, bool winsock) {
    if (!st) return 0;
    if (st == ST_PENDING) return ERR_INCOMPLETE;
    for (size_t k = 0; k < sizeof status_map / sizeof *status_map; k++) if (status_map[k].status == st) return winsock ? status_map[k].wsa : status_map[k].dos;
    return winsock ? WSAEINVAL : 31;
}

// ---- địa chỉ ----
typedef union { struct sockaddr sa; struct sockaddr_in in; struct sockaddr_in6 in6; struct sockaddr_un un; struct sockaddr_storage ss; } Addr;

static u32 addr_in(const void *p, int len, Addr *a, socklen_t *alen) { // Windows -> Linux, 0 là được
    if (!p || len < 2) return WSAEFAULT;
    int af = *(const u16 *)p;
    memset(a, 0, sizeof *a);
    if (af == AF_INET) { if (len < 16) return WSAEFAULT; memcpy(a, p, 16); *alen = 16; return 0; }
    if (af == WIN_INET6) { if (len < 28) return WSAEFAULT; memcpy(a, p, 28); a->sa.sa_family = AF_INET6; *alen = 28; return 0; }
    if (af == AF_UNIX) {
        char win[109] = { 0 }, host[1024];
        memcpy(win, (const char *)p + 2, len - 2 < 108 ? (size_t)len - 2 : 108);
        a->sa.sa_family = AF_UNIX;
        if (win[0]) { path_host(win, host, sizeof host); if (strlen(host) >= sizeof a->un.sun_path) return WSAEINVAL; strcpy(a->un.sun_path, host); }
        *alen = (socklen_t)(2 + strlen(a->un.sun_path) + 1);
        return 0;
    }
    return WSAEAFNOSUPPORT;
}
static int addr_out(const Addr *a, socklen_t alen, void *out, int cap) { // trả về cỡ thật; chép tối đa cap byte
    u8 b[128] = { 0 }; int n = 16;
    if (a->sa.sa_family == AF_INET6) { memcpy(b, a, 28); *(u16 *)b = WIN_INET6; n = 28; }
    else if (a->sa.sa_family == AF_UNIX) {
        *(u16 *)b = AF_UNIX; n = 110;
        if (alen > 2 && a->un.sun_path[0]) { char win[1024]; path_win(a->un.sun_path, win, sizeof win); size_t k = strlen(win); memcpy(b + 2, win, k < 107 ? k : 107); }
    } else memcpy(b, a, 16);
    if (out) memcpy(out, b, n < cap ? n : cap);
    return n;
}
static int port_of(const Addr *a) { return a->sa.sa_family == AF_INET ? ntohs(a->in.sin_port) : a->sa.sa_family == AF_INET6 ? ntohs(a->in6.sin6_port) : 0; }
static bool addr_any(const Addr *a) { return a->sa.sa_family == AF_INET ? !a->in.sin_addr.s_addr : a->sa.sa_family == AF_INET6 && IN6_IS_ADDR_UNSPECIFIED(&a->in6.sin6_addr); }
static bool addr_same_host(const Addr *a, const Addr *b) {
    if (a->sa.sa_family != b->sa.sa_family) return false;
    return a->sa.sa_family == AF_INET ? a->in.sin_addr.s_addr == b->in.sin_addr.s_addr : !memcmp(&a->in6.sin6_addr, &b->in6.sin6_addr, 16);
}

// Quyền mạng của chương trình, một chỗ duy nhất. VIGIL_MANG: "tat" chỉ cho nói với chính máy này, "nha" thêm mạng nội bộ, còn lại là mở
static int net_level(void) {
    static _Atomic int level = -1; int v = atomic_load(&level);
    if (v < 0) { const char *e = getenv("VIGIL_MANG"); v = !e ? 2 : !strcmp(e, "tat") ? 0 : !strcmp(e, "nha") ? 1 : 2; atomic_store(&level, v); }
    return v;
}
static bool ip4_near(u32 host, int level) { // host theo thứ tự byte của máy
    if (host >> 24 == 127 || !host) return true;
    return level && (host >> 24 == 10 || host >> 20 == 0xAC1 || host >> 16 == 0xC0A8 || host >> 16 == 0xA9FE || host >> 28 == 14 || host == 0xffffffff);
}
static u32 net_check(const Addr *a) {
    int level = net_level();
    if (level == 2 || a->sa.sa_family == AF_UNIX) return 0;
    if (a->sa.sa_family == AF_INET) return ip4_near(ntohl(a->in.sin_addr.s_addr), level) ? 0 : WSAENETUNREACH;
    const struct in6_addr *p = &a->in6.sin6_addr;
    if (IN6_IS_ADDR_LOOPBACK(p) || IN6_IS_ADDR_UNSPECIFIED(p)) return 0;
    if (IN6_IS_ADDR_V4MAPPED(p)) { u32 v; memcpy(&v, p->s6_addr + 12, 4); return ip4_near(ntohl(v), level) ? 0 : WSAENETUNREACH; }
    return level && (IN6_IS_ADDR_LINKLOCAL(p) || IN6_IS_ADDR_MULTICAST(p) || (p->s6_addr[0] & 0xFE) == 0xFC) ? 0 : WSAENETUNREACH;
}

// ---- socket ----
typedef struct { u32 len, pad; u64 buf; } WsaBuf;
typedef struct Sock Sock;
enum { OP_RECV, OP_SEND, OP_ACCEPT, OP_ACCEPT_DATA, OP_CONNECT, OP_DISCONNECT, OP_FILE };
typedef struct NetOp {
    struct NetOp *next;
    int kind, n, flags;
    u64 ov;                           // OVERLAPPED của chương trình
    struct iovec *iov, few[3];        // dời dần khi gửi được một phần
    size_t got;
    u64 from, fromlen, pflags, control; // nơi trả địa chỉ người gửi, cờ, và WSABUF điều khiển của WSARecvMsg
    Addr to; socklen_t tolen;
    Obj *event, *thread, *port; u64 fn, key; // cách báo xong
    u32 tid;
    Sock *peer; u32 local_len, remote_len; // AcceptEx
    int file; off_t off; u64 left; int stage; // TransmitFile
    unsigned trace_req;
    bool msg;                         // WSARecvMsg
} Op;

struct Sock {
    Obj o;
    u32 trace_id; _Atomic unsigned trace_io;
    pthread_mutex_t mu;
    int fd, af, type, proto;          // af theo Linux
    bool overlapped;                  // socket(), WSASocket có WSA_FLAG_OVERLAPPED
    bool ping;                        // SOCK_RAW ICMP chạy trên ổ ping của nhân (không có quyền mở ổ thô): nhân tự đặt số hiệu và cắt đầu IP
    u16 ping_id;                      // số hiệu chương trình đã gửi, trả lại chỗ cũ khi nhận
    bool unnamed;                     // nối bằng AcceptEx, ConnectEx mà chưa SO_UPDATE_*_CONTEXT: getpeername báo chưa nối
    bool nonblock, listening, connecting, connected, failed, reuse, exclusive, quiet_refused, in_epoll;
    _Atomic bool bound, closed, tcp_reset;
    _Atomic int blockers, refused;    // refused: lỗi ICMP đã gặp lúc gửi, để dành cho lượt nhận kế
    _Atomic u32 so_err, conn_err;     // conn_err: lần nối hỏng gần nhất, SO_ERROR còn báo cho tới lần nối sau
    u8 shut, notify;
    u32 rcv_ms, snd_ms, rcvbuf, sndbuf;
    i64 since;                        // lúc nối xong
    Addr local;                       // địa chỉ đã bind, để dò trùng cổng
    Obj *port; u64 key;
    Op *q[2], **qe[2];                // 0 đọc, 1 ghi
    Obj *event; u64 hwnd, handle; u32 msg; // WSAEventSelect, WSAAsyncSelect
    _Atomic int mask; int posted, pending; u32 errs[10];
    u32 slot, gen;
    struct AfdNode *polls;            // yêu cầu của \Device\Afd đang chờ socket này (nt_net_afd.h)
    Sock *next, **link;               // mọi socket của tiến trình
};

static pthread_mutex_t net_mu = PTHREAD_MUTEX_INITIALIZER; // bảng của epoll và danh sách socket
static struct { Sock *s; u32 gen; } *slots;
static u32 nslots, free_slot_hint;
static Sock *all_socks;
static int epfd = -1;
static _Atomic int started; // số lần WSAStartup chưa WSACleanup

static void op_finish(Sock *s, Op *o, u32 err, bool at_once);
static void net_events(Sock *s); static void afd_check(Sock *s); static u32 afd_cancel(Obj *owner, u64 iosb);

// QA only. Never record addresses, names, headers or application data.
static _Atomic unsigned net_seq, net_lines;
_Static_assert(__builtin_offsetof(Sock, o) == 0, "Sock must begin with Obj");
static void net_stage(Sock *s, const char *stage, int code, i64 value) {
    if (s && !s->trace_id) return;
    if (!s && !getenv("VIGIL_HISTORY")) return;
    if (atomic_load(&net_lines) >= 384 || atomic_fetch_add(&net_lines, 1) >= 384) return;
    int saved = errno;
    fprintf(stderr, "[R194] pid=%d ms=%lld socket=%u stage=%s code=%d value=%lld\n",
            (int)getpid(), (long long)(now_ns()/1000000), s ? s->trace_id : 0,
            stage, code, (long long)value);
    errno = saved;
}
// Separate QA budget: transport truncation must not change when tracing async events.
// req=0 denotes a readiness event. No handles, addresses or application data.
static _Atomic unsigned async_lines, async_seq;
static void net_async(unsigned id, unsigned req, const char *stage, unsigned code) {
    if (!id || atomic_load(&async_lines) >= 384 || atomic_fetch_add(&async_lines, 1) >= 384) return;
    int saved = errno;
    fprintf(stderr, "[R211IO] pid=%d us=%lld socket=%u req=%u stage=%s code=%u\n",
            (int)getpid(), (long long)(now_ns()/1000), id, req, stage, code);
    errno = saved;
}
// Bounded delivery observations, independent of the R211IO completion cap.
// A successful PostMessageW does not prove the target thread consumed it.
static _Atomic unsigned delivery_lines;
static void net_delivery(unsigned id, const char *stage, unsigned code) {
    if (!id || atomic_load(&delivery_lines) >= 768 || atomic_fetch_add(&delivery_lines, 1) >= 768) return;
    int saved = errno;
    fprintf(stderr, "[R212IO] pid=%d us=%lld socket=%u stage=%s code=%u\n",
            (int)getpid(), (long long)(now_ns()/1000), id, stage, code);
    errno = saved;
}
// QA only. Independent cap. FIONREAD is a snapshot, never used for readiness.
static _Atomic unsigned recv_lines;
static void trace_recv(Sock *s, int flags, size_t want, size_t got, int err, i64 start) {
    int saved = errno, queued = -1;
    i64 end = now_ns();
    if (ioctl(s->fd, FIONREAD, &queued)) queued = -1;
    fprintf(stderr, "[R261RX] pid=%d us=%lld socket=%u tid=%u want=%zu got=%zu queued=%d peek=%d waitall=%d err=%d elapsed_us=%lld\n",
            (int)getpid(), (long long)(end/1000), s->trace_id, self ? (unsigned)self->id : 0u,
            want, got, queued, !!(flags & MSG_PEEK), !!(flags & MSG_WAITALL), err, (long long)((end-start)/1000));
    errno = saved;
}
static void net_io(Sock *s, const char *stage, ssize_t bytes) {
    if (s->trace_id && atomic_load(&s->trace_io) < 12 && atomic_fetch_add(&s->trace_io,1) < 12)
        net_stage(s, stage, 0, bytes);
}

static void sock_destroy(Obj *o) {
    Sock *s = (Sock *)o;
    pthread_mutex_lock(&net_mu);
    if (s->gen) { slots[s->slot].s = NULL; if (s->slot < free_slot_hint) free_slot_hint = s->slot; }
    *s->link = s->next; if (s->next) s->next->link = s->link;
    pthread_mutex_unlock(&net_mu);
    for (int d = 0; d < 2; d++) for (Op *k; (k = s->q[d]);) { s->q[d] = k->next; op_finish(s, k, ERR_ABORTED, false); }
    atomic_store(&s->closed, true); afd_check(s);
    net_stage(s, "close", 0, 0);
    close(s->fd);
    obj_put(s->event); obj_put(s->port);
    pthread_mutex_destroy(&s->mu); free(s);
}
static Sock *sock_wrap(int fd, int af, int type, int proto) {
    Sock *s = calloc(1, sizeof *s);
    if (type == SOCK_STREAM && af != AF_UNIX && getenv("VIGIL_HISTORY")) s->trace_id = 1 + atomic_fetch_add(&net_seq,1);
    obj_init(&s->o, OBJ_SOCKET, sock_destroy);
    pthread_mutex_init(&s->mu, NULL);
    s->fd = fd; s->af = af; s->type = type; s->proto = proto; s->rcvbuf = s->sndbuf = 65536;
    s->qe[0] = &s->q[0]; s->qe[1] = &s->q[1];
    pthread_mutex_lock(&net_mu); s->next = all_socks; s->link = &all_socks; if (all_socks) all_socks->link = &s->next; all_socks = s; pthread_mutex_unlock(&net_mu);
    return s;
}
static int raw_socket(int af, int type, int proto) { // fd mới với các mặc định của Windows
    int fd = socket(af, type | SOCK_NONBLOCK | SOCK_CLOEXEC, proto), one = 1;
    if (fd < 0) return -1;
    static const int hops = 128; // TTL mặc định của Windows, Linux là 64
    if (af == AF_INET) setsockopt(fd, IPPROTO_IP, IP_TTL, &hops, sizeof hops); else if (af == AF_INET6) setsockopt(fd, IPPROTO_IPV6, IPV6_UNICAST_HOPS, &hops, sizeof hops);
    if (af == AF_INET6) setsockopt(fd, IPPROTO_IPV6, IPV6_V6ONLY, &one, sizeof one);
    if (type == SOCK_DGRAM && af != AF_UNIX) { // cổng đích đóng thì recvfrom của Windows báo WSAECONNRESET
        if (af == AF_INET) setsockopt(fd, IPPROTO_IP, IP_RECVERR, &one, sizeof one); else setsockopt(fd, IPPROTO_IPV6, IPV6_RECVERR, &one, sizeof one);
    }
    return fd;
}
// ---- ICMP ----
// Android không cho ứng dụng mở ổ thô, nhưng cho mở ổ ping: SOCK_DGRAM + IPPROTO_ICMP. Ổ ping chỉ gửi echo và chỉ nhận trả lời của chính nó.
static int ping_socket(int af) { // như raw_socket, cho ICMP
    const int fd = raw_socket(af, SOCK_DGRAM, af == AF_INET6 ? IPPROTO_ICMPV6 : IPPROTO_ICMP); int no = 0;
    if (fd >= 0 && af == AF_INET) setsockopt(fd, IPPROTO_IP, IP_RECVERR, &no, sizeof no); else if (fd >= 0) setsockopt(fd, IPPROTO_IPV6, IPV6_RECVERR, &no, sizeof no);
    return fd;
}
static u16 inet_sum(const u8 *p, size_t n) { u32 v = 0; for (size_t i = 0; i + 1 < n; i += 2) v += (u32)p[i] << 8 | p[i + 1]; if (n & 1) v += (u32)p[n - 1] << 8; while (v >> 16) v = (v & 0xffff) + (v >> 16); return (u16)~v; }
static void put_be16(u8 *p, u16 v) { p[0] = (u8)(v >> 8); p[1] = (u8)v; }
static void ping_sent(Sock *s, const struct msghdr *m) { // nhớ số hiệu: byte 4, 5 của gói
    u8 h[6]; size_t n = 0; for (size_t i = 0; i < (size_t)m->msg_iovlen && n < sizeof h; i++) { const size_t k = m->msg_iov[i].iov_len < sizeof h - n ? m->msg_iov[i].iov_len : sizeof h - n; memcpy(h + n, m->msg_iov[i].iov_base, k); n += k; }
    if (n == sizeof h) s->ping_id = (u16)(h[4] << 8 | h[5]);
}
static ssize_t ping_recv(Sock *s, struct msghdr *m, int flags) { // recvmsg cho ra đúng gói mà ổ thô của Windows đưa: IPv4 có đầu IP, số hiệu của chương trình
    static _Thread_local u8 b[65536 + 20]; Addr from; memset(&from, 0, sizeof from); struct iovec v = { b + 20, sizeof b - 20 }; struct msghdr h = { .msg_iov = &v, .msg_iovlen = 1, .msg_name = &from, .msg_namelen = sizeof from };
    ssize_t r = recvmsg(s->fd, &h, flags); if (r < 0) return r;
    u8 *q = b + 20; if (r >= 8) { put_be16(q + 4, s->ping_id); if (s->af == AF_INET) { q[2] = q[3] = 0; put_be16(q + 2, inet_sum(q, (size_t)r)); } }
    if (s->af == AF_INET) {
        Addr me; socklen_t ml = sizeof me; memset(b, 0, 20); b[0] = 0x45; put_be16(b + 2, (u16)(r + 20)); b[8] = 128; b[9] = IPPROTO_ICMP; memcpy(b + 12, &from.in.sin_addr, 4);
        if (!getsockname(s->fd, &me.sa, &ml)) memcpy(b + 16, &me.in.sin_addr, 4);
        put_be16(b + 10, inet_sum(b, 20)); q = b; r += 20;
    }
    if (m->msg_name) { if (m->msg_namelen > h.msg_namelen) m->msg_namelen = h.msg_namelen; memcpy(m->msg_name, &from, m->msg_namelen); }
    m->msg_controllen = 0; m->msg_flags = h.msg_flags; size_t at = 0;
    for (size_t i = 0; i < (size_t)m->msg_iovlen && at < (size_t)r; i++) { const size_t k = m->msg_iov[i].iov_len < (size_t)r - at ? m->msg_iov[i].iov_len : (size_t)r - at; memcpy(m->msg_iov[i].iov_base, q + at, k); at += k; }
    if (at < (size_t)r) m->msg_flags |= MSG_TRUNC;
    return (ssize_t)at;
}
static u64 sock_publish(Cpu *c, Sock *s) {
    u64 h = handle_new(&s->o);
    if (!h) { obj_put(&s->o); return sfail(c, WSAENOBUFS); }
    s->handle = h;
    return h;
}
static Sock *sock_get(Cpu *c, u64 h) {
    Sock *s = (Sock *)handle_get(h, OBJ_SOCKET);
    if (!s) set_err(c, WSAENOTSOCK);
    return s;
}

// ---- luồng epoll ----
static void pump(Sock *s);
static void *engine_main(void *unused) {
    extern void role_worker(void) __attribute__((weak)); if (role_worker) role_worker();
    (void)unused;
    struct epoll_event ev[64];
    pthread_setname_np(pthread_self(), "vg-net");
    for (;;) {
        int n = epoll_wait(epfd, ev, 64, -1);
        for (int i = 0; i < n; i++) {
            u32 slot = (u32)ev[i].data.u64, gen = (u32)(ev[i].data.u64 >> 32); Sock *s = NULL;
            pthread_mutex_lock(&net_mu);
            if (slot < nslots && slots[slot].gen == gen && (s = slots[slot].s)) { // có thể đang bị hủy: chỉ nhận khi còn ai giữ
                int r = atomic_load(&s->o.refcount);
                while (r && !atomic_compare_exchange_weak(&s->o.refcount, &r, r + 1)) { }
                if (!r) s = NULL;
            }
            pthread_mutex_unlock(&net_mu);
            if (!s) continue;
            pthread_mutex_lock(&s->mu); pump(s); pthread_mutex_unlock(&s->mu);
            obj_put(&s->o);
        }
    }
    return NULL;
}
static void engine_start(void) {
    epfd = epoll_create1(EPOLL_CLOEXEC);
    enable_tso(); // từ đây có luồng khác ghi vào bộ nhớ của chương trình
    pthread_t t; pthread_attr_t a;
    pthread_attr_init(&a); pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED); pthread_attr_setstacksize(&a, 256 << 10);
    if (epfd < 0 || role_create(&t, &a, engine_main, NULL)) die("không mở được luồng mạng");
    pthread_attr_destroy(&a);
}
static void watch(Sock *s) { // đang giữ s->mu. Đăng ký một lần cho cả đời fd; epoll báo ngay nếu đã sẵn sàng
    static pthread_once_t once = PTHREAD_ONCE_INIT;
    if (s->in_epoll) return;
    pthread_once(&once, engine_start);
    if (!s->gen) {
        static u32 next_gen = 1;
        pthread_mutex_lock(&net_mu);
        u32 k = free_slot_hint; while (k < nslots && slots[k].s) k++;
        if (k == nslots) { nslots = nslots ? nslots * 2 : 64; slots = realloc(slots, nslots * sizeof *slots); memset(slots + k, 0, (nslots - k) * sizeof *slots); }
        slots[k].s = s; s->gen = slots[k].gen = next_gen++; s->slot = k; free_slot_hint = k + 1;
        if (!next_gen) next_gen = 1;
        pthread_mutex_unlock(&net_mu);
    }
    struct epoll_event e = { .events = EPOLLIN | EPOLLOUT | EPOLLPRI | EPOLLRDHUP | EPOLLET, .data.u64 = (u64)s->gen << 32 | s->slot };
    s->in_epoll = !epoll_ctl(epfd, EPOLL_CTL_ADD, s->fd, &e);
}

// ---- một lượt đọc hay ghi, không bao giờ chặn. Trả về 0, mã WSA, hoặc AGAIN ----
static bool pop_icmp(int fd) { // lấy một lỗi ICMP ra khỏi hàng, nếu không POLLERR sẽ sáng mãi
    char ctl[512]; struct msghdr m = { .msg_control = ctl, .msg_controllen = sizeof ctl };
    return recvmsg(fd, &m, MSG_ERRQUEUE | MSG_DONTWAIT) >= 0;
}
static u32 pending_error(Sock *s) { return atomic_exchange(&s->so_err, 0); }

// Linux consumes ECONNRESET even on MSG_PEEK / SO_ERROR. Windows keeps
// reporting WSAECONNRESET on data I/O after FD_CLOSE (client_gsloop).
// Preserve the separate one-shot error for failed connects and datagrams.
static bool remember_reset(Sock *s, int e) {
    if (e != ECONNRESET || !s->connected || s->type != SOCK_STREAM || s->af == AF_UNIX) return false;
    atomic_store(&s->tcp_reset, true);
    return true;
}
static u32 stream_error(Sock *s) {
    return atomic_load(&s->tcp_reset) ? WSAECONNRESET : pending_error(s);
}
static u32 reset_notice(Sock *s) {
    // Local Windows TCP reports WSAECONNABORTED in the event, even
    // though recv returns WSAECONNRESET. Keep remote resets distinct.
    Addr a;
    socklen_t len = sizeof a;
    if (!getsockname(s->fd, &a.sa, &len) &&
        ((a.sa.sa_family == AF_INET && (ntohl(a.in.sin_addr.s_addr) >> 24) == 127) ||
         (a.sa.sa_family == AF_INET6 && IN6_IS_ADDR_LOOPBACK(&a.in6.sin6_addr)))) return WSAECONNABORTED;
    return WSAECONNRESET;
}

// Bộ dịch có thể đang khóa ghi trang để canh mã tự sửa, khi đó nhân trả EFAULT và gói UDP thì mất luôn. Ghi thử trước để mở trang
static void touch(const struct iovec *v, int n) {
    for (int i = 0; i < n; i++) if (v[i].iov_len) {
        u64 a = (u64)v[i].iov_base, end = a + v[i].iov_len;
        for (; a < end; a = (a | 4095) + 1) atomic_fetch_or_explicit((_Atomic u8 *)a, 0, memory_order_relaxed);
    }
}
static int recv_try(Sock *s, struct msghdr *m, int flags, size_t *got) {
    *got = 0;
    if (s->shut & 1) return WSAESHUTDOWN;
    if (s->type == SOCK_STREAM) { u32 e = stream_error(s); if (e) return (int)e; }
    else if (atomic_load(&s->refused)) { atomic_store(&s->refused, 0); return WSAECONNRESET; }
    if (s->type != SOCK_STREAM) touch(m->msg_iov, (int)m->msg_iovlen);
    for (int tries = 0;;) {
        socklen_t nl = m->msg_namelen; size_t cl = m->msg_controllen;
        ssize_t r = s->ping ? ping_recv(s, m, flags | MSG_DONTWAIT) : recvmsg(s->fd, m, flags | MSG_DONTWAIT | MSG_NOSIGNAL);
        if (r >= 0) { net_io(s, "recv", r); *got = (size_t)r; return m->msg_flags & MSG_TRUNC && s->type != SOCK_STREAM ? WSAEMSGSIZE : 0; }
        int e = errno; m->msg_namelen = nl; m->msg_controllen = cl;
        if (e == EINTR) continue;
        if (e == EAGAIN) return AGAIN;
        if (e == EFAULT && !tries++) { touch(m->msg_iov, (int)m->msg_iovlen); continue; }
        if (s->type != SOCK_STREAM && (e == ECONNREFUSED || e == EHOSTUNREACH || e == ENETUNREACH || e == EPROTO || e == EMSGSIZE)) {
            pop_icmp(s->fd);
            if (e != ECONNREFUSED || s->quiet_refused) { if (tries++ < 64) continue; return AGAIN; }
            return WSAECONNRESET;
        }
        if (e == EINVAL && flags & MSG_OOB) return WSAEINVAL;
        remember_reset(s, e);
        return (int)wsa_error(e);
    }
}
static int send_try(Sock *s, struct msghdr *m, int flags, size_t *sent) {
    *sent = 0;
    if (s->shut & 2) return WSAESHUTDOWN;
    if (s->type == SOCK_STREAM) { u32 e = stream_error(s); if (e) return (int)e; }
    for (int tries = 0;;) {
        ssize_t r = sendmsg(s->fd, m, flags | MSG_DONTWAIT | MSG_NOSIGNAL);
        if (r >= 0 && s->ping) ping_sent(s, m);
        if (r >= 0) { net_io(s, "send", r); *sent = (size_t)r; return 0; }
        int e = errno;
        if (e == EINTR) continue;
        if (e == EAGAIN) return AGAIN;
        if (s->type != SOCK_STREAM && e == ECONNREFUSED && tries++ < 16) { pop_icmp(s->fd); if (!s->quiet_refused) atomic_store(&s->refused, 1); continue; } // lỗi của gói trước, không phải của gói này
        if (e == EPIPE && !s->connected) return WSAENOTCONN;
        if (e == EDESTADDRREQ && s->type != SOCK_STREAM) return WSAENOTCONN; // send() trên UDP chưa connect
        remember_reset(s, e);
        return (int)wsa_error(e);
    }
}
static int read_socket_error(int fd, int *value) {
    int rc;
    socklen_t len;
    do {
        len = sizeof *value;
        rc = getsockopt(fd, SOL_SOCKET, SO_ERROR, value, &len);
    } while (rc < 0 && errno == EINTR);
    if (rc < 0) return errno;
    return len == sizeof *value ? 0 : EIO;
}
static int connect_poll(Sock *s) { // lượt nối đang dở đã xong chưa
    if (!s->connecting) return 0;
    struct pollfd p = { s->fd, POLLOUT, 0 }; int e = 0;
    int ready = poll(&p, 1, 0);
    if (!ready || (ready < 0 && errno == EINTR)) return AGAIN;
    int err = ready < 0 ? errno : read_socket_error(s->fd, &e);
    if (err) e = err;
    net_stage(s, "connected", e, 0);
    s->connecting = false;
    if (e) { s->failed = true; atomic_store(&s->conn_err, wsa_error(e)); return (int)wsa_error(e); }
    s->connected = true; s->since = now_ns();
    return 0;
}
static void settle(Sock *s) { int e = connect_poll(s); if (e > 0) atomic_store(&s->so_err, (u32)e); }
static int connect_try(Sock *s, Addr *a, socklen_t len) {
    if (s->listening) return WSAEINVAL;
    if (a->sa.sa_family != s->af) return WSAEAFNOSUPPORT;
    bool stream = s->type == SOCK_STREAM;
    if (s->connecting) { int e = connect_poll(s); return e == AGAIN ? WSAEALREADY : e ? e : WSAEISCONN; }
    if (stream && s->connected) return WSAEISCONN;
    if (s->af != AF_UNIX && (addr_any(a) || (!port_of(a) && s->type != SOCK_RAW))) {
        if (stream) return WSAEADDRNOTAVAIL;
        if (addr_any(a)) { struct sockaddr un = { .sa_family = AF_UNSPEC }; connect(s->fd, &un, sizeof un); s->connected = false; return 0; } // bỏ nối UDP
        return WSAEADDRNOTAVAIL;
    }
    u32 no = net_check(a);
    if (no) return (int)no;
    s->failed = false; atomic_store(&s->so_err, 0); atomic_store(&s->conn_err, 0);
    net_stage(s, "connect", s->af, port_of(a));
    int r, again = 1; do r = connect(s->fd, &a->sa, len); while (r && (errno == EINTR || (errno == ECONNABORTED && again--))); // Linux: sau một lần connect hỏng, lần kế tiếp trả ECONNABORTED rồi socket mới dùng lại được; Windows thì dùng lại được ngay
    net_stage(s, "connect_return", r ? errno : 0, 0);
    if (r && errno == EINPROGRESS) { s->bound = true; s->connecting = true; return AGAIN; }
    if (r) {
        int err = errno;
        if (err == ENETUNREACH && getenv("VIGIL_HISTORY")) {
            static atomic_uint reports;
            if (atomic_fetch_add(&reports, 1) < 12)
                fprintf(stderr, "[R1819] connect unreachable family=%d stream=%d port=%d\n",
                        a->sa.sa_family, (int)stream, port_of(a));
        }
        return (int)(err == ENOENT ? WSAECONNREFUSED : wsa_error(err));
    }
    s->bound = s->connected = true; s->since = now_ns();
    return 0;
}

// ---- lượt chồng lấp ----
static pthread_mutex_t done_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t done_cv;
static _Atomic int done_waiters;
static __attribute__((constructor)) void net_init(void) { pthread_condattr_t a; pthread_condattr_init(&a); pthread_condattr_setclock(&a, CLOCK_MONOTONIC); pthread_cond_init(&done_cv, &a); }

static void op_free(Op *o) { obj_put(o->event); obj_put(o->thread); obj_put(o->port); if (o->peer) obj_put(&o->peer->o); if (o->iov != o->few) free(o->iov); if (o->file > 0) close(o->file); free(o); }
static void op_finish(Sock *s, Op *o, u32 err, bool at_once) { // đang giữ s->mu, trừ khi socket đang bị hủy
    u64 *ov = (u64 *)o->ov, bytes = o->got, vp = o->ov; u32 st = error_status(err), out = err == WSAEMSGSIZE && o->msg ? 0x8000 : 0; // WSARecv reports truncation via status, not MSG_PARTIAL
    if (o->pflags && (at_once || o->msg)) *(u32 *)o->pflags = out; // WSARecv đã trả về thì ô cờ có thể không còn: chỉ WSAMSG được ghi muộn
    ov[1] = bytes; *(u32 *)&ov[2] = out;
    __atomic_store_n(&ov[0], st, __ATOMIC_RELEASE); // từ đây chương trình có thể trả lại vùng nhớ này
    if (o->fn) thread_queue_apc(o->thread, o->fn, 4, (u64[]){ err, bytes, vp, out });
    if (o->event) completion_event_set(o->event);
    if (o->port && !(at_once && s->notify & 1)) port_complete(o->port, o->key, vp, (u32)bytes, st);
    if (o->trace_req) net_async(s->trace_id, o->trace_req, err == ERR_ABORTED ? "cancel" : at_once ? "immediate" : "complete", err);
    op_free(o);
    if (atomic_load(&done_waiters)) { pthread_mutex_lock(&done_mu); pthread_cond_broadcast(&done_cv); pthread_mutex_unlock(&done_mu); }
}
bool socket_wait(u64 ov, i64 deadline) {
    _Atomic u64 *st = (_Atomic u64 *)ov; bool ok = true;
    struct timespec t = { deadline / 1000000000, deadline % 1000000000 };
    pthread_mutex_lock(&done_mu); atomic_fetch_add(&done_waiters, 1);
    while (atomic_load(st) == ST_PENDING && ok) ok = deadline < 0 ? !pthread_cond_wait(&done_cv, &done_mu) : !pthread_cond_timedwait(&done_cv, &done_mu, &t);
    atomic_fetch_sub(&done_waiters, 1); pthread_mutex_unlock(&done_mu);
    return atomic_load(st) != ST_PENDING;
}
static Op *op_new(int kind, const WsaBuf *b, u32 n) {
    Op *o = calloc(1, sizeof *o);
    o->kind = kind; o->iov = n <= 3 ? o->few : malloc(n * sizeof *o->iov);
    for (u32 i = 0; i < n; i++) o->iov[i] = (struct iovec){ (void *)b[i].buf, b[i].len };
    o->n = (int)n;
    return o;
}
static void iov_skip(Op *o, size_t k) {
    while (o->n && k >= o->iov->iov_len) { k -= o->iov->iov_len; o->n--; memmove(o->iov, o->iov + 1, (size_t)o->n * sizeof *o->iov); }
    if (k) { o->iov->iov_base = (u8 *)o->iov->iov_base + k; o->iov->iov_len -= k; }
}
static int op_send_all(Sock *s, Op *o) {
    do {
        struct msghdr m = { .msg_iov = o->iov, .msg_iovlen = (size_t)(o->n > IOV_MAX ? IOV_MAX : o->n), .msg_name = o->tolen ? &o->to : NULL, .msg_namelen = o->tolen }; size_t k;
        int e = send_try(s, &m, o->flags, &k);
        if (e) return e;
        o->got += k; iov_skip(o, k);
    } while (o->n && s->type == SOCK_STREAM);
    return 0;
}
static void cmsg_out(const struct msghdr *m, WsaBuf *w);
// An empty or truncated UDP datagram also leaves the queue on a consuming read.
static bool consumed_read(Sock *s, int flags, size_t bytes, int error) {
    if (flags & (MSG_PEEK | MSG_OOB)) return false;
    if (s->type == SOCK_DGRAM) return !error || error == WSAEMSGSIZE;
    return s->type == SOCK_STREAM && bytes;
}
// Keep the event signalled until enumeration. With s->mu held, net_events
// will record FD_READ again if more data is waiting.
static void retire_read(Sock *s) {
    if (s->event) {
        s->pending &= ~FD_READ_;
        s->posted &= ~FD_READ_;
    }
}
static int op_recv(Sock *s, Op *o) {
    Addr a; char ctl[512];
    struct msghdr m = { .msg_name = &a, .msg_namelen = sizeof a, .msg_iov = o->iov, .msg_iovlen = (size_t)(o->n > IOV_MAX ? IOV_MAX : o->n) }; size_t k;
    if (o->control) m.msg_control = ctl, m.msg_controllen = sizeof ctl;
    int e = recv_try(s, &m, o->flags, &k);
    if (e == AGAIN) return e;
    if (consumed_read(s, o->flags, k, e)) retire_read(s);
    o->got += k;
    if (o->control) cmsg_out(&m, (WsaBuf *)o->control);
    if (o->from && m.msg_namelen && (!e || e == WSAEMSGSIZE)) { i32 *fl = (i32 *)o->fromlen; int real = addr_out(&a, m.msg_namelen, (void *)o->from, fl ? *fl : 0); if (fl) *fl = real; }
    if (!e && o->flags & MSG_WAITALL && k && s->type == SOCK_STREAM) { iov_skip(o, k); if (o->n) return op_recv(s, o); }
    return e;
}
static int file_step(Sock *s, Op *o) { // TransmitFile: phần đầu (iov[0]), tệp, phần cuối (iov[1])
    struct iovec tail = o->iov[1]; int e;
    if (o->stage == 0) {
        struct msghdr m = { .msg_iov = o->iov, .msg_iovlen = 1 }; size_t k;
        while (o->iov->iov_len) { if ((e = send_try(s, &m, MSG_MORE, &k))) return e; o->got += k; o->iov->iov_base = (u8 *)o->iov->iov_base + k; o->iov->iov_len -= k; }
        o->stage = 1;
    }
    while (o->stage == 1) {
        size_t want = o->left > 1 << 20 ? 1 << 20 : (size_t)o->left;
        ssize_t r = want ? sendfile(s->fd, o->file, &o->off, want) : 0;
        if (r < 0) { if (errno == EINTR) continue; return errno == EAGAIN ? AGAIN : (int)wsa_error(errno); }
        if (!r) { o->stage = 2; break; }
        o->left -= (u64)r; o->got += (size_t)r;
    }
    if (o->stage == 2) {
        struct msghdr m = { .msg_iov = o->iov + 1, .msg_iovlen = 1 }; size_t k; (void)tail;
        while (o->iov[1].iov_len) { if ((e = send_try(s, &m, 0, &k))) return e; o->got += k; o->iov[1].iov_base = (u8 *)o->iov[1].iov_base + k; o->iov[1].iov_len -= k; }
        o->stage = 3;
        if (o->flags & 1) shutdown(s->fd, SHUT_WR); // TF_DISCONNECT
    }
    return 0;
}
static int accept_fd(Sock *s, Addr *a, socklen_t *alen) { // fd >= 0, hoặc -mã lỗi, hoặc AGAIN
    for (;;) {
        *alen = sizeof *a;
        int fd = accept4(s->fd, &a->sa, alen, SOCK_NONBLOCK | SOCK_CLOEXEC);
        if (fd >= 0) return fd;
        if (errno == EINTR || errno == ECONNABORTED || errno == EPROTO) continue;
        return errno == EAGAIN ? AGAIN : -(int)wsa_error(errno);
    }
}
static void put_accept_addrs(Op *o, Sock *p, u8 *buf) { // khuôn riêng của engine; chương trình đọc qua GetAcceptExSockaddrs
    Addr a; socklen_t n = sizeof a; i32 k;
    if (getsockname(p->fd, &a.sa, &n)) n = 0;
    k = addr_out(&a, n, buf + 8, (int)o->local_len - 8); memcpy(buf, &k, 4);
    n = sizeof a; if (getpeername(p->fd, &a.sa, &n)) { a.sa.sa_family = (sa_family_t)p->af; n = 0; }
    k = addr_out(&a, n, buf + o->local_len + 8, (int)o->remote_len - 8); memcpy(buf + o->local_len, &k, 4);
}
static int op_step(Sock *s, Op *o) {
    int e;
    switch (o->kind) {
    case OP_RECV: return op_recv(s, o);
    case OP_ACCEPT_DATA: return op_recv(s, o);
    case OP_SEND: return op_send_all(s, o);
    case OP_FILE: return file_step(s, o);
    case OP_DISCONNECT: return 0;
    case OP_CONNECT:
        if (s->connecting && (e = connect_poll(s))) return e;
        s->unnamed = true;
        return o->n ? op_send_all(s, o) : 0;
    case OP_ACCEPT: {
        Addr a; socklen_t n; int fd = accept_fd(s, &a, &n); Sock *p = o->peer;
        if (fd == AGAIN) return AGAIN;
        if (fd < 0) return -fd;
        pthread_mutex_lock(&p->mu);
        dup3(fd, p->fd, O_CLOEXEC); close(fd); // thay ruột của ổ đã tạo sẵn; đăng ký epoll cũ tự mất theo fd cũ
        p->in_epoll = false; p->unnamed = true; p->bound = p->connected = true; p->since = now_ns();
        atomic_store(&p->tcp_reset, false);
        p->posted = FD_CONNECT_; // An accepted socket never completed an outbound connect.
        p->pending = 0;
        put_accept_addrs(o, p, (u8 *)o->from);
        if (!o->iov->iov_len) { pthread_mutex_unlock(&p->mu); return 0; }
        o->kind = OP_ACCEPT_DATA; o->from = 0; o->peer = NULL; // còn phải chờ dữ liệu đầu: từ đây là một lượt đọc của ổ mới
        e = op_recv(p, o);
        if (e != AGAIN) { pthread_mutex_unlock(&p->mu); obj_put(&p->o); return e; }
        o->next = NULL; *p->qe[0] = o; p->qe[0] = &o->next; watch(p);
        pthread_mutex_unlock(&p->mu); obj_put(&p->o);
        return MOVED;
    }
    }
    return WSAEINVAL;
}
static void run_queue(Sock *s, int d) {
    for (Op *o; (o = s->q[d]);) {
        Op *next = o->next; int e = op_step(s, o);
        if (e == AGAIN) return;
        if (!(s->q[d] = next)) s->qe[d] = &s->q[d];
        if (e != MOVED) op_finish(s, o, (u32)e, false);
    }
}
static void pump(Sock *s) {
    if (atomic_load(&s->closed)) return;
    run_queue(s, 1); run_queue(s, 0);
    if (s->mask) net_events(s);
    afd_check(s);
}
// Làm ngay nếu được, không thì xếp hàng. Trả về 0 khi xong ngay, ERR32 kèm WSA_IO_PENDING hay mã lỗi
static u64 op_submit(Cpu *c, Sock *s, Op *o, int d, u64 ov, u64 fn, u32 *bytes) {
    u64 *v = (u64 *)ov, ev = v[3] & ~1ull;
    if (ev && !fn) { if (!(o->event = completion_event_get(ev))) { op_free(o); return wfail(c, ERR_HANDLE); } completion_event_reset(o->event); }
    if (fn) { o->fn = fn; o->thread = obj_ref(pseudo_thread_obj()); }
    if (s->trace_id && atomic_load(&async_lines) < 384) {
        o->trace_req = 1 + atomic_fetch_add(&async_seq, 1);
        net_async(s->trace_id, o->trace_req, "submit", o->kind);
    }
    o->ov = ov; o->tid = self->id; v[1] = 0;
    __atomic_store_n(&v[0], (u64)ST_PENDING, __ATOMIC_RELEASE);
    pthread_mutex_lock(&s->mu);
    if (atomic_load(&s->closed)) { pthread_mutex_unlock(&s->mu); op_free(o); return wfail(c, WSAENOTSOCK); }
    if (s->port && !(v[3] & 1) && !fn) { o->port = obj_ref(s->port); o->key = s->key; }
    int e = s->q[d] ? AGAIN : op_step(s, o); u64 r = ERR32; u32 err = ERR_PENDING;
    if (e == AGAIN) { o->next = NULL; *s->qe[d] = o; s->qe[d] = &o->next; watch(s); }
    else if (!e) { if (bytes) *bytes = (u32)o->got; op_finish(s, o, 0, true); r = 0; }
    else if (e == WSAEMSGSIZE && o->kind == OP_RECV && !o->msg && s->type == SOCK_DGRAM && o->port) {
        // A truncated datagram still completes through IOCP, even if already queued.
        // Return pending and let the consumer collect the bytes and error once.
        op_finish(s, o, WSAEMSGSIZE, false);
    } else if (e != MOVED) {
        err = (u32)e;
        if (bytes) *bytes = (u32)o->got;
        v[1] = o->got;
        __atomic_store_n(&v[0], (u64)error_status(err), __ATOMIC_RELEASE);
        op_free(o);
    }
    pthread_mutex_unlock(&s->mu);
    if (r) set_err(c, err);
    return r;
}
static bool cancel_ops_as(Sock *s, u64 ov, u32 tid, bool closing) { // đang giữ s->mu
    bool any = false;
    for (int d = 0; d < 2; d++) {
        Op *o = s->q[d], *next; s->q[d] = NULL; s->qe[d] = &s->q[d];
        for (; o; o = next) {
            next = o->next;
            if ((ov && o->ov != ov) || (tid && o->tid != tid)) { o->next = NULL; *s->qe[d] = o; s->qe[d] = &o->next; }
            else { // đóng ổ TCP đang nối: cổng hoàn tất nhận STATUS_CONNECTION_ABORTED (1236), không phải lượt bị hủy
                const bool lost = closing && !o->fn && s->type == SOCK_STREAM && s->connected && (o->kind == OP_RECV || o->kind == OP_SEND);
                any = true; o->got = 0; op_finish(s, o, lost ? WSAECONNABORTED : ERR_ABORTED, false);
            }
        }
    }
    return any;
}
static bool cancel_ops(Sock *s, u64 ov, u32 tid) { return cancel_ops_as(s, ov, tid, false); }
bool socket_cancel(Obj *socket, u64 ov, u32 tid) {
    Sock *s = (Sock *)socket;
    pthread_mutex_lock(&s->mu); bool any = cancel_ops(s, ov, tid); pthread_mutex_unlock(&s->mu);
    if (!tid && afd_cancel(socket, ov)) any = true;
    return any;
}
void socket_notify_modes(Obj *socket, u8 modes) { ((Sock *)socket)->notify |= modes; }
bool socket_bind_port(Obj *socket, Obj *port, u64 key) {
    Sock *s = (Sock *)socket; bool ok = false;
    pthread_mutex_lock(&s->mu); if (!s->port) { s->port = obj_ref(port); s->key = key; ok = true; } pthread_mutex_unlock(&s->mu);
    return ok;
}

// ---- FD_READ, FD_WRITE... cho WSAEventSelect và WSAAsyncSelect ----
// Luật của Windows: mỗi loại tin báo một lần, rồi im cho tới khi chương trình gọi đúng hàm bật lại (đọc, ghi bị đầy, nhận kết nối)
typedef struct Post { struct Post *next; u64 a[4]; unsigned trace_id; } Post;
static Post *posts, **posts_end = &posts;
static pthread_mutex_t post_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t post_cv = PTHREAD_COND_INITIALIZER;
static void poster(void *unused) { // luồng riêng vì PostMessageW là hàm Windows, luồng epoll không gọi được
    (void)unused; u64 fn = api_address("user32", "PostMessageW");
    for (;;) {
        pthread_mutex_lock(&post_mu);
        while (!posts) pthread_cond_wait(&post_cv, &post_mu);
        Post *p = posts; if (!(posts = p->next)) posts_end = &posts;
        pthread_mutex_unlock(&post_mu);
        unsigned bit = (unsigned)p->a[3] & 0xffff;
        if (p->trace_id) net_delivery(p->trace_id, "poster_dequeue", bit);
        u64 posted = fn ? guest_call(&self->cpu, fn, 4, p->a) : 0;
        if (p->trace_id) net_delivery(p->trace_id, (u32)posted ? "posted" : "post_failed", bit);
        free(p);
    }
}
static void post_message(u64 hwnd, u32 msg, u64 w, u64 l, unsigned trace_id) {
    static bool running; Post *p = malloc(sizeof *p); if (!p) { net_delivery(trace_id, "post_oom", 0); return; }
    *p = (Post){ NULL, { hwnd, msg, w, l }, trace_id };
    pthread_mutex_lock(&post_mu);
    *posts_end = p; posts_end = &p->next; bool start = !running; running = true;
    pthread_cond_signal(&post_cv); pthread_mutex_unlock(&post_mu);
    if (start) thread_start_host(poster, NULL);
}
static void raise_event(Sock *s, int bit, u32 err) {
    if (!(s->mask & bit) || s->posted & bit) return;
    s->posted |= bit;
    if (s->trace_id) net_async(s->trace_id, 0, "ready", (unsigned)bit);
    if (s->event) { s->pending |= bit; s->errs[__builtin_ctz((u32)bit)] = err; completion_event_set(s->event); }
    else post_message(s->hwnd, s->msg, s->handle, (u32)bit | err << 16, s->trace_id);
}
static void net_events(Sock *s) { // đang giữ s->mu
    if (s->connecting) { int e = connect_poll(s); if (e == AGAIN) return; raise_event(s, FD_CONNECT_, (u32)e); if (e) { atomic_store(&s->so_err, (u32)e); return; } }
    if (s->failed || (s->type == SOCK_STREAM && !s->connected && !s->listening)) return;
    struct pollfd p = { s->fd, POLLIN | POLLOUT | POLLPRI | POLLRDHUP, 0 };
    if (poll(&p, 1, 0) <= 0) return;
    if (s->listening) { if (p.revents & POLLIN) raise_event(s, FD_ACCEPT_, 0); return; }
    if (s->connected && s->type == SOCK_STREAM) raise_event(s, FD_CONNECT_, 0); // nối xong ngay trong lượt gọi connect
    if (p.revents & POLLPRI) raise_event(s, FD_OOB_, 0);
    if (s->type != SOCK_STREAM) { if (p.revents & (POLLIN | POLLERR)) raise_event(s, FD_READ_, 0); if (p.revents & POLLOUT) raise_event(s, FD_WRITE_, 0); return; }
    bool gone = false; u32 why = 0;
    if (p.revents & (POLLIN | POLLHUP | POLLERR | POLLRDHUP)) { // FD_CLOSE chỉ báo khi đã đọc hết dữ liệu
        char b; ssize_t r = recv(s->fd, &b, 1, MSG_PEEK | MSG_DONTWAIT);
        if (r > 0) raise_event(s, FD_READ_, 0);
        else if (!r) gone = true;
        else if (errno != EAGAIN && errno != EINTR) {
            gone = true;
            if (!remember_reset(s, errno)) { why = wsa_error(errno); atomic_store(&s->so_err, why); }
        }
    }
    if (atomic_load(&s->tcp_reset)) {
        if ((s->mask & FD_CLOSE_) && !(s->posted & FD_CLOSE_)) raise_event(s, FD_CLOSE_, reset_notice(s));
        return;
    }
    if (gone) raise_event(s, FD_CLOSE_, why);
    else if (p.revents & POLLOUT && !(s->shut & 2)) raise_event(s, FD_WRITE_, 0);
}
static void rearm_after_io(Sock *s, int bit, bool consumed) {
    if (!s->mask) return;
    pthread_mutex_lock(&s->mu);
    if (consumed) retire_read(s);
    if (s->trace_id) net_delivery(s->trace_id, "rearm", (unsigned)bit);
    s->posted &= ~bit; net_events(s); pthread_mutex_unlock(&s->mu);
}
static void rearm(Sock *s, int bit) { rearm_after_io(s, bit, false); }

// ---- chờ kiểu chặn ----
static u32 block_on(Sock *s, short ev, i64 deadline) { // 0: thử lại được
    u32 e = 0;
    atomic_fetch_add(&s->blockers, 1);
    if (atomic_load(&s->closed)) e = WSAENOTSOCK;
    else {
        struct pollfd p = { s->fd, ev, 0 };
        int r = poll(&p, 1, left_ms(deadline));
        if (atomic_load(&s->closed)) e = WSAEINTR; else if (!r) e = WSAETIMEDOUT;
        else if (r < 0 && errno != EINTR) e = wsa_error(errno);
        else if (r > 0 && (p.revents & POLLNVAL)) e = WSAENOTSOCK;
        else if (r > 0 && !(p.revents & ev) && s->type != SOCK_STREAM) { // chỉ có lỗi đang treo: gỡ nó, và đừng quay vòng quá hạn
            int v;
            pop_icmp(s->fd);
            int err = read_socket_error(s->fd, &v);
            if (err) e = wsa_error(err);
            else if (p.revents & POLLHUP) e = WSAECONNRESET;
            else if (deadline >= 0 && left_ms(deadline) == 0) e = WSAETIMEDOUT;
        }
    }
    atomic_fetch_sub(&s->blockers, 1);
    if (thread_checkpoint() && !e) e = WSAEINTR;
    return e;
}
static i64 limit(u32 ms) { return ms ? deadline_ms(ms) : -1; }
void vm_track_touch(const void *p, u64 n);  // nt_core.c: mở trang đang canh ghi trước khi nhân ghi vào
static u32 do_recv(Sock *s, struct msghdr *m, int flags, size_t *got) { // đủ một lượt recv của Windows
    i64 start = 0;
    size_t want = 0;
    if (s->trace_id && atomic_load(&recv_lines) < 768 && atomic_fetch_add(&recv_lines, 1) < 768) {
        start = now_ns();
        for (size_t i = 0; i < (size_t)m->msg_iovlen; i++) want += m->msg_iov[i].iov_len;
    }
    i64 until = limit(s->rcv_ms); size_t sum = 0; int e; bool all = flags & MSG_WAITALL && s->type == SOCK_STREAM;
    for (size_t i = 0; i < (size_t)m->msg_iovlen; i++) vm_track_touch(m->msg_iov[i].iov_base, m->msg_iov[i].iov_len);
    if (s->connecting) settle(s);
    for (;;) {
        e = recv_try(s, m, flags & ~MSG_WAITALL, got);
        sum += *got;
        if (!e && all && *got) { // dời bộ đệm rồi đọc tiếp cho đầy
            size_t k = *got;
            while (m->msg_iovlen && k >= m->msg_iov->iov_len) { k -= m->msg_iov->iov_len; m->msg_iov++; m->msg_iovlen--; }
            if (!m->msg_iovlen) break;
            m->msg_iov->iov_base = (u8 *)m->msg_iov->iov_base + k; m->msg_iov->iov_len -= k;
            continue;
        }
        if (e != AGAIN) break;
        if (s->nonblock) { e = WSAEWOULDBLOCK; break; }
        if ((e = (int)block_on(s, flags & MSG_OOB ? POLLPRI : POLLIN, until))) break;
    }
    *got = sum;
    if (sum && e && e != WSAEMSGSIZE) e = 0;
    if (s->trace_id) {
        if (start) trace_recv(s, flags, want, sum, e, start);
        if (flags & MSG_PEEK) net_delivery(s->trace_id, "peek", (unsigned)sum);
        net_delivery(s->trace_id, e ? "recv_error" : "recv", e ? (unsigned)e : (unsigned)sum);
    }
    rearm_after_io(s, flags & MSG_OOB ? FD_OOB_ : FD_READ_, consumed_read(s, flags, sum, e));
    return (u32)e;
}
static u32 do_send(Sock *s, struct iovec *v, int n, int flags, Addr *to, socklen_t tolen, size_t *sent) {
    i64 until = limit(s->snd_ms); int e; *sent = 0;
    if (s->connecting) settle(s);
    for (;;) {
        struct msghdr m = { .msg_iov = v, .msg_iovlen = (size_t)(n > IOV_MAX ? IOV_MAX : n), .msg_name = tolen ? to : NULL, .msg_namelen = tolen }; size_t k;
        e = send_try(s, &m, flags, &k);
        *sent += k;
        if (!e) {
            if (s->type != SOCK_STREAM) break;
            while (n && k >= v->iov_len) { k -= v->iov_len; v++; n--; }
            if (!n || s->nonblock) break;
            v->iov_base = (u8 *)v->iov_base + k; v->iov_len -= k;
            continue;
        }
        if (e != AGAIN) break;
        if (s->nonblock) { e = WSAEWOULDBLOCK; break; }
        if ((e = (int)block_on(s, POLLOUT, until))) break;
    }
    if (*sent && e) e = 0;
    if (s->mask && (e == WSAEWOULDBLOCK || (n && s->type == SOCK_STREAM))) rearm(s, FD_WRITE_);
    if (tolen) s->bound = true;
    return (u32)e;
}
static bool msg_flags(u32 w, int *out) { // cờ MSG_* của Windows
    *out = (w & 1 ? MSG_OOB : 0) | (w & 2 ? MSG_PEEK : 0) | (w & 4 ? MSG_DONTROUTE : 0) | (w & 8 ? MSG_WAITALL : 0);
    return !(w & ~0x802Fu);
}

// ---- khởi động ----
F(WSAStartup) {
    u32 v = U32(0) & 0xffff, major = v & 0xff, minor = v >> 8; u8 *d = P(u8, 1);
    if (!d) return WSAEFAULT;
    if (!major) return WSAVERNOTSUPPORTED;
    if (major > 2 || (major == 2 && minor > 2)) v = 0x202; else if (major == 1) v = minor ? 0x101 : 1; else v = 2 | minor << 8;
    memset(d, 0, 408);
    *(u16 *)d = (u16)v; *(u16 *)(d + 2) = 0x202;
    if (major == 1) *(u16 *)(d + 4) = 32767, *(u16 *)(d + 6) = 65467;
    strcpy((char *)d + 16, "WinSock 2.0"); strcpy((char *)d + 273, "Running");
    atomic_fetch_add(&started, 1);
    return 0;
}
F(WSACleanup) {
    int n = atomic_load(&started);
    while (n > 0 && !atomic_compare_exchange_weak(&started, &n, n - 1)) { }
    return n > 0 ? 0 : wfail(c, WSANOTINITIALISED);
}
F(WSAGetLastError) { return get_err(c); }
F(WSASetLastError) { set_err(c, U32(0)); return 0; }
F(WSAIsBlocking) { return 0; }
F(WSASetBlockingHook) { return fail0(c, WSAEOPNOTSUPP); }
F(WSAUnhookBlockingHook) { return wfail(c, WSAEOPNOTSUPP); }
F(WSACancelBlockingCall) { return wfail(c, WSAEOPNOTSUPP); }

// ---- mở, đóng ----
static u64 open_socket(Cpu *c, int af, int type, int proto, bool overlapped) {
    if (!atomic_load(&started)) return sfail(c, WSANOTINITIALISED);
    if (!af) af = AF_INET;
    if (af != AF_INET && af != WIN_INET6 && af != AF_UNIX) return sfail(c, WSAEAFNOSUPPORT);
    if (!type) type = proto == IPPROTO_UDP ? SOCK_DGRAM : proto == IPPROTO_TCP || !proto ? SOCK_STREAM : SOCK_RAW;
    if (type < 1 || type > 5) return sfail(c, WSAESOCKTNOSUPPORT);
    if (af != AF_UNIX && proto && ((type == SOCK_STREAM && proto != IPPROTO_TCP) || (type == SOCK_DGRAM && proto != IPPROTO_UDP))) return sfail(c, WSAEPROTONOSUPPORT);
    int host = af == WIN_INET6 ? AF_INET6 : af, fd = raw_socket(host, type, proto);
    const bool ping = fd < 0 && type == SOCK_RAW && (errno == EPERM || errno == EACCES) && proto == (af == WIN_INET6 ? IPPROTO_ICMPV6 : IPPROTO_ICMP) && (fd = ping_socket(host)) >= 0;
    if (fd < 0) return sfail(c, type == SOCK_RAW && (errno == EPERM || errno == EACCES || errno == EPROTONOSUPPORT) ? WSAEACCES : wsa_error(errno));
    Sock *s = sock_wrap(fd, host, type, type == SOCK_STREAM ? (af == AF_UNIX ? 0 : IPPROTO_TCP) : type == SOCK_DGRAM ? IPPROTO_UDP : proto);
    s->overlapped = overlapped; s->ping = ping;
    return sock_publish(c, s);
}
F(socket) { return open_socket(c, I32(0), I32(1), I32(2), true); }
F(WSASocketW) { // WSAPROTOCOL_INFO: họ, kiểu, giao thức nằm cùng chỗ ở bản A và W
    const u8 *info = P(u8, 3); int v[3] = { I32(0), I32(1), I32(2) };
    if (info) {
        u32 h = *(const u32 *)(info + 112); // do WSADuplicateSocket của chính tiến trình này điền
        if (h) { Obj *o = handle_get(h, OBJ_SOCKET); if (!o) return sfail(c, WSAEINVAL); u64 n = handle_new(o); if (!n) obj_put(o); return n ? n : sfail(c, WSAEMFILE); }
        if (v[0] == -1 || !v[0]) v[0] = *(const i32 *)(info + 76);
        if (v[1] == -1 || !v[1]) v[1] = *(const i32 *)(info + 88);
        if (v[2] == -1 || !v[2]) v[2] = *(const i32 *)(info + 92);
    }
    return open_socket(c, v[0], v[1], v[2], U32(5) & 1);
}
// Classic Winsock calls clear the previous would-block error on success.
static u64 sync_socket_result(Cpu *c, u32 error, u64 value) {
    if (error) return wfail(c, error);
    set_err(c, 0);
    return value;
}
F(closesocket) {
    u64 h = arg(c, 0); Sock *s = sock_get(c, h);
    if (!s) return ERR32;
    pthread_mutex_lock(&s->mu);
    atomic_store(&s->closed, true); s->mask = 0;
    cancel_ops_as(s, 0, 0, true); afd_check(s);
    pthread_mutex_unlock(&s->mu);
    if (atomic_load(&s->blockers)) shutdown(s->fd, SHUT_RDWR); // có luồng đang chờ trên fd này: đánh thức
    bool ok = handle_close(h);
    obj_put(&s->o);
    return sync_socket_result(c, ok ? 0 : WSAENOTSOCK, 0);
}
F(shutdown) {
    Sock *s = sock_get(c, arg(c, 0)); int how = I32(1); u32 e = 0;
    if (!s) return ERR32;
    if (s->connecting) settle(s);
    if (how < 0 || how > 2) e = WSAEINVAL;
    else if (s->type == SOCK_STREAM && !s->connected && !s->listening) e = WSAENOTCONN;
    else {
        int r = shutdown(s->fd, how);
        if (r && errno != ENOTCONN) e = wsa_error(errno);
        else { pthread_mutex_lock(&s->mu); s->shut |= how == 2 ? 3 : (u8)(how + 1); pthread_mutex_unlock(&s->mu); }
    }
    obj_put(&s->o);
    return sync_socket_result(c, e, 0);
}

static bool port_taken(Sock *me, const Addr *a) { // cổng đang có socket khác của tiến trình giữ, hay chỉ còn TIME_WAIT
    bool hit = false;
    pthread_mutex_lock(&net_mu);
    for (Sock *s = all_socks; s && !hit; s = s->next)
        hit = s != me && s->bound && !s->closed && s->type == me->type && s->af == me->af && port_of(&s->local) == port_of(a) && (addr_any(&s->local) || addr_any(a) || addr_same_host(&s->local, a));
    pthread_mutex_unlock(&net_mu);
    return hit;
}
static u32 do_bind(Sock *s, Addr *a, socklen_t len) {
    int one = 1, zero = 0;
    if (a->sa.sa_family != s->af) return WSAEAFNOSUPPORT;
    if (s->bound) return WSAEINVAL;
    int r = bind(s->fd, &a->sa, len);
    if (r && errno == EADDRINUSE && s->type == SOCK_STREAM && s->af != AF_UNIX && !s->reuse && !port_taken(s, a)) { // Windows cho dùng lại cổng còn kẹt ở TIME_WAIT
        setsockopt(s->fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
        if ((r = bind(s->fd, &a->sa, len))) { int e = errno; setsockopt(s->fd, SOL_SOCKET, SO_REUSEADDR, &zero, sizeof zero); errno = e; }
    }
    if (r) return wsa_error(errno);
    if (s->type == SOCK_STREAM && s->af != AF_UNIX) setsockopt(s->fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one); // để TIME_WAIT của các kết nối sau này không chặn lượt bind sau
    socklen_t n = sizeof s->local; getsockname(s->fd, &s->local.sa, &n);
    s->bound = true;
    return 0;
}
F(bind) {
    Sock *s = sock_get(c, arg(c, 0)); Addr a; socklen_t n;
    if (!s) return ERR32;
    const int want = s->af == AF_INET6 ? WIN_INET6 : s->af; // sai họ địa chỉ được báo trước cả sai độ dài
    u32 e = P(void, 1) && I32(2) >= 16 && *P(u16, 1) != want ? WSAEAFNOSUPPORT : addr_in(P(void, 1), I32(2), &a, &n);
    if (!e) e = do_bind(s, &a, n);
    obj_put(&s->o);
    return e ? wfail(c, e) : 0;
}
F(listen) {
    Sock *s = sock_get(c, arg(c, 0)); int k = I32(1); u32 e = 0;
    if (!s) return ERR32;
    if (k < 0) k = k == INT_MIN ? 4096 : -k; // SOMAXCONN_HINT
    if (k > 4096) k = 4096;
    if (s->type != SOCK_STREAM) e = WSAEOPNOTSUPP;
    else if (!s->bound) e = WSAEINVAL;
    else if (s->connected || s->connecting) e = WSAEISCONN;
    else if (listen(s->fd, k)) e = wsa_error(errno);
    else { s->listening = true; if (s->mask) { pthread_mutex_lock(&s->mu); watch(s); net_events(s); pthread_mutex_unlock(&s->mu); } }
    obj_put(&s->o);
    return e ? wfail(c, e) : 0;
}

static u64 do_accept(Cpu *c, u64 cond, u64 cond_data) {
    Sock *s = sock_get(c, arg(c, 0)); void *out = P(void, 1); i32 *outlen = P(i32, 2); u32 e = 0; Addr a; socklen_t n = 0; int fd = -1;
    if (!s) return BAD;
    int need = s->af == AF_INET6 ? 28 : s->af == AF_INET ? 16 : 2;
    if (!s->listening) e = s->type == SOCK_STREAM ? WSAEINVAL : WSAEOPNOTSUPP;
    else if (out && (!outlen || *outlen < need)) e = WSAEFAULT;
    while (!e && (fd = accept_fd(s, &a, &n)) < 0) {
        if (fd != AGAIN) e = (u32)-fd;
        else if (s->nonblock) e = WSAEWOULDBLOCK;
        else e = block_on(s, POLLIN, -1);
    }
    u64 h = BAD;
    if (!e && cond) {
        u8 peer[128], mine[128]; Addr l; socklen_t ln = sizeof l; getsockname(fd, &l.sa, &ln);
        WsaBuf id = { (u32)addr_out(&a, n, peer, sizeof peer), 0, (u64)peer }, me = { (u32)addr_out(&l, ln, mine, sizeof mine), 0, (u64)mine }, none = { 0, 0, 0 }; u32 group = 0;
        u32 say = (u32)guest_call(c, cond, 8, (u64[]){ (u64)&id, (u64)&none, 0, 0, (u64)&me, (u64)&none, (u64)&group, cond_data });
        if (say) { struct linger now = { 1, 0 }; setsockopt(fd, SOL_SOCKET, SO_LINGER, &now, sizeof now); close(fd); e = say == 2 ? WSATRY_AGAIN : WSAECONNREFUSED; }
    }
    if (!e) {
        Sock *t = sock_wrap(fd, s->af, s->type, s->proto); t->overlapped = s->overlapped;
        t->connected = t->bound = true; t->since = now_ns(); t->nonblock = s->nonblock; t->rcv_ms = s->rcv_ms; t->snd_ms = s->snd_ms; t->reuse = s->reuse;
        socklen_t ln = sizeof t->local; getsockname(fd, &t->local.sa, &ln);
        if (out) { if (n <= 2 && s->af == AF_UNIX) a.un.sun_path[0] = 0; *outlen = addr_out(&a, n, out, *outlen); } else if (outlen) *outlen = 0;
        h = sock_publish(c, t);
        if (h != BAD) {
            pthread_mutex_lock(&s->mu);
            int mask = s->mask; Obj *ev = s->event ? obj_ref(s->event) : NULL; t->hwnd = s->hwnd; t->msg = s->msg;
            pthread_mutex_unlock(&s->mu);
            pthread_mutex_lock(&t->mu);
            t->event = ev; t->posted = FD_CONNECT_; t->mask = mask;
            if (mask) { watch(t); net_events(t); }
            pthread_mutex_unlock(&t->mu);
        }
    }
    rearm(s, FD_ACCEPT_);
    obj_put(&s->o);
    return e ? sfail(c, e) : h;
}
F(accept) { return do_accept(c, 0, 0); }
F(WSAAccept) { return do_accept(c, arg(c, 3), arg(c, 4)); }

static u64 do_connect(Cpu *c) {
    Sock *s = sock_get(c, arg(c, 0)); Addr a; socklen_t n; i64 until = -1;
    if (!s) return ERR32;
    int e = (int)addr_in(P(void, 1), I32(2), &a, &n);
    if (!e) {
        bool stream = s->type == SOCK_STREAM;
        if (stream) until = now_ns() + 21000000000ll; // Windows bỏ cuộc sau 21 giây, Linux tới hơn hai phút
        pthread_mutex_lock(&s->mu);
        e = connect_try(s, &a, n);
        if (e == AGAIN && s->mask) watch(s);
        if (!e) { socklen_t ln = sizeof s->local; getsockname(s->fd, &s->local.sa, &ln); if (s->mask) { watch(s); net_events(s); } }
        pthread_mutex_unlock(&s->mu);
        if (s->nonblock) { if (e == AGAIN || (!e && stream && s->af != AF_UNIX)) e = WSAEWOULDBLOCK; } // TCP không chặn của Windows luôn trả WOULDBLOCK, kể cả khi nối được tức thì
        else while (e == AGAIN) {
            e = (int)block_on(s, POLLOUT, until);
            pthread_mutex_lock(&s->mu);
            if (!e) e = connect_poll(s);
            else if (e == WSAETIMEDOUT) { struct sockaddr un = { .sa_family = AF_UNSPEC }; connect(s->fd, &un, sizeof un); s->connecting = false; }
            pthread_mutex_unlock(&s->mu);
        }
        if (e && e != WSAEWOULDBLOCK && e != WSAEISCONN && e != WSAEALREADY) s->failed = false; // lượt gọi chặn đã báo lỗi rồi, ổ dùng lại được
    }
    obj_put(&s->o);
    return e ? wfail(c, (u32)e) : 0;
}
F(connect) { return do_connect(c); }

// ---- gửi, nhận ----
static u64 send_result(Cpu *c, Sock *s, u32 e, u64 n) { obj_put(&s->o); return e ? wfail(c, e) : n; }
static u64 send_simple(Cpu *c, u64 to, int tolen) {
    Sock *s = sock_get(c, arg(c, 0)); struct iovec v = { P(void, 1), U32(2) }; int f; Addr a; socklen_t n = 0; size_t k = 0;
    if (!s) return ERR32;
    u32 e = I32(2) < 0 || !msg_flags(U32(3), &f) ? WSAEOPNOTSUPP : !v.iov_base && v.iov_len ? WSAEFAULT : 0;
    if (!e && to && (s->type != SOCK_STREAM || !s->connected)) { e = addr_in((void *)to, tolen, &a, &n); if (!e && a.sa.sa_family != s->af) e = WSAEAFNOSUPPORT; if (!e) e = net_check(&a); if (!e && !port_of(&a) && s->af != AF_UNIX && s->type != SOCK_RAW) e = WSAEADDRNOTAVAIL; }
    if (!e) e = do_send(s, &v, 1, f, &a, n, &k);
    obj_put(&s->o);
    return sync_socket_result(c, e, k);
}
F(send) { return send_simple(c, 0, 0); }
F(sendto) { return send_simple(c, arg(c, 4), I32(5)); }
// Windows rejects these combinations before consuming bytes. A PEEK loop would
// otherwise copy the same partial record into successive output segments.
static bool invalid_waitall(Sock *s, int flags, bool overlapped) {
    return (flags & MSG_WAITALL) && ((flags & (MSG_PEEK | MSG_OOB)) ||
           s->type != SOCK_STREAM || (!overlapped && s->nonblock));
}
static u64 recv_simple(Cpu *c, void *from, i32 *fromlen) {
    Sock *s = sock_get(c, arg(c, 0)); struct iovec v = { P(void, 1), U32(2) }; int f; Addr a; size_t k = 0;
    struct msghdr m = { .msg_iov = &v, .msg_iovlen = 1, .msg_name = &a, .msg_namelen = sizeof a };
    if (!s) return ERR32;
    u32 e = I32(2) < 0 || !msg_flags(U32(3), &f) ? WSAEOPNOTSUPP : !v.iov_base && v.iov_len ? WSAEFAULT : from && (!fromlen || *fromlen < (s->af == AF_INET6 ? 28 : 16)) ? WSAEFAULT : 0;
    if (!e && invalid_waitall(s, f, false)) e = WSAEOPNOTSUPP;
    if (!e && s->type != SOCK_STREAM && !s->bound) e = WSAEINVAL; // chưa bind thì không có gì để nhận
    if (!e) e = do_recv(s, &m, f, &k);
    if ((!e || e == WSAEMSGSIZE) && from && m.msg_namelen && s->type != SOCK_STREAM) *fromlen = addr_out(&a, m.msg_namelen, from, *fromlen);
    obj_put(&s->o);
    return sync_socket_result(c, e, k);
}
F(recv) { return recv_simple(c, NULL, NULL); }
F(recvfrom) { return recv_simple(c, P(void, 4), P(i32, 5)); }

static u64 wsa_send(Cpu *c, u64 to, int tolen, u64 ov, u64 fn) {
    Sock *s = sock_get(c, arg(c, 0)); const WsaBuf *b = P(WsaBuf, 1); u32 n = U32(2), *bytes = P(u32, 3); int f; Addr a; socklen_t alen = 0; size_t k = 0;
    if (!s) return ERR32;
    u32 e = !msg_flags(U32(4), &f) ? WSAEOPNOTSUPP : (n && !b) || n > 65536 ? WSAEINVAL : 0;
    if (!e && to && (s->type != SOCK_STREAM || !s->connected)) { e = addr_in((void *)to, tolen, &a, &alen); if (!e && a.sa.sa_family != s->af) e = WSAEAFNOSUPPORT; if (!e) e = net_check(&a); }
    if (e) return send_result(c, s, e, 0);
    if (ov) {
        Op *o = op_new(OP_SEND, b, n); o->flags = f; o->to = a; o->tolen = alen; if (alen) s->bound = true;
        u64 r = op_submit(c, s, o, 1, ov, fn, bytes);
        if (s->mask && r) rearm(s, FD_WRITE_);
        if (!r) set_err(c, 0);
        obj_put(&s->o);
        return r;
    }
    struct iovec few[16], *v = n <= 16 ? few : malloc(n * sizeof *v);
    for (u32 i = 0; i < n; i++) v[i] = (struct iovec){ (void *)b[i].buf, b[i].len };
    e = do_send(s, v, (int)n, f, &a, alen, &k);
    if (v != few) free(v);
    if (bytes) *bytes = (u32)k;
    obj_put(&s->o);
    return sync_socket_result(c, e, 0);
}
F(WSASend) { return wsa_send(c, 0, 0, arg(c, 5), arg(c, 6)); }
F(WSASendTo) { return wsa_send(c, arg(c, 5), I32(6), arg(c, 7), arg(c, 8)); }
static u64 wsa_recv(Cpu *c, u64 from, u64 fromlen, u64 ov, u64 fn) {
    Sock *s = sock_get(c, arg(c, 0)); const WsaBuf *b = P(WsaBuf, 1); u32 n = U32(2), *bytes = P(u32, 3), *flags = P(u32, 4); int f = 0; size_t k = 0; Addr a;
    if (!s) return ERR32;
    u32 e = !flags ? WSAEFAULT : !msg_flags(*flags, &f) ? WSAEOPNOTSUPP : !b || !n || n > 65536 ? WSAEINVAL : 0;
    if (!e && invalid_waitall(s, f, ov != 0)) e = WSAEOPNOTSUPP;
    if (!e && s->type != SOCK_STREAM && !s->bound) e = WSAEINVAL;
    if (e) return send_result(c, s, e, 0);
    if (ov) {
        Op *o = op_new(OP_RECV, b, n); o->flags = f; o->pflags = (u64)flags; if (s->type != SOCK_STREAM) o->from = from, o->fromlen = fromlen;
        u64 r = op_submit(c, s, o, 0, ov, fn, bytes);
        if (s->mask) rearm(s, f & MSG_OOB ? FD_OOB_ : FD_READ_);
        if (!r) set_err(c, 0);
        obj_put(&s->o);
        return r;
    }
    struct iovec few[16], *v = n <= 16 ? few : malloc(n * sizeof *v);
    for (u32 i = 0; i < n; i++) v[i] = (struct iovec){ (void *)b[i].buf, b[i].len };
    struct msghdr m = { .msg_iov = v, .msg_iovlen = n > IOV_MAX ? IOV_MAX : n, .msg_name = &a, .msg_namelen = sizeof a };
    e = do_recv(s, &m, f, &k);
    if (v != few) free(v);
    if (bytes) *bytes = (u32)k;
    *flags = e == WSAEMSGSIZE ? 0x8000 : 0;
    if ((!e || e == WSAEMSGSIZE) && from && m.msg_namelen && s->type != SOCK_STREAM) { i32 *fl = (i32 *)fromlen; if (fl) *fl = addr_out(&a, m.msg_namelen, (void *)from, *fl); }
    obj_put(&s->o);
    return sync_socket_result(c, e, 0);
}
F(WSARecv) { return wsa_recv(c, 0, 0, arg(c, 5), arg(c, 6)); }
F(WSARecvFrom) { return wsa_recv(c, arg(c, 5), arg(c, 6), arg(c, 7), arg(c, 8)); }
F(WSARecvEx) { u64 n = recv_simple(c, NULL, NULL); return n; }

// WSAMSG: tên, WSABUF, và phần điều khiển (IP_PKTINFO...) mà thư viện QUIC cần
typedef struct { u64 name; i32 namelen; u32 pad; u64 bufs; u32 n, pad2; WsaBuf control; u32 flags; } WsaMsg;
typedef struct { u64 len; i32 level, type; } Cmsg; // cùng khuôn 64 bit với Linux, khác số hiệu
static size_t cmsg_in(const WsaBuf *w, u8 *out, size_t cap) {
    size_t at = 0; const u8 *p = (const u8 *)w->buf;
    for (u32 o = 0; o + sizeof(Cmsg) <= w->len;) {
        const Cmsg *h = (const Cmsg *)(p + o); const u8 *d = p + o + 16; size_t n = h->len < 16 ? 0 : h->len - 16; Cmsg x = { 0, h->level, 0 }; u8 v[32] = { 0 }; size_t vn = 0;
        if (o + h->len > w->len || h->len < 16) break;
        if (h->level == IPPROTO_IP && h->type == 19 && n >= 8) { x.type = IP_PKTINFO; memcpy(v, d + 4, 4); memcpy(v + 4, d, 4); vn = 12; } // {địa chỉ, giao diện} -> {giao diện, địa chỉ nguồn, đích}
        else if (h->level == IPPROTO_IPV6 && h->type == 19 && n >= 20) { x.type = IPV6_PKTINFO; memcpy(v, d, 20); vn = 20; }
        else if (h->level == IPPROTO_IP && (h->type == 3 || h->type == 50) && n >= 4) { x.type = IP_TOS; memcpy(v, d, 4); vn = 4; }
        else if (h->level == IPPROTO_IPV6 && (h->type == 39 || h->type == 50) && n >= 4) { x.type = IPV6_TCLASS; memcpy(v, d, 4); vn = 4; }
        if (vn && at + 16 + ((vn + 7) & ~7ull) <= cap) { x.len = 16 + vn; memcpy(out + at, &x, 16); memcpy(out + at + 16, v, vn); at += 16 + ((vn + 7) & ~7ull); }
        o += (u32)((h->len + 7) & ~7ull);
    }
    return at;
}
static void cmsg_out(const struct msghdr *m, WsaBuf *w) {
    u32 at = 0;
    for (struct cmsghdr *h = CMSG_FIRSTHDR(m); h; h = CMSG_NXTHDR((struct msghdr *)m, h)) {
        const u8 *d = CMSG_DATA(h); u8 v[32] = { 0 }; size_t vn = 0; Cmsg x = { 0, h->cmsg_level, 0 };
        if (h->cmsg_level == IPPROTO_IP && h->cmsg_type == IP_PKTINFO) { x.type = 19; memcpy(v, d + 8, 4); memcpy(v + 4, d, 4); vn = 8; }
        else if (h->cmsg_level == IPPROTO_IPV6 && h->cmsg_type == IPV6_PKTINFO) { x.type = 19; memcpy(v, d, 20); vn = 20; }
        else if (h->cmsg_level == IPPROTO_IP && h->cmsg_type == IP_TOS) { x.type = 50; v[0] = d[0] & 3; vn = 4; }
        else if (h->cmsg_level == IPPROTO_IPV6 && h->cmsg_type == IPV6_TCLASS) { x.type = 50; v[0] = d[0] & 3; vn = 4; }
        else if (h->cmsg_level == IPPROTO_IP && h->cmsg_type == IP_TTL) { x.type = 21; memcpy(v, d, 4); vn = 4; }
        if (vn && at + 16 + ((vn + 7) & ~7ull) <= w->len) { x.len = 16 + vn; memcpy((u8 *)w->buf + at, &x, 16); memcpy((u8 *)w->buf + at + 16, v, vn); at += 16 + (u32)((vn + 7) & ~7ull); }
    }
    w->len = at;
}
F(WSARecvMsg) { // (s, msg, bytes, ov, fn)
    Sock *s = sock_get(c, arg(c, 0)); WsaMsg *w = P(WsaMsg, 1); u32 *bytes = P(u32, 2); u64 ov = arg(c, 3); int f;
    if (!s) return ERR32;
    if (!w || !w->bufs || s->type == SOCK_STREAM || !msg_flags(w->flags, &f)) return send_result(c, s, WSAEINVAL, 0);
    u64 tmp[4] = { 0 }; Op *o = op_new(OP_RECV, (const WsaBuf *)w->bufs, w->n);
    o->flags = f; o->from = w->name; o->fromlen = w->name ? (u64)&w->namelen : 0; o->pflags = (u64)&w->flags; o->msg = true; if (w->control.buf && w->control.len) o->control = (u64)&w->control;
    u64 r;
    if (ov) r = op_submit(c, s, o, 0, ov, arg(c, 4), bytes);
    else { // bản đồng bộ: một lượt chồng lấp tại chỗ rồi chờ
        r = op_submit(c, s, o, 0, (u64)tmp, 0, bytes);
        if (r && get_err(c) == ERR_PENDING) {
            i64 until = s->nonblock ? 0 : limit(s->rcv_ms);
            if (!until || !socket_wait((u64)tmp, until)) { if (socket_cancel(&s->o, (u64)tmp, 0)) return send_result(c, s, until ? WSAETIMEDOUT : WSAEWOULDBLOCK, 0); }
            u32 e = net_status_error((u32)tmp[0], true); if (bytes) *bytes = (u32)tmp[1];
            r = e ? wfail(c, e) : 0;
        }
    }
    obj_put(&s->o);
    return r;
}
F(WSASendMsg) { // (s, msg, flags, bytes, ov, fn): gói tin nên gửi được ngay, không cần xếp hàng
    Sock *s = sock_get(c, arg(c, 0)); const WsaMsg *w = P(WsaMsg, 1); u32 *bytes = P(u32, 3); u64 ov = arg(c, 4); Addr a; socklen_t n = 0; int f; u8 ctl[256]; size_t k = 0;
    if (!s) return ERR32;
    u32 e = !w || !msg_flags(U32(2), &f) || w->n > 64 ? WSAEINVAL : w->name ? addr_in((void *)w->name, w->namelen, &a, &n) : 0;
    if (!e && n) e = net_check(&a);
    if (e) return send_result(c, s, e, 0);
    struct iovec v[64]; const WsaBuf *b = (const WsaBuf *)w->bufs;
    for (u32 i = 0; i < w->n; i++) v[i] = (struct iovec){ (void *)b[i].buf, b[i].len };
    struct msghdr m = { .msg_name = n ? &a : NULL, .msg_namelen = n, .msg_iov = v, .msg_iovlen = w->n, .msg_control = ctl };
    if (!(m.msg_controllen = w->control.buf ? cmsg_in(&w->control, ctl, sizeof ctl) : 0)) m.msg_control = NULL;
    if (n) s->bound = true;
    for (int r; (r = send_try(s, &m, f, &k)) != 0;) { e = r == AGAIN ? s->nonblock ? WSAEWOULDBLOCK : block_on(s, POLLOUT, limit(s->snd_ms)) : (u32)r; if (e) break; }
    if (bytes) *bytes = (u32)k;
    if (!e && ov) { Op *o = op_new(OP_SEND, NULL, 0); o->got = k; o->kind = OP_DISCONNECT; u64 r = op_submit(c, s, o, 1, ov, arg(c, 5), NULL); obj_put(&s->o); return r; }
    return send_result(c, s, e, 0);
}

F(WSAGetOverlappedResult) {
    Sock *s = sock_get(c, arg(c, 0)); u64 *v = P(u64, 1);
    if (!s) return 0;
    obj_put(&s->o);
    if (__atomic_load_n(&v[0], __ATOMIC_ACQUIRE) == ST_PENDING) {
        if (!U32(3)) return fail0(c, ERR_INCOMPLETE);
        socket_wait((u64)v, -1);
    }
    u32 e = net_status_error((u32)__atomic_load_n(&v[0], __ATOMIC_ACQUIRE), true);
    if (arg(c, 2)) *P(u32, 2) = (u32)v[1];
    if (arg(c, 4)) *P(u32, 4) = (u32)v[2];
    return e ? fail0(c, e) : 1;
}
// ReadFile và WriteFile trên socket (nt_core.c gọi sang)
u64 socket_file_io(Cpu *c, Obj *o_, void *buf, u32 n, u32 *done, u64 ov, bool wr) {
    Sock *s = (Sock *)o_; WsaBuf b = { n, 0, (u64)buf }; u32 e = 0; size_t k = 0;
    if (!ov && s->overlapped) { if (done) *done = 0; set_err(c, ERR_PARAM); return 0; } // ổ chồng lấp đòi OVERLAPPED, như mọi handle FILE_FLAG_OVERLAPPED
    if (ov) { if (op_submit(c, s, op_new(wr ? OP_SEND : OP_RECV, &b, 1), wr, ov, 0, done)) e = get_err(c); }
    else {
        struct iovec v = { buf, n }; struct msghdr m = { .msg_iov = &v, .msg_iovlen = 1 };
        e = wr ? do_send(s, &v, 1, 0, NULL, 0, &k) : do_recv(s, &m, 0, &k);
        if (done) *done = (u32)k;
    }
    if (!e) return 1;
    set_err(c, e == ERR_PENDING ? e : net_status_error(error_status(e), false));
    return 0;
}

// ---- hàm mở rộng của mswsock ----
F(AcceptEx) { // (nghe, nhận, bộ đệm, số byte nhận, cỡ địa chỉ mình, cỡ địa chỉ bạn, *bytes, ov)
    Sock *s = sock_get(c, arg(c, 0)), *p = s ? sock_get(c, arg(c, 1)) : NULL; u8 *buf = P(u8, 2); u32 n = U32(3), l = U32(4), r = U32(5); u64 ov = arg(c, 7);
    if (!s || !p) { if (s) obj_put(&s->o); return 0; }
    u32 need = s->af == AF_INET6 ? 28 + 16 : 16 + 16, e = !s->listening ? WSAEINVAL : l < need || r < need || !ov ? ERR_PARAM : p->connected || p->bound ? WSAEINVAL : 0;
    if (e) { obj_put(&s->o); obj_put(&p->o); return fail0(c, e); }
    WsaBuf b = { n, 0, (u64)buf }; Op *o = op_new(OP_ACCEPT, &b, 1);
    o->peer = p; o->local_len = l; o->remote_len = r; o->from = (u64)(buf + n);
    u64 v = op_submit(c, s, o, 0, ov, 0, P(u32, 6));
    obj_put(&s->o);
    return v == 0;
}
F(GetAcceptExSockaddrs) { // (bộ đệm, số byte nhận, cỡ mình, cỡ bạn, **mình, *cỡ, **bạn, *cỡ)
    u8 *b = P(u8, 0) + U32(1), *r = b + U32(2);
    *P(u64, 4) = (u64)(b + 8); *P(i32, 5) = *(i32 *)b; *P(u64, 6) = (u64)(r + 8); *P(i32, 7) = *(i32 *)r;
    return 0;
}
F(ConnectEx) { // (s, địa chỉ, cỡ, dữ liệu gửi kèm, cỡ, *bytes, ov)
    Sock *s = sock_get(c, arg(c, 0)); Addr a; socklen_t n; u64 ov = arg(c, 6); WsaBuf b = { U32(4), 0, arg(c, 3) };
    if (!s) return 0;
    u32 e = !ov ? ERR_PARAM : addr_in(P(void, 1), I32(2), &a, &n);
    if (!e && !s->bound) e = WSAEINVAL; // ConnectEx đòi bind trước
    if (e) { obj_put(&s->o); return fail0(c, e); }
    pthread_mutex_lock(&s->mu); int k = connect_try(s, &a, n); pthread_mutex_unlock(&s->mu);
    if (k && k != AGAIN) { obj_put(&s->o); return fail0(c, (u32)k); }
    u64 v = op_submit(c, s, op_new(OP_CONNECT, &b, b.buf && b.len ? 1 : 0), 1, ov, 0, P(u32, 5));
    obj_put(&s->o);
    return v == 0;
}
static void renew(Sock *s) { // TF_REUSE_SOCKET: ổ trở lại như mới
    int fd = raw_socket(s->af, s->type, s->proto);
    if (fd < 0) return;
    pthread_mutex_lock(&s->mu); dup3(fd, s->fd, O_CLOEXEC); s->in_epoll = false; s->bound = s->connected = s->connecting = s->failed = false; s->shut = 0; s->posted = s->pending = 0;
    atomic_store(&s->tcp_reset, false);
    pthread_mutex_unlock(&s->mu);
    close(fd);
}
F(DisconnectEx) { // (s, ov, cờ, 0)
    Sock *s = sock_get(c, arg(c, 0)); u64 ov = arg(c, 1), r = 0;
    if (!s) return 0;
    if (s->type != SOCK_STREAM || !s->connected) { obj_put(&s->o); return fail0(c, WSAENOTCONN); }
    shutdown(s->fd, SHUT_WR); s->shut |= 2;
    if (U32(2) & 2) renew(s);
    if (ov) r = op_submit(c, s, op_new(OP_DISCONNECT, NULL, 0), 1, ov, 0, NULL);
    obj_put(&s->o);
    return r == 0;
}
F(TransmitFile) { // (s, tệp, số byte, cỡ mỗi lượt, ov, {đầu, cỡ, cuối, cỡ}, cờ)
    Sock *s = sock_get(c, arg(c, 0)); u64 hf = arg(c, 1), ov = arg(c, 4), tmp[4] = { 0 }; const u64 *t = P(u64, 5); struct stat st;
    if (!s) return 0;
    if (!s->connected) { obj_put(&s->o); return fail0(c, WSAENOTCONN); }
    WsaBuf b[2] = { { t ? (u32)t[1] : 0, 0, t ? t[0] : 0 }, { t ? (u32)t[3] : 0, 0, t ? t[2] : 0 } }; Op *o = op_new(OP_FILE, b, 2);
    if (hf) {
        int fd = handle_fd(hf);
        if (fd < 0 || (o->file = fcntl(fd, F_DUPFD_CLOEXEC, 3)) < 0 || fstat(o->file, &st)) { op_free(o); obj_put(&s->o); return fail0(c, ERR_HANDLE); }
        o->off = ov ? (off_t)((const u64 *)ov)[2] : lseek(fd, 0, SEEK_CUR);
        o->left = U32(2) ? U32(2) : st.st_size > o->off ? (u64)(st.st_size - o->off) : 0;
    }
    o->flags = (int)U32(6);
    u64 r = op_submit(c, s, o, 1, ov ? ov : (u64)tmp, 0, NULL);
    if (r && !ov && get_err(c) == ERR_PENDING) { socket_wait((u64)tmp, -1); u32 e = net_status_error((u32)tmp[0], true); r = e ? wfail(c, e) : 0; }
    if (!r && U32(6) & 2) renew(s);
    obj_put(&s->o);
    return r == 0;
}

// ---- tùy chọn ----
enum { SOL_WIN = 0xffff };
typedef struct { int level, name, hlevel, hname; } OptMap;
static const OptMap opt_map[] = { // tùy chọn kiểu số nguyên, chỉ khác số hiệu
    { SOL_WIN, 0x0001, SOL_SOCKET, SO_DEBUG }, { SOL_WIN, 0x0008, SOL_SOCKET, SO_KEEPALIVE }, { SOL_WIN, 0x0010, SOL_SOCKET, SO_DONTROUTE }, { SOL_WIN, 0x0020, SOL_SOCKET, SO_BROADCAST }, { SOL_WIN, 0x0100, SOL_SOCKET, SO_OOBINLINE },
    { SOL_WIN, 0x1004, SOL_SOCKET, SO_RCVLOWAT },
    { 6, 1, IPPROTO_TCP, TCP_NODELAY }, { 6, 3, IPPROTO_TCP, TCP_KEEPIDLE }, { 6, 4, IPPROTO_TCP, TCP_MAXSEG }, { 6, 16, IPPROTO_TCP, TCP_KEEPCNT }, { 6, 17, IPPROTO_TCP, TCP_KEEPINTVL },
    { 0, 3, IPPROTO_IP, IP_TOS }, { 0, 4, IPPROTO_IP, IP_TTL }, { 0, 10, IPPROTO_IP, IP_MULTICAST_TTL }, { 0, 11, IPPROTO_IP, IP_MULTICAST_LOOP }, { 0, 19, IPPROTO_IP, IP_PKTINFO }, { 0, 21, IPPROTO_IP, IP_RECVTTL }, { 0, 40, IPPROTO_IP, IP_RECVTOS }, { 0, 50, IPPROTO_IP, IP_RECVTOS }, { 0, 2, IPPROTO_IP, IP_HDRINCL },
    { 0, 71, IPPROTO_IP, IP_MTU_DISCOVER }, { 0, 73, IPPROTO_IP, IP_MTU },
    { 41, 4, IPPROTO_IPV6, IPV6_UNICAST_HOPS }, { 41, 9, IPPROTO_IPV6, IPV6_MULTICAST_IF }, { 41, 10, IPPROTO_IPV6, IPV6_MULTICAST_HOPS }, { 41, 11, IPPROTO_IPV6, IPV6_MULTICAST_LOOP }, { 41, 19, IPPROTO_IPV6, IPV6_RECVPKTINFO }, { 41, 21, IPPROTO_IPV6, IPV6_RECVHOPLIMIT }, { 41, 27, IPPROTO_IPV6, IPV6_V6ONLY },
    { 41, 40, IPPROTO_IPV6, IPV6_RECVTCLASS }, { 41, 50, IPPROTO_IPV6, IPV6_RECVTCLASS }, { 41, 71, IPPROTO_IPV6, IPV6_MTU_DISCOVER }, { 41, 72, IPPROTO_IPV6, IPV6_MTU },
};
static const OptMap *sock_opt_find(int level, int name) { for (size_t k = 0; k < sizeof opt_map / sizeof *opt_map; k++) if (opt_map[k].level == level && opt_map[k].name == name) return &opt_map[k]; return NULL; }

static u32 set_option(Sock *s, int level, int name, const u8 *p, int len) {
    if (!p && len) return WSAEFAULT;
    int v = 0; if (len > 0) memcpy(&v, p, len >= 4 ? 4 : (size_t)len); // BOOL đưa 1 byte cũng được nhận
    const OptMap *o = sock_opt_find(level, name); int r = 0;
    if (level == SOL_WIN) switch (name) {
        case 0x0004: s->reuse = v != 0; return setsockopt(s->fd, SOL_SOCKET, SO_REUSEADDR, &v, sizeof v) ? wsa_error(errno) : 0;
        case ~0x0004: if (v && s->reuse) return WSAEINVAL; s->exclusive = v != 0; return 0;
        case 0x0080: case ~0x0080: { // LINGER {u16 bật, u16 giây}; DONTLINGER là phủ định
            struct linger l = { 0, 0 };
            if (name == 0x0080) { if (len < 4) return WSAEFAULT; u16 w[2]; memcpy(w, p, 4); l.l_onoff = w[0] != 0; l.l_linger = w[1]; }
            return setsockopt(s->fd, SOL_SOCKET, SO_LINGER, &l, sizeof l) ? wsa_error(errno) : 0;
        }
        case 0x1001: s->sndbuf = (u32)v; if (v > 0) setsockopt(s->fd, SOL_SOCKET, SO_SNDBUF, &v, sizeof v); return 0; // 0: Windows bỏ vùng đệm; ở đây giữ mặc định
        case 0x1002: s->rcvbuf = (u32)v; if (v > 0) setsockopt(s->fd, SOL_SOCKET, SO_RCVBUF, &v, sizeof v); return 0;
        case 0x1005: s->snd_ms = (u32)v; return 0;
        case 0x1006: s->rcv_ms = (u32)v; return 0;
        case 0x700B: { // SO_UPDATE_ACCEPT_CONTEXT: giá trị là handle của ổ nghe
            u64 h = 0; memcpy(&h, p, len >= 8 ? 8 : (size_t)len); Obj *l = handle_get(h, OBJ_SOCKET);
            if (!l) return WSAENOTSOCK;
            s->nonblock |= ((Sock *)l)->nonblock; s->unnamed = false; obj_put(l); return 0;
        }
        case 0x7010: s->unnamed = false; return 0; // SO_UPDATE_CONNECT_CONTEXT
        case 0x3002: case 0x3005: case 0x3006: case 0x3007: case 0x3008: case 0x7008: case 0x2002: case 0x0040: case 0x1003: return 0;
        case 0x0002: case 0x1007: case 0x1008: case 0x1009: return WSAENOPROTOOPT;
    }
    if (level == 0) switch (name) {
        case 9: { // IP_MULTICAST_IF: địa chỉ, hoặc 0.x.x.x là số giao diện
            struct ip_mreqn m = { 0 }; u32 h = ntohl((u32)v); if (h && h >> 24 == 0) m.imr_ifindex = (int)h; else m.imr_address.s_addr = (u32)v;
            return setsockopt(s->fd, IPPROTO_IP, IP_MULTICAST_IF, &m, sizeof m) ? wsa_error(errno) : 0;
        }
        case 12: case 13: { // vào, ra nhóm: ip_mreq như nhau; ô thứ hai cũng nhận số giao diện
            if (len < 8) return WSAEFAULT;
            struct ip_mreqn m = { 0 }; memcpy(&m, p, 8); u32 h = ntohl(m.imr_address.s_addr); if (h && h >> 24 == 0) { m.imr_ifindex = (int)h; m.imr_address.s_addr = 0; }
            if (setsockopt(s->fd, IPPROTO_IP, name == 12 ? IP_ADD_MEMBERSHIP : IP_DROP_MEMBERSHIP, &m, sizeof m)) return errno == EADDRINUSE ? WSAEINVAL : wsa_error(errno);
            return 0;
        }
        case 14: case 71: v = name == 71 ? v : v ? IP_PMTUDISC_DO : IP_PMTUDISC_DONT; return setsockopt(s->fd, IPPROTO_IP, IP_MTU_DISCOVER, &v, sizeof v) ? wsa_error(errno) : 0;
        case 15: case 16: { // {nhóm, nguồn, giao diện} bên Windows; {nhóm, giao diện, nguồn} bên Linux
            if (len < 12) return WSAEFAULT;
            u32 w[3]; memcpy(w, p, 12); struct ip_mreq_source m = { { w[0] }, { w[2] }, { w[1] } };
            return setsockopt(s->fd, IPPROTO_IP, name == 15 ? IP_ADD_SOURCE_MEMBERSHIP : IP_DROP_SOURCE_MEMBERSHIP, &m, sizeof m) ? wsa_error(errno) : 0;
        }
        case 22: case 24: case 25: case 31: case 75: case 76: return 0;
    }
    if (level == 41) switch (name) {
        case 12: case 13: if (len < 20) return WSAEFAULT; return setsockopt(s->fd, IPPROTO_IPV6, name == 12 ? IPV6_ADD_MEMBERSHIP : IPV6_DROP_MEMBERSHIP, p, 20) ? wsa_error(errno) : 0;
        case 14: v = v ? IPV6_PMTUDISC_DO : IPV6_PMTUDISC_DONT; return setsockopt(s->fd, IPPROTO_IPV6, IPV6_MTU_DISCOVER, &v, sizeof v) ? wsa_error(errno) : 0;
        case 23: case 24: case 31: case 75: case 76: return 0;
    }
    if (level == 6 && (name == 2 || name == 5 || name == 10 || name == 13 || name == 14 || name == 15)) return 0; // gợi ý cho tầng TCP của Windows
    if (!o) return level == 0 || level == 41 || level == 6 || level == 17 || level == SOL_WIN ? WSAENOPROTOOPT : WSAEINVAL;
    if (level == 6 && s->type != SOCK_STREAM) return WSAENOPROTOOPT;
    if (len < 1) return WSAEFAULT;
    if (level == 41 && name == 27 && s->bound) return WSAEINVAL;
    r = setsockopt(s->fd, o->hlevel, o->hname, &v, sizeof v);
    return r ? wsa_error(errno) : 0;
}
F(setsockopt) { Sock *s = sock_get(c, arg(c, 0)); if (!s) return ERR32; u32 e = set_option(s, I32(1), I32(2), P(u8, 3), I32(4)); obj_put(&s->o); return e ? wfail(c, e) : 0; }
F(setsockopt1) { // wsock32: số hiệu IP của Winsock 1.1 khác bản 2
    static const u8 to[10] = { 0, 1, 9, 10, 11, 12, 13, 4, 3, 14 };
    Sock *s = sock_get(c, arg(c, 0)); int n = I32(2); if (!s) return ERR32;
    if (!I32(1) && n > 0 && n < 10) n = to[n];
    u32 e = set_option(s, I32(1), n, P(u8, 3), I32(4)); obj_put(&s->o); return e ? wfail(c, e) : 0;
}

static void protocol_info(u8 *d, int k, bool wide) { // WSAPROTOCOL_INFO, k: 0 TCP, 1 UDP, 2 TCP6, 3 UDP6
    static const char *const name[] = { "MSAFD Tcpip [TCP/IP]", "MSAFD Tcpip [UDP/IP]", "MSAFD Tcpip [TCP/IPv6]", "MSAFD Tcpip [UDP/IPv6]" };
    static const u8 id[2][16] = { { 0xA0, 0x1A, 0x0F, 0xE7, 0x8B, 0xAB, 0xCF, 0x11, 0x8C, 0xA3, 0x00, 0x80, 0x5F, 0x48, 0xA1, 0x92 }, { 0xC0, 0xB0, 0xEA, 0xF9, 0xD4, 0x26, 0xD0, 0x11, 0xBB, 0xBF, 0x00, 0xAA, 0x00, 0x6C, 0x34, 0xE4 } };
    bool udp = k & 1, six = k & 2; memset(d, 0, wide ? 628 : 372);
    *(u32 *)d = udp ? 0x20609 : 0x20066; *(u32 *)(d + 16) = 8; memcpy(d + 20, id[six], 16); *(u32 *)(d + 36) = 1001u + (u32)k; *(i32 *)(d + 40) = 1;
    *(i32 *)(d + 72) = 2; *(i32 *)(d + 76) = six ? WIN_INET6 : AF_INET; *(i32 *)(d + 80) = *(i32 *)(d + 84) = six ? 28 : 16; *(i32 *)(d + 88) = udp ? 2 : 1; *(i32 *)(d + 92) = udp ? 17 : 6; *(u32 *)(d + 108) = udp ? 65467 : 0;
    if (wide) a2w(name[k], -1, (u16 *)(d + 116), 256); else strcpy((char *)d + 116, name[k]);
}
static u32 get_option(Sock *s, int level, int name, u8 *p, i32 *plen) {
    if (!p || !plen) return WSAEFAULT;
    int len = *plen, v = 0; socklen_t n = sizeof v; bool flag = false; // flag: kiểu BOOL, cho phép vùng nhận 1 byte
    const OptMap *o = sock_opt_find(level, name);
    if (level != SOL_WIN && level != 0 && level != 6 && level != 17 && level != 41) { *plen = 0; return WSAEINVAL; }
    if (level == SOL_WIN && name == 0x0020 && s->type == SOCK_STREAM) return WSAENOPROTOOPT; // SO_BROADCAST chỉ có ở gói tin
    const bool one = (level == 6 && name == 1) || (level == SOL_WIN && name == 0x0008); // TCP_NODELAY, SO_KEEPALIVE: tcpip.sys trả đúng 1 byte
    if (level == SOL_WIN) switch (name) {
        case 0x0002: v = s->listening; flag = true; goto out;
        case 0x0004: v = s->reuse; flag = true; goto out;
        case ~0x0004: v = s->exclusive; flag = true; goto out;
        case 0x0080: case ~0x0080: {
            struct linger l; n = sizeof l; if (getsockopt(s->fd, SOL_SOCKET, SO_LINGER, &l, &n)) return wsa_error(errno);
            if (name != 0x0080) { v = !l.l_onoff; flag = true; goto out; }
            v = (l.l_onoff != 0) | l.l_linger << 16; goto out;
        }
        case 0x1001: v = (int)s->sndbuf; goto out;
        case 0x1002: v = (int)s->rcvbuf; goto out;
        case 0x1003: v = 1; goto out;
        case 0x1005: v = (int)s->snd_ms; goto out;
        case 0x1006: v = (int)s->rcv_ms; goto out;
        case 0x1007:
            settle(s);
            v = (int)pending_error(s);
            if (!v) {
                int err = read_socket_error(s->fd, &v);
                if (err) return wsa_error(err);
                v = remember_reset(s, v) ? 0 : (int)wsa_error(v);
            }
            if (!v) v = (int)atomic_load(&s->conn_err);
            goto out;
        case 0x1008: v = s->type; goto out;
        case 0x2001: case 0x2002: case 0x0040: case 0x3002: case 0x3003: case 0x3005: case 0x3006: case 0x3007: case 0x3008: case 0x7008: goto out;
        case 0x2003: if (s->type == SOCK_STREAM) return WSAENOPROTOOPT; v = 65507; goto out;
        case 0x2004: case 0x2005: { int size = name == 0x2005 ? 628 : 372; if (len < size) return WSAEFAULT; protocol_info(p, (s->type == SOCK_DGRAM) | (s->af == AF_INET6) << 1, name == 0x2005); *plen = size; return 0; }
        case 0x700C: settle(s); v = s->connected ? (int)((now_ns() - s->since) / 1000000000) : -1; goto out;
        case 0x700B: case 0x7010: return WSAENOPROTOOPT;
    }
    if (level == 0 && name == 9) { struct in_addr a; n = sizeof a; if (getsockopt(s->fd, IPPROTO_IP, IP_MULTICAST_IF, &a, &n)) return wsa_error(errno); memcpy(&v, &a, 4); goto out; }
    if (level == 0 && name == 14) { if (getsockopt(s->fd, IPPROTO_IP, IP_MTU_DISCOVER, &v, &n)) return wsa_error(errno); v = v == IP_PMTUDISC_DO; goto out; }
    if (level == 41 && name == 23) { v = 10; goto out; }
    if (level == 6 && (name == 2 || name == 5 || name == 10 || name == 15)) goto out;
    if (!o) *plen = 0;
    if (!o || (level == 6 && s->type != SOCK_STREAM)) return WSAENOPROTOOPT;
    if (getsockopt(s->fd, o->hlevel, o->hname, &v, &n)) return wsa_error(errno);
    flag = (level == SOL_WIN && name <= 0x100) || (level == 6 && name == 1) || (level == 41 && name == 27);
    if (flag) v = v != 0;
out:
    if (len < 4 && !(flag && len >= 1)) return WSAEFAULT;
    if (len < 4 || one) { *p = (u8)v; *plen = 1; } else { memcpy(p, &v, 4); *plen = 4; }
    return 0;
}
F(getsockopt) { Sock *s = sock_get(c, arg(c, 0)); if (!s) return ERR32; u32 e = get_option(s, I32(1), I32(2), P(u8, 3), P(i32, 4)); obj_put(&s->o); return sync_socket_result(c, e, 0); }

static u64 name_out(Cpu *c, bool peer) {
    Sock *s = sock_get(c, arg(c, 0)); i32 *len = P(i32, 2); Addr a; socklen_t n = sizeof a; u32 e = 0;
    if (!s) return ERR32;
    if (s->connecting) settle(s);
    int need = s->af == AF_INET6 ? 28 : s->af == AF_INET ? 16 : 2;
    if (!arg(c, 1) || !len || *len < need) e = WSAEFAULT;
    else if (!peer && !s->bound) e = WSAEINVAL;
    else if (peer && s->unnamed) e = WSAENOTCONN;
    else if (peer ? getpeername(s->fd, &a.sa, &n) : getsockname(s->fd, &a.sa, &n)) e = wsa_error(errno);
    else *len = addr_out(&a, n, P(void, 1), *len);
    obj_put(&s->o);
    return e ? wfail(c, e) : 0;
}
F(getsockname) { return name_out(c, false); }
F(getpeername) { return name_out(c, true); }

// ---- ioctl ----
static u32 set_nonblock(Sock *s, u32 v) { if (!v && s->mask) return WSAEINVAL; s->nonblock = v != 0; return 0; }
static u32 pending_bytes(Sock *s, u32 *out) { int n = 0; if (ioctl(s->fd, FIONREAD, &n)) return s->listening ? WSAEINVAL : wsa_error(errno); *out = (u32)n; return 0; }
F(ioctlsocket) {
    Sock *s = sock_get(c, arg(c, 0)); u32 cmd = U32(1), *p = P(u32, 2), e; int v;
    if (!s) return ERR32;
    if (!p) e = WSAEFAULT;
    else if (cmd == 0x8004667E) e = set_nonblock(s, *p);
    else if (cmd == 0x4004667F) e = pending_bytes(s, p);
    else if (cmd == 0x40047307) { e = ioctl(s->fd, SIOCATMARK, &v) ? wsa_error(errno) : 0; if (!e) *p = v != 0; }
    else if (cmd == 0x8004667D) e = 0;
    else e = WSAEOPNOTSUPP;
    obj_put(&s->o);
    return e ? wfail(c, e) : 0;
}
static u32 ext_function(const Guid *g, u64 *out) {
    static const struct { Guid g; const char *name; } fn[] = {
        { { 0xb5367df1, 0xcbac, 0x11cf, { 0x95, 0xca, 0x00, 0x80, 0x5f, 0x48, 0xa1, 0x92 } }, "AcceptEx" }, { { 0xb5367df2, 0xcbac, 0x11cf, { 0x95, 0xca, 0x00, 0x80, 0x5f, 0x48, 0xa1, 0x92 } }, "GetAcceptExSockaddrs" },
        { { 0xb5367df0, 0xcbac, 0x11cf, { 0x95, 0xca, 0x00, 0x80, 0x5f, 0x48, 0xa1, 0x92 } }, "TransmitFile" }, { { 0x25a207b9, 0xddf3, 0x4660, { 0x8e, 0xe9, 0x76, 0xe5, 0x8c, 0x74, 0x06, 0x3e } }, "ConnectEx" },
        { { 0x7fda2e11, 0x8630, 0x436f, { 0xa0, 0x31, 0xf5, 0x36, 0xa6, 0xee, 0xc1, 0x57 } }, "DisconnectEx" }, { { 0xf689d7c8, 0x6f1f, 0x436b, { 0x8a, 0x53, 0xe5, 0x4f, 0xe3, 0x51, 0xc3, 0x22 } }, "WSARecvMsg" },
        { { 0xa441e712, 0x754f, 0x43ca, { 0x84, 0xa7, 0x0d, 0xee, 0x44, 0xcf, 0x60, 0x6d } }, "WSASendMsg" }, { { 0x18c76f85, 0xdc66, 0x4964, { 0x97, 0x2e, 0x23, 0xc2, 0x72, 0x38, 0x31, 0x2b } }, "WSAPoll" },
    };
    for (size_t k = 0; k < sizeof fn / sizeof *fn; k++) if (guid_eq(&fn[k].g, g)) { *out = api_address(k < 6 ? "mswsock" : "ws2_32", fn[k].name); return *out ? 0 : WSAEOPNOTSUPP; }
    return WSAEINVAL;
}
static int list_interfaces(u8 *out, int cap); // SIO_GET_INTERFACE_LIST
static u32 local_addresses(int af, Addr *out, u32 max);
#include "nt_net_sort.inc"
F(WSAIoctl) { // (s, mã, vào, cỡ, ra, cỡ, *bytes, ov, fn)
    Sock *s = sock_get(c, arg(c, 0)); u32 cmd = U32(1), in = U32(3), cap = U32(5), *bytes = P(u32, 6), n = 0, e = 0; const u8 *ib = P(u8, 2); u8 *ob = P(u8, 4); u64 ov = arg(c, 7);
    if (!s) return ERR32;
    if (!bytes && !ov) { obj_put(&s->o); return wfail(c, WSAEFAULT); }
    switch (cmd) {
    case 0x8004667E: e = in < 4 ? WSAEFAULT : set_nonblock(s, *(const u32 *)ib); break;
    case 0x4004667F: if (cap < 4) e = WSAEFAULT; else e = pending_bytes(s, (u32 *)ob), n = 4; break;
    case 0x40047307: { int v = 0; if (cap < 4) e = WSAEFAULT; else if (ioctl(s->fd, SIOCATMARK, &v)) e = wsa_error(errno); else *(u32 *)ob = v != 0, n = 4; break; }
    case 0xC8000006: if (in < 16 || cap < 8) e = WSAEFAULT; else e = ext_function((const Guid *)ib, (u64 *)ob), n = 8; break;
    case 0x98000004: { // SIO_KEEPALIVE_VALS {bật, im bao lâu, nhắc lại sau bao lâu}, mili giây
        if (in < 12) { e = WSAEFAULT; break; }
        const u32 *k = (const u32 *)ib; int on = k[0] != 0, idle = (int)((k[1] + 999) / 1000), gap = (int)((k[2] + 999) / 1000);
        if (setsockopt(s->fd, SOL_SOCKET, SO_KEEPALIVE, &on, sizeof on)) e = wsa_error(errno);
        if (on && idle > 0) setsockopt(s->fd, IPPROTO_TCP, TCP_KEEPIDLE, &idle, sizeof idle);
        if (on && gap > 0) setsockopt(s->fd, IPPROTO_TCP, TCP_KEEPINTVL, &gap, sizeof gap);
        break;
    }
    case 0x9800000C: case 0x9800000F: // SIO_UDP_CONNRESET, SIO_UDP_NETRESET
        if (s->type != SOCK_DGRAM) e = WSAEOPNOTSUPP; else if (in < 1) e = WSAEFAULT; else if (cmd == 0x9800000C) { int on = *ib != 0; s->quiet_refused = !on; if (s->af == AF_INET) setsockopt(s->fd, IPPROTO_IP, IP_RECVERR, &on, sizeof on); else setsockopt(s->fd, IPPROTO_IPV6, IPV6_RECVERR, &on, sizeof on); }
        break;
    case 0xC8000019: // SIO_ADDRESS_LIST_SORT
        e = s->af == AF_INET6 ? sort_destination_list(ib, in, ob, cap, &n) : WSAEINVAL;
        break;
    case 0x48000016: { // SIO_ADDRESS_LIST_QUERY: SOCKET_ADDRESS_LIST
        Addr a[16]; u32 k = local_addresses(s->af, a, 16), each = s->af == AF_INET6 ? 28 : 16; n = 8 + k * (16 + each);
        if (cap < n) { if (bytes) *bytes = n; e = WSAEFAULT; n = 0; break; }
        *(i32 *)ob = (i32)k;
        for (u32 i = 0; i < k; i++) { u8 *at = ob + 8 + k * 16 + i * each; addr_out(&a[i], each, at, (int)each); *(u64 *)(ob + 8 + i * 16) = (u64)at; *(i32 *)(ob + 16 + i * 16) = (i32)each; }
        break;
    }
    case 0xC8000014: { // SIO_ROUTING_INTERFACE_QUERY: nếu gửi tới địa chỉ này thì ra bằng địa chỉ nào
        Addr a; socklen_t al; if ((e = addr_in(ib, (int)in, &a, &al))) break;
        int fd = socket(a.sa.sa_family, SOCK_DGRAM | SOCK_CLOEXEC, 0); if (!port_of(&a)) a.in.sin_port = htons(9);
        if (fd < 0 || connect(fd, &a.sa, al)) e = wsa_error(errno); else { al = sizeof a; getsockname(fd, &a.sa, &al); a.in.sin_port = 0; n = (u32)addr_out(&a, al, ob, (int)cap); if (n > cap) e = WSAEFAULT; }
        if (fd >= 0) close(fd);
        break;
    }
    case 0x4004747F: { int k = list_interfaces(ob, (int)cap); if (k < 0) e = WSAEFAULT; else n = (u32)k; break; }
    case 0x48000022: case 0x4800001D: case 0x4800001B: case 0x4800001C: if (cap < 8) e = WSAEFAULT; else *(u64 *)ob = arg(c, 0), n = 8; break; // SIO_BASE_HANDLE và họ hàng: không có tầng nào chen giữa
    case 0x4004747B: if (cap < 4) e = WSAEFAULT; else *(u32 *)ob = 65536, n = 4; break; // SIO_IDEAL_SEND_BACKLOG_QUERY
    default: e = WSAEOPNOTSUPP;
    }
    if (bytes) *bytes = n;
    if (!e && ov) { Op *o = op_new(OP_DISCONNECT, NULL, 0); o->got = n; u64 r = op_submit(c, s, o, 1, ov, arg(c, 8), NULL); obj_put(&s->o); return r; }
    obj_put(&s->o);
    return e ? wfail(c, e) : 0;
}

// ---- select, WSAPoll ----
typedef struct { u32 n, pad; u64 s[]; } FdSet;
enum { CAN_READ = 1, CAN_WRITE = 2, CAN_EXCEPT = 4 };
// Ổ TCP chưa nối: poll của Linux báo HUP ngay, còn Windows thì im. Nối hỏng: Windows chỉ báo ở tập ngoại lệ
static bool idle(Sock *s) { return s->failed || (s->type == SOCK_STREAM && !s->connected && !s->connecting && !s->listening); }
static int ready_of(Sock *s, int ev) {
    if (s->connecting && ev & (POLLOUT | POLLERR | POLLHUP)) { pthread_mutex_lock(&s->mu); settle(s); pthread_mutex_unlock(&s->mu); if (s->connecting) return 0; ev &= ~(POLLERR | POLLHUP); }
    if (s->failed) return CAN_EXCEPT;
    if (idle(s)) return 0;
    return (ev & (POLLIN | POLLHUP | POLLERR | POLLRDHUP) ? CAN_READ : 0) | (ev & (POLLOUT | POLLERR) ? CAN_WRITE : 0) | (ev & POLLPRI ? CAN_EXCEPT : 0);
}
F(select) {
    FdSet *set[3] = { P(FdSet, 1), P(FdSet, 2), P(FdSet, 3) }; const i32 *tv = P(i32, 4); u32 total = 0, e = 0; int hits = 0;
    for (int k = 0; k < 3; k++) if (set[k]) {
        if (set[k]->n > UINT32_MAX - total) return wfail(c, WSAEINVAL);
        total += set[k]->n;
    }
    if (!total) return wfail(c, WSAEINVAL);
    if (tv && (tv[0] < 0 || tv[1] < 0)) return wfail(c, WSAEINVAL);
    i64 until = !tv ? -1 : !tv[0] && !tv[1] ? 0 : now_ns() + tv[0] * 1000000000ll + tv[1] * 1000ll;
    struct pollfd small_p[64], *p = total <= 64 ? small_p : malloc(total * sizeof *p); Sock *small_s[64], **s = total <= 64 ? small_s : malloc(total * sizeof *s); u32 got = 0;
    if (total > 64 && (!p || !s)) { free(p); free(s); return wfail(c, WSAENOBUFS); }
    for (int k = 0; k < 3 && !e; k++) for (u32 i = 0; set[k] && i < set[k]->n; i++) {
        if (!(s[got] = sock_get(c, set[k]->s[i]))) { e = WSAENOTSOCK; break; }
        p[got].events = k == 0 ? POLLIN : k == 1 ? POLLOUT : POLLPRI;
        atomic_fetch_add(&s[got]->blockers, 1); got++;
    }
    while (!e) {
        bool now = until == 0;
        for (u32 i = 0; i < got; i++) {
            p[i].fd = idle(s[i]) ? -1 : s[i]->fd;
            p[i].revents = 0;
            if (p[i].events & POLLPRI) {
                // exceptfds needs POLLOUT only to resolve a pending connect.
                // Leaving it armed after success spins on the writable socket.
                p[i].events = s[i]->connecting ? POLLPRI | POLLOUT : POLLPRI;
                if (s[i]->failed) now = true;
            }
        }
        int r = poll(p, got, now ? 0 : left_ms(until));
        for (u32 i = 0; i < got; i++) if (atomic_load(&s[i]->closed)) e = WSAENOTSOCK;
        if (e || (r < 0 && errno != EINTR)) { if (!e) e = wsa_error(errno); break; }
        u32 at = 0;
        for (int k = 0; k < 3; k++) for (u32 i = 0; set[k] && i < set[k]->n; i++, at++) { p[at].revents = (short)(r <= 0 && !s[at]->failed ? 0 : ready_of(s[at], p[at].revents) & 1 << k); hits += p[at].revents != 0; }
        if (hits || (until >= 0 && left_ms(until) == 0) || thread_checkpoint()) break;
    }
    if (!e) { u32 at = 0; for (int k = 0; k < 3; k++) if (set[k]) { u32 n = set[k]->n, w = 0; for (u32 i = 0; i < n; i++, at++) if (p[at].revents) set[k]->s[w++] = set[k]->s[i]; set[k]->n = w; } }
    for (u32 i = 0; i < got; i++) { atomic_fetch_sub(&s[i]->blockers, 1); obj_put(&s[i]->o); }
    if (p != small_p) free(p);
    if (s != small_s) free(s);
    return sync_socket_result(c, e, (u64)hits);
}
F(__WSAFDIsSet) { const FdSet *f = P(FdSet, 1); for (u32 i = 0; i < f->n; i++) if (f->s[i] == arg(c, 0)) return 1; return 0; }
F(WSAPoll) {
    struct WinPoll { u64 s; i16 events, revents; u32 pad; } *w = P(struct WinPoll, 0); u32 n = U32(1); i64 until = deadline_ms(U32(2)); int hits = 0;
    if (!w || !n) return wfail(c, WSAEINVAL);
    // Windows accepts POLLWRNORM, POLLRDNORM and POLLRDBAND as input.
    for (u32 i = 0; i < n; i++) if (w[i].events & ~0x0310) return wfail(c, WSAEINVAL);
    struct pollfd *p = calloc(n, sizeof *p); Sock **s = calloc(n, sizeof *s);
    if (!p || !s) { free(p); free(s); return wfail(c, WSAENOBUFS); }
    u32 valid = 0;
    for (u32 i = 0; i < n; i++) if ((i64)w[i].s >= 0 && (s[i] = (Sock *)handle_get(w[i].s, OBJ_SOCKET))) {
        atomic_fetch_add(&s[i]->blockers, 1);
        valid++;
    } else w[i].revents = 4; // POLLNVAL does not count as a ready socket.
    if (!valid) { free(p); free(s); return wfail(c, WSAENOTSOCK); }
    for (;;) {
        bool now = until == 0; hits = 0;
        for (u32 i = 0; i < n; i++) {
            p[i].fd = -1;
            if (!s[i]) continue;
            int ev = w[i].events; w[i].revents = 0;
            p[i].events = (short)((ev & 0x0100 ? POLLIN : 0) | (ev & 0x0200 ? POLLPRI : 0) | (ev & 0x0010 ? POLLOUT : 0) | (s[i]->type == SOCK_STREAM ? POLLRDHUP : 0) | (s[i]->connecting ? POLLOUT : 0));
            if (s[i]->failed) now = true; else if (idle(s[i])) { w[i].revents = 2; now = true; } else p[i].fd = s[i]->fd; // chưa nối: POLLHUP
        }
        int r = poll(p, n, now ? 0 : left_ms(until));
        for (u32 i = 0; i < n; i++) {
            if (!s[i]) continue;
            if (!w[i].revents) {
                bool was = s[i]->connecting; int ev = r > 0 ? p[i].revents : 0, can = ready_of(s[i], ev), out = 0;
                if (s[i]->failed) out = 1 | 2 | (w[i].events & 0x10); // ERR, HUP
                else if (can) {
                    // A FIN is a hangup. Preserve read readiness while queued bytes remain.
                    if ((ev & POLLRDHUP) && !was) {
                        u32 queued = 0;
                        out |= 2;
                        if ((ev & POLLIN) && !pending_bytes(s[i], &queued) && !queued) ev &= ~POLLIN;
                    }
                    if (ev & POLLIN) out |= w[i].events & 0x0100;
                    if (ev & POLLOUT) out |= w[i].events & 0x0010;
                    if (ev & POLLPRI) out |= w[i].events & 0x0200;
                    if (ev & POLLHUP && !was) out |= 2;
                    if (ev & POLLERR && !was) out |= 1;
                }
                if (atomic_load(&s[i]->closed)) out = 4;
                w[i].revents = (i16)out;
            }
            hits += w[i].revents != 0;
        }
        if (hits || (until >= 0 && left_ms(until) == 0) || thread_checkpoint()) break;
    }
    for (u32 i = 0; i < n; i++) if (s[i]) { atomic_fetch_sub(&s[i]->blockers, 1); obj_put(&s[i]->o); }
    free(p); free(s);
    return (u64)hits;
}

#include "nt_net_afd.h"

// ---- event và thông điệp ----
F(WSACreateEvent) { return handle_new(event_new(true, false)); }
F(WSACloseEvent) { return handle_close(arg(c, 0)); }
// Winsock events use Win32 synchronization semantics. Route through nt_proc
// so named/inherited events, mixed wait sets, APCs and access checks work too.
extern const Api api_proc[];
enum { NET_SET, NET_RESET, NET_WAIT, NET_SYNC_COUNT };
static ApiFn net_sync[NET_SYNC_COUNT];
static void net_sync_init(void) {
    static const char *const names[] = { "SetEvent", "ResetEvent", "WaitForMultipleObjectsEx" };
    for (const Api *a = api_proc; a->name; a++)
        for (int i = 0; i < NET_SYNC_COUNT; i++)
            if (!strcmp(a->name, names[i])) net_sync[i] = a->fn;
}
static u64 wsa_sync(Cpu *c, int op) {
    static pthread_once_t once = PTHREAD_ONCE_INIT;
    pthread_once(&once, net_sync_init);
    if (net_sync[op]) return net_sync[op](c);
    set_err(c, WSAEOPNOTSUPP);
    return op == NET_WAIT ? ERR32 : 0;
}
F(WSASetEvent) { return wsa_sync(c, NET_SET); }
F(WSAResetEvent) { return wsa_sync(c, NET_RESET); }
F(WSAWaitForMultipleEvents) {
    if (!U32(0) || U32(0) > 64) return wfail(c, U32(0) ? ERR_PARAM : WSAEINVAL);
    if (!arg(c, 1)) return wfail(c, WSAEFAULT);
    return wsa_sync(c, NET_WAIT);
}
static u64 set_events(Cpu *c, Sock *s, Obj *ev, u64 hwnd, u32 msg, int mask) {
    (void)c;
    pthread_mutex_lock(&s->mu);
    if (s->trace_id) net_delivery(s->trace_id, !mask ? "disable" : ev ? "event_select" : "async_select", (unsigned)mask);
    Obj *old = s->event;
    s->event = mask ? ev : NULL; s->hwnd = hwnd; s->msg = msg; s->mask = mask;
    // CONNECT, initial WRITE and CLOSE describe the connection, not the
    // registration. Keep enumerated edges across re-selection. A still
    // pending edge belongs to the next enumeration, including its error.
    const int edges = FD_CONNECT_ | FD_WRITE_ | FD_CLOSE_;
    s->posted &= edges;
    int pending = s->pending & edges;
    s->pending = ev ? pending & mask : 0;
    s->posted &= ~(pending & ~s->pending);
    if (s->pending) completion_event_set(ev);
    s->nonblock = true;
    if (mask) { watch(s); net_events(s); }
    pthread_mutex_unlock(&s->mu);
    obj_put(old); if (!mask) obj_put(ev);
    obj_put(&s->o);
    return 0;
}
F(WSAEventSelect) {
    Sock *s = sock_get(c, arg(c, 0)); int mask = I32(2) & 0x3ff; Obj *ev = NULL;
    if (!s) return ERR32;
    if (mask && !(ev = completion_event_get(arg(c, 1)))) { obj_put(&s->o); return wfail(c, WSAEINVAL); }
    // QA664: clear stale WSAEWOULDBLOCK only on successful completion.
    u64 result = set_events(c, s, ev, 0, 0, mask);
    if (!result) set_err(c, 0);
    return result;
}
F(WSAAsyncSelect) {
    Sock *s = sock_get(c, arg(c, 0));
    if (!s) return ERR32;
    if (!arg(c, 1) && I32(3)) { obj_put(&s->o); return wfail(c, WSAEINVAL); }
    return set_events(c, s, NULL, arg(c, 1), U32(2), I32(3) & 0x3ff);
}
F(WSAEnumNetworkEvents) {
    Sock *s = sock_get(c, arg(c, 0)); u32 *out = P(u32, 2); Obj *ev = arg(c, 1) ? completion_event_get(arg(c, 1)) : NULL;
    if (!s) { obj_put(ev); return wfail(c, WSAENOTSOCK); }
    if (arg(c, 1) && !ev) { obj_put(&s->o); return wfail(c, WSAENOTSOCK); }
    if (!out) { obj_put(ev); obj_put(&s->o); return wfail(c, WSAEFAULT); }
    pthread_mutex_lock(&s->mu);
    if (ev) completion_event_reset(ev);
    out[0] = (u32)s->pending;
    if (s->trace_id) net_delivery(s->trace_id, "enum", out[0]);
    for (int i = 0; i < 10; i++) out[1 + i] = s->pending >> i & 1 ? s->errs[i] : 0;
    s->pending = 0;
    pthread_mutex_unlock(&s->mu);
    obj_put(ev); obj_put(&s->o);
    return sync_socket_result(c, 0, 0);
}

static u64 enum_protocols(Cpu *c, bool wide) {
    const i32 *want = P(i32, 0); u8 *out = P(u8, 1); u32 *len = P(u32, 2), size = wide ? 628 : 372; int pick[4], n = 0;
    for (int k = 0; k < 4; k++) { bool ok = !want; for (const i32 *w = want; w && *w; w++) ok |= *w == (k & 1 ? 17 : 6); if (ok) pick[n++] = k; }
    if (!len) return wfail(c, WSAEFAULT);
    if (!out || *len < size * (u32)n) { *len = size * (u32)n; return wfail(c, WSAENOBUFS); }
    for (int i = 0; i < n; i++) protocol_info(out + size * (u32)i, pick[i], wide);
    *len = size * (u32)n;
    return (u64)n;
}
F(WSAEnumProtocolsW) { return enum_protocols(c, true); }
F(WSAEnumProtocolsA) { return enum_protocols(c, false); }
static u64 duplicate(Cpu *c, bool wide) { // chỉ trong cùng tiến trình: engine chưa chuyển fd sang tiến trình khác
    Sock *s = sock_get(c, arg(c, 0)); u8 *out = P(u8, 2);
    if (!s) return ERR32;
    if (U32(1) != *(u32 *)(c->gs + TEB_PID)) { obj_put(&s->o); return wfail(c, WSAEOPNOTSUPP); }
    protocol_info(out, (s->type == SOCK_DGRAM) | (s->af == AF_INET6) << 1, wide); *(u32 *)(out + 112) = (u32)arg(c, 0);
    obj_put(&s->o);
    return 0;
}
F(WSADuplicateSocketW) { return duplicate(c, true); }
F(WSADuplicateSocketA) { return duplicate(c, false); }

// ---- địa chỉ thành chữ và ngược lại ----
F(htons) { return htons((u16)arg(c, 0)); }
F(htonl) { return htonl(U32(0)); }
F(WSAHtonl) { if (!arg(c, 2)) return wfail(c, WSAEFAULT); *P(u32, 2) = htonl(U32(1)); return 0; }
F(WSAHtons) { if (!arg(c, 2)) return wfail(c, WSAEFAULT); *P(u16, 2) = htons((u16)arg(c, 1)); return 0; }
F(inet_addr) { const char *s = P(char, 0); if (!s) return ~0u; if (!strcmp(s, " ")) return 0; return inet_addr(s); } // chỉ " " là 0.0.0.0
F(inet_ntoa) { static __thread char buf[16]; struct in_addr a = { U32(0) }; inet_ntop(AF_INET, &a, buf, sizeof buf); return (u64)buf; }
static u64 pton(Cpu *c, bool wide) {
    int af = I32(0); const char *s = P(char, 1); char t[80];
    if (af != AF_INET && af != WIN_INET6) return wfail(c, WSAEAFNOSUPPORT);
    if (!s || !arg(c, 2)) return wfail(c, WSAEFAULT);
    if (wide) { w2a((const u16 *)s, -1, t, sizeof t); s = t; }
    if (af == AF_INET) for (const char *q = s; *q; q++) // Windows không nhận số 0 đứng đầu, bionic thì nhận
        if (*q == '0' && (q == s || q[-1] == '.') && q[1] >= '0' && q[1] <= '9') return 0;
    if (af == AF_INET) { size_t k = strspn(s, "0123456789."); if (s[k] && k < 16) { char h[16]; memcpy(h, s, k); h[k] = 0; inet_pton(AF_INET, h, P(void, 2)); return 0; } } // thừa chữ ở đuôi: vẫn hỏng nhưng địa chỉ đã được ghi
    return (u64)inet_pton(af == AF_INET ? AF_INET : AF_INET6, s, P(void, 2));
}
F(inet_pton) { return pton(c, false); }
F(InetPtonW) { return pton(c, true); }
static u64 ntop(Cpu *c, bool wide) {
    int af = I32(0); char t[64]; size_t cap = arg(c, 3);
    if (af != AF_INET && af != WIN_INET6) return fail0(c, WSAEAFNOSUPPORT);
    if (!arg(c, 1) || !inet_ntop(af == AF_INET ? AF_INET : AF_INET6, P(void, 1), t, sizeof t)) return fail0(c, ERR_PARAM);
    if (!arg(c, 2) || strlen(t) >= cap) return fail0(c, WSAEINVAL);
    if (wide) a2w(t, -1, P(u16, 2), cap); else strcpy(P(char, 2), t);
    return arg(c, 2);
}
F(inet_ntop) { return ntop(c, false); }
F(InetNtopW) { return ntop(c, true); }
static u32 addr_text(const Addr *a, char *out, size_t cap) {
    char t[64];
    if (a->sa.sa_family == AF_INET) { inet_ntop(AF_INET, &a->in.sin_addr, t, sizeof t); if (a->in.sin_port) snprintf(out, cap, "%s:%d", t, ntohs(a->in.sin_port)); else snprintf(out, cap, "%s", t); return 0; }
    if (a->sa.sa_family != AF_INET6) return WSAEINVAL;
    inet_ntop(AF_INET6, &a->in6.sin6_addr, t, sizeof t);
    char zone[16] = ""; if (a->in6.sin6_scope_id) snprintf(zone, sizeof zone, "%%%u", a->in6.sin6_scope_id);
    if (a->in6.sin6_port) snprintf(out, cap, "[%s%s]:%d", t, zone, ntohs(a->in6.sin6_port)); else snprintf(out, cap, "%s%s", t, zone);
    return 0;
}
static u64 addr_to_string(Cpu *c, bool wide) {
    Addr a; socklen_t n; char t[128]; u32 *len = P(u32, 4), e = addr_in(P(void, 0), I32(1), &a, &n);
    if (e || (e = addr_text(&a, t, sizeof t))) return wfail(c, e);
    if (!len || !arg(c, 3)) return wfail(c, WSAEFAULT);
    u32 need = (u32)strlen(t) + 1, cap = *len; *len = need;
    if (cap < need) return wfail(c, WSAEFAULT);
    if (wide) a2w(t, -1, P(u16, 3), cap); else strcpy(P(char, 3), t);
    return 0;
}
F(WSAAddressToStringA) { return addr_to_string(c, false); }
F(WSAAddressToStringW) { return addr_to_string(c, true); }
static bool parse_addr(const char *s, int af, Addr *a) { // "1.2.3.4:80", "[::1%2]:80", "::1"
    char t[128]; snprintf(t, sizeof t, "%s", s); memset(a, 0, sizeof *a);
    if (af == AF_INET) {
        char *p = strchr(t, ':'); if (p) { *p++ = 0; char *end; long v = strtol(p, &end, 10); if (!*p || *end || v < 0 || v > 65535) return false; a->in.sin_port = htons((u16)v); }
        a->sa.sa_family = AF_INET;
        return inet_aton(t, &a->in.sin_addr) != 0;
    }
    char *b = t; a->sa.sa_family = AF_INET6;
    if (*b == '[') { char *e = strchr(++b, ']'); if (!e) return false; *e++ = 0; if (*e == ':') a->in6.sin6_port = htons((u16)atoi(e + 1)); else if (*e) return false; }
    char *z = strchr(b, '%'); if (z) { *z++ = 0; a->in6.sin6_scope_id = (u32)atoi(z); }
    return inet_pton(AF_INET6, b, &a->in6.sin6_addr) == 1;
}
static u64 string_to_addr(Cpu *c, bool wide) {
    char t[128]; Addr a; i32 *len = P(i32, 4); int af = I32(1);
    if (!arg(c, 0) || !len) return wfail(c, WSAEFAULT);
    if (wide) w2a(P(u16, 0), -1, t, sizeof t); else snprintf(t, sizeof t, "%s", P(char, 0));
    if (af != AF_INET && af != WIN_INET6) return wfail(c, WSAEAFNOSUPPORT);
    if (!parse_addr(t, af == AF_INET ? AF_INET : AF_INET6, &a)) return wfail(c, WSAEINVAL);
    int need = af == AF_INET ? 16 : 28;
    if (*len < need) { *len = need; return wfail(c, WSAEFAULT); }
    addr_out(&a, (socklen_t)need, P(void, 3), *len); *len = need;
    return 0;
}
F(WSAStringToAddressA) { return string_to_addr(c, false); }
F(WSAStringToAddressW) { return string_to_addr(c, true); }

// ---- giao diện mạng của máy ----
typedef struct { char name[IF_NAMESIZE]; int index; u32 flags; Addr addr[16]; int prefix[16], n; u8 mac[6]; int mtu; } Nic;
static int prefix_len(const struct sockaddr *m) {
    int n = 0; const u8 *b; size_t k;
    if (!m) return 0;
    if (m->sa_family == AF_INET) b = (const u8 *)&((const struct sockaddr_in *)m)->sin_addr, k = 4; else b = (const u8 *)&((const struct sockaddr_in6 *)m)->sin6_addr, k = 16;
    for (size_t i = 0; i < k; i++) n += __builtin_popcount(b[i]);
    return n;
}
static int nics(Nic *out, int max) {
    struct ifaddrs *all, *p; int n = 0;
    if (getifaddrs(&all)) return 0;
    for (p = all; p; p = p->ifa_next) {
        if (!(p->ifa_flags & IFF_UP) || (net_level() == 0 && !(p->ifa_flags & IFF_LOOPBACK))) continue;
        int i = 0; while (i < n && strcmp(out[i].name, p->ifa_name)) i++;
        if (i == n) {
            if (n == max) continue;
            Nic *k = &out[n++]; memset(k, 0, sizeof *k);
            snprintf(k->name, sizeof k->name, "%s", p->ifa_name); k->index = (int)if_nametoindex(p->ifa_name); k->flags = p->ifa_flags; k->mtu = 1500;
            u64 h = 0xcbf29ce484222325ull; // Android không cho đọc địa chỉ MAC: sinh một địa chỉ loại tự quản, cố định cho mỗi môi trường
            for (const char *s = vg_root; *s; s++) h = (h ^ (u8)*s) * 0x100000001b3ull;
            for (const char *s = p->ifa_name; *s; s++) h = (h ^ (u8)*s) * 0x100000001b3ull;
            memcpy(k->mac, &h, 6); k->mac[0] = (u8)((k->mac[0] & 0xFC) | 2);
        }
        if (p->ifa_addr && (p->ifa_addr->sa_family == AF_INET || p->ifa_addr->sa_family == AF_INET6) && out[i].n < 16) {
            Nic *k = &out[i]; memcpy(&k->addr[k->n], p->ifa_addr, p->ifa_addr->sa_family == AF_INET ? 16 : 28); k->prefix[k->n++] = prefix_len(p->ifa_netmask);
        }
    }
    freeifaddrs(all);
    return n;
}
static u32 local_addresses(int af, Addr *out, u32 max) { // không kể loopback, trừ khi chỉ có nó
    Nic k[16]; int n = nics(k, 16); u32 got = 0;
    for (int pass = 0; pass < 2 && !got; pass++) for (int i = 0; i < n; i++) {
        if (!pass == !!(k[i].flags & IFF_LOOPBACK)) continue;
        for (int j = 0; j < k[i].n && got < max; j++) if (k[i].addr[j].sa.sa_family == af) out[got++] = k[i].addr[j];
    }
    return got;
}
static int list_interfaces(u8 *out, int cap) { // INTERFACE_INFO {cờ, địa chỉ, phát rộng, mặt nạ}, mỗi địa chỉ 24 byte
    Nic k[16]; int n = nics(k, 16), at = 0;
    for (int i = 0; i < n; i++) for (int j = 0; j < k[i].n; j++) {
        if (k[i].addr[j].sa.sa_family != AF_INET) continue;
        if (at + 76 > cap) return -1;
        u8 *b = out + at; memset(b, 0, 76); u32 mask = htonl(k[i].prefix[j] ? ~0u << (32 - k[i].prefix[j]) : 0);
        *(u32 *)b = 1 | (k[i].flags & IFF_BROADCAST ? 2 : 0) | (k[i].flags & IFF_LOOPBACK ? 4 : 0) | (k[i].flags & IFF_MULTICAST ? 16 : 0);
        addr_out(&k[i].addr[j], 16, b + 4, 24); *(u16 *)(b + 28) = AF_INET; *(u32 *)(b + 32) = 0xffffffff; *(u16 *)(b + 52) = AF_INET; *(u32 *)(b + 56) = mask;
        at += 76;
    }
    return at;
}

// ---- tên miền ----
static const struct { const char *name; u16 port; u8 udp; } services[] = { // Android không có /etc/services
    { "echo", 7, 2 }, { "discard", 9, 2 }, { "ftp", 21, 0 }, { "ssh", 22, 0 }, { "telnet", 23, 0 }, { "smtp", 25, 0 }, { "time", 37, 2 }, { "domain", 53, 2 }, { "tftp", 69, 1 }, { "http", 80, 0 }, { "pop3", 110, 0 }, { "ntp", 123, 1 },
    { "imap", 143, 0 }, { "snmp", 161, 1 }, { "https", 443, 2 }, { "microsoft-ds", 445, 2 }, { "submission", 587, 0 }, { "ldap", 389, 0 }, { "imaps", 993, 0 }, { "pop3s", 995, 0 }, { "mysql", 3306, 0 }, { "ms-wbt-server", 3389, 0 },
};
static bool hosts_find(const char *name, int af, Addr *out, u32 max, u32 *got) { // tệp hosts của môi trường
    char path[1100], line[512]; bool hit = false;
    if (!path_host("C:\\Windows\\System32\\drivers\\etc\\hosts", path, sizeof path)) return false;
    FILE *f = fopen(path, "re"); if (!f) return false;
    while (fgets(line, sizeof line, f)) {
        char *h = strchr(line, '#'), *save, *ip; if (h) *h = 0;
        if (!(ip = strtok_r(line, " \t\r\n", &save))) continue;
        for (char *w; (w = strtok_r(NULL, " \t\r\n", &save));) if (!strcasecmp(w, name)) {
            Addr a; hit = true; // có tên là thôi hỏi DNS, dù khác họ địa chỉ
            if (*got < max && parse_addr(ip, strchr(ip, ':') ? AF_INET6 : AF_INET, &a) && (!af || af == a.sa.sa_family)) out[(*got)++] = a;
        }
    }
    fclose(f);
    return hit;
}
static bool have_v6(void) { // máy có loopback IPv6 không
    static _Atomic int yes = -1; int v = atomic_load(&yes);
    if (v < 0) { struct sockaddr_in6 a = { .sin6_family = AF_INET6, .sin6_addr = IN6ADDR_LOOPBACK_INIT }; int fd = socket(AF_INET6, SOCK_DGRAM | SOCK_CLOEXEC, 0); v = fd >= 0 && !bind(fd, (struct sockaddr *)&a, sizeof a); if (fd >= 0) close(fd); atomic_store(&yes, v); }
    return v;
}
static u32 eai_error(int e) {
    switch (e) {
    case 0: return 0;
    case EAI_AGAIN: return WSATRY_AGAIN;
    case EAI_FAIL: return WSANO_RECOVERY;
    case EAI_FAMILY: return WSAEAFNOSUPPORT;
    case EAI_MEMORY: return ERR_MEMORY;
#ifdef EAI_NODATA
    case EAI_NODATA: return WSANO_DATA;
#endif
    default: return WSAHOST_NOT_FOUND;
    }
}
// Tra tên ra địa chỉ (chưa có cổng). af: 0, AF_INET, AF_INET6 của Linux. canon có thể NULL
static u32 resolve_internal(const char *name, int af, u32 winflags, Addr *out, u32 max, u32 *got, char *canon, size_t canon_cap, bool local_only) {
    *got = 0; Addr a;
    if (canon) snprintf(canon, canon_cap, "%s", name);
    for (int k = 0; k < 2; k++) if (parse_addr(name, k ? AF_INET6 : AF_INET, &a) && !port_of(&a)) {
        if (af && af != a.sa.sa_family) return WSAHOST_NOT_FOUND;
        out[(*got)++] = a; return 0;
    }
    if (winflags & 4) return WSAHOST_NOT_FOUND; // AI_NUMERICHOST
    if (strlen(name) > 255) return WSAHOST_NOT_FOUND;
    char *me = env_dup("COMPUTERNAME"); bool mine = !*name || !strcmp(name, "..localmachine") || (me && !strcasecmp(me, name));
    if (mine && canon && me) snprintf(canon, canon_cap, "%s", me);
    free(me);
    if (mine) { if (af != AF_INET) *got += local_addresses(AF_INET6, out, max / 2); if (af != AF_INET6) *got += local_addresses(AF_INET, out + *got, max - *got); return *got ? 0 : WSANO_DATA; }
    if (hosts_find(name, af, out, max, got)) return *got ? 0 : WSANO_DATA;
    size_t n = strlen(name);
    if (!strcasecmp(name, "localhost") || (n > 10 && !strcasecmp(name + n - 10, ".localhost"))) {
        if (af != AF_INET && have_v6()) { memset(&a, 0, sizeof a); a.sa.sa_family = AF_INET6; a.in6.sin6_addr = in6addr_loopback; out[(*got)++] = a; }
        if (af != AF_INET6) { memset(&a, 0, sizeof a); a.sa.sa_family = AF_INET; a.in.sin_addr.s_addr = htonl(INADDR_LOOPBACK); out[(*got)++] = a; }
        return *got ? 0 : WSANO_DATA;
    }
    if (local_only) return WSANO_DATA;
    if (net_level() == 0) return WSAHOST_NOT_FOUND;
    struct addrinfo hint = { .ai_family = af, .ai_socktype = SOCK_STREAM, .ai_flags = (canon ? AI_CANONNAME : 0) | (winflags & 0x400 || !af ? AI_ADDRCONFIG : 0) }, *r = NULL;
    i64 dns_start = now_ns();
    int e = getaddrinfo(name, NULL, &hint, &r);
    net_stage(NULL, "dns", e, (now_ns()-dns_start)/1000000);
    if (e) return eai_error(e);
    if (canon && r && r->ai_canonname) snprintf(canon, canon_cap, "%s", r->ai_canonname);
    for (struct addrinfo *p = r; p && *got < max; p = p->ai_next) { memset(&a, 0, sizeof a); memcpy(&a, p->ai_addr, p->ai_addrlen < sizeof a ? p->ai_addrlen : sizeof a); out[(*got)++] = a; }
    freeaddrinfo(r);
    return *got ? 0 : WSANO_DATA;
}

static u32 resolve(const char *name, int af, u32 winflags, Addr *out, u32 max, u32 *got, char *canon, size_t canon_cap) {
    return resolve_internal(name,af,winflags,out,max,got,canon,canon_cap,false);
}
typedef struct Ai { i32 flags, family, type, proto; u64 addrlen, canon, addr; union { u64 next; struct { u64 blob, bloblen, provider, next; } ex; }; } Ai; // ADDRINFOA, ADDRINFOW, ADDRINFOEXW
static bool query_service(const char *s, int type, u16 *port, int *only) { // only: 1 chỉ TCP, 2 chỉ UDP
    char *end; long v = strtol(s, &end, 10); *only = 0;
    if (*s && !*end) { if (v < 0 || v > 65535) return false; *port = (u16)v; return true; }
    for (size_t k = 0; k < sizeof services / sizeof *services; k++) if (!strcasecmp(services[k].name, s)) {
        int o = services[k].udp == 0 ? 1 : services[k].udp == 1 ? 2 : 0;
        if ((type == SOCK_STREAM && o == 2) || (type == SOCK_DGRAM && o == 1)) return false;
        *port = services[k].port; *only = o; return true;
    }
    return false;
}
enum { AI_A, AI_W, AI_EX, AI_EX_A };
static void ai_free(u64 p, int kind) { while (p) { Ai *a = (Ai *)p; p = kind == AI_EX ? a->ex.next : a->next; free(a); } }
static u32 lookup(const char *node, const char *serv, const Ai *hint, int kind, u64 *out) {
    int family = hint ? hint->family : 0, type = hint ? hint->type : 0, proto = hint ? hint->proto : 0, only = 0; u32 flags = hint ? (u32)hint->flags : 0; u16 port = 0;
    *out = 0;
    if (!node && !serv) return WSAHOST_NOT_FOUND;
    if (hint && ((u32)hint->addrlen || hint->canon || hint->addr || hint->next)) return WSANO_RECOVERY; // các ô còn lại của gợi ý phải là 0
    if (family && family != AF_INET && family != WIN_INET6) return WSAEAFNOSUPPORT;
    if (flags & 2 && !node) return WSAEINVAL;
    if (type < 0 || type > 5) return WSAESOCKTNOSUPPORT;
    if (!type && (proto == 6 || proto == 17)) type = proto == 6 ? SOCK_STREAM : SOCK_DGRAM;
    if (serv && *serv && !query_service(serv, type, &port, &only)) return flags & 8 ? WSAHOST_NOT_FOUND : WSATYPE_NOT_FOUND;
    if (only && !type) type = only == 1 ? SOCK_STREAM : SOCK_DGRAM;
    int af = family == WIN_INET6 ? AF_INET6 : family; Addr a[64]; u32 n = 0; char canon[256];
    if (!node) { // AI_PASSIVE: mọi địa chỉ, không thì loopback
        memset(a, 0, sizeof *a * 2);
        if (af != AF_INET && have_v6()) { a[n].sa.sa_family = AF_INET6; if (!(flags & 1)) a[n].in6.sin6_addr = in6addr_loopback; n++; }
        if (af != AF_INET6) { a[n].sa.sa_family = AF_INET; if (!(flags & 1)) a[n].in.sin_addr.s_addr = htonl(INADDR_LOOPBACK); n++; }
        if (!n) return WSAHOST_NOT_FOUND;
    } else {
        u32 e = resolve(node, af, flags, a, 64, &n, flags & 0x20002 ? canon : NULL, sizeof canon);
        if (e == WSAHOST_NOT_FOUND && af == AF_INET6 && flags & 0x800) { // AI_V4MAPPED
            u32 k; e = resolve(node, AF_INET, flags, a, 64, &k, flags & 2 ? canon : NULL, sizeof canon);
            for (n = 0; !e && n < k; n++) { u32 v = a[n].in.sin_addr.s_addr; memset(&a[n], 0, sizeof *a); a[n].sa.sa_family = AF_INET6; a[n].in6.sin6_addr.s6_addr[10] = a[n].in6.sin6_addr.s6_addr[11] = 0xff; memcpy(a[n].in6.sin6_addr.s6_addr + 12, &v, 4); }
        }
        if (e) return e;
        Addr num; if (flags & 2 && port && n == 1 && parse_addr(node, a[0].sa.sa_family, &num)) { num = a[0]; num.in.sin_port = htons(port); addr_text(&num, canon, sizeof canon); } // địa chỉ số kèm cổng: Windows ghi cả cổng vào tên chuẩn
    }
    u64 *tail = out;
    for (u32 i = 0; i < n; i++) {
        bool six = a[i].sa.sa_family == AF_INET6; size_t cl = i == 0 && node && flags & 0x20002 ? strlen(canon) + 1 : 0, alen = six ? 28 : 16, room = kind >= AI_EX ? 72 : 48;
        Ai *r = calloc(1, room + 32 + cl * 2); u8 *at = (u8 *)r + room;
        a[i].in.sin_port = htons(port); addr_out(&a[i], (socklen_t)alen, at, (int)alen);
        r->family = six ? WIN_INET6 : AF_INET; r->type = type; r->proto = proto; r->addrlen = alen; r->addr = (u64)at;
        if (cl) { r->canon = (u64)(at + 32); if (kind == AI_A || kind == AI_EX_A) memcpy(at + 32, canon, cl); else a2w(canon, -1, (u16 *)(at + 32), cl); }
        *tail = (u64)r; tail = kind >= AI_EX ? &r->ex.next : &r->next;
    }
    return 0;
}
static const char *narrow(u64 p, bool wide, char *buf, size_t cap) { if (!p) return NULL; if (!wide) return (const char *)p; w2a((const u16 *)p, -1, buf, cap); return buf; }
static u64 get_addr_info(Cpu *c, bool wide) { // trả mã lỗi thẳng, và cũng đặt LastError
    char a[1100], b[256]; u64 *out = P(u64, 3);
    if (!atomic_load(&started)) { set_err(c, WSANOTINITIALISED); return WSANOTINITIALISED; }
    u32 e = lookup(narrow(arg(c, 0), wide, a, sizeof a), narrow(arg(c, 1), wide, b, sizeof b), P(Ai, 2), wide ? AI_W : AI_A, out);
    set_err(c, e);
    return e;
}
F(getaddrinfo) { return get_addr_info(c, false); }
F(GetAddrInfoW) { return get_addr_info(c, true); }
F(freeaddrinfo) { ai_free(arg(c, 0), AI_A); return 0; }
/* x64 event-based DNS. Keep caller buffers live only until completion.
 * The worker owns the inputs even after cancellation. */
typedef struct DnsRequest {
    struct DnsRequest *next;
    u64 id, *ov, *out, callback;
    Obj *event;
    char *node, *service;
    Ai hint;
    int kind;
} DnsRequest;
static pthread_mutex_t dns_mu = PTHREAD_MUTEX_INITIALIZER;
static DnsRequest *dns_pending;
static u64 dns_id;
static unsigned dns_workers;

static void dns_free(DnsRequest *r) {
    obj_put(r->event);
    free(r->node); free(r->service); free(r);
}
static void dns_finish(DnsRequest **slot, u32 status, u64 result) {
    DnsRequest *r = *slot;
    *slot = r->next;
    *r->out = result;
    __atomic_store_n(r->ov, status, __ATOMIC_RELEASE);
    r->ov = NULL;
    if (r->event) completion_event_set(r->event);
}
static void dns_worker(void *argp) {
    DnsRequest *r = argp;
    u64 result = 0;
    u32 e = lookup(r->node, r->service, &r->hint, r->kind, &result);
    u64 callback = 0, ov = 0;
    pthread_mutex_lock(&dns_mu);
    if (r->ov) {
        DnsRequest **slot = &dns_pending;
        while (*slot != r) slot = &(*slot)->next;
        callback = r->callback;
        ov = (u64)r->ov;
        dns_finish(slot, e, result);
    } else ai_free(result, r->kind);
    dns_workers--;
    pthread_mutex_unlock(&dns_mu);
    dns_free(r);
    // Gọi sau khi bỏ khóa để callback có thể truy vấn hoặc hủy yêu cầu khác.
    if (callback) guest_call(&self->cpu, callback, 3, (u64[]){ e, 0, ov });
}
static u32 dns_submit(Cpu *c, const char *name, const char *service, int kind) {
    u64 *ov = P(u64, 7), *out = P(u64, 5), *cancel = P(u64, 9);
    Ai *hint = P(Ai, 4);
    if (!out) return WSAEFAULT;
    *out = 0;
    if (cancel) *cancel = 0;
    if (ov) __atomic_store_n(ov, WSAEINPROGRESS, __ATOMIC_RELEASE);
    struct in_addr ip;
    if (!ov || (!arg(c, 8) && !ov[3]) || arg(c, 6) || !name || !*name ||
        (hint && (hint->flags & 4)) || strchr(name, ':') || inet_pton(AF_INET, name, &ip) == 1)
        return lookup(name, service, hint, kind, out);
    DnsRequest *r = calloc(1, sizeof *r);
    if (!r) return ERR_MEMORY;
    r->callback = arg(c, 8);
    if (!r->callback) {
        r->event = completion_event_get(ov[3]);
        if (!r->event) { free(r); return ERR_HANDLE; }
    }
    r->node = strdup(name);
    if (service) r->service = strdup(service);
    if (!r->node || (service && !r->service)) { dns_free(r); return ERR_MEMORY; }
    if (hint) memcpy(&r->hint, hint, 4 * sizeof(i32));
    r->ov = ov; r->out = out; r->kind = kind;
    pthread_mutex_lock(&dns_mu);
    if (dns_workers >= 8) {
        pthread_mutex_unlock(&dns_mu);
        dns_free(r);
        return lookup(name, service, hint, kind, out);
    }
    if (r->event) completion_event_reset(r->event);
    r->id = ++dns_id;
    if (cancel) *cancel = r->id;
    r->next = dns_pending; dns_pending = r; dns_workers++;
    pthread_mutex_unlock(&dns_mu);
    if (thread_start_host(dns_worker, r)) return ERR_PENDING;
    pthread_mutex_lock(&dns_mu);
    bool cancelled = !r->ov;
    if (!cancelled) {
        DnsRequest **slot = &dns_pending;
        while (*slot != r) slot = &(*slot)->next;
        *slot = r->next;
        if (cancel) *cancel = 0;
    }
    dns_workers--;
    pthread_mutex_unlock(&dns_mu);
    dns_free(r);
    return cancelled ? ERR_PENDING : ERR_MEMORY;
}
static u64 dns_ex(Cpu *c, bool wide) {
    char a[1100], b[256];
    u32 e = !atomic_load(&started) ? WSANOTINITIALISED :
        dns_submit(c, narrow(arg(c, 0), wide, a, sizeof a),
                   narrow(arg(c, 1), wide, b, sizeof b), wide ? AI_EX : AI_EX_A);
    set_err(c, e);
    return e;
}
F(GetAddrInfoExA) { return dns_ex(c, false); }
F(GetAddrInfoExW) { return dns_ex(c, true); }
F(FreeAddrInfoExW) { ai_free(arg(c, 0), AI_EX); return 0; }
F(GetAddrInfoExCancel) {
    u64 *id = P(u64, 0);
    if (!id) return ERR_HANDLE;
    pthread_mutex_lock(&dns_mu);
    DnsRequest **slot = &dns_pending;
    while (*slot && (*slot)->id != *id) slot = &(*slot)->next;
    bool found = *slot != NULL;
    u64 callback = 0, ov = 0;
    if (found) {
        callback = (*slot)->callback;
        ov = (u64)(*slot)->ov;
        *id = 0;
        dns_finish(slot, 10111 /* WSA_E_CANCELLED */, 0);
    }
    pthread_mutex_unlock(&dns_mu);
    if (callback) guest_call(c, callback, 3, (u64[]){ 10111, 0, ov });
    return found ? 0 : ERR_HANDLE;
}
F(GetAddrInfoExOverlappedResult) {
    return arg(c, 0) ? (u32)__atomic_load_n(P(u64, 0), __ATOMIC_ACQUIRE) : WSAEFAULT;
}
static u64 get_name_info(Cpu *c, bool wide) { // (địa chỉ, cỡ, tên, cỡ, dịch vụ, cỡ, cờ)
    Addr a; socklen_t n; char host[NI_MAXHOST] = "", serv[64] = ""; u32 fl = U32(6), e = addr_in(P(void, 0), I32(1), &a, &n);
    if (!e && arg(c, 2) && U32(3)) {
        const char *local = (a.sa.sa_family == AF_INET && ntohl(a.in.sin_addr.s_addr) >> 24 == 127) || (a.sa.sa_family == AF_INET6 && IN6_IS_ADDR_LOOPBACK(&a.in6.sin6_addr)) ? "localhost" : NULL; int r = EAI_NONAME;
        if (!(fl & 2) && local) { snprintf(host, sizeof host, "%s", local); r = 0; }
        else if (!(fl & 2) && !net_check(&a)) r = getnameinfo(&a.sa, n, host, sizeof host, NULL, 0, NI_NAMEREQD);
        if (r) { if (fl & 4) e = WSAHOST_NOT_FOUND; else { a.in.sin_port = 0; addr_text(&a, host, sizeof host); addr_in(P(void, 0), I32(1), &a, &n); } }
        if (!e && strlen(host) >= U32(3)) e = ERR_BUFFER;
        else if (!e) { if (wide) a2w(host, -1, P(u16, 2), U32(3)); else strcpy(P(char, 2), host); }
    }
    if (!e && arg(c, 4) && U32(5)) {
        int port = port_of(&a); snprintf(serv, sizeof serv, "%d", port);
        if (!(fl & 8)) for (size_t k = 0; k < sizeof services / sizeof *services; k++) if (services[k].port == port && services[k].udp != (fl & 16 ? 0 : 1)) { snprintf(serv, sizeof serv, "%s", services[k].name); break; }
        if (strlen(serv) >= U32(5)) e = ERR_BUFFER;
        else if (wide) a2w(serv, -1, P(u16, 4), U32(5)); else strcpy(P(char, 4), serv);
    }
    set_err(c, e);
    return e;
}
F(getnameinfo) { return get_name_info(c, false); }
F(GetNameInfoW) { return get_name_info(c, true); }

// hostent, servent, protoent: vùng nhớ riêng từng luồng, lượt gọi sau ghi đè, đúng như Windows
typedef struct { u64 name, alias; i16 type, len; u32 pad; u64 list; } Hostent;
static u32 make_hostent(const char *name, const Addr *a, u32 n, u8 *buf, size_t cap) { // trả về số byte đã dùng, 0 nếu không đủ chỗ
    size_t nl = strlen(name) + 1, each = a[0].sa.sa_family == AF_INET6 ? 16 : 4, need = sizeof(Hostent) + 8 + 8 * (n + 1) + each * n + nl;
    if (need > cap) return 0;
    Hostent *h = (Hostent *)buf; u64 *none = (u64 *)(h + 1), *list = none + 1; u8 *at = (u8 *)(list + n + 1);
    *none = 0; *h = (Hostent){ 0, (u64)none, each == 16 ? WIN_INET6 : AF_INET, (i16)each, 0, (u64)list };
    for (u32 i = 0; i < n; i++, at += each) { list[i] = (u64)at; memcpy(at, each == 16 ? (const void *)&a[i].in6.sin6_addr : (const void *)&a[i].in.sin_addr, each); }
    list[n] = 0; h->name = (u64)at; memcpy(at, name, nl);
    return (u32)need;
}
static u8 *net_buffer(void) { static __thread u64 *b; if (!b) b = malloc(1024); return (u8 *)b; } // luồng thoát thì mất 1 KB, chỉ ở luồng có tra tên
F(gethostbyname) {
    Addr a[32]; u32 n; char canon[256];
    if (!atomic_load(&started)) return fail0(c, WSANOTINITIALISED);
    u32 e = resolve(arg(c, 0) ? P(char, 0) : "", AF_INET, 2, a, 32, &n, canon, sizeof canon);
    if (e) return fail0(c, e);
    return make_hostent(canon, a, n, net_buffer(), 1024) ? (u64)net_buffer() : fail0(c, WSANO_RECOVERY);
}
F(gethostbyaddr) { // (địa chỉ, cỡ, họ)
    Addr a = { 0 }; char host[NI_MAXHOST]; int six = I32(2) == WIN_INET6;
    if (!arg(c, 0) || I32(1) < (six ? 16 : 4)) return fail0(c, WSAEFAULT);
    a.sa.sa_family = six ? AF_INET6 : AF_INET; memcpy(six ? (void *)&a.in6.sin6_addr : (void *)&a.in.sin_addr, P(void, 0), six ? 16 : 4);
    if (!six && ntohl(a.in.sin_addr.s_addr) >> 24 == 127) strcpy(host, "localhost");
    else if (net_check(&a) || getnameinfo(&a.sa, six ? 28 : 16, host, sizeof host, NULL, 0, NI_NAMEREQD)) return fail0(c, WSAHOST_NOT_FOUND);
    return make_hostent(host, &a, 1, net_buffer(), 1024) ? (u64)net_buffer() : fail0(c, WSANO_RECOVERY);
}
static _Atomic u32 async_id = 1;
F(WSAAsyncGetHostByName) { // (hwnd, msg, tên, vùng nhớ, cỡ): tra ngay rồi gửi tin
    Addr a[32]; u32 n, id = atomic_fetch_add(&async_id, 1); char canon[256];
    u32 e = resolve(arg(c, 2) ? P(char, 2) : "", AF_INET, 2, a, 32, &n, canon, sizeof canon), used = e ? 0 : make_hostent(canon, a, n, P(u8, 3), U32(4));
    if (!e && !used) e = WSAENOBUFS, used = 1024;
    post_message(arg(c, 0), U32(1), id, used | e << 16, 0);
    return id;
}
F(WSACancelAsyncRequest) { return wfail(c, WSAEINVAL); }
F(async_none) { return fail0(c, WSAEOPNOTSUPP); }
F(gethostname) {
    char *me = env_dup("COMPUTERNAME"); const char *s = me ? me : "VIGIL"; u32 e = 0;
    if (!arg(c, 0) || (i32)U32(1) <= (i32)strlen(s)) e = WSAEFAULT; else strcpy(P(char, 0), s);
    free(me);
    return e ? wfail(c, e) : 0;
}
F(GetHostNameW) {
    char *me = env_dup("COMPUTERNAME"); const char *s = me ? me : "VIGIL"; u32 e = 0;
    if (!arg(c, 0) || (i32)U32(1) <= (i32)strlen(s)) e = WSAEFAULT; else a2w(s, -1, P(u16, 0), U32(1));
    free(me);
    return e ? wfail(c, e) : 0;
}
static u64 make_servent(size_t k, const char *proto) { // Win64: {tên, bí danh, giao thức, cổng}
    u64 *b = (u64 *)net_buffer(); u8 *t = (u8 *)(b + 6);
    b[4] = 0; b[0] = (u64)t; strcpy((char *)t, services[k].name); t += strlen((char *)t) + 1; b[1] = (u64)&b[4]; b[2] = (u64)t; strcpy((char *)t, proto); b[3] = htons(services[k].port);
    return (u64)b;
}
static u64 find_service(Cpu *c, const char *name, int port, const char *proto) {
    for (size_t k = 0; k < sizeof services / sizeof *services; k++) {
        if (name ? strcasecmp(name, services[k].name) != 0 : port != services[k].port) continue;
        bool udp = proto && !strcasecmp(proto, "udp");
        if (proto && services[k].udp != 2 && services[k].udp != udp) continue;
        return make_servent(k, proto ? proto : services[k].udp == 1 ? "udp" : "tcp");
    }
    return fail0(c, WSANO_DATA);
}
F(getservbyname) { return arg(c, 0) ? find_service(c, P(char, 0), 0, P(char, 1)) : fail0(c, WSANO_DATA); }
F(getservbyport) { return find_service(c, NULL, ntohs((u16)arg(c, 0)), P(char, 1)); }
static u64 find_protocol(Cpu *c, const char *name, int number) {
    static const struct { const char *name; i16 n; } all[] = { { "ip", 0 }, { "icmp", 1 }, { "igmp", 2 }, { "tcp", 6 }, { "udp", 17 }, { "ipv6", 41 }, { "ipv6-icmp", 58 } };
    for (size_t k = 0; k < sizeof all / sizeof *all; k++) if (name ? !strcasecmp(name, all[k].name) : number == all[k].n) {
        u64 *b = (u64 *)net_buffer(); b[4] = 0; b[0] = (u64)&b[6]; strcpy((char *)&b[6], all[k].name); b[1] = (u64)&b[4]; b[2] = (u64)all[k].n; return (u64)b;
    }
    return fail0(c, WSANO_DATA);
}
F(getprotobyname) { return find_protocol(c, arg(c, 0) ? P(char, 0) : "", 0); }
F(getprotobynumber) { return find_protocol(c, NULL, I32(0)); }

// Phần còn lại của ws2_32: nhà cung cấp lớp, QoS, danh bạ dịch vụ
F(unsupported) { return wfail(c, WSAEOPNOTSUPP); }
F(unsupported0) { return fail0(c, WSAEOPNOTSUPP); }
// x64 WSAQUERYSET. The CEF network notifier needs connected network names,
// not an Internet reachability test. Reuse the same visibility policy as IP Helper.
typedef struct {
    Obj o;
    pthread_mutex_t mu;
    int count, cursor;
    bool ended;
    char names[16][IF_NAMESIZE];
} NlaQuery;
static void nla_destroy(Obj *o) {
    pthread_mutex_destroy(&((NlaQuery *)o)->mu);
    free(o);
}
static NlaQuery *nla_get(u64 h) {
    Obj *o = handle_get(h, OBJ_OTHER);
    if (!o || o->destroy != nla_destroy) { obj_put(o); return NULL; }
    return (NlaQuery *)o;
}
F(WSALookupServiceBegin) {
    if (!atomic_load(&started)) return wfail(c, WSANOTINITIALISED);
    u32 *q = P(u32, 0);
    u64 *out = P(u64, 2);
    if (!q || !out) return wfail(c, WSAEFAULT);
    if (wow_on) return wfail(c, WSAEOPNOTSUPP); // WOW thunk lacks variable output storage
    if (q[0] < 120) return wfail(c, WSAEFAULT);
    if (q[10] != 15) return wfail(c, WSASERVICE_NOT_FOUND);
    if (!(U32(1) & 0x10) || ((u64 *)q)[1] || ((u64 *)q)[2] || ((u64 *)q)[6] ||
        ((u64 *)q)[7] || q[16] || ((u64 *)q)[10] || q[22] || ((u64 *)q)[14])
        return wfail(c, WSAEOPNOTSUPP); // no filtered or provider-specific queries yet
    NlaQuery *query = calloc(1, sizeof *query);
    if (!query) return wfail(c, WSAENOBUFS);
    obj_init(&query->o, OBJ_OTHER, nla_destroy);
    pthread_mutex_init(&query->mu, NULL);
    Nic k[16]; int n = nics(k, 16);
    for (int i=0; i<n; ++i)
        if (k[i].n && !(k[i].flags & IFF_LOOPBACK) && (k[i].flags & IFF_RUNNING))
            memcpy(query->names[query->count++], k[i].name, IF_NAMESIZE);
    u64 h = handle_new(&query->o);
    if (!h) { obj_put(&query->o); return wfail(c, WSAENOBUFS); }
    *out = h;
    set_err(c, 0);
    return 0;
}
static u64 nla_next(Cpu *c, bool wide) {
    if (!atomic_load(&started)) return wfail(c, WSANOTINITIALISED);
    NlaQuery *q = nla_get(arg(c, 0));
    if (!q) return wfail(c, ERR_HANDLE);
    u32 *len = P(u32, 2), *out = P(u32, 3), err = 0;
    pthread_mutex_lock(&q->mu);
    if (q->ended) err = ERR_HANDLE;
    else if (!len) err = WSAEFAULT;
    else if (q->cursor >= q->count) err = 10110; // WSA_E_NO_MORE
    else {
        const char *name = q->names[q->cursor];
        u32 need = 120 + (u32)(strlen(name)+1)*(wide ? 2u : 1u);
        if (!out || *len < need) { *len = need; err = WSAEFAULT; }
        else {
            memset(out, 0, need);
            out[0] = *len = need;
            out[10] = 15;
            ((u64 *)out)[1] = (u64)(out+30);
            if (wide) a2w(name, -1, (u16 *)(out+30), (need-120)/2);
            else memcpy(out+30, name, need-120);
            ++q->cursor;
        }
    }
    pthread_mutex_unlock(&q->mu);
    obj_put(&q->o);
    if (err) return wfail(c, err);
    set_err(c, 0);
    return 0;
}
F(WSALookupServiceNextA) { return nla_next(c, false); }
F(WSALookupServiceNextW) { return nla_next(c, true); }
F(WSALookupServiceEnd) {
    if (!atomic_load(&started)) return wfail(c, WSANOTINITIALISED);
    NlaQuery *q = nla_get(arg(c, 0));
    if (!q) return wfail(c, ERR_HANDLE);
    pthread_mutex_lock(&q->mu);
    bool ok = !q->ended && handle_close(arg(c, 0));
    if (ok) q->ended = true;
    pthread_mutex_unlock(&q->mu);
    obj_put(&q->o);
    return ok ? 0 : wfail(c, ERR_HANDLE);
}
F(WSAEnumNameSpaceProviders) { *P(u32, 0) = 0; return 0; }
F(WSAProviderConfigChange) { return wfail(c, WSAEOPNOTSUPP); }
F(WSASendDisconnect) { arg_home(c)[1] = 1; c->r[RDX] = 1; return f_shutdown(c); }
F(WSARecvDisconnect) { c->r[RDX] = 0; return f_shutdown(c); }

// ======== iphlpapi ========
// Bảng địa chỉ và cổng ra lấy từ nhân; Android chặn /proc/net nên cổng ra có thể không biết, khi đó để trống.
static u32 default_gateway(char *nic, size_t cap) { // địa chỉ theo thứ tự mạng, 0 nếu không rõ
    FILE *f = net_level() ? fopen("/proc/net/route", "re") : NULL; char line[256], name[64]; unsigned dst, gw, flags; u32 r = 0;
    if (!f) return 0;
    while (fgets(line, sizeof line, f)) if (sscanf(line, "%63s %x %x %x", name, &dst, &gw, &flags) == 4 && !dst && flags & 2) { r = gw; snprintf(nic, cap, "%s", name); break; }
    fclose(f);
    return r;
}
static int dns_servers(Addr *out, int max) {
    if (net_level() != 2 || max <= 0) return 0;
#ifdef __ANDROID__
    const char *servers = getenv("VIGIL_ANDROID_DNS");
    if (servers) {
        char list[320], *next = NULL;
        if (strlen(servers) >= sizeof list) return 0;
        strcpy(list, servers);
        int count = 0;
        for (char *s = strtok_r(list, ",", &next); s && count < max; s = strtok_r(NULL, ",", &next))
            if (parse_addr(s, strchr(s, ':') ? AF_INET6 : AF_INET, &out[count])) count++;
        static _Atomic int previous_count = -1;
        if (atomic_load_explicit(&previous_count, memory_order_relaxed) != count &&
            atomic_exchange_explicit(&previous_count, count, memory_order_relaxed) != count)
            log_api("Android DNS server count=%d", count);
        return count;
    }
#endif
    FILE *f = fopen("/etc/resolv.conf", "re"); char line[256], ip[64]; int n = 0;
    if (!f) return 0;
    while (n < max && fgets(line, sizeof line, f)) if (sscanf(line, " nameserver %63s", ip) == 1 && parse_addr(ip, strchr(ip, ':') ? AF_INET6 : AF_INET, &out[n])) n++;
    fclose(f);
    return n;
}
static void nic_names(const Nic *k, char *guid, char *friendly, char *desc) { // GUID cố định suy từ tên giao diện
    const u8 *m = k->mac; bool lo = k->flags & IFF_LOOPBACK, wifi = !strncmp(k->name, "wl", 2);
    sprintf(guid, "{%02X%02X%02X%02X-5647-4E45-8000-%02X%02X%02X%02X%02X%02X}", m[2], m[3], m[4], m[5], m[0], m[1], m[2], m[3], m[4], m[5]);
    strcpy(friendly, lo ? "Loopback Pseudo-Interface 1" : wifi ? "Wi-Fi" : "Ethernet"); strcpy(desc, lo ? "Software Loopback Interface 1" : wifi ? "Wireless Network Adapter" : "Network Adapter");
}
static u32 nic_type(const Nic *k) { return k->flags & IFF_LOOPBACK ? 24 : !strncmp(k->name, "wl", 2) ? 71 : 6; }

typedef struct { u8 *base; size_t at, cap; } Arena; // cấp dần trong vùng nhớ của người gọi; vẫn đếm tiếp khi đã hết để biết cỡ cần
static void *take(Arena *a, size_t n) { size_t at = a->at; a->at += (n + 7) & ~7ull; return a->at <= a->cap ? memset(a->base + at, 0, n) : NULL; }
static void *take_addr(Arena *a, const Addr *v) { int n = v->sa.sa_family == AF_INET6 ? 28 : 16; void *p = take(a, 32); if (p) addr_out(v, (socklen_t)n, p, n); return p; }
static u16 *take_wide(Arena *a, const char *s) { size_t n = strlen(s) + 1; u16 *p = take(a, n * 2); if (p) a2w(s, -1, p, n); return p; }

static bool host_v6(void) { static int v = -1; if (v < 0) { const int s = socket(AF_INET6, SOCK_STREAM | SOCK_CLOEXEC, 0); v = s >= 0; if (s >= 0) close(s); } return v; } // máy chủ tắt IPv6 thì đừng báo card có IPv6
F(GetAdaptersAddresses) { // (họ, cờ, 0, ra, *cỡ)
    u32 af = U32(0), flags = U32(1), *len = P(u32, 4); Nic k[16]; int n = nics(k, 16); char gwnic[64] = "", guid[64], fr[64], de[64]; Addr dns[4]; int nd = dns_servers(dns, 4);
    if (!len || (af && af != AF_INET && af != WIN_INET6)) return ERR_PARAM;
    u32 gw = default_gateway(gwnic, sizeof gwnic); Arena a = { P(u8, 3), 0, arg(c, 3) ? *len : 0 }; u64 zero = 0, *prev = NULL;
    for (int i = 0; i < n; i++) {
        u8 *p = take(&a, 448); nic_names(&k[i], guid, fr, de);
        if (p && prev) *prev = (u64)p;
        if (p) prev = (u64 *)(p + 8);
        char *id = take(&a, strlen(guid) + 1); u16 *w1 = take_wide(&a, ""), *w2 = take_wide(&a, de), *w3 = take_wide(&a, fr); bool lo = k[i].flags & IFF_LOOPBACK;
        if (id) strcpy(id, guid);
        if (p) {
            *(u32 *)p = 448; *(u32 *)(p + 4) = (u32)k[i].index; *(u64 *)(p + 16) = (u64)id; *(u64 *)(p + 56) = (u64)w1; *(u64 *)(p + 64) = (u64)w2; if (!(flags & 0x20)) *(u64 *)(p + 72) = (u64)w3;
            if (!lo) memcpy(p + 80, k[i].mac, 6), *(u32 *)(p + 88) = 6;
            *(u32 *)(p + 92) = (host_v6() ? 0x180 : 0x80) | (lo ? 0 : 4); *(u32 *)(p + 96) = lo ? ~0u : (u32)k[i].mtu; *(u32 *)(p + 100) = nic_type(&k[i]); *(u32 *)(p + 104) = 1; *(u32 *)(p + 108) = host_v6() ? (u32)k[i].index : 0;
            for (int z = 0; z < 16; z++) *(u32 *)(p + 112 + 4 * z) = (u32)k[i].index;
            *(u64 *)(p + 184) = *(u64 *)(p + 192) = lo ? 1073741824 : 1000000000; *(u32 *)(p + 216) = *(u32 *)(p + 220) = lo ? 75 : 25; *(u64 *)(p + 224) = (u64)nic_type(&k[i]) << 48 | (u64)k[i].index << 24; *(u32 *)(p + 248) = 1; *(u32 *)(p + 268) = 1;
        }
        u64 *tail = p ? (u64 *)(p + 24) : &zero, *ptail = p ? (u64 *)(p + 176) : &zero;
        for (int j = 0; j < k[i].n; j++) {
            bool six = k[i].addr[j].sa.sa_family == AF_INET6; int len_ = six ? 28 : 16;
            if ((af == AF_INET && six) || (af == WIN_INET6 && !six)) continue;
            if (!(flags & 1)) {
                u8 *u = take(&a, 64); void *s = take_addr(&a, &k[i].addr[j]);
                if (u) { *(u32 *)u = 64; *(u32 *)(u + 4) = 1; *(u64 *)(u + 16) = (u64)s; *(i32 *)(u + 24) = len_; *(u32 *)(u + 32) = *(u32 *)(u + 36) = lo ? 2 : 3; *(u32 *)(u + 40) = 4; *(u32 *)(u + 44) = *(u32 *)(u + 48) = *(u32 *)(u + 52) = ~0u; u[56] = (u8)k[i].prefix[j]; *tail = (u64)u; tail = (u64 *)(u + 8); }
            }
            if (flags & 0x10) {
                Addr net = k[i].addr[j]; int bits = k[i].prefix[j];
                if (!six) net.in.sin_addr.s_addr &= htonl(bits ? ~0u << (32 - bits) : 0); else for (int b = bits; b < 128; b++) net.in6.sin6_addr.s6_addr[b / 8] &= (u8)~(0x80 >> b % 8);
                u8 *u = take(&a, 40); void *s = take_addr(&a, &net);
                if (u) { *(u32 *)u = 40; *(u64 *)(u + 16) = (u64)s; *(i32 *)(u + 24) = len_; *(u32 *)(u + 32) = (u32)bits; *ptail = (u64)u; ptail = (u64 *)(u + 8); }
            }
        }
        if (lo) continue;
        u64 *dtail = p ? (u64 *)(p + 48) : &zero;
        if (!(flags & 8)) for (int j = 0; j < nd; j++) { u8 *u = take(&a, 32); void *s = take_addr(&a, &dns[j]); if (u) { *(u32 *)u = 32; *(u64 *)(u + 16) = (u64)s; *(i32 *)(u + 24) = dns[j].sa.sa_family == AF_INET6 ? 28 : 16; *dtail = (u64)u; dtail = (u64 *)(u + 8); } }
        if (gw && !strcmp(gwnic, k[i].name) && flags & 0x80 && af != WIN_INET6) {
            Addr g = { 0 }; g.sa.sa_family = AF_INET; g.in.sin_addr.s_addr = gw; u8 *u = take(&a, 32); void *s = take_addr(&a, &g);
            if (u) { *(u32 *)u = 32; *(u64 *)(u + 16) = (u64)s; *(i32 *)(u + 24) = 16; *(u64 *)(p + 208) = (u64)u; }
        }
    }
    bool fit = a.at <= a.cap && a.base; *len = (u32)a.at;
    return !n ? ERR_NODATA : fit ? 0 : ERR_OVERFLOW;
}
static void ip_string(u8 *p, u32 ip, u32 mask, u32 context) { struct in_addr v = { ip }; inet_ntop(AF_INET, &v, (char *)p + 8, 16); v.s_addr = mask; inet_ntop(AF_INET, &v, (char *)p + 24, 16); *(u32 *)(p + 40) = context; }
F(GetAdaptersInfo) { // (ra, *cỡ): chỉ IPv4, không kể loopback
    u32 *len = P(u32, 1), need = 0; Nic k[16]; int n = nics(k, 16); char gwnic[64] = "", guid[64], fr[64], de[64]; u32 gw = default_gateway(gwnic, sizeof gwnic); u8 *out = P(u8, 0), *prev = NULL;
    if (!len) return ERR_PARAM;
    for (int i = 0; i < n; i++) if (!(k[i].flags & IFF_LOOPBACK)) need += 704;
    if (!need) return ERR_NODATA;
    if (!out || *len < need) { *len = need; return ERR_OVERFLOW; }
    memset(out, 0, need);
    for (int i = 0; i < n; i++) {
        if (k[i].flags & IFF_LOOPBACK) continue;
        nic_names(&k[i], guid, fr, de);
        if (prev) *(u64 *)prev = (u64)out;
        strcpy((char *)out + 12, guid); strcpy((char *)out + 272, de); *(u32 *)(out + 404) = 6; memcpy(out + 408, k[i].mac, 6); *(u32 *)(out + 8) = *(u32 *)(out + 416) = (u32)k[i].index; *(u32 *)(out + 420) = nic_type(&k[i]); *(u32 *)(out + 424) = 1;
        ip_string(out + 440, 0, 0, 0); ip_string(out + 488, gw && !strcmp(gwnic, k[i].name) ? gw : 0, 0, 0); ip_string(out + 536, 0, 0, 0); ip_string(out + 592, 0, 0, 0); ip_string(out + 640, 0, 0, 0);
        for (int j = 0; j < k[i].n; j++) if (k[i].addr[j].sa.sa_family == AF_INET) { u32 ip = k[i].addr[j].in.sin_addr.s_addr; ip_string(out + 440, ip, htonl(k[i].prefix[j] ? ~0u << (32 - k[i].prefix[j]) : 0), ntohl(ip)); break; }
        prev = out; out += 704;
    }
    *len = need;
    return 0;
}
F(GetNetworkParams) {
    u32 *len = P(u32, 1); u8 *out = P(u8, 0); Addr d[4]; int n = dns_servers(d, 4), v4 = 0; for (int i = 0; i < n; i++) if (d[i].sa.sa_family == AF_INET) d[v4++] = d[i];
    u32 need = 600 + (v4 > 1 ? 48u * (u32)(v4 - 1) : 0);
    if (!len) return ERR_PARAM;
    if (!out || *len < need) { *len = need; return ERR_OVERFLOW; }
    memset(out, 0, need); *len = need;
    char *me = env_dup("COMPUTERNAME"); snprintf((char *)out, 132, "%s", me ? me : "VIGIL"); free(me);
    ip_string(out + 272, v4 ? d[0].in.sin_addr.s_addr : 0, 0, 0); *(u32 *)(out + 320) = 8; *(u32 *)(out + 592) = 1;
    for (int i = 1; i < v4; i++) { u8 *p = out + 600 + 48 * (i - 1); ip_string(p, d[i].in.sin_addr.s_addr, 0, 0); *(u64 *)(i == 1 ? out + 272 : p - 48) = (u64)p; }
    return 0;
}
static u32 best_index(const Addr *to, socklen_t n, u32 *index) { // hỏi nhân bằng một socket UDP: connect không gửi gì ra ngoài
    Addr a = *to, me; socklen_t ml = sizeof me; Nic k[16]; u32 r = 1231; // ERROR_NETWORK_UNREACHABLE
    if (net_check(to)) return r;
    int fd = socket(a.sa.sa_family, SOCK_DGRAM | SOCK_CLOEXEC, 0); a.in.sin_port = htons(9);
    if (fd >= 0 && !connect(fd, &a.sa, n) && !getsockname(fd, &me.sa, &ml)) {
        int m = nics(k, 16);
        for (int i = 0; i < m && r; i++) for (int j = 0; j < k[i].n; j++) if (addr_same_host(&k[i].addr[j], &me)) { *index = (u32)k[i].index; r = 0; break; }
    }
    if (fd >= 0) close(fd);
    return r;
}
F(GetBestInterface) { Addr a = { 0 }; a.sa.sa_family = AF_INET; a.in.sin_addr.s_addr = U32(0); return arg(c, 1) ? best_index(&a, 16, P(u32, 1)) : ERR_PARAM; }
F(GetBestInterfaceEx) { Addr a; socklen_t n; const u16 *f = P(u16, 0); if (!f || !arg(c, 1)) return ERR_PARAM; return addr_in(f, *f == WIN_INET6 ? 28 : 16, &a, &n) ? ERR_PARAM : best_index(&a, n, P(u32, 1)); }
static void if_row(const Nic *k, u8 *p) { // MIB_IFROW
    char guid[64], fr[64], de[64], path[96]; nic_names(k, guid, fr, de); memset(p, 0, 860);
    snprintf(path, sizeof path, "\\DEVICE\\TCPIP_%s", guid); a2w(path, -1, (u16 *)p, 256);
    *(u32 *)(p + 512) = (u32)k->index; *(u32 *)(p + 516) = nic_type(k); *(u32 *)(p + 520) = (u32)k->mtu; *(u32 *)(p + 524) = 1000000000; if (!(k->flags & IFF_LOOPBACK)) *(u32 *)(p + 528) = 6, memcpy(p + 532, k->mac, 6);
    *(u32 *)(p + 540) = 1; *(u32 *)(p + 544) = 5; *(u32 *)(p + 600) = (u32)strlen(de) + 1; strcpy((char *)p + 604, de);
}
F(GetIfTable) {
    u32 *len = P(u32, 1), need; u8 *out = P(u8, 0); Nic k[16]; int n = nics(k, 16); need = 4 + 860 * (u32)n;
    if (!len) return ERR_PARAM;
    if (!out || *len < need) { *len = need; return ERR_BUFFER; }
    *(u32 *)out = (u32)n; for (int i = 0; i < n; i++) if_row(&k[i], out + 4 + 860 * i);
    return 0;
}
F(GetIfEntry) { u8 *p = P(u8, 0); Nic k[16]; int n = nics(k, 16); for (int i = 0; i < n; i++) if (*(u32 *)(p + 512) == (u32)k[i].index) { if_row(&k[i], p); return 0; } return 2; }
F(GetNumberOfInterfaces) { Nic k[16]; *P(u32, 0) = (u32)nics(k, 16); return 0; }
F(GetIpAddrTable) { // MIB_IPADDRROW {địa chỉ, giao diện, mặt nạ, phát rộng, cỡ ghép, 0, kiểu}
    u32 *len = P(u32, 1), n = 0, need; u8 *out = P(u8, 0); Nic k[16]; int m = nics(k, 16);
    for (int i = 0; i < m; i++) for (int j = 0; j < k[i].n; j++) n += k[i].addr[j].sa.sa_family == AF_INET;
    need = 4 + 24 * n;
    if (!len) return ERR_PARAM;
    if (!out || *len < need) { *len = need; return ERR_BUFFER; }
    *(u32 *)out = n; u8 *p = out + 4;
    for (int i = 0; i < m; i++) for (int j = 0; j < k[i].n; j++) if (k[i].addr[j].sa.sa_family == AF_INET) {
        u32 row[6] = { k[i].addr[j].in.sin_addr.s_addr, (u32)k[i].index, htonl(k[i].prefix[j] ? ~0u << (32 - k[i].prefix[j]) : 0), 1, 65535, 1u << 16 }; memcpy(p, row, 24); p += 24;
    }
    return 0;
}
F(GetIpForwardTable) { // chỉ đường ra mặc định, nếu biết
    u32 *len = P(u32, 1); u8 *out = P(u8, 0); char nic[64]; u32 gw = default_gateway(nic, sizeof nic), n = gw != 0, need = 4 + 56 * n;
    if (!len) return ERR_PARAM;
    if (!out || *len < need) { *len = need; return ERR_BUFFER; }
    memset(out, 0, need); *(u32 *)out = n;
    if (gw) { u32 *r = (u32 *)(out + 4); r[3] = gw; r[4] = if_nametoindex(nic); r[5] = 4; r[6] = 3; r[9] = 25; }
    return n ? 0 : ERR_NODATA;
}
F(GetInterfaceInfo) { return ERR_NODATA; }
F(empty_table) { u32 *len = P(u32, 1); if (!len) return ERR_PARAM; if (!arg(c, 0) || *len < 8) { *len = 8; return ERR_BUFFER; } *P(u32, 0) = 0; return 0; } // Android chặn /proc/net: nói là không có kết nối nào
F(if_nametoindex_) { const char *s = P(char, 0); if (!s) return 0; if (!strncasecmp(s, "ethernet_", 9) || !strncasecmp(s, "wireless_", 9)) return (u64)atoi(strchr(s, '_') + 1); return if_nametoindex(s); }
F(if_indextoname_) { return if_indextoname(U32(0), P(char, 1)) ? arg(c, 1) : 0; }
F(ConvertInterfaceIndexToLuid) { Nic k[16]; int n = nics(k, 16); for (int i = 0; i < n; i++) if (U32(0) == (u32)k[i].index) { *P(u64, 1) = (u64)nic_type(&k[i]) << 48 | (u64)k[i].index << 24; return 0; } return 2; }
F(ConvertInterfaceLuidToIndex) { u32 i = (u32)(*P(u64, 0) >> 24 & 0xffffff); if (!i) return ERR_PARAM; *P(u32, 1) = i; return 0; }
static _Atomic int icmp_refs;
F(IcmpCreateFile) { atomic_fetch_add(&icmp_refs, 1); return handle_new(event_new(true, false)); }
F(IcmpCloseHandle) { return handle_close(arg(c, 0)); }
// Một lượt echo: ổ thô nếu được phép, không thì ổ ping. Trả về mã trạng thái IP_* (11000...) của gói nhận được, hoặc mã lỗi hệ thống (< 11000) khi không gửi được
typedef struct { Addr from; u32 rtt; u8 ttl, tos, data[65536]; u32 n; } EchoGot;
static u32 icmp_status(int af, int type, int code) { // loại, mã của gói lỗi ICMP -> IP_*
    if (af == AF_INET6) return type == 1 ? (code == 0 ? 11002 : code == 4 ? 11005 : 11003) : type == 2 ? 11009 : type == 3 ? 11013 : 11050;
    return type == 3 ? (code == 0 || code == 6 ? 11002 : code == 2 ? 11004 : code == 3 ? 11005 : code == 4 ? 11009 : 11003) : type == 11 ? (code ? 11014 : 11013) : type == 12 ? 11015 : type == 4 ? 11016 : 11050;
}
static u32 icmp_echo(const Addr *to, const u8 *data, u32 n, int ttl, int tos, bool df, u32 timeout, EchoGot *g) {
    static _Atomic u32 seqs; const int af = to->sa.sa_family, one = 1; const bool six = af == AF_INET6; bool ping = false; memset(g, 0, sizeof *g - sizeof g->data - 8); g->n = 0;
    int fd = raw_socket(af, SOCK_RAW, six ? IPPROTO_ICMPV6 : IPPROTO_ICMP); if (fd < 0 && (ping = (fd = ping_socket(af)) >= 0)) setsockopt(fd, six ? IPPROTO_IPV6 : IPPROTO_IP, six ? IPV6_RECVERR : IP_RECVERR, &one, sizeof one);
    if (fd < 0) return 5;
    if (ttl) setsockopt(fd, six ? IPPROTO_IPV6 : IPPROTO_IP, six ? IPV6_UNICAST_HOPS : IP_TTL, &ttl, sizeof ttl);
    if (tos && !six) setsockopt(fd, IPPROTO_IP, IP_TOS, &tos, sizeof tos);
    if (!six) { const int d = df ? IP_PMTUDISC_PROBE : IP_PMTUDISC_DONT; setsockopt(fd, IPPROTO_IP, IP_MTU_DISCOVER, &d, sizeof d); setsockopt(fd, IPPROTO_IP, IP_RECVTTL, &one, sizeof one); } else setsockopt(fd, IPPROTO_IPV6, IPV6_RECVHOPLIMIT, &one, sizeof one);
    u8 *b = malloc(65536 + 128); const u32 no = atomic_fetch_add(&seqs, 1); const u16 id = (u16)(getpid() ^ no >> 16), seq = (u16)no; u32 st = 11010; if (!b) { close(fd); return ERR_MEMORY; }
    b[0] = six ? 128 : 8; b[1] = b[2] = b[3] = 0; put_be16(b + 4, id); put_be16(b + 6, seq); memcpy(b + 8, data, n); if (!six) put_be16(b + 2, inet_sum(b, n + 8));
    const i64 t0 = now_ns(), until = deadline_ms(timeout); ssize_t r; Addr dst = *to; if (six) dst.in6.sin6_port = 0; else dst.in.sin_port = 0;
    do r = sendto(fd, b, n + 8, MSG_NOSIGNAL, &dst.sa, six ? sizeof dst.in6 : sizeof dst.in); while (r < 0 && errno == EINTR);
    if (r < 0) { const int e = errno; close(fd); free(b); return e == EMSGSIZE ? 11009 : e == ENETUNREACH || e == EHOSTUNREACH ? 1231 : e == EACCES || e == EPERM ? 5 : 1214; }
    for (;;) {
        struct pollfd p = { fd, POLLIN, 0 }; const int k = poll(&p, 1, left_ms(until)); if (!k) break; if (k < 0) { if (errno == EINTR) continue; st = 11050; break; }
        char ctl[512]; struct iovec v = { b, 65536 + 128 }; struct msghdr m = { .msg_name = &g->from, .msg_namelen = sizeof g->from, .msg_iov = &v, .msg_iovlen = 1, .msg_control = ctl, .msg_controllen = sizeof ctl };
        const bool bad = !(p.revents & POLLIN); r = recvmsg(fd, &m, MSG_DONTWAIT | (bad ? MSG_ERRQUEUE : 0)); if (r < 0) { if (errno == EINTR || errno == EAGAIN || ping) { if (left_ms(until) > 0) continue; break; } st = 11050; break; }
        g->rtt = (u32)((now_ns() - t0) / 1000000);
        if (bad) { // ổ ping: gói lỗi nằm trong hàng lỗi, kèm địa chỉ nơi báo
            struct { u32 no; u8 origin, type, code, pad; u32 info, data; Addr who; } x; bool hit = false;
            for (struct cmsghdr *q = CMSG_FIRSTHDR(&m); q; q = CMSG_NXTHDR(&m, q)) if ((q->cmsg_level == IPPROTO_IP && q->cmsg_type == IP_RECVERR) || (q->cmsg_level == IPPROTO_IPV6 && q->cmsg_type == IPV6_RECVERR)) { size_t l = q->cmsg_len - CMSG_LEN(0); memset(&x, 0, sizeof x); memcpy(&x, CMSG_DATA(q), l < sizeof x ? l : sizeof x); hit = x.origin == 2 || x.origin == 3; if (x.origin == 1) { st = x.no == EMSGSIZE ? 11009 : 11003; break; } }
            if (hit) { g->from = x.who; st = icmp_status(af, x.type, x.code); } if (st != 11010) break; continue;
        }
        const u8 *q = b; size_t l = (size_t)r; for (struct cmsghdr *w = CMSG_FIRSTHDR(&m); w; w = CMSG_NXTHDR(&m, w)) if ((w->cmsg_level == IPPROTO_IP && w->cmsg_type == IP_TTL) || (w->cmsg_level == IPPROTO_IPV6 && w->cmsg_type == IPV6_HOPLIMIT)) { int t; memcpy(&t, CMSG_DATA(w), 4); g->ttl = (u8)t; }
        if (!six && !ping) { const size_t h = (size_t)(b[0] & 15) * 4; if (l < h + 8) continue; g->ttl = b[8]; g->tos = b[1]; q += h; l -= h; }
        if (l < 8) continue;
        if (q[0] == (six ? 129 : 0)) { if ((!ping && (q[4] << 8 | q[5]) != id) || (q[6] << 8 | q[7]) != seq) continue; g->n = (u32)(l - 8); memcpy(g->data, q + 8, g->n); st = 0; break; }
        if (six ? q[0] < 128 : q[0] == 3 || q[0] == 4 || q[0] == 11 || q[0] == 12) { // bên trong là đầu IP và 8 byte đầu của gói mình gửi
            const u8 *in = q + 8; size_t left = l - 8, h = six ? 40 : left ? (size_t)(in[0] & 15) * 4 : 0; if (left < h + 8 || in[h] != (six ? 128 : 8) || (in[h + 4] << 8 | in[h + 5]) != id || (in[h + 6] << 8 | in[h + 7]) != seq) continue;
            st = icmp_status(af, q[0], q[1]); break;
        }
    }
    close(fd); free(b); return st;
}
typedef struct { Addr to; u8 *data; u32 n, cap, timeout; int ttl, tos; bool df, wide; u8 *out; Obj *event, *thread; u64 apc, ctx; } Echo;
// ICMP_ECHO_REPLY: địa chỉ, trạng thái, thời gian, u16 cỡ, u16 0, *dữ liệu, {u8 ttl, tos, cờ, cỡ tuỳ chọn, *tuỳ chọn}. Bản IPv6: {cổng, flowinfo, địa chỉ, scope} đóng gói 26 byte rồi trạng thái, thời gian; dữ liệu nằm ngay sau
static u32 echo_run(Echo *e, u32 *err) { // số gói trả lời
    EchoGot *g = malloc(sizeof *g); if (!g) { *err = ERR_MEMORY; return 0; } const u32 st = icmp_echo(&e->to, e->data, e->n, e->ttl, e->tos, e->df, e->timeout, g); const bool six = e->to.sa.sa_family == AF_INET6; const u32 head = six ? 36 : e->wide ? 40 : 28;
    if (st && (st < 11000 || st == 11010 || st == 11050)) { *err = st; free(g); return 0; }
    u32 s2 = st, n = g->n; if (n > e->cap - head) { n = e->cap - head; s2 = 11001; } // IP_BUF_TOO_SMALL
    u8 *o = e->out; touch(&(struct iovec){ o, head + n }, 1); memset(o, 0, head);
    if (six) { memcpy(o + 6, &g->from.in6.sin6_addr, 16); memcpy(o + 22, &g->from.in6.sin6_scope_id, 4); memcpy(o + 28, &s2, 4); memcpy(o + 32, &g->rtt, 4); }
    else {
        memcpy(o, &g->from.in.sin_addr, 4); memcpy(o + 4, &s2, 4); memcpy(o + 8, &g->rtt, 4); *(u16 *)(o + 12) = (u16)n; const u64 at = (u64)(o + head); u8 *q = o + (e->wide ? 24 : 20);
        if (e->wide) *(u64 *)(o + 16) = at; else *(u32 *)(o + 16) = (u32)at; q[0] = g->ttl; q[1] = g->tos;
    }
    memcpy(o + head, g->data, n); free(g); *err = 0; return 1;
}
static void echo_free(Echo *e) { obj_put(e->event); obj_put(e->thread); free(e->data); free(e); }
static void *echo_thread(void *p) {
    Echo *e = p; u32 err; const u32 n = echo_run(e, &err);
    if (!n && e->to.sa.sa_family == AF_INET && e->cap >= 8) { touch(&(struct iovec){ e->out, 8 }, 1); *(u32 *)(e->out + 4) = err; } // IcmpParseReplies đọc lỗi ở đây
    if (e->apc) thread_queue_apc(e->thread, e->apc, 3, (u64[]){ e->ctx, 0, 0 });
    if (e->event) completion_event_set(e->event);
    echo_free(e); return NULL;
}
static u64 echo_send(Cpu *c, const Addr *to, u64 ev, u64 apc, u64 ctx, u64 data, u32 n, u64 opt, u64 out, u32 cap, u32 timeout) {
    const bool six = to->sa.sa_family == AF_INET6; const u32 head = six ? 36 : wow_on ? 28 : 40;
    if (!out || (n && !data)) return fail0(c, ERR_PARAM);
    if (cap < head) return fail0(c, ERR_BUFFER);
    if (n > 65500) return fail0(c, 11009);
    const u32 no = net_check(to); if (no) return fail0(c, no);
    Echo *e = calloc(1, sizeof *e); u32 err = 0; if (!e || !(e->data = malloc(n + 1))) { free(e); return fail0(c, ERR_MEMORY); }
    e->to = *to; memcpy(e->data, (void *)data, n); e->n = n; e->cap = cap; e->timeout = timeout; e->out = (u8 *)out; e->wide = !wow_on; if (opt) { const u8 *o = (u8 *)opt; e->ttl = o[0]; e->tos = o[1]; e->df = o[2] & 2; }
    if (!ev && !apc) { const u32 r = echo_run(e, &err); echo_free(e); return r ? r : fail0(c, err); }
    if (ev && !(e->event = completion_event_get(ev))) { echo_free(e); return fail0(c, 6); }
    if (ev) completion_event_reset(e->event);
    if (apc) { e->apc = apc; e->ctx = ctx; e->thread = obj_ref(pseudo_thread_obj()); }
    pthread_t t; if (pthread_create(&t, NULL, echo_thread, e)) { echo_free(e); return fail0(c, ERR_MEMORY); }
    pthread_detach(t); return fail0(c, ERR_PENDING);
}
static Addr addr_v4(u32 ip) { Addr a; memset(&a, 0, sizeof a); a.sa.sa_family = AF_INET; a.in.sin_addr.s_addr = ip; return a; }
F(IcmpSendEcho) { const Addr a = addr_v4(U32(1)); return echo_send(c, &a, 0, 0, 0, arg(c, 2), U32(3) & 0xffff, arg(c, 4), arg(c, 5), U32(6), U32(7)); }
F(IcmpSendEcho2) { const Addr a = addr_v4(U32(4)); return echo_send(c, &a, arg(c, 1), arg(c, 2), arg(c, 3), arg(c, 5), U32(6) & 0xffff, arg(c, 7), arg(c, 8), U32(9), U32(10)); }
F(IcmpSendEcho2Ex) { const Addr a = addr_v4(U32(5)); return echo_send(c, &a, arg(c, 1), arg(c, 2), arg(c, 3), arg(c, 6), U32(7) & 0xffff, arg(c, 8), arg(c, 9), U32(10), U32(11)); }
F(Icmp6SendEcho2) { Addr a; socklen_t n; const u32 e = arg(c, 5) ? addr_in(P(void, 5), 28, &a, &n) : ERR_PARAM; if (e || a.sa.sa_family != AF_INET6) return fail0(c, ERR_PARAM); return echo_send(c, &a, arg(c, 1), arg(c, 2), arg(c, 3), arg(c, 6), U32(7) & 0xffff, arg(c, 8), arg(c, 9), U32(10), U32(11)); }
F(NotifyAddrChange) { return arg(c, 0) && arg(c, 1) ? ERR_PENDING : ERR_UNSUPPORTED; } // chưa theo dõi: event sẽ không bao giờ sáng
F(CancelIPChangeNotify) { return 0; }
F(NotifyIpInterfaceChange) { if (arg(c, 4)) *P(u64, 4) = 1; return 0; } // (họ, hàm, ngữ cảnh, báo ngay, *handle)
F(CancelMibChangeNotify2) { return 0; }
F(net_unsupported) { return ERR_UNSUPPORTED; }

// ======== dnsapi ========
// DNS_RECORD: {next, tên, u16 loại, u16 cỡ dữ liệu, cờ, TTL, 0, dữ liệu}. Chỉ A và AAAA; loại khác cần hỏi máy chủ DNS trực tiếp
enum { DNS_NO_RECORDS = 9501, DNS_NAME_ERROR = 9003, DNS_SERVFAIL = 9002 };
// Process-local DNSAPI cache. No libc TTL: bound reuse to two seconds.
// Never cache errors or truncate a response. Flush invalidates pending writes.
typedef struct {
    char host[256];
    u32 type, count;
    i64 until;
    Addr addresses[8];
} DnsEntry;
static DnsEntry dns_entries[16];
static pthread_mutex_t dns_cache_mu = PTHREAD_MUTEX_INITIALIZER;
static unsigned dns_next, dns_generation;
static u32 dns_addresses(const char *host, u32 type, u32 flags, Addr *out, u32 *count) {
    int af = type == 1 ? AF_INET : AF_INET6;
    bool local_only = (flags & 0x10) != 0;
    bool bypass = (flags & (8 | 0x100)) != 0;
    if (!*host || strlen(host)>255) return WSAHOST_NOT_FOUND;
    bool lookup = !bypass && net_level();
    pthread_mutex_lock(&dns_cache_mu);
    unsigned generation = dns_generation;
    if (lookup) {
        i64 t = now_ns();
        for (unsigned i=0;i<16;i++) {
            DnsEntry *entry=&dns_entries[i];
            if (entry->until<=t || entry->type!=type || strcasecmp(host,entry->host)) continue;
            *count=entry->count;
            memcpy(out,entry->addresses,*count*sizeof *out);
            pthread_mutex_unlock(&dns_cache_mu);
            return 0;
        }
    }
    pthread_mutex_unlock(&dns_cache_mu);
    u32 error=resolve_internal(host,af,0,out,64,count,NULL,0,local_only);
    if (error || local_only || !*count || *count>8) return error;
    pthread_mutex_lock(&dns_cache_mu);
    if (generation==dns_generation) {
        DnsEntry *entry=NULL;
        for (unsigned i=0;i<16;i++)
            if (dns_entries[i].type==type && !strcasecmp(host,dns_entries[i].host)) { entry=dns_entries+i; break; }
        if (!entry) entry=&dns_entries[dns_next++%16];
        memcpy(entry->host,host,strlen(host)+1);
        entry->count=*count;
        entry->type=type;
        entry->until=now_ns()+2000000000LL;
        memcpy(entry->addresses,out,*count*sizeof *out);
    }
    pthread_mutex_unlock(&dns_cache_mu);
    return 0;
}
static u64 dns_query(Cpu *c, bool wide) { // (tên, loại, cờ, 0, **bản ghi, 0)
    char name[1100]; const char *q = narrow(arg(c, 0), wide, name, sizeof name); u32 type = U32(1) & 0xffff, n = 0; u64 *out = P(u64, 4); Addr a[64];
    if (!q || !out) return ERR_PARAM;
    *out = 0;
    if (type != 1 && type != 28) return DNS_NO_RECORDS;
    char bare[1100]; snprintf(bare, sizeof bare, "%s", q); size_t bl = strlen(bare); if (bl > 1 && bare[bl - 1] == '.') bare[bl - 1] = 0;
    u32 e = dns_addresses(bare, type, U32(2), a, &n);
    if (e) return e == WSANO_DATA ? DNS_NO_RECORDS : e == WSATRY_AGAIN ? 1460 : e == WSANO_RECOVERY ? DNS_SERVFAIL : DNS_NAME_ERROR;
    for (u32 i = 0; i < n; i++) {
        size_t nl = strlen(q) + 1; u8 *r = calloc(1, 88 + nl * 2);
        *(u64 *)(r + 8) = (u64)(r + 88); if (wide) a2w(q, -1, (u16 *)(r + 88), nl); else memcpy(r + 88, q, nl);
        *(u16 *)(r + 16) = (u16)type; *(u16 *)(r + 18) = type == 1 ? 4 : 16; *(u32 *)(r + 20) = 1 | (wide ? 0 : 0); *(u32 *)(r + 24) = 300;
        memcpy(r + 32, type == 1 ? (void *)&a[i].in.sin_addr : (void *)&a[i].in6.sin6_addr, type == 1 ? 4 : 16);
        *out = (u64)r; out = (u64 *)r;
    }
    return 0;
}
F(DnsQuery_W) { return dns_query(c, true); }
F(DnsQuery_A) { return dns_query(c, false); }
F(DnsFree) { if (arg(c, 1) && U32(1) != 1) { free(P(void, 0)); return 0; } for (u64 p = arg(c, 0), n; p; p = n) { n = *(u64 *)p; free((void *)p); } return 0; }
F(DnsNameCompare_W) { char a[1100], b[1100]; w2a(P(u16, 0), -1, a, sizeof a); w2a(P(u16, 1), -1, b, sizeof b); return !strcasecmp(a, b); }
F(DnsFlushResolverCache) {
    pthread_mutex_lock(&dns_cache_mu);
    dns_generation++;
    memset(dns_entries,0,sizeof dns_entries);
    pthread_mutex_unlock(&dns_cache_mu);
    return 1;
}

// ======== HTTP dùng chung cho winhttp và wininet ========
// HTTP/1.1, mỗi yêu cầu một kết nối. https đi qua TLS của nt_them_mang2_tls.c, mặc định từ chối mọi chứng chỉ không kiểm được.
// Mã lỗi 12002..12157 của hai DLL trùng nhau, trừ lỗi TLS.
enum { E_TIMEOUT = 12002, E_BAD_URL = 12005, E_BAD_SCHEME = 12006, E_NO_NAME = 12007, E_BAD_OPTION = 12009, E_CANCELLED = 12017, E_WRONG_TYPE = 12018, E_WRONG_STATE = 12019, E_NO_CONNECT = 12029, E_CONN_LOST = 12030, E_NO_HEADER = 12150, E_BAD_REPLY = 12152, E_REDIRECT = 12156, E_SECURE = 12157, E_AUTODETECT = 12180 };
enum { K_SESSION = 1, K_CONNECT, K_REQUEST, K_SOCKET };
enum { B_NONE, B_LENGTH, B_CHUNKED, B_CLOSE };
typedef struct Cookie { struct Cookie *next; char *domain, *name, *value; } Cookie;
typedef struct Job { struct Job *next; int kind; u64 buf; u32 n, type; u8 *copy; } Job;
typedef struct Inet {
    Obj o;
    int kind; bool win, async;               // win: wininet
    struct Inet *up;
    u64 handle, ctx, cb; u32 cb_mask;
    pthread_mutex_t mu; pthread_cond_t cv; Job *jobs[2]; bool worker[2]; // hàng 1 dành cho lượt nhận của WebSocket, để nhận chờ lâu không giữ chân lượt gửi
    u32 resolve_ms, connect_ms, send_ms, recv_ms, response_ms;
    i64 response_deadline; // Only active inside WinHTTP response header parsing.
    char *agent, *auth; Cookie *cookies;     // phiên
    char *host; u16 port;                    // kết nối
    char *method, *path, *headers; bool secure, no_redirect, no_cookies; int hops; // yêu cầu
    u8 *body; size_t nbody;
    _Atomic int fd; _Atomic bool closed;
    char *head; int status, mode; i64 left; bool first_chunk;
    u8 buf[16384]; int at, end; u32 avail; bool eof, sent;
    pthread_mutex_t tmu; Tls *tls; u32 ignore, fail, protocols; X509 *peer[10]; int npeer; int tls_ver, tls_suite; // fail: lỗi chứng chỉ của lần bắt tay cuối
    char *proxy, *bypass; bool upgrade; u64 ws_left; u32 ws_mask, ws_at; u8 ws_op, ws_key[4]; bool ws_fin, ws_masked, ws_text, ws_closed, ws_sent_close; u16 ws_status; u8 ws_reason[124]; u32 ws_reason_n; bool ws_mid; char ws_accept[32];
} Inet;

static void set_str(char **p, const char *s) { char *n = s ? strdup(s) : NULL; free(*p); *p = n; }
static void inet_drop(Inet *h) { int fd = atomic_exchange(&h->fd, -1); if (fd >= 0) close(fd); if (h->tls) { tls_free(h->tls); h->tls = NULL; } }
static void inet_destroy(Obj *o) {
    Inet *h = (Inet *)o;
    inet_drop(h);
    for (Cookie *k; (k = h->cookies);) { h->cookies = k->next; free(k->domain); free(k->name); free(k->value); free(k); }
    for (int q = 0; q < 2; q++) for (Job *j; (j = h->jobs[q]);) { h->jobs[q] = j->next; free(j); }
    for (int i = 0; i < h->npeer; i++) x509_free(h->peer[i]);
    free(h->proxy); free(h->bypass); pthread_mutex_destroy(&h->tmu);
    free(h->agent); free(h->auth); free(h->host); free(h->method); free(h->path); free(h->headers); free(h->body); free(h->head);
    pthread_mutex_destroy(&h->mu); pthread_cond_destroy(&h->cv);
    if (h->up) obj_put(&h->up->o);
    free(h);
}
static Inet *inet_new(int kind, Inet *up, bool win) {
    Inet *h = calloc(1, sizeof *h);
    obj_init(&h->o, OBJ_OTHER, inet_destroy); pthread_mutex_init(&h->mu, NULL); pthread_mutex_init(&h->tmu, NULL); pthread_cond_init(&h->cv, NULL);
    h->kind = kind; h->win = win; h->fd = -1; h->resolve_ms = win ? 0 : ~0u; h->response_ms = 90000; h->connect_ms = 60000; h->send_ms = h->recv_ms = 30000;
    if (up) { obj_ref(&up->o); h->up = up; h->ctx = up->ctx; h->cb = up->cb; h->cb_mask = up->cb_mask; h->async = up->async; h->resolve_ms = up->resolve_ms; h->connect_ms = up->connect_ms; h->send_ms = up->send_ms; h->recv_ms = up->recv_ms; h->response_ms = up->response_ms; h->ignore = up->ignore; h->protocols = up->protocols; }
    return h;
}
static u64 inet_publish(Inet *h) { u64 v = handle_new(&h->o); if (!v) obj_put(&h->o); else h->handle = v; return v; }
static Inet *inet_get(Cpu *c, u64 v, int kind) {
    Obj *o = handle_get(v, OBJ_OTHER);
    if (!o || o->destroy != inet_destroy) { obj_put(o); set_err(c, ERR_HANDLE); return NULL; }
    if (kind && ((Inet *)o)->kind != kind) { obj_put(o); set_err(c, E_WRONG_TYPE); return NULL; }
    return (Inet *)o;
}
static Inet *session_of(Inet *h) { while (h->up) h = h->up; return h; }
static pthread_mutex_t jar_mu = PTHREAD_MUTEX_INITIALIZER; static Cookie *jar; // wininet: cả tiến trình chung một hũ cookie; winhttp: mỗi phiên một hũ
#define JAR(h, s) (*((h)->win ? &jar : &(s)->cookies))
#define JAR_MU(h, s) ((h)->win ? &jar_mu : &(s)->mu)

static u32 http_wait(Inet *h, short ev, u32 ms) {
    int fd = atomic_load(&h->fd); struct pollfd p = { fd, ev, 0 };
    if (fd < 0 || atomic_load(&h->closed)) return E_CANCELLED;
    i64 until = limit(ms == ~0u ? 0 : ms); int r;
    if (ev == POLLIN && h->response_deadline && (until < 0 || h->response_deadline < until))
        until = h->response_deadline;
    while ((r = poll(&p, 1, left_ms(until))) < 0 && errno == EINTR) { }
    return atomic_load(&h->closed) ? E_CANCELLED : !r ? E_TIMEOUT : r < 0 || (p.revents & POLLNVAL) ? E_CONN_LOST : 0;
}
static u32 raw_write(Inet *h, const void *p, size_t n) {
    for (const u8 *b = p; n;) {
        ssize_t r = send(h->fd, b, n, MSG_NOSIGNAL | MSG_DONTWAIT);
        if (r > 0) { b += r; n -= (size_t)r; continue; }
        if (errno == EINTR) continue;
        if (errno != EAGAIN) return E_CONN_LOST;
        u32 e = http_wait(h, POLLOUT, h->send_ms); if (e) return e;
    }
    return 0;
}
static u32 tls_flush(Inet *h) { // đẩy hàng gửi của TLS ra mạng; khoá giữ thứ tự bản ghi khi hai luồng cùng ghi
    pthread_mutex_lock(&h->tmu); Bytes *o = tls_out(h->tls); u32 e = o->n > o->at ? raw_write(h, o->p + o->at, o->n - o->at) : 0; bytes_eat(o, o->n - o->at); pthread_mutex_unlock(&h->tmu); return e;
}
static u32 http_write(Inet *h, const void *p, size_t n) {
    if (!h->tls) return raw_write(h, p, n);
    for (const u8 *b = p; n;) { size_t k = n < 65536 ? n : 65536; pthread_mutex_lock(&h->tmu); bool ok = tls_write(h->tls, b, k); pthread_mutex_unlock(&h->tmu); if (!ok) return E_CONN_LOST; u32 e = tls_flush(h); if (e) return e; b += k; n -= k; }
    return 0;
}
// Một lượt đọc thô nuôi TLS. 0: có thêm byte
static u32 tls_pull(Inet *h, u32 ms) {
    u8 b[16384 + 512]; for (;;) {
        if (h->response_deadline && !left_ms(h->response_deadline)) return E_TIMEOUT;
        ssize_t r = recv(h->fd, b, sizeof b, MSG_DONTWAIT); if (r == 0) return E_CONN_LOST;
        if (r > 0) { pthread_mutex_lock(&h->tmu); bool ok = tls_feed(h->tls, b, (size_t)r); pthread_mutex_unlock(&h->tmu); u32 e = tls_flush(h); return ok ? e : E_SECURE; }
        if (errno == EINTR) continue;
        if (errno != EAGAIN) return E_CONN_LOST;
        u32 e = http_wait(h, POLLIN, ms); if (e) return e;
    }
}
static u32 tls_begin(Inet *h) {
    int v = h->protocols ? (h->protocols & 0x800 ? TLS_12 : 0) | (h->protocols & 0x2000 ? TLS_13 : 0) : TLS_12 | TLS_13; h->fail = 0;
    if (!v || !(h->tls = tls_new(h->host, v, h->ignore, (const char *const[]){ "http/1.1", NULL }))) return E_SECURE; // chương trình chỉ cho TLS 1.0, 1.1: engine không nói các bản đã bị rút đó
    tls_start(h->tls); u32 e = tls_flush(h);
    while (!e && !tls_ready(h->tls)) { e = tls_pull(h, h->recv_ms); if (!e && tls_ended(h->tls)) e = E_SECURE; }
    h->fail = tls_cert_error(h->tls) & ~h->ignore & ~VE_PARTIAL; int n; X509 **k = tls_chain(h->tls, &n); for (int i = 0; i < h->npeer; i++) x509_free(h->peer[i]); h->npeer = n; for (int i = 0; i < n; i++) h->peer[i] = x509_ref(k[i]);
    h->tls_ver = tls_version(h->tls); h->tls_suite = tls_suite(h->tls); if (e) log_api("tls %s: %s", h->host, tls_error(h->tls) ? tls_error(h->tls) : "đứt giữa chừng"); return e;
}
static u32 http_more(Inet *h) { // nạp thêm vào vùng đệm. end == at sau khi trả 0: đầu kia đã đóng
    if (h->at == h->end) h->at = h->end = 0;
    else if (h->end == sizeof h->buf) { memmove(h->buf, h->buf + h->at, (size_t)(h->end - h->at)); h->end -= h->at; h->at = 0; }
    if (h->end == sizeof h->buf) return E_BAD_REPLY;
    if (h->tls) for (;;) {
        pthread_mutex_lock(&h->tmu); Bytes *b = tls_plain(h->tls); size_t n = b->n - b->at, room = sizeof h->buf - (size_t)h->end; if (n > room) n = room; if (n) { memcpy(h->buf + h->end, b->p + b->at, n); bytes_eat(b, n); h->end += (int)n; } bool over = tls_ended(h->tls); pthread_mutex_unlock(&h->tmu);
        if (n) return 0;
        if (over) return E_CONN_LOST;
        u32 e = tls_pull(h, h->recv_ms); if (e) return e;
    }
    for (;;) {
        if (h->response_deadline && !left_ms(h->response_deadline)) return E_TIMEOUT;
        ssize_t r = recv(h->fd, h->buf + h->end, sizeof h->buf - (size_t)h->end, MSG_DONTWAIT);
        if (r >= 0) { h->end += (int)r; h->eof = !r; return r ? 0 : E_CONN_LOST; }
        if (errno == EINTR) continue;
        if (errno != EAGAIN) return E_CONN_LOST;
        u32 e = http_wait(h, POLLIN, h->recv_ms); if (e) return e;
    }
}
static u32 http_line(Inet *h, char *out, size_t cap) { // một dòng, bỏ CRLF
    for (;;) {
        u8 *s = h->buf + h->at, *nl = memchr(s, '\n', (size_t)(h->end - h->at));
        if (nl) { size_t n = (size_t)(nl - s); h->at += (int)n + 1; if (n && s[n - 1] == '\r') n--; if (n >= cap) n = cap - 1; memcpy(out, s, n); out[n] = 0; return 0; }
        u32 e = http_more(h); if (e) return e;
    }
}

// Dòng thứ index mang tên name trong khối đầu. Trả về con trỏ tới giá trị và độ dài
static const char *head_find(const char *head, const char *name, u32 index, size_t *len) {
    size_t n = strlen(name);
    for (const char *p = head; p && *p;) {
        const char *e = strstr(p, "\r\n"); if (!e) e = p + strlen(p);
        if (!strncasecmp(p, name, n) && p[n] == ':' && !index--) { p += n + 1; while (*p == ' ' || *p == '\t') p++; while (e > p && (e[-1] == ' ' || e[-1] == '\t')) e--; *len = (size_t)(e - p); return p; }
        p = *e ? e + 2 : e;
    }
    return NULL;
}
static void add_headers(char **all, const char *more, bool replace) { // mỗi dòng "Tên: trị"
    while (more && *more) {
        size_t n = strcspn(more, "\r\n"); const char *colon = memchr(more, ':', n);
        if (colon) {
            char name[128]; size_t nl = (size_t)(colon - more), vl; if (nl > 127) nl = 127;
            memcpy(name, more, nl); name[nl] = 0;
            for (const char *v; replace && *all && (v = head_find(*all, name, 0, &vl));) { // bỏ dòng cũ
                char *b = (char *)v; while (b > *all && b[-1] != '\n') b--;
                char *e = strstr(b, "\r\n"); e = e ? e + 2 : b + strlen(b); memmove(b, e, strlen(e) + 1);
            }
            size_t old = *all ? strlen(*all) : 0; *all = realloc(*all, old + n + 3); memcpy(*all + old, more, n); memcpy(*all + old + n, "\r\n", 3);
        }
        more += n; more += strspn(more, "\r\n");
    }
}
static bool domain_match(const char *host, const char *domain) {
    size_t h = strlen(host), d = strlen(domain);
    return h >= d && !strcasecmp(host + h - d, domain) && (h == d || host[h - d - 1] == '.');
}
static void keep_cookies(Inet *h, const char *head) {
    Inet *s = session_of(h); size_t n; const char *v;
    for (u32 i = 0; (v = head_find(head, "Set-Cookie", i, &n)); i++) {
        char line[4096]; if (n >= sizeof line) continue;
        memcpy(line, v, n); line[n] = 0;
        char *save, *pair = strtok_r(line, ";", &save), *eq = pair ? strchr(pair, '=') : NULL, *domain = h->host; bool gone = false;
        if (!eq) continue;
        *eq++ = 0;
        for (char *a; (a = strtok_r(NULL, ";", &save));) { while (*a == ' ') a++; if (!strncasecmp(a, "domain=", 7) && domain_match(h->host, a[7] == '.' ? a + 8 : a + 7)) domain = a[7] == '.' ? a + 8 : a + 7; else if (!strncasecmp(a, "max-age=", 8)) gone = atoi(a + 8) <= 0; }
        pthread_mutex_lock(JAR_MU(h, s));
        for (Cookie **p = &JAR(h, s); *p;) { Cookie *k = *p; if (strcmp(k->name, pair) || strcasecmp(k->domain, domain)) { p = &k->next; continue; } *p = k->next; free(k->domain); free(k->name); free(k->value); free(k); }
        if (!gone) { Cookie *k = malloc(sizeof *k); *k = (Cookie){ JAR(h, s), strdup(domain), strdup(pair), strdup(eq) }; JAR(h, s) = k; }
        pthread_mutex_unlock(JAR_MU(h, s));
    }
}

static bool proxy_for(Inet *h, char *host, size_t cap, u16 *port) { // "tên:cổng", "http=tên:cổng;https=tên:cổng"; danh sách bỏ qua có dấu * và <local>
    const char *p = h->proxy, *skip = h->bypass; for (Inet *u = h->up; !p && u; u = u->up) p = u->proxy, skip = u->bypass;
    if (!p || !*p) return false;
    char t[512], *save, one[300] = ""; snprintf(t, sizeof t, "%s", skip ? skip : "");
    for (char *k = strtok_r(t, "; ", &save); k; k = strtok_r(NULL, "; ", &save)) if (!strcasecmp(k, "<local>") ? !strchr(h->host, '.') : !fnmatch(k, h->host, FNM_CASEFOLD)) return false;
    snprintf(t, sizeof t, "%s", p); const char *want = h->secure ? "https=" : "http=";
    for (char *k = strtok_r(t, "; ", &save); k; k = strtok_r(NULL, "; ", &save)) { char *eq = strchr(k, '='); if (!eq) { if (!*one) snprintf(one, sizeof one, "%s", k); } else if (!strncasecmp(k, want, strlen(want))) snprintf(one, sizeof one, "%s", eq + 1); }
    if (!*one) return false;
    char *q = strstr(one, "://"); q = q ? q + 3 : one; char *colon = strrchr(q, ':'); *port = 80; if (colon) { *port = (u16)atoi(colon + 1); *colon = 0; } snprintf(host, cap, "%s", q); return *host && *port;
}
static u32 http_line(Inet *h, char *out, size_t cap);
static u32 http_open(Inet *h) { // nối tới máy chủ của yêu cầu, hoặc tới proxy
    Addr a[16]; u32 n, e; char via[256]; u16 vport = 0; bool px = proxy_for(h, via, sizeof via, &vport);
    inet_drop(h); h->at = h->end = 0;
    if (resolve(px ? via : h->host, 0, 0, a, 16, &n, NULL, 0)) return E_NO_NAME;
    e = E_NO_CONNECT;
    for (u32 i = 0; i < n && !atomic_load(&h->closed); i++) {
        a[i].in.sin_port = htons(px ? vport : h->port);
        if (net_check(&a[i])) continue;
        int fd = socket(a[i].sa.sa_family, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0), one = 1, bad = 0;
        if (fd < 0) continue;
        setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
        atomic_store(&h->fd, fd);
        bool up = !connect(fd, &a[i].sa, a[i].sa.sa_family == AF_INET6 ? 28 : 16);
        if (!up && errno == EINPROGRESS && !(e = http_wait(h, POLLOUT, h->connect_ms))) {
            if (!read_socket_error(fd, &bad) && !bad) up = true;
            else e = E_NO_CONNECT;
        }
        if (up) {
            if (px && h->secure) { // đường hầm: proxy chỉ thấy tên máy chủ
                char line[1024]; int st = 0; size_t k = (size_t)snprintf(line, sizeof line, "CONNECT %s:%d HTTP/1.1\r\nHost: %s:%d\r\n\r\n", h->host, h->port, h->host, h->port); if ((e = raw_write(h, line, k)) || (e = http_line(h, line, sizeof line))) return e;
                sscanf(line, "HTTP/%*s %d", &st); while (!(e = http_line(h, line, sizeof line)) && *line) { } if (e) return e; if (st / 100 != 2) return E_NO_CONNECT; h->at = h->end = 0;
            }
            if (!h->secure) return 0;
            i64 tls_start_ns = now_ns();
            u32 result = tls_begin(h);
            net_stage(NULL, "winhttp_tls", (int)result, (now_ns()-tls_start_ns)/1000000);
            return result;
        }
        inet_drop(h);
    }
    return atomic_load(&h->closed) ? E_CANCELLED : e;
}
static u32 http_send(Inet *h, u64 total) { // dòng yêu cầu, các dòng đầu, rồi phần thân đang có
    u32 e = http_open(h); size_t n; Inet *s = session_of(h);
    if (e) return e;
    char *out = NULL; size_t cap = 0; FILE *f = open_memstream(&out, &cap);
    char via[256]; u16 vp; if (!h->secure && proxy_for(h, via, sizeof via, &vp)) fprintf(f, "%s http://%s:%d%s HTTP/1.1\r\n", h->method, h->host, h->port, h->path); else fprintf(f, "%s %s HTTP/1.1\r\n", h->method, h->path);
    if (!head_find(h->headers, "Host", 0, &n)) { bool six = strchr(h->host, ':'); if (h->port == (h->secure ? 443 : 80)) fprintf(f, six ? "Host: [%s]\r\n" : "Host: %s\r\n", h->host); else fprintf(f, six ? "Host: [%s]:%d\r\n" : "Host: %s:%d\r\n", h->host, h->port); }
    if (s->agent && *s->agent && !head_find(h->headers, "User-Agent", 0, &n)) fprintf(f, "User-Agent: %s\r\n", s->agent);
    if (h->upgrade) { static const char b64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/"; u8 k[18] = { 0 }; char o[25]; m_random(k, 16); for (int i = 0, j = 0; i < 18; i += 3, j += 4) { u32 v = (u32)k[i] << 16 | (u32)k[i + 1] << 8 | k[i + 2]; o[j] = b64[v >> 18]; o[j + 1] = b64[v >> 12 & 63]; o[j + 2] = b64[v >> 6 & 63]; o[j + 3] = b64[v & 63]; } o[22] = o[23] = '='; o[24] = 0; fprintf(f, "Connection: Upgrade\r\nUpgrade: websocket\r\nSec-WebSocket-Version: 13\r\nSec-WebSocket-Key: %s\r\n", o); snprintf(h->ws_accept, sizeof h->ws_accept, "%s", o); }
    else if (!head_find(h->headers, "Connection", 0, &n)) fputs("Connection: Keep-Alive\r\n", f);
    if (!head_find(h->headers, "Content-Length", 0, &n) && !head_find(h->headers, "Transfer-Encoding", 0, &n) && (total || !strcasecmp(h->method, "POST") || !strcasecmp(h->method, "PUT"))) fprintf(f, "Content-Length: %llu\r\n", (unsigned long long)total);
    if (h->auth && !head_find(h->headers, "Authorization", 0, &n)) fprintf(f, "Authorization: %s\r\n", h->auth);
    if (!h->no_cookies && !head_find(h->headers, "Cookie", 0, &n)) {
        bool any = false; pthread_mutex_lock(JAR_MU(h, s));
        for (Cookie *k = JAR(h, s); k; k = k->next) if (domain_match(h->host, k->domain)) { fprintf(f, "%s%s=%s", any ? "; " : "Cookie: ", k->name, k->value); any = true; }
        pthread_mutex_unlock(JAR_MU(h, s)); if (any) fputs("\r\n", f);
    }
    if (h->headers) fputs(h->headers, f);
    fputs("\r\n", f); fclose(f);
    log_api("http %s:%d", h->host, h->port);
    e = http_write(h, out, cap); free(out);
    if (!e && h->nbody) e = http_write(h, h->body, h->nbody);
    return e;
}
u64 cert_context_chain(X509 *const *x, int n); // nt_them_mang2_cert.c: CERT_CONTEXT mới, chương trình trả bằng CertFreeCertificateContext
static char *text_arg(u64 p, i64 n, bool wide);

typedef struct { int scheme; char host[256], user[128], pass[128]; u16 port; const char *path; } Url; // scheme: 1 http, 2 https, 3 ftp, 0 lạ
static bool parse_url(const char *u, Url *o) {
    const char *p = strstr(u, "://"); memset(o, 0, sizeof *o);
    if (!p) return false;
    size_t n = (size_t)(p - u); o->scheme = n == 4 && !strncasecmp(u, "http", 4) ? 1 : n == 5 && !strncasecmp(u, "https", 5) ? 2 : n == 3 && !strncasecmp(u, "ftp", 3) ? 3 : 0; o->port = o->scheme == 2 ? 443 : o->scheme == 3 ? 21 : 80;
    p += 3; size_t all = strcspn(p, "/?#"); const char *at = memrchr(p, '@', all), *host = at ? at + 1 : p, *end = p + all, *colon;
    if (at) { colon = memchr(p, ':', (size_t)(at - p)); snprintf(o->user, sizeof o->user, "%.*s", (int)((colon ? colon : at) - p), p); if (colon) snprintf(o->pass, sizeof o->pass, "%.*s", (int)(at - colon - 1), colon + 1); }
    if (*host == '[') { const char *b = memchr(host, ']', (size_t)(end - host)); if (!b) return false; snprintf(o->host, sizeof o->host, "%.*s", (int)(b - host - 1), host + 1); colon = b[1] == ':' ? b + 1 : NULL; }
    else { colon = memchr(host, ':', (size_t)(end - host)); snprintf(o->host, sizeof o->host, "%.*s", (int)((colon ? colon : end) - host), host); }
    if (colon && colon + 1 < end) { long v = strtol(colon + 1, NULL, 10); if (v <= 0 || v > 65535) return false; o->port = (u16)v; }
    o->path = end;
    return o->host[0] != 0;
}
static void begin_response(Inet *h) {
    h->response_deadline = !h->win && h->response_ms && h->response_ms != ~0u
                         ? deadline_ms(h->response_ms) : 0;
}
static u32 receive_headers(Inet *h) {
    char line[8192]; size_t n; const char *v;
    for (;;) {
        char *head = NULL; size_t cap = 0; u32 e = http_line(h, line, sizeof line); int major, minor, at = 0;
        if (e) return e == E_CONN_LOST && h->eof && !h->win ? E_BAD_REPLY : e; // đóng êm mà chưa trả lời gì
        if (sscanf(line, "HTTP/%d.%d %d%n", &major, &minor, &h->status, &at) != 3) return E_BAD_REPLY;
        FILE *f = open_memstream(&head, &cap); fprintf(f, "%s\r\n", line);
        while (!(e = http_line(h, line, sizeof line)) && *line) fprintf(f, "%s\r\n", line);
        fclose(f);
        if (e) { free(head); return e; }
        if (h->status / 100 == 1 && h->status != 101) { free(head); continue; } // 100 Continue
        free(h->head); h->head = head;
        h->left = 0; h->first_chunk = true;
        if (!strcasecmp(h->method, "HEAD") || h->status == 204 || h->status == 304) h->mode = B_NONE;
        else if ((v = head_find(head, "Transfer-Encoding", 0, &n)) && n >= 7 && !strncasecmp(v + n - 7, "chunked", 7)) h->mode = B_CHUNKED;
        else if ((v = head_find(head, "Content-Length", 0, &n))) { h->mode = B_LENGTH; h->left = strtoll(v, NULL, 10); }
        else h->mode = B_CLOSE;
        if (!h->no_cookies) keep_cookies(h, head);
        int st = h->status;
        if (h->no_redirect || (st != 301 && st != 302 && st != 303 && st != 307 && st != 308) || !(v = head_find(head, "Location", 0, &n)) || n >= sizeof line) return 0;
        if (++h->hops > 10) return E_REDIRECT;
        memcpy(line, v, n); line[n] = 0; Url u; char *hash = strchr(line, '#'); if (hash) *hash = 0;
        if (parse_url(line, &u)) { if (!u.scheme || u.scheme == 3 || (h->secure && u.scheme == 1 && !h->win)) return 0; bool away = strcasecmp(h->host, u.host) != 0; h->secure = u.scheme == 2; set_str(&h->host, u.host); h->port = u.port; char *p = NULL; if (asprintf(&p, "%s%s", *u.path == '/' ? "" : "/", u.path) < 0) return ERR_MEMORY; free(h->path); h->path = p; if (away) set_str(&h->auth, NULL); }
        else if (*line == '/' && line[1] != '/') set_str(&h->path, line);
        else { char *q = strchr(h->path, '?'); if (q) *q = 0; char *cut = strrchr(h->path, '/'), *p = NULL; if (asprintf(&p, "%.*s%s", cut ? (int)(cut - h->path) + 1 : 0, h->path, line) < 0) return ERR_MEMORY; free(h->path); h->path = p; }
        if (st == 303 || ((st == 301 || st == 302) && !strcasecmp(h->method, "POST"))) { if (strcasecmp(h->method, "HEAD")) set_str(&h->method, "GET"); free(h->body); h->body = NULL; h->nbody = 0; }
        h->response_deadline = 0;
        if ((e = http_send(h, h->nbody))) return e;
        begin_response(h);
    }
}
static u32 http_receive(Inet *h) {
    // A stream of partial lines and 100 Continue must not renew the total budget.
    begin_response(h);
    u32 e = receive_headers(h);
    h->response_deadline = 0; // body, chunk trailers and WebSocket use their own timeouts
    return e;
}
static u32 http_avail(Inet *h, u32 *out) { // có sẵn bao nhiêu byte thân; 0 là hết
    *out = 0;
    if (h->mode == B_NONE) return 0;
    if (h->mode == B_CHUNKED && !h->left) {
        char line[256]; u32 e;
        if (!h->first_chunk && (e = http_line(h, line, sizeof line))) return e; // CRLF sau mỗi khúc
        if ((e = http_line(h, line, sizeof line))) return e;
        h->first_chunk = false; h->left = strtoll(line, NULL, 16);
        if (h->left <= 0) { h->left = 0; h->mode = B_NONE; while (!http_line(h, line, sizeof line) && *line) { } return 0; }
    }
    if (h->mode == B_LENGTH && h->left <= 0) { h->mode = B_NONE; return 0; }
    if (h->at == h->end) { u32 e = http_more(h); if (e) { if (h->mode == B_CLOSE && e == E_CONN_LOST) { h->mode = B_NONE; return 0; } return e; } }
    i64 k = h->end - h->at; if (h->mode != B_CLOSE && k > h->left) k = h->left;
    *out = (u32)k;
    return 0;
}
static u32 http_read(Inet *h, void *p, u32 n, u32 *got, bool fill) {
    *got = 0;
    while (*got < n) {
        u32 k, e = http_avail(h, &k); if (e) return *got ? 0 : e;
        if (!k) break;
        if (k > n - *got) k = n - *got;
        memcpy((u8 *)p + *got, h->buf + h->at, k); h->at += (int)k; *got += k; if (h->mode != B_CLOSE) h->left -= k;
        if (!fill) break;
    }
    return 0;
}

// Trả lời WinHttpQueryHeaders và HttpQueryInfo: chữ, số hoặc SYSTEMTIME
static const char *const info_name[] = { "Mime-Version", "Content-Type", "Content-Transfer-Encoding", "Content-Id", "Content-Description", "Content-Length", "Content-Language", "Allow", "Public", "Date", "Expires", "Last-Modified", "Message-Id", "Uri", "Derived-From", "Cost", "Link", "Pragma", 0, 0, 0, 0, 0,
    "Connection", "Accept", "Accept-Charset", "Accept-Encoding", "Accept-Language", "Authorization", "Content-Encoding", "Forwarded", "From", "If-Modified-Since", "Location", "Orig-Uri", "Referer", "Retry-After", "Server", "Title", "User-Agent", "WWW-Authenticate", "Proxy-Authenticate", "Accept-Ranges", "Set-Cookie", "Cookie", 0, "Refresh",
    "Content-Disposition", "Age", "Cache-Control", "Content-Base", "Content-Location", "Content-MD5", "Content-Range", "ETag", "Host", "If-Match", "If-None-Match", "If-Range", "If-Unmodified-Since", "Max-Forwards", "Proxy-Authorization", "Range", "Transfer-Encoding", "Upgrade", "Vary", "Via", "Warning", "Expect" };
static u64 query_info(Cpu *c, Inet *h, u32 level, const char *custom, void *out, u32 *len, u32 *index, bool wide) {
    u32 k = level & 0xffff, i = index ? *index : 0; const char *head = level & 0x80000000 ? h->headers : h->head, *v = NULL, *name = NULL; size_t n = 0; char num[16]; char *raw = NULL;
    if (!head) return fail0(c, level & 0x80000000 ? E_NO_HEADER : E_WRONG_STATE);
    if (!len) return fail0(c, ERR_PARAM);
    if (k == 18) v = head, n = strcspn(head, " ");
    else if (k == 19) { n = (size_t)snprintf(num, sizeof num, "%d", h->status); v = num; }
    else if (k == 20) { v = head + strcspn(head, " "); v += strspn(v, " "); v += strcspn(v, " \r"); v += *v == ' '; n = strcspn(v, "\r"); }
    else if (k == 21) { size_t hl = strlen(head); raw = malloc(hl + 2); char *w = raw; for (const char *p = head; *p; p++) if (*p == '\r' && p[1] == '\n') *w++ = 0, p++; else *w++ = *p; *w++ = 0; v = raw; n = (size_t)(w - raw); } // mỗi dòng kết bằng số 0
    else if (k == 22) { size_t hl = strlen(head); raw = malloc(hl + 3); memcpy(raw, head, hl); memcpy(raw + hl, "\r\n", 3); v = raw; n = hl + 2; }
    else if (k == 45) v = h->method, n = strlen(v);
    else { name = k == 0xffff ? custom : k < sizeof info_name / sizeof *info_name ? info_name[k] : NULL; if (name) v = head_find(head, name, i, &n); }
    if (!v) return fail0(c, E_NO_HEADER);
    if (index && name) *index = i + 1;
    u64 ok = 1;
    if (level & 0x20000000) { char *end; unsigned long long x = strtoull(v, &end, 10); if (end == v) ok = fail0(c, E_NO_HEADER); else if (*len < 4 || !out) ok = fail0(c, ERR_BUFFER); else *(u32 *)out = (u32)x; *len = 4; }
    else if (level & 0x40000000) {
        struct tm t = { 0 }; char s[64]; snprintf(s, sizeof s, "%.*s", (int)(n < 63 ? n : 63), v);
        if (!strptime(s, "%a, %d %b %Y %H:%M:%S", &t)) ok = fail0(c, E_NO_HEADER);
        else if (*len < 16 || !out) ok = fail0(c, ERR_BUFFER);
        else memcpy(out, (u16[8]){ (u16)(t.tm_year + 1900), (u16)(t.tm_mon + 1), (u16)t.tm_wday, (u16)t.tm_mday, (u16)t.tm_hour, (u16)t.tm_min, (u16)t.tm_sec, 0 }, 16);
        *len = 16;
    } else {
        u32 unit = wide ? 2 : 1, need = (u32)n * unit;
        if (!out || *len < need + unit) { *len = need + unit; ok = fail0(c, ERR_BUFFER); }
        else { if (wide) for (size_t j = 0; j < n; j++) ((u16 *)out)[j] = (u8)v[j]; else memcpy(out, v, n); memset((u8 *)out + need, 0, unit); *len = need; }
    }
    free(raw);
    return ok;
}
static char *text_arg(u64 p, i64 n, bool wide) { // bản sao UTF-8; n < 0: tới số 0
    if (!p) return NULL;
    if (!wide) return n < 0 ? strdup((const char *)p) : strndup((const char *)p, (size_t)n);
    size_t need = w2a((const u16 *)p, n, NULL, 0) + 1; char *s = malloc(need); w2a((const u16 *)p, n, s, need); return s;
}
static void basic_auth(Inet *h, const char *user, const char *pass) {
    static const char b64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    char *in = NULL; int n = asprintf(&in, "%s:%s", user ? user : "", pass ? pass : ""); if (n < 0) return;
    char *out = malloc((size_t)n * 4 / 3 + 16), *w = out + sprintf(out, "Basic ");
    for (int i = 0; i < n; i += 3) { u32 v = (u32)(u8)in[i] << 16 | (i + 1 < n ? (u32)(u8)in[i + 1] << 8 : 0) | (i + 2 < n ? (u8)in[i + 2] : 0); *w++ = b64[v >> 18]; *w++ = b64[v >> 12 & 63]; *w++ = i + 1 < n ? b64[v >> 6 & 63] : '='; *w++ = i + 2 < n ? b64[v & 63] : '='; }
    *w = 0; free(in); free(h->auth); h->auth = out;
}
// URL_COMPONENTS: mỗi phần là {con trỏ, độ dài}. Con trỏ NULL mà độ dài khác 0 thì trỏ thẳng vào chuỗi gốc
static u64 crack(Cpu *c, u64 url, u32 len, u8 *o, bool wide, bool win) {
    char *s = text_arg(url, len ? (i64)len : -1, wide); Url u; u32 unit = wide ? 2 : 1;
    if (!s || !o) { free(s); return fail0(c, ERR_PARAM); }
    if (!parse_url(s, &u) || (!win && !u.scheme)) { bool has = strstr(s, "://"), known = u.scheme; free(s); return fail0(c, has ? known && !win ? E_BAD_URL : E_BAD_SCHEME : win ? E_BAD_URL : E_BAD_SCHEME); }
    if (!win && u.scheme == 3) u.port = u.port == 21 && !memmem(s, strlen(s), ":21", 3) ? 0 : u.port; // WinHTTP nhận ftp:// nhưng không biết cổng của nó
    const char *p = strstr(s, "://") + 3, *end = p + strcspn(p, "/?#"), *at = memrchr(p, '@', (size_t)(end - p)), *extra = end + strcspn(end, "?#"), *host = at ? at + 1 : p; size_t hn = strlen(u.host); if (*host == '[') { if (win) host++; else hn += 2; } // WinHTTP giữ ngoặc vuông của IPv6
    const char *colon = at ? memchr(p, ':', (size_t)(at - p)) : NULL; size_t ul = at ? (size_t)((colon ? colon : at) - p) : 0;
    struct { int off; const char *from; size_t n; } part[6] = { { 8, s, (size_t)(p - 3 - s) }, { 24, host, hn }, { 40, at ? p : NULL, ul }, { 56, colon ? colon + 1 : NULL, colon ? (size_t)(at - colon - 1) : 0 }, { 72, end, (size_t)(extra - end) }, { 88, extra, strlen(extra) } };
    if (win ? *(u64 *)(o + 88) == 0 && *(u32 *)(o + 96) == 0 : false) part[4].n += part[5].n; // không ai nhận phần ?...: gộp vào đường dẫn
    u64 ok = 1;
    for (int k = 0; k < 6; k++) {
        u64 *ptr = (u64 *)(o + part[k].off); u32 *cap = (u32 *)(o + part[k].off + 8); size_t n = part[k].n;
        if (!*ptr && !*cap) continue;
        if (*ptr) { if (*cap <= n) { *cap = (u32)n + 1; ok = fail0(c, ERR_BUFFER); continue; } if (wide) { a2w(part[k].from ? part[k].from : "", (i64)n, (u16 *)*ptr, *cap); ((u16 *)*ptr)[n] = 0; } else { if (n) memcpy((void *)*ptr, part[k].from, n); ((char *)*ptr)[n] = 0; } }
        else *ptr = part[k].from ? url + (u64)(part[k].from - s) * unit : 0; // chỉ đúng với URL ASCII, như chuẩn đòi
        *cap = (u32)n;
    }
    static const i8 win_scheme[] = { -1, 3, 4, 1 };
    *(i32 *)(o + 20) = win ? win_scheme[u.scheme] : u.scheme; *(u16 *)(o + 36) = u.port;
    free(s);
    return ok;
}

// ---- winhttp ----
static u32 for_winhttp(u32 e) { return e == E_SECURE ? 12175 : e; }
static u32 for_wininet(Inet *h, u32 e) { return e != E_SECURE || !h->fail ? e : h->fail & VE_DATE ? 12037 : h->fail & VE_UNTRUSTED ? 12045 : h->fail & VE_NAME ? 12038 : h->fail & VE_USAGE ? 12157 : 12169; } // DATE_INVALID, INVALID_CA, CN_INVALID, CHANNEL_ERROR, INVALID_CERT // ERROR_WINHTTP_SECURE_FAILURE
enum { CB_CLOSING = 0x800, CB_HEADERS = 0x20000, CB_DATA = 0x40000, CB_READ = 0x80000, CB_WRITE = 0x100000, CB_ERROR = 0x200000, CB_SENT = 0x400000, CB_SECURE = 0x10000, CB_WSCLOSE = 0x2000000, CB_WSDOWN = 0x4000000 };
enum { J_SEND = 1, J_RECEIVE, J_AVAIL, J_READ, J_WRITE, J_WSSEND, J_WSRECV, J_WSCLOSE, J_WSDOWN };
static void notify(Inet *h, u32 status, u64 info, u32 len) {
    u32 r32[3]; if (wow_on && status == CB_ERROR && len >= 16) { const u64 *r = (const u64 *)info; r32[0] = (u32)r[0]; r32[1] = (u32)r[1]; r32[2] = len >= 24 ? (u32)r[2] : 0; info = (u64)r32; len = len >= 24 ? 12 : 8; } // WINHTTP_ASYNC_RESULT bản 32 bit
    if (h->cb && h->cb_mask & status) guest_call(&self->cpu, h->cb, 5, (u64[]){ h->handle, h->ctx, status, info, len }); }
static void secure_failed(Inet *h) { u32 f = h->fail, v = (f & VE_UNTRUSTED ? 8 : 0) | (f & VE_NAME ? 0x10 : 0) | (f & VE_DATE ? 0x20 : 0) | (f & VE_USAGE ? 0x40 : 0) | (f & VE_BAD ? 4 : 0); if (!v) v = 0x80000000u; notify(h, CB_SECURE, (u64)&v, 4); }
// ---- WebSocket (RFC 6455) ----
static u32 ws_frame(Inet *h, u8 op, const u8 *p, u32 n) { // khách luôn che dữ liệu bằng khoá ngẫu nhiên
    u8 *b = malloc(n + 14ull), k[4]; if (!b) return ERR_MEMORY;
    u32 at = 2; b[0] = op; if (n < 126) b[1] = (u8)(0x80 | n); else if (n < 65536) { b[1] = 0xfe; b[2] = (u8)(n >> 8); b[3] = (u8)n; at = 4; } else { b[1] = 0xff; memset(b + 2, 0, 4); for (int i = 0; i < 4; i++) b[6 + i] = (u8)(n >> (24 - 8 * i)); at = 10; }
    m_random(k, 4); memcpy(b + at, k, 4); at += 4; for (u32 i = 0; i < n; i++) b[at + i] = p[i] ^ k[i & 3];
    u32 e = http_write(h, b, at + (size_t)n); free(b); return e;
}
static u32 ws_get(Inet *h, u8 *o, u32 n) { while (n) { if (h->at == h->end) { u32 e = http_more(h); if (e) return e; } u32 k = (u32)(h->end - h->at); if (k > n) k = n; memcpy(o, h->buf + h->at, k); h->at += (int)k; o += k; n -= k; } return 0; }
static u32 ws_receive(Inet *h, u8 *out, u32 cap, u32 *got, u32 *type) { // loại: 0 nhị phân trọn, 1 nhị phân còn tiếp, 2 chữ trọn, 3 chữ còn tiếp, 4 đóng
    *got = 0; if (h->ws_closed) return 4317; // ERROR_INVALID_OPERATION: đã nhận khung đóng rồi
    for (;;) {
        if (!h->ws_mid) {
            u8 b[8]; u32 e = ws_get(h, b, 2); if (e) return e;
            u8 op = b[0] & 15; h->ws_fin = b[0] >> 7; h->ws_left = b[1] & 127; if (b[1] & 0x80 || b[0] & 0x70) return E_BAD_REPLY; // máy chủ không được che, không có phần mở rộng nào được thoả thuận
            if (h->ws_left == 126) { if ((e = ws_get(h, b, 2))) return e; h->ws_left = (u32)b[0] << 8 | b[1]; } else if (h->ws_left == 127) { if ((e = ws_get(h, b, 8))) return e; h->ws_left = 0; for (int i = 0; i < 8; i++) h->ws_left = h->ws_left << 8 | b[i]; }
            if (op >= 8) {
                u8 c[125]; if (h->ws_left > 125 || !h->ws_fin) return E_BAD_REPLY;
                u32 n = (u32)h->ws_left; if ((e = ws_get(h, c, n))) return e;
                if (op == 9) { if ((e = ws_frame(h, 0x8a, c, n))) return e; }
                else if (op == 8) { h->ws_closed = true; h->ws_status = n >= 2 ? (u16)(c[0] << 8 | c[1]) : 1005; h->ws_reason_n = n > 2 ? n - 2 : 0; memcpy(h->ws_reason, c + 2, h->ws_reason_n); if (!h->ws_sent_close) { h->ws_sent_close = true; ws_frame(h, 0x88, c, n >= 2 ? 2 : 0); } *type = 4; return 0; }
                continue;
            }
            if (op == 1 || op == 2) h->ws_text = op == 1; else if (op) return E_BAD_REPLY;
            h->ws_mid = true;
        }
        u32 n = h->ws_left < cap ? (u32)h->ws_left : cap; if (h->at == h->end && n) { u32 e = http_more(h); if (e) return e; } if (n > (u32)(h->end - h->at)) n = (u32)(h->end - h->at);
        memcpy(out, h->buf + h->at, n); h->at += (int)n; h->ws_left -= n; *got = n; if (!h->ws_left) h->ws_mid = false;
        if (!n && !h->ws_fin && !h->ws_left) continue;
        *type = (h->ws_text ? 2 : 0) | (h->ws_left || !h->ws_fin ? 1 : 0); return 0;
    }
}
static u32 ws_job(Inet *h, Job *j, u32 *out) {
    u8 c[125]; u32 e, t = 0;
    switch (j->kind) {
    case J_WSSEND: { *out = j->n; bool text = j->type & 2, part = j->type & 1; u8 op = (u8)((h->ws_mask ? 0 : text ? 1 : 2) | (part ? 0 : 0x80)); h->ws_mask = part; return ws_frame(h, op, (u8 *)j->buf, j->n); } // ws_mask: đang giữa một thông điệp gửi dở
    case J_WSRECV: e = ws_receive(h, (u8 *)j->buf, j->n, out, &t); j->type = t; return e;
    default: // đóng: (mã, lý do). Close chờ khung đóng của bên kia, Shutdown thì không
        c[0] = (u8)(j->type >> 8); c[1] = (u8)j->type; if (j->n) memcpy(c + 2, j->copy, j->n);
        e = h->ws_sent_close ? 0 : ws_frame(h, 0x88, c, j->type ? j->n + 2 : 0); h->ws_sent_close = true;
        if (j->kind == J_WSCLOSE) while (!e && !h->ws_closed) { u8 drop[4096]; u32 g; e = ws_receive(h, drop, sizeof drop, &g, &t); }
        return e;
    }
}
static u32 run_job(Inet *h, Job *j, u32 *out) {
    switch (j->kind) {
    case J_SEND: return http_send(h, j->buf);
    case J_RECEIVE: h->hops = 0; return http_receive(h);
    case J_AVAIL: return http_avail(h, out);
    case J_READ: return http_read(h, (void *)j->buf, j->n, out, false);
    case J_WSSEND: case J_WSRECV: case J_WSCLOSE: case J_WSDOWN: return ws_job(h, j, out);
    default: *out = j->n; return http_write(h, (void *)j->buf, j->n);
    }
}
typedef struct { Inet *h; int q; } Work;
static void http_worker(void *p) { // chế độ bất đồng bộ: mỗi yêu cầu một luồng gọi lại, để gọi lại không lồng nhau mãi trên một ngăn xếp
    Work w = *(Work *)p; Inet *h = w.h; free(p);
    for (;;) {
        pthread_mutex_lock(&h->mu);
        while (!h->jobs[w.q] && !atomic_load(&h->closed)) pthread_cond_wait(&h->cv, &h->mu);
        Job *j = h->jobs[w.q]; if (j) h->jobs[w.q] = j->next;
        pthread_mutex_unlock(&h->mu);
        if (!j) break;
        u32 n = 0, e = for_winhttp(run_job(h, j, &n));
        if (atomic_load(&h->closed)) { free(j->copy); free(j); break; }
        static const u32 done[] = { 0, CB_SENT, CB_HEADERS, CB_DATA, CB_READ, CB_WRITE };
        if (e == 12175) secure_failed(h);
        if (e && j->kind >= J_WSSEND) { u64 r[3] = { 0, e, (u64)(j->kind - J_WSSEND) }; notify(h, CB_ERROR, (u64)r, 24); } // WINHTTP_WEB_SOCKET_ASYNC_RESULT: kết quả rồi loại việc
        else if (e) { u64 r[2] = { (u64)(j->kind == J_SEND ? 5 : j->kind == J_RECEIVE ? 1 : j->kind == J_AVAIL ? 2 : j->kind == J_READ ? 3 : 4), e }; notify(h, CB_ERROR, (u64)r, 16); }
        else if (j->kind == J_WSSEND || j->kind == J_WSRECV) { u32 st[2] = { n, j->type }; notify(h, j->kind == J_WSSEND ? CB_WRITE : CB_READ, (u64)st, 8); } // WINHTTP_WEB_SOCKET_STATUS
        else if (j->kind == J_WSCLOSE || j->kind == J_WSDOWN) notify(h, j->kind == J_WSCLOSE ? CB_WSCLOSE : CB_WSDOWN, 0, 0);
        else if (j->kind == J_AVAIL || j->kind == J_WRITE) notify(h, done[j->kind], (u64)&n, 4);
        else if (j->kind == J_READ) notify(h, CB_READ, j->buf, n);
        else notify(h, done[j->kind], 0, 0);
        free(j->copy); free(j);
    }
    if (!w.q || !h->worker[0]) notify(h, CB_CLOSING, (u64)&h->handle, 8);
    obj_put(&h->o);
}
static u64 http_queue(Cpu *c, Inet *h, Job j, u32 *out, u32 *type) { // dùng luôn lượt giữ h của người gọi
    u32 got = 0;
    if (h->async && h->cb) {
        int q = j.kind == J_WSRECV; Job *k = malloc(sizeof *k), **p; *k = j; bool start = false;
        pthread_mutex_lock(&h->mu); for (p = &h->jobs[q]; *p; p = &(*p)->next) { } *p = k; if (!h->worker[q]) h->worker[q] = start = true; pthread_cond_broadcast(&h->cv); pthread_mutex_unlock(&h->mu);
        if (start) { obj_ref(&h->o); Work *w = malloc(sizeof *w); *w = (Work){ h, q }; thread_start_host(http_worker, w); }
        obj_put(&h->o);
        return 1;
    }
    u32 e = for_winhttp(run_job(h, &j, &got)); if (e == 12175) secure_failed(h);
    if (out) *out = got;
    if (type) *type = j.type;
    free(j.copy); obj_put(&h->o);
    return e ? fail0(c, e) : 1;
}
static u64 http_job(Cpu *c, Inet *h, int kind, u64 buf, u32 n, u32 *out) { return http_queue(c, h, (Job){ .kind = kind, .buf = buf, .n = n }, out, NULL); }
static u32 inet_options(Inet *h, u32 k, const void *p, u32 n, bool wide) { // phần chung của hai DLL: 0 là xong, ~0 là không biết mục này
    u32 v = p && n >= 4 ? *(const u32 *)p : 0;
    if (k == 31) { if (h->kind != K_REQUEST) return E_WRONG_TYPE; h->ignore = (v & 0x100 ? VE_UNTRUSTED | VE_PARTIAL : 0) | (v & 0x200 ? VE_USAGE : 0) | (v & 0x1000 ? VE_NAME : 0) | (v & 0x2000 ? VE_DATE : 0); return 0; } // chương trình tự nói bỏ qua lỗi nào thì chỉ lỗi đó
    if (k == 84 && !h->win) { h->protocols = v; return 0; }
    if (k == 38) { const u64 *q = p; if (n < 24) return ERR_BUFFER; free(h->proxy); free(h->bypass); u32 kind = *(const u32 *)q; h->proxy = kind == 3 ? text_arg(q[1], -1, wide) : strdup(""); h->bypass = kind == 3 ? text_arg(q[2], -1, wide) : NULL; return 0; } // {kiểu, proxy, bỏ qua}
    if (k == 114 && !h->win) { if (h->kind != K_REQUEST) return E_WRONG_TYPE; h->upgrade = true; return 0; }
    return ~0u;
}
F(WinHttpOpen) { Inet *h = inet_new(K_SESSION, NULL, false); h->agent = text_arg(arg(c, 0), -1, true); h->async = U32(4) & 0x10000000; if (U32(1) == 3) { h->proxy = text_arg(arg(c, 2), -1, true); h->bypass = text_arg(arg(c, 3), -1, true); } h->connect_ms = 60000; h->send_ms = h->recv_ms = 30000; set_err(c, 0); return inet_publish(h); }
F(WinHttpConnect) {
    Inet *s = inet_get(c, arg(c, 0), K_SESSION); if (!s) return 0;
    if (!arg(c, 1)) { obj_put(&s->o); return fail0(c, ERR_PARAM); }
    Inet *h = inet_new(K_CONNECT, s, false); h->host = text_arg(arg(c, 1), -1, true); h->port = (u16)arg(c, 2); size_t n = strlen(h->host);
    if (n > 2 && *h->host == '[') { memmove(h->host, h->host + 1, n - 2); h->host[n - 2] = 0; }
    obj_put(&s->o);
    return inet_publish(h);
}
static Inet *request_new(Inet *up, char *method, char *path, bool secure) { // nhận luôn method và path đã cấp phát
    Inet *r = inet_new(K_REQUEST, up, up->win); r->method = method && *method ? method : (free(method), strdup("GET")); r->host = strdup(up->host); r->secure = secure; r->port = up->port ? up->port : secure ? 443 : 80; set_str(&r->auth, up->auth);
    if (path && *path == '/') r->path = path; else { char *p = NULL; if (asprintf(&p, "/%s", path ? path : "") < 0) p = strdup("/"); free(path); r->path = p; }
    return r;
}
F(WinHttpOpenRequest) { // (kết nối, phương thức, đường dẫn, bản, trang gốc, kiểu nhận, cờ)
    Inet *k = inet_get(c, arg(c, 0), K_CONNECT); if (!k) return 0;
    Inet *r = request_new(k, text_arg(arg(c, 1), -1, true), text_arg(arg(c, 2), -1, true), U32(6) & 0x00800000); char *ref = text_arg(arg(c, 4), -1, true), line[2100];
    if (ref) { snprintf(line, sizeof line, "Referer: %s", ref); add_headers(&r->headers, line, true); free(ref); }
    for (const u64 *t = P(u64, 5); t && *t; t++) { char *s = text_arg(*t, -1, true); snprintf(line, sizeof line, "Accept: %s", s); add_headers(&r->headers, line, false); free(s); }
    obj_put(&k->o);
    return inet_publish(r);
}
static u64 add_request_headers(Cpu *c, bool wide) { // (yêu cầu, chữ, độ dài, cờ)
    Inet *r = inet_get(c, arg(c, 0), K_REQUEST); if (!r) return 0;
    char *s = text_arg(arg(c, 1), U32(2) == ~0u ? -1 : (i64)U32(2), wide);
    if (!r->win && s) for (const char *q = s; *q; q += strcspn(q, "\r\n"), q += strspn(q, "\r\n")) if (!memchr(q, ':', strcspn(q, "\r\n"))) { free(s); obj_put(&r->o); return fail0(c, ERR_PARAM); } // dòng không có dấu hai chấm
    add_headers(&r->headers, s, U32(3) & 0x80000000); free(s); obj_put(&r->o);
    return 1;
}
F(WinHttpAddRequestHeaders) { return add_request_headers(c, true); }
static void take_body(Inet *r, const void *p, u32 n) { free(r->body); r->body = NULL; r->nbody = 0; if (p && n) { r->body = malloc(n); memcpy(r->body, p, n); r->nbody = n; } }
F(WinHttpSendRequest) { // (yêu cầu, dòng đầu, độ dài, thân, cỡ, tổng, ngữ cảnh)
    Inet *r = inet_get(c, arg(c, 0), K_REQUEST); if (!r) return 0;
    char *s = text_arg(arg(c, 1), U32(2) == ~0u ? -1 : (i64)U32(2), true); if (s) { add_headers(&r->headers, s, false); free(s); }
    if (arg(c, 6)) r->ctx = arg(c, 6);
    r->sent = true; r->eof = false;
    take_body(r, P(void, 3), U32(4));
    return http_job(c, r, J_SEND, U32(5) > U32(4) ? U32(5) : U32(4), 0, NULL);
}
F(WinHttpWriteData) { Inet *r = inet_get(c, arg(c, 0), K_REQUEST); return r ? http_job(c, r, J_WRITE, arg(c, 1), U32(2), P(u32, 3)) : 0; }
F(WinHttpReceiveResponse) { Inet *r = inet_get(c, arg(c, 0), K_REQUEST); if (r && !r->sent) { obj_put(&r->o); return fail0(c, E_WRONG_STATE); } return r ? http_job(c, r, J_RECEIVE, 0, 0, NULL) : 0; }
F(WinHttpQueryDataAvailable) { Inet *r = inet_get(c, arg(c, 0), K_REQUEST); return r ? http_job(c, r, J_AVAIL, 0, 0, P(u32, 1)) : 0; }
F(WinHttpReadData) { Inet *r = inet_get(c, arg(c, 0), K_REQUEST); return r ? http_job(c, r, J_READ, arg(c, 1), U32(2), P(u32, 3)) : 0; }
F(WinHttpQueryHeaders) { // (yêu cầu, mục, tên, ra, *cỡ, *thứ tự)
    Inet *r = inet_get(c, arg(c, 0), K_REQUEST); if (!r) return 0;
    char *name = text_arg(arg(c, 2), -1, true); u64 v = query_info(c, r, U32(1), name, P(void, 3), P(u32, 4), P(u32, 5), true);
    free(name); obj_put(&r->o);
    return v;
}
static u64 inet_close(Cpu *c) {
    Inet *h = inet_get(c, arg(c, 0), 0); if (!h) return 0;
    atomic_store(&h->closed, true); int fd = atomic_load(&h->fd); if (fd >= 0) shutdown(fd, SHUT_RDWR); // cắt ngang lượt đọc ở luồng khác
    pthread_mutex_lock(&h->mu); bool worker = h->worker[0] || h->worker[1]; pthread_cond_broadcast(&h->cv); pthread_mutex_unlock(&h->mu);
    if (!worker && !h->win) notify(h, CB_CLOSING, (u64)&h->handle, 8);
    handle_close(arg(c, 0)); obj_put(&h->o);
    return 1;
}
F(WinHttpCloseHandle) { return inet_close(c); }
// WinHTTP queries expose both 0 and -1 as INFINITE.
static u32 winhttp_ms(u32 ms) { return ms ? ms : ~0u; }
static void winhttp_receive_timeout(Inet *h, u32 ms) {
    h->recv_ms = winhttp_ms(ms);
    if (h->response_ms < h->recv_ms) h->response_ms = h->recv_ms;
}
F(WinHttpSetTimeouts) {
    Inet *h = inet_get(c, arg(c, 0), 0);
    if (!h) return 0;
    if (h->kind == K_CONNECT) { obj_put(&h->o); return fail0(c, E_WRONG_TYPE); }
    if ((i32)U32(1) < -1 || (i32)U32(2) < -1 || (i32)U32(3) < -1 || (i32)U32(4) < -1) {
        obj_put(&h->o);
        return fail0(c, ERR_PARAM);
    }
    h->resolve_ms = winhttp_ms(U32(1)); h->connect_ms = winhttp_ms(U32(2));
    h->send_ms = winhttp_ms(U32(3)); winhttp_receive_timeout(h, U32(4));
    obj_put(&h->o);
    return 1;
}
F(WinHttpSetStatusCallback) { Inet *h = inet_get(c, arg(c, 0), 0); if (!h) return BAD; u64 old = h->cb; h->cb = arg(c, 1); h->cb_mask = U32(2); obj_put(&h->o); return old; }
// The context value and PCCERT_CONTEXT are pointer sized in the caller's ABI.
static u32 inet_set_context(Inet *h,const void *p,u32 bytes) {
    const u32 n=wow_on?4:8;
    if (!p || bytes<n) return ERR_PARAM;
    u64 value=0;
    memcpy(&value,p,n);
    h->ctx=value;
    return 0;
}
F(WinHttpSetOption) { // (handle, mục, giá trị, cỡ)
    u32 k = U32(1), v = arg(c, 2) && U32(3) >= 4 ? *P(u32, 2) : 0, e = 0;
    if (!arg(c, 0)) return 1;
    Inet *h = inet_get(c, arg(c, 0), 0); if (!h) return 0;
    if ((e = inet_options(h, k, P(void, 2), U32(3), true)) != ~0u) { obj_put(&h->o); return e ? fail0(c, e) : 1; }
    e = 0;
    switch (k) {
    case 2: case 3: case 5: case 6: case 7:
        if (!arg(c, 2) || !U32(3)) e = ERR_PARAM;
        else if (U32(3) != sizeof(u32)) e = ERR_BUFFER;
        else if (h->kind == K_CONNECT) e = E_WRONG_TYPE;
        else if (k == 2) h->resolve_ms = winhttp_ms(v);
        else if (k == 3) h->connect_ms = winhttp_ms(v);
        else if (k == 5) h->send_ms = winhttp_ms(v);
        else if (k == 6) winhttp_receive_timeout(h, v);
        else h->response_ms = winhttp_ms(v);
        break;
    case 41: free(session_of(h)->agent); session_of(h)->agent = text_arg(arg(c, 2), U32(3), true); break;
    case 45: e=inet_set_context(h,P(void,2),U32(3)); break;
    case 63: if (v & 1) h->no_cookies = true; if (v & 2) h->no_redirect = true; break;
    case 88: h->no_redirect = v == 0; break;
    case 118: e = E_BAD_OPTION; break; // không giải nén hộ: chương trình tự lo hoặc đừng xin gzip
    }
    obj_put(&h->o);
    return e ? fail0(c, e) : 1;
}
static u64 query_url(Cpu *c, Inet *h, bool wide) {
    char *s = NULL; u32 *len = P(u32, 3), unit = wide ? 2 : 1; char port[8] = "";
    if (h->port != (h->secure ? 443 : 80)) snprintf(port, sizeof port, ":%d", h->port);
    if (asprintf(&s, "%s://%s%s%s", h->secure ? "https" : "http", h->host, port, h->path ? h->path : "/") < 0) return fail0(c, ERR_MEMORY);
    u32 n = (u32)strlen(s); u64 ok = 1;
    if (!arg(c, 2) || *len < (n + 1) * unit) { *len = (n + 1) * unit; ok = fail0(c, ERR_BUFFER); } else { if (wide) a2w(s, -1, P(u16, 2), n + 1); else strcpy(P(char, 2), s); *len = n * unit; }
    free(s);
    return ok;
}
static u64 query_option(Cpu *c, bool wide) { // (handle, mục, ra, *cỡ)
    u32 k = U32(1), *len = P(u32, 3), v = 0; Inet *h = arg(c, 0) ? inet_get(c, arg(c, 0), 0) : NULL; u64 r = 1;
    if (arg(c, 0) && !h) return 0;
    if (!len) r = fail0(c, ERR_PARAM);
    else if (k == 34 && h && h->host) r = query_url(c, h, wide);
    else if (h && (k == 78 || (k == 105 && h->win)) && h->kind >= K_REQUEST) {
        u32 n=wow_on ? 4 : 8;
        if (!h->npeer) r=fail0(c,E_WRONG_STATE);
        else if (*len<n || !arg(c,2)) { *len=n; r=fail0(c,ERR_BUFFER); }
        else {
            u64 value=cert_context_chain(h->peer,h->npeer);
            if (!value) r=fail0(c,ERR_MEMORY);
            else { memcpy(P(void,2),&value,n); *len=n; }
        }
    }
    else if (h && k == 31) { if (*len < 4 || !arg(c, 2)) r = fail0(c, ERR_BUFFER); else *P(u32, 2) = (h->secure ? 1 : 0) | (h->tls_suite ? 2 : 0) | (h->ignore & VE_UNTRUSTED ? 0x100 : 0) | (h->ignore & VE_USAGE ? 0x200 : 0) | (h->ignore & VE_NAME ? 0x1000 : 0) | (h->ignore & VE_DATE ? 0x2000 : 0); *len = 4; }
    else if (h && k == 36 && h->tls_suite) { if (*len < 4 || !arg(c, 2)) r = fail0(c, ERR_BUFFER); else *P(u32, 2) = h->tls_suite == 0x1301 || h->tls_suite == 0xc02b || h->tls_suite == 0xc02f ? 128 : 256; *len = 4; }
    else if (k == 45 && h) {
        u32 n=wow_on ? 4 : 8;
        if (*len<n || !arg(c,2)) r=fail0(c,ERR_BUFFER);
        else memcpy(P(void,2),&h->ctx,n);
        *len=n;
    }
    else {
        if (h) v = k == 2 ? (h->win ? h->connect_ms : h->resolve_ms) : k == 3 ? h->connect_ms : k == 5 ? h->send_ms : k == 6 ? h->recv_ms : k == 7 ? (h->win ? h->recv_ms : h->response_ms) : k == 9 ? (u32)h->kind : 0;
        if (!arg(c, 2) || *len < 4) r = fail0(c, ERR_BUFFER); else *P(u32, 2) = v;
        *len = 4;
    }
    if (h) obj_put(&h->o);
    return r;
}
F(WinHttpQueryOption) { return query_option(c, true); }
F(WinHttpCrackUrl) { return crack(c, arg(c, 0), U32(1), P(u8, 3), true, false); }
F(WinHttpSetCredentials) { // (yêu cầu, bên, kiểu, tên, mật khẩu, 0): chỉ kiểu cơ bản
    Inet *r = inet_get(c, arg(c, 0), K_REQUEST); if (!r) return 0;
    bool ok = !U32(1) && U32(2) == 1; if (ok) { char *u = text_arg(arg(c, 3), -1, true), *p = text_arg(arg(c, 4), -1, true); basic_auth(r, u, p); free(u); free(p); }
    obj_put(&r->o);
    return ok ? 1 : fail0(c, ERR_PARAM);
}
F(WinHttpGetIEProxyConfigForCurrentUser) { memset(P(void, 0), 0, 32); return 1; } // không proxy, không tự dò
F(WinHttpGetDefaultProxyConfiguration) { memset(P(void, 0), 0, 24); *P(u32, 0) = 1; return 1; } // WINHTTP_ACCESS_TYPE_NO_PROXY
F(WinHttpGetProxyForUrl) { return fail0(c, E_AUTODETECT); }
F(ret_true) { return 1; }
F(http_unsupported) { return fail0(c, ERR_UNSUPPORTED); }

// ---- wininet ----
u32 vigil_net_status(void);
u32 vigil_net_status(void) {
    int level = net_level();
    if (!level) return 0;
    Nic k[16]; int n = nics(k,16);
    u32 mask = 0;
    for (int i=0;i<n;i++) if (!(k[i].flags & IFF_LOOPBACK))
        for (int j=0;j<k[i].n;j++) {
            Addr *a=&k[i].addr[j];
            if (a->sa.sa_family == AF_INET6) {
                bool local=IN6_IS_ADDR_LINKLOCAL(&a->in6.sin6_addr);
                mask |= level==2 && !local ? 0x400 : 0x200;
            } else mask |= level==2 && (ntohl(a->in.sin_addr.s_addr)>>16)!=0xa9fe ? 0x40 : 0x20;
        }
    return mask;
}
static bool online(void) { if (net_level() != 2) return false; Nic k[16]; int n = nics(k, 16); for (int i = 0; i < n; i++) if (!(k[i].flags & IFF_LOOPBACK) && k[i].n) return true; return false; }
static u64 inet_open(Cpu *c, bool wide) { Inet *h = inet_new(K_SESSION, NULL, true); h->agent = text_arg(arg(c, 0), -1, wide); if (U32(1) == 3) { h->proxy = text_arg(arg(c, 2), -1, wide); h->bypass = text_arg(arg(c, 3), -1, wide); } set_err(c, 0); return inet_publish(h); }
F(InternetOpenA) { return inet_open(c, false); }
F(InternetOpenW) { return inet_open(c, true); }
static u64 inet_connect(Cpu *c, bool wide) { // (phiên, máy chủ, cổng, tên, mật khẩu, dịch vụ, cờ, ngữ cảnh)
    Inet *s = inet_get(c, arg(c, 0), K_SESSION); if (!s) return 0;
    if (U32(5) != 3 || !arg(c, 1)) { obj_put(&s->o); return fail0(c, arg(c, 1) ? E_BAD_SCHEME : ERR_PARAM); } // chỉ HTTP
    Inet *h = inet_new(K_CONNECT, s, true); h->host = text_arg(arg(c, 1), -1, wide); h->port = (u16)arg(c, 2); h->ctx = arg(c, 7);
    if (arg(c, 3)) { char *u = text_arg(arg(c, 3), -1, wide), *p = text_arg(arg(c, 4), -1, wide); if (*u) basic_auth(h, u, p); free(u); free(p); }
    obj_put(&s->o);
    return inet_publish(h);
}
F(InternetConnectA) { return inet_connect(c, false); }
F(InternetConnectW) { return inet_connect(c, true); }
static u64 http_open_request(Cpu *c, bool wide) { // (kết nối, phương thức, đường dẫn, bản, trang gốc, kiểu nhận, cờ, ngữ cảnh)
    Inet *k = inet_get(c, arg(c, 0), K_CONNECT); if (!k) return 0;
    u32 fl = U32(6); Inet *r = request_new(k, text_arg(arg(c, 1), -1, wide), text_arg(arg(c, 2), -1, wide), fl & 0x00800000); char *ref = text_arg(arg(c, 4), -1, wide), line[2100];
    r->no_redirect = fl & 0x00200000; r->no_cookies = fl & 0x00080000; r->ctx = arg(c, 7); r->ignore |= (fl & 0x1000 ? VE_NAME : 0) | (fl & 0x2000 ? VE_DATE : 0);
    if (ref && *ref) { snprintf(line, sizeof line, "Referer: %s", ref); add_headers(&r->headers, line, true); }
    free(ref);
    for (const u64 *t = P(u64, 5); t && *t; t++) { char *s = text_arg(*t, -1, wide); snprintf(line, sizeof line, "Accept: %s", s); add_headers(&r->headers, line, false); free(s); }
    obj_put(&k->o);
    return inet_publish(r);
}
F(HttpOpenRequestA) { return http_open_request(c, false); }
F(HttpOpenRequestW) { return http_open_request(c, true); }
F(HttpAddRequestHeadersA) { return add_request_headers(c, false); }
F(HttpAddRequestHeadersW) { return add_request_headers(c, true); }
static u32 full_request(Inet *r) { r->hops = 0; u32 e = http_send(r, r->nbody); return e ? e : http_receive(r); }
static u64 http_send_request(Cpu *c, bool wide) { // (yêu cầu, dòng đầu, độ dài, thân, cỡ)
    Inet *r = inet_get(c, arg(c, 0), K_REQUEST); if (!r) return 0;
    char *s = text_arg(arg(c, 1), U32(2) == ~0u ? -1 : (i64)U32(2), wide); if (s) { add_headers(&r->headers, s, true); free(s); }
    take_body(r, P(void, 3), U32(4)); u32 e = for_wininet(r, full_request(r)); obj_put(&r->o);
    return e ? fail0(c, e) : 1;
}
F(HttpSendRequestA) { return http_send_request(c, false); }
F(HttpSendRequestW) { return http_send_request(c, true); }
static u64 http_send_ex(Cpu *c, bool wide) { // INTERNET_BUFFERS {cỡ, next, dòng đầu, dài, tổng, vùng, cỡ vùng, tổng thân}
    Inet *r = inet_get(c, arg(c, 0), K_REQUEST); const u8 *b = P(u8, 1); if (!r) return 0;
    u64 total = 0; if (b) { char *s = text_arg(*(u64 *)(b + 16), *(u32 *)(b + 24) == ~0u ? -1 : (i64)*(u32 *)(b + 24), wide); if (s) { add_headers(&r->headers, s, true); free(s); } take_body(r, *(void **)(b + 32), *(u32 *)(b + 40)); total = *(u32 *)(b + 44); }
    u32 e = for_wininet(r, http_send(r, total > r->nbody ? total : r->nbody)); obj_put(&r->o);
    return e ? fail0(c, e) : 1;
}
F(HttpSendRequestExA) { return http_send_ex(c, false); }
F(HttpSendRequestExW) { return http_send_ex(c, true); }
F(HttpEndRequestA) { Inet *r = inet_get(c, arg(c, 0), K_REQUEST); if (!r) return 0; r->hops = 0; u32 e = http_receive(r); obj_put(&r->o); return e ? fail0(c, e) : 1; }
F(InternetWriteFile) { Inet *r = inet_get(c, arg(c, 0), K_REQUEST); if (!r) return 0; u32 e = http_write(r, P(void, 1), U32(2)); if (arg(c, 3)) *P(u32, 3) = e ? 0 : U32(2); obj_put(&r->o); return e ? fail0(c, e) : 1; }
F(InternetReadFile) { Inet *r = inet_get(c, arg(c, 0), K_REQUEST); if (!r) return 0; u32 e = r->head ? http_read(r, P(void, 1), U32(2), P(u32, 3), true) : E_WRONG_STATE; obj_put(&r->o); return e ? fail0(c, e) : 1; }
static u64 read_file_ex(Cpu *c) { u8 *b = P(u8, 1); Inet *r = inet_get(c, arg(c, 0), K_REQUEST); if (!r) return 0; u32 n = 0, e = r->head ? http_read(r, *(void **)(b + 32), *(u32 *)(b + 40), &n, false) : E_WRONG_STATE; *(u32 *)(b + 40) = n; obj_put(&r->o); return e ? fail0(c, e) : 1; }
F(InternetReadFileExA) { return read_file_ex(c); }
F(InternetQueryDataAvailable) { Inet *r = inet_get(c, arg(c, 0), K_REQUEST); if (!r) return 0; u32 n = 0, e = r->head ? http_avail(r, &n) : E_WRONG_STATE; if (arg(c, 1)) *P(u32, 1) = n; obj_put(&r->o); return e ? fail0(c, e) : 1; }
static u64 inet_open_url(Cpu *c, bool wide) { // (phiên, url, dòng đầu, độ dài, cờ, ngữ cảnh)
    Inet *s = inet_get(c, arg(c, 0), K_SESSION); if (!s) return 0;
    char *u = text_arg(arg(c, 1), -1, wide); Url p; u32 e = !u || !parse_url(u, &p) ? E_BAD_URL : p.scheme != 1 && p.scheme != 2 ? E_BAD_SCHEME : 0; u64 h = 0;
    if (!e) {
        Inet *k = inet_new(K_CONNECT, s, true); k->host = strdup(p.host); k->port = p.port; if (p.user[0]) basic_auth(k, p.user, p.pass);
        char *path = strdup(*p.path ? p.path : "/"), *hash = strchr(path, '#'); if (hash) *hash = 0;
        Inet *r = request_new(k, NULL, path, p.scheme == 2); obj_put(&k->o); r->no_redirect = U32(4) & 0x00200000; r->no_cookies = U32(4) & 0x00080000; r->ctx = arg(c, 5);
        char *x = text_arg(arg(c, 2), U32(3) == ~0u ? -1 : (i64)U32(3), wide); add_headers(&r->headers, x, true); free(x);
        if ((e = for_wininet(r, full_request(r)))) obj_put(&r->o); else h = inet_publish(r);
    }
    free(u); obj_put(&s->o);
    return e ? fail0(c, e) : h;
}
F(InternetOpenUrlA) { return inet_open_url(c, false); }
F(InternetOpenUrlW) { return inet_open_url(c, true); }
static u64 http_query_info(Cpu *c, bool wide) { // (yêu cầu, mục, ra, *cỡ, *thứ tự): tên riêng nằm sẵn trong vùng ra
    Inet *r = inet_get(c, arg(c, 0), K_REQUEST); if (!r) return 0;
    char *name = (U32(1) & 0xffff) == 0xffff ? text_arg(arg(c, 2), -1, wide) : NULL; u64 v = query_info(c, r, U32(1), name, P(void, 2), P(u32, 3), P(u32, 4), wide);
    free(name); obj_put(&r->o);
    return v;
}
F(HttpQueryInfoA) { return http_query_info(c, false); }
F(HttpQueryInfoW) { return http_query_info(c, true); }
F(InternetCloseHandle) { return inet_close(c); }
F(InternetSetOptionA) {
    Inet *h = arg(c, 0) ? inet_get(c, arg(c, 0), 0) : NULL; u32 k = U32(1), v = arg(c, 2) && U32(3) >= 4 ? *P(u32, 2) : 0; if (!h) return !arg(c, 0);
    u32 e = inet_options(h, k, P(void, 2), U32(3), false); if (e != ~0u) { obj_put(&h->o); return e ? fail0(c, e) : 1; }
    if (k == 2) h->connect_ms = v; else if (k == 5) h->send_ms = v; else if (k == 6) h->recv_ms = v;
    else if (k == 45) {
        e=inet_set_context(h,P(void,2),U32(3));
        if(e) { obj_put(&h->o); return fail0(c,e); }
    }
    obj_put(&h->o);
    return 1;
}
F(InternetQueryOptionA) { return query_option(c, false); }
F(InternetQueryOptionW) { return query_option(c, true); }
F(InternetSetStatusCallback) { Inet *h = inet_get(c, arg(c, 0), 0); if (!h) return BAD; u64 old = h->cb; h->cb = arg(c, 1); obj_put(&h->o); return old; }
F(InternetCrackUrlA) { return crack(c, arg(c, 0), U32(1), P(u8, 3), false, true); }
F(InternetCrackUrlW) { return crack(c, arg(c, 0), U32(1), P(u8, 3), true, true); }
static u64 canonicalize(Cpu *c, bool wide) { // (url, ra, *cỡ, cờ): chỉ mã hóa khoảng trắng
    char *s = text_arg(arg(c, 0), -1, wide); u32 *len = P(u32, 2); if (!s || !len) { free(s); return fail0(c, ERR_PARAM); }
    char *o = malloc(strlen(s) * 3 + 1), *w = o; for (char *p = s; *p; p++) if (*p == ' ' && !(U32(3) & 0x20000000)) w += sprintf(w, "%%20"); else *w++ = *p;
    *w = 0; u32 n = (u32)(w - o); u64 ok = 1;
    if (!arg(c, 1) || *len <= n) { *len = n + 1; ok = fail0(c, ERR_BUFFER); } else { if (wide) a2w(o, -1, P(u16, 1), n + 1); else strcpy(P(char, 1), o); *len = n; }
    free(s); free(o);
    return ok;
}
F(InternetCanonicalizeUrlA) { return canonicalize(c, false); }
F(InternetCanonicalizeUrlW) { return canonicalize(c, true); }
static u64 connected_state(Cpu *c) { bool on = online(); if (arg(c, 0)) *P(u32, 0) = on ? 0x12 : 0x10; return on ? 1 : fail0(c, 2250); } // mạng LAN
F(InternetGetConnectedState) { return connected_state(c); }
F(InternetGetConnectedStateExA) { if (arg(c, 1) && U32(2)) snprintf(P(char, 1), U32(2), "%s", "LAN Connection"); return connected_state(c); }
F(InternetGetConnectedStateExW) { if (arg(c, 1) && U32(2)) a2w("LAN Connection", -1, P(u16, 1), U32(2)); return connected_state(c); }
F(InternetAttemptConnect) { return online() ? 0 : 2250; }
F(InternetCheckConnectionA) { return online() ? 1 : fail0(c, 2250); }
F(InternetGetLastResponseInfoA) { if (arg(c, 0)) *P(u32, 0) = 0; if (arg(c, 2)) *P(u32, 2) = 0; return 1; }
F(no_cache_entry) { return fail0(c, 2); }  // bộ đệm trên đĩa: chưa làm, coi như trống
F(no_more_items) { return fail0(c, 259); }

// ---- WebSocket của winhttp: các hàm trả thẳng mã lỗi ----
F(WinHttpWebSocketCompleteUpgrade) {
    Inet *r = inet_get(c, arg(c, 0), K_REQUEST); size_t n; const char *v; if (!r) return 0;
    char in[96]; u8 d[20]; char want[32]; static const char b64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/"; snprintf(in, sizeof in, "%s258EAFA5-E914-47DA-95CA-C5AB0DC85B11", r->ws_accept); mh_once(MH_SHA1, in, strlen(in), d);
    for (int i = 0, j = 0; i < 20; i += 3, j += 4) { u32 x = (u32)d[i] << 16 | (u32)(i + 1 < 20 ? d[i + 1] : 0) << 8 | (i + 2 < 20 ? d[i + 2] : 0); want[j] = b64[x >> 18]; want[j + 1] = b64[x >> 12 & 63]; want[j + 2] = b64[x >> 6 & 63]; want[j + 3] = i + 2 < 20 ? b64[x & 63] : '='; } want[28] = 0;
    if (r->status != 101 || !r->upgrade || !(v = head_find(r->head, "Sec-WebSocket-Accept", 0, &n)) || n != 28 || memcmp(v, want, 28)) { obj_put(&r->o); return fail0(c, r->status == 101 ? E_BAD_REPLY : E_WRONG_STATE); }
    Inet *w = inet_new(K_SOCKET, r, false); w->host = strdup(r->host); w->port = r->port; w->secure = r->secure; if (arg(c, 1)) w->ctx = arg(c, 1); w->recv_ms = 0; // máy chủ im bao lâu cũng được
    w->tls = r->tls; r->tls = NULL; atomic_store(&w->fd, atomic_exchange(&r->fd, -1)); memcpy(w->buf, r->buf, sizeof w->buf); w->at = r->at; w->end = r->end; r->at = r->end = 0; w->tls_suite = r->tls_suite; w->tls_ver = r->tls_ver; w->npeer = r->npeer; for (int i = 0; i < r->npeer; i++) w->peer[i] = x509_ref(r->peer[i]);
    obj_put(&r->o); return inet_publish(w);
}
static u32 ws_call(Cpu *c, Job j, u32 *out, u32 *type) { Inet *h = inet_get(c, arg(c, 0), K_SOCKET); if (!h) { free(j.copy); return get_err(c); } return http_queue(c, h, j, out, type) ? 0 : get_err(c); }
F(WinHttpWebSocketSend) { if (U32(1) > 3 || (U32(3) && !arg(c, 2))) return ERR_PARAM; return ws_call(c, (Job){ .kind = J_WSSEND, .buf = arg(c, 2), .n = U32(3), .type = U32(1) }, NULL, NULL); }
F(WinHttpWebSocketReceive) { if (!arg(c, 1) || !U32(2)) return ERR_PARAM; return ws_call(c, (Job){ .kind = J_WSRECV, .buf = arg(c, 1), .n = U32(2) }, P(u32, 3), P(u32, 4)); }
static u32 ws_end(Cpu *c, int kind) { u32 n = U32(3); if (n > 123 || (n && !arg(c, 2))) return ERR_PARAM; u8 *k = malloc(n + 1); if (n) memcpy(k, P(void, 2), n); return ws_call(c, (Job){ .kind = kind, .n = n, .type = U32(1) & 0xffff, .copy = k }, NULL, NULL); }
F(WinHttpWebSocketClose) { return ws_end(c, J_WSCLOSE); }
F(WinHttpWebSocketShutdown) { return ws_end(c, J_WSDOWN); }
F(WinHttpWebSocketQueryCloseStatus) { Inet *h = inet_get(c, arg(c, 0), K_SOCKET); u32 e = 0; if (!h) return get_err(c); if (!h->ws_closed) e = 4317; else { if (arg(c, 1)) *P(u16, 1) = h->ws_status; if (arg(c, 4)) *P(u32, 4) = h->ws_reason_n; if (U32(3) < h->ws_reason_n) e = ERR_BUFFER; else if (h->ws_reason_n) memcpy(P(void, 2), h->ws_reason, h->ws_reason_n); } obj_put(&h->o); return e; }

// ---- ghép URL và cookie ----
static u64 create_url(Cpu *c, bool wide, bool win) { // (URL_COMPONENTS, cờ, ra, *cỡ)
    const u8 *o = P(u8, 0); u32 *len = P(u32, 3); if (!o || !len || *(const u32 *)o < 104) return fail0(c, ERR_PARAM);
    static const int off[6] = { 8, 24, 40, 56, 72, 88 }; char *t[6]; for (int i = 0; i < 6; i++) { u64 p = *(const u64 *)(o + off[i]); u32 n = *(const u32 *)(o + off[i] + 8); t[i] = p ? text_arg(p, n ? (i64)n : -1, wide) : NULL; }
    i32 k = *(const i32 *)(o + 20); u16 port = *(const u16 *)(o + 36); const char *sch = t[0] && *t[0] ? t[0] : win ? (k == 1 ? "ftp" : k == 4 ? "https" : k == 5 ? "file" : "http") : k == 2 ? "https" : "http"; u16 def = !strcasecmp(sch, "https") ? 443 : !strcasecmp(sch, "ftp") ? 21 : 80;
    char *out = NULL; size_t cap = 0; FILE *f = open_memstream(&out, &cap); bool six = t[1] && strchr(t[1], ':') && *t[1] != '['; fprintf(f, "%s://", sch); if (t[2]) { fputs(t[2], f); if (t[3]) fprintf(f, ":%s", t[3]); fputc('@', f); } fprintf(f, six ? "[%s]" : "%s", t[1] ? t[1] : ""); if (port && port != def) fprintf(f, ":%d", port);
    for (int i = 4; i < 6; i++) if (t[i]) { if (i == 4 && *t[i] && *t[i] != '/') fputc('/', f); for (const u8 *p = (u8 *)t[i]; *p; p++) if (U32(1) & 0x80000000 && (*p <= ' ' || *p > 126 || strchr("\"<>\\^`{|}", *p))) fprintf(f, "%%%02X", *p); else fputc(*p, f); } fclose(f); // ICU_ESCAPE
    for (int i = 0; i < 6; i++) free(t[i]);
    u32 n = (u32)a2w(out, -1, NULL, 0), need = wide ? n : (u32)strlen(out); u64 ok = 1; bool badpw = !*(const u64 *)(o + 40) && *(const u64 *)(o + 56); // có mật khẩu mà không có tên
    if (badpw) ok = fail0(c, ERR_PARAM); else if (!arg(c, 2) || *len <= need) { *len = need + 1; ok = fail0(c, ERR_BUFFER); } else { if (wide) a2w(out, -1, P(u16, 2), *len); else strcpy(P(char, 2), out); *len = need; } free(out); return ok;
}
F(WinHttpCreateUrl) { return create_url(c, true, false); } F(InternetCreateUrlA) { return create_url(c, false, true); } F(InternetCreateUrlW) { return create_url(c, true, true); }
static u64 set_cookie(Cpu *c, bool wide) { // (url, tên hoặc NULL, dữ liệu)
    char *u = text_arg(arg(c, 0), -1, wide), *n = text_arg(arg(c, 1), -1, wide), *d = text_arg(arg(c, 2), -1, wide), *line = NULL; Url p; u64 ok = 1;
    if (!u || !d || !parse_url(u, &p)) ok = fail0(c, ERR_PARAM); else if (asprintf(&line, "Set-Cookie: %s%s%s\r\n", n ? n : "", n ? "=" : "", d) > 0) { Inet *h = inet_new(K_REQUEST, NULL, true); h->host = strdup(p.host); keep_cookies(h, line); obj_put(&h->o); }
    free(u); free(n); free(d); free(line); return ok;
}
F(InternetSetCookieA) { return set_cookie(c, false); } F(InternetSetCookieW) { return set_cookie(c, true); }
static u64 get_cookie(Cpu *c, bool wide) { // (url, tên hoặc NULL, ra, *cỡ)
    char *u = text_arg(arg(c, 0), -1, wide), *want = text_arg(arg(c, 1), -1, wide), *out = NULL; u32 *len = P(u32, 3); size_t cap = 0; Url p; if (!u || !len || !parse_url(u, &p)) { free(u); free(want); return fail0(c, ERR_PARAM); }
    FILE *f = open_memstream(&out, &cap); bool any = false; pthread_mutex_lock(&jar_mu); for (Cookie *k = jar; k; k = k->next) if (domain_match(p.host, k->domain) && (!want || !*want || !strcmp(want, k->name))) { fprintf(f, "%s%s=%s", any ? "; " : "", k->name, k->value); any = true; } pthread_mutex_unlock(&jar_mu); fclose(f);
    u64 ok = 1; u32 unit = wide ? 2 : 1, n = (u32)strlen(out) + 1; if (!any) ok = fail0(c, 259); else if (!arg(c, 2)) *len = n * unit; else if (*len < n) { *len = n * unit; ok = fail0(c, ERR_BUFFER); } else { if (wide) a2w(out, -1, P(u16, 2), n); else memcpy(P(void, 2), out, n); *len = n; } free(out); free(u); free(want); return ok;
}
F(InternetGetCookieA) { return get_cookie(c, false); } F(InternetGetCookieW) { return get_cookie(c, true); }

#define W(n) { "ws2_32", #n, f_##n, NULL }
#define WA(n, f) { "ws2_32", #n, f_##f, NULL }
#define W2(n) { "ws2_32", #n, f_##n, NULL }, { "wsock32", #n, f_##n, NULL }
#define W2A(n, f) { "ws2_32", #n, f_##f, NULL }, { "wsock32", #n, f_##f, NULL }
#define M(n) { "mswsock", #n, f_##n, NULL }, { "wsock32", #n, f_##n, NULL }
#define I(n) { "iphlpapi", #n, f_##n, NULL }
#define IA(n, f) { "iphlpapi", #n, f_##f, NULL }
#define D(n) { "dnsapi", #n, f_##n, NULL }
#define DA(n, f) { "dnsapi", #n, f_##f, NULL }
#define H(n) { "winhttp", #n, f_##n, NULL }
#define HA(n, f) { "winhttp", #n, f_##f, NULL }
#define N(n) { "wininet", #n, f_##n, NULL }
#define NA(n, f) { "wininet", #n, f_##f, NULL }
#define X(d, n) { d, #n, m_##n, NULL },
#define X0(d, n) u64 m_##n(Cpu *c);
MANG2_EARLY(X0)
// Optional desktop facilities. Resolve imports, but report unsupported
// operations explicitly. Never modify certificates, leases or databases.
F(no_cert_dialog) { set_err(c, 120); return 0; }
F(no_cert_view) {
    if (P(u32, 1)) *P(u32, 1) = 0;
    return f_no_cert_dialog(c);
}
F(no_dhcp_client) { (void)c; return 50; }
F(no_jet_engine) { (void)c; return (u32)-1001; } // JET_errFeatureNotAvailable
#define NO_JET(n) { "esent", #n, f_no_jet_engine, NULL }
const Api api_net[] = {
    { "cryptui", "CryptUIDlgCertMgr", f_no_cert_dialog, NULL },
    { "cryptui", "CryptUIDlgViewCertificateW", f_no_cert_view, NULL },
    { "cryptui", "CryptUIDlgViewCertificateA", f_no_cert_view, NULL },
    { "dhcpcsvc", "DhcpCApiInitialize", f_no_dhcp_client, NULL },
    { "dhcpcsvc", "DhcpRequestParams", f_no_dhcp_client, NULL },
    NO_JET(JetAttachDatabase2W), NO_JET(JetBeginSessionW), NO_JET(JetCloseTable),
    NO_JET(JetCreateInstanceW), NO_JET(JetGetTableColumnInfoW), NO_JET(JetInit),
    NO_JET(JetMove), NO_JET(JetOpenDatabaseW), NO_JET(JetOpenTableW),
    NO_JET(JetRetrieveColumn), NO_JET(JetSetSystemParameterW), NO_JET(JetTerm),
#undef NO_JET
    W2(WSAStartup), W2(WSACleanup), W2(WSAGetLastError), W2(WSASetLastError), W2(WSAIsBlocking), W2(WSASetBlockingHook), W2(WSAUnhookBlockingHook), W2(WSACancelBlockingCall),
    W2(socket), W2(closesocket), W2(shutdown), W2(bind), W2(listen), W2(accept), W2(connect), W2(send), W2(sendto), W2(recv), W2(recvfrom), W2(select), W2(__WSAFDIsSet), W2(getsockopt), W(setsockopt), { "wsock32", "setsockopt", f_setsockopt1, NULL },
    W2(getsockname), W2(getpeername), W2(ioctlsocket), W2(htons), W2(htonl), W2A(ntohs, htons), W2A(ntohl, htonl), W2(inet_addr), W2(inet_ntoa), W2(gethostbyname), W2(gethostbyaddr), W2(gethostname), W2(getservbyname), W2(getservbyport), W2(getprotobyname), W2(getprotobynumber),
    W2(WSAAsyncSelect), W2(WSAAsyncGetHostByName), W2A(WSAAsyncGetHostByAddr, async_none), W2A(WSAAsyncGetProtoByName, async_none), W2A(WSAAsyncGetProtoByNumber, async_none), W2A(WSAAsyncGetServByName, async_none), W2A(WSAAsyncGetServByPort, async_none), W2(WSACancelAsyncRequest),
    W(WSASocketW), WA(WSASocketA, WSASocketW), W(WSAAccept), WA(WSAConnect, connect), W(WSASend), W(WSASendTo), W(WSARecv), W(WSARecvFrom), W(WSASendMsg), W(WSASendDisconnect), W(WSARecvDisconnect), W(WSAGetOverlappedResult), W(WSAIoctl), W(WSAPoll),
    W(WSACreateEvent), W(WSACloseEvent), W(WSASetEvent), W(WSAResetEvent), W(WSAWaitForMultipleEvents), W(WSAEventSelect), W(WSAEnumNetworkEvents), W(WSAEnumProtocolsA), W(WSAEnumProtocolsW), W(WSADuplicateSocketA), W(WSADuplicateSocketW),
    W(WSAHtonl), W(WSAHtons), WA(WSANtohl, WSAHtonl), WA(WSANtohs, WSAHtons), W(inet_pton), W(InetPtonW), W(inet_ntop), W(InetNtopW), W(WSAAddressToStringA), W(WSAAddressToStringW), W(WSAStringToAddressA), W(WSAStringToAddressW),
    W(getaddrinfo), WA(GetAddrInfoA, getaddrinfo), W(GetAddrInfoW), W(freeaddrinfo), WA(FreeAddrInfoA, freeaddrinfo), WA(FreeAddrInfoW, freeaddrinfo), W(GetAddrInfoExA), W(GetAddrInfoExW), W(FreeAddrInfoExW), WA(FreeAddrInfoEx, FreeAddrInfoExW), W(GetAddrInfoExCancel), W(GetAddrInfoExOverlappedResult), W(getnameinfo), WA(GetNameInfoA, getnameinfo), W(GetNameInfoW), W(GetHostNameW),
    WA(WSALookupServiceBeginA, WSALookupServiceBegin), WA(WSALookupServiceBeginW, WSALookupServiceBegin), WA(WSALookupServiceNextA, WSALookupServiceNextA), WA(WSALookupServiceNextW, WSALookupServiceNextW), WA(WSALookupServiceEnd, WSALookupServiceEnd),
    WA(WSAEnumNameSpaceProvidersA, WSAEnumNameSpaceProviders), WA(WSAEnumNameSpaceProvidersW, WSAEnumNameSpaceProviders), W(WSAProviderConfigChange), WA(WSAConnectByNameW, unsupported0), WA(WSAConnectByNameA, unsupported0), WA(WSAConnectByList, unsupported0), WA(WSAJoinLeaf, unsupported),
    WA(WSANSPIoctl, unsupported), WA(WSASetServiceA, unsupported), WA(WSASetServiceW, unsupported), WA(WSAInstallServiceClassA, unsupported), WA(WSAInstallServiceClassW, unsupported), WA(WSARemoveServiceClass, unsupported), WA(WSAGetServiceClassInfoA, unsupported), WA(WSAGetServiceClassInfoW, unsupported),
    WA(WSAGetServiceClassNameByClassIdA, unsupported), WA(WSAGetServiceClassNameByClassIdW, unsupported), WA(WSAGetQOSByName, unsupported0), WA(WSCEnumProtocols, unsupported), WA(WSCGetProviderPath, unsupported), WA(WSCInstallProvider, unsupported), WA(WSCDeinstallProvider, unsupported), WA(WSCGetProviderInfo, unsupported),
    M(AcceptEx), M(GetAcceptExSockaddrs), M(TransmitFile), M(WSARecvEx), { "mswsock", "ConnectEx", f_ConnectEx, NULL }, { "mswsock", "DisconnectEx", f_DisconnectEx, NULL }, { "mswsock", "WSARecvMsg", f_WSARecvMsg, NULL },

    I(GetAdaptersAddresses), I(GetAdaptersInfo), I(GetNetworkParams), I(GetBestInterface), I(GetBestInterfaceEx), I(GetIfTable), I(GetIfEntry), I(GetNumberOfInterfaces), I(GetIpAddrTable), I(GetIpForwardTable), I(GetInterfaceInfo), IA(GetTcpTable, empty_table), IA(GetUdpTable, empty_table),
    IA(GetExtendedTcpTable, empty_table), IA(GetExtendedUdpTable, empty_table), IA(GetTcp6Table, empty_table), IA(GetIpNetTable, empty_table), IA(if_nametoindex, if_nametoindex_), IA(if_indextoname, if_indextoname_), I(ConvertInterfaceIndexToLuid), I(ConvertInterfaceLuidToIndex),
    I(IcmpCreateFile), IA(Icmp6CreateFile, IcmpCreateFile), I(IcmpCloseHandle), I(IcmpSendEcho), I(IcmpSendEcho2), I(IcmpSendEcho2Ex), I(Icmp6SendEcho2), I(NotifyAddrChange), IA(NotifyRouteChange, NotifyAddrChange), I(CancelIPChangeNotify),
    I(NotifyIpInterfaceChange), IA(NotifyUnicastIpAddressChange, NotifyIpInterfaceChange), IA(NotifyRouteChange2, NotifyIpInterfaceChange), I(CancelMibChangeNotify2), IA(GetIfTable2, net_unsupported), IA(GetIfEntry2, net_unsupported), IA(GetIpForwardTable2, net_unsupported), IA(GetUnicastIpAddressTable, net_unsupported),
    IA(GetBestRoute, net_unsupported), IA(GetBestRoute2, net_unsupported), IA(GetTcpStatistics, net_unsupported), IA(GetUdpStatistics, net_unsupported), IA(GetIpStatistics, net_unsupported), IA(SendARP, net_unsupported), IA(GetPerAdapterInfo, net_unsupported), IA(CreateIpForwardEntry, net_unsupported), IA(DeleteIpForwardEntry, net_unsupported), IA(IpReleaseAddress, net_unsupported), IA(IpRenewAddress, net_unsupported),

    D(DnsQuery_W), D(DnsQuery_A), DA(DnsQuery_UTF8, DnsQuery_A), D(DnsFree), DA(DnsRecordListFree, DnsFree), D(DnsNameCompare_W), D(DnsFlushResolverCache), DA(DnsQueryEx, net_unsupported), DA(DnsQueryConfig, net_unsupported), DA(DnsModifyRecordsInSet_W, net_unsupported),

    H(WinHttpOpen), H(WinHttpConnect), H(WinHttpOpenRequest), H(WinHttpAddRequestHeaders), H(WinHttpSendRequest), H(WinHttpWriteData), H(WinHttpReceiveResponse), H(WinHttpQueryDataAvailable), H(WinHttpReadData), H(WinHttpQueryHeaders), H(WinHttpCloseHandle), H(WinHttpSetTimeouts), H(WinHttpSetStatusCallback),
    H(WinHttpSetOption), H(WinHttpQueryOption), H(WinHttpCrackUrl), H(WinHttpSetCredentials), H(WinHttpGetIEProxyConfigForCurrentUser), H(WinHttpGetDefaultProxyConfiguration), HA(WinHttpSetDefaultProxyConfiguration, http_unsupported), H(WinHttpGetProxyForUrl), HA(WinHttpDetectAutoProxyConfigUrl, WinHttpGetProxyForUrl), HA(WinHttpCheckPlatform, ret_true),
    HA(WinHttpQueryAuthSchemes, http_unsupported), H(WinHttpCreateUrl), H(WinHttpWebSocketCompleteUpgrade), H(WinHttpWebSocketSend), H(WinHttpWebSocketReceive), H(WinHttpWebSocketClose), H(WinHttpWebSocketShutdown), H(WinHttpWebSocketQueryCloseStatus), HA(WinHttpCreateProxyResolver, WinHttpGetProxyForUrl),

    N(InternetOpenA), N(InternetOpenW), N(InternetConnectA), N(InternetConnectW), N(HttpOpenRequestA), N(HttpOpenRequestW), N(HttpAddRequestHeadersA), N(HttpAddRequestHeadersW), N(HttpSendRequestA), N(HttpSendRequestW), N(HttpSendRequestExA), N(HttpSendRequestExW), N(HttpEndRequestA), NA(HttpEndRequestW, HttpEndRequestA),
    N(InternetWriteFile), N(InternetReadFile), N(InternetReadFileExA), NA(InternetReadFileExW, InternetReadFileExA), N(InternetQueryDataAvailable), N(InternetOpenUrlA), N(InternetOpenUrlW), N(HttpQueryInfoA), N(HttpQueryInfoW), N(InternetCloseHandle), N(InternetSetOptionA), NA(InternetSetOptionW, InternetSetOptionA), N(InternetQueryOptionA), N(InternetQueryOptionW),
    N(InternetSetStatusCallback), NA(InternetSetStatusCallbackA, InternetSetStatusCallback), NA(InternetSetStatusCallbackW, InternetSetStatusCallback), N(InternetCrackUrlA), N(InternetCrackUrlW), N(InternetCanonicalizeUrlA), N(InternetCanonicalizeUrlW), N(InternetGetConnectedState), N(InternetGetConnectedStateExA), NA(InternetGetConnectedStateEx, InternetGetConnectedStateExA), N(InternetGetConnectedStateExW),
    N(InternetAttemptConnect), N(InternetCheckConnectionA), NA(InternetCheckConnectionW, InternetCheckConnectionA), N(InternetGetLastResponseInfoA), NA(InternetGetLastResponseInfoW, InternetGetLastResponseInfoA), N(InternetSetCookieA), N(InternetSetCookieW), N(InternetGetCookieA), N(InternetGetCookieW), NA(InternetGetCookieExA, InternetGetCookieA), NA(InternetGetCookieExW, InternetGetCookieW), NA(InternetSetCookieExA, InternetSetCookieA), NA(InternetSetCookieExW, InternetSetCookieW), N(InternetCreateUrlA), N(InternetCreateUrlW),
    NA(InternetErrorDlg, http_unsupported), NA(DeleteUrlCacheEntryA, no_cache_entry), NA(DeleteUrlCacheEntryW, no_cache_entry), NA(DeleteUrlCacheEntry, no_cache_entry), NA(GetUrlCacheEntryInfoA, no_cache_entry), NA(GetUrlCacheEntryInfoW, no_cache_entry), NA(FindFirstUrlCacheEntryA, no_more_items), NA(FindFirstUrlCacheEntryW, no_more_items), NA(FindNextUrlCacheEntryA, no_more_items), NA(FindNextUrlCacheEntryW, no_more_items), NA(FindCloseUrlCache, ret_true),
    NA(FtpOpenFileA, http_unsupported), NA(FtpOpenFileW, http_unsupported), NA(FtpGetFileA, http_unsupported), NA(FtpGetFileW, http_unsupported), NA(FtpPutFileA, http_unsupported), NA(FtpPutFileW, http_unsupported),

    MANG2_EARLY(X)
    { NULL, NULL, NULL, NULL }
};
