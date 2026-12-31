// Private channel inherited only by the immediate guest child. Limit transfers
// to connected pipes, regular files and shared sections, without access changes or named sockets.
typedef struct { u32 access, flags, mode, inherit; u64 size; } PipeTransfer;
static int parent_pipe = -1;
enum { IPC_PULL_SECTION = 64, IPC_CLOSE = 65, IPC_SECTION_SHIFT = 1, IPC_SECTION_GPU = 2 };
// This tag travels over the private descriptor channel, never in guest-writable
// memory. A regular mapping cannot be used as a DXGI resource by forging bytes.
static u32 section_mode(const Mapping *m) {
    return (m->base ? IPC_SECTION_SHIFT : 0) | (m->gpu_shared ? IPC_SECTION_GPU : 0);
}
static Obj *section_import(int fd, const PipeTransfer *t) {
    Obj *o = mapping_obj(fd,t->size,t->flags,NULL,(t->mode & IPC_SECTION_SHIFT)!=0);
    ((Mapping *)o)->gpu_shared = (t->mode & IPC_SECTION_GPU)!=0;
    return o;
}
// SOCK_SEQPACKET has no transaction IDs. Serialize a request and its reply
// only on that child. The caller pins p->ev throughout the exchange.
static bool ipc_exchange(Proc *p, struct msghdr *out, struct msghdr *in, bool pull, u32 type) {
    const char *stage = "closed";
    int err = ENOTCONN;
    i64 start = now_ns();
    LOCK(p->transfer_mu);
    int sock = p->channel - 1;
    if (sock < 0) goto failed;
    stage = "send";
    ssize_t n;
    do n = sendmsg(sock, out, MSG_NOSIGNAL | MSG_DONTWAIT); while (n < 0 && errno == EINTR);
    if (n != (ssize_t)out->msg_iov->iov_len) {
        err = n < 0 ? errno : EPROTO;
        // No packet was consumed under transient send pressure.
        if (err == EAGAIN || err == ENOBUFS) goto failed;
        goto broken;
    }
    i64 deadline = now_ns() + 2000000000LL;
    for (;;) {
        stage = "wait";
        i64 left = deadline - now_ns();
        if (left <= 0) { err = ETIMEDOUT; goto broken; }
        struct pollfd q = {sock, POLLIN, 0};
        int ready = poll(&q, 1, (int)((left + 999999) / 1000000));
        if (ready < 0 && errno == EINTR) continue;
        if (ready <= 0) { err = ready ? errno : ETIMEDOUT; goto broken; }
        stage = "reply";
        n = recvmsg(sock, in, MSG_DONTWAIT | MSG_CMSG_CLOEXEC);
        if (n < 0 && (errno == EINTR || errno == EAGAIN)) continue;
        if (n != (ssize_t)in->msg_iov->iov_len || in->msg_flags & (MSG_CTRUNC | MSG_TRUNC)) {
            err = n < 0 ? errno : n == 0 ? ECONNRESET : EPROTO;
            if (n > 0) {
                for (struct cmsghdr *h = CMSG_FIRSTHDR(in); h; h = CMSG_NXTHDR(in, h)) {
                    if (h->cmsg_level != SOL_SOCKET || h->cmsg_type != SCM_RIGHTS) continue;
                    for (size_t i = 0; CMSG_LEN((i + 1) * sizeof(int)) <= h->cmsg_len; i++)
                        close(((int *)CMSG_DATA(h))[i]);
                }
            }
            goto broken;
        }
        UNLOCK(p->transfer_mu);
        return true;
    }
broken:
    // A late reply must never be consumed by another DuplicateHandle.
    close(sock);
    p->channel = 0;
failed:
    UNLOCK(p->transfer_mu);
    bool exited = atomic_load(&p->done);
    log_api("IPC %s pid=%u type=%u stage=%s errno=%d elapsed_us=%lld exited=%d code=%x",
            pull ? "pull" : "push", p->pid, type, stage, err,
            (long long)((now_ns() - start) / 1000), exited, exited ? p->code : 0);
    return false;
}
static bool reply_section(int sock, u64 id, bool move) {
    extern Obj *guest_section_ref(u64, u32 *, bool);
    u32 access = 0;
    Obj *ref = guest_section_ref(id, &access, move);
    Mapping *m = ref && ref->type == OBJ_MAPPING ? (Mapping *)ref : NULL;
    int send_fd = -1;
    PipeTransfer result = {0};
    struct iovec io = {&result, sizeof result};
    struct msghdr msg = {.msg_iov=&io, .msg_iovlen=1};
    union { struct cmsghdr hdr; char space[CMSG_SPACE(sizeof(int))]; } ctl = {0};
    if (m && m->fd >= 0 && m->size) {
        result = (PipeTransfer){access, m->prot, section_mode(m), 0, m->size};
        send_fd = m->fd;
    } else if (ref && ref->type == OBJ_SHARED && ((Shared *)ref)->s->type == S_EVENT && my_rec) {
        Sync *s = ((Shared *)ref)->s;
        table_lock();
        bool held = sync_hold(s, my_rec->parent, 1); // giữ hộ mẹ trước khi bên này buông
        table_unlock();
        if (held) { result = (PipeTransfer){access, 0, 32, 0, (u64)((u8 *)s - sync_mem) / 512}; send_fd = sync_fd; }
    }
    if (send_fd >= 0) {
        msg.msg_control = ctl.space;
        msg.msg_controllen = sizeof ctl.space;
        struct cmsghdr *h = CMSG_FIRSTHDR(&msg);
        h->cmsg_level = SOL_SOCKET;
        h->cmsg_type = SCM_RIGHTS;
        h->cmsg_len = CMSG_LEN(sizeof(int));
        memcpy(CMSG_DATA(h), &send_fd, sizeof(int));
    }
    bool ok = sendmsg(sock, &msg, MSG_NOSIGNAL) == sizeof result;
    obj_put(ref);
    return ok;
}
static void *pipe_receiver(void *opaque) {
    int sock = (int)(intptr_t)opaque;
    for (;;) {
        PipeTransfer t;
        struct iovec io = {&t,sizeof t};
        union { struct cmsghdr hdr; char space[CMSG_SPACE(sizeof(int))]; } ctl;
        struct msghdr msg={.msg_iov=&io,.msg_iovlen=1,.msg_control=ctl.space,.msg_controllen=sizeof ctl.space};
        ssize_t n=recvmsg(sock,&msg,MSG_CMSG_CLOEXEC);
        if(n<0 && errno==EINTR) continue;
        if(n<=0) break;
        struct cmsghdr *hdr=CMSG_FIRSTHDR(&msg);
        if(!hdr && n==sizeof t && t.mode==IPC_PULL_SECTION && !(msg.msg_flags&(MSG_TRUNC|MSG_CTRUNC))) {
            if(!reply_section(sock,t.size,t.flags!=0)) break;
            continue;
        }
        if(!hdr && n==sizeof t && t.mode==IPC_CLOSE && !(msg.msg_flags&(MSG_TRUNC|MSG_CTRUNC))) {
            u64 done=handle_close(t.size);
            if(send(sock,&done,sizeof done,MSG_NOSIGNAL)!=sizeof done) break;
            continue;
        }
        if(!hdr || hdr->cmsg_level!=SOL_SOCKET || hdr->cmsg_type!=SCM_RIGHTS || hdr->cmsg_len!=CMSG_LEN(sizeof(int))) break;
        int fd;
        memcpy(&fd,CMSG_DATA(hdr),sizeof fd);
        if(n!=sizeof t || msg.msg_flags&(MSG_TRUNC|MSG_CTRUNC)) { close(fd); break; }
        u64 handle=0;
        if(t.mode==32) {
            struct stat local, remote;
            if(t.size && t.size<S_SLOTS && sync_ready() &&
                !fstat(sync_fd,&local) && !fstat(fd,&remote) &&
                local.st_dev==remote.st_dev && local.st_ino==remote.st_ino) {
                Sync *s=sync_at((u32)t.size);
                table_lock();
                bool held=s->type==S_EVENT && sync_hold(s,(u32)getpid(),1);
                table_unlock();
                if(held) handle=shared_handle(NULL,s,t.access);
                if(handle && t.inherit) handle_flag(handle,1);
            }
            close(fd);
        } else if(!t.size && t.mode==4) {
            Obj *file=file_obj(fd,t.access,t.flags,NULL,NULL);
            handle=handle_new_access(file,(t.access & 0x001f01ffu) | 0x00100080u);
            if(!handle) obj_put(file);
            if(handle && t.inherit) handle_flag(handle,1);
        } else if(t.size) {
            if(t.mode>IPC_SECTION_GPU) { close(fd); break; }
            Obj *o=section_import(fd,&t);
            handle=handle_new_access(o,t.access);
            if(!handle) obj_put(o);
            else if(t.inherit) handle_flag(handle,1);
        } else {
            Pipe *p=calloc(1,sizeof *p);
            if(p) {
                pthread_mutex_init(&p->r,NULL); sem_init(&p->w,0,1);
                p->listen=-1; p->server=(t.mode&8)!=0; p->nowait=(t.mode&16)!=0; p->max=255; p->message=t.mode&1; p->read_message=t.mode&2;
                p->overlapped=t.flags&0x40000000; p->name=strdup("");
                Obj *file=file_obj(fd,t.access,t.flags,p,NULL); p->f=(File *)file; handle=handle_new(file); if(!handle) obj_put(file);
                if(handle && t.inherit) handle_flag(handle,1);
            } else close(fd);
        }
        if(send(sock,&handle,sizeof handle,MSG_NOSIGNAL)!=sizeof handle) {
            if(handle) handle_close(handle);
            break;
        }
    }
    close(sock);
    return NULL;
}
static void pipe_receiver_start(void) {
    int fd=parent_pipe; parent_pipe=-1;
    if(fd<0) return;
    pthread_t thread;
    if(!pthread_create(&thread,NULL,pipe_receiver,(void *)(intptr_t)fd)) pthread_detach(thread);
    else close(fd);
}
u64 proc_receive_section(u64 target, u64 id, bool inherit, bool move);
u64 proc_receive_section(u64 target, u64 id, bool inherit, bool move) {
    extern Obj *handle_child_target(u64);
    Obj *ev = handle_child_target(target);
    if (!ev) return 0;
    Proc *p;
    LOCK(proc_mu);
    for (p=procs; p && p->ev!=ev; p=p->next) {}
    UNLOCK(proc_mu);
    int fd = -1;
    PipeTransfer req = {0, move, IPC_PULL_SECTION, 0, id}, reply = {0};
    if (p && p->child && !atomic_load(&p->done)) {
        struct iovec io = {&reply, sizeof reply};
        union { struct cmsghdr hdr; char space[CMSG_SPACE(sizeof(int))]; } ctl;
        struct msghdr msg = {.msg_iov=&io, .msg_iovlen=1, .msg_control=ctl.space, .msg_controllen=sizeof ctl.space};
        struct iovec request = {&req, sizeof req};
        struct msghdr out = {.msg_iov=&request, .msg_iovlen=1};
        if (ipc_exchange(p, &out, &msg, true, OBJ_MAPPING)) {
            struct cmsghdr *h = CMSG_FIRSTHDR(&msg);
            if (h && h->cmsg_level==SOL_SOCKET && h->cmsg_type==SCM_RIGHTS &&
                h->cmsg_len==CMSG_LEN(sizeof(int))) memcpy(&fd,CMSG_DATA(h),sizeof fd);
        }
        if (fd>=0 && (!reply.size || (reply.mode>IPC_SECTION_GPU && reply.mode!=32) || msg.msg_flags&(MSG_TRUNC|MSG_CTRUNC))) {
            close(fd);
            fd = -1;
        }
    }
    obj_put(ev);
    if (fd<0) { log_api("IPC guest section unavailable"); return 0; }
    if (reply.mode==32) {
        struct stat a, b;
        bool same = reply.size<S_SLOTS && sync_ready() && !fstat(sync_fd,&a) && !fstat(fd,&b) && a.st_dev==b.st_dev && a.st_ino==b.st_ino;
        close(fd);
        u64 h = same ? shared_handle(NULL, sync_at((u32)reply.size), reply.access) : 0;
        if (h && inherit) handle_flag(h,1);
        return h;
    }
    Obj *o = section_import(fd,&reply);
    u64 result = handle_new_access(o,reply.access);
    if (!result) obj_put(o);
    else if (inherit) handle_flag(result,1);
    return result;
}
// DuplicateHandle chỉ để đóng handle nằm trong tiến trình con. 0 là xong, khác 0 là mã lỗi
u32 proc_close_remote(u64 target, u64 id);
u32 proc_close_remote(u64 target, u64 id) {
    extern Obj *handle_child_target(u64);
    Obj *ev = handle_child_target(target); if (!ev) return E_ACCESS;
    LOCK(proc_mu); Proc *p = procs; while (p && p->ev!=ev) p = p->next; UNLOCK(proc_mu);
    PipeTransfer req = {0, 0, IPC_CLOSE, 0, id}; u64 done = 0; bool ok = false;
    struct iovec io = {&done, sizeof done}, request = {&req, sizeof req};
    struct msghdr msg = {.msg_iov=&io, .msg_iovlen=1}, out = {.msg_iov=&request, .msg_iovlen=1};
    if (p && p->child && !atomic_load(&p->done)) ok = ipc_exchange(p, &out, &msg, true, OBJ_ANY);
    obj_put(ev);
    return !ok ? E_ACCESS : done ? 0 : E_HANDLE;
}
u64 proc_send_ipc(u64 target,Obj *o,bool inherit,u32 rights,bool moving);
u64 proc_send_ipc(u64 target,Obj *o,bool inherit,u32 rights,bool moving) {
    PipeTransfer t;
    int fd;
    if(o->type==OBJ_EVENT) {
        log_api("IPC local event process=%d",o->destroy==proc_gone);
        return 0;
    }
    if(o->type==OBJ_SHARED) {
        Sync *s=((Shared *)o)->s;
        if(s->type!=S_EVENT) return 0;
        fd=sync_fd;
        t=(PipeTransfer){rights,0,32,inherit,(u64)((u8 *)s-sync_mem)/512};
    } else if(o->type==OBJ_MAPPING) {
        Mapping *m=(Mapping *)o;
        if(!m->size || m->fd<0) return 0;
        fd=m->fd;
        t=(PipeTransfer){rights,m->prot,section_mode(m),inherit,m->size};
    } else if(o->type==OBJ_FILE) {
        File *f=(File *)o;
        if(f->pipe && f->pipe->server) pipe_late(f);
        fd=atomic_load((_Atomic int *)&f->fd);
        // During a move the original owner unlinks on close. SCM_RIGHTS
        // keeps the open inode alive for the recipient, without transferring
        // a pathname or allowing the child to unlink a replacement file.
        // Only pass the descriptor if the source slot still has precisely
        // its original access. A reduced duplicate must not regain rights.
        bool same_file_access = !f->pipe && rights == ((f->access & 0x001f01ffu) | 0x00100080u);
        if(fd<0 || f->dir || (f->del && !moving) || (rights!=~0u && !same_file_access)) {
            log_api("IPC unavailable open=%d directory=%d temporary=%d rights=%x",fd>=0,!!f->dir,!!f->del,rights);
            return 0;
        }
        if(!f->pipe) {
            struct stat st;
            if(fstat(fd,&st)) return 0;
            if(!S_ISREG(st.st_mode)) { log_api("IPC non-regular type=%o",st.st_mode&S_IFMT); return 0; }
            t=(PipeTransfer){f->access,f->flags & ~0x04000000u,4,inherit,0};
        } else {
            t=(PipeTransfer){f->access,f->flags,(f->pipe->message?1u:0u)|(f->pipe->read_message?2u:0u) |
                (f->pipe->server?8u:0u)|(f->pipe->nowait?16u:0u),inherit,0};
        }
    } else return 0;
    extern Obj *handle_child_target(u64);
    Obj *ev=handle_child_target(target);
    if(!ev) { log_api("IPC destination is not an authorized child"); return 0; }
    Proc *p;
    LOCK(proc_mu);
    for(p=procs;p && p->ev!=ev;p=p->next) {}
    UNLOCK(proc_mu);
    u64 handle=0;
    if(p && p->child && !atomic_load(&p->done)) {
        struct iovec io={&t,sizeof t};
        union { struct cmsghdr hdr; char space[CMSG_SPACE(sizeof(int))]; } ctl={0};
        struct msghdr msg={.msg_iov=&io,.msg_iovlen=1,.msg_control=ctl.space,.msg_controllen=sizeof ctl.space};
        struct cmsghdr *hdr=CMSG_FIRSTHDR(&msg);
        hdr->cmsg_level=SOL_SOCKET; hdr->cmsg_type=SCM_RIGHTS; hdr->cmsg_len=CMSG_LEN(sizeof(int));
        // Pin the connected socket across a concurrent DisconnectNamedPipe.
        // The listener always stays with its creator.
        int pinned=-1;
        if(t.mode&8u) {
            pinned=fcntl(fd,F_DUPFD_CLOEXEC,3);
            if(pinned<0 || fd!=atomic_load((_Atomic int *)&((File *)o)->fd)) {
                if(pinned>=0) close(pinned);
                obj_put(ev);
                return 0;
            }
            fd=pinned;
        }
        memcpy(CMSG_DATA(hdr),&fd,sizeof fd);
        struct iovec ack = {&handle, sizeof handle};
        struct msghdr reply = {.msg_iov=&ack, .msg_iovlen=1};
        if (!ipc_exchange(p, &msg, &reply, false, o->type)) handle = 0;
        else if (!handle) log_api("IPC push pid=%u type=%u stage=remote-rejected", p->pid, o->type);
        if(pinned>=0) close(pinned);
    }
    else log_api("IPC push pid=%u type=%u stage=unavailable", p ? p->pid : 0, o->type);
    obj_put(ev);
    return handle;
}
