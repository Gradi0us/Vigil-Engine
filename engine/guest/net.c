// Bài kiểm mạng, chỉ qua địa chỉ nội bộ. Chạy như một EXE Windows; mã thoát là số phép kiểm sai.
// Dịch: x86_64-w64-mingw32-gcc -O2 -static -s net.c -lws2_32 -lmswsock -liphlpapi -ldnsapi -lwinhttp -lwininet
#define _WIN32_WINNT 0x0A00
#include <winsock2.h>
#include <ws2tcpip.h>
#include <mswsock.h>
#include <iphlpapi.h>
#include <windns.h>
#include <winhttp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// wininet.h và winhttp.h không dùng chung được trong một tệp
typedef void *HNET;
__declspec(dllimport) HNET WINAPI InternetOpenA(LPCSTR, DWORD, LPCSTR, LPCSTR, DWORD);
__declspec(dllimport) HNET WINAPI InternetOpenUrlA(HNET, LPCSTR, LPCSTR, DWORD, DWORD, DWORD_PTR);
__declspec(dllimport) BOOL WINAPI InternetReadFile(HNET, void *, DWORD, DWORD *);
__declspec(dllimport) BOOL WINAPI InternetCloseHandle(HNET);
__declspec(dllimport) BOOL WINAPI HttpQueryInfoA(HNET, DWORD, void *, DWORD *, DWORD *);

static LONG fails, passed;
static void check(int ok, const char *what) {
    InterlockedIncrement(ok ? &passed : &fails);
    printf("%s %s\n", ok ? "ok " : "SAI", what); fflush(stdout);
}
#define ERR WSAGetLastError()
static double now(void) { LARGE_INTEGER f, t; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&t); return (double)t.QuadPart / f.QuadPart; }
static HANDLE go(LPTHREAD_START_ROUTINE f, void *p) { return CreateThread(NULL, 0, f, p, 0, NULL); }
static DWORD join(HANDLE h) { DWORD c = 99; WaitForSingleObject(h, 20000); GetExitCodeThread(h, &c); CloseHandle(h); return c; }

static struct sockaddr_in lo(int port) { struct sockaddr_in a = { 0 }; a.sin_family = AF_INET; a.sin_port = htons((u_short)port); a.sin_addr.s_addr = htonl(INADDR_LOOPBACK); return a; }
static int port_of(SOCKET s) { struct sockaddr_storage a; int n = sizeof a; return getsockname(s, (struct sockaddr *)&a, &n) ? -1 : ntohs(((struct sockaddr_in *)&a)->sin_port); }
static SOCKET listener(int *port) {
    SOCKET s = socket(AF_INET, SOCK_STREAM, 0); struct sockaddr_in a = lo(0);
    if (bind(s, (struct sockaddr *)&a, sizeof a) || listen(s, SOMAXCONN)) return INVALID_SOCKET;
    *port = port_of(s);
    return s;
}
static SOCKET dial(int port) { SOCKET s = socket(AF_INET, SOCK_STREAM, 0); struct sockaddr_in a = lo(port); if (connect(s, (struct sockaddr *)&a, sizeof a)) { closesocket(s); return INVALID_SOCKET; } return s; }
static void pair(SOCKET *a, SOCKET *b) { int port; SOCKET l = listener(&port); *a = dial(port); *b = accept(l, NULL, NULL); closesocket(l); }
static void nonblock(SOCKET s) { u_long on = 1; ioctlsocket(s, FIONBIO, &on); }

// ---- khởi động, địa chỉ, tên ----
static void t_basic(void) {
    WSADATA d;
    check(socket(AF_INET, SOCK_STREAM, 0) == INVALID_SOCKET && ERR == WSANOTINITIALISED, "chưa WSAStartup thì không có socket");
    check(!WSAStartup(MAKEWORD(2, 2), &d) && d.wVersion == 0x202 && d.wHighVersion == 0x202, "WSAStartup 2.2");
    check(htons(0x1234) == 0x3412 && ntohl(0x01020304) == 0x04030201, "đổi thứ tự byte");
    check(inet_addr("127.0.0.1") == 0x0100007f && inet_addr("x.y") == INADDR_NONE, "inet_addr");
    struct in6_addr six; char text[64]; WCHAR wide[64]; DWORD wl = 64;
    check(inet_pton(AF_INET6, "fe80::1:2", &six) == 1 && inet_ntop(AF_INET6, &six, text, sizeof text) && !strcmp(text, "fe80::1:2"), "inet_pton, inet_ntop IPv6");
    struct sockaddr_in a = lo(8080);
    check(!WSAAddressToStringW((struct sockaddr *)&a, sizeof a, NULL, wide, &wl) && !wcscmp(wide, L"127.0.0.1:8080") && wl == 15, "WSAAddressToString");
    struct sockaddr_in6 b; int bl = sizeof b; WCHAR in[] = L"[::1]:443";
    check(!WSAStringToAddressW(in, AF_INET6, NULL, (struct sockaddr *)&b, &bl) && ntohs(b.sin6_port) == 443 && b.sin6_family == 23, "WSAStringToAddress");
    struct addrinfo h = { 0 }, *r = NULL; h.ai_socktype = SOCK_STREAM; int v4 = 0, n = 0;
    check(!getaddrinfo("localhost", "80", &h, &r), "getaddrinfo localhost");
    for (struct addrinfo *p = r; p; p = p->ai_next, n++) if (p->ai_family == AF_INET) { struct sockaddr_in *s = (void *)p->ai_addr; v4 = s->sin_addr.s_addr == htonl(INADDR_LOOPBACK) && ntohs(s->sin_port) == 80 && p->ai_addrlen == 16; }
    check(v4 && n <= 2, "localhost có 127.0.0.1:80"); freeaddrinfo(r);
    ADDRINFOW *w = NULL; check(!GetAddrInfoW(L"127.0.0.1", L"https", NULL, &w) && w && ntohs(((struct sockaddr_in *)w->ai_addr)->sin_port) == 443, "GetAddrInfoW, tên dịch vụ"); if (w) FreeAddrInfoW(w);
    h.ai_flags = AI_NUMERICHOST; check(getaddrinfo("khong-phai-so", NULL, &h, &r) == WSAHOST_NOT_FOUND, "AI_NUMERICHOST từ chối tên");
    char me[64]; struct hostent *e;
    check(!gethostname(me, sizeof me) && me[0], "gethostname");
    e = gethostbyname("localhost"); check(e && e->h_length == 4 && *(u_long *)e->h_addr_list[0] == htonl(INADDR_LOOPBACK), "gethostbyname");
    e = gethostbyname(me); check(e && e->h_addr_list[0], "tên máy mình có địa chỉ");
    char host[64], serv[16]; check(!getnameinfo((struct sockaddr *)&a, sizeof a, host, sizeof host, serv, sizeof serv, NI_NUMERICHOST | NI_NUMERICSERV) && !strcmp(host, "127.0.0.1") && !strcmp(serv, "8080"), "getnameinfo");
    struct servent *sv = getservbyname("http", "tcp"); check(sv && ntohs(sv->s_port) == 80 && !strcmp(sv->s_proto, "tcp"), "getservbyname");
    WSAPROTOCOL_INFOW info[8]; DWORD len = sizeof info; int want[] = { IPPROTO_TCP, 0 }; n = WSAEnumProtocolsW(want, info, &len);
    check(n >= 1 && info[0].iProtocol == IPPROTO_TCP && info[0].dwServiceFlags1 & XP1_IFS_HANDLES, "WSAEnumProtocols");
}

