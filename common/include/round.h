/*
 * round.h - one round of bullet tic-tac-toe: the board plus both clocks.
 *
 * Pure logic, no I/O: the caller passes the time in (ttt_now_ms() on the
 * server, the frame clock in the client's local test mode, made-up
 * numbers in tests). Each player has clock_ms for the whole round; only
 * the side to move is charged, and nothing is added back after a move.
 * A side whose clock reaches 0 loses on TIMEOUT, even if the move it was
 * about to make was legal.
 */
#ifndef TTT_ROUND_H
#define TTT_ROUND_H

#include "board.h"

typedef enum {
    TTT_END_NONE = 0,
    TTT_END_LINE,     /* three in a row        */
    TTT_END_FULL,     /* board full: a draw     */
    TTT_END_TIMEOUT,  /* a clock ran out        */
    TTT_END_FORFEIT   /* a player left          */
} ttt_end_reason;

typedef struct {
    ttt_board      board;
    long long      x_ms, o_ms;       /* time left, as of turn_started_ms */
    long long      turn_started_ms;  /* when the side to move started thinking */
    ttt_end_reason end;
    ttt_mark       winner;           /* TTT_X or TTT_O; TTT_EMPTY for a draw or while ongoing */
} ttt_round;

/* Fresh board, X to move, both clocks at clock_ms, X's clock running from now. */
void ttt_round_start(ttt_round *r, long long clock_ms, long long now_ms);

/* Plays who's move at cell. Time is charged first: if who's clock has run
 * out the round ends by TIMEOUT and this returns TTT_MOVE_GAME_OVER.
 * A rejected move (bad cell, taken, not your turn) changes nothing. */
ttt_move_result ttt_round_move(ttt_round *r, ttt_mark who, int cell, long long now_ms);

/* Ends the round by TIMEOUT if the side to move has run out. Returns 1 on
 * the call that ends it. Call it often (every select() pass / frame). */
int ttt_round_tick(ttt_round *r, long long now_ms);

/* The player whose mark is `loser` left: the other wins by FORFEIT. */
void ttt_round_forfeit(ttt_round *r, ttt_mark loser, long long now_ms);

/* side's time left right now (never below 0). */
long long ttt_round_ms_left(const ttt_round *r, ttt_mark side, long long now_ms);

/* Whose turn it is: TTT_X or TTT_O, or '-' once the round is over (as
 * sent in 230 BOARD). */
char ttt_round_turn_char(const ttt_round *r);

/* Milliseconds until the side to move flags; for the select() timeout. */
long long ttt_round_ms_until_timeout(const ttt_round *r, long long now_ms);

#endif /* TTT_ROUND_H */
