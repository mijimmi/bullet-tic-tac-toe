/*
 * strikes.h - the samurai's blade and the knight's hammer on the board.
 *
 * A smaller echo of the intro's slash and smash (scenes/intro.c), in the
 * same chunky pixel style:
 *
 *   - every X that lands is cut in with two quick slashes (red sparks,
 *     embers, a small shake); every O is stamped in by a hammer (the ring
 *     slams down, a shockwave, short cracks, rubble);
 *   - when a round is won on a line, the winner finishes the board. X: one
 *     big slash along the line and the board splits in half along it, the
 *     halves sliding apart. O: a hammer smash on the line, cracks run out
 *     from it, and the board shatters into pieces that fly off the line.
 *
 * The board breaks as a picture: the game draws the whole board into a
 * texture while strikes_board_live() says so, and strikes_draw_board()
 * draws the pieces from it.
 *
 * Coordinates are canvas coordinates (see backdrop.h). The effects keep
 * their own clock, moved on by strikes_update().
 */
#ifndef TTT_STRIKES_H
#define TTT_STRIKES_H

#include "raylib.h"

/* Clears every effect (a new round). */
void strikes_reset(void);
void strikes_load(void);     /* the slash and hammer sheets, assets/animations */
void strikes_unload(void);

/* A mark ('X' or 'O') just landed in cell. */
void strikes_mark(char side, Rectangle cell);

/* side won on the line from the center of its first cell (from) to the
 * center of its last (to), on a board drawn in board. */
void strikes_finish(char side, Vector2 from, Vector2 to, Rectangle board);

void strikes_update(float dt);

/* 1 while the board is still in one piece: draw it yourself, and keep the
 * texture for strikes_draw_board up to date. */
int  strikes_board_live(void);

/* Pixel pass: inside BeginDrawing(), before the canvas transform. */
void strikes_prerender(void);

/* Draws the broken board's pieces from tex, a render texture holding the
 * whole board (as the canvas area passed to strikes_finish, y-flipped like
 * every render texture). Returns 0 if the board isn't broken. */
int  strikes_draw_board(Texture2D tex);

/* How far the screen shakes right now: add it to what the strikes hit. */
Vector2 strikes_shake(void);

/* The effects over the board, in canvas coordinates. */
void strikes_draw(void);

#endif
