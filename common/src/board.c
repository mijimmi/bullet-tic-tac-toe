#include "board.h"

#include <string.h>

/* The eight ways to get three in a row: rows, columns, diagonals. */
static const int LINES[8][3] = {
    {0, 1, 2}, {3, 4, 5}, {6, 7, 8}, {0, 3, 6}, {1, 4, 7}, {2, 5, 8}, {0, 4, 8}, {2, 4, 6},
};

void ttt_board_init(ttt_board *b)
{
    memset(b->cells, TTT_EMPTY, sizeof b->cells);
    b->turn = TTT_X;
}

ttt_mark ttt_board_winning_line(const ttt_board *b, int out[3])
{
    int i;
    for (i = 0; i < 8; i++) {
        char c = b->cells[LINES[i][0]];
        if (c != TTT_EMPTY && c == b->cells[LINES[i][1]] && c == b->cells[LINES[i][2]]) {
            if (out) {
                out[0] = LINES[i][0];
                out[1] = LINES[i][1];
                out[2] = LINES[i][2];
            }
            return (ttt_mark)c;
        }
    }
    return TTT_EMPTY;
}

ttt_outcome ttt_board_outcome(const ttt_board *b)
{
    int i;
    ttt_mark w = ttt_board_winning_line(b, NULL);

    if (w == TTT_X)
        return TTT_X_WINS;
    if (w == TTT_O)
        return TTT_O_WINS;
    for (i = 0; i < TTT_BOARD_CELLS; i++)
        if (b->cells[i] == TTT_EMPTY)
            return TTT_ONGOING;
    return TTT_DRAW;
}

ttt_move_result ttt_board_play(ttt_board *b, ttt_mark who, int cell)
{
    if (ttt_board_outcome(b) != TTT_ONGOING)
        return TTT_MOVE_GAME_OVER;
    if (cell < 0 || cell >= TTT_BOARD_CELLS)
        return TTT_MOVE_BAD_CELL;
    if (who != b->turn)
        return TTT_MOVE_NOT_YOUR_TURN;
    if (b->cells[cell] != TTT_EMPTY)
        return TTT_MOVE_CELL_TAKEN;

    b->cells[cell] = (char)who;
    b->turn = who == TTT_X ? TTT_O : TTT_X;
    return TTT_MOVE_OK;
}

void ttt_board_to_string(const ttt_board *b, char out[TTT_BOARD_CELLS + 1])
{
    memcpy(out, b->cells, TTT_BOARD_CELLS);
    out[TTT_BOARD_CELLS] = '\0';
}

int ttt_board_from_string(ttt_board *b, const char *cells, char turn)
{
    int i;
    if (!cells || strlen(cells) != TTT_BOARD_CELLS)
        return 0;
    for (i = 0; i < TTT_BOARD_CELLS; i++)
        if (cells[i] != TTT_X && cells[i] != TTT_O && cells[i] != TTT_EMPTY)
            return 0;
    if (turn != TTT_X && turn != TTT_O && turn != '-')
        return 0;
    memcpy(b->cells, cells, TTT_BOARD_CELLS);
    /* '-' (round over) is kept as X's turn: nobody can move anyway once
     * ttt_board_outcome says it's over, and a timeout is the caller's to track. */
    b->turn = turn == TTT_O ? TTT_O : TTT_X;
    return 1;
}
