#include "gfx/backdrop.h"

#include <math.h>

#include "gfx/fx.h"
#include "gfx/lightning.h"
#include "rlgl.h"

/* The seam between the two halves runs from (SEAM_TOP, 0) to (SEAM_BOTTOM, SCREEN_H)
 * and continues past the canvas in the same direction. */
#define SEAM_TOP    380.0f
#define SEAM_BOTTOM 260.0f

/* The lightning's seam wanders up to 34 px off the straight line; patterns keep clear of it. */
#define SEAM_CLEAR  40.0f

#define CLOCK_X 320.0f
#define CLOCK_Y 210.0f
#define CLOCK_R 236.0f

/* Where the speed lines point: just behind the logo. */
#define FOCUS_X 320.0f
#define FOCUS_Y 300.0f

/* Each side is lit from the seam, where the two clash: hot there, deep at the edges. */
typedef struct { Color hot, mid, edge, tone; } side_palette;

static const side_palette KNIGHT = {
    { 132, 118, 255, 255 }, { 78, 58, 206, 255 }, { 26, 16, 78, 255 }, { 10, 4, 48, 255 }
};
static const side_palette SAMURAI = {
    { 255, 104, 112, 255 }, { 206, 40, 74, 255 }, { 80, 8, 36, 255 }, { 50, 0, 16, 255 }
};

static Rectangle view = { 0, 0, SCREEN_W, SCREEN_H };
static float takeover;   /* -1..1, see backdrop_set_takeover */
static float push;       /* the same, in canvas px the seam has moved */
static int   emblems = 1, clock_on = 1;

/* The seam where it would be with no takeover. */
static float rest_seam_x(float y) { return SEAM_TOP + (SEAM_BOTTOM - SEAM_TOP) * y / SCREEN_H; }

/* Pixels the seam must move for one side to cover the whole view, with
 * the lightning's wander and its glow kept out of sight too. */
static float push_for(float amount)
{
    float top = rest_seam_x(view.y), bottom = rest_seam_x(view.y + view.height);
    if (amount > 0.0f)
        return amount * (view.x + view.width - fminf(top, bottom) + SEAM_CLEAR + 40.0f);
    return amount * (fmaxf(top, bottom) - view.x + SEAM_CLEAR + 40.0f);
}

/* Moves the seam to match takeover and the current view. */
static void update_push(void)
{
    float p = push_for(takeover);
    if (p != push) {
        lightning_shift(p - push);
        push = p;
    }
}

void backdrop_set_view(Rectangle v) { view = v; update_push(); }
Rectangle backdrop_view(void) { return view; }

float backdrop_seam_x(float y) { return rest_seam_x(y) + push; }

void backdrop_set_takeover(float amount)
{
    takeover = amount < -1.0f ? -1.0f : (amount > 1.0f ? 1.0f : amount);
    update_push();
}

float backdrop_takeover(void) { return takeover; }

void backdrop_set_emblems(int on) { emblems = on; }
void backdrop_set_clock(int on) { clock_on = on; }

/* ---- Helpers --------------------------------------------------------------- */

/* Stable pseudo-random number in 0..1 for a pair of ints. */
static float hash(int a, int b)
{
    unsigned h = (unsigned)a * 374761393u + (unsigned)b * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    h ^= h >> 16;
    return (float)(h & 0xFFFFFFu) / 16777215.0f;
}

/* A four-sided shape with one color per corner: a top-left, b top-right,
 * c bottom-right, d bottom-left. Vertices go counter-clockwise on screen,
 * which raylib needs (it culls the other winding when the batch draws). */
static void draw_quad(Vector2 a, Vector2 b, Vector2 c, Vector2 d,
                      Color ca, Color cb, Color cc, Color cd)
{
    rlBegin(RL_TRIANGLES);
    rlColor4ub(ca.r, ca.g, ca.b, ca.a); rlVertex2f(a.x, a.y);
    rlColor4ub(cd.r, cd.g, cd.b, cd.a); rlVertex2f(d.x, d.y);
    rlColor4ub(cc.r, cc.g, cc.b, cc.a); rlVertex2f(c.x, c.y);

    rlColor4ub(ca.r, ca.g, ca.b, ca.a); rlVertex2f(a.x, a.y);
    rlColor4ub(cc.r, cc.g, cc.b, cc.a); rlVertex2f(c.x, c.y);
    rlColor4ub(cb.r, cb.g, cb.b, cb.a); rlVertex2f(b.x, b.y);
    rlEnd();
}

