/*
 * net.h - thin portability layer over BSD sockets / Winsock.
 *
 * Gives one socket type and a few helpers so the same C code builds on
 * macOS, Linux and Windows.
 *
 * WARNING: this header pulls in <winsock2.h> on Windows, which clashes with
 * raylib.h (both define names like Rectangle, CloseWindow, DrawText).
 * Never include net.h and raylib.h in the same .c file. On the client,
 * only net_client.c includes this header.
 */
#ifndef TTT_NET_H
#define TTT_NET_H

#ifdef _WIN32
  #ifndef WIN32_LEAN_AND_MEAN
    #define WIN32_LEAN_AND_MEAN
  #endif
  #include <winsock2.h>
  #include <ws2tcpip.h>
  typedef SOCKET ttt_socket;
  #define TTT_INVALID_SOCKET INVALID_SOCKET
#else
  #include <sys/types.h>
  #include <sys/socket.h>
  #include <sys/select.h>
  #include <netinet/in.h>
  #include <arpa/inet.h>
  #include <unistd.h>
  typedef int ttt_socket;
  #define TTT_INVALID_SOCKET (-1)
#endif

/* Call once at program start / end (WSAStartup/WSACleanup on Windows,
 * ignores SIGPIPE on POSIX). ttt_net_init returns 0 on success. */
int  ttt_net_init(void);
void ttt_net_shutdown(void);

void ttt_socket_close(ttt_socket s);

/* Returns 0 on success, -1 on failure. */
int  ttt_socket_set_nonblocking(ttt_socket s);

/* Turns Nagle's algorithm off, so each small write goes out at once instead
 * of waiting for the previous one to be acknowledged. Returns 0 on success. */
int  ttt_socket_set_nodelay(ttt_socket s);

/* 1 if the last socket call failed only because it would block
 * (EAGAIN/EWOULDBLOCK, WSAEWOULDBLOCK), else 0. */
int  ttt_socket_would_block(void);

/* Milliseconds from a monotonic clock, for game clocks and timeouts. */
long long ttt_now_ms(void);

#endif /* TTT_NET_H */
