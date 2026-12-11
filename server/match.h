/*
 * match.h - one running game between two connections.
 *
 * Owns the board and the two bullet clocks. Only the side to move has a
 * running clock. When a clock reaches 0 that player loses by TIMEOUT.
 */
#ifndef TTT_MATCH_H
#define TTT_MATCH_H

#include "board.h"

typedef enum {
    MATCH_END_NONE = 0,
    MATCH_END_LINE,     /* three in a row  */
    MATCH_END_DRAW,     /* board full      */
    MATCH_END_TIMEOUT,  /* clock ran out   */
    MATCH_END_FORFEIT   /* player left     */
} match_end_reason;

typedef struct {
    int        id;
    int        conn_x, conn_o;      /* indexes into the server's clients */
    ttt_board  board;
    long long  x_ms_left, o_ms_left;
    long long  turn_started_ms;     /* ttt_now_ms() when this turn began */
    match_end_reason end;
} match;

void match_start(match *m, int id, int conn_x, int conn_o, long long now_ms);

/* Applies a move from conn. Returns a ttt_move_result. */
int  match_play(match *m, int conn, int cell, long long now_ms);

/* Checks clocks; sets m->end on timeout. Returns 1 if the match ended. */
int  match_tick(match *m, long long now_ms);

/* Milliseconds until the side to move flags (for the select() timeout). */
long long match_ms_until_timeout(const match *m, long long now_ms);

#endif
