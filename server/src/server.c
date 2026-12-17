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
#include "match.h"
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
    int            ready;                   /* sent READY in the ready check, or
                                               REMATCH after a round */
} client;

static client clients[TTT_MAX_CLIENTS];

/* One slot per match in progress (a pair of connections); free when active
 * is 0. A connection is never in two matches at once. */
static match matches[TTT_MAX_CLIENTS];

/* Where ratings and stats are saved after each round; NULL (or "") keeps them
 * in memory only. Set in server_run(). */
static const char *stats_save_path;

static player_stats stats_of(const char *nick);   /* below, with the commands */
static match *match_of(int id);                   /* below, with the rounds   */
static void end_round(match *m, long long now_ms);/* below, with the rounds   */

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
    ttt_conn_state state = c->state;
    long long now = ttt_now_ms();
    char junk[512];

    /* Undo whatever the client was part of, then let the foe know. */
    switch (state) {
    case TTT_STATE_WAITING:
        /* Nobody should get paired with a ghost. */
        matchmaker_remove(id);
        break;

    case TTT_STATE_MATCHED: {
        /* Leaving during the ready check counts as not ready: the foe goes
         * straight back into the queue instead of waiting for someone gone.
         * One who had already sent READY goes to the front of it. */
        match *m = match_of(id);
        client *f = c->foe >= 0 ? &clients[c->foe] : NULL;
        if (m)
            m->active = 0;
        if (f && f->sock != TTT_INVALID_SOCKET && !f->closing && f->state == TTT_STATE_MATCHED) {
            int had_ready = f->ready;   /* check before it's cleared */
            f->state = TTT_STATE_WAITING;
            f->foe = -1;
            f->ready = 0;
            if (had_ready)
                matchmaker_enqueue_front(c->foe, stats_of(f->nick).rating, now);
            else
                matchmaker_enqueue(c->foe, stats_of(f->nick).rating, now);
            send_line(c->foe, "%d QUEUED", (int)TTT_OK_QUEUED);
        }
        break;
    }

    case TTT_STATE_IN_GAME: {
        /* Leaving mid-round: the foe wins the round by FORFEIT, the match
         * ends there, and the foe goes back into the queue. */
        match *m = match_of(id);
        int foe = c->foe;
        if (m) {
            ttt_round_forfeit(&m->round, (ttt_mark)c->side, now);
            end_round(m, now);
            m->active = 0;
        }
        if (foe >= 0 && clients[foe].sock != TTT_INVALID_SOCKET && !clients[foe].closing) {
            clients[foe].state = TTT_STATE_WAITING;
            clients[foe].foe = -1;
            matchmaker_enqueue(foe, stats_of(clients[foe].nick).rating, now);
            send_line(foe, "%d QUEUED", (int)TTT_OK_QUEUED);
        }
        break;
    }

    case TTT_STATE_ROUND_OVER: {
        /* The match is still open (both may yet REMATCH or LEAVE); closing
         * the connection ends it like a LEAVE, so the slot is freed and the
         * foe (even one who already sent REMATCH) goes back into the queue. */
        match *m = match_of(id);
        int foe = c->foe;
        if (m)
            m->active = 0;
        if (foe >= 0 && clients[foe].sock != TTT_INVALID_SOCKET && !clients[foe].closing &&
            clients[foe].state == TTT_STATE_ROUND_OVER) {
            clients[foe].state = TTT_STATE_WAITING;
            clients[foe].foe = -1;
            clients[foe].ready = 0;   /* a REMATCH it sent no longer counts */
            matchmaker_enqueue(foe, stats_of(clients[foe].nick).rating, now);
            send_line(foe, "%d QUEUED", (int)TTT_OK_QUEUED);
        }
        break;
    }

    default:
        break;
    }
    matchmaker_forget(id);   /* whoever gets this id next starts clean */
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

/* ---- Matches and rounds ----------------------------------------------------- */

/* The match id is playing in, or NULL. */
static match *match_of(int id)
{
    int i;
    for (i = 0; i < TTT_MAX_CLIENTS; i++)
        if (matches[i].active && (matches[i].a == id || matches[i].b == id))
            return &matches[i];
    return NULL;
}

