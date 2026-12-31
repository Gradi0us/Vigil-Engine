/* cc -std=c11 -D_GNU_SOURCE -O2 -Wall -Wextra -Werror -pthread tests/r34_reader.c */
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "../engine/vg_usb_reader.h"
#include <assert.h>
#include <stdio.h>
#include <sys/wait.h>

static void test_write(int fd, const void *data, size_t n) {
    const uint8_t *p = data;
    while (n) {
        ssize_t rc = write(fd, p, n);
        assert(rc > 0);
        p += rc;
        n -= (size_t)rc;
    }
}

static uint8_t token[32], snapshot[32];
static const uint64_t base = UINT64_C(0x100001234);
static uint8_t expected(uint64_t offset) { return (uint8_t)(offset % 251); }

static void put_row(int fd, const char *name, uint64_t size) {
    uint8_t row[10];
    vgu_put32(row, (uint32_t)size);
    vgu_put32(row + 4, (uint32_t)(size >> 32));
    row[8] = (uint8_t)strlen(name);
    row[9] = 0;
    test_write(fd, row, 10);
    test_write(fd, name, strlen(name));
}

static void make_index(int fd, const char *first) {
    assert(!ftruncate(fd, 0) && lseek(fd, 0, SEEK_SET) == 0);
    test_write(fd, "VGI1", 4);
    test_write(fd, snapshot, 32);
    test_write(fd, "\003\0\0\0", 4);
    put_row(fd, first, 0);
    put_row(fd, "b/game", base + VGU_CHUNK + 13);
    put_row(fd, "\xc3\xa9", 10);
}

static int accept_client(int server) {
    int conn = accept(server, NULL, NULL);
    assert(conn >= 0);
    return conn;
}

static void reply(int conn, uint64_t offset, uint32_t size, int mode) {
    uint8_t req[84], header[12] = "VGD1", block[8192];
    assert(recv(conn, req, sizeof(req), MSG_WAITALL) == (ssize_t)sizeof(req));
    assert(!memcmp(req, "VGR1", 4) && !memcmp(req + 4, token, 32));
    assert(!memcmp(req + 36, snapshot, 32));
    assert(vgu_u32(req + 68) == 1 && vgu_u32(req + 72) == (uint32_t)offset);
    assert(vgu_u32(req + 76) == offset >> 32 && vgu_u32(req + 80) == size);
    if (mode == 1) header[0] = 'X';
    if (mode == 2) header[4] = 1;
    vgu_put32(header + 8, mode == 3 ? size + 1 : mode == 2 ? 0 : size);
    test_write(conn, header, 3);
    test_write(conn, header + 3, 9);
    if (mode) return;
    while (size) {
        size_t len = size > sizeof(block) ? sizeof(block) : size;
        for (size_t i = 0; i < len; ++i) block[i] = expected(offset++);
        test_write(conn, block, len);
        size -= (uint32_t)len;
    }
}

static void mock(int server) {
    alarm(20);
    int conn = accept_client(server);
    reply(conn, base, VGU_CHUNK, 0);
    reply(conn, base + VGU_CHUNK, 13, 0);
    /* Child must use a different connection from its parent. */
    int child = accept_client(server);
    reply(child, 9, 1, 0);
    close(child);
    reply(conn, 7, 1, 0);
    close(conn);
    conn = accept_client(server);
    reply(conn, 3, 2, 0);
    reply(conn, 1, 1, 1);
    close(conn);
    for (int mode = 2; mode <= 3; ++mode) {
        conn = accept_client(server);
        reply(conn, 1, 1, mode);
        close(conn);
    }
    int clients[VGU_CHANNELS];
    for (int i = 0; i < VGU_CHANNELS; ++i) clients[i] = accept_client(server);
    for (int i = 0; i < VGU_CHANNELS; ++i) {
        reply(clients[i], 5, 16, 0);
        close(clients[i]);
    }
    close(server);
    _exit(0);
}

static void *worker(void *ignored) {
    (void)ignored;
    uint8_t out[16];
    assert(vgu_pread(1, out, sizeof(out), 5) == (ssize_t)sizeof(out));
    for (size_t i = 0; i < sizeof(out); ++i) assert(out[i] == expected(i + 5));
    return NULL;
}

static void check_exit(pid_t pid) {
    int status;
    assert(waitpid(pid, &status, 0) == pid && WIFEXITED(status) && WEXITSTATUS(status) == 0);
}

