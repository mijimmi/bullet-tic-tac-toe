/*
 * backdrop.h - the code-drawn background shared by every scene.
 *
 * A diagonal versus split: the knight's purple side covered in O rings on
 * the left, the samurai's red side covered in X marks on the right, and
 * lightning down the seam between them (lightning.c). Behind it all, a clock face whose second
 * hand ticks once per second.
 *
 * Everything is laid out on a SCREEN_W x SCREEN_H canvas. main.c scales
 * that canvas to fit the window; the backdrop alone also fills whatever
 * extra space the window has around it (see backdrop_set_view).
 */
#ifndef TTT_BACKDROP_H
#define TTT_BACKDROP_H

#include "raylib.h"

#define SCREEN_W 640
#define SCREEN_H 720

/* The part of the window that is visible, in canvas coordinates. It is
 * bigger than the canvas when the window's shape differs from it. */
void      backdrop_set_view(Rectangle view);
Rectangle backdrop_view(void);

/* x of the straight seam line at canvas height y (the lightning wanders around it). */
float backdrop_seam_x(float y);

/* How far one side has pushed the other off the screen: 0 is the normal
 * split, +1 the knight's side (O) fills the whole view, -1 the samurai's
 * (X) does. In between the seam slides across; the lightning moves with
 * it and the pushed side's emblem is carried off while the winner's moves
 * to the middle. Stays set until changed. */
void  backdrop_set_takeover(float amount);
float backdrop_takeover(void);

/* Show or hide the giant X and O emblems, and the clock face (both on by
 * default), for screens busy enough without them. They stay set until changed. */
void backdrop_set_emblems(int on);
void backdrop_set_clock(int on);

/* time: seconds since the scene started (drives every animation). */
void backdrop_draw(float time);

#endif
