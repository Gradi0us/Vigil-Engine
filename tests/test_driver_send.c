// Use the real transport with sendmsg forced to split the header and both payloads.
#define _GNU_SOURCE
#include <assert.h>
#include <errno.h>
#include <sys/socket.h>
#include <sys/uio.h>
#include <unistd.h>
static _Thread_local int calls;
static _Thread_local int fail_at;
static ssize_t split_send(int fd, const struct msghdr *msg, int flags) {
    if (++calls == 1) { errno = EINTR; return -1; }
    if (calls == fail_at) { errno = ENOMEM; return -1; }
    struct iovec iov[3];
    struct msghdr m = *msg;
    m.msg_iov = iov;
    m.msg_iovlen = 0;
    size_t left = 17;
    for (size_t i = 0; i < msg->msg_iovlen && left; ++i) {
        iov[i] = msg->msg_iov[i];
        if (iov[i].iov_len > left) iov[i].iov_len = left;
        left -= iov[i].iov_len;
        m.msg_iovlen++;
    }
    return sendmsg(fd, &m, flags);
}
#define sendmsg split_send
#include "../engine/nt_driver.c"
#undef sendmsg

static Conn channel = { .tx = PTHREAD_MUTEX_INITIALIZER };
static void *writer(void *arg) {
    u32 id = *(u32 *)arg;
    u8 a[401], b[273];
    memset(a, id, sizeof a);
    memset(b, id+1, sizeof b);
    DrvReq r = { .id = id, .flags = DRV_OUT, .nin = sizeof a, .nout = sizeof b };
    assert(conn_send(&channel, r, a, b));
    return NULL;
}

int main(void) {
    alarm(10);
    int fd[2];
    assert(!socketpair(AF_UNIX, SOCK_STREAM, 0, fd));
    channel.fd = fd[0];
    pthread_t threads[2];
    u32 ids[] = {1, 2}, seen = 0;
    for (int i = 0; i < 2; i++) assert(!pthread_create(&threads[i], NULL, writer, &ids[i]));
    DrvReq r;
    for (int i = 0; i < 2; i++) {
        assert(io_all(fd[1], &r, sizeof r, false));
        assert(r.magic == DRV_MAGIC && (r.id == 1 || r.id == 2));
        seen |= r.id;
        assert(r.nin == 401 && r.nout == 273);
        u8 data[674];
        assert(io_all(fd[1], data, sizeof data, false));
        for (int j = 0; j < 674; j++) assert(data[j] == r.id + (j >= 401));
    }
    assert(seen == 3);
    for (int i = 0; i < 2; i++) pthread_join(threads[i], NULL);
    // DRV_HELD uses nout as a flag and carries no bytes.
    assert(conn_send(&channel, (DrvReq){.major=DRV_HELD,.nout=1}, NULL, NULL));
    assert(io_all(fd[1], &r, sizeof r, false) && r.major == DRV_HELD && r.nout == 1);
    fail_at = calls + 2;
    assert(!conn_send(&channel, (DrvReq){.major=IRP_CLOSE}, NULL, NULL));
    assert(recv(fd[1], &r, sizeof r, MSG_WAITALL) == 17);
    assert(!recv(fd[1], &r, sizeof r, 0));
    assert(!recv(fd[0], &r, sizeof r, 0));
    close(fd[0]); close(fd[1]);
    puts("PASS driver IPC: concurrent framing, EINTR, short writes, ENOMEM shutdown");
}
