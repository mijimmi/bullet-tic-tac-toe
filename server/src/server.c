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
#include <stdlib.h>
#include <string.h>

#include "discovery.h"
#include "matchmaker.h"
#include "net.h"
#include "players.h"
#include "protocol.h"
#include "rating.h"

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
    int            foe;                     /* opponent's id once MATCHED, else -1 */
    char           side;                    /* 'X' or 'O' this round */
} client;

static client clients[TTT_MAX_CLIENTS];

static player_stats stats_of(const char *nick);   /* below, with the commands */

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
            clients[i].foe = -1;
            return i;
        }
    }
    return -1;   /* full */
}

static void remove_client(int id)
{
    client *c = &clients[id];
    char junk[512];

    /* Leaving while queued: nobody should get paired with a ghost. */
    if (c->state == TTT_STATE_WAITING)
        matchmaker_remove(id);

    /* Leaving while MATCHED counts as not ready: the foe goes straight back
     * into the queue instead of waiting for someone who's gone.
     * Later steps: IN_GAME (forfeit) and ROUND_OVER. */
    if (c->state == TTT_STATE_MATCHED && c->foe >= 0) {
        client *f = &clients[c->foe];
        if (f->sock != TTT_INVALID_SOCKET && f->state == TTT_STATE_MATCHED) {
            f->state = TTT_STATE_WAITING;
            f->foe = -1;
            matchmaker_enqueue(c->foe, stats_of(f->nick).rating, ttt_now_ms());
            send_line(c->foe, "%d QUEUED", (int)TTT_OK_QUEUED);
        }
    }
    server_log("client %d disconnected%s%s", id, c->nick[0] ? ": " : "", c->nick);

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

/* ---- Commands --------------------------------------------------------------- */

static void send_error(int id, ttt_status code, const char *keyword)
{
    send_line(id, "%d %s", (int)code, keyword);
}

/* The connection (other than id) logged in as nick, or -1. */
static int find_by_nick(const char *nick, int except_id)
{
    int i;
    for (i = 0; i < TTT_MAX_CLIENTS; i++)
        if (i != except_id && clients[i].sock != TTT_INVALID_SOCKET &&
            clients[i].state != TTT_STATE_CONNECTED && strcmp(clients[i].nick, nick) == 0)
            return i;
    return -1;
}

/* This player's stats, read-only: a login or STATS check must not create a
 * permanent entry. Not found (or never played) looks like a fresh player. */
static player_stats stats_of(const char *nick)
{
    player_stats fresh;
    player_stats *p = players_find(nick);
    if (p)
        return *p;
    memset(&fresh, 0, sizeof fresh);
    strncpy(fresh.nick, nick, TTT_MAX_NICK);
    fresh.rating = TTT_RATING_START;
    return fresh;
}

/* "<code> <word> <nick> <rating> <w> <l> <d> <streak> <best_streak>", the
 * shape both 200 WELCOME and 250 STATS use. */
static void send_stats(int id, ttt_status code, const char *word, const player_stats *st)
{
    send_line(id, "%d %s %s %d %d %d %d %d %d", (int)code, word, st->nick, st->rating, st->wins,
              st->losses, st->draws, st->streak, st->best_streak);
}

/* Check 1, syntax: does the command have the argument it needs (and none it
 * doesn't)? STATS may go either way. */
static int arg_ok(ttt_command cmd, const char *arg)
{
    switch (cmd) {
    case TTT_CMD_LOGIN:
    case TTT_CMD_MOVE:
        return arg[0] != '\0';
    case TTT_CMD_STATS:
        return 1;
    default:
        return arg[0] == '\0';
    }
}

/* Check 3, state: is cmd allowed in this state? (The table in PROTOCOL.md.) */
static int allowed_in_state(ttt_command cmd, ttt_conn_state st)
{
    switch (cmd) {
    case TTT_CMD_LOGIN:   return st == TTT_STATE_CONNECTED;
    case TTT_CMD_JOIN:    return st == TTT_STATE_LOBBY;
    case TTT_CMD_LEAVE:   return st == TTT_STATE_WAITING || st == TTT_STATE_ROUND_OVER;
    case TTT_CMD_READY:   return st == TTT_STATE_MATCHED;
    case TTT_CMD_REMATCH: return st == TTT_STATE_ROUND_OVER;
    case TTT_CMD_MOVE:    return st == TTT_STATE_IN_GAME;
    case TTT_CMD_STATS:   /* any state once logged in (check 2 did that) */
    case TTT_CMD_PING:
    case TTT_CMD_QUIT:    return 1;
    default:              return 0;
    }
}

static void cmd_login(int id, const char *nick)
{
    client *c = &clients[id];
    player_stats st;

    if (!ttt_nick_is_valid(nick)) {
        send_error(id, TTT_ERR_BAD_NICK, "BAD_NICK");
        return;
    }
    if (find_by_nick(nick, id) >= 0) {
        send_error(id, TTT_ERR_NICK_TAKEN, "NICK_TAKEN");
        return;
    }
    strcpy(c->nick, nick);   /* fits: ttt_nick_is_valid checked the length */
    c->state = TTT_STATE_LOBBY;
    st = stats_of(nick);
    send_stats(id, TTT_OK_WELCOME, "WELCOME", &st);
}

static void cmd_join(int id)
{
    clients[id].state = TTT_STATE_WAITING;
    matchmaker_enqueue(id, stats_of(clients[id].nick).rating, ttt_now_ms());
    send_line(id, "%d QUEUED", (int)TTT_OK_QUEUED);
}

static void cmd_leave(int id)
{
    client *c = &clients[id];
    if (c->state == TTT_STATE_WAITING) {
        matchmaker_remove(id);
        c->state = TTT_STATE_LOBBY;
        send_line(id, "%d LEFT_QUEUE", (int)TTT_OK_LEFT_QUEUE);
        return;
    }
    /* ROUND_OVER: "leave match" ends it, both back in the queue (later step). */
    send_error(id, TTT_ERR_SERVER, "SERVER_ERROR not implemented yet");
}

/* Placeholders: the state check already passed; the rest comes later. */
static void cmd_ready(int id)              { send_error(id, TTT_ERR_SERVER, "SERVER_ERROR not implemented yet"); }
static void cmd_rematch(int id)            { send_error(id, TTT_ERR_SERVER, "SERVER_ERROR not implemented yet"); }
static void cmd_move(int id, const char *a){ (void)a; send_error(id, TTT_ERR_SERVER, "SERVER_ERROR not implemented yet"); }

/* STATS [nick]: Someone logged in who has no games recorded yet gets fresh numbers; 
 * a nick that's neither saved nor online (or an invalid one) gets 410, 
 * like the local referee does. */
static void cmd_stats(int id, const char *nick)
{
    player_stats st;

    if (!nick[0])
        nick = clients[id].nick;
    else if (!players_find(nick) && find_by_nick(nick, -1) < 0) {
        send_error(id, TTT_ERR_BAD_NICK, "BAD_NICK");
        return;
    }
    st = stats_of(nick);
    send_stats(id, TTT_OK_STATS, "STATS", &st);
}

/* One complete line from a client, without the "\n" (or "\r\n"). Checks in
 * the order ARCHITECTURE.md gives: syntax, logged in, state, then the
 * command's own rules. */
static void handle_line(int id, const char *line)
{
    client *c = &clients[id];
    char arg[TTT_MAX_LINE];
    ttt_command cmd = ttt_parse_command(line, arg, sizeof arg);

    server_log("client %d: %s", id, line);

    /* 1. Syntax. */
    if (cmd == TTT_CMD_UNKNOWN || !arg_ok(cmd, arg)) {
        send_error(id, TTT_ERR_BAD_COMMAND, "BAD_COMMAND");
        return;
    }
    /* 2. Logged in. */
    if (c->state == TTT_STATE_CONNECTED && cmd != TTT_CMD_LOGIN && cmd != TTT_CMD_PING &&
        cmd != TTT_CMD_QUIT) {
        send_error(id, TTT_ERR_NOT_LOGGED_IN, "NOT_LOGGED_IN");
        return;
    }
    /* 3. State. */
    if (!allowed_in_state(cmd, c->state)) {
        send_error(id, TTT_ERR_WRONG_STATE, "WRONG_STATE");
        return;
    }
    /* 4. The command itself. */
    switch (cmd) {
    case TTT_CMD_LOGIN:   cmd_login(id, arg); break;
    case TTT_CMD_JOIN:    cmd_join(id); break;
    case TTT_CMD_LEAVE:   cmd_leave(id); break;
    case TTT_CMD_READY:   cmd_ready(id); break;
    case TTT_CMD_REMATCH: cmd_rematch(id); break;
    case TTT_CMD_MOVE:    cmd_move(id, arg); break;
    case TTT_CMD_STATS:   cmd_stats(id, arg); break;
    case TTT_CMD_PING:    send_line(id, "%d PONG", (int)TTT_OK_PONG); break;
    case TTT_CMD_QUIT:
        send_line(id, "%d BYE", (int)TTT_OK_BYE);
        c->closing = 1;
        break;
    default:
        break;
    }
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

/* ---- Pairing ---------------------------------------------------------------- */

/* The matchmaker paired a and b: flip the coin for X and O and tell both.
 * Round 1; the ready check (TTT_READY_MS) comes next. */
static void on_pair(int a, int b, void *user)
{
    int x = (rand() & 1) ? a : b;
    int pair[2];
    int k;

    (void)user;
    pair[0] = a;
    pair[1] = b;
    for (k = 0; k < 2; k++) {
        int me = pair[k], foe = pair[1 - k];
        clients[me].state = TTT_STATE_MATCHED;
        clients[me].foe = foe;
        clients[me].side = me == x ? 'X' : 'O';
    }
    for (k = 0; k < 2; k++) {
        int me = pair[k], foe = pair[1 - k];
        send_line(me, "%d MATCH %c %s %d %d 1", (int)TTT_EV_MATCH, clients[me].side,
                  clients[foe].nick, stats_of(clients[foe].nick).rating, TTT_CLOCK_MS);
    }
    server_log("paired %s (%c) with %s (%c)", clients[a].nick, clients[a].side,
               clients[b].nick, clients[b].side);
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
    ttt_socket listener, udp;
    const char *save_path = cfg->stats_path;   /* NULL: don't save this run */
    int i;

    for (i = 0; i < TTT_MAX_CLIENTS; i++)
        clients[i].sock = TTT_INVALID_SOCKET;
    srand((unsigned)ttt_now_ms());   /* a different coin flip every run */

    /* Saved stats, if any. A failed load may have read only part of the
     * file, so never save over it this run: keep stats in memory only. */
    if (players_load(save_path) != 0) {
        server_log("warning: couldn't load all of '%s'; not saving stats this run, so it "
                   "isn't overwritten",
                   save_path);
        save_path = NULL;
    } else if (save_path && save_path[0])
        server_log("stats file: %s", save_path);
    else
        server_log("stats kept in memory only");

    listener = open_listen_socket(cfg->tcp_port);
    if (listener == TTT_INVALID_SOCKET) {
        fprintf(stderr, "[server] can't listen on TCP port %d (in use?)\n", cfg->tcp_port);
        return 1;
    }
    server_log("'%s' listening on TCP %d", cfg->name, cfg->tcp_port);

    /* Without discovery players can still connect by IP, so carry on. */
    udp = discovery_open();
    if (udp == TTT_INVALID_SOCKET)
        server_log("warning: discovery off, UDP %d is busy (clients need --server)",
                   TTT_DISCOVERY_PORT);
    else
        server_log("discovery on UDP %d", TTT_DISCOVERY_PORT);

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
        if (udp != TTT_INVALID_SOCKET) {
            FD_SET(udp, &readable);
#ifndef _WIN32
            if ((int)udp > max_fd)
                max_fd = (int)udp;
#endif
        }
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
        if (udp != TTT_INVALID_SOCKET && FD_ISSET(udp, &readable))
            discovery_handle(udp, cfg->tcp_port, cfg->name);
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

        /* 5. Pair whoever can be paired now. After step 4, so nobody gets
         * paired with someone who just left. */
        matchmaker_tick(ttt_now_ms(), on_pair, NULL);

        /* Later steps: tick game clocks and the ready/rematch deadlines.
         * When a round ends: players_get_or_create both nicks, then delta =
         * players_record_round(winner-or-X, other, score) for 240 RESULT,
         * then players_save(save_path). */
    }

    if (udp != TTT_INVALID_SOCKET)
        ttt_socket_close(udp);
    ttt_socket_close(listener);
    return 1;
}