// ---- TCP chặn ----
static DWORD WINAPI echo_one(void *p) { SOCKET s = (SOCKET)p; char b[4096]; int n; while ((n = recv(s, b, sizeof b, 0)) > 0) if (send(s, b, n, 0) != n) break; shutdown(s, SD_SEND); closesocket(s); return (DWORD)n; }
static DWORD WINAPI echo_server(void *p) { for (;;) { SOCKET s = accept((SOCKET)p, NULL, NULL); if (s == INVALID_SOCKET) return ERR; CloseHandle(go(echo_one, (void *)s)); } }
typedef struct { int port, bytes; } Client;
static DWORD WINAPI echo_client(void *p) {
    Client *k = p; SOCKET s = dial(k->port); unsigned char out[7000], in[7000]; int bad = s == INVALID_SOCKET;
    for (int done = 0, r = 1; !bad && done < k->bytes; r++) {
        int n = 1 + r * 997 % (int)sizeof out, got = 0; for (int i = 0; i < n; i++) out[i] = (unsigned char)(i * 7 + r);
        if (send(s, (char *)out, n, 0) != n) bad = 1;
        while (!bad && got < n) { int g = recv(s, (char *)in + got, n - got, 0); if (g <= 0) bad = 1; else got += g; }
        if (!bad && memcmp(in, out, n)) bad = 1;
        done += n;
    }
    shutdown(s, SD_SEND); char c; if (recv(s, &c, 1, 0) != 0) bad = 1;
    closesocket(s);
    return (DWORD)bad;
}
static DWORD WINAPI blocked_accept(void *p) { return accept((SOCKET)p, NULL, NULL) == INVALID_SOCKET ? (DWORD)ERR : 0; }
static DWORD WINAPI send_later(void *p) { Sleep(60); send((SOCKET)p, "0123456789", 10, 0); Sleep(60); send((SOCKET)p, "abcdefghij", 10, 0); return 0; }
static void t_tcp(void) {
    int port; SOCKET l = listener(&port); check(l != INVALID_SOCKET && port > 0, "mở cổng nghe");
    HANDLE srv = go(echo_server, (void *)l), h[4]; Client k = { port, 200000 }; DWORD bad = 0; double t = now();
    for (int i = 0; i < 4; i++) h[i] = go(echo_client, &k);
    for (int i = 0; i < 4; i++) bad |= join(h[i]);
    check(!bad, "bốn luồng vọng TCP, đúng từng byte"); printf("    %.1f MB/s hai chiều\n", 4 * 2 * k.bytes / (now() - t) / 1e6);
    Sleep(10); closesocket(l); DWORD e = join(srv); check(e == WSAEINTR || e == WSAENOTSOCK, "closesocket cắt ngang accept");
    SOCKET s = dial(port); check(s == INVALID_SOCKET && ERR == WSAECONNREFUSED, "nối vào cổng đóng");
    SOCKET a, b; pair(&a, &b); char buf[32]; DWORD ms = 80;
    setsockopt(a, SOL_SOCKET, SO_RCVTIMEO, (char *)&ms, sizeof ms); t = now(); int r = recv(a, buf, 32, 0); t = now() - t;
    check(r == SOCKET_ERROR && ERR == WSAETIMEDOUT && t > 0.07 && t < 1, "SO_RCVTIMEO tính bằng mili giây");
    ms = 0; setsockopt(a, SOL_SOCKET, SO_RCVTIMEO, (char *)&ms, sizeof ms);
    srv = go(send_later, (void *)b); check(recv(a, buf, 20, MSG_WAITALL) == 20 && !memcmp(buf, "0123456789abcdefghij", 20), "MSG_WAITALL đợi đủ"); join(srv);
    send(b, "xyz", 3, 0); u_long left = 0; Sleep(5); check(recv(a, buf, 32, MSG_PEEK) == 3 && !ioctlsocket(a, FIONREAD, &left) && left == 3 && recv(a, buf, 32, 0) == 3, "MSG_PEEK và FIONREAD");
    nonblock(a); check(recv(a, buf, 32, 0) == SOCKET_ERROR && ERR == WSAEWOULDBLOCK, "không chặn thì WSAEWOULDBLOCK");
    struct sockaddr_in x; int xl = sizeof x; check(!getpeername(a, (struct sockaddr *)&x, &xl) && xl == 16 && x.sin_family == AF_INET && ntohs(x.sin_port) == port_of(b), "getpeername");
    shutdown(a, SD_SEND); check(send(a, "x", 1, 0) == SOCKET_ERROR && ERR == WSAESHUTDOWN, "gửi sau shutdown"); check(recv(b, buf, 32, 0) == 0, "đầu kia thấy kết thúc");
    int v = 0, vl = sizeof v; BOOL one = TRUE; char small = 1; struct linger lg = { 1, 0 };
    check(!setsockopt(b, IPPROTO_TCP, TCP_NODELAY, &small, 1) && !getsockopt(b, IPPROTO_TCP, TCP_NODELAY, (char *)&v, &vl) && v == 1, "TCP_NODELAY với BOOL một byte");
    vl = sizeof v; check(!getsockopt(b, SOL_SOCKET, SO_TYPE, (char *)&v, &vl) && v == SOCK_STREAM && !setsockopt(b, SOL_SOCKET, SO_KEEPALIVE, (char *)&one, sizeof one), "SO_TYPE, SO_KEEPALIVE");
    vl = sizeof v; v = 100000; setsockopt(b, SOL_SOCKET, SO_RCVBUF, (char *)&v, 4); v = 0; check(!getsockopt(b, SOL_SOCKET, SO_RCVBUF, (char *)&v, &vl) && v == 100000, "SO_RCVBUF đọc lại đúng số đã đặt");
    closesocket(a); closesocket(b); pair(&a, &b);
    setsockopt(a, SOL_SOCKET, SO_LINGER, (char *)&lg, sizeof lg); closesocket(a); Sleep(5);
    check(recv(b, buf, 32, 0) == SOCKET_ERROR && ERR == WSAECONNRESET, "SO_LINGER 0 cắt kết nối"); closesocket(b);
    check(recv(b, buf, 1, 0) == SOCKET_ERROR && ERR == WSAENOTSOCK && closesocket(b) == SOCKET_ERROR, "socket đã đóng");
    l = listener(&port); a = dial(port); b = accept(l, NULL, NULL); closesocket(b); closesocket(a); closesocket(l); Sleep(5); // b đóng trước nên cổng nằm ở TIME_WAIT
    struct sockaddr_in at = lo(port); l = socket(AF_INET, SOCK_STREAM, 0); check(!bind(l, (struct sockaddr *)&at, sizeof at) && !listen(l, 5), "dùng lại cổng đang ở TIME_WAIT");
    s = socket(AF_INET, SOCK_STREAM, 0); check(bind(s, (struct sockaddr *)&at, sizeof at) == SOCKET_ERROR && ERR == WSAEADDRINUSE, "cổng đang dùng thì WSAEADDRINUSE"); closesocket(s);
    HANDLE w = go(blocked_accept, (void *)l); Sleep(30); closesocket(l); DWORD code = join(w); check(code == WSAEINTR || code == WSAENOTSOCK, "accept đang chờ dậy khi socket đóng");
}