/* A free match slot, or NULL (there is always one: a match holds two clients). */
static match *free_match(void)
{
    int i;
    for (i = 0; i < TTT_MAX_CLIENTS; i++)
        if (!matches[i].active)
            return &matches[i];
    return NULL;
}

/* 230 BOARD: the board, whose turn it is, and both clocks as of now. */
static void send_board(int id, const match *m, long long now)
{
    char cells[TTT_BOARD_CELLS + 1];
    ttt_board_to_string(&m->round.board, cells);
    send_line(id, "%d BOARD %s %c %lld %lld", (int)TTT_EV_BOARD, cells,
              ttt_round_turn_char(&m->round), ttt_round_ms_left(&m->round, TTT_X, now),
              ttt_round_ms_left(&m->round, TTT_O, now));
}

/* The round is over (LINE, FULL, TIMEOUT or FORFEIT): record the match score
 * and both players' ratings, then send 230 BOARD, 240 RESULT and 231 SET to
 * both players. The rematch window opens now: TTT_ROUND_END_MS + TTT_REMATCH_MS
 * for both to send REMATCH or LEAVE (see PROTOCOL.md, "Rounds and rematches"). */
static void end_round(match *m, long long now)
{
    static const char *const REASONS[] = { "-", "LINE", "FULL", "TIMEOUT", "FORFEIT" };
    client *cx = &clients[m->x_conn];
    client *co = &clients[m->o_conn];
    player_stats *px = players_get_or_create(cx->nick);
    player_stats *po = players_get_or_create(co->nick);
    double score_x = m->round.winner == TTT_X   ? TTT_SCORE_WIN
                     : m->round.winner == TTT_O ? TTT_SCORE_LOSS
                                                : TTT_SCORE_DRAW;
    int delta_x = 0, rating_x, rating_o, winner, pair[2], k;

    ttt_set_record(&m->set, match_result_for_a(m));
    if (px && po) {
        delta_x = players_record_round(px, po, score_x);
        if (players_save(stats_save_path) != 0)
            server_log("warning: couldn't save stats to '%s'", stats_save_path);
        rating_x = px->rating;
        rating_o = po->rating;
    } else {
        rating_x = stats_of(cx->nick).rating;
        rating_o = stats_of(co->nick).rating;
    }
    winner = match_winner_conn(m);

    /* Change state first, then notify. */
    pair[0] = m->a;
    pair[1] = m->b;
    for (k = 0; k < 2; k++)
        clients[pair[k]].state = TTT_STATE_ROUND_OVER;
    m->deadline = now + TTT_ROUND_END_MS + TTT_REMATCH_MS;

    for (k = 0; k < 2; k++) {
        int me = pair[k];
        int is_x = me == m->x_conn;
        const char *word = winner < 0 ? "DRAW" : (winner == me ? "WIN" : "LOSS");

        send_board(me, m, now);
        send_line(me, "%d RESULT %s %s %d %+d", (int)TTT_EV_RESULT, word, REASONS[m->round.end],
                  is_x ? rating_x : rating_o, is_x ? delta_x : -delta_x);
        send_line(me, "%d SET %d %d %d %d", (int)TTT_EV_SET,
                  me == m->a ? m->set.wins_a : m->set.wins_b,
                  me == m->a ? m->set.wins_b : m->set.wins_a, m->set.draws, ttt_set_over(&m->set));
    }
    server_log("round over (%s): %s (X) vs %s (O)", REASONS[m->round.end], cx->nick, co->nick);
}

/* Both players readied: fresh board and clocks, 230 BOARD to both. X's clock
 * only starts running TTT_GET_READY_MS from now (GET READY), so nobody loses
 * time while the board appears. */
static void start_round(match *m, long long now)
{
    int pair[2], k;

    match_start_round(m, now + TTT_GET_READY_MS);
    pair[0] = m->a;
    pair[1] = m->b;
    for (k = 0; k < 2; k++) {
        clients[pair[k]].state = TTT_STATE_IN_GAME;
        clients[pair[k]].ready = 0;
    }
    for (k = 0; k < 2; k++)
        send_board(pair[k], m, now);
}

