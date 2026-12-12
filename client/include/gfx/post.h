/*
 * post.h - the filter over the whole game.
 *
 * Each frame is drawn into an off-screen texture, then put on screen
 * through assets/shaders/post.fs: a color grade that pulls everything into
 * one palette, then color quantization with ordered dithering. F2 turns it
 * on and off (see main.c). If the shader can't load, frames go to the
 * screen unfiltered.
 */
#ifndef TTT_POST_H
#define TTT_POST_H

void post_init(void);
void post_unload(void);

/* Start drawing the frame: inside BeginDrawing(), after any effect layer's
 * own texture pass, before the canvas transform. */
void post_begin(void);

/* Put the frame on screen through the filter. pixel = how many screen
 * pixels one canvas pixel covers (the canvas scale), for the dither size. */
void post_end(float pixel);

/* Drains the color out of the frame: 0 = none, 1 = all gray. */
void post_set_gray(float amount);

void post_toggle(void);
int  post_enabled(void);

#endif