// ---- select, WSAPoll, nối không chặn ----
static void t_select(void) {
    SOCKET a, b; pair(&a, &b); fd_set r, w, x; struct timeval z = { 0, 0 }, t50 = { 0, 50000 }; char buf[8];
    FD_ZERO(&r); FD_SET(a, &r); FD_SET(b, &r); double t = now(); int n = select(0, &r, NULL, NULL, &t50); t = now() - t; check(n == 0 && r.fd_count == 0 && t > 0.045, "select hết giờ, tập rỗng");
    send(b, "hi", 2, 0); FD_ZERO(&r); FD_ZERO(&w); FD_SET(b, &r); FD_SET(a, &r); FD_SET(a, &w); n = select(0, &r, &w, NULL, NULL); check(n == 2 && r.fd_count == 1 && r.fd_array[0] == a && FD_ISSET(a, &w), "select đọc và ghi");
    WSAPOLLFD p[3] = { { a, POLLRDNORM | POLLWRNORM, 0 }, { b, POLLRDNORM, 0 }, { (SOCKET)0x5554, POLLRDNORM, 0 } };
    n = WSAPoll(p, 2, 0); check(n == 1 && p[0].revents == (POLLRDNORM | POLLWRNORM) && !p[1].revents, "WSAPoll"); n = WSAPoll(p + 2, 1, 0); check(n == SOCKET_ERROR && WSAGetLastError() == WSAENOTSOCK && p[2].revents == POLLNVAL, "WSAPoll với handle sai");
    recv(a, buf, 8, 0); closesocket(b); p[0].events = POLLRDNORM; n = WSAPoll(p, 1, 1000); check(n == 1 && p[0].revents & (POLLHUP | POLLRDNORM), "WSAPoll thấy đầu kia đóng"); closesocket(a);
    int port; SOCKET l = listener(&port), s = socket(AF_INET, SOCK_STREAM, 0); struct sockaddr_in at = lo(port); nonblock(s);
    FD_ZERO(&w); FD_SET(s, &w); n = select(0, NULL, &w, NULL, &z); check(n == 0, "ổ chưa nối thì chưa ghi được");
    n = connect(s, (struct sockaddr *)&at, sizeof at); check(n == SOCKET_ERROR && ERR == WSAEWOULDBLOCK, "nối không chặn báo WOULDBLOCK");
    FD_ZERO(&w); FD_SET(s, &w); FD_ZERO(&x); FD_SET(s, &x); struct timeval t2 = { 2, 0 }; n = select(0, NULL, &w, &x, &t2); check(n == 1 && FD_ISSET(s, &w), "nối xong thì ghi được");
    check(connect(s, (struct sockaddr *)&at, sizeof at) == SOCKET_ERROR && ERR == WSAEISCONN, "nối lần nữa báo WSAEISCONN"); closesocket(s); closesocket(l);
    s = socket(AF_INET, SOCK_STREAM, 0); nonblock(s); connect(s, (struct sockaddr *)&at, sizeof at); FD_ZERO(&w); FD_SET(s, &w); FD_ZERO(&x); FD_SET(s, &x); t2.tv_sec = 2; n = select(0, NULL, &w, &x, &t2);
    int e = 0, el = sizeof e; getsockopt(s, SOL_SOCKET, SO_ERROR, (char *)&e, &el); check(n == 1 && !FD_ISSET(s, &w) && FD_ISSET(s, &x) && e == WSAECONNREFUSED, "nối hỏng báo ở tập ngoại lệ"); closesocket(s);
}

