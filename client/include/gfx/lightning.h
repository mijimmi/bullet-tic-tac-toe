/*
 * lightning.h - the strike down the versus seam.
 *
 * Every couple of seconds a new bolt strikes along the seam: it flickers
 * for a few frames (sometimes a second stroke follows), throws sparks, and
 * the channel it leaves cools and crumbles. Between strikes, crackles jump
 * off the seam and pulses of energy run down it. The bolt is drawn on a
 * chunky pixel grid (inked like a pixel-art effect: dark halo, pale body,
 * white core) with smooth light added on top.
 *
 * The bolt's path is also where the two halves of the backdrop meet, so the
 * split itself is the crack the lightning leaves.
 *
 * Bolt shapes and inking follow pixelfx's lightning
 * (https://github.com/patch-gg/pixelfx, MIT), which adapts Sprite Fusion's
 * open-source lightning (https://www.spritefusion.com/pixel-art-vfx/lightning,
 * MIT, Hugo Duprez).
 */
#ifndef TTT_LIGHTNING_H
#define TTT_LIGHTNING_H

#include "raylib.h"

void lightning_init(void);
void lightning_unload(void);

/* Once per frame, after the backdrop view is set. */
void lightning_update(float dt);

/* Draws the pixel layer into its own texture. Call inside BeginDrawing()
 * but before any canvas transform is pushed (texture mode resets it). */
void lightning_prerender(void);

/* Draws the bolt (pixel layer + light) in canvas coordinates. */
void lightning_draw(void);

/* How bright a strike is right now: 0 between strikes, up to 1 at its peak. */
float lightning_energy(void);

/* The current seam path, top to bottom, in canvas coordinates. */
const Vector2 *lightning_seam(int *count);

/* Moves the seam and everything on it sideways by dx (the backdrop calls
 * this when one side pushes the other). */
void lightning_shift(float dx);

/* Strikes right now instead of waiting for the next one. */
void lightning_strike(void);

#endif
