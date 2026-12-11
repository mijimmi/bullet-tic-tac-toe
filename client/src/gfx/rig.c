#include "gfx/rig.h"

#include <math.h>
#include <string.h>

#include "rlgl.h"

#define GRID_COLS 22
#define GRID_ROWS 36
#define SUBSTEPS  4     /* spring steps per frame: stable at low frame rates too */

void rig_init(rig *r, Texture2D tex)
{
    memset(r, 0, sizeof *r);
    r->tex = tex;
}

void rig_add(rig *r, Vector2 center, Vector2 pivot, float radius,
             float freq, float damping, float gain, float max_deg)
{
    rig_part *p;
    if (r->n >= RIG_MAX_PARTS)
        return;
    p = &r->part[r->n++];
    memset(p, 0, sizeof *p);
    p->center = center;
    p->pivot = pivot;
    p->radius = radius;
    p->freq = freq;
    p->damping = damping;
    p->gain = gain;
    p->max_angle = max_deg * PI / 180.0f;
}

void rig_update(rig *r, Vector2 body_pos, float scale, float dt)
{
    Vector2 v, a;
    int i, s;
    float h;

    if (dt <= 0.0f)
        return;
    if (!r->primed) {
        r->pos = body_pos;
        r->primed = 1;
        return;
    }
    dt = fminf(dt, 1.0f / 20.0f);
    v = (Vector2){ (body_pos.x - r->pos.x) / dt, (body_pos.y - r->pos.y) / dt };
    a = (Vector2){ (v.x - r->vel.x) / dt, (v.y - r->vel.y) / dt };
    r->pos = body_pos;
    r->vel = v;
    /* Smooth it: frame-to-frame differences are noisy. */
    r->acc.x += (a.x - r->acc.x) * fminf(1.0f, dt * 25.0f);
    r->acc.y += (a.y - r->acc.y) * fminf(1.0f, dt * 25.0f);

    h = dt / SUBSTEPS;
    for (i = 0; i < r->n; i++) {
        rig_part *p = &r->part[i];
        float rx = p->center.x - p->pivot.x, ry = p->center.y - p->pivot.y;
        float len = fmaxf(1.0f, sqrtf(rx * rx + ry * ry));
        float w = 2.0f * PI * p->freq;
        /* The body accelerating one way swings the part the other way, like
         * a pendulum hanging off it: torque = r x (-a), per unit length. */
        float push = ((rx / len) * -r->acc.y - (ry / len) * -r->acc.x) / (len * scale) * p->gain;
        for (s = 0; s < SUBSTEPS; s++) {
            float acc = -w * w * p->angle - 2.0f * p->damping * w * p->vel + push;
            p->vel += acc * h;
            p->angle += p->vel * h;
        }
        /* Keep it from running away (a very hard stop). */
        if (fabsf(p->angle) > p->max_angle * 2.0f) {
            p->angle = copysignf(p->max_angle * 2.0f, p->angle);
            p->vel *= 0.5f;
        }
    }
}

/* Where texture pixel q ends up once every part has bent it. */
static Vector2 bend(const rig *r, Vector2 q)
{
    Vector2 out = q;
    int i;
    for (i = 0; i < r->n; i++) {
        const rig_part *p = &r->part[i];
        float dx = q.x - p->center.x, dy = q.y - p->center.y;
        float d = sqrtf(dx * dx + dy * dy) / p->radius;
        float wgt, ang, c, s, px, py;
        if (d >= 1.0f)
            continue;
        /* Full strength in the middle, fading smoothly to nothing at radius. */
        wgt = d < 0.4f ? 1.0f : 1.0f - (d - 0.4f) / 0.6f;
        wgt = wgt * wgt * (3.0f - 2.0f * wgt);
        ang = p->max_angle * tanhf(p->angle / p->max_angle) * wgt;   /* eases off near max */
        c = cosf(ang);
        s = sinf(ang);
        px = q.x - p->pivot.x;
        py = q.y - p->pivot.y;
        out.x += (p->pivot.x + px * c - py * s) - q.x;
        out.y += (p->pivot.y + px * s + py * c) - q.y;
    }
    return out;
}

void rig_draw(const rig *r, Rectangle dst, Color tint)
{
    static Vector2 grid[(GRID_ROWS + 1) * (GRID_COLS + 1)];
    float tw = (float)r->tex.width, th = (float)r->tex.height;
    float kx = dst.width / tw, ky = dst.height / th;
    int x, y;

    for (y = 0; y <= GRID_ROWS; y++)
        for (x = 0; x <= GRID_COLS; x++) {
            Vector2 q = { tw * (float)x / GRID_COLS, th * (float)y / GRID_ROWS };
            Vector2 b = bend(r, q);
            grid[y * (GRID_COLS + 1) + x] = (Vector2){ dst.x + b.x * kx, dst.y + b.y * ky };
        }

    rlSetTexture(r->tex.id);
    rlBegin(RL_QUADS);
    rlColor4ub(tint.r, tint.g, tint.b, tint.a);
    rlNormal3f(0.0f, 0.0f, 1.0f);
    for (y = 0; y < GRID_ROWS; y++)
        for (x = 0; x < GRID_COLS; x++) {
            /* Top-left, bottom-left, bottom-right, top-right (raylib's winding). */
            const int cx[4] = { x, x, x + 1, x + 1 }, cy[4] = { y, y + 1, y + 1, y };
            int k;
            for (k = 0; k < 4; k++) {
                Vector2 v = grid[cy[k] * (GRID_COLS + 1) + cx[k]];
                rlTexCoord2f((float)cx[k] / GRID_COLS, (float)cy[k] / GRID_ROWS);
                rlVertex2f(v.x, v.y);
            }
        }
    rlEnd();
    rlSetTexture(0);
}
