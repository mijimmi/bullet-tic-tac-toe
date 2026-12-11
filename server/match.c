#include "match.h"

#include "protocol.h"

void match_start(match *m, int id, int conn_x, int conn_o, long long now_ms)
{
    /* TODO(server): init board, both clocks = TTT_CLOCK_MS. */
    (void)m; (void)id; (void)conn_x; (void)conn_o; (void)now_ms;
}

int match_play(match *m, int conn, int cell, long long now_ms)
{
    /* TODO(server): charge elapsed time to mover, ttt_board_play(),
     * check outcome, start the other clock. */
    (void)m; (void)conn; (void)cell; (void)now_ms;
    return TTT_MOVE_GAME_OVER;
}

int match_tick(match *m, long long now_ms)
{
    (void)m; (void)now_ms;
    return 0;
}

long long match_ms_until_timeout(const match *m, long long now_ms)
{
    (void)m; (void)now_ms;
    return TTT_CLOCK_MS;
}
