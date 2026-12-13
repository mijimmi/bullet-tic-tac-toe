/*
 * server.c - the main loop: one thread, one select() call.
 *
 * select() sleeps until at least one socket has something for us (a new
 * connection, or bytes from a client), so one thread serves everyone
 * without ever blocking on a single player.
 */

/* Windows' select() takes only 64 sockets by default; we need the clients
 * plus the listen socket (plus discovery later). This has to come before
 * <winsock2.h>, which net.h pulls in. Linux and macOS have 1024 already. */
#ifdef _WIN32
  #define FD_SETSIZE 128
#endif

#include "server.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "discovery.h"
#include "matchmaker.h"
#include "net.h"
#include "players.h"
#include "protocol.h"

/* ---- Clients ---------------------------------------------------------------- */

/* One connected player. A slot whose sock is TTT_INVALID_SOCKET is free; the
 * slot's index is the connection id the rest of the server uses. */
typedef struct {
    ttt_socket     sock;
    ttt_conn_state state;
    char           nick[TTT_MAX_NICK + 1];  /* set by LOGIN (step 3)          */
    char           inbuf[TTT_MAX_LINE];     /* bytes received, not yet a line */
    size_t         inlen;
    int            closing;                 /* drop it at the end of this pass */
} client;

static client clients[TTT_MAX_CLIENTS];

static void server_log(const char *fmt, ...)
{
    va_list ap;
    printf("[server] ");
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    printf("\n");
    fflush(stdout);   /* show it now, even when the output goes to a file */
}

/* Sends one protocol line ("\n" is added). A client that can't take it right
 * now (its receive window is full: it stopped reading) is dropped: our lines
 * are tiny, so that only happens to a stuck or misbehaving client. */
static void send_line(int id, const char *fmt, ...)
{
    client *c = &clients[id];
    char buf[TTT_MAX_LINE + 1];
    va_list ap;
    int len, sent = 0;

    if (c->closing)
        return;
    va_start(ap, fmt);
    len = vsnprintf(buf, sizeof buf - 1, fmt, ap);
    va_end(ap);
    if (len < 0)
        return;
    if (len > (int)sizeof buf - 2)
        len = (int)sizeof buf - 2;   /* vsnprintf cut it */
    buf[len++] = '\n';

    while (sent < len) {
        int n = (int)send(c->sock, buf + sent, len - sent, 0);
        if (n <= 0) {
            server_log("client %d: send failed, dropping", id);
            c->closing = 1;
            return;
        }
        sent += n;
    }
}

static int add_client(ttt_socket s)
{
    int i;
    for (i = 0; i < TTT_MAX_CLIENTS; i++) {
        if (clients[i].sock == TTT_INVALID_SOCKET) {
            memset(&clients[i], 0, sizeof clients[i]);
            clients[i].sock = s;
            clients[i].state = TTT_STATE_CONNECTED;
            return i;
        }
    }
    return -1;   /* full */
}

static void remove_client(int id)
{
    client *c = &clients[id];
    char junk[512];

    /* Step 3+: take them out of the queue; mid-round, the opponent wins by
     * FORFEIT. */
    server_log("client %d disconnected", id);

    /* Closing a socket that still has unread bytes makes the OS send a reset
     * instead of a normal goodbye, and a reset can make the client throw away
     * our last line (a 413, say) unread. So: say we're done sending, swallow
     * whatever they already sent, then close. */
#ifdef _WIN32
    shutdown(c->sock, SD_SEND);
#else
    shutdown(c->sock, SHUT_WR);
#endif
    while (recv(c->sock, junk, (int)sizeof junk, 0) > 0)
        ;   /* non-blocking: stops as soon as nothing more is waiting */
    ttt_socket_close(c->sock);
    c->sock = TTT_INVALID_SOCKET;
}

/* ---- Lines ------------------------------------------------------------------ */

/* One complete line from a client, without the "\n" (or "\r\n").
 * Step 3 replaces the echo with the real command dispatch. */
static void handle_line(int id, const char *line)
{
    server_log("client %d: %s", id, line);
    send_line(id, "ECHO %s", line);
}

/* Cuts every complete line out of the client's buffer and handles it. What's
 * left is the start of a line whose end hasn't arrived yet. */
static void take_lines(int id)
{
    client *c = &clients[id];
    char *nl;

    while (!c->closing && (nl = memchr(c->inbuf, '\n', c->inlen)) != NULL) {
        size_t line_len = (size_t)(nl - c->inbuf);
        size_t used = line_len + 1;   /* the line plus its '\n' */

        *nl = '\0';                   /* the line is now a C string */
        if (line_len > 0 && c->inbuf[line_len - 1] == '\r')
            c->inbuf[line_len - 1] = '\0';
        handle_line(id, c->inbuf);

        /* Slide the rest of the buffer to the front. */
        memmove(c->inbuf, c->inbuf + used, c->inlen - used);
        c->inlen -= used;
    }

    /* Full and still no '\n': the line is over TTT_MAX_LINE bytes. */
    if (!c->closing && c->inlen == sizeof c->inbuf) {
        send_line(id, "%d LINE_TOO_LONG", TTT_ERR_LINE_TOO_LONG);
        c->closing = 1;
    }
}