// ---- WSAEventSelect ----
static void t_events(void) {
    char name[96];
    snprintf(name, sizeof name, "Local\\VigilNet-%lu", (unsigned long)GetCurrentProcessId());
    HANDLE mixed[2] = { WSACreateEvent(), CreateEventA(NULL, TRUE, FALSE, name) };
    HANDLE second = OpenEventA(EVENT_MODIFY_STATE | SYNCHRONIZE, FALSE, name);
    check(mixed[0] && mixed[1] && second, "named event handles");
    check(WSASetEvent(second) && WSAWaitForMultipleEvents(2, mixed, FALSE, 50, FALSE) == WSA_WAIT_EVENT_0 + 1,
          "Winsock observes named Win32 event in mixed set");
    check(WSASetEvent(mixed[0]) && WSAWaitForMultipleEvents(2, mixed, TRUE, 50, FALSE) == WSA_WAIT_EVENT_0,
          "Winsock mixed wait-all");
    check(WSAResetEvent(second) && WSAWaitForMultipleEvents(1, mixed + 1, FALSE, 0, FALSE) == WSA_WAIT_TIMEOUT,
          "Winsock reset propagates through named event");
    if (second) CloseHandle(second);
    if (mixed[1]) CloseHandle(mixed[1]);
    if (mixed[0]) WSACloseEvent(mixed[0]);

    int port; SOCKET l = listener(&port), s = socket(AF_INET, SOCK_STREAM, 0); struct sockaddr_in at = lo(port); WSAEVENT el = WSACreateEvent(), es = WSACreateEvent(); WSANETWORKEVENTS ne; char buf[64];
    check(!WSAEventSelect(l, el, FD_ACCEPT) && !WSAEventSelect(s, es, FD_CONNECT | FD_READ | FD_WRITE | FD_CLOSE), "WSAEventSelect");
    connect(s, (struct sockaddr *)&at, sizeof at);
    check(WSAWaitForMultipleEvents(1, &el, FALSE, 2000, FALSE) == WSA_WAIT_EVENT_0 && !WSAEnumNetworkEvents(l, el, &ne) && ne.lNetworkEvents == FD_ACCEPT && !ne.iErrorCode[FD_ACCEPT_BIT], "FD_ACCEPT");
    SOCKET p = accept(l, NULL, NULL); WSAEventSelect(p, NULL, 0); int got = 0;
    for (int i = 0; i < 10 && (got & (FD_CONNECT | FD_WRITE)) != (FD_CONNECT | FD_WRITE); i++) { WSAWaitForMultipleEvents(1, &es, FALSE, 200, FALSE); WSAEnumNetworkEvents(s, es, &ne); got |= ne.lNetworkEvents; }
    check(got == (FD_CONNECT | FD_WRITE), "FD_CONNECT rồi FD_WRITE"); check(WSAWaitForMultipleEvents(1, &es, FALSE, 20, FALSE) == WSA_WAIT_TIMEOUT, "hết tin thì event tắt");
    send(p, "abcdef", 6, 0); WSAWaitForMultipleEvents(1, &es, FALSE, 2000, FALSE); WSAEnumNetworkEvents(s, es, &ne); check(ne.lNetworkEvents == FD_READ, "FD_READ");
    check(WSAWaitForMultipleEvents(1, &es, FALSE, 20, FALSE) == WSA_WAIT_TIMEOUT, "chưa đọc thì không báo lại");
    recv(s, buf, 3, 0); check(WSAWaitForMultipleEvents(1, &es, FALSE, 1000, FALSE) == WSA_WAIT_EVENT_0, "đọc một phần thì báo tiếp"); recv(s, buf, 60, 0); WSAEnumNetworkEvents(s, es, &ne);
    send(p, "z", 1, 0); closesocket(p); WSAWaitForMultipleEvents(1, &es, FALSE, 2000, FALSE); Sleep(5); WSAEnumNetworkEvents(s, es, &ne); check(ne.lNetworkEvents == FD_READ, "còn dữ liệu thì chưa báo FD_CLOSE");
    recv(s, buf, 60, 0); WSAWaitForMultipleEvents(1, &es, FALSE, 2000, FALSE); WSAEnumNetworkEvents(s, es, &ne); check(ne.lNetworkEvents == FD_CLOSE && !ne.iErrorCode[FD_CLOSE_BIT], "đọc hết mới báo FD_CLOSE");
    u_long off = 0; check(ioctlsocket(s, FIONBIO, &off) == SOCKET_ERROR && ERR == WSAEINVAL, "đang chọn event thì không về chế độ chặn được");
    closesocket(s); closesocket(l); WSACloseEvent(el); WSACloseEvent(es);
}

// ---- chồng lấp: event, thủ tục hoàn tất, hủy ----
static volatile LONG routine_hits; static DWORD routine_err, routine_n;
static void CALLBACK routine(DWORD err, DWORD n, LPWSAOVERLAPPED ov, DWORD flags) { (void)ov; (void)flags; routine_err = err; routine_n = n; routine_hits++; }
static void t_overlapped(void) {
    SOCKET a, b; pair(&a, &b); char buf[64], x[8], y[8]; WSABUF v = { 64, buf }, two[2] = { { 3, x }, { 5, y } }; DWORD n = 0, fl = 0; WSAOVERLAPPED ov = { 0 }; ov.hEvent = WSACreateEvent();
    int r = WSARecv(a, &v, 1, &n, &fl, &ov, NULL); check(r == SOCKET_ERROR && ERR == WSA_IO_PENDING && !HasOverlappedIoCompleted(&ov), "WSARecv treo");
    check(!WSAGetOverlappedResult(a, &ov, &n, FALSE, &fl) && ERR == WSA_IO_INCOMPLETE, "chưa xong"); send(b, "hello", 5, 0);
    check(WaitForSingleObject(ov.hEvent, 2000) == 0 && WSAGetOverlappedResult(a, &ov, &n, FALSE, &fl) && n == 5 && !memcmp(buf, "hello", 5), "event báo khi có dữ liệu");
    send(b, "12345678", 8, 0); Sleep(5); fl = 0; r = WSARecv(a, two, 2, &n, &fl, &ov, NULL); check(!r && n == 8 && !memcmp(x, "123", 3) && !memcmp(y, "45678", 5) && WaitForSingleObject(ov.hEvent, 0) == 0, "có sẵn thì xong ngay, hai bộ đệm");
    WSAOVERLAPPED o2 = { 0 }; fl = 0; WSARecv(a, &v, 1, NULL, &fl, &o2, routine); send(b, "apc", 3, 0); Sleep(30); check(!routine_hits, "thủ tục hoàn tất chờ luồng nghỉ kiểu báo được");
    check(SleepEx(2000, TRUE) == WAIT_IO_COMPLETION && routine_hits == 1 && routine_n == 3 && !routine_err, "thủ tục hoàn tất");
    fl = 0; WSARecv(a, &v, 1, NULL, &fl, &ov, NULL); closesocket(a); check(WaitForSingleObject(ov.hEvent, 2000) == 0 && ov.Internal == 0xC0000241, "đóng socket thì lượt treo bị hủy");
    closesocket(b); WSACloseEvent(ov.hEvent);
    pair(&a, &b); size_t big = 8 << 20; char *p = malloc(big), *q = malloc(big); for (size_t i = 0; i < big; i++) p[i] = (char)(i * 31 >> 7);
    WSABUF s = { (ULONG)big, p }; memset(&ov, 0, sizeof ov); ov.hEvent = WSACreateEvent(); r = WSASend(a, &s, 1, &n, 0, &ov, NULL); check(r == SOCKET_ERROR && ERR == WSA_IO_PENDING, "gửi 8 MB phải treo");
    size_t got = 0; while (got < big) { int k = recv(b, q + got, (int)(big - got), 0); if (k <= 0) break; got += (size_t)k; }
    check(got == big && !memcmp(p, q, big) && WSAGetOverlappedResult(a, &ov, &n, TRUE, &fl) && n == big, "8 MB tới đủ, báo đủ số byte"); free(p); free(q); closesocket(a); closesocket(b); WSACloseEvent(ov.hEvent);
}

