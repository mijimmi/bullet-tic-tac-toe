/*
 * fx.h - small helpers shared by the scenes and the pixel-art effects.
 *
 * Effects draw into an fx_layer: a low-resolution texture covering the
 * visible view, scaled up with hard pixels, so they read as pixel art
 * next to the smooth illustrations. Coordinates passed in are canvas
 * coordinates; the layer maps them onto its grid.
 */
#ifndef TTT_FX_H
#define TTT_FX_H

#include "raylib.h"

#define FX_MAX_PTS 513   /* longest path fx_displace builds (2, 3, 5, 9 .. 513 points) */

/* Random numbers (a small LCG, so effects don't depend on rand()). */
void  fx_seed(unsigned s);
float fx_rand(void);                  /* 0..1 */
float fx_range(float a, float b);
float fx_sign(void);                  /* -1 or +1 */

/* The same 0..1 number every time for a pair of ints. */
float fx_hash(int a, int b);

float fx_clamp01(float v);
float fx_ease_out(float t);           /* 0..1 -> 0..1, fast then settling (cubic) */
Color fx_fade(Color c, float a);      /* c's own alpha times a (0..1) */
Color fx_alpha(Color c, float a);     /* same color, alpha set to a (0..1) */
Color fx_mix(Color a, Color b, float t);

/* Midpoint displacement: splits every segment of pts[0..n) and pushes each
 * new midpoint sideways by up to `off` (times `decay` each pass) until
 * segments are shorter than min_seg or max points are reached. Returns the
 * new count. This is what makes bolts and cracks look hand-drawn. */
int fx_displace(Vector2 *pts, int n, int max, float off, float min_seg, float decay);

typedef struct {
    RenderTexture2D rt;
    int       w, h;
    Rectangle view;          /* canvas area the layer covers */
    float     pix;           /* canvas pixels per layer pixel */
    int       transparent;   /* 1: see-through layer, 0: opaque black */
} fx_layer;

/* Starts drawing into the layer (resizing it to the view if needed).
 * Call inside BeginDrawing() but before any canvas transform is pushed:
 * texture mode resets the transform. */
void fx_layer_begin(fx_layer *l, Rectangle view, float pix, int transparent);
void fx_layer_end(fx_layer *l);
/* Draws the layer at its view, in canvas coordinates. */
void fx_layer_draw(const fx_layer *l);
void fx_layer_unload(fx_layer *l);

Vector2 fx_to(const fx_layer *l, Vector2 canvas);     /* -> layer pixel coords */
Vector2 fx_to_px(const fx_layer *l, Vector2 canvas);  /* same, snapped to a pixel center */

/* An animation sheet, assets/animations/<name>.png: frames of w x h pixels
 * next to each other, counted left to right, then down. Fill in those three;
 * it loads the first time it's drawn, or before that with fx_sheet_load. */
typedef struct {
    const char *name;
    int       w, h;
    Texture2D tex;
    int       loaded;
} fx_sheet;

void fx_sheet_load(fx_sheet *s);
/* Frame i centered on c, px canvas px per pixel; nothing past the last frame. */
void fx_sheet_draw(fx_sheet *s, int i, Vector2 c, float px, float alpha);
void fx_sheet_unload(fx_sheet *s);

/* Ink the path p[from..to] at radius r (layer pixels). r <= 0.6 gives a
 * crisp 1-pixel line. */
void fx_ink(const fx_layer *l, const Vector2 *p, int from, int to, float r, Color c);

#endif
