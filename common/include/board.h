/*
 * board.h - pure tic-tac-toe rules, no I/O.
 *
 * The server uses this to validate moves; the client can use it to draw
 * the board and highlight the winning line.
 */
#ifndef TTT_BOARD_H
#define TTT_BOARD_H

#define TTT_BOARD_CELLS 9

typedef enum { TTT_EMPTY = '.', TTT_X = 'X', TTT_O = 'O' } ttt_mark;

typedef enum {
    TTT_MOVE_OK = 0,
    TTT_MOVE_BAD_CELL,    /* outside 0..8      */
    TTT_MOVE_CELL_TAKEN,
    TTT_MOVE_NOT_YOUR_TURN,
    TTT_MOVE_GAME_OVER
} ttt_move_result;

typedef enum {
    TTT_ONGOING = 0,
    TTT_X_WINS,
    TTT_O_WINS,
    TTT_DRAW
} ttt_outcome;

typedef struct {
    char     cells[TTT_BOARD_CELLS]; /* row-major, values are ttt_mark */
    ttt_mark turn;                   /* whose move it is               */
} ttt_board;

void            ttt_board_init(ttt_board *b);
ttt_move_result ttt_board_play(ttt_board *b, ttt_mark who, int cell);
ttt_outcome     ttt_board_outcome(const ttt_board *b);

/* Writes the 9-char form used on the wire, e.g. "X.O..X...", plus '\0'. */
void            ttt_board_to_string(const ttt_board *b, char out[TTT_BOARD_CELLS + 1]);

/* Reads the wire form back: 9 chars of X, O or '.', and whose turn it is
 * ('X', 'O', or '-' once the round is over). Returns 0 if it doesn't parse. */
int             ttt_board_from_string(ttt_board *b, const char *cells, char turn);

/* If someone has three in a row, writes the three cells (in order along
 * the line) to out and returns the mark that owns it; else TTT_EMPTY. */
ttt_mark        ttt_board_winning_line(const ttt_board *b, int out[3]);

#endif /* TTT_BOARD_H */
