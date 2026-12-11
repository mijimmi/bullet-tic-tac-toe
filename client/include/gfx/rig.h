/*
 * rig.h - secondary motion for a flat character sprite.
 *
 * The sprite is drawn as a grid of small quads instead of one rectangle,
 * so parts of it can bend. Each part (a plume, a hammer head, a sleeve)
 * is a region that rotates a little around a pivot (where it's attached),
 * driven by a damped spring. The body's own movement pushes the springs:
 * when the body moves, a part lags behind, swings past and settles, the
 * way something with weight would. Stiff, damped parts (a hammer) follow
 * closely; light, springy ones (a plume) bounce. Nothing is cut out, so
 * no holes open up; keep angles small.
 *
 * All part positions are in the texture's own pixels.
 */
#ifndef TTT_RIG_H
#define TTT_RIG_H

#include "raylib.h"

#define RIG_MAX_PARTS 10

typedef struct {
    Vector2 center;     /* middle of the region that moves */
    Vector2 pivot;      /* where it's attached; it rotates around this */
    float   radius;     /* how far from center the motion reaches (fades out to it) */
    float   freq;       /* spring's natural frequency, Hz: low = heavy, slow */
    float   damping;    /* 0 = rings forever, 1 = no overshoot */
    float   gain;       /* how hard the body's movement pushes it */
    float   max_angle;  /* radians; motion eases off toward this */
    float   angle, vel; /* spring state */
} rig_part;

typedef struct {
    Texture2D tex;
    rig_part  part[RIG_MAX_PARTS];
    int       n;
    Vector2   pos, vel, acc;   /* the body's motion, canvas pixels */
    int       primed;
} rig;

void rig_init(rig *r, Texture2D tex);

/* Adds a part. Angles in degrees for readability. */
void rig_add(rig *r, Vector2 center, Vector2 pivot, float radius,
             float freq, float damping, float gain, float max_deg);

/* Feed the body's position this frame (canvas pixels, e.g. its top-left
 * corner on screen) and how many canvas pixels one texture pixel covers. */
void rig_update(rig *r, Vector2 body_pos, float scale, float dt);

/* Draws the bent sprite filling dst. */
void rig_draw(const rig *r, Rectangle dst, Color tint);

#endif