/* raylib wants triangles counter-clockwise; this takes them either way. */
static void draw_triangle_any(Vector2 a, Vector2 b, Vector2 c, Color col)
{
    float cross = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
    if (cross > 0.0f)
        DrawTriangle(a, c, b, col);
    else
        DrawTriangle(a, b, c, col);
}

/* ---- The two halves -------------------------------------------------------- */

/* Background color of one side, d pixels from the seam at height y. */
static Color side_color(const side_palette *p, float d, float y, float energy)
{
    /* The light spreads out as one side takes the whole view, so it stays lit
     * after the seam has gone off the edge. */
    float t = fx_clamp01(d / (300.0f + 520.0f * fabsf(takeover)));
    Color c = t < 0.4f ? fx_mix(p->hot, p->mid, t / 0.4f) : fx_mix(p->mid, p->edge, (t - 0.4f) / 0.6f);
    float shade = 1.0f - 0.35f * fx_clamp01((y - 300.0f) / 500.0f) - 0.18f * fx_clamp01((300.0f - y) / 400.0f);

    c = fx_mix(c, WHITE, 0.3f * energy * (1.0f - t));   /* a strike lights up the seam */
    c.r = (unsigned char)((float)c.r * shade);
    c.g = (unsigned char)((float)c.g * shade);
    c.b = (unsigned char)((float)c.b * shade);
    return c;
}

/* One side, from the lightning's path out to the view's edge, in columns
 * that get wider away from the seam so the light falls off smoothly.
 * dir is -1 for the knight (left), +1 for the samurai (right). */
static void draw_half(const side_palette *p, float dir, float energy)
{
    static const float cols[] = { 0, 18, 44, 84, 140, 215, 310, 430, 600 };
    const int ncols = (int)(sizeof cols / sizeof cols[0]);
    const float edge = dir < 0 ? view.x : view.x + view.width;
    int n, i, k;
    const Vector2 *seam = lightning_seam(&n);

    for (i = 0; i < n - 1; i++) {
        Vector2 a = seam[i], b = seam[i + 1];
        for (k = 0; k < ncols; k++) {
            /* Inner and outer x of this column on both rows, stopped at the edge. */
            float a0 = a.x + dir * cols[k], b0 = b.x + dir * cols[k];
            float a1 = k + 1 < ncols ? a.x + dir * cols[k + 1] : edge;
            float b1 = k + 1 < ncols ? b.x + dir * cols[k + 1] : edge;
            int last = 0;
            if (dir < 0 ? (a0 <= edge && b0 <= edge) : (a0 >= edge && b0 >= edge))
                break;
            if (dir < 0 ? (a1 <= edge || b1 <= edge) : (a1 >= edge || b1 >= edge)) {
                a1 = edge;
                b1 = edge;
                last = 1;
            }
            {
                Color ca0 = side_color(p, fabsf(a0 - a.x), a.y, energy), ca1 = side_color(p, fabsf(a1 - a.x), a.y, energy);
                Color cb0 = side_color(p, fabsf(b0 - b.x), b.y, energy), cb1 = side_color(p, fabsf(b1 - b.x), b.y, energy);
                if (dir < 0)
                    draw_quad((Vector2){ a1, a.y }, (Vector2){ a0, a.y }, (Vector2){ b0, b.y }, (Vector2){ b1, b.y },
                              ca1, ca0, cb0, cb1);
                else
                    draw_quad((Vector2){ a0, a.y }, (Vector2){ a1, a.y }, (Vector2){ b1, b.y }, (Vector2){ b0, b.y },
                              ca0, ca1, cb1, cb0);
            }
            if (last)
                break;
        }
    }
}

/* ---- O and X: emblems and screentone --------------------------------------- */

static void draw_x(Vector2 c, float size, float rot, float thick, Color col)
{
    int i;
    for (i = 0; i < 2; i++) {
        float a = rot + PI / 4.0f + (float)i * PI / 2.0f;
        Vector2 d = { cosf(a) * size, sinf(a) * size };
        DrawLineEx((Vector2){ c.x - d.x, c.y - d.y }, (Vector2){ c.x + d.x, c.y + d.y }, thick, col);
    }
}

/* A huge pale O behind the knight: a dial of dashes turning slowly, with a
 * solid inner ring. Strikes make it swell. */
