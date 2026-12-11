/* Do NOT include raylib.h in this file - see common/net.h. */
#include "net/net_client.h"

#include <stdlib.h>

#include "net.h"

struct net_client {
    ttt_socket sock;
    int        connected;
    char       inbuf[TTT_MAX_LINE * 4];   /* partial lines from server */
    int        inlen;
    char       outbuf[TTT_MAX_LINE * 4];  /* lines not yet sent        */
    int        outlen;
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
    return c;
}

void net_client_destroy(net_client *c)
{
    if (!c)
        return;
    if (c->sock != TTT_INVALID_SOCKET)
        ttt_socket_close(c->sock);
    ttt_net_shutdown();
    free(c);
}

int net_client_discover(char *host, int host_len, int *port, int timeout_ms)
{
    /* TODO(networking): UDP socket, SO_BROADCAST, sendto
     * 255.255.255.255:TTT_DISCOVERY_PORT, wait with select(), parse
     * "SERVER TTT/1 <port> <name>", host = reply's source address. */
    (void)host; (void)host_len; (void)port; (void)timeout_ms;
    return -1;
}

int net_client_connect(net_client *c, const char *host, int port)
{
    /* TODO(networking): socket, set non-blocking, connect() (expect
     * EINPROGRESS / WSAEWOULDBLOCK), finish in net_client_poll. */
    (void)c; (void)host; (void)port;
    return -1;
}

int net_client_is_connected(const net_client *c)
{
    return c && c->connected;
}

int net_client_send(net_client *c, const char *line)
{
    /* TODO(networking): append line + '\n' to outbuf. */
    (void)c; (void)line;
    return -1;
}

int net_client_poll(net_client *c, net_message *out)
{
    /* TODO(networking): flush outbuf with send(), recv() into inbuf,
     * pop one '\n'-terminated line, parse "<code> <text>" into out. */
    (void)c; (void)out;
    return 0;
}
