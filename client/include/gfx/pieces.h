/*
 * pieces.h - the board and the X / O marks: the one place their art lives.
 *
 * PLACEHOLDERS. If these files exist they're used, otherwise the pieces
 * are drawn in code: an X of two blade cuts, an O stamped in like the
 * hammer's ring, echoing the intro.
 *
 *   assets/sprites/board.png    the empty 3x3 grid, square (360x360 at 1x,
 *                               720x720 at 2x); stretched over the board area
 *   assets/sprites/mark_x.png   one X, square, transparent background
 *   assets/sprites/mark_o.png   one O, likewise (100x100 at 1x, 200x200 at 2x);
 *                               drawn centered in its cell with a little margin
 *
 * Drop the PNGs in and rebuild; no code changes needed. To change how the
 * placeholders look, only pieces.c needs editing.
 */
#ifndef TTT_PIECES_H
#define TTT_PIECES_H

#include "raylib.h"

/* After InitWindow and ChangeDirectory (it loads from assets/). */
void pieces_load(void);
void pieces_unload(void);

/* The side colors, matching the backdrop: the samurai's red X, the knight's blue O. */
Color pieces_side_color(char side);
Color pieces_side_dark(char side);

/* The empty board filling r. */
void pieces_draw_board(Rectangle r, float alpha);

/* One mark ('X' or 'O') centered in cell; scale 1 fills it with a margin. */
void pieces_draw_mark(char mark, Rectangle cell, float scale, float alpha);

#endif
