/*
 * discovery.h - UDP responder so clients can find the server without an IP.
 *
 * Listens on TTT_DISCOVERY_PORT. For each "DISCOVER TTT/1" datagram it
 * replies (unicast, to the sender) "SERVER TTT/1 <tcp_port> <name>".
 * The client takes the server's IP from the reply's source address.
 */
#ifndef TTT_DISCOVERY_H
#define TTT_DISCOVERY_H

#include "net.h"

/* Returns the bound UDP socket, or TTT_INVALID_SOCKET. */
ttt_socket discovery_open(void);

/* Call when select() says the socket is readable. */
void discovery_handle(ttt_socket udp, int tcp_port, const char *server_name);

#endif
