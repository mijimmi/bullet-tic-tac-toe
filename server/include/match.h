/*
 * match.h - one match (a set of rounds) between two connections.
 *
 * Pure state: no sockets and no I/O. server.c owns the messages and checks
 * the ready/rematch deadline; the board and both bullet clocks live in
 * ttt_round (common/src/round.c), the match score in ttt_set.
 */
#ifndef TTT_MATCH_H
#define TTT_MATCH_H

#include "round.h"
#include "set.h"

typedef struct {
    int       active;          /* 1 while this slot holds a match          */
    int       a, b;            /* connection ids; a is "side A" of the set */
    int       x_conn, o_conn;  /* connection playing X / O this round      */
    int       round_no;        /* 1..TTT_SET_MAX_ROUNDS                    */
    ttt_round round;           /* board + both bullet clocks               */
    ttt_set   set;             /* a = a, b = b; sides flip every round     */
    long long deadline;        /* ttt_now_ms() the ready check or rematch
                                  window gives up                           */
} match;

/* Round 1 between a and b (x_conn plays X): 0-0 match score, ready check
 * ending TTT_READY_MS from now_ms. */
void match_init(match *m, int a, int b, int x_conn, long long now_ms);

/* Both chose REMATCH: the next round (round_no + 1) with x_conn playing X
 * (a new coin flip). The match score is kept; the ready check ends
 * TTT_READY_MS from now_ms. */
void match_next_round(match *m, int x_conn, long long now_ms);

/* Fresh board and clocks for this round. X's clock only starts running at
 * start_ms: pass now + TTT_GET_READY_MS so nobody loses time while the
 * board appears. */
void match_start_round(match *m, long long start_ms);

/* The mark conn plays this round (conn is x_conn or o_conn). */
ttt_mark match_mark_of(const match *m, int conn);

/* The connection that won the round, or -1 for a draw. */
int match_winner_conn(const match *m);

/* The round's score from side a's point of view: 1 (a won), -1 (b won),
 * 0 (draw). Pass it to ttt_set_record(). */
int match_result_for_a(const match *m);

#endif
