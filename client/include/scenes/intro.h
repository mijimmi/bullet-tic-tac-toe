/*
 * intro.h - the cold open before the title screen.
 *
 * On black, effects only: the samurai's blade cuts an X across the screen
 * in two slashes, then the knight's hammer slams a circle into the middle
 * of it (shockwaves, cracks, debris). X and O hold for a beat, the screen
 * whites out and the title takes over. Any key or click skips it.
 *
 * After Play, one half of it (the X or the O, picked at random) plays
 * over the title as the transition into matchmaking.
 *
 * Drawn on a chunky pixel layer like the lightning (see fx.h).
 */
#ifndef TTT_INTRO_H
#define TTT_INTRO_H

typedef enum {
    INTRO_FULL,   /* the opening on black: X slash, then O smash */
    INTRO_X,      /* over the title after Play: just the samurai's X */
    INTRO_O       /* over the title after Play: just the knight's O */
} intro_mode;

void intro_start(intro_mode mode);
void intro_unload(void);

/* Returns 1 once the intro is over (finished or skipped). */
int  intro_update(float dt);

/* Pixel pass: inside BeginDrawing(), before the canvas transform. */
void intro_prerender(void);

/* Draws it in canvas coordinates. */
void intro_draw(void);

#endif