/* select() said this client is readable: read what's there. */
static void read_client(int id)
{
    client *c = &clients[id];
    int n = (int)recv(c->sock, c->inbuf + c->inlen, (int)(sizeof c->inbuf - c->inlen), 0);

    if (n > 0) {
        c->inlen += (size_t)n;
        take_lines(id);
    } else if (n == 0 || !ttt_socket_would_block()) {
        c->closing = 1;   /* 0 = they closed the connection; <0 = an error */
    }
}

/* ---- Listening -------------------------------------------------------------- */

static ttt_socket open_listen_socket(int port)
{
    struct sockaddr_in addr;
    ttt_socket s = socket(AF_INET, SOCK_STREAM, 0);

    if (s == TTT_INVALID_SOCKET)
        return TTT_INVALID_SOCKET;

#ifndef _WIN32
    /* Restart right away instead of waiting ~1 min for the old port to free
     * up. Not on Windows: there it lets another program take the port. */
    {
        int on = 1;
        setsockopt(s, SOL_SOCKET, SO_REUSEADDR, (const char *)&on, sizeof on);
    }
#endif

    memset(&addr, 0, sizeof addr);
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);   /* every network card */
    addr.sin_port = htons((unsigned short)port);

    if (bind(s, (struct sockaddr *)&addr, sizeof addr) != 0 ||
        listen(s, SOMAXCONN) != 0 ||
        ttt_socket_set_nonblocking(s) != 0) {
        ttt_socket_close(s);
        return TTT_INVALID_SOCKET;
    }
    return s;
}

/* select() said the listen socket is readable: someone is connecting. */
static void accept_client(ttt_socket listener)
{
    ttt_socket s = accept(listener, NULL, NULL);
    int id;

    if (s == TTT_INVALID_SOCKET)
        return;   /* they gave up before we got to them */
    if (ttt_socket_set_nonblocking(s) != 0) {
        ttt_socket_close(s);
        return;
    }
    id = add_client(s);
    if (id < 0) {
        const char full[] = "500 SERVER_ERROR server full\n";
        send(s, full, (int)strlen(full), 0);
        ttt_socket_close(s);
        server_log("refused a connection: server full");
        return;
    }
    server_log("client %d connected", id);
}

/* ---- The loop --------------------------------------------------------------- */

/* How long select() may sleep. Later steps shorten it to the nearest game
 * clock or ready/rematch deadline; for now nothing is waiting on time. */
static long long ms_until_next_deadline(void)
{
    return 1000;
}

int server_run(const server_config *cfg)
{
    ttt_socket listener;
    int i;

    for (i = 0; i < TTT_MAX_CLIENTS; i++)
        clients[i].sock = TTT_INVALID_SOCKET;

    listener = open_listen_socket(cfg->tcp_port);
    if (listener == TTT_INVALID_SOCKET) {
        fprintf(stderr, "[server] can't listen on TCP port %d (in use?)\n", cfg->tcp_port);
        return 1;
    }
    server_log("'%s' listening on TCP %d", cfg->name, cfg->tcp_port);

    for (;;) {
        fd_set readable;
        struct timeval tv;
        long long wait_ms = ms_until_next_deadline();
        int ready;
#ifndef _WIN32
        int max_fd = (int)listener;   /* POSIX wants the highest fd + 1 */
#endif

        /* 1. Which sockets do we want to hear from? All of them. */
        FD_ZERO(&readable);
        FD_SET(listener, &readable);
        for (i = 0; i < TTT_MAX_CLIENTS; i++) {
            if (clients[i].sock == TTT_INVALID_SOCKET)
                continue;
            FD_SET(clients[i].sock, &readable);
#ifndef _WIN32
            if ((int)clients[i].sock > max_fd)
                max_fd = (int)clients[i].sock;
#endif
        }

        /* 2. Sleep until one of them has something, or the deadline. */
        tv.tv_sec = (long)(wait_ms / 1000);
        tv.tv_usec = (long)(wait_ms % 1000) * 1000;
#ifdef _WIN32
        ready = select(0, &readable, NULL, NULL, &tv);   /* Windows ignores the first arg */
#else
        ready = select(max_fd + 1, &readable, NULL, NULL, &tv);
#endif
        if (ready < 0) {
            fprintf(stderr, "[server] select() failed\n");
            break;
        }

        /* 3. Handle whoever is ready. */
        if (FD_ISSET(listener, &readable))
            accept_client(listener);
        for (i = 0; i < TTT_MAX_CLIENTS; i++) {
            if (clients[i].sock != TTT_INVALID_SOCKET && !clients[i].closing &&
                FD_ISSET(clients[i].sock, &readable))
                read_client(i);
        }

        /* 4. Drop the clients that left or misbehaved during this pass. Done
         * last so nothing above touches a slot that was just freed. */
        for (i = 0; i < TTT_MAX_CLIENTS; i++)
            if (clients[i].sock != TTT_INVALID_SOCKET && clients[i].closing)
                remove_client(i);

        /* Later steps: tick game clocks, the matchmaker and the deadlines. */
    }

    ttt_socket_close(listener);
    return 1;
}
