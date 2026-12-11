#include "discovery.h"

#include "protocol.h"

ttt_socket discovery_open(void)
{
    /* TODO(networking): socket(AF_INET, SOCK_DGRAM), SO_REUSEADDR,
     * bind INADDR_ANY:TTT_DISCOVERY_PORT, set non-blocking. */
    return TTT_INVALID_SOCKET;
}

void discovery_handle(ttt_socket udp, int tcp_port, const char *server_name)
{
    /* TODO(networking): recvfrom(); if payload == TTT_DISCOVER_MSG,
     * sendto() the sender: "SERVER TTT/1 <tcp_port> <server_name>". */
    (void)udp; (void)tcp_port; (void)server_name;
}
