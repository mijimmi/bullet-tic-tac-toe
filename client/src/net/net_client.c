/* Do NOT include raylib.h in this file - see common/net.h. */
#include "net/net_client.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include "net.h"

#ifdef _WIN32
  #define TTT_CONNECT_IN_PROGRESS() ttt_socket_would_block()
  #define TTT_UDP_RESET()           (WSAGetLastError() == WSAECONNRESET)
#else
  #define TTT_CONNECT_IN_PROGRESS() (errno == EINPROGRESS || ttt_socket_would_block())
  #define TTT_UDP_RESET()           0
#endif

#define DISCOVER_RESEND_MS 500
#define CONNECT_TIMEOUT_MS 5000

struct net_client {
    ttt_socket sock;
    int        connecting;       /* connect() started, not finished yet        */
    long long  connect_deadline; /* fail connecting if not up by this time     */
    int        connected;
    int        eof;              /* closed or reset: report once lines drain   */
    int        discarding;       /* skipping the rest of an over-long line     */
    char       inbuf[TTT_MAX_LINE * 4];   /* partial lines from server */
    int        inlen;
    char       outbuf[TTT_MAX_LINE * 4];  /* lines not yet sent        */
    int        outlen;
    ttt_socket disc_sock;        /* UDP socket while non-blocking discovery runs */
    long long  disc_deadline;
    long long  disc_next_send;
};

net_client *net_client_create(void)
{
    net_client *c = calloc(1, sizeof *c);
    if (!c)
        return NULL;
    if (ttt_net_init() != 0) {
        free(c);
        return NULL;
    }
    c->sock = TTT_INVALID_SOCKET;
    c->disc_sock = TTT_INVALID_SOCKET;
    return c;
}

void net_client_destroy(net_client *c)
{
    if (!c)
        return;
    net_client_discover_cancel(c);
    if (c->sock != TTT_INVALID_SOCKET)
        ttt_socket_close(c->sock);
    ttt_net_shutdown();
    free(c);
}

/* Closes the socket and forgets everything about the connection. */
static void drop_connection(net_client *c)
{
    if (c->sock != TTT_INVALID_SOCKET)
        ttt_socket_close(c->sock);
    c->sock = TTT_INVALID_SOCKET;
    c->connecting = 0;
    c->connect_deadline = 0;
    c->connected = 0;
    c->eof = 0;
    c->discarding = 0;
    c->inlen = 0;
    c->outlen = 0;
}

/* "SERVER TTT/1 <port> <name>" -> port (1..65535), or 0 if it isn't one. The
 * datagram has no trailing newline and no terminator: the caller adds one. */
static int parse_server_reply(const char *msg)
{
    const char *prefix = TTT_SERVER_PREFIX " ";
    char *end;
    long p;

    if (strncmp(msg, prefix, strlen(prefix)) != 0)
        return 0;
    msg += strlen(prefix);
    p = strtol(msg, &end, 10);
    if (end == msg || (*end != ' ' && *end != '\0') || p < 1 || p > 65535)
        return 0;
    return (int)p;
}

/* Sends one discovery probe to broadcast and loopback (a server on the same
 * machine doesn't always hear its own broadcast). */
static void send_discover_probes(ttt_socket s)
{
    struct sockaddr_in dst;

    memset(&dst, 0, sizeof dst);
    dst.sin_family = AF_INET;
    dst.sin_port = htons(TTT_DISCOVERY_PORT);
    dst.sin_addr.s_addr = htonl(INADDR_BROADCAST);
    sendto(s, TTT_DISCOVER_MSG, (int)strlen(TTT_DISCOVER_MSG), 0,
           (struct sockaddr *)&dst, sizeof dst);
    dst.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    sendto(s, TTT_DISCOVER_MSG, (int)strlen(TTT_DISCOVER_MSG), 0,
           (struct sockaddr *)&dst, sizeof dst);
}

void net_client_discover_cancel(net_client *c)
{
    if (!c)
        return;
    if (c->disc_sock != TTT_INVALID_SOCKET) {
        ttt_socket_close(c->disc_sock);
        c->disc_sock = TTT_INVALID_SOCKET;
    }
    c->disc_deadline = 0;
    c->disc_next_send = 0;
}

int net_client_discover_start(net_client *c, int timeout_ms)
{
    int on = 1;
    long long now;

    if (!c || timeout_ms <= 0)
        return -1;
    net_client_discover_cancel(c);
    c->disc_sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (c->disc_sock == TTT_INVALID_SOCKET)
        return -1;
    if (setsockopt(c->disc_sock, SOL_SOCKET, SO_BROADCAST, (const char *)&on, sizeof on) != 0 ||
        ttt_socket_set_nonblocking(c->disc_sock) != 0) {
        net_client_discover_cancel(c);
        return -1;
    }
    now = ttt_now_ms();
    c->disc_deadline = now + timeout_ms;
    send_discover_probes(c->disc_sock);
    c->disc_next_send = now + DISCOVER_RESEND_MS;
    return 0;
}