static void draw_knight_emblem(float time, float energy)
{
    /* Carried off with its side, or moved to the middle when it wins. */
    Vector2 c = { push < 0.0f ? 140.0f + push : 140.0f + 180.0f * takeover, 330.0f };
    float r = 214.0f * (1.0f + 0.02f * sinf(time * 1.3f) + 0.05f * energy + 0.12f * fmaxf(0.0f, takeover));
    float spin = time * 9.0f;
    int i;

    for (i = 0; i < 24; i++) {
        float a0 = spin + (float)i * 15.0f;
        DrawRing(c, r - 36.0f, r, a0, a0 + 9.5f, 6, fx_alpha(WHITE, 0.075f + 0.05f * energy));
    }
    DrawRing(c, r * 0.6f - 14.0f, r * 0.6f, 0.0f, 360.0f, 72, fx_alpha(WHITE, 0.06f + 0.04f * energy));
}

/* A huge pale X behind the samurai, rocking slightly. */
static void draw_samurai_emblem(float time, float energy)
{
    Vector2 c = { push > 0.0f ? 520.0f + push : 520.0f + 200.0f * takeover, 330.0f };
    float s = 170.0f * (1.0f + 0.02f * sinf(time * 1.1f + 1.0f) + 0.05f * energy + 0.15f * fmaxf(0.0f, -takeover));
    draw_x(c, s, 0.06f * sinf(time * 0.9f), 46.0f, fx_alpha(WHITE, 0.075f + 0.05f * energy));
    draw_x(c, s * 0.55f, 0.06f * sinf(time * 0.9f), 10.0f, fx_alpha(WHITE, 0.06f + 0.04f * energy));
}

/* Screentone made of the side's own shape: a grid of small O's (knight) or
 * X's (samurai) that grow away from the seam, so the edges read darker and
 * textured like a comic panel. A ripple runs outward from the seam through
 * them, and the grid drifts outward as if pushed by the clash. */
static void draw_screentone(int samurai, float time, float energy)
{
    const float sp = 26.0f, row_h = 22.5f;
    const float dir = samurai ? 1.0f : -1.0f;
    float drift = fmodf(time * 12.0f, sp) * dir;
    const side_palette *p = samurai ? &SAMURAI : &KNIGHT;
    int r0 = (int)floorf(view.y / row_h) - 1, r1 = (int)ceilf((view.y + view.height) / row_h) + 1;
    int c0 = (int)floorf(view.x / sp) - 2, c1 = (int)ceilf((view.x + view.width) / sp) + 2;
    int row, col;

    for (row = r0; row <= r1; row++) {
        float y = (float)row * row_h;
        for (col = c0; col <= c1; col++) {
            float x = (float)col * sp + ((row & 1) ? sp * 0.5f : 0.0f) + drift;
            float d = (x - backdrop_seam_x(y)) * dir - SEAM_CLEAR;
            float s;
            if (d <= 0.0f)
                continue;
            s = 9.0f * powf(fx_clamp01(d / 280.0f), 0.8f);
            s *= 0.72f + 0.28f * sinf(d * 0.045f - time * 5.0f);    /* ripple running outward */
            s *= (0.8f + 0.4f * fx_clamp01(y / SCREEN_H)) * (1.0f + 0.3f * energy);
            if (s < 1.4f)
                continue;
            if (samurai)
                draw_x((Vector2){ x, y }, s, 0.0f, fmaxf(1.6f, s * 0.42f), fx_alpha(p->tone, 0.34f));
            else
                DrawRing((Vector2){ x, y }, s - fmaxf(1.6f, s * 0.38f), s, 0.0f, 360.0f, 20, fx_alpha(p->tone, 0.34f));
        }
    }
}

/* ---- Speed lines ----------------------------------------------------------- */

/* Manga focus lines: thin wedges from past the edges toward the logo,
 * redrawn 8 times a second so they shimmer. Strikes push them further in. */
