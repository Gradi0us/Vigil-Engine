// Destination selection shared by Winsock and IP Helper. The socket below
// only asks the host kernel for a route. It never sends data, does not touch
// the caller's socket, and must honor the runtime's network permission.
typedef struct {
    u64 original;
    struct sockaddr_in6 from, to;
    u32 index;
    int reachable, matching_scope, matching_label, precedence, scope, prefix;
} RouteChoice;
_Static_assert(sizeof(struct sockaddr_in6)==28, "Windows IN6 layout");

// Prefer matching labels and scope before precedence. Keep equal answers in
// resolver order. Prefix matches are useful for native IPv6, not mapped IPv4.
static int route_policy(const struct in6_addr *ip, int *label) {
    const u8 *v = ip->s6_addr;
    if (IN6_IS_ADDR_LOOPBACK(ip)) { *label=0; return 50; }
    if (IN6_IS_ADDR_V4MAPPED(ip)) { *label=4; return 35; }
    if (v[0]==0x20 && v[1]==2) { *label=2; return 30; }
    if (v[0]==0x20 && v[1]==1 && !v[2] && !v[3]) { *label=5; return 5; }
    if ((v[0]&0xfe)==0xfc) { *label=13; return 3; }
    if (!memcmp(v, (u8[12]){0}, 12)) { *label=3; return 1; }
    if (v[0]==0xfe && (v[1]&0xc0)==0xc0) { *label=11; return 1; }
    if (v[0]==0x3f && v[1]==0xfe) { *label=12; return 1; }
    *label=1; return 40;
}
static int route_scope(const struct in6_addr *ip) {
    const u8 *v=ip->s6_addr;
    if (IN6_IS_ADDR_V4MAPPED(ip)) return v[12]==127 || (v[12]==169 && v[13]==254) ? 2 : 14;
    if (IN6_IS_ADDR_LOOPBACK(ip) || IN6_IS_ADDR_LINKLOCAL(ip)) return 2;
    if (v[0]==0xff) return v[1]&15;
    if (v[0]==0xfe && (v[1]&0xc0)==0xc0) return 5;
    return 14;
}
static void route_choose(RouteChoice *r) {
    Addr target={0}, src={0};
    const struct in6_addr *dst=&r->to.sin6_addr;
    r->from.sin6_family=WIN_INET6;
    if (IN6_IS_ADDR_UNSPECIFIED(dst)) return;
    const bool mapped=IN6_IS_ADDR_V4MAPPED(dst);
    if (mapped) {
        target.in.sin_family=AF_INET;
        memcpy(&target.in.sin_addr, dst->s6_addr+12, 4);
        target.in.sin_port=htons(9);
    } else {
        target.in6=r->to;
        target.in6.sin6_family=AF_INET6;
        target.in6.sin6_port=htons(9);
        target.in6.sin6_flowinfo=0;
    }
    if (net_check(&target)) return;
    const int fd=socket(target.sa.sa_family, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    if (fd<0) return;
    socklen_t size=sizeof src;
    int err=connect(fd, &target.sa, mapped ? sizeof target.in : sizeof target.in6);
    if (!err) err=getsockname(fd,&src.sa,&size);
    close(fd);
    if (err || src.sa.sa_family!=target.sa.sa_family || addr_any(&src)) return;
    struct in6_addr *ip=&r->from.sin6_addr;
    if (mapped) {
        ip->s6_addr[10]=ip->s6_addr[11]=0xff;
        memcpy(ip->s6_addr+12, &src.in.sin_addr, 4);
    } else {
        *ip=src.in6.sin6_addr;
        r->from.sin6_scope_id=src.in6.sin6_scope_id;
        for (int j=0;j<16;j++) {
            const unsigned d=dst->s6_addr[j]^ip->s6_addr[j];
            if (d) { r->prefix+=__builtin_clz(d)-24; break; }
            r->prefix+=8;
        }
    }
    int from_label,to_label;
    route_policy(ip,&from_label);
    r->precedence=route_policy(dst,&to_label);
    r->scope=route_scope(dst);
    r->matching_scope=route_scope(ip)==r->scope;
    r->matching_label=from_label==to_label;
    r->reachable=1;
}
static int route_compare(const void *a, const void *b) {
    const RouteChoice *x=a,*y=b;
    if (x->reachable!=y->reachable) return y->reachable-x->reachable;
    if (x->matching_scope!=y->matching_scope) return y->matching_scope-x->matching_scope;
    if (x->matching_label!=y->matching_label) return y->matching_label-x->matching_label;
    if (x->precedence!=y->precedence) return y->precedence-x->precedence;
    if (x->scope!=y->scope) return x->scope-y->scope;
    if (x->prefix!=y->prefix) return y->prefix-x->prefix;
    return (int)x->index-(int)y->index;
}
static void order_routes(RouteChoice *v, u32 count) {
    for (u32 i=0;i<count;i++) {
        v[i].index=i;
        route_choose(&v[i]);
    }
    if (count>1) qsort(v,count,sizeof *v,route_compare);
}

// Windows accepts separate arrays and sorting in place. It returns the
// original guest pointers, not addresses of our scratch copies.
static u32 sort_destination_list(const u8 *in, u32 len, u8 *out, u32 cap, u32 *bytes) {
    const u32 width=wow_on?4:8, stride=2*width;
    if (len<width || (!wow_on && cap<width)) return WSAEINVAL;
    if (!guest_range_ok(in,width,false)) return WSAEFAULT;
    u32 count;
    memcpy(&count,in,4);
    if (count>4096) return WSAEINVAL;
    const u32 need=width+count*stride;
    // WOW64 accepts zero-extension of the final length. Never read the
    // missing high byte from the input. A short output returns required size.
    if (len<need && !(wow_on && count && len==need-1)) return WSAEINVAL;
    if (cap<need) {
        if (!wow_on) return WSAEINVAL;
        *bytes=need;
        return WSAEFAULT;
    }
    if (!guest_range_ok(in,len<need?len:need,false) || !guest_range_ok(out,need,true)) return WSAEFAULT;
    RouteChoice local[8]={0}, *v=count<=8?local:calloc(count,sizeof *v);
    if (!v) return WSAENOBUFS;
    u32 err=0;
    for (u32 i=0;i<count;i++) {
        const u8 *entry=in+width+i*stride;
        u32 n=0;
        memcpy(&v[i].original,entry,width);
        memcpy(&n,entry+width,(len<need && i+1==count)?3:4);
        if (n!=28) { err=WSAEINVAL; break; }
        const void *address=(const void *)v[i].original;
        if (!guest_range_ok(address,28,false)) { err=WSAEFAULT; break; }
        memcpy(&v[i].to,address,28);
        if (v[i].to.sin6_family!=WIN_INET6) { err=WSAEINVAL; break; }
    }
    if (!err) {
        if (count>1) order_routes(v,count);
        memset(out,0,need);
        memcpy(out,&count,4);
        for (u32 i=0;i<count;i++) {
            u8 *entry=out+width+i*stride;
            memcpy(entry,&v[i].original,width);
            memcpy(entry+width,&(u32){28},4);
        }
        *bytes=need;
    }
    if (v!=local) free(v);
    return err;
}

// IP Helper owns the source list until FreeMibTable. Destination pointers
// reference the caller's array, as on Windows 11.
u32 net_address_pairs(const void *dest, u32 count, u64 *out, u32 *nout) {
    if (!dest || !out || !nout || count>500 || !guest_range_ok(dest,28ull*count,false)) return 87;
    if (!count) { *out=0; *nout=0; return 0; }
    const u32 width=wow_on?4:8;
    RouteChoice *v=calloc(count,sizeof *v);
    if (!v) return 8;
    for (u32 i=0;i<count;i++) {
        v[i].original=(u64)dest+28ull*i;
        memcpy(&v[i].to,(const void *)v[i].original,28);
        if (v[i].to.sin6_family!=WIN_INET6) { free(v); return 87; }
    }
    order_routes(v,count);
    u8 *b=proc_alloc(count*(2*width+28),true);
    if (!b) { free(v); return 8; }
    for (u32 i=0;i<count;i++) {
        u8 *pair=b+2*width*i, *src=b+2*width*count+28*i;
        memcpy(src,&v[i].from,28);
        memcpy(pair,&src,width);
        memcpy(pair+width,&v[i].original,width);
    }
    free(v);
    *out=(u64)b; *nout=count;
    return 0;
}