int net_client_discover_poll(net_client *c, char *host, int host_len, int *port)
{
    long long now;
    int tries;

    if (!c || c->disc_sock == TTT_INVALID_SOCKET)
        return -1;
    if (!host || host_len < 16 || !port) {
        net_client_discover_cancel(c);
        return -1;
    }

    for (tries = 0; tries < 16; tries++) {
        char buf[TTT_MAX_LINE];
        struct sockaddr_in from;
        socklen_t flen = sizeof from;
        int n = (int)recvfrom(c->disc_sock, buf, (int)sizeof buf - 1, 0,
                              (struct sockaddr *)&from, &flen);
        int p;

        if (n < 0) {
            if (TTT_UDP_RESET())   /* Windows ICMP "nobody home" on loopback */
                continue;
            break;
        }
        if (n == 0)
            continue;
        buf[n] = '\0';
        p = parse_server_reply(buf);
        if (p && inet_ntop(AF_INET, &from.sin_addr, host, (socklen_t)host_len)) {
            *port = p;
            net_client_discover_cancel(c);
            return 1;
        }
    }

    now = ttt_now_ms();
    if (now >= c->disc_deadline) {
        net_client_discover_cancel(c);
        return -1;
    }
    if (now >= c->disc_next_send) {
        send_discover_probes(c->disc_sock);
        c->disc_next_send = now + DISCOVER_RESEND_MS;
    }
    return 0;
}

int net_client_discover(char *host, int host_len, int *port, int timeout_ms)
{
    struct sockaddr_in from;
    ttt_socket s;
    long long start, next_send = 0;
    int on = 1, found = -1;

    if (!host || host_len < 16 || !port || timeout_ms <= 0)   /* "255.255.255.255" + '\0' */
        return -1;
    s = socket(AF_INET, SOCK_DGRAM, 0);
    if (s == TTT_INVALID_SOCKET)
        return -1;
    if (setsockopt(s, SOL_SOCKET, SO_BROADCAST, (const char *)&on, sizeof on) != 0) {
        ttt_socket_close(s);
        return -1;
    }

    start = ttt_now_ms();
    while (found < 0) {
        long long now = ttt_now_ms();
        long long left = start + timeout_ms - now;
        long long wait;
        fd_set rd;
        struct timeval tv;

        if (left <= 0)
            break;
        if (now >= next_send) {   /* (re)send; a failed send just waits for the next round */
            send_discover_probes(s);
            next_send = now + DISCOVER_RESEND_MS;
        }
        wait = next_send - now;
        if (wait > left)
            wait = left;
        tv.tv_sec = (long)(wait / 1000);
        tv.tv_usec = (long)(wait % 1000) * 1000;
        FD_ZERO(&rd);
        FD_SET(s, &rd);
        if (select((int)s + 1, &rd, NULL, NULL, &tv) > 0) {
            char buf[TTT_MAX_LINE];
            socklen_t flen = sizeof from;
            int n = (int)recvfrom(s, buf, (int)sizeof buf - 1, 0, (struct sockaddr *)&from, &flen);
            int p;

            if (n <= 0)   /* e.g. Windows' reset after an ICMP "nobody home" */
                continue;
            buf[n] = '\0';
            p = parse_server_reply(buf);
            if (p && inet_ntop(AF_INET, &from.sin_addr, host, (socklen_t)host_len)) {
                *port = p;
                found = 0;
            }
        }
    }
    ttt_socket_close(s);
    return found;
}

int net_client_host_is_valid(const char *host)
{
    struct in_addr addr;
    if (!host || !host[0])
        return 0;
    if (strcmp(host, "localhost") == 0)
        return 1;
    return inet_pton(AF_INET, host, &addr) == 1;
}

int net_client_connect(net_client *c, const char *host, int port)
{
    struct sockaddr_in addr;

    if (!c || !host || port < 1 || port > 65535)
        return -1;
    net_client_discover_cancel(c);
    drop_connection(c);   /* connecting again starts from scratch */

    memset(&addr, 0, sizeof addr);
    addr.sin_family = AF_INET;
    addr.sin_port = htons((unsigned short)port);
    /* Dotted IPv4 only: that's what discovery gives and what --server takes. */
    if (inet_pton(AF_INET, strcmp(host, "localhost") == 0 ? "127.0.0.1" : host,
                  &addr.sin_addr) != 1)
        return -1;

    c->sock = socket(AF_INET, SOCK_STREAM, 0);
    if (c->sock == TTT_INVALID_SOCKET)
        return -1;
    if (ttt_socket_set_nonblocking(c->sock) != 0) {
        drop_connection(c);
        return -1;
    }
    if (connect(c->sock, (struct sockaddr *)&addr, sizeof addr) == 0) {
        c->connected = 1;   /* done at once (loopback can do this) */
        return 0;
    }
    if (!TTT_CONNECT_IN_PROGRESS()) {
        drop_connection(c);
        return -1;
    }
    c->connecting = 1;   /* net_client_poll finishes it */
    c->connect_deadline = ttt_now_ms() + CONNECT_TIMEOUT_MS;
    return 0;
}

int net_client_is_connected(const net_client *c)
{
    return c && c->connected;
}

