// gcc -std=gnu11 -O2 -Wall -Wextra tests/npu_thu.c -pthread -lm -o /tmp/npu_thu
#define NPU_FAKE
#include "../npu.c"
#include <assert.h>
#include <dirent.h>

static int fd_count(void) {
    DIR *dir = opendir("/proc/self/fd");
    assert(dir);
    int total = 0;
    while (readdir(dir)) total++;
    closedir(dir);
    return total;
}

static int fake(Npu *n) {
    if (n->driver) return NPU_DRIVER;
    if (!n->sync) return 0;
    int signal = eventfd(0,EFD_CLOEXEC|EFD_NONBLOCK);
    assert(signal>=0);
    int out = dup(signal);
    assert(out>=0);
    publish(n,out);
    int rc = await_fd(n->input,now_ms()+1000);
    if (!rc) assert(eventfd_write(signal,1)==0);
    close(signal);
    return rc;
}

int main(void) {
    int before = fd_count();
    NpuBackend b;
    assert(npu_probe(&b,1)==1 && !strcmp(b.reason,"không có"));
    Npu *n = NULL;
    assert(npu_build(&n,&b,NULL)==NPU_UNAVAILABLE && !n);
    n = allocate_job();
    assert(n);
    n->execute = fake;
    int out = 123;
    assert(npu_run(n,-2,&out,100)==NPU_INVALID && out==-1);
    assert(npu_run(n,-1,&out,0)==NPU_INVALID);
    assert(npu_finish(n,1)==NPU_INVALID);
    assert(npu_run(n,2147483647,&out,100)==NPU_FD);
    n->driver = n;
    assert(npu_run(n,-1,&out,1000)==NPU_DRIVER && out==-1);
    n->driver = NULL;
    int in = eventfd(1,EFD_CLOEXEC);
    assert(in>=0 && npu_run(n,in,&out,1000)==0 && out==-1);
    assert(fcntl(in,F_GETFD)>=0);
    close(in);
    n->sync = 1;
    for (int i=0; i<100; i++) {
        in = eventfd(0,EFD_CLOEXEC);
        assert(in>=0 && npu_run(n,in,&out,1000)==0 && out>=0 && out!=in);
        int other;
        assert(npu_run(n,-1,&other,100)==NPU_BUSY && other==-1);
        struct pollfd p = {out,POLLIN,0};
        assert(poll(&p,1,0)==0);
        if (!i) assert(npu_finish(n,5)==NPU_TIMEOUT);
        assert(eventfd_write(in,1)==0);
        close(in);
        assert(await_fd(out,now_ms()+1000)==0);
        assert(npu_finish(n,1000)==0);
        assert(fcntl(out,F_GETFD)>=0);
        close(out);
    }
    // Giải phóng khi còn việc: fd đã trao vẫn thuộc bên gọi.
    in = eventfd(0,EFD_CLOEXEC);
    assert(in>=0 && npu_run(n,in,&out,1000)==0 && out>=0);
    npu_free(n);
    assert(eventfd_write(in,1)==0);
    close(in);
    assert(await_fd(out,now_ms()+1000)==0);
    close(out);
    n = allocate_job();
    assert(n);
    n->execute = fake;
    in = eventfd(0,EFD_CLOEXEC);
    double t = now_ms();
    assert(npu_run(n,in,&out,20)==NPU_TIMEOUT && out==-1);
    assert(now_ms()-t < 500);
    close(in);
    npu_free(n);
    // Chủ có thể trả về trước khi luồng phụ thả tham chiếu cuối.
    for (int i=0; i<500 && fd_count()!=before; i++) usleep(1000);
    assert(fd_count()==before);
    puts("NPU fake OK");
    return 0;
}