/* m's sides are picked (match_init or match_next_round): both players are
 * MATCHED and get 220 MATCH for round m->round_no. The ready check
 * (m->deadline) starts now. */
static void begin_ready_check(match *m)
{
    int pair[2], k;

    pair[0] = m->a;
    pair[1] = m->b;
    for (k = 0; k < 2; k++) {
        int me = pair[k], foe = pair[1 - k];
        clients[me].state = TTT_STATE_MATCHED;
        clients[me].foe = foe;
        clients[me].side = me == m->x_conn ? 'X' : 'O';
        clients[me].ready = 0;
    }
    for (k = 0; k < 2; k++) {
        int me = pair[k], foe = pair[1 - k];
        send_line(me, "%d MATCH %c %s %d %d %d", (int)TTT_EV_MATCH, clients[me].side,
                  clients[foe].nick, stats_of(clients[foe].nick).rating, TTT_CLOCK_MS, m->round_no);
    }
}

/* Both sent REMATCH: the next round of the same match, with a new coin flip
 * for X and O, then 220 MATCH <round+1> and the ready check again. The match
 * score carries over. */
static void start_rematch(match *m, long long now)
{
    match_next_round(m, (rand() & 1) ? m->a : m->b, now);
    begin_ready_check(m);
    server_log("rematch, round %d: %s (%c) vs %s (%c)", m->round_no, clients[m->a].nick,
               clients[m->a].side, clients[m->b].nick, clients[m->b].side);
}

/* The ready check ran out: nobody loses rating and the round never starts.
 * A player who sent READY gets 210 QUEUED at the front of the queue; one who
 * didn't is back in the lobby with 211 LEFT_QUEUE. */
static void fail_ready_check(match *m, long long now)
{
    int pair[2], k;

    pair[0] = m->a;
    pair[1] = m->b;
    m->active = 0;

    /* Change state first, then notify. */
    for (k = 0; k < 2; k++) {
        client *c = &clients[pair[k]];
        if (c->ready) {
            c->state = TTT_STATE_WAITING;
            matchmaker_enqueue_front(pair[k], stats_of(c->nick).rating, now);
        } else {
            c->state = TTT_STATE_LOBBY;
        }
    }
    for (k = 0; k < 2; k++) {
        client *c = &clients[pair[k]];
        if (c->ready)
            send_line(pair[k], "%d QUEUED", (int)TTT_OK_QUEUED);
        else
            send_line(pair[k], "%d LEFT_QUEUE", (int)TTT_OK_LEFT_QUEUE);
        c->ready = 0;
    }
    server_log("ready check failed: %s vs %s", clients[m->a].nick, clients[m->b].nick);
}

/* A played match ended with its players going back to the queue (or one of
 * them to the lobby, who may JOIN again): keep the two apart for
 * MM_AVOID_MS so FIND NEW FOE finds someone else if anyone else is waiting.
 * Only while both are still connected: a slot that's closing is forgotten
 * in remove_client, and must not get a fresh entry after that. */
static void avoid_rematching(const match *m, long long now)
{
    const client *a = &clients[m->a], *b = &clients[m->b];

    if (a->sock == TTT_INVALID_SOCKET || a->closing || b->sock == TTT_INVALID_SOCKET || b->closing)
        return;
    matchmaker_avoid(m->a, m->b, now + MM_AVOID_MS);
}

/* The match ends and both players (whoever is still connected) go back into
 * the queue with 210 QUEUED. */
static void requeue_match(match *m, long long now)
{
    int pair[2], k;

    pair[0] = m->a;
    pair[1] = m->b;
    m->active = 0;
    avoid_rematching(m, now);

    /* Change state first, then notify. */
    for (k = 0; k < 2; k++) {
        client *c = &clients[pair[k]];
        if (c->sock == TTT_INVALID_SOCKET || c->closing)
            continue;
        c->state = TTT_STATE_WAITING;
        c->foe = -1;
        c->ready = 0;
        matchmaker_enqueue(pair[k], stats_of(c->nick).rating, now);
    }
    for (k = 0; k < 2; k++) {
        client *c = &clients[pair[k]];
        if (c->sock != TTT_INVALID_SOCKET && !c->closing)
            send_line(pair[k], "%d QUEUED", (int)TTT_OK_QUEUED);
    }
}