// ---- cổng hoàn tất, AcceptEx, ConnectEx ----
enum { CONNS = 32, ROUNDS = 40 };
typedef struct { OVERLAPPED ov; int op; SOCKET s; char buf[600]; WSABUF w; int left; } Conn;
static HANDLE iocp; static LPFN_ACCEPTEX accept_ex; static LPFN_CONNECTEX connect_ex; static LPFN_GETACCEPTEXSOCKADDRS accept_addrs; static volatile LONG echoed;
static void *ext(SOCKET s, GUID g) { void *f = NULL; DWORD n; WSAIoctl(s, SIO_GET_EXTENSION_FUNCTION_POINTER, &g, sizeof g, &f, sizeof f, &n, NULL, NULL); return f; }
static void post_recv(Conn *k) { DWORD fl = 0; memset(&k->ov, 0, sizeof k->ov); k->op = 1; k->w.buf = k->buf; k->w.len = sizeof k->buf; if (WSARecv(k->s, &k->w, 1, NULL, &fl, &k->ov, NULL) && ERR != WSA_IO_PENDING) k->op = 9; }
static DWORD WINAPI iocp_worker(void *p) {
    DWORD n; ULONG_PTR key; OVERLAPPED *ov; SOCKET l = (SOCKET)p;
    for (;;) {
        BOOL ok = GetQueuedCompletionStatus(iocp, &n, &key, &ov, 10000);
        if (!ov) return key == 77 ? 0 : 1;
        Conn *k = CONTAINING_RECORD(ov, Conn, ov);
        if (k->op == 0) { // AcceptEx xong, dữ liệu đầu đã nằm trong buf
            if (!ok) return 2;
            setsockopt(k->s, SOL_SOCKET, SO_UPDATE_ACCEPT_CONTEXT, (char *)&l, sizeof l); CreateIoCompletionPort((HANDLE)k->s, iocp, 1, 0);
        }
        if (k->op == 2) { post_recv(k); continue; }
        if (!ok || !n) { closesocket(k->s); InterlockedDecrement(&echoed); continue; }
        memset(&k->ov, 0, sizeof k->ov); k->op = 2; k->w.buf = k->buf; k->w.len = n; if (WSASend(k->s, &k->w, 1, NULL, 0, &k->ov, NULL) && ERR != WSA_IO_PENDING) return 3;
    }
}
static DWORD WINAPI iocp_client(void *p) {
    int port = (int)(INT_PTR)p, bad = 0; SOCKET s = socket(AF_INET, SOCK_STREAM, 0); struct sockaddr_in any = lo(0), at = lo(port); DWORD n = 0, fl; char out[512], in[512];
    WSAOVERLAPPED ov = { 0 }; ov.hEvent = WSACreateEvent(); memset(out, 'q', sizeof out);
    if (bind(s, (struct sockaddr *)&any, sizeof any)) bad = 1;
    if (!connect_ex(s, (struct sockaddr *)&at, sizeof at, out, 100, &n, &ov) && ERR != ERROR_IO_PENDING) bad = 1;
    if (!WSAGetOverlappedResult(s, &ov, &n, TRUE, &fl) || n != 100) bad = 1;
    setsockopt(s, SOL_SOCKET, SO_UPDATE_CONNECT_CONTEXT, NULL, 0); if (recv(s, in, 100, MSG_WAITALL) != 100 || memcmp(in, out, 100)) bad = 1;
    for (int i = 0; i < ROUNDS && !bad; i++) { int len = 1 + i * 13 % 512; memset(out, 'a' + i % 26, len); if (send(s, out, len, 0) != len || recv(s, in, len, MSG_WAITALL) != len || memcmp(in, out, len)) bad = 1; }
    closesocket(s); WSACloseEvent(ov.hEvent);
    return (DWORD)bad;
}
static void t_iocp(void) {
    int port; SOCKET l = listener(&port); accept_ex = ext(l, (GUID)WSAID_ACCEPTEX); connect_ex = ext(l, (GUID)WSAID_CONNECTEX); accept_addrs = ext(l, (GUID)WSAID_GETACCEPTEXSOCKADDRS);
    check(accept_ex && connect_ex && accept_addrs, "lấy hàm mở rộng qua WSAIoctl"); if (!accept_ex || !connect_ex) return;
    iocp = CreateIoCompletionPort(INVALID_HANDLE_VALUE, NULL, 0, 0); CreateIoCompletionPort((HANDLE)l, iocp, 5, 0);
    Conn *k = calloc(CONNS, sizeof *k); HANDLE w[3], h[CONNS]; DWORD bad = 0, n; echoed = CONNS;
    for (int i = 0; i < CONNS; i++) { k[i].s = socket(AF_INET, SOCK_STREAM, 0); if (!accept_ex(l, k[i].s, k[i].buf, 100, 64, 64, &n, &k[i].ov) && ERR != ERROR_IO_PENDING) bad = 1; }
    check(!bad, "treo 32 lượt AcceptEx"); for (int i = 0; i < 3; i++) w[i] = go(iocp_worker, (void *)l);
    double t = now(); for (int i = 0; i < CONNS; i++) h[i] = go(iocp_client, (void *)(INT_PTR)port);
    for (int i = 0; i < CONNS; i++) bad |= join(h[i]);
    t = now() - t; check(!bad, "32 kết nối vọng qua cổng hoàn tất"); printf("    %.0f lượt mỗi giây\n", CONNS * ROUNDS / t);
    for (int i = 0; i < 100 && echoed; i++) Sleep(10); check(!echoed, "mọi kết nối đều thấy đầu kia đóng");
    for (int i = 0; i < 3; i++) PostQueuedCompletionStatus(iocp, 0, 77, NULL); for (int i = 0; i < 3; i++) bad |= join(w[i]); check(!bad, "luồng phục vụ dừng sạch");
    char ab[256]; OVERLAPPED ov = { 0 }; ov.hEvent = CreateEventA(NULL, TRUE, FALSE, NULL); SOCKET s = socket(AF_INET, SOCK_STREAM, 0), c = 0; struct sockaddr *la = NULL, *ra = NULL; int ll = 0, rl = 0; ULONG_PTR key; OVERLAPPED *po;
    accept_ex(l, s, ab, 0, 64, 64, &n, &ov); c = dial(port); check(WaitForSingleObject(ov.hEvent, 2000) == 0, "AcceptEx không chờ dữ liệu"); accept_addrs(ab, 0, 64, 64, &la, &ll, &ra, &rl);
    check(ll == 16 && rl == 16 && ntohs(((struct sockaddr_in *)la)->sin_port) == port && ntohs(((struct sockaddr_in *)ra)->sin_port) == port_of(c), "GetAcceptExSockaddrs");
    GetQueuedCompletionStatus(iocp, &n, &key, &po, 100); closesocket(s); closesocket(c); closesocket(l); CloseHandle(iocp); CloseHandle(ov.hEvent); free(k);
}

