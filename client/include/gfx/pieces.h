/*
 * pieces.h - the board and the X / O marks: the one place their art lives.
 *
 * Pixel art, one texel per game pixel (UI_PX canvas px), drawn with hard
 * pixels. If these files exist they're used, otherwise the same art is
 * built in code:
 *
 *   assets/sprites/board.png    the empty board with its frame, square;
 *                               114 x 114 fills the 342 px board area
 *   assets/sprites/mark_x.png   one X, transparent background (26 x 26)
 *   assets/sprites/mark_o.png   one O, likewise; centered in its cell
 *
 * Edit the PNGs in any pixel editor and rerun; no code changes needed.
 * `ttt_client --export-sprites DIR` writes the built-in art to DIR as a
 * starting point (delete a PNG to go back to the built-in version), along
 * with the UI icons in DIR/icons/ (see ui_icon in gfx/ui.h).
 */
#ifndef TTT_PIECES_H
#define TTT_PIECES_H

#include "raylib.h"

/* After InitWindow and ChangeDirectory (it loads from assets/). */
void pieces_load(void);
void pieces_unload(void);

/* Writes the built-in art to dir/board.png, mark_x.png and mark_o.png.
 * Needs no window. 1 if all three were written. */
int pieces_export(const char *dir);

/* The side colors, matching the backdrop: the samurai's red X, the knight's blue O. */
Color pieces_side_color(char side);
Color pieces_side_dark(char side);

/* The empty board filling r. */
void pieces_draw_board(Rectangle r, float alpha);

/* One mark ('X' or 'O') centered in cell; scale 1 fills it with a margin. */
void pieces_draw_mark(char mark, Rectangle cell, float scale, float alpha);

#endif