/* LEAVE in ROUND_OVER: the match ends and both players go back into the
 * queue, so neither is left waiting on the other. */
static void leave_match(int id, long long now)
{
    match *m = match_of(id);

    if (!m)
        return;   /* can't happen: ROUND_OVER always belongs to a match */
    server_log("match left: %s vs %s", clients[m->a].nick, clients[m->b].nick);
    requeue_match(m, now);
}

/* The rematch window (TTT_ROUND_END_MS + TTT_REMATCH_MS after the RESULT)
 * ran out with both players still ROUND_OVER. When the match is over
 * (231 SET ... 1), both go back into the queue. Otherwise at most one sent
 * REMATCH (both would have started the next round): that player goes back
 * into the queue with 210 QUEUED, and one who chose nothing goes back to the
 * lobby with 211 LEFT_QUEUE. */
static void rematch_timeout(match *m, long long now)
{
    int pair[2], k;

    if (ttt_set_over(&m->set)) {
        server_log("rematch window closed (set over): %s vs %s", clients[m->a].nick, clients[m->b].nick);
        requeue_match(m, now);
        return;
    }
    server_log("rematch window closed: %s vs %s", clients[m->a].nick, clients[m->b].nick);
    pair[0] = m->a;
    pair[1] = m->b;
    m->active = 0;
    avoid_rematching(m, now);

    /* Change state first, then notify. */
    for (k = 0; k < 2; k++) {
        client *c = &clients[pair[k]];
        if (c->sock == TTT_INVALID_SOCKET || c->closing)
            continue;
        c->foe = -1;
        if (c->ready) {
            c->state = TTT_STATE_WAITING;
            matchmaker_enqueue(pair[k], stats_of(c->nick).rating, now);
        } else {
            c->state = TTT_STATE_LOBBY;
        }
    }
    for (k = 0; k < 2; k++) {
        client *c = &clients[pair[k]];
        if (c->sock == TTT_INVALID_SOCKET || c->closing)
            continue;
        if (c->ready)
            send_line(pair[k], "%d QUEUED", (int)TTT_OK_QUEUED);
        else
            send_line(pair[k], "%d LEFT_QUEUE", (int)TTT_OK_LEFT_QUEUE);
        c->ready = 0;
    }
}

/* Ready-check and rematch deadlines and the bullet clocks. Runs after the
 * disconnects are handled, so it never touches a slot that just went away. */
static void tick_matches(long long now)
{
    int i;

    for (i = 0; i < TTT_MAX_CLIENTS; i++) {
        match *m = &matches[i];
        if (!m->active)
            continue;

        /* Ready check ran out while both were still MATCHED. */
        if (clients[m->a].state == TTT_STATE_MATCHED && clients[m->b].state == TTT_STATE_MATCHED &&
            now >= m->deadline) {
            fail_ready_check(m, now);
            continue;
        }

        /* Rematch window ran out while both were still ROUND_OVER. */
        if (clients[m->a].state == TTT_STATE_ROUND_OVER &&
            clients[m->b].state == TTT_STATE_ROUND_OVER && now >= m->deadline) {
            rematch_timeout(m, now);
            continue;
        }

        /* The side to move's clock reached 0: it loses on TIMEOUT. */
        if (clients[m->a].state == TTT_STATE_IN_GAME && clients[m->b].state == TTT_STATE_IN_GAME &&
            ttt_round_tick(&m->round, now))
            end_round(m, now);
    }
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
    /* ROUND_OVER: "leave match" ends it and both go back into the queue. */
    leave_match(id, ttt_now_ms());
}

