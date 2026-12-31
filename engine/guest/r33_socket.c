#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <windows.h>
#include <stdio.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { printf("FAIL line %d %s wsa=%d\n", __LINE__, #x, WSAGetLastError()); return 1; } } while (0)

// Send to the socket's own ephemeral loopback port. Wait for FD_READ to
// be recorded before receiving, then inspect the record separately.
static int queue_packet(SOCKET s, WSAEVENT ev, const struct sockaddr_in *a, int n) {
    CHECK(sendto(s, "abc", n, 0, (const struct sockaddr *)a, sizeof *a) == n);
    CHECK(WSAWaitForMultipleEvents(1, &ev, FALSE, 3000, FALSE) == WSA_WAIT_EVENT_0);
    return 0;
}

static int check_record(SOCKET s, WSAEVENT ev, long expected) {
    WSANETWORKEVENTS ne;
    CHECK(WaitForSingleObject(ev, 0) == WAIT_OBJECT_0);
    CHECK(!WSAEnumNetworkEvents(s, ev, &ne));
    CHECK(ne.lNetworkEvents == expected);
    if (expected & FD_READ) CHECK(ne.iErrorCode[FD_READ_BIT] == 0);
    CHECK(WaitForSingleObject(ev, 0) == WAIT_TIMEOUT);
    return 0;
}

int main(void) {
    WSADATA data;
    CHECK(!WSAStartup(MAKEWORD(2, 2), &data));
    SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    CHECK(s != INVALID_SOCKET);
    struct sockaddr_in a = {0};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    int len = sizeof a;
    CHECK(!bind(s, (struct sockaddr *)&a, len));
    CHECK(!getsockname(s, (struct sockaddr *)&a, &len) && a.sin_port);
    WSAEVENT ev = WSACreateEvent();
    CHECK(ev != WSA_INVALID_EVENT);
    CHECK(!WSAEventSelect(s, ev, FD_READ));

    char b[8];
    CHECK(recv(s, b, sizeof b, 0) == SOCKET_ERROR && WSAGetLastError() == WSAEWOULDBLOCK);
    CHECK(!queue_packet(s, ev, &a, 0));
    CHECK(recv(s, b, sizeof b, 0) == 0);
    CHECK(!check_record(s, ev, 0));

    CHECK(!queue_packet(s, ev, &a, 3));
    CHECK(recvfrom(s, b, 1, 0, NULL, NULL) == SOCKET_ERROR && WSAGetLastError() == WSAEMSGSIZE);
    CHECK(b[0] == 'a');
    CHECK(!check_record(s, ev, 0));

    CHECK(!queue_packet(s, ev, &a, 3));
    CHECK(recv(s, b, sizeof b, MSG_PEEK) == 3 && !memcmp(b, "abc", 3));
    WSANETWORKEVENTS ne;
    CHECK(WSAEnumNetworkEvents(s, (HANDLE)(INT_PTR)-1, &ne) == SOCKET_ERROR);
    CHECK(WSAGetLastError() == WSAENOTSOCK);
    CHECK(!check_record(s, ev, FD_READ));
    CHECK(recv(s, b, sizeof b, 0) == 3 && !memcmp(b, "abc", 3));

    CHECK(!queue_packet(s, ev, &a, 3));
    CHECK(recv(s, b, sizeof b, 0) == 3);
    CHECK(!check_record(s, ev, 0));
    CHECK(recv(s, b, sizeof b, 0) == SOCKET_ERROR && WSAGetLastError() == WSAEWOULDBLOCK);
    CHECK(!closesocket(s));
    CHECK(WSACloseEvent(ev));
    CHECK(!WSACleanup());
    puts("PASS r33_socket");
    return 0;
}
