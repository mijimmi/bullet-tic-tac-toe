/*
 * intro.h - the cold open before the title screen.
 *
 * On black, effects only: the samurai's blade cuts an X across the screen
 * in two slashes, then the knight's hammer slams a circle into the middle
 * of it (shockwaves, cracks, debris). X and O hold for a beat, the screen
 * whites out and the title takes over. Any key or click skips it.
 *
 * The same sequence plays over the title when the player presses Play,
 * as the transition into matchmaking.
 *
 * Drawn on a chunky pixel layer like the lightning (see fx.h).
 */
#ifndef TTT_INTRO_H
#define TTT_INTRO_H

/* over_title: 0 for the opening on black, 1 to play it over the title. */
void intro_start(int over_title);
void intro_unload(void);

/* Returns 1 once the intro is over (finished or skipped). */
int  intro_update(float dt);

/* Pixel pass: inside BeginDrawing(), before the canvas transform. */
void intro_prerender(void);

/* Draws it in canvas coordinates. */
void intro_draw(void);

#endif