/* READY: the sender gets nothing back; the foe gets 222 OPP_READY. Once both
 * have sent READY the round starts: 230 BOARD to both (first clock to move
 * only starts running TTT_GET_READY_MS later). A second READY is ignored. */
static void cmd_ready(int id)
{
    client *c = &clients[id];
    client *f;
    match *m;

    if (c->ready)
        return;   /* already in: only the foe's READY can start the round */
    if (c->foe < 0 || clients[c->foe].sock == TTT_INVALID_SOCKET || clients[c->foe].closing ||
        clients[c->foe].state != TTT_STATE_MATCHED)
        return;   /* foe is leaving: remove_client re-queues us at the end of this pass */

    f = &clients[c->foe];
    c->ready = 1;
    send_line(c->foe, "%d OPP_READY", (int)TTT_EV_OPP_READY);
    if (!f->ready || f->closing)
        return;   /* wait for the foe to send READY too */

    m = match_of(id);
    if (m)
        start_round(m, ttt_now_ms());
}

/* MOVE <cell>: 0..8, top-left to bottom-right. The mover's clock is charged
 * first (in ttt_round_move): if it ran out the mover loses on TIMEOUT even
 * though the move itself was legal. A rejected move changes nothing. */
static void cmd_move(int id, const char *arg)
{
    match *m = match_of(id);
    char *end;
    long cell;
    ttt_move_result res;
    long long now = ttt_now_ms();

    if (!m) {
        send_error(id, TTT_ERR_WRONG_STATE, "WRONG_STATE");
        return;
    }
    /* GET READY: the board is up, but the round (and X's clock) only starts
     * TTT_GET_READY_MS after both readied. */
    if (now < m->round.turn_started_ms) {
        send_error(id, TTT_ERR_WRONG_STATE, "WRONG_STATE");
        return;
    }
    cell = strtol(arg, &end, 10);
    if (arg[0] == '\0' || *end != '\0' || cell < 0 || cell > TTT_BOARD_CELLS - 1) {
        send_error(id, TTT_ERR_BAD_CELL, "BAD_CELL");
        return;
    }
    res = ttt_round_move(&m->round, match_mark_of(m, id), (int)cell, now);
    if (res == TTT_MOVE_BAD_CELL) {
        send_error(id, TTT_ERR_BAD_CELL, "BAD_CELL");
        return;
    }
    if (res == TTT_MOVE_CELL_TAKEN) {
        send_error(id, TTT_ERR_CELL_TAKEN, "CELL_TAKEN");
        return;
    }
    if (res == TTT_MOVE_NOT_YOUR_TURN) {
        send_error(id, TTT_ERR_NOT_YOUR_TURN, "NOT_YOUR_TURN");
        return;
    }
    if (res == TTT_MOVE_GAME_OVER) {
        end_round(m, now);   /* the mover's clock ran out: TIMEOUT */
        return;
    }
    if (m->round.end != TTT_END_NONE)
        end_round(m, now);   /* a line or a full board */
    else {
        send_board(m->a, m, now);
        send_board(m->b, m, now);
    }
}

/* REMATCH: the sender gets nothing back; the foe gets 223 OPP_REMATCH. Once
 * both have sent it, the next round starts (220 MATCH <round+1>, then the
 * ready check). Once the match is over (231 SET ... 1) only LEAVE remains,
 * so REMATCH gets 403. A second REMATCH is ignored. */
static void cmd_rematch(int id)
{
    client *c = &clients[id];
    client *f;
    match *m = match_of(id);

    if (!m || ttt_set_over(&m->set)) {
        send_error(id, TTT_ERR_WRONG_STATE, "WRONG_STATE");
        return;
    }
    if (c->ready)
        return;   /* already asked: only the foe's REMATCH can start the round */
    if (c->foe < 0 || clients[c->foe].sock == TTT_INVALID_SOCKET || clients[c->foe].closing ||
        clients[c->foe].state != TTT_STATE_ROUND_OVER)
        return;   /* foe is leaving: remove_client re-queues us at the end of this pass */

    f = &clients[c->foe];
    c->ready = 1;
    send_line(c->foe, "%d OPP_REMATCH", (int)TTT_EV_OPP_REMATCH);
    if (!f->ready || f->closing)
        return;   /* wait for the foe to send REMATCH too */

    start_rematch(m, ttt_now_ms());
}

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
    /* Send each line at once. With Nagle on, a 230 BOARD could sit in the
     * buffer until the previous one is acknowledged while a clock runs. */
    if (ttt_socket_set_nodelay(s) != 0)
        server_log("warning: couldn't turn off Nagle's algorithm");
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

