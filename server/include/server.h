/*
 * server.h - the main loop: one thread, one select() call.
 *
 * Each pass of the loop:
 *   1. select() on the listen socket, the discovery UDP socket and every
 *      client socket; timeout = time until the nearest game clock expires.
 *   2. accept new connections, answer discovery datagrams.
 *   3. read from clients, split into lines, dispatch each command.
 *   4. tick matches (clock timeouts) and the matchmaker (pair players).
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