// ---- đọc ghi chồng lấp báo về pool luồng; hủy; giết luồng đang chặn ----
static volatile LONG tp_hits, tp_bytes, bound_hits; static volatile ULONG tp_err;
static void CALLBACK on_io(PTP_CALLBACK_INSTANCE i, void *ctx, void *ov, ULONG err, ULONG_PTR n, PTP_IO io) { (void)i; (void)ov; (void)io; tp_err = err; InterlockedExchangeAdd(&tp_bytes, (LONG)n); InterlockedIncrement((LONG *)ctx); }
static void CALLBACK on_bound(DWORD err, DWORD n, OVERLAPPED *ov) { (void)ov; if (!err && n == 4) InterlockedIncrement(&bound_hits); }
static DWORD WINAPI stuck_recv(void *p) { char c; return (DWORD)recv((SOCKET)p, &c, 1, 0); }
static void t_poolio(void) {
    SOCKET a, b; pair(&a, &b); char buf[16]; WSABUF v = { 16, buf }; DWORD fl = 0; OVERLAPPED ov = { 0 };
    PTP_IO io = CreateThreadpoolIo((HANDLE)a, on_io, (void *)&tp_hits, NULL); check(io != NULL, "CreateThreadpoolIo"); if (!io) return;
    StartThreadpoolIo(io); WSARecv(a, &v, 1, NULL, &fl, &ov, NULL); send(b, "abc", 3, 0); WaitForThreadpoolIoCallbacks(io, FALSE); check(tp_hits == 1 && tp_bytes == 3 && !tp_err, "callback của TP_IO");
    StartThreadpoolIo(io); fl = 0; memset(&ov, 0, sizeof ov); WSARecv(a, &v, 1, NULL, &fl, &ov, NULL); check(CancelIoEx((HANDLE)a, &ov), "CancelIoEx trên socket"); WaitForThreadpoolIoCallbacks(io, FALSE); check(tp_hits == 2 && tp_err == ERROR_OPERATION_ABORTED, "lượt bị hủy báo ERROR_OPERATION_ABORTED");
    CloseThreadpoolIo(io); closesocket(a); closesocket(b);
    pair(&a, &b); memset(&ov, 0, sizeof ov); fl = 0; check(BindIoCompletionCallback((HANDLE)a, on_bound, 0) && WSARecv(a, &v, 1, NULL, &fl, &ov, NULL) == SOCKET_ERROR, "BindIoCompletionCallback"); send(b, "four", 4, 0); for (int i = 0; i < 400 && !bound_hits; i++) Sleep(5); check(bound_hits == 1, "callback kiểu cũ"); closesocket(a); closesocket(b);
    pair(&a, &b); HANDLE h = go(stuck_recv, (void *)a); Sleep(20); DWORD c = 0; TerminateThread(h, 7); check(WaitForSingleObject(h, 3000) == 0 && GetExitCodeThread(h, &c) && c == 7, "giết luồng đang chặn trong recv"); CloseHandle(h); Sleep(20);
    send(b, "s", 1, 0); check(recv(a, buf, 1, 0) == 1, "socket vẫn dùng được sau đó"); closesocket(a); closesocket(b);
}

// ---- UDP và IPv6 ----
static void t_udp(void) {
    SOCKET a = socket(AF_INET, SOCK_DGRAM, 0), b = socket(AF_INET, SOCK_DGRAM, 0); struct sockaddr_in at = lo(0), from; int fl = sizeof from; char buf[64]; DWORD ms = 1000;
    bind(a, (struct sockaddr *)&at, sizeof at); at = lo(port_of(a)); setsockopt(a, SOL_SOCKET, SO_RCVTIMEO, (char *)&ms, 4);
    check(sendto(b, "gói tin", 9, 0, (struct sockaddr *)&at, sizeof at) == 9 && recvfrom(a, buf, sizeof buf, 0, (struct sockaddr *)&from, &fl) == 9 && fl == 16 && ntohs(from.sin_port) == port_of(b), "UDP và địa chỉ người gửi");
    sendto(b, "0123456789", 10, 0, (struct sockaddr *)&at, sizeof at); check(recvfrom(a, buf, 4, 0, NULL, NULL) == SOCKET_ERROR && ERR == WSAEMSGSIZE && !memcmp(buf, "0123", 4), "gói dài hơn bộ đệm: WSAEMSGSIZE");
    struct sockaddr_in dead = at; setsockopt(b, SOL_SOCKET, SO_RCVTIMEO, (char *)&ms, 4); closesocket(a);
    sendto(b, "x", 1, 0, (struct sockaddr *)&dead, sizeof dead); check(recvfrom(b, buf, 4, 0, NULL, NULL) == SOCKET_ERROR && ERR == WSAECONNRESET, "cổng đích đóng: WSAECONNRESET");
    BOOL off = FALSE; DWORD n; ms = 50; setsockopt(b, SOL_SOCKET, SO_RCVTIMEO, (char *)&ms, 4); WSAIoctl(b, _WSAIOW(IOC_VENDOR, 12), &off, sizeof off, NULL, 0, &n, NULL, NULL);
    sendto(b, "x", 1, 0, (struct sockaddr *)&dead, sizeof dead); check(recvfrom(b, buf, 4, 0, NULL, NULL) == SOCKET_ERROR && ERR == WSAETIMEDOUT, "tắt SIO_UDP_CONNRESET thì im"); closesocket(b);
    SOCKET s = socket(AF_INET6, SOCK_STREAM, 0); struct sockaddr_in6 six = { 0 }; six.sin6_family = AF_INET6; six.sin6_addr.s6_addr[15] = 1; int v = 0, vl = sizeof v;
    if (s == INVALID_SOCKET || bind(s, (struct sockaddr *)&six, sizeof six)) { printf("    máy không có IPv6 nội bộ, bỏ qua\n"); return; }
    getsockopt(s, IPPROTO_IPV6, IPV6_V6ONLY, (char *)&v, &vl); check(v == 1, "IPv6 mặc định không nhận IPv4");
    listen(s, 5); six.sin6_port = htons((u_short)port_of(s)); SOCKET c = socket(AF_INET6, SOCK_STREAM, 0); int r = connect(c, (struct sockaddr *)&six, sizeof six); struct sockaddr_in6 who; int wl = sizeof who; SOCKET p = accept(s, (struct sockaddr *)&who, &wl);
    check(!r && p != INVALID_SOCKET && wl == 28 && who.sin6_family == 23 && who.sin6_addr.s6_addr[15] == 1, "TCP qua ::1"); closesocket(p); closesocket(c); closesocket(s);
}