/* The matchmaker paired a and b: flip the coin for X and O, start a fresh
 * match and tell both (220 MATCH: round 1). The ready check (TTT_READY_MS)
 * comes next. */
static void on_pair(int a, int b, void *user)
{
    long long now = ttt_now_ms();
    match *m = free_match();
    int x = (rand() & 1) ? a : b;
    int pair[2];
    int k;

    (void)user;
    if (!m) {
        /* Can't happen (a match holds two clients and there are slots for
         * TTT_MAX_CLIENTS), but don't put them back in the queue:
         * matchmaker_tick would pair the same two again and again. Both go
         * back to the lobby with 211 instead. */
        server_log("no free match slot for %s and %s; sent both back to the lobby",
                   clients[a].nick, clients[b].nick);
        pair[0] = a;
        pair[1] = b;
        for (k = 0; k < 2; k++) {
            clients[pair[k]].state = TTT_STATE_LOBBY;
            clients[pair[k]].foe = -1;
            send_line(pair[k], "%d LEFT_QUEUE", (int)TTT_OK_LEFT_QUEUE);
        }
        return;
    }
    match_init(m, a, b, x, now);
    begin_ready_check(m);
    server_log("paired %s (%c) with %s (%c)", clients[a].nick, clients[a].side,
               clients[b].nick, clients[b].side);
}

/* ---- The loop --------------------------------------------------------------- */

/* How long select() may sleep: the nearest ready-check or rematch deadline or
 * bullet clock, and never more than 1 s (so the matchmaker gets a look in). */
static long long ms_until_next_deadline(void)
{
    long long now = ttt_now_ms();
    long long wait = 1000;
    int i;

    for (i = 0; i < TTT_MAX_CLIENTS; i++) {
        const match *m = &matches[i];
        long long left;

        if (!m->active)
            continue;
        /* Ready check: MATCHED until both have sent READY. */
        if (clients[m->a].state == TTT_STATE_MATCHED || clients[m->b].state == TTT_STATE_MATCHED) {
            left = m->deadline - now;
            if (left < wait)
                wait = left;
        }
        /* Rematch window: ROUND_OVER until someone leaves or the time is up. */
        if (clients[m->a].state == TTT_STATE_ROUND_OVER || clients[m->b].state == TTT_STATE_ROUND_OVER) {
            left = m->deadline - now;
            if (left < wait)
                wait = left;
        }
        /* Bullet clocks: the side to move's time left. */
        if (clients[m->a].state == TTT_STATE_IN_GAME && clients[m->b].state == TTT_STATE_IN_GAME) {
            left = ttt_round_ms_until_timeout(&m->round, now);
            if (left >= 0 && left < wait)
                wait = left;
        }
    }
    return wait < 0 ? 0 : wait;
}

int server_run(const server_config *cfg)
{
    ttt_socket listener, udp;
    const char *save_path = cfg->stats_path;   /* NULL: don't save this run */
    int i;

    for (i = 0; i < TTT_MAX_CLIENTS; i++) {
        clients[i].sock = TTT_INVALID_SOCKET;
        matches[i].active = 0;
    }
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
    stats_save_path = save_path;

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
        long long now, wait_ms = ms_until_next_deadline();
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
        now = ttt_now_ms();
        matchmaker_tick(now, on_pair, NULL);

        /* 6. Ready-check deadlines and the bullet clocks. After step 4 too,
         * so a slot that just went away isn't touched. */
        tick_matches(now);
    }

    if (udp != TTT_INVALID_SOCKET)
        ttt_socket_close(udp);
    ttt_socket_close(listener);
    return 1;
}