static void draw_speed_lines(float time, float energy)
{
    const int count = 56;
    const Vector2 f = { FOCUS_X, FOCUS_Y };
    int frame = (int)floorf(time * 8.0f);
    float dx = fmaxf(f.x - view.x, view.x + view.width - f.x);
    float dy = fmaxf(f.y - view.y, view.y + view.height - f.y);
    float rout = sqrtf(dx * dx + dy * dy) + 20.0f;
    int i;

    for (i = 0; i < count; i++) {
        float h1 = hash(i, frame), h2 = hash(i + 311, frame), h3 = hash(i + 727, frame);
        float ang, rin, w;
        Vector2 d, n;
        if (h2 > 0.7f)
            continue;   /* gaps between bundles */
        ang = ((float)i + h1 * 0.9f) / (float)count * 2.0f * PI;
        rin = 340.0f + h2 * 150.0f - 40.0f * energy;
        w = 0.8f + h3 * h3 * 3.5f;
        d = (Vector2){ cosf(ang), sinf(ang) };
        n = (Vector2){ -d.y, d.x };
        draw_triangle_any((Vector2){ f.x + d.x * rin, f.y + d.y * rin },
                          (Vector2){ f.x + d.x * rout + n.x * w, f.y + d.y * rout + n.y * w },
                          (Vector2){ f.x + d.x * rout - n.x * w, f.y + d.y * rout - n.y * w },
                          fx_alpha(WHITE, 0.05f + 0.08f * h3 + 0.08f * energy));
    }
}

/* ---- Clock ----------------------------------------------------------------- */

/* Smooth step for the second hand: it snaps to each new second, then settles. */
static float tick_ease(float t)
{
    if (t >= 0.18f)
        return 1.0f;
    t /= 0.18f;
    return 1.0f + 0.25f * sinf(t * PI) - (1.0f - t) * (1.0f - t) * (1.0f - t);
}

static void draw_clock(float time)
{
    const Vector2 c = { CLOCK_X, CLOCK_Y };
    const Color faint = fx_alpha(WHITE, 0.16f);
    const Color hand = { 255, 220, 120, 150 };
    float sec, angle;
    int i;

    DrawRing(c, CLOCK_R - 2.0f, CLOCK_R, 0.0f, 360.0f, 96, faint);
    for (i = 0; i < 60; i++) {
        float a = (float)i * 6.0f * DEG2RAD;
        float len = (i % 5 == 0) ? 22.0f : 9.0f;
        float thick = (i % 5 == 0) ? 4.0f : 2.0f;
        Vector2 dir = { sinf(a), -cosf(a) };
        DrawLineEx((Vector2){ c.x + dir.x * (CLOCK_R - 8.0f - len), c.y + dir.y * (CLOCK_R - 8.0f - len) },
                   (Vector2){ c.x + dir.x * (CLOCK_R - 8.0f), c.y + dir.y * (CLOCK_R - 8.0f) },
                   thick, faint);
    }

    sec = floorf(time);
    angle = (sec - 1.0f + tick_ease(time - sec)) * 6.0f * DEG2RAD;
    DrawLineEx(c, (Vector2){ c.x + sinf(angle) * (CLOCK_R - 34.0f), c.y - cosf(angle) * (CLOCK_R - 34.0f) },
               3.0f, hand);
    DrawLineEx(c, (Vector2){ c.x - sinf(angle) * 40.0f, c.y + cosf(angle) * 40.0f }, 5.0f, hand);
    DrawCircleV(c, 7.0f, hand);
}

/* ---- Edges ----------------------------------------------------------------- */

static void draw_vignette(void)
{
    const Color edge = { 6, 2, 20, 130 };
    const Color none = { 6, 2, 20, 0 };
    int x0 = (int)floorf(view.x), y0 = (int)floorf(view.y);
    int w = (int)ceilf(view.width) + 1, h = (int)ceilf(view.height) + 1;

    DrawRectangleGradientV(x0, y0 + h - 240, w, 240, none, edge);
    DrawRectangleGradientV(x0, y0, w, 110, fx_alpha(edge, 0.3f), none);
    DrawRectangleGradientH(x0, y0, 120, h, edge, none);
    DrawRectangleGradientH(x0 + w - 120, y0, 120, h, none, edge);
}

void backdrop_draw(float time)
{
    /* As one side takes over, the clash dies down: once it has the whole
     * view there is no seam, so no lightning and no flashes from it. */
    float calm = 1.0f - fabsf(takeover);
    float energy = lightning_energy() * calm;

    /* Knight side with its pattern, then the samurai side on top: it covers
     * anything of the knight's that spilled over the seam. */
    draw_half(&KNIGHT, -1.0f, energy);
    if (emblems)
        draw_knight_emblem(time, energy);
    draw_screentone(0, time, energy);
    draw_half(&SAMURAI, 1.0f, energy);
    if (emblems)
        draw_samurai_emblem(time, energy);
    draw_screentone(1, time, energy);

    draw_speed_lines(time, energy);
    if (clock_on)
        draw_clock(time);
    draw_vignette();
    if (calm > 0.001f)
        lightning_draw();
}
