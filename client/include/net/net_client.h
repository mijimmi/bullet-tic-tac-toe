/*
 * net_client.h - the client's connection to the server.
 *
 * This header is safe to include next to raylib.h: it exposes no socket
 * types. All Winsock/BSD socket code stays inside net_client.c.
 *
 * Call net_client_poll() once per frame. It never blocks, so the window
 * keeps drawing while we wait for the network.
 */
#ifndef TTT_NET_CLIENT_H
#define TTT_NET_CLIENT_H

#include "protocol.h"

typedef struct net_client net_client;   /* opaque */

/* One parsed line from the server, e.g. "230 BOARD X.O...... O 5200 6000". */
typedef struct {
    int  code;                    /* 200, 220, 230, 403, ...           */
    char text[TTT_MAX_LINE];      /* the rest of the line after code   */
} net_message;

net_client *net_client_create(void);
void        net_client_destroy(net_client *c);

/* Non-blocking discovery, driven once per frame so the window never freezes:
 * start() opens a UDP socket and sends the first broadcast, poll() re-sends
 * every 500 ms and checks for a reply (1 = found and fills host/port, 0 = still
 * searching, -1 = timed out or failed), cancel() stops an active search. */
int  net_client_discover_start(net_client *c, int timeout_ms);
int  net_client_discover_poll(net_client *c, char *host, int host_len, int *port);
void net_client_discover_cancel(net_client *c);

/* Blocking wrapper: broadcasts "DISCOVER TTT/1" and waits up to timeout_ms for
 * a reply. On success fills host (dotted IPv4) and port and returns 0. */
int  net_client_discover(char *host, int host_len, int *port, int timeout_ms);

/* 1 if host is a dotted IPv4 address or "localhost", else 0. */
int  net_client_host_is_valid(const char *host);

/* Starts a non-blocking TCP connect. Returns 0 if it started. */
int  net_client_connect(net_client *c, const char *host, int port);
int  net_client_is_connected(const net_client *c);

/* Queues one line (without '\n') to send, e.g. "MOVE 4". */
int  net_client_send(net_client *c, const char *line);

/* Does pending reads/writes. Returns 1 and fills out if a full line
 * arrived (call again until it returns 0), 0 if nothing, -1 if the
 * connection dropped. */
int  net_client_poll(net_client *c, net_message *out);

#endif