// ---- thông điệp cửa sổ ----
static void t_async(void) {
    HWND w = CreateWindowExA(0, "STATIC", "", 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, NULL, NULL); if (!w) { printf("    không có cửa sổ, bỏ qua WSAAsyncSelect\n"); return; }
    SOCKET a, b; pair(&a, &b); check(!WSAAsyncSelect(a, w, WM_USER + 5, FD_READ | FD_CLOSE), "WSAAsyncSelect"); send(b, "tin", 3, 0); closesocket(b);
    int seen = 0, order = 0; char buf[8]; MSG m;
    for (double t = now(); now() - t < 3 && seen != (FD_READ | FD_CLOSE);) {
        if (!PeekMessageA(&m, w, WM_USER + 5, WM_USER + 5, PM_REMOVE)) { Sleep(1); continue; }
        int e = WSAGETSELECTEVENT(m.lParam); if (m.wParam != (WPARAM)a) order = 1; if (e == FD_READ) { if (recv(a, buf, 8, 0) != 3) order = 1; } else if (!(seen & FD_READ)) order = 1;
        seen |= e;
    }
    check(seen == (FD_READ | FD_CLOSE) && !order, "tin FD_READ rồi FD_CLOSE tới cửa sổ"); closesocket(a); DestroyWindow(w);
}

// ---- HTTP với một máy chủ nhỏ ngay trong bài ----
static DWORD WINAPI http_server(void *p) {
    SOCKET l = (SOCKET)p;
    for (;;) {
        SOCKET s = accept(l, NULL, NULL); char q[4096]; int n = 0, k; if (s == INVALID_SOCKET) return 0;
        while (n < 4000 && (k = recv(s, q + n, 4000 - n, 0)) > 0) { q[n += k] = 0; if (strstr(q, "\r\n\r\n") && (!strstr(q, "Content-Length: 11") || strstr(q, "a=1&b=2&c=3"))) break; }
        const char *r = "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\n\r\n"; char t[512];
        if (!strncmp(q, "GET /chao ", 10)) r = "HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\nX-Rieng: ba\r\nContent-Length: 9\r\n\r\nxin ch\xC3\xA0o";
        else if (!strncmp(q, "GET /khuc ", 10)) r = "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nmot, \r\n4;x=1\r\nhai,\r\nA\r\n ba, bon..\r\n0\r\n\r\n";
        else if (!strncmp(q, "GET /doi ", 9)) r = "HTTP/1.1 302 Found\r\nLocation: /chao\r\nSet-Cookie: k=v; Path=/\r\nContent-Length: 0\r\n\r\n";
        else if (!strncmp(q, "POST /gui ", 10)) { snprintf(t, sizeof t, "HTTP/1.1 200 OK\r\nContent-Length: %d\r\n\r\n%s%s", 2, strstr(q, "a=1&b=2&c=3") ? "du" : "no", ""); r = t; }
        else if (!strncmp(q, "GET /banh ", 10)) r = strstr(q, "Cookie: k=v") ? "HTTP/1.0 200 OK\r\n\r\nco" : "HTTP/1.0 200 OK\r\n\r\nkhong";
        send(s, r, (int)strlen(r), 0); shutdown(s, SD_SEND); recv(s, q, 10, 0); closesocket(s);
    }
}
static int http_get(HINTERNET con, const WCHAR *verb, const WCHAR *path, const char *body, char *out, DWORD cap) { // trả về mã trạng thái, 0 nếu hỏng
    HINTERNET r = WinHttpOpenRequest(con, verb, path, NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, 0); DWORD st = 0, n = sizeof st, at = 0, bl = body ? (DWORD)strlen(body) : 0;
    if (WinHttpSendRequest(r, WINHTTP_NO_ADDITIONAL_HEADERS, 0, (void *)body, bl, bl, 0) && WinHttpReceiveResponse(r, NULL)) {
        WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &st, &n, WINHTTP_NO_HEADER_INDEX);
        for (DWORD a, g; WinHttpQueryDataAvailable(r, &a) && a && at < cap - 1; at += g) if (!WinHttpReadData(r, out + at, a < cap - 1 - at ? a : cap - 1 - at, &g) || !g) break;
    }
    out[at] = 0; WinHttpCloseHandle(r);
    return (int)st;
}
static HANDLE async_done; static char async_text[64]; static DWORD async_at;
static void CALLBACK async_cb(HINTERNET h, DWORD_PTR ctx, DWORD st, void *info, DWORD len) {
    (void)ctx;
    if (st == WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE) WinHttpReceiveResponse(h, NULL);
    else if (st == WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE) WinHttpQueryDataAvailable(h, NULL);
    else if (st == WINHTTP_CALLBACK_STATUS_DATA_AVAILABLE) { DWORD n = *(DWORD *)info; if (n && async_at + n < 64) WinHttpReadData(h, async_text + async_at, n, NULL); else SetEvent(async_done); }
    else if (st == WINHTTP_CALLBACK_STATUS_READ_COMPLETE) { async_at += len; WinHttpQueryDataAvailable(h, NULL); }
    else if (st == WINHTTP_CALLBACK_STATUS_REQUEST_ERROR) SetEvent(async_done);
}
static void t_http(void) {
    int port; SOCKET l = listener(&port); HANDLE srv = go(http_server, (void *)l); char out[256];
    HINTERNET s = WinHttpOpen(L"vigil-thu/1.0", WINHTTP_ACCESS_TYPE_NO_PROXY, NULL, NULL, 0), k = WinHttpConnect(s, L"127.0.0.1", (INTERNET_PORT)port, 0); check(s && k, "WinHttpOpen, WinHttpConnect");
    check(http_get(k, NULL, L"/chao", NULL, out, sizeof out) == 200 && !strcmp(out, "xin ch\xC3\xA0o"), "GET");
    check(http_get(k, NULL, L"/khuc", NULL, out, sizeof out) == 200 && !strcmp(out, "mot, hai, ba, bon.."), "GET từng khúc");
    check(http_get(k, L"POST", L"/gui", "a=1&b=2&c=3", out, sizeof out) == 200 && !strcmp(out, "du"), "POST có thân");
    check(http_get(k, NULL, L"/doi", NULL, out, sizeof out) == 200 && !strcmp(out, "xin ch\xC3\xA0o"), "theo chuyển hướng 302");
    check(http_get(k, NULL, L"/banh", NULL, out, sizeof out) == 200 && !strcmp(out, "co"), "giữ cookie, thân kết khi đóng"); check(http_get(k, NULL, L"/khong", NULL, out, sizeof out) == 404, "404");
    HINTERNET r = WinHttpOpenRequest(k, NULL, L"/", NULL, NULL, NULL, WINHTTP_FLAG_SECURE); WinHttpSetTimeouts(r, 1000, 1000, 1000, 1000); check(!WinHttpSendRequest(r, NULL, 0, NULL, 0, 0, 0) && GetLastError(), "https tới máy chủ không nói TLS thì hỏng"); /* bắt tay thật nằm ở mang2.exe https */ WinHttpCloseHandle(r); WinHttpCloseHandle(k); WinHttpCloseHandle(s);
    s = WinHttpOpen(NULL, WINHTTP_ACCESS_TYPE_NO_PROXY, NULL, NULL, WINHTTP_FLAG_ASYNC); WinHttpSetStatusCallback(s, async_cb, WINHTTP_CALLBACK_FLAG_ALL_NOTIFICATIONS, 0); k = WinHttpConnect(s, L"localhost", (INTERNET_PORT)port, 0); async_done = CreateEventA(NULL, FALSE, FALSE, NULL);
    r = WinHttpOpenRequest(k, NULL, L"/khuc", NULL, NULL, NULL, 0); WinHttpSendRequest(r, NULL, 0, NULL, 0, 0, 0); check(WaitForSingleObject(async_done, 5000) == 0 && !strcmp(async_text, "mot, hai, ba, bon.."), "winhttp bất đồng bộ"); WinHttpCloseHandle(r); WinHttpCloseHandle(k); WinHttpCloseHandle(s);
    HNET n = InternetOpenA("vigil", 1, NULL, NULL, 0); char url[64]; snprintf(url, sizeof url, "http://127.0.0.1:%d/chao", port); HNET f = InternetOpenUrlA(n, url, NULL, 0, 0, 0); DWORD g = 0, q = sizeof out; memset(out, 0, sizeof out);
    check(f && InternetReadFile(f, out, 200, &g) && g == 9 && !memcmp(out, "xin ch", 6) && InternetReadFile(f, out, 200, &g) && !g, "wininet InternetOpenUrl"); strcpy(out, "X-Rieng"); check(f && HttpQueryInfoA(f, 65535, out, &q, NULL) && !strcmp(out, "ba"), "HttpQueryInfo dòng riêng"); if (f) InternetCloseHandle(f); InternetCloseHandle(n);
    URL_COMPONENTS u = { sizeof u }; u.dwHostNameLength = u.dwUrlPathLength = u.dwSchemeLength = u.dwExtraInfoLength = (DWORD)-1; const WCHAR *link = L"https://may.chu:8443/a/b?c=d";
    check(WinHttpCrackUrl(link, 0, 0, &u) && u.nPort == 8443 && u.nScheme == INTERNET_SCHEME_HTTPS && u.dwHostNameLength == 7 && !wcsncmp(u.lpszUrlPath, L"/a/b", u.dwUrlPathLength) && u.dwExtraInfoLength == 4, "WinHttpCrackUrl");
    closesocket(l); join(srv);
}

