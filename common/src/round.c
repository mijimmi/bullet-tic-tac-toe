#include "round.h"

static long long *clock_of(ttt_round *r, ttt_mark side)
{
    return side == TTT_X ? &r->x_ms : &r->o_ms;
}

static void finish(ttt_round *r, ttt_end_reason why, ttt_mark winner)
{
    r->end = why;
    r->winner = winner;
}

void ttt_round_start(ttt_round *r, long long clock_ms, long long now_ms)
{
    ttt_board_init(&r->board);
    r->x_ms = clock_ms;
    r->o_ms = clock_ms;
    r->turn_started_ms = now_ms;
    r->end = TTT_END_NONE;
    r->winner = TTT_EMPTY;
}

/* Charges the side to move for the time since its turn started. Returns 1
 * if it ran out (and ends the round). */
static int charge(ttt_round *r, long long now_ms)
{
    ttt_mark mover = r->board.turn;
    long long *left = clock_of(r, mover);
    long long used = now_ms - r->turn_started_ms;

    if (used > 0)
        *left -= used;
    r->turn_started_ms = now_ms;
    if (*left <= 0) {
        *left = 0;
        finish(r, TTT_END_TIMEOUT, mover == TTT_X ? TTT_O : TTT_X);
        return 1;
    }
    return 0;
}

ttt_move_result ttt_round_move(ttt_round *r, ttt_mark who, int cell, long long now_ms)
{
    ttt_move_result res;
    ttt_outcome out;
    ttt_board probe;

    if (r->end != TTT_END_NONE)
        return TTT_MOVE_GAME_OVER;

    /* Check the move before charging, so a rejected move from the player
     * who isn't on the clock can't touch anybody's time. */
    probe = r->board;
    res = ttt_board_play(&probe, who, cell);
    if (res != TTT_MOVE_OK)
        return res;
    if (charge(r, now_ms))
        return TTT_MOVE_GAME_OVER;

    r->board = probe;
    out = ttt_board_outcome(&r->board);
    if (out == TTT_X_WINS)
        finish(r, TTT_END_LINE, TTT_X);
    else if (out == TTT_O_WINS)
        finish(r, TTT_END_LINE, TTT_O);
    else if (out == TTT_DRAW)
        finish(r, TTT_END_FULL, TTT_EMPTY);
    return TTT_MOVE_OK;
}

int ttt_round_tick(ttt_round *r, long long now_ms)
{
    if (r->end != TTT_END_NONE)
        return 0;
    if (ttt_round_ms_until_timeout(r, now_ms) > 0)
        return 0;
    return charge(r, now_ms);
}

void ttt_round_forfeit(ttt_round *r, ttt_mark loser, long long now_ms)
{
    if (r->end != TTT_END_NONE)
        return;
    ttt_round_tick(r, now_ms); /* bring the mover's clock up to date */
    if (r->end == TTT_END_NONE)
        finish(r, TTT_END_FORFEIT, loser == TTT_X ? TTT_O : TTT_X);
}

long long ttt_round_ms_left(const ttt_round *r, ttt_mark side, long long now_ms)
{
    long long left = side == TTT_X ? r->x_ms : r->o_ms;
    if (r->end == TTT_END_NONE && side == r->board.turn && now_ms > r->turn_started_ms)
        left -= now_ms - r->turn_started_ms;
    return left < 0 ? 0 : left;
}

char ttt_round_turn_char(const ttt_round *r)
{
    return r->end != TTT_END_NONE ? '-' : (char)r->board.turn;
}

long long ttt_round_ms_until_timeout(const ttt_round *r, long long now_ms)
{
    if (r->end != TTT_END_NONE)
        return -1;
    return ttt_round_ms_left(r, r->board.turn, now_ms);
}