int net_client_send(net_client *c, const char *line)
{
    size_t len;

    if (!c || !line || c->eof || (!c->connecting && !c->connected))
        return -1;
    len = strlen(line);
    if (len + 1 >= TTT_MAX_LINE)                       /* server would answer 413 */
        return -1;
    if ((size_t)c->outlen + len + 1 > sizeof c->outbuf)   /* backed up: don't cut a line */
        return -1;
    memcpy(c->outbuf + c->outlen, line, len);
    c->outlen += (int)len;
    c->outbuf[c->outlen++] = '\n';
    return 0;
}

/* Checks whether a started connect() has finished. 1 done, 0 still going,
 * -1 failed. */
static int finish_connect(net_client *c)
{
    fd_set wr, ex;
    struct timeval tv = { 0, 0 };
    int err = 0;
    socklen_t len = sizeof err;

    FD_ZERO(&wr);
    FD_ZERO(&ex);
    FD_SET(c->sock, &wr);
    FD_SET(c->sock, &ex);   /* Windows reports a failed connect here */
    if (select((int)c->sock + 1, NULL, &wr, &ex, &tv) <= 0)
        return ttt_now_ms() >= c->connect_deadline ? -1 : 0;
    if (getsockopt(c->sock, SOL_SOCKET, SO_ERROR, (char *)&err, &len) != 0 || err != 0 ||
        FD_ISSET(c->sock, &ex))
        return -1;
    if (FD_ISSET(c->sock, &wr))
        return 1;
    return ttt_now_ms() >= c->connect_deadline ? -1 : 0;
}

/* Sends what's queued. -1 if the connection broke. */
static int flush_out(net_client *c)
{
    while (c->outlen > 0) {
        int n = (int)send(c->sock, c->outbuf, c->outlen, 0);
        if (n < 0)
            return ttt_socket_would_block() ? 0 : -1;
        if (n == 0)
            return 0;
        memmove(c->outbuf, c->outbuf + n, (size_t)(c->outlen - n));
        c->outlen -= n;
    }
    return 0;
}

/* Reads what's waiting. Marks eof when the server closed; -1 on a hard error. */
static int fill_in(net_client *c)
{
    while (!c->eof && c->inlen < (int)sizeof c->inbuf) {
        int n = (int)recv(c->sock, c->inbuf + c->inlen, (int)sizeof c->inbuf - c->inlen, 0);
        if (n > 0) {
            c->inlen += n;
            continue;
        }
        if (n == 0) {
            c->eof = 1;
            return 0;
        }
        return ttt_socket_would_block() ? 0 : -1;
    }
    return 0;
}

/* Takes one complete, well-formed line out of inbuf. 1 if out is filled. */
static int pop_message(net_client *c, net_message *out)
{
    for (;;) {
        char *nl = memchr(c->inbuf, '\n', (size_t)c->inlen);
        size_t len;
        char *end, *p;
        long code;
        int used;

        if (!nl) {
            /* No end in sight and no room left: a line this long isn't ours.
             * Throw it away, and the rest of it when it arrives. */
            if (c->inlen == (int)sizeof c->inbuf || c->discarding) {
                c->discarding = 1;
                c->inlen = 0;
            }
            return 0;
        }
        len = (size_t)(nl - c->inbuf);
        used = (int)len + 1;   /* the line and its '\n' */
        *nl = '\0';
        if (c->discarding) {   /* this is the tail of a line we threw away */
            c->discarding = 0;
        } else if (len < TTT_MAX_LINE) {
            if (len > 0 && c->inbuf[len - 1] == '\r')
                c->inbuf[--len] = '\0';
            code = strtol(c->inbuf, &end, 10);
            if (end != c->inbuf && code >= 100 && code <= 999 && (*end == ' ' || *end == '\0')) {
                p = *end == ' ' ? end + 1 : end;
                out->code = (int)code;
                strncpy(out->text, p, sizeof out->text - 1);
                out->text[sizeof out->text - 1] = '\0';
                memmove(c->inbuf, c->inbuf + used, (size_t)(c->inlen - used));
                c->inlen -= used;
                return 1;
            }
        }
        /* Malformed or discarded: remove it and look at the next line. */
        memmove(c->inbuf, c->inbuf + used, (size_t)(c->inlen - used));
        c->inlen -= used;
    }
}

int net_client_poll(net_client *c, net_message *out)
{
    if (!c || !out || c->sock == TTT_INVALID_SOCKET)
        return 0;   /* never connected (or already reported the drop) */

    if (c->connecting) {
        int r = finish_connect(c);
        if (r < 0) {
            drop_connection(c);
            return -1;
        }
        if (r == 0)
            return 0;
        c->connecting = 0;
        c->connected = 1;
    }

    if (!c->eof) {
        int out_err = flush_out(c) < 0;
        int in_err = fill_in(c) < 0;
        if (out_err || in_err)
            c->eof = 1;   /* stop I/O, but still drain lines already in inbuf */
    }
    if (pop_message(c, out))
        return 1;
    if (c->eof) {   /* every line the server sent has been handed over */
        drop_connection(c);
        return -1;
    }
    return 0;
}