// ---- iphlpapi, dnsapi ----
static void t_info(void) {
    ULONG n = 0; DWORD r = GetAdaptersAddresses(AF_UNSPEC, GAA_FLAG_INCLUDE_PREFIX, NULL, NULL, &n); check(r == ERROR_BUFFER_OVERFLOW && n >= sizeof(IP_ADAPTER_ADDRESSES), "GetAdaptersAddresses hỏi cỡ");
    IP_ADAPTER_ADDRESSES *a = malloc(n); int found = 0; r = GetAdaptersAddresses(AF_UNSPEC, GAA_FLAG_INCLUDE_PREFIX, NULL, a, &n);
    if (!r) check(a->Length == sizeof *a && a->AdapterName && a->FriendlyName, "bố cục IP_ADAPTER_ADDRESSES");
    for (IP_ADAPTER_ADDRESSES *p = a; !r && p; p = p->Next) for (IP_ADAPTER_UNICAST_ADDRESS *u = p->FirstUnicastAddress; u; u = u->Next) if (p->IfType == IF_TYPE_SOFTWARE_LOOPBACK && u->Address.lpSockaddr->sa_family == AF_INET && ((struct sockaddr_in *)u->Address.lpSockaddr)->sin_addr.s_addr == htonl(INADDR_LOOPBACK) && u->OnLinkPrefixLength == 8) found = 1;
    check(!r && found, "có giao diện nội bộ 127.0.0.1/8"); free(a); DWORD idx = 0; check(!GetBestInterface(htonl(INADDR_LOOPBACK), &idx) && idx, "GetBestInterface");
    n = 0; r = GetNetworkParams(NULL, &n); FIXED_INFO *f = malloc(n); check(r == ERROR_BUFFER_OVERFLOW && !GetNetworkParams(f, &n) && f->HostName[0], "GetNetworkParams"); free(f);
    DNS_RECORDW *d = NULL; check(!DnsQuery_W(L"localhost", DNS_TYPE_A, 0, NULL, (void *)&d, NULL) && d && d->wType == DNS_TYPE_A && d->Data.A.IpAddress == htonl(INADDR_LOOPBACK), "DnsQuery localhost"); if (d) DnsRecordListFree(d, DnsFreeRecordList);
}

int main(int argc, char **argv) {
    static const struct { const char *name; void (*fn)(void); } all[] = { { "basic", t_basic }, { "tcp", t_tcp }, { "select", t_select }, { "events", t_events }, { "overlapped", t_overlapped }, { "iocp", t_iocp }, { "poolio", t_poolio }, { "udp", t_udp }, { "async", t_async }, { "http", t_http }, { "info", t_info } };
    WSADATA d; if (argc > 1 && strcmp(argv[1], "basic")) WSAStartup(0x202, &d);
    for (int i = 0; i < (int)(sizeof all / sizeof *all); i++) if (argc < 2 || !strcmp(argv[1], all[i].name)) { printf("[%s]\n", all[i].name); all[i].fn(); }
    check(!WSACleanup(), "WSACleanup");
    printf("%ld đúng, %ld sai\n", passed, fails);
    return (int)fails;
}
