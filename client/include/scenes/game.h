/*
 * game.h - the board screen (scene GAME): one round, then the choice to
 * play another.
 *
 * Shows both players (name, side, rating, W-L-D, clock), the match score
 * and the board. It only ever learns what's happening from protocol
 * messages (230 BOARD, 240 RESULT, 231 SET, 223 OPP_REMATCH; see
 * docs/PROTOCOL.md), so it works the same against the real server or the
 * local test referee. The clocks count down on screen from the last BOARD;
 * the server's numbers are the ones that count.
 *
 * Every mark lands with a small slash (X) or hammer stamp (O), and a
 * round won on a line ends with the winner breaking the board along it
 * (gfx/strikes.h). A draw or a timeout turns the screen gray instead,
 * and whoever ran out sees their clock bar shatter. For TTT_ROUND_END_MS
 * the final board shows, then a
 * panel opens over it: who won the round (their name and side), this
 * match's wins / losses / draws, and REMATCH + FIND NEW FOE (only FIND
 * NEW FOE once the match is over).
 */
#ifndef TTT_GAME_H
#define TTT_GAME_H

#include "net/net_client.h"
#include "net/profile.h"

typedef enum {
    GAME_NONE = 0,
    GAME_MOVE,      /* send MOVE <cell> */
    GAME_REMATCH,   /* send REMATCH */
    GAME_LEAVE      /* send LEAVE (leave the match, back to the queue) */
} game_action;

typedef struct {
    char  you_side;        /* 'X' or 'O' this round */
    int   round;           /* 1.. within this match */
    int   both_sides;      /* local test mode: you move for whoever is to move */
    float time;            /* seconds since the round started */

    /* The last 230 BOARD. */
    char  cells[10];
    char  turn;            /* 'X', 'O', or '-' once over */
    float x_left, o_left;  /* seconds left, as of board_time */
    float board_time;
    float placed_at[9];    /* when each mark appeared, for its pop; < 0 never */

    /* 240 RESULT. */
    int   over;
    float over_time;
    char  winner;          /* 'X', 'O', or 0 for a draw */
    char  reason[16];      /* LINE, FULL, TIMEOUT, FORFEIT */
    int   line[3], has_line;

    /* 231 SET, from your side: kept across the rounds of a match. */
    int   wins, losses, draws, set_over;
    int   hide_panel;      /* set while something else (an alert) is up over it */
    int   gained;          /* the count the last SET raised: 0 wins, 1 losses, 2 draws, -1 none */

    int   chose;           /* GAME_REMATCH or GAME_LEAVE once you picked */
    int   foe_rematch;     /* 223 OPP_REMATCH arrived */
} game_scene;

/* A new round. side and round come from 220 MATCH; round 1 clears the
 * match score. both_sides: local test mode. */
void game_begin(game_scene *g, char you_side, int round, int both_sides);

/* Feeds in a server message (BOARD, RESULT, SET, OPP_REMATCH; others are
 * ignored). */
void game_on_message(game_scene *g, const net_message *msg);

/* Input. Returns what to send; for GAME_MOVE the cell is in *cell. */
game_action game_update(game_scene *g, float dt, int *cell);

/* Texture passes (the board's picture for when it breaks, and the strike
 * effects): inside BeginDrawing(), before the canvas transform. */
void game_prerender(const game_scene *g);
void game_unload(void);

/* Writes the game screen's icons (HUD trophy, headline X / O) to dir/icons/. */
int game_export_icons(const char *dir);

void game_draw(const game_scene *g, const player_profile *you, const player_profile *foe);

/* How gray the whole screen should be now (for post_set_gray): a draw or
 * a timeout drains the color while the final board shows, and it comes
 * back as the result panel opens. */
float game_gray(const game_scene *g);

#endif
