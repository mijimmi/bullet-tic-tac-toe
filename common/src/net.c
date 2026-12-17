#ifndef _WIN32
  #define _POSIX_C_SOURCE 200809L
#endif

#include "net.h"

#ifdef _WIN32

int ttt_net_init(void)
{
    WSADATA wsa;
    return WSAStartup(MAKEWORD(2, 2), &wsa) == 0 ? 0 : -1;
}

void ttt_net_shutdown(void) { WSACleanup(); }

void ttt_socket_close(ttt_socket s) { closesocket(s); }

int ttt_socket_set_nonblocking(ttt_socket s)
{
    u_long on = 1;
    return ioctlsocket(s, FIONBIO, &on) == 0 ? 0 : -1;
}

int ttt_socket_set_nodelay(ttt_socket s)
{
    int on = 1;
    return setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (const char *)&on, sizeof on) == 0 ? 0 : -1;
}

int ttt_socket_would_block(void)
{
    return WSAGetLastError() == WSAEWOULDBLOCK;
}

long long ttt_now_ms(void)
{
    return (long long)GetTickCount64();
}

#else /* POSIX */

#include <errno.h>
#include <fcntl.h>
#include <netinet/tcp.h>
#include <signal.h>
#include <time.h>

int ttt_net_init(void)
{
    /* A write to a closed socket must return an error, not kill us. */
    signal(SIGPIPE, SIG_IGN);
    return 0;
}

void ttt_net_shutdown(void) {}

void ttt_socket_close(ttt_socket s) { close(s); }

int ttt_socket_set_nonblocking(ttt_socket s)
{
    int flags = fcntl(s, F_GETFL, 0);
    if (flags < 0)
        return -1;
    return fcntl(s, F_SETFL, flags | O_NONBLOCK) == 0 ? 0 : -1;
}

int ttt_socket_set_nodelay(ttt_socket s)
{
    int on = 1;
    return setsockopt(s, IPPROTO_TCP, TCP_NODELAY, &on, sizeof on) == 0 ? 0 : -1;
}

int ttt_socket_would_block(void)
{
    return errno == EAGAIN || errno == EWOULDBLOCK;
}

long long ttt_now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

#endif