int main(void) {
    alarm(30);
    int server = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in addr = {0};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    socklen_t len = sizeof(addr);
    assert(server >= 0 && !bind(server, (struct sockaddr *)&addr, len));
    assert(!listen(server, 8) && !getsockname(server, (struct sockaddr *)&addr, &len));
    int port = ntohs(addr.sin_port);
    char index_path[] = "/tmp/vgu-index-XXXXXX", token_path[] = "/tmp/vgu-token-XXXXXX";
    int idx = mkstemp(index_path), key = mkstemp(token_path);
    assert(idx >= 0 && key >= 0);
    for (int i = 0; i < 32; ++i) { snapshot[i] = (uint8_t)i; token[i] = (uint8_t)(95 - i); }
    test_write(key, token, 31);
    make_index(idx, "A");
    assert(vgu_init(index_path, token_path, port) == -1 && errno == EINVAL);
    test_write(key, token + 31, 1);
    close(key);
    const char *bad[] = {"", "..", "a/../b", "/abs", "a/", "a//b", "a\\b", "a:b",
                         "a./b", "\xc0\x80", "\xed\xa0\x80", "\xf4\x90\x80\x80", "b/game", "z"};
    for (size_t i = 0; i < sizeof(bad)/sizeof(*bad); ++i) {
        make_index(idx, bad[i]);
        assert(vgu_init(index_path, token_path, port) == -1 && errno == EINVAL);
        assert(!vgu_count());
    }
    make_index(idx, "A");
    test_write(idx, "!", 1);
    assert(vgu_init(index_path, token_path, port) == -1);
    assert(!ftruncate(idx, 45));
    assert(vgu_init(index_path, token_path, port) == -1);
    make_index(idx, "A");
    close(idx);
    assert(vgu_init(index_path, token_path, 65536) == -1);
    assert(!vgu_init(index_path, token_path, port));
    assert(vgu_init(index_path, token_path, port) == -1 && errno == EALREADY);
    unlink(index_path);
    unlink(token_path);
    assert(vgu_count() == 3 && vgu_find("A") == 0 && vgu_find("b/game") == 1);
    assert(vgu_find("a") < 0 && errno == ENOENT && vgu_find("\xc3\xa9") == 2);
    assert(!strcmp(vgu_name(1), "b/game") && !vgu_name(-1) && !vgu_name(3));
    assert(vgu_size(1) == base + VGU_CHUNK + 13 && vgu_size(2) == 10);
    uint8_t *buf = malloc(VGU_CHUNK + 64);
    assert(buf);
    assert(vgu_pread(0, buf, 1, 0) == 0 && vgu_pread(1, buf, 3, UINT64_MAX) == 0);
    assert(vgu_pread(1, NULL, 0, 0) == 0 && vgu_pread(1, NULL, 1, 0) < 0 && errno == EFAULT);
    assert(vgu_pread(-1, buf, 1, 0) == -1 && errno == EINVAL);

    pid_t pid = fork();
    assert(pid >= 0);
    if (!pid) mock(server);
    close(server);
    memset(buf, 0xda, VGU_CHUNK + 64);
    assert(vgu_pread(1, buf, VGU_CHUNK + 64, base) == VGU_CHUNK + 13);
    for (unsigned i = 0; i < VGU_CHUNK + 13; ++i) assert(buf[i] == expected(base + i));
    assert(buf[VGU_CHUNK + 13] == 0xda);
    int fd = vgu_channels[0].fd;
    assert(fd >= 0 && (fcntl(fd, F_GETFD) & FD_CLOEXEC));
    pid_t child = fork();
    assert(child >= 0);
    if (!child) {
        assert(fcntl(fd, F_GETFD) < 0 && errno == EBADF);
        assert(vgu_pread(1, buf, 1, 9) == 1 && buf[0] == expected(9));
        _exit(0);
    }
    check_exit(child);
    assert(vgu_pread(1, buf, 1, 7) == 1 && buf[0] == expected(7));
    assert(vgu_pread(1, buf, 2, 3) == 2 && buf[1] == expected(4));
    assert(vgu_pread(1, buf, 1, 1) == -1 && errno == EPROTO);
    assert(vgu_pread(1, buf, 1, 1) == -1 && errno == EIO);
    assert(vgu_pread(1, buf, 1, 1) == -1 && errno == EPROTO);
    free(buf);
    pthread_t threads[VGU_CHANNELS];
    for (int i = 0; i < VGU_CHANNELS; ++i) assert(!pthread_create(threads + i, NULL, worker, NULL));
    for (int i = 0; i < VGU_CHANNELS; ++i) assert(!pthread_join(threads[i], NULL));
    check_exit(pid);
    puts("r34_reader: index, wire, EOF, reconnect, errors, fork and concurrency passed");
    return 0;
}
