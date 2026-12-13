/*
 * discovery.c - answers "is there a server here?" on the local network.
 *
 * UDP: one socket for everyone, no connections. Each recvfrom() returns one
 * whole datagram plus who sent it; sendto() answers exactly that sender.
 */
#include "discovery.h"

#include <stdio.h>
#include <string.h>

#include "protocol.h"

ttt_socket discovery_open(void)
{
    struct sockaddr_in addr;
    ttt_socket s = socket(AF_INET, SOCK_DGRAM, 0);

    if (s == TTT_INVALID_SOCKET)
        return TTT_INVALID_SOCKET;

#ifndef _WIN32
    /* Restart without waiting for the port to free up (see server.c for why
     * not on Windows). */
    {
        int on = 1;
        setsockopt(s, SOL_SOCKET, SO_REUSEADDR, (const char *)&on, sizeof on);
    }
#endif

    /* INADDR_ANY: hear datagrams sent to any of our addresses, broadcasts
     * (255.255.255.255) included. */
    memset(&addr, 0, sizeof addr);
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(TTT_DISCOVERY_PORT);

    if (bind(s, (struct sockaddr *)&addr, sizeof addr) != 0 ||
        ttt_socket_set_nonblocking(s) != 0) {
        ttt_socket_close(s);
        return TTT_INVALID_SOCKET;
    }
    return s;
}

void discovery_handle(ttt_socket udp, int tcp_port, const char *server_name)
{
    char buf[64];
    char reply[TTT_MAX_LINE];
    struct sockaddr_in from;
#ifdef _WIN32
    int from_len = (int)sizeof from;
#else
    socklen_t from_len = sizeof from;
#endif
    unsigned long ip;
    int n, len;

    /* One call = one whole datagram. A datagram bigger than buf is cut off,
     * which is fine: it can't be a DISCOVER anyway. */
    n = (int)recvfrom(udp, buf, (int)sizeof buf - 1, 0, (struct sockaddr *)&from, &from_len);
    if (n <= 0)
        return;   /* nothing there, or an error: either way, nothing to answer */
    buf[n] = '\0';

    /* Tolerate a trailing newline (from "echo ... | nc -u", say). */
    while (n > 0 && (buf[n - 1] == '\n' || buf[n - 1] == '\r'))
        buf[--n] = '\0';

    /* Anyone on the network can send us anything: answer only the exact
     * request, and stay silent otherwise. */
    if (strcmp(buf, TTT_DISCOVER_MSG) != 0)
        return;

    len = snprintf(reply, sizeof reply, "%s %d %s", TTT_SERVER_PREFIX, tcp_port, server_name);
    if (len < 0)
        return;
    if (len >= (int)sizeof reply)
        len = (int)sizeof reply - 1;
    sendto(udp, reply, len, 0, (struct sockaddr *)&from, from_len);

    ip = ntohl(from.sin_addr.s_addr);
    printf("[server] discovery: answered %lu.%lu.%lu.%lu\n",
           (ip >> 24) & 255, (ip >> 16) & 255, (ip >> 8) & 255, ip & 255);
    fflush(stdout);
}
