#include "board.h"

void ttt_board_init(ttt_board *b)
{
    /* TODO(game): clear cells to TTT_EMPTY, X moves first. */
    (void)b;
}

ttt_move_result ttt_board_play(ttt_board *b, ttt_mark who, int cell)
{
    /* TODO(game): validate turn, range, empty cell; place mark; flip turn. */
    (void)b; (void)who; (void)cell;
    return TTT_MOVE_GAME_OVER;
}

ttt_outcome ttt_board_outcome(const ttt_board *b)
{
    /* TODO(game): check the 8 lines, then full board = draw. */
    (void)b;
    return TTT_ONGOING;
}

void ttt_board_to_string(const ttt_board *b, char out[TTT_BOARD_CELLS + 1])
{
    /* TODO(game): copy cells into out and terminate. */
    (void)b;
    out[0] = '\0';
}
