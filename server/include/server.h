/*
 * server.h - the main loop: one thread, one select() call.
 *
 * Each pass of the loop:
 *   1. select() on the listen socket, the discovery UDP socket and every
 *      client socket; timeout = time until the nearest bullet clock or
 *      ready/rematch deadline (and at most 1 s).
 *   2. accept new connections, answer discovery datagrams.
 *   3. read from clients, split into lines, dispatch each command.
 *   4. drop the clients that left (forfeits, re-queues).
 *   5. run the matchmaker (pair players).
 *   6. tick the ready checks and the bullet clocks.
 */
#ifndef TTT_SERVER_H
#define TTT_SERVER_H

typedef struct {
    int         tcp_port;
    const char *name;        /* shown to clients during discovery */
    const char *stats_path;  /* where player stats are saved      */
} server_config;

/* Runs until interrupted. Returns a process exit code. */
int server_run(const server_config *cfg);

#endif
