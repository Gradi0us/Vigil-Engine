// Private channel inherited only by the immediate guest child. Limit transfers
// to connected pipes, regular files and shared sections, without access changes or named sockets.
typedef struct { u32 access, flags, mode, inherit; u64 size; } PipeTransfer;
static int parent_pipe = -1;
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
            handle=file_wrap(fd,t.access,t.flags,NULL);
            if(handle && t.inherit) handle_flag(handle,1);
        } else if(t.size) {
            Obj *o=mapping_obj(fd,t.size,t.flags,NULL,t.mode!=0);
            handle=handle_new_access(o,t.access);
            if(!handle) obj_put(o);
            else if(t.inherit) handle_flag(handle,1);
        } else {
            Pipe *p=calloc(1,sizeof *p);
            if(p) {
                pthread_mutex_init(&p->r,NULL); sem_init(&p->w,0,1);
                p->listen=-1; p->server=(t.mode&8)!=0; p->nowait=(t.mode&16)!=0; p->max=255; p->message=t.mode&1; p->read_message=t.mode&2;
                p->overlapped=t.flags&0x40000000; p->name=strdup("");
                handle=file_wrap(fd,t.access,t.flags,p);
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
        t=(PipeTransfer){rights,m->prot,m->base!=0,inherit,m->size};
    } else if(o->type==OBJ_FILE) {
        File *f=(File *)o;
        if(f->pipe && f->pipe->server) pipe_late(f);
        fd=atomic_load((_Atomic int *)&f->fd);
        // During a move the original owner unlinks on close. SCM_RIGHTS
        // keeps the open inode alive for the recipient, without transferring
        // a pathname or allowing the child to unlink a replacement file.
        if(fd<0 || f->dir || (f->del && !moving) || rights!=~0u) {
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
        LOCK(transfer_mu);
        int sock=p->channel-1;
        if(sock>=0) {
            struct pollfd q={sock,POLLIN,0};
            if(sendmsg(sock,&msg,MSG_NOSIGNAL|MSG_DONTWAIT)!=sizeof t ||
               poll(&q,1,2000)<=0 || recv(sock,&handle,sizeof handle,MSG_DONTWAIT)!=sizeof handle) {
                close(sock); p->channel=0; handle=0;
            }
        }
        UNLOCK(transfer_mu);
        if(pinned>=0) close(pinned);
    }
    if(!handle) log_api("IPC child transfer failed type=%u errno=%d",o->type,errno);
    obj_put(ev);
    return handle;
}
